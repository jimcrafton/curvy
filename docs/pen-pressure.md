# Pen pressure and variable-width strokes

Done 2026-11-22 (tracker PI-08), step 1 of the brush port: pressure first, brushes as graph nodes afterwards.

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
- The Paintbrush tool is `FreehandTool(context, true)`: `SketchDocument::addPath` with `PathLook::calligraphy` adds a `calligraphy` node between the points and the fill; `w` scales its nib.
