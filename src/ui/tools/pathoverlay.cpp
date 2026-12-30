#include "curvy/ui/tools/pathoverlay.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/theme.h"

namespace curvy::pathoverlay {

    namespace {
        BLRgba32 rgb(std::uint32_t value) { return BLRgba32(Theme::argb(value)); }

        BLPath outlineOf(const CanvasView& canvas, const PathShape& shape) {
            const auto view = [&](const BLPoint& at) { return canvas.toView(shape.shown(at)); };
            BLPath outline;
            for (const PathContour& contour : shape.points.contours()) {
                for (std::size_t s = 0; s < contour.segmentCount(); ++s) {
                    BLPoint curve[4];
                    contour.curve(s, curve);
                    if (s == 0) {
                        outline.move_to(view(curve[0]));
                    }
                    outline.cubic_to(view(curve[1]), view(curve[2]), view(curve[3]));
                }
                if (contour.closed) {
                    outline.close();
                }
            }
            return outline;
        }
    }

    void paintHandle(BLContext& ctx, const BLPoint& anchor, const BLPoint& end, bool stored) {
        const BLRgba32 accent = rgb(Theme::current().accent);
        ctx.set_stroke_width(1.0);
        ctx.stroke_line(anchor, end, accent);
        ctx.fill_circle(BLCircle(end.x, end.y, 3.5), stored ? accent : rgb(Theme::current().onAccent));
        ctx.stroke_circle(BLCircle(end.x, end.y, 3.5), accent);
    }

    void paintAnchor(BLContext& ctx, const BLPoint& at, PointType type, bool selected, bool stored) {
        const BLRgba32 accent = rgb(Theme::current().accent), paper = rgb(Theme::current().onAccent);
        const double half = selected ? 4.0 : 3.0;
        BLPath mark;
        if (type == PointType::Corner) {
            mark.add_rect(BLRect(at.x - half, at.y - half, half * 2.0, half * 2.0));
        } else {
            mark.add_circle(BLCircle(at.x, at.y, half + 0.5));
        }
        if (stored) {
            ctx.fill_path(mark, selected ? accent : paper);
        }
        ctx.set_stroke_width(selected && !stored ? 2.0 : 1.0);
        ctx.stroke_path(mark, accent);
        ctx.set_stroke_width(1.0);
    }

    void paintRing(BLContext& ctx, const BLPoint& at) {
        ctx.set_stroke_width(2.0);
        ctx.stroke_circle(BLCircle(at.x, at.y, 9.0), rgb(Theme::current().highlight));
        ctx.set_stroke_width(1.0);
    }

    void paintPreview(BLContext& ctx, const CanvasView& canvas, const PathShape& shape) {
        const BLRgba32 color = rgb(Theme::current().highlight);
        ctx.set_stroke_width(2.0);
        ctx.stroke_path(outlineOf(canvas, shape), color);
        ctx.set_stroke_width(1.0);
        for (const PathContour& contour : shape.points.contours()) {
            for (const PathAnchor& anchor : contour.anchors) {
                const BLPoint at = canvas.toView(shape.shown(anchor.at));
                ctx.fill_circle(BLCircle(at.x, at.y, 4.0), color);
            }
        }
    }

    void paint(BLContext& ctx, const CanvasView& canvas, const PathShape& shape, const std::vector<std::pair<PathPoints::Place, bool>>& handles,
               const std::set<std::size_t>* selected) {
        const newui::Rect client = canvas.getClientBounds();
        const auto seen = [&client](const BLPoint& p) {
            return p.x > client.left() - 8.0 && p.x < client.right() + 8.0 && p.y > client.top() - 8.0 && p.y < client.bottom() + 8.0;
        };
        const auto view = [&](const BLPoint& at) { return canvas.toView(shape.shown(at)); };
        ctx.set_stroke_width(1.0);
        ctx.stroke_path(outlineOf(canvas, shape), rgb(Theme::current().accent));
        for (const auto& [place, out] : handles) {
            const PathAnchor& anchor = shape.points.anchor(place);
            const BLPoint from = view(anchor.at), to = view(out ? anchor.out : anchor.in);
            if (seen(from) || seen(to)) {
                paintHandle(ctx, from, to, shape.stored);
            }
        }
        std::size_t number = 0;
        for (const PathContour& contour : shape.points.contours()) {
            for (const PathAnchor& anchor : contour.anchors) {
                const bool chosen = selected != nullptr && selected->count(number) != 0;
                ++number;
                const BLPoint at = view(anchor.at);
                if (seen(at)) {
                    paintAnchor(ctx, at, anchor.type, chosen, shape.stored);
                }
            }
        }
    }

}
