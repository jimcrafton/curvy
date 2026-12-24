#pragma once

#include "curvy/document/noderef.h"

#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    class SketchDocument;

    // A layer or group as a camera's plane (docs/artboards-plan.md EX-26), at the document's current time.
    // @reflect ignore=true
    struct DepthPlane {
        NodeRef node;
        std::string label;
        int level = 0;              // 0 for a layer, 1 for a group in one, and so on
        double depth = 0.0;         // its own, in points
        double total = 0.0;         // with those of the objects around it: how far it is behind the artboard
        std::uint32_t colour = 0;   // 0xRRGGBB, as its timeline row
    };

    // Every layer and group, the top layer first and each group after what it is in.
    std::vector<DepthPlane> depthPlanes(SketchDocument& document);

}
