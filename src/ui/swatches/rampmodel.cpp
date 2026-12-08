#include "curvy/ui/swatches/rampmodel.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curvy {

    namespace {

        struct Preset {
            const char* name;
            const char* text;
        };

        const Preset kPresets[] = {
            {"Linear", "0 0 linear, 1 1 linear"},
            {"Ease in", "0 0 monotone, 0.5 0.25 monotone, 1 1 linear"},
            {"Ease out", "0 0 monotone, 0.5 0.75 monotone, 1 1 linear"},
            {"S curve", "0 0 smooth, 1 1 linear"},
            {"Soft start", "0 0.15 monotone, 0.4 0.55 monotone, 1 1 linear"},
            {"Step", "0 0 constant, 0.5 1 constant, 1 1 linear"},
        };

    }

    RampModel::RampModel() : RampModel(jitnodes::Ramp()) {}

    RampModel::RampModel(const jitnodes::Ramp& ramp) : points_(ramp.points()) {}

    RampModel RampModel::fromText(const std::string& text, std::string* error) {
        const std::string problem = jitnodes::Ramp::check(text);
        if (error != nullptr) {
            *error = problem;
        }
        if (problem.empty()) {
            return RampModel(jitnodes::Ramp::parse(text));
        }
        return RampModel();
    }

    void RampModel::load(const std::string& text, std::string* error) {
        const std::string problem = jitnodes::Ramp::check(text);
        if (error != nullptr) {
            *error = problem;
        }
        points_ = (problem.empty() ? jitnodes::Ramp::parse(text) : jitnodes::Ramp()).points();
        selected_ = 0;
        changed();
    }

    void RampModel::changed() {
        onChanged(*this);
    }

    std::string RampModel::text() const {
        return ramp().toText();
    }

    jitnodes::Ramp RampModel::ramp() const {
        return jitnodes::Ramp(points_);
    }

    float RampModel::eval(float position) const {
        return ramp().eval(position);
    }

    std::string RampModel::setText(const std::string& text) {
        const std::string problem = jitnodes::Ramp::check(text);
        if (!problem.empty()) {
            return problem;
        }
        points_ = jitnodes::Ramp::parse(text).points();
        selected_ = std::min(selected_, points_.size() - 1);
        changed();
        return {};
    }

    void RampModel::select(std::size_t index) {
        if (index < points_.size() && index != selected_) {
            selected_ = index;
            changed();
        }
    }

    std::size_t RampModel::movePoint(std::size_t index, float position, float value, bool share) {
        if (index >= points_.size() || !std::isfinite(position) || !std::isfinite(value)) {
            return index;
        }
        const float gap = share ? 0.0f : kMinGap;
        const float low = index > 0 ? points_[index - 1].pos + gap : position;
        const float high = index + 1 < points_.size() ? points_[index + 1].pos - gap : position;
        points_[index].pos = low <= high ? std::clamp(position, low, high) : points_[index].pos;
        points_[index].value = value;
        selected_ = index;
        changed();
        return index;
    }

    std::size_t RampModel::setPosition(std::size_t index, float position, bool share) {
        if (index >= points_.size()) {
            return index;
        }
        return movePoint(index, position, points_[index].value, share);
    }

    std::size_t RampModel::setValue(std::size_t index, float value) {
        if (index >= points_.size()) {
            return index;
        }
        return movePoint(index, points_[index].pos, value, true);
    }

    void RampModel::setInterp(std::size_t index, jitnodes::RampInterp interp) {
        if (index < points_.size() && points_[index].interp != interp) {
            points_[index].interp = interp;
            changed();
        }
    }

    std::size_t RampModel::addPoint(float position) {
        if (!std::isfinite(position)) {
            return selected_;
        }
        const float value = eval(position);
        std::size_t at = 0;
        while (at < points_.size() && points_[at].pos <= position) {
            ++at;
        }
        jitnodes::RampPoint added;
        added.pos = position;
        added.value = value;
        added.interp = at > 0 ? points_[at - 1].interp : jitnodes::RampInterp::linear;
        points_.insert(points_.begin() + std::ptrdiff_t(at), added);
        selected_ = at;
        changed();
        return at;
    }

    bool RampModel::removePoint(std::size_t index) {
        if (index >= points_.size() || points_.size() <= 2) {
            return false;
        }
        points_.erase(points_.begin() + std::ptrdiff_t(index));
        selected_ = std::min(index, points_.size() - 1);
        changed();
        return true;
    }

    std::optional<std::size_t> RampModel::hit(float position, float value, float positionTolerance, float valueTolerance) const {
        std::optional<std::size_t> best;
        float bestDistance = 1.0f;
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const float dx = (points_[i].pos - position) / positionTolerance;
            const float dy = (points_[i].value - value) / valueTolerance;
            const float distance = dx * dx + dy * dy;
            if (distance <= bestDistance) {
                bestDistance = distance;
                best = i;
            }
        }
        return best;
    }

    std::vector<std::string> RampModel::presetNames() {
        std::vector<std::string> names;
        for (const Preset& preset : kPresets) {
            names.push_back(preset.name);
        }
        return names;
    }

    bool RampModel::applyPreset(const std::string& name) {
        for (const Preset& preset : kPresets) {
            if (name == preset.name) {
                points_ = jitnodes::Ramp::parse(preset.text).points();
                selected_ = 0;
                changed();
                return true;
            }
        }
        return false;
    }

}
