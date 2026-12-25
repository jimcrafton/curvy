#include "curvy/document/perspectivegizmo.h"
#include "curvy/ui/tools/perspectivepicker.h"
#include "curvy/document/perspectiverig.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/snapper.h"
#include "curvy/document/tracelayer.h"
#include "curvy/document/tracelook.h"
#include "curvy/ui/tools/traceperspectivetool.h"

#include "testowner.h"
#include "testsupport.h"

#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <filesystem>

using curvy::PerspectiveRig;
using curvy::TraceItem;

TEST(TraceLook, theGuideColourAndOpacityDecideWhatTheRigPaintsAndOpacityZeroPaintsNothing) {
    const curvy::TraceLook saved = curvy::TraceLook::current();
    curvy::PerspectiveRig rig;
    rig.add(BLPoint(20.0, 20.0));
    const auto horizonPixel = [&](const curvy::TraceLook& look) {
        curvy::TraceLook::setCurrent(look);
        BLImage image(40, 40, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.set_fill_style(BLRgba32(0xFF000000u));
        ctx.fill_all();
        rig.paint(ctx, BLPoint(0.0, 0.0), 1.0, curvy::PerspectiveRig::kNone, nullptr, nullptr);
        ctx.end();
        BLImageData data;
        image.get_data(&data);
        return static_cast<const std::uint32_t*>(data.pixel_data)[20 * (data.stride / 4) + 35];
    };
    curvy::TraceLook look;
    look.guideColor = 0xFF0000;
    look.guideOpacity = 1.0;
    const std::uint32_t red = (horizonPixel(look) >> 16) & 0xFF;
    EXPECT_GT(red, 100u) << "the horizon is drawn in the guide colour";
    look.guideOpacity = 0.5;
    const std::uint32_t half = (horizonPixel(look) >> 16) & 0xFF;
    EXPECT_GT(half, 0u);
    EXPECT_LT(half, red) << "less opacity, less guide (the fan line along the horizon overlaps it, so not exactly half)";
    look.guideOpacity = 0.0;
    EXPECT_EQ(0xFF000000u, horizonPixel(look));
    curvy::TraceLook::setCurrent(saved);
}

TEST(PerspectiveRig, theFirstTwoPointsShareTheHorizonAndAFourthIsRefused) {
    PerspectiveRig rig;
    EXPECT_FALSE(rig.hasHorizon());
    EXPECT_TRUE(rig.add(BLPoint(100.0, 50.0)));
    EXPECT_TRUE(rig.add(BLPoint(400.0, 90.0)));
    EXPECT_EQ(50.0, rig.points()[1].y) << "the second sits on the horizon the first made";
    EXPECT_TRUE(rig.add(BLPoint(250.0, 700.0)));
    EXPECT_EQ(700.0, rig.points()[2].y) << "the third is the free vertical one";
    EXPECT_FALSE(rig.add(BLPoint(0.0, 0.0)));

    rig.set(1, BLPoint(420.0, 30.0));
    EXPECT_EQ(30.0, rig.horizon());
    EXPECT_EQ(30.0, rig.points()[0].y);
    EXPECT_EQ(700.0, rig.points()[2].y);

    rig.remove(0);
    ASSERT_EQ(2u, rig.points().size());
    EXPECT_EQ(420.0, rig.points()[0].x);
}

TEST(PerspectiveRig, raysPointAtEachVanishingPointAndPickingFindsTheNearest) {
    PerspectiveRig rig;
    rig.add(BLPoint(100.0, 0.0));
    rig.add(BLPoint(0.0, 0.0));
    const std::vector<BLPoint> rays = rig.rayDirections(BLPoint(0.0, 0.0));
    ASSERT_EQ(1u, rays.size()) << "a point on the vanishing point has no ray to it";
    EXPECT_NEAR(1.0, rays[0].x, 1e-9);
    EXPECT_EQ(1u, rig.hitTest(BLPoint(3.0, 2.0), 5.0));
    EXPECT_EQ(PerspectiveRig::kNone, rig.hitTest(BLPoint(50.0, 50.0), 5.0));
}

TEST(PerspectiveRig, theFanSnapsToTheNearestLineThroughAVanishingPoint) {
    PerspectiveRig rig;
    rig.add(BLPoint(0.0, 0.0));
    BLPoint out;
    ASSERT_TRUE(rig.nearestFanPoint(BLPoint(100.0, 3.0), 8.0, out)) << "15 degree step: the 0 degree line is 3 away";
    EXPECT_NEAR(100.0, out.x, 0.1);
    EXPECT_NEAR(0.0, out.y, 1e-9);
    ASSERT_TRUE(rig.nearestFanPoint(BLPoint(-100.0, -100.0 * std::tan(0.2618) - 2.0), 8.0, out)) << "lines run both ways through the point";
    EXPECT_FALSE(rig.nearestFanPoint(BLPoint(100.0, 13.0), 8.0, out)) << "between two lines at 100 away";
    rig.setStep(0.0);
    EXPECT_FALSE(rig.nearestFanPoint(BLPoint(100.0, 3.0), 8.0, out));
    rig.setStep(500.0);
    EXPECT_EQ(90.0, rig.step());
    rig.setStep(-3.0);
    EXPECT_EQ(0.0, rig.step());
}

TEST(PerspectiveDocument, hidingTheGuidesStopsSnappingToThemKeepsThePointsAndIsSaved) {
    const std::filesystem::path path = curvytest::tempFile("curvyGuidesHidden.curvy");
    {
        TestOwner scratch;
        auto& document = *scratch.make<curvy::SketchDocument>();
        document.newBlank("Perspective", 612.0f, 792.0f);
        document.addVanishingPoint(100.0, 100.0);
        const curvy::Snapper snapper(document, nullptr);
        EXPECT_TRUE(snapper.snap(BLPoint(100.5, 100.5), 1.0).snapped()) << "the vanishing point snaps while the guides are shown";
        document.setTraceGuidesVisible(false);
        EXPECT_FALSE(snapper.snap(BLPoint(100.5, 100.5), 1.0).snapped());
        EXPECT_EQ(1u, document.trace().perspective().points().size());
        EXPECT_TRUE(document.trace().visible());
        document.setPerspectiveStep(45.0);
        document.undoStack().undo();
        EXPECT_FALSE(document.trace().guidesVisible()) << "an undo of another edit leaves the switch alone";
        ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    }
    TestOwner owner;
    auto& loaded = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
    EXPECT_FALSE(loaded.trace().guidesVisible());
    EXPECT_EQ(1u, loaded.trace().perspective().points().size());
    std::filesystem::remove(path);
}

TEST(PerspectiveDocument, theFanStepIsUndoableSavedAndKeptWithNoPoints) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 612.0f, 792.0f);
    document.setPerspectiveStep(30.0);
    EXPECT_EQ(30.0, document.trace().perspective().step());
    document.undoStack().undo();
    EXPECT_EQ(PerspectiveRig::kDefaultStep, document.trace().perspective().step());
    document.undoStack().redo();
    EXPECT_THROW(document.setPerspectiveStep(std::nan("")), std::runtime_error);

    const std::filesystem::path path = curvytest::tempFile("curvyPerspectiveStep.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    EXPECT_EQ(30.0, reopened.trace().perspective().step());
    std::filesystem::remove(path);
}

TEST(PerspectiveDocument, editsUndoSaveAndSnap) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 612.0f, 792.0f);
    EXPECT_EQ(0u, document.addVanishingPoint(500.0, 100.0));
    EXPECT_EQ(1u, document.addVanishingPoint(-200.0, 140.0));
    EXPECT_EQ(100.0, document.trace().perspective().points()[1].y);
    EXPECT_THROW(document.setVanishingPoint(5, 0.0, 0.0), std::runtime_error);

    document.setVanishingPoint(0, 500.0, 120.0);
    EXPECT_EQ(120.0, document.trace().perspective().horizon());
    document.undoStack().undo();
    EXPECT_EQ(100.0, document.trace().perspective().horizon());
    document.undoStack().redo();
    EXPECT_EQ(120.0, document.trace().perspective().horizon());

    const curvy::SnapResult onHorizon = curvy::Snapper(document).snap(BLPoint(300.0, 124.0), 1.0);
    EXPECT_EQ(curvy::SnapResult::Kind::Guide, onHorizon.kind);
    EXPECT_EQ(120.0, onHorizon.point.y);
    const curvy::SnapResult onPoint = curvy::Snapper(document).snap(BLPoint(503.0, 118.0), 1.0);
    EXPECT_EQ(500.0, onPoint.point.x);
    EXPECT_EQ(120.0, onPoint.point.y);

    const std::filesystem::path path = curvytest::tempFile("curvyPerspective.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    EXPECT_EQ(document.trace().perspective(), reopened.trace().perspective());
    std::filesystem::remove(path);

    EXPECT_TRUE(document.clearPerspective());
    EXPECT_FALSE(document.clearPerspective());
    EXPECT_FALSE(curvy::Snapper(document).snap(BLPoint(300.0, 124.0), 1.0).snapped());
}

namespace {

    class PerspectiveToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Perspective", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void drag(double x1, double y1, double x2, double y2) {
            window().pressed(pen_, at(x1, y1), newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), at((x1 + x2) / 2.0, (y1 + y2) / 2.0), newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), at(x2, y2), newui::mbmLeftButton, 0);
            canvas().onMouseUp(canvas(), at(x2, y2), newui::mbmLeftButton, 0);
        }
        const curvy::PerspectiveRig& rig() { return window().document().trace().perspective(); }

        newui::PenState pen_;
    };

}

TEST_F(PerspectiveToolTest, clicksPlaceAndDragsMoveVanishingPointsInOneUndoStepEach) {
    window().runCommand("tool.tracePerspective");
    const std::size_t nodesBefore = window().document().network().nodeCount();
    drag(300.0, 200.0, 300.0, 200.0);
    ASSERT_EQ(1u, rig().points().size());
    EXPECT_NEAR(300.0, rig().points()[0].x, 0.6);
    EXPECT_NEAR(200.0, rig().points()[0].y, 0.6);

    drag(500.0, 260.0, 500.0, 260.0);
    ASSERT_EQ(1u, rig().points().size()) << "a press on empty canvas leaves a finished setup alone";
    EXPECT_NEAR(300.0, rig().points()[0].x, 0.6);
    window().document().addVanishingPoint(500.0, 260.0);
    ASSERT_EQ(2u, rig().points().size());
    EXPECT_NEAR(rig().points()[0].y, rig().points()[1].y, 1e-9) << "the second point is put on the horizon";

    drag(300.0, 200.0, 280.0, 240.0);
    ASSERT_EQ(2u, rig().points().size()) << "a press on a point moves it instead of adding one";
    EXPECT_NEAR(280.0, rig().points()[0].x, 0.6);
    EXPECT_NEAR(240.0, rig().horizon(), 0.6);
    window().document().undoStack().undo();
    EXPECT_NEAR(200.0, rig().horizon(), 0.6);
    EXPECT_EQ(nodesBefore, window().document().network().nodeCount());
}

TEST_F(PerspectiveToolTest, aLineDraggedNearTheRayToAVanishingPointLocksOntoIt) {
    window().document().addVanishingPoint(500.0, 100.0);
    window().runCommand("tool.traceLine");
    drag(100.0, 300.0, 300.0, 203.0);
    ASSERT_EQ(1u, window().document().trace().items().size());
    const TraceItem& item = window().document().trace().items()[0];
    const double cross = item.width * -200.0 - item.height * 400.0;
    EXPECT_NEAR(0.0, cross / std::hypot(item.width, item.height) / std::hypot(400.0, 200.0), 1e-6) << "the line points at (500, 100)";
    EXPECT_GT(item.width, 100.0);

    drag(100.0, 300.0, 300.0, 280.0);
    ASSERT_EQ(2u, window().document().trace().items().size());
    EXPECT_NEAR(280.0, window().document().trace().items()[1].endY(), 0.6) << "far from the ray: free";
}

// ---- The setup picker, the setup box and the guide styles (docs/perspective-setup.md) ----

TEST(PerspectiveGizmo, everyKindAndVariantMakesItsPointsAroundTheAnchor) {
    const BLPoint anchor(300.0, 400.0);
    EXPECT_TRUE(curvy::PerspectiveGizmo::setup(0, 1, anchor, 1.0).empty());
    EXPECT_TRUE(curvy::PerspectiveGizmo::setup(4, 1, anchor, 1.0).empty());
    EXPECT_TRUE(curvy::PerspectiveGizmo::setup(2, 4, anchor, 1.0).empty());
    EXPECT_TRUE(curvy::PerspectiveGizmo::setup(2, 1, anchor, 0.0).empty());
    for (int kind = 1; kind <= 3; ++kind) {
        for (int variant = 1; variant <= 3; ++variant) {
            const std::vector<BLPoint> points = curvy::PerspectiveGizmo::setup(kind, variant, anchor, 1.0);
            ASSERT_EQ(std::size_t(kind), points.size());
            PerspectiveRig rig;
            ASSERT_TRUE(rig.setPoints(points));
            const curvy::PerspectiveGizmo::Layout layout = curvy::PerspectiveGizmo(rig, anchor, 1.0).layout();
            EXPECT_TRUE(layout.valid) << kind << "/" << variant;
            EXPECT_FALSE(layout.faces.empty());
        }
    }
    const double above = curvy::PerspectiveGizmo::setup(2, 1, anchor, 1.0)[0].y, level = curvy::PerspectiveGizmo::setup(2, 2, anchor, 1.0)[0].y,
                 below = curvy::PerspectiveGizmo::setup(2, 3, anchor, 1.0)[0].y;
    EXPECT_LT(above, anchor.y) << "eye above the box: the horizon is above its centre";
    EXPECT_EQ(anchor.y, level);
    EXPECT_GT(below, anchor.y);
    EXPECT_NEAR(2.0 * (anchor.x - curvy::PerspectiveGizmo::setup(2, 1, anchor, 1.0)[0].x), anchor.x - curvy::PerspectiveGizmo::setup(2, 1, anchor, 2.0)[0].x, 1e-9)
        << "sizes are pixels times the scale";
}

TEST(PerspectiveGizmo, threePointCentreOfVisionIsTheOrthocenterAndStaysInsideTheTriangle) {
    const BLPoint anchor(300.0, 400.0);
    for (int variant = 1; variant <= 3; ++variant) {
        PerspectiveRig rig;
        rig.setPoints(curvy::PerspectiveGizmo::setup(3, variant, anchor, 1.0));
        const curvy::PerspectiveGizmo::Layout layout = curvy::PerspectiveGizmo(rig, anchor, 1.0).layout();
        ASSERT_TRUE(layout.centre.has_value());
        EXPECT_NEAR(anchor.x, layout.centre->x, 1e-9);
        EXPECT_NEAR(anchor.y, layout.centre->y, 1e-9) << "the box is drawn round the centre of vision";
        const std::vector<BLPoint>& p = rig.points();
        EXPECT_NEAR(0.0, (anchor.x - p[0].x) * (p[2].x - p[1].x) + (anchor.y - p[0].y) * (p[2].y - p[1].y), 1e-6) << "the altitude from L is perpendicular to R-V";
        EXPECT_LT(std::abs(anchor.y - rig.horizon()), std::abs(p[2].y - rig.horizon())) << "inside the triangle: an acute one";
        EXPECT_EQ(variant == 3, p[2].y < rig.horizon()) << "looking up puts the vertical point above the horizon";
    }
}

TEST(PerspectiveGizmo, dragsMoveOnePointOrBothAndThreePointKeepsTheBoxWhereItIs) {
    const BLPoint anchor(300.0, 400.0);
    PerspectiveRig two;
    two.setPoints(curvy::PerspectiveGizmo::setup(2, 1, anchor, 1.0));
    const curvy::PerspectiveGizmo gizmo2(two, anchor, 1.0);
    const std::vector<BLPoint> left = gizmo2.dragged(curvy::PerspectiveGizmo::Side::Left, false, 2.0);
    EXPECT_NEAR(2.0 * (anchor.x - two.points()[0].x), anchor.x - left[0].x, 1e-9);
    EXPECT_EQ(two.points()[1].x, left[1].x) << "the left face leaves the right point alone";
    const std::vector<BLPoint> right = gizmo2.dragged(curvy::PerspectiveGizmo::Side::Right, false, 0.8);
    EXPECT_EQ(two.points()[0].x, right[0].x);
    EXPECT_NEAR(0.8 * (two.points()[1].x - anchor.x), right[1].x - anchor.x, 1e-9);
    const std::vector<BLPoint> both = gizmo2.dragged(curvy::PerspectiveGizmo::Side::Top, false, 2.0);
    EXPECT_LT(both[0].x, two.points()[0].x);
    EXPECT_GT(both[1].x, two.points()[1].x);
    EXPECT_EQ(two.points()[0].x, gizmo2.dragged(curvy::PerspectiveGizmo::Side::Left, true, 2.0)[0].x) << "the secondary button needs the vertical point";
    EXPECT_NEAR(curvy::PerspectiveGizmo::kMinDistance, anchor.x - gizmo2.dragged(curvy::PerspectiveGizmo::Side::Left, false, 0.0001)[0].x, 1e-9)
        << "never closer than the minimum";

    PerspectiveRig three;
    three.setPoints(curvy::PerspectiveGizmo::setup(3, 1, anchor, 1.0));
    const curvy::PerspectiveGizmo gizmo3(three, anchor, 1.0);
    for (const auto side : {curvy::PerspectiveGizmo::Side::Left, curvy::PerspectiveGizmo::Side::Right, curvy::PerspectiveGizmo::Side::Top}) {
        PerspectiveRig moved;
        moved.setPoints(gizmo3.dragged(side, false, 1.3));
        const curvy::PerspectiveGizmo::Layout layout = curvy::PerspectiveGizmo(moved, anchor, 1.0).layout();
        ASSERT_TRUE(layout.centre.has_value());
        EXPECT_NEAR(anchor.y, layout.centre->y, 1e-6) << "the centre of vision stays under the box, so the horizon moves";
    }
    PerspectiveRig nearer;
    nearer.setPoints(gizmo3.dragged(curvy::PerspectiveGizmo::Side::None, true, 0.0001));
    const double least = curvy::PerspectiveGizmo::minVertical(anchor.x - nearer.points()[0].x, nearer.points()[1].x - anchor.x);
    EXPECT_NEAR(least, std::abs(nearer.points()[2].y - nearer.horizon()), 1e-6) << "the vertical point stops where the triangle would stop being acute";
    PerspectiveRig wide;
    wide.setPoints(gizmo3.dragged(curvy::PerspectiveGizmo::Side::Top, false, 100.0));
    const curvy::PerspectiveGizmo::Layout layout = curvy::PerspectiveGizmo(wide, anchor, 1.0).layout();
    EXPECT_LT(std::abs(layout.centre->y - wide.horizon()), std::abs(wide.points()[2].y - wide.horizon())) << "the horizontal points stop short of an obtuse triangle";

    PerspectiveRig one;
    one.setPoints(curvy::PerspectiveGizmo::setup(1, 2, anchor, 1.0));
    const std::vector<BLPoint> shifted = curvy::PerspectiveGizmo(one, anchor, 1.0).moved(BLPoint(10.0, -20.0));
    EXPECT_EQ(one.points()[0].x + 10.0, shifted[0].x);
    EXPECT_EQ(one.points()[0].y - 20.0, shifted[0].y);
}

TEST(PerspectiveRigStyle, theStyleIsSavedUndoableAndEveryStylePaints) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 612.0f, 792.0f);
    EXPECT_EQ(PerspectiveRig::GuideStyle::Active, document.trace().perspective().guideStyle());
    document.setupPerspective(3, 1, 300.0, 400.0, 1.0);
    document.setPerspectiveStyle(PerspectiveRig::GuideStyle::Cone);
    EXPECT_EQ(PerspectiveRig::GuideStyle::Cone, document.trace().perspective().guideStyle());
    document.undoStack().undo();
    EXPECT_EQ(PerspectiveRig::GuideStyle::Active, document.trace().perspective().guideStyle());
    document.undoStack().redo();

    const std::filesystem::path path = curvytest::tempFile("curvyPerspectiveStyle.curvy");
    ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    auto& reopened = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(reopened.load(path.u8string())) << reopened.lastError();
    EXPECT_EQ(PerspectiveRig::GuideStyle::Cone, reopened.trace().perspective().guideStyle());
    ASSERT_EQ(3u, reopened.trace().perspective().points().size());
    for (std::size_t i = 0; i < 3; ++i) {
        EXPECT_NEAR(document.trace().perspective().points()[i].x, reopened.trace().perspective().points()[i].x, 1e-3) << "the file keeps a few decimals";
        EXPECT_NEAR(document.trace().perspective().points()[i].y, reopened.trace().perspective().points()[i].y, 1e-3);
    }
    std::filesystem::remove(path);

    EXPECT_EQ(5u, PerspectiveRig::guideStyleNames().size());
    BLImage image(300, 300, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    const BLPoint pointer(150.0, 120.0), aim(150.0, 150.0);
    for (std::size_t style = 0; style < PerspectiveRig::kGuideStyleCount; ++style) {
        PerspectiveRig rig = document.trace().perspective();
        rig.setGuideStyle(PerspectiveRig::GuideStyle(style));
        rig.setActive(1);
        rig.paint(ctx, BLPoint(0.0, 0.0), 0.5, 1, &pointer, &aim);
        rig.paint(ctx, BLPoint(0.0, 0.0), 0.5, PerspectiveRig::kNone, nullptr, nullptr);
    }
    ctx.end();
}

TEST(PerspectiveDocument, aSetupRigsFanSnapsLikeAHandPlacedOne) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 612.0f, 792.0f);
    document.setupPerspective(2, 2, 300.0, 400.0, 1.0);
    const BLPoint left = document.trace().perspective().points()[0];
    constexpr double kPi = 3.14159265358979323846;
    const double angle = 30.0 * kPi / 180.0;   // a multiple of the default 15 degrees
    const BLPoint onLine(left.x + 200.0 * std::cos(angle), left.y + 200.0 * std::sin(angle));
    const BLPoint nudged(onLine.x - 2.0 * std::sin(angle), onLine.y + 2.0 * std::cos(angle));   // 2 points off the line, across it
    const curvy::SnapResult onFan = curvy::Snapper(document).snap(nudged, 1.0);
    ASSERT_TRUE(onFan.snapped()) << "within reach of a fan line";
    EXPECT_NEAR(0.0, std::abs((onFan.point.x - left.x) * std::sin(angle) - (onFan.point.y - left.y) * std::cos(angle)), 1e-6) << "on the line";
    for (std::size_t style = 0; style < curvy::PerspectiveRig::kGuideStyleCount; ++style) {
        document.setPerspectiveStyle(curvy::PerspectiveRig::GuideStyle(style));
        EXPECT_TRUE(curvy::Snapper(document).snap(nudged, 1.0).snapped()) << "style " << style;
    }
}

TEST(PerspectiveRigStyle, theActivePointIsClampedAndNotPartOfTheRigsValue) {
    PerspectiveRig rig;
    EXPECT_EQ(0u, rig.active());
    rig.add(BLPoint(0.0, 0.0));
    rig.add(BLPoint(10.0, 0.0));
    rig.setActive(5);
    EXPECT_EQ(1u, rig.active());
    PerspectiveRig other = rig;
    other.setActive(0);
    EXPECT_EQ(rig, other) << "which point is active is where the user is working, not part of the rig";
    other.setGuideStyle(PerspectiveRig::GuideStyle::Rays);
    EXPECT_NE(rig, other);
}

TEST(PerspectiveDocument, aSetupIsOneUndoStepAndBadOnesAreRefused) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perspective", 612.0f, 792.0f);
    document.setPerspectiveStep(30.0);
    document.setupPerspective(2, 2, 300.0, 400.0, 1.0);
    ASSERT_EQ(2u, document.trace().perspective().points().size());
    EXPECT_EQ(30.0, document.trace().perspective().step()) << "a setup keeps the spacing";
    document.setupPerspective(3, 3, 300.0, 400.0, 1.0);
    ASSERT_EQ(3u, document.trace().perspective().points().size());
    document.undoStack().undo();
    EXPECT_EQ(2u, document.trace().perspective().points().size());
    document.undoStack().undo();
    EXPECT_TRUE(document.trace().perspective().empty());
    EXPECT_THROW(document.setupPerspective(0, 1, 0.0, 0.0, 1.0), std::runtime_error);
    EXPECT_THROW(document.setupPerspective(1, 9, 0.0, 0.0, 1.0), std::runtime_error);
    EXPECT_THROW(document.setupPerspective(1, 1, std::nan(""), 0.0, 1.0), std::runtime_error);
    EXPECT_THROW(document.setupPerspective(1, 1, 0.0, 0.0, 0.0), std::runtime_error);
    EXPECT_THROW(document.setPerspectivePoints({BLPoint(0, 0), BLPoint(1, 1), BLPoint(2, 2), BLPoint(3, 3)}), std::runtime_error);
    EXPECT_THROW(document.setPerspectiveActive(0), std::runtime_error) << "no point to be active";

    document.setupPerspective(2, 1, 300.0, 400.0, 1.0);
    document.setPerspectiveActive(1);
    EXPECT_EQ(1u, document.trace().perspective().active());
    document.undoStack().undo();
    EXPECT_TRUE(document.trace().perspective().empty()) << "choosing the active point is not an undo step";
}

TEST_F(PerspectiveToolTest, aTraceRectangleCornerSnapsToTheFanOfASetupRig) {
    window().document().setupPerspective(2, 2, 300.0, 400.0, 1.0);
    const BLPoint left = rig().points()[0];
    constexpr double kPi = 3.14159265358979323846;
    const double angle = 30.0 * kPi / 180.0;
    const BLPoint target(left.x + 250.0 * std::cos(angle), left.y + 250.0 * std::sin(angle));
    window().runCommand("tool.traceRect");
    drag(60.0, 100.0, target.x - 2.0 * std::sin(angle), target.y + 2.0 * std::cos(angle));
    ASSERT_EQ(1u, window().document().trace().items().size());
    const TraceItem& item = window().document().trace().items()[0];
    const BLPoint corner(item.x + item.width, item.y + item.height);
    EXPECT_NEAR(0.0, std::abs((corner.x - left.x) * std::sin(angle) - (corner.y - left.y) * std::cos(angle)), 1e-3) << "the corner is on the fan line";
}

TEST_F(PerspectiveToolTest, theToolOffersThePickerWhenThereIsNoRigAndThePickMakesTheSetup) {
    EXPECT_FALSE(window().perspectivePicker().isOpen());
    window().runCommand("tool.tracePerspective");
    ASSERT_TRUE(window().perspectivePicker().isOpen()) << "an empty rig asks which setup";
    for (int kind = 1; kind <= 3; ++kind) {
        for (int variant = 1; variant <= 3; ++variant) {
            EXPECT_NE(nullptr, window().perspectivePicker().cell(kind, variant));
        }
    }
    window().perspectivePicker().pick(3, 1);
    EXPECT_FALSE(window().perspectivePicker().isOpen());
    ASSERT_EQ(3u, rig().points().size());
    auto* tool = static_cast<curvy::TracePerspectiveTool*>(window().tools().find("tracePerspective"));
    ASSERT_NE(nullptr, tool);
    EXPECT_TRUE(tool->boxShown());
    const curvy::PerspectiveGizmo::Layout layout = curvy::PerspectiveGizmo(rig(), tool->anchor(), 1.0 / double(canvas().zoom())).layout();
    ASSERT_TRUE(layout.centre.has_value());
    EXPECT_NEAR(tool->anchor().y, layout.centre->y, 1e-6) << "the box is round the middle of the canvas";

    window().document().undoStack().undo();
    EXPECT_TRUE(rig().empty());
    window().runCommand("tool.select");
    window().runCommand("tool.tracePerspective");
    EXPECT_TRUE(window().perspectivePicker().isOpen());
    window().perspectivePicker().close();
}

TEST_F(PerspectiveToolTest, thePickerIsAViewOfTheCanvasCentredThereAndItsCloseButtonGivesTheKeysBack) {
    curvy::PerspectivePicker& picker = window().perspectivePicker();
    EXPECT_EQ(picker.parent(), &canvas());
    EXPECT_EQ(canvas().findView("perspectivePicker"), &picker);
    EXPECT_FALSE(picker.isVisible());

    window().runCommand("tool.tracePerspective");
    ASSERT_TRUE(picker.isOpen());
    EXPECT_TRUE(picker.isVisible());
    const newui::Rect client = canvas().getClientBounds();
    const newui::Rect card = picker.bounds();
    EXPECT_GT(card.width(), 100.0f);
    EXPECT_NEAR(card.left() + card.width() * 0.5f, client.width() * 0.5f, 1.0f) << "centred across";
    EXPECT_TRUE(picker.contains(newui::Point(card.left() + 5.0f, card.top() + 5.0f)));
    EXPECT_FALSE(picker.contains(newui::Point(card.left() - 5.0f, card.top() - 5.0f)));

    auto* close = dynamic_cast<newui::ToolbarButton*>(picker.findView("pickerClose"));
    ASSERT_NE(close, nullptr);
    newui::RootView* root = canvas().rootView();
    ASSERT_NE(root, nullptr);
    root->setFocusedSubView(close);
    close->onClick(*close);
    EXPECT_FALSE(picker.isOpen());
    EXPECT_FALSE(picker.isVisible());
    EXPECT_TRUE(rig().empty()) << "closing chooses nothing";
    EXPECT_EQ(root->focusedSubView(), newui::UIInputManager::instance().resolveClickFocusTarget(&canvas()));
}

TEST_F(PerspectiveToolTest, draggingAFaceOfTheBoxMovesThePointItHeadsFor) {
    window().runCommand("tool.tracePerspective");
    window().perspectivePicker().pick(2, 1);
    auto* tool = static_cast<curvy::TracePerspectiveTool*>(window().tools().find("tracePerspective"));
    const std::vector<BLPoint> before = rig().points();
    const curvy::PerspectiveGizmo::Layout layout = curvy::PerspectiveGizmo(rig(), tool->anchor(), 1.0 / double(canvas().zoom())).layout();
    BLPoint inLeft;
    for (const auto& face : layout.faces) {
        if (face.side == curvy::PerspectiveGizmo::Side::Left) {
            inLeft = BLPoint((face.corners[0].x + face.corners[2].x) * 0.5, (face.corners[0].y + face.corners[2].y) * 0.5);
        }
    }
    window().pressed(pen_, at(inLeft.x, inLeft.y), newui::mbmLeftButton, 0);
    ASSERT_TRUE(tool->busy()) << "a press on a face starts the drag";
    const newui::Point start = at(inLeft.x, inLeft.y);
    canvas().onMouseMove(canvas(), newui::Point(start.x + 200.0f, start.y), newui::mbmLeftButton, 0);
    canvas().onMouseUp(canvas(), newui::Point(start.x + 200.0f, start.y), newui::mbmLeftButton, 0);
    ASSERT_EQ(2u, rig().points().size());
    EXPECT_LT(rig().points()[0].x, before[0].x) << "200 pixels right: twice as far";
    EXPECT_EQ(before[1].x, rig().points()[1].x);
    EXPECT_EQ(0u, rig().active()) << "the left face makes the left point the active one";
    window().document().undoStack().undo();
    EXPECT_EQ(before[0].x, rig().points()[0].x);
    EXPECT_EQ(before[1].x, rig().points()[1].x);
}

TEST_F(PerspectiveToolTest, fAndBAreItsOwnKeysNotTheCanvasTools) {
    auto* tool = static_cast<curvy::TracePerspectiveTool*>(window().tools().find("tracePerspective"));
    ASSERT_NE(tool, nullptr);
    const curvy::ToolKeyEvent f{newui::vkLetterF, 0}, b{newui::vkLetterB, 0};
    EXPECT_TRUE(tool->claimsKey(f));
    EXPECT_FALSE(tool->claimsKey(b)) << "no rig, no box to show";
    window().document().addVanishingPoint(50.0f, 40.0f);
    EXPECT_TRUE(tool->claimsKey(b));
    EXPECT_FALSE(tool->claimsKey(curvy::ToolKeyEvent{newui::vkLetterB, newui::kmShift}));
}

TEST_F(PerspectiveToolTest, theOptionsCardOffersSetupSpacingAndStyle) {
    window().document().setupPerspective(2, 1, 300.0, 400.0, 1.0);
    window().runCommand("options.tracePerspective");
    curvy::ToolOptionsCard& card = window().optionsCard();
    ASSERT_TRUE(card.isOpen());
    ASSERT_EQ(3u, card.rowCount());
    EXPECT_EQ(3.0, card.value(1)) << "15 degrees is the fourth spacing";
    card.apply(1, 1.0);
    EXPECT_EQ(5.0, rig().step());
    EXPECT_EQ(0.0, card.value(2));
    card.apply(2, double(int(curvy::PerspectiveRig::GuideStyle::Fade)));
    EXPECT_EQ(curvy::PerspectiveRig::GuideStyle::Fade, rig().guideStyle());
    window().document().undoStack().undo();
    EXPECT_EQ(curvy::PerspectiveRig::GuideStyle::Active, rig().guideStyle());
    window().document().undoStack().undo();
    EXPECT_EQ(PerspectiveRig::kDefaultStep, rig().step());
}
