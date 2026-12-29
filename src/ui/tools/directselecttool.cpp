#include "curvy/ui/tools/directselecttool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>
#include <newui/system.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kDragPixels = 3.0;
        constexpr double kPointReach = 7.0;     // pixels, for anchors and handles
        constexpr double kSegmentReach = 5.0;
        constexpr const char* kLiveShape = "a live shape: point edits come with the edit node (PI-27)";
        constexpr const char* kNudge = "Nudge Points";

        BLRgba32 rgb(std::uint32_t value) { return BLRgba32(Theme::argb(value)); }

        std::string counted(std::size_t count) { return std::to_string(count) + (count == 1 ? " point" : " points"); }

        double inUnits(const SketchDocument& document) { return units::displayScale(Quantity::Length, document.units(), double(document.ppi())); }
    }

    void DirectSelectTool::repaint() const { context_.canvas.style().markDirty(); }

    void DirectSelectTool::look() const { picker_.look(context_.canvas.artwork()); }

    void DirectSelectTool::activate() {
        std::vector<PointSelection> kept;
        for (const PointSelection& part : context_.selection.points()) {
            if (context_.selection.contains(context_.document.itemOf(part.node))) {
                kept.push_back(part);
            }
        }
        context_.selection.setPoints(kept);
        repaint();
    }

    void DirectSelectTool::cancel() {
        session_.cancel();
        marquee_.cancel();
        drag_ = Drag::None;
        press_ = PathHit();
        hover_ = PathHit();
        repaint();
    }

    PathHit DirectSelectTool::hitAt(const Point& pt) const {
        look();
        const double zoom = double(context_.canvas.zoom());
        return picker_.hit(context_.canvas.toDocument(pt), kPointReach / zoom, kSegmentReach / zoom, context_.settings.showAllHandles);
    }

    void DirectSelectTool::sayLive() { context_.say(std::string("This is ") + kLiveShape); }

    // ---- The selection ----

    void DirectSelectTool::choose(const std::vector<PointSelection>& points) {
        context_.selection.setPoints(points);
        std::vector<NodeRef> items;
        for (const PointSelection& part : context_.selection.points()) {
            items.push_back(context_.document.itemOf(part.node));
        }
        if (!items.empty()) {
            context_.selection.replace(items);
        }
        repaint();
    }

    std::vector<PointSelection> DirectSelectTool::with(const NodeRef& node, const std::set<std::size_t>& anchors, bool add) const {
        std::vector<PointSelection> points = context_.selection.points();
        auto part = std::find_if(points.begin(), points.end(), [&node](const PointSelection& one) { return one.node == node; });
        if (part == points.end()) {
            points.push_back(PointSelection{node, {}});
            part = points.end() - 1;
        }
        for (const std::size_t anchor : anchors) {
            if (add) {
                part->anchors.insert(anchor);
            } else {
                part->anchors.erase(anchor);
            }
        }
        return points;
    }

    std::size_t DirectSelectTool::selectedCount() const {
        std::size_t count = 0;
        for (const PointSelection& part : context_.selection.points()) {
            count += part.anchors.size();
        }
        return count;
    }

    std::optional<BLBox> DirectSelectTool::selectedBox(bool stored) const {
        look();
        std::optional<BLBox> box;
        for (const PointSelection& part : context_.selection.points()) {
            const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
            if (!shape || (stored && !shape->stored)) {
                continue;
            }
            if (const std::optional<BLBox> one = shape->boxOf(part.anchors)) {
                box = box ? BLBox(std::min(box->x0, one->x0), std::min(box->y0, one->y0), std::max(box->x1, one->x1), std::max(box->y1, one->y1)) : *one;
            }
        }
        return box;
    }

    std::optional<std::pair<std::shared_ptr<const PathShape>, PathPoints::Place>> DirectSelectTool::single() const {
        if (selectedCount() != 1) {
            return std::nullopt;
        }
        look();
        const PointSelection& part = context_.selection.points().front();
        const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
        const std::optional<PathPoints::Place> place = shape && shape->stored ? shape->points.find(*part.anchors.begin()) : std::nullopt;
        return place ? std::make_optional(std::make_pair(shape, *place)) : std::nullopt;
    }

    // ---- The pointer ----

    bool DirectSelectTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        cancel();
        pointer_ = pressView_ = event.view;
        pointerSeen_ = true;
        pressAt_ = event.document;
        delta_ = BLPoint(0.0, 0.0);
        alt_ = (event.keys & kmAlt) != 0;
        deselectOnUp_ = aloneOnUp_ = false;
        press_ = hitAt(event.view);
        drag_ = Drag::Pressed;
        const bool shift = (event.keys & kmShift) != 0;
        if (press_.kind == PathHit::Kind::Handle) {
            return true;
        }
        if (press_.kind != PathHit::Kind::None) {
            const std::set<std::size_t> anchors = press_.anchors();
            const std::set<std::size_t>* chosen = selectedOn(context_.selection.points(), press_.shape->node);
            const bool already = chosen != nullptr && std::includes(chosen->begin(), chosen->end(), anchors.begin(), anchors.end());
            if (already) {
                deselectOnUp_ = shift;
                aloneOnUp_ = !shift && selectedCount() > anchors.size();
            } else {
                choose(shift ? with(press_.shape->node, anchors, true) : std::vector<PointSelection>{{press_.shape->node, anchors}});
            }
            context_.say(press_.shape->stored ? counted(selectedCount()) + " selected" : std::string("This is ") + kLiveShape);
            return true;
        }
        if (shift) {
            return true;   // a marquee that adds, or nothing
        }
        // A fill shows the anchors of its shape; empty canvas lets go of everything.
        const std::optional<ShapeHit> fill = pickableShapeAt(context_, event.view);
        const std::shared_ptr<const PathShape> shape =
            fill && !context_.selection.isShapeKeyLocked(fill->key) ? picker_.shape(context_.document.nodeForShapeKey(fill->key)) : nullptr;
        context_.selection.clearPoints();
        if (shape) {
            context_.selection.set(shape->item);
            context_.say(shape->stored ? context_.document.itemLabel(shape->item) : std::string("This is ") + kLiveShape);
        } else {
            context_.selection.clear();
        }
        repaint();
        return true;
    }

    void DirectSelectTool::beginDrag(const ToolEvent& event) {
        const bool shift = (event.keys & kmShift) != 0;
        if (press_.kind == PathHit::Kind::None) {
            drag_ = Drag::Marquee;
            marquee_.begin(Marquee::Shape::Rectangle, pressView_, RegionMode::Inside, shift ? SelectionModel::Combine::Add : SelectionModel::Combine::Replace, false);
            return;
        }
        std::vector<NodeRef> nodes = {press_.shape->node};
        Drag next = Drag::Bending;
        if (press_.kind == PathHit::Kind::Handle) {
            next = Drag::Handle;
        } else if (press_.kind == PathHit::Kind::Anchor) {
            const PathAnchor& anchor = press_.shape->points.anchor(press_.place);
            next = alt_ && !anchor.hasIn() && !anchor.hasOut() ? Drag::Pulling : Drag::Moving;
            if (next == Drag::Moving) {
                for (const PointSelection& part : context_.selection.points()) {
                    nodes.push_back(part.node);
                }
            }
        }
        if (!press_.shape->stored || !session_.begin(nodes)) {
            sayLive();
            cancel();
            return;
        }
        drag_ = next;
    }

    void DirectSelectTool::moveSelected(double dx, double dy) {
        const std::vector<PointSelection>& points = context_.selection.points();
        session_.preview([&](const PathShape& shape, PathPoints& edited) {
            if (const std::set<std::size_t>* anchors = selectedOn(points, shape.node)) {
                const BLPoint by = shape.inside(dx, dy);
                edited.move(*anchors, by.x, by.y);
            }
        });
    }

    void DirectSelectTool::updateDrag(const ToolEvent& event) {
        const bool shift = (event.keys & kmShift) != 0;
        BLPoint travel(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        if (shift && drag_ == Drag::Moving) {
            travel = boxhandles::steppedTravel(travel);
        }
        const PathPoints::Place place = press_.place;
        // Where a handle goes: Shift turns it in steps of 45 degrees about its anchor.
        const auto handleEnd = [&](const PathShape& shape) {
            const BLPoint anchor = shape.shown(shape.points.anchor(place).at);
            BLPoint reach(press_.at.x + travel.x - anchor.x, press_.at.y + travel.y - anchor.y);
            if (shift) {
                reach = boxhandles::steppedTravel(reach);
            }
            return shape.pointInside(BLPoint(anchor.x + reach.x, anchor.y + reach.y));
        };
        delta_ = travel;
        switch (drag_) {
            case Drag::Moving:
                moveSelected(travel.x, travel.y);
                break;
            case Drag::Handle:
                session_.preview([&](const PathShape& shape, PathPoints& edited) { edited.moveHandle(place, press_.out, handleEnd(shape), alt_); });
                break;
            case Drag::Pulling:
                session_.preview([&](const PathShape& shape, PathPoints& edited) { edited.pullHandles(place, handleEnd(shape)); });
                break;
            case Drag::Bending:
                session_.preview([&](const PathShape& shape, PathPoints& edited) {
                    const BLPoint by = shape.inside(travel.x, travel.y);
                    edited.bend(place.first, press_.segment, press_.t, by.x, by.y);
                });
                break;
            case Drag::Marquee:
                marquee_.moveTo(event.view);
                break;
            default:
                break;
        }
        repaint();
    }

    void DirectSelectTool::inputMove(const ToolEvent& event) {
        pointer_ = event.view;
        pointerSeen_ = true;
        if (drag_ == Drag::None || drag_ == Drag::Scrubbing) {
            const bool alt = (event.keys & kmAlt) != 0;
            const PathHit before = hover_;
            hover_ = context_.documentOpen() && !context_.graphShown() && !context_.menuOpen() ? hitAt(event.view) : PathHit();
            if (alt != alt_ || hover_.kind != PathHit::Kind::None || before.kind != PathHit::Kind::None) {
                alt_ = alt;
                repaint();
            }
            return;
        }
        if (drag_ == Drag::Pressed) {
            if (std::hypot(double(event.view.x) - pressView_.x, double(event.view.y) - pressView_.y) <= kDragPixels) {
                return;
            }
            beginDrag(event);
        }
        updateDrag(event);
    }

    void DirectSelectTool::inputUp(const ToolEvent& event) {
        if (event.secondary || drag_ == Drag::None || drag_ == Drag::Scrubbing) {
            return;
        }
        if (drag_ == Drag::Pressed) {
            if (deselectOnUp_) {
                choose(with(press_.shape->node, press_.anchors(), false));
            } else if (aloneOnUp_) {
                choose({{press_.shape->node, press_.anchors()}});
            }
        } else if (drag_ == Drag::Marquee) {
            updateDrag(event);
            finishMarquee();
        } else {
            updateDrag(event);
            const char* step = drag_ == Drag::Moving ? "Move Points" : drag_ == Drag::Handle ? (alt_ ? "Break Handle" : "Move Handle") : drag_ == Drag::Pulling ? "Pull Handles" : "Bend Segment";
            if (session_.commit(step)) {
                context_.say(step);
            }
        }
        drag_ = Drag::None;
        press_ = PathHit();
        hover_ = hitAt(event.view);
        repaint();
    }

    void DirectSelectTool::finishMarquee() {
        const std::vector<Point> outline = marquee_.outline();
        const bool adds = marquee_.how() == SelectionModel::Combine::Add;
        marquee_.cancel();
        if (outline.size() < 3) {
            return;
        }
        const BLPoint a = context_.canvas.toDocument(outline[0]), b = context_.canvas.toDocument(outline[2]);
        look();
        std::vector<PointSelection> taken = picker_.inside(BLBox(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)));
        if (adds) {
            for (const PointSelection& part : context_.selection.points()) {
                const auto same = std::find_if(taken.begin(), taken.end(), [&part](const PointSelection& one) { return one.node == part.node; });
                if (same == taken.end()) {
                    taken.push_back(part);
                } else {
                    same->anchors.insert(part.anchors.begin(), part.anchors.end());
                }
            }
        }
        choose(taken);
        context_.say(counted(selectedCount()) + " selected");
    }

    std::optional<CursorKind> DirectSelectTool::cursorAt(const ToolEvent&) const {
        if (hover_.kind != PathHit::Kind::None && hover_.shape->stored) {
            return CursorKind::SizeAll;
        }
        return std::nullopt;
    }

    // ---- Keys ----

    bool DirectSelectTool::keyUp(const ToolKeyEvent& event) {
        if (event.vk == vkAlt && drag_ == Drag::None && alt_) {
            alt_ = false;
            repaint();
        }
        return false;
    }

    bool DirectSelectTool::keyDown(const ToolKeyEvent& event) {
        if (!context_.documentOpen() || context_.graphShown()) {
            return false;
        }
        if (event.vk == vkAlt && drag_ == Drag::None && !alt_) {
            alt_ = true;
            repaint();
            return false;
        }
        if (event.vk == vkEscape && event.mask == kmUndefined) {
            if (busy()) {
                cancel();
                context_.say("Cancelled");
                return true;
            }
            if (context_.selection.points().empty() && context_.selection.empty()) {
                return false;
            }
            context_.selection.clearPoints();
            context_.selection.clear();
            context_.say("Selection cleared");
            repaint();
            return true;
        }
        if (busy()) {
            return true;
        }
        if (event.vk == vkDelete || event.vk == vkBackSpace) {
            if (context_.selection.points().empty()) {
                context_.say("No point is selected to delete");
                return true;
            }
            deletePoints();
            return true;
        }
        const int dx = event.vk == vkLeftArrow ? -1 : event.vk == vkRightArrow ? 1 : 0;
        const int dy = event.vk == vkUpArrow ? -1 : event.vk == vkDownArrow ? 1 : 0;
        if ((dx != 0 || dy != 0) && !context_.selection.points().empty()) {
            nudge(dx, dy, (event.mask & kmShift) != 0);
            return true;
        }
        return false;
    }

    bool DirectSelectTool::nudge(int dx, int dy, bool large) {
        const std::vector<PointSelection> points = context_.selection.points();
        if (points.empty()) {
            return false;
        }
        if (!session_.begin(points)) {
            sayLive();
            return false;
        }
        UndoStack& stack = context_.document.undoStack();
        const double now = performanceNowSeconds();
        const bool inRun = nudgeDepth_ == stack.depth() && !stack.canRedo() && stack.canUndo() && stack.undoDescription() == kNudge &&
                           now - nudgeTime_ <= 1.0 && points == nudged_;
        const std::size_t mark = inRun ? nudgeMark_ : stack.depth();
        const double step = context_.settings.nudgeDistance * (large ? 10.0 : 1.0);
        moveSelected(dx * step, dy * step);
        if (!session_.commit(kNudge)) {
            return false;
        }
        if (inRun) {
            stack.mergeSince(mark, kNudge);
        }
        nudgeMark_ = mark;
        nudgeDepth_ = stack.depth();
        nudgeTime_ = now;
        nudged_ = points;
        repaint();
        return true;
    }

    bool DirectSelectTool::deletePoints() {
        const std::vector<PointSelection> points = context_.selection.points();
        if (points.empty()) {
            return false;
        }
        std::size_t deleted = 0;
        try {
            deleted = deletePathPoints(context_.document, points);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        if (deleted == 0) {
            sayLive();
            return false;
        }
        context_.selection.clearPoints();
        hover_ = PathHit();
        context_.say("Deleted " + counted(deleted));
        repaint();
        return true;
    }

    void DirectSelectTool::setType(PointType type) {
        const std::vector<PointSelection> points = context_.selection.points();
        if (!session_.begin(points)) {
            sayLive();
            return;
        }
        session_.preview([&](const PathShape& shape, PathPoints& edited) {
            for (const std::size_t anchor : *selectedOn(points, shape.node)) {
                if (const std::optional<PathPoints::Place> place = edited.find(anchor)) {
                    edited.setType(*place, type);
                }
            }
        });
        session_.commit("Change Point Type");
        repaint();
    }

    // ---- The card ----

    std::string DirectSelectTool::optionsNote() const {
        const std::size_t count = selectedCount();
        return count == 0 ? "No point selected" : counted(count) + " selected";
    }

    ToolOption DirectSelectTool::position(const std::string& id, const std::string& label, bool isX) {
        const auto value = [this, isX]() -> std::optional<double> {
            const std::optional<BLBox> box = selectedBox(true);
            return box ? std::make_optional(isX ? box->x0 : box->y0) : std::nullopt;
        };
        ToolOption option;
        option.id = id;
        option.label = label;
        option.kind = ToolOption::Kind::Text;
        option.enabled = [value] { return value().has_value(); };
        option.text = [this, value] {
            const std::optional<double> now = value();
            return now ? sizetext::format(context_.document, *now) : std::string();
        };
        const auto moveTo = [this, isX](double from, double to) { moveSelected(isX ? to - from : 0.0, isX ? 0.0 : to - from); };
        option.setText = [this, value, moveTo](const std::string& typed) {
            const std::optional<double> now = value();
            double wanted = 0.0;
            if (!now || !sizetext::parseSigned(context_.document, typed, wanted)) {
                context_.say("'" + typed + "' is not a length");
                return false;
            }
            if (typed != sizetext::format(context_.document, *now) && session_.begin(context_.selection.points())) {
                moveTo(*now, wanted);
                session_.commit("Move Points");
                repaint();
            }
            return true;
        };
        option.scrubUnit = 1.0;
        option.scrubBegin = [this, value](double& shown) {
            const std::optional<double> now = value();
            if (!now || busy() || !session_.begin(context_.selection.points())) {
                return false;
            }
            drag_ = Drag::Scrubbing;
            scrubFrom_ = *now;
            shown = *now * inUnits(context_.document);
            return true;
        };
        option.scrubChange = [this, moveTo](double shown) {
            moveTo(scrubFrom_, shown / inUnits(context_.document));
            repaint();
        };
        option.scrubEnd = [this](bool changed) {
            if (changed) {
                session_.commit("Move Points");
            }
            cancel();
        };
        return option;
    }

    std::optional<double> DirectSelectTool::lengthOf(bool out) const {
        const auto found = single();
        if (!found) {
            return std::nullopt;
        }
        const PathAnchor& anchor = found->first->points.anchor(found->second);
        if (!(out ? anchor.hasOut() : anchor.hasIn())) {
            return std::nullopt;
        }
        const BLPoint at = found->first->shown(anchor.at), end = found->first->shown(out ? anchor.out : anchor.in);
        return std::hypot(end.x - at.x, end.y - at.y);
    }

    void DirectSelectTool::setLength(bool out, double length) {
        session_.preview([&](const PathShape& shape, PathPoints& edited) {
            const std::optional<PathPoints::Place> place = edited.find(*context_.selection.points().front().anchors.begin());
            if (!place || length <= 0.0) {
                return;
            }
            const PathAnchor& anchor = edited.anchor(*place);
            const BLPoint handle = out ? anchor.out : anchor.in, at = shape.shown(anchor.at), end = shape.shown(handle);
            const double shown = std::hypot(end.x - at.x, end.y - at.y);
            if (shown > 0.0) {
                edited.setHandleLength(*place, out, std::hypot(handle.x - anchor.at.x, handle.y - anchor.at.y) * length / shown);
            }
        });
    }

    ToolOption DirectSelectTool::handleLength(const std::string& id, const std::string& label, bool out) {
        ToolOption option;
        option.id = id;
        option.label = label;
        option.kind = ToolOption::Kind::Text;
        option.enabled = [this, out] { return lengthOf(out).has_value(); };
        option.text = [this, out] {
            const std::optional<double> now = lengthOf(out);
            return now ? sizetext::format(context_.document, *now) : std::string();
        };
        option.setText = [this, out](const std::string& typed) {
            const std::optional<double> now = lengthOf(out);
            double wanted = 0.0;
            if (!now || !sizetext::parse(context_.document, typed, wanted)) {
                context_.say("'" + typed + "' is not a length");
                return false;
            }
            if (typed != sizetext::format(context_.document, *now) && session_.begin(context_.selection.points())) {
                setLength(out, wanted);
                session_.commit("Handle Length");
                repaint();
            }
            return true;
        };
        option.scrubUnit = 1.0;
        option.scrubBegin = [this, out](double& shown) {
            const std::optional<double> now = lengthOf(out);
            if (!now || busy() || !session_.begin(context_.selection.points())) {
                return false;
            }
            drag_ = Drag::Scrubbing;
            shown = *now * inUnits(context_.document);
            return true;
        };
        option.scrubChange = [this, out](double shown) {
            setLength(out, std::max(shown / inUnits(context_.document), 0.01));
            repaint();
        };
        option.scrubEnd = [this](bool changed) {
            if (changed) {
                session_.commit("Handle Length");
            }
            cancel();
        };
        return option;
    }

    std::vector<ToolOption> DirectSelectTool::options() {
        ToolOption type;
        type.id = "pointType";
        type.label = "Point type";
        type.kind = ToolOption::Kind::Choice;
        type.choices = {"Corner", "Smooth", "Symmetric", "-"};   // the last: none selected, or of several types
        type.resets = false;
        type.enabled = [this] { return selectedBox(true).has_value(); };
        type.get = [this] {
            look();
            std::optional<PointType> found;
            for (const PointSelection& part : context_.selection.points()) {
                const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
                for (const std::size_t anchor : part.anchors) {
                    const std::optional<PathPoints::Place> place = shape && shape->stored ? shape->points.find(anchor) : std::nullopt;
                    if (place && found && *found != shape->points.anchor(*place).type) {
                        return 3.0;
                    }
                    if (place) {
                        found = shape->points.anchor(*place).type;
                    }
                }
            }
            return found ? double(int(*found)) : 3.0;
        };
        type.set = [this](double value) {
            if (value < 3.0) {
                setType(PointType(int(value)));
            }
        };
        ToolOption handles;
        handles.id = "allHandles";
        handles.label = "Show every handle";
        handles.kind = ToolOption::Kind::Toggle;
        handles.get = [this] { return context_.settings.showAllHandles ? 1.0 : 0.0; };
        handles.set = [this](double value) {
            context_.settings.showAllHandles = value >= 0.5;
            context_.saveSettings();
            repaint();
        };
        return {position("pointX", "X", true), position("pointY", "Y", false), type, handleLength("handleIn", "In handle", false),
                handleLength("handleOut", "Out handle", true), handles};
    }

    // ---- The overlay ----

    std::string DirectSelectTool::badge() const {
        switch (drag_) {
            case Drag::Moving:
            case Drag::Bending:
                return "dx " + sizetext::format(context_.document, delta_.x) + "  dy " + sizetext::format(context_.document, delta_.y);
            case Drag::None:
                break;
            default:
                return std::string();
        }
        if (hover_.kind == PathHit::Kind::None) {
            return std::string();
        }
        if (!hover_.shape->stored) {
            return kLiveShape;
        }
        if (hover_.kind == PathHit::Kind::Handle) {
            return alt_ ? "break handle" : "handle";
        }
        if (hover_.kind == PathHit::Kind::Segment) {
            return "bend";
        }
        const PathAnchor& anchor = hover_.shape->points.anchor(hover_.place);
        return alt_ && !anchor.hasIn() && !anchor.hasOut() ? "pull handles" : "move point";
    }

    void DirectSelectTool::paintOverlay(BLContext& ctx) const {
        if (!context_.documentOpen() || context_.graphShown() || !context_.canvas.canEditArtwork()) {
            return;
        }
        look();
        const Theme& theme = Theme::current();
        const BLRgba32 accent = rgb(theme.accent), paper = rgb(theme.onAccent);
        const Rect client = context_.canvas.getClientBounds();
        const auto seen = [&client](const BLPoint& p) {
            return p.x > client.left() - 8.0 && p.x < client.right() + 8.0 && p.y > client.top() - 8.0 && p.y < client.bottom() + 8.0;
        };
        const auto view = [this](const PathShape& shape, const BLPoint& at) { return context_.canvas.toView(shape.shown(at)); };
        std::vector<std::shared_ptr<const PathShape>> shapes = picker_.active();
        if (hover_.kind != PathHit::Kind::None && drag_ == Drag::None) {
            const std::shared_ptr<const PathShape> hovered = picker_.shape(hover_.shape->node);
            if (hovered && std::find(shapes.begin(), shapes.end(), hovered) == shapes.end()) {
                shapes.push_back(hovered);
            }
        }
        for (const std::shared_ptr<const PathShape>& shape : shapes) {
            BLPath outline;
            for (const PathContour& contour : shape->points.contours()) {
                for (std::size_t s = 0; s < contour.segmentCount(); ++s) {
                    BLPoint curve[4];
                    contour.curve(s, curve);
                    if (s == 0) {
                        outline.move_to(view(*shape, curve[0]));
                    }
                    outline.cubic_to(view(*shape, curve[1]), view(*shape, curve[2]), view(*shape, curve[3]));
                }
                if (contour.closed) {
                    outline.close();
                }
            }
            ctx.set_stroke_width(1.0);
            ctx.stroke_path(outline, accent);
            for (const auto& [place, out] : picker_.handles(*shape, context_.settings.showAllHandles)) {
                const PathAnchor& anchor = shape->points.anchor(place);
                const BLPoint from = view(*shape, anchor.at), to = view(*shape, out ? anchor.out : anchor.in);
                if (!seen(from) && !seen(to)) {
                    continue;
                }
                ctx.stroke_line(from, to, accent);
                ctx.fill_circle(BLCircle(to.x, to.y, 3.5), shape->stored ? accent : paper);
                ctx.stroke_circle(BLCircle(to.x, to.y, 3.5), accent);
            }
            const std::set<std::size_t>* chosen = selectedOn(context_.selection.points(), shape->node);
            std::size_t number = 0;
            for (const PathContour& contour : shape->points.contours()) {
                for (const PathAnchor& anchor : contour.anchors) {
                    const bool selected = chosen != nullptr && chosen->count(number++) != 0;
                    const BLPoint at = view(*shape, anchor.at);
                    if (!seen(at)) {
                        continue;
                    }
                    const double half = selected ? 4.0 : 3.0;
                    const BLRect box(at.x - half, at.y - half, half * 2.0, half * 2.0);
                    // Corners are squares, smooth and symmetric anchors circles; a live shape's are hollow.
                    BLPath mark;
                    if (anchor.type == PointType::Corner) {
                        mark.add_rect(box);
                    } else {
                        mark.add_circle(BLCircle(at.x, at.y, half + 0.5));
                    }
                    if (shape->stored) {
                        ctx.fill_path(mark, selected ? accent : paper);
                    }
                    ctx.set_stroke_width(selected && !shape->stored ? 2.0 : 1.0);
                    ctx.stroke_path(mark, accent);
                    ctx.set_stroke_width(1.0);
                }
            }
        }
        if (drag_ == Drag::None && hover_.kind == PathHit::Kind::Segment) {
            const BLPoint at = context_.canvas.toView(hover_.at);
            ctx.fill_circle(BLCircle(at.x, at.y, 3.5), rgb(theme.highlight));
        }
        if (drag_ == Drag::Marquee) {
            const std::vector<Point> corners = marquee_.outline();
            const BLRect box(std::min(corners[0].x, corners[2].x), std::min(corners[0].y, corners[2].y), std::abs(corners[2].x - corners[0].x),
                             std::abs(corners[2].y - corners[0].y));
            ctx.fill_rect(box, BLRgba32((0x33u << 24) | (theme.accent & 0xFFFFFFu)));
            ctx.stroke_rect(box, accent);
        }
        if (pointerSeen_) {
            boxhandles::paintReadout(ctx, badge(), BLPoint(double(pointer_.x), double(pointer_.y)));
        }
    }

}
