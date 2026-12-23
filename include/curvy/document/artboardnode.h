#pragma once

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/node.h>
#include <newui/color.h>

#include <blend2d/blend2d.h>

#include <string>
#include <vector>

namespace curvy {

    inline const char* const artboardNodeType = "curvyArtboard";
    // The key of an artboard node's tag "order:<n>": its place in the page order. Nodes without one come last, by id.
    inline const char* const artboardOrderKey = "order";

    // One artboard's values at one time: a rectangle of the document (points), its background (transparent when its alpha is 0) and the
    // bleed around it. A default one is the page of a graph that has no artboard.
    // @reflect ignore=true
    struct Artboard {
        jitnodes::NodeId node = jitnodes::invalidNodeId;
        BLRect rect = BLRect(0.0, 0.0, 612.0, 792.0);
        newui::Color background = newui::Color(1.0f, 1.0f, 1.0f, 1.0f);
        double bleed = 0.0;

        // The rectangle with the bleed around it: what an export writes.
        BLRect withBleed() const { return BLRect(rect.x - bleed, rect.y - bleed, rect.w + 2.0 * bleed, rect.h + 2.0 * bleed); }
        bool transparent() const { return background.a <= 0.0f; }
        // Whether a document point lies on it, the edges included.
        bool contains(const BLPoint& at) const {
            return at.x >= rect.x && at.y >= rect.y && at.x <= rect.x + rect.w && at.y <= rect.y + rect.h;
        }
        bool operator==(const Artboard& other) const {
            return node == other.node && rect.x == other.rect.x && rect.y == other.rect.y && rect.w == other.rect.w && rect.h == other.rect.h &&
                   background == other.background && bleed == other.bleed;
        }
        bool operator!=(const Artboard& other) const { return !(*this == other); }
    };

    // An artboard (docs/artboards-plan.md): a named rectangle of the root graph that a render or an export shows. It holds parameters only
    // (x, y, width, height, bgR bgG bgB bgAlpha, bleed), is wired to nothing and cooks to nothing; the render node reads it by name. Its name
    // for people is its label (objectLabel).
    // @reflect ignore=true
    class ArtboardNode : public jitnodes::Node {
    public:
        ArtboardNode();

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;
    };

    namespace artboards {

        bool isArtboard(const jitnodes::Network& root, jitnodes::NodeId id);
        // The artboards of a document's root network, in page order.
        std::vector<jitnodes::NodeId> idsOf(const jitnodes::Network& root);
        // The first artboard in page order with this label, else the one whose node has this name; invalidNodeId when there is none.
        jitnodes::NodeId named(const jitnodes::Network& root, const std::string& name);
        // The artboard's values at the network's current time. Changes nothing in the network. An expression that cannot be evaluated gives
        // the parameter's stored value. The size is at least 1 x 1 point.
        Artboard read(const jitnodes::Network& root, jitnodes::NodeId id);
        // Adds an artboard after the others, with no undo step. An empty label gives "Artboard <n>".
        jitnodes::NodeId add(jitnodes::Network& root, const BLRect& rect, const newui::Color& background, const std::string& label = std::string());
        // Gives the artboards these places, first to last.
        void setOrder(jitnodes::Network& root, const std::vector<jitnodes::NodeId>& order);
        // Names the node after `label` (made into an identifier, unique in the network) and keeps the label where the two differ.
        void setLabel(jitnodes::Network& root, jitnodes::NodeId id, const std::string& label);

    }

    void registerArtboardNode();

}
