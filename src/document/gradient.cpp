#include "curvy/document/gradient.h"

#include "curvy/document/artworkpainter.h"

#include <jitnodes/geo/floatImage.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <sstream>

namespace curvy {

    namespace {

        constexpr double kPi = 3.14159265358979323846;
        constexpr std::size_t kMostPieces = 400;

        std::string shortest(double value) {
            char buffer[40];
            return std::string(buffer, std::to_chars(buffer, buffer + sizeof(buffer), std::isfinite(value) ? value : 0.0).ptr);
        }
        std::string shortest(float value) {
            char buffer[40];
            return std::string(buffer, std::to_chars(buffer, buffer + sizeof(buffer), std::isfinite(value) ? value : 0.0f).ptr);
        }

        std::optional<double> numberFrom(const std::string& word) {
            double value = 0.0;
            const std::from_chars_result end = std::from_chars(word.data(), word.data() + word.size(), value);
            return end.ec == std::errc() && end.ptr == word.data() + word.size() && std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
        }

        GradientStop mixed(const GradientStop& a, const GradientStop& b, double t, Gradient::Blend blend) {
            using jitnodes::FloatImage;
            const auto plain = [t](float from, float to) { return float(double(from) + (double(to) - double(from)) * t); };
            const auto channel = [&](float from, float to) {
                return blend == Gradient::Blend::Srgb || from == to ? plain(from, to)
                                                                    : FloatImage::linearToSrgb(plain(FloatImage::srgbToLinear(from), FloatImage::srgbToLinear(to)));
            };
            GradientStop out;
            out.offset = a.offset + (b.offset - a.offset) * t;
            out.r = channel(a.r, b.r);
            out.g = channel(a.g, b.g);
            out.b = channel(a.b, b.b);
            out.a = plain(a.a, b.a);
            return out;
        }

        bool sameColor(const GradientStop& a, const GradientStop& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

        GradientStop brighter(GradientStop stop, float intensity) {
            stop.r = ArtworkPainter::brightened(stop.r, intensity);
            stop.g = ArtworkPainter::brightened(stop.g, intensity);
            stop.b = ArtworkPainter::brightened(stop.b, intensity);
            return stop;
        }

    }

    std::string Gradient::textOf(const Stops& stops) {
        std::string text;
        for (const GradientStop& stop : stops) {
            text += (text.empty() ? "" : "; ") + shortest(stop.offset) + " " + shortest(stop.r) + " " + shortest(stop.g) + " " + shortest(stop.b) + " " + shortest(stop.a);
            if (stop.link != 0) {
                text += " @" + std::to_string(stop.link);
            }
        }
        return text;
    }

    Gradient::Stops Gradient::stopsFrom(const std::string& text, std::string* problem) {
        Stops stops;
        const auto refuse = [&](const std::string& why) {
            if (problem != nullptr) {
                *problem = why;
            }
            return Stops();
        };
        std::istringstream list(text);
        for (std::string one; std::getline(list, one, ';');) {
            std::istringstream words(one);
            std::vector<double> numbers;
            GradientStop stop;
            for (std::string word; words >> word;) {
                if (word[0] == '@' && numbers.size() == 5) {
                    const std::optional<double> link = numberFrom(word.substr(1));
                    stop.link = link && *link > 0.0 && *link < 1e9 ? std::uint32_t(*link) : 0;
                    continue;
                }
                const std::optional<double> number = numberFrom(word);
                if (!number) {
                    return refuse("'" + word + "' is not a number");
                }
                numbers.push_back(*number);
            }
            if (numbers.empty()) {
                continue;
            }
            if (numbers.size() != 5) {
                return refuse("a stop is an offset, red, green, blue and alpha");
            }
            const auto share = [&numbers](std::size_t i) { return std::clamp(numbers[i], 0.0, 1.0); };
            stop.offset = share(0);
            stop.r = float(share(1));
            stop.g = float(share(2));
            stop.b = float(share(3));
            stop.a = float(share(4));
            stops.push_back(stop);
        }
        sort(stops);
        return stops;
    }

    std::string Gradient::text() const {
        std::string out = std::to_string(int(kind)) + " " + std::to_string(int(spread)) + " " + std::to_string(int(axis)) + " " + std::to_string(int(blend)) + " " +
                          (alongStroke ? "1" : "0");
        for (const double value : {startX, startY, endX, endY, angle, aspect, skew}) {
            out += " " + shortest(value);
        }
        return out + "|" + textOf(stops);
    }

    Gradient Gradient::fromText(const std::string& text) {
        Gradient out;
        const std::size_t bar = text.find('|');
        std::istringstream in(text.substr(0, bar));
        std::vector<double> numbers;
        for (std::string word; in >> word;) {
            numbers.push_back(numberFrom(word).value_or(0.0));
        }
        if (bar == std::string::npos || numbers.size() != 12) {
            out.kind = Kind::Solid;
            return out;
        }
        out.kind = Kind(int(numbers[0]));
        out.spread = Spread(int(numbers[1]));
        out.axis = Axis(int(numbers[2]));
        out.blend = Blend(int(numbers[3]));
        out.alongStroke = numbers[4] != 0.0;
        double* const values[] = {&out.startX, &out.startY, &out.endX, &out.endY, &out.angle, &out.aspect, &out.skew};
        for (std::size_t i = 0; i < 7; ++i) {
            *values[i] = numbers[5 + i];
        }
        out.stops = stopsFrom(text.substr(bar + 1));
        return out;
    }

    void Gradient::sort(Stops& stops) {
        std::stable_sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    }

    Gradient::Stops Gradient::startingStops(float r, float g, float b, float a) {
        GradientStop first, last;
        first.r = r;
        first.g = g;
        first.b = b;
        last.offset = last.r = last.g = last.b = 1.0f;
        first.a = last.a = a;
        return {first, last};
    }

    Gradient::Stops Gradient::between(const Stops& from, const Stops& to, double t) {
        if (from.size() != to.size()) {
            return from;
        }
        Stops out;
        for (std::size_t i = 0; i < from.size(); ++i) {
            GradientStop stop = mixed(from[i], to[i], t, Blend::Srgb);
            stop.offset = std::clamp(stop.offset, 0.0, 1.0);
            for (float* channel : {&stop.r, &stop.g, &stop.b, &stop.a}) {
                *channel = std::clamp(*channel, 0.0f, 1.0f);
            }
            stop.link = from[i].link == to[i].link ? from[i].link : 0;
            out.push_back(stop);
        }
        sort(out);
        return out;
    }

    GradientStop Gradient::colorAt(const Stops& stops, double offset, Blend blend) {
        if (stops.empty()) {
            return GradientStop();
        }
        GradientStop out = offset < stops.front().offset ? stops.front() : stops.back();
        for (std::size_t i = 1; i < stops.size() && offset >= stops.front().offset; ++i) {
            if (offset < stops[i].offset) {
                out = mixed(stops[i - 1], stops[i], (offset - stops[i - 1].offset) / (stops[i].offset - stops[i - 1].offset), blend);
                break;
            }
        }
        out.offset = offset;
        out.link = 0;
        return out;
    }

    std::pair<BLPoint, BLPoint> Gradient::axisOver(const BLBox& box) const {
        if (axis == Axis::User) {
            return {BLPoint(startX, startY), BLPoint(endX, endY)};
        }
        const double w = box.x1 - box.x0, h = box.y1 - box.y0;
        if (axis == Axis::Box) {
            const double acrossX = w < 1e-9 ? 1.0 : w, acrossY = h < 1e-9 ? 1.0 : h;
            return {BLPoint(box.x0 + startX * acrossX, box.y0 + startY * acrossY), BLPoint(box.x0 + endX * acrossX, box.y0 + endY * acrossY)};
        }
        const double dx = std::cos(angle * kPi / 180.0), dy = std::sin(angle * kPi / 180.0);
        const BLPoint centre((box.x0 + box.x1) * 0.5, (box.y0 + box.y1) * 0.5);
        if (kind == Kind::Radial) {
            const double radius = (std::max)(w, h) * 0.5;
            return {centre, BLPoint(centre.x + dx * radius, centre.y + dy * radius)};
        }
        const double half = (std::fabs(w * dx) + std::fabs(h * dy)) * 0.5;
        return {BLPoint(centre.x - dx * half, centre.y - dy * half), BLPoint(centre.x + dx * half, centre.y + dy * half)};
    }

    BLMatrix2D Gradient::leanOf(const BLPoint& start, const BLPoint& end) const {
        const double across = kind == Kind::Radial ? (std::max)(aspect, 1e-4) : 1.0;
        BLMatrix2D m = BLMatrix2D::make_identity();
        if (across == 1.0 && skew == 0.0) {
            return m;
        }
        const double turn = std::atan2(end.y - start.y, end.x - start.x);
        m.post_translate(-start.x, -start.y);
        m.post_rotate(-turn);
        m.post_scale(1.0, across);
        m.post_transform(BLMatrix2D(1.0, 0.0, skew, 1.0, 0.0, 0.0));
        m.post_rotate(turn);
        m.post_translate(start.x, start.y);
        return m;
    }

    Gradient::Stops Gradient::drawnStops(float intensity) const {
        if (stops.empty()) {
            return {GradientStop()};
        }
        constexpr int kParts = 16;
        const bool bent = blend == Blend::Linear || intensity != 0.0f;
        Stops out = {brighter(stops.front(), intensity)};
        for (std::size_t i = 1; i < stops.size(); ++i) {
            const bool parted = bent && stops[i].offset > stops[i - 1].offset && !sameColor(stops[i - 1], stops[i]);
            for (int part = 1; parted && part < kParts; ++part) {
                out.push_back(brighter(mixed(stops[i - 1], stops[i], double(part) / kParts, blend), intensity));
            }
            out.push_back(brighter(stops[i], intensity));
        }
        return out;
    }

    std::vector<Gradient::Piece> Gradient::piecesAlong(const BLPath& path, double step, double overlap, float intensity) const {
        std::vector<std::vector<BLPoint>> lines;
        std::vector<char> closed;
        const auto newFigure = [&](const BLPoint& at) {
            lines.push_back({at});
            closed.push_back(0);
        };
        const BLPathView view = path.view();
        constexpr int kCurveParts = 24;
        for (std::size_t i = 0; i < view.size; ++i) {
            const BLPoint p = view.vertex_data[i];
            const std::uint8_t command = view.command_data[i];
            if (command == BL_PATH_CMD_MOVE || (lines.empty() && command != BL_PATH_CMD_CLOSE)) {
                newFigure(p);
                continue;
            }
            if (command == BL_PATH_CMD_CLOSE) {
                if (!lines.empty()) {
                    const BLPoint first = lines.back().front();
                    lines.back().push_back(first);
                    closed.back() = 1;
                }
                continue;
            }
            const BLPoint from = lines.back().back();
            const std::size_t reach = command == BL_PATH_CMD_CUBIC ? 2 : command == BL_PATH_CMD_QUAD ? 1 : 0;
            if (reach == 0 || i + reach >= view.size) {
                lines.back().push_back(p);
                continue;
            }
            const BLPoint q = view.vertex_data[i + 1], e = view.vertex_data[i + reach];
            for (int part = 1; part <= kCurveParts; ++part) {
                const double t = double(part) / kCurveParts, s = 1.0 - t;
                const double w0 = reach == 2 ? s * s * s : s * s, w1 = reach == 2 ? 3.0 * s * s * t : 2.0 * s * t, w2 = reach == 2 ? 3.0 * s * t * t : t * t,
                             w3 = reach == 2 ? t * t * t : 0.0;
                lines.back().push_back(BLPoint(from.x * w0 + p.x * w1 + q.x * w2 + e.x * w3, from.y * w0 + p.y * w1 + q.y * w2 + e.y * w3));
            }
            i += reach;
        }

        double total = 0.0;
        for (const std::vector<BLPoint>& line : lines) {
            for (std::size_t i = 1; i < line.size(); ++i) {
                total += std::hypot(line[i].x - line[i - 1].x, line[i].y - line[i - 1].y);
            }
        }
        std::vector<Piece> pieces;
        if (!(total > 1e-9)) {
            return pieces;
        }
        const auto colorAtLength = [&](double length) { return brighter(colorAt(length / total), intensity); };
        step = (std::max)(total / double(kMostPieces), step);
        double done = 0.0;
        for (std::size_t l = 0; l < lines.size(); ++l) {
            const std::vector<BLPoint>& line = lines[l];
            for (std::size_t i = 1; i < line.size(); ++i) {
                const BLPoint a = line[i - 1], b = line[i];
                const double length = std::hypot(b.x - a.x, b.y - a.y);
                if (length < 1e-9) {
                    continue;
                }
                if (i > 1 || closed[l] != 0) {
                    Piece corner;
                    corner.disc = true;
                    corner.from = corner.to = a;
                    corner.color = colorAtLength(done);
                    pieces.push_back(corner);
                }
                const double ux = (b.x - a.x) / length, uy = (b.y - a.y) / length;
                const int count = (std::max)(1, int(std::ceil(length / step)));
                for (int k = 0; k < count; ++k) {
                    const double s0 = length * k / count, s1 = length * (k + 1) / count;
                    const double end = k + 1 == count && i + 1 == line.size() ? s1 : s1 + overlap;
                    Piece piece;
                    piece.from = BLPoint(a.x + ux * s0, a.y + uy * s0);
                    piece.to = BLPoint(a.x + ux * end, a.y + uy * end);
                    piece.color = colorAtLength(done + (s0 + s1) * 0.5);
                    pieces.push_back(piece);
                }
                done += length;
            }
        }
        return pieces;
    }

}
