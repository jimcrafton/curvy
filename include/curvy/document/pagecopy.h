#pragma once

#include "curvy/document/artworkpainter.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <memory>

namespace curvy {

    class SketchDocument;

    // The renderer the page draws with in `root` (a document's root network): the image node shown on purpose, else the root render node;
    // invalidNodeId when there is none.
    jitnodes::NodeId rendererOf(const jitnodes::Network& root);
    // The geometry the page draws in `root` at its current time: a geometry node shown on purpose (Display Node on a layer) as it is,
    // otherwise what is wired into the renderer. Cooks `root`; null when there is nothing or the cook fails.
    jitnodes::GeometryHandle pageGeometryOf(jitnodes::Network& root);

    // What the page draws at one frame: the cooked geometry (in page points, as ArtworkPainter paints it) and the effects of the objects.
    // @reflect ignore=true
    struct CookedPage {
        jitnodes::GeometryHandle geometry;   // null when the page draws nothing
        ArtworkPainter::EffectMap effects;
        double pageWidth = 0.0;
        double pageHeight = 0.0;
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
        double pageWidth_ = 0.0;
        double pageHeight_ = 0.0;
    };

    // The copy of a document's graph PageCopy and RenderJob cook: the same nodes, wiring, animation layers and frame rate.
    std::unique_ptr<jitnodes::Network> copyGraphOf(const SketchDocument& document);

}
