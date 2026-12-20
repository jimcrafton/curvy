#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <functional>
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
    EXPECT_FALSE(document_.node(document_.ownTransformOf(inside[0])).transformOffset() == Matrix2D()) << "the move into B's space is the item's offset";
}

TEST_F(GroupItemsTest, intoATransformedGroupTheOffsetBecomesTheGroupsInverse) {
    document_.setObjectTransform(group_, {{"tx", 10.0f}, {"rot", 90.0f}, {"sx", 2.0f}});
    const auto before = box(a1_);
    const Matrix2D g = document_.transformMatrixAt(document_.itemTransform(group_), 0.0);

    const std::vector<NodeRef> moved = document_.moveItemsInto({a1_}, group_);
    ASSERT_EQ(moved.size(), 1u);
    EXPECT_EQ(lastStep(), "Move Into G");
    EXPECT_EQ(document_.itemsOf(group_).size(), 2u);
    const Matrix2D offset = document_.node(document_.ownTransformOf(moved[0])).transformOffset();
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
    const NodeRef own = document_.ownTransformOf(released[0]);
    ASSERT_TRUE(own.valid());
    EXPECT_FALSE(document_.node(own).keyframes("rot").empty()) << "the group's turn is now the item's";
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

TEST_F(GroupItemsTest, nameReferencesAMoveSplitsBecomePathsAndOnlyTheGroupsOwnRefuseAnUngroup) {
    // A shape object's own parameters sit in the group's network: they read the group (parent.) and the items beside them.
    jitnodes::Node& inner = document_.node(document_.itemOf(g1_));
    inner.setExpression("tx", "parent.tx + 10");
    const std::size_t steps = document_.undoStack().depth();
    try {
        document_.ungroup(group_);
        FAIL() << "an expression that reads the group's own transform must refuse the ungroup";
    } catch (const std::runtime_error& refused) {
        EXPECT_NE(std::string(refused.what()).find("parent."), std::string::npos) << refused.what();
    }
    inner.setExpression("tx", "");

    EXPECT_EQ(document_.undoStack().depth(), steps);

    // a1 reads a2, which stays behind: the reference becomes a path that still reads a2, in the move's one step.
    const NodeRef a2Object = document_.itemOf(a2_);
    const std::string other = document_.node(a2Object).name();
    document_.setObjectTransform(a2Object, {{"tx", 12.0f}});
    const std::size_t before = document_.undoStack().depth();
    document_.node(document_.itemOf(a1_)).setExpression("tx", other + ".tx + 1");
    const std::vector<NodeRef> moved = document_.moveItemsInto({a1_}, group_);
    ASSERT_EQ(moved.size(), 1u);
    EXPECT_EQ(document_.undoStack().depth(), before + 1);
    EXPECT_EQ(document_.node(moved[0]).expression("tx"), "ch(\"../../" + other + "/tx\") + 1");
    EXPECT_FLOAT_EQ(document_.networkOf(moved[0].scope).paramValue(moved[0].id, "tx"), 13.0f);
    document_.setObjectTransform(a2Object, {{"tx", 20.0f}});
    EXPECT_FLOAT_EQ(document_.networkOf(moved[0].scope).paramValue(moved[0].id, "tx"), 21.0f);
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

TEST_F(GroupItemsTest, aParameterPathIsRewrittenWhenAMoveSeparatesItsEndsAndGoesAlongWithBoth) {
    const NodeRef reader = generator(a1_);
    const std::string shapeName = document_.node(document_.itemOf(a2_)).name();
    const std::string targetName = document_.node(generator(a2_)).name();
    const std::string path = "../../" + shapeName + "/" + targetName + "/radius";
    document_.node(reader).setExpression("radius", "ch(\"" + path + "\") * 2");
    document_.node(generator(a2_)).setFloat("radius", 6.0f);
    std::vector<std::string> logged;
    document_.onPathsRewritten.add([&logged](curvy::GraphDocument&, const std::string& message) {
        logged.push_back(message);
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    // The reader whose radius expression holds a path, wherever the moves left it, and what it shows.
    const auto readerValue = [this](std::string& expression) {
        float value = -1.0f;
        const std::function<void(jitnodes::Network&)> visit = [&](jitnodes::Network& net) {
            for (const jitnodes::NodeId id : net.nodeIds()) {
                jitnodes::Node& n = net.node(id);
                if (n.hasFloat("radius") && n.expression("radius").find("ch(\"") != std::string::npos) {
                    expression = n.expression("radius");
                    value = net.paramValue(id, "radius");
                }
                if (jitnodes::Network* child = n.childNetwork(); child != nullptr && child->nodeCount() > 0) {
                    visit(*child);
                }
            }
        };
        visit(document_.network());
        return value;
    };
    std::string expression;
    EXPECT_FLOAT_EQ(readerValue(expression), 12.0f);
    const std::size_t steps = document_.undoStack().depth();
    // The reader moves into G, then the target does: either way the path still reads a2's radius, and the move is one step.
    for (const NodeRef& moving : {a1_, a2_}) {
        document_.moveItemsInto({moving}, group_);
        EXPECT_EQ(document_.undoStack().depth(), steps + 1);
        EXPECT_FLOAT_EQ(readerValue(expression), 12.0f) << expression;
        EXPECT_NE(expression, "ch(\"" + path + "\") * 2");
        ASSERT_FALSE(logged.empty());
        EXPECT_NE(logged.back().find("Rewrote a parameter path"), std::string::npos) << logged.back();
        document_.undoStack().undo();
        EXPECT_EQ(document_.node(reader).expression("radius"), "ch(\"" + path + "\") * 2");
    }
    EXPECT_EQ(document_.undoStack().depth(), steps);

    // Out of the group, a path from inside it climbs one level fewer.
    const NodeRef inGroup = generator(g1_);
    document_.node(reader).setExpression("radius", "");
    document_.node(inGroup).setExpression("radius", "ch(\"../../../" + shapeName + "/" + targetName + "/radius\")");
    EXPECT_FLOAT_EQ(readerValue(expression), 6.0f);
    document_.ungroup(group_);
    EXPECT_FLOAT_EQ(readerValue(expression), 6.0f);
    EXPECT_EQ(expression, "ch(\"../../" + shapeName + "/" + targetName + "/radius\")");
    document_.undoStack().undo();
    document_.node(inGroup).setExpression("radius", "");
    document_.node(reader).setExpression("radius", "ch(\"" + path + "\") * 2");

    // Moved together beside g1, which has a2's name in the group: a2 is renamed there and the path follows it, not g1.
    document_.node(generator(a2_)).setFloat("radius", 7.0f);
    document_.moveItemsInto({a1_, a2_}, group_);
    jitnodes::Network* readerNet = nullptr;
    jitnodes::NodeId readerId = jitnodes::invalidNodeId;
    for (const NodeRef& movedItem : document_.itemsOf(group_)) {
        jitnodes::Network& inside = document_.networkOf(document_.scopeOfSubnet(movedItem));
        for (const jitnodes::NodeId id : inside.nodeIds()) {
            if (inside.node(id).hasFloat("radius") && inside.node(id).expression("radius").find("ch(\"../../") != std::string::npos) {
                readerNet = &inside;
                readerId = id;
            }
        }
    }
    ASSERT_NE(readerNet, nullptr) << "moved together, the path goes along";
    EXPECT_FLOAT_EQ(readerNet->paramValue(readerId, "radius"), 14.0f);
}
