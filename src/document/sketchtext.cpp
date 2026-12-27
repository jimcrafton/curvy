#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/textnode.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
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
                                    const PathLook& look, const std::string& name, const std::optional<BLSize>& box) {
        requireUnlocked();
        ObjectNode* owner = hasNode(object) ? objecttree::asContainer(node(object)) : nullptr;
        if (owner == nullptr) {
            throw std::runtime_error("a text goes into a layer or a group");
        }
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(size) || size <= 0.0f) {
            throw std::runtime_error("a text's place is finite and its size is above 0");
        }
        if (box.has_value() && !(std::isfinite(box->w) && std::isfinite(box->h) && box->w > 0.0 && box->h > 0.0)) {
            throw std::runtime_error("the sides of a text's box are above 0");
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
        if (box.has_value()) {
            inner.setFloat("kind", 1.0f);
            inner.setFloat("width", float(box->w));
            inner.setFloat("height", float(box->h));
        }
        const NodeId glyphs = chain.addNode(glyphsNodeType, "glyphs");
        chain.connect(id, glyphs);
        chain.setDisplayNode(appendLook(chain, glyphs, look));
        const NodeRef made(scopeOfSubnet(object), holder.id());
        commitGraphEdit(before, "Add Text");
        return made;
    }

    bool SketchDocument::isAreaText(const NodeRef& object) const {
        const NodeRef inner = textNodeOf(object);
        return inner.valid() && textStyleOf(node(inner)).area;
    }

    std::vector<NodeRef> SketchDocument::texts() {
        std::vector<NodeRef> found;
        const std::function<void(const NodeRef&)> walk = [&](const NodeRef& parent) {
            for (const NodeRef& item : itemsOf(parent)) {
                if (isText(item)) {
                    found.push_back(item);
                } else if (objecttree::asContainer(node(item)) != nullptr) {
                    walk(item);
                }
            }
        };
        for (const NodeRef& layer : childrenOf()) {
            walk(layer);
        }
        return found;
    }

    jitnodes::Matrix2D SketchDocument::textToDocument(const NodeRef& object) {
        const NodeRef inner = textNodeOf(object);
        if (!inner.valid()) {
            return jitnodes::Matrix2D();
        }
        const jitnodes::Node& text = node(inner);
        jitnodes::Matrix2D m = jitnodes::Matrix2D::translation(double(text.getFloat("x")), double(text.getFloat("y")));
        const NodeRef local = localTransformOf(inner);
        if (local.valid()) {
            m = m.then(transformMatrixAt(local, network().time()));
        }
        return m.then(contentToDocument(object));
    }

    NodeRef SketchDocument::textAt(const BLPoint& at, double reach) {
        const auto shown = [this](NodeRef up) {
            for (; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
                if (!objectVisible(up)) {
                    return false;
                }
            }
            return true;
        };
        const std::vector<NodeRef> found = texts();
        for (auto it = found.rbegin(); it != found.rend(); ++it) {
            const jitnodes::Matrix2D m = textToDocument(*it);
            if (!m.invertible() || !shown(*it) || itemLocked(*it)) {
                continue;
            }
            const auto [x, y] = m.inverse().apply(at.x, at.y);
            const double scale = std::sqrt(std::fabs(m.a * m.d - m.b * m.c));
            const double near = reach / scale;
            const auto holds = [&, x = x, y = y](const BLBox& box) { return x >= box.x0 - near && x <= box.x1 + near && y >= box.y0 - near && y <= box.y1 + near; };
            const TextLayout layout = textLayoutOf(node(textNodeOf(*it)));
            if (isAreaText(*it)) {
                if (holds(textBox(*it))) {
                    return *it;
                }
                continue;
            }
            for (const LaidLine& line : layout.lines) {
                if (holds(BLBox(line.left, line.baseline - layout.ascent, line.left + line.width, line.baseline + layout.descent))) {
                    return *it;
                }
            }
        }
        return kNoNode;
    }

    BLBox SketchDocument::textBox(const NodeRef& object) const {
        const NodeRef inner = textNodeOf(object);
        const TextStyle style = inner.valid() ? textStyleOf(node(inner)) : TextStyle();
        return BLBox(0.0, 0.0, style.width, style.height);
    }

    void SketchDocument::setTextBoxLive(const NodeRef& object, const BLBox& box) {
        const NodeRef inner = textNodeOf(object);
        if (!inner.valid()) {
            return;
        }
        const float x = node(inner).getFloat("x"), y = node(inner).getFloat("y");
        setGraphFloatLive(inner, "x", x + float(box.x0));
        setGraphFloatLive(inner, "y", y + float(box.y0));
        setGraphFloatLive(inner, "width", float(box.x1 - box.x0));
        setGraphFloatLive(inner, "height", float(box.y1 - box.y0));
    }

    KerningOverrides SketchDocument::textKerning(const NodeRef& object) const {
        const NodeRef inner = textNodeOf(object);
        return inner.valid() ? kerningFromText(node(inner).getString("kerning")) : KerningOverrides();
    }

    void SketchDocument::setTextKerning(const NodeRef& object, const KerningOverrides& kerning) {
        const NodeRef inner = textNodeOf(object);
        if (inner.valid()) {
            requireUnlocked();
            setGraphString(inner, "kerning", kerningToText(kerning));
        }
    }

    void SketchDocument::setTextKerningLive(const NodeRef& object, const KerningOverrides& kerning) {
        const NodeRef inner = textNodeOf(object);
        if (inner.valid()) {
            setGraphStringLive(inner, "kerning", kerningToText(kerning));
        }
    }

    std::vector<NodeRef> SketchDocument::textsAmong(const std::vector<NodeRef>& nodes) {
        std::vector<NodeRef> found;
        for (const NodeRef& each : nodes) {
            const NodeRef object = isText(each) ? each : each.valid() ? itemOf(each) : kNoNode;
            if (object.valid() && isText(object) && std::find(found.begin(), found.end(), object) == found.end()) {
                found.push_back(object);
            }
        }
        return found;
    }

    void SketchDocument::setTextFloats(const std::vector<NodeRef>& objects, const std::map<std::string, float>& values, const std::string& description) {
        requireUnlocked();
        for (const NodeRef& object : objects) {
            for (const auto& [name, value] : values) {
                const std::string why = refuseGraphFloat(textNodeOf(object), name, value);
                if (!why.empty()) {
                    refuseLayerWrite(why);
                }
            }
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const NodeRef& object : objects) {
            for (const auto& [name, value] : values) {
                writeGraphFloat(textNodeOf(object), name, value);
            }
        }
        commitGraphEdit(before, description);
    }

    void SketchDocument::setTextFont(const std::vector<NodeRef>& objects, const std::string& font) {
        std::vector<NodeRef> nodes;
        for (const NodeRef& object : objects) {
            nodes.push_back(textNodeOf(object));
        }
        setTextNodesFont(nodes, font, "Set Font");
    }

    void SketchDocument::setTextNodesFont(const std::vector<NodeRef>& nodes, const std::string& font, const std::string& description) {
        requireUnlocked();
        const jitnodes::GraphSnapshot before = snapshotGraph();
        setTextNodesFontLive(nodes, font);
        commitGraphEdit(before, description);
    }

    void SketchDocument::setTextNodesFontLive(const std::vector<NodeRef>& nodes, const std::string& font) {
        for (const NodeRef& each : nodes) {
            node(each).setString("font", font);
            networkOf(each.scope).markDirty(each.id);
        }
        graphChanged();
    }

    void SketchDocument::clearTextKerning(const std::vector<NodeRef>& objects) {
        requireUnlocked();
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const NodeRef& object : objects) {
            setTextKerningLive(object, {});
        }
        commitGraphEdit(before, "Clear Kerning");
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

    void SketchDocument::forEachTextNode(const std::function<void(const NodeRef& node, bool inAsset)>& visit) const {
        const std::function<void(const jitnodes::Network&, std::uint32_t, bool)> walk = [&](const jitnodes::Network& network, std::uint32_t scope, bool inAsset) {
            for (const NodeId id : network.nodeIds()) {
                const jitnodes::Node& each = network.node(id);
                if (each.typeName() == textNodeType) {
                    visit(NodeRef(scope, id), inAsset);
                }
                if (each.childNetwork() != nullptr) {
                    walk(*each.childNetwork(), scopeOfSubnet(NodeRef(scope, id)), inAsset || each.isAssetInstance());
                }
            }
        };
        walk(network(), 0, false);
    }

    std::vector<std::string> SketchDocument::missingFonts() const {
        std::vector<std::string> missing;
        for (const UsedFont& font : usedFonts()) {
            if (!font.installed) {
                missing.push_back(font.name);
            }
        }
        return missing;
    }

    std::vector<SketchDocument::UsedFont> SketchDocument::usedFonts() const {
        std::map<std::string, UsedFont> found;
        forEachTextNode([&](const NodeRef& text, bool inAsset) {
            const std::string& name = node(text).getString("font");
            UsedFont& font = found[name];
            font.name = name;
            ++(inAsset ? font.inAssets : font.texts);
        });
        std::vector<UsedFont> fonts;
        for (auto& [name, font] : found) {
            font.installed = textfonts::available(name);
            fonts.push_back(font);
        }
        return fonts;
    }

    std::vector<NodeRef> SketchDocument::textNodesIn(const std::string& font) const {
        std::vector<NodeRef> nodes;
        forEachTextNode([&](const NodeRef& text, bool inAsset) {
            if (!inAsset && node(text).getString("font") == font) {
                nodes.push_back(text);
            }
        });
        return nodes;
    }

    std::size_t SketchDocument::replaceFont(const std::string& font, const std::string& by) {
        const std::vector<NodeRef> nodes = textNodesIn(font);
        if (!nodes.empty()) {
            setTextNodesFont(nodes, by, "Replace Font");
        }
        return nodes.size();
    }

}
