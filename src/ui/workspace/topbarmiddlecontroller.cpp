#include "curvy/ui/workspace/topbarmiddlecontroller.h"

#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/pathandsearch.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/workspace/topbarmiddle.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <utility>

namespace curvy {

    using namespace newui;

    TopBarMiddleController::TopBarMiddleController(WorkspaceContext& context, GraphView& graph, GraphController& graphController,
                                                   CommandsController& commands, SettingsController& settings, TopBarMiddle& middle)
        : context_(context), graph_(graph), graphController_(graphController), commands_(commands), settingsController_(settings), middle_(middle) {
        middle_.setMode(context_.settings.topBarMiddle);
        PathAndSearch& path = middle_.pathAndSearch();
        connect(path.onNavigate, [this](PathAndSearch&, std::size_t level) {
            goToLevel(level);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(path.onSearch, [this](PathAndSearch&, const std::string& text) {
            onSearchRequested(*this, text);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(graph_.selectionModel().onChanged, [this](Model&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(graph_.onSelectionChanged, [this](GraphView&) {   // also how entering or leaving a subnet is told
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(graphController_.onShown, [this](GraphController&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(graphController_.onFocusReleased, [this](GraphController&) {   // the graph was hidden
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.model.onChanged, [this](Model&) {   // the document's name
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(settingsController_.onApplied, [this](SettingsController&) {   // the Settings dialog, or its Workspace page's reset
            middle_.setMode(context_.settings.topBarMiddle);
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    void TopBarMiddleController::registerCommands() {
        commands_.add(*this, "topBar.middle.path", "Top bar middle: path and search", "View", [this] {
            setMode(Settings::MiddleMode::PathAndSearch);
        }).checked = [this] { return context_.settings.topBarMiddle == Settings::MiddleMode::PathAndSearch; };
        commands_.add(*this, "topBar.middle.recent", "Top bar middle: recent documents", "View", [this] {
            setMode(Settings::MiddleMode::RecentDocuments);
        }).checked = [this] { return context_.settings.topBarMiddle == Settings::MiddleMode::RecentDocuments; };
    }

    std::vector<PanelMenuEntry> TopBarMiddleController::menuEntries() {
        PanelMenuEntry path = commands_.menuEntry("topBar.middle.path", "Path and search");
        path.checked = context_.settings.topBarMiddle == Settings::MiddleMode::PathAndSearch;
        PanelMenuEntry recent = commands_.menuEntry("topBar.middle.recent", "Recent documents");
        recent.checked = context_.settings.topBarMiddle == Settings::MiddleMode::RecentDocuments;
        return {path, recent};
    }

    void TopBarMiddleController::setMode(Settings::MiddleMode mode) {
        middle_.setMode(mode);
        refresh();
        if (context_.settings.topBarMiddle == mode) {
            return;
        }
        context_.settings.topBarMiddle = mode;
        settingsController_.save();
        context_.model.say(mode == Settings::MiddleMode::PathAndSearch ? "Top bar: path and search" : "Top bar: recent documents");
    }

    std::vector<std::string> TopBarMiddleController::pathNames() const {
        if (graphController_.shown()) {
            return graph_.levelNames();
        }
        if (!context_.model.documentOpen()) {
            return {};
        }
        std::vector<std::string> names{context_.model.documentName()};
        for (const NodeRef& level : graph_.selectionModel().isolationPath()) {
            names.push_back(context_.document.isSymbol(level) ? objectLabel(context_.document.node(level)) : context_.document.node(level).name());
        }
        return names;
    }

    void TopBarMiddleController::goToLevel(std::size_t level) {
        if (graphController_.shown()) {
            graph_.goToLevel(level);
            return;
        }
        SelectionModel& selection = graph_.selectionModel();
        const std::vector<NodeRef> path = selection.isolationPath();
        selection.exitTo(level == 0 || level > path.size() ? NodeRef() : path[level - 1]);
    }

    void TopBarMiddleController::refresh() {
        std::vector<std::string> names = pathNames();
        std::string key = commands_.shortcutFor("app.commandPalette");
        if (shown_ && names == shownPath_ && key == shownKey_) {
            return;   // the workspace model fires for every hint too
        }
        PathAndSearch& path = middle_.pathAndSearch();
        path.showPath(names);
        path.setKeyText(key);
        shownPath_ = std::move(names);
        shownKey_ = std::move(key);
        shown_ = true;
    }

}
