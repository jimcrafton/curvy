#include "curvy/ui/tools/textguides.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/runloop.h>

#include <algorithm>
#include <chrono>

namespace curvy {

    namespace {

        constexpr double kLabelHeight = 20.0;
        constexpr double kLabelPad = 6.0;
        constexpr double kLabelGap = 6.0;
        constexpr std::uint32_t kBaseline = 0x4C8DFF;
        constexpr std::uint32_t kXHeight = 0x7AB87A;
        constexpr std::uint32_t kCapHeight = 0xC58FD8;

        // A text as it is laid out now, and the way from its space to the canvas.
        struct Placed {
            const jitnodes::Node* node = nullptr;
            TextLayout layout;
            TextPlace place;

            BLPoint at(const CanvasView& canvas, double x, double y) const { return canvas.toView(place.apply(x, y)); }
        };

        Placed place(const ToolContext& context, const NodeRef& text) {
            Placed placed;
            const NodeRef inner = context.document.textNodeOf(text);
            if (inner.valid()) {
                placed.node = &context.document.node(inner);
                placed.layout = textLayoutOf(*placed.node);
                placed.place = context.document.textPlace(text);
            }
            return placed;
        }

        void dashedOutline(BLContext& ctx, const BLPath& path) {
            const std::uint32_t amber = Theme::current().highlight;
            ctx.fill_path(path, BLRgba32(Theme::argb(amber, 0x22)));
            BLStrokeOptions options;
            options.width = 2.0;
            options.dash_array.append(5.0);
            options.dash_array.append(4.0);
            ctx.set_stroke_options(options);
            ctx.stroke_path(path, BLRgba32(Theme::argb(amber)));
            ctx.set_stroke_options(BLStrokeOptions());
            ctx.set_stroke_width(1.0);
        }

    }

    void paintGap(BLContext& ctx, const ToolContext& context, const NodeRef& text, std::size_t character, bool labelled) {
        const Placed placed = place(context, text);
        if (placed.node == nullptr) {
            return;
        }
        const TextCarets carets(placed.layout);
        const TextCarets::Gap* gap = carets.gapOf(character);
        if (gap == nullptr || gap->line >= placed.layout.shown) {
            return;
        }
        const Theme& theme = Theme::current();
        const BLPoint top = placed.at(context.canvas, gap->x, gap->top), bottom = placed.at(context.canvas, gap->x, gap->bottom);
        ctx.set_stroke_width(3.0);
        ctx.stroke_line(top, bottom, BLRgba32(Theme::argb(theme.highlight)));
        ctx.set_stroke_width(1.0);
        if (!labelled) {
            return;
        }
        const newui::Font font = uiFont(11.0f);
        BLFont* blFont = font.blFont();
        if (blFont == nullptr || !blFont->is_valid()) {
            return;
        }
        const std::string label = kerningLabel(placed.node->getString("text"), *gap, kerningAt(kerningFromText(placed.node->getString("kerning")), character));
        const double width = double(font.measureText(label).width) + 2.0 * kLabelPad;
        const double x = std::max(0.0, top.x - width * 0.5);
        const double above = std::min(top.y, bottom.y) - kLabelGap - kLabelHeight;
        const double y = above >= 0.0 ? above : std::max(top.y, bottom.y) + kLabelGap;
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.highlight)));
        ctx.fill_round_rect(BLRoundRect(x, y, width, kLabelHeight, 4.0));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.onAccent)));
        newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(x + kLabelPad, y + 14.0)), *blFont, label);
    }

    void paintLetter(BLContext& ctx, const ToolContext& context, const NodeRef& text, std::size_t character) {
        const Placed placed = place(context, text);
        if (placed.node == nullptr) {
            return;
        }
        const TextCarets carets(placed.layout);
        const auto letter = std::find_if(carets.letters().begin(), carets.letters().end(), [character](const TextCarets::Letter& each) { return each.first == character; });
        if (letter == carets.letters().end()) {
            return;
        }
        BLPath path;
        double middle = 0.0;   // of the glyph the marks after it go with
        bool first = true;
        for (const LaidGlyph& glyph : placed.layout.glyphs) {
            if (glyph.character != character || glyph.line >= placed.layout.shown) {
                continue;
            }
            const std::shared_ptr<const GlyphOutline> outline = textfonts::outline(placed.layout.faces[glyph.face], glyph.id);
            const double left = glyph.x + letter->moved;
            if (first || glyph.advance != 0.0) {
                middle = left + glyph.advance * 0.5;
            }
            first = false;
            std::size_t start = 0;
            for (const std::uint32_t count : outline->contours) {
                const auto at = [&](std::size_t i) {
                    const BLPoint& p = outline->points[start + i % count];
                    return context.canvas.toView(placed.place.applyRigid(middle, left + p.x * glyph.size, glyph.y + p.y * glyph.size));
                };
                path.move_to(at(0));
                for (std::size_t i = 0; i + 2 < count; i += 3) {
                    path.cubic_to(at(i + 1), at(i + 2), at(i + 3));
                }
                path.close();
                start += count;
            }
        }
        if (path.is_empty()) {
            placed.place.addBox(path, letter->box, viewMatrix(context.canvas));
        }
        dashedOutline(ctx, path);
    }

    void paintTypeGuides(BLContext& ctx, const ToolContext& context, const NodeRef& text) {
        const Placed placed = place(context, text);
        if (placed.node == nullptr) {
            return;
        }
        const TextStyle style = textStyleOf(*placed.node);
        const double over = style.size * 0.15;   // how far the lines go past the text
        BLStrokeOptions options;
        options.width = 1.0;
        options.dash_array.append(4.0);
        options.dash_array.append(3.0);
        ctx.set_stroke_options(options);
        for (std::size_t i = 0; i < std::min(placed.layout.shown, placed.layout.lines.size()); ++i) {
            const LaidLine& line = placed.layout.lines[i];
            const auto guide = [&](double above, std::uint32_t color) {
                const double y = line.baseline - above;
                BLPath path;
                placed.place.addLine(path, BLPoint(line.left - over, y), BLPoint(line.left + line.width + over, y), viewMatrix(context.canvas));
                ctx.stroke_path(path, BLRgba32(Theme::argb(color)));
            };
            guide(0.0, kBaseline);
            guide(placed.layout.xHeight, kXHeight);
            guide(placed.layout.capHeight, kCapHeight);
        }
        ctx.set_stroke_options(BLStrokeOptions());
        ctx.set_stroke_width(1.0);
    }

    jitnodes::Matrix2D viewMatrix(const CanvasView& canvas) {
        const BLPoint origin = canvas.toView(BLPoint(0.0, 0.0));
        return jitnodes::Matrix2D::scaling(double(canvas.zoom())).then(jitnodes::Matrix2D::translation(origin.x, origin.y));
    }

    std::vector<NodeRef> selectedTexts(const ToolContext& context) {
        return context.document.textsAmong(context.selection.items());
    }

    void GapFlash::show(const NodeRef& text, std::size_t character) {
        stop();
        text_ = text;
        character_ = character;
        shown_ = true;
        newui::RunLoop& loop = newui::RunLoop::current();
        if (loop.isRunning()) {
            timer_ = loop.postDelayed(this, std::chrono::milliseconds(showMs), [this]() {
                timer_ = 0;
                hide();
                return true;
            });
        }
        context_.canvas.style().markDirty();
    }

    void GapFlash::hide() {
        stop();
        if (shown_) {
            shown_ = false;
            context_.canvas.style().markDirty();
        }
    }

    void GapFlash::stop() {
        if (timer_ != 0) {
            newui::RunLoop::current().cancelDelayed(timer_);
            timer_ = 0;
        }
    }

    void GapFlash::paint(BLContext& ctx) const {
        if (shown_) {
            paintGap(ctx, context_, text_, character_, true);
        }
    }

}
