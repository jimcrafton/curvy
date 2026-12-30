#include "curvy/ui/tools/tracearctool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/snapmark.h"
#include "curvy/document/sketchdocument.h"

#include <newui/keyboard_constants.h>

#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    void TraceArcTool::cancel() {
        if (!points_.empty() || hover_.has_value() || lastSnap_.snapped()) {
            points_.clear();
            hover_.reset();
            lastSnap_ = SnapResult();
            context_.canvas.style().markDirty();
        }
    }

    void TraceArcTool::setMode(Mode mode) {
        if (mode != mode_) {
            cancel();
            mode_ = mode;
        }
    }

    BLPoint TraceArcTool::place(const ToolEvent& event) {
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return event.document;
        }
        lastSnap_ = snapper_.snapAligned(event.document, double(context_.canvas.zoom()), points_);
        return lastSnap_.point;
    }

    bool TraceArcTool::preview(const BLPoint& last, TraceItem& arc) const {
        if (points_.size() < 2) {
            return false;
        }
        arc = mode_ == Mode::ThreePoints ? TraceItem::arc(points_[0], points_[1], last)
                                         : TraceItem::arcFromCentre(points_[0], points_[1], last, clockwise_);
        return true;
    }

    bool TraceArcTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        const BLPoint point = place(event);
        const double minimum = 2.0 / double(context_.canvas.zoom());
        if (!points_.empty() && std::hypot(point.x - points_.back().x, point.y - points_.back().y) < minimum) {
            return true;
        }
        if (points_.size() < 2) {
            points_.push_back(point);
            hover_ = point;
            context_.canvas.style().markDirty();
            return true;
        }
        TraceItem arc;
        preview(point, arc);
        cancel();
        try {
            context_.document.addTraceItem(arc);
            context_.say("Trace arc added");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
        return true;
    }

    void TraceArcTool::inputMove(const ToolEvent& event) {
        hover_ = place(event);
        context_.canvas.style().markDirty();
    }

    bool TraceArcTool::keyDown(const ToolKeyEvent& event) {
        if (points_.empty()) {
            return false;
        }
        if (event.vk == vkEscape) {
            cancel();
        } else if (event.vk == vkBackSpace) {
            points_.pop_back();
            context_.canvas.style().markDirty();
        } else {
            return false;
        }
        return true;
    }

    std::vector<ToolOption> TraceArcTool::options() {
        ToolOption mode;
        mode.id = "mode";
        mode.label = "Place by";
        mode.kind = ToolOption::Kind::Choice;
        mode.choices = {"Three points", "Centre, start, end"};
        mode.reset = 0.0;
        mode.get = [this]() { return double(int(mode_)); };
        mode.set = [this](double value) { setMode(value >= 0.5 ? Mode::CentreStartEnd : Mode::ThreePoints); };

        ToolOption clockwise;
        clockwise.id = "clockwise";
        clockwise.label = "Clockwise";
        clockwise.kind = ToolOption::Kind::Toggle;
        clockwise.reset = 0.0;
        clockwise.get = [this]() { return clockwise_ ? 1.0 : 0.0; };
        clockwise.set = [this](double value) { clockwise_ = value != 0.0; };
        clockwise.enabled = [this]() { return mode_ == Mode::CentreStartEnd; };
        return {mode, clockwise};
    }

    void TraceArcTool::paintOverlay(BLContext& ctx) const {
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        if (!points_.empty() && hover_.has_value()) {
            TraceItem arc;
            if (preview(*hover_, arc)) {
                TraceLayer::paintItem(ctx, arc, origin, zoom);
            } else {
                // The first click only: a rubber band to where the pointer is (the radius in the centre mode).
                TraceLayer::paintItem(ctx, TraceItem::line(points_[0].x, points_[0].y, hover_->x, hover_->y), origin, zoom);
            }
        }
        paintSnap(ctx, lastSnap_, origin, zoom);
    }

}
