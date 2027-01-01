#include "curvy/ui/canvas/canvasinputcontroller.h"

#include "curvy/base/utf8.h"
#include "curvy/document/cameranode.h"
#include "curvy/document/objectnode.h"
#include "curvy/scripting/scriptconsole.h"

#include "curvy/ui/swatches/fillstrokecard.h"
#include "curvy/ui/panels/fontcard.h"
#include "curvy/ui/workspace/aboutcard.h"
#include "curvy/ui/tools/artboardtool.h"
#include "curvy/ui/tools/focustool.h"
#include "curvy/ui/tools/gradienttool.h"
#include "curvy/ui/tools/dimensiontool.h"
#include "curvy/ui/tools/freehandtool.h"
#include "curvy/ui/tools/pentool.h"
#include "curvy/ui/tools/shapetool.h"
#include "curvy/ui/tools/snapmark.h"
#include "curvy/ui/tools/snaptool.h"
#include "curvy/ui/tools/tracearctool.h"
#include "curvy/ui/tools/tracedimensiontool.h"
#include "curvy/ui/tools/traceimagetool.h"
#include "curvy/ui/tools/tracelinetool.h"
#include "curvy/ui/tools/traceperspectivetool.h"
#include "curvy/ui/tools/tracepolylinetool.h"
#include "curvy/ui/tools/tracerecttool.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/ui/tools/traceselecttool.h"

#include <jitnodes/graph/network.h>
#include <newui/automation.h>
#include <newui/clipboardmgr.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/runloop.h>
#include <newui/uiinputmanager.h>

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
        : context_(context), graph_(graph), panels_(panels), commands_(commands), settingsController_(settings), toolOptionsPanel_(toolOptionsPanel) {
        duplicate_ = createOwned<DuplicateController>(context_.document, graph_.selectionModel());
        connect(commands_.traceActive, [this](CommandsController&, bool& trace) {
            trace = traceToolCurrent();
            return SyncReturn::Handled;
        });
        connect(commands_.editingText, [this](CommandsController&, bool& typing) {
            typing = editingText();
            return SyncReturn::Handled;
        });
        // A command changes the document or what is current: the text being typed is one step by then. Moving the view leaves it.
        connect(commands_.onBeforeCommand, [this](CommandsController&, const std::string& command) {
            if (editingText() && command.compare(0, 5, "text.") != 0 && command.compare(0, 5, "view.") != 0) {
                textTool_->finishEditing();
            }
            // The same for a path being drawn; another tool ends it by itself, and undo takes back its last point.
            const auto startsWith = [&command](const char* prefix) { return command.rfind(prefix, 0) == 0; };
            if (tools_.current() != nullptr && !startsWith("tool.") && !startsWith("view.") && !startsWith("ring.") && command != "edit.undo" && command != "edit.redo") {
                tools_.current()->finishDrawing();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(commands_.canvasClaimsKey,[this](CommandsController&, std::uint32_t mask, std::uint32_t vk, bool& claimed) {
            if (tools_.current() != nullptr) {
                ToolKeyEvent keyEvent;
                keyEvent.vk = vk;
                keyEvent.mask = mask;
                // Delete and Backspace delete items (edit.delete) only with the Select tool; another tool keeps them (the trace tools
                // delete trace shapes with them).
                const bool deleteKey = vk == vkDelete || vk == vkBackSpace;
                claimed = tools_.current()->claimsKey(keyEvent) || (deleteKey && tools_.current() != selectTool_);
            }
            return SyncReturn::Handled;
        });
        connect(graph_.selectionModel().onPointsChanged, [this](SelectionModel&) {
            context_.canvas.style().markDirty();
            syncOptionsCard();
            return SyncReturn::Handled;
        });
        // Selected in the Outline or by a script: the card's simplify rows work on whole paths too.
        connect(graph_.selectionModel().onChanged, [this](Model&) {
            if (directSelectTool_ != nullptr && tools_.current() == directSelectTool_ && !directSelectTool_->busy()) {
                syncOptionsCard();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            if (directSelectTool_ != nullptr && tools_.current() == directSelectTool_ && !directSelectTool_->busy()) {
                syncOptionsCard();   // an undo or a script moved the points the card shows
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        gradientFocus_ = createOwned<GradientFocusModel>();
        connect(gradientFocus_->onChanged, [this](Model&) {
            context_.canvas.style().markDirty();
            syncOptionsCard();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(toolOptionsPanel_.onToggled,[this](auto&&...) {
            onFocusReleased(*this);
            return SyncReturn::Handled;
        });
    }

    void CanvasInputController::bindViews() {
        CanvasView& canvas = context_.canvas;
        snaps_ = std::make_unique<CanvasSnaps>(context_.document, canvas, context_.settings);
        guideDrag_ = std::make_unique<GuideDrag>(context_.document, &context_.settings.snap, snaps_.get());
        connect(guideDrag_->onCornerClick, [this](GuideDrag&) {
            onRulerMenuRequested(*this, pointer_);
            return SyncReturn(SyncReturn::Handled);
        });
        canvas.setRulersVisible(context_.settings.rulersVisible);
        canvas.setPickThroughClear(context_.settings.pickThroughClear);
        connect(canvas.traceSheetActive, [this](CanvasView&, bool& active) {
            active = traceToolCurrent();
            return SyncReturn::Handled;
        });
        connect(canvas.traceRigByTool, [this](CanvasView&, bool& byTool) {
            byTool = tools_.current() != nullptr && tools_.current()->id() == "tracePerspective";
            return SyncReturn::Handled;
        });
        connect(canvas.gridStep, [this](CanvasView&, double& step) {
            step = context_.settings.gridShown() ? context_.settings.snap.gridSize : 0.0;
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
        connect(canvas.onCameraViewChanged, [this](CanvasView& view) {
            if (view.isCameraView() && tools_.current() != nullptr) {
                tools_.current()->cancel();
            }
            if (!view.isCameraView() && tools_.current() != nullptr && tools_.current()->worksInCameraView()) {
                tools_.setCurrent("select");
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(canvas.onParallaxChanged, [this](CanvasView&) {
            if (tools_.current() != nullptr) {
                tools_.current()->cancel();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        // The held key's release goes to whatever has the keys now: a scrub ends here, putting its value and the pointer back.
        connect(canvas.onLostFocus, [this](View&) {
            if (selectTool_ != nullptr && selectTool_->scrub().scrubbing()) {
                selectTool_->scrub().cancel();
            }
            if (tools_.current() != nullptr) {
                tools_.current()->focusLost(windowLeaving_);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(canvas.onGotFocus, [this](View&) {
            if (tools_.current() != nullptr) {
                tools_.current()->focusGained();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(canvas.onKeyPress, [this](View&, std::uint32_t, int character, int, std::uint32_t) {
            if (editingText() && !isRingOpen()) {
                tools_.current()->characterTyped(char32_t(character));
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        // The window tells its root view before the view with the focus.
        if (RootView* root = canvas.rootView()) {
            connect(root->onLostFocus, [this](View&) {
                windowLeaving_ = true;
                return SyncReturn(SyncReturn::Ignored);
            });
            connect(root->onGotFocus, [this](View&) {
                windowLeaving_ = false;
                return SyncReturn(SyncReturn::Ignored);
            });
        }
    }

    void CanvasInputController::paintOverlay(BLContext& ctx) const {
        if (tools_.current() != nullptr) {
            tools_.current()->paintOverlay(ctx);
        }
        if (guideDrag_ && guideDrag_->active()) {
            paintSnap(ctx, guideDrag_->snapped(), context_.canvas.toView(BLPoint(0.0, 0.0)), double(context_.canvas.zoom()));
        }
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
        context.gradientFocus = gradientFocus_;
        context.editGradientStop = [this]() { onEditGradientStop(*this); };
        context.strokeRecorded = [this](const StrokeData& stroke) { onStrokeRecorded(*this, stroke); };
        context.duplicatedByDrag = [this](const std::vector<NodeRef>& copies, float dx, float dy) { duplicate_->remember(copies, dx, dy); };
        context.runCommand = [this](const std::string& command) { commands_.run(command); };
        context.makePathFirst = [this](const std::vector<NodeRef>& shapes, const std::string& what) {
            std::map<NodeRef, NodeRef> made;
            makePathFirst.syncCallFirst(*this, shapes, what, made);
            return made;
        };
        context.runKey = [this](std::uint32_t vk) {
            for (const KeyMap::Binding& binding : commands_.keyMap().bindings()) {
                if (binding.context == "canvas" && binding.key == KeyMap::Key{vk, kmUndefined}) {
                    commands_.run(binding.command);
                    return;
                }
            }
        };
        context.snaps = snaps_.get();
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
        context.editText = [this](const NodeRef& text, const BLPoint& at) {
            tools_.setCurrent("text");
            if (!textTool_->edit(text, at, "select")) {
                tools_.setCurrent("select");
            }
        };
        context.copyText = [this](const std::u16string& text) {
            if (!setClipboard.syncCallFirst(*this, utf16ToUtf8(text)).handled()) {
                ClipboardManager::setText(text);
            }
        };
        context.pasteText = [this]() {
            std::string given;
            if (getClipboard.syncCallFirst(*this, given).handled()) {
                return utf8ToUtf16(given);
            }
            std::u16string text;
            return ClipboardManager::getText(text) ? text : std::u16string();
        };
        selectTool_ = static_cast<SelectTool*>(&tools_.add(std::make_unique<SelectTool>(context)));
        directSelectTool_ = static_cast<DirectSelectTool*>(&tools_.add(std::make_unique<DirectSelectTool>(context)));
        tools_.add(std::make_unique<PenTool>(context));
        textTool_ = static_cast<TextTool*>(&tools_.add(std::make_unique<TextTool>(context, *createOwned<TextEditor>(context))));
        tools_.add(std::make_unique<FreehandTool>(context));
        tools_.add(std::make_unique<FreehandTool>(context, FreehandTool::Mode::Paintbrush));
        tools_.add(std::make_unique<FreehandTool>(context, FreehandTool::Mode::Scatter));
        tools_.add(std::make_unique<ArtboardTool>(context));
        tools_.add(std::make_unique<FocusTool>(context));
        tools_.add(std::make_unique<GradientTool>(context, *gradientFocus_));
        tools_.add(std::make_unique<DimensionTool>(context));
        tools_.add(std::make_unique<ShapeTool>(context, rectangleShape()));
        tools_.add(std::make_unique<ShapeTool>(context, ellipseShape()));
        tools_.add(std::make_unique<ShapeTool>(context, polygonShape()));
        tools_.add(std::make_unique<ShapeTool>(context, starShape()));
        tools_.add(std::make_unique<ShapeTool>(context, lineShape()));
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

    void CanvasInputController::registerTransformModeCommands() {
        CommandRegistry::Entry& toggle = commands_.add(*this, "select.transformMode", "Switch between Object and Local mode", "Select",
                                                       [this] { selectTool_->toggleTransformMode(); });
        toggle.checked = [this] { return graph_.selectionModel().transformMode() == TransformMode::Object; };
        toggle.bindings = {{"canvas", vkLeftApostrophe, kmUndefined}};
        CommandRegistry::Entry& object = commands_.add(*this, "select.objectMode", "Object mode: change the object's own transform", "Select",
                                                       [this] { selectTool_->setTransformMode(TransformMode::Object); });
        object.checked = [this] { return graph_.selectionModel().transformMode() == TransformMode::Object; };
        CommandRegistry::Entry& local = commands_.add(*this, "select.localMode", "Local mode: change the shape's local transform", "Select",
                                                      [this] { selectTool_->setTransformMode(TransformMode::Local); });
        local.checked = [this] { return graph_.selectionModel().transformMode() == TransformMode::Local; };
    }

    void CanvasInputController::registerDeleteCommand() {
        CommandRegistry::Entry& entry = commands_.add(*this, "edit.delete", "Delete", "Edit", [this] { deleteSelection(); });
        entry.enabled = [this] { return canEditSelection(); };
        entry.bindings = {{"canvas", vkDelete, kmUndefined}, {"canvas", vkBackSpace, kmUndefined}};
    }

    void CanvasInputController::deleteSelection() {
        SelectionModel& selection = graph_.selectionModel();
        if (tools_.current() == directSelectTool_ && !selection.points().empty()) {
            directSelectTool_->deletePoints();
            return;
        }
        const std::vector<NodeRef> items = selection.items();
        if (items.empty()) {
            context_.model.say("Nothing is selected to delete");
            return;
        }
        if (items.size() == 1 && context_.document.isArtboard(items.front())) {
            commands_.run("artboard.delete");
            return;
        }
        if (items.size() == 1 && context_.document.isCamera(items.front())) {
            commands_.run("camera.delete");
            return;
        }
        SketchDocument::RemoveResult result;
        try {
            result = context_.document.removeItems(items);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not delete: ") + problem.what());
            return;
        }
        if (result.removed > 0) {
            selection.clear();
        }
        std::string text = result.removed == 0 ? std::string("Nothing deleted")
                                               : "Deleted " + std::to_string(result.removed) + (result.removed == 1 ? " item" : " items");
        if (result.skipped > 0) {
            text += ", " + std::to_string(result.skipped) + (result.skipped == 1 ? " locked item left" : " locked items left");
        }
        context_.model.say(text);
    }

    void CanvasInputController::registerArrangeCommands() {
        struct Entry {
            const char* id;
            const char* title;
            SketchDocument::Arrange how;
            std::uint32_t vk;
            std::uint32_t mask;
        };
        const Entry entries[] = {
            {"arrange.bringToFront", "Bring to front", SketchDocument::Arrange::BringToFront, vkCloseBracket, kmCtrl | kmShift},
            {"arrange.bringForward", "Bring forward", SketchDocument::Arrange::BringForward, vkCloseBracket, kmCtrl},
            {"arrange.sendBackward", "Send backward", SketchDocument::Arrange::SendBackward, vkOpenBracket, kmCtrl},
            {"arrange.sendToBack", "Send to back", SketchDocument::Arrange::SendToBack, vkOpenBracket, kmCtrl | kmShift},
        };
        for (const Entry& e : entries) {
            const SketchDocument::Arrange how = e.how;
            CommandRegistry::Entry& entry = commands_.add(*this, e.id, e.title, "Arrange", [this, how] { arrangeSelection(how); });
            entry.enabled = [this] { return canEditSelection(); };
            entry.bindings = {{"canvas", e.vk, e.mask}};
        }
    }

    void CanvasInputController::arrangeSelection(SketchDocument::Arrange how) {
        const std::vector<NodeRef> items = graph_.selectionModel().items();
        if (items.empty()) {
            context_.model.say("Nothing is selected to arrange");
            return;
        }
        const bool up = how == SketchDocument::Arrange::BringToFront || how == SketchDocument::Arrange::BringForward;
        SketchDocument::ArrangeResult result;
        try {
            result = context_.document.arrangeItems(items, how);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not arrange: ") + problem.what());
            return;
        }
        std::string text;
        if (result.moved == 0) {
            text = result.skipped > 0 ? std::string("Nothing moved") : std::string(up ? "Already at the front" : "Already at the back");
        } else {
            text = std::string(up ? "Moved up " : "Moved down ") + std::to_string(result.moved) + (result.moved == 1 ? " item" : " items");
        }
        if (result.skipped > 0) {
            text += ", " + std::to_string(result.skipped) + (result.skipped == 1 ? " locked item left" : " locked items left");
        }
        context_.model.say(text);
    }

    void CanvasInputController::registerGroupCommands() {
        CommandRegistry::Entry& group = commands_.add(*this, "object.group", "Group the selected items", "Object", [this] { groupSelection(); });
        group.enabled = [this] { return canEditSelection(); };
        group.bindings = {{"canvas", vkLetterG, kmCtrl}};
        CommandRegistry::Entry& ungroup = commands_.add(*this, "object.ungroup", "Ungroup the selected groups", "Object", [this] { ungroupSelection(); });
        ungroup.enabled = [this] { return canEditSelection(); };
        ungroup.bindings = {{"canvas", vkLetterG, kmCtrl | kmShift}};
    }

    void CanvasInputController::registerLightCommand() {
        commands_.add(*this, "object.addLight", "New light", "Object", [this] { addLight(); }).enabled = [this] { return context_.model.documentOpen(); };
    }

    void CanvasInputController::addLight() {
        SketchDocument& document = context_.document;
        SelectionModel& selection = graph_.selectionModel();
        BLPoint at;
        if (context_.canvas.isCameraView()) {
            const BLRectI box = context_.canvas.cameraViewBox();
            const auto middle = cameras::view(document.camera(document.activeCamera()), double(box.w), double(box.h)).inverse().apply(box.w * 0.5, box.h * 0.5);
            at = BLPoint(middle.first, middle.second);
        } else {
            const BLRect seen = context_.canvas.visibleRect();
            at = BLPoint(seen.x + seen.w * 0.5, seen.y + seen.h * 0.5);
        }
        newui::UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        try {
            const NodeRef planned = document.drawingTarget(selection, false);
            if (planned.valid() && document.itemLocked(planned)) {
                context_.model.say("'" + objectLabel(document.node(planned)) + "' is locked: unlock it to add a light to it");
                return;
            }
            const NodeRef target = document.drawingTarget(selection);
            const auto inside = document.contentToDocument(target).inverse().apply(at.x, at.y);
            Light light;
            light.x = inside.first;
            light.y = inside.second;
            const NodeRef made = document.addLight(target, light);
            undo.mergeSince(mark, "Add Light");
            selection.selectNodes({document.lightNodeOf(made)}, SelectionModel::Combine::Replace);
            context_.model.say(objectLabel(document.node(made)) + ": a Lens flare in the Effects panel shows it");
        } catch (const std::runtime_error& problem) {
            undo.rollbackTo(mark);
            context_.model.say(problem.what());
        }
    }

    void CanvasInputController::groupSelection() {
        SelectionModel& selection = graph_.selectionModel();
        const std::vector<NodeRef> items = selection.items();
        if (items.empty()) {
            context_.model.say("Nothing is selected to group");
            return;
        }
        NodeRef group;
        try {
            group = context_.document.groupItems(items);
        } catch (const std::exception& problem) {
            const std::string text = std::string("Could not group: ") + problem.what();
            context_.log.warning("group", text);
            context_.model.say(text);
            return;
        }
        selection.selectNodes({group}, SelectionModel::Combine::Replace);
        context_.model.say("Grouped into " + context_.document.node(group).name());
    }

    void CanvasInputController::ungroupSelection() {
        SelectionModel& selection = graph_.selectionModel();
        std::vector<NodeRef> groups;
        for (const NodeRef& item : selection.items()) {
            if (context_.document.hasNode(item) && context_.document.node(item).hasTag(groupTag)) {
                groups.push_back(item);
            }
        }
        if (groups.empty()) {
            context_.model.say("Select a group to ungroup");
            return;
        }
        std::vector<NodeRef> released;
        std::size_t done = 0;
        for (const NodeRef& group : groups) {
            const std::string name = context_.document.node(group).name();
            try {
                const std::vector<NodeRef> items = context_.document.ungroup(group);
                released.insert(released.end(), items.begin(), items.end());
                ++done;
            } catch (const std::exception& problem) {
                const std::string text = "Could not ungroup " + name + ": " + problem.what();
                context_.log.warning("group", text);
                context_.model.say(text);
            }
        }
        if (done == 0) {
            return;
        }
        selection.selectNodes(released, SelectionModel::Combine::Replace);
        std::string text = "Ungrouped " + std::to_string(done) + (done == 1 ? " group" : " groups");
        if (done < groups.size()) {
            text += "; " + std::to_string(groups.size() - done) + " left (see the message log)";
        }
        context_.model.say(text);
    }

    void CanvasInputController::registerOffsetCommands() {
        struct Entry {
            const char* id;
            const char* title;
            const char* what;
        };
        const Entry entries[] = {
            {"transform.zero", "Zero transform (keep it as an offset)", "all"},
            {"transform.zeroMove", "Zero move (keep it as an offset)", "move"},
            {"transform.zeroRotate", "Zero rotation (keep it as an offset)", "rotate"},
            {"transform.zeroScale", "Zero scale and skew (keep them as an offset)", "scale"},
            {"transform.extractOffset", "Extract the offset into the transform", "extract"},
            {"transform.resetOffset", "Reset the offset (the item moves)", "reset"},
        };
        for (const Entry& e : entries) {
            const std::string what = e.what;
            CommandRegistry::Entry& entry = commands_.add(*this, e.id, e.title, "Transform", [this, what] { offsetSelection(what); });
            entry.enabled = [this] { return canEditSelection(); };
        }
    }

    void CanvasInputController::offsetSelection(const std::string& what) {
        const std::vector<NodeRef> items = graph_.selectionModel().items();
        if (items.empty()) {
            context_.model.say("Nothing is selected");
            return;
        }
        SketchDocument::OffsetResult result;
        try {
            const TransformMode mode = graph_.selectionModel().transformMode();
            if (what == "extract") {
                result = context_.document.extractOffsets(items, mode);
            } else if (what == "reset") {
                result = context_.document.resetOffsets(items, mode);
            } else if (const auto part = SketchDocument::transformPartFromName(what)) {
                result = context_.document.zeroTransforms(items, *part, mode);
            } else {
                return;
            }
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not change the offset: ") + problem.what());
            return;
        }
        for (const std::string& line : result.refused) {
            context_.log.warning("transform", "Left as it was: " + line);
        }
        const std::string verb = what == "extract" ? "Extracted the offset of " : what == "reset" ? "Reset the offset of " : "Zeroed ";
        std::string text = result.changed == 0 ? std::string("Nothing to change")
                                               : verb + std::to_string(result.changed) + (result.changed == 1 ? " item" : " items");
        if (!result.refused.empty()) {
            text += "; " + std::to_string(result.refused.size()) + " left as they were (see the message log)";
        }
        context_.model.say(text);
    }

    void CanvasInputController::registerDuplicateCommand() {
        CommandRegistry::Entry& entry = commands_.add(*this, "edit.duplicate", "Duplicate", "Edit", [this] { duplicateSelection(); });
        entry.enabled = [this] { return canEditSelection(); };
        entry.bindings = {{"canvas", vkLetterD, kmCtrl}};
    }

    void CanvasInputController::duplicateSelection() {
        if (graph_.selectionModel().empty()) {
            context_.model.say("Nothing is selected to duplicate");
            return;
        }
        if (const std::vector<NodeRef>& items = graph_.selectionModel().items(); items.size() == 1 && context_.document.isArtboard(items.front())) {
            commands_.run("artboard.duplicate");
            return;
        }
        if (const std::vector<NodeRef>& items = graph_.selectionModel().items(); items.size() == 1 && context_.document.isCamera(items.front())) {
            context_.model.say("A camera cannot be duplicated: New camera adds another");
            return;
        }
        const float offset = float(context_.settings.duplicateOffset);
        SketchDocument::DuplicateResult result;
        try {
            result = duplicate_->duplicateSelection(offset, offset);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not duplicate: ") + problem.what());
            return;
        }
        const std::size_t count = result.copies.size();
        std::string text = count == 0 ? std::string("Nothing duplicated") : "Duplicated " + std::to_string(count) + (count == 1 ? " item" : " items");
        if (result.skipped > 0) {
            text += ", " + std::to_string(result.skipped) + (result.skipped == 1 ? " locked item left" : " locked items left");
        }
        context_.model.say(text);
    }

    void CanvasInputController::registerClipboardCommands() {
        const auto selected = [this] { return canEditSelection(); };
        CommandRegistry::Entry& cut = commands_.add(*this, "edit.cut", "Cut", "Edit", [this] { copySelection(true); });
        cut.enabled = selected;
        cut.bindings = {{"canvas", vkLetterX, kmCtrl}};
        CommandRegistry::Entry& copy = commands_.add(*this, "edit.copy", "Copy", "Edit", [this] { copySelection(false); });
        copy.enabled = selected;
        copy.bindings = {{"canvas", vkLetterC, kmCtrl}};
        CommandRegistry::Entry& paste = commands_.add(*this, "edit.paste", "Paste", "Edit", [this] { pasteClipboard(false); });
        paste.enabled = [this] { return context_.model.documentOpen(); };
        paste.bindings = {{"canvas", vkLetterV, kmCtrl}};
        CommandRegistry::Entry& inPlace = commands_.add(*this, "edit.pasteInPlace", "Paste in place", "Edit", [this] { pasteClipboard(true); });
        inPlace.enabled = [this] { return context_.model.documentOpen(); };
        inPlace.bindings = {{"canvas", vkLetterV, kmCtrl | kmShift}};
    }

    void CanvasInputController::copySelection(bool cut) {
        SelectionModel& selection = graph_.selectionModel();
        if (selection.empty()) {
            context_.model.say(cut ? "Nothing is selected to cut" : "Nothing is selected to copy");
            return;
        }
        std::string text;
        std::size_t count = 0;
        std::size_t skipped = 0;
        try {
            if (cut) {
                const SketchDocument::CutResult result = context_.document.cutItems(selection.items());
                text = result.text;
                count = result.cut;
                skipped = result.skipped;
                if (count > 0) {
                    selection.clear();
                }
            } else {
                text = context_.document.copyItems(selection.items());
                count = text.empty() ? 0 : selection.items().size();
            }
        } catch (const std::exception& problem) {
            context_.model.say(std::string(cut ? "Could not cut: " : "Could not copy: ") + problem.what());
            return;
        }
        if (!text.empty() && !setClipboard.syncCallFirst(*this, text).handled()) {
            ClipboardManager::setText(utf8ToUtf16(text));
        }
        std::string said;
        if (text.empty()) {
            said = cut ? "Nothing cut" : "Nothing copied";
        } else if (cut) {
            said = "Cut " + std::to_string(count) + (count == 1 ? " item" : " items");
        } else {
            said = "Copied to the clipboard";
        }
        if (skipped > 0) {
            said += ", " + std::to_string(skipped) + (skipped == 1 ? " locked item left" : " locked items left");
        }
        context_.model.say(said);
    }

    void CanvasInputController::pasteClipboard(bool inPlace) {
        std::string text;
        if (!getClipboard.syncCallFirst(*this, text).handled()) {
            std::u16string wide;
            if (ClipboardManager::getText(wide)) {
                text = utf16ToUtf8(wide);
            }
        }
        if (!SketchDocument::isCopiedItems(text)) {
            context_.model.say("The clipboard holds no items to paste");
            return;
        }
        float dx = 0.0f;
        float dy = 0.0f;
        double x0 = 0.0;
        double y0 = 0.0;
        double x1 = 0.0;
        double y1 = 0.0;
        if (!inPlace && SketchDocument::copiedItemsBounds(text, x0, y0, x1, y1)) {
            CanvasView& canvas = context_.canvas;
            const Rect client = canvas.getClientBounds();
            Point at = canvas.screenToLocal(UIInputManager::instance().pointerScreenPosition());
            if (!client.contains(at)) {
                at = Point(client.left() + client.width() * 0.5f, client.top() + client.height() * 0.5f);
            }
            const BLPoint target = canvas.toDocument(at);
            dx = float(target.x - (x0 + x1) * 0.5);
            dy = float(target.y - (y0 + y1) * 0.5);
        }
        SelectionModel& selection = graph_.selectionModel();
        NodeRef into = selection.activeLayer();
        if (!into.valid()) {
            const std::vector<NodeRef> layers = context_.document.childrenOf();
            into = layers.empty() ? NodeRef() : layers.back();
        }
        std::vector<NodeRef> pasted;
        try {
            pasted = context_.document.pasteItems(text, into, dx, dy);
        } catch (const std::exception& problem) {
            context_.model.say(std::string("Could not paste: ") + problem.what());
            return;
        }
        selection.selectNodes(pasted, SelectionModel::Combine::Replace);
        const std::size_t count = pasted.size();
        context_.model.say("Pasted " + std::to_string(count) + (count == 1 ? " item" : " items"));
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
        tool("tool.directSelect", "Direct Select", "directSelect",
             "Direct Select: drag a point, a handle or a segment (Shift adds, Alt breaks a handle, arrows nudge, Delete removes)", true).bindings = {{"canvas", vkLetterA, kmUndefined}};
        tool("tool.pen", "Pen", "pen", "Pen: click a corner, drag a smooth point; on a selected path it adds and deletes points (Alt converts)").bindings = {{"canvas", vkLetterP, kmUndefined}};
        CommandRegistry::Entry& allHandles = commands_.add(*this, "view.allHandles", "Direct Select: show every handle of the chosen paths", "View", [this] {
            context_.settings.showAllHandles = !context_.settings.showAllHandles;
            settingsController_.save();
            context_.model.say(context_.settings.showAllHandles ? "Every handle shows" : "The selected points' handles show");
            context_.canvas.style().markDirty();
            syncOptionsCard();
        });
        allHandles.checked = [this] { return context_.settings.showAllHandles; };
        commands_.add(*this, "options.select", "Select tool options", "Tools", [this] { showToolOptions("select", ringAnchorPoint()); });
        tool("tool.pencil", "Freehand", "pencil", "Freehand: drag to draw a line, it is fitted with curves when you let go").bindings = {{"canvas", vkLetterB, kmUndefined}};
        options("options.pencil", "Freehand options", "pencil");
        tool("tool.paintbrush", "Paintbrush", "paintbrush", "Paintbrush: drag to draw a calligraphic stroke (nib size, angle and roundness are in its options)").bindings = {{"canvas", vkLetterB, kmShift}};
        options("options.paintbrush", "Paintbrush options", "paintbrush");
        tool("tool.scatter", "Scatter Brush", "scatter", "Scatter brush: drag to stand copies of a small shape along a stroke (shape, size, spacing and scatter are in its options)");
        options("options.scatter", "Scatter Brush options", "scatter");
        tool("tool.artboard", "Artboard", "artboard",
             "Artboard: drag on the grey for a new one, drag one to move it (Alt copies), drag its handles to resize it (Shift keeps proportions)").bindings = {{"canvas", vkLetterO, kmUndefined}};
        options("options.artboard", "Artboard tool options", "artboard");
        tool("tool.gradient", "Gradient", "gradient",
             "Gradient: drag on a shape to draw its gradient, drag the ends and stops (Shift 45\xC2\xB0, Alt copies a stop, Delete removes one)")
            .bindings = {{"canvas", vkLetterG, kmUndefined}};
        options("options.gradient", "Gradient tool options", "gradient");
        CommandRegistry::Entry& focus = commands_.add(*this, "tool.focus", "Focus", "Tools", [this] {
            if (!context_.document.activeCamera().valid()) {
                context_.model.say("There is no camera: New camera adds one");
                return;
            }
            context_.canvas.setCameraView(true);
            tools_.setCurrent("focus");
            context_.model.say("Focus: click the layer the camera is to have sharp, 0 or Esc leaves Camera view");
        });
        focus.enabled = [this] { return context_.model.documentOpen() && context_.document.activeCamera().valid(); };
        focus.bindings = {{"canvas", vkLetterF, kmUndefined}};
        tool("tool.dimension", "Dimension", "dimension",
             "Dimension: click a shape to show its sizes, drag a size to change it, double-click one to type a value").bindings = {{"canvas", vkLetterM, kmUndefined}};
        tool("tool.rect", "Rectangle", "rect", "Rectangle: drag a box (Shift square, Alt from the centre, Ctrl no snapping)").bindings = {{"canvas", vkLetterR, kmUndefined}};
        options("options.rect", "Rectangle options", "rect");
        tool("tool.ellipse", "Ellipse", "ellipse", "Ellipse: drag a box (Shift circle, Alt from the centre, Ctrl no snapping)").bindings = {{"canvas", vkLetterE, kmUndefined}};
        tool("tool.polygon", "Polygon", "polygon", "Polygon: drag from the centre out (Shift upright, Up / Down more or fewer sides, Ctrl no snapping)")
            .bindings = {{"canvas", vkLetterY, kmUndefined}};
        options("options.polygon", "Polygon options", "polygon");
        tool("tool.star", "Star", "star", "Star: drag from the centre out (Shift upright, Up / Down more or fewer points, Ctrl no snapping)")
            .bindings = {{"canvas", vkLetterY, kmShift}};
        options("options.star", "Star options", "star");
        tool("tool.line", "Line", "line", "Line: drag from one end to the other (Shift on 45-degree steps, Ctrl no snapping)").bindings = {{"canvas", vkBackSlash, kmUndefined}};
        tool("tool.text", "Text", "text", "Text: click to type, drag a box for text that wraps, click a text to edit it").bindings = {{"canvas", vkLetterT, kmUndefined}};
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
        const auto flag = [this](const char* id, const char* title, bool SnapOptions::*which) -> CommandRegistry::Entry& {
            CommandRegistry::Entry& entry = commands_.add(*this, id, std::string(title) + " on / off", "View", [this, title, which] {
                SnapOptions& snap = context_.settings.snap;
                snap.*which = !(snap.*which);
                settingsController_.save();
                context_.canvas.style().markDirty();   // the grid shows while it snaps
                context_.model.say(std::string(title) + (snap.*which ? ": on" : ": off") + (snap.enabled ? "" : " (all snapping is off)"));
            });
            entry.checked = [this, which] { return context_.settings.snap.*which; };
            return entry;
        };
        flag("view.snapToArtwork", "Snap to artwork", &SnapOptions::artwork);
        flag("view.smartGuides", "Smart guides", &SnapOptions::smartGuides);
        flag("view.snapToGrid", "Snap to grid", &SnapOptions::grid).bindings = {{"global", vkSingleQuote, kmCtrl | kmShift}};
        CommandRegistry::Entry& grid = commands_.add(*this, "view.toggleGrid", "Show / hide the grid", "View", [this] {
            Settings& settings = context_.settings;
            if (settings.snap.grid) {
                context_.model.say("The grid shows while Snap to grid is on");
                return;
            }
            settings.gridVisible = !settings.gridVisible;
            settingsController_.save();
            context_.canvas.style().markDirty();
            context_.model.say(settings.gridVisible ? "Grid shown" : "Grid hidden");
        });
        grid.checked = [this] { return context_.settings.gridShown(); };
        grid.bindings = {{"global", vkSingleQuote, kmCtrl}};
        commands_.add(*this, "options.snap","Snap options", "Trace", [this] { showToolOptions("snap", ringAnchorPoint()); });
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
                context_.model.say("Ruler origin reset to the artboard's corner");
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

    bool CanvasInputController::canEditSelection() const {
        const std::vector<NodeRef>& items = graph_.selectionModel().items();
        if (!context_.model.documentOpen() || context_.canvas.isCameraView() || items.empty()) {
            return false;
        }
        return !context_.canvas.isParallax() || (items.size() == 1 && context_.document.isCamera(items.front()));
    }

    bool CanvasInputController::toolTakesPointer() const {
        if (context_.canvas.isCameraView()) {
            return tools_.current() != nullptr && tools_.current()->worksInCameraView();
        }
        return tools_.current() != nullptr && (!context_.canvas.isParallax() || tools_.current() == selectTool_);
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
                               context_.model.documentOpen() && context_.canvas.canEditArtwork() && !isGraphShown() && !isRingOpen();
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
        if (fontCard_ != nullptr && fontCard_->isOpen() && !fontCard_->contains(pt)) {
            fontCard_->dismiss();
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
                    if (!context_.model.documentOpen() || !context_.canvas.canEditArtwork() || isGraphShown() || isRingOpen() ||
                        !tools_.current()->eraserDown(toolEvent(pt, buttons, keys, false))) {
                        context_.model.say("The eraser end does nothing here: it erases points with Direct Select and the Pen");
                    }
                    break;
                case Settings::EraserAction::Undo:
                    if (tools_.current()->stepDrawing(false)) {
                        break;
                    }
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
        if (context_.canvas.isCameraView() && !isGraphShown()) {
            if ((buttons & mbmRightButton) != 0) {
                onRingRequested(*this, true);
            } else if (!toolTakesPointer() || !tools_.current()->inputDown(toolEvent(pt, buttons, keys, false))) {
                context_.model.say("Camera view: 0 or Esc leaves it to edit the artwork");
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
                if (context_.canvas.isParallax() || !tools_.current()->inputDown(toolEvent(pt, buttons, keys, true))) {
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
        if (!isGraphShown() && !isRingOpen() && guideDrag_->begin(context_.canvas, pt, !traceToolCurrent(), (keys & kmCtrl) == 0)) {
            return true;
        }
        if (context_.canvas.isParallax() && !isGraphShown()) {
            if (!toolTakesPointer() || !selectTool_->pressCamera(toolEvent(pt, buttons, keys, false))) {
                context_.model.say("Parallax shown: turn it off to edit the artwork (View menu); the Select tool still moves the camera");
            }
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
        std::optional<CursorKind> toolCursor;
        if (guideDrag_->active()) {
            if ((buttons & mbmLeftButton) != 0) {
                guideDrag_->move(canvas, pt, (keys & kmCtrl) == 0);
            } else {
                guideDrag_->cancel(canvas);
            }
        } else if (toolTakesPointer() && !panning_ && !zooming_) {
            const ToolEvent event = toolEvent(pt, buttons, keys, false);
            tools_.current()->inputMove(event);
            if (context_.model.documentOpen() && !isGraphShown() && !isRingOpen()) {
                toolCursor = tools_.current()->cursorAt(event);
            }
        }
        canvas.setPointer(pt, toolCursor);
        setPointer(pt);
        onPointerMoved(*this, pt, buttons, keys);
        return SyncReturn::Handled;
    }

    SyncReturn CanvasInputController::mouseReleased(const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
        panning_ = false;
        zooming_ = false;
        if (guideDrag_->end(context_.canvas, pt, (keys & kmCtrl) == 0)) {
            return SyncReturn::Handled;
        }
        if (toolTakesPointer()) {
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
        const bool claimed = tools_.current() != nullptr && tools_.current()->claimsEscape() && !isGraphShown();
        if (vk == vkEscape && !claimed && optionsCard_ != nullptr && optionsCard_->isOpen()) {
            optionsCard_->close();
            return true;
        }
        return false;
    }

    bool CanvasInputController::toolKeyDown(std::uint32_t vk, std::uint32_t mask) {
        if (!toolTakesPointer() || (context_.canvas.isParallax() && !canEditSelection())) {
            return false;
        }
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
