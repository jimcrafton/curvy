# Shared points in jitnodes: indexed primitives (DG-59 to DG-61)

Status: **decided 2027-01-02** (the owner chose to do meshes properly in jitnodes before PN-16; decisions in section 6 as recommended).
Written against curvy `v2` at `86a2454`, jitnodes `c69f322`. A working brief for Claude. **The owner makes all commits: Claude never commits
or pushes.** One step per session; each ends with `tools/stepCheck.py`. Tracker rows DG-59 to DG-61 (section 8). PN-16 (mesh gradients)
waits for this plan and builds on it.

## 1. What there is

- jitnodes geometry (`include/jitnodes/geo/geometry.h`, `src/geo/geometry.cpp`): points with point attributes; primitives with primitive
  attributes. A `Primitive` is `start`, `count`, `closed`, `kind` (`polyline` or `cubic`): **a run of consecutive points it owns**. Two
  primitives cannot share a point, so a mesh (four patches meeting at a corner), a network of lines meeting at a point, or cells sharing
  an edge need copies kept in step by hand.
- Attribute classes are `point` and `primitive` only. `append` and `concat` join geometries; `.jngeo` files (version 1.1) and curvy's
  documents store geometry; snapshots share geometry by handle (DG-52).
- About 15 files in jitnodes and 21 in curvy walk a primitive's points through `start` and `count` (the painter, hit testing, PathPoints,
  the edit node, exporters, transforms, fitCurve, resample and others).

## 2. The model

- **Indexed primitives, opt-in.** A primitive may be **indexed**: its `start` and `count` then point into the geometry's **vertex list**
  (`vertices_`, one `uint32_t` point index per entry) instead of into the points. Several primitives can name the same point, so moving
  that point moves every primitive that uses it. A primitive that is not indexed is exactly what it is today, and geometry without indexed
  primitives has no vertex list at all: nothing already written changes, and costs nothing more.
- **Every kind can be indexed:** polylines and cubics (lines and paths that share end points; cells that share edges) and the new kinds:
  - `triangles`: a triangle list (indices in threes);
  - `coons`: Coons patches (12 indices per patch: four corners and eight edge handles, in PDF type 6's order);
  - `tensor`: tensor-product patches (16 indices per patch, PDF type 7's order).
  The new kinds are always indexed. One primitive can hold many triangles or patches (a whole mesh is one primitive with one set of
  primitive attributes).
- **One way to read a primitive's points:** `Geometry::pointIndex(prim, i)` and a range type (`primPoints(prim)`) give point indices for
  both forms; all code reads through them, so indexed and plain primitives look the same to a node that only reads points.
- **No vertex attributes** (decision 2): values that belong to a corner of one primitive rather than to the point (Houdini's vertex
  attributes, UVs) are left for later; mesh colours are point attributes (shared corners share a colour, as PDF's meshes with shared edges do).
- **Removing points** renumbers the vertex list; an indexed primitive that names a removed point loses that triangle or patch (and is
  removed when none is left); a plain primitive behaves as today.

## 3. Rules

- Geometry with no indexed primitive behaves and performs exactly as before: every existing test passes unchanged, and a timing test
  shows no slowdown.
- No node may read an indexed primitive through `start` and `count` as if they were point indices: every such place either reads through
  `pointIndex` / `primPoints`, passes the primitive through untouched, or refuses it with a clear node error ("does not take meshes").
  A check (a test or a grep in `stepCheck`) finds new direct uses.
- Shared points are shared everywhere: a transform, a wrangle, the edit node, Direct Select move a point once.
- Snapshots share the vertex list by handle (DG-52's rule).

## 4. Steps

### DG-59 The core: indexed primitives in jitnodes geometry

- `Primitive` gains an `indexed` flag (or the kinds say so; say which in the As built); `vertices_` with accessors; the new kinds
  `triangles`, `coons`, `tensor`; `pointIndex`, `primPoints`; helpers to add an indexed primitive and to validate one (indices in range,
  counts fit the kind).
- `append`, `concat` (with its thread pool and merged tables) offset the indices of the parts; point removal and compaction renumber them;
  copying and equality include the vertex list; attribute code is unchanged (point and primitive classes as now).
- `.jngeo` version 1.2 (the vertex list and the new kinds; 1.1 files load as before); curvy's document format stores them (say how in
  file-formats.md); snapshots share the vertex list; `sameGraph` and hashing include it.
- The rule check of section 3 (a test that lists every use of a primitive's `start` / `count` outside the geometry core, with an allow
  list that the audit of DG-60 empties).
- Tests: indexed polylines and cubics sharing end points; a triangle list and a Coons and a tensor mesh with shared corners; `pointIndex`
  for both forms; concat and append offset indices (with and without a pool); removal renumbers and drops what it must; validation refuses
  bad indices and counts; `.jngeo` 1.2 round trip and 1.1 still loads; document round trip; a transform moves a shared point once; a
  wrangle on points changes every primitive that shares them; snapshots share the list; timing with no indexed primitives unchanged.

**As built (2027-01-02).** jitnodes' page on it is `3rdparty/jitnodes/docs/indexedPrimitives.md`.

- **The mark:** a flag, `Primitive::indexed`, at the end of the struct, in what was padding (still 12 bytes, and `{start, count, closed, kind}`
  still makes a plain primitive). The kinds alone could not say it, since polylines and cubics come in both forms. `triangles`, `coons` and
  `tensor` must have it.
- **The vertex list** is held by a shared handle, null without indexed primitives, and copied only when one of several holders changes it: copies, undo
  steps and a frozen node share it. `sameGeometry` compares it, so `sameGraph` does; graphs are compared and not hashed, and `.jngeo`'s
  checksum covers it. `memoryBytes` and `unsharedBytes` count it.
- **Reading and making:** `pointIndex`, `primPoints`, `addIndexedPrimitive`, `setVertices`, `primitiveProblem` (the validation). `addPrimitive`
  throws for an indexed primitive that does not fit, so a node that copies one without its list gives a node error, not bad geometry. One
  whose list happens to fit is not caught: that is DG-60's work.
- **Joining:** `append` and `concat` (pool and merged tables too) offset indices and starts; `copyToPoints` and `extractPrimitives` as well.
- **Removing:** `removePoints` in `topology.h`, which `blast` uses. A mesh loses the cells that name a removed point; an indexed curve loses
  those segments and may become several primitives with the same attributes; an indexed polyline loses the point, as a plain one does.
  `blast` on primitives keeps a point that a staying primitive names. `resizePoints` refuses to cut off a named point.
- **Flattening:** `flattenCurves` gives an indexed curve points of its own as a polyline; `blast` flattens only plain curves, as before.
- **Files:** `.jngeo` 1.2 (section 8, a flag bit, the kinds), written only when there is a vertex list, otherwise the same bytes as 1.1. `.curvy`
  and graph JSON: `vertices` and a fifth number in `prims` (`docs/file-formats.md`); the file version stays 5.
- **The check:** `tools/checkPrimitiveUses.py` with `tools/primitiveUses.txt`, run by `PrimitiveUsesTest` and `stepCheck.py`. Each file has
  the number of uses it may still have; more fails, and fewer asks for `--shrink`. The core it does not look at: `geometry.h`, `geometry.cpp`,
  `geoFile.cpp`, `serialize.cpp`. It reads text, not types; on 2027-01-02 it was compared with clang's list of every use of the two fields
  (both marked deprecated for the run) and found the same ones, apart from the editor, which curvy does not build.
- **Time without indexed primitives,** before and after, best of 2 s each, in ms: 50,000 `addPrimitive` 0.93 / 0.91, 2000 appends 0.40 / 0.41,
  concat of 20,000 parts 2.18 / 2.17, with a pool 2.93 / 2.96, copyToPoints 0.46 / 0.47, save 1.20 / 1.19, load 1.32 / 1.34; best of three
  runs: flatten 12.16 / 12.40, blast 4.53 / 4.55, extract 5.05 / 5.12. Those differences are within what runs differ by. A test
  (`plainGeometryPaysNothingForIndexedPrimitives`) keeps the struct's size and bounds the cost of `primPoints`.
- **Order of work:** the audit below was collected after the core was written, not before as asked. It covers only code outside the core, plus
  `topology.cpp`, whose lines are those after this step.

**Where a primitive's `start` and `count` are read or changed outside the core** (DG-60 starts here; the numbers are uses). `count` means the same
in both forms; `start` does not.

jitnodes, 14 files, 229 uses:

| File | `start` | `count` | Lines |
|---|---|---|---|
| `jitnodes/editor/viewportCanvas.cpp` | 6 | 6 | 229, 230, 232, 233, 234, 235, 237, 246, 249, 250, 254 |
| `jitnodes/editor/viewportController.cpp` | 2 | 1 | 176 |
| `jitnodes/python/pyPythonNode.cpp` | 5 | 7 | 103, 104, 193, 194, 195, 198, 580, 585 |
| `jitnodes/src/geo/pathMotion.cpp` | 1 | 3 | 27, 30, 31, 62 |
| `jitnodes/src/geo/raster.cpp` | 1 | 3 | 425, 426, 429, 430 |
| `jitnodes/src/geo/svgExport.cpp` | 9 | 5 | 64, 65, 116, 120, 123, 125, 133, 134, 137 |
| `jitnodes/src/geo/topology.cpp` | 24 | 28 | 14, 15, 109, 115, 127, 135, 139, 141, 188, 192, 195, 210, 227, 232, 233, 235, 236, 242, 279, 401, 405, 413, 416, 431, 464, 465, 466, 469, 509, 518, 519, 520 |
| `jitnodes/src/graph/curveNodes.cpp` | 6 | 10 | 242, 243, 244, 245, 247, 411, 412, 413, 415, 419 |
| `jitnodes/src/graph/generateNodes.cpp` | 4 | 3 | 160, 161, 162 |
| `jitnodes/src/graph/generativeNodes.cpp` | 2 | 2 | 55, 58, 59, 60 |
| `jitnodes/src/graph/particleNodes.cpp` | 7 | 8 | 64, 66, 1096, 1097, 1098 |
| `jitnodes/src/graph/shapeNodes.cpp` | 28 | 38 | 70, 71, 72, 73, 74, 123, 130, 165, 166, 167, 168, 171, 232, 233, 234, 236, 237, 238, 260, 261, 274, 278, 280, 316, 317, 318, 320, 362, 370, 372, 381, 387, 408, 509, 510, 511, 512, 516, 684, 685, 687 |
| `jitnodes/src/graph/strokeNodes.cpp` | 8 | 8 | 175, 244, 245, 246, 247, 254, 274, 280, 298, 418, 419 |
| `jitnodes/src/graph/topologyNodes.cpp` | 2 | 2 | 87, 308 |

curvy, 23 files, 106 uses:

| File | `start` | `count` | Lines |
|---|---|---|---|
| `src/document/artworkpainter.cpp` | 2 | 1 | 333 |
| `src/document/artworksnaps.cpp` | 3 | 7 | 189, 190, 217, 221, 223, 225 |
| `src/document/cameranode.cpp` | 1 | 1 | 276 |
| `src/document/imagenode.cpp` | 2 | 1 | 142, 145 |
| `src/document/inputattributes.cpp` | 1 | 1 | 118, 119 |
| `src/document/lightnode.cpp` | 1 | 1 | 71, 89 |
| `src/document/paintcolumns.cpp` | 2 | 1 | 51 |
| `src/document/pathediting.cpp` | 2 | 1 | 258 |
| `src/document/pathpoints.cpp` | 9 | 5 | 118, 123, 128, 134, 135, 223, 564, 577, 585 |
| `src/document/rendernode.cpp` | 1 | 1 | 110 |
| `src/document/scattershapes.cpp` | 1 | 1 | 81, 82 |
| `src/document/scenelights.cpp` | 3 | 2 | 65, 124 |
| `src/document/shapegeometry.cpp` | 5 | 10 | 84, 87, 92, 100, 103, 105, 113, 151, 154, 160, 163, 302 |
| `src/document/sketchcameras.cpp` | 1 | 1 | 253 |
| `src/document/sketchclipboard.cpp` | 1 | 0 | 449 |
| `src/document/sketchobjects.cpp` | 1 | 4 | 1318, 1522, 1935, 1936, 1955 |
| `src/document/sketchunseen.cpp` | 2 | 1 | 192 |
| `src/document/textpath.cpp` | 6 | 6 | 156, 157, 174, 175, 177, 188 |
| `src/io/pathgeometry.cpp` | 1 | 2 | 137, 138, 142 |
| `src/io/svg/svgtextwriter.cpp` | 2 | 1 | 110 |
| `src/ui/graph/geometrytable.cpp` | 1 | 1 | 82, 83 |
| `src/ui/panels/nodepanel.cpp` | 2 | 4 | 1743, 1744, 1745, 1747, 1748 |
| `src/ui/tools/freehandtool.cpp` | 2 | 1 | 414 |

Nodes that copy primitives whole with `addPrimitive` or `addShapePrimitive`, and so need the vertex list carried over (they are in the
tables too): `cameranode.cpp:293`, `inputattributes.cpp:121`, `pathpoints.cpp:594`, `scattershapes.cpp:84`, `sketchobjects.cpp:1354`,
`pathgeometry.cpp:141`, jitnodes `strokeNodes.cpp:260` and `447`, `topologyNodes.cpp:90`, `shapeNodes.cpp:30`.

### DG-60 The node audit

- Every node in jitnodes and curvy and every place in curvy that walks primitives (the list from DG-59's check): for each, say whether it
  **handles** indexed primitives (and make it read through `pointIndex`), **passes them through** untouched, or **refuses** them with a
  node error; a table in the As built. Transform, wrangle, noise, merge, copy-to-points, attribute nodes, the edit node: handle. fitCurve,
  resample and the stroke nodes: handle indexed polylines and cubics, refuse patches and triangles. Others as fits.
- A test per node with an indexed input (handled correctly, passed through unchanged, or the error).
- The check's allow list ends empty.

**As built (2027-01-02).** All 335 uses are gone and `tools/primitiveUses.txt` has no entries: any new use of `start` or `count` outside the
core fails the build's tests. What the step decided:

- **Helpers** in jitnodes' `topology.h`: `hasMeshes(geo)`; `refuseMeshes(geo, name)`, which throws "`<name>`: does not take meshes (triangles or
  patches), only lines and curves"; `withOwnPoints(geo, name)`, the same paths with points of their own.
- **A node that makes new points** along a path reads it through `primPoints` and gives plain primitives. **A node that only moves points or
  writes attributes** keeps the primitives and the list as they are, and a shared point moves once.
- **Shared points where each path would want its own value:** `smooth` moves one to the mean of where its paths would put it, and leaves it where
  an open path ends; `peak` adds up the normals of all its paths, as it does for the sides of one; `pathMotion` has to write a different arc
  length per path, so its paths get points of their own. `springs` joins points along lines, so lines that share a point hang together.
- `sort` changes only the order of the primitives when points are shared.

The nodes of jitnodes:

| What it does | Nodes |
|---|---|
| **Keeps them**, meshes too | adsr, attractor, attribBlur, attribCreate, attribString, biquad, blast (drops cells of a mesh), boids, colorRamp, copyToPoints, delay, edit, fbSink, fir, foreach (each piece has the points it names), groupByString, lattice, lloyd, merge, mirror, mix, noise, null, oscillator, particles, polar, relax, remap, render, shapeTransform, solver, sort (by length: refuses meshes), switch, transform, twist, voices, warp, wave, wrangle |
| **Flattens the curves**, keeps lines and meshes | flatten |
| **Keeps lines and curves, refuses meshes** | springs; strokeClean when it drops no points; strokeScatter (the path; the artwork can be anything) |
| **Reads lines and curves, gives new ones with points of their own, refuses meshes** | bevel, calligraphy, curveSample, grow, join, offset, pathMotion, resample, ribbon, scatter, strokeClean when it drops points, subdivide |
| **Keeps lines, flattens curves, refuses meshes** | smooth, peak (takes meshes with `nx` and `ny` given, or radially) |
| **Uses the points only**, its output is its own | colonize, flow, fluid, gasField, streamlines, trail, voronoi |
| **Guides**: reads lines and curves, refuses meshes | the guide inputs of particles (its first input is kept) |
| **No geometry of its own to settle** | circle, ellipse, fbSource, generate, line, lsystem, polygon, reactionDiffusion, rect, star; fileCache, fileRead, fileTrail and geometry (give what the file or the parameter holds, DG-59); imageOut; instance, subnet, subnet0, subnet2 to subnet4, subnetInput (pass on what is inside); samplePlayer |

The nodes of curvy:

| What it does | Nodes |
|---|---|
| **Keeps them**, meshes too | curvyFill, curvyStroke, curvyTextAnimator, curvyObject |
| **Draws lines and curves, leaves meshes out** (DG-61) | curvyRender, curvyProxyRender |
| **Reads the first line or curve** | curvyGlyphs (text on a path) |
| **Takes no geometry** | curvyArtboard, curvyCamera, curvyImage, curvyLight, curvyText; curvyBloom, curvyFlare, curvyFringe, curvyGrade, curvyGrain, curvyVignette (pictures) |

There is no `fitCurve` node, which this step names: fitting is the `CurveFit` class, and the nodes that use it (calligraphy) are in the table.

Elsewhere in curvy:

- `ShapeGeometry::path` and the outline that region selection uses read shared points and give nothing for a mesh. So until DG-61 a mesh is not
  drawn, hit, selected on the canvas or exported, where it was drawn as one line through its points before. Nothing says so yet.
- Bounds (the painter's culling, scene lights, the path picker, unseen glyphs, paint fitting) and the snapper's box count a mesh's points; the
  snapper gives it no anchors.
- `PathPoints` has no contours for a mesh. `moved()` writes only the points that changed, so an anchor two paths share moves for both.
  `written()`, for a change of the number of points, gives paths points of their own and refuses geometry with a mesh.
- `setPathPoints` with another number of points and `setPathClosed` refuse a path that names its points.
- `cameras::parallax` carries the vertex list over when it drops a plane behind the camera.
- The node data table shows the first point as `start`, and says "triangles", "Coons patches", "tensor patches" or ", indexed".
- jitnodes' SVG export outlines each triangle and patch; its editor's viewport does too (checked by compiling only, curvy does not build it).
  `rasterize` fills closed primitives, so it leaves meshes out.
- **Python**: `geo.add_indexed_primitive(points, closed, kind, key)`, `primitive_points(i)` and `is_indexed(i)` in the Python node;
  `primitive(i)` gives the first point as `start` (`3rdparty/jitnodes/docs/python.md`).

**Tests:** in jitnodes `indexedAudit()` in `testMain.cpp` holds the table above; a test cooks every node in it with shared lines and curves, and
again with triangles and a patch, and another fails when a node type is not in it. Nodes that rebuild paths are compared with the same paths on
points of their own. curvy's nodes, paths, camera, text on a path, data table and Python node are in `tests/test_indexedprimitives.cpp` and
`tests/test_pythonnode.cpp`; a new `curvy...` node type without an entry fails there.

**Time without indexed primitives,** jitnodes before and after this step, 4000 lines or curves of 49 points, best of two runs, in ms: smooth 3.44 /
3.26, offset 4.15 / 4.25, bevel 6.88 / 6.63, peak 1.71 / 1.53, resample 1.20 / 1.20, subdivide 3.56 / 3.62, ribbon 3.65 / 3.60, curveSample 5.17 /
4.99, pathMotion 4.30 / 4.59, springs 3.10 / 3.21, sort 1.19 / 1.28, scatter 1.43 / 1.52, calligraphy 304.7 / 306.0, strokeClean 10.36 / 10.44,
flatten 1.48 / 1.49, blast 2.87 / 2.87, mirror 1.07 / 1.20. mirror's own code did not change, so differences of that size are what runs differ by.
Every node gave the same points as before. scatter was 44 % slower at first, from copying points one by one; it copies whole runs again.

### DG-61 Indexed geometry in curvy: drawing, picking, editing, files

- The artwork painter draws indexed polylines and cubics as paths (through `primPoints`); triangles and patches are drawn by the mesh
  renderer of PN-16 (until then, outlined in the canvas and skipped in renders, with a note).
- Hit testing and the Snapper read through `primPoints`; Direct Select and the Pen on indexed paths: a shared point is one point (selecting
  it selects it for every primitive that uses it; moving it moves them all); the edit node's offsets are per point, so shared points move
  once.
- SVG and PDF export of indexed polylines and cubics as ordinary paths (each primitive its own path); PathPoints and Python's `Path` read
  them.
- A small example: a "network" of three lines meeting at one point, built from Python; dragging the shared point moves all three ends.
- Tests for each.

**As built (2027-01-02).** Only curvy changed; jitnodes and newui did not.

- **A shared point is one point in `PathPoints`**, so Direct Select, the Pen, the path commands, the edit node and Python's `Path` need no rules of
  their own. Each contour still has its own anchor there, counted as before; `withShared` gives the anchors on the same points and `onePerPoint` one for
  each point.
  - Moving, converting, typing and deleting one does it to all of them. The selection holds all of them, and counts ("1 point selected") count points.
  - A handle two curves share is one handle. When it turns, the handle opposite turns on each curve by that curve's type.
  - The point type is stored once per point. A contour whose own two handles do not show that type reads as the one they show, so breaking a handle on
    one curve leaves the others smooth.
  - A point several contours share has no handle lengths on the card: there is no one pair.
- **Adding and removing points keeps the rest shared** (in DG-60 the paths got points of their own). `written()` joins what comes from one point and is
  still in one place. When only places and types change, the points keep their numbers, so point edits and a mesh in the same geometry stay right.
  - An added point is the contour's own, also on an edge that two paths share: only the path that was clicked gets it.
  - Cutting at a shared point separates the piece after the cut; the piece before keeps sharing. Closing or joining with two ends that become one halfway
    leaves others that were on them behind, unless the ends were in one place.
  - Simplify keeps shared points. Average counts each once.
  - Points cannot be added to or removed from a geometry that also has a mesh ("does not take meshes"); they can be moved. The Pen, the path commands and
    Python say so.
- **Meshes** until PN-16:
  - The canvas outlines each triangle and patch in a thin grey line over the artwork (`CanvasView::paintMeshes`), also with the parallax shown. Camera view,
    the Preview panel, renders and exports leave them out: `ShapeGeometry::path` is empty for a mesh, and what is drawn goes by it.
  - `ShapeGeometry::outline` has the cells too. Picking, the region selection, the selection outline, dimensions, the pivot and the boxes of items go by it. A mesh is hit
    without a fill or stroke.
  - The snapper has each corner of a mesh once. Its points are not edited yet: no anchors.
  - The note: selecting a shape with a mesh says "... has a mesh: it shows as an outline here, and renders and exports leave it out"
    (`SketchDocument::meshHint`). SVG and PDF exports warn "1 mesh left out".
- **SVG and PDF** write every indexed line and curve as a subpath of its shape, as they do for plain ones. They read `ShapeGeometry::path`, so the writers
  changed only for the warning.
- **The example:** `Resources/samples/scripts/pythonNodeNetwork.py`, a Python node with three lines that name one point. Dragging the middle moves all three
  ends through an edit node; Make Path bakes it into a path that still shares the point.

**Tests:** `SharedPointsTest` and `SharedPointsToolTest` in `tests/test_indexedprimitives.cpp`, `PythonNodeSampleTest.theNetworkScriptMakesThreeLinesThatShareAPoint`.

**Time without indexed primitives:** `ShapeGeometry::path`, 4000 shapes of 49 points, old and new in one run, in ms: lines 0.512 / 0.508, curves 0.411 /
0.406. A first version that read meshes and paths by the same code was 15 to 28 % slower; plain paths have their own loop again.

## 5. Order

DG-59 → DG-60 → DG-61 → PN-16 (docs/gradients-plan.md, rewritten for meshes as indexed geometry when it starts).

## 6. Decisions (owner, 2027-01-02: as recommended)

1. **Indexed primitives are opt-in** (plain primitives unchanged), rather than making every primitive indexed (Houdini's model for
   everything): the same power for new kinds, no cost and no risk to what exists. Recommended: opt-in.
2. **No vertex attributes for now** (per-corner values); point attributes only. Recommended: later.
3. **New kinds `triangles`, `coons`, `tensor`**, one primitive holding a whole mesh. Recommended: yes.
4. **Nodes that cannot handle meshes refuse them with a clear error** rather than guessing. Recommended: yes.

## 7. Not in this plan

Vertex attributes; polygon faces and 3D meshes; half-edge or other adjacency structures (neighbours of a point); welding and unwelding
commands (a later "fuse points" node); the mesh renderer and mesh editing (PN-16); the warp lattice (ED-08) and rigging (AN-08), which will
use shared points.

## 8. Tracker

- New: DG-59 the core; DG-60 the node audit; DG-61 indexed geometry in curvy. Ids checked with `nextId` on 2027-01-02 (DG-59 is next).
- PN-16: notes that it waits for DG-61 and will be rewritten on indexed geometry (mesh geometry with shared corners made by a mesh node,
  the Fill node's paint input taking it, the mesh's points edited with Direct Select and the Gradient tool, keyed by edit-node poses).
- ED-08 and AN-08: notes that they will use shared points.
