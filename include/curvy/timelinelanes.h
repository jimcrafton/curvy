#pragma once

#include "curvy/timelinerows.h"
#include "curvy/timelinescale.h"
#include "curvy/timelinestate.h"

#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <optional>
#include <set>
#include <vector>

namespace curvy {

    // What the timeline's two row views draw: the rows, their values at the playhead, the time and where the rows are scrolled to.
    // @reflect ignore=true
    struct TimelineRowsShown {
        std::vector<TimelineRow> rows;
        std::vector<TimelineRowValue> values;
        TimelineState state;
        float scroll = 0.0f;   // pixels of rows above the top
        std::set<KeyRef> selected;
    };

    // A press on a key (a parameter's, or a summary mark) in the lanes.
    // @reflect ignore=true
    struct TimelineKeyPress {
        std::size_t row = 0;
        double frame = 0.0;
        bool additive = false;   // Shift: toggles instead of replacing
    };

    // A drag of the selected keys that began on a key: from the frame under the press to the frame under the pointer (fractions kept).
    // @reflect ignore=true
    struct TimelineKeyDrag {
        double from = 0.0;
        double to = 0.0;
        bool scale = false;   // Ctrl: scale about the playhead instead of moving
    };

    // A box drawn on the lanes, in rows and frames (both ends included); a click on empty lanes is an empty box.
    // @reflect ignore=true
    struct TimelineBox {
        std::size_t firstRow = 0;
        std::size_t lastRow = 0;
        double firstFrame = 0.0;
        double lastFrame = 0.0;
        bool additive = false;
        bool empty = true;
    };

    // Shared by the headers and the lanes.
    // @reflect ignore=true
    class TimelineRowsBase : public newui::SubView {
    public:
        static constexpr float kRowHeight = 24.0f;

        TimelineRowsBase();
        void show(const TimelineRowsShown* shown);
        // The row under a point of this view, or rows.size() for none.
        std::size_t rowAt(float y) const;

        // The wheel over the rows, in pixels to scroll (down positive).
        newui::Delegate<TimelineRowsBase, float> onScroll;

    protected:
        float rowTop(std::size_t row) const;
        void paintStripes(BLContext& ctx) const;

        const TimelineRowsShown* shown_ = nullptr;
    };

    // The left column of the timeline (docs/mockups/timeline.html, "timelineHeaders"): per row a twirl for a layer or group, its label
    // colour, the name, and for a parameter its value at the playhead (an expression's text in the expression colour) and its key mark.
    // A press on a twirl opens or closes that object.
    // @reflect ignore=true
    class TimelineHeaders : public TimelineRowsBase {
    public:
        static constexpr float kIndent = 12.0f;

        TimelineHeaders();
        void paint(BLContext& ctx) override;
        // The twirl of a layer, group or the document is under `x` on that row.
        bool onTwirl(std::size_t row, float x) const;

        // A press on the twirl of this row.
        newui::Delegate<TimelineHeaders, std::size_t> onToggle;
    };

    // The right part of the timeline (docs/mockups/timeline.html, "timelineRows"), against the same frames as the ruler: a faint bar and
    // summary keys on the document's, layers' and groups' rows; on a parameter's row its keys (diamond linear, circle smooth, square held)
    // with a line between two keys where the value changes and a dashed one where it holds, a held parameter as runs of frame cells
    // labelled with the value (exposure), an expression as a track with its text; the work range shading and the playhead over them.
    // @reflect ignore=true
    // A press on a key selects it (Shift adds or removes it) and a drag from there moves the selection (Ctrl: scales it about the
    // playhead); a press on empty lanes draws a box that selects the keys inside on release (Shift: adds them). Selected keys are drawn
    // in the accent. A right press (or the pen's barrel) asks for the timeline ring, and so may a tap on a key (see onKeyTap).
    class TimelineLanes : public TimelineRowsBase {
    public:
        static constexpr float kMargin = 12.0f;   // as the ruler's, so frames line up
        static constexpr float kHitRadius = 6.0f;
        static constexpr float kDragSlop = 3.0f;   // a press on a key that moves less than this is a tap, not a drag

        TimelineLanes();
        void paint(BLContext& ctx) override;
        TimelineScale scale() const;
        // The frame of the key nearest to `x` on this row within kHitRadius (a parameter's key, or a summary mark), if any.
        std::optional<double> keyAt(std::size_t row, float x) const;
        // The box being drawn, in this view's coordinates; empty when none.
        newui::Rect box() const { return box_; }

        newui::Delegate<TimelineLanes, const TimelineKeyPress&> onKeyPress;
        newui::Delegate<TimelineLanes, const TimelineKeyDrag&> onKeyDrag;
        newui::Delegate<TimelineLanes> onKeyDragEnd;
        newui::Delegate<TimelineLanes, const TimelineBox&> onBoxSelect;
        // A press on a key let go without dragging, with where it was pressed (this view's coordinates); no onKeyDragEnd follows.
        newui::Delegate<TimelineLanes, const newui::Point&> onKeyTap;
        // A right press, at that point.
        newui::Delegate<TimelineLanes, const newui::Point&> onRingRequested;

    private:
        enum class Gesture { None, DragKeys, Box };

        Gesture gesture_ = Gesture::None;
        bool dragged_ = false;
        newui::Point pressAt_;
        double pressFrame_ = 0.0;
        bool additive_ = false;
        newui::Rect box_;
    };

}
