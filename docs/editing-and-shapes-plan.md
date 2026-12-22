# Editing basics and shape tools plan

Status: proposal, 2026-12-14, against curvy `v2` at `f337ac7` (shell plan S1-S8 and the scrub designer done). A working brief for Claude.
**The owner makes all commits: Claude never commits or pushes.** One step per session. Tracker: the editing steps are new rows (ED-*);
the shape tools are TC-01, split into rows as below.

## 1. Why now

The shell is finished, and the core (graph-only document, undo, parameter writes with keys, tools, rings, scrub keys, the Outline panel) is
proven. What is missing is basic editing on the canvas and anything to draw besides freehand:

- On the canvas a shape can be selected and moved, but not deleted (only the graph view deletes nodes), duplicated, cut, copied, pasted,
  grouped or restacked. `edit.delete`, `edit.duplicate`, `object.group`, `object.flipHorizontal`, `object.lock` and the four `arrange.*`
  commands are placeholders; `edit.cut` / `edit.copy` / `edit.paste` do not exist.
- `tool.rect`, `tool.ellipse`, `tool.polygon`, `tool.star` and `tool.line` are placeholders; jitnodes has `circle` (a polygon of `count`
  points, not curves) and `line`, and no rectangle, ellipse, polygon or star generator.

Editing comes first: the first thing anyone does after drawing a rectangle is delete, duplicate or restack it.

## 2. What there is to build on (read 2026-12-14)

- **Graph operations** (`GraphDocument`, `SketchDocument`), each one undo step:
  - `removeGraphNodes`, `copyGraphNodes(scope, ids)` / `pasteGraphNodes(text, scope)` (the graph view's copy and paste, as text),
    `groupNode` / `ungroup`, `moveGroup`, `reorderChildren` (layers and groups only: "shapes need their own reorder"),
    `addLayer`, `addGroup`, `itemsOf(parent)` (what a merge takes, bottom first), `SelectionModel::chainOf` (a shape's nodes).
  - `addCircle`, `addPath`, `addStroke` (a shape's chain: generator, then fill / stroke, wired into the object's merge on top).
  - `setObjectLocked` / `objectLocked` (layers and groups), `setObjectVisible`.
- **The selection:** `SelectionModel` (shapes, groups, layers; `activeLayer()`, where new shapes go).
- **Clipboard:** newui `ClipboardManager` (text), already used by the graph view (`graphview.cpp`, `readSystemClipboard`) and the point table.
- **Shape gestures already written for the trace layer:** `TraceRectTool` (drag a box; Shift square, Alt from the centre, the snapper with
  the square lock on its diagonal), `TraceLineTool`, `TraceArcTool`, `TracePolylineTool`, and `TraceDimensionTool`.
- **Tools:** `Tool` / `ToolRegistry`, the options card (`ToolOption`), the toolbox and rings light up when a placeholder command is registered
  for real, the context strip shows a drawing tool's options, `DimensionOverlay`, `Settings::nextFill` / `nextStroke`.
- **Scrub keys** come from `Resources/scrubs.json5` per node type, so a new generator gets its keys there.

## 3. Rules

`CLAUDE.md` ("UI classes are views", checkViewOwnership). State each new class's base and owner before writing it. Every document change
is one undo step, refused with a message (never a crash) when it cannot apply, and has a Python call. Graph view, Outline panel and canvas
follow every change (they listen to the document already).

## 4. Editing basics (ED-01 to ED-06)

What "an item" means here: a shape (its whole chain: generator, transform, looks), a group or a layer. A selection of several nodes of one
shape counts as that shape once (`shapeOf`). Locked items (or items in a locked layer / group) are not changed; the hint says how many were
skipped.

### ED-01 Delete

- `edit.delete` (Delete and Backspace on the canvas with the Select tool; the graph view keeps its own Delete for nodes).
- Removes each item: a shape's whole chain, a group's or layer's subnet (with what it holds). Expressions that referred to a removed node
  are left as they are and show their error, as the graph view does today.
- One undo step "Delete" / "Delete 3 shapes". The selection becomes empty.
- Document: `SketchDocument::removeItems(items)`.

### ED-02 Duplicate

- `edit.duplicate` (Ctrl+D): each item is copied into the same parent, right above the original, offset by the nudge distance (settings; 10 px
  default), and the copies become the selection. Repeating Ctrl+D after a move repeats that move (Illustrator's "transform again" behaviour):
  decided 2026-12-14, yes. When the copies just made are moved (and nothing else changes), the next Ctrl+D on them uses that move instead of
  the duplicate offset, and keeps it while Ctrl+D is pressed again; any other edit, a selection change or an undo forgets it.
- One undo step. Document: `SketchDocument::duplicateItems(items, dx, dy)` returning the copies.

### ED-03 Cut, copy, paste

- `edit.cut` (Ctrl+X), `edit.copy` (Ctrl+C), `edit.paste` (Ctrl+V: into the active layer, centred on the pointer when it is over the canvas,
  else on the view centre), `edit.pasteInPlace` (Ctrl+Shift+V: same position as copied).
- **Clipboard format:** text that starts with a marker line (`curvy-items 1`) followed by the items as `.curvy` fragments: each item's
  subnet with its looks and transform, using the native format's writer and reader (FF-01), so a paste survives a restart and works between
  two curvy windows. The graph view's node copy stays as it is (different content: nodes of one scope).
- Later, FF-02 adds an SVG copy of the same items to the clipboard for other programs; this step leaves room for a second format.
- Document: `copyItems(items) -> std::string`, `pasteItems(text, parent, dx, dy) -> items`.
- Built 2026-12-14: the fragment is the line `curvy-items 1`, then a json5 object with the items' box and each item's nodes as jitnodes
  clip text (the node format the `.curvy` file uses for its graph); the page, palettes and other document data are not carried. A swatch tie
  survives a paste only where the document has a swatch with that link and the same colour. Also `cutItems(items)`.

### ED-04 Group and ungroup

- `object.group` (Ctrl+G; the Object ring's Group slot): selected items that share one parent go into a new group in that parent, at the
  position of the topmost; items from different parents go into a group in the topmost item's parent (they move). New group selected.
- `object.ungroup` (Ctrl+Shift+G): the group's items take its place (existing `ungroup`, which needs the group's transform to be plain:
  otherwise bake the group's transform into each item's local transform first, or refuse with a message; decide at the step).
- Document: `groupItems(items) -> group`; `ungroup` as today.
- **Built 2026-12-14.** `SketchDocument::groupItems`, `moveItemsInto(items, parent)` and `ungroup` (`src/document/sketchgroups.cpp`, `sketchnodes.cpp`) carry each item across the change of parent with `carryItem`: a static change of space goes into the item's transform offset (AN-16): ungroup of G gives offset' = G x offset, into a group G (move into, or Group from another parent) offset' = G^-1 x offset; an animated one rewrites the item's values (rewriteTransform, with the group's key times), checked at every frame. Refused with the reason (the commands also log it): a group scaled to nothing, an expression across the edge (`Node::referencedNodes`), a value with an expression that would change, a failed check. No canvas command moves items into an existing group yet (`doc.move_items_into` in Python); the Outline panel's drag can use `moveItemsInto` later.

### ED-05 Arrange

- `arrange.bringToFront` (Ctrl+Shift+]), `bringForward` (Ctrl+]), `sendBackward` (Ctrl+[), `sendToBack` (Ctrl+Shift+[): within each item's
  parent merge; several items keep their order among themselves. The Object ring's Arrange ring works.
- Shapes need their own reorder (today's `reorderChildren` drops shapes): `SketchDocument::reorderItems(parent, order)` covering shapes,
  groups and layers, and `reorderChildren` becomes a use of it.
- The Outline panel's rows follow (and its drag reorder, if it has one, uses the same operation).

### ED-06 Move, scale and rotate on the canvas (added 2026-12-14)

Found during ED-02: v2's Select tool clicks, marquees and scrubs, but cannot drag a selection, nudge it or transform it with handles (TC-03
says Done, but that was v1). The owner decided handles come in this step too. `TraceSelectTool` already has all of it for the trace layer
(move with snapping, eight scale handles, a rotate knob, live preview, one undo step): reuse its gestures and handle geometry, not its
document calls.

- **Document:** `SketchDocument::transformItems(nodes, M, description)`: `M` is a matrix in document space (a move, a scale about a point,
  a rotation about a point). Each top item (read as removeItems reads them; locked ones skipped and counted) gets
  `values' = decompose(Pinv x M x P x values)`, where `P` is its parent's content-to-document matrix (as carryItem uses) and the offset stays
  as it is. A shape without a local transform gets one. Written at the current time the way the parameter writes are (keys: the current key
  changes, auto-key adds one; unkeyed: the value). A value driven by an expression refuses with the reason. A matrix that cannot be held
  (scaled to nothing) refuses. One undo step "Move" / "Scale" / "Rotate" (with the count). `moveItemBy` becomes a use of it.
  A live session for the gestures: `begin(nodes)`, `preview(M)` (live writes, no undo step), `commit(description)`, `cancel()`, like
  `DimensionEditor`'s session.
- **Move:** press on a shape that is selected (or not: it is selected first, as a click does) and drag past the drag threshold: the selection
  moves. Shift constrains to 0, 45 and 90 degrees; the snapper snaps the selection's anchors and box points to points, guides and crossings
  (`Snapper::snapMove`, then `alignMove`, as the trace tool does). Alt held when the drag starts duplicates (ED-02's `duplicateItems`) and
  moves the copies, as one undo step "Duplicate"; the DuplicateController hears it so Ctrl+D repeats that move. Esc cancels. A drag that
  starts on empty canvas is still the marquee.
- **Nudge:** arrow keys move the selection by `nudgeDistance` (new setting, 1 pt default, the Settings dialog's Drawing page), Shift x10.
  Nudges in a row (no other edit between, within 1 second of each other) merge into one undo step "Nudge".
- **Handles:** the selection's box (document-aligned, the paths not their strokes, as DimensionEditor::bounds) has eight handles and a rotate
  knob, drawn at a fixed screen size, while the Select tool is current and something unlocked is selected (not while a marquee, a scrub or
  a drag runs). Edges and corners scale about the opposite side; Alt about the centre; Shift keeps proportions (corners); dragging past the
  opposite side flips. The knob rotates about the box centre (Alt: about the pivot of a single selected item, as DimensionEditor's pivot
  marks show); Shift steps 15 degrees. Cursors show what a handle does.
- **Readout:** while dragging, a small label beside the pointer: dx dy for a move, W x H for a scale, the angle for a rotation, in the
  document's units (DimensionOverlay's style).
- **Strokes:** a shape's local transform comes before its fill and stroke, so scaling a shape keeps its stroke width; a group's or layer's
  transform comes after, so scaling a group scales its strokes. ED-06 keeps both as they are and documents it; "Scale strokes" as an option
  is a later row.
- **Live shapes:** decided 2026-12-14 (decision 6, A): ED-06 scales the transform for every item, live shapes included, so a scaled
  rectangle's rounded corners scale with it. Writing the generator's size instead (corners stay round) becomes an option in TC-16.
- **Python:** `doc.transform_items(items, matrix)`, `doc.move_items(items, dx, dy)`, `doc.scale_items(items, sx, sy, about)`,
  `doc.rotate_items(items, degrees, about)`.
- **Tests:** unit: move, scale and rotate a shape, a group, a shape inside a rotated and scaled group, an item with an offset, a keyed item
  (the key changes) and auto-key, an expression refused, locked skipped, one undo step, the session's cancel restores exactly, nudge merging.
  GUI: drag a stroke, Alt-drag a copy then Ctrl+D, nudge, scale by a corner with Shift, rotate with Shift, undo each.
- **Built 2026-12-14.** `SketchDocument::transformItems` and `ItemTransformSession` (`src/document/itemtransformsession.cpp`; private
  `readItemTarget` / `solveItemTarget` / `writeItemTarget`, the session a friend); `moveItemBy` is the same solve, so duplicate and paste
  now move in document space. The Select tool owns the gesture (press, threshold, Shift, snapping, Alt-drag, Esc), the nudge run (merged
  by undo depth, step name and a 1 second window with `UndoStack::mergeSince`), the handles and the readout; the handle geometry and drag
  arithmetic moved out of `TraceSelectTool` into free functions (`ui/tools/boxhandles.h`) that both tools use. Snapping uses the nine
  points of the selection's box (corners, edge midpoints, centre), not its anchors. Alt-drag tells `DuplicateController::remember` through
  `ToolContext::duplicatedByDrag`. Tools give the cursor through `Tool::cursorAt`. `Settings::nudgeDistance` on the Drawing page. Python:
  `transform_items`, `move_items`, `scale_items`, `rotate_items`, `items_box`, `undo_description`. Tests: `test_transformitems.cpp` (11),
  `test_selecttransform.cpp` (10), a ScriptModule test, the settings round trip; GUI `tests/gui/test_curvy_transform.py`.

### ED-07 Pivots on the canvas (added 2026-12-14, owner's note)

Owner, 2026-12-14: the pivots are no longer visible; there must be a way to edit the pivot of a shape's local transform and of a layer's or
group's (object-level) transform.

- What exists: `DimensionEditor::pivots()` finds both levels for the selection (`PivotMark::Level` shape / object, with the transform node
  each belongs to) and `beginPivotMove` / `previewPivotMove` / `movePivot` move one without moving anything on screen (the translation is
  adjusted to match), one undo step. `DimensionOverlay` draws them (a ring with a cross for a shape's, a filled diamond for an object's) and
  drags them, but only the Dimension tool (M) shows that overlay since CQ-07 took it out of the Select tool. Python: `selection.pivots`,
  `doc.move_pivot(x, y, level)`.
- Proposed: the Select tool draws the pivot marks of the selection with its box (ED-06) and a drag on a mark moves that pivot through the
  same `DimensionEditor` session (one undo step "Move Pivot"), with snapping (the box's nine points, trace shapes, guides) and Esc to cancel.
  Both levels show when they differ (a shape inside a group: the shape's ring, the group's diamond). A shape with no local transform shows
  where its pivot would be (its centre) and the first drag makes the transform (`ensureLocalTransformLive`), as ED-06 does.
- The rotate knob and Alt-scale then use the pivot that is shown (today Alt about a single item's pivot); a double-click on a mark puts
  the pivot back at the centre.
- Decisions: 7 and 8 below.
- Built 2026-12-14: `SelectTool::pivotMarks()` (the marks of unlocked items, shown whenever the box shows) painted with
  `boxhandles::paintPivots` and hit with `boxhandles::pivotAt`, which `DimensionOverlay` now uses as well. A press on a mark comes before the
  handles; a drag runs `Drag::Pivot` through a `DimensionEditor` member (snaps to the box's nine points, then `Snapper::snapAligned`; Ctrl
  off; Esc cancels), one undo step "Move Pivot"; a click alone changes nothing. A double-click on a mark calls the new
  `DimensionEditor::centrePivot` (Python `doc.centre_pivot(level)`); on a mark already at its owner's centre the double-click does what it
  would do there (a group's centre: enter the group). The knob turns about the single item's shown pivot, Alt about the box's
  centre (decision 8; several items: the centre). Alt-scale still scales about the box's centre: decision 8 named only the knob. Tests:
  `test_selecttransform.cpp` (6 new, two ED-06 tests now press beside the centre mark), the ScriptModule pivot test; GUI
  `tests/gui/test_curvy_transform.py` (pivot drag; 5 OK) and `test_curvy_canvasselect.py` (15 OK).
- Owner, 2026-12-20 (screenshot of a many-shape selection covered in crosshairs): the marks show only when the selection transforms as
  one item; a selection of several shows none (ED-10).
- Owner, 2026-12-14, after trying it: a canvas pick is the shape's local transform, so it shows only that pivot; picking the object
  transform (the layer or group in the Outline, or its transform node in the graph view) gives the same box and handles, now changing
  the object's transform, and shows only the object's pivot. Built: `SketchDocument::transformItemOf` (an object's own transform node
  stands for the object; else `itemOf`), used by `ItemTransformSession::begin`, `itemsBox`, `itemLocked` and `DimensionEditor::pivots`;
  the Select tool shows only the marks of what the selected items stand for, and a press on artwork inside a selected layer or group
  drags that object (a click alone still selects what was clicked). The Dimension tool still shows both levels.

### ED-08 Shear and perspective warp (added 2026-12-14, owner's note)

Owner, 2026-12-14: v1 had warping. v1 (`tmp_old_src/src/canvasview.cpp`, `Drag::Warp` / `Drag::Shear`): on the selection frame, Alt+Shift on
an edge handle sheared; Alt+Shift on a corner handle warped: the frame became a quad, the corner followed the pointer (an edge slid along its
normal), every point was carried by the projective map from the old quad to the new one (straight lines stay straight; control points
mapped, not refitted) and baked into the outlines; gradients and patterns kept a `PaintWarp` (3x3 matrix) so they were drawn through the
same map; the frame stayed a quad until straightened.

- Shear fits ED-06 as it is: a skew about the opposite edge is an affine matrix, so `transformItems` and the session already carry it (the
  transform node has `skew`). Alt+Shift on an edge handle, Shift steps of 15 degrees.
- A perspective warp is not affine, so it cannot go into a transform node. Choices (decision 9): (A) a live `warp` node (four corner pairs)
  appended to each item's chain, so live shapes stay live and the warp stays editable and keyable; (B) bake the map into a path's points as
  v1 did (live shapes would be converted to paths first, as `doc.to_path`). Paints would need the warp too (a gradient through a 3x3 map).
- Needs: the corner handles in quad mode, the selection frame remembering its quad, a jitnodes node (A) or a points rewrite (B), Python.

Later, in the same style (not in this plan): flip horizontal / vertical (`object.flipHorizontal`, a transform), lock shapes (`object.lock`;
today only layers and groups lock), select same (fill, stroke), align / distribute (TC-11).

## 5. Shape tools (TC-01, split into TC-12 to TC-16)

### TC-12 Generator nodes (jitnodes)

New jitnodes generators that make closed cubic paths (the cubic primitives of PN-02), each parameter tagged `quantity:length` or `quantity:angle`
as `circle` is:

| Node | Parameters |
|---|---|
| `rect` | `x`, `y`, `width`, `height`, `radius` (corner radius, clamped to half the shorter side), `rotation` |
| `ellipse` | `cx`, `cy`, `rx`, `ry`, `rotation` (four cubic arcs, not a polygon) |
| `polygon` | `cx`, `cy`, `radius`, `sides` (3..64), `rotation`, `cornerRadius` |
| `star` | `cx`, `cy`, `outer`, `inner`, `points` (3..64), `rotation`, `cornerRadius` |

- The existing `circle` (a polygon of `count` points) stays for the scripts and samples that use it.
- Line: the existing `line` node is a sampled line along x; a drawn line is better as an open two-point path (`addPath`) so its ends can be
  edited later with direct select. Decide at TC-15.
- jitnodes tests: point counts, closure, bounds, the corner radius clamp, rotation.
- `Resources/scrubs.json5` gets their entries (owner-reviewed): e.g. rect `R` corner radius, polygon `S` sides, star `P` points and `I` inner,
  each `part: both`. The scrub designer will show them.
- **Built 2026-12-14.** jitnodes `geo/shapePaths.h` (`rectPath`, `ellipsePath`, `polygonPath`, `starPath`, `roundedPolygonPath`) and the
  nodes `rect`, `ellipse`, `polygon`, `star` in `src/graph/topologyNodes.cpp` (parameters as in the table; defaults a 100 x 100 rect, radius
  50 ellipse, hexagon, 5-point star with inner 25; jitnodes `docs/design.md`, "Topology nodes"). Point counts made steady 2026-12-14 (review):
  every corner is two anchors always (coincident, with zero-length handles, when the radius is 0), so the count depends only on sides /
  points (rect 24, polygon 6 x sides, star 12 x points), never on a radius. Scrub entries as proposed above, plus `R` corner radius on polygon and star (waiting
  for the owner's review); the scrub designer lists the four under Shapes. Ellipse has no scrub entry yet.

### TC-13 Adding a shape (document)

- `SketchDocument::addShape(object, type, params, look, name)`: the generator with its parameters, a fill and / or stroke from the look
  (`Settings::nextFill` / `nextStroke`), wired into `object`'s merge on top, as one undo step; returns the shape. `addCircle` becomes a use of it.
- Into the active layer (`SelectionModel::activeLayer`), or a new layer when there is none.
- Python: `doc.add_rect(...)`, `doc.add_ellipse(...)`, `doc.add_polygon(...)`, `doc.add_star(...)`.
- **Built 2026-12-14.** `SketchDocument::addShape(object, type, params, look, name)` for the types of `shapeTypes()` (one undo step
  "Add Rectangle" ...; an unknown type or parameter refused, nothing changed); `addCircle` uses it. `drawingTarget(selection)`: the isolated
  object, the active layer, the topmost layer, else a new one (Freehand uses it too). `Settings::nextShapeLook(strokeWidth)` (Freehand uses
  it). The Python methods already existed on `Object` (`layer.add_rect` ...), as fixed paths; they now make generators, plus
  `add_shape(type, **params)` and `curvy.shape_types()`. Owner decision 2026-12-14: they become live generators, and
  `doc.to_path` (`SketchDocument::convertToPath`, "Convert to Path") turns one into an editable path, like Illustrator's Expand; `doc.points`
  reads a live shape, editing its points refuses with that hint; `doc.shape_node` gives the generator. Samples `editing.py` and
  `brushCorners.py`, six script tests and the GUI script `test_curvy_pyshapes.py` were changed to match. No `doc.add_rect` at document level
  (into the active layer): scripts name the layer; the tools (TC-14) use `drawingTarget`.

### TC-14 ShapeTool: rectangle and ellipse

- One `ShapeTool` (a `Tool`) for the drag-a-box shapes, configured per shape: id, title, generator, options.
- The gesture is `TraceRectTool`'s: press, drag, release; Shift square / circle; Alt from the centre; the snapper (points, guides, crossings,
  perspective rays as the snap settings say), with the square lock on its diagonal; Esc cancels.
- **Live preview:** a preview chain while dragging (as the stroke session does for freehand), replaced by the real shape on release as one
  undo step "Add Rectangle". A click without a drag does nothing (a later step may open a size dialog: `dialog.shape`).
- **Dimension readout while drawing** (the CQ-07 leftover): W and H (or the radii) beside the box as `DimensionOverlay` draws them, in the
  document's units. Typing a number while dragging sets it (Tab between W and H): this step if simple, else a follow-up row.
- The new shape is selected; the tool stays current (Illustrator's habit), so several can be drawn in a row.
- `tool.rect` and `tool.ellipse` registered for real (toolbox and Create ring slots light up).
- **Built 2026-12-14.** `BoxDragTool` (`ui/tools/boxdragtool.h`), the drag-a-box gesture, is now the base of `TraceRectTool` and of
  `ShapeTool` (`ui/tools/shapetool.h`), which a `ShapeKind` configures (`rectangleShape()`: x y width height, radius from
  `Settings::cornerRadius`, now a double defaulting to 0, option "Corner radius", `options.rect`; `ellipseShape()`: cx cy rx ry). The box
  lives in the drawing target's content space (`SketchDocument::contentToDocument`), so in a turned or skewed layer it follows the layer's
  axes and the preview, drawn through the same matrix with the next shape's look, matches the result. One undo step (a layer made for it
  included), the shape selected, the tool kept; Escape with no drag does nothing, as Freehand. Names: node names are identifiers, so the
  shapes are `Rectangle1`, `Ellipse1` ... (the Outline shows the node name; "Rectangle 1" with a space would need a display label, TC-16,
  built 2026-12-19).
  The readout is W × H in document units (`boxhandles::paintReadout`, shared with ED-06), shown while `Settings::showDimensions` is on
  (`view.toggleDimensions`, View ring D; the owner's rule of 2026-12-10 in CQ-07: dimensions in shape tools follow that switch). Typing a size while dragging: TC-18.
  The Snapper reaches trace shapes and guides, not the artwork, so "snap to an existing shape" means a trace shape for now (TC-19).
  R / E in the canvas context (decision 1). Tests: `tests/test_shapetool.cpp` (12), GUI `tests/gui/test_curvy_shapetools.py` (4).

### TC-15 Polygon, star, line

- Polygon and star: drag from the centre out (the drag sets the radius and the rotation; Shift keeps the rotation upright). Options
  (`options.polygon`: sides; `options.star`: points, inner %) on the options card and in the context strip, kept in the settings for the next
  shape. While dragging, Up / Down change the sides or points (Illustrator's habit).
- Line: drag from one end to the other; Shift constrains to 45 degrees; a live `line` shape with a stroke only (decision 4, changed
  2026-12-19); its points are edited after Convert to Path.
- `tool.polygon`, `tool.star`, `tool.line`, `options.polygon`, `options.star` registered for real.
- **Built 2026-12-19.**
  - jitnodes `line` is `x1 y1 x2 y2` (`quantity:length`) and `count` (default 2, min 2), an open polyline; every use was updated (jitnodes
    tests, stress test, editor, examples and example graphs, Python tests, docs; curvy tests). `line` is in `shapeTypes()` ("Line"), so
    `addShape`, Convert to Path (an open two-point path) and `doc.add_line(x1, y1, x2, y2, ...)` (a live shape now) take it.
    `scrubs.json5` gets `line` `C` points (waiting for the owner's review).
  - The shared drag helper: `BoxDragTool` takes a `DragGesture` (`box`, `centre`, `segment`) and hands its subclasses a `DragSpan`
    (press, pointer, keys, in the target's content space); `dragBox(span)` is the box rule (Shift square, Alt centred). Snapping on both
    ends as before; with Shift the pointer snaps only on the locked line (the box's diagonal, the segment's 45-degree ray). A drag shorter
    than 2 screen pixels (both sides of a box; the length of a centre or segment drag) adds nothing.
  - `ShapeKind` has the gesture, `params(span, settings)`, the `count` setting Up / Down change (3..64, saved; `ShapeTool::claimsKey`
    takes the arrows only while dragging), and `strokeOnly`. `polygonShape()`: the centre is the press, the radius the drag's length, the
    rotation puts the first corner under the pointer (Shift: 0, upright); sides from `Settings::polygonSides`, corner radius from
    `Settings::polygonCornerRadius` (new). `starShape()` likewise, inner = outer x `Settings::starInner` %, corner radius
    `Settings::starCornerRadius` (new). `lineShape()`: x1 y1 x2 y2, stroke only: the next stroke, else the next fill's colour, else black.
    Options: Polygon "Sides" (3..64), "Corner radius"; Star "Points" (3..64), "Inner %" (10..90), "Corner radius"; the Line has none.
  - Readout: radius and angle (the star adds its points); the line's length and angle (degrees anticlockwise from the right).
  - Y / Shift+Y / \ in the "canvas" context; the placeholders left commandscontroller's planned list; the toolbox's buttons and the Create
    ring's P / S / L light up. Names Polygon1 / Star1 / Line1 with `_geo` generators.
  - Tests: `tests/test_shapetool.cpp` (+8: each tool's drag, Shift, Up / Down kept, options kept, a turned layer, the line moved, turned in
    Object mode and scaled, then converted to an open path, the keys); jitnodes `lineRunsBetweenItsEndpointsWithCountPointsAtLeastTwo`;
    newui `TranslateVirtualKey` backslash. GUI `test_curvy_shapetools.py` (+3: Y / Shift+Y / \ draw and undo, Shift for each, Up / Down
    on a star), `test_curvy_toolbox.py` (the shape buttons choose their tools; Pen is now the unbuilt example).

### TC-16 After drawing

- Each shape's parameters show in the Node panel, the context strip and the scrub chip (from `scrubs.json5`), so a rectangle's corner radius,
  a star's points and an ellipse's radii can be changed live after drawing; check each is one undo step and keyable.
- The Outline panel names new shapes "Rectangle 1", "Star 2" and so on.
- Option (decision 6): scaling a live shape with the handles writes the generator's size (width / height, rx / ry, radius) instead of its
  transform when the scale is not rotated relative to the shape, so rounded corners stay round. ED-06 scales the transform.
- GUI tests: draw each shape with and without Shift / Alt, with snapping, undo, the context strip and the chip on the new shape.

Built 2026-12-19:
- **Display labels.** An object (shape object, group, layer) may carry a `label:<text>` tag on its subnet, saved with it and only when the
  text differs from the node name (`objectnode.h`: `labelTagKey`, `objectLabel(node)` = the label, else the name; `identifierOf(text)`).
  The Outline rows, the graph view (node title, crumbs, the selected node's description), the timeline rows and Xsheet titles, and the
  hints (`SketchDocument::itemLabel(node)`: the label of the object a node stands for) show it. Expressions keep using node names.
- **New shapes** are named `Rectangle1`, `Star2` ... as before and labelled "Rectangle 1", "Star 2" (`setObjectLabel`, inside the shape
  tool's one "Add Rectangle" step).
- **Renaming.** `SketchDocument::renameObject(object, text)` sets the label and makes the node name `identifierOf(text)`, unique among
  its siblings (a shape object's `<name>_geo` generator follows; expressions follow `Network::renameNode`); one "Rename" step, an empty
  text throws. The Outline renames on a double-click on a layer, group or shape row: a text field over the row (`OutlinePanel::
  beginRename`, `renameRow`), Enter renames, Esc or leaving it drops it. Python `Object.label` reads and sets it.
- **Scaling a live shape changes its size** (Settings, Drawing page, `scaleShapeSize`, off by default): in Local mode a handle scale of a
  rect, ellipse, polygon or star writes its generator's place and size (`SketchDocument::solveShapeSize`, read by `ItemTransformSession`)
  where the shape keeps its kind: a rect or ellipse whose `rotation` is 0 (each way on its own; a mirror keeps the size positive), a
  polygon or star scaled the same both ways. Otherwise (turned, skewed, uneven on a polygon / star, a size driven by an expression, a move,
  Object mode) the transform takes it as before. Written with `writeGraphFloat`, so keys and auto-key behave as for any parameter.
- **Live parameters:** the Node panel lists every generator parameter (a field and a key diamond each; the field is now named
  `nodeField<n>` for the GUI tests); the chip offers what `scrubs.json5` gives (rect R corner radius, polygon S / R, star P / I / R, line
  C; none for the ellipse). The context strip is still deferred (WR-33), so the owner chose the Node panel in its place (2026-12-19).
- Tests: `test_objectlabels.cpp` (7), `test_transformitems.cpp` `ScaleShapeSizeTest` (7), `test_outline.cpp` (rename, labels),
  `test_shapetool.cpp` (labels in the add step), `test_selectscrub.cpp` (star points and rect corner radius from the chip, keyed, one
  step), `test_settings.cpp`, `test_scriptmodule.cpp` (`Object.label`). GUI `test_curvy_liveshapes.py` (star from the Node panel and the
  chip, keyed, undone; rect corner radius from the chip; Outline double-click rename).

## 6. Order

ED-01 delete, ED-05 arrange, ED-02 duplicate, ED-03 clipboard, ED-04 group, TC-12, TC-13 (all done 2026-12-14); then ED-06 move, scale and
rotate on the canvas, before TC-14, so drawn shapes can be moved; then TC-14, TC-15, TC-16.

## 7. Decisions for the owner

1. **Keys for the new tools.** The toolbox lists Rectangle, Ellipse, Polygon, Star, Line with no keys yet; M is Dimension, B Freehand, V
   Select, P is taken. Proposed: R rectangle, E ellipse, Y polygon, Shift+Y star, \ line (Illustrator's), each checked against the key map.
   Decided 2026-12-14: R rectangle and E ellipse in the "canvas" key context (the "trace" context keeps R / E for its trace tools; the Create
   ring already uses R / E). The polygon, star and line keys are decided at TC-15.
   Decided 2026-12-19 (owner): Y polygon, Shift+Y star, \ line, in the "canvas" key context. newui did not map the backslash key
   (`VK_OEM_5`); it now does (`translateVirtualKey`, as ED-05 did the brackets, with a test). The Create ring keeps P polygon, S star, L line.
2. **Duplicate repeats the last move** (Ctrl+D after moving a copy moves the next copy as much again): decided 2026-12-14: yes.
3. **Ungroup of a transformed group:** decided 2026-12-14: a plain group just goes; a static transform goes into each item's transform offset (AN-16); an animated one rewrites the items' keys (exact, else every frame), checked at every frame, else refused and logged (`docs/animation-layers-plan.md`, section 2).
4. **The drawn line:** an open path (editable ends later) or the `line` node. Decided 2026-12-14: an open path. **Changed 2026-12-19
   (owner):** the drawn line is a live shape. The jitnodes `line` node changes to endpoints `x1 y1 x2 y2` (`quantity:length`) plus `count`
   (points along it, default 2, min 2); `length` and `y` go, with no compatibility (every use updated in the same step). Point editing goes
   through Convert to Path, as for rect / ellipse.
5. **Several open documents** (not part of this plan, but it shapes paste and later import): stay with one document at a time? Decided 2026-12-20: yes, one document at a time for now; Open and
   import replace the current document (asking to save), Place adds to it (`docs/io-plan.md` section 7, decision 1).
6. **Scaling a live shape** (rect, ellipse, polygon, star): scale its transform (ED-06 as written; rounded corners stretch), or write the
   generator's size (width / height, rx / ry, radius) when the scale is not rotated relative to the shape (corners stay round).
   Decided 2026-12-14: (A) ED-06 scales the transform for every item, live shapes included; writing the generator's size instead becomes an
   option in TC-16. Built 2026-12-19: the Drawing page's "Scaling a live shape changes its size" (off by default; section 5, TC-16).
7. **Where the pivots show (ED-07):** with the Select tool's box always, or only while a key is held / a View toggle is on (they add marks
   to every selection). Decided 2026-12-14: always shown with the box.
8. **Which pivot the knob turns about (ED-07):** the shown pivot by default and Alt for the box centre (Illustrator's habit), or the box
   centre by default and Alt for the pivot (ED-06 today). Decided 2026-12-14: about the shown pivot; Alt about the box centre.
9. **Perspective warp (ED-08):** (A) a live `warp` node in each item's chain (live shapes stay live, editable, keyable), or (B) baked into a
   path's points as v1 did (live shapes become paths first). Decided 2026-12-14: (A) a live warp node.

## 8. Tracker

Run `python tools/projectTracker.py nextId ED` / `nextId TC` first; no `""` arguments (PowerShell drops them).

```
python tools/projectTracker.py add --id ED-01 --area "Tools & cards" --item "Delete on the canvas: edit.delete removes shapes, groups and layers (docs/editing-and-shapes-plan.md)" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id ED-02 --area "Tools & cards" --item "Duplicate: edit.duplicate, copies above the originals, offset" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id ED-03 --area "Tools & cards" --item "Cut, copy, paste, paste in place: items as .curvy fragments on the clipboard" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id ED-04 --area "Tools & cards" --item "Group and ungroup the selection on the canvas (object.group, object.ungroup)" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id ED-05 --area "Tools & cards" --item "Arrange: bring to front / forward, send backward / to back, with a shape reorder in the document" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id TC-12 --area "Tools & cards" --item "jitnodes generators: rect, ellipse, polygon, star as cubic paths; their scrub keys (TC-01)" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id TC-13 --area "Tools & cards" --item "SketchDocument::addShape into the active layer, with the next shape's look; Python add_rect etc. (TC-01)" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id TC-14 --area "Tools & cards" --item "ShapeTool: rectangle and ellipse, live preview, snapping, dimension readout while drawing (TC-01, CQ-07 leftover)" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id TC-15 --area "Tools & cards" --item "Polygon, star and line tools with their options (TC-01)" --status "Not Started" --notes "2026-12-14: planned."
python tools/projectTracker.py add --id TC-16 --area "Tools & cards" --item "Drawn shapes: live parameters in the Node panel, strip and chip; naming; GUI tests (TC-01)" --status "Not Started" --notes "2026-12-14: planned."
```

When TC-12 to TC-16 are Done, set TC-01 to Done with a note pointing at them.

## 9. Noted for later: document metadata (DG-34)

Not part of the steps above; written down so it is not forgotten. Planned in its own session when it comes up (before FF-02 export ideally,
since exports should carry it).

- **What:** title, author, additional authors (a list), description, keywords / custom tags, copyright and licence, created and modified
  dates (created set once when the document is first saved; modified on each save), the page dimensions (shown, already the document's
  setup), colour mode (shown), and any number of custom fields the author adds (name and value; value a text, number, date or colour).
- **Location: never added automatically, but the author can ask for it.** Fields: latitude, longitude, altitude (optional), and a place name
  (free text). Ways to fill them, all on request only:
  - type them in, or paste coordinates in the common forms ("48.8584, 2.2945", "48°51'30\"N 2°17'40\"E", or a map link that carries them);
  - **"Locate me"** button: asks the system's location service once, through newui (`newui::Location::request()`, answering through a
    Delegate with the coordinates and their accuracy, or an error such as "location is turned off in Windows settings"). Windows: WinRT
    `Windows.Devices.Geolocation.Geolocator` (C++/WinRT; Windows asks the user, and "let desktop apps access your location" must be on).
    macOS / iOS: CoreLocation (`CLLocationManager`; needs a usage string in Info.plist and the location entitlement). Linux: GeoClue2 over
    D-Bus. Accuracy depends on the machine: GPS where there is one, else Wi-Fi (tens of metres to a few km); it is shown beside the result;
  - "From a photo": read the GPS tags of an image's EXIF (a placed or chosen photo), for art made on location.
  No IP-address lookup (city-level at best, and it sends a request to a third party).
- **Exports:** location is left out of exports unless "Include location" is ticked in the export options (default off), separate from the
  other metadata.
- **Author, opt-in:** a "Use my name" button beside the Author field fills it from the account's display name, only when pressed. A
  "Default author" setting (the Settings dialog) fills new documents' Author field. It's empty by default, and a "Use my name" button there
  fills it from the account. The account's display name comes from a newui call, `newui::System::userDisplayName()` (Win32 only inside
  newui): Windows `GetUserNameExW(NameDisplay)` (Secur32; falls back to `GetUserNameW`, the login name), macOS `NSFullUserName()`,
  Linux the first field of `getpwuid(getuid())->pw_gecos`, else the login name. Empty when nothing is found: the field stays as it was.
- **Where:** the Document panel's Document tab gets a Metadata section (or its own tab) to edit all of it; the file's format version
  (`kFileVersion`, today 3) and the build that last saved it are shown read-only, and "not set" when an older file has no version field.
- **Document:** metadata is setup, not graph content: saved in the `.curvy` file (a `meta` block; the reader accepts files without one),
  marks the document modified, undoable as one step per edit (decide: setup changes like units are not undoable today). Python:
  `doc.meta["author"]`, `doc.meta.custom`.
- **Exports (FF-02):** SVG `<title>`, `<desc>` and `<metadata>` (RDF / Dublin Core), PDF document info, PNG text chunks; an export option
  to leave metadata out (privacy).

```
python tools/projectTracker.py add --id DG-34 --area "Document & graph" --item "Document metadata: title, authors, description, tags, copyright, dates, custom fields; edited in the Document panel; format version shown; location only on request: typed, Locate me, or a photo's GPS (docs/editing-and-shapes-plan.md section 9)" --status "Not Started" --notes "2026-12-14: noted, to plan before FF-02 export."
```
