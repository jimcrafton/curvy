# Pen pressure and variable-width strokes

Done 2026-11-22 (tracker PI-08), step 1 of the brush port: pressure first, brushes as graph nodes afterwards.

- A pen contact comes straight from the pointer messages, in every newui view (2026-11-26, SE-14 for the drawing tools, SE-16 for everything): the mouse
  messages Windows makes for a pen start late, so a stroke began with a straight segment and a slider thumb moved only after a long drag.
  `RootView::penMessage` turns the contact into left-button mouse events and handles the messages. `SubView::takesPenDirectly` (default true) lets a view
  refuse. It also does what Windows no longer does for a handled contact: a second tap on the same view, within the system's double-click time and 16 px
  (scaled by DPI), is `onMouseDblClick`.
- Windows still sends some `WM_MOUSEMOVE` during such a contact, at a cursor position left behind at the press (seen as straight lines back to the start of
  slowly drawn strokes), so `RootView` ignores mouse moves until the pen lifts. For the same reason `GetCursorPos` may be wrong during a contact
  (`SwatchStrip::showMenu` uses it; not checked live).
- Still on Windows' mouse messages: a hovering pen, the barrel button, the eraser end, and a view with a drag source (`DoDragDrop` does not work with handled
  pen input). `ConvertPrimaryPointerToMouseDrag` would remove that last case; the SDK declares it, but user32 on Windows 11 build 26100.2605 does not export
  it, so it would have to be loaded with `GetProcAddress`. Windows' press-and-hold right click is not made for a handled contact.
  Microsoft documents handling only some pointer input as undefined behaviour.
- `ToolEvent::pressure` (tool.h): 0..1 while the pen touches and reports pressure, else 1. Filled by `WorkspaceController::toolEvent` from `RootView::penState()`.
- The width lives on the geometry as the **point attribute `w`**: the stroke's width at that point as a multiple of `stroke.width`. `SketchDocument::PathPoint::w`
  (default 1) carries it through `addPath`, `pathPoints` and `setPathPoints`; the attribute is written only when some point is not 1, so a path without pressure
  is unchanged. A merge gives the points of shapes without `w` a 0, so a primitive whose `w` is 0 everywhere counts as having none.
- Nothing in the canvas widens a stroke. A pressure stroke is `geometry` -> `calligraphy` (round nib, angle 0, width = the tool's stroke width, `scaleAttr` `w`) -> fill, so the
  graph cooks plain polygons and hit tests and marquee picking see the real outline. (The first version widened it in `ShapeGeometry` while painting; user ruled
  2026-11-22 that this must be nodes, and it was removed.)
- `FreehandTool` records the pressure per sample (floor 0.05), averages it over +-2 samples at each fitted anchor and stores it as `w`; a stroke whose pressure
  range is under 0.05 (a mouse) keeps `w` at 1 and is an ordinary stroked path. The preview swells with the pen as the stroke will.
- Not done: the Python wrapper does not expose `w` yet, time stamps / tilt (phase B), art, scatter and graph brushes (step 2, calligraphic is done: see `calligraphy` in jitnodes `docs/strokes.md`).
- **Redesigned 2026-11-25 (SE-09, see `docs/brush-redesign-plan.md`):** the `calligraphy` node now fits the trajectory and the outline to cubics (`perf2`: 67,518 -> 2,232 points), and while drawing the Paintbrush shows a `StrokeProxy` band on the overlay (width roughly the nib's, scaled by pressure) instead of running the brush; the real stroke is added on release. The text below is the problem as measured before the redesign. **The Paintbrush / calligraphy design was unacceptable (user, 2026-11-24).** Measured on `Resources/samples/perf1.curvy`
  and `perf2.curvy` (about 23 strokes): 3,774 primitives and 67,886 points, 661 KB. The `calligraphy` node emits one closed hull of about 18 points per
  pair of samples (a 400-sample stroke is 399 primitives and 7,182 points), and the fill takes their non-zero union, so nothing is ever merged into one outline. A
  stroke of 400 samples carries 20 times the points its visible edge needs, and every one is copied by the merge and the object transform, painted
  every frame, and walked by hit testing and the marquee. What was done about it: the node skips samples on straight runs (`tolerance`, default
  0.25 px; 0.25 gives 2,562 primitives and 46,070 points on `perf2`, 0.5 gives 1,839 and 33,056, 1.0 gives 1,281 and 23,012). That is a patch, not a design.
  Decided by the user 2026-11-24: (1) the brush outline is **fitted to cubics** (a handful of anchors per stroke, as the Freehand tool's path already is), not
  a polygon with a point per sample; (2) **the input asset keeps the number of points**: it only creates or modifies attributes on the input points (pressure,
  speed, smoothing of values and so on), and the **brush node does the reduction**. Still to settle: one outline per stroke (left and right edges plus caps; a
  polygon of about 2 points per sample would already be about 9 times fewer than now, cubics far fewer still) and how the fit treats sharp turns, pressure
  changes and the stroke's ends. What other projects do (Pudet's border walk and fitter, perfect-freehand, Skia, offsets and fitting) is in `docs/brush-research.md`; the plan is `docs/brush-redesign-plan.md`. Also look at `addStroke`, which takes 7 to 8 ms per stroke on `perf2` besides the cook.
- The Paintbrush tool is `FreehandTool(context, true)`: `SketchDocument::addPath` with `PathLook::calligraphy` adds a `calligraphy` node between the points and the fill; `w` scales its nib.
