#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    using jitnodes::Matrix2D;

    namespace {

        // What is left of a matrix that does nothing is float rounding.
        bool nearIdentity(const Matrix2D& m) {
            return std::fabs(m.a - 1.0) < 1e-6 && std::fabs(m.b) < 1e-6 && std::fabs(m.c) < 1e-6 && std::fabs(m.d - 1.0) < 1e-6 && std::fabs(m.e) < 1e-4 &&
                   std::fabs(m.f) < 1e-4;
        }

        // Stands for "no matrix": not invertible, and it flattens whatever goes through it.
        const Matrix2D kFlat{0.0, 0.0, 0.0, 0.0, 0.0, 0.0};

    }

    NodeRef SketchDocument::ownTransformOf(const NodeRef& node) {
        if (hasNode(node) && dynamic_cast<const ObjectNode*>(&this->node(node)) != nullptr) {
            return node;   // a layer's, group's or shape object's transform is its own
        }
        return itemTransform(node);
    }

    Matrix2D SketchDocument::contentToDocumentAt(const NodeRef& object, double t, double* rotation) {
        Matrix2D m;
        double turned = 0.0;
        for (NodeRef up = object; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
            const NodeRef xform = ownTransformOf(up);
            if (xform.valid() && hasNode(xform)) {
                m = m.then(transformMatrixAt(xform, t));
                turned += networkOf(xform.scope).paramValueAt(xform.id, "rot", t);
            }
        }
        if (rotation != nullptr) {
            *rotation = turned;
        }
        return m;
    }

    Matrix2D SketchDocument::contentToDocument(const NodeRef& object) {
        return object.valid() ? contentToDocumentAt(object, network().time()) : Matrix2D();
    }

    bool SketchDocument::chainAnimation(const NodeRef& object, std::set<double>& keyTimes) {
        bool animated = false;
        for (NodeRef up = object; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
            const NodeRef xform = ownTransformOf(up);
            if (xform.valid() && hasNode(xform)) {
                animated = transformAnimation(xform, keyTimes) || animated;
            }
        }
        return animated;
    }

    bool SketchDocument::carryItem(const NodeRef& item, const std::function<Matrix2D(double)>& relative, const std::function<double(double)>& shift,
                                   bool animated, const std::set<double>& keyTimes, std::string& why) {
        const Matrix2D now = relative(network().time());
        if (!animated && nearIdentity(now)) {
            return true;
        }
        NodeRef xform = ownTransformOf(item);   // a shape object's own: after its looks, so a scaled parent's effect on its stroke cancels too
        if (!xform.valid()) {
            xform = ensureLocalTransformLive(item);
        }
        jitnodes::Node& found = node(xform);
        const Matrix2D offset = found.transformOffset().then(now);
        if (!offset.invertible()) {
            why = "the transform between its old place and its new one is scaled to nothing";
            return false;
        }
        if (!animated) {
            found.setTransformOffset(offset);
            return true;
        }
        const auto wanted = [this, xform, &relative](double t) { return transformMatrixAt(xform, t).then(relative(t)); };
        return rewriteTransform(xform, offset, wanted, shift, keyTimes, true, why);
    }

    std::string SketchDocument::brokenReferences(const std::vector<NodeRef>& moving, const NodeRef& target) {
        std::set<NodeRef> nodes;
        std::set<std::uint32_t> scopes;
        for (const NodeRef& item : moving) {
            const bool object = dynamic_cast<const ObjectNode*>(&node(item)) != nullptr;
            for (const NodeRef& part : object ? std::vector<NodeRef>{item} : shapeChainOf(*this, item)) {
                nodes.insert(part);
                scopes.insert(part.scope);
            }
        }
        for (const NodeRef& part : nodes) {
            const jitnodes::Network& net = networkOf(part.scope);
            for (const std::string& name : node(part).referencedNodes()) {
                if (name == "parent") {
                    if (!(parentOfScope(part.scope) == target)) {
                        return "'" + node(part).name() + "' reads parent., which would then be another layer or group";
                    }
                    continue;
                }
                const jitnodes::NodeId other = net.findNode(name);
                if (other != jitnodes::invalidNodeId && nodes.count(NodeRef(part.scope, other)) == 0) {
                    return "'" + node(part).name() + "' reads '" + name + "', which stays where it is";
                }
            }
        }
        std::vector<NodeRef> leaving;
        for (const NodeRef& item : moving) {
            if (!(parentOfScope(item.scope) == target)) {
                leaving.push_back(item);
            }
        }
        if (const std::string broken = brokenPaths(leaving, NodeRef()); !broken.empty()) {
            return broken;
        }
        for (const std::uint32_t scope : scopes) {
            const jitnodes::Network& net = networkOf(scope);
            for (const jitnodes::NodeId id : net.nodeIds()) {
                if (nodes.count(NodeRef(scope, id)) != 0) {
                    continue;
                }
                for (const std::string& name : net.node(id).referencedNodes()) {
                    const jitnodes::NodeId other = name == "parent" ? jitnodes::invalidNodeId : net.findNode(name);
                    if (other != jitnodes::invalidNodeId && nodes.count(NodeRef(scope, other)) != 0) {
                        return "'" + net.node(id).name() + "' reads '" + name + "', which would move away from it";
                    }
                }
            }
        }
        return std::string();
    }

    namespace {

        using NetNode = std::pair<const jitnodes::Network*, jitnodes::NodeId>;

        bool insideAny(const jitnodes::Network* net, jitnodes::NodeId id, const std::set<NetNode>& items) {
            while (net != nullptr) {
                if (items.count({net, id}) != 0) {
                    return true;
                }
                id = net->ownerNode();
                net = net->parent();
            }
            return false;
        }

        std::string brokenPathIn(const jitnodes::Network& net, const std::set<NetNode>& moving, const NetNode& gone) {
            for (const jitnodes::NodeId id : net.nodeIds()) {
                const jitnodes::Node& reader = net.node(id);
                // The base's expressions and those on animation layers.
                std::vector<std::string> expressions;
                for (const std::string& param : reader.floatNames()) {
                    for (const std::uint32_t layer : animatedLayersOf(net, reader, param)) {
                        expressions.push_back(expressionOnLayer(reader, param, layer));
                    }
                }
                for (const std::string& expression : expressions) {
                    if (expression.empty()) {
                        continue;
                    }
                    for (const jitnodes::PathSpan& span : jitnodes::pathSpansIn(expression)) {
                        const std::string text = expression.substr(span.begin, span.end - span.begin);
                        const std::optional<jitnodes::ParamPath> path = jitnodes::parseParamPath(text);
                        if (!path) {
                            continue;
                        }
                        const NetNode target = net.pathTarget(id, *path);
                        if (target.first == nullptr) {
                            continue;
                        }
                        if (target == gone) {
                            return "'" + reader.name() + "' reads " + text + ", which would go";
                        }
                        if (insideAny(&net, id, moving) != insideAny(target.first, target.second, moving)) {
                            return "'" + reader.name() + "' reads " + text + ", which would then lead somewhere else";
                        }
                    }
                }
                const jitnodes::Network* child = reader.isAssetInstance() ? nullptr : reader.childNetwork();
                if (child != nullptr) {
                    if (std::string broken = brokenPathIn(*child, moving, gone); !broken.empty()) {
                        return broken;
                    }
                }
            }
            return std::string();
        }

    }  // namespace

    std::string SketchDocument::brokenPaths(const std::vector<NodeRef>& moving, const NodeRef& gone) {
        std::set<NetNode> items;
        for (const NodeRef& item : moving) {
            items.insert({&networkOf(item.scope), item.id});
        }
        const NetNode goneNode = gone.valid() ? NetNode(&networkOf(gone.scope), gone.id) : NetNode(nullptr, jitnodes::invalidNodeId);
        if (items.empty() && !gone.valid()) {
            return std::string();
        }
        return brokenPathIn(network(), items, goneNode);
    }

    namespace {

        // The items `wanted` holds, bottom first in the document's order.
        std::vector<NodeRef> inDocumentOrder(SketchDocument& document, const std::set<NodeRef>& wanted) {
            std::vector<NodeRef> ordered;
            const std::function<void(const NodeRef&)> collect = [&](const NodeRef& parent) {
                for (const NodeRef& item : document.itemsOf(parent)) {
                    if (wanted.count(item) != 0) {
                        ordered.push_back(item);
                    } else if (objecttree::asContainer(document.node(item)) != nullptr) {
                        collect(item);
                    }
                }
            };
            collect(kNoNode);
            return ordered;
        }

    }

    void SketchDocument::carryInto(const std::vector<NodeRef>& items, const NodeRef& parent, const jitnodes::GraphSnapshot& before) {
        if (const std::string broken = brokenReferences(items, parent); !broken.empty()) {
            throw std::runtime_error("an expression would break: " + broken);
        }
        const double now = network().time();
        if (!contentToDocumentAt(parent, now).invertible()) {
            throw std::runtime_error("'" + node(parent).name() + "' is scaled to nothing, so what goes into it cannot keep its place");
        }
        std::set<double> parentTimes;
        const bool parentAnimated = chainAnimation(parent, parentTimes);
        for (const NodeRef& item : items) {
            const NodeRef from = parentOfScope(item.scope);
            std::set<double> times = parentTimes;
            const bool animated = chainAnimation(from, times) || parentAnimated;
            const auto relative = [this, from, parent](double t) {
                const Matrix2D into = contentToDocumentAt(parent, t);
                return into.invertible() ? contentToDocumentAt(from, t).then(into.inverse()) : kFlat;
            };
            const auto turned = [this, from, parent](double t) {
                double rotFrom = 0.0;
                double rotInto = 0.0;
                contentToDocumentAt(from, t, &rotFrom);
                contentToDocumentAt(parent, t, &rotInto);
                return rotFrom - rotInto;
            };
            const double turnedNow = turned(now);
            const auto shift = [&turned, turnedNow](double t) { return turned(t) - turnedNow; };
            std::string why;
            if (!carryItem(item, relative, shift, animated, times, why)) {
                const std::string name = node(item).name();
                restoreGraph(before);
                throw std::runtime_error("'" + name + "' cannot keep its place: " + why);
            }
        }
    }

    std::vector<NodeRef> SketchDocument::moveItemsInto(const std::vector<NodeRef>& nodes, const NodeRef& parent) {
        requireUnlocked();
        const ObjectNode* owner = hasNode(parent) ? objecttree::asContainer(node(parent)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("items move into a layer or group");
        }
        if (lockedWithin(parent)) {
            throw std::runtime_error("the layer or group to move into is locked");
        }
        std::set<NodeRef> wanted;
        for (const NodeRef& item : topItems(nodes, true)) {
            if (!lockedWithin(item) && !(parentOfScope(item.scope) == parent)) {
                wanted.insert(item);
            }
        }
        const std::vector<NodeRef> items = inDocumentOrder(*this, wanted);
        if (items.empty()) {
            return {};
        }
        for (const NodeRef& item : items) {
            if (node(item).hasTag(layerTag)) {
                throw std::runtime_error("a layer cannot go into a layer or group");
            }
            for (NodeRef up = parent; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
                if (up == item) {
                    throw std::runtime_error("'" + node(item).name() + "' cannot go into itself or into something inside it");
                }
            }
        }
        const std::size_t mark = undoStack().depth();
        try {
            const jitnodes::GraphSnapshot before = snapshotGraph();
            carryInto(items, parent, before);
            commitGraphEdit(before, "Move Into");
            const std::string text = copyItems(items);
            removeItems(items);
            const std::vector<NodeRef> moved = pasteCopiedItems(text, parent, 0.0f, 0.0f, false);
            undoStack().mergeSince(mark, "Move Into " + node(parent).name());
            return moved;
        } catch (...) {
            undoStack().rollbackTo(mark);
            throw;
        }
    }

    NodeRef SketchDocument::groupItems(const std::vector<NodeRef>& nodes) {
        requireUnlocked();
        std::set<NodeRef> wanted;
        for (const NodeRef& item : topItems(nodes, true)) {
            if (!lockedWithin(item)) {
                wanted.insert(item);
            }
        }
        const std::vector<NodeRef> items = inDocumentOrder(*this, wanted);
        if (items.empty()) {
            throw std::runtime_error("nothing to group (locked items are left as they are)");
        }
        for (const NodeRef& item : items) {
            if (node(item).hasTag(layerTag)) {
                throw std::runtime_error("layers cannot be grouped");
            }
        }
        const NodeRef topmost = items.back();
        const NodeRef parent = parentOfScope(topmost.scope);
        // How many of the parent's items that stay are below the topmost one: the group goes right above them.
        std::size_t below = 0;
        for (const NodeRef& item : itemsOf(parent)) {
            if (item == topmost) {
                break;
            }
            if (wanted.count(item) == 0) {
                ++below;
            }
        }

        const std::size_t mark = undoStack().depth();
        try {
            const NodeRef group = addGroup(parent);
            moveItemsInto(items, group);
            std::vector<NodeRef> order;
            for (const NodeRef& item : itemsOf(parent)) {
                if (!(item == group)) {
                    order.push_back(item);
                }
            }
            order.insert(order.begin() + std::ptrdiff_t((std::min)(below, order.size())), group);
            reorderItems(parent, order);
            undoStack().mergeSince(mark, "Group");
            return group;
        } catch (...) {
            undoStack().rollbackTo(mark);
            throw;
        }
    }

}
