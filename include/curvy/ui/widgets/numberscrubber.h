#pragma once

#include <newui/component.h>
#include <newui/controls.h>
#include <newui/delegate.h>

#include <cstdint>
#include <optional>

namespace curvy {

    // The arithmetic of one scrub (see NumberScrubber below): where the value has got to as the pointer moves sideways, one step per pixel,
    // the step following the modifier keys, the value kept on a multiple of the step and within its range. No view and no events, so a
    // class that takes the pointer itself (the canvas's size labels) keeps one.
    // @reflect ignore=true
    class ScrubDrag {
    public:
        // Starts a drag at pointer x from `value`.
        void start(float x, double value);
        // The pointer is at x: the new value when it moved to one, nothing when it stayed (or no drag is running).
        std::optional<double> move(float x, std::uint32_t keys, double unit, double minimum, double maximum);
        // Ends the drag; true when move() ever gave a new value.
        bool stop();
        bool active() const { return active_; }

    private:
        bool active_ = false;
        bool changed_ = false;
        float lastX_ = 0.0f;
        double raw_ = 0.0;       // the value the mouse has led to, before snapping
        double shown_ = 0.0;     // the last value reported
    };

    // "Scrubbing": dragging sideways on the caption of a number field changes the number, the way Illustrator and most design tools do.
    // The caption's cursor becomes a left-right arrow; while the button is down every pixel moved changes the value by one STEP, and
    // the value is kept on a multiple of that step so the numbers stay clean:
    //
    //     plain drag        step = the field's unit            (1 point, 1 degree ...)
    //     Shift             step = a tenth of the unit         (fine)
    //     Ctrl + Shift      step = a hundredth of the unit     (finer)
    //
    // The keys can be pressed or let go in the middle of a drag; it carries on from where the value is.
    //
    // The scrubber only turns mouse movement into numbers. What the numbers do - and how a whole drag becomes one undo step - is the
    // caller's business, through the delegates below. attach() hangs a scrubber on a view, which owns it; press(), move() and release()
    // are what the view's mouse events call.
    // @reflect ignore=true
    class NumberScrubber : public newui::Component {
    public:
        // Scrubs drags on `view`; use attach(), which makes the view its owner.
        NumberScrubber(newui::View& view, double unit, double minimum, double maximum);

        // The mouse went down: set `value` to the field's current value and return Handled to start the drag; Ignored when there is nothing to scrub.
        newui::Delegate<NumberScrubber, double&> onBegin;
        // The value changed (only when it moves to a new value). Apply it live, without an undo step.
        newui::Delegate<NumberScrubber, double> onChange;
        // The button was let go. `changed` says whether onChange fired at all; this is where the drag becomes one undo step.
        newui::Delegate<NumberScrubber, bool> onEnd;
        // Optional, asked at every move: a handler that sets `unit` and returns Handled replaces the unit given to attach (a field whose unit
        // depends on its row).
        newui::Delegate<NumberScrubber, double&> onUnit;

        bool active() const { return drag_.active(); }
        // False when nobody started the drag in onBegin.
        bool press(float x);
        void move(float x, std::uint32_t keys, double unit, double minimum, double maximum);
        void release();

        // Makes dragging `view` (a caption label) scrub, with `unit` as the plain step (see above) and the value kept within [minimum, maximum].
        // The view owns the scrubber; keep the returned pointer only as long as the view.
        static NumberScrubber* attach(newui::View& view, double unit, double minimum, double maximum);

    private:
        double unit_ = 1.0;
        double minimum_ = 0.0;
        double maximum_ = 0.0;
        ScrubDrag drag_;
    };

}
