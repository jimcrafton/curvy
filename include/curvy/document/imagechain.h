#pragma once

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/renderer.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // On the root network's image display node (jitnodes Network::imageDisplayNode), which is what says it: the tag marks it for people and
    // scripts that look at the graph.
    inline const char* const imageDisplayTag = "document:image";

    // The chain of image nodes a document's picture goes through, read from the root network's wires every time: from the document's render node
    // to the image display node. Nothing of it is kept outside the graph.
    // @reflect ignore=true
    struct ImageChain {
        jitnodes::NodeId render = jitnodes::invalidNodeId;
        std::vector<jitnodes::NodeId> effects;   // the image nodes, first the one the render node feeds
        bool joined = false;                     // the wires lead from the render node to the image display node
        jitnodes::NodeId end() const { return effects.empty() ? render : effects.back(); }
    };

    namespace imagechain {
        bool isEffect(const jitnodes::Network& root, jitnodes::NodeId id);
        ImageChain of(const jitnodes::Network& root);
        // The network's image display node; the document's render node when none was set.
        jitnodes::NodeId displayOf(const jitnodes::Network& root);
        // Makes it `id` (the document's render node or an image node) and moves the tag. Throws std::runtime_error for another node.
        void setDisplay(jitnodes::Network& root, jitnodes::NodeId id);

        // Puts a new node of `type` at the end of the chain and makes it the image display node; the image outputs that took their picture from
        // the old end take it from the new one. Throws std::runtime_error when there is no render node or the type is no image node.
        jitnodes::NodeId append(jitnodes::Network& root, const std::string& type, const std::string& label);
        // Moves the effect to place `index` of the chain, wiring it again.
        void move(jitnodes::Network& root, jitnodes::NodeId id, std::size_t index);
        // Wires what `id` feeds to what feeds it, and hands on the image display when it is that. The node itself stays.
        void splice(jitnodes::Network& root, jitnodes::NodeId id);

        // Whatever the chain's result depends on besides the picture: its nodes, their state and their parameters now,
        // and the time when one of them reads it.
        std::vector<double> stateOf(jitnodes::Network& root);
        // `picture` sent through the chain, without touching what its nodes have cooked. The same picture when the chain is not joined.
        jitnodes::ImageHandle apply(jitnodes::Network& root, const jitnodes::ImageHandle& picture);
    }

}
