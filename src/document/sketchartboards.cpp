#include "curvy/document/sketchdocument.h"

#include "curvy/document/artboardsession.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"

#include <jitnodes/graph/serialize.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>

namespace curvy {

    using jitnodes::NodeId;

    namespace {

        void setChanged(std::map<std::string, float>& values, const char* name, double was, double wanted) {
            if (float(was) != float(wanted)) {
                values[name] = float(wanted);
            }
        }

        std::map<std::string, float> rectChanges(const Artboard& now, const BLRect& rect) {
            std::map<std::string, float> values;
            setChanged(values, "x", now.rect.x, rect.x);
            setChanged(values, "y", now.rect.y, rect.y);
            setChanged(values, "width", now.rect.w, (std::max)(rect.w, 1.0));
            setChanged(values, "height", now.rect.h, (std::max)(rect.h, 1.0));
            return values;
        }

        std::map<std::string, float> backgroundChanges(const Artboard& now, const newui::Color& color) {
            std::map<std::string, float> values;
            setChanged(values, "bgR", now.background.r, color.r);
            setChanged(values, "bgG", now.background.g, color.g);
            setChanged(values, "bgB", now.background.b, color.b);
            setChanged(values, "bgAlpha", now.background.a, color.a);
            return values;
        }

    }

    SketchDocument::SketchDocument() {
        const Artboard page;
        activeArtboard_ = artboards::add(network(), page.rect, page.background);
    }

    std::vector<NodeRef> SketchDocument::artboards() const {
        std::vector<NodeRef> refs;
        for (const NodeId id : artboards::idsOf(network())) {
            refs.push_back(NodeRef(id));
        }
        return refs;
    }

    void SketchDocument::requireArtboard(const NodeRef& node) const {
        if (node.scope != 0 || !artboards::isArtboard(network(), node.id)) {
            throw std::runtime_error("no such artboard");
        }
    }

    Artboard SketchDocument::artboard(const NodeRef& node) const {
        requireArtboard(node);
        return artboards::read(network(), node.id);
    }

    std::optional<NodeRef> SketchDocument::artboardAt(const BLPoint& at) const {
        std::optional<NodeRef> top;
        for (const NodeRef& node : artboards()) {
            if (artboard(node).contains(at)) {
                top = node;
            }
        }
        return top;
    }

    BLPoint SketchDocument::rulerZero() const {
        const BLRect sheet = pageRect();
        return BLPoint(sheet.x + rulerOrigin_.x, sheet.y + rulerOrigin_.y);
    }

    Artboard SketchDocument::page() const {
        const NodeRef active = activeArtboard();
        return active.valid() ? artboards::read(network(), active.id) : Artboard();
    }

    NodeRef SketchDocument::activeArtboard() const {
        if (!artboards::isArtboard(network(), activeArtboard_)) {
            const std::vector<NodeId> all = artboards::idsOf(network());
            activeArtboard_ = all.empty() ? jitnodes::invalidNodeId : all.front();
        }
        return activeArtboard_ != jitnodes::invalidNodeId ? NodeRef(activeArtboard_) : NodeRef();
    }

    void SketchDocument::setActiveArtboard(const NodeRef& node) {
        requireUnlocked();
        requireArtboard(node);
        if (node == activeArtboard()) {
            return;
        }
        activeArtboard_ = node.id;
        pushArtboards(network(), activeArtboard_);
        updateAllViews();
        onActiveArtboardChanged(*this);
    }

    bool SketchDocument::graphIsEmpty() const {
        const std::vector<NodeId> ids = network().nodeIds();
        return std::all_of(ids.begin(), ids.end(), [&](NodeId id) { return artboards::isArtboard(network(), id); });
    }

    void SketchDocument::graphChanged() {
        pushArtboards(network(), activeArtboard().id);
        GraphDocument::graphChanged();
    }

    NodeRef SketchDocument::addArtboard(const BLRect& rect, const std::string& name) {
        requireUnlocked();
        const std::string label = name.empty() ? name : trimmedLabel(name);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        const NodeId id = artboards::add(network(), rect, Artboard().background, label);
        commitGraphEdit(before, "Add Artboard");
        return NodeRef(id);
    }

    void SketchDocument::removeArtboard(const NodeRef& node) {
        requireUnlocked();
        requireArtboard(node);
        removeGraphNodes({node}, "Remove Artboard");
    }

    void SketchDocument::renameArtboard(const NodeRef& node, const std::string& name) {
        requireUnlocked();
        requireArtboard(node);
        const std::string label = trimmedLabel(name);
        const jitnodes::GraphSnapshot before = snapshotGraph();
        artboards::setLabel(network(), node.id, label);
        commitGraphEdit(before, "Rename Artboard");
    }

    void SketchDocument::reorderArtboards(const std::vector<NodeRef>& order) {
        requireUnlocked();
        std::vector<NodeRef> given = order, all = artboards();
        std::sort(given.begin(), given.end());
        std::sort(all.begin(), all.end());
        if (given != all) {
            throw std::runtime_error("the new order must name every artboard once");
        }
        std::vector<NodeId> ids;
        for (const NodeRef& node : order) {
            ids.push_back(node.id);
        }
        const jitnodes::GraphSnapshot before = snapshotGraph();
        artboards::setOrder(network(), ids);
        commitGraphEdit(before, "Reorder Artboards");
    }

    void SketchDocument::editArtboard(const NodeRef& node, const std::map<std::string, float>& values, const std::string& description) {
        if (!values.empty()) {
            setGraphFloats(node, values, description);
        }
    }

    void SketchDocument::setArtboardRect(const NodeRef& node, const BLRect& rect) {
        requireUnlocked();
        editArtboard(node, rectChanges(artboard(node), rect), "Artboard Size");
    }

    void SketchDocument::setArtboardBackground(const NodeRef& node, const newui::Color& color) {
        requireUnlocked();
        editArtboard(node, backgroundChanges(artboard(node), color), "Artboard Background");
    }

    void SketchDocument::setArtboardBleed(const NodeRef& node, double bleed) {
        requireUnlocked();
        std::map<std::string, float> values;
        setChanged(values, "bleed", artboard(node).bleed, (std::max)(bleed, 0.0));
        editArtboard(node, values, "Artboard Bleed");
    }

    std::string SketchDocument::refuseArtboardRect(const NodeRef& node, const BLRect& rect) {
        const jitnodes::Node& artboardNode = this->node(node);
        for (const auto& [name, value] : rectChanges(artboard(node), rect)) {
            if (!artboardNode.expression(name).empty()) {
                return "the " + name + " of " + objectLabel(artboardNode) + " is driven by an expression";
            }
            if (const std::string why = refuseGraphFloat(node, name, value); !why.empty()) {
                return why;
            }
        }
        return std::string();
    }

    void SketchDocument::writeArtboardRect(const NodeRef& node, const BLRect& rect) {
        for (const auto& [name, value] : rectChanges(artboard(node), rect)) {
            writeGraphFloat(node, name, value);
        }
    }

    std::vector<NodeRef> SketchDocument::artworkOn(const NodeRef& node) {
        const Artboard board = artboard(node);
        std::vector<NodeRef> items;
        const std::function<void(const NodeRef&)> collect = [&](const NodeRef& parent) {
            for (const NodeRef& item : itemsOf(parent)) {
                if (objecttree::asContainer(this->node(item)) != nullptr && this->node(item).hasTag(layerTag)) {
                    collect(item);
                } else {
                    items.push_back(item);
                }
            }
        };
        collect(NodeRef());
        const std::vector<std::optional<BLBox>> boxes = itemBoxes(items);
        std::vector<NodeRef> on;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (boxes[i] && board.contains(BLPoint((boxes[i]->x0 + boxes[i]->x1) * 0.5, (boxes[i]->y0 + boxes[i]->y1) * 0.5))) {
                on.push_back(items[i]);
            }
        }
        return on;
    }

    void SketchDocument::moveArtboard(const NodeRef& node, double dx, double dy, bool withArtwork) {
        requireUnlocked();
        BLRect rect = artboard(node).rect;
        rect.x += dx;
        rect.y += dy;
        ArtboardSession session(*this);
        if (!session.begin(node, withArtwork ? artworkOn(node) : std::vector<NodeRef>()) || !session.preview(rect)) {
            const std::string why = session.message();
            session.cancel();
            throw std::runtime_error(why);
        }
        session.commit("Move Artboard");
    }

    SketchDocument::ArtboardCopy SketchDocument::duplicateArtboard(const NodeRef& node, double dx, double dy, bool withArtwork) {
        requireUnlocked();
        requireArtboard(node);
        const char* const description = "Duplicate Artboard";
        const std::size_t mark = undoStack().depth();
        ArtboardCopy copy;
        try {
            if (withArtwork) {
                copy.artwork = duplicateItems(artworkOn(node), 0.0f, 0.0f).copies;
            }
            std::set<std::string> taken;
            for (const NodeRef& other : artboards()) {
                taken.insert(objectLabel(this->node(other)));
            }
            const std::string base = objectLabel(this->node(node)) + " copy";
            std::string label = base;
            for (int number = 2; taken.count(label) != 0; ++number) {
                label = base + " " + std::to_string(number);
            }
            const jitnodes::GraphSnapshot before = snapshotGraph();
            try {
                std::vector<NodeId> order = artboards::idsOf(network());
                const NodeId id = jitnodes::pasteNode(network(), jitnodes::copyNode(network(), node.id));
                artboards::setLabel(network(), id, label);
                order.push_back(id);
                artboards::setOrder(network(), order);
                copy.artboard = NodeRef(id);
            } catch (...) {
                restoreGraph(before);
                throw;
            }
            commitGraphEdit(before, description);
            ArtboardSession session(*this);
            BLRect rect = artboard(copy.artboard).rect;
            rect.x += dx;
            rect.y += dy;
            if (!session.begin(copy.artboard, copy.artwork) || !session.preview(rect)) {
                const std::string why = session.message();
                session.cancel();
                throw std::runtime_error(why);
            }
            session.commit(description);
        } catch (...) {
            undoStack().rollbackTo(mark);
            throw;
        }
        undoStack().mergeSince(mark, description);
        return copy;
    }

    void SketchDocument::fitArtboardToArt(const NodeRef& node) {
        requireUnlocked();
        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
        if (!itemsBounds(artworkOn(node), x0, y0, x1, y1)) {
            throw std::runtime_error("there is no artwork on " + objectLabel(this->node(node)) + " to fit it to");
        }
        constexpr double slack = 1e-3;   // the artwork's box is not exact to the last digit
        x0 = std::floor(x0 + slack);
        y0 = std::floor(y0 + slack);
        const BLRect rect(x0, y0, std::ceil(x1 - slack) - x0, std::ceil(y1 - slack) - y0);
        if (const std::string why = refuseArtboardRect(node, rect); !why.empty()) {
            throw std::runtime_error(why);
        }
        editArtboard(node, rectChanges(artboard(node), rect), "Fit Artboard");
    }

    void SketchDocument::turnArtboard(const NodeRef& node) {
        requireUnlocked();
        const Artboard now = artboard(node);
        const BLRect rect(now.rect.x, now.rect.y, now.rect.h, now.rect.w);
        if (const std::string why = refuseArtboardRect(node, rect); !why.empty()) {
            throw std::runtime_error(why);
        }
        editArtboard(node, rectChanges(now, rect), "Turn Artboard");
    }

    BLRect SketchDocument::freeArtboardPlace(BLRect rect) const {
        const std::vector<NodeRef> boards = artboards();
        for (std::size_t i = 0; i < boards.size();) {
            const BLRect other = artboard(boards[i]).rect;
            const bool overlaps = rect.x < other.x + other.w && other.x < rect.x + rect.w && rect.y < other.y + other.h && other.y < rect.y + rect.h;
            if (overlaps) {
                rect.x = other.x + other.w + kArtboardGap;
                i = 0;
            } else {
                ++i;
            }
        }
        return rect;
    }

    void SketchDocument::setPageSize(float width, float height) {
        requireUnlocked();
        const NodeRef active = activeArtboard();
        const Artboard now = page();
        const BLRect rect(now.rect.x, now.rect.y, double(width), double(height));
        if (!active.valid()) {
            addPage(rect, now.background, "Page Size");
            return;
        }
        editArtboard(active, rectChanges(now, rect), "Page Size");
    }

    void SketchDocument::setPageColor(const newui::Color& color) {
        requireUnlocked();
        const NodeRef active = activeArtboard();
        const Artboard now = page();
        if (!active.valid()) {
            addPage(now.rect, color, "Page Color");
            return;
        }
        editArtboard(active, backgroundChanges(now, color), "Page Color");
    }

    void SketchDocument::addPage(const BLRect& rect, const newui::Color& color, const std::string& description) {
        const jitnodes::GraphSnapshot before = snapshotGraph();
        artboards::add(network(), rect, color);
        commitGraphEdit(before, description);
    }

}
