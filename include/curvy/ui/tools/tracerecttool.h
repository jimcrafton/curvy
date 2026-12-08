#pragma once

#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/document/tracelayer.h"

#include <optional>
#include <string>

namespace curvy {

    // Draws a rectangle on the trace layer: press at one corner, drag to the opposite one, release. Shift makes it a square, Alt grows it from
    // the press point as its centre, Escape drops it. Both corners snap to the trace layer's shapes and the ruler guides (see Snapper; Ctrl
    // turns it off) and a mark shows where the pointer landed. The shape goes straight into SketchDocument's trace layer (one undo step) and is
    // painted with plain Blend2D; nothing here touches the node graph.
    // @reflect ignore=true
    class TraceRectTool : public Tool {
    public:
        explicit TraceRectTool(ToolContext context, TraceItem::Kind kind = TraceItem::Kind::Rect)
            : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap), kind_(kind) {}

        std::string id() const override { return "traceRect"; }
        std::string title() const override { return "Trace rectangle"; }

        void cancel() override;
        bool busy() const override { return start_.has_value(); }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;

        // The box shape between the press point and a document point, with the Shift and Alt rules applied.
        TraceItem itemTo(const BLPoint& to, std::uint32_t keys) const;

    private:
        // The pointer's document point, pulled onto what is near it unless Ctrl is held; the result is kept to draw its mark.
        BLPoint snapped(const ToolEvent& event);

        ToolContext context_;
        Snapper snapper_;
        TraceItem::Kind kind_;   // Rect or Ellipse: both are dragged out as a box
        SnapResult lastSnap_;
        std::optional<BLPoint> start_;
        std::optional<TraceItem> preview_;
    };

    // The same drag as TraceRectTool, making an ellipse in the box (Shift a circle, Alt from the centre).
    // @reflect ignore=true
    class TraceEllipseTool : public TraceRectTool {
    public:
        explicit TraceEllipseTool(ToolContext context) : TraceRectTool(std::move(context), TraceItem::Kind::Ellipse) {}

        std::string id() const override { return "traceEllipse"; }
        std::string title() const override { return "Trace ellipse"; }
    };

}
