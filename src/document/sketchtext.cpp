#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/textnode.h"

#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>

namespace curvy {

    using jitnodes::NodeId;

    NodeRef SketchDocument::textNodeOf(const NodeRef& object) const {
        const ObjectNode* shape = hasNode(object) ? objecttree::asShapeObject(node(object)) : nullptr;
        if (shape != nullptr) {
            for (const NodeId id : shape->network().nodeIds()) {
                if (shape->network().node(id).typeName() == textNodeType) {
                    return NodeRef(scopeOfSubnet(object), id);
                }
            }
        }
        return kNoNode;
    }

    NodeRef SketchDocument::addText(const NodeRef& object, const std::string& text, float x, float y, const std::string& font, float size,
                                    const PathLook& look, const std::string& name) {
        requireUnlocked();
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a text goes into a layer or a group");
        }
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(size) || size <= 0.0f) {
            throw std::runtime_error("a text's place is finite and its size is above 0");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        ObjectNode& holder = objecttree::addShapeObject(owner->network(), owner->mergeId(), name.empty() ? "text" : name);
        jitnodes::Network& chain = holder.network();
        const NodeId id = chain.addNode(textNodeType, objecttree::geometryNameOf(holder));
        jitnodes::Node& inner = chain.node(id);
        inner.setString("text", text);
        if (!font.empty()) {
            inner.setString("font", font);
        }
        inner.setFloat("x", x);
        inner.setFloat("y", y);
        inner.setFloat("size", size);
        const NodeId glyphs = chain.addNode(glyphsNodeType, "glyphs");
        chain.connect(id, glyphs);
        chain.setDisplayNode(appendLook(chain, glyphs, look));
        const NodeRef made(scopeOfSubnet(object), holder.id());
        commitGraphEdit(before, "Add Text");
        return made;
    }

    std::string SketchDocument::missingFontOf(const NodeRef& object) const {
        const NodeRef inner = textNodeOf(object);
        if (!inner.valid()) {
            return std::string();
        }
        const std::string& font = node(inner).getString("font");
        return textfonts::available(font) ? std::string() : font;
    }

    std::string SketchDocument::missingFontHint(const NodeRef& ref) {
        const NodeRef object = ref.valid() ? itemOf(ref) : kNoNode;
        const std::string font = object.valid() ? missingFontOf(object) : std::string();
        return font.empty() ? font : "The font " + font + " is not installed: " + itemLabel(object) + " is drawn in " + textfonts::substitute();
    }

    std::vector<std::string> SketchDocument::missingFonts() const {
        std::set<std::string> found;
        const std::function<void(const jitnodes::Network&)> walk = [&](const jitnodes::Network& network) {
            for (const NodeId id : network.nodeIds()) {
                const jitnodes::Node& each = network.node(id);
                if (each.typeName() == textNodeType && !textfonts::available(each.getString("font"))) {
                    found.insert(each.getString("font"));
                }
                if (each.childNetwork() != nullptr) {
                    walk(*each.childNetwork());
                }
            }
        };
        walk(network());
        return std::vector<std::string>(found.begin(), found.end());
    }

}
