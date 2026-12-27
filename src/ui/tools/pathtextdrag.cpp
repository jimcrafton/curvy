#include "curvy/ui/tools/pathtextdrag.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/textguides.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/mouse_constants.h>

#include <cmath>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kReach = 9.0;   // pixels
        constexpr double kRadius = 5.5;
        constexpr double kDragPixels = 2.0;

    }

    bool PathTextDrag::shown() const {
        return context_.documentOpen() && !context_.graphShown() && context_.canvas.canEditArtwork();
    }

    NodeRef PathTextDrag::textAt(const Point& view) const {
        if (!shown() || context_.menuOpen()) {
            return kNoNode;
        }
        NodeRef best;
        double least = kReach;
        for (const NodeRef& text : selectedTexts(context_)) {
            const std::optional<BLPoint> start = context_.document.pathTextStart(text);
            if (!start.has_value() || context_.document.itemLocked(text)) {
                continue;
            }
            const BLPoint at = context_.canvas.toView(*start);
            const double away = std::hypot(at.x - double(view.x), at.y - double(view.y));
            if (away <= least) {
                least = away;
                best = text;
            }
        }
        return best;
    }

    bool PathTextDrag::press(const ToolEvent& event) {
        cancel();
        const NodeRef text = textAt(event.view);
        if (!text.valid()) {
            return false;
        }
        const BLPoint start = *context_.document.pathTextStart(text);
        text_ = text;
        grip_ = BLPoint(start.x - event.document.x, start.y - event.document.y);
        before_ = context_.document.snapshotGraph();
        pressed_ = true;
        moved_ = false;
        context_.say("Text on a path: drag to slide it along the curve, Esc puts it back");
        context_.canvas.style().markDirty();
        return true;
    }

    void PathTextDrag::slide(const ToolEvent& event) {
        const BLPoint at(event.document.x + grip_.x, event.document.y + grip_.y);
        if (!moved_) {
            const std::optional<BLPoint> start = context_.document.pathTextStart(text_);
            if (!start.has_value() || std::hypot(at.x - start->x, at.y - start->y) * double(context_.canvas.zoom()) < kDragPixels) {
                return;
            }
        }
        moved_ = true;
        context_.document.slidePathTextLive(text_, at);
        context_.canvas.style().markDirty();
    }

    void PathTextDrag::move(const ToolEvent& event) {
        if (!pressed_) {
            return;
        }
        if ((event.buttons & mbmLeftButton) == 0 || !context_.document.isPathText(text_)) {
            cancel();
            return;
        }
        slide(event);
    }

    void PathTextDrag::release(const ToolEvent& event) {
        if (!pressed_) {
            return;
        }
        if (!context_.document.isPathText(text_)) {
            cancel();
            return;
        }
        slide(event);
        pressed_ = false;
        if (moved_) {
            context_.document.commitGraphEdit(before_, "Slide Text");
            const jitnodes::Node& text = context_.document.node(context_.document.textNodeOf(text_));
            context_.say("The text starts at " + std::to_string(std::lround(text.getFloat("pathOffset"))) + "% of its curve");
        }
        before_ = jitnodes::GraphSnapshot();
        context_.canvas.style().markDirty();
    }

    void PathTextDrag::cancel() {
        if (!pressed_) {
            return;
        }
        pressed_ = false;
        if (moved_) {
            context_.document.restoreGraph(before_);
        }
        before_ = jitnodes::GraphSnapshot();
        context_.canvas.style().markDirty();
    }

    void PathTextDrag::paint(BLContext& ctx) const {
        if (!shown()) {
            return;
        }
        if (pressed_) {
            paintTextCurve(ctx, context_, context_.document.textCurveOf(text_), 1.5);
        }
        const Theme& theme = Theme::current();
        for (const NodeRef& text : selectedTexts(context_)) {
            const std::optional<BLPoint> start = context_.document.pathTextStart(text);
            if (!start.has_value() || context_.document.itemLocked(text)) {
                continue;
            }
            const BLPoint at = context_.canvas.toView(*start);
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.highlight)));
            ctx.fill_circle(BLCircle(at.x, at.y, kRadius));
            ctx.set_stroke_width(1.5);
            ctx.stroke_circle(BLCircle(at.x, at.y, kRadius), BLRgba32(Theme::argb(theme.onAccent)));
        }
        ctx.set_stroke_width(1.0);
    }

    void paintTextCurve(BLContext& ctx, const ToolContext& context, const NodeRef& curve, double width) {
        const std::optional<MeasuredCurve> found = curve.valid() ? context.document.curveOf(curve) : std::nullopt;
        if (!found.has_value()) {
            return;
        }
        BLPath path;
        found->addTo(path, viewMatrix(context.canvas));
        ctx.set_stroke_width(width);
        ctx.stroke_path(path, BLRgba32(Theme::argb(Theme::current().highlight, 0xCC)));
        ctx.set_stroke_width(1.0);
    }

}
