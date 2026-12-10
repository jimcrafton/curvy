#pragma once

#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/radialmenu.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The pop-up menus of the canvas: the ring menu (which ring opens where, what its slots show and run, the ring.* commands) and the
    // ruler menu. It gives the canvas input and the commands what they need to know of an open ring. Owned by the root view; whoever
    // owns what it is given frees it first.
    // @reflect ignore=true
    class RingsController : public newui::Controller {
    public:
        RingsController(WorkspaceContext& context, GraphView& graph, PanelsController& panels, CommandsController& commands,
                        CanvasInputController& input);

        // The ring.* commands.
        void registerRingCommands();
        // Puts the menu over the canvas's views that are there by now. The controller owns it: it leaves the canvas when the controller goes.
        void attachMenu();
        // Keeps the menu the canvas's size and runs what its slots name.
        void bindViews();

        // The ring that belongs where the pointer is: the node ring over the graph, else one for the document, tool, shape or page.
        void openRing(bool byPress);
        // A key while the ring is open. Escape or Space closes it, says so and calls `refocus`; any other key picks a slot.
        void handleKey(std::uint32_t vk, bool shift, const std::function<void()>& refocus);
        RadialMenu& menu() { return *menu_; }

        // The ring of a node picked in the graph view, and what its slots and the keys on the graph do.
        static RadialRing nodeRing(const std::string& name);
        // The timeline ring (docs/ring-menus.md, "The timeline ring") titled `title`, and opening it at a point of the canvas (the menu
        // keeps it inside the canvas, so over the bottom dock it sits just above the timeline). Its sub-rings open at the same point.
        static RadialRing timelineRing(const std::string& title, bool curves = false);
        void openTimelineRing(const newui::Point& at);
        // The letter or digit of a key as the ring slots name it, "" for any other key.
        static std::string keyName(std::uint32_t vk);

        // The ruler menu (a click in the rulers' corner or a right click on a ruler): the length and angle units with the document's ticked,
        // the guides commands and the ruler origin reset. Shown through PanelsController::presentMenu.
        std::vector<PanelMenuEntry> rulerMenuEntries();
        void showRulerMenu(const newui::Point& at);

        // Whether the node graph lies over the canvas. Nobody answers: no.
        newui::Delegate<RingsController, bool&> graphShown;
        // Where the pointer is over the timeline, in the canvas's coordinates, or nothing when it is not over it: openRing then opens
        // the timeline ring. Nobody answers: never.
        newui::Delegate<RingsController, std::optional<newui::Point>&> timelinePointer;
        // The timeline ring's hub title. Nobody answers: "Timeline".
        newui::Delegate<RingsController, std::string&> timelineTitle;
        // The timeline is in Curves mode, so its ring's Curves slot reads "Keys". Nobody answers: no.
        newui::Delegate<RingsController, bool&> timelineCurves;
        // A slot's command ran and nothing else claimed the keyboard.
        newui::Delegate<RingsController> onCommandDone;
        newui::Delegate<RingsController> onUnitsChanged;

    private:
        newui::Point ringPoint() const;
        void showRing(const RadialRing& ring, const newui::Point& at, bool byPress);

        WorkspaceContext& context_;
        GraphView& graph_;
        PanelsController& panels_;
        CommandsController& commands_;
        CanvasInputController& input_;
        RadialMenu* menu_ = nullptr;
        std::optional<newui::Point> timelineAt_;   // where the timeline ring last opened
    };

}
