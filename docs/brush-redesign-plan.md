# Brush redesign plan: cubic-fitted brush outlines

Written 2026-11-24, decisions recorded the same day (see the end). Tracker SE-09. Why: `docs/pen-pressure.md` (the numbers) and the research: `docs/brush-research.md` (Pudet 1993 and others). Nothing here is built yet.
Read the research first; this plan refers to it by name ("Pudet's border walk" and so on).

## Goal

A pen or mouse stroke drawn with the Paintbrush becomes **one closed outline made of a few dozen cubic Bézier segments**, not thousands of polygon points, and looks the same
as it does now (a convex slanted-oval nib swept along the stroke, its size following pressure). Concretely, on `Resources/samples/perf2.curvy` (23 strokes):

| | now (with the `tolerance` patch, 0.25) | target |
|---|---|---|
| primitives | 2,562 | 23 to about 60 (one closed cubic outline per stroke, a few more where a stroke has corners) |
| points | 46,070 | under 3,000 (anchors and handles, 3 points per cubic segment) |
| artwork memory | 451 KB | under 40 KB |
| cook pass | 4.2 ms | under 3 ms for the whole file; under 0.3 ms to add one stroke |

(Before the patch: 3,774 primitives, 67,886 points.) The marquee, hit test and paint costs that grew with the point count fall with it.

## Decisions already made by the user (2026-11-24)

1. The outline is **fitted to cubics**.
2. **The input asset keeps the number of points.** It only creates or modifies attributes on the input points; the brush node does the reduction.
3. The result should serve the **other brushes and the skeletal strokes** still in `tmp/` (`docs/skeletal-strokes.md`, `docs/graph-brushes.md`).

## What exists today

- **Graph per Paintbrush stroke** (`SketchDocument::appendLook`, `src/sketchobjects.cpp`): `geometry` (the stroke's points with the pressure attribute `w`) -> optional **input asset
  instance** (`inputPressureCurve`, `inputCleanStroke`, and so on; they change `w` and so on, see `docs/input-assets.md`) -> `calligraphy` (jitnodes `strokeNodes.cpp`) -> `curvyFill`.
- **`calligraphy` node**: for every pair of consecutive samples, the nib polygon (16 sides) at both positions, convex hull, one closed primitive each; the non-zero fill unions them. This *is* the
  swept envelope, computed the expensive way and never merged. The `tolerance` parameter added on 2026-11-24 skips samples on straight runs; a patch only.
- **A cubic fitter already exists**: `curvy::CurveFit` (`include/curvy/curvefit.h`, `src/curvefit.cpp`), Schneider's algorithm with Newton-Raphson re-parameterisation, G1 joins, cuts at corners
  of 60 degrees or more, plain geometry (BLPoint), used by the Freehand tool. It lives in curvy, and **a jitnodes node cannot call into curvy**, so the fitter has to move down (see step 1).
- **Arc length and sampling in jitnodes**: `jitnodes/geo/pathMotion.h` (`flatten`, `PathSample` with `x, y, scale` per sample) is what `calligraphy` and `strokeScatter` already walk.
- **Primitives can be cubic** (`PrimKind::cubic`, `3n+1` points; `ShapeGeometry::path`, `outlinePoints` (16 samples per segment), `hitAt` and the painter already handle them, because the Freehand tool and
  the Pen tool make them). A closed cubic primitive is the target output; check the closed-cubic point layout in step 4.

## Design

### The pieces (each plain geometry, testable alone, in jitnodes `src/geo` / `include/jitnodes/geo`)

1. **`CurveFit`** (moved down from curvy, Schneider with re-parameterisation, corners, tolerance). curvy's `CurveFit` then calls it (or is deleted and its callers updated); one implementation.
   Add: a way to give **forced breakpoints** (indices where the curve must be cut and joined with C0 only) and to report the **sample range each curve covers** (needed for width extremes).
2. **`TrajectoryFit`**: takes the stroke's points (x, y plus attributes), returns the fitted trajectory as cubics **and** a polygon of it (de Casteljau flattened at a flatness) with a cumulative
   normalised arc length per vertex. Carries the attributes by arc length: the sample attribute `p_i` at chord length `lambda_i` is interpolated at each polygon vertex's arc length
   (Pudet section 3.4, equation of the pressure profile). Pressure, and any later attribute (speed, tilt), ride the same mapping.
3. **`NibBrush`**: the convex nib polygon (our slanted oval: `width`, `angle`, `roundness`, 16 to 24 sides; also a circle, a flat chisel, any convex polygon later), scaled about its centre by `s(t)` from the
   pressure attribute. Pudet's brush is the same: rigid or "dynamic" with a scale.
4. **`BrushEnvelope`**: Pudet's border walk. For each trajectory polygon vertex `S_k` find the brush vertex furthest to the left (and right) of the tangent line, advancing from the previous
   vertex (the support point moves monotonically round a convex polygon); apply the same-orientation / opposite-orientation rule: follow the brush round the corner, or take a shortcut and **mark
   both points as breakpoints**. Output: the left border polygon, the right border polygon (traversed back), the start border and end border as pieces of the nib outline.
5. **`OutlineFit`**: runs `CurveFit` on the left border, the end cap (taken from the nib outline, not fitted), the right border, and the start cap, with the breakpoints as cuts, and joins them into one closed cubic.
6. **The `calligraphy` node** (jitnodes `strokeNodes.cpp`) becomes the glue: for each input primitive, `TrajectoryFit` -> `BrushEnvelope` -> `OutlineFit` -> one closed cubic primitive with the path's shape key
   and the path's primitive attributes (`transferPrimAttribs`, as now). It keeps the parameters `width`, `angle`, `roundness`, `scaleAttr`, and replaces the patch parameter `tolerance` with the two Pudet tolerances.

New `calligraphy` parameters: `trajectoryTolerance` (default 0.3 document units: the jitter of a mouse is about 0.5, a smooth pen far less) and `outlineTolerance` (default about 1/30 of the nib width, Pudet's
suggestion, never below 0.05). The `tolerance` parameter of 2026-11-24 is removed (its only users are strokes made in the last day; the new default looks the same or better).

### Pressure, speed and the input asset

The input asset is unchanged: it adds or changes point attributes and keeps every point. `TrajectoryFit` reads the attribute the node names (`scaleAttr`, default `w`) and maps it by arc length.
Generalising to several attributes (speed to width, tilt to nib angle) is a later step but the mapping is attribute-agnostic from the start: the node passes a list, today of one.

### Caps, corners, ends

- **Caps** come free from the nib outline (the start and end borders). The pressure at the two ends is whatever the stroke's `w` is there (Pudet forces the pen to be released, `s = 1`, at both ends; we use the
  actual value, and floor the radius so a zero pressure does not collapse the stroke: perfect-freehand clamps at 0.01).
- **Corners** are the shortcut breakpoints of the border walk, plus corners the trajectory fit itself cuts at (60 degrees). At a breakpoint the border is two curves joined with C0.
- **Width extremes.** The fitter must not smooth away the thickest and thinnest points (the Xerox patent's point): keep them as forced breakpoints only if the fit error there exceeds tolerance, otherwise let the
  tolerance decide. Decide with the numbers in step 4.
- **Self-overlap.** The envelope of a stroke that crosses itself crosses itself. Fill is non-zero (already). Hit test and marquee on a self-crossing outline: `ShapeGeometry` works from a flattened outline, so it
  sees the same outline; check marquee `Inside` and `Touches` on a figure-of-eight stroke.
- **A single point or two points** (a tap, a dot): the output is the nib outline itself at the pressure (a closed cubic circle or ellipse), as perfect-freehand does for one point.
- **Closed trajectories are in scope** (user, 2026-11-24). Two different "closed" must not be mixed up: the *output* is always a closed outline (that is what gets filled); a closed *input path* (a
  circle, a rectangle, a stroke that returns to its start) is a path with no ends, so there are no caps and the swept envelope is a **ring: an outer border and an inner border, two closed loops**, not one.
  Pudet does not treat this case, so it is ours to design:
  - `TrajectoryFit` fits the path as a closed curve: the polygon wraps (vertex `K` is vertex `0`), the arc length is cyclic, and the fitter picks its start at a corner (or the point of greatest curvature, else the
    original first point) and joins the last curve to the first with G1 unless that start is a corner.
  - `BrushEnvelope` runs the same walk cyclically with no start or end borders: one left border loop and one right border loop (which is outer and which inner depends on the direction of travel).
  - `OutlineFit` fits each loop as a closed cubic and emits **two closed primitives under the one shape key**, the right loop wound opposite to the left, so the non-zero fill leaves the ring's hole open. (A
    shape is one or more primitives with the same key, as for the letter-and-counter case in `docs/shape-structure.md`.)
  - Where the stroke is wider than the radius of curvature of a tight bend, the inner border folds over itself; the same self-crossing rules as above apply and the non-zero fill still gives the right
    area.
  - The seam: the pressure attribute at the first and last sample may differ; blend over the last few arc-length units so the width does not jump at the start point.
  - The Paintbrush draws open strokes; closed input arrives when a brush is applied to a shape's outline (circle, rectangle, a closed Pen path), which is the reason to have it from the start.
- **Very long strokes.** Fitting time grows with the number of samples. Cut the trajectory at a natural vertex every N (about 400) samples, fit each piece, and let the outline pieces overlap at the cut
  (non-zero union), as the paper suggests ("the same outline is obtained"). Measure before adding it.
- **Degenerate nibs** (`roundness` near 0 gives a line; the border walk still works because the nib is a polygon with a tiny area), width 0 (refused as now), NaN or infinite points (skipped).

### What does not change

The tools (`FreehandTool` records pressure and the preview shows the stroke as it is drawn), the input assets, the fill node, the file format (the node and its parameters are saved as they are), and Python scripting (node parameters appear in the existing wrapper; the fitter and `BrushEnvelope` are plain
classes that can be bound later, designed without global state).

**The live preview** while the pen is down stays the old per-segment hull painting (Pudet does the same: the overlapping polygons of each new segment, then the fit after the pen lifts), so drawing feels
the same. Check `src/strokepreview.cpp` for what it uses and leave it alone unless it calls the node.

## Steps

Each step ends with tests run (`curvyTests`, `jitnodesTests`) and the tracker row updated. Do them in order; stop and show the user after step 4 (the first time the new outline is visible) before step 5.

**0. Baseline and a way to compare.** A comparison helper (test code only): rasterise a geometry with Blend2D at a fixed scale, fill non-zero, and report the area, the pixels that differ from a reference
and the maximum distance of the new boundary from the old one. Record the old node's output for `perf2.curvy` strokes as the reference (compute it in the test with the old algorithm, kept as a test-only
function or via `tolerance` 0, which is the exact old behaviour). Exit: a test that compares two renderings of the old node and reports 0 difference (validates the harness).

**1. Move the fitter down.** `curvy::CurveFit` -> jitnodes `CurveFit` (same algorithm, same tests moved), with breakpoints and per-curve sample ranges added; curvy keeps a thin forwarding class or its callers switch.
Exit: existing Freehand tests and the moved fitter tests pass unchanged; two new tests for forced breakpoints.

**2. `TrajectoryFit` and the arc-length attribute mapping.** Exit: tests for a straight line, a circle (fitted trajectory within tolerance of the samples; arc length monotonic and ending at 1), a noisy line
(fewer cubics than samples), pressure ramps mapped to the right vertices, 2- and 3-point inputs.

**3. `NibBrush` and `BrushEnvelope`.** Exit: tests that the left and right borders of a horizontal line with a round nib are two parallel lines at the radius; with a flat nib at 0 and 90 degrees the width
is thin and thick as in Pudet figure 6; at a sharp turn the shortcut rule fires and marks two breakpoints; a pressure ramp widens the stroke; the walk is linear (time for 10x points is about 10x).
Also: against the old hull union on `perf2` strokes, the envelope polygon covers the same area (within the polygon flatness). **Closed trajectories:** the cyclic walk on a circle with a round nib gives two
concentric circles at radius `R + r` and `R - r`; on a rectangle, four corners handled by the shortcut rule on the inside and the follow-the-brush rule on the outside; the seam of a closed fit is G1 (a circle) or a
corner (a square), found in the right place.

**4. `OutlineFit` and the node.** Assemble start cap, left border, end cap, right border into one closed cubic primitive; replace the `calligraphy` node body; remove `tolerance`; add the two tolerances.
Check the closed cubic point layout with `ShapeGeometry`, the painter and `hitAt`. An open input gives one closed primitive; a closed input gives two (the ring: outer loop and a reversed inner loop under one shape key,
filled non-zero, with the hole open; test that the pixel at the centre of a brushed circle is not filled and that `hitAt` agrees). Exit: `jitnodesTests` calligraphy tests rewritten for the new node (extents, nib angle, pressure, shape keys, refusal of width 0);
the comparison harness shows the new outline within the outline tolerance of the old union on every stroke of `perf1` and `perf2`; point counts at or under the table above.
**Show the user here** (a build, `perf1` and `perf2` open, the old and new overlaid if the harness can draw it).

**5. Integrate and check the app.** `ShapeGeometry` (marquee, hit test) on the new outlines including a figure-of-eight; the Document panel Memory section's figures; the headless marquee timing test
(`MarqueeSample`) and the GUI suites (`test_curvy_marqueemany`, `test_curvy_inputassets`, the freehand ones: ask before running GUI tests). Look at `addStroke` (7 to 8 ms per stroke on `perf2`, not the
cook) and write down what it is.

**6. Tune with the pen.** With `tests/gui/curvyPen.py` (the synthetic pen): width from pressure over a ramp, light touch, fast and slow strokes, a signature-like scribble; adjust the tolerances and decide the
width-extreme rule. Then the input asset strength and widths the user asked for earlier (pressure curve strength, speed to width range, smoothing strength) get measured against this brush, not the old one.

**7. Docs and tracker.** Update jitnodes `docs/strokes.md` (the new `calligraphy` parameters and algorithm), `docs/pen-pressure.md`, `docs/brush-research.md` (what was learned in the build), `docs/tool-index.md` if
the Paintbrush description changes, `docs/py-curvy-module.md` if bindings are added, the tracker (SE-09 to Done, notes with measured numbers), and this plan (mark steps done).

## After this (separate plans)

- **Other brushes** reuse `TrajectoryFit` and the arc-length attribute mapping: `strokeScatter` (stand copies along the fitted trajectory at arc-length spacing; today it walks raw samples), graph brushes
  (the guide path they receive can be the fitted trajectory, far fewer points, faster chunks), and a chisel/flat brush (just another nib polygon).
- **Skeletal strokes** (`docs/skeletal-strokes.md`, `tmp/` port): bending art along a path needs the path as a smooth curve with normals at every length. `TrajectoryFit` gives that, and `measurePath` in the old
  code (flatten and cumulative lengths) is the same arc-length table. Port them as a node (`skeletalStroke`, art in a second input like `strokeScatter`'s) on top of `TrajectoryFit`; the width profile of that
  paper is the same idea as the pressure attribute.
- **Per-sample attributes** beyond pressure (speed to width, tilt to nib angle) through the attribute-agnostic mapping.

## Decisions (made by the user, 2026-11-24)

1. **Tolerance defaults** (trajectory 0.3, outline = nib width / 30, both node parameters): accepted. Shown to the user at step 4 and again after step 6.
2. **Old documents do not matter.** "This is a brand new creation"; the goal is to get it working correctly. So: one implementation, no `hulls` / `fitted` switch, no compatibility code, the `tolerance` parameter of
   2026-11-24 is simply removed, and old strokes may change shape when recooked.
3. **Cubics only.** The per-stroke cost is measured in step 4; if too slow, cutting long strokes first, then Pudet's cheaper equal-arc-length error test.
4. **Closed paths are in scope** (the ring: two closed loops, see "Caps, corners, ends"), because the output must be filled and a brush applied to a closed shape's outline needs it.
