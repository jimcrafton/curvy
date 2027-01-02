#include "curvy/ui/tools/pentool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/pathoverlay.h"
#include "curvy/ui/tools/shapetool.h"
#include "curvy/ui/tools/snapmark.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kDragPixels = 3.0;
        constexpr double kPointReach = 7.0;     // pixels
        constexpr double kSegmentReach = 5.0;
        constexpr double kSamePixels = 1.0;     // an anchor nearer the last one than this is the same
        constexpr const char* kTitle = "Path";
        constexpr const char* kPlacing = "Drag pulls the handle: Shift 45\xC2\xB0, Alt breaks it, Space moves the point";
        constexpr const char* kDrawing = "Click a corner, drag a smooth point; the first point closes, Enter ends, Backspace takes back a point";

        BLPoint apply(const jitnodes::Matrix2D& m, const BLPoint& p) {
            const auto [x, y] = m.apply(p.x, p.y);
            return BLPoint(x, y);
        }

        BLPoint mirrored(const BLPoint& p, const BLPoint& about) { return BLPoint(2.0 * about.x - p.x, 2.0 * about.y - p.y); }

        BLRgba32 colorOf(const Color& c) {
            const auto channel = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
            return BLRgba32(channel(c.r), channel(c.g), channel(c.b), channel(c.a));
        }

        bool isEnd(const PathHit& hit) {
            const PathContour& contour = hit.shape->points.contours()[hit.place.first];
            return !contour.closed && (hit.place.second == 0 || hit.place.second + 1 == contour.anchors.size());
        }

        PathEnd endOf(const PathHit& hit) { return PathEnd{hit.shape->node, hit.place.first, hit.place.second != 0}; }

        const char* badgeOf(PenTool::Action action) {
            switch (action) {
                case PenTool::Action::Close: return "close";
                case PenTool::Action::Join: return "join";
                case PenTool::Action::Continue: return "continue";
                case PenTool::Action::AddPoint: return "add point";
                case PenTool::Action::DeletePoint: return "delete point";
                case PenTool::Action::Convert: return "convert";
                case PenTool::Action::Live: return "make path";
                default: return "";
            }
        }

        const char* hintOf(PenTool::Action action) {
            switch (action) {
                case PenTool::Action::Close: return "The first point: a click closes the path";
                case PenTool::Action::Join: return "The end of another path: a click joins the two";
                case PenTool::Action::Continue: return "End point: a click draws on from it";
                case PenTool::Action::AddPoint: return "A click adds a point here";
                case PenTool::Action::DeletePoint: return "A click deletes this point (Alt converts it)";
                case PenTool::Action::Convert: return "A click makes it a corner or smooth, a drag pulls its handles out";
                default: return nullptr;
            }
        }
    }

    void PenTool::repaint() const { context_.canvas.style().markDirty(); }

    void PenTool::look() const { picker_.look(context_.canvas.artwork()); }

    // ---- What is under the pointer ----

    PenTool::Aim PenTool::aimAt(const Point& pt, bool alt) const {
        Aim aim;
        look();
        const double zoom = double(context_.canvas.zoom());
        const BLPoint at = context_.canvas.toDocument(pt);
        if (drawing() && !from_ && drawn_.size() >= 2) {
            const BLPoint first = drawn_.front().at;
            if (std::hypot(first.x - at.x, first.y - at.y) * zoom <= kPointReach) {
                aim.action = Action::Close;
                aim.at = first;
                return aim;
            }
        }
        aim.hit = picker_.hitPath(at, kPointReach / zoom, kSegmentReach / zoom);
        aim.at = aim.hit.at;
        if (aim.hit.kind == PathHit::Kind::None) {
            return aim;
        }
        const bool anchor = aim.hit.kind == PathHit::Kind::Anchor, stored = aim.hit.shape->stored;
        // A shape is selected by its object or by a node inside it.
        const std::vector<NodeRef>& items = context_.selection.items();
        const bool chosen = std::any_of(items.begin(), items.end(), [&](const NodeRef& item) { return context_.document.itemOf(item) == aim.hit.shape->item; });
        if (drawing()) {
            if (anchor && stored && isEnd(aim.hit)) {
                const PathEnd end = endOf(aim.hit);
                const bool same = from_ && end.node == from_->node && end.contour == from_->contour;
                if (!same) {
                    aim.action = Action::Join;
                } else if (end.last != from_->last) {
                    aim.action = Action::Close;
                }
            }
        } else if (!stored) {
            aim.action = chosen ? Action::Live : Action::Place;
        } else if (anchor && alt) {
            aim.action = Action::Convert;
        } else if (anchor && isEnd(aim.hit)) {
            aim.action = Action::Continue;
        } else if (chosen) {
            aim.action = anchor ? Action::DeletePoint : Action::AddPoint;
        }
        if (aim.action == Action::Place) {
            aim.hit = PathHit();
        }
        return aim;
    }

    BLPoint PenTool::placed(const ToolEvent& event) {
        snap_ = SnapResult();
        const double zoom = double(context_.canvas.zoom());
        const bool free = (event.keys & kmCtrl) != 0;
        if (drawing() && (event.keys & kmShift) != 0) {
            const BLPoint from = drawn_.back().at;
            const BLPoint travel = boxhandles::steppedTravel(BLPoint(event.document.x - from.x, event.document.y - from.y));
            const BLPoint at(from.x + travel.x, from.y + travel.y);
            const double length = std::hypot(travel.x, travel.y);
            if (free || length <= 0.0) {
                return at;
            }
            snap_ = snapper_.snapOnRay(from, BLPoint(travel.x / length, travel.y / length), at, zoom);
            return snap_.point;
        }
        if (free) {
            return event.document;
        }
        std::vector<BLPoint> own;
        for (const PathAnchor& anchor : drawn_) {
            own.push_back(anchor.at);
        }
        snap_ = snapper_.snapAligned(event.document, zoom, own);
        return snap_.point;
    }

    void PenTool::hover(const ToolEvent& event) {
        const bool open = context_.documentOpen() && !context_.graphShown() && !context_.menuOpen();
        hover_ = open ? aimAt(event.view, (event.keys & kmAlt) != 0) : Aim();
        next_ = placed(event);
        if (hover_.action != Action::Place) {
            snap_ = SnapResult();
            next_ = hover_.at;
        }
        // A pointer that rests where the last edit was made leaves what was said about it.
        const bool rests = std::hypot(double(event.view.x) - pressView_.x, double(event.view.y) - pressView_.y) <= kDragPixels;
        if (hover_.action != told_ && !rests) {
            told_ = hover_.action;
            if (hover_.action == Action::Live) {
                context_.say(std::string("A click asks to make it a path: this is ") + liveShapeHint);
            } else if (const char* hint = hintOf(hover_.action)) {
                context_.say(hint);
            } else if (drawing()) {
                context_.say(kDrawing);
            }
        }
        repaint();
    }

    // ---- The pointer ----

    bool PenTool::targetOpen() {
        const NodeRef planned = context_.document.drawingTarget(context_.selection, false);
        if (planned.valid() && context_.document.itemLocked(planned)) {
            context_.say("'" + context_.document.node(planned).name() + "' is locked: unlock it to draw in it");
            return false;
        }
        return true;
    }

    bool PenTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        if (gesture_ != Gesture::None) {
            return true;
        }
        seen_ = event;
        pointerSeen_ = true;
        pressView_ = event.view;
        last_ = event.document;
        moved_ = broken_ = false;
        endHandle_.reset();
        press_ = aimAt(event.view, (event.keys & kmAlt) != 0);
        told_ = Action::Place;
        switch (press_.action) {
            case Action::Place: {
                if (!drawing() && !targetOpen()) {
                    break;
                }
                PathAnchor anchor;
                anchor.at = anchor.in = anchor.out = placed(event);
                const double zoom = double(context_.canvas.zoom());
                if (drawing() && std::hypot(anchor.at.x - drawn_.back().at.x, anchor.at.y - drawn_.back().at.y) * zoom < kSamePixels) {
                    break;
                }
                drawn_.push_back(anchor);
                gesture_ = Gesture::Placing;
                context_.say(kPlacing);
                break;
            }
            case Action::Continue: {
                const PathAnchor& end = press_.hit.shape->points.anchor(press_.hit.place);
                from_ = endOf(press_.hit);
                PathAnchor anchor;
                anchor.at = anchor.out = press_.at;
                anchor.in = press_.hit.shape->shown(from_->last ? end.in : end.out);
                anchor.type = end.type;
                context_.selection.selectNodes({press_.hit.shape->item}, SelectionModel::Combine::Replace);
                drawn_ = {anchor};
                gesture_ = Gesture::Starting;
                context_.say(kDrawing);
                break;
            }
            case Action::Close:
            case Action::Join:
                gesture_ = Gesture::Ending;
                break;
            case Action::Convert:
                gesture_ = Gesture::Converting;
                break;
            case Action::AddPoint:
                addPoint(press_.hit);
                break;
            case Action::DeletePoint:
                deletePoint(press_.hit);
                break;
            case Action::Live:
                gesture_ = Gesture::Asking;
                break;
        }
        hover_ = Aim();
        repaint();
        return true;
    }

    bool PenTool::eraserDown(const ToolEvent& event) {
        if (busy()) {
            context_.say("Finish the path first (Enter); Backspace takes back its last point");
            return true;
        }
        look();
        const double zoom = double(context_.canvas.zoom());
        const PathHit hit = picker_.hitPath(context_.canvas.toDocument(event.view), kPointReach / zoom, 0.0);
        if (hit.kind != PathHit::Kind::Anchor) {
            context_.say("The eraser end deletes the point it touches");
        } else if (!hit.shape->stored) {
            context_.say(std::string("This is ") + liveShapeHint);
        } else {
            pressView_ = event.view;
            deletePoint(hit);
            hover_ = Aim();
            repaint();
        }
        return true;
    }

    bool PenTool::inputDoubleClick(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        // The first press of the two has placed the last anchor. Between drawings the second does nothing: it would undo what the first did.
        if (drawing()) {
            complete(std::nullopt);
        }
        return true;
    }

    BLPoint PenTool::handleEnd(const ToolEvent& event, const BLPoint& anchor) {
        const bool shift = (event.keys & kmShift) != 0;
        BLPoint reach(event.document.x - anchor.x, event.document.y - anchor.y);
        if (shift) {
            reach = boxhandles::steppedTravel(reach);
        }
        const BLPoint end(anchor.x + reach.x, anchor.y + reach.y);
        snap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return end;
        }
        std::vector<BLPoint> others;
        for (const PathAnchor& each : drawn_) {
            if (std::hypot(each.at.x - anchor.x, each.at.y - anchor.y) > 1e-6) {
                others.push_back(each.at);
            }
        }
        snap_ = snapper_.snapHandle(anchor, end, shift, double(context_.canvas.zoom()), others);
        return snap_.snapped() ? snap_.point : end;
    }

    void PenTool::drag(const ToolEvent& event) {
        const BLPoint travel(event.document.x - last_.x, event.document.y - last_.y);
        last_ = event.document;
        if (!moved_ && std::hypot(double(event.view.x) - pressView_.x, double(event.view.y) - pressView_.y) <= kDragPixels) {
            return;
        }
        moved_ = true;
        const bool alt = (event.keys & kmAlt) != 0;
        if (!hold_ && gesture_ != Gesture::Asking && press_.hit.kind == PathHit::Kind::Anchor) {
            // The anchor whose handle this is, in a path of the document, does not attract it.
            hold_.emplace(context_.snaps, std::vector<NodeRef>(), std::vector<ArtworkSnaps::Moving>{{*press_.hit.shape, press_.hit.anchors()}});
        }
        const auto handleAbout = [&](const BLPoint& anchor) { return handleEnd(event, anchor); };
        switch (gesture_) {
            case Gesture::Placing: {
                PathAnchor& anchor = drawn_.back();
                if (space_) {
                    for (BLPoint* point : {&anchor.at, &anchor.in, &anchor.out}) {
                        *point = BLPoint(point->x + travel.x, point->y + travel.y);
                    }
                    snap_ = SnapResult();
                    break;
                }
                broken_ = broken_ || alt;
                anchor.out = handleAbout(anchor.at);
                anchor.type = broken_ ? PointType::Corner : PointType::Symmetric;
                if (!broken_) {
                    anchor.in = mirrored(anchor.out, anchor.at);
                }
                break;
            }
            case Gesture::Starting:
                drawn_.back().out = handleAbout(drawn_.back().at);
                break;
            case Gesture::Ending:
                endHandle_ = mirrored(handleAbout(press_.at), press_.at);
                break;
            case Gesture::Converting:
                if (session_.active() || session_.begin(std::vector<NodeRef>{press_.hit.shape->node})) {
                    const BLPoint end = handleAbout(press_.at);
                    session_.preview([&](const PathShape& shape, PathPoints& points) { points.pullHandles(press_.hit.place, shape.pointInside(end)); });
                }
                break;
            default:
                break;
        }
    }

    void PenTool::inputMove(const ToolEvent& event) {
        seen_ = event;
        pointerSeen_ = true;
        if (gesture_ == Gesture::None) {
            hover(event);
            return;
        }
        drag(event);
        repaint();
    }

    void PenTool::inputUp(const ToolEvent& event) {
        if (event.secondary || gesture_ == Gesture::None) {
            return;
        }
        drag(event);
        hold_.reset();
        const Gesture ended = gesture_;
        gesture_ = Gesture::None;
        if (ended == Gesture::Asking) {
            const PathHit hit = press_.hit;
            press_ = hover_ = Aim();
            editLive(hit, (event.keys & kmAlt) != 0);
        } else if (ended == Gesture::Ending) {
            complete(press_);
        } else if (ended == Gesture::Converting) {
            if (moved_) {
                const bool pulled = session_.commit("Pull Handles");
                if (pulled || !session_.refusal().empty()) {
                    context_.say(pulled ? "Pull Handles" : session_.refusal());
                }
            } else {
                convert(press_.hit);
            }
        } else {
            context_.say(kDrawing);
        }
        press_ = hover_ = Aim();
        snap_ = SnapResult();
        next_ = event.document;
        repaint();
    }

    // ---- Points of stored paths ----

    void PenTool::addPoint(const PathHit& hit) {
        if (!session_.begin(std::vector<NodeRef>{hit.shape->node})) {
            return;
        }
        std::size_t added = 0;
        session_.preview([&](const PathShape&, PathPoints& points) { added = points.numberOf(points.insert(hit.place.first, hit.segment, hit.t)); });
        if (!session_.commit("Add Point") && !session_.refusal().empty()) {
            context_.say(session_.refusal());
            return;
        }
        context_.selection.setPoints({{hit.shape->node, {added}}});
        context_.say("Add Point");
    }

    void PenTool::deletePoint(const PathHit& hit) {
        try {
            deletePathPoints(context_.document, {{hit.shape->node, hit.anchors()}});
            context_.selection.clearPoints();
            context_.say("Deleted 1 point");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
    }

    void PenTool::convert(const PathHit& hit) {
        if (!session_.begin(std::vector<NodeRef>{hit.shape->node})) {
            return;
        }
        session_.preview([&](const PathShape&, PathPoints& points) {
            points.convert(hit.place, points.anchor(hit.place).type == PointType::Corner ? PointType::Smooth : PointType::Corner);
        });
        if (!session_.commit("Convert Point") && !session_.refusal().empty()) {
            context_.say(session_.refusal());
            return;
        }
        context_.selection.selectNodes({hit.shape->item}, SelectionModel::Combine::Replace);
        context_.selection.setPoints({{hit.shape->node, hit.anchors()}});
        context_.say("Convert Point");
    }

    void PenTool::editLive(const PathHit& hit, bool alt) {
        const bool anchor = hit.kind == PathHit::Kind::Anchor;
        UndoStack& undo = context_.document.undoStack();
        const std::size_t mark = undo.depth();
        const std::map<NodeRef, NodeRef> made = context_.makePathFirst({hit.shape->item}, !anchor ? "add a point" : alt ? "convert the point" : "delete the point");
        if (made.empty()) {
            return;
        }
        look();
        PathHit now = hit;   // the path has the points the shape had
        now.shape = picker_.shape(made.begin()->second);
        if (!now.shape) {
            return;
        }
        if (!anchor) {
            addPoint(now);
        } else if (alt) {
            convert(now);
        } else {
            deletePoint(now);
        }
        if (undo.canUndo()) {
            undo.mergeSince(mark, std::string(undo.undoDescription()));
        }
    }

    // ---- Ending ----

    void PenTool::removeLast() {
        gesture_ = Gesture::None;
        hold_.reset();
        drawn_.pop_back();
        if (drawn_.empty()) {
            from_.reset();
            context_.say("Cancelled");
        } else {
            context_.say(kDrawing);
        }
        hover_ = Aim();
        snap_ = SnapResult();
        repaint();
    }

    bool PenTool::stepDrawing(bool forward) {
        if (!drawing()) {
            return false;
        }
        if (forward) {
            context_.say("Finish the path first (Enter)");
        } else {
            removeLast();
        }
        return true;
    }

    void PenTool::finishDrawing() {
        session_.cancel();
        space_ = false;
        if (drawing()) {
            complete(std::nullopt);
        }
        gesture_ = Gesture::None;
        hold_.reset();
        press_ = hover_ = Aim();
        snap_ = SnapResult();
        repaint();
    }

    void PenTool::complete(const std::optional<Aim>& end) {
        std::vector<PathAnchor> anchors = std::move(drawn_);
        const std::optional<PathEnd> from = from_;
        drawn_.clear();
        from_.reset();
        gesture_ = Gesture::None;
        hold_.reset();
        hover_ = Aim();
        snap_ = SnapResult();
        pressView_ = seen_.view;
        repaint();
        const bool closes = end && end->action == Action::Close, joins = end && end->action == Action::Join;
        try {
            if (!from && !joins) {
                if (closes && endHandle_) {
                    anchors.front().in = *endHandle_;
                    anchors.front().type = PathPoints::typeOf(anchors.front());
                }
                addShape(std::move(anchors), closes);
                return;
            }
            PathExtension extension;
            const char* step = closes ? "Close Path" : joins ? "Join Paths" : "Continue Path";
            if (from) {
                extension.from = *from;
                extension.closes = closes;
                if (joins) {
                    extension.to = endOf(end->hit);
                }
                if (end) {
                    extension.toHandle = endHandle_;
                }
            } else {
                // A new path that ends at a stored one is drawn on from there, backwards.
                extension.from = endOf(end->hit);
                PathAnchor first;
                first.at = first.in = end->at;
                first.out = endHandle_.value_or(end->at);
                PathPoints::reverse(anchors);
                anchors.insert(anchors.begin(), first);
                step = "Continue Path";
            }
            extension.anchors = std::move(anchors);
            const NodeRef path = extension.from.node;
            if (extendPath(context_.document, extension, step)) {
                context_.selection.clearPoints();
                context_.selection.selectNodes({context_.document.itemOf(path)}, SelectionModel::Combine::Replace);
                context_.say(step);
            } else {
                context_.say("Nothing was added to the path");
            }
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
    }

    void PenTool::addShape(std::vector<PathAnchor> anchors, bool closed) {
        if (anchors.size() < 2) {
            context_.say("A path needs two points: nothing was added");
            return;
        }
        if (!targetOpen()) {
            return;
        }
        SketchDocument& document = context_.document;
        UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        try {
            const jitnodes::Matrix2D space = document.contentToDocument(document.drawingTarget(context_.selection, false));
            if (!space.invertible()) {
                throw std::runtime_error("what it would go into is scaled to nothing");
            }
            const jitnodes::Matrix2D inside = space.inverse();
            PathContour contour;
            contour.closed = closed;
            for (PathAnchor& anchor : anchors) {
                const bool in = anchor.hasIn(), out = anchor.hasOut();
                anchor.at = apply(inside, anchor.at);
                anchor.in = in ? apply(inside, anchor.in) : anchor.at;
                anchor.out = out ? apply(inside, anchor.out) : anchor.at;
                contour.cubic = contour.cubic || in || out;
            }
            contour.anchors = std::move(anchors);
            const NodeRef target = document.drawingTarget(context_.selection);
            const NodeRef made = document.addPath(target, PathPoints(std::vector<PathContour>{contour}), context_.settings.nextShapeLook(), std::string(kTitle) + "1");
            labelNewShape(document, made, kTitle);
            undo.mergeSince(mark, "Add Path");
            context_.selection.clearPoints();
            context_.selection.selectNodes({made}, SelectionModel::Combine::Replace);
            context_.say("Add Path");
        } catch (const std::runtime_error& problem) {
            undo.rollbackTo(mark);
            context_.say(problem.what());
        }
    }

    // ---- Keys ----

    bool PenTool::keyUp(const ToolKeyEvent& event) {
        if (event.vk == vkSpaceBar) {
            space_ = false;
        }
        if (event.vk == vkShift && gesture_ == Gesture::None && pointerSeen_) {
            seen_.keys &= ~std::uint32_t(kmShift);
            hover(seen_);
        }
        return false;
    }

    bool PenTool::keyDown(const ToolKeyEvent& event) {
        if (!context_.documentOpen() || context_.graphShown()) {
            return false;
        }
        if (event.vk == vkSpaceBar && gesture_ != Gesture::None) {
            space_ = true;
            return true;
        }
        if (event.vk == vkShift && gesture_ == Gesture::None && drawing() && pointerSeen_ && (seen_.keys & kmShift) == 0) {
            seen_.keys |= kmShift;
            hover(seen_);
            return false;
        }
        if (event.vk == vkEscape) {
            if (session_.active()) {
                session_.cancel();
                gesture_ = Gesture::None;
                hold_.reset();
                snap_ = SnapResult();
                context_.say("Cancelled");
                repaint();
                return true;
            }
            if (gesture_ == Gesture::Placing) {
                drawn_.pop_back();   // the anchor still being placed is not one yet
            }
            if (gesture_ == Gesture::Placing && !drawing()) {
                finishDrawing();
                from_.reset();
                context_.say("Cancelled");
                return true;
            }
            if (drawing()) {
                complete(std::nullopt);
                return true;
            }
            if (context_.selection.empty()) {
                return false;
            }
            context_.selection.clearPoints();
            context_.selection.clear();
            context_.say("Selection cleared");
            repaint();
            return true;
        }
        if (!drawing()) {
            return false;
        }
        if (event.vk == vkReturn) {
            complete(std::nullopt);
            return true;
        }
        if (event.vk == vkBackSpace || event.vk == vkDelete) {
            removeLast();
            return true;
        }
        return false;
    }

    // ---- The overlay ----

    std::string PenTool::badge() const { return gesture_ == Gesture::None ? badgeOf(hover_.action) : std::string(); }

    void PenTool::paintOverlay(BLContext& ctx) const {
        if (!context_.documentOpen() || context_.graphShown() || !context_.canvas.canEditArtwork()) {
            return;
        }
        look();
        const CanvasView& canvas = context_.canvas;
        for (const std::shared_ptr<const PathShape>& shape : picker_.active()) {
            pathoverlay::paint(ctx, canvas, *shape, picker_.handles(*shape, false), selectedOn(context_.selection.points(), shape->node));
        }
        const auto view = [&canvas](const BLPoint& at) { return canvas.toView(at); };
        const BLRgba32 accent(Theme::argb(Theme::current().accent));
        const auto segment = [](BLPath& path, const PathAnchor& a, const BLPoint& in, const BLPoint& at, const auto& to) {
            path.cubic_to(to(a.out), to(in), to(at));
        };
        if (drawing()) {
            // The new shape as it will look, then its outline and points.
            BLPath path;
            path.move_to(drawn_.front().at);
            for (std::size_t i = 1; i < drawn_.size(); ++i) {
                segment(path, drawn_[i - 1], drawn_[i].in, drawn_[i].at, [](const BLPoint& p) { return p; });
            }
            if (gesture_ == Gesture::Ending) {
                const BLPoint in = endHandle_.value_or(!from_ && press_.action == Action::Close ? drawn_.front().in : press_.at);
                segment(path, drawn_.back(), in, press_.at, [](const BLPoint& p) { return p; });
            }
            const BLPoint origin = view(BLPoint(0.0, 0.0));
            const double zoom = double(canvas.zoom());
            if (!from_) {
                const SketchDocument::PathLook look = context_.settings.nextShapeLook();
                ctx.save();
                ctx.translate(origin.x, origin.y);
                ctx.scale(zoom, zoom);
                if (look.hasFill) {
                    ctx.fill_path(path, colorOf(look.fill));
                }
                if (look.hasStroke) {
                    ctx.set_stroke_width(look.strokeWidth);
                    ctx.stroke_path(path, colorOf(look.stroke));
                }
                ctx.restore();
            }
            BLPath outline;
            outline.add_path(path, BLMatrix2D(zoom, 0.0, 0.0, zoom, origin.x, origin.y));
            ctx.set_stroke_width(1.0);
            ctx.stroke_path(outline, accent);
            if (gesture_ == Gesture::None && pointerSeen_) {
                const bool closes = hover_.action == Action::Close && !from_;
                BLPath band;
                band.move_to(view(drawn_.back().at));
                segment(band, drawn_.back(), closes ? drawn_.front().in : next_, next_, view);
                ctx.save();
                BLArray<double> dashes;
                dashes.append(5.0);
                dashes.append(4.0);
                ctx.set_stroke_dash_array(dashes);
                ctx.stroke_path(band, accent);
                ctx.restore();
            }
            const PathAnchor& last = drawn_.back();
            if (last.hasIn()) {
                pathoverlay::paintHandle(ctx, view(last.at), view(last.in));
            }
            if (last.hasOut()) {
                pathoverlay::paintHandle(ctx, view(last.at), view(last.out));
            }
            if (gesture_ == Gesture::Ending && endHandle_) {
                pathoverlay::paintHandle(ctx, view(press_.at), view(*endHandle_));
            }
            for (const PathAnchor& anchor : drawn_) {
                pathoverlay::paintAnchor(ctx, view(anchor.at), anchor.type, &anchor == &last);
            }
        }
        if (!pointerSeen_) {
            return;
        }
        if (gesture_ == Gesture::None) {
            if (hover_.action == Action::Close || hover_.action == Action::Join || hover_.action == Action::Continue) {
                pathoverlay::paintRing(ctx, view(hover_.at));
            } else {
                // The hot spot: where a press lands.
                const BLPoint at = view(next_);
                ctx.fill_circle(BLCircle(at.x, at.y, 2.5), BLRgba32(Theme::argb(Theme::current().highlight)));
            }
        }
        paintSnap(ctx, snap_, view(BLPoint(0.0, 0.0)), double(canvas.zoom()));
        boxhandles::paintReadout(ctx, badge(), BLPoint(double(seen_.view.x), double(seen_.view.y)));
    }

}
