#include "curvy/document/graphdocument.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/artboardnode.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/effectnodes.h"
#include "curvy/document/flarenode.h"
#include "curvy/document/imagechain.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/document/textnode.h"

#include <jitnodes/graph/animation.h>
#include <jitnodes/graph/editNode.h>
#include <jitnodes/graph/instanceNode.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <tuple>

namespace curvy {

    GraphDocument::GraphDocument() {
        renewGraphToken();
        network_->setStampAnonymousShapes(true);
        registerObjectNodes();
        registerAppearanceNodes();
        registerRenderNode();
        registerArtboardNode();
        registerCameraNode();
        registerEffectNodes();
        registerLightNode();
        registerTextNodes();
        registerImageNode();
    }

    void GraphDocument::graphChanged() {
        countEdit();
        markModified();
        updateAllViews();
        onGraphChanged(*this);
    }

    void GraphDocument::timeChanged(bool graphAffected) {
        if (graphAffected) {
            updateAllViews();
        }
    }

    std::vector<jitnodes::NodeId> GraphDocument::childPath(const NodeRef& subnet) const {
        std::vector<jitnodes::NodeId> path = scopePaths_.at(subnet.scope);
        path.push_back(subnet.id);
        return path;
    }

    std::uint32_t GraphDocument::scopeOf(const std::vector<jitnodes::NodeId>& path) const {
        const auto found = scopeIndex_.find(path);
        if (found != scopeIndex_.end()) {
            return found->second;
        }
        if (!path.empty()) {
            scopeOf(std::vector<jitnodes::NodeId>(path.begin(), path.end() - 1));   // parentOfScope needs the enclosing scope to exist
        }
        const std::uint32_t scope = static_cast<std::uint32_t>(scopePaths_.size());
        scopePaths_.push_back(path);
        scopeIndex_.emplace(path, scope);
        return scope;
    }

    bool GraphDocument::findPath(const jitnodes::Network& from, const jitnodes::Network* target, std::vector<jitnodes::NodeId>& path) {
        if (&from == target) {
            return true;
        }
        for (const jitnodes::NodeId id : from.nodeIds()) {
            if (const jitnodes::Network* child = contentsOf(from.node(id))) {
                path.push_back(id);
                if (findPath(*child, target, path)) {
                    return true;
                }
                path.pop_back();
            }
        }
        return false;
    }

    std::optional<std::uint32_t> GraphDocument::scopeOfNetwork(const jitnodes::Network* network) {
        if (network == nullptr) {
            return std::nullopt;
        }
        for (std::uint32_t scope = 0; scope < scopeCount(); ++scope) {
            if (findNetwork(scope) == network) {
                return scope;
            }
        }
        std::vector<jitnodes::NodeId> path;
        if (!findPath(*network_, network, path)) {
            return std::nullopt;
        }
        return scopeOf(path);
    }

    const jitnodes::Network* GraphDocument::findNetwork(std::uint32_t scope) const {
        if (scope >= scopePaths_.size()) {
            return nullptr;
        }
        const jitnodes::Network* net = network_.get();
        for (jitnodes::NodeId id : scopePaths_[scope]) {
            if (!net->hasNode(id)) {
                return nullptr;
            }
            net = net->node(id).childNetwork();
            if (net == nullptr) {
                return nullptr;
            }
        }
        return net;
    }

    jitnodes::Network* GraphDocument::findNetwork(std::uint32_t scope) {
        jitnodes::Network* net = const_cast<jitnodes::Network*>(static_cast<const GraphDocument*>(this)->findNetwork(scope));
        // A subnet normally takes its time from its node's cook, which an object's own cook inside the subnet (a layer or group) never goes
        // through. The parent is not told: the root already marks the subnet nodes that depend on the time when its own time moves.
        if (net != nullptr && net != network_.get() && (net->time() != network_->time() || net->fps() != network_->fps())) {
            const bool notify = net->setPropagateToParent(false);
            net->setFps(network_->fps());
            net->setTime(network_->time());
            net->setPropagateToParent(notify);
        }
        return net;
    }

    jitnodes::Network& GraphDocument::networkOf(std::uint32_t scope) {
        jitnodes::Network* net = findNetwork(scope);
        if (net == nullptr) {
            throw std::runtime_error("the subnet of scope " + std::to_string(scope) + " does not exist");
        }
        return *net;
    }

    const jitnodes::Network& GraphDocument::networkOf(std::uint32_t scope) const {
        const jitnodes::Network* net = findNetwork(scope);
        if (net == nullptr) {
            throw std::runtime_error("the subnet of scope " + std::to_string(scope) + " does not exist");
        }
        return *net;
    }

    bool GraphDocument::hasNode(const NodeRef& ref) const {
        const jitnodes::Network* net = findNetwork(ref.scope);
        return net != nullptr && ref.valid() && net->hasNode(ref.id);
    }

    NodeRef GraphDocument::parentOfScope(std::uint32_t scope) const {
        const std::vector<jitnodes::NodeId>& path = scopePaths_.at(scope);
        if (path.empty()) {
            return kNoNode;
        }
        const std::vector<jitnodes::NodeId> up(path.begin(), path.end() - 1);
        return NodeRef(scopeIndex_.at(up), path.back());
    }

    std::vector<std::uint32_t> GraphDocument::uidsOfShapeKey(const std::string& key) {
        std::vector<std::uint32_t> uids;
        std::size_t start = 0;
        while (start <= key.size()) {
            std::size_t end = key.find('/', start);
            const bool last = end == std::string::npos;
            if (last) {
                end = key.find_first_of("#@", start);
                if (end == std::string::npos) {
                    end = key.size();
                }
            }
            if (end == start) {
                return {};
            }
            std::uint64_t uid = 0;
            for (std::size_t i = start; i < end; ++i) {
                const char c = key[i];
                const int digit = c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'z' ? c - 'a' + 10 : -1);
                if (digit < 0 || (uid = uid * 36 + std::uint64_t(digit)) > 0xFFFFFFFFull) {
                    return {};
                }
            }
            uids.push_back(std::uint32_t(uid));
            if (last) {
                break;
            }
            start = end + 1;
        }
        return uids;
    }

    void GraphDocument::indexUids(jitnodes::Network& net, std::vector<jitnodes::NodeId>& path) {
        const std::uint32_t scope = scopeOf(path);
        for (const jitnodes::NodeId id : net.nodeIds()) {
            jitnodes::Node& node = net.node(id);
            uidIndex_[node.uid()] = NodeRef(scope, id);
            if (jitnodes::Network* child = contentsOf(node)) {
                path.push_back(id);
                indexUids(*child, path);
                path.pop_back();
            }
        }
    }

    NodeRef GraphDocument::nodeOfUid(std::uint32_t uid) {
        if (uid == 0) {
            return kNoNode;
        }
        for (int attempt = 0; attempt < 2; ++attempt) {
            const auto found = uidIndex_.find(uid);
            if (found != uidIndex_.end() && hasNode(found->second) && node(found->second).uid() == uid) {
                return found->second;
            }
            if (attempt == 0) {
                uidIndex_.clear();
                std::vector<jitnodes::NodeId> path;
                indexUids(*network_, path);
            }
        }
        return kNoNode;
    }

    NodeRef GraphDocument::nodeForShapeKey(const std::string& key) {
        const std::vector<std::uint32_t> uids = shownUids(key);
        return uids.empty() ? kNoNode : nodeOfUid(uids.back());
    }

    jitnodes::Network* contentsOf(jitnodes::Node& node) {
        jitnodes::Network* child = node.childNetwork();
        return child != nullptr && !child->isMirrorEdge() ? child : nullptr;
    }

    const jitnodes::Network* contentsOf(const jitnodes::Node& node) {
        const jitnodes::Network* child = node.childNetwork();
        return child != nullptr && !child->isMirrorEdge() ? child : nullptr;
    }

    NodeRef GraphDocument::instanceNodeOf(const NodeRef& ref) const {
        if (!ref.valid() || !hasNode(ref)) {
            return kNoNode;
        }
        if (dynamic_cast<const jitnodes::InstanceNode*>(&node(ref)) != nullptr) {
            return ref;
        }
        if (const ObjectNode* shape = objecttree::asShapeObject(node(ref))) {
            for (const jitnodes::NodeId id : shape->network().nodeIds()) {
                if (dynamic_cast<const jitnodes::InstanceNode*>(&shape->network().node(id)) != nullptr) {
                    return NodeRef(scopeOfSubnet(ref), id);
                }
            }
        }
        return kNoNode;
    }

    NodeRef GraphDocument::definitionOf(const NodeRef& ref) const {
        const NodeRef instance = instanceNodeOf(ref);
        if (!instance.valid()) {
            return kNoNode;
        }
        const auto [network, id] = static_cast<const jitnodes::InstanceNode&>(node(instance)).definition();
        return network == network_.get() && network->node(id).hasTag(symbolTag) ? NodeRef(id) : kNoNode;
    }

    NodeRef GraphDocument::outerOf(const NodeRef& ref) const {
        if (ref.scope != 0) {
            return parentOfScope(ref.scope);
        }
        for (const NodeRef& object : editedInstances_) {
            if (definitionOf(object) == ref) {
                return object;
            }
        }
        return kNoNode;
    }

    void GraphDocument::setEditedInstances(std::vector<NodeRef> objects) {
        if (objects == editedInstances_) {
            return;
        }
        std::vector<NodeRef> touched = editedInstances_;
        touched.insert(touched.end(), objects.begin(), objects.end());
        editedInstances_ = std::move(objects);
        std::set<std::uint32_t> uids;
        for (const NodeRef& object : editedInstances_) {
            if (const NodeRef inner = instanceNodeOf(object); inner.valid()) {
                uids.insert(node(inner).uid());
            }
        }
        network_->setPlainInstances(std::move(uids));
        for (const NodeRef& object : touched) {
            if (const NodeRef inner = instanceNodeOf(object); inner.valid()) {
                networkOf(inner.scope).markDirty(inner.id, false);
            }
        }
    }

    void GraphDocument::indexInstances(const jitnodes::Network& net) {
        for (const jitnodes::NodeId id : net.nodeIds()) {
            const jitnodes::Node& node = net.node(id);
            if (node.typeName() == jitnodes::instanceNodeType) {
                instanceUids_.insert(node.uid());
            } else if (const jitnodes::Network* child = contentsOf(node)) {
                indexInstances(*child);
            }
        }
    }

    const std::unordered_set<std::uint32_t>& GraphDocument::instanceUids() {
        const GraphChanges changes = changesSince(instancesMark_);
        instancesMark_ = changes.mark;
        if (changes.everything) {
            instanceUids_.clear();
            indexInstances(*network_);
        }
        for (const NodeRef& ref : changes.nodes) {
            if (hasNode(ref) && node(ref).typeName() == jitnodes::instanceNodeType) {
                instanceUids_.insert(node(ref).uid());
            }
        }
        return instanceUids_;
    }

    std::vector<std::uint32_t> GraphDocument::shownUids(const std::string& key) {
        std::vector<std::uint32_t> uids = uidsOfShapeKey(key);
        const std::unordered_set<std::uint32_t>& instances = instanceUids();
        if (instances.empty()) {
            return uids;
        }
        for (std::size_t i = 0; i < uids.size(); ++i) {
            if (instances.count(uids[i]) == 0) {
                continue;
            }
            const NodeRef instance = nodeOfUid(uids[i]);
            const NodeRef object = instance.valid() ? parentOfScope(instance.scope) : kNoNode;
            if (std::find(editedInstances_.begin(), editedInstances_.end(), object) == editedInstances_.end()) {
                uids.resize(i + 1);
                break;
            }
        }
        return uids;
    }

    std::string GraphDocument::shapeKeyOf(const NodeRef& ref) const {
        const jitnodes::Network* net = findNetwork(ref.scope);
        if (net == nullptr || !net->hasNode(ref.id)) {
            return {};
        }
        return net->keyPrefix() + net->node(ref.id).uidText();
    }

    GraphChanges GraphDocument::changesSince(std::uint64_t mark) const {
        GraphChanges changes;
        changes.mark = network_->touchRevision();
        if (mark == 0) {
            changes.everything = true;
        } else if (mark != changes.mark) {
            collectChanges(*network_, 0, mark, changes);
        }
        if (changes.everything) {
            changes.nodes.clear();
            changes.rewired.clear();
        }
        return changes;
    }

    void GraphDocument::collectChanges(const jitnodes::Network& net, std::uint32_t scope, std::uint64_t mark, GraphChanges& changes) const {
        std::vector<jitnodes::NodeId> touched;
        if (!net.touchedSince(mark, touched)) {
            changes.everything = true;
            return;
        }
        if (net.rewiredAt() > mark) {
            changes.rewired.insert(scope);
        }
        std::sort(touched.begin(), touched.end());
        touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
        for (const jitnodes::NodeId id : touched) {
            const NodeRef ref(scope, id);
            changes.nodes.insert(ref);
            const jitnodes::Network* child = net.hasNode(id) ? contentsOf(net.node(id)) : nullptr;
            if (child != nullptr) {
                collectChanges(*child, scopeOfSubnet(ref), mark, changes);
            }
            if (changes.everything) {
                return;
            }
        }
    }

    void GraphDocument::renewGraphToken() {
        std::random_device random;
        graphToken_ = (std::uint64_t(random()) << 32) | std::uint64_t(random());
    }

    void GraphDocument::clearGraph() {
        renewGraphToken();
        network_->clear();
        lastSnapshot_.reset();
        uidIndex_.clear();
        instancesMark_ = 0;
        editedInstances_.clear();
    }

    void GraphDocument::takeGraph(GraphDocument& from) {
        renewGraphToken();
        network_->takeContents(*from.network_);
        instancesMark_ = 0;
        editedInstances_.clear();
        lastSnapshot_ = std::move(from.lastSnapshot_);
        from.lastSnapshot_.reset();
    }

    jitnodes::GraphSnapshot GraphDocument::snapshotGraph() const {
        jitnodes::GraphSnapshot snapshot = jitnodes::snapshotNetwork(*network_, lastSnapshot_.get());
        lastSnapshot_ = std::make_shared<const jitnodes::GraphSnapshot>(snapshot);
        return snapshot;
    }

    namespace {
        // Unties the colour rows tied to a swatch that have animation, on the nodes `after` holds anew (not shared with `before`).
        void untieAnimatedRows(const jitnodes::GraphSnapshot& after, const jitnodes::GraphSnapshot* before, jitnodes::Network& network,
                               std::vector<std::string>& untied) {
            for (const auto& [key, chunk] : after.nodes.chunks()) {
                if (before != nullptr) {
                    const jitnodes::SnapshotNodes::Chunks& old = before->nodes.chunks();
                    const auto at = std::lower_bound(old.begin(), old.end(), key,
                                                     [](const jitnodes::SnapshotNodes::Chunks::value_type& c, std::uint32_t k) { return c.first < k; });
                    if (at != old.end() && at->first == key && at->second == chunk) {
                        continue;
                    }
                }
                for (const auto& [id, snapshot] : chunk->entries) {
                    const jitnodes::NodeSnapshot* old = nullptr;
                    if (before != nullptr) {
                        const auto it = before->nodes.find(id);
                        if (it != before->nodes.end()) {
                            old = &(*it).second;
                        }
                    }
                    if ((old != nullptr && old->sharesAllWith(snapshot)) || !network.hasNode(id)) {
                        continue;
                    }
                    jitnodes::Node& node = network.node(id);
                    if (snapshot.child) {
                        if (jitnodes::Network* child = node.childNetwork()) {
                            untieAnimatedRows(*snapshot.child, old != nullptr ? old->child.get() : nullptr, *child, untied);
                        }
                    }
                    const std::vector<std::string> tied = swatchlinks::tiedGroups(node);
                    for (const std::string& group : tied) {
                        if (swatchlinks::animated(node, group)) {
                            swatchlinks::untie(node, group);
                            untied.push_back(node.name() + "'s " + group);
                        }
                    }
                    // A colour set by hand unties its row before auto-key keys it (the Node panel, the scrub chip): still said.
                    if (old != nullptr && old->state) {
                        for (const std::string& group : swatchlinks::tiedGroups(*old->state)) {
                            if (std::find(tied.begin(), tied.end(), group) == tied.end() && swatchlinks::animated(node, group) &&
                                !swatchlinks::animated(*old->state, group)) {
                                untied.push_back(node.name() + "'s " + group);
                            }
                        }
                    }
                }
            }
        }

        std::string untiedMessage(const std::vector<std::string>& rows) {
            std::string list;
            for (const std::string& row : rows) {
                list += (list.empty() ? "" : ", ") + row;
            }
            return "Untied " + list + (rows.size() == 1 ? " from its swatch" : " from their swatches") +
                   ": a colour with keys or an expression does not follow a swatch";
        }
    }

    void GraphDocument::commitGraphEdit(const jitnodes::GraphSnapshot& before, const std::string& description) {
        const std::string note = settleGraphEdit(before.touchMark);
        jitnodes::GraphSnapshot after = jitnodes::snapshotNetwork(*network_, &before);
        if (jitnodes::sameGraph(before, after)) {
            return;
        }
        std::vector<std::string> untied;
        untieAnimatedRows(after, &before, *network_, untied);
        if (!untied.empty()) {
            after = jitnodes::snapshotNetwork(*network_, &before);
        }
        auto b = std::make_shared<const jitnodes::GraphSnapshot>(before);
        auto a = std::make_shared<const jitnodes::GraphSnapshot>(std::move(after));
        lastSnapshot_ = a;   // the next step's "before" is this graph, so it shares all of it
        auto applied = std::make_shared<bool>(true);   // push() runs doIt at once, and the edit is already in the network
        newui::UndoableAction step{description,
            [this, a, b, applied]() {
                if (*applied) {
                    *applied = false;
                } else {
                    jitnodes::restoreSnapshot(*network_, *a, b.get());
                }
                graphChanged();
            },
            [this, a, b]() { jitnodes::restoreSnapshot(*network_, *b, a.get()); graphChanged(); }};
        step.undoBytes = jitnodes::unsharedBytes(*b, a.get());
        step.redoBytes = jitnodes::unsharedBytes(*a, b.get());
        undoStack_.push(std::move(step));
        afterEdit(*this, description);
        if (!untied.empty()) {
            onSwatchUntied(*this, untiedMessage(untied));
        }
        if (!note.empty()) {
            onEditNote(*this, note);
        }
    }

    const std::vector<std::uint32_t>& animLayerColourSet() {
        static const std::vector<std::uint32_t> set = {0x5AB0F0, 0x9CCC65, 0xE57373, 0xFFB74D, 0xBA68C8, 0x4DD0E1, 0xF06292, 0xDCE775};
        return set;
    }

    std::uint32_t defaultAnimLayerColour(std::uint32_t id) {
        const std::vector<std::uint32_t>& set = animLayerColourSet();
        return set[(id == 0 ? 0 : id - 1) % set.size()];
    }

    bool isPoseParam(const jitnodes::Node& node, const std::string& name) {
        return (name == jitnodes::EditNode::poseParam && dynamic_cast<const jitnodes::EditNode*>(&node) != nullptr) ||
               (name == AppearanceNode::stopsKeyParam && dynamic_cast<const AppearanceNode*>(&node) != nullptr);
    }

    std::vector<jitnodes::Keyframe> posesByOrder(std::vector<jitnodes::Keyframe> keys) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            keys[i].value = float(i);
        }
        return keys;
    }

    const std::vector<jitnodes::Keyframe>& keysOnLayer(const jitnodes::Node& node, const std::string& name, std::uint32_t layer) {
        return layer == 0 ? node.keyframes(name) : node.layerKeyframes(name, layer);
    }

    const std::string& expressionOnLayer(const jitnodes::Node& node, const std::string& name, std::uint32_t layer) {
        return layer == 0 ? node.expression(name) : node.layerExpression(name, layer);
    }

    void setKeysOnLayer(jitnodes::Node& node, const std::string& name, std::uint32_t layer, std::vector<jitnodes::Keyframe> keys) {
        if (layer == 0) {
            node.setKeyframes(name, std::move(keys));
        } else {
            node.setLayerKeyframes(name, layer, std::move(keys));
        }
    }

    std::vector<std::uint32_t> animatedLayersOf(const jitnodes::Network& network, const jitnodes::Node& node, const std::string& name) {
        std::vector<std::uint32_t> layers;
        if (!node.keyframes(name).empty() || !node.expression(name).empty()) {
            layers.push_back(0);
        }
        const std::vector<std::uint32_t> own = node.animLayersOf(name);
        for (const jitnodes::AnimLayer& layer : network.animLayers()) {
            if (std::find(own.begin(), own.end(), layer.id) != own.end()) {
                layers.push_back(layer.id);
            }
        }
        return layers;
    }

    namespace {
        constexpr double kKeyTolerance = 1e-6;

        void putKey(jitnodes::Node& node, const std::string& name, double time, float value, std::uint32_t layer = 0) {
            std::vector<jitnodes::Keyframe> keys = keysOnLayer(node, name, layer);
            for (jitnodes::Keyframe& key : keys) {
                if (std::abs(key.time - time) < kKeyTolerance) {
                    key.value = value;
                    setKeysOnLayer(node, name, layer, std::move(keys));
                    return;
                }
            }
            keys.push_back({time, value, node.hasParamTag(name, "keys:hold") ? jitnodes::KeyInterp::constant : jitnodes::KeyInterp::linear});
            jitnodes::sortKeyframes(keys);
            setKeysOnLayer(node, name, layer, std::move(keys));
        }

        // On the base: a number written to a parameter an expression drives replaces the expression (as the jitnodes editor does). A keyed
        // parameter takes an edit as a key at the current time, and so does any other while auto-key is on; otherwise the edit is its
        // stored value. On an animation layer the write is always a key (which replaces an expression there).
        void writeFloat(jitnodes::Network& network, jitnodes::NodeId id, const std::string& name, float value, double time, bool autoKey,
                        std::uint32_t layer) {
            jitnodes::Node& node = network.node(id);
            if (layer != 0) {
                putKey(node, name, time, value, layer);
                network.markDirty(id);
                return;
            }
            if (!node.expression(name).empty()) {
                node.setExpression(name, "");
            }
            const bool keyed = !node.keyframes(name).empty();
            if (keyed || autoKey) {
                putKey(node, name, time, value);
            } else {
                node.setFloat(name, value);
            }
            network.markDirty(id);
        }

        // Where a write of `wanted` goes and the value that makes the parameter show it; the reason when it cannot. A key (`keyLayer`: an
        // explicit key or auto-key) goes to the active layer of `root`'s table; a plain write goes there only when the parameter is
        // already animated on it, else to the base.
        std::uint32_t writeLayer(const jitnodes::Network& root, const jitnodes::Node& node, const std::string& name, bool keyLayer) {
            const std::uint32_t layer = isPoseParam(node, name) ? 0 : root.activeAnimLayer();
            if (layer != 0 && !keyLayer && node.layerKeyframes(name, layer).empty() && node.layerExpression(name, layer).empty()) {
                return 0;
            }
            return layer;
        }

        std::string layerWrite(jitnodes::Network& root, jitnodes::Network& net, jitnodes::NodeId id, const std::string& name, float wanted, double time,
                               bool keyLayer, std::uint32_t& layer, float& value) {
            layer = writeLayer(root, net.node(id), name, keyLayer);
            value = wanted;
            if (root.animLayers().empty()) {
                return {};
            }
            const jitnodes::AnimLayer* target = layer != 0 ? root.findAnimLayer(layer) : nullptr;
            const std::string what = net.node(id).name() + " " + name + " cannot be set on " +
                                     (target != nullptr ? "layer '" + target->name + "'" : std::string("the base")) + ": ";
            if (target != nullptr && target->locked) {
                return what + "the layer is locked";
            }
            std::string why;
            if (!net.layerValueFor(id, name, layer, wanted, time, value, why)) {
                return what + why;
            }
            return {};
        }

        const jitnodes::Keyframe* keyAt(const std::vector<jitnodes::Keyframe>& keys, double time) {
            for (const jitnodes::Keyframe& key : keys) {
                if (std::abs(key.time - time) < kKeyTolerance) {
                    return &key;
                }
            }
            return nullptr;
        }

        // The key at `time` goes; the base's last one leaves the parameter a plain number at the value it had, a layer's last one takes
        // the parameter off that layer.
        bool dropKey(jitnodes::Node& node, const std::string& name, double time, std::uint32_t layer = 0) {
            std::vector<jitnodes::Keyframe> keys = keysOnLayer(node, name, layer);
            const auto at = std::find_if(keys.begin(), keys.end(), [&](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kKeyTolerance; });
            if (at == keys.end()) {
                return false;
            }
            keys.erase(at);
            if (keys.empty() && layer == 0) {
                const float held = jitnodes::evaluateKeyframes(node.keyframes(name), time);
                node.setKeyframes(name, {});
                node.setFloat(name, held);
            } else {
                setKeysOnLayer(node, name, layer, std::move(keys));
            }
            return true;
        }
    }

    bool GraphDocument::setGraphFloatLive(const NodeRef& ref, const std::string& name, float value) {
        try {
            writeGraphFloat(ref, name, value);
        } catch (const LayerRefusal&) {
            return false;
        }
        graphChanged();
        return true;
    }

    void GraphDocument::writeGraphFloat(const NodeRef& ref, const std::string& name, float value) {
        jitnodes::Network& net = networkOf(ref.scope);
        std::uint32_t layer = 0;
        float layered = value;
        const std::string why = layerWrite(*network_, net, ref.id, name, value, network_->time(), autoKey_, layer, layered);
        if (!why.empty()) {
            refuseLayerWrite(why);
        }
        const std::map<std::string, float> parts = flarepresets::partsSetBy(net.node(ref.id), name, value);
        for (const auto& [part, setting] : parts) {
            if (const std::string refused = refuseGraphFloat(ref, part, setting); !refused.empty()) {
                refuseLayerWrite(refused);
            }
        }
        for (const auto& [part, setting] : parts) {
            writeGraphFloat(ref, part, setting);
        }
        writeFloat(net, ref.id, name, layered, network_->time(), autoKey_, layer);
        flarepresets::partChanged(net.node(ref.id), name);
        if (swatchlinks::ofPaint(net.node(ref.id), name)) {
            swatchlinks::untie(net.node(ref.id), swatchlinks::paintGroup);
        }
    }

    void GraphDocument::setGradientStopsLive(const NodeRef& ref, const Gradient::Stops& stops) {
        auto* look = dynamic_cast<AppearanceNode*>(&node(ref));
        if (look == nullptr) {
            throw std::runtime_error("only a fill or a stroke has gradient stops");
        }
        if (!look->keyframes(AppearanceNode::stopsKeyParam).empty() || autoKey_) {
            look->keyStops(network_->time(), stops);
        } else {
            look->setStops(stops);
        }
        swatchlinks::untie(node(ref), swatchlinks::paintGroup);
        networkOf(ref.scope).markDirty(ref.id);
        graphChanged();
    }

    void GraphDocument::writeGradient(const NodeRef& ref, const Gradient& gradient) {
        const auto* look = dynamic_cast<const AppearanceNode*>(&node(ref));
        if (look == nullptr) {
            throw std::runtime_error("only a fill or a stroke has a gradient");
        }
        std::vector<std::pair<std::string, double>> values = {{"paint", double(int(gradient.kind))}};
        const bool solid = gradient.kind == Gradient::Kind::Solid;
        if (!solid) {
            values.insert(values.end(), {{"spread", double(int(gradient.spread))}, {"axis", double(int(gradient.axis))}, {"colorSpace", double(int(gradient.blend))},
                                         {"startX", gradient.startX}, {"startY", gradient.startY}, {"endX", gradient.endX}, {"endY", gradient.endY},
                                         {"angle", gradient.angle}, {"aspect", gradient.aspect}, {"skew", gradient.skew},
                                         {"focusX", gradient.focusX}, {"focusY", gradient.focusY},
                                         {"perLetter", gradient.perLetter ? 1.0 : 0.0}});
            if (look->hasFloat("alongStroke")) {
                values.emplace_back("alongStroke", gradient.alongStroke ? 1.0 : 0.0);
            }
        }
        for (const auto& [name, value] : values) {
            if (networkOf(ref.scope).paramValue(ref.id, name) != float(value)) {
                writeGraphFloat(ref, name, float(value));
            }
        }
        if (gradient.kind == Gradient::Kind::Function) {
            for (std::size_t i = 0; i < gradient.numbers.size(); ++i) {
                const char* const name = AppearanceNode::numberParams[i];
                if (networkOf(ref.scope).paramValue(ref.id, name) != float(gradient.numbers[i])) {
                    writeGraphFloat(ref, name, float(gradient.numbers[i]));
                }
            }
            if (look->getString(AppearanceNode::functionParam) != gradient.function) {
                node(ref).setString(AppearanceNode::functionParam, gradient.function);
                networkOf(ref.scope).markDirty(ref.id);
                graphChanged();
            }
        }
        if (!solid && !gradient.stops.empty() && !(look->stopsAt(network_->time()) == gradient.stops)) {
            setGradientStopsLive(ref, gradient.stops);
        }
    }

    std::uint32_t GraphDocument::editLayerOf(const NodeRef& ref, const std::string& name, bool key) const {
        return writeLayer(*network_, node(ref), name, key || autoKey_);
    }

    std::string GraphDocument::refuseGraphFloat(const NodeRef& ref, const std::string& name, float value) {
        std::uint32_t layer = 0;
        float layered = value;
        return layerWrite(*network_, networkOf(ref.scope), ref.id, name, value, network_->time(), autoKey_, layer, layered);
    }

    void GraphDocument::refuseLayerWrite(const std::string& message) {
        onLayerRefused(*this, message);
        throw LayerRefusal(message);
    }

    void GraphDocument::refuseLockedLayers(const std::vector<std::uint32_t>& layers) {
        for (const std::uint32_t id : layers) {
            const jitnodes::AnimLayer* layer = id != 0 ? network_->findAnimLayer(id) : nullptr;
            if (layer != nullptr && layer->locked) {
                refuseLayerWrite("layer '" + layer->name + "' is locked: it takes no keys");
            }
        }
    }

    void GraphDocument::refuseLockedKeys(const std::vector<KeyRef>& keys) {
        std::vector<std::uint32_t> layers;
        for (const KeyRef& key : keys) {
            layers.push_back(key.layer);
        }
        refuseLockedLayers(layers);
    }

    std::size_t GraphDocument::keyGraphParams(const std::vector<ParamRef>& params, const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::size_t keyed = keyGraphParamsLive(params);
        if (keyed > 0) {
            commitGraphEdit(before, description);
        }
        return keyed;
    }

    std::size_t GraphDocument::keyGraphParamsLive(const std::vector<ParamRef>& params) {
        const double time = network_->time();
        // The value each key keeps the parameter at: the base's own value on the base; on a layer the layer's own value where it has keys,
        // else the value that leaves what the parameter shows as it is. All are worked out before anything is written.
        std::vector<std::pair<std::size_t, float>> keys;
        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto& [ref, name] = params[i];
            jitnodes::Network& net = networkOf(ref.scope);
            jitnodes::Node& node = net.node(ref.id);
            const std::uint32_t layer = writeLayer(*network_, node, name, true);
            const std::vector<jitnodes::Keyframe>& own = keysOnLayer(node, name, layer);
            if (!expressionOnLayer(node, name, layer).empty() || keyAt(own, time) != nullptr) {
                continue;
            }
            refuseLockedLayers({layer});
            float value = 0.0f;
            if (isPoseParam(node, name)) {
                if (auto* look = dynamic_cast<AppearanceNode*>(&node)) {
                    value = look->addStopList(Gradient::textOf(look->stopsAt(time)));
                } else {
                    auto& edit = dynamic_cast<jitnodes::EditNode&>(node);
                    value = edit.addPose(jitnodes::EditNode::writeOffsets(edit.offsetsAt(time)));
                }
            } else if (layer == 0) {
                value = net.paramValueBelowLayer(ref.id, name, 0, time);
            } else if (!own.empty()) {
                value = jitnodes::evaluateKeyframes(own, time);
            } else {
                std::uint32_t into = 0;
                const std::string why = layerWrite(*network_, net, ref.id, name, net.paramValue(ref.id, name), time, true, into, value);
                if (!why.empty()) {
                    refuseLayerWrite(why);
                }
            }
            keys.emplace_back(i, value);
        }
        for (const auto& [index, value] : keys) {
            const auto& [ref, name] = params[index];
            jitnodes::Network& net = networkOf(ref.scope);
            putKey(net.node(ref.id), name, time, value, writeLayer(*network_, net.node(ref.id), name, true));
            net.markDirty(ref.id);
        }
        return keys.size();
    }

    std::size_t GraphDocument::removeGraphKeys(const std::vector<ParamRef>& params, const std::string& description) {
        for (const auto& [ref, name] : params) {
            const std::uint32_t layer = writeLayer(*network_, node(ref), name, true);
            if (keyAt(keysOnLayer(node(ref), name, layer), network_->time()) != nullptr) {
                refuseLockedLayers({layer});
            }
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::size_t removed = 0;
        for (const auto& [ref, name] : params) {
            jitnodes::Network& net = networkOf(ref.scope);
            if (dropKey(net.node(ref.id), name, network_->time(), writeLayer(*network_, net.node(ref.id), name, true))) {
                net.markDirty(ref.id);
                ++removed;
            }
        }
        if (removed > 0) {
            commitGraphEdit(before, description);
        }
        return removed;
    }

    std::vector<jitnodes::Keyframe> GraphDocument::retimeKeyframes(const std::vector<jitnodes::Keyframe>& keys, const std::vector<double>& moving,
                                                                   double offset, double factor, double pivot, double fps, std::vector<double>* moved) {
        const auto isMoving = [&moving](double time) {
            return std::any_of(moving.begin(), moving.end(), [time](double at) { return std::abs(at - time) < kKeyTolerance; });
        };
        const auto place = [&](double time) { return std::round((pivot + (time - pivot) * factor + offset) * fps) / fps; };
        struct Placed {
            jitnodes::Keyframe key;
            std::size_t origin = 0;   // index in `keys`
        };
        std::vector<Placed> movedKeys;
        std::vector<Placed> staying;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (isMoving(keys[i].time)) {
                jitnodes::Keyframe placed = keys[i];
                placed.time = place(keys[i].time);
                movedKeys.push_back({placed, i});
            } else {
                staying.push_back({keys[i], i});
            }
        }
        // The later of two moved keys on one frame wins: keys are in time order, so keep the last one placed at each time.
        std::vector<Placed> placed;
        for (const Placed& key : staying) {
            const bool covered = std::any_of(movedKeys.begin(), movedKeys.end(), [&key](const Placed& m) { return std::abs(m.key.time - key.key.time) < kKeyTolerance; });
            if (!covered) {
                placed.push_back(key);
            }
        }
        for (std::size_t i = 0; i < movedKeys.size(); ++i) {
            const bool laterOnSameFrame = std::any_of(movedKeys.begin() + std::ptrdiff_t(i) + 1, movedKeys.end(),
                                                      [&](const Placed& m) { return std::abs(m.key.time - movedKeys[i].key.time) < kKeyTolerance; });
            if (!laterOnSameFrame) {
                placed.push_back(movedKeys[i]);
            }
        }
        std::stable_sort(placed.begin(), placed.end(), [](const Placed& a, const Placed& b) { return a.key.time < b.key.time; });
        // Two keys that were neighbours and still are keep the points of the handles between them: slopes are per second, so they
        // scale by the segment's old length over its new one.
        for (std::size_t j = 0; j + 1 < placed.size(); ++j) {
            if (placed[j + 1].origin != placed[j].origin + 1) {
                continue;
            }
            const double was = keys[placed[j + 1].origin].time - keys[placed[j].origin].time;
            const double now = placed[j + 1].key.time - placed[j].key.time;
            if (was > 0.0 && now > 0.0 && was != now) {
                placed[j].key.outSlope = float(placed[j].key.outSlope * (was / now));
                placed[j + 1].key.inSlope = float(placed[j + 1].key.inSlope * (was / now));
            }
        }
        std::vector<jitnodes::Keyframe> result;
        for (const Placed& key : placed) {
            result.push_back(key.key);
        }
        if (moved != nullptr) {
            moved->clear();
            for (double time : moving) {
                const bool found = std::any_of(keys.begin(), keys.end(), [time](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kKeyTolerance; });
                moved->push_back(found ? place(time) : time);
            }
        }
        return result;
    }

    std::vector<jitnodes::Keyframe> GraphDocument::exposeKeyframes(const std::vector<jitnodes::Keyframe>& keys, double fps, int first, int last, float value,
                                                                  bool held, float plain) {
        if (last < first) {
            throw std::invalid_argument("an exposure ends before it starts");
        }
        // The ease in effect at `time`: that of the last key before it.
        const auto easeBefore = [&keys](double time, jitnodes::KeyInterp otherwise) {
            jitnodes::KeyInterp interp = otherwise;
            for (const jitnodes::Keyframe& key : keys) {
                if (key.time < time - kKeyTolerance) {
                    interp = key.interp;
                }
            }
            return interp;
        };
        std::vector<jitnodes::Keyframe> result;
        if (held) {
            const double start = double(first) / fps, end = double(last + 1) / fps;
            const float after = keys.empty() ? plain : jitnodes::evaluateKeyframes(keys, end);
            const bool keyAfter = keyAt(keys, end) != nullptr;
            for (const jitnodes::Keyframe& key : keys) {
                if (key.time < start - kKeyTolerance || key.time > end - kKeyTolerance) {
                    result.push_back(key);
                }
            }
            result.push_back({start, value, jitnodes::KeyInterp::constant});
            if (!keyAfter && after != value) {
                result.push_back({end, after, easeBefore(end, jitnodes::KeyInterp::constant)});
            }
        } else {
            result = keys;
            for (int frame = first; frame <= last; ++frame) {
                const double time = double(frame) / fps;
                const auto there = std::find_if(result.begin(), result.end(), [time](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kKeyTolerance; });
                if (there != result.end()) {
                    there->value = value;
                } else {
                    result.push_back({time, value, easeBefore(time, jitnodes::KeyInterp::linear)});
                }
            }
        }
        jitnodes::sortKeyframes(result);
        return result;
    }

    bool GraphDocument::setGraphExposure(const NodeRef& ref, const std::string& name, int first, int last, float value, bool held, const std::string& description,
                                         std::uint32_t layer) {
        jitnodes::Network& net = networkOf(ref.scope);
        jitnodes::Node& node = net.node(ref.id);
        if (!node.hasFloat(name)) {
            throw std::invalid_argument("the node has no number parameter '" + name + "'");
        }
        if (isPoseParam(node, name)) {
            throw std::runtime_error(dynamic_cast<const AppearanceNode*>(&node) != nullptr
                                         ? "a gradient's stops have no number to type: change them at a frame with auto-key on"
                                         : "a pose has no number to type: move the points at a frame with auto-key on");
        }
        if (layer != 0 && network_->findAnimLayer(layer) == nullptr) {
            throw std::runtime_error("no animation layer with id " + std::to_string(layer));
        }
        refuseLockedLayers({layer});
        const jitnodes::GraphSnapshot before = snapshotGraph();
        // A layer without keys holds the value after the run (it did nothing before, so there is no value of its own to go back to).
        const float plain = layer == 0 ? node.baseFloat(name) : value;
        std::vector<jitnodes::Keyframe> keys = exposeKeyframes(keysOnLayer(node, name, layer), network_->fps(), first, last, value, held, plain);
        if (layer == 0 && !node.expression(name).empty()) {
            node.setExpression(name, "");
        }
        setKeysOnLayer(node, name, layer, std::move(keys));
        net.markDirty(ref.id);
        graphChanged();
        const std::size_t depth = undoStack_.depth();
        commitGraphEdit(before, description);
        return undoStack_.depth() != depth;
    }

    void GraphDocument::setGraphKeyframesLive(const NodeRef& ref, const std::string& name, std::vector<jitnodes::Keyframe> keys, std::uint32_t layer) {
        refuseLockedLayers({layer});
        jitnodes::Network& net = networkOf(ref.scope);
        setKeysOnLayer(net.node(ref.id), name, layer, std::move(keys));
        net.markDirty(ref.id);
        graphChanged();
    }

    std::vector<KeyRef> GraphDocument::retimeGraphKeys(const std::vector<KeyRef>& keys, double offset, double factor, double pivot,
                                                       const std::string& description) {
        refuseLockedKeys(keys);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::map<std::tuple<NodeRef, std::string, std::uint32_t>, std::vector<std::size_t>> byParam;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            byParam[{keys[i].node, keys[i].param, keys[i].layer}].push_back(i);
        }
        std::vector<KeyRef> result = keys;
        const double fps = network_->fps();
        for (const auto& [param, indices] : byParam) {
            const auto& [ref, name, layer] = param;
            if (!hasNode(ref)) {
                continue;
            }
            jitnodes::Network& net = networkOf(ref.scope);
            jitnodes::Node& node = net.node(ref.id);
            std::vector<double> moving;
            for (std::size_t index : indices) {
                moving.push_back(keys[index].time);
            }
            std::vector<double> moved;
            setKeysOnLayer(node, name, layer, retimeKeyframes(keysOnLayer(node, name, layer), moving, offset, factor, pivot, fps, &moved));
            net.markDirty(ref.id);
            for (std::size_t i = 0; i < indices.size(); ++i) {
                result[indices[i]].time = moved[i];
            }
        }
        commitGraphEdit(before, description);
        return result;
    }

    std::size_t GraphDocument::deleteGraphKeys(const std::vector<KeyRef>& keys, const std::string& description) {
        refuseLockedKeys(keys);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::size_t removed = 0;
        for (const KeyRef& key : keys) {
            if (!hasNode(key.node)) {
                continue;
            }
            jitnodes::Network& net = networkOf(key.node.scope);
            if (dropKey(net.node(key.node.id), key.param, key.time, key.layer)) {
                net.markDirty(key.node.id);
                ++removed;
            }
        }
        if (removed > 0) {
            commitGraphEdit(before, description);
        }
        return removed;
    }

    std::size_t GraphDocument::editGraphKeys(const std::vector<KeyRef>& keys, const std::string& description,
                                             const std::function<bool(std::vector<jitnodes::Keyframe>&, std::size_t)>& edit) {
        refuseLockedKeys(keys);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::size_t changed = 0;
        for (const KeyRef& ref : keys) {
            if (!hasNode(ref.node)) {
                continue;
            }
            jitnodes::Network& net = networkOf(ref.node.scope);
            jitnodes::Node& node = net.node(ref.node.id);
            const std::vector<jitnodes::Keyframe> was = keysOnLayer(node, ref.param, ref.layer);
            const bool poses = isPoseParam(node, ref.param);
            std::vector<jitnodes::Keyframe> list = poses ? posesByOrder(was) : was;
            const auto at = std::find_if(list.begin(), list.end(), [&ref](const jitnodes::Keyframe& key) { return std::abs(key.time - ref.time) < kKeyTolerance; });
            if (at != list.end() && edit(list, std::size_t(at - list.begin()))) {
                for (std::size_t i = 0; poses && i < list.size(); ++i) {
                    list[i].value = was[i].value;
                }
                setKeysOnLayer(node, ref.param, ref.layer, std::move(list));
                net.markDirty(ref.node.id);
                ++changed;
            }
        }
        if (changed > 0) {
            commitGraphEdit(before, description);
        }
        return changed;
    }

    namespace {
        bool sameKeys(const std::vector<jitnodes::Keyframe>& a, const std::vector<jitnodes::Keyframe>& b) {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const jitnodes::Keyframe& x, const jitnodes::Keyframe& y) {
                return x.time == y.time && x.value == y.value && x.interp == y.interp && x.tangent == y.tangent && x.inSlope == y.inSlope &&
                       x.inInfluence == y.inInfluence && x.outSlope == y.outSlope && x.outInfluence == y.outInfluence;
            });
        }
    }

    std::size_t GraphDocument::setGraphKeyInterp(const std::vector<KeyRef>& keys, jitnodes::KeyInterp interp, const std::string& description) {
        return editGraphKeys(keys, description, [interp](std::vector<jitnodes::Keyframe>& list, std::size_t index) {
            if (list[index].interp == interp) {
                return false;
            }
            if (interp == jitnodes::KeyInterp::bezier) {
                jitnodes::makeBezier(list, index);
            } else {
                list[index].interp = interp;
            }
            return true;
        });
    }

    std::size_t GraphDocument::easeGraphKeys(const std::vector<KeyRef>& keys, bool easeIn, bool easeOut, float influence, const std::string& description) {
        return editGraphKeys(keys, description, [easeIn, easeOut, influence](std::vector<jitnodes::Keyframe>& list, std::size_t index) {
            const std::vector<jitnodes::Keyframe> was = list;
            jitnodes::easeKey(list, index, easeIn, easeOut, influence);
            return !sameKeys(was, list);
        });
    }

    std::size_t GraphDocument::setGraphKeyHandles(const std::vector<KeyRef>& keys, const KeyHandleEdit& edit, const std::string& description) {
        return editGraphKeys(keys, description, [&edit](std::vector<jitnodes::Keyframe>& list, std::size_t index) {
            const std::vector<jitnodes::Keyframe> was = list;
            const bool automatic = edit.tangent == jitnodes::KeyTangent::automatic;
            if (automatic) {
                if (index > 0) {
                    jitnodes::makeBezier(list, index - 1);
                }
                jitnodes::makeBezier(list, index);
            }
            jitnodes::Keyframe& key = list[index];
            if (edit.tangent) {
                key.tangent = *edit.tangent;
            }
            const auto influence = [](float value) { return std::clamp(value, 0.0f, 1.0f); };
            if (edit.inSlope) {
                key.inSlope = *edit.inSlope;
            }
            if (edit.inInfluence) {
                key.inInfluence = influence(*edit.inInfluence);
            }
            if (edit.outSlope) {
                key.outSlope = *edit.outSlope;
            }
            if (edit.outInfluence) {
                key.outInfluence = influence(*edit.outInfluence);
            }
            return !sameKeys(was, list);
        });
    }

    std::vector<KeyCopy> GraphDocument::copyGraphKeys(const std::vector<KeyRef>& keys) const {
        std::vector<KeyCopy> copies;
        for (const KeyRef& ref : keys) {
            if (!hasNode(ref.node)) {
                continue;
            }
            const jitnodes::Keyframe* key = keyAt(keysOnLayer(node(ref.node), ref.param, ref.layer), ref.time);
            if (key != nullptr) {
                copies.push_back(KeyCopy{ref.node, ref.param, key->time, key->value, key->interp, key->tangent, key->inSlope, key->inInfluence,
                                         key->outSlope, key->outInfluence, ref.layer, nullptr, {}});
                if (const auto* look = dynamic_cast<const AppearanceNode*>(&node(ref.node)); look != nullptr && ref.param == AppearanceNode::stopsKeyParam) {
                    copies.back().stops = look->stopListOf(key->value);
                } else if (isPoseParam(node(ref.node), ref.param)) {
                    copies.back().pose = dynamic_cast<const jitnodes::EditNode&>(node(ref.node)).poseOf(key->value);
                }
            }
        }
        if (copies.empty()) {
            return copies;
        }
        std::stable_sort(copies.begin(), copies.end(), [](const KeyCopy& a, const KeyCopy& b) { return a.offset < b.offset; });
        const double first = copies.front().offset;
        for (KeyCopy& copy : copies) {
            copy.offset -= first;
        }
        return copies;
    }

    std::vector<KeyRef> GraphDocument::pasteGraphKeys(const std::vector<KeyCopy>& keys, double at, const std::string& description) {
        // A key goes back on the layer it came from; when that layer is gone, on the active one.
        const auto layerOf = [this](const KeyCopy& copy) {
            return copy.layer == 0 || network_->findAnimLayer(copy.layer) != nullptr ? copy.layer : network_->activeAnimLayer();
        };
        std::vector<std::uint32_t> layers;
        for (const KeyCopy& copy : keys) {
            layers.push_back(layerOf(copy));
        }
        refuseLockedLayers(layers);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const double fps = network_->fps();
        std::vector<KeyRef> pasted;
        for (const KeyCopy& copy : keys) {
            if (!hasNode(copy.node)) {
                continue;
            }
            const std::uint32_t layer = layerOf(copy);
            jitnodes::Network& net = networkOf(copy.node.scope);
            jitnodes::Node& target = net.node(copy.node.id);
            if (!expressionOnLayer(target, copy.param, layer).empty()) {
                continue;
            }
            const double time = std::round((at + copy.offset) * fps) / fps;
            float value = copy.value;
            if (isPoseParam(target, copy.param)) {
                auto* look = dynamic_cast<AppearanceNode*>(&target);
                value = look != nullptr ? look->addStopList(copy.stops) : dynamic_cast<jitnodes::EditNode&>(target).addPose(copy.pose);
            }
            putKey(target, copy.param, time, value, layer);
            std::vector<jitnodes::Keyframe> list = keysOnLayer(target, copy.param, layer);
            for (jitnodes::Keyframe& key : list) {
                if (std::abs(key.time - time) < kKeyTolerance) {
                    key.interp = copy.interp;
                    key.tangent = copy.tangent;
                    key.inSlope = copy.inSlope;
                    key.inInfluence = copy.inInfluence;
                    key.outSlope = copy.outSlope;
                    key.outInfluence = copy.outInfluence;
                }
            }
            setKeysOnLayer(target, copy.param, layer, std::move(list));
            net.markDirty(copy.node.id);
            pasted.push_back(KeyRef{copy.node, copy.param, time, layer});
        }
        if (!pasted.empty()) {
            commitGraphEdit(before, description);
        }
        return pasted;
    }

    void GraphDocument::setAutoKey(bool on) {
        if (on == autoKey_) {
            return;
        }
        autoKey_ = on;
        onAutoKeyChanged(*this);
    }

    void GraphDocument::writeString(const NodeRef& ref, const std::string& name, const std::string& value) {
        const std::string before = node(ref).getString(name);
        node(ref).setString(name, value);
        if (value != before) {
            mendAfterString(ref, name, before);
        }
        networkOf(ref.scope).markDirty(ref.id);
    }

    void GraphDocument::setGraphStringLive(const NodeRef& ref, const std::string& name, const std::string& value) {
        writeString(ref, name, value);
        graphChanged();
    }

    void GraphDocument::setGraphPositionsLive(std::uint32_t scope, const std::map<jitnodes::NodeId, std::pair<float, float>>& positions) {
        jitnodes::Network& net = networkOf(scope);
        for (const auto& [id, at] : positions) {
            net.node(id).setPosition(at.first, at.second);
        }
        updateAllViews();
    }

    void GraphDocument::setGraphKey(const NodeRef& ref, const std::string& name, float value) {
        jitnodes::Network& net = networkOf(ref.scope);
        std::uint32_t layer = 0;
        float layered = value;
        const std::string why = layerWrite(*network_, net, ref.id, name, value, network_->time(), true, layer, layered);
        if (!why.empty()) {
            refuseLayerWrite(why);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        putKey(net.node(ref.id), name, network_->time(), layered, layer);
        net.markDirty(ref.id);
        commitGraphEdit(before, "Set Key " + name);
    }

    void GraphDocument::removeGraphKey(const NodeRef& ref, const std::string& name) {
        removeGraphKeys({{ref, name}}, "Remove Key " + name);
    }

    bool GraphDocument::hasKeyAtTime(const NodeRef& ref, const std::string& name) const {
        return keyAt(keysOnLayer(node(ref), name, writeLayer(*network_, node(ref), name, true)), network_->time()) != nullptr;
    }

    void GraphDocument::toggleGraphKey(const NodeRef& ref, const std::string& name) {
        if (hasKeyAtTime(ref, name)) {
            removeGraphKey(ref, name);
        } else {
            keyGraphParams({{ref, name}}, "Set Key " + name);
        }
    }

    void GraphDocument::restoreGraph(const jitnodes::GraphSnapshot& target) {
        jitnodes::restoreSnapshot(*network_, target);
        graphChanged();
    }

    NodeRef GraphDocument::addGraphNode(const std::string& type, const std::string& name, std::uint32_t scope) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeRef ref(scope, networkOf(scope).addNode(type, name.empty() ? defaultNodeName(scope, type) : name));
        setNewImageOutput(networkOf(scope).node(ref.id));
        commitGraphEdit(before, "Add " + type);
        return ref;
    }

    NodeRef GraphDocument::addGraphNodeAt(const std::string& type, std::uint32_t scope, float x, float y, const std::string& name,
                                          const GraphWiring& wiring, bool* wired) {
        if (wired != nullptr) {
            *wired = false;
        }
        jitnodes::Network* found = findNetwork(scope);
        if (found == nullptr) {
            throw std::runtime_error("the network shown is gone");
        }
        if (!jitnodes::NodeRegistry::instance().has(type)) {
            throw std::runtime_error("there is no node type " + type);
        }
        if (const std::string why = refuseGraphAdd(scope, type); !why.empty()) {
            throw std::runtime_error(why);
        }
        const bool inserting = wiring.into != jitnodes::invalidNodeId;
        if (inserting) {
            if (!found->hasNode(wiring.into) || wiring.input < 0 || wiring.input >= found->node(wiring.into).inputCount()) {
                throw std::runtime_error("the wire to insert into is gone");
            }
            if (const std::string why = refuseGraphEdit(NodeRef(scope, wiring.into), false); !why.empty()) {
                throw std::runtime_error(why);
            }
        } else if (wiring.from != jitnodes::invalidNodeId && !found->hasNode(wiring.from)) {
            throw std::runtime_error("the node to wire from is gone");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::Network& network = *found;
        if (type == textNodeType && wiring.empty()) {
            const jitnodes::NodeId text = addTextChain(scope, x, y, name);
            commitGraphEdit(before, "Add Text");
            return NodeRef(scope, text);
        }
        const jitnodes::NodeId id = network.addNode(type, name.empty() ? defaultNodeName(scope, type) : name);
        network.node(id).setPosition(x, y);
        setNewImageOutput(network.node(id));
        const jitnodes::Node& added = network.node(id);
        const bool takesInput = added.inputCount() > 0 || added.hasVariableInputs();
        try {
            if (takesInput && inserting) {
                const jitnodes::NodeId source = network.inputOf(wiring.into, wiring.input);
                if (source != jitnodes::invalidNodeId) {
                    network.connect(source, id, 0);
                }
                network.connect(id, wiring.into, wiring.input);
            } else if (takesInput && wiring.from != jitnodes::invalidNodeId) {
                network.connect(wiring.from, id, 0);
            }
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, "Add " + type);
        if (wired != nullptr) {
            *wired = takesInput && !wiring.empty();
        }
        return NodeRef(scope, id);
    }

    jitnodes::NodeId GraphDocument::addTextChain(std::uint32_t scope, float x, float y, const std::string& name) {
        constexpr float kColumn = 210.0f;
        jitnodes::Network& network = networkOf(scope);
        const NodeRef owner = parentOfScope(scope);
        ObjectNode* container = owner.valid() ? objecttree::asContainer(node(owner)) : nullptr;
        ObjectNode* holder = nullptr;
        if (container != nullptr) {
            holder = &objecttree::addShapeObject(network, container->mergeId(), name.empty() ? "text" : name);
            holder->setPosition(x, y);
        }
        jitnodes::Network& chain = holder != nullptr ? holder->network() : network;
        const jitnodes::NodeId text = chain.addNode(textNodeType, holder != nullptr ? objecttree::geometryNameOf(*holder) : chain.uniqueName(name.empty() ? "text" : name));
        chain.node(text).setFloat("y", chain.node(text).getFloat("size"));   // the first line is below the top edge
        const jitnodes::NodeId glyphs = chain.addNode(glyphsNodeType, chain.uniqueName("glyphs"));
        const jitnodes::NodeId fill = chain.addNode(fillNodeType, chain.uniqueName("fill"));
        chain.connect(text, glyphs);
        chain.connect(glyphs, fill);
        if (holder != nullptr) {
            chain.setDisplayNode(fill);
            return holder->id();
        }
        chain.node(text).setPosition(x, y);
        chain.node(glyphs).setPosition(x + kColumn, y);
        chain.node(fill).setPosition(x + 2.0f * kColumn, y);
        return text;
    }

    std::string GraphDocument::refuseInsert(const NodeRef& node, const GraphWiring& wire) const {
        const jitnodes::Network* network = findNetwork(node.scope);
        if (network == nullptr || !network->hasNode(node.id)) {
            return "the node is gone";
        }
        if (!wire.isWire() || !network->hasNode(wire.into) || wire.input < 0 || wire.input >= network->node(wire.into).inputCount()) {
            return "the wire is gone";
        }
        const jitnodes::NodeId source = network->inputOf(wire.into, wire.input);
        if (source == jitnodes::invalidNodeId) {
            return "the wire is gone";
        }
        if (node.id == source || node.id == wire.into) {
            return "a node cannot go into its own wire";
        }
        const jitnodes::Node& moved = network->node(node.id);
        if (moved.inputCount() == 0 && !moved.hasVariableInputs()) {
            return moved.name() + " takes no input";
        }
        if (moved.inputCount() > 0 && network->inputOf(node.id, 0) != jitnodes::invalidNodeId) {
            return moved.name() + "'s first input is already wired";
        }
        for (const jitnodes::NodeId other : network->nodeIds()) {
            for (int i = 0; i < network->node(other).inputCount(); ++i) {
                if (network->inputOf(other, i) == node.id) {
                    return moved.name() + "'s output already feeds a node";
                }
            }
        }
        if (std::string why = refuseGraphEdit(node, false); !why.empty()) {
            return why;
        }
        return refuseGraphEdit(NodeRef(node.scope, wire.into), false);
    }

    void GraphDocument::insertGraphNode(const NodeRef& node, const GraphWiring& wire, const jitnodes::GraphSnapshot* before) {
        if (const std::string why = refuseInsert(node, wire); !why.empty()) {
            throw std::runtime_error(why);
        }
        const jitnodes::GraphSnapshot start = before != nullptr ? *before : snapshotGraph();
        const jitnodes::GraphSnapshot rewired = snapshotGraph();
        jitnodes::Network& network = networkOf(node.scope);
        const jitnodes::NodeId source = network.inputOf(wire.into, wire.input);
        try {
            network.connect(source, node.id, 0);
            network.connect(node.id, wire.into, wire.input);
        } catch (...) {
            restoreGraph(rewired);
            throw;
        }
        commitGraphEdit(start, "Insert " + network.node(node.id).name());
    }

    std::string GraphDocument::copyGraphNodes(std::uint32_t scope, const std::vector<jitnodes::NodeId>& ids, std::size_t* skipped) const {
        if (skipped != nullptr) {
            *skipped = 0;
        }
        const jitnodes::Network* network = findNetwork(scope);
        if (network == nullptr) {
            return {};
        }
        std::vector<jitnodes::NodeClip> clips;
        for (const jitnodes::NodeId id : ids) {
            if (!network->hasNode(id)) {
                continue;
            }
            if (!refuseGraphCopy(NodeRef(scope, id)).empty()) {
                if (skipped != nullptr) {
                    ++*skipped;
                }
                continue;
            }
            clips.push_back(jitnodes::copyNode(*network, id));
        }
        return clips.empty() ? std::string() : jitnodes::clipsToText(clips);
    }

    std::vector<NodeRef> GraphDocument::pasteGraphNodes(const std::string& text, std::uint32_t scope, float offset) {
        const std::vector<jitnodes::NodeClip> clips = jitnodes::clipsFromText(text);
        if (clips.empty()) {
            return {};
        }
        for (const jitnodes::NodeClip& clip : clips) {
            if (const std::string why = refuseGraphAdd(scope, clip.type); !why.empty()) {
                throw std::runtime_error(why);
            }
        }
        jitnodes::Network& network = networkOf(scope);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::vector<jitnodes::NodeId> added = jitnodes::pasteNodes(network, clips);
        std::vector<NodeRef> refs;
        for (const jitnodes::NodeId id : added) {
            jitnodes::Node& node = network.node(id);
            node.removeTag(imageDisplayTag);   // the copied one keeps it
            if (node.hasPosition()) {
                node.setPosition(node.posX() + offset, node.posY() + offset);
            }
            refs.push_back(NodeRef(scope, id));
        }
        commitGraphEdit(before, added.size() == 1 ? "Paste Node" : "Paste Nodes");
        return refs;
    }

    std::string GraphDocument::refuseGraphRemoval(const std::vector<NodeRef>& nodes) const {
        for (const NodeRef& ref : nodes) {
            if (std::string why = refuseGraphEdit(ref, true); !why.empty()) {
                return why;
            }
        }
        return {};
    }

    void GraphDocument::removeGraphNode(const NodeRef& ref) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        if (const std::string why = refuseGraphRemoval({ref}); !why.empty()) {
            throw std::runtime_error(why);
        }
        beforeRemove(*this, {ref});
        const jitnodes::GraphSnapshot before = snapshotGraph();
        if (networkOf(ref.scope).hasNode(ref.id)) {   // an event may have removed it
            mendBeforeRemoval(ref);
            networkOf(ref.scope).removeNode(ref.id);
        }
        commitGraphEdit(before, "Delete Node");
        afterRemove(*this);
    }

    void GraphDocument::removeGraphNodes(const std::vector<NodeRef>& refs, const std::string& description) {
        for (const NodeRef& ref : refs) {
            if (!hasNode(ref)) {
                throw std::runtime_error("no such node");
            }
        }
        if (refs.empty()) {
            return;
        }
        if (const std::string why = refuseGraphRemoval(refs); !why.empty()) {
            throw std::runtime_error(why);
        }
        beforeRemove(*this, refs);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const NodeRef& ref : refs) {
            if (hasNode(ref)) {   // removing a subnet takes its contents with it
                mendBeforeRemoval(ref);
                networkOf(ref.scope).removeNode(ref.id);
            }
        }
        commitGraphEdit(before, !description.empty() ? description : refs.size() == 1 ? "Delete Node" : "Delete Nodes");
        afterRemove(*this);
    }

    void GraphDocument::moveGraphWire(const NodeRef& oldTo, int oldIndex, const NodeRef& newTo, int newIndex) {
        if (oldTo.scope != newTo.scope) {
            throw std::runtime_error("nodes can only be connected inside one subnet");
        }
        if (!hasNode(oldTo) || !hasNode(newTo) || oldIndex < 0 || oldIndex >= node(oldTo).inputCount() || newIndex < 0) {
            throw std::runtime_error("no such input");
        }
        for (const NodeRef& ref : {oldTo, newTo}) {
            if (const std::string why = refuseGraphEdit(ref, false); !why.empty()) {
                throw std::runtime_error(why);
            }
        }
        jitnodes::Network& net = networkOf(oldTo.scope);
        const jitnodes::NodeId from = net.inputOf(oldTo.id, oldIndex);
        if (from == jitnodes::invalidNodeId) {
            throw std::runtime_error("that input is not wired");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            net.disconnect(oldTo.id, oldIndex);
            net.connect(from, newTo.id, newIndex);
        } catch (...) {
            restoreGraph(before);   // a cycle or a bad input: leave the graph as it was
            throw;
        }
        commitGraphEdit(before, "Move Wire");
    }

    void GraphDocument::disconnectGraphNode(const NodeRef& to, int inputIndex) {
        if (!hasNode(to) || inputIndex < 0 || inputIndex >= node(to).inputCount()) {
            throw std::runtime_error("no such input");
        }
        if (const std::string why = refuseGraphEdit(to, false); !why.empty()) {
            throw std::runtime_error(why);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        networkOf(to.scope).disconnect(to.id, inputIndex);
        commitGraphEdit(before, "Disconnect Nodes");
    }

    void GraphDocument::connectGraphNodes(const NodeRef& from, const NodeRef& to, int inputIndex) {
        if (from.scope != to.scope) {
            throw std::runtime_error("nodes can only be connected inside one subnet");
        }
        if (!hasNode(from) || !hasNode(to)) {
            throw std::runtime_error("no such node");
        }
        if (const std::string why = refuseGraphEdit(to, false); !why.empty()) {
            throw std::runtime_error(why);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        networkOf(to.scope).connect(from.id, to.id, inputIndex);
        commitGraphEdit(before, "Connect Nodes");
    }

    void GraphDocument::setGraphParam(const NodeRef& ref, const std::string& name, float value) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        writeGraphFloat(ref, name, value);
        commitGraphEdit(before, "Change " + name);
    }

    void GraphDocument::setGraphFloats(const NodeRef& ref, const std::map<std::string, float>& values, const std::string& description) {
        for (const auto& [name, value] : values) {
            const std::string why = refuseGraphFloat(ref, name, value);
            if (!why.empty()) {
                refuseLayerWrite(why);
            }
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const auto& [name, value] : values) {
            writeGraphFloat(ref, name, value);
        }
        commitGraphEdit(before, description);
    }

    std::string GraphDocument::animLayerName(std::uint32_t id) const {
        if (id == 0) {
            return "Base";
        }
        const jitnodes::AnimLayer* layer = network_->findAnimLayer(id);
        if (layer == nullptr) {
            throw std::runtime_error("no animation layer with id " + std::to_string(id));
        }
        return layer->name;
    }

    void GraphDocument::editAnimLayers(const std::string& description, const std::function<void(jitnodes::Network&)>& edit) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            edit(*network_);
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, description);
    }

    std::uint32_t GraphDocument::addAnimLayer(const std::string& name, jitnodes::AnimLayerMode mode) {
        std::uint32_t id = 0;
        editAnimLayers("Add Animation Layer", [&](jitnodes::Network& net) {
            id = net.addAnimLayer(name, mode);
            net.setAnimLayerColour(id, defaultAnimLayerColour(id));
        });
        return id;
    }

    std::uint32_t GraphDocument::addAnimLayerAbove(std::uint32_t below, const std::string& name) {
        if (below != 0) {
            animLayerName(below);   // throws for an id not in the table
        }
        std::uint32_t id = 0;
        editAnimLayers("Add Animation Layer", [&](jitnodes::Network& net) {
            id = net.addAnimLayer(name);
            net.setAnimLayerColour(id, defaultAnimLayerColour(id));
            const std::vector<jitnodes::AnimLayer>& table = net.animLayers();
            const auto at = std::find_if(table.begin(), table.end(), [below](const jitnodes::AnimLayer& layer) { return layer.id == below; });
            net.moveAnimLayer(id, below == 0 ? 0 : int(at - table.begin()) + 1);
            net.setActiveAnimLayer(id);
        });
        return id;
    }

    std::uint32_t GraphDocument::duplicateAnimLayer(std::uint32_t id) {
        std::uint32_t copy = 0;
        editAnimLayers("Duplicate Layer " + animLayerName(id), [&](jitnodes::Network& net) {
            copy = net.duplicateAnimLayer(id);
            net.setAnimLayerColour(copy, defaultAnimLayerColour(copy));
        });
        return copy;
    }

    std::uint32_t GraphDocument::animLayerColour(std::uint32_t id) const {
        if (id == 0) {
            return kBaseLayerColour;
        }
        const jitnodes::AnimLayer* layer = network_->findAnimLayer(id);
        if (layer == nullptr) {
            throw std::runtime_error("no animation layer with id " + std::to_string(id));
        }
        return layer->colour != 0 ? layer->colour : defaultAnimLayerColour(id);
    }

    void GraphDocument::setAnimLayerColour(std::uint32_t id, std::uint32_t colour) {
        const jitnodes::AnimLayer* layer = network_->findAnimLayer(id);
        if (layer != nullptr && layer->colour == (colour & 0xFFFFFFu)) {
            return;
        }
        editAnimLayers("Layer Colour " + animLayerName(id), [&](jitnodes::Network& net) { net.setAnimLayerColour(id, colour); });
    }

    std::vector<KeyRef> GraphDocument::animLayerKeys(std::uint32_t id) const {
        animLayerName(id);   // throws for an id not in the table
        std::vector<KeyRef> keys;
        std::vector<jitnodes::NodeId> path;
        const std::function<void(const jitnodes::Network&)> collect = [&](const jitnodes::Network& net) {
            const std::uint32_t scope = scopeOf(path);
            for (const jitnodes::NodeId nodeId : net.nodeIds()) {
                const jitnodes::Node& n = net.node(nodeId);
                if (id != 0 && n.usesAnimLayer(id)) {
                    for (const std::string& param : n.floatNames()) {
                        for (const jitnodes::Keyframe& key : n.layerKeyframes(param, id)) {
                            keys.push_back(KeyRef{NodeRef(scope, nodeId), param, key.time, id});
                        }
                    }
                }
                if (const jitnodes::Network* child = n.childNetwork()) {
                    path.push_back(nodeId);
                    collect(*child);
                    path.pop_back();
                }
            }
        };
        collect(*network_);
        std::sort(keys.begin(), keys.end());
        return keys;
    }

    void GraphDocument::removeAnimLayer(std::uint32_t id) {
        const std::string name = animLayerName(id);
        editAnimLayers("Delete Layer " + name, [id](jitnodes::Network& net) { net.removeAnimLayer(id); });
    }

    void GraphDocument::renameAnimLayer(std::uint32_t id, const std::string& name) {
        const std::string was = animLayerName(id);
        editAnimLayers("Rename Layer " + was, [&](jitnodes::Network& net) { net.renameAnimLayer(id, name); });
    }

    void GraphDocument::moveAnimLayer(std::uint32_t id, int index) {
        editAnimLayers("Move Layer " + animLayerName(id), [&](jitnodes::Network& net) { net.moveAnimLayer(id, index); });
    }

    void GraphDocument::setActiveAnimLayer(std::uint32_t id) {
        editAnimLayers("Set Active Layer " + animLayerName(id), [id](jitnodes::Network& net) { net.setActiveAnimLayer(id); });
    }

    void GraphDocument::setAnimLayerMode(std::uint32_t id, jitnodes::AnimLayerMode mode) {
        editAnimLayers("Layer Mode " + animLayerName(id), [&](jitnodes::Network& net) { net.setAnimLayerMode(id, mode); });
    }

    void GraphDocument::setAnimLayerWeight(std::uint32_t id, float weight) {
        const std::string name = animLayerName(id);
        if (autoKey_ || !network_->findAnimLayer(id)->weightKeys.empty()) {
            keyAnimLayerWeight(id, weight);
            return;
        }
        editAnimLayers("Layer Weight " + name, [&](jitnodes::Network& net) { net.setAnimLayerWeight(id, std::clamp(weight, 0.0f, 1.0f)); });
    }

    void GraphDocument::keyAnimLayerWeight(std::uint32_t id, float weight) {
        const std::string name = animLayerName(id);
        std::vector<jitnodes::Keyframe> keys = network_->findAnimLayer(id)->weightKeys;
        const double time = network_->time();
        const float value = std::clamp(weight, 0.0f, 1.0f);
        const auto at = std::find_if(keys.begin(), keys.end(), [time](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kKeyTolerance; });
        if (at != keys.end()) {
            at->value = value;
        } else {
            keys.push_back({time, value, jitnodes::KeyInterp::linear});
            jitnodes::sortKeyframes(keys);
        }
        editAnimLayers("Key Layer Weight " + name, [&](jitnodes::Network& net) { net.setAnimLayerWeightKeys(id, std::move(keys)); });
    }

    void GraphDocument::setAnimLayerWeightKeys(std::uint32_t id, std::vector<jitnodes::Keyframe> keys) {
        editAnimLayers("Layer Weight " + animLayerName(id), [&](jitnodes::Network& net) { net.setAnimLayerWeightKeys(id, std::move(keys)); });
    }

    void GraphDocument::setAnimLayerMuted(std::uint32_t id, bool muted) {
        editAnimLayers((muted ? "Mute Layer " : "Unmute Layer ") + animLayerName(id), [&](jitnodes::Network& net) { net.setAnimLayerMuted(id, muted); });
    }

    void GraphDocument::setAnimLayerSolo(std::uint32_t id, bool solo) {
        editAnimLayers((solo ? "Solo Layer " : "Unsolo Layer ") + animLayerName(id), [&](jitnodes::Network& net) { net.setAnimLayerSolo(id, solo); });
    }

    void GraphDocument::setAnimLayerLocked(std::uint32_t id, bool locked) {
        editAnimLayers((locked ? "Lock Layer " : "Unlock Layer ") + animLayerName(id), [&](jitnodes::Network& net) { net.setAnimLayerLocked(id, locked); });
    }

    std::string GraphDocument::setGraphExpression(const NodeRef& ref, const std::string& name, const std::string& expression) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            node(ref).setExpression(name, expression);
        } catch (const std::exception& error) {
            return error.what();
        }
        networkOf(ref.scope).markDirty(ref.id);
        commitGraphEdit(before, expression.empty() ? "Clear Expression" : "Set Expression");
        return {};
    }

    void GraphDocument::setTime(double seconds) {
        if (seconds == network_->time()) {
            return;
        }
        timeChanged(network_->setTime(seconds));
        onTimeMoved(*this);
    }

    void GraphDocument::setGraphString(const NodeRef& ref, const std::string& name, const std::string& value) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        writeString(ref, name, value);
        commitGraphEdit(before, "Change " + name);
    }

    bool GraphDocument::canPromoteRamp(const NodeRef& ref, const std::string& name) const {
        if (!hasNode(ref) || ref.scope == 0 || !node(ref).isRampParam(name) || !jitnodes::Ramp::parentReference(node(ref).getString(name)).empty()) {
            return false;
        }
        const NodeRef owner = parentOfScope(ref.scope);
        return hasNode(owner) && !node(owner).isAssetInstance();
    }

    std::string GraphDocument::promoteRamp(const NodeRef& ref, const std::string& name) {
        if (!canPromoteRamp(ref, name)) {
            throw std::runtime_error("'" + name + "' cannot be promoted: it must be a ramp of its own on a node inside a subnet");
        }
        const NodeRef owner = parentOfScope(ref.scope);
        std::string promoted = name;
        for (int number = 2; node(owner).hasFloat(promoted) || node(owner).hasString(promoted); ++number) {
            promoted = name + std::to_string(number);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        node(owner).addSpareRamp(promoted, node(ref).getString(name));
        node(ref).setString(name, "parent." + promoted);
        networkOf(ref.scope).markDirty(ref.id);
        commitGraphEdit(before, "Promote " + name);
        return promoted;
    }

    void GraphDocument::setGraphGeometry(const NodeRef& ref, const std::string& name, jitnodes::GeometryHandle geometry) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        node(ref).setGeometryParam(name, std::move(geometry));
        commitGraphEdit(before, "Change " + name);
    }

    void GraphDocument::renameGraphNode(const NodeRef& ref, const std::string& name) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::string oldName = node(ref).name(), oldLabel = objectLabel(node(ref));
        networkOf(ref.scope).renameNode(ref.id, name);
        mendAfterRename(ref, oldName, oldLabel);
        commitGraphEdit(before, "Rename Node");
    }

    void GraphDocument::setGraphTags(const NodeRef& ref, const std::vector<std::string>& tags) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        if (node(ref).tags() == tags) {
            return;
        }
        if (const std::string why = refuseTagEdit(ref, tags); !why.empty()) {
            throw std::runtime_error(why);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        node(ref).setTags(tags);
        networkOf(ref.scope).markDirty(ref.id);
        commitGraphEdit(before, "Change Tags");
    }

    void GraphDocument::setGraphTags(const NodeRef& ref, const std::vector<std::string>& tags, const std::map<std::string, std::vector<std::string>>& paramTags) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        jitnodes::Node& target = node(ref);
        for (const auto& [param, added] : paramTags) {
            if (!target.hasFloat(param)) {
                throw std::runtime_error("the node has no number parameter '" + param + "'");
            }
        }
        bool same = target.tags() == tags;
        for (const std::string& param : target.floatNames()) {
            const auto it = paramTags.find(param);
            const std::vector<std::string> wanted = it != paramTags.end() ? it->second : std::vector<std::string>();
            same = same && target.userParamTags(param) == wanted;
        }
        if (same) {
            return;
        }
        if (target.tags() != tags) {
            if (const std::string why = refuseTagEdit(ref, tags); !why.empty()) {
                throw std::runtime_error(why);
            }
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        target.setTags(tags);
        for (const std::string& param : target.floatNames()) {
            const auto it = paramTags.find(param);
            target.setParamTags(param, it != paramTags.end() ? it->second : std::vector<std::string>());
        }
        networkOf(ref.scope).markDirty(ref.id);
        commitGraphEdit(before, "Change Tags");
    }

    bool GraphDocument::isInternalTag(const NodeRef&, const std::string&, const std::string&) const { return false; }

    void GraphDocument::setGraphParamTags(const NodeRef& ref, const std::string& param, const std::vector<std::string>& tags) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        const jitnodes::Node& target = node(ref);
        if (!target.hasFloat(param)) {
            throw std::runtime_error("the node has no number parameter '" + param + "'");
        }
        std::map<std::string, std::vector<std::string>> paramTags;
        for (const std::string& name : target.floatNames()) {
            paramTags[name] = name == param ? tags : target.userParamTags(name);
        }
        setGraphTags(ref, target.tags(), paramTags);
    }

    bool GraphDocument::graphFromText(const std::string& text) {
        try {
            jitnodes::loadNetwork(*network_, text);
        } catch (const std::exception&) {
            return false;
        }
        graphChanged();
        return true;
    }

    bool GraphDocument::readFromFile(const std::string& path) {
        try {
            jitnodes::loadNetworkFromFile(*network_, path);
        } catch (const std::exception&) {
            return false;
        }
        return true;
    }

    bool GraphDocument::writeToFile(const std::string& path) {
        try {
            jitnodes::saveNetworkToFile(*network_, path);
        } catch (const std::exception&) {
            return false;
        }
        return true;
    }

}
