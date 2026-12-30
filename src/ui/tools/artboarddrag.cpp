#include "curvy/ui/tools/artboarddrag.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/snapmark.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kDragPixels = 3.0;   // a press that moves less than this is a click

        BLBox boxOf(const BLRect& rect) {
            return BLBox(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h);
        }

    }

    void chooseArtboard(const ToolContext& context, const NodeRef& artboard) {
        try {
            context.document.setActiveArtboard(artboard);
        } catch (const std::runtime_error& problem) {
            context.say(problem.what());
            return;
        }
        if (context.selection.items() != std::vector<NodeRef>{artboard}) {
            context.selection.set(artboard);
            context.showSelection();
        }
        context.say(objectLabel(context.document.node(artboard)));
    }

    ArtboardDrag::ArtboardDrag(const ToolContext& context)
        : context_(context), session_(context_.document), snapper_(context_.document, &context_.settings.snap, context_.snaps) {}

    void ArtboardDrag::press(const NodeRef& artboard, const BoxHandle& handle, const ToolEvent& event) {
        cancel();
        artboard_ = artboard;
        handle_ = handle;
        pressAt_ = event.document;
        pressView_ = pointer_ = event.view;
        pressKeys_ = event.keys;
        phase_ = Phase::Pressed;
    }

    void ArtboardDrag::begin(const ToolEvent& event) {
        SketchDocument& document = context_.document;
        const bool withArtwork = context_.settings.artboardsMoveArtwork;
        phase_ = Phase::None;
        original_ = NodeRef();
        std::vector<NodeRef> artwork;
        try {
            if (!handle_.valid && (pressKeys_ & kmAlt) != 0) {
                duplicateMark_ = document.undoStack().depth();
                const SketchDocument::ArtboardCopy copy = document.duplicateArtboard(artboard_, 0.0, 0.0, withArtwork);
                original_ = artboard_;
                artboard_ = copy.artboard;
                artwork = copy.artwork;
                chooseArtboard(context_, artboard_);
            } else if (!handle_.valid && withArtwork) {
                artwork = document.artworkOn(artboard_);
            }
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return;
        }
        if (!session_.begin(artboard_, artwork)) {
            const std::string why = session_.message();
            if (original_.valid()) {
                document.undoStack().rollbackTo(duplicateMark_);
                chooseArtboard(context_, original_);
            }
            context_.say(why);
            return;
        }
        if (session_.skipped() > 0) {
            context_.say(std::to_string(session_.skipped()) + (session_.skipped() == 1 ? " locked item stays" : " locked items stay"));
        }
        snapper_.leaveOutArtboard(artboard_);
        hold_.emplace(context_.snaps, artwork);
        phase_ = handle_.valid ? Phase::Resizing : Phase::Moving;
        update(event);
    }

    BLRect ArtboardDrag::movedRect(const ToolEvent& event) {
        BLPoint travel(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        lastSnap_ = SnapResult();
        if ((event.keys & kmShift) != 0) {
            travel = boxhandles::steppedTravel(travel);
        } else if ((event.keys & kmCtrl) == 0) {
            const std::vector<BLPoint> points = boxhandles::snapPoints(boxOf(session_.start()));
            const double zoom = double(context_.canvas.zoom());
            const Snapper::MoveResult result = snapper_.move(points, travel, zoom);
            lastSnap_ = result.hit;
            travel = result.delta;
        }
        BLRect rect = session_.start();
        rect.x += travel.x;
        rect.y += travel.y;
        if (!lastSnap_.snapped()) {
            rect.x = std::round(rect.x);
            rect.y = std::round(rect.y);
        }
        return rect;
    }

    BLRect ArtboardDrag::resizedRect(const ToolEvent& event) {
        const BLBox box = boxOf(session_.start());
        const bool proportional = (event.keys & kmShift) != 0, aboutCentre = (event.keys & kmAlt) != 0;
        const bool snaps = (event.keys & kmCtrl) == 0;
        const double zoom = double(context_.canvas.zoom());
        const BLPoint held = boxhandles::point(box, handle_, zoom);
        BLPoint at(handle_.hx != 0 ? held.x + event.document.x - pressAt_.x : held.x, handle_.hy != 0 ? held.y + event.document.y - pressAt_.y : held.y);
        lastSnap_ = SnapResult();
        if (snaps && proportional) {
            const BLPoint pivot = boxhandles::scaleDrag(box, handle_, at, aboutCentre, true, false).pivot;
            const double length = std::hypot(held.x - pivot.x, held.y - pivot.y);
            const BLPoint direction((held.x - pivot.x) / length, (held.y - pivot.y) / length);
            const double along = (at.x - pivot.x) * direction.x + (at.y - pivot.y) * direction.y;
            if (along > 0.0) {
                lastSnap_ = snapper_.snapOnRay(pivot, direction, BLPoint(pivot.x + direction.x * along, pivot.y + direction.y * along), zoom);
                at = lastSnap_.point;
            }
        } else if (snaps) {
            lastSnap_ = snapper_.snapAligned(at, zoom);
            at = lastSnap_.point;
        }
        const boxhandles::Scale scale = boxhandles::scaleDrag(box, handle_, at, aboutCentre, proportional, false);
        BLBox now(scale.pivot.x + (box.x0 - scale.pivot.x) * scale.sx, scale.pivot.y + (box.y0 - scale.pivot.y) * scale.sy,
                  scale.pivot.x + (box.x1 - scale.pivot.x) * scale.sx, scale.pivot.y + (box.y1 - scale.pivot.y) * scale.sy);
        if (!lastSnap_.snapped() && !proportional) {
            const auto whole = [](double was, double& value) {
                if (value != was) {
                    value = std::round(value);
                }
            };
            whole(box.x0, now.x0);
            whole(box.y0, now.y0);
            whole(box.x1, now.x1);
            whole(box.y1, now.y1);
        }
        return BLRect(now.x0, now.y0, (std::max)(now.x1 - now.x0, 1.0), (std::max)(now.y1 - now.y0, 1.0));
    }

    void ArtboardDrag::update(const ToolEvent& event) {
        if (!session_.preview(phase_ == Phase::Moving ? movedRect(event) : resizedRect(event))) {
            context_.say(session_.message());
        }
        context_.canvas.style().markDirty();
    }

    void ArtboardDrag::move(const ToolEvent& event) {
        if (!pressed()) {
            return;
        }
        pointer_ = event.view;
        if ((event.buttons & mbmLeftButton) == 0) {
            cancel();
            return;
        }
        if (dragging()) {
            update(event);
        } else if (std::hypot(double(event.view.x - pressView_.x), double(event.view.y - pressView_.y)) >= kDragPixels) {
            begin(event);
        }
    }

    void ArtboardDrag::release(const ToolEvent& event) {
        if (!dragging()) {
            phase_ = Phase::None;
            return;
        }
        pointer_ = event.view;
        update(event);
        const char* const step = phase_ == Phase::Moving ? "Move Artboard" : "Artboard Size";
        phase_ = Phase::None;
        lastSnap_ = SnapResult();
        hold_.reset();
        const bool committed = session_.commit(step);
        if (original_.valid()) {
            const char* const duplicate = "Duplicate Artboard";
            context_.document.undoStack().mergeSince(duplicateMark_, duplicate);
            context_.say(duplicate);
        } else if (committed) {
            context_.say(step);
        }
        original_ = NodeRef();
        context_.canvas.style().markDirty();
    }

    void ArtboardDrag::cancel() {
        const bool started = dragging();
        phase_ = Phase::None;
        lastSnap_ = SnapResult();
        hold_.reset();
        if (!started) {
            return;
        }
        session_.cancel();
        if (original_.valid()) {
            context_.document.undoStack().rollbackTo(duplicateMark_);
            chooseArtboard(context_, original_);
            original_ = NodeRef();
        }
        context_.canvas.style().markDirty();
    }

    CursorKind ArtboardDrag::cursor() const {
        return handle_.valid ? boxhandles::cursor(handle_) : CursorKind::SizeAll;
    }

    std::string ArtboardDrag::readout() const {
        const SketchDocument& document = context_.document;
        if (phase_ == Phase::Moving) {
            return "dx " + sizetext::format(document, session_.rect().x - session_.start().x) + "  dy " +
                   sizetext::format(document, session_.rect().y - session_.start().y);
        }
        if (phase_ == Phase::Resizing) {
            return sizetext::format(document, session_.rect().w) + " \xC3\x97 " + sizetext::format(document, session_.rect().h);
        }
        return std::string();
    }

    void ArtboardDrag::paint(BLContext& ctx) const {
        if (!dragging()) {
            return;
        }
        paintSnap(ctx, lastSnap_, context_.canvas.toView(BLPoint(0.0, 0.0)), double(context_.canvas.zoom()));
        boxhandles::paintReadout(ctx, readout(), BLPoint(double(pointer_.x), double(pointer_.y)));
    }

}
