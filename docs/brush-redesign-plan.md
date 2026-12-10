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

- **Graph per Paintbrush stroke** (`SketchDocument::appendLook`, `src/document/sketchobjects.cpp`): `geometry` (the stroke's points with the pressure attribute `w`) -> optional **input asset
  instance** (`inputPressureCurve`, `inputCleanStroke`, and so on; they change `w` and so on, see `docs/input-assets.md`) -> `calligraphy` (jitnodes `strokeNodes.cpp`) -> `curvyFill`.
- **`calligraphy` node**: for every pair of consecutive samples, the nib polygon (16 sides) at both positions, convex hull, one closed primitive each; the non-zero fill unions them. This *is* the
  swept envelope, computed the expensive way and never merged. The `tolerance` parameter added on 2026-11-24 skips samples on straight runs; a patch only.
- **A cubic fitter already exists**: `curvy::curvefit` (`include/curvy/base/curvefit.h`, `src/base/curvefit.cpp`), Schneider's algorithm with Newton-Raphson re-parameterisation, G1 joins, cuts at corners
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

Fixed 2026-11-26: the polygon of a straight stretch has only its ends, so an attribute that bent between them was lost. `TrajectoryFit` now adds vertices wherever an attribute departs from a
straight change between neighbouring vertices by more than `attributeTolerance`; the node sets it to outline tolerance / width.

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
the same. Check `src/document/strokepreview.cpp` for what it uses and leave it alone unless it calls the node.

## Steps

Each step ends with tests run (`curvyTests`, `jitnodesTests`) and the tracker row updated. Do them in order; stop and show the user after step 4 (the first time the new outline is visible) before step 5.

**0. Baseline and a way to compare.** A comparison helper (test code only): rasterise a geometry with Blend2D at a fixed scale, fill non-zero, and report the area, the pixels that differ from a reference
and the maximum distance of the new boundary from the old one. Record the old node's output for `perf2.curvy` strokes as the reference (compute it in the test with the old algorithm, kept as a test-only
function or via `tolerance` 0, which is the exact old behaviour). Exit: a test that compares two renderings of the old node and reports 0 difference (validates the harness).

**Step 0 DONE (2026-11-25):** `tests/coveragecompare.h` (`curvytest::CoverageMask`: non-zero raster of a geometry at 2 px per unit, area, differing pixels, maximum boundary distance both ways) and `tests/test_brushcompare.cpp`. The reference is the document's own cook with every `calligraphy` node set to `tolerance` 0. Baseline on `perf2`: 3,774 primitives / 67,886 points, area 101,600.9; the shipped default (0.25) 2,562 / 46,070, area 101,178.0, 5,610 pixels differ, **maximum boundary distance 4.21 units** (the skipping patch is looser than its tolerance; the new node is to beat it). Step 4 compares against the tolerance-0 reference, with the old node still present until then.

**Step 1 DONE (2026-11-25):** `jitnodes::CurveFit` (`geo/curveFit.h`) with `breakpoints` and `Anchor::index`; `curvy::curvefit` forwards to it (kept as the BLPoint face, so Freehand is untouched).

**Step 2 DONE (2026-11-25):** `jitnodes::TrajectoryFit` (`geo/trajectoryFit.h`): returns anchors, flattened vertices, normalised arc length, attributes per vertex and the vertex of each anchor. Noisy flat lines split into 19 anchors for 301 samples at +-0.1 noise because the end tangent came from 4 noisy samples; FIXED: CurveFit tries three tangent reaches (6 x tolerance, 10% and 30% of the part) and keeps the fewest curves, now at most 3 anchors.

**Step 3 DONE (2026-11-25):** `NibBrush` and `BrushEnvelope` (`geo/nibBrush.h`, `geo/brushEnvelope.h`). Differs from Pudet in detail: support corners per segment; the outside of a turn walks the tip, the inside takes the crossing of the offset segments; when they do not cross, a step along the path becomes one midpoint (a zigzag of a tip edge would defeat the fitter) while a step across the path (hairpin) keeps both points and marks breakpoints. Verified against the old union of hulls (under 0.2 percent of sample points differ). Closed trajectories work in `BrushEnvelope` (two loops); the closed fit in `TrajectoryFit` (cyclic, seam at a corner) is NOT built yet and belongs to step 4.

**Step 4 DONE (2026-11-25), show the user:** `OutlineFit` (`geo/outlineFit.h`) and the new `calligraphy` node. On `perf2` against the exact old per-step hull union: 3,751 primitives / 67,518 points -> 23 primitives / **4,818 points** (the plan said under 3,000: not met, see step 6), area 0.9 percent smaller, worst boundary distance 3.0 units, typically 1.2 to 1.4. Lessons from real strokes: (1) mouse strokes are coarse polylines (9 units between samples, 8 degrees per sample), so `trajectoryTolerance` 0.3 chased every corner (196 anchors for 350 samples); it is now automatic, width/8; (2) the fitter measured its error only at the samples, so a curve could bow 5 units between two far samples: it now also checks the middle of each segment; (3) long straight edges of a border must be densified before fitting or a curve spanning one edge takes a tangent from the far side of a corner. Not done: seam of a closed input (fitted as an open path, C0 at the seam), a `hitAt` check on a brushed closed path, `perf1`, the 400-sample cut.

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

**Step 5 headless part DONE (2026-11-25):** `tests/test_brushcompare.cpp` has `BrushedOutline` (a figure-of-eight: hit along the whole path, none outside; marquee Inside/Touches incl. the crossing) and a perf2 timing test. On perf2: marquee Inside + Touches 0.39 ms per pair, 2500 hit tests 36 ms; one of the 23 strokes lies off the 1080 page, so a page marquee takes 22. curvyTests 1168. GUI suites run 2026-11-25 (29 suites, 206 tests, green); the user looked at the Document panel Memory figures live. **Step 5 is complete.** Next: step 6.

**`addStroke` cost (measured 2026-11-25):** it is the undo snapshot, not the cook. `commitGraphEdit` calls `jitnodes::snapshotNetwork`, which writes the new `geometry` node (all its points and point attributes) as JSON5 text (`writeNode` + `dump`, `serialize.cpp`). Measured with a calligraphy stroke: 150 samples 1.4 ms, 600 samples 5.2 ms (about 9 us per sample, so a real 800-sample pen stroke is the 7-8 ms); `artwork()` after it is 0.3 ms; the cost hardly grows with the document (1.5 ms at the first stroke, 3 ms at the 40th, from the persistent node map). The brush redesign does not change it.

**FIXED (2026-11-25, jitnodes, uncommitted):** `Node::clone()`, `Node::copyStateFrom()` and `virtual Node::hasSameStateAs()` (node.h; a node type's own fields travel through its `save`/`load` into an in-memory `FieldTransfer`, a text-derived state such as a wrangle's limits is rebuilt through `stringChanged`). `NodeSnapshot::text` became `NodeSnapshot::state` (a shared clone); `snapshotNetwork`, `sameGraph` and `restoreSnapshot` use the three calls and no JSON; asset instances now reuse their clone by `revision()` like every other node. Geometry is shared by handle (a `GeometryHandle` is const). `History::storedBytes` is now an estimate. Numbers, release build, 30 strokes already in the document:

| case | before | after |
|---|---|---|
| jitnodes: add a 150-sample stroke node | 0.9-1.1 ms | 0.03 ms |
| jitnodes: add an 800-sample stroke node | 4.8-5.2 ms | 0.07 ms |
| jitnodes: replace the geometry of a node (800 samples) | 9.4-10.1 ms | 0.07 ms |
| jitnodes: undo / redo of an add (800 samples) | 0.006 / 1.2-1.9 ms | 0.003 / 0.003 ms |
| jitnodes: undo of a geometry replace (800 samples) | 1.2 ms | 0.001 ms |
| curvy `addStroke`, calligraphy look, 150 / 600 samples | 1.45 / 5.3 ms | 0.11 / 0.10 ms |
| curvy `addStroke`, with an input asset | not measured | 0.17 ms |

Tests: jitnodesTests 324 (new: clone, `hasSameStateAs`, wrangle clone, custom fields clone, the stroke timing test), curvyTests 1169 (after the wrangle fix; the first run failed `WrangleCodeTest.undoAndRedoTakeTheDeclaredParametersAwayAndBack` because the limits come from `stringChanged`). `copyStateFrom` is structural (drops the time caches) only when expressions, keys, spare parameters or strings are involved: a plain float restore as structural cost 0.09 ms of undo in the 2000-node subnet test.

**6. Tune with the pen.** With `tests/gui/curvyPen.py` (the synthetic pen): width from pressure over a ramp, light touch, fast and slow strokes, a signature-like scribble; adjust the tolerances and decide the
width-extreme rule. Then the input asset strength and widths the user asked for earlier (pressure curve strength, speed to width range, smoothing strength) get measured against this brush, not the old one.

**Step 6 tolerance tuning DONE (2026-11-25):** swept both tolerances on `perf2` (test `perf2PointsAndErrorForTheTwoTolerances`): defaults changed to trajectory `width/4` (was `width/8`) and outline `min(width*0.075, thickness*0.3)` (was `min(width/30, thickness/8)`), i.e. 2.0 and 0.6 at width 8. `perf2` 4818 -> 2979 points (target 3000 met), `1-strokecurvy` 882 -> about 590; area -0.68% against the old hull union. The worst boundary distance rose from 3.0 to 5.74, but only at the thin tip of strokes 3 and 12 (the fitted curve smooths the raw samples' kink there), identical at outline 0.5 and 0.6 in the zoomed pictures (test `snapshotOfTheWorstSpotsAtTwoOutlineTolerances`, writes PNGs when `CURVY_SNAPSHOT_DIR` is set); the user judged the difference immaterial. Four jitnodes calligraphy tests that check exact extents now set the old tolerances explicitly. Synthetic-pen strokes (pressure ramps, scribble) and the input-asset strength measurements against the new brush are NOT done yet.

**Start-of-stroke wobble FIXED (2026-11-25, user saw it live):** the global `CurveFit` re-split the whole run and took its start tangent from reaches proportional to the total length, so every new sample could move the early curves (measured on `perf2` prefixes: 9 of 19 strokes moved their first 40 units by 1.3 to 8.1). New `curvefit::Mode::forward` (`TrajectoryParams::forward`, set by the calligraphy node): each cubic is grown from the previous join as far as it fits (doubling, then bisection), kept, and the next starts there with the tangent from `windowTangent` (samples within 6 tolerances either side). Now 18 of 19 strokes do not move at all; the fast U-turn of stroke 9 moves 6.5 while its first cubic is still the live tip. Side effect: `perf2` 2979 -> 2877 points, area -1.18% (was -0.68%), worst distance 5.04. Freehand still uses the global mode. Tests: `curveFitForward*` (jitnodes), `perf2StartOfTheTrajectoryHoldsStillWhileTheStrokeGrows`.

**Wobble, second half (2026-11-25, user: "there's still wobble"):** the trajectory was stable but the node's outline was not: `OutlineFit` fitted the ring (left border, end cap, right border reversed, start cap) as one global cyclic run, so its seam and splits moved with the stroke length (measured on the real outline within 30 units of the start: 15 of 19 strokes moved 1.5 to 7.1). New `OutlineFit::openStrokeCubic`: the seam sits in the middle of the start cap (depends only on the first stretch), and the left and the right border are each fitted forward in stroke order (`curvefit::fit` got optional `startAlong` / `endAlong` so both halves share one tangent at the seam and at the end-cap middle, the live tip). Now 14 of 19 strokes move under 0.5 (worst 2.43, a fast U-turn whose first cubic is still the live tip). Side effects: `perf2` 2877 -> 2232 points, worst distance vs the old hull union 5.04 -> 2.83, area -0.55%. Closed trajectories and single points still use `closedCubic`. Tests: `perf2StartOfTheOutlineHoldsStillWhileTheStrokeGrows`; `calligraphyTrajectoryToleranceSmoothsJitterButFollowsABend` now also sets `outlineTolerance` since the default one smooths 0.1 jitter.

**Proxy while drawing (2026-11-25, user: "draw with a proxy shape, then on release draw the real thing; the old `tmp/` code had something like that for brushes ... it might not draw through the node renderer"):** a first attempt (a `calligraphyDraft` hull-union node used by the session's preview chain) was WRONG and was removed again. What `tmp/src/canvastools.cpp` `paintPencilPreview` did: for the Paintbrush it drew the proxy straight onto the canvas overlay with Blend2D, never through a document or node renderer: an outlined band (a dark pass, then a slightly narrower light pass, round caps) as wide as the brush reaches, each piece scaled by the pen pressure at its ends, with the raw path as a 1 px red line down the middle; the real stroke was added on release. Today `Tool::paintOverlay(BLContext&) const` (called by `WorkspaceController` for the current tool) is that hook; `FreehandTool` already uses it for its no-input-asset fallback.

**Proxy built (user: "the width doesn't have to be 100% accurate but pressure and so on must be picked up"):** new `curvy::strokeproxy` (`include/curvy/document/strokeproxy.h`, `src/document/strokeproxy.cpp`): the old band painted straight onto the overlay (dark pass, narrower light pass, red centre line, each piece as wide as the mean of its two ends' scale). Band width = the nib's mean diameter, `nibWidth * (1 + roundness / 100) / 2`. `FreehandTool::paintOverlay` paints it in Paintbrush mode while drawing: the points and scale (`w`) come from the session's preview when an input asset is chosen (so smoothing and pressure curves show), else from the raw samples and the pen's pressure. `StrokeSession::setBrushInPreview(false)` (set by the tool for the Paintbrush) makes the session's private preview chain stop before the brush, so no fitting runs while drawing; `finish()` adds the same real stroke as before. Tests: `StrokeProxy.*`, `StrokeSessionTest.withoutTheBrushInThePreview...`. Other brush tools (scatter, skeletal) can use `strokeproxy` or add their own overlay painter the same way.

**Pen tuning, headless (2026-11-25/26):** `tests/test_brushpen.cpp` runs synthetic pen strokes (ramp, light touch, slow dense, fast sparse, scribble at nib 8 and 24) through the node against the hull union. (1) The automatic trajectory tolerance is now `clamp(width/4, 0.05, 1)`: at `width/4` a nib 24 on a tight scribble was 9.9 units and 8.4% area off, now 3.2 and 1.4%; `perf2` 2232 -> 2454 points, start stability unchanged; configurable per node through `trajectoryTolerance` (0 = automatic). (2) **Fixed (user: with the proxy drawing, wobble matters less):** where the nib runs along its long axis at light pressure the stroke is about 1 unit wide, narrower than twice the outline tolerance, and the two borders fit into one, leaving a gap (22.8 units of boundary missing on the slow wave). The automatic outline tolerance now follows the stroke's thinnest scale (taken as at least 0.3): worst 1.4, light-touch area 0.74 -> 1.006. Costs: `perf2` 2454 -> 3732 points (a fixed tolerance gave 2454; the old target of 3000 is dropped), and the outline start moves a little while a stroke grows (4 of 19 under 0.5, worst 3.08), which the node no longer shows live. A per-sample tolerance in `CurveFit` would give both, if ever needed. Input-asset strengths against the new brush are not measured yet.

**Step 7 docs DONE (2026-11-25):** jitnodes `docs/strokes.md`, `docs/pen-pressure.md`, `docs/brush-research.md` ("What the build taught") and `docs/tool-index.md` updated. Open: the synthetic-pen tuning and input-asset strength measurements of step 6, the tracker row.

**Settled by the user 2026-11-26:** the `perf1` comparison is dropped; speed to width works; the point count (about 3,700 on `perf2`) is good. The long-stroke cut is
dropped. **Closed paths DONE 2026-11-26:** hit and marquee tests for a brushed circle and square pass; the join turned the circle's outline 11.4
degrees, fixed in `TrajectoryFit` and `OutlineFit` (jitnodes `docs/strokes.md`). **Outer corners DONE 2026-11-26:** the
kink in the middle of the arc round a sharp corner (76 degrees on a square) is gone (arcs marked for `CurveFit`); a point sharper than about 22
degrees was cut off flat (the nib walked the wrong way), fixed; the automatic outline tolerance is capped at 0.6, because a wide nib bulged.
Demo: `Resources/samples/scripts/brushCorners.py`. **Shapes given by
corners DONE 2026-11-26:** brushing a four-point rectangle or a polygon rounded it (28 units off on a rectangle); a polyline without `t` now keeps its
corners. **Uneven corner arcs DONE 2026-11-26** (seen live in `brushCorners`): sides swelled and dipped next to each
round corner. Adjacent arcs are now kept apart, arcs are fitted apart from straight sides, wide nibs have more sides, and `ShapeGeometry::hitAt`
no longer misses a point level with an outline joint.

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
