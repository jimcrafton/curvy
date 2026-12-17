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
