#pragma once

// Only what the inline forwarders below call into; everything else is declared.
#include "curvy/ui/workspace/activitycontroller.h"
#include "curvy/ui/assets/assetscontroller.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/ui/assets/librarycontroller.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "curvy/ui/scripting/scriptingcontroller.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/services/systemstats.h"
#include "curvy/ui/swatches/swatchescontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/frame.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace newui {
    class Label;
    struct PenState;
}

namespace curvy {

    class AboutCard;
    class ColorController;
    class FillStrokeCard;
    class Toolbox;
    class ActivityPanel;
    class AssetEvents;
    class AssetManagerModel;
    class AssetManagerPanel;
    class CanvasView;
    class DocumentPanel;
    class GeneratorPreviewStrip;
    class GraphCrumbs;
    class GraphView;
    class LibraryDocument;
    class Marquee;
    class NodePanel;
    class PerspectivePicker;
    class PointTable;
    class PyConsolePanel;
    class PythonNodeTrust;
    class RadialMenu;
    class ScriptConsole;
    class ScriptEditorPanel;
    class ScrubsController;
    class ArtboardsController;
    class CamerasController;
    class EffectsController;
    class TextController;
    class PathController;
    class FontsController;
    class FontCard;
    class ImagesController;
    class SymbolsController;
    class SymbolsPanel;
    class SymbolBar;
    class MotionBlurController;
    class TopBarMiddleController;
    class RecentDocumentsController;
    class AutosaveController;
    class SelectPanel;
    class OutlinePanel;
    class SketchDocument;
    class SwatchesTab;
    class TimelineView;
    class TimelineController;
    class TimelinePanel;
    class PreviewPanel;
    class SideViewPanel;
    class EffectsPanel;
    class XsheetPanel;
    class AnimLayersPanel;
    class AnimLayersCard;
    class AnimLayersController;
    class Panel;
    class ToolOptionsCard;
    class ToolOptionsPanel;
    class TransformPanel;
    class WorkspaceModel;
    struct Settings;

    // The controller of the pen-and-keyboard workspace (Resources/workspace.newui: a thin top bar, the canvas, the hint bar). Tap Space
    // (or right-click / the pen's barrel button) opens the ring menu at the pointer; hold Space and release without using it also
    // opens it. A slot is picked by a tap, a flick, or its key. Ring slots only name commands; none does anything yet except moving
    // between rings and switching the theme.
    // @reflect ignore=true
    class WorkspaceController : public newui::FrameController {
    public:
        // `settings` is what the session keeps (theme, window, docks, ...); it is written to `settingsPath` after each change, and not at all
        // when the path is empty. The Frame has no native window yet, so the constructor builds only the SettingsController (restoreWindow
        // comes before the window); the views are found, the overlays and the tool window built and the blank state shown in
        // frameDidLoad(), when the window is created (Frame::onCreated).
        WorkspaceController(newui::Frame& frame, Settings& settings, const std::string& settingsPath = std::string());
        ~WorkspaceController() override;
        WorkspaceController(const WorkspaceController&) = delete;
        WorkspaceController& operator=(const WorkspaceController&) = delete;

        // A yes / no question the workspace asks the user (the title and the question; the answer, filled with false). Asked first: a
        // listener that handles it answers instead of the message box (tests do).
        newui::Delegate<WorkspaceController, const std::string&, const std::string&, bool&> onConfirm;
        bool confirm(const std::string& title, const std::string& question);

        // Chooses the colour set from the tokens in theme.h; call it before the window is built. setDarkTheme switches a window that is up.
        static void applyTheme(bool dark) { SettingsController::applyTheme(dark); }
        void setDarkTheme(bool dark) {
            if (settingsController_) {
                settingsController_->setDarkTheme(dark);
            }
        }

        Settings& settings() { return settings_; }
        void setSettingsPath(const std::string& path) {
            if (settingsController_) {
                settingsController_->setPath(path);
            }
        }
        // The Python console the right dock's Python panel runs scripts in; call before the window is created. Without one there is no Python panel.
        // Gives the console the run loop to reach the main thread through, so scripts run in the background.
        void setScriptConsole(ScriptConsole* console) {
            scriptConsole_ = console;   // what the ScriptingController is given once it is built
            if (scripting_) {
                scripting_->setConsole(console);
            }
        }

        // What follows up to exitCode() forwards to the ScriptingController, which says what each one does. `curvy --run fix.py
        // --exit-after-run -- a.curvy` is a batch command; exitCode() is its result (see ScriptingController::runFile).
        void runScriptFile(const std::string& path, std::vector<std::string> arguments, bool exitWhenDone) {
            if (scripting_) {
                scripting_->runFile(path, std::move(arguments), exitWhenDone);
            }
        }
        void runStartupScripts() {
            if (scripting_) {
                scripting_->runStartupScripts();
            }
        }
        std::filesystem::path startupScriptsFolder() const { return scripting_ ? scripting_->startupScriptsFolder() : std::filesystem::path(); }
        // Kept here: it is read when the window is gone.
        int exitCode() const { return exitCode_; }
        // What follows forwards to the SettingsController and the DocumentsController, which say what each one does. All of it does nothing
        // once they are gone with the window, and the document calls also before the window is loaded.
        void saveSettings() const {
            if (settingsController_) {
                settingsController_->save();
            }
        }
        // Call before the window is created. The window is saved when it closes.
        void restoreWindow() {
            if (settingsController_) {
                settingsController_->restoreWindow();
            }
        }
        void saveWindow() {
            if (settingsController_) {
                settingsController_->saveWindow();
            }
        }
        bool settingsDialog() { return settingsController_ && commands_ && settingsController_->runDialog(*commands_, *model_, rings_, scrubs_); }

        void newDocument(const std::string& name, float width, float height) {
            if (documentsController_) {
                documentsController_->newDocument(name, width, height);
            }
        }
        bool newDocumentDialog() { return documentsController_ && documentsController_->newDocumentDialog(); }
        bool documentSetup() { return documentsController_ && documentsController_->documentSetup(); }
        void openFile(const std::string& path = std::string()) {
            if (documentsController_) {
                documentsController_->openFile(path);
            }
        }
        void saveFile(const std::string& path = std::string()) {
            if (documentsController_) {
                documentsController_->saveFile(path);
            }
        }
        bool confirmDiscard() { return !documentsController_ || documentsController_->confirmDiscard(); }
        void showTitle() {
            if (documentsController_) {
                documentsController_->showTitle();
            }
        }
        newui::DocumentController& documents() { return *documents_; }
        void offerObjectRepair() {
            if (documentsController_) {
                documentsController_->offerObjectRepair();
            }
        }
        bool busy() const { return documentsController_ && documentsController_->busy(); }
        // The background tasks and the message log; valid from frameDidLoad until the root view is freed.
        ActivityController& activity() { return *activity_; }
        ActivityPanel& activityPanel() { return *activityPanel_; }
        // Shows the right dock and the Activity panel, expanded: the hint bar's badge (panels.activity does it from the menus).
        void showActivityPanel();
        // The timeline's panels in the right dock (stage 6). The Preview panel also opens while the timeline's full view has the canvas area,
        // and goes back to how it was afterwards. showDockPanel shows the dock and the panel, expanded and in view.
        // @reflect ignore=true
        PreviewPanel& previewPanel() { return *previewPanel_; }
        // @reflect ignore=true
        SideViewPanel& sideViewPanel() { return *sideViewPanel_; }
        EffectsPanel& effectsPanel() { return *effectsPanel_; }
        // @reflect ignore=true
        SymbolsPanel& symbolsPanel() { return *symbolsPanel_; }
        // @reflect ignore=true
        SymbolsController& symbols() { return *symbols_; }
        // @reflect ignore=true
        SymbolBar& symbolBar() { return *symbolBar_; }
        // @reflect ignore=true
        XsheetPanel& xsheetPanel() { return *xsheetPanel_; }
        // @reflect ignore=true
        AnimLayersPanel& animLayersPanel() { return *animLayersPanel_; }
        // @reflect ignore=true
        void showDockPanel(Panel* panel);

        // The node graph view over the canvas (the Graph button, Tab and the View ring's Graph slot toggle it).
        // What follows up to nodePanel() forwards to the GraphController and the LibraryController, which say what each one does.
        void showGraph(bool show) {
            if (graph_) {
                graph_->show(show);
            }
        }
        void toggleGraph() {
            if (graph_) {
                graph_->toggle();
            }
        }
        void showLibraryGraph() {
            if (library_) {
                library_->showGraph();
            }
        }
        void closeLibraryGraph() {
            if (library_) {
                library_->closeGraph();
            }
        }
        bool libraryGraphShown() const { return library_ && library_->graphShown(); }
        LibraryDocument* libraryDocument() { return library_ ? library_->document() : nullptr; }
        GeneratorPreviewStrip* previewStrip() { return library_ ? library_->previewStrip() : nullptr; }
        void libraryCommand(const std::string& what, const std::string& assetName = std::string()) {
            if (library_) {
                library_->run(what, assetName);
            }
        }
        void ensureLibrary() {
            if (library_) {
                library_->ensureDocument();
            }
        }
        void updateStrokesOfSelectedAsset() {
            if (library_) {
                library_->updateStrokesOfSelectedAsset();
            }
        }
        void editInputAsset(const std::string& type) {
            if (library_) {
                library_->editInputAsset(type);
            }
        }
        void showInputAssetInLibrary(const std::string& type) {
            if (library_) {
                library_->showInputAsset(type);
            }
        }
        bool graphShown() const { return graph_ && graph_->shown(); }
        // The data popup for the node selected in the graph view (what the property panel's button does).
        // @reflect ignore=true
        PointTable& pointTable() { return graph_->pointTable(); }
        // @reflect ignore=true
        NodePanel& nodePanel() { return *nodePanel_; }
        TransformPanel& transformPanel() { return *transformPanel_; }
        SelectPanel& selectPanel() { return *selectPanel_; }
        OutlinePanel& outlinePanel() { return *outlinePanel_; }
        ToolOptionsPanel& toolOptionsPanel() { return *toolOptionsPanel_; }
        bool optionsInPanel() const { return input_ && input_->optionsInPanel(); }
        AssetManagerPanel& assetPanel() { return *assetPanel_; }
        AssetManagerModel& assetModel() { return *assetModel_; }
        // What follows up to editAsset() forwards to the AssetsController, which says what each one does.
        AssetEvents* assetEvents() { return assets_ ? assets_->events() : nullptr; }   // null until there is a script console
        PythonNodeTrust* pythonNodeTrust() { return assets_ ? assets_->pythonNodeTrust() : nullptr; }   // likewise
        void flushInstalledEvents() {
            if (assets_) {
                assets_->flushInstalledEvents();
            }
        }
        std::filesystem::path userAssetsFolder() const { return assets_ ? assets_->userAssetsFolder() : std::filesystem::path(); }
        std::filesystem::path userInputAssetsFolder() const { return assets_ ? assets_->userInputAssetsFolder() : std::filesystem::path(); }
        void newAsset() {
            if (assets_) {
                assets_->newAsset();
            }
        }
        void editAsset() {
            if (assets_) {
                assets_->editAsset();
            }
        }
        SwatchesTab& swatchesTab() { return swatches_->tab(); }
        GraphCrumbs& graphCrumbs() { return graph_->crumbs(); }
        bool runGraphCommandFor(const std::string& command) { return graph_ && graph_->run(command); }
        void openPointTable() {
            if (graph_) {
                graph_->showPointTable();
            }
        }
        GraphView& graph() { return graph_->view(); }
        GraphController& graphController() { return *graph_; }
        // The playhead and its strip in the bottom dock (view.timeline; hidden until shown).
        TimelineController& timeline() { return *timeline_; }
        AnimLayersController& animLayers() { return *animLayers_; }

        SketchDocument& document() { return document_; }
        WorkspaceModel& workspace() { return *model_; }
        CanvasView& canvas() { return *canvas_; }
        RadialMenu& menu() { return rings_->menu(); }
        // The dock areas, the panel table and the panel menus; presentMenu there is how every menu of the window is shown.
        PanelsController& panels() { return *panels_; }
        DockLayout& panelLayout() { return panels_->layout(); }
        // The lines of the top bar's Edit, View, Panels and Scripts menus as they are now (the popup itself blocks, so tests read the lines
        // instead). Each line but a script file and the Path submenu runs a registered command.
        std::vector<PanelMenuEntry> editMenuEntries();
        std::vector<PanelMenuEntry> viewMenuEntries();
        std::vector<PanelMenuEntry> panelsMenuEntries();
        // DG-39: Draw (timeline hidden, Select tool in Local mode) or Animate (timeline shown, Object mode), kept in the settings. Changing
        // the mode by hand afterwards lasts until the workspace is chosen again.
        void setWorkspace(Settings::WorkspaceKind kind);
        std::vector<PanelMenuEntry> scriptsMenuEntries() { return scripting_ ? scripting_->menuEntries() : std::vector<PanelMenuEntry>(); }
        std::vector<PanelMenuEntry> rulerMenuEntries() { return rings_ ? rings_->rulerMenuEntries() : std::vector<PanelMenuEntry>(); }
        std::filesystem::path userScriptsFolder() const { return scripting_ ? scripting_->userScriptsFolder() : std::filesystem::path(); }
        PanelDock& rightDock() { return panels_->rightDock(); }
        DocumentPanel& documentPanel() { return *documentPanel_; }
        // The logo's card (app.about) and the figures it shows, gathered now.
        AboutCard& aboutCard() { return *aboutCard_; }
        // The colour button (null when the top bar has no placeholder for it) and its card.
        ColorController& colorController() { return *color_; }
        FillStrokeCard& colorCard() { return *colorCard_; }
        FontCard& fontCard() { return *fontCard_; }
        SystemStats aboutStats();
        // The current tool button's drop-down (docs/shell-plan.md S2): the tools used most (Settings::toolUsage), at least kToolMenuLeast
        // (the built tools in the toolbox's order fill it up) and at most kToolMenuMost, then "All tools...", the palette opened on "tools".
        static constexpr std::size_t kToolMenuLeast = 5;
        static constexpr std::size_t kToolMenuMost = 8;
        std::vector<std::string> toolMenuTools();
        std::vector<PanelMenuEntry> toolMenuEntries();
        newui::ToolbarButton& toolButton() { return *toolButton_; }
        // The middle of the top bar (nullptr when workspace.newui has no place for it).
        TopBarMiddleController* topBarMiddle() { return topBarMiddle_; }
        // The recent documents in the middle (nullptr with the middle).
        RecentDocumentsController* recentDocuments() { return recentDocuments_; }
        // Autosave and recovery (DG-19).
        AutosaveController& autosave() { return *autosave_; }
        // The open document came back from an autosave and was not saved since (its title says "recovered").
        bool documentRecovered() const;
        // The left dock's tool buttons, and the hint bar line a button shows while the pointer is on it.
        Toolbox& toolbox() { return *toolbox_; }
        std::string toolboxHint(const std::string& command) const;

        // What follows forwards to the CanvasInputController and the RingsController, which say what each one does.
        bool pressed(const newui::PenState& pen, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            return input_ && input_->pressed(pen, pt, buttons, keys);
        }
        bool doubleClicked(const newui::PenState& pen, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            return input_ && input_->doubleClicked(pen, pt, buttons, keys);
        }

        void openRing(bool byPress) {
            if (rings_) {
                rings_->openRing(byPress);
            }
        }
        void ensureDockShown(DockSide side);
        bool recentColorKey(std::uint32_t vk, bool shift) { return graph_ && graph_->recentColorKey(vk, shift); }
        CanvasInputController& canvasInput() { return *input_; }
        bool selectAt(const newui::Point& pt, bool additive) { return input_->selectTool().selectAt(pt, additive); }
        const Marquee& marquee() const { return input_->selectTool().marquee(); }
        void cycleSelectRegion() { input_->selectTool().cycleRegion(); }
        const std::vector<std::string>& marqueeHits() const { return input_->selectTool().marqueeHits(); }
        ToolRegistry& tools() { return input_->tools(); }
        ToolOptionsCard& optionsCard() { return input_->optionsCard(); }
        PerspectivePicker& perspectivePicker() { return input_->perspectivePicker(); }
        bool showToolOptions(const std::string& toolId, const newui::Point& at) { return input_ && input_->showToolOptions(toolId, at); }
        void syncOptionsCard() {
            if (input_) {
                input_->syncOptionsCard();
            }
        }
        void runCommand(const std::string& command) { commands_->run(command); }
        // True when the command is registered; the rings show every other slot dimmed and ignore it. A command gets built by registering it
        // in WorkspaceController::registerCommands (the one place that says what works).
        bool commandWired(const std::string& command) const {
            const CommandRegistry::Entry* entry = commands().find(command);
            return entry != nullptr && !entry->planned;
        }
        const CommandRegistry& commands() const { return commands_->registry(); }
        CommandsController& commandsController() { return *commands_; }

        // One step back or forward in the document's history (Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z); the graph panel is shown again so it follows.
        // False when there was nothing to do.
        bool undo() { return stepHistory(false); }
        bool redo() { return stepHistory(true); }

        newui::SyncReturn modelChanged(newui::Model& model) override;

    protected:
        void frameDidLoad() override;
        void frameShouldClose(bool& canClose) override;

    private:
        // The blank state: no document, the canvas focused.
        void start();
        bool filterKey(std::uint32_t keyMask, std::uint32_t vkCode);
        bool stepHistory(bool forward);
        newui::SyncReturn handleKeyUp(newui::View& sender, std::uint32_t keyMask, int keyChar, int repeatCount, std::uint32_t vkCode);

        // Every panel and the timeline bar; after the graph view, whose selection two of them use, and before the feature controllers.
        void makePanels();
        void forgetRootOwned();
        void createGraphController(newui::SubView& overlay);
        // Before the documents controller, so it is freed after it.
        void createAssetsController();
        // After the documents and assets controllers; gives the console to what runs scripts.
        void createScriptingController();
        // Builds the CanvasInputController, the RingsController and the ScrubsController and connects what other features do with what they say.
        void createInputControllers();
        // After the documents controller, which the library controller listens to.
        void createLibraryController();
        // The keyboard goes to the graph while it is shown, else to the canvas.
        void focusSurface();
        // Builds the DocumentsController and connects what other features do when the document changes.
        void createDocumentsController();
        // What the other features do when the settings change.
        void followSettings();
        // Drops the oldest undo steps beyond Settings::undoMemoryMegabytes, on the next turn of the run loop.
        void trimUndoSoon();
        bool undoTrimPosted_ = false;
        // The rows of the panel table, then the dock with the panels in it, and what needs them docked.
        void createPanels();
        void addPanelSpecs();
        // A panel owned by the root view, which frees it before its views go.
        template <typename T, typename... A>
        T* makePanel(A&&... args) {
            return frame_.rootView().createOwned<T>(std::forward<A>(args)...);
        }
        // Subscribes to a delegate of something the root view owns (or of the document); this controller outlives both, so nothing is
        // removed. The handler returns nothing.
        template <typename DelegateT, typename Handler>
        void listen(DelegateT& delegate, Handler handler) {
            delegate.add([handler = std::move(handler)](auto&&, auto&&... args) mutable {
                handler(std::forward<decltype(args)>(args)...);
                return newui::SyncReturn::Handled;
            });
        }
        void followTime();   // the side panels show the values at the document's new time
        // A refused edit: a hint, and a warning in the message log unless it is the one logged last since the last edit (a drag the
        // animation layers keep refusing logs it once).
        void reportRefusal(const std::string& source, const std::string& message);
        std::string lastRefusal_;
        bool hintRefusedShown_ = false;   // the hint line is in the refusal colour
        void placeTraceImage();
        void traceImageToImage();

        void bindViews();
        // The logo and the View and Panels buttons (the Scripts button is the ScriptingController's).
        void bindTopBar();
        void showTopBarMenu(newui::View& button, const std::vector<PanelMenuEntry>& entries);
        // The toolbox in the left dock, which is made exactly as wide as it.
        void bindToolbox();
        // In the hint bar, when the selected text's font is not installed.
        void sayMissingFont();
        // Lights the toolbox's buttons whose command is registered and not only planned; again whenever the registry changes.
        void showToolsBuilt();
        // The current tool's icon and name on the top bar's tool button, which is sized to the name.
        void showCurrentTool();
        // The command palette, with `search` already typed; runs the command chosen, or selects the layer, group or shape chosen.
        void openPalette(const std::string& search);
        void toggleAbout();
        // The top bar's colour button, its card and the ColorController; before the commands, as it registers card.color and others.
        void createColorController();
        // The middle of the top bar and its TopBarMiddleController; before the commands, as it registers topBar.middle.*.
        void createTopBarMiddle();
        void focusCanvas();
        void paintTop(BLContext& ctx) const;

        newui::Frame& frame_;
        Settings& settings_;
        FormatRegistry formats_;   // the file formats Open, Export and the scripts reach (docs/io-plan.md IO-2)
        // What the root view owns, the feature controllers and the panels, is null before frameDidLoad() and again once the root view
        // starts freeing it (forgetRootOwned). The order they are made in is in frameDidLoad().
        SettingsController* settingsController_ = nullptr;   // made by the constructor, as it is needed before the window exists
        const std::string& settingsPath() const { return settingsController_->path(); }
        newui::DocumentController* documents_ = nullptr;   // owned by this controller
        SketchDocument& document_;   // owned by documents_
        CanvasView* canvas_ = nullptr;
        GraphView* graphView_ = nullptr;   // in the graph overlay, kept for the selection it holds
        GraphController* graph_ = nullptr;
        // Owned by the root view and parented in the right dock or a floating frame (the timeline bar in the bottom dock).
        DocumentPanel* documentPanel_ = nullptr;
        NodePanel* nodePanel_ = nullptr;
        TransformPanel* transformPanel_ = nullptr;
        ToolOptionsPanel* toolOptionsPanel_ = nullptr;
        SelectPanel* selectPanel_ = nullptr;
        OutlinePanel* outlinePanel_ = nullptr;
        AssetManagerPanel* assetPanel_ = nullptr;
        AssetManagerModel* assetModel_ = nullptr;   // the Assets panel's
        PyConsolePanel* consolePanel_ = nullptr;    // the Python panels only with a script console
        ScriptEditorPanel* editorPanel_ = nullptr;
        TimelinePanel* timelinePanel_ = nullptr;
        TimelineView* timelineView_ = nullptr;
        ActivityPanel* activityPanel_ = nullptr;
        PreviewPanel* previewPanel_ = nullptr;
        SideViewPanel* sideViewPanel_ = nullptr;
        EffectsPanel* effectsPanel_ = nullptr;
        SymbolsPanel* symbolsPanel_ = nullptr;
        XsheetPanel* xsheetPanel_ = nullptr;
        AnimLayersPanel* animLayersPanel_ = nullptr;
        AnimLayersCard* animLayersCard_ = nullptr;   // owned by the canvas
        // How the Preview panel and the right dock were before the full view opened them.
        // @reflect ignore=true
        struct PreviewBefore {
            bool collapsed = true;
            bool hidden = false;
            bool dockCollapsed = false;
            float scroll = 0.0f;
        };
        std::optional<PreviewBefore> previewBefore_;
        // What the feature controllers refer to.
        std::optional<WorkspaceContext> context_;
        TimelineController* timeline_ = nullptr;
        AnimLayersController* animLayers_ = nullptr;
        LibraryController* library_ = nullptr;
        AssetsController* assets_ = nullptr;
        ScriptConsole* scriptConsole_ = nullptr;   // the application's, outlives the window
        ScriptingController* scripting_ = nullptr;
        SwatchesController* swatches_ = nullptr;
        CanvasInputController* input_ = nullptr;
        RingsController* rings_ = nullptr;
        ArtboardsController* artboards_ = nullptr;
        CamerasController* cameras_ = nullptr;
        EffectsController* effects_ = nullptr;
        TextController* texts_ = nullptr;
        PathController* paths_ = nullptr;
        FontsController* fonts_ = nullptr;
        MotionBlurController* motionBlur_ = nullptr;
        ImagesController* images_ = nullptr;
        SymbolsController* symbols_ = nullptr;
        SymbolBar* symbolBar_ = nullptr;   // owned by the canvas
        ScrubsController* scrubs_ = nullptr;
        TopBarMiddleController* topBarMiddle_ = nullptr;
        RecentDocumentsController* recentDocuments_ = nullptr;
        AutosaveController* autosave_ = nullptr;
        PanelsController* panels_ = nullptr;   // built before context_, which refers to its layout
        ActivityController* activity_ = nullptr;   // built before context_, which refers to its log and tasks
        newui::Label* hintTool_ = nullptr;
        newui::Label* hintKeys_ = nullptr;
        newui::Label* hintInfo_ = nullptr;
        newui::Label* documentName_ = nullptr;
        newui::Label* documentUnsaved_ = nullptr;   // the amber dot after the name
        AboutCard* aboutCard_ = nullptr;   // owned by the canvas
        FillStrokeCard* colorCard_ = nullptr;   // owned by the canvas
        FontCard* fontCard_ = nullptr;          // owned by the canvas
        ColorController* color_ = nullptr;
        Toolbox* toolbox_ = nullptr;       // owned by the left dock's body
        newui::ToolbarButton* toolButton_ = nullptr;   // the top bar's current tool button
        std::string missingFontShown_;     // the hint sayMissingFont() put in the hint bar
        std::string toolboxHintShown_;     // the hint a toolbox button put in the hint bar, taken away when the pointer leaves it
        WorkspaceModel* model_ = nullptr;   // owned by the Controller base (setModel)
        newui::Connections connections_;

        DocumentsController* documentsController_ = nullptr;
        newui::RunLoop* loop_ = nullptr;
        int exitCode_ = 0;

        // Shows the right dock and the Select by panel (the ring's "By..." slot).
        void showSelectPanel();
        void registerCommands();
        // view.fitPage, view.fitAll, view.nextArtboard, view.previousArtboard.
        void registerFitCommands();
        // Makes the artboard `step` places on in page order the active one (past the end it starts over) and fits it in the canvas.
        void stepArtboard(int step);
        // The param.* reference commands: 0 copy, 1 paste, 2 paste absolute, on the number field used last (Node or Transform panel).
        void useReference(int what);
        bool referenceInTransform_ = false;   // a Transform panel field had the keyboard after the Node panel's
        // panels.<id> for each row of the panel table, and panels.resetLayout.
        void registerPanelCommands();
        // DG-39: workspace.draw, workspace.animate (the View menu's first lines).
        void registerWorkspaceCommands();
        CommandsController* commands_ = nullptr;   // built before context_, which refers to its registry
    };

}
