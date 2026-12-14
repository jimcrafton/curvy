#pragma once

#include "curvy/scripting/scriptmodule.h"
#include "curvy/services/scrubset.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/tools/guidedrag.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/tools/perspectivepicker.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/ui/tools/tooloptionscard.h"
#include "curvy/ui/tools/tooloptionspanel.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/pen.h>
#include <newui/toolframe.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace curvy {

    class AboutCard;
    class FillStrokeCard;
    class ScrubDesigner;

    // Pen, mouse and the canvas's share of the keys: what sits above every tool (Space panning and zooming, the eraser end, guide drags),
    // the tools themselves, their options card and panel, the perspective picker, and the tool, guide, ruler and snap commands. It knows
    // nothing of the rings: it asks for them through its delegates and callbacks. Owned by the root view; whoever owns what it is given
    // frees it first.
    // @reflect ignore=true
    class CanvasInputController : public newui::Controller, public ScriptScrubs {
    public:
        CanvasInputController(WorkspaceContext& context, GraphView& graph, PanelsController& panels, CommandsController& commands,
                              SettingsController& settings, ToolOptionsPanel& toolOptionsPanel);

        // curvy.scrubs: the set a script edits; scrubsChanged saves the user's scrubs.json5 and gives the document the new entries.
        ScrubSet& scrubSet() override { return scrubs_; }
        void scrubsChanged() override;

        // The canvas's press filters, mouse events and trace hooks, and the guide drag; once the panels are there.
        void bindViews();
        // The tools, the options card and the perspective picker; after bindViews, as the card and picker lie over the canvas's other views.
        void makeTools();

        // The command list keeps its order, so each block is registered by itself.
        void registerSelectAllCommand();   // edit.selectAll
        void registerRulersCommand();      // view.toggleRulers
        void registerDimensionsCommand();  // view.toggleDimensions
        void registerGuideCommands();      // view.toggleGuides, view.lockGuides, view.clearGuides, view.resetRulerOrigin
        void registerToolCommands();       // tool.* and options.*
        void registerSnapCommands();       // snap.toggle, options.snap
        void registerScrubCommands();      // scrubs.reload, scrubs.designer
        void runGuideCommand(const std::string& command);

        // Reads the scrub set (`path`, default Resources/scrubs.json5, and the user's scrubs.json5), gives the document its entries and logs
        // what it could not use. The Select tool's chip reads the entries each time it shows, so nothing else needs telling.
        void loadScrubs(const std::string& path = std::string());
        const ScrubSet& scrubs() const { return scrubs_; }
        // The scrub designer (docs/scrub-designer-plan.md, stage 3): a window of its own, made the first time, started from the set in use
        // whenever it is opened hidden.
        void openScrubDesigner();
        ScrubDesigner* scrubDesigner() { return scrubDesigner_; }
        newui::ToolFrame* scrubDesignerFrame() { return scrubFrame_; }
        // The designer's draft becomes the set in use (its Save): the user's scrubs.json5 is written and the document takes the entries.
        void saveScrubDesign();
        // Makes `scrubs` the set in use, as Save does (the Settings dialog's Scrubbing page, live).
        void useScrubs(const ScrubSet& scrubs);

        // A press on the canvas as the pen (or mouse) made it. The pen's barrel button does what Settings::barrelButton says, its eraser end
        // what Settings::eraserEnd says; a mouse's right button asks for the rings. True when the press was used.
        bool pressed(const newui::PenState& pen, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        // The system's double-click on the canvas (it arrives instead of the second press): the current tool may use it, else it is a press.
        bool doubleClicked(const newui::PenState& pen, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn mouseMoved(const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn mouseReleased(const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);

        // The parts of the key filter, which WorkspaceController asks in its order. Each returns true when it used the key.
        bool closeOnEscape(std::uint32_t vk);   // the perspective picker, else the options card
        bool toolKeyDown(std::uint32_t vk, std::uint32_t mask);
        bool cycleSelection(int step);
        // Space went down (or repeats): a drag now pans, and a release soon enough asks for the rings. With Ctrl it is never such a tap.
        void holdSpace(std::uint32_t mask);
        // Another key while Space is held: the release asks for nothing.
        void useSpace();
        void keyUp(std::uint32_t vk);

        // Where the pointer last was on the canvas; nothing before it has been there.
        std::optional<newui::Point> pointer() const;
        void setPointer(const newui::Point& pt);

        ToolRegistry& tools() { return tools_; }
        const ToolRegistry& tools() const { return tools_; }
        bool traceToolCurrent() const;
        // The Select tool; there once makeTools has run.
        SelectTool& selectTool() { return *selectTool_; }
        // Both exist once makeTools has run.
        ToolOptionsCard& optionsCard() { return *optionsCard_; }
        PerspectivePicker& perspectivePicker() { return *perspectivePicker_; }
        ToolOptionsPanel& toolOptionsPanel() { return toolOptionsPanel_; }
        // The top bar's About card (owned by the canvas): a press on the canvas outside it closes it, as it does the card and the picker.
        void setAboutCard(AboutCard* card) { aboutCard_ = card; }
        // Likewise the colour button's card.
        void setColorCard(FillStrokeCard* card) { colorCard_ = card; }
        // Opens the options card of a tool at a point of the canvas; false for an unknown tool or one with no options.
        bool showToolOptions(const std::string& toolId, const newui::Point& at);
        // Opens the card of a tool that edits what it has chosen (the picture tool, trace select) at the canvas's top left.
        void showChosenSizeCard(const std::string& toolId);
        void closeOptionsCard();
        // True while the Tool Options panel is on show (the right dock open and the panel not hidden): then a tool's options go there and
        // the floating card stays closed.
        bool optionsInPanel() const;
        // Reads the open options card again, or closes it when it belongs to a tool that stays open (optionsStayOpen) and is no longer the
        // current one. Runs after every press, release, key and command.
        void syncOptionsCard();
        // Shows the current tool's options in the Tool Options panel when it is on show (an empty panel for a tool without options).
        void syncToolOptionsPanel();

        // Whether the node graph lies over the canvas, and whether a ring is open. Nobody answers: no.
        newui::Delegate<CanvasInputController, bool&> graphShown;
        newui::Delegate<CanvasInputController, bool&> ringOpen;
        // Where a card opened by a ring slot's option box belongs. Nobody answers: the canvas's corner.
        newui::Delegate<CanvasInputController, newui::Point&> ringAnchor;

        // The rings are asked for at the pointer; true when a press asks, so the release over a slot chooses it.
        newui::Delegate<CanvasInputController, bool> onRingRequested;
        newui::Delegate<CanvasInputController, const newui::Point&> onRulerMenuRequested;
        // The pointer moved or was released, after the guides and tools had it.
        newui::Delegate<CanvasInputController, const newui::Point&, std::uint32_t, std::uint32_t> onPointerMoved;
        newui::Delegate<CanvasInputController, const newui::Point&, std::uint32_t, std::uint32_t> onPointerReleased;
        // A stroke that went through an input asset ended.
        newui::Delegate<CanvasInputController, const StrokeData&> onStrokeRecorded;
        newui::Delegate<CanvasInputController, const std::string&> onEditInputAsset;
        // The card, picker or panel is done with the keyboard: it goes back to the canvas.
        newui::Delegate<CanvasInputController> onFocusReleased;

    protected:
        void beforeDestruction() override;
        void notification(newui::Component& component, Operation operation) override;

    private:
        void buildScrubDesigner();
        // The designer's "This shape adds": the selected shape's own scrub keys, or hidden with nothing selected.
        void showShapeAdds();
        std::string saveDefaultScrubs();
        bool pressedOnCanvas(const newui::PenState& pen, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        ToolEvent toolEvent(const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys, bool secondary) const;
        bool isGraphShown();
        bool isRingOpen();
        newui::Point ringAnchorPoint();

        WorkspaceContext& context_;
        GraphView& graph_;
        PanelsController& panels_;
        CommandsController& commands_;
        SettingsController& settingsController_;
        ToolOptionsPanel& toolOptionsPanel_;   // owned by the root view, made before this
        ScrubSet scrubs_;
        newui::ToolFrame* scrubFrame_ = nullptr;         // owned by this
        ScrubDesigner* scrubDesigner_ = nullptr;         // the designer window's root view owns it

        newui::Point pointer_;
        bool pointerKnown_ = false;
        bool panning_ = false;
        bool zooming_ = false;   // Ctrl+Space and a drag: zoom around the press point
        newui::Point zoomFrom_;
        float zoomStart_ = 1.0f;
        bool spaceDown_ = false, spaceUsed_ = false;
        std::chrono::steady_clock::time_point spaceStart_;

        ToolRegistry tools_;
        SelectTool* selectTool_ = nullptr;   // owned by tools_
        ToolOptionsCard* optionsCard_ = nullptr;   // owned by the canvas
        PerspectivePicker* perspectivePicker_ = nullptr;   // owned by the canvas
        AboutCard* aboutCard_ = nullptr;   // owned by the canvas
        FillStrokeCard* colorCard_ = nullptr;   // owned by the canvas
        std::unique_ptr<GuideDrag> guideDrag_;   // above the tools: a press in a ruler or on a guide is its drag
    };

}
