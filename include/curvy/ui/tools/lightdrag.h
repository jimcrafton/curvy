#pragma once

#include "curvy/document/itemtransformsession.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/tool.h"

#include <blend2d/blend2d.h>
#include <jitnodes/core/matrix2d.h>
#include <newui/geometry.h>

namespace curvy {

    // EX-32: a press on a light in Camera view and the drag after it, for the Select tool. The press selects the light; a drag moves it in its own
    // plane, so that it stays under the pointer (Shift keeps to 45-degree steps), as one undo step. On the canvas a light is dragged as any shape is.
    // @reflect ignore=true
    class LightDrag {
    public:
        explicit LightDrag(const ToolContext& context) : context_(context), session_(context_.document) {}

        // From press() to release() or cancel(), whether it has moved or not.
        bool pressed() const { return phase_ != Phase::None; }

        // False when there is no light under the pointer, or it is outside the group being edited.
        bool press(const ToolEvent& event);
        void move(const ToolEvent& event);
        void release(const ToolEvent& event);
        // Puts back what was dragged.
        void cancel();

    private:
        enum class Phase { None, Pressed, Dragging };

        void update(const ToolEvent& event);

        ToolContext context_;
        ItemTransformSession session_;
        Phase phase_ = Phase::None;
        NodeRef light_;
        jitnodes::Matrix2D toDocument_;   // from view pixels to the light's plane
        newui::Point pressView_;
        bool selected_ = false;           // by this press
    };

}
