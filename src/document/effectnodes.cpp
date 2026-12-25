#include "curvy/document/effectnodes.h"

#include "curvy/document/flarenode.h"

#include <jitnodes/geo/imageFilters.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

        constexpr int kBloomBlurs = 5;
        constexpr float kGrainStrength = 0.25f;      // the deviation at an amount of 1, on the square root of the light

        // Rec. 709, linear light.
        float brightnessOf(const std::array<float, 3>& c) {
            return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        }

        std::uint32_t mixed(std::uint32_t h) {
            h = (h ^ (h >> 16)) * 0x7feb352du;
            h = (h ^ (h >> 15)) * 0x846ca68bu;
            return h ^ (h >> 16);
        }

        // Noise of mean 0 and variance 1 for a place of the grain's grid.
        float grainAt(std::uint32_t key, int x, int y) {
            const std::uint32_t h = mixed(mixed(key + std::uint32_t(x) * 0x9e3779b1u) + std::uint32_t(y) * 0x85ebca77u);
            return (float(h & 0xFFFFu) + float(h >> 16) - 65535.0f) * (2.4494897f / 65535.0f);
        }

        // The same between the places, with the variance kept.
        float grainBetween(std::uint32_t key, float x, float y) {
            const float left = std::floor(x), top = std::floor(y), fx = x - left, fy = y - top;
            const int ix = int(left), iy = int(top);
            const float a = (1.0f - fx) * (1.0f - fy), b = fx * (1.0f - fy), c = (1.0f - fx) * fy, d = fx * fy;
            const float sum = a * grainAt(key, ix, iy) + b * grainAt(key, ix + 1, iy) + c * grainAt(key, ix, iy + 1) + d * grainAt(key, ix + 1, iy + 1);
            return sum / std::sqrt(a * a + b * b + c * c + d * d);
        }

        std::string shortNumber(float value, bool withSign) {
            char text[32];
            const bool little = value != 0.0f && std::fabs(value) < 0.1f;
            std::snprintf(text, sizeof(text), withSign ? (little ? "%+.3g" : "%+.2f") : (little ? "%.3g" : "%.2f"), double(value));
            return text;
        }

    }

    const std::vector<EffectType>& effectTypes() {
        static const std::vector<EffectType> types = {
            {gradeNodeType, "Colour grade", "Change a picture's exposure, contrast, saturation and colour balance"},
            {bloomNodeType, "Bloom", "Let the bright parts of a picture glow"},
            {flareNodeType, "Lens flare", "Add the glow, streaks and ghosts a light makes in a lens"},
            {fringeNodeType, "Chromatic aberration", "Move a picture's red and blue apart towards its edges, as a lens does"},
            {vignetteNodeType, "Vignette", "Darken or colour a picture towards its edges"},
            {grainNodeType, "Grain", "Add film grain that changes from frame to frame"}};
        return types;
    }

    std::string effectSummary(jitnodes::Network& network, jitnodes::NodeId effect) {
        const jitnodes::Node& node = network.node(effect);
        const std::unique_ptr<jitnodes::Node> fresh = jitnodes::NodeRegistry::instance().create(node.typeName());
        std::vector<std::string> parts;
        if (node.typeName() == flareNodeType) {
            const std::vector<std::string>& presets = flarepresets::names();
            parts.push_back(presets[std::size_t(std::clamp<long>(std::lround(network.paramValue(effect, "preset")), 0, long(presets.size()) - 1))]);
            parts.push_back(node.getString("light").empty() ? "every light" : node.getString("light"));
        }
        for (const std::string& name : node.floatNames()) {
            if (node.typeName() == flareNodeType && name != "intensity") {
                continue;
            }
            const float value = network.paramValue(effect, name), usual = fresh->getFloat(name);
            if (value == usual && name != "amount" && name != "intensity") {
                continue;
            }
            std::string part;
            for (const std::string& tag : node.paramTags(name)) {
                if (tag.rfind("group:", 0) == 0) {
                    part = tag.substr(6);
                }
            }
            if (part.empty()) {
                part = name + " " + shortNumber(value, usual == 0.0f);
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

    BloomNode::BloomNode() : ImageNode(bloomNodeType) {
        const auto declare = [this](const std::string& name, float value, const char* high, const char* unit) {
            declareFloat(name, value);
            tagParam(name, "min:0");
            tagParam(name, std::string("max:") + high);
            tagParam(name, std::string("unit:") + unit);
        };
        declare("threshold", 0.7f, "16", "0.01");
        declare("knee", 0.3f, "4", "0.01");
        declare("radius", 0.15f, "1", "0.001");
        declare("intensity", 1.0f, "10", "0.01");
        for (const auto& [suffix, channel] : kChannels) {
            const std::string name = std::string("tint") + suffix;
            declare(name, 1.0f, "1", "0.01");
            tagParam(name, "group:tint");
            tagParam(name, "kind:color");
            tagParam(name, channel);
        }
    }

    bool BloomNode::changesPicture() const {
        return getFloat("intensity") > 0.0f;
    }

    void BloomNode::cookImage(FloatImage& picture, const jitnodes::ImageCook& cook) const {
        const float threshold = (std::max)(getFloat("threshold"), 0.0f), knee = std::clamp(getFloat("knee"), 0.0f, threshold);
        const int width = picture.width;
        std::vector<FloatImage> levels;   // the bright parts, each level half the size of the one before
        levels.push_back(picture);
        forEachRow(levels.front(), cook.pool, [&](int, float* row) {
            for (float* px = row; px != row + std::ptrdiff_t(width) * 4; px += 4) {
                const float bright = (std::max)({px[0], px[1], px[2]});
                float over = bright - threshold;
                if (knee > 0.0f && std::fabs(over) < knee) {
                    over = (over + knee) * (over + knee) / (4.0f * knee);
                }
                const float kept = over > 0.0f ? over / bright : 0.0f;
                for (int c = 0; c < 3; ++c) {
                    px[c] *= kept;
                }
                px[3] = 0.0f;
            }
        });

        // From the widest blur to the narrowest, each half as wide as the one before, on a picture small enough to make it cheap.
        const float widest = (std::max)(getFloat("radius"), 0.0f) * float(picture.height) * 0.5f;
        const auto levelOf = [&](float sigma) { return sigma >= 4.0f ? std::size_t(std::floor(std::log2(sigma * 0.5f))) : std::size_t(0); };
        while (levels.size() <= levelOf(widest) && (std::min)(levels.back().width, levels.back().height) > 1) {
            levels.push_back(jitnodes::imageFilters::halved(levels.back(), cook.pool));
        }
        FloatImage glow;
        std::size_t at = 0;
        const auto down = [&] {
            --at;
            glow = jitnodes::imageFilters::doubled(glow, levels[at].width, levels[at].height, cook.pool);
        };
        for (int i = 0; i < kBloomBlurs; ++i) {
            const float sigma = std::ldexp(widest, -i);
            const std::size_t level = (std::min)(levelOf(sigma), levels.size() - 1);
            while (at > level) {
                down();
            }
            // Halving and doubling blur a little themselves: (4^level - 1) / 3 pixels squared.
            const float size = std::ldexp(1.0f, int(level));
            const float left = (std::max)(sigma * sigma - (size * size - 1.0f) / 3.0f, 0.0f);
            FloatImage blurred = levels[level];
            jitnodes::imageFilters::blur(blurred, std::sqrt(left) / size, cook.pool);
            if (glow.empty()) {
                at = level;
                glow = std::move(blurred);
            } else {
                jitnodes::imageFilters::addWeighted(glow, blurred, 1.0f, cook.pool);
            }
        }
        while (at > 0) {
            down();
        }

        std::array<float, 3> scale{};
        for (std::size_t c = 0; c < 3; ++c) {
            const float tint = FloatImage::srgbToLinear((std::max)(getFloat(std::string("tint") + kChannels[c].first), 0.0f));
            scale[c] = tint * getFloat("intensity") / float(kBloomBlurs);
        }
        forEachRow(picture, cook.pool, [&](int y, float* row) {
            const float* add = glow.rgba.data() + std::size_t(y) * std::size_t(width) * 4u;
            for (float* px = row; px != row + std::ptrdiff_t(width) * 4; px += 4, add += 4) {
                float most = 0.0f;
                for (std::size_t c = 0; c < 3; ++c) {
                    const float light = (std::max)(add[c], 0.0f) * scale[c];
                    px[c] += light;
                    most = (std::max)(most, light);
                }
                px[3] += (std::max)(1.0f - px[3], 0.0f) * (std::min)(most, 1.0f);
            }
        });
    }

    FringeNode::FringeNode() : ImageNode(fringeNodeType) {
        declareFloat("amount", 0.004f);
        tagParam("amount", "min:0");
        tagParam("amount", "max:0.2");
        tagParam("amount", "unit:0.0005");
    }

    bool FringeNode::changesPicture() const {
        return getFloat("amount") > 0.0f;
    }

    void FringeNode::cookImage(FloatImage& picture, const jitnodes::ImageCook& cook) const {
        const float amount = (std::min)(getFloat("amount"), 0.5f);
        const FloatImage source = picture;
        const int width = picture.width, height = picture.height;
        const float centreX = float(width - 1) * 0.5f, centreY = float(height - 1) * 0.5f;
        const float red = 1.0f / (1.0f + amount), blue = 1.0f / (1.0f - amount);
        // Channel `c` and the alpha of the source at a place in pixels, between its pixels.
        const auto sample = [&](float x, float y, int c) {
            x = std::clamp(x, 0.0f, float(width - 1));
            y = std::clamp(y, 0.0f, float(height - 1));
            const int left = int(x), top = int(y);
            const int right = (std::min)(left + 1, width - 1), bottom = (std::min)(top + 1, height - 1);
            const float fx = x - float(left), fy = y - float(top);
            const auto mix = [&](int channel) {
                const auto value = [&](int px, int py) {
                    return source.rgba[(std::size_t(py) * std::size_t(width) + std::size_t(px)) * 4u + std::size_t(channel)];
                };
                const float upper = value(left, top) * (1.0f - fx) + value(right, top) * fx;
                const float lower = value(left, bottom) * (1.0f - fx) + value(right, bottom) * fx;
                return upper * (1.0f - fy) + lower * fy;
            };
            return std::pair<float, float>(mix(c), mix(3));
        };
        forEachRow(picture, cook.pool, [&](int y, float* row) {
            const float dy = float(y) - centreY;
            for (int x = 0; x < width; ++x) {
                const float dx = float(x) - centreX;
                float* px = row + std::ptrdiff_t(x) * 4;
                const auto r = sample(centreX + dx * red, centreY + dy * red, 0), b = sample(centreX + dx * blue, centreY + dy * blue, 2);
                px[0] = r.first;
                px[2] = b.first;
                px[3] = (std::max)({px[3], r.second, b.second});
            }
        });
    }

    GrainNode::GrainNode() : ImageNode(grainNodeType) {
        const auto declare = [this](const char* name, float value, const char* low, const char* high, const char* unit) {
            declareFloat(name, value);
            tagParam(name, std::string("min:") + low);
            tagParam(name, std::string("max:") + high);
            tagParam(name, std::string("unit:") + unit);
        };
        declare("amount", 0.2f, "0", "1", "0.01");
        declare("size", 0.002f, "0.0002", "0.1", "0.0001");
        declare("colour", 0.0f, "0", "1", "0.01");
        declare("response", 0.5f, "0", "1", "0.01");
        declare("seed", 0.0f, "0", "9999", "1");
    }

    bool GrainNode::changesPicture() const {
        return getFloat("amount") > 0.0f;
    }

    void GrainNode::cookImage(FloatImage& picture, const jitnodes::ImageCook& cook) const {
        const float strength = getFloat("amount") * kGrainStrength, response = std::clamp(getFloat("response"), 0.0f, 1.0f);
        const float colour = std::clamp(getFloat("colour"), 0.0f, 1.0f), even = std::sqrt((1.0f - colour) * (1.0f - colour) + colour * colour);
        const float step = 1.0f / ((std::max)(getFloat("size"), 1e-4f) * float(picture.height));   // places of the grid per pixel
        // A pixel that covers more than half a place takes the mean of several points in it, as a larger picture made small would have.
        const int points = std::clamp(int(std::ceil(step * 2.0f)), 1, 4);
        const std::uint32_t key = mixed(mixed(std::uint32_t(cook.frame()) + 0x6d2b79f5u) + std::uint32_t(std::lround(getFloat("seed"))));
        const std::array<std::uint32_t, 4> keys = {key, mixed(key + 1u), mixed(key + 2u), mixed(key + 3u)};
        const int width = picture.width;
        forEachRow(picture, cook.pool, [&](int y, float* row) {
            for (int x = 0; x < width; ++x) {
                float* px = row + std::ptrdiff_t(x) * 4;
                const float alpha = px[3];
                if (alpha <= 0.0f) {
                    continue;
                }
                const auto noise = [&](std::uint32_t which) {
                    float sum = 0.0f;
                    for (int j = 0; j < points; ++j) {
                        for (int i = 0; i < points; ++i) {
                            sum += grainBetween(which, (float(x) + (float(i) + 0.5f) / float(points)) * step,
                                                (float(y) + (float(j) + 0.5f) / float(points)) * step);
                        }
                    }
                    return sum / float(points * points);
                };
                const float light = std::sqrt((std::max)(brightnessOf({px[0], px[1], px[2]}) / alpha, 0.0f));
                const float here = strength * (1.0f - response * (std::min)(light, 1.0f));
                const float shared = colour < 1.0f ? noise(keys[0]) : 0.0f;
                for (std::size_t c = 0; c < 3; ++c) {
                    const float own = colour > 0.0f ? noise(keys[c + 1]) : 0.0f;
                    const float root = std::sqrt((std::max)(px[c] / alpha, 0.0f));
                    const float grained = (std::max)(root + (shared * (1.0f - colour) + own * colour) / even * here, 0.0f);
                    px[c] = grained * grained * alpha;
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
        registerFlareNode();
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
            registry.registerType(bloomNodeType, [] { return std::make_unique<BloomNode>(); }, info(bloomNodeType));
            registry.registerType(fringeNodeType, [] { return std::make_unique<FringeNode>(); }, info(fringeNodeType));
            registry.registerType(grainNodeType, [] { return std::make_unique<GrainNode>(); }, info(grainNodeType));
            registry.registerType(vignetteNodeType, [] { return std::make_unique<VignetteNode>(); }, info(vignetteNodeType));
        });
    }

}
