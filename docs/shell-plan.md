# Shell plan: top bar, toolbox, scrub HUD, Layers panel

Status: **finished 2026-12-14** (owner closed it): S1 to S8 stage 3 are Done (WR-14 to WR-21, WR-29 to WR-32); the context strip and
Automatic (WR-33) stay Deferred, with their notes under S8 "Deferred"; the extra top-bar buttons (Still open, item 1) were set aside for later.
Approved by the owner, 2026-12-11. Written against curvy `v2` at `6fb7330`; rechecked 2026-12-12 against `e1c1b22` (ring designer stages 1-4, and the fixes of
`docs/callback-and-checker-fixes-plan.md`: CQ-08 to CQ-10). Mockup: `docs/mockups/shell.html` (self-contained:
icons and styles are embedded, so it opens anywhere; the buttons above the frame switch states). Supersedes parts of `docs/ui-design.md`
(marked there). A working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session.

**Order:** now (the ring designer, WR-10 to WR-13, and the callback / checker fixes are done), before TC-01 (shape tools). Within the plan: S1, S7 (small),
S4, S2, S3, S6, S5, then S8 (its context strip reuses S5's parameter list and S1's bar).

## Why

The top bar is mostly empty, the left dock is empty, v1's hold-key scrubbing and Layers panel were not brought into v2, and colour has no
permanent place on screen. Shape editing and colour picking depend on all of these, so the shell is finished before the shape tools.

## Owner's decisions (chat, 2026-12-10 and 2026-12-11)

- **Top bar, far left:** the logo stays; a click opens an About card with system stats.
- **Top bar, far right, icon buttons, left to right:** current tool (drop-down of the most used tools), the colour button (Procreate-style,
  fill and stroke), one button for Toolbox / Graph / Timeline (drop-down), Panels (drop-down), Scripts (drop-down).
- **Left dock:** the toolbox.
- **HUD:** the hold-key scrubbing of `docs/mockups/scrub2.html` (main's `HoldScrub`), not a floating property box.
- **Scrub keys:** while the scrub chip is showing, its keys scrub; while it is not, every key does its usual job (B is Freehand).
- **Which numbers scrub:** node parameters tagged `scrub:<key>`.
- **Right dock:** a Layers panel.
- **Graph view:** a double-click on the document preview hides the graph and returns to the artwork.
- **Layout button icons (2026-12-11):** Toolbox / Graph / Timeline is a window with a left column and a bottom strip; Panels is a window with a
  right column of three lines (the old `panel-menu.svg` "..." read as "more options"). Both are drawn in the mockup; they become new files in
  `Resources/icons`.
- **Middle of the top bar (2026-12-11):** a small drop-down after the document name chooses what the middle shows: Automatic, the context strip,
  path and search, or the recent documents (snapshots that magnify like the macOS dock). Not tabs, and no combinations (too crowded). The
  default is Automatic.

## Still open (decide at the step that needs it)

1. Suggested extra top-bar buttons (dashed in the mockup): Snap (on/off, caret opens the Snap card), Undo / Redo. Also possible: zoom %, the active
   layer chip, the command palette. **Owner, 2026-12-13 (S8 stage 1): none for now; revisit later.**
2. Scrub display: `scrub2.html` variant 1 (fixed slider, mocked) or 2-4 (nib, nib + slider, quick strip).
3. Hints: Full or Keys only (with the key rule, "Off" would switch scrubbing off; a separate on/off setting if wanted).
4. Icons still to draw for `Resources/icons`: Scripts (the mockup borrows `fx.svg`), the middle-mode button. (The two layout buttons were
   drawn in S1; Dimension and Scatter in S4.) **Owner, 2026-12-13: the middle-mode button uses `shell.html`'s icon (a rounded bar with a
   line in it, and a caret).**

## Rules for every step

From `CLAUDE.md` ("UI classes are views"), which `tools/checkViewOwnership.py` enforces at build time. Since CQ-08 it also parses classes
defined in `.cpp` files and catches a lambda stored in any `std::function` member of a Component, so nothing below can hide in a source file.

- A class that loads a `.newui` tree or wires views is a `newui::SubView` (or `Panel`), owned by the view it sits in. Its events are
  `newui::Delegate`s; listeners subscribe with `connect`. Questions ("is this key mine?") are query Delegates called with `syncCallFirst`.
- No `std::function` event members, no lambda stored in another object's event, no class of only static members, no Component in a smart
  pointer or by value. A class named `*Model` derives from `newui::Model`.
- State each new class's base and owner before writing it (the list below is the proposal; ask if one must differ).
- Window placement goes through newui (`Frame::windowRect()`, added in CQ-09), not Win32 calls.

| Step | New class | Base | Owner |
|---|---|---|---|
| S1 | `AboutCard` (versions, memory, counts, timings) | `SubView` loading `aboutCard.newui` | the canvas area, as the floating cards are |
| S1 | system stats (memory, threads, cook and frame time) | free functions in `services/` | none |
| S3 | `ColorButton` (fill disc, stroke ring) | `newui::Control`, painted; a placeholder in `workspace.newui` replaced with `takePlaceOf` | the top bar |
| S5 | `SelectScrub` (hover part, chip, held-key scrub) | plain class with `// @ui role=tool:` (part of the Select tool: handles its input, draws its overlay), as `DimensionOverlay` | `SelectTool` |
| S6 | `OutlinePanel` (built as the Outline, with `OutlineTreeModel`, `OutlineTreeItem`, `OutlineTreeController`) | `Panel` | the right dock |
| S8 | `TopBarMiddle` (mode, and one of the three below) | `SubView` | the top bar |
| S8 | `ContextStrip`, `PathAndSearch` | `SubView` | `TopBarMiddle` |
| S8 | `RecentDocumentsView` (dock-style snapshots) | `newui::Control`, painted | `TopBarMiddle` |

## Steps

Each step: mockup approved, `.newui` regenerated from it where it has one (`html-mockup-to-newui` skill), tests, tracker row closed.

### S1. Top bar (WR-14)

**Built 2026-12-12**. What differs from the list below:
- The converter input is `docs/mockups/shellTopBar.html` (and `aboutCard.html` for the card), excerpts of `shell.html`; `topBar` and
  `Resources/aboutCard.newui` come from them, with the icons, the logo's text and theme roles in place of the mockup's fixed colours added
  by hand. `toolButton` and `colorButton` are not in the bar yet: S2 and S3 add them (S2 is built).
- Commands added so each line is one: `panels.<id>` (a switch per panel), `panels.resetLayout`, `app.about`, `script.run`,
  `script.openFolder`; `view.toolbar`, `view.graph`, `view.timeline` became switches. Recent and folder scripts are files, not commands (the
  registry takes no argument). The View menu has no Full-screen line (not built).
- Reset panel layout docks, shows, reorders and re-collapses every panel; heights the user dragged are kept.
- About card: the commits are read on every build (`cmake/curvyBuildInfo.cmake` writes `curvyBuildInfo.h`, rewritten only when a commit
  changed). It closes with Escape, its x, the logo, or a press on the canvas outside it (a press on the graph view does not, as for the
  options card). It sits on the canvas after the graph overlay, so it shows and takes clicks above the graph. "Canvas paint" is the
  canvas's last `paint()`. While open it refreshes once a second (`AboutCard::statsWanted`), not on edits. Not in the `curvy` Python module
  yet (`SystemStats` is plain data, ready for it).
- Review fix-up (2026-12-12, after S2): the Timeline panel is titled "Frame range"; `panel.activity` / `panel.preview` / `panel.xsheet`
  removed, `panels.<id>` expands what it shows; the top bar's amber dot after the document name while there are unsaved changes; the
  toolbox's buttons follow `CommandRegistry::onChanged`; a missing `aboutCard.newui` / `toolDock.newui` is an Activity log error.
- The Document panel's Memory section is gone; `DocumentStats` keeps the document's counts, the process memory moved to `processMemoryBytes()`.

- `Resources/workspace.newui` `topBar`: replace the five text toggles (`toolbarToggle`, `propertiesToggle`, `scriptsToggle`, `graphToggle`,
  `timelineToggle`) with `ToolbarButton`s: `toolButton`, `colorButton`, `viewButton`, `panelsButton`, `scriptsButton`. Keep `appLogo`, `appName`,
  `documentName` (add the unsaved mark), `topBarSpace`. The old names are looked up in `workspacecontroller.cpp` (around line 507:
  `toolbarToggle`, `propertiesToggle`, `timelineToggle`), `graphcontroller.cpp:180` (`graphToggle`) and `scriptingcontroller.cpp:437`
  (`scriptsToggle`); they subscribe with `onClick += [this]...`, so the new buttons use `connect` instead.
- **Drop-downs** are the existing popup menu (`PanelsController::presentMenu`, `PanelMenuEntry`; today's Panels button already uses
  `showPanelsMenu` this way) anchored under the button. Every entry runs a
  registered command (`view.toolbar`, `view.graph`, `view.timeline`, the panel toggles, script commands), so the key map, the palette and the rings
  reach the same things.
- **View button:** Toolbox / Graph / Timeline as check entries with their keys.
- **Panels button:** each right-dock panel as a check entry (the list `PanelsController` already builds for today's Panels button), plus Reset layout.
- **Scripts button:** recent scripts (new: a short list in the settings file), Run..., Script editor and Console as check entries, Open scripts folder.
- **Logo:** an About card: versions (curvy, newui, jitnodes commits; Python), app and artwork memory, shapes / points, last cook, frame time,
  threads and running tasks, Copy to clipboard. The Document panel's debugging Memory section moves here.
- Tests: a GUI script per drop-down (opens, a check entry toggles its panel, Esc closes); unit test of the About numbers source.

### S2. Current tool button (WR-15)

**Built 2026-12-12**. What differs from the list below:
- `toolButton` (a `ToolbarButton` before `viewButton`, from `docs/mockups/shellTopBar.html`) shows the tool's icon (`toolIcon()`, the toolbox's
  table; the trace tools have none) and title; `WorkspaceController::showCurrentTool` sizes it to the name. No caret.
- `Settings::toolUsage` (the `toolUsage` group, tool id to count), `useTool(id)` (counts every `onCurrentChanged`, whatever chose the tool:
  a key, a ring, the toolbox, a script) and `mostUsedTools(n)`. A count below 0.01 is dropped. A tool change writes nothing to disk: the next
  settings save carries the counts, at the latest the one when the window closes.
- The drop-down lists 5 to 8 tools (`kToolMenuLeast`, `kToolMenuMost`): the most used that are built, filled up from the toolbox's order
  while there is no habit yet; the current one ticked, each with its key. "All tools..." opens the palette with "tools" already typed
  (`chooseCommand`'s new `search` argument), which lists the commands of the Tools category.
- Not in the `curvy` Python module.

- Shows the current tool's icon and name; follows `ToolRegistry::onCurrentChanged`.
- Usage counts per tool in the settings file (`Settings`, saved like the snap flags); each choice adds 1 and multiplies the others by 0.98, so the
  list follows recent habits. The drop-down lists the top 5-10 with their keys; "All tools..." opens the command palette on the Tools category.
- Tests: counting and decay (unit), the drop-down picks a tool (GUI).

### S3. Colour button (WR-16)

**Built 2026-12-12**. Owner's choices (chat, 2026-12-12): the next shape's colours live in the settings file; a brush's
outline takes the stroke colour; the card is a new `FillStrokeCard` over the existing `ColorPickerCard`, which stays as it is. What was built:
- `colorButton`, a placeholder in `docs/mockups/shellTopBar.html` (after `toolButton`, 46 x 28) spliced into `workspace.newui` by hand;
  `ColorButton` (`include/curvy/ui/swatches/colorbutton.h`, a painted `newui::Control`) takes its place (`takePlaceOf`). `ColorChip` is what
  one circle shows: a colour, none (light, a red line through it) or mixed (split: the first shape's and the first that differs).
- `Settings::nextFill` / `nextStroke` (`std::optional<newui::Color>`, file group `nextShape`, "#RRGGBBAA" or "none"; defaults none and black,
  so drawing looks as before). The Pencil takes both; the Paintbrush and a pressure or input-asset Pencil fill their outline with the stroke
  colour (the fill colour when the stroke is none, else black); Scatter keeps its shape's colour. No other drawing tool is built yet.
- `SketchDocument::shapeColor` (read at the current time), `shapesAmong` (the shapes among selected nodes, each once; a selected layer or
  group stands for every shape inside it), `setShapesColor` (one undo step), `setShapesColorLive` (a picker drag, committed at its end) and
  `swapShapesColors`. "None" is `visible` 0; a colour makes the fill or stroke node where a shape has none.
- Review fixes (WR-23, 2026-12-12): the colour goes in through `GraphDocument::writeGraphFloat` (the rule of `setGraphFloatLive`: a keyed
  colour, or any while auto-key is on, gets a key at the current time); a colour set from the card unties the part from a linked swatch
  (`swatchlinks::untie`, which the Node panel uses too); the shape lookups are free functions (`shapeOf`, `findInShape`, `shapeChainOf` in
  `selectionmodel.h`) instead of a `SelectionModel` made per node.
- `FillStrokeCard` (`docs/mockups/fillStrokeCard.html` -> `Resources/fillStrokeCard.newui`: title, x, Fill / Stroke tabs, None, Swap) with a
  `ColorPickerCard` under it (swatches shown, hex shown); a `SubView` owned by the canvas, closed by its x, Esc or a press on the canvas.
  Fix-up 2026-12-13: the tabs paint the fill disc and stroke ring (`ColorChipTab`, the button's painting shared), a separator follows them,
  None and Swap are icon buttons at the right edge (`icons/color-none.svg`, `icons/swap-colors.svg`); hover text on the hint bar.
- `ColorController` (`newui::Controller`, owned by the root view) follows the selection and `onGraphChanged` (so undo), applies the card,
  and registers `card.color`, `card.stroke` (open the card on that tab; again closes it) and `color.swap` (X on the canvas).
- The next-shape colours are not in the `curvy` Python module (scripts set a shape's colours with `doc.set_fill` / `set_stroke` already).
- Tests: `tests/test_colorbutton.cpp` (unit), `tests/gui/test_curvy_colorbutton.py` (card opens under the button, None and the wheel edit the
  fill as one undo step each, the Stroke tab, a selected layer colours the shapes inside it, X).

- Two circles: the fill disc in front, the stroke ring behind; "none" drawn crossed out; a mixed selection split.
- Shows the selection's fill and stroke, read from the fill and stroke nodes of the selected shapes; with nothing selected, the colours the next
  shape gets (where those defaults live today: check `FreehandTool` / settings).
- Click opens the existing `ColorPickerCard` anchored under the button, with Fill / Stroke tabs and Swap. Suggested key X swaps fill and stroke.
- Replaces the `card.color` / `card.stroke` placeholder commands: register them for real here, so the Object ring's Color and Stroke slots
  (now data in `Resources/rings.json5`) work too (part of WR-03).
- Tests: the chips follow selection and undo (unit); the card edits the fill (GUI).

### S4. Toolbox (WR-17)

**Built 2026-12-12**. Owner's choices (chat, 2026-12-12): the tool set of `shell.html` plus Dimension and Scatter, which are
built; the left dock is exactly the toolbox's width and its divider does not drag; it shows by default (`Settings` default for the left dock).
- `docs/mockups/toolDock.html` now has that list and `shell.html`'s sizes (28 px buttons, 72 px wide); `Resources/toolDock.newui` is
  regenerated from it, with theme roles for the two colours added by hand. `leftAreaBody` lost its padding in `workspace.newui`.
- `Toolbox` (`include/curvy/ui/tools/toolbox.h`): a `SubView` that loads `toolDock.newui`, owned by `leftAreaBody`; `onChosen` and `onHover`
  are Delegates, `WorkspaceController::bindToolbox` runs the command, says the hint and follows `ToolRegistry::onCurrentChanged`.
- The tools with no command got planned `tool.*` commands (Direct select, Pen, Scissors, Eraser, Shape builder, Eyedropper, Lasso, Artboard,
  Rotate, Scale, Reflect, Hand, Zoom), so the palette and the Keyboard page list them too.
- newui has no tooltips: the "not built yet" note goes to the hint bar while the pointer is on the button (as the swatch strip does), and goes
  when it leaves unless something else was said since. A planned tool's button is disabled (dimmed icon, no click).
- The current tool is marked with the `ToolbarButton`'s checked look, not `shell.html`'s amber border (no style for it yet).
- newui: `Splitter::setResizable`; curvy: `PanelsController::setDockFixedSize`.
- New icons: `tool-dimension.svg`, `tool-scatter.svg`.
- Tests: `tests/test_toolbox.cpp`, `tests/test_dock.cpp` (a fixed area; the sizing tests now free the left area first), newui
  `Splitter.ANotResizableDividerIgnoresAPressAndShowsTheArrow`; GUI `tests/gui/test_curvy_toolbox.py`; `test_curvy_dock.py` follows the new
  left dock, and `test_curvy_graphview.py` starts with the toolbox hidden (its points were measured without it).

- Convert `docs/mockups/toolDock.html` (already a converter-ready mockup; `Resources/toolDock.newui` exists and is unused) into the left dock.
- Each button is its tool's command; built tools enabled, planned ones disabled with the "not built yet" tooltip, as the planned commands do. The
  current tool is highlighted.
- Tests: GUI click selects the tool; a planned tool says it is not built.

### S5. Scrub HUD (WR-18; corrects WR-02)

**Built 2026-12-13.** Steps 0-2 (committed): DG-24's parameter tags editable from the Node panel's tag field as `<param>.<tag>` words;
`include/curvy/document/scrubtags.h`, the scrub tags and the per-part list; `ShapeGeometry::partAt` and `CanvasView::partAt`. Step 3
(2026-12-13): `SelectScrub` (`ui/tools/selectscrub.h`, owned by `SelectTool`): 150 ms rest, dashed amber part, chip, fixed-slider card placed
so its thumb lies under the pointer where the key went down (moved only as far as needed to stay inside the canvas, then fixed); the key claim goes newui `UIInputManager::keyClaimed` -> `CommandsController::canvasClaimsKey` ->
`Tool::claimsKey`; `SketchDocument::setScrubValueLive` / `setScrubValue`; Python `doc.scrubs` / `doc.scrub`. Owner decisions (still open
items 2 and 3 below): display variant 1, the fixed slider; hints Full or Keys only (`Settings::scrubHints`) plus a separate on/off
(`Settings::scrubKeys`), both Select tool options. Not done: the chip does not hide when the pointer leaves the canvas without a move on it
(no leave event); scrubbing does not select the shape (main's HoldScrub did); the Node panel does not warn of two parameters with one key.
Extra tags beyond the plan: `scrubName`, `scrubRange:<lo>,<hi>`, `scrubRate:<step>` (opacity's `unit:0.01` stays
the Node panel's drag step).
Review fixes (2026-12-13, WR-24): the travel follows `Settings::scrubAxis` and `scrubSensitivity` as v1's `scrubTravel` did
(`SelectScrub::travel`: sensitivity / 100 times x, or -y on the vertical axis, so up is more); the axis's default is now Horizontal (owner's
decision; a settings file keeps what it stores). The pointer is hidden while scrubbing and put back where the key went down when the scrub
ends: release, Esc, another tool, the canvas losing the keys (`CanvasInputController` cancels on `onLostFocus`) or the tool going (its
destructor). It goes through newui's new `UIInputManager::hidePointer` / `showPointer` (balanced: a second hide or an unmatched show does
nothing) and `pointerScreenPosition` / `setPointerScreenPosition`; GUI tests ask the app through the automation command `pointer`
(`App.pointer()`), as Windows also hides the pointer while a person types. GUI OK: scrub 6, keyboard 28, canvasselect 15.

Port of main's `HoldScrub` onto v2's graph, with the changes the owner chose.

- **When the chip shows:** the Select tool only, after the pointer rests 150 ms on a part. The part is the outline (within half the stroke width
  plus a tolerance) or the fill of the shape under the pointer. `CanvasView::shapeAt` gives the shape; it needs a part (outline / fill) test next
  to it. The part is outlined dashed in amber; the chip, beside the pointer, names the part and shows its keys.
- **Key rule:** while the chip shows, a key that is one of its keys starts a scrub and does nothing else. Otherwise the key goes to the key map as
  usual. So the chip must be hidden whenever its keys should not scrub (another tool, a text field focused, a ring open, the pointer off the shape).
- **Scrubbing:** hold the key and move sideways; the control is placed where the key went down and does not follow the pointer; the value comes
  from `ScrubDrag` (the plain class CQ-07 split out of `NumberScrubber`). Shift snaps. Release: one undo step. Esc: the value goes back. A
  keyframed parameter gets a key at the current frame (as the panels do); a parameter driven by an expression is skipped and the chip says why.
- **Which numbers: parameter tags.** jitnodes parameters already carry tags (declared by the node type, or added by a person and saved as `ptags`),
  and editors already read `group:`, `kind:color`, `channel:` and `unit:<step>`. Add:
  - `scrub:<key>` on a float parameter: scrub it with that key. Range from `floatMinimum` / `floatMaximum`, speed from `unit:<step>`, optional
    `snaps:1,2,4,8` for Shift.
  - On a `kind:color` group: `scrub:H` hue, `scrub:S` saturation, `scrub:B` brightness (the channels are converted together); `scrub:O` on the alpha
    channel.
  - Declared defaults: stroke width W, stroke opacity O, stroke colour H; fill opacity O, fill colour H and B (main's set); live shapes their own
    (Star: P points, R inner radius). A person adds more with the Node panel's tag field.
- **Which nodes:** the hovered part picks them from the shape's chain: the outline shows the stroke nodes' tagged parameters, the fill the fill
  nodes'; the shape's own nodes (generator, transform) show on both. Two parameters with one key in one context: the one later in the chain wins,
  and the Node panel warns.
- **Check first:** DG-24's leftover says user-added parameter tags are not saved, but jitnodes writes `ptags`. Find out whether curvy drops them,
  because person-added scrubs depend on it.
- Tests: tag parsing and the part's parameter list (unit); a scrub is one undo step, Esc restores, Shift snaps, B with and without the chip (GUI).

### S6. Layers panel (WR-19)

**Built 2026-12-12 as the Outline panel**. Owner's choices (chat, 2026-12-12): reuse the v1 graph tree's design
(`docs/mockups/graphTree.html`, main's `GraphTree*` classes) instead of a new layers list, with its Document / Flow switch, and call the panel
Outline; the eye is the object's bypass; lock honours `ObjectNode`'s `locked` parameter in picking; the active layer lives on the
`SelectionModel` and is saved with the view. What was built:
- `docs/mockups/outlinePanel.html` -> `Resources/outlinePanel.newui`: Document / Flow, a filter field, the tree, Layer / Group / Delete
  buttons, a status line. No thumbnails, no colour tags, no rename or drag to reorder yet; no parameter box (the Node panel has it).
- `OutlinePanel` (`include/curvy/ui/panels/outlinepanel.h`, a `Panel` in the right dock, `panels.outline`) and `outlinetree.h`: the rows are
  built from the graph on every `onGraphChanged` (so undo) and selection change, keeping which rows were open. Document: layers top first,
  their groups and shapes (`SketchDocument::itemsOf`, the merge's inputs), a shape opening to its chain (`SelectionModel::chainOf`, now
  public); a colour chip from the shape's fill (else stroke). Flow: from the render node down through each node's inputs, into each
  object's network; a node met again is a `->` link row. The filter keeps the rows above a match, dimmed.
- The eye: `setObjectVisible` bypasses the layer or group (one undo step "Hide Layer" / "Show Group"); with no input a bypassed object cooks
  to nothing, so it is not drawn and not picked. The lock: `setObjectLocked` (the `locked` parameter, "Lock Layer"); `SelectionModel::
  isShapeKeyLocked` makes `pickShapeKey`, `selectShapeKey` and `selectShapeKeys` pass over its shapes (click, marquee, Select by); a row
  click, the graph view and scripts still select them.
- The active layer: `SelectionModel::activeLayer` follows the primary's layer, `setActiveLayer` picks one; Freehand draws into it (after an
  entered group); `ViewState::activeLayer` saves it in the file's view section. Amber bar on its row.
- newui: `TreeView::onRowPressed`, a query asked before a press selects, so the eye and lock take the press without selecting the row.
- Commands `outline.newLayer`, `outline.newGroup`, `outline.delete`. Python: `Object.visible`, `locked`, `items`; `Selection.active_layer`.
- Tests: `tests/test_outline.cpp` (unit), `tests/gui/test_curvy_outline.py` (row click, eye, lock against a canvas click, Layer button).

Plan as written before it was built:

- A right-dock `Panel` (as `DocumentPanel`, `TransformPanel`): layers, groups and shapes as one tree, each row with a colour tag, thumbnail,
  visibility, lock and child count; a filter field; New layer / New group / Delete buttons. Design: `shell.html` and `structure.html` view 1;
  main's `LayersPanel` / `LayerTree` for behaviour (visibility, lock, expand, colour tag, rename).
- It is a view of the graph: a layer or group row is an ObjectNode subnet (tag layer / group), a shape row is its node. Rows follow graph changes
  and undo; a click selects through the `SelectionModel`; selecting on the canvas highlights the row. The active layer (where new shapes go) is
  amber; a click on a layer row makes it active.
- The tree is newui's `TreeView` / `TreeController` (`newui/controls.h`, around line 2683); anything it lacks (drag to reorder, per-row
  icons for eye and lock) is added in newui, not around it.
- Tests: rows follow add / delete / undo (unit); visibility and lock toggle, click selects (GUI).

### S7. Graph preview double-click (WR-20)

**Built 2026-12-12**. `GraphPreview` handles the double-click itself (the preview is a child, so the event never reaches
`GraphView`) and raises `GraphView::onCloseRequested`, the request Tab makes; `GraphController` answers it by hiding the graph, which is what
`view.graph` does while the graph shows. Tests: `GraphOverlayTest.aRealDoubleClickOnThePreviewHidesTheGraph` (real window messages; a single
click does nothing) and `test_double_click_on_the_preview_returns_to_the_artwork` in `tests/gui/test_curvy_graphview.py`.

- In `GraphView`, a double-click on the `graphPreview` overlay runs `view.graph` (hide the graph, back to the artwork).
- Test: GUI double-click returns to the canvas.

### S8. Middle of the top bar (WR-21)

- A mode button after `documentName` with a drop-down: Automatic (the default: the strip while something is selected or a drawing tool is
  current, the recent documents otherwise), Context strip, Path and search, Recent documents. The choice is saved in the settings file.
- **Context strip:** one line for the current tool or the selection, as `NumberScrubber`s and toggles. With a selection: name, kind, X/Y/W/H,
  angle, then the parameters tagged `scrub:` (the same list S5's chip uses, so build that list once). A drawing tool: its main options (the same
  `ToolOption`s as its options card). Nothing selected: the next shape's look. Fields that do not fit are dropped from the right, never wrapped.
- **Path and search:** the isolation path (document > layer > group; in the graph, the subnet path), each step clickable to go up; a search field
  that opens the command palette and also finds layers and shapes by name.
- **Recent documents:** a custom view (not standard buttons) that paints snapshots newest first and magnifies them like the macOS dock while the
  pointer moves over it (up to 2x, falling off with distance, neighbours pushed aside), drawing below the bar; the one under the pointer is named
  with when it was last saved. Current: amber outline; unsaved: amber dot. A click opens that document; + is New / Open; the caret lists all
  recent documents. Needs: a small PNG snapshot saved in the `.curvy` file at save time (FF-01's
  writer). The settings have only the list's length (`Settings::recentLength`, 10), not the list: add the list (paths, newest first, saved in
  the settings file and filled by Open and Save As), which also gives the caret's "all recent documents". The workspace holds one document at a time
  (`WorkspaceController::document_`), so a click opens the document in place of the current one (asking to save first); the blue "open" dot
  only matters if several open documents come later.
- Tests: the mode is saved and restored; the strip follows selection and tool (unit); magnification and click-to-open (GUI).

#### S8 stages (planned 2026-12-13, restructured 2026-12-14)

**Owner, 2026-12-14:** the context strip is held off (tracker WR-33, Deferred). X, Y and the angle live in a transform node, Object or
Local, and the strip must not become a second source for them; the draft is `docs/mockups/contextStrip.html` and the strip's notes are kept
below under "Deferred". Automatic goes with it until the strip returns. What is built now: the mode button with Path and search and Recent
documents, in three stages, one commit each, in this order. Each stage is a mockup first (`docs/mockups/shellTopBar.html` grows the middle;
converted with `html-mockup-to-newui`, never hand-written), then code, unit tests, a GUI script, and the docs (`docs/architecture.md`,
`docs/command-index.md` for any new command, `docs/py-curvy-module.md` for anything scripts reach).

Decided before stage 1 (2026-12-13): no extra top-bar buttons (Still open, item 1); the mode button uses `shell.html`'s icon (item 4).

**Stage 1 (WR-21 and WR-29): the mode button, the middle, and path and search.**
- `Settings::topBarMiddle` (Path and search, Recent documents; the default Recent documents), saved in the `workspace` group; reset with the
  Workspace page.
- The mode button after `documentName` with its drop-down (the two modes, the current one ticked), and `TopBarMiddle` (`SubView`, owned by the
  top bar, in the place `topBarSpace` holds now) that shows the chosen middle. Stage 3 fills Recent documents.
- Commands: `topBar.middle.path` and `topBar.middle.recent` to choose a mode (rings and hotkeys can reach them). Python: `curvy.settings`
  gains the mode, if the settings are wrapped by then.
- `PathAndSearch` (`SubView`, owned by `TopBarMiddle`). The path: document > layer > group from `SelectionModel::isolation()`; in the
  graph, the subnet path that `GraphCrumbs` shows. A click on a step goes up to it (`exitGroup`, or the graph's own way up).
- The search field opens the command palette (`CommandPaletteSession`) with the typed text, and the palette also lists layers and shapes by
  name. Choosing one selects it (and enters its group when it is inside one).
- Tests: the mode saved and restored; the path follows isolation and the graph; a click goes up; the palette finds a shape by name and
  selects it (unit). GUI: choose each mode from the drop-down; type a shape's name and choose it.
- Built 2026-12-14. The enum is `Settings::MiddleMode` (a view class is named `TopBarMiddle`); file key `workspace.topBarMiddle`, `path` or
  `recent`. `TopBarMiddleController` (a `Controller` the workspace makes) holds the mode, the commands, the drop-down and the path; the path
  is read again on each change event, never stored. `SelectionModel` gained `isolationPath`, `exitTo` (up several levels in one change) and
  `reveal` (select and isolate the group around), and Python `selection.isolation_path`, `exit_to`, `reveal`. The palette's rows for layers,
  groups and shapes come from the Outline's `outlineDocumentRows`, shown once something is typed. Unit: `TopBarMiddleTest`, palette and
  selection tests. GUI: `tests/gui/test_curvy_topbarmiddle.py`.

**Stage 2 (WR-30): the recent documents list and the snapshot.**
- `Settings::recentDocuments` (paths, newest first, at most `recentLength`), saved in the settings file and filled by Open and Save As.
  A path whose file is gone is dropped when the list is read for showing.
- A small PNG snapshot of the page, written into the `.curvy` file at save time (`SketchDocument::writeToFile`, the `meta` group; base64,
  since the file is json5). Read without loading the whole document. Curvy writes no PNG yet: use blend2d's PNG codec. Its longest side is
  256 px, the largest the hover preview shows (owner, 2026-12-14; see stage 3), so the preview never scales a snapshot up.
- Files without a snapshot (saved before this stage) show a plain page.
- Tests: the list's order, length and the dropped missing file; the snapshot written and read back, and a file without one (unit).
- Built 2026-12-14. Every successful Open and Save (not only Save As) puts the file first, made absolute, so the list is the files last worked
  on; a script's open or save does not (a batch run would fill it), though a script's `doc.save()` does write the snapshot. `recentLength`
  (Settings > Workspace, 0 to 50) caps the list; a lowered one trims it when it is next shown. The snapshot is rendered on the UI thread before
  the save task (`renderPageSnapshot` cooks the graph); a transparent page stays transparent in it, and stage 3 draws what goes under.
  `readCurvyFileInfo` parses only up to the end of `meta`. Code: `base/base64.h`, `document/pagesnapshot.h`, `Settings::recentDocuments`,
  `DocumentsController::onRecentDocumentsChanged`. Tests: `Base64`, `PageSnapshot`, `SettingsFile` recent documents, `DocumentsControllerTest`,
  `ScriptModule.saveWrites...`. No GUI script: nothing here is shown yet (stage 3 shows it).

**Stage 3 (WR-31): the recent documents view.**
- `RecentDocumentsView` (`newui::Control`, painted, owned by `TopBarMiddle`): the snapshots newest first, magnified like the macOS dock
  (up to 2x, falling off with distance, neighbours pushed aside), drawing below the bar; the one under the pointer is named with when it was
  last saved. The current document has an amber outline; an unsaved one has an amber dot.
- **Owner, 2026-12-14:** with the pointer over a snapshot, its preview animates up to its full size, never more than 256 x 256 (512 x 512
  was considered and judged too big). The aspect ratio is kept, so 256 is the longest side.
- A click opens that document in place of the current one (asking to save first, as Open does). + is New / Open; the caret lists every
  recent document.
- Tests: the magnification for a pointer position; which document a point picks (unit). GUI: move over the view, then click a snapshot to
  open it.
- **Owner, 2026-12-14:** + opens a menu with New... and Open...; the caret lists every recent document. Drawing below the bar uses a new
  newui feature, raised views (`View::setRaised`, newui README "Raised views"): a view that stays in its parent but is painted above the
  whole window, unclipped by its ancestors, and hit-tested first; `View::hitsAt` lets the see-through parts through. Tried first in
  `3rdparty/newui/examples/raised1.cpp`. In curvy: `RecentDocumentsView` (the strip, in `TopBarMiddle`'s layout) owns a raised,
  layout-ignored child that paints the magnified snapshots, the caption and the preview. Magnification as in `docs/dock-bounce-effect.txt`:
  a cosine falloff around the pointer, growing down from the bar, eased by a spring.
- **Built 2026-12-14:** as above (`docs/architecture.md`, "The recent documents"). Owner: each snapshot frame has rounded corners. Rest
  snapshots are 44 x 28 (the mockup's), magnified up to 2x; the rest row shows as many as fit in the middle, the caret lists them all. Unit
  tests in `tests/test_recentdocuments.cpp` (time text, dock geometry, the spring, rounded frames, the controller's list and menus, the
  dock's hit test below the bar); GUI script `tests/gui/test_curvy_recentdocuments.py`. newui: raised views with `test_raisedviews.cpp`
  and the `raised1` example.

**Deferred (WR-33): the context strip and Automatic.** Notes from the first stage 1 plan, kept for when it returns:
- Automatic picks the strip while something is selected or a drawing tool is current, else the recent documents.
- `ContextStrip` (`SubView`, owned by `TopBarMiddle`):
  - A selection: name, kind, X/Y/W/H, angle as `NumberScrubber`s, then the primary shape's scrub entries (`scrubEntries` in `scrubtags.h`,
    the list the chip shows, read through the document; the scrub set itself is `ScrubsController`'s, not `CanvasInputController`'s).
  - A drawing tool: its `ToolOption`s (the ones its options card shows).
  - Nothing selected: the next shape's fill and stroke (`Settings::nextFill` / `nextStroke`).
  - Edits go through the same document calls as the Node and Transform panels: one undo step per committed edit.
  - Fields that do not fit are dropped from the right.
- Open questions when it returns: X/Y and angle (Object or Local transform; recommended 2026-12-14: the strip shows name, kind, W/H through
  `DimensionEditor` and the scrub entries, and X/Y/angle stay in the Transform panel), the next shape's stroke width and "Into" layer (not in
  Settings), which tools count as drawing tools.

## Tracker

Run from the repo root. The ring designer's rows are WR-10 to WR-13 (stages 1 and 2 done 2026-12-11), so `projectTracker.py nextId WR`
should say WR-14; renumber if it does not.

```
python tools/projectTracker.py set WR-02 --appendNotes "2026-12-10: correction to the audit: hold-key scrubbing is v1 only (main's HoldScrub); v2 has the rings and the hint bar. Porting it is the shell plan's scrub step (docs/shell-plan.md S5)."
python tools/projectTracker.py add --id WR-14 --area "Workspace & rings" --item "Shell top bar: icon buttons (View, Panels, Scripts drop-downs), logo About card with system stats (docs/shell-plan.md S1)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-15 --area "Workspace & rings" --item "Current tool button with the most used tools (usage counts in settings) (S2)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-16 --area "Workspace & rings" --item "Colour button: fill / stroke circles following the selection, opens the ColorPickerCard; card.color / card.stroke built (S3)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-17 --area "Workspace & rings" --item "Toolbox in the left dock from toolDock.html (S4)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-18 --area "Workspace & rings" --item "Scrub HUD: hold-key scrubbing of parameters tagged scrub:<key>, chip in the Select tool, chip keys win (S5)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-19 --area "Workspace & rings" --item "Layers panel in the right dock: layers, groups and shapes as a tree of the graph (S6)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-20 --area "Workspace & rings" --item "Graph view: double-click the preview returns to the artwork (S7)" --status "Not Started" --notes "2026-12-10: planned." 
python tools/projectTracker.py add --id WR-21 --area "Workspace & rings" --item "Top bar middle: mode drop-down (context strip, path and search, recent documents with dock-style snapshots) (S8)" --status "Not Started" --notes "2026-12-11: planned." 
```

