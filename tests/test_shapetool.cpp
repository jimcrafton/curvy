#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/ui/tools/shapetool.h"
#include "testsupport.h"

#include <jitnodes/core/matrix2d.h>

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <cmath>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

    using curvy::NodeRef;
    using jitnodes::Matrix2D;

    constexpr double kPi = 3.14159265358979323846;

    // TC-14: the Rectangle and Ellipse tools drag out a live shape (a rect / ellipse generator) into the drawing target.
    class ShapeToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Shapes", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().runCommand("tool.rect");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::ShapeTool& tool() { return static_cast<curvy::ShapeTool&>(*window().tools().current()); }
        newui::UndoStack& undo() { return document().undoStack(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void press(double x, double y, std::uint32_t keys = 0) { window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void release(double x, double y, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void drag(double x1, double y1, double x2, double y2, std::uint32_t keys = 0) {
            press(x1, y1, keys);
            moveTo((x1 + x2) / 2.0, (y1 + y2) / 2.0, keys);
            moveTo(x2, y2, keys);
            release(x2, y2, keys);
        }
        float param(const NodeRef& shape, const char* name) {
            const NodeRef generator = document().shapeGenerator(shape);
            EXPECT_TRUE(generator.valid());
            return generator.valid() ? document().node(generator).getFloat(name) : 0.0f;
        }
        // True when one of the shape's outline points lands within `tolerance` of `wanted` in the document.
        bool outlineReaches(const NodeRef& shape, const NodeRef& layer, const BLPoint& wanted, double tolerance = 0.6) {
            const Matrix2D toDocument = document().contentToDocument(layer);
            for (const auto& point : document().outlinePoints(shape)) {
                const auto [x, y] = toDocument.apply(point.x, point.y);
                if (std::hypot(x - wanted.x, y - wanted.y) <= tolerance) {
                    return true;
                }
            }
            return false;
        }

        newui::PenState pen_;
    };

}

TEST_F(ShapeToolTest, aDragAddsALiveRectangleAsOneUndoStepSelectedAndTheToolStays) {
    EXPECT_EQ(tool().id(), "rect");
    drag(100.0, 150.0, 300.0, 260.0, newui::kmCtrl);
    const NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).typeName(), "rect");
    EXPECT_EQ(document().node(document().itemOf(shape)).name(), "Rectangle1");
    EXPECT_EQ(curvy::objectLabel(document().node(document().itemOf(shape))), "Rectangle 1") << "TC-16: the label the Outline shows";
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).name(), "Rectangle1_geo");
    EXPECT_NEAR(param(shape, "x"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "y"), 150.0, 0.6);
    EXPECT_NEAR(param(shape, "width"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "height"), 110.0, 0.6);
    EXPECT_EQ(undo().undoDescription(), "Add Rectangle");
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{shape});
    EXPECT_EQ(window().tools().current()->id(), "rect") << "the tool stays, so several can be drawn in a row";

    drag(350.0, 150.0, 450.0, 200.0, newui::kmCtrl);
    EXPECT_EQ(document().node(document().shapeGenerator(tool().lastShape())).name(), "Rectangle2_geo");
    EXPECT_EQ(document().itemLabel(tool().lastShape()), "Rectangle 2");
    EXPECT_EQ(undo().undoDescription(), "Add Rectangle") << "the label is part of the one step";
    undo().undo();
    ASSERT_EQ(document().childrenOf().size(), 1u);
    EXPECT_EQ(document().itemsOf(document().childrenOf()[0]).size(), 1u) << "one undo takes the second shape and its label away";
}

TEST_F(ShapeToolTest, theFirstShapeMakesItsLayerInTheSameUndoStepAndUndoRedoAreExact) {
    ASSERT_TRUE(document().childrenOf().empty());
    const std::size_t steps = undo().depth();
    drag(100.0, 100.0, 200.0, 180.0, newui::kmCtrl);
    EXPECT_EQ(undo().depth(), steps + 1) << "the new layer and the shape are one step";
    ASSERT_EQ(document().childrenOf().size(), 1u);
    const NodeRef layer = document().childrenOf().front();
    ASSERT_EQ(document().itemsOf(layer).size(), 1u);

    undo().undo();
    EXPECT_TRUE(document().childrenOf().empty());
    undo().redo();
    ASSERT_EQ(document().childrenOf().size(), 1u);
    ASSERT_EQ(document().itemsOf(document().childrenOf().front()).size(), 1u);
    const NodeRef shape = document().itemsOf(document().childrenOf().front()).front();
    EXPECT_NEAR(param(shape, "width"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "height"), 80.0, 0.6);
}

TEST_F(ShapeToolTest, aPreviewChangesNothingAndEscapeDropsTheDrag) {
    const NodeRef layer = document().addLayer();
    const std::size_t steps = undo().depth();
    const std::size_t nodes = document().network().nodeCount();
    press(100.0, 100.0, newui::kmCtrl);
    moveTo(200.0, 160.0, newui::kmCtrl);
    EXPECT_TRUE(tool().busy());
    ASSERT_TRUE(tool().box().has_value());
    EXPECT_EQ(undo().depth(), steps) << "the preview is drawn in the overlay, not added";
    EXPECT_EQ(document().network().nodeCount(), nodes);
    EXPECT_EQ(tool().readout(), curvy::sizetext::format(document(), 100.0) + " \xC3\x97 " + curvy::sizetext::format(document(), 60.0));

    EXPECT_TRUE(tool().keyDown(curvy::ToolKeyEvent{newui::vkEscape, 0}));
    release(200.0, 160.0, newui::kmCtrl);
    EXPECT_EQ(undo().depth(), steps);
    EXPECT_TRUE(document().itemsOf(layer).empty());
    EXPECT_TRUE(tool().readout().empty());
}

TEST_F(ShapeToolTest, aClickOrATooSmallOrFlatDragAddsNothing) {
    const NodeRef layer = document().addLayer();
    drag(100.0, 100.0, 100.5, 100.5, newui::kmCtrl);
    EXPECT_TRUE(document().itemsOf(layer).empty()) << "a click";
    press(100.0, 100.0, newui::kmCtrl);
    release(101.0, 101.0, newui::kmCtrl);
    EXPECT_TRUE(document().itemsOf(layer).empty()) << "under the drag threshold";
    drag(100.0, 100.0, 300.0, 100.0, newui::kmCtrl);
    EXPECT_TRUE(document().itemsOf(layer).empty()) << "no height";
}

TEST_F(ShapeToolTest, shiftMakesASquareAndAltGrowsItFromTheCentre) {
    document().addLayer();
    drag(300.0, 300.0, 200.0, 250.0, newui::kmShift | newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    EXPECT_NEAR(param(shape, "width"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "height"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "x"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "y"), 200.0, 0.6);

    drag(400.0, 400.0, 450.0, 420.0, newui::kmAlt | newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_NEAR(param(shape, "x"), 350.0, 0.6);
    EXPECT_NEAR(param(shape, "y"), 380.0, 0.6);
    EXPECT_NEAR(param(shape, "width"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "height"), 40.0, 0.6);
}

TEST_F(ShapeToolTest, theEllipseFillsTheBoxAndShiftAltMakesACircleAboutThePress) {
    window().runCommand("tool.ellipse");
    EXPECT_EQ(tool().id(), "ellipse");
    document().addLayer();
    drag(100.0, 150.0, 300.0, 250.0, newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).name(), "Ellipse1_geo");
    EXPECT_EQ(undo().undoDescription(), "Add Ellipse");
    EXPECT_NEAR(param(shape, "cx"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "cy"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "rx"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "ry"), 50.0, 0.6);

    drag(400.0, 400.0, 450.0, 420.0, newui::kmShift | newui::kmAlt | newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_NEAR(param(shape, "cx"), 400.0, 0.6);
    EXPECT_NEAR(param(shape, "cy"), 400.0, 0.6);
    EXPECT_NEAR(param(shape, "rx"), 50.0, 0.6);
    EXPECT_NEAR(param(shape, "ry"), 50.0, 0.6);
}

TEST_F(ShapeToolTest, inATurnedAndScaledLayerTheShapeLandsWhereThePointerOutlinedIt) {
    const NodeRef layer = document().addLayer();
    const Matrix2D turn = Matrix2D::translation(-300.0, -300.0).then(Matrix2D::rotation(30.0 * kPi / 180.0)).then(Matrix2D::scaling(1.5, 0.8))
                              .then(Matrix2D::translation(300.0, 300.0));
    document().transformItems({layer}, turn, "Turn");
    selection().setActiveLayer(layer);
    drag(250.0, 250.0, 400.0, 350.0, newui::kmCtrl);
    const NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    EXPECT_EQ(document().itemsOf(layer).size(), 1u);
    EXPECT_TRUE(outlineReaches(shape, layer, BLPoint(250.0, 250.0))) << "the corner the drag started from";
    EXPECT_TRUE(outlineReaches(shape, layer, BLPoint(400.0, 350.0))) << "the corner it ended on";
}

TEST_F(ShapeToolTest, inALayerWithATransformOffsetTheShapeLandsWhereThePointerOutlinedIt) {
    const NodeRef layer = document().addLayer();
    document().transformItems({layer}, Matrix2D::rotation(20.0 * kPi / 180.0).then(Matrix2D::translation(40.0, -10.0)), "Turn");
    ASSERT_EQ(document().zeroTransforms({layer}, curvy::SketchDocument::TransformPart::All).changed, 1u);
    ASSERT_FALSE(document().transformOffset(layer).isTranslateScale()) << "the turn is in the offset now";
    selection().setActiveLayer(layer);
    window().runCommand("tool.ellipse");
    drag(200.0, 200.0, 320.0, 280.0, newui::kmCtrl);
    const NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    const Matrix2D toDocument = document().contentToDocument(layer);
    const auto [cx, cy] = toDocument.apply(param(shape, "cx"), param(shape, "cy"));
    EXPECT_NEAR(cx, 260.0, 0.6) << "the box's centre is the pointer's";
    EXPECT_NEAR(cy, 240.0, 0.6);
}

TEST_F(ShapeToolTest, theNextShapeLookAndTheCornerRadiusOptionAreUsed) {
    const NodeRef layer = document().addLayer();
    window().settings().nextFill.reset();
    window().settings().nextStroke = newui::Color(0.0f, 0.0f, 1.0f, 1.0f);
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(options.size(), 1u);
    EXPECT_EQ(options[0].id, "cornerRadius");
    options[0].set(8.0);
    EXPECT_EQ(window().settings().cornerRadius, 8.0) << "kept in the settings for the next rectangle";

    drag(100.0, 100.0, 200.0, 200.0, newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    EXPECT_EQ(document().node(shape).typeName(), "curvyStroke") << "stroke only: no fill";
    EXPECT_FLOAT_EQ(param(shape, "radius"), 8.0f);

    window().settings().nextFill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
    window().settings().nextStroke.reset();
    drag(300.0, 100.0, 400.0, 200.0, newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_EQ(document().node(shape).typeName(), "curvyFill");
    EXPECT_EQ(document().itemsOf(layer).size(), 2u);

    window().runCommand("tool.ellipse");
    EXPECT_TRUE(tool().options().empty()) << "the ellipse has no options";
}

TEST_F(ShapeToolTest, theStartCornerSnapsAndCtrlDrawsWhereThePointerIs) {
    const NodeRef layer = document().addLayer();
    document().addTraceItem(curvy::TraceItem::rect(100.0, 100.0, 200.0, 180.0));   // the Snapper's targets: trace shapes and guides
    drag(203.0, 177.0, 300.0, 260.0);
    NodeRef shape = tool().lastShape();
    EXPECT_NEAR(param(shape, "x"), 200.0, 0.01) << "the press landed on the trace rectangle's corner";
    EXPECT_NEAR(param(shape, "y"), 180.0, 0.01);

    drag(203.0, 177.0, 300.0, 260.0, newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_NEAR(param(shape, "x"), 203.0, 0.6);
    EXPECT_NEAR(param(shape, "y"), 177.0, 0.6);
    EXPECT_EQ(document().itemsOf(layer).size(), 2u);
}

TEST_F(ShapeToolTest, aLockedLayerRefusesTheShape) {
    const NodeRef layer = document().addLayer();
    selection().setActiveLayer(layer);
    document().setObjectLocked(layer, true);
    const std::size_t steps = undo().depth();
    drag(100.0, 100.0, 200.0, 200.0, newui::kmCtrl);
    EXPECT_TRUE(document().itemsOf(layer).empty());
    EXPECT_EQ(undo().depth(), steps);
}

// TC-15: polygon and star from the centre out, the line from end to end.
TEST_F(ShapeToolTest, aPolygonDragsFromItsCentreWithTheFirstCornerTowardsThePointerAsOneUndoStep) {
    window().runCommand("tool.polygon");
    EXPECT_EQ(tool().id(), "polygon");
    const NodeRef layer = document().addLayer();
    window().settings().polygonSides = 6;
    const std::size_t steps = undo().depth();
    drag(200.0, 200.0, 260.0, 200.0, newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Add Polygon");
    EXPECT_EQ(document().node(document().itemOf(shape)).name(), "Polygon1");
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).name(), "Polygon1_geo");
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).typeName(), "polygon");
    EXPECT_NEAR(param(shape, "cx"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "cy"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "radius"), 60.0, 0.6);
    EXPECT_FLOAT_EQ(param(shape, "sides"), 6.0f);
    EXPECT_TRUE(outlineReaches(shape, layer, BLPoint(260.0, 200.0))) << "the first corner is where the pointer let go";
    EXPECT_EQ(selection().items(), std::vector<NodeRef>{shape});
    EXPECT_EQ(window().tools().current()->id(), "polygon");

    drag(400.0, 400.0, 460.0, 430.0, newui::kmShift | newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_FLOAT_EQ(param(shape, "rotation"), 0.0f) << "Shift keeps it upright";
    EXPECT_NEAR(param(shape, "radius"), std::hypot(60.0, 30.0), 0.6);
    EXPECT_TRUE(outlineReaches(shape, layer, BLPoint(400.0, 400.0 - std::hypot(60.0, 30.0)))) << "a corner straight up";
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).name(), "Polygon2_geo");

    undo().undo();
    undo().undo();
    EXPECT_TRUE(document().itemsOf(layer).empty());
}

TEST_F(ShapeToolTest, aStarTakesItsInnerRadiusFromTheOptionAndUpDownWhileDraggingChangeThePointsForTheNextOneToo) {
    window().runCommand("tool.star");
    const NodeRef layer = document().addLayer();
    window().settings().starPoints = 5;
    window().settings().starInner = 40;
    press(300.0, 300.0, newui::kmCtrl);
    moveTo(300.0, 250.0, newui::kmCtrl);
    EXPECT_EQ(tool().readout(), curvy::sizetext::format(document(), 50.0) + ", 90\xC2\xB0, 5 points");
    ASSERT_TRUE(tool().claimsKey(curvy::ToolKeyEvent{newui::vkUpArrow, 0})) << "the arrows are the tool's while it drags, not a nudge";
    EXPECT_TRUE(tool().keyDown(curvy::ToolKeyEvent{newui::vkUpArrow, 0}));
    EXPECT_TRUE(tool().keyDown(curvy::ToolKeyEvent{newui::vkUpArrow, 0}));
    EXPECT_TRUE(tool().keyDown(curvy::ToolKeyEvent{newui::vkDownArrow, 0}));
    EXPECT_EQ(tool().readout(), curvy::sizetext::format(document(), 50.0) + ", 90\xC2\xB0, 6 points");
    release(300.0, 250.0, newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    EXPECT_EQ(undo().undoDescription(), "Add Star");
    EXPECT_EQ(document().node(document().itemOf(shape)).name(), "Star1");
    EXPECT_FLOAT_EQ(param(shape, "points"), 6.0f);
    EXPECT_NEAR(param(shape, "outer"), 50.0, 0.6);
    EXPECT_NEAR(param(shape, "inner"), 20.0, 0.6);
    EXPECT_TRUE(outlineReaches(shape, layer, BLPoint(300.0, 250.0))) << "the first tip is under the pointer";
    EXPECT_EQ(window().settings().starPoints, 6) << "kept for the next star";
    EXPECT_FALSE(tool().claimsKey(curvy::ToolKeyEvent{newui::vkUpArrow, 0})) << "not dragging: the arrows are the canvas's again";

    window().settings().starPoints = 64;
    press(100.0, 100.0, newui::kmCtrl);
    moveTo(150.0, 100.0, newui::kmCtrl);
    tool().keyDown(curvy::ToolKeyEvent{newui::vkUpArrow, 0});
    EXPECT_EQ(window().settings().starPoints, 64) << "no more than 64";
    EXPECT_TRUE(tool().keyDown(curvy::ToolKeyEvent{newui::vkEscape, 0}));
    release(150.0, 100.0, newui::kmCtrl);
    EXPECT_EQ(document().itemsOf(layer).size(), 1u) << "Escape dropped it";

    window().runCommand("tool.polygon");
    window().settings().polygonSides = 3;
    press(100.0, 100.0, newui::kmCtrl);
    moveTo(150.0, 100.0, newui::kmCtrl);
    tool().keyDown(curvy::ToolKeyEvent{newui::vkDownArrow, 0});
    EXPECT_EQ(window().settings().polygonSides, 3) << "no fewer than 3";
    tool().keyDown(curvy::ToolKeyEvent{newui::vkEscape, 0});
    release(150.0, 100.0, newui::kmCtrl);
}

TEST_F(ShapeToolTest, thePolygonAndStarOptionsAreKeptInTheSettings) {
    window().runCommand("tool.polygon");
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(options.size(), 2u);
    EXPECT_EQ(options[0].id, "sides");
    EXPECT_EQ(options[1].id, "cornerRadius");
    options[0].set(9.0);
    options[1].set(4.0);
    options[0].set(200.0);
    EXPECT_EQ(window().settings().polygonSides, 64) << "3 to 64";
    EXPECT_EQ(window().settings().polygonCornerRadius, 4.0);
    options[0].set(9.0);

    window().runCommand("tool.star");
    options = tool().options();
    ASSERT_EQ(options.size(), 3u);
    EXPECT_EQ(options[0].id, "points");
    EXPECT_EQ(options[1].id, "inner");
    EXPECT_EQ(options[2].id, "cornerRadius");
    options[0].set(7.0);
    options[1].set(30.0);
    options[2].set(2.0);
    EXPECT_EQ(window().settings().starPoints, 7);
    EXPECT_EQ(window().settings().starInner, 30);
    EXPECT_EQ(window().settings().starCornerRadius, 2.0);

    document().addLayer();
    drag(200.0, 200.0, 200.0, 100.0, newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    EXPECT_FLOAT_EQ(param(shape, "points"), 7.0f);
    EXPECT_NEAR(param(shape, "inner"), 30.0, 0.6);
    EXPECT_FLOAT_EQ(param(shape, "cornerRadius"), 2.0f);
    window().runCommand("tool.polygon");
    drag(400.0, 200.0, 400.0, 100.0, newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_FLOAT_EQ(param(shape, "sides"), 9.0f);
    EXPECT_FLOAT_EQ(param(shape, "cornerRadius"), 4.0f);

    window().runCommand("tool.line");
    EXPECT_TRUE(tool().options().empty()) << "the line has no options";
}

TEST_F(ShapeToolTest, aLineRunsFromThePressToThePointerStrokeOnlyAndShiftKeepsIt45Degrees) {
    window().runCommand("tool.line");
    EXPECT_EQ(tool().id(), "line");
    const NodeRef layer = document().addLayer();
    window().settings().nextFill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
    window().settings().nextStroke = newui::Color(0.0f, 0.0f, 1.0f, 1.0f);
    press(100.0, 200.0, newui::kmCtrl);
    moveTo(100.0, 140.0, newui::kmCtrl);
    EXPECT_EQ(tool().readout(), curvy::sizetext::format(document(), 60.0) + ", 90\xC2\xB0");
    release(100.0, 140.0, newui::kmCtrl);
    NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    EXPECT_EQ(undo().undoDescription(), "Add Line");
    EXPECT_EQ(document().node(document().itemOf(shape)).name(), "Line1");
    EXPECT_EQ(document().node(document().shapeGenerator(shape)).typeName(), "line");
    EXPECT_EQ(document().node(shape).typeName(), "curvyStroke") << "stroke only: no fill";
    EXPECT_NEAR(param(shape, "x1"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "y1"), 200.0, 0.6);
    EXPECT_NEAR(param(shape, "x2"), 100.0, 0.6);
    EXPECT_NEAR(param(shape, "y2"), 140.0, 0.6);
    EXPECT_FLOAT_EQ(param(shape, "count"), 2.0f);

    drag(300.0, 300.0, 400.0, 310.0, newui::kmShift | newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_NEAR(param(shape, "y2"), 300.0, 0.6) << "nearly level is level";
    EXPECT_NEAR(param(shape, "x2"), 400.0, 0.6);
    drag(300.0, 300.0, 370.0, 360.0, newui::kmShift | newui::kmCtrl);
    shape = tool().lastShape();
    const double along = (70.0 + 60.0) / std::sqrt(2.0);
    EXPECT_NEAR(param(shape, "x2"), 300.0 + along / std::sqrt(2.0), 0.6) << "on the 45-degree ray";
    EXPECT_NEAR(param(shape, "y2"), 300.0 + along / std::sqrt(2.0), 0.6);

    window().settings().nextStroke.reset();
    drag(100.0, 500.0, 200.0, 500.0, newui::kmCtrl);
    shape = tool().lastShape();
    EXPECT_EQ(document().node(shape).typeName(), "curvyStroke") << "with no next stroke the line takes the fill's colour as its stroke";
    EXPECT_EQ(document().itemsOf(layer).size(), 4u);

    drag(100.0, 600.0, 100.5, 600.5, newui::kmCtrl);
    EXPECT_EQ(document().itemsOf(layer).size(), 4u) << "too short adds nothing";
}

TEST_F(ShapeToolTest, aDrawnLineConvertsToAnOpenPathAndMovesScalesAndTurnsInBothModes) {
    window().runCommand("tool.line");
    const NodeRef layer = document().addLayer();
    drag(100.0, 100.0, 200.0, 100.0, newui::kmCtrl);
    const NodeRef shape = tool().lastShape();
    const NodeRef item = document().itemOf(shape);
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;

    ASSERT_EQ(document().transformItems({item}, Matrix2D::translation(10.0, 20.0), "Move").changed, 1u);
    ASSERT_TRUE(document().itemsBox({item}, x0, y0, x1, y1));
    EXPECT_NEAR(x0, 110.0, 0.6);
    EXPECT_NEAR(x1, 210.0, 0.6);
    EXPECT_NEAR(y0, 120.0, 0.6);
    const Matrix2D turn = Matrix2D::translation(-160.0, -120.0).then(Matrix2D::rotation(kPi / 2.0)).then(Matrix2D::translation(160.0, 120.0));
    ASSERT_EQ(document().transformItems({item}, turn, "Rotate", curvy::TransformMode::Object).changed, 1u);
    ASSERT_TRUE(document().itemsBox({item}, x0, y0, x1, y1, curvy::TransformMode::Object));
    EXPECT_NEAR(x0, 160.0, 0.6) << "turned upright about its middle";
    EXPECT_NEAR(y0, 70.0, 0.6);
    EXPECT_NEAR(y1, 170.0, 0.6);
    ASSERT_EQ(document().transformItems({item}, Matrix2D::translation(-160.0, -120.0).then(Matrix2D::scaling(1.0, 0.5))
                                                     .then(Matrix2D::translation(160.0, 120.0)), "Scale").changed, 1u);
    ASSERT_TRUE(document().itemsBox({item}, x0, y0, x1, y1));
    EXPECT_NEAR(y1 - y0, 50.0, 0.6);

    const NodeRef path = document().convertToPath(shape);
    EXPECT_EQ(document().node(path).typeName(), "geometry");
    const std::vector<curvy::SketchDocument::PathPoint> points = document().outlinePoints(item);
    ASSERT_EQ(points.size(), 2u);
    EXPECT_NEAR(points[0].x, 100.0, 0.6);
    EXPECT_NEAR(points[1].x, 200.0, 0.6);
    EXPECT_FALSE(document().pathClosed(path)) << "an open path";
    EXPECT_EQ(document().itemsOf(layer).size(), 1u);
}

TEST_F(ShapeToolTest, inATurnedLayerThePolygonsCentreAndCornerLandWhereThePointerWas) {
    const NodeRef layer = document().addLayer();
    const Matrix2D turn = Matrix2D::translation(-300.0, -300.0).then(Matrix2D::rotation(30.0 * kPi / 180.0)).then(Matrix2D::scaling(1.5, 0.8))
                              .then(Matrix2D::translation(300.0, 300.0));
    document().transformItems({layer}, turn, "Turn");
    selection().setActiveLayer(layer);
    window().runCommand("tool.polygon");
    drag(250.0, 250.0, 330.0, 290.0, newui::kmCtrl);
    const NodeRef shape = tool().lastShape();
    ASSERT_TRUE(shape.valid());
    const Matrix2D toDocument = document().contentToDocument(layer);
    const auto [cx, cy] = toDocument.apply(param(shape, "cx"), param(shape, "cy"));
    EXPECT_NEAR(cx, 250.0, 0.6) << "the centre is the press";
    EXPECT_NEAR(cy, 250.0, 0.6);
    EXPECT_TRUE(outlineReaches(shape, layer, BLPoint(330.0, 290.0))) << "the first corner is the pointer";

    window().runCommand("tool.line");
    drag(250.0, 250.0, 330.0, 290.0, newui::kmCtrl);
    const NodeRef line = tool().lastShape();
    EXPECT_TRUE(outlineReaches(line, layer, BLPoint(250.0, 250.0)));
    EXPECT_TRUE(outlineReaches(line, layer, BLPoint(330.0, 290.0)));
}

TEST_F(ShapeToolTest, yShiftYAndBackslashPickPolygonStarAndLineOnTheCanvas) {
    const std::vector<std::tuple<const char*, std::uint32_t, std::uint32_t>> keys = {
        {"tool.polygon", newui::vkLetterY, 0u}, {"tool.star", newui::vkLetterY, std::uint32_t(newui::kmShift)}, {"tool.line", newui::vkBackSlash, 0u}};
    for (const auto& [command, key, mask] : keys) {
        const curvy::CommandRegistry::Entry* entry = window().commands().find(command);
        ASSERT_NE(entry, nullptr) << command;
        EXPECT_FALSE(entry->planned) << command;
        ASSERT_EQ(entry->bindings.size(), 1u) << command;
        EXPECT_EQ(entry->bindings[0].context, "canvas") << command;
        EXPECT_EQ(entry->bindings[0].key, key) << command;
        EXPECT_EQ(entry->bindings[0].mask & newui::kmShift, mask) << command;
    }
    EXPECT_TRUE(window().commands().has("options.polygon"));
    EXPECT_TRUE(window().commands().has("options.star"));
    window().runCommand("options.star");
    EXPECT_EQ(window().tools().current()->id(), "star");
}

TEST_F(ShapeToolTest, rAndEPickTheToolsOnTheCanvasAndTheTraceKeepsItsOwn) {
    const curvy::CommandRegistry::Entry* rect = window().commands().find("tool.rect");
    ASSERT_NE(rect, nullptr);
    EXPECT_FALSE(rect->planned);
    ASSERT_EQ(rect->bindings.size(), 1u);
    EXPECT_EQ(rect->bindings[0].context, "canvas");
    EXPECT_EQ(rect->bindings[0].key, std::uint32_t(newui::vkLetterR));
    const curvy::CommandRegistry::Entry* ellipse = window().commands().find("tool.ellipse");
    ASSERT_NE(ellipse, nullptr);
    EXPECT_EQ(ellipse->bindings[0].key, std::uint32_t(newui::vkLetterE));
    window().runCommand("tool.select");
    window().runCommand("tool.ellipse");
    EXPECT_EQ(window().tools().current()->id(), "ellipse");
    window().runCommand("options.rect");
    EXPECT_EQ(window().tools().current()->id(), "rect");
}
