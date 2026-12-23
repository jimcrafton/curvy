#pragma once

#include "curvy/document/noderef.h"

#include <blend2d/blend2d.h>

#include <array>
#include <cstdint>
#include <string>

namespace curvy {

    // A camera's frame on the canvas, in view pixels: a rectangle turned by `angle` about its top left corner, with the camera's name above
    // that corner. `lift` moves the name up where it would cover another.
    // @reflect ignore=true
    struct CameraFrame {
        NodeRef camera;
        BLPoint corner = BLPoint(0.0, 0.0);
        double angle = 0.0;   // radians, clockwise
        double width = 0.0;
        double height = 0.0;
        std::string name;
        double nameWidth = 0.0;
        double lift = 0.0;
    };

    // @reflect ignore=true
    enum class CameraPart { None, Edge, Name, Zoom, Turn };

    // How a camera's frame is laid out, hit and painted (docs/mockups/camera.html).
    namespace cameraframe {

        constexpr double kNameHeight = 16.0;

        // `corners` as SketchDocument::cameraFrame gives them, in view pixels.
        CameraFrame place(const NodeRef& camera, const std::array<BLPoint, 4>& corners, const std::string& name);
        // The edge or the name under `at` and, with `handles`, the corner squares (Zoom) and the knob (Turn) before them.
        CameraPart partAt(const CameraFrame& frame, const BLPoint& at, bool handles);
        // Where the knob is, in view pixels.
        BLPoint knob(const CameraFrame& frame);
        // The outline, the mark for up and the name in `tone` (0xRRGGBB); a selected one is drawn wider.
        void paint(BLContext& ctx, const CameraFrame& frame, std::uint32_t tone, bool selected);
        void paintHandles(BLContext& ctx, const CameraFrame& frame, std::uint32_t tone);
        // Dims `client` outside the frame.
        void paintOutside(BLContext& ctx, const CameraFrame& frame, const BLRect& client);

    }

}
