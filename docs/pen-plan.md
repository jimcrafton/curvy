# Pen and Direct Select plan (PI-24 to PI-28, with DG-40)

Status: **decided 2026-12-27 (section 6).** Written against curvy `v2` at `6204b17`. A working brief for
Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session. Tracker rows PI-24 to PI-28 and DG-40
(section 8); PI-02 ("Pen tool and direct select") is this plan.

## 1. What there is

- **Paths hold Bezier curves already.** jitnodes geometry has cubic primitives (`PrimKind::cubic`: anchor, out handle, in handle, anchor,
  ...; `cubicSegments`), and transform, wrangle and noise move handles with their anchors. A drawn or imported path is a **`geometry`
  node** (the geometry stored in the node): SVG paths, PDF shapes, text converted to outlines, baked freehand. Live shapes (rect, ellipse,
  polygon, star, line, text) are generator nodes; a fresh freehand stroke is a fitCurve with its samples.
- **Nothing edits points yet.** No Pen tool, no Direct Select. Local Select mode (DG-38/39) transforms whole shapes; ED-06 handles resize
  live shapes.
- **The design is mocked:** `docs/mockups/pen.html` (the owner's test bench: pen gestures, hover badges, Direct tool, the point ring,
  freehand re-fit, pressure, the context HUD, one drag one undo step). Its "how it works" notes are part of this plan, except where
  section 2 says otherwise (it imagines a `bezierPath` node with anchors as parameters; curvy already has the `geometry` node).
- **DG-40** (object-transform-plan.md): a jitnodes `edit` node storing per-point offsets by point index over its input, keyable,
  warning when the input's point count changes.
- **Keys:** P and A are free on the canvas (taken only in the Trace context). Freehand is B, Select V, the ring Space.

## 2. The model

- **A path is a `geometry` node with cubic primitives.** Each anchor carries a point attribute `ptype` (corner, smooth, symmetric) so the
  tools know how handles move; handles are the in-between points. No new path node.
- **Where a point edit goes**, following the Object / Local and Draw / Animate rules of DG-38/39:
  - **A path (geometry node), drawing:** the edit changes the stored geometry, one undo step per drag.
  - **A live shape or a text, or any input that is not a stored path:** the edit goes to an **`edit` node** (DG-40) after it, so the
    shape stays live (its parameters still work and the offsets ride on top). "Make path" bakes it into a geometry node when wanted.
  - **Animating** (the Animate workspace, or auto-key on): point edits go to an `edit` node as **keyed poses** (all the edited points'
    offsets at that time), interpolated between keys: point animation, as Moho's point keys or After Effects' path keys. A path's stored
    geometry stays the rest pose.
- **A fresh freehand stroke** (fitCurve with its samples): Direct Select bakes it to a path first (one undo step with the edit, a hint
  says so), since its fit would move the points again (decision 4).
- **Point selection** is the tool's state (which path, which anchors and handles), saved with the view like the object selection; it may
  span several paths.

## 3. Rules

- One drag, one undo step: snapshot on touch-down, commit on release only if something changed (as everywhere).
- The point count of a path changes only by the point operations (add, delete, cut, join); moving points never changes it.
- An `edit` node whose input's point count changed since the edits were made shows a warning and applies offsets only where they still fit
  (by index, up to the smaller count); the node panel offers Clear.
- Hover badges say what a click will do (pen.html): close, continue, add point, delete point, convert.
- UI classes are views; no Win32 in curvy (checkNoWin32). Tool keys are taps; hold-key scrubs work as elsewhere.

## 4. Steps

### PI-24 Direct Select on paths

- **Direct Select tool (A):** click an anchor to select it (its handles and its neighbours' handles show); Shift adds or removes; drag on
  empty canvas marquees points (across paths); drag an anchor or a handle (smooth keeps the opposite handle's direction, symmetric its length
  too, corner moves one); drag a segment to bend it (the curve follows the pointer, both handles adapt); arrows nudge selected points (Shift
  ten times); Delete removes selected points (the path stays joined; a path left with fewer than two anchors is removed).
- Alt-drag a handle breaks it (makes the anchor a corner); Alt-drag a corner anchor pulls handles out of it.
- Shapes that are not stored paths show a hint "a live shape: points go to an edit node (PI-27)" until PI-27; their points can be seen but
  not moved before then.
- **Context HUD** (as pen.html, the node box when points are selected): X / Y of the selection (typed or scrubbed), the point type, the
  handle lengths, the path's size.
- `ptype` written when tools make paths (SVG and PDF import: corner where the handles are not in line, smooth where they are); Python
  `Path.points` (anchors with handles and type), `Path.set_point(i, ...)`.

**As built** (2026-12-28).

- **How a path is stored.** One jitnodes `geometry` node holds a `Geometry` in its `geometry` parameter: a primitive per subpath, all with the
  node's shape key, so inner ones cut holes. A primitive is a polyline (its points are the anchors) or cubic (anchor, out handle, in handle,
  anchor ...: 3n+1 points open, 3n closed, where the last segment ends at the first anchor). A straight segment of a cubic primitive has its
  handles at a third and two thirds. An edit puts a new `Geometry` in the parameter; `snapshotGraph` before and `commitGraphEdit` after make the
  undo step, which shares every unchanged node.
- **Stored paths** are the shapes whose chain starts with a `geometry` node followed only by transforms, looks and brushes
  (`storedPathOf`): drawn and imported paths, texts converted to outlines, `doc.to_path`. **Not stored:** the generators, a text, and a freehand
  stroke that goes through an input asset (there is no `fitCurve` node: the asset does the fitting, over the raw samples). Those show their
  anchors hollow; what a drag, nudge or Delete does to them is PI-27's.
- **`ptype`** is an int32 point attribute (0 corner, 1 smooth, 2 symmetric), written by the SVG and PDF readers (`geometryOf`) and Convert to
  outlines / `to_path` (`outlineToKeep`), and by the first edit of a path without it. In line is within about a degree, equally long within 1
  percent. A path of straight lines only has none: all its anchors are corners.
- **Anchors have numbers**, counted through the subpaths, not point indices: a polyline that gets a handle becomes cubic, which moves every
  point index. The selection, the saved view and Python use the numbers. Other point attributes stay with their anchors.
- **Code:** `document/pathpoints.h` (anchors, handles, the handle rules, writing back), `document/pathediting.h` (`pathShapeOf`, `PathPicker`: what
  is under the pointer, `PathEditSession`: one step per edit, `deletePathPoints`), `ui/tools/directselecttool.h`. The point selection is
  `SelectionModel::points()`.
- **The context HUD is the tool's options card** (it stays open, or the Tool Options panel): X, Y, point type, In handle, Out handle, Show every
  handle, and the count. The path's size is not in it (Transform panel).
- A click on a fill shows the anchors of its path. The selected points' shape objects are the selected items, so the panels follow.
- Shift while dragging keeps anchors and handles to 45 degrees. While auto-key is on an edit is a pose (PI-27).
- Tests: `PathPointsTest`, `DirectSelectTest`, `tests/gui/test_curvy_directselect.py`.

### PI-25 The Pen tool

- **Pen (P):** click for a corner point, drag for a smooth point (the drag pulls the out handle, the in handle mirrors it). Shift keeps 45°,
  Alt breaks the handle while placing (a cusp), hold Space to move the anchor being placed. Click the first point to close; Enter, Esc or
  another tool ends an open path; Backspace while drawing removes the last point.
- **Continue and edit with the pen:** hover the end of an open path to continue it; hover a segment of a selected path for "add point"
  (a click adds an anchor that keeps the curve's shape); hover an anchor for "delete point" (keeps the path joined); Alt over an anchor
  converts it (corner ⇄ smooth).
- The new path is a shape object (Path › Fill / Stroke, with the current fill and stroke), in the current layer, as the other shape tools.
- A rubber band shows the next segment while placing; the hint bar and badges as pen.html.

**As built** (2026-12-28).

- **What is drawn stays in the tool** (`PenTool`, `ui/tools/pentool.h`; anchors in document coordinates) until the path ends, then goes into the
  document once: a new shape object "Path 1" (`SketchDocument::addPath` with `PathPoints`; `drawingTarget`, `nextShapeLook`, as the shape
  tools), or more of a stored path (`extendPath`). So there is one undo step ("Add Path", "Continue Path", "Close Path", "Join Paths"). Undo
  while drawing goes to the tool first (`Tool::stepDrawing`); redo does nothing then.
- **What ends it:** Enter, Esc, a double-click, another tool, closing or joining, a switch to Camera view or parallax, and any command that is not a
  `tool.`, `view.` or `ring.` one or undo / redo (`Tool::finishDrawing`), so a save has the path in it. A second Esc clears the selection.
- **Point work** on `PathPoints`: `insert` (splits the cubic: smooth; on a straight segment a corner, which stays straight; a symmetric neighbour becomes
  smooth, as its handles are no longer equal), `extend`, `close`, `join`, `reverse`. A new anchor takes other point attributes (`w`) from the
  anchor beside it.
- **Joining** keeps the path drawn from, with its look; the other's shape object goes. The two ends are joined by a segment, not merged. A new path
  that ends at a stored one becomes part of that one.
- **Which paths:** continue, join and convert work on any open end or anchor; add and delete only on selected paths, so drawing over other artwork
  is not caught by it. A selected live shape or text asks to become a path (PI-27); one that is not selected is drawn over.
- A drag on the anchor that closes or joins gives its in handle, mirrored from the pointer, as a drag on any new anchor does; its out handle stays.
- Once Alt has broken a handle it stays broken until the button is let go. Placed anchors snap as the shape tools do (Ctrl: not); handles do not.
- Not here: pressure on the anchors (pen.html stores it), and the pen's eraser end on a point (PI-26).
- Tests: `PenToolTest`, `PenJoin`, `PenPython`, `tests/gui/test_curvy_pen.py`.

### PI-26 Point operations and the point ring

- **Point ring** (Space over a point, or with points selected): Smooth S, Corner C, Symmetric Y, Delete, Add (a midpoint after), Cut,
  Close / Open, Reverse. Commands for each (`path.*`), in the Edit menu's Path submenu.
- **Cut** at an anchor splits an open path into two, or opens a closed one there. **Join** (Ctrl+J): two selected end points of one path
  close it, of two paths merge them into one path (one shape object; the second's fill and stroke go). **Average / align** selected points
  (horizontally, vertically, both).
- **Simplify** (removes anchors within a tolerance, keeps the shape) and **Smooth** (re-fits through the anchors) on a selection.
- The eraser end of a pen deletes the point it touches.

**As built** (2026-12-29).

- **The operations** are free functions of the document layer (`document/pathoperations.h`: `pathTargets`, `pathOperationRefusal`,
  `runPathOperation`, `joinPathEnds`, `cutPath`; `document/pathsimplify.h`: `simplified`, `smoothed`) on `PathPoints` and `PathEditSession`,
  which got `convert`, `smoothen`, `open`, `cut` and merging in `close` and `join`. Each is one undo step.
- **The commands** (`PathController`, `ui/workspace/pathcontroller.h`): `path.smooth`, `corner`, `symmetric`, `deletePoints`, `addMidpoints`, `cut`,
  `join` (Ctrl+J, canvas), `close`, `open`, `reverse`, `average`, `alignH`, `alignV`, `simplify`, `smoothPath`, and `path.closeOrOpen` for the
  ring's one slot. A command can say why it cannot run (`CommandRegistry::Entry::refusal`): the hint, the ring and the palette show it.
- **What they act on:** the selected points. Close, Open, Reverse, Simplify and Smooth path take the selected paths whole when no point is
  selected.
- **The Edit menu is new**: the top bar had none. `editMenuButton` opens Undo, Redo, the clipboard, Duplicate, Delete, Select all and the Path submenu
  (`PanelMenuEntry` has `children` and `enabled`).
- **Point ring** `ring.points`, context `overPoint` (Direct Select or the Pen current): S, C, Y, X, A, T, O, R. Its hub opens the Object ring. A
  point under the pointer is selected first unless it already is.
- **Convert:** Smooth and Symmetric keep the line of handles that are in line already; otherwise they go along the neighbours' direction, a
  third of the way to each. The same rule for the card's Point type, the Pen's Alt-click and `set_point(type=)`.
- **Cut:** the pieces after a contour's first are copies of the object (`duplicateItems`), each just above the original. The ends at the cut are
  selected, so Join puts them together again.
- **Join** merges ends within 1 pt of each other in the document. The first selected path stays, with its fill, stroke and place.
- **Align horizontally** puts the points on one horizontal line (their mean y), vertically on one vertical line.
- **Simplify** fits one curve over as many segments as stay within the tolerance (least squares, measured in the document). The ends of an open
  path, the first anchor of a closed one and corners that turn more than the angle stay. With points selected only those can go. The tolerance
  (`simplifyTolerance`, 1 pt) and the angle (`simplifyCornerAngle`, 30) are settings, set in Direct Select's card; changing one turns the preview on,
  which draws the result over the path and shows the count. Esc, another tool or the command itself ends it.
- **Eraser end** (`Tool::eraserDown`): Direct Select and the Pen delete the anchor it touches, selected or not, when the pen setting is Erase.
  Other tools say which tools erase.
- Tests: `PathConvert`, `PathSimplify`, `PathSmooth`, `PathOperationsTest`, `PathOperationsPython`, `tests/gui/test_curvy_pathops.py`.

### PI-27 The edit node: live shapes and point animation (DG-40)

- jitnodes `edit` node: per-point offsets by point index (anchors and handles), applied to its input; poses as keys (each key holds the
  offsets of the points edited at that time; between keys interpolated with the key's ease); a weight; the count check of section 3.
- Direct Select and the Pen's add / delete on a live shape or a text: the first edit puts an `edit` node after the generator (or reuses the
  last one in the chain), as Local mode does for transforms. Add and delete points on a live shape ask to make it a path first (they change
  the count).
- Animating (section 2): edits go to the `edit` node at the current time as a key; the timeline shows the node's pose keys like other keys;
  the rest pose stays the path's own.
- **Make path** (command, ring, Node panel): bakes everything up to the selected node into a geometry node (as Convert to outlines does).
- Fresh freehand (decision 4) and Python: `Shape.edit_points(...)`, `Shape.make_path()`.

**As built** (2026-12-29). It closes DG-40.

- **The node** is jitnodes' `edit` (`EditNode`, `3rdparty/jitnodes/docs/editNode.md`): offsets by point index, only of moved points, scaled by
  `weight` (0 to 1, keyable). Poses hang on an ordinary float parameter `pose`: the value of each key is the number of a pose the node holds, so
  times, eases, moving, copying, deleting, undo and saving are those of any key. A pose is immutable and held by handle, so snapshots share it.
  A point first edited at a later key rests in the earlier ones. Before the first and after the last key the pose holds.
- **Poses are on the base layer only.** Whatever animation layer is active, a pose key goes to the base; layers do not mix poses.
- **Where an edit goes** (`PathEdit`, `PathEditSession`): what only moves points goes to the path itself for a stored path while drawing, else to the
  edit node; what changes the count or the types always goes to the stored path itself, its rest pose. In the edit node an edit is a key with
  auto-key on, in the Animate workspace, and whenever the node has keys already; otherwise it is one offset for all times. **This replaces PI-24's
  "auto-key changes the path itself".** While drawing, a stored path with an edit node is still changed itself, under its offsets.
- **The edit node** goes right behind what makes the outline, before transforms and looks; the last one there is used again. With its weight at 0
  an edit is refused, with the reason.
- **Sharp corners:** a generator gives every corner two anchors on one spot, so that its count does not change with the corner radius. Curvy
  reads them as one anchor (`PathPoints::welded`), which moves them together, and Make path keeps one. A rounded corner has two.
- **The count check:** the count of the first edit is kept. When the shape has another one, the Node panel warns, the Outline marks the shape
  (a double-click selects it and says why) and the hint says so (`pointEditHint`); offsets apply up to the smaller count. Clear is in the Node panel.
- **Asking first:** add, delete, convert, cut, join, close, open, reverse, simplify and smooth on a live shape or a text ask "Make it a path?";
  yes makes the path and does the operation in one undo step. Average and Align only move points, so they do not ask.
- **Make path** (`path.makePath`: the Edit menu's Path submenu, the point ring M, the Node panel's button; `SketchDocument::makePath`): bakes the chain
  up to the selected node into a geometry node with `ptype`; for the shape object or a look, up to its last edit node. The keys of what is baked go. A
  text becomes outlines.
- **Fresh strokes** (through an input asset): a point edit makes a path of the stroke in the same undo step, and the hint says so.
- **The Node panel** has a points section (`PointsSection`, `docs/mockups/nodePanelPoints.html`): the edits and poses, Clear, the warning, Make path.
- **The timeline** shows the row "Poses" with its keys. It has no curve and is not in the Xsheet, as its values are no quantity. Handles set the
  ease from pose to pose.
- **Not here:** onion skin is not built, so poses do not show in it. Straight segments of a live shape have no handles to pull or bend, nor have
  those of a path while animating: the hint says so.
- **Python:** `Object.edit_points(indices, dx, dy)`, `Object.make_path()`, `Document.poses(node)`.
- Tests: `PointEditsTest`, `PointEditsPython`, `PenToolTest.aClickOnALiveShapeAsksToMakeItAPathFirst`, jitnodes' edit node tests,
  `tests/gui/test_curvy_pointanim.py`.

### PI-28 Snapping and point dimensions

- Anchors and the pen snap to other paths' anchors, segment midpoints and segments, and to guides and the grid (the artwork snapping of
  TC-19, which this step builds for points and shapes alike); smart guides line up with other anchors; Ctrl turns snapping off.
- Point dimensions (from CQ-07): the Dimension tool shows a selected segment's length and an anchor's angle, and typing changes them.

**As built** (2026-12-29). It closes TC-19.

**The Snapper before this step:**

- *What it snaps to:* the trace layer's shapes (corners, edge midpoints, centres, crossings, then edges), the artboards' rectangles, the
  perspective rig (vanishing points, fan, horizon) and the ruler guides. Never the artwork. There is no grid that snaps.
- *Order:* the nearest point target wins outright; else the nearest edge, over which a guide sets its own axis. An axis left free can line up
  with the x or y of a trace or artboard point (`align`).
- *Tolerance:* 8 pixels on screen (`Snapper::kPixels`), so 8 / zoom points. Every query scans every target.
- *What it draws:* a mark at the point by kind (square, diamond, ring, cross) and dotted lines to what it lines up with; no labels.
- *Who asks:* each tool has its own `Snapper` that reads `Settings::snap`. The tools that drag out a shape (`BoxDragTool`), the Pen, Select (a move and a
  pivot; its scale handles did not snap), the Artboard tool (move and resize), a camera's pan, and the trace tools (line, polyline, arc, rectangle, select,
  perspective). Scripts have `Document.snap_point`. Direct Select and the drag of a guide did not snap at all.
- *Off:* Ctrl held for a drag, the Trace ring's Snap (N) for all; its card (Shift+N) has a switch per kind.

**What was built:**

- **The targets** (`ArtworkSnaps`, `document/artworksnaps.h`), read from the cooked artwork, so through every transform: anchors, segment midpoints,
  places on a segment, the corners, edge midpoints and centre of each shape's box (a picture's too), texts' baselines and their ends. A polyline of
  more than 16 points is a curve drawn as lines (a live circle): only its real corners are anchors and it has no segment midpoints. Hidden objects are
  not in the cooked artwork; locked ones count only with "Locked artwork too" (off).
- **Order:** a guide as before; then the nearest anchor, corner, centre or baseline end; then the nearest midpoint; then an edge or a place on
  a path, whichever is nearer. A trace or artboard point stays the winner unless an artwork point is nearer. A single point goes onto a path before it
  lines up; a shape being moved lines up before it goes onto a path. The grid (TC-20, 2026-12-31; off by default, its distance in Settings) counts
  as a guide does, on an axis no guide in reach sets. It starts at the rulers' zero, and stays put while an artboard is dragged.
- **Smart guides:** on each axis the nearest anchor, corner or centre in line within reach, a solid line across both; their switch is their
  own. The dotted lines of trace shapes and artboards are as before.
- **Labels** at the point (`ui/tools/snapmark.h`): anchor, midpoint, on path, center, corner, baseline, aligned, and guide, edge, intersection, grid.
- **Who snaps now:** all that did, and Direct Select's anchors, Select's scale handles (one axis for a side, along the diagonal when proportional) and
  the drag of a guide. The tools share one `CanvasSnaps` (`ToolContext::snaps`), which knows what is in view; none in Camera view or with
  parallax on. The end of a handle dragged with the Pen or Direct Select snaps as an anchor does (PI-29, 2026-12-31), on its ray with Shift, but not
  to its own anchor. Not snapped: bending a segment, arrows.
- **Nothing snaps to itself:** a drag holds the targets as they were at its start (`SnapHold`) without the moved objects; of a path being edited the anchors
  that stay, and the segments between them, are targets.
- **Off:** Ctrl for the drag; `view.snapToArtwork` and `view.smartGuides` (View menu, Rulers ring A and S), the Snap card, all saved.
- **Point dimensions** (`document/pointdimensions.h`, drawn and typed through `DimensionOverlay`): with points selected the Dimension tool shows each selected
  segment's length, and with one or two anchors selected the angle and length of their handles, in place of the box's sizes. A typed or scrubbed value is one
  step ("Segment Length", "Handle Angle", "Handle Length") through `PathEditSession`, so an edit node on a live shape. Angles: 0 to the right,
  90 up. A length moves the segment's second anchor along the line between the two; a curve's length is solved for, and refused when its handles
  make it longer than that. Esc clears the points, then the selection.
- **Python:** `Document.snap(x, y, kinds, zoom, options)`; `SnapOptions.artwork`, `smart_guides`, `locked_artwork`.
- **Speed** (release build): 50,000 shapes with 675,000 targets and 125,000 segments: the index is built in 131 ms, when the document or the view changed
  and a tool asks; a lookup takes 0.002 ms (median), 0.012 ms (99 of 100), 0.04 ms at the longest, of the 2 ms allowed. The OXI manual was not on the
  machine, so its page was not measured.
- Tests: `ArtworkSnapsTest` (the index against a scan of every target; the speed), `SnapToolsTest`, `PointDimensionsTest`, `PointDimensionToolTest`,
  `ScriptModule.snapSaysWhatThePointerWouldSnapTo`, `tests/gui/test_curvy_snapping.py`.

## 5. Order

PI-24 → PI-25 → PI-26 → PI-27 → PI-28. PI-27 can come before PI-26 if point animation matters sooner.

## 6. Decisions (for the owner)

1. **Paths stay `geometry` nodes with a `ptype` point attribute**, rather than pen.html's `bezierPath` node with anchors as parameters.
   Every imported and baked path is already one, and the geometry is shared between undo steps; anchors as parameters would mean
   thousands of parameters on imported paths. Recommended: geometry nodes.
2. **Point edits on a live shape go to an edit node** (the shape stays live), with Make path to bake, rather than turning the shape into
   a path on its first point edit (Illustrator's way). Recommended: the edit node.
3. **Animating keys poses in the edit node** (point animation), while drawing edits the path itself. Recommended: yes.
4. **Direct Select on a fresh freehand stroke bakes it first** (with a hint), rather than refusing until it is baked (pen.html). Recommended:
   bake.
5. **Keys: Pen P, Direct Select A**, the point ring on Space over points, Join Ctrl+J. Recommended: yes.
6. **Handles show for selected anchors and their neighbours only**, not all of them. Recommended: yes, with a view option for all.

## 7. Not in this plan

The curvature pen (drawing without handles), booleans (TC-04, which needs point-level paths and comes after), width profiles on strokes,
shape builder, the knife and scissors tools, reshape by a lasso, perspective drawing on a grid.

## 8. Tracker

- New: PI-24 Direct Select on paths; PI-25 the Pen tool; PI-26 point operations and the point ring; PI-27 the edit node (DG-40, which it
  closes); PI-28 snapping and point dimensions (with TC-19). Ids checked with `nextId` on 2026-12-27 (PI-24 is next).
- PI-02: item "Pen tool and Direct Select (docs/pen-plan.md, PI-24 to PI-28)"; Done when PI-28 is.
