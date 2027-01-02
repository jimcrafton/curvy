#include "curvy/document/gradient.h"

#include "curvy/document/artworkpainter.h"

#include <jitnodes/geo/floatImage.h>

#include <algorithm>
#include <cctype>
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
            if (a.radius > 0.0 || b.radius > 0.0) {
                const GradientStop from = Gradient::pointOf(a), to = Gradient::pointOf(b);
                out.x = from.x + (to.x - from.x) * t;
                out.y = from.y + (to.y - from.y) * t;
                out.radius = std::clamp(from.radius + (to.radius - from.radius) * t, 1e-3, 10.0);
            }
            return out;
        }

        bool sameColor(const GradientStop& a, const GradientStop& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

        // Where a program's own lines start: after its parameters declared between bars.
        std::size_t afterDeclarations(const std::string& program) {
            std::size_t from = 0;
            for (std::size_t at = 0; at < program.size();) {
                if (std::isspace(static_cast<unsigned char>(program[at])) != 0) {
                    ++at;
                } else if (program[at] == '#') {
                    at = (std::min)(program.find('\n', at), program.size());
                } else if (program[at] == '|') {
                    bool quoted = false;
                    for (++at; at < program.size() && (quoted || program[at] != '|'); ++at) {
                        quoted = program[at] == '"' ? !quoted : quoted;
                    }
                    from = at = (std::min)(at + 1, program.size());
                } else {
                    break;
                }
            }
            return from;
        }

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
            if (stop.radius > 0.0) {
                text += " " + shortest(stop.x) + " " + shortest(stop.y) + " " + shortest(stop.radius);
            }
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
                if (word[0] == '@' && (numbers.size() == 5 || numbers.size() == 8)) {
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
            if (numbers.size() != 5 && numbers.size() != 8) {
                return refuse("a stop is an offset, red, green, blue and alpha, and a point's x, y and radius");
            }
            const auto share = [&numbers](std::size_t i) { return std::clamp(numbers[i], 0.0, 1.0); };
            stop.offset = share(0);
            stop.r = float(share(1));
            stop.g = float(share(2));
            stop.b = float(share(3));
            stop.a = float(share(4));
            if (numbers.size() == 8 && numbers[7] > 0.0) {
                stop.x = std::clamp(numbers[5], -10.0, 10.0);
                stop.y = std::clamp(numbers[6], -10.0, 10.0);
                stop.radius = std::clamp(numbers[7], 1e-3, 10.0);
            }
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
        if (focusX != 0.0 || focusY != 0.0 || perLetter) {
            out += " " + shortest(focusX) + " " + shortest(focusY) + (perLetter ? " 1" : "");
        }
        out += "|" + textOf(stops);
        if (kind == Kind::Function) {
            out += "|";
            for (const double value : {numbers[0], numbers[1], numbers[2], numbers[3], time}) {
                out += shortest(value) + " ";
            }
            for (const auto& [name, value] : inputs) {
                out += name + "=" + shortest(value) + " ";
            }
            out += "|" + function;
        }
        return out;
    }

    Gradient Gradient::fromText(const std::string& text) {
        Gradient out;
        const std::size_t bar = text.find('|');
        std::istringstream in(text.substr(0, bar));
        std::vector<double> numbers;
        for (std::string word; in >> word;) {
            numbers.push_back(numberFrom(word).value_or(0.0));
        }
        if (bar == std::string::npos || (numbers.size() != 12 && numbers.size() != 14 && numbers.size() != 15)) {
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
        out.perLetter = numbers.size() == 15;
        if (numbers.size() >= 14) {
            out.focusX = numbers[12];
            out.focusY = numbers[13];
        }
        const std::size_t second = out.kind == Kind::Function ? text.find('|', bar + 1) : std::string::npos;
        const std::size_t third = second != std::string::npos ? text.find('|', second + 1) : std::string::npos;
        out.stops = stopsFrom(text.substr(bar + 1, second == std::string::npos ? second : second - bar - 1));
        if (third != std::string::npos) {
            out.function = text.substr(third + 1);
            std::istringstream values(text.substr(second + 1, third - second - 1));
            std::size_t count = 0;
            for (std::string word; values >> word;) {
                const std::size_t equals = word.find('=');
                const double value = numberFrom(word.substr(equals == std::string::npos ? 0 : equals + 1)).value_or(0.0);
                if (equals != std::string::npos) {
                    out.inputs.emplace_back(word.substr(0, equals), float(value));
                } else if (count < 4) {
                    out.numbers[count++] = value;
                } else {
                    out.time = value;
                }
            }
        }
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

    Gradient::Stops Gradient::between(const Stops& from, const Stops& to, double t, Blend blend) {
        if (from.size() != to.size()) {
            return from;
        }
        Stops out;
        for (std::size_t i = 0; i < from.size(); ++i) {
            GradientStop stop = mixed(from[i], to[i], t, blend);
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
        out.x = out.y = out.radius = 0.0;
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
        if (kind == Kind::Radial || kind == Kind::Conic) {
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

    BLPoint Gradient::focusOver(const BLPoint& start, const BLPoint& end) const {
        constexpr double kMost = 0.99;   // on the rim the colours would have no room on that side
        const double away = std::hypot(focusX, focusY), fit = away > kMost ? kMost / away : 1.0;
        const double dx = end.x - start.x, dy = end.y - start.y, x = focusX * fit, y = focusY * fit;
        return BLPoint(start.x + dx * x - dy * y, start.y + dy * x + dx * y);
    }

    double Gradient::offsetAt(const BLPoint& start, const BLPoint& end, const BLPoint& p) const {
        const double dx = end.x - start.x, dy = end.y - start.y, length = dx * dx + dy * dy;
        if (!(length > 0.0)) {
            return 1.0;
        }
        if (kind == Kind::Conic) {
            const double turn = std::atan2((p.y - start.y) * dx - (p.x - start.x) * dy, (p.x - start.x) * dx + (p.y - start.y) * dy) / (2.0 * kPi);
            return turn < 0.0 ? turn + 1.0 : turn;
        }
        if (kind != Kind::Radial) {
            return ((p.x - start.x) * dx + (p.y - start.y) * dy) / length;
        }
        // The circle at t has its centre t of the way from the focus to the centre, and t of the radius.
        const BLPoint focus = focusOver(start, end);
        const double cx = start.x - focus.x, cy = start.y - focus.y, x = p.x - focus.x, y = p.y - focus.y;
        const double room = length - cx * cx - cy * cy, toward = x * cx + y * cy;
        return (std::sqrt(toward * toward + room * (x * x + y * y)) - toward) / room;
    }

    Gradient Gradient::through(const BLMatrix2D& m) const {
        Gradient out = *this;
        if (kind == Kind::Function) {   // its program starts by going back
            out.axis = Axis::User;
            BLMatrix2D back = m;
            if (back.invert() == BL_SUCCESS && !(back.m00 == 1.0 && back.m01 == 0.0 && back.m10 == 0.0 && back.m11 == 1.0 && back.m20 == 0.0 && back.m21 == 0.0)) {
                const auto line = [](double x, double y, double plus) { return shortest(float(x)) + " * x + " + shortest(float(y)) + " * y + " + shortest(float(plus)) + ";\n"; };
                const std::size_t from = afterDeclarations(function);
                out.function.insert(from, (from > 0 ? "\n_x = " : "_x = ") + line(back.m00, back.m10, back.m20) + "y = " + line(back.m01, back.m11, back.m21) + "x = _x;\n");
            }
            return out;
        }
        const BLPoint start(startX, startY), end(endX, endY);
        BLMatrix2D whole = leanOf(start, end);
        whole.post_transform(m);
        const BLPoint along = whole.map_vector(end.x - start.x, end.y - start.y), across = whole.map_vector(start.y - end.y, end.x - start.x);
        const BLPoint at = whole.map_point(start);
        out.axis = Axis::User;
        out.skew = 0.0;
        out.startX = at.x;
        out.startY = at.y;
        out.endX = at.x + along.x;
        out.endY = at.y + along.y;
        const double length = std::hypot(along.x, along.y), wide = std::hypot(across.x, across.y);
        if (!(length > 0.0) || !(wide > 0.0)) {
            return out;
        }
        if (kind != Kind::Radial) {
            // Its colours are in bands along `across`: the axis goes straight over them.
            const BLPoint over(-across.y / wide, across.x / wide);
            const double far = along.x * over.x + along.y * over.y;
            out.endX = at.x + over.x * far;
            out.endY = at.y + over.y * far;
            return out;
        }
        const double leaned = (across.x * along.x + across.y * along.y) / length, upright = (across.y * along.x - across.x * along.y) / length;
        out.aspect = (std::max)(std::fabs(upright) / length, 1e-4);
        out.skew = std::fabs(upright) > 1e-9 * length && std::fabs(leaned) > 1e-9 * length ? leaned / upright : 0.0;
        out.focusY = upright < 0.0 ? -focusY : focusY;
        return out;
    }

    Gradient Gradient::inBox(const BLBox& box) const {
        Gradient out = *this;
        const double w = box.x1 - box.x0, h = box.y1 - box.y0;
        if (w > 1e-9 && h > 1e-9) {
            out.axis = Axis::Box;
            out.startX = (startX - box.x0) / w;
            out.startY = (startY - box.y0) / h;
            out.endX = (endX - box.x0) / w;
            out.endY = (endY - box.y0) / h;
        }
        return out;
    }

    bool Gradient::setCircles(BLPoint from, double fromRadius, BLPoint to, double toRadius) {
        kind = Kind::Radial;
        axis = Axis::User;
        aspect = 1.0;
        skew = focusX = focusY = 0.0;
        if (fromRadius > toRadius) {
            std::swap(from, to);
            std::swap(fromRadius, toRadius);
            std::reverse(stops.begin(), stops.end());
            for (GradientStop& stop : stops) {
                stop.offset = 1.0 - stop.offset;
            }
        }
        startX = to.x;
        startY = to.y;
        endX = to.x + toRadius;
        endY = to.y;
        const double grown = toRadius - fromRadius, apart = std::hypot(to.x - from.x, to.y - from.y);
        if (grown < 1e-9 * (std::max)(toRadius, 1e-9)) {
            kind = apart > 0.0 ? Kind::Linear : kind;
            startX = from.x;
            startY = from.y;
            endX = apart > 0.0 ? to.x : endX;
            endY = to.y;
            return !(toRadius > 0.0);
        }
        // Back from the smaller circle to where it has no size: the focus, with all colours from there on.
        const double back = fromRadius / grown;
        focusX = (from.x - back * (to.x - from.x) - to.x) / toRadius;
        focusY = (from.y - back * (to.y - from.y) - to.y) / toRadius;
        const double first = fromRadius / toRadius;
        for (GradientStop& stop : stops) {
            stop.offset = first + (1.0 - first) * stop.offset;
        }
        const double away = std::hypot(focusX, focusY);
        if (away >= 1.0) {
            focusX *= 0.99 / away;
            focusY *= 0.99 / away;
            return false;
        }
        return first == 0.0 || spread == Spread::Pad;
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
