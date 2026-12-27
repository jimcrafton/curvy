#pragma once

#include "curvy/document/noderef.h"
#include "curvy/ui/tools/tool.h"

#include <blend2d/blend2d.h>
#include <jitnodes/graph/serialize.h>

namespace curvy {

    // The amber handle where a selected path text starts (docs/text-plan.md, TX-15), in the Select tool. Dragging it slides the text along its
    // curve, as one undo step.
    // @reflect ignore=true
    // @ui role=tool: the Select tool's handles of path texts: draws them over the canvas and handles their drag
    class PathTextDrag {
    public:
        explicit PathTextDrag(const ToolContext& context) : context_(context) {}

        bool pressed() const { return pressed_; }
        bool over(const newui::Point& view) const { return textAt(view).valid(); }

        // False when there is no handle under the pointer.
        bool press(const ToolEvent& event);
        void move(const ToolEvent& event);
        void release(const ToolEvent& event);
        // Puts back what was dragged.
        void cancel();
        void paint(BLContext& ctx) const;

    private:
        bool shown() const;
        // The selected text whose handle is there.
        NodeRef textAt(const newui::Point& view) const;
        void slide(const ToolEvent& event);

        ToolContext context_;
        bool pressed_ = false;
        bool moved_ = false;
        NodeRef text_;
        BLPoint grip_;   // from the pointer to the handle's middle, in document units
        jitnodes::GraphSnapshot before_;
    };

    // Draws a curve that a text follows, or would, in amber.
    void paintTextCurve(BLContext& ctx, const ToolContext& context, const NodeRef& curve, double width);

}
