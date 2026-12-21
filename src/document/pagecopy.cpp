#include "curvy/document/pagecopy.h"

#include "curvy/document/objectnode.h"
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

    std::unique_ptr<jitnodes::Network> copyGraphOf(const SketchDocument& document) {
        auto copy = std::make_unique<jitnodes::Network>(1);
        const jitnodes::GraphSnapshot snapshot = jitnodes::snapshotNetwork(document.network());
        jitnodes::restoreSnapshot(*copy, snapshot);
        copy->setFps(document.frameRate());
        return copy;
    }

    PageCopy::PageCopy(const SketchDocument& document)
        : network_(copyGraphOf(document)), pageWidth_(document.pageWidth()), pageHeight_(document.pageHeight()) {}

    CookedPage PageCopy::cookAt(long long frame) {
        const double fps = network_->fps() > 0.0 ? network_->fps() : 24.0;
        network_->setTime(double(frame) / fps);
        CookedPage page;
        page.frame = frame;
        page.pageWidth = pageWidth_;
        page.pageHeight = pageHeight_;
        page.geometry = pageGeometryOf(*network_);
        page.effects = ArtworkPainter::effectsOf(*network_);
        return page;
    }

}
