#pragma once

#include "curvy/ui/swatches/colorpickercard.h"

#include <newui/color.h>
#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <optional>

namespace curvy {

    // The card the top bar's colour button opens (docs/shell-plan.md S3, docs/mockups/fillStrokeCard.html): Fill / Stroke tabs, None and Swap
    // over a ColorPickerCard. A view: it loads fillStrokeCard.newui as its own child, puts the picker under it, belongs to the view it is
    // added to (the canvas) and starts hidden. It knows nothing of documents: its owner applies what it announces and the picker's gestures.
    // @reflect ignore=true
    class FillStrokeCard : public newui::SubView {
    public:
        enum class Target { Fill, Stroke };
        static constexpr float kHeadHeight = 62.0f;

        FillStrokeCard();

        // Which part the picker edits: the lit tab. setTarget announces nothing.
        Target target() const { return target_; }
        void setTarget(Target target);
        // Shows the target's colour: the picker takes it, or, for none, keeps the last colour and lights None.
        void showColor(const std::optional<newui::Color>& color);
        bool showsNone() const;

        ColorPickerCard& picker() { return *picker_; }

        // Opens with the top left at `at` (the parent's coordinates), kept inside the parent.
        void open(const newui::Point& at);
        void close();
        bool isOpen() const { return isVisible(); }
        // Whether fillStrokeCard.newui loaded (without it the card has only the picker).
        bool loaded() const { return content_ != nullptr; }
        // Whether a point of the parent's coordinates lies on the open card.
        bool contains(const newui::Point& pt) const;

        // A tab was clicked (target() is the new one).
        newui::Delegate<FillStrokeCard> onTargetChanged;
        newui::Delegate<FillStrokeCard> onNone;
        newui::Delegate<FillStrokeCard> onSwap;
        // The card's x was pressed: the host puts focus back on the canvas.
        newui::Delegate<FillStrokeCard> onDismissed;

    private:
        void layoutCard();
        void showTabs();
        newui::ToolbarButton* button(const char* name, const char* text);

        Target target_ = Target::Fill;
        newui::SubView* content_ = nullptr;
        ColorPickerCard* picker_ = nullptr;
        newui::ToolbarButton* fillTab_ = nullptr;
        newui::ToolbarButton* strokeTab_ = nullptr;
        newui::ToolbarButton* none_ = nullptr;
    };

}
