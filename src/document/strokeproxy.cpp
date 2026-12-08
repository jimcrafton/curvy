#include "curvy/document/strokeproxy.h"

#include <algorithm>

namespace curvy {

    double StrokeProxy::nibBandWidth(double nibWidth, double nibRoundnessPercent) {
        return nibWidth * (1.0 + nibRoundnessPercent / 100.0) * 0.5;
    }

    void StrokeProxy::paint(BLContext& ctx, const std::vector<BLPoint>& viewPoints, const std::vector<float>& scales, double viewWidth) {
        if (viewPoints.size() < 2) {
            return;
        }
        auto widthAt = [&](std::size_t i) {
            const double scale = i < scales.size() ? double(scales[i]) : 1.0;
            return std::max(2.0, viewWidth * scale);
        };
        ctx.set_stroke_join(BL_STROKE_JOIN_ROUND);
        ctx.set_stroke_caps(BL_STROKE_CAP_ROUND);
        // The dark pass goes down for every piece before the light one, so the pieces merge into one outlined band.
        for (int pass = 0; pass < 2; ++pass) {
            ctx.set_stroke_style(BLRgba32(pass == 0 ? 0xCC404040u : 0xE0F4F4F4u));
            for (std::size_t i = 1; i < viewPoints.size(); ++i) {
                const double w = (widthAt(i - 1) + widthAt(i)) * 0.5;
                ctx.set_stroke_width(pass == 0 ? w : std::max(0.0, w - 2.0));
                ctx.stroke_line(viewPoints[i - 1].x, viewPoints[i - 1].y, viewPoints[i].x, viewPoints[i].y);
            }
        }
        BLPath path;
        path.move_to(viewPoints[0].x, viewPoints[0].y);
        for (std::size_t i = 1; i < viewPoints.size(); ++i) {
            path.line_to(viewPoints[i].x, viewPoints[i].y);
        }
        ctx.set_stroke_style(BLRgba32(0xFFE02020u));
        ctx.set_stroke_width(1.0);
        ctx.stroke_path(path);
    }

}
