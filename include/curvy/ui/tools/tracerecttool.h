#pragma once

#include "curvy/ui/tools/boxdragtool.h"
#include "curvy/document/tracelayer.h"

#include <string>

namespace curvy {

    // Draws a rectangle on the trace layer with BoxDragTool's drag (Shift square, Alt from the centre, snapping, Escape). The shape goes straight
    // into SketchDocument's trace layer (one undo step) and is painted with plain Blend2D; nothing here touches the node graph.
    // @reflect ignore=true
    class TraceRectTool : public BoxDragTool {
    public:
        explicit TraceRectTool(ToolContext context, TraceItem::Kind kind = TraceItem::Kind::Rect) : BoxDragTool(std::move(context)), kind_(kind) {}

        std::string id() const override { return "traceRect"; }
        std::string title() const override { return "Trace rectangle"; }

    protected:
        void finishBox(const BLBox& box) override;
        void paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const override;

    private:
        TraceItem itemOf(const BLBox& box) const;

        TraceItem::Kind kind_;   // Rect or Ellipse: both are dragged out as a box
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
