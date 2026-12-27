#include "curvy/ui/tools/kerningdrag.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kReach = 5.0;   // pixels
        constexpr double kDot = 3.5;
        constexpr double kDotGap = 5.0;

        double scaleOf(const jitnodes::Matrix2D& m) {
            return std::sqrt(std::fabs(m.a * m.d - m.b * m.c));
        }

    }

    bool KerningDrag::shown() const {
        return context_.settings.showKerning && context_.documentOpen() && !context_.graphShown() && !context_.canvas.isCameraView();
    }

    KerningDrag::Tick KerningDrag::tickAt(const Point& view) const {
        if (!shown() || context_.menuOpen()) {
            return {};
        }
        SketchDocument& document = context_.document;
        const BLPoint at = context_.canvas.toDocument(view);
        for (const NodeRef& text : selectedTexts(context_)) {
            const jitnodes::Matrix2D m = document.textToDocument(text);
            if (!m.invertible() || document.itemLocked(text)) {
                continue;
            }
            const auto [x, y] = m.inverse().apply(at.x, at.y);
            const double pixel = 1.0 / (scaleOf(m) * double(context_.canvas.zoom()));
            const TextLayout layout = textLayoutOf(document.node(document.textNodeOf(text)));
            const TextCarets carets(layout);
            const TextCarets::Gap* best = nullptr;
            for (const TextCarets::Gap& gap : carets.gaps()) {
                const double near = std::fabs(x - gap.x);
                if (gap.line < layout.shown && near <= kReach * pixel && y >= layout.lines[gap.line].baseline &&
                    y <= gap.bottom + (kDotGap + 2.0 * kDot) * pixel && (best == nullptr || near < std::fabs(x - best->x))) {
                    best = &gap;
                }
            }
            if (best != nullptr) {
                return {text, best->character};
            }
        }
        return {};
    }

    double KerningDrag::travel(const Point& view) const {
        const jitnodes::Matrix2D back = context_.document.textToDocument(tick_.text).inverse();
        const BLPoint from = context_.canvas.toDocument(pressView_), to = context_.canvas.toDocument(view);
        return back.apply(to.x, to.y).first - back.apply(from.x, from.y).first;
    }

    bool KerningDrag::press(const ToolEvent& event) {
        cancel();
        const Tick tick = tickAt(event.view);
        if (!tick.text.valid()) {
            return false;
        }
        flash_.hide();
        tick_ = tick;
        pressView_ = event.view;
        kerning_ = context_.document.textKerning(tick.text);
        start_ = amount_ = kerningAt(kerning_, tick.character);
        before_ = context_.document.snapshotGraph();
        pressed_ = true;
        context_.say("Kerning: drag sideways, Shift keeps to tens, Esc puts it back");
        context_.canvas.style().markDirty();
        return true;
    }

    void KerningDrag::move(const ToolEvent& event) {
        if (!pressed_) {
            return;
        }
        if ((event.buttons & mbmLeftButton) == 0 || !context_.document.isText(tick_.text)) {
            cancel();
            return;
        }
        update(event);
    }

    void KerningDrag::update(const ToolEvent& event) {
        const double size = textStyleOf(context_.document.node(context_.document.textNodeOf(tick_.text))).size;
        if (size <= 0.0) {
            return;
        }
        double amount = start_ + travel(event.view) / size * 1000.0;
        amount = (event.keys & kmShift) != 0 ? std::round(amount / 10.0) * 10.0 : std::round(amount);
        amount = std::clamp(amount, kLowestKerning, kHighestKerning);
        if (amount != amount_) {
            amount_ = amount;
            context_.document.setTextKerningLive(tick_.text, kerningWith(kerning_, tick_.character, amount));
        }
        context_.canvas.style().markDirty();
    }

    void KerningDrag::release(const ToolEvent& event) {
        if (!pressed_) {
            return;
        }
        if (!context_.document.isText(tick_.text)) {
            cancel();
            return;
        }
        update(event);
        pressed_ = false;
        if (amount_ != start_) {
            context_.document.commitGraphEdit(before_, "Kern");
            context_.say("Kerning " + std::to_string(std::lround(amount_)));
        }
        flash_.show(tick_.text, tick_.character);
        before_ = jitnodes::GraphSnapshot();
    }

    void KerningDrag::cancel() {
        if (!pressed_) {
            return;
        }
        pressed_ = false;
        if (amount_ != start_) {
            context_.document.restoreGraph(before_);
        }
        before_ = jitnodes::GraphSnapshot();
        context_.canvas.style().markDirty();
    }

    void KerningDrag::paint(BLContext& ctx) const {
        flash_.paint(ctx);
        if (!shown()) {
            return;
        }
        SketchDocument& document = context_.document;
        const Theme& theme = Theme::current();
        const newui::Font font = uiFont(9.0f);
        BLFont* blFont = font.blFont();
        for (const NodeRef& text : selectedTexts(context_)) {
            const jitnodes::Matrix2D m = document.textToDocument(text);
            const TextLayout layout = textLayoutOf(document.node(document.textNodeOf(text)));
            const KerningOverrides kerning = document.textKerning(text);
            const TextCarets carets(layout);
            const auto at = [&](double x, double y) {
                const auto [dx, dy] = m.apply(x, y);
                return context_.canvas.toView(BLPoint(dx, dy));
            };
            const double pixel = 1.0 / std::max(1e-9, scaleOf(m) * double(context_.canvas.zoom()));
            for (const TextCarets::Gap& gap : carets.gaps()) {
                if (gap.line >= layout.shown) {
                    continue;
                }
                const double amount = kerningAt(kerning, gap.character);
                const BLRgba32 tone(Theme::argb(amount != 0.0 ? theme.highlight : theme.accent));
                const BLPoint dot = at(gap.x, gap.bottom + (kDotGap + kDot) * pixel);
                ctx.set_stroke_width(1.5);
                ctx.stroke_line(at(gap.x, layout.lines[gap.line].baseline), dot, tone);
                ctx.set_fill_style(tone);
                ctx.fill_circle(BLCircle(dot.x, dot.y, kDot));
                if (amount != 0.0 && blFont != nullptr && blFont->is_valid()) {
                    const std::string value = std::to_string(std::lround(amount));
                    const BLPoint top = at(gap.x, gap.top);
                    newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(top.x - double(font.measureText(value).width) * 0.5, top.y - 4.0)), *blFont, value);
                }
            }
        }
        ctx.set_stroke_width(1.0);
        if (pressed_) {
            paintGap(ctx, context_, tick_.text, tick_.character, true);
        }
    }

}
