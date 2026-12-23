#include "curvy/ui/workspace/camerascontroller.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"

#include <newui/keyboard_constants.h>

#include <exception>
#include <string>

namespace curvy {

    using namespace newui;

    CamerasController::CamerasController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands)
        : context_(context), selection_(selection), commands_(commands) {
        // The last camera going away (deleted, or an undo) ends the view. A load also changes the graph, on its worker thread with the
        // document locked; CanvasView::setDocument ends the view after it.
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            if (context_.canvas.cameraViewAsked() && !context_.document.isLocked() && context_.document.cameras().empty()) {
                context_.canvas.setCameraView(false);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void CamerasController::add() {
        SketchDocument& document = context_.document;
        try {
            const NodeRef made = document.addCamera(document.activeArtboard());
            document.setActiveCamera(made);
            selection_.set(made);
            context_.model.say("Added " + objectLabel(document.node(made)) + ": in Object mode drag its edge to pan, a corner to zoom, the knob to turn");
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not add a camera: ") + problem.what());
        }
    }

    void CamerasController::remove() {
        SketchDocument& document = context_.document;
        const NodeRef primary = selection_.primary();
        const NodeRef camera = primary.valid() && document.isCamera(primary) ? primary : document.activeCamera();
        if (!camera.valid()) {
            context_.model.say("There is no camera");
            return;
        }
        const std::string name = objectLabel(document.node(camera));
        const bool selected = selection_.contains(camera);
        try {
            document.removeCamera(camera);
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
            return;
        }
        if (selected) {
            selection_.clear();
        }
        context_.model.say("Deleted " + name);
    }

    void CamerasController::showView(bool shown) {
        const NodeRef camera = context_.document.activeCamera();
        if (shown && !camera.valid()) {
            context_.model.say("There is no camera: New camera adds one");
            return;
        }
        context_.canvas.setCameraView(shown);
        context_.model.say(shown ? "Camera view: " + objectLabel(context_.document.node(camera)) + ", 0 or Esc leaves it" : "Left the camera view");
    }

    void CamerasController::registerCommands() {
        const auto hasCamera = [this] { return context_.model.documentOpen() && context_.document.activeCamera().valid(); };
        CommandRegistry::Entry& make = commands_.add(*this, "camera.add", "New camera", "Cameras", [this] { add(); });
        make.enabled = [this] { return context_.model.documentOpen(); };
        CommandRegistry::Entry& view =
            commands_.add(*this, "camera.view", "Camera view", "Cameras", [this] { showView(!context_.canvas.isCameraView()); });
        view.enabled = hasCamera;
        view.checked = [this] { return context_.model.documentOpen() && context_.canvas.isCameraView(); };
        view.bindings = {{"canvas", vkNumber0, kmUndefined}};
        CommandRegistry::Entry& gone = commands_.add(*this, "camera.delete", "Delete the camera", "Cameras", [this] { remove(); });
        gone.enabled = hasCamera;
    }

}
