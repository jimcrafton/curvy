# Events, text and the rest of the ownership cleanup (CQ-03)

Status: done 2026-12-09 (owner's decision; tracker CQ-03 Done). Planned 2026-12-08 against curvy `v2` at `dedf166`. All nine steps
are built and committed. What is left is listed under "Optional" below, with the reason each is not done here ("Left with CQ-02" was
finished by CQ-02 steps 3-8).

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
  `newui::SyncReturn`. A `std::function` that returns something (`getClipboard`, `isolatedUid`, `askStopTasks`) becomes a query
  `Delegate` (step 9's form: the result is a reference parameter, called with `syncCallFirst`), never a new `newui::Callback`.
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
- `DimensionOverlay` held one by value: done in CQ-07 (2026-12-10). The drag arithmetic is the plain class `ScrubDrag`
  (`numberscrubber.h`: `start`, `move` giving the new value or nothing, `stop` saying whether it changed); `NumberScrubber` keeps one
  and raises its delegates around it, `DimensionOverlay` keeps one and does the begin / change / end work itself. `ALLOWED['owned']`
  is empty.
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

- `codeeditorview.h:109-121`: `onCheckSyntax` (returns the problem: a query `Delegate`, step 9's form), `onExecuteKey`, `onHistoryChanged`,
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

- `CanvasView` (`canvasview.h:100-104`): `onKeyFilter` (returns bool) and `isolatedUid` become query `Delegate`s (step 9's form),
  `onPaintTop` a `Delegate`; listener `workspacecontroller.cpp:473-474`.
- `GraphView::setClipboard` / `getClipboard` (`graphview.h:69-70`), `PanelsController::presentMenu` (`panelscontroller.h:91`),
  `DocumentsController::askStopTasks` / `taskFinish_` (`documentscontroller.h:61,114`): `Delegate`s, query `Delegate`s for those
  that return something.
- Targets the listener owns, safe by lifetime but converted so the list ends empty: `guideDrag_->onCornerClick` and
  `tools_.onCurrentChanged` (`canvasinputcontroller.cpp:41,103`), the run loop's key sequence callback (`commandscontroller.cpp:61`),
  `layout_.onChanged` (`panelscontroller.cpp:49,67`), `form_.onToggled` (`tooloptionscard.cpp:32`, `tooloptionspanel.cpp:42`).
- GUI scripts: `test_curvy_dock.py`, `test_curvy_panels.py`, `test_curvy_panelmenus.py`, `test_curvy_graphview.py`,
  `test_curvy_canvasselect.py`.
- Done 2026-12-09. `CanvasView::filterKey()` calls `onKeyFilter` (tests use it). `PanelsController::presentMenu()` is a method that
  shows `popupMenu` unless an `onPresentMenu` listener returns Handled. `DocumentsController::taskFinish_` is gone: the finish
  function travels with the task to the UI thread. `PanelsController` has one `DockLayout::onChanged` listener; `restored_` turns
  saving on. The key sequence callback was newui's `RunLoop`'s: the owner decided (2026-12-09) that hotkey handling moves to
  `UIInputManager` (CQ-06), where it is the `onWaitingForSecondKey` `Delegate`; CQ-06 took the entry out of `ALLOWED["lambdas"]`.

### Step 9: `newui::Callback` becomes a query `Delegate`

`newui::Callback<R(Args...)>` (`3rdparty/newui/include/newui/callback.h`) is a single listener that returns a value. It has a lifetime
mechanism of its own: `set(owner, fn)` subscribes to the owner's `onFreeing()`, `clear()` and the destructor take that back. A
`Delegate` subscribed with `connect` already ends with its component through `Connections`, so `Callback` duplicates it. The owner
decided (2026-12-08) to use `Delegate` for these too and remove `Callback`.

The form, with what `Delegate` has today (nothing new in newui):
```cpp
newui::Delegate<NodePanel, const std::string&, std::optional<SyntaxProblem>&> onCheckPython;    // the result is the last parameter

std::optional<SyntaxProblem> problem;                                                            // the caller's fallback
const newui::SyncReturn answered = onCheckPython.syncCallFirst(*this, code, problem);            // stops at the first Handled
// answered.handled(): someone answered (what Callback's operator bool said)

connect(panel.onCheckPython, [this](NodePanel&, const std::string& code, std::optional<SyntaxProblem>& out) {
    out = console_->checkSyntax(code);
    return newui::SyncReturn(newui::SyncReturn::Handled);
});
```
- A `Callback` that returns `void` (`presentMenu`, `layoutSwatches`, `swatchesShown`, `onImportPalette`, `onPaletteFromImage`,
  `onSelectUsers`, `onPasted`, `onSelectionChanged`, `onMessage`, `onCloseRequested`, `onViewChanged`, `showGraph`) is an ordinary
  event: a plain `Delegate`, called with `syncCall`.
- One that returns a value: the result goes last, as a reference the caller fills with its fallback first; listeners write it and
  return `Handled`; the caller uses `syncCallFirst`. A result type with no default or that cannot be assigned is passed as
  `std::optional<T>&`. Several listeners are a chain where the first that answers wins; add a single-listener variant in newui only if
  a real case needs one (a second `add` asserting).
- Never `postCall` a query: the reference would be gone by the time it runs. Say so in `delegate.h` next to `syncCallFirst`.
- The members, 42 (from `grep -rn "Callback<" include`): `assetmanagerpanel.h` (`presentMenu`), `assetscontroller.h`
  (`timelinePlaying`), `librarycontroller.h` (`inputAssetsFolder`, `updateInstances`), `canvasinputcontroller.h` (`graphShown`,
  `ringOpen`, `ringAnchor`), `canvasview.h` (`onPressFilter`, `onDoubleClickFilter`, `traceSheetActive`, `traceRigByTool`),
  `graphcontroller.h` (`ringKey`), `graphview.h` (six), `documentpanel.h` (three), `nodepanel.h` (`onCheckPython`),
  `scripteditorpanel.h` (`onChooseOpen`, `onChooseSave`, `onCheckSyntax`), `swatchestab.h` and `swatchpalettecontroller.h` (three each),
  `timelinecontroller.h` (`canMoveTime`), `commandscontroller.h` (`busyTask`, `ringOpen`, `traceActive`), `documentscontroller.h`
  (`graphShown`, `showGraph`), `radialmenu.h` (`isEnabled`), `ringscontroller.h` (`graphShown`, `timelinePointer`, `timelineTitle`,
  `timelineCurves`). Each `x.set(*this, ...)` becomes `connect(x, ...)`; each call site becomes `syncCall` / `syncCallFirst`.
- Then in newui (`3rdparty/newui`, the owner commits it): remove `callback.h` and its tests (`unittests/test_freenotification.cpp`;
  check `test_menus.cpp`, `test_runloop.cpp`, `test_tabcontrol.cpp`, which also match "Callback"), and the `Callback` row of
  `README.md`'s lifetime table (`:189`); add a test of the query form (fallback kept when nobody answers, first `Handled` wins, the
  subscription ends with its component).
- Then in curvy: `CLAUDE.md` ("UI classes are views": "a `newui::Delegate` (or a `newui::Callback` when one handler returns a value)")
  and `tools/checkViewOwnership.py` (the `events` rule's docstring, comment and message) say a query `Delegate` instead; the check
  could also refuse `newui::Callback` from then on.
- Docs that describe `Callback` as current: `WorkspaceController-restructure-plan.md` (`:5,146,187,394,400,432`), `design.md` (`:213`),
  `newui-component-ownership-plan.md` (Stage 4): add a line that step 9 replaced it, don't rewrite history.
- Tests: the suites of each touched class (`--gtest_filter`), then all of `curvyTests`. GUI scripts: those that drive the ring
  (`test_curvy_keyboard.py`, `test_curvy_timeline.py`), the graph (`test_curvy_graphview.py`), the swatches
  (`test_curvy_palettes.py`), the script editor (`test_curvy_pyeditor.py`, `test_curvy_pythonnode.py`), the assets
  (`test_curvy_assets.py`, `test_curvy_librarycommands.py`) and the panels (`test_curvy_panelmenus.py`).

### Left with CQ-02

Done 2026-12-09: every `lambdas` entry left here went with the CQ-02 step that made its class a `SubView` and its events `Delegate`s:
`optionsCard_` and `perspectivePicker_` (`canvasinputcontroller`) with steps 3 and 4, `tab_` (`swatchescontroller`) with step 5,
`pointTable_` with step 7 and `crumbs_` (`graphcontroller`) with step 8. `ALLOWED["lambdas"]` is empty; a new stored lambda fails the
build.

### Checker gaps, closed 2026-12-11 (CQ-08)

Two gaps let the rules above miss code (`docs/callback-and-checker-fixes-plan.md`, A and B):

- Classes defined in `.cpp` files were never parsed, so the class rules (`events`, `static`, `views`, `frame`, `model`, `owned` by
  value) did not see them. `main()` now parses every source too. It found three text controllers with `std::function` callbacks
  (`EditorController`, `FindFieldController` in `codeeditorview.cpp`, `HistoryController` in `pyconsolepanel.cpp`; now `Delegate`s
  their views `connect` to, `closeFind` a query `Delegate`) and two static-only classes (`ViewFile` in `sketchdocument.cpp`,
  `ColorMath` in `colorpickercard.cpp`; now free functions).
- The stored-lambda rule matched only members named `on…`. It now also matches any member that is a `std::function` data member of
  a Component class (newui's or curvy's), so `controller->openFind = [this] ...` is caught. Plain-data callbacks on non-Component
  structs (command entries, tool options, `settingsdialog::Rings`) are still allowed.

The self-test has a case for each. Every `ALLOWED` list stayed empty.

## Optional

Neither is needed by a rule in `CLAUDE.md` or by `tools/checkViewOwnership.py`, and neither changes behaviour, so they were not part
of the plan's done condition; they wait until the owner asks for them (status 2026-12-09: not started).

- The dialog `Session` headers hold about 2,000 lines of inline code (`assetpropertiesdialogsession.h` alone is about 800; 2,171
  lines across the session headers on 2026-12-09): move the bodies to `.cpp` files and keep the classes in headers for the tests.
- `ToolContext`'s callbacks (`CanvasInputController::makeTools`, `canvasinputcontroller.cpp:74`) are safe only because
  `CanvasInputController` is created after `PanelsController`, `CommandsController` and `SettingsController`. Say so where they are
  created.

## Order

| # | Step | Size |
|---|------|------|
| 1 | text conversion | done 2026-12-08 (typed ° and é covered by the GUI scripts, save and load by a unit test) |
| 2 | docs and comments | done 2026-12-08 (the new `architecture.md` waits for the owner's review) |
| 3 | `AssetManagerModel` | done 2026-12-08 |
| 4 | `NumberScrubber` | done 2026-12-08 (`DimensionOverlay`'s by-value one left for CQ-02) |
| 5 | command entries | done 2026-12-08 |
| 6 | `CodeEditorView` events | done 2026-12-08 |
| 7 | swatch events | done 2026-12-09 (`SwatchPaletteController` is a `newui::Controller`) |
| 8 | remaining events | done 2026-12-09 (the key sequence callback went with the hotkeys' move from `RunLoop` to `UIInputManager`, CQ-06) |
| 9 | `newui::Callback` -> query `Delegate`; remove `Callback` from newui | done 2026-12-09 (44 members; `canMoveTime` and `busyTask` ask every listener with `syncCall`, a listener only narrows the answer) |

Steps 1-6 are independent of CQ-02 and of each other. The plan is done when `ALLOWED["events"]`, `["lambdas"]`, `["text"]` and
`["owned"]` are empty. On 2026-12-09 `events`, `text` and `owned` are empty and `lambdas` holds only the eight CQ-02 entries above;
the owner closed CQ-03 there, and those eight go with CQ-02.
