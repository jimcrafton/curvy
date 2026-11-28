#pragma once

#include "curvy/timelinestate.h"

#include <newui/component.h>
#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

namespace curvy {

    // The transport strip in the bottom dock (mockup docs/mockups/timelineBar.html, Resources/timelineBar.newui): First, Previous, Play/Stop,
    // Next, Last, the frame being shown and a scrubber over the frame range. It only shows a TimelineState and says what the user did;
    // TimelineController owns the playhead.
    // @reflect ignore=true
    class TimelineBar : public newui::Component {
    public:
        static constexpr float kHeight = 36.0f;

        // @reflect ignore=true
        enum class Action { First, Previous, PlayStop, Next, Last };

        // Loads the strip as a child of `parent`, which owns the view and gives it its width. Throws std::runtime_error when the resource
        // does not load.
        explicit TimelineBar(newui::SubView& parent);

        newui::SubView& view() { return *view_; }
        void show(const TimelineState& state);
        void restyle();

        newui::Delegate<TimelineBar, Action> onAction;
        // A frame picked with the scrubber or typed in the frame field, not clamped.
        newui::Delegate<TimelineBar, int> onFrameChosen;
        // A click or Return in the strip is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelineBar> onUsed;

    private:
        void readFrame();

        newui::SubView* view_ = nullptr;
        newui::Button* play_ = nullptr;
        newui::TextField* field_ = nullptr;
        newui::Slider* scrub_ = nullptr;
        TimelineState state_;
        bool updating_ = false;
    };

}
