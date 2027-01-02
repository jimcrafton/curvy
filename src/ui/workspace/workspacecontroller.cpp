#include "curvy/ui/workspace/workspacecontroller.h"

#include "curvy/ui/workspace/aboutcard.h"
#include "curvy/ui/workspace/artboardscontroller.h"
#include "curvy/ui/workspace/camerascontroller.h"
#include "curvy/ui/workspace/effectscontroller.h"
#include "curvy/ui/workspace/textcontroller.h"
#include "curvy/document/pathediting.h"
#include "curvy/ui/workspace/pathcontroller.h"
#include "curvy/ui/panels/fontcard.h"
#include "curvy/ui/workspace/fontscontroller.h"
#include "curvy/ui/workspace/imagescontroller.h"
#include "curvy/ui/workspace/symbolscontroller.h"
#include "curvy/ui/canvas/symbolbar.h"
#include "curvy/ui/panels/symbolspanel.h"
#include "curvy/ui/workspace/motionblurcontroller.h"
#include "curvy/ui/swatches/colorcontroller.h"
#include "curvy/ui/tools/toolbox.h"
#include "curvy/ui/widgets/placeholder.h"
#include "curvy/ui/workspace/activitypanel.h"
#include "curvy/ui/assets/assetmanagermodel.h"
#include "curvy/ui/assets/assetmanagerpanel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/commandpalette.h"
#include "curvy/ui/panels/documentpanel.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/scripting/pyconsolepanel.h"
#include "curvy/ui/scripting/scripteditorpanel.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/panels/outlinepanel.h"
#include "curvy/ui/panels/selectpanel.h"
#include "curvy/ui/dialogs/settingsdialog.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/ui/workspace/pathandsearch.h"
#include "curvy/ui/workspace/scrubscontroller.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/topbarmiddle.h"
#include "curvy/ui/workspace/topbarmiddlecontroller.h"
#include "curvy/ui/workspace/recentdocumentscontroller.h"
#include "curvy/ui/workspace/autosavecontroller.h"
#include "curvy/ui/timeline/timelineview.h"
#include "curvy/ui/timeline/timelinecontroller.h"
#include "curvy/ui/timeline/timelinepanel.h"
#include "curvy/ui/panels/previewpanel.h"
#include "curvy/ui/panels/effectspanel.h"
#include "curvy/ui/panels/sideviewpanel.h"
#include "curvy/ui/timeline/xsheetpanel.h"
#include "curvy/ui/timeline/animlayerscontroller.h"
#include "curvy/ui/timeline/animlayerspanel.h"
#include "curvy/ui/tools/traceimagetool.h"
#include "curvy/ui/tools/tooloptionspanel.h"
#include "curvy/ui/panels/transformpanel.h"
#include "curvy/ui/workspace/uifont.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/dialogs.h>
#include <newui/font.h>
#include <newui/runloop.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/themedata.h>
#include <newui/uicolormanager.h>
#include <newui/uiinputmanager.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <vector>

namespace curvy {

    using namespace newui;

    namespace {

        BLRgba32 rgb(std::uint32_t value) { return BLRgba32(Theme::argb(value)); }

        template <typename T>
        T* find(Frame& frame, const char* name) {
            return dynamic_cast<T*>(frame.rootView().findView(name));
        }
    }

    WorkspaceController::WorkspaceController(Frame& frame, Settings& settings, const std::string& settingsPath) : FrameController(frame), frame_(frame), settings_(settings), document_(*new SketchDocument()) {
        addStandardFormats(formats_);
        documents_ = createOwned<DocumentController>();
        documents_->addDocument(&document_);
        loop_ = &RunLoop::current();
        settingsController_ = frame_.rootView().createOwned<SettingsController>(frame_, settings_, *loop_, settingsPath);
        TraceLook::setCurrent(settings_.traceLook);
    }

    void WorkspaceController::followSettings() {
        canvas_->setRulersVisible(settings_.rulersVisible);
        canvas_->setPickThroughClear(settings_.pickThroughClear);
        canvas_->style().markDirty();   // the grid
        trimUndoSoon();
        if (scripting_) {
            scripting_->applySettings();
        }
        if (effects_ != nullptr) {
            effects_->renderNodeChanged();
        }
        panels_->refreshDocks();
    }

    void WorkspaceController::trimUndoSoon() {
        if (undoTrimPosted_ || input_ == nullptr) {
            return;
        }
        undoTrimPosted_ = true;
        context_->loop.post(this, [this]() {
            undoTrimPosted_ = false;
            // A gesture or a typing session may still take its steps back; the graph changes again when it ends.
            if (tools().current() != nullptr && tools().current()->busy()) {
                return;
            }
            document_.undoStack().setMemoryLimit(std::size_t(settings_.undoMemoryMegabytes) * 1024 * 1024);
            document_.undoStack().trim();
        });
    }

    void WorkspaceController::makePanels() {
        documentPanel_ = makePanel<DocumentPanel>(document_);
        nodePanel_ = makePanel<NodePanel>(document_, *canvas_);
        listen(nodePanel_->onAskClearAnimation, [this](const std::string& question, bool& clear) { clear = confirm("Tie to swatch", question); });
        listen(nodePanel_->onMessage, [this](const std::string& message) { model_->say(message); });
        listen(nodePanel_->onFieldFocused, [this]() { referenceInTransform_ = false; });
        transformPanel_ = makePanel<TransformPanel>(document_, graphView_->selectionModel());
        listen(transformPanel_->onMessage, [this](const std::string& message) { model_->say(message); });
        listen(transformPanel_->onFieldFocused, [this]() { referenceInTransform_ = true; });
        listen(transformPanel_->onRefused, [this](const std::string& message) { reportRefusal("transform", message); });
        listen(transformPanel_->onEdited, [this]() {
            graphView_->style().markDirty();
            canvas_->style().markDirty();
        });
        toolOptionsPanel_ = makePanel<ToolOptionsPanel>();
        selectPanel_ = makePanel<SelectPanel>(document_, graphView_->selectionModel());
        listen(selectPanel_->onMessage, [this](const std::string& message) { model_->say(message); });
        listen(selectPanel_->onCollapsedChanged, [this]() {
            if (!selectPanel_->collapsed()) {
                selectPanel_->refresh();   // the time may have moved while it was collapsed
            }
        });
        outlinePanel_ = makePanel<OutlinePanel>(document_, graphView_->selectionModel());
        listen(outlinePanel_->onMessage, [this](const std::string& message) { model_->say(message); });
        assetPanel_ = makePanel<AssetManagerPanel>();
        assetModel_ = &assetPanel_->model();
        if (scriptConsole_ != nullptr) {
            consolePanel_ = makePanel<PyConsolePanel>(*scriptConsole_, &document_);
            editorPanel_ = makePanel<ScriptEditorPanel>();
        }
        timelinePanel_ = makePanel<TimelinePanel>();
        activityPanel_ = makePanel<ActivityPanel>(activity_->tasks(), activity_->log());
        previewPanel_ = makePanel<PreviewPanel>(document_, graphView_->selectionModel());
        xsheetPanel_ = makePanel<XsheetPanel>();
        animLayersPanel_ = makePanel<AnimLayersPanel>(document_);
        sideViewPanel_ = makePanel<SideViewPanel>(document_, graphView_->selectionModel());
        effectsPanel_ = makePanel<EffectsPanel>(document_, graphView_->selectionModel());
        symbolsPanel_ = makePanel<SymbolsPanel>(document_, graphView_->selectionModel());
        auto* bottom = dynamic_cast<SubView*>(frame_.rootView().findView("bottomAreaBody"));
        if (bottom == nullptr) {
            throw std::runtime_error("WorkspaceController: the window has no view named \"bottomAreaBody\"");
        }
        timelineView_ = new TimelineView();
        bottom->addChild(timelineView_);
    }

    void WorkspaceController::forgetRootOwned() {
        if (context_) {
            context_->loop.cancelPosts(this);
        }
        // The document and the workspace model outlive the views registered with them.
        if (canvas_ != nullptr) {
            model_->removeView(canvas_);
            document_.removeView(canvas_);
        }
        if (graphView_ != nullptr) {
            document_.removeView(graphView_);
        }
        settingsController_ = nullptr;
        graph_ = nullptr;
        graphView_ = nullptr;
        documentPanel_ = nullptr;
        nodePanel_ = nullptr;
        transformPanel_ = nullptr;
        toolOptionsPanel_ = nullptr;
        selectPanel_ = nullptr;
        outlinePanel_ = nullptr;
        assetPanel_ = nullptr;
        assetModel_ = nullptr;
        consolePanel_ = nullptr;
        editorPanel_ = nullptr;
        timelinePanel_ = nullptr;
        timelineView_ = nullptr;
        activityPanel_ = nullptr;
        previewPanel_ = nullptr;
        xsheetPanel_ = nullptr;
        animLayersPanel_ = nullptr;
        sideViewPanel_ = nullptr;
        effectsPanel_ = nullptr;
        symbolsPanel_ = nullptr;
        symbols_ = nullptr;
        symbolBar_ = nullptr;
        animLayersCard_ = nullptr;
        timeline_ = nullptr;
        animLayers_ = nullptr;
        library_ = nullptr;
        assets_ = nullptr;
        scripting_ = nullptr;
        swatches_ = nullptr;
        input_ = nullptr;
        artboards_ = nullptr;
        cameras_ = nullptr;
        effects_ = nullptr;
        texts_ = nullptr;
        paths_ = nullptr;
        fonts_ = nullptr;
        motionBlur_ = nullptr;
        images_ = nullptr;
        rings_ = nullptr;
        panels_ = nullptr;
        activity_ = nullptr;
        documentsController_ = nullptr;
        autosave_ = nullptr;
        commands_ = nullptr;
        canvas_ = nullptr;
        hintTool_ = nullptr;
        hintKeys_ = nullptr;
        hintInfo_ = nullptr;
        documentName_ = nullptr;
        documentUnsaved_ = nullptr;
        aboutCard_ = nullptr;
        colorCard_ = nullptr;
        fontCard_ = nullptr;
        color_ = nullptr;
        toolbox_ = nullptr;
        toolButton_ = nullptr;
    }

    void WorkspaceController::createGraphController(SubView& overlay) {
        graph_ = frame_.rootView().createOwned<GraphController>(frame_, *canvas_, overlay, document_, *model_, *panels_, *nodePanel_);
        listen(graph_->onFocusReleased, [this]() { focusCanvas(); });
        listen(graph_->onGraphCommandDone, [this]() {
            transformPanel_->refresh();
            selectPanel_->refresh();
        });
        graphView_->onKeyUp.add(this, &WorkspaceController::handleKeyUp);
    }

    void WorkspaceController::createAssetsController() {
        assets_ = frame_.rootView().createOwned<AssetsController>(*context_, *graphView_, *settingsController_, *assetPanel_, *assetModel_);
        listen(assets_->timelinePlaying, [this](bool& playing) { playing = timeline_ && timeline_->isPlaying(); });
        listen(assets_->onLibraryActionRequested, [this](const std::string& what, const std::string& name) {
            if (what == "edit") {
                editInputAsset(name);
            } else {
                libraryCommand(what, name);
            }
        });
    }

    void WorkspaceController::createLibraryController() {
        library_ = frame_.rootView().createOwned<LibraryController>(*context_, *graph_, *input_, *documentsController_);
        listen(library_->inputAssetsFolder, [this](std::filesystem::path& folder) { folder = userInputAssetsFolder(); });
        listen(library_->updateInstances, [this](const std::string& type, std::size_t& count, std::string& errors) {
            errors = assets_->updateInstances(type, count);
        });
        listen(library_->onAssetsChanged, [this]() {
            if (assets_) {
                assets_->refreshModel();
            }
            if (commands_ != nullptr) {
                graph_->registerAddNodeCommands(*commands_);
            }
        });
        listen(graph_->onNodeAdded, [this](const std::string& type) {
            settings_.addRecentNode(type);
            saveSettings();
        });
        listen(graph_->onBrowseRequested, [this](const std::string& text, const std::string& category) {
            graph_->browseNodes(text, category, settings_.recentNodes, settings_.favouriteNodes, settings_.nodeBrowserTiles);
        });
        listen(graph_->onBrowserViewChanged, [this](bool tiles) {
            settings_.nodeBrowserTiles = tiles;
            saveSettings();
        });
        listen(graph_->onFavouritesChanged, [this](const std::vector<std::string>& favourites) {
            settings_.favouriteNodes = favourites;
            saveSettings();
        });
    }

    void WorkspaceController::createScriptingController() {
        scripting_ = frame_.rootView().createOwned<ScriptingController>(*context_, *graphView_, *commands_, *input_, *documentsController_, *assets_,
                                                                       *settingsController_, scriptConsole_, consolePanel_, editorPanel_);
        listen(scripting_->onExitCode, [this](int code) { exitCode_ = code; });
        listen(scripting_->onFocusReleased, [this]() { focusCanvas(); });
        listen(scripting_->onScriptExecuted, [this]() {
            nodePanel_->show(graphView_->selectionModel().primary());
            transformPanel_->refresh();
            selectPanel_->refresh();
            previewPanel_->refresh();
            if (effects_ != nullptr) {
                effects_->renderNodeChanged();   // `node['renderer'] = 0` is no graph change
            }
            if (timeline_ != nullptr) {
                timeline_->documentChanged();
            }
        });
    }

    void WorkspaceController::createInputControllers() {
        input_ = frame_.rootView().createOwned<CanvasInputController>(*context_, *graphView_, *panels_, *commands_, *settingsController_, *toolOptionsPanel_);
        rings_ = frame_.rootView().createOwned<RingsController>(*context_, *graphView_, *panels_, *commands_, *input_);
        scrubs_ = frame_.rootView().createOwned<ScrubsController>(*context_, *graphView_, *commands_);
        listen(input_->graphShown, [this](bool& shown) { shown = graphShown() || (timeline_ != nullptr && timeline_->isFullView()); });
        listen(rings_->graphShown, [this](bool& shown) { shown = graphShown(); });
        // What the graph view takes from the canvas input and the rings.
        listen(graph_->ringKey, [this](std::uint32_t vk, bool shift, bool& used) {
            if (!menu().isOpen()) {
                used = false;
                return;
            }
            rings_->handleKey(vk, shift, [this]() { graph_->focus(); });
            used = true;
        });
        listen(graph_->nodeKeyCommand, [this](const std::string& key, std::string& command) { command = rings_->contextKeyCommand("node", key); });
        listen(graph_->onSpacePressed, [this](std::uint32_t mask) { input_->holdSpace(mask); });
        listen(graph_->onRingRequested, [this](const Point& at) {
            input_->setPointer(at);
            openRing(true);
        });
        listen(graph_->onPointerMoved, [this](const Point& pt, std::uint32_t buttons, std::uint32_t keys) { input_->mouseMoved(pt, buttons, keys); });
        listen(graph_->onPointerReleased, [this](const Point& pt, std::uint32_t buttons, std::uint32_t keys) { input_->mouseReleased(pt, buttons, keys); });
        listen(input_->onFocusReleased, [this]() { focusCanvas(); });
        listen(rings_->onCommandDone, [this]() { focusSurface(); });
        listen(rings_->onBrowseTyped, [this](const std::string& letter) {
            graph_->browseNodes(letter, std::string(), settings_.recentNodes, settings_.favouriteNodes, settings_.nodeBrowserTiles);
        });
        listen(rings_->onUnitsChanged, [this]() { documentPanel_->refresh(); });
        artboards_ = frame_.rootView().createOwned<ArtboardsController>(*context_, graphView_->selectionModel(), *commands_, *rings_, *settingsController_,
                                                                        *documentPanel_);
        listen(artboards_->onListRequested, [this]() {
            showDockPanel(documentPanel_);
            documentPanel_->tabs().selectTab(0);
        });
        listen(artboards_->onFocusReleased, [this]() { focusSurface(); });
        cameras_ = frame_.rootView().createOwned<CamerasController>(*context_, graphView_->selectionModel(), *commands_, *panels_, *sideViewPanel_);
        effects_ = frame_.rootView().createOwned<EffectsController>(*context_, *commands_, *panels_, *effectsPanel_, previewPanel_->view());
        motionBlur_ = frame_.rootView().createOwned<MotionBlurController>(*context_, *commands_);
        images_ = frame_.rootView().createOwned<ImagesController>(*context_, graphView_->selectionModel(), *commands_);
        listen(images_->onEdited, [this]() { nodePanel_->show(graphView_->selectionModel().primary()); });
        listen(nodePanel_->imageSection().onReplaceRequested, [this]() { commands_->run("image.replace"); });
        listen(nodePanel_->imageSection().onRelinkRequested, [this]() { commands_->run("image.relink"); });
        listen(nodePanel_->imageSection().onEmbedRequested, [this]() { commands_->run("image.embed"); });
        symbolBar_ = new SymbolBar();
        canvas_->addChild(symbolBar_);
        symbols_ = frame_.rootView().createOwned<SymbolsController>(*context_, graphView_->selectionModel(), *commands_, *symbolsPanel_, *symbolBar_);
        listen(symbols_->confirm, [this](const std::string& title, const std::string& question, bool& yes) { yes = confirm(title, question); });
        listen(symbols_->graphShown, [this](bool& shown) { shown = graphShown(); });
        listen(symbols_->onFocusReleased, [this]() { focusSurface(); });
        listen(graph_->onShown, [this]() { symbols_->refresh(); });
        listen(graph_->onFocusReleased, [this]() { symbols_->refresh(); });   // the graph was hidden
        listen(nodePanel_->symbolSection().onEditRequested, [this]() { commands_->run("symbol.edit"); });
        texts_ = frame_.rootView().createOwned<TextController>(*context_, graphView_->selectionModel(), *commands_, *input_, *settingsController_);
        paths_ = frame_.rootView().createOwned<PathController>(*context_, graphView_->selectionModel(), *commands_, *input_);
        listen(paths_->confirm, [this](const std::string& title, const std::string& question, bool& yes) { yes = confirm(title, question); });
        listen(nodePanel_->pointsSection().onMakePathRequested, [this](const NodeRef& node) { paths_->makePath(node); });
        fontCard_ = new FontCard();
        canvas_->addChild(fontCard_);
        input_->setFontCard(fontCard_);
        fonts_ = frame_.rootView().createOwned<FontsController>(*context_, graphView_->selectionModel(), *commands_, *settingsController_, *fontCard_);
        listen(fonts_->onFocusReleased, [this]() { focusSurface(); });
        listen(texts_->onFontRequested, [this](const std::vector<NodeRef>& texts) { fonts_->pickFor(texts); });
        listen(nodePanel_->textSection().onFontRequested, [this]() { commands_->run("text.font"); });
        listen(nodePanel_->textSection().onPathToggled, [this]() { commands_->run("text.toPath"); });
        listen(nodePanel_->textSection().onOutlinesRequested, [this]() { commands_->run("text.toOutlines"); });
        listen(nodePanel_->textSection().onAnimateRequested, [this](const Point& screen) {
            std::vector<PanelMenuEntry> entries;
            for (const std::string& command : TextController::animationCommands()) {
                entries.push_back(commands_->menuEntry(command));
            }
            panels_->presentMenu(entries, screen);
        });
        listen(nodePanel_->textSection().onReplaceRequested, [this](const std::string& font) { fonts_->replace(font); });
        listen(documentPanel_->fonts().onReplace, [this](const std::string& font) { fonts_->replace(font); });
        listen(outlinePanel_->onMissingRequested, [this](const NodeRef& node) {
            const std::string font = document_.missingFontOf(document_.itemOf(node));
            const std::string edits = pointEditHint(document_, node);
            graphView_->selectionModel().set(node);
            if (font.empty() && document_.missingPictureOf(document_.itemOf(node)).empty() && !edits.empty()) {
                model_->say(edits);   // Clear is in the Node panel, which shows the shape now
            } else if (font.empty()) {
                commands_->run("image.relink");
            } else {
                fonts_->replace(font);
            }
        });
    }

    void WorkspaceController::focusSurface() {
        if (graphShown()) {
            graph_->focus();
        } else {
            focusCanvas();
        }
    }

    void WorkspaceController::createDocumentsController() {
        documentsController_ = frame_.rootView().createOwned<DocumentsController>(*context_, *graphView_, *timeline_);
        const std::string autosaveFolder = settingsPath().empty() ? std::string()
                                                                  : (std::filesystem::u8path(settingsPath()).parent_path() / "autosave").u8string();
        autosave_ = frame_.rootView().createOwned<AutosaveController>(*context_, *documentsController_, autosaveFolder);
        context_->loop.post(autosave_, [this]() { autosave_->offerRecovery(); });
        listen(documentsController_->graphShown, [this](bool& shown) { shown = graphShown(); });
        listen(documentsController_->showGraph, [this](bool show) { showGraph(show); });
        listen(documentsController_->onBeforeDiscard, [this]() {
            input_->textTool().finishEditing();
            fonts_->cancel();
        });
        listen(documentsController_->onShowing, [this]() {
            input_->textTool().dropEditing();
            fonts_->drop();
        });
        listen(documentsController_->onShown, [this]() {
            assets_->rememberDocument();
            outlinePanel_->refresh();   // a load replaces the graph without a graph change
        });
        listen(nodePanel_->onRenderOutput, [this](const NodeRef& node) { documentsController_->renderOutput(node); });
        listen(documentsController_->onPageChanged, [this]() {
            documentPanel_->refresh();
            cameras_->documentShown();
            effects_->documentShown();
            motionBlur_->documentShown();
            if (swatches_) {
                swatches_->tab().setDocumentOpen(true);   // New, Open and Setup change the palettes without telling the tab
            }
        });
        listen(documentsController_->onSaved, [this]() { documentPanel_->metadata().refresh(); });
        listen(documentsController_->onOpened, [this]() {
            assets_->reportMigrationProblems();
            assets_->fireLoadedEvents();
        });
        listen(documentsController_->onRecentDocumentsChanged, [this]() { settingsController_->save(); });
    }

    // The top bar's colour button takes the place of its placeholder; its card lies on the canvas, above the graph overlay as the About card.
    void WorkspaceController::createColorController() {
        ColorButton* button = nullptr;
        if (auto* placeholder = find<SubView>(frame_, "colorButton")) {
            button = new ColorButton();
            if (!takePlaceOf(*placeholder, *button)) {
                button->free();
                button = nullptr;
            }
        }
        if (button == nullptr) {
            activity_->log().error("color", "workspace.newui has no colorButton placeholder in the top bar: the colour button is missing");
        }
        colorCard_ = new FillStrokeCard();
        canvas_->addChild(colorCard_);
        input_->setColorCard(colorCard_);
        if (!colorCard_->loaded()) {
            activity_->log().error("color", "Resources/fillStrokeCard.newui did not load: the colour card has no tabs");
        }
        color_ = frame_.rootView().createOwned<ColorController>(*context_, graphView_->selectionModel(), input_->gradientFocus(), button, *colorCard_);
        listen(input_->onEditGradientStop, [this]() { color_->editStop(); });
        listen(color_->onFocusReleased, [this]() { focusCanvas(); });
    }

    // The middle of the top bar takes the place of its placeholder (docs/shell-plan.md S8).
    void WorkspaceController::createTopBarMiddle() {
        auto* placeholder = find<SubView>(frame_, "topBarMiddle");
        auto* middle = new TopBarMiddle();
        if (placeholder == nullptr || !middle->takePlaceOf(*placeholder)) {
            middle->free();
            activity_->log().error("topBar", "workspace.newui has no topBarMiddle placeholder in the top bar: the middle of the bar is missing");
            return;
        }
        if (!middle->pathAndSearch().loaded()) {
            activity_->log().error("topBar", "Resources/pathAndSearch.newui did not load: Path and search is empty");
        }
        topBarMiddle_ = frame_.rootView().createOwned<TopBarMiddleController>(*context_, *graphView_, *graph_, *commands_, *settingsController_, *middle);
        listen(topBarMiddle_->onSearchRequested, [this](const std::string& text) { openPalette(text); });
        recentDocuments_ = frame_.rootView().createOwned<RecentDocumentsController>(*context_, *documentsController_, *autosave_, *commands_,
                                                                                    *settingsController_, middle->recentDocuments());
        listen(recentDocuments_->onMenu, [this](const std::vector<PanelMenuEntry>& entries, const Point& screen) {
            panels_->presentMenu(entries, screen);
            focusSurface();
        });
    }

    bool WorkspaceController::documentRecovered() const {
        return documentsController_ && documentsController_->recovered();
    }

    void WorkspaceController::frameShouldClose(bool& canClose) {
        if (scripting_ && scripting_->closingAfterRun()) {
            return;
        }
        if (documentsController_ && !documentsController_->canClose()) {
            canClose = false;
            return;
        }
        if (autosave_) {
            autosave_->documentClosed();
        }
        saveWindow();
    }

    // The window exists now, so a window that must be owned by it (the data window) can be made.
    void WorkspaceController::frameDidLoad() {
        canvas_ = find<CanvasView>(frame_, "canvas");
        if (canvas_ == nullptr) {
            throw std::runtime_error("WorkspaceController: workspace.newui has no view named \"canvas\"");
        }
        hintTool_ = find<Label>(frame_, "hintTool");
        hintKeys_ = find<Label>(frame_, "hintKeys");
        hintInfo_ = find<Label>(frame_, "hintInfo");
        documentName_ = find<Label>(frame_, "documentName");
        documentUnsaved_ = find<Label>(frame_, "documentUnsaved");

        model_ = new WorkspaceModel();
        setModel(model_);
        model_->addView(canvas_);
        document_.addView(canvas_);   // the canvas shows no page until a document is started (newDocument)
        settingsController_->applyContentBackground();
        // The root view is about to free what it owns: the pointers to it are dropped first.
        connect(frame_.rootView().onFreeing(), [this](Component&) {
            forgetRootOwned();
            return SyncReturn::Handled;
        });

        // What the root view owns is made in this order, and it frees it in the reverse one, so each refers only to what was made before
        // it: the settings controller (constructor), the activity controller, the panels controller, the panels, the graph, commands,
        // assets, canvas input and rings, timeline, documents, library, scripting and swatches controllers. The assets come before the
        // documents, whose cancelled load may still call them. The views (with the graph overlay) go after all of it.
        activity_ = frame_.rootView().createOwned<ActivityController>(*loop_);
        activity_->bindStatus(frame_.rootView());
        listen(activity_->onShowLog, [this]() {
            showActivityPanel();
            const auto& messages = activity_->log().messages();
            for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
                if (it->severity != Severity::info) {
                    model_->say(it->text);
                    return;
                }
            }
        });
        panels_ =frame_.rootView().createOwned<PanelsController>(frame_, settings_, *model_);
        listen(panels_->onSettingsChanged, [this]() { saveSettings(); });
        listen(panels_->onVisibilityChanged, [this]() {
            if (input_) {
                input_->syncToolOptionsPanel();
            }
        });
        listen(settingsController_->onApplied, [this]() { followSettings(); });
        listen(settingsController_->onSavingWindow, [this]() {
            if (panels_) {
                panels_->capture();   // the floating windows move without telling anyone
            }
        });
        SubView& graphOverlay = GraphController::loadOverlay(*canvas_, document_);
        graphView_ = dynamic_cast<GraphView*>(graphOverlay.findView("graphNodes"));   // loadOverlay checked it is there
        makePanels();
        createGraphController(graphOverlay);
        commands_ = frame_.rootView().createOwned<CommandsController>(frame_, *model_, *canvas_, *graphView_, settingsPath());
        listen(commands_->busyTask, [this](std::optional<std::string>& task) {
            if (busy()) {
                task = documentsController_->busyLabel();
            }
        });
        listen(commands_->onCommandRun, [this]() { syncOptionsCard(); });
        context_.emplace(WorkspaceContext{frame_, settings_, document_, *documents_, *model_, *canvas_, commands_->registry(), panels_->layout(), *loop_,
                                          activity_->log(), activity_->tasks(), formats_});
        createAssetsController();
        createInputControllers();
        timeline_ = frame_.rootView().createOwned<TimelineController>(*context_, *panels_,*timelineView_, *timelinePanel_, *xsheetPanel_,
                                                                       graphView_->selectionModel());
        animLayersCard_ = new AnimLayersCard(document_);
        canvas_->addChild(animLayersCard_);   // after the graph overlay, so it draws and takes presses above it
        animLayers_ = frame_.rootView().createOwned<AnimLayersController>(*context_, *panels_, *timelineView_, *animLayersPanel_, *animLayersCard_);
        listen(animLayers_->onTargetsChanged, [this]() {
            nodePanel_->show(graphView_->selectionModel().primary());
            transformPanel_->refresh();
        });
        listen(animLayers_->onSelectKeys, [this](const std::vector<KeyRef>& keys) {
            timeline_->setShown(true);
            timeline_->setSelectedKeys(keys);
        });
        listen(timeline_->canMoveTime, [this](bool& can) {
            if (busy()) {
                can = false;
            }
        });
        listen(rings_->timelinePointer, [this](std::optional<Point>& at) {
            const std::optional<Point> over = timeline_->isShown() ? timelineView_->pointer() : std::nullopt;
            at = over ? std::optional<Point>(timelineView_->mapTo(*canvas_, *over)) : std::nullopt;
        });
        listen(rings_->timelineTitle, [this](std::string& title) { title = timeline_->ringTitle(); });
        listen(timeline_->onFullViewChanged, [this]() {
            if (timeline_->isFullView()) {
                showGraph(false);
                if (previewPanel_ != nullptr && panels_ != nullptr && !previewBefore_) {
                    const PanelInfo* info = panels_->layout().find("preview");
                    previewBefore_ = PreviewBefore{previewPanel_->collapsed(), info != nullptr && info->userHidden,
                                                   panels_->dockCollapsed(DockSide::Right), panels_->rightDock().scrollOffset()};
                    showDockPanel(previewPanel_);
                }
            } else if (previewBefore_ && previewPanel_ != nullptr && panels_ != nullptr) {
                previewPanel_->setCollapsed(previewBefore_->collapsed);
                panels_->layout().setUserHidden("preview", previewBefore_->hidden);
                panels_->rightDock().scrollTo(previewBefore_->scroll);
                if (previewBefore_->dockCollapsed) {
                    panels_->setDockCollapsed(DockSide::Right, true);
                }
                previewBefore_.reset();
            }
            canvas_->style().markDirty();
            focusSurface();
        });
        listen(graph_->onShown, [this]() { timeline_->setFullView(false); });
        listen(timeline_->onRingRequested, [this](const Point& at) {
            rings_->openTimelineRing(timelineView_->lanes().mapTo(*canvas_, at));
            focusSurface();   // the ring's keys, and Esc, go where the canvas's keys go
        });
        createDocumentsController();
        createLibraryController();
        createScriptingController();
        listen(document_.onGraphChanged, [this]() { trimUndoSoon(); });
        listen(document_.onTimeMoved, [this]() { followTime(); });
        listen(document_.onLayerRefused, [this](const std::string& message) { reportRefusal("animation", message); });
        listen(document_.onSwatchUntied, [this](const std::string& message) {
            model_->say(message);
            activity_->log().info("swatches", message);
        });
        listen(document_.onPathsRewritten, [this](const std::string& message) { activity_->log().info("expressions", message); });
        listen(document_.afterEdit, [this](const std::string&) { lastRefusal_.clear(); });
        listen(timeline_->onControlUsed, [this]() { focusSurface(); });
        listen(timeline_->onEdited, [this]() {
            nodePanel_->show(graphView_->selectionModel().primary());
            transformPanel_->refresh();
            selectPanel_->refresh();
        });
        createColorController();
        createTopBarMiddle();
        addPanelSpecs();   // before the commands: each panel has one
        registerCommands();
        commands_->registerActions();
        scripting_->wireCommands();
        rings_->attachMenu();
        createPanels();
        bindViews();
        input_->makeTools();
        start();
    }

    void WorkspaceController::addPanelSpecs() {
        panels_->add({"document", "Document", DockSide::Right, false, documentPanel_});
        panels_->add({"node", "Node", DockSide::Right, false, nodePanel_});
        panels_->add({"transform", "Transform", DockSide::Right, false, transformPanel_});
        panels_->add({"toolOptions", "Tool Options", DockSide::Right, false, toolOptionsPanel_});
        // Used now and then: the title shows until it is opened (the ring's "By..." opens it).
        panels_->add({"select", "Select by", DockSide::Right, true, selectPanel_});
        // A long panel: likewise.
        panels_->add({"assets", "Assets", DockSide::Right, true, assetPanel_});
        if (consolePanel_ != nullptr) {
            panels_->add({"pyconsole", "Python Console", DockSide::Right, false, consolePanel_});
            panels_->add({"pyeditor", "Python Script Editor", DockSide::Right, false, editorPanel_});
        }
        // Set now and then; last, so it moves no other panel.
        panels_->add({"timeline", "Frame range", DockSide::Right, true, timelinePanel_});   // the id from when it was called Timeline: saved layouts match it
        // Added after the timeline, so a saved layout from before keeps every other panel where it was.
        panels_->add({"activity", "Activity", DockSide::Right, true, activityPanel_});
        // The timeline's panels (stage 6), after Activity for the same reason. The Preview is collapsed while the canvas shows the page.
        panels_->add({"preview", "Preview", DockSide::Right, true, previewPanel_});
        panels_->add({"xsheet", "Xsheet", DockSide::Right, true, xsheetPanel_});
        // Shell plan S6, last for the same reason.
        panels_->add({"outline", "Outline", DockSide::Right, false, outlinePanel_});
        // AN-19, last for the same reason; the Animate workspace shows it, Draw hides it.
        panels_->add({"animLayers", "Anim Layers", DockSide::Right, true, animLayersPanel_});
        // EX-26, last for the same reason; CamerasController shows it while the document has a camera.
        panels_->add({"sideView", "Side view", DockSide::Right, true, sideViewPanel_});
        panels_->layout().setContextVisible("sideView", false);
        // EX-27, last for the same reason.
        panels_->add({"effects", "Effects", DockSide::Right, true, effectsPanel_});
        // DG-55, last for the same reason.
        panels_->add({"symbols", "Symbols", DockSide::Right, true, symbolsPanel_});
    }

    void WorkspaceController::createPanels() {
        assets_->installFolders();
        if (!panels_->build()) {
            return;
        }
        scripting_->attachNodePanel(*nodePanel_);
        // Whatever the selection is, picked in the graph view or on the canvas, is what the panel shows. The selection is the graph view's,
        // which outlives the panels.
        graphView_->selectionModel().onChanged += [this](Model&) {
            if (nodePanel_ != nullptr) {
                nodePanel_->show(graphView_->selectionModel().primary());
                transformPanel_->refresh();
                selectPanel_->refresh();
            }
            return SyncReturn::Ignored;
        };
        panels_->restore();
        swatches_ = frame_.rootView().createOwned<SwatchesController>(*context_, *graph_, *panels_, *documentPanel_);
    }

    void WorkspaceController::placeTraceImage() {
        if (!model_->documentOpen()) {
            model_->say("Nothing is open to place an image in");
            return;
        }
        FileDialogOptions options;
        options.title = "Place reference image";
        options.filters.push_back({"Images", "*.png;*.jpg;*.jpeg;*.bmp;*.qoi"});
        options.filters.push_back({"All Files", "*.*"});
        std::string file;
        if (!Dialog::showOpenFile(frame_.frameHandle(), options, file) || file.empty()) {
            return;
        }
        try {
            document_.addTraceImage(file);
            tools().setCurrent("traceImage");
            static_cast<TraceImageTool*>(tools().current())->choose(document_.trace().images().size() - 1);
            canvas_->style().markDirty();
            input_->showChosenSizeCard("traceImage");
            model_->say("Placed " + DocumentsController::fileNameOf(file) + " on the trace layer: drag to move, drag a corner to resize");
        } catch (const std::runtime_error& problem) {
            model_->say("Could not place " + DocumentsController::fileNameOf(file) + ": " + problem.what());
        }
    }

    // The picture chosen with the Trace image tool, or the only one there is.
    void WorkspaceController::traceImageToImage() {
        const std::size_t count = document_.trace().images().size();
        if (!model_->documentOpen() || count == 0) {
            model_->say("There is no trace image");
            return;
        }
        std::optional<std::size_t> index;
        if (tools().current() != nullptr && tools().current()->id() == "traceImage") {
            index = static_cast<TraceImageTool*>(tools().current())->chosen();
        }
        if (!index && count == 1) {
            index = 0;
        }
        if (!index) {
            model_->say("Choose a trace image with the Trace image tool first");
            return;
        }
        const std::string name = DocumentsController::fileNameOf(document_.trace().images()[*index].path);
        const std::size_t mark = document_.undoStack().depth();
        try {
            SelectionModel& selection = graphView_->selectionModel();
            const NodeRef made = document_.imageFromTrace(*index, document_.drawingTarget(selection));
            document_.undoStack().mergeSince(mark, "Trace Image to Image");
            tools().setCurrent("select");
            selection.selectNodes({made}, SelectionModel::Combine::Replace);
            model_->say(name + " is an image in the drawing now");
        } catch (const std::runtime_error& problem) {
            document_.undoStack().rollbackTo(mark);
            model_->say("Could not make an image of " + name + ": " + problem.what());
        }
        canvas_->style().markDirty();
    }

    // The root view has freed the panels and feature controllers, and the views, before this: the frame frees it first.
    WorkspaceController::~WorkspaceController() = default;

    void WorkspaceController::bindViews() {
        rings_->bindViews();
        canvas_->onZoomChanged += [this](CanvasView&) {
            model_->setZoom(double(canvas_->zoom()) * 100.0);
            return SyncReturn::Handled;
        };
        input_->bindViews();
        // The document and the selection outlive the canvas.
        document_.onGuidesChanged += [this](SketchDocument&) {
            if (canvas_ != nullptr) {
                canvas_->style().markDirty();
            }
            return SyncReturn::Ignored;
        };
        document_.onTraceChanged += [this](SketchDocument&) {
            if (canvas_ != nullptr) {
                canvas_->style().markDirty();
            }
            return SyncReturn::Ignored;
        };
        connect(canvas_->onKeyFilter, [this](CanvasView&, std::uint32_t mask, std::uint32_t vk) {
            return SyncReturn(filterKey(mask, vk) ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(canvas_->onPaintTop, [this](CanvasView&, BLContext& ctx) {
            paintTop(ctx);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(canvas_->shapeSelected, [this](CanvasView&, const std::string& key, bool& selected) {
            selected = graphView_->selectionModel().isShapeKeySelected(key);
            return SyncReturn::Handled;
        });
        connect(canvas_->isolatedUid, [this](CanvasView&, std::uint32_t& uid) {
            const NodeRef isolated = graphView_->selectionModel().placedAs(graphView_->selectionModel().isolation());
            uid = isolated.valid() && document_.hasNode(isolated) ? document_.node(isolated).uid() : 0u;
            return SyncReturn(SyncReturn::Handled);
        });
        graphView_->selectionModel().onChanged += [this](Model&) {
            if (canvas_ != nullptr) {
                canvas_->style().markDirty();   // the outline of the selected shapes
                sayMissingFont();
            }
            return SyncReturn::Ignored;
        };
        canvas_->onKeyUp.add(this, &WorkspaceController::handleKeyUp);

        bindTopBar();
        bindToolbox();
        scripting_->bindViews(*panels_);
    }

    void WorkspaceController::sayMissingFont() {
        const SelectionModel& selection = graphView_->selectionModel();
        const bool here = selection.document() == &document_ && document_.hasNode(selection.primary());   // not the library's graph
        const std::string hint = here ? document_.missingHint(selection.primary()) : std::string();
        if (hint.empty() && !missingFontShown_.empty() && model_->hintKeys() == missingFontShown_) {
            model_->say(std::string());
        }
        if (!hint.empty() && hint != missingFontShown_) {
            model_->say(hint);
        }
        missingFontShown_ = hint;
    }

    void WorkspaceController::bindToolbox() {
        auto* body = find<SubView>(frame_, "leftAreaBody");
        if (body == nullptr) {
            return;
        }
        toolbox_ = new Toolbox();
        toolbox_->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        body->addChild(toolbox_);
        if (toolbox_->loaded()) {
            panels_->setDockFixedSize(DockSide::Left, toolbox_->preferredWidth());
        } else {
            activity_->log().error("toolbox", "Resources/toolDock.newui did not load: the toolbox is empty");
        }
        showToolsBuilt();
        listen(commands_->registry().onChanged, [this]() { showToolsBuilt(); });
        connect(toolbox_->onChosen, [this](Toolbox&, const std::string& command) {
            runCommand(command);
            focusCanvas();   // the button would keep the focus, and the next key belongs to the canvas
            return SyncReturn(SyncReturn::Handled);
        });
        connect(toolbox_->onHover, [this](Toolbox&, const std::string& command) {
            if (!command.empty()) {
                toolboxHintShown_ = toolboxHint(command);
                model_->say(toolboxHintShown_);
            } else if (!toolboxHintShown_.empty() && model_->hintKeys() == toolboxHintShown_) {
                model_->say(std::string());   // only the button's own line: not a message that came after it
                toolboxHintShown_.clear();
            }
            return SyncReturn(SyncReturn::Handled);
        });
        listen(tools().onCurrentChanged, [this](const Tool& tool) {
            if (toolbox_ != nullptr) {
                toolbox_->setCurrent("tool." + tool.id());
            }
        });
    }

    void WorkspaceController::showToolsBuilt() {
        if (toolbox_ == nullptr) {
            return;
        }
        for (const std::string& command : toolbox_->commands()) {
            toolbox_->setBuilt(command, commandWired(command));
        }
    }

    std::string WorkspaceController::toolboxHint(const std::string& command) const {
        const CommandRegistry::Entry* entry = commands().find(command);
        if (entry == nullptr) {
            return command;
        }
        const std::string key = commands_->shortcutFor(command);
        std::string text = entry->title + (key.empty() ? std::string() : " (" + key + ")");
        if (entry->planned) {
            text += ": not built yet";
        }
        return text;
    }

    void WorkspaceController::bindTopBar() {
        aboutCard_ = new AboutCard();
        canvas_->addChild(aboutCard_);   // after the graph overlay, so it draws and takes presses above it
        input_->setAboutCard(aboutCard_);
        if (!aboutCard_->loaded()) {
            activity_->log().error("about", "Resources/aboutCard.newui did not load: the About card is empty");
        }
        connect(aboutCard_->onDismissed, [this](AboutCard&) {
            focusCanvas();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(aboutCard_->statsWanted, [this](AboutCard&, SystemStats& stats) {
            stats = aboutStats();
            return SyncReturn(SyncReturn::Handled);
        });
        // A button that was clicked keeps the keyboard focus and would take the next Space, which belongs to the canvas.
        if (auto* logo = find<ToolbarButton>(frame_, "appLogo")) {
            connect(logo->onClick, [this](Control&) {
                runCommand("app.about");
                focusCanvas();
                return SyncReturn(SyncReturn::Handled);
            });
        }
        toolButton_ = find<ToolbarButton>(frame_, "toolButton");
        if (toolButton_ != nullptr) {
            connect(toolButton_->onClick, [this](Control&) {
                showTopBarMenu(*toolButton_, toolMenuEntries());
                return SyncReturn(SyncReturn::Handled);
            });
        }
        // Counted in memory only: the next settings save writes it, at the latest the one when the window closes.
        listen(tools().onCurrentChanged, [this](const Tool& tool) {
            settings_.useTool(tool.id());
            showCurrentTool();
        });
        if (auto* button = find<ToolbarButton>(frame_, "middleButton"); button != nullptr && topBarMiddle_ != nullptr) {
            connect(button->onClick, [this, button](Control&) {
                showTopBarMenu(*button, topBarMiddle_->menuEntries());
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (auto* button = find<ToolbarButton>(frame_, "editMenuButton")) {
            connect(button->onClick, [this, button](Control&) {
                showTopBarMenu(*button, editMenuEntries());
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (auto* button = find<ToolbarButton>(frame_, "viewButton")) {
            connect(button->onClick, [this, button](Control&) {
                showTopBarMenu(*button, viewMenuEntries());
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (auto* button = find<ToolbarButton>(frame_, "panelsButton")) {
            connect(button->onClick, [this, button](Control&) {
                showTopBarMenu(*button, panelsMenuEntries());
                return SyncReturn(SyncReturn::Handled);
            });
        }
    }

    void WorkspaceController::openPalette(const std::string& search) {
        SelectionModel& selection = graphView_->selectionModel();
        const std::vector<PaletteItem> items = model_->documentOpen() ? paletteItems(document_, selection) : std::vector<PaletteItem>();
        const PaletteChoice chosen = chooseFromPalette(frame_, commands(), commands_->keyMap(), search, items);
        if (!chosen.command.empty()) {
            runCommand(chosen.command);
        } else if (chosen.node.valid() && selection.reveal(chosen.node)) {
            const std::string missing = document_.missingHint(chosen.node);
            model_->say(missing.empty() ? "Selected " + document_.itemLabel(chosen.node) : missing);
            focusSurface();
        }
    }

    std::vector<std::string> WorkspaceController::toolMenuTools() {
        std::vector<std::string> ids;
        const auto offer = [this, &ids](const std::string& id) {
            if (ids.size() < kToolMenuMost && tools().find(id) != nullptr && commandWired("tool." + id) &&
                std::find(ids.begin(), ids.end(), id) == ids.end()) {
                ids.push_back(id);
            }
        };
        for (const std::string& id : settings_.mostUsedTools(kToolMenuMost)) {
            offer(id);
        }
        // Before there is a habit to follow, the built tools in the toolbox's order fill the list up.
        for (std::size_t i = 0; ids.size() < kToolMenuLeast && toolbox_ != nullptr && i < toolbox_->commands().size(); ++i) {
            offer(toolbox_->commands()[i].substr(std::string("tool.").size()));
        }
        return ids;
    }

    std::vector<PanelMenuEntry> WorkspaceController::toolMenuEntries() {
        std::vector<PanelMenuEntry> entries;
        const Tool* current = tools().current();
        for (const std::string& id : toolMenuTools()) {
            PanelMenuEntry entry = commands_->menuEntry("tool." + id, tools().find(id)->title());
            entry.checked = current != nullptr && current->id() == id;
            entries.push_back(entry);
        }
        PanelMenuEntry line;
        line.separator = true;
        entries.push_back(line);
        PanelMenuEntry all;
        all.text = "All tools...";   // the palette opened on the tools: not quite app.commandPalette, so the line names no command
        all.shortcut = commands_->shortcutFor("app.commandPalette");
        all.run = [this] { openPalette("tools"); };
        entries.push_back(all);
        return entries;
    }

    void WorkspaceController::showCurrentTool() {
        const Tool* tool = tools().current();
        if (toolButton_ == nullptr || tool == nullptr) {
            return;
        }
        const std::string command = "tool." + tool->id();
        toolButton_->setIcon(toolIcon(command));
        toolButton_->setText(tool->title());
        // The button is as wide as the name: the inset and icon on the left, a little room on the right.
        constexpr float kEdges = 6.0f + 10.0f;
        const float icon = toolButton_->icon().empty() ? 0.0f : toolButton_->iconSize() + ToolbarButton::kIconGap;
        const float text = std::ceil(toolButton_->style().resolvedFont().measureText(tool->title()).width);
        toolButton_->setDesiredSize(Size(kEdges + icon + text, toolButton_->bounds().height()));
        if (toolButton_->parent() != nullptr) {
            toolButton_->parent()->updateLayout();
        }
    }

    void WorkspaceController::showTopBarMenu(View& button, const std::vector<PanelMenuEntry>& entries) {
        panels_->presentMenu(entries, button.localToScreen(Point(0.0f, button.bounds().height())));
        focusSurface();
    }

    std::vector<PanelMenuEntry> WorkspaceController::editMenuEntries() {
        PanelMenuEntry line;
        line.separator = true;
        PanelMenuEntry path;
        path.text = "Path";
        path.children = paths_->menuEntries();
        std::vector<PanelMenuEntry> entries = {commands_->menuEntry("edit.undo", "Undo"), commands_->menuEntry("edit.redo", "Redo"), line,
                                               commands_->menuEntry("edit.cut", "Cut"), commands_->menuEntry("edit.copy", "Copy"),
                                               commands_->menuEntry("edit.paste", "Paste"), commands_->menuEntry("edit.duplicate", "Duplicate"),
                                               commands_->menuEntry("edit.delete", "Delete"), line, commands_->menuEntry("edit.selectAll", "Select all"),
                                               line, path};
        for (PanelMenuEntry& entry : entries) {
            if (!entry.command.empty()) {
                entry.enabled = commands().enabled(entry.command);
            }
        }
        return entries;
    }

    std::vector<PanelMenuEntry> WorkspaceController::viewMenuEntries() {
        PanelMenuEntry line;
        line.separator = true;
        return {commands_->menuEntry("workspace.draw", "Draw workspace"), commands_->menuEntry("workspace.animate", "Animate workspace"), line,
                commands_->menuEntry("view.toolbar", "Toolbox"), commands_->menuEntry("view.graph", "Graph"),
                commands_->menuEntry("view.timeline", "Timeline"), line, commands_->menuEntry("view.fitPage", "Fit artboard"),
                commands_->menuEntry("view.fitAll", "Fit all artboards"), commands_->menuEntry("view.nextArtboard", "Next artboard"),
                commands_->menuEntry("view.previousArtboard", "Previous artboard"), line,
                commands_->menuEntry("view.snapToArtwork", "Snap to artwork"), commands_->menuEntry("view.smartGuides", "Smart guides"),
                commands_->menuEntry("view.toggleGrid", "Show grid"), commands_->menuEntry("view.snapToGrid", "Snap to grid"), line,
                commands_->menuEntry("camera.view", "Camera view"),
                commands_->menuEntry("tool.focus", "Focus tool"),
                commands_->menuEntry("view.cameraEffects", "Effects in Camera view"),
                commands_->menuEntry("view.previewMotionBlur", "Preview motion blur"),
                commands_->menuEntry("camera.parallax", "Show parallax"),
                commands_->menuEntry("camera.add", "New camera")};
    }

    void WorkspaceController::registerWorkspaceCommands() {
        commands_->add(*this, "workspace.draw", "Draw workspace: timeline hidden, Select tool in Local mode", "View",
                       [this] { setWorkspace(Settings::WorkspaceKind::Draw); })
            .checked = [this] { return settings_.workspaceKind == Settings::WorkspaceKind::Draw; };
        commands_->add(*this, "workspace.animate", "Animate workspace: timeline shown, Select tool in Object mode", "View",
                       [this] { setWorkspace(Settings::WorkspaceKind::Animate); })
            .checked = [this] { return settings_.workspaceKind == Settings::WorkspaceKind::Animate; };
    }

    void WorkspaceController::setWorkspace(Settings::WorkspaceKind kind) {
        const bool animate = kind == Settings::WorkspaceKind::Animate;
        settings_.workspaceKind = kind;
        saveSettings();
        graphView_->selectionModel().setTransformMode(animate ? TransformMode::Object : TransformMode::Local);
        if (timeline_ != nullptr && timeline_->isShown() != animate) {
            timeline_->setShown(animate);
        }
        if (panels_ != nullptr && animLayersPanel_ != nullptr) {
            if (animate) {
                showDockPanel(animLayersPanel_);
            } else {
                panels_->layout().setUserHidden(animLayersPanel_->id(), true);
            }
        }
        model_->say(animate ? "Animate workspace: the Select tool changes objects (` for Local)"
                            : "Draw workspace: the Select tool changes local transforms (` for Object)");
    }

    std::vector<PanelMenuEntry> WorkspaceController::panelsMenuEntries() {
        std::vector<PanelMenuEntry> entries;
        for (const PanelSpec& spec : panels_->specs()) {
            entries.push_back(commands_->menuEntry("panels." + spec.id, spec.title));
        }
        PanelMenuEntry line;
        line.separator = true;
        entries.push_back(line);
        entries.push_back(commands_->menuEntry("view.properties", panels_->dockCollapsed(DockSide::Right) ? "Show panel dock" : "Hide panel dock"));
        entries.push_back(commands_->menuEntry("panels.resetLayout", "Reset panel layout"));
        return entries;
    }

    SystemStats WorkspaceController::aboutStats() {
        return systemStats(model_->documentOpen() ? &document_ : nullptr, &activity_->tasks(), canvas_->lastPaintMillis());
    }

    void WorkspaceController::toggleAbout() {
        if (aboutCard_ == nullptr) {
            return;
        }
        if (aboutCard_->isOpen()) {
            aboutCard_->close();
            return;
        }
        constexpr float kInset = 8.0f;   // under the logo, at the canvas's top left
        aboutCard_->show(aboutStats(), Point(kInset, kInset));
    }

    // The Node panel is what shows the selection, so whatever selects something or shows the graph makes sure the dock it lives in is open.
    void WorkspaceController::ensureDockShown(DockSide side) {
        if (panels_) {
            panels_->ensureShown(side);
        }
    }

    void WorkspaceController::start() {
        canvas_->setDocument(nullptr);
        graphView_->setDocument(nullptr);
        model_->setDocument(false, std::string());
        showTitle();
        if (toolbox_ != nullptr && tools().current() != nullptr) {
            toolbox_->setCurrent("tool." + tools().current()->id());   // the first tool became current without onCurrentChanged
        }
        showCurrentTool();
        focusCanvas();
    }

    void WorkspaceController::focusCanvas() {
        if (RootView* root = canvas_->rootView()) {
            if (SubView* target = UIInputManager::instance().resolveClickFocusTarget(canvas_)) {
                root->setFocusedSubView(target);
            }
        }
    }

    SyncReturn WorkspaceController::modelChanged(Model&) {
        // A label sizes itself when the bar is laid out, so new text needs a layout pass or it is clipped to the old width.
        std::vector<View*> bars;
        auto show = [&bars](Label* label, const std::string& text, bool fitWidth) {
            if (label != nullptr && label->text() != text) {
                label->setText(text);
                if (fitWidth) {   // flex does not measure text, so these two are sized to it here
                    if (auto* style = dynamic_cast<LabelStyle*>(&label->style())) {
                        label->setDesiredSize(Size(std::ceil(style->resolvedFont().measureText(text).width) + 4.0f, label->bounds().size().height));
                    }
                }
                if (std::find(bars.begin(), bars.end(), label->parent()) == bars.end()) {
                    bars.push_back(label->parent());
                }
            }
        };
        show(hintTool_, model_->hintTool(), true);
        show(hintKeys_, model_->hintKeys(), false);
        if (hintKeys_ != nullptr && model_->hintRefused() != hintRefusedShown_) {
            hintRefusedShown_ = model_->hintRefused();
            if (hintRefusedShown_) {
                hintKeys_->setTextColor(rgb(Theme::current().danger));
            } else {
                hintKeys_->setTextRole("MutedText");
            }
        }
        show(hintInfo_, model_->hintInfo(), false);
        show(documentName_, model_->documentName(), true);
        show(documentUnsaved_, model_->documentUnsaved() ? "\xE2\x80\xA2" : "", true);   // the amber dot, U+2022
        for (View* bar : bars) {
            bar->updateLayout();
        }
        return SyncReturn::Handled;
    }

    void WorkspaceController::useReference(int what) {
        if (!model_->documentOpen()) {
            return;
        }
        if (referenceInTransform_) {
            TransformPanel::Part part = TransformPanel::Part::Object;
            std::string param;
            if (transformPanel_->lastField(part, param)) {
                if (what == 0) {
                    transformPanel_->copyReference(part, param);
                } else {
                    transformPanel_->pasteReference(part, param, what == 2);
                }
                return;
            }
        } else if (nodePanel_->referenceRow(nodePanel_->lastFieldRow())) {
            if (what == 0) {
                nodePanel_->copyReference(nodePanel_->lastFieldRow());
            } else {
                nodePanel_->pasteReference(nodePanel_->lastFieldRow(), what == 2);
            }
            return;
        }
        model_->say("Click a number field in the Node or Transform panel first");
    }

    void WorkspaceController::stepArtboard(int step) {
        const std::vector<NodeRef> boards = document_.artboards();
        const auto active = std::find(boards.begin(), boards.end(), document_.activeArtboard());
        if (active == boards.end()) {
            return;
        }
        const int count = int(boards.size());
        const int next = (int(active - boards.begin()) + step + count) % count;
        try {
            document_.setActiveArtboard(boards[std::size_t(next)]);
        } catch (const std::exception& problem) {
            model_->say(problem.what());
            return;
        }
        canvas_->zoomToFit();
        model_->say(objectLabel(document_.node(boards[std::size_t(next)])) + " (" + std::to_string(next + 1) + " of " + std::to_string(count) + ")");
    }

    void WorkspaceController::registerFitCommands() {
        commands_->add(*this, "view.fitPage", "Fit artboard", "View", [this] {
            if (model_->documentOpen()) {
                canvas_->zoomToFit();
                model_->say("Fit artboard");
            }
        });
        commands_->add(*this, "view.fitAll", "Fit all artboards", "View", [this] {
            if (model_->documentOpen()) {
                canvas_->zoomToFitAll();
                model_->say("Fit all artboards");
            }
        });
        const auto step = [this](const char* id, const char* title, int by, std::uint32_t key) {
            CommandRegistry::Entry& entry = commands_->add(*this, id, title, "View", [this, by] { stepArtboard(by); });
            entry.enabled = [this] { return model_->documentOpen() && document_.artboards().size() > 1; };
            entry.bindings = {{"canvas", key, kmUndefined}};
        };
        step("view.nextArtboard", "Next artboard", 1, vkPgDown);
        step("view.previousArtboard", "Previous artboard", -1, vkPgUp);
    }

    void WorkspaceController::registerCommands() {
        documentsController_->registerFileCommands(commands_->registry());
        settingsController_->registerDialogCommand(*commands_, *model_, rings_, scrubs_);
        documentsController_->registerPageCommands(commands_->registry());
        rings_->loadRings();
        rings_->registerRingCommands();
        scrubs_->loadScrubs();
        scrubs_->registerScrubCommands();

        registerFitCommands();
        artboards_->registerCommands();
        cameras_->registerCommands();
        effects_->registerCommands();
        texts_->registerCommands();
        paths_->registerCommands();
        motionBlur_->registerCommands();
        images_->registerCommands();
        symbols_->registerCommands();
        commands_->add(*this, "view.toolbar", "Show / hide the left dock", "View", [this] { panels_->toggle(DockSide::Left); }).checked = [this] {
            return panels_ != nullptr && !panels_->dockCollapsed(DockSide::Left);
        };
        commands_->add(*this, "view.properties", "Show / hide the right dock", "View", [this] { panels_->toggle(DockSide::Right); });
        commands_->add(*this, "param.copyReference", "Copy reference (the parameter field used last)", "Edit", [this] { useReference(0); });
        commands_->add(*this, "param.pasteReference", "Paste reference (into the parameter field used last)", "Edit", [this] { useReference(1); });
        commands_->add(*this, "param.pasteReferenceAbsolute", "Paste reference, absolute (into the parameter field used last)", "Edit",
                       [this] { useReference(2); });
        if (topBarMiddle_ != nullptr) {
            topBarMiddle_->registerCommands();
        }
        library_->registerCommands(*commands_);
        graph_->registerShowCommand(*commands_);
        const auto history = [this](const char* id, const char* title, bool forward, std::uint32_t key, std::uint32_t mask) {
            CommandRegistry::Entry& entry = commands_->add(*this, id, title, "Edit", [this, forward] { stepHistory(forward); });
            entry.allowedWhileBusy = true;
            entry.bindings.push_back({"global", key, mask});
            return &entry;
        };
        history("edit.undo", "Undo", false, vkLetterZ, kmCtrl);
        history("edit.redo", "Redo", true, vkLetterY, kmCtrl)->bindings.push_back({"global", vkLetterZ, kmCtrl | kmShift});
        const auto textHistory = [this](const char* id, const char* title, bool forward, std::uint32_t key, std::uint32_t mask) {
            CommandRegistry::Entry& entry = commands_->add(*this, id, title, "Edit", [this, forward] {
                if (auto* editor = dynamic_cast<TextControl*>(frame_.rootView().focusedSubView())) {
                    if (forward) {
                        editor->redo();
                    } else {
                        editor->undo();
                    }
                } else if (input_->editingText()) {
                    input_->tools().current()->stepText(forward);
                }
            });
            entry.allowedWhileBusy = true;
            entry.bindings.push_back({"textInput", key, mask});
            return &entry;
        };
        textHistory("text.undo", "Undo text", false, vkLetterZ, kmCtrl);
        textHistory("text.redo", "Redo text", true, vkLetterY, kmCtrl)->bindings.push_back({"textInput", vkLetterZ, kmCtrl | kmShift});
        input_->registerSelectAllCommand();
        input_->registerTransformModeCommands();
        input_->registerDeleteCommand();
        input_->registerArrangeCommands();
        input_->registerDuplicateCommand();
        input_->registerClipboardCommands();
        input_->registerGroupCommands();
        input_->registerLightCommand();
        input_->registerOffsetCommands();
        CommandRegistry::Entry& palette = commands_->add(*this, "app.commandPalette", "Command palette...", "Edit", [this] { openPalette(std::string()); });
        palette.allowedWhileBusy = true;
        palette.bindings = {{"global", vkLetterP, kmCtrl | kmShift}};
        settingsController_->registerThemeCommand(*commands_, *model_);
        input_->registerRulersCommand();
        input_->registerDimensionsCommand();
        CommandRegistry::Entry& renderer = commands_->add(*this, "view.renderer", "Switch between the Render node and the Proxy Renderer", "View", [this] {
            try {
                const bool proxy = !document_.rendererIsProxy();
                document_.setRendererProxy(proxy);
                model_->say(proxy ? "Proxy Renderer: outlines only" : "Render node");
            } catch (const std::exception& problem) {
                model_->say(problem.what());
            }
        });
        renderer.enabled = [this] { return model_->documentOpen() && document_.rendererNode() != jitnodes::invalidNodeId; };
        input_->registerGuideCommands();

        registerPanelCommands();
        registerWorkspaceCommands();
        graphView_->selectionModel().setTransformMode(settings_.workspaceKind == Settings::WorkspaceKind::Animate ? TransformMode::Object
                                                                                                                  : TransformMode::Local);
        commands_->add(*this, "app.about", "About curvy: versions, memory and timings", "View", [this] { toggleAbout(); }).allowedWhileBusy = true;
        scripting_->registerCommands();
        commands_->add(*this, "select.by", "Select by...", "Select", [this] { showSelectPanel(); });
        commands_->add(*this, "outline.newLayer", "New Layer", "Object", [this] { outlinePanel_->newLayer(); });
        commands_->add(*this, "outline.newGroup", "New Group", "Object", [this] { outlinePanel_->newGroup(); });
        commands_->add(*this, "outline.delete", "Delete in Outline", "Object", [this] { outlinePanel_->deleteSelected(); });
        CommandRegistry::Entry& cancelAll = commands_->add(*this, "tasks.cancelAll", "Cancel all background tasks", "File", [this] {
            const std::size_t pending = activity_->tasks().pending();
            activity_->tasks().cancelAll();
            model_->say(pending == 0 ? std::string("No background task is running") : "Cancelling " + std::to_string(pending) + (pending == 1 ? " task" : " tasks"));
        });
        cancelAll.allowedWhileBusy = true;
        commands_->add(*this, "select.similar", "Select similar", "Select", [this] {
            if (selectPanel_ && !selectPanel_->selectSimilar()) {
                model_->say(selectPanel_->status());
            }
        });

        input_->registerToolCommands();

        commands_->add(*this, "view.toggleTrace", "Show / hide the trace layer", "Trace", [this] {
            if (model_->documentOpen()) {
                document_.setTraceVisible(!document_.trace().visible());
                model_->say(document_.trace().visible() ? "Trace layer shown" : "Trace layer hidden");
            }
        }).checked = [this] { return model_->documentOpen() && document_.trace().visible(); };
        commands_->add(*this, "trace.toggleGuides", "Show / hide the perspective guides", "Trace", [this] {
            if (model_->documentOpen()) {
                document_.setTraceGuidesVisible(!document_.trace().guidesVisible());
                model_->say(document_.trace().guidesVisible() ? "Perspective guides shown" : "Perspective guides hidden");
            }
        }).checked = [this] { return model_->documentOpen() && document_.trace().guidesVisible(); };
        commands_->add(*this, "trace.lock", "Lock / unlock the trace layer", "Trace", [this] {
            if (model_->documentOpen()) {
                document_.setTraceLocked(!document_.trace().locked());
                model_->say(document_.trace().locked() ? "Trace layer locked" : "Trace layer unlocked");
            }
        });
        commands_->add(*this, "trace.clear", "Delete every trace item", "Trace", [this] {
            if (model_->documentOpen()) {
                try {
                    model_->say(document_.clearTrace() ? "Trace layer cleared" : "The trace layer is empty");
                } catch (const std::runtime_error& error) {
                    model_->say(error.what());
                }
            }
        });
        commands_->add(*this, "trace.placeImage", "Place a reference image", "Trace", [this] { placeTraceImage(); });
        commands_->add(*this, "trace.toImage", "Make the trace image an image in the drawing", "Trace", [this] { traceImageToImage(); }).enabled =
            [this] { return model_->documentOpen() && !document_.trace().images().empty(); };
        input_->registerSnapCommands();

        graph_->registerNodeCommands(*commands_);
        graph_->loadNodeCatalogue(*commands_, activity_->log());
        graph_->registerAddNodeCommands(*commands_);
        graph_->registerBrowseCommands(*commands_);

        timeline_->registerCommands(commands_->registry());
        animLayers_->registerCommands(commands_->registry());
        color_->registerCommands(commands_->registry());
        commands_->registerPlannedCommands();
        rings_->checkRings();
    }

    void WorkspaceController::registerPanelCommands() {
        for (const PanelSpec& spec : panels_->specs()) {
            const std::string id = spec.id;
            CommandRegistry::Entry& entry = commands_->add(*this, "panels." + id, spec.title + " panel: show / hide", "View", [this, id] {
                panels_->togglePanel(id);
            });
            entry.checked = [this, id] { return panels_ != nullptr && panels_->panelShown(id); };
            entry.allowedWhileBusy = true;
        }
        CommandRegistry::Entry& reset = commands_->add(*this, "panels.resetLayout", "Reset panel layout", "View", [this] {
            panels_->resetLayout();
            model_->say("Panels back in their first layout");
        });
        reset.allowedWhileBusy = true;
    }

    void WorkspaceController::showActivityPanel() {
        showDockPanel(activityPanel_);
    }

    void WorkspaceController::showDockPanel(Panel* panel) {
        if (panel == nullptr || panels_ == nullptr) {
            return;
        }
        ensureDockShown(DockSide::Right);
        panels_->layout().setUserHidden(panel->id(), false);
        panel->setCollapsed(false);
        panels_->scrollToPanel(panel->id());
    }

    void WorkspaceController::showSelectPanel() {
        ensureDockShown(DockSide::Right);
        selectPanel_->setCollapsed(false);
        selectPanel_->refresh();
        if (panels_) {
            panels_->scrollToPanel(selectPanel_->id());
        }
        model_->say("Select by: choose a property, then a value");
    }

    bool WorkspaceController::confirm(const std::string& title, const std::string& question) {
        bool answer = false;
        if (onConfirm.syncCallFirst(*this, title, question, answer).handled()) {
            return answer;
        }
        return Dialog::showMessageBox(frame_.frameHandle(), question, title, MessageBoxButtons::YesNo, MessageBoxIcon::Question) == DialogResult::Yes;
    }

    void WorkspaceController::reportRefusal(const std::string& source, const std::string& message) {
        model_->sayRefused(message);
        if (animLayers_ != nullptr) {
            animLayers_->flashRefusal(message);
        }
        if (message != lastRefusal_) {
            activity_->log().warning(source, message);
            lastRefusal_ = message;
        }
    }

    // The document, which tells of the time, outlives the panels.
    void WorkspaceController::followTime() {
        if (nodePanel_ == nullptr || !model_->documentOpen()) {
            return;
        }
        nodePanel_->followTime();
        transformPanel_->followTime();
        if (!selectPanel_->collapsed()) {
            selectPanel_->refresh();   // the values it counts may be animated
        }
    }

    // ---- Keys ----

    bool WorkspaceController::stepHistory(bool forward) {
        newui::UndoStack& stack = document_.undoStack();
        if (tools().current() != nullptr && tools().current()->stepDrawing(forward)) {
            return true;
        }
        if (!(forward ? stack.canRedo() : stack.canUndo())) {
            model_->say(forward ? "Nothing to redo" : "Nothing to undo");
            return false;
        }
        const std::string what = forward ? stack.redoDescription() : stack.undoDescription();
        const std::set<NodeRef> instancesBefore = assets_ ? assets_->instancesBeforeStep() : std::set<NodeRef>();
        if (forward) {
            stack.redo();
        } else {
            stack.undo();
        }
        const std::string eventErrors = assets_ ? assets_->fireAfterStep(instancesBefore) : std::string();
        // The panel is not a view of the document: it shows the selected node again (a node an undo removed shows as an empty panel).
        nodePanel_->show(graphView_->selected());
        transformPanel_->refresh();
        selectPanel_->refresh();
        graphView_->style().markDirty();
        canvas_->style().markDirty();
        model_->say(eventErrors.empty() ? (forward ? "Redo " : "Undo ") + what : eventErrors);
        return true;
    }

    // Who gets a canvas key, in this order: text being typed on the canvas; Esc stops a running task; an open ring; Esc closes the perspective picker, then the options
    // card; Esc leaves the timeline's full view, Tab over the timeline enters or leaves it; the current tool; the recent colours; Tab
    // cycles the selected shapes, else (without Shift) shows the graph; Space. Keys
    // bound to commands never get here: the run loop takes them first. Changing the order changes what a key does.
    bool WorkspaceController::filterKey(std::uint32_t mask, std::uint32_t vk) {
        if (input_->editingText() && !menu().isOpen() && input_->toolKeyDown(vk, mask)) {
            return true;
        }
        if ((mask & kmAlt) != 0 || ((mask & kmCtrl) != 0 && vk != vkSpaceBar)) {   // Ctrl+Space is the zoom drag
            return false;
        }
        const bool shift = (mask & kmShift) != 0;
        if (vk == vkEscape && animLayersCard_ != nullptr && animLayersCard_->isOpen()) {
            animLayersCard_->close();
            return true;
        }
        if (busy() && vk == vkEscape && !menu().isOpen()) {
            if (!scripting_ || !scripting_->cancelRunning()) {
                documentsController_->cancelTask();
            }
            return true;
        }
        if (menu().isOpen()) {
            rings_->handleKey(vk, shift, [this]() { focusCanvas(); });
            return true;
        }
        if (vk == vkEscape && aboutCard_ != nullptr && aboutCard_->isOpen()) {
            aboutCard_->close();
            return true;
        }
        if (vk == vkEscape && colorCard_ != nullptr && colorCard_->isOpen()) {
            colorCard_->close();
            return true;
        }
        if (vk == vkEscape && fontCard_ != nullptr && fontCard_->isOpen()) {
            fontCard_->dismiss();
            return true;
        }
        if (input_->closeOnEscape(vk)) {
            return true;
        }
        if (vk == vkEscape && timeline_ != nullptr && timeline_->isFullView()) {
            timeline_->setFullView(false);
            return true;
        }
        if (vk == vkTab && !shift && timeline_ != nullptr && (timeline_->isFullView() || timelineView_->pointer())) {
            timeline_->setFullView(!timeline_->isFullView());
            return true;
        }
        if (vk == vkEscape && canvas_->isCameraView() && !graphShown() && !input_->selectTool().busy()) {
            cameras_->showView(false);
            return true;
        }
        if (input_->toolKeyDown(vk, mask)) {
            return true;
        }
        if (recentColorKey(vk, shift)) {
            return true;
        }
        if (vk == vkTab && !graphShown() && input_->cycleSelection(shift ? -1 : 1)) {
            return true;
        }
        if (vk == vkTab && !shift) {
            toggleGraph();
            return true;
        }
        if (vk == vkSpaceBar) {
            input_->holdSpace(mask);
            return true;
        }
        input_->useSpace();
        return false;
    }

    SyncReturn WorkspaceController::handleKeyUp(View&, std::uint32_t, int, int, std::uint32_t vk) {
        input_->keyUp(vk);
        return SyncReturn::Handled;
    }

    // ---- Painting over the canvas ----

    void WorkspaceController::paintTop(BLContext& ctx) const {
        if (model_->documentOpen()) {
            const SelectionModel& selection = graphView_->selectionModel();
            const bool typing = input_ && input_->editingText();   // the outlines would lie over the text being typed
            const jitnodes::GeometryHandle artwork = selection.empty() || typing ? nullptr : canvas_->shownArtwork();
            if (artwork != nullptr) {
                const BLPoint origin = canvas_->toView(BLPoint(0.0, 0.0));
                ctx.set_stroke_width(2.0);
                const ShapeGeometry shapeGeometry(*artwork);
                for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
                    if (!shape.key.empty() && selection.isShapeKeySelected(std::string(shape.key))) {
                        ctx.stroke_path(shapeGeometry.outline(shape, origin.x, origin.y, double(canvas_->zoom())), rgb(Theme::current().accent));
                    }
                }
            }
            // With the parallax shown only the Select tool has something to handle, the camera's frame.
            if (input_ && input_->tools().current() != nullptr &&
                (!canvas_->isParallax() || input_->tools().current() == &input_->selectTool())) {
                input_->paintOverlay(ctx);
            }
            if (animLayers_ != nullptr) {
                animLayers_->paintCanvasCue(ctx);
            }
            return;
        }
        const Font font = uiFont(13.0f);
        BLFont* blFont = font.blFont();
        if (blFont == nullptr || !blFont->is_valid()) {
            return;
        }
        const Rect client = canvas_->getClientBounds();
        const std::string text = "Tap Space to start";
        ctx.set_fill_style(rgb(Theme::current().textMuted));
        newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(double(client.width() - font.measureText(text).width) * 0.5, double(client.height()) * 0.5)), *blFont, text);
    }

}
