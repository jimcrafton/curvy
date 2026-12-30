#pragma once

#include "curvy/document/pathediting.h"

#include <blend2d/blend2d.h>

#include <set>
#include <utility>
#include <vector>

namespace curvy {

    class CanvasView;

    // How Direct Select and the Pen draw the points of a path over the canvas: corners as squares, smooth and symmetric anchors as circles, a
    // live shape's hollow, handles as dots on a line. Positions are in the canvas's pixels unless said otherwise.
    namespace pathoverlay {

        // The outline of `shape`, these handles, and its anchors, those of `selected` filled.
        void paint(BLContext& ctx, const CanvasView& canvas, const PathShape& shape, const std::vector<std::pair<PathPoints::Place, bool>>& handles,
                   const std::set<std::size_t>* selected);
        void paintHandle(BLContext& ctx, const BLPoint& anchor, const BLPoint& end, bool stored = true);
        void paintAnchor(BLContext& ctx, const BLPoint& at, PointType type, bool selected, bool stored = true);
        // A path as an edit would leave it, over the one that is there: its outline and anchors in the highlight colour.
        void paintPreview(BLContext& ctx, const CanvasView& canvas, const PathShape& shape);
        // The ring round an anchor a click closes, joins or draws on from.
        void paintRing(BLContext& ctx, const BLPoint& at);

    }

}
