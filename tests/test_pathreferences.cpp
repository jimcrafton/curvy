#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/scripting/scriptconsole.h"
#include "pythonconsole.h"
#include "testowner.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/pathLinks.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

using curvy::NodeRef;

namespace {

    // AN-20: absolute paths, the page-position functions and paths rewritten by group, ungroup, move and paste. Layer A holds circle a1
    // and group G (turned and moved), which holds group H (scaled, offset) with circle h1; layer B holds circle b1, the reader.
    class PathReferencesTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Paths", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            a1_ = document_.itemOf(circle(layerA_, 10.0f));
            groupG_ = document_.addGroup(layerA_, "G");
            groupH_ = document_.addGroup(groupG_, "H");
            h1_ = document_.itemOf(circle(groupH_, 100.0f));
            layerB_ = document_.addLayer("B");
            b1_ = document_.itemOf(circle(layerB_, 160.0f));
            document_.setObjectTransform(groupG_, {{"tx", 20.0f}, {"rot", 30.0f}});
            document_.setObjectTransform(groupH_, {{"sx", 2.0f}, {"sy", 2.0f}});
            document_.node(groupH_).setTransformOffset(jitnodes::Matrix2D::translation(5.0, 0.0));
            document_.setObjectTransform(h1_, {{"tx", 3.0f}, {"ty", 4.0f}});
            document_.onPathsRewritten.add([this](curvy::GraphDocument&, const std::string& message) {
                rewrites_.push_back(message);
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }

        NodeRef circle(const NodeRef& parent, float x) {
            return document_.addCircle(parent, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        std::string name(const NodeRef& ref) { return document_.node(ref).name(); }
        // The node's path from the document's root: "/A/G/H/circle2".
        std::string absolute(const NodeRef& ref) {
            std::string text;
            for (const std::string& part : jitnodes::nodeChain(document_.networkOf(ref.scope), ref.id)) {
                text += "/" + part;
            }
            return text;
        }
        float value(const NodeRef& ref, const std::string& param, double t = 0.0) {
            return document_.networkOf(ref.scope).paramValueAt(ref.id, param, t);
        }
        // The first object of the document whose `param` holds an expression with `marker` in it.
        NodeRef readerWith(const std::string& param, const std::string& marker) {
            NodeRef found;
            const std::function<void(const NodeRef&)> visit = [&](const NodeRef& parent) {
                for (const NodeRef& item : document_.itemsOf(parent)) {
                    const jitnodes::Node& n = document_.node(item);
                    if (!found.valid() && n.hasFloat(param) && n.expression(param).find(marker) != std::string::npos) {
                        found = item;
                    }
                    if (curvy::objecttree::asContainer(n) != nullptr && !n.hasTag(curvy::shapeTag)) {
                        visit(item);
                    }
                }
            };
            visit(curvy::kNoNode);
            return found;
        }
        std::array<double, 4> box(const NodeRef& item) {
            std::array<double, 4> b{};
            EXPECT_TRUE(curvy::SketchDocument::copiedItemsBounds(document_.copyItems({item}), b[0], b[1], b[2], b[3]));
            return b;
        }
        // b1 reads h1 three ways: a relative path, an absolute one and a page position.
        void readH1() {
            const std::string relative = "../../A/G/H/" + name(h1_);
            ASSERT_EQ(document_.setGraphExpression(b1_, "tx", "ch(\"" + relative + "/tx\") + ch(\"" + absolute(h1_) + "/ty\")"), "");
            ASSERT_EQ(document_.setGraphExpression(b1_, "ty", "worldy(\"" + absolute(h1_) + "\")"), "");
        }
        std::array<float, 2> sample(const NodeRef& reader) { return {value(reader, "tx"), value(reader, "ty")}; }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, a1_, groupG_, groupH_, h1_, layerB_, b1_;
        std::vector<std::string> rewrites_;
    };

}

TEST_F(PathReferencesTest, anAbsolutePathReadsAcrossLayersAndGroupsAndFollowsARename) {
    const std::string expression = "ch(\"" + absolute(h1_) + "/tx\") + 1";
    EXPECT_EQ(absolute(h1_), "/A/G/H/" + name(h1_));
    ASSERT_EQ(document_.setGraphExpression(b1_, "tx", expression), "");
    EXPECT_FLOAT_EQ(value(b1_, "tx"), 4.0f);
    const auto before = box(b1_);
    document_.setObjectTransform(h1_, {{"tx", 13.0f}});
    EXPECT_FLOAT_EQ(value(b1_, "tx"), 14.0f);
    EXPECT_NEAR(box(b1_)[0] - before[0], 10.0, 0.02) << "the reader recooks";

    document_.renameObject(groupG_, "Gee");
    EXPECT_EQ(document_.node(b1_).expression("tx"), "ch(\"/A/Gee/H/" + name(h1_) + "/tx\") + 1");
    EXPECT_FLOAT_EQ(value(b1_, "tx"), 14.0f);
    document_.undoStack().undo();
    EXPECT_EQ(document_.node(b1_).expression("tx"), expression);

    document_.setGraphExpression(h1_, "tx", "ch(\"" + absolute(b1_) + "/tx\")");
    EXPECT_THROW(value(b1_, "tx"), std::runtime_error) << "a cycle across layers is reported";
}

TEST_F(PathReferencesTest, pythonReachesAbsolutePathsAndWorldFunctionsThroughExpressions) {
    const std::string code = "b = [l for l in doc.layers if l.name == 'B'][0].items[0]\n"
                             "doc.set_expression(b, 'tx', 'worldx(\"" + absolute(h1_) + "\")')\n"
                             "doc.set_expression(b, 'ty', 'ch(\"" + absolute(h1_) + "/ty\") * 2')\n";
    const curvy::ScriptResult result = curvytest::sharedConsole().run(code, &document_);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_NEAR(value(b1_, "tx"), document_.contentToDocument(h1_).e, 1e-3);
    EXPECT_FLOAT_EQ(value(b1_, "ty"), 8.0f);
}

TEST_F(PathReferencesTest, worldFunctionsGiveWhereAShapeIsOnThePageThroughNestedGroups) {
    const std::string path = absolute(h1_);
    ASSERT_EQ(document_.setGraphExpression(b1_, "tx", "worldx(\"" + path + "\")"), "");
    ASSERT_EQ(document_.setGraphExpression(b1_, "ty", "worldy(\"" + path + "\")"), "");
    ASSERT_EQ(document_.setGraphExpression(b1_, "rot", "worldrot(\"" + path + "\")"), "");
    ASSERT_EQ(document_.setGraphExpression(b1_, "sx", "worldscale(\"" + path + "\")"), "");
    // A shape's position is its object's origin after its own transform and those of the groups and layer around it.
    const auto expect = [this](double t) {
        document_.setTime(t);
        const jitnodes::Matrix2D page = document_.contentToDocument(h1_);
        EXPECT_NEAR(value(b1_, "tx", t), page.e, 1e-3) << "at " << t;
        EXPECT_NEAR(value(b1_, "ty", t), page.f, 1e-3) << "at " << t;
        EXPECT_NEAR(value(b1_, "sx", t), std::sqrt(std::fabs(page.a * page.d - page.b * page.c)), 1e-4) << "at " << t;
    };
    expect(0.0);
    EXPECT_NEAR(value(b1_, "rot"), 30.0f, 1e-4);
    EXPECT_NEAR(value(b1_, "sx"), 2.0f, 1e-4);

    // A change to a parent's transform recooks the reader.
    const auto before = box(b1_);
    document_.setObjectTransform(groupG_, {{"tx", 30.0f}});
    EXPECT_NEAR(box(b1_)[0] - before[0], 10.0, 0.02);
    expect(0.0);

    // An animated parent, and an animation layer on it.
    jitnodes::Keyframe first;
    first.time = 0.0;
    first.value = 30.0f;
    jitnodes::Keyframe last = first;
    last.time = 1.0;
    last.value = 90.0f;
    document_.node(groupG_).setKeyframes("rot", {first, last});
    expect(0.5);
    expect(1.0);
    EXPECT_NEAR(value(b1_, "rot", 1.0), 90.0f, 1e-4);
    const std::uint32_t up = document_.addAnimLayer("Up");
    first.value = 0.0f;
    last.value = 40.0f;
    document_.node(groupG_).setLayerKeyframes("ty", up, {first, last});
    expect(1.0);
    document_.node(groupG_).setLayerKeyframes("ty", up, {});
    const float without = value(b1_, "ty", 1.0);
    document_.node(groupG_).setLayerKeyframes("ty", up, {first, last});
    EXPECT_NEAR(value(b1_, "ty", 1.0) - without, 40.0f, 1e-3) << "the layer's move reaches the page position";
    document_.setTime(0.0);
}

TEST_F(PathReferencesTest, movingTheTargetIntoAnotherLayerRewritesThePaths) {
    readH1();
    const auto before = sample(b1_);
    const std::vector<NodeRef> moved = document_.moveItemsInto({h1_}, layerB_);
    ASSERT_EQ(moved.size(), 1u);
    const std::string target = name(moved[0]);
    EXPECT_EQ(document_.node(b1_).expression("tx"), "ch(\"../" + target + "/tx\") + ch(\"/B/" + target + "/ty\")");
    EXPECT_EQ(document_.node(b1_).expression("ty"), "worldy(\"/B/" + target + "\")");
    EXPECT_NEAR(sample(b1_)[0], before[0], 1e-4);
    EXPECT_NEAR(sample(b1_)[1], before[1], 1e-3) << "the move keeps the shape's place, so its page position too";
    ASSERT_EQ(rewrites_.size(), 1u);
    EXPECT_NE(rewrites_.back().find("Rewrote 3 parameter paths"), std::string::npos) << rewrites_.back();
    document_.undoStack().undo();
    EXPECT_EQ(document_.node(b1_).expression("ty"), "worldy(\"" + absolute(h1_) + "\")");
}

TEST_F(PathReferencesTest, groupingTheReaderRewritesItsRelativePaths) {
    readH1();
    const auto before = sample(b1_);
    const std::string reader = name(b1_);
    const NodeRef group = document_.groupItems({b1_});
    const NodeRef moved = readerWith("tx", "ch(");
    ASSERT_TRUE(moved.valid());
    EXPECT_EQ(document_.node(moved).expression("tx"), "ch(\"../../../A/G/H/" + name(h1_) + "/tx\") + ch(\"" + absolute(h1_) + "/ty\")")
        << "the relative path climbs one more level, the absolute one stays";
    EXPECT_EQ(document_.parentOfScope(moved.scope), group);
    EXPECT_NEAR(sample(moved)[0], before[0], 1e-4);
    EXPECT_NEAR(sample(moved)[1], before[1], 1e-3);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Group");
}

TEST_F(PathReferencesTest, ungroupingAroundTheTargetRewritesThePathsAndRefusesOnlyWhenTheTargetGoes) {
    readH1();
    const auto before = sample(b1_);
    const std::vector<NodeRef> released = document_.ungroup(groupH_);
    ASSERT_EQ(released.size(), 1u);
    const std::string target = name(released[0]);
    EXPECT_EQ(document_.node(b1_).expression("tx"), "ch(\"../../A/G/" + target + "/tx\") + ch(\"/A/G/" + target + "/ty\")");
    EXPECT_NEAR(sample(b1_)[0], before[0], 1e-4);
    EXPECT_NEAR(sample(b1_)[1], before[1], 1e-3);
    document_.undoStack().undo();

    // A path to the group itself cannot outlive it.
    ASSERT_EQ(document_.setGraphExpression(b1_, "sx", "worldscale(\"/A/G/H\")"), "");
    const std::size_t steps = document_.undoStack().depth();
    try {
        document_.ungroup(groupH_);
        FAIL() << "b1 reads H, which an ungroup takes away";
    } catch (const std::runtime_error& refused) {
        EXPECT_NE(std::string(refused.what()).find("/A/G/H"), std::string::npos) << refused.what();
    }
    EXPECT_EQ(document_.undoStack().depth(), steps);
    EXPECT_TRUE(document_.hasNode(groupH_));
}

TEST_F(PathReferencesTest, pastingAReaderWithoutItsTargetKeepsReadingTheOriginal) {
    readH1();
    const auto before = sample(b1_);
    const std::vector<NodeRef> pasted = document_.pasteItems(document_.copyItems({b1_}), groupG_, 0.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_EQ(document_.node(pasted[0]).expression("tx"), "ch(\"../H/" + name(h1_) + "/tx\") + ch(\"" + absolute(h1_) + "/ty\")");
    EXPECT_NEAR(value(pasted[0], "tx"), before[0], 1e-4);
    EXPECT_NEAR(value(pasted[0], "ty"), before[1], 1e-3);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Paste");

    // Copied and pasted together, both kinds of path read the copy.
    const std::vector<NodeRef> both = document_.pasteItems(document_.copyItems({b1_, h1_}), layerB_, 0.0f, 0.0f);
    ASSERT_EQ(both.size(), 2u);
    NodeRef readerCopy;
    NodeRef targetCopy;
    for (const NodeRef& item : both) {
        (document_.node(item).expression("tx").empty() ? targetCopy : readerCopy) = item;
    }
    ASSERT_TRUE(readerCopy.valid() && targetCopy.valid());
    EXPECT_EQ(document_.node(readerCopy).expression("tx"), "ch(\"../" + name(targetCopy) + "/tx\") + ch(\"/B/" + name(targetCopy) + "/ty\")");
    document_.setObjectTransform(targetCopy, {{"tx", 50.0f}});
    EXPECT_NEAR(value(readerCopy, "tx"), 50.0f + value(targetCopy, "ty"), 1e-4);
    EXPECT_NEAR(value(b1_, "tx"), before[0], 1e-4) << "the original still reads the original";

    // Duplicated in place, a reader keeps reading what it read.
    const std::vector<NodeRef> duplicated = document_.duplicateItems({b1_}, 0.0f, 0.0f).copies;
    ASSERT_EQ(duplicated.size(), 1u);
    EXPECT_EQ(document_.node(document_.itemOf(duplicated[0])).expression("tx"), document_.node(b1_).expression("tx"));
}
