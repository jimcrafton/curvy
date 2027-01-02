#include "curvy/io/pdf/pdfshading.h"

#include "curvy/document/functionpaint.h"
#include "curvy/io/pdf/pdfwrangle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace curvy::pdf {

    namespace {

        constexpr double kSameColor = 0.6 / 255.0;
        constexpr std::size_t kMaxTriangles = 4000000;

        double at(const std::vector<double>& values, std::size_t index, double fallback) {
            return index < values.size() ? values[index] : fallback;
        }

        std::vector<double> numbersOf(const File& file, const Object& array) {
            std::vector<double> out;
            for (const Object& item : array.a) {
                out.push_back(numberOf(&file.resolve(item), 0.0));
            }
            return out;
        }

        BLMatrix2D matrixOf(const std::vector<double>& v) {
            return v.size() < 6 ? BLMatrix2D::make_identity() : BLMatrix2D(v[0], v[1], v[2], v[3], v[4], v[5]);
        }

        GradientStop stopOf(double offset, const newui::Color& color, float alpha = 1.0f) {
            GradientStop stop;
            stop.offset = offset;
            stop.r = color.r;
            stop.g = color.g;
            stop.b = color.b;
            stop.a = alpha;
            return stop;
        }

        // Keeps the stops between `first` and `last` that the line between those two is not near.
        void keepBends(const Gradient::Stops& stops, std::size_t first, std::size_t last, std::vector<bool>& kept) {
            std::vector<std::pair<std::size_t, std::size_t>> spans = {{first, last}};
            while (!spans.empty()) {
                const auto [from, to] = spans.back();
                spans.pop_back();
                const GradientStop &a = stops[from], &b = stops[to];
                double worst = kSameColor;
                std::size_t where = from;
                for (std::size_t i = from + 1; i < to; ++i) {
                    const GradientStop& stop = stops[i];
                    const double span = b.offset - a.offset, t = span > 0.0 ? (stop.offset - a.offset) / span : 0.0;
                    const double off = (std::max)({std::fabs(stop.r - (a.r + (b.r - a.r) * t)), std::fabs(stop.g - (a.g + (b.g - a.g) * t)),
                                                   std::fabs(stop.b - (a.b + (b.b - a.b) * t))});
                    if (off > worst) {
                        worst = off;
                        where = i;
                    }
                }
                if (where != from) {
                    kept[where] = true;
                    spans.emplace_back(from, where);
                    spans.emplace_back(where, to);
                }
            }
        }

        // Numbers of any count of bits, one after the other.
        class Bits {
        public:
            explicit Bits(const std::string& data) : data_(data) {}
            bool has(std::size_t bits) const { return at_ + bits <= data_.size() * 8; }
            double share(int bits) {
                std::uint64_t value = 0;
                for (int i = 0; i < bits; ++i, ++at_) {
                    value = (value << 1) | ((std::uint8_t(data_[at_ / 8]) >> (7 - at_ % 8)) & 1u);
                }
                return double(value) / (std::ldexp(1.0, bits) - 1.0);
            }
            int number(int bits) { return int(std::lround(share(bits) * (std::ldexp(1.0, bits) - 1.0))); }
            void align() { at_ = (at_ + 7) / 8 * 8; }

        private:
            const std::string& data_;
            std::size_t at_ = 0;
        };

    }

    int ShadingReader::typeOf(const Shading& shading) const {
        return int(numberOf(&file_.get(dictOf(shading), "ShadingType"), 0.0));
    }

    std::optional<newui::Color> ShadingReader::colorAt(const Object& function, const ColorSpace& space, const std::vector<double>& inputs) {
        std::vector<double> components;
        if (!colors_.evaluate(function, inputs, components)) {
            return std::nullopt;
        }
        return colors_.colorOf(space, components);
    }

    // Looked up at many places, and at both sides of where a function goes over into the next; then only the bends are kept.
    Gradient::Stops ShadingReader::stopsOf(const Object& function, const ColorSpace& space, double t0, double t1) {
        constexpr int kSteps = 256;
        const double span = t1 - t0;
        std::vector<std::pair<double, double>> places;   // the offset, and the input to look it up with
        for (int i = 0; i <= kSteps; ++i) {
            places.emplace_back(double(i) / kSteps, t0 + span * i / kSteps);
        }
        const auto knotsOf = [&](const Object& one) {
            const int type = int(numberOf(&file_.get(one, "FunctionType"), -1.0));
            if (type == 3) {
                for (const double bound : numbersOf(file_, file_.get(one, "Bounds"))) {
                    const double offset = span != 0.0 ? (bound - t0) / span : 0.0;
                    if (offset > 0.0 && offset < 1.0) {
                        places.emplace_back(offset, bound - span * 1e-9);
                        places.emplace_back(offset, bound + span * 1e-9);
                    }
                }
            } else if (type == 0) {
                const std::vector<double> size = numbersOf(file_, file_.get(one, "Size")), domain = numbersOf(file_, file_.get(one, "Domain"));
                const int count = int(std::clamp(at(size, 0, 0.0), 0.0, 4096.0));
                for (int i = 1; i + 1 < count; ++i) {
                    const double input = at(domain, 0, 0.0) + (at(domain, 1, 1.0) - at(domain, 0, 0.0)) * i / (count - 1);
                    const double offset = span != 0.0 ? (input - t0) / span : 0.0;
                    if (offset > 0.0 && offset < 1.0) {
                        places.emplace_back(offset, input);
                    }
                }
            }
        };
        const Object& resolved = file_.resolve(function);
        if (resolved.type == Object::Arr) {
            for (const Object& each : resolved.a) {
                knotsOf(file_.resolve(each));
            }
        } else {
            knotsOf(resolved);
        }
        std::stable_sort(places.begin(), places.end(), [span](const auto& a, const auto& b) {
            return a.first != b.first ? a.first < b.first : (span < 0.0 ? a.second > b.second : a.second < b.second);
        });

        Gradient::Stops all;
        for (const auto& [offset, input] : places) {
            const std::optional<newui::Color> color = colorAt(function, space, {input});
            if (!color) {
                return Gradient::Stops();
            }
            all.push_back(stopOf(offset, *color));
        }
        std::vector<bool> kept(all.size(), false);
        kept.front() = kept.back() = true;
        keepBends(all, 0, all.size() - 1, kept);
        Gradient::Stops stops;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (kept[i]) {
                stops.push_back(all[i]);
            }
        }
        return stops;
    }

    std::optional<Gradient> ShadingReader::gradientOf(const Shading& shading, const BLBox& reach, bool& exact) {
        const Object& dict = dictOf(shading);
        const int type = typeOf(shading);
        const Object* function = dict.find("Function");
        const Object* written = dict.find("ColorSpace");
        const std::vector<double> coords = numbersOf(file_, file_.get(dict, "Coords")), domain = numbersOf(file_, file_.get(dict, "Domain"));
        exact = true;
        if ((type != 2 && type != 3) || function == nullptr || written == nullptr || coords.size() < (type == 2 ? 4u : 6u)) {
            return std::nullopt;
        }
        const ColorSpace space = colors_.spaceOf(*written, *shading.resources);
        Gradient gradient;
        gradient.stops = stopsOf(*function, space, at(domain, 0, 0.0), at(domain, 1, 1.0));
        if (gradient.stops.empty()) {
            return std::nullopt;
        }
        bool before = false, after = false;
        const std::vector<Object>& extend = file_.get(dict, "Extend").a;
        if (extend.size() >= 2) {
            before = file_.resolve(extend[0]).n != 0.0;
            after = file_.resolve(extend[1]).n != 0.0;
        }
        if (type == 2) {
            gradient.kind = Gradient::Kind::Linear;
            gradient.axis = Gradient::Axis::User;
            gradient.startX = coords[0];
            gradient.startY = coords[1];
            gradient.endX = coords[2];
            gradient.endY = coords[3];
        } else {
            const bool shrinks = coords[2] > coords[5];
            exact = gradient.setCircles(BLPoint(coords[0], coords[1]), coords[2], BLPoint(coords[3], coords[4]), coords[5]);
            if (shrinks) {
                std::swap(before, after);
            }
        }
        if (std::hypot(gradient.endX - gradient.startX, gradient.endY - gradient.startY) < 1e-9) {
            return std::nullopt;
        }

        // The places of `reach` farthest along either way, in the shading's space.
        double low = 1.0, high = 0.0;
        BLMatrix2D back = shading.toPage;
        if (back.invert() != BL_SUCCESS) {
            return std::nullopt;
        }
        const BLPoint start(gradient.startX, gradient.startY), end(gradient.endX, gradient.endY);
        for (const BLPoint corner : {BLPoint(reach.x0, reach.y0), BLPoint(reach.x1, reach.y0), BLPoint(reach.x0, reach.y1), BLPoint(reach.x1, reach.y1)}) {
            const double t = gradient.offsetAt(start, end, back.map_point(corner));
            low = (std::min)(low, t);
            high = (std::max)(high, t);
        }
        const double first = gradient.stops.front().offset, slack = 1e-3;
        const bool open = type == 3 ? !before && first > 0.0 : !before && low < -slack, ends = !after && high > 1.0 + slack;
        if (open || ends) {
            GradientStop past = stopOf(0.0, newui::Color(0.0f, 0.0f, 0.0f, 1.0f), 0.0f);
            const Object& background = file_.get(dict, "Background");
            const bool backed = shading.pattern && !background.a.empty();
            if (backed) {
                past = stopOf(0.0, colors_.colorOf(space, numbersOf(file_, background)));
            }
            // A little inside the ends, as what lies past them has the last stop's colour.
            constexpr double kEdge = 1e-4;
            for (GradientStop& stop : gradient.stops) {
                stop.offset = std::clamp(stop.offset, open ? (std::max)(first, kEdge) : 0.0, ends ? 1.0 - kEdge : 1.0);
            }
            const auto add = [&](const GradientStop& beside, double offset, bool front) {
                GradientStop stop = backed ? past : beside;
                stop.a = past.a;
                stop.offset = offset;
                gradient.stops.insert(front ? gradient.stops.begin() : gradient.stops.end(), stop);
            };
            if (open) {
                const GradientStop beside = gradient.stops.front();
                add(beside, (std::max)(0.0, beside.offset - kEdge), true);
            }
            if (ends) {
                add(GradientStop(gradient.stops.back()), 1.0, false);
            }
        }
        return gradient.through(shading.toPage);
    }

    std::optional<Gradient> ShadingReader::functionOf(const Shading* shading, const newui::Color& plain, const Shading* mask, const BLBox& reach) {
        constexpr std::size_t kMostText = 200000;
        WrangleBuilder builder(file_, colors_);
        using Value = WrangleBuilder::Value;
        // Its colour, and what of the page it paints.
        const auto read = [&](const Shading& one) {
            const Object& dict = dictOf(one);
            const Object* function = dict.find("Function");
            const Object* written = dict.find("ColorSpace");
            BLMatrix2D back = matrixOf(numbersOf(file_, file_.get(dict, "Matrix")));
            back.post_transform(one.toPage);
            if (function == nullptr || written == nullptr || back.invert() != BL_SUCCESS) {
                throw std::runtime_error("no shading");
            }
            const std::vector<double> domain = numbersOf(file_, file_.get(dict, "Domain"));
            const auto [x, y] = builder.moved(back);
            const ColorSpace space = colors_.spaceOf(*written, *one.resources);
            WrangleBuilder::Color color = builder.colorOf(space, builder.call(*function, {x, y}));
            Value within = builder.make("true", {});
            const Value places[] = {x, y};
            for (std::size_t i = 0; i < 2; ++i) {
                const double low = at(domain, 2 * i, 0.0), high = at(domain, 2 * i + 1, 1.0), slack = (high - low) * 1e-4;
                double least = 1e300, most = -1e300;
                for (const BLPoint corner : {BLPoint(reach.x0, reach.y0), BLPoint(reach.x1, reach.y0), BLPoint(reach.x0, reach.y1), BLPoint(reach.x1, reach.y1)}) {
                    const BLPoint p = back.map_point(corner);
                    least = (std::min)(least, i == 0 ? p.x : p.y);
                    most = (std::max)(most, i == 0 ? p.x : p.y);
                }
                if (least < low - slack) {
                    within = builder.make("&&", {within, builder.make(">=", {places[i], builder.number(low)})});
                }
                if (most > high + slack) {
                    within = builder.make("&&", {within, builder.make("<=", {places[i], builder.number(high)})});
                }
            }
            if (const Object& background = file_.get(dict, "Background"); one.pattern && !background.a.empty()) {
                const newui::Color ground = colors_.colorOf(space, numbersOf(file_, background));
                const double parts[] = {ground.r, ground.g, ground.b};
                for (std::size_t i = 0; i < 3; ++i) {
                    color[i] = builder.make("?", {within, color[i], builder.number(parts[i])});
                }
                within = builder.make("true", {});
            }
            return std::make_pair(color, within);
        };
        Gradient gradient;
        try {
            WrangleBuilder::Color color = {builder.number(plain.r), builder.number(plain.g), builder.number(plain.b)};
            Value alpha = builder.number(1.0);
            if (shading != nullptr) {
                const auto [own, within] = read(*shading);
                color = own;
                alpha = builder.make("?", {within, alpha, builder.number(0.0)});
            }
            if (mask != nullptr) {
                const auto [light, within] = read(*mask);
                Value opaque = light[0];
                if (light[1] != light[0] || light[2] != light[0]) {
                    const auto share = [&, &light = light](std::size_t i, double of) { return builder.make("*", {light[i], builder.number(of)}); };
                    opaque = builder.make("+", {builder.make("+", {share(0, 0.3), share(1, 0.59)}), share(2, 0.11)});
                }
                alpha = builder.make("*", {alpha, builder.make("?", {within, opaque, builder.number(0.0)})});
            }
            gradient.function = builder.program(color, alpha);
        } catch (const std::runtime_error&) {
            return std::nullopt;
        }
        gradient.kind = Gradient::Kind::Function;
        gradient.axis = Gradient::Axis::User;
        if (gradient.function.size() > kMostText || FunctionPaint(gradient.function).problem()) {
            return std::nullopt;
        }
        // Two colours for what shows a paint by its stops.
        FunctionPaint::Sampler sampler(FunctionPaint::of(gradient.function), gradient, 2);
        for (int i = 0; i < 2; ++i) {
            sampler.x()[i] = float(reach.x0 + (reach.x1 - reach.x0) * (i + 0.5) / 2.0);
            sampler.y()[i] = float(reach.y0 + (reach.y1 - reach.y0) * (i + 0.5) / 2.0);
        }
        sampler.run(2);
        for (std::size_t i = 0; i < 2; ++i) {
            const auto part = [&](std::size_t c) { return std::isfinite(sampler.channel(c)[i]) ? std::clamp(sampler.channel(c)[i], 0.0f, 1.0f) : 0.0f; };
            gradient.stops.push_back(stopOf(double(i), newui::Color(part(0), part(1), part(2), 1.0f)));
        }
        return gradient;
    }

    bool ShadingReader::trianglesOf(const Shading& shading, const ColorSpace& space, double scale, Triangles& out) {
        const Object& dict = dictOf(shading);
        const int type = typeOf(shading);
        const Object* function = dict.find("Function");
        std::string data, rest;
        if (!file_.streamOf(*shading.reference, data, rest) || !rest.empty()) {
            return false;
        }
        const auto bitsOf = [&](const char* name) { return int(std::clamp(numberOf(&file_.get(dict, name), 0.0), 0.0, 32.0)); };
        const int coordinate = bitsOf("BitsPerCoordinate"), component = bitsOf("BitsPerComponent"), flag = type == 5 ? 0 : bitsOf("BitsPerFlag");
        const std::vector<double> decode = numbersOf(file_, file_.get(dict, "Decode"));
        const std::size_t components = function != nullptr ? 1 : std::size_t((std::max)(space.components, 1));
        if (coordinate < 1 || component < 1 || (type != 5 && flag < 1) || decode.size() < 4 + 2 * components) {
            return false;
        }
        Bits bits(data);
        const auto within = [&](std::size_t index, int count) { return decode[2 * index] + bits.share(count) * (decode[2 * index + 1] - decode[2 * index]); };
        const auto point = [&]() {
            const double x = within(0, coordinate), y = within(1, coordinate);
            return shading.toPage.map_point(x, y);
        };
        const auto colour = [&](Corner& corner) {
            std::vector<double> values;
            for (std::size_t i = 0; i < components; ++i) {
                values.push_back(within(2 + i, component));
            }
            if (function != nullptr) {
                corner.r = float(values[0]);
                return;
            }
            const newui::Color color = colors_.colorOf(space, values);
            corner.r = color.r;
            corner.g = color.g;
            corner.b = color.b;
        };
        const auto triangle = [&out](const Corner& a, const Corner& b, const Corner& c) { out.insert(out.end(), {a, b, c}); };

        const std::size_t corner = std::size_t(2 * coordinate) + components * std::size_t(component);
        const auto next = [&]() {
            Corner made;
            const BLPoint p = point();
            made.x = p.x;
            made.y = p.y;
            colour(made);
            bits.align();
            return made;
        };
        if (type == 4) {
            std::array<Corner, 3> last;
            std::size_t have = 0;
            while (bits.has(std::size_t(flag) + corner) && out.size() < 3 * kMaxTriangles) {
                const int joins = bits.number(flag) & 3;
                const Corner made = next();
                if (have == 3 && joins != 0) {
                    last = joins == 1 ? std::array<Corner, 3>{last[1], last[2], made} : std::array<Corner, 3>{last[0], last[2], made};
                } else {
                    have = have == 3 ? 0 : have;
                    last[have++] = made;
                }
                if (have == 3) {
                    triangle(last[0], last[1], last[2]);
                }
            }
            return !out.empty();
        }
        if (type == 5) {
            const std::size_t across = std::size_t(std::clamp(numberOf(&file_.get(dict, "VerticesPerRow"), 0.0), 0.0, 1e6));
            std::vector<Corner> above, row;
            while (across >= 2 && bits.has(corner) && out.size() < 3 * kMaxTriangles) {
                row.push_back(next());
                if (row.size() < across) {
                    continue;
                }
                for (std::size_t i = 0; i + 1 < across && !above.empty(); ++i) {
                    triangle(above[i], above[i + 1], row[i]);
                    triangle(above[i + 1], row[i + 1], row[i]);
                }
                above = std::move(row);
                row.clear();
            }
            return !out.empty();
        }

        // Patches: twelve points around the edge (and four inside in a tensor patch), the colours at its corners.
        std::array<BLPoint, 16> p;
        std::array<Corner, 4> colors;
        bool any = false;
        const std::size_t points = type == 7 ? 16 : 12;
        while (bits.has(std::size_t(flag))) {
            const int joins = any ? bits.number(flag) & 3 : (bits.number(flag), 0);
            std::size_t given = 0, painted = 0;
            if (joins != 0) {
                const std::array<BLPoint, 16> was = p;
                const std::array<Corner, 4> had = colors;
                for (std::size_t i = 0; i < 4; ++i) {
                    p[i] = was[(std::size_t(joins) * 3 + i) % 12];
                }
                colors[0] = had[std::size_t(joins)];
                colors[1] = had[(std::size_t(joins) + 1) % 4];
                given = 4;
                painted = 2;
            }
            if (!bits.has((points - given) * 2 * std::size_t(coordinate) + (4 - painted) * components * std::size_t(component)) || out.size() >= 3 * kMaxTriangles) {
                break;
            }
            for (std::size_t i = given; i < points; ++i) {
                p[i] = point();
            }
            for (std::size_t i = painted; i < 4; ++i) {
                colour(colors[i]);
            }
            bits.align();
            any = true;

            // As a net of four by four, the first index along the edge the stream starts with.
            BLPoint net[4][4];
            static constexpr int kPlaces[16][2] = {{0, 0}, {0, 1}, {0, 2}, {0, 3}, {1, 3}, {2, 3}, {3, 3}, {3, 2}, {3, 1}, {3, 0}, {2, 0}, {1, 0}, {1, 1}, {1, 2}, {2, 2}, {2, 1}};
            for (std::size_t i = 0; i < points; ++i) {
                net[kPlaces[i][0]][kPlaces[i][1]] = p[i];
            }
            if (type == 6) {
                const auto inside = [&net](int i, int j) {
                    const int a = i == 1 ? 0 : 3, b = j == 1 ? 0 : 3, c = 3 - a, d = 3 - b;
                    const auto part = [&](double BLPoint::*v) {
                        return (-4.0 * net[a][b].*v + 6.0 * (net[a][j].*v + net[i][b].*v) - 2.0 * (net[a][d].*v + net[c][b].*v) + 3.0 * (net[c][j].*v + net[i][d].*v) -
                                net[c][d].*v) / 9.0;
                    };
                    return BLPoint(part(&BLPoint::x), part(&BLPoint::y));
                };
                const BLPoint made[4] = {inside(1, 1), inside(1, 2), inside(2, 1), inside(2, 2)};
                net[1][1] = made[0];
                net[1][2] = made[1];
                net[2][1] = made[2];
                net[2][2] = made[3];
            }
            BLBox around(p[0].x, p[0].y, p[0].x, p[0].y);
            for (const BLPoint& each : p) {
                around = BLBox((std::min)(around.x0, each.x), (std::min)(around.y0, each.y), (std::max)(around.x1, each.x), (std::max)(around.y1, each.y));
            }
            const double size = (std::max)(around.x1 - around.x0, around.y1 - around.y0) * scale;
            const int parts = int(std::clamp(std::isfinite(size) ? size / 6.0 : 4.0, 4.0, 48.0));
            const auto cornerAt = [&](int i, int j) {
                const double u = double(i) / parts, v = double(j) / parts;
                const auto weights = [](double t) {
                    const double s = 1.0 - t;
                    return std::array<double, 4>{s * s * s, 3.0 * s * s * t, 3.0 * s * t * t, t * t * t};
                };
                const std::array<double, 4> wu = weights(u), wv = weights(v);
                Corner made;
                for (std::size_t a = 0; a < 4; ++a) {
                    for (std::size_t b = 0; b < 4; ++b) {
                        made.x += wu[a] * wv[b] * net[a][b].x;
                        made.y += wu[a] * wv[b] * net[a][b].y;
                    }
                }
                const auto mixed = [&](float Corner::*c) {
                    return float((1.0 - u) * ((1.0 - v) * colors[0].*c + v * colors[1].*c) + u * (v * colors[2].*c + (1.0 - v) * colors[3].*c));
                };
                made.r = mixed(&Corner::r);
                made.g = mixed(&Corner::g);
                made.b = mixed(&Corner::b);
                return made;
            };
            std::vector<Corner> above, row;
            for (int i = 0; i <= parts; ++i) {
                row.clear();
                for (int j = 0; j <= parts; ++j) {
                    row.push_back(cornerAt(i, j));
                }
                for (std::size_t j = 0; !above.empty() && j + 1 < row.size(); ++j) {
                    triangle(above[j], above[j + 1], row[j]);
                    triangle(above[j + 1], row[j + 1], row[j]);
                }
                above = row;
            }
        }
        return !out.empty();
    }

    BLImage ShadingReader::drawn(const Shading& shading, const BLPath& area, BLFillRule rule, const BLBox& box, double scale) {
        const Object& dict = dictOf(shading);
        const int type = typeOf(shading), width = int(std::ceil((box.x1 - box.x0) * scale)), height = int(std::ceil((box.y1 - box.y0) * scale));
        const Object* function = dict.find("Function");
        const Object* written = dict.find("ColorSpace");
        if (written == nullptr || width < 1 || height < 1 || (type != 1 && (type < 4 || type > 7)) || (type == 1 && function == nullptr)) {
            return BLImage();
        }
        const ColorSpace space = colors_.spaceOf(*written, *shading.resources);
        const auto packed = [](double r, double g, double b) {
            const auto part = [](double value) { return std::uint32_t(std::clamp(value, 0.0, 1.0) * 255.0 + 0.5); };
            return 0xFF000000u | (part(r) << 16) | (part(g) << 8) | part(b);
        };
        std::uint32_t ground = 0;
        if (const Object& background = file_.get(dict, "Background"); shading.pattern && !background.a.empty()) {
            const newui::Color color = colors_.colorOf(space, numbersOf(file_, background));
            ground = packed(color.r, color.g, color.b);
        }
        BLImage whole(width, height, BL_FORMAT_PRGB32);
        BLImageData pixels;
        if (whole.make_mutable(&pixels) != BL_SUCCESS) {
            return BLImage();
        }
        const auto rowOf = [&pixels](int y) { return reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(pixels.pixel_data) + std::intptr_t(y) * pixels.stride); };
        for (int y = 0; y < height; ++y) {
            std::fill(rowOf(y), rowOf(y) + width, ground);
        }

        if (type == 1) {
            const std::vector<double> domain = numbersOf(file_, file_.get(dict, "Domain"));
            BLMatrix2D back = matrixOf(numbersOf(file_, file_.get(dict, "Matrix")));
            back.post_transform(shading.toPage);
            if (back.invert() != BL_SUCCESS) {
                return BLImage();
            }
            for (int y = 0; y < height; ++y) {
                std::uint32_t* row = rowOf(y);
                for (int x = 0; x < width; ++x) {
                    const BLPoint p = back.map_point(box.x0 + (x + 0.5) / scale, box.y0 + (y + 0.5) / scale);
                    if (p.x < at(domain, 0, 0.0) || p.x > at(domain, 1, 1.0) || p.y < at(domain, 2, 0.0) || p.y > at(domain, 3, 1.0)) {
                        continue;
                    }
                    const std::optional<newui::Color> color = colorAt(*function, space, {p.x, p.y});
                    if (!color) {
                        return BLImage();
                    }
                    row[x] = packed(color->r, color->g, color->b);
                }
            }
        } else {
            Triangles triangles;
            if (!trianglesOf(shading, space, scale, triangles)) {
                return BLImage();
            }
            // What the function makes of a corner's number, looked up once.
            constexpr std::size_t kLooked = 1024;
            std::vector<std::uint32_t> looked;
            double low = 0.0, high = 1.0;
            if (function != nullptr) {
                const std::vector<double> decode = numbersOf(file_, file_.get(dict, "Decode"));
                low = at(decode, 4, 0.0);
                high = at(decode, 5, 1.0);
                for (std::size_t i = 0; i < kLooked; ++i) {
                    const std::optional<newui::Color> color = colorAt(*function, space, {low + (high - low) * double(i) / double(kLooked - 1)});
                    if (!color) {
                        return BLImage();
                    }
                    looked.push_back(packed(color->r, color->g, color->b));
                }
            }
            for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
                Corner c[3] = {triangles[i], triangles[i + 1], triangles[i + 2]};
                bool finite = true;
                for (Corner& corner : c) {
                    corner.x = (corner.x - box.x0) * scale - 0.5;
                    corner.y = (corner.y - box.y0) * scale - 0.5;
                    finite = finite && std::isfinite(corner.x) && std::isfinite(corner.y);
                }
                const double twice = (c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[2].x - c[0].x) * (c[1].y - c[0].y);
                if (!finite || std::fabs(twice) < 1e-12) {
                    continue;
                }
                const auto edge = [](double value, int most) { return int(std::clamp(value, 0.0, double(most))); };
                const int x0 = edge(std::ceil((std::min)({c[0].x, c[1].x, c[2].x}) - 1e-6), width), x1 = edge(std::floor((std::max)({c[0].x, c[1].x, c[2].x}) + 1e-6) + 1.0, width);
                const int y0 = edge(std::ceil((std::min)({c[0].y, c[1].y, c[2].y}) - 1e-6), height), y1 = edge(std::floor((std::max)({c[0].y, c[1].y, c[2].y}) + 1e-6) + 1.0, height);
                for (int y = y0; y < y1; ++y) {
                    std::uint32_t* row = rowOf(y);
                    for (int x = x0; x < x1; ++x) {
                        const double b = ((x - c[0].x) * (c[2].y - c[0].y) - (c[2].x - c[0].x) * (y - c[0].y)) / twice;
                        const double d = ((c[1].x - c[0].x) * (y - c[0].y) - (x - c[0].x) * (c[1].y - c[0].y)) / twice;
                        const double a = 1.0 - b - d;
                        if (a < -1e-6 || b < -1e-6 || d < -1e-6) {
                            continue;
                        }
                        const auto mixed = [&](float Corner::*part) { return a * c[0].*part + b * c[1].*part + d * c[2].*part; };
                        if (looked.empty()) {
                            row[x] = packed(mixed(&Corner::r), mixed(&Corner::g), mixed(&Corner::b));
                        } else {
                            const double share = high != low ? (mixed(&Corner::r) - low) / (high - low) : 0.0;
                            row[x] = looked[std::size_t(std::clamp(share, 0.0, 1.0) * double(kLooked - 1) + 0.5)];
                        }
                    }
                }
            }
        }

        BLImage cut(width, height, BL_FORMAT_PRGB32);
        BLContext ctx(cut);
        ctx.clear_all();
        ctx.set_fill_rule(rule);
        BLPath outline = area;
        outline.transform(BLMatrix2D(scale, 0.0, 0.0, scale, -box.x0 * scale, -box.y0 * scale));
        ctx.fill_path(outline, BLPattern(whole));
        ctx.end();
        return cut;
    }

}
