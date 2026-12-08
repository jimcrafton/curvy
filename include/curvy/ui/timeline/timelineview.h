#pragma once

#include "curvy/ui/timeline/timelinelanes.h"
#include "curvy/ui/timeline/timelineruler.h"
#include "curvy/document/timelinestate.h"

#include <newui/component.h>
#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

namespace curvy {

    // The timeline in the bottom dock (mockup docs/mockups/timeline.html, Resources/timeline.newui; design docs/timeline-research.md): one
    // bar with the frame being shown, the range and frame rate, First / Previous / Play / Next / Last, Loop, Key and Auto-key, then the
    // ruler (TimelineRuler) over the rows: the headers (TimelineHeaders) at the left and the lanes (TimelineLanes) under the ruler, scrolled
    // together. It only shows a TimelineState and the rows it is given and says what the user did; TimelineController owns the playhead and
    // the rows. In Curves mode the bar also has Normalise, Fit and the readout; in the full view (the timeline over the canvas area) it
    // starts with the "Canvas > Dope sheet" crumb. Which curves show, the edited curve and the value ranges are the view's own.
    // @reflect ignore=true
    class TimelineView : public newui::Component {
    public:
        // @reflect ignore=true
        enum class Action { First, Previous, PlayStop, Next, Last, Loop, Key, AutoKey, Normalise, Fit, LeaveFullView };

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

        // Curves mode, Normalise on or off. Entering Curves frames the curves (fitCurves).
        void showCurves(bool curves, bool normalise);
        // Frames every shown curve again: each its own range, and one shared range over them all.
        void fitCurves();
        bool isCurveShown(const CurveId& curve) const { return shown_.hidden.count(curve) == 0; }
        void setCurveShown(const CurveId& curve, bool shown);
        std::optional<CurveId> editedCurve() const { return shown_.edited; }
        // The only curve that takes edits (the others are drawn thin); none: every shown curve does.
        void setEditedCurve(std::optional<CurveId> curve);
        std::string readout() const;

        // Moves the timeline over `over` (filling it) for the full view, or back into its dock with nullptr.
        void setFullView(newui::SubView* over);
        bool isFullView() const;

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
        // Gives a range to every curve that has none yet (a new curve, or a shown one before the first shared range).
        void frameNewCurves();
        void markRows();

        newui::SubView* view_ = nullptr;
        newui::SubView* home_ = nullptr;
        newui::SubView* sizedHost_ = nullptr;
        newui::View* crumb_ = nullptr;
        newui::Button* normalise_ = nullptr;
        newui::Button* fit_ = nullptr;
        newui::Label* readout_ = nullptr;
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
