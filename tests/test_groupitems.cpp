#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using jitnodes::Matrix2D;

    // ED-04: groupItems, moveItemsInto and ungroup keep what the items draw. Layer A holds, bottom first, circle a1, group G (circle g1),
    // circle a2; layer B one circle b1.
    class GroupItemsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Group", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            a1_ = circle(layerA_, 10.0f);
            group_ = document_.addGroup(layerA_, "G");
            g1_ = circle(group_, 100.0f);
            a2_ = circle(layerA_, 60.0f);
            layerB_ = document_.addLayer("B");
            b1_ = circle(layerB_, 160.0f);
        }

        NodeRef circle(const NodeRef& parent, float x) {
            return document_.addCircle(parent, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        // The box an item draws, at time t.
        std::array<double, 4> box(const NodeRef& item, double t = 0.0) {
            document_.setTime(t);
            std::array<double, 4> b{};
            EXPECT_TRUE(curvy::SketchDocument::copiedItemsBounds(document_.copyItems({item}), b[0], b[1], b[2], b[3]));
            return b;
        }
        void expectSameBox(const std::array<double, 4>& a, const std::array<double, 4>& b) {
            for (std::size_t i = 0; i < 4; ++i) {
                EXPECT_NEAR(a[i], b[i], 0.02) << "side " << i;
            }
        }
        void key(const NodeRef& xform, const char* name, float from, float to) {
            jitnodes::Keyframe first;
            first.time = 0.0;
            first.value = from;
            jitnodes::Keyframe last;
            last.time = 1.0;
            last.value = to;
            document_.node(xform).setKeyframes(name, {first, last});
        }
        NodeRef generator(const NodeRef& node) { return curvy::shapeOf(document_, node); }
        std::string lastStep() { return document_.undoStack().undoDescription(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, a1_, group_, g1_, a2_, layerB_, b1_;
    };

    const double kFrames[] = {0.0, 0.25, 0.5, 0.75, 1.0, 1.5};

}

TEST_F(GroupItemsTest, groupPutsTheItemsInANewGroupWhereTheTopmostWasAsOneStep) {
    const auto before1 = box(a1_);
    const auto before2 = box(a2_);
    const std::size_t steps = document_.undoStack().depth();

    const NodeRef group = document_.groupItems({a1_, a2_});
    EXPECT_EQ(lastStep(), "Group");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    const std::vector<NodeRef> items = document_.itemsOf(layerA_);
    ASSERT_EQ(items.size(), 2u);
    EXPECT_EQ(items[0], group_);
    EXPECT_EQ(items[1], group) << "the group stands where a2, the topmost, was";
    const std::vector<NodeRef> inside = document_.itemsOf(group);
    ASSERT_EQ(inside.size(), 2u);
    expectSameBox(box(inside[0]), before1);
    expectSameBox(box(inside[1]), before2);

    document_.undoStack().undo();
    EXPECT_EQ(document_.itemsOf(layerA_).size(), 3u);
}

TEST_F(GroupItemsTest, groupingAcrossLayersKeepsWhatTheItemsDraw) {
    document_.setObjectTransform(layerB_, {{"tx", 20.0f}, {"rot", 30.0f}, {"sx", 1.5f}});
    const auto before = box(a2_);
    const NodeRef group = document_.groupItems({a2_, b1_});
    EXPECT_EQ(document_.parentOfScope(group.scope), layerB_) << "the group goes into the topmost item's layer";
    const std::vector<NodeRef> inside = document_.itemsOf(group);
    ASSERT_EQ(inside.size(), 2u);
    expectSameBox(box(inside[0]), before);
    EXPECT_FALSE(document_.transformOffset(inside[0]) == Matrix2D()) << "the move into B's space is the item's offset";
}

TEST_F(GroupItemsTest, intoATransformedGroupTheOffsetBecomesTheGroupsInverse) {
    document_.setObjectTransform(group_, {{"tx", 10.0f}, {"rot", 90.0f}, {"sx", 2.0f}});
    const auto before = box(a1_);
    const Matrix2D g = document_.transformMatrixAt(document_.itemTransform(group_), 0.0);

    const std::vector<NodeRef> moved = document_.moveItemsInto({a1_}, group_);
    ASSERT_EQ(moved.size(), 1u);
    EXPECT_EQ(lastStep(), "Move Into G");
    EXPECT_EQ(document_.itemsOf(group_).size(), 2u);
    const Matrix2D offset = document_.transformOffset(moved[0]);
    const Matrix2D expected = g.inverse();
    EXPECT_NEAR(offset.a, expected.a, 1e-5);
    EXPECT_NEAR(offset.b, expected.b, 1e-5);
    EXPECT_NEAR(offset.c, expected.c, 1e-5);
    EXPECT_NEAR(offset.d, expected.d, 1e-5);
    EXPECT_NEAR(offset.e, expected.e, 1e-3);
    EXPECT_NEAR(offset.f, expected.f, 1e-3);
    expectSameBox(box(moved[0]), before);
}

TEST_F(GroupItemsTest, aGroupScaledToNothingIsRefusedAndNothingChanges) {
    document_.setObjectTransform(group_, {{"sx", 0.0f}});
    const std::size_t steps = document_.undoStack().depth();
    try {
        document_.moveItemsInto({a1_}, group_);
        FAIL() << "a move into a group scaled to nothing must be refused";
    } catch (const std::runtime_error& refused) {
        EXPECT_NE(std::string(refused.what()).find("scaled to nothing"), std::string::npos) << refused.what();
    }
    EXPECT_EQ(document_.undoStack().depth(), steps);
    EXPECT_EQ(document_.itemsOf(layerA_).size(), 3u);
    EXPECT_THROW(document_.ungroup(group_), std::runtime_error) << "its items would be flattened";
    EXPECT_EQ(document_.undoStack().depth(), steps);
}

TEST_F(GroupItemsTest, ungroupingAnAnimatedGroupRewritesItsItemsSoEveryFrameStays) {
    const NodeRef xform = document_.itemTransform(group_);
    document_.setObjectTransform(group_, {{"px", 100.0f}, {"py", 50.0f}});
    key(xform, "rot", 0.0f, 90.0f);
    key(xform, "tx", 0.0f, 40.0f);
    std::vector<std::array<double, 4>> before;
    for (const double t : kFrames) {
        before.push_back(box(g1_, t));
    }
    document_.setTime(0.5);

    const std::vector<NodeRef> released = document_.ungroup(group_);
    ASSERT_EQ(released.size(), 1u);
    EXPECT_EQ(lastStep(), "Ungroup");
    const NodeRef local = document_.itemTransform(released[0]);
    ASSERT_TRUE(local.valid());
    EXPECT_FALSE(document_.node(local).keyframes("rot").empty()) << "the group's turn is now the item's";
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSameBox(box(released[0], kFrames[i]), before[i]);
    }
}

TEST_F(GroupItemsTest, movingIntoAnAnimatedGroupKeepsEveryFrame) {
    const NodeRef xform = document_.itemTransform(group_);
    key(xform, "rot", 0.0f, 45.0f);
    key(xform, "sx", 1.0f, 2.0f);
    std::vector<std::array<double, 4>> before;
    for (const double t : kFrames) {
        before.push_back(box(a1_, t));
    }
    document_.setTime(0.0);
    const std::vector<NodeRef> moved = document_.moveItemsInto({a1_}, group_);
    ASSERT_EQ(moved.size(), 1u);
    for (std::size_t i = 0; i < before.size(); ++i) {
        expectSameBox(box(moved[0], kFrames[i]), before[i]);
    }
}

TEST_F(GroupItemsTest, expressionsThatWouldReadSomethingElseAreRefused) {
    jitnodes::Node& inner = document_.node(generator(g1_));
    inner.setExpression("radius", "objectXform.tx + 10");
    const std::size_t steps = document_.undoStack().depth();
    try {
        document_.ungroup(group_);
        FAIL() << "an expression that reads the group's own transform must refuse the ungroup";
    } catch (const std::runtime_error& refused) {
        EXPECT_NE(std::string(refused.what()).find("objectXform"), std::string::npos) << refused.what();
    }
    inner.setExpression("radius", "");

    const std::string other = document_.node(generator(a2_)).name();
    document_.node(generator(a1_)).setExpression("radius", other + ".radius");
    try {
        document_.moveItemsInto({a1_}, group_);
        FAIL() << "a1 reads a2, which stays behind";
    } catch (const std::runtime_error& refused) {
        EXPECT_NE(std::string(refused.what()).find(other), std::string::npos) << refused.what();
    }
    EXPECT_EQ(document_.undoStack().depth(), steps);
}

TEST_F(GroupItemsTest, layersAndNothingCannotBeGrouped) {
    EXPECT_THROW(document_.groupItems({layerA_}), std::runtime_error);
    EXPECT_THROW(document_.groupItems({}), std::runtime_error);
    EXPECT_THROW(document_.moveItemsInto({a1_}, a1_), std::runtime_error);
    EXPECT_THROW(document_.moveItemsInto({group_}, group_), std::runtime_error);
    EXPECT_TRUE(document_.moveItemsInto({g1_}, group_).empty()) << "an item already there stays";
}

TEST_F(GroupItemsTest, movingAGroupUnderAnotherKeepsWhatItDraws) {
    document_.setObjectTransform(layerB_, {{"tx", 30.0f}, {"rot", 45.0f}});
    const auto before = box(group_);
    const NodeRef moved = document_.moveGroup(group_, layerB_, 0);
    EXPECT_EQ(lastStep(), "Move Group");
    expectSameBox(box(moved), before);
    EXPECT_FALSE(document_.transformOffset(moved) == Matrix2D()) << "B's transform is undone by the group's offset";
}
