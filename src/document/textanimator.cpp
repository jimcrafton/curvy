#include "curvy/document/textanimator.h"

#include "curvy/document/textnode.h"
#include "curvy/document/textpath.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <utility>

namespace curvy {

    using jitnodes::AttribClass;

    TextUnits textUnits(std::size_t glyphs, TextUnit by, const std::function<std::size_t(std::size_t)>& index,
                        const std::function<bool(std::size_t)>& space) {
        TextUnits units;
        units.of.assign(glyphs, TextUnits::kNone);
        std::vector<std::size_t> found;
        for (std::size_t i = 0; i < glyphs; ++i) {
            if (by != TextUnit::Letters || !space(i)) {
                units.of[i] = index(i);
                found.push_back(units.of[i]);
            }
        }
        std::sort(found.begin(), found.end());
        found.erase(std::unique(found.begin(), found.end()), found.end());
        units.count = found.size();
        for (std::size_t& unit : units.of) {
            if (unit != TextUnits::kNone) {
                unit = std::size_t(std::lower_bound(found.begin(), found.end(), unit) - found.begin());
            }
        }
        return units;
    }

    double rangeAmount(RangeShape shape, double start, double end, double from, double to) {
        if (start > end) {
            std::swap(start, end);
        }
        const double middle = (from + to) * 0.5;
        if (shape == RangeShape::Square) {
            if (to <= from) {
                return middle >= start && middle <= end ? 1.0 : 0.0;
            }
            return std::clamp((std::min(end, to) - std::max(start, from)) / (to - from), 0.0, 1.0);
        }
        const double width = end - start;
        const double at = width > 0.0 ? (middle - start) / width : (middle < start ? -1.0 : 2.0);
        if (shape == RangeShape::RampUp) {
            return std::clamp(at, 0.0, 1.0);
        }
        if (shape == RangeShape::RampDown) {
            return 1.0 - std::clamp(at, 0.0, 1.0);
        }
        if (at <= 0.0 || at >= 1.0) {
            return 0.0;
        }
        const double off = 2.0 * at - 1.0;   // -1 at the start, 1 at the end
        if (shape == RangeShape::Triangle) {
            return 1.0 - std::fabs(off);
        }
        if (shape == RangeShape::Round) {
            return std::sqrt(1.0 - off * off);
        }
        return 0.5 + 0.5 * std::cos(off * 3.14159265358979323846);
    }

    double easedAmount(double amount, double high, double low) {
        if ((high == 0.0 && low == 0.0) || amount <= 0.0 || amount >= 1.0) {
            return amount;
        }
        high = std::clamp(high / 100.0, -1.0, 1.0);
        low = std::clamp(low / 100.0, -1.0, 1.0);
        const double x1 = std::max(low, 0.0), y1 = std::max(-low, 0.0);
        const double x2 = 1.0 - std::max(high, 0.0), y2 = 1.0 - std::max(-high, 0.0);
        const auto bezier = [](double a, double b, double t) { return 3.0 * (1.0 - t) * (1.0 - t) * t * a + 3.0 * (1.0 - t) * t * t * b + t * t * t; };
        double least = 0.0, most = 1.0;
        for (int i = 0; i < 40; ++i) {
            const double t = (least + most) * 0.5;
            if (bezier(x1, x2, t) < amount) {
                least = t;
            } else {
                most = t;
            }
        }
        return std::clamp(bezier(y1, y2, (least + most) * 0.5), 0.0, 1.0);
    }

    double cookFrame(const jitnodes::CookContext& context) {
        const jitnodes::Network* root = context.network;
        while (root != nullptr && root->parent() != nullptr) {
            root = root->parent();
        }
        return std::floor(context.time * (root != nullptr ? root->fps() : 24.0) + 1e-6);
    }

    namespace {

        constexpr double kRadians = 3.14159265358979323846 / 180.0;

        // The same numbers on every machine (splitmix64).
        std::uint64_t mixed(std::uint64_t value) {
            value += 0x9E3779B97F4A7C15ull;
            value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
            value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
            return value ^ (value >> 31);
        }

        std::uint64_t seedOf(const jitnodes::Node& node) {
            return mixed(std::uint64_t(std::int64_t(std::llround(node.getFloat("seed")))));
        }

        // The curve a path text upstream runs along now.
        std::optional<TextBend> bendAbove(const jitnodes::CookContext& context) {
            if (context.network == nullptr) {
                return std::nullopt;
            }
            const jitnodes::Network& network = *context.network;
            jitnodes::NodeId at = context.node;
            for (std::size_t steps = network.nodeCount(); steps > 0 && network.hasNode(at); --steps) {
                const jitnodes::Node& node = network.node(at);
                if (node.typeName() == textNodeType) {
                    return isPathKind(node) ? textpaths::bendOf(network, at, textLayoutOf(node).ascent, context.time) : std::nullopt;
                }
                at = node.inputCount() > 0 ? network.inputOf(at, 0) : jitnodes::invalidNodeId;
            }
            return std::nullopt;
        }

        // Random letters of a face for its own: capitals for capitals, digits for digits, small letters for the rest.
        class Scrambler {
        public:
            explicit Scrambler(const std::string& face) {
                for (const char* characters : {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0123456789"}) {
                    kinds_.push_back(textfonts::glyphsFor(face, characters));
                }
            }

            std::uint32_t glyphFor(std::uint32_t glyph, std::uint64_t random) const {
                const std::vector<std::uint32_t>* kind = &kinds_.front();
                for (const std::vector<std::uint32_t>& each : kinds_) {
                    if (std::find(each.begin(), each.end(), glyph) != each.end()) {
                        kind = &each;
                    }
                }
                return kind->empty() ? glyph : (*kind)[std::size_t(random % kind->size())];
            }

        private:
            std::vector<std::vector<std::uint32_t>> kinds_;
        };

    }

    TextAnimatorNode::TextAnimatorNode() : Node(textAnimatorNodeType, 1) {
        const auto choice = [this](const char* name, float value, const char* choices) {
            declareFloat(name, value);
            tagParam(name, std::string("choices:") + choices);
        };
        const auto number = [this](const char* name, float value, const char* unit) {
            declareFloat(name, value);
            tagParam(name, std::string("unit:") + unit);
        };
        choice("by", 0.0f, "Characters,Characters without spaces,Words,Lines");
        choice("units", 0.0f, "Percent,Count");
        number("start", 0.0f, "1");
        number("end", 100.0f, "1");
        number("offset", 0.0f, "1");
        choice("shape", 0.0f, "Square,Ramp up,Ramp down,Triangle,Round,Smooth");
        for (const char* ease : {"easeHigh", "easeLow"}) {
            number(ease, 0.0f, "1");
            tagParam(ease, "min:-100");
            tagParam(ease, "max:100");
        }
        choice("randomise", 0.0f, "Off,On");
        number("seed", 0.0f, "1");
        for (const char* length : {"x", "y"}) {
            declareFloat(length, 0.0f);
            tagParam(length, "quantity:length");
        }
        number("rotate", 0.0f, "1");
        number("scale", 1.0f, "0.01");
        tagParam("scale", "combine:multiply");
        number("opacity", 1.0f, "0.01");
        tagParam("opacity", "min:0");
        tagParam("opacity", "max:1");
        tagParam("opacity", "combine:multiply");
        declareFloat("baseline", 0.0f);
        tagParam("baseline", "quantity:length");
        number("tracking", 0.0f, "1");
        choice("colour", 0.0f, "Off,On");
        for (const char* channel : {"r", "g", "b"}) {
            number(channel, 0.0f, "0.01");
            tagParam(channel, "group:color");
            tagParam(channel, "kind:color");
            tagParam(channel, std::string("channel:") + channel);
        }
        choice("scramble", 0.0f, "Off,On");
        number("scrambleFrames", 2.0f, "1");
        tagParam("scrambleFrames", "min:0");
    }

    bool TextAnimatorNode::dependsOnPlayhead() const {
        return getFloat("scramble") >= 0.5f && getFloat("scrambleFrames") >= 1.0f;
    }

    std::vector<double> TextAnimatorNode::amounts(const TextUnits& units) const {
        const double scale = getFloat("units") >= 0.5f ? 1.0 : double(units.count) / 100.0;
        const double start = (double(getFloat("start")) + double(getFloat("offset"))) * scale;
        const double end = (double(getFloat("end")) + double(getFloat("offset"))) * scale;
        const RangeShape shape = RangeShape(std::clamp(std::lround(getFloat("shape")), 0L, long(RangeShape::Smooth)));
        const double high = double(getFloat("easeHigh")), low = double(getFloat("easeLow"));
        std::vector<std::size_t> place(units.count);
        std::iota(place.begin(), place.end(), std::size_t(0));
        if (getFloat("randomise") >= 0.5f) {
            const std::uint64_t seed = seedOf(*this);
            for (std::size_t i = place.size(); i > 1; --i) {
                std::swap(place[i - 1], place[std::size_t(mixed(seed + i) % i)]);
            }
        }
        std::vector<double> of(units.count);
        for (std::size_t unit = 0; unit < units.count; ++unit) {
            const double at = double(place[unit]);
            of[unit] = easedAmount(rangeAmount(shape, start, end, at, at + 1.0), high, low);
        }
        std::vector<double> all(units.of.size(), 0.0);
        for (std::size_t i = 0; i < all.size(); ++i) {
            all[i] = units.of[i] != TextUnits::kNone ? of[units.of[i]] : 0.0;
        }
        return all;
    }

    jitnodes::GeometryHandle TextAnimatorNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) {
        const jitnodes::GeometryHandle& input = inputs.front();
        const jitnodes::AttribArray* fonts = input != nullptr ? input->findAttrib(AttribClass::point, textattribs::font) : nullptr;
        if (fonts == nullptr || fonts->type() != jitnodes::AttribType::string || !input->hasPointAttrib(textattribs::glyph)) {
            return input;   // no text
        }
        const std::size_t count = input->pointCount();
        const TextUnit by = TextUnit(std::clamp(std::lround(getFloat("by")), 0L, long(TextUnit::Lines)));
        const char* const counted = by == TextUnit::Words ? textattribs::word : by == TextUnit::Lines ? textattribs::line : textattribs::character;
        const auto reader = [&input](const char* name) {
            const jitnodes::AttribArray* found = input->findAttrib(AttribClass::point, name);
            return [found](std::size_t i) { return found != nullptr ? double(found->at(i)) : 0.0; };
        };
        const auto index = reader(counted), glyph = reader(textattribs::glyph), line = reader(textattribs::line), character = reader(textattribs::character);
        const auto outlineOf = [&](std::size_t i) { return textfonts::outline(fonts->stringAt(i), std::uint32_t(std::max(0.0, glyph(i)))); };
        const TextUnits units = textUnits(
            count, by, [&index](std::size_t i) { return std::size_t(std::max(0.0, index(i))); },
            [&outlineOf](std::size_t i) { return outlineOf(i)->points.empty(); });
        const std::vector<double> amount = amounts(units);
        if (std::all_of(amount.begin(), amount.end(), [](double each) { return each == 0.0; })) {
            return input;
        }

        auto made = std::make_shared<jitnodes::Geometry>(*input);
        // A column of the points, filled with `fallback` when the text has none.
        const auto column = [&made, count](const char* name, float fallback) {
            const bool known = made->hasPointAttrib(name);
            float* values = made->pointAttrib(name).data();
            if (!known) {
                std::fill(values, values + count, fallback);
            }
            return values;
        };
        const auto add = [&](const char* param, const char* name) {
            const double value = double(getFloat(param));
            if (value != 0.0) {
                float* values = column(name, 0.0f);
                for (std::size_t i = 0; i < count; ++i) {
                    values[i] += float(value * amount[i]);
                }
            }
        };
        const auto multiply = [&](const char* param, const char* name) {
            const double value = double(getFloat(param));
            if (value != 1.0) {
                float* values = column(name, 1.0f);
                for (std::size_t i = 0; i < count; ++i) {
                    values[i] *= float(1.0 + (value - 1.0) * amount[i]);
                }
            }
        };
        add("rotate", textattribs::rotate);
        add("baseline", textattribs::shift);
        multiply("scale", textattribs::scale);
        multiply("opacity", textattribs::opacity);

        const double across = double(getFloat("y"));
        std::vector<double> along(count, 0.0);
        for (std::size_t i = 0; i < count; ++i) {
            along[i] = double(getFloat("x")) * amount[i];
        }
        const std::optional<TextBend> bend = input->hasPointAttrib(textattribs::curveAt) ? bendAbove(context) : std::nullopt;
        if (const double tracking = double(getFloat("tracking")); tracking != 0.0) {
            // Before each character but the first of its line. A curve has the letters placed already, so there the gaps move them here.
            const float* size = column(textattribs::size, 0.0f);
            float* kern = bend ? nullptr : column(textattribs::kern, 0.0f);
            const double align = double(input->detail(textattribs::align, 0.0f));
            for (std::size_t start = 0, end = 0; start < count; start = end) {
                double total = 0.0;
                for (end = start; end < count && line(end) == line(start); ++end) {
                    const double more = end > start && character(end) != character(end - 1) ? tracking * amount[end] : 0.0;
                    if (kern != nullptr) {
                        kern[end] += float(more);
                    } else {
                        total += more / 1000.0 * double(size[end]);
                        along[end] += total;
                    }
                }
                for (std::size_t i = start; i < end; ++i) {
                    along[i] -= align * total;
                }
            }
        }
        if (across != 0.0 || std::any_of(along.begin(), along.end(), [](double each) { return each != 0.0; })) {
            float* x = made->x();
            float* y = made->y();
            float* turn = bend ? column(textattribs::turn, 0.0f) : nullptr;
            float* at = bend ? column(textattribs::curveAt, 0.0f) : nullptr;
            const auto turned = reader(textattribs::turn);
            for (std::size_t i = 0; i < count; ++i) {
                const double down = across * amount[i];
                if (bend) {
                    const MeasuredCurve::Place from = bend->curve.at(double(at[i])), to = bend->curve.at(double(at[i]) + along[i]);
                    const double dx = double(x[i]) - from.at.x, dy = double(y[i]) - from.at.y;
                    const double run = dx * from.along.x + dy * from.along.y;
                    const double off = dy * from.along.x - dx * from.along.y + down;
                    x[i] = float(to.at.x + run * to.along.x - off * to.along.y);
                    y[i] = float(to.at.y + run * to.along.y + off * to.along.x);
                    turn[i] += float((std::atan2(to.along.y, to.along.x) - std::atan2(from.along.y, from.along.x)) / kRadians);
                    at[i] += float(along[i]);
                } else {
                    const double cosine = std::cos(turned(i) * kRadians), sine = std::sin(turned(i) * kRadians);
                    x[i] += float(along[i] * cosine - down * sine);
                    y[i] += float(along[i] * sine + down * cosine);
                }
            }
        }

        if (getFloat("colour") >= 0.5f) {
            float* tint = column(textattribs::tint, 0.0f);
            const std::pair<const char*, const char*> channels[] = {{"r", textattribs::tintR}, {"g", textattribs::tintG}, {"b", textattribs::tintB}};
            for (const auto& [param, name] : channels) {
                const double value = double(getFloat(param));
                float* values = column(name, 0.0f);
                for (std::size_t i = 0; i < count; ++i) {
                    const double before = double(tint[i]) * (1.0 - amount[i]), after = before + amount[i];
                    if (after > 0.0) {
                        values[i] = float((double(values[i]) * before + value * amount[i]) / after);
                    }
                }
            }
            for (std::size_t i = 0; i < count; ++i) {
                tint[i] = float(double(tint[i]) * (1.0 - amount[i]) + amount[i]);
            }
        }

        if (getFloat("scramble") >= 0.5f) {
            const double hold = std::floor(double(getFloat("scrambleFrames")));
            const std::uint64_t step = hold >= 1.0 ? std::uint64_t(std::int64_t(std::floor(cookFrame(context) / hold))) : 0;
            const std::uint64_t seed = mixed(seedOf(*this) + step);
            const auto size = reader(textattribs::size), advance = reader(textattribs::advance);
            const jitnodes::AttribArray* turns = made->findAttrib(AttribClass::point, textattribs::turn);
            std::map<std::string, Scrambler> faces;
            float* ids = made->pointAttrib(textattribs::glyph).data();
            for (std::size_t i = 0; i < count; ++i) {
                if (amount[i] <= 0.0 || outlineOf(i)->points.empty()) {
                    continue;
                }
                const std::string& face = fonts->stringAt(i);
                const Scrambler& letters = faces.try_emplace(face, face).first->second;
                const std::uint32_t other = letters.glyphFor(std::uint32_t(glyph(i)), mixed(seed + std::uint64_t(character(i))));
                const BLBox& box = textfonts::outline(face, other)->box;
                ids[i] = float(other);
                // In the middle of the place the letter itself has.
                const double aside = advance(i) * 0.5 - (box.x0 + box.x1) * 0.5 * size(i);
                const double turn = turns != nullptr ? double(turns->at(i)) * kRadians : 0.0;
                made->x()[i] += float(aside * std::cos(turn));
                made->y()[i] += float(aside * std::sin(turn));
            }
        }
        return made;
    }

    void registerTextAnimatorNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "Moves, turns, scales, fades, colours or scrambles the letters of a text that are in a range";
            info.author = "curvy";
            info.tags = {"text", "animation"};
            jitnodes::NodeRegistry::instance().registerType(textAnimatorNodeType, [] { return std::make_unique<TextAnimatorNode>(); }, std::move(info));
        });
    }

}
