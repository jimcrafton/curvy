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
refused with a message (never a crash) when it cannot apply, and reachable from Python. Old files open (converted on load) and save in the
new layout. No step leaves the document in a state the previous step's tests would reject; run all tests every step.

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
- Load: a file with an inner `object:xform` node moves its parameters, keys, expressions and offset onto the subnet and deletes the node
  (rewiring merge as the display). `kFileVersion` 4; version 3 files convert, then save as 4.
- `objectXformRef` and everything that called it (objectTransform / setObjectTransform, carryItem, rewriteTransform, dimensions, pivots,
  Transform panel, Python) read and write the subnet's parameters. An expression that referred to `<group>/xform.tx` is rewritten to the
  subnet's `tx` on load; say in the log what was rewritten.
- `validate()` / `repair()` change to match (no xform to check).
- Tests: every existing group / layer / AN-16 / ED-04 / ED-06 test passes unchanged in what it checks; a version 3 file with an animated,
  offset group converts and draws the same at every frame (compare cooked geometry before and after).

**Done 2026-12-15 (uncommitted).** `ObjectNode` holds only its merge, which is the child display node; `validate()` reports an
`object:xform` node, `repair()` absorbs it. `ObjectNode::absorbOldXform` moves values, keys, user tags, the offset and expressions onto the
object: an expression that reads only `parent.` keeps working with `parent.` taken off (it now sits on the object), any other is dropped
with its value at the current time kept, and a note says so; references inside to the old node become `parent.`. Expressions cannot reach
into a subnet by path, so nothing outside can name the old node. `SketchDocument::load` runs it for version 3 files
(`objecttree::absorbOldXforms`), paste runs it on what it pastes, and `loadNotes()` (logged by `DocumentsController` on open) holds those
notes and jitnodes' `loadWarnings()`. `objectXformRef`, `SelectionModel::Role::ObjectXform`, the timeline rows, duplicate and ungroup take
the object itself. Python: `Object.node` is the object's own node (for keys on its transform). The sample `layersAndGroups.curvy` stays a
version 3 file so its conversion is tested on load; `layersAndGroupsDamaged.curvy` was rewritten as version 4 (a missing merge, a shown
line instead of the merge). Tests: curvyTests 1949 pass, 2 skipped; jitnodesTests 356 pass.

### DG-37 Shapes become objects

- A shape is an `ObjectNode` tagged `shape` (new tag beside `layer` and `group`): inside, the generator, its local transform (when it has
  one), its looks, wired to the child display node. The object transform starts as identity.
- Made this way by `addShape` (and so `addCircle`), `addPath`, `addStroke`, Freehand, duplicate, paste, Convert to Path; the Python
  `add_*` calls.
- Load: a version 3 file's shape chains are each wrapped in a shape object, keeping node names (the object takes the shape's name; the
  inner nodes keep theirs), keys and expressions; references from outside into a chain are rewritten to the new path, logged.
- **Strokes:** the object transform is after the looks, the local transform before them. So in Object mode scaling a shape scales its
  stroke, as a group does; in Local mode it does not. Update the strokes section of `docs/architecture.md`.
- What each view shows: the Outline panel lists shapes as before (a shape object is a row, not a folder, unless it holds more than one
  thing that draws: decide in the step and say what was chosen); the graph view shows the shape object, double-click enters it.
- **Cost:** every stroke is now a subnet. Before going further, measure cook time and memory for 1,000 and 10,000 freehand strokes before
  and after (DG-33's smoke test, extended). If a subnet per shape is too slow, stop and report with numbers: a lighter path (skipping
  the child network's overhead when it is a plain chain) is a separate step.
- Tests: all shape tests (ED, TC-12 and TC-13, picking, marquee, clipboard, Python) pass in what they check; conversion of a version 3 file
  with keyed, expression-driven shapes draws the same at every frame.

**Memory before this step (measured 2026-12-15, `test_shapeobjectperf.cpp`, x64-release, 2000 shapes).** Where a `curvyObject`'s
memory went, counted by allocations: each child `Network` made its own `KernelCompiler` and `ThreadPool` (unused: a child uses its
parent's), the `transform` node parsed its wrangle into its own `KernelSpec` (4.6 KB in 47 allocations), the network's empty
`unordered_map`s cost 184 B each, and the inner `object:xform` node was a whole transform node. What was cut, in jitnodes: a root
network makes its compiler and pool on first use and a child never makes them; the transform kernel spec is one shared static;
`referrers_` and `suffixHint_` are `std::map`; a merge of one input hands the geometry on instead of copying it; and DG-36 removed
the inner node.

| Measure | DG-35 | jitnodes cuts | DG-36 too |
|---|---|---|---|
| `Network` (one thread) | 2.6 KB | 0.6 KB | 0.6 KB |
| `transform` node | 5.7 KB | 1.8 KB | 1.2 KB |
| `curvyObject` node (empty) | 14.2 KB (12.4 before DG-35) | 7.1 KB | 3.5 KB |
| empty group through `addGroup` | 74.6 KB | 69.7 KB | 55.1 KB |
| the same, undo cleared, per group | 124.1 KB | 107.5 KB | 98.0 KB |
| container layout: nodes | 13366 | 13366 | 11356 |
| container: load / loaded / cooked after | 773 ms / 97 MB at rest | 849 ms / +52 MB / +32 MB | 783 ms / +48 MB / +13 MB |
| container: edit+cook median | 1.1 ms | 1.57 ms | 1.83 ms |
| chain layout: load / loaded / cooked after | 432 ms / 54 MB at rest | 393 ms / +32 MB / +15 MB | 393 ms / +29 MB / +17 MB |
| chain: edit+cook median | 0.6 ms | 1.14 ms | 0.78 ms |

The small per-node figures move by a few hundred bytes between runs (heap noise: `curvyFill` read 0.5 then 1.7 KB with no change to
it), and the edit+cook times by tenths of a millisecond; the large ones are steady. The container layout (a subnet per shape) now
costs 61 MB loaded and cooked against the chain's 46 MB, where it was 84 against 47. What is left per group is not in the node: an
empty group made through `addGroup` costs 55 KB of which the node is 3.5 KB. The other ~50 KB is spent by the document around the
node and has not been traced yet; trace it before DG-37 decides whether a subnet per shape is affordable.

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

### DG-40 Point edits: the edit node (later)

- A jitnodes `edit` node: stores per-point offsets by point index, applied to its input; keyable as a whole (a weight) and per edit
  session. Direct Select (`tool.directSelect`) creates or reuses the last `edit` node in the chain, as Local mode does for transforms.
- Warns in the node when its input's point count differs from when the edits were made (TC-12's steady counts help for live shapes).
- Not part of this plan's main work: plan it in detail when Direct Select comes up.

## 6. Order

DG-35, DG-36, DG-37 (with its measurement as the gate), DG-38, DG-39; then back to TC-14 (the rectangle tool makes shape objects).
DG-40 later, with Direct Select. AN-17 (animation layers) after DG-39: its layers attach to the object transform.

## 7. Decisions still open

4. **How the workspace is known** (DG-39): a Draw / Animate choice in the layout dropdown, as proposed, or something else (for example
   "Animate" whenever the timeline is shown)?
5. **Clicking a shape inside a group** (DG-38): keep today's isolation rule (a click picks the whole group; double-click enters it; then
   clicks pick shapes), with Ctrl+click picking the innermost object directly, as Illustrator's direct selection within groups?
6. **A shape object in the Outline panel** (DG-37): one row, as today, even though it is now a subnet?

## 8. Tracker

Run `python tools/projectTracker.py nextId DG` first (DG-35 on 2026-12-15); no `""` arguments.

```
python tools/projectTracker.py add --id DG-35 --area "Document & graph" --item "jitnodes SubnetNode: built-in object transform (transform params and offset), per-type switch, off for loops (docs/object-transform-plan.md)" --status "Not Started" --notes "2026-12-15: planned with the owner (Houdini model)."
python tools/projectTracker.py add --id DG-36 --area "Document & graph" --item "Layers and groups use the subnet's own transform; object:xform node removed; file version 4 converts version 3" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-37 --area "Document & graph" --item "Shapes become shape objects (subnets): addShape, Freehand, paste, conversion on load; measure cost per shape first" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-38 --area "Document & graph" --item "Resolve a pick to its object transform or its last local transform node (created on first change); ED-06 uses it" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-39 --area "Document & graph" --item "Select tool Object / Local mode, toggle key, default from the workspace (Draw: Local, Animate: Object)" --status "Not Started" --notes "2026-12-15: planned."
python tools/projectTracker.py add --id DG-40 --area "Document & graph" --item "Point edits: jitnodes edit node for Direct Select (later)" --status "Not Started" --notes "2026-12-15: planned, detail later."
python tools/projectTracker.py set TC-14 --appendNotes "2026-12-15: waits for docs/object-transform-plan.md (DG-35 to DG-39): drawn shapes will be shape objects."
python tools/projectTracker.py set AN-17 --appendNotes "2026-12-15: after DG-39: animation layers attach to the subnet's object transform (docs/object-transform-plan.md)."
```
