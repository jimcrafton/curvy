#include "curvy/document/pagecopy.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/serialize.h>

#include <cmath>

namespace curvy {

    jitnodes::NodeId rendererOf(const jitnodes::Network& root) {
        const jitnodes::NodeId display = root.displayNode();
        if (display != jitnodes::invalidNodeId && root.hasNode(display) && root.node(display).outputType() == jitnodes::PortType::image) {
            return display;
        }
        return objecttree::rootRenderOf(root);
    }

    jitnodes::GeometryHandle pageGeometryOf(jitnodes::Network& root) {
        jitnodes::NodeId source = root.displayNode();
        if (source == jitnodes::invalidNodeId || !root.hasNode(source) || root.node(source).outputType() != jitnodes::PortType::geometry) {
            const jitnodes::NodeId render = rendererOf(root);
            source = render != jitnodes::invalidNodeId ? root.inputOf(render, 0) : jitnodes::invalidNodeId;
        }
        if (source == jitnodes::invalidNodeId) {
            return nullptr;
        }
        try {
            return root.cook(source);
        } catch (const std::exception&) {
            return nullptr;
        }
    }

    void pushSheets(jitnodes::Network& root, jitnodes::NodeId active, jitnodes::NodeId camera) {
        const std::string name = artboards::isArtboard(root, active) ? root.node(active).name() : std::string();
        const std::string cameraName = cameras::isCamera(root, camera) ? root.node(camera).name() : std::string();
        std::vector<std::string> all;
        for (const jitnodes::NodeId id : artboards::idsOf(root)) {
            all.push_back(root.node(id).name());
        }
        for (const jitnodes::NodeId id : root.nodeIds()) {
            if (auto* render = dynamic_cast<RenderNode*>(&root.node(id))) {
                render->setSheets(name, all, cameraName);
            }
        }
    }

    std::unique_ptr<jitnodes::Network> copyGraphOf(const SketchDocument& document) {
        auto copy = std::make_unique<jitnodes::Network>(1);
        const jitnodes::GraphSnapshot snapshot = jitnodes::snapshotNetwork(document.network());
        jitnodes::restoreSnapshot(*copy, snapshot);
        copy->setFps(document.frameRate());
        pushSheets(*copy, document.activeArtboard().id, document.activeCamera().id);
        return copy;
    }

    PageCopy::PageCopy(const SketchDocument& document) : network_(copyGraphOf(document)), artboard_(document.activeArtboard().id) {}

    CookedPage PageCopy::cookAt(long long frame) {
        const double fps = network_->fps() > 0.0 ? network_->fps() : 24.0;
        network_->setTime(double(frame) / fps);
        CookedPage page;
        page.frame = frame;
        if (artboards::isArtboard(*network_, artboard_)) {
            page.artboard = artboards::read(*network_, artboard_);
        }
        for (const jitnodes::NodeId id : artboards::idsOf(*network_)) {
            page.artboards.push_back(artboards::read(*network_, id));
        }
        if (page.artboards.empty()) {
            page.artboards.push_back(page.artboard);
        }
        page.geometry = pageGeometryOf(*network_);
        page.effects = ArtworkPainter::effectsOf(*network_);
        return page;
    }

}
