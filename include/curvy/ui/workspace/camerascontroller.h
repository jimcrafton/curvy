#pragma once

#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>

namespace curvy {

    class PanelsController;
    class SelectionModel;
    class SideViewPanel;

    // EX-25 and EX-26: the camera commands (camera.add, camera.view, camera.parallax, camera.delete), and the Side view panel, which shows
    // while the document has a camera. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class CamerasController : public newui::Controller {
    public:
        CamerasController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, PanelsController& panels, SideViewPanel& sideView);

        void registerCommands();
        // The document was opened, made or replaced, which fires no graph change: the panel follows it.
        void documentShown();

        // A new camera that frames the active artboard; selected, and the active one.
        void add();
        // Deletes the selected camera, else the active one.
        void remove();
        // Shows what the active camera sees on the canvas (CanvasView::setCameraView), or goes back to the normal view.
        void showView(bool shown);
        // The normal view with each layer where the active camera sees it (CanvasView::setParallax), or flat.
        void showParallax(bool shown);

    private:
        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
        PanelsController& panels_;
        SideViewPanel& sideView_;
    };

}
