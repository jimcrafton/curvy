#pragma once

#include <blend2d/blend2d.h>

#include <vector>

namespace curvy {

    // Turns a hand drawn polyline into a few cubic Beziers. Plain geometry, no document or view, so the freehand tool, tests and scripts share it.
    // @reflect ignore=true
    class CurveFit {
    public:
        // One anchor with its two handles (absolute positions). An anchor without handles is a corner.
        struct Anchor {
            BLPoint point;
            BLPoint in;       // toward the previous anchor
            BLPoint out;      // toward the next anchor
            bool hasIn = false;
            bool hasOut = false;
        };

        // Schneider's "automatically fitting digitized curves": as few segments as keep the curve within `tolerance` of every sample, smooth
        // joins except at sharp corners (turns over about 60 degrees), where the line is cut and each side fitted separately. Repeated samples
        // are dropped; fewer than three distinct points give what there is.
        static std::vector<Anchor> fit(const std::vector<BLPoint>& points, double tolerance);

        // Each pass replaces every point but the two ends with (previous + 2 * itself + next) / 4.
        static std::vector<BLPoint> smooth(const std::vector<BLPoint>& points, int passes);

        // The anchors as control points in SVG order (anchor, out handle, in handle, anchor, ...): 3n+1 points for n+1 anchors, a missing handle
        // sits on its anchor.
        static std::vector<BLPoint> controlPoints(const std::vector<Anchor>& anchors);
    };

}
