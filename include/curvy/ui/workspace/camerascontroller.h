#pragma once

#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>

namespace curvy {

    class SelectionModel;

    // EX-25: the camera commands (camera.add, camera.view, camera.delete). Owned by the root view; whoever owns what it is given frees it
    // first.
    // @reflect ignore=true
    class CamerasController : public newui::Controller {
    public:
        CamerasController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands);

        void registerCommands();

        // A new camera that frames the active artboard; selected, and the active one.
        void add();
        // Deletes the selected camera, else the active one.
        void remove();
        // Shows what the active camera sees on the canvas (CanvasView::setCameraView), or goes back to the normal view.
        void showView(bool shown);

    private:
        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
    };

}
