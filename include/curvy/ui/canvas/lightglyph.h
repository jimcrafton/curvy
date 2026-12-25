#pragma once

#include <blend2d/blend2d.h>
#include <newui/color.h>

// How a light is shown in the editor, for the canvas and Camera view: a small sun of the same size at every zoom.
namespace curvy::lightglyph {

    // Pixels from its middle that pick it.
    inline constexpr double kReach = 11.0;

    void paint(BLContext& ctx, const BLPoint& at, const newui::Color& colour, bool selected);

}
