#pragma once

namespace curvy {

    // Which snaps are on. `enabled` is the master switch (the Trace ring's Snap slot); the others are the individual snaps (its option card).
    // A plain value so Settings can hold it and scripts can read it.
    // @reflect ignore=true
    struct SnapOptions {
        bool enabled = true;
        bool points = true;        // corners, edge midpoints and centres of trace shapes
        bool edges = true;         // the nearest point of a trace shape's edge
        bool crossings = true;     // where two trace shapes' edges cross
        bool guides = true;        // ruler guides
        bool artboards = true;     // the artboards' corners, midpoints, centres and edges, and lining up with them
        bool lineUp = true;        // lining up with the x or y of another shape's points
        bool perspective = true;   // the perspective rig: vanishing points, fan rays, horizon
        bool artwork = true;       // the artwork: anchors, midpoints, paths, boxes, baselines
        bool smartGuides = true;   // lining up with the artwork's anchors, corners and centres
        bool lockedArtwork = false;   // both also with what is locked
        bool grid = false;         // the grid's lines, gridSize points apart from the ruler origin on
        double gridSize = 10.0;
    };

}
