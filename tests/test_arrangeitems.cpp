#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using Arrange = curvy::SketchDocument::Arrange;

    // ED-05: SketchDocument::arrangeItems and reorderItems. Layer A holds, bottom first, circles a1 a2, group G, circle a3; layer B one
    // circle.
    class ArrangeItemsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Arrange", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            a1_ = circle(layerA_, 10.0f);
            a2_ = circle(layerA_, 60.0f);
            group_ = document_.addGroup(layerA_, "G");
            a3_ = circle(layerA_, 110.0f);
            layerB_ = document_.addLayer("B");
            b1_ = circle(layerB_, 160.0f);
        }

        NodeRef circle(const NodeRef& layer, float x) {
            return document_.itemOf(document_.addCircle(layer, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f)));
        }
        std::vector<NodeRef> itemsOfA() { return document_.itemsOf(layerA_); }
        std::size_t depth() { return document_.undoStack().depth(); }
        std::string lastStep() { return document_.undoStack().undoDescription(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, a1_, a2_, group_, a3_, layerB_, b1_;
    };

}

TEST_F(ArrangeItemsTest, theFixtureIsBottomFirst) {
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a1_, a2_, group_, a3_}));
}

TEST_F(ArrangeItemsTest, forwardAndBackwardPassOneItem) {
    const auto result = document_.arrangeItems({a1_}, Arrange::BringForward);
    EXPECT_EQ(result.moved, 1u);
    EXPECT_EQ(lastStep(), "Bring Forward");
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a2_, a1_, group_, a3_}));

    document_.arrangeItems({a3_}, Arrange::SendBackward);
    EXPECT_EQ(lastStep(), "Send Backward");
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a2_, a1_, a3_, group_}));
}

TEST_F(ArrangeItemsTest, frontAndBackKeepTheOrderOfSeveralItems) {
    document_.arrangeItems({a2_, a1_}, Arrange::BringToFront);
    EXPECT_EQ(lastStep(), "Bring to Front");
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{group_, a3_, a1_, a2_})) << "a1 stays below a2";

    document_.arrangeItems({a2_, a3_}, Arrange::SendToBack);
    EXPECT_EQ(lastStep(), "Send to Back");
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a3_, a2_, group_, a1_}));
}

TEST_F(ArrangeItemsTest, severalItemsTogetherMoveForwardAsABlock) {
    document_.arrangeItems({a1_, a2_}, Arrange::BringForward);
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{group_, a1_, a2_, a3_}));
}

TEST_F(ArrangeItemsTest, alreadyThereMakesNoStep) {
    const std::size_t before = depth();
    auto result = document_.arrangeItems({a3_}, Arrange::BringToFront);
    EXPECT_EQ(result.moved, 0u);
    result = document_.arrangeItems({a3_}, Arrange::BringForward);
    EXPECT_EQ(result.moved, 0u);
    result = document_.arrangeItems({a1_, a2_}, Arrange::SendToBack);
    EXPECT_EQ(result.moved, 0u);
    result = document_.arrangeItems({NodeRef(), NodeRef(99999u)}, Arrange::SendToBack);
    EXPECT_EQ(result.moved, 0u);
    EXPECT_EQ(depth(), before);
}

TEST_F(ArrangeItemsTest, anyNodeOfAShapeStandsForItAndCountsOnce) {
    const NodeRef generator = curvy::shapeOf(document_, a1_);
    ASSERT_TRUE(generator.valid());
    const auto result = document_.arrangeItems({generator, a1_}, Arrange::BringToFront);
    EXPECT_EQ(result.moved, 1u);
    EXPECT_EQ(itemsOfA().back(), a1_);
}

TEST_F(ArrangeItemsTest, itemsOfSeveralParentsMoveInEachAsOneStep) {
    const NodeRef inner = circle(group_, 80.0f);
    const NodeRef inner2 = circle(group_, 90.0f);
    const std::size_t before = depth();
    const auto result = document_.arrangeItems({a1_, inner, layerA_}, Arrange::BringToFront);
    EXPECT_EQ(result.moved, 3u);
    EXPECT_EQ(depth(), before + 1);
    EXPECT_EQ(itemsOfA().back(), a1_);
    EXPECT_EQ(document_.itemsOf(group_), (std::vector<NodeRef>{inner2, inner}));
    EXPECT_EQ(document_.childrenOf(), (std::vector<NodeRef>{layerB_, layerA_})) << "a layer moves among the layers";
}

TEST_F(ArrangeItemsTest, lockedItemsStayAndAreCounted) {
    document_.setObjectLocked(layerA_, true);
    const std::size_t before = depth();
    auto result = document_.arrangeItems({a1_, group_}, Arrange::BringToFront);
    EXPECT_EQ(result.moved, 0u);
    EXPECT_EQ(result.skipped, 2u);
    EXPECT_EQ(depth(), before);
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a1_, a2_, group_, a3_}));

    const NodeRef b2 = circle(layerB_, 200.0f);
    result = document_.arrangeItems({a1_, b1_}, Arrange::BringToFront);
    EXPECT_EQ(result.moved, 1u);
    EXPECT_EQ(result.skipped, 1u);
    EXPECT_EQ(document_.itemsOf(layerB_), (std::vector<NodeRef>{b2, b1_}));
}

TEST_F(ArrangeItemsTest, undoAndRedoRestoreTheOrder) {
    const std::string before = jitnodes::saveNetwork(document_.network());
    document_.arrangeItems({a1_, b1_}, Arrange::BringToFront);
    const std::string after = jitnodes::saveNetwork(document_.network());
    document_.undoStack().undo();
    EXPECT_EQ(jitnodes::saveNetwork(document_.network()), before);
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a1_, a2_, group_, a3_}));
    document_.undoStack().redo();
    EXPECT_EQ(jitnodes::saveNetwork(document_.network()), after);
}

TEST_F(ArrangeItemsTest, reorderItemsTakesAPermutationOfShapesAndGroups) {
    document_.reorderItems(layerA_, {a3_, group_, a2_, a1_});
    EXPECT_EQ(lastStep(), "Reorder");
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a3_, group_, a2_, a1_}));
    const std::size_t before = depth();
    document_.reorderItems(layerA_, {a3_, group_, a2_, a1_});
    EXPECT_EQ(depth(), before) << "the same order is no step";
    EXPECT_THROW(document_.reorderItems(layerA_, {a3_, group_, a2_}), std::runtime_error);
    EXPECT_THROW(document_.reorderItems(layerA_, {a3_, group_, a2_, b1_}), std::runtime_error);
    EXPECT_THROW(document_.reorderItems(a1_, {a1_}), std::runtime_error) << "a shape holds no items";
}

TEST_F(ArrangeItemsTest, reorderChildrenKeepsTheShapesInPlace) {
    const NodeRef group2 = document_.addGroup(layerA_, "G2");
    ASSERT_EQ(itemsOfA(), (std::vector<NodeRef>{a1_, a2_, group_, a3_, group2}));
    document_.reorderChildren(layerA_, {group2, group_});
    EXPECT_EQ(lastStep(), "Reorder Groups");
    EXPECT_EQ(itemsOfA(), (std::vector<NodeRef>{a1_, a2_, group2, a3_, group_})) << "the shapes are kept, the groups swapped";
}
