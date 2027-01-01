#include "curvy/io/svg/svgtext.h"

#include "curvy/document/textnode.h"
#include "curvy/document/textpath.h"
#include "curvy/io/svg/svgsyntax.h"
#include "curvy/io/textobject.h"

#include <algorithm>
#include <cmath>

namespace curvy::svg {

    using jitnodes::Matrix2D;

    namespace {

        constexpr double kSnap = 1e-5;

        std::string withoutPart(std::string_view key) {
            return std::string(key.substr(0, key.find('#')));
        }

        // The matrix that takes the points `from` to `to`; nothing when none does within the precision of floats.
        std::optional<Matrix2D> matrixBetween(const std::vector<BLPoint>& from, const std::vector<BLPoint>& to) {
            const auto cross = [&from](std::size_t a, std::size_t b, std::size_t c) {
                return (from[b].x - from[a].x) * (from[c].y - from[a].y) - (from[b].y - from[a].y) * (from[c].x - from[a].x);
            };
            // Three points far apart: the farthest from the first, and the one farthest off the line through both.
            std::size_t b = 0, c = 0;
            for (std::size_t i = 1; i < from.size(); ++i) {
                const auto away = [&from](std::size_t k) { return std::hypot(from[k].x - from[0].x, from[k].y - from[0].y); };
                b = away(i) > away(b) ? i : b;
            }
            for (std::size_t i = 1; i < from.size(); ++i) {
                c = std::fabs(cross(0, b, i)) > std::fabs(cross(0, b, c)) ? i : c;
            }
            const double area = from.empty() ? 0.0 : cross(0, b, c);
            if (std::fabs(area) < 1e-9) {
                return std::nullopt;
            }
            const double ux = from[b].x - from[0].x, uy = from[b].y - from[0].y, vx = from[c].x - from[0].x, vy = from[c].y - from[0].y;
            const double px = to[b].x - to[0].x, py = to[b].y - to[0].y, qx = to[c].x - to[0].x, qy = to[c].y - to[0].y;
            Matrix2D m;
            m.a = (px * vy - qx * uy) / area;
            m.b = (py * vy - qy * uy) / area;
            m.c = (qx * ux - px * vx) / area;
            m.d = (qy * ux - py * vx) / area;
            if (std::fabs(m.a - 1.0) < kSnap && std::fabs(m.b) < kSnap && std::fabs(m.c) < kSnap && std::fabs(m.d - 1.0) < kSnap) {
                m = Matrix2D();
            }
            m.e = to[0].x - m.a * from[0].x - m.c * from[0].y;
            m.f = to[0].y - m.b * from[0].x - m.d * from[0].y;
            double reach = 0.0;
            for (const BLPoint& p : to) {
                reach = std::max({reach, std::fabs(p.x), std::fabs(p.y)});
            }
            const double tolerance = 0.01 + reach * 1e-5;
            for (std::size_t i = 0; i < from.size(); ++i) {
                const auto [x, y] = m.apply(from[i].x, from[i].y);
                if (std::fabs(x - to[i].x) > tolerance || std::fabs(y - to[i].y) > tolerance) {
                    return std::nullopt;
                }
            }
            return m;
        }

        // Whether the shapes [first, first + count) all have the same value of each fill.* and stroke.* attribute.
        bool oneLook(const jitnodes::Geometry& geometry, const std::vector<jitnodes::ShapeRange>& shapes, std::size_t first, std::size_t count) {
            for (const char* name : {"fill.r", "fill.g", "fill.b", "fill.a", "fill.evenOdd", "fill.intensity", "stroke.r", "stroke.g", "stroke.b", "stroke.a",
                                     "stroke.intensity", "stroke.width", "fill.paint", "stroke.paint"}) {
                const jitnodes::AttribArray* column = geometry.findAttrib(jitnodes::AttribClass::primitive, name);
                for (std::size_t s = first + 1; column != nullptr && s < first + count; ++s) {
                    if (column->at(shapes[s].first) != column->at(shapes[first].first)) {
                        return false;
                    }
                }
            }
            return true;
        }

        std::vector<std::string> charactersOf(const std::string& text) {
            std::vector<std::string> out;
            for (const char c : text) {
                if ((static_cast<unsigned char>(c) & 0xC0) != 0x80 || out.empty()) {
                    out.emplace_back();
                }
                out.back() += c;
            }
            return out;
        }

    }

    std::optional<LiveText> liveTextAt(jitnodes::Network& network, jitnodes::NodeId glyphs, const jitnodes::Geometry& geometry,
                                       const std::vector<jitnodes::ShapeRange>& shapes, std::size_t first) {
        LiveText live;
        live.text = network.inputOf(glyphs, 0);
        if (!network.hasNode(live.text) || network.node(live.text).typeName() != textNodeType) {
            return std::nullopt;
        }
        if (const jitnodes::GeometryHandle laid = network.cook(live.text); laid == nullptr || laid->detail(textattribs::cursorWidth, 0.0f) > 0.0f) {
            return std::nullopt;   // a <text> has no cursor
        }
        const std::string key = withoutPart(shapes[first].key);
        std::size_t end = first;
        std::vector<BLPoint> to;
        while (end < shapes.size() && withoutPart(shapes[end].key) == key) {
            for (std::uint32_t p = shapes[end].first; p < shapes[end].first + shapes[end].count; ++p) {
                const jitnodes::Primitive& contour = geometry.primitives()[p];
                for (std::uint32_t i = contour.start; i < contour.start + contour.count; ++i) {
                    to.emplace_back(geometry.x()[i], geometry.y()[i]);
                }
            }
            ++end;
        }
        live.shapes = end - first;
        const jitnodes::GeometryHandle outline = network.cook(glyphs);
        if (outline == nullptr || outline->pointCount() != to.size() || outline->shapes().size() != live.shapes ||
            !oneLook(geometry, shapes, first, live.shapes)) {
            return std::nullopt;
        }
        std::vector<BLPoint> from;
        for (std::size_t i = 0; i < outline->pointCount(); ++i) {
            from.emplace_back(outline->x()[i], outline->y()[i]);
        }
        const std::optional<Matrix2D> page = matrixBetween(from, to);
        if (!page || !page->invertible()) {
            return std::nullopt;
        }
        live.page = *page;
        return live;
    }

    std::string fontAttributes(const jitnodes::Node& text, int decimals, std::string& css) {
        const TextStyle style = textStyleOf(text);
        const int fine = std::max(decimals, 3);
        std::string out = " font-family=\"" + escapeXml(familyList(style.font)) + "\" font-size=\"" + formatNumber(style.size, fine) + "\"";
        const bool variable = textfonts::variable(style.font);
        const double weight = variable ? weightOf(style) : (style.bold ? kBoldWeight : 400.0);
        if (weight != 400.0) {
            out += " font-weight=\"" + formatNumber(weight, 0) + "\"";
        }
        if (style.italic) {
            out += " font-style=\"italic\"";
        }
        if (variable && style.fontWidth != 100.0) {
            out += " font-stretch=\"" + formatNumber(style.fontWidth, 2) + "%\"";
        }
        if (style.tracking != 0.0) {
            out += " letter-spacing=\"" + formatNumber(style.tracking / 1000.0 * style.size, fine) + "\"";
        }
        if (style.align > 0.0) {
            out += style.align < 1.0 ? " text-anchor=\"middle\"" : " text-anchor=\"end\"";
        }
        AxisValues axes = variable ? style.axes : AxisValues();
        if (variable && style.slant != 0.0) {
            axes.emplace_back("slnt", style.slant);
        }
        if (variable && style.opticalSize != 0.0) {
            axes.emplace_back("opsz", style.opticalSize);
        }
        std::string settings;
        for (const auto& [tag, value] : axes) {
            settings += (settings.empty() ? "'" : ", '") + tag + "' " + formatNumber(value, 3);
        }
        if (!settings.empty()) {
            css += "font-variation-settings:" + settings + ";";
        }
        if (!style.autoKern) {
            css += "font-kerning:none;";
        }
        return out;
    }

    std::string textContent(const jitnodes::Network& network, jitnodes::NodeId text, int decimals, const std::string& curveId, std::string& curve) {
        const jitnodes::Node& node = network.node(text);
        const TextStyle style = textStyleOf(node);
        const TextLayout layout = textLayoutOf(node);
        const KerningOverrides kerning = kerningFromText(node.getString("kerning"));
        const std::vector<std::string> characters = charactersOf(node.getString("text"));
        const int fine = std::max(decimals, 3);
        const std::optional<TextBend> bend = isPathKind(node) ? textpaths::bendOf(network, text, layout.ascent, network.time()) : std::nullopt;

        double before = 0.0;   // how far the path written starts before the curve
        if (bend) {
            // A renderer leaves out the letters past the ends of a path, so an open one goes on as far as the text does.
            double left = 0.0, right = 0.0;
            for (const LaidLine& line : layout.lines) {
                left = std::min(left, bend->start + line.left - style.size);
                right = std::max(right, bend->start + line.left + line.width + style.size);
            }
            BLPath whole;
            if (!bend->curve.closed()) {
                before = -left;
                whole.move_to(bend->curve.at(left).at);
                BLPath own;
                bend->curve.addTo(own, Matrix2D());
                for (std::size_t i = 0; i < own.size(); ++i) {
                    whole.line_to(own.vertex_data()[i]);
                }
                whole.line_to(bend->curve.at(std::max(right, bend->curve.length())).at);
            } else {
                bend->curve.addTo(whole, Matrix2D());
            }
            curve = pathText(whole, fine);
        }

        std::string out;
        const std::size_t shown = std::min(layout.shown, layout.lines.size());
        for (std::size_t i = 0; i < shown; ++i) {
            const LaidLine& line = layout.lines[i];
            const std::size_t end = std::min(style.area ? line.filled : line.end, characters.size());
            std::string content;
            for (std::size_t c = line.first; c < end; ++c) {
                content += characters[c] == "\r" ? std::string() : characters[c];
            }
            if (content.empty()) {
                continue;
            }
            std::string spacing;
            std::size_t last = line.first;
            for (const auto& [character, amount] : kerning) {
                last = character > line.first && character < end && amount != 0.0 ? std::max(last, character) : last;
            }
            for (std::size_t c = line.first; last > line.first && c <= last; ++c) {
                const double amount = c > line.first ? kerningAt(kerning, c) : 0.0;
                spacing += (c > line.first ? " " : "") + formatNumber(amount / 1000.0 * style.size, fine);
            }
            std::string attributes = spacing.empty() ? std::string() : " dx=\"" + spacing + "\"";
            const std::size_t spaces = std::size_t(std::count(content.begin(), content.end(), ' '));
            if (style.justify && line.wrapped && spaces > 0) {
                const double more = (line.width - advanceOf(content, style) + layout.tracking) / double(spaces);
                attributes += " word-spacing=\"" + formatNumber(more, fine) + "\"";
            }
            if (bend) {
                const double down = bend->drop + line.baseline;
                attributes += std::fabs(down) > 1e-6 ? " dy=\"" + formatNumber(down, fine) + "\"" : std::string();
                const std::string inner = attributes.empty() ? escapeXml(content) : "<tspan" + attributes + ">" + escapeXml(content) + "</tspan>";
                out += "<textPath href=\"#" + curveId + "\" xlink:href=\"#" + curveId + "\" startOffset=\"" + formatNumber(bend->start + before, fine) + "\">" +
                       inner + "</textPath>";
                continue;
            }
            const double x = double(node.getFloat("x")) + style.align * (style.area ? style.width : 0.0);
            const double y = double(node.getFloat("y")) + line.baseline;
            out += "<tspan x=\"" + formatNumber(x, decimals) + "\" y=\"" + formatNumber(y, decimals) + "\"" + attributes + ">" + escapeXml(content) + "</tspan>";
        }
        return out;
    }

}
