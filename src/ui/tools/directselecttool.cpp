#include "curvy/ui/tools/directselecttool.h"

#include "curvy/document/pathoperations.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/pathoverlay.h"
#include "curvy/ui/tools/snapmark.h"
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

    void DirectSelectTool::deactivate() {
        simplifying_ = false;
        cancel();
    }

    void DirectSelectTool::cancel() {
        const bool stroke = session_.active() && !session_.baked().empty();
        hold_.reset();
        snap_ = SnapResult();
        session_.cancel();
        if (stroke) {
            choose(before_);
        }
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

    bool DirectSelectTool::begin(const std::vector<PointSelection>& points) {
        session_.setAnimating(context_.settings.workspaceKind == Settings::WorkspaceKind::Animate);
        before_ = context_.selection.points();
        try {
            if (session_.begin(points, PathEdit::Move)) {
                if (!session_.baked().empty()) {
                    choose(session_.renamed(before_));
                }
                return true;
            }
            context_.say(session_.refusal().empty() ? "These points cannot be moved" : session_.refusal());
        } catch (const std::exception& problem) {
            context_.say(problem.what());
        }
        return false;
    }

    void DirectSelectTool::finish(const char* step) {
        const bool stroke = !session_.baked().empty();
        hold_.reset();
        snap_ = SnapResult();
        if (session_.commit(step)) {
            context_.say(stroke ? std::string(step) + ": the stroke is a path now" : std::string(step));
        } else {
            if (stroke) {
                choose(before_);
            }
            if (!session_.refusal().empty()) {
                context_.say(session_.refusal());
            }
        }
    }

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
        look();
        std::size_t count = 0;
        for (const PointSelection& part : context_.selection.points()) {
            const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
            count += shape ? shape->points.onePerPoint(part.anchors).size() : part.anchors.size();
        }
        return count;
    }

    std::optional<BLBox> DirectSelectTool::selectedBox() const {
        look();
        std::optional<BLBox> box;
        for (const PointSelection& part : context_.selection.points()) {
            const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
            if (!shape) {
                continue;
            }
            if (const std::optional<BLBox> one = shape->boxOf(part.anchors)) {
                box = box ? BLBox(std::min(box->x0, one->x0), std::min(box->y0, one->y0), std::max(box->x1, one->x1), std::max(box->y1, one->y1)) : *one;
            }
        }
        return box;
    }

    std::optional<std::pair<std::shared_ptr<const PathShape>, PathPoints::Place>> DirectSelectTool::single() const {
        // A point of several contours has the handles of each: no one pair to show.
        if (context_.selection.points().size() != 1 || context_.selection.points().front().anchors.size() != 1) {
            return std::nullopt;
        }
        look();
        const PointSelection& part = context_.selection.points().front();
        const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
        const std::optional<PathPoints::Place> place = shape ? shape->points.find(*part.anchors.begin()) : std::nullopt;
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
                aloneOnUp_ = !shift && (chosen->size() > anchors.size() || context_.selection.points().size() > 1);
            } else {
                choose(shift ? with(press_.shape->node, anchors, true) : std::vector<PointSelection>{{press_.shape->node, anchors}});
            }
            context_.say(counted(selectedCount()) + " selected");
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
            context_.say(context_.document.itemLabel(shape->item));
        } else {
            context_.selection.clear();
        }
        repaint();
        return true;
    }

    bool DirectSelectTool::eraserDown(const ToolEvent& event) {
        cancel();
        look();
        const double zoom = double(context_.canvas.zoom());
        const PathHit hit = picker_.hitPath(context_.canvas.toDocument(event.view), kPointReach / zoom, 0.0);
        if (hit.kind != PathHit::Kind::Anchor) {
            context_.say("The eraser end deletes the point it touches");
        } else if (!hit.shape->stored) {
            context_.say(std::string("This is ") + liveShapeHint);
        } else {
            choose({{hit.shape->node, hit.anchors()}});
            deletePoints();
        }
        return true;
    }

    void DirectSelectTool::beginDrag(const ToolEvent& event) {
        const bool shift = (event.keys & kmShift) != 0;
        if (press_.kind == PathHit::Kind::None) {
            drag_ = Drag::Marquee;
            marquee_.begin(Marquee::Shape::Rectangle, pressView_, RegionMode::Inside, shift ? SelectionModel::Combine::Add : SelectionModel::Combine::Replace, false);
            return;
        }
        std::vector<PointSelection> nodes = {{press_.shape->node, {}}};
        Drag next = Drag::Bending;
        if (press_.kind == PathHit::Kind::Handle) {
            next = Drag::Handle;
        } else if (press_.kind == PathHit::Kind::Anchor) {
            const PathAnchor& anchor = press_.shape->points.anchor(press_.place);
            next = alt_ && !anchor.hasIn() && !anchor.hasOut() ? Drag::Pulling : Drag::Moving;
            if (next == Drag::Moving) {
                for (const PointSelection& part : context_.selection.points()) {
                    nodes.push_back(part);
                }
                holdSnaps(context_.selection.points());
            }
        }
        if (next == Drag::Handle || next == Drag::Pulling) {
            holdSnaps({{press_.shape->node, press_.anchors()}});
        }
        if (!begin(nodes)) {
            cancel();
            return;
        }
        drag_ = next;
    }

    void DirectSelectTool::moveSelected(double dx, double dy) {
        const std::vector<PointSelection> points = context_.selection.points();
        session_.preview([&](const PathShape& shape, PathPoints& edited) {
            if (const std::set<std::size_t>* anchors = selectedOn(points, shape.node)) {
                const BLPoint by = shape.inside(dx, dy);
                edited.move(*anchors, by.x, by.y);
            }
        });
    }

    void DirectSelectTool::holdSnaps(const std::vector<PointSelection>& without) {
        std::vector<ArtworkSnaps::Moving> paths;
        for (const PointSelection& part : without) {
            if (const std::shared_ptr<const PathShape> shape = picker_.shape(part.node)) {
                paths.push_back({*shape, part.anchors});
            }
        }
        hold_.emplace(context_.snaps, std::vector<NodeRef>(), paths);
    }

    BLPoint DirectSelectTool::anchorTravel(const ToolEvent& event) {
        const BLPoint free(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        const bool shift = (event.keys & kmShift) != 0;
        const BLPoint travel = shift ? boxhandles::steppedTravel(free) : free;
        const BLPoint to(press_.at.x + travel.x, press_.at.y + travel.y);
        const double zoom = double(context_.canvas.zoom()), length = std::hypot(travel.x, travel.y);
        snap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return travel;
        }
        if (!shift) {
            snap_ = snapper_.snapAligned(to, zoom);
        } else if (length > 0.0) {
            snap_ = snapper_.snapOnRay(press_.at, BLPoint(travel.x / length, travel.y / length), to, zoom);
        }
        return snap_.snapped() ? BLPoint(snap_.point.x - press_.at.x, snap_.point.y - press_.at.y) : travel;
    }

    BLPoint DirectSelectTool::handleEnd(const ToolEvent& event) {
        const BLPoint anchor = press_.shape->shown(press_.shape->points.anchor(press_.place).at);
        const bool shift = (event.keys & kmShift) != 0;
        BLPoint reach(press_.at.x + event.document.x - pressAt_.x - anchor.x, press_.at.y + event.document.y - pressAt_.y - anchor.y);
        if (shift) {
            reach = boxhandles::steppedTravel(reach);
        }
        const BLPoint end(anchor.x + reach.x, anchor.y + reach.y);
        snap_ = (event.keys & kmCtrl) != 0 ? SnapResult() : snapper_.snapHandle(anchor, end, shift, double(context_.canvas.zoom()));
        return snap_.snapped() ? snap_.point : end;
    }

    void DirectSelectTool::updateDrag(const ToolEvent& event) {
        BLPoint travel(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        const PathPoints::Place place = press_.place;
        BLPoint end;
        if (drag_ == Drag::Moving) {
            travel = anchorTravel(event);
        } else if (drag_ == Drag::Handle || drag_ == Drag::Pulling) {
            end = handleEnd(event);
            travel = BLPoint(end.x - press_.at.x, end.y - press_.at.y);
        }
        delta_ = travel;
        switch (drag_) {
            case Drag::Moving:
                moveSelected(travel.x, travel.y);
                break;
            case Drag::Handle:
                session_.preview([&](const PathShape& shape, PathPoints& edited) { edited.moveHandle(place, press_.out, shape.pointInside(end), alt_); });
                break;
            case Drag::Pulling:
                session_.preview([&](const PathShape& shape, PathPoints& edited) { edited.pullHandles(place, shape.pointInside(end)); });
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
            finish(step);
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
        if (hover_.kind != PathHit::Kind::None) {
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
            if (simplifying_) {
                setSimplifyPreview(false);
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
        if (points.empty() || !begin(points)) {
            return false;
        }
        UndoStack& stack = context_.document.undoStack();
        const double now = performanceNowSeconds();
        const bool inRun = nudgeDepth_ == stack.depth() && !stack.canRedo() && stack.canUndo() && stack.undoDescription() == kNudge &&
                           now - nudgeTime_ <= 1.0 && points == nudged_;
        const std::size_t mark = inRun ? nudgeMark_ : stack.depth();
        const double step = context_.settings.nudgeDistance * (large ? 10.0 : 1.0);
        moveSelected(dx * step, dy * step);
        const std::size_t before = stack.depth();
        finish(kNudge);
        if (stack.depth() == before) {
            return false;
        }
        if (inRun) {
            stack.mergeSince(mark, kNudge);
        }
        nudgeMark_ = mark;
        nudgeDepth_ = stack.depth();
        nudgeTime_ = now;
        nudged_ = context_.selection.points();
        repaint();
        return true;
    }

    bool DirectSelectTool::deletePoints() {
        const std::vector<PointSelection> points = context_.selection.points();
        if (points.empty()) {
            return false;
        }
        if (!shapesToMakePaths(context_.document, points, PathOperation::DeletePoints).empty()) {
            const std::size_t depth = context_.document.undoStack().depth();
            context_.runCommand("path.deletePoints");   // it asks to make them paths first
            hover_ = PathHit();
            return context_.document.undoStack().depth() != depth;
        }
        std::size_t deleted = 0;
        try {
            deleted = deletePathPoints(context_.document, points);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        if (deleted == 0) {
            context_.say("These points cannot be deleted");
            return false;
        }
        context_.selection.clearPoints();
        hover_ = PathHit();
        context_.say("Deleted " + counted(deleted));
        repaint();
        return true;
    }

    bool DirectSelectTool::selectPointAt(const Point& view) {
        look();
        const double zoom = double(context_.canvas.zoom());
        const PathHit hit = picker_.hitPath(context_.canvas.toDocument(view), kPointReach / zoom, 0.0);
        if (hit.kind != PathHit::Kind::Anchor) {
            return false;
        }
        const std::set<std::size_t> anchors = hit.anchors();
        const std::set<std::size_t>* chosen = selectedOn(context_.selection.points(), hit.shape->node);
        if (chosen == nullptr || !std::includes(chosen->begin(), chosen->end(), anchors.begin(), anchors.end())) {
            choose({{hit.shape->node, anchors}});
        }
        return true;
    }

    // ---- Simplify ----

    void DirectSelectTool::setSimplifyPreview(bool on) {
        simplifying_ = on;
        if (on) {
            const auto [before, after] = simplifyCounts();
            context_.say(before == 0 ? "Simplify: select a path first"
                                     : "Simplify: " + std::to_string(before) + " to " + counted(after) + ". Simplify in the card does it, Esc leaves it");
        }
        repaint();
    }

    const std::vector<DirectSelectTool::Simplified>& DirectSelectTool::simplified() const {
        look();
        std::vector<Simplified> made;
        for (const PointSelection& part : pathTargets(context_.document, context_.selection)) {
            const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
            if (!shape || !shape->stored || context_.document.itemLocked(shape->item)) {
                continue;
            }
            SimplifyOptions options;
            options.tolerance = context_.settings.simplifyTolerance;
            options.cornerAngle = context_.settings.simplifyCornerAngle;
            const auto same = std::find_if(simplified_.begin(), simplified_.end(), [&](const Simplified& known) {
                return known.from == shape && known.anchors == part.anchors && known.tolerance == options.tolerance && known.cornerAngle == options.cornerAngle;
            });
            if (same != simplified_.end()) {
                made.push_back(std::move(*same));
                continue;
            }
            Simplified one{shape, part.anchors, options.tolerance, options.cornerAngle, *shape};
            one.shape.points = simplifiedInDocument(*shape, part.anchors, options);
            made.push_back(std::move(one));
        }
        simplified_ = std::move(made);
        return simplified_;
    }

    std::pair<std::size_t, std::size_t> DirectSelectTool::simplifyCounts() const {
        std::pair<std::size_t, std::size_t> counts(0, 0);
        for (const Simplified& one : simplified()) {
            counts.first += one.from->points.anchorCount();
            counts.second += one.shape.points.anchorCount();
        }
        return counts;
    }

    std::vector<ToolOption> DirectSelectTool::simplifyOptions() {
        const auto possible = [this](bool asPaths) {
            return pathOperationRefusal(context_.document, pathTargets(context_.document, context_.selection), PathOperation::Simplify, asPaths).empty();
        };
        ToolOption tolerance;
        tolerance.id = "simplifyTolerance";
        tolerance.label = "Simplify within";
        tolerance.kind = ToolOption::Kind::Text;
        tolerance.text = [this] { return sizetext::format(context_.document, context_.settings.simplifyTolerance); };
        tolerance.setText = [this](const std::string& typed) {
            double wanted = 0.0;
            if (!sizetext::parse(context_.document, typed, wanted)) {
                context_.say("'" + typed + "' is not a length");
                return false;
            }
            context_.settings.simplifyTolerance = wanted;
            context_.saveSettings();
            setSimplifyPreview(true);
            return true;
        };
        tolerance.scrubUnit = 0.1;
        tolerance.scrubBegin = [this](double& shown) {
            shown = context_.settings.simplifyTolerance * inUnits(context_.document);
            scrubFrom_ = context_.settings.simplifyTolerance;
            return true;
        };
        tolerance.scrubChange = [this](double shown) {
            context_.settings.simplifyTolerance = std::clamp(shown / inUnits(context_.document), 0.01, 1000.0);
            setSimplifyPreview(true);
        };
        tolerance.scrubEnd = [this](bool changed) {
            if (changed) {
                context_.saveSettings();
            } else {
                context_.settings.simplifyTolerance = scrubFrom_;
            }
            repaint();
        };
        ToolOption corner;
        corner.id = "simplifyCorner";
        corner.label = "Keep corners";
        corner.kind = ToolOption::Kind::Number;
        corner.max = 180.0;
        corner.reset = Settings().simplifyCornerAngle;
        corner.get = [this] { return context_.settings.simplifyCornerAngle; };
        corner.set = [this](double value) {
            if (std::lround(value) == std::lround(context_.settings.simplifyCornerAngle)) {
                return;
            }
            context_.settings.simplifyCornerAngle = value;
            context_.saveSettings();
            setSimplifyPreview(true);
        };
        ToolOption counts;
        counts.id = "simplifyCount";
        counts.label = "Points";
        counts.kind = ToolOption::Kind::Text;
        counts.enabled = [] { return false; };   // it only shows
        counts.text = [this] {
            if (!simplifying_) {
                return std::string();
            }
            const auto [before, after] = simplifyCounts();
            return std::to_string(before) + " to " + std::to_string(after);
        };
        counts.setText = [](const std::string&) { return false; };
        ToolOption preview;
        preview.id = "simplifyPreview";
        preview.label = "Preview simplify";
        preview.kind = ToolOption::Kind::Toggle;
        preview.resets = false;
        preview.enabled = [possible] { return possible(false); };
        preview.get = [this] { return simplifying_ ? 1.0 : 0.0; };
        preview.set = [this](double value) { setSimplifyPreview(value >= 0.5); };
        ToolOption run;
        run.id = "simplifyRun";
        run.label = "The path";
        run.kind = ToolOption::Kind::Action;
        run.choices = {"Simplify", "Smooth"};
        run.enabled = [possible] { return possible(true); };
        run.set = [this](double value) { context_.runCommand(value < 0.5 ? "path.simplify" : "path.smoothPath"); };
        return {tolerance, corner, counts, preview, run};
    }

    // ---- The card ----

    std::string DirectSelectTool::optionsNote() const {
        const std::size_t count = selectedCount();
        return count == 0 ? "No point selected" : counted(count) + " selected";
    }

    ToolOption DirectSelectTool::position(const std::string& id, const std::string& label, bool isX) {
        const auto value = [this, isX]() -> std::optional<double> {
            const std::optional<BLBox> box = selectedBox();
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
            if (typed != sizetext::format(context_.document, *now) && begin(context_.selection.points())) {
                moveTo(*now, wanted);
                finish("Move Points");
                repaint();
            }
            return true;
        };
        option.scrubUnit = 1.0;
        option.scrubBegin = [this, value](double& shown) {
            const std::optional<double> now = value();
            if (!now || busy() || !begin(context_.selection.points())) {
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
                finish("Move Points");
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
            if (typed != sizetext::format(context_.document, *now) && begin(context_.selection.points())) {
                setLength(out, wanted);
                finish("Handle Length");
                repaint();
            }
            return true;
        };
        option.scrubUnit = 1.0;
        option.scrubBegin = [this, out](double& shown) {
            const std::optional<double> now = lengthOf(out);
            if (!now || busy() || !begin(context_.selection.points())) {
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
                finish("Handle Length");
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
        type.enabled = [this] { return selectedBox().has_value(); };
        type.get = [this] {
            look();
            std::optional<PointType> found;
            for (const PointSelection& part : context_.selection.points()) {
                const std::shared_ptr<const PathShape> shape = picker_.shape(part.node);
                for (const std::size_t anchor : part.anchors) {
                    const std::optional<PathPoints::Place> place = shape ? shape->points.find(anchor) : std::nullopt;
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
                context_.runCommand(value < 1.0 ? "path.corner" : value < 2.0 ? "path.smooth" : "path.symmetric");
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
        std::vector<ToolOption> options = {position("pointX", "X", true), position("pointY", "Y", false), type, handleLength("handleIn", "In handle", false),
                                           handleLength("handleOut", "Out handle", true), handles};
        for (ToolOption& option : simplifyOptions()) {
            options.push_back(std::move(option));
        }
        return options;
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
        const BLRgba32 accent = rgb(theme.accent);
        std::vector<std::shared_ptr<const PathShape>> shapes = picker_.active();
        if (hover_.kind != PathHit::Kind::None && drag_ == Drag::None) {
            const std::shared_ptr<const PathShape> hovered = picker_.shape(hover_.shape->node);
            if (hovered && std::find(shapes.begin(), shapes.end(), hovered) == shapes.end()) {
                shapes.push_back(hovered);
            }
        }
        for (const std::shared_ptr<const PathShape>& shape : shapes) {
            pathoverlay::paint(ctx, context_.canvas, *shape, picker_.handles(*shape, context_.settings.showAllHandles),
                               selectedOn(context_.selection.points(), shape->node));
        }
        if (simplifying_ && drag_ == Drag::None) {
            for (const Simplified& one : simplified()) {
                pathoverlay::paintPreview(ctx, context_.canvas, one.shape);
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
        paintSnap(ctx, snap_, context_.canvas.toView(BLPoint(0.0, 0.0)), double(context_.canvas.zoom()));
        if (pointerSeen_) {
            boxhandles::paintReadout(ctx, badge(), BLPoint(double(pointer_.x), double(pointer_.y)));
        }
    }

}
