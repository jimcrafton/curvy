#pragma once

#include "curvy/scripting/scriptmodule.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/radialmenu.h"
#include "curvy/ui/workspace/ringdesigner.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/toolframe.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The pop-up menus of the canvas: the ring menu (which ring opens where, what its slots show and run, the ring.* commands) and the
    // ruler menu. It gives the canvas input and the commands what they need to know of an open ring. Owned by the root view; whoever
    // owns what it is given frees it first. The rings themselves are data: a RingSet read from Resources/rings.json5 with the user's
    // rings.json5 on top; it is what curvy.rings works on.
    // @reflect ignore=true
    class RingsController : public newui::Controller, public ScriptRings {
    public:
        RingsController(WorkspaceContext& context, GraphView& graph, PanelsController& panels, CommandsController& commands,
                        CanvasInputController& input);

        // Reads the ring file (Resources/rings.json5 next to the exe unless `path` is given) and the user's overrides beside the settings,
        // and logs what it could not use.
        void loadRings(const std::string& path = std::string());
        // A ring.* command for every ring of the set that has none yet, rings.reload and rings.resetAll.
        void registerRingCommands();
        RingSet& ringSet() override { return rings_; }
        // Gives a ring added since startup its ring.* command and takes the command of one removed, saves the overrides (nothing for a
        // window without a settings file) and fires onRingsChanged.
        void ringsChanged() override;
        // The ring.* commands after startup (through CommandsController::define): added for new rings, removed for rings gone.
        void defineRingCommands();
        // Logs what the rings ask of the commands that are not there (RingSet::check). Run once every command is registered.
        void checkRings();
        const RingSet& rings() const { return rings_; }
        // `rings` become the rings in use (Settings > Rings, live), through ringsChanged.
        void useRings(const RingSet& rings);
        // The command of the slot that `key` picks in the ring `context` opens; "" for none.
        std::string contextKeyCommand(const std::string& context, const std::string& key) const;
        // Opens a ring of the set: at the point the last ring opened when it opens there (RadialRing::openAtParent), else at the pointer.
        void openRingById(const std::string& id);
        void openRingAt(const std::string& id, const newui::Point& at);
        // Where on the canvas a command that places something puts it: where the ring opened while one of its slots runs, else the pointer,
        // else the middle.
        newui::Point commandPoint() const;
        // Puts the menu over the canvas's views that are there by now. The controller owns it: it leaves the canvas when the controller goes.
        void attachMenu();
        // Keeps the menu the canvas's size and runs what its slots name.
        void bindViews();

        // The ring that belongs where the pointer is: over the graph the node ring (over a node) or the Add node ring (graphEmpty: empty
        // graph or a wire, adding where it opened); else one for the document, tool, shape, artboard or page. The artboard ring (EX-22) opens
        // over an artboard with the Artboard tool, on an artboard's name, and on the selected artboard where there is no artwork; its
        // artboard is selected and becomes the active one.
        void openRing(bool byPress);
        // graph.addAfter: the Add node ring at the pointer, its node going right of the selected one and wired from its output.
        void openAddAfter();
        // A key while the ring is open. Escape or Space closes it, says so and calls `refocus`; any other key picks a slot.
        void handleKey(std::uint32_t vk, bool shift, const std::function<void()>& refocus);
        RadialMenu& menu() { return *menu_; }

        // The timeline ring (docs/ring-menus.md, "The timeline ring") at a point of the canvas (the menu keeps it inside the canvas, so over
        // the bottom dock it sits just above the timeline). Its sub-rings open at the same point.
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
        // What "{timeline}" in a ring's title reads. Nobody answers: "Timeline".
        newui::Delegate<RingsController, std::string&> timelineTitle;
        // A slot's command ran and nothing else claimed the keyboard.
        newui::Delegate<RingsController> onCommandDone;
        newui::Delegate<RingsController> onUnitsChanged;
        // The rings changed (ringsChanged ran: a script, the designer, rings.resetAll).
        newui::Delegate<RingsController> onRingsChanged;
        // A letter no slot of an Add node ring has was typed while it was open (GD-16): the ring closed, keeping its pending add, and the
        // node browser should open searching for the letter (lower case).
        newui::Delegate<RingsController, const std::string&> onBrowseTyped;

        // The ring designer (rings.designer): a window of its own over the main one, made the first time. It edits a draft of the rings
        // that becomes the rings in use on Save; it starts from them again each time it is shown.
        void openDesigner();
        // The designer, or nullptr before it was first opened.
        RingDesigner* designer() { return designer_; }
        newui::ToolFrame* designerFrame() { return designerFrame_; }
        // The designer's draft becomes the rings in use, and is saved.
        void saveDesign();
        // A ring as it shows now: each slot's key from the key map, its label from its command when the command reports one, its switch state.
        void fillSlots(RadialRing& ring) const;

    protected:
        void beforeDestruction() override;
        // The designer frees itself once its window is gone (the main window took it down); its view goes with it.
        void notification(newui::Component& component, Operation operation) override;

    private:
        // The artboard whose ring opens at `at`, `overShape` with artwork there; none for another ring.
        std::optional<NodeRef> artboardForRing(const newui::Point& at, bool overShape) const;
        newui::Point ringPoint() const;
        void showRing(const RadialRing& ring, const newui::Point& at, bool byPress);
        // Shows the ring `context` opens; says so when the ring file sets none.
        void showContext(const std::string& context, const newui::Point& at, bool byPress);
        std::string fillTitle(const std::string& title);
        void buildDesigner();
        // Developer builds: writes the draft over the shipped Resources/rings.json5 in the source folder. Says what it did.
        std::string saveDefaultRings();

        WorkspaceContext& context_;
        GraphView& graph_;
        PanelsController& panels_;
        CommandsController& commands_;
        CanvasInputController& input_;
        RadialMenu* menu_ = nullptr;
        RingSet rings_;
        std::optional<newui::Point> openedAt_;   // where the last ring opened
        bool runningSlot_ = false;               // a slot's command is running
        newui::ToolFrame* designerFrame_ = nullptr;   // owned by this
        RingDesigner* designer_ = nullptr;            // the designer window's root view owns it
    };

}
