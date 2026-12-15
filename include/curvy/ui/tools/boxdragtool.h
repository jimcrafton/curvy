#pragma once

#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"

#include <jitnodes/core/matrix2d.h>

#include <optional>

namespace curvy {

    // A tool that drags out a box: press at one corner, drag to the opposite one, release. Shift makes it square, Alt grows it from the press
    // point as its centre, Escape drops it. Both corners snap (Snapper: points, guides, crossings, perspective rays as the snap settings say;
    // with Shift the second corner only snaps on the square's diagonal); Ctrl turns snapping off while held, and a mark shows where the pointer
    // landed, before the press too. The box is worked out in the box space boxSpace() gives (the document's own axes unless a subclass says
    // otherwise): the pointer's points are taken into it, squared and centred there. A release with a box smaller than a few pixels on screen
    // on either side does nothing; otherwise finishBox gets it. TraceRectTool and ShapeTool are made from it.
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

        // The box (in box space, x0 <= x1, y0 <= y1) between the press point and the document point `to`, with the Shift and Alt rules of
        // `keys`; from `to` to itself before a press.
        BLBox boxTo(const BLPoint& to, std::uint32_t keys) const;
        // The box being dragged; none before the press has moved.
        const std::optional<BLBox>& box() const { return box_; }
        // The box space at the press (the identity unless the subclass gives one).
        const jitnodes::Matrix2D& space() const { return space_; }

    protected:
        explicit BoxDragTool(ToolContext context) : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap) {}

        // The matrix from the box space to the document, asked at each press.
        virtual jitnodes::Matrix2D boxSpace() { return jitnodes::Matrix2D(); }
        // A release with a box big enough.
        virtual void finishBox(const BLBox& box) = 0;
        // Draws the box being dragged; `origin` is where the document's (0, 0) is on screen.
        virtual void paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const = 0;
        // Where the pointer is on screen (for a label beside it).
        const newui::Point& pointer() const { return pointer_; }

        ToolContext context_;

    private:
        // The pointer's document point, pulled onto what is near it unless Ctrl is held; the result is kept to draw its mark.
        BLPoint snapped(const ToolEvent& event);

        Snapper snapper_;
        SnapResult lastSnap_;
        jitnodes::Matrix2D space_;
        std::optional<BLPoint> start_;   // the press, in document units
        std::optional<BLBox> box_;
        newui::Point pressView_;
        newui::Point pointer_;
    };

}
