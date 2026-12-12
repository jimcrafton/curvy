# curvy design notes

## Status
- `src/` and `include/curvy/` are the sketch demo (newui-demos/demos/sketch) ported as-is: namespace `curvy`, flat file names kept
  (`sketchdocument.h`, ...), `Resources/curvy.newui` is the old sketch layout.
- `3rdparty/newui` and `3rdparty/jitnodes` are git submodules.

## Build notes
- The project is C++17 throughout (newui's `delegate.h` does not compile as C++20). jitnodes upstream is C++20 but only used
  `std::bit_cast`; it builds as C++17 once that is replaced (`jitnodes/core/bitCast.h`).
- jitnodes' CMakeLists is not used: Blend2D embeds asmjit under a private ABI namespace, so jitnodes gets its own asmjit static build.
- reflectgen needs `3rdparty/newui/tools/reflectgen/.venv` (`python -m venv .venv`, `pip install -r requirements.txt`).

## Phases
1. Port the sketch demo and build it (done).
2. Use a jitnodes `Network` directly from the document code; cook artwork objects from it.
3. Map the document model (paths, shapes, strokes) onto graph nodes; hide the graph in the default UI, expose it in advanced mode.
4. Skeletal strokes (see `Skel Strokes.docx`). In progress on a separate branch, not yet merged here.
5. Replace the sketch UI with new mockups converted through the `html-mockup-to-newui` skill.

## Phase 2: GraphDocument
`GraphDocument : newui::Document` owns a `jitnodes::Network`; `SketchDocument` derives from `GraphDocument`. The graph layer knows
nothing of sketch types (paths, layers, artboards), so it can be unit tested alone.

- **One undo stack.** `UndoStack` (newui) is moved into `GraphDocument` and shared. jitnodes' own `History` is not used: it is a
  second linear stack and could not interleave with sketch edits. Graph edits instead use
  `snapshotNetwork(net, &previous)` before and after the edit and push `{label, restoreSnapshot(after), restoreSnapshot(before)}`.
  Snapshots share the text of unchanged nodes and restore touches only the nodes that differ, so cooked caches survive undo.
- **Edit API (all one undo step each):** `addGraphNode`, `removeGraphNode`, `connectGraphNodes`, `setGraphParam`, `renameGraphNode`.
  A drag edits live and commits once, like `commitGeometry`.
- **Cooking.** `GraphDocument::cook(NodeId)` wraps `Network::cook`; `changed()` marks affected nodes dirty and repaints.
- **File format.** *(Superseded 2026-11-07: the native file is now `.curvy`, JSON5 text holding the graph as data, see
  `native-format.md`; SVG and `.skb` remain readable, SVG writable as an export.)* Originally the document was SVG: `saveNetwork()`
  text is embedded in a dedicated element (namespaced, ignored by other SVG readers); `GraphDocument` exposes `graphToText()` /
  `graphFromText()` and the SVG reader/writer call them. A load goes through `Batch`, and a failed `loadNetwork` leaves the old
  graph intact.
- **The model as it stands (2026-11-08).** The graph is the document. Everything after this bullet is the dated history of how it got here; read this bullet first.
  * **Objects.** Every object has a shape node: `curvyPath` (curves in its geometry parameter `curve`, jitnodes cubic primitives), `curvyShape` (star, polygon, rounded
    rectangle, arc: a `kind` plus the numbers of the shape, cooked by the generator the canvas handles and Shape box share), `curvyText`, `curvySymbol` or `curvyImage`.
    After it come a `curvyTransform` (translate, rotation, scale, shear, pivot; a parent's transform is optional input 1) and the appearance chain (`curvyFill`,
    `curvyStroke`, `curvyEffect`). Name, flags, opacity, blend mode and type are stored on the shape node. A hand edit of a `curvyShape` puts a frozen `curvyPath` after it.
    There is no separate "live shape" object kind; the generator-backed one (`addLiveShape`) was removed on 2026-11-08.
  * **Structure.** Groups and layers are `curvySubnet` nodes (scopes, addressed by `NodeRef`). Each scope's `paint` merge node lists what it paints, back to front:
    a reorder of its inputs reorders objects, and a reorder of layer subnets reorders layers (DG-09). The graph dock's Back and Forward buttons make that reorder
    (`SketchDocument::movePaintItem`); the Flow view has no dragging. The base layer's objects stay in the root.
  * **`SketchObject`** is a cached mirror of its nodes, kept in step by `syncPathNodes`, `syncAppearanceNodes` and the pull functions at the start of `changed()`;
    it stays for read speed (making it a pure view is DG-20, optional).
  * **Files.** `.curvy` (JSON5, `docs/native-format.md`) stores the graph and nothing about objects; objects are rebuilt from it. SVG and `.skb` remain readable and SVG
    writable as an export.
  * **Undo.** One stack in `GraphDocument`; graph edits are snapshot pairs, object edits use `GeometryState` and `LayerState` payloads beside them.
  * **Not in the graph on purpose.** Handle orientation (`frameAngle_`, `groupAngle_`, `quadFrame_`) and document-level settings (artboards, guides, swatches, libraries).
  * **Where the rest is.** `docs/graph-migration-roadmap.md` (what is left), `docs/node-only-plan.md` (node-only document), `docs/dg04-layers-subnets.md`,
    `docs/ui-design.md` ("The graph is the document").
- **History: first slice (2026-10-18), superseded.** A graph-driven "live shape": a `SketchObject` held a node id and its outline was the cooked polyline of that node.
  `GraphDocument` (`graphdocument.h/.cpp`) and the shared undo stack came from this slice and are unchanged. Each document's `Network` has one thread (`Network(1)`),
  since scratch documents are created freely. The `<metadata><jitnodes:graph>` SVG storage of this slice was replaced by `.curvy`.
- **History: live shapes replaced by `curvyShape` (2026-11-04).** `curvyShape` (`shapenode.h/.cpp`) with Bypass and Freeze: jitnodes has generic `Node::setBypassed`,
  `Node::setFrozenGeometry` and `Network::freezeNode` (saved inline in files, snapshots, undo and paste), and the graph dock has Bypass and Freeze buttons. Plan and
  stages: `docs/graph-migration-roadmap.md` B (DG-10); the UI side is in `docs/ui-design.md` ("Graph tree").
- **History: direction change (2026-10-18), done.** The graph became the document, with layers and groups as subnets and the `bezierPath` idea realised as `curvyPath`
  with jitnodes cubic primitives. The dated entries below record each step.
- **Path nodes (2026-10-24, first step of the direction change).** Every Line/Rect/RoundRect/Ellipse/Polygon/Polyline/Path object has a `curvyPath` node
  (`pathnode.h/.cpp`, registered by `GraphDocument`) whose string parameter `d` holds its curves (M/L/Q/C/Z, six significant digits - what the SVG and
  .skb files keep); its cook is the flattened polyline, so other nodes can read it. For now the object is still edited directly and the node is a
  **mirror**: `SketchDocument::syncPathNodes()` (from `changed()`) creates missing nodes, rewrites those whose object's `geometryRevision()` moved,
  and removes orphans, so every edit, undo, delete, duplicate and load is covered without touching the `setGeometry` call sites. A restored object
  gets its old node id back. Live shapes keep their own node and are skipped. Files without a graph get nodes on load.
  **Authority (2026-10-24):** `commitGeometry` writes the node in the same step as the object (`writePathNodes`), and a graph edit, undo or redo
  that changes a node's text is adopted by the object (`pullPathNodes`, via `GraphDocument::setGraphString`) unless the object was edited since its
  node was written - so a freshly loaded file (object newer) keeps the SVG's curves. Live drag previews still touch the object first; the node
  catches up at commit. Text, symbol and image objects have `curvyText`, `curvySymbol` and `curvyImage` nodes: `d` is the outline, plus the words,
  font, size, placement, style and warp (text), the definition id (symbol) or the picture name (image). A text node's words are adopted back
  into the object; which symbol or picture an object shows is mirrored only, since definitions and pixels live in the document. Still to do: layers
  and groups as subnets, selection and hit-testing by node, storing the graph in .skb.
- **Appearance as nodes (2026-10-24).** Each entry of an object's appearance stack is a node chained after its shape node, bottom to top: `curvyFill`
  (paint, opacity, blend, visible), `curvyStroke` (the same plus weight, cap, join, miter, align, arrows, brush, dashes and width profile) and `curvyEffect`
  (kind, amount, tint, softness, offsets, radius). They pass the shape through and carry the look as parameters: every number is a float parameter, a
  colour is its colour space plus four components plus alpha, and the gradient stops, point-gradient points, dashes and width points are small geometry tables (one point per row).
  `AppearanceParams` (include/curvy/document/appearancenode.h) is the plain-value form of one node; two looks are the same exactly when their params are equal.
  Authority works as for curves: `SketchDocument` keeps what each node held when it and its object last agreed (`appearanceSynced_`), so an object edited
  since wins and writes the node, and a node edited since (graph edit, undo, redo) wins and `itemFrom` changes only the fields that differ, leaving the
  rest at full double precision. A number that went through the graph is the node's float. Which items an object has is read from the graph (the chain
  of appearance nodes after its shape node), so loading an SVG needs no extra attributes; `appearanceChains_` makes an unchanged object cost nothing
  per edit. Not yet: patterns and brushes are held by id (looked up in the document's libraries), colour swatches are not nodes, a Fill node cannot be
  shared by several objects, and the Appearance panel still edits the object (which writes the node). An embedded graph is about 760 bytes per object
  now (jitnodes' compact save leaves out parameters that still have their default).
- **Bezier curves in jitnodes (2026-10-24, both steps done).** `jitnodes::Primitive` has a `kind` (`polyline`, `cubic`). A cubic primitive holds
  SVG-order control points (anchor, out handle, in handle, anchor ...; open 3n+1 points, closed 3n ending on the first anchor), so handles are ordinary
  points: transform, wrangle and noise nodes move them with their anchors and a point attribute on an anchor (pressure, tilt, width) is just a point
  attribute. `hasCurves`/`flattenCurves(tolerance)` in `geo/topology.h`; resample, subdivide and blast flatten curves first; a `flatten` node;
  `geometryToSvg` writes cubics as paths; copyToPoints/append/concat keep the kind. **Native storage:** a node can hold a geometry parameter
  (`Node::declareGeometry`, `setGeometryParam`, `geometryParam`; `sameGeometry`), saved with the node (`"geometries"`: points, primitives, attribute
  arrays as `{name, values}` entries because the JSON5 reader rejects keys like "n.x"), restored by undo snapshots, clips and asset updates like any
  other parameter. `curvyPath`, `curvyText`, `curvySymbol` and `curvyImage` hold their outline in the geometry parameter `curve` (a figure of straight
  lines is a polyline, any other a cubic; quads are raised exactly) and cook it as it is; the `d` text is gone, `pathToText`/`pathFromText` remain for
  Copy/Paste path data and the text warp. Coordinates are float32 (the cooked precision). `geometryFromPath`/`pathFromGeometry` convert; objects are
  only rebuilt from a node whose curve differs from theirs by more than 1e-5 relative, and attributes on anchors stay while a move or undo keeps the layout
  (`geometryFromPath(path, keepAttributes)`). `GraphDocument::setGraphGeometry` is the undoable edit. After loading a file the object and its node
  may differ in the last digit a file holds; they are treated as in agreement within 1e-4. **Costs and gaps:** an embedded graph is much bigger than
  the path text it replaced (SVG metadata now holds every node's arrays, written compact); `.skb` still stores no graph (the nodes are made from the
  objects on load, so attributes on anchors are not kept there) because the duplicate would swell the format - fixed when objects stop holding a
  second copy of their curves. Files saved with the earlier `d` text nodes fail to load their graph and get nodes made from their objects. The
  jitnodes edit is in the 3rdparty/jitnodes working tree: **commit and push it, then bump the submodule.** Next: layers and groups as subnets,
  selection and hit-testing by node, the node view (the graph tree mockup), objects as pure views of their nodes.
- **Transform node (2026-10-24).** Each shape node is followed by a `curvyTransform` node (six float parameters a b c d e f, an SVG matrix), wired between the shape and the
  object's appearance nodes; its cook is the shape's geometry moved by the matrix. The shape node now holds the outline **as drawn**, and the matrix is the sum of every
  `SketchObject::transform()` since (move, rotate, scale, shear, flip; a warp is not a matrix and is not in it). Paints are laid out on the outline before the matrix
  (`paintFrameBounds()`) and carried by it (`paintToPage()`), so gradients, point gradients and patterns follow all of those; the SVG writer adds the matrix to
  `gradientTransform` and PDF to the shading pattern's matrix. Authority is as for the other nodes: an object edit writes curve and matrix, a graph edit or undo that
  changes either rebuilds the outline as matrix x curve (`pullPathNodes`). Files: `data-paint-matrix` in SVG, version 3 of `.skb` (a version 2 file, or one with only a
  frame angle, gets a rotation). A graph saved before this has no transform nodes; they are added on load and the shape nodes are rewritten as drawn. Not yet: moving the matrix
  out of the object so selection and handles read it from the node.
- **Perspective warp and paints (2026-10-25).** A perspective warp bakes into the outline (control points mapped) and into `SketchObject::paintWarp()` too: a projective map
  `PaintWarp` of the plane the paints are laid out on, so a paint sits at `paintToPage() . paintWarp()`; a warp of page-to-page map H stores `A^-1 H A W`, and later moves, rotates
  and scales only grow `paintToPage()`. The canvas draws a warped gradient, point gradient or pattern flat on its own box and resamples it through the inverse map
  (`setWarpedPaintStyle`, at most 2048 px a side; strokes too). Persisted: `data-paint-warp` in SVG, a bit of the placement byte in `.skb` v3; undo restores it through
  `GeometryState`. Not yet: the SVG and PDF *pictures* of a warped gradient or pattern are still the unwarped paint (needs an image fill; the data round-trips), the paint-editing
  overlays and handles read the affine part only, and the warp is not in the transform node (it is in the shape node's curve).
- **Transform node parameters and parents (2026-10-25).** The node's parameters are translateX/Y, rotation (degrees), scaleX/Y, shear (degrees) and pivotX/Y, composed as
  translate x pivot x rotate x shear x scale x pivot^-1 (any 2D affine matrix, a flip is a negative scale; the order is fixed because it adds no reach in 2D). A new node pivots
  about the middle of its shape. The graph box follows the numbers while a shape is dragged. **Parents:** `SketchObject::parent()` and `SketchDocument::setParent` (undoable, loops
  refused). A child's transform node takes its parent's transform node as an optional input 1; each transform node's output geometry carries its page matrix as details
  `w0`..`w5`, so a child cooks as parent x own placement, and the node holds the placement *relative to the parent* (`worldTransformOf` follows the links). Transforming a parent
  (`transformObjects`, and the drag, panel, rotate 90, flip and transform-again paths through `snapshotSelection(true)`) carries its descendants; a loaded graph's links give
  objects their parents. UI: Object > Parent > "Parent to Last Selected" (the last object selected becomes the parent of the others) and "Release Parent", one undo step each
  (`parentSelection`, `releaseParent`). Not yet: align/distribute and the nudge paths do not carry children, and `.skb` stores no parent.
- **Selection and picking by node (2026-10-25).** `selectedNodes()` / `setSelectedNodes()` (placement nodes), `objectOfNode()` (shape, placement or appearance node to its object) and
  `hitTestNode()`. `placedOutline(object)` is the outline the graph makes (shape node's curve carried by `worldTransformOf` its transform node); `hitTest` and the marquee/lasso
  test that, with the object's cached bounds only ruling out far objects first. **DG-03 stage 3 (2026-10-25):** `selectionBounds` and `selectionFrame` (so the handles, the
  Transform panel and the drag origin) are measured on `placedOutline()` too (`outlineBounds`). `placedOutline` falls back to the object's own path for a driven object (its
  chain's cook lives only in the object) and for one edited since its node was written (a drag in progress). The outline is cached per object (by its geometry revision; cleared
  when the graph changes or time moves a node) and `findById` is indexed, because measuring a 2000-object selection took 10 ms; it is now 0.5 ms (0.15 ms mid-drag), and a timeline
  step on that graph went from 23 to 1.5 ms with jitnodes changes (`Network::dependsOnTime` skips plain-number parameters; `setTime` keeps a list of the nodes that have an
  expression, keys or a subnet, rebuilt after any edit that can change it, and returns whether any node was affected; `GraphDocument::timeChanged(bool graphAffected)`). Not yet: `frameAngle` and the accumulated matrix are still the object's,
  the object still holds its own path copy (the staging for removing it: make `geometry()` a cache refreshed from the node, then drop it from `.skb`), and
  `selection_` is still a list of object ids underneath (the node ids are mapped to it). **DG-03 stage S2 (2026-10-25):** every placement edit (drag move/resize/rotate/shear,
  the transform tools, numeric Transform panel and hold-scrub, align, distribute, rotate 90, flip, Transform Again) goes through `SketchDocument::placeObjects`, which writes the
  transform nodes (and a text object's strings) first and refreshes the object from the same numbers; its undo step is `commitPlacement`. A whole-graph `GraphSnapshot` costs
  135 ms at 2000 objects, so undo restores the touched nodes' numbers instead (plan in `docs/dg03-node-truth.md`). `paintWarp` is a text parameter of the transform node.
- **Point ids and tags (2026-10-25).** How tags work and how to use them: `docs/point-tags.md`. Every point of a shape node's curve has an int attribute `id` (`kPointIdAttrib`) that travels with it through the nodes (and into saved
  files). `geometryFromPath` numbers a new shape's points 0..n-1; when the object is edited and its points are added or removed, the points still where they were (matched in order,
  64-point lookahead) keep their `id` and every other attribute, and new points get ids above all the old ones. Research behind it: Houdini renumbers points on delete and the
  recommended practice is a stable `id` attribute; Blender loses groups wherever a node rebuilds geometry without carrying the attribute; CAD calls it the topological naming
  problem. **Tag node** `curvyTag` (Houdini's Group Create, points only): passes its input through and adds the point group `group.<name>` (jitnodes' int attribute). Selectors,
  any of which picks a point: `ids` ("3,7,10-14"), `every`/`offset` (every nth anchor), `box` ("x0 y0 x1 y1" in the shape's own space); `kind` narrows to any, anchors, handles,
  corners or smooth (a cubic's handles follow their anchor); `operation` joins with a group of that name already on the input (replace, union, subtract, intersect). A tag may sit between
  a shape and its transform (`shapeBehind` looks through it). **UI:** in the direct-select tool Ctrl-click an anchor to tag or untag it (the document's active tag, "tag1"), tagged anchors
  get an orange ring; Object > Points has Tag Picked Point, Untag Picked Point, Clear Tag and Move Tagged Points. `SketchDocument::tagPoints/clearTag/taggedIds/taggedPositions/pointIdNear`
  keep the tag node's `ids` (one undo step each). **Move Points** (`curvyMovePoints`, `addMovePoints`) is the "Group parameter" of the transform: translate, rotate, scale, shear and
  pivot (in the shape's own space) applied to the points of one group only (all when empty). It is a node of its own, not a parameter of the placement transform, because the placement
  is one rigid matrix that the object, its paints and its children all share. An object with a move-points node in its chain is **driven** (`drivenBy`, `adoptChain`): its outline is
  what the chain cooks, moving or rotating it only changes the placement matrix, and the shape node is never written from it, so drawing on a driven object snaps back. Not yet: a
  way to name or switch tags (the canvas always uses "tag1"), multi-point tagging (marquee), a Group parameter on other nodes, ids kept through a move-and-insert in one edit, and tags
  that follow ids through join, reverse and simplify.
- **Expressions (`fx`), time and the timeline (2026-10-25).** jitnodes already evaluates float parameters from expressions (`sin(time) * 50`, `frame`, `pi`, `node.param`
  references) and from keyframes at `Network::time()`; curvy now exposes it. `GraphDocument::setGraphExpression` (one undo step, returns the parser's message for a bad one) and
  `setTime` (not an undo step; `SketchDocument::timeChanged` refreshes the objects that follow it). The placement and move-points cooks read the *resolved* values
  (`resolvedTransformOf`), so an expression or key drives them; an object whose chain has an expression, keys or a move-points node (or whose parent's does) is **driven**
  (`drivenPlace`, worked out once per graph change): it shows what the chain cooks at the current time and an edit of its outline snaps back to the expression. `ExpressionField`
  (`include/curvy/expressionfield.h`) is the text field of the parameter box: a number is stored, any other text (or text after "=") becomes the expression, a lone "=" clears it, and a
  driven field shows "=expression" in the accent colour with a bar down its left edge. **Done 2026-10-25: the PropertyEditor pattern.** The Visual Designer in
  `code/cpp_codetools/extension/NativeEditControls` (PropertiesGrid) draws the value of each property row itself and only creates an editor for the row the user clicks. The graph
  dock's parameter box now works that way: `ParamGrid` (`include/curvy/paramgrid.h`) paints every row (caption, value, key diamond, colour/gradient chip, slider) and moves one
  `ExpressionField` ("graphDetailEditor") over the clicked value; the dock keeps only what a row does (`DetailRow`: apply, scrub, node, param) and fills the grid's `Row`s. Caption drag
  scrubs through `NumberScrubber` (an instance with `onBegin`/`onChange`/`onEnd`/`onUnit` delegates, shared with `NumberScrubber::attach`; the grid exposes the same as delegates too, no
  listener classes). A `Choice` row (click steps to the next option, Shift+click the previous) serves the Tag and Move Points boxes and the Paint/Spread rows. Keys: the diamond at the right of a number is clicked, or Ctrl+K in the editor, to key
  the number at the current time (hollow between keys, filled on one). The grid is not reflected, so GUI tests read a value by opening its editor (`param_value` in tests/gui).
  **Timeline bar** (`TimelineBar`, mockup `docs/mockups/timelineBar.html` -> `Resources/timelineBar.newui`): First, Previous, Play/Stop, Next, Last, a frame field, a scrubber over
  0..48 and the frame rate, along the bottom of the canvas; the View ring's Timeline slot (M) shows it (no menu item yet). The document's time is frame / fps (`Network::fps()`, 24);
  Play runs a 16 ms timer by the wall clock and loops; every move calls `SketchDocument::setTime`. Callbacks into it are guarded by a liveness flag, because the views and the model
  outlive the object while the window closes (an unguarded handler crashed `--check-workspace` at exit; the same `+=` lambdas capturing `this` in `GraphDock` and `DockController`
  have the same exposure). Not yet: `key` (keyframes in the fields), easing curves, the frame range and fps as document settings (saved), the ruler, keyed rows and dopesheet from
  `animation.html`, a key for Play, per-frame caching.
- **Risks.** Node ids must stay stable across undo (restoreSnapshot preserves them); the Network must not be edited while cooking.
- **DG-04 spike S0 (2026-10-28), layers/groups as subnets.** 2000 shapes' Transform nodes inside a subnet versus flat in the root (plus 2000 outside, release build,
  `snapshotNetwork`/`restoreSnapshot`): edit one node + snapshot 21 ms vs 2.0 ms, undo 22 ms vs 0.8 ms, redo 27 ms vs 0.8 ms, full snapshot 39 vs 50 ms, save/load about the same
  (35/51 ms vs 28/49 ms). A subnet's contents are one text in the root snapshot, so every edit inside rewrites it. Over the 5 ms budget, so the decision is **option B**: structure nodes
  (`curvyGroup`/`curvyLayer`) in the flat root network, members referenced by links; real subnets wait for the Symbols/Library step. Plan: `docs/dg04-layers-subnets.md`.
- **jitnodes hierarchical snapshots (2026-10-28).** `NodeSnapshot` gained `child` (a `GraphSnapshot` of the subnet's contents); a subnet's own text no longer includes its graph and keeps a
  node revision like any other node. `snapshotNetwork` recurses with the previous child snapshot (per-node text reuse inside subnets), `restoreSnapshot` diffs the child network in place
  instead of reloading it (the child `Network` object, untouched nodes and their cook caches survive), `sameGraph` compares children. Asset instances still have no child snapshot (their graph comes
  from the definition). Same 2000-shape measurement as the spike: edit+snapshot 1.1 ms (flat 1.5), undo 0.6 ms (0.7), redo 0.6 ms (0.7), so option A no longer has an undo-cost problem;
  its remaining cost is the (network, id) pair change in curvy. Tests: jitnodes `snapshotsOfSubnetsRestoreThemInPlace`, `snapshotsOfBigSubnetsCostAboutAsMuchAsFlatOnes` (188 pass), curvy ctest 2079 pass.
  Uncommitted in the jitnodes submodule (serialize.h/.cpp, tests/testMain.cpp): user commits+pushes, then bumps.
- **DG-04 S1 (2026-10-28): `NodeRef` and scopes.** `curvy::NodeRef{scope,id}` (include/curvy/document/noderef.h); `GraphDocument` interns scope numbers for subnet paths and resolves them
  (`networkOf`, `node(ref)`, `hasNode`, `parentOfScope`), and its edit/cook methods take a `NodeRef` (root-scope `NodeId` shortcuts remain). `SketchObject` carries `graphScope()`.
  jitnodes got `Network::hasNode` (uncommitted in the submodule with the snapshot change). The sync code in `documentlive.cpp` is still root-only; it becomes per-scope in S2/S3.
  Idea logged for later: a packed-paths node (many paths in one node, Houdini packed-geometry style), see `docs/dg04-layers-subnets.md`.

## WorkspaceController restructure
Plan and rules: `docs/WorkspaceController-restructure-plan.md`.

- **Stage 0 (2026-11-28): safety net and measurements.** Progress measure: `src/ui/workspace/workspacecontroller.cpp` is 3,659 lines. No production code
  changed. `tests/test_workspace_teardown.cpp` closes the window in six states (after startup; every panel shown and two floating; panels
  closed; library graph and point table open; while saving; while a script runs), each in both orders: the frame freed with the window
  up, and the window destroyed first as a real close does. `WorkspaceTest` gained `startupConsole()`, `destroyWindow()`, `freeFrame()`
  and `closeWindow()`. Notes for the later stages:
  - On a real close the controller is freed **after** its views, so its destructor must not read them. Controllers owned by the root view
    (plan 4.4) are freed before the views.
  - A test that saves or runs a script must do it with the run loop running: `RunLoop::postDelayed` throws otherwise.
  - Destroying one panel while its dock lives is not a supported state (`PanelDock` and `FloatingPanels` keep raw panel pointers), so no
    test does it.
  - Baseline: `curvyTests` 1246 pass, 1 skipped (release, debug, AddressSanitizer with no reports); `jitnodesTests` 331 pass; GUI 281 of
    283 pass, 1 skipped (two screens), `test_curvy_scriptsmenu.py` fails on the missing `Resources/samples/scripts/brushCorners.py`.
- **Stage 1, step 1 (2026-11-28): document lifetime.** `GraphDocument::lifetime()` is gone; a document is a `newui::Component`, whose
  `lifetime()` it hid. `SelectionModel`, `ScriptTransaction` and the Python wrapper's `DocumentGuard` hold a `newui::ComponentRef`
  (removed in restructure stage 9d: `SelectionModel` listens to the document's `onFreeing()`, the script module uses `ScriptDocumentRef`).
  `SelectionModel::document()` is now null (it dangled) once the document is destroyed, and its graph subscription is a
  `newui::ScopedConnection`. A document destroyed by plain `delete` (as `newui::DocumentController` does) expires such references only at
  the end of its destruction, so nothing may reach back into a document from its own members' destructors.
- **Stage 1, the rest (2026-11-28): panel delegates and ownership.** `src/ui/workspace/workspacecontroller.cpp` is now 3,609 lines.
  - The callback fields of the eight dock panels and the document hooks `afterEdit`, `beforeRemove`, `afterRemove` and `onTimeMoved` are
    `newui::Delegate`s; those that return a value (and `presentMenu`, `layoutSwatches`, `swatchesShown`) are `newui::Callback`s. The
    panels' `onDestroyed` fields are gone. (2026-12-09, `cleanup-plan.md` step 9: every `newui::Callback` here and below is now a
    plain `Delegate`, or a query `Delegate` when it returns a value, and `Callback` is gone from newui.)
  - The root view owns the panels (`addDockPanel`), so moving one between the dock and a floating frame never deletes it, and closing
    the window frees them before any view. The controller, `PanelDock` and `FloatingPanels` hold `newui::ComponentRef`s (gone since
    stage 9b and 9d: plain pointers, told by `onFreeing()`; see `architecture.md` section 8).
  - The controller subscribes with `listen` (its component connections) or as the owner of a `Callback`, so the destructor no longer
    resets anything by hand; it still releases the document from the Document and Node panels.
  - `include/curvy/ui/workspace/workspacecontext.h` is added; nothing uses it until the first feature controller.
  - Still plain `std::function`: `SwatchesTab`, `SwatchPaletteController`, `CodeEditorView`, `ToolOptionsForm`, `AssetManagerModel` and
    `WorkspaceController::presentMenu`.
  - GUI suite (release): 283 tests, 281 pass, 1 skipped (needs two screens), 1 fails on the known missing `brushCorners.py` sample.
- **Stage 2 (2026-11-28): the timeline.** The first feature controller, and the pattern for the others.
  - `TimelineController` (`include/curvy/ui/timeline/timelinecontroller.h`) is owned by the root view and takes the `WorkspaceContext`. It owns the
    strip, `TimelineBar` (ported from `main`; it only shows a `TimelineState` and says what the user did; replaced 2026-12-01 by `TimelineView`
    with its ruler, see `docs/timeline-research.md`), the play timer, the frame range
    (0..48, not saved) and the commands `view.timeline` and `timeline.*`. The workspace asks it for nothing it can be told through the
    context, except the `DockController` it is given; it hears back through `canMoveTime` (not while a file task runs) and
    `onControlUsed` (the keyboard goes back to the canvas or graph).
  - The strip sits in the bottom dock (`bottomAreaBody`), as `ui-design.md` has it, not over the canvas as on `main`. Showing the timeline
    is showing that dock, so it is saved in `Settings::docks` and its splitter works like the others'; hiding it by any route stops
    playback. `DockController` is now built before the controller in `frameDidLoad`, right after the graph overlay.
  - The context refers to what `WorkspaceController` owns, so its destructor `free()`s the feature controllers still there (they are
    already gone when the window's teardown came first). Later feature controllers follow the same rule.
  - **A time change did not redraw** (the missing `design-review.md` finding 1, re-established from the code): `setTime` called the empty
    `timeChanged` and `onTimeMoved`, and nothing updated the views. `GraphDocument::timeChanged` now calls `updateAllViews()` when a node
    depends on the time.
  - `SketchDocument` starts a new document at time 0; clearing the graph kept the old one.
  - Not yet: the side panels do not follow the playhead (their numbers change at the next selection or edit), `onFrameChanged` still says
    `playing` false, there is no key for Play, and the frame range is not a document setting (`animation-plan.md`, phase 1).
  - `src/ui/workspace/workspacecontroller.cpp`: 3,626 lines (17 more: construction, wiring and the new-document calls).
  - `curvyTests` 1274 pass, 1 skipped (release, debug, AddressSanitizer with no reports). GUI suite (release): 287 tests, 285 pass, 1
    skipped (two screens), 1 fails on the missing `brushCorners.py` sample.
- **Timeline follow-ups (2026-11-28), after stage 2.** These replace what stage 2 listed as not done.
  - **Document.** `SketchDocument` has a frame range (0 to 48), a work range and the frame rate (`framerange.h`). The range and rate are
    undo steps; the work range, a choice of what to work on, is not. The file keeps them in `document.timeline` (`{ first, last, work }`,
    written only when not the default; the rate stays in `graph`). A new document resets all of them, and the rate and time, which
    clearing the graph kept. Changing the rate keeps keys at their times, so their frame numbers change.
  - **Editing them.** The right dock's Frame range panel (`TimelinePanel`, id `timeline`, titled Timeline until 2026-12-12; last in the dock and collapsed at first); the
    strip keeps the transport, the frame and the scrubber. `TimelineController::choose` applies what is typed. A work range is a frame
    run inside the animation that playback repeats, as in Blender's preview range and After Effects' work area; the commands
    `timeline.setWorkStart` / `setWorkEnd` / `clearWorkRange` set it at the playhead.
  - **Playback** shows whole frames, so the time moves at most once per frame: `onFrameChanged` runs once for each frame shown, with
    `playing` true. First, Last and playback follow the work range; scrubbing and stepping cover the whole animation.
  - **Side panels** follow the playhead: `NodePanel::followTime` and `TransformPanel::followTime` rewrite only animated values and leave a
    focused field alone; the Select panel reads again while it is open.
  - A **Timeline** button next to Graph runs `view.timeline`. No key plays by default (owner's choice; the Keyboard page can bind one).
  - `curvyTests` 1288 pass, 1 skipped (release, debug, AddressSanitizer). GUI suite (release): 289 tests, 287 pass, 1 skipped (two
    screens), 1 fails on the missing `brushCorners.py` sample. The Transform and Select panel GUI tests failed in the first run until
    their settings hid the new `timeline` panel; the final figures include the rerun of those two files only.
- **Animation phase 1: keys (2026-11-29).** Owner's decisions are in `animation-plan.md` section 3.
  - `timeline.key` (K, canvas) and `timeline.unkey` (Shift+K) key or unkey `tx ty rot sx sy skew` of the selection at the playhead
    (`SketchDocument::keyTransforms` / `unkeyTransforms`, one undo step): a layer's or group's transform, or a shape's local transform,
    which a shape without one is given in the same step. The pivot is not keyed. `TimelineController` takes the graph view's selection.
  - **Auto-key** (`GraphDocument::setAutoKey`, the Frame range panel's switch, `timeline.autoKey`): an edit of an unkeyed float parameter
    through `setGraphParam`, `setGraphFloats` or `setGraphFloatLive` makes a key; expression-driven parameters are changed as before. A
    working choice: not saved, not undoable, kept across documents.
  - **Fixed:** `setGraphFloats` (so `setObjectTransform` and scripts' `set_transform`) wrote a keyed parameter's hidden base value, so the
    edit had no visible effect; it now writes a key like the panels do.
  - Cancelling an in-flight cook on a playhead move is closed as not needed: cooks run on the main thread.
  - **Key diamond.** The `ParamGrid` / `ExpressionField` diamond described above (2026-10-25) is on `main` only; v2 had no keyed
    indicator. `KeyDiamond` (`include/curvy/ui/widgets/keydiamond.h`) now sits at the left of each keyable row of the Node and Transform panels,
    drawn as the mockups `animation.html` and `rig.html` have it (◇ not keyed, ◈ keyed between keys, ◆ on a key); a click is
    `GraphDocument::toggleGraphKey`, one undo step. It follows the playhead, undo and K / Shift+K (`TimelineController::onEdited` makes
    the workspace refresh the panels). Expression-driven, colour, choice and ramp rows show none.
  - **Expressions in the fields**, following the jitnodes editor (`editor/parameterPanel.cpp`): a number field driven by an expression
    shows the expression's text, not its value, in the new theme colour `expression` (violet: dark `#C792EA`, light `#7B3FB0`); a keyed
    one shows its value at the playhead in the accent (amber, like its diamond); a plain one the ordinary text colour (owner's choice of
    colours, 2026-11-29). Typing (`applyParamText` in `keydiamond.h`): a number is the value and replaces an expression, any other text
    (a leading `=` is dropped, so `=3` is an expression too) becomes the expression, empty text or `=` alone drops the expression and
    keeps the value it gave; text that does not parse is refused. `writeFloat` now replaces an expression with the number written, so
    `setGraphParam`, `setGraphFloats`, a caption scrub and Python's `set_transform` all do. Not done: the jitnodes editor's `fx` button.
  - `curvyTests` 1367 tests: 1366 pass, 1 skipped (release; the last two fixes rerun as the affected suites only). GUI suite (release):
    39 of 40 files OK, 1 skipped (two screens); `test_curvy_scriptsmenu.py` fails on the known missing `brushCorners.py` sample.
- **Stage 3 (2026-11-28): `CommandsController`.** `src/ui/workspace/workspacecontroller.cpp` is now 3,514 lines.
  - `CommandsController` (`include/curvy/ui/workspace/commandscontroller.h`) owns the registry, the key map and the Actions, runs commands by id, adds
    the planned ones and gives the run loop its active contexts. It is built in `frameDidLoad` after the radial menu (now made before the
    `WorkspaceContext`) and before the context, which refers to its registry, so it takes its dependencies one by one.
  - It hears of a running file task through `busyTask` and says a command ran through `onCommandRun` (the workspace refreshes the options
    card). `WorkspaceController::runCommand`, `commands()` and `commandWired` forward to it.
  - Still in the workspace: `registerCommands` (adds through the controller; later stages take its blocks), `stepHistory`, key routing
    (stage 6) and the script commands with `scriptCommandIds_` (stage 8). Those use `define` / `undefine`, which keep the entry, its
    default keys and its Action together.
  - Closing the window now also takes the active-context provider and the key sequence callback off the run loop; they stayed set before.
  - `curvyTests` 1294 pass, 1 skipped (release, debug, AddressSanitizer with no reports; the sanitizer build needs `/bigobj`). GUI suite
    not run for this stage.
- **Stage 4 (2026-11-28): `PanelsController`.** `src/ui/workspace/workspacecontroller.cpp` is now 3,413 lines.
  - `PanelsController` (`include/curvy/ui/workspace/panelscontroller.h`) has the dock areas (`DockController`), the panel layout, the right dock, the
    floating windows, the Panels and panel menus (`presentMenu`), the saved panel state and the node panel's widening of the dock. It is
    built first of the feature controllers (the context refers to its layout) and says what happened through `onSettingsChanged` and
    `onVisibilityChanged`.
  - **The panel table.** A panel is a `PanelSpec` row (id, title, side, collapsed default, `create`, optional `connect`); `build` makes the
    dock and then, row by row, creates a panel, docks it and runs `connect`. `WorkspaceController::addPanelSpecs` still has all the rows;
    later stages move each to its feature.
  - **Ownership.** The root view still owns the panels (owner's decision, against step 3 of the plan's stage 4): they are views, and
    freeing a controller must not take them off the window. The workspace destructor frees the controller last. The floating panel
    windows stay with the controller. The timeline's `TimelineBar` is now owned by the root view too, not by `TimelineController`.
  - `curvyTests` 1297 pass, 1 skipped (release and debug). AddressSanitizer and the GUI suite not run for this stage.
  - Found while pinning the old behaviour, fixed afterwards as its own change: a row's `collapsed` default reached the layout but never
    the panel view, so with no saved state Select by, Assets and Timeline started open. `PanelDock::addPanel` now gives the view the
    layout's state; a saved state still wins. Panels an earlier session saved as open stay open.
- **Stage 5 (2026-11-28): `DocumentsController` and `SettingsController`.** `src/ui/workspace/workspacecontroller.cpp` is now 2,929 lines.
  - `DocumentsController` (`include/curvy/ui/workspace/documentscontroller.h`) has new, open, save and Document Setup, the background task and its
    status line, `busy`, the title, the unsaved-changes and save-path handlers, and the saved view. It registers `file.open`, `file.save`,
    `dialog.new`, `dialog.setup` and the `new.*` page sizes. Other features hear of a document through `onShowing`, `onShown`,
    `onPageChanged` and `onOpened`; the graph view's open state goes through `graphShown` and `showGraph`. Scripts hold `busy` with
    `setBusy`. Freeing it cancels the task and waits for it.
  - `SettingsController` (`include/curvy/ui/workspace/settingscontroller.h`) has the settings path, the theme, the Settings dialog and the window
    placement, and registers `dialog.settings` and `view.theme`. Rulers, script time limits, the script editor and the docks follow a
    change through `onApplied`; the panels' state is captured on `onSavingWindow`. It is built in the `WorkspaceController`
    constructor, because `restoreWindow` runs before the window exists.
  - **Ownership.** The `newui::DocumentController` and the document stay members of `WorkspaceController` (against step 1 of the plan's
    stage 5): the root view frees the feature controllers while the workspace and members such as the swatches tab still use the
    document.
  - `WorkspaceController` keeps its public calls as forwarding functions; they do nothing once their controller is gone.
  - `tests/test_documentscontroller.cpp` and `tests/test_settingscontroller.cpp` are new. `curvyTests` 1308 pass, 1 skipped (release
    and debug). AddressSanitizer and the GUI suite not run for this stage.
- **Stage 6 (2026-11-28): `CanvasInputController` and `RingsController`.** `src/ui/workspace/workspacecontroller.cpp` is now 2,313 lines.
  - `CanvasInputController` (`include/curvy/ui/canvas/canvasinputcontroller.h`) has the pointer, Space panning and zooming, the pen's eraser end
    and barrel button, the guide drag, the tools with their options card, panel and perspective picker, and the commands `edit.selectAll`,
    `view.toggleRulers`, the guide commands, `tool.*`, `options.*` and `snap.toggle`. It adds the Tool Options row of the panel table.
  - `RingsController` (`include/curvy/ui/workspace/ringscontroller.h`) has the radial menu, the rings and which one opens, the `ring.*` commands and
    the ruler menu. `keyName` went here (the plan listed it under canvas input), as only the rings and the node ring's keys use it.
  - **One direction.** The canvas input knows nothing of the rings: it asks through `onRingRequested` and `onRulerMenuRequested`, passes
    pointer moves on through `onPointerMoved` / `onPointerReleased`, and learns of an open ring through `ringOpen` and `ringAnchor`. The
    rings controller takes it in its constructor and connects itself.
  - **Key routing** stays in `WorkspaceController::filterKey` and `filterGraphKey`; the comment on `filterKey` gives the order.
  - `CommandsController` no longer takes the radial menu and the tool registry; it asks `ringOpen` and `traceActive`, so it can still be
    built first.
  - `CanvasView::onPressFilter`, `onDoubleClickFilter`, `traceSheetActive`, `traceRigByTool` and `RadialMenu::isEnabled` are
    `newui::Callback`s. `onKeyFilter`, `onPaintTop` and `isolatedUid` stay plain functions the workspace sets.
  - `tests/test_canvasinputcontroller.cpp` and `tests/test_ringscontroller.cpp` are new (the latter also checks the command order).
  - `curvyTests` 1322 pass, 1 skipped (release and debug). GUI suite (release), the first run since stage 2: 289 tests, 287 pass, 1
    skipped (two screens), 1 fails on the missing `brushCorners.py` sample. AddressSanitizer not run.
- **Stage 7 (2026-11-28): `GraphController` and `LibraryController`.** `src/ui/workspace/workspacecontroller.cpp` is now 1,778 lines.
  - `GraphController` (`include/curvy/ui/graph/graphcontroller.h`) has the graph overlay and view, the breadcrumbs, the data window and point
    table, showing and hiding the graph, its keys and presses, the `graph.*` commands and `view.graph`, the Graph button, the recent-colour
    keys and the Node panel (its table row and wiring). It is built right after the `PanelsController`, before the `CommandsController` and
    the context, because they need the graph view; so it takes its dependencies one by one.
  - **What it asks for.** It knows nothing of the tools or the rings: an open ring takes a graph key through `ringKey`, and Space, a right
    press, moves and releases go out as delegates that `createInputControllers` connects. `GraphController::filterKey` holds the graph's key
    order; `filterKey` in the workspace is still the canvas's.
  - `LibraryController` (`include/curvy/ui/assets/librarycontroller.h`) has the library document, its graph in the graph view, the banner and
    test-stroke strip, publishing, "Edit in library...", updating strokes and the `library.*` commands. It is built after the documents
    controller, whose `onShowing` closes the library graph. It asks the workspace for the input-asset folder and to update instances
    (both move to the assets controller in stage 8).
  - The Python hooks of the Node panel (`connectNodePanelPython`) and what the assets do on a paste stay in the workspace until stage 8.
  - `GraphView`'s `onSelectionChanged`, `onMessage`, `onKeyFilter`, `onCloseRequested`, `onViewChanged` and `onPasted` are
    `newui::Callback`s; `setClipboard` and `getClipboard` stay plain functions.
  - A posted "Edit in library..." now does nothing if the window closed before it ran.
  - Found during the move and fixed afterwards, as its own change: **New** while the library graph showed put the document in the graph
    view but left the library marked as shown, with its banner up (so before the restructure too). `DocumentsController::startDocument`
    now says `onShowing`, as a load does, so the library closes (and saves its graph) first. 1334 tests: 1333 pass, 1 skipped in release;
    in debug only the document, library, graph controller and workspace tests were run again.
  - `tests/test_graphcontroller.cpp` and `tests/test_librarycontroller.cpp` are new. `curvyTests` 1332 pass, 1 skipped (release and
    debug). AddressSanitizer and the GUI suite not run for this stage.
- **Stage 8 (2026-11-28): `AssetsController`, `ScriptingController`, `SwatchesController`.** `src/ui/workspace/workspacecontroller.cpp` is now 727 lines.
  - `AssetsController` (`include/curvy/ui/assets/assetscontroller.h`) has the Assets panel and model, the asset folders, the graph edits on instances,
    the Asset Properties dialog, the asset events and the Python node trust gate. The workspace asks it for the asset part of an undo or redo
    (`instancesBeforeStep`, `fireAfterStep`); it asks back whether the timeline plays (`timelinePlaying`) and passes what only the library
    does through `onLibraryActionRequested`.
  - `ScriptingController` (`include/curvy/ui/scripting/scriptingcontroller.h`) has the console and editor panels, the console's hooks, the running
    script's status line, the Scripts button and menu, startup and command-line scripts, the script commands and the Node panel's Python
    hooks. It gives the console to the assets controller. `setScriptConsole` before the window exists only stores the console; the
    controller is given it when it is built. The exit code stays in `WorkspaceController`, which is read after the controllers are gone.
  - `SwatchesController` (`include/curvy/ui/swatches/swatchescontroller.h`) has the Swatches tab and the swatch and palette actions. It is built once
    the panels are, so it is freed before them. `onImportPalette`, `onPaletteFromImage` and `onSelectUsers` of `SwatchesTab` and
    `SwatchPaletteController` are `newui::Callback`s.
  - **Order.** The assets controller is built before the documents controller, so it is freed after it: a load that is cancelled at close
    may still call the migration hook from its thread. The destructor frees the rest users first.
  - Posts and timers that could outlive their controller (loaded events, a waiting `--run`, the library listener) check its `lifetime()`,
    and the command-line output timer is now cancelled at close. The `alive_` flag of `WorkspaceController` is gone.
    (Replaced 2026-11-29: `lifetime()` no longer exists. Each post is queued under its controller and `beforeDestruction()` cancels it
    with `RunLoop::cancelPosts(this)` once the source has stopped; see stage 9c in `WorkspaceController-restructure-plan.md`.)
  - `tests/test_assetscontroller.cpp`, `tests/test_scriptingcontroller.cpp` and `tests/test_swatchescontroller.cpp` are new.
    `curvyTests` 1347 pass, 1 skipped (release and debug). `curvy --run ... --exit-after-run` checked by hand: exit codes 0, 1 and 3.
    AddressSanitizer and the GUI suite not run for this stage.
- **Stage 9a (2026-11-29): one teardown order.** Stage 9 was revised: ownership follows dependencies, and a reference that outlives its
  target is a bug rather than something to guard against. newui change only (its plan, section 11, N1): `frame->free()` now takes the
  window and views apart before the frame's other components, as closing the window does, so `WorkspaceController` and its document
  always outlive the views. No curvy source changed.
