#pragma once

// Paths as readers build them (BLPath) turned into the geometry a path object holds.

#include <jitnodes/geo/geometry.h>

#include <blend2d/blend2d.h>

#include <string>
#include <vector>

namespace curvy {

    // A subpath as curvy stores it: a polyline's points, or with `cubic` Bezier points in the order anchor, out handle, in handle, anchor
    // ... (3n+1 points open, 3n closed: the last segment ends at the first anchor).
    // @reflect ignore=true
    struct Subpath {
        std::vector<BLPoint> points;
        bool closed = false;
        bool cubic = false;
    };

    // The subpaths of `path`: a subpath of straight lines only stays a polyline, any curve makes it cubic (lines become straight cubic
    // segments, quadratic curves are raised to cubics). A closed subpath that comes back to its start drops the repeated point; a subpath
    // of a single point is left out.
    std::vector<Subpath> subpathsOf(const BLPath& path);

    // One shape (`key`) holding every subpath, so the inner ones cut holes.
    jitnodes::GeometryHandle geometryOf(const std::vector<Subpath>& subpaths, const std::string& key);

}
