#include "curvy/ui/canvas/canvassnaps.h"

#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"

namespace curvy {

    void CanvasSnaps::refresh() {
        if (!held()) {
            look(canvas_.canEditArtwork() ? canvas_.artwork() : nullptr, canvas_.visibleRect(), settings_.snap.lockedArtwork);
        }
    }

}
