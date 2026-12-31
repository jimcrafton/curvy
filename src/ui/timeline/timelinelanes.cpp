#include "curvy/ui/timeline/timelinelanes.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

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

        void drawText(BLContext& ctx, const BLFont& font, double x, double centerY, const std::string& text, BLRgba32 fill) {
            ctx.set_fill_style(fill);
            newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(x, baselineFor(font, centerY))), font, text);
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
            onScroll(*this, -delta / 120.0f * kRowHeight * 3.0f);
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
            if (row < shown_->rows.size() && onChip(row, pt.x)) {
                lastPressRow_.reset();
                onChipPressed(*this, row);
                return SyncReturn(SyncReturn::Handled);
            }
            if (row < shown_->rows.size() && shown_->curves && timelinecurves::isCurve(shown_->rows[row])) {
                const auto now = std::chrono::steady_clock::now();
                if (lastPressRow_ == row && now - lastPressAt_ <= kDoublePress) {
                    lastPressRow_.reset();
                    onCurveEditRequested(*this, row);
                } else {
                    lastPressRow_ = row;
                    lastPressAt_ = now;
                }
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    float TimelineHeaders::chipLeft(std::size_t row) const {
        return getClientBounds().left() + 4.0f + float(shown_->rows[row].depth) * kIndent + 1.0f;
    }

    bool TimelineHeaders::onChip(std::size_t row, float x) const {
        if (shown_ == nullptr || !shown_->curves || row >= shown_->rows.size() || !timelinecurves::isCurve(shown_->rows[row])) {
            return false;
        }
        const float left = chipLeft(row);
        return x >= left - 3.0f && x < left + 15.0f;
    }

    bool TimelineHeaders::onTwirl(std::size_t row, float x) const {
        if (shown_ == nullptr || row >= shown_->rows.size() || !opensOverParams(shown_->rows[row].kind)) {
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
        const Font font = uiFont(*this);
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
            if (opensOverParams(row.kind)) {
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
            } else if (row.kind == TimelineRowKind::Weights || row.kind == TimelineRowKind::Weight || row.kind == TimelineRowKind::Instance) {
                x += 16.0;
                ctx.set_fill_style(colour(row.colour, row.muted ? 0x60 : 0xFF));
                ctx.fill_round_rect(BLRoundRect(x, cy - 5.0, 10.0, 10.0, 2.0));
                x += 16.0;
            } else if (row.kind == TimelineRowKind::Param) {
                if (shown_->curves && timelinecurves::isCurve(row)) {
                    const CurveId id = timelinecurves::idOf(row);
                    const BLRgba32 ink = colour(row.expression.empty() ? timelinecurves::colourOf(row.param) : theme.expression);
                    const BLCircle chip(chipLeft(i) + 6.0, cy, 5.5);
                    if (shown_->hidden.count(id) != 0) {
                        ctx.set_stroke_style(ink);
                        ctx.set_stroke_width(1.0);
                        ctx.stroke_circle(chip);
                    } else {
                        ctx.set_fill_style(ink);
                        ctx.fill_circle(chip);
                    }
                    if (shown_->edited == id) {
                        ctx.set_fill_style(colour(theme.accent, 0x30));
                        ctx.fill_rect(BLRect(bounds.left(), top, bounds.width(), kRowHeight));
                    }
                }
                x += 16.0;
            }
            double labelRight = right;
            if (row.kind == TimelineRowKind::Weight && i < shown_->values.size()) {
                const std::string& text = shown_->values[i].text;
                const double width = textWidth(*base, text);
                drawText(ctx, *base, right - 16.0 - width, cy, text, colour(row.layerColour, row.muted ? 0x60 : 0xFF));
                labelRight = right - 16.0 - width - 8.0;
            }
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
            std::uint32_t labelColour = row.kind == TimelineRowKind::Param || row.kind == TimelineRowKind::Weight ? theme.textMuted : theme.textPrimary;
            std::uint32_t labelAlpha = row.muted ? 0x60 : 0xFF;
            std::string label = row.label;
            std::string tag;   // " [Walk]", drawn in the layer's colour
            if (row.kind == TimelineRowKind::Param && row.layerColour != 0) {
                const std::size_t open = label.rfind(" [");
                if (open != std::string::npos) {
                    tag = label.substr(open);
                    label.erase(open);
                }
            }
            if (shown_->curves && row.kind == TimelineRowKind::Param) {
                const CurveId id = timelinecurves::idOf(row);
                if (shown_->edited == id) {
                    label += "  (editing)";
                    labelColour = theme.textPrimary;
                } else if (shown_->hidden.count(id) != 0 || !timelinecurves::isCurve(row)) {
                    labelAlpha = 0x70;
                }
            }
            ctx.save();
            ctx.clip_to_rect(BLRect(x, top, (std::max)(labelRight - x, 0.0), kRowHeight));
            drawText(ctx, *base, x, cy, label, colour(labelColour, labelAlpha));
            if (!tag.empty()) {
                drawText(ctx, *base, x + textWidth(*base, label), cy, tag, colour(row.layerColour, labelAlpha));
            }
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
            if (shown_->curves) {
                pressCurves(pt);
                return SyncReturn(SyncReturn::Handled);
            }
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
            if (gesture_ == Gesture::DragCurveKeys || gesture_ == Gesture::DragHandle) {
                if (!dragged_ && std::fabs(pt.x - pressAt_.x) < kDragSlop && std::fabs(pt.y - pressAt_.y) < kDragSlop) {
                    return SyncReturn(SyncReturn::Handled);
                }
                dragged_ = true;
                dragCurves(pt, keys);
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture_ == Gesture::Box) {
                box_ = Rect((std::min)(pressAt_.x, pt.x), (std::min)(pressAt_.y, pt.y), std::fabs(pt.x - pressAt_.x), std::fabs(pt.y - pressAt_.y));
                style().markDirty();
                return SyncReturn(SyncReturn::Handled);
            }
            if (shown_ != nullptr && shown_->curves) {
                say(pt);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onMouseUp, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            const Gesture gesture = gesture_;
            gesture_ = Gesture::None;
            if ((gesture == Gesture::DragKeys || gesture == Gesture::DragCurveKeys) && !dragged_) {
                onKeyTap(*this, pressAt_);
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture == Gesture::DragHandle && !dragged_) {
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture == Gesture::DragKeys || gesture == Gesture::DragCurveKeys || gesture == Gesture::DragHandle) {
                onKeyDragEnd(*this);
                return SyncReturn(SyncReturn::Handled);
            }
            if (gesture != Gesture::Box || shown_ == nullptr) {
                return SyncReturn(SyncReturn::Ignored);
            }
            if (shown_->curves) {
                const TimelineCurveBox picked = box_.width() >= 3.0f || box_.height() >= 3.0f ? curveBox() : TimelineCurveBox{{}, additive_};
                box_ = Rect();
                style().markDirty();
                onCurveBox(*this, picked);
                return SyncReturn(SyncReturn::Handled);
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

    // ---- lanes, Curves mode ----

    std::optional<TimelineValueRange> TimelineLanes::rangeOf(const CurveId& curve) const {
        if (shown_ == nullptr) {
            return std::nullopt;
        }
        if (!shown_->normalise) {
            return shown_->shared;
        }
        const auto found = shown_->ranges.find(curve);
        return found != shown_->ranges.end() ? std::optional<TimelineValueRange>(found->second) : std::nullopt;
    }

    float TimelineLanes::yOf(const TimelineValueRange& range, double value) const {
        const Rect bounds = getClientBounds();
        const double height = (std::max)(double(bounds.height()) - 2.0 * kCurvePad, 1.0);
        const double span = range.high - range.low;
        const double t = span > 1e-12 ? (value - range.low) / span : 0.5;
        return float(double(bounds.bottom()) - kCurvePad - t * height);
    }

    double TimelineLanes::valueAtY(const TimelineValueRange& range, float y) const {
        const Rect bounds = getClientBounds();
        const double height = (std::max)(double(bounds.height()) - 2.0 * kCurvePad, 1.0);
        return range.low + (double(bounds.bottom()) - kCurvePad - double(y)) / height * (range.high - range.low);
    }

    Point TimelineLanes::keyPoint(std::size_t row, std::size_t key) const {
        const TimelineRow& shown = shown_->rows[row];
        const std::optional<TimelineValueRange> range = rangeOf(timelinecurves::idOf(shown));
        const float x = scale().x(shown.keys[key].frame);
        const Rect bounds = getClientBounds();
        return Point(x, range ? yOf(*range, shown.keyframes[key].value) : bounds.top() + bounds.height() * 0.5f);
    }

    bool TimelineLanes::editable(std::size_t row) const {
        if (shown_ == nullptr || row >= shown_->rows.size()) {
            return false;
        }
        const TimelineRow& shown = shown_->rows[row];
        if (!timelinecurves::isCurve(shown) || !shown.expression.empty()) {
            return false;
        }
        const CurveId id = timelinecurves::idOf(shown);
        return shown_->hidden.count(id) == 0 && (!shown_->edited || *shown_->edited == id) && rangeOf(id).has_value();
    }

    std::optional<TimelineCurveHit> TimelineLanes::curveHitAt(const Point& at) const {
        if (shown_ == nullptr || !shown_->curves) {
            return std::nullopt;
        }
        const TimelineScale scaled = scale();
        const auto distance = [&at](float x, float y) { return std::hypot(x - at.x, y - at.y); };
        std::optional<TimelineCurveHit> best;
        float nearest = kHitRadius + 1.5f;
        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            if (!editable(i)) {
                continue;
            }
            const TimelineRow& row = shown_->rows[i];
            const TimelineValueRange range = *rangeOf(timelinecurves::idOf(row));
            for (std::size_t k = 0; k < row.keyframes.size(); ++k) {
                if (shown_->selected.count(KeyRef{row.node, row.param, row.keyframes[k].time, row.layer}) == 0) {
                    continue;
                }
                const TimelineKeyHandles handles = timelinecurves::handlesOf(row.keyframes, k, shown_->state.fps);
                for (const bool out : {false, true}) {
                    const std::optional<TimelineCurvePoint>& handle = out ? handles.out : handles.in;
                    if (!handle) {
                        continue;
                    }
                    const float d = distance(scaled.x(handle->frame), yOf(range, handle->value));
                    if (d < nearest) {
                        nearest = d;
                        best = TimelineCurveHit{i, k, true, out};
                    }
                }
            }
        }
        if (best) {
            return best;
        }
        nearest = kHitRadius + 1.5f;
        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            if (!editable(i)) {
                continue;
            }
            for (std::size_t k = 0; k < shown_->rows[i].keyframes.size(); ++k) {
                const Point point = keyPoint(i, k);
                const float d = distance(point.x, point.y);
                if (d < nearest) {
                    nearest = d;
                    best = TimelineCurveHit{i, k, false, false};
                }
            }
        }
        return best;
    }

    namespace {
        std::string keyReadout(const TimelineRow& row, std::size_t key) {
            char text[96];
            std::snprintf(text, sizeof(text), ", frame %g: %.1f", std::round(row.keys[key].frame * 100.0) / 100.0, double(row.keyframes[key].value));
            return row.label + text;
        }
    }

    std::string TimelineLanes::readoutAt(const Point& at) const {
        if (shown_ == nullptr || !shown_->curves) {
            return std::string();
        }
        if (gesture_ == Gesture::DragHandle && pressed_.row < shown_->rows.size()) {
            const TimelineRow& row = shown_->rows[pressed_.row];
            for (std::size_t k = 0; k < row.keyframes.size(); ++k) {
                if (std::fabs(row.keyframes[k].time - pressedKey_.time) < 1e-9) {
                    return keyReadout(row, k);
                }
            }
        }
        std::optional<std::pair<std::size_t, std::size_t>> best;
        float nearest = kHitRadius * 2.0f;
        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            if (!editable(i)) {
                continue;
            }
            for (std::size_t k = 0; k < shown_->rows[i].keyframes.size(); ++k) {
                const Point point = keyPoint(i, k);
                const float d = std::hypot(point.x - at.x, point.y - at.y);
                if (d < nearest) {
                    nearest = d;
                    best = std::make_pair(i, k);
                }
            }
        }
        return best ? keyReadout(shown_->rows[best->first], best->second) : std::string();
    }

    void TimelineLanes::say(const Point& at) {
        const std::string text = readoutAt(at);
        if (text != readout_) {
            readout_ = text;
            onReadout(*this, readout_);
        }
    }

    void TimelineLanes::pressCurves(const Point& pt) {
        const std::optional<TimelineCurveHit> hit = curveHitAt(pt);
        if (!hit) {
            gesture_ = Gesture::Box;
            box_ = Rect(pt.x, pt.y, 0.0f, 0.0f);
            return;
        }
        pressed_ = *hit;
        const TimelineRow& row = shown_->rows[hit->row];
        pressedKey_ = KeyRef{row.node, row.param, row.keyframes[hit->key].time, row.layer};
        if (hit->handle) {
            gesture_ = Gesture::DragHandle;
            return;
        }
        gesture_ = Gesture::DragCurveKeys;
        pressFrame_ = row.keys[hit->key].frame;
        onKeyPress(*this, TimelineKeyPress{hit->row, pressFrame_, additive_});
    }

    void TimelineLanes::dragCurves(const Point& pt, std::uint32_t keys) {
        const TimelineScale at = scale();
        if (gesture_ == Gesture::DragHandle) {
            const std::optional<TimelineValueRange> range = rangeOf(CurveId(pressedKey_.node, pressedKey_.param));
            if (!range) {
                return;
            }
            TimelineHandleDrag drag;
            drag.key = pressedKey_;
            drag.out = pressed_.out;
            drag.to = TimelineCurvePoint{double(at.range.first) + double(pt.x - at.left) / double(at.pixelsPerFrame), valueAtY(*range, pt.y)};
            drag.broken = (keys & kmAlt) != 0;
            onHandleDrag(*this, drag);
            say(pt);
            return;
        }
        float dx = pt.x - pressAt_.x, dy = pt.y - pressAt_.y;
        if ((keys & kmShift) != 0) {
            if (std::fabs(dx) >= std::fabs(dy)) {
                dy = 0.0f;
            } else {
                dx = 0.0f;
            }
        }
        TimelineCurveDrag drag;
        drag.from = pressFrame_;
        drag.to = pressFrame_ + double(dx) / double(at.pixelsPerFrame);
        drag.scale = (keys & kmCtrl) != 0;
        const double height = (std::max)(double(getClientBounds().height()) - 2.0 * kCurvePad, 1.0);
        for (const TimelineRow& row : shown_->rows) {
            if (drag.scale || !timelinecurves::isCurve(row)) {
                continue;
            }
            const CurveId id = timelinecurves::idOf(row);
            if (const std::optional<TimelineValueRange> range = rangeOf(id)) {
                drag.valueOffset[id] = -double(dy) * (range->high - range->low) / height;
            }
        }
        onCurveDrag(*this, drag);
        say(pt);
    }

    TimelineCurveBox TimelineLanes::curveBox() const {
        TimelineCurveBox picked;
        picked.additive = additive_;
        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            if (!editable(i)) {
                continue;
            }
            const TimelineRow& row = shown_->rows[i];
            for (std::size_t k = 0; k < row.keyframes.size(); ++k) {
                if (box_.contains(keyPoint(i, k))) {
                    picked.keys.push_back(KeyRef{row.node, row.param, row.keyframes[k].time, row.layer});
                }
            }
        }
        return picked;
    }

    void TimelineLanes::paintCurves(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const Theme& theme = Theme::current();
        const TimelineScale at = scale();
        const double fps = shown_->state.fps;
        const Font font = uiFont(*this);
        BLFont* base = font.blFont();
        const double top = bounds.top() + kCurvePad, height = (std::max)(double(bounds.height()) - 2.0 * kCurvePad, 1.0);
        for (int line = 0; line <= 4; ++line) {
            const double y = std::floor(top + height * line / 4.0) + 0.5;
            ctx.set_fill_style(colour(theme.border, line == 0 || line == 4 ? 0xC0 : 0x60));
            ctx.fill_rect(BLRect(bounds.left(), y - 0.5, bounds.width(), 1.0));
            std::string label;
            if (shown_->normalise) {
                label = std::to_string(100 - line * 25) + "%";
            } else if (shown_->shared) {
                label = valueLabel(float(shown_->shared->high - (shown_->shared->high - shown_->shared->low) * line / 4.0));
            }
            if (base != nullptr && base->is_valid() && !label.empty()) {
                drawText(ctx, *base, bounds.left() + 4.0, y - 8.0, label, colour(theme.textMuted));
            }
        }

        for (std::size_t i = 0; i < shown_->rows.size(); ++i) {
            const TimelineRow& row = shown_->rows[i];
            const CurveId id = timelinecurves::idOf(row);
            if (!timelinecurves::isCurve(row) || shown_->hidden.count(id) != 0) {
                continue;
            }
            const std::optional<TimelineValueRange> range = rangeOf(id);
            if (!range) {
                continue;
            }
            const bool expression = !row.expression.empty();
            const bool thin = shown_->edited && *shown_->edited != id;
            const std::uint32_t ink = expression ? theme.expression : timelinecurves::colourOf(row.param);
            BLPath path;
            bool penDown = false;
            for (double x = bounds.left(); x <= double(bounds.right()) + 2.0; x += 2.0) {
                const double frame = double(at.range.first) + (x - double(at.left)) / double(at.pixelsPerFrame);
                const double y = yOf(*range, timelinecurves::valueAt(row, frame, fps));
                const bool on = !expression || int((x - double(bounds.left())) / 6.0) % 2 == 0;
                if (on && penDown) {
                    path.line_to(x, y);
                } else if (on) {
                    path.move_to(x, y);
                }
                penDown = on;
            }
            ctx.set_stroke_style(colour(ink, thin ? 0x90 : 0xFF));
            ctx.set_stroke_width(thin ? 1.0 : 2.0);
            ctx.set_stroke_join(BL_STROKE_JOIN_ROUND);
            ctx.stroke_path(path);
            if (expression) {
                continue;
            }
            for (std::size_t k = 0; k < row.keyframes.size(); ++k) {
                const Point point = keyPoint(i, k);
                const bool selected = !thin && shown_->selected.count(KeyRef{row.node, row.param, row.keyframes[k].time, row.layer}) != 0;
                if (selected) {
                    const TimelineKeyHandles handles = timelinecurves::handlesOf(row.keyframes, k, fps);
                    for (const std::optional<TimelineCurvePoint>& handle : {handles.in, handles.out}) {
                        if (!handle) {
                            continue;
                        }
                        const double hx = at.x(handle->frame), hy = yOf(*range, handle->value);
                        ctx.set_stroke_style(colour(theme.textMuted));
                        ctx.set_stroke_width(1.0);
                        ctx.stroke_line(BLLine(point.x, point.y, hx, hy));
                        ctx.set_fill_style(colour(theme.textPrimary));
                        ctx.fill_rect(BLRect(hx - 3.0, hy - 3.0, 6.0, 6.0));
                    }
                }
                if (thin) {
                    ctx.set_fill_style(colour(ink, 0x90));
                    ctx.fill_circle(BLCircle(point.x, point.y, 2.0));
                    continue;
                }
                ctx.set_fill_style(colour(selected ? theme.accent : ink));
                ctx.fill_circle(BLCircle(point.x, point.y, selected ? 4.5 : 3.5));
                ctx.set_stroke_style(colour(theme.bgApp));
                ctx.set_stroke_width(1.0);
                ctx.stroke_circle(BLCircle(point.x, point.y, selected ? 4.5 : 3.5));
            }
        }
    }

    void TimelineLanes::paintCycle(BLContext& ctx, const TimelineRow& row, double top) {
        const Theme& theme = Theme::current();
        const TimelineScale at = scale();
        const double left = at.x(shown_->state.range.first), right = at.x(shown_->state.range.last), cy = top + kRowHeight * 0.5;
        const auto block = [&](double from, double to) {
            const double x0 = (std::max)(from, left), x1 = (std::min)(to, right);
            if (x1 > x0) {
                const double gap = x1 - x0 > 4.0 ? 0.75 : 0.0;
                ctx.set_fill_style(colour(row.colour, 0x70));
                ctx.fill_round_rect(BLRoundRect(x0 + gap, top + 5.0, x1 - x0 - 2.0 * gap, kRowHeight - 10.0, 3.0));
            }
        };
        if (row.loops) {
            double from = left;
            for (const double start : row.starts) {
                block(from, at.x(start));
                from = at.x(start);
            }
            block(from, right);
            ctx.set_fill_style(colour(theme.textPrimary));
            for (const double start : row.starts) {
                ctx.fill_rect(BLRect(at.x(start) - 0.75, top + 5.0, 1.5, kRowHeight - 10.0));
            }
            return;
        }
        if (!row.begins) {
            return;
        }
        const double to = row.ends ? double(at.x(*row.ends)) : right;
        block(at.x(*row.begins), to);
        if (row.ends && *row.ends <= double(shown_->state.range.last)) {
            const double held = (std::max)(to, left);
            ctx.set_fill_style(colour(row.colour, 0x70));
            ctx.fill_rect(BLRect(held, cy - 0.75, right - held, 1.5));
            ctx.set_fill_style(colour(theme.textPrimary));
            ctx.fill_rect(BLRect(held - 1.0, top + 3.0, 2.0, kRowHeight - 6.0));
        }
    }

    void TimelineLanes::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.set_fill_style(colour(theme.bgApp));
        ctx.fill_rect(BLRect(bounds.left(), bounds.top(), bounds.width(), bounds.height()));
        ctx.clip_to_rect(BLRect(bounds.left(), bounds.top(), bounds.width(), bounds.height()));
        if (shown_ == nullptr || !shown_->curves) {
            paintStripes(ctx);
        }
        if (shown_ == nullptr || !shown_->state.documentOpen) {
            ctx.restore();
            return;
        }
        const TimelineScale at = scale();
        const TimelineState& state = shown_->state;
        const Font font = uiFont(*this);
        BLFont* base = font.blFont();
        const double rangeLeft = at.x(state.range.first), rangeRight = at.x(state.range.last);

        if (shown_->curves) {
            paintCurves(ctx);
        }
        for (std::size_t i = 0; !shown_->curves && i < shown_->rows.size(); ++i) {
            const TimelineRow& row = shown_->rows[i];
            const double top = rowTop(i), cy = top + kRowHeight * 0.5;
            if (top + kRowHeight < bounds.top() || top > bounds.bottom()) {
                continue;
            }
            if (row.kind == TimelineRowKind::Weights) {
                continue;
            }
            if (row.kind == TimelineRowKind::Weight) {
                const std::uint32_t alpha = row.muted ? 0x60 : 0xFF;
                const double low = top + kRowHeight - 4.0, span = kRowHeight - 8.0;   // weight 0 at the bottom, 1 at the top
                const auto yOfWeight = [low, span](float weight) { return low - span * double((std::min)((std::max)(weight, 0.0f), 1.0f)); };
                BLPath path;
                if (!row.keys.empty()) {
                    path.move_to(rangeLeft, yOfWeight(row.keys.front().value));
                    for (std::size_t k = 0; k < row.keys.size(); ++k) {
                        const TimelineKey& key = row.keys[k];
                        if (k > 0 && row.keys[k - 1].interp == jitnodes::KeyInterp::constant) {
                            path.line_to(at.x(key.frame), yOfWeight(row.keys[k - 1].value));
                        }
                        path.line_to(at.x(key.frame), yOfWeight(key.value));
                    }
                    path.line_to(rangeRight, yOfWeight(row.keys.back().value));
                }
                ctx.set_stroke_style(colour(row.layerColour, alpha));
                ctx.set_stroke_width(1.5);
                ctx.stroke_path(path);
                ctx.set_fill_style(colour(row.layerColour, alpha));
                for (const TimelineKey& key : row.keys) {
                    ctx.fill_circle(BLCircle(at.x(key.frame), yOfWeight(key.value), 3.0));
                }
                continue;
            }
            if (row.kind == TimelineRowKind::Instance) {
                paintCycle(ctx, row, top);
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
                const bool selected = shown_->selected.count(KeyRef{row.node, row.param, key.time, row.layer}) != 0;
                const std::uint32_t plain = row.layerColour != 0 ? row.layerColour : theme.textPrimary;
                const BLRgba32 ink = colour(selected ? theme.accent : plain, row.muted && !selected ? 0x60 : 0xFF);
                ctx.set_fill_style(ink);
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
                    case jitnodes::KeyInterp::bezier: {
                        const BLPath shape = diamond(x, cy, 4.5);
                        ctx.fill_path(shape);
                        ctx.set_stroke_style(ink);
                        ctx.set_stroke_width(2.5);
                        ctx.set_stroke_join(BL_STROKE_JOIN_ROUND);
                        ctx.stroke_path(shape);   // a diamond with rounded corners
                        break;
                    }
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
