# Input assets (pen and mouse input processing): plan

Status: **phases A, B, D, E and F built 2026-11-23 (see docs/input-assets.md for what exists and the deviations); phase C (the newui conversion of the mockups) is not done.** Source: `docs/pen-mouse input attributes.docx` and the "Input Generator" note. Rewritten 2026-11-22
after the design was settled with the user (earlier drafts baked the result at stroke end and used a Settings page of generators; both are gone).

## 1. The idea

A **input asset** is a jitnodes asset (a subnet saved as a node type) that turns the raw pen or mouse stroke into the points a shape is made from. Its
first node receives the stroke as a polyline already carrying the base attributes (the docx set: time, arc length, pressure, tilt, velocity,
acceleration, heading). The author wires any nodes after it (wrangle, Python, oscillator, curves) and the output is the stroke the shape uses. Using one
is optional; a tool or brush with no input asset behaves exactly as today.

### 1.1 User flow

1. The user picks a brush (or freehand) tool. The brush names an input asset, or none (`BrushDef::inputAsset`).
2. At pen down the tool makes the chain `geometry -> input asset instance -> fill -> stroke -> object merge`. With no asset the chain is today's, minus
   the instance (`SketchDocument::addPath` already builds `geometry -> fill -> stroke -> merge`).
3. While the pen moves, `StrokeRecorder` collects samples and the calculators add the base attributes. The tool writes the polyline into the `geometry`
   node (no undo step) and the instance cooks, throttled, so the user sees the processed stroke live. The cook is skipped while the previous one is
   still running, so recording never waits on a slow asset.
4. At pen up there is a final cook and the whole chain is one undo step (the snapshot taken at pen down, committed with `commitGraphEdit`).
5. The `geometry` node keeps the raw samples. Editing and republishing the asset later reprocesses every stroke made with it
   (`AssetLibrary::updateInstances`).

### 1.2 Where things live

- **Asset definitions:** the user's library, a folder beside the settings file (`Settings::defaultPath()`'s folder, `library/assets/*.asset.json`).
  The app ships defaults in `Resources/inputassets/`; on first run (and from a "Restore defaults" command) they are copied into the user folder, never
  overwritten afterwards, so a rebuild or update never loses edits.
- **Library graph (editing workspace):** `library/library.curvy` in the same folder, native format, a second `GraphDocument` that holds the editable
  subnets. Publishing a subnet writes its `.asset.json` and registers it. It is never part of a user document.
- **In a document:** the instance, and, because jitnodes embeds an asset's definition in any graph file that uses it (`assets.md`), the definition too. A
  document opens on another machine without the asset installed.

### 1.3 Why the raw samples are not inside the asset

An instance's inner network is not saved with the instance; it always comes from the definition. So the raw samples cannot live in an input node inside
the asset. They live in the `geometry` node outside it, and the asset's first node is the existing `subnetInput` (labelled "Stroke"). For the asset
author it reads as "the first node receives the stroke"; mechanically it is the standard subnet input.

## 2. Feasibility

Possible. Nothing blocks it.

| Need | State |
|---|---|
| Pen pressure, tilt, twist | In newui (`PenState`, `RootView::penState()`); **not in `ToolEvent`** (only a `pen` bool). |
| Per-sample time | **Missing.** Needs `POINTER_INFO::PerformanceCount` (pen) and QPC (mouse); `GetMessageTime` is about 15 ms. |
| Coalesced samples between messages | Not read; optional (`GetPointerPenInfoHistory`, `GetMouseMovePointsEx`). |
| A drawing tool | **None in v2.** Freehand and brush tools are in `tmp/`; porting them is phase 0 (decided). |
| Shape chain a tool can extend | `SketchDocument::addPath` builds `geometry -> fill/stroke -> merge`; `setPathPoints` replaces points. Needs live (no undo) and instance variants. |
| Assets, versioning, update of instances, embedding in files | Done in jitnodes (`AssetLibrary`, `AssetNode`), asset manager UI exists. |
| Graph cook with cancel and progress | Done (`Network::cancel`, progress callback); graph brush cooks are the precedent for cooking off the UI thread. |
| Neighbour-aware maths | `wrangle` **cannot read a neighbour point**, so velocity and acceleration are computed in C++ before the asset (base attributes). |
| Oscillator node | **Missing** (`wave` is spatial; audio oscillators belong to the audio branch). |
| Library graph outside a document | Missing: `GraphView` is bound to one `SketchDocument` (spike in phase E). |
| Parameter that selects another network | Not possible (promoted parameters are float only); not needed, a brush names the asset instead. Cross-network wires and reference nodes were considered and **left out**. |

## 3. Attribute set (point class, float32, written by the C++ calculators)

| Name | Meaning |
|---|---|
| `t`, `dt` | seconds since stroke start, since previous sample |
| `s` | arc length from the start, document units |
| `pressure` | 0..1; 1 for a mouse (`hasPressure` false) |
| `w` | brush width profile, defaults to `pressure` so graph brushes keep working |
| `tiltX`, `tiltY`, `twist` | degrees |
| `vx`, `vy`, `speed` | units per second, EMA smoothed (alpha 0.3, from the docx) |
| `ax`, `ay`, `accel` | change of the smoothed velocity per second |
| `heading` | radians, direction of travel |

Detail values on the geometry: `strokeLength`, `strokeDuration`, `pen` (0 mouse, 1 pen), `eraser`. Same names as the graph-brush convention where they
overlap.

## 4. Classes and methods

Headers in `include/curvy/`, implementation in `src/`, camelCase files, trailing-underscore members; `// @reflect ignore=true` where `reflectgen` cannot
register a class. Value types are plain structs so Python holds copies that cannot dangle.

### 4.1 newui (`3rdparty/newui`)
`PenState::timeSeconds` from `PerformanceCount` and QPF; a QPC stamp on mouse input in `RootView`; optional `RootView::penHistory()`.

### 4.2 jitnodes (branch `python`, `3rdparty/jitnodes` only)

**`OscillatorNode`** (`"oscillator"`, in `patternNodes.cpp`): 1 geometry input, passes through with one attribute added. Params: `name` (default `osc`),
`class` (point or detail), `waveform` (string: `sine`, `saw`, `square`, `triangle`, `noise`), `frequency`, `amplitude`, `offset`, `phase`, `pulseWidth`,
`driver` (`time`, or a float attribute such as `t` or `s`), `driverScale`. `driver == "time"` evaluates at `CookContext::time` (constant, node reports
`dependsOnPlayhead`); an attribute driver is per point, vectorised like `wrangle`. Tests: each waveform at known phases, attribute vs time driver, missing
attribute error text, serialisation.

**`Ramp` and ramp parameters** (`graph/ramp.h`, `Node::declareRamp`, docs `ramps.md` in jitnodes): a float curve of points `position value interpolation`
(constant, linear, smooth, catmullRom, monotone), like Houdini's float ramp. A ramp parameter is a string parameter, so saving, undo, copy, asset
embedding and Python need no change; an editor that sees `isRampParam` shows a curve. **`RemapNode`** (`"remap"`) maps a float attribute through a ramp
(`remap pressure -> w` is a pressure curve, `remap speed -> w` speed to width); the oscillator's `waveform = ramp` draws its own wave. Limits: a ramp
inside an asset is edited in the asset (promoting one to the instance needs a non-float promoted parameter type, later), and a wrangle cannot read a
ramp. The curve editor widget is built (2026-11-23, `docs/ramp-editor.md`): a ramp row in the Node panel with a thumbnail and an editor card.

**`StrokeCleanNode`** (`"strokeClean"`, new `strokeNodes.cpp`): trims a stroke's data, for when the user wants smaller or tidier strokes later. 1 geometry
input, point and primitive attributes pass through unless trimmed. Params: `remove` (string: space separated attribute names, `*` wildcard, e.g.
`tilt* twist vx vy`), `keep` (string: when not empty, every point attribute not listed is removed; `P` and the shape key are always kept, so `keep`
and `remove` can never break the geometry), `simplify` (tolerance in document units, Ramer-Douglas-Peucker per primitive, 0 = off; a dropped point's
attributes go with it, the kept points keep their own values), `minDistance` (drops a point closer than this to the previous kept one, 0 = off),
`minTime` (same on `t`, seconds), `keepEnds` (first and last point are always kept, default on). Serial pass, not fused. Two uses: inside an input asset as its last node (every stroke made with it is slim), or on a
selected stroke's chain after the fact (the node is inserted between the geometry node and the instance, or after the geometry node when there is none).
Tests: wildcard remove, keep list with `P` protected, simplify on a line and on a circle (tolerance bound holds), ends kept, minDistance and minTime,
attribute transfer to kept points, empty remove/keep is a pass through, serialisation.

**`PathMotion`** (`geo/pathMotion.h`, class with static methods) and **`PathMotionNode`** (`"pathMotion"`): the neighbour-aware derivation (`s`, `vx`, `vy`,
`speed`, `ax`, `ay`, `accel`, `heading`, params `smoothing`, `timeAttr`). Curvy's `MotionCalculator` calls `PathMotion`, so there is one implementation, and
an asset author can recompute attributes after reshaping the stroke (a `smooth` then `pathMotion`).

### 4.3 curvy

- **`InputSample`** (plain struct): `double x, y` (document units), `float viewX, viewY`, `double time`, `float pressure, tiltX, tiltY, twist`, flags
  `hasPressure, hasTilt, pen, eraser, barrel`, `std::uint32_t keys`.
- **`StrokeData`**: `std::vector<InputSample> samples`, `closed`; `size()`, `duration()`, `length()`, `jitnodes::GeometryHandle toGeometry() const` (one
  open polyline with the section 3 attributes and detail values), `static StrokeData fromGeometry(const jitnodes::Geometry&)`.
- **`StrokeRecorder`**: `begin(const ToolEvent&)`, `add(const ToolEvent&)` (drops a sample closer than `minDistance`, keeps the last, absorbs coalesced
  history), `end()`, `cancel()`, `const StrokeData& data() const`. No document access, so it is testable alone.
- **`InputAttributeCalculator`** (the base class asked for): abstract; `name()`, `outputs()` (a list of `AttributeSpec{name, unit, description}` for UI
  and Python), `reset()`, `append(StrokeData&, size_t index)` (incremental, live), `finish(StrokeData&)` (a final whole-stroke pass).
  Derived: `ArcLengthCalculator` (`s`, `dt`), `MotionCalculator` (velocity, acceleration, heading), `PressureCalculator` (`pressure`, `w`, mouse
  fallback). `InputAttributePipeline` holds an ordered list and is what the recorder calls; a new calculator is one class and one registration.
- **`StrokeSession`**: what a tool holds for one stroke. `begin(SketchDocument&, const NodeRef& object, const std::string& inputAsset, const PathLook&)`
  snapshots the graph and creates the chain (`SketchDocument::addStroke`); `update(const ToolEvent&)` records, writes the polyline live
  (`SketchDocument::setStrokePointsLive`, no undo step) and asks the throttle to cook; `finish()` does the final cook and commits one undo step;
  `cancel()` restores the snapshot. Tools never touch nodes.
- **`CookThrottle`**: `request()` starts a cook on the worker pattern of graph brushes unless one is running (then remembers one pending request);
  `setMinInterval(ms)` (default 33); `waitIdle()` for finish; `cancel()` uses `Network::cancel`. The repaint callback runs on the UI thread.
- **`SketchDocument`** additions: `NodeRef addStroke(const NodeRef& object, const std::string& inputAsset, const PathLook&, const std::string& name)`
  (the `addPath` chain with the instance between `geometry` and the look nodes when `inputAsset` is not empty; one undo step is left to the session),
  `void setStrokePointsLive(const NodeRef& geometry, const StrokeData&)`, `NodeRef strokeAssetOf(const NodeRef&)`, and `reprocessStrokes(const
  std::string& assetType)` (wraps `updateInstances`).
- **`BrushDef::inputAsset`** (`std::string`, empty: none), saved with the brush; the brush picker shows it.
- **`InputAssetLibrary`**: `userFolder()`, `seedDefaults()` (copies `Resources/inputassets/*.asset.json` that are missing), `load(&problems)` (installs the user
  folder through `AssetLibrary::installDirectory`), `list()` (assets whose category is `Input`), `restoreDefault(name)`, listener hook for the brush picker.
  Convention: an asset is an input asset when its category is `Input` and input 0 is the stroke.
- **`LibraryDocument`**: the second `GraphDocument` for `library/library.curvy`; `publish(NodeRef subnet, name)` (`AssetDefinition::fromNode`, then
  `AssetLibrary::save` into `library/assets`), `revert(name)` (`applyTo`), `duplicate(name)`. `GraphView::setDocument(GraphDocument*)` points the same
  view at either graph, with the banner and the "Back to document" crumb.
- **Tool options**: a brush tool returns a `Choice` option "Input asset" (None, then the list) and an `Action` "Edit" that opens the asset in the Library.
- **Python** (same task as the code, CLAUDE.md): `curvy.input.assets()`, `curvy.input.process(stroke, asset=None) -> Stroke`, `Stroke` value class
  (`samples`, `attributes() -> dict[str, numpy.ndarray]`, `from_arrays`, `duration`, `length`), `curvy.input.library` (list, publish, revert, duplicate),
  `doc.add_stroke(...)`. Update `scriptmodule.cpp`, `tests/test_scriptmodule.cpp`, `docs/py-curvy-module.md`; `Stroke` is a copy, anything touching `doc`
  goes through `guardClass`.

## 5. Mockups (`docs/mockups/`)

| File | Shows |
|---|---|
| `inputAssetFlow.html` | The asset definition (Library graph) beside the same asset instantiated in the document graph for a finished stroke. |
| `inputLibraryGraph.html` | The Library graph view: user-library banner, asset list, properties with Publish / Revert / Duplicate / Restore default, test stroke strip. |
| `toolOptionsGenerator.html` | The brush tool's card with the Input asset choice. |
| `inputGeneratorPreview.html` | The test-stroke strip under the Library graph (author's check without drawing). |

`settingsInput.html` was dropped with the Settings page.

## 6. Phases

| Phase | Work | Where |
|---|---|---|
| 0 | Port the freehand and brush tools from `tmp/` into the Tool system. | curvy |
| C | HTML mockups (section 5), converted with the `html-mockup-to-newui` skill after sign-off. | `docs/mockups/` |
| A | `OscillatorNode` (with a `ramp` waveform), `StrokeCleanNode`, `PathMotion` + `PathMotionNode`, the `Ramp` class + ramp parameters (`declareRamp`) + `RemapNode`, gtest. Done 2026-11-22. | `3rdparty/jitnodes` |
| B | Pipeline: newui time stamps, `ToolEvent` fields, `InputSample`, `StrokeData`, `StrokeRecorder`, calculators; tests with synthetic samples. | newui, curvy |
| D | `SketchDocument::addStroke` and live setter, `StrokeSession`, `CookThrottle`, `BrushDef::inputAsset`, brush card row, shipped assets (`pressureCurve`, `speedToWidth`, `tiltWobble`, `smoothPressure`), `InputAssetLibrary`. | curvy, `Resources/inputassets/` |
| E | Library graph: `LibraryDocument`, `GraphView::setDocument`, banner, publish/revert/duplicate, load and save in the user folder. | curvy |
| F | Python module and docs, `docs/input-assets.md`, `tool-index.md` / `command-index.md` rows (a "Show Library graph" command), tracker rows. | curvy |

Order: 0 in parallel with C, then A, B, D, E, F. Each phase is one tracker row.

## 7. Risks and open questions

- **Cook latency while drawing.** The throttle protects recording; a heavy asset shows a lagging preview, not a broken stroke. Later: a per-asset
  "cheap" flag or a stated cook budget.
- **Time stamps for mouse.** QPC at message handling includes queueing jitter; EMA smoothing hides it. Coalesced history fixes it for pens.
- **Live writes without undo.** `setStrokePointsLive` must follow the `setGraphFloatLive` pattern (edit the network, no step) and the snapshot taken at pen
  down gives the one undo step. Needs a test that undo after a stroke removes the whole chain, and that cancel leaves nothing.
- **Cooking off the UI thread while the graph is edited.** Graph brush cooks use throwaway networks; here the cook is on the document's network. The
  throttle must serialise with the document (no edit during a cook) or cook a copy. Decide in a phase D spike; copying the small chain into a throwaway
  network (as `cookGraphBrush` does) is the fallback.
- **Document size (re-examine later).** Every stroke stores the full attribute set (about 12 float columns, roughly 20 KB for 412 points) whether or not
  an asset reads it, by decision. Revisit once real documents exist: measure file size and cook time, then consider storing only what the brush's
  asset declares it reads, or a one-click "Clean strokes" (the `strokeClean` node) on the selection.
- **Point count.** An asset that resamples changes the count; raw and result then differ, which is fine since the raw stays in the `geometry` node.
- **A second `GraphDocument`.** `GraphView`, `WorkspaceController` and the node panel assume one document; the phase E spike counts the places.
- **Asset parameters are float only.** A pressure-profile curve parameter does not exist; use a ramp node inside the asset, edited by entering it.
- **Assets and outdated instances.** Republishing makes instances "outdated" until `updateInstances` runs (clears undo, per `AssetLibrary`). The Library
  Publish button offers it.

## 8. Decisions (user, 2026-11-22)

1. The asset is instantiated in the document graph and wired as input to the shape chain; cooking happens during the stroke for real-time feedback.
2. Raw samples are kept (in the `geometry` node).
3. Phase 0 is the port of the freehand and brush tools from `tmp/`.
4. The Library and its assets live in the user's data folder, same format as documents, seeded from shipped defaults. Cross-network wires and
   reference nodes are left out.
5. Using an input asset is optional per brush.
6. Every stroke stores the full attribute set, pen-only fields included (pressure, tilt, twist; a mouse gets pressure 1, tilt and twist 0 and a `pen`
   flag), accepting the size. To be re-examined later (section 7). A `strokeClean` node lets the user trim attributes and points afterwards.
