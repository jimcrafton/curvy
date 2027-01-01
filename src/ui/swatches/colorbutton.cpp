#include "curvy/ui/swatches/colorbutton.h"

#include "curvy/ui/workspace/theme.h"

#include <newui/cursor.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kRingRadius = 8.0;   // the stroke ring's centre line; it is kRingWidth wide
        constexpr double kRingWidth = 4.0;
        constexpr double kDiscRadius = 9.0;
        constexpr std::uint32_t kNoneMark = 0xE5484D;   // the red line through "none", as in the mockup

        bool sameColor(const std::optional<Color>& a, const std::optional<Color>& b) {
            if (!a || !b) {
                return !a && !b;
            }
            return a->r == b->r && a->g == b->g && a->b == b->b && a->a == b->a;
        }

        BLRgba32 rgba32(const Color& color) {
            const auto byte = [](float channel) { return std::uint32_t(std::lround(std::clamp(channel, 0.0f, 1.0f) * 255.0f)); };
            return BLRgba32(byte(color.r), byte(color.g), byte(color.b), byte(color.a));
        }

        void noneMark(BLContext& ctx, double cx, double cy, double reach) {
            ctx.set_stroke_style(BLRgba32(Theme::argb(kNoneMark)));
            ctx.set_stroke_width(2.0);
            ctx.stroke_line(cx - reach, cy + reach, cx + reach, cy - reach);
        }

        BLGradient gradientAcross(double cx, double reach, const Gradient::Stops& stops) {
            BLGradient gradient(BLLinearGradientValues(cx - reach, 0.0, cx + reach, 0.0));
            for (const GradientStop& stop : stops) {
                gradient.add_stop(stop.offset, rgba32(Color(stop.r, stop.g, stop.b, stop.a)));
            }
            return gradient;
        }

        // One colour, gradient (or none) on the whole circle; the caller clips it to a half for a mixed chip.
        void paintDisc(BLContext& ctx, double cx, double cy, const std::optional<Color>& color, const Gradient::Stops& stops) {
            const Theme& theme = Theme::current();
            if (color && !stops.empty()) {
                ctx.fill_circle(cx, cy, kDiscRadius, gradientAcross(cx, kDiscRadius, stops));
                return;
            }
            ctx.set_fill_style(color ? rgba32(*color) : BLRgba32(Theme::argb(theme.textPrimary)));
            ctx.fill_circle(cx, cy, kDiscRadius);
            if (!color) {
                noneMark(ctx, cx, cy, kDiscRadius * 0.7);
            }
        }

        void paintRing(BLContext& ctx, double cx, double cy, const std::optional<Color>& color, const Gradient::Stops& stops) {
            const Theme& theme = Theme::current();
            if (color && !stops.empty()) {
                ctx.set_stroke_style(gradientAcross(cx, kRingRadius + kRingWidth * 0.5, stops));
            } else {
                ctx.set_stroke_style(color ? rgba32(*color) : BLRgba32(Theme::argb(theme.textPrimary)));
            }
            ctx.set_stroke_width(kRingWidth);
            ctx.stroke_circle(cx, cy, kRingRadius);
            if (!color) {
                noneMark(ctx, cx, cy, (kRingRadius + kRingWidth * 0.5) * 0.7);
            }
        }

        template <typename Paint>
        void paintChip(BLContext& ctx, double cx, double cy, double reach, const ColorChip& chip, Paint paint) {
            if (!chip.mixed) {
                paint(ctx, cx, cy, chip.first, chip.stops);
                return;
            }
            ctx.save();
            ctx.clip_to_rect(BLRect(cx - reach, cy - reach, reach, 2.0 * reach));
            paint(ctx, cx, cy, chip.first, chip.stops);
            ctx.restore();
            ctx.save();
            ctx.clip_to_rect(BLRect(cx, cy - reach, reach, 2.0 * reach));
            paint(ctx, cx, cy, chip.second, chip.secondStops);
            ctx.restore();
        }
    }

    void paintFillChip(BLContext& ctx, double cx, double cy, const ColorChip& chip) {
        paintChip(ctx, cx, cy, kDiscRadius + 1.0, chip, paintDisc);
    }

    void paintStrokeChip(BLContext& ctx, double cx, double cy, const ColorChip& chip) {
        paintChip(ctx, cx, cy, kRingRadius + kRingWidth, chip, paintRing);
    }

    bool ColorChip::operator==(const ColorChip& other) const {
        return mixed == other.mixed && sameColor(first, other.first) && stops == other.stops &&
               (!mixed || (sameColor(second, other.second) && secondStops == other.secondStops));
    }

    ColorChip colorChipOf(const std::optional<Color>& color) {
        ColorChip chip;
        chip.first = color;
        return chip;
    }

    ColorChip colorChipOf(SketchDocument& document, const std::vector<NodeRef>& shapes, SketchDocument::LookKind kind) {
        ColorChip chip;
        for (std::size_t i = 0; i < shapes.size(); ++i) {
            const std::optional<Color> color = document.shapeColor(shapes[i], kind);
            const std::optional<Gradient> gradient = document.shapeGradient(shapes[i], kind);
            const Gradient::Stops stops = gradient ? gradient->stops : Gradient::Stops();
            if (i == 0) {
                chip.first = color;
                chip.stops = stops;
            } else if (stops != chip.stops || (stops.empty() && !sameColor(color, chip.first))) {
                chip.mixed = true;
                chip.second = color;
                chip.secondStops = stops;
                break;
            }
        }
        return chip;
    }

    ColorButton::ColorButton() {
        setCursor(Cursor(CursorKind::Hand));
    }

    void ColorButton::setChips(const ColorChip& fill, const ColorChip& stroke) {
        if (fill == fill_ && stroke == stroke_) {
            return;
        }
        fill_ = fill;
        stroke_ = stroke;
        style().markDirty();
    }

    ColorChipTab::ColorChipTab(Part part) : part_(part) {
        setToggleButton(true);
    }

    void ColorChipTab::setChip(const ColorChip& chip) {
        if (chip == chip_) {
            return;
        }
        chip_ = chip;
        style().markDirty();
    }

    void ColorChipTab::paint(BLContext& ctx) {
        ToolbarButton::paint(ctx);
        const Rect bounds = getClientBounds();
        const double cx = double(bounds.left()) + double(bounds.width()) * 0.5;
        const double cy = double(bounds.top()) + double(bounds.height()) * 0.5;
        ctx.save();
        if (part_ == Part::Fill) {
            paintFillChip(ctx, cx, cy, chip_);
        } else {
            paintStrokeChip(ctx, cx, cy, chip_);
        }
        ctx.restore();
    }

    // As the mockup draws it in 46 x 28: the stroke ring up and to the right, the fill disc down and to the left, in front of it.
    void ColorButton::paint(BLContext& ctx) {
        const Rect bounds = getClientBounds();
        const double left = double(bounds.left()) + (double(bounds.width()) - 42.0) * 0.5;
        const double middle = double(bounds.top()) + double(bounds.height()) * 0.5;
        const double ringX = left + 29.0, ringY = middle - 3.0;
        const double discX = left + 13.0, discY = middle + 1.0;
        const Theme& theme = Theme::current();

        ctx.save();
        paintStrokeChip(ctx, ringX, ringY, stroke_);
        // A gap in the button's own colour around the disc, then a thin outline, so the disc reads in front of the ring.
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgApp)));
        ctx.fill_circle(discX, discY, kDiscRadius + 2.0);
        ctx.set_stroke_style(BLRgba32(Theme::argb(theme.textMuted)));
        ctx.set_stroke_width(1.0);
        ctx.stroke_circle(discX, discY, kDiscRadius + 2.5);
        paintFillChip(ctx, discX, discY, fill_);
        ctx.restore();
    }

}
