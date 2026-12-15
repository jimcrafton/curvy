#include "curvy/document/objectnode.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <mutex>
#include <set>

namespace curvy {

    using jitnodes::NodeId;

    ObjectNode::ObjectNode() : SubnetNode(objectNodeType, 0) {
        declareFloat("locked", 0.0f);
        declareFloat("opacity", 1.0f);
        declareFloat("blend", 0.0f);
        tagParam("opacity", "unit:0.01");
        tagParam("opacity", "min:0");
        tagParam("opacity", "max:1");
        tagParam("blend", "min:0");
        tagParam("blend", "max:" + std::to_string(blendmodes::names().size() - 1));
        tagParam("blend", "choices:" + blendmodes::choicesText());
        repair();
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
        int count = 0;
        return findByTag(objectMergeTag, count);
    }

    std::string ObjectNode::validate() const {
        int xforms = 0;
        int merges = 0;
        findByTag(objectXformTag, xforms);
        const NodeId merge = findByTag(objectMergeTag, merges);
        if (xforms != 0) {
            return "the object still has a transform node of its own (from a file of version 3)";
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
        std::vector<std::string> notes;
        absorbOldXform(notes);
        jitnodes::Network& net = network();
        int count = 0;
        NodeId merge = findByTag(objectMergeTag, count);
        if (merge == jitnodes::invalidNodeId) {
            merge = net.addNode("merge", "merge");
            net.node(merge).addTag(objectMergeTag);
        }
        net.setDisplayNode(merge);
        return true;
    }

    namespace {

        // `parent.<name>` read from inside the object is the object's own `<name>` once the expression is on the object itself.
        std::string withoutParent(const std::string& text) {
            static const std::string prefix = "parent.";
            std::string out;
            std::size_t from = 0;
            while (true) {
                const std::size_t hit = text.find(prefix, from);
                if (hit == std::string::npos) {
                    out.append(text, from, std::string::npos);
                    return out;
                }
                const bool starts = hit == 0 || !(std::isalnum(static_cast<unsigned char>(text[hit - 1])) || text[hit - 1] == '_' || text[hit - 1] == '.');
                out.append(text, from, hit - from);
                if (!starts) {
                    out += prefix;
                }
                from = hit + prefix.size();
            }
        }

    }

    bool ObjectNode::absorbOldXform(std::vector<std::string>& notes) {
        jitnodes::Network& net = network();
        int count = 0;
        const NodeId xform = findByTag(objectXformTag, count);
        if (xform == jitnodes::invalidNodeId) {
            return false;
        }
        const jitnodes::Node& old = net.node(xform);
        const std::string oldName = old.name();
        if (!(objectMatrix() == jitnodes::Matrix2D())) {
            notes.push_back(name() + ": its own transform was replaced by the one of its old transform node");
        }
        for (const std::string& param : jitnodes::transformParamNames()) {
            clearAnimation(param);
            setFloat(param, old.baseFloat(param));
            setParamTags(param, old.userParamTags(param));
            if (!old.keyframes(param).empty()) {
                setKeyframes(param, old.keyframes(param));
            }
            const std::string& expression = old.expression(param);
            if (expression.empty()) {
                continue;
            }
            const std::set<std::string>& reads = old.referencedNodes();
            const bool onlyParent = std::all_of(reads.begin(), reads.end(), [](const std::string& n) { return n == "parent"; });
            if (!onlyParent) {
                try {
                    setFloat(param, net.paramValue(xform, param));
                } catch (const std::exception&) {
                    // the expression does not evaluate either: the stored value stays
                }
                notes.push_back(name() + "." + param + ": the expression '" + expression +
                                "' read nodes inside the object, which the object itself cannot; it was dropped and its value kept");
                continue;
            }
            setExpression(param, withoutParent(expression));
        }
        setTransformOffset(old.transformOffset());

        NodeId merge = findByTag(objectMergeTag, count);
        std::size_t rewritten = 0;
        for (const NodeId id : net.nodeIds()) {
            if (id == xform) {
                continue;
            }
            if (net.node(id).referencedNodes().count(oldName) != 0) {
                net.rewriteReferences(id, {{oldName, "parent"}});
                ++rewritten;
            }
            if (merge != jitnodes::invalidNodeId) {
                for (int input = 0; input < net.node(id).inputCount(); ++input) {
                    if (net.inputOf(id, input) == xform) {
                        net.connect(merge, id, input);
                    }
                }
            }
        }
        if (rewritten != 0) {
            notes.push_back(name() + ": " + std::to_string(rewritten) + " node(s) inside read '" + oldName + ".', now 'parent.'");
        }
        net.removeNode(xform);
        if (merge != jitnodes::invalidNodeId) {
            net.setDisplayNode(merge);
        }
        return true;
    }

    ObjectNode* objecttree::objectAt(jitnodes::Network& network, NodeId id) {
        return network.hasNode(id) ? dynamic_cast<ObjectNode*>(&network.node(id)) : nullptr;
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
        for (int i = network.node(merge).inputCount() - 1; i >= 0; --i) {
            if (network.inputOf(merge, i) != jitnodes::invalidNodeId) {
                network.disconnect(merge, i);
            }
        }
        for (std::size_t i = 0; i < order.size(); ++i) {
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
        }
        return merge;
    }

    NodeId objecttree::addObject(jitnodes::Network& network, NodeId merge, const char* role, const std::string& name) {
        const std::string fallback = std::string(role) == layerTag ? "Layer1" : "Group1";
        const NodeId id = network.addNode(objectNodeType, network.uniqueName(name.empty() ? fallback : name));
        network.node(id).addTag(role);
        std::vector<NodeId> order = mergeInputs(network, merge);
        order.push_back(id);
        setMergeInputs(network, merge, order);
        return id;
    }

    NodeId objecttree::addCircle(jitnodes::Network& network, NodeId merge, float cx, float cy, float radius, const newui::Color& fill) {
        const NodeId circle = network.addNode("circle", network.uniqueName("circle"));
        jitnodes::Node& circleNode = network.node(circle);
        circleNode.setFloat("count", 96.0f);
        circleNode.setFloat("cx", cx);
        circleNode.setFloat("cy", cy);
        circleNode.setFloat("radius", radius);
        const NodeId look = network.addNode(fillNodeType, network.uniqueName("fill"));
        jitnodes::Node& lookNode = network.node(look);
        lookNode.setFloat("r", fill.r);
        lookNode.setFloat("g", fill.g);
        lookNode.setFloat("b", fill.b);
        lookNode.setFloat("alpha", fill.a);
        network.connect(circle, look);
        std::vector<NodeId> order = mergeInputs(network, merge);
        order.push_back(look);
        setMergeInputs(network, merge, order);
        return look;
    }

    std::size_t objecttree::absorbOldXforms(jitnodes::Node& node, std::vector<std::string>& notes) {
        std::size_t converted = 0;
        if (auto* object = dynamic_cast<ObjectNode*>(&node)) {
            if (object->absorbOldXform(notes)) {
                notes.push_back(object->name() + ": its transform node became the " + std::string(object->hasTag(layerTag) ? "layer's" : "group's") +
                                " own transform (file version 3)");
                ++converted;
            }
        }
        if (jitnodes::Network* child = node.childNetwork(); child != nullptr && !node.isAssetInstance()) {
            for (const NodeId id : child->nodeIds()) {
                converted += absorbOldXforms(child->node(id), notes);
            }
        }
        return converted;
    }

    void registerObjectNodes() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeRegistry::instance().registerType(objectNodeType, [] { return std::make_unique<ObjectNode>(); });
        });
    }

}
