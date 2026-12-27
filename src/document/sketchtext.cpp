#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/textnode.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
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
                                    const PathLook& look, const std::string& name, const std::optional<BLSize>& box,
                                    const std::optional<TextOnPath>& path) {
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
        if (path.has_value() && !curveOf(path->curve).has_value()) {
            throw std::runtime_error("there is no curve there for a text to follow");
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
            inner.setFloat("kind", kAreaKind);
            inner.setFloat("width", float(box->w));
            inner.setFloat("height", float(box->h));
        }
        const NodeId glyphs = chain.addNode(glyphsNodeType, "glyphs");
        chain.connect(id, glyphs);
        chain.setDisplayNode(appendLook(chain, glyphs, look));
        const NodeRef made(scopeOfSubnet(object), holder.id());
        if (path.has_value()) {
            writeTextOnPath(made, *path);
        }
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

    TextPlace SketchDocument::textPlace(const NodeRef& object) {
        TextPlace place;
        const NodeRef inner = textNodeOf(object);
        if (!inner.valid()) {
            return place;
        }
        if (isPathText(object)) {
            place.bend = textpaths::bendOf(networkOf(inner.scope), inner.id, textLayoutOf(node(inner)).ascent, network().time());
        }
        place.matrix = textToDocument(object);
        if (place.bend.has_value()) {
            // The curve is where it is: the text's own x and y do not move it.
            place.matrix = jitnodes::Matrix2D::translation(-double(node(inner).getFloat("x")), -double(node(inner).getFloat("y"))).then(place.matrix);
        }
        return place;
    }

    bool SketchDocument::shownWithin(const NodeRef& object) const {
        for (NodeRef up = object; up.valid() && hasNode(up); up = parentOfScope(up.scope)) {
            if (!objectVisible(up)) {
                return false;
            }
        }
        return true;
    }

    NodeRef SketchDocument::textAt(const BLPoint& at, double reach) {
        const std::vector<NodeRef> found = texts();
        for (auto it = found.rbegin(); it != found.rend(); ++it) {
            const TextPlace place = textPlace(*it);
            if (!place.usable() || !shownWithin(*it) || itemLocked(*it)) {
                continue;
            }
            const auto [x, y] = place.back(at);
            const double near = reach / place.scale();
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

    // ---- Text on a path ----

    bool SketchDocument::isPathText(const NodeRef& object) const {
        const NodeRef inner = textNodeOf(object);
        return inner.valid() && isPathKind(node(inner));
    }

    NodeRef SketchDocument::textCurveOf(const NodeRef& object) const {
        if (!isPathText(object)) {
            return kNoNode;
        }
        const NodeRef inner = textNodeOf(object);
        const auto [around, id] = networkOf(inner.scope).linkedNode(inner.id, "path");
        if (around == nullptr) {
            return kNoNode;
        }
        std::vector<NodeId> path;
        for (const jitnodes::Network* net = around; net->parent() != nullptr; net = net->parent()) {
            path.insert(path.begin(), net->ownerNode());
        }
        return NodeRef(scopeOf(path), id);
    }

    std::vector<NodeRef> SketchDocument::textsOn(const NodeRef& curve) {
        std::vector<NodeRef> found;
        for (const NodeRef& text : texts()) {
            if (textCurveOf(text) == curve) {
                found.push_back(text);
            }
        }
        return found;
    }

    std::optional<MeasuredCurve> SketchDocument::curveOf(const NodeRef& node) {
        const NodeRef object = node.valid() ? itemOf(node) : kNoNode;
        return object.valid() && !isText(object) ? textpaths::onPage(networkOf(object.scope), object.id, network().time()) : std::nullopt;
    }

    SketchDocument::TextOnPath SketchDocument::textOnPathAt(const NodeRef& curve, const BLPoint& at) {
        TextOnPath path;
        path.curve = itemOf(curve);
        if (const std::optional<MeasuredCurve> found = curveOf(curve)) {
            const double distance = found->nearest(at, true);
            path.reverse = found->at(distance).along.x < -1e-6;
            path.offset = float((path.reverse ? found->length() - distance : distance) / found->length() * 100.0);
        }
        return path;
    }

    NodeRef SketchDocument::nearestFreeCurve(const BLPoint& at) {
        NodeRef best;
        double least = HUGE_VAL;
        const std::function<void(const NodeRef&)> walk = [&](const NodeRef& parent) {
            for (const NodeRef& item : itemsOf(parent)) {
                if (!objectVisible(item)) {
                    continue;
                }
                if (objecttree::asContainer(node(item)) != nullptr) {
                    walk(item);
                } else if (const std::optional<MeasuredCurve> curve = curveOf(item)) {
                    const BLPoint near = curve->at(curve->nearest(at, true)).at;
                    const double away = std::hypot(at.x - near.x, at.y - near.y);
                    if (away < least && textsOn(item).empty()) {
                        least = away;
                        best = item;
                    }
                }
            }
        };
        for (const NodeRef& layer : childrenOf()) {
            if (objectVisible(layer)) {
                walk(layer);
            }
        }
        return best;
    }

    void SketchDocument::writeTextOnPath(const NodeRef& object, const TextOnPath& path) {
        const NodeRef inner = textNodeOf(object);
        const NodeRef curve = itemOf(path.curve);
        jitnodes::Node& text = node(inner);
        text.setString("path", jitnodes::paramPathText(jitnodes::pathBetween(jitnodes::nodeChain(networkOf(inner.scope), inner.id),
                                                                              jitnodes::nodeChain(networkOf(curve.scope), curve.id), std::string(), false)));
        text.setFloat("kind", kPathKind);
        text.setFloat("pathOffset", path.offset);
        text.setFloat("side", path.below ? 1.0f : 0.0f);
        text.setFloat("reverse", path.reverse ? 1.0f : 0.0f);
    }

    void SketchDocument::putTextOnPath(const NodeRef& object, const TextOnPath& path) {
        requireUnlocked();
        const NodeRef inner = textNodeOf(object);
        if (!inner.valid()) {
            throw std::runtime_error("only a text runs along a curve");
        }
        if (!curveOf(path.curve).has_value()) {
            throw std::runtime_error("there is no curve there for a text to follow");
        }
        if (!std::isfinite(path.offset)) {
            throw std::runtime_error("a text's place on its curve is finite");
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        writeTextOnPath(object, path);
        if (const NodeRef local = localTransformOf(inner); local.valid()) {
            const double scale = std::sqrt(std::fabs(transformMatrixAt(local, network().time()).determinant()));
            jitnodes::Node& transform = node(local);
            if (!node(inner).isAnimated("size") && scale > 0.0) {
                node(inner).setFloat("size", float(double(node(inner).getFloat("size")) * scale));
            }
            for (const std::string& name : jitnodes::transformParamNames()) {
                transform.clearAnimation(name);
                transform.setFloat(name, jitnodes::transformParamDefault(name));
            }
            transform.setTransformOffset(jitnodes::Matrix2D());
        }
        commitGraphEdit(before, "Text To Path");
    }

    void SketchDocument::writeDetached(const NodeRef& object) {
        const std::optional<TextBend> bend = textPlace(object).bend;
        jitnodes::Node& text = node(textNodeOf(object));
        if (bend.has_value()) {
            const BLPoint start = bend->apply(0.0, 0.0);
            text.setFloat("x", float(start.x));
            text.setFloat("y", float(start.y));
        }
        text.setFloat("kind", kPointKind);
        text.setString("path", std::string());
        for (const char* name : {"pathOffset", "side", "reverse"}) {
            text.clearAnimation(name);
            text.setFloat(name, 0.0f);
        }
    }

    std::size_t SketchDocument::detachTexts(const std::vector<NodeRef>& objects) {
        requireUnlocked();
        std::vector<NodeRef> found;
        std::copy_if(objects.begin(), objects.end(), std::back_inserter(found), [this](const NodeRef& object) { return isPathText(object); });
        if (found.empty()) {
            return 0;
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        for (const NodeRef& object : found) {
            writeDetached(object);
        }
        commitGraphEdit(before, "Detach Text");
        return found.size();
    }

    std::optional<BLPoint> SketchDocument::pathTextStart(const NodeRef& object) {
        const TextPlace place = textPlace(object);
        if (!place.bend.has_value()) {
            return std::nullopt;
        }
        return place.apply(0.0, -place.bend->drop);
    }

    void SketchDocument::slidePathTextLive(const NodeRef& object, const BLPoint& at) {
        const TextPlace place = textPlace(object);
        if (!place.bend.has_value() || !place.usable()) {
            return;
        }
        const auto [x, y] = place.matrix.inverse().apply(at.x, at.y);
        const MeasuredCurve& curve = place.bend->curve;
        setGraphFloatLive(textNodeOf(object), "pathOffset", float(curve.nearest(BLPoint(x, y), true) / curve.length() * 100.0));
    }

    void SketchDocument::mendAfterString(const NodeRef& ref, const std::string& name, const std::string& before) {
        jitnodes::Node& text = node(ref);
        if (name == "text" && text.typeName() == textNodeType && !text.getString("kerning").empty()) {
            text.setString("kerning", kerningToText(kerningAfterChange(kerningFromText(text.getString("kerning")), before, text.getString("text"))));
        }
    }

    void SketchDocument::editTextLive(const NodeRef& object, const std::string& text, std::size_t at, std::size_t removed, std::size_t inserted) {
        const NodeRef inner = textNodeOf(object);
        if (inner.valid()) {
            const KerningOverrides kerning = kerningAfterEdit(textKerning(object), at, removed, inserted);
            node(inner).setString("text", text);
            setGraphStringLive(inner, "kerning", kerningToText(kerning));
        }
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
