#include "curvy/document/timelinecurves.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace curvy {

    namespace {
        constexpr float kAutomaticInfluence = 1.0f / 3.0f;

        float influenceOf(const jitnodes::Keyframe& key, float influence) {
            if (key.tangent == jitnodes::KeyTangent::automatic) {
                return kAutomaticInfluence;
            }
            return std::clamp(influence, 0.0f, 1.0f);
        }
    }

    bool timelinecurves::isCurve(const TimelineRow& row) {
        if (row.kind != TimelineRowKind::Param || row.poses) {
            return false;
        }
        if (!row.expression.empty()) {
            return !row.samples.empty();
        }
        return !row.keyframes.empty() && !row.stepped;
    }

    std::uint32_t timelinecurves::colourOf(const std::string& param) {
        static const std::pair<const char*, std::uint32_t> known[] = {{"tx", 0x6FA8DC}, {"ty", 0xFFB454}, {"rot", 0xE8604C}, {"sx", 0x46B07A},
                                                                      {"sy", 0x7FD1B9}, {"skew", 0xF2C14E}, {"px", 0xC9A27A}, {"py", 0xD98EBF},
                                                                      {"opacity", 0xD8D8D8}};
        for (const auto& entry : known) {
            if (param == entry.first) {
                return entry.second;
            }
        }
        constexpr std::uint32_t others[] = {0x6FA8DC, 0xFFB454, 0x46B07A, 0xE8604C, 0x7FD1B9, 0xF2C14E, 0xD98EBF, 0xC9A27A};
        return others[std::hash<std::string>()(param) % std::size(others)];
    }

    double timelinecurves::valueAt(const TimelineRow& row, double frame, double fps) {
        if (!row.keyframes.empty()) {
            return jitnodes::evaluateKeyframes(row.keyframes, frame / fps);
        }
        const std::vector<std::pair<double, float>>& samples = row.samples;
        if (samples.empty()) {
            return 0.0;
        }
        if (frame <= samples.front().first) {
            return samples.front().second;
        }
        if (frame >= samples.back().first) {
            return samples.back().second;
        }
        const auto after = std::upper_bound(samples.begin(), samples.end(), frame,
                                            [](double at, const std::pair<double, float>& sample) { return at < sample.first; });
        const auto before = after - 1;
        const double u = (frame - before->first) / (after->first - before->first);
        return before->second + (after->second - before->second) * u;
    }

    std::optional<TimelineValueRange> timelinecurves::extent(const TimelineRow& row, const FrameRange& range, double fps) {
        if (!isCurve(row)) {
            return std::nullopt;
        }
        double low = valueAt(row, double(range.first), fps), high = low;
        const auto include = [&low, &high](double value) {
            low = (std::min)(low, value);
            high = (std::max)(high, value);
        };
        constexpr int kSamples = 400;
        const double span = (std::max)(double(range.last - range.first), 1.0);
        for (int i = 1; i <= kSamples; ++i) {
            include(valueAt(row, double(range.first) + span * double(i) / kSamples, fps));
        }
        for (std::size_t i = 0; i < row.keyframes.size(); ++i) {
            include(row.keyframes[i].value);
            const TimelineKeyHandles handles = handlesOf(row.keyframes, i, fps);
            if (handles.in) {
                include(handles.in->value);
            }
            if (handles.out) {
                include(handles.out->value);
            }
        }
        if (high - low < 1e-6) {
            const double pad = (std::max)(std::fabs(low) * 0.1, 1.0);
            low -= pad;
            high += pad;
        }
        return TimelineValueRange{low, high};
    }

    TimelineKeyHandles timelinecurves::handlesOf(const std::vector<jitnodes::Keyframe>& keys, std::size_t index, double fps) {
        TimelineKeyHandles handles;
        if (index >= keys.size()) {
            return handles;
        }
        const jitnodes::Keyframe& key = keys[index];
        const jitnodes::KeySlopes slopes = jitnodes::keySlopes(keys, index);
        if (index + 1 < keys.size() && key.interp == jitnodes::KeyInterp::bezier) {
            const double reach = double(influenceOf(key, key.outInfluence)) * (keys[index + 1].time - key.time);
            handles.out = TimelineCurvePoint{(key.time + reach) * fps, double(key.value) + double(slopes.outSlope) * reach};
        }
        if (index > 0 && keys[index - 1].interp == jitnodes::KeyInterp::bezier) {
            const double reach = double(influenceOf(key, key.inInfluence)) * (key.time - keys[index - 1].time);
            handles.in = TimelineCurvePoint{(key.time - reach) * fps, double(key.value) - double(slopes.inSlope) * reach};
        }
        return handles;
    }

    void timelinecurves::setHandle(std::vector<jitnodes::Keyframe>& keys, std::size_t index, bool out, TimelineCurvePoint to, double fps, bool broken) {
        if (index >= keys.size() || (out && index + 1 >= keys.size()) || (!out && index == 0)) {
            return;
        }
        jitnodes::Keyframe& key = keys[index];
        if (key.tangent == jitnodes::KeyTangent::automatic) {
            const jitnodes::KeySlopes slopes = jitnodes::keySlopes(keys, index);
            key.tangent = jitnodes::KeyTangent::free;
            key.inSlope = slopes.inSlope;
            key.outSlope = slopes.outSlope;
            key.inInfluence = kAutomaticInfluence;
            key.outInfluence = kAutomaticInfluence;
        }
        const double span = out ? keys[index + 1].time - key.time : key.time - keys[index - 1].time;
        const double reach = std::clamp(out ? to.frame / fps - key.time : key.time - to.frame / fps, span * 0.01, span);
        const float slope = float(out ? (to.value - double(key.value)) / reach : (double(key.value) - to.value) / reach);
        if (out) {
            key.outInfluence = float(reach / span);
            key.outSlope = slope;
        } else {
            key.inInfluence = float(reach / span);
            key.inSlope = slope;
        }
        if (!broken) {
            (out ? key.inSlope : key.outSlope) = slope;
        }
    }

}
