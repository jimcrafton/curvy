#include "curvy/document/objectnode.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/imagechain.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/graph/instanceNode.h>
#include <jitnodes/graph/network.h>

#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace curvy {

    std::string objectLabel(const jitnodes::Node& node) {
        const std::optional<std::string> label = node.tagValue(labelTagKey);
        if (label.has_value() && !label->empty()) {
            return *label;
        }
        if (const ObjectNode* shape = objecttree::asShapeObject(node)) {
            for (const jitnodes::NodeId id : shape->network().nodeIds()) {
                if (const auto* instance = dynamic_cast<const jitnodes::InstanceNode*>(&shape->network().node(id))) {
                    const auto [network, definition] = instance->definition();
                    return network != nullptr ? objectLabel(network->node(definition)) : node.name();
                }
            }
        }
        return node.name();
    }

    std::string trimmedLabel(const std::string& label) {
        const std::size_t first = label.find_first_not_of(" \t");
        const std::string text = first == std::string::npos ? std::string() : label.substr(first, label.find_last_not_of(" \t") - first + 1);
        if (text.empty()) {
            throw std::runtime_error("a name cannot be empty");
        }
        return text;
    }

    std::string identifierOf(const std::string& label) {
        std::string name;
        bool gap = false;
        for (const char c : label) {
            const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            if (!word) {
                gap = true;
                continue;
            }
            if (gap && !name.empty()) {
                name += '_';
            }
            gap = false;
            name += c;
        }
        if (name.empty()) {
            return "object";
        }
        if (name[0] >= '0' && name[0] <= '9') {
            name.insert(name.begin(), '_');
        }
        return name;
    }

    using jitnodes::NodeId;

    ObjectNode::ObjectNode() : SubnetNode(objectNodeType, 0) {
        declareFloat("locked", 0.0f);
        declareFloat("opacity", 1.0f);
        declareFloat("blend", 0.0f);
        tagParam("opacity", "unit:0.01");
        tagParam("opacity", "min:0");
        tagParam("opacity", "max:1");
        tagParam("opacity", "combine:multiply");
        tagParam("locked", "combine:override");
        tagParam("blend", "min:0");
        tagParam("blend", "max:" + std::to_string(blendmodes::names().size() - 1));
        tagParam("blend", "choices:" + blendmodes::choicesText());
        declareFloat("depth", 0.0f);
        tagParam("depth", "quantity:length");
        declareFloat("brightness", 0.0f);
        tagParam("brightness", "unit:0.01");
        tagParam("brightness", "min:-10");
        tagParam("brightness", "max:10");
        repair();
    }

    jitnodes::GeometryHandle ObjectNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) {
        const jitnodes::GeometryHandle result = SubnetNode::cook(context, inputs);
        const float depth = getFloat("depth"), brightness = getFloat("brightness");
        if ((depth == 0.0f && brightness == 0.0f) || result == nullptr || result->pointCount() == 0) {
            return result;
        }
        auto placed = std::make_shared<jitnodes::Geometry>(*result);
        const auto addTo = [&](const char* name, float value) {
            if (value == 0.0f) {
                return;
            }
            float* values = placed->pointAttrib(name).data();
            for (std::size_t i = 0; i < placed->pointCount(); ++i) {
                values[i] += value;
            }
        };
        addTo(planeDepthAttrib, depth);
        addTo(planeBrightnessAttrib, brightness);
        return placed;
    }

    NodeId ObjectNode::findByTag(const char* tag, int& count) const {
        NodeId found = jitnodes::invalidNodeId;
        count = 0;
        for (const NodeId id : network().nodeIds()) {
            if (network().node(id).hasTag(tag)) {
                if (count == 0) {
                    found = id;
                }
                ++count;
            }
        }
        return found;
    }

    NodeId ObjectNode::mergeId() const {
        const NodeId shown = network().displayNode();
        if (network().hasNode(shown) && network().node(shown).hasTag(objectMergeTag)) {
            return shown;   // a sound object shows its merge; the scan below walks every item in it, on every add (DG-42)
        }
        int count = 0;
        return findByTag(objectMergeTag, count);
    }

    std::string ObjectNode::validate() const {
        int merges = 0;
        const NodeId merge = findByTag(objectMergeTag, merges);
        if (hasTag(shapeTag)) {
            if (merges != 0) {
                return "the shape object has a merge";
            }
            if (!network().hasNode(network().displayNode())) {
                return "the shape object shows none of its nodes";
            }
            return {};
        }
        if (merges != 1) {
            return merges == 0 ? "the object has no merge" : "the object has more than one merge";
        }
        if (network().displayNode() != merge) {
            return "the merge is not the display node";
        }
        return {};
    }

    bool ObjectNode::repair() {
        if (validate().empty()) {
            return false;
        }
        jitnodes::Network& net = network();
        int count = 0;
        NodeId merge = findByTag(objectMergeTag, count);
        if (hasTag(shapeTag)) {
            for (; merge != jitnodes::invalidNodeId; merge = findByTag(objectMergeTag, count)) {
                const std::vector<NodeId> inputs = objecttree::mergeInputs(net, merge);
                if (net.displayNode() == merge || !net.hasNode(net.displayNode())) {
                    net.setDisplayNode(inputs.empty() ? jitnodes::invalidNodeId : inputs.front());
                }
                net.removeNode(merge);
            }
            if (!net.hasNode(net.displayNode())) {
                for (const NodeId id : net.nodeIds()) {
                    if (net.consumersOf(id).empty()) {
                        net.setDisplayNode(id);
                    }
                }
            }
            return true;
        }
        if (merge == jitnodes::invalidNodeId) {
            merge = net.addNode("merge", "merge");
            net.node(merge).addTag(objectMergeTag);
        }
        net.setDisplayNode(merge);
        return true;
    }

    ObjectNode* objecttree::objectAt(jitnodes::Network& network, NodeId id) {
        return network.hasNode(id) ? dynamic_cast<ObjectNode*>(&network.node(id)) : nullptr;
    }

    ObjectNode* objecttree::asContainer(jitnodes::Node& node) {
        auto* object = dynamic_cast<ObjectNode*>(&node);
        return object != nullptr && !object->isShape() ? object : nullptr;
    }

    const ObjectNode* objecttree::asContainer(const jitnodes::Node& node) {
        const auto* object = dynamic_cast<const ObjectNode*>(&node);
        return object != nullptr && !object->isShape() ? object : nullptr;
    }

    const ObjectNode* objecttree::asShapeObject(const jitnodes::Node& node) {
        const auto* object = dynamic_cast<const ObjectNode*>(&node);
        return object != nullptr && object->isShape() ? object : nullptr;
    }

    std::vector<NodeId> objecttree::mergeInputs(const jitnodes::Network& network, NodeId merge) {
        std::vector<NodeId> inputs;
        const int count = network.node(merge).inputCount();
        for (int i = 0; i < count; ++i) {
            const NodeId from = network.inputOf(merge, i);
            if (from != jitnodes::invalidNodeId) {
                inputs.push_back(from);
            }
        }
        return inputs;
    }

    void objecttree::setMergeInputs(jitnodes::Network& network, NodeId merge, const std::vector<NodeId>& order) {
        // The leading inputs already in place stay: appending one input rewires one slot, not all of them.
        const int count = network.node(merge).inputCount();
        std::size_t keep = 0;
        while (keep < order.size() && int(keep) < count && network.inputOf(merge, int(keep)) == order[keep]) {
            ++keep;
        }
        for (int i = network.node(merge).inputCount() - 1; i >= int(keep); --i) {
            if (network.inputOf(merge, i) != jitnodes::invalidNodeId) {
                network.disconnect(merge, i);
            }
        }
        for (std::size_t i = keep; i < order.size(); ++i) {
            network.connect(order[i], merge, int(i));
        }
    }

    NodeId objecttree::rootMergeOf(const jitnodes::Network& network) {
        for (const NodeId id : network.nodeIds()) {
            if (network.node(id).hasTag(rootMergeTag)) {
                return id;
            }
        }
        return jitnodes::invalidNodeId;
    }

    NodeId objecttree::rootRenderOf(const jitnodes::Network& network) {
        for (const NodeId id : network.nodeIds()) {
            if (network.node(id).hasTag(rootRenderTag)) {
                return id;
            }
        }
        return jitnodes::invalidNodeId;
    }

    NodeId objecttree::ensureRootMerge(jitnodes::Network& network) {
        NodeId merge = rootMergeOf(network);
        if (merge == jitnodes::invalidNodeId) {
            merge = network.addNode("merge", "layers");
            network.node(merge).addTag(rootMergeTag);
        }
        if (rootRenderOf(network) == jitnodes::invalidNodeId) {
            const NodeId render = network.addNode(renderNodeType, network.uniqueName("render"));
            network.node(render).addTag(rootRenderTag);
            network.connect(merge, render);
            network.setDisplayNode(render);
            imagechain::setDisplay(network, render);
        }
        return merge;
    }

    NodeId objecttree::makeObject(jitnodes::Network& network, const char* role, const std::string& name) {
        const std::string fallback = std::string(role) == layerTag ? "Layer1" : "Group1";
        const NodeId id = network.addNode(objectNodeType, network.uniqueName(name.empty() ? fallback : name));
        network.node(id).addTag(role);
        return id;
    }

    NodeId objecttree::addObject(jitnodes::Network& network, NodeId merge, const char* role, const std::string& name) {
        const NodeId id = makeObject(network, role, name);
        std::vector<NodeId> order = mergeInputs(network, merge);
        order.push_back(id);
        setMergeInputs(network, merge, order);
        return id;
    }

    void objecttree::makeShape(ObjectNode& object) {
        const NodeId merge = object.mergeId();
        if (merge != jitnodes::invalidNodeId && mergeInputs(object.network(), merge).size() > 1) {
            throw std::runtime_error("a shape object holds one chain; '" + object.name() + "' holds more");
        }
        object.addTag(shapeTag);
        object.repair();
    }

    ObjectNode& objecttree::makeShapeObject(jitnodes::Network& network, const std::string& name) {
        const NodeId id = network.addNode(objectNodeType, network.uniqueName(name.empty() ? std::string("shape") : name));
        ObjectNode& shape = *objectAt(network, id);
        shape.addTag(shapeTag);
        shape.repair();   // its merge goes
        return shape;
    }

    ObjectNode& objecttree::addShapeObject(jitnodes::Network& network, NodeId merge, const std::string& name) {
        ObjectNode& shape = makeShapeObject(network, name);
        const NodeId id = shape.id();
        std::vector<NodeId> order = mergeInputs(network, merge);
        order.push_back(id);
        setMergeInputs(network, merge, order);
        return shape;
    }

    std::string objecttree::geometryNameOf(const ObjectNode& shape) {
        return shape.name() + "_geo";
    }

    NodeId objecttree::addCircle(jitnodes::Network& outer, NodeId merge, float cx, float cy, float radius, const newui::Color& fill) {
        ObjectNode& shape = addShapeObject(outer, merge, "circle");
        jitnodes::Network& network = shape.network();
        const NodeId circle = network.addNode("circle", geometryNameOf(shape));
        jitnodes::Node& circleNode = network.node(circle);
        circleNode.setFloat("count", 96.0f);
        circleNode.setFloat("cx", cx);
        circleNode.setFloat("cy", cy);
        circleNode.setFloat("radius", radius);
        const NodeId look = network.addNode(fillNodeType, "fill");
        jitnodes::Node& lookNode = network.node(look);
        lookNode.setFloat("r", fill.r);
        lookNode.setFloat("g", fill.g);
        lookNode.setFloat("b", fill.b);
        lookNode.setFloat("alpha", fill.a);
        network.connect(circle, look);
        network.setDisplayNode(look);
        return shape.id();
    }

    void registerObjectNodes() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "A layer, group or shape object: a subnet with its own transform";
            info.author = "curvy";
            jitnodes::NodeRegistry::instance().registerType(objectNodeType, [] { return std::make_unique<ObjectNode>(); }, std::move(info));
        });
    }

}
