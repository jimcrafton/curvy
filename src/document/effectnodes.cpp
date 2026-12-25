#include "curvy/document/effectnodes.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <mutex>
#include <utility>

namespace curvy {

    using jitnodes::FloatImage;

    namespace {

        constexpr float kLiftRange = 0.1f;
        constexpr float kWhiteBalanceStops = 0.5f;   // of red against blue, and of green, at either end
        const std::array<std::pair<const char*, const char*>, 3> kChannels = {{{"R", "channel:r"}, {"G", "channel:g"}, {"B", "channel:b"}}};

        // Rec. 709, linear light.
        float brightnessOf(const std::array<float, 3>& c) {
            return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        }

    }

    const std::vector<EffectType>& effectTypes() {
        static const std::vector<EffectType> types = {
            {gradeNodeType, "Colour grade", "Change a picture's exposure, contrast, saturation and colour balance"},
            {vignetteNodeType, "Vignette", "Darken or colour a picture towards its edges"}};
        return types;
    }

    std::string effectSummary(jitnodes::Network& network, jitnodes::NodeId effect) {
        const jitnodes::Node& node = network.node(effect);
        const std::unique_ptr<jitnodes::Node> fresh = jitnodes::NodeRegistry::instance().create(node.typeName());
        std::vector<std::string> parts;
        for (const std::string& name : node.floatNames()) {
            const float value = network.paramValue(effect, name), usual = fresh->getFloat(name);
            if (value == usual && name != "amount") {
                continue;
            }
            std::string part;
            for (const std::string& tag : node.paramTags(name)) {
                if (tag.rfind("group:", 0) == 0) {
                    part = tag.substr(6);
                }
            }
            if (part.empty()) {
                char text[32];
                std::snprintf(text, sizeof(text), usual == 0.0f ? " %+.2f" : " %.2f", double(value));
                part = name + text;
            }
            if (std::find(parts.begin(), parts.end(), part) == parts.end()) {
                parts.push_back(part);
            }
        }
        std::string text;
        for (const std::string& part : parts) {
            text += (text.empty() ? "" : ", ") + part;
        }
        return text.empty() ? "changes nothing yet" : text;
    }

    GradeNode::GradeNode() : ImageNode(gradeNodeType) {
        const auto declare = [this](const char* name, float value, const char* low, const char* high) {
            declareFloat(name, value);
            tagParam(name, std::string("min:") + low);
            tagParam(name, std::string("max:") + high);
            tagParam(name, "unit:0.01");
        };
        declare("exposure", 0.0f, "-10", "10");
        declare("contrast", 1.0f, "0", "4");
        declare("pivot", 0.18f, "0.001", "4");
        declare("saturation", 1.0f, "0", "4");
        declare("temperature", 0.0f, "-1", "1");
        declare("tint", 0.0f, "-1", "1");
        for (const char* group : {"lift", "gamma", "gain"}) {
            for (const auto& [suffix, channel] : kChannels) {
                const std::string name = std::string(group) + suffix;
                declare(name.c_str(), 0.5f, "0", "1");
                tagParam(name, std::string("group:") + group);
                tagParam(name, "kind:color");
                tagParam(name, channel);
            }
        }
    }

    bool GradeNode::changesPicture() const {
        for (const char* name : {"exposure", "temperature", "tint"}) {
            if (getFloat(name) != 0.0f) {
                return true;
            }
        }
        if (getFloat("contrast") != 1.0f || getFloat("saturation") != 1.0f) {
            return true;
        }
        for (const char* group : {"lift", "gamma", "gain"}) {
            for (const auto& [suffix, channel] : kChannels) {
                if (getFloat(std::string(group) + suffix) != 0.5f) {
                    return true;
                }
            }
        }
        return false;
    }

    void GradeNode::cookImage(FloatImage& picture, const jitnodes::ImageCook& cook) const {
        const float temperature = getFloat("temperature") * kWhiteBalanceStops, tint = getFloat("tint") * kWhiteBalanceStops;
        const std::array<float, 3> balance = {temperature, -tint, -temperature};
        std::array<float, 3> scale{}, lift{}, power{};
        for (std::size_t c = 0; c < 3; ++c) {
            const auto wheel = [&](const char* group) { return getFloat(std::string(group) + kChannels[c].first) * 2.0f - 1.0f; };
            scale[c] = std::exp2(getFloat("exposure") + balance[c]);
            lift[c] = wheel("lift") * kLiftRange;
            power[c] = std::exp2(-wheel("gamma"));
        }
        std::array<float, 3> gain{};
        for (std::size_t c = 0; c < 3; ++c) {
            gain[c] = std::exp2(getFloat(std::string("gain") + kChannels[c].first) * 2.0f - 1.0f);
        }
        const float contrast = (std::max)(getFloat("contrast"), 0.0f), pivot = (std::max)(getFloat("pivot"), 0.001f);
        const float saturation = (std::max)(getFloat("saturation"), 0.0f);
        const int width = picture.width;
        forEachRow(picture, cook.pool, [&](int, float* row) {
            for (float* px = row; px != row + std::ptrdiff_t(width) * 4; px += 4) {
                const float alpha = px[3];
                if (alpha <= 0.0f) {
                    continue;
                }
                std::array<float, 3> colour{};
                for (std::size_t c = 0; c < 3; ++c) {
                    float v = px[c] / alpha * scale[c] + lift[c];
                    if (power[c] != 1.0f) {
                        v = std::pow((std::max)(v, 0.0f), power[c]);
                    }
                    v *= gain[c];
                    if (contrast != 1.0f) {
                        v = pivot * std::pow((std::max)(v, 0.0f) / pivot, contrast);
                    }
                    colour[c] = v;
                }
                const float grey = brightnessOf(colour);
                for (std::size_t c = 0; c < 3; ++c) {
                    px[c] = (std::max)(grey + (colour[c] - grey) * saturation, 0.0f) * alpha;
                }
            }
        });
    }

    VignetteNode::VignetteNode() : ImageNode(vignetteNodeType) {
        const auto declare = [this](const char* name, float value, const char* low, const char* high) {
            declareFloat(name, value);
            tagParam(name, std::string("min:") + low);
            tagParam(name, std::string("max:") + high);
            tagParam(name, "unit:0.01");
        };
        declare("amount", 0.5f, "0", "1");
        declare("size", 0.6f, "0", "2");
        declare("roundness", 0.0f, "0", "1");
        declare("softness", 0.6f, "0", "2");
        declare("centreX", 0.5f, "0", "1");
        declare("centreY", 0.5f, "0", "1");
        for (const auto& [suffix, channel] : kChannels) {
            const std::string name = std::string("colour") + suffix;
            declare(name.c_str(), 0.0f, "0", "1");
            tagParam(name, "group:colour");
            tagParam(name, "kind:color");
            tagParam(name, channel);
        }
    }

    bool VignetteNode::changesPicture() const {
        return getFloat("amount") > 0.0f;
    }

    void VignetteNode::cookImage(FloatImage& picture, const jitnodes::ImageCook& cook) const {
        const float amount = std::clamp(getFloat("amount"), 0.0f, 1.0f);
        const float size = (std::max)(getFloat("size"), 0.0f), softness = (std::max)(getFloat("softness"), 1e-4f);
        const float roundness = std::clamp(getFloat("roundness"), 0.0f, 1.0f);
        std::array<float, 3> colour{};
        for (std::size_t c = 0; c < 3; ++c) {
            colour[c] = FloatImage::srgbToLinear((std::max)(getFloat(std::string("colour") + kChannels[c].first), 0.0f));
        }
        const float halfWidth = float(picture.width) * 0.5f, halfHeight = float(picture.height) * 0.5f;
        const float circle = (std::min)(halfWidth, halfHeight);
        const float acrossX = halfWidth + (circle - halfWidth) * roundness, acrossY = halfHeight + (circle - halfHeight) * roundness;
        const float centreX = getFloat("centreX") * float(picture.width), centreY = getFloat("centreY") * float(picture.height);
        const int width = picture.width;
        forEachRow(picture, cook.pool, [&](int y, float* row) {
            const float dy = (float(y) + 0.5f - centreY) / acrossY;
            for (int x = 0; x < width; ++x) {
                const float dx = (float(x) + 0.5f - centreX) / acrossX;
                const float t = std::clamp((std::sqrt(dx * dx + dy * dy) - size) / softness, 0.0f, 1.0f);
                const float mix = t * t * (3.0f - 2.0f * t) * amount;
                float* px = row + std::ptrdiff_t(x) * 4;
                for (std::size_t c = 0; c < 3; ++c) {
                    px[c] += (colour[c] * px[3] - px[c]) * mix;
                }
            }
        });
    }

    void registerEffectNodes() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
            const auto info = [](const std::string& type) {
                const std::vector<EffectType>& all = effectTypes();
                const auto found = std::find_if(all.begin(), all.end(), [&](const EffectType& each) { return each.type == type; });
                jitnodes::NodeTypeInfo result;
                result.description = found->description;
                result.author = "curvy";
                result.tags = {"image", "effect"};
                return result;
            };
            registry.registerType(gradeNodeType, [] { return std::make_unique<GradeNode>(); }, info(gradeNodeType));
            registry.registerType(vignetteNodeType, [] { return std::make_unique<VignetteNode>(); }, info(vignetteNodeType));
        });
    }

}
