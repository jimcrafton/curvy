#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/swatchpalettes.h"
#include "testowner.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <array>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using Box = std::array<double, 4>;

    // ED-03: SketchDocument::copyItems / pasteItems. Layer A holds, bottom first, circle a1 (box 0..20 x 40..60), group G (circles g1, g2),
    // circle a2; layer B one circle.
    class ClipboardItemsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Clipboard", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            a1_ = circle(document_, layerA_, 10.0f);
            group_ = document_.addGroup(layerA_, "G");
            g1_ = circle(document_, group_, 100.0f);
            g2_ = circle(document_, group_, 140.0f);
            a2_ = circle(document_, layerA_, 60.0f);
            layerB_ = document_.addLayer("B");
            b1_ = circle(document_, layerB_, 160.0f);
        }

        static NodeRef circle(curvy::SketchDocument& document, const NodeRef& parent, float x) {
            return document.addCircle(parent, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        NodeRef generator(const NodeRef& node) { return curvy::shapeOf(document_, node); }
        std::string name(const NodeRef& node) { return document_.node(node).name(); }
        std::string graphText() { return jitnodes::saveNetwork(document_.network()); }
        std::string lastStep() { return document_.undoStack().undoDescription(); }
        NodeRef itemOfPaste(const NodeRef& pasted) { return document_.itemOf(pasted); }
        NodeRef item(const NodeRef& node) { return document_.itemOf(node); }
        // The box copyItems writes for these nodes.
        Box boxOf(const std::vector<NodeRef>& nodes) {
            Box box{};
            EXPECT_TRUE(curvy::SketchDocument::copiedItemsBounds(document_.copyItems(nodes), box[0], box[1], box[2], box[3]));
            return box;
        }
        static void expectBox(const Box& actual, const Box& expected, const char* what) {
            for (std::size_t i = 0; i < 4; ++i) {
                EXPECT_NEAR(actual[i], expected[i], 0.01) << what << ", coordinate " << i;
            }
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, a1_, group_, g1_, g2_, a2_, layerB_, b1_;
    };

}

TEST_F(ClipboardItemsTest, theTextStartsWithTheMarkerAndCarriesTheBoxAndChangesNothing) {
    const std::string graph = graphText();
    const std::size_t depth = document_.undoStack().depth();
    const std::string text = document_.copyItems({a1_});
    EXPECT_EQ(text.rfind("curvy-items 1\n", 0), 0u);
    EXPECT_TRUE(curvy::SketchDocument::isCopiedItems(text));
    EXPECT_FALSE(curvy::SketchDocument::isCopiedItems("{ version: 1, nodes: [] }"));
    expectBox(boxOf({a1_}), {0.0, 40.0, 20.0, 60.0}, "a circle of radius 10 at 10, 50");
    EXPECT_EQ(graphText(), graph);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    EXPECT_TRUE(document_.copyItems({}).empty());
}

TEST_F(ClipboardItemsTest, pasteInPlaceGoesOnTopOfTheLayerWhereTheOriginalIsAsOneStep) {
    const std::vector<NodeRef> pasted = document_.pasteItems(document_.copyItems({a1_}), layerA_, 0.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_EQ(lastStep(), "Paste");
    EXPECT_EQ(document_.itemsOf(layerA_), (std::vector<NodeRef>{item(a1_), group_, item(a2_), itemOfPaste(pasted[0])}));
    EXPECT_EQ(curvy::shapeChainOf(document_, pasted[0]).size(), curvy::shapeChainOf(document_, a1_).size()) << "no local transform was needed";
    expectBox(boxOf({pasted[0]}), boxOf({a1_}), "in place");
    EXPECT_NE(name(pasted[0]), name(generator(a1_))) << "a name of its own";
}

TEST_F(ClipboardItemsTest, anOffsetMovesTheBoxAndAnotherLayerTakesItInPlace) {
    const std::string text = document_.copyItems({a1_});
    const NodeRef moved = document_.pasteItems(text, layerA_, 30.0f, -5.0f).front();
    expectBox(boxOf({moved}), {30.0, 35.0, 50.0, 55.0}, "moved by 30, -5");
    const NodeRef other = document_.pasteItems(text, layerB_, 0.0f, 0.0f).front();
    EXPECT_EQ(document_.itemsOf(layerB_).back(), itemOfPaste(other));
    expectBox(boxOf({other}), {0.0, 40.0, 20.0, 60.0}, "in place in layer B");
}

TEST_F(ClipboardItemsTest, aMovedGroupIsPastedInPlaceIntoALayerThatDoesNotMoveIt) {
    document_.setObjectTransform(group_, {{"tx", 25.0f}, {"ty", 10.0f}});
    const NodeRef inner = document_.pasteItems(document_.copyItems({g1_}), layerB_, 0.0f, 0.0f).front();
    expectBox(boxOf({inner}), boxOf({g1_}), "where g1 is drawn, though layer B has not the group's move");
    expectBox(boxOf({inner}), {115.0, 50.0, 135.0, 70.0}, "g1 at 100, 50 moved by 25, 10");
}

TEST_F(ClipboardItemsTest, aGroupComesWholeAndAnItemInsideItGoesWithIt) {
    const std::string text = document_.copyItems({g1_, group_});
    const std::vector<NodeRef> pasted = document_.pasteItems(text, layerB_, 0.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_TRUE(document_.node(pasted[0]).hasTag(curvy::groupTag));
    EXPECT_EQ(document_.itemsOf(pasted[0]).size(), 2u);
    EXPECT_EQ(document_.itemsOf(group_).size(), 2u) << "the original is untouched";
}

TEST_F(ClipboardItemsTest, aLayerGoesOnTopOfTheLayersWhateverTheParent) {
    const std::vector<NodeRef> pasted = document_.pasteItems(document_.copyItems({layerA_}), curvy::kNoNode, 0.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_TRUE(document_.node(pasted[0]).hasTag(curvy::layerTag));
    EXPECT_EQ(document_.itemsOf(), (std::vector<NodeRef>{layerA_, layerB_, pasted[0]}));
    EXPECT_EQ(document_.itemsOf(pasted[0]).size(), 3u);
}

TEST_F(ClipboardItemsTest, aLayerIsPastedIntoADocumentThatHasNoneAndUndoEmptiesItAgain) {
    TestOwner owner;
    curvy::SketchDocument& blank = *owner.make<curvy::SketchDocument>();
    blank.newBlank("Blank", 300.0f, 200.0f);
    const std::string before = jitnodes::saveNetwork(blank.network());
    const std::vector<NodeRef> pasted = blank.pasteItems(document_.copyItems({layerA_}), curvy::kNoNode, 0.0f, 0.0f, "Place A");
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_EQ(blank.itemsOf(curvy::kNoNode), pasted);
    ASSERT_NE(blank.artwork(), nullptr);
    EXPECT_GT(blank.artwork()->pointCount(), 0u) << "the page draws it";
    EXPECT_EQ(blank.undoStack().undoDescription(), "Place A");
    blank.undoStack().undo();
    EXPECT_EQ(jitnodes::saveNetwork(blank.network()), before);
}

TEST_F(ClipboardItemsTest, severalItemsKeepTheDocumentsOrderBottomFirst) {
    const std::vector<NodeRef> shapes = document_.pasteItems(document_.copyItems({a2_, b1_, a1_}), layerB_, 0.0f, 0.0f);
    ASSERT_EQ(shapes.size(), 3u);
    EXPECT_EQ(lastStep(), "Paste 3 shapes");
    expectBox(boxOf({shapes[0]}), boxOf({a1_}), "a1 first");
    expectBox(boxOf({shapes[1]}), boxOf({a2_}), "then a2");
    expectBox(boxOf({shapes[2]}), boxOf({b1_}), "then b1, of the layer above");
    const std::vector<NodeRef> mixed = document_.pasteItems(document_.copyItems({a1_, group_}), layerB_, 0.0f, 0.0f);
    EXPECT_EQ(mixed.size(), 2u);
    EXPECT_EQ(lastStep(), "Paste 2 items");
}

TEST_F(ClipboardItemsTest, aLockedItemIsCopiedButNothingIsPastedIntoALockedLayer) {
    document_.setObjectLocked(layerA_, true);
    const std::string text = document_.copyItems({a1_});
    EXPECT_FALSE(text.empty()) << "copying changes nothing";
    const std::string graph = graphText();
    const std::size_t depth = document_.undoStack().depth();
    EXPECT_THROW(document_.pasteItems(text, layerA_, 0.0f, 0.0f), std::runtime_error);
    EXPECT_THROW(document_.pasteItems(text, g1_, 0.0f, 0.0f), std::runtime_error) << "a shape is no layer or group";
    EXPECT_THROW(document_.pasteItems(text, curvy::kNoNode, 0.0f, 0.0f), std::runtime_error);
    EXPECT_EQ(graphText(), graph);
    EXPECT_EQ(document_.undoStack().depth(), depth);
}

TEST_F(ClipboardItemsTest, otherTextPastesNothingAndDamagedTextThrowsAndChangesNothing) {
    const std::string graph = graphText();
    EXPECT_TRUE(document_.pasteItems("some words", layerA_, 0.0f, 0.0f).empty());
    EXPECT_TRUE(document_.pasteItems(jitnodes::clipsToText({jitnodes::copyNode(document_.networkOf(a1_.scope), a1_.id)}), layerA_, 0.0f, 0.0f).empty())
        << "the graph view's node copy is not items";
    EXPECT_THROW(document_.pasteItems("curvy-items 1\n{ items: [ { kind: \"shape\", nodes: \"nonsense\" } ] }", layerA_, 0.0f, 0.0f), std::runtime_error);
    EXPECT_THROW(document_.pasteItems("curvy-items 1\n{ items: [ { kind: \"cloud\", nodes: \"x\" } ] }", layerA_, 0.0f, 0.0f), std::runtime_error);
    std::string text = document_.copyItems({a1_});
    text.replace(text.find("\"shape\""), 7, "\"group\"");
    EXPECT_THROW(document_.pasteItems(text, layerA_, 0.0f, 0.0f), std::runtime_error) << "a shape's nodes called a group";
    EXPECT_EQ(graphText(), graph);
}

TEST_F(ClipboardItemsTest, undoAndRedoAreExact) {
    const std::string before = graphText();
    document_.pasteItems(document_.copyItems({a1_, group_}), layerB_, 15.0f, 15.0f);
    const std::string after = graphText();
    document_.undoStack().undo();
    EXPECT_EQ(graphText(), before);
    document_.undoStack().redo();
    EXPECT_EQ(graphText(), after);
}

TEST_F(ClipboardItemsTest, keysAndAnExpressionInsideTheItemComeAlong) {
    document_.setTime(0.0);
    document_.setGraphKey(generator(g1_), "radius", 10.0f);
    document_.setTime(1.0);
    document_.setGraphKey(generator(g1_), "radius", 20.0f);
    const std::string first = name(generator(g1_));
    const std::string firstShape = name(item(g1_));
    ASSERT_TRUE(document_.setGraphExpression(item(g2_), "ty", firstShape + ".ty + 5").empty());
    const NodeRef copy = document_.pasteItems(document_.copyItems({group_}), layerB_, 0.0f, 0.0f).front();
    const std::uint32_t scope = document_.scopeOfSubnet(copy);
    jitnodes::Network& inner = document_.networkOf(scope);
    const jitnodes::NodeId copiedShape = inner.findNode(firstShape);
    ASSERT_NE(copiedShape, jitnodes::invalidNodeId);
    jitnodes::Network& shape = document_.networkOf(document_.scopeOfSubnet(NodeRef(scope, copiedShape)));
    const jitnodes::NodeId copiedFirst = shape.findNode(first);
    ASSERT_NE(copiedFirst, jitnodes::invalidNodeId);
    EXPECT_EQ(shape.node(copiedFirst).keyframes("radius").size(), 2u);
    inner.node(copiedShape).setFloat("ty", 300.0f);
    EXPECT_FLOAT_EQ(inner.paramValue(inner.findNode(name(item(g2_))), "ty"), 305.0f) << "it follows the pasted circle";
}

TEST_F(ClipboardItemsTest, aParameterPathBetweenShapesPastedTogetherReadsThePastedOne) {
    const NodeRef reader = generator(a1_);
    const std::string target = name(generator(a2_));
    const auto pathTo = [&](const std::string& shape) { return "ch(\"../../" + shape + "/" + target + "/radius\") * 2"; };
    ASSERT_TRUE(document_.setGraphExpression(reader, "radius", pathTo(name(item(a2_)))).empty());
    const std::string text = document_.copyItems({a1_, a2_});

    const std::vector<NodeRef> here = document_.pasteItems(text, layerA_, 0.0f, 0.0f);
    ASSERT_EQ(here.size(), 2u);
    EXPECT_NE(name(here[1]), name(item(a2_)));
    const NodeRef hereReader = generator(here[0]);
    EXPECT_EQ(document_.node(hereReader).expression("radius"), pathTo(name(here[1]))) << "renamed beside the originals, it follows";
    document_.node(generator(here[1])).setFloat("radius", 30.0f);
    EXPECT_FLOAT_EQ(document_.networkOf(hereReader.scope).paramValue(hereReader.id, "radius"), 60.0f);

    const std::vector<NodeRef> there = document_.pasteItems(text, layerB_, 0.0f, 0.0f);
    ASSERT_EQ(there.size(), 2u);
    const NodeRef thereReader = generator(there[0]);
    document_.node(generator(there[1])).setFloat("radius", 4.0f);
    EXPECT_FLOAT_EQ(document_.networkOf(thereReader.scope).paramValue(thereReader.id, "radius"), 8.0f) << "in another layer it reads its own";
    EXPECT_FLOAT_EQ(document_.networkOf(reader.scope).paramValue(reader.id, "radius"), 20.0f);
}

TEST_F(ClipboardItemsTest, aSwatchTieStaysInThisDocumentAndIsUntiedWhereTheSwatchIsAnother) {
    const std::size_t index = 5;
    curvy::Swatch red;
    red.r = 1.0f;
    document_.replaceSwatch(0, index, red);
    document_.setSwatchLinked(0, index, true);
    const std::string tag = curvy::swatchlinks::tag(document_.palettes()[0].swatches[index].link, "color");
    document_.node(a1_).addTag(tag);
    const std::string text = document_.copyItems({a1_});
    const NodeRef here = document_.pasteItems(text, layerA_, 0.0f, 0.0f).front();
    EXPECT_TRUE(document_.node(curvy::shapeChainOf(document_, here).back()).hasTag(tag));

    curvy::SketchDocument& other = *owner_.make<curvy::SketchDocument>();
    other.newBlank("Other", 400.0f, 400.0f);
    const NodeRef layer = other.addLayer("L");
    curvy::Swatch blue;
    blue.b = 1.0f;
    other.replaceSwatch(0, index, blue);
    other.setSwatchLinked(0, index, true);
    const NodeRef there = other.pasteItems(text, layer, 0.0f, 0.0f).front();
    const NodeRef thereItem = curvy::shapeChainOf(other, there).back();
    EXPECT_FALSE(other.node(thereItem).hasTag(tag)) << "that link is another colour there";
    EXPECT_FLOAT_EQ(other.node(thereItem).getFloat("r"), 1.0f) << "the colour stays";
}

TEST_F(ClipboardItemsTest, anotherDocumentTakesThePasteInPlace) {
    curvy::SketchDocument& other = *owner_.make<curvy::SketchDocument>();
    other.newBlank("Other", 400.0f, 400.0f);
    const NodeRef layer = other.addLayer("L");
    const std::vector<NodeRef> pasted = other.pasteItems(document_.copyItems({a1_, group_}), layer, 0.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 2u);
    Box box{};
    ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(other.copyItems(pasted), box[0], box[1], box[2], box[3]));
    expectBox(box, boxOf({a1_, group_}), "the same place");
}

TEST_F(ClipboardItemsTest, cutCopiesWhatItRemovesAsOneStepAndLeavesTheLocked) {
    document_.setObjectLocked(layerB_, true);
    const std::size_t depth = document_.undoStack().depth();
    const curvy::SketchDocument::CutResult cut = document_.cutItems({a1_, a2_, b1_});
    EXPECT_EQ(cut.cut, 2u);
    EXPECT_EQ(cut.skipped, 1u);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    EXPECT_EQ(lastStep(), "Cut 2 shapes");
    EXPECT_EQ(document_.itemsOf(layerA_), (std::vector<NodeRef>{group_}));
    EXPECT_EQ(document_.itemsOf(layerB_), (std::vector<NodeRef>{item(b1_)}));
    EXPECT_EQ(document_.pasteItems(cut.text, layerA_, 0.0f, 0.0f).size(), 2u) << "only what was cut was copied";
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_EQ(document_.itemsOf(layerA_), (std::vector<NodeRef>{item(a1_), group_, item(a2_)}));
    EXPECT_TRUE(document_.cutItems({b1_}).text.empty());
}

TEST_F(ClipboardItemsTest, aKeyedAndDrivenShapeCarriesItsParametersToAnotherDocument) {
    jitnodes::Node& circleNode = document_.node(generator(a1_));
    circleNode.setKeyframes("radius", {{0.0, 10.0f, jitnodes::KeyInterp::linear}, {2.0, 30.0f, jitnodes::KeyInterp::linear}});
    circleNode.setExpression("cy", "50 + time");
    const std::string text = document_.copyItems({a1_});
    const std::string nodes = text.substr(text.find("nodes"));
    for (const char* empty : {"floats: {}", "strings: {}", "inputs: []", "tags: []"}) {
        EXPECT_EQ(nodes.find(empty), std::string::npos) << empty << " is left out";
    }

    TestOwner owner;
    auto& other = *owner.make<curvy::SketchDocument>();
    other.newBlank("Other", 400.0f, 400.0f);
    const NodeRef layer = other.addLayer("L");
    const std::vector<NodeRef> pasted = other.pasteItems(text, layer, 0.0f, 0.0f);
    ASSERT_EQ(pasted.size(), 1u);
    const jitnodes::Node& copy = other.node(curvy::shapeOf(other, pasted[0]));
    EXPECT_EQ(copy.keyframes("radius").size(), 2u);
    EXPECT_EQ(copy.expression("cy"), "50 + time");
    EXPECT_EQ(copy.baseFloat("cx"), circleNode.baseFloat("cx"));
    for (double t : {0.0, 1.0, 2.0}) {
        document_.setTime(t);
        other.setTime(t);
        Box there{};
        ASSERT_TRUE(curvy::SketchDocument::copiedItemsBounds(other.copyItems({pasted[0]}), there[0], there[1], there[2], there[3]));
        expectBox(there, boxOf({a1_}), "the same shape at the same time");
    }
}
