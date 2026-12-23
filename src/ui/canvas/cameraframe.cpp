#include "curvy/ui/canvas/cameraframe.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>

#include <algorithm>
#include <cmath>

namespace curvy::cameraframe {

    namespace {

        constexpr float kNameSize = 11.0f;
        constexpr double kEdgeReach = 5.0;
        constexpr double kHandleReach = 7.0;
        constexpr double kHandleSize = 8.0;
        constexpr double kKnobOffset = 28.0;
        constexpr double kKnobRadius = 5.0;
        constexpr double kMarkHeight = 9.0;

        BLRgba32 colour(std::uint32_t rgb, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(rgb, alpha)); }

        // From view pixels to the frame's own axes: its top left corner is the origin, its top edge the x axis.
        BLPoint toFrame(const CameraFrame& frame, const BLPoint& at) {
            const double x = at.x - frame.corner.x, y = at.y - frame.corner.y;
            const double c = std::cos(frame.angle), s = std::sin(frame.angle);
            return BLPoint(x * c + y * s, y * c - x * s);
        }

        BLPoint fromFrame(const CameraFrame& frame, const BLPoint& at) {
            const double c = std::cos(frame.angle), s = std::sin(frame.angle);
            return BLPoint(frame.corner.x + at.x * c - at.y * s, frame.corner.y + at.x * s + at.y * c);
        }

        void enter(BLContext& ctx, const CameraFrame& frame) {
            ctx.translate(frame.corner);
            ctx.rotate(frame.angle);
        }

    }

    CameraFrame place(const NodeRef& camera, const std::array<BLPoint, 4>& corners, const std::string& name) {
        CameraFrame frame;
        frame.camera = camera;
        frame.corner = corners[0];
        frame.angle = std::atan2(corners[1].y - corners[0].y, corners[1].x - corners[0].x);
        frame.width = std::hypot(corners[1].x - corners[0].x, corners[1].y - corners[0].y);
        frame.height = std::hypot(corners[3].x - corners[0].x, corners[3].y - corners[0].y);
        frame.name = name;
        frame.nameWidth = double(uiFont(kNameSize).measureText(name).width);
        return frame;
    }

    BLPoint knob(const CameraFrame& frame) {
        return fromFrame(frame, BLPoint(frame.width * 0.5, -kKnobOffset));
    }

    CameraPart partAt(const CameraFrame& frame, const BLPoint& at, bool handles) {
        const BLPoint p = toFrame(frame, at);
        if (handles) {
            if (std::hypot(p.x - frame.width * 0.5, p.y + kKnobOffset) <= kHandleReach) {
                return CameraPart::Turn;
            }
            for (const double x : {0.0, frame.width}) {
                for (const double y : {0.0, frame.height}) {
                    if (std::abs(p.x - x) <= kHandleReach && std::abs(p.y - y) <= kHandleReach) {
                        return CameraPart::Zoom;
                    }
                }
            }
        }
        if (p.x >= 0.0 && p.x <= frame.nameWidth && p.y >= -kNameHeight - frame.lift && p.y < -frame.lift) {
            return CameraPart::Name;
        }
        const bool within = p.x >= -kEdgeReach && p.x <= frame.width + kEdgeReach && p.y >= -kEdgeReach && p.y <= frame.height + kEdgeReach;
        const bool inside = p.x > kEdgeReach && p.x < frame.width - kEdgeReach && p.y > kEdgeReach && p.y < frame.height - kEdgeReach;
        return within && !inside ? CameraPart::Edge : CameraPart::None;
    }

    void paint(BLContext& ctx, const CameraFrame& frame, std::uint32_t tone, bool selected) {
        ctx.save();
        enter(ctx, frame);
        ctx.set_stroke_style(colour(tone));
        ctx.set_stroke_width(selected ? 2.0 : 1.0);
        ctx.stroke_rect(BLRect(0.0, 0.0, frame.width, frame.height));
        ctx.set_fill_style(colour(tone));
        const double middle = frame.width * 0.5;
        ctx.fill_triangle(BLTriangle(middle - 7.0, 0.0, middle, -kMarkHeight, middle + 7.0, 0.0));
        const newui::Font font = uiFont(kNameSize);
        const BLFont* blFont = font.blFont();
        if (blFont != nullptr && blFont->is_valid()) {
            const BLPoint at(0.0, -5.0 - frame.lift);
            ctx.fill_utf8_text(frame.angle == 0.0 ? newui::pixelSnappedText(ctx, at) : at, *blFont, frame.name.c_str(), frame.name.size());
        }
        ctx.restore();
    }

    void paintHandles(BLContext& ctx, const CameraFrame& frame, std::uint32_t tone) {
        ctx.save();
        enter(ctx, frame);
        const double middle = frame.width * 0.5;
        ctx.set_stroke_style(colour(tone));
        ctx.set_stroke_width(1.0);
        ctx.stroke_line(BLPoint(middle, -kMarkHeight), BLPoint(middle, kKnobRadius - kKnobOffset));
        ctx.set_stroke_width(2.0);
        ctx.set_fill_style(colour(Theme::current().bgSurface));
        ctx.fill_circle(BLCircle(middle, -kKnobOffset, kKnobRadius));
        ctx.stroke_circle(BLCircle(middle, -kKnobOffset, kKnobRadius));
        for (const double x : {0.0, frame.width}) {
            for (const double y : {0.0, frame.height}) {
                const BLRect square(x - kHandleSize * 0.5, y - kHandleSize * 0.5, kHandleSize, kHandleSize);
                ctx.fill_rect(square);
                ctx.stroke_rect(square);
            }
        }
        ctx.restore();
    }

    void paintOutside(BLContext& ctx, const CameraFrame& frame, const BLRect& client) {
        BLPath outside;
        outside.add_rect(client);
        outside.move_to(frame.corner);
        outside.line_to(fromFrame(frame, BLPoint(0.0, frame.height)));
        outside.line_to(fromFrame(frame, BLPoint(frame.width, frame.height)));
        outside.line_to(fromFrame(frame, BLPoint(frame.width, 0.0)));
        outside.close();
        ctx.save();
        ctx.clip_to_rect(client);
        ctx.set_fill_rule(BL_FILL_RULE_EVEN_ODD);
        ctx.fill_path(outside, colour(Theme::current().bgApp, 0x80));
        ctx.restore();
    }

}
