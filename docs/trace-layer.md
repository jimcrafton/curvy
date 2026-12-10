# Trace layer

Guide shapes drawn over the artwork: reference outlines, and later the snap targets for drawing tools (see `curvy impl notes.txt`, "Trace").
**Nothing here goes through the node graph**: no node is made, the cook pipeline never sees it, and it is painted with plain Blend2D.

## Pieces

- `TraceItem` (`include/curvy/document/tracelayer.h`): one shape, in document points: `Kind::Rect` (`x`, `y` top left, `width`, `height` size) and
  `Kind::PolyLine` (`points` and `closed`; x, y, width, height hold the bounding box; drawn by `TracePolyLineTool`: click adds a vertex, Enter or
  double-click finishes, a click on the first vertex closes, Backspace drops the last vertex, Shift steps to 45 degrees (and the vertex still snaps where that ray meets another shape, a guide or a line-up); the tool's "Close the shape" option
  makes Enter close too; vertices and piece midpoints are snap points) and
  `Kind::Curve` (the PolyLine fields; a smooth Catmull-Rom spline through `points` as cubic Beziers, `curvePieces()`; two points are legal and are a
  straight piece, more bend it; drawn by `TraceCurveTool`, which derives from `TracePolyLineTool` and takes the same keys and "Close the shape" option;
  snap points are the vertices only, the outline is flattened 16 pieces per cubic for hit tests and edge snapping; the box is the box of the points, so
  a strong bend can poke slightly outside it; a bezier-handles mode is not built) and
  `Kind::Arc` (a circular arc stored as exactly three `points`: start, a point on the arc, end, so the file entry and `translated()` match a polyline; the
  circle is `arcCircle()` and the outline `arcPoints()`, 48 pieces, also used for the box, hit tests and edge snapping; three points on a line are
  drawn as that polyline; snap points are the two ends, the middle of the arc and the centre; drawn by `TraceArcTool` (`tracearctool.h`, id `traceArc`):
  three clicks, with the options card choosing "Three points" (start, on the arc, end) or "Centre, start, end" (the third click only gives the direction
  of the end, which is put on the circle; counterclockwise on the page unless the "Clockwise" option is on); Backspace drops a click, Escape the arc, Ctrl
  turns snapping off) and
  `Kind::Ellipse` (the same box fields as a rect; drawn with `TraceEllipseTool`, which derives from `TraceRectTool`; its outline is a 64-piece
  polyline for hit tests and edge snapping, its snap points are the four quadrant points and the centre) and
  `Kind::Line` (`x`, `y` start, `width`, `height` the vector to the end, so the file entry and `translated()` are shared). More kinds
  (polygon, curve) add a `Kind` and a branch in `valid()`, `bounds()`, `path()`, `snapPoints()`, `segments()` (hit testing is `distanceTo()`, built
  on `segments()`), `paintItemAs()` and the Python wrapper.
- `tracedimensions` (`tracedimensions.h`): the figures of a trace shape and how one is changed, pure functions on `TraceItem` values (lengths in
  points, angles in degrees): `figures(item)` and `apply(item, name, value)` (nothing when read-only, unknown or the value does not fit). Rect and
  ellipse: `width`, `height` (top left stays). Line: `length` (the start and direction stay; there is no angle figure, it could only move one end). Arc:
  `radius` (centre, start angle and sweep stay), `sweep` (0..360 exclusive, direction stays) and `length`; three points on a line give a read-only
  `length`. PolyLine: `length1`, `length2`, ... one per piece, changing one moves every later vertex along it, so a closed shape's closing piece is
  read-only. Curve: `length`, read-only.
- `TraceDimensionTool` (`tracedimensiontool.h`, id `traceDimension`, Trace ring "Dimension" slot): a click on a shape's outline chooses it and labels
  its figures (pills in the Dimension colour, stepping down when they would overlap); a click on empty canvas or Esc drops the choice; a double-click on
  an editable label opens a field over it (document units; "12", "3mm", an angle in the document's angle unit), Enter applies it as one undo step
  through `setTraceItem`, Esc leaves it. No scrubbing yet. Python: `TraceItem.figures()` and `TraceItem.with_figure(name, value)` (a copy; store it
  with `set_trace_item`).
- `TraceLineTool` (`tracelinetool.h`, id `traceLine`, Rulers ring key I): press, drag, release; Shift locks the angle to 45 degree steps and the end
  still snaps, but only where that ray meets another shape, a guide or a line-up (`Snapper::snapOnRay`, as the other ray locks do), so it never
  leaves the ray; Ctrl turns snapping off. Escape drops it. Both ends snap like the rect tool's. **Perpendicular**: when the
  start snapped onto an edge (or corner) of a trace shape, the directions of the edges passing through it are kept (`findReferences`), and a drag
  within `kPerpendicularDegrees` (5) of square to one of them is projected onto the exact perpendicular, with a green right-angle mark at the start
  (nothing at drags under 4 px). It wins over a weak end snap (edge or guide) but not over a corner, midpoint, centre or crossing within reach, which
  is taken as deliberate; Ctrl and Shift turn it off. Snaps stack: while square-locked, the end is also pulled to where the perpendicular ray meets
  another shape's edge or a ruler guide (`Snapper::snapOnRay`, within reach of where the pointer put it, ahead of the start only), so the line
  is square to one shape and ends exactly on another. It also lines up with another shape's corner, midpoint or centre: the spot on the ray at that
  point's x or y (`SnapResult::Kind::Align`, `reference` is the point it lines up with, painted as a dotted line); a crossing or guide at the
  same distance keeps its own mark.
  **Free line-up** (`Snapper::align`): when the pointer (start or end, no square lock) snapped to nothing, it is lined up with the x and/or y of
  any trace shape's corner, midpoint or centre within reach, and with the line's own start (so level and plumb lines are easy); each matched axis
  gets a dotted reference line (`SnapResult::references`, `reference`, `reference2`). Ctrl turns it off with the other snaps. `TraceRectTool` uses it
  the same way (its first corner counts as an own point), and `TraceSelectTool` uses `Snapper::alignMove` for a drag that `snapMove` left alone: the
  moved snap point that needs the smallest pull to line up decides, on the axes it matches.
- `TraceLayer`: the items plus `visible` and `locked`. A plain copyable value, so the document can snapshot it. Painted outline only, in one
  fixed width (`kWidth`) in the look's outline colour and opacity (see "Look" below; 80% by default, a little more solid than the sheet), on a **sheet**: `paintSheet` washes the whole canvas white at `opacity` (default 0.6,
  0.05 to 1, so the artwork shows through like tracing paper). The sheet shows while the layer has shapes, or while a trace tool is the current tool
  (`CanvasView::traceSheetActive`, so an empty layer still shows what it is), and not when the layer is hidden. Order in `CanvasView::paint`: artwork,
  sheet, outlines, ruler guides. The layer exists with the document: the first shape is simply added to it. Not clipped to the page.
- `SketchDocument::trace()` and `addTraceItem` / `setTraceItem` / `removeTraceItem` / `clearTrace`: each one undo step through `editTrace` (the
  same snapshot pattern as the guides). `setTraceVisible` / `setTraceLocked` are not undoable. `onTraceChanged` fires after any change.
- `TraceRectTool` (`tracerecttool.h`, id `traceRect`): press, drag, release; Shift square (the corner still snaps where the diagonal meets another shape, a guide or a line-up), Alt from the centre, Escape drops. It calls
  `addTraceItem` directly. Reached from the Rulers ring (View, Rulers, "Trace rect", key T); "Trace layer" (H) shows or hides the layer.
- `TraceSelectTool` (`traceselecttool.h`, id `traceSelect`, Rulers ring key S): click a shape's outline to select it (the inside of a rectangle is
  empty canvas), Shift adds or removes, a drag from a selected outline moves everything selected (3 px before it counts as a drag; the moved
  outlines show in the accent colour while dragging), a drag from empty canvas is a marquee that takes the shapes it fully contains, Delete or
  Backspace removes the selection, Escape drops a drag or clears the selection. Moving and deleting go through
  `SketchDocument::moveTraceItems` / `removeTraceItems` (several shapes, one undo step, bad index or locked layer refused before anything changes).
  The selection lives in the tool (indices; stale ones are dropped) and is cleared when the tool is activated; the canvas selection and the graph are
  never touched.
- `Snapper` (`snapper.h`, `snapper.cpp`): a stateless reader of the document, so any tool can make one. `snap(point, zoom, exclude)` pulls a point onto
  the visible trace shapes and ruler guides within `kPixels` (8) screen pixels. Order: a point target (corner, edge midpoint, centre; the nearest
  wins) beats everything; else the nearest point of an edge; then a guide on each axis (a vertical guide sets x, a horizontal one y, and a guide wins
  over an edge on its own axis). `snapMove(points, delta, zoom, exclude)` is for a shape being dragged: it asks the question for each of the
  shape's snap points and applies the pull of one of them (a point landing on a corner, midpoint or centre beats one that only slides along an edge
  or a guide; among equals the smallest pull), so a corner dropped near another corner locks to it on both axes. `paintMarker` draws the green mark
  (square corner, diamond midpoint, ring centre, cross edge or guide). Hidden layers and hidden guides do not snap. `TraceItem::snapPoints()` and
  `segments()` are what a shape offers it; a new kind only has to provide those two. Python: `doc.snap_point(x, y, zoom=1.0)` returns `(x, y, kind)`.
  `TraceRectTool` snaps both corners (before the Shift or Alt constraint) and `TraceSelectTool` snaps a move, excluding the shapes being moved; Ctrl
  turns snapping off in both. The old one-axis `CanvasView::snap` for ruler guides is untouched. Canvas drawing tools will call this class too, once
  they exist.
- `CanvasView::paint` calls `TraceLayer::paint`; the tool paints its preview in `paintOverlay` with `TraceLayer::paintItem`.

## Perspective rig

`PerspectiveRig` (`include/curvy/document/perspectiverig.h`) is a plain value inside `TraceLayer` (`perspective()`): up to three vanishing points. The first two
sit on the horizon, a horizontal line, so they share one y (setting either one's y moves the horizon, and `add` puts the second on it); the third is
the free vertical point. One point is one-point perspective, two is two-point, three is three-point. Rays are never stored: `rayDirections(from)` gives the
unit vectors from a point towards each vanishing point, on demand. Edits go through `SketchDocument::addVanishingPoint/setVanishingPoint/
removeVanishingPoint/clearPerspective` (one undo step each: the undo snapshot is the items plus the rig; removing a point shifts the later ones
down an index). The canvas paints the horizon (teal) and a crosshair circle per point with the items.

- `TracePerspectiveTool` (id `tracePerspective`, Rulers ring key V): a press on empty canvas drags out the first point only while the rig is empty (afterwards it does nothing, so a finished setup is not
  disturbed; pick a new setup from the Trace ring P), a press on a point drags it; the
  change is made on release (one step) and shows while dragging. Delete removes the point last touched, Esc drops a drag or the selection, Ctrl no snaps.
- Snapping: `Snapper::snap` treats the horizon as a horizontal guide and a vanishing point as a point target (`Kind::Center`).
- Rays: while `TraceLineTool` has a start (and, since 2026-11-21, `TracePolyLineTool` has a vertex, which covers the curve too: the next vertex
  locks onto the ray from the previous one, `Snapper::perspectiveLock`), faint rays are painted from it through every vanishing point. A drag within 3 degrees
  (`kRayDegrees`) of one locks onto it, either towards or away from the point (the ray brightens), and stacks the ray snaps (crossings, guides, line-ups) like
  the perpendicular lock. A corner, midpoint, centre or crossing in reach still wins; Ctrl and Shift turn it off.
- Fan (the "perspective lines" of the original design in `docs/ui-design.md`): from every vanishing point a full line every `step` degrees
  (`PerspectiveRig::step()`, default 15, 0 = off, 1..90), painted faintly across the canvas and snapped to as an edge (`nearestFanPoint`). In the
  Perspective tool, F cycles the spacing: off, 5, 10, 15, 30, 45. Dragging a vanishing point ignores the rig's own snaps (`Snapper::snap(..., useRig = false)`).
  Saved as `trace.perspectiveStep` when not the default; one undo step (`setPerspectiveStep`).
- Setup and guide styles (docs/perspective-setup.md): with no rig the tool opens a picker of nine setups (1, 2, 3 point, three variants each) that
  makes the points and shows a setup box to drag; the fan is drawn from the active point in one of five styles (Active, +Faint, Cone, Fade, Rays),
  saved as `trace.perspectiveStyle`. Spacing and style are the tool's options (`options.tracePerspective`, ring slot P's option box).
- Python: `doc.vanishing_points`, `doc.horizon`, `add/set/remove_vanishing_point`, `clear_perspective`, `perspective_step`, `perspective_style`,
  `perspective_active`, `setup_perspective`.

## Reference images

`TraceImage` (`traceimage.h`) is a picture **linked by file path** (the pixels are never saved in the document), stored in `TraceLayer::images()` beside
the items. Its box (`x`, `y`, `width`, `height` in document points), `opacity` (0..1, default 0.5) and `visible` are the value; the decoded pixels are a
`shared_ptr<const BLImage>` that copies share and that equality ignores, so a missing file (no pixels) still saves, compares and moves. A missing
file paints as a crossed box in the trace colour. Pictures paint over the white sheet and under the outlines (`CanvasView::paint`), are not snap targets
and are not exported. The sheet shows while the layer has pictures too.

- `SketchDocument::addTraceImage(path)` reads the file (Blend2D codecs: PNG, JPEG, BMP, QOI), fits it inside 90% of the page without enlarging it and
  centres it. `setTraceImage` and `removeTraceImage` are one undo step each through
  `editTrace` (its snapshot holds the items, the rig and the pictures), refused on a locked layer, a bad index or an invalid box.
- `TraceImageTool` (`traceimagetool.h`, id `traceImage`, Layer ring I): click a picture to choose it, drag to move, drag a corner handle to resize in
  proportion about the opposite corner (`TraceImage::withCornerAt`), Delete or Backspace removes, Esc drops a drag or the choice. A change is one undo
  step when the button is released. Its options card opens with the tool (and after **Place image**) and stays open while the tool is current: **Width** and
  **Height** are typed in the document's unit ("300", "3mm", "2.5in"; `sizetext`), **Keep proportions** (on by default) makes the other side follow, and
  **Opacity %** is a slider (0 to 100); each entry is one undo step and the top left corner stays put. A word or a size not above zero is refused and the field goes back.
  **Place image** (`trace.placeImage`, Layer ring P) opens a file dialog, places the picture and makes it the chosen one in this tool.
- There is no calibration tool (it was removed 2026-11-21: setting a scale from two clicks was confusing). To make a picture a known real size, type its
  width or height on the card.
- `TraceSelectTool` has the same card for the selected shapes: Width and Height of their bounding box and Keep proportions. They scale about the box's top
  left corner through `SketchDocument::scaleTraceItems(indices, pivot, sx, sy)` (one undo step; `TraceItem::scaledAbout`). A selection with no width (a
  vertical line) or no height refuses a change on that side; an arc keeps its three points, so unequal factors bend it into another circle through them.
  The card also has **X** and **Y** (the box's top left; typing moves the selection, `moveTraceItems`) and **Rotate by (deg)**: the typed angle turns the
  selection clockwise about the centre of its box (`SketchDocument::rotateTraceItems`, `TraceItem::rotatedAbout`, one undo step) and the field shows 0
  again, since it is a relative turn. A rect cannot be stored turned, so it becomes a closed polyline (4 corners) and an ellipse a closed curve through 32
  points; lines, polylines, curves and arcs keep their kind. Dragging still translates.
  **On-canvas handles:** the selection shows its bounding box with eight scale handles (corners and edge middles; one is left out on an axis where the
  selection has no extent) and a rotate knob 26 px above the top middle. Dragging a handle scales about the opposite side (**Alt**: about the centre);
  it is proportional when "Keep proportions" is on (**Shift** turns that the other way round for the drag). Dragging the knob rotates about the box
  centre (**Shift** steps 15 degrees). Esc drops the drag. A handle drag and a card scrub both preview through a `TraceTransform` (scale, then
  rotation, then move; `include/curvy/document/tracelayer.h`) that the tool paints and `SketchDocument::transformTraceItems` commits as one undo step.
  A handle sits where an outline would be pressed, so on a selected shape the press at an edge middle or corner grabs the handle rather than moving it.
  **Scrubbing:** dragging sideways on the label of X, Y, Width, Height or Rotate by on the card scrubs the number (`ToolOption::scrubUnit`,
  `scrubBegin/Change/End`; the same `NumberScrubber` as the Node and Transform panels: Shift a tenth, Ctrl+Shift a hundredth of a unit); the shapes
  and the card fields follow live and the drag ends as one undo step.
- Not built: rotation, cropping, embedding the pixels, snapping to a picture's edges, ordering pictures (they stay in the order they were placed).

## File

`document.trace`: `{ images: [[path, x, y, w, h, opacity, visible], ...], items: [["rect", x, y, w, h], ["polyline", "curve" or "arc" (always 3 points, closed 0), closed, x1, y1, x2, y2, ...], ...], perspective: [[x, y], ...], locked, visible, opacity }`, written only when there is something to say. A picture's `path` is saved relative to the document's folder when both are on one drive (so the pair can be moved together) and resolved against that
folder on load; a file that cannot be read stays as a placeholder box with its place kept. The reader is lenient:
an unknown kind or an invalid shape or picture is dropped. Python: `doc.trace_items` and friends (`docs/py-curvy-module.md`).

## Hiding the perspective guides

`TraceLayer::guidesVisible` (Layer ring G, `trace.toggleGuides`, Python `doc.trace_guides_visible`) switches the rig off on its own: not
painted (not even by the Perspective tool) and not snapped to (`TraceLayer::guidesShown` = layer visible and guides visible is what the
snapper and the ray previews check); the points stay. Not undoable, saved as `trace.guidesVisible` (written always with the layer, read
as shown when absent). Choosing the Perspective tool shows the guides again, since it is for editing them.

## Look (Settings > Drawing)

`TraceLook` (`include/curvy/document/tracelook.h`, held as `Settings::traceLook`, saved in the Drawing group) sets the outline colour and opacity
(default #E040FB, 80%), the perspective guide colour and opacity (#00BCD4, 100%; the opacity scales every alpha the rig paints, so the
fan, horizon, points and the line/polyline tools' ray previews all fade together) and the snap marker colour and radius (#00C853, 5 px;
also the perpendicular mark of the line tool). The painters are static, so `WorkspaceController` hands the chosen look over with
`TraceLook::setCurrent` at start and on every settings change; painters read `TraceLook::current()`. Not part of the document. Not in
the Python module (it is an editor preference, like the theme).

## Not done yet

Resizing a shape by hand (handles), nudging with the arrow keys, copy and paste, the other shapes and tools
(polygon, curve, ellipse), perspective extras (grid lines through a point, rays for the rect and select tools, vanishing points off the page edge handles), a Settings switch for snapping (only Ctrl for now),
canvas drawing tools calling the snapper (waits for the Rectangle tool), and an export that skips the layer (it is never exported).
