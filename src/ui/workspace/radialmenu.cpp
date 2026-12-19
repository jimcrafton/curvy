#include "curvy/ui/workspace/radialmenu.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kPi = 3.14159265358979323846;

        BLRgba32 rgb(std::uint32_t value) { return BLRgba32(Theme::argb(value)); }
    }

    bool radiallayout::dense(int count) {
        return count > denseCount;
    }

    double radiallayout::radiusFor(int count) {
        return dense(count) ? denseRadius : ringRadius;
    }

    double radiallayout::phaseOf(const RadialRing& ring) {
        const int count = int(ring.slots.size());
        if (ring.bottomSlot >= 0) {
            return ring.phase();
        }
        if (dense(count) && count % 2 == 0) {
            return 0.5 / double(count);
        }
        return 0.0;
    }

    Point radiallayout::slotCenter(int index, int count, double phase) {
        const double angle = -kPi / 2.0 + 2.0 * kPi * (double(index) / double(std::max(count, 1)) + phase);
        const double radius = radiusFor(count);
        return Point(float(radius * std::cos(angle)), float(radius * std::sin(angle)));
    }

    Point radiallayout::pillCenter(int index, int count, double phase, double width) {
        const Point at = slotCenter(index, count, phase);
        const double ax = double(at.x);
        if (!dense(count) || std::fabs(ax) <= 0.2 * radiusFor(count)) {
            return at;   // a slot near straight up or down stays centred on its point
        }
        const double side = ax < 0.0 ? -1.0 : 1.0;
        double x = ax + side * densePush;
        const double inner = x - side * slotWidth * 0.5;
        if (side * inner < 6.0) {
            x += side * (6.0 - side * inner);   // never across the vertical middle line
        }
        x += side * (std::max(width, slotWidth) - slotWidth) * 0.5;   // a long label grows the pill outward only
        return Point(float(x), at.y);
    }

    bool radiallayout::slotOnLeft(int index, int count, double phase) {
        const Point at = slotCenter(index, count, phase);
        return double(at.x) < -0.2 * radiusFor(count);
    }

    Point radiallayout::optionBoxCenter(int index, int count, double phase, double width) {
        const Point at = pillCenter(index, count, phase, width);
        const double inset = std::max(width, slotWidth) * 0.5 - 17.0;
        return Point(float(double(at.x) + (slotOnLeft(index, count, phase) ? -inset : inset)), at.y);
    }

    double radiallayout::pillWidth(int count, double labelWidth) {
        if (!dense(count)) {
            return slotWidth;
        }
        return std::max(slotWidth, std::ceil(labelWidth) + 78.0);   // key chip, option box zone and the round ends
    }

    int radiallayout::slotAt(double dx, double dy, int count, double phase, double reachLimit) {
        const double distance = std::hypot(dx, dy);
        if (distance < hubRadius) {
            return hub;
        }
        if (distance > reachLimit || count <= 0) {
            return outside;
        }
        double turns = (std::atan2(dy, dx) + kPi / 2.0) / (2.0 * kPi) - phase;
        turns -= std::floor(turns);
        return int(std::lround(turns * count)) % count;
    }

    RadialMenu::RadialMenu() {
        setName("radialMenu");
        setVisible(false);
        onMouseDown.add(this, &RadialMenu::handleMouseDown);
        onMouseMove.add(this, &RadialMenu::handleMouseMove);
        onMouseUp.add(this, &RadialMenu::handleMouseUp);
        onMouseDblClick.add(this, &RadialMenu::handleDoubleClick);
    }

    void RadialMenu::open(const RadialRing& ring, const Point& center, bool openedByPress) {
        ring_ = ring;
        measureSlots();
        openedByPress_ = openedByPress;
        const Rect client = getClientBounds();
        const double margin = radiallayout::ringRadius + radiallayout::slotWidth * 0.5 + 26.0;   // room for the option boxes past the slots
        const double marginX = std::max(margin, double(extent_.x) + 10.0);
        const double marginY = std::max(margin, double(extent_.y) + 20.0);
        const double x = std::clamp(double(center.x), client.left() + marginX, std::max(client.left() + marginX, client.left() + client.width() - marginX));
        const double y = std::clamp(double(center.y), client.top() + marginY, std::max(client.top() + marginY, client.top() + client.height() - marginY));
        center_ = Point(float(x), float(y));
        hot_ = radiallayout::hub;
        open_ = true;
        designing_ = false;
        setVisible(true);
        style().markDirty();
    }

    void RadialMenu::design(const RadialRing& ring, int picked, const std::vector<std::uint8_t>& marks) {
        ring_ = ring;
        measureSlots();
        picked_ = picked;
        marks_ = marks;
        designing_ = true;
        open_ = true;
        openedByPress_ = false;
        pressed_ = radiallayout::outside;
        const Rect client = getClientBounds();
        center_ = Point(client.left() + client.width() * 0.5f, client.top() + client.height() * 0.5f);
        setVisible(true);
        style().markDirty();
    }

    void RadialMenu::setDropTarget(int slot) {
        if (slot != dropTarget_) {
            dropTarget_ = slot;
            style().markDirty();
        }
    }

    void RadialMenu::close() {
        if (!open_ || designing_) {
            return;
        }
        open_ = false;
        setVisible(false);
    }

    void RadialMenu::measureSlots() {
        const int count = int(ring_.slots.size());
        phase_ = radiallayout::phaseOf(ring_);
        widths_.assign(std::size_t(count), radiallayout::slotWidth);
        if (radiallayout::dense(count)) {
            const Font font = uiFont(*this, 12.0f, true);
            for (int i = 0; i < count; ++i) {
                const RadialSlot& slot = ring_.slots[std::size_t(i)];
                const double content = double(font.measureText(slot.label).width) + (slot.checked ? 16.0 : 0.0);
                widths_[std::size_t(i)] = radiallayout::pillWidth(count, content);
            }
        }
        double farthest = 0.0, halfX = 0.0, halfY = 0.0;
        for (int i = 0; i < count; ++i) {
            const Point at = radiallayout::pillCenter(i, count, phase_, widths_[std::size_t(i)]);
            const double x = std::fabs(double(at.x)) + widths_[std::size_t(i)] * 0.5;
            const double y = std::fabs(double(at.y)) + radiallayout::slotHeight * 0.5;
            farthest = std::max(farthest, std::hypot(x, y));
            halfX = std::max(halfX, x);
            halfY = std::max(halfY, y);
        }
        reach_ = radiallayout::dense(count) ? std::max(radiallayout::reach, farthest + 8.0) : radiallayout::reach;
        extent_ = Point(float(halfX), float(halfY));
    }

    double RadialMenu::widthOf(int index) const {
        return index >= 0 && index < int(widths_.size()) ? widths_[std::size_t(index)] : radiallayout::slotWidth;
    }

    int RadialMenu::hitAt(const Point& pt) const {
        return radiallayout::slotAt(double(pt.x) - double(center_.x), double(pt.y) - double(center_.y), int(ring_.slots.size()), phase_, reach_);
    }

    int RadialMenu::optionBoxAt(const Point& pt) const {
        const int count = int(ring_.slots.size());
        for (int i = 0; i < count; ++i) {
            if (ring_.slots[std::size_t(i)].optionsCommand.empty()) {
                continue;
            }
            const Point box = radiallayout::optionBoxCenter(i, count, phase_, widthOf(i));
            if (std::hypot(double(pt.x) - double(center_.x) - double(box.x), double(pt.y) - double(center_.y) - double(box.y)) <= radiallayout::optionBoxReach) {
                return i;
            }
        }
        return -1;
    }

    void RadialMenu::choose(int hit, bool options) {
        std::string command;
        if (hit == radiallayout::hub) {
            command = ring_.hubCommand;
        } else if (hit >= 0 && hit < int(ring_.slots.size())) {
            const RadialSlot& slot = ring_.slots[std::size_t(hit)];
            if (slot.isGap()) {
                return;
            }
            command = options && !slot.optionsCommand.empty() ? slot.optionsCommand : slot.command;
            if (options && !slot.optionsCommand.empty()) {
                const Point box = radiallayout::optionBoxCenter(hit, int(ring_.slots.size()), phase_, widthOf(hit));
                optionAnchor_ = Point(center_.x + box.x, center_.y + box.y);
            }
        }
        if (!command.empty() && !commandEnabled(command)) {
            return;   // a command that is not built yet does nothing, and the ring stays open
        }
        close();
        if (!command.empty()) {
            onCommand(*this, command);
        }
    }

    bool RadialMenu::commandEnabled(const std::string& command) {
        bool enabled = true;
        isEnabled.syncCallFirst(*this, command, enabled);
        return enabled;
    }

    bool RadialMenu::handleKey(const std::string& key, bool options) {
        if (!open_) {
            return false;
        }
        for (std::size_t i = 0; i < ring_.slots.size(); ++i) {
            if (!ring_.slots[i].key.empty() && ring_.slots[i].key == key) {
                choose(int(i), options);
                return true;
            }
        }
        return false;
    }

    bool RadialMenu::handleEscape() {
        if (!open_) {
            return false;
        }
        close();
        onCancelled(*this);
        return true;
    }

    SyncReturn RadialMenu::handleMouseDown(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        if (!open_) {
            return SyncReturn::Ignored;
        }
        if (designing_) {
            const int hit = hitAt(pt);
            pressed_ = hit;
            if (hit != radiallayout::outside) {
                onPicked(*this, hit);
            }
            return SyncReturn::Handled;
        }
        if (const int box = optionBoxAt(pt); box >= 0) {
            choose(box, true);
            return SyncReturn::Handled;
        }
        const int hit = hitAt(pt);
        if (hit == radiallayout::outside) {
            close();
            onCancelled(*this);
        } else {
            choose(hit);
        }
        return SyncReturn::Handled;
    }

    SyncReturn RadialMenu::handleMouseMove(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        if (!open_) {
            return SyncReturn::Ignored;
        }
        const int hit = hitAt(pt);
        if (hit != hot_) {
            hot_ = hit;
            style().markDirty();
        }
        return SyncReturn::Handled;
    }

    SyncReturn RadialMenu::handleMouseUp(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        if (open_ && designing_) {
            const int from = pressed_;
            pressed_ = radiallayout::outside;
            const int to = hitAt(pt);
            if (from >= 0 && to >= 0 && to != from) {
                onMoved(*this, from, to);
            } else if (from >= 0 && to == radiallayout::outside) {
                onDraggedOut(*this, from);
            }
            return SyncReturn::Handled;
        }
        if (!open_ || !openedByPress_) {
            return SyncReturn::Ignored;
        }
        // The press that opened the ring is let go: over a slot that is a flick; on the hub or outside it stays open for a tap.
        openedByPress_ = false;
        const int hit = optionBoxAt(pt) >= 0 ? radiallayout::outside : hitAt(pt);   // letting go on an option box is not a flick onto the slot
        if (hit >= 0) {
            choose(hit);
        }
        return SyncReturn::Handled;
    }

    SyncReturn RadialMenu::handleDoubleClick(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        if (!open_ || !designing_) {
            return SyncReturn::Ignored;
        }
        const int hit = hitAt(pt);
        if (hit != radiallayout::outside) {
            onDoubleClicked(*this, hit);
        }
        return SyncReturn::Handled;
    }

    void RadialMenu::paint(BLContext& ctx) {
        if (!open_) {
            return;
        }
        const Theme& theme = Theme::current();
        const Font font = uiFont(*this, 12.0f, true);
        const Font tiny = uiFont(*this, 10.0f);
        BLFont* blFont = font.blFont();
        BLFont* blSmall = tiny.blFont();
        const int count = int(ring_.slots.size());
        const double cx = double(center_.x), cy = double(center_.y);

        ctx.set_fill_style(BLRgba32(0x30000000u));
        ctx.fill_circle(BLCircle(cx, cy, radiallayout::radiusFor(count) + radiallayout::slotHeight));

        const auto mark = [this](int i) { return i < int(marks_.size()) ? marks_[std::size_t(i)] : std::uint8_t(0); };
        // Design mode only: the slot's index on its inner side and an amber dot on its corner when it differs from the shipped slot.
        const auto designMarks = [&](int i, double x, double y, double w, double h) {
            if (!designing_ || blSmall == nullptr || !blSmall->is_valid()) {
                return;
            }
            const std::string index = std::to_string(i);
            const double indexWidth = double(tiny.measureText(index).width);
            const bool left = radiallayout::slotOnLeft(i, count, phase_);
            const double ix = left ? x + w + 5.0 : x - 5.0 - indexWidth;
            ctx.set_fill_style(rgb(theme.textMuted));
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(ix, y + h * 0.5 + 3.5)), *blSmall, index.c_str(), index.size());
            if ((mark(i) & markChanged) != 0) {
                ctx.set_fill_style(rgb(theme.accent));
                ctx.fill_circle(BLCircle(x + w - 6.0, y + 3.0, 4.0));
            }
        };
        for (int i = 0; i < count; ++i) {
            const RadialSlot& slot = ring_.slots[std::size_t(i)];
            const double w = widthOf(i), h = radiallayout::slotHeight;
            const Point at = radiallayout::pillCenter(i, count, phase_, w);
            const double x = cx + double(at.x) - w * 0.5, y = cy + double(at.y) - h * 0.5;
            if (slot.isGap()) {
                designMarks(i, x, y, w, h);
                if (designing_) {
                    // An empty position the designer can pick and fill: a faint outline, lit when picked or under a dragged command.
                    const bool lit = i == picked_ || i == dropTarget_;
                    ctx.set_stroke_style(lit ? rgb(theme.accent) : BLRgba32(Theme::argb(theme.border, 0xA0)));
                    ctx.set_stroke_width(lit ? 2.0 : 1.0);
                    ctx.stroke_round_rect(BLRoundRect(x + 0.5, y + 0.5, w - 1.0, h - 1.0, h * 0.5));
                    if (blFont != nullptr && blFont->is_valid()) {
                        const double plus = double(font.measureText("+").width);
                        ctx.set_fill_style(BLRgba32(Theme::argb(theme.textMuted, 0xA0)));
                        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x + (w - plus) * 0.5, y + h * 0.5 + 4.0)), *blFont, "+", 1);
                    }
                }
                continue;
            }
            const bool enabled = commandEnabled(slot.command);
            // A slot that does nothing never lights up; in design mode the slot picked, or the one a dragged command is over, does.
            const bool hot = designing_ ? (i == picked_ || i == dropTarget_) : (i == hot_ && enabled);
            const auto faded = [enabled](std::uint32_t color) { return enabled ? rgb(color) : BLRgba32(Theme::argb(color, 0x70)); };
            const bool on = slot.checked && !hot;
            ctx.set_fill_style(hot ? rgb(theme.accent) : on ? faded(theme.on) : faded(theme.slot));
            ctx.fill_round_rect(BLRoundRect(x, y, w, h, h * 0.5));
            const bool unknown = designing_ && (mark(i) & markUnknown) != 0;
            ctx.set_stroke_style(hot ? rgb(theme.accent) : unknown ? rgb(theme.danger) : on ? faded(theme.on) : faded(theme.border));
            ctx.set_stroke_width(unknown && !hot ? 1.6 : 1.0);
            ctx.stroke_round_rect(BLRoundRect(x + 0.5, y + 0.5, w - 1.0, h - 1.0, h * 0.5));
            if (blFont != nullptr && blFont->is_valid()) {
                // A small key chip, then the label; the content sits in the part of the pill the option box (at the outer end) leaves free.
                constexpr double chip = 17.0, gap = 6.0, boxZone = 26.0, tick = 10.0;
                const bool isSubRing = slot.command.rfind("ring.", 0) == 0;
                const bool hasBox = !slot.optionsCommand.empty() || isSubRing;
                const bool left = radiallayout::slotOnLeft(i, count, phase_);
                const double labelWidth = double(font.measureText(slot.label).width);
                const double contentWidth = (slot.key.empty() ? 0.0 : chip + gap) + (slot.checked ? tick + gap : 0.0) + labelWidth;
                const double zoneLeft = x + h * 0.35 + (hasBox && left ? boxZone : 0.0);
                const double zoneRight = x + w - h * 0.35 - (hasBox && !left ? boxZone : 0.0);
                double tx = zoneLeft + (zoneRight - zoneLeft - contentWidth) * 0.5;
                if (!slot.key.empty() && blSmall != nullptr) {
                    ctx.set_fill_style(hot ? BLRgba32(0x40FFFFFFu) : faded(theme.bgSurface));
                    ctx.fill_round_rect(BLRoundRect(tx, y + h * 0.5 - chip * 0.5, chip, chip, 4.0));
                    ctx.set_fill_style(hot ? rgb(theme.onAccent) : faded(theme.textMuted));
                    const double keyWidth = double(tiny.measureText(slot.key).width);
                    ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(tx + (chip - keyWidth) * 0.5, y + h * 0.5 + 3.5)), *blSmall, slot.key.c_str(), slot.key.size());
                    tx += chip + gap;
                }
                if (slot.checked) {
                    const double ty = y + h * 0.5;
                    BLPath mark;
                    mark.move_to(tx, ty);
                    mark.line_to(tx + tick * 0.38, ty + tick * 0.36);
                    mark.line_to(tx + tick, ty - tick * 0.42);
                    ctx.set_stroke_style(on || hot ? rgb(theme.onAccent) : faded(theme.on));
                    ctx.set_stroke_width(2.0);
                    ctx.stroke_path(mark);
                    tx += tick + gap;
                }
                ctx.set_fill_style(hot || on ? rgb(theme.onAccent) : unknown ? rgb(theme.danger) : faded(enabled ? theme.textPrimary : theme.textMuted));
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(tx, y + h * 0.5 + 4.0)), *blFont, slot.label.c_str(), slot.label.size());
                if (isSubRing && slot.optionsCommand.empty()) {
                    // Right-pointing arrow at the outer end marks a slot that opens another ring.
                    const double ax = left ? x + h * 0.35 + boxZone * 0.5 : x + w - h * 0.35 - boxZone * 0.5;
                    const double ay = y + h * 0.5;
                    ctx.set_stroke_style(hot ? rgb(theme.onAccent) : faded(theme.highlight));
                    ctx.set_stroke_width(1.6);
                    ctx.stroke_line(BLLine(ax - 5.0, ay, ax + 5.0, ay));
                    BLPath head;
                    head.move_to(ax + 1.5, ay - 3.5);
                    head.line_to(ax + 5.0, ay);
                    head.line_to(ax + 1.5, ay + 3.5);
                    ctx.stroke_path(head);
                }
            }
            if (hot && !slot.shortcut.empty() && blSmall != nullptr) {
                const double hintWidth = double(tiny.measureText(slot.shortcut).width) + 12.0;
                const double hx = x + (w - hintWidth) * 0.5, hy = y + h + 2.0;
                ctx.set_fill_style(rgb(theme.bgSurface));
                ctx.fill_round_rect(BLRoundRect(hx, hy, hintWidth, 15.0, 4.0));
                ctx.set_fill_style(rgb(theme.textMuted));
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(hx + 6.0, hy + 11.0)), *blSmall, slot.shortcut.c_str(), slot.shortcut.size());
            }
            if (!slot.optionsCommand.empty()) {
                // The option box (a tiny dialog glyph, heavier top edge) at the slot's outer end; it is a tap target. Dimmed when what it opens
                // is not built.
                const bool boxEnabled = commandEnabled(slot.optionsCommand);
                const auto boxColor = [boxEnabled](std::uint32_t color) { return boxEnabled ? rgb(color) : BLRgba32(Theme::argb(color, 0x70)); };
                const Point box = radiallayout::optionBoxCenter(i, count, phase_, w);
                const double bx = cx + double(box.x) - 8.0, by = cy + double(box.y) - 6.75;
                ctx.set_fill_style(hot ? BLRgba32(0x30000000u) : boxColor(theme.bgSurface));
                ctx.fill_round_rect(BLRoundRect(bx, by, 16.0, 13.5, 2.7));
                ctx.set_stroke_style(boxColor(boxEnabled ? theme.highlight : theme.textMuted));
                ctx.set_stroke_width(1.35);
                ctx.stroke_round_rect(BLRoundRect(bx + 0.7, by + 0.7, 14.6, 12.1, 2.7));
                ctx.set_fill_style(boxColor(boxEnabled ? theme.highlight : theme.textMuted));
                ctx.fill_rect(BLRect(bx, by, 16.0, 3.6));
            }
            designMarks(i, x, y, w, h);
        }

        const bool hubEnabled = ring_.hubCommand.empty() || commandEnabled(ring_.hubCommand);
        const bool hubLit = designing_ ? picked_ == radiallayout::hub : hot_ == radiallayout::hub && hubEnabled;
        ctx.set_fill_style(hubLit ? rgb(theme.slot) : rgb(theme.bgSurface));
        ctx.fill_circle(BLCircle(cx, cy, radiallayout::hubRadius));
        ctx.set_stroke_style(rgb(theme.highlight));
        ctx.set_stroke_width(designing_ && hubLit ? 4.0 : 2.0);
        ctx.stroke_circle(BLCircle(cx, cy, radiallayout::hubRadius - 1.0));
        if (blFont != nullptr && blFont->is_valid()) {
            const float titleWidth = font.measureText(ring_.title).width;
            ctx.set_fill_style(rgb(theme.textPrimary));
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(cx - double(titleWidth) * 0.5, cy - 6.0)), *blFont, ring_.title.c_str(), ring_.title.size());
            ctx.set_fill_style(hubEnabled ? rgb(theme.highlight) : BLRgba32(Theme::argb(theme.textMuted, 0x70)));
            ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(cx - 6.0, cy + 8.0)), *blFont, "...", 3);
            if (blSmall != nullptr && blSmall->is_valid() && !ring_.caption.empty()) {
                const float captionWidth = tiny.measureText(ring_.caption).width;
                ctx.set_fill_style(hubEnabled ? rgb(theme.textMuted) : BLRgba32(Theme::argb(theme.textMuted, 0x70)));
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(cx - double(captionWidth) * 0.5, cy + 22.0)), *blSmall, ring_.caption.c_str(), ring_.caption.size());
            }
        }
    }

}
