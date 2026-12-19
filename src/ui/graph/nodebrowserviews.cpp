#include "curvy/ui/graph/nodebrowserviews.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {

        BLRgba32 rgb(std::uint32_t value, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(value, alpha)); }

        void text(BLContext& ctx, const Font& font, const std::string& s, double x, double baseline, BLRgba32 color) {
            BLFont* bl = font.blFont();
            if (bl == nullptr || !bl->is_valid() || s.empty()) {
                return;
            }
            ctx.set_fill_style(color);
            ctx.fill_utf8_text(pixelSnappedText(ctx, BLPoint(x, baseline)), *bl, s.c_str(), s.size());
        }

        double width(const Font& font, const std::string& s) { return s.empty() ? 0.0 : double(font.measureText(s).width); }

        // `label` with the part [at, at + length) in the accent; returns where the text ends.
        double litText(BLContext& ctx, const Font& font, const std::string& label, std::size_t at, std::size_t length, double x, double baseline,
                       BLRgba32 color) {
            if (at == std::string::npos || length == 0 || at + length > label.size()) {
                text(ctx, font, label, x, baseline, color);
                return x + width(font, label);
            }
            const std::string before = label.substr(0, at);
            const std::string lit = label.substr(at, length);
            const std::string after = label.substr(at + length);
            text(ctx, font, before, x, baseline, color);
            x += width(font, before);
            text(ctx, font, lit, x, baseline, rgb(Theme::current().accent));
            x += width(font, lit);
            text(ctx, font, after, x, baseline, color);
            return x + width(font, after);
        }

        constexpr std::uint32_t favouriteGold = 0xF2C94C;

        // A five-pointed star of outer radius `r` about (cx, cy), for a favourite.
        void paintStar(BLContext& ctx, double cx, double cy, double r) {
            BLPath star;
            for (int i = 0; i < 10; ++i) {
                const double angle = -1.5707963267948966 + double(i) * 0.6283185307179586;
                const double radius = (i % 2) == 0 ? r : r * 0.45;
                const double x = cx + std::cos(angle) * radius;
                const double y = cy + std::sin(angle) * radius;
                if (i == 0) {
                    star.move_to(x, y);
                } else {
                    star.line_to(x, y);
                }
            }
            star.close();
            ctx.set_fill_style(rgb(favouriteGold));
            ctx.fill_path(star);
        }

        // Cuts `s` to fit `room` pixels, ending it with "...".
        std::string fitted(const Font& font, const std::string& s, double room) {
            if (width(font, s) <= room) {
                return s;
            }
            std::string cut = s;
            while (!cut.empty() && width(font, cut + "...") > room) {
                while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) {
                    cut.pop_back();   // a whole UTF-8 sequence at a time
                }
                if (!cut.empty()) {
                    cut.pop_back();
                }
            }
            return cut + "...";
        }

    }

    // --- NodeCategoryList

    NodeCategoryList::NodeCategoryList() {
        setName("nodeBrowserCategoryList");
        onMouseDown.add(this, &NodeCategoryList::handleMouseDown);
    }

    void NodeCategoryList::setRows(std::vector<Row> rows, const std::string& picked) {
        rows_ = std::move(rows);
        picked_ = picked;
        style().markDirty();
    }

    int NodeCategoryList::rowAt(const Point& pt) const {
        const int row = int(std::floor((double(pt.y) - 4.0) / 22.0));
        return row >= 0 && row < int(rows_.size()) && pt.x >= 0.0f && pt.x <= getClientBounds().width() ? row : -1;
    }

    SyncReturn NodeCategoryList::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        const int row = rowAt(pt);
        if ((buttons & mbmLeftButton) == 0 || row < 0) {
            return SyncReturn::Handled;
        }
        picked_ = rows_[std::size_t(row)].id;
        style().markDirty();
        onPicked(*this, picked_);
        return SyncReturn::Handled;
    }

    void NodeCategoryList::paint(BLContext& ctx) {
        const Theme& theme = Theme::current();
        const Rect client = getClientBounds();
        const Font font = uiFont(*this, 12.0f);
        const Font countFont = uiFont(*this, 11.0f);
        ctx.set_fill_style(rgb(0x191919));
        ctx.fill_rect(BLRect(0.0, 0.0, client.width(), client.height()));
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const Row& row = rows_[i];
            const double y = 4.0 + 22.0 * double(i);
            if (row.id == picked_) {
                ctx.set_fill_style(rgb(0x2F3A4F));
                ctx.fill_rect(BLRect(0.0, y, client.width(), 22.0));
            }
            double x = 10.0;
            if (!row.id.empty()) {
                paintNodeIcon(ctx, BLRect(x, y + 3.0, 16.0, 16.0), row.icon, row.color, false);
                x += 22.0;
            }
            text(ctx, font, row.label, x, y + 15.5, rgb(theme.textPrimary));
            const std::string count = std::to_string(row.count);
            text(ctx, countFont, count, double(client.width()) - 10.0 - width(countFont, count), y + 15.0, rgb(theme.textMuted));
        }
    }

    // --- NodeResultsView

    NodeResultsView::NodeResultsView() {
        setName("nodeBrowserResultsView");
        onMouseDown.add(this, &NodeResultsView::handleMouseDown);
        onMouseMove.add(this, &NodeResultsView::handleMouseMove);
        onMouseUp.add(this, &NodeResultsView::handleMouseUp);
        onMouseDblClick.add(this, &NodeResultsView::handleDoubleClick);
        onMouseWheel.add(this, &NodeResultsView::handleWheel);
    }

    void NodeResultsView::setItems(std::vector<Item> items, std::size_t picked, bool showCategory) {
        items_ = std::move(items);
        picked_ = picked < items_.size() ? picked : 0;
        showCategory_ = showCategory;
        scroll_ = 0.0f;
        keepPickedInSight();
        style().markDirty();
    }

    void NodeResultsView::setMode(Mode mode) {
        if (mode == mode_) {
            return;
        }
        mode_ = mode;
        scroll_ = 0.0f;
        keepPickedInSight();
        style().markDirty();
    }

    void NodeResultsView::setEmptyText(const std::string& text) {
        emptyText_ = text;
        style().markDirty();
    }

    void NodeResultsView::setFavourite(std::size_t index, bool favourite) {
        if (index < items_.size()) {
            items_[index].favourite = favourite;
            style().markDirty();
        }
    }

    void NodeResultsView::pick(std::size_t index) {
        if (index >= items_.size() || index == picked_) {
            return;
        }
        picked_ = index;
        keepPickedInSight();
        style().markDirty();
        onPicked(*this, picked_);
    }

    void NodeResultsView::moveVertically(int delta) {
        if (items_.empty()) {
            return;
        }
        const long long next = std::clamp<long long>((long long)picked_ + (long long)delta * columns(), 0, (long long)items_.size() - 1);
        pick(std::size_t(next));
    }

    void NodeResultsView::moveHorizontally(int delta) {
        if (items_.empty() || mode_ != Mode::tiles) {
            return;
        }
        const long long next = std::clamp<long long>((long long)picked_ + delta, 0, (long long)items_.size() - 1);
        pick(std::size_t(next));
    }

    int NodeResultsView::columns() const {
        if (mode_ == Mode::list) {
            return 1;
        }
        const float room = getClientBounds().width() - 2.0f * tileGap;
        return std::max(1, int(std::floor((room + tileGap) / (tileWidth + tileGap))));
    }

    BLRect NodeResultsView::itemRect(std::size_t index) const {
        if (mode_ == Mode::list) {
            return BLRect(0.0, 4.0 + double(rowHeight) * double(index), getClientBounds().width(), rowHeight);
        }
        const int cols = columns();
        const double col = double(int(index) % cols);
        const double row = double(int(index) / cols);
        return BLRect(tileGap + col * (tileWidth + tileGap), tileGap + row * (tileHeight + tileGap), tileWidth, tileHeight);
    }

    float NodeResultsView::contentHeight() const {
        if (items_.empty()) {
            return 0.0f;
        }
        const BLRect last = itemRect(items_.size() - 1);
        return float(last.y + last.h) + (mode_ == Mode::list ? 4.0f : tileGap);
    }

    void NodeResultsView::scrollBy(float delta) {
        const float most = std::max(0.0f, contentHeight() - getClientBounds().height());
        scroll_ = std::clamp(scroll_ + delta, 0.0f, most);
        style().markDirty();
    }

    void NodeResultsView::keepPickedInSight() {
        if (picked_ >= items_.size()) {
            return;
        }
        const BLRect r = itemRect(picked_);
        const float height = getClientBounds().height();
        if (height <= 0.0f) {
            return;
        }
        if (float(r.y) < scroll_) {
            scroll_ = float(r.y) - (mode_ == Mode::list ? 4.0f : tileGap);
        } else if (float(r.y + r.h) > scroll_ + height) {
            scroll_ = float(r.y + r.h) - height + (mode_ == Mode::list ? 4.0f : tileGap);
        }
        scroll_ = std::max(0.0f, scroll_);
    }

    std::size_t NodeResultsView::itemAt(const Point& pt) const {
        const double y = double(pt.y) + double(scroll_);
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const BLRect r = itemRect(i);
            if (double(pt.x) >= r.x && double(pt.x) < r.x + r.w && y >= r.y && y < r.y + r.h) {
                return i;
            }
        }
        return items_.size();
    }

    SyncReturn NodeResultsView::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        pressed_ = std::string::npos;
        dragging_ = false;
        const std::size_t hit = itemAt(pt);
        if ((buttons & mbmRightButton) != 0 && hit < items_.size()) {
            pick(hit);
            onContextPressed(*this, hit);
            return SyncReturn::Handled;
        }
        if ((buttons & mbmLeftButton) == 0) {
            return SyncReturn::Handled;
        }
        if (hit < items_.size()) {
            pick(hit);
            pressed_ = hit;
            pressedAt_ = pt;
        }
        return SyncReturn::Handled;
    }

    SyncReturn NodeResultsView::handleMouseMove(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        if (pressed_ != std::string::npos && (buttons & mbmLeftButton) != 0 && !dragging_ &&
            std::hypot(double(pt.x - pressedAt_.x), double(pt.y - pressedAt_.y)) > 6.0) {
            dragging_ = true;
        }
        return SyncReturn::Handled;
    }

    SyncReturn NodeResultsView::handleMouseUp(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        const std::size_t pressed = pressed_;
        const bool dragged = dragging_;
        pressed_ = std::string::npos;
        dragging_ = false;
        if (dragged && pressed < items_.size()) {
            const Rect client = getClientBounds();
            const bool inside = pt.x >= 0.0f && pt.y >= 0.0f && pt.x <= client.width() && pt.y <= client.height();
            if (!inside) {
                onDropped(*this, pressed, pt);
            }
        }
        return SyncReturn::Handled;
    }

    SyncReturn NodeResultsView::handleDoubleClick(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        const std::size_t hit = itemAt(pt);
        if ((buttons & mbmLeftButton) != 0 && hit < items_.size()) {
            pick(hit);
            onActivated(*this, hit);
        }
        return SyncReturn::Handled;
    }

    SyncReturn NodeResultsView::handleWheel(View&, const Point&, float delta) {
        scrollBy(-delta * (mode_ == Mode::list ? rowHeight * 3.0f : tileHeight * 0.5f));
        return SyncReturn::Handled;
    }

    void NodeResultsView::paintRow(BLContext& ctx, std::size_t index, const BLRect& r) {
        const Theme& theme = Theme::current();
        const Item& item = items_[index];
        const bool picked = index == picked_;
        if (picked) {
            ctx.set_fill_style(rgb(0x2B2D33));
            ctx.fill_rect(r);
            ctx.set_fill_style(rgb(theme.accent));
            ctx.fill_rect(BLRect(r.x, r.y, 2.0, r.h));
        }
        paintNodeIcon(ctx, BLRect(r.x + 10.0, r.y + 3.0, 20.0, 20.0), item.icon, item.color, item.asset);
        const Font font = uiFont(*this, 12.0f, picked);
        const Font categoryFont = uiFont(*this, 11.0f);
        double right = r.x + r.w - 10.0;
        if (item.favourite) {
            paintStar(ctx, right - 6.0, r.y + r.h * 0.5, 6.0);
            right -= 18.0;
        }
        if (showCategory_ && !item.categoryLabel.empty()) {
            const double w = width(categoryFont, item.categoryLabel);
            text(ctx, categoryFont, item.categoryLabel, right - w, r.y + 17.0, rgb(0x6A6E78));
            right -= w + 10.0;
        }
        const std::string label = fitted(font, item.label, right - (r.x + 38.0));
        litText(ctx, font, label, label == item.label ? item.labelAt : std::string::npos, item.matchLength, r.x + 38.0, r.y + 17.5,
                rgb(theme.textPrimary));
    }

    void NodeResultsView::paintTile(BLContext& ctx, std::size_t index, const BLRect& r) {
        const Theme& theme = Theme::current();
        const Item& item = items_[index];
        if (index == picked_) {
            ctx.set_fill_style(rgb(0x2B2D33));
            ctx.fill_round_rect(BLRoundRect(r.x, r.y, r.w, r.h, 6.0));
            ctx.set_stroke_style(rgb(theme.accent));
            ctx.set_stroke_width(1.0);
            ctx.stroke_round_rect(BLRoundRect(r.x + 0.5, r.y + 0.5, r.w - 1.0, r.h - 1.0, 6.0));
        }
        paintNodeIcon(ctx, BLRect(r.x + (r.w - 40.0) * 0.5, r.y + 9.0, 40.0, 40.0), item.icon, item.color, item.asset);
        if (item.favourite) {
            paintStar(ctx, r.x + r.w - 10.0, r.y + 10.0, 6.0);
        }
        const Font font = uiFont(*this, 11.0f);
        const std::string label = fitted(font, item.label, r.w - 8.0);
        const double w = width(font, label);
        litText(ctx, font, label, label == item.label ? item.labelAt : std::string::npos, item.matchLength, r.x + (r.w - w) * 0.5, r.y + 66.0,
                rgb(theme.textPrimary));
    }

    void NodeResultsView::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        if (items_.empty()) {
            const Font font = uiFont(*this, 12.0f);
            text(ctx, font, emptyText_, 12.0, 24.0, rgb(Theme::current().textMuted));
            return;
        }
        ctx.save();
        ctx.clip_to_rect(BLRect(0.0, 0.0, client.width(), client.height()));
        for (std::size_t i = 0; i < items_.size(); ++i) {
            BLRect r = itemRect(i);
            r.y -= double(scroll_);
            if (r.y + r.h < 0.0 || r.y > double(client.height())) {
                continue;
            }
            if (mode_ == Mode::list) {
                paintRow(ctx, i, r);
            } else {
                paintTile(ctx, i, r);
            }
        }
        ctx.restore();
    }

    // --- NodeRecentRow

    NodeRecentRow::NodeRecentRow() {
        setName("nodeBrowserRecentChips");
        onMouseDown.add(this, &NodeRecentRow::handleMouseDown);
    }

    void NodeRecentRow::setChips(std::vector<Chip> chips) {
        chips_ = std::move(chips);
        style().markDirty();
    }

    std::vector<BLRect> NodeRecentRow::chipRects() const {
        const Font font = uiFont(*this, 12.0f);
        std::vector<BLRect> rects;
        double x = 0.0;
        const double room = getClientBounds().width();
        for (const Chip& chip : chips_) {
            const double w = 4.0 + 16.0 + 5.0 + width(font, chip.label) + 9.0;
            if (x + w > room) {
                break;
            }
            rects.push_back(BLRect(x, 0.0, w, 22.0));
            x += w + 6.0;
        }
        return rects;
    }

    int NodeRecentRow::chipAt(const Point& pt) const {
        const std::vector<BLRect> rects = chipRects();
        for (std::size_t i = 0; i < rects.size(); ++i) {
            const BLRect& r = rects[i];
            if (double(pt.x) >= r.x && double(pt.x) < r.x + r.w && double(pt.y) >= r.y && double(pt.y) < r.y + r.h) {
                return int(i);
            }
        }
        return -1;
    }

    SyncReturn NodeRecentRow::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        const int chip = chipAt(pt);
        if ((buttons & mbmLeftButton) != 0 && chip >= 0) {
            const std::string type = chips_[std::size_t(chip)].type;
            onPicked(*this, type);
        }
        return SyncReturn::Handled;
    }

    void NodeRecentRow::paint(BLContext& ctx) {
        const Theme& theme = Theme::current();
        const Font font = uiFont(*this, 12.0f);
        const std::vector<BLRect> rects = chipRects();
        const double top = std::max(0.0, (double(getClientBounds().height()) - 22.0) * 0.5);
        for (std::size_t i = 0; i < rects.size(); ++i) {
            const Chip& chip = chips_[i];
            BLRect r = rects[i];
            r.y += top;
            ctx.set_fill_style(rgb(theme.bgApp));
            ctx.fill_round_rect(BLRoundRect(r.x, r.y, r.w, r.h, 11.0));
            ctx.set_stroke_style(rgb(theme.border));
            ctx.set_stroke_width(1.0);
            ctx.stroke_round_rect(BLRoundRect(r.x + 0.5, r.y + 0.5, r.w - 1.0, r.h - 1.0, 11.0));
            paintNodeIcon(ctx, BLRect(r.x + 4.0, r.y + 3.0, 16.0, 16.0), chip.icon, chip.color, chip.asset);
            text(ctx, font, chip.label, r.x + 25.0, r.y + 15.5, rgb(theme.textPrimary));
        }
    }

    // --- NodeIconView

    NodeIconView::NodeIconView() {
        setName("nodeBrowserIcon");
    }

    void NodeIconView::show(const NodeIconSource& icon, std::uint32_t color, bool asset) {
        icon_ = icon;
        color_ = color;
        asset_ = asset;
        shown_ = true;
        style().markDirty();
    }

    void NodeIconView::clear() {
        shown_ = false;
        style().markDirty();
    }

    void NodeIconView::paint(BLContext& ctx) {
        if (!shown_) {
            return;
        }
        const Rect client = getClientBounds();
        const double side = std::min(client.width(), client.height());
        paintNodeIcon(ctx, BLRect(0.0, 0.0, side, side), icon_, color_, asset_);
    }

}
