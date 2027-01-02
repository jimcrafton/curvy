#include "curvy/document/sketchdocument.h"

#include "curvy/base/base64.h"
#include "curvy/document/appearancenode.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/swatchpalettes.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/instanceNode.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>
#include <jitnodes/core/tidyJson.h>

#include <json5/json5.hpp>
#include <json5/json5_builder.hpp>
#include <json5/json5_input.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace curvy {

    namespace {
        const char* const kItemsMarker = "curvy-items 1";

        struct CopiedItem {
            std::string kind;
            std::vector<jitnodes::NodeClip> clips;
            bool hasFrom = false;
            jitnodes::NodeChain from;   // the names of the layers and groups the item was copied from
        };

        struct CopiedSymbol {
            jitnodes::NodeClip clip;
            std::uint32_t uid = 0;
        };

        struct CopiedItems {
            std::vector<CopiedSymbol> symbols;
            std::string document;   // the graphToken of the document they were copied from
            bool hasBounds = false;
            double bounds[4] = {0.0, 0.0, 0.0, 0.0};
            std::vector<CopiedItem> items;
            std::vector<PictureHandle> pictures;   // held until the pasted nodes hold them
        };

        bool member(const json5::value& object, const char* key, json5::value& out) {
            if (!object.is_object()) {
                return false;
            }
            for (auto [name, child] : json5::object_view(object)) {
                if (std::string(name) == key) {
                    out = child;
                    return true;
                }
            }
            return false;
        }

        // The json5 part of copyItems text; false when the text does not start with the marker line.
        bool bodyOf(const std::string& text, std::string& body) {
            const std::string marker = kItemsMarker;
            if (text.compare(0, marker.size(), marker) != 0) {
                return false;
            }
            const std::size_t rest = marker.size();
            if (rest < text.size() && text[rest] != '\n' && text[rest] != '\r') {
                return false;
            }
            body = text.substr(rest);
            return true;
        }

        // Reads copyItems text; false when it is no such text, throws std::runtime_error when it is one but damaged.
        bool readCopiedItems(const std::string& text, CopiedItems& out, bool withClips) {
            std::string body;
            if (!bodyOf(text, body)) {
                return false;
            }
            json5::document parsed;
            if (json5::from_string(body, parsed)) {
                throw std::runtime_error("the copied items are damaged");
            }
            const json5::value root = parsed;
            json5::value part;
            if (member(root, "bounds", part)) {
                const json5::array_view list(part);
                if (!list.is_valid() || list.size() != 4) {
                    throw std::runtime_error("the copied items' bounds are damaged");
                }
                for (std::size_t i = 0; i < 4; ++i) {
                    if (!list[i].is_number() || !std::isfinite(list[i].get<double>())) {
                        throw std::runtime_error("the copied items' bounds are damaged");
                    }
                    out.bounds[i] = list[i].get<double>();
                }
                out.hasBounds = true;
            }
            if (!member(root, "items", part) || !part.is_array()) {
                throw std::runtime_error("the copied items have no item list");
            }
            for (const json5::value& entry : json5::array_view(part)) {
                json5::value kind;
                json5::value nodes;
                if (!member(entry, "kind", kind) || !kind.is_string() || !member(entry, "nodes", nodes) || !nodes.is_string()) {
                    throw std::runtime_error("a copied item is damaged");
                }
                CopiedItem item;
                item.kind = kind.get_c_str();
                if (item.kind != "shape" && item.kind != "group" && item.kind != "layer") {
                    throw std::runtime_error("a copied item is of an unknown kind '" + item.kind + "'");
                }
                json5::value from;
                if (member(entry, "from", from) && from.is_array()) {
                    item.hasFrom = true;
                    for (const json5::value& name : json5::array_view(from)) {
                        if (!name.is_string()) {
                            throw std::runtime_error("a copied item is damaged");
                        }
                        item.from.push_back(name.get_c_str());
                    }
                }
                if (withClips) {
                    item.clips = jitnodes::clipsFromText(nodes.get_c_str());
                    if (item.clips.empty()) {
                        throw std::runtime_error("a copied item has no nodes");
                    }
                }
                out.items.push_back(std::move(item));
            }
            if (member(root, "document", part) && part.is_string()) {
                out.document = part.get_c_str();
            }
            if (withClips && member(root, "symbols", part) && part.is_array()) {
                for (const json5::value& entry : json5::array_view(part)) {
                    json5::value nodes, uid;
                    if (!member(entry, "nodes", nodes) || !nodes.is_string()) {
                        throw std::runtime_error("a copied symbol is damaged");
                    }
                    std::vector<jitnodes::NodeClip> clips = jitnodes::clipsFromText(nodes.get_c_str());
                    if (clips.size() != 1) {
                        throw std::runtime_error("a copied symbol is damaged");
                    }
                    const bool numbered = member(entry, "uid", uid) && uid.is_number() && uid.get<double>() >= 0.0 && uid.get<double>() < 4294967296.0;
                    out.symbols.push_back({std::move(clips.front()), numbered ? std::uint32_t(uid.get<double>()) : 0u});
                }
            }
            if (withClips && member(root, "pictures", part) && part.is_array()) {
                for (const json5::value& entry : json5::array_view(part)) {
                    json5::value name, bytes, width, height;
                    if (!member(entry, "bytes", bytes) || !bytes.is_string()) {
                        continue;
                    }
                    std::optional<std::string> decoded = decodeBase64(bytes.get_c_str());
                    if (!decoded) {
                        throw std::runtime_error("a copied picture is damaged");
                    }
                    const auto sizeIn = [](const json5::value& side) { return side.is_number() && side.get<double>() >= 1.0 && side.get<double>() < 1e6 ? int(side.get<double>()) : 0; };
                    const int across = member(entry, "width", width) ? sizeIn(width) : 0, down = member(entry, "height", height) ? sizeIn(height) : 0;
                    out.pictures.push_back(pictures::add(std::move(*decoded), member(entry, "name", name) && name.is_string() ? name.get_c_str() : "", across, down));
                }
            }
            return true;
        }

        void grow(std::optional<BLBox>& box, const BLBox& by) {
            if (!box) {
                box = by;
                return;
            }
            *box = BLBox((std::min)(box->x0, by.x0), (std::min)(box->y0, by.y0), (std::max)(box->x1, by.x1), (std::max)(box->y1, by.y1));
        }

        unsigned byte(float channel) { return unsigned(std::lround(std::clamp(channel, 0.0f, 1.0f) * 255.0f)); }

        // Unties the swatch ties of `node` (and of what a subnet holds) that this document cannot honour: no swatch with that link, or one
        // of another colour than the row's.
        void checkSwatchTies(const std::vector<Palette>& palettes, jitnodes::Node& node) {
            if (auto* look = dynamic_cast<AppearanceNode*>(&node)) {
                look->editStops([&palettes](GradientStop& stop) {
                    const auto honours = [&stop](const Swatch& swatch) {
                        return swatch.link == stop.link && byte(swatch.r) == byte(stop.r) && byte(swatch.g) == byte(stop.g) && byte(swatch.b) == byte(stop.b);
                    };
                    const bool honoured = std::any_of(palettes.begin(), palettes.end(), [&honours](const Palette& palette) {
                        return std::any_of(palette.swatches.begin(), palette.swatches.end(), honours);
                    });
                    stop.link = honoured ? stop.link : 0;
                });
            }
            const std::vector<std::string> tags = node.tags();
            for (const std::string& tag : tags) {
                std::uint32_t link = 0;
                std::string group;
                if (!swatchlinks::parse(tag, link, group)) {
                    continue;
                }
                bool honoured = false;
                if (const auto* look = dynamic_cast<const AppearanceNode*>(&node); look != nullptr && group == swatchlinks::paintGroup) {
                    for (const Palette& palette : palettes) {
                        for (const Swatch& swatch : palette.swatches) {
                            honoured = honoured || (swatch.link == link && swatch.gradient && swatch.gradient->stops == look->stopsAt(0.0));
                        }
                    }
                }
                swatchlinks::Channels channels;
                if (swatchlinks::channels(node, group, channels)) {
                    for (const Palette& palette : palettes) {
                        for (const Swatch& swatch : palette.swatches) {
                            if (swatch.link == link && byte(swatch.r) == byte(node.baseFloat(channels.r)) &&
                                byte(swatch.g) == byte(node.baseFloat(channels.g)) && byte(swatch.b) == byte(node.baseFloat(channels.b))) {
                                honoured = true;
                            }
                        }
                    }
                }
                if (!honoured) {
                    swatchlinks::untie(node, group);
                }
            }
            if (jitnodes::Network* inner = node.isAssetInstance() ? nullptr : node.childNetwork()) {
                for (const jitnodes::NodeId id : inner->nodeIds()) {
                    checkSwatchTies(palettes, inner->node(id));
                }
            }
        }
    }

    namespace {

        // A copy of `node` without what differs between two copies of one node: the uid, the place in the graph view, swatch ties, and in
        // paths the name of the symbol it is in.
        std::unique_ptr<jitnodes::Node> plainCopy(const jitnodes::Node& node, const std::string& symbol, bool top) {
            std::unique_ptr<jitnodes::Node> copy = node.clone();
            copy->setUid(1);
            copy->setPosition(0.0f, 0.0f);
            std::vector<std::string> tags;
            for (const std::string& tag : copy->tags()) {
                if (tag.compare(0, 7, "swatch:") != 0 && !(top && tag.compare(0, 6, "label:") == 0)) {
                    tags.push_back(tag);
                }
            }
            copy->setTags(tags);
            copy->rewriteExpressions([&symbol](const std::string& expression) {
                const std::string start = "\"/" + symbol;
                std::string plain;
                for (std::size_t at = 0; at < expression.size();) {
                    const std::size_t end = at + start.size();
                    if (expression.compare(at, start.size(), start) == 0 && end < expression.size() && (expression[end] == '/' || expression[end] == '"')) {
                        plain += "\"/symbol";
                        at = end;
                    } else {
                        plain += expression[at++];
                    }
                }
                return plain;
            });
            return copy;
        }

        // Whether two networks hold the same nodes by name, wired the same.
        bool sameContents(const jitnodes::Network& a, const std::string& symbolA, const jitnodes::Network& b, const std::string& symbolB) {
            const auto nameOf = [](const jitnodes::Network& net, jitnodes::NodeId id) { return id != jitnodes::invalidNodeId && net.hasNode(id) ? net.node(id).name() : std::string(); };
            if (a.nodeCount() != b.nodeCount() || nameOf(a, a.displayNode()) != nameOf(b, b.displayNode())) {
                return false;
            }
            for (const jitnodes::NodeId id : a.nodeIds()) {
                const jitnodes::NodeId other = b.findNode(a.node(id).name());
                if (other == jitnodes::invalidNodeId || a.node(id).typeName() != b.node(other).typeName() || a.node(id).inputCount() != b.node(other).inputCount() ||
                    !plainCopy(a.node(id), symbolA, false)->hasSameStateAs(*plainCopy(b.node(other), symbolB, false))) {
                    return false;
                }
                for (int input = 0; input < int(a.node(id).inputCount()); ++input) {
                    if (nameOf(a, a.inputOf(id, input)) != nameOf(b, b.inputOf(other, input))) {
                        return false;
                    }
                }
                const jitnodes::Network* inA = contentsOf(a.node(id));
                const jitnodes::Network* inB = contentsOf(b.node(other));
                if ((inA == nullptr) != (inB == nullptr) || (inA != nullptr && !sameContents(*inA, symbolA, *inB, symbolB))) {
                    return false;
                }
            }
            return true;
        }

        // "Star" and "Star 3" for "Star".
        bool isNumbered(const std::string& label, const std::string& of) {
            return label == of || (label.size() > of.size() + 1 && label.compare(0, of.size() + 1, of + " ") == 0 &&
                                   label.find_first_not_of("0123456789", of.size() + 1) == std::string::npos);
        }

    }

    std::vector<NodeRef> SketchDocument::symbolsWithin(const std::vector<NodeRef>& items) const {
        std::vector<NodeRef> found;
        std::set<NodeRef> seen;
        std::function<void(const NodeRef&)> visit;
        const std::function<void(const jitnodes::Network&, std::uint32_t)> walk = [&](const jitnodes::Network& net, std::uint32_t scope) {
            for (const jitnodes::NodeId id : net.nodeIds()) {
                visit(NodeRef(scope, id));
            }
        };
        visit = [&](const NodeRef& ref) {
            const NodeRef symbol = node(ref).typeName() == jitnodes::instanceNodeType ? definitionOf(ref) : kNoNode;
            if (symbol.valid() && seen.insert(symbol).second) {
                walk(*contentsOf(node(symbol)), scopeOfSubnet(symbol));
                found.push_back(symbol);
            } else if (const jitnodes::Network* inner = contentsOf(node(ref))) {
                walk(*inner, scopeOfSubnet(ref));
            }
        };
        for (const NodeRef& item : items) {
            visit(item);
        }
        return found;
    }

    void SketchDocument::pasteSymbol(const jitnodes::NodeClip& clip, std::uint32_t uid, bool sameDocument, jitnodes::ChainMoves& moves) {
        const jitnodes::NodeChain was{clip.name};
        if (sameDocument) {
            for (const NodeRef& symbol : symbols()) {
                if (uid != 0 && node(symbol).uid() == uid) {
                    moves[was] = {node(symbol).name()};
                    return;
                }
            }
        }
        const NodeRef added(0, jitnodes::pasteNodes(network(), {clip}).front());
        requireSymbol(added);
        moves[was] = {node(added).name()};
        std::vector<jitnodes::PathLink> links;
        for (jitnodes::PathLink& link : jitnodes::pathLinksOf(network(), added.id, was)) {
            if (!link.target.empty() && jitnodes::findChain(network(), jitnodes::movedChain(link.target, moves)).first != nullptr) {
                links.push_back(std::move(link));
            }
        }
        reportRewrites(jitnodes::relinkPaths(network(), links, moves));

        const std::string label = objectLabel(node(added));
        const std::string wanted = node(added).tagValue(labelTagKey).value_or(clip.name);
        for (const NodeRef& symbol : symbols()) {
            if (symbol == added || !isNumbered(objectLabel(node(symbol)), wanted)) {
                continue;
            }
            if (plainCopy(node(added), node(added).name(), true)->hasSameStateAs(*plainCopy(node(symbol), node(symbol).name(), true)) &&
                sameContents(*contentsOf(node(added)), node(added).name(), *contentsOf(node(symbol)), node(symbol).name())) {
                network().removeNode(added.id);
                moves[was] = {node(symbol).name()};
                return;
            }
        }
        jitnodes::Node& kept = node(added);
        checkSwatchTies(palettes_, kept);
        const std::string free = freeSymbolLabel(wanted, added);
        if (free != label) {
            std::vector<std::string> tags;
            for (const std::string& tag : kept.tags()) {
                if (tag.compare(0, 6, "label:") != 0) {
                    tags.push_back(tag);
                }
            }
            if (free != kept.name()) {
                tags.push_back(std::string(labelTagKey) + ":" + free);
            }
            kept.setTags(tags);
        }
    }

    bool SketchDocument::isCopiedItems(const std::string& text) {
        std::string body;
        return bodyOf(text, body);
    }

    bool SketchDocument::copiedItemsBounds(const std::string& text, double& x0, double& y0, double& x1, double& y1) {
        CopiedItems copied;
        try {
            if (!readCopiedItems(text, copied, false) || !copied.hasBounds) {
                return false;
            }
        } catch (const std::exception&) {
            return false;
        }
        x0 = copied.bounds[0];
        y0 = copied.bounds[1];
        x1 = copied.bounds[2];
        y1 = copied.bounds[3];
        return true;
    }

    bool SketchDocument::itemsBounds(const std::vector<NodeRef>& items, double& x0, double& y0, double& x1, double& y1) {
        std::optional<BLBox> all;
        for (const std::optional<BLBox>& box : itemBoxes(items)) {
            if (box) {
                grow(all, *box);
            }
        }
        if (all) {
            x0 = all->x0;
            y0 = all->y0;
            x1 = all->x1;
            y1 = all->y1;
        }
        return all.has_value();
    }

    std::vector<std::optional<BLBox>> SketchDocument::itemBoxes(const std::vector<NodeRef>& items) {
        std::vector<std::optional<BLBox>> boxes(items.size());
        std::multimap<std::uint32_t, std::size_t> itemOfUid;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (!hasNode(items[i])) {
                continue;
            }
            if (dynamic_cast<const ObjectNode*>(&node(items[i])) != nullptr) {
                itemOfUid.emplace(node(items[i]).uid(), i);
                continue;
            }
            for (const NodeRef& part : shapeChainOf(*this, items[i])) {
                itemOfUid.emplace(node(part).uid(), i);
            }
        }
        const jitnodes::GeometryHandle drawn = itemOfUid.empty() ? nullptr : artworkOf(items);
        if (drawn == nullptr) {
            return boxes;
        }
        const ShapeGeometry shapeGeometry(*drawn);
        for (const jitnodes::ShapeRange& shape : drawn->shapes()) {
            if (shape.key.empty()) {
                continue;
            }
            std::set<std::size_t> in;
            for (const std::uint32_t uid : shownUids(std::string(shape.key))) {
                const auto [first, last] = itemOfUid.equal_range(uid);
                for (auto it = first; it != last; ++it) {
                    in.insert(it->second);
                }
            }
            if (in.empty()) {
                continue;
            }
            const BLPath path = shapeGeometry.outline(shape, 0.0, 0.0, 1.0);
            BLBox one;
            if (lights::isLight(*drawn, shape)) {
                const std::uint32_t point = drawn->primPoints(drawn->primitives()[shape.first]).front();
                one.x0 = one.x1 = double(drawn->x()[point]);
                one.y0 = one.y1 = double(drawn->y()[point]);
            } else if (path.is_empty() || path.get_bounding_box(&one) != BL_SUCCESS) {
                continue;
            }
            for (const std::size_t i : in) {
                grow(boxes[i], one);
            }
        }
        return boxes;
    }

    std::string SketchDocument::copyItems(const std::vector<NodeRef>& nodes, bool complete) {
        const std::set<NodeRef> wanted = topItems(nodes, false);
        if (wanted.empty()) {
            return std::string();
        }
        // Bottom first in the document's order: through the layers, and into each layer or group that is not copied whole.
        std::vector<NodeRef> ordered;
        const std::function<void(const NodeRef&)> collect = [&](const NodeRef& parent) {
            for (const NodeRef& item : itemsOf(parent)) {
                if (wanted.count(item) != 0) {
                    ordered.push_back(item);
                } else if (objecttree::asContainer(node(item)) != nullptr) {
                    collect(item);
                }
            }
        };
        collect(kNoNode);
        for (const NodeRef& symbol : symbols()) {
            collect(symbol);
        }

        json5::document out;
        json5::builder b(out);
        b.push_object();
        std::vector<NodeRef> drawn;
        for (const NodeRef& item : ordered) {
            drawn.push_back(dynamic_cast<const ObjectNode*>(&node(item)) != nullptr ? item : shapeOf(*this, item));
        }
        double x0 = 0.0;
        double y0 = 0.0;
        double x1 = 0.0;
        double y1 = 0.0;
        if (itemsBounds(drawn, x0, y0, x1, y1)) {
            b.push_array();
            b += json5::value(x0);
            b += json5::value(y0);
            b += json5::value(x1);
            b += json5::value(y1);
            b["bounds"] = b.pop();
        }
        b.push_array();
        for (const NodeRef& item : ordered) {
            const jitnodes::Network& net = networkOf(item.scope);
            const jitnodes::Node& found = node(item);
            const bool object = dynamic_cast<const ObjectNode*>(&found) != nullptr;
            std::vector<jitnodes::NodeClip> clips;
            for (const NodeRef& part : object ? std::vector<NodeRef>{item} : shapeChainOf(*this, item)) {
                clips.push_back(jitnodes::copyNode(net, part.id));
            }
            b.push_object();
            b["kind"] = b.new_string(!object || found.hasTag(shapeTag) ? "shape" : found.hasTag(layerTag) ? "layer" : "group");
            b["nodes"] = b.new_string(jitnodes::clipsToText(clips));
            jitnodes::NodeChain from = jitnodes::nodeChain(net, item.id);
            from.pop_back();
            b.push_array();
            for (const std::string& name : from) {
                b += b.new_string(name);
            }
            b["from"] = b.pop();
            b += b.pop();
        }
        b["items"] = b.pop();
        std::map<std::string, PictureHandle> held;
        if (complete) {
            std::vector<NodeRef> all = symbolsWithin(ordered);
            if (!all.empty()) {
                b["document"] = b.new_string(std::to_string(graphToken()));
                b.push_array();
                for (const NodeRef& symbol : all) {
                    b.push_object();
                    b["uid"] = json5::value(double(node(symbol).uid()));
                    b["nodes"] = b.new_string(jitnodes::clipsToText({jitnodes::copyNode(network(), symbol.id)}));
                    b += b.pop();
                }
                b["symbols"] = b.pop();
            }
            all.insert(all.end(), ordered.begin(), ordered.end());
            held = embeddedPictures([&](const NodeRef& image) { return isWithin(image, all); });
        }
        if (!held.empty()) {
            b.push_array();
            for (const auto& [key, picture] : held) {
                if (picture == nullptr) {
                    continue;
                }
                b.push_object();
                b["name"] = b.new_string(picture->name());
                b["width"] = json5::value(double(picture->width()));
                b["height"] = json5::value(double(picture->height()));
                b["bytes"] = b.new_string(encodeBase64(picture->bytes()));
                b += b.pop();
            }
            b["pictures"] = b.pop();
        }
        b.pop();
        return std::string(kItemsMarker) + "\n" + jitnodes::tidyJson5(out);
    }

    SketchDocument::CutResult SketchDocument::cutItems(const std::vector<NodeRef>& nodes) {
        CutResult result;
        std::vector<NodeRef> cutting;
        for (const NodeRef& item : topItems(nodes, true)) {
            if (lockedWithin(item)) {
                ++result.skipped;
            } else {
                cutting.push_back(item);
            }
        }
        if (cutting.empty()) {
            return result;
        }
        result.text = copyItems(cutting);
        const std::size_t mark = undoStack().depth();
        result.cut = removeItems(cutting).removed;
        if (undoStack().depth() > mark) {
            const std::string removed = undoStack().undoDescription();   // "Delete" or "Delete 3 shapes"
            undoStack().mergeSince(mark, "Cut" + removed.substr(std::string("Delete").size()));
        }
        return result;
    }

    std::vector<NodeRef> SketchDocument::pasteItems(const std::string& text, const NodeRef& parent, float dx, float dy,
                                                    const std::string& description) {
        return pasteCopiedItems(text, parent, dx, dy, true, nullptr, description);
    }

    std::vector<NodeRef> SketchDocument::pasteCopiedItems(const std::string& text, const NodeRef& into, float dx, float dy, bool place,
                                                          jitnodes::ChainMoves* movesOut, const std::string& description) {
        CopiedItems copied;
        if (!readCopiedItems(text, copied, true) || copied.items.empty()) {
            return {};
        }
        const bool intoParent = std::any_of(copied.items.begin(), copied.items.end(), [](const CopiedItem& item) { return item.kind != "layer"; });
        NodeRef parent = into;
        ObjectNode* owner = nullptr;
        const bool intoNewLayer = intoParent && !parent.valid() && childrenOf().empty();
        if (intoParent && !intoNewLayer) {
            owner = hasNode(parent) ? objecttree::asContainer(node(parent)) : nullptr;
            if (owner == nullptr) {
                throw std::runtime_error("shapes and groups are pasted into a layer or group");
            }
            if (lockedWithin(parent)) {
                throw std::runtime_error("the layer or group to paste into is locked");
            }
        }

        const jitnodes::GraphSnapshot before = snapshotGraph();
        std::vector<NodeRef> pasted;
        std::size_t shapes = 0;
        std::size_t groups = 0;
        std::size_t layers = 0;
        std::map<jitnodes::Network*, std::map<std::string, std::string>> renames;
        std::map<jitnodes::Network*, std::vector<jitnodes::NodeId>> addedTo;
        jitnodes::ChainMoves moves;
        std::vector<jitnodes::PathLink> links;   // of the pasted nodes, read from where they were copied
        try {
            if (intoNewLayer) {
                parent = NodeRef(0, objecttree::addObject(network(), objecttree::ensureRootMerge(network()), layerTag, std::string()));
                owner = objecttree::asContainer(node(parent));
            }
            for (const CopiedSymbol& symbol : copied.symbols) {
                pasteSymbol(symbol.clip, symbol.uid, copied.document == std::to_string(graphToken()), moves);
            }
            for (const CopiedItem& item : copied.items) {
                const bool layer = item.kind == "layer";
                jitnodes::Network& net = layer ? network() : owner->network();
                const jitnodes::NodeId merge = layer ? objecttree::ensureRootMerge(net) : owner->mergeId();
                const std::uint32_t scope = layer ? 0 : scopeOfSubnet(parent);
                const std::vector<jitnodes::NodeId> added = jitnodes::pasteNodes(net, item.clips);
                for (const jitnodes::NodeId id : added) {
                    checkSwatchTies(palettes_, net.node(id));
                }
                const ObjectNode* object = dynamic_cast<const ObjectNode*>(&net.node(added.front()));
                const bool fits = item.kind == "shape" ? object == nullptr || object->isShape() : object != nullptr && object->hasTag(layer ? layerTag : groupTag);
                if (!fits) {
                    throw std::runtime_error("a copied " + item.kind + " holds something else");
                }
                std::vector<jitnodes::NodeId> order = objecttree::mergeInputs(net, merge);
                order.push_back(added.back());
                objecttree::setMergeInputs(net, merge, order);
                pasted.push_back(NodeRef(scope, added.front()));
                ++(item.kind == "shape" ? shapes : layer ? layers : groups);
                renames[&net][item.clips.front().name] = net.node(added.front()).name();
                addedTo[&net].insert(addedTo[&net].end(), added.begin(), added.end());
                if (item.hasFrom) {
                    const jitnodes::NodeChain into = layer ? jitnodes::NodeChain() : jitnodes::nodeChain(networkOf(parent.scope), parent.id);
                    for (std::size_t i = 0; i < added.size() && i < item.clips.size(); ++i) {
                        jitnodes::NodeChain source = item.from;
                        source.push_back(item.clips[i].name);
                        jitnodes::NodeChain target = into;
                        target.push_back(net.node(added[i]).name());
                        const std::vector<jitnodes::PathLink> found = jitnodes::pathLinksOf(net, added[i], source);
                        links.insert(links.end(), found.begin(), found.end());
                        moves[source] = target;
                    }
                }
            }
            // Expressions and parameter paths between items pasted together read the pasted ones.
            for (const auto& [net, ids] : addedTo) {
                for (const jitnodes::NodeId id : ids) {
                    net->rewriteReferences(id, renames[net]);
                }
            }
            // A path to something not pasted with it still reads that: the original, when it is still there; else it is left as written.
            std::vector<jitnodes::PathLink> kept;
            for (jitnodes::PathLink& link : links) {
                if (!link.target.empty() && jitnodes::findChain(network(), jitnodes::movedChain(link.target, moves)).first != nullptr) {
                    kept.push_back(std::move(link));
                }
            }
            reportRewrites(jitnodes::relinkPaths(network(), kept, moves));
            checkInstances(pasted);
            for (const NodeRef& text : texts()) {
                if (isPathText(text) && !textCurveOf(text).valid() && isWithin(text, pasted)) {
                    writeDetached(text);
                }
            }
            double mx = dx;
            double my = dy;
            double x0 = 0.0;
            double y0 = 0.0;
            double x1 = 0.0;
            double y1 = 0.0;
            if (!place) {
                mx = 0.0;
                my = 0.0;
            } else if (copied.hasBounds && itemsBounds(pasted, x0, y0, x1, y1)) {
                mx = copied.bounds[0] + double(dx) - x0;
                my = copied.bounds[1] + double(dy) - y0;
            }
            // What is left of an in-place paste is rounding: it does not give a shape a local transform of its own.
            mx = std::abs(mx) < 1e-3 ? 0.0 : mx;
            my = std::abs(my) < 1e-3 ? 0.0 : my;
            // After the merges are set: a shape's new local transform takes the generator's place in what consumes it.
            moveCopiesBy(pasted, float(mx), float(my));
        } catch (...) {
            if (movesOut == nullptr) {
                pendingRewrites_.clear();
            }
            restoreGraph(before);
            throw;
        }
        const std::size_t count = pasted.size();
        std::string step = description.empty() ? "Paste" : description;
        if (description.empty() && count > 1) {
            const char* kind = shapes == count ? " shapes" : groups == count ? " groups" : layers == count ? " layers" : " items";
            step += " " + std::to_string(count) + kind;
        }
        commitGraphEdit(before, step);
        if (movesOut != nullptr) {
            *movesOut = std::move(moves);
        } else {
            flushRewrites();
        }
        return pasted;
    }
}
