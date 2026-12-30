#pragma once

#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"

#include <jitnodes/core/matrix2d.h>

#include <optional>

namespace curvy {

    // What a drag makes of the press and the pointer: a box between them (Shift square, Alt from the press as the centre), a shape about
    // the press as its centre out to the pointer (Shift is the shape's own rule, such as keeping it upright), or a segment from the press
    // to the pointer (Shift keeps it on a 45-degree step).
    enum class DragGesture { box, centre, segment };

    // A drag in box space: the press, the pointer (a segment's already on its 45-degree step when Shift is held) and the keys held.
    // @reflect ignore=true
    struct DragSpan {
        BLPoint from;
        BLPoint to;
        std::uint32_t keys = 0;
    };

    // The box (x0 <= x1, y0 <= y1) a box drag makes of `span`: Shift makes it square, Alt centres it on the press.
    BLBox dragBox(const DragSpan& span);

    // A tool that drags out a shape: press, drag, release, as its DragGesture says (a box from corner to corner, a shape from its centre
    // out, a segment from end to end); Escape drops it. Both the press and the pointer snap (Snapper: points, guides, crossings, perspective
    // rays as the snap settings say; with Shift, a box's corner only snaps on the square's diagonal and a segment's end on its 45-degree
    // ray); Ctrl turns snapping off while held, and a mark shows where the pointer landed, before the press too. The drag is worked out in
    // the box space boxSpace() gives (the document's own axes unless a subclass says otherwise): the pointer's points are taken into it and
    // squared, centred or turned there. A release that made nothing a few pixels big on screen (a side of a box, the radius of a centre
    // drag, a segment's length) does nothing; otherwise finishDrag gets it. TraceRectTool and ShapeTool are made from it.
    // @reflect ignore=true
    class BoxDragTool : public Tool {
    public:
        void cancel() override;
        bool busy() const override { return start_.has_value(); }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;

        DragGesture gesture() const { return gesture_; }
        // The drag between the press point and the document point `to`, with the rules of `keys`; from `to` to itself before a press.
        DragSpan spanTo(const BLPoint& to, std::uint32_t keys) const;
        // dragBox(spanTo(to, keys)).
        BLBox boxTo(const BLPoint& to, std::uint32_t keys) const { return dragBox(spanTo(to, keys)); }
        // The drag under way; none before the press has moved.
        const std::optional<DragSpan>& span() const { return span_; }
        // The box of a box drag under way (dragBox of span()); none before the press has moved or for another gesture.
        std::optional<BLBox> box() const;
        // The box space at the press (the identity unless the subclass gives one).
        const jitnodes::Matrix2D& space() const { return space_; }

    protected:
        BoxDragTool(ToolContext context, DragGesture gesture = DragGesture::box)
            : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap, context_.snaps), gesture_(gesture) {}

        // The matrix from the box space to the document, asked at each press.
        virtual jitnodes::Matrix2D boxSpace() { return jitnodes::Matrix2D(); }
        // A release with a drag big enough. A box drag's default passes its box to finishBox.
        virtual void finishDrag(const DragSpan& span) { finishBox(dragBox(span)); }
        virtual void finishBox(const BLBox& box) { (void)box; }
        // A press let go where it was made; `at` is the (snapped) press, in document units. Nothing by default.
        virtual void finishClick(const BLPoint& at) { (void)at; }
        // Draws the drag under way; `origin` is where the document's (0, 0) is on screen. A box drag's default draws it with paintBox.
        virtual void paintDrag(BLContext& ctx, const DragSpan& span, const BLPoint& origin, double zoom) const {
            paintBox(ctx, dragBox(span), origin, zoom);
        }
        virtual void paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const {
            (void)ctx;
            (void)box;
            (void)origin;
            (void)zoom;
        }
        // Where the pointer is on screen (for a label beside it).
        const newui::Point& pointer() const { return pointer_; }
        // The drag's own pointer moved without moving the pointer (a key changed what it makes): the overlay is drawn again.
        void redraw();

        ToolContext context_;

    private:
        // The pointer's document point, pulled onto what is near it unless Ctrl is held; the result is kept to draw its mark.
        BLPoint snapped(const ToolEvent& event);
        // The unit direction (box space) a segment from `from` to `end` keeps with Shift: the nearest 45-degree step.
        static BLPoint segmentStep(const BLPoint& from, const BLPoint& end);

        Snapper snapper_;
        SnapResult lastSnap_;
        jitnodes::Matrix2D space_;
        DragGesture gesture_;
        std::optional<BLPoint> start_;   // the press, in document units
        std::optional<DragSpan> span_;
        newui::Point pressView_;
        newui::Point pointer_;
    };

}
