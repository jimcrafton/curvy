#include "curvy/document/sketchdocument.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/dimensions.h"
#include "curvy/document/imagechain.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/pathediting.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/scattershapes.h"
#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/document/textnode.h"

#include <jitnodes/geo/topology.h>
#include <jitnodes/graph/editNode.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace curvy {

    using jitnodes::Network;
    using jitnodes::NodeId;

    NodeRef SketchDocument::addLayer(const std::string& name) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        Network& root = network();
        const NodeRef ref(0, objecttree::addObject(root, objecttree::ensureRootMerge(root), layerTag, name));
        commitGraphEdit(before, "Add Layer");
        return ref;
    }

    NodeRef SketchDocument::addGroup(const NodeRef& parent, const std::string& name) {
        ObjectNode* owner = hasNode(parent) ? objecttree::asContainer(node(parent)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a group goes into a layer or another group");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeRef ref(scopeOfSubnet(parent), objecttree::addObject(owner->network(), owner->mergeId(), groupTag, name));
        commitGraphEdit(before, "Add Group");
        return ref;
    }

    std::vector<NodeRef> SketchDocument::childrenOf(const NodeRef& parent) {
        std::vector<NodeRef> children;
        for (const NodeRef& item : itemsOf(parent)) {
            if (objecttree::asContainer(node(item)) != nullptr) {
                children.push_back(item);
            }
        }
        return children;
    }

    std::vector<NodeRef> SketchDocument::itemsOf(const NodeRef& parent) {
        std::vector<NodeRef> children;
        Network* net = nullptr;
        NodeId merge = jitnodes::invalidNodeId;
        std::uint32_t scope = 0;
        if (!parent.valid()) {
            net = &network();
            merge = objecttree::rootMergeOf(*net);
        } else if (hasNode(parent)) {
            if (auto* owner = objecttree::asContainer(node(parent))) {
                net = &owner->network();
                merge = owner->mergeId();
                scope = scopeOfSubnet(parent);
            }
        }
        if (net == nullptr || merge == jitnodes::invalidNodeId) {
            return children;
        }
        for (const NodeId id : objecttree::mergeInputs(*net, merge)) {
            if (id != jitnodes::invalidNodeId && net->hasNode(id)) {
                children.emplace_back(scope, id);
            }
        }
        return children;
    }

    void SketchDocument::reorderChildren(const NodeRef& parent, const std::vector<NodeRef>& order) {
        const std::vector<NodeRef> current = childrenOf(parent);
        std::vector<NodeRef> a = current;
        std::vector<NodeRef> b = order;
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        if (a != b) {
            throw std::runtime_error("the new order is not a permutation of the children");
        }
        // The children take the places children had, in the new order; shapes stay where they are.
        std::vector<NodeRef> items = itemsOf(parent);
        std::size_t next = 0;
        for (NodeRef& item : items) {
            if (objecttree::asContainer(node(item)) != nullptr) {
                item = order[next++];
            }
        }
        setItemOrder(parent, items, parent.valid() ? "Reorder Groups" : "Reorder Layers");
    }

    void SketchDocument::reorderItems(const NodeRef& parent, const std::vector<NodeRef>& order) {
        std::vector<NodeRef> items;
        for (const NodeRef& node : order) {
            const NodeRef item = hasNode(node) ? itemOf(node) : kNoNode;
            items.push_back(item.valid() ? item : node);   // any node of a shape stands for it
        }
        setItemOrder(parent, items, "Reorder");
    }

    void SketchDocument::setItemOrder(const NodeRef& parent, const std::vector<NodeRef>& order, const std::string& description) {
        Network* net = &network();
        NodeId merge = objecttree::rootMergeOf(*net);
        if (parent.valid()) {
            ObjectNode* owner = hasNode(parent) ? objecttree::asContainer(node(parent)) : nullptr;
            if (owner == nullptr) {
                throw std::runtime_error("only a layer or a group holds items to reorder");
            }
            net = &owner->network();
            merge = owner->mergeId();
        }
        const std::vector<NodeRef> current = itemsOf(parent);
        std::vector<NodeRef> a = current;
        std::vector<NodeRef> b = order;
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        if (a != b) {
            throw std::runtime_error("the new order is not a permutation of the items");
        }
        if (current == order) {
            return;
        }
        std::vector<NodeId> ids;
        for (const NodeRef& ref : order) {
            ids.push_back(ref.id);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        objecttree::setMergeInputs(*net, merge, ids);
        commitGraphEdit(before, description);
    }

    NodeRef SketchDocument::moveGroup(const NodeRef& group, const NodeRef& parent, std::size_t index) {
        if (!hasNode(group) || !node(group).hasTag(groupTag)) {
            throw std::runtime_error("only a group can be moved");
        }
        ObjectNode* target = hasNode(parent) ? objecttree::asContainer(node(parent)) : nullptr;
        if (target == nullptr) {
            throw std::runtime_error("a group goes into a layer or another group");
        }
        for (NodeRef up = parent; up.valid(); up = parentOfScope(up.scope)) {
            if (up == group) {
                throw std::runtime_error("a group cannot go into itself");
            }
        }

        std::vector<NodeRef> siblings = childrenOf(parent);
        const auto present = std::find(siblings.begin(), siblings.end(), group);
        if (present != siblings.end()) {
            siblings.erase(present);
            siblings.insert(siblings.begin() + std::ptrdiff_t((std::min)(index, siblings.size())), group);
            reorderChildren(parent, siblings);
            return group;
        }

        const jitnodes::GraphSnapshot before = snapshotGraph();
        splitReferencesToPaths({group}, parent);
        const std::vector<jitnodes::PathLink> links = jitnodes::allPathLinks(network());
        jitnodes::ChainMoves moves;
        jitnodes::NodeChain& moved = moves[jitnodes::nodeChain(networkOf(group.scope), group.id)];
        carryInto({group}, parent, before);   // ED-04: it keeps what it draws (into a group whose transform is G, offset' = G^-1 x offset)
        const std::uint32_t targetScope = scopeOfSubnet(parent);
        Network& from = networkOf(group.scope);
        Network& into = target->network();
        const NodeId pasted = jitnodes::pasteNodes(into, {jitnodes::copyNode(from, group.id)}).front();
        from.removeNode(group.id);
        std::vector<NodeId> order = objecttree::mergeInputs(into, target->mergeId());
        order.insert(order.begin() + std::ptrdiff_t((std::min)(index, order.size())), pasted);
        objecttree::setMergeInputs(into, target->mergeId(), order);
        moved = jitnodes::nodeChain(into, pasted);
        const jitnodes::Relinked relinked = jitnodes::relinkPaths(network(), links, moves);
        if (!relinked.lost.empty()) {
            restoreGraph(before);
            throw std::runtime_error("an expression would break: " + relinked.lost.front());
        }
        reportRewrites(relinked);
        commitGraphEdit(before, "Move Group");
        flushRewrites();
        return NodeRef(targetScope, pasted);
    }

    void SketchDocument::findObjectProblems(const Network& net, std::vector<NodeId>& path) {
        for (const NodeId id : net.nodeIds()) {
            const jitnodes::Node& node = net.node(id);
            if (const auto* object = dynamic_cast<const ObjectNode*>(&node)) {
                const std::string problem = object->validate();
                if (!problem.empty()) {
                    objectProblems_.push_back({NodeRef(scopeOf(path), id), node.name() + ": " + problem});
                }
            }
            if (const Network* child = node.childNetwork()) {
                if (!node.isAssetInstance()) {
                    path.push_back(id);
                    findObjectProblems(*child, path);
                    path.pop_back();
                }
            }
        }
    }

    void SketchDocument::repairObjectProblems() {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const ObjectProblem& problem : objectProblems_) {
            if (hasNode(problem.object)) {
                if (auto* object = dynamic_cast<ObjectNode*>(&node(problem.object))) {
                    object->repair();
                }
            }
        }
        objectProblems_.clear();
        commitGraphEdit(before, "Repair Objects");
    }

    namespace {
        const char* objectWord(const jitnodes::Node& object) {
            return object.hasTag(layerTag) ? "Layer" : "Group";
        }
    }

    bool SketchDocument::objectVisible(const NodeRef& object) const {
        return hasNode(object) && !node(object).bypassed();
    }

    void SketchDocument::setObjectVisible(const NodeRef& object, bool visible) {
        if (!hasNode(object) || objecttree::asContainer(node(object)) == nullptr) {
            throw std::runtime_error("only a layer or a group can be hidden");
        }
        if (objectVisible(object) == visible) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        node(object).setBypassed(!visible);
        commitGraphEdit(before, std::string(visible ? "Show " : "Hide ") + objectWord(node(object)));
    }

    bool SketchDocument::objectLocked(const NodeRef& object) const {
        return hasNode(object) && dynamic_cast<const ObjectNode*>(&node(object)) != nullptr && node(object).getFloat("locked") >= 0.5f;
    }

    NodeRef SketchDocument::itemOf(const NodeRef& ref) {
        if (!ref.valid() || !hasNode(ref) || isArtboard(ref) || isCamera(ref) || isSymbol(ref)) {
            return kNoNode;
        }
        if (dynamic_cast<const ObjectNode*>(&node(ref)) != nullptr) {
            return ref;   // a layer, group or shape object
        }
        for (NodeRef owner = parentOfScope(ref.scope); owner.valid() && hasNode(owner); owner = parentOfScope(owner.scope)) {
            if (objecttree::asShapeObject(node(owner)) != nullptr) {
                return owner;   // a node inside a shape object stands for it
            }
            if (objecttree::asContainer(node(owner)) != nullptr) {
                break;
            }
        }
        if (!shapeOf(*this, ref).valid()) {
            return kNoNode;   // structural nodes, and a chain without a source, are no item
        }
        const std::vector<NodeRef> chain = shapeChainOf(*this, ref);
        return chain.empty() ? kNoNode : chain.back();
    }

    NodeRef SketchDocument::transformItemOf(const NodeRef& ref, TransformMode mode) {
        if (!ref.valid() || !hasNode(ref)) {
            return kNoNode;
        }
        if (mode == TransformMode::Object) {
            if (const NodeRef object = transformObjectOf(*this, ref, mode); object.valid()) {
                return object;
            }
        }
        return itemOf(ref);
    }

    bool SketchDocument::lockedWithin(const NodeRef& item) {
        if (objectLocked(item)) {
            return true;
        }
        for (NodeRef owner = parentOfScope(item.scope); owner.valid() && hasNode(owner); owner = parentOfScope(owner.scope)) {
            if (objectLocked(owner)) {
                return true;
            }
        }
        return false;
    }

    SketchDocument::RemoveResult SketchDocument::removeItems(const std::vector<NodeRef>& nodes) {
        const auto isObject = [this](const NodeRef& ref) { return hasNode(ref) && objecttree::asContainer(node(ref)) != nullptr; };
        std::set<NodeRef> items;
        for (const NodeRef& ref : nodes) {
            const NodeRef item = itemOf(ref);
            if (item.valid()) {
                items.insert(item);
            }
        }
        // An item goes with a layer or group of `items` that is deleted (not locked) and holds it.
        const auto goesWithParent = [this, &items](const NodeRef& item) {
            for (NodeRef owner = parentOfScope(item.scope); owner.valid() && hasNode(owner); owner = parentOfScope(owner.scope)) {
                if (items.count(owner) != 0 && !lockedWithin(owner)) {
                    return true;
                }
            }
            return false;
        };

        RemoveResult result;
        std::vector<NodeRef> removing;
        std::size_t shapes = 0;
        std::size_t groups = 0;
        std::size_t layers = 0;
        for (const NodeRef& item : items) {
            if (goesWithParent(item)) {
                continue;
            }
            if (lockedWithin(item)) {
                ++result.skipped;
                continue;
            }
            if (!isObject(item)) {
                ++shapes;
                if (objecttree::asShapeObject(node(item)) != nullptr) {
                    removing.push_back(item);
                } else {
                    const std::vector<NodeRef> chain = shapeChainOf(*this, item);
                    removing.insert(removing.end(), chain.begin(), chain.end());
                }
                continue;
            }
            if (node(item).hasTag(layerTag)) {
                ++layers;
            } else {
                ++groups;
            }
            removing.push_back(item);
        }
        result.removed = shapes + groups + layers;
        if (result.removed == 0) {
            return result;
        }
        std::string description = "Delete";
        if (result.removed > 1) {
            const char* kind = shapes == result.removed ? " shapes" : groups == result.removed ? " groups" : layers == result.removed ? " layers" : " items";
            description += " " + std::to_string(result.removed) + kind;
        }
        removeGraphNodes(removing, description);
        return result;
    }

    SketchDocument::ArrangeResult SketchDocument::arrangeItems(const std::vector<NodeRef>& nodes, Arrange how) {
        ArrangeResult result;
        // The items to move, by the layer or group whose merge holds them (kNoNode: the document's layers).
        std::map<NodeRef, std::set<NodeRef>> byParent;
        std::set<NodeRef> seen;
        for (const NodeRef& ref : nodes) {
            const NodeRef item = itemOf(ref);
            if (!item.valid() || !seen.insert(item).second) {
                continue;
            }
            if (lockedWithin(item)) {
                ++result.skipped;
                continue;
            }
            byParent[item.scope == 0 ? kNoNode : parentOfScope(item.scope)].insert(item);
        }

        std::vector<std::pair<NodeRef, std::vector<NodeRef>>> orders;
        for (const auto& [parent, moving] : byParent) {
            const std::vector<NodeRef> current = itemsOf(parent);
            std::vector<NodeRef> order = current;
            const auto moves = [&moving](const NodeRef& item) { return moving.count(item) != 0; };
            switch (how) {
            case Arrange::BringToFront:
                std::stable_partition(order.begin(), order.end(), [&moves](const NodeRef& item) { return !moves(item); });
                break;
            case Arrange::SendToBack:
                std::stable_partition(order.begin(), order.end(), moves);
                break;
            case Arrange::BringForward:
                for (std::size_t i = order.size(); i-- > 1;) {
                    if (moves(order[i - 1]) && !moves(order[i])) {
                        std::swap(order[i - 1], order[i]);
                    }
                }
                break;
            case Arrange::SendBackward:
                for (std::size_t i = 1; i < order.size(); ++i) {
                    if (moves(order[i]) && !moves(order[i - 1])) {
                        std::swap(order[i - 1], order[i]);
                    }
                }
                break;
            }
            for (std::size_t i = 0; i < order.size(); ++i) {
                if (moves(order[i]) && current[i] != order[i]) {
                    ++result.moved;
                }
            }
            if (order != current) {
                orders.emplace_back(parent, std::move(order));
            }
        }
        if (orders.empty()) {
            return result;
        }
        const char* description = how == Arrange::BringToFront  ? "Bring to Front"
                                  : how == Arrange::BringForward ? "Bring Forward"
                                  : how == Arrange::SendBackward ? "Send Backward"
                                                                 : "Send to Back";
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const auto& [parent, order] : orders) {
            Network* net = &network();
            NodeId merge = objecttree::rootMergeOf(*net);
            if (parent.valid()) {
                ObjectNode& owner = static_cast<ObjectNode&>(node(parent));
                net = &owner.network();
                merge = owner.mergeId();
            }
            std::vector<NodeId> ids;
            for (const NodeRef& ref : order) {
                ids.push_back(ref.id);
            }
            objecttree::setMergeInputs(*net, merge, ids);
        }
        commitGraphEdit(before, description);
        return result;
    }

    void SketchDocument::setObjectLocked(const NodeRef& object, bool locked) {
        if (!hasNode(object) || objecttree::asContainer(node(object)) == nullptr) {
            throw std::runtime_error("only a layer or a group can be locked");
        }
        if (objectLocked(object) == locked) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        node(object).setFloat("locked", locked ? 1.0f : 0.0f);
        commitGraphEdit(before, std::string(locked ? "Lock " : "Unlock ") + objectWord(node(object)));
    }

    void SketchDocument::buildSampleLayers() {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        Network& root = network();
        const NodeId rootMerge = objecttree::ensureRootMerge(root);
        float shift = 0.0f;
        const auto layer = [&](const char* name, std::initializer_list<const char*> groups) {
            ObjectNode& object = *objecttree::objectAt(root, objecttree::addObject(root, rootMerge, layerTag, name));
            for (const char* group : groups) {
                ObjectNode& child = *objecttree::objectAt(object.network(), objecttree::addObject(object.network(), object.mergeId(), groupTag, group));
                const float hue = shift / 5.0f;
                objecttree::addCircle(child.network(), child.mergeId(), 150.0f + shift * 60.0f, 200.0f + shift * 50.0f, 90.0f,
                                      newui::Color(0.9f - hue * 0.7f, 0.3f + hue * 0.4f, 0.2f + hue * 0.7f, 0.8f));
                shift += 1.0f;
            }
        };
        layer("Layer1", {"Group1", "Group2"});
        layer("Layer2", {"Group3"});
        layer("Layer3", {"GroupA"});
        commitGraphEdit(before, "Add Sample Layers");
    }

    NodeRef SketchDocument::addCircle(const NodeRef& object, float cx, float cy, float radius, const newui::Color& fill) {
        PathLook look;
        look.fill = fill;
        return addShape(object, "circle", {{"count", 96.0f}, {"cx", cx}, {"cy", cy}, {"radius", radius}}, look);
    }

    namespace {

        const char* const objectTransformParams[] = {"tx", "ty", "rot", "sx", "sy", "skew", "px", "py"};

        // An object transform is the subnet's own parameters and offset, so the subnet stands for its transform.
        NodeRef objectXformRef(SketchDocument& document, const NodeRef& object) {
            if (!document.hasNode(object) || !document.node(object).hasObjectTransform()) {
                throw std::runtime_error("an object transform belongs to a layer, a group or another subnet that has one");
            }
            return object;
        }

        // What a change of `from` in `mode` writes to when it is an object transform; kNoNode when it is a local transform node.
        NodeRef transformObjectIn(SketchDocument& document, const NodeRef& from, TransformMode mode) {
            return document.hasNode(from) ? transformObjectOf(document, from, mode) : kNoNode;
        }

    }

    namespace {

        void checkTransformNames(const std::map<std::string, float>& values) {
            for (const auto& entry : values) {
                if (std::find_if(std::begin(objectTransformParams), std::end(objectTransformParams), [&](const char* name) { return entry.first == name; }) ==
                    std::end(objectTransformParams)) {
                    throw std::runtime_error("unknown transform parameter '" + entry.first + "'");
                }
            }
        }

        // What the parameters show now (the animation layers stacked on the base).
        std::map<std::string, float> transformValues(SketchDocument& document, const NodeRef& xform) {
            std::map<std::string, float> values;
            jitnodes::Network& net = document.networkOf(xform.scope);
            for (const char* name : objectTransformParams) {
                values[name] = net.paramValue(xform.id, name);
            }
            return values;
        }

        // The generator of the shape `from` belongs to, which is where a local transform goes after.
        NodeRef shapeGeneratorOf(SketchDocument& document, const NodeRef& from) {
            if (!document.hasNode(from)) {
                throw std::runtime_error("no such node");
            }
            const NodeRef shape = shapeOf(document, from);
            if (!shape.valid()) {
                throw std::runtime_error("the node is not part of a shape (a layer or group has its own transform)");
            }
            return shape;
        }

        NodeRef findLocalTransform(SketchDocument& document, const NodeRef& shape) {
            return findInShape(document, SelectionModel::Role::LocalTransform, shape);
        }

        // "<shape>_xform", then "<shape>_xform2" and on: the first that is free in `network`.
        std::string shapeTransformName(const jitnodes::Network& network, const std::string& shape) {
            const std::string base = shape + "_xform";
            std::string name = base;
            for (int n = 2; network.findNode(name) != jitnodes::invalidNodeId; ++n) {
                name = base + std::to_string(n);
            }
            return name;
        }

        // Puts a new node of `type` after `after`, taking over what `after` fed; the caller records the undo step.
        NodeRef insertNodeAfter(SketchDocument& document, const NodeRef& after, const char* type, const std::string& name) {
            jitnodes::Network& network = document.networkOf(after.scope);
            const std::vector<NodeId> consumers = network.consumersOf(after.id);   // a copy: the wiring changes below
            const NodeId made = network.addNode(type, network.uniqueName(name));
            for (const NodeId consumer : consumers) {
                for (int input = 0; input < int(network.node(consumer).inputCount()); ++input) {
                    if (network.inputOf(consumer, input) == after.id) {
                        network.connect(made, consumer, input);
                    }
                }
            }
            network.connect(after.id, made, 0);
            if (network.displayNode() == after.id) {
                network.setDisplayNode(made);   // the end of a shape object's chain
            }
            return NodeRef(after.scope, made);
        }

        bool isIdentityTransform(const jitnodes::Node& xform) {
            return xform.getFloat("tx") == 0.0f && xform.getFloat("ty") == 0.0f && xform.getFloat("rot") == 0.0f && xform.getFloat("skew") == 0.0f &&
                   xform.getFloat("sx") == 1.0f && xform.getFloat("sy") == 1.0f && xform.getFloat("px") == 0.0f && xform.getFloat("py") == 0.0f;
        }

        // The centre of what a transform holds, in the space its pivot is in: the cooked output of the object's own transform node (or of the
        // shape's chain), which is in the network the owner sits in. Only that node is cooked, not the artwork, so the cost does not grow with
        // the document. Callers use it while the transform is an identity, where its output is its input.
        std::optional<std::pair<float, float>> pivotCentre(SketchDocument& document, const NodeRef& owner, bool isObject) {
            NodeRef drawn;
            if (isObject) {
                drawn = objectXformRef(document, owner);
            } else {
                const std::vector<NodeRef> chain = shapeChainOf(document, owner);
                if (!chain.empty()) {
                    drawn = chain.back();
                }
            }
            if (!drawn.valid() || !document.hasNode(drawn)) {
                return std::nullopt;
            }
            jitnodes::GeometryHandle geometry;
            try {
                jitnodes::Network& net = document.networkOf(drawn.scope);
                if (net.time() != document.network().time()) {
                    net.setTime(document.network().time());
                }
                geometry = document.cook(drawn);
            } catch (const std::exception&) {
                return std::nullopt;
            }
            if (geometry == nullptr) {
                return std::nullopt;
            }
            bool any = false;
            BLBox box;
            const ShapeGeometry shapeGeometry(*geometry);
            for (const jitnodes::ShapeRange& shape : geometry->shapes()) {
                const BLPath path = shapeGeometry.outline(shape, 0.0, 0.0, 1.0);
                BLBox one;
                if (path.is_empty() || path.get_bounding_box(&one) != BL_SUCCESS) {
                    continue;
                }
                if (!any) {
                    box = one;
                    any = true;
                } else {
                    box.x0 = (std::min)(box.x0, one.x0);
                    box.y0 = (std::min)(box.y0, one.y0);
                    box.x1 = (std::max)(box.x1, one.x1);
                    box.y1 = (std::max)(box.y1, one.y1);
                }
            }
            if (!any) {
                return std::nullopt;
            }
            double x = (box.x0 + box.x1) * 0.5, y = (box.y0 + box.y1) * 0.5;
            // The pivot is applied before the owner's own transform offset.
            const NodeRef own = isObject ? drawn : findLocalTransform(document, owner);
            if (own.valid() && document.hasNode(own)) {
                std::tie(x, y) = document.node(own).transformOffset().inverse().apply(x, y);
            }
            return std::make_pair(float(x), float(y));
        }

        // A new transform node on the wire the target names (only that wire: other readers of `after` keep reading it), or after the
        // display node, which it then replaces.
        NodeRef makeLocalTransform(SketchDocument& document, const TransformTarget& target) {
            jitnodes::Network& network = document.networkOf(target.after.scope);
            const NodeRef item = document.itemOf(target.after);
            const std::string shape = item.valid() && document.hasNode(item) ? document.node(item).name() : std::string("shape");
            const NodeId made = network.addNode("transform", shapeTransformName(network, shape));
            if (target.before.valid()) {
                for (int input = 0; input < int(network.node(target.before.id).inputCount()); ++input) {
                    if (network.inputOf(target.before.id, input) == target.after.id) {
                        network.connect(made, target.before.id, input);
                    }
                }
            } else if (network.displayNode() == target.after.id) {
                network.setDisplayNode(made);
            }
            network.connect(target.after.id, made, 0);
            return NodeRef(target.after.scope, made);
        }

        NodeRef insertLocalTransform(SketchDocument& document, const TransformTarget& target) {
            const NodeRef made = makeLocalTransform(document, target);
            const NodeRef shape = shapeOf(document, target.after);
            if (const auto centre = shape.valid() ? pivotCentre(document, shape, false) : std::nullopt) {
                document.node(made).setFloat("px", centre->first);
                document.node(made).setFloat("py", centre->second);
            }
            return made;
        }

        NodeRef findLook(SketchDocument& document, const NodeRef& shape, SketchDocument::LookKind kind) {
            return findInShape(document, kind == SketchDocument::LookKind::Fill ? SelectionModel::Role::Fill : SelectionModel::Role::Stroke, shape);
        }

        void checkLookNames(SketchDocument::LookKind kind, const std::map<std::string, float>& values) {
            const char* extra = kind == SketchDocument::LookKind::Fill ? "evenOdd" : "width";
            for (const auto& entry : values) {
                const std::string& name = entry.first;
                if (name != "visible" && name != "r" && name != "g" && name != "b" && name != "alpha" && name != "opacity" && name != "intensity" &&
                    name != extra) {
                    throw std::runtime_error("unknown " + std::string(kind == SketchDocument::LookKind::Fill ? "fill" : "stroke") + " parameter '" + name + "'");
                }
            }
        }

        // A fill goes after the shape's local transform (or the generator), a stroke after the fill (or what a fill would follow).
        NodeRef insertLook(SketchDocument& document, const NodeRef& shape, SketchDocument::LookKind kind) {
            NodeRef anchor = findLocalTransform(document, shape);
            if (!anchor.valid()) {
                anchor = shape;
            }
            if (kind == SketchDocument::LookKind::Stroke) {
                if (const NodeRef fill = findLook(document, shape, SketchDocument::LookKind::Fill); fill.valid()) {
                    anchor = fill;
                }
            }
            return kind == SketchDocument::LookKind::Fill ? insertNodeAfter(document, anchor, fillNodeType, "fill")
                                                          : insertNodeAfter(document, anchor, strokeNodeType, "stroke");
        }

    }

    std::map<std::string, float> SketchDocument::objectTransform(const NodeRef& object) {
        return transformValues(*this, objectXformRef(*this, object));
    }

    void SketchDocument::setObjectTransform(const NodeRef& object, const std::map<std::string, float>& values) {
        checkTransformNames(values);
        const NodeRef xform = objectXformRef(*this, object);
        std::map<std::string, float> changes = values;
        if (isIdentityTransform(node(xform)) && changes.count("px") == 0 && changes.count("py") == 0) {
            if (const auto centre = pivotCentre(*this, object, true)) {
                changes["px"] = centre->first;
                changes["py"] = centre->second;
            }
        }
        setGraphFloats(xform, changes, "Transform Object");
    }

    const std::vector<std::string>& SketchDocument::keyedTransformParams() {
        static const std::vector<std::string> names{"tx", "ty", "rot", "sx", "sy", "skew"};
        return names;
    }

    namespace {
        // The transform a key of `node` goes on: an object's own, or the local transform of the shape it is part of (made when `make` and
        // the shape has none). Invalid for anything else.
        NodeRef transformToKey(SketchDocument& document, const NodeRef& node, bool make, TransformMode mode) {
            if (!document.hasNode(node)) {
                return NodeRef();
            }
            if (const NodeRef object = transformObjectIn(document, node, mode); object.valid()) {
                return object;
            }
            if (mode == TransformMode::Object) {
                return NodeRef();   // in no object
            }
            try {
                return make ? document.ensureLocalTransformLive(node) : document.localTransformOf(node);
            } catch (const std::runtime_error&) {
                return NodeRef();   // not part of a shape
            }
        }
    }

    NodeRef SketchDocument::itemTransform(const NodeRef& item, TransformMode mode) {
        return transformToKey(*this, item, false, mode);
    }

    std::string SketchDocument::defaultNodeName(std::uint32_t scope, const std::string& type) const {
        if (type != "transform" || scope == 0) {
            return {};
        }
        const NodeRef owner = parentOfScope(scope);
        const jitnodes::Network* inside = findNetwork(scope);
        if (!owner.valid() || inside == nullptr || !hasNode(owner) || !node(owner).hasTag(shapeTag)) {
            return {};
        }
        return shapeTransformName(*inside, node(owner).name());
    }

    std::size_t SketchDocument::keyTransforms(const std::vector<NodeRef>& nodes, TransformMode mode) {
        requireUnlocked();
        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::vector<NodeRef> done;
        std::size_t keyed = 0;
        try {
            for (const NodeRef& node : nodes) {
                const NodeRef xform = isCamera(node) ? node : transformToKey(*this, node, true, mode);
                if (!xform.valid() || std::find(done.begin(), done.end(), xform) != done.end()) {
                    continue;
                }
                done.push_back(xform);
                std::vector<ParamRef> params;
                for (const std::string& name : isCamera(xform) ? cameras::framingParams() : keyedTransformParams()) {
                    params.emplace_back(xform, name);
                }
                if (keyGraphParamsLive(params) > 0) {
                    ++keyed;
                }
            }
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        if (!done.empty()) {
            commitGraphEdit(before, "Key Transform");   // also when only a local transform was added: it is part of the step
        }
        return keyed;
    }

    std::size_t SketchDocument::unkeyTransforms(const std::vector<NodeRef>& nodes, TransformMode mode) {
        requireUnlocked();
        std::vector<ParamRef> params;
        std::vector<NodeRef> done;
        for (const NodeRef& node : nodes) {
            const NodeRef xform = isCamera(node) ? node : transformToKey(*this, node, false, mode);
            if (!xform.valid() || std::find(done.begin(), done.end(), xform) != done.end()) {
                continue;
            }
            done.push_back(xform);
        }
        std::size_t unkeyed = 0;
        for (const NodeRef& xform : done) {
            bool any = false;
            for (const std::string& name : isCamera(xform) ? cameras::framingParams() : keyedTransformParams()) {
                any = any || hasKeyAtTime(xform, name);
                params.emplace_back(xform, name);
            }
            if (any) {
                ++unkeyed;
            }
        }
        removeGraphKeys(params, "Remove Transform Key");
        return unkeyed;
    }

    std::optional<std::pair<float, float>> SketchDocument::defaultPivot(const NodeRef& from, TransformMode mode) {
        const NodeRef object = transformObjectIn(*this, from, mode);
        try {
            return object.valid() ? pivotCentre(*this, object, true) : pivotCentre(*this, shapeGeneratorOf(*this, from), false);
        } catch (const std::runtime_error&) {
            return std::nullopt;   // a selected node that is part of no shape (a fill whose input was unwired): the canvas paints this, so it must not throw
        }
    }

    bool SketchDocument::centrePivotIfIdentity(const NodeRef& from, TransformMode mode) {
        const NodeRef object = transformObjectIn(*this, from, mode);
        const bool isObject = object.valid();
        const NodeRef owner = isObject ? object : shapeGeneratorOf(*this, from);
        const NodeRef xform = isObject ? object : findLocalTransform(*this, owner);
        if (!xform.valid() || !isIdentityTransform(node(xform))) {
            return false;
        }
        const auto centre = pivotCentre(*this, owner, isObject);
        if (!centre) {
            return false;
        }
        node(xform).setFloat("px", centre->first);
        node(xform).setFloat("py", centre->second);
        return true;
    }

    NodeRef SketchDocument::localTransformOf(const NodeRef& from) {
        return findLocalTransform(*this, shapeGeneratorOf(*this, from));
    }

    NodeRef SketchDocument::addLocalTransform(const NodeRef& from) {
        shapeGeneratorOf(*this, from);   // throws for a node that is part of no shape
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeRef made = ensureLocalTransformLive(from);
        commitGraphEdit(before, "Add Local Transform");
        return made;
    }

    NodeRef SketchDocument::ensureLocalTransformLive(const NodeRef& from) {
        shapeGeneratorOf(*this, from);
        return transformTargetLive(from, TransformMode::Local);
    }

    NodeRef SketchDocument::transformTargetLive(const NodeRef& picked, TransformMode mode) {
        const TransformTarget target = resolveTransformTarget(*this, picked, mode);
        switch (target.kind) {
        case TransformTarget::Kind::Refused:
            throw std::runtime_error(target.message);
        case TransformTarget::Kind::MakeLocal:
            return insertLocalTransform(*this, target);
        default:
            return target.transform;
        }
    }

    std::map<std::string, float> SketchDocument::shapeTransform(const NodeRef& from) {
        const NodeRef local = localTransformOf(from);
        if (local.valid()) {
            return transformValues(*this, local);
        }
        return {{"tx", 0.0f}, {"ty", 0.0f}, {"rot", 0.0f}, {"sx", 1.0f}, {"sy", 1.0f}, {"skew", 0.0f}, {"px", 0.0f}, {"py", 0.0f}};
    }

    std::optional<std::map<std::string, float>> SketchDocument::shapeLook(const NodeRef& from, LookKind kind) {
        const NodeRef look = findLook(*this, shapeGeneratorOf(*this, from), kind);
        if (!look.valid()) {
            return std::nullopt;
        }
        const jitnodes::Node& lookNode = node(look);
        std::map<std::string, float> values;
        for (const char* name : {"visible", "r", "g", "b", "alpha", "opacity", "intensity", kind == LookKind::Fill ? "evenOdd" : "width"}) {
            values[name] = lookNode.getFloat(name);
        }
        return values;
    }

    void SketchDocument::setShapeLook(const NodeRef& from, LookKind kind, const std::map<std::string, float>& values) {
        checkLookNames(kind, values);
        const NodeRef shape = shapeGeneratorOf(*this, from);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        NodeRef look = findLook(*this, shape, kind);
        if (!look.valid()) {
            look = insertLook(*this, shape, kind);
        }
        for (const auto& [name, value] : values) {
            node(look).setFloat(name, value);
        }
        if (values.count("r") != 0) {
            node(look).setFloat("paint", 0.0f);
        }
        commitGraphEdit(before, kind == LookKind::Fill ? "Change Fill" : "Change Stroke");
    }

    std::optional<newui::Color> SketchDocument::shapeColor(const NodeRef& from, LookKind kind) {
        const NodeRef look = findLook(*this, shapeGeneratorOf(*this, from), kind);
        if (!look.valid()) {
            return std::nullopt;
        }
        Network& net = networkOf(look.scope);   // the value at the current time: a keyed or driven colour has no fixed one
        const auto value = [&net, &look](const char* name) { return net.paramValue(look.id, name); };
        if (value("visible") < 0.5f) {
            return std::nullopt;
        }
        return newui::Color(value("r"), value("g"), value("b"), value("alpha"));
    }

    std::vector<NodeRef> SketchDocument::shapesAmong(const std::vector<NodeRef>& nodes) {
        std::vector<NodeRef> shapes;
        std::vector<NodeRef> pending(nodes.rbegin(), nodes.rend());
        std::vector<NodeRef> visited;
        while (!pending.empty()) {
            const NodeRef from = pending.back();
            pending.pop_back();
            if (!hasNode(from)) {
                continue;
            }
            if (objecttree::asContainer(node(from)) != nullptr) {
                if (std::find(visited.begin(), visited.end(), from) != visited.end()) {
                    continue;
                }
                visited.push_back(from);
                const std::vector<NodeRef> items = itemsOf(from);
                pending.insert(pending.end(), items.rbegin(), items.rend());
                continue;
            }
            const NodeRef shape = shapeOf(*this, from);
            if (shape.valid() && std::find(shapes.begin(), shapes.end(), shape) == shapes.end()) {
                shapes.push_back(shape);
            }
        }
        return shapes;
    }

    namespace {

        void writeShapeColor(SketchDocument& document, const NodeRef& shape, SketchDocument::LookKind kind, const std::optional<newui::Color>& color) {
            NodeRef look = findLook(document, shape, kind);
            if (!color) {
                if (look.valid()) {
                    document.writeGraphFloat(look, "visible", 0.0f);
                }
                return;
            }
            if (!look.valid()) {
                look = insertLook(document, shape, kind);
            }
            for (const auto& [param, value] : std::map<std::string, float>{{"visible", 1.0f}, {"r", color->r}, {"g", color->g}, {"b", color->b}, {"alpha", color->a}}) {
                const std::string why = document.refuseGraphFloat(look, param, value);
                if (!why.empty()) {
                    document.refuseLayerWrite(why);
                }
            }
            swatchlinks::untie(document.node(look), "color");   // as the Node panel does for a colour set by hand
            swatchlinks::untie(document.node(look), swatchlinks::paintGroup);
            document.writeGraphFloat(look, "visible", 1.0f);
            document.writeGraphFloat(look, "r", color->r);
            document.writeGraphFloat(look, "g", color->g);
            document.writeGraphFloat(look, "b", color->b);
            document.writeGraphFloat(look, "alpha", color->a);
            Gradient solid;
            solid.kind = Gradient::Kind::Solid;
            document.writeGradient(look, solid);
        }

    }

    bool SketchDocument::setShapesColorLive(const std::vector<NodeRef>& shapes, LookKind kind, const std::optional<newui::Color>& color) {
        bool written = true;
        for (const NodeRef& shape : shapes) {
            if (hasNode(shape)) {
                try {
                    writeShapeColor(*this, shapeGeneratorOf(*this, shape), kind, color);
                } catch (const LayerRefusal&) {
                    written = false;
                }
            }
        }
        graphChanged();
        return written;
    }

    bool SketchDocument::setScrubValueLive(const ScrubEntry& entry, double value, const newui::HSVColor& start) {
        try {
            writeScrubValue(*this, entry, value, start);
        } catch (const LayerRefusal&) {
            return false;
        }
        graphChanged();
        return true;
    }

    void SketchDocument::setScrubValue(const ScrubEntry& entry, double value) {
        const newui::HSVColor start = entry.isColor() ? scrubColor(*this, entry).toHSV() : newui::HSVColor();
        const jitnodes::GraphSnapshot before = snapshotGraph();
        writeScrubValue(*this, entry, entry.fit(value, false), start);
        commitGraphEdit(before, "Scrub " + entry.label);
    }

    void SketchDocument::setShapesColor(const std::vector<NodeRef>& shapes, LookKind kind, const std::optional<newui::Color>& color) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            for (const NodeRef& shape : shapes) {
                if (hasNode(shape)) {
                    writeShapeColor(*this, shapeGeneratorOf(*this, shape), kind, color);
                }
            }
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, kind == LookKind::Fill ? "Change Fill" : "Change Stroke");
    }

    NodeRef SketchDocument::lookNodeOf(const NodeRef& from, LookKind kind) {
        return findLook(*this, shapeGeneratorOf(*this, from), kind);
    }

    std::optional<Gradient> SketchDocument::shapeGradient(const NodeRef& from, LookKind kind) {
        const NodeRef look = findLook(*this, shapeGeneratorOf(*this, from), kind);
        if (!look.valid() || !shapeColor(from, kind)) {
            return std::nullopt;
        }
        Network& net = networkOf(look.scope);
        const auto& paint = dynamic_cast<const AppearanceNode&>(net.node(look.id));
        for (const std::string& name : AppearanceNode::gradientParams()) {
            if (paint.hasFloat(name)) {
                net.paramValue(look.id, name);   // getFloat holds the value of the last evaluation
            }
        }
        net.paramValue(look.id, "paint");
        return paint.hasGradient() ? std::optional<Gradient>(paint.gradientAt(network().time())) : std::nullopt;
    }

    namespace {

        void writeShapeGradient(SketchDocument& document, const NodeRef& shape, SketchDocument::LookKind kind, const std::optional<Gradient>& gradient) {
            NodeRef look = findLook(document, shape, kind);
            if (!look.valid()) {
                if (!gradient) {
                    return;
                }
                look = insertLook(document, shape, kind);
            }
            Gradient solid;
            solid.kind = Gradient::Kind::Solid;
            const Gradient wanted = gradient.value_or(solid);
            const std::optional<Gradient> own = document.shapeGradient(shape, kind);
            if (!own || wanted.kind != own->kind || wanted.stops != own->stops || wanted.function != own->function || wanted.numbers != own->numbers || wanted.spread != own->spread || wanted.blend != own->blend) {
                swatchlinks::untie(document.node(look), swatchlinks::paintGroup);
            }
            document.writeGradient(look, wanted);
            if (gradient && gradient->kind != Gradient::Kind::Solid && document.networkOf(look.scope).paramValue(look.id, "visible") < 0.5f) {
                document.writeGraphFloat(look, "visible", 1.0f);
            }
        }

    }

    bool SketchDocument::setShapeGradientsLive(const ShapeGradients& gradients, LookKind kind) {
        bool written = true;
        for (const auto& [shape, gradient] : gradients) {
            if (hasNode(shape)) {
                try {
                    writeShapeGradient(*this, shapeGeneratorOf(*this, shape), kind, gradient);
                } catch (const LayerRefusal&) {
                    written = false;
                }
            }
        }
        graphChanged();
        return written;
    }

    void SketchDocument::applyGradientSwatch(const std::vector<NodeRef>& shapes, LookKind kind, const Swatch& swatch) {
        if (!swatch.gradient) {
            throw std::runtime_error("the swatch has no gradient");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            for (const NodeRef& from : shapes) {
                const NodeRef shape = shapeGeneratorOf(*this, from);
                writeShapeGradient(*this, shape, kind, swatch.appliedTo(shapeGradient(shape, kind)));
                jitnodes::Node& look = node(findLook(*this, shape, kind));
                swatchlinks::untie(look, swatchlinks::paintGroup);
                if (swatch.link != 0) {
                    look.addTag(swatchlinks::tag(swatch.link, swatchlinks::paintGroup));
                }
            }
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, "Use Gradient Swatch");
    }

    void SketchDocument::setShapeGradient(const NodeRef& from, LookKind kind, const std::optional<Gradient>& gradient) {
        const NodeRef shape = shapeGeneratorOf(*this, from);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            writeShapeGradient(*this, shape, kind, gradient);
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, kind == LookKind::Fill ? "Change Fill" : "Change Stroke");
    }

    void SketchDocument::swapShapesColors(const std::vector<NodeRef>& shapes) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        try {
            for (const NodeRef& shape : shapes) {
                if (!hasNode(shape)) {
                    continue;
                }
                const NodeRef generator = shapeGeneratorOf(*this, shape);
                const std::optional<newui::Color> fill = shapeColor(generator, LookKind::Fill);
                const std::optional<newui::Color> stroke = shapeColor(generator, LookKind::Stroke);
                const std::optional<Gradient> fillGradient = shapeGradient(generator, LookKind::Fill), strokeGradient = shapeGradient(generator, LookKind::Stroke);
                writeShapeColor(*this, generator, LookKind::Fill, stroke);
                writeShapeColor(*this, generator, LookKind::Stroke, fill);
                if (strokeGradient) {
                    writeGradient(findLook(*this, generator, LookKind::Fill), *strokeGradient);
                }
                if (fillGradient) {
                    writeGradient(findLook(*this, generator, LookKind::Stroke), *fillGradient);
                }
            }
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        commitGraphEdit(before, "Swap Fill and Stroke");
    }

    namespace {
        // "<name>_copy", then "<name>_copy2", ...: the first free in `network`, from the name without any "_copy<n>" of its own. A name may
        // hold characters a rename refuses ("Freehand Path"): those become underscores.
        std::string copyName(const Network& network, const std::string& name) {
            std::string base;
            for (const char c : name) {
                base += std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' ? c : '_';
            }
            if (base.empty() || std::isdigit(static_cast<unsigned char>(base.front())) != 0) {
                base.insert(base.begin(), '_');
            }
            const std::size_t at = base.rfind("_copy");
            if (at != std::string::npos && at > 0 &&
                std::all_of(base.begin() + std::ptrdiff_t(at + 5), base.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; })) {
                base.erase(at);
            }
            for (std::size_t n = 1;; ++n) {
                const std::string candidate = base + "_copy" + (n == 1 ? std::string() : std::to_string(n));
                if (network.findNode(candidate) == jitnodes::invalidNodeId) {
                    return candidate;
                }
            }
        }
    }

    std::set<NodeRef> SketchDocument::topItems(const std::vector<NodeRef>& nodes, bool unlessLocked) {
        std::set<NodeRef> items;
        for (const NodeRef& ref : nodes) {
            const NodeRef item = itemOf(ref);
            if (item.valid()) {
                items.insert(item);
            }
        }
        std::set<NodeRef> top;
        for (const NodeRef& item : items) {
            bool inside = false;
            for (NodeRef owner = parentOfScope(item.scope); owner.valid() && hasNode(owner); owner = parentOfScope(owner.scope)) {
                if (items.count(owner) != 0 && !(unlessLocked && lockedWithin(owner))) {
                    inside = true;
                }
            }
            if (!inside) {
                top.insert(item);
            }
        }
        return top;
    }

    SketchDocument::DuplicateResult SketchDocument::duplicateItems(const std::vector<NodeRef>& nodes, float dx, float dy) {
        const auto isObject = [this](const NodeRef& ref) { return hasNode(ref) && dynamic_cast<const ObjectNode*>(&node(ref)) != nullptr; };
        DuplicateResult result;
        // The items to copy, by the layer or group whose merge holds them (kNoNode: the document's layers).
        std::map<NodeRef, std::set<NodeRef>> byParent;
        for (const NodeRef& item : topItems(nodes, true)) {
            // The graph view's copy refuses layers and groups; here they are what is copied, so only a shape's nodes are asked.
            const std::vector<NodeRef> parts = isObject(item) ? std::vector<NodeRef>() : shapeChainOf(*this, item);
            const bool refused = std::any_of(parts.begin(), parts.end(), [this](const NodeRef& part) { return !refuseGraphCopy(part).empty(); });
            if (lockedWithin(item) || refused) {
                ++result.skipped;
                continue;
            }
            byParent[item.scope == 0 ? kNoNode : parentOfScope(item.scope)].insert(item);
        }
        if (byParent.empty()) {
            return result;
        }

        std::size_t shapes = 0;
        std::size_t groups = 0;
        std::size_t layers = 0;
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::ChainMoves moves;
        std::vector<jitnodes::PathLink> links;   // of the copies, read from where their originals are
        for (const auto& [parent, copying] : byParent) {
            Network* net = &network();
            NodeId merge = objecttree::rootMergeOf(*net);
            if (parent.valid()) {
                ObjectNode& owner = static_cast<ObjectNode&>(node(parent));
                net = &owner.network();
                merge = owner.mergeId();
            }
            const std::uint32_t scope = parent.valid() ? scopeOfSubnet(parent) : 0;
            std::vector<NodeId> order;
            std::map<std::string, std::string> renames;
            std::vector<NodeId> copiedIds;
            for (const NodeRef& item : itemsOf(parent)) {
                order.push_back(item.id);
                if (copying.count(item) == 0) {
                    continue;
                }
                const bool object = isObject(item);
                std::vector<jitnodes::NodeClip> clips;
                std::vector<jitnodes::NodeChain> sources;
                for (const NodeRef& part : object ? std::vector<NodeRef>{item} : shapeChainOf(*this, item)) {
                    clips.push_back(jitnodes::copyNode(*net, part.id));
                    sources.push_back(jitnodes::nodeChain(*net, part.id));
                }
                const std::vector<NodeId> added = jitnodes::pasteNodes(*net, clips);
                for (const NodeId id : added) {
                    jitnodes::Node& copy = net->node(id);
                    if (copy.hasPosition()) {
                        copy.setPosition(copy.posX() + 30.0f, copy.posY() + 30.0f);
                    }
                }
                // The copy's first node is what names it (a shape's generator, the object itself); its last goes into the merge.
                const NodeRef named(scope, added.front());
                net->renameNode(named.id, copyName(*net, node(object ? item : shapeOf(*this, item)).name()));
                renames[node(object ? item : shapeOf(*this, item)).name()] = net->node(named.id).name();
                for (std::size_t i = 0; i < added.size(); ++i) {
                    const std::vector<jitnodes::PathLink> found = jitnodes::pathLinksOf(*net, added[i], sources[i]);
                    links.insert(links.end(), found.begin(), found.end());
                    moves[sources[i]] = jitnodes::nodeChain(*net, added[i]);
                }
                copiedIds.insert(copiedIds.end(), added.begin(), added.end());
                order.push_back(added.back());
                result.copies.push_back(named);
                if (!object || objecttree::asShapeObject(node(item)) != nullptr) {
                    ++shapes;
                } else if (node(item).hasTag(layerTag)) {
                    ++layers;
                } else {
                    ++groups;
                }
            }
            objecttree::setMergeInputs(*net, merge, order);
            // Expressions and parameter paths between items duplicated together read the copies.
            for (const NodeId id : copiedIds) {
                net->rewriteReferences(id, renames);
            }
        }
        // After the merges are set: a shape's new local transform takes the generator's place in what consumes it.
        try {
            // Paths between items of different layers or groups, copied together.
            links.erase(std::remove_if(links.begin(), links.end(), [&](const jitnodes::PathLink& link) {
                return link.target.empty() || jitnodes::findChain(network(), jitnodes::movedChain(link.target, moves)).first == nullptr;
            }), links.end());
            jitnodes::relinkPaths(network(), links, moves);
            moveCopiesBy(result.copies, dx, dy);
        } catch (...) {
            restoreGraph(before);
            throw;
        }
        const std::size_t count = result.copies.size();
        std::string description = "Duplicate";
        if (count > 1) {
            const char* kind = shapes == count ? " shapes" : groups == count ? " groups" : layers == count ? " layers" : " items";
            description += " " + std::to_string(count) + kind;
        }
        commitGraphEdit(before, description);
        return result;
    }

    void SketchDocument::setShapeTransform(const NodeRef& from, const std::map<std::string, float>& values) {
        checkTransformNames(values);
        shapeGeneratorOf(*this, from);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeRef local = ensureLocalTransformLive(from);
        for (const auto& [name, value] : values) {
            node(local).setFloat(name, value);
        }
        commitGraphEdit(before, "Transform Shape");
    }

    namespace {

        const char* const pathGeometryType = "geometry";
        const char* const pathGeometryParam = "geometry";

        void checkPathPrimitive(std::size_t count, bool closed, bool cubic) {
            if (cubic && jitnodes::cubicSegments({0, std::uint32_t(count), closed, jitnodes::PrimKind::cubic}) == 0) {
                throw std::runtime_error(closed ? "a closed curve needs 3n points (anchor, out handle, in handle per segment)"
                                                : "an open curve needs 3n+1 points (anchor, out handle, in handle, anchor ...)");
            }
            if (!cubic && count < 2) {
                throw std::runtime_error("a path needs at least two points");
            }
        }

        // The point attribute `w` exists only when some point is not 1, so a path without pen pressure stays as light as before.
        void writeWidths(jitnodes::Geometry& geometry, const std::vector<SketchDocument::PathPoint>& points) {
            const bool any = std::any_of(points.begin(), points.end(), [](const SketchDocument::PathPoint& p) { return p.w != 1.0f; });
            if (!any) {
                geometry.removeAttrib(jitnodes::AttribClass::point, "w");
                return;
            }
            float* w = geometry.pointAttrib("w").data();
            for (std::size_t i = 0; i < points.size(); ++i) {
                w[i] = points[i].w;
            }
        }

        jitnodes::GeometryHandle makePathGeometry(const std::vector<SketchDocument::PathPoint>& points, std::vector<jitnodes::Primitive> prims, const std::string& key) {
            auto geometry = std::make_shared<jitnodes::Geometry>();
            geometry->resizePoints(points.size());
            float* x = geometry->x();
            float* y = geometry->y();
            for (std::size_t i = 0; i < points.size(); ++i) {
                x[i] = points[i].x;
                y[i] = points[i].y;
            }
            writeWidths(*geometry, points);
            for (const jitnodes::Primitive& prim : prims) {
                geometry->addShapePrimitive(prim, key);
            }
            return geometry;
        }

        const jitnodes::Geometry& pathGeometryOf(const jitnodes::Node& node) {
            if (node.typeName() != pathGeometryType) {
                throw std::runtime_error("not a path node (a 'geometry' node holds the points)");
            }
            const jitnodes::GeometryHandle& handle = node.geometryParam(pathGeometryParam);
            if (!handle) {
                throw std::runtime_error("the path node holds no geometry");
            }
            return *handle;
        }

        // The one primitive a closed/open or point-count change applies to.
        const jitnodes::Primitive& onlyPrimitive(const jitnodes::Geometry& geometry) {
            if (geometry.primitiveCount() != 1) {
                throw std::runtime_error("this path has several subpaths; only a change that keeps its point count is possible");
            }
            return geometry.primitives().front();
        }

        // For a change that lays the points out anew.
        const jitnodes::Primitive& ownPrimitive(const jitnodes::Geometry& geometry) {
            const jitnodes::Primitive& prim = onlyPrimitive(geometry);
            if (prim.indexed) {
                throw std::runtime_error("this path names its points (it is indexed); only a change that keeps its point count is possible");
            }
            return prim;
        }

    }

    NodeId SketchDocument::appendLook(Network& net, NodeId from, const PathLook& look) {
        NodeId last = from;
        if (!look.inputAsset.empty()) {
            const NodeId instance = net.addNode(look.inputAsset, net.uniqueName("input"));
            net.connect(last, instance);
            last = instance;
        }
        if (look.calligraphy) {
            const NodeId nib = net.addNode("calligraphy", net.uniqueName("calligraphy"));
            net.node(nib).setFloat("width", look.nibWidth);
            net.node(nib).setFloat("angle", look.nibAngle);
            net.node(nib).setFloat("roundness", look.nibRoundness);
            net.connect(last, nib);
            last = nib;
        }
        if (look.scatter) {
            const NodeId art = net.addNode(pathGeometryType, net.uniqueName("artwork"));
            net.node(art).setGeometryParam(pathGeometryParam, scattershapes::geometry(look.scatterShape));
            const NodeId scatter = net.addNode("strokeScatter", net.uniqueName("scatter"));
            jitnodes::Node& scatterNode = net.node(scatter);
            scatterNode.setFloat("size", look.scatterSize);
            scatterNode.setFloat("spacing", look.scatterSpacing);
            scatterNode.setFloat("scatter", look.scatterStray);
            scatterNode.setFloat("sizeVariation", look.scatterSizeVariation);
            scatterNode.setFloat("rotation", look.scatterRotation);
            scatterNode.setFloat("followPath", look.scatterFollowPath ? 1.0f : 0.0f);
            net.connect(last, scatter, 0);
            net.connect(art, scatter, 1);
            last = scatter;
        }
        const auto appearance = [&](const char* type, const newui::Color& color, const std::optional<Gradient>& gradient) {
            const NodeId id = net.addNode(type, net.uniqueName(type == std::string(fillNodeType) ? "fill" : "stroke"));
            jitnodes::Node& appearanceNode = net.node(id);
            appearanceNode.setFloat("r", color.r);
            appearanceNode.setFloat("g", color.g);
            appearanceNode.setFloat("b", color.b);
            appearanceNode.setFloat("alpha", gradient ? 1.0f : color.a);
            if (gradient) {
                appearanceNode.setFloat("opacity", color.a);
                static_cast<AppearanceNode&>(appearanceNode).setGradient(*gradient);
            }
            net.connect(last, id);
            last = id;
            return id;
        };
        if (look.hasFill) {
            appearance(fillNodeType, look.fill, look.fillGradient);
        }
        if (look.hasStroke) {
            const NodeId stroke = appearance(strokeNodeType, look.stroke, look.strokeGradient);
            net.node(stroke).setFloat("width", look.strokeWidth);
        }
        return last;
    }

    NodeRef SketchDocument::addStroke(const NodeRef& object, const jitnodes::GeometryHandle& raw, const PathLook& look, const std::string& name) {
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a stroke goes into a layer or a group");
        }
        if (!raw || raw->pointCount() < 2 || raw->primitiveCount() != 1) {
            throw std::runtime_error("a stroke needs one polyline of at least two points");
        }
        if (!look.inputAsset.empty() && !jitnodes::NodeRegistry::instance().has(look.inputAsset)) {
            throw std::runtime_error("the input asset '" + look.inputAsset + "' is not installed");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::string chainName = name.empty() ? "stroke" : name;
        ObjectNode& shape = objecttree::addShapeObject(owner->network(), owner->mergeId(), chainName);
        Network& net = shape.network();
        const NodeId pathId = net.addNode(pathGeometryType, objecttree::geometryNameOf(shape));
        auto keyed = std::make_shared<jitnodes::Geometry>(*raw);
        keyed->setShapeKey(0, net.keyPrefix() + net.node(pathId).uidText());
        net.node(pathId).setGeometryParam(pathGeometryParam, keyed);
        const NodeId last = appendLook(net, pathId, look);
        net.setDisplayNode(last);
        commitGraphEdit(before, "Add Stroke");
        return NodeRef(scopeOfSubnet(NodeRef(scopeOfSubnet(object), shape.id())), last);
    }

    std::string SketchDocument::strokeAssetOf(const NodeRef& node) const {
        if (!hasNode(node)) {
            return std::string();
        }
        const NodeRef start = shapeEntryOf(*this, node);
        if (!hasNode(start)) {
            return std::string();
        }
        if (instanceNodeOf(start).valid()) {
            return std::string();
        }
        const Network& net = networkOf(start.scope);
        NodeId current = start.id;
        while (current != jitnodes::invalidNodeId) {
            const jitnodes::Node& found = net.node(current);
            if (found.isAssetInstance()) {
                return found.typeName();
            }
            if (found.typeName() == pathGeometryType) {
                break;
            }
            if (found.inputCount() < 1) {
                break;
            }
            current = net.inputOf(current, 0);
        }
        // Nothing upstream: the node may sit before the asset (the samples a canvas selection picks). Follow the chain it feeds, as far as
        // the merge that puts it in its layer.
        std::vector<NodeId> open{start.id};
        while (!open.empty()) {
            const NodeId from = open.back();
            open.pop_back();
            for (const NodeId next : net.consumersOf(from)) {
                const jitnodes::Node& found = net.node(next);
                if (found.typeName() == "merge" || net.inputOf(next, 0) != from) {
                    continue;
                }
                if (found.isAssetInstance()) {
                    return found.typeName();
                }
                open.push_back(next);
            }
        }
        return std::string();
    }

    std::size_t SketchDocument::reprocessStrokes(const std::string& assetType) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::size_t count = jitnodes::updateAssetInstances(network(), assetType);
        if (count > 0) {
            commitGraphEdit(before, "Update input asset");
        }
        return count;
    }

    NodeRef SketchDocument::addPath(const NodeRef& object, const std::vector<PathPoint>& points, bool closed, bool cubic, const PathLook& look, const std::string& name) {
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a path goes into a layer or a group");
        }
        checkPathPrimitive(points.size(), closed, cubic);
        const jitnodes::Primitive prim{0, std::uint32_t(points.size()), closed, cubic ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline};
        return addPathGeometry(object, [&](const std::string& key) { return makePathGeometry(points, {prim}, key); }, look, name);
    }

    NodeRef SketchDocument::addPath(const NodeRef& object, const PathPoints& points, const PathLook& look, const std::string& name) {
        if (!hasNode(object) || objecttree::asContainer(node(object)) == nullptr) {
            throw std::runtime_error("a path goes into a layer or a group");
        }
        const std::vector<PathContour>& contours = points.contours();
        if (contours.empty() || std::any_of(contours.begin(), contours.end(), [](const PathContour& contour) { return contour.anchors.size() < 2; })) {
            throw std::runtime_error("a path needs at least two points");
        }
        return addPathGeometry(object, [&points](const std::string& key) {
            auto geometry = std::make_shared<jitnodes::Geometry>(*points.written(jitnodes::Geometry()));
            for (std::size_t p = 0; p < geometry->primitiveCount(); ++p) {
                geometry->setShapeKey(p, key);
            }
            return jitnodes::GeometryHandle(geometry);
        }, look, name);
    }

    NodeRef SketchDocument::addPathGeometry(const NodeRef& object, const std::function<jitnodes::GeometryHandle(const std::string& key)>& make,
                                            const PathLook& look, const std::string& name) {
        ObjectNode* owner = objecttree::asContainer(node(object));
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::string chainName = name.empty() ? "path" : name;
        ObjectNode& shape = objecttree::addShapeObject(owner->network(), owner->mergeId(), chainName);
        Network& net = shape.network();
        const NodeId pathId = net.addNode(pathGeometryType, objecttree::geometryNameOf(shape));
        net.node(pathId).setGeometryParam(pathGeometryParam, make(net.keyPrefix() + net.node(pathId).uidText()));

        const NodeId last = appendLook(net, pathId, look);
        net.setDisplayNode(last);
        commitGraphEdit(before, "Add Path");
        return NodeRef(scopeOfSubnet(NodeRef(scopeOfSubnet(object), shape.id())), last);
    }

    const std::vector<std::string>& shapeTypes() {
        static const std::vector<std::string> types = {"rect", "ellipse", "polygon", "star", "circle", "line", textNodeType};
        return types;
    }

    std::string shapeTitle(const std::string& type) {
        static const std::map<std::string, std::string> titles = {
            {"rect", "Rectangle"}, {"ellipse", "Ellipse"}, {"polygon", "Polygon"}, {"star", "Star"}, {"circle", "Circle"}, {"line", "Line"},
            {textNodeType, "Text"}};
        const auto found = titles.find(type);
        return found == titles.end() ? std::string() : found->second;
    }

    NodeRef SketchDocument::addShape(const NodeRef& object, const std::string& type, const std::map<std::string, float>& params, const PathLook& look,
                                     const std::string& name) {
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a shape goes into a layer or a group");
        }
        const std::string title = shapeTitle(type);
        if (title.empty()) {
            throw std::runtime_error("'" + type + "' is not a shape type");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const std::string chainName = !name.empty() ? name : type == textNodeType ? "text" : type;
        ObjectNode& holder = objecttree::addShapeObject(owner->network(), owner->mergeId(), chainName);
        Network& net = holder.network();
        const NodeId shape = net.addNode(type, objecttree::geometryNameOf(holder));
        jitnodes::Node& generator = net.node(shape);
        for (const auto& [param, value] : params) {
            if (!generator.hasFloat(param)) {
                const std::vector<std::string> names = generator.floatNames();
                restoreGraph(before);
                std::string known;
                for (const std::string& candidate : names) {
                    known += (known.empty() ? "" : ", ") + candidate;
                }
                throw std::runtime_error("a " + type + " has no parameter '" + param + "' (it has " + known + ")");
            }
            generator.setFloat(param, value);
        }
        NodeId source = shape;
        if (type == textNodeType) {
            source = net.addNode(glyphsNodeType, "glyphs");
            net.connect(shape, source);
        }
        const NodeId last = appendLook(net, source, look);
        net.setDisplayNode(last);
        commitGraphEdit(before, "Add " + title);
        return NodeRef(scopeOfSubnet(NodeRef(scopeOfSubnet(object), holder.id())), last);
    }

    NodeRef SketchDocument::shapeGenerator(const NodeRef& node) const {
        if (!hasNode(node)) {
            return kNoNode;
        }
        const NodeRef shape = shapeOf(*this, node);
        if (!shape.valid() || shapeTitle(this->node(shape).typeName()).empty()) {
            return kNoNode;
        }
        return shape;
    }

    NodeRef SketchDocument::outlineNodeOf(const NodeRef& generator) const {
        if (hasNode(generator) && node(generator).typeName() == textNodeType) {
            for (const NodeRef& link : shapeChainOf(*this, generator)) {
                if (node(link).typeName() == glyphsNodeType) {
                    return link;
                }
            }
        }
        return generator;
    }

    NodeRef SketchDocument::editedOutlineOf(const NodeRef& generator) const {
        NodeRef last = outlineNodeOf(generator);
        bool after = false;
        for (const NodeRef& link : hasNode(last) ? shapeChainOf(*this, last) : std::vector<NodeRef>()) {
            if (after && dynamic_cast<const jitnodes::EditNode*>(&node(link)) == nullptr) {
                break;
            }
            if (after) {
                last = link;
            }
            after = after || link == last;
        }
        return last;
    }

    NodeRef SketchDocument::insertEditNodeLive(const NodeRef& after) { return insertNodeAfter(*this, after, "edit", "edit"); }

    NodeRef SketchDocument::makePathLive(const NodeRef& ref) {
        const std::optional<PathShape> shape = pathShapeOf(*this, ref);
        if (!shape) {
            throw std::runtime_error("only a shape or a text with an outline becomes a path");
        }
        if (itemLocked(shape->item)) {
            throw std::runtime_error("'" + itemLabel(shape->item) + "' is locked");
        }
        NodeRef last = shape->source;
        const std::vector<NodeRef> chain = shapeChainOf(*this, shape->node);
        for (const NodeRef& link : chain) {
            const std::string& type = node(link).typeName();
            if (type == fillNodeType || type == strokeNodeType || type == "calligraphy" || type == "strokeScatter") {
                break;
            }
            if (link == ref) {
                last = link;
            }
        }
        if (last == shape->node && shape->stored) {
            throw std::runtime_error("'" + itemLabel(shape->item) + "' is a path already");
        }
        const std::shared_ptr<jitnodes::Geometry> outline = outlineToKeep(last);
        if (outline == nullptr) {
            throw std::runtime_error("the shape makes no outline to keep");
        }
        return replaceByPath(shape->node, last, outline);
    }

    NodeRef SketchDocument::makePath(const NodeRef& ref) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeRef made = makePathLive(ref);
        commitGraphEdit(before, "Make Path");
        return made;
    }

    NodeRef SketchDocument::setObjectLabel(const NodeRef& node, const std::string& label) {
        return relabelObject(node, trimmedLabel(label), false);
    }

    NodeRef SketchDocument::renameObject(const NodeRef& node, const std::string& label) {
        return relabelObject(node, trimmedLabel(label), true);
    }

    std::string SketchDocument::itemLabel(const NodeRef& node) {
        if (!node.valid() || !hasNode(node)) {
            return std::string();
        }
        if (dynamic_cast<const ObjectNode*>(&this->node(node)) != nullptr) {
            return objectLabel(this->node(node));
        }
        const NodeRef item = itemOf(node);
        if (item.valid() && hasNode(item) && dynamic_cast<const ObjectNode*>(&this->node(item)) != nullptr) {
            return objectLabel(this->node(item));
        }
        return this->node(node).name();
    }

    NodeRef SketchDocument::relabelObject(const NodeRef& node, const std::string& text, bool rename) {
        const NodeRef object = hasNode(node) && dynamic_cast<const ObjectNode*>(&this->node(node)) != nullptr ? node : itemOf(node);
        if (!object.valid() || !hasNode(object) || dynamic_cast<const ObjectNode*>(&this->node(object)) == nullptr) {
            throw std::runtime_error("only a layer, a group or a shape can be renamed here");
        }
        auto& subnet = static_cast<ObjectNode&>(this->node(object));
        jitnodes::Network& network = networkOf(object.scope);
        const std::string oldName = subnet.name();
        const std::string wanted = rename ? identifierOf(text) : oldName;
        const std::string newName = wanted == oldName ? oldName : network.uniqueName(wanted);
        std::vector<std::string> tags;
        for (const std::string& tag : subnet.tags()) {
            if (tag.rfind(std::string(labelTagKey) + ":", 0) != 0) {
                tags.push_back(tag);
            }
        }
        if (text != newName || isInstance(object)) {   // an instance without a label shows its symbol's
            tags.push_back(std::string(labelTagKey) + ":" + text);
        }
        if (newName == oldName && tags == subnet.tags()) {
            return object;
        }
        const std::string oldLabel = objectLabel(subnet);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        if (newName != oldName) {
            network.renameNode(object.id, newName);
            jitnodes::Network& inner = subnet.network();
            const jitnodes::NodeId geometry = inner.findNode(oldName + "_geo");
            if (subnet.isShape() && geometry != jitnodes::invalidNodeId && inner.findNode(newName + "_geo") == jitnodes::invalidNodeId) {
                inner.renameNode(geometry, newName + "_geo");
            }
        }
        subnet.setTags(tags);
        mendAfterRename(object, oldName, oldLabel);
        commitGraphEdit(before, "Rename");
        return object;
    }

    std::shared_ptr<jitnodes::Geometry> SketchDocument::outlineToKeep(const NodeRef& last) {
        const jitnodes::GeometryHandle made = cook(last);
        if (!made || made->primitiveCount() == 0) {
            return nullptr;
        }
        auto outline = std::make_shared<jitnodes::Geometry>(*made);
        if (!outline->hasAttrib(jitnodes::AttribClass::point, pointTypeAttrib)) {
            PathPoints::writeTypes(*outline);
        }
        const PathPoints welded = PathPoints::welded(*outline);
        if (welded.hasWelds() && !jitnodes::hasMeshes(*outline)) {
            auto fewer = std::make_shared<jitnodes::Geometry>(*welded.written(*outline));
            for (std::size_t i = 0; i < fewer->primitiveCount(); ++i) {
                fewer->setShapeKey(i, outline->shapeKey(i));
            }
            return fewer;
        }
        return outline;
    }

    NodeRef SketchDocument::replaceByPath(const NodeRef& generator, const NodeRef& lastNode, const std::shared_ptr<jitnodes::Geometry>& outline) {
        Network& net = networkOf(generator.scope);
        const NodeId last = lastNode.id;
        std::vector<std::pair<NodeId, int>> users;
        for (const NodeId id : net.nodeIds()) {
            for (int i = 0; i < net.node(id).inputCount(); ++i) {
                if (net.inputOf(id, i) == last) {
                    users.emplace_back(id, i);
                }
            }
        }
        const std::string name = net.node(generator.id).name();
        const bool shown = net.displayNode() == last;
        // The nodes from the outline back to the generator; one that feeds another node as well stays.
        for (NodeId id = last; id != jitnodes::invalidNodeId && net.hasNode(id);) {
            if (id != last && !net.consumersOf(id).empty()) {
                break;
            }
            const NodeId upstream = net.node(id).inputCount() > 0 ? net.inputOf(id, 0) : jitnodes::invalidNodeId;
            net.removeNode(id);
            id = upstream;
        }
        const NodeId pathId = net.addNode(pathGeometryType, net.uniqueName(name));
        const std::string own = net.keyPrefix() + net.node(pathId).uidText();
        for (std::size_t i = 0; i < outline->primitiveCount(); ++i) {
            const std::string key = outline->shapeKey(i);
            const std::size_t part = key.find('#');   // which glyph of a text it is
            outline->setShapeKey(i, part == std::string::npos ? own : own + key.substr(part));
        }
        net.node(pathId).setGeometryParam(pathGeometryParam, outline);
        for (const auto& [user, index] : users) {
            net.connect(pathId, user, index);
        }
        if (shown) {
            net.setDisplayNode(pathId);   // a shape object of the generator alone
        }
        return NodeRef(generator.scope, pathId);
    }

    NodeRef SketchDocument::convertToPath(const NodeRef& node) {
        const NodeRef generator = shapeGenerator(node);
        if (!generator.valid()) {
            throw std::runtime_error("only a rect, ellipse, polygon, star, circle, line or text shape becomes a path");
        }
        const std::shared_ptr<jitnodes::Geometry> outline = outlineToKeep(editedOutlineOf(generator));
        if (outline == nullptr) {
            throw std::runtime_error("the shape makes no outline to keep");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeRef made = replaceByPath(generator, editedOutlineOf(generator), outline);
        commitGraphEdit(before, "Convert to Path");
        return made;
    }

    std::size_t SketchDocument::convertTextsToOutlines(const std::vector<NodeRef>& texts) {
        requireUnlocked();
        std::vector<std::pair<NodeRef, std::shared_ptr<jitnodes::Geometry>>> found;
        for (const NodeRef& text : textsAmong(texts)) {
            const NodeRef generator = textNodeOf(text);
            if (const std::shared_ptr<jitnodes::Geometry> outline = outlineToKeep(editedOutlineOf(generator))) {
                found.emplace_back(generator, outline);
            }
        }
        if (found.empty()) {
            return 0;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const auto& [generator, outline] : found) {
            replaceByPath(generator, editedOutlineOf(generator), outline);
        }
        commitGraphEdit(before, "Convert to Outlines");
        return found.size();
    }

    std::vector<SketchDocument::PathPoint> SketchDocument::outlinePoints(const NodeRef& item) {
        // A shape object stands for its shape.
        const bool object = findNetwork(item.scope) != nullptr && networkOf(item.scope).hasNode(item.id) &&
                            dynamic_cast<const ObjectNode*>(&node(item)) != nullptr;
        const NodeRef node = object ? shapeOf(*this, item) : item;
        if (!node.valid()) {
            throw std::runtime_error("the node has no path (points node) or shape generator upstream");
        }
        const NodeRef path = pathNodeOf(node);
        if (path.valid()) {
            return pathPoints(path);
        }
        const NodeRef generator = shapeGenerator(node);
        if (!generator.valid()) {
            throw std::runtime_error("the node has no path (points node) or shape generator upstream");
        }
        const jitnodes::GeometryHandle made = cook(editedOutlineOf(generator));
        std::vector<PathPoint> points;
        for (std::size_t i = 0; made && i < made->pointCount(); ++i) {
            points.push_back({made->x()[i], made->y()[i]});
        }
        return points;
    }

    NodeRef SketchDocument::drawingTarget(const SelectionModel& selection, bool create) {
        const NodeRef& isolated = selection.isolation();
        if (isolated.valid() && hasNode(isolated) && objecttree::asContainer(node(isolated)) != nullptr) {
            return isolated;
        }
        const NodeRef& active = selection.activeLayer();
        if (active.valid() && hasNode(active)) {
            return active;
        }
        const std::vector<NodeRef> layers = childrenOf();
        if (!layers.empty()) {
            return layers.back();
        }
        return create ? addLayer() : kNoNode;
    }

    NodeRef SketchDocument::pathNodeOf(const NodeRef& start) const {
        const jitnodes::Network* net = findNetwork(start.scope);
        if (net == nullptr) {
            return kNoNode;
        }
        NodeId id = start.id;
        for (std::size_t steps = 0; steps <= net->nodeCount() && net->hasNode(id); ++steps) {
            if (net->node(id).typeName() == pathGeometryType) {
                return NodeRef(start.scope, id);
            }
            if (net->node(id).inputCount() == 0) {
                break;
            }
            id = net->inputOf(id, 0);
        }
        return kNoNode;
    }

    std::vector<SketchDocument::PathPoint> SketchDocument::pathPoints(const NodeRef& pathNode) const {
        const jitnodes::Geometry& geometry = pathGeometryOf(node(pathNode));
        std::vector<PathPoint> points(geometry.pointCount());
        if (!points.empty()) {
            const float* x = geometry.x();
            const float* y = geometry.y();
            for (std::size_t i = 0; i < points.size(); ++i) {
                points[i].x = x[i];
                points[i].y = y[i];
            }
            if (const jitnodes::AlignedArray<float>* w = geometry.findPointAttrib("w")) {
                for (std::size_t i = 0; i < points.size(); ++i) {
                    points[i].w = (*w)[i];
                }
            }
        }
        return points;
    }

    void SketchDocument::setPathPoints(const NodeRef& pathNode, const std::vector<PathPoint>& points) {
        const jitnodes::Geometry& geometry = pathGeometryOf(node(pathNode));
        if (points.size() == geometry.pointCount()) {
            auto moved = std::make_shared<jitnodes::Geometry>(geometry);
            float* x = moved->x();
            float* y = moved->y();
            for (std::size_t i = 0; i < points.size(); ++i) {
                x[i] = points[i].x;
                y[i] = points[i].y;
            }
            writeWidths(*moved, points);
            setGraphGeometry(pathNode, pathGeometryParam, moved);
            return;
        }
        const jitnodes::Primitive& old = ownPrimitive(geometry);
        checkPathPrimitive(points.size(), old.closed, old.kind == jitnodes::PrimKind::cubic);
        const jitnodes::Primitive prim{0, std::uint32_t(points.size()), old.closed, old.kind};
        setGraphGeometry(pathNode, pathGeometryParam, makePathGeometry(points, {prim}, geometry.shapeKey(0)));
    }

    void SketchDocument::setPathClosed(const NodeRef& pathNode, bool closed) {
        const jitnodes::Geometry& geometry = pathGeometryOf(node(pathNode));
        if (onlyPrimitive(geometry).closed == closed) {
            return;
        }
        // Closing a cubic path drops its last anchor into the first one, and opening one adds it back: the layouts differ by one point.
        std::vector<PathPoint> points = pathPoints(pathNode);
        const jitnodes::PrimKind kind = ownPrimitive(geometry).kind;
        const bool cubic = kind == jitnodes::PrimKind::cubic;
        if (cubic && closed && points.size() % 3 == 1) {
            points.pop_back();
        } else if (cubic && !closed && points.size() % 3 == 0) {
            points.push_back(points.front());
        }
        checkPathPrimitive(points.size(), closed, cubic);
        const jitnodes::Primitive prim{0, std::uint32_t(points.size()), closed, kind};
        setGraphGeometry(pathNode, pathGeometryParam, makePathGeometry(points, {prim}, geometry.shapeKey(0)));
    }

    bool SketchDocument::pathClosed(const NodeRef& pathNode) const {
        return onlyPrimitive(pathGeometryOf(node(pathNode))).closed;
    }

    bool SketchDocument::pathCubic(const NodeRef& pathNode) const {
        return onlyPrimitive(pathGeometryOf(node(pathNode))).kind == jitnodes::PrimKind::cubic;
    }

    NodeId SketchDocument::rendererNode() const {
        return rendererOf(network());
    }

    NodeId SketchDocument::createRenderNode(bool proxy) {
        requireUnlocked();
        if (const NodeId existing = rendererNode(); existing != jitnodes::invalidNodeId) {
            return existing;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        objecttree::ensureRootMerge(network());
        NodeId render = objecttree::rootRenderOf(network());
        if (proxy && render != jitnodes::invalidNodeId) {
            auto replacement = std::make_unique<ProxyRenderNode>();
            replacement->addTag(rootRenderTag);
            network().replaceNode(render, std::move(replacement));
        }
        if (render != jitnodes::invalidNodeId) {
            network().setDisplayNode(render);
            imagechain::setDisplay(network(), imagechain::displayOf(network()));
        }
        commitGraphEdit(before, "Add Render Node");
        return render;
    }

    NodeRef SketchDocument::outputNode() const {
        const ImageChain chain = imagechain::of(network());
        std::vector<NodeId> sources(chain.effects.rbegin(), chain.effects.rend());
        if (chain.render != jitnodes::invalidNodeId) {
            sources.push_back(chain.render);
        }
        for (const NodeId source : sources) {
            for (const NodeId id : network().consumersOf(source)) {
                if (network().node(id).typeName() == imageOutNodeType && network().inputOf(id, 0) == source) {
                    return NodeRef(id);
                }
            }
        }
        return NodeRef();
    }

    NodeRef SketchDocument::ensureOutputNode(const std::string& path) {
        requireUnlocked();
        if (const NodeRef existing = outputNode(); existing.valid()) {
            return existing;
        }
        const NodeId render = objecttree::rootRenderOf(network());
        if (render == jitnodes::invalidNodeId) {
            throw std::runtime_error("The document has no render node to take the output from.");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        jitnodes::Network& net = network();
        const NodeId id = net.addNode(imageOutNodeType, net.uniqueName("output"));
        jitnodes::Node& node = net.node(id);
        setNewImageOutput(node);
        node.setString("path", path);
        node.setFloat("start", float(frameRange_.first));
        node.setFloat("end", float(frameRange_.last));
        const jitnodes::Node& renderer = net.node(render);
        if (renderer.hasPosition()) {
            node.setPosition(renderer.posX(), renderer.posY() + 120.0f);
        }
        net.connect(imagechain::displayOf(net), id);
        commitGraphEdit(before, "Add Image Output");
        return NodeRef(id);
    }

    bool SketchDocument::rendererIsProxy() const {
        const NodeId render = objecttree::rootRenderOf(network());
        return render != jitnodes::invalidNodeId && network().node(render).typeName() == proxyRenderNodeType;
    }

    void SketchDocument::setRendererProxy(bool proxy) {
        requireUnlocked();
        const NodeId render = objecttree::rootRenderOf(network());
        if (render == jitnodes::invalidNodeId) {
            throw std::runtime_error("the document has no render node");
        }
        if (rendererIsProxy() == proxy) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const jitnodes::Node& old = network().node(render);
        std::unique_ptr<jitnodes::Node> replacement;
        if (proxy) {
            replacement = std::make_unique<ProxyRenderNode>();
        } else {
            replacement = std::make_unique<RenderNode>();
        }
        replacement->setString("source", old.getString("source"));
        for (const char* size : {"outputScale", "outputWidth", "outputHeight", "highlightThreshold", "highlightGain", "renderer"}) {
            replacement->setFloat(size, old.baseFloat(size));
        }
        replacement->setTags(old.tags());
        network().replaceNode(render, std::move(replacement));
        commitGraphEdit(before, proxy ? "Use Proxy Renderer" : "Use Render Node");
    }

}
