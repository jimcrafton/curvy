#pragma once

#include "curvy/ui/workspace/docklayout.h"
#include "curvy/ui/workspace/paneldock.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/services/settings.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/frame.h>
#include <newui/panelframe.h>
#include <newui/splitter.h>
#include <newui/subview.h>
#include <newui/toolframe.h>

#include <functional>
#include <map>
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
        Panel* panel = nullptr;   // with this id, owned by the root view and made after this controller, so it goes first
    };

    // The workspace's dock areas and panels: the panel table, the four dock areas, the right dock, the floating windows (it owns their
    // frames), the panel menus and the saved panel state (docs/docks-and-panels.md). Owned by the root view, which owns the panels.
    // @reflect ignore=true
    class PanelsController : public newui::Controller {
    public:
        static constexpr float kFloatWidth = 320.0f;
        static constexpr float kFrameChrome = 36.0f;   // the caption and borders around a floating panel, added to its height for the window

        PanelsController(newui::Frame& frame, Settings& settings, WorkspaceModel& model);

        // Rows go into the table, and into the dock, in the order they are added; all of them before build().
        void add(PanelSpec spec);
        // Makes the right dock and every panel; false, with nothing made, when the window has no view named "rightAreaBody".
        bool build();
        // Applies the saved panel state. From here on every panel change is captured into the settings and reported.
        void restore();
        // The panels as they are now into Settings::panels; nothing before build().
        void capture();

        DockLayout& layout() { return layout_; }
        // Exists once build() has returned true.
        PanelDock& rightDock() { return *rightDock_; }

        // Dock areas.
        bool dockCollapsed(DockSide side) const { return settings_.docks[int(side)].collapsed; }
        // The size the area has, or comes back at.
        float dockSize(DockSide side) const;
        void setDockCollapsed(DockSide side, bool collapsed);
        void setDockSize(DockSide side, float size);
        // Gives the area this size whatever the settings say, and its divider stops dragging; 0 lets it be sized again. It can still be hidden.
        void setDockFixedSize(DockSide side, float size);
        float dockFixedSize(DockSide side) const { return dockParts_[int(side)].fixedSize; }
        // Shows the areas as Settings::docks now says (after the settings were changed from elsewhere); nothing is saved.
        void refreshDocks();
        void ensureShown(DockSide side);
        // Shows or hides a dock area and says so.
        void toggle(DockSide side);
        // Makes the right dock at least `width` wide while `widened`, and gives it its earlier width back afterwards.
        void setRightDockWidened(float width, bool widened);
        newui::Splitter* dockSplitter(DockSide side) const { return dockParts_[int(side)].splitter; }
        newui::SubView* dockArea(DockSide side) const { return dockParts_[int(side)].area; }

        // Floating windows. Null when the panel has never floated.
        newui::ToolFrame* floatingFrame(const std::string& id) const;
        bool floatingShowing(const std::string& id) const;
        // The window's caption is being dragged with the pointer at `screen`: outlines the dock when the pointer is over it. dropFloating() is
        // the release: over the dock the panel goes back into it at the line, anywhere else it stays where it is.
        void hoverFloating(const std::string& id, const newui::Point& screen);
        void dropFloating(const std::string& id, const newui::Point& screen);
        // Where the window is on screen now; false when it is not showing.
        bool floatingPosition(const std::string& id, float& x, float& y) const;

        // Panels (the top bar's Panels menu runs these through the panels.<id> and panels.resetLayout commands). The rows as added.
        const std::vector<PanelSpec>& specs() const { return specs_; }
        // Not put away (it may still be out of context, or in a collapsed dock).
        bool panelShown(const std::string& id) const;
        // Puts a shown panel away, or shows a hidden one expanded and in view (opening the right dock when it is docked there): the
        // panels.<id> commands.
        void togglePanel(const std::string& id);
        // Lays the window out, then scrolls the panel's dock until the panel is in view. A floating panel stays as it is.
        void scrollToPanel(const std::string& id);
        // Every panel back as the table has it: docked in the table's order, shown, collapsed as its row says; the right dock open.
        void resetLayout();

        // Menus (docs/mockups/dockPanels.html). A panel's own "..." menu: Collapse / Expand, Float or Dock, and Hide. floatAt: where a
        // torn-off window opens (screen coordinates).
        std::vector<PanelMenuEntry> panelMenuEntries(Panel& panel, const newui::Point& floatAt);

        // Shows a menu at a screen point: popupMenu() unless an onPresentMenu listener returns Handled (tests do, because popupMenu blocks
        // until the user picks).
        void presentMenu(const std::vector<PanelMenuEntry>& entries, const newui::Point& screen);
        newui::Delegate<PanelsController, const std::vector<PanelMenuEntry>&, const newui::Point&> onPresentMenu;
        // Something to be saved changed.
        newui::Delegate<PanelsController> onSettingsChanged;
        // A dock area or a panel may have been shown or hidden.
        newui::Delegate<PanelsController> onVisibilityChanged;

    protected:
        // A floating frame frees itself once its window is gone (the main window took it down).
        void notification(newui::Component& component, Operation operation) override;

    private:
        struct DockPart {
            newui::Splitter* splitter = nullptr;
            newui::SubView* area = nullptr;
            float fixedSize = 0.0f;
        };

        void applySaved();
        void showPanelMenu(Panel& panel, const newui::Point& screen);
        void docksChanged();
        void bindDock(DockSide side);
        void applyDock(DockSide side);
        void guardDockDrag(DockSide side);
        void dockDragged(DockSide side);
        void syncFloating();
        newui::PanelFrame& ensureFloatingFrame(const PanelInfo& info, Panel& panel);
        PanelDock* dockFor(DockSide side) const { return side == DockSide::Right ? rightDock_ : nullptr; }
        Panel* panelOf(const std::string& id) const;

        newui::Frame& frame_;
        Settings& settings_;
        WorkspaceModel& model_;
        DockLayout layout_;
        DockPart dockParts_[Settings::dockCount];
        PanelDock* rightDock_ = nullptr;   // owned by the right area's view tree
        std::map<std::string, newui::PanelFrame*> floatingFrames_;   // owned by this; null once a frame freed itself
        std::vector<PanelSpec> specs_;
        float widthBeforeWidening_ = 0.0f;
        bool restored_ = false;   // restore() ran: layout changes are saved from then on
    };

}
