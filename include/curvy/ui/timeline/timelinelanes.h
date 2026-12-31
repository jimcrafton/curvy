#pragma once

#include "curvy/document/timelinecurves.h"
#include "curvy/document/timelinerows.h"
#include "curvy/base/timelinescale.h"
#include "curvy/document/timelinestate.h"

#include <newui/delegate.h>
#include <newui/subview.h>

#include <chrono>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace curvy {

    // What the timeline's two row views draw: the rows, their values at the playhead, the time and where the rows are scrolled to, and
    // in Curves mode which curves show and the values the lanes' height spans.
    // @reflect ignore=true
    struct TimelineRowsShown {
        std::vector<TimelineRow> rows;
        std::vector<TimelineRowValue> values;
        TimelineState state;
        float scroll = 0.0f;   // pixels of rows above the top
        std::set<KeyRef> selected;
        bool curves = false;
        bool normalise = true;                 // each curve spans the height; else one shared scale with a value axis
        std::set<CurveId> hidden;
        std::optional<CurveId> edited;         // the only curve that can be edited (the others are thin guides); none: every one
        std::map<CurveId, TimelineValueRange> ranges;   // normalised, per curve
        std::optional<TimelineValueRange> shared;
    };

    // In Curves mode: a drag of the selected keys from a key, in time (frames, as TimelineKeyDrag) and value (per curve, as its scale
    // turns the pointer's height into a value).
    // @reflect ignore=true
    struct TimelineCurveDrag {
        double from = 0.0;
        double to = 0.0;
        bool scale = false;
        std::map<CurveId, double> valueOffset;
    };

    // In Curves mode: a drag of a selected key's tangent handle to a point.
    // @reflect ignore=true
    struct TimelineHandleDrag {
        KeyRef key;
        bool out = true;
        TimelineCurvePoint to;
        bool broken = false;   // Alt: the other handle stays
    };

    // In Curves mode: the keys a box held (a click on no key is an empty box).
    // @reflect ignore=true
    struct TimelineCurveBox {
        std::vector<KeyRef> keys;
        bool additive = false;
    };

    // What is under a point in Curves mode: a key of a row, or one of its handles.
    // @reflect ignore=true
    struct TimelineCurveHit {
        std::size_t row = 0;
        std::size_t key = 0;
        bool handle = false;
        bool out = false;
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
    // A press on a twirl opens or closes that object. In Curves mode a curve's row has a chip in the curve's colour (hollow while the
    // curve is hidden): a press on it shows or hides the curve, a double press on the name edits only that curve.
    // @reflect ignore=true
    class TimelineHeaders : public TimelineRowsBase {
    public:
        static constexpr float kIndent = 12.0f;
        static constexpr std::chrono::milliseconds kDoublePress{500};

        TimelineHeaders();
        void paint(BLContext& ctx) override;
        // The twirl of a layer, group or the document is under `x` on that row.
        bool onTwirl(std::size_t row, float x) const;
        // In Curves mode, the chip of a curve's row is under `x`.
        bool onChip(std::size_t row, float x) const;

        // A press on the twirl of this row.
        newui::Delegate<TimelineHeaders, std::size_t> onToggle;
        newui::Delegate<TimelineHeaders, std::size_t> onChipPressed;
        newui::Delegate<TimelineHeaders, std::size_t> onCurveEditRequested;

    private:
        float chipLeft(std::size_t row) const;

        std::optional<std::size_t> lastPressRow_;
        std::chrono::steady_clock::time_point lastPressAt_;
    };

    // The right part of the timeline (docs/mockups/timeline.html, "timelineRows"), against the same frames as the ruler: a faint bar and
    // summary keys on the document's, layers' and groups' rows; on a parameter's row its keys (diamond linear, circle smooth, square held)
    // with a line between two keys where the value changes and a dashed one where it holds, a held parameter as runs of frame cells
    // labelled with the value (exposure), an expression as a track with its text; the work range shading and the playhead over them.
    // @reflect ignore=true
    // A press on a key selects it (Shift adds or removes it) and a drag from there moves the selection (Ctrl: scales it about the
    // playhead); a press on empty lanes draws a box that selects the keys inside on release (Shift: adds them). Selected keys are drawn
    // in the accent. A right press (or the pen's barrel) asks for the timeline ring, and so may a tap on a key (see onKeyTap).
    //
    // In Curves mode the lanes are one graph of value against time instead of rows: every shown curve (keyed parameters in their
    // colour, expressions violet and dashed with no keys), the edited one drawn normally and the others thin. A drag from a key moves
    // the selection in time and value (Shift: one axis, the one moved most; Ctrl: scales the timing as in Keys mode); a selected key
    // shows its bezier handles, and a drag on one shapes the ease (Alt: that handle alone). A box selects the keys inside it.
    class TimelineLanes : public TimelineRowsBase {
    public:
        static constexpr float kMargin = 12.0f;   // as the ruler's, so frames line up
        static constexpr float kHitRadius = 6.0f;
        static constexpr float kDragSlop = 3.0f;   // a press on a key that moves less than this is a tap, not a drag
        static constexpr float kCurvePad = 16.0f;  // Curves mode: the space above the highest value and below the lowest

        TimelineLanes();
        void paint(BLContext& ctx) override;
        TimelineScale scale() const;
        // The frame of the key nearest to `x` on this row within kHitRadius (a parameter's key, or a summary mark), if any.
        std::optional<double> keyAt(std::size_t row, float x) const;
        // The box being drawn, in this view's coordinates; empty when none.
        newui::Rect box() const { return box_; }

        // Curves mode. The value range a curve is drawn against (its own when normalised, else the shared one), if it has one yet.
        std::optional<TimelineValueRange> rangeOf(const CurveId& curve) const;
        float yOf(const TimelineValueRange& range, double value) const;
        double valueAtY(const TimelineValueRange& range, float y) const;
        // Where a key of a row is drawn.
        newui::Point keyPoint(std::size_t row, std::size_t key) const;
        // A row whose curve shows and takes edits (not hidden, not an expression, and the edited curve when there is one).
        bool editable(std::size_t row) const;
        // The handle (of a selected key) or key nearest to `at` within kHitRadius, handles first.
        std::optional<TimelineCurveHit> curveHitAt(const newui::Point& at) const;
        // What the bar's readout says about the key nearest to `at` ("Move Y, frame 24: 120.0"); empty with none near.
        std::string readoutAt(const newui::Point& at) const;

        newui::Delegate<TimelineLanes, const TimelineKeyPress&> onKeyPress;
        newui::Delegate<TimelineLanes, const TimelineKeyDrag&> onKeyDrag;
        newui::Delegate<TimelineLanes> onKeyDragEnd;   // also after a curve or handle drag
        newui::Delegate<TimelineLanes, const TimelineBox&> onBoxSelect;
        // A press on a key let go without dragging, with where it was pressed (this view's coordinates); no onKeyDragEnd follows.
        newui::Delegate<TimelineLanes, const newui::Point&> onKeyTap;
        // A right press, at that point.
        newui::Delegate<TimelineLanes, const newui::Point&> onRingRequested;
        newui::Delegate<TimelineLanes, const TimelineCurveDrag&> onCurveDrag;
        newui::Delegate<TimelineLanes, const TimelineHandleDrag&> onHandleDrag;
        newui::Delegate<TimelineLanes, const TimelineCurveBox&> onCurveBox;
        // The readout changed (Curves mode, as the pointer moves).
        newui::Delegate<TimelineLanes, const std::string&> onReadout;

    private:
        enum class Gesture { None, DragKeys, Box, DragCurveKeys, DragHandle };

        void pressCurves(const newui::Point& pt);
        void dragCurves(const newui::Point& pt, std::uint32_t keys);
        TimelineCurveBox curveBox() const;
        void paintCurves(BLContext& ctx);
        void paintCycle(BLContext& ctx, const TimelineRow& row, double top);
        void say(const newui::Point& at);

        Gesture gesture_ = Gesture::None;
        bool dragged_ = false;
        newui::Point pressAt_;
        double pressFrame_ = 0.0;
        bool additive_ = false;
        newui::Rect box_;
        TimelineCurveHit pressed_;
        KeyRef pressedKey_;   // the key whose handle is dragged (a handle drag does not retime it)
        std::string readout_;
    };

}
