#pragma once

#include <blend2d/blend2d.h>
#include <newui/geometry.h>

#include <cstdint>

namespace curvy {

    // One press, drag step or release as the pen or mouse made it, in the canvas's own pixels and in document units.
    // @reflect ignore=true
    struct ToolEvent {
        newui::Point view;
        BLPoint document;
        std::uint32_t buttons = 0;
        std::uint32_t keys = 0;     // newui key modifier mask (kmShift, kmCtrl, kmAlt)
        bool secondary = false;     // the right mouse button or the pen's barrel button
        bool pen = false;
        float pressure = 1.0f;      // the pen's pressure 0..1 while it touches; 1 for a mouse or a pen that reports none
        bool hasPressure = false;   // the pen really reported pressure
        bool hasTilt = false;
        bool eraser = false;        // the pen's eraser end
        bool barrel = false;        // the barrel button is held
        float tiltX = 0.0f;         // degrees, -90..90
        float tiltY = 0.0f;
        float twist = 0.0f;         // degrees, 0..359
        double time = 0.0;          // seconds on the QueryPerformanceCounter clock when the sample was taken
    };

    // @reflect ignore=true
    struct ToolKeyEvent {
        std::uint32_t vk = 0;
        std::uint32_t mask = 0;
    };

}
