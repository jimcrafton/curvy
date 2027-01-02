#include "curvy/ui/tools/selecttool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/snapmark.h"
#include "curvy/ui/tools/texttool.h"
#include "curvy/document/dimensions.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/services/settings.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        BLRgba32 rgb(std::uint32_t value) { return BLRgba32(Theme::argb(value)); }

        constexpr double kDragPixels = 3.0;   // a press that moves less than this is a click
        constexpr double kCentredPivot = 0.01;   // document points
    }

    std::optional<ShapeHit> pickableShapeAt(const ToolContext& context, const Point& pt) {
        std::optional<ShapeHit> hit = context.canvas.shapeAt(pt);
        if (hit.has_value() && context.selection.isShapeKeyDimmed(hit->key)) {
            return std::nullopt;
        }
        return hit;
    }

    bool selectShapeAt(const ToolContext& context, const Point& pt, bool additive, bool innermost) {
        SelectionModel& selection = context.selection;
        const std::optional<ShapeHit> hit = pickableShapeAt(context, pt);
        if (!hit.has_value() || hit->key.empty()) {   // an anonymous shape has no node to name
            if (additive || selection.empty()) {
                return false;
            }
            selection.clear();
            return true;
        }
        const NodeRef pick = innermost ? selection.pickInnermostShapeKey(hit->key) : selection.pickShapeKey(hit->key);
        bool changed = false;
        if (additive) {
            changed = pick.valid() && (selection.contains(pick) ? selection.setPrimary(pick) : selection.add(pick));
        } else {
            changed = selection.set(pick);
        }
        if (changed && selection.primary().valid()) {
            context.showSelection();
            const std::string missing = context.document.missingHint(selection.primary());
            context.say(missing.empty() ? context.document.itemLabel(selection.primary()) : missing);
        }
        return true;
    }

    void SelectTool::cancel() {
        cancelDrag();
        artboardDrag_.cancel();
        cameraDrag_.cancel();
        lightDrag_.cancel();
        kerningDrag_.cancel();
        pathTextDrag_.cancel();
        scrub_.cancel();
        marquee_.cancel();
        marqueeHits_.clear();
        context_.canvas.style().markDirty();
    }

    bool SelectTool::marqueeMayStart(const Point& pt) const {
        if (!context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        return marquee_.polygonOpen() || !hitAt(pt).has_value();
    }

    std::vector<NodeRef> SelectTool::picked(const std::vector<std::string>& keys) const {
        std::vector<NodeRef> nodes;
        nodes.reserve(keys.size());
        for (const std::string& key : keys) {
            nodes.push_back(context_.selection.pickShapeKey(key));
        }
        return nodes;
    }

    bool SelectTool::inputDoubleClick(const ToolEvent& event) {
        if (context_.menuOpen() || (event.keys & (kmShift | kmCtrl | kmAlt)) != 0 || marquee_.polygonOpen()) {
            return false;
        }
        const std::vector<DimensionEditor::PivotMark> marks = pivotMarks();
        const std::optional<std::size_t> mark = boxhandles::pivotAt(marks, event.document, double(context_.canvas.zoom()));
        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
        const bool centred = mark.has_value() && context_.document.itemsBox({marks[*mark].owner}, x0, y0, x1, y1) &&
                             std::hypot(marks[*mark].at.x - (x0 + x1) * 0.5, marks[*mark].at.y - (y0 + y1) * 0.5) < kCentredPivot;
        if (mark.has_value() && !centred) {
            if (pivotEditor_.centrePivot(marks[*mark])) {
                context_.say("Pivot centred");
            } else {
                context_.say(pivotEditor_.message());
            }
            context_.canvas.style().markDirty();
            return true;
        }
        SelectionModel& selection = context_.selection;
        const Point& pt = event.view;
        const std::optional<ShapeHit> hit = hitAt(pt);
        if (hit.has_value() && !hit->key.empty()) {
            if (!selection.enterGroupAt(hit->key)) {
                const NodeRef instance = context_.document.itemOf(selection.pickShapeKey(hit->key));
                if (context_.document.isInstance(instance) && selection.enterSymbol(instance)) {
                    context_.say("Editing " + context_.document.itemLabel(instance) + ", Esc leaves it");
                    context_.showSelection();
                    return true;
                }
                const NodeRef text = context_.document.itemOf(context_.document.nodeForShapeKey(hit->key));
                if (!context_.document.isText(text) || !context_.editText) {
                    return false;
                }
                context_.editText(text, event.document);
                return true;
            }
            context_.say("Editing " + context_.document.itemLabel(selection.isolation()) + ", Esc leaves it");
            context_.showSelection();
            return true;
        }
        if (!selection.exitGroup()) {
            return false;
        }
        context_.say("Left the group");
        return true;
    }

    bool SelectTool::pressCamera(const ToolEvent& event) {
        const auto [camera, part] = cameraPartAt(event.view);
        if (part == CameraPart::None) {
            return false;
        }
        chooseCamera(context_, camera);
        cameraDrag_.press(camera, part, event);
        return true;
    }

    bool SelectTool::inputDown(const ToolEvent& event) {
        if (scrub_.scrubbing()) {
            return true;   // the held key owns the pointer until it is let go
        }
        scrub_.hide();
        const Point& pt = event.view;
        if (context_.canvas.isCameraView()) {
            return !event.secondary && lightDrag_.press(event);
        }
        if (event.secondary) {
            if (context_.settings.selectTwoButton && marqueeMayStart(pt)) {
                beginMarquee(pt, true, event.keys);   // a click without a drag still opens the ring, on release
                return true;
            }
            return false;
        }
        if (marquee_.polygonOpen()) {
            beginMarquee(pt, false, event.keys);
            return true;
        }
        if (drag_ != Drag::None) {
            cancelDrag();
        }
        pressAt_ = event.document;
        pressView_ = pointerView_ = pt;
        pressKeys_ = event.keys;
        clickSelectsAlone_ = false;
        pivotPress_.reset();
        const std::vector<DimensionEditor::PivotMark> marks = pivotMarks();
        if (const std::optional<std::size_t> mark = boxhandles::pivotAt(marks, event.document, double(context_.canvas.zoom()))) {
            pivotPress_ = marks[*mark];
            handle_ = BoxHandle();
            gestureBox_ = handleBox().value_or(BLBox(pressAt_.x, pressAt_.y, pressAt_.x, pressAt_.y));
            drag_ = Drag::Pressed;
            return true;
        }
        if (pathTextDrag_.press(event) || kerningDrag_.press(event)) {
            return true;
        }
        const BoxHandle grabbed = handleAt(event.document);
        if (grabbed.valid) {
            handle_ = grabbed;
            gestureBox_ = *handleBox();
            drag_ = Drag::Pressed;
            return true;
        }
        if ((event.keys & (kmShift | kmCtrl | kmAlt)) == 0 && pressCamera(event)) {
            return true;
        }
        handle_ = BoxHandle();
        const bool mayStart = marqueeMayStart(pt);
        if (mayStart && (event.keys & (kmShift | kmCtrl)) == 0) {
            if (const std::optional<NodeRef> named = context_.canvas.artboardNameAt(pt)) {
                chooseArtboard(context_, *named);
                artboardDrag_.press(*named, BoxHandle(), event);
                return true;
            }
        }
        const bool subtract = (event.keys & kmAlt) != 0;
        const bool additive = (event.keys & kmShift) != 0;
        const bool innermost = (event.keys & kmCtrl) != 0;
        SelectionModel& selection = context_.selection;
        const std::optional<ShapeHit> hit = mayStart ? std::nullopt : hitAt(pt);
        NodeRef pick;
        if (hit.has_value() && !hit->key.empty()) {
            pick = innermost ? selection.pickInnermostShapeKey(hit->key) : selection.pickShapeKey(hit->key);
        }
        bool used = true;
        const bool inside = pick.valid() && !selection.contains(pick) && withinSelectedObject(pick);
        if (pick.valid() && !additive && (selection.contains(pick) || inside)) {
            // the press keeps the selection, so a drag moves all of it; a click alone then selects what was clicked
            clickSelectsAlone_ = inside || selection.items().size() > 1;
        } else {
            used = selectAt(pt, additive || (subtract && mayStart), innermost);
        }
        if (mayStart) {
            beginMarquee(pt, false, event.keys);
        } else if (pick.valid() && (selection.contains(pick) || withinSelectedObject(pick))) {
            double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
            if (context_.document.itemsBox(selection.items(), x0, y0, x1, y1, selection.transformMode())) {
                gestureBox_ = BLBox(x0, y0, x1, y1);
                drag_ = Drag::Pressed;
            }
        }
        return used;
    }

    void SelectTool::beginDrag(const ToolEvent& event) {
        if (pivotPress_.has_value()) {
            if (!pivotEditor_.beginPivotMove(*pivotPress_)) {
                context_.say(pivotEditor_.message());
                drag_ = Drag::None;
                return;
            }
            drag_ = Drag::Pivot;
            hold_.emplace(context_.snaps, std::vector<NodeRef>());
            updateDrag(event);
            return;
        }
        SketchDocument& document = context_.document;
        SelectionModel& selection = context_.selection;
        if (const NodeRef text = boxedText(); handle_.valid && !handle_.rotate && text.valid()) {
            boxedText_ = text;
            boxBefore_ = document.snapshotGraph();
            drag_ = Drag::TextBox;
            updateDrag(event);
            return;
        }
        const bool duplicate = handle_.valid == false && (pressKeys_ & kmAlt) != 0;
        std::vector<NodeRef> items = document.transformItemsOf(selection.items(), selection.transformMode());
        originals_.clear();
        copies_.clear();
        if (duplicate) {
            duplicateMark_ = document.undoStack().depth();
            SketchDocument::DuplicateResult result;
            try {
                result = document.duplicateItems(items, 0.0f, 0.0f);
            } catch (const std::runtime_error& problem) {
                context_.say(problem.what());
                drag_ = Drag::None;
                return;
            }
            if (result.copies.empty()) {
                context_.say("Nothing to duplicate: the selection is locked");
                drag_ = Drag::None;
                return;
            }
            duplicateStep_ = document.undoStack().undoDescription();
            originals_ = items;
            copies_ = result.copies;
            selection.selectNodes(copies_, SelectionModel::Combine::Replace);
            items = copies_;
        }
        session_.setScaleShapeSize(context_.settings.scaleShapeSize);
        if (!session_.begin(items, selection.transformMode())) {
            context_.say(session_.message());
            if (duplicate) {
                document.undoStack().rollbackTo(duplicateMark_);
                selection.selectNodes(originals_, SelectionModel::Combine::Replace);
            }
            drag_ = Drag::None;
            return;
        }
        if (session_.skipped() > 0) {
            context_.say(std::to_string(session_.skipped()) + (session_.skipped() == 1 ? " locked item stays" : " locked items stay"));
        }
        delta_ = BLPoint(0.0, 0.0);
        sx_ = sy_ = 1.0;
        radians_ = 0.0;
        drag_ = !handle_.valid ? Drag::Moving : handle_.rotate ? Drag::Rotating : Drag::Scaling;
        if (drag_ != Drag::Rotating) {
            hold_.emplace(context_.snaps, items);
        }
        updateDrag(event);
    }

    BLPoint SelectTool::moveDelta(const ToolEvent& event) {
        BLPoint travel(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        lastSnap_ = SnapResult();
        if ((event.keys & kmShift) != 0) {
            return boxhandles::steppedTravel(travel);
        }
        if ((event.keys & kmCtrl) != 0) {
            return travel;
        }
        const std::vector<BLPoint> points = boxhandles::snapPoints(gestureBox_);
        const double zoom = double(context_.canvas.zoom());
        const Snapper::MoveResult result = snapper_.move(points, travel, zoom);
        lastSnap_ = result.hit;
        return result.delta;
    }

    BLPoint SelectTool::scalePoint(const ToolEvent& event, bool aboutCentre, bool proportional) {
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return event.document;
        }
        const double zoom = double(context_.canvas.zoom());
        const BLPoint held = boxhandles::point(gestureBox_, handle_, zoom);
        if (proportional) {
            const BLPoint pivot = boxhandles::scaleDrag(gestureBox_, handle_, event.document, aboutCentre, true, true).pivot;
            const double length = std::hypot(held.x - pivot.x, held.y - pivot.y);
            if (length <= 0.0) {
                return event.document;
            }
            const BLPoint direction((held.x - pivot.x) / length, (held.y - pivot.y) / length);
            const double along = (event.document.x - pivot.x) * direction.x + (event.document.y - pivot.y) * direction.y;
            if (along <= 0.0) {
                return event.document;
            }
            lastSnap_ = snapper_.snapOnRay(pivot, direction, BLPoint(pivot.x + direction.x * along, pivot.y + direction.y * along), zoom);
            return lastSnap_.point;
        }
        if (handle_.hx != 0 && handle_.hy != 0) {
            lastSnap_ = snapper_.snapAligned(event.document, zoom);
        } else if (handle_.hx != 0) {
            lastSnap_ = snapper_.snapAxis(BLPoint(event.document.x, held.y), zoom, true);
        } else {
            lastSnap_ = snapper_.snapAxis(BLPoint(held.x, event.document.y), zoom, false);
        }
        return lastSnap_.point;
    }

    BLPoint SelectTool::pivotPoint(const ToolEvent& event) {
        lastSnap_ = SnapResult();
        if ((event.keys & kmCtrl) != 0) {
            return event.document;
        }
        const BLBox& b = gestureBox_;
        const double mx = (b.x0 + b.x1) / 2.0, my = (b.y0 + b.y1) / 2.0;
        const std::pair<BLPoint, SnapResult::Kind> points[] = {
            {BLPoint(b.x0, b.y0), SnapResult::Kind::Corner},   {BLPoint(mx, b.y0), SnapResult::Kind::Midpoint}, {BLPoint(b.x1, b.y0), SnapResult::Kind::Corner},
            {BLPoint(b.x0, my), SnapResult::Kind::Midpoint},   {BLPoint(mx, my), SnapResult::Kind::Center},     {BLPoint(b.x1, my), SnapResult::Kind::Midpoint},
            {BLPoint(b.x0, b.y1), SnapResult::Kind::Corner},   {BLPoint(mx, b.y1), SnapResult::Kind::Midpoint}, {BLPoint(b.x1, b.y1), SnapResult::Kind::Corner}};
        const double zoom = double(context_.canvas.zoom());
        double nearest = Snapper::kPixels / zoom;
        for (const auto& [point, kind] : points) {
            const double distance = std::hypot(point.x - event.document.x, point.y - event.document.y);
            if (distance <= nearest) {
                nearest = distance;
                lastSnap_ = SnapResult();
                lastSnap_.point = point;
                lastSnap_.kind = kind;
            }
        }
        if (lastSnap_.snapped()) {
            return lastSnap_.point;
        }
        lastSnap_ = snapper_.snapAligned(event.document, zoom);
        return lastSnap_.point;
    }

    BLPoint SelectTool::rotatePivot(bool aboutCentre) const {
        const BLPoint centre((gestureBox_.x0 + gestureBox_.x1) / 2.0, (gestureBox_.y0 + gestureBox_.y1) / 2.0);
        if (aboutCentre || context_.selection.items().size() != 1) {
            return centre;
        }
        const std::vector<DimensionEditor::PivotMark> marks = selectedPivots();
        return marks.size() == 1 ? marks.front().at : centre;
    }

    void SelectTool::updateDrag(const ToolEvent& event) {
        using jitnodes::Matrix2D;
        const bool alt = (event.keys & kmAlt) != 0;
        const bool shift = (event.keys & kmShift) != 0;
        Matrix2D m;
        if (drag_ == Drag::TextBox) {
            resizeTextBox(event);
            context_.canvas.style().markDirty();
            return;
        }
        if (drag_ == Drag::Moving) {
            delta_ = moveDelta(event);
            m = Matrix2D::translation(delta_.x, delta_.y);
        } else if (drag_ == Drag::Scaling) {
            const bool corner = handle_.hx != 0 && handle_.hy != 0;
            const boxhandles::Scale scale = boxhandles::scaleDrag(gestureBox_, handle_, scalePoint(event, alt, shift && corner), alt, shift && corner, true);
            sx_ = scale.sx;
            sy_ = scale.sy;
            m = Matrix2D::translation(-scale.pivot.x, -scale.pivot.y).then(Matrix2D::scaling(sx_, sy_)).then(Matrix2D::translation(scale.pivot.x, scale.pivot.y));
        } else if (drag_ == Drag::Rotating) {
            const BLPoint pivot = rotatePivot(alt);
            radians_ = boxhandles::rotateDrag(pivot, pressAt_, event.document, shift);
            m = Matrix2D::translation(-pivot.x, -pivot.y).then(Matrix2D::rotation(radians_)).then(Matrix2D::translation(pivot.x, pivot.y));
        } else if (drag_ == Drag::Pivot) {
            if (!pivotEditor_.previewPivotMove(pivotPoint(event))) {
                context_.say(pivotEditor_.message());
            }
            context_.canvas.style().markDirty();
            return;
        } else {
            return;
        }
        if (!session_.preview(m)) {
            context_.say(session_.message());
        }
        context_.canvas.style().markDirty();
    }

    void SelectTool::finishDrag(const ToolEvent& event) {
        updateDrag(event);
        SketchDocument& document = context_.document;
        const Drag drag = drag_;
        drag_ = Drag::None;
        lastSnap_ = SnapResult();
        hold_.reset();
        if (drag == Drag::Pivot) {
            pivotPress_.reset();
            if (pivotEditor_.commit()) {
                context_.say("Move Pivot");
            }
            context_.canvas.style().markDirty();
            return;
        }
        if (drag == Drag::TextBox) {
            const std::size_t steps = document.undoStack().depth();
            document.commitGraphEdit(*boxBefore_, "Resize Text Box");
            boxBefore_.reset();
            if (document.undoStack().depth() != steps) {
                context_.say("Resize Text Box");
            }
            context_.canvas.style().markDirty();
            return;
        }
        const bool duplicate = !copies_.empty();
        const char* what = drag == Drag::Moving ? "Move" : drag == Drag::Scaling ? "Scale" : "Rotate";
        const bool committed = session_.commit(what);
        if (duplicate) {
            if (committed) {
                document.undoStack().mergeSince(duplicateMark_, duplicateStep_);
            }
            if (context_.duplicatedByDrag) {
                context_.duplicatedByDrag(copies_, float(delta_.x), float(delta_.y));
            }
            context_.say(duplicateStep_);
        } else if (committed) {
            context_.say(document.undoStack().undoDescription());
        }
        copies_.clear();
        originals_.clear();
        context_.canvas.style().markDirty();
    }

    void SelectTool::cancelDrag() {
        const bool started = dragging();
        const bool pivot = drag_ == Drag::Pivot, textBox = drag_ == Drag::TextBox;
        drag_ = Drag::None;
        lastSnap_ = SnapResult();
        hold_.reset();
        pivotPress_.reset();
        if (!started) {
            return;
        }
        if (pivot) {
            pivotEditor_.cancel();
            context_.canvas.style().markDirty();
            return;
        }
        if (textBox) {
            context_.document.restoreGraph(*boxBefore_);
            boxBefore_.reset();
            context_.canvas.style().markDirty();
            return;
        }
        session_.cancel();
        if (!copies_.empty()) {
            context_.document.undoStack().rollbackTo(duplicateMark_);
            context_.selection.selectNodes(originals_, SelectionModel::Combine::Replace);
        }
        copies_.clear();
        originals_.clear();
        context_.canvas.style().markDirty();
    }

    NodeRef SelectTool::boxedText() const {
        SketchDocument& document = context_.document;
        const std::vector<NodeRef>& items = context_.selection.items();
        const NodeRef item = items.size() == 1 ? document.itemOf(items.front()) : kNoNode;
        if (!item.valid() || !document.isAreaText(item) || document.itemLocked(item)) {
            return kNoNode;
        }
        const jitnodes::Matrix2D m = document.textToDocument(item);
        const double tolerance = 1e-6 * (std::abs(m.a) + std::abs(m.d));
        const bool upright = std::abs(m.b) <= tolerance && std::abs(m.c) <= tolerance && m.a > 0.0 && m.d > 0.0;
        return upright && m.invertible() ? item : kNoNode;
    }

    BLBox SelectTool::textBoxOf(const NodeRef& text) const {
        const BLBox box = context_.document.textBox(text);
        const jitnodes::Matrix2D m = context_.document.textToDocument(text);
        const auto [x0, y0] = m.apply(box.x0, box.y0);
        const auto [x1, y1] = m.apply(box.x1, box.y1);
        return BLBox(x0, y0, x1, y1);
    }

    void SelectTool::resizeTextBox(const ToolEvent& event) {
        const bool corner = handle_.hx != 0 && handle_.hy != 0;
        const boxhandles::Scale scale = boxhandles::scaleDrag(gestureBox_, handle_, event.document, (event.keys & kmAlt) != 0,
                                                              (event.keys & kmShift) != 0 && corner, false);
        sx_ = scale.sx;
        sy_ = scale.sy;
        const jitnodes::Matrix2D back = context_.document.textToDocument(boxedText_).inverse();
        const auto [x0, y0] = back.apply(scale.pivot.x + (gestureBox_.x0 - scale.pivot.x) * sx_, scale.pivot.y + (gestureBox_.y0 - scale.pivot.y) * sy_);
        const auto [x1, y1] = back.apply(scale.pivot.x + (gestureBox_.x1 - scale.pivot.x) * sx_, scale.pivot.y + (gestureBox_.y1 - scale.pivot.y) * sy_);
        context_.document.setTextBoxLive(boxedText_, BLBox(x0, y0, x1, y1));
    }

    std::optional<BLBox> SelectTool::handleBox() const {
        if (drag_ != Drag::None || marquee_.active() || scrub_.scrubbing() || !context_.documentOpen() || context_.graphShown() ||
            context_.canvas.isParallax()) {
            return std::nullopt;
        }
        if (const NodeRef text = boxedText(); text.valid()) {
            return textBoxOf(text);
        }
        std::vector<NodeRef> unlocked;
        for (const NodeRef& item : context_.selection.items()) {
            if (!context_.document.itemLocked(item) && !context_.document.isPathText(context_.document.itemOf(item))) {
                unlocked.push_back(item);
            }
        }
        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
        if (unlocked.empty() || !context_.document.itemsBox(unlocked, x0, y0, x1, y1, context_.selection.transformMode())) {
            return std::nullopt;
        }
        if (x0 == x1 && y0 == y1) {
            return std::nullopt;   // a light is a point: there is nothing to scale or turn
        }
        return BLBox(x0, y0, x1, y1);
    }

    std::vector<DimensionEditor::PivotMark> SelectTool::pivotMarks() const {
        if (drag_ != Drag::Pivot && !handleBox().has_value()) {
            return {};
        }
        if (drag_ != Drag::Pivot &&
            context_.document.transformItemsOf(context_.selection.items(), context_.selection.transformMode()).size() != 1) {
            return {};   // several items turn about the box's centre: their own pivots are not shown
        }
        return selectedPivots();
    }

    bool SelectTool::withinSelectedObject(const NodeRef& node) const {
        const std::vector<NodeRef> targets = context_.document.transformItemsOf(context_.selection.items(), context_.selection.transformMode());
        for (NodeRef up = context_.selection.enclosing(node); up.valid(); up = context_.selection.enclosing(up)) {
            if (std::find(targets.begin(), targets.end(), up) != targets.end()) {
                return true;
            }
        }
        return false;
    }

    std::vector<DimensionEditor::PivotMark> SelectTool::selectedPivots() const {
        SketchDocument& document = context_.document;
        const std::vector<NodeRef> targets = document.transformItemsOf(context_.selection.items(), context_.selection.transformMode());
        DimensionEditor editor(document, context_.selection);
        std::vector<DimensionEditor::PivotMark> marks = editor.pivots();
        marks.erase(std::remove_if(marks.begin(), marks.end(),
                                   [&](const DimensionEditor::PivotMark& mark) {
                                       const NodeRef item = document.transformItemOf(mark.owner, context_.selection.transformMode());
                                       return std::find(targets.begin(), targets.end(), item) == targets.end() || document.itemLocked(item);
                                   }),
                    marks.end());
        return marks;
    }

    BoxHandle SelectTool::handleAt(const BLPoint& document) const {
        const std::optional<BLBox> box = handleBox();
        return box.has_value() ? boxhandles::at(*box, document, double(context_.canvas.zoom())) : BoxHandle();
    }

    NodeRef SelectTool::selectedArtboard() const {
        const std::vector<NodeRef>& items = context_.selection.items();
        return items.size() == 1 && context_.document.isArtboard(items.front()) ? items.front() : NodeRef();
    }

    std::optional<CameraFrame> SelectTool::selectedCamera() const {
        const std::vector<NodeRef>& items = context_.selection.items();
        if (items.size() != 1 || !context_.document.isCamera(items.front()) || !context_.documentOpen() || context_.graphShown()) {
            return std::nullopt;
        }
        for (const CameraFrame& frame : context_.canvas.cameraFrames()) {
            if (frame.camera == items.front()) {
                return frame;
            }
        }
        return std::nullopt;
    }

    std::pair<NodeRef, CameraPart> SelectTool::cameraPartAt(const Point& pt) const {
        if (!context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return {NodeRef(), CameraPart::None};
        }
        const BLPoint at(double(pt.x), double(pt.y));
        if (context_.selection.transformMode() == TransformMode::Object) {
            if (const std::optional<CameraFrame> chosen = selectedCamera()) {
                const CameraPart part = cameraframe::partAt(*chosen, at, true);
                if (part == CameraPart::Zoom || part == CameraPart::Turn) {
                    return {chosen->camera, part};
                }
            }
        }
        const std::optional<CameraFrame> under = context_.canvas.cameraAt(pt);
        return under ? std::make_pair(under->camera, cameraframe::partAt(*under, at, false)) : std::make_pair(NodeRef(), CameraPart::None);
    }

    std::optional<CursorKind> SelectTool::cursorAt(const ToolEvent& event) const {
        if (context_.canvas.isCameraView()) {
            return lightDrag_.pressed() || context_.canvas.lightAt(event.view) ? std::optional<CursorKind>(CursorKind::SizeAll) : std::nullopt;
        }
        if (artboardDrag_.dragging()) {
            return artboardDrag_.cursor();
        }
        if (cameraDrag_.dragging()) {
            return cameraDrag_.cursor();
        }
        if (drag_ == Drag::Moving || drag_ == Drag::Pivot || (drag_ == Drag::Pressed && pivotPress_.has_value())) {
            return CursorKind::SizeAll;
        }
        if (drag_ == Drag::Scaling || drag_ == Drag::Rotating || drag_ == Drag::TextBox || (drag_ == Drag::Pressed && handle_.valid)) {
            return boxhandles::cursor(handle_);
        }
        if (pathTextDrag_.pressed()) {
            return CursorKind::SizeAll;
        }
        if (kerningDrag_.pressed()) {
            return CursorKind::SizeWE;
        }
        if (drag_ != Drag::None || event.buttons != 0) {
            return std::nullopt;
        }
        if (pathTextDrag_.over(event.view)) {
            return CursorKind::SizeAll;
        }
        if (kerningDrag_.over(event.view)) {
            return CursorKind::SizeWE;
        }
        if (boxhandles::pivotAt(pivotMarks(), event.document, double(context_.canvas.zoom())).has_value()) {
            return CursorKind::SizeAll;
        }
        const BoxHandle under = handleAt(event.document);
        if (under.valid) {
            return boxhandles::cursor(under);
        }
        const CameraPart part = context_.selection.transformMode() == TransformMode::Object ? cameraPartAt(event.view).second : CameraPart::None;
        return part != CameraPart::None ? std::optional<CursorKind>(CameraDrag::cursorFor(part)) : std::nullopt;
    }

    bool SelectTool::nudge(int dx, int dy, bool large) {
        SketchDocument& document = context_.document;
        newui::UndoStack& stack = document.undoStack();
        std::vector<NodeRef> items = context_.selection.items();
        std::sort(items.begin(), items.end());
        if (items.empty()) {
            return false;
        }
        const double step = context_.settings.nudgeDistance * (large ? 10.0 : 1.0);
        const double now = newui::performanceNowSeconds();
        const bool inRun = nudgeDepth_ == stack.depth() && !stack.canRedo() && stack.canUndo() && stack.undoDescription() == nudgeStep_ &&
                           now - nudgeTime_ <= 1.0 && items == nudgeItems_;
        const std::size_t mark = inRun ? nudgeMark_ : stack.depth();
        SketchDocument::TransformResult result;
        try {
            if (const NodeRef artboard = selectedArtboard(); artboard.valid()) {
                document.moveArtboard(artboard, dx * step, dy * step, context_.settings.artboardsMoveArtwork);
                result.changed = 1;
            } else if (items.size() == 1 && document.isCamera(items.front())) {
                if (context_.selection.transformMode() != TransformMode::Object) {
                    context_.say("Object mode (`) moves a camera");
                    return false;
                }
                const Camera camera = document.camera(items.front());
                document.setCameraFraming(items.front(), BLPoint(camera.centre.x + dx * step, camera.centre.y + dy * step), camera.zoom, camera.rotation);
                result.changed = 1;
            } else {
                result = document.transformItems(items, jitnodes::Matrix2D::translation(dx * step, dy * step), "Nudge", context_.selection.transformMode());
            }
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        if (result.changed == 0) {
            context_.say(result.skipped > 0 ? "The selection is locked" : "Nothing to nudge");
            return false;
        }
        nudgeStep_ = stack.undoDescription();
        if (inRun) {
            stack.mergeSince(mark, nudgeStep_);
        }
        nudgeMark_ = mark;
        nudgeDepth_ = stack.depth();
        nudgeTime_ = now;
        nudgeItems_ = items;
        context_.canvas.style().markDirty();
        return true;
    }

    std::string SelectTool::readout() const {
        const SketchDocument& document = context_.document;
        if (drag_ == Drag::Moving) {
            return "dx " + sizetext::format(document, delta_.x) + "  dy " + sizetext::format(document, delta_.y);
        }
        if (drag_ == Drag::Scaling || drag_ == Drag::TextBox) {
            const double w = std::abs((gestureBox_.x1 - gestureBox_.x0) * sx_), h = std::abs((gestureBox_.y1 - gestureBox_.y0) * sy_);
            return sizetext::format(document, w) + " \xC3\x97 " + sizetext::format(document, h);
        }
        if (drag_ == Drag::Rotating) {
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f\xC2\xB0", radians_ * 180.0 / 3.14159265358979323846);
            return text;
        }
        return std::string();
    }

    void SelectTool::inputMove(const ToolEvent& event) {
        if (scrub_.scrubbing()) {
            scrub_.move(event.view, event.keys);
            return;
        }
        if (context_.canvas.isCameraView()) {
            lightDrag_.move(event);
            return;
        }
        if (artboardDrag_.pressed()) {
            artboardDrag_.move(event);
            return;
        }
        if (cameraDrag_.pressed()) {
            cameraDrag_.move(event);
            return;
        }
        if (pathTextDrag_.pressed()) {
            pathTextDrag_.move(event);
            return;
        }
        if (kerningDrag_.pressed()) {
            kerningDrag_.move(event);
            return;
        }
        if (drag_ != Drag::None) {
            pointerView_ = event.view;
            if ((event.buttons & mbmLeftButton) == 0) {
                cancelDrag();
                return;
            }
            if (drag_ == Drag::Pressed) {
                const double distance = std::hypot(double(event.view.x - pressView_.x), double(event.view.y - pressView_.y));
                if (distance >= kDragPixels) {
                    beginDrag(event);
                }
                return;
            }
            updateDrag(event);
            return;
        }
        if (!marquee_.active()) {
            if (event.buttons == 0 && !context_.canvas.isParallax() && !kerningDrag_.over(event.view) && !pathTextDrag_.over(event.view)) {
                scrub_.hover(event.view);
            } else {
                scrub_.hide();
            }
            return;
        }
        marquee_.moveTo(event.view);
        if (marquee_.moved() || marquee_.polygonOpen()) {
            updateMarqueeHits();
        }
        context_.canvas.style().markDirty();
    }

    void SelectTool::inputUp(const ToolEvent& event) {
        if (context_.canvas.isCameraView()) {
            lightDrag_.release(event);
            return;
        }
        if (artboardDrag_.pressed()) {
            artboardDrag_.release(event);
            return;
        }
        if (cameraDrag_.pressed()) {
            cameraDrag_.release(event);
            return;
        }
        if (pathTextDrag_.pressed()) {
            pathTextDrag_.release(event);
            return;
        }
        if (kerningDrag_.pressed()) {
            kerningDrag_.release(event);
            return;
        }
        if (drag_ == Drag::Pressed) {
            drag_ = Drag::None;
            pivotPress_.reset();
            if (clickSelectsAlone_) {
                selectAt(event.view, false);
            }
            clickSelectsAlone_ = false;
            return;
        }
        if (dragging()) {
            pointerView_ = event.view;
            finishDrag(event);
            return;
        }
        if (!marquee_.active() || marquee_.polygonOpen()) {
            return;
        }
        if (marquee_.moved()) {
            finishMarquee();
            return;
        }
        const bool ring = marquee_.ringOnClick();
        cancel();
        if (ring) {
            context_.openRing();
        } else if ((pressKeys_ & (kmShift | kmCtrl | kmAlt)) == 0 && context_.selection.leaveSymbol()) {   // a click beside what is edited
            context_.say("Left the symbol");
        } else if ((pressKeys_ & (kmShift | kmCtrl | kmAlt)) == 0 && context_.selection.transformMode() == TransformMode::Object &&
                   !context_.selection.isolation().valid()) {
            if (const std::optional<NodeRef> artboard = context_.document.artboardAt(event.document)) {
                chooseArtboard(context_, *artboard);
            }
        }
    }

    bool SelectTool::keyUp(const ToolKeyEvent& event) {
        return scrub_.keyUp(event);
    }

    bool SelectTool::keyDown(const ToolKeyEvent& event) {
        if (scrub_.keyDown(event)) {
            return true;
        }
        const bool shift = (event.mask & kmShift) != 0;
        if (context_.canvas.isCameraView()) {
            if (lightDrag_.pressed() && event.vk == vkEscape) {
                lightDrag_.cancel();
                context_.say("Cancelled");
            }
            return lightDrag_.pressed() || event.vk == vkEscape;
        }
        if (artboardDrag_.dragging() || cameraDrag_.dragging()) {
            if (event.vk == vkEscape) {
                artboardDrag_.cancel();
                cameraDrag_.cancel();
                context_.say("Cancelled");
            }
            return true;
        }
        if (kerningDrag_.pressed() || pathTextDrag_.pressed()) {
            if (event.vk == vkEscape) {
                kerningDrag_.cancel();
                pathTextDrag_.cancel();
                context_.say("Cancelled");
            }
            return true;
        }
        if (dragging()) {
            if (event.vk == vkEscape) {
                cancelDrag();
                context_.say("Cancelled");
            }
            return true;
        }
        if (event.vk == vkEscape) {
            drag_ = Drag::None;
        }
        const bool arrow = event.vk == vkLeftArrow || event.vk == vkRightArrow || event.vk == vkUpArrow || event.vk == vkDownArrow;
        if (arrow && !marquee_.active() && context_.documentOpen() && !context_.graphShown() && !context_.selection.empty()) {
            const int dx = event.vk == vkLeftArrow ? -1 : event.vk == vkRightArrow ? 1 : 0;
            const int dy = event.vk == vkUpArrow ? -1 : event.vk == vkDownArrow ? 1 : 0;
            nudge(dx, dy, shift);
            return true;
        }
        if (marquee_.active()) {
            if (event.vk == vkEscape) {
                cancel();
                context_.say("Selection cancelled");
                return true;
            }
            if (event.vk == vkReturn && marquee_.canClose()) {
                finishMarquee();
                return true;
            }
        }
        if (event.vk == vkEscape && !shift && !context_.graphShown() && context_.selection.exitGroup()) {
            context_.say("Left the group");
            return true;
        }
        if (event.vk == vkEscape && !shift && !context_.graphShown() && !context_.selection.empty()) {
            context_.selection.clear();
            context_.say("Selection cleared");
            return true;
        }
        if (event.vk == vkLetterM && shift && !marquee_.active() && context_.documentOpen()) {
            cycleRegion();
            return true;
        }
        return false;
    }

    void SelectTool::beginMarquee(const Point& pt, bool secondary, std::uint32_t keys) {
        if (marquee_.polygonOpen()) {
            if (marquee_.addCorner(pt)) {
                finishMarquee();
            } else {
                updateMarqueeHits();
                context_.canvas.style().markDirty();
            }
            return;
        }
        const Settings& settings = context_.settings;
        RegionMode mode = settings.selectContainment == Settings::SelectContainment::Touches ? RegionMode::Touches : RegionMode::Inside;
        if (settings.selectTwoButton) {
            mode = secondary ? RegionMode::Touches : RegionMode::Inside;
        }
        SelectionModel::Combine how = SelectionModel::Combine::Replace;
        if ((keys & kmAlt) != 0) {
            how = SelectionModel::Combine::Subtract;
        } else if ((keys & (kmShift | kmCtrl)) != 0) {
            how = SelectionModel::Combine::Add;
        }
        marquee_.begin(settings.selectRegion, pt, mode, how, secondary);
        marqueeHits_.clear();
    }

    void SelectTool::updateMarqueeHits() {
        marqueeHits_.clear();
        const jitnodes::GeometryHandle artwork = context_.canvas.artwork();
        const std::vector<Point> outline = marquee_.outline();
        if (artwork == nullptr || outline.size() < 3) {
            return;
        }
        std::vector<BLPoint> region;
        region.reserve(outline.size());
        for (const Point& p : outline) {
            region.push_back(context_.canvas.toDocument(p));
        }
        marqueeHits_ = ShapeGeometry(*artwork).keysInRegion(region, marquee_.mode());
        marqueeHits_.erase(std::remove_if(marqueeHits_.begin(), marqueeHits_.end(),
                                          [this](const std::string& key) { return context_.selection.isShapeKeyDimmed(key); }),
                           marqueeHits_.end());
    }

    void SelectTool::finishMarquee() {
        if (!marquee_.active()) {
            return;
        }
        if (context_.canvas.artwork() == nullptr && !context_.document.childrenOf().empty()) {
            // The artwork did not cook (artwork() answers null for an error): that is not "the marquee took nothing", so the selection stays.
            cancel();
            context_.say("The artwork could not be read, so the selection was not changed");
            return;
        }
        updateMarqueeHits();
        const std::size_t count = marqueeHits_.size();
        context_.selection.selectNodes(picked(marqueeHits_), marquee_.how());
        cancel();
        context_.say(std::to_string(count) + (count == 1 ? " shape" : " shapes"));
    }

    void SelectTool::cycleRegion() {
        static constexpr const char* names[] = {"Rectangle", "Ellipse", "Freehand", "Polygon"};
        Settings& settings = context_.settings;
        settings.selectRegion = Settings::SelectRegion((int(settings.selectRegion) + 1) % 4);
        context_.say(std::string("Select region: ") + names[int(settings.selectRegion)]);
        context_.saveSettings();
    }

    void SelectTool::selectAll() {
        const jitnodes::GeometryHandle artwork = context_.documentOpen() ? context_.canvas.artwork() : nullptr;
        std::vector<std::string> keys;
        if (artwork != nullptr) {
            for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
                if (!shape.key.empty()) {
                    keys.push_back(std::string(shape.key));
                }
            }
        }
        keys.erase(std::remove_if(keys.begin(), keys.end(), [this](const std::string& key) { return context_.selection.isShapeKeyDimmed(key); }), keys.end());
        context_.selection.selectNodes(picked(keys), SelectionModel::Combine::Replace);
        const std::size_t count = context_.selection.items().size();
        context_.say(std::to_string(count) + (count == 1 ? " shape" : " shapes"));
    }

    bool SelectTool::cycle(int step) {
        SelectionModel& selection = context_.selection;
        const jitnodes::GeometryHandle artwork = context_.documentOpen() && !selection.empty() ? context_.canvas.artwork() : nullptr;
        if (artwork == nullptr) {
            return false;
        }
        std::vector<std::string> keys;
        std::size_t first = 0, last = 0;
        bool found = false;
        for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
            if (shape.key.empty() || selection.isShapeKeyDimmed(std::string(shape.key))) {
                continue;
            }
            keys.push_back(std::string(shape.key));
            if (selection.isShapeKeySelected(keys.back())) {
                if (!found) {
                    first = keys.size() - 1;
                }
                last = keys.size() - 1;
                found = true;
            }
        }
        if (keys.empty() || !found) {
            return false;   // what is selected is not a shape (a node of the graph): Tab keeps its other job
        }
        const std::size_t count = keys.size();
        const std::size_t next = step > 0 ? (last + 1) % count : (first + count - 1) % count;
        selection.set(selection.pickShapeKey(keys[next]));
        context_.say("Shape " + std::to_string(next + 1) + " of " + std::to_string(count));
        return true;
    }

    void SelectTool::setTransformMode(TransformMode mode) {
        cancelDrag();
        context_.selection.setTransformMode(mode);
        context_.say(mode == TransformMode::Object ? "Object mode: changes the object's own transform (` for Local)"
                                                   : "Local mode: changes the shape's local transform (` for Object)");
        context_.canvas.style().markDirty();
    }

    void SelectTool::toggleTransformMode() {
        setTransformMode(context_.selection.transformMode() == TransformMode::Object ? TransformMode::Local : TransformMode::Object);
    }

    void SelectTool::paintOverlay(BLContext& ctx) const {
        if (const std::optional<CameraFrame> camera = selectedCamera()) {
            const Rect client = context_.canvas.getClientBounds();
            const std::uint32_t tone = Theme::current().objectMode;
            cameraframe::paintOutside(ctx, *camera, BLRect(client.left(), client.top(), client.width(), client.height()));
            cameraframe::paint(ctx, *camera, tone, true);
            if (context_.selection.transformMode() == TransformMode::Object) {
                cameraframe::paintHandles(ctx, *camera, tone);
            }
        }
        if (context_.settings.showTypeGuides && context_.documentOpen() && !context_.graphShown() && !context_.canvas.isCameraView()) {
            for (const NodeRef& text : selectedTexts(context_)) {
                paintTypeGuides(ctx, context_, text);
            }
        }
        kerningDrag_.paint(ctx);
        scrub_.paint(ctx);
        const BLPoint documentOrigin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const double zoom = double(context_.canvas.zoom());
        if (drag_ == Drag::TextBox) {
            const BLBox box = textBoxOf(boxedText_);
            ctx.stroke_rect(BLRect(documentOrigin.x + box.x0 * zoom, documentOrigin.y + box.y0 * zoom, (box.x1 - box.x0) * zoom, (box.y1 - box.y0) * zoom),
                            rgb(Theme::current().accent));
            paintTextOverflow(ctx, context_, boxedText_);
        }
        if (const std::optional<BLBox> box = handleBox()) {
            if (const NodeRef text = boxedText(); text.valid()) {
                paintTextOverflow(ctx, context_, text);
            }
            const Theme& theme = Theme::current();
            boxhandles::paint(ctx, *box, documentOrigin, zoom, context_.selection.transformMode() == TransformMode::Object ? theme.objectMode : theme.accent);
        }
        if (const NodeRef artboard = selectedArtboard(); artboard.valid() && context_.documentOpen() && !context_.graphShown()) {
            const BLRect rect = context_.document.artboard(artboard).rect;
            ctx.set_stroke_width(2.0);
            ctx.stroke_rect(BLRect(documentOrigin.x + rect.x * zoom, documentOrigin.y + rect.y * zoom, rect.w * zoom, rect.h * zoom),
                            rgb(Theme::current().objectMode));
            ctx.set_stroke_width(1.0);
        }
        artboardDrag_.paint(ctx);
        cameraDrag_.paint(ctx);
        boxhandles::paintPivots(ctx, pivotMarks(), documentOrigin, zoom);
        pathTextDrag_.paint(ctx);
        if (dragging()) {
            paintSnap(ctx, lastSnap_, documentOrigin, zoom);
            boxhandles::paintReadout(ctx, readout(), BLPoint(double(pointerView_.x), double(pointerView_.y)));
        }
        if (!marquee_.active() || !(marquee_.moved() || marquee_.polygonOpen())) {
            return;
        }
        const jitnodes::GeometryHandle artwork = context_.canvas.artwork();
        if (artwork == nullptr) {
            return;
        }
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        ctx.set_stroke_width(2.0);
        // Inside is the accent colour; touching is drawn in the highlight tone so the two read apart without a dash.
        const std::uint32_t tone = marquee_.mode() == RegionMode::Touches ? Theme::current().highlight : Theme::current().accent;
        const ShapeGeometry shapeGeometry(*artwork);
        for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
            if (std::find(marqueeHits_.begin(), marqueeHits_.end(), std::string(shape.key)) != marqueeHits_.end()) {
                ctx.stroke_path(shapeGeometry.outline(shape, origin.x, origin.y, double(context_.canvas.zoom())), rgb(tone));
            }
        }
        const std::vector<Point> outline = marquee_.outline();
        if (outline.size() >= 2) {
            BLPath region;
            region.move_to(double(outline.front().x), double(outline.front().y));
            for (std::size_t i = 1; i < outline.size(); ++i) {
                region.line_to(double(outline[i].x), double(outline[i].y));
            }
            if (!marquee_.polygonOpen()) {
                region.close();
            }
            ctx.set_stroke_width(1.0);
            ctx.fill_path(region, BLRgba32((0x33u << 24) | (tone & 0xFFFFFFu)));
            ctx.stroke_path(region, rgb(tone));
        }
    }

    std::vector<ToolOption> SelectTool::options() {
        Settings& settings = context_.settings;
        const auto save = [this] { context_.saveSettings(); };
        std::vector<ToolOption> list;

        ToolOption mode;
        mode.id = "transformMode";
        mode.label = "Changes (`)";
        mode.kind = ToolOption::Kind::Choice;
        mode.choices = {"Object", "Local"};
        mode.reset = 1.0;
        mode.get = [this] { return context_.selection.transformMode() == TransformMode::Object ? 0.0 : 1.0; };
        mode.set = [this](double v) { setTransformMode(v < 0.5 ? TransformMode::Object : TransformMode::Local); };
        list.push_back(mode);

        ToolOption region;
        region.id = "region";
        region.label = "Region";
        region.kind = ToolOption::Kind::Choice;
        region.choices = {"Rectangle", "Ellipse", "Freehand", "Polygon"};
        region.get = [&settings] { return double(int(settings.selectRegion)); };
        region.set = [&settings, save](double v) {
            settings.selectRegion = Settings::SelectRegion(std::clamp(int(v), 0, 3));
            save();
        };
        list.push_back(region);

        ToolOption two;
        two.id = "secondTouches";
        two.label = "Secondary button picks what it touches";
        two.kind = ToolOption::Kind::Toggle;
        two.reset = 1.0;
        two.get = [&settings] { return settings.selectTwoButton ? 1.0 : 0.0; };
        two.set = [&settings, save](double v) {
            settings.selectTwoButton = v >= 0.5;
            save();
        };
        list.push_back(two);

        ToolOption containment;
        containment.id = "containment";
        containment.label = "Containment";
        containment.kind = ToolOption::Kind::Choice;
        containment.choices = {"Inside", "Touches"};
        containment.get = [&settings] { return double(int(settings.selectContainment)); };
        containment.set = [&settings, save](double v) {
            settings.selectContainment = Settings::SelectContainment(std::clamp(int(v), 0, 1));
            save();
        };
        containment.enabled = [&settings] { return !settings.selectTwoButton; };   // the two buttons decide it otherwise
        list.push_back(containment);

        ToolOption by;
        by.id = "selectBy";
        by.label = "Select by";
        by.kind = ToolOption::Kind::Action;
        by.choices = {"By...", "Similar"};
        by.set = [this](double v) {
            if (v < 0.5) {
                if (context_.showSelectBy) {
                    context_.showSelectBy();
                }
            } else if (context_.selectSimilar) {
                context_.selectSimilar();
            }
        };
        list.push_back(by);

        ToolOption scrubKeys;
        scrubKeys.id = "scrubKeys";
        scrubKeys.label = "Scrub keys on a resting pointer";
        scrubKeys.kind = ToolOption::Kind::Toggle;
        scrubKeys.reset = 1.0;
        scrubKeys.get = [&settings] { return settings.scrubKeys ? 1.0 : 0.0; };
        scrubKeys.set = [this, &settings, save](double v) {
            settings.scrubKeys = v >= 0.5;
            if (!settings.scrubKeys) {
                scrub_.cancel();
            }
            save();
        };
        list.push_back(scrubKeys);

        ToolOption hints;
        hints.id = "scrubHints";
        hints.label = "Scrub hints";
        hints.kind = ToolOption::Kind::Choice;
        hints.choices = {"Full", "Keys only"};
        hints.get = [&settings] { return double(int(settings.scrubHints)); };
        hints.set = [&settings, save](double v) {
            settings.scrubHints = Settings::ScrubHints(std::clamp(int(v), 0, 1));
            save();
        };
        hints.enabled = [&settings] { return settings.scrubKeys; };
        list.push_back(hints);
        return list;
    }

}
