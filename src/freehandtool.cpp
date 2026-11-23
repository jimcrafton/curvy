#include "curvy/freehandtool.h"

#include "curvy/canvasview.h"
#include "curvy/curvefit.h"
#include "curvy/selectionmodel.h"
#include "curvy/sketchdocument.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    void FreehandTool::setSmoothing(int value) {
        smoothing_ = std::max(0, std::min(100, value));
    }

    void FreehandTool::setStrokeWidth(double value) {
        strokeWidth_ = std::max(0.1, std::min(200.0, value));
    }

    void FreehandTool::setNibWidth(double value) {
        nibWidth_ = std::max(0.5, std::min(200.0, value));
    }

    void FreehandTool::setNibAngle(double degrees) {
        nibAngle_ = std::max(-180.0, std::min(180.0, degrees));
    }

    void FreehandTool::setNibRoundness(double percent) {
        nibRoundness_ = std::max(1.0, std::min(100.0, percent));
    }

    void FreehandTool::cancel() {
        if (drawing_ || !samples_.empty()) {
            drawing_ = false;
            samples_.clear();
            pressures_.clear();
            context_.canvas.style().markDirty();
        }
    }

    bool FreehandTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        samples_.assign(1, event.document);
        pressures_.assign(1, std::max(0.05f, event.pressure));
        drawing_ = true;
        context_.canvas.style().markDirty();
        return true;
    }

    void FreehandTool::inputMove(const ToolEvent& event) {
        if (!drawing_) {
            return;
        }
        const double gap = 1.5 / double(context_.canvas.zoom());
        const BLPoint& last = samples_.back();
        if (std::hypot(event.document.x - last.x, event.document.y - last.y) >= gap) {
            samples_.push_back(event.document);
            pressures_.push_back(std::max(0.05f, event.pressure));
            context_.canvas.style().markDirty();
        }
    }

    void FreehandTool::inputUp(const ToolEvent& event) {
        if (!drawing_) {
            return;
        }
        inputMove(event);
        finish();
    }

    bool FreehandTool::keyDown(const ToolKeyEvent& event) {
        if (drawing_ && event.vk == vkEscape) {
            cancel();
            return true;
        }
        return false;
    }

    NodeRef FreehandTool::targetObject() {
        SketchDocument& document = context_.document;
        const NodeRef& isolated = context_.selection.isolation();
        if (isolated.valid()) {
            return isolated;
        }
        const std::vector<NodeRef> layers = document.childrenOf();
        if (!layers.empty()) {
            return layers.back();
        }
        return document.addLayer();
    }

    // The pressure at each anchor (anchors sit on samples, so the nearest sample gives it, averaged with its neighbours against jitter); empty
    // when the pressure hardly changed.
    std::vector<float> FreehandTool::anchorWidths(const std::vector<BLPoint>& points, const std::vector<float>& pressure, const std::vector<CurveFit::Anchor>& anchors) {
        std::vector<float> widths;
        if (pressure.size() != points.size() || pressure.empty()) {
            return widths;
        }
        const auto range = std::minmax_element(pressure.begin(), pressure.end());
        if (*range.second - *range.first < 0.05f) {
            return widths;
        }
        for (const CurveFit::Anchor& anchor : anchors) {
            std::size_t nearest = 0;
            double best = 1e300;
            for (std::size_t i = 0; i < points.size(); ++i) {
                const double distance = std::hypot(points[i].x - anchor.point.x, points[i].y - anchor.point.y);
                if (distance < best) {
                    best = distance;
                    nearest = i;
                }
            }
            const std::size_t from = nearest >= 2 ? nearest - 2 : 0;
            const std::size_t to = std::min(points.size() - 1, nearest + 2);
            float sum = 0.0f;
            for (std::size_t i = from; i <= to; ++i) {
                sum += pressure[i];
            }
            widths.push_back(sum / float(to - from + 1));
        }
        return widths;
    }

    bool FreehandTool::finish() {
        std::vector<BLPoint> points = std::move(samples_);
        std::vector<float> pressure = std::move(pressures_);
        samples_.clear();
        pressures_.clear();
        drawing_ = false;
        context_.canvas.style().markDirty();
        if (points.size() < 3) {
            return false;
        }
        const double zoom = double(context_.canvas.zoom());
        double length = 0.0;
        for (std::size_t i = 1; i < points.size(); ++i) {
            length += std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
        }
        if (length * zoom < 4.0) {
            return false;   // a click, not a stroke
        }
        // A hand shakes: smooth the samples lightly first (the ends stay put) so the fit follows the stroke rather than the tremor. The option
        // moves the fit tolerance from 0.5 to 5.5 screen pixels.
        points = CurveFit::smooth(points, 2);
        const std::vector<CurveFit::Anchor> anchors = CurveFit::fit(points, (0.5 + 0.05 * double(smoothing_)) / zoom);
        if (anchors.size() < 2) {
            return false;
        }
        const std::vector<float> widths = anchorWidths(points, pressure, anchors);
        std::vector<SketchDocument::PathPoint> controls;
        const std::vector<BLPoint> controlPoints = CurveFit::controlPoints(anchors);
        for (std::size_t k = 0; k < controlPoints.size(); ++k) {
            // Control points run anchor, out, in, anchor, ...: a handle takes the width of the anchor it belongs to.
            const std::size_t anchor = (k + 1) / 3;
            controls.push_back({float(controlPoints[k].x), float(controlPoints[k].y), widths.empty() ? 1.0f : widths[std::min(anchor, widths.size() - 1)]});
        }
        SketchDocument::PathLook look;
        if (brush_) {
            look.hasFill = true;
            look.hasStroke = false;
            look.calligraphy = true;
            look.nibWidth = float(nibWidth_);
            look.nibAngle = float(nibAngle_);
            look.nibRoundness = float(nibRoundness_);
        } else if (!widths.empty()) {
            // Pen pressure: a round nib scaled by `w` along the path, in the graph, rather than a stroke the canvas would have to widen.
            look.hasFill = true;
            look.hasStroke = false;
            look.calligraphy = true;
            look.nibWidth = float(strokeWidth_);
            look.nibAngle = 0.0f;
            look.nibRoundness = 100.0f;
        } else {
            look.hasFill = false;
            look.hasStroke = true;
            look.strokeWidth = float(strokeWidth_);
        }
        try {
            lastPath_ = context_.document.addPath(targetObject(), controls, false, true, look, brush_ ? "Brush Path" : "Freehand Path");
            context_.say(brush_ ? "Brush stroke added" : "Freehand path added");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        return true;
    }

    std::vector<ToolOption> FreehandTool::options() {
        ToolOption smoothing;
        smoothing.id = "smoothing";
        smoothing.label = "Smoothing";
        smoothing.kind = ToolOption::Kind::Number;
        smoothing.min = 0.0;
        smoothing.max = 100.0;
        smoothing.reset = 40.0;
        smoothing.get = [this]() { return double(smoothing_); };
        smoothing.set = [this](double value) { setSmoothing(int(std::lround(value))); };

        const auto number = [](const char* id, const char* label, double low, double high, double reset, std::function<double()> get, std::function<void(double)> set) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Number;
            option.min = low;
            option.max = high;
            option.reset = reset;
            option.get = std::move(get);
            option.set = std::move(set);
            return option;
        };
        if (brush_) {
            return {smoothing, number("nibWidth", "Nib size", 0.5, 100.0, 8.0, [this]() { return nibWidth_; }, [this](double v) { setNibWidth(v); }),
                    number("nibAngle", "Nib angle", -180.0, 180.0, 45.0, [this]() { return nibAngle_; }, [this](double v) { setNibAngle(v); }),
                    number("nibRoundness", "Nib roundness", 1.0, 100.0, 25.0, [this]() { return nibRoundness_; }, [this](double v) { setNibRoundness(v); })};
        }
        ToolOption width;
        width.id = "strokeWidth";
        width.label = "Stroke width";
        width.kind = ToolOption::Kind::Number;
        width.min = 0.1;
        width.max = 50.0;
        width.reset = 2.0;
        width.get = [this]() { return strokeWidth_; };
        width.set = [this](double value) { setStrokeWidth(value); };
        return {smoothing, width};
    }

    void FreehandTool::paintOverlay(BLContext& ctx) const {
        if (samples_.size() < 2) {
            return;
        }
        BLPath path;
        const BLPoint first = context_.canvas.toView(samples_[0]);
        path.move_to(first.x, first.y);
        for (std::size_t i = 1; i < samples_.size(); ++i) {
            const BLPoint p = context_.canvas.toView(samples_[i]);
            path.line_to(p.x, p.y);
        }
        ctx.set_stroke_style(BLRgba32(0xFF202020u));
        ctx.set_stroke_join(BL_STROKE_JOIN_ROUND);
        ctx.set_stroke_caps(BL_STROKE_CAP_ROUND);
        const double full = std::max(1.0, (brush_ ? nibWidth_ * 0.5 : strokeWidth_) * double(context_.canvas.zoom()));
        const auto range = std::minmax_element(pressures_.begin(), pressures_.end());
        if (pressures_.size() == samples_.size() && *range.second - *range.first >= 0.05f) {
            // The line swells with the pen as it will once drawn: each piece as wide as the mean pressure at its two ends says.
            for (std::size_t i = 1; i < samples_.size(); ++i) {
                const BLPoint a = context_.canvas.toView(samples_[i - 1]);
                const BLPoint b = context_.canvas.toView(samples_[i]);
                ctx.set_stroke_width(std::max(1.0, full * 0.5 * double(pressures_[i - 1] + pressures_[i])));
                ctx.stroke_line(a.x, a.y, b.x, b.y);
            }
            return;
        }
        ctx.set_stroke_width(full);
        ctx.stroke_path(path);
    }

}
