# UI classes that are not views: plan to fix (CQ-02, 2026-12-02)

## The flaw

Nine classes load or drive a piece of the view tree without being views. The parent view owns the views, while some other object owns
the class that drives them through a `unique_ptr` or `createOwned`. So the two can die in either order. Most of them hold
`newui::Connections` so their subscriptions survive the tree dying first. That is the "a pointer or subscription that outlives its
target" design rejected on 2026-11-29. `RampEditorCard` and `KeyboardPage` do not even have that: their raw `+= [this]` subscriptions are
never removed.

The right shape already exists in the code: `Panel` subclasses (`PreviewPanel`, `XsheetPanel`, `TimelinePanel`) and the custom views
(`TimelineLanes`, `CanvasView`). Each derives from `SubView`, loads its `.newui` content as its own child, subscribes with `connect` (so
the subscriptions go with it), and is owned by whatever view it sits in.

## The rule (also in CLAUDE.md)

- A class that loads a `.newui` tree, or holds pointers to views it wires, **is a view**: it derives from `newui::SubView` (or `Panel`)
  and loads its content as its own child. Its subscriptions go through `connect`, never raw `+=` and never a `Connections` member.
- Whoever needs it keeps a plain pointer to it. The view tree owns it; nothing else does (no `unique_ptr`, no `createOwned` on the root).
- Only these may drive views they do not derive from: newui `Controller` / `FrameController` subclasses (owned by their frame), dialog
  classes and their sessions (they own their window), and helpers that only build into a host they are given and keep nothing
  (`ToolOptionsForm`) or only paint (`GraphOverlayChrome`).
- Moving a view (the timeline's full view) moves the whole object, wiring and all.

## The classes

| # | Class | Now | Becomes | Owner today | Uses (src / tests) |
|---|---|---|---|---|---|
| 1 | `RampEditorCard` | plain class, loads `rampEditor.newui`, 13 raw `+=` | `SubView`, content as its child | `NodePanel` `unique_ptr`, rebuilt with `make_unique` (possible use-after-free) | nodepanel / test_rampeditor |
| 2 | `TimelineView` | `Component` owned by the root view, loads `timeline.newui` into the bottom dock | `SubView` in the bottom dock, reparented whole by the full view | root view `createOwned` | timelinecontroller, workspacecontroller / test_timeline, test_timelinerows, test_timelinecurves (`view().view()` x8) |
| 3 | `ToolOptionsCard` | plain class, loads `toolOptionsCard.newui` | `SubView` | `CanvasInputController` `unique_ptr` | canvasinputcontroller, tooloptionsform/panel/view / test_canvasselect, test_perspective, test_traceimage |
| 4 | `PerspectivePicker` | plain class, loads `perspectivePicker.newui`, `Connections` + 2 raw `+=` | `SubView` | `CanvasInputController` `unique_ptr` | canvasinputcontroller / none: add a test |
| 5 | `SwatchesTab` | plain class, loads `swatchesTab.newui` into the Document panel | `SubView` in the Document panel | `SwatchesController` `unique_ptr` | swatchescontroller, documentpanel / test_swatchestab, test_swatchactions |
| 6 | `GeneratorPreviewStrip` | plain class, loads `generatorPreview.newui` | `SubView` | `LibraryController` `unique_ptr` | librarycontroller / test_librarydocument |
| 7 | `PointTable` | plain class, wires the `pointTable.newui` popup that `GraphController` loads | `SubView` that loads its own popup content | `GraphController` `unique_ptr` | graphcontroller / none: add a test |
| 8 | `GraphCrumbs` | plain class, fills a container of the graph view | `SubView` that is the crumb row | `GraphController` `unique_ptr` | graphcontroller / test_graphcrumbs, test_graphview |
| 9 | `KeyboardPage` | plain class, wires the Keyboard page of the Settings dialog, 7 raw `+=` | `SubView` that is the page, or `connect` through its session (decide at step 9) | `SettingsDialogSession` `unique_ptr` | settingsdialogsession, scriptmodule / test_keyboardpage |

Order: 1 first (possible memory bug), then 2 (moved between parents), then 3-9. Each step on its own: change the class, its owner and
its tests; run the touched suites; the full suites (curvyTests, jitnodesTests) at the end of each step; tracker CQ-02 notes per step.

### Per step

1. Derive from `newui::SubView`, `setVisible(true)` in the constructor (newui views start hidden), load the `.newui` with
   `Bundle::instance().loadView` and `addChild` it, size it on `onSizeChanged`.
2. Replace every raw `+=` and every `Connections` member with `connect(...)` (Component::connect: dropped when the view is freed).
3. The owner creates it with `new` + `parent.addChild(...)` and keeps a raw pointer; remove the `unique_ptr` / `createOwned`. Where the
   owner rebuilt it (`RampEditorCard`), free the old one (`free()`) before making the new one.
4. Check for anything that outlives it (callbacks or pointers held elsewhere) and make the order follow the dependencies; no flags or
   weak tokens.
5. Drop accessors that only existed to reach the inner view (`TimelineView::view()`, `RampEditorCard::view()`,
   `GeneratorPreviewStrip::view()`, `PointTable::root()`); update the callers and tests.
6. Remove the `// @reflect ignore=true` marker only if reflectgen can register the class (it must not need registering; leave the
   marker where unsure).
7. Docs: the class's notes in `docs/` (timeline-research.md for `TimelineView`, py-curvy-module.md if a Python path changes).

## Keeping it from coming back

Memory notes did not stop this: the rule was written down on 2026-11-29 and the pattern was copied again in AN-15. Text that has to be
remembered loses to the concrete example in the code. So the rule becomes something that fails:

1. **A build check** (step 0, before the fixes): `tools/checkViewOwnership.py`, run by CMake before `curvy_core` builds, fails the build
   when a class in `include/curvy/` holds pointers to newui view types or calls `loadView` in its `.cpp` without deriving from a view,
   `Controller` / `FrameController`, or being marked as a dialog, session, builder or painter (`// @ui role=session: <reason>`; since
   2026-12-09 the check refuses a marker without a reason of at least a few words). It starts with the nine classes above in an allow list, which each step shrinks; the list must be empty when
   CQ-02 is done. A self-test against small sample sources runs before every check, so a broken checker fails the build too.
2. **CLAUDE.md** states the rule (CLAUDE.md is read at the start of every session; memory is not always).
3. **A design line before a new UI class**: before writing one, Claude states its base class and its owner in one line and waits for
   the owner's OK when it is not a `SubView` / `Panel`.
4. **The bad examples go**: once the nine are fixed, there is no wrapper left in the code to copy.

## Found by the check (2026-12-02), to decide with the owner

The check found ten more classes that keep views without being views. They are in `ALLOWED` until decided:

- Dialog sessions: the `Session` classes of the asset properties, new document, palette from image and settings dialogs, and
  `CommandPaletteSession`. Each keeps its dialog window's root view and controls. Either they are the window's content view, or they
  stay as sessions owned with their window (marker `@ui role=session`). Done 2026-12-09: all five stay sessions (one run of a modal
  window, on the stack beside it) with a `// @ui role=session: <reason>` marker directly above the class; `// @reflect ignore=true`
  moved one line up (reflectgen reads the whole comment block, so it still skips them). Out of `ALLOWED['views']`.
- `DimensionOverlay`, `TraceDimensionTool`: keep a `TextField` they put on the canvas (the typed dimension). Likely the same flaw: the
  field should be a view of its own that owns its behaviour. Done 2026-12-09 (owner's choice): `DimensionField : newui::TextField`
  (`ui/canvas/dimensionfield.h`), a child of the canvas made on first use, opens over a label with the value selected, handles its own
  Enter / Esc / focus loss and raises `onCommit(text)` / `onClosed`. Both classes keep a raw pointer under `@ui role=painter: <reason>`
  (they paint the labels) and subscribe with two `ScopedConnection`s; the `Connections` members are gone. The field names
  (`dimensionField`, `traceDimensionField`) are kept for the GUI tests.
- `SwatchPaletteController`: keeps a `SwatchStrip`; a plain class acting as a controller. Decided 2026-12-09 (owner): a
  `newui::Controller` made with `createOwned` on the colour picker card that holds the strip; it subscribes with `connect`, and
  `NodePanel` keeps a plain pointer. Done with CQ-03 step 7.
- `GuideDrag`: keeps the `CanvasView` it drags on (a gesture, not UI). Done 2026-12-09: `begin` / `move` / `end` / `cancel` take the
  canvas from `CanvasInputController`; the drag keeps no view.
- `ToolOptionsForm`: keeps the host it builds rows into (a builder). Done 2026-12-09: a `SubView` (`toolOptionsForm`) whose rows are
  its own children, subscribing with `connect`; `ToolOptionsCard` and `ToolOptionsPanel` make it with `new` in their constructors
  and place the one form (`build` no longer takes a host; `holder()` / `height()` are gone). `ToolOptionsPanel`'s Reset `+=` is now
  `connect`. Test `ToolOptionsPanelTest.theRowsAreTheFormsOwnViewsInTheCardAndInThePanel`.

All ten are out of `ALLOWED`: `ALLOWED['views']` and `ALLOWED['frame']` are empty. curvyTests 1504 pass, 1 skipped.

## Classes with only static members (found 2026-12-02, to decide with the owner)

The check refuses a class of only static members (`ALLOWED['static']` lists the 23 there were). `PanelsMenu` and `ScriptsMenu` are
gone (folded into `PanelsController` and `ScriptingController`; `popupMenu()` is a free function in `popupmenu.h`). The rest:

- Dialogs with a static `run()`: `AssetPropertiesDialog`, `CommandPalette`, `NewDocumentDialog`, `PaletteImageDialog`, `SettingsDialog`.
- Painters and layout helpers: `GraphOverlayChrome`, `RadialLayout`, `RampPainter`, `Rulers`, `TimelineCurves`.
- Geometry, units and data helpers: `BlendModes`, `CurveFit`, `DefaultPalette`, `ObjectTree`, `ScatterShapes`, `SizeText`, `StrokeProxy`,
  `SwatchImport`, `SwatchLinks`, `TestStrokes`, `TraceDimensions`, `Units`, `UserAssetLibrary`.

Each becomes free functions in its header (or a namespace), or members of the one class that uses it.

- Dialogs: done 2026-12-10. Each `run` is a free function in the dialog's existing namespace (the one its `Session` is in):
  `settingsdialog::run` (with `settingsdialog::Keyboard`), `newdocdialog::run` / `runSetup`, `paletteimagedialog::run`,
  `assetpropsdialog::run`; `CommandPalette::choose` is the free function `chooseCommand`. Out of `ALLOWED['static']`.
- The other 18: done 2026-12-10 (owner chose lowercase namespaces). Each class is a namespace of the same name in lower case:
  `graphoverlaychrome`, `radiallayout`, `ramppainter`, `rulers`, `timelinecurves`, `blendmodes`, `curvefit`, `objecttree`,
  `scattershapes`, `sizetext`, `strokeproxy`, `swatchimport`, `swatchlinks`, `teststrokes`, `tracedimensions`, `units`,
  `userassetlibrary`; `DefaultPalette::make` is the free function `makeDefaultPalette`. Static constants are `constexpr` in the
  namespace, functions defined in a header are `inline`, nested structs and enums carry `@reflect ignore=true`. Call sites,
  the Python wrapper (`scriptmodule.cpp`) and the docs use the new names; tests that said `using curvy::X;` use a namespace
  alias. `RampPainter` and `GraphOverlayChrome` each have more than one user class, so they became namespaces too.
  `ALLOWED['static']` is empty. curvyTests 1504 pass, 1 skipped.

## Status

- Step 0 (the check): done 2026-12-02. `tools/checkViewOwnership.py` (self-test built in, runs first) is a CMake target that
  `curvy_core` depends on; it passes with the 19 classes allowed and fails on any new one.
- Step 1 (`RampEditorCard`): done 2026-12-02. The class is a `SubView` (content as its own child, `connect`, `Delegate` callbacks).
  `NodePanel` creates it once with `new` + `pickerHost_.addChild`, keeps a raw pointer (the host outlives the panel), subscribes with
  `connect` and closes it in its destructor. Out of `ALLOWED`. The tests needed no change (they go through `NodePanel`).
- Wider cleanup, done 2026-12-02 (curvyTests 1473 pass, 1 skipped):
  - `RampModel` is a `newui::Model` (onChanged on every change, `load()`, not copyable); the curve view, the thumbnail and the card
    subscribe instead of being refreshed by hand (docs/ramp-editor.md).
  - `DockController`, `FloatingPanels` and `PanelsMenu` folded into `PanelsController` (docs/docks-and-panels.md); `ScriptsMenu` folded
    into `scriptingcontroller.h` (free `scriptsIn`, `readScript`, `scriptsMenuEntries`); `popupMenu()` free in `popupmenu.h`.
  - `SelectionModel`, `TimelineRowModel`, `AssetManagerModel`, `NewDocumentModel` and `PaletteImageModel` are `newui::Model`s; the two
    dialog sessions refresh from onChanged (one `ScopedConnection` each) and the dialogs copy with `assign()`. `SelectionModel::clear()`
    is `void` (Model's); callers that need to know test `empty()` first. `DimensionModel` is `DimensionEditor` (it edits, holds no view state).
  - The check also refuses views in nested structs and containers, `Frame` / `Connections` members, static-only classes and `*Model`
    classes that are not `newui::Model`s; `ALLOWED` is per rule. CLAUDE.md states the rules.
  - `NodePanel` subscribes to the colour picker (which lives in the picker host and outlives the panel) with `connect`.
- Step 2 (`TimelineView`): done 2026-12-09. A `SubView` that loads `timeline.newui` as its own child (`content_`) and sizes it;
  the workspace makes it with `new` + `bottomAreaBody->addChild`, so the view tree frees it (after every root-owned controller,
  TimelineController included); `setFullView` moves the whole view onto the canvas and back to the parent it left (`home_`, set
  only while in the full view), so the constructor takes no parent. `view()` is gone (tests use the timeline itself). Out of
  `ALLOWED['views']`. Tests: the full-view test checks it is back in `bottomAreaBody`; new
  `TimelineCurvesTest.theWindowClosesWithTheTimelineInTheFullView`; the teardown order test now expects the timeline view among the
  views freed after the controllers. curvyTests 1491 pass, 1 skipped.
- Step 3 (`ToolOptionsCard`): done 2026-12-09. A `SubView` named `toolOptionsCard` (what the GUI scripts find) that loads
  `toolOptionsCard.newui` as its own child (renamed `toolOptionsCardContent`), hidden until `show()`; it places itself in its parent
  (the canvas) and takes no parent in the constructor. `onDismissed` / `onToggled` are `Delegate`s; the card subscribes to its
  buttons and the form with `connect` (its `Connections` member is gone). `CanvasInputController` makes it with `new` +
  `canvas.addChild`, keeps a raw pointer and subscribes with `connect`. Its own `bounds()` is gone (View's). Out of
  `ALLOWED['views']` and `['frame']`, and its two `lambdas` entries. New test
  `CanvasSelectTest.theCardIsAViewOfTheCanvasAndItsCloseButtonGivesTheKeysBackToTheCanvas`. curvyTests 1494 pass, 1 skipped.
- Step 4 (`PerspectivePicker`): done 2026-12-09. A `SubView` named `perspectivePicker` that loads `perspectivePicker.newui` as its
  own child (renamed `perspectivePickerContent`), hidden until `show()`, which centres it in its parent. The card no longer keeps the
  tool's callback: it raises `onPicked(kind, variant)` and `onDismissed` (`Delegate`s), and `CanvasInputController` (which owns the
  tools) hands the choice to the Perspective tool's `setUp`; `ToolContext::pickPerspective` takes no callback any more.
  `PerspectiveThumb` subscribes to its own mouse events with `connect`; the `Connections` member is gone. The canvas owns the picker
  (`new` + `addChild`), the controller keeps a raw pointer. Its own `bounds()` is gone. Out of `ALLOWED['views']`, `['frame']` and
  `['lambdas']`. New test `PerspectiveToolTest.thePickerIsAViewOfTheCanvasCentredThereAndItsCloseButtonGivesTheKeysBack`.
  curvyTests 1495 pass, 1 skipped.
- Step 5 (`SwatchesTab`): done 2026-12-09. A `SubView` named `swatchesTab` whose own child is the scroll view holding
  `swatchesTab.newui` (renamed `swatchesTabContent`); the constructor takes only the document, and `layoutFor` sizes the tab and its
  scroll view. `onUse`, `onMessage`, `onContentHeightChanged` and `onShowMenu` (was `presentMenu`) are `Delegate`s; the tab subscribes
  to its views and the document with `connect` (its `Connections` member and the raw `+=` on its rows and tiles are gone).
  `SwatchesController` makes it with `new` + `swatchPage().addChild`, keeps a raw pointer and subscribes with `connect`. Its
  `setName(text)` (renames the selected swatch) hid `View::setName`, so it is `setSwatchName` now. Out of `ALLOWED['views']`,
  `['frame']` and its three `lambdas` entries. The teardown test (`aTabThatGoesTakesItsHandlersOffTheViewsItLeavesBehind`, about
  views it did not own) is replaced by `theTabIsAViewThatHoldsItsOwnContent` and
  `aTabThatIsFreedStopsFollowingTheDocumentsPalettes`. curvyTests 1496 pass, 1 skipped.
- Step 6 (`GeneratorPreviewStrip`): done 2026-12-09. A `SubView` named `generatorPreview` (what the GUI script finds) that loads
  `generatorPreview.newui` as its own child (renamed `generatorPreviewContent`), hidden until shown, sized to the content so the
  graph area's vertical layout keeps its height. `setVisible` / `isVisible` of its own would have hidden View's, so showing it is
  `setShown(bool)` (lays the parent out again and cooks the test stroke) and `isVisible()` is View's. It follows its own and its
  parent's size with `connect` (the parent subscribed to on the first `setShown`); the `Connections` member and `view()` are gone.
  `LibraryController` makes it once with `new` + `graphMain->addChild` and keeps a raw pointer. Out of `ALLOWED['views']` and
  `['frame']`. New test `LibraryWorkspaceTest.theStripIsAViewOfTheGraphAreaThatHoldsItsOwnContent`. curvyTests 1497 pass, 1 skipped.
- Step 7 (`PointTable`): done 2026-12-09. A `SubView` named `pointTable` that loads `pointTable.newui` itself as its own child
  (renamed `pointTableContent`; `GraphController` no longer loads it) and fills itself with it on `onSizeChanged`, hidden until
  `show()`. `onHidden` is a `Delegate`; it subscribes to its tabs, source list, filter, grid and copy button with `connect` (the
  `Connections` member is gone). `GraphController` makes it with `new` + `pointFrame_->rootView().addChild`, keeps a raw pointer
  (cleared when the data window goes) and subscribes with `connect`, also to the window's size and close (were raw `+=`). `root()`
  is gone (tests use the table). Out of `ALLOWED['views']`, `['frame']` and its `lambdas` entry. Tests: the data-window tests check
  the table's name, content and parent, and that it fills itself when resized. curvyTests 1497 pass, 1 skipped.
- Step 8 (`GraphCrumbs`): done 2026-12-09. The crumbs load no `.newui` of their own: they fill the `graphCrumbs` row of
  `graphView.newui`, which holds the current level's label `graphCrumb`. So the class is that row: a `SubView` named `graphCrumbs`
  whose `takePlaceOf(placeholder)` takes the loaded row's bounds, desired size and FlexLayout settings and its `graphCrumb` label, goes
  where the row was among its parent's children and frees it (it refuses, changing nothing, a row without that label; since step 9
  through `curvy::takePlaceOf`). The links and
  separators are its own children before the current label. `onNavigate` is a `Delegate`; it subscribes to its links with `connect`
  (the `Connections` member is gone). `GraphController` makes it with `new`, keeps a raw pointer (the overlay owns it) and subscribes
  with `connect`. New `current()` for tests. Out of `ALLOWED['views']`, `['frame']` and its `lambdas` entry, which leaves
  `ALLOWED['lambdas']` empty. Tests: `test_graphcrumbs.cpp` rewritten (takes the row's place, refuses a row without the label, a
  link raises its level) and `GraphOverlayTest.theBreadcrumbIsTheRowItselfWithTheCurrentLevelLast`; the old handler-teardown test
  (links the crumbs did not own) is gone. curvyTests 1500 pass, 1 skipped.
- Step 9 (`KeyboardPage`): done 2026-12-09 (owner chose the `SubView` page). The page is part of `settings.newui`
  (`pageKeyboard`, one of the cards `settingsPages` shows by index), so, as the crumbs did, it takes the loaded page's place. The
  "take the place of a loaded view" code moved out of `GraphCrumbs` into a free function, `curvy::takePlaceOf(placeholder,
  replacement)` (`include/curvy/ui/widgets/placeholder.h`): name, bounds, desired size, visibility, background role, FlexLayout and
  FlexLayoutParams settings, every child, and the place among its siblings; then it frees the placeholder. `GraphCrumbs::takePlaceOf`
  and `KeyboardPage::takePlaceOf` use it. `KeyboardPage` takes no root view and no callback: it finds its controls in itself, its 7
  raw `+=` are `connect`, and `changed` is its `onChanged` `Delegate`. `settingsdialog::Session::setKeyboard` makes it with `new`,
  swaps it in (none when the dialog has no `pageKeyboard`), keeps a raw pointer and subscribes with a `ScopedConnection` (the session
  is not a Component; it is declared after the dialog in `SettingsDialog::run`, so it goes first). Out of `ALLOWED['views']`. Tests:
  `KeyboardPageTest.thePageIsTheDialogsViewInThePlaceOfTheLoadedOne`, new `test_placeholder.cpp` (2). curvyTests 1503 pass, 1 skipped.
- Steps 1-9 are done. The ten found by the check: done 2026-12-09 (see "Found by the check"). The static-only classes: done
  2026-12-10 (see "Classes with only static members"). `ALLOWED['views']`, `['frame']` and `['static']` are all empty.
- CQ-02 closed 2026-12-10 (owner): Done in the tracker.
- Follow-up 2026-12-10 (owner: no Component is held by value, models included; every model lives on the heap, owned through the
  component tree): `RampThumbView::model_`, `RampEditorCard::model_`, `TimelineController::rows_` and `GraphView::ownModel_` are
  pointers to models made with `createOwned` in the constructor; `model()` / `rows()` still return references. `RampEditorCard`
  makes its model before it adds its content, so the `RampCurveView` holding a `RampModel&` is freed first. `~GraphView` calls
  `modelConnection_.disconnect()` instead of `model_->onChanged.remove(...)`, because the own model is freed before the destructor
  runs. Out of `ALLOWED['owned']`; `DimensionOverlay::scrub_` stays for CQ-07.
