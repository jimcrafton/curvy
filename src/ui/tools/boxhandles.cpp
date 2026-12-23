#include "curvy/ui/tools/boxhandles.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>

#include <algorithm>
#include <cmath>

namespace curvy::boxhandles {

    namespace {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kSmallest = 0.01;
        constexpr double kPivotRadius = 5.0;
        constexpr double kPivotGrab = 8.0;

        bool offered(const BLBox& box, int hx, int hy) {
            return (hx != 0 || hy != 0) && (hx == 0 || box.x1 > box.x0) && (hy == 0 || box.y1 > box.y0);
        }

        double limited(double factor, bool flip) {
            if (!flip) {
                return (std::max)(factor, kSmallest);
            }
            if (std::abs(factor) < kSmallest) {
                return factor < 0.0 ? -kSmallest : kSmallest;
            }
            return factor;
        }
    }

    BLPoint point(const BLBox& box, const BoxHandle& handle, double zoom) {
        if (handle.rotate) {
            return BLPoint((box.x0 + box.x1) / 2.0, box.y0 - kRotateOffset / zoom);
        }
        return BLPoint(handle.hx < 0 ? box.x0 : handle.hx > 0 ? box.x1 : (box.x0 + box.x1) / 2.0,
                       handle.hy < 0 ? box.y0 : handle.hy > 0 ? box.y1 : (box.y0 + box.y1) / 2.0);
    }

    std::vector<BLPoint> snapPoints(const BLBox& b) {
        const double mx = (b.x0 + b.x1) / 2.0, my = (b.y0 + b.y1) / 2.0;
        return {BLPoint(b.x0, b.y0), BLPoint(mx, b.y0), BLPoint(b.x1, b.y0), BLPoint(b.x0, my), BLPoint(mx, my),
                BLPoint(b.x1, my),   BLPoint(b.x0, b.y1), BLPoint(mx, b.y1), BLPoint(b.x1, b.y1)};
    }

    BLPoint steppedTravel(const BLPoint& travel) {
        constexpr double step = kPi / 4.0;
        const double length = std::hypot(travel.x, travel.y);
        const double angle = std::round(std::atan2(travel.y, travel.x) / step) * step;
        const double along = length * std::cos(std::atan2(travel.y, travel.x) - angle);
        return BLPoint(along * std::cos(angle), along * std::sin(angle));
    }

    BoxHandle at(const BLBox& box, const BLPoint& document, double zoom, bool withKnob) {
        const double reach = kHandleReach / zoom;
        const auto closeTo = [&](const BoxHandle& h) {
            const BLPoint p = point(box, h, zoom);
            return std::abs(document.x - p.x) <= reach && std::abs(document.y - p.y) <= reach;
        };
        BoxHandle knob;
        knob.rotate = true;
        knob.valid = true;
        if (withKnob && closeTo(knob)) {
            return knob;
        }
        // Corners before edges, so that on a small box the corner wins.
        for (const int corners : {1, 0}) {
            for (int hy = -1; hy <= 1; ++hy) {
                for (int hx = -1; hx <= 1; ++hx) {
                    const bool isCorner = hx != 0 && hy != 0;
                    if (isCorner != (corners == 1) || !offered(box, hx, hy)) {
                        continue;
                    }
                    BoxHandle h;
                    h.hx = hx;
                    h.hy = hy;
                    h.valid = true;
                    if (closeTo(h)) {
                        return h;
                    }
                }
            }
        }
        return BoxHandle();
    }

    void paint(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom, std::uint32_t tone, bool withKnob) {
        const BLRgba32 accent(Theme::argb(tone));
        const BLRect outline(origin.x + box.x0 * zoom, origin.y + box.y0 * zoom, (box.x1 - box.x0) * zoom, (box.y1 - box.y0) * zoom);
        ctx.set_stroke_width(1.0);
        ctx.set_stroke_style(BLRgba32((Theme::argb(tone) & 0x00FFFFFFu) | 0x90000000u));
        ctx.stroke_rect(outline);
        const BLPoint knob(origin.x + (box.x0 + box.x1) / 2.0 * zoom, origin.y + box.y0 * zoom - kRotateOffset);
        if (withKnob) {
            ctx.stroke_line(BLPoint(knob.x, outline.y), knob);
        }
        ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));
        ctx.set_stroke_style(accent);
        if (withKnob) {
            ctx.fill_circle(BLCircle(knob.x, knob.y, kHandlePixels / 2.0 + 1.0));
            ctx.stroke_circle(BLCircle(knob.x, knob.y, kHandlePixels / 2.0 + 1.0));
        }
        for (int hy = -1; hy <= 1; ++hy) {
            for (int hx = -1; hx <= 1; ++hx) {
                if (!offered(box, hx, hy)) {
                    continue;
                }
                BoxHandle h;
                h.hx = hx;
                h.hy = hy;
                const BLPoint p = point(box, h, zoom);
                const double x = origin.x + p.x * zoom, y = origin.y + p.y * zoom, r = kHandlePixels / 2.0;
                ctx.fill_rect(BLRect(x - r, y - r, 2.0 * r, 2.0 * r));
                ctx.stroke_rect(BLRect(x - r, y - r, 2.0 * r, 2.0 * r));
            }
        }
    }

    newui::CursorKind cursor(const BoxHandle& handle) {
        if (!handle.valid) {
            return newui::CursorKind::Arrow;
        }
        if (handle.rotate) {
            return newui::CursorKind::Cross;
        }
        if (handle.hx == 0) {
            return newui::CursorKind::SizeNS;
        }
        if (handle.hy == 0) {
            return newui::CursorKind::SizeWE;
        }
        return handle.hx == handle.hy ? newui::CursorKind::SizeNWSE : newui::CursorKind::SizeNESW;
    }

    Scale scaleDrag(const BLBox& box, const BoxHandle& handle, const BLPoint& at, bool aboutCentre, bool proportional, bool flip) {
        const BLPoint centre((box.x0 + box.x1) / 2.0, (box.y0 + box.y1) / 2.0);
        const BLPoint held = point(box, handle, 1.0);
        BoxHandle opposite;
        opposite.hx = -handle.hx;
        opposite.hy = -handle.hy;
        Scale result;
        result.pivot = aboutCentre ? centre : point(box, opposite, 1.0);
        const BLPoint pivot = result.pivot;
        const double dx = held.x - pivot.x, dy = held.y - pivot.y;
        double fx = handle.hx != 0 && dx != 0.0 ? (at.x - pivot.x) / dx : 1.0;
        double fy = handle.hy != 0 && dy != 0.0 ? (at.y - pivot.y) / dy : 1.0;
        if (proportional) {
            double f = handle.hx != 0 ? fx : fy;
            if (handle.hx != 0 && handle.hy != 0) {
                const double along = dx * dx + dy * dy;
                f = along > 0.0 ? ((at.x - pivot.x) * dx + (at.y - pivot.y) * dy) / along : 1.0;
            }
            fx = fy = f;
        }
        result.sx = limited(fx, flip);
        result.sy = limited(fy, flip);
        return result;
    }

    double rotateDrag(const BLPoint& pivot, const BLPoint& from, const BLPoint& at, bool stepped) {
        double turn = std::atan2(at.y - pivot.y, at.x - pivot.x) - std::atan2(from.y - pivot.y, from.x - pivot.x);
        turn = std::remainder(turn, 2.0 * kPi);
        if (stepped) {
            const double step = kPi / 12.0;
            turn = std::round(turn / step) * step;
        }
        return turn;
    }

    void paintPivots(BLContext& ctx, const std::vector<DimensionEditor::PivotMark>& marks, const BLPoint& origin, double zoom) {
        const BLRgba32 ink(Theme::argb(Theme::current().dimension));
        const BLRgba32 halo(Theme::argb(Theme::current().onAccent, 0xE0));
        const double r = kPivotRadius;
        for (const DimensionEditor::PivotMark& mark : marks) {
            const BLPoint at(origin.x + mark.at.x * zoom, origin.y + mark.at.y * zoom);
            ctx.set_stroke_width(3.0);
            if (mark.level == DimensionEditor::PivotMark::Level::Object) {
                BLPath diamond;
                diamond.move_to(at.x, at.y - r - 1.0);
                diamond.line_to(at.x + r + 1.0, at.y);
                diamond.line_to(at.x, at.y + r + 1.0);
                diamond.line_to(at.x - r - 1.0, at.y);
                diamond.close();
                ctx.stroke_path(diamond, halo);
                ctx.fill_path(diamond, ink);
            } else {
                ctx.stroke_circle(BLCircle(at.x, at.y, r), halo);
                ctx.set_stroke_width(1.0);
                ctx.stroke_circle(BLCircle(at.x, at.y, r), ink);
                ctx.stroke_line(BLPoint(at.x - r - 3.0, at.y), BLPoint(at.x + r + 3.0, at.y), ink);
                ctx.stroke_line(BLPoint(at.x, at.y - r - 3.0), BLPoint(at.x, at.y + r + 3.0), ink);
            }
        }
        ctx.set_stroke_width(1.0);
    }

    std::optional<std::size_t> pivotAt(const std::vector<DimensionEditor::PivotMark>& marks, const BLPoint& document, double zoom) {
        const double reach = kPivotGrab / zoom;
        for (std::size_t i = marks.size(); i > 0; --i) {
            if (std::hypot(marks[i - 1].at.x - document.x, marks[i - 1].at.y - document.y) <= reach) {
                return i - 1;
            }
        }
        return std::nullopt;
    }

    void paintReadout(BLContext& ctx, const std::string& text, const BLPoint& pointer) {
        const newui::Font font = uiFont(11.0f);
        BLFont* blFont = font.blFont();
        if (text.empty() || blFont == nullptr || !blFont->is_valid()) {
            return;
        }
        constexpr double kPad = 6.0, kHeight = 18.0, kGap = 16.0;
        const double width = double(font.measureText(text).width) + 2.0 * kPad;
        const double x = pointer.x + kGap, y = pointer.y + kGap;
        ctx.set_fill_style(BLRgba32(Theme::argb(Theme::current().dimension, 0xE6)));
        ctx.fill_round_rect(BLRoundRect(x, y, width, kHeight, 4.0));
        ctx.set_fill_style(BLRgba32(Theme::argb(Theme::current().onAccent)));
        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x + kPad, y + 13.0)), *blFont, text.c_str(), text.size());
    }

}
