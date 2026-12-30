#pragma once

#include "curvy/document/pathoperations.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <map>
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
        // path.makePath on this node: bakes its shape up to there (SketchDocument::makePath), and says so.
        bool makePath(const NodeRef& node);

        // Asks a yes or no question: title, question, answer.
        newui::Delegate<PathController, const std::string&, const std::string&, bool&> confirm;

    private:
        // Why the operation cannot run now, empty when it can.
        std::string refusal(PathOperation operation) const;
        void run(PathOperation operation);
        void makePaths();
        // The nodes path.makePath works on: the selected ones with something to bake.
        std::vector<NodeRef> toBake() const;
        // ToolContext::makePathFirst.
        std::map<NodeRef, NodeRef> askFirst(const std::vector<NodeRef>& shapes, const std::string& what);
        // Bakes these as one undo step and takes the point selection along; returns askFirst's answer.
        std::map<NodeRef, NodeRef> bake(const std::vector<NodeRef>& nodes);
        // Whether the first of the paths meant is closed: what the ring's Close / Open slot does.
        bool closed() const;

        WorkspaceContext& context_;
        SelectionModel& selection_;
        CommandsController& commands_;
        CanvasInputController& input_;
    };

}
