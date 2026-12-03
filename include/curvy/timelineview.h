#pragma once

#include "curvy/timelinelanes.h"
#include "curvy/timelineruler.h"
#include "curvy/timelinestate.h"

#include <newui/component.h>
#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

namespace curvy {

    // The timeline in the bottom dock (mockup docs/mockups/timeline.html, Resources/timeline.newui; design docs/timeline-research.md): one
    // bar with the frame being shown, the range and frame rate, First / Previous / Play / Next / Last, Loop, Key and Auto-key, then the
    // ruler (TimelineRuler) over the rows: the headers (TimelineHeaders) at the left and the lanes (TimelineLanes) under the ruler, scrolled
    // together. It only shows a TimelineState and the rows it is given and says what the user did; TimelineController owns the playhead and
    // the rows. The crumb (full view) and the Curves-only parts of the bar are hidden.
    // @reflect ignore=true
    class TimelineView : public newui::Component {
    public:
        // @reflect ignore=true
        enum class Action { First, Previous, PlayStop, Next, Last, Loop, Key, AutoKey };

        // Loads the timeline as a child of `parent`, which owns the view, gives it its size and lets it fill the space. Throws
        // std::runtime_error when the resource does not load.
        explicit TimelineView(newui::SubView& parent);

        newui::SubView& view() { return *view_; }
        TimelineRuler& ruler() { return *ruler_; }
        TimelineHeaders& headers() { return *headers_; }
        TimelineLanes& lanes() { return *lanes_; }
        const TimelineRowsShown& rowsShown() const { return shown_; }
        void show(const TimelineState& state);
        // New rows (the scroll position is kept, within the new height) and the caption over the headers.
        void showRows(std::vector<TimelineRow> rows, std::vector<TimelineRowValue> values, const std::string& caption);
        // The values at the playhead changed (the time moved), the rows did not.
        void showValues(std::vector<TimelineRowValue> values);
        // The selected keys, drawn in the accent.
        void showSelection(std::set<KeyRef> selected);
        // Scrolls the rows by `pixels` (down positive), within what there is.
        void scrollBy(float pixels);
        void restyle();
        // Where the pointer is over the ruler or the rows (view() coordinates), when the mouse is over the timeline; for Space there.
        std::optional<newui::Point> pointer() const;

        newui::Delegate<TimelineView, Action> onAction;
        // A press on the twirl of a layer, group or the document's row.
        newui::Delegate<TimelineView, const TimelineRow&> onRowToggled;
        // A frame picked on the ruler or typed in the frame field, not clamped.
        newui::Delegate<TimelineView, int> onFrameChosen;
        // A click, a scrub or Return in the timeline is done, so the keyboard can go back to where it belongs.
        newui::Delegate<TimelineView> onUsed;

    private:
        void readFrame();
        void fill(newui::View& placeholder, newui::SubView& content);

        newui::SubView* view_ = nullptr;
        newui::Button* play_ = nullptr;
        newui::Button* loop_ = nullptr;
        newui::Button* autoKey_ = nullptr;
        newui::TextField* field_ = nullptr;
        newui::Label* range_ = nullptr;
        newui::Label* caption_ = nullptr;
        std::vector<newui::Control*> barControls_;   // disabled while no document is open
        TimelineRuler* ruler_ = nullptr;
        TimelineHeaders* headers_ = nullptr;
        TimelineLanes* lanes_ = nullptr;
        TimelineRowsShown shown_;
        std::optional<newui::Point> pointer_;
        TimelineState state_;
        bool updating_ = false;
    };

}
