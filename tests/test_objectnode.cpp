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

namespace {

    // An object as a file of version 3 held it: merge -> a transform node tagged object:xform, which is shown.
    NodeId addOldXform(ObjectNode& obj) {
        Network& inner = obj.network();
        const NodeId xform = inner.addNode("transform", "objectXform");
        inner.node(xform).addTag(curvy::objectXformTag);
        inner.connect(obj.mergeId(), xform);
        inner.setDisplayNode(xform);
        return xform;
    }

}

TEST_F(ObjectNodeTest, anOldXformNodeMovesOntoTheObjectAndDrawsTheSameAtEveryTime) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType, "Group1");
    ObjectNode& obj = object(net, id);
    const NodeId line = addLineTo(obj, 4.0f);
    obj.network().node(line).setFloat("length", 10.0f);
    const NodeId xform = addOldXform(obj);
    jitnodes::Node& old = obj.network().node(xform);
    old.setKeyframes("tx", {{0.0, 0.0f, jitnodes::KeyInterp::linear}, {2.0, 20.0f, jitnodes::KeyInterp::linear}});
    old.setExpression("ty", "parent.opacity * 10");
    old.setFloat("rot", 30.0f);
    old.setFloat("px", 5.0f);
    old.addParamTag("rot", "group:turn");
    old.setTransformOffset(jitnodes::Matrix2D::translation(1.0, 2.0));
    obj.network().node(line).setExpression("y", "objectXform.rot / 10");
    net.setDisplayNode(id);
    EXPECT_FALSE(obj.validate().empty()) << "an old xform node is reported";

    std::vector<std::vector<float>> before;
    for (const double t : {0.0, 0.5, 1.0, 2.0}) {
        net.setTime(t);
        const auto geo = net.cookDisplay();
        before.push_back({geo->x()[0], geo->y()[0], geo->x()[3], geo->y()[3]});
    }

    std::vector<std::string> notes;
    ASSERT_TRUE(obj.absorbOldXform(notes));
    EXPECT_TRUE(obj.validate().empty()) << obj.validate();
    EXPECT_EQ(obj.network().nodeIds().size(), 2u) << "the merge and the line are left";
    EXPECT_EQ(obj.network().displayNode(), obj.mergeId());
    EXPECT_EQ(obj.keyframes("tx").size(), 2u);
    EXPECT_EQ(obj.expression("ty"), "opacity * 10") << "parent. inside is the object's own parameter on the object";
    EXPECT_EQ(obj.baseFloat("rot"), 30.0f);
    EXPECT_EQ(obj.userParamTags("rot"), std::vector<std::string>{"group:turn"});
    EXPECT_TRUE(obj.transformOffset() == jitnodes::Matrix2D::translation(1.0, 2.0));
    EXPECT_EQ(obj.network().node(line).expression("y"), "parent.rot / 10");
    EXPECT_FALSE(notes.empty());

    for (std::size_t i = 0; i < before.size(); ++i) {
        net.setTime(std::vector<double>{0.0, 0.5, 1.0, 2.0}[i]);
        const auto geo = net.cookDisplay();
        EXPECT_NEAR(geo->x()[0], before[i][0], 1e-3) << "at time index " << i;
        EXPECT_NEAR(geo->y()[0], before[i][1], 1e-3);
        EXPECT_NEAR(geo->x()[3], before[i][2], 1e-3);
        EXPECT_NEAR(geo->y()[3], before[i][3], 1e-3);
    }
    EXPECT_FALSE(obj.absorbOldXform(notes)) << "nothing left to absorb";
}

TEST_F(ObjectNodeTest, anOldXformExpressionThatReadsInsideIsDroppedWithItsValueKept) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType, "Group1");
    ObjectNode& obj = object(net, id);
    const NodeId line = addLineTo(obj, 2.0f);
    obj.network().node(line).setFloat("length", 7.0f);
    const NodeId xform = addOldXform(obj);
    obj.network().node(xform).setExpression("tx", obj.network().node(line).name() + ".length");

    std::vector<std::string> notes;
    ASSERT_TRUE(obj.absorbOldXform(notes));
    EXPECT_TRUE(obj.expression("tx").empty());
    EXPECT_FLOAT_EQ(obj.baseFloat("tx"), 7.0f);
    ASSERT_FALSE(notes.empty());
    EXPECT_NE(notes.front().find("dropped"), std::string::npos) << notes.front();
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

TEST_F(ObjectNodeTest, aFileWithAnUnshownMergeIsRepairedOnRequest) {
    Network net;
    const NodeId id = net.addNode(curvy::objectNodeType);
    ObjectNode& obj = object(net, id);
    const NodeId line = addLineTo(obj, 2.0f);
    obj.network().setDisplayNode(line);
    EXPECT_FALSE(obj.validate().empty());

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
