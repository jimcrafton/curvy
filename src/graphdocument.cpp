#include "curvy/graphdocument.h"

#include "curvy/appearancenode.h"
#include "curvy/objectnode.h"
#include "curvy/rendernode.h"

#include <jitnodes/graph/animation.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>

namespace curvy {

    GraphDocument::GraphDocument() {
        network_->setStampAnonymousShapes(true);
        registerObjectNodes();
        registerAppearanceNodes();
        registerRenderNode();
    }

    void GraphDocument::graphChanged() {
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

    std::uint32_t GraphDocument::scopeOf(const std::vector<jitnodes::NodeId>& path) {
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
            if (const jitnodes::Network* child = from.node(id).childNetwork()) {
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
            if (jitnodes::Network* child = node.childNetwork()) {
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
        const std::vector<std::uint32_t> uids = uidsOfShapeKey(key);
        return uids.empty() ? kNoNode : nodeOfUid(uids.back());
    }

    std::string GraphDocument::shapeKeyOf(const NodeRef& ref) const {
        const jitnodes::Network* net = findNetwork(ref.scope);
        if (net == nullptr || !net->hasNode(ref.id)) {
            return {};
        }
        return net->keyPrefix() + net->node(ref.id).uidText();
    }

    jitnodes::GraphSnapshot GraphDocument::snapshotGraph() const {
        jitnodes::GraphSnapshot snapshot = jitnodes::snapshotNetwork(*network_, lastSnapshot_.get());
        lastSnapshot_ = std::make_shared<const jitnodes::GraphSnapshot>(snapshot);
        return snapshot;
    }

    void GraphDocument::commitGraphEdit(const jitnodes::GraphSnapshot& before, const std::string& description) {
        jitnodes::GraphSnapshot after = jitnodes::snapshotNetwork(*network_, &before);
        if (jitnodes::sameGraph(before, after)) {
            return;
        }
        auto b = std::make_shared<const jitnodes::GraphSnapshot>(before);
        auto a = std::make_shared<const jitnodes::GraphSnapshot>(std::move(after));
        auto applied = std::make_shared<bool>(true);   // push() runs doIt at once, and the edit is already in the network
        undoStack_.push({description,
            [this, a, b, applied]() {
                if (*applied) {
                    *applied = false;
                } else {
                    jitnodes::restoreSnapshot(*network_, *a, b.get());
                }
                graphChanged();
            },
            [this, a, b]() { jitnodes::restoreSnapshot(*network_, *b, a.get()); graphChanged(); }});
        afterEdit(*this, description);
    }

    namespace {
        constexpr double kKeyTolerance = 1e-6;

        void putKey(jitnodes::Node& node, const std::string& name, double time, float value) {
            std::vector<jitnodes::Keyframe> keys = node.keyframes(name);
            for (jitnodes::Keyframe& key : keys) {
                if (std::abs(key.time - time) < kKeyTolerance) {
                    key.value = value;
                    node.setKeyframes(name, std::move(keys));
                    return;
                }
            }
            keys.push_back({time, value, jitnodes::KeyInterp::linear});
            node.setKeyframes(name, std::move(keys));
        }

        // A number written to a parameter an expression drives replaces the expression (as the jitnodes editor does). A keyed parameter
        // takes an edit as a key at the current time, and so does any other while auto-key is on; otherwise the edit is its stored value.
        void writeFloat(jitnodes::Network& network, jitnodes::NodeId id, const std::string& name, float value, double time, bool autoKey) {
            jitnodes::Node& node = network.node(id);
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

        const jitnodes::Keyframe* keyAt(const std::vector<jitnodes::Keyframe>& keys, double time) {
            for (const jitnodes::Keyframe& key : keys) {
                if (std::abs(key.time - time) < kKeyTolerance) {
                    return &key;
                }
            }
            return nullptr;
        }

        // The key at `time` goes; the last one leaves the parameter a plain number at the value it had.
        bool dropKey(jitnodes::Node& node, const std::string& name, double time) {
            std::vector<jitnodes::Keyframe> keys = node.keyframes(name);
            const auto at = std::find_if(keys.begin(), keys.end(), [&](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kKeyTolerance; });
            if (at == keys.end()) {
                return false;
            }
            keys.erase(at);
            if (keys.empty()) {
                const float held = jitnodes::evaluateKeyframes(node.keyframes(name), time);
                node.clearAnimation(name);
                node.setFloat(name, held);
            } else {
                node.setKeyframes(name, std::move(keys));
            }
            return true;
        }
    }

    void GraphDocument::setGraphFloatLive(const NodeRef& ref, const std::string& name, float value) {
        writeFloat(networkOf(ref.scope), ref.id, name, value, network_->time(), autoKey_);
        graphChanged();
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
        std::size_t keyed = 0;
        for (const auto& [ref, name] : params) {
            jitnodes::Network& net = networkOf(ref.scope);
            jitnodes::Node& node = net.node(ref.id);
            if (!node.expression(name).empty() || keyAt(node.keyframes(name), time) != nullptr) {
                continue;
            }
            putKey(node, name, time, net.paramValue(ref.id, name));
            net.markDirty(ref.id);
            ++keyed;
        }
        return keyed;
    }

    std::size_t GraphDocument::removeGraphKeys(const std::vector<ParamRef>& params, const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::size_t removed = 0;
        for (const auto& [ref, name] : params) {
            jitnodes::Network& net = networkOf(ref.scope);
            if (dropKey(net.node(ref.id), name, network_->time())) {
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
        std::vector<jitnodes::Keyframe> movedKeys;
        std::vector<jitnodes::Keyframe> staying;
        for (const jitnodes::Keyframe& key : keys) {
            if (isMoving(key.time)) {
                jitnodes::Keyframe placed = key;
                placed.time = place(key.time);
                movedKeys.push_back(placed);
            } else {
                staying.push_back(key);
            }
        }
        // The later of two moved keys on one frame wins: keys are in time order, so keep the last one placed at each time.
        std::vector<jitnodes::Keyframe> result;
        for (const jitnodes::Keyframe& key : staying) {
            const bool covered = std::any_of(movedKeys.begin(), movedKeys.end(), [&key](const jitnodes::Keyframe& m) { return std::abs(m.time - key.time) < kKeyTolerance; });
            if (!covered) {
                result.push_back(key);
            }
        }
        for (std::size_t i = 0; i < movedKeys.size(); ++i) {
            const bool laterOnSameFrame = std::any_of(movedKeys.begin() + std::ptrdiff_t(i) + 1, movedKeys.end(),
                                                      [&](const jitnodes::Keyframe& m) { return std::abs(m.time - movedKeys[i].time) < kKeyTolerance; });
            if (!laterOnSameFrame) {
                result.push_back(movedKeys[i]);
            }
        }
        jitnodes::sortKeyframes(result);
        if (moved != nullptr) {
            moved->clear();
            for (double time : moving) {
                const bool found = std::any_of(keys.begin(), keys.end(), [time](const jitnodes::Keyframe& key) { return std::abs(key.time - time) < kKeyTolerance; });
                moved->push_back(found ? place(time) : time);
            }
        }
        return result;
    }

    void GraphDocument::setGraphKeyframesLive(const NodeRef& ref, const std::string& name, std::vector<jitnodes::Keyframe> keys) {
        jitnodes::Network& net = networkOf(ref.scope);
        net.node(ref.id).setKeyframes(name, std::move(keys));
        net.markDirty(ref.id);
        graphChanged();
    }

    std::vector<KeyRef> GraphDocument::retimeGraphKeys(const std::vector<KeyRef>& keys, double offset, double factor, double pivot,
                                                       const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::map<std::pair<NodeRef, std::string>, std::vector<std::size_t>> byParam;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            byParam[{keys[i].node, keys[i].param}].push_back(i);
        }
        std::vector<KeyRef> result = keys;
        const double fps = network_->fps();
        for (const auto& [param, indices] : byParam) {
            if (!hasNode(param.first)) {
                continue;
            }
            jitnodes::Network& net = networkOf(param.first.scope);
            jitnodes::Node& node = net.node(param.first.id);
            std::vector<double> moving;
            for (std::size_t index : indices) {
                moving.push_back(keys[index].time);
            }
            std::vector<double> moved;
            node.setKeyframes(param.second, retimeKeyframes(node.keyframes(param.second), moving, offset, factor, pivot, fps, &moved));
            net.markDirty(param.first.id);
            for (std::size_t i = 0; i < indices.size(); ++i) {
                result[indices[i]].time = moved[i];
            }
        }
        commitGraphEdit(before, description);
        return result;
    }

    std::size_t GraphDocument::deleteGraphKeys(const std::vector<KeyRef>& keys, const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::size_t removed = 0;
        for (const KeyRef& key : keys) {
            if (!hasNode(key.node)) {
                continue;
            }
            jitnodes::Network& net = networkOf(key.node.scope);
            if (dropKey(net.node(key.node.id), key.param, key.time)) {
                net.markDirty(key.node.id);
                ++removed;
            }
        }
        if (removed > 0) {
            commitGraphEdit(before, description);
        }
        return removed;
    }

    std::size_t GraphDocument::setGraphKeyInterp(const std::vector<KeyRef>& keys, jitnodes::KeyInterp interp, const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::size_t changed = 0;
        for (const KeyRef& ref : keys) {
            if (!hasNode(ref.node)) {
                continue;
            }
            jitnodes::Network& net = networkOf(ref.node.scope);
            jitnodes::Node& node = net.node(ref.node.id);
            std::vector<jitnodes::Keyframe> list = node.keyframes(ref.param);
            bool hit = false;
            for (jitnodes::Keyframe& key : list) {
                if (std::abs(key.time - ref.time) < kKeyTolerance && key.interp != interp) {
                    key.interp = interp;
                    hit = true;
                }
            }
            if (hit) {
                node.setKeyframes(ref.param, std::move(list));
                net.markDirty(ref.node.id);
                ++changed;
            }
        }
        if (changed > 0) {
            commitGraphEdit(before, description);
        }
        return changed;
    }

    std::vector<KeyCopy> GraphDocument::copyGraphKeys(const std::vector<KeyRef>& keys) const {
        std::vector<KeyCopy> copies;
        for (const KeyRef& ref : keys) {
            if (!hasNode(ref.node)) {
                continue;
            }
            const jitnodes::Keyframe* key = keyAt(node(ref.node).keyframes(ref.param), ref.time);
            if (key != nullptr) {
                copies.push_back(KeyCopy{ref.node, ref.param, key->time, key->value, key->interp});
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
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const double fps = network_->fps();
        std::vector<KeyRef> pasted;
        for (const KeyCopy& copy : keys) {
            if (!hasNode(copy.node)) {
                continue;
            }
            jitnodes::Network& net = networkOf(copy.node.scope);
            jitnodes::Node& target = net.node(copy.node.id);
            if (!target.expression(copy.param).empty()) {
                continue;
            }
            const double time = std::round((at + copy.offset) * fps) / fps;
            putKey(target, copy.param, time, copy.value);
            std::vector<jitnodes::Keyframe> list = target.keyframes(copy.param);
            for (jitnodes::Keyframe& key : list) {
                if (std::abs(key.time - time) < kKeyTolerance) {
                    key.interp = copy.interp;
                }
            }
            target.setKeyframes(copy.param, std::move(list));
            net.markDirty(copy.node.id);
            pasted.push_back(KeyRef{copy.node, copy.param, time});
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

    void GraphDocument::setGraphStringLive(const NodeRef& ref, const std::string& name, const std::string& value) {
        node(ref).setString(name, value);
        networkOf(ref.scope).markDirty(ref.id);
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
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::Network& net = networkOf(ref.scope);
        putKey(net.node(ref.id), name, network_->time(), value);
        net.markDirty(ref.id);
        commitGraphEdit(before, "Set Key " + name);
    }

    void GraphDocument::removeGraphKey(const NodeRef& ref, const std::string& name) {
        removeGraphKeys({{ref, name}}, "Remove Key " + name);
    }

    bool GraphDocument::hasKeyAtTime(const NodeRef& ref, const std::string& name) const {
        return keyAt(node(ref).keyframes(name), network_->time()) != nullptr;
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
        const NodeRef ref(scope, networkOf(scope).addNode(type, name));
        commitGraphEdit(before, "Add " + type);
        return ref;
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
        jitnodes::Network& network = networkOf(scope);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::vector<jitnodes::NodeId> added = jitnodes::pasteNodes(network, clips);
        std::vector<NodeRef> refs;
        for (const jitnodes::NodeId id : added) {
            jitnodes::Node& node = network.node(id);
            if (node.hasPosition()) {
                node.setPosition(node.posX() + offset, node.posY() + offset);
            }
            refs.push_back(NodeRef(scope, id));
        }
        commitGraphEdit(before, added.size() == 1 ? "Paste Node" : "Paste Nodes");
        return refs;
    }

    void GraphDocument::removeGraphNode(const NodeRef& ref) {
        if (!hasNode(ref)) {
            throw std::runtime_error("no such node");
        }
        if (const std::string why = refuseGraphEdit(ref, true); !why.empty()) {
            throw std::runtime_error(why);
        }
        beforeRemove(*this, {ref});
        const jitnodes::GraphSnapshot before = snapshotGraph();
        if (networkOf(ref.scope).hasNode(ref.id)) {   // an event may have removed it
            networkOf(ref.scope).removeNode(ref.id);
        }
        commitGraphEdit(before, "Delete Node");
        afterRemove(*this);
    }

    void GraphDocument::removeGraphNodes(const std::vector<NodeRef>& refs) {
        for (const NodeRef& ref : refs) {
            if (!hasNode(ref)) {
                throw std::runtime_error("no such node");
            }
            if (const std::string why = refuseGraphEdit(ref, true); !why.empty()) {
                throw std::runtime_error(why);
            }
        }
        if (refs.empty()) {
            return;
        }
        beforeRemove(*this, refs);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const NodeRef& ref : refs) {
            if (hasNode(ref)) {   // removing a subnet takes its contents with it
                networkOf(ref.scope).removeNode(ref.id);
            }
        }
        commitGraphEdit(before, refs.size() == 1 ? "Delete Node" : "Delete Nodes");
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
        writeFloat(networkOf(ref.scope), ref.id, name, value, network_->time(), autoKey_);
        commitGraphEdit(before, "Change " + name);
    }

    void GraphDocument::setGraphFloats(const NodeRef& ref, const std::map<std::string, float>& values, const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const auto& [name, value] : values) {
            writeFloat(networkOf(ref.scope), ref.id, name, value, network_->time(), autoKey_);
        }
        commitGraphEdit(before, description);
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
        node(ref).setString(name, value);
        networkOf(ref.scope).markDirty(ref.id);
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
        networkOf(ref.scope).renameNode(ref.id, name);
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

    void GraphDocument::clearGraph() {
        network_->clear();
        onGraphChanged(*this);
    }

}
