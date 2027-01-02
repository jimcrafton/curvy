#include "curvy/document/functionpaint.h"

#include <jitnodes/graph/ramp.h>

#include <algorithm>
#include <list>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace curvy {

    namespace {

        const char* const kOutputs[4] = {"Cd.x", "Cd.y", "Cd.z", "alpha"};
        constexpr int kTime = 4;   // after a, b, c and d

        bool ownName(const std::string& name) {
            return name == "x" || name == "y" || std::find(kOutputs, kOutputs + 4, name) != kOutputs + 4;
        }

    }

    FunctionPaint::FunctionPaint(const std::string& program) {
        try {
            spec_ = jitnodes::parseWrangle(program, {"a", "b", "c", "d", "time"}, {}, &declared_);
            if (!spec_.stringParams.empty()) {
                const std::string& text = spec_.stringParams.front().text;
                problem_ = SyntaxProblem::at(program, program.find('"' + text + '"'), "a paint cannot compare texts");
            }
            for (const jitnodes::WrangleParam& one : declared_) {
                if (one.ramp && !jitnodes::Ramp::check(one.rampDefault).empty()) {
                    problem_ = SyntaxProblem::at(program, program.find(one.name), "the ramp '" + one.name + "' needs points of its own");
                }
            }
        } catch (const std::runtime_error& error) {
            problem_ = SyntaxProblem::ofWrangle(program, error.what());
        }
        for (const jitnodes::ExprNode& node : spec_.graph.nodes()) {
            if (node.op == jitnodes::Op::index && !problem_) {
                problem_ = SyntaxProblem::at(program, program.find("sampleIndex"), "a paint has no sampleIndex");
            }
            usesTime_ = usesTime_ || (node.op == jitnodes::Op::param && node.index == kTime);
            if (node.op == jitnodes::Op::load && !ownName(spec_.channels[std::size_t(node.index)])) {
                reads_.push_back(spec_.channels[std::size_t(node.index)]);
            }
        }
        if (!problem_) {
            static jitnodes::KernelCompiler compiler;
            kernel_ = compiler.compile(spec_);
        }
    }

    std::shared_ptr<const FunctionPaint> FunctionPaint::of(const std::string& program) {
        constexpr std::size_t kMost = 64;
        static std::mutex guard;
        static std::list<std::pair<std::string, std::shared_ptr<const FunctionPaint>>> known;   // the last used first
        const std::lock_guard<std::mutex> lock(guard);
        const auto found = std::find_if(known.begin(), known.end(), [&program](const auto& one) { return one.first == program; });
        if (found != known.end()) {
            known.splice(known.begin(), known, found);
            return known.front().second;
        }
        known.emplace_front(program, std::make_shared<const FunctionPaint>(program));
        if (known.size() > kMost) {
            known.pop_back();
        }
        return known.front().second;
    }

    std::vector<float> FunctionPaint::paramsOf(const Gradient& paint) const {
        std::vector<float> values(std::size_t((std::max)(spec_.paramCount, kTime + 1)), 0.0f);
        for (std::size_t i = 0; i < paint.numbers.size(); ++i) {
            values[i] = float(paint.numbers[i]);
        }
        values[kTime] = float(paint.time);
        for (const jitnodes::WrangleParam& one : declared_) {
            const std::size_t slot = std::size_t(one.slot);
            if (!one.ramp) {
                values[slot] = one.value;
                continue;
            }
            const jitnodes::Ramp ramp = jitnodes::Ramp::parse(one.rampDefault);
            const float first = ramp.points().front().pos, span = ramp.points().back().pos - first;
            values[slot] = first;
            values[slot + 1] = span > 0.0f ? float(jitnodes::WrangleParam::rampSamples - 1) / span : 0.0f;
            const std::vector<float> table = ramp.bake(jitnodes::WrangleParam::rampSamples);
            std::copy(table.begin(), table.end(), values.begin() + std::ptrdiff_t(slot + 2));
        }
        return values;
    }

    float FunctionPaint::inputOf(const Gradient& paint, const std::string& name) {
        const auto found = std::find_if(paint.inputs.begin(), paint.inputs.end(), [&name](const auto& one) { return one.first == name; });
        return found != paint.inputs.end() ? found->second : name == "alpha" ? 1.0f : 0.0f;
    }

    FunctionPaint::Sampler::Sampler(std::shared_ptr<const FunctionPaint> function, const Gradient& paint, std::size_t block)
        : function_(std::move(function)), params_(function_->paramsOf(paint)), xs_(block), ys_(block) {
        std::vector<std::string> names = function_->spec().channels;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto found = std::find(names.begin(), names.end(), kOutputs[i]);
            outputs_[i] = std::size_t(found - names.begin());
            if (found == names.end()) {
                names.push_back(kOutputs[i]);
            }
        }
        for (const std::string& name : names) {
            channels_.emplace_back(block);
            constants_.push_back(inputOf(paint, name));
        }
    }

    void FunctionPaint::Sampler::run(std::size_t count) {
        const jitnodes::KernelSpec& spec = function_->spec();
        const std::size_t padded = jitnodes::padToLanes(count);
        for (std::size_t i = 0; i < channels_.size(); ++i) {
            const std::string name = i < spec.channels.size() ? spec.channels[i] : std::string();
            float* const to = channels_[i].data();
            if (name == "x" || name == "y") {
                const float* const from = name == "x" ? xs_.data() : ys_.data();
                std::copy(from, from + count, to);
                std::fill(to + count, to + padded, 0.0f);
            } else {
                std::fill(to, to + padded, constants_[i]);
            }
        }
        std::vector<void*> places;
        for (jitnodes::AlignedArray<float>& channel : channels_) {
            places.push_back(channel.data());
        }
        function_->kernel_->run(places.data(), params_.data(), padded);
    }

}
