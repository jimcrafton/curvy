# Brush and variable-width stroke research

Written 2026-11-24 for the brush redesign (tracker SE-09; why in `docs/pen-pressure.md`). The Paintbrush / `calligraphy` node makes one hull of about 18
points per pair of samples and never merges them; the user ruled it unacceptable and wants a redesign in which **the outline is fitted to cubics**
and **the input asset keeps the point count while the brush node does the reduction**. This note is what other projects do, so the design can start from it.
The same machinery is meant to serve the other brushes (scatter, art, graph brushes) and the skeletal strokes still in `tmp/` (see "Use for the other brushes").

**How reliable each part is.** Parts marked *read* come from the source or paper itself (fetched 2026-11-24). Parts marked *search* come from search
result summaries only and were not checked against the source. Parts marked *report* come from a delegated reading of a source whose text I did not
see myself. Nothing here is from memory.

## Summary of the ideas worth using

1. **Build the stroke from a convex brush and a smooth trajectory, not from the raw samples.** Fit (or smooth) the trajectory first, take a polygon of the
   brush and a polygon of the fitted trajectory, and compute the two borders of the swept envelope; fit those with Béziers. (Pudet, *read*.)
2. **Each border point is the brush's furthest point to the left (or right) of the trajectory's tangent line.** For a convex brush that is a closed-form
   support-point lookup, linear in the number of points (the search resumes from the previous brush point). No hulls, no union. (Pudet, *read*.)
3. **Fit with a recursive least-squares fitter and a tolerance**, splitting where the fit is poor, and treat sharp turns as breakpoints (C0 joints). (Pudet and
   Schneider, *read* / *search*.)
4. **Pressure rides on arc length.** Map the sample pressures to the fitted trajectory by normalised chord length. (Pudet, *read*.)
5. **Fill with non-zero winding.** The envelope of a sweep may cross itself; every point covered has a non-zero winding number, even-odd would be wrong. (Pudet, *read*.)
6. **Keep the stroke (trajectory, brush, pressure) as the source of truth and the outline as a derived result.** Converting to an outline loses the stroke.
   (Inkscape, *search*; and the point of a node graph.)

## Pudet 1993: Real Time Fitting of Pressure Brushstrokes (read)

Digital Equipment Corp., Paris Research Laboratory, Research Report 29, March 1993 (also Computer Graphics Forum 1994). The text was read from the PDF at
`https://ftp.mirrorservice.org/sites/www.bitsavers.org/pdf/dec/tech_reports/PRL-RR-29.pdf` (the Eurographics page returned 403). It is the closest thing
found to what we want: vector brushstrokes from a pressure pen with an elliptical (calligraphic) or dynamic brush, as closed piecewise Béziers within a tolerance.

**Model (section 3).** A stroke is a convex brush swept along a central trajectory. Its shape is the *envelope*: the points of `S + b` where the tangents of
brush `b` and trajectory `S` are parallel, i.e. `S'(t) x b'(tau) = 0`. For a convex brush there are exactly two such brush points per trajectory position,
one on each side, so the envelope is a left border and a right border. Only convex brushes are handled (non-convex ones are called too expensive for real
time). Only the pressure varies in the paper; the brush angle is fixed.

**Pipeline (3.1 to 3.3).**
1. Fit the digitised trajectory (this removes noise; fitting the borders directly from raw samples "did not give good results, especially when small brushes
   were used"; Gaussian filtering was tried and artists found the result "not faithful enough").
2. Cut the fitted trajectory into a polygon by de Casteljau subdivision (flatness `tol_flat`); cut the brush outline into a polygon too.
3. **Discrete borders.** For each trajectory vertex `S_k`, put the brush centre there. Let `b_jk` be the brush vertex furthest to the left of line
   `(S_{k-1}, S_k)` and `b_{j+n,k}` the one furthest to the left of line `(S_k, S_{k+1})`.
   - `n = 0`: add `b_jk`.
   - `n > 0` and the triangle `S_{k-1} S_k S_{k+1}` turns the same way as the brush is oriented: add the `n+1` brush vertices `b_jk ... b_{j+n,k}` (the border
     follows the brush round the corner).
   - `n > 0` and it turns the other way: add only `b_jk` and `b_{j+n,k}` (a *shortcut*, which the brush's convexity keeps inside the stroke) and **mark both as
     breakpoints**.
   The right border is the same walked from `S_K` back to `S_0`. The furthest-point distance along a convex outline rises to a maximum and falls again, so the
   search for the next point starts at the previous one and walks to the neighbour until the local maximum: almost linear in the number of trajectory points.
4. **Fit each border** with the fitter below. Breakpoints are discontinuities: the border is fitted in pieces between them with C0 joints only.
5. **Ends.** The starting and ending borders are just the brush outline from the first left point to the first right point (and likewise at the end). No
   fitting there, and if the brush is given as Béziers they come straight from subdivision. The outline is start border, left border, end border, right
   border (reversed), one closed curve.

**Fitter (section 2).** Least squares with G1 (tangent direction) continuity at the joints, recursive as Schneider's: fit one curve to the whole run, measure the
error, if too large split in two and recurse.
- *Higher degree, no re-parameterisation.* Plass and Stone / Schneider iterate a re-parameterisation of the samples, which needs Newton-Raphson and the error
  distance each pass. Pudet raises the degree instead: the constrained least-squares system is `(2d-4) x (2d-4)`, closed form, `O(d^3)`; for degree 5 it is 2 : 7
  dearer than cubic, but it drops the re-parameterisation loop, and "the higher the degree the closer the curve". He found **quintics** the best trade of time
  against number of segments; cubics also work (the conclusion says so). **We want cubics**, so the re-parameterisation (or more segments) comes back.
- *Chord-length parameterisation* of the samples; end tangents from a local quadratic interpolant.
- *Cheap error test.* The usual error is the distance from each sample to the closest point on the curve, which needs a fifth-degree root find per sample.
  He uses the distance from each sample to the curve point with the *same normalised arc length* (`D1 >= D0`, so passing it passes the true test), found by
  walking a flat polygon of the curve (de Casteljau, flatness `tol/2`) in parallel with the samples, and stops as soon as the tolerance is exceeded. Pass
  condition `D2 <= tol/2`.
- *The split is at the midpoint*, not at the worst point, because the error is evaluated lazily and the worst point is not known.
- Two tolerances: `tol_t` for the trajectory, `tol_b` (the flatness, typically smaller) for the outline. A good default: a fraction of the brush diameter, about 1/30.

**Dynamic (pressure) brushes (3.4).** The brush scales about its centre by `s(t) = 1 + (e - 1) p(t)` for elasticity `e` (so `e = 1` is rigid, and `s = 1` at the
two ends where the pen is released). The pressure of each sample is attached to its normalised chord length; the pressure at each vertex of the fitted
trajectory is interpolated at the same normalised arc length. Any function of `t` can be mapped the same way, so speed or tilt could drive the width too. Because
the borders are computed from the polygons, a pressure-dependent brush costs nothing extra.

**Live echo.** While the pen is down no fitting is done: the app paints the overlapping brush-envelope polygons of each new segment (brush extrusion). After the
pen is released the echo is erased and the fitted outline appears.

**Numbers.** 20 to 200 samples per stroke (a tablet at about 200 points/s), mean 110; trajectory fit about 20 ms on a 1993 DECstation; the calligraphic E: 231 samples
-> 6 quintics (50 ms) -> an outline of 29 curves (300 ms). Slow beyond about 800 samples; the cure is to cut the trajectory into pieces and fit them one after
another, which gives the same outline.

**Limitations.** Convex brushes only; only dynamic size, not angle; the fit of a long scribble is slow (cut it); fills must be non-zero winding.

**Matches to our problem.** Our brush is exactly this: a convex slanted oval nib, pressure scaling it. What the node does today (a hull per sample pair, filled
non-zero) *is* the envelope, computed the expensive way and never merged. The redesign is Pudet's border walk plus a fitter.

## perfect-freehand (tldraw) (report; short quotes only)

`https://github.com/steveruizok/perfect-freehand`, sources under `packages/perfect-freehand/src/` read by a delegated agent on 2026-11-24 (the agent did not
read `vec.ts`; check the argument order of `lrp` before porting the vector blend). A different goal from Pudet: a good-looking polygon from noisy
input, rendered as a smoothed path, not a fitted Bézier outline. Useful for what it does with real pen input and with caps and corners.
- **Stage 1, stroke points (`getStrokePoints`).** Streamline: each kept point is `lerp(previous, input, t)` with `t = 0.15 + 0.85 (1 - streamline)` (default
  streamline 0.5, `t = 0.575`), so the path lags and smooths. Identical points are skipped. It keeps `distance`, a running length from the start and a `vector` (unit,
  pointing back to the previous point). Points are dropped until the running length reaches `size`. Two input points are expanded to five so a tapered end
  is not dashed; one point gets a second at +[1,1].
- **Pressure.** The input pressure when the device gives it; else simulated from speed: `sp = min(1, dist/size); rp = min(1, 1 - sp); p = min(1, prev + (rp - prev) * sp * 0.275)`
  (fast = thin, slow = thick).
- **Radius.** `radius = size * easing(0.5 - thinning * (0.5 - pressure))` with `size` the diameter; pressure 0.5 gives `size * 0.5` whatever the thinning; thinning 0 gives a
  constant width; negative thinning makes high pressure thinner. Clamped to at least 0.01.
- **Stage 2, outline (`getStrokeOutlinePoints`).** For each point, offset along the perpendicular of the direction (blended with the next vector) by the radius to
  each side. A left or right point is added only when it is more than `size * smoothing` from the last point added on that side (squared-distance test), so the
  point count follows the stroke's length, not the sample count: **about two points per kept sample at most**. Points in the last 3 units are dropped (end noise).
- **Sharp corners.** A corner is a turn over 90 degrees (dot product of consecutive unit vectors below 0, and the previous point was not already a corner). At a
  corner it emits a 13-step half-turn arc on each side (a round join) instead of the offset points.
- **Caps and taper.** Start: round cap of 13 segments, or none when tapering; end: round cap of 29 segments swept through 1.5 turns (to survive sharp end turns), or a
  point when tapering. A taper is an easing of the radius over a distance at the start or end (defaults: ease-out quadratic at the start, ease-out cubic at the end).
  One point: a circle of 13 segments.
- **Output and rendering.** One closed polygon: left points, end cap, right points reversed, start cap. The README renders it as a quadratic path through the midpoints of
  consecutive vertices (each vertex a control point), and notes that the raw polygon can cross itself, so flatten it with a polygon union first if that matters.
- **Defaults** (the code, which disagrees with its README on three): size 16, thinning 0.5, smoothing 0.5, streamline 0.5, simulate pressure on.
- **What to take from it.** The two-stage split (clean the points and add attributes, then offset), the taper/cap options, the distance gate that keeps the point
  count proportional to length, the corner rule. What not to take: it does not fit curves and it does not handle a slanted nib, so the polygon is still a point per sample.

## Skia's variable-width stroker sample (report)

`tools/viewer/VariableWidthStrokerSlide.cpp` (a prototype in Skia's viewer, not product code), read by a delegated agent. An Elber-Cohen style error-bounded
variable-distance offset.
- The width is a scalar Bézier polynomial (the viewer offers degrees 1, 2, 3, 11, 30) times the half width; the inner and outer sides can have separate width functions.
- The path is parameterised over [0,1], each verb getting an equal or an arc-length-proportional share; the width polynomial is split to match.
- **Per segment, one quadratic approximates the offset**: control points `P0 + r(0) n(0)`, `P(0.5-ish) + r(0.5) normalize(n(0) + n(1))`, `P1 + r(1) n(1)` (`n` the unit left
  normal; for a cubic the middle point is the midpoint of the two inner control points). Crude on purpose, because of the error test.
- **Error test and split.** The error polynomial `E(t) = |approx - true offset|^2 - d(t)^2` is written in Bernstein form and bounded by its largest coefficient (convex-hull
  property); above the tolerance (half the largest radius) the segment, and the width function with it, is split at `t = 0.5`. A hard cap of 5,000 iterations ("completely
  arbitrary") silently truncates the output.
- **Joins** are miter only, each side joined on its own, no miter limit; a concave side gets a small loop, which copes with segments shorter than the stroke width. **Caps** are butt
  only. **Closed contours are unsupported** and so are multiple contours. Cusps (zero tangent) are not handled. The fill is non-zero winding and relies on the concave loops.
- The authors' own notes: the approximation is crude, Tiller-Hanson is better in many cases but does not generalise, linear segments and degenerate cases are not handled.
- **What to take from it.** The split-at-half rule with a convex-hull error bound; the width as a function evaluated at the same parameter as the geometry; that every
  stroker needs rules for joins, caps, cusps and closed paths and that a prototype that skips them breaks. Not a model for our code.

## Offsets and fitting in general (search)

- The offset of a cubic Bézier is a degree-10 algebraic curve (Tiller and Hanson 1984), so stroke code always fits it to a tolerance. Skia fits a quadratic to the parallel
  curve directly and subdivides on the error; the `kurbo` crate fits cubics to the offset and notes the segment count grows steeply with accuracy; the Haskell
  `cubicbezier` package's `bezierOffset` takes a distance, a maximum count and a tolerance. The error measure is usually a Fréchet distance. (`https://arxiv.org/html/2405.00127v2`,
  `https://docs.rs/kurbo/latest/src/kurbo/offset.rs.html`.)
- A 1990s patent (US 5,594,855, Macromedia, real time calligraphic curves) offsets a fitted centre curve by half the width on each side, then fits Béziers to the offset points, and
  says to **use the exact tangents of the offset, not estimates**. It also notes that where the stroke direction crosses the pen angle the width goes to about zero, and that exact
  Minkowski sums were too slow for real-time writing, so it approximates. A Xerox patent (US 5,434,959) says the fitter must **keep the points of minimum and maximum width**
  (mark them so the fitter cannot drop them) and treats fitting and expansion as separate steps.
- Schneider's algorithm ("An Algorithm for Automatically Fitting Digitised Curves", Graphics Gems, 1990) is the cubic fitter these papers build on: chord-length parameterise, fit
  one cubic with given end tangents, measure the error, split at the point of greatest error and recurse. (Named in a patent; not read.)

## Inkscape Power Stroke and the SVG proposals (search)

Power Stroke stores width as `(position, width)` knots along the path and outputs a filled outline; recovering the stroke from the outline is not possible, so the stroke
parameters stay the source of truth (a node graph already works this way); closed paths are a known weak spot. The W3C variable-width stroke proposal is still open and asks how
joins and repeated patterns behave when the start and end widths differ. Synfig's Advanced Outline places widths by length or by point index. (`https://wiki.inkscape.org/wiki/PowerStroke`.)

## Murrell's `vwline` (not read)

Paul Murrell's variable-width Bézier lines for R (`https://www.stat.auckland.ac.nz/~paul/Reports/VWline/offsetbezier/offsetbezier.html`, 403 to the fetch tool): sample points along the
spline, multiply the width by the normal for the edge points, add the line ends and joins. Only the search summary was seen.

## Use for the other brushes and the skeletal strokes

- A **brush** here is "a convex outline swept along a trajectory, with a size (and angle) that can change along it". The calligraphic brush is an ellipse; a round brush
  is a circle; a flat or chisel brush is a thin ellipse or a rectangle; all convex, so Pudet's border walk covers them with one routine whose input is the nib polygon.
- The stroke's **attributes** (pressure `w`, and later speed, tilt, angle) are functions of arc length, interpolated at the trajectory's polygon vertices: that is the contract
  between an input asset (makes or changes attributes, keeps the point count) and a brush node (reduces points, builds the outline).
- **Scatter, art and graph brushes** place copies or stretch art along a trajectory and need the same fitted trajectory and arc-length parameterisation; the fitter and the
  arc-length mapping are shared, only the outline step differs.
- **Skeletal strokes** (the Hsu and Lee "skeletal strokes" in `tmp/`: art bent along a path by a skeleton) need a smooth trajectory with a normal at every parameter, which the
  fitted cubic trajectory gives; keep this in mind when the trajectory fit is made a reusable piece.
- Non-convex nibs are out of scope in the paper; if a brush needs one, split it into convex pieces or fall back to the union of hulls.

## Open questions for the plan

1. **Fit the trajectory first, or fit the outline from the raw points?** Pudet fits the trajectory first because raw samples are noisy; our mouse samples are whole
   pixels (jitter about 0.5 px) and a pen's are noisy too, so probably yes. Who owns that fit: the brush node, or a separate node the brush reads?
2. **Cubics, not quintics.** The paper's no-re-parameterisation trick relies on degree 5. With cubics we need the iterated re-parameterisation, or more segments, or a
   better error test. Measure on `perf1.curvy` and `perf2.curvy` (`Resources/samples`).
3. **Breakpoints and corners.** Pudet's shortcut rule marks them; perfect-freehand uses a 90 degree turn rule and round joins. Our fitter must keep the pressure extremes.
4. **Caps.** The brush's own outline gives the start and end borders for free in Pudet's scheme; taper (perfect-freehand) is a pressure-ramp at the ends and is easy to add.
5. **Self-overlap.** Fill non-zero. Hit testing and the marquee (`ShapeGeometry`) then see a self-crossing outline; check they cope.
6. **Live echo while drawing.** Fitting only after the pen lifts, painting the overlapping segment polygons meanwhile, is what the paper does and what our preview strip
   already resembles. Decide whether the tool's live preview stays the old per-segment hulls.
7. **Speed.** Fit time grows with samples; cut very long trajectories into pieces and fit each (the paper's trick), and keep `addStroke` (7 to 8 ms per stroke on `perf2`) out of the budget.

## What the build taught (2026-11-25)

Answers to the open questions above, from `docs/brush-redesign-plan.md` steps 0 to 6:

1. The brush node owns the fit; input assets keep the point count. Cubics worked: `perf2` went from 67,518 to 2,232 points in 23 primitives.
2. Mouse strokes are coarse polylines (9 units between samples, 8 degrees per sample), so the trajectory tolerance must scale with the nib (width/4), not be a fixed small number.
3. Fit error must also be checked at segment middles, and long straight border edges densified before fitting, or a cubic bows between far samples.
4. A global fit re-splits the whole run on every new sample, so the start of the stroke wobbles while drawing. Growing each cubic forward from the previous join and freezing it (trajectory and each border) fixes it; the seam of the outline belongs in the start cap.
5. Self-overlap and figure-of-eight outlines work with non-zero fill; `ShapeGeometry` hit test and marquee cope.
6. Live echo: fitting while drawing is not needed. The old `tmp/` code painted a proxy band straight on the overlay and added the real stroke on release; `strokeproxy` does the same, not through the node renderer.
7. Speed: the cost of `addStroke` was the JSON undo snapshot, not the cook; `Node::clone` removed it (0.1 ms).

## Sources

- Pudet, *Real Time Fitting of Pressure Brushstrokes*, DEC PRL Research Report 29, 1993: https://ftp.mirrorservice.org/sites/www.bitsavers.org/pdf/dec/tech_reports/PRL-RR-29.pdf (also https://diglib.eg.org/handle/10.2312/6902)
- perfect-freehand: https://github.com/steveruizok/perfect-freehand (ports: https://github.com/adil192/perfect-freehand-dart)
- Skia variable-width stroker sample: https://skia.googlesource.com/skia/+/main/tools/viewer/VariableWidthStrokerSlide.cpp
- GPU-friendly Stroke Expansion: https://arxiv.org/html/2405.00127v2 ; kurbo offset: https://docs.rs/kurbo/latest/src/kurbo/offset.rs.html
- Calligraphic curves patent: https://patents.google.com/patent/US5594855 ; variable width lines patent: https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/5434959 ; painting effects patent (Schneider): https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6894694
- Inkscape Power Stroke: https://wiki.inkscape.org/wiki/PowerStroke ; W3C variable width stroke: https://www.w3.org/Graphics/SVG/WG/wiki/Proposals/Variable_width_stroke
- Polar Stroking: https://ar5iv.labs.arxiv.org/html/2007.00308 ; Clipper2 Minkowski: https://docs.rs/crate/clipper2/0.6.0/source/src/operations/minkowski.rs
- Murrell, variable-width Bézier splines in R: https://www.stat.auckland.ac.nz/~paul/Reports/VWline/offsetbezier/offsetbezier.html
