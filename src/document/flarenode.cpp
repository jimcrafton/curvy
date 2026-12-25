#include "curvy/document/flarenode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <random>
#include <utility>

namespace curvy {

    using jitnodes::FloatImage;
    using jitnodes::SceneLight;

    namespace {

        constexpr float kPi = 3.14159265f;
        constexpr float kEdgeFade = 0.05f;    // picture heights past the edge over which everything but the ghosts goes
        constexpr float kGhostFade = 0.6f;    // and the ghosts
        constexpr float kThinnest = 0.7f;     // pixels; a thinner line would break up into dots
        constexpr int kUsualStreaks = 6;
        constexpr int kMostSpecks = 400;
        const std::array<std::pair<const char*, const char*>, 3> kChannels = {{{"R", "channel:r"}, {"G", "channel:g"}, {"B", "channel:b"}}};

        using Colour = std::array<float, 3>;
        using Parts = std::map<std::string, float>;

        // What a new flare has, and with it the first preset.
        const Parts& softParts() {
            static const Parts parts = {
                {"glow", 1.0f}, {"glowSize", 0.35f}, {"glowLevel", 0.6f},
                {"halo", 1.0f}, {"haloSize", 0.25f}, {"haloWidth", 0.015f}, {"haloLevel", 0.08f},
                {"streaks", 0.0f}, {"streakCount", 0.0f}, {"streakLength", 0.4f}, {"streakRotation", 0.0f}, {"streakLevel", 0.8f},
                {"anamorphic", 0.0f}, {"anamorphicLength", 0.6f}, {"anamorphicWidth", 0.004f}, {"anamorphicLevel", 0.8f},
                {"anamorphicR", 0.45f}, {"anamorphicG", 0.65f}, {"anamorphicB", 1.0f},
                {"ghosts", 1.0f}, {"ghostCount", 5.0f}, {"ghostSpread", 1.0f}, {"ghostSize", 0.06f}, {"ghostShift", 0.4f}, {"ghostLevel", 0.06f},
                {"dust", 0.0f}, {"dustAmount", 0.5f}, {"dustSize", 0.008f}, {"dustLevel", 0.15f}};
            return parts;
        }

        const std::vector<std::pair<std::string, Parts>>& presets() {
            static const std::vector<std::pair<std::string, Parts>> all = [] {
                const auto with = [](const Parts& changes) {
                    Parts parts = softParts();
                    for (const auto& [name, value] : changes) {
                        parts[name] = value;
                    }
                    return parts;
                };
                return std::vector<std::pair<std::string, Parts>>{
                    {"Soft", softParts()},
                    {"Starburst", with({{"glowSize", 0.2f}, {"halo", 0.0f}, {"streaks", 1.0f}, {"ghosts", 0.0f}})},
                    {"Anamorphic", with({{"glowSize", 0.15f}, {"halo", 0.0f}, {"anamorphic", 1.0f}, {"ghostCount", 4.0f}, {"ghostShift", 0.7f}})},
                    {"Film", with({{"haloSize", 0.3f}, {"haloLevel", 0.12f}, {"streaks", 1.0f}, {"streakLength", 0.25f}, {"streakLevel", 0.4f},
                                   {"ghostCount", 8.0f}, {"ghostSpread", 1.3f}, {"ghostSize", 0.09f}, {"ghostShift", 0.6f}, {"dust", 1.0f}})}};
            }();
            return all;
        }

        // The same numbers on every machine: from the generator's bits, not a library distribution.
        class Numbers {
        public:
            explicit Numbers(std::uint32_t seed) : bits_(seed) {}
            float next() { return float(bits_() >> 8) / 16777216.0f; }

        private:
            std::mt19937 bits_;
        };

        // 1 below `from`, 0 above `to`, smooth between.
        float fall(float from, float to, float at) {
            const float t = std::clamp((at - from) / (std::max)(to - from, 1e-6f), 0.0f, 1.0f);
            return 1.0f - t * t * (3.0f - 2.0f * t);
        }

        float bell(float distance, float width) {
            const float t = distance / width;
            return t > -4.0f && t < 4.0f ? std::exp(-t * t) : 0.0f;
        }

        // A disc, or a polygon with corners `rotation` radians clockwise of up, and light of its own around (x, y).
        struct Spot {
            float x = 0.0f, y = 0.0f, radius = 0.0f, soft = 1.0f;
            int corners = 0;
            float rotation = 0.0f;
            Colour light{};
            float rim = 0.0f;   // how much brighter its edge is than its middle

            float at(float px, float py) const {
                const float dx = px - x, dy = py - y;
                float distance = std::sqrt(dx * dx + dy * dy);
                if (corners >= 3 && distance > 0.0f) {
                    const float part = 2.0f * kPi / float(corners);
                    const float angle = std::atan2(dx, -dy) - rotation;
                    const float off = angle - (std::floor(angle / part) + 0.5f) * part;
                    distance *= std::cos(off) / std::cos(part * 0.5f);
                }
                const float inside = fall(radius - soft * 0.5f, radius + soft * 0.5f, distance);
                const float edge = radius > 0.0f ? (std::min)(distance / radius, 1.0f) : 0.0f;
                return inside * (1.0f - rim + rim * edge * edge);
            }
        };

        // The parts of one light that lie around it, ready to be asked for a pixel.
        struct Around {
            float x = 0.0f, y = 0.0f;
            Colour light{};
            float glowSize = 0.0f, glowLevel = 0.0f;
            float haloSize = 0.0f, haloWidth = 1.0f, haloLevel = 0.0f;
            int streaks = 0;
            float streakLength = 0.0f, streakWidth = 1.0f, streakTurn = 0.0f, streakLevel = 0.0f;
            float lineLength = 0.0f, lineWidth = 1.0f;
            Colour line{};   // the anamorphic streak's colour and level

            void add(float px, float py, float* rgb) const {
                const float dx = px - x, dy = py - y, distance = std::sqrt(dx * dx + dy * dy);
                float grey = 0.0f;
                if (glowLevel > 0.0f && distance < glowSize) {
                    const float t = 1.0f - distance / glowSize;
                    grey += glowLevel * t * t * t;
                }
                if (streakLevel > 0.0f && distance < streakLength) {
                    const float part = 2.0f * kPi / float(streaks);
                    const float angle = std::atan2(dx, -dy) - streakTurn;
                    const float off = std::fabs(angle - std::round(angle / part) * part);
                    const float t = 1.0f - distance / streakLength;
                    grey += off < kPi * 0.5f ? streakLevel * t * t * bell(distance * std::sin(off), (std::max)(streakWidth * (0.3f + 0.7f * t), kThinnest)) : 0.0f;
                }
                for (std::size_t c = 0; c < 3; ++c) {
                    float value = grey;
                    if (haloLevel > 0.0f) {
                        value += haloLevel * bell(distance - haloSize * (1.04f - 0.04f * float(c)), haloWidth);   // red outermost
                    }
                    if (line[c] > 0.0f && std::fabs(dx) < lineLength) {
                        const float t = 1.0f - std::fabs(dx) / lineLength;
                        value += line[c] * t * t * bell(dy, lineWidth);
                    }
                    rgb[c] += value * light[c];
                }
            }
        };

        // Red, yellow, green, blue ... as `turn` goes from 0 to 1, no brighter than white; white at a `strength` of 0.
        Colour rainbow(float turn, float strength) {
            Colour colour{};
            for (std::size_t c = 0; c < 3; ++c) {
                const float wave = 0.5f + 0.5f * std::cos(2.0f * kPi * (turn - float(c) / 3.0f));
                colour[c] = 1.0f - strength + strength * wave;
            }
            return colour;
        }

    }

    FlareNode::FlareNode() : ImageNode(flareNodeType) {
        declareString("light", "");
        const auto declare = [this](const std::string& name, float value, const char* high, const char* unit, const char* low = "0") {
            declareFloat(name, value);
            tagParam(name, std::string("min:") + low);
            tagParam(name, std::string("max:") + high);
            tagParam(name, std::string("unit:") + unit);
        };
        const auto part = [&](const std::string& name, const char* high, const char* unit) { declare(name, softParts().at(name), high, unit); };
        const auto choice = [&](const std::string& name) {
            part(name, "1", "1");
            tagParam(name, "choices:Off,On");
        };
        declare("preset", 1.0f, "4", "1");
        std::string choices;
        for (const std::string& name : flarepresets::names()) {
            choices += (choices.empty() ? "" : ",") + name;
        }
        tagParam("preset", "choices:" + choices);
        declare("intensity", 1.0f, "10", "0.01");
        choice("glow");
        part("glowSize", "4", "0.01");
        part("glowLevel", "10", "0.01");
        choice("halo");
        part("haloSize", "4", "0.01");
        part("haloWidth", "1", "0.001");
        part("haloLevel", "10", "0.01");
        choice("streaks");
        part("streakCount", "64", "1");
        part("streakLength", "4", "0.01");
        part("streakRotation", "360", "1");
        tagParam("streakRotation", "quantity:angle");
        part("streakLevel", "10", "0.01");
        choice("anamorphic");
        part("anamorphicLength", "4", "0.01");
        part("anamorphicWidth", "1", "0.001");
        part("anamorphicLevel", "10", "0.01");
        for (const auto& [suffix, channel] : kChannels) {
            const std::string name = std::string("anamorphic") + suffix;
            part(name, "1", "0.01");
            tagParam(name, "group:anamorphicColour");
            tagParam(name, "kind:color");
            tagParam(name, channel);
        }
        choice("ghosts");
        part("ghostCount", "32", "1");
        part("ghostSpread", "4", "0.01");
        part("ghostSize", "2", "0.001");
        part("ghostShift", "1", "0.01");
        part("ghostLevel", "10", "0.01");
        choice("dust");
        part("dustAmount", "1", "0.01");
        part("dustSize", "0.2", "0.001");
        part("dustLevel", "10", "0.01");
        declare("seed", 0.0f, "9999", "1");
    }

    bool FlareNode::takes(const SceneLight& light) const {
        const std::string& wanted = getString("light");
        return wanted.empty() || wanted == light.name || wanted == light.label;
    }

    bool FlareNode::changesPicture() const {
        return getFloat("intensity") > 0.0f && (on("glow") || on("halo") || on("streaks") || on("anamorphic") || on("ghosts") || on("dust"));
    }

    bool FlareNode::changesPicture(const jitnodes::ImageCook& cook) const {
        return changesPicture() && std::any_of(cook.lights.begin(), cook.lights.end(), [this](const SceneLight& light) {
                   return takes(light) && light.cover < 1.0f && light.outside < kGhostFade;
               });
    }

    void FlareNode::cookImage(FloatImage& picture, const jitnodes::ImageCook& cook) const {
        const float width = float(picture.width), height = float(picture.height);
        const auto value = [this](const char* name) { return (std::max)(getFloat(name), 0.0f); };
        const std::uint32_t seed = std::uint32_t(std::lround(value("seed")));

        std::vector<Around> around;
        std::vector<Spot> spots;
        for (const SceneLight& light : cook.lights) {
            if (!takes(light)) {
                continue;
            }
            const float strength = value("intensity") * std::exp2(light.brightness) * (1.0f - std::clamp(light.cover, 0.0f, 1.0f));
            const Colour colour = {light.r * strength, light.g * strength, light.b * strength};
            const float x = light.x * width, y = light.y * height;
            const auto scaled = [](const Colour& a, const Colour& b, float by) { return Colour{a[0] * b[0] * by, a[1] * b[1] * by, a[2] * b[2] * by}; };

            const float beside = fall(0.0f, kEdgeFade, light.outside);
            if (beside > 0.0f && strength > 0.0f) {
                Around each;
                each.x = x;
                each.y = y;
                each.light = scaled(colour, {1.0f, 1.0f, 1.0f}, beside);
                if (on("glow")) {
                    each.glowSize = value("glowSize") * height;
                    each.glowLevel = value("glowLevel");
                }
                if (on("halo")) {
                    each.haloSize = value("haloSize") * height;
                    each.haloWidth = (std::max)(value("haloWidth") * height, 0.5f);
                    each.haloLevel = value("haloLevel");
                }
                if (on("streaks")) {
                    const int asked = int(std::lround(value("streakCount")));
                    each.streaks = asked > 0 ? asked : light.blades >= 3 ? light.blades : kUsualStreaks;
                    each.streakLength = value("streakLength") * height;
                    each.streakWidth = 0.004f * height;
                    each.streakTurn = (getFloat("streakRotation") + (asked > 0 ? 0.0f : light.bladeRotation)) * kPi / 180.0f;
                    each.streakLevel = value("streakLevel");
                }
                if (on("anamorphic")) {
                    each.lineLength = value("anamorphicLength") * width;
                    each.lineWidth = (std::max)(value("anamorphicWidth") * height, kThinnest);
                    for (std::size_t c = 0; c < 3; ++c) {
                        each.line[c] = FloatImage::srgbToLinear(value((std::string("anamorphic") + kChannels[c].first).c_str())) * value("anamorphicLevel");
                    }
                }
                around.push_back(each);

                if (on("dust")) {
                    Numbers numbers(seed + 7919u);
                    const int count = int(std::lround((std::min)(value("dustAmount"), 1.0f) * float(kMostSpecks)));
                    for (int i = 0; i < count; ++i) {
                        Spot speck;
                        speck.x = numbers.next() * width;
                        speck.y = numbers.next() * height;
                        speck.radius = value("dustSize") * height * (0.3f + 0.7f * numbers.next());
                        speck.soft = (std::max)(speck.radius * 0.6f, 1.0f);
                        const float lit = fall(0.0f, 0.7f * height, std::hypot(speck.x - x, speck.y - y));
                        speck.light = scaled(each.light, {1.0f, 1.0f, 1.0f}, value("dustLevel") * lit * (0.3f + 0.7f * numbers.next()));
                        if (lit > 0.0f) {
                            spots.push_back(speck);
                        }
                    }
                }
            }

            const float distant = fall(0.0f, kGhostFade, light.outside);
            if (on("ghosts") && distant > 0.0f && strength > 0.0f) {
                Numbers numbers(seed + 104729u);
                const int count = int(std::lround((std::min)(value("ghostCount"), 32.0f)));
                for (int i = 0; i < count; ++i) {
                    // From a little beside the light, through the middle, to past the other side.
                    const float along = count > 1 ? float(i) / float(count - 1) : 1.0f;
                    const float at = (-0.45f + 1.75f * along + (numbers.next() - 0.5f) * 0.2f) * value("ghostSpread");
                    Spot ghost;
                    ghost.x = width * 0.5f + (width * 0.5f - x) * at;
                    ghost.y = height * 0.5f + (height * 0.5f - y) * at;
                    ghost.radius = value("ghostSize") * height * (0.4f + 1.2f * numbers.next());
                    ghost.soft = (std::max)(ghost.radius * 0.12f, 1.0f);
                    ghost.corners = light.blades >= 3 ? light.blades : 0;
                    ghost.rotation = light.bladeRotation * kPi / 180.0f;
                    ghost.rim = 0.5f;
                    ghost.light = scaled(colour, rainbow(numbers.next(), (std::min)(value("ghostShift"), 1.0f)), value("ghostLevel") * distant * (0.4f + 0.6f * numbers.next()));
                    spots.push_back(ghost);
                }
            }
        }

        const int columns = picture.width;
        forEachRow(picture, cook.pool, [&](int row, float* pixels) {
            const float y = float(row) + 0.5f;
            std::vector<float> light(std::size_t(columns) * 3u, 0.0f);
            for (const Around& each : around) {
                for (int column = 0; column < columns; ++column) {
                    each.add(float(column) + 0.5f, y, light.data() + std::size_t(column) * 3u);
                }
            }
            for (const Spot& spot : spots) {
                const float reach = (spot.radius + spot.soft) * (spot.corners >= 3 ? 1.0f / std::cos(kPi / float(spot.corners)) : 1.0f);
                if (std::fabs(y - spot.y) > reach) {
                    continue;
                }
                const int first = int(std::clamp(std::floor(spot.x - reach), 0.0f, width)), last = int(std::clamp(std::ceil(spot.x + reach), 0.0f, width));
                for (int column = first; column < last; ++column) {
                    const float amount = spot.at(float(column) + 0.5f, y);
                    for (std::size_t c = 0; c < 3; ++c) {
                        light[std::size_t(column) * 3u + c] += amount * spot.light[c];
                    }
                }
            }
            for (int column = 0; column < columns; ++column) {
                float* px = pixels + std::ptrdiff_t(column) * 4;
                const float* add = light.data() + std::size_t(column) * 3u;
                for (int c = 0; c < 3; ++c) {
                    px[c] += add[c];
                }
                // Where the picture is see-through the light brings the alpha it needs to show.
                px[3] += (std::max)(1.0f - px[3], 0.0f) * (std::min)((std::max)({add[0], add[1], add[2]}), 1.0f);
            }
        });
    }

    const std::vector<std::string>& flarepresets::names() {
        static const std::vector<std::string> all = [] {
            std::vector<std::string> list = {"Custom"};
            for (const auto& preset : presets()) {
                list.push_back(preset.first);
            }
            return list;
        }();
        return all;
    }

    std::map<std::string, float> flarepresets::partsSetBy(const jitnodes::Node& node, const std::string& param, float value) {
        if (param != "preset" || node.typeName() != flareNodeType) {
            return {};
        }
        const long index = std::lround(value);
        return index >= 1 && index <= long(presets().size()) ? presets()[std::size_t(index - 1)].second : Parts();
    }

    void flarepresets::partChanged(jitnodes::Node& node, const std::string& param) {
        if (node.typeName() == flareNodeType && softParts().count(param) != 0 && node.getFloat("preset") != 0.0f && !node.isAnimated("preset")) {
            node.setFloat("preset", 0.0f);
        }
    }

    void registerFlareNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "Add the flare of a lens around the lights of a picture";
            info.author = "curvy";
            info.tags = {"image", "effect", "light"};
            jitnodes::NodeRegistry::instance().registerType(flareNodeType, [] { return std::make_unique<FlareNode>(); }, std::move(info));
        });
    }

}
