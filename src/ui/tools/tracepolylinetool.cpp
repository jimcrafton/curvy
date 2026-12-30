#include "curvy/ui/tools/tracepolylinetool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/snapmark.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/tracelook.h"

#include <newui/keyboard_constants.h>

#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    void TracePolyLineTool::cancel() {
        if (!points_.empty() || hover_.has_value() || lastSnap_.snapped()) {
            points_.clear();
            hover_.reset();
            lastSnap_ = SnapResult();
            context_.canvas.style().markDirty();
        }
    }

    BLPoint TracePolyLineTool::place(const ToolEvent& event) {
        lastSnap_ = SnapResult();
        rayLock_.reset();
        BLPoint point = event.document;
        if ((event.keys & kmShift) != 0 && !points_.empty()) {
            constexpr double kStep = 3.14159265358979323846 / 4.0;
            const BLPoint from = points_.back();
            const double length = std::hypot(point.x - from.x, point.y - from.y);
            const double angle = std::round(std::atan2(point.y - from.y, point.x - from.x) / kStep) * kStep;
            const BLPoint direction(std::cos(angle), std::sin(angle));
            const BLPoint onRay(from.x + length * direction.x, from.y + length * direction.y);
            if ((event.keys & kmCtrl) != 0 || length == 0.0) {
                return onRay;
            }
            lastSnap_ = snapper_.snapOnRay(from, direction, onRay, double(context_.canvas.zoom()));   // only a snap on the ray itself
            return lastSnap_.point;
        }
        if ((event.keys & kmCtrl) != 0) {
            return point;
        }
        lastSnap_ = snapper_.snapAligned(point, double(context_.canvas.zoom()), points_);
        // Landing on a corner, midpoint, centre or crossing is deliberate; only a weak snap gives way to the lock onto a ray to a vanishing point.
        const bool strong = lastSnap_.snapped() && lastSnap_.kind != SnapResult::Kind::Edge && lastSnap_.kind != SnapResult::Kind::Guide &&
                            lastSnap_.kind != SnapResult::Kind::Align;
        if (!points_.empty() && !strong) {
            if (const std::optional<Snapper::RayLock> lock = snapper_.perspectiveLock(points_.back(), point, double(context_.canvas.zoom()))) {
                rayLock_ = lock->direction;
                lastSnap_ = lock->snap;
                return lock->point;
            }
        }
        return lastSnap_.point;
    }

    bool TracePolyLineTool::nearFirst(const BLPoint& point) const {
        if (points_.size() < 3) {
            return false;
        }
        return std::hypot(point.x - points_[0].x, point.y - points_[0].y) <= Snapper::kPixels / double(context_.canvas.zoom());
    }

    bool TracePolyLineTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        const BLPoint point = place(event);
        if (nearFirst(point)) {
            finish(true);
            return true;
        }
        const double minimum = 2.0 / double(context_.canvas.zoom());
        if (points_.empty() || std::hypot(point.x - points_.back().x, point.y - points_.back().y) >= minimum) {
            points_.push_back(point);
        }
        hover_ = point;
        context_.canvas.style().markDirty();
        return true;
    }

    bool TracePolyLineTool::inputDoubleClick(const ToolEvent& event) {
        if (points_.empty() || event.secondary) {
            return false;
        }
        finish(closeOnFinish_);
        return true;
    }

    void TracePolyLineTool::inputMove(const ToolEvent& event) {
        hover_ = place(event);
        context_.canvas.style().markDirty();
    }

    bool TracePolyLineTool::finish(bool closed) {
        std::vector<BLPoint> made = points_;
        cancel();
        if (made.size() < 2) {
            return false;
        }
        const bool close = closed && made.size() >= 3;
        try {
            const bool curved = kind_ == TraceItem::Kind::Curve;
            context_.document.addTraceItem(curved ? TraceItem::curve(made, close) : TraceItem::polyline(made, close));
            context_.say(curved ? (close ? "Trace closed curve added" : "Trace curve added") : (close ? "Trace polygon added" : "Trace polyline added"));
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        return true;
    }

    bool TracePolyLineTool::keyDown(const ToolKeyEvent& event) {
        if (points_.empty()) {
            return false;
        }
        if (event.vk == vkEscape) {
            cancel();
        } else if (event.vk == vkReturn) {
            finish(closeOnFinish_);
        } else if (event.vk == vkBackSpace) {
            points_.pop_back();
            context_.canvas.style().markDirty();
        } else {
            return false;
        }
        return true;
    }

    std::vector<ToolOption> TracePolyLineTool::options() {
        ToolOption closed;
        closed.id = "closed";
        closed.label = "Close the shape";
        closed.kind = ToolOption::Kind::Toggle;
        closed.reset = 0.0;
        closed.get = [this]() { return closeOnFinish_ ? 1.0 : 0.0; };
        closed.set = [this](double value) { closeOnFinish_ = value != 0.0; };
        return {closed};
    }

    void TracePolyLineTool::paintOverlay(BLContext& ctx) const {
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        if (!points_.empty()) {
            std::vector<BLPoint> shown = points_;
            if (hover_.has_value()) {
                shown.push_back(*hover_);
            }
            TraceLayer::paintItem(ctx, kind_ == TraceItem::Kind::Curve ? TraceItem::curve(shown, false) : TraceItem::polyline(shown, false), origin, zoom);
        }
        if (points_.size() >= 3) {
            ctx.set_fill_style(BLRgba32(TraceLook::current().lineArgb()));
            ctx.fill_rect(BLRect(origin.x + points_[0].x * zoom - 4.0, origin.y + points_[0].y * zoom - 4.0, 8.0, 8.0));
        }
        paintSnap(ctx, lastSnap_, origin, zoom);
        const TraceLayer& trace = context_.document.trace();
        if (!points_.empty() && trace.guidesShown() && context_.settings.snap.enabled && context_.settings.snap.perspective) {
            constexpr double kFar = 100000.0;
            const double x = origin.x + points_.back().x * zoom, y = origin.y + points_.back().y * zoom;
            for (const BLPoint& ray : trace.perspective().rayDirections(points_.back())) {
                const bool locked = rayLock_.has_value() && std::abs(rayLock_->x * ray.y - rayLock_->y * ray.x) < 1e-9;
                ctx.set_stroke_width(1.0);
                ctx.set_stroke_style(BLRgba32(TraceLook::current().guideArgb(locked ? 0.8 : 0.27)));
                ctx.stroke_line(BLPoint(x - ray.x * kFar, y - ray.y * kFar), BLPoint(x + ray.x * kFar, y + ray.y * kFar));
            }
        }
    }

}
