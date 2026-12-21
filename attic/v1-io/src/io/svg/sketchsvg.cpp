#include "curvy/io/svg/sketchsvg.h"

#include "curvy/imagedata.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace curvy {

    namespace {

        // ------------------------------------------------------------------ writing

        std::string num(double v) {
            if (std::fabs(v) < 1e-9) {
                return "0";
            }
            char buffer[48];
            std::snprintf(buffer, sizeof(buffer), "%.6g", v);
            return buffer;
        }

        std::string escape(const std::string& text) {
            std::string out;
            for (char c : text) {
                switch (c) {
                    case '&': out += "&amp;"; break;
                    case '<': out += "&lt;"; break;
                    case '>': out += "&gt;"; break;
                    case '"': out += "&quot;"; break;
                    case '\n': out += "&#10;"; break;   // a line break inside an attribute (the words of a text object)
                    default: out += c; break;
                }
            }
            return out;
        }

        const char* spaceName(ColorSpace space) {
            switch (space) {
                case ColorSpace::CMYK: return "cmyk";
                case ColorSpace::Gray: return "gray";
                case ColorSpace::HSB: return "hsb";
                default: return "rgb";
            }
        }

        std::size_t componentCount(ColorSpace space) {
            switch (space) {
                case ColorSpace::CMYK: return 4;
                case ColorSpace::Gray: return 1;
                default: return 3;
            }
        }

        // "cmyk 0.1 0.2 0.3 0.4" - the color in its own space.
        std::string nativeColor(const SketchColor& color) {
            std::string out = spaceName(color.space());
            for (std::size_t i = 0; i < componentCount(color.space()); ++i) {
                out += " " + num(color.component(i));
            }
            return out;
        }

        std::string pathData(const BLPath& path) {
            std::string d;
            const uint8_t* cmd = path.command_data();
            const BLPoint* v = path.vertex_data();
            std::size_t n = path.size();
            auto pt = [&](std::size_t i) { return num(v[i].x) + " " + num(v[i].y); };
            for (std::size_t i = 0; i < n; ++i) {
                switch (cmd[i]) {
                    case BL_PATH_CMD_MOVE: d += "M" + pt(i) + " "; break;
                    case BL_PATH_CMD_ON: d += "L" + pt(i) + " "; break;
                    case BL_PATH_CMD_QUAD:
                        if (i + 1 < n) { d += "Q" + pt(i) + " " + pt(i + 1) + " "; }
                        i += 1;
                        break;
                    case BL_PATH_CMD_CUBIC:
                        if (i + 2 < n) { d += "C" + pt(i) + " " + pt(i + 1) + " " + pt(i + 2) + " "; }
                        i += 2;
                        break;
                    case BL_PATH_CMD_CLOSE: d += "Z "; break;
                    default: break;
                }
            }
            if (!d.empty()) {
                d.pop_back();
            }
            return d;
        }

        void stopAttrs(std::ostringstream& out, const GradientStop& stop) {
            out << "<stop offset=\"" << num(stop.offset) << "\" stop-color=\"" << stop.color.toHex() << "\"";
            if (stop.color.alpha() < 1.0f) {
                out << " stop-opacity=\"" << num(stop.color.alpha()) << "\"";
            }
            if (stop.color.space() != ColorSpace::RGB) {
                out << " data-color=\"" << nativeColor(stop.color) << "\"";
            }
            out << "/>\n";
        }

        // Where an object's paints sit (SketchObject::paintToPage), written only when it is not the identity.
        std::string paintMatrixAttr(const SketchObject& object) {
            const BLMatrix2D& m = object.paintToPage();
            if (m.m00 == 1.0 && m.m01 == 0.0 && m.m10 == 0.0 && m.m11 == 1.0 && m.m20 == 0.0 && m.m21 == 0.0) {
                return std::string();
            }
            return " data-paint-matrix=\"" + num(m.m00) + " " + num(m.m01) + " " + num(m.m10) + " " + num(m.m11) + " " + num(m.m20) + " " + num(m.m21) + "\"";
        }

        // How a perspective warp bent the paints (SketchObject::paintWarp), written only when the object was warped.
        std::string paintWarpAttr(const SketchObject& object) {
            const PaintWarp& warp = object.paintWarp();
            if (warp.isIdentity()) {
                return std::string();
            }
            std::string text = " data-paint-warp=\"";
            for (int i = 0; i < 9; ++i) {
                text += (i > 0 ? " " : "") + num(warp.m[i]);
            }
            return text + "\"";
        }

        // The attribute(s) for one paint ("fill" or "stroke"); a gradient adds its element to `defs`.
        std::string paintAttrs(const char* name, const SketchPaint& paint, const BLBox& box, std::ostringstream& defs, int& gradientCount, const BLMatrix2D& toPage = BLMatrix2D::make_identity()) {
            std::string prefix = name;
            std::ostringstream out;
            if (paint.isNone()) {
                out << " " << prefix << "=\"none\"";
                return out.str();
            }
            double w = box.x1 - box.x0, h = box.y1 - box.y0;
            bool degenerate = w < 1e-6 && h < 1e-6;
            if (paint.isGradient() && !paint.gradient().stops.empty() && !degenerate) {
                const SketchGradient& g = paint.gradient();
                std::string id = "grad" + std::to_string(++gradientCount);
                const char* spread = g.spread == GradientSpread::Repeat ? "repeat" : (g.spread == GradientSpread::Reflect ? "reflect" : "pad");
                bool linear = paint.kind() == SketchPaint::Kind::Linear;
                BLPoint start, end;
                g.axisPoints(box, !linear, start, end);
                // data-axis: the explicit axis as box fractions, so reading it back keeps it tied to the object.
                std::string axis;
                if (g.hasAxis) {
                    axis = " data-axis=\"" + num(g.axisX1) + " " + num(g.axisY1) + " " + num(g.axisX2) + " " + num(g.axisY2) + "\"";
                }
                // The squash (radial aspect) and lean (skew) go out as a standard gradientTransform so other viewers
                // draw them too, plus our own numbers to read back exactly.
                // The axis lies in the object's turned frame, so a turned object also carries its rotation here.
                std::string shape;
                const bool shaped = g.hasAxis && (g.axisSkew != 0.0 || (!linear && g.axisAspect != 1.0));
                const bool placed = !(toPage.m00 == 1.0 && toPage.m01 == 0.0 && toPage.m10 == 0.0 && toPage.m11 == 1.0 && toPage.m20 == 0.0 && toPage.m21 == 0.0);
                if (shaped || placed) {
                    BLMatrix2D m = shaped ? g.axisMatrix(start, end, !linear) : BLMatrix2D::make_identity();
                    m.post_transform(toPage);
                    shape = " gradientTransform=\"matrix(" + num(m.m00) + " " + num(m.m01) + " " + num(m.m10) + " " + num(m.m11) + " " +
                        num(m.m20) + " " + num(m.m21) + ")\"";
                    if (shaped) {
                        shape += " data-aspect=\"" + num(g.axisAspect) + "\" data-skew=\"" + num(g.axisSkew) + "\"";
                    }
                }
                if (g.alongStroke) {
                    shape += " data-along-stroke=\"1\"";
                }
                if (linear) {
                    defs << "<linearGradient id=\"" << id << "\" gradientUnits=\"userSpaceOnUse\" x1=\"" << num(start.x)
                         << "\" y1=\"" << num(start.y) << "\" x2=\"" << num(end.x) << "\" y2=\"" << num(end.y)
                         << "\" spreadMethod=\"" << spread << "\" data-angle=\"" << num(g.angleDegrees) << "\"" << axis << shape << ">\n";
                } else {
                    defs << "<radialGradient id=\"" << id << "\" gradientUnits=\"userSpaceOnUse\" cx=\"" << num(start.x) << "\" cy=\"" << num(start.y)
                         << "\" fx=\"" << num(start.x) << "\" fy=\"" << num(start.y) << "\" r=\"" << num(std::hypot(end.x - start.x, end.y - start.y))
                         << "\" spreadMethod=\"" << spread << "\" data-angle=\"" << num(g.angleDegrees) << "\"" << axis << shape << ">\n";
                }
                for (const GradientStop& stop : g.stops) {
                    defs << "  ";
                    stopAttrs(defs, stop);
                }
                defs << (paint.kind() == SketchPaint::Kind::Linear ? "</linearGradient>\n" : "</radialGradient>\n");
                out << " " << prefix << "=\"url(#" << id << ")\"";
                return out.str();
            }
            if (paint.isPoints() && !paint.gradient().points.empty()) {
                // The first point's colour for other viewers; the points themselves as "x,y,radius,#rrggbb,alpha,native;...".
                out << " " << prefix << "=\"" << paint.color().toHex() << "\" data-" << prefix << "-points=\"";
                const std::vector<GradientPoint>& points = paint.gradient().points;
                for (std::size_t i = 0; i < points.size(); ++i) {
                    out << (i ? ";" : "") << num(points[i].x) << "," << num(points[i].y) << "," << num(points[i].radius) << ","
                        << points[i].color.toHex() << "," << num(points[i].color.alpha()) << "," << nativeColor(points[i].color);
                }
                out << "\"";
                return out.str();
            }
            if (paint.isPattern()) {
                // A flat grey for other viewers; the tile is in the pattern library (<defs>) and found again by its id.
                out << " " << prefix << "=\"#808080\" data-" << prefix << "-pattern=\"" << paint.patternId() << "," << num(paint.patternScale()) << "," << num(paint.patternAngle()) << "\"";
                return out.str();
            }
            const SketchColor& color = paint.color();
            out << " " << prefix << "=\"" << color.toHex() << "\"";
            if (color.alpha() < 1.0f) {
                out << " " << prefix << "-opacity=\"" << num(color.alpha()) << "\"";
            }
            if (color.space() != ColorSpace::RGB) {
                out << " data-" << prefix << "-color=\"" << nativeColor(color) << "\"";
            }
            return out.str();
        }

        // The ruler guides as the root's data-guides attribute: "v100 h50.5" (v = a vertical line at x, h = a horizontal one at y).
        std::string guideAttr(const SketchDocument& document) {
            if (document.guides().empty()) {
                return std::string();
            }
            std::string text = " data-guides=\"";
            for (std::size_t i = 0; i < document.guides().size(); ++i) {
                text += (i ? " " : "") + std::string(document.guides()[i].vertical ? "v" : "h") + num(document.guides()[i].position);
            }
            return text + "\"";
        }

        // The layer tree as the root's data-layers attribute: entries "id,parent,flags,name" separated by ';' (flags: h hidden, l locked,
        // c closed in the panel, - none; the name has every character but letters and digits written as %XX). Siblings are in stacking
        // order. A document with just the one untouched layer writes nothing.
        std::string encodeName(const std::string& name) {
            static const char* digits = "0123456789ABCDEF";
            std::string out;
            for (unsigned char c : name) {
                if (std::isalnum(c)) {
                    out += char(c);
                } else {
                    out += '%';
                    out += digits[c >> 4];
                    out += digits[c & 15];
                }
            }
            return out;
        }

        std::string layerAttr(const SketchDocument& document) {
            const std::vector<Layer>& layers = document.layers();
            if (layers.size() == 1 && layers[0].name == "Layer 1" && layers[0].visible && !layers[0].locked && layers[0].color == 0) {
                return std::string();
            }
            std::string text = " data-layers=\"";
            for (std::size_t i = 0; i < layers.size(); ++i) {
                const Layer& l = layers[i];
                std::string flags = std::string(l.visible ? "" : "h") + (l.locked ? "l" : "") + (l.expanded ? "" : "c");
                text += (i ? ";" : "") + std::to_string(l.id) + "," + std::to_string(l.parent) + "," + (flags.empty() ? "-" : flags) + "," + encodeName(l.name);
                if (l.color != 0) {
                    char hex[16];
                    std::snprintf(hex, sizeof(hex), ",%06X", unsigned(l.color));
                    text += hex;   // a layer colour of its own
                }
            }
            return text + "\"";
        }

        // The swatches as the root's data-swatches attribute ("#aabbcc #112233"); nothing is written while they are the defaults.
        std::string swatchAttr(const SketchDocument& document) {
            if (document.swatches() == defaultSwatches()) {
                return std::string();
            }
            std::string text = " data-swatches=\"";
            for (std::size_t i = 0; i < document.swatches().size(); ++i) {
                text += (i ? " " : "") + document.swatches()[i];
            }
            return text + "\"";
        }

        // The tool defaults as the root's data-tools attribute ("polygon=6 star=8"); nothing is written while the document keeps none.
        std::string toolsAttr(const SketchDocument& document) {
            const SketchDocument::ToolDefaults& tools = document.toolDefaults();
            if (tools.polygonSides <= 0 && tools.starPoints <= 0) {
                return std::string();
            }
            return " data-tools=\"polygon=" + std::to_string(tools.polygonSides) + " star=" + std::to_string(tools.starPoints) + "\"";
        }

        // The artboards as the root's data-artboards attribute: entries "name,x,y,width,height" separated by ';' (the name written with
        // encodeName), and data-active-artboard (an index). The root's viewBox is the box round all of them.
        std::string artboardAttr(const SketchDocument& document) {
            std::string text = " data-artboards=\"";
            for (std::size_t i = 0; i < document.artboards().size(); ++i) {
                const Artboard& b = document.artboards()[i];
                text += (i ? ";" : "") + encodeName(b.name) + "," + num(b.x) + "," + num(b.y) + "," + num(b.width) + "," + num(b.height);
            }
            return text + "\" data-active-artboard=\"" + std::to_string(document.activeArtboard()) + "\"";
        }

        const char* typeName(SketchObjectType type) {
            switch (type) {
                case SketchObjectType::Line: return "Line";
                case SketchObjectType::Rect: return "Rect";
                case SketchObjectType::RoundRect: return "RoundRect";
                case SketchObjectType::Ellipse: return "Ellipse";
                case SketchObjectType::Polygon: return "Polygon";
                case SketchObjectType::Polyline: return "Polyline";
                case SketchObjectType::Text: return "Text";
                case SketchObjectType::Symbol: return "Symbol";
                case SketchObjectType::Image: return "Image";
                default: return "Path";
            }
        }

        // Text objects: the words, font, size and placement matrix their outline was made from (other viewers just see the
        // outline path). Empty for every other kind of object.
        std::string textAttrs(const SketchObject& object) {
            if (object.isSymbol() && object.symbol()) {
                return " data-symbol=\"" + std::to_string(object.symbol()->id) + "\"";   // the artwork is in the symbol library (<defs>)
            }
            if (!object.isText()) {
                return std::string();
            }
            const BLMatrix2D& m = object.textMatrix();
            const TextStyle& style = object.textStyle();
            std::ostringstream out;
            if (style.bold) { out << " data-text-bold=\"true\""; }
            if (style.italic) { out << " data-text-italic=\"true\""; }
            if (style.align != TextStyle::Left) { out << " data-text-align=\"" << (style.align == TextStyle::Center ? "center" : "right") << "\""; }
            if (style.tracking != 0.0) { out << " data-text-tracking=\"" << num(style.tracking) << "\""; }
            if (style.leading != 1.0) { out << " data-text-leading=\"" << num(style.leading) << "\""; }
            if (object.textWarp().active()) {   // text on a path / between two paths: the paths, in the text's own space
                const TextWarp& warp = object.textWarp();
                out << " data-text-warp=\"" << (warp.kind == TextWarp::Kind::OnPath ? "path" : "between") << ";" << num(warp.start) << ";" << (warp.flip ? "flip" : "-")
                    << "\" data-warp-a=\"" << pathData(warp.first) << "\"";
                if (warp.kind == TextWarp::Kind::Between) {
                    out << " data-warp-b=\"" << pathData(warp.second) << "\"";
                }
            }
            out << " data-text=\"" << escape(object.text()) << "\" data-font-name=\"" << escape(object.fontName()) << "\" data-font-size=\""
                << num(object.fontSize()) << "\" data-text-matrix=\"" << num(m.m00) << " " << num(m.m01) << " " << num(m.m10) << " "
                << num(m.m11) << " " << num(m.m20) << " " << num(m.m21) << "\"";
            return out.str();
        }

    }

    namespace {
        // stroke-width / cap / join / dashes / width profile / miter limit attributes of a stroke (nothing for a none paint).
        std::string strokeAttrs(const SketchPaint& paint, double width, const StrokeOptions& options) {
            std::ostringstream out;
            if (paint.isNone()) {
                return std::string();
            }
            out << " stroke-width=\"" << num(width) << "\"";
                            if (options.cap != StrokeCap::Butt) {
                out << " stroke-linecap=\"" << (options.cap == StrokeCap::Round ? "round" : "square") << "\"";
            }
            if (options.join != StrokeJoin::Miter) {
                out << " stroke-linejoin=\"" << (options.join == StrokeJoin::Round ? "round" : "bevel") << "\"";
            }
            if (!options.dashes.empty()) {
                out << " stroke-dasharray=\"";
                for (size_t i = 0; i < options.dashes.size(); ++i) {
                    out << (i > 0 ? " " : "") << num(options.dashes[i]);
                }
                out << "\"";
            }
            if (!options.widths.empty()) {  // other viewers ignore this and show the plain stroke
                out << " data-width-profile=\"";
                for (std::size_t i = 0; i < options.widths.size(); ++i) {
                    out << (i > 0 ? ";" : "") << num(options.widths[i].t) << " " << num(options.widths[i].left) << " " << num(options.widths[i].right);
                }
                out << "\"";
            }
            if (options.brush) {  // other viewers ignore this and show the plain stroke
                out << " data-brush=\"" << options.brush->id << "\"";
            }
            if (options.align != StrokeAlign::Center) {  // other viewers show it centred
                out << " data-stroke-align=\"" << (options.align == StrokeAlign::Inside ? "inside" : "outside") << "\"";
            }
            if (options.arrowStart != ArrowStyle::None || options.arrowEnd != ArrowStyle::None) {
                out << " data-arrows=\"" << unsigned(options.arrowStart) << " " << unsigned(options.arrowEnd) << " " << num(options.arrowScale) << "\"";
            }
            if (options.miterLimit != 4.0) {  // 4 is SVG's default
                out << " stroke-miterlimit=\"" << num(options.miterLimit) << "\"";
            }
            return out.str();
        }

    }

    namespace {
    // One object as SVG: a plain <path>, or - for several fills / strokes, per-item opacity / blend / visibility or effects - a
    // <g data-sketch="appearance"> with one path per item. `idText` is its id attribute.
    void writeObject(const SketchObject& object, const std::string& idText, std::ostringstream& body, std::ostringstream& defs, int& gradientCount, bool withLayers = false,
        const std::string& scope = std::string()) {
        if (object.isImage() && object.image()) {
            // A real <image>, so that other viewers show the picture; its quadrilateral is the matrix that places the pixels.
            const BLMatrix2D m = object.imageMatrix();
            body << "<image id=\"" << idText << "\" x=\"0\" y=\"0\" width=\"" << object.image()->width << "\" height=\"" << object.image()->height
                 << "\" transform=\"matrix(" << num(m.m00) << " " << num(m.m01) << " " << num(m.m10) << " " << num(m.m11) << " " << num(m.m20) << " " << num(m.m21)
                 << ")\" preserveAspectRatio=\"none\" data-type=\"Image\"";
            if (!object.name().empty()) {
                body << " data-name=\"" << escape(object.name()) << "\"";
            }
            if (object.opacity() < 1.0) {
                body << " opacity=\"" << num(object.opacity()) << "\"";
            }
            if (object.blendMode() != BlendMode::Normal) {
                body << " style=\"mix-blend-mode:" << blendModeCss(object.blendMode()) << "\"";
            }
            if (!object.ownVisible()) {
                body << " display=\"none\"";
            }
            if (object.ownLocked()) {
                body << " data-locked=\"true\"";
            }
            if (withLayers) {
                body << " data-layer=\"" << object.layer() << "\"";
            }
            body << " href=\"" << imageDataUri(*object.image()) << "\"/>\n";
            return;
        }
        BLBox box = object.paintFrameBounds();
            {
                const std::vector<AppearanceItem>& items = object.appearance();
                bool plain = items.size() == 2 && items[0].kind == AppearanceKind::Fill && items[1].kind == AppearanceKind::Stroke;
                for (const AppearanceItem& item : items) {
                    plain = plain && item.visible && item.opacity == 1.0 && item.blendMode == BlendMode::Normal;
                }
                if (!plain) {
                    // Several fills/strokes (or per-item opacity/blend/visibility): the object is a <g> with one path per item.
                    body << "<g data-sketch=\"appearance\" id=\"" << idText << "\" data-type=\"" << typeName(object.type()) << "\"" << textAttrs(object);
                    if (!object.name().empty()) {
                        body << " data-name=\"" << escape(object.name()) << "\"";
                    }
                    if (object.graphNode() != 0) {
                        body << " data-graph-node=\"" << object.graphNode() << "\"";
                        if (!scope.empty()) {
                            body << " data-graph-scope=\"" << scope << "\"";
                        }
                    }
                    if (object.frameAngle() != 0.0) {
                        body << " data-frame-angle=\"" << num(object.frameAngle()) << "\"";
                    }
                    body << paintMatrixAttr(object) << paintWarpAttr(object);
                    if (object.opacity() < 1.0) {
                        body << " opacity=\"" << num(object.opacity()) << "\"";
                    }
                    if (object.blendMode() != BlendMode::Normal) {
                        body << " style=\"mix-blend-mode:" << blendModeCss(object.blendMode()) << "\"";
                    }
                    if (!object.ownVisible()) {
                        body << " display=\"none\"";
                    }
                    if (object.ownLocked()) {
                        body << " data-locked=\"true\"";
                    }
                    if (withLayers) {
                        body << " data-layer=\"" << object.layer() << "\"";
                    }
                    body << ">\n";
                    for (const AppearanceItem& item : items) {
                        bool stroke = item.kind == AppearanceKind::Stroke;
                        if (item.kind == AppearanceKind::Effect) {
                            // Other viewers draw nothing for it; the reader restores it from these attributes.
                            static const char* kCodes[] = {"drop-shadow", "outer-glow", "gaussian-blur", "round-corners", "inner-shadow", "offset-path", "roughen"};
                            body << "<path d=\"M0 0\" data-item=\"effect\" data-effect=\"" << kCodes[std::size_t(item.effect)] << "\" data-softness=\""
                                 << num(item.softness) << "\" data-dx=\"" << num(item.offsetX) << "\" data-dy=\"" << num(item.offsetY)
                                 << "\" data-radius=\"" << num(item.radius) << "\" stroke=\"none\""
                                 << paintAttrs("fill", SketchPaint::solid(item.color), box, defs, gradientCount, object.paintToPage());
                            if (item.opacity < 1.0) {
                                body << " opacity=\"" << num(item.opacity) << "\"";
                            }
                            if (item.blendMode != BlendMode::Normal) {
                                body << " style=\"mix-blend-mode:" << blendModeCss(item.blendMode) << "\"";
                            }
                            if (!item.visible) {
                                body << " display=\"none\"";
                            }
                            body << "/>\n";
                            continue;
                        }
                        body << "<path d=\"" << pathData(object.geometry()) << "\" data-item=\"" << (stroke ? "stroke" : "fill") << "\"";
                        if (stroke) {
                            body << " fill=\"none\"" << paintAttrs("stroke", item.paint, box, defs, gradientCount, object.paintToPage())
                                 << strokeAttrs(item.paint, item.strokeWidth, item.strokeOptions);
                        } else {
                            body << paintAttrs("fill", object.isClosed() ? item.paint : SketchPaint::none(), box, defs, gradientCount, object.paintToPage()) << " stroke=\"none\"";
                            if (item.evenOdd) {
                                body << " fill-rule=\"evenodd\"";
                            }
                        }
                        if (item.opacity < 1.0) {
                            body << " opacity=\"" << num(item.opacity) << "\"";
                        }
                        if (item.blendMode != BlendMode::Normal) {
                            body << " style=\"mix-blend-mode:" << blendModeCss(item.blendMode) << "\"";
                        }
                        if (!item.visible) {
                            body << " display=\"none\"";
                        }
                        body << "/>\n";
                    }
                    body << "</g>\n";
                    return;
                }
            }
            body << "<path id=\"" << idText << "\" d=\"" << pathData(object.geometry()) << "\" data-type=\"" << typeName(object.type()) << "\"" << textAttrs(object);
            if (!object.name().empty()) {
                body << " data-name=\"" << escape(object.name()) << "\"";
            }
            if (object.graphNode() != 0) {
                body << " data-graph-node=\"" << object.graphNode() << "\"";
                if (!scope.empty()) {
                    body << " data-graph-scope=\"" << scope << "\"";
                }
            }
            if (object.frameAngle() != 0.0) {
                body << " data-frame-angle=\"" << num(object.frameAngle()) << "\"";
            }
            body << paintMatrixAttr(object) << paintWarpAttr(object);
            SketchPaint fill = object.isClosed() ? object.fill() : SketchPaint::none();
            body << paintAttrs("fill", fill, box, defs, gradientCount, object.paintToPage());
            if (object.fillEvenOdd()) {
                body << " fill-rule=\"evenodd\"";
            }
            body << paintAttrs("stroke", object.stroke(), box, defs, gradientCount, object.paintToPage());
            body << strokeAttrs(object.stroke(), object.strokeWidth(), object.strokeOptions());
            if (object.opacity() < 1.0) {
                body << " opacity=\"" << num(object.opacity()) << "\"";
            }
            if (object.blendMode() != BlendMode::Normal) {
                body << " style=\"mix-blend-mode:" << blendModeCss(object.blendMode()) << "\"";
            }
            if (!object.ownVisible()) {
                body << " display=\"none\"";
            }
            if (object.ownLocked()) {
                body << " data-locked=\"true\"";
            }
            if (withLayers) {
                body << " data-layer=\"" << object.layer() << "\"";
            }
            body << "/>\n";
    }

    }

    // ---------------------------------------------------------------------- public

    std::string svgFromDocument(const SketchDocument& document, TaskProgress* progress) {
        std::ostringstream defs;
        std::ostringstream body;
        int gradientCount = 0;
        std::vector<std::size_t> openGroups;  // <g> elements currently open (group ids)
        for (std::size_t i = 0; i < document.objectCount(); ++i) {
            if (progress != nullptr) {
                if (progress->cancelled()) {
                    return std::string();
                }
                progress->set(float(i) / float(document.objectCount()));
            }
            const SketchObject& object = document.object(i);
            BLBox box = object.geometryBounds();
            {
                const std::vector<std::size_t>& groups = object.groups();
                std::size_t common = 0;
                while (common < openGroups.size() && common < groups.size() && openGroups[common] == groups[common]) {
                    ++common;
                }
                for (std::size_t k = openGroups.size(); k > common; --k) {
                    body << "</g>\n";
                }
                openGroups.resize(common);
                for (std::size_t k = common; k < groups.size(); ++k) {
                    GroupProps props = document.groupProps(groups[k]);
                    body << "<g";
                    if (props.clip) {
                        body << " data-clip=\"true\"";
                    }
                    if (props.opacity < 1.0) {
                        body << " opacity=\"" << num(props.opacity) << "\"";
                    }
                    if (props.blendMode != BlendMode::Normal) {
                        body << " style=\"mix-blend-mode:" << blendModeCss(props.blendMode) << "\"";
                    }
                    body << ">\n";
                    openGroups.push_back(groups[k]);
                }
            }
            writeObject(object, "obj" + std::to_string(object.id()), body, defs, gradientCount, document.layers().size() > 1, document.scopeText(object.graphScope()));
        }
        for (std::size_t k = openGroups.size(); k > 0; --k) {
            body << "</g>\n";
        }
        // Graphic styles: hidden, each one a 100 x 100 rectangle wearing the style, so the ordinary object reader / writer
        // carries the whole appearance. The group is written even when empty, so "no styles" survives a round trip.
        body << "<g data-sketch=\"graphic-styles\" display=\"none\">\n";
        for (std::size_t i = 0; i < document.graphicStyles().size(); ++i) {
            const GraphicStyle& style = document.graphicStyles()[i];
            std::unique_ptr<SketchObject> carrier(SketchObject::makeRect(0, 0, 100, 100));
            carrier->setAppearance(style.items);
            carrier->setOpacity(style.opacity);
            carrier->setBlendMode(style.blendMode);
            carrier->setName(style.name);
            writeObject(*carrier, "style" + std::to_string(i + 1), body, defs, gradientCount);
        }
        body << "</g>\n";

        std::ostringstream out;
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
        const BLBox all = document.artboardsBounds();
        out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << num(all.x1 - all.x0) << "pt\" height=\"" << num(all.y1 - all.y0)
            << "pt\" viewBox=\"" << num(all.x0) << " " << num(all.y0) << " " << num(all.x1 - all.x0) << " " << num(all.y1 - all.y0) << "\" data-ppi=\"" << num(document.ppi())
            << "\" data-color-mode=\"" << (document.colorMode() == ColorSpace::CMYK ? "cmyk" : "rgb")
            << "\" data-page-background=\"" << (document.pageBackground() ? nativeColor(*document.pageBackground()) : std::string("none")) << "\"" << artboardAttr(document) << guideAttr(document) << layerAttr(document) << swatchAttr(document) << toolsAttr(document) << ">\n";
        std::string defsText = defs.str();
        // The symbol library: each definition's artwork as a nested <svg> of its own (written by this same function).
        for (const std::shared_ptr<const SymbolDef>& def : document.symbols()) {
            if (!def->content) {
                continue;
            }
            std::string inner = svgFromDocument(*def->content);
            std::size_t at = inner.find("<svg ");
            if (at == std::string::npos) {
                continue;
            }
            defsText += "<svg data-sketch-symbol=\"" + std::to_string(def->id) + "\" data-name=\"" + escape(def->name) + "\" data-box=\"" + num(def->box.x0) + " " +
                num(def->box.y0) + " " + num(def->box.x1) + " " + num(def->box.y1) + "\" " + inner.substr(at + 5);
        }
        for (const std::shared_ptr<const SymbolDef>& def : document.patterns()) {
            if (!def->content) {
                continue;
            }
            std::string inner = svgFromDocument(*def->content);
            std::size_t at = inner.find("<svg ");
            if (at == std::string::npos) {
                continue;
            }
            defsText += "<svg data-sketch-pattern=\"" + std::to_string(def->id) + "\" data-name=\"" + escape(def->name) + "\" data-box=\"" + num(def->box.x0) + " " +
                num(def->box.y0) + " " + num(def->box.x1) + " " + num(def->box.y1) + "\" " + inner.substr(at + 5);
        }
        // The brush library: the numbers on the element, the artwork of an art or scatter brush as its own nested content.
        for (const std::shared_ptr<const BrushDef>& def : document.brushes()) {
            std::string numbers;
            for (double value : def->params()) {
                numbers += (numbers.empty() ? "" : ",") + num(value);
            }
            defsText += "<svg data-sketch-brush=\"" + std::to_string(def->id) + "\" data-name=\"" + escape(def->name) + "\" data-brush-kind=\"" +
                std::to_string(int(def->kind)) + "\" data-brush-params=\"" + numbers + "\"";
            std::string inner = def->art && def->art->content ? svgFromDocument(*def->art->content) : std::string();
            std::size_t at = inner.find("<svg ");
            if (def->hasArt() && at != std::string::npos) {
                defsText += " data-box=\"" + num(def->art->box.x0) + " " + num(def->art->box.y0) + " " + num(def->art->box.x1) + " " + num(def->art->box.y1) + "\" " + inner.substr(at + 5);
            } else {
                defsText += "></svg>\n";
            }
        }
        if (!defsText.empty()) {
            out << "<defs>\n" << defsText << "</defs>\n";
        }
        if (!document.network().nodeIds().empty()) {
            out << "<metadata><jitnodes:graph xmlns:jitnodes=\"urn:curvy:jitnodes\" data=\"" << escape(document.graphToText()) << "\"/></metadata>\n";
        }
        if (document.pageBackground()) {
            // A real rectangle per artboard so other viewers show the page color; the reader recognizes them by their ids and skips them.
            for (std::size_t i = 0; i < document.artboards().size(); ++i) {
                const Artboard& board = document.artboards()[i];
                std::ostringstream unused;
                int none = 0;
                out << "<rect id=\"pageBackground" << (i ? std::to_string(i + 1) : std::string()) << "\" x=\"" << num(board.x) << "\" y=\"" << num(board.y)
                    << "\" width=\"" << num(board.width) << "\" height=\"" << num(board.height) << "\""
                    << paintAttrs("fill", SketchPaint::solid(*document.pageBackground()), BLBox(0, 0, 0, 0), unused, none) << "/>\n";
            }
        }
        out << body.str();
        out << "</svg>\n";
        return out.str();
    }

}
