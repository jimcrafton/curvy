#include "curvy/ui/tools/boxdragtool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/snapmark.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;
    using jitnodes::Matrix2D;

    namespace {

        constexpr double kDragPixels = 3.0;   // pointer travel under this is a click
        constexpr double kSidePixels = 2.0;   // a side (or radius, or length) shorter than this on screen is nothing
        constexpr double kPi = 3.14159265358979323846;

        BLPoint apply(const Matrix2D& m, const BLPoint& p) {
            const auto [x, y] = m.apply(p.x, p.y);
            return BLPoint(x, y);
        }

        // The length in the document of the box-space step (dx, dy).
        double documentLength(const Matrix2D& m, double dx, double dy) {
            const auto [x, y] = m.applyVector(dx, dy);
            return std::hypot(x, y);
        }

        BLPoint unit(const BLPoint& v) {
            const double length = std::hypot(v.x, v.y);
            return length > 0.0 ? BLPoint(v.x / length, v.y / length) : BLPoint(1.0, 0.0);
        }

    }

    BLBox dragBox(const DragSpan& span) {
        double dx = span.to.x - span.from.x, dy = span.to.y - span.from.y;
        if ((span.keys & kmShift) != 0) {
            const double side = (std::max)(std::abs(dx), std::abs(dy));
            dx = dx < 0.0 ? -side : side;
            dy = dy < 0.0 ? -side : side;
        }
        const BLPoint a = (span.keys & kmAlt) != 0 ? BLPoint(span.from.x - dx, span.from.y - dy) : span.from;
        const BLPoint b(span.from.x + dx, span.from.y + dy);
        return BLBox((std::min)(a.x, b.x), (std::min)(a.y, b.y), (std::max)(a.x, b.x), (std::max)(a.y, b.y));
    }

    BLPoint BoxDragTool::segmentStep(const BLPoint& from, const BLPoint& end) {
        const double step = kPi / 4.0;
        const double angle = std::round(std::atan2(end.y - from.y, end.x - from.x) / step) * step;
        return BLPoint(std::cos(angle), std::sin(angle));
    }

    void BoxDragTool::cancel() {
        if (start_.has_value() || span_.has_value() || lastSnap_.snapped()) {
            start_.reset();
            span_.reset();
            lastSnap_ = SnapResult();
            context_.canvas.style().markDirty();
        }
    }

    void BoxDragTool::redraw() {
        context_.canvas.style().markDirty();
    }

    std::optional<BLBox> BoxDragTool::box() const {
        if (!span_.has_value() || gesture_ != DragGesture::box) {
            return std::nullopt;
        }
        return dragBox(*span_);
    }

    DragSpan BoxDragTool::spanTo(const BLPoint& to, std::uint32_t keys) const {
        const Matrix2D toBox = space_.invertible() ? space_.inverse() : Matrix2D();
        DragSpan span;
        span.from = apply(toBox, start_.value_or(to));
        span.to = apply(toBox, to);
        span.keys = keys;
        if (gesture_ == DragGesture::segment && (keys & kmShift) != 0) {
            const BLPoint direction = segmentStep(span.from, span.to);
            const double along = (span.to.x - span.from.x) * direction.x + (span.to.y - span.from.y) * direction.y;
            span.to = BLPoint(span.from.x + direction.x * along, span.from.y + direction.y * along);
        }
        return span;
    }

    BLPoint BoxDragTool::snapped(const ToolEvent& event) {
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return event.document;
        }
        const double zoom = double(context_.canvas.zoom());
        const bool locked = (event.keys & kmShift) != 0 && start_.has_value();
        if (locked && gesture_ != DragGesture::centre) {
            // The square lock keeps a corner on the box's diagonal, the angle lock a segment's end on its ray: only a snap on that line is
            // taken.
            const Matrix2D toBox = space_.invertible() ? space_.inverse() : Matrix2D();
            const BLPoint from = apply(toBox, *start_), at = apply(toBox, event.document);
            BLPoint step;
            BLPoint onLine;
            if (gesture_ == DragGesture::box) {
                const double dx = at.x - from.x, dy = at.y - from.y;
                const double side = (std::max)(std::abs(dx), std::abs(dy));
                const double sx = dx < 0.0 ? -1.0 : 1.0, sy = dy < 0.0 ? -1.0 : 1.0;
                step = BLPoint(sx, sy);
                onLine = BLPoint(from.x + sx * side, from.y + sy * side);
            } else {
                step = segmentStep(from, at);
                const double along = (at.x - from.x) * step.x + (at.y - from.y) * step.y;
                onLine = BLPoint(from.x + step.x * along, from.y + step.y * along);
            }
            const auto [ux, uy] = space_.applyVector(step.x, step.y);
            lastSnap_ = snapper_.snapOnRay(*start_, unit(BLPoint(ux, uy)), apply(space_, onLine), zoom);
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
        span_.reset();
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
        span_ = spanTo(to, event.keys);
        context_.canvas.style().markDirty();
    }

    void BoxDragTool::inputUp(const ToolEvent& event) {
        if (!start_.has_value()) {
            return;
        }
        const DragSpan span = spanTo(snapped(event), event.keys);
        const double travel = std::hypot(double(event.view.x - pressView_.x), double(event.view.y - pressView_.y));
        const double minimum = kSidePixels / double(context_.canvas.zoom());
        const Matrix2D space = space_;
        const BLPoint press = *start_;
        cancel();
        if (travel < kDragPixels) {
            finishClick(press);
            return;
        }
        if (gesture_ == DragGesture::box) {
            const BLBox box = dragBox(span);
            if (documentLength(space, box.x1 - box.x0, 0.0) < minimum || documentLength(space, 0.0, box.y1 - box.y0) < minimum) {
                return;
            }
        } else if (documentLength(space, span.to.x - span.from.x, span.to.y - span.from.y) < minimum) {
            return;
        }
        finishDrag(span);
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
        if (span_.has_value()) {
            paintDrag(ctx, *span_, origin, zoom);
        }
        paintSnap(ctx, lastSnap_, origin, zoom);
    }

}
