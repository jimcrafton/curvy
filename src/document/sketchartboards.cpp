#include "curvy/document/sketchdocument.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"

#include <algorithm>
#include <map>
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
