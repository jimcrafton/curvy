#pragma once

#include "curvy/document/gradientedit.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/swatches/colorbutton.h"
#include "curvy/ui/swatches/fillstrokecard.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class SwatchPaletteController;

    // The colour button and its card (docs/shell-plan.md S3). The button shows the fill and stroke of the selected shapes, or, when no shape
    // is selected, the ones the next shape gets (Settings::nextFill / nextStroke); the card edits the same, a drag as one undo step. Commands
    // card.color, card.stroke and color.swap (X on the canvas). Owned by the root view, like the other feature controllers; the button
    // (may be null: no colorButton placeholder in the top bar) and the card belong to the views they sit in.
    // @reflect ignore=true
    class ColorController : public newui::Controller {
    public:
        using Target = FillStrokeCard::Target;

        ColorController(WorkspaceContext& context, SelectionModel& selection, GradientFocusModel& focus, ColorButton* button, FillStrokeCard& card);

        void registerCommands(CommandRegistry& commands);

        // The selected shapes (SketchDocument::shapesAmong); empty: the button and card are about the next shape.
        std::vector<NodeRef> shapes();
        ColorChip chip(Target target);
        // Sets the fill or stroke (nullopt: none) of the selected shapes as one undo step, or of the next shape.
        void setColor(Target target, const std::optional<newui::Color>& color);
        // Swaps fill and stroke (color.swap), as one undo step, or of the next shape.
        void swap();
        // Opens the card on `target` under the button; closes it when it is open on that target already (card.color / card.stroke).
        void toggleCard(Target target);
        // How the target of the selected shapes is painted: the first one's gradient, a Solid one for a colour; nothing without a shape.
        std::optional<Gradient> paint(Target target);
        // Makes the selected shapes' part one colour again, or a gradient of this kind; one undo step.
        void setKind(Target target, Gradient::Kind kind);
        void reverse();
        // Adds the shown gradient to the active palette.
        void saveGradient();
        void useSwatch(const Swatch& swatch);
        // Opens the card on the chosen stop of the gradient being edited (GradientFocusModel).
        void editStop();
        // The button and the open card show what is there now.
        void refresh();

        // The card was closed with its x, or a button of it used: the canvas takes the keys again.
        newui::Delegate<ColorController> onFocusReleased;

    protected:
        void beforeDestruction() override;

    private:
        std::optional<newui::Color> nextColor(Target target) const;
        void setNextColor(Target target, const std::optional<newui::Color>& color);
        bool startGradient();
        void openCard(Target target);
        void focusChanged();
        void shareGradient();
        // The chosen stop of the shown gradient, when that is what the picker is about.
        std::optional<std::size_t> shownStop();
        void wireGradientBar();
        void pickerStarted();
        void pickerChanged();
        void pickerFinished();
        static SketchDocument::LookKind kindOf(Target target) {
            return target == Target::Fill ? SketchDocument::LookKind::Fill : SketchDocument::LookKind::Stroke;
        }

        WorkspaceContext& context_;
        SelectionModel& selection_;
        GradientFocusModel& focus_;
        GradientEdit gradientEdit_;
        bool stopGesture_ = false;   // the picker's gesture is about a stop
        bool across_ = false;
        ColorButton* button_ = nullptr;
        FillStrokeCard& card_;
        SwatchPaletteController* swatches_ = nullptr;   // owned by the card's picker
        std::optional<jitnodes::GraphSnapshot> before_;  // while a picker gesture edits shapes
        std::vector<NodeRef> gestureShapes_;
        bool gesture_ = false;
        std::string hoverShown_;   // the card's hover line on the hint bar, cleared when the pointer leaves
    };

}
