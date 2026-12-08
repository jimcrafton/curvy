#pragma once

#include "curvy/base/timelinescale.h"
#include "curvy/document/timelinestate.h"

#include <newui/delegate.h>
#include <newui/subview.h>

namespace curvy {

    // The time ruler over the timeline's rows (docs/mockups/timeline.html, "timelineRuler"): frame ticks and numbers, the work range as a
    // bar along the top with the frames outside it shaded, and the playhead with its frame number. Pressing and dragging on it picks frames.
    // @reflect ignore=true
    class TimelineRuler : public newui::SubView {
    public:
        static constexpr float kMargin = 12.0f;

        TimelineRuler();

        void show(const TimelineState& state);
        const TimelineState& state() const { return state_; }
        // The frames across the ruler at its present width.
        TimelineScale scale() const;

        void paint(BLContext& ctx) override;

        // A frame picked by pressing or dragging, inside the frame range.
        newui::Delegate<TimelineRuler, int> onFrameChosen;
        // The press is over.
        newui::Delegate<TimelineRuler> onScrubEnded;

    private:
        void pick(float x);

        TimelineState state_;
        bool scrubbing_ = false;
        int lastPicked_ = 0;
    };

}
