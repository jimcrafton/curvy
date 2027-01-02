#pragma once

#include "curvy/base/syntaxproblem.h"
#include "curvy/document/gradient.h"

#include <jitnodes/core/alignedArray.h>
#include <jitnodes/jit/exprParser.h>
#include <jitnodes/jit/kernel.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The program of a function paint (docs/gradients-plan.md, PN-15), compiled: wrangle code run at each place of the box. It reads x and y,
    // the numbers a, b, c, d and time, the colour it starts with (Cd.x, Cd.y, Cd.z, alpha) and, by their names, number attributes of the shape;
    // it leaves the colour in Cd and alpha.
    // @reflect ignore=true
    class FunctionPaint {
    public:
        // What a paint without a program of its own has: the colour fading to white, as the other kinds start.
        static constexpr const char* kStarting = "Cd.x = lerp(Cd.x, 1, x);\nCd.y = lerp(Cd.y, 1, x);\nCd.z = lerp(Cd.z, 1, x);";

        explicit FunctionPaint(const std::string& program);
        // The same, compiled once for each text.
        static std::shared_ptr<const FunctionPaint> of(const std::string& program);

        // Why it cannot run; it then has no spec and is never run.
        const std::optional<SyntaxProblem>& problem() const { return problem_; }
        bool usesTime() const { return usesTime_; }
        // The attributes of the shape it reads.
        const std::vector<std::string>& reads() const { return reads_; }

        const jitnodes::KernelSpec& spec() const { return spec_; }
        // The values of the spec's parameters, and of what it reads that is no place, for a paint.
        std::vector<float> paramsOf(const Gradient& paint) const;
        static float inputOf(const Gradient& paint, const std::string& name);

        // Runs it over blocks of places.
        // @reflect ignore=true
        class Sampler {
        public:
            Sampler(std::shared_ptr<const FunctionPaint> function, const Gradient& paint, std::size_t block);
            float* x() { return xs_.data(); }
            float* y() { return ys_.data(); }
            // At the first `count` of them; then `channel` holds the red, green, blue and alpha (0 to 3) as the program left them.
            void run(std::size_t count);
            const float* channel(std::size_t index) const { return channels_[outputs_[index]].data(); }

        private:
            std::shared_ptr<const FunctionPaint> function_;
            std::vector<float> params_;
            jitnodes::AlignedArray<float> xs_, ys_;
            std::vector<jitnodes::AlignedArray<float>> channels_;   // of the spec, then those of the colour it does not name
            std::vector<float> constants_;                          // what each starts with
            std::size_t outputs_[4];
        };

    private:
        jitnodes::KernelSpec spec_;
        std::vector<jitnodes::WrangleParam> declared_;
        std::shared_ptr<const jitnodes::Kernel> kernel_;
        std::optional<SyntaxProblem> problem_;
        bool usesTime_ = false;
        std::vector<std::string> reads_;
    };

}
