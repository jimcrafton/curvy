#pragma once

#include "curvy/services/settings.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    class CommandsController;
    class GraphController;
    class GraphView;
    class SettingsController;
    class TopBarMiddle;

    // The middle of the top bar (docs/shell-plan.md S8): which middle shows (Settings::topBarMiddle, the topBar.middle.* commands and the mode
    // button's drop-down), and what Path and search shows and does: the path follows the isolation on the canvas, or the subnet path while the
    // graph is shown, and a click on a level goes up to it; typed text asks for the command palette. Owned by the root view; whoever owns what it
    // is given frees it first.
    // @reflect ignore=true
    class TopBarMiddleController : public newui::Controller {
    public:
        TopBarMiddleController(WorkspaceContext& context, GraphView& graph, GraphController& graphController, CommandsController& commands,
                               SettingsController& settings, TopBarMiddle& middle);

        // topBar.middle.path, topBar.middle.recent
        void registerCommands();
        // The mode button's drop-down: the two middles, the current one ticked.
        std::vector<PanelMenuEntry> menuEntries();
        // Shows `mode`, keeps it in the settings and saves them.
        void setMode(Settings::MiddleMode mode);

        // The path as Path and search shows it, outermost first, and going up to one of its levels (0 is the outermost).
        std::vector<std::string> pathNames() const;
        void goToLevel(std::size_t level);
        // Reads the path and the palette's key again.
        void refresh();

        // Text was typed into the search field: the workspace opens the command palette with it.
        newui::Delegate<TopBarMiddleController, const std::string&> onSearchRequested;

    private:
        WorkspaceContext& context_;
        GraphView& graph_;
        GraphController& graphController_;
        CommandsController& commands_;
        SettingsController& settingsController_;
        TopBarMiddle& middle_;   // owned by the top bar
        std::vector<std::string> shownPath_;
        std::string shownKey_;
        bool shown_ = false;
    };

}
