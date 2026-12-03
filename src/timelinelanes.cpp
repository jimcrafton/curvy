#include "curvy/timelinelanes.h"

#include "curvy/theme.h"

#include <newui/font.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {
        BLRgba32 colour(std::uint32_t rgb, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(rgb, alpha)); }

        double baselineFor(const BLFont& font, double centerY) {
            const BLFontMetrics& metrics = font.metrics();
            return centerY - (metrics.ascent + metrics.descent) * 0.5 + metrics.ascent;
        }

        double textWidth(const BLFont& font, const std::string& text) {
            BLGlyphBuffer glyphs;
            glyphs.set_utf8_text(text.c_str(), text.size());
            font.shape(glyphs);
            BLTextMetrics metrics;
            font.get_text_metrics(glyphs, metrics);
            return metrics.advance.x;
        }

        void drawText(BLContext& ctx, const BLFont& font, double x, double centerY, const std::string& text, BLRgba32 fill) {
            ctx.set_fill_style(fill);
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baselineFor(font, centerY))), font, text.c_str(), text.size());
        }

        BLPath diamond(double cx, double cy, double half) {
            BLPath path;
            path.move_to(cx, cy - half);
            path.line_to(cx + half, cy);
            path.line_to(cx, cy + half);
            path.line_to(cx - half, cy);
            path.close();
            return path;
        }

        std::string valueLabel(float value) {
            char text[32];
            std::snprintf(text, sizeof(text), "%g", std::round(double(value) * 100.0) / 100.0);
            return text;
        }
    }

    // ---- shared ----

    TimelineRowsBase::TimelineRowsBase() {
        setVisible(true);
        connect(onMouseWheel, [this](View&, const Point&, float delta) {
            onScroll(*this, -delta * kRowHeight);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void TimelineRowsBase::show(const TimelineRowsShown* shown) {
        shown_ = shown;
        style().markDirty();
    }

    float TimelineRowsBase::rowTop(std::size_t row) const {
        return getClientBounds().top() + float(row) * kRowHeight - (shown_ != nullptr ? shown_->scroll : 0.0f);
    }

    std::size_t TimelineRowsBase::rowAt(float y) const {
        if (shown_ == nullptr) {
            return 0;
        }
        const float at = y - getClientBounds().top() + shown_->scroll;
        if (at < 0.0f) {
            return shown_->rows.size();
        }
        return (std::min)(std::size_t(at / kRowHeight), shown_->rows.size());
    }

    void TimelineRowsBase::paintStripes(BLContext& ctx) const {
        const Rect bounds = getClientBounds();
        const Theme& theme = Theme::current();
        for (std::size_t i = 0; shown_ != nullptr && i < shown_->rows.size(); ++i) {
            const float top = rowTop(i);
            if (i % 2 == 1 && top + kRowHeight > bounds.top() && top < bounds.bottom()) {
                ctx.set_fill_style(colour(theme.slot, 0x60));
                ctx.fill_rect(BLRect(bounds.left(), top, bounds.width(), kRowHeight));
            }
        }
    }

    // ---- headers ----

    TimelineHeaders::TimelineHeaders() {
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0 || shown_ == nullptr) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const std::size_t row = rowAt(pt.y);
            if (row < shown_->rows.size() && onTwirl(row, pt.x)) {
                onToggle(*this, row);
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    bool TimelineHeaders::onTwirl(std::size_t row, float x) const {
        if (shown_ == nullptr || row >= shown_->rows.size() || shown_->rows[row].kind == TimelineRowKind::Param ||
            shown_->rows[row].kind == TimelineRowKind::Document) {
            return false;
        }
        const float left = getClientBounds().left() + 4.0f + float(shown_->rows[row].depth) * kIndent;
        return x >= left - 4.0f && x < left + 16.0f;
    }

    void TimelineHeaders::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.set_fill_style(colour(theme.bgSurface));
        ctx.fill_rect(BLRect(bounds.left(), bounds.top(), bounds.width(), bounds.height()));
        ctx.clip_to_rect(BLRect(bounds.left(), bounds.top(), bounds.width(), bounds.height()));
        paintStripes(ctx);
        Font font = FontManager::getSystemFont(SystemUIFont::Message);
        BLFont* base = font.blFont();
        if (shown_ == nullptr || base == nullptr || !base->is_valid()) {
            ctx.restore();
            return;
        }
        const double right = bounds.right() - 8.0;
        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            const TimelineRow& row = shown_->rows[i];
            const double top = rowTop(i), cy = top + kRowHeight * 0.5;
            if (top + kRowHeight < bounds.top() || top > bounds.bottom()) {
                continue;
            }
            double x = bounds.left() + 4.0 + double(row.depth) * kIndent;
            if (row.kind == TimelineRowKind::Layer || row.kind == TimelineRowKind::Group) {
                BLPath twirl;
                if (row.open) {
                    twirl.move_to(x + 2.0, cy - 2.5);
                    twirl.line_to(x + 10.0, cy - 2.5);
                    twirl.line_to(x + 6.0, cy + 2.5);
                } else {
                    twirl.move_to(x + 3.5, cy - 4.0);
                    twirl.line_to(x + 8.5, cy);
                    twirl.line_to(x + 3.5, cy + 4.0);
                }
                twirl.close();
                ctx.set_fill_style(colour(theme.textMuted));
                ctx.fill_path(twirl);
                x += 16.0;
                ctx.set_fill_style(colour(row.colour));
                ctx.fill_round_rect(BLRoundRect(x, cy - 5.0, 10.0, 10.0, 2.0));
                x += 16.0;
            } else if (row.kind == TimelineRowKind::Param) {
                x += 16.0;
            }
            double labelRight = right;
            if (row.kind == TimelineRowKind::Param && i < shown_->values.size()) {
                const TimelineRowValue& value = shown_->values[i];
                if (value.keyState >= 0) {
                    const BLRgba32 mark = colour(value.keyState == 0 ? theme.textMuted : theme.accent);
                    const BLPath outline = diamond(right - 5.0, cy, 4.5);
                    if (value.keyState == 2) {
                        ctx.set_fill_style(mark);
                        ctx.fill_path(outline);
                    } else {
                        ctx.set_stroke_style(mark);
                        ctx.set_stroke_width(1.2);
                        ctx.stroke_path(outline);
                    }
                }
                const double valueRight = right - 16.0;
                const double width = textWidth(*base, value.text);
                const std::uint32_t valueColour = row.expression.empty() ? (value.keyState > 0 ? theme.accent : theme.textPrimary) : theme.expression;
                drawText(ctx, *base, valueRight - width, cy, value.text, colour(valueColour));
                labelRight = valueRight - width - 8.0;
            }
            ctx.save();
            ctx.clip_to_rect(BLRect(x, top, (std::max)(labelRight - x, 0.0), kRowHeight));
            drawText(ctx, *base, x, cy, row.label, colour(row.kind == TimelineRowKind::Param ? theme.textMuted : theme.textPrimary));
            ctx.restore();
        }
        ctx.restore();
    }

    // ---- lanes ----

    TimelineLanes::TimelineLanes() {
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            if (shown_ != nullptr && !shown_->state.documentOpen) {
                return SyncReturn(SyncReturn::Ignored);
            }
            if ((buttons & mbmRightButton) != 0) {   // the pen's barrel too
                gesture_ = Gesture::None;
                onRingRequested(*this, pt);
                return SyncReturn(SyncReturn::Handled);
            }
            if ((buttons & mbmLeftButton) == 0 || shown_ == nullptr) {
                return SyncReturn(SyncReturn::Ignored);
            }
            additive_ = (keys & kmShift) != 0;
            pressAt_ = pt;
            dragged_ = false;
            const std::size_t row = rowAt(pt.y);
            const std::optional<double> hit = row < shown_->rows.size() ? keyAt(row, pt.x) : std::nullopt;
            if (hit) {
                gesture_ = Gesture::DragKeys;
                pressFrame_ = *hit;
                onKeyPress(*this, TimelineKeyPress{row, *hit, additive_});
            } else {
                gesture_ = Gesture::Box;
                box_ = Rect(pt.x, pt.y, 0.0f, 0.0f);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseMove, [this](View&, const Point& pt, std::uint32_t, std::uint32_t keys) {
            if (gesture_ == Gesture::DragKeys) {
                if (!dragged_ && std::fabs(pt.x - pressAt_.x) < kDragSlop && std::fabs(pt.y - pressAt_.y) < kDragSlop) {
                    return SyncReturn(SyncReturn::Handled);   // still a tap
                }
                dragged_ = true;
                const TimelineScale at = scale();
                const double frame = double(at.range.first) + double(pt.x - at.left) / double(at.pixelsPerFrame);
                onKeyDrag(*this, TimelineKeyDrag{pressFrame_, frame, (keys & kmCtrl) != 0});
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture_ == Gesture::Box) {
                box_ = Rect((std::min)(pressAt_.x, pt.x), (std::min)(pressAt_.y, pt.y), std::fabs(pt.x - pressAt_.x), std::fabs(pt.y - pressAt_.y));
                style().markDirty();
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            const Gesture gesture = gesture_;
            gesture_ = Gesture::None;
            if (gesture == Gesture::DragKeys && !dragged_) {
                onKeyTap(*this, pressAt_);
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture == Gesture::DragKeys) {
                onKeyDragEnd(*this);
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture != Gesture::Box || shown_ == nullptr) {
                return SyncReturn(SyncReturn::Ignored);
            }
            TimelineBox picked;
            picked.additive = additive_;
            if (box_.width() >= 3.0f || box_.height() >= 3.0f) {
                const TimelineScale at = scale();
                const auto frameOf = [&at](float x) { return double(at.range.first) + double(x - at.left) / double(at.pixelsPerFrame); };
                picked.firstFrame = frameOf(box_.left() - kHitRadius);
                picked.lastFrame = frameOf(box_.right() + kHitRadius);
                picked.firstRow = rowAt(box_.top());
                const std::size_t last = rowAt(box_.bottom());
                picked.lastRow = last >= shown_->rows.size() && !shown_->rows.empty() ? shown_->rows.size() - 1 : last;
                picked.empty = picked.firstRow >= shown_->rows.size();
            }
            box_ = Rect();
            style().markDirty();
            onBoxSelect(*this, picked);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    std::optional<double> TimelineLanes::keyAt(std::size_t row, float x) const {
        if (shown_ == nullptr || row >= shown_->rows.size()) {
            return std::nullopt;
        }
        const TimelineRow& shown = shown_->rows[row];
        const TimelineScale at = scale();
        std::optional<double> best;
        float nearest = kHitRadius + 0.5f;
        const auto consider = [&](double frame) {
            const float distance = std::fabs(at.x(frame) - x);
            if (distance < nearest) {
                nearest = distance;
                best = frame;
            }
        };
        if (shown.kind == TimelineRowKind::Param) {
            for (const TimelineKey& key : shown.keys) {
                consider(key.frame);
            }
        } else {
            for (double frame : shown.keyFrames) {
                consider(frame);
            }
        }
        return best;
    }

    TimelineScale TimelineLanes::scale() const {
        return TimelineScale::fit(shown_ != nullptr ? shown_->state.range : FrameRange{}, getClientBounds().width(), kMargin);
    }

    void TimelineLanes::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.set_fill_style(colour(theme.bgApp));
        ctx.fill_rect(BLRect(bounds.left(), bounds.top(), bounds.width(), bounds.height()));
        ctx.clip_to_rect(BLRect(bounds.left(), bounds.top(), bounds.width(), bounds.height()));
        paintStripes(ctx);
        if (shown_ == nullptr || !shown_->state.documentOpen) {
            ctx.restore();
            return;
        }
        const TimelineScale at = scale();
        const TimelineState& state = shown_->state;
        Font font = FontManager::getSystemFont(SystemUIFont::Message);
        BLFont* base = font.blFont();
        const double rangeLeft = at.x(state.range.first), rangeRight = at.x(state.range.last);

        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            const TimelineRow& row = shown_->rows[i];
            const double top = rowTop(i), cy = top + kRowHeight * 0.5;
            if (top + kRowHeight < bounds.top() || top > bounds.bottom()) {
                continue;
            }
            if (row.kind != TimelineRowKind::Param) {
                if (row.kind != TimelineRowKind::Document) {
                    ctx.set_fill_style(colour(row.colour, 0x48));
                    ctx.fill_round_rect(BLRoundRect(rangeLeft, top + 3.0, (std::max)(rangeRight - rangeLeft, 2.0), kRowHeight - 6.0, 3.0));
                }
                ctx.set_fill_style(colour(theme.textMuted));
                for (double frame : row.keyFrames) {
                    ctx.fill_path(diamond(at.x(frame), cy, 3.5));
                }
                continue;
            }
            if (!row.expression.empty()) {
                const BLRoundRect track(rangeLeft, top + 5.0, (std::max)(rangeRight - rangeLeft, 2.0), kRowHeight - 10.0, 3.0);
                ctx.set_fill_style(colour(theme.expression, 0x30));
                ctx.fill_round_rect(track);
                ctx.set_stroke_style(colour(theme.expression, 0x90));
                ctx.set_stroke_width(1.0);
                ctx.stroke_round_rect(track);
                if (base != nullptr && base->is_valid()) {
                    drawText(ctx, *base, rangeLeft + 6.0, cy, "= " + row.expression, colour(theme.expression));
                }
                continue;
            }
            if (row.stepped) {
                for (std::size_t k = 0; k < row.keys.size(); ++k) {
                    const double from = (std::max)(double(at.x(row.keys[k].frame)), rangeLeft);
                    const double toFrame = k + 1 < row.keys.size() ? row.keys[k + 1].frame : double(state.range.last) + 1.0;
                    const double to = (std::min)(double(at.x(toFrame)), rangeRight + double(at.pixelsPerFrame));
                    if (to <= from) {
                        continue;
                    }
                    const bool current = double(state.frame) >= row.keys[k].frame && double(state.frame) < toFrame;
                    const BLRoundRect run(from + 0.5, top + 3.0, to - from - 1.0, kRowHeight - 6.0, 3.0);
                    ctx.set_fill_style(colour(row.colour, current ? 0xFF : 0xC0));
                    ctx.fill_round_rect(run);
                    if (base != nullptr && base->is_valid() && to - from > 14.0) {
                        ctx.save();
                        ctx.clip_to_rect(BLRect(run.x, run.y, run.w, run.h));
                        drawText(ctx, *base, from + 4.0, cy, valueLabel(row.keys[k].value), colour(theme.onAccent));
                        ctx.restore();
                    }
                }
                continue;
            }
            for (std::size_t k = 0; k + 1 < row.keys.size(); ++k) {
                const TimelineKey& a = row.keys[k];
                const TimelineKey& b = row.keys[k + 1];
                const double x0 = at.x(a.frame), x1 = at.x(b.frame);
                const bool holds = a.interp == jitnodes::KeyInterp::constant || a.value == b.value;
                if (holds) {
                    ctx.set_fill_style(colour(theme.textMuted, 0xA0));
                    for (double x = x0 + 6.0; x < x1 - 6.0; x += 6.0) {
                        ctx.fill_rect(BLRect(x, cy - 0.75, (std::min)(3.0, x1 - 6.0 - x), 1.5));
                    }
                } else {
                    ctx.set_fill_style(colour(theme.textMuted));
                    ctx.fill_rect(BLRect(x0, cy - 1.0, x1 - x0, 2.0));
                }
            }
            for (const TimelineKey& key : row.keys) {
                const double x = at.x(key.frame);
                const bool selected = shown_->selected.count(KeyRef{row.node, row.param, key.time}) != 0;
                ctx.set_fill_style(colour(selected ? theme.accent : theme.textPrimary));
                if (std::fabs(key.frame - double(state.frame)) < 0.5) {
                    ctx.set_stroke_style(colour(theme.accent));
                    ctx.set_stroke_width(1.5);
                    ctx.stroke_circle(BLCircle(x, cy, 8.0));
                }
                switch (key.interp) {
                    case jitnodes::KeyInterp::constant:
                        ctx.fill_rect(BLRect(x - 4.5, cy - 4.5, 9.0, 9.0));
                        break;
                    case jitnodes::KeyInterp::smooth:
                        ctx.fill_circle(BLCircle(x, cy, 5.0));
                        break;
                    case jitnodes::KeyInterp::linear:
                        ctx.fill_path(diamond(x, cy, 5.5));
                        break;
                }
            }
        }

        if (state.work) {
            ctx.set_fill_style(colour(0x000000, 0x50));
            const double from = at.x(state.work->first), to = at.x(state.work->last);
            ctx.fill_rect(BLRect(bounds.left(), bounds.top(), (std::max)(from - bounds.left(), 0.0), bounds.height()));
            ctx.fill_rect(BLRect(to, bounds.top(), (std::max)(double(bounds.right()) - to, 0.0), bounds.height()));
        }
        const double playX = std::floor(at.x(state.frame)) + 0.5;
        ctx.set_fill_style(colour(theme.accent));
        ctx.fill_rect(BLRect(playX - 0.5, bounds.top(), 1.0, bounds.height()));
        if (box_.width() > 0.0f || box_.height() > 0.0f) {
            const BLRect marquee(box_.left(), box_.top(), box_.width(), box_.height());
            ctx.set_fill_style(colour(theme.accent, 0x20));
            ctx.fill_rect(marquee);
            ctx.set_stroke_style(colour(theme.accent));
            ctx.set_stroke_width(1.0);
            ctx.stroke_rect(marquee);
        }
        ctx.restore();
    }

}
