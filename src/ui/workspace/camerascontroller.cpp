#include "curvy/ui/workspace/camerascontroller.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/panels/sideviewpanel.h"
#include "curvy/ui/workspace/panelscontroller.h"

#include <newui/keyboard_constants.h>

#include <exception>
#include <string>

namespace curvy {

    using namespace newui;

    CamerasController::CamerasController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, PanelsController& panels,
                                         SideViewPanel& sideView)
        : context_(context), selection_(selection), commands_(commands), panels_(panels), sideView_(sideView) {
        // The last camera going away (deleted, or an undo) ends the view and the parallax. A load also changes the graph, on its worker
        // thread with the document locked; CanvasView::setDocument ends both after it.
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            if (context_.document.isLocked()) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const bool none = context_.document.cameras().empty();
            if (none) {
                context_.canvas.setCameraView(false);
                context_.canvas.setParallax(false);
            }
            panels_.layout().setContextVisible("sideView", !none);
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.canvas.onParallaxChanged, [this](CanvasView& canvas) {
            sideView_.setParallaxShown(canvas.parallaxAsked());
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(sideView_.onParallaxAsked, [this](SideViewPanel&, bool shown) {
            showParallax(shown);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(sideView_.onMessage, [this](SideViewPanel&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void CamerasController::documentShown() {
        panels_.layout().setContextVisible("sideView", !context_.document.cameras().empty());
        sideView_.refresh();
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

    void CamerasController::showParallax(bool shown) {
        if (shown && !context_.document.activeCamera().valid()) {
            context_.model.say("There is no camera: New camera adds one");
            shown = false;
        } else {
            context_.model.say(shown ? "Parallax shown: artwork cannot be edited until it is off. Drag the camera's edge to pan"
                                     : "The artwork as it is drawn, flat");
        }
        context_.canvas.setParallax(shown);
        sideView_.setParallaxShown(shown);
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
        CommandRegistry::Entry& parallax =
            commands_.add(*this, "camera.parallax", "Show parallax", "Cameras", [this] { showParallax(!context_.canvas.parallaxAsked()); });
        parallax.enabled = hasCamera;
        parallax.checked = [this] { return context_.model.documentOpen() && context_.canvas.parallaxAsked(); };
        CommandRegistry::Entry& gone = commands_.add(*this, "camera.delete", "Delete the camera", "Cameras", [this] { remove(); });
        gone.enabled = hasCamera;
    }

}
