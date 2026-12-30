#include "curvy/ui/tools/snapmark.h"

#include "curvy/ui/tools/boxhandles.h"

namespace curvy {

    void paintSnap(BLContext& ctx, const SnapResult& snap, const BLPoint& origin, double zoom) {
        Snapper::paintMarker(ctx, snap, origin, zoom);
        // paintReadout keeps below and right of the place it is given: this puts the label above and right of the point.
        boxhandles::paintReadout(ctx, SnapResult::labelOf(snap.kind), BLPoint(origin.x + snap.point.x * zoom - 6.0, origin.y + snap.point.y * zoom - 44.0));
    }

}
