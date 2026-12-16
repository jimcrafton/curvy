#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/transformtarget.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/assetDefinition.h>
#include <jitnodes/graph/assetLibrary.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

namespace {

    using curvy::NodeRef;
    using curvy::TransformMode;
    using curvy::TransformTarget;
    using jitnodes::Matrix2D;

    // DG-38: resolveTransformTarget on hand-built graphs. Layer A holds group G; a circle shape object sits in each (its chain: circle, fill).
    class TransformTargetTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Targets", 400.0f, 400.0f);
            layer_ = document_.addLayer("A");
            fill_ = document_.addCircle(layer_, 50.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            shape_ = document_.itemOf(fill_);
            circle_ = curvy::shapeOf(document_, fill_);
            group_ = document_.addGroup(layer_, "G");
        }

        NodeRef add(const std::string& type, const std::string& name) { return document_.addGraphNode(type, name, fill_.scope); }
        jitnodes::Network& inner() { return document_.networkOf(fill_.scope); }
        TransformTarget resolve(const NodeRef& node, TransformMode mode = TransformMode::Local) {
            return curvy::resolveTransformTarget(document_, node, mode);
        }
        std::size_t innerNodes() { return inner().nodeIds().size(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layer_, fill_, shape_, circle_, group_;
    };

}

TEST_F(TransformTargetTest, withTwoTransformsInTheChainTheLastIsEdited) {
    const NodeRef first = add("transform", "x1");
    const NodeRef second = add("transform", "x2");
    document_.connectGraphNodes(circle_, first);
    document_.connectGraphNodes(first, second);
    document_.connectGraphNodes(second, fill_);

    const TransformTarget target = resolve(shape_);
    EXPECT_EQ(target.kind, TransformTarget::Kind::Local);
    EXPECT_EQ(target.transform, second);
    EXPECT_EQ(resolve(circle_).transform, second) << "the generator resolves the same way as its shape object";

    document_.transformItems({shape_}, Matrix2D::translation(12.0, 0.0), "Move");
    EXPECT_NEAR(document_.node(second).getFloat("tx"), 12.0f, 1e-4f);
    EXPECT_EQ(document_.node(first).getFloat("tx"), 0.0f);
}

TEST_F(TransformTargetTest, withNoneOneIsMadeOnTheFirstMoveOnlyInOneUndoStep) {
    const std::size_t nodes = innerNodes();
    const TransformTarget target = resolve(shape_);
    EXPECT_EQ(target.kind, TransformTarget::Kind::MakeLocal);
    EXPECT_EQ(target.after, circle_);
    EXPECT_EQ(target.before, fill_);
    EXPECT_EQ(innerNodes(), nodes) << "resolving changes nothing";

    const std::size_t steps = document_.undoStack().depth();
    document_.transformItems({shape_}, Matrix2D::translation(5.0, 5.0), "Move");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(innerNodes(), nodes + 1);
    const TransformTarget made = resolve(shape_);
    ASSERT_EQ(made.kind, TransformTarget::Kind::Local);
    EXPECT_EQ(inner().inputOf(made.transform.id, 0), circle_.id);
    EXPECT_EQ(inner().inputOf(fill_.id, 0), made.transform.id);

    document_.undoStack().undo();
    EXPECT_EQ(innerNodes(), nodes) << "undo takes the made transform away";
    EXPECT_EQ(resolve(shape_).kind, TransformTarget::Kind::MakeLocal);
}

TEST_F(TransformTargetTest, aMadeTransformGoesAfterTheLastGeometryBeforeTheFirstLook) {
    const NodeRef subdivide = add("subdivide", "more");
    document_.connectGraphNodes(circle_, subdivide);
    document_.connectGraphNodes(subdivide, fill_);

    const TransformTarget target = resolve(shape_);
    ASSERT_EQ(target.kind, TransformTarget::Kind::MakeLocal);
    EXPECT_EQ(target.after, subdivide);
    EXPECT_EQ(target.before, fill_);
}

TEST_F(TransformTargetTest, aBranchThatDoesNotReachTheDisplayIsLeftAlone) {
    const NodeRef aside = add("transform", "aside");
    document_.connectGraphNodes(circle_, aside);

    const TransformTarget target = resolve(shape_);
    ASSERT_EQ(target.kind, TransformTarget::Kind::MakeLocal) << "a transform off the shown path is not the shape's";
    document_.transformItems({shape_}, Matrix2D::translation(5.0, 0.0), "Move");
    EXPECT_EQ(inner().inputOf(aside.id, 0), circle_.id) << "the new transform goes on the shown wire only";
    EXPECT_EQ(document_.node(aside).getFloat("tx"), 0.0f);
}

TEST_F(TransformTargetTest, geometryThatReachesTheDisplayTwoWaysIsRefused) {
    const NodeRef merge = add("merge", "both");
    document_.connectGraphNodes(fill_, merge, 0);
    document_.connectGraphNodes(circle_, merge, 1);
    inner().setDisplayNode(merge.id);

    const TransformTarget target = resolve(shape_);
    EXPECT_EQ(target.kind, TransformTarget::Kind::Refused);
    EXPECT_NE(target.message.find("more than one way"), std::string::npos) << target.message;
    const std::size_t nodes = innerNodes();
    EXPECT_THROW(document_.transformItems({shape_}, Matrix2D::translation(5.0, 0.0), "Move"), std::runtime_error);
    EXPECT_EQ(innerNodes(), nodes);
}

TEST_F(TransformTargetTest, aTransformSharedWithOtherGeometryIsRefusedInLocalModeOnly) {
    const NodeRef other = add("circle", "other");
    const NodeRef merge = add("merge", "join");
    const NodeRef shared = add("transform", "shared");
    document_.connectGraphNodes(fill_, merge, 0);
    document_.connectGraphNodes(other, merge, 1);
    document_.connectGraphNodes(merge, shared);
    inner().setDisplayNode(shared.id);

    const TransformTarget local = resolve(circle_);
    EXPECT_EQ(local.kind, TransformTarget::Kind::Refused);
    EXPECT_NE(local.message.find("Object mode"), std::string::npos) << local.message;
    EXPECT_THROW(document_.ensureLocalTransformLive(circle_), std::runtime_error);

    const TransformTarget object = resolve(circle_, TransformMode::Object);
    EXPECT_EQ(object.kind, TransformTarget::Kind::Object);
    EXPECT_EQ(object.transform, shape_);
}

TEST_F(TransformTargetTest, objectModeFindsTheFirstSubnetWithATransform) {
    EXPECT_EQ(resolve(circle_, TransformMode::Object).transform, shape_);
    EXPECT_EQ(resolve(shape_, TransformMode::Object).transform, shape_) << "a subnet picked directly is its own object";
    EXPECT_EQ(resolve(group_, TransformMode::Object).transform, group_);
    EXPECT_EQ(resolve(layer_, TransformMode::Object).transform, layer_);
}

TEST_F(TransformTargetTest, aGroupInLocalModeChangesItsObjectTransformAndSaysSo) {
    const TransformTarget target = resolve(group_);
    EXPECT_EQ(target.kind, TransformTarget::Kind::Object);
    EXPECT_EQ(target.transform, group_);
    EXPECT_NE(target.message.find("group"), std::string::npos) << target.message;
    EXPECT_NE(resolve(layer_).message.find("layer"), std::string::npos);
}

TEST_F(TransformTargetTest, aNodeInsideAnAssetInstanceResolvesToTheInstance) {
    jitnodes::AssetLibrary::instance().apply(jitnodes::AssetDefinition::fromText(
        "{ format: 'jitnodes-asset', version: 1, assetVersion: 1, type: 'dg38Disc', inputs: 0,\n"
        "  graph: { display: 1, nodes: [ { id: 1, type: 'circle', name: 'disc', inputs: [] } ] } }"));
    const NodeRef instance = add("dg38Disc", "disc1");
    const NodeRef merge = add("merge", "both");
    document_.connectGraphNodes(fill_, merge, 0);
    document_.connectGraphNodes(instance, merge, 1);
    inner().setDisplayNode(merge.id);
    document_.cook(merge);

    const jitnodes::Network* definition = document_.findNetwork(document_.scopeOfSubnet(instance));
    ASSERT_NE(definition, nullptr);
    const NodeRef disc(document_.scopeOfSubnet(instance), definition->displayNode());
    ASSERT_TRUE(document_.hasNode(disc));

    for (const TransformMode mode : {TransformMode::Object, TransformMode::Local}) {
        const TransformTarget target = resolve(disc, mode);
        EXPECT_EQ(target.kind, TransformTarget::Kind::Object);
        EXPECT_EQ(target.transform, instance);
    }
    EXPECT_NE(resolve(disc).message.find("asset instance"), std::string::npos);
    jitnodes::AssetLibrary::instance().uninstall("dg38Disc");
}
