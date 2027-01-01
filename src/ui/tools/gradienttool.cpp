#include "curvy/ui/tools/gradienttool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kReach = 7.0;
        constexpr double kLineReach = 4.0;
        constexpr double kDragPixels = 3.0;   // pointer travel under this is a click

        double distance(const BLPoint& a, const BLPoint& b) { return std::hypot(a.x - b.x, a.y - b.y); }
        BLPoint pointOf(const Point& p) { return BLPoint(double(p.x), double(p.y)); }

        const char* partName(SketchDocument::LookKind part) { return part == SketchDocument::LookKind::Fill ? "fill" : "stroke"; }

    }

    bool GradientTool::canvasShown() const {
        return context_.documentOpen() && !context_.graphShown() && !context_.menuOpen() && context_.canvas.canEditArtwork();
    }

    void GradientTool::cancel() {
        drag_ = Drag::None;
        edit_.cancel();
        moved_.reset();
        others_.clear();
        line_.reset();
        context_.canvas.style().markDirty();
    }

    std::vector<NodeRef> GradientTool::shapes() const {
        std::vector<NodeRef> found = context_.document.shapesAmong(context_.selection.items());
        const std::vector<NodeRef> first = context_.document.shapesAmong({context_.selection.primary()});
        if (!first.empty()) {
            const auto lead = std::find(found.begin(), found.end(), first.front());
            if (lead != found.end()) {
                std::rotate(found.begin(), lead, lead + 1);
            }
        }
        return found;
    }

    std::optional<GradientTool::Handles> GradientTool::handles() const {
        if (!canvasShown()) {
            return std::nullopt;
        }
        const std::vector<NodeRef> chosen = shapes();
        const std::shared_ptr<const jitnodes::Geometry> artwork = context_.canvas.artwork();
        if (chosen.empty() || artwork == nullptr) {
            return std::nullopt;
        }
        if (artwork != seen_ || !(chosen.front() == seenShape_) || focus_.part() != seenPart_) {
            seen_ = artwork;
            seenShape_ = chosen.front();
            seenPart_ = focus_.part();
            placed_ = GradientEdit::placedIn(*artwork, context_.document, seenShape_, seenPart_);
        }
        if (!placed_) {
            return std::nullopt;
        }
        Handles shown;
        shown.gradient = placed_->gradient;
        shown.start = context_.canvas.toView(placed_->toPage.map_point(placed_->start));
        shown.end = context_.canvas.toView(placed_->toPage.map_point(placed_->end));
        if (shown.gradient.kind == Gradient::Kind::Radial) {
            shown.aspect = context_.canvas.toView(GradientEdit::aspectHandle(*placed_));
        }
        const double length = distance(shown.start, shown.end);
        const BLPoint across = length < 1e-6 ? BLPoint(0.0, -1.0) : BLPoint((shown.end.y - shown.start.y) / length, (shown.start.x - shown.end.x) / length);
        for (const GradientStop& stop : shown.gradient.stops) {
            shown.stops.emplace_back(shown.start.x + (shown.end.x - shown.start.x) * stop.offset + across.x * kMarkerOffset,
                                     shown.start.y + (shown.end.y - shown.start.y) * stop.offset + across.y * kMarkerOffset);
        }
        return shown;
    }

    double GradientTool::offsetAt(const Handles& handles, const Point& view) {
        const double dx = handles.end.x - handles.start.x, dy = handles.end.y - handles.start.y, size = dx * dx + dy * dy;
        return size < 1e-9 ? 0.0 : std::clamp(((view.x - handles.start.x) * dx + (view.y - handles.start.y) * dy) / size, 0.0, 1.0);
    }

    double GradientTool::distanceTo(const Handles& handles, const Point& view) {
        const double t = offsetAt(handles, view);
        return distance(pointOf(view), BLPoint(handles.start.x + (handles.end.x - handles.start.x) * t, handles.start.y + (handles.end.y - handles.start.y) * t));
    }

    GradientTool::Part GradientTool::partAt(const Handles& handles, const Point& view) const {
        const BLPoint at = pointOf(view);
        // The chosen stop is drawn last, over the others.
        if (focus_.stop() < handles.stops.size() && distance(at, handles.stops[focus_.stop()]) <= kReach) {
            return {Drag::Stop, focus_.stop()};
        }
        for (std::size_t i = handles.stops.size(); i > 0; --i) {
            if (distance(at, handles.stops[i - 1]) <= kReach) {
                return {Drag::Stop, i - 1};
            }
        }
        if (distance(at, handles.end) <= kReach) {
            return {Drag::End};
        }
        if (handles.aspect && distance(at, *handles.aspect) <= kReach) {
            return {Drag::Aspect};
        }
        if (distance(at, handles.start) <= kReach) {
            return {Drag::Start};
        }
        Part none;
        none.line = distanceTo(handles, view) <= kLineReach;
        return none;
    }

    bool GradientTool::startEdit() {
        if (!edit_.begin(shapes(), focus_.part())) {
            return false;
        }
        const std::shared_ptr<const jitnodes::Geometry> artwork = context_.canvas.artwork();
        if (artwork == nullptr || !edit_.place(*artwork)) {
            edit_.cancel();
            return false;
        }
        return true;
    }

    bool GradientTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !canvasShown()) {
            return false;
        }
        pressedAt_ = event.view;
        travelled_ = false;
        pressChose_ = false;
        if (const std::optional<Handles> shown = handles()) {
            const Part part = partAt(*shown, event.view);
            if (part.drag != Drag::None || part.line) {
                if (!startEdit()) {
                    return true;
                }
                from_ = context_.canvas.toDocument(Point(float(shown->start.x), float(shown->start.y)));
                to_ = context_.canvas.toDocument(Point(float(shown->end.x), float(shown->end.y)));
                drag_ = part.line ? Drag::Stop : part.drag;
                if (drag_ == Drag::Stop) {
                    line_ = shown;
                    others_ = shown->gradient.stops;
                    if (part.line || (event.keys & kmAlt) != 0) {
                        const double offset = part.line ? offsetAt(*shown, event.view) : others_[part.stop].offset;
                        moved_ = part.line ? shown->gradient.colorAt(offset) : others_[part.stop];
                        moved_->offset = offset;
                        if (part.line) {
                            moved_->link = 0;
                            moveStop(event);
                        }
                    } else {
                        moved_ = others_[part.stop];
                        others_.erase(others_.begin() + std::ptrdiff_t(part.stop));
                        focus_.setStop(part.stop);
                    }
                }
                context_.canvas.style().markDirty();
                return true;
            }
        }
        const std::optional<ShapeHit> hit = pickableShapeAt(context_, event.view);
        const NodeRef under = hit && !hit->key.empty() ? context_.selection.pickInnermostShapeKey(hit->key) : NodeRef();
        const std::vector<NodeRef> chosen = shapes(), pressed = context_.document.shapesAmong({under});
        const bool among = !pressed.empty() && std::find(chosen.begin(), chosen.end(), pressed.front()) != chosen.end();
        if (!among || (event.keys & kmShift) != 0) {
            if (!selectShapeAt(context_, event.view, (event.keys & kmShift) != 0, true)) {
                return false;
            }
            pressChose_ = true;
            focus_.setStop(0);
        }
        if (!pressed.empty() && (event.keys & kmShift) == 0) {
            drag_ = Drag::Pressed;
        }
        context_.canvas.style().markDirty();
        return true;
    }

    bool GradientTool::inputDoubleClick(const ToolEvent& event) {
        const std::optional<Handles> shown = busy() ? std::nullopt : handles();
        if (!shown) {
            return false;
        }
        const Part part = partAt(*shown, event.view);
        if (part.drag != Drag::Stop) {
            return false;
        }
        focus_.setStop(part.stop);
        context_.editGradientStop();
        return true;
    }

    BLPoint GradientTool::axisPoint(const ToolEvent& event, const BLPoint& from) const {
        if ((event.keys & kmShift) == 0) {
            return event.document;
        }
        const BLPoint travel = boxhandles::steppedTravel(BLPoint(event.document.x - from.x, event.document.y - from.y));
        return BLPoint(from.x + travel.x, from.y + travel.y);
    }

    void GradientTool::moveStop(const ToolEvent& event) {
        const bool off = others_.size() >= 2 && distanceTo(*line_, event.view) > kDropPixels;
        Gradient::Stops now = others_;
        std::size_t index = (std::min)(focus_.stop(), now.size() - 1);
        if (!off) {
            GradientStop moved = *moved_;
            moved.offset = offsetAt(*line_, event.view);
            const auto after = std::upper_bound(now.begin(), now.end(), moved.offset, [](double offset, const GradientStop& stop) { return offset < stop.offset; });
            index = std::size_t(after - now.begin());
            now.insert(after, moved);
        }
        edit_.setStops(now);
        focus_.setStop(index);
    }

    void GradientTool::inputMove(const ToolEvent& event) {
        if (drag_ == Drag::None) {
            return;
        }
        travelled_ = travelled_ || distance(pointOf(event.view), pointOf(pressedAt_)) >= kDragPixels;
        if (!travelled_) {
            return;
        }
        if (drag_ == Drag::Pressed) {
            if (!startEdit()) {
                drag_ = Drag::None;
                context_.say("This shape takes no gradient here");
                return;
            }
            from_ = context_.canvas.toDocument(pressedAt_);
            drag_ = Drag::NewAxis;
        }
        switch (drag_) {
            case Drag::NewAxis:
            case Drag::End:
                to_ = axisPoint(event, from_);
                edit_.setAxis(from_, to_, focus_.across());
                break;
            case Drag::Start:
                // A radial one's start is its centre: the whole gradient moves.
                if (edit_.gradient().kind == Gradient::Kind::Radial) {
                    const BLPoint by(event.document.x - from_.x, event.document.y - from_.y);
                    to_ = BLPoint(to_.x + by.x, to_.y + by.y);
                    from_ = event.document;
                } else {
                    from_ = axisPoint(event, to_);
                }
                edit_.setAxis(from_, to_, focus_.across());
                break;
            case Drag::Aspect:
                edit_.setAspect(event.document);
                break;
            case Drag::Stop:
                moveStop(event);
                break;
            case Drag::Pressed:
            case Drag::None:
                break;
        }
        context_.canvas.style().markDirty();
    }

    void GradientTool::inputUp(const ToolEvent& event) {
        const Drag ended = drag_;
        drag_ = Drag::None;
        if (ended == Drag::Pressed && !pressChose_ && shapes().size() > 1) {
            selectShapeAt(context_, event.view, false, true);
        }
        if (ended == Drag::Pressed && !handles()) {
            context_.say(std::string("The ") + partName(focus_.part()) + " is one colour: drag on the shape to make it a gradient");
        }
        if (edit_.active()) {
            edit_.finish(ended == Drag::Stop ? "Change Gradient Stops" : ended == Drag::Aspect ? "Gradient Aspect" : "Gradient Axis");
        }
        moved_.reset();
        others_.clear();
        line_.reset();
        context_.canvas.style().markDirty();
    }

    void GradientTool::removeStop() {
        const std::optional<Handles> shown = handles();
        if (!shown) {
            return;
        }
        Gradient::Stops stops = shown->gradient.stops;
        if (stops.size() <= 2 || focus_.stop() >= stops.size()) {
            context_.say("A gradient keeps two stops");
            return;
        }
        if (!startEdit()) {
            return;
        }
        stops.erase(stops.begin() + std::ptrdiff_t(focus_.stop()));
        edit_.setStops(stops);
        edit_.finish("Delete Gradient Stop");
        focus_.setStop((std::min)(focus_.stop(), stops.size() - 1));
    }

    bool GradientTool::keyDown(const ToolKeyEvent& event) {
        if (busy()) {
            if (event.vk == vkEscape) {
                cancel();
                context_.say("Cancelled");
            }
            return true;
        }
        if (!canvasShown()) {
            return false;
        }
        if ((event.vk == vkDelete || event.vk == vkBackSpace) && event.mask == kmUndefined) {
            removeStop();
            return true;
        }
        if (event.vk == vkEscape && !context_.selection.empty()) {
            context_.selection.clear();
            context_.say("Selection cleared");
            return true;
        }
        return false;
    }

    std::optional<CursorKind> GradientTool::cursorAt(const ToolEvent& event) const {
        if (busy()) {
            return drag_ == Drag::Stop ? CursorKind::Hand : CursorKind::Cross;
        }
        if (const std::optional<Handles> shown = handles()) {
            const Part part = partAt(*shown, event.view);
            if (part.drag != Drag::None || part.line) {
                return CursorKind::Hand;
            }
        }
        return CursorKind::Cross;
    }

    std::vector<ToolOption> GradientTool::options() {
        ToolOption part;
        part.id = "gradientPart";
        part.label = "Gradient of the";
        part.kind = ToolOption::Kind::Choice;
        part.choices = {"Fill", "Stroke"};
        part.max = 1.0;
        part.get = [this] { return focus_.part() == SketchDocument::LookKind::Stroke ? 1.0 : 0.0; };
        part.set = [this](double v) { focus_.setPart(v >= 0.5 ? SketchDocument::LookKind::Stroke : SketchDocument::LookKind::Fill); };
        ToolOption several;
        several.id = "gradientAcross";
        several.label = "Several shapes";
        several.kind = ToolOption::Kind::Choice;
        several.choices = {"Each its own", "One across all"};
        several.max = 1.0;
        several.get = [this] { return focus_.across() ? 1.0 : 0.0; };
        several.set = [this](double v) { focus_.setAcross(v >= 0.5); };
        return {part, several};
    }

    void GradientTool::paintOverlay(BLContext& ctx) const {
        const std::optional<Handles> shown = handles();
        if (!shown) {
            return;
        }
        const BLRgba32 tone(Theme::argb(Theme::current().accent)), white(0xFFFFFFFFu), edge(0xFF333333u);
        const auto line = [&](const BLPoint& a, const BLPoint& b) {
            ctx.set_stroke_width(3.0);
            ctx.stroke_line(a, b, BLRgba32(0xA0000000u));
            ctx.set_stroke_width(1.5);
            ctx.stroke_line(a, b, tone);
        };
        ctx.save();
        if (shown->aspect) {
            line(shown->start, *shown->aspect);
        }
        line(shown->start, shown->end);
        const auto disc = [&](const BLPoint& at, double radius, const BLRgba32& inside) {
            ctx.fill_circle(at.x, at.y, radius, inside);
            ctx.set_stroke_width(1.5);
            ctx.stroke_circle(at.x, at.y, radius, tone);
        };
        disc(shown->start, 5.0, white);
        if (shown->aspect) {
            disc(*shown->aspect, 4.0, white);
        }
        const double half = boxhandles::kHandlePixels * 0.5;
        ctx.fill_rect(BLRect(shown->end.x - half, shown->end.y - half, half * 2.0, half * 2.0), white);
        ctx.set_stroke_width(1.5);
        ctx.stroke_rect(BLRect(shown->end.x - half, shown->end.y - half, half * 2.0, half * 2.0), tone);
        const auto marker = [&](std::size_t i) {
            const GradientStop& stop = shown->gradient.stops[i];
            const bool chosen = i == focus_.stop();
            ctx.fill_circle(shown->stops[i].x, shown->stops[i].y, 5.5, newui::Color(stop.r, stop.g, stop.b, 1.0f).toBLRgba32());
            ctx.set_stroke_width(chosen ? 2.5 : 1.0);
            ctx.stroke_circle(shown->stops[i].x, shown->stops[i].y, 5.5, chosen ? tone : edge);
        };
        for (std::size_t i = 0; i < shown->stops.size(); ++i) {
            if (i != focus_.stop()) {
                marker(i);
            }
        }
        if (focus_.stop() < shown->stops.size()) {
            marker(focus_.stop());
        }
        ctx.restore();
    }

}
