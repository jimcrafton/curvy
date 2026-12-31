#include "curvy/document/sketchdocument.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/document/textnode.h"

#include <jitnodes/graph/instanceNode.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/pathLinks.h>
#include <jitnodes/graph/serialize.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    using jitnodes::InstanceNode;
    using jitnodes::Matrix2D;
    using jitnodes::Network;
    using jitnodes::NodeId;

    namespace {

        InstanceNode& instanceAt(SketchDocument& document, const NodeRef& ref) { return static_cast<InstanceNode&>(document.node(ref)); }

        // The object of the root network `ref` is in, itself when it is one.
        NodeRef rootOf(const GraphDocument& document, NodeRef ref) {
            while (ref.scope != 0) {
                ref = document.parentOfScope(ref.scope);
            }
            return ref;
        }

        // Every node inside `network`, its subnets included, without what instances hold.
        void visitInside(Network& network, const std::function<void(Network&, NodeId)>& visit) {
            for (const NodeId id : network.nodeIds()) {
                visit(network, id);
                if (Network* inner = contentsOf(network.node(id))) {
                    visitInside(*inner, visit);
                }
            }
        }

        std::string linkTo(const Network& reader, NodeId readerId, const Network& target, NodeId targetId, const std::string& param) {
            const jitnodes::ParamPath path = jitnodes::pathBetween(jitnodes::nodeChain(reader, readerId), jitnodes::nodeChain(target, targetId), param, true);
            return "ch(\"" + jitnodes::paramPathText(path) + "\")";
        }

        bool startsWith(const jitnodes::NodeChain& chain, const jitnodes::NodeChain& start) {
            return chain.size() > start.size() && std::equal(start.begin(), start.end(), chain.begin());
        }

        std::vector<std::string> withoutLabel(const std::vector<std::string>& tags) {
            std::vector<std::string> kept;
            for (const std::string& tag : tags) {
                if (tag.rfind(std::string(labelTagKey) + ":", 0) != 0) {
                    kept.push_back(tag);
                }
            }
            return kept;
        }

        const std::set<std::string>& sizeNames() {
            static const std::set<std::string> names = {"width", "height", "rx", "ry", "radius", "outer", "inner"};
            return names;
        }

        // The parameters a row stands for: the channels of a colour, else the one.
        std::vector<std::string> rowOf(const jitnodes::Node& node, const std::string& param, bool& colour) {
            swatchlinks::Channels channels;
            colour = node.hasFloat(param) && node.paramTagValue(param, "kind").value_or("") == "color" &&
                     swatchlinks::channels(node, node.paramTagValue(param, "group").value_or(""), channels);
            if (!colour) {
                return {param};
            }
            std::vector<std::string> row = {channels.r, channels.g, channels.b};
            if (!channels.a.empty()) {
                row.push_back(channels.a);
            }
            return row;
        }

        std::string channelEnd(const jitnodes::Node& node, const std::string& param) { return "_" + node.paramTagValue(param, "channel").value_or(""); }

    }

    std::vector<NodeRef> SketchDocument::symbols() const {
        std::vector<NodeRef> found;
        for (const NodeId id : network().nodeIds()) {
            if (network().node(id).hasTag(symbolTag)) {
                found.emplace_back(id);
            }
        }
        return found;
    }

    bool SketchDocument::isSymbol(const NodeRef& node) const {
        return node.valid() && node.scope == 0 && hasNode(node) && this->node(node).hasTag(symbolTag) && objecttree::asContainer(this->node(node)) != nullptr;
    }

    void SketchDocument::requireSymbol(const NodeRef& symbol) const {
        if (!isSymbol(symbol)) {
            throw std::runtime_error("that is not a symbol of this document");
        }
    }

    std::vector<NodeRef> SketchDocument::instancesOf(const NodeRef& symbol) const {
        std::vector<NodeRef> found;
        const std::function<void(const Network&, std::uint32_t)> walk = [&](const Network& net, std::uint32_t scope) {
            for (const NodeId id : net.nodeIds()) {
                const NodeRef ref(scope, id);
                if (net.node(id).typeName() == jitnodes::instanceNodeType) {
                    if (definitionOf(ref) == symbol) {
                        const NodeRef holder = parentOfScope(scope);
                        found.push_back(holder.valid() && objecttree::asShapeObject(node(holder)) != nullptr ? holder : ref);
                    }
                } else if (const Network* inner = contentsOf(net.node(id))) {
                    walk(*inner, scopeOfSubnet(ref));
                }
            }
        };
        if (isSymbol(symbol)) {
            walk(network(), 0);
        }
        return found;
    }

    std::map<NodeRef, std::size_t> SketchDocument::instanceCounts() const {
        std::map<NodeRef, std::size_t> counts;
        const std::function<void(const Network&, std::uint32_t)> walk = [&](const Network& net, std::uint32_t scope) {
            for (const NodeId id : net.nodeIds()) {
                if (net.node(id).typeName() == jitnodes::instanceNodeType) {
                    if (const NodeRef symbol = definitionOf(NodeRef(scope, id)); symbol.valid()) {
                        ++counts[symbol];
                    }
                } else if (const Network* inner = contentsOf(net.node(id))) {
                    walk(*inner, scopeOfSubnet(NodeRef(scope, id)));
                }
            }
        };
        walk(network(), 0);
        return counts;
    }

    std::vector<NodeRef> SketchDocument::wayInto(const NodeRef& symbol) const {
        std::set<NodeRef> seen;
        const std::function<std::vector<NodeRef>(const NodeRef&)> way = [&](const NodeRef& definition) -> std::vector<NodeRef> {
            if (!seen.insert(definition).second) {
                return {};
            }
            const std::vector<NodeRef> instances = instancesOf(definition);
            for (const NodeRef& object : instances) {
                if (objecttree::asShapeObject(node(object)) != nullptr && node(rootOf(*this, object)).hasTag(layerTag)) {
                    return {object};
                }
            }
            for (const NodeRef& object : instances) {
                const NodeRef root = rootOf(*this, object);
                if (objecttree::asShapeObject(node(object)) == nullptr || !isSymbol(root)) {
                    continue;
                }
                std::vector<NodeRef> found = way(root);
                if (!found.empty()) {
                    found.push_back(object);
                    return found;
                }
            }
            return {};
        };
        return way(symbol);
    }

    bool SketchDocument::symbolHolds(const NodeRef& symbol, const NodeRef& other) const {
        std::set<NodeRef> seen;
        std::vector<NodeRef> open{symbol};
        while (!open.empty()) {
            const NodeRef at = open.back();
            open.pop_back();
            if (!isSymbol(at) || !seen.insert(at).second) {
                continue;
            }
            const std::function<void(const Network&, std::uint32_t)> walk = [&](const Network& net, std::uint32_t scope) {
                for (const NodeId id : net.nodeIds()) {
                    if (net.node(id).typeName() == jitnodes::instanceNodeType) {
                        open.push_back(definitionOf(NodeRef(scope, id)));
                    } else if (const Network* inner = contentsOf(net.node(id))) {
                        walk(*inner, scopeOfSubnet(NodeRef(scope, id)));
                    }
                }
            };
            walk(*contentsOf(node(at)), scopeOfSubnet(at));
            if (std::find(open.begin(), open.end(), other) != open.end()) {
                return true;
            }
        }
        return false;
    }

    void SketchDocument::refuseNesting(const NodeRef& symbol, const NodeRef& place) const {
        const NodeRef around = rootOf(*this, place);
        if (isSymbol(around) && (around == symbol || symbolHolds(symbol, around))) {
            throw std::runtime_error("the symbol '" + objectLabel(node(around)) + "' cannot contain an instance of itself");
        }
    }

    void SketchDocument::checkInstances(const std::vector<NodeRef>& items) const {
        const std::function<void(const Network&, std::uint32_t)> walk = [&](const Network& net, std::uint32_t scope) {
            for (const NodeId id : net.nodeIds()) {
                const NodeRef ref(scope, id);
                if (net.node(id).typeName() == jitnodes::instanceNodeType) {
                    const NodeRef symbol = definitionOf(ref);
                    if (!symbol.valid()) {
                        throw std::runtime_error("the copied text has an instance without its symbol, and this document has no symbol of that name");
                    }
                    refuseNesting(symbol, ref);
                } else if (const Network* inner = contentsOf(net.node(id))) {
                    walk(*inner, scopeOfSubnet(ref));
                }
            }
        };
        for (const NodeRef& item : items) {
            if (const Network* inner = contentsOf(node(item))) {
                walk(*inner, scopeOfSubnet(item));
            }
        }
    }

    std::string SketchDocument::freeSymbolLabel(const std::string& wanted, const NodeRef& except) const {
        std::set<std::string> taken;
        for (const NodeRef& other : symbols()) {
            if (other != except) {
                taken.insert(objectLabel(node(other)));
            }
        }
        if (!wanted.empty() && taken.count(wanted) == 0) {
            return wanted;
        }
        std::string label;
        int number = wanted.empty() ? 1 : 2;
        do {
            label = (wanted.empty() ? "Symbol" : wanted) + " " + std::to_string(number++);
        } while (taken.count(label) != 0);
        return label;
    }

    NodeRef SketchDocument::makeSymbol(const std::vector<NodeRef>& nodes, const std::string& name) {
        requireUnlocked();
        const std::string wanted = name.empty() ? std::string() : trimmedLabel(name);
        std::set<NodeRef> roots;
        for (const NodeRef& item : topItems(nodes, true)) {
            if (node(item).hasTag(layerTag)) {
                throw std::runtime_error("a layer cannot be made a symbol: select what is in it");
            }
            if (!lockedWithin(item)) {
                roots.insert(rootOf(*this, item));
            }
        }
        if (roots.empty()) {
            throw std::runtime_error("nothing to make a symbol of (locked items are left as they are)");
        }
        if (roots.size() > 1) {
            throw std::runtime_error("a symbol is made of objects in one layer: these are in " + std::to_string(roots.size()));
        }

        const std::size_t mark = undoStack().depth();
        std::optional<jitnodes::GraphSnapshot> started;
        try {
            const NodeRef object = groupItems(nodes);
            const NodeRef parent = parentOfScope(object.scope);
            BLPoint centre(0.0, 0.0);
            double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
            const Matrix2D toDocument = contentToDocument(parent);
            if (toDocument.invertible() && itemsBounds({object}, x0, y0, x1, y1)) {
                const auto [x, y] = toDocument.inverse().apply((x0 + x1) * 0.5, (y0 + y1) * 0.5);
                centre = BLPoint(x, y);
            }

            started = snapshotGraph();
            const jitnodes::GraphSnapshot& before = *started;
            std::vector<jitnodes::PathLink> links =jitnodes::allPathLinks(network());
            const jitnodes::NodeChain from = jitnodes::nodeChain(networkOf(object.scope), object.id);
            for (jitnodes::PathLink& link : links) {
                const bool reads = startsWith(link.reader, from), read = startsWith(link.target, from);
                const bool instance = link.target.size() == 1;   // an instance's way to its symbol
                if (reads != read && link.param.empty() && !link.target.empty() && !instance) {
                    throw std::runtime_error("'" + (reads ? link.reader : link.target).back() + "' and '" + (reads ? link.target : link.reader).back() +
                                             "' belong together (a text and its curve): select both");
                }
                link.absolute = link.absolute || (reads && !read);   // each instance reads it from another place
            }

            const std::string label = freeSymbolLabel(wanted);
            Network& root = network();
            const NodeId id = objecttree::makeObject(root, symbolTag, identifierOf(label));
            auto& definition = static_cast<ObjectNode&>(root.node(id));
            if (label != definition.name()) {
                definition.addTag(std::string(labelTagKey) + ":" + label);
            }
            auto& holder = static_cast<ObjectNode&>(node(object));
            Network& old = holder.network();
            const std::vector<NodeId> order = objecttree::mergeInputs(old, holder.mergeId());
            std::vector<NodeId> contents;
            std::vector<jitnodes::NodeClip> clips;
            for (const NodeId each : old.nodeIds()) {
                if (each != holder.mergeId()) {
                    contents.push_back(each);
                    clips.push_back(jitnodes::copyNode(old, each));
                }
            }
            const std::vector<NodeId> pasted = jitnodes::pasteNodes(definition.network(), clips);
            jitnodes::ChainMoves moves;
            std::vector<NodeId> items;
            for (const NodeId each : order) {
                items.push_back(pasted[std::size_t(std::find(contents.begin(), contents.end(), each) - contents.begin())]);
            }
            for (std::size_t i = 0; i < pasted.size(); ++i) {
                jitnodes::NodeChain was = from;
                was.push_back(clips[i].name);
                moves[was] = jitnodes::nodeChain(definition.network(), pasted[i]);
            }
            objecttree::setMergeInputs(definition.network(), definition.mergeId(), items);
            for (const NodeRef& item : itemsOf(NodeRef(id))) {
                std::string why;
                const auto relative = [&centre](double) { return Matrix2D::translation(-centre.x, -centre.y); };
                if (!carryItem(item, relative, [](double) { return 0.0; }, false, {}, why)) {
                    throw std::runtime_error("'" + node(item).name() + "' cannot keep its place: " + why);
                }
            }

            for (const NodeId each : old.nodeIds()) {
                old.removeNode(each);
            }
            holder.removeTag(groupTag);
            holder.addTag(shapeTag);
            networkOf(object.scope).renameNode(object.id, networkOf(object.scope).uniqueName(definition.name()));
            showInstance(holder, definition);
            holder.setFloat("tx", float(centre.x));
            holder.setFloat("ty", float(centre.y));
            const jitnodes::Relinked relinked = jitnodes::relinkPaths(root, links, moves);
            if (!relinked.lost.empty()) {
                throw std::runtime_error("an expression would break: " + relinked.lost.front());
            }
            reportRewrites(relinked);
            commitGraphEdit(before, "Make Symbol");
            undoStack().mergeSince(mark, "Make Symbol");
            flushRewrites();
            return object;
        } catch (...) {
            pendingRewrites_.clear();
            if (started) {
                restoreGraph(*started);
            }
            undoStack().rollbackTo(mark);
            throw;
        }
    }

    void SketchDocument::showInstance(ObjectNode& holder, const jitnodes::Node& definition) {
        Network& inner = holder.network();
        const NodeId id = inner.addNode(jitnodes::instanceNodeType, objecttree::geometryNameOf(holder));
        inner.node(id).setString("source", "/" + definition.name());
        inner.setDisplayNode(id);
    }

    NodeRef SketchDocument::addInstance(const NodeRef& symbol, const NodeRef& parent, float x, float y) {
        requireUnlocked();
        requireSymbol(symbol);
        ObjectNode* owner = hasNode(parent) ? objecttree::asContainer(node(parent)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("an instance goes into a layer or a group");
        }
        if (lockedWithin(parent)) {
            throw std::runtime_error("the layer or group is locked");
        }
        refuseNesting(symbol, parent);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        ObjectNode& holder = objecttree::addShapeObject(owner->network(), owner->mergeId(), node(symbol).name());
        showInstance(holder, node(symbol));
        holder.setFloat("tx", x);
        holder.setFloat("ty", y);
        settleInstances(symbol);
        const NodeRef made(scopeOfSubnet(parent), holder.id());
        commitGraphEdit(before, "Add Instance");
        return made;
    }

    void SketchDocument::renameSymbol(const NodeRef& symbol, const std::string& name) {
        requireUnlocked();
        requireSymbol(symbol);
        renameObject(symbol, freeSymbolLabel(trimmedLabel(name), symbol));
    }

    std::vector<NodeRef> SketchDocument::detachInstance(const NodeRef& instance) {
        requireUnlocked();
        const NodeRef object = itemOf(instance);
        if (object.valid() && lockedWithin(object)) {
            throw std::runtime_error("the instance is locked");
        }
        return detachLive(object);
    }

    std::vector<NodeRef> SketchDocument::detachLive(const NodeRef& object) {
        const NodeRef symbol = definitionOf(object);
        const NodeRef inner = instanceNodeOf(object);
        if (!symbol.valid() || objecttree::asShapeObject(node(object)) == nullptr) {
            throw std::runtime_error("that is not an instance of a symbol");
        }
        auto& holder = static_cast<ObjectNode&>(node(object));
        Network& into = holder.network();
        if (into.displayNode() != inner.id || into.nodeCount() != 1) {
            throw std::runtime_error("'" + objectLabel(holder) + "' has nodes of its own after the instance: remove them first");
        }
        const std::size_t mark = undoStack().depth();
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            const auto& definition = static_cast<const ObjectNode&>(node(symbol));
            const std::string label = objectLabel(holder);
            const std::unique_ptr<jitnodes::Node> values = node(inner).clone();
            const auto& own = static_cast<const InstanceNode&>(*values);
            std::map<std::string, std::string> links;
            for (const ExposedParam& exposed : exposedParams(symbol)) {
                for (const auto& [spare, param] : exposed.params) {
                    links[spare] = linkTo(into, inner.id, networkOf(exposed.node.scope), exposed.node.id, param);
                }
            }

            std::vector<NodeId> contents = definition.network().nodeIds();
            std::vector<jitnodes::NodeClip> clips;
            for (const NodeId id : contents) {
                clips.push_back(jitnodes::copyNode(definition.network(), id));
            }
            const InstanceTiming timing = timingOf(instanceAt(*this, inner));
            into.removeNode(inner.id);
            const std::vector<NodeId> pasted = jitnodes::pasteNodes(into, clips);
            holder.setTags(withoutLabel(holder.tags()));
            holder.removeTag(shapeTag);
            holder.addTag(groupTag);
            if (label != holder.name()) {
                holder.addTag(std::string(labelTagKey) + ":" + label);
            }
            into.setDisplayNode(pasted[std::size_t(std::find(contents.begin(), contents.end(), definition.mergeId()) - contents.begin())]);

            jitnodes::ChainMoves moves;
            std::vector<jitnodes::PathLink> paths;
            for (std::size_t i = 0; i < pasted.size(); ++i) {
                const jitnodes::NodeChain was = jitnodes::nodeChain(definition.network(), contents[i]);
                moves[was] = jitnodes::nodeChain(into, pasted[i]);
                const std::vector<jitnodes::PathLink> found = jitnodes::pathLinksOf(into, pasted[i], was);
                paths.insert(paths.end(), found.begin(), found.end());
            }
            jitnodes::relinkPaths(network(), paths, moves);
            retimeCopies(into, timing);

            visitInside(into, [&](Network& net, NodeId id) {
                jitnodes::Node& each = net.node(id);
                const std::vector<std::string> tags = each.tags();
                for (const std::string& tag : tags) {
                    std::string spare, param;
                    if (!jitnodes::parseExposeTag(tag, spare, param)) {
                        continue;
                    }
                    each.removeTag(tag);
                    if (own.isSpareString(spare) && !own.follows(spare) && each.hasString(param)) {
                        each.setString(param, own.getString(spare));
                    } else if (own.isSpare(spare) && each.hasFloat(param) && own.expression(spare) != links[spare]) {
                        each.clearAnimation(param);
                        each.setFloat(param, own.getFloat(spare));
                        if (!own.keyframes(spare).empty()) {
                            each.setKeyframes(param, own.keyframes(spare));
                        }
                    }
                    net.markDirty(id);
                }
            });
            commitGraphEdit(before, "Detach Instance");
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        std::vector<NodeRef> made{object};
        const auto plain = [&](const char* name, float value) { return !holder.isAnimated(name) && holder.getFloat(name) == value; };
        if (plain("opacity", 1.0f) && plain("blend", 0.0f) && plain("depth", 0.0f) && plain("brightness", 0.0f) && plain("locked", 0.0f) &&
            !holder.bypassed() && !lockedWithin(object)) {
            try {
                made = ungroup(object);
            } catch (const std::runtime_error&) {
                // It stays the group that keeps everything in its place.
            }
        }
        undoStack().mergeSince(mark, "Detach Instance");
        return made;
    }

    void SketchDocument::deleteSymbol(const NodeRef& symbol) {
        requireUnlocked();
        requireSymbol(symbol);
        const std::size_t mark = undoStack().depth();
        try {
            for (std::vector<NodeRef> used = instancesOf(symbol); !used.empty(); used = instancesOf(symbol)) {
                detachLive(used.front());
            }
            removeGraphNodes({symbol}, "Delete Symbol");
            undoStack().mergeSince(mark, "Delete Symbol");
        } catch (...) {
            undoStack().rollbackTo(mark);
            throw;
        }
    }

    // ---- Parameters exposed on the instances ----

    bool SketchDocument::canExpose(const NodeRef& ref, const std::string& param) const {
        if (!hasNode(ref) || ref.scope == 0 || !isSymbol(rootOf(*this, ref))) {
            return false;
        }
        const jitnodes::Node& found = node(ref);
        if (found.typeName() == textNodeType && param == "text") {
            return true;
        }
        if (!found.hasFloat(param) || dynamic_cast<const jitnodes::SubnetNode*>(&found) != nullptr) {
            return false;
        }
        bool colour = false;
        rowOf(found, param, colour);
        return colour || sizeNames().count(param) != 0;
    }

    std::vector<SketchDocument::ExposableParam> SketchDocument::exposableParams(const NodeRef& ref) const {
        std::vector<ExposableParam> all;
        if (!hasNode(ref) || ref.scope == 0 || !isSymbol(rootOf(*this, ref))) {
            return all;
        }
        const NodeRef object = objecttree::asShapeObject(node(ref)) != nullptr ? ref : parentOfScope(ref.scope);
        if (objecttree::asShapeObject(node(object)) == nullptr || isInstance(object)) {
            return all;
        }
        const std::uint32_t scope = scopeOfSubnet(object);
        const Network& chain = networkOf(scope);
        for (const NodeId id : chain.nodeIds()) {
            const jitnodes::Node& each = chain.node(id);
            const NodeRef at(scope, id);
            if (canExpose(at, "text")) {
                all.push_back({at, "text", "Text"});
            }
            for (const std::string& param : each.floatNames()) {
                if (!canExpose(at, param)) {
                    continue;
                }
                bool colour = false;
                const std::vector<std::string> row = rowOf(each, param, colour);
                if (colour && row.front() != param) {
                    continue;
                }
                const std::string type = each.typeName();
                std::string caption = colour ? (type == fillNodeType ? "Fill colour" : type == strokeNodeType ? "Stroke colour" : each.name() + " colour") : param;
                caption[0] = char(std::toupper(static_cast<unsigned char>(caption[0])));
                all.push_back({at, param, caption});
            }
        }
        return all;
    }

    std::vector<SketchDocument::ExposedParam> SketchDocument::exposedParams(const NodeRef& symbol) const {
        std::vector<ExposedParam> all;
        const std::function<void(const Network&, std::uint32_t)> walk = [&](const Network& net, std::uint32_t scope) {
            for (const NodeId id : net.nodeIds()) {
                const jitnodes::Node& each = net.node(id);
                std::map<std::string, std::string> spares;   // by parameter
                for (const std::string& tag : each.tags()) {
                    std::string spare, param;
                    if (jitnodes::parseExposeTag(tag, spare, param) && (each.hasFloat(param) || each.hasString(param))) {
                        spares[param] = spare;
                    }
                }
                while (!spares.empty()) {
                    ExposedParam exposed;
                    exposed.node = NodeRef(scope, id);
                    exposed.text = each.hasString(spares.begin()->first);
                    const std::vector<std::string> row = rowOf(each, spares.begin()->first, exposed.colour);
                    for (const std::string& param : row) {
                        const auto found = spares.find(param);
                        if (found != spares.end()) {
                            exposed.params.emplace_back(found->second, param);
                            spares.erase(found);
                        }
                    }
                    exposed.name = exposed.params.front().first;
                    if (exposed.colour) {
                        const std::string end = channelEnd(each, exposed.params.front().second);
                        if (exposed.name.size() > end.size() && exposed.name.compare(exposed.name.size() - end.size(), end.size(), end) == 0) {
                            exposed.name.resize(exposed.name.size() - end.size());
                        }
                    }
                    all.push_back(std::move(exposed));
                }
                if (const Network* inner = contentsOf(each)) {
                    walk(*inner, scopeOfSubnet(NodeRef(scope, id)));
                }
            }
        };
        if (isSymbol(symbol)) {
            walk(*contentsOf(node(symbol)), scopeOfSubnet(symbol));
        }
        return all;
    }

    std::string SketchDocument::exposedAs(const NodeRef& ref, const std::string& param) const {
        if (!canExpose(ref, param)) {
            return std::string();
        }
        for (const ExposedParam& exposed : exposedParams(rootOf(*this, ref))) {
            for (const auto& [spare, name] : exposed.params) {
                if (exposed.node == ref && name == param) {
                    return exposed.name;
                }
            }
        }
        return std::string();
    }

    std::string SketchDocument::setExposed(const NodeRef& ref, const std::string& param, bool exposed, const std::string& name) {
        requireUnlocked();
        if (!canExpose(ref, param)) {
            throw std::runtime_error("only a colour, a size or a text's string of an object in a symbol can be exposed on its instances");
        }
        const std::string already = exposedAs(ref, param);
        if (already.empty() != exposed) {
            return already;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::Node& target = node(ref);
        bool colour = false;
        const std::vector<std::string> row = rowOf(target, param, colour);
        if (!exposed) {
            const std::vector<std::string> tags = target.tags();
            for (const std::string& tag : tags) {
                std::string spare, of;
                if (jitnodes::parseExposeTag(tag, spare, of) && std::find(row.begin(), row.end(), of) != row.end()) {
                    target.removeTag(tag);
                }
            }
            commitGraphEdit(before, "Stop Exposing " + already);
            return std::string();
        }
        std::string wanted = name;
        if (wanted.empty()) {
            const NodeRef holder = parentOfScope(ref.scope);
            wanted = objectLabel(node(holder)) + " " + (colour ? target.typeName() : param);
        }
        wanted = identifierOf(wanted);
        std::set<std::string> taken = {"source"};
        for (const ExposedParam& other : exposedParams(rootOf(*this, ref))) {
            taken.insert(other.name);
            for (const auto& [spare, of] : other.params) {
                taken.insert(spare);
            }
        }
        const InstanceNode blank;
        const auto free = [&](const std::string& unit) {
            if (taken.count(unit) != 0 || blank.hasFloat(unit) || blank.hasString(unit)) {
                return false;
            }
            return !colour || std::none_of(row.begin(), row.end(), [&](const std::string& of) { return taken.count(unit + channelEnd(target, of)) != 0; });
        };
        std::string unit = wanted;
        for (int number = 2; !free(unit); ++number) {
            unit = wanted + "_" + std::to_string(number);
        }
        for (const std::string& of : row) {
            target.addTag(jitnodes::exposeTag(colour ? unit + channelEnd(target, of) : unit, of));
        }
        commitGraphEdit(before, "Expose " + unit);
        return unit;
    }

    std::vector<SketchDocument::InstanceParam> SketchDocument::instanceParams(const NodeRef& instance) const {
        std::vector<InstanceParam> params;
        const NodeRef inner = instanceNodeOf(instance);
        const NodeRef symbol = definitionOf(instance);
        if (!symbol.valid()) {
            return params;
        }
        const auto& found = static_cast<const InstanceNode&>(node(inner));
        for (const ExposedParam& exposed : exposedParams(symbol)) {
            InstanceParam param;
            param.name = exposed.name;
            param.node = inner;
            param.text = exposed.text;
            param.colour = exposed.colour;
            for (const auto& [spare, of] : exposed.params) {
                param.params.push_back(spare);
                param.own = param.own || (exposed.text ? found.isSpareString(spare) && !found.follows(spare)
                                                       : found.isSpare(spare) && found.expression(spare) != linkTo(networkOf(inner.scope), inner.id,
                                                                                                                  networkOf(exposed.node.scope), exposed.node.id, of));
            }
            params.push_back(std::move(param));
        }
        return params;
    }

    void SketchDocument::resetInstanceParam(const NodeRef& instance, const std::string& name) {
        requireUnlocked();
        const NodeRef inner = instanceNodeOf(instance);
        const NodeRef symbol = definitionOf(instance);
        for (const ExposedParam& exposed : symbol.valid() ? exposedParams(symbol) : std::vector<ExposedParam>()) {
            if (exposed.name != name) {
                continue;
            }
            const jitnodes::GraphSnapshot before = snapshotGraph();
            for (const auto& [spare, param] : exposed.params) {
                follow(inner, spare, exposed.node, param, exposed.text);
            }
            commitGraphEdit(before, "Reset " + name);
            return;
        }
        throw std::runtime_error("the symbol exposes no '" + name + "'");
    }

    double SketchDocument::symbolLength(const NodeRef& symbol) const {
        requireSymbol(symbol);
        if (hasOwnLength(symbol)) {
            return double(node(symbol).baseFloat(jitnodes::definitionLengthParam));
        }
        return std::round(static_cast<const jitnodes::SubnetNode&>(node(symbol)).lastKeyTime() * frameRate() * 1000.0) / 1000.0;
    }

    bool SketchDocument::hasOwnLength(const NodeRef& symbol) const {
        return isSymbol(symbol) && node(symbol).isSpare(jitnodes::definitionLengthParam) && node(symbol).baseFloat(jitnodes::definitionLengthParam) > 0.0f;
    }

    void SketchDocument::setSymbolLength(const NodeRef& symbol, double frames) {
        requireUnlocked();
        requireSymbol(symbol);
        if (!std::isfinite(frames) || frames < 0.0 || frames > double(FrameRange::kMostFrames)) {
            throw std::runtime_error("a symbol's length is a number of frames, or 0 for its last key");
        }
        if (frames == 0.0 ? !hasOwnLength(symbol) : hasOwnLength(symbol) && symbolLength(symbol) == double(float(frames))) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::Node& definition = node(symbol);
        if (frames == 0.0) {
            definition.removeSpareFloat(jitnodes::definitionLengthParam);
        } else if (definition.isSpare(jitnodes::definitionLengthParam)) {
            definition.setFloat(jitnodes::definitionLengthParam, float(frames));
        } else {
            definition.addSpareFloat(jitnodes::definitionLengthParam, float(frames));
        }
        network().markDirty(symbol.id);
        commitGraphEdit(before, "Change Symbol Length");
    }

    double SketchDocument::instanceFrameAt(const NodeRef& instance, double frame) const {
        const NodeRef inner = instanceNodeOf(instance);
        return inner.valid() ? static_cast<const InstanceNode&>(node(inner)).frameAt(frame) : frame;
    }

    SketchDocument::InstanceCycle SketchDocument::instanceCycle(const NodeRef& instance, const FrameRange& range) const {
        InstanceCycle cycle;
        const NodeRef inner = instanceNodeOf(instance);
        if (!inner.valid()) {
            return cycle;
        }
        const auto& own = static_cast<const InstanceNode&>(node(inner));
        cycle.mode = own.timeMode();
        cycle.length = own.lengthInFrames();
        if (cycle.length <= 0.0 || cycle.mode == jitnodes::InstanceTime::frame) {
            return cycle;
        }
        const bool once = cycle.mode == jitnodes::InstanceTime::once;
        if (!own.isAnimated("timeSpeed") && !own.isAnimated("timeOffset")) {
            const double speed = double(own.baseFloat("timeSpeed")), offset = double(own.baseFloat("timeOffset"));
            if (speed == 0.0) {
                return cycle;
            }
            const double lasts = cycle.length / std::abs(speed);
            if (once) {
                cycle.begins = speed > 0.0 ? offset : offset - lasts;
                cycle.ends = *cycle.begins + lasts;
            } else if (lasts >= 1.0) {
                for (double k = std::ceil((double(range.first) - offset) / lasts - 1e-6); offset + k * lasts <= double(range.last) + 1e-6; ++k) {
                    cycle.starts.push_back(offset + k * lasts);
                }
            }
            return cycle;
        }
        double before = own.positionAt(double(range.first) - 1.0);
        for (int frame = range.first; frame <= range.last; ++frame) {
            const double at = own.positionAt(double(frame));
            if (!once && std::floor(at / cycle.length) != std::floor(before / cycle.length)) {
                cycle.starts.push_back(double(frame));
            }
            if (once && !cycle.begins && at >= 0.0 && at < cycle.length) {
                cycle.begins = double(frame);
            }
            if (once && !cycle.ends && at >= cycle.length) {
                cycle.ends = double(frame);
            }
            before = at;
        }
        return cycle;
    }

    SketchDocument::InstanceTiming SketchDocument::timingOf(const InstanceNode& instance) const {
        InstanceTiming timing;
        timing.still = instance.timeMode() == jitnodes::InstanceTime::frame;
        timing.speed = double(instance.baseFloat("timeSpeed"));
        timing.offset = double(instance.baseFloat("timeOffset"));
        timing.plain = !instance.isAnimated("timeSpeed") && !instance.isAnimated("timeOffset") && timing.speed > 0.0;
        timing.heldFrame = instance.frameAt(time() * frameRate());
        return timing;
    }

    void SketchDocument::retimeCopies(Network& copies, const InstanceTiming& timing) {
        const double fps = frameRate();
        const bool still = timing.still;
        const double speed = timing.speed, offset = timing.offset;
        if (!still && (!timing.plain || (speed == 1.0 && offset == 0.0))) {
            return;
        }
        const double held = timing.heldFrame / fps;
        const auto retimed = [&](std::vector<jitnodes::Keyframe> keys) {
            for (jitnodes::Keyframe& key : keys) {
                key.time = offset / fps + key.time / speed;
                key.inSlope = float(double(key.inSlope) * speed);
                key.outSlope = float(double(key.outSlope) * speed);
            }
            return keys;
        };
        visitInside(copies, [&](Network& net, NodeId id) {
            jitnodes::Node& each = net.node(id);
            if (auto* inner = dynamic_cast<InstanceNode*>(&each)) {
                if (still) {
                    const double shown = inner->frameAt(held * fps);
                    inner->clearAnimation("timeFrame");
                    inner->setFloat("timeMode", 2.0f);
                    inner->setFloat("timeFrame", float(shown));
                } else if (!inner->isAnimated("timeSpeed") && !inner->isAnimated("timeOffset")) {
                    inner->setFloat("timeOffset", float(offset + double(inner->baseFloat("timeOffset")) / speed));
                    inner->setFloat("timeSpeed", float(double(inner->baseFloat("timeSpeed")) * speed));
                }
            }
            for (const std::string& name : each.floatNames()) {
                const std::vector<std::uint32_t> layers = each.animLayersOf(name);
                if (each.keyframes(name).empty() && layers.empty()) {
                    continue;
                }
                if (still) {
                    const float value = net.paramValueQuiet(id, name, held);
                    each.clearAnimation(name);
                    each.setFloat(name, value);
                    continue;
                }
                if (!each.keyframes(name).empty()) {
                    each.setKeyframes(name, retimed(each.keyframes(name)));
                }
                for (const std::uint32_t layer : layers) {
                    if (!each.layerKeyframes(name, layer).empty()) {
                        each.setLayerKeyframes(name, layer, retimed(each.layerKeyframes(name, layer)));
                    }
                }
            }
            net.markDirty(id);
        });
    }

    void SketchDocument::follow(const NodeRef& inner, const std::string& spare, const NodeRef& target, const std::string& param, bool text) {
        InstanceNode& instance = instanceAt(*this, inner);
        if (text) {
            instance.followString(spare, node(target).getString(param));
        } else {
            instance.clearAnimation(spare);
            instance.setExpression(spare, linkTo(networkOf(inner.scope), inner.id, networkOf(target.scope), target.id, param));
        }
        networkOf(inner.scope).markDirty(inner.id);
    }

    std::vector<std::string> SketchDocument::settleInstances(const NodeRef& symbol) {
        // A copy of an exposed object made inside the symbol is not exposed too: the older one keeps the name.
        std::map<std::string, std::uint32_t> firstOf;
        Network& contents = *contentsOf(node(symbol));
        const auto eachTag = [&contents](const std::function<void(jitnodes::Node&, const std::string& tag, const std::string& spare)>& visit) {
            visitInside(contents, [&](Network& net, NodeId id) {
                const std::vector<std::string> tags = net.node(id).tags();
                for (const std::string& tag : tags) {
                    std::string spare, param;
                    if (jitnodes::parseExposeTag(tag, spare, param)) {
                        visit(net.node(id), tag, spare);
                    }
                }
            });
        };
        eachTag([&](jitnodes::Node& each, const std::string&, const std::string& spare) {
            const auto [at, added] = firstOf.emplace(spare, each.uid());
            at->second = (std::min)(at->second, each.uid());
        });
        eachTag([&](jitnodes::Node& each, const std::string& tag, const std::string& spare) {
            if (firstOf[spare] != each.uid()) {
                each.removeTag(tag);
            }
        });

        const std::vector<ExposedParam> exposed = exposedParams(symbol);
        std::set<std::string> wanted;
        for (const ExposedParam& each : exposed) {
            for (const auto& [spare, param] : each.params) {
                wanted.insert(spare);
            }
        }
        std::set<std::string> lost;
        for (const NodeRef& object : instancesOf(symbol)) {
            const NodeRef inner = instanceNodeOf(object);
            InstanceNode& instance = instanceAt(*this, inner);
            for (const std::string& spare : instance.spareNames()) {
                if (wanted.count(spare) == 0) {
                    // Followed ones read nothing but the definition.
                    const std::string start = "ch(\"/" + node(symbol).name() + "/";
                    if (instance.expression(spare).compare(0, start.size(), start) != 0) {
                        lost.insert(instance.paramTagValue(spare, "kind").value_or("") == "color" ? instance.paramTagValue(spare, "group").value_or(spare) : spare);
                    }
                    instance.removeSpareFloat(spare);
                }
            }
            for (const std::string& spare : instance.spareStringNames()) {
                if (wanted.count(spare) == 0) {
                    if (!instance.follows(spare)) {
                        lost.insert(spare);
                    }
                    instance.removeSpareString(spare);
                }
            }
            for (const ExposedParam& each : exposed) {
                const jitnodes::Node& source = node(each.node);
                for (const auto& [spare, param] : each.params) {
                    if (each.text) {
                        if (!instance.isSpareString(spare)) {
                            instance.addSpareString(spare, std::string());
                            follow(inner, spare, each.node, param, true);
                        } else if (instance.follows(spare) && instance.getString(spare) != source.getString(param)) {
                            follow(inner, spare, each.node, param, true);
                        }
                        continue;
                    }
                    if (instance.isSpare(spare)) {
                        continue;
                    }
                    instance.addSpareFloat(spare, source.getFloat(param));
                    std::vector<std::string> tags;
                    for (const std::string& tag : source.paramTags(param)) {
                        if (tag.rfind("group:", 0) != 0) {
                            tags.push_back(tag);
                        }
                    }
                    if (each.colour) {
                        tags.push_back("group:" + each.name);
                    }
                    instance.setParamTags(spare, tags);
                    follow(inner, spare, each.node, param, false);
                }
            }
        }
        return std::vector<std::string>(lost.begin(), lost.end());
    }

    std::string SketchDocument::settleGraphEdit(std::uint64_t since) {
        const std::vector<NodeRef> all = symbols();
        if (all.empty()) {
            return {};
        }
        std::vector<NodeId> touched;
        const bool every = !network().touchedSince(since, touched);
        std::string note;
        for (const NodeRef& symbol : all) {
            if (!every && std::find(touched.begin(), touched.end(), symbol.id) == touched.end()) {
                continue;
            }
            for (const std::string& name : settleInstances(symbol)) {
                note += (note.empty() ? "" : ", ") + name;
            }
        }
        return note.empty() ? note : "The instances' own values went with what " + std::string("is no longer exposed: ") + note;
    }

}
