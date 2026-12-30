# Object transforms plan

Status: proposal, 2026-12-15, against curvy `v2` at `376b657` (ED-06 done, TC-14 not started). A working brief for Claude.
**The owner makes all commits: Claude never commits or pushes.** One step per session. Tracker rows DG-35 to DG-40 (section 8).
Do this before TC-14 and before AN-17: both would otherwise build on the layout this plan replaces.

## 1. The idea (the owner's, 2026-12-15)

Houdini's model: a container node carries its own transform. In curvy:

- **Every object is a subnet, and the subnet has the object transform built in.** Not a node inside it: parameters of the subnet itself
  (keyable, scrubbable, expressions, the AN-16 offset, later the animation layers).
- **Layers, groups and shapes are all objects.** A shape becomes a subnet holding its geometry (generator, any local transform nodes,
  its looks, whatever the user adds).
- **The graph can be built by hand,** so no tool may assume a layout. Tools start from the geometry the user picked and work outwards.

Three ways to change what was picked:

1. **Object transform:** the picked geometry's enclosing object (the first subnet up from it that has a transform), or a subnet the user
   picked directly (in the graph, the Outline panel, any other view).
2. **Local transform:** the last `transform` node in the picked geometry's chain. If there is none, one is created the first time the user
   actually changes it (a move, scale or rotate: not on selection), in the same undo step as the change.
3. **Point edits:** an `edit` node (Houdini's Edit SOP), for the Direct Select tool. Its own step (DG-40), later.

## 2. Today (read 2026-12-15)

- Layers and groups are `ObjectNode` (`curvyObject`, a jitnodes `SubnetNode`), tagged `layer` or `group`. Their transform is a separate
  `transform` node inside, tagged `object:xform`, fed by the contents' merge (`object:merge`) and shown; found by tag (`objectXformRef`).
- Shapes are not subnets: a chain (generator, local `transform`, fill, stroke) wired into the parent's merge. `localTransformOf` finds the
  local transform; ED-06 creates one when a shape without one is transformed.
- Consequence: a shape's scale keeps its stroke width (the local transform is before the looks), a group's scale changes it (its transform is
  after). ED-06 documented this.
- Code that knows the layout: `objectXformRef`, `localTransformOf`, `findLocalTransform`, `carryItem` (grouping), `transformItems` /
  `ItemTransformSession` (ED-06), `rewriteTransform` (AN-16), dimensions and pivots, copy / paste / duplicate, `addShape`, Freehand's
  stroke session, the Outline panel, `pickShapeKey`, Python's object and shape wrappers, file reading (`kFileVersion` 3).
- jitnodes subnets: `SubnetNode`, `AssetNode` (asset instances), `ForeachNode`, `SolverNode` (loops).

## 3. Rules

`CLAUDE.md` and checkViewOwnership as always. State each new class's base and owner before writing it. Every change is one undo step,
refused with a message (never a crash) when it cannot apply, and reachable from Python. **No compatibility work** (owner, 2026-12-15: no users
yet): no converter for old files. `kFileVersion` goes to 4; an older file is refused with a clear message, never half-loaded. The repo's
`.curvy` files (Resources/samples, tests/data) are rebuilt in the new layout (from the scripts that made them, or by hand) and the
version 1 reader test is dropped. No step leaves the document in a state the previous step's tests would reject; run all tests every step.

## 4. Decisions taken (2026-12-15)

1. **Which subnets have a transform:** a per-type switch in jitnodes. On for object containers (curvy's object node, asset instances);
   off for loop-style subnets (foreach, solver). An identity transform costs nothing at cook time.
2. **Where local edits go:** the last `transform` node in the chain of the picked geometry, since the user may have added several. None:
   created on the first actual change, inside the same undo step (selecting alone never changes the graph). Where it is created: see DG-38.
3. **Select tool mode:** the Select tool has a mode, **Object** or **Local**. A default comes from the workspace (drawing: Local;
   animating: Object), and the user can switch at any time. See DG-39 for how the workspace is known.

## 5. Steps

### DG-35 The transform in jitnodes' SubnetNode

Done 2026-12-15 (uncommitted). As built: `Node::hasObjectTransform()` (virtual, false on Node), on for `SubnetNode` unless its
constructor's `objectTransform` is false (`ForeachNode`, `SolverNode`); `declareTransformParams` / `transformParamsMatrix` /
`transformParamNames` shared with the `transform` node, and the offset's float precision and save/load helpers (`src/graph/nodeUtil.h`).
`SubnetNode::objectMatrix()`. `addSpareFloat` now refuses the name of any declared parameter. An old file's clashing promoted parameter is
read as `<name>_1`, `parent.<name>` inside follows, and `jitnodes::loadWarnings()` holds the message (curvy does not show it yet: DG-36).
Not rewritten: expressions outside the subnet that read `<subnet>.<name>`. Asset definitions refuse the names (`validate`, `renameParam`);
`updateAssetInstances` keeps an instance's offset. Docs: jitnodes `docs/architecture.md`, "Subnets and assets". Until DG-36, curvy's
layers and groups show these parameters in the node panel and they compose after the inner `object:xform`.

- `SubnetNode` gains the object transform: the `transform` node's parameters (tx ty rot sx sy skew px py, same names, units and order of
  operations) and its 2D offset (AN-16), as parameters of the subnet. It applies to the subnet's result after the child network cooks.
- Per-type switch (`hasObjectTransform()`, virtual, default on; `ForeachNode` and `SolverNode` off; `AssetNode` on). A subnet type with it
  off shows no such parameters and never saves them.
- Name clashes: these names are reserved on a subnet with a transform; promoted (spare) parameters with the same names are refused, and an
  old file that has one gets it renamed on load with a warning.
- Saved only when not identity (old files unchanged). Snapshot, copy, compare, keys, expressions, scrub and `parent.` reads work as for any
  parameter. Matrix helpers shared with the `transform` node (one implementation).
- jitnodes tests: cook with each parameter, pivot, offset, keys over time, a loop subnet has none, save and load, identity not written.

### DG-36 Layers and groups use it

- `ObjectNode`'s transform is now its own. The inner `object:xform` node goes: the child network's display node is the merge.
- Files: `kFileVersion` 4; version 3 and older are refused (section 3). Rebuild the repo's sample and test files.
- `objectXformRef` and everything that called it (objectTransform / setObjectTransform, carryItem, rewriteTransform, dimensions, pivots,
  Transform panel, Python) read and write the subnet's parameters.
- `validate()` / `repair()` change to match (no xform to check).
- Tests: every existing group / layer / AN-16 / ED-04 / ED-06 test passes unchanged in what it checks; a version 3 file is refused with the
  message.

**Done 2026-12-15 (uncommitted).** `ObjectNode` holds only its merge, the display node; the object node is the transform every edit, key
and expression goes to (`objectXformRef`, `SelectionModel::Role::ObjectXform`, timeline rows, duplicate, ungroup); Python `Object.node`.
A converter was written first and then removed with the no-compatibility rule; before removing it, it resaved the repo's version 3
files once (`Resources/samples`: 1-strokecurvy, layersAndGroups, lots-o-shapes, perf1, perf2, timelineDemo; `tests/data/largeDocument`),
whose one transform expression (timelineDemo's `rot: frame * 4`) moved onto its layer. `layersAndGroupsDamaged` was rewritten by its
generator test. Files older than version 4 are refused, naming their version (older or newer). `skyDreamer.curvy` (version 2) and
`tests/data/skyDreamerV1.curvy` (version 1), which this build could not read before DG-36 either, were deleted (owner): they are made of v1
node types (`curvyPath`, `curvyTransform`, `curvyEffect`, `curvyShape`, `curvyBaseLayer`) that v2 no longer has, so there was no easy
conversion. No version 1 reader test exists any more.

### DG-37 Shapes become objects

- A shape is an `ObjectNode` tagged `shape` (new tag beside `layer` and `group`): inside, the generator, its local transform (when it has
  one), its looks, wired to the child display node. The object transform starts as identity.
- Made this way by `addShape` (and so `addCircle`), `addPath`, `addStroke`, Freehand, duplicate, paste, Convert to Path; the Python
  `add_*` calls.
- **Strokes:** the object transform is after the looks, the local transform before them. So in Object mode scaling a shape scales its
  stroke, as a group does; in Local mode it does not. Update the strokes section of `docs/architecture.md`.
- What each view shows: the Outline panel lists shapes as before (a shape object is a row, not a folder, unless it holds more than one
  thing that draws: decide in the step and say what was chosen); the graph view shows the shape object, double-click enters it.
- **Cost:** every stroke is now a subnet. v1 hit subnet costs moving to the graph (`docs/dg04-layers-subnets.md`, S0 spike and S4 trial;
  `docs/sync-performance-review.md`): read them first. Before DG-37, slim the object node (DG-35 measured 12.4 KB per curvyObject and 2.7 KB
  per Network: make an empty or simple object's internals lazy) and make an add cost what it touched (addShape takes two full snapshots and a
  compare, ~1.9 ms at 2000 shapes: reuse the previous snapshot's text or `Network::touchedSince`). Then measure cook time and memory for 1,000 and 10,000 freehand strokes before
  and after (DG-33's smoke test, extended; `test_shapeobjectperf`). If a shape object still costs more than about 5 KB, or a subnet per shape is too
  slow, stop and report with numbers: a lighter path (skipping
  the child network's overhead when it is a plain chain) is a separate step.
- Tests: all shape tests (ED, TC-12 to TC-14, picking, marquee, clipboard, Python) pass in what they check. The repo's sample and test files
  are rebuilt as shape objects.

**Status 2026-12-15: stopped at the cost gate (DG-37 not started).** Measured with `test_shapeobjectperf` (x64-release; live heap bytes,
which unlike private memory leave out freed blocks). Done first, all uncommitted:
- The ~50 KB per group was three things. `objecttree::setMergeInputs` unwired and rewired every input to append one (an add was O(n):
  156 ms at 2000 groups in one layer); it now keeps the leading inputs in place. Undo steps held 475 KB each, because a step that changed a
  level of subnets copied every subnet's child snapshot and every block; unchanged ones are now shared (jitnodes `snapshotNetwork`,
  `SnapshotNodes::shareUnchanged`, a shared asset-instance list), and the document bases its next snapshot on the last committed one. And a
  snapshot walked every subnet each step: a change inside a subnet is now logged in the parent's touch log as a touch of the subnet node
  (`Network::noteTouched`, not during a cook), and adds and removes take the incremental path too (a size check falls back to a full walk).
  Last, `Node::clone` (the undo state) no longer builds a subnet's child graph (an `ObjectNode`'s merge). At 2000 groups in one layer an
  add now takes 0.14 ms and keeps 12.8 KB of undo; a snapshot after an add takes 0.035 ms (was 0.77).
- Edit times: the 1.1 / 1.57 / 1.83 ms medians were 20 edits in a heap swollen by those snapshots. Over 200 edits the cook is the merges
  concatenating the layer's 200 shapes and the 10 layers; the edited shape's own nodes take microseconds. Now 0.52 ms (chain) against
  0.52 ms (container) at 2000 shapes.

Freehand strokes (`DISABLED_freehandStrokes`: `addPath` of fitted cubic controls, a stroke look, 10 layers; "container" puts each in a
group, which is what a shape object costs):

| | 1,000 chain | 1,000 container | 10,000 chain | 10,000 container |
|---|---|---|---|---|
| nodes | 2,042 | 4,022 | 20,042 | 40,022 |
| live per stroke (undo cleared) | 11.5 KB | 23.6 KB | 11.1 KB | 23.0 KB |
| add, median / last 100 | 0.025 / 0.029 ms | 0.038 / 0.043 ms | 0.10 / 0.21 ms | 0.13 / 0.30 ms |
| first cook | 5.6 ms | 10.6 ms | 102 ms | 155 ms |
| edit+cook median | 0.19 ms | 0.20 ms | 2.09 ms | 2.10 ms |
| undo step+cook / undo+cook | 0.31 / 0.21 ms | 0.44 / 0.20 ms | 2.34 / 1.98 ms | 2.70 / 2.05 ms |
| save / load | 64 / 112 ms | 93 / 202 ms | 684 ms / 1.9 s | 966 ms / 3.6 s |

Time passes; memory does not: a shape object adds about 12 KB per stroke (the object node with its child network and merge, 6.0 KB, and
its clone in the document's undo base, 6.0 KB), against the gate of about 5 KB. Where it goes, per instance (each counted live and again
in the undo base): a node's seven `std::map` / `std::set` members allocate even when empty on MSVC (about 0.6 KB a node, any type: an
empty `merge` costs 1.1 KB); a subnet's child `Network` (0.6 KB, and an empty one stays in its clone); the object's 11 parameters each
with their own copy of their declared tags (the blend `choices:` text is long); the merge, which a shape object of one chain does not need.
Ways down, for the owner to choose: (1) node containers that do not allocate when empty (helps every node, chains too); (2) declared tags
shared per type; (3) a lazily made child network, none in a clone; (4) a shape object without a merge, its display node the chain's last
node (the plan's "lighter path"). (1) to (3) are jitnodes changes that keep the model; (4) changes what DG-37 builds.

**All four done 2026-12-15 (owner: "do all four"; uncommitted).** (1) `jitnodes::LazyContainer` for six of a node's maps and sets and
four of a network's, and the touch log a vector; (2) a float parameter's tags are an interned shared list; (3) `SubnetNode` makes its child
network on attach or first edit, and a clone has none; (4) a shape object is an `ObjectNode` tagged `shape` (reserved, like `layer`) with no
merge, its display node the chain's end: `validate` / `repair` know it, and `objecttree::makeShape` turns an object whose merge holds one
chain into one. Nothing makes shape objects yet (that is DG-37); the measurement turns each stroke's group into one.

| 10,000 freehand strokes | chain | container (group each) | shape object each |
|---|---|---|---|
| live per stroke (undo cleared) | 7.6 KB (was 11.1) | 14.6 KB (was 23.0) | 13.5 KB |
| edit+cook median | 2.02 ms | 2.79 ms | 2.35 ms |
| undo step+cook / undo+cook (one sample) | 2.5 / 2.3 ms | 2.6 / 2.1 ms | 4.0 / 3.4 ms |
| first cook | 99 ms | 189 ms | 163 ms |
| add, median / last 100 | 0.10 / 0.18 ms | 0.15 / 0.57 ms | 0.15 / 0.55 ms |
| save / load | 0.7 / 2.2 s | 1.2 / 4.6 s | 1.4 / 3.5 s |

At 1,000 strokes: chain 7.95 KB, shape 14.1 KB per stroke; edit 0.19 / 0.20 ms. A shape object now adds **5.9 KB** per stroke (6.1 at
1,000), down from 12, just above the gate's "about 5 KB"; a stroke as a shape object costs less in all than a chain stroke did before these
cuts (11.1 KB). Of the 5.9 KB: the object node live (472 bytes, its child network 592 bytes and the network's tables, its 11 float
parameters in a map) and its clone in the undo base (1.9 KB, mostly those 11 map entries). Load is 1.6 times the chain's. Further ways
down, not done: float parameters in a flat vector instead of a map (every node gains); the transform parameters stored only when not the
identity. Waiting for the owner: go on with DG-37 at this cost, or cut more first.

**Flat float parameters done 2026-12-15 (owner; uncommitted).** A node's float parameters are a `jitnodes::FlatMap` (one vector sorted by
name, binary search; same iteration order as the map, so files and saved text are unchanged, and reading still goes by name). 10,000
strokes: chain 7.1 KB, shape object 12.4 KB per stroke: a shape object adds **5.3 KB** (5.6 at 1,000). Cooks are no slower: edit+cook
1.97 / 2.08 ms (chain / shape), the 200-edit trace at 2000 shapes 0.50 / 0.54 ms (was 0.52 / 0.52); first cook 80 / 108 ms (was 99 /
163) and load 1.7 / 2.7 s (was 2.2 / 3.5), from one allocation per node for its parameters instead of one per parameter.

**DG-37 done 2026-12-15 (owner: "start DG-37"; uncommitted).** `addShape` (and `addCircle`, `objecttree::addCircle`), `addPath` and
`addStroke` make a shape object (`objecttree::addShapeObject`) on top of the merge and the chain inside it, named after it (the shape
object takes the unique name, its first node the same name; since 2026-12-16 (owner) that node is `<name>_geo`,
`objecttree::geometryNameOf`, and the Outline row of a shape object stands for the object, the rows under it for its chain). They still return the chain's last node, as documented before; the item is
`SketchDocument::itemOf(node)`, now public. Freehand, the shape tools, the stroke session, duplicate and paste (which copy the shape object
whole) and the Python `add_*` all go through them. What changed around it:
- `objecttree::asContainer` (a layer or group) replaces "any `ObjectNode`" wherever a container was meant: the selection's Object / Layer /
  ObjectXform roles, `enclosing`, isolation and entering, `childrenOf`, `drawingTarget`, `addGroup`, reorders, visibility and locks,
  pivots, the dimension editor, the timeline rows, the clipboard's owner, the Outline's folders, Duplicate's repeat. `shapeEntryOf` maps a
  shape object to its display node, so the chain walks (`shapeChainOf`, `chainOf`, `strokeAssetOf`) start inside it.
- An item: `itemsOf` lists the shape object; delete, arrange, duplicate, copy / cut / paste (kind "shape", copied whole), group and
  ungroup take it whole; `reorderItems` and `arrangeItems` take any node of a shape. `groupNode` from a node inside a shape groups the shape
  object. The Outline's Delete removes a shape object whole.
- Transforms: moves and keys of a shape go to its local transform (inside), as before. Carrying an item into another parent (group,
  ungroup, move into) goes on its own transform (`ownTransformOf`: an object itself, else its local transform), so a shape carried out
  of a scaled group keeps its stroke (the object transform is after the looks). Python `doc.transform_offset(Object)` reads that one.
- The graph view: a shape object is a subnet node; double-click enters it; `setNodeDisplayed` may choose any node of its chain.
- Python: `Object.is_shape`, `doc.item_of(node)`; `Object.items`, `move_items_into`, `ungroup`, `duplicate_items`, `paste_items` give
  shape objects as `Object`s. `brushCorners.py` adds its brush with `parent=doc.item_of(shape)`.
- Colours in use count a shape object's layer or group (not its own scope); the Select panel does not list the `shape` tag.
- Files: kFileVersion stays 4 (the shape object is an ordinary `curvyObject` with a tag); a hand-built bare chain in a merge still works
  everywhere. The repo's samples were rebuilt as shape objects: layersAndGroups (and its damaged twin) by their generator test, the other
  six (1-strokecurvy, lots-o-shapes, perf1, perf2, timelineDemo, tests/data/largeDocument) by a temporary test that grouped each bare
  chain and made the group a shape object, then removed. `largeDocument` grew from 7.1 to 13.3 MB (7,500 shape objects, each writing its
  object fields and child graph header).
- Decision 6 (Outline): one row, as before. A shape object is listed as its shape (icon, colour chip, chain under it); not a folder. In
  the graph-flow rows it opens to its chain like a group.

Measured (10,000 freehand strokes, each a shape object as `addPath` now makes it): 12.4 KB per stroke live, edit+cook 2.13 ms, step+cook
2.54 ms, undo+cook 2.09 ms, first cook 124 ms, save 0.9 s, load 2.8 s (the chain before DG-37: 7.1 KB, 1.97 ms, 80 ms, 1.7 s). Each also
inside a group of its own: 18.7 KB, 2.21 ms, load 7.7 s.

**Open (owner): expressions across shapes.** A jitnodes expression names nodes of its own network or `parent.<param>`. Inside a shape object
that is its own chain and the shape object; a generator can no longer read another shape's generator (`circle2.radius`), which it could
when both chains sat in the layer's network. The shape objects' own parameters (in the layer's network) can read each other. Tests that
read across shapes now put the expression on the shape objects (GroupItems, Clipboard, Duplicate, CanvasSelect's refused group). Ways on:
leave it (expressions across shapes go through the shape objects); or a relative path in jitnodes expressions (`../circle2/radius`,
Houdini's `ch("../...")`), with renames, copy, paste and the reference checks following it. **Chosen (2026-12-15): relative paths.**
jitnodes expressions read `ch("../../circle2/circle2/radius")` (jitnodes `docs/wrangle.md`, `graph/paramPath.h`); a change at the target
recooks the reader through the subnets' aggregated references; rename rewrites every path through the node; paste, `duplicateItems` and
`pasteItems` point paths between items copied together at the copies; `brokenPaths` refuses a move or ungroup that would separate a
path's ends. Tests: jitnodes `paramPaths*`, `paths*`, `renamingANodeRewritesThePathsThatStepThroughIt`,
`pastingNodesPointsTheirPathsAtTheCopies`, `pathReferencesSurviveSnapshotsAndFiles`; curvy DuplicateItems, ClipboardItems and GroupItems
`aParameterPath*`.

### DG-38 Finding what to change from a pick

One function the tools share, in the document layer (`SelectionModel` or a small resolver beside it):

- **Provenance:** a pick gives the node whose geometry was hit (the shape key the canvas already uses).
- **Object:** from that node, up to the first enclosing subnet with a transform. If that subnet is inside an asset instance's definition,
  use the asset instance (definitions are not edited from the canvas). With isolation (a click picks the outermost object at the current
  level, ED-era behaviour), the object the click selects is the one transformed. A subnet picked directly (graph view, Outline panel) is
  its own object.
- **Local:** from that node, along its output towards the object's display node, the last `transform` node on that path. If there is none:
  a resolver result that says "create here" with the place: right after the last geometry node before the first look (fill, stroke) on
  the path, else right before the display node. The tool creates it only when the first change is committed or previewed, inside the
  session's undo step.
- A picked group or layer in Local mode: there is no geometry chain of its own: use its object transform and say so in the hint.
- Edge cases, each refused with a reason rather than guessed: geometry that reaches the display through more than one path (the path the
  display actually uses wins; if two do, refuse), a `transform` node shared with other geometry (editing it would move both: refuse in Local
  mode with the hint to use Object mode or add a transform).
- ED-06's `transformItems` and `ItemTransformSession` take the resolver's targets instead of finding transforms themselves.
- Tests: hand-built graphs (two transforms in a chain: the last is edited; none: one is created on the first move only, one undo step,
  undo removes it; a branch; a shared transform refused; a shape inside an asset instance resolves to the instance).

**Done 2026-12-15 (uncommitted).** `resolveTransformTarget(document, picked, TransformMode)` in `include/curvy/document/transformtarget.h`
gives a `TransformTarget` (Object, Local, MakeLocal with the wire, Refused with the reason); docs/architecture.md, "What a change writes
to". As built, beyond the bullets above: the Local walk starts from the source of the picked node's chain (so any node of a shape, or its
shape object, resolves the same); "the path the display actually uses" is the only one that reaches the display node (branches that end
elsewhere are ignored; two that reach it are refused); a shared transform is one after a node that joins other geometry to the path
(two or more wired inputs); a stroke asset counts as a look for where a new transform goes; a new one goes on that one wire, so other
readers of the node before it are left alone (the old insert took them all); a node inside an asset instance gives the outermost
instance in Local mode too, with a note. `SketchDocument::transformTargetLive` makes a MakeLocal target. `readItemTarget` (ED-06's
`transformItems`, `ItemTransformSession`), `ensureLocalTransformLive`, `addLocalTransform` and `setShapeTransform` use it in Local mode,
which is what ED-06 did; picking is unchanged (decision 5 still open). Python: `doc.transform_target(node, mode='local')`. Tests:
`tests/test_transformtarget.cpp` (9), `ScriptModule.transformTargetSaysWhatAMoveWouldChange`.

### DG-39 Object and Local modes in the Select tool

- The Select tool's mode, **Object** or **Local**, in its options card and the context strip, with a key to toggle (suggested: `` ` ``
  or Shift+Tab; check the key map) and a clear sign on the canvas of which is active (the handles' colour, and the hint).
- Object: handles and drags change the object transform (DG-38's object). Local: they change the local transform (DG-38's local). The scrub
  chip, the Transform panel and the Dimension readouts follow the same mode.
- **Default from the workspace:** drawing defaults to Local, animating to Object. Today curvy has no named workspace (only the layout
  dropdown for panels and the middle of the top bar). Proposal: a **Workspace** choice (Draw, Animate) in the layout dropdown that sets the
  panels (Animate shows the timeline) and the Select tool's default mode; switching the mode by hand lasts until the workspace changes. The
  owner confirms this before the step (decision 4 below).
- Python: `curvy.select_mode()` / `set_select_mode("object" | "local")`; the `doc.transform_items` family takes `mode=`.
- GUI tests: the same drag in each mode changes the expected node; a stroke keeps its width in Local and scales in Object; switching the
  workspace switches the default.

**Done 2026-12-16** (docs/architecture.md, "The Object / Local mode"). As built, with these differences from the plan above:
- The mode lives on `SelectionModel` (document layer), so the Transform panel, the timeline's K and the offsets read the same value. Every
  change goes through the generic resolver (`transformObjectOf`, `hasObjectTransform`), not through shape-object tags, so a hand-built
  subnet with an object transform behaves as a shape object does (`TransformModeTest.aHandBuiltSubnetWithAnObjectTransformIsTheObjectInObjectMode`).
- The key is `` ` `` (`select.transformMode`): Shift+Tab already cycles the selection backwards. There is no context strip yet (WR-33 is
  deferred), so the toggle is the options card's first row ("Changes (`)"), plus `select.objectMode` / `select.localMode`.
- The workspace is a Draw / Animate choice at the top of the View menu (`workspace.draw`, `workspace.animate`), saved as
  `workspace.workspaceKind`. Draw hides the timeline and sets Local; Animate shows it and sets Object.
- The Transform panel's Object page now shows the shape object (before, the layer) and marks the page of the active mode.
- Ctrl+click picks the innermost shape (decision 5). Shift adds; Ctrl+Shift adds the innermost; in a marquee Ctrl still adds.
- Python: `doc.selection.transform_mode` (read and set) instead of module functions, since the mode is the selection's; `mode=` on
  `transform_items`, `move_items`, `scale_items`, `rotate_items`, `key_transforms`, `unkey_transforms`.
- Not done: the scrub chip still walks the shape's chain whatever the mode. The "stroke scales in Object" GUI check is left for the GUI run.
  **Done 2026-12-19 in DG-45:** `scrubEntries(document, node, part, mode)`. In Object mode the move, rotate and scale entries (the shape's
  `transform` node's, plus the `transform` type's keys from the scrub set) write `transformObjectOf`'s object instead (the object's own
  transform entries first; placed after the look's); its keys, auto-key and expression are that parameter's. The chip draws their key boxes in
  the handles' colour (`objectMode` / accent) and the hint says "(object)" / "(local)"; other keys are the same in both modes. Python
  `doc.scrubs` / `doc.scrub` take `mode=`. No move / rotate / scale keys ship in `Resources/scrubs.json5`: a person gives the `transform`
  type keys in the scrub designer (or a node its own). Tests: `TransformScrubTest` (4), `ScriptModule.aShapesScrubKeysAreListedAndSet`,
  GUI `test_curvy_scrub.py` `test_the_move_key_follows_the_object_local_mode`.
- Tests: `tests/test_transformmode.cpp` (6), `SelectTransformTest.inObjectModeADragMovesTheShapeObjectAndInLocalModeTheLocalTransform`,
  `IsolationTest.aCtrlClickPicksTheShapeInsideTheGroupWithoutEnteringItAndCtrlShiftAddsOne`,
  `PanelsMenuTest.TheViewMenuChoosesTheWorkspaceWhichSetsTheTimelineAndTheSelectToolsMode`,
  `ScriptModule.theTransformModePicksWhatTransformsAndKeysChange`; GUI `test_ctrl_click_picks_the_shape_inside_a_group` in
  `tests/gui/test_curvy_canvasselect.py`.

### DG-40 Point edits: the edit node

**Built by PI-27** (2026-12-29): see its As built in `docs/pen-plan.md`. The notes below are the first sketch.

- A jitnodes `edit` node: stores per-point offsets by point index, applied to its input; keyable as a whole (a weight) and per edit
  session. Direct Select (`tool.directSelect`) creates or reuses the last `edit` node in the chain, as Local mode does for transforms.
- Warns in the node when its input's point count differs from when the edits were made (TC-12's steady counts help for live shapes).
- Not part of this plan's main work: plan it in detail when Direct Select comes up.

## 6. Order

DG-35, DG-36, DG-37 (with its measurement as the gate), DG-38, DG-39; then back to TC-14 (the rectangle tool makes shape objects).
DG-40 later, with Direct Select. AN-17 (animation layers) after DG-39: its layers attach to the object transform.

## 7. Decisions still open

4. **How the workspace is known** (DG-39): a Draw / Animate choice in the layout dropdown, as proposed, or something else (for example
   "Animate" whenever the timeline is shown)? Chosen 2026-12-16: the Draw / Animate choice in the layout dropdown, as proposed.
5. **Clicking a shape inside a group** (DG-38): keep today's isolation rule (a click picks the whole group; double-click enters it; then
   clicks pick shapes), with Ctrl+click picking the innermost object directly, as Illustrator's direct selection within groups?
   Chosen 2026-12-16: keep the rule and add Ctrl+click (done with DG-39).
6. **A shape object in the Outline panel** (DG-37): one row, as today, even though it is now a subnet? Chosen in DG-37: one row (the
   owner can change it).
7. **Expressions across shapes** (after DG-37): leave them going through the shape objects, or add relative paths to jitnodes expressions?
   Chosen: relative paths, `ch("../...")`, done 2026-12-15 (see DG-37's "Open (owner)" paragraph).

## 8. Tracker

Run `python tools/projectTracker.py nextId DG` first (DG-35 on 2026-12-15); no `""` arguments.

```
python tools/projectTracker.py add --id DG-35 --area "Document & graph" --item "jitnodes SubnetNode: built-in object transform (transform params and offset), per-type switch, off for loops (docs/object-transform-plan.md)" --status "Not Started" --notes "2026-12-15: planned with the owner (Houdini model)."
python tools/projectTracker.py add --id DG-36 --area "Document & graph" --item "Layers and groups use the subnet's own transform; object:xform node removed; file version 4 (older files refused, samples rebuilt)" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-37 --area "Document & graph" --item "Shapes become shape objects (subnets): addShape, Freehand, paste; slim the object node and measure cost per shape first" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-38 --area "Document & graph" --item "Resolve a pick to its object transform or its last local transform node (created on first change); ED-06 uses it" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-39 --area "Document & graph" --item "Select tool Object / Local mode, toggle key, default from the workspace (Draw: Local, Animate: Object)" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-40 --area "Document & graph" --item "Point edits: jitnodes edit node for Direct Select (later)" --status "Not Started" --notes "2026-12-15: planned, detail later."
python tools/projectTracker.py set TC-14 --appendNotes "2026-12-15: waits for docs/object-transform-plan.md (DG-35 to DG-39): drawn shapes will be shape objects."
python tools/projectTracker.py set AN-17 --appendNotes "2026-12-15: after DG-39: animation layers attach to the subnet's object transform (docs/object-transform-plan.md)."
```
