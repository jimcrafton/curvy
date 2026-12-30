#pragma once

#include "curvy/document/snapper.h"

#include <blend2d/blend2d.h>

namespace curvy {

    // What a tool shows where its point snapped: the mark and lines (Snapper::paintMarker) and a label that says onto what, above the point.
    // `origin` is where the document's (0, 0) is, in pixels.
    void paintSnap(BLContext& ctx, const SnapResult& snap, const BLPoint& origin, double zoom);

}
