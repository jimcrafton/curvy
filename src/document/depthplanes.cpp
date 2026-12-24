#include "curvy/document/depthplanes.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/timelinerows.h"

namespace curvy {

    namespace {
        void addPlanes(SketchDocument& document, const NodeRef& parent, int level, double around, std::vector<DepthPlane>& planes) {
            const std::vector<NodeRef> children = document.childrenOf(parent);
            for (auto child = children.rbegin(); child != children.rend(); ++child) {
                const jitnodes::Node& node = document.node(*child);
                DepthPlane plane;
                plane.node = *child;
                plane.label = objectLabel(node);
                plane.level = level;
                plane.depth = double(document.networkOf(child->scope).paramValue(child->id, "depth"));
                plane.total = around + plane.depth;
                plane.colour = labelColourOf(node);
                const double total = plane.total;
                planes.push_back(std::move(plane));
                addPlanes(document, *child, level + 1, total, planes);
            }
        }
    }

    std::vector<DepthPlane> depthPlanes(SketchDocument& document) {
        std::vector<DepthPlane> planes;
        addPlanes(document, kNoNode, 0, 0.0, planes);
        return planes;
    }

}
