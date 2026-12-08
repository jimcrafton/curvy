#include "curvy/ui/timeline/xsheetpanel.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/font.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        BLRgba32 colour(std::uint32_t rgb, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(rgb, alpha)); }

        void drawText(BLContext& ctx, const BLFont& font, double x, double centerY, const std::string& text, BLRgba32 fill) {
            const BLFontMetrics& metrics = font.metrics();
            const double baseline = centerY - (metrics.ascent + metrics.descent) * 0.5 + metrics.ascent;
            ctx.set_fill_style(fill);
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baseline)), font, text.c_str(), text.size());
        }

        std::string numberText(float value) {
            char text[32];
            std::snprintf(text, sizeof(text), "%g", std::round(double(value) * 100.0) / 100.0);
            return text;
        }

        const jitnodes::Keyframe* keyOn(const std::vector<jitnodes::Keyframe>& keys, int frame, double fps) {
            for (const jitnodes::Keyframe& key : keys) {
                if (std::fabs(key.time * fps - double(frame)) < 1e-6) {
                    return &key;
                }
            }
            return nullptr;
        }

        template <typename T>
        T* find(View& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("XsheetPanel: xsheetPanel.newui has no ") + name);
            }
            return found;
        }
    }

    // ---- the view ----

    XsheetView::XsheetView() {
        setName("xsheetCells");
        setVisible(true);
        setAcceptsFocus(true);
        setControlSize(ControlSize::Mini);
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            if ((buttons & mbmLeftButton) == 0 || !state_.documentOpen) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const std::optional<int> frame = frameAt(pt.y);
            if (!frame) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const std::optional<std::size_t> column = columnAt(pt.x);
            if (!column) {
                onFrameChosen(*this, *frame);
                return SyncReturn(SyncReturn::Handled);
            }
            typed_.clear();
            if ((keys & kmShift) != 0 && selection_ && selection_->column == *column && anchor_) {
                select(*column, (std::min)(*anchor_, *frame), (std::max)(*anchor_, *frame));
            } else {
                anchor_ = *frame;
                select(*column, *frame, *frame);
            }
            dragging_ = true;
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseMove, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (!dragging_ || !selection_ || !anchor_) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const float top = getClientBounds().top() + kHeaderHeight;
            const std::optional<int> frame = frameAt((std::max)(pt.y, top + 0.5f));
            const int at = frame.value_or(state_.range.last);
            select(selection_->column, (std::min)(*anchor_, at), (std::max)(*anchor_, at));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            dragging_ = false;
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onMouseWheel, [this](View&, const Point&, float delta) {
            scrollTo(scroll_ - delta * kRowHeight * 3.0f);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onKeyDown, [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            return SyncReturn(key(vk) ? SyncReturn::Handled : SyncReturn::Ignored);
        });
    }

    float XsheetView::contentHeight() const {
        return float(state_.range.last - state_.range.first + 1) * kRowHeight;
    }

    void XsheetView::scrollTo(float pixels) {
        const float room = (std::max)(contentHeight() - (getClientBounds().height() - kHeaderHeight), 0.0f);
        const float scroll = std::clamp(pixels, 0.0f, room);
        if (scroll != scroll_) {
            scroll_ = scroll;
            style().markDirty();
        }
    }

    float XsheetView::rowTop(int frame) const {
        return getClientBounds().top() + kHeaderHeight + float(frame - state_.range.first) * kRowHeight - scroll_;
    }

    float XsheetView::columnLeft(std::size_t column) const {
        return getClientBounds().left() + kFrameWidth + float(column) * kColumnWidth;
    }

    std::optional<int> XsheetView::frameAt(float y) const {
        const float below = y - (getClientBounds().top() + kHeaderHeight);
        if (below < 0.0f) {
            return std::nullopt;
        }
        const int frame = state_.range.first + int(std::floor((below + scroll_) / kRowHeight));
        return frame <= state_.range.last ? std::optional<int>(frame) : std::nullopt;
    }

    std::optional<std::size_t> XsheetView::columnAt(float x) const {
        const float right = x - (getClientBounds().left() + kFrameWidth);
        if (right < 0.0f) {
            return std::nullopt;
        }
        const std::size_t column = std::size_t(right / kColumnWidth);
        return column < columns_.size() ? std::optional<std::size_t>(column) : std::nullopt;
    }

    std::string XsheetView::cellText(std::size_t column, int frame) const {
        if (column >= columns_.size() || columns_[column].keyframes.empty() || state_.fps <= 0.0) {
            return std::string();
        }
        const XsheetColumn& shown = columns_[column];
        if (!shown.held) {
            const jitnodes::Keyframe* key = keyOn(shown.keyframes, frame, state_.fps);
            return key != nullptr ? numberText(key->value) : std::string();
        }
        const float value = jitnodes::evaluateKeyframes(shown.keyframes, double(frame) / state_.fps);
        const bool changes = frame == state_.range.first || keyOn(shown.keyframes, frame, state_.fps) != nullptr ||
                             jitnodes::evaluateKeyframes(shown.keyframes, double(frame - 1) / state_.fps) != value;
        return changes ? numberText(value) : std::string();
    }

    bool XsheetView::cellHolds(std::size_t column, int frame) const {
        return column < columns_.size() && columns_[column].held && !columns_[column].keyframes.empty() && cellText(column, frame).empty();
    }

    void XsheetView::select(std::size_t column, int first, int last) {
        if (column >= columns_.size()) {
            selection_.reset();
        } else {
            selection_ = Selection{column, std::clamp(first, state_.range.first, state_.range.last), std::clamp(last, state_.range.first, state_.range.last)};
        }
        style().markDirty();
    }

    void XsheetView::showColumns(std::vector<XsheetColumn> columns) {
        columns_ = std::move(columns);
        if (selection_ && selection_->column >= columns_.size()) {
            selection_.reset();
            typed_.clear();
        }
        style().markDirty();
    }

    void XsheetView::showState(const TimelineState& state) {
        const int before = state_.frame;
        state_ = state;
        scrollTo(scroll_);
        if (selection_) {
            select(selection_->column, selection_->first, selection_->last);
        }
        if (follow_ && state.frame != before) {
            reveal(state.frame);
        }
        style().markDirty();
    }

    void XsheetView::setFollowing(bool follow) {
        follow_ = follow;
        if (follow) {
            reveal(state_.frame);
        }
    }

    void XsheetView::reveal(int frame) {
        const Rect client = getClientBounds();
        const float top = rowTop(frame), first = client.top() + kHeaderHeight;
        if (top < first) {
            scrollTo(scroll_ - (first - top));
        } else if (top + kRowHeight > client.bottom()) {
            scrollTo(scroll_ + (top + kRowHeight - client.bottom()));
        }
    }

    bool XsheetView::key(std::uint32_t vk) {
        if (vk == vkEscape) {
            if (!typed_.empty()) {
                typed_.clear();
                style().markDirty();
            } else {
                onDone(*this);
            }
            return true;
        }
        if (!selection_) {
            return false;
        }
        char typed = 0;
        if (vk >= std::uint32_t(vkNumber0) && vk <= std::uint32_t(vkNumber9)) {
            typed = char('0' + (vk - std::uint32_t(vkNumber0)));
        } else if (vk == vkPeriod) {
            typed = '.';
        } else if (vk == vkHyphen) {
            typed = '-';
        }
        if (typed != 0) {
            typed_ += typed;
            style().markDirty();
            return true;
        }
        if (vk == vkBackSpace) {
            if (!typed_.empty()) {
                typed_.pop_back();
                style().markDirty();
            }
            return true;
        }
        if (vk == vkReturn) {
            if (typed_.empty()) {
                return true;
            }
            char* end = nullptr;
            const float value = std::strtof(typed_.c_str(), &end);
            const bool whole = end != nullptr && *end == '\0' && std::isfinite(value);
            typed_.clear();
            style().markDirty();
            if (whole) {
                onCellsTyped(*this, XsheetEdit{selection_->column, selection_->first, selection_->last, value});
            }
            return true;
        }
        if (vk == vkUpArrow || vk == vkDownArrow) {
            const int to = (vk == vkUpArrow ? selection_->first : selection_->last) + (vk == vkUpArrow ? -1 : 1);
            anchor_ = std::clamp(to, state_.range.first, state_.range.last);
            typed_.clear();
            select(selection_->column, *anchor_, *anchor_);
            reveal(*anchor_);
            return true;
        }
        return false;
    }

    void XsheetView::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.clip_to_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        ctx.set_fill_style(colour(theme.bgApp));
        ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        const Font font = uiFont(*this);
        BLFont* base = font.blFont();
        const bool text = base != nullptr && base->is_valid();
        const double fps = state_.fps > 0.0 ? state_.fps : 24.0;
        const int second = (std::max)(1, int(std::lround(fps)));
        const std::uint32_t alpha = state_.documentOpen ? 0xFF : 0x70;

        ctx.save();
        ctx.clip_to_rect(BLRect(client.left(), client.top() + kHeaderHeight, client.width(), (std::max)(client.height() - kHeaderHeight, 0.0f)));
        const std::optional<int> firstShown = frameAt(client.top() + kHeaderHeight + 0.5f);
        for (int frame = firstShown.value_or(state_.range.last + 1); state_.documentOpen && frame <= state_.range.last; ++frame) {
            const double top = rowTop(frame), cy = top + kRowHeight * 0.5;
            if (top > client.bottom()) {
                break;
            }
            if (frame == state_.frame) {
                ctx.set_fill_style(colour(theme.accent, 0x38));
                ctx.fill_rect(BLRect(client.left(), top, client.width(), kRowHeight));
            }
            const bool secondLine = (frame + 1) % second == 0;
            ctx.set_fill_style(colour(theme.border, secondLine ? 0xC0 : 0x40));
            ctx.fill_rect(BLRect(client.left(), top + kRowHeight - 1.0, client.width(), 1.0));
            if (text) {
                const std::string number = std::to_string(frame);
                drawText(ctx, *base, client.left() + 4.0, cy, number, colour(frame == state_.frame ? theme.accent : theme.textMuted));
            }
            for (std::size_t c = 0; c < columns_.size(); ++c) {
                const double left = columnLeft(c);
                if (left > client.right()) {
                    break;
                }
                const bool picked = selection_ && selection_->column == c && frame >= selection_->first && frame <= selection_->last;
                if (picked) {
                    ctx.set_fill_style(colour(theme.accent, 0x40));
                    ctx.fill_rect(BLRect(left, top, kColumnWidth, kRowHeight - 1.0));
                }
                if (picked && frame == selection_->first && !typed_.empty()) {
                    ctx.set_fill_style(colour(theme.bgSurface));
                    ctx.fill_rect(BLRect(left + 1.0, top + 1.0, kColumnWidth - 2.0, kRowHeight - 3.0));
                    if (text) {
                        drawText(ctx, *base, left + 4.0, cy, typed_ + "|", colour(theme.accent));
                    }
                    continue;
                }
                if (cellHolds(c, frame)) {
                    ctx.set_fill_style(colour(columns_[c].colour, 0xA0));
                    ctx.fill_rect(BLRect(left + kColumnWidth * 0.5 - 0.75, top, 1.5, kRowHeight));
                    continue;
                }
                const std::string cell = cellText(c, frame);
                if (text && !cell.empty()) {
                    ctx.save();
                    ctx.clip_to_rect(BLRect(left, top, kColumnWidth - 2.0, kRowHeight));
                    drawText(ctx, *base, left + 4.0, cy, cell, colour(columns_[c].held ? theme.textPrimary : theme.accent, alpha));
                    ctx.restore();
                }
            }
        }
        ctx.restore();

        ctx.set_fill_style(colour(theme.bgSurface));
        ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), kHeaderHeight));
        ctx.set_fill_style(colour(theme.border));
        ctx.fill_rect(BLRect(client.left(), client.top() + kHeaderHeight - 1.0, client.width(), 1.0));
        for (std::size_t c = 0; c <= columns_.size(); ++c) {
            const double left = columnLeft(c) - 1.0;
            ctx.set_fill_style(colour(theme.border, 0x80));
            ctx.fill_rect(BLRect(left, client.top(), 1.0, client.height()));
        }
        if (text) {
            drawText(ctx, *base, client.left() + 4.0, client.top() + kHeaderHeight * 0.5, "Fr", colour(theme.textMuted, alpha));
            for (std::size_t c = 0; c < columns_.size(); ++c) {
                const double left = columnLeft(c), cy = client.top() + kHeaderHeight * 0.5;
                ctx.set_fill_style(colour(columns_[c].colour, alpha));
                ctx.fill_round_rect(BLRoundRect(left + 4.0, cy - 4.0, 8.0, 8.0, 2.0));
                ctx.save();
                ctx.clip_to_rect(BLRect(left, client.top(), kColumnWidth - 2.0, kHeaderHeight));
                drawText(ctx, *base, left + 15.0, cy, columns_[c].title, colour(theme.textPrimary, alpha));
                ctx.restore();
            }
        }
        ctx.restore();
    }

    // ---- the panel ----

    XsheetPanel::XsheetPanel() : Panel("xsheet", "Xsheet") {
        View* loaded = Bundle::instance().loadView("xsheetPanel");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("XsheetPanel: Resources/xsheetPanel.newui did not load");
        }
        body().addChild(content_);
        box_ = find<View>(*content_, "xsheetPanelBox");
        caption_ = find<Label>(*content_, "xsheetCaption");
        caption_->setTextRole("MutedText");
        caption_->setText("");
        follow_ = find<Toggle>(*content_, "xsheetFollow");
        auto* host = find<SubView>(*content_, "xsheetView");
        view_ = new XsheetView();
        host->addChild(view_);
        view_->setBounds(Rect(0.0f, 0.0f, host->bounds().width(), host->bounds().height()));
        connect(host->onSizeChanged, [this](View&, const Size& size) {
            view_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            view_->scrollTo(view_->scroll());
            return SyncReturn::Ignored;
        });
        follow_->setChecked(view_->following());
        connect(follow_->onCheckedChanged, [this](Toggle& toggle) {
            view_->setFollowing(toggle.isChecked());
            return SyncReturn::Handled;
        });
        connect(body().onSizeChanged, [this](View&, const Size&) {
            const Rect area = body().bounds();
            const Rect all(0.0f, 0.0f, area.width(), area.height());
            content_->setBounds(all);
            box_->setBounds(all);
            body().setContentSize(Size(area.width(), area.height()));
            return SyncReturn::Ignored;
        });
        setPreferredBodyHeight(kDefaultBodyHeight);
    }

    void XsheetPanel::showColumns(std::vector<XsheetColumn> columns, const std::string& caption) {
        caption_->setText(caption);
        view_->showColumns(std::move(columns));
    }

}
