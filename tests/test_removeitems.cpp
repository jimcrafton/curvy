#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    // ED-01: SketchDocument::removeItems on a document of two layers: A holds a circle and group G (with a circle), B holds a circle.
    class RemoveItemsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Remove", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            circleA_ = document_.addCircle(layerA_, 50.0f, 50.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            group_ = document_.addGroup(layerA_, "G");
            circleG_ = document_.addCircle(group_, 150.0f, 50.0f, 20.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
            layerB_ = document_.addLayer("B");
            circleB_ = document_.addCircle(layerB_, 250.0f, 50.0f, 20.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
        }

        std::string graphText() { return jitnodes::saveNetwork(document_.network()); }
        std::size_t depth() { return document_.undoStack().depth(); }
        std::string lastStep() { return document_.undoStack().undoDescription(); }
        // What a layer or group's merge takes (a shape counts as its last node).
        std::size_t itemCount(const NodeRef& object) { return document_.itemsOf(object).size(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, circleA_, group_, circleG_, layerB_, circleB_;
    };

}

TEST_F(RemoveItemsTest, aShapeGoesWithItsWholeChainAsOneStepNamedDelete) {
    const std::vector<NodeRef> chain = curvy::shapeChainOf(document_, circleA_);
    ASSERT_GE(chain.size(), 2u) << "a generator and its fill";
    const std::size_t before = depth();
    const auto result = document_.removeItems({circleA_});
    EXPECT_EQ(result.removed, 1u);
    EXPECT_EQ(result.skipped, 0u);
    EXPECT_EQ(depth(), before + 1);
    EXPECT_EQ(lastStep(), "Delete");
    for (const NodeRef& node : chain) {
        EXPECT_FALSE(document_.hasNode(node)) << "nothing of the chain is left";
    }
    EXPECT_EQ(itemCount(layerA_), 1u) << "only the group is left in A";
}

TEST_F(RemoveItemsTest, severalNodesOfOneShapeCountOnce) {
    const NodeRef generator = curvy::shapeOf(document_, circleA_);
    ASSERT_TRUE(generator.valid());
    ASSERT_NE(generator, circleA_);
    const auto result = document_.removeItems({generator, circleA_, circleA_});
    EXPECT_EQ(result.removed, 1u);
    EXPECT_EQ(lastStep(), "Delete");
}

TEST_F(RemoveItemsTest, aGroupGoesWithWhatItHoldsAndAnItemInsideItCountsWithIt) {
    const auto result = document_.removeItems({group_, circleG_});
    EXPECT_EQ(result.removed, 1u);
    EXPECT_FALSE(document_.hasNode(group_));
    EXPECT_EQ(itemCount(layerA_), 1u) << "the circle of A stays";
}

TEST_F(RemoveItemsTest, aLayerGoesWithEverythingInIt) {
    const auto result = document_.removeItems({layerA_});
    EXPECT_EQ(result.removed, 1u);
    EXPECT_EQ(document_.childrenOf().size(), 1u);
    EXPECT_EQ(document_.childrenOf().front(), layerB_);
}

TEST_F(RemoveItemsTest, aLockedLayerAndWhatIsInItAreLeftAndNothingLeftMeansNoStep) {
    document_.setObjectLocked(layerA_, true);
    const std::size_t before = depth();
    const auto result = document_.removeItems({circleA_, circleG_, group_, layerA_});
    EXPECT_EQ(result.removed, 0u);
    EXPECT_EQ(result.skipped, 4u) << "every item given is left: layer A, group G and the circles in them";
    EXPECT_EQ(depth(), before) << "no undo step";
    EXPECT_TRUE(document_.hasNode(circleA_));

    const auto some = document_.removeItems({circleA_, circleB_});
    EXPECT_EQ(some.removed, 1u) << "B's circle";
    EXPECT_EQ(some.skipped, 1u) << "A's circle, in a locked layer";
    EXPECT_TRUE(document_.hasNode(circleA_));
    EXPECT_FALSE(document_.hasNode(circleB_));
}

TEST_F(RemoveItemsTest, nothingThatIsAnItemChangesNothing) {
    const std::size_t before = depth();
    const auto result = document_.removeItems({NodeRef(), NodeRef(99999u)});
    EXPECT_EQ(result.removed, 0u);
    EXPECT_EQ(result.skipped, 0u);
    EXPECT_EQ(depth(), before);
}

TEST_F(RemoveItemsTest, aMixedSelectionIsOneStepNamedForItsCount) {
    const auto result = document_.removeItems({circleA_, group_, layerB_});
    EXPECT_EQ(result.removed, 3u);
    EXPECT_EQ(lastStep(), "Delete 3 items");
    EXPECT_EQ(document_.childrenOf().size(), 1u);
    EXPECT_EQ(itemCount(layerA_), 0u);

    document_.undoStack().undo();
    const auto shapes = document_.removeItems({circleA_, circleG_, circleB_});
    EXPECT_EQ(shapes.removed, 3u);
    EXPECT_EQ(lastStep(), "Delete 3 shapes");
}

TEST_F(RemoveItemsTest, undoAndRedoRestoreExactlyWithKeys) {
    const NodeRef generator = curvy::shapeOf(document_, circleG_);
    document_.setTime(0.0);
    document_.setGraphKey(generator, "radius", 10.0f);
    document_.setTime(1.0);
    document_.setGraphKey(generator, "radius", 40.0f);
    ASSERT_EQ(document_.node(generator).keyframes("radius").size(), 2u);
    const std::string before = graphText();

    document_.removeItems({circleA_, group_, layerB_});
    const std::string after = graphText();
    ASSERT_NE(after, before);
    document_.undoStack().undo();
    EXPECT_EQ(graphText(), before) << "undo puts everything back";
    ASSERT_TRUE(document_.hasNode(generator));
    EXPECT_EQ(document_.node(generator).keyframes("radius").size(), 2u) << "the keys came back";
    document_.undoStack().redo();
    EXPECT_EQ(graphText(), after);
}
