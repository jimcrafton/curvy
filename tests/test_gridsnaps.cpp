#include "curvy/document/pathediting.h"
#include "curvy/document/snapper.h"
#include "curvy/services/commandregistry.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/ui/tools/pentool.h"
#include "curvy/ui/tools/selecttool.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

// Snapping to the grid (TC-20).
namespace {

    using curvy::NodeRef;
    using curvy::Snapper;
    using curvy::SnapOptions;
    using curvy::SnapResult;
    using curvy::TraceItem;
    using Kind = curvy::SnapResult::Kind;

    constexpr double kGrid = 50.0;

    bool onGrid(double value, double within = 0.01) { return std::abs(value - std::round(value / kGrid) * kGrid) < within; }

    // Only the grid snaps.
    SnapOptions gridOnly() {
        SnapOptions on;
        on.artwork = on.smartGuides = on.guides = on.artboards = on.lineUp = on.perspective = false;
        on.grid = true;
        on.gridSize = kGrid;
        return on;
    }

    class GridSnapperTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Grid", 612.0f, 792.0f);
            document_.setGuidesVisible(true);
        }
        SnapResult snap(double x, double y, double zoom = 1.0) { return Snapper(document_, &options_).snapAligned(BLPoint(x, y), zoom); }
        static void expectHit(const SnapResult& got, Kind kind, double x, double y) {
            EXPECT_EQ(std::string(SnapResult::kindName(got.kind)), SnapResult::kindName(kind));
            EXPECT_NEAR(got.point.x, x, 1e-6);
            EXPECT_NEAR(got.point.y, y, 1e-6);
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        SnapOptions options_ = gridOnly();
    };

    // A rectangle from (100, 100) to (200, 160) and an open path through (300, 300), (400, 340) and (500, 300), in a group that is turned and
    // being edited; only the grid snaps.
    class GridToolsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Grid", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().settings().snap = gridOnly();
            const NodeRef layer = document().addLayer();
            curvy::SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            rect_ = document().itemOf(document().addShape(layer, "rect", {{"x", 100.0f}, {"y", 100.0f}, {"width", 100.0f}, {"height", 60.0f}}, curvy::SketchDocument::PathLook()));
            line_ = document().itemOf(document().addPath(layer, {{300, 300}, {400, 340}, {500, 300}}, false, false, look));
            group_ = document().groupItems({rect_, line_});
            EXPECT_EQ(document().transformItems({group_}, jitnodes::Matrix2D::rotation(0.3), "Turn", curvy::TransformMode::Object).changed, 1);
            const std::vector<NodeRef> inside = document().itemsOf(group_);   // they have new ids in the group
            ASSERT_EQ(inside.size(), 2u);
            rect_ = inside[0];
            line_ = inside[1];
            EXPECT_TRUE(selection().enterGroup(group_));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        const curvy::TraceLayer& trace() { return document().trace(); }
        template <typename T>
        T& tool(const char* id) { return static_cast<T&>(*window().tools().find(id)); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void press(double x, double y, std::uint32_t keys = 0) { window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void release(double x, double y, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void click(double x, double y) {
            press(x, y);
            release(x, y);
        }
        void drag(double x0, double y0, double x1, double y1, std::uint32_t keys = 0) {
            press(x0, y0);
            moveTo((x0 + x1) / 2.0, (y0 + y1) / 2.0, keys);
            moveTo(x1, y1, keys);
            release(x1, y1, keys);
        }
        curvy::PathShape shape(const NodeRef& item) { return curvy::pathShapeOf(document(), item).value(); }
        const curvy::PathAnchor& part(const curvy::PathShape& found, std::size_t number) { return found.points.anchor(*found.points.find(number)); }
        BLPoint anchor(const NodeRef& item, std::size_t number) {
            const curvy::PathShape found = shape(item);
            return found.shown(part(found, number).at);
        }
        void expectAt(const BLPoint& got, double x, double y, double within = 0.01) {
            EXPECT_NEAR(got.x, x, within);
            EXPECT_NEAR(got.y, y, within);
        }
        std::array<double, 4> box(const NodeRef& item) {
            std::array<double, 4> b{};
            EXPECT_TRUE(document().itemsBox({item}, b[0], b[1], b[2], b[3]));
            return b;
        }
        // A side or the middle of the box is on one of the grid's lines.
        static bool lineUp(double low, double high) { return onGrid(low, 0.05) || onGrid(high, 0.05) || onGrid((low + high) / 2.0, 0.05); }
        NodeRef newest() { return document().itemsOf(group_).back(); }

        newui::PenState pen_;
        NodeRef group_, rect_, line_;
    };

}

TEST_F(GridSnapperTest, aPointGoesToTheNearestLinesOnEachAxis) {
    expectHit(snap(103, 197), Kind::Grid, 100, 200);
    expectHit(snap(103, 225), Kind::Grid, 100, 225);
    expectHit(snap(-52, 225), Kind::Grid, -50, 225);
    EXPECT_FALSE(snap(125, 225).snapped());
    EXPECT_FALSE(snap(105, 225, 4.0).snapped()) << "the reach is in screen pixels";
    EXPECT_STREQ(SnapResult::labelOf(Kind::Grid), "grid");
    EXPECT_STREQ(SnapResult::kindName(Kind::Grid), "grid");
}

TEST_F(GridSnapperTest, itIsOffByDefaultAndWithTheMasterSwitch) {
    EXPECT_FALSE(SnapOptions().grid);
    options_.enabled = false;
    EXPECT_FALSE(snap(103, 197).snapped());
    options_ = gridOnly();
    options_.grid = false;
    EXPECT_FALSE(snap(103, 197).snapped());
    options_.grid = true;
    options_.gridSize = 0.0;
    EXPECT_FALSE(snap(103, 197).snapped());
}

TEST_F(GridSnapperTest, itCountsFromWhereTheRulersDo) {
    document_.setArtboardRect(document_.activeArtboard(), BLRect(20.0, 30.0, 400.0, 300.0));
    expectHit(snap(123, 77), Kind::Grid, 120, 80);
    Snapper held(document_, &options_);
    held.leaveOutArtboard(document_.activeArtboard());
    document_.setArtboardRect(document_.activeArtboard(), BLRect(45.0, 55.0, 400.0, 300.0));
    expectHit(held.snapAligned(BLPoint(123, 77), 1.0), Kind::Grid, 120, 80);
}

TEST_F(GridSnapperTest, aGuideInReachGoesFirstOnItsAxis) {
    options_.guides = true;
    document_.addGuide(true, 105.0);
    expectHit(snap(102, 197), Kind::Guide, 105, 200);
}

TEST_F(GridSnapperTest, itGoesAsAGuideDoesAgainstTheArtwork) {
    options_.artwork = true;
    document_.addPath(document_.addLayer(), {{104, 180}, {104, 240}}, false, false, curvy::SketchDocument::PathLook());
    curvy::ArtworkSnaps snaps(document_);
    snaps.look(document_.artwork(), std::nullopt, false);
    EXPECT_NEAR(Snapper(document_, &options_, &snaps).snapAligned(BLPoint(103, 181), 1.0).point.x, 100.0, 1e-6);
}

TEST_F(GridSnapperTest, aRayStopsWhereItCrossesALine) {
    const double half = std::sqrt(0.5);
    const Snapper snapper(document_, &options_);
    expectHit(snapper.snapOnRay(BLPoint(10, 20), BLPoint(half, half), BLPoint(98, 108), 1.0), Kind::Grid, 100, 110);
    EXPECT_FALSE(snapper.snapOnRay(BLPoint(10, 20), BLPoint(1, 0), BLPoint(125, 20), 1.0).snapped());
}

TEST_F(GridSnapperTest, aGuideBeingPulledTakesOnlyItsOwnAxis) {
    const Snapper snapper(document_, &options_);
    EXPECT_NEAR(snapper.snapAxis(BLPoint(103, 225), 1.0, true).point.x, 100.0, 1e-6);
    EXPECT_FALSE(snapper.snapAxis(BLPoint(103, 225), 1.0, false).snapped()) << "only the other axis has a line near";
}

TEST_F(GridSnapperTest, aMovedShapeTakesTheLinesOfTheCornerThatHasTwo) {
    // Its left top corner is 4 and 3 off; its right side only 1.
    const Snapper::MoveResult result = Snapper(document_, &options_).move({BLPoint(0, 0), BLPoint(47, 20)}, BLPoint(104, 103), 1.0);
    EXPECT_NEAR(result.delta.x, 100.0, 1e-6);
    EXPECT_NEAR(result.delta.y, 100.0, 1e-6);
}

TEST_F(GridToolsTest, selectMovesAShapeOfTheGroupOntoTheGrid) {
    window().runCommand("tool.select");
    const std::array<double, 4> was = box(rect_);
    const double x = (was[0] + was[2]) / 2.0, y = (was[1] + was[3]) / 2.0;
    press(x, y);
    moveTo(x + 60, y + 50);
    moveTo(x + 113, y + 91);
    EXPECT_TRUE(tool<curvy::SelectTool>("select").dragging());
    release(x + 113, y + 91);
    const std::array<double, 4> now = box(rect_);
    EXPECT_GT(now[0], was[0] + 80.0);
    EXPECT_TRUE(lineUp(now[0], now[2]) || lineUp(now[1], now[3])) << now[0] << " " << now[1] << " " << now[2] << " " << now[3];
}

TEST_F(GridToolsTest, aScaleHandleOfAShapeOfTheGroupStopsOnALine) {
    window().runCommand("tool.select");
    std::array<double, 4> b = box(rect_);
    click((b[0] + b[2]) / 2.0, (b[1] + b[3]) / 2.0);
    const double right = std::round((b[2] + 60.0) / kGrid) * kGrid;
    drag(b[2], (b[1] + b[3]) / 2.0, right - 4.0, (b[1] + b[3]) / 2.0);
    const std::array<double, 4> now = box(rect_);
    EXPECT_NEAR(now[2], right, 0.6);
    EXPECT_NEAR(now[0], b[0], 0.6);
}

TEST_F(GridToolsTest, directSelectPutsAnAnchorAndTheEndOfAHandleOnTheGrid) {
    window().runCommand("tool.directSelect");
    const BLPoint was = anchor(line_, 1);
    press(was.x, was.y);
    moveTo(was.x + 20, was.y + 20);
    moveTo(303, 447);
    EXPECT_EQ(tool<curvy::DirectSelectTool>("directSelect").snapped().kind, Kind::Grid);
    release(303, 447);
    expectAt(anchor(line_, 1), 300, 450);

    press(300, 450, newui::kmAlt);
    moveTo(330, 460, newui::kmAlt);
    moveTo(397, 503, newui::kmAlt);
    EXPECT_EQ(tool<curvy::DirectSelectTool>("directSelect").snapped().kind, Kind::Grid);
    release(397, 503, newui::kmAlt);
    const curvy::PathShape made = shape(line_);
    expectAt(made.shown(part(made, 1).out), 400, 500);
}

TEST_F(GridToolsTest, thePenPutsAnchorsAndTheEndsOfHandlesOnTheGrid) {
    window().runCommand("tool.pen");
    click(103, 397);
    press(203, 453);
    moveTo(230, 460);
    moveTo(297, 503);
    EXPECT_EQ(tool<curvy::PenTool>("pen").snapped().kind, Kind::Grid);
    release(297, 503);
    click(403, 603);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkReturn));
    ASSERT_EQ(document().itemsOf(group_).size(), 3u) << "in the group";
    const curvy::PathShape made = shape(newest());
    expectAt(made.shown(part(made, 0).at), 100, 400);
    expectAt(made.shown(part(made, 1).at), 200, 450);
    expectAt(made.shown(part(made, 1).out), 300, 500);
    expectAt(made.shown(part(made, 2).at), 400, 600);
}

TEST_F(GridToolsTest, theShapeToolsStartAndEndOnTheGrid) {
    for (const char* id : {"tool.rect", "tool.line"}) {
        SCOPED_TRACE(id);
        window().runCommand(id);
        drag(103, 497, 253, 602);
        const curvy::PathShape made = shape(newest());
        const auto has = [&](double x, double y) {
            for (std::size_t i = 0; i < made.points.anchorCount(); ++i) {
                const BLPoint p = made.shown(part(made, i).at);
                if (std::hypot(p.x - x, p.y - y) < 0.05) {
                    return true;
                }
            }
            return false;
        };
        EXPECT_TRUE(has(100, 500));
        EXPECT_TRUE(has(250, 600));
    }
}

TEST_F(GridToolsTest, theTraceToolsDrawOnTheGrid) {
    window().runCommand("tool.traceRect");
    drag(103, 97, 203, 152);
    window().runCommand("tool.traceLine");
    drag(303, 97, 397, 153);
    window().runCommand("tool.tracePolyline");
    click(103, 297);
    click(203, 353);
    EXPECT_TRUE(window().tools().current()->keyDown({newui::vkReturn, 0}));
    window().runCommand("tool.traceArc");
    click(303, 297);
    click(353, 247);
    click(403, 303);
    ASSERT_EQ(trace().items().size(), 4u);
    EXPECT_EQ(trace().items()[0], TraceItem::rect(100, 100, 200, 150));
    EXPECT_EQ(trace().items()[1], TraceItem::line(300, 100, 400, 150));
    for (std::size_t i = 2; i < 4; ++i) {
        for (const auto& point : trace().items()[i].points) {
            EXPECT_TRUE(onGrid(point.x) && onGrid(point.y)) << i << ": " << point.x << ", " << point.y;
        }
    }
}

TEST_F(GridToolsTest, traceShapesAndVanishingPointsMoveOnTheGrid) {
    document().addTraceItem(TraceItem::rect(110, 110, 210, 210));
    window().runCommand("tool.traceSelect");
    drag(130, 110, 223, 303);
    EXPECT_TRUE(onGrid(trace().items()[0].x)) << trace().items()[0].x;
    EXPECT_TRUE(onGrid(trace().items()[0].y)) << trace().items()[0].y;
    window().runCommand("tool.tracePerspective");
    click(303, 597);
    ASSERT_EQ(trace().perspective().points().size(), 1u);
    EXPECT_NEAR(trace().perspective().points()[0].x, 300.0, 1e-6);
    EXPECT_NEAR(trace().perspective().points()[0].y, 600.0, 1e-6);
}

TEST_F(GridToolsTest, artboardsCamerasAndGuidesStopOnIt) {
    selection().clear();
    const NodeRef other = document().addArtboard(BLRect(20.0, 220.0, 200.0, 100.0));
    document().setActiveArtboard(document().artboards().front());
    window().runCommand("tool.artboard");
    const newui::Point corner = at(20, 220);
    const newui::Point name(corner.x + 6.0f, corner.y - 8.0f);
    const double zoom = double(canvas().zoom());
    const auto shifted = [&](double dx, double dy) { return newui::Point(name.x + float(dx * zoom), name.y + float(dy * zoom)); };
    window().pressed(pen_, name, newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), shifted(40, 40), newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), shifted(103, 97), newui::mbmLeftButton, 0);
    canvas().onMouseUp(canvas(), shifted(103, 97), newui::mbmLeftButton, 0);
    // The press made it the active one, so the grid counts from where it was.
    EXPECT_NEAR(document().artboard(other).rect.x, 120.0, 1e-3);
    EXPECT_NEAR(document().artboard(other).rect.y, 320.0, 1e-3);

    window().runCommand("view.toggleRulers");
    frame_.rootView().updateLayout();
    document().setActiveArtboard(document().artboards().front());
    document().setGuidesVisible(true);
    const newui::Rect client = canvas().getClientBounds();
    window().pressed(pen_, newui::Point(client.left() + 300.0f, client.top() + 6.0f), newui::mbmLeftButton, 0);
    moveTo(250, 457);
    release(250, 457);
    ASSERT_EQ(document().guides().size(), 1u);
    EXPECT_NEAR(document().guides()[0].position, 450.0, 0.01);
}

TEST_F(GridToolsTest, aCamerasFramingStopsOnIt) {
    selection().clear();
    window().runCommand("tool.select");
    window().runCommand("camera.add");
    const NodeRef camera = document().activeCamera();
    ASSERT_TRUE(camera.valid());
    selection().setTransformMode(curvy::TransformMode::Object);
    document().setCameraFraming(camera, BLPoint(306.0, 396.0), 2.0, 0.0);   // from (153, 198) to (459, 594)
    drag(153, 260, 195, 260);
    EXPECT_NEAR(document().camera(camera).centre.x, 347.0, 0.05) << "its right side on 500";
}

TEST_F(GridToolsTest, theCommandsTheMenuAndTheRingSwitchIt) {
    curvy::Settings& settings = window().settings();
    settings.snap.grid = false;
    EXPECT_FALSE(settings.gridShown());
    window().runCommand("view.toggleGrid");
    EXPECT_TRUE(settings.gridVisible);
    EXPECT_FALSE(settings.snap.grid) << "shown, not snapping";
    window().runCommand("view.toggleGrid");
    window().runCommand("view.snapToGrid");
    EXPECT_TRUE(settings.snap.grid);
    EXPECT_FALSE(settings.gridVisible);
    EXPECT_TRUE(settings.gridShown()) << "what snaps shows";

    const std::vector<curvy::PanelMenuEntry> menu = window().viewMenuEntries();
    for (const char* command : {"view.toggleGrid", "view.snapToGrid"}) {
        EXPECT_TRUE(window().commandWired(command)) << command;
        EXPECT_TRUE(std::any_of(menu.begin(), menu.end(), [&](const curvy::PanelMenuEntry& each) { return each.command == command; })) << command;
        window().runCommand("ring.rulers");
        const auto& slots = window().menu().ring().slots;
        EXPECT_TRUE(std::any_of(slots.begin(), slots.end(), [&](const curvy::RadialSlot& each) { return each.command == command; })) << command;
        window().menu().close();
    }
}

TEST_F(GridToolsTest, itIsDrawnAtItsSizeWhileItShows) {
    const auto painted = [this]() {
        const newui::Rect client = canvas().getClientBounds();
        BLImage image(int(client.width()), int(client.height()), BL_FORMAT_PRGB32);
        BLContext ctx(image);
        canvas().paint(ctx);
        ctx.end();
        return image;
    };
    const auto pixel = [](const BLImage& image, const newui::Point& p) {
        BLImageData data;
        image.get_data(&data);
        return *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + data.stride * int(p.y) + int(p.x) * 4);
    };
    const auto differs = [&](const BLImage& a, const BLImage& b, double x, double y) {
        for (float d : {-1.0f, 0.0f, 1.0f}) {
            const newui::Point p = at(x, y);
            if (pixel(a, newui::Point(p.x + d, p.y)) != pixel(b, newui::Point(p.x + d, p.y))) {
                return true;
            }
        }
        return false;
    };
    window().settings().snap.grid = false;
    const BLImage without = painted();
    window().settings().snap.grid = true;
    const BLImage with = painted();
    EXPECT_TRUE(differs(without, with, 100, 725)) << "a line";
    EXPECT_FALSE(differs(without, with, 125, 725)) << "between two";
}
