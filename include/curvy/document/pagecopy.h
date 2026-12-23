#pragma once

#include "curvy/document/artboardnode.h"
#include "curvy/document/artworkpainter.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <memory>
#include <vector>

namespace curvy {

    class SketchDocument;

    // The renderer the page draws with in `root` (a document's root network): the image node shown on purpose, else the root render node;
    // invalidNodeId when there is none.
    jitnodes::NodeId rendererOf(const jitnodes::Network& root);
    // The geometry the page draws in `root` at its current time: a geometry node shown on purpose (Display Node on a layer) as it is,
    // otherwise what is wired into the renderer. Cooks `root`; null when there is nothing or the cook fails.
    jitnodes::GeometryHandle pageGeometryOf(jitnodes::Network& root);
    // Tells every render node of `root` its artboards, which one is active (invalidNodeId: the first) and the active camera (invalidNodeId: none).
    void pushSheets(jitnodes::Network& root, jitnodes::NodeId active, jitnodes::NodeId camera);

    // What the page draws at one frame: the cooked geometry (in document points, as ArtworkPainter paints it), the effects of the objects and
    // the artboards as they are at that frame.
    // @reflect ignore=true
    struct CookedPage {
        jitnodes::GeometryHandle geometry;   // null when the page draws nothing
        ArtworkPainter::EffectMap effects;
        Artboard artboard;                   // the active one
        std::vector<Artboard> artboards;     // all of them in page order, at least one
        long long frame = 0;
    };

    // A copy of a document's graph, cooked at any frame without touching the document or its playhead: how a writer or a render gets the page
    // as drawn at a frame (docs/io-plan.md IO-4b). The copy is made from a snapshot of the graph (node clones, no file text parsed, so no
    // asset definition is registered): make it where the document is held still, on its own thread or with the document locked
    // (SketchDocument::runLocked). The copy is then used on one thread at a time, any thread.
    // @reflect ignore=true
    class PageCopy {
    public:
        explicit PageCopy(const SketchDocument& document);
        PageCopy(const PageCopy&) = delete;
        PageCopy& operator=(const PageCopy&) = delete;

        // The page at `frame` (at the document's frame rate). The copy's nodes then hold their values at that frame (Node::getFloat,
        // SubnetNode::objectMatrix), for a writer that reads the objects as well.
        CookedPage cookAt(long long frame);

        jitnodes::Network& network() { return *network_; }
        double frameRate() const { return network_->fps(); }

    private:
        std::unique_ptr<jitnodes::Network> network_;
        jitnodes::NodeId artboard_ = jitnodes::invalidNodeId;
    };

    // The copy of a document's graph PageCopy and RenderJob cook: the same nodes, wiring, animation layers, frame rate, active artboard and active camera.
    std::unique_ptr<jitnodes::Network> copyGraphOf(const SketchDocument& document);

}
