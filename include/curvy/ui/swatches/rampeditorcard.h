#pragma once

#include "curvy/ui/swatches/rampcurveview.h"
#include "curvy/ui/swatches/rampmodel.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy {

    // The floating card that edits one ramp (content in Resources/rampEditor.newui, from docs/mockups/rampEditorCard.html): the curve (RampCurveView),
    // the selected point's position, value and the interpolation to the next point, Add / Delete, presets, the text form with the parser's message
    // under it, and Reset (the ramp as it was when the card opened). Everything goes through one RampModel; the owner learns of each change as the
    // ramp's text and decides what to do with it (the Node panel writes it into the node's parameter).
    //
    // A change is announced as onGestureStarted, onChanged(text) (as often as it moves, for a drag) and onGestureFinished, so the owner can apply it
    // live and make the whole gesture one undo step; a typed value or a button is a gesture of its own.
    //
    // The card is a view: it loads its content as its own child and belongs to the view it is added to (the canvas), starting hidden.
    // @reflect ignore=true
    class RampEditorCard : public newui::SubView {
    public:
        // Throws std::runtime_error when Resources/rampEditor.newui does not load.
        RampEditorCard();

        // Shows the card for the ramp `text` of `target` (the name shown in the title). Text that is not a ramp shows the default ramp, with the
        // parser's message under the text field.
        void open(const std::string& target, const std::string& text);
        void close();
        bool isOpen() const { return open_; }
        // Whether a point of the parent's coordinates lies on the open card.
        bool contains(const newui::Point& pt) const;
        // Live data the ramp works on, as positions in the ramp's 0..1 domain (faint marks on the curve); empty clears them.
        void setGhost(std::vector<double> positions);
        // Moves the card (a point in the parent's coordinates).
        void moveTo(float x, float y);

        // Shows a text the owner changed elsewhere (undo, a script) without announcing anything.
        void showText(const std::string& text);
        std::string text() const { return model_->text(); }
        RampModel& model() { return *model_; }
        const RampModel& model() const { return *model_; }

        // What the card does, for tests and the owner (the buttons call these).
        void addPoint();
        void deleteSelected();
        // Types into the fields and commits them, as Enter does; false (the field is put back) for text that is not accepted.
        bool setPositionText(const std::string& text);
        bool setValueText(const std::string& text);
        bool setRampText(const std::string& text);
        void chooseInterpolation(std::size_t index);
        bool choosePreset(const std::string& name);
        void reset();
        std::string errorText() const;
        std::string pointLabel() const;
        std::string positionText() const;
        std::string valueText() const;
        std::size_t interpolationIndex() const;
        RampCurveView* curve() const { return curve_; }

        newui::Delegate<RampEditorCard> onGestureStarted;
        newui::Delegate<RampEditorCard, const std::string&> onChanged;
        newui::Delegate<RampEditorCard> onGestureFinished;
        newui::Delegate<RampEditorCard> onDismissed;

    private:
        void refreshAll();
        void announce();
        // One whole change made by a button or a typed value.
        void applyAsGesture(const std::function<void()>& change);

        newui::SubView* content_ = nullptr;
        RampCurveView* curve_ = nullptr;
        newui::Label* title_ = nullptr;
        newui::Label* pointLabel_ = nullptr;
        newui::Label* error_ = nullptr;
        newui::TextField* position_ = nullptr;
        newui::TextField* value_ = nullptr;
        newui::TextField* text_ = nullptr;
        newui::DropDownList* interpolation_ = nullptr;
        newui::DropDownList* preset_ = nullptr;
        RampModel* model_ = nullptr;   // owned by this card, made in the constructor
        std::string opening_;
        bool open_ = false;
        bool updating_ = false;
    };

}
