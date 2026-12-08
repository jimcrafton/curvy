#pragma once

#include "curvy/document/inputstroke.h"

#include <jitnodes/geo/geometry.h>

#include <memory>
#include <string>
#include <vector>

namespace curvy {

    // What a calculator adds, for the UI and for scripts.
    struct AttributeSpec {
        std::string name;
        std::string unit;
        std::string description;
    };

    // Adds point attributes to the geometry made from a stroke (x and y are already there, one open polyline). The whole stroke is recomputed
    // each time (strokes are short, and the neighbour-aware ones need every sample), so a live preview just builds the geometry again.
    // @reflect ignore=true
    class InputAttributeCalculator {
    public:
        virtual ~InputAttributeCalculator() = default;
        virtual std::string name() const = 0;
        virtual std::vector<AttributeSpec> outputs() const = 0;
        virtual void compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const = 0;
    };

    // `t`: seconds since the first sample.
    // @reflect ignore=true
    class TimeCalculator : public InputAttributeCalculator {
    public:
        std::string name() const override { return "time"; }
        std::vector<AttributeSpec> outputs() const override;
        void compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const override;
    };

    // `pressure` (1 for a mouse) and `w`, the brush width profile, which starts out as the pressure (never below 0.05).
    // @reflect ignore=true
    class PressureCalculator : public InputAttributeCalculator {
    public:
        std::string name() const override { return "pressure"; }
        std::vector<AttributeSpec> outputs() const override;
        void compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const override;
    };

    // `tiltX`, `tiltY`, `twist` (0 for a mouse).
    // @reflect ignore=true
    class TiltCalculator : public InputAttributeCalculator {
    public:
        std::string name() const override { return "tilt"; }
        std::vector<AttributeSpec> outputs() const override;
        void compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const override;
    };

    // `s`, `dt`, `vx`, `vy`, `speed`, `ax`, `ay`, `accel`, `heading`, by jitnodes' PathMotion (the same code as the pathMotion node). Needs `t`.
    // @reflect ignore=true
    class MotionCalculator : public InputAttributeCalculator {
    public:
        explicit MotionCalculator(float smoothing = 0.3f) : smoothing_(smoothing) {}
        std::string name() const override { return "motion"; }
        std::vector<AttributeSpec> outputs() const override;
        void compute(const StrokeData& stroke, jitnodes::Geometry& geometry) const override;

    private:
        float smoothing_;
    };

    // An ordered list of calculators, run in turn on the geometry made from a stroke.
    // @reflect ignore=true
    class InputAttributePipeline {
    public:
        // Time, pressure, tilt, then motion: every attribute of docs/input-assets.md.
        static InputAttributePipeline standard();

        void add(std::unique_ptr<InputAttributeCalculator> calculator);
        std::size_t size() const { return calculators_.size(); }
        const InputAttributeCalculator& at(std::size_t index) const { return *calculators_[index]; }
        std::vector<AttributeSpec> outputs() const;

        // One open polyline through the samples with every calculator's attributes, and the detail values `strokeLength`, `strokeDuration`,
        // `pen` (0 mouse, 1 pen) and `eraser`. A stroke with no samples gives an empty geometry.
        std::shared_ptr<jitnodes::Geometry> build(const StrokeData& stroke) const;

    private:
        std::vector<std::unique_ptr<InputAttributeCalculator>> calculators_;
    };

}
