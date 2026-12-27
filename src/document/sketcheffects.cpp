#include "curvy/document/sketchdocument.h"

#include "curvy/document/effectnodes.h"
#include "curvy/document/imagechain.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"

#include <algorithm>
#include <stdexcept>

namespace curvy {

    using jitnodes::NodeId;

    std::vector<NodeRef> SketchDocument::imageEffects() const {
        std::vector<NodeRef> refs;
        for (const NodeId id : imagechain::of(network()).effects) {
            refs.push_back(NodeRef(id));
        }
        return refs;
    }

    bool SketchDocument::imageEffectsJoined() const {
        return imagechain::of(network()).joined;
    }

    NodeRef SketchDocument::imageDisplay() const {
        const NodeId id = imagechain::displayOf(network());
        return id != jitnodes::invalidNodeId ? NodeRef(id) : NodeRef();
    }

    void SketchDocument::setImageDisplay(const NodeRef& ref) {
        requireUnlocked();
        const NodeId render = objecttree::rootRenderOf(network());
        const NodeId wanted = ref.valid() ? ref.id : render;
        if (ref.scope != 0) {
            throw std::runtime_error("the image display node is in the document's own graph, not inside a layer, a group or a shape");
        }
        if (!imagechain::isEffect(network(), wanted) && (wanted == jitnodes::invalidNodeId || wanted != render)) {
            throw std::runtime_error("only the document's render node or an image node can be the image display node");
        }
        if (wanted == imagechain::displayOf(network())) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        imagechain::setDisplay(network(), wanted);
        commitGraphEdit(before, "Image Display Node");
    }

    NodeRef SketchDocument::addImageEffect(const std::string& type) {
        requireUnlocked();
        const std::vector<EffectType>& types = effectTypes();
        const auto known = std::find_if(types.begin(), types.end(), [&](const EffectType& each) { return each.type == type; });
        if (known == types.end()) {
            throw std::runtime_error("there is no effect of type " + type);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        if (graphIsEmpty()) {
            objecttree::ensureRootMerge(network());
        }
        const std::vector<NodeId> ids = network().nodeIds();
        std::string label = known->label;
        const auto taken = [&](const std::string& text) {
            return std::any_of(ids.begin(), ids.end(), [&](NodeId id) { return objectLabel(network().node(id)) == text; });
        };
        for (int number = 2; taken(label); ++number) {
            label = known->label + " " + std::to_string(number);
        }
        const NodeId id = imagechain::append(network(), type, label);
        commitGraphEdit(before, "Add " + known->label);
        return NodeRef(id);
    }

    void SketchDocument::requireImageEffect(const NodeRef& ref) const {
        const std::vector<NodeRef> effects = imageEffects();
        if (std::find(effects.begin(), effects.end(), ref) == effects.end()) {
            throw std::runtime_error("no such effect");
        }
    }

    void SketchDocument::removeImageEffect(const NodeRef& ref) {
        requireUnlocked();
        requireImageEffect(ref);
        removeGraphNodes({ref}, "Remove " + objectLabel(node(ref)));
    }

    void SketchDocument::moveImageEffect(const NodeRef& ref, std::size_t index) {
        requireUnlocked();
        requireImageEffect(ref);
        const std::vector<NodeRef> effects = imageEffects();
        if (index >= effects.size()) {
            throw std::runtime_error("there is no such place in the chain");
        }
        if (effects[index] == ref) {
            return;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        imagechain::move(network(), ref.id, index);
        commitGraphEdit(before, "Move " + objectLabel(node(ref)));
    }

    void SketchDocument::mendBeforeRemoval(const NodeRef& ref) {
        if (ref.scope == 0 && imagechain::isEffect(network(), ref.id)) {
            imagechain::splice(network(), ref.id);
        }
        if (movingItems_ || !networkOf(ref.scope).mayBeReadByPath(ref.id)) {
            return;
        }
        const auto goesToo = [this, &ref](NodeRef up) {
            for (; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
                if (up == ref) {
                    return true;
                }
            }
            return false;
        };
        for (const NodeRef& text : texts()) {
            if (goesToo(textCurveOf(text)) && !goesToo(text)) {
                writeDetached(text);
            }
        }
    }

}
