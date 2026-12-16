#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <gtest/gtest.h>

namespace {

    class SketchNodesTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.buildSampleLayers();
            layer_ = document_.childrenOf()[0];
            group_ = document_.childrenOf(layer_)[0];
        }

        // The first node of `type` in `object`, looking into its shape objects.
        curvy::NodeRef find(const curvy::NodeRef& object, const std::string& type) {
            const std::uint32_t scope = document_.scopeOfSubnet(object);
            for (const jitnodes::NodeId id : document_.networkOf(scope).nodeIds()) {
                const curvy::NodeRef ref(scope, id);
                if (document_.node(ref).typeName() == type) {
                    return ref;
                }
                if (document_.node(ref).hasTag(curvy::shapeTag)) {
                    const curvy::NodeRef inside = find(ref, type);
                    if (inside.valid()) {
                        return inside;
                    }
                }
            }
            return curvy::NodeRef();
        }

        std::size_t circles() { return document_.artwork() == nullptr ? 0 : document_.artwork()->primitiveCount(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        curvy::NodeRef layer_, group_;
    };

}

TEST_F(SketchNodesTest, bypassingAFillStopsItsLookAndUndoes) {
    const curvy::NodeRef fill = find(group_, "curvyFill");
    ASSERT_TRUE(fill.valid());
    document_.setNodeBypassed(fill, true);
    EXPECT_TRUE(document_.node(fill).bypassed());
    const auto* alpha = document_.artwork()->findAttrib(jitnodes::AttribClass::primitive, "fill.a");
    ASSERT_NE(alpha, nullptr);   // the other circles still have theirs
    document_.undoStack().undo();
    EXPECT_FALSE(document_.node(fill).bypassed());
}

TEST_F(SketchNodesTest, structuralNodesCannotBeBypassed) {
    const curvy::NodeRef merge(document_.scopeOfSubnet(group_), static_cast<curvy::ObjectNode&>(document_.node(group_)).mergeId());
    EXPECT_THROW(document_.setNodeBypassed(merge, true), std::runtime_error);
}

TEST_F(SketchNodesTest, freezingKeepsTheResultAndUnfreezingReleasesIt) {
    const curvy::NodeRef fill = find(group_, "curvyFill");
    document_.setNodeFrozen(fill, true);
    EXPECT_TRUE(document_.node(fill).frozen());
    document_.setNodeFrozen(fill, false);
    EXPECT_FALSE(document_.node(fill).frozen());
}

TEST_F(SketchNodesTest, displayingALayerShowsOnlyItsShapes) {
    EXPECT_EQ(circles(), 4u);
    document_.setNodeDisplayed(layer_);
    EXPECT_EQ(circles(), 2u);   // Layer1 holds Group1 and Group2
    document_.undoStack().undo();
    EXPECT_EQ(circles(), 4u);
    const curvy::NodeRef fill = find(group_, "curvyFill");
    const curvy::NodeRef shape = document_.itemOf(fill);
    EXPECT_THROW(document_.setNodeDisplayed(shape), std::runtime_error) << "a group shows its merge";

    const curvy::NodeRef circle = find(group_, "circle");
    document_.setNodeDisplayed(circle);   // a shape object shows any node of its chain
    EXPECT_EQ(document_.networkOf(circle.scope).displayNode(), circle.id);
    document_.undoStack().undo();
    EXPECT_EQ(document_.networkOf(fill.scope).displayNode(), fill.id);
}

TEST_F(SketchNodesTest, groupingAShapeChainWrapsItAndUngroupingGivesItBack) {
    const curvy::NodeRef fill = find(group_, "curvyFill");
    const std::uint32_t scope = document_.scopeOfSubnet(group_);
    const std::size_t before = document_.networkOf(scope).nodeCount();

    const curvy::NodeRef inner = document_.groupNode(fill);
    EXPECT_TRUE(document_.node(inner).hasTag(curvy::groupTag));
    EXPECT_EQ(document_.networkOf(scope).nodeCount(), before);   // the fill's shape object went inside, a group took its place
    EXPECT_EQ(circles(), 4u);
    EXPECT_EQ(document_.childrenOf(group_).size(), 1u);

    const std::vector<curvy::NodeRef> back = document_.ungroup(inner);
    ASSERT_EQ(back.size(), 1u);
    EXPECT_EQ(document_.networkOf(scope).nodeCount(), before);
    EXPECT_TRUE(document_.node(back.front()).hasTag(curvy::shapeTag));
    EXPECT_TRUE(find(back.front(), "curvyFill").valid());
    EXPECT_EQ(circles(), 4u);

    document_.undoStack().undo();
    EXPECT_EQ(document_.childrenOf(group_).size(), 1u);
    document_.undoStack().undo();
    EXPECT_EQ(document_.networkOf(scope).nodeCount(), before);
}

TEST_F(SketchNodesTest, aLayerOrAGroupCannotBeGroupedAndAMovedGroupIsUngroupedIntoItsItemsOffsets) {
    EXPECT_THROW(document_.groupNode(group_), std::runtime_error);
    const curvy::NodeRef merge(document_.scopeOfSubnet(group_), static_cast<curvy::ObjectNode&>(document_.node(group_)).mergeId());
    EXPECT_THROW(document_.groupNode(merge), std::runtime_error);
    EXPECT_THROW(document_.ungroup(layer_), std::runtime_error);

    document_.setGraphFloats(group_, {{"tx", 10.0f}}, "Move");
    const std::vector<curvy::NodeRef> released = document_.ungroup(group_);   // ED-04: the move goes into the items' offsets
    ASSERT_EQ(released.size(), 1u);
    const jitnodes::Matrix2D offset = document_.node(document_.ownTransformOf(released.front())).transformOffset();
    EXPECT_NEAR(offset.e, 10.0, 1e-4);
}

TEST_F(SketchNodesTest, ungroupingAGroupOfSeveralShapesFillsTheLayersMerge) {
    const curvy::NodeRef extra = document_.addGroup(layer_, "Pair");
    auto& pair = static_cast<curvy::ObjectNode&>(document_.node(extra));
    curvy::objecttree::addCircle(pair.network(), pair.mergeId(), 5.0f, 5.0f, 3.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    curvy::objecttree::addCircle(pair.network(), pair.mergeId(), 9.0f, 9.0f, 3.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    document_.graphReplaced();
    EXPECT_EQ(circles(), 6u);

    const std::vector<curvy::NodeRef> out = document_.ungroup(extra);
    EXPECT_EQ(out.size(), 2u);
    EXPECT_EQ(circles(), 6u);
    EXPECT_EQ(document_.childrenOf(layer_).size(), 2u);   // Group1 and Group2 remain
}
