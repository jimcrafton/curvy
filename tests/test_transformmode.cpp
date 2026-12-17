#include "curvy/document/dimensions.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/transformtarget.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <string>

namespace {

    using curvy::NodeRef;
    using curvy::TransformMode;
    using jitnodes::Matrix2D;

    // DG-39: the Select tool's Object and Local modes, at the document level. Layer A holds a circle shape object (circle, fill).
    class TransformModeTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Modes", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
            fill_ = document_.addCircle(layer_, 50.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            shape_ = document_.itemOf(fill_);
            circle_ = curvy::shapeOf(document_, fill_);
        }

        std::size_t innerNodes() { return document_.networkOf(fill_.scope).nodeIds().size(); }
        float param(const NodeRef& node, const char* name) { return document_.node(node).getFloat(name); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_, fill_, shape_, circle_;
    };

}

TEST_F(TransformModeTest, objectModeMovesTheShapeObjectAndAddsNoLocalTransform) {
    const std::size_t nodes = innerNodes();
    const curvy::SketchDocument::TransformResult result =
        document_.transformItems({circle_}, Matrix2D::translation(10.0, 4.0), "Move", TransformMode::Object);
    EXPECT_EQ(result.changed, 1u);
    EXPECT_NEAR(param(shape_, "tx"), 10.0f, 1e-4f);
    EXPECT_NEAR(param(shape_, "ty"), 4.0f, 1e-4f);
    EXPECT_EQ(innerNodes(), nodes) << "nothing is added inside the shape object";
    EXPECT_EQ(document_.transformItemOf(circle_, TransformMode::Object), shape_);
    EXPECT_EQ(document_.transformItemOf(circle_, TransformMode::Local), shape_) << "Local mode: the item, whose local transform changes";

    document_.transformItems({circle_}, Matrix2D::translation(3.0, 0.0), "Move", TransformMode::Local);
    EXPECT_NEAR(param(shape_, "tx"), 10.0f, 1e-4f) << "Local mode leaves the object transform";
    const NodeRef local = document_.localTransformOf(circle_);
    ASSERT_TRUE(local.valid());
    EXPECT_NEAR(param(local, "tx"), 3.0f, 1e-4f);
}

TEST_F(TransformModeTest, theFirstObjectChangeCentresTheObjectsPivotOnWhatItDraws) {
    const Matrix2D aboutCentre = Matrix2D::translation(-50.0, -50.0).then(Matrix2D::rotation(0.5)).then(Matrix2D::translation(50.0, 50.0));
    document_.transformItems({circle_}, aboutCentre, "Rotate", TransformMode::Object);
    EXPECT_NEAR(param(shape_, "px"), 50.0f, 0.5f);
    EXPECT_NEAR(param(shape_, "py"), 50.0f, 0.5f);
    EXPECT_NEAR(param(shape_, "rot"), 28.65f, 0.1f) << "0.5 radians, in degrees";
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    ASSERT_TRUE(document_.itemsBox({circle_}, x0, y0, x1, y1, TransformMode::Object));
    EXPECT_NEAR((x0 + x1) * 0.5, 50.0, 0.5) << "it turned in place";
}

TEST_F(TransformModeTest, keysGoOnTheTransformTheModePicks) {
    EXPECT_EQ(document_.keyTransforms({circle_}, TransformMode::Object), 1u);
    EXPECT_TRUE(document_.hasKeyAtTime(shape_, "tx"));
    EXPECT_FALSE(document_.localTransformOf(circle_).valid()) << "no local transform is made for an Object key";
    EXPECT_EQ(document_.unkeyTransforms({circle_}, TransformMode::Object), 1u);
    EXPECT_FALSE(document_.hasKeyAtTime(shape_, "tx"));

    EXPECT_EQ(document_.keyTransforms({circle_}, TransformMode::Local), 1u);
    const NodeRef local = document_.localTransformOf(circle_);
    ASSERT_TRUE(local.valid());
    EXPECT_TRUE(document_.hasKeyAtTime(local, "tx"));
    EXPECT_FALSE(document_.hasKeyAtTime(shape_, "tx"));
}

TEST_F(TransformModeTest, theModeIsKeptOnTheSelectionAndTellsItsListeners) {
    curvy::SelectionModel& selection = *owner_.make<curvy::SelectionModel>(&document_);
    int changes = 0;
    auto listen = selection.onChanged.add([&changes](newui::Model&) {
        ++changes;
        return newui::SyncReturn(newui::SyncReturn::Ignored);
    });
    EXPECT_EQ(selection.transformMode(), TransformMode::Local) << "drawing starts in Local";
    EXPECT_TRUE(selection.setTransformMode(TransformMode::Object));
    EXPECT_FALSE(selection.setTransformMode(TransformMode::Object)) << "no change, no event";
    EXPECT_EQ(changes, 1);
    selection.setDocument(&document_);
    EXPECT_EQ(selection.transformMode(), TransformMode::Object) << "a document change keeps it";
    EXPECT_EQ(curvy::transformModeFromName(curvy::transformModeName(TransformMode::Object)), TransformMode::Object);
    EXPECT_FALSE(curvy::transformModeFromName("world").has_value());
}

TEST_F(TransformModeTest, theDimensionsShowAndEditTheObjectsPivotInObjectMode) {
    curvy::SelectionModel& selection = *owner_.make<curvy::SelectionModel>(&document_);
    curvy::DimensionEditor editor(document_, selection);
    selection.set(circle_);

    const std::vector<curvy::DimensionEditor::PivotMark> local = editor.pivots();
    ASSERT_FALSE(local.empty());
    EXPECT_EQ(local.front().level, curvy::DimensionEditor::PivotMark::Level::Shape);

    selection.setTransformMode(TransformMode::Object);
    const std::vector<curvy::DimensionEditor::PivotMark> object = editor.pivots();
    ASSERT_EQ(object.size(), 1u) << "the shape object's own pivot only";
    EXPECT_EQ(object.front().level, curvy::DimensionEditor::PivotMark::Level::Object);
    EXPECT_EQ(object.front().owner, shape_);
    EXPECT_NEAR(object.front().at.x, 50.0, 0.5);

    ASSERT_TRUE(editor.movePivot(curvy::DimensionEditor::PivotMark::Level::Object, BLPoint(60.0, 50.0))) << editor.message();
    EXPECT_NEAR(param(shape_, "px"), 60.0f, 0.5f);
    EXPECT_FALSE(document_.localTransformOf(circle_).valid());
}

TEST_F(TransformModeTest, aHandBuiltSubnetWithAnObjectTransformIsTheObjectInObjectMode) {
    const std::uint32_t layerScope = document_.scopeOfSubnet(layer_);
    const NodeRef wrapper = document_.addGraphNode("subnet", "wrapper", layerScope);
    ASSERT_TRUE(document_.node(wrapper).hasObjectTransform());
    const NodeRef disc = document_.addGraphNode("circle", "disc", document_.scopeOfSubnet(wrapper));
    document_.networkOf(disc.scope).setDisplayNode(disc.id);
    jitnodes::Network& layerNet = document_.networkOf(layerScope);
    const jitnodes::NodeId merge = curvy::objecttree::asContainer(document_.node(layer_))->mergeId();
    std::vector<jitnodes::NodeId> order = curvy::objecttree::mergeInputs(layerNet, merge);
    order.push_back(wrapper.id);
    curvy::objecttree::setMergeInputs(layerNet, merge, order);

    EXPECT_EQ(curvy::transformObjectOf(document_, disc, TransformMode::Object), wrapper);
    document_.transformItems({disc}, Matrix2D::translation(7.0, 0.0), "Move", TransformMode::Object);
    EXPECT_NEAR(param(wrapper, "tx"), 7.0f, 1e-4f);
    EXPECT_EQ(document_.networkOf(disc.scope).nodeIds().size(), 1u) << "no transform node is added inside it";
}
