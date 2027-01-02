#pragma once

#include "curvy/ui/swatches/colorbutton.h"
#include "curvy/ui/swatches/colorpickercard.h"
#include "curvy/ui/swatches/gradientbar.h"

#include <newui/color.h>
#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <array>
#include <cstddef>
#include <optional>
#include <string>

namespace curvy {

    // The card the top bar's colour button opens (docs/shell-plan.md S3, docs/mockups/fillStrokeCard.html): Fill / Stroke tabs that show the
    // two colours (ColorChipTab), None and Swap icon buttons, over a ColorPickerCard. A view: it loads fillStrokeCard.newui as its own child, puts the picker under it, belongs to the view it is
    // added to (the canvas) and starts hidden. It knows nothing of documents: its owner applies what it announces and the picker's gestures.
    // @reflect ignore=true
    class FillStrokeCard : public newui::SubView {
    public:
        enum class Target { Fill, Stroke };
        static constexpr float kHeadHeight = 62.0f;   // without the rows of how the part is painted

        FillStrokeCard();

        // Which part the picker edits: the lit tab. setTarget announces nothing.
        Target target() const { return target_; }
        void setTarget(Target target);
        // Shows the target's colour: the picker takes it, or, for none, keeps the last colour and lights None.
        void showColor(const std::optional<newui::Color>& color);
        bool showsNone() const;
        // How the part is painted: nothing when there is no shape to ask (the rows hide), a Solid one, or a gradient, whose stops and the chosen
        // one the bar shows. `several` offers one gradient across the shapes, on when `across`.
        void showPaint(const std::optional<Gradient>& paint, std::size_t stop, bool several, bool across);
        GradientBar& bar() { return *bar_; }
        // What the Fill and Stroke tabs paint (the button's chips: the selection's colours or the next shape's).
        void setChips(const ColorChip& fill, const ColorChip& stroke);
        // The tabs; null when fillStrokeCard.newui did not load.
        ColorChipTab* fillTab() const { return fillTab_; }
        ColorChipTab* strokeTab() const { return strokeTab_; }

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
        newui::Delegate<FillStrokeCard, Gradient::Kind> onKindChosen;
        newui::Delegate<FillStrokeCard> onReverse;
        newui::Delegate<FillStrokeCard> onSaveGradient;
        newui::Delegate<FillStrokeCard, bool> onAcross;
        // The card's x was pressed: the host puts focus back on the canvas.
        newui::Delegate<FillStrokeCard> onDismissed;
        // The pointer went onto a tab or button (what it does: "Fill", "Swap fill and stroke (X)") or off it (empty).
        newui::Delegate<FillStrokeCard, const std::string&> onHover;

    private:
        void layoutCard();
        void showTabs();
        void wirePaintRows();
        float contentHeight() const;
        ColorChipTab* makeTab(const char* name, ColorChipTab::Part part);
        newui::ToolbarButton* iconButton(const char* name, const char* icon);
        void hoverText(newui::Control& control, const std::string& text);

        Target target_ = Target::Fill;
        newui::SubView* content_ = nullptr;
        ColorPickerCard* picker_ = nullptr;
        ColorChipTab* fillTab_ = nullptr;
        ColorChipTab* strokeTab_ = nullptr;
        newui::ToolbarButton* none_ = nullptr;
        std::array<newui::ToolbarButton*, 5> kinds_{};   // by Gradient::Kind
        newui::ToolbarButton* reverse_ = nullptr;
        newui::ToolbarButton* saveGradient_ = nullptr;
        newui::Toggle* across_ = nullptr;
        newui::View* paintRow_ = nullptr;
        newui::View* barRow_ = nullptr;
        newui::View* acrossRow_ = nullptr;
        GradientBar* bar_ = nullptr;
    };

}
