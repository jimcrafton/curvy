#include "curvy/ui/tools/boxdragtool.h"

#include "curvy/ui/canvas/canvasview.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;
    using jitnodes::Matrix2D;

    namespace {

        constexpr double kDragPixels = 3.0;   // pointer travel under this is a click
        constexpr double kSidePixels = 2.0;   // a side shorter than this on screen is no box

        BLPoint apply(const Matrix2D& m, const BLPoint& p) {
            const auto [x, y] = m.apply(p.x, p.y);
            return BLPoint(x, y);
        }

        // The length in the document of the box-space step (dx, dy).
        double documentLength(const Matrix2D& m, double dx, double dy) {
            const auto [x, y] = m.applyVector(dx, dy);
            return std::hypot(x, y);
        }

    }

    void BoxDragTool::cancel() {
        if (start_.has_value() || box_.has_value() || lastSnap_.snapped()) {
            start_.reset();
            box_.reset();
            lastSnap_ = SnapResult();
            context_.canvas.style().markDirty();
        }
    }

    BLBox BoxDragTool::boxTo(const BLPoint& to, std::uint32_t keys) const {
        const Matrix2D toBox = space_.invertible() ? space_.inverse() : Matrix2D();
        const BLPoint from = apply(toBox, start_.value_or(to));
        const BLPoint end = apply(toBox, to);
        double dx = end.x - from.x, dy = end.y - from.y;
        if ((keys & kmShift) != 0) {
            const double side = (std::max)(std::abs(dx), std::abs(dy));
            dx = dx < 0.0 ? -side : side;
            dy = dy < 0.0 ? -side : side;
        }
        const BLPoint a = (keys & kmAlt) != 0 ? BLPoint(from.x - dx, from.y - dy) : from;
        const BLPoint b(from.x + dx, from.y + dy);
        return BLBox((std::min)(a.x, b.x), (std::min)(a.y, b.y), (std::max)(a.x, b.x), (std::max)(a.y, b.y));
    }

    BLPoint BoxDragTool::snapped(const ToolEvent& event) {
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return event.document;
        }
        const double zoom = double(context_.canvas.zoom());
        if ((event.keys & kmShift) != 0 && start_.has_value()) {
            // The square lock keeps the corner on the box's diagonal, so only a snap on that diagonal is taken.
            const Matrix2D toBox = space_.invertible() ? space_.inverse() : Matrix2D();
            const BLPoint from = apply(toBox, *start_), at = apply(toBox, event.document);
            const double dx = at.x - from.x, dy = at.y - from.y;
            const double side = (std::max)(std::abs(dx), std::abs(dy));
            const double sx = dx < 0.0 ? -1.0 : 1.0, sy = dy < 0.0 ? -1.0 : 1.0;
            const BLPoint onDiagonal = apply(space_, BLPoint(from.x + sx * side, from.y + sy * side));
            const auto [ux, uy] = space_.applyVector(sx, sy);
            BLPoint direction(ux, uy);
            const double length = std::hypot(direction.x, direction.y);
            if (length > 0.0) {
                direction = BLPoint(direction.x / length, direction.y / length);
            }
            lastSnap_ = snapper_.snapOnRay(*start_, direction, onDiagonal, zoom);
            return lastSnap_.point;
        }
        std::vector<BLPoint> own;
        if (start_.has_value()) {
            own.push_back(*start_);
        }
        lastSnap_ = snapper_.snapAligned(event.document, zoom, own);
        return lastSnap_.point;
    }

    bool BoxDragTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        space_ = boxSpace();
        start_ = snapped(event);
        box_.reset();
        pressView_ = event.view;
        pointer_ = event.view;
        context_.canvas.style().markDirty();
        return true;
    }

    void BoxDragTool::inputMove(const ToolEvent& event) {
        pointer_ = event.view;
        const BLPoint to = snapped(event);
        if (!start_.has_value()) {
            context_.canvas.style().markDirty();   // the mark follows the pointer before the press too
            return;
        }
        box_ = boxTo(to, event.keys);
        context_.canvas.style().markDirty();
    }

    void BoxDragTool::inputUp(const ToolEvent& event) {
        if (!start_.has_value()) {
            return;
        }
        const BLBox box = boxTo(snapped(event), event.keys);
        const double travel = std::hypot(double(event.view.x - pressView_.x), double(event.view.y - pressView_.y));
        const double minimum = kSidePixels / double(context_.canvas.zoom());
        const Matrix2D space = space_;
        cancel();
        if (travel < kDragPixels || documentLength(space, box.x1 - box.x0, 0.0) < minimum || documentLength(space, 0.0, box.y1 - box.y0) < minimum) {
            return;
        }
        finishBox(box);
    }

    bool BoxDragTool::keyDown(const ToolKeyEvent& event) {
        if (event.vk == vkEscape && start_.has_value()) {
            cancel();
            return true;
        }
        return false;
    }

    void BoxDragTool::paintOverlay(BLContext& ctx) const {
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        if (box_.has_value()) {
            paintBox(ctx, *box_, origin, zoom);
        }
        Snapper::paintMarker(ctx, lastSnap_, origin, zoom);
    }

}
