#include "curvy/document/pathediting.h"
#include "curvy/document/pointdimensions.h"
#include "curvy/ui/canvas/dimensionoverlay.h"
#include "curvy/ui/tools/dimensiontool.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <cmath>
#include <optional>

// The measurements of selected points (docs/pen-plan.md, PI-28).
namespace {

    using curvy::NodeRef;
    using curvy::PointDimension;
    using curvy::PointDimensions;
    using Kind = curvy::PointDimension::Kind;

    // A curve from (100, 100) to (200, 100) with handles up 60 at both ends, going on straight to (200, 200); a rectangle (300, 100, 100, 60).
    class PointDimensionsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Points", 612.0f, 792.0f);
            layer_ = document_.addLayer();
            curvy::SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            path_ = curvy::storedPathOf(document_, document_.addPath(layer_, {{100, 100}, {100, 40}, {200, 40}, {200, 100}, {200, 100}, {200, 200}, {200, 200}}, false, true, look));
            const NodeRef rect = document_.addShape(layer_, "rect", {{"x", 300.0f}, {"y", 100.0f}, {"width", 100.0f}, {"height", 60.0f}}, curvy::SketchDocument::PathLook());
            rect_ = curvy::pathShapeOf(document_, rect)->node;
        }
        void select(const NodeRef& node, const std::set<std::size_t>& anchors) {
            selection_.selectNodes({document_.itemOf(node)}, curvy::SelectionModel::Combine::Replace);
            selection_.setPoints({{node, anchors}});
        }
        std::optional<PointDimension> item(Kind kind, bool out = true) {
            for (const PointDimension& each : dimensions_.compute()) {
                if (each.kind == kind && (kind == Kind::SegmentLength || each.out == out)) {
                    return each;
                }
            }
            return std::nullopt;
        }
        curvy::PathAnchor anchor(const NodeRef& node, std::size_t number) {
            const curvy::PathShape shape = curvy::pathShapeOf(document_, node).value();
            curvy::PathAnchor found = shape.points.anchor(*shape.points.find(number));
            for (BLPoint* point : {&found.at, &found.in, &found.out}) {
                *point = shape.shown(*point);
            }
            return found;
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        curvy::SelectionModel selection_{&document_};
        PointDimensions dimensions_{document_, selection_};
        NodeRef layer_, path_, rect_;
    };

}

TEST_F(PointDimensionsTest, aSegmentIsMeasuredAlongTheCurveAndHandlesByAngleAndLength) {
    EXPECT_TRUE(dimensions_.compute().empty());
    select(path_, {1, 2});
    EXPECT_NEAR(item(Kind::SegmentLength)->value, 100.0, 1e-6);
    select(path_, {0, 1});
    const double length = item(Kind::SegmentLength)->value;
    double walked = 0.0;
    BLPoint last(100, 100);
    for (int i = 1; i <= 20000; ++i) {
        const double t = i / 20000.0, u = 1.0 - t;
        const BLPoint at(100 * (u * u * u + 3 * u * u * t) + 200 * (3 * u * t * t + t * t * t), 100 * (u * u * u + t * t * t) + 40 * (3 * u * u * t + 3 * u * t * t));
        walked += std::hypot(at.x - last.x, at.y - last.y);
        last = at;
    }
    EXPECT_NEAR(length, walked, 1e-4);
    EXPECT_NEAR(item(Kind::HandleAngle)->value, 90.0, 1e-6) << "up is 90 degrees";
    EXPECT_NEAR(item(Kind::HandleLength)->value, 60.0, 1e-6);
    select(path_, {0, 1, 2});
    EXPECT_FALSE(item(Kind::HandleAngle).has_value()) << "too many to read";
    select(path_, {0, 2});
    EXPECT_FALSE(item(Kind::SegmentLength).has_value()) << "no segment joins them";
}

TEST_F(PointDimensionsTest, aLengthMovesTheFarAnchorAlongItsLineInOneStep) {
    select(path_, {1, 2});
    const std::size_t steps = document_.undoStack().depth();
    ASSERT_TRUE(dimensions_.apply(*item(Kind::SegmentLength), 150.0)) << dimensions_.message();
    EXPECT_NEAR(anchor(path_, 2).at.y, 250.0, 1e-3);
    EXPECT_NEAR(anchor(path_, 1).at.y, 100.0, 1e-6);
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Segment Length");

    select(path_, {0, 1});
    for (const double wanted : {180.0, 130.0}) {
        ASSERT_TRUE(dimensions_.apply(*item(Kind::SegmentLength), wanted)) << dimensions_.message();
        EXPECT_NEAR(item(Kind::SegmentLength)->value, wanted, 1e-2);
        EXPECT_NEAR(anchor(path_, 1).at.y, 100.0, 1e-3) << "along the line between the two";
        EXPECT_NEAR(anchor(path_, 0).at.x, 100.0, 1e-6);
    }
    const std::string graph = document_.graphToText();
    EXPECT_FALSE(dimensions_.apply(*item(Kind::SegmentLength), 5.0)) << "its handles are longer than that";
    EXPECT_FALSE(dimensions_.message().empty());
    EXPECT_FALSE(dimensions_.apply(*item(Kind::SegmentLength), 0.0));
    EXPECT_EQ(document_.graphToText(), graph);
}

TEST_F(PointDimensionsTest, anAngleTurnsAHandleAndALengthKeepsItsDirection) {
    select(path_, {0});
    const std::size_t steps = document_.undoStack().depth();
    ASSERT_TRUE(dimensions_.apply(*item(Kind::HandleAngle), 0.0));
    EXPECT_NEAR(anchor(path_, 0).out.x, 160.0, 1e-3);
    EXPECT_NEAR(anchor(path_, 0).out.y, 100.0, 1e-3);
    ASSERT_TRUE(dimensions_.apply(*item(Kind::HandleLength), 30.0));
    EXPECT_NEAR(anchor(path_, 0).out.x, 130.0, 1e-3);
    EXPECT_EQ(document_.undoStack().depth(), steps + 2);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Handle Length");
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_NEAR(anchor(path_, 0).out.y, 40.0, 1e-3);
}

TEST_F(PointDimensionsTest, aLiveShapeStaysLive) {
    select(rect_, {0, 1});
    const std::optional<PointDimension> length = item(Kind::SegmentLength);
    ASSERT_TRUE(length.has_value());
    const std::size_t steps = document_.undoStack().depth();
    ASSERT_TRUE(dimensions_.apply(*length, length->value + 25.0)) << dimensions_.message();
    EXPECT_NEAR(item(Kind::SegmentLength)->value, length->value + 25.0, 1e-3);
    EXPECT_EQ(document_.node(rect_).typeName(), "rect");
    EXPECT_TRUE(curvy::editNodeOf(document_, rect_).valid());
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    document_.undoStack().undo();
    EXPECT_NEAR(item(Kind::SegmentLength)->value, length->value, 1e-3);
}

TEST_F(PointDimensionsTest, theValuesAreThoseOfTheDocumentThroughAScaledLayer) {
    document_.setObjectTransform(layer_, {{"sx", 2.0f}, {"sy", 2.0f}, {"px", 0.0f}, {"py", 0.0f}, {"rot", 90.0f}});
    select(path_, {1, 2});
    EXPECT_NEAR(item(Kind::SegmentLength)->value, 200.0, 1e-3);
    ASSERT_TRUE(dimensions_.apply(*item(Kind::SegmentLength), 100.0));
    EXPECT_NEAR(item(Kind::SegmentLength)->value, 100.0, 1e-3);
    select(path_, {0});
    EXPECT_NEAR(item(Kind::HandleAngle)->value, 0.0, 1e-3) << "up, turned a quarter clockwise";
    ASSERT_TRUE(dimensions_.apply(*item(Kind::HandleAngle), 45.0));
    EXPECT_NEAR(item(Kind::HandleAngle)->value, 45.0, 1e-3);
    EXPECT_NEAR(item(Kind::HandleLength)->value, 120.0, 1e-2);
}

// ---- The tool ----

namespace {

    class PointDimensionToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Points", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            const NodeRef layer = document().addLayer();
            curvy::SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            path_ = curvy::storedPathOf(document(), document().addPath(layer, {{100, 100}, {100, 40}, {200, 40}, {200, 100}}, false, true, look));
            window().runCommand("tool.directSelect");
            click(150, 55);   // the segment: its two anchors
            window().runCommand("tool.dimension");
        }
        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::DimensionOverlay& overlay() { return static_cast<curvy::DimensionTool&>(*window().tools().find("dimension")).dimensions(); }
        void click(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            press(newui::Point(float(p.x), float(p.y)));
            release(newui::Point(float(p.x), float(p.y)));
        }
        void press(const newui::Point& p) { window().pressed(pen_, p, newui::mbmLeftButton, 0); }
        void moveTo(const newui::Point& p) { canvas().onMouseMove(canvas(), p, newui::mbmLeftButton, 0); }
        void release(const newui::Point& p) { canvas().onMouseUp(canvas(), p, newui::mbmLeftButton, 0); }
        curvy::DimensionOverlay::Label label(Kind kind) {
            for (const curvy::DimensionOverlay::Label& each : overlay().labels()) {
                if (each.point && each.point->kind == kind) {
                    return each;
                }
            }
            ADD_FAILURE() << "no such label";
            return {};
        }
        static newui::Point centreOf(const newui::Rect& r) { return newui::Point(r.left() + r.width() * 0.5f, r.top() + r.height() * 0.5f); }

        newui::PenState pen_;
        NodeRef path_;
    };

}

TEST_F(PointDimensionToolTest, thePointsAreLabelledAndTypedValuesAreOneStepEach) {
    ASSERT_EQ(selection().points().size(), 1u);
    EXPECT_EQ(overlay().labels().size(), 5u) << "the length, and two handles' angle and length";
    EXPECT_EQ(label(Kind::HandleAngle).text, "90\xC2\xB0");
    EXPECT_EQ(label(Kind::HandleLength).text, "60 px");
    const std::size_t steps = document().undoStack().depth();

    ASSERT_TRUE(overlay().beginEdit(centreOf(label(Kind::SegmentLength).rect)));
    ASSERT_TRUE(overlay().commitEdit("200 px"));
    EXPECT_NEAR(label(Kind::SegmentLength).point->value, 200.0, 0.01);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);

    ASSERT_TRUE(overlay().beginEdit(centreOf(label(Kind::HandleAngle).rect)));
    EXPECT_EQ(overlay().editText(), "90\xC2\xB0");
    ASSERT_TRUE(overlay().commitEdit("45"));
    EXPECT_NEAR(label(Kind::HandleAngle).point->value, 45.0, 0.01);
    EXPECT_EQ(document().undoStack().depth(), steps + 2);

    ASSERT_TRUE(overlay().beginEdit(centreOf(label(Kind::HandleAngle).rect)));
    EXPECT_FALSE(overlay().commitEdit("wide"));
    EXPECT_EQ(document().undoStack().depth(), steps + 2);
}

TEST_F(PointDimensionToolTest, draggingALabelScrubsItAsOneStep) {
    const std::size_t steps = document().undoStack().depth();
    const newui::Point from = centreOf(label(Kind::SegmentLength).rect);
    const double was = label(Kind::SegmentLength).point->value;
    press(from);
    moveTo(newui::Point(from.x + 20.0f, from.y));
    moveTo(newui::Point(from.x + 40.0f, from.y));
    release(newui::Point(from.x + 40.0f, from.y));
    EXPECT_GT(label(Kind::SegmentLength).point->value, was + 5.0);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
}

TEST_F(PointDimensionToolTest, escapeLeavesThePointsAndThenTheSelection) {
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_TRUE(selection().points().empty());
    EXPECT_FALSE(selection().empty());
    ASSERT_FALSE(overlay().labels().empty());
    EXPECT_FALSE(overlay().labels().front().point.has_value()) << "the shape's own sizes";
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_TRUE(selection().empty());
}
