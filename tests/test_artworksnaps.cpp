#include "curvy/document/artworksnaps.h"
#include "curvy/document/pathediting.h"
#include "curvy/document/picture.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/canvas/canvassnaps.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/ui/tools/pentool.h"
#include "curvy/ui/tools/selecttool.h"
#include "picturesamples.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <random>
#include <string>
#include <vector>

// Snapping to the artwork (docs/pen-plan.md, PI-28; TC-19).
namespace {

    using curvy::ArtworkSnaps;
    using curvy::NodeRef;
    using curvy::SnapOptions;
    using curvy::Snapper;
    using curvy::SnapResult;
    using Kind = curvy::SnapResult::Kind;

    curvy::SketchDocument::PathLook stroked() {
        curvy::SketchDocument::PathLook look;
        look.hasFill = false;
        look.hasStroke = true;
        return look;
    }

    class ArtworkSnapsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Artwork", 612.0f, 792.0f);
            document_.setArtboardRect(document_.activeArtboard(), BLRect(3000.0, 2000.0, 400.0, 300.0));   // out of the way
            document_.setGuidesVisible(true);
            layer_ = document_.addLayer();
        }

        NodeRef rect(float x, float y, float width, float height) {
            return document_.itemOf(document_.addShape(layer_, "rect", {{"x", x}, {"y", y}, {"width", width}, {"height", height}}, curvy::SketchDocument::PathLook()));
        }
        NodeRef path(const std::vector<curvy::SketchDocument::PathPoint>& points, bool closed = false, bool cubic = false) {
            return document_.itemOf(document_.addPath(layer_, points, closed, cubic, stroked()));
        }
        void look(bool locked = false) { snaps_.look(document_.artwork(), std::nullopt, locked); }
        SnapResult snap(double x, double y, double zoom = 1.0) {
            look(options_.lockedArtwork);
            return Snapper(document_, &options_, &snaps_).snapAligned(BLPoint(x, y), zoom);
        }
        static void expectHit(const SnapResult& got, Kind kind, double x, double y, double within = 1e-3) {
            EXPECT_EQ(SnapResult::kindName(got.kind), std::string(SnapResult::kindName(kind)));
            EXPECT_NEAR(got.point.x, x, within);
            EXPECT_NEAR(got.point.y, y, within);
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        ArtworkSnaps snaps_{document_};
        SnapOptions options_;
        NodeRef layer_;
    };

}

TEST_F(ArtworkSnapsTest, anchorsMidpointsAndPlacesOnAPathAreFound) {
    path({{100, 100}, {200, 140}, {300, 100}});
    expectHit(snap(203, 137), Kind::Anchor, 200, 140);
    expectHit(snap(152, 118), Kind::Midpoint, 150, 120);
    const SnapResult on = snap(175, 127);
    EXPECT_EQ(on.kind, Kind::Path);
    EXPECT_NEAR(on.point.y, 100.0 + (on.point.x - 100.0) * 0.4, 1e-6) << "on the line between the first two";
    EXPECT_STREQ(SnapResult::labelOf(Kind::Path), "on path");
    EXPECT_STREQ(SnapResult::labelOf(Kind::Align), "aligned");
    EXPECT_STREQ(SnapResult::labelOf(Kind::Center), "centre");
}

TEST_F(ArtworkSnapsTest, aCurveIsFollowedAndItsHandlesAreNoTargets) {
    path({{100, 100}, {100, 40}, {200, 40}, {200, 100}}, false, true);
    expectHit(snap(150, 58), Kind::Midpoint, 150, 55);
    EXPECT_NE(snap(100, 41).kind, Kind::Anchor) << "a handle";
    const SnapResult on = snap(113, 76);
    EXPECT_EQ(on.kind, Kind::Path);
    EXPECT_LT(std::hypot(on.point.x - 113, on.point.y - 76), 8.0);
}

TEST_F(ArtworkSnapsTest, theBoxOfAShapeGivesCornersEdgeMidpointsAndItsCentre) {
    document_.addCircle(layer_, 200.0f, 200.0f, 50.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    expectHit(snap(152, 153), Kind::Corner, 150, 150, 0.2);
    expectHit(snap(203, 202), Kind::Center, 200, 200, 0.2);
    expectHit(snap(202, 147), Kind::Midpoint, 200, 150, 0.2);
    for (const ArtworkSnaps::Target& target : snaps_.targets()) {
        EXPECT_NE(target.kind, ArtworkSnaps::Kind::Anchor) << "the corners of the polygon a circle is drawn as are not its anchors";
    }
}

TEST_F(ArtworkSnapsTest, targetsAreWhereATurnedGroupShowsThem) {
    const NodeRef object = path({{10, 20}, {110, 20}, {110, 80}});
    const NodeRef group = document_.groupItems({object, rect(200, 20, 40, 40)});
    ASSERT_TRUE(group.valid());
    document_.setObjectTransform(group, {{"tx", 300.0f}, {"ty", 50.0f}, {"rot", 30.0f}, {"sx", 2.0f}, {"sy", 2.0f}, {"px", 0.0f}, {"py", 0.0f}});
    // (110, 20) scaled by 2, turned by 30 degrees, moved.
    const double c = std::cos(30.0 / 57.29577951308232), s = std::sin(30.0 / 57.29577951308232);
    const auto shown = [&](double x, double y) { return BLPoint(300.0 + 2.0 * (x * c - y * s), 50.0 + 2.0 * (x * s + y * c)); };
    const BLPoint anchor = shown(110, 20), middle = shown(60, 20);
    expectHit(snap(anchor.x + 3, anchor.y - 2), Kind::Anchor, anchor.x, anchor.y, 0.01);
    expectHit(snap(middle.x - 3, middle.y + 2), Kind::Midpoint, middle.x, middle.y, 0.01);
}

TEST_F(ArtworkSnapsTest, aTextGivesItsBaselineAndTheEndsOfIt) {
    const NodeRef text = document_.addText(layer_, "Snap", 100.0f, 300.0f, "", 48.0f, curvy::SketchDocument::PathLook());
    ASSERT_TRUE(text.valid());
    expectHit(snap(98, 302), Kind::Baseline, 100, 300, 0.01);
    look();
    const auto line = std::find_if(snaps_.segments().begin(), snaps_.segments().end(),
                                   [](const ArtworkSnaps::Segment& each) { return each.kind == ArtworkSnaps::Kind::Baseline; });
    ASSERT_NE(line, snaps_.segments().end());
    const double third = line->curve[0].x + (line->curve[3].x - line->curve[0].x) * 0.3;
    options_.smartGuides = false;
    const SnapResult on = snap(third, 303);
    EXPECT_EQ(on.kind, Kind::Baseline);
    EXPECT_NEAR(on.point.y, 300.0, 0.01);
    for (const ArtworkSnaps::Target& target : snaps_.targets()) {
        EXPECT_NE(target.kind, ArtworkSnaps::Kind::Anchor) << "the points of the letters are left out";
    }
}

TEST_F(ArtworkSnapsTest, aPictureGivesItsCornersAndCentre) {
    const std::string bytes(reinterpret_cast<const char*>(samples::kJpeg), sizeof(samples::kJpeg));
    const curvy::PictureHandle picture = curvy::pictures::add(bytes, "a picture");
    ASSERT_NE(picture, nullptr);
    document_.addImage(layer_, picture, BLRect(100, 100, 80, 40));
    expectHit(snap(103, 98), Kind::Corner, 100, 100);
    expectHit(snap(182, 143), Kind::Corner, 180, 140);
    expectHit(snap(141, 122), Kind::Center, 140, 120);
}

TEST_F(ArtworkSnapsTest, anAnchorGoesBeforeANearerMidpointAndAPointBeforeThePath) {
    path({{100, 100}, {112, 100}});   // the midpoint is at 106
    expectHit(snap(105, 101), Kind::Anchor, 100, 100);
    path({{300, 100}, {400, 100}});
    expectHit(snap(306, 100), Kind::Anchor, 300, 100);
    EXPECT_EQ(snap(325, 103).kind, Kind::Path);
}

TEST_F(ArtworkSnapsTest, ofTwoAnchorsTheNearerOneWins) {
    path({{100, 100}, {100, 300}});
    path({{106, 100}, {106, 300}});
    expectHit(snap(102, 100), Kind::Anchor, 100, 100);
    expectHit(snap(104, 100), Kind::Anchor, 106, 100);
}

TEST_F(ArtworkSnapsTest, aGuideGoesFirstUnlessThePointIsOnIt) {
    path({{100, 100}, {200, 140}});
    document_.addGuide(true, 104.0);
    SnapResult hit = snap(102, 100);
    EXPECT_EQ(hit.point.x, 104.0) << "the guide, not the anchor beside it";
    document_.clearGuides();
    document_.addGuide(true, 100.0);
    expectHit(snap(102, 102), Kind::Anchor, 100, 100);
}

TEST_F(ArtworkSnapsTest, aSmartGuideHoldsOneAxisOrBoth) {
    path({{100, 100}, {130, 160}});
    path({{400, 300}, {430, 360}});
    SnapResult hit = snap(103, 400);
    expectHit(hit, Kind::Align, 100, 400);
    ASSERT_EQ(hit.references, 1);
    EXPECT_TRUE(hit.smart);
    EXPECT_NEAR(hit.reference.y, 160.0, 1e-3) << "of those in line the nearest: the corner of its box";

    hit = snap(250, 303);
    expectHit(hit, Kind::Align, 250, 300);
    EXPECT_EQ(hit.references, 1);

    hit = snap(97, 297);
    expectHit(hit, Kind::Align, 100, 300);
    ASSERT_EQ(hit.references, 2);
    EXPECT_NEAR(hit.reference.x, 100.0, 1e-3);
    EXPECT_NEAR(hit.reference2.y, 300.0, 1e-3);
    options_.smartGuides = false;
    EXPECT_EQ(snap(97, 297).kind, Kind::None);
}

TEST_F(ArtworkSnapsTest, whatIsHeldOutIsNoTarget) {
    const NodeRef moved = path({{100, 100}, {200, 140}});
    path({{400, 300}, {500, 340}});
    look();
    {
        const curvy::SnapHold hold(&snaps_, {moved});
        const Snapper snapper(document_, &options_, &snaps_);
        EXPECT_EQ(snapper.snapAligned(BLPoint(102, 101), 1.0).kind, Kind::None);
        EXPECT_EQ(snapper.snap(BLPoint(402, 301), 1.0).kind, Kind::Anchor);
        EXPECT_TRUE(snaps_.held());
    }
    EXPECT_FALSE(snaps_.held());
    EXPECT_EQ(snap(102, 101).kind, Kind::Anchor) << "released, it is one again";

    const NodeRef group = document_.groupItems({moved});
    look();
    const curvy::SnapHold hold(&snaps_, {group});
    EXPECT_EQ(Snapper(document_, &options_, &snaps_).snap(BLPoint(102, 101), 1.0).kind, Kind::None) << "in the group that moves";
}

TEST_F(ArtworkSnapsTest, ofAnEditedPathOnlyTheOtherAnchorsAndTheirSegmentsStay) {
    const NodeRef edited = path({{100, 100}, {200, 140}, {300, 100}, {400, 140}});
    look();
    const curvy::SnapHold hold(&snaps_, {}, {{*curvy::pathShapeOf(document_, edited), {1}}});
    const Snapper snapper(document_, &options_, &snaps_);
    EXPECT_EQ(snapper.snap(BLPoint(201, 141), 1.0).kind, Kind::None) << "the anchor that moves";
    EXPECT_EQ(snapper.snap(BLPoint(150, 120), 1.0).kind, Kind::None) << "a segment that moves with it";
    EXPECT_EQ(snapper.snap(BLPoint(302, 101), 1.0).kind, Kind::Anchor);
    EXPECT_EQ(snapper.snap(BLPoint(351, 121), 1.0).kind, Kind::Midpoint);
}

TEST_F(ArtworkSnapsTest, hiddenArtworkIsNoTargetAndLockedArtworkOnlyWhenAsked) {
    path({{100, 100}, {200, 140}});
    document_.setObjectLocked(layer_, true);
    EXPECT_EQ(snap(102, 101).kind, Kind::None);
    options_.lockedArtwork = true;
    EXPECT_EQ(snap(102, 101).kind, Kind::Anchor);
    document_.setObjectVisible(layer_, false);
    EXPECT_EQ(snap(102, 101).kind, Kind::None);
}

TEST_F(ArtworkSnapsTest, theOptionsAndTheKindsLimitWhatIsFound) {
    path({{100, 100}, {200, 140}});
    options_.artwork = false;
    EXPECT_EQ(snap(102, 101).kind, Kind::Align) << "smart guides have their own switch";
    options_.smartGuides = false;
    EXPECT_EQ(snap(102, 101).kind, Kind::None);
    options_ = SnapOptions();
    options_.enabled = false;
    EXPECT_EQ(snap(102, 101).kind, Kind::None);
    options_ = SnapOptions();
    look();
    Snapper snapper(document_, &options_, &snaps_);
    snapper.setKinds(SnapResult::bit(Kind::Midpoint));
    EXPECT_EQ(snapper.snapAligned(BLPoint(102, 101), 1.0).kind, Kind::None);
    EXPECT_EQ(snapper.snapAligned(BLPoint(152, 121), 1.0).kind, Kind::Midpoint);
}

TEST_F(ArtworkSnapsTest, theReachIsEightPixelsOnScreen) {
    path({{100, 100}, {200, 140}});
    options_.smartGuides = false;
    EXPECT_EQ(snap(93, 100).kind, Kind::Anchor);
    EXPECT_EQ(snap(91, 100).kind, Kind::None);
    EXPECT_EQ(snap(93, 100, 2.0).kind, Kind::None);
    EXPECT_EQ(snap(85, 100, 0.5).kind, Kind::Anchor);
}

TEST_F(ArtworkSnapsTest, aMovedShapeLinesUpBeforeItSlidesAlongAPath) {
    path({{100, 100}, {500, 180}});
    path({{300, 300}, {340, 330}});
    look();
    const Snapper snapper(document_, &options_, &snaps_);
    const Snapper::MoveResult moved = snapper.move({BLPoint(0, 0)}, BLPoint(302, 143), 1.0);
    EXPECT_EQ(moved.hit.kind, Kind::Midpoint) << "a point goes first";
    const Snapper::MoveResult lined = snapper.move({BLPoint(0, 0)}, BLPoint(338, 151), 1.0);
    EXPECT_EQ(lined.hit.kind, Kind::Align);
    EXPECT_NEAR(lined.delta.x, 340.0, 1e-3);
    options_.smartGuides = false;
    EXPECT_EQ(snapper.move({BLPoint(0, 0)}, BLPoint(338, 151), 1.0).hit.kind, Kind::Path);
}

// ---- The index ----

namespace {

    // Keyed shapes strewn over 5000 x 5000: triangles of lines and closed curves.
    jitnodes::GeometryHandle strewn(std::size_t count, unsigned seed) {
        std::mt19937 random(seed);
        std::uniform_real_distribution<float> place(0.0f, 5000.0f), size(4.0f, 30.0f);
        auto geometry = std::make_shared<jitnodes::Geometry>();
        std::vector<BLPoint> points;
        std::vector<jitnodes::Primitive> primitives;
        for (std::size_t i = 0; i < count; ++i) {
            const float x = place(random), y = place(random), r = size(random);
            jitnodes::Primitive primitive;
            primitive.start = std::uint32_t(points.size());
            primitive.closed = true;
            if (i % 2 == 0) {
                points.insert(points.end(), {BLPoint(x, y), BLPoint(x + r, y + r / 3), BLPoint(x + r / 4, y + r)});
            } else {
                primitive.kind = jitnodes::PrimKind::cubic;
                points.insert(points.end(), {BLPoint(x, y), BLPoint(x + r, y - r), BLPoint(x + r, y), BLPoint(x + r, y + r), BLPoint(x, y + 2 * r), BLPoint(x - r, y + r)});
            }
            primitive.count = std::uint32_t(points.size()) - primitive.start;
            primitives.push_back(primitive);
        }
        geometry->resizePoints(points.size());
        float* x = geometry->x();
        float* y = geometry->y();
        for (std::size_t i = 0; i < points.size(); ++i) {
            x[i] = float(points[i].x);
            y[i] = float(points[i].y);
        }
        for (std::size_t i = 0; i < primitives.size(); ++i) {
            geometry->addShapePrimitive(primitives[i], std::to_string(900000 + i));
        }
        return geometry;
    }

    double between(const BLPoint& a, const BLPoint& b) { return std::hypot(a.x - b.x, a.y - b.y); }

    bool isPoint(ArtworkSnaps::Kind kind) { return kind != ArtworkSnaps::Kind::Midpoint && kind != ArtworkSnaps::Kind::Path; }

}

TEST_F(ArtworkSnapsTest, theIndexFindsWhatAScanOfEveryTargetFinds) {
    snaps_.look(strewn(4000, 7), std::nullopt, false);
    ASSERT_GT(snaps_.targets().size(), 20000u);
    std::mt19937 random(11);
    std::uniform_real_distribution<double> place(-50.0, 5050.0), reaches(1.0, 60.0);
    std::map<std::string, int> found;
    for (int i = 0; i < 1500; ++i) {
        const BLPoint at(place(random), place(random));
        const double reach = reaches(random);
        double point = reach, midpoint = reach, path = reach, x = reach, y = reach;
        bool anyPoint = false, anyMidpoint = false, anyPath = false, anyX = false, anyY = false;
        for (const ArtworkSnaps::Target& target : snaps_.targets()) {
            const double d = between(target.at, at);
            if (isPoint(target.kind)) {
                anyPoint = anyPoint || d <= reach;
                point = std::min(point, d);
            } else {
                anyMidpoint = anyMidpoint || d <= reach;
                midpoint = std::min(midpoint, d);
            }
            if (ArtworkSnaps::linesUp(target.kind)) {
                anyX = anyX || std::abs(target.at.x - at.x) <= reach;
                anyY = anyY || std::abs(target.at.y - at.y) <= reach;
                x = std::min(x, std::abs(target.at.x - at.x));
                y = std::min(y, std::abs(target.at.y - at.y));
            }
        }
        for (const ArtworkSnaps::Segment& segment : snaps_.segments()) {
            const double left = std::min({segment.curve[0].x, segment.curve[1].x, segment.curve[2].x, segment.curve[3].x});
            const double right = std::max({segment.curve[0].x, segment.curve[1].x, segment.curve[2].x, segment.curve[3].x});
            if (left > at.x + reach || right < at.x - reach) {
                continue;
            }
            const double d = between(ArtworkSnaps::nearestOn(segment, at), at);
            anyPath = anyPath || d <= reach;
            path = std::min(path, d);
        }
        const auto nearest = snaps_.pointNear(at, reach);
        ASSERT_EQ(nearest.has_value(), anyPoint || anyMidpoint) << i;
        if (nearest) {
            EXPECT_EQ(isPoint(nearest->kind), anyPoint) << i;
            EXPECT_NEAR(nearest->distance, anyPoint ? point : midpoint, 1e-9) << i;
            ++found["point"];
        }
        const auto onPath = snaps_.pathNear(at, reach);
        ASSERT_EQ(onPath.has_value(), anyPath) << i;
        if (onPath) {
            EXPECT_NEAR(onPath->distance, path, 1e-9) << i;
            ++found["path"];
        }
        const auto upright = snaps_.lineNear(at, reach, true), level = snaps_.lineNear(at, reach, false);
        ASSERT_EQ(upright.has_value(), anyX) << i;
        ASSERT_EQ(level.has_value(), anyY) << i;
        if (upright) {
            EXPECT_NEAR(std::abs(upright->at.x - at.x), x, 1e-9) << i;
        }
        if (level) {
            EXPECT_NEAR(std::abs(level->at.y - at.y), y, 1e-9) << i;
        }
    }
    EXPECT_GT(found["point"], 300);
    EXPECT_GT(found["path"], 300);
}

TEST_F(ArtworkSnapsTest, aLookupIsQuickWithFiftyThousandShapes) {
    const jitnodes::GeometryHandle artwork = strewn(50000, 3);
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::duration time) { return std::chrono::duration<double, std::milli>(time).count(); };
    const Clock::time_point from = Clock::now();
    snaps_.look(artwork, std::nullopt, false);
    const double build = ms(Clock::now() - from);
    const Snapper snapper(document_, &options_, &snaps_);
    std::mt19937 random(5);
    std::uniform_real_distribution<double> place(0.0, 5000.0);
    std::vector<double> times;
    for (int i = 0; i < 2000; ++i) {
        const BLPoint at(place(random), place(random));
        const Clock::time_point start = Clock::now();
        snapper.snapAligned(at, 1.0);
        times.push_back(ms(Clock::now() - start));
    }
    std::sort(times.begin(), times.end());
    const double median = times[times.size() / 2], high = times[times.size() * 99 / 100];
    std::cout << "[ perf     ] 50000 shapes, " << snaps_.targets().size() << " targets, " << snaps_.segments().size() << " segments: index " << build
              << " ms; a snap " << median << " ms, 99% under " << high << " ms, longest " << times.back() << " ms\n";
#ifdef NDEBUG
    EXPECT_LT(high, 2.0);
#endif
}

// ---- The tools ----

namespace {

    // A rectangle from (100, 100) to (200, 160) and an open path through (300, 300), (400, 340) and (500, 300).
    class SnapToolsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Snaps", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = document().addLayer();
            rect_ = document().itemOf(document().addShape(layer_, "rect", {{"x", 100.0f}, {"y", 100.0f}, {"width", 100.0f}, {"height", 60.0f}}, curvy::SketchDocument::PathLook()));
            line_ = document().itemOf(document().addPath(layer_, {{300, 300}, {400, 340}, {500, 300}}, false, false, stroked()));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        newui::UndoStack& undo() { return document().undoStack(); }
        template <typename T>
        T& tool(const char* id) { return static_cast<T&>(*window().tools().find(id)); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void press(double x, double y, std::uint32_t keys = 0) { window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void release(double x, double y, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void drag(double x0, double y0, double x1, double y1, std::uint32_t keys = 0) {
            press(x0, y0, 0);
            moveTo((x0 + x1) / 2.0, (y0 + y1) / 2.0, keys);
            moveTo(x1, y1, keys);
            release(x1, y1, keys);
        }
        BLPoint anchor(const NodeRef& item, std::size_t number) {
            const curvy::PathShape shape = curvy::pathShapeOf(document(), item).value();
            return shape.shown(shape.points.anchor(*shape.points.find(number)).at);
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

        newui::PenState pen_;
        NodeRef layer_, rect_, line_;
    };

}

TEST_F(SnapToolsTest, thePenLandsOnAnAnchorAndWithCtrlWhereThePointerIs) {
    window().runCommand("tool.pen");
    press(203, 163);
    release(203, 163);
    press(303, 420, newui::kmCtrl);
    release(303, 420, newui::kmCtrl);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkReturn));
    const NodeRef made = document().itemOf(selection().primary());
    ASSERT_NE(made, rect_);
    expectAt(anchor(made, 0), 200, 160);
    expectAt(anchor(made, 1), 303, 420, 0.8);
}

TEST_F(SnapToolsTest, directSelectDropsAnAnchorOnTheMidpointOfAnotherPath) {
    window().runCommand("tool.directSelect");
    auto& direct = tool<curvy::DirectSelectTool>("directSelect");
    const std::size_t steps = undo().depth();
    press(300, 300);
    moveTo(220, 200);
    moveTo(203, 133);
    EXPECT_EQ(direct.snapped().kind, Kind::Midpoint);
    release(203, 133);
    expectAt(anchor(line_, 0), 200, 130);
    EXPECT_EQ(direct.snapped().kind, Kind::None);
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();
    expectAt(anchor(line_, 0), 300, 300);
    drag(300, 300, 203, 133, newui::kmCtrl);
    expectAt(anchor(line_, 0), 203, 133, 0.8);
    EXPECT_GT(std::abs(anchor(line_, 0).x - 200.0), 1.5) << "Ctrl: nothing pulls it";
}

TEST_F(SnapToolsTest, directSelectLinesAnAnchorUpWithTheOtherOnesOfItsPathButNotWithItself) {
    window().runCommand("tool.directSelect");
    drag(400, 340, 420, 303);
    expectAt(anchor(line_, 1), 420, 300, 0.8);
    EXPECT_NEAR(anchor(line_, 1).y, 300.0, 0.01);
    const BLPoint was = anchor(line_, 1);
    drag(was.x, was.y, was.x, was.y + 60);
    drag(was.x, was.y + 60, was.x + 5, was.y + 55);
    EXPECT_GT(std::abs(anchor(line_, 1).y - (was.y + 60)), 3.0) << "where it was does not hold it";
}

// The end of a handle (PI-29).
TEST_F(SnapToolsTest, directSelectPutsTheEndOfAHandleOnTheArtwork) {
    window().runCommand("tool.directSelect");
    auto& direct = tool<curvy::DirectSelectTool>("directSelect");
    const auto out = [&]() {
        const curvy::PathShape shape = curvy::pathShapeOf(document(), line_).value();
        return shape.shown(shape.points.anchor(*shape.points.find(0)).out);
    };
    press(300, 300, newui::kmAlt);   // pulled out of a corner
    moveTo(270, 240, newui::kmAlt);
    moveTo(203, 163, newui::kmAlt);
    EXPECT_EQ(direct.snapped().kind, Kind::Corner);
    release(203, 163, newui::kmAlt);
    expectAt(out(), 200, 160);
    expectAt(anchor(line_, 0), 300, 300);

    drag(200, 160, 203, 103);   // and dragged by its end
    expectAt(out(), 200, 100);
    drag(200, 100, 203, 133, newui::kmCtrl);
    expectAt(out(), 203, 133, 0.8);
    EXPECT_GT(std::abs(out().x - 200.0), 1.5) << "Ctrl: nothing pulls it";
    const BLPoint was = out();
    drag(was.x, was.y, 304, 296);
    EXPECT_GT(std::hypot(out().x - 300.0, out().y - 300.0), 2.0) << "not onto its own anchor";
}

TEST_F(SnapToolsTest, aHandleWithShiftStopsWhereItsRayMeetsTheArtwork) {
    window().settings().snap.smartGuides = false;
    window().settings().snap.artboards = false;
    document().addPath(layer_, {{100, 420}, {500, 420}}, false, false, stroked());
    window().runCommand("tool.directSelect");
    press(300, 300, newui::kmAlt);
    moveTo(300, 380, newui::kmAlt | newui::kmShift);
    moveTo(303, 416, newui::kmAlt | newui::kmShift);
    release(303, 416, newui::kmAlt | newui::kmShift);
    const curvy::PathShape shape = curvy::pathShapeOf(document(), line_).value();
    expectAt(shape.shown(shape.points.anchor(*shape.points.find(0)).out), 300, 420);
}

TEST_F(SnapToolsTest, thePenPutsTheEndsOfHandlesOnTheArtworkThroughATurnedGroup) {
    const NodeRef group = document().groupItems({rect_, line_});
    ASSERT_EQ(document().transformItems({group}, jitnodes::Matrix2D::rotation(0.3), "Turn", curvy::TransformMode::Object).changed, 1);
    line_ = document().itemsOf(group).back();   // it has a new id in the group
    ASSERT_TRUE(selection().enterGroup(group));
    const BLPoint middle = anchor(line_, 1), end = anchor(line_, 2);
    window().settings().snap.smartGuides = false;
    window().runCommand("tool.pen");
    auto& pen = tool<curvy::PenTool>("pen");
    press(150, 600);
    moveTo(200, 560);
    moveTo(middle.x + 3, middle.y - 2);
    EXPECT_EQ(pen.snapped().kind, Kind::Anchor);
    release(middle.x + 3, middle.y - 2);
    expectAt(pen.drawn().back().out, middle.x, middle.y);
    press(100, 700);
    moveTo(110, 690);
    moveTo(153, 603);
    release(153, 603);
    const BLPoint first = pen.drawn().front().at;
    expectAt(pen.drawn().back().out, first.x, first.y);
    EXPECT_TRUE(canvas().filterKey(0, newui::vkReturn));

    // Out of the end of a path that is drawn on, whose own anchor holds nothing.
    selection().enterGroup(group);
    press(end.x, end.y);
    moveTo(end.x + 20, end.y + 20);
    moveTo(middle.x + 3, middle.y - 2);
    release(middle.x + 3, middle.y - 2);
    ASSERT_TRUE(pen.drawing());
    expectAt(pen.drawn().back().out, middle.x, middle.y);
    expectAt(pen.drawn().back().at, end.x, end.y);
    pen.stepDrawing(false);

    // With Alt out of an anchor of a path.
    press(middle.x, middle.y, newui::kmAlt);
    moveTo(middle.x + 20, middle.y + 20, newui::kmAlt);
    moveTo(end.x + 2, end.y + 3, newui::kmAlt);
    release(end.x + 2, end.y + 3, newui::kmAlt);
    const curvy::PathShape shape = curvy::pathShapeOf(document(), line_).value();
    expectAt(shape.shown(shape.points.anchor(*shape.points.find(1)).out), end.x, end.y);
    expectAt(anchor(line_, 1), middle.x, middle.y);
}

TEST_F(SnapToolsTest, selectMovesAShapeLevelWithAnother) {
    window().runCommand("tool.select");
    press(130, 130);
    moveTo(150, 200);
    moveTo(130, 275);   // its bottom comes to 305, near 300
    EXPECT_TRUE(tool<curvy::SelectTool>("select").dragging());
    release(130, 275);
    EXPECT_NEAR(box(rect_)[3], 300.0, 0.01) << "its bottom is level with the ends of the line";
    undo().undo();
    drag(130, 130, 130, 275, newui::kmCtrl);
    EXPECT_NEAR(box(rect_)[3], 305.0, 0.8);
}

TEST_F(SnapToolsTest, aScaleHandleSnapsOnTheAxisItMoves) {
    window().runCommand("tool.select");
    press(130, 130);
    release(130, 130);
    drag(200, 130, 297, 133);   // the right side, near x = 300
    std::array<double, 4> now = box(rect_);
    EXPECT_NEAR(now[2], 300.0, 0.05);
    EXPECT_NEAR(now[0], 100.0, 0.05);
    EXPECT_NEAR(now[3], 160.0, 0.05);
    undo().undo();
    drag(200, 160, 303, 303);   // the corner, onto the first anchor
    now = box(rect_);
    EXPECT_NEAR(now[2], 300.0, 0.05);
    EXPECT_NEAR(now[3], 300.0, 0.05);
}

TEST_F(SnapToolsTest, aGuideIsPulledOntoTheArtworkAndNotWithCtrl) {
    window().runCommand("view.toggleRulers");
    frame_.rootView().updateLayout();
    document().setGuidesVisible(true);
    const newui::Rect client = canvas().getClientBounds();
    const auto pull = [&](double x, double y, std::uint32_t keys) {
        window().pressed(pen_, newui::Point(client.left() + 300.0f, client.top() + 6.0f), newui::mbmLeftButton, 0);
        moveTo(x, y, keys);
        release(x, y, keys);
    };
    pull(250, 157, 0);
    ASSERT_EQ(document().guides().size(), 1u);
    EXPECT_NEAR(document().guides()[0].position, 160.0, 0.01);
    pull(250, 157, newui::kmCtrl);
    ASSERT_EQ(document().guides().size(), 2u);
    EXPECT_NEAR(document().guides()[1].position, 157.0, 0.8);
}

TEST_F(SnapToolsTest, theViewMenusSwitchesTurnItOff) {
    EXPECT_TRUE(window().settings().snap.artwork) << "on by default";
    EXPECT_TRUE(window().settings().snap.smartGuides);
    EXPECT_FALSE(window().settings().snap.lockedArtwork);
    window().runCommand("view.snapToArtwork");
    window().runCommand("view.smartGuides");
    EXPECT_FALSE(window().settings().snap.artwork);
    EXPECT_FALSE(window().settings().snap.smartGuides);
    window().runCommand("tool.directSelect");
    drag(300, 300, 203, 133);
    EXPECT_GT(std::abs(anchor(line_, 0).x - 200.0), 1.5);
}
