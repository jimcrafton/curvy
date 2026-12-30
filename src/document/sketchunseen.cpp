#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace curvy {

    namespace {

        GlyphsNode* glyphsAt(SketchDocument& document, const NodeRef& ref) {
            return document.hasNode(ref) ? dynamic_cast<GlyphsNode*>(&document.node(ref)) : nullptr;
        }

        // Whether nothing between the outlines and the picture works on their points, so that a box for a letter only looks different.
        bool drawnAsMade(const SketchDocument& document, const NodeRef& glyphs) {
            for (NodeRef at = glyphs; at.valid() && document.hasNode(at); at = document.parentOfScope(at.scope)) {
                if (at.scope == 0 && document.node(at).hasTag(symbolTag)) {
                    return false;   // drawn in its instances, from copies
                }
                std::vector<jitnodes::NodeId> next{at.id};
                const jitnodes::Network& network = document.networkOf(at.scope);
                while (!next.empty()) {
                    const std::vector<jitnodes::NodeId>& users = network.consumersOf(next.back());
                    next.pop_back();
                    for (const jitnodes::NodeId user : users) {
                        const std::string& type = network.node(user).typeName();
                        if (type == renderNodeType || type == proxyRenderNodeType) {
                            continue;
                        }
                        if (type != fillNodeType && type != strokeNodeType && type != "transform" && type != "merge") {
                            return false;
                        }
                        next.push_back(user);
                    }
                }
            }
            return true;
        }

    }

    void SketchDocument::leaveTextsUntilSeen() {
        unseen_ = Unseen();
        unseen_.mark = changesSince(0).mark;
        forEachTextNode([this](const NodeRef& text, bool inAsset) {
            const jitnodes::Network& chain = networkOf(text.scope);
            for (const jitnodes::NodeId user : inAsset || isPathKind(chain.node(text.id)) ? std::vector<jitnodes::NodeId>() : chain.consumersOf(text.id)) {
                const NodeRef ref(text.scope, user);
                GlyphsNode* glyphs = glyphsAt(*this, ref);
                if (glyphs != nullptr && drawnAsMade(*this, ref)) {
                    glyphs->setBoxes(true);
                    networkOf(ref.scope).markDirty(ref.id, false);
                    unseen_.glyphs.emplace(glyphs->uid(), ref);
                }
            }
        });
    }

    void SketchDocument::showText(std::uint32_t uid) {
        const auto found = unseen_.glyphs.find(uid);
        if (found == unseen_.glyphs.end()) {
            return;
        }
        const NodeRef ref = found->second;
        unseen_.glyphs.erase(found);
        GlyphsNode* glyphs = glyphsAt(*this, ref);
        if (glyphs != nullptr && glyphs->boxes()) {
            glyphs->setBoxes(false);
            networkOf(ref.scope).markDirty(ref.id, false);
        }
    }

    void SketchDocument::showTexts(const std::function<bool(const NodeRef& glyphs)>& which) {
        if (unseen_.glyphs.empty() || isLocked()) {
            return;
        }
        std::vector<std::uint32_t> uids;
        for (const auto& [uid, ref] : unseen_.glyphs) {
            if (!which || which(ref)) {
                uids.push_back(uid);
            }
        }
        for (const std::uint32_t uid : uids) {
            showText(uid);
        }
    }

    void SketchDocument::showTextsOf(const std::vector<NodeRef>& nodes) {
        if (unseen_.glyphs.empty() || nodes.empty()) {
            return;
        }
        std::set<NodeRef> wanted;
        for (const NodeRef& node : nodes) {
            const NodeRef item = itemOf(node);
            if (!item.valid() || dynamic_cast<const ObjectNode*>(&this->node(item)) == nullptr) {
                showTexts();   // a node that may stand for anything
                return;
            }
            wanted.insert(item);
        }
        showTexts([&](const NodeRef& glyphs) {
            for (NodeRef at = parentOfScope(glyphs.scope); at.valid() && hasNode(at); at = parentOfScope(at.scope)) {
                if (wanted.count(at) != 0) {
                    return true;
                }
            }
            return false;
        });
    }

    jitnodes::GeometryHandle SketchDocument::cook(const NodeRef& ref) {
        showTextsOf({ref});
        return GraphDocument::cook(ref);
    }

    jitnodes::GeometryHandle SketchDocument::artwork() {
        showTexts();
        return pageGeometryOf(network());
    }

    jitnodes::GeometryHandle SketchDocument::artworkOf(const std::vector<NodeRef>& nodes) {
        showTextsOf(nodes);
        return pageGeometryOf(network());
    }

    jitnodes::GeometryHandle SketchDocument::artworkIn(const BLRect& area) {
        if (unseen_.glyphs.empty() || isLocked()) {
            return pageGeometryOf(network());
        }
        const GraphChanges changes = changesSince(unseen_.mark);
        if (changes.mark != unseen_.mark) {
            unseen_.mark = changes.mark;
            unseen_.places.clear();
            unseen_.placed = nullptr;
            if (changes.everything || !changes.rewired.empty()) {
                showTexts([this](const NodeRef& glyphs) { return !drawnAsMade(*this, glyphs); });
            }
        }
        const jitnodes::GeometryHandle all = pageGeometryOf(network());
        if (all == nullptr || unseen_.glyphs.empty()) {
            return all;
        }
        if (all != unseen_.placed) {
            placeTexts(*all);
            unseen_.placed = all;
        }
        bool any = false;
        for (const Unseen::Place& place : unseen_.places) {
            if (place.box.x0 <= area.x + area.w && place.box.x1 >= area.x && place.box.y0 <= area.y + area.h && place.box.y1 >= area.y &&
                unseen_.glyphs.count(place.uid) != 0) {
                showText(place.uid);
                any = true;
            }
        }
        return any ? pageGeometryOf(network()) : all;
    }

    // Where the texts not seen yet are: a box for each run of shapes that one Glyphs node made.
    void SketchDocument::placeTexts(const jitnodes::Geometry& geometry) {
        unseen_.places.clear();
        const float* x = geometry.x();
        const float* y = geometry.y();
        std::string_view node;
        bool unseen = false;
        const std::vector<jitnodes::ShapeRange> shapes = geometry.shapes();
        for (const jitnodes::ShapeRange& shape : shapes) {
            const std::string_view key(shape.key);
            const std::string_view made = key.substr(0, key.find_first_of("#@"));
            if (made != node || made.empty()) {
                node = made;
                const std::vector<std::uint32_t> uids = uidsOfShapeKey(std::string(made));
                unseen = !uids.empty() && unseen_.glyphs.count(uids.back()) != 0;
                if (unseen) {
                    unseen_.places.push_back({uids.back(), BLBox(1e300, 1e300, -1e300, -1e300)});
                }
            }
            if (!unseen) {
                continue;
            }
            BLBox& box = unseen_.places.back().box;
            for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                const jitnodes::Primitive& primitive = geometry.primitives()[p];
                for (std::uint32_t i = primitive.start; i < primitive.start + primitive.count; ++i) {
                    box.x0 = (std::min)(box.x0, double(x[i]));
                    box.y0 = (std::min)(box.y0, double(y[i]));
                    box.x1 = (std::max)(box.x1, double(x[i]));
                    box.y1 = (std::max)(box.y1, double(y[i]));
                }
            }
        }
    }

}
