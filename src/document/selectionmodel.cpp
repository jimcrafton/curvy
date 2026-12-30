#include "curvy/document/selectionmodel.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pathpoints.h"

#include <algorithm>

namespace curvy {

    using newui::SyncReturn;

    namespace {
        constexpr const char* const mergeType = "merge";
        constexpr const char* const transformType = "transform";
    }

    void SelectionModel::setDocument(GraphDocument* document) {
        connection_.disconnect();
        documentGoing_.disconnect();
        isolation_ = NodeRef();
        activeLayer_ = NodeRef();
        document_ = document;
        if (document_) {
            connection_ = document_->onGraphChanged.add([this](GraphDocument&) {
                prune();
                return SyncReturn(SyncReturn::Ignored);
            });
            documentGoing_ = document_->onFreeing().add([this](newui::Component&) {
                document_ = nullptr;
                return SyncReturn(SyncReturn::Ignored);
            });
        }
        clearPoints();
        deselect();
    }

    bool SelectionModel::contains(const NodeRef& node) const {
        return std::find(items_.begin(), items_.end(), node) != items_.end();
    }

    bool SelectionModel::known(const NodeRef& node) const {
        return document_ && node.valid() && document_->hasNode(node);
    }

    void SelectionModel::changed() {
        if (known(primary_)) {
            const NodeRef layer = find(Role::Layer, primary_);
            if (layer.valid()) {
                activeLayer_ = layer;
            }
        }
        onChanged(*this);
    }

    bool SelectionModel::setActiveLayer(const NodeRef& layer) {
        if (!known(layer) || dynamic_cast<const ObjectNode*>(&document_->node(layer)) == nullptr || !document_->node(layer).hasTag(layerTag)) {
            return false;
        }
        if (layer == activeLayer_) {
            return false;
        }
        activeLayer_ = layer;
        onChanged(*this);
        return true;
    }

    bool SelectionModel::setTransformMode(TransformMode mode) {
        if (mode == transformMode_) {
            return false;
        }
        transformMode_ = mode;
        onChanged(*this);
        return true;
    }

    bool SelectionModel::isShapeKeyLocked(const std::string& key) const {
        if (!document_) {
            return false;
        }
        for (const std::uint32_t uid : document_->shownUids(key)) {
            const NodeRef ref = document_->nodeOfUid(uid);
            if (known(ref) && dynamic_cast<const ObjectNode*>(&document_->node(ref)) != nullptr && document_->node(ref).getFloat("locked") >= 0.5f) {
                return true;
            }
        }
        return false;
    }

    bool SelectionModel::set(const NodeRef& node) {
        if (!known(node)) {
            return deselect();
        }
        if (items_.size() == 1 && items_.front() == node && primary_ == node) {
            return false;
        }
        items_.assign(1, node);
        primary_ = node;
        changed();
        return true;
    }

    bool SelectionModel::selectShapeKey(const std::string& key, bool additive) {
        if (!document_) {
            return false;
        }
        const NodeRef node = isShapeKeyLocked(key) ? kNoNode : document_->nodeForShapeKey(key);
        if (additive) {
            return node.valid() && (contains(node) ? setPrimary(node) : add(node));
        }
        return set(node);   // a key that names nothing (a click on empty canvas) clears
    }

    bool SelectionModel::selectShapeKeys(const std::vector<std::string>& keys, Combine how) {
        if (!document_) {
            return false;
        }
        std::vector<NodeRef> nodes;
        for (const std::string& key : keys) {
            if (!isShapeKeyLocked(key)) {
                nodes.push_back(document_->nodeForShapeKey(key));
            }
        }
        return selectNodes(nodes, how);
    }

    bool SelectionModel::selectNodes(const std::vector<NodeRef>& all, Combine how) {
        std::vector<NodeRef> nodes;
        for (const NodeRef& node : all) {
            if (node.valid() && std::find(nodes.begin(), nodes.end(), node) == nodes.end()) {
                nodes.push_back(node);
            }
        }
        switch (how) {
            case Combine::Replace:
                return nodes.empty() ? deselect() : replace(nodes);
            case Combine::Add:
                return addAll(nodes);
            case Combine::Subtract: {
                std::vector<NodeRef> kept;
                for (const NodeRef& item : items_) {
                    if (std::find(nodes.begin(), nodes.end(), item) == nodes.end()) {
                        kept.push_back(item);
                    }
                }
                return kept.size() == items_.size() ? false : (kept.empty() ? deselect() : replace(kept));
            }
        }
        return false;
    }

    bool SelectionModel::stepUp() {
        if (!document_ || !primary_.valid()) {
            return false;
        }
        const NodeRef up = enclosing(primary_);
        return up.valid() && set(up);
    }

    NodeRef SelectionModel::pickShapeKey(const std::string& key) const {
        const std::vector<std::uint32_t> uids = document_ ? document_->shownUids(key) : std::vector<std::uint32_t>();
        if (uids.empty() || isShapeKeyLocked(key)) {
            return kNoNode;
        }
        std::size_t from = 0;
        if (known(isolation_)) {
            const auto inside = std::find(uids.begin(), uids.end() - 1, document_->node(isolation_).uid());
            if (inside == uids.end() - 1) {
                return kNoNode;
            }
            from = std::size_t(inside - uids.begin()) + 1;
        }
        for (std::size_t i = from; i + 1 < uids.size(); ++i) {   // the last uid is the generator itself
            const NodeRef ref = document_->nodeOfUid(uids[i]);
            if (known(ref) && objecttree::asContainer(document_->node(ref)) != nullptr && !document_->node(ref).hasTag(layerTag)) {
                return ref;
            }
        }
        return document_->nodeForShapeKey(key);
    }

    NodeRef SelectionModel::pickInnermostShapeKey(const std::string& key) const {
        if (!known(pickShapeKey(key))) {
            return kNoNode;
        }
        return document_->nodeForShapeKey(key);
    }

    bool SelectionModel::enterGroupAt(const std::string& key) {
        const NodeRef group = pickShapeKey(key);
        if (!known(group) || objecttree::asContainer(document_->node(group)) == nullptr) {
            return false;
        }
        isolate(group);
        if (!set(pickShapeKey(key))) {
            changed();   // the dimming around the group still has to repaint
        }
        return true;
    }

    bool SelectionModel::enterGroup(const NodeRef& group) {
        if (!known(group) || group == isolation_ || objecttree::asContainer(document_->node(group)) == nullptr ||
            document_->node(group).hasTag(layerTag)) {
            return false;
        }
        isolate(group);
        changed();
        return true;
    }

    void SelectionModel::isolate(const NodeRef& container) {
        // The instances that are still around it stay in edit.
        std::vector<NodeRef> edited;
        for (NodeRef up = container; known(up); up = document_->outerOf(up)) {
            if (document_->definitionOf(up).valid() && objecttree::asShapeObject(document_->node(up)) != nullptr) {
                edited.insert(edited.begin(), up);
            }
        }
        isolation_ = container;
        if (document_ != nullptr) {
            document_->setEditedInstances(std::move(edited));
        }
    }

    NodeRef SelectionModel::placedAs(const NodeRef& container) const {
        const NodeRef outer = known(container) && container.scope == 0 ? document_->outerOf(container) : kNoNode;
        return outer.valid() ? outer : container;
    }

    bool SelectionModel::enterSymbol(const std::vector<NodeRef>& instances) {
        if (document_ == nullptr || instances.empty()) {
            return false;
        }
        NodeRef inside;
        for (const NodeRef& object : instances) {
            if (!known(object) || objecttree::asShapeObject(document_->node(object)) == nullptr || !document_->definitionOf(object).valid()) {
                return false;
            }
            NodeRef root = object;
            while (root.scope != 0) {
                root = document_->parentOfScope(root.scope);
            }
            if (inside.valid() ? root != inside : document_->node(root).hasTag(symbolTag)) {
                return false;
            }
            inside = document_->definitionOf(object);
        }
        if (isolation_ == inside && document_->editedInstances() == instances) {
            return false;
        }
        document_->setEditedInstances(instances);
        isolation_ = inside;
        if (!deselect()) {
            changed();
        }
        return true;
    }

    bool SelectionModel::enterSymbol(const NodeRef& instance) {
        const NodeRef object = known(instance) && objecttree::asShapeObject(document_->node(instance)) == nullptr
                                   ? document_->parentOfScope(instance.scope) : instance;
        if (!known(object)) {
            return false;
        }
        std::vector<NodeRef> instances;
        for (NodeRef up = object; known(up); up = document_->outerOf(up)) {
            if (objecttree::asShapeObject(document_->node(up)) != nullptr && document_->definitionOf(up).valid()) {
                instances.insert(instances.begin(), up);
            }
        }
        return enterSymbol(instances);
    }

    bool SelectionModel::leaveSymbol() {
        if (document_ == nullptr || document_->editedInstances().empty()) {
            return false;
        }
        const NodeRef object = document_->editedInstances().back();
        const NodeRef up = enclosing(object);
        isolate(known(up) && !document_->node(up).hasTag(layerTag) ? up : NodeRef());
        if (!set(object)) {
            changed();
        }
        return true;
    }

    NodeRef SelectionModel::editedSymbol() const {
        return document_ != nullptr && !document_->editedInstances().empty() ? document_->definitionOf(document_->editedInstances().back()) : kNoNode;
    }

    bool SelectionModel::exitGroup() {
        if (!isolation_.valid()) {
            return false;
        }
        const NodeRef up = known(isolation_) ? enclosing(isolation_) : kNoNode;
        const NodeRef left = placedAs(isolation_);
        isolate(known(up) && !document_->node(up).hasTag(layerTag) ? up : NodeRef());
        if (!set(left)) {
            changed();
        }
        return true;
    }

    std::vector<NodeRef> SelectionModel::isolationPath() const {
        std::vector<NodeRef> path;
        for (NodeRef node = isolation_; known(node); node = enclosing(node)) {
            path.push_back(node);
        }
        std::reverse(path.begin(), path.end());
        return path;
    }

    bool SelectionModel::exitTo(const NodeRef& level) {
        const std::vector<NodeRef> path = isolationPath();
        if (path.empty() || level == isolation_) {
            return false;
        }
        const bool top = !level.valid() || (known(level) && document_->node(level).hasTag(layerTag));
        const auto at = std::find(path.begin(), path.end(), level);
        if (!top && at == path.end()) {
            return false;
        }
        std::size_t below = 0;
        if (top) {
            while (below < path.size() && document_->node(path[below]).hasTag(layerTag)) {
                ++below;
            }
        } else {
            below = std::size_t(at - path.begin()) + 1;
        }
        const NodeRef left = below < path.size() ? placedAs(path[below]) : kNoNode;
        isolate(top ? NodeRef() : level);
        if (!left.valid() || !set(left)) {
            changed();
        }
        return true;
    }

    bool SelectionModel::reveal(const NodeRef& node) {
        if (!known(node)) {
            return false;
        }
        const NodeRef up = enclosing(node);
        const NodeRef isolation = known(up) && !document_->node(up).hasTag(layerTag) ? up : NodeRef();
        const bool isolationChanged = isolation != isolation_;
        isolate(isolation);
        if (!set(node) && isolationChanged) {
            changed();
        }
        return true;
    }

    bool SelectionModel::isShapeKeyDimmed(const std::string& key) const {
        if (!known(isolation_)) {
            return false;
        }
        const std::vector<std::uint32_t> uids = document_->shownUids(key);
        return std::find(uids.begin(), uids.end(), document_->node(isolation_).uid()) == uids.end();
    }

    bool SelectionModel::isShapeKeySelected(const std::string& key) const {
        if (!document_ || items_.empty()) {
            return false;
        }
        const std::vector<std::uint32_t> uids = document_->shownUids(key);
        for (const NodeRef& item : items_) {
            if (document_->hasNode(item) && std::find(uids.begin(), uids.end(), document_->node(item).uid()) != uids.end()) {
                return true;
            }
        }
        return false;
    }

    void SelectionModel::clear() {
        deselect();
    }

    bool SelectionModel::deselect() {
        if (items_.empty() && !primary_.valid()) {
            return false;
        }
        items_.clear();
        primary_ = NodeRef();
        changed();
        return true;
    }

    bool SelectionModel::add(const NodeRef& node) {
        if (!known(node)) {
            return false;
        }
        if (contains(node)) {
            return setPrimary(node);
        }
        items_.push_back(node);
        primary_ = node;
        changed();
        return true;
    }

    bool SelectionModel::addAll(const std::vector<NodeRef>& nodes) {
        bool any = false;
        for (const NodeRef& node : nodes) {
            if (known(node) && !contains(node)) {
                items_.push_back(node);
                primary_ = node;
                any = true;
            }
        }
        if (any) {
            changed();
        }
        return any;
    }

    bool SelectionModel::remove(const NodeRef& node) {
        const auto found = std::find(items_.begin(), items_.end(), node);
        if (found == items_.end()) {
            return false;
        }
        items_.erase(found);
        primary_ = items_.empty() ? NodeRef() : items_.back();
        changed();
        return true;
    }

    bool SelectionModel::toggle(const NodeRef& node) {
        return contains(node) ? remove(node) : add(node);
    }

    bool SelectionModel::setPrimary(const NodeRef& node) {
        if (!contains(node) || primary_ == node) {
            return false;
        }
        primary_ = node;
        changed();
        return true;
    }

    bool SelectionModel::replace(const std::vector<NodeRef>& nodes) {
        std::vector<NodeRef> next;
        for (const NodeRef& node : nodes) {
            if (known(node) && std::find(next.begin(), next.end(), node) == next.end()) {
                next.push_back(node);
            }
        }
        const NodeRef primary = next.empty() ? NodeRef() : next.back();
        if (next == items_ && primary == primary_) {
            return false;
        }
        items_ = std::move(next);
        primary_ = primary;
        changed();
        return true;
    }

    bool SelectionModel::setPoints(const std::vector<PointSelection>& points) {
        std::vector<PointSelection> next;
        for (const PointSelection& part : points) {
            if (!part.anchors.empty() && known(part.node)) {
                next.push_back(part);
            }
        }
        if (next == points_) {
            return false;
        }
        points_ = std::move(next);
        onPointsChanged(*this);
        return true;
    }

    void SelectionModel::prunePoints() {
        if (points_.empty()) {
            return;
        }
        std::vector<PointSelection> kept = points_;
        for (PointSelection& part : kept) {
            if (!known(part.node) || document_->node(part.node).typeName() != "geometry") {
                continue;
            }
            if (const jitnodes::GeometryHandle& geometry = document_->node(part.node).geometryParam("geometry")) {
                part.anchors.erase(part.anchors.lower_bound(PathPoints::anchorCount(*geometry)), part.anchors.end());
            }
        }
        setPoints(kept);
    }

    bool SelectionModel::prune() {
        prunePoints();
        // An instance in edit may go while its definition stays.
        NodeRef root = isolation_;
        while (known(root) && document_->outerOf(root).valid()) {
            root = document_->outerOf(root);
        }
        const bool isolationLost = isolation_.valid() && (!known(root) || document_->node(root).hasTag(symbolTag));
        if (isolationLost) {
            isolate(NodeRef());
        }
        if (activeLayer_.valid() && !known(activeLayer_)) {
            activeLayer_ = NodeRef();   // whoever shows it refreshes on the same onGraphChanged
        }
        const std::size_t before = items_.size();
        items_.erase(std::remove_if(items_.begin(), items_.end(), [this](const NodeRef& node) { return !known(node); }), items_.end());
        if (items_.size() == before) {
            if (isolationLost) {
                changed();
            }
            return isolationLost;
        }
        if (!contains(primary_)) {
            primary_ = items_.empty() ? NodeRef() : items_.back();
        }
        changed();
        return true;
    }

    NodeRef SelectionModel::enclosing(const NodeRef& node) const {
        NodeRef current = node;
        while (document_) {
            const NodeRef owner = known(current) ? document_->outerOf(current) : kNoNode;
            if (!known(owner)) {
                return kNoNode;
            }
            if (objecttree::asContainer(document_->node(owner)) != nullptr) {
                return owner;
            }
            current = owner;
        }
        return kNoNode;
    }

    NodeRef SelectionModel::objectOf(const NodeRef& node) const {
        if (!known(node)) {
            return kNoNode;
        }
        if (objecttree::asContainer(document_->node(node)) != nullptr) {
            return node;
        }
        return enclosing(node);
    }

    std::vector<NodeRef> SelectionModel::chainOf(const NodeRef& from) const {
        return known(from) ? shapeChainOf(*document_, from) : std::vector<NodeRef>();
    }

    NodeRef shapeEntryOf(const GraphDocument& document, const NodeRef& ref) {
        if (!ref.valid() || !document.hasNode(ref)) {
            return kNoNode;
        }
        const ObjectNode* shape = objecttree::asShapeObject(document.node(ref));
        if (shape == nullptr) {
            return ref;
        }
        const jitnodes::NodeId shown = shape->network().displayNode();
        return shape->network().hasNode(shown) ? NodeRef(document.scopeOfSubnet(ref), shown) : kNoNode;
    }

    std::vector<NodeRef> shapeChainOf(const GraphDocument& document, const NodeRef& start) {
        std::vector<NodeRef> chain;
        const NodeRef from = shapeEntryOf(document, start);
        if (!from.valid() || dynamic_cast<const ObjectNode*>(&document.node(from)) != nullptr) {
            return chain;
        }
        const jitnodes::Network* network = document.findNetwork(from.scope);
        if (network == nullptr) {
            return chain;
        }
        const auto stops = [network](jitnodes::NodeId id) {
            const jitnodes::Node& node = network->node(id);
            return node.typeName() == mergeType || dynamic_cast<const ObjectNode*>(&node) != nullptr;
        };
        std::vector<jitnodes::NodeId> ids{from.id};
        const std::size_t limit = network->nodeCount();
        jitnodes::NodeId current = from.id;
        for (std::size_t i = 0; i < limit && network->node(current).inputCount() > 0; ++i) {
            const jitnodes::NodeId input = network->inputOf(current, 0);
            if (input == jitnodes::invalidNodeId || stops(input) || std::find(ids.begin(), ids.end(), input) != ids.end()) {
                break;
            }
            ids.insert(ids.begin(), input);
            current = input;
        }
        current = from.id;
        for (std::size_t i = 0; i < limit; ++i) {
            jitnodes::NodeId next = jitnodes::invalidNodeId;
            for (jitnodes::NodeId consumer : network->consumersOf(current)) {
                if (!stops(consumer) && std::find(ids.begin(), ids.end(), consumer) == ids.end()) {
                    next = consumer;   // a branch that also feeds the merge is followed past it
                    break;
                }
            }
            if (next == jitnodes::invalidNodeId) {
                break;
            }
            ids.push_back(next);
            current = next;
        }
        for (jitnodes::NodeId id : ids) {
            chain.push_back(NodeRef(from.scope, id));
        }
        return chain;
    }

    NodeRef SelectionModel::find(Role role, const NodeRef& from) const {
        if (!known(from)) {
            return kNoNode;
        }
        switch (role) {
        case Role::Object:
            return objectOf(from);
        case Role::Layer: {
            for (NodeRef object = objectOf(from); known(object); object = enclosing(object)) {
                if (document_->node(object).hasTag(layerTag)) {
                    return object;
                }
            }
            return kNoNode;
        }
        case Role::ObjectXform: {
            const NodeRef object = objectOf(from);
            return known(object) ? object : kNoNode;   // the object's transform is its own
        }
        default:
            break;
        }
        return findInShape(*document_, role, from);
    }

    NodeRef findInShape(const GraphDocument& document, SelectionModel::Role role, const NodeRef& from) {
        using Role = SelectionModel::Role;
        const std::vector<NodeRef> chain = shapeChainOf(document, from);
        const auto typeOf = [&document](const NodeRef& ref) -> const std::string& { return document.node(ref).typeName(); };
        NodeRef found;
        for (const NodeRef& ref : chain) {
            const std::string& type = typeOf(ref);
            if ((role == Role::Fill && type == fillNodeType) || (role == Role::Stroke && type == strokeNodeType) ||
                (role == Role::LocalTransform && type == transformType)) {
                found = ref;   // the last one is nearest the merge
            }
        }
        if (role == Role::Shape && !chain.empty()) {
            const std::string& type = typeOf(chain.front());
            if (type != fillNodeType && type != strokeNodeType && type != transformType) {
                found = chain.front();
            }
        }
        return found;
    }

    NodeRef shapeOf(const GraphDocument& document, const NodeRef& node) {
        return findInShape(document, SelectionModel::Role::Shape, node);
    }

    int SelectionModel::count(Role role, const NodeRef& from) const {
        if (!known(from)) {
            return 0;
        }
        if (role == Role::Object || role == Role::Layer || role == Role::ObjectXform || role == Role::Shape) {
            return find(role, from).valid() ? 1 : 0;
        }
        int total = 0;
        for (const NodeRef& ref : chainOf(from)) {
            const std::string& type = document_->node(ref).typeName();
            if ((role == Role::Fill && type == fillNodeType) || (role == Role::Stroke && type == strokeNodeType) ||
                (role == Role::LocalTransform && type == transformType)) {
                ++total;
            }
        }
        return total;
    }

}
