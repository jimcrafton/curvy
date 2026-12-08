#include "curvy/document/inputattributes.h"

#include <jitnodes/geo/pathMotion.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    double StrokeData::length() const {
        double total = 0.0;
        for (std::size_t i = 1; i < samples.size(); ++i) {
            total += std::hypot(samples[i].x - samples[i - 1].x, samples[i].y - samples[i - 1].y);
        }
        return total;
    }

    bool StrokeData::pen() const {
        return std::any_of(samples.begin(), samples.end(), [](const InputSample& s) { return s.pen; });
    }

    bool StrokeData::eraser() const {
        return std::any_of(samples.begin(), samples.end(), [](const InputSample& s) { return s.eraser; });
    }

    std::vector<AttributeSpec> TimeCalculator::outputs() const {
        return {{"t", "s", "seconds since the first sample"}};
    }

    void TimeCalculator::compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const {
        float* t = geometry.pointAttrib("t").data();
        for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
            t[i] = static_cast<float>(stroke.samples[i].time - stroke.samples.front().time);
        }
    }

    std::vector<AttributeSpec> PressureCalculator::outputs() const {
        return {{"pressure", "", "pen pressure 0..1 (1 for a mouse)"}, {"w", "", "brush width profile, starts as the pressure"}};
    }

    void PressureCalculator::compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const {
        float* pressure = geometry.pointAttrib("pressure").data();
        float* w = geometry.pointAttrib("w").data();
        for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
            const InputSample& s = stroke.samples[i];
            pressure[i] = s.hasPressure ? std::clamp(s.pressure, 0.0f, 1.0f) : 1.0f;
            w[i] = std::max(0.05f, pressure[i]);
        }
    }

    std::vector<AttributeSpec> TiltCalculator::outputs() const {
        return {{"tiltX", "deg", "pen tilt along x"}, {"tiltY", "deg", "pen tilt along y"}, {"twist", "deg", "pen barrel rotation"}};
    }

    void TiltCalculator::compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const {
        float* tiltX = geometry.pointAttrib("tiltX").data();
        float* tiltY = geometry.pointAttrib("tiltY").data();
        float* twist = geometry.pointAttrib("twist").data();
        for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
            const InputSample& s = stroke.samples[i];
            tiltX[i] = s.hasTilt ? s.tiltX : 0.0f;
            tiltY[i] = s.hasTilt ? s.tiltY : 0.0f;
            twist[i] = s.pen ? s.twist : 0.0f;
        }
    }

    std::vector<AttributeSpec> MotionCalculator::outputs() const {
        return {{"s", "units", "arc length from the start"},
                {"dt", "s", "time since the previous sample"},
                {"vx", "units/s", "smoothed velocity x"},
                {"vy", "units/s", "smoothed velocity y"},
                {"speed", "units/s", "smoothed speed"},
                {"ax", "units/s2", "change of vx per second"},
                {"ay", "units/s2", "change of vy per second"},
                {"accel", "units/s2", "change of speed per second"},
                {"heading", "rad", "direction of travel"}};
    }

    void MotionCalculator::compute(const StrokeData&, jitnodes::Geometry& geometry) const {
        jitnodes::PathMotionParams params;
        params.smoothing = smoothing_;
        jitnodes::PathMotion::compute(geometry, params);
    }

    InputAttributePipeline InputAttributePipeline::standard() {
        InputAttributePipeline pipeline;
        pipeline.add(std::make_unique<TimeCalculator>());
        pipeline.add(std::make_unique<PressureCalculator>());
        pipeline.add(std::make_unique<TiltCalculator>());
        pipeline.add(std::make_unique<MotionCalculator>());
        return pipeline;
    }

    void InputAttributePipeline::add(std::unique_ptr<InputAttributeCalculator> calculator) {
        calculators_.push_back(std::move(calculator));
    }

    std::vector<AttributeSpec> InputAttributePipeline::outputs() const {
        std::vector<AttributeSpec> all;
        for (const auto& calculator : calculators_) {
            const std::vector<AttributeSpec> specs = calculator->outputs();
            all.insert(all.end(), specs.begin(), specs.end());
        }
        return all;
    }

    std::shared_ptr<jitnodes::Geometry> InputAttributePipeline::build(const StrokeData& stroke) const {
        auto geometry = std::make_shared<jitnodes::Geometry>();
        if (stroke.empty()) {
            return geometry;
        }
        geometry->resizePoints(stroke.size());
        for (std::size_t i = 0; i < stroke.size(); ++i) {
            geometry->x()[i] = static_cast<float>(stroke.samples[i].x);
            geometry->y()[i] = static_cast<float>(stroke.samples[i].y);
        }
        jitnodes::Primitive prim;
        prim.start = 0;
        prim.count = static_cast<std::uint32_t>(stroke.size());
        prim.closed = stroke.closed;
        geometry->addPrimitive(prim);
        for (const auto& calculator : calculators_) {
            calculator->compute(stroke, *geometry);
        }
        geometry->setDetail("strokeLength", static_cast<float>(stroke.length()));
        geometry->setDetail("strokeDuration", static_cast<float>(stroke.duration()));
        geometry->setDetail("pen", stroke.pen() ? 1.0f : 0.0f);
        geometry->setDetail("eraser", stroke.eraser() ? 1.0f : 0.0f);
        return geometry;
    }

}
