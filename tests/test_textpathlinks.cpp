#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/document/textpath.h"

#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>
#include <newui/undostack.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;
    using curvy::SketchDocument;
    using jitnodes::Matrix2D;

    // A text on a wave; both in the layer "Work", with the empty layer "Other" above it.
    class TextPathLinksTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Links", 1000.0f, 1000.0f);
            work_ = document_.addLayer("Work");
            other_ = document_.addLayer("Other");
            SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            curve_ = document_.itemOf(document_.addPath(work_, {{100.0f, 300.0f}, {250.0f, 150.0f}, {400.0f, 450.0f}, {600.0f, 300.0f}}, false, true, look, "wave"));
            SketchDocument::PathLook fill;
            fill.hasFill = true;
            text_ = document_.addText(work_, "Along", 0.0f, 0.0f, "", 30.0f, fill, "", std::nullopt, SketchDocument::TextOnPath{curve_, 20.0f, false, false});
            place_ = *document_.pathTextStart(text_);
        }
        void TearDown() override {
            std::error_code ignored;
            std::filesystem::remove(file_, ignored);
        }

        static std::vector<NodeRef> pathTexts(SketchDocument& document) {
            std::vector<NodeRef> found = document.texts();
            found.erase(std::remove_if(found.begin(), found.end(), [&](const NodeRef& text) { return !document.isPathText(text); }), found.end());
            return found;
        }
        // Every path text is on a curve and starts there; `moved` as well: it follows the curve when that moves (which clears the redo steps).
        static void follows(SketchDocument& document, const std::string& where, bool moved = true) {
            for (const NodeRef& text : pathTexts(document)) {
                const NodeRef curve = document.textCurveOf(text);
                ASSERT_TRUE(curve.valid()) << where;
                const std::optional<curvy::MeasuredCurve> line = document.curveOf(curve);
                ASSERT_TRUE(line.has_value()) << where;
                const std::optional<BLPoint> start = document.pathTextStart(text);
                ASSERT_TRUE(start.has_value()) << where;
                const BLPoint on = line->at(line->length() * document.node(document.textNodeOf(text)).getFloat("pathOffset") / 100.0).at;
                EXPECT_NEAR(start->x, on.x, 0.05) << where;
                EXPECT_NEAR(start->y, on.y, 0.05) << where;
                if (!moved) {
                    continue;
                }
                const float ty = document.node(curve).getFloat("ty");
                document.setObjectTransform(curve, {{"ty", ty + 40.0f}});
                const std::optional<BLPoint> after = document.pathTextStart(text);
                ASSERT_TRUE(after.has_value()) << where;
                EXPECT_GT(std::hypot(after->x - start->x, after->y - start->y), 5.0) << where << ": it follows the curve";
                document.undoStack().undo();
            }
        }
        // As it is now, after an undo and a redo of the last step, and saved and loaded.
        void check(const std::string& where, std::size_t texts = 1) {
            EXPECT_EQ(pathTexts(document_).size(), texts) << where;
            follows(document_, where);
            document_.undoStack().undo();
            EXPECT_FALSE(pathTexts(document_).empty()) << where << ", undone";
            follows(document_, where + ", undone", false);
            document_.undoStack().redo();
            EXPECT_EQ(pathTexts(document_).size(), texts) << where << ", redone";
            follows(document_, where + ", redone");
            ASSERT_TRUE(document_.save(file_.u8string())) << where;
            auto& loaded = *owner_.make<SketchDocument>();
            ASSERT_TRUE(loaded.load(file_.u8string())) << where << ": " << loaded.lastError();
            const std::vector<NodeRef> here = pathTexts(document_), there = pathTexts(loaded);
            ASSERT_EQ(there.size(), texts) << where << ", loaded";
            follows(loaded, where + ", loaded");
            for (std::size_t i = 0; i < here.size(); ++i) {
                EXPECT_EQ(loaded.itemLabel(loaded.textCurveOf(there[i])), document_.itemLabel(document_.textCurveOf(here[i]))) << where << ", loaded";
                EXPECT_NEAR(loaded.pathTextStart(there[i])->x, document_.pathTextStart(here[i])->x, 0.01) << where << ", loaded";
            }
        }
        // The one path text, still where it was.
        void stays(const std::string& where) {
            ASSERT_EQ(pathTexts(document_).size(), 1u) << where;
            const std::optional<BLPoint> now = document_.pathTextStart(pathTexts(document_)[0]);
            ASSERT_TRUE(now.has_value()) << where;
            EXPECT_NEAR(now->x, place_.x, 0.05) << where;
            EXPECT_NEAR(now->y, place_.y, 0.05) << where;
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        std::filesystem::path file_ = curvytest::tempFile("curvy_test_textpathlinks.curvy");
        NodeRef work_, other_, curve_, text_;
        BLPoint place_;
    };

    TEST_F(TextPathLinksTest, groupingAndUngroupingEitherOrBoth) {
        const std::vector<std::pair<std::string, std::vector<NodeRef>>> cases = {{"the text", {text_}}, {"the curve", {curve_}}, {"both", {curve_, text_}}};
        for (const auto& [what, items] : cases) {
            const std::size_t steps = document_.undoStack().depth();
            document_.groupItems(items);
            stays("group " + what);
            check("group " + what);
            const std::vector<NodeRef> children = document_.childrenOf(work_);
            ASSERT_EQ(children.size(), 1u) << what;
            const NodeRef inner = document_.groupItems(document_.itemsOf(children.front()));
            stays("group " + what + " twice");
            ASSERT_NO_THROW(document_.ungroup(inner)) << what;
            ASSERT_NO_THROW(document_.ungroup(document_.childrenOf(work_).front())) << what;
            stays("ungroup " + what);
            follows(document_, "ungroup " + what);
            document_.undoStack().rollbackTo(steps);
            ASSERT_EQ(document_.textCurveOf(text_), curve_) << what;
        }
    }

    TEST_F(TextPathLinksTest, ungroupingATurnedGroupKeepsBothInPlace) {
        for (const std::vector<NodeRef>& items : {std::vector<NodeRef>{text_}, std::vector<NodeRef>{curve_}, std::vector<NodeRef>{curve_, text_}}) {
            const std::size_t steps = document_.undoStack().depth();
            const NodeRef group = document_.groupItems(items);
            document_.setObjectTransform(group, {{"rot", 30.0f}, {"tx", 40.0f}, {"sx", 1.5f}, {"sy", 1.5f}});
            const BLPoint before = *document_.pathTextStart(pathTexts(document_)[0]);
            document_.ungroup(group);
            const BLPoint after = *document_.pathTextStart(pathTexts(document_)[0]);
            EXPECT_NEAR(after.x, before.x, 0.05);
            EXPECT_NEAR(after.y, before.y, 0.05);
            follows(document_, "ungrouped");
            document_.undoStack().rollbackTo(steps);
        }
    }

    TEST_F(TextPathLinksTest, movingEitherIntoAnotherLayerAndRenamingWhatIsAround) {
        for (const std::vector<NodeRef>& items : {std::vector<NodeRef>{text_}, std::vector<NodeRef>{curve_}, std::vector<NodeRef>{curve_, text_}}) {
            const std::size_t steps = document_.undoStack().depth();
            const std::string what = items.size() == 2 ? "both" : items.front() == text_ ? "the text" : "the curve";
            document_.setObjectTransform(other_, {{"tx", 25.0f}, {"rot", 15.0f}});
            document_.moveItemsInto(items, other_);
            stays("move " + what);
            check("move " + what);
            document_.renameObject(other_, "Renamed");
            follows(document_, "rename the layer of " + what);
            check("rename the layer of " + what);
            document_.renameObject(work_, "Second name");
            check("rename the other layer of " + what);
            stays("renamed around " + what);
            document_.undoStack().rollbackTo(steps);
        }
    }

    TEST_F(TextPathLinksTest, renamingAGroupOrTheCurveItself) {
        document_.groupItems({curve_});
        NodeRef group = document_.childrenOf(work_).front();
        document_.renameObject(group, "Shapes");
        stays("rename the group");
        follows(document_, "rename the group");
        document_.renameObject(document_.textCurveOf(pathTexts(document_)[0]), "Ripple");
        stays("rename the curve");
        follows(document_, "rename the curve");
        document_.moveGroup(document_.childrenOf(work_).front(), other_, 0);
        stays("move the group");
        follows(document_, "move the group");
        document_.reorderChildren(curvy::kNoNode, {other_, work_});
        stays("reorder the layers");
        follows(document_, "reorder the layers");
    }

    TEST_F(TextPathLinksTest, aCopyOfTheTextFollowsTheSameCurve) {
        document_.duplicateItems({text_}, 0.0f, 0.0f);
        EXPECT_EQ(document_.textsOn(curve_).size(), 2u);
        check("duplicate the text", 2);
        document_.undoStack().undo();
        const std::string copied = document_.copyItems({text_});
        document_.pasteItems(copied, work_, 0.0f, 0.0f);
        EXPECT_EQ(document_.textsOn(curve_).size(), 2u);
        check("paste the text", 2);
        document_.undoStack().undo();
        document_.pasteItems(copied, other_, 0.0f, 0.0f);
        EXPECT_EQ(document_.textsOn(curve_).size(), 2u) << "from another layer";
        check("paste the text into another layer", 2);
        document_.undoStack().undo();
        document_.renameObject(work_, "Elsewhere");
        document_.pasteItems(copied, other_, 0.0f, 0.0f);
        for (const NodeRef& text : document_.texts()) {
            EXPECT_TRUE(document_.textCurveOf(text) == curve_ || !document_.isPathText(text)) << "no text says it is on a curve that is not there";
        }
    }

    TEST_F(TextPathLinksTest, aCopyOfTheCurveHasNoText) {
        const SketchDocument::DuplicateResult copy = document_.duplicateItems({curve_}, 0.0f, 100.0f);
        ASSERT_EQ(copy.copies.size(), 1u);
        EXPECT_TRUE(document_.textsOn(document_.itemOf(copy.copies[0])).empty());
        EXPECT_EQ(document_.textsOn(curve_).size(), 1u);
        check("duplicate the curve");
        document_.undoStack().undo();
        const std::vector<NodeRef> pasted = document_.pasteItems(document_.copyItems({curve_}), work_, 0.0f, 100.0f);
        ASSERT_EQ(pasted.size(), 1u);
        EXPECT_TRUE(document_.textsOn(document_.itemOf(pasted[0])).empty());
        EXPECT_EQ(document_.textsOn(curve_).size(), 1u);
        check("paste the curve");
    }

    TEST_F(TextPathLinksTest, aCopyOfBothFollowsTheCopy) {
        const auto apart = [&](const std::string& where) {
            const std::vector<NodeRef> all = pathTexts(document_);
            ASSERT_EQ(all.size(), 2u) << where;
            EXPECT_EQ(document_.textsOn(curve_).size(), 1u) << where;
            EXPECT_NE(document_.textCurveOf(all[0]), document_.textCurveOf(all[1])) << where;
        };
        document_.duplicateItems({curve_, text_}, 0.0f, 100.0f);
        apart("duplicate both");
        check("duplicate both", 2);
        document_.undoStack().undo();
        const std::string copied = document_.copyItems({curve_, text_});
        for (const NodeRef& into : {work_, other_}) {
            document_.pasteItems(copied, into, 0.0f, 100.0f);
            apart("paste both");
            const std::vector<NodeRef> all = pathTexts(document_);
            const NodeRef made = document_.textCurveOf(all[0]) == curve_ ? all[1] : all[0];
            EXPECT_NEAR(document_.pathTextStart(made)->y, place_.y + 100.0, 0.1) << "moved once, with its curve";
            check("paste both", 2);
            document_.undoStack().undo();
        }
        document_.groupItems({curve_, text_});
        document_.duplicateItems({document_.childrenOf(work_).front()}, 0.0f, 100.0f);
        const std::vector<NodeRef> all = pathTexts(document_);
        ASSERT_EQ(all.size(), 2u);
        EXPECT_NE(document_.textCurveOf(all[0]), document_.textCurveOf(all[1])) << "a copied group";
        EXPECT_EQ(document_.textCurveOf(all[1]).scope, all[1].scope);
        follows(document_, "duplicate the group of both");
        document_.duplicateItems({work_}, 0.0f, 50.0f);
        follows(document_, "duplicate the layer");
        ASSERT_EQ(pathTexts(document_).size(), 4u);
        for (const NodeRef& text : pathTexts(document_)) {
            EXPECT_EQ(document_.textCurveOf(text).scope, text.scope) << "each on the curve beside it";
        }
    }

    TEST_F(TextPathLinksTest, bothCopiedFromDifferentLayersStayTogether) {
        document_.moveItemsInto({text_}, other_);
        const NodeRef text = pathTexts(document_)[0];
        const auto apart = [&](const std::string& where) {
            const std::vector<NodeRef> all = pathTexts(document_);
            ASSERT_EQ(all.size(), 2u) << where;
            const NodeRef made = all[0] == text ? all[1] : all[0];
            EXPECT_EQ(document_.textCurveOf(text), curve_) << where;
            EXPECT_NE(document_.textCurveOf(made), curve_) << where;
            EXPECT_NEAR(document_.pathTextStart(made)->y, place_.y + 100.0, 0.1) << where;
        };
        document_.duplicateItems({curve_, text}, 0.0f, 100.0f);
        apart("duplicate both");
        check("duplicate both, of two layers", 2);
        document_.undoStack().undo();
        document_.pasteItems(document_.copyItems({curve_, text}), work_, 0.0f, 100.0f);
        apart("paste both");
        check("paste both, of two layers", 2);
    }

    TEST_F(TextPathLinksTest, aShapeMadeAPathKeepsItsText) {
        SketchDocument::PathLook look;
        look.hasFill = true;
        const NodeRef circle = document_.itemOf(document_.addShape(other_, "circle", {{"cx", 700.0f}, {"cy", 700.0f}, {"radius", 80.0f}}, look, "round"));
        document_.putTextOnPath(text_, SketchDocument::TextOnPath{circle, 0.0f, false, false});
        ASSERT_EQ(document_.textCurveOf(text_), circle);
        document_.convertToPath(circle);
        follows(document_, "convert to path");
    }

    TEST_F(TextPathLinksTest, cutAndPasteOfBoth) {
        const SketchDocument::CutResult cut = document_.cutItems({curve_, text_});
        EXPECT_TRUE(document_.texts().empty());
        document_.pasteItems(cut.text, other_, 0.0f, 0.0f);
        stays("cut and paste both");
        follows(document_, "cut and paste both");
    }

    TEST_F(TextPathLinksTest, pastedWhereItsCurveIsNotItIsAPointText) {
        const std::string copied = document_.copyItems({text_});
        auto& second = *owner_.make<SketchDocument>();
        second.newBlank("Second", 1000.0f, 1000.0f);
        const NodeRef layer = second.addLayer("Work");
        second.pasteItems(copied, layer, 0.0f, 0.0f);
        ASSERT_EQ(second.texts().size(), 1u);
        EXPECT_FALSE(second.isPathText(second.texts()[0]));
        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0, a0 = 0.0, b0 = 0.0, a1 = 0.0, b1 = 0.0;
        ASSERT_TRUE(document_.itemsBox({text_}, x0, y0, x1, y1, curvy::TransformMode::Local));
        ASSERT_TRUE(second.itemsBox({second.texts()[0]}, a0, b0, a1, b1, curvy::TransformMode::Local));
        EXPECT_NEAR(a0, x0, 0.1) << "its box starts where the copied one did";
        EXPECT_NEAR(b0, y0, 0.1);
    }

    TEST_F(TextPathLinksTest, deletingEitherAndUndo) {
        document_.removeItems({curve_});
        ASSERT_EQ(document_.texts().size(), 1u);
        EXPECT_FALSE(document_.isPathText(text_));
        document_.undoStack().undo();
        EXPECT_EQ(document_.textCurveOf(text_), curve_);
        stays("delete the curve, undone");
        follows(document_, "delete the curve, undone");
        document_.removeItems({text_});
        EXPECT_TRUE(document_.textsOn(curve_).empty());
        document_.undoStack().undo();
        EXPECT_EQ(document_.textCurveOf(text_), curve_);
        stays("delete the text, undone");
        follows(document_, "delete the text, undone");
        document_.removeItems({curve_, text_});
        document_.undoStack().undo();
        stays("delete both, undone");
        follows(document_, "delete both, undone");
    }

    TEST_F(TextPathLinksTest, aTextWhoseCurveIsGoneDoesNotStopOtherEdits) {
        document_.setGraphString(document_.textNodeOf(text_), "path", "../../nothing");
        ASSERT_FALSE(document_.textCurveOf(text_).valid());
        NodeRef group;
        ASSERT_NO_THROW(group = document_.groupItems({curve_}));
        ASSERT_NO_THROW(document_.ungroup(group));
        ASSERT_NO_THROW(document_.moveItemsInto({text_}, other_));
    }

}
