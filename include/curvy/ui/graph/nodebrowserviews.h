#pragma once

#include "curvy/ui/graph/nodeicons.h"

#include <newui/delegate.h>
#include <newui/geometry.h>
#include <newui/subview.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The parts of the node browser card (NodeBrowserCard) that are drawn in code. Each sits in a placeholder view of Resources/nodeBrowser.newui,
// which owns it; the card keeps plain pointers and fills them.

namespace curvy {

    // The category column: All, the catalogue's categories and Other, each with its icon and how many types it holds; one is picked.
    // @reflect ignore=true
    class NodeCategoryList : public newui::SubView {
    public:
        struct Row {
            std::string id;      // empty for All
            std::string label;
            std::size_t count = 0;
            std::uint32_t color = 0;
            NodeIconSource icon;
        };

        NodeCategoryList();
        void setRows(std::vector<Row> rows, const std::string& picked);
        const std::vector<Row>& rows() const { return rows_; }
        const std::string& picked() const { return picked_; }
        // The row at a point of this view; -1 for none.
        int rowAt(const newui::Point& pt) const;

        newui::Delegate<NodeCategoryList, const std::string&> onPicked;

        void paint(BLContext& ctx) override;

    private:
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);

        std::vector<Row> rows_;
        std::string picked_;
    };

    // The results: one-line rows (the list view) or icon tiles (the tile view), one picked, scrolled to keep it in sight. A press picks, a
    // double click chooses, and a press dragged out of the view and let go there drops the type (onDropped, in this view's coordinates).
    // @reflect ignore=true
    class NodeResultsView : public newui::SubView {
    public:
        enum class Mode { list, tiles };
        struct Item {
            std::string type;
            std::string label;
            std::string categoryLabel;   // shown at the row's right end when showCategory is set
            std::uint32_t color = 0;
            NodeIconSource icon;
            bool asset = false;
            std::size_t labelAt = std::string::npos;   // where the searched text starts in the label, for lighting it
            std::size_t matchLength = 0;
            bool favourite = false;                    // shows a star
        };

        static constexpr float rowHeight = 26.0f;
        static constexpr float tileWidth = 96.0f;
        static constexpr float tileHeight = 78.0f;
        static constexpr float tileGap = 6.0f;

        NodeResultsView();
        void setItems(std::vector<Item> items, std::size_t picked, bool showCategory);
        const std::vector<Item>& items() const { return items_; }
        void setMode(Mode mode);
        Mode mode() const { return mode_; }
        // The picked item; items().size() when there is none.
        std::size_t picked() const { return picked_; }
        void pick(std::size_t index);
        // Up / Down: a row, or a row of tiles; Left / Right: a tile. Stays at the ends.
        void moveVertically(int delta);
        void moveHorizontally(int delta);
        // Tiles to a row in the tile view (1 in the list view).
        int columns() const;
        // The item at a point of this view; items().size() for none.
        std::size_t itemAt(const newui::Point& pt) const;
        float scroll() const { return scroll_; }
        // What the view says when it has no items.
        void setEmptyText(const std::string& text);
        // Marks one item a favourite or not, keeping the rest.
        void setFavourite(std::size_t index, bool favourite);

        newui::Delegate<NodeResultsView, std::size_t> onPicked;
        newui::Delegate<NodeResultsView, std::size_t> onActivated;
        // A right press on an item (it is picked first).
        newui::Delegate<NodeResultsView, std::size_t> onContextPressed;
        newui::Delegate<NodeResultsView, std::size_t, const newui::Point&> onDropped;

        void paint(BLContext& ctx) override;

    private:
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseMove(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseUp(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleDoubleClick(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleWheel(newui::View& sender, const newui::Point& pt, float delta);
        BLRect itemRect(std::size_t index) const;   // in content coordinates (before scrolling)
        float contentHeight() const;
        void scrollBy(float delta);
        void keepPickedInSight();
        void paintRow(BLContext& ctx, std::size_t index, const BLRect& r);
        void paintTile(BLContext& ctx, std::size_t index, const BLRect& r);

        std::vector<Item> items_;
        std::string emptyText_ = "No node matches";
        std::size_t picked_ = 0;
        bool showCategory_ = false;
        Mode mode_ = Mode::list;
        float scroll_ = 0.0f;
        std::size_t pressed_ = std::string::npos;
        newui::Point pressedAt_;
        bool dragging_ = false;
    };

    // The Recent row: a chip (icon and label) for each type added lately; a press on one chooses it.
    // @reflect ignore=true
    class NodeRecentRow : public newui::SubView {
    public:
        struct Chip {
            std::string type;
            std::string label;
            std::uint32_t color = 0;
            NodeIconSource icon;
            bool asset = false;
        };

        NodeRecentRow();
        void setChips(std::vector<Chip> chips);
        const std::vector<Chip>& chips() const { return chips_; }
        // The chip at a point of this view; -1 for none.
        int chipAt(const newui::Point& pt) const;

        newui::Delegate<NodeRecentRow, const std::string&> onPicked;

        void paint(BLContext& ctx) override;

    private:
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        std::vector<BLRect> chipRects() const;

        std::vector<Chip> chips_;
    };

    // One node's icon tile, filling the view (the detail pane's and the strip's).
    // @reflect ignore=true
    class NodeIconView : public newui::SubView {
    public:
        NodeIconView();
        void show(const NodeIconSource& icon, std::uint32_t color, bool asset);
        void clear();

        void paint(BLContext& ctx) override;

    private:
        NodeIconSource icon_;
        std::uint32_t color_ = 0;
        bool asset_ = false;
        bool shown_ = false;
    };

}
