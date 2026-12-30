#pragma once

#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/document/tracelayer.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Draws a circular arc on the trace layer with three clicks. Two ways to place them, chosen in the options card:
    //   Three points:        start, a point on the arc, end.
    //   Centre, start, end:  the centre, the start (which sets the radius), then a click that gives the direction of the end.
    //                        Counterclockwise as seen on the page unless the "Clockwise" option is on.
    // Points snap like the other trace tools (Ctrl turns that off). Backspace removes the last click, Escape drops the arc.
    // The arc goes straight into SketchDocument's trace layer (one undo step); nothing here touches the node graph.
    // @reflect ignore=true
    class TraceArcTool : public Tool {
    public:
        enum class Mode { ThreePoints, CentreStartEnd };

        explicit TraceArcTool(ToolContext context) : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap, context_.snaps) {}

        std::string id() const override { return "traceArc"; }
        std::string title() const override { return "Trace arc"; }

        void cancel() override;
        bool busy() const override { return !points_.empty(); }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;

        Mode mode() const { return mode_; }
        void setMode(Mode mode);
        bool clockwise() const { return clockwise_; }
        void setClockwise(bool clockwise) { clockwise_ = clockwise; }

        // The clicks placed so far (at most two: the third finishes the arc).
        const std::vector<BLPoint>& points() const { return points_; }

    private:
        BLPoint place(const ToolEvent& event);
        // The arc the placed clicks and the pointer would make; false while there are not enough points to show one.
        bool preview(const BLPoint& last, TraceItem& arc) const;

        ToolContext context_;
        Snapper snapper_;
        Mode mode_ = Mode::ThreePoints;
        bool clockwise_ = false;
        SnapResult lastSnap_;
        std::vector<BLPoint> points_;
        std::optional<BLPoint> hover_;
    };

}
