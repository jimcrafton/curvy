#pragma once

#include "curvy/document/camerasession.h"
#include "curvy/document/noderef.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/canvas/cameraframe.h"
#include "curvy/ui/tools/tool.h"

#include <blend2d/blend2d.h>
#include <newui/cursor.h>
#include <newui/geometry.h>

#include <string>

namespace curvy {

    // Selects the camera, makes it the active one and says its name.
    void chooseCamera(const ToolContext& context, const NodeRef& camera);

    // EX-25: a press on a camera's frame and the drag after it, for the Select tool in Object mode. The edge or the name pans (Shift keeps to
    // 45-degree steps; it snaps as the snap settings say, Ctrl: not at all), a corner zooms about the centre and the knob turns (Shift: to
    // multiples of 15 degrees). A finished drag is one undo step.
    // @reflect ignore=true
    class CameraDrag {
    public:
        explicit CameraDrag(const ToolContext& context);

        // From press() to release() or cancel(), whether it has moved or not.
        bool pressed() const { return phase_ != Phase::None; }
        bool dragging() const { return phase_ == Phase::Dragging; }

        void press(const NodeRef& camera, CameraPart part, const ToolEvent& event);
        void move(const ToolEvent& event);
        void release(const ToolEvent& event);
        // Puts back what was dragged.
        void cancel();

        static newui::CursorKind cursorFor(CameraPart part);
        newui::CursorKind cursor() const { return cursorFor(part_); }
        std::string readout() const;
        void paint(BLContext& ctx) const;

    private:
        enum class Phase { None, Pressed, Dragging };

        void begin(const ToolEvent& event);
        void update(const ToolEvent& event);
        BLPoint pannedCentre(const ToolEvent& event);

        ToolContext context_;
        CameraSession session_;
        Snapper snapper_;
        SnapResult lastSnap_;
        Phase phase_ = Phase::None;
        NodeRef camera_;
        CameraPart part_ = CameraPart::None;
        BLPoint pressAt_;
        newui::Point pressView_;
        newui::Point pointer_;
        BLPoint turnedFrom_;    // the pointer at the last update of a turn, which may go round more than once
        double turned_ = 0.0;   // degrees since the press
    };

}
