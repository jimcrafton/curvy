#pragma once

#include "curvy/document/noderef.h"

#include <newui/controllers.h>
#include <newui/items.h>
#include <newui/models.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class SketchDocument;
    class SelectionModel;

    // One row of the Outline panel's tree. Rows are a flat list in display order; a row is a child of the nearest earlier row one level up.
    // @reflect ignore=true
    struct OutlineRow {
        enum class Kind { Layer, Group, Shape, Node, Link };
        Kind kind = Kind::Node;
        std::size_t depth = 0;
        std::string text;
        std::string summary;   // muted, at the right: a node's type, how many items an object holds
        std::string icon;      // a resource path (icons/node-*.svg)
        std::string key;       // stays the same across rebuilds while the node does, so the panel keeps what was open
        NodeRef node;          // what a click selects
        bool chip = false;     // a shape's colour: its fill, else its stroke
        std::uint32_t chipColor = 0;
        double chipAlpha = 1.0;
        bool missingFont = false;   // a text drawn in a substitute for its font: marked
        bool toggles = false;  // a layer or group: the eye and the lock at the right
        bool hidden = false;   // bypassed (an object that is hidden)
        bool locked = false;
        bool active = false;   // the active layer
        bool dim = false;      // kept by the filter only because something under it matched
    };

    // Document view: the layers, top first, each holding its groups and shapes (top first); a shape row opens to the chain that makes it.
    std::vector<OutlineRow> outlineDocumentRows(SketchDocument& document, const SelectionModel& selection);
    // Flow view: from the document's sinks (the render node) down through each node's inputs; an object opens to its own network the same way.
    // A node used more than once shows in full the first time and as a Link row after that.
    std::vector<OutlineRow> outlineFlowRows(SketchDocument& document, const SelectionModel& selection);
    // The rows whose name or summary contains `filter` (case ignored), with the rows above them kept (and dimmed) so each still has its place.
    std::vector<OutlineRow> filterOutlineRows(const std::vector<OutlineRow>& rows, const std::string& filter);

    // What a press at `x` (from the row's left edge) on a row `width` wide hits.
    enum class OutlineHit { Row, Eye, Lock };
    OutlineHit outlineHitAt(const OutlineRow& row, float width, float x);

    // @reflect ignore=true
    class OutlineTreeModel : public newui::TreeModel {
    public:
        void setRows(std::vector<OutlineRow> rows);
        const std::vector<OutlineRow>& rows() const { return rows_; }
        const OutlineRow* rowAt(const std::vector<std::size_t>& path) const;
        std::vector<std::size_t> pathOf(std::size_t index) const;

        void clear() override { setRows({}); }
        bool empty() const override { return rows_.empty(); }
        std::size_t childCount(const std::vector<std::size_t>& path) const override;
        std::any value(const std::any& key = std::any()) override;

    private:
        // The row a path names, rows_.size() for the root; `valid` false when it names nothing.
        std::size_t indexOf(const std::vector<std::size_t>& path, bool& valid) const;

        std::vector<OutlineRow> rows_;
        std::vector<std::size_t> top_;
        std::vector<std::vector<std::size_t>> children_;
        std::vector<std::size_t> parent_;
        std::vector<std::size_t> position_;
    };

    // A row: the tree's glyph, icon and name, then at the right the summary, the colour chip and (layers and groups) the eye and the lock. The
    // active layer has an amber bar at its left; a hidden or dimmed row is drawn faint. Reflected, so the controller makes it by name.
    class OutlineTreeItem : public newui::TreeItem {
    public:
        OutlineTreeItem() = default;
        void paint(BLContext& ctx, const newui::Rect& rect, const std::vector<std::size_t>& path, newui::TreeController& controller) override;
    };

    // @reflect ignore=true
    class OutlineTreeController : public newui::TreeController {
    public:
        OutlineTreeController();
        std::optional<std::string> iconFor(const std::vector<std::size_t>& path) const override;
        float iconSize() const override { return 16.0f; }
        const OutlineTreeModel* outlineModel() const { return dynamic_cast<const OutlineTreeModel*>(model()); }
    };

}
