#include "curvy/ui/tools/lightdrag.h"

#include "curvy/document/cameranode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/tools/boxhandles.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/undostack.h>

#include <cmath>
#include <optional>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr double kDragPixels = 3.0;   // a press that moves less than this is a click
    }

    bool LightDrag::press(const ToolEvent& event) {
        cancel();
        SketchDocument& document = context_.document;
        const std::optional<ShownLight> light = context_.canvas.lightAt(event.view);
        if (!light || !context_.canvas.isCameraView() || context_.selection.isShapeKeyDimmed(light->key)) {
            return false;
        }
        light_ = context_.selection.pickInnermostShapeKey(light->key);
        if (!light_.valid()) {
            return false;
        }
        const BLRectI box = context_.canvas.cameraViewBox();
        toDocument_ = cameras::view(document.camera(document.activeCamera()), double(box.w), double(box.h), light->depth).inverse();
        pressView_ = event.view;
        selected_ = context_.selection.set(light_);
        context_.say(document.itemLabel(light_));
        phase_ = Phase::Pressed;
        context_.canvas.style().markDirty();
        return true;
    }

    void LightDrag::update(const ToolEvent& event) {
        const auto from = toDocument_.apply(double(pressView_.x), double(pressView_.y));
        const auto to = toDocument_.apply(double(event.view.x), double(event.view.y));
        BLPoint travel(to.first - from.first, to.second - from.second);
        if ((event.keys & kmShift) != 0) {
            travel = boxhandles::steppedTravel(travel);
        }
        if (!session_.preview(jitnodes::Matrix2D::translation(travel.x, travel.y))) {
            context_.say(session_.message());
        }
        context_.canvas.style().markDirty();
    }

    void LightDrag::move(const ToolEvent& event) {
        if (phase_ != Phase::None && (event.buttons & mbmLeftButton) == 0) {
            cancel();
            return;
        }
        if (phase_ == Phase::Pressed && std::hypot(event.view.x - pressView_.x, event.view.y - pressView_.y) > kDragPixels) {
            if (!session_.begin({light_}, context_.selection.transformMode())) {
                context_.say(session_.message());
                phase_ = Phase::None;
                return;
            }
            phase_ = Phase::Dragging;
        }
        if (phase_ == Phase::Dragging) {
            update(event);
        }
    }

    void LightDrag::release(const ToolEvent& event) {
        if (phase_ == Phase::Dragging) {
            update(event);
            if (session_.commit("Move Light")) {
                context_.say(context_.document.undoStack().undoDescription());
            }
        }
        phase_ = Phase::None;
        if (selected_) {
            selected_ = false;
            context_.showSelection();   // only now: the panel it opens makes the picture smaller
        }
        context_.canvas.style().markDirty();
    }

    void LightDrag::cancel() {
        if (phase_ == Phase::Dragging) {
            session_.cancel();
            context_.canvas.style().markDirty();
        }
        phase_ = Phase::None;
    }

}
