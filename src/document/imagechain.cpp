#include "curvy/document/imagechain.h"

#include "curvy/document/artboardnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/graph/imageNode.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace curvy {

    using jitnodes::invalidNodeId;
    using jitnodes::Network;
    using jitnodes::NodeId;

    namespace {

        constexpr float kStep = 200.0f;

        void connectOutputs(Network& root, NodeId from, NodeId to) {
            const std::vector<NodeId> consumers = root.consumersOf(from);
            for (const NodeId id : consumers) {
                if (root.node(id).typeName() == imageOutNodeType) {
                    root.connect(to, id, 0);
                }
            }
        }

    }

    bool imagechain::isEffect(const Network& root, NodeId id) {
        return id != invalidNodeId && root.hasNode(id) && dynamic_cast<const jitnodes::ImageNode*>(&root.node(id)) != nullptr;
    }

    NodeId imagechain::displayOf(const Network& root) {
        const NodeId display = root.imageDisplayNode();
        return display != invalidNodeId ? display : objecttree::rootRenderOf(root);
    }

    ImageChain imagechain::of(const Network& root) {
        ImageChain chain;
        chain.render = objecttree::rootRenderOf(root);
        NodeId at = displayOf(root);
        while (at != chain.render && isEffect(root, at)) {
            chain.effects.push_back(at);
            at = root.inputOf(at, 0);
        }
        chain.joined = at != invalidNodeId && at == chain.render;
        std::reverse(chain.effects.begin(), chain.effects.end());
        return chain;
    }

    void imagechain::setDisplay(Network& root, NodeId id) {
        if (!isEffect(root, id) && (id == invalidNodeId || id != objecttree::rootRenderOf(root))) {
            throw std::runtime_error("only the document's render node or an image node can be the image display node");
        }
        if (const NodeId old = root.imageDisplayNode(); old != invalidNodeId && old != id) {
            root.node(old).removeTag(imageDisplayTag);
        }
        if (root.imageDisplayNode() != id) {
            root.setImageDisplayNode(id);
        }
        root.node(id).addTag(imageDisplayTag);
    }

    NodeId imagechain::append(Network& root, const std::string& type, const std::string& label) {
        const NodeId last = displayOf(root);
        if (last == invalidNodeId) {
            throw std::runtime_error("the document has no render node to take a picture from");
        }
        const NodeId id = root.addNode(type, root.uniqueName(identifierOf(label)));
        if (!isEffect(root, id)) {
            root.removeNode(id);
            throw std::runtime_error(type + " is not an image node");
        }
        artboards::setLabel(root, id, label);
        if (const jitnodes::Node& before = root.node(last); before.hasPosition()) {
            root.node(id).setPosition(before.posX() + kStep, before.posY());
        }
        connectOutputs(root, last, id);
        root.connect(last, id, 0);
        setDisplay(root, id);
        return id;
    }

    void imagechain::move(Network& root, NodeId id, std::size_t index) {
        const ImageChain chain = of(root);
        std::vector<NodeId> order = chain.effects;
        const auto at = std::find(order.begin(), order.end(), id);
        if (at == order.end() || index >= order.size()) {
            throw std::runtime_error("no such effect");
        }
        order.erase(at);
        order.insert(order.begin() + std::ptrdiff_t(index), id);
        if (order == chain.effects) {
            return;
        }

        std::vector<std::pair<float, float>> places;
        for (const NodeId each : chain.effects) {
            if (root.node(each).hasPosition()) {
                places.emplace_back(root.node(each).posX(), root.node(each).posY());
            }
        }
        const NodeId source = root.inputOf(chain.effects.front(), 0);
        for (const NodeId each : order) {
            if (root.inputOf(each, 0) != invalidNodeId) {
                root.disconnect(each, 0);
            }
        }
        NodeId from = source;
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (from != invalidNodeId) {
                root.connect(from, order[i], 0);
            }
            from = order[i];
            if (places.size() == order.size()) {
                root.node(from).setPosition(places[i].first, places[i].second);
            }
        }
        connectOutputs(root, chain.effects.back(), order.back());
        setDisplay(root, order.back());
    }

    void imagechain::splice(Network& root, NodeId id) {
        const NodeId source = root.inputOf(id, 0);
        std::vector<NodeId> consumers = root.consumersOf(id);
        std::sort(consumers.begin(), consumers.end());
        consumers.erase(std::unique(consumers.begin(), consumers.end()), consumers.end());
        for (const NodeId consumer : consumers) {
            for (int i = 0; i < root.node(consumer).inputCount(); ++i) {
                if (root.inputOf(consumer, i) != id) {
                    continue;
                }
                if (source != invalidNodeId) {
                    root.connect(source, consumer, i);
                } else {
                    root.disconnect(consumer, i);
                }
            }
        }
        if (root.imageDisplayNode() == id) {
            const NodeId render = objecttree::rootRenderOf(root);
            if (const NodeId next = isEffect(root, source) ? source : render; next != invalidNodeId) {
                setDisplay(root, next);
            }
        }
    }

    std::vector<double> imagechain::stateOf(Network& root) {
        const ImageChain chain = of(root);
        std::vector<double> state = {chain.joined ? 1.0 : 0.0};
        for (const NodeId id : chain.effects) {
            const jitnodes::Node& node = root.node(id);
            state.push_back(double(id));
            state.push_back(double(node.revision()));
            if (node.dependsOnPlayhead() && !node.bypassed()) {
                state.push_back(root.time());
                state.push_back(root.fps());
            }
            for (const std::string& name : node.floatNames()) {
                state.push_back(double(root.paramValue(id, name)));
            }
        }
        return state;
    }

    jitnodes::ImageHandle imagechain::apply(Network& root, const jitnodes::ImageHandle& picture) {
        const ImageChain chain = of(root);
        jitnodes::ImageHandle result = picture;
        if (!chain.joined) {
            return result;
        }
        const jitnodes::ImageCook cook{root.time(), root.pool(), root.fps()};
        for (const NodeId id : chain.effects) {
            for (const std::string& name : root.node(id).floatNames()) {
                root.paramValue(id, name);
            }
            result = dynamic_cast<const jitnodes::ImageNode&>(root.node(id)).apply(result, cook);
        }
        return result;
    }

}
