#pragma once

#include "curvy/dockcontroller.h"
#include "curvy/docklayout.h"
#include "curvy/floatingpanels.h"
#include "curvy/paneldock.h"
#include "curvy/panelsmenu.h"
#include "curvy/settings.h"
#include "curvy/workspacemodel.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/frame.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace curvy {

    // One row of the panel table. The ids, titles, defaults and order are saved in the settings and used by the GUI tests.
    // @reflect ignore=true
    struct PanelSpec {
        std::string id;
        std::string title;
        DockSide side = DockSide::Right;
        bool collapsed = false;
        std::function<Panel*()> create;   // a panel with this id, owned by the root view
        std::function<void()> connect;    // optional: runs once the panel is in the dock
    };

    // The workspace's dock areas and panels: the panel table, the right dock, the floating windows, the panel menus and the saved panel state.
    // It does not own the panels: the root view does, and the dock and floating frames parent them. Owned by the root view; whoever owns
    // what it is given frees it first. Built before the WorkspaceContext, which refers to its layout.
    // @reflect ignore=true
    class PanelsController : public newui::Controller {
    public:
        PanelsController(newui::Frame& frame, Settings& settings, WorkspaceModel& model);

        // Rows go into the table, and into the dock, in the order they are added; all of them before build().
        void add(PanelSpec spec);
        // Makes the right dock and every panel; false, with nothing made, when the window has no view named "rightAreaBody".
        bool build();
        // Applies the saved panel state. From here on every panel change is captured into the settings and reported.
        void restore();
        // The panels as they are now into Settings::panels; nothing before build().
        void capture();

        DockController& docks() { return docks_; }
        DockLayout& layout() { return layout_; }
        // Both exist once build() has returned true.
        PanelDock& rightDock() { return *rightDock_; }
        FloatingPanels& floatingPanels() { return *floating_; }

        void ensureShown(DockSide side);
        // Shows or hides a dock area and says so.
        void toggle(DockSide side);
        // Makes the right dock at least `width` wide while `widened`, and gives it its earlier width back afterwards.
        void setRightDockWidened(float width, bool widened);

        // The lines of the Panels button's menu as they are now.
        std::vector<PanelMenuEntry> panelsMenuEntries(bool dockShown);
        void showPanelsMenu(const newui::Point& screen);

        // How a panel menu is shown (screen point); the native popup unless a test replaces it, because that one blocks until the user picks.
        std::function<void(const std::vector<PanelMenuEntry>&, const newui::Point&)> presentMenu;
        // Something to be saved changed.
        newui::Delegate<PanelsController> onSettingsChanged;
        // A dock area or a panel may have been shown or hidden.
        newui::Delegate<PanelsController> onVisibilityChanged;

    private:
        void applySaved();
        void showPanelMenu(Panel& panel, const newui::Point& screen);

        newui::Frame& frame_;
        Settings& settings_;
        WorkspaceModel& model_;
        DockLayout layout_;   // declared before the dock's users: the floating windows go first
        DockController docks_;
        PanelDock* rightDock_ = nullptr;   // owned by the right area's view tree
        std::unique_ptr<FloatingPanels> floating_;
        std::vector<PanelSpec> specs_;
        float widthBeforeWidening_ = 0.0f;
    };

}
