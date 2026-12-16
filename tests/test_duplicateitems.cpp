#include "curvy/document/inputattributes.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/ui/canvas/duplicatecontroller.h"
#include "testowner.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>
#include <jitnodes/geo/geometry.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    // ED-02: SketchDocument::duplicateItems. Layer A holds, bottom first, circle a1, group G (circles g1, g2), circle a2; layer B one circle.
    class DuplicateItemsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Duplicate", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            a1_ = circle(layerA_, 10.0f);
            group_ = document_.addGroup(layerA_, "G");
            g1_ = circle(group_, 100.0f);
            g2_ = circle(group_, 140.0f);
            a2_ = circle(layerA_, 60.0f);
            layerB_ = document_.addLayer("B");
            b1_ = circle(layerB_, 160.0f);
        }

        NodeRef circle(const NodeRef& parent, float x) {
            return document_.addCircle(parent, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        NodeRef item(const NodeRef& node) { return document_.itemOf(node); }
        // The last node of a shape's chain (its fill, for these circles).
        NodeRef lastOf(const NodeRef& shape) { return curvy::shapeChainOf(document_, shape).back(); }
        NodeRef generator(const NodeRef& node) { return curvy::shapeOf(document_, node); }
        std::string name(const NodeRef& node) { return document_.node(node).name(); }
        // A shape's translation at the current time (keys and expressions evaluated).
        float tx(const NodeRef& shape) { return translation(shape, "tx"); }
        float ty(const NodeRef& shape) { return translation(shape, "ty"); }
        float translation(const NodeRef& shape, const char* name) {
            const NodeRef local = document_.localTransformOf(shape);
            return local.valid() ? document_.networkOf(local.scope).paramValue(local.id, name) : 0.0f;
        }
        std::string graphText() { return jitnodes::saveNetwork(document_.network()); }
        std::string lastStep() { return document_.undoStack().undoDescription(); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, a1_, group_, g1_, g2_, a2_, layerB_, b1_;
    };

}

TEST_F(DuplicateItemsTest, aShapeIsCopiedWholeDirectlyAboveItsOriginalAndMoved) {
    const auto result = document_.duplicateItems({a1_}, 10.0f, 20.0f);
    ASSERT_EQ(result.copies.size(), 1u);
    EXPECT_EQ(result.skipped, 0u);
    EXPECT_EQ(lastStep(), "Duplicate");
    const NodeRef copy = result.copies.front();
    EXPECT_TRUE(document_.node(copy).hasTag(curvy::shapeTag)) << "the shape object is copied whole";
    EXPECT_EQ(name(copy), name(item(a1_)) + "_copy");
    EXPECT_EQ(document_.node(generator(copy)).typeName(), "circle");
    EXPECT_EQ(curvy::shapeChainOf(document_, copy).size(), curvy::shapeChainOf(document_, a1_).size() + 1) << "the chain, and a local transform";
    EXPECT_EQ(document_.itemsOf(layerA_), (std::vector<NodeRef>{item(a1_), copy, group_, item(a2_)}));
    EXPECT_FLOAT_EQ(tx(copy), 10.0f);
    EXPECT_FLOAT_EQ(ty(copy), 20.0f);
    EXPECT_FLOAT_EQ(tx(a1_), 0.0f) << "the original stays";
}

TEST_F(DuplicateItemsTest, severalNodesOfOneShapeCountOnce) {
    const auto result = document_.duplicateItems({generator(a1_), a1_}, 10.0f, 10.0f);
    EXPECT_EQ(result.copies.size(), 1u);
    EXPECT_EQ(document_.itemsOf(layerA_).size(), 4u) << "a1, its copy, G, a2";
}

TEST_F(DuplicateItemsTest, aGroupIsCopiedWithWhatItHoldsAndAnItemInsideItGoesWithIt) {
    const auto result = document_.duplicateItems({group_, g1_}, 5.0f, 0.0f);
    ASSERT_EQ(result.copies.size(), 1u);
    const NodeRef copy = result.copies.front();
    EXPECT_EQ(name(copy), "G_copy");
    EXPECT_TRUE(document_.node(copy).hasTag(curvy::groupTag));
    EXPECT_EQ(document_.itemsOf(copy).size(), 2u);
    EXPECT_EQ(document_.itemsOf(group_).size(), 2u) << "the original keeps its shapes";
    EXPECT_FLOAT_EQ(document_.objectTransform(copy)["tx"], 5.0f);
    EXPECT_EQ(document_.itemsOf(layerA_), (std::vector<NodeRef>{item(a1_), group_, copy, item(a2_)}));
}

TEST_F(DuplicateItemsTest, aLayerIsCopiedAboveItself) {
    const auto result = document_.duplicateItems({layerA_}, 0.0f, 0.0f);
    ASSERT_EQ(result.copies.size(), 1u);
    const NodeRef copy = result.copies.front();
    EXPECT_EQ(name(copy), "A_copy");
    EXPECT_EQ(document_.childrenOf(), (std::vector<NodeRef>{layerA_, copy, layerB_}));
    EXPECT_EQ(document_.itemsOf(copy).size(), 3u);
    EXPECT_EQ(document_.childrenOf(copy).size(), 1u);
}

TEST_F(DuplicateItemsTest, lockedItemsAreSkippedAndCountedAndNothingCopiedMeansNoStep) {
    document_.setObjectLocked(layerA_, true);
    const std::size_t before = document_.undoStack().depth();
    auto result = document_.duplicateItems({a1_, group_}, 10.0f, 10.0f);
    EXPECT_TRUE(result.copies.empty());
    EXPECT_EQ(result.skipped, 2u);
    EXPECT_EQ(document_.undoStack().depth(), before);

    result = document_.duplicateItems({a1_, b1_}, 10.0f, 10.0f);
    EXPECT_EQ(result.copies.size(), 1u);
    EXPECT_EQ(result.skipped, 1u);
    EXPECT_EQ(document_.itemsOf(layerB_).size(), 2u);
}

TEST_F(DuplicateItemsTest, severalItemsKeepTheirOrderEachCopyAboveItsOriginalAsOneStep) {
    const std::size_t before = document_.undoStack().depth();
    const auto result = document_.duplicateItems({a2_, a1_}, 10.0f, 10.0f);
    ASSERT_EQ(result.copies.size(), 2u);
    EXPECT_EQ(document_.undoStack().depth(), before + 1);
    EXPECT_EQ(lastStep(), "Duplicate 2 shapes");
    EXPECT_EQ(document_.itemsOf(layerA_),
              (std::vector<NodeRef>{item(a1_), result.copies[0], group_, item(a2_), result.copies[1]}));
    EXPECT_EQ(name(result.copies[0]), name(item(a1_)) + "_copy") << "copies come bottom first";

    document_.duplicateItems({a1_, group_, b1_}, 1.0f, 1.0f);
    EXPECT_EQ(lastStep(), "Duplicate 3 items");
}

TEST_F(DuplicateItemsTest, aCopyOfACopyIsNumberedFromTheFirstName) {
    const NodeRef first = document_.duplicateItems({a1_}, 1.0f, 1.0f).copies.front();
    const NodeRef second = document_.duplicateItems({first}, 1.0f, 1.0f).copies.front();
    const NodeRef third = document_.duplicateItems({a1_}, 1.0f, 1.0f).copies.front();
    const std::string base = name(item(a1_));
    EXPECT_EQ(name(second), base + "_copy2");
    EXPECT_EQ(name(third), base + "_copy3");
}

TEST_F(DuplicateItemsTest, aNameThatIsNoIdentifierGivesAnIdentifierCopyName) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    const NodeRef path = item(document_.addPath(layerA_, {{0.0f, 0.0f, 1.0f}, {50.0f, 20.0f, 1.0f}}, false, false, look, "Freehand Path"));
    ASSERT_EQ(name(path), "Freehand Path");   // the name the Freehand tool gives
    const NodeRef copy = document_.duplicateItems({path}, 1.0f, 1.0f).copies.front();
    EXPECT_EQ(name(copy), "Freehand_Path_copy");
}

// A drawn stroke's path node holds geometry stamped with its own shape key: a copy, made by Duplicate or pasted in the graph view, carries
// the copy's key, or picking the copy on the canvas finds the original.
TEST_F(DuplicateItemsTest, aCopiedOrPastedStrokeCarriesItsOwnShapeKey) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    curvy::StrokeData stroke;
    stroke.samples.resize(10);
    for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
        stroke.samples[i].x = 10.0 * double(i);
        stroke.samples[i].time = 0.01 * double(i);
        stroke.samples[i].pressure = 0.5f;
    }
    const NodeRef drawn = generator(document_.addStroke(layerA_, curvy::InputAttributePipeline::standard().build(stroke), look));
    const auto keyOfPath = [this](const NodeRef& path) {
        const jitnodes::Node& found = document_.node(path);
        for (const std::string& name : found.geometryNames()) {
            return found.geometryParam(name)->shapeKey(0);
        }
        return std::string();
    };
    ASSERT_EQ(keyOfPath(drawn), document_.shapeKeyOf(drawn));

    const NodeRef duplicated = generator(document_.duplicateItems({drawn}, 5.0f, 5.0f).copies.front());
    EXPECT_EQ(keyOfPath(duplicated), document_.shapeKeyOf(duplicated));
    EXPECT_EQ(document_.nodeForShapeKey(keyOfPath(duplicated)), duplicated);

    const std::string text = document_.copyGraphNodes(drawn.scope, {drawn.id});
    const NodeRef pasted = document_.pasteGraphNodes(text, drawn.scope).front();
    EXPECT_EQ(keyOfPath(pasted), document_.shapeKeyOf(pasted));
    EXPECT_EQ(keyOfPath(drawn), document_.shapeKeyOf(drawn)) << "the original keeps its own";
}

TEST_F(DuplicateItemsTest, undoAndRedoAreExact) {
    const std::string before = graphText();
    document_.duplicateItems({a1_, group_, layerB_}, 10.0f, 10.0f);
    const std::string after = graphText();
    ASSERT_NE(before, after);
    document_.undoStack().undo();
    EXPECT_EQ(graphText(), before);
    document_.undoStack().redo();
    EXPECT_EQ(graphText(), after);
}

TEST_F(DuplicateItemsTest, keysComeAlongAndAKeyedMoveIsKeyed) {
    document_.setTime(0.0);
    document_.setGraphKey(generator(a1_), "radius", 10.0f);
    document_.setTime(1.0);
    document_.setGraphKey(generator(a1_), "radius", 40.0f);
    document_.setShapeTransform(a1_, {{"tx", 0.0f}});
    document_.setGraphKey(document_.localTransformOf(a1_), "tx", 0.0f);

    const NodeRef copy = document_.duplicateItems({a1_}, 10.0f, 0.0f).copies.front();
    EXPECT_EQ(document_.node(generator(copy)).keyframes("radius").size(), 2u);
    const NodeRef local = document_.localTransformOf(copy);
    ASSERT_TRUE(local.valid());
    EXPECT_EQ(document_.node(local).keyframes("tx").size(), 1u) << "the keyed tx took the move as a key at the current time";
    EXPECT_FLOAT_EQ(tx(copy), 10.0f);
}

TEST_F(DuplicateItemsTest, autoKeyKeysTheMove) {
    document_.setAutoKey(true);
    const NodeRef copy = document_.duplicateItems({a1_}, 10.0f, 0.0f).copies.front();
    document_.setAutoKey(false);
    EXPECT_FALSE(document_.node(document_.localTransformOf(copy)).keyframes("tx").empty());
}

TEST_F(DuplicateItemsTest, anExpressionPointsAtTheCopysOwnNodesAndOneOutsideStays) {
    // Inside a shape object the fill reads its own circle; the shape object itself reads a2's, beside it in the layer.
    const NodeRef fill = a1_;
    const std::string own = name(generator(a1_));
    const std::string outside = name(item(a2_));
    ASSERT_TRUE(document_.setGraphExpression(fill, "alpha", own + ".radius / 100").empty());
    ASSERT_TRUE(document_.setGraphExpression(item(a1_), "ty", outside + ".ty").empty());
    const NodeRef copy = document_.duplicateItems({a1_}, 1.0f, 1.0f).copies.front();
    const NodeRef copiedFill = lastOf(copy);
    EXPECT_NE(copiedFill.scope, fill.scope);
    EXPECT_EQ(document_.node(copiedFill).expression("alpha"), name(generator(copy)) + ".radius / 100") << "the copy's own circle";
    EXPECT_EQ(document_.node(copy).expression("ty"), outside + ".ty") << "one outside stays";
    EXPECT_EQ(document_.node(fill).expression("alpha"), own + ".radius / 100") << "the original's stays";
}

TEST_F(DuplicateItemsTest, anExpressionInsideACopiedGroupPointsAtTheCopy) {
    // The group's shape objects sit side by side in its network: the second reads the first.
    const std::string first = name(item(g1_));
    ASSERT_TRUE(document_.setGraphExpression(item(g2_), "ty", first + ".ty + 5").empty());
    const NodeRef copy = document_.duplicateItems({group_}, 1.0f, 1.0f).copies.front();
    jitnodes::Network* inner = &document_.networkOf(document_.scopeOfSubnet(copy));
    const jitnodes::NodeId copiedFirst = inner->findNode(first);
    ASSERT_NE(copiedFirst, jitnodes::invalidNodeId) << "the copy's own first circle, by the same name in its own network";
    inner->node(copiedFirst).setFloat("ty", 300.0f);
    const jitnodes::NodeId copiedSecond = inner->findNode(name(item(g2_)));
    EXPECT_EQ(inner->node(copiedSecond).expression("ty"), first + ".ty + 5");
    EXPECT_FLOAT_EQ(inner->paramValue(copiedSecond, "ty"), 305.0f) << "it follows the copy, not the original";
    const NodeRef original = item(g2_);
    EXPECT_FLOAT_EQ(document_.networkOf(original.scope).paramValue(original.id, "ty"), 5.0f);
}

TEST_F(DuplicateItemsTest, aSwatchTieStaysWithTheCopy) {
    const std::size_t index = 5;
    document_.setSwatchLinked(0, index, true);
    const std::string tag = curvy::swatchlinks::tag(document_.palettes()[0].swatches[index].link, "color");
    document_.node(a1_).addTag(tag);
    const NodeRef copy = document_.duplicateItems({a1_}, 1.0f, 1.0f).copies.front();
    EXPECT_TRUE(document_.node(lastOf(copy)).hasTag(tag));

    curvy::Swatch green;
    green.g = 1.0f;
    document_.replaceSwatch(0, index, green);
    EXPECT_FLOAT_EQ(document_.node(lastOf(copy)).getFloat("g"), 1.0f) << "the copy follows the swatch";
    EXPECT_FLOAT_EQ(document_.node(lastOf(copy)).getFloat("r"), 0.0f);
}

// ---- The repeat of the last move (DuplicateController) ----

namespace {

    class DuplicateRepeatTest : public DuplicateItemsTest {
    protected:
        void SetUp() override {
            DuplicateItemsTest::SetUp();
            selection_ = owner_.make<curvy::SelectionModel>(&document_);
            duplicates_ = owner_.make<curvy::DuplicateController>(document_, *selection_);
        }
        NodeRef duplicate() {
            const auto result = duplicates_->duplicateSelection(10.0f, 10.0f);
            return result.copies.empty() ? NodeRef() : result.copies.front();
        }
        void moveBy(const NodeRef& shape, float dx, float dy) { document_.setShapeTransform(shape, {{"tx", tx(shape) + dx}, {"ty", ty(shape) + dy}}); }

        curvy::SelectionModel* selection_ = nullptr;
        curvy::DuplicateController* duplicates_ = nullptr;
    };

}

TEST_F(DuplicateRepeatTest, theCopyIsSelectedAndByDefaultMovedByTheOffset) {
    selection_->set(generator(a1_));
    const NodeRef copy = duplicate();
    ASSERT_TRUE(copy.valid());
    EXPECT_EQ(selection_->primary(), copy);
    EXPECT_FLOAT_EQ(tx(copy), 10.0f);
    const NodeRef next = duplicate();
    EXPECT_FLOAT_EQ(tx(next), 20.0f) << "without a move the offset stays";
}

TEST_F(DuplicateRepeatTest, aMovedCopyThenTwoDuplicatesAreEvenlySpaced) {
    selection_->set(generator(a1_));
    const NodeRef first = duplicate();
    moveBy(first, 30.0f, -5.0f);   // the copy now sits 40, 5 from the original
    ASSERT_TRUE(duplicates_->repeatOffset().has_value());
    EXPECT_FLOAT_EQ(duplicates_->repeatOffset()->first, 40.0f);
    EXPECT_FLOAT_EQ(duplicates_->repeatOffset()->second, 5.0f);
    const NodeRef second = duplicate();
    const NodeRef third = duplicate();
    EXPECT_FLOAT_EQ(tx(first), 40.0f);
    EXPECT_FLOAT_EQ(tx(second), 80.0f);
    EXPECT_FLOAT_EQ(tx(third), 120.0f);
    EXPECT_FLOAT_EQ(ty(third), 15.0f);
}

TEST_F(DuplicateRepeatTest, anotherEditInBetweenGoesBackToTheOffset) {
    selection_->set(generator(a1_));
    const NodeRef first = duplicate();
    moveBy(first, 30.0f, 0.0f);
    document_.setGraphParam(generator(b1_), "radius", 20.0f);   // another edit
    EXPECT_FALSE(duplicates_->repeatOffset().has_value());
    const NodeRef second = duplicate();
    EXPECT_FLOAT_EQ(tx(second), 50.0f) << "40 + the plain offset";
}

TEST_F(DuplicateRepeatTest, aChangeOfTheCopyThatIsNotAMoveForgetsIt) {
    selection_->set(generator(a1_));
    const NodeRef first = duplicate();
    document_.setShapeTransform(first, {{"tx", tx(first) + 30.0f}, {"rot", 15.0f}});
    EXPECT_FALSE(duplicates_->repeatOffset().has_value());
}

TEST_F(DuplicateRepeatTest, aSelectionChangeOrAnUndoForgetsIt) {
    selection_->set(generator(a1_));
    NodeRef first = duplicate();
    moveBy(first, 30.0f, 0.0f);
    selection_->set(generator(a2_));
    selection_->set(first);
    EXPECT_FALSE(duplicates_->repeatOffset().has_value()) << "a selection change";

    first = duplicate();
    moveBy(first, 30.0f, 0.0f);
    ASSERT_TRUE(duplicates_->repeatOffset().has_value());
    document_.undoStack().undo();
    EXPECT_FALSE(duplicates_->repeatOffset().has_value()) << "an undo";
}

TEST_F(DuplicateRepeatTest, severalCopiesMovedTogetherRepeatTheirMove) {
    selection_->selectNodes({generator(a1_), generator(a2_)}, curvy::SelectionModel::Combine::Replace);
    const auto result = duplicates_->duplicateSelection(10.0f, 10.0f);
    ASSERT_EQ(result.copies.size(), 2u);
    const jitnodes::GraphSnapshot start = document_.snapshotGraph();
    for (const NodeRef& copy : result.copies) {
        const NodeRef local = document_.localTransformOf(copy);
        document_.writeGraphFloat(local, "tx", tx(copy) + 5.0f);
    }
    document_.commitGraphEdit(start, "Move");
    ASSERT_TRUE(duplicates_->repeatOffset().has_value());
    EXPECT_FLOAT_EQ(duplicates_->repeatOffset()->first, 15.0f);

    // copies moved by different amounts are not a repeatable move
    const jitnodes::GraphSnapshot again = document_.snapshotGraph();
    document_.writeGraphFloat(document_.localTransformOf(result.copies[0]), "tx", 100.0f);
    document_.commitGraphEdit(again, "Move");
    EXPECT_FALSE(duplicates_->repeatOffset().has_value());
}

TEST_F(DuplicateItemsTest, aParameterPathBetweenShapesDuplicatedTogetherReadsTheCopy) {
    // a1's circle reads a2's radius through a path: up out of its shape object, across the layer, down into a2's.
    const NodeRef reader = generator(a1_);
    const std::string target = name(generator(a2_));
    const auto pathTo = [&](const std::string& shape) { return "ch(\"../../" + shape + "/" + target + "/radius\") * 2"; };
    ASSERT_TRUE(document_.setGraphExpression(reader, "radius", pathTo(name(item(a2_)))).empty());
    EXPECT_FLOAT_EQ(document_.networkOf(reader.scope).paramValue(reader.id, "radius"), 20.0f);

    const std::vector<NodeRef> both = document_.duplicateItems({a1_, a2_}, 1.0f, 1.0f).copies;
    ASSERT_EQ(both.size(), 2u);
    const NodeRef copyReader = generator(both[0]);
    EXPECT_EQ(document_.node(copyReader).expression("radius"), pathTo(name(both[1]))) << "the copy reads the other copy";
    document_.node(generator(both[1])).setFloat("radius", 30.0f);
    EXPECT_FLOAT_EQ(document_.networkOf(copyReader.scope).paramValue(copyReader.id, "radius"), 60.0f);
    EXPECT_EQ(document_.node(reader).expression("radius"), pathTo(name(item(a2_)))) << "the original's stays";

    const NodeRef alone = document_.duplicateItems({a1_}, 1.0f, 1.0f).copies.front();
    EXPECT_EQ(document_.node(generator(alone)).expression("radius"), pathTo(name(item(a2_)))) << "copied alone it reads the original";

    document_.renameGraphNode(item(a2_), "Target");
    EXPECT_EQ(document_.node(reader).expression("radius"), pathTo("Target")) << "a rename is followed";
    EXPECT_EQ(document_.node(generator(alone)).expression("radius"), pathTo("Target"));
    EXPECT_FLOAT_EQ(document_.networkOf(reader.scope).paramValue(reader.id, "radius"), 20.0f);
}
