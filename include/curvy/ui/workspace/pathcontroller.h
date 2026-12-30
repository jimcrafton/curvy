#pragma once

#include "curvy/document/pathoperations.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>

#include <string>
#include <vector>

namespace curvy {

    class CanvasInputController;

    // The path.* commands (docs/pen-plan.md, PI-26): what the point ring and the Edit menu's Path submenu run on the selected points, or on the
    // selected paths. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class PathController : public newui::Controller {
    public:
        PathController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, CanvasInputController& input);

        void registerCommands();
        // The lines of the Path submenu.
        std::vector<PanelMenuEntry> menuEntries() const;

    private:
        // Why the operation cannot run now, empty when it can.
        std::string refusal(PathOperation operation) const;
        void run(PathOperation operation);
        // Whether the first of the paths meant is closed: what the ring's Close / Open slot does.
        bool closed() const;

        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
        CanvasInputController& input_;
    };

}
