#include "curvy/document/textnode.h"

#include "curvy/document/textanimator.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textpath.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace curvy {

    TextStyle textStyleOf(const jitnodes::Node& node) {
        TextStyle style;
        style.font = node.getString("font");
        style.bold = node.getFloat("bold") >= 0.5f;
        style.italic = node.getFloat("italic") >= 0.5f;
        style.size = std::max(0.0, double(node.getFloat("size")));
        style.tracking = double(node.getFloat("tracking"));
        style.leading = double(node.getFloat("leading"));
        style.baseline = double(node.getFloat("baseline"));
        const double align = std::clamp(std::round(double(node.getFloat("align"))), 0.0, 3.0);
        style.justify = align == 3.0;
        style.align = style.justify ? 0.0 : align * 0.5;
        style.autoKern = node.getFloat("autoKern") >= 0.5f;
        style.area = std::round(node.getFloat("kind")) == kAreaKind;
        style.width = std::max(0.0, double(node.getFloat("width")));
        style.height = std::max(0.0, double(node.getFloat("height")));
        style.weight = double(node.getFloat("weight"));
        style.fontWidth = double(node.getFloat("fontWidth"));
        style.slant = double(node.getFloat("slant"));
        style.opticalSize = double(node.getFloat("opticalSize"));
        style.axes = axisValuesFromText(node.getString("axes"));
        return style;
    }

    bool isPathKind(const jitnodes::Node& node) {
        return std::round(node.getFloat("kind")) == kPathKind;
    }

    TextLayout textLayoutOf(const jitnodes::Node& node) {
        return layoutText(node.getString("text"), textStyleOf(node), kerningFromText(node.getString("kerning")));
    }

    namespace {

        // The glyphs of the lines that show; those of an area text's lines that do not fit come after them.
        std::size_t shownGlyphs(const TextLayout& layout) {
            const auto hidden = std::find_if(layout.glyphs.begin(), layout.glyphs.end(), [&layout](const LaidGlyph& g) { return g.line >= layout.shown; });
            return std::size_t(hidden - layout.glyphs.begin());
        }

        TextUnits unitsToReveal(const TextLayout& layout, float by) {
            const std::size_t LaidGlyph::* const index = by == kRevealWords ? &LaidGlyph::word : by == kRevealLines ? &LaidGlyph::line : &LaidGlyph::character;
            return textUnits(shownGlyphs(layout), TextUnit::Characters, [&](std::size_t i) { return layout.glyphs[i].*index; }, nullptr);
        }

    }

    std::size_t revealCount(const jitnodes::Node& node, float revealBy) {
        return unitsToReveal(textLayoutOf(node), revealBy).count;
    }

    TextNode::TextNode() : Node(textNodeType, 0) {
        const TextStyle defaults;
        declareString("text", "Text");
        declareString("font", textfonts::substitute());
        declareString("kerning", "");
        declareString("axes", "");
        for (const char* place : {"x", "y"}) {
            declareFloat(place, 0.0f);
            tagParam(place, "quantity:length");
        }
        declareFloat("size", float(defaults.size));
        tagParam("size", "quantity:length");
        tagParam("size", "min:0");
        for (const char* flag : {"bold", "italic"}) {
            declareFloat(flag, 0.0f);
            tagParam(flag, "choices:Off,On");
        }
        declareFloat("weight", float(defaults.weight));
        tagParam("weight", "unit:1");
        declareFloat("fontWidth", float(defaults.fontWidth));
        tagParam("fontWidth", "unit:1");
        declareFloat("slant", float(defaults.slant));
        tagParam("slant", "unit:0.1");
        declareFloat("opticalSize", float(defaults.opticalSize));
        tagParam("opticalSize", "min:0");
        tagParam("opticalSize", "quantity:length");
        declareFloat("tracking", float(defaults.tracking));
        tagParam("tracking", "unit:1");
        declareFloat("leading", float(defaults.leading));
        tagParam("leading", "unit:0.01");
        declareFloat("baseline", 0.0f);
        tagParam("baseline", "quantity:length");
        declareFloat("align", 0.0f);
        tagParam("align", "choices:Left,Centre,Right,Justify");
        declareFloat("autoKern", 1.0f);
        tagParam("autoKern", "choices:Off,Metrics");
        declareFloat("kind", 0.0f);
        tagParam("kind", "choices:Point,Area,Path");
        declareFloat("width", 200.0f);
        declareFloat("height", 100.0f);
        for (const char* side : {"width", "height"}) {
            tagParam(side, "quantity:length");
            tagParam(side, "min:0");
        }
        declareNodePath("path");
        declareFloat("pathOffset", 0.0f);
        tagParam("pathOffset", "unit:0.1");
        declareFloat("side", 0.0f);
        tagParam("side", "choices:Above,Below");
        declareFloat("reverse", 0.0f);
        tagParam("reverse", "choices:Off,On");
        declareFloat("revealBy", kRevealAll);
        tagParam("revealBy", "choices:Everything,Characters,Words,Lines");
        declareFloat("reveal", 0.0f);
        tagParam("reveal", "unit:0.1");
        tagParam("reveal", "min:0");
        declareFloat("cursor", 0.0f);
        tagParam("cursor", "choices:Off,On");
        declareFloat("cursorBlink", 12.0f);
        tagParam("cursorBlink", "unit:1");
        tagParam("cursorBlink", "min:0");
    }

    bool TextNode::dependsOnPlayhead() const {
        return getFloat("cursor") >= 0.5f && getFloat("cursorBlink") >= 1.0f;
    }

    void TextNode::reveal(jitnodes::Geometry& geometry, const TextLayout& layout, const jitnodes::CookContext& context) const {
        const float by = std::clamp(std::round(getFloat("revealBy")), kRevealAll, kRevealLines);
        const bool cursor = getFloat("cursor") >= 0.5f;
        if ((by == kRevealAll && !cursor) || geometry.pointCount() == 0) {
            return;
        }
        const TextUnits units = unitsToReveal(layout, by);
        const double shown = by == kRevealAll ? double(units.count) : std::max(0.0, double(getFloat("reveal")));
        if (shown < double(units.count)) {
            float* opacity = geometry.pointAttrib(textattribs::opacity).data();
            for (std::size_t i = 0; i < units.of.size(); ++i) {
                opacity[i] = float(std::clamp(shown - double(units.of[i]), 0.0, 1.0));
            }
        }
        const double blink = std::floor(double(getFloat("cursorBlink")));
        if (!cursor || (blink >= 1.0 && std::fmod(std::floor(cookFrame(context) / blink), 2.0) != 0.0)) {
            return;
        }
        // After the last character that shows at all, or before the first.
        std::optional<std::size_t> last;
        std::size_t first = 0;
        for (std::size_t i = 0; i < units.of.size(); ++i) {
            first = layout.glyphs[i].character < layout.glyphs[first].character ? i : first;
            if (double(units.of[i]) < shown && (!last || layout.glyphs[i].character >= layout.glyphs[*last].character)) {
                last = i;
            }
        }
        const std::size_t point = last.value_or(first);
        const LaidGlyph& glyph = layout.glyphs[point];
        bool leftwards = false;
        const TextCarets carets(layout);
        for (const TextCarets::Letter& letter : carets.letters()) {
            if (letter.first <= glyph.character && glyph.character < letter.end) {
                const double before = carets.caretAt(letter.first).x0;
                leftwards = std::fabs(before - letter.box.x1) < std::fabs(before - letter.box.x0);
            }
        }
        geometry.setDetail(textattribs::cursorPoint, float(point));
        geometry.setDetail(textattribs::cursorSide, last.has_value() != leftwards ? 1.0f : 0.0f);
        geometry.setDetail(textattribs::cursorWidth, getFloat("size") * 0.06f);
        geometry.setDetail(textattribs::cursorTop, float(-layout.ascent));
        geometry.setDetail(textattribs::cursorBottom, float(layout.descent));
    }

    namespace {

        // Puts the glyphs on the curve, each straight, by the middle of its advance; a mark goes with the letter before it.
        void bend(jitnodes::Geometry& geometry, const TextLayout& layout, std::size_t count, const TextBend& bend) {
            float* x = geometry.x();
            float* y = geometry.y();
            float* turn = geometry.pointAttrib(textattribs::turn).data();
            float* placed = geometry.pointAttrib(textattribs::kernPlaced).data();
            float* run = geometry.pointAttrib(textattribs::curveAt).data();
            for (std::size_t start = 0, end = 0; start < count; start = end) {
                const std::size_t line = layout.glyphs[start].line;
                double total = 0.0;
                for (end = start; end < count && layout.glyphs[end].line == line; ++end) {
                    total += end > start ? layout.glyphs[end].kern / 1000.0 * layout.glyphs[end].size : 0.0;
                }
                double moved = -layout.align * total, middle = 0.0;
                for (std::size_t i = start; i < end; ++i) {
                    const LaidGlyph& glyph = layout.glyphs[i];
                    moved += i > start ? glyph.kern / 1000.0 * glyph.size : 0.0;
                    const double left = glyph.x + moved;
                    if (i == start || glyph.advance != 0.0) {
                        middle = left + glyph.advance * 0.5;
                    }
                    const MeasuredCurve::Place place = bend.curve.at(bend.start + middle);
                    const double across = glyph.y + bend.drop;
                    x[i] = float(place.at.x + place.along.x * (left - middle) - place.along.y * across);
                    y[i] = float(place.at.y + place.along.y * (left - middle) + place.along.x * across);
                    turn[i] = float(std::atan2(place.along.y, place.along.x) * 180.0 / 3.14159265358979323846);
                    placed[i] = float(glyph.kern);
                    run[i] = float(bend.start + middle);
                }
            }
        }

    }

    jitnodes::GeometryHandle TextNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>&) {
        const TextLayout layout = textLayoutOf(*this);
        auto geometry = std::make_shared<jitnodes::Geometry>();
        const std::size_t count = shownGlyphs(layout);
        geometry->resizePoints(count);
        const float left = getFloat("x"), top = getFloat("y");
        const auto column = [&](const char* name, auto value) {
            float* values = geometry->pointAttrib(name).data();
            for (std::size_t i = 0; i < count; ++i) {
                values[i] = float(value(layout.glyphs[i]));
            }
        };
        column("x", [left](const LaidGlyph& g) { return double(left) + g.x; });
        column("y", [top](const LaidGlyph& g) { return double(top) + g.y; });
        column(textattribs::glyph, [](const LaidGlyph& g) { return g.id; });
        column(textattribs::size, [](const LaidGlyph& g) { return g.size; });
        column(textattribs::advance, [](const LaidGlyph& g) { return g.advance; });
        column(textattribs::character, [](const LaidGlyph& g) { return g.character; });
        column(textattribs::word, [](const LaidGlyph& g) { return g.word; });
        column(textattribs::line, [](const LaidGlyph& g) { return g.line; });
        column(textattribs::kern, [](const LaidGlyph& g) { return g.kern; });
        column(textattribs::shift, [](const LaidGlyph&) { return 0.0; });
        column(textattribs::rotate, [](const LaidGlyph&) { return 0.0; });
        column(textattribs::scale, [](const LaidGlyph&) { return 1.0; });
        column(textattribs::opacity, [](const LaidGlyph&) { return 1.0; });
        jitnodes::AttribArray& fonts = geometry->attrib(jitnodes::AttribClass::point, textattribs::font, jitnodes::AttribType::string);
        std::vector<std::int32_t> ids;
        for (const std::string& face : layout.faces) {
            ids.push_back(fonts.intern(face));
        }
        std::int32_t* names = fonts.ints().data();
        for (std::size_t i = 0; i < count; ++i) {
            names[i] = ids[layout.glyphs[i].face];
        }
        geometry->setDetail(textattribs::align, float(layout.align));
        if (context.network != nullptr && isPathKind(*this)) {
            if (const std::optional<TextBend> curve = textpaths::bendOf(*context.network, context.node, layout.ascent, context.time)) {
                bend(*geometry, layout, count, *curve);
            }
        }
        reveal(*geometry, layout, context);
        return geometry;
    }

    GlyphsNode::GlyphsNode() : Node(glyphsNodeType, 1) {}

    jitnodes::GeometryHandle GlyphsNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) {
        auto made = std::make_shared<jitnodes::Geometry>();
        const jitnodes::GeometryHandle& input = inputs.front();
        const jitnodes::AttribArray* fonts = input != nullptr ? input->findAttrib(jitnodes::AttribClass::point, textattribs::font) : nullptr;
        if (fonts == nullptr || fonts->type() != jitnodes::AttribType::string || !input->hasPointAttrib("x") || !input->hasPointAttrib(textattribs::glyph)) {
            return made;   // no text
        }
        const std::size_t count = input->pointCount();
        const auto reader = [&input](const char* name, float fallback) {
            const jitnodes::AttribArray* found = input->findAttrib(jitnodes::AttribClass::point, name);
            return [found, fallback](std::size_t i) { return double(found != nullptr ? found->at(i) : fallback); };
        };
        const auto x = reader("x", 0.0f), y = reader("y", 0.0f), glyph = reader(textattribs::glyph, 0.0f), size = reader(textattribs::size, 0.0f);
        const auto advance = reader(textattribs::advance, 0.0f), line = reader(textattribs::line, 0.0f), kern = reader(textattribs::kern, 0.0f);
        const auto shift = reader(textattribs::shift, 0.0f), rotate = reader(textattribs::rotate, 0.0f), scale = reader(textattribs::scale, 1.0f);
        const auto opacity = reader(textattribs::opacity, 1.0f), turn = reader(textattribs::turn, 0.0f), placed = reader(textattribs::kernPlaced, 0.0f);

        // Kerning moves the rest of its line, and a centred or right-aligned line is put back in place.
        const double align = double(input->detail(textattribs::align, 0.0f));
        std::vector<double> moved(count, 0.0);
        for (std::size_t start = 0, end = 0; start < count; start = end) {
            double total = 0.0;
            for (end = start; end < count && line(end) == line(start); ++end) {
                total += end > start ? (kern(end) - placed(end)) / 1000.0 * size(end) : 0.0;
                moved[end] = total;
            }
            for (std::size_t i = start; i < end; ++i) {
                moved[i] -= align * total;
            }
        }

        std::vector<std::shared_ptr<const GlyphOutline>> outlines(count);
        std::size_t points = 0;
        for (std::size_t i = 0; i < count; ++i) {
            outlines[i] = textfonts::outline(fonts->stringAt(i), std::uint32_t(std::max(0.0, std::round(glyph(i)))));
            points += outlines[i]->points.size();
        }
        // From a glyph's own space (size 1, its origin at 0, 0) to where it is drawn.
        const auto placeOf = [&](std::size_t i) {
            constexpr double radians = 3.14159265358979323846 / 180.0;
            const double along = std::cos(turn(i) * radians), down = std::sin(turn(i) * radians);   // the way the baseline runs
            const double angle = (turn(i) + rotate(i)) * radians;
            const double cosine = std::cos(angle), sine = std::sin(angle);
            const double em = size(i), grow = scale(i), middle = advance(i) * 0.5;
            const double run = moved[i] + middle;
            const double left = x(i) + run * along + shift(i) * down, base = y(i) + run * down - shift(i) * along;
            return [=](const BLPoint& p) {
                const double px = (p.x * em - middle) * grow, py = p.y * em * grow;
                return BLPoint(left + px * cosine - py * sine, base + px * sine + py * cosine);
            };
        };
        if (boxes_) {
            for (std::size_t start = 0, end = 0; start < count; start = end) {
                std::optional<std::size_t> first;   // whose key the box has
                BLBox around(1e300, 1e300, -1e300, -1e300);
                for (end = start; end < count && line(end) == line(start); ++end) {
                    if (outlines[end]->points.empty()) {
                        continue;
                    }
                    first = first.value_or(end);
                    const auto place = placeOf(end);
                    const BLBox& box = outlines[end]->box;
                    for (const BLPoint& corner : {BLPoint(box.x0, box.y0), BLPoint(box.x1, box.y0), BLPoint(box.x1, box.y1), BLPoint(box.x0, box.y1)}) {
                        const BLPoint p = place(corner);
                        around = BLBox(std::min(around.x0, p.x), std::min(around.y0, p.y), std::max(around.x1, p.x), std::max(around.y1, p.y));
                    }
                }
                if (first) {
                    const std::size_t at = made->pointCount();
                    made->resizePoints(at + 4);
                    const std::array<BLPoint, 4> corners = {BLPoint(around.x0, around.y0), BLPoint(around.x1, around.y0), BLPoint(around.x1, around.y1),
                                                            BLPoint(around.x0, around.y1)};
                    for (std::size_t k = 0; k < corners.size(); ++k) {
                        made->x()[at + k] = float(corners[k].x);
                        made->y()[at + k] = float(corners[k].y);
                    }
                    made->addShapePrimitive({std::uint32_t(at), 4, true, jitnodes::PrimKind::polyline}, context.shapeKey("g" + std::to_string(*first)));
                }
            }
            return made;
        }
        const float cursorWidth = input->detail(textattribs::cursorWidth, 0.0f);
        const std::size_t cursorAt = std::size_t(std::max(0.0f, input->detail(textattribs::cursorPoint, 0.0f)));
        const bool cursor = cursorWidth > 0.0f && cursorAt < count;
        made->resizePoints(points + (cursor ? 4 : 0));
        float* outX = made->x();
        float* outY = made->y();
        std::vector<float> opacities;
        std::vector<std::size_t> glyphOf;   // of each primitive
        std::uint32_t at = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto place = placeOf(i);
            for (const BLPoint& p : outlines[i]->points) {
                const BLPoint placedAt = place(p);
                outX[at] = float(placedAt.x);
                outY[at] = float(placedAt.y);
                ++at;
            }
            std::uint32_t start = at - std::uint32_t(outlines[i]->points.size());
            const std::string key = context.shapeKey("g" + std::to_string(i));
            for (const std::uint32_t contour : outlines[i]->contours) {
                made->addShapePrimitive({start, contour, true, jitnodes::PrimKind::cubic}, key);
                opacities.push_back(float(std::clamp(opacity(i), 0.0, 1.0)));
                glyphOf.push_back(i);
                start += contour;
            }
        }
        if (cursor) {
            // Goes with its letter's place, not with its own turn and size.
            constexpr double radians = 3.14159265358979323846 / 180.0;
            const double along = std::cos(turn(cursorAt) * radians), down = std::sin(turn(cursorAt) * radians);
            const double left = moved[cursorAt] + (input->detail(textattribs::cursorSide, 0.0f) >= 0.5f ? advance(cursorAt) : -double(cursorWidth));
            const double top = double(input->detail(textattribs::cursorTop, 0.0f)) - shift(cursorAt);
            const double bottom = double(input->detail(textattribs::cursorBottom, 0.0f)) - shift(cursorAt);
            const std::uint32_t start = at;
            for (const BLPoint& p : {BLPoint(left, top), BLPoint(left + cursorWidth, top), BLPoint(left + cursorWidth, bottom), BLPoint(left, bottom)}) {
                outX[at] = float(x(cursorAt) + p.x * along - p.y * down);
                outY[at] = float(y(cursorAt) + p.x * down + p.y * along);
                ++at;
            }
            made->addShapePrimitive({start, 4, true, jitnodes::PrimKind::polyline}, context.shapeKey("cursor"));
            opacities.push_back(1.0f);
            glyphOf.push_back(cursorAt);
        }
        if (std::any_of(opacities.begin(), opacities.end(), [](float value) { return value != 1.0f; })) {
            std::copy(opacities.begin(), opacities.end(), made->attrib(jitnodes::AttribClass::primitive, textattribs::glyphOpacity).floats().data());
        }
        if (input->hasPointAttrib(textattribs::tint)) {
            const std::pair<const char*, const char*> columns[] = {{textattribs::tint, textattribs::glyphTint}, {textattribs::tintR, textattribs::glyphTintR},
                                                                   {textattribs::tintG, textattribs::glyphTintG}, {textattribs::tintB, textattribs::glyphTintB}};
            for (const auto& [from, to] : columns) {
                const auto value = reader(from, 0.0f);
                float* out = made->attrib(jitnodes::AttribClass::primitive, to).floats().data();
                for (std::size_t i = 0; i < glyphOf.size(); ++i) {
                    out[i] = float(value(glyphOf[i]));
                }
            }
        }
        return made;
    }

    void registerTextNodes() {
        static std::once_flag once;
        std::call_once(once, [] {
            textfonts::substitute();   // asks the system, on this thread
            auto& registry = jitnodes::NodeRegistry::instance();
            jitnodes::NodeTypeInfo text;
            text.description = "Text laid out in a font: one point per glyph, for a Glyphs node to draw";
            text.author = "curvy";
            text.tags = {"text", "font"};
            registry.registerType(textNodeType, [] { return std::make_unique<TextNode>(); }, std::move(text));
            jitnodes::NodeTypeInfo glyphs;
            glyphs.description = "The outlines of a Text node's glyphs, each a shape, moved and turned by its point's attributes";
            glyphs.author = "curvy";
            glyphs.tags = {"text", "font"};
            registry.registerType(glyphsNodeType, [] { return std::make_unique<GlyphsNode>(); }, std::move(glyphs));
            registerTextAnimatorNode();
        });
    }

}
