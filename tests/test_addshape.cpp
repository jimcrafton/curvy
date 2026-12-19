#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/services/settings.h"
#include "testowner.h"

#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    // TC-13: generator shapes added to a layer as one step, the layer a drawing tool uses, and turning a generator into a path.
    class AddShapeTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Shapes", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
        }

        curvy::SketchDocument::PathLook look(bool fill, bool stroke) {
            curvy::SketchDocument::PathLook l;
            l.hasFill = fill;
            l.fill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
            l.hasStroke = stroke;
            l.strokeWidth = 3.0f;
            return l;
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_;
    };

}

TEST_F(AddShapeTest, aShapeIsItsGeneratorAndLookOnTopOfTheLayerAsOneStep) {
    const std::size_t steps = document_.undoStack().depth();
    const NodeRef last = document_.addShape(layer_, "star", {{"cx", 100.0f}, {"cy", 100.0f}, {"points", 7.0f}}, look(true, true));
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Add Star");
    EXPECT_EQ(document_.node(last).typeName(), "curvyStroke");
    EXPECT_FLOAT_EQ(document_.node(last).getFloat("width"), 3.0f);

    const NodeRef generator = document_.shapeGenerator(last);
    ASSERT_TRUE(generator.valid());
    EXPECT_EQ(document_.node(generator).typeName(), "star");
    EXPECT_EQ(document_.node(generator).name(), "star_geo") << "named after its shape object";
    EXPECT_FLOAT_EQ(document_.node(generator).getFloat("points"), 7.0f);
    ASSERT_EQ(document_.itemsOf(layer_).size(), 1u);
    const NodeRef item = document_.itemsOf(layer_).front();
    EXPECT_TRUE(document_.node(item).hasTag(curvy::shapeTag)) << "the shape is a shape object";
    EXPECT_EQ(document_.itemOf(last), item);
    EXPECT_EQ(document_.parentOfScope(generator.scope), item) << "its chain is inside it";
    EXPECT_EQ(document_.outlinePoints(last).size(), 84u) << "fourteen corners, two anchors and two sides' worth of handles each";

    const NodeRef named = document_.addShape(layer_, "rect", {}, look(true, false), "Card");
    EXPECT_EQ(document_.node(document_.itemOf(named)).name(), "Card");
    EXPECT_EQ(document_.node(document_.shapeGenerator(named)).name(), "Card_geo");
    EXPECT_EQ(document_.itemsOf(layer_).back(), document_.itemOf(named)) << "on top";

    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_TRUE(document_.itemsOf(layer_).empty());
}

TEST_F(AddShapeTest, anUnknownTypeOrParameterOrPlaceIsRefusedAndNothingChanges) {
    const std::size_t steps = document_.undoStack().depth();
    const std::size_t nodes = document_.networkOf(document_.scopeOfSubnet(layer_)).nodeCount();
    EXPECT_THROW(document_.addShape(layer_, "noise", {}, look(true, false)), std::runtime_error);
    try {
        document_.addShape(layer_, "rect", {{"widht", 4.0f}}, look(true, false));
        FAIL() << "a misspelt parameter must be refused";
    } catch (const std::runtime_error& refused) {
        EXPECT_NE(std::string(refused.what()).find("widht"), std::string::npos) << refused.what();
    }
    const NodeRef merge(document_.scopeOfSubnet(layer_), static_cast<const curvy::ObjectNode&>(document_.node(layer_)).mergeId());
    EXPECT_THROW(document_.addShape(merge, "rect", {}, look(true, false)), std::runtime_error);
    EXPECT_EQ(document_.undoStack().depth(), steps);
    EXPECT_EQ(document_.networkOf(document_.scopeOfSubnet(layer_)).nodeCount(), nodes);
}

TEST_F(AddShapeTest, addCircleIsAShapeToo) {
    const NodeRef fill = document_.addCircle(layer_, 50.0f, 50.0f, 10.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    EXPECT_EQ(document_.undoStack().undoDescription(), "Add Circle");
    EXPECT_EQ(document_.node(fill).typeName(), "curvyFill");
    const NodeRef generator = document_.shapeGenerator(fill);
    ASSERT_TRUE(generator.valid());
    EXPECT_FLOAT_EQ(document_.node(generator).getFloat("count"), 96.0f);
}

TEST_F(AddShapeTest, convertToPathKeepsTheOutlineAndTheChainAsOneStep) {
    const NodeRef last = document_.addShape(layer_, "rect", {{"x", 10.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 50.0f}, {"radius", 8.0f}},
                                            look(true, true));
    const std::vector<curvy::SketchDocument::PathPoint> outline = document_.outlinePoints(last);
    const std::string name = document_.node(document_.shapeGenerator(last)).name();
    EXPECT_FALSE(document_.pathNodeOf(last).valid());

    const NodeRef path = document_.convertToPath(last);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Convert to Path");
    EXPECT_EQ(document_.pathNodeOf(last), path) << "the chain now starts with the points node";
    EXPECT_EQ(document_.node(path).name(), name);
    EXPECT_FALSE(document_.shapeGenerator(last).valid());
    EXPECT_TRUE(document_.pathCubic(path));
    EXPECT_TRUE(document_.pathClosed(path));
    const std::vector<curvy::SketchDocument::PathPoint> points = document_.pathPoints(path);
    ASSERT_EQ(points.size(), outline.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        EXPECT_NEAR(points[i].x, outline[i].x, 1e-4);
        EXPECT_NEAR(points[i].y, outline[i].y, 1e-4);
    }
    EXPECT_EQ(document_.itemsOf(layer_).front(), document_.itemOf(last));
    EXPECT_THROW(document_.convertToPath(last), std::runtime_error) << "a path is no generator";

    document_.undoStack().undo();
    EXPECT_TRUE(document_.shapeGenerator(last).valid());
}

TEST_F(AddShapeTest, aBareShapeInTheMergeIsConvertedInPlace) {
    curvy::SketchDocument::PathLook none = look(false, false);
    document_.addShape(layer_, "ellipse", {}, look(true, false));
    const NodeRef bare = document_.addShape(layer_, "polygon", {}, none);
    document_.addShape(layer_, "rect", {}, look(true, false));
    EXPECT_EQ(document_.node(bare).typeName(), "polygon");
    const NodeRef item = document_.itemOf(bare);
    const NodeRef path = document_.convertToPath(bare);
    const std::vector<NodeRef> items = document_.itemsOf(layer_);
    ASSERT_EQ(items.size(), 3u);
    EXPECT_EQ(items[1], item) << "it keeps its place in the merge";
    EXPECT_EQ(document_.itemOf(path), item);
    EXPECT_EQ(static_cast<const curvy::ObjectNode&>(document_.node(item)).network().displayNode(), path.id) << "the points node is shown";
}

TEST_F(AddShapeTest, drawingTargetIsTheIsolatedObjectTheActiveLayerTheTopmostOrANewLayer) {
    curvy::SelectionModel selection(&document_);
    const NodeRef second = document_.addLayer("B");
    EXPECT_EQ(document_.drawingTarget(selection), second) << "the topmost layer";
    ASSERT_TRUE(selection.setActiveLayer(layer_));
    EXPECT_EQ(document_.drawingTarget(selection), layer_);
    const NodeRef group = document_.addGroup(second, "G");
    ASSERT_TRUE(selection.enterGroup(group));
    EXPECT_EQ(document_.drawingTarget(selection), group);

    curvy::SketchDocument& empty = *owner_.make<curvy::SketchDocument>();
    empty.newBlank("Empty", 100.0f, 100.0f);
    curvy::SelectionModel none(&empty);
    const std::size_t steps = empty.undoStack().depth();
    const NodeRef made = empty.drawingTarget(none);
    EXPECT_TRUE(empty.node(made).hasTag(curvy::layerTag));
    EXPECT_EQ(empty.undoStack().depth(), steps + 1);
}

TEST(NextShapeLook, takesTheNextFillAndStrokeFromTheSettings) {
    curvy::Settings settings;
    settings.nextFill = newui::Color(0.0f, 0.0f, 1.0f, 1.0f);
    settings.nextStroke.reset();
    curvy::SketchDocument::PathLook look = settings.nextShapeLook(2.5f);
    EXPECT_TRUE(look.hasFill);
    EXPECT_FLOAT_EQ(look.fill.b, 1.0f);
    EXPECT_FALSE(look.hasStroke);
    settings.nextFill.reset();
    settings.nextStroke = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
    look = settings.nextShapeLook(2.5f);
    EXPECT_FALSE(look.hasFill);
    EXPECT_TRUE(look.hasStroke);
    EXPECT_FLOAT_EQ(look.strokeWidth, 2.5f);
}
