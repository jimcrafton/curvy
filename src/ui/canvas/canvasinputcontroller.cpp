#include "curvy/ui/canvas/canvasinputcontroller.h"

#include "curvy/scripting/scriptconsole.h"

#include "curvy/ui/swatches/fillstrokecard.h"
#include "curvy/ui/workspace/aboutcard.h"
#include "curvy/ui/workspace/scrubdesigner.h"
#include "curvy/ui/tools/dimensiontool.h"
#include "curvy/ui/tools/freehandtool.h"
#include "curvy/ui/tools/snaptool.h"
#include "curvy/ui/tools/tracearctool.h"
#include "curvy/ui/tools/tracedimensiontool.h"
#include "curvy/ui/tools/traceimagetool.h"
#include "curvy/ui/tools/tracelinetool.h"
#include "curvy/ui/tools/traceperspectivetool.h"
#include "curvy/ui/tools/tracepolylinetool.h"
#include "curvy/ui/tools/tracerecttool.h"
#include "curvy/ui/tools/traceselecttool.h"

#include <jitnodes/graph/network.h>
#include <newui/automation.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/runloop.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace curvy {

    using namespace newui;

    CanvasInputController::CanvasInputController(WorkspaceContext& context, GraphView& graph, PanelsController& panels,
                                                 CommandsController& commands, SettingsController& settings, ToolOptionsPanel& toolOptionsPanel)
        : context_(context), graph_(graph), panels_(panels), commands_(commands), settingsController_(settings), toolOptionsPanel_(toolOptionsPanel),
          scrubs_(jitnodes::NodeRegistry::instance()) {
        connect(commands_.traceActive, [this](CommandsController&, bool& trace) {
            trace = traceToolCurrent();
            return SyncReturn::Handled;
        });
        connect(commands_.canvasClaimsKey, [this](CommandsController&, std::uint32_t mask, std::uint32_t vk, bool& claimed) {
            if (tools_.current() != nullptr) {
                ToolKeyEvent keyEvent;
                keyEvent.vk = vk;
                keyEvent.mask = mask;
                claimed = tools_.current()->claimsKey(keyEvent);
            }
            return SyncReturn::Handled;
        });
        connect(toolOptionsPanel_.onToggled,[this](auto&&...) {
            onFocusReleased(*this);
            return SyncReturn::Handled;
        });
        setScriptScrubsHost(this);
    }

    void CanvasInputController::beforeDestruction() {
        clearScriptScrubsHost(this);
        newui::Controller::beforeDestruction();
    }

    void CanvasInputController::scrubsChanged() {
        const std::string path = commands_.userFilePath("scrubs.json5");
        if (!path.empty() && !scrubs_.saveOverrides(path)) {
            context_.log.add(Severity::error, "scrubs", "cannot save " + path);
        }
        context_.document.setScrubTypes(scrubs_.shared());
    }

    void CanvasInputController::bindViews() {
        CanvasView& canvas = context_.canvas;
        guideDrag_ = std::make_unique<GuideDrag>(context_.document);
        connect(guideDrag_->onCornerClick, [this](GuideDrag&) {
            onRulerMenuRequested(*this, pointer_);
            return SyncReturn(SyncReturn::Handled);
        });
        canvas.setRulersVisible(context_.settings.rulersVisible);
        connect(canvas.traceSheetActive, [this](CanvasView&, bool& active) {
            active = traceToolCurrent();
            return SyncReturn::Handled;
        });
        connect(canvas.traceRigByTool, [this](CanvasView&, bool& byTool) {
            byTool = tools_.current() != nullptr && tools_.current()->id() == "tracePerspective";
            return SyncReturn::Handled;
        });
        connect(canvas.onPressFilter, [this](CanvasView&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            const RootView* root = context_.canvas.rootView();
            const bool used = pressed(root != nullptr ? root->penState() : PenState(), pt, buttons, keys);
            return SyncReturn(used ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(canvas.onDoubleClickFilter, [this](CanvasView&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            const RootView* root = context_.canvas.rootView();
            const bool used = doubleClicked(root != nullptr ? root->penState() : PenState(), pt, buttons, keys);
            return SyncReturn(used ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(canvas.onMouseMove, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            return mouseMoved(pt, buttons, keys);
        });
        connect(canvas.onMouseUp, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            return mouseReleased(pt, buttons, keys);
        });
        // The held key's release goes to whatever has the keys now: a scrub ends here, putting its value and the pointer back.
        connect(canvas.onLostFocus, [this](View&) {
            if (selectTool_ != nullptr && selectTool_->scrub().scrubbing()) {
                selectTool_->scrub().cancel();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void CanvasInputController::makeTools() {
        ToolContext context{context_.document, graph_.selectionModel(), context_.canvas, context_.settings};
        context.say = [this](const std::string& text) { context_.model.say(text); };
        context.saveSettings = [this]() { settingsController_.save(); };
        context.openRing = [this]() { onRingRequested(*this, false); };
        context.showSelection = [this]() { panels_.ensureShown(DockSide::Right); };
        context.documentOpen = [this]() { return context_.model.documentOpen(); };
        context.graphShown = [this]() { return isGraphShown(); };
        context.menuOpen = [this]() { return isRingOpen(); };
        context.showSelectBy = [this]() { commands_.run("select.by"); };
        context.selectSimilar = [this]() { commands_.run("select.similar"); };
        context.editInputAsset = [this](const std::string& type) { onEditInputAsset(*this, type); };
        context.strokeRecorded = [this](const StrokeData& stroke) { onStrokeRecorded(*this, stroke); };
        context.pickPerspective = [this]() {
            // Called from the Setup button of the options card, whose close deletes that button, so while the run loop is pumping the work
            // waits until the click handler has returned.
            const auto open = [this]() {
                closeOptionsCard();
                perspectivePicker_->show();
            };
            RunLoop& loop = RunLoop::current();
            if (loop.isRunning()) {
                loop.post(open);
            } else {
                open();
            }
        };
        selectTool_ = static_cast<SelectTool*>(&tools_.add(std::make_unique<SelectTool>(context)));
        tools_.add(std::make_unique<FreehandTool>(context));
        tools_.add(std::make_unique<FreehandTool>(context, FreehandTool::Mode::Paintbrush));
        tools_.add(std::make_unique<FreehandTool>(context, FreehandTool::Mode::Scatter));
        tools_.add(std::make_unique<DimensionTool>(context));
        tools_.add(std::make_unique<TraceRectTool>(context));
        tools_.add(std::make_unique<TraceEllipseTool>(context));
        tools_.add(std::make_unique<TracePolyLineTool>(context));
        tools_.add(std::make_unique<TraceCurveTool>(context));
        tools_.add(std::make_unique<TraceArcTool>(context));
        tools_.add(std::make_unique<TraceDimensionTool>(context));
        tools_.add(std::make_unique<TraceLineTool>(context));
        tools_.add(std::make_unique<TraceSelectTool>(context));
        tools_.add(std::make_unique<TracePerspectiveTool>(context));
        tools_.add(std::make_unique<TraceImageTool>(context));
        tools_.add(std::make_unique<SnapTool>(context));
        connect(tools_.onCurrentChanged, [this](ToolRegistry&, const Tool& tool) {
            context_.model.setTool(tool.title());
            syncToolOptionsPanel();
            return SyncReturn(SyncReturn::Handled);
        });
        perspectivePicker_ = new PerspectivePicker();
        context_.canvas.addChild(perspectivePicker_);
        connect(perspectivePicker_->onPicked, [this](PerspectivePicker&, int kind, int variant) {
            if (auto* perspective = dynamic_cast<TracePerspectiveTool*>(tools_.find("tracePerspective"))) {
                perspective->setUp(kind, variant);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(perspectivePicker_->onDismissed, [this](PerspectivePicker&) {
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        optionsCard_ = new ToolOptionsCard();
        context_.canvas.addChild(optionsCard_);
        connect(optionsCard_->onDismissed, [this](ToolOptionsCard&) {
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(optionsCard_->onToggled, [this](ToolOptionsCard&) {   // the check box keeps the key focus otherwise and Escape never reaches the key filter
            onFocusReleased(*this);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    // ---- Commands ----

    void CanvasInputController::registerSelectAllCommand() {
        CommandRegistry::Entry& selectAll = commands_.add(*this, "edit.selectAll", "Select all", "Select", [this] { selectTool_->selectAll(); });
        selectAll.enabled = [this] { return context_.model.documentOpen(); };
        selectAll.allowedWhileBusy = true;
        selectAll.bindings = {{"canvas", vkLetterA, kmCtrl}};
    }

    void CanvasInputController::registerRulersCommand() {
        commands_.add(*this, "view.toggleRulers", "Show / hide rulers", "View", [this] {
            context_.settings.rulersVisible = !context_.settings.rulersVisible;
            context_.canvas.setRulersVisible(context_.settings.rulersVisible);
            settingsController_.save();
            context_.model.say(context_.settings.rulersVisible ? "Rulers shown" : "Rulers hidden");
        }).checked = [this] { return context_.settings.rulersVisible; };
    }

    void CanvasInputController::registerDimensionsCommand() {
        commands_.add(*this, "view.toggleDimensions", "Dimensions while drawing on / off", "View", [this] {
            context_.settings.showDimensions = !context_.settings.showDimensions;
            settingsController_.save();
            context_.model.say(context_.settings.showDimensions ? "Dimensions while drawing: on" : "Dimensions while drawing: off");
        }).checked = [this] { return context_.settings.showDimensions; };
    }

    void CanvasInputController::registerGuideCommands() {
        const auto guide = [this](const char* id, const char* title) -> CommandRegistry::Entry& {
            const std::string command = id;
            return commands_.add(*this, id, title, "View", [this, command] { runGuideCommand(command); });
        };
        guide("view.toggleGuides", "Show / hide guides").checked = [this] {
            return context_.model.documentOpen() && context_.document.guidesVisible();
        };
        guide("view.lockGuides", "Lock / unlock guides").checked = [this] {
            return context_.model.documentOpen() && context_.document.guidesLocked();
        };
        guide("view.clearGuides", "Delete all guides");
        guide("view.resetRulerOrigin", "Reset the ruler origin");
    }

    void CanvasInputController::registerToolCommands() {
        const auto tool = [this](const char* id, const char* title, const char* toolId, const char* message, bool sizeCard = false) -> CommandRegistry::Entry& {
            return commands_.add(*this, id, title, "Tools", [this, toolId, message, sizeCard] {
                tools_.setCurrent(toolId);
                context_.canvas.style().markDirty();   // the trace sheet shows while a trace tool is current
                if (sizeCard) {
                    showChosenSizeCard(toolId);
                }
                context_.model.say(message);
            });
        };
        const auto options = [this](const char* id, const char* title, const char* toolId) {
            commands_.add(*this, id, title, "Tools", [this, toolId] {
                tools_.setCurrent(toolId);
                context_.canvas.style().markDirty();
                showToolOptions(toolId, ringAnchorPoint());
            });
        };

        tool("tool.select", "Select tool", "select", "Select").bindings = {{"canvas", vkLetterV, kmUndefined}};
        commands_.add(*this, "options.select", "Select tool options", "Tools", [this] { showToolOptions("select", ringAnchorPoint()); });
        tool("tool.pencil", "Freehand", "pencil", "Freehand: drag to draw a line, it is fitted with curves when you let go").bindings = {{"canvas", vkLetterB, kmUndefined}};
        options("options.pencil", "Freehand options", "pencil");
        tool("tool.paintbrush", "Paintbrush", "paintbrush", "Paintbrush: drag to draw a calligraphic stroke (nib size, angle and roundness are in its options)").bindings = {{"canvas", vkLetterB, kmShift}};
        options("options.paintbrush", "Paintbrush options", "paintbrush");
        tool("tool.scatter", "Scatter Brush", "scatter", "Scatter brush: drag to stand copies of a small shape along a stroke (shape, size, spacing and scatter are in its options)");
        options("options.scatter", "Scatter Brush options", "scatter");
        tool("tool.dimension", "Dimension", "dimension",
             "Dimension: click a shape to show its sizes, drag a size to change it, double-click one to type a value").bindings = {{"canvas", vkLetterM, kmUndefined}};
        tool("tool.traceRect", "Trace rectangle", "traceRect", "Trace rectangle: drag on the canvas (Shift square, Alt from the centre)").bindings = {{"trace", vkLetterR, kmUndefined}};
        tool("tool.traceEllipse", "Trace ellipse", "traceEllipse", "Trace ellipse: drag on the canvas (Shift circle, Alt from the centre)").bindings = {{"trace", vkLetterE, kmUndefined}};
        tool("tool.tracePolyline", "Trace polyline", "tracePolyline",
             "Trace polyline: click to add points, Enter or double-click to finish, click the first point to close").bindings = {{"trace", vkLetterP, kmUndefined}};
        options("options.tracePolyline", "Polyline options", "tracePolyline");
        tool("tool.traceCurve", "Trace curve", "traceCurve", "Trace curve: click two or more points, Enter or double-click to finish, click the first point to close").bindings = {{"trace", vkLetterC, kmUndefined}};
        options("options.traceCurve", "Curve options", "traceCurve");
        tool("tool.traceArc", "Trace arc", "traceArc", "Trace arc: three clicks (start, a point on the arc, end); the options card has centre, start, end").bindings = {{"trace", vkLetterA, kmUndefined}};
        options("options.traceArc", "Arc options", "traceArc");
        tool("tool.traceDimension", "Trace dimension", "traceDimension",
             "Trace dimension: click a shape to show its figures, double-click a figure to type a new value").bindings = {{"trace", vkLetterM, kmUndefined}};
        tool("tool.traceLine", "Trace line", "traceLine", "Trace line: drag on the canvas (Shift locks the angle to 45 degrees)").bindings = {{"trace", vkLetterL, kmUndefined}};
        tool("tool.traceSelect", "Trace select", "traceSelect", "Trace select: click or drag a box to select, drag to move, Delete removes", true).bindings = {{"trace", vkLetterS, kmUndefined}};
        tool("tool.tracePerspective", "Perspective", "tracePerspective",
             "Perspective: click to place a vanishing point (up to three), drag one to move it, Delete removes").bindings = {{"trace", vkLetterG, kmUndefined}};
        options("options.tracePerspective", "Perspective options", "tracePerspective");
        CommandRegistry::Entry& traceImage = commands_.add(*this, "tool.traceImage", "Trace image", "Tools", [this] {
            tools_.setCurrent("traceImage");
            context_.canvas.style().markDirty();
            showChosenSizeCard("traceImage");
            if (context_.document.trace().images().empty()) {
                context_.model.say("Image tool: there is no reference image yet, use Place image first");
            } else {
                context_.model.say("Trace image: click a picture to choose it, drag to move, drag a corner to resize, Delete removes");
            }
        });
        traceImage.bindings = {{"trace", vkLetterI, kmUndefined}};
        options("options.traceImage", "Trace image options", "traceImage");
    }

    void CanvasInputController::registerSnapCommands() {
        commands_.add(*this, "snap.toggle", "Snapping on / off", "Trace", [this] {
            context_.settings.snap.enabled = !context_.settings.snap.enabled;
            settingsController_.save();
            context_.model.say(context_.settings.snap.enabled ? "Snapping on" : "Snapping off");
        }).checked = [this] { return context_.settings.snap.enabled; };
        commands_.add(*this, "options.snap", "Snap options", "Trace", [this] { showToolOptions("snap", ringAnchorPoint()); });
    }

    void CanvasInputController::loadScrubs(const std::string& path) {
        const std::string file = path.empty() ? (executableDirectory() / "Resources" / "scrubs.json5").u8string() : path;
        scrubs_.load(file);
        scrubs_.loadOverrides(commands_.userFilePath("scrubs.json5"));
        context_.document.setScrubTypes(scrubs_.shared());
        for (const ScrubSet::Problem& problem : scrubs_.problems()) {
            context_.log.add(problem.warning ? Severity::warning : Severity::error, "scrubs",
                             problem.type.empty() ? problem.message : problem.type + " " + problem.message);
        }
    }

    void CanvasInputController::registerScrubCommands() {
        if (!context_.commands.has("scrubs.reload")) {
            commands_.add(*this, "scrubs.reload", "Read the scrub keys again", "Rings", [this] {
                loadScrubs();
                context_.model.say("Scrub keys read again");
            });
        }
        if (!context_.commands.has("scrubs.designer")) {
            commands_.add(*this, "scrubs.designer", "Design the scrub keys", "Rings", [this] { openScrubDesigner(); });
        }
    }

    void CanvasInputController::openScrubDesigner() {
        if (scrubFrame_ == nullptr) {
            buildScrubDesigner();
        }
        if (!scrubFrame_->isVisible()) {
            scrubDesigner_->model().start(scrubs_);
            const Rect owner = context_.frame.windowRect();
            if (!owner.empty()) {
                scrubFrame_->moveTo(Rect(owner.left() + 60.0f, owner.top() + 60.0f, 1180.0f, 760.0f));
            }
        }
        showShapeAdds();
        scrubFrame_->show();
    }

    void CanvasInputController::showShapeAdds() {
        const NodeRef shape = graph_.selectionModel().primary();
        if (!shape.valid() || !context_.document.hasNode(shape)) {
            scrubDesigner_->setShapeAdds(std::nullopt, {});
            return;
        }
        std::vector<std::string> rows;
        for (const ScrubEntry& entry : ownScrubEntries(context_.document, shape)) {
            const jitnodes::Node& node = context_.document.node(entry.node);
            rows.push_back(std::string(1, entry.key) + "  " + entry.label + "  (" + node.name() + ", " + node.typeName() + ")");
        }
        scrubDesigner_->setShapeAdds(context_.document.node(shape).name(), rows);
    }

    void CanvasInputController::useScrubs(const ScrubSet& scrubs) {
        scrubs_ = scrubs;
        scrubsChanged();
    }

    void CanvasInputController::buildScrubDesigner() {
        scrubFrame_ = createOwned<ToolFrame>();
        scrubFrame_->setTitle("Scrub keys");
        scrubFrame_->setBounds(Rect(0.0f, 0.0f, 1180.0f, 760.0f));
        scrubFrame_->setMinimumSize(Size(900.0f, 600.0f));
        scrubFrame_->setActivatesOnClick(true);   // its fields and the sample take keystrokes
        if (context_.frame.frameHandle() == nullptr || !scrubFrame_->initialize(context_.frame.frameHandle())) {
            throw std::runtime_error("CanvasInputController: the scrub designer window could not be created (the main window does not exist yet)");
        }
#ifdef CURVY_GUI_AUTOMATION
        scrubFrame_->rootView().setName("scrubDesignerRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(scrubFrame_->rootView());
#endif
        scrubDesigner_ = new ScrubDesigner(jitnodes::NodeRegistry::instance());
        scrubFrame_->rootView().addChild(scrubDesigner_);
        connect(scrubFrame_->rootView().onSizeChanged, [this](View&, const Size& size) {
            scrubDesigner_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Handled;
        });
        const Rect client = scrubFrame_->rootView().getClientBounds();
        scrubDesigner_->setBounds(Rect(0.0f, 0.0f, client.width(), client.height()));
        connect(scrubDesigner_->onSave, [this](ScrubDesigner&) {
            saveScrubDesign();
            return SyncReturn::Handled;
        });
        connect(scrubDesigner_->onRevert, [this](ScrubDesigner&) {
            scrubDesigner_->model().start(scrubs_);
            scrubDesigner_->say("Back to the scrub keys in use");
            return SyncReturn::Handled;
        });
        connect(scrubDesigner_->onShowFile, [this](ScrubDesigner&) {
            const std::string path = commands_.userFilePath("scrubs.json5");
            context_.log.add(Severity::info, "scrubs", (path.empty() ? std::string("your scrub file") : path) + ":\n" +
                                                          scrubDesigner_->model().draft().overridesToText());
            scrubDesigner_->say(path.empty() ? "This window keeps no scrub file; the draft is in the message log" : "The draft's file is in the message log");
            return SyncReturn::Handled;
        });
        connect(scrubDesigner_->onSaveDefault, [this](ScrubDesigner&) {
            scrubDesigner_->say(saveDefaultScrubs());
            return SyncReturn::Handled;
        });
    }

    void CanvasInputController::saveScrubDesign() {
        if (scrubDesigner_ == nullptr) {
            return;
        }
        scrubs_ = scrubDesigner_->model().draft();
        scrubsChanged();
        scrubDesigner_->model().markSaved();
        scrubDesigner_->say("Saved");
    }

    std::string CanvasInputController::saveDefaultScrubs() {
#if defined(CURVY_SOURCE_DIR) && !defined(NDEBUG)
        const std::filesystem::path file = std::filesystem::u8path(CURVY_SOURCE_DIR) / "Resources" / "scrubs.json5";
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << scrubDesigner_->model().draft().toText();
        return out ? "Wrote " + file.u8string() + "; your own changes are in it now, and stay in your file too" : "cannot write " + file.u8string();
#else
        return "Save as default is only in a developer build";
#endif
    }

    void CanvasInputController::notification(Component& component, Operation operation) {
        if (operation == Operation::Removing && &component == scrubFrame_) {
            scrubDesigner_ = nullptr;   // it went with the window's views
            scrubFrame_ = nullptr;
        }
        Controller::notification(component, operation);
    }

    void CanvasInputController::runGuideCommand(const std::string& command) {
        if (!context_.model.documentOpen()) {
            return;
        }
        SketchDocument& document = context_.document;
        try {
            if (command == "view.toggleGuides") {
                document.setGuidesVisible(!document.guidesVisible());
                context_.model.say(document.guidesVisible() ? "Guides shown" : "Guides hidden");
            } else if (command == "view.lockGuides") {
                document.setGuidesLocked(!document.guidesLocked());
                context_.model.say(document.guidesLocked() ? "Guides locked" : "Guides unlocked");
            } else if (command == "view.clearGuides") {
                context_.model.say(document.clearGuides() ? "Guides cleared" : "No guides to clear");
            } else {
                document.setRulerOrigin(RulerOrigin());
                context_.model.say("Ruler origin reset to the page corner");
            }
        } catch (const std::runtime_error& error) {
            context_.model.say(error.what());
        }
    }

    // ---- Pen and mouse ----

    std::optional<Point> CanvasInputController::pointer() const {
        return pointerKnown_ ? std::optional<Point>(pointer_) : std::nullopt;
    }

    void CanvasInputController::setPointer(const Point& pt) {
        pointer_ = pt;
        pointerKnown_ = true;
    }

    bool CanvasInputController::isGraphShown() {
        bool shown = false;
        graphShown.syncCallFirst(*this, shown);
        return shown;
    }

    bool CanvasInputController::isRingOpen() {
        bool open = false;
        ringOpen.syncCallFirst(*this, open);
        return open;
    }

    Point CanvasInputController::ringAnchorPoint() {
        Point anchor;
        ringAnchor.syncCallFirst(*this, anchor);
        return anchor;
    }

    bool CanvasInputController::traceToolCurrent() const {
        return tools_.current() != nullptr && tools_.current()->id().compare(0, 5, "trace") == 0;
    }

    bool CanvasInputController::doubleClicked(const PenState& pen, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        const bool plainLeft = (buttons & mbmLeftButton) != 0 && (buttons & mbmRightButton) == 0 && !spaceDown_ && !pen.eraser &&
                               context_.model.documentOpen() && !isGraphShown() && !isRingOpen();
        if (plainLeft && tools_.current()->inputDoubleClick(toolEvent(pt, buttons, keys, false))) {
            setPointer(pt);
            return true;
        }
        return pressed(pen, pt, buttons, keys);
    }

    bool CanvasInputController::pressed(const PenState& pen, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        const bool used = pressedOnCanvas(pen, pt, buttons, keys);
        syncOptionsCard();
        return used;
    }

    bool CanvasInputController::pressedOnCanvas(const PenState& pen, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        setPointer(pt);
        panning_ = false;
        zooming_ = false;
        if (perspectivePicker_ != nullptr && perspectivePicker_->isOpen() && !perspectivePicker_->contains(pt)) {
            perspectivePicker_->close();
        }
        if (aboutCard_ != nullptr && aboutCard_->isOpen() && !aboutCard_->contains(pt)) {
            aboutCard_->close();
        }
        if (colorCard_ != nullptr && colorCard_->isOpen() && !colorCard_->contains(pt)) {
            colorCard_->close();
        }
        if (optionsCard_ != nullptr && optionsCard_->isOpen() && !optionsCard_->contains(pt)) {
            const Tool* cardTool = tools_.find(optionsCard_->toolId());
            if (cardTool == nullptr || !cardTool->optionsStayOpen() || cardTool != tools_.current()) {
                optionsCard_->close();
            }
        }
        if (pen.eraser && (buttons & mbmLeftButton) != 0) {
            switch (context_.settings.eraserEnd) {
                case Settings::EraserAction::Erase:
                    context_.model.say("(erase is not wired yet)");
                    break;
                case Settings::EraserAction::Undo:
                    if (context_.document.undoStack().canUndo()) {
                        context_.document.undoStack().undo();
                        context_.model.say("Undo");
                    } else {
                        context_.model.say("Nothing to undo");
                    }
                    break;
                case Settings::EraserAction::Nothing:
                    break;
            }
            return true;
        }
        if ((buttons & mbmRightButton) != 0 && context_.model.documentOpen() && context_.canvas.rulerAt(pt) != rulers::Region::None) {
            onRulerMenuRequested(*this, pt);   // a right click on a ruler is its unit menu, not the ring
            return true;
        }
        if ((buttons & mbmRightButton) != 0) {
            const bool barrel = pen.barrel || pen.inRange;   // Windows reports the barrel button as a right click; a mouse is not in range
            if (barrel && context_.settings.barrelButton == Settings::PenButton::Pan) {
                panning_ = true;
            } else if (!barrel || context_.settings.barrelButton == Settings::PenButton::Rings) {
                if (!tools_.current()->inputDown(toolEvent(pt, buttons, keys, true))) {
                    onRingRequested(*this, true);
                }
            }
            return true;
        }
        if ((buttons & mbmLeftButton) != 0 && !context_.model.documentOpen()) {
            context_.model.say("Tap Space to start");
            return true;
        }
        if ((buttons & mbmLeftButton) != 0 && spaceDown_) {   // Space held, then a press and drag: pan, or with Ctrl zoom around the press
            spaceUsed_ = true;
            if ((keys & kmCtrl) != 0) {
                zooming_ = true;
                zoomFrom_ = pt;
                zoomStart_ = context_.canvas.zoom();
            } else {
                panning_ = true;
            }
            return true;
        }
        if ((buttons & mbmLeftButton) == 0) {
            return false;
        }
        // A trace tool snaps to guides, so a press on one must start the tool's stroke, not move the guide.
        if (!isGraphShown() && !isRingOpen() && guideDrag_->begin(context_.canvas, pt, !traceToolCurrent())) {
            return true;
        }
        return tools_.current()->inputDown(toolEvent(pt, buttons, keys, false));
    }

    ToolEvent CanvasInputController::toolEvent(const Point& pt, std::uint32_t buttons, std::uint32_t keys, bool secondary) const {
        ToolEvent event;
        event.view = pt;
        event.document = context_.canvas.toDocument(pt);
        event.buttons = buttons;
        event.keys = keys;
        event.secondary = secondary;
        const RootView* root = context_.canvas.rootView();
        event.pen = root != nullptr && root->penState().inRange;
        event.time = newui::performanceNowSeconds();
        if (root != nullptr && root->penState().inRange) {
            const PenState& state = root->penState();
            event.hasPressure = state.hasPressure;
            event.hasTilt = state.hasTilt;
            event.eraser = state.eraser;
            event.barrel = state.barrel;
            event.tiltX = float(state.tiltX);
            event.tiltY = float(state.tiltY);
            event.twist = float(state.twist);
            if (state.timeSeconds > 0.0) {
                event.time = state.timeSeconds;
            }
        }
        if (root != nullptr && root->penState().inContact && root->penState().hasPressure) {
            event.pressure = std::min(1.0f, std::max(0.0f, root->penState().pressure));
        }
        return event;
    }

    SyncReturn CanvasInputController::mouseMoved(const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        CanvasView& canvas = context_.canvas;
        canvas.setPointer(pt);
        if (panning_) {
            if ((buttons & (mbmRightButton | mbmLeftButton)) != 0) {
                canvas.panBy(pt.x - pointer_.x, pt.y - pointer_.y);
            } else {
                panning_ = false;
            }
        }
        if (zooming_) {
            if ((buttons & mbmLeftButton) != 0) {
                // Up or right zooms in, down or left out; 200 pixels is one doubling, and the point pressed stays where it is.
                const float travel = (pt.x - zoomFrom_.x) + (zoomFrom_.y - pt.y);
                canvas.zoomAt(zoomFrom_, zoomStart_ * std::pow(2.0f, travel / 200.0f));
            } else {
                zooming_ = false;
            }
        }
        if (guideDrag_->active()) {
            if ((buttons & mbmLeftButton) != 0) {
                guideDrag_->move(canvas, pt);
            } else {
                guideDrag_->cancel(canvas);
            }
        } else if (tools_.current() != nullptr && !panning_ && !zooming_) {
            tools_.current()->inputMove(toolEvent(pt, buttons, keys, false));
        }
        setPointer(pt);
        onPointerMoved(*this, pt, buttons, keys);
        return SyncReturn::Handled;
    }

    SyncReturn CanvasInputController::mouseReleased(const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        panning_ = false;
        zooming_ = false;
        if (guideDrag_->end(context_.canvas, pt)) {
            return SyncReturn::Handled;
        }
        if (tools_.current() != nullptr) {
            tools_.current()->inputUp(toolEvent(pt, buttons, keys, (buttons & mbmRightButton) != 0));
        }
        syncOptionsCard();
        onPointerReleased(*this, pt, buttons, keys);
        return SyncReturn::Handled;
    }

    // ---- Keys ----

    bool CanvasInputController::closeOnEscape(std::uint32_t vk) {
        if (vk == vkEscape && perspectivePicker_ != nullptr && perspectivePicker_->isOpen()) {
            perspectivePicker_->close();
            return true;
        }
        if (vk == vkEscape && optionsCard_ != nullptr && optionsCard_->isOpen()) {
            optionsCard_->close();
            return true;
        }
        return false;
    }

    bool CanvasInputController::toolKeyDown(std::uint32_t vk, std::uint32_t mask) {
        ToolKeyEvent keyEvent;
        keyEvent.vk = vk;
        keyEvent.mask = mask;
        if (!tools_.current()->keyDown(keyEvent)) {
            return false;
        }
        syncOptionsCard();
        return true;
    }

    bool CanvasInputController::cycleSelection(int step) {
        return selectTool_->cycle(step);
    }

    void CanvasInputController::holdSpace(std::uint32_t mask) {
        if (!spaceDown_) {
            spaceDown_ = true;
            spaceUsed_ = (mask & kmCtrl) != 0;
            spaceStart_ = std::chrono::steady_clock::now();
            context_.model.setSpaceDown(true);
        }
    }

    void CanvasInputController::useSpace() {
        if (spaceDown_) {
            spaceUsed_ = true;
        }
    }

    void CanvasInputController::keyUp(std::uint32_t vk) {
        ToolKeyEvent keyEvent;
        keyEvent.vk = vk;
        tools_.current()->keyUp(keyEvent);
        if (vk == vkSpaceBar && spaceDown_) {
            spaceDown_ = false;
            context_.model.setSpaceDown(false);
            if (!spaceUsed_ && std::chrono::steady_clock::now() - spaceStart_ < std::chrono::milliseconds(context_.settings.spaceTapMs) && !isRingOpen()) {
                onRingRequested(*this, false);
            }
        }
    }

    // ---- Tool options ----

    void CanvasInputController::syncOptionsCard() {
        if (optionsInPanel()) {
            toolOptionsPanel_.refresh();   // a key, a command or the document may have changed what a row shows
        }
        if (optionsCard_ == nullptr || !optionsCard_->isOpen()) {
            return;
        }
        const Tool* cardTool = tools_.find(optionsCard_->toolId());
        if (cardTool == nullptr || !cardTool->optionsStayOpen()) {
            return;
        }
        if (cardTool != tools_.current()) {
            optionsCard_->close();
            return;
        }
        optionsCard_->refresh();
    }

    void CanvasInputController::showChosenSizeCard(const std::string& toolId) {
        if (context_.model.documentOpen()) {
            showToolOptions(toolId, Point(8.0f, 8.0f));
        }
    }

    void CanvasInputController::closeOptionsCard() {
        if (optionsCard_ != nullptr) {
            optionsCard_->close();
        }
    }

    bool CanvasInputController::showToolOptions(const std::string& toolId, const Point& at) {
        Tool* tool = tools_.find(toolId);
        if (tool == nullptr || optionsCard_ == nullptr) {
            return false;
        }
        if (optionsInPanel()) {
            if (tool->options().empty()) {
                return false;
            }
            optionsCard_->close();
            toolOptionsPanel_.showTool(tool);
            toolOptionsPanel_.setCollapsed(false);
            return true;
        }
        return optionsCard_->show(*tool, at);
    }

    bool CanvasInputController::optionsInPanel() const {
        if (panels_.dockCollapsed(DockSide::Right)) {
            return false;
        }
        const PanelInfo* info = panels_.layout().find("toolOptions");
        return info != nullptr && !info->userHidden && info->contextVisible;
    }

    void CanvasInputController::syncToolOptionsPanel() {
        if (!optionsInPanel()) {
            return;
        }
        closeOptionsCard();
        Tool* current = tools_.current();
        if (current != nullptr && toolOptionsPanel_.toolId() == current->id()) {
            toolOptionsPanel_.refresh();   // a layout change (a press that activates the panel) must not rebuild the control under the pointer
            return;
        }
        toolOptionsPanel_.showTool(current);
    }

}
