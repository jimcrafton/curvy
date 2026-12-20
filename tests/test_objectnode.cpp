#include "curvy/document/objectnode.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

using curvy::ObjectNode;
using jitnodes::Network;
using jitnodes::NodeId;

namespace {

    class ObjectNodeTest : public ::testing::Test {
    protected:
        void SetUp() override { curvy::registerObjectNodes(); }

        static ObjectNode& object(Network& net, NodeId id) { return static_cast<ObjectNode&>(net.node(id)); }

        // An object holding one line of `count` points in its merge.
        static NodeId addLineTo(ObjectNode& obj, float count) {
            Network& inner = obj.network();
            const NodeId line = inner.addNode("line");
            inner.node(line).setFloat("count", count);
            inner.connect(line, obj.mergeId(), 0);
            return line;
        }
    };

}

TEST_F(ObjectNodeTest, aNewObjectHasOnlyItsMergeAndShowsIt) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType);
    ObjectNode& obj = object(net, id);

    EXPECT_TRUE(obj.validate().empty());
    EXPECT_EQ(obj.network().nodeIds().size(), 1u);
    EXPECT_TRUE(obj.network().node(obj.mergeId()).hasTag(curvy::objectMergeTag));
    EXPECT_EQ(obj.network().displayNode(), obj.mergeId());
    EXPECT_TRUE(obj.hasObjectTransform());
}

TEST_F(ObjectNodeTest, anEmptyObjectCooksToNothingAndItsContentsFollowItsTransform) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType);
    ObjectNode& obj = object(net, id);
    EXPECT_EQ(net.cook(id)->pointCount(), 0u);

    addLineTo(obj, 3.0f);
    obj.setFloat("tx", 10.0f);
    const auto geo = net.cook(id);
    ASSERT_EQ(geo->pointCount(), 3u);
    EXPECT_FLOAT_EQ(geo->x()[0], 10.0f);
}

TEST_F(ObjectNodeTest, anIdentityTransformLeavesTheSavedTextAsItWas) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType, "Layer1");
    ObjectNode& obj = object(net, id);
    addLineTo(obj, 3.0f);
    const std::string plain = jitnodes::saveNetwork(net);
    obj.setFloat("sx", 2.0f);
    EXPECT_NE(jitnodes::saveNetwork(net), plain);
    obj.setFloat("sx", 1.0f);
    EXPECT_EQ(jitnodes::saveNetwork(net), plain);
}

TEST_F(ObjectNodeTest, theObjectsTransformAnimatesAndItsContentsReadItAsParent) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType, "Group1");
    ObjectNode& obj = object(net, id);
    const NodeId line = addLineTo(obj, 4.0f);
    obj.setKeyframes("tx", {{0.0, 0.0f, jitnodes::KeyInterp::linear}, {2.0, 20.0f, jitnodes::KeyInterp::linear}});
    obj.setTransformOffset(jitnodes::Matrix2D::translation(1.0, 2.0));
    obj.network().node(line).setExpression("y1", "parent.tx / 10");
    net.setDisplayNode(id);
    net.setTime(1.0);
    const auto geo = net.cookDisplay();
    ASSERT_EQ(geo->pointCount(), 4u);
    EXPECT_NEAR(geo->x()[0], 10.0f + 1.0f, 1e-3) << "keyed tx, then the offset";
    EXPECT_NEAR(geo->y()[0], 1.0f + 2.0f, 1e-3) << "the line reads parent.tx at the same time";
}

TEST_F(ObjectNodeTest, anObjectRoundTripsThroughSaveAndLoad) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType, "Layer1");
    ObjectNode& obj = object(net, id);
    obj.addTag("layer");
    obj.setFloat("locked", 1.0f);
    addLineTo(obj, 4.0f);

    Network loaded;
    jitnodes::loadNetwork(loaded, jitnodes::saveNetwork(net));
    ObjectNode& copy = object(loaded, id);
    EXPECT_TRUE(copy.validate().empty());
    EXPECT_TRUE(copy.hasTag("layer"));
    EXPECT_EQ(copy.getFloat("locked"), 1.0f);
    EXPECT_EQ(copy.network().nodeIds().size(), 2u);
    EXPECT_EQ(loaded.cook(id)->pointCount(), 4u);
}

TEST_F(ObjectNodeTest, anObjectSurvivesUndoStyleSnapshots) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType);
    const jitnodes::GraphSnapshot before = jitnodes::snapshotNetwork(net);
    addLineTo(object(net, id), 2.0f);
    const jitnodes::GraphSnapshot after = jitnodes::snapshotNetwork(net, &before);

    jitnodes::restoreSnapshot(net, before, &after);
    EXPECT_TRUE(object(net, id).validate().empty());
    EXPECT_EQ(net.cook(id)->pointCount(), 0u);
    jitnodes::restoreSnapshot(net, after, &before);
    EXPECT_TRUE(object(net, id).validate().empty());
    EXPECT_EQ(net.cook(id)->pointCount(), 2u);
}

TEST_F(ObjectNodeTest, aShapeObjectHasNoMergeAndShowsItsChainSurvivingSaveAndUndo) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType, "Shape1");
    ObjectNode& obj = object(net, id);
    const NodeId line = addLineTo(obj, 3.0f);
    const jitnodes::GraphSnapshot before = jitnodes::snapshotNetwork(net);
    curvy::objecttree::makeShape(obj);
    EXPECT_TRUE(obj.hasTag(curvy::shapeTag));
    EXPECT_TRUE(obj.validate().empty()) << obj.validate();
    EXPECT_EQ(obj.mergeId(), jitnodes::invalidNodeId);
    EXPECT_EQ(obj.network().nodeIds(), std::vector<NodeId>{line});
    EXPECT_EQ(obj.network().displayNode(), line);
    obj.setFloat("tx", 5.0f);
    ASSERT_EQ(net.cook(id)->pointCount(), 3u);
    EXPECT_FLOAT_EQ(net.cook(id)->x()[0], 5.0f);

    Network loaded;
    jitnodes::loadNetwork(loaded, jitnodes::saveNetwork(net));
    EXPECT_TRUE(object(loaded, id).validate().empty()) << "no merge comes back from the constructor's";
    EXPECT_EQ(object(loaded, id).network().nodeIds().size(), 1u);
    EXPECT_EQ(loaded.cook(id)->pointCount(), 3u);

    const jitnodes::GraphSnapshot after = jitnodes::snapshotNetwork(net, &before);
    jitnodes::restoreSnapshot(net, before, &after);
    EXPECT_TRUE(object(net, id).validate().empty());
    EXPECT_NE(object(net, id).mergeId(), jitnodes::invalidNodeId);
    jitnodes::restoreSnapshot(net, after, &before);
    EXPECT_TRUE(object(net, id).validate().empty());
    EXPECT_EQ(object(net, id).mergeId(), jitnodes::invalidNodeId);
}

TEST_F(ObjectNodeTest, onlyAnObjectOfOneChainBecomesAShapeAndABrokenShapeIsRepaired) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType);
    ObjectNode& obj = object(net, id);
    addLineTo(obj, 2.0f);
    const NodeId second = obj.network().addNode("line");
    obj.network().connect(second, obj.mergeId(), 1);
    EXPECT_THROW(curvy::objecttree::makeShape(obj), std::runtime_error);
    EXPECT_FALSE(obj.hasTag(curvy::shapeTag));
    EXPECT_NE(obj.mergeId(), jitnodes::invalidNodeId);

    obj.network().disconnect(obj.mergeId(), 1);
    curvy::objecttree::makeShape(obj);
    obj.network().setDisplayNode(jitnodes::invalidNodeId);
    EXPECT_FALSE(obj.validate().empty());
    EXPECT_TRUE(obj.repair());
    EXPECT_TRUE(obj.validate().empty());
}

TEST_F(ObjectNodeTest, aFileWithAnUnshownMergeIsRepairedOnRequest) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType);
    ObjectNode& obj = object(net, id);
    const NodeId merge = obj.mergeId();
    const NodeId line = addLineTo(obj, 2.0f);
    obj.network().setDisplayNode(line);
    EXPECT_FALSE(obj.validate().empty());
    EXPECT_EQ(obj.mergeId(), merge);   // found by its tag when it is not the node shown

    Network loaded;
    jitnodes::loadNetwork(loaded, jitnodes::saveNetwork(net));
    EXPECT_FALSE(object(loaded, id).validate().empty());
    EXPECT_TRUE(object(loaded, id).repair());
    EXPECT_TRUE(object(loaded, id).validate().empty());
    EXPECT_EQ(loaded.cook(id)->pointCount(), 2u);
    EXPECT_FALSE(object(loaded, id).repair());
}

TEST_F(ObjectNodeTest, nestedObjectsCookThroughEachOther) {
    Network net;
    const NodeId outerId = net.addNode(curvy::objectNodeType, "Layer1");
    ObjectNode& outer = object(net, outerId);
    const NodeId innerId = outer.network().addNode(curvy::objectNodeType, "Group1");
    outer.network().connect(innerId, outer.mergeId(), 0);
    ObjectNode& inner = static_cast<ObjectNode&>(outer.network().node(innerId));
    addLineTo(inner, 5.0f);
    EXPECT_EQ(net.cook(outerId)->pointCount(), 5u);

    const NodeId lineId = inner.network().inputOf(inner.mergeId(), 0);
    inner.network().setDisplayNode(lineId);
    EXPECT_FALSE(inner.validate().empty());
    EXPECT_TRUE(inner.repair());
    EXPECT_TRUE(inner.validate().empty());
    EXPECT_EQ(net.cook(outerId)->pointCount(), 5u);
}
