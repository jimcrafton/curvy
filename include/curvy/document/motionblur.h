#pragma once

#include "curvy/document/cameranode.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/renderer.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace curvy {

    // Motion blur (docs/image-effects-plan.md EX-33): a camera's picture drawn at several times while its shutter is open, averaged in
    // linear light.
    namespace motionblur {

        // Which picture: what the render node `render` draws of `camera` in width x height pixels.
        // @reflect ignore=true
        struct Shot {
            jitnodes::NodeId render = jitnodes::invalidNodeId;
            jitnodes::NodeId camera = jitnodes::invalidNodeId;
            int width = 0;
            int height = 0;
            std::uint32_t isolated = 0;
            RenderPixels pixels = RenderPixels::Bits8;
            bool displayed = false;   // the geometry the page shows (pageGeometryOf) instead of what is wired into the render node
        };

        // @reflect ignore=true
        struct Exposure {
            jitnodes::ImageHandle picture;   // null when it was stopped
            int drawn = 0;                   // how many times the scene was drawn
        };

        // Called before each sample with the samples done and their number; false stops.
        typedef std::function<bool(int done, int total)> Progress;

        // The samples' times around `time`: the middles of `samples` equal parts of the time the shutter is open.
        std::vector<double> timesOf(const CameraShutter& shutter, double time, double fps);

        // The picture of `root`'s current time. A sample at which the artwork, the camera, the objects' opacity and blend and the highlight
        // boost are as at the sample before is not drawn again; when that goes for all of them the picture is the renderer's own, as without
        // motion blur. The lights of the picture are those of the middle sample. Moves the time of `root` while it works and puts it back, so
        // `root` is a copy of a document's graph (copyGraphOf), never the document's own. Throws what a cook or the renderer throws.
        Exposure expose(jitnodes::Network& root, const Shot& shot, const CameraShutter& shutter, const Progress& progress = {});

    }

}
