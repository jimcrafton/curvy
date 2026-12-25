#include "curvy/ui/canvas/lightglyph.h"

#include "curvy/ui/workspace/theme.h"

#include <cmath>

namespace curvy::lightglyph {

    void paint(BLContext& ctx, const BLPoint& at, const newui::Color& colour, bool selected) {
        constexpr double disc = 4.5, from = 6.5, to = 10.0;
        constexpr int rays = 8;
        BLPath lines;
        for (int i = 0; i < rays; ++i) {
            const double angle = double(i) * 2.0 * 3.14159265358979323846 / double(rays);
            lines.move_to(at.x + std::cos(angle) * from, at.y + std::sin(angle) * from);
            lines.line_to(at.x + std::cos(angle) * to, at.y + std::sin(angle) * to);
        }
        const BLRgba32 dark(Theme::argb(selected ? Theme::current().accent : 0x202020u));
        const BLRgba32 light = newui::Color(colour.r, colour.g, colour.b, 1.0f).toBLRgba32();
        ctx.save();
        ctx.set_stroke_caps(BL_STROKE_CAP_ROUND);
        ctx.set_stroke_width(selected ? 4.5 : 3.5);
        ctx.stroke_path(lines, dark);
        ctx.fill_circle(BLCircle(at.x, at.y, disc + (selected ? 2.0 : 1.25)), dark);
        ctx.set_stroke_width(1.5);
        ctx.stroke_path(lines, light);
        ctx.fill_circle(BLCircle(at.x, at.y, disc), light);
        ctx.restore();
    }

}
