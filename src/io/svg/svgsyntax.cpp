#include "curvy/io/svg/svgsyntax.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace curvy::svg {

    namespace {

        constexpr double kPi = 3.14159265358979323846;

        bool space(char c) {
            return std::isspace(static_cast<unsigned char>(c)) != 0;
        }

        std::string lowered(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        struct NamedColor {
            const char* name;
            std::uint32_t rgb;
        };

        // The CSS colour keywords.
        const NamedColor kNamedColors[] = {
            {"aliceblue", 0xf0f8ff}, {"antiquewhite", 0xfaebd7}, {"aqua", 0x00ffff}, {"aquamarine", 0x7fffd4}, {"azure", 0xf0ffff},
            {"beige", 0xf5f5dc}, {"bisque", 0xffe4c4}, {"black", 0x000000}, {"blanchedalmond", 0xffebcd}, {"blue", 0x0000ff},
            {"blueviolet", 0x8a2be2}, {"brown", 0xa52a2a}, {"burlywood", 0xdeb887}, {"cadetblue", 0x5f9ea0}, {"chartreuse", 0x7fff00},
            {"chocolate", 0xd2691e}, {"coral", 0xff7f50}, {"cornflowerblue", 0x6495ed}, {"cornsilk", 0xfff8dc}, {"crimson", 0xdc143c},
            {"cyan", 0x00ffff}, {"darkblue", 0x00008b}, {"darkcyan", 0x008b8b}, {"darkgoldenrod", 0xb8860b}, {"darkgray", 0xa9a9a9},
            {"darkgreen", 0x006400}, {"darkgrey", 0xa9a9a9}, {"darkkhaki", 0xbdb76b}, {"darkmagenta", 0x8b008b}, {"darkolivegreen", 0x556b2f},
            {"darkorange", 0xff8c00}, {"darkorchid", 0x9932cc}, {"darkred", 0x8b0000}, {"darksalmon", 0xe9967a}, {"darkseagreen", 0x8fbc8f},
            {"darkslateblue", 0x483d8b}, {"darkslategray", 0x2f4f4f}, {"darkslategrey", 0x2f4f4f}, {"darkturquoise", 0x00ced1},
            {"darkviolet", 0x9400d3}, {"deeppink", 0xff1493}, {"deepskyblue", 0x00bfff}, {"dimgray", 0x696969}, {"dimgrey", 0x696969},
            {"dodgerblue", 0x1e90ff}, {"firebrick", 0xb22222}, {"floralwhite", 0xfffaf0}, {"forestgreen", 0x228b22}, {"fuchsia", 0xff00ff},
            {"gainsboro", 0xdcdcdc}, {"ghostwhite", 0xf8f8ff}, {"gold", 0xffd700}, {"goldenrod", 0xdaa520}, {"gray", 0x808080},
            {"green", 0x008000}, {"greenyellow", 0xadff2f}, {"grey", 0x808080}, {"honeydew", 0xf0fff0}, {"hotpink", 0xff69b4},
            {"indianred", 0xcd5c5c}, {"indigo", 0x4b0082}, {"ivory", 0xfffff0}, {"khaki", 0xf0e68c}, {"lavender", 0xe6e6fa},
            {"lavenderblush", 0xfff0f5}, {"lawngreen", 0x7cfc00}, {"lemonchiffon", 0xfffacd}, {"lightblue", 0xadd8e6}, {"lightcoral", 0xf08080},
            {"lightcyan", 0xe0ffff}, {"lightgoldenrodyellow", 0xfafad2}, {"lightgray", 0xd3d3d3}, {"lightgreen", 0x90ee90},
            {"lightgrey", 0xd3d3d3}, {"lightpink", 0xffb6c1}, {"lightsalmon", 0xffa07a}, {"lightseagreen", 0x20b2aa}, {"lightskyblue", 0x87cefa},
            {"lightslategray", 0x778899}, {"lightslategrey", 0x778899}, {"lightsteelblue", 0xb0c4de}, {"lightyellow", 0xffffe0},
            {"lime", 0x00ff00}, {"limegreen", 0x32cd32}, {"linen", 0xfaf0e6}, {"magenta", 0xff00ff}, {"maroon", 0x800000},
            {"mediumaquamarine", 0x66cdaa}, {"mediumblue", 0x0000cd}, {"mediumorchid", 0xba55d3}, {"mediumpurple", 0x9370db},
            {"mediumseagreen", 0x3cb371}, {"mediumslateblue", 0x7b68ee}, {"mediumspringgreen", 0x00fa9a}, {"mediumturquoise", 0x48d1cc},
            {"mediumvioletred", 0xc71585}, {"midnightblue", 0x191970}, {"mintcream", 0xf5fffa}, {"mistyrose", 0xffe4e1}, {"moccasin", 0xffe4b5},
            {"navajowhite", 0xffdead}, {"navy", 0x000080}, {"oldlace", 0xfdf5e6}, {"olive", 0x808000}, {"olivedrab", 0x6b8e23},
            {"orange", 0xffa500}, {"orangered", 0xff4500}, {"orchid", 0xda70d6}, {"palegoldenrod", 0xeee8aa}, {"palegreen", 0x98fb98},
            {"paleturquoise", 0xafeeee}, {"palevioletred", 0xdb7093}, {"papayawhip", 0xffefd5}, {"peachpuff", 0xffdab9}, {"peru", 0xcd853f},
            {"pink", 0xffc0cb}, {"plum", 0xdda0dd}, {"powderblue", 0xb0e0e6}, {"purple", 0x800080}, {"rebeccapurple", 0x663399},
            {"red", 0xff0000}, {"rosybrown", 0xbc8f8f}, {"royalblue", 0x4169e1}, {"saddlebrown", 0x8b4513}, {"salmon", 0xfa8072},
            {"sandybrown", 0xf4a460}, {"seagreen", 0x2e8b57}, {"seashell", 0xfff5ee}, {"sienna", 0xa0522d}, {"silver", 0xc0c0c0},
            {"skyblue", 0x87ceeb}, {"slateblue", 0x6a5acd}, {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xfffafa},
            {"springgreen", 0x00ff7f}, {"steelblue", 0x4682b4}, {"tan", 0xd2b48c}, {"teal", 0x008080}, {"thistle", 0xd8bfd8},
            {"tomato", 0xff6347}, {"turquoise", 0x40e0d0}, {"violet", 0xee82ee}, {"wheat", 0xf5deb3}, {"white", 0xffffff},
            {"whitesmoke", 0xf5f5f5}, {"yellow", 0xffff00}, {"yellowgreen", 0x9acd32},
        };

        newui::Color fromRgb(std::uint32_t rgb, float alpha = 1.0f) {
            return newui::Color(float((rgb >> 16) & 0xff) / 255.0f, float((rgb >> 8) & 0xff) / 255.0f, float(rgb & 0xff) / 255.0f, alpha);
        }

        int hexDigit(char c) {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        }

        std::optional<newui::Color> hexColor(const std::string& text) {
            std::string digits = text.substr(1);
            for (const char c : digits) {
                if (hexDigit(c) < 0) {
                    return std::nullopt;
                }
            }
            if (digits.size() == 3 || digits.size() == 4) {
                std::string full;
                for (const char c : digits) {
                    full += c;
                    full += c;
                }
                digits = full;
            }
            if (digits.size() != 6 && digits.size() != 8) {
                return std::nullopt;
            }
            const auto byte = [&digits](std::size_t at) { return float(hexDigit(digits[at]) * 16 + hexDigit(digits[at + 1])) / 255.0f; };
            return newui::Color(byte(0), byte(2), byte(4), digits.size() == 8 ? byte(6) : 1.0f);
        }

        // The arguments of a functional colour: numbers, each marked when it was a percentage. Commas, spaces and "/" separate them.
        bool colorArguments(const std::string& body, std::vector<double>& values, std::vector<bool>& percent) {
            const char* p = body.c_str();
            for (;;) {
                while (*p != '\0' && (space(*p) || *p == ',' || *p == '/')) {
                    ++p;
                }
                if (*p == '\0') {
                    return true;
                }
                char* end = nullptr;
                const double value = std::strtod(p, &end);
                if (end == p) {
                    return false;
                }
                p = end;
                const bool isPercent = *p == '%';
                if (isPercent) {
                    ++p;
                }
                if (std::strncmp(p, "deg", 3) == 0) {
                    p += 3;
                }
                values.push_back(value);
                percent.push_back(isPercent);
            }
        }

        float unit(double value) {
            return float(std::clamp(value, 0.0, 1.0));
        }

        float hueChannel(double p, double q, double t) {
            if (t < 0.0) {
                t += 1.0;
            }
            if (t > 1.0) {
                t -= 1.0;
            }
            if (t < 1.0 / 6.0) {
                return float(p + (q - p) * 6.0 * t);
            }
            if (t < 0.5) {
                return float(q);
            }
            if (t < 2.0 / 3.0) {
                return float(p + (q - p) * (2.0 / 3.0 - t) * 6.0);
            }
            return float(p);
        }

        // Adds the straight segment from `from` to `to` as a cubic one (handles at a third and two thirds).
        void straightCubic(std::vector<BLPoint>& points, const BLPoint& from, const BLPoint& to) {
            points.push_back(BLPoint(from.x + (to.x - from.x) / 3.0, from.y + (to.y - from.y) / 3.0));
            points.push_back(BLPoint(from.x + (to.x - from.x) * 2.0 / 3.0, from.y + (to.y - from.y) * 2.0 / 3.0));
            points.push_back(to);
        }

        bool samePoint(const BLPoint& a, const BLPoint& b) {
            return std::fabs(a.x - b.x) < 1e-9 && std::fabs(a.y - b.y) < 1e-9;
        }

        // One subpath read from a BLPath: its segments as (kind, points) before they become a Subpath.
        struct Segment {
            int kind;   // 1 line, 2 quadratic, 3 cubic
            BLPoint p[3];
        };

        void finishSubpath(const BLPoint& start, std::vector<Segment>& segments, bool closed, std::vector<Subpath>& out) {
            if (segments.empty()) {
                return;
            }
            const bool curved = std::any_of(segments.begin(), segments.end(), [](const Segment& s) { return s.kind != 1; });
            Subpath subpath;
            subpath.closed = closed;
            subpath.cubic = curved;
            if (!curved) {
                subpath.points.push_back(start);
                for (const Segment& segment : segments) {
                    subpath.points.push_back(segment.p[0]);
                }
                if (closed && subpath.points.size() > 2 && samePoint(subpath.points.front(), subpath.points.back())) {
                    subpath.points.pop_back();
                }
            } else {
                BLPoint at = start;
                subpath.points.push_back(start);
                for (const Segment& segment : segments) {
                    if (segment.kind == 1) {
                        straightCubic(subpath.points, at, segment.p[0]);
                        at = segment.p[0];
                    } else if (segment.kind == 2) {
                        const BLPoint& c = segment.p[0];
                        const BLPoint& end = segment.p[1];
                        subpath.points.push_back(BLPoint(at.x + (c.x - at.x) * 2.0 / 3.0, at.y + (c.y - at.y) * 2.0 / 3.0));
                        subpath.points.push_back(BLPoint(end.x + (c.x - end.x) * 2.0 / 3.0, end.y + (c.y - end.y) * 2.0 / 3.0));
                        subpath.points.push_back(end);
                        at = end;
                    } else {
                        subpath.points.push_back(segment.p[0]);
                        subpath.points.push_back(segment.p[1]);
                        subpath.points.push_back(segment.p[2]);
                        at = segment.p[2];
                    }
                }
                if (closed) {
                    if (!samePoint(at, start)) {
                        straightCubic(subpath.points, at, start);
                    }
                    subpath.points.pop_back();   // the closing anchor is the first one
                }
            }
            if (subpath.points.size() >= 2) {
                out.push_back(std::move(subpath));
            }
            segments.clear();
        }

    }

    std::string trim(const std::string& text) {
        std::size_t first = 0, last = text.size();
        while (first < last && space(text[first])) {
            ++first;
        }
        while (last > first && space(text[last - 1])) {
            --last;
        }
        return text.substr(first, last - first);
    }

    std::vector<double> numberList(const std::string& text) {
        std::vector<double> values;
        const char* p = text.c_str();
        for (;;) {
            while (*p != '\0' && (space(*p) || *p == ',')) {
                ++p;
            }
            if (*p == '\0') {
                break;
            }
            char* end = nullptr;
            const double value = std::strtod(p, &end);
            if (end == p) {
                break;
            }
            values.push_back(value);
            p = end;
        }
        return values;
    }

    bool parseLength(const std::string& text, double& out, double percentBase) {
        const std::string t = trim(text);
        if (t.empty()) {
            return false;
        }
        char* end = nullptr;
        double value = std::strtod(t.c_str(), &end);
        if (end == t.c_str() || !std::isfinite(value)) {
            return false;
        }
        const std::string unitName = lowered(trim(std::string(end)));
        if (unitName.empty() || unitName == "px") {
        } else if (unitName == "%") {
            value = value / 100.0 * percentBase;
        } else if (unitName == "pt") {
            value /= kPointsPerPixel;
        } else if (unitName == "pc") {
            value *= 16.0;
        } else if (unitName == "in") {
            value *= 96.0;
        } else if (unitName == "mm") {
            value *= 96.0 / 25.4;
        } else if (unitName == "cm") {
            value *= 96.0 / 2.54;
        } else if (unitName == "em") {
            value *= 16.0;
        } else if (unitName == "ex") {
            value *= 8.0;
        } else {
            return false;
        }
        out = value;
        return true;
    }

    std::optional<newui::Color> parseColor(const std::string& text) {
        const std::string t = lowered(trim(text));
        if (t.empty()) {
            return std::nullopt;
        }
        if (t[0] == '#') {
            return hexColor(t);
        }
        const std::size_t open = t.find('(');
        if (open != std::string::npos) {
            const std::size_t close = t.find(')', open);
            if (close == std::string::npos) {
                return std::nullopt;
            }
            const std::string name = trim(t.substr(0, open));
            std::vector<double> v;
            std::vector<bool> percent;
            if (!colorArguments(t.substr(open + 1, close - open - 1), v, percent) || v.size() < 3 || v.size() > 4) {
                return std::nullopt;
            }
            const float alpha = v.size() == 4 ? unit(percent[3] ? v[3] / 100.0 : v[3]) : 1.0f;
            if (name == "rgb" || name == "rgba") {
                const auto channel = [&](std::size_t i) { return unit(percent[i] ? v[i] / 100.0 : v[i] / 255.0); };
                return newui::Color(channel(0), channel(1), channel(2), alpha);
            }
            if (name == "hsl" || name == "hsla") {
                const double h = std::fmod(std::fmod(v[0], 360.0) + 360.0, 360.0) / 360.0;
                const double s = std::clamp(v[1] / 100.0, 0.0, 1.0);
                const double l = std::clamp(v[2] / 100.0, 0.0, 1.0);
                if (s == 0.0) {
                    return newui::Color(float(l), float(l), float(l), alpha);
                }
                const double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
                const double p = 2.0 * l - q;
                return newui::Color(hueChannel(p, q, h + 1.0 / 3.0), hueChannel(p, q, h), hueChannel(p, q, h - 1.0 / 3.0), alpha);
            }
            return std::nullopt;
        }
        if (t == "transparent") {
            return newui::Color(0.0f, 0.0f, 0.0f, 0.0f);
        }
        for (const NamedColor& named : kNamedColors) {
            if (t == named.name) {
                return fromRgb(named.rgb);
            }
        }
        return std::nullopt;
    }

    jitnodes::Matrix2D parseTransform(const std::string& text, bool* complete) {
        using jitnodes::Matrix2D;
        Matrix2D result;
        std::size_t pos = 0;
        const auto stop = [&]() {
            if (complete != nullptr) {
                *complete = false;
            }
            return result;
        };
        if (complete != nullptr) {
            *complete = true;
        }
        for (;;) {
            while (pos < text.size() && (space(text[pos]) || text[pos] == ',')) {
                ++pos;
            }
            if (pos >= text.size()) {
                return result;
            }
            const std::size_t open = text.find('(', pos);
            const std::size_t close = open == std::string::npos ? std::string::npos : text.find(')', open);
            if (close == std::string::npos) {
                return stop();
            }
            const std::string name = trim(text.substr(pos, open - pos));
            const std::vector<double> a = numberList(text.substr(open + 1, close - open - 1));
            pos = close + 1;
            Matrix2D m;
            if (name == "matrix" && a.size() == 6) {
                m = Matrix2D{a[0], a[1], a[2], a[3], a[4], a[5]};
            } else if (name == "translate" && (a.size() == 1 || a.size() == 2)) {
                m = Matrix2D::translation(a[0], a.size() > 1 ? a[1] : 0.0);
            } else if (name == "scale" && (a.size() == 1 || a.size() == 2)) {
                m = Matrix2D::scaling(a[0], a.size() > 1 ? a[1] : a[0]);
            } else if (name == "rotate" && (a.size() == 1 || a.size() == 3)) {
                const double cx = a.size() == 3 ? a[1] : 0.0, cy = a.size() == 3 ? a[2] : 0.0;
                m = Matrix2D::translation(-cx, -cy).then(Matrix2D::rotation(a[0] * kPi / 180.0)).then(Matrix2D::translation(cx, cy));
            } else if (name == "skewX" && a.size() == 1) {
                m = Matrix2D{1.0, 0.0, std::tan(a[0] * kPi / 180.0), 1.0, 0.0, 0.0};
            } else if (name == "skewY" && a.size() == 1) {
                m = Matrix2D{1.0, std::tan(a[0] * kPi / 180.0), 0.0, 1.0, 0.0, 0.0};
            } else {
                return stop();
            }
            result = m.then(result);   // later functions apply first
        }
    }

    bool parsePathData(const std::string& data, BLPath& path) {
        const char* p = data.c_str();
        const auto skip = [&]() {
            while (*p != '\0' && (space(*p) || *p == ',')) {
                ++p;
            }
        };
        const auto isNumberStart = [&]() {
            skip();
            return std::isdigit(static_cast<unsigned char>(*p)) || *p == '-' || *p == '+' || *p == '.';
        };
        const auto readNumber = [&](double& out) {
            skip();
            char* end = nullptr;
            out = std::strtod(p, &end);
            if (end == p || !std::isfinite(out)) {
                return false;
            }
            p = end;
            return true;
        };
        const auto readFlag = [&](bool& out) {
            skip();
            if (*p != '0' && *p != '1') {
                return false;
            }
            out = *p == '1';
            ++p;
            return true;
        };

        double cx = 0.0, cy = 0.0, sx = 0.0, sy = 0.0;   // current point, subpath start
        double lcx = 0.0, lcy = 0.0;                     // last control point, for S and T
        char prev = 0;
        char cmd = 0;
        bool needMove = true;                            // a drawing command after Z starts at the subpath start
        skip();
        while (*p != '\0') {
            if (std::isalpha(static_cast<unsigned char>(*p))) {
                cmd = *p++;
            } else if (cmd == 0 || cmd == 'Z' || cmd == 'z') {
                return false;
            } else if (cmd == 'M') {
                cmd = 'L';
            } else if (cmd == 'm') {
                cmd = 'l';
            }
            const bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
            const char up = char(std::toupper(static_cast<unsigned char>(cmd)));
            const double ox = rel ? cx : 0.0, oy = rel ? cy : 0.0;
            if (up == 'Z') {
                if (!needMove) {
                    path.close();
                }
                cx = sx;
                cy = sy;
                needMove = true;
                prev = 'Z';
                skip();
                continue;
            }
            if (!isNumberStart()) {
                return false;
            }
            const auto beginDraw = [&]() {
                if (needMove) {
                    path.move_to(cx, cy);
                    sx = cx;
                    sy = cy;
                    needMove = false;
                }
            };
            double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0, x = 0.0, y = 0.0;
            switch (up) {
                case 'M':
                    if (!readNumber(x) || !readNumber(y)) {
                        return false;
                    }
                    cx = ox + x;
                    cy = oy + y;
                    path.move_to(cx, cy);
                    sx = cx;
                    sy = cy;
                    needMove = false;
                    break;
                case 'L':
                    if (!readNumber(x) || !readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    cx = ox + x;
                    cy = oy + y;
                    path.line_to(cx, cy);
                    break;
                case 'H':
                    if (!readNumber(x)) {
                        return false;
                    }
                    beginDraw();
                    cx = ox + x;
                    path.line_to(cx, cy);
                    break;
                case 'V':
                    if (!readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    cy = oy + y;
                    path.line_to(cx, cy);
                    break;
                case 'C':
                    if (!readNumber(x1) || !readNumber(y1) || !readNumber(x2) || !readNumber(y2) || !readNumber(x) || !readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    path.cubic_to(ox + x1, oy + y1, ox + x2, oy + y2, ox + x, oy + y);
                    lcx = ox + x2;
                    lcy = oy + y2;
                    cx = ox + x;
                    cy = oy + y;
                    break;
                case 'S':
                    if (!readNumber(x2) || !readNumber(y2) || !readNumber(x) || !readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    x1 = (prev == 'C' || prev == 'S') ? 2.0 * cx - lcx : cx;
                    y1 = (prev == 'C' || prev == 'S') ? 2.0 * cy - lcy : cy;
                    path.cubic_to(x1, y1, ox + x2, oy + y2, ox + x, oy + y);
                    lcx = ox + x2;
                    lcy = oy + y2;
                    cx = ox + x;
                    cy = oy + y;
                    break;
                case 'Q':
                    if (!readNumber(x1) || !readNumber(y1) || !readNumber(x) || !readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    path.quad_to(ox + x1, oy + y1, ox + x, oy + y);
                    lcx = ox + x1;
                    lcy = oy + y1;
                    cx = ox + x;
                    cy = oy + y;
                    break;
                case 'T':
                    if (!readNumber(x) || !readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    x1 = (prev == 'Q' || prev == 'T') ? 2.0 * cx - lcx : cx;
                    y1 = (prev == 'Q' || prev == 'T') ? 2.0 * cy - lcy : cy;
                    path.quad_to(x1, y1, ox + x, oy + y);
                    lcx = x1;
                    lcy = y1;
                    cx = ox + x;
                    cy = oy + y;
                    break;
                case 'A': {
                    double rx = 0.0, ry = 0.0, rotation = 0.0;
                    bool large = false, sweep = false;
                    if (!readNumber(rx) || !readNumber(ry) || !readNumber(rotation) || !readFlag(large) || !readFlag(sweep) || !readNumber(x) ||
                        !readNumber(y)) {
                        return false;
                    }
                    beginDraw();
                    cx = ox + x;
                    cy = oy + y;
                    if (std::fabs(rx) < 1e-12 || std::fabs(ry) < 1e-12) {
                        path.line_to(cx, cy);
                    } else {
                        path.elliptic_arc_to(BLPoint(std::fabs(rx), std::fabs(ry)), rotation * kPi / 180.0, large, sweep, BLPoint(cx, cy));
                    }
                    break;
                }
                default:
                    return false;
            }
            prev = up;
            skip();
        }
        return true;
    }

    std::string formatNumber(double value, int decimals) {
        decimals = std::clamp(decimals, 0, 12);
        if (!std::isfinite(value)) {
            return "0";
        }
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
        std::string text = buffer;
        if (text.find('.') != std::string::npos) {
            while (!text.empty() && text.back() == '0') {
                text.pop_back();
            }
            if (!text.empty() && text.back() == '.') {
                text.pop_back();
            }
        }
        if (text == "-0" || text.empty()) {
            return "0";
        }
        return text;
    }

    std::string escapeXml(const std::string& text) {
        std::string out;
        out.reserve(text.size());
        for (const char c : text) {
            switch (c) {
                case '&':
                    out += "&amp;";
                    break;
                case '<':
                    out += "&lt;";
                    break;
                case '>':
                    out += "&gt;";
                    break;
                case '"':
                    out += "&quot;";
                    break;
                case '\n':
                    out += "&#10;";
                    break;
                default:
                    out += c;
                    break;
            }
        }
        return out;
    }

    std::string hexColor(float r, float g, float b) {
        const auto byte = [](float v) { return unsigned(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        char buffer[8];
        std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", byte(r), byte(g), byte(b));
        return buffer;
    }

    std::string pathText(const BLPath& path, int decimals) {
        std::string d;
        const std::uint8_t* cmd = path.command_data();
        const BLPoint* v = path.vertex_data();
        const std::size_t n = path.size();
        const auto point = [&](std::size_t i) { return formatNumber(v[i].x, decimals) + " " + formatNumber(v[i].y, decimals); };
        for (std::size_t i = 0; i < n; ++i) {
            switch (cmd[i]) {
                case BL_PATH_CMD_MOVE:
                    d += "M" + point(i) + " ";
                    break;
                case BL_PATH_CMD_ON:
                    d += "L" + point(i) + " ";
                    break;
                case BL_PATH_CMD_QUAD:
                    if (i + 1 < n) {
                        d += "Q" + point(i) + " " + point(i + 1) + " ";
                    }
                    i += 1;
                    break;
                case BL_PATH_CMD_CUBIC:
                    if (i + 2 < n) {
                        d += "C" + point(i) + " " + point(i + 1) + " " + point(i + 2) + " ";
                    }
                    i += 2;
                    break;
                case BL_PATH_CMD_CLOSE:
                    d += "Z ";
                    break;
                default:
                    break;
            }
        }
        if (!d.empty()) {
            d.pop_back();
        }
        return d;
    }

    const std::vector<std::string>& cssBlendModes() {
        static const std::vector<std::string> names = {"normal",      "multiply",   "screen",     "overlay",    "darken",     "lighten",
                                                       "color-dodge", "color-burn", "hard-light", "soft-light", "difference", "exclusion"};
        return names;
    }

    std::string transformText(const jitnodes::Matrix2D& m, int decimals) {
        const double tiny = 0.5 * std::pow(10.0, -double(std::clamp(decimals, 0, 12)));
        const bool linearIdentity = std::fabs(m.a - 1.0) < 1e-9 && std::fabs(m.b) < 1e-9 && std::fabs(m.c) < 1e-9 && std::fabs(m.d - 1.0) < 1e-9;
        if (linearIdentity) {
            if (std::fabs(m.e) < tiny && std::fabs(m.f) < tiny) {
                return std::string();
            }
            return "translate(" + formatNumber(m.e, decimals) + " " + formatNumber(m.f, decimals) + ")";
        }
        // The linear part keeps more decimals than the move: a rounded scale or turn moves far points by more than the precision.
        const int linear = (std::max)(decimals, 6);
        return "matrix(" + formatNumber(m.a, linear) + " " + formatNumber(m.b, linear) + " " + formatNumber(m.c, linear) + " " +
               formatNumber(m.d, linear) + " " + formatNumber(m.e, decimals) + " " + formatNumber(m.f, decimals) + ")";
    }

    std::vector<Subpath> subpathsOf(const BLPath& path) {
        std::vector<Subpath> out;
        const BLPathView view = path.view();
        const std::size_t size = view.size;
        const std::uint8_t* commands = view.command_data;
        const BLPoint* vertices = view.vertex_data;
        std::vector<Segment> segments;
        BLPoint start(0.0, 0.0);
        std::size_t i = 0;
        while (i < size) {
            const std::uint8_t command = commands[i];
            if (command == BL_PATH_CMD_MOVE) {
                finishSubpath(start, segments, false, out);
                start = vertices[i];
                ++i;
            } else if (command == BL_PATH_CMD_ON) {
                Segment segment{1, {vertices[i], BLPoint(), BLPoint()}};
                segments.push_back(segment);
                ++i;
            } else if (command == BL_PATH_CMD_QUAD && i + 1 < size) {
                Segment segment{2, {vertices[i], vertices[i + 1], BLPoint()}};
                segments.push_back(segment);
                i += 2;
            } else if (command == BL_PATH_CMD_CUBIC && i + 2 < size) {
                Segment segment{3, {vertices[i], vertices[i + 1], vertices[i + 2]}};
                segments.push_back(segment);
                i += 3;
            } else if (command == BL_PATH_CMD_CLOSE) {
                finishSubpath(start, segments, true, out);
                ++i;
            } else {
                ++i;
            }
        }
        finishSubpath(start, segments, false, out);
        return out;
    }

}
