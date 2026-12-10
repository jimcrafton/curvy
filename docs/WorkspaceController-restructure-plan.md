# WorkspaceController restructure plan

Status: plan, 2026-11-27 (revised the same day for the newui ownership model, then for the commit rule and the current test steps), against curvy `v2` at commit `3c2d8a9`. Written as a working brief for Claude. **The owner makes all commits: Claude never commits or pushes.**

**2026-12-09:** `newui::Callback`, named throughout this plan, was removed by `cleanup-plan.md` step 9; each one is now a plain
`Delegate`, or a query `Delegate` (the result a reference last parameter, called with `syncCallFirst`) when it returns a value.

**Depends on `newui-component-ownership-plan.md`.** The lifetime machinery (component owners, freeing order, `ComponentRef`, safe `Connections`, `ScopedConnection`, `Callback<R(Args...)>`, `release()`) is built in **newui, not curvy**. This plan only uses it. Do not add lifetime helpers to curvy; if something is missing, it goes into the newui plan. Background: `code-review-pass1.md` (measurements) and `code-review-pass2.md` (seam 1); neither is in `docs/` yet. Nothing here has been built or run yet; every file, function and line number below was read from the code at that commit and must be re-checked before editing, because the code moves.

---

## 1. Goal

Turn `WorkspaceController` from one class that does everything into a thin **composition root** that builds a set of **feature controllers** and routes top-level events to them, so that:

1. A new feature (the timeline first) is added as its own controller without touching most of `workspacecontroller.cpp`.
2. Window teardown cannot call into a destroyed object, by construction rather than by a hand-written list in the destructor.
3. Each feature can be read, changed and tested on its own.

**Done means:** `workspacecontroller.cpp` is under about 800 lines, the destructor does not reset callbacks by hand, no member relies on declaration order for correct teardown except the few documented in one place, and the full test suite (unit tests and GUI suite, section 7) passes after every stage.

## 2. Non-goals

- No change to behaviour, commands, key bindings, settings file format, `.newui` layouts or the saved document format.
- No lifetime or delegate machinery in curvy: that is newui's job (`newui-component-ownership-plan.md`). No jitnodes changes. If a stage needs something newui does not have yet, stop and add it to the newui plan.
- No redesign of panels themselves (`NodePanel`, `AssetManagerPanel`, ...) beyond how they are wired.
- Not a rewrite in one go. Every stage is a separate, shippable change.

## 3. The current state (what Claude will find)

### 3.1 Size and shape

- `src/ui/workspace/workspacecontroller.cpp`: 3,659 lines, 140 member functions. `include/curvy/ui/workspace/workspacecontroller.h`: 464 lines, about 116 data members; transitively includes 94 curvy headers.
- Included only by `src/app/main.cpp`, `src/ui/workspace/workspacecontroller.cpp` and `tests/testsupport.h`.
- Startup: the constructor stores references; the real build happens in `frameDidLoad()` (about line 527): find views, set the model, document delegates and handlers, `buildGraphOverlay`, radial menu, `registerCommands`, `registerActions`, `DockController`, `buildRightDock`, `bindViews`, `makeTools`, `start`. **This order matters** (for example, commands must exist before actions and the ring menu's `isEnabled`).

### 3.2 Responsibilities mixed in the class

| Feature | Representative members | Approx. lines |
|---|---|---|
| Theme, settings, window state | `applyTheme` (static), `applySettings`, `settingsDialog`, `saveSettings`, `restoreWindow`, `saveWindow` | 150 |
| Scripting | `setScriptConsole`, `runScriptFile`, `scriptStatusText`, `start/stopScriptStatus`, `finishCommandLineRun`, `flushCommandLineOutput`, `runStartupScripts`, `runNextStartupScript`, `scriptsMenuEntries`, `runMenuScript`, `addScriptCommand`, `removeScriptCommand`, `wirePythonNodeTrust` | 400 |
| Right dock and panels | `buildRightDock` (285 lines), `applyPanelSettings`, `capturePanelSettings`, `showPanelsMenu`, `panelsMenuEntries`, `showPanelMenu`, `ensureDockShown`, `toggleDock` | 400 |
| Swatches and palettes | `wireSwatchActions` (2 overloads), `applySwatchToSelection`, `importPalette`, `paletteFromImage`, `selectColorUsers`, `recentColorKey` | 130 |
| Graph overlay and library graph | `buildGraphOverlay` (121), `layoutGraphOverlay`, `filterGraphKey`, `handleGraph*`, `runGraphCommand`, `showGraph`, `toggleGraph`, `showLibraryGraph`, `closeLibraryGraph`, `libraryCommand`, `refreshLibraryPublishState`, `refreshPreviewStrip`, `showPointTable` | 500 |
| Documents, files, background tasks | `openFile`, `saveFile`, `offerObjectRepair`, `newDocument`, `startDocument`, `newDocumentDialog`, `documentSetup`, `showDocument`, `captureView`, `applyView`, `runTask`, `tickTask`, `finishTask`, `frameShouldClose`, `confirmDiscard`, `showTitle` | 300 |
| Commands, actions, key map | `registerCommands` (213), `registerPlannedCommands`, `runCommand`, `registerActions`, `makeCommandAction`, `actionFor`, `shortcutFor`, `applyKeyMap`, `saveKeyMap`, `activeContexts`, `filterKey`, `handleKeyUp`, `stepHistory` | 450 |
| Rings and menus | `openRing`, `showRing`, `ringPoint`, `handleRingCommand`, `nodeRing`, `rulerMenuEntries`, `showRulerMenu` | 120 |
| Canvas input and tools | `pressedOnCanvas`, `pressed`, `filterPress`, `doubleClicked`, `toolEvent`, `makeTools`, `showToolOptions`, `syncOptionsCard`, `showChosenSizeCard`, `syncToolOptionsPanel`, `handleMouseMove`, `handleMouseUp`, `runGuideCommand`; pan / zoom / space state | 350 |
| Assets | `createAssetPanel` (91), `addAssetInstance`, `wireAssetEvents`, `flushInstalledEvents`, `fireLoadedEvents`, `updateAssetInstances`, `unlockSelectedInstance`, `replaceSubnetWithInstance`, `newAsset`, `editAsset`, `openAssetProperties`, `reportMigrationProblems`, `migrationNotes`, `editInputAsset`, `showInputAssetInLibrary`, `updateStrokesOfSelectedAsset` | 550 |

### 3.3 The lifetime problem (the real reason to do this)

- **Panels call back through plain `std::function` fields** that capture `this`. Examples: `NodePanel::onDestroyed / onCommand / onEdited / onRefused / onCodeToggled / onCheckPython / onPythonCodeCommitted / onPythonCodeAllowed`; `AssetManagerPanel::onNewRequested / onEditRequested / onSaveToLibraryRequested / onLoadFileRequested / onLoadFolderRequested / onMessage / presentMenu`; `DocumentPanel::layoutSwatches / swatchesShown / swatchesContentHeight`; the document's `afterEdit / beforeRemove / afterRemove / onTimeMoved`.
- **The destructor (about line 1583, 65 lines) resets about 30 of these by hand**, checks which panels are still alive (`if (nodePanel_ != nullptr)`), aborts the script console, cancels the background task and the timer. Missing one is a crash at window close (`design.md` records one: an unguarded handler crashed `--check-workspace` at exit).
- **Panels are owned by the dock's view tree**, not by the controller. They can be destroyed before the controller (the window tears down its views) or after. Each raw pointer member (`nodePanel_`, `transformPanel_`, `selectPanel_`, `toolOptionsPanel_`, `assetPanel_`, `pyConsolePanel_`, `scriptEditorPanel_`, `documentPanel_`) is cleared through that panel's `onDestroyed`.
- **Teardown order is encoded in member declaration order with comments** ("declared before `swatchesTab_`: that is gone first, then the frames and their panels"; "declared after the document: gone before it").
- **Mechanisms that already exist and are the right building blocks:**
  - newui `Delegate` + `Connection` + `Connections` (`newui/include/newui/delegate.h`). `Connections` removes everything it added when destroyed, newest first, **provided the delegates still exist**: an observer must die before the subjects it observes.
  - Lifetime tokens: documents are `newui::Component`s, so use `newui::ComponentRef` or the inherited `lifetime()` (curvy's own
    `GraphDocument::lifetime()` was removed on 2026-11-28); `jitnodes::Network::lifetime()` returns a `std::weak_ptr<void>`; `WorkspaceController::alive_` is a `shared_ptr<bool>` checked by posts from worker threads.

### 3.4 Tests depend on the controller's public API

`tests/testsupport.h` builds a real `WorkspaceController` and about 31 test files call it through `window()`. Most used: `document()` (343 calls), `graph()` (97), `nodePanel()` (94), `runCommand()` (91), `tools()` (67), `menu()` (53), `newDocument()` (48), `pressed()` (42), `docks()` (41), `documentPanel()` (30), `libraryDocument()`, `toggleGraph()`, `canvas()`, `optionsCard()`, `floatingPanels()`, `showToolOptions()`, `assetEvents()`, `workspace()`, `pointTable()`, `commands()`, ... The GUI suite (`tests/gui/*.py`) drives the running app by view names.

**Rule: keep these accessors on `WorkspaceController` as forwarding functions for the whole restructure.** Tests are the safety net; do not rewrite them while moving code. Trimming the facade is a separate, last stage.

## 4. Target design

### 4.1 Shape

```
WorkspaceController            composition root: owns controllers, startup order, top-level event routing, facade for tests
 ├─ WorkspaceContext           references every controller needs (no ownership)
 ├─ SettingsController         theme, settings dialog, window placement
 ├─ CommandsController         CommandRegistry, actions, key map, key routing, history stepping
 ├─ DocumentsController        new/open/save/setup, background task, title, close/discard
 ├─ PanelsController           panel table, right dock, floating panels, panel menus, panel settings
 ├─ CanvasInputController      press/move/up routing, pan/zoom/space, tools, tool options, guides
 ├─ RingsController            radial menu, rings, ruler menu
 ├─ GraphController            graph overlay, graph keys/mouse, graph commands, point table
 ├─ LibraryController          library document and graph, publish state, preview strip, input assets
 ├─ SwatchesController         swatch actions, palettes, palette from image
 ├─ AssetsController           asset panel, asset events, instances, properties, Python node trust
 ├─ ScriptingController        console, script runs and status, startup/menu scripts, script commands, command-line runs
 └─ TimelineController         NEW: playhead, transport, timeline panel (first controller built the new way)
```

The exact split may change once the code is read; the rule that matters is **one feature, one owner of its state, its wiring and its commands**. Merge two rows if they share most of their state; do not split a row just to make files smaller.

### 4.2 `WorkspaceContext`

A plain struct of references, built once in `frameDidLoad()` after the views exist, passed to every controller's constructor:

```cpp
struct WorkspaceContext {
    newui::Frame& frame;
    Settings& settings;
    SketchDocument& document;
    newui::DocumentController& documents;
    WorkspaceModel& model;          // status line, hints
    CanvasView& canvas;
    CommandRegistry& commands;
    DockLayout& panelLayout;
    newui::RunLoop& loop;
    std::weak_ptr<void> alive;      // the window's liveness, for posts from other threads
};
```

- No ownership, no behaviour. If a controller needs another controller, pass that controller explicitly in its constructor (a dependency you can see), never by putting controllers into the context.
- Avoid a "service locator": the context must stay small. If it grows past about 12 members, something belongs in a controller instead.

### 4.3 Feature controller contract

Not necessarily a base class; a convention every controller follows:

```cpp
class AssetsController : public newui::Controller {   // a heap Component, owned by the root view
public:
    AssetsController(WorkspaceContext& context, PanelsController& panels, ScriptingController& scripting);
    void beforeDestruction() override;      // stop timers, cancel work; no callback resets (see 4.4)

    void registerCommands(CommandRegistry& commands);   // all of this feature's commands
    void createPanels(PanelsController& panels);         // its rows of the panel table, if any
    void start();                                        // work that needs the whole window built

    // queries the facade and tests need
    AssetManagerPanel* panel() const;       // from a newui::ComponentRef, null once the panel is freed
    AssetEvents* events() const;

private:
    WorkspaceContext& context_;
    // ... the feature's own state, moved out of WorkspaceController
};
```

- **State moves with its feature.** The data members in section 3.2 belong to exactly one controller. A member used by two controllers stays with the one that changes it; the other asks through a method.
- **Commands are registered by the feature that runs them.** The helper lambdas at the top of `registerCommands` (`tool`, `options`, `graph`, `guide`) move with their feature. `CommandsController` owns the registry, actions, key map and planned commands; it does not know what the commands do.
- **No controller includes `workspacecontroller.h`.**

### 4.4 The lifetime rule (the most important part)

All of this uses newui's ownership model; nothing here is implemented in curvy.

1. **Controllers are heap components owned by the root view.** In `frameDidLoad()`, each feature controller is made with `frame().rootView().createOwned<FeatureController>(context, ...)`. newui frees root-owned components **before** it tears down the view tree, in reverse creation order, so a controller never outlives the views it observes and never observes freed views at close. Feature controllers are never `delete`d, never in a `unique_ptr`, never on the stack.
2. **Panels are owned components too.** A panel is owned by the root view and only *parented* in the dock or a floating frame. Moving it between the dock and a floating frame (`FloatingPanels`) changes its parent, never its owner, so nothing is deleted by the move.
3. **Subscriptions go through component-owned connections.** A controller connects to delegates with its own `connections()` (newui) or a `newui::ScopedConnection` member. They disconnect automatically when the controller is freed, and newui's connections are safe whichever side goes first.
4. **Panel callbacks become delegates.** The plain `std::function` callback fields on curvy panels and the document (`onDestroyed`, `onCommand`, `onEdited`, `onRefused`, `onCodeToggled`, `onNewRequested`, `onMessage`, `afterEdit`, `beforeRemove`, `afterRemove`, `onTimeMoved`, ...) are converted to `newui::Delegate`s. Callbacks that return a value (`onCheckPython`, `presentMenu`, `layoutSwatches`, `swatchesShown`, `swatchesContentHeight`, ...) become `newui::Callback<R(Args...)>`, set with the controller as owner, so they report "unset" once it is freed.
5. **Pointers to panels are `newui::ComponentRef<T>`,** which become null when the panel is freed. The `onDestroyed` handlers that only null a pointer are deleted.
6. **Work, not unlinking, goes in `beforeDestruction()`:** `scriptConsole->abort()`, `task.cancel()` and `waitFor`, cancelling run-loop timers, unregistering actions, removing the `AssetLibrary::instance()` listener, `setPythonNodePolicy(nullptr)`. Callbacks posted from other threads keep checking a liveness token (the controller's newui `lifetime()`, replacing today's `alive_`). newui clears the controller's connections and expires its lifetime **before** `beforeDestruction()` runs, so work stopped there must finish synchronously (`abort`, `cancel` then `waitFor`) and cannot rely on a delegate, a `Callback` or a posted completion reaching the controller. Check each task's completion handler for work that must still happen at close.
7. **Freeing from inside an event** (a panel's own close button) uses `release()`, never `free()`.
8. **Order is no longer a member-declaration concern.** The only ordering left is creation order of the feature controllers in `frameDidLoad()` (freed in reverse). Write it down there, once.

**Acceptance for the rule:** after the last stage, `WorkspaceController::~WorkspaceController` is empty or close to it, no curvy code clears a callback by hand, and the teardown tests (section 7.2) pass under ASan or the debug heap.

### 4.5 Panels from a table

Replace the repeated seven-line `PanelInfo` blocks in `buildRightDock` with data:

```cpp
struct PanelSpec {
    std::string id, title;
    DockSide side = DockSide::Right;
    bool collapsed = false;
    std::function<Panel*()> create;     // made by the owning feature controller
};
```

`PanelsController` holds the `DockLayout`, the right dock, floating panels and the panel menu; each feature controller calls `panels.add(spec)` from `createPanels`. Panel ids, titles, defaults and order must not change (they are saved in settings and used by GUI tests): keep the same order as today by calling `createPanels` in that order.

## 5. Stages

Do them in order. Each stage is one change, ends with all tests green (section 7), updates `docs/design.md` with a short note and `docs/project-tracker.xlsx`, and then stops for the owner to review and commit before the next one starts. Do not mix a move with a behaviour change: if a bug is found while moving code, note it, finish the move, fix it in a separate change.

### Stage 0: safety net and measurements (no production code moves)

1. Build and run everything once, record the baseline: unit tests (`curvyTests`; `jitnodesTests` too, which is built from jitnodes, not by the curvy build) and the GUI suite (section 7.1). Note any test that is already failing or flaky, so it is not blamed on the restructure. As of 2026-11-27: `curvyTests` release 1234 pass, 1 skipped; `test_curvy_scriptsmenu.py` fails while `Resources/samples/scripts/brushCorners.py` is missing; `test_curvy_samples.py` `test_yes_repairs_it` failed twice (probably a read before the save finished, since fixed in the test, not reproduced).
2. Add **teardown tests** (section 7.2), which should pass today. They protect every later stage.
3. Add a test helper that counts lines of `workspacecontroller.cpp` or just record the number in `design.md`; it is the progress measure.

Acceptance: baseline recorded; teardown tests exist and pass.

**Done 2026-11-28 (awaiting the owner's commit).** Baseline and notes: `design.md`, "WorkspaceController restructure". `tests/test_workspace_teardown.cpp` covers cases 1 to 5 and, for case 6, closed panels and both close orders (`PanelDock` keeps raw pointers, so destroying a single panel under it is not a supported state). Case 7 comes with stage 2. All pass in release, debug and AddressSanitizer; no teardown bug was found.

### Stage 1: adopt newui ownership (after newui plan stages 1 to 5)

Prerequisite: newui's ownership plan stages 1 to 5 are merged and curvy's `3rdparty/newui` submodule points at them.

1. Convert curvy's panel callback fields to `newui::Delegate` (multicast, no return value) or `newui::Callback<R(Args...)>` (single listener with a return value). Start with the panels `WorkspaceController` wires: `NodePanel`, `TransformPanel`, `SelectPanel`, `ToolOptionsPanel`, `AssetManagerPanel`, `PyConsolePanel`, `ScriptEditorPanel`, `DocumentPanel`, and the document hooks `afterEdit`, `beforeRemove`, `afterRemove`, `onTimeMoved`. Update the current `WorkspaceController` code to subscribe through its `connections()`; behaviour unchanged.
2. Give curvy's panels owners when they are created (root view for now; their feature controllers later), and replace the raw panel pointers in `WorkspaceController` with `newui::ComponentRef<T>`. Delete the `onDestroyed` handlers that only nulled pointers and the matching lines in the destructor.
3. Add `WorkspaceContext` (header only).

Acceptance: teardown tests pass; the destructor has lost its callback resets for the converted panels; floating/docking panels still works (`test_curvy_dock.py`, `test_curvy_panels.py`, `test_paneldock.cpp`); no behaviour change.

**Done 2026-11-28 (awaiting the owner's commit).** GUI suite (release): 283 tests, 281 pass, 1 skipped (needs two screens), 1 fails on the known missing `brushCorners.py` sample, as before the change. Notes: `design.md`, "WorkspaceController restructure". Also: `GraphDocument::lifetime()` removed first (committed separately); `PanelDock` and `FloatingPanels` hold `ComponentRef`s, so freeing a single panel is now a supported state with a teardown test; all converted panel callbacks are subscribed with `WorkspaceController::listen`. All unit tests pass in release, debug and AddressSanitizer.

### Stage 2: `TimelineController` (new code, the template)

Build the timeline the new way before moving any old code, so the pattern is proven on code with no history. Coordinate with `animation-plan.md` phase 0/1.

1. Port `TimelineBar` from the `main` branch (`src/timelinebar.cpp`, `include/curvy/timelinebar.h`) onto v2's `GraphDocument::setTime`; it is the view. `TimelineController` owns it, the play timer, the frame range, and the commands (`view.timeline`, play, step, first/last).
2. Subscribe to `document.onTimeMoved` (a `newui::Delegate` since stage 1) through the controller's `connections()`. Before stage 1 it was a single `std::function` field already used for asset `onFrameChanged` events (about line 3425), so a second owner would have overwritten it.
3. Make a time change repaint (see `design-review.md` finding 1; that file is not in `docs/` yet, so get it, or re-establish the finding from the code, before this step).
4. `TimelineController` is created in `frameDidLoad()` with `rootView().createOwned<TimelineController>(...)`; `WorkspaceController` keeps a `newui::ComponentRef` to it and a forwarding accessor `timeline()`.

Acceptance: timeline shows with M, plays, steps, loops; asset `onFrameChanged` still fires (existing test in `tests/test_assetpanel.cpp`); teardown tests pass; `workspacecontroller.cpp` grew only by construction and accessor lines.

**Done 2026-11-28 (awaiting the owner's commit).** GUI suite (release): 287 tests, 285 pass, 1 skipped (needs two screens), 1 fails on the known missing `brushCorners.py` sample. Notes: `design.md`, "WorkspaceController restructure". The strip is in the bottom dock (owner's decision, per `ui-design.md`), so `DockController` is passed to the controller and is now built before it. `workspacecontroller.cpp` also grew by the controller's wiring and the destructor's `free()` of the controller (the context refers to what the workspace owns, so section 4.4 item 8 is not the whole ordering rule). `design-review.md` finding 1 was re-established from the code. Teardown case 7 is covered. `curvyTests` 1274 pass, 1 skipped in release, debug and AddressSanitizer; `tests/gui/test_curvy_timeline.py` is new.

### Stage 3: `CommandsController`

Move first because everything else registers commands into it.

1. Move `commands_`, `commandActions_`, `keyMap_`, `scriptCommandIds_` (or leave that with scripting, see stage 8), and the functions `registerActions`, `makeCommandAction`, `actionFor`, `shortcutFor`, `applyKeyMap`, `saveKeyMap`, `keyMapPath`, `activeContexts`, `registerPlannedCommands`, `runCommand`.
2. Keep `registerCommands()` in `WorkspaceController` for now, but have it call into `CommandsController::add` (same signature as `CommandRegistry::add`). Later stages move each block of it to its feature.
3. `filterKey` and `handleKeyUp` stay in `WorkspaceController` until stage 6, because they also route to tools and the graph.

Acceptance: all commands, shortcuts, ring entries and planned commands behave as before; `window().runCommand(...)` and `window().commands()` still work (forwarding).

**Done 2026-11-28 (awaiting the owner's commit).** Notes: `design.md`, "WorkspaceController restructure". `scriptCommandIds_` stayed with the script commands (stage 8), and `stepHistory` stayed in `WorkspaceController`. `tests/test_commandscontroller.cpp` is new.

### Stage 4: `PanelsController` and the panel table

1. Move `panelLayout_`, `rightDock_`, `floatingPanels_`, `dockWidthBeforeCode_`, `presentMenu`, and `buildRightDock`, `applyPanelSettings`, `capturePanelSettings`, `showPanelsMenu`, `panelsMenuEntries`, `showPanelMenu`, `ensureDockShown`, `toggleDock`. `DockController` (`docks_`) moves here too unless it is used mainly by canvas input; check.
2. Introduce `PanelSpec`. At first `WorkspaceController` still creates every panel, but through specs, in the same order. Later stages move each spec to its feature.
3. Panels stay owned by the root view (owner's decision 2026-11-28; this step first moved them to controllers); parenting stays with the dock / floating frames. The same holds for the panels later stages move to their feature controllers.

Acceptance: panel order, titles, collapsed defaults, floating state and saved panel settings unchanged (compare a settings file written before and after); GUI dock tests pass (`test_curvy_dock.py`, `test_curvy_panels.py`, `tests/test_dock.cpp`, `test_paneldock.cpp`, `test_docklayout.cpp`).

**Done 2026-11-28 (awaiting the owner's commit).** Notes: `design.md`, "WorkspaceController restructure". The saved state is compared by `tests/test_panelscontroller.cpp`, written against the code before the move. `PanelSpec` has a `connect` step besides `create`, so a panel is wired once it is in the dock, as before.
### Stage 5: `DocumentsController` and `SettingsController`

1. Documents: `documents_`, `task_`, `timer_`, `busy_`, `taskLabel_`, `taskPercent_`, `taskFinish_`, and `openFile`, `saveFile`, `offerObjectRepair`, `newDocument`, `startDocument`, `newDocumentDialog`, `documentSetup`, `showDocument`, `captureView`, `applyView`, `runTask`, `tickTask`, `finishTask`, `frameShouldClose`, `confirmDiscard`, `showTitle`, the unsaved-changes and save-path handlers from `frameDidLoad`. Its destructor cancels and waits for the task.
2. Settings: `settings_` reference, `settingsPath_`, `applyTheme` (keep it static, it is called before the window exists in `testsupport.h`), `applyContentBackground`, `setDarkTheme`, `applySettings`, `settingsDialog`, `saveSettings`, `restoreWindow`, `saveWindow`.
3. Their commands (`file.*`, `dialog.*`, page sizes) move from `registerCommands` into the controllers.

Acceptance: new/open/save/close/discard flows, autosave and recovery (if wired here), theme switching, window placement restore; `test_unsaved.cpp`, `test_curvy_native_file.py`, `test_workspace.cpp`.

**Done 2026-11-28 (awaiting the owner's commit).** Notes: `design.md`, "WorkspaceController restructure". `documents_` and the document stay in `WorkspaceController` (against step 1: the root view frees the controller while the workspace still uses the document). `SettingsController` is built in the `WorkspaceController` constructor, for `restoreWindow`. `view.toggleRulers` and `snap.toggle` stay for stage 6. Autosave and recovery are not wired here. The GUI suite has not been run.

### Stage 6: `CanvasInputController` and `RingsController`

1. Canvas input: `pointer_`, `pointerKnown_`, `panning_`, `zooming_`, `zoomFrom_`, `zoomStart_`, `spaceDown_`, `spaceUsed_`, `spaceStart_`, `tools_`, `selectTool_`, `optionsCard_`, `perspectivePicker_`, `guideDrag_`, and `pressedOnCanvas`, `pressed`, `filterPress`, `doubleClicked`, `toolEvent`, `makeTools`, `showToolOptions`, `optionsInPanel`, `syncOptionsCard`, `syncToolOptionsPanel`, `showChosenSizeCard`, `handleMouseMove`, `handleMouseUp`, `runGuideCommand`, `keyName`. Tool commands (the `tool` and `options` helpers) move with it.
2. Rings: `menu_`, `openRing`, `showRing`, `ringPoint`, `handleRingCommand`, `nodeRing`, `rulerMenuEntries`, `showRulerMenu`, the `kRings` loop in `registerCommands`.
3. **Event routing stays in `WorkspaceController`** but becomes a short dispatch: `filterKey` asks, in order, the controllers that may consume a key (graph when shown, canvas input, commands). Keep the current order exactly; write it down in a comment and test it (`test_curvy_keyboard.py`, `tests/test_keymap*`).

Acceptance: all tool, pen, snap, guide, marquee, perspective and ring tests pass (`test_curvy_peninput.py`, `test_curvy_snap.py`, `test_curvy_guides.py`, `test_curvy_marqueemany.py`, `test_curvy_perspective.py`, `test_canvasselect.cpp`, `test_freehand.cpp`, ...).

**Done 2026-11-28 (awaiting the owner's commit).** Notes: `design.md`, "WorkspaceController restructure". `keyName` went to
`RingsController` (against step 1). `view.fitPage`, the trace layer commands, `trace.placeImage` and `select.by` / `select.similar` stay
in the workspace. `tests/test_canvasinputcontroller.cpp` and `tests/test_ringscontroller.cpp` are new. GUI suite (release): 289 tests,
287 pass, 1 skipped, 1 fails on the missing `brushCorners.py` sample.

### Stage 7: `GraphController` and `LibraryController`

1. Graph: `graphView_`, `graphOverlay_`, `graphCrumbs_`, `pointFrame_`, `pointTable_`, `nodePanel_` wiring, and `buildGraphOverlay`, `layoutGraphOverlay`, `handleCanvasSized` (if only for the overlay), `filterGraphKey`, `handleGraphMouse*`, `runGraphCommand`, `runGraphCommandFor`, `showGraph`, `toggleGraph`, `focusGraph`, `showPointTable`, `bindViews` parts for the graph.
2. Library: `library_`, `libraryShown_`, `libraryBanner_`, `libraryUnpublished_`, `libraryPublish_`, `previewStrip_`, `lastStroke_`, `libraryChangedConnection_`, `librarySelectionConnection_`, and `ensureLibrary`, `showLibraryGraph`, `closeLibraryGraph`, `refreshLibraryPublishState`, `refreshPreviewStrip`, `libraryCommand`, `showLibraryBanner`, `editInputAsset`, `showInputAssetInLibrary`, `updateStrokesOfSelectedAsset`.
3. The `NodePanel` delegates and callbacks (`onCommand`, `onEdited`, `onRefused`, `onCodeToggled`, Python hooks) are connected by whichever controller owns the behaviour (graph for commands and edits; scripting for the Python ones), through that controller's `connections()` or as the owner of the `Callback`.

Acceptance: `test_graphview.cpp`, `test_graphedit.cpp`, `test_nodepanel.cpp`, `test_curvy_graphview.py`, `test_librarydocument.cpp`, input-asset and library tests.

**Done 2026-11-28 (awaiting the owner's commit).** Notes: `design.md`, "WorkspaceController restructure". The graph's key filter went
with the graph controller; the Node panel's Python hooks stay in the workspace until stage 8. `tests/test_graphcontroller.cpp` and
`tests/test_librarycontroller.cpp` are new.

### Stage 8: `AssetsController`, `ScriptingController`, `SwatchesController`

1. Assets (largest group): `assetModel_`, `assetPanel_`, `assetEvents_`, `pythonNodeTrust_` (or scripting; decide by who changes it), `deleteMark_`, `deleteErrors_`, `installedSeen_`, `libraryListener_`, `installFlushQueued_`, and the functions listed in section 3.2. The `AssetLibrary::instance()` listener is removed in its destructor. The `onTimeMoved` subscription for `onFrameChanged` moves here (it is a `Delegate` since stage 2).
2. Scripting: `scriptConsole_`, `pyConsolePanel_`, `scriptEditorPanel_`, `startupQueue_`, `startupRunning_`, `scriptTimer_`, `scriptStatusShown_`, `commandLineRun_`, `exitWhenScriptDone_`, `forcedClose_`, `exitCode_`, `commandLineTimer_`, `commandLinePrinted_`, `scriptStarted_`, `scriptCommands_`, `scriptCommandIds_`, and the functions in section 3.2. Its destructor aborts the console and clears its hooks (`setDocumentFileHook`, `setSnapOptions`), and calls `clearScriptCommandHost`.
3. Swatches: `swatchesTab_` and the swatch/palette functions. Mind the existing comment that `swatchesTab_` must go before the document and after the floating panels; express that as controller destruction order.

Acceptance: asset, Python and swatch tests (`test_assetpanel.cpp`, `test_assetmanager.cpp`, `test_pythonnode.cpp`, `test_scriptconsole.cpp`, `test_scriptmodule.cpp`, `test_pyconsolepanel.cpp`, `test_scripteditorpanel.cpp`, `test_swatchestab.cpp`, `test_swatchactions.cpp`, the `test_curvy_py*.py` and `test_curvy_assets.py` GUI tests); `curvy --run <script> --exit-after-run` command-line runs exit with the same codes (`test_curvy_cli.py`).

**Done 2026-11-28 (awaiting the owner's commit).** Notes: `design.md`, "WorkspaceController restructure". The assets own the events and
the Python node trust. `ScriptingController` is built with the others, not before the window: a console set earlier is only stored.
`placeTraceImage` stays in the workspace. The exit code stays in `WorkspaceController`.

### Stage 9: ownership that follows dependencies, then trim

Revised 2026-11-29. It replaces the earlier stage 9 and, where they differ, section 4.4 items 3 to 8 and the callback and lifetime rules in section 6.

**The rule (owner's).** An object may refer only to something that outlives it. Where the target can legitimately go first, the dying target tells the holder. A reference or callback that outlives its target is a design bug; curvy does not guard against it with `ComponentRef`, `lifetime()` or a hand-written free order.

#### The flaws today (read from the code, 2026-11-29)

1. **Two teardown orders.** Closing the window destroys root view, then workspace controller. `frame->free()` destroys workspace controller, then root view. (newui plan N1.)
2. **The document dies first.** `document_` belongs to the member `documents_`; under `frame->free()` it goes while root-owned panels still refer to it. Hence `releaseDocument()` on two panels in the destructor.
3. **The destructor frees eleven controllers by hand**, in an order that is not reverse creation: it frees the timeline before the documents controller, which holds `TimelineController&`.
4. **Panels are created after the controllers that use them** (`createPanels` runs last), so the root view frees panels first and controllers hold pointers to freed panels. `ComponentRef` hides it.
5. **Subscriptions on the wrong side.** The workspace controller `listen()`s to controllers that die before it. Some controllers use `+=` on views that outlive them.
6. **Queued work checks `alive = lifetime()`** instead of being cancelled.

#### Target order

Freed from the bottom up:

```
Frame
 └─ WorkspaceController      document, document controller, model, settings refs      freed last
RootView (its owned components, in creation order)
 ├─ SettingsController
 ├─ the panels
 ├─ PanelsController
 ├─ Graph, Commands, Assets, CanvasInput, Rings, Timeline, Documents, Library, Scripting, Swatches
 └─ then, once all of these are gone, the view tree
```

With newui N1 the workspace controller outlives the whole view tree, so **the document stays where it is**. (Moving it under the root view would not work: root-owned components go before the views, and `CanvasView` and `GraphView` hold pointers to it.)

Each sub-stage is one change: build, run all unit tests in release and debug, report, stop for the owner to commit.

#### 9a: newui N1, one teardown order

newui change and tests only (`newui-component-ownership-plan.md`, section 11). In curvy, no production change is needed to stay correct, because the new order is the one window close already takes.

- Run `curvyTests` in release and debug. `test_workspace_teardown.cpp` runs both `CloseOrder`s, which now mean the same thing; leave them until 9b.

Acceptance: newui tests pass with the new order tests; `curvyTests` passes.

**Done 2026-11-29 (awaiting the owner's commit).** `curvyTests` 1347 pass, 1 skipped, in release and debug, with no curvy source change.
The newui results are in its plan under N1. Not run: the GUI suite (last run before this change) and AddressSanitizer.

#### 9b: curvy teardown order

1. **Panels first.** Add a step in `frameDidLoad()`, after the views the panels need (`GraphView` and its selection model) and before the feature controllers, that creates every panel as a root-owned component: Document, Node, Transform, Select by, Tool options, Assets (the `AssetManagerModel` moves to the workspace or is made here), Python console and editor (only with a console), Timeline panel, and the timeline bar. `PanelSpec::create` returns the existing panel; ids, titles, defaults and dock order stay as they are. Creating the graph view may have to move out of the `GraphController` constructor.
2. Controllers take `T&` (or `T*` where it can be absent) for their panels; the `ComponentRef<...Panel>` members go.
3. **Creation order is the free order.** Write it once as a comment in `frameDidLoad()`. Check each constructor argument is created earlier. Keep Assets before Documents (a cancelled load calls the assets).
4. **Destructor:** delete the `releaseDocument()` calls and all eleven `free()` calls. `DocumentPanel::releaseDocument()` and `NodePanel::releaseDocument()` become part of their destructors.
5. **Controller references** in `workspacecontroller.h` become raw pointers. The forwarding accessors lose their null guards only where nothing calls them during teardown; a call made after the root view has gone is a bug to fix at the caller.
6. **Subscriptions.** Where the workspace listens to a root-owned controller, panel or view, use `add()`. Where a controller listens to a view or the document, it uses `connect()`. Audit every `+=`, `.add(` and `std::function` assignment in `src/*controller.cpp`, `dockcontroller.cpp`, `floatingpanels.cpp`, `swatchestab.cpp` and `swatchpalettecontroller.cpp`, and list each with publisher, subscriber, which dies first, and action.
7. **Non-component helpers** (`unique_ptr` members such as the point table, crumbs, swatches tab, options card, preview strip) die with their controller, before the views. Check each removes what it added to a view or the document.
8. **Containers.** `PanelDock` outlives its panels: it drops its entry when a panel being destroyed is removed from it (not when a panel is only moved to a floating frame).
9. **A single panel freed on its own** stops being a supported state (nothing in the app does it; only the error path in `PanelDock::addPanel`, before the panel is added). Delete the teardown test `afterPanelsWereFreedOnTheirOwn`. **Confirmed by the owner 2026-11-29.**
10. **The workspace controller freed on its own** stops being supported. Delete `thePanelsStopCallingAControllerThatIsGone`; reduce `CloseOrder` to the two real triggers (window destroyed, frame freed).
11. **Tool frames** (`pointFrame_`, `FloatingPanels`) stay `unique_ptr` for now (stage 10), but verify when Windows destroys them relative to their controller. **Done 2026-11-29:** both are owned tool frames now (see stage 10). Windows destroys them just before the main window. When the window goes first (`WindowDestroyed`), each frame frees itself on the next turn of the run loop, before its owner does, and the owner forgets it in `notification()`. When the frame is freed first (`FrameFreed`), they go with their owner.

**In progress 2026-11-29.** Done: items 1 to 5, 8, 9 and 10. One change from the diagram above: the `PanelsController` is made before the panels (its dock and floating windows must outlive them). The graph overlay is loaded by `GraphController::loadOverlay()` before the panels; `PanelSpec` holds the made panel; the dock is told (`freeNotification`) when a panel goes; `FloatingPanels` asks the dock. The workspace controller asks to be told when the root view goes and drops every pointer to what it owns then (`forgetRootOwned`); its destructor is empty and `listen()` uses `add()`. `DocumentPanel` and `NodePanel` let go of the document in their destructors. `CloseOrder` is now `FrameFreed` / `WindowDestroyed`. Tests removed as unsupported states (a single panel or feature controller freed while the window stays): `afterPanelsWereFreedOnTheirOwn`, `thePanelsStopCallingAControllerThatIsGone`, `aReleasedPanelNoLongerListensToTheDocument`, `aFreedControllerLeavesTheDocumentAndTheLibraryAlone`, `freeingItLetsGoOfTheDocument`, `theCardsMenusStopCallingAControllerThatIsGone`. New: `theRootViewFreesWhatItOwnsLastMadeFirstThenTheViewsThenTheController`, and `theEditorsFileComesBackWhenTheWindowOpens` (the GUI suite found that wiring the Python panels before the console was set crashed a start with a restored editor file; `ScriptingController` now takes the console in its constructor). Release `curvyTests` 1342 pass, 1 skipped; the same under AddressSanitizer with no reports. GUI suite: all files pass but `test_curvy_scriptsmenu.py` (the missing `brushCorners.py`, as before); `test_curvy_unsaved.py` timed out once on the native Open dialog and passed on a rerun. Still to do: item 6 (the subscription audit table), item 7, item 11 and the debug run. Noted for 9e: the timeline's commands hold a `ComponentRef` to it because the command registry outlives it.

**Items 6 and 7 done 2026-11-29.** Item 6, the subscription audit (`+=`, `.add(` and `std::function` hooks in `src/*controller.cpp`,
`dockcontroller.cpp`, `floatingpanels.cpp`, `swatchestab.cpp`, `swatchpalettecontroller.cpp`):

| Subscriber | Publisher | Dies first | Action |
|---|---|---|---|
| `WorkspaceController` | graph view, canvas, its selection model, dock buttons, the document | publisher (the workspace outlives the views and frees the document itself) | none |
| `CommandsController` | its own `Action`s; the hotkeys (`UIInputManager`'s `onWaitingForSecondKey` and `activeContexts`, registered actions; the run loop's until CQ-06) | actions: with it; `UIInputManager`: outlives it | none: its `connect`s end with it and `beforeDestruction()` unregisters the actions |
| `DockController` (member of `PanelsController`) | the four splitters | **subscriber** (root-owned components go before the views) | **fixed**: handlers kept in a `Connections`, removed as it goes |
| `FloatingPanels` | the panel frames it owns | publisher | none |
| `GraphController` | the data window it owns, its crumbs and point table | publisher | none |
| `LibraryController` | the library, the selection model | subscriber | none: stored connections disconnected in `beforeDestruction()` |
| `CanvasInputController`, `SwatchesController`, `PanelsController` | their own members (tools, picker, options card, guide drag, tab, layout) | with it | none |
| `SwatchPaletteController` (owned by the Node panel) | its swatch strip; the document | strip: first (a child view, deleted before the panel's destructor); document: outlives it | none: the document handler is removed in its destructor |
| `SwatchesTab` | its views, the document | **subscriber** | **fixed** (item 7) |

Item 7, the non-component helpers: `GraphCrumbs`, `PerspectivePicker`, `PointTable`, `SwatchesTab`, `ToolOptionsCard` with its
`ToolOptionsForm`, and `GeneratorPreviewStrip` subscribed with `+=` to views that outlive them (a field losing the focus, or a size
change, as the views go would have called a helper already gone). Each keeps its handlers in a `newui::Connections` declared last, so
they go first; the form also clears them when it rebuilds its rows. `AssetEvents`, `GuideDrag` and `PythonNodeTrust` hook nothing.
Tests: `GraphCrumbs.crumbsThatGoTakeTheirHandlersOffTheLinksTheyLeaveBehind`,
`SwatchesTabTest.aTabThatGoesTakesItsHandlersOffTheViewsItLeavesBehind`. Item 11 was done earlier; 9b is complete.

Tests: new teardown tests that record the free order (a test component created at each point, or `onFreeing` on each controller) and assert it; teardown cases under AddressSanitizer (**ask the owner before the run**; this change is the reason it is worth it); GUI suite (ask first).

Acceptance: destructor empty or a few lines; no `releaseDocument()` call; no curvy `ComponentRef` to a panel or controller; teardown tests pass under AddressSanitizer.

#### 9c: queued work and callbacks (after newui N2)

1. Replace every `alive = lifetime()` post with owner-cancelled work: `assetscontroller.cpp` (library listener, refused notice, delayed flush), `documentscontroller.cpp` (task completion, from the worker), `librarycontroller.cpp`, `scriptingcontroller.cpp` (two delayed runs, status and command-line timers, the console's main-thread poster), `timelinecontroller.cpp` (play timer), `canvasinputcontroller.cpp` (posted picker). Remove `WorkspaceContext::alive`.
2. The local `alive_` tokens in `dimensionoverlay.cpp` and `tracedimensiontool.cpp`: disconnect or cancel instead.
3. Check views and panels with timers cancel them as they go (`CodeEditorView`, `PanelDock`, `PyConsolePanel`, `ScriptEditorPanel`).

Acceptance: `Grep` finds no `lifetime()` or `weak_ptr` guard in curvy outside uses of jitnodes' own `Network::lifetime()`.

**Item 1 done 2026-11-29 (awaiting the owner's commit), with `Component::Ownership` and `lifetime()` removed from newui (owner's
decision; see section 11 of `newui-component-ownership-plan.md`).** Each post is queued under its controller (`loop.post(this, ...)`,
`postDelayed(this, ...)`), and `beforeDestruction()` stops the source first, then calls `context_.loop.cancelPosts(this)`: assets (library
listener removed, refused notice cleared), documents (waits for the job to end, no 30 s limit: the task's destructor joined anyway),
library (new `beforeDestruction()`), scripting. The timeline's play timer was already cancelled; its commands use `[this]` like the other
controllers (the command registry is freed after it, and no command runs during the teardown). `WorkspaceContext::alive` is gone. Not
done: items 2 and 3, and the picker / console-poster / status-timer cases, which never used `lifetime()`.

**Items 2 and 3 done 2026-11-29 (awaiting the owner's commit).** Item 2: `DimensionOverlay` and `TraceDimensionTool` (not components) keep
their text field's handlers in a `newui::Connections` (`fieldConnections_`), so they are removed as the owner goes. The field is a child of
the canvas and outlives both, because the tools go before the views. The `alive_` tokens are gone. (Since CQ-02, 2026-12-09, the field
is a `DimensionField` view that handles its own keys and raises `onCommit` / `onClosed`; the two owners subscribe with `ScopedConnection`s.) Item 3: `CodeEditorView`, `PanelDock`,
`PyConsolePanel` and `ScriptEditorPanel` queue their timers under themselves (`postDelayed(this, ...)`) and withdraw them in
`beforeDestruction()` with `cancelPosts(this)` on the loop they used. Their destructors are gone. `PyConsolePanel` aborts a running script
there first. `ScriptEditorPanel` writes a pending scratch copy there, while its editor is still whole: from the destructor it read the editor
after `View::destroy()` had already deleted it. All four are always child views, so `beforeDestruction()` runs for each, whether it is freed
or its parent is destroyed. New tests: `DimensionOverlayTest.theFieldOutlivesAnOverlayThatGoesWhileEditingAndNoLongerCallsIt`,
`TraceDimensionToolTest.theFieldOutlivesAToolThatGoesWhileEditingAndNoLongerCallsIt`,
`ScriptEditorPanelTest.aPanelFreedWhileItsScratchCopyWaitsForAPauseWritesItAsItGoes`. Acceptance holds: no `lifetime()`, `weak_ptr` or
`alive` guard in `src/` or `include/curvy/`.

#### 9d: remaining weak references

1. The remaining `ComponentRef`s: `SelectionModel::document_`, the script module's `document_`, any left from 9b. Each becomes a raw pointer or is told (rule 3). **The script module's lifetime guard protects Python handles that scripts keep after a document is gone; that is user code, not a design bug.** Keep a guard there, owned by the document, and update the scripting docs and `tests/test_scriptmodule.cpp`. **Confirmed by the owner 2026-11-29.**
2. Every `newui::Callback` set by a controller: confirm it is on something that dies first (then a plain `std::function` is correct) or cleared as the owner goes (newui N4).

Acceptance: curvy compiles with `componentref.h` removed from the include path (a local check, not committed).

**Done 2026-11-29 (awaiting the owner's commit); `componentref.h` is deleted.** `SelectionModel` listens to its document's `onFreeing()`.
The script module's guard is `ScriptDocumentRef` (`scriptmodule.h`), used by `DocumentGuard` and `ScriptTransaction`; documented in
`py-curvy-module.md`. `newui::Callback` now clears itself from its owner's `onFreeing()`, so item 2 holds for every controller. The
panel-dock test watches `onFreeing()`.

#### 9e: trim (the earlier stage 9)

1. `registerCommands` leaves `WorkspaceController`: each controller registers its own. `frameDidLoad` reads as a list: views, panels, controllers in order, `registerCommands`, `registerActions`, panel setup, `start`.
2. Remove includes from `workspacecontroller.h` that only the controllers need; forward-declare.
3. `docs/architecture.md` (or a v2 note): the controller map, the free order and the rule above.
4. Optional, separate change, only if the owner wants it: replace the test facade (`window().nodePanel()` etc.).
5. Update `CLAUDE.md`-referenced docs that describe `ComponentRef`.

Acceptance: section 1 "done means" holds.

**Done 2026-11-29.**
1. Already the case for every feature: documents, settings, rings, library, graph, canvas input, timeline and the commands controller
   register their own commands. What `registerCommands()` still defines itself are the workspace's own commands (undo / redo, text undo /
   redo, the trace layer, Select by, the dock toggles, the command palette, the renderer switch), which act on what the workspace holds
   (the document, the panels). They stay there: the registration order is what the command palette and the Keyboard page list, and a test
   pins it.
2. `workspacecontroller.h` includes only the headers its inline forwarders call into and declares the rest (panels, views, tools,
   dialogs); `workspacecontroller.cpp` and `tests/testsupport.h` include what they use.
3. `docs/architecture.md` section 8: the controller map, the free order and the rule.
4. Test facade kept (owner's decision, 2026-11-29): the accessors forward to the controllers and the tests use them as they are.
5. `design.md`'s stage notes that describe `ComponentRef` say where it went.

## 6. Rules for Claude while doing this

- **Move, do not rewrite.** Copy a function into its new class, change `this->member_` to the new owner, keep its body. Rename only when a name would now be wrong.
- **One controller per change.** Build, run the full suite, report, and stop for the owner to commit. Never commit or push.
- **Keep startup order identical** unless a test proves the new order is equivalent. When in doubt, log the order of construction calls before and after.
- **Keep every public accessor of `WorkspaceController` working** (forward to the controller) until stage 9.
- **No new globals or singletons.** The playhead and timeline state live on the document or `TimelineController`.
- **No new plain `std::function` callback fields.** Use `newui::Delegate` with component-owned connections, or `newui::Callback<R(Args...)>` with an owner. No lifetime helpers in curvy.
- **Controllers and panels are heap components with an owner;** never `delete`, `unique_ptr` or stack for them. Free from inside an event with `release()`.
- **When a moved function needs state from two controllers,** prefer passing the other controller in the constructor over adding to `WorkspaceContext`.
- **Ask before:** changing a delegate type in `GraphDocument`/`SketchDocument` beyond `onTimeMoved` and the three edit hooks; changing any saved setting or panel id; touching jitnodes. newui changes go through `newui-component-ownership-plan.md`, not this plan.
- Write the stage's note in `docs/design.md` (what moved, line count of `workspacecontroller.cpp` after).

## 7. Tests

### 7.1 Existing (must stay green after every stage)

- `curvyTests` (unit tests, about 1,200 cases), run directly, never through ctest. `jitnodesTests` only matters if jitnodes changes, which this plan does not allow without asking.
- GUI suite `tests/gui/test_curvy_*.py` (run it per stage, not only at the end; it is the only coverage of real input routing). Ask before running it: it takes over the mouse and keyboard. Run the files one at a time and read each file's `OK` / `FAILED` line, because a script exits with code 0 even when its tests fail.
- No check flags or test code in the app (`CLAUDE.md`): there is no `--check-*` step.
- If a test reached into a private detail that moved, change the test's access path, not its assertion.

### 7.2 New teardown tests (stage 0)

In `tests/test_workspace.cpp` (or a new `test_workspace_teardown.cpp`), each building a window through `testsupport.h` and destroying it:

1. Close immediately after startup.
2. Close with every panel shown and one floating (exercise `FloatingPanels`).
3. Close with the library graph open, the point table shown and the graph overlay visible.
4. Close while a background task (save of a large document) is running.
5. Close while a script is running in the console (it must abort, not hang).
6. Destroy a panel first (close or remove it), then the window; and the window first with panels still alive.
7. After stage 2: close while the timeline is playing.

Run them under the debug heap or ASan if the toolchain allows. A test passes if nothing crashes, nothing hangs beyond the existing 30 s task wait, and no callback runs after destruction (add a counter in a test-only callback where useful).

### 7.3 Per controller

Where a controller can be built without the whole window (with a fake or minimal `WorkspaceContext`), add a small unit test of its commands and state. Do not force it: if it needs the real frame, rely on the workspace tests.

## 8. Risks and how to handle them

| Risk | Mitigation |
|---|---|
| Startup order changes break things subtly (commands before actions, ring `isEnabled`, dock before panels) | Keep `frameDidLoad` order; move bodies, not calls, first. Log order before/after when changing it |
| Two owners of one `std::function` hook overwrite each other | Convert multi-owner hooks to `Delegate` (stage 2 for `onTimeMoved`); search for every assignment before moving one |
| A panel dies before its controller (view tree teardown, floating frame closed) | `newui::ComponentRef` + newui safe connections; teardown test 6 |
| newui ownership not ready when curvy work starts | Stages 0 can run first; stage 1 and later wait for newui plan stages 1 to 5 |
| Hidden coupling: a function in one group reads members of another | Compiler finds it once the member moves; resolve by a method on the owning controller, not by making members public |
| Key routing order changes | Single dispatch in `WorkspaceController` with the order in one comment; keyboard GUI tests |
| GUI tests depend on view names | Do not rename views or `.newui` files |
| Large diffs hide behaviour changes | One controller per change; move-only changes the owner can commit on their own; review diffs with whitespace ignored |
| Command-line / scripted runs exit differently | Test `--run` with `--exit-after-run` and the exit codes in stage 8 |

## 9. Checklist

- [x] Stage 0: baseline recorded, teardown tests added (2026-11-28)
- [x] Prerequisite: newui ownership plan stages 1 to 5 merged, submodule updated (all eight stages, newui `704931c`)
- [x] Stage 1: panel callbacks to `Delegate` / `Callback`, panels owned, `ComponentRef`s, `WorkspaceContext` (2026-11-28)
- [x] Stage 2: `TimelineController`; `onTimeMoved` (and edit hooks) multicast (2026-11-28)
- [x] Stage 3: `CommandsController` (2026-11-28)
- [x] Stage 4: `PanelsController`, panel table (2026-11-28)
- [x] Stage 5: `DocumentsController`, `SettingsController` (2026-11-28)
- [x] Stage 6: `CanvasInputController`, `RingsController`, key dispatch (2026-11-28)
- [x] Stage 7: `GraphController`, `LibraryController` (2026-11-28)
- [x] Stage 8: `AssetsController`, `ScriptingController`, `SwatchesController` (2026-11-28)
- [x] Stage 9a: newui N1, one teardown order (2026-11-29)
- [x] Stage 9b: panels first, creation order is free order, destructor emptied (2026-11-29)
- [x] Stage 9c: queued work cancelled by its owner (after newui N2) (2026-11-29)
- [x] Stage 9d: remaining weak references (then newui N3, N4) (2026-11-29, with N2-N4)
- [x] Stage 9e: header trimmed, docs updated; the workspace's own commands stay in `registerCommands` (2026-11-29)
- [x] Stage 10 (after newui stage 6, frames as components; closed 2026-11-29): `main.cpp` creates the frame with `Application::createFrame` and the frame owns `WorkspaceController` (this part done 2026-11-27, with newui's ownership check); `pointFrame_` and `FloatingPanels`' `std::unique_ptr<PanelFrame>`s become owned tool frames (done 2026-11-29: `GraphController` owns the data window, `FloatingPanels` is a component of the `PanelsController` and owns the panel frames; `LibraryController` owns its `LibraryDocument` too). Window placement stays in curvy's `SettingsController` (owner's decision, 2026-11-29): newui has no component settings to move it onto.
- [x] `workspacecontroller.cpp` under about 800 lines (727 after stage 8)

## 10. References

- `newui-component-ownership-plan.md` (prerequisite).
- `code-review-pass2.md` seam 1; `code-review-pass1.md` hotspot 1 (not in `docs/` yet).
- `animation-plan.md` (stage 2 here is its timeline task).
- Code: `include/curvy/ui/workspace/workspacecontroller.h`, `src/ui/workspace/workspacecontroller.cpp` (`frameDidLoad` about line 527, `buildRightDock` about 583, destructor about 1583, `registerCommands` about 2255, `onTimeMoved` about 3425), `tests/testsupport.h`, newui `include/newui/delegate.h` (`Delegate`, `Connection`, `Connections`), `include/curvy/document/graphdocument.h` (`onTimeMoved`).
- `main` branch: `src/timelinebar.cpp`, `include/curvy/timelinebar.h`.
