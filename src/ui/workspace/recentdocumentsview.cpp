#include "curvy/ui/workspace/recentdocumentsview.h"

#include "curvy/base/timetext.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/rootview.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kRowGap = 8.0f;        // between the last snapshot and +
        constexpr float kAddWidth = 24.0f;
        constexpr float kListWidth = 16.0f;
        constexpr float kEmptyWidth = 150.0f;  // "No recent documents"
        constexpr float kCardPad = 6.0f;
        constexpr float kCardGap = 8.0f;       // between the hovered snapshot and its preview card
        constexpr float kOvershoot = 1.2f;     // the preview spring's largest overshoot the dock leaves room for

        BLRgba32 rgb(std::uint32_t value, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(value, alpha)); }

        BLRoundRect roundRect(const Rect& r, float corner, float inset = 0.0f) {
            return BLRoundRect(r.left() + inset, r.top() + inset, r.width() - 2.0f * inset, r.height() - 2.0f * inset, (std::max)(0.0f, corner - inset));
        }

        // Two light greys in 4 px squares: what shows through a transparent page.
        const BLImage& checker() {
            static const BLImage image = [] {
                BLImage made(8, 8, BL_FORMAT_PRGB32);
                BLContext ctx(made);
                ctx.fill_all(BLRgba32(0xFFFFFFFFu));
                ctx.set_fill_style(BLRgba32(0xFFE2E2E2u));
                ctx.fill_rect(BLRect(0, 0, 4, 4));
                ctx.fill_rect(BLRect(4, 4, 4, 4));
                ctx.end();
                return made;
            }();
            return image;
        }

        float textWidth(BLFont& font, const std::string& text) {
            BLGlyphBuffer glyphs;
            glyphs.set_utf8_text(text.c_str(), text.size());
            font.shape(glyphs);
            BLTextMetrics metrics;
            font.get_text_metrics(glyphs, metrics);
            return float(metrics.advance.x);
        }

        // `text` centred on centerX with its baseline at y.
        void centredText(BLContext& ctx, const Font& font, float centerX, float y, const std::string& text, std::uint32_t color) {
            BLFont* blFont = font.blFont();
            if (blFont == nullptr || !blFont->is_valid() || text.empty()) {
                return;
            }
            const float width = textWidth(*blFont, text);
            ctx.set_fill_style(rgb(color));
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(double(centerX - width / 2.0f), double(y))), *blFont, text.c_str(), text.size());
        }

        void paintTile(BLContext& ctx, const Rect& frame, float corner, const RecentDocumentEntry& entry, bool hovered) {
            const Theme& theme = Theme::current();
            paintRecentSnapshot(ctx, frame, corner, entry.snapshot, true);
            ctx.set_stroke_width(entry.current ? 2.0 : 1.0);
            ctx.set_stroke_style(rgb(entry.current ? theme.accent : (hovered ? theme.textMuted : theme.border)));
            const float width = entry.current ? 2.0f : 1.0f;
            ctx.stroke_round_rect(roundRect(frame, corner, width / 2.0f));
            if (entry.unsaved) {
                const float radius = 2.5f * frame.width() / DockMetrics().tileWidth;
                ctx.set_fill_style(rgb(theme.accent));
                ctx.fill_circle(BLCircle(frame.right() - radius - 2.0f, frame.top() + radius + 2.0f, radius));
            }
        }

    }

    void paintRecentSnapshot(BLContext& ctx, const Rect& frame, float corner, const BLImage& snapshot, bool cover) {
        const BLRoundRect shape = roundRect(frame, corner);
        if (snapshot.is_empty()) {
            ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));
            ctx.fill_round_rect(shape);
            return;
        }
        ctx.fill_round_rect(shape, BLPattern(checker(), BL_EXTEND_MODE_REPEAT, BLMatrix2D::make_translation(frame.left(), frame.top())));
        const float aspect = float(snapshot.width()) / float(snapshot.height());
        const Rect page = cover ? coverAspect(frame, aspect) : fitAspect(frame, aspect);
        const BLMatrix2D place(page.width() / snapshot.width(), 0.0, 0.0, page.height() / snapshot.height(), page.left(), page.top());
        ctx.fill_round_rect(shape, BLPattern(snapshot, BL_EXTEND_MODE_PAD, place));
    }

    // ---- RecentDocumentsDock ----

    RecentDocumentsDock::RecentDocumentsDock(const std::vector<RecentDocumentEntry>& entries) : entries_(entries) {
        setName("recentDocumentsDock");
        setRaised(true);
        setLayoutIgnored(true);
        connect(onMouseMove, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            pointAt(pt);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseEntered, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            pointAt(pt);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseLeft, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            close();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            const int index = dockIndexAt(tiles(), pt.x, metrics_);
            if (index >= 0) {
                onChosen(*this, index);
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    float RecentDocumentsDock::height(const DockMetrics& metrics) {
        return metrics.top + metrics.tileHeight * metrics.maxScale + kCardGap + (kPreviewSide + 2.0f * kCardPad + kCaption) * kOvershoot;
    }

    void RecentDocumentsDock::setCount(std::size_t count) {
        count_ = std::min(count, entries_.size());
        if (hovered_ >= int(count_)) {
            hovered_ = -1;
        }
        redraw();
    }

    std::vector<Rect> RecentDocumentsDock::tiles() const {
        return dockTileRects(count_, kSpread, pointerX_, magnify_.value, metrics_);
    }

    Rect RecentDocumentsDock::cardFor(const std::vector<Rect>& tiles) const {
        if (hovered_ < 0 || hovered_ >= int(tiles.size())) {
            return Rect();
        }
        const BLImage& snapshot = entries_[std::size_t(hovered_)].snapshot;
        const float aspect = snapshot.is_empty() ? 1.0f : float(snapshot.width()) / float(snapshot.height());
        const Rect page = fitAspect(Rect(0.0f, 0.0f, kPreviewSide, kPreviewSide), aspect);
        const float open = (std::max)(preview_.value, 0.0f);
        const float width = (page.width() + 2.0f * kCardPad) * open;
        const float height = (page.height() + 2.0f * kCardPad + kCaption) * open;
        const Rect& tile = tiles[std::size_t(hovered_)];
        return Rect(tile.left() + tile.width() / 2.0f - width / 2.0f, tile.bottom() + kCardGap, width, height);
    }

    Rect RecentDocumentsDock::previewCard() const {
        return cardFor(tiles());
    }

    void RecentDocumentsDock::open(float x) {
        pointerX_ = x;
        setVisible(true);
        magnify_.target = 1.0f;
        hovered_ = dockIndexAt(tiles(), x, metrics_);
        preview_.jumpTo(0.0f);
        preview_.target = hovered_ >= 0 ? 1.0f : 0.0f;
        animate();
    }

    void RecentDocumentsDock::close() {
        magnify_.target = 0.0f;
        preview_.target = 0.0f;
        animate();
    }

    void RecentDocumentsDock::finishAnimation() {
        if (timer_ != RunLoop::kInvalidTimerHandle) {
            RunLoop::current().cancelDelayed(timer_);
            timer_ = RunLoop::kInvalidTimerHandle;
        }
        redraw();
        magnify_.jumpTo(magnify_.target);
        preview_.jumpTo(preview_.target);
        if (magnify_.value == 0.0f) {
            hovered_ = -1;
            setVisible(false);
            if (View* row = parent()) {
                row->redraw();
            }
        }
        redraw();
    }

    void RecentDocumentsDock::pointAt(const Point& pt) {
        pointerX_ = pt.x;
        magnify_.target = 1.0f;
        if (pt.y <= metrics_.top + metrics_.tileHeight * metrics_.maxScale) {
            const int index = dockIndexAt(tiles(), pt.x, metrics_);
            if (index >= 0 && index != hovered_) {
                hovered_ = index;
                preview_.jumpTo(0.2f);
                preview_.target = 1.0f;
            }
        }
        animate();
    }

    void RecentDocumentsDock::animate() {
        redraw();
        if (timer_ != RunLoop::kInvalidTimerHandle) {
            return;
        }
        timer_ = RunLoop::current().postDelayed(this, std::chrono::milliseconds(16), [this]() { return tick(); });
    }

    bool RecentDocumentsDock::tick() {
        redraw();
        const bool magnifying = magnify_.step();
        const bool previewing = preview_.step();
        redraw();
        if (magnifying || previewing) {
            return false;
        }
        timer_ = RunLoop::kInvalidTimerHandle;
        if (magnify_.value == 0.0f) {
            hovered_ = -1;
            setVisible(false);
            if (View* row = parent()) {
                row->redraw();
            }
        }
        return true;
    }

    bool RecentDocumentsDock::hitsAt(const Point& localPt) const {
        const std::vector<Rect> rects = tiles();
        if (rects.empty()) {
            return false;
        }
        if (localPt.y < metrics_.top + metrics_.tileHeight && localPt.x >= rects.front().left() && localPt.x <= rects.back().right()) {
            return true;   // the row in the bar, gaps included, so the pointer moving along it keeps the dock open
        }
        for (const Rect& tile : rects) {
            if (tile.contains(localPt)) {
                return true;
            }
        }
        return preview_.value > 0.2f && cardFor(rects).contains(localPt);
    }

    void RecentDocumentsDock::paint(BLContext& ctx) {
        const Theme& theme = Theme::current();
        const std::vector<Rect> rects = tiles();
        const Rect card = cardFor(rects);
        if (!card.empty() && preview_.value > 0.01f) {
            const float open = preview_.value;
            ctx.set_fill_style(rgb(theme.bgSurface, 0xF2));
            ctx.fill_round_rect(roundRect(card, 8.0f));
            ctx.set_stroke_width(1.0);
            ctx.set_stroke_style(rgb(theme.border));
            ctx.stroke_round_rect(roundRect(card, 8.0f, 0.5f));
            const Rect page(card.left() + kCardPad * open, card.top() + kCardPad * open, card.width() - 2.0f * kCardPad * open,
                            card.height() - (2.0f * kCardPad + kCaption) * open);
            const RecentDocumentEntry& entry = entries_[std::size_t(hovered_)];
            paintRecentSnapshot(ctx, page, 4.0f * open, entry.snapshot, false);
            if (open > 0.85f) {
                ctx.save();
                ctx.clip_to_rect(BLRect(card.left(), card.top(), card.width(), card.height()));
                const float centerX = card.left() + card.width() / 2.0f;
                const float captionTop = card.bottom() - kCaption * open;
                centredText(ctx, uiFont(*this, 12.0f, true), centerX, captionTop + 16.0f, entry.name, theme.textPrimary);
                centredText(ctx, uiFont(*this, 11.0f), centerX, captionTop + 32.0f, savedAgoText(entry.saved, std::time(nullptr)), theme.textMuted);
                ctx.restore();
            }
        }
        for (std::size_t i = 0; i < rects.size(); ++i) {
            const float corner = metrics_.corner * rects[i].width() / metrics_.tileWidth;
            paintTile(ctx, rects[i], corner, entries_[i], int(i) == hovered_);
        }
    }

    void RecentDocumentsDock::beforeDestruction() {
        RunLoop::current().cancelPosts(this);
        timer_ = RunLoop::kInvalidTimerHandle;
        Control::beforeDestruction();
    }

    // ---- RecentDocumentsView ----

    RecentDocumentsView::RecentDocumentsView() {
        setName("recentDocuments");
        setVisible(true);
        dock_ = new RecentDocumentsDock(entries_);
        addChild(dock_);
        connect(dock_->onChosen, [this](RecentDocumentsDock&, int index) {
            choose(index);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onSizeChanged, [this](View&, const Size&) {
            placeDock();
            return SyncReturn(SyncReturn::Ignored);
        });
        auto pointed = [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (!dock_->isVisible() && indexAt(pt) >= 0) {
                dock_->open(pt.x - dock_->bounds().left());
                redraw();
            }
            return SyncReturn(SyncReturn::Handled);
        };
        connect(onMouseMove, pointed);
        connect(onMouseEntered, pointed);
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (addRect().contains(pt)) {
                const Rect r = addRect();
                onAddMenu(*this, localToScreen(Point(r.left(), r.bottom())));
            } else if (listRect().contains(pt)) {
                const Rect r = listRect();
                onListMenu(*this, localToScreen(Point(r.left(), r.bottom())));
            } else {
                choose(indexAt(pt));
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void RecentDocumentsView::setEntries(std::vector<RecentDocumentEntry> entries) {
        const bool sameCount = entries.size() == entries_.size();
        entries_ = std::move(entries);
        if (!sameCount && dock_->isVisible()) {
            dock_->close();
            dock_->finishAnimation();
        }
        placeDock();
        redraw();
    }

    std::size_t RecentDocumentsView::shownCount() const {
        const float room = bounds().width() - kRowGap - kAddWidth - kListWidth;
        const std::size_t fits = room <= metrics_.tileWidth ? 0 : std::size_t((room + metrics_.gap) / (metrics_.tileWidth + metrics_.gap));
        return (std::min)(fits, entries_.size());
    }

    float RecentDocumentsView::rowLeft() const {
        const std::size_t count = shownCount();
        const float row = count == 0 ? kEmptyWidth : dockRestWidth(count, metrics_);
        const float total = row + kRowGap + kAddWidth + kListWidth;
        return (std::max)(0.0f, (bounds().width() - total) / 2.0f);
    }

    Rect RecentDocumentsView::tileRect(std::size_t index) const {
        return Rect(rowLeft() + float(index) * (metrics_.tileWidth + metrics_.gap), metrics_.top, metrics_.tileWidth, metrics_.tileHeight);
    }

    Rect RecentDocumentsView::addRect() const {
        const std::size_t count = shownCount();
        const float row = count == 0 ? kEmptyWidth : dockRestWidth(count, metrics_);
        const float height = (std::min)(bounds().height(), 24.0f);
        return Rect(rowLeft() + row + kRowGap, (bounds().height() - height) / 2.0f, kAddWidth, height);
    }

    Rect RecentDocumentsView::listRect() const {
        const Rect add = addRect();
        return Rect(add.right(), add.top(), kListWidth, add.height());
    }

    int RecentDocumentsView::indexAt(const Point& localPt) const {
        const std::size_t count = shownCount();
        if (count == 0 || localPt.y < metrics_.top || localPt.y > metrics_.top + metrics_.tileHeight) {
            return -1;
        }
        return dockIndexAt(dockTileRects(count, rowLeft(), localPt.x, 0.0f, metrics_), localPt.x, metrics_);
    }

    void RecentDocumentsView::placeDock() {
        const std::size_t count = shownCount();
        dock_->setBounds(Rect(rowLeft() - RecentDocumentsDock::kSpread, 0.0f, dockRestWidth(count, metrics_) + 2.0f * RecentDocumentsDock::kSpread,
                              RecentDocumentsDock::height(metrics_)));
        dock_->setCount(count);
    }

    void RecentDocumentsView::choose(int index) {
        if (index >= 0 && index < int(entries_.size())) {
            onOpen(*this, entries_[std::size_t(index)].path);
        }
    }

    void RecentDocumentsView::paint(BLContext& ctx) {
        const Theme& theme = Theme::current();
        const std::size_t count = shownCount();
        if (count == 0) {
            const Rect add = addRect();
            centredText(ctx, uiFont(*this, 12.0f), add.left() - kRowGap - kEmptyWidth / 2.0f, add.top() + add.height() / 2.0f + 4.0f,
                        "No recent documents", theme.textMuted);
        } else if (!dock_->isVisible()) {
            for (std::size_t i = 0; i < count; ++i) {
                paintTile(ctx, tileRect(i), metrics_.corner, entries_[i], false);
            }
        }
        ctx.set_stroke_style(rgb(theme.iconNeutral));
        ctx.set_stroke_width(1.5);
        const Rect add = addRect();
        const double cx = add.left() + add.width() / 2.0f;
        const double cy = add.top() + add.height() / 2.0f;
        ctx.stroke_line(cx - 5.0, cy, cx + 5.0, cy);
        ctx.stroke_line(cx, cy - 5.0, cx, cy + 5.0);
        const Rect list = listRect();
        const double lx = list.left() + list.width() / 2.0f;
        BLPath caret;
        caret.move_to(lx - 4.0, cy - 2.0);
        caret.line_to(lx + 4.0, cy - 2.0);
        caret.line_to(lx, cy + 3.0);
        caret.close();
        ctx.set_fill_style(rgb(theme.iconNeutral));
        ctx.fill_path(caret);
    }

}
