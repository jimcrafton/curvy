#pragma once

#include "curvy/ui/workspace/panel.h"
#include "curvy/document/timelinestate.h"

#include <newui/controls.h>
#include <newui/delegate.h>

#include <optional>
#include <string>

namespace curvy {

    // The Frame range panel of the right dock (id "timeline"; mockup docs/mockups/timelinePanel.html, Resources/timelinePanel.newui): fields for the animation's
    // start and end frame, its frame rate and the work range. It only shows a TimelineState and says what was typed; TimelineController
    // applies it. Return, or leaving a changed field, counts as typed.
    // @reflect ignore=true
    class TimelinePanel : public Panel {
    public:
        // @reflect ignore=true
        enum class Setting { Start, End, Rate, WorkStart, WorkEnd };

        // Throws std::runtime_error when Resources/timelinePanel.newui does not load.
        TimelinePanel();

        void show(const TimelineState& state);

        // A new value, not checked; empty when a work range field was cleared.
        newui::Delegate<TimelinePanel, Setting, std::optional<double>> onSettingChosen;
        // Return in a field is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelinePanel> onUsed;
        // The Auto-key switch was clicked.
        newui::Delegate<TimelinePanel, bool> onAutoKeyChosen;
        newui::Toggle& autoKeyToggle() { return *autoKey_; }

    private:
        static constexpr int kSettings = 5;

        void read(Setting setting);
        std::string textOf(Setting setting) const;

        newui::TextField* fields_[kSettings] = {};
        newui::Toggle* autoKey_ = nullptr;
        TimelineState state_;
        bool updating_ = false;
    };

}
