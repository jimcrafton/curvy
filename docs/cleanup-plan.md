# Events, text and the rest of the ownership cleanup (CQ-03)

Status: plan, 2026-12-08, against curvy `v2` at `dedf166`. A working brief for Claude. The owner makes all commits.

`docs/view-ownership-plan.md` (CQ-02) fixes the classes that drive views without being views. This plan is what that one does not
cover. Do `docs/reorganize-plan.md` (CQ-04) first if it is not done yet: its move rewrites the paths here.

## What and why

`tools/checkViewOwnership.py` found these with `--sources` (2026-12-08); its `ALLOWED` lists hold them until fixed:

| Rule | What | Now |
|------|------|-----|
| `events` | `std::function` event members on views and controllers | 38 members |
| `lambdas` | a `[this]` lambda stored in another object's `onX`: nothing removes it when `this` is freed | 51 |
| `text` | byte-by-byte `std::string` <-> `std::wstring` copies, which garble non-ASCII text | 40, in 17 files |
| `owned` | a Component in a `shared_ptr` | 1: `AssetManagerModel` |

`events` and `lambdas` are one problem from two sides: a view raises an event through `std::function`, a listener stores a `[this]`
lambda in it, and if the listener is freed first the next event calls freed memory. `newui::Delegate` with `connect` ends the
subscription when either side goes.

Not enforced, but the same kind of problem: `NumberScrubber` keeps itself alive in a `shared_ptr` held by the view's own handlers, and
`CommandRegistry` entries keep lambdas of the controllers that registered them after those are freed.

## Rules for every step

- Follow `CLAUDE.md`. State each touched class's base and owner in one line before writing code.
- Don't change behaviour; anything that looks like a bug goes in the step's tracker notes, not the code.
- Convert an event and its listeners together: when `std::function onX` becomes a `Delegate`, every `x->onX = [this] ...` becomes
  `connect(x->onX, ...)` in the same step. Delegate signatures pass the sender first, like newui's; handlers return
  `newui::SyncReturn`. A `std::function` that returns something one handler decides (`getClipboard`, `isolatedUid`, `presentMenu`,
  `askStopTasks`) becomes a `newui::Callback`.
- Done when: the build passes (the check runs in it), `curvyTests` passes, the step's GUI scripts pass (ask first; one file at a time;
  read each `OK` / `FAILED` line), the step's entries are gone from `ALLOWED`, and CQ-03 has a note for the step
  (`python tools/projectTracker.py set CQ-03 --appendNotes "..."`).

---

### Step 1: text conversion (`text`)

Replace every byte-wise conversion with `utf8ToWide` / `wideToUtf8` and delete the local helpers (the `narrow`s that write `'?'` for
non-ASCII lose data too):

- dialog sessions: `assetpropertiesdialogsession.h:30-35`, `newdocumentdialogsession.h:25,33-34`, `paletteimagedialogsession.h:25-30`,
  `settingsdialogsession.h:31,39-40`
- `src/`: `assetmanagerpanel.cpp:25-30`, `colorpickercard.cpp:86,290`, `commandpalette.cpp:17`, `dimensionoverlay.cpp:34-35,268`,
  `keyboardpage.cpp:12-16`, `nodepanel.cpp:427,431`, `pointtable.cpp:48,182`, `rampeditorcard.cpp:24-28`, `swatchestab.cpp:41-46`,
  `swatchstrip.cpp:358,367,487`, `tooloptionsform.cpp:24-26`, `tracedimensiontool.cpp:30-31,197`, `transformpanel.cpp:48,52`
- Remove all of `ALLOWED["text"]`.
- Check by hand: type `45°` into the select tool's angle field and into a trace dimension (`units.cpp` parses the UTF-8 degree sign,
  which the byte-wise copy can't produce); name a layer and a swatch `Café`, save, reopen.
- GUI scripts: `test_curvy_tracedraw.py`, `test_curvy_palettes.py`, `test_curvy_tooloptionspanel.py`.

### Step 2: stale docs and comments

- `docs/architecture.md` describes v1 (none of the files it names exists on v2). Move it to `docs/archive/architecture-v1.md` and write
  a v2 one from the code (`WorkspaceController::frameDidLoad()` is the map of the controllers); the owner reviews it. Then drop the
  CLAUDE.md line about it.
- `include/curvy/document/sketchdocument.h:26`: the class comment says there are no objects yet.
- newui (`3rdparty/newui`), `include/newui/controllers.h:36`: "own a Controller as a member" reads as by value or `unique_ptr`; say it
  owns it through `setController()`.

### Step 3: `AssetManagerModel` owned by its panel (`owned`)

`WorkspaceController` makes the model with `make_shared` (`workspacecontroller.cpp:95`) and `AssetManagerPanel` keeps a second
`shared_ptr` "because the model may be gone before the window's views are" (`assetmanagerpanel.h:27,78`, `.cpp:40`).

- `AssetManagerPanel` takes the `AssetManagerHooks` and creates the model itself (`createOwned`), with `model()` returning it; drop
  `modelHolder_`. The workspace keeps `assetModel_ = &assetPanel_->model()`.
- Check the order: everything holding the model (`AssetsController`, `workspacecontroller.cpp:168`) must be freed before the panel.
  Make the order follow the dependencies; no flags or weak tokens.
- Remove `ALLOWED["owned"]`. GUI scripts: `test_curvy_assets.py`, `test_curvy_librarypublish.py`.

### Step 4: `NumberScrubber` becomes a component

`NumberScrubber::attach(view, ...)` (`numberscrubber.h:24`) returns a `shared_ptr` that the view's mouse handlers keep alive, and
callers keep another copy.

- `class NumberScrubber : public newui::Component`; `attach()` returns `NumberScrubber*` made with
  `view.createOwned<NumberScrubber>(view, unit, minimum, maximum)`; its constructor subscribes to the view's mouse delegates with
  `connect`. It goes with the view.
- Holders keep a plain pointer: `nodepanel.h:197`, `tooloptionsform.h:73`, `transformpanel.h:67` (rows), set at `nodepanel.cpp:804`,
  `transformpanel.cpp:123`, `tooloptionsform.cpp:153`.
- `DimensionOverlay` holds one by value (`dimensionoverlay.h:79`): leave it for the CQ-02 decision on `DimensionOverlay`.
- GUI scripts: `test_curvy_tooloptionspanel.py`, `test_curvy_selectoptions.py`, `test_curvy_canvasselect.py`.

### Step 5: command entries go with their owner

`CommandRegistry::Entry` (`commandregistry.h:28`) keeps `handler` / `enabled` lambdas that capture the registering controller.
`CanvasInputController` and `RingsController` are created after `CommandsController`, so they are freed first and their entries point at
freed controllers until `CommandsController` goes.

- `CommandRegistry::add` / `replace` (`commandregistry.h:40,44`) and `CommandsController::add` / `define` (`commandscontroller.h:35,43`)
  take the registering `newui::Component&`; the registry `connect`s to its `onFreeing()` once and removes that owner's entries.
- Call sites: `canvasinputcontroller.cpp` (9), `commandscontroller.cpp` (4), `ringscontroller.cpp` (3), `scriptingcontroller.cpp` (1). A
  command a script `define()`s is owned by the scripting controller.
- Test: an entry owned by a `TestOwner`; free the owner; the entry is gone.
- GUI scripts: `test_curvy_keyboard.py`, `test_curvy_librarycommands.py`.

### Step 6: `CodeEditorView` events (`events` x5, `lambdas` x10)

- `codeeditorview.h:109-121`: `onCheckSyntax` (returns the problem: `Callback`), `onExecuteKey`, `onHistoryChanged`,
  `onSelectionChanged`, `onProblemChanged` become `Delegate`s.
- Listeners: `scripteditorpanel.cpp:62-68`, `nodepanel.cpp:196,197,203`, `assetpropertiesdialogsession.h:763,777`.
- GUI scripts: `test_curvy_pyeditor.py`, `test_curvy_pyconsole.py`, `test_curvy_scripteditorsettings.py`, `test_curvy_assets.py`.

### Step 7: the swatch events (`events` x25, `lambdas` x25)

Do this with the CQ-02 decision on `SwatchPaletteController` ("Found by the check"), since its 17 listeners change either way.

- `swatchstrip.h`: `SwatchTiles`' five events (from `:70`) and `SwatchStrip`'s 18 become `Delegate`s. `yes_` / `typed_` (`:189`) are a
  prompt's continuation: keep them as private state cleared when the prompt ends, and take them out of `ALLOWED["events"]` by
  making them plain members, not `std::function` events.
- Listeners: `swatchstrip.cpp:310-322` (the strip listening to its tiles), `colorpickercard.cpp:93`,
  `swatchpalettecontroller.cpp:13-112` (17), and its own `onUse` / `onMessage`, listened to at `nodepanel.cpp:1082,1087`.
- GUI scripts: `test_curvy_palettes.py`, `test_curvy_rampeditor.py`.

### Step 8: the remaining events

- `CanvasView` (`canvasview.h:100-104`): `onKeyFilter` (returns bool) and `isolatedUid` become `Callback`s, `onPaintTop` a
  `Delegate`; listener `workspacecontroller.cpp:473-474`.
- `GraphView::setClipboard` / `getClipboard` (`graphview.h:69-70`), `PanelsController::presentMenu` (`panelscontroller.h:91`),
  `DocumentsController::askStopTasks` / `taskFinish_` (`documentscontroller.h:61,114`): `Callback`s.
- Targets the listener owns, safe by lifetime but converted so the list ends empty: `guideDrag_->onCornerClick` and
  `tools_.onCurrentChanged` (`canvasinputcontroller.cpp:41,103`), `loop_.onChordPending` (`commandscontroller.cpp:61`),
  `layout_.onChanged` (`panelscontroller.cpp:49,67`), `form_.onToggled` (`tooloptionscard.cpp:32`, `tooloptionspanel.cpp:42`).
- GUI scripts: `test_curvy_dock.py`, `test_curvy_panels.py`, `test_curvy_panelmenus.py`, `test_curvy_graphview.py`,
  `test_curvy_canvasselect.py`.

### Left with CQ-02

These `lambdas` entries belong to classes CQ-02 converts; they go in its steps, which make the class's events `Delegate`s (as step 1 did
for `RampEditorCard`): `optionsCard_` and `perspectivePicker_` (`canvasinputcontroller.cpp:108-111`, CQ-02 steps 3-4), `tab_`
(`swatchescontroller.cpp:32,41,42`, step 5), `pointTable_` and `crumbs_` (`graphcontroller.cpp:87,136`, steps 7-8).

## Optional

- The dialog `Session` headers hold about 2,000 lines of inline code (`assetpropertiesdialogsession.h` alone is about 800): move the
  bodies to `.cpp` files and keep the classes in headers for the tests.
- `ToolContext`'s callbacks (`canvasinputcontroller.cpp:63-73`) are safe only because `CanvasInputController` is created after
  `PanelsController` and `CommandsController`. Say so where they are created.

## Order

| # | Step | Size |
|---|------|------|
| 1 | text conversion | small, 17 files |
| 2 | docs and comments | small |
| 3 | `AssetManagerModel` | small |
| 4 | `NumberScrubber` | medium |
| 5 | command entries | medium |
| 6 | `CodeEditorView` events | small |
| 7 | swatch events | large; with the CQ-02 decision on `SwatchPaletteController` |
| 8 | remaining events | medium |

Steps 1-6 are independent of CQ-02 and of each other. The plan is done when `ALLOWED["events"]`, `["lambdas"]`, `["text"]` and
`["owned"]` are empty.
