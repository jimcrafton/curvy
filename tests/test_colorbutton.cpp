#include "curvy/document/swatchpalettes.h"
#include "curvy/services/settings.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/swatches/colorbutton.h"
#include "curvy/ui/swatches/colorcontroller.h"
#include "curvy/ui/swatches/fillstrokecard.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/controls.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace {

    using Target = curvy::FillStrokeCard::Target;
    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color kBlue(0.0f, 0.0f, 1.0f, 1.0f);

    bool same(const std::optional<newui::Color>& color, const newui::Color& expected) {
        return color && std::abs(color->r - expected.r) < 1e-3f && std::abs(color->g - expected.g) < 1e-3f && std::abs(color->b - expected.b) < 1e-3f &&
               std::abs(color->a - expected.a) < 1e-3f;
    }

    class ColorButtonTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Colour", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        curvy::NodeRef circle(const newui::Color& fill, float x = 100.0f) {
            curvy::SketchDocument& document = window().document();
            const curvy::NodeRef layer = document.childrenOf().empty() ? document.addLayer() : document.childrenOf().front();
            return document.addCircle(layer, x, 100.0f, 30.0f, fill);
        }

        curvy::ColorController& colors() { return window().colorController(); }
        curvy::FillStrokeCard& card() { return window().colorCard(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::ColorButton& button() { return *dynamic_cast<curvy::ColorButton*>(frame_.rootView().findView("colorButton")); }
        curvy::SketchDocument& document() { return window().document(); }
    };

}

TEST(NextShapeColorsTest, theyRoundTripInTheSettingsFileAndABadValueIsSkipped) {
    curvy::Settings defaults;
    EXPECT_FALSE(defaults.nextFill.has_value()) << "a new shape has no fill by default";
    ASSERT_TRUE(defaults.nextStroke.has_value());
    EXPECT_TRUE(same(defaults.nextStroke, newui::Color(0.0f, 0.0f, 0.0f, 1.0f)));

    curvy::Settings saved;
    saved.nextFill = newui::Color(1.0f, 0.0f, 0.0f, 0.5f);
    saved.nextStroke.reset();
    curvy::Settings loaded;
    loaded.fromText(saved.toText());
    EXPECT_TRUE(same(loaded.nextFill, newui::Color(1.0f, 0.0f, 0.0f, 128.0f / 255.0f)));
    EXPECT_FALSE(loaded.nextStroke.has_value());

    curvy::Settings kept;
    kept.fromText(R"({ nextShape: { fill: "red", stroke: "#12345" } })");
    EXPECT_FALSE(kept.nextFill.has_value());
    EXPECT_TRUE(same(kept.nextStroke, newui::Color(0.0f, 0.0f, 0.0f, 1.0f)));
}

TEST_F(ColorButtonTest, itTakesThePlaceOfItsPlaceholderInTheTopBar) {
    ASSERT_NE(nullptr, dynamic_cast<curvy::ColorButton*>(frame_.rootView().findView("colorButton")));
    EXPECT_FLOAT_EQ(46.0f, button().bounds().width());
    EXPECT_TRUE(card().loaded());
    EXPECT_FALSE(card().isOpen());
}

TEST_F(ColorButtonTest, withNoShapeSelectedItShowsAndEditsTheNextShapesColours) {
    EXPECT_FALSE(button().fill().first.has_value()) << "no fill";
    EXPECT_TRUE(same(button().stroke().first, newui::Color(0.0f, 0.0f, 0.0f, 1.0f)));

    colors().setColor(Target::Fill, kBlue);
    EXPECT_TRUE(same(window().settings().nextFill, kBlue));
    EXPECT_TRUE(same(button().fill().first, kBlue));
    colors().swap();
    EXPECT_TRUE(same(window().settings().nextStroke, kBlue));
    EXPECT_TRUE(same(window().settings().nextFill, newui::Color(0.0f, 0.0f, 0.0f, 1.0f)));
    EXPECT_EQ(0u, document().undoStack().depth()) << "the next shape's colours are no document edit";
}

TEST_F(ColorButtonTest, theChipsFollowTheSelection) {
    const curvy::NodeRef red = circle(kRed);
    const curvy::NodeRef blue = circle(kBlue, 300.0f);
    selection().set(red);
    EXPECT_TRUE(same(button().fill().first, kRed));
    EXPECT_FALSE(button().fill().mixed);
    EXPECT_FALSE(button().stroke().first.has_value()) << "a circle has no stroke";

    selection().add(blue);
    EXPECT_TRUE(button().fill().mixed) << "two fills: a split disc";
    EXPECT_TRUE(same(button().fill().first, kRed));
    EXPECT_TRUE(same(button().fill().second, kBlue));
    EXPECT_FALSE(button().stroke().mixed) << "neither has a stroke";

    selection().clear();
    EXPECT_FALSE(button().fill().first.has_value()) << "back to the next shape's";
}

TEST_F(ColorButtonTest, anEditToTheSelectionIsOneUndoStepAndTheChipsFollowUndo) {
    const curvy::NodeRef red = circle(kRed);
    const curvy::NodeRef other = circle(kRed, 300.0f);
    selection().replace({red, other});
    const std::size_t depth = document().undoStack().depth();

    colors().setColor(Target::Fill, kBlue);
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_TRUE(same(document().shapeColor(red, curvy::SketchDocument::LookKind::Fill), kBlue));
    EXPECT_TRUE(same(document().shapeColor(other, curvy::SketchDocument::LookKind::Fill), kBlue));
    EXPECT_TRUE(same(button().fill().first, kBlue));
    EXPECT_FALSE(window().settings().nextFill.has_value()) << "the next shape keeps its own";

    ASSERT_TRUE(window().undo());
    EXPECT_TRUE(same(button().fill().first, kRed));
    ASSERT_TRUE(window().redo());
    EXPECT_TRUE(same(button().fill().first, kBlue));
}

TEST_F(ColorButtonTest, noneHidesTheFillAndSwapTradesFillAndStroke) {
    const curvy::NodeRef red = circle(kRed);
    selection().set(red);
    colors().swap();
    EXPECT_FALSE(document().shapeColor(red, curvy::SketchDocument::LookKind::Fill).has_value());
    EXPECT_TRUE(same(document().shapeColor(red, curvy::SketchDocument::LookKind::Stroke), kRed)) << "a stroke node was made";
    EXPECT_FALSE(button().fill().first.has_value());
    EXPECT_TRUE(same(button().stroke().first, kRed));
    ASSERT_TRUE(window().undo());
    EXPECT_TRUE(same(button().fill().first, kRed));

    colors().setColor(Target::Fill, std::nullopt);
    EXPECT_FALSE(document().shapeColor(red, curvy::SketchDocument::LookKind::Fill).has_value());
}

TEST_F(ColorButtonTest, theCommandsAreBuiltAndOpenTheCardOnTheirPart) {
    EXPECT_TRUE(window().commandWired("card.color"));
    EXPECT_TRUE(window().commandWired("card.stroke"));
    EXPECT_TRUE(window().commandWired("color.swap"));
    EXPECT_EQ("X", window().commandsController().shortcutFor("color.swap"));

    window().runCommand("card.stroke");
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(Target::Stroke, card().target());
    EXPECT_FALSE(card().showsNone()) << "the next stroke is black";
    window().runCommand("card.color");
    EXPECT_TRUE(card().isOpen()) << "the other part: still open";
    EXPECT_EQ(Target::Fill, card().target());
    EXPECT_TRUE(card().showsNone()) << "the next shape has no fill";
    window().runCommand("card.color");
    EXPECT_FALSE(card().isOpen()) << "the same part again closes it";
}

TEST_F(ColorButtonTest, aPickerGestureOnTheCardIsOneUndoStep) {
    const curvy::NodeRef red = circle(kRed);
    selection().set(red);
    window().runCommand("card.color");
    const std::size_t depth = document().undoStack().depth();
    card().picker().applyColor(0.0, 1.0, 0.0, 1.0);
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_TRUE(same(document().shapeColor(red, curvy::SketchDocument::LookKind::Fill), newui::Color(0.0f, 1.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(same(button().fill().first, newui::Color(0.0f, 1.0f, 0.0f, 1.0f)));
}

TEST_F(ColorButtonTest, theCardsButtonsUseTheirTabAndAClickOnTheColourButtonOpensIt) {
    const curvy::NodeRef red = circle(kRed);
    selection().set(red);
    button().onClick(button());
    ASSERT_TRUE(card().isOpen());
    auto* strokeTab = dynamic_cast<curvy::ColorChipTab*>(card().findView("colorCardStroke"));
    auto* none = dynamic_cast<newui::ToolbarButton*>(card().findView("colorCardNone"));
    auto* swapButton = dynamic_cast<newui::ToolbarButton*>(card().findView("colorCardSwap"));
    ASSERT_NE(nullptr, strokeTab);
    ASSERT_NE(nullptr, none);
    ASSERT_NE(nullptr, swapButton);
    EXPECT_EQ("icons/color-none.svg", none->icon());
    EXPECT_EQ("icons/swap-colors.svg", swapButton->icon());
    EXPECT_TRUE(swapButton->text().empty()) << "icon buttons";

    strokeTab->onClick(*strokeTab);
    EXPECT_EQ(Target::Stroke, card().target());
    EXPECT_TRUE(strokeTab->isChecked());
    EXPECT_FALSE(card().fillTab()->isChecked());
    EXPECT_TRUE(card().showsNone()) << "the circle has no stroke";
    EXPECT_TRUE(none->isChecked());
    swapButton->onClick(*swapButton);
    EXPECT_TRUE(same(document().shapeColor(red, curvy::SketchDocument::LookKind::Stroke), kRed));
    EXPECT_FALSE(card().showsNone()) << "the card follows the swap";
    EXPECT_FALSE(none->isChecked());
    EXPECT_TRUE(same(strokeTab->chip().first, kRed)) << "the tab's ring follows the swap";
    none->onClick(*none);
    EXPECT_FALSE(document().shapeColor(red, curvy::SketchDocument::LookKind::Stroke).has_value());
    EXPECT_TRUE(card().showsNone());
    EXPECT_TRUE(none->isChecked());
}

TEST_F(ColorButtonTest, theCardsTabsAreChipTabsInThePlaceholdersPlaces) {
    auto* fillTab = dynamic_cast<curvy::ColorChipTab*>(card().findView("colorCardFill"));
    auto* strokeTab = dynamic_cast<curvy::ColorChipTab*>(card().findView("colorCardStroke"));
    ASSERT_NE(nullptr, fillTab);
    ASSERT_NE(nullptr, strokeTab);
    EXPECT_EQ(fillTab, card().fillTab());
    EXPECT_EQ(strokeTab, card().strokeTab());
    EXPECT_EQ(curvy::ColorChipTab::Part::Fill, fillTab->part());
    EXPECT_EQ(curvy::ColorChipTab::Part::Stroke, strokeTab->part());
    EXPECT_TRUE(fillTab->isToggleButton());
    EXPECT_TRUE(fillTab->text().empty()) << "a chip, no text";
    EXPECT_NE(nullptr, card().findView("colorCardTabSep"));

    const newui::SubView* row = dynamic_cast<newui::SubView*>(fillTab->parent());
    ASSERT_NE(nullptr, row);
    const std::vector<newui::SubView*>& order = row->childViews();
    ASSERT_EQ(6u, order.size());
    EXPECT_EQ(fillTab, order[0]) << "the tab keeps its place in the row";
    EXPECT_EQ(strokeTab, order[1]);
    EXPECT_EQ("colorCardTabSep", order[2]->name());
    EXPECT_EQ("colorCardTabSpace", order[3]->name());
}

TEST_F(ColorButtonTest, theCardsTabsShowTheChipsAndFollowSelectionAndUndo) {
    curvy::ColorChipTab* fillTab = card().fillTab();
    curvy::ColorChipTab* strokeTab = card().strokeTab();
    ASSERT_NE(nullptr, fillTab);
    ASSERT_NE(nullptr, strokeTab);
    EXPECT_FALSE(fillTab->chip().first.has_value()) << "the next shape has no fill";
    EXPECT_TRUE(same(strokeTab->chip().first, newui::Color(0.0f, 0.0f, 0.0f, 1.0f)));

    const curvy::NodeRef red = circle(kRed);
    const curvy::NodeRef blue = circle(kBlue, 300.0f);
    selection().set(red);
    EXPECT_TRUE(same(fillTab->chip().first, kRed));
    EXPECT_FALSE(strokeTab->chip().first.has_value()) << "a circle has no stroke";
    selection().add(blue);
    EXPECT_TRUE(fillTab->chip().mixed) << "a split disc, as the button's";
    EXPECT_EQ(button().fill(), fillTab->chip());

    selection().set(red);
    const newui::Color green(0.0f, 1.0f, 0.0f, 1.0f);
    colors().setColor(Target::Fill, green);
    EXPECT_TRUE(same(fillTab->chip().first, green));
    ASSERT_TRUE(window().undo());
    EXPECT_TRUE(same(fillTab->chip().first, kRed));
    ASSERT_TRUE(window().redo());
    EXPECT_TRUE(same(fillTab->chip().first, green));

    window().runCommand("color.swap");
    EXPECT_FALSE(fillTab->chip().first.has_value()) << "X swaps: the fill is now the circle's missing stroke";
    EXPECT_TRUE(same(strokeTab->chip().first, green));
}

TEST_F(ColorButtonTest, theCardsButtonsPutWhatTheyDoOnTheHintBar) {
    auto* swapButton = dynamic_cast<newui::ToolbarButton*>(card().findView("colorCardSwap"));
    ASSERT_NE(nullptr, swapButton);
    swapButton->onMouseEntered(*swapButton, newui::Point(), 0, 0);
    EXPECT_EQ("Swap fill and stroke (X)", window().workspace().hintKeys());
    swapButton->onMouseLeft(*swapButton, newui::Point(), 0, 0);
    EXPECT_TRUE(window().workspace().hintKeys().empty());
    card().fillTab()->onMouseEntered(*card().fillTab(), newui::Point(), 0, 0);
    EXPECT_EQ("Fill", window().workspace().hintKeys());
}

TEST_F(ColorButtonTest, aKeyedFillGetsAKeyAtTheCurrentTimeAndUndoTakesItBack) {
    const curvy::NodeRef fill = circle(kRed);
    document().setGraphKey(fill, "r", 1.0f);
    selection().set(fill);
    document().setTime(1.0);
    const std::size_t depth = document().undoStack().depth();
    colors().setColor(Target::Fill, kBlue);

    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_TRUE(document().hasKeyAtTime(fill, "r")) << "the edit is a key at the current time, as in the Node panel";
    EXPECT_EQ(2u, document().node(fill).keyframes("r").size());
    EXPECT_TRUE(same(document().shapeColor(fill, curvy::SketchDocument::LookKind::Fill), kBlue)) << "read at the current time";
    EXPECT_TRUE(same(button().fill().first, kBlue));
    document().setTime(0.0);
    EXPECT_FLOAT_EQ(1.0f, document().shapeColor(fill, curvy::SketchDocument::LookKind::Fill)->r) << "the first key is untouched";

    document().undoStack().undo();
    EXPECT_EQ(1u, document().node(fill).keyframes("r").size());
    document().setTime(1.0);
    EXPECT_TRUE(same(document().shapeColor(fill, curvy::SketchDocument::LookKind::Fill), kRed));
}

TEST_F(ColorButtonTest, withAutoKeyOnAnUnkeyedFillGetsAKey) {
    const curvy::NodeRef fill = circle(kRed);
    selection().set(fill);
    document().setAutoKey(true);
    document().setTime(0.5);
    colors().setColor(Target::Fill, kBlue);
    EXPECT_TRUE(document().hasKeyAtTime(fill, "r"));
    EXPECT_TRUE(document().hasKeyAtTime(fill, "b"));
    EXPECT_TRUE(same(document().shapeColor(fill, curvy::SketchDocument::LookKind::Fill), kBlue));

    document().undoStack().undo();
    EXPECT_TRUE(document().node(fill).keyframes("r").empty());
    EXPECT_TRUE(same(document().shapeColor(fill, curvy::SketchDocument::LookKind::Fill), kRed));
    document().setAutoKey(false);
}

TEST_F(ColorButtonTest, aColourFromTheCardUntiesTheFillFromALinkedSwatch) {
    const curvy::NodeRef fill = circle(kRed);
    const std::size_t index = 5;
    document().setSwatchLinked(0, index, true);
    document().node(fill).addTag(curvy::swatchlinks::tag(document().palettes()[0].swatches[index].link, "color"));
    selection().set(fill);
    colors().setColor(Target::Fill, kBlue);

    curvy::Swatch green;
    green.g = 1.0f;
    document().replaceSwatch(0, index, green);
    EXPECT_TRUE(same(document().shapeColor(fill, curvy::SketchDocument::LookKind::Fill), kBlue)) << "no longer the swatch's colour";
    const std::vector<std::string>& tags = document().node(fill).tags();
    EXPECT_TRUE(std::none_of(tags.begin(), tags.end(), [](const std::string& tag) { return tag.rfind("swatch:", 0) == 0; }));
}

TEST_F(ColorButtonTest, aSelectedLayerOrGroupColoursEveryShapeInsideIt) {
    const curvy::NodeRef red = circle(kRed);
    const curvy::NodeRef layer = document().childrenOf().front();
    const curvy::NodeRef group = document().addGroup(layer, "G");
    const curvy::NodeRef blue = document().addCircle(group, 300.0f, 100.0f, 30.0f, kBlue);

    EXPECT_EQ(2u, document().shapesAmong({layer}).size());
    EXPECT_EQ(2u, document().shapesAmong({layer, group, red}).size()) << "each shape once";
    EXPECT_EQ(1u, document().shapesAmong({group}).size());

    selection().set(layer);
    EXPECT_TRUE(button().fill().mixed) << "the layer's shapes differ";
    EXPECT_TRUE(same(button().fill().first, kRed));
    EXPECT_TRUE(same(button().fill().second, kBlue));

    const std::size_t depth = document().undoStack().depth();
    const newui::Color green(0.0f, 1.0f, 0.0f, 1.0f);
    colors().setColor(Target::Fill, green);
    EXPECT_EQ(depth + 1, document().undoStack().depth());
    EXPECT_TRUE(same(document().shapeColor(red, curvy::SketchDocument::LookKind::Fill), green));
    EXPECT_TRUE(same(document().shapeColor(blue, curvy::SketchDocument::LookKind::Fill), green));
    EXPECT_FALSE(button().fill().mixed);
    EXPECT_TRUE(same(button().fill().first, green));
}
