#include "curvy/document/sketchdocument.h"

#include "curvy/document/imagechain.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/ramp.h>
#include <jitnodes/graph/serialize.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <stdexcept>

namespace curvy {

    using jitnodes::Network;
    using jitnodes::NodeId;

    // Where each node of `net` is used: (consumer, input index) pairs per node.
    class NodeUsers {
    public:
        explicit NodeUsers(const Network& net) {
            for (const NodeId id : net.nodeIds()) {
                for (int i = 0; i < net.node(id).inputCount(); ++i) {
                    const NodeId from = net.inputOf(id, i);
                    if (from != jitnodes::invalidNodeId) {
                        users_[from].emplace_back(id, i);
                    }
                }
            }
        }

        const std::vector<std::pair<NodeId, int>>& of(NodeId id) const {
            static const std::vector<std::pair<NodeId, int>> none;
            const auto found = users_.find(id);
            return found == users_.end() ? none : found->second;
        }

        // The nodes that hold a layer, a group or the document together.
        static bool isStructural(const jitnodes::Node& node) {
            return node.hasTag(objectMergeTag) || node.hasTag(rootMergeTag) || node.hasTag(rootRenderTag);
        }

    private:
        std::map<NodeId, std::vector<std::pair<NodeId, int>>> users_;
    };

    std::string SketchDocument::refuseGraphEdit(const NodeRef& ref, bool removing) const {
        const jitnodes::Node& target = node(ref);
        if (removing) {
            return NodeUsers::isStructural(target)
                ? "a layer's or group's merge, and the document's merge and render, cannot be deleted" : std::string();
        }
        return target.hasTag(rootRenderTag) ? "the input of the document's render is fixed" : std::string();
    }

    std::string SketchDocument::refuseGraphRemoval(const std::vector<NodeRef>& nodes) const {
        const std::vector<NodeRef> all = artboards();
        const bool some = std::any_of(nodes.begin(), nodes.end(), [&](const NodeRef& ref) { return std::find(all.begin(), all.end(), ref) != all.end(); });
        const bool every = std::all_of(all.begin(), all.end(), [&](const NodeRef& ref) { return std::find(nodes.begin(), nodes.end(), ref) != nodes.end(); });
        if (some && every) {
            return "a document keeps at least one artboard";
        }
        for (const NodeRef& camera : some ? cameras() : std::vector<NodeRef>()) {
            const NodeRef target(network().findNode(node(camera).getString("artboard")));
            if (std::find(nodes.begin(), nodes.end(), target) != nodes.end() && std::find(nodes.begin(), nodes.end(), camera) == nodes.end()) {
                return objectLabel(node(camera)) + " looks at " + objectLabel(node(target)) + ": point it at another artboard or remove it first";
            }
        }
        for (const NodeRef& symbol : nodes) {
            if (!isSymbol(symbol)) {
                continue;
            }
            std::size_t staying = 0;
            for (const NodeRef& instance : instancesOf(symbol)) {
                staying += isWithin(instance, nodes) ? 0 : 1;
            }
            if (staying > 0) {
                return "the symbol '" + objectLabel(node(symbol)) + "' has " + std::to_string(staying) + (staying == 1 ? " instance" : " instances") +
                       ": delete it in the Symbols panel, which detaches them";
            }
        }
        return GraphDocument::refuseGraphRemoval(nodes);
    }

    std::string SketchDocument::refuseGraphAdd(std::uint32_t scope, const std::string& type) const {
        if (scope != 0 && type == artboardNodeType) {
            return "an artboard belongs in the document's own graph, not inside a layer, a group or a shape";
        }
        if (scope != 0 && type == cameraNodeType) {
            return "a camera belongs in the document's own graph, not inside a layer, a group or a shape";
        }
        for (NodeRef owner = parentOfScope(scope); owner.valid(); owner = parentOfScope(owner.scope)) {
            const jitnodes::Node& subnet = node(owner);
            if (dynamic_cast<const ObjectNode*>(&subnet) != nullptr && subnet.getFloat("locked") >= 0.5f) {
                return subnet.name() + " is locked";
            }
        }
        return {};
    }

    std::string SketchDocument::refuseGraphCopy(const NodeRef& ref) const {
        const jitnodes::Node& target = node(ref);
        if (NodeUsers::isStructural(target) || target.hasTag(layerTag) || target.hasTag(groupTag) || target.hasTag(symbolTag)) {
            return "layers, groups, symbols and the document's own nodes cannot be copied";
        }
        return {};
    }

    bool SketchDocument::isInternalTag(const NodeRef& ref, const std::string& tag, const std::string& param) const {
        const auto startsAs = [&tag](const std::vector<std::string>& starts) {
            return std::any_of(starts.begin(), starts.end(), [&tag](const std::string& start) { return tag.compare(0, start.size(), start) == 0; });
        };
        if (param.empty()) {
            return tag == layerTag || tag == groupTag || tag == shapeTag || tag == symbolTag || startsAs({"object:", "document:", "label:", "swatch:", "expose:"});
        }
        return startsAs({"kind:", "group:", "channel:", "combine:", "choices:", "quantity:", "keys:"}) ||
               (hasNode(ref) && node(ref).typeName() == jitnodes::instanceNodeType && startsAs({"unit:", "min:", "max:"}));
    }

    std::string SketchDocument::refuseTagEdit(const NodeRef& ref, const std::vector<std::string>& tags) const {
        const std::set<std::string> reserved = {objectMergeTag, layerTag, groupTag, shapeTag, symbolTag, rootMergeTag, rootRenderTag, imageDisplayTag};
        const auto reservedOf = [&](const std::vector<std::string>& all) {
            std::set<std::string> found;
            for (const std::string& tag : all) {
                if (reserved.count(tag) != 0) {
                    found.insert(tag);
                }
            }
            return found;
        };
        return reservedOf(node(ref).tags()) == reservedOf(tags)
            ? std::string() : "the tags layer, group, shape, symbol, object:merge, document:merge, document:render and document:image mark what the document relies on";
    }

    void SketchDocument::setNodeBypassed(const NodeRef& ref, bool bypassed) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        if (NodeUsers::isStructural(node(ref))) {
            throw std::runtime_error("a layer's or group's merge, and the document's merge and render, cannot be bypassed");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        node(ref).setBypassed(bypassed);
        commitGraphEdit(before, bypassed ? "Bypass Node" : "Enable Node");
    }

    void SketchDocument::setNodeFrozen(const NodeRef& ref, bool frozen) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        if (frozen) {
            networkOf(ref.scope).freezeNode(ref.id);
        } else {
            node(ref).setFrozenGeometry(nullptr);
        }
        commitGraphEdit(before, frozen ? "Freeze Node" : "Unfreeze Node");
    }

    void SketchDocument::setNodeDisplayed(const NodeRef& ref) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        if (ref.scope != 0 && objecttree::asShapeObject(node(parentOfScope(ref.scope))) == nullptr) {
            throw std::runtime_error("the display node of a layer or group is its merge; only the document's graph and a shape object can show another node");
        }
        if (const jitnodes::Node& shown = node(ref); shown.outputType() == jitnodes::PortType::image && dynamic_cast<const jitnodes::RendererNode*>(&shown) == nullptr) {
            setImageDisplay(ref);
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        networkOf(ref.scope).setDisplayNode(ref.id);
        commitGraphEdit(before, "Display Node");
    }

    NodeRef SketchDocument::groupNode(const NodeRef& node) {
        if (!hasNode(node)) {
            throw std::runtime_error("no such node");
        }
        // A node of a shape object's chain groups the shape object.
        const NodeRef holder = node.scope != 0 ? parentOfScope(node.scope) : kNoNode;
        const NodeRef ref = holder.valid() && hasNode(holder) && objecttree::asShapeObject(this->node(holder)) != nullptr ? holder : node;
        Network& net = networkOf(ref.scope);
        const NodeUsers users(net);

        // The node and everything that feeds it become the group's contents.
        std::vector<NodeId> members;
        std::set<NodeId> seen;
        std::vector<NodeId> pending{ref.id};
        while (!pending.empty()) {
            const NodeId id = pending.back();
            pending.pop_back();
            if (!seen.insert(id).second) {
                continue;
            }
            members.push_back(id);
            for (int i = 0; i < net.node(id).inputCount(); ++i) {
                const NodeId from = net.inputOf(id, i);
                if (from != jitnodes::invalidNodeId) {
                    pending.push_back(from);
                }
            }
        }
        for (const NodeId id : members) {
            const jitnodes::Node& member = net.node(id);
            if (member.typeName() == artboardNodeType) {
                throw std::runtime_error("an artboard cannot be put in a group");
            }
            if (member.typeName() == cameraNodeType) {
                throw std::runtime_error("a camera cannot be put in a group");
            }
            if (NodeUsers::isStructural(member) || objecttree::asContainer(member) != nullptr) {
                throw std::runtime_error("layers, groups and their merge cannot be put in a group this way");
            }
            if (id != ref.id) {
                for (const auto& [consumer, index] : users.of(id)) {
                    if (seen.count(consumer) == 0) {
                        throw std::runtime_error("'" + member.name() + "' also feeds a node outside the group");
                    }
                    (void)index;
                }
            }
        }

        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeId group = net.addNode(objectNodeType, net.uniqueName("Group1"));
        net.node(group).addTag(groupTag);
        auto& object = static_cast<ObjectNode&>(net.node(group));

        std::vector<jitnodes::NodeClip> clips;
        for (const NodeId id : members) {
            clips.push_back(jitnodes::copyNode(net, id));
        }
        const std::vector<NodeId> pasted = jitnodes::pasteNodes(object.network(), clips);
        const auto at = std::find(members.begin(), members.end(), ref.id);
        const NodeId pastedTarget = pasted[std::size_t(at - members.begin())];
        object.network().connect(pastedTarget, object.mergeId(), 0);

        const std::vector<std::pair<NodeId, int>> consumers = users.of(ref.id);
        const bool wasDisplay = net.displayNode() == ref.id;
        for (const NodeId id : members) {
            net.removeNode(id);
        }
        for (const auto& [consumer, index] : consumers) {
            if (seen.count(consumer) == 0) {
                net.connect(group, consumer, index);
            }
        }
        if (wasDisplay) {
            net.setDisplayNode(group);
        }
        commitGraphEdit(before, "Group");
        return NodeRef(ref.scope, group);
    }

    namespace {

        // Whether an expression or ramp of the node itself reads `name.something`; what only a path of it steps through is relinked instead.
        bool readsByName(const jitnodes::Node& node, const std::string& name) {
            const auto wordChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; };
            bool reads = false;
            node.forEachExpression([&](const std::string& text) {
                bool quoted = false;
                for (std::size_t i = 0; i < text.size(); ++i) {
                    quoted = text[i] == '"' ? !quoted : quoted;
                    const bool starts = i == 0 || (!wordChar(text[i - 1]) && text[i - 1] != '.');
                    if (!quoted && starts && text.compare(i, name.size(), name) == 0 && i + name.size() < text.size() && text[i + name.size()] == '.') {
                        reads = true;
                    }
                }
            });
            if (name == "parent") {
                for (const std::string& ramp : node.rampNames()) {
                    reads = reads || !jitnodes::Ramp::parentReference(node.getString(ramp)).empty();
                }
            }
            return reads;
        }

    }

    std::vector<NodeRef> SketchDocument::ungroup(const NodeRef& ref) {
        if (!hasNode(ref) || !node(ref).hasTag(groupTag)) {
            throw std::runtime_error("only a group can be ungrouped");
        }
        requireUnlocked();
        if (lockedWithin(ref)) {
            throw std::runtime_error("the group is locked");
        }
        auto& object = static_cast<ObjectNode&>(node(ref));
        Network& inner = object.network();
        Network& net = networkOf(ref.scope);
        const std::string groupName = object.name();

        // Expressions across the group's edge would read something else, or nothing, afterwards.
        for (const NodeId id : inner.nodeIds()) {
            if (id == object.mergeId()) {
                continue;
            }
            for (const std::string& name : inner.node(id).referencedNodes()) {
                const bool parent = name == "parent" && readsByName(inner.node(id), name);
                const NodeId other = name == "parent" ? jitnodes::invalidNodeId : inner.findNode(name);
                if (parent || (other != jitnodes::invalidNodeId && other == object.mergeId())) {
                    throw std::runtime_error("an expression would break: '" + inner.node(id).name() + "' reads " +
                                             (name == "parent" ? std::string("parent.") : "the group's own '" + name + "'") + ", which goes with the group");
                }
            }
        }
        for (const NodeId id : net.nodeIds()) {
            const std::set<std::string>& names = net.node(id).referencedNodes();
            if (id != ref.id && names.count(groupName) != 0 && readsByName(net.node(id), groupName)) {
                throw std::runtime_error("an expression would break: '" + net.node(id).name() + "' reads the group '" + groupName + "', which goes");
            }
        }
        // Paths that cross the group's edge are relinked afterwards; only one to the group itself, which goes, refuses.
        const std::vector<jitnodes::PathLink> links = jitnodes::allPathLinks(network());
        const jitnodes::NodeChain groupChain = jitnodes::nodeChain(net, ref.id);

        const jitnodes::GraphSnapshot before = snapshotGraph();
        // What the items draw stays where it is: the group's transform goes into each of them.
        const NodeRef groupXform = ref;   // the group's transform is its own
        std::set<double> keyTimes;
        const bool animated = transformAnimation(groupXform, keyTimes);
        const double rotNow = net.paramValueAt(ref.id, "rot", network().time());
        const auto relative = [this, groupXform](double t) { return transformMatrixAt(groupXform, t); };
        const auto shift = [&net, ref, rotNow](double t) { return double(net.paramValueAt(ref.id, "rot", t)) - rotNow; };
        for (const NodeRef& item : itemsOf(ref)) {
            std::string why;
            if (!carryItem(item, relative, shift, animated, keyTimes, why)) {
                const std::string name = node(item).name();
                restoreGraph(before);
                throw std::runtime_error("'" + name + "' cannot keep its place: " + why);
            }
        }

        const std::vector<NodeId> outputs = objecttree::mergeInputs(inner, object.mergeId());
        const std::vector<std::pair<NodeId, int>> consumers = NodeUsers(net).of(ref.id);
        for (const auto& [consumer, index] : consumers) {
            (void)index;
            if (outputs.size() > 1 && net.node(consumer).typeName() != "merge") {
                restoreGraph(before);
                throw std::runtime_error("the group holds several things and what it feeds takes only one");
            }
        }

        std::vector<NodeId> contents;
        for (const NodeId id : inner.nodeIds()) {
            if (id != object.mergeId()) {
                contents.push_back(id);
            }
        }
        std::vector<jitnodes::NodeClip> clips;
        for (const NodeId id : contents) {
            clips.push_back(jitnodes::copyNode(inner, id));
        }
        const std::vector<NodeId> pasted = jitnodes::pasteNodes(net, clips);
        const auto mapped = [&](NodeId old) {
            return pasted[std::size_t(std::find(contents.begin(), contents.end(), old) - contents.begin())];
        };
        std::vector<NodeId> replacement;
        for (const NodeId out : outputs) {
            replacement.push_back(mapped(out));
        }

        for (const auto& [consumer, index] : consumers) {
            if (net.node(consumer).typeName() == "merge") {
                std::vector<NodeId> order;
                for (int i = 0; i < net.node(consumer).inputCount(); ++i) {
                    const NodeId from = net.inputOf(consumer, i);
                    if (from == ref.id) {
                        order.insert(order.end(), replacement.begin(), replacement.end());
                    } else if (from != jitnodes::invalidNodeId) {
                        order.push_back(from);
                    }
                }
                objecttree::setMergeInputs(net, consumer, order);
            } else if (!replacement.empty()) {
                net.connect(replacement.front(), consumer, index);
            }
        }
        if (net.displayNode() == ref.id && !replacement.empty()) {
            net.setDisplayNode(replacement.front());
        }
        jitnodes::ChainMoves moves;
        for (std::size_t i = 0; i < contents.size(); ++i) {
            jitnodes::NodeChain from = groupChain;
            from.push_back(clips[i].name);
            jitnodes::NodeChain to = groupChain;
            to.back() = net.node(pasted[i]).name();
            moves[from] = to;
        }
        net.removeNode(ref.id);
        const jitnodes::Relinked relinked = jitnodes::relinkPaths(network(), links, moves);
        if (!relinked.lost.empty()) {
            restoreGraph(before);
            throw std::runtime_error("an expression would break: " + relinked.lost.front());
        }
        reportRewrites(relinked);
        commitGraphEdit(before, "Ungroup");
        flushRewrites();

        std::vector<NodeRef> result;
        for (const NodeId id : replacement) {
            result.emplace_back(ref.scope, id);
        }
        return result;
    }

}
