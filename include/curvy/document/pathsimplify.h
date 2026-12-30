#pragma once

#include "curvy/document/pathpoints.h"

#include <jitnodes/core/matrix2d.h>

#include <cstddef>
#include <set>

namespace curvy {

    // @reflect ignore=true
    struct SimplifyOptions {
        double tolerance = 1.0;      // how far the curve may move, measured in `space`
        double cornerAngle = 30.0;   // an anchor where the path turns by more degrees than this is a corner, which stays
        jitnodes::Matrix2D space;    // from the path's space to where the tolerance is measured
    };

    // Takes out anchors while the curve stays within the tolerance: the segments on both sides of what goes are fitted again as one. Only
    // `anchors` (numbers) may go, or any for an empty set; the ends of an open contour, the first anchor of a closed one and the corners stay.
    PathPoints simplified(const PathPoints& points, const std::set<std::size_t>& anchors, const SimplifyOptions& options);

    // A smooth curve through the same anchors: `anchors`, or all for an empty set, become smooth, their handles made anew.
    PathPoints smoothed(const PathPoints& points, const std::set<std::size_t>& anchors);

}
