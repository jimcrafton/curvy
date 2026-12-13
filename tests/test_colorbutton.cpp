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

#include <optional>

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
    auto* strokeTab = dynamic_cast<newui::ToolbarButton*>(card().findView("colorCardStroke"));
    auto* none = dynamic_cast<newui::ToolbarButton*>(card().findView("colorCardNone"));
    auto* swapButton = dynamic_cast<newui::ToolbarButton*>(card().findView("colorCardSwap"));
    ASSERT_NE(nullptr, strokeTab);
    ASSERT_NE(nullptr, none);
    ASSERT_NE(nullptr, swapButton);
    EXPECT_EQ("Swap", swapButton->text());

    strokeTab->onClick(*strokeTab);
    EXPECT_EQ(Target::Stroke, card().target());
    EXPECT_TRUE(card().showsNone()) << "the circle has no stroke";
    swapButton->onClick(*swapButton);
    EXPECT_TRUE(same(document().shapeColor(red, curvy::SketchDocument::LookKind::Stroke), kRed));
    EXPECT_FALSE(card().showsNone()) << "the card follows the swap";
    none->onClick(*none);
    EXPECT_FALSE(document().shapeColor(red, curvy::SketchDocument::LookKind::Stroke).has_value());
    EXPECT_TRUE(card().showsNone());
}
