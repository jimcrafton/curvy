#include "curvy/ui/tools/traceselecttool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/base/units.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kHitPixels = 4.0;
        constexpr double kDragPixels = 3.0;   // a press that moves less than this is a click
    }

    void TraceSelectTool::activate() {
        selected_.clear();
        mode_ = Mode::Idle;
        context_.canvas.style().markDirty();
    }

    void TraceSelectTool::cancel() {
        if (mode_ != Mode::Idle) {
            mode_ = Mode::Idle;
            scrub_ = Scrub::None;
            transform_ = TraceTransform();
            lastSnap_ = SnapResult();
            context_.canvas.style().markDirty();
        }
    }

    void TraceSelectTool::dropStale() {
        const std::size_t count = context_.document.trace().items().size();
        selected_.erase(std::remove_if(selected_.begin(), selected_.end(), [count](std::size_t index) { return index >= count; }), selected_.end());
    }

    std::vector<std::size_t> TraceSelectTool::selection() const {
        const std::size_t count = context_.document.trace().items().size();
        std::vector<std::size_t> result;
        for (const std::size_t index : selected_) {
            if (index < count) {
                result.push_back(index);
            }
        }
        std::sort(result.begin(), result.end());
        return result;
    }

    bool TraceSelectTool::selected(std::size_t index) const {
        return std::find(selected_.begin(), selected_.end(), index) != selected_.end();
    }

    std::size_t TraceSelectTool::hitAt(const BLPoint& document) const {
        return context_.document.trace().hitTest(document, kHitPixels / double(context_.canvas.zoom()));
    }

    BLBox TraceSelectTool::marqueeBox() const {
        return BLBox((std::min)(pressAt_.x, pointer_.x), (std::min)(pressAt_.y, pointer_.y), (std::max)(pressAt_.x, pointer_.x),
                     (std::max)(pressAt_.y, pointer_.y));
    }

    bool TraceSelectTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        dropStale();
        const bool additive = (event.keys & kmShift) != 0;
        pressAt_ = pointer_ = event.document;
        const Handle grabbed = handleAt(event.document);
        if (grabbed.valid) {
            beginHandle(grabbed, event.document);
            context_.canvas.style().markDirty();
            return true;
        }
        const std::size_t hit = hitAt(event.document);
        if (hit < context_.document.trace().items().size()) {
            if (additive) {
                if (selected(hit)) {
                    selected_.erase(std::find(selected_.begin(), selected_.end(), hit));
                    mode_ = Mode::Idle;
                    context_.canvas.style().markDirty();
                    return true;
                }
                selected_.push_back(hit);
            } else if (!selected(hit)) {
                selected_ = {hit};
            }
            mode_ = Mode::Pressed;
        } else {
            if (!additive) {
                selected_.clear();
            }
            mode_ = Mode::Marquee;
        }
        context_.canvas.style().markDirty();
        return true;
    }

    BLPoint TraceSelectTool::dragDelta(const ToolEvent& event) {
        const BLPoint travel(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return travel;
        }
        const std::vector<std::size_t> chosen = selection();
        std::vector<BLPoint> points;
        for (const std::size_t index : chosen) {
            for (const TraceSnapPoint& point : context_.document.trace().items()[index].snapPoints()) {
                points.push_back(point.point);
            }
        }
        const double zoom = double(context_.canvas.zoom());
        Snapper::MoveResult result = snapper_.snapMove(points, travel, zoom, chosen);
        if (!result.hit.snapped()) {
            result = snapper_.alignMove(points, travel, zoom, chosen);
        }
        lastSnap_ = result.hit;
        return result.delta;
    }

    void TraceSelectTool::inputMove(const ToolEvent& event) {
        if (mode_ == Mode::Idle) {
            return;
        }
        pointer_ = event.document;
        if (mode_ == Mode::Scaling || mode_ == Mode::Rotating) {
            dragHandle(event);
            context_.canvas.style().markDirty();
            return;
        }
        if (mode_ == Mode::Pressed) {
            const double distance = std::hypot(pointer_.x - pressAt_.x, pointer_.y - pressAt_.y) * double(context_.canvas.zoom());
            if (distance >= kDragPixels) {
                mode_ = Mode::Moving;
            }
        }
        if (mode_ == Mode::Moving) {
            delta_ = dragDelta(event);
        }
        if (mode_ != Mode::Pressed) {
            context_.canvas.style().markDirty();
        }
    }

    void TraceSelectTool::finishMarquee() {
        const BLBox box = marqueeBox();
        const std::vector<TraceItem>& items = context_.document.trace().items();
        for (std::size_t i = 0; i < items.size(); ++i) {
            const BLBox bounds = items[i].bounds();
            if (bounds.x0 >= box.x0 && bounds.y0 >= box.y0 && bounds.x1 <= box.x1 && bounds.y1 <= box.y1 && !selected(i)) {
                selected_.push_back(i);
            }
        }
    }

    void TraceSelectTool::inputUp(const ToolEvent& event) {
        if (mode_ == Mode::Idle) {
            return;
        }
        pointer_ = event.document;
        const Mode mode = mode_;
        if (mode == Mode::Scrubbing) {
            return;   // the card's scrub ends it
        }
        if (mode == Mode::Scaling || mode == Mode::Rotating) {
            dragHandle(event);
            const TraceTransform done = transform_;
            mode_ = Mode::Idle;
            transform_ = TraceTransform();
            commit(done, mode == Mode::Rotating ? "Rotate" : "Scale");
            context_.canvas.style().markDirty();
            return;
        }
        mode_ = Mode::Idle;
        lastSnap_ = SnapResult();
        if (mode == Mode::Moving) {
            const BLPoint delta = dragDelta(event);
            try {
                context_.document.moveTraceItems(selection(), delta.x, delta.y);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
            }
        } else if (mode == Mode::Marquee) {
            finishMarquee();
        }
        context_.canvas.style().markDirty();
    }

    bool TraceSelectTool::deleteSelection() {
        const std::vector<std::size_t> chosen = selection();
        if (chosen.empty()) {
            return false;
        }
        try {
            context_.document.removeTraceItems(chosen);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        selected_.clear();
        context_.say(chosen.size() == 1 ? "Trace shape deleted" : std::to_string(chosen.size()) + " trace shapes deleted");
        context_.canvas.style().markDirty();
        return true;
    }

    bool TraceSelectTool::keyDown(const ToolKeyEvent& event) {
        if (event.vk == vkEscape) {
            if (mode_ != Mode::Idle) {
                cancel();
                return true;
            }
            if (!selected_.empty()) {
                selected_.clear();
                context_.canvas.style().markDirty();
                return true;
            }
            return false;
        }
        if ((event.vk == vkDelete || event.vk == vkBackSpace) && mode_ == Mode::Idle) {
            return deleteSelection();
        }
        return false;
    }

    void TraceSelectTool::paintOverlay(BLContext& ctx) const {
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        const BLRgba32 accent(Theme::argb(Theme::current().accent));
        const std::vector<TraceItem>& items = context_.document.trace().items();
        const bool moving = mode_ == Mode::Moving;
        const TraceTransform preview = previewTransform();
        for (const std::size_t index : selection()) {
            const TraceItem& item = items[index];
            TraceLayer::paintItemAs(ctx, moving ? item.translated(delta_.x, delta_.y) : preview.apply(item), origin, zoom, accent, 2.0);
        }
        Snapper::paintMarker(ctx, lastSnap_, origin, zoom);
        if (!moving && mode_ != Mode::Marquee) {
            const std::optional<BLBox> box = selectionBox();
            if (box.has_value()) {
                const BLRect outline(origin.x + box->x0 * zoom, origin.y + box->y0 * zoom, (box->x1 - box->x0) * zoom, (box->y1 - box->y0) * zoom);
                ctx.set_stroke_width(1.0);
                ctx.set_stroke_style(BLRgba32((Theme::argb(Theme::current().accent) & 0x00FFFFFFu) | 0x90000000u));
                ctx.stroke_rect(outline);
                const BLPoint knob(origin.x + (box->x0 + box->x1) / 2.0 * zoom, origin.y + box->y0 * zoom - kRotateOffset);
                ctx.stroke_line(BLPoint(knob.x, outline.y), knob);
                ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));
                ctx.set_stroke_style(accent);
                ctx.fill_circle(BLCircle(knob.x, knob.y, kHandlePixels / 2.0 + 1.0));
                ctx.stroke_circle(BLCircle(knob.x, knob.y, kHandlePixels / 2.0 + 1.0));
                for (int hy = -1; hy <= 1; ++hy) {
                    for (int hx = -1; hx <= 1; ++hx) {
                        Handle h;
                        h.hx = hx;
                        h.hy = hy;
                        const bool offered = (hx != 0 || hy != 0) && (hx == 0 || box->x1 > box->x0) && (hy == 0 || box->y1 > box->y0);
                        if (!offered) {
                            continue;
                        }
                        const BLPoint at = handlePoint(*box, h);
                        const double x = origin.x + at.x * zoom, y = origin.y + at.y * zoom, r = kHandlePixels / 2.0;
                        ctx.fill_rect(BLRect(x - r, y - r, 2.0 * r, 2.0 * r));
                        ctx.stroke_rect(BLRect(x - r, y - r, 2.0 * r, 2.0 * r));
                    }
                }
            }
        }
        if (mode_ == Mode::Marquee) {
            const BLBox box = marqueeBox();
            const BLRect rect(origin.x + box.x0 * zoom, origin.y + box.y0 * zoom, (box.x1 - box.x0) * zoom, (box.y1 - box.y0) * zoom);
            ctx.set_fill_style(BLRgba32((Theme::argb(Theme::current().accent) & 0x00FFFFFFu) | 0x28000000u));
            ctx.fill_rect(rect);
            ctx.set_stroke_width(1.0);
            ctx.set_stroke_style(accent);
            ctx.stroke_rect(rect);
        }
    }

    TraceTransform TraceSelectTool::previewTransform() const {
        return previewing() ? transform_ : TraceTransform();
    }

    BLPoint TraceSelectTool::handlePoint(const BLBox& box, const Handle& handle) const {
        if (handle.rotate) {
            return BLPoint((box.x0 + box.x1) / 2.0, box.y0 - kRotateOffset / double(context_.canvas.zoom()));
        }
        return BLPoint(handle.hx < 0 ? box.x0 : handle.hx > 0 ? box.x1 : (box.x0 + box.x1) / 2.0,
                       handle.hy < 0 ? box.y0 : handle.hy > 0 ? box.y1 : (box.y0 + box.y1) / 2.0);
    }

    TraceSelectTool::Handle TraceSelectTool::handleAt(const BLPoint& document) const {
        Handle none;
        const std::optional<BLBox> box = selectionBox();
        if (!box.has_value() || mode_ != Mode::Idle) {
            return none;
        }
        const double reach = kHandleReach / double(context_.canvas.zoom());
        const auto closeTo = [&](const Handle& h) {
            const BLPoint at = handlePoint(*box, h);
            return std::abs(document.x - at.x) <= reach && std::abs(document.y - at.y) <= reach;
        };
        Handle knob;
        knob.rotate = true;
        knob.valid = true;
        if (closeTo(knob)) {
            return knob;
        }
        // Corners before edges, so that on a small box the corner wins.
        for (const int corners : {1, 0}) {
            for (int hy = -1; hy <= 1; ++hy) {
                for (int hx = -1; hx <= 1; ++hx) {
                    const bool isCorner = hx != 0 && hy != 0;
                    if ((hx == 0 && hy == 0) || isCorner != (corners == 1)) {
                        continue;
                    }
                    if ((hx != 0 && !(box->x1 > box->x0)) || (hy != 0 && !(box->y1 > box->y0))) {
                        continue;
                    }
                    Handle h;
                    h.hx = hx;
                    h.hy = hy;
                    h.valid = true;
                    if (closeTo(h)) {
                        return h;
                    }
                }
            }
        }
        return none;
    }

    void TraceSelectTool::beginHandle(const Handle& handle, const BLPoint& at) {
        gestureBox_ = *selectionBox();
        handle_ = handle;
        transform_ = TraceTransform();
        pressAt_ = pointer_ = at;
        mode_ = handle.rotate ? Mode::Rotating : Mode::Scaling;
    }

    void TraceSelectTool::dragHandle(const ToolEvent& event) {
        constexpr double kPi = 3.14159265358979323846;
        const BLBox box = gestureBox_;
        const BLPoint centre((box.x0 + box.x1) / 2.0, (box.y0 + box.y1) / 2.0);
        const BLPoint at = event.document;
        const bool shift = (event.keys & kmShift) != 0;
        TraceTransform next;
        if (handle_.rotate) {
            double turn = std::atan2(at.y - centre.y, at.x - centre.x) - std::atan2(pressAt_.y - centre.y, pressAt_.x - centre.x);
            turn = std::remainder(turn, 2.0 * kPi);
            if (shift) {
                const double step = kPi / 12.0;
                turn = std::round(turn / step) * step;
            }
            next.rotatePivot = centre;
            next.radians = turn;
        } else {
            const BLPoint held = handlePoint(box, handle_);
            Handle opposite;
            opposite.hx = -handle_.hx;
            opposite.hy = -handle_.hy;
            const BLPoint pivot = (event.keys & kmAlt) != 0 ? centre : handlePoint(box, opposite);
            const double dx = held.x - pivot.x, dy = held.y - pivot.y;
            double fx = handle_.hx != 0 && dx != 0.0 ? (at.x - pivot.x) / dx : 1.0;
            double fy = handle_.hy != 0 && dy != 0.0 ? (at.y - pivot.y) / dy : 1.0;
            if (lockProportions_ != shift) {
                double f = handle_.hx != 0 ? fx : fy;
                if (handle_.hx != 0 && handle_.hy != 0) {
                    const double along = dx * dx + dy * dy;
                    f = along > 0.0 ? ((at.x - pivot.x) * dx + (at.y - pivot.y) * dy) / along : 1.0;
                }
                fx = fy = f;
            }
            constexpr double kSmallest = 0.01;
            next.scalePivot = pivot;
            next.sx = (std::max)(fx, kSmallest);
            next.sy = (std::max)(fy, kSmallest);
        }
        transform_ = next;
    }

    bool TraceSelectTool::commit(const TraceTransform& transform, const char* what) {
        try {
            context_.document.transformTraceItems(selection(), transform);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        (void)what;
        return true;
    }

    bool TraceSelectTool::scrubBegin(Scrub scrub, double& value) {
        const std::optional<BLBox> box = selectionBox();
        if (!box.has_value() || mode_ != Mode::Idle) {
            return false;
        }
        const SketchDocument& document = context_.document;
        const double scale = Units::displayScale(Quantity::Length, document.units(), double(document.ppi()));
        gestureBox_ = *box;
        scrub_ = scrub;
        transform_ = TraceTransform();
        mode_ = Mode::Scrubbing;
        switch (scrub) {
            case Scrub::X: value = box->x0 * scale; break;
            case Scrub::Y: value = box->y0 * scale; break;
            case Scrub::Width: value = (box->x1 - box->x0) * scale; break;
            case Scrub::Height: value = (box->y1 - box->y0) * scale; break;
            default: value = 0.0; break;
        }
        return true;
    }

    void TraceSelectTool::scrubChange(double value) {
        if (scrub_ == Scrub::None) {
            return;
        }
        constexpr double kPi = 3.14159265358979323846;
        const SketchDocument& document = context_.document;
        const double scale = Units::displayScale(Quantity::Length, document.units(), double(document.ppi()));
        const BLBox box = gestureBox_;
        TraceTransform next;
        const double points = scale != 0.0 ? value / scale : 0.0;
        switch (scrub_) {
            case Scrub::X: next.move = BLPoint(points - box.x0, 0.0); break;
            case Scrub::Y: next.move = BLPoint(0.0, points - box.y0); break;
            case Scrub::Width:
            case Scrub::Height: {
                const bool wide = scrub_ == Scrub::Width;
                const double current = wide ? box.x1 - box.x0 : box.y1 - box.y0;
                if (current > 0.0) {
                    const double factor = (std::max)(points / current, 0.01);
                    next.scalePivot = BLPoint(box.x0, box.y0);
                    next.sx = wide || lockProportions_ ? factor : 1.0;
                    next.sy = !wide || lockProportions_ ? factor : 1.0;
                }
                break;
            }
            case Scrub::Rotation:
                next.rotatePivot = BLPoint((box.x0 + box.x1) / 2.0, (box.y0 + box.y1) / 2.0);
                next.radians = value * kPi / 180.0;
                break;
            default: break;
        }
        transform_ = next;
        context_.canvas.style().markDirty();
    }

    void TraceSelectTool::scrubEnd(bool changed) {
        if (scrub_ == Scrub::None) {
            return;
        }
        const TraceTransform done = transform_;
        scrub_ = Scrub::None;
        mode_ = Mode::Idle;
        transform_ = TraceTransform();
        if (changed) {
            commit(done, "Scrub");
        }
        context_.canvas.style().markDirty();
    }

    ToolOption TraceSelectTool::scrubbed(ToolOption option, Scrub scrub, double unit) {
        option.scrubUnit = unit;
        option.scrubBegin = [this, scrub](double& value) { return scrubBegin(scrub, value); };
        option.scrubChange = [this](double value) { scrubChange(value); };
        option.scrubEnd = [this](bool changed) { scrubEnd(changed); };
        return option;
    }

    std::optional<BLBox> TraceSelectTool::selectionBox() const {
        const std::vector<TraceItem>& items = context_.document.trace().items();
        const TraceTransform shown = previewTransform();
        std::optional<BLBox> box;
        for (const std::size_t index : selection()) {
            const BLBox one = shown.apply(items[index]).bounds();
            if (!box.has_value()) {
                box = one;
            } else {
                box->x0 = (std::min)(box->x0, one.x0);
                box->y0 = (std::min)(box->y0, one.y0);
                box->x1 = (std::max)(box->x1, one.x1);
                box->y1 = (std::max)(box->y1, one.y1);
            }
        }
        return box;
    }

    std::vector<ToolOption> TraceSelectTool::options() {
        const auto side = [this](const std::string& id, const std::string& label, bool isWidth) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Text;
            option.enabled = [this] { return selectionBox().has_value(); };
            option.text = [this, isWidth] {
                const std::optional<BLBox> box = selectionBox();
                if (!box.has_value()) {
                    return std::string();
                }
                return SizeText::format(context_.document, isWidth ? box->x1 - box->x0 : box->y1 - box->y0);
            };
            option.setText = [this, isWidth](const std::string& typed) {
                const std::optional<BLBox> box = selectionBox();
                double value = 0.0;
                if (!box.has_value() || !SizeText::parse(context_.document, typed, value)) {
                    context_.say("'" + typed + "' is not a length");
                    return false;
                }
                const double current = isWidth ? box->x1 - box->x0 : box->y1 - box->y0;
                if (!(current > 0.0)) {
                    context_.say(isWidth ? "The selection has no width to change" : "The selection has no height to change");
                    return false;
                }
                const double factor = value / current;
                const double sx = isWidth || lockProportions_ ? factor : 1.0;
                const double sy = !isWidth || lockProportions_ ? factor : 1.0;
                try {
                    context_.document.scaleTraceItems(selection(), BLPoint(box->x0, box->y0), sx, sy);
                } catch (const std::runtime_error& problem) {
                    context_.say(problem.what());
                    return false;
                }
                return true;
            };
            return option;
        };
        ToolOption lock;
        lock.id = "traceSelectLock";
        lock.label = "Keep proportions";
        lock.kind = ToolOption::Kind::Toggle;
        lock.reset = 1.0;
        lock.get = [this] { return lockProportions_ ? 1.0 : 0.0; };
        lock.set = [this](double value) { lockProportions_ = value >= 0.5; };
        const auto position = [this](const std::string& id, const std::string& label, bool isX) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Text;
            option.enabled = [this] { return selectionBox().has_value(); };
            option.text = [this, isX] {
                const std::optional<BLBox> box = selectionBox();
                return box.has_value() ? SizeText::format(context_.document, isX ? box->x0 : box->y0) : std::string();
            };
            option.setText = [this, isX](const std::string& typed) {
                const std::optional<BLBox> box = selectionBox();
                double value = 0.0;
                if (!box.has_value() || !SizeText::parseSigned(context_.document, typed, value)) {
                    context_.say("'" + typed + "' is not a length");
                    return false;
                }
                try {
                    context_.document.moveTraceItems(selection(), isX ? value - box->x0 : 0.0, isX ? 0.0 : value - box->y0);
                } catch (const std::runtime_error& problem) {
                    context_.say(problem.what());
                    return false;
                }
                return true;
            };
            return option;
        };
        ToolOption rotate;
        rotate.id = "traceSelectRotate";
        rotate.label = "Rotate by (deg)";
        rotate.kind = ToolOption::Kind::Text;
        rotate.enabled = [this] { return selectionBox().has_value(); };
        rotate.text = [this] {
            char shown[32];
            std::snprintf(shown, sizeof(shown), "%g", scrub_ == Scrub::Rotation ? std::round(transform_.radians * 18000.0 / 3.14159265358979323846) / 100.0 : 0.0);
            return std::string(shown);
        };
        rotate.setText = [this](const std::string& typed) {
            const std::optional<BLBox> box = selectionBox();
            char* end = nullptr;
            const double degrees = std::strtod(typed.c_str(), &end);
            if (!box.has_value() || end == typed.c_str() || !std::isfinite(degrees)) {
                context_.say("'" + typed + "' is not an angle in degrees");
                return false;
            }
            try {
                context_.document.rotateTraceItems(selection(), BLPoint((box->x0 + box->x1) / 2.0, (box->y0 + box->y1) / 2.0),
                                                   degrees * 3.14159265358979323846 / 180.0);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
                return false;
            }
            return true;
        };
        return {scrubbed(side("traceSelectWidth", "Width", true), Scrub::Width, 1.0),
                scrubbed(side("traceSelectHeight", "Height", false), Scrub::Height, 1.0), lock,
                scrubbed(position("traceSelectX", "X", true), Scrub::X, 1.0),
                scrubbed(position("traceSelectY", "Y", false), Scrub::Y, 1.0), scrubbed(rotate, Scrub::Rotation, 1.0)};
    }

}
