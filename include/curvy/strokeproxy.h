#pragma once

#include <blend2d/blend2d.h>

#include <vector>

namespace curvy {

    // The stand-in a brush tool paints on the canvas overlay while a stroke is being drawn, so the user sees roughly how it will look; the real
    // stroke replaces it when the pen is released. It is drawn straight with Blend2D, not through the document or a node: an outlined band (a dark
    // pass, then a slightly narrower light one) as wide as the brush reaches, each piece scaled by the pressure at its two ends, with the path
    // itself as a thin red line down the middle. Nothing is fitted, so what has been drawn never moves while the stroke grows.
    // @reflect ignore=true
    class StrokeProxy {
    public:
        // `viewPoints` are the samples in view pixels, `scales` one multiplier per point (pen pressure, or the nib scale an input asset produced;
        // empty means 1), `viewWidth` the band's width in view pixels at scale 1.
        static void paint(BLContext& ctx, const std::vector<BLPoint>& viewPoints, const std::vector<float>& scales, double viewWidth);

        // The band's width in document units for an oval nib: its mean diameter, between the thin and the long one, since the real stroke is
        // thick or thin with the nib's angle to the path and the proxy does not follow that.
        static double nibBandWidth(double nibWidth, double nibRoundnessPercent);
    };

}
