#pragma once

#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/document/tracelayer.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Draws a polyline on the trace layer: each click adds a vertex, a rubber band follows the pointer. Enter or a double-click finishes it,
    // a click on the first vertex closes it, Backspace removes the last vertex, Escape drops it. Shift steps the new piece to 45 degrees; vertices
    // snap like the other trace tools (Ctrl turns that off). The "closed" option makes Enter and a double-click close the shape too.
    // The shape goes straight into SketchDocument's trace layer (one undo step); nothing here touches the node graph.
    // @reflect ignore=true
    class TracePolyLineTool : public Tool {
    public:
        explicit TracePolyLineTool(ToolContext context, TraceItem::Kind kind = TraceItem::Kind::PolyLine)
            : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap, context_.snaps), kind_(kind) {}

        std::string id() const override { return "tracePolyline"; }
        std::string title() const override { return "Trace polyline"; }

        void cancel() override;
        bool busy() const override { return !points_.empty(); }
        bool inputDown(const ToolEvent& event) override;
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;

        bool closeOnFinish() const { return closeOnFinish_; }
        void setCloseOnFinish(bool closed) { closeOnFinish_ = closed; }

        // The vertices placed so far.
        const std::vector<BLPoint>& points() const { return points_; }
        // Adds the finished shape to the trace layer (closed or open) and starts over; false (nothing added) when it has too few vertices.
        bool finish(bool closed);

    private:
        // The pointer's document point, pulled onto what is near it unless Ctrl is held, and stepped to 45 degrees from the last vertex with Shift.
        BLPoint place(const ToolEvent& event);
        bool nearFirst(const BLPoint& point) const;

        ToolContext context_;
        Snapper snapper_;
        TraceItem::Kind kind_;   // PolyLine or Curve: both are clicked out vertex by vertex
        SnapResult lastSnap_;
        std::vector<BLPoint> points_;
        std::optional<BLPoint> hover_;
        std::optional<BLPoint> rayLock_;   // the ray to a vanishing point the next point is locked onto
        bool closeOnFinish_ = false;
    };

    // The same clicks as TracePolyLineTool, but the shape is a smooth curve through the points. Two points are enough (a straight piece);
    // every extra click bends it further.
    // @reflect ignore=true
    class TraceCurveTool : public TracePolyLineTool {
    public:
        explicit TraceCurveTool(ToolContext context) : TracePolyLineTool(std::move(context), TraceItem::Kind::Curve) {}

        std::string id() const override { return "traceCurve"; }
        std::string title() const override { return "Trace curve"; }
    };

}
