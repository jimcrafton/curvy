#include "curvy/ui/tools/cameradrag.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sizetext.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/boxhandles.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kDragPixels = 3.0;   // a press that moves less than this is a click
        constexpr double kDegrees = 180.0 / 3.14159265358979323846;
        constexpr double kLeastZoom = 0.01;
        constexpr double kMostZoom = 1000.0;
        constexpr double kTurnStep = 15.0;

    }

    void chooseCamera(const ToolContext& context, const NodeRef& camera) {
        try {
            context.document.setActiveCamera(camera);
        } catch (const std::runtime_error& problem) {
            context.say(problem.what());
            return;
        }
        if (context.selection.items() != std::vector<NodeRef>{camera}) {
            context.selection.set(camera);
            context.showSelection();
        }
        const std::string name = objectLabel(context.document.node(camera));
        context.say(context.selection.transformMode() == TransformMode::Object ? name : name + " (Object mode, `, moves it)");
    }

    CameraDrag::CameraDrag(const ToolContext& context)
        : context_(context), session_(context_.document), snapper_(context_.document, &context_.settings.snap) {}

    void CameraDrag::press(const NodeRef& camera, CameraPart part, const ToolEvent& event) {
        cancel();
        camera_ = camera;
        part_ = part;
        pressAt_ = event.document;
        pressView_ = pointer_ = event.view;
        phase_ = Phase::Pressed;
    }

    void CameraDrag::begin(const ToolEvent& event) {
        phase_ = Phase::None;
        if (context_.selection.transformMode() != TransformMode::Object) {
            context_.say("Object mode (`) moves a camera");
            return;
        }
        if (!session_.begin(camera_)) {
            context_.say(session_.message());
            return;
        }
        turned_ = 0.0;
        turnedFrom_ = pressAt_;
        phase_ = Phase::Dragging;
        update(event);
    }

    BLPoint CameraDrag::pannedCentre(const ToolEvent& event) {
        BLPoint travel(event.document.x - pressAt_.x, event.document.y - pressAt_.y);
        lastSnap_ = SnapResult();
        if ((event.keys & kmShift) != 0) {
            travel = boxhandles::steppedTravel(travel);
        } else if ((event.keys & kmCtrl) == 0) {
            const BLSizeI size = context_.document.outputSize(camera_);
            const std::array<BLPoint, 4> corners = cameras::frame(session_.start(), double(size.w), double(size.h));
            std::vector<BLPoint> points(corners.begin(), corners.end());
            points.push_back(session_.start().centreInDocument());
            const double zoom = double(context_.canvas.zoom());
            Snapper::MoveResult result = snapper_.snapMove(points, travel, zoom);
            if (!result.hit.snapped()) {
                result = snapper_.alignMove(points, travel, zoom);
            }
            lastSnap_ = result.hit;
            travel = result.delta;
        }
        return BLPoint(session_.start().centre.x + travel.x, session_.start().centre.y + travel.y);
    }

    void CameraDrag::update(const ToolEvent& event) {
        const Camera& start = session_.start();
        const BLPoint centre = start.centreInDocument();
        CameraSession::Framing framing{start.centre, start.zoom, start.rotation};
        if (part_ == CameraPart::Zoom) {
            const double was = std::hypot(pressAt_.x - centre.x, pressAt_.y - centre.y);
            const double now = std::hypot(event.document.x - centre.x, event.document.y - centre.y);
            framing.zoom = std::clamp(start.zoom * was / (std::max)(now, 1e-6), kLeastZoom, kMostZoom);
        } else if (part_ == CameraPart::Turn) {
            turned_ += boxhandles::rotateDrag(centre, turnedFrom_, event.document, false) * kDegrees;
            turnedFrom_ = event.document;
            framing.rotation = start.rotation + turned_;
            if ((event.keys & kmShift) != 0) {
                framing.rotation = std::round(framing.rotation / kTurnStep) * kTurnStep;
            }
        } else {
            framing.centre = pannedCentre(event);
        }
        if (!session_.preview(framing)) {
            context_.say(session_.message());
        }
        context_.canvas.style().markDirty();
    }

    void CameraDrag::move(const ToolEvent& event) {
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

    void CameraDrag::release(const ToolEvent& event) {
        if (!dragging()) {
            phase_ = Phase::None;
            return;
        }
        pointer_ = event.view;
        update(event);
        phase_ = Phase::None;
        lastSnap_ = SnapResult();
        const char* const step = part_ == CameraPart::Zoom ? "Zoom Camera" : part_ == CameraPart::Turn ? "Turn Camera" : "Move Camera";
        if (session_.commit(step)) {
            context_.say(step);
        }
        context_.canvas.style().markDirty();
    }

    void CameraDrag::cancel() {
        const bool started = dragging();
        phase_ = Phase::None;
        lastSnap_ = SnapResult();
        if (started) {
            session_.cancel();
            context_.canvas.style().markDirty();
        }
    }

    CursorKind CameraDrag::cursorFor(CameraPart part) {
        BoxHandle handle;
        handle.valid = true;
        switch (part) {
            case CameraPart::Turn:
                handle.rotate = true;
                return boxhandles::cursor(handle);
            case CameraPart::Zoom:
                handle.hx = handle.hy = 1;
                return boxhandles::cursor(handle);
            case CameraPart::Edge:
            case CameraPart::Name:
                return CursorKind::SizeAll;
            case CameraPart::None:
                break;
        }
        return CursorKind::Arrow;
    }

    std::string CameraDrag::readout() const {
        if (!dragging()) {
            return std::string();
        }
        const CameraSession::Framing& now = session_.framing();
        char text[48];
        if (part_ == CameraPart::Zoom) {
            std::snprintf(text, sizeof(text), "zoom %.2f", now.zoom);
            return text;
        }
        if (part_ == CameraPart::Turn) {
            std::snprintf(text, sizeof(text), "%.1f\xC2\xB0", now.rotation);
            return text;
        }
        const Camera& start = session_.start();
        return "dx " + sizetext::format(context_.document, now.centre.x - start.centre.x) + "  dy " +
               sizetext::format(context_.document, now.centre.y - start.centre.y);
    }

    void CameraDrag::paint(BLContext& ctx) const {
        if (!dragging()) {
            return;
        }
        Snapper::paintMarker(ctx, lastSnap_, context_.canvas.toView(BLPoint(0.0, 0.0)), double(context_.canvas.zoom()));
        boxhandles::paintReadout(ctx, readout(), BLPoint(double(pointer_.x), double(pointer_.y)));
    }

}
