#include "curvy/document/transformtarget.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace curvy {

    namespace {

        using jitnodes::Network;
        using jitnodes::NodeId;

        constexpr const char* const transformNodeType = "transform";

        TransformTarget refused(const std::string& why) {
            TransformTarget target;
            target.message = why;
            return target;
        }

        TransformTarget objectTarget(const NodeRef& object, const std::string& note = std::string()) {
            TransformTarget target;
            target.kind = TransformTarget::Kind::Object;
            target.transform = object;
            target.message = note;
            return target;
        }

        std::string quoted(const GraphDocument& document, const NodeRef& ref) {
            return "'" + document.node(ref).name() + "'";
        }

        // The outermost asset instance around `ref` (definitions are not edited from the canvas); kNoNode when there is none.
        NodeRef outermostInstanceAround(const GraphDocument& document, const NodeRef& ref) {
            NodeRef found;
            for (NodeRef owner = document.parentOfScope(ref.scope); owner.valid() && document.hasNode(owner);
                 owner = document.parentOfScope(owner.scope)) {
                if (document.node(owner).isAssetInstance()) {
                    found = owner;
                }
            }
            return found;
        }

        int wiredInputs(const Network& network, NodeId id) {
            int count = 0;
            for (int input = 0; input < network.node(id).inputCount(); ++input) {
                if (network.inputOf(id, input) != jitnodes::invalidNodeId) {
                    ++count;
                }
            }
            return count;
        }

        bool isLook(const jitnodes::Node& node) {
            return node.typeName() == fillNodeType || node.typeName() == strokeNodeType || node.isAssetInstance();   // a stroke asset is a look
        }

        // The number of ways from `from` to `display` along the wires (one per wired input), counted up to 2.
        int pathsTo(const Network& network, NodeId from, NodeId display, std::unordered_map<NodeId, int>& memo) {
            if (from == display) {
                return 1;
            }
            if (const auto found = memo.find(from); found != memo.end()) {
                return found->second;
            }
            memo[from] = 0;   // a cycle counts as no way
            int total = 0;
            for (const NodeId consumer : network.consumersOf(from)) {
                total = (std::min)(2, total + pathsTo(network, consumer, display, memo));
                if (total == 2) {
                    break;
                }
            }
            memo[from] = total;
            return total;
        }

        TransformTarget localTarget(const GraphDocument& document, const NodeRef& start) {
            const NodeRef geometry = shapeOf(document, shapeEntryOf(document, start));
            if (!geometry.valid()) {
                return refused(quoted(document, start) + " is not part of a shape");
            }
            const Network& network = document.networkOf(geometry.scope);
            const NodeId display = network.displayNode();
            if (!network.hasNode(display)) {
                return refused(quoted(document, geometry) + " is not shown: its network shows nothing");
            }
            std::unordered_map<NodeId, int> memo;
            const int ways = pathsTo(network, geometry.id, display, memo);
            if (ways == 0) {
                return refused(quoted(document, geometry) + " is not shown: it does not reach '" + network.node(display).name() + "'");
            }
            if (ways > 1) {
                return refused(quoted(document, geometry) + " reaches '" + network.node(display).name() +
                               "' more than one way: a local transform on one of them would not move all of it");
            }
            std::vector<NodeId> path{geometry.id};
            while (path.back() != display) {
                const std::size_t length = path.size();
                for (const NodeId consumer : network.consumersOf(path.back())) {
                    const auto found = memo.find(consumer);
                    if (consumer == display || (found != memo.end() && found->second > 0)) {
                        path.push_back(consumer);
                        break;
                    }
                }
                if (path.size() == length) {
                    return refused(quoted(document, geometry) + " is not shown");
                }
            }
            // The last transform node on the path; refused when geometry from elsewhere joins the path before it.
            std::size_t join = path.size();
            std::size_t last = path.size();
            for (std::size_t i = 0; i < path.size(); ++i) {
                if (i > 0 && join == path.size() && wiredInputs(network, path[i]) > 1) {
                    join = i;
                }
                if (network.node(path[i]).typeName() == transformNodeType) {
                    last = i;
                }
            }
            if (last < path.size()) {
                const NodeRef found(geometry.scope, path[last]);
                if (join <= last) {
                    return refused(quoted(document, found) + " also transforms what '" + network.node(path[join]).name() +
                                   "' joins to it: use Object mode, or add a transform before it");
                }
                TransformTarget target;
                target.kind = TransformTarget::Kind::Local;
                target.transform = found;
                return target;
            }
            // None: one goes before the first look, join or the display node, whichever comes first.
            TransformTarget target;
            target.kind = TransformTarget::Kind::MakeLocal;
            std::size_t cut = 1;
            while (cut < path.size() && cut < join && path[cut] != display && !isLook(network.node(path[cut]))) {
                ++cut;
            }
            target.after = NodeRef(geometry.scope, path[cut - 1]);
            if (cut < path.size()) {
                target.before = NodeRef(geometry.scope, path[cut]);
            }
            return target;
        }

    }

    TransformTarget resolveTransformTarget(const GraphDocument& document, const NodeRef& picked, TransformMode mode) {
        if (!picked.valid() || !document.hasNode(picked)) {
            return refused("no such node");
        }
        if (const NodeRef instance = outermostInstanceAround(document, picked); instance.valid()) {
            return objectTarget(instance, mode == TransformMode::Local ? quoted(document, picked) + " is inside the asset instance " +
                                                                             quoted(document, instance) + ": its transform is changed"
                                                                       : std::string());
        }
        const NodeRef holder = objecttree::asShapeObject(document.node(picked)) != nullptr ? picked : document.parentOfScope(picked.scope);
        if (holder.valid() && document.instanceNodeOf(holder).valid()) {
            return objectTarget(holder);   // an instance of a symbol has no shape of its own
        }
        const jitnodes::Node& node = document.node(picked);
        if (mode == TransformMode::Local) {
            if (const ObjectNode* container = objecttree::asContainer(node)) {
                return objectTarget(picked, quoted(document, picked) + " is a " + (container->hasTag(layerTag) ? "layer" : "group") +
                                                " and has no shape of its own: its object transform is changed");
            }
            return localTarget(document, picked);
        }
        if (node.hasObjectTransform()) {
            return objectTarget(picked);
        }
        for (NodeRef owner = document.parentOfScope(picked.scope); owner.valid() && document.hasNode(owner);
             owner = document.parentOfScope(owner.scope)) {
            if (document.node(owner).hasObjectTransform()) {
                return objectTarget(owner);
            }
        }
        return refused(quoted(document, picked) + " is in no object");
    }

    NodeRef transformObjectOf(const GraphDocument& document, const NodeRef& picked, TransformMode mode) {
        const TransformTarget target = resolveTransformTarget(document, picked, mode);
        return target.kind == TransformTarget::Kind::Object ? target.transform : kNoNode;
    }

    const char* transformModeName(TransformMode mode) {
        return mode == TransformMode::Object ? "object" : "local";
    }

    std::optional<TransformMode> transformModeFromName(const std::string& name) {
        if (name == "object") {
            return TransformMode::Object;
        }
        if (name == "local") {
            return TransformMode::Local;
        }
        return std::nullopt;
    }

}
