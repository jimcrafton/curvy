# curvy v2: animation plan

Status: draft, 2026-11-27. Companion to `animation-checklist.md` (the full inventory of what exists and what is missing). This file is the plan: decisions, phases, and acceptance tests. Written to be handed to Claude as the working brief.

## 1. Goal

Add animation as a foundation feature of curvy v2, on top of the node-graph engine (jitnodes), before the tools from `main` are brought back. Animation and CMYK colour are the last two foundation features.

Done means: a user can key parameters, scrub and play a timeline, edit keys and easing, save and reopen the animation in `.curvy`, undo edits, and export a frame range as an EXR sequence, in the GUI and headless.

## 2. Context Claude must know

- **v2 is a restart.** It re-adds the node-based architecture piece by piece. `main` has the older implementation. Port ideas and code from `main` only after checking each dependency against v2 types (`GraphDocument`, v2 workspace). Do not copy old `SketchDocument`-based code blindly.
- **Repos:** `jimcrafton/curvy` branch `v2`; `jimcrafton/jitnodes` (engine, also vendored at `curvy/3rdparty/jitnodes`); `jimcrafton/newui` (UI toolkit). Curvy is C++ built with CMake and newui.
- **Document animation lives in jitnodes keys and expressions**, which are saved, undoable, cooked and scriptable. newui's `AnimationManager` is for UI effects only (see section 4).
- Engine facts (jitnodes): float params take keyframes (`constant`, `linear`, `smooth`) or an expression (one or the other); `Network::setTime/setFps`; `setTime` dirties only time-dependent nodes; simulation nodes checkpoint for scrubbing; `ImageOutNode` writes `$F4` EXR/PNG; `exrFile.h` writes float32/half/uint32 channels.
- Curvy facts (v2): `GraphDocument::setTime` (not undoable), `setGraphKey` / `removeGraphKey` / `hasKeyAtTime`, `setGraphExpression`, `ParamGrid` key diamond, `onFrameChanged` asset event (`playing` always false today), `Resources/timelineBar.newui`, disabled `view.timeline` command.
- On `main` only: `TimelineBar` (`src/timelinebar.cpp`, `include/curvy/timelinebar.h`). Port to v2.
- **`curvy/3rdparty/jitnodes` is the source of truth** for engine changes.
- Design intent already written: `docs/ui-design.md` (timeline, dopesheet/xsheet, onion skin, rigs, gestures), mockups `docs/mockups/animation.html`, `timelineBar.html`, `rig.html`.

## 3. Decisions made

| Decision | Choice |
|---|---|
| Where document animation lives | jitnodes keys/expressions, not newui animations |
| First output format | EXR frame sequence (`name.$F4.exr`); other formats later |
| Playback clock | Wall clock, drops frames under load (never queues) |
| Rigging | Bones are transform nodes (head, length, parent); same keys as any parameter |
| Easing | **Bezier easing in jitnodes** (per-key tangents), in addition to constant/linear/smooth |
| HDR EXR | **Float render path is in scope**: EXR output is real float data, not 8-bit in a float container |
| jitnodes source of truth | **`curvy/3rdparty/jitnodes`**. Engine changes are made there; the standalone jitnodes repo is not edited by this plan |
| Key hotkeys (2026-11-29) | `K` keys the selection at the playhead, `Shift+K` removes those keys; auto-key is a Timeline panel toggle with no hotkey |
| EXR pixels (2026-11-29) | **Premultiplied alpha, linear light** (the OpenEXR convention): sRGB is converted to linear, then premultiplied |
| Render model (2026-11-29) | **Graph nodes, Houdini style**: the render node says how the page is drawn (`outputScale` = resolution); an `imageOut` node wired after it says where, which format and which frames (`start`/`end`/`step`). `file.renderOutput` renders that node from a copy of the graph on a worker; no export dialog. See `docs/render-output.md` |
| Headless export (2026-11-29) | A new **`curvyCli`** console exe linked to `curvy_core` (`curvyCli doc.curvy --range 0:48 --out shot.$F4.exr`). `jitnodesCli` range flags dropped (owner, 2026-11-29: not needed) |
| Timeline design (2026-12-01) | After web research (`docs/timeline-research.md`, variations in `docs/mockups/timelineVariations.html`): the bottom-dock timeline is **variation A** (rows = node tree, summary rows, spans show interpolation, Curves in place) with **an Exposure mode** (C: frame cells for drawings and switches); an **Xsheet panel** in the right dock (vertical, tears off); a **full dope sheet view** that takes over the canvas area like the graph view. The current `TimelineBar` is only its transport. Layout (same day): ring-driven minimal chrome with exposure cells inline (no Exposure mode), layout 1's time display and transport, a crumb into the full view, and a **Preview panel** in the right dock (`docs/mockups/timelineChosen.html`) |
| Cook cancel on playhead move (2026-11-29) | **Not needed**: curvy cooks on the main thread, so no cook is in flight when the playhead moves; playback skips frames. Revisit if playback cooks move to a worker |

## 4. Open decisions (need the owner's answer before the phase that depends on them)

1. **Frame-by-frame or cut-out rigs first** after the foundation (phase 4).
2. **Colour-key rules with CMYK** (see section 6).
3. **Playhead driver:** keep a curvy wall-clock timer (recommended) or adapt newui's `AnimationManager` run-loop hook.
4. **Float rasterizer design** (new, from the HDR decision): see phase 1b. Scanline fill with interpolated per-vertex attributes (as sketched in `ui-design.md`), or another approach; Blend2D stays for the on-screen beauty view.
5. **Does the on-screen canvas also use the float path**, or only export? (Affects whether preview and export can differ.)
6. **Where render lives in the menus** (flagged by the owner 2026-12-01). Today it is `file.renderOutput` under File, Export ring R, plus the
   Node panel's Render frames to disk button. It works, but the owner wants a better arrangement (for example a Render menu or ring with
   render, render settings / output node, and the Activity panel). Not designed yet.

## 5. Phases

Each phase lists tasks and an acceptance check. Do phases in order; tasks inside a phase can be reordered.

### Phase 1: timeline and EXR export (foundation)

Tasks
- Port `TimelineBar` from `main` onto `GraphDocument::setTime`; enable `view.timeline` (M) and add a menu item.
- Play/Stop on a wall-clock timer, loop, play key; pass `playing=true` into `fireFrameChanged`.
- Document settings saved in `.curvy`: start/end frame, work range, fps, with UI to change them. Replace the hardcoded 0..48.
- Cancel an in-flight cook when the playhead moves; skip frames rather than queue.
- Key commands: Key / Unkey at playhead, Shift+K, auto-key mode (the key diamond already exists).
- EXR range export: command and dialog (folder, base name, range, scale, artboard, half/float, compression); reuse `ImageOutNode`/`exrFile.h`; render on a worker with progress and cancel; do not disturb the user's playhead (render a copy of the network or restore the playhead).
- CLI: `curvyCli` renders a document's output node (`--range a:b`, `--out name.$F4.exr`). Not `jitnodesCli` (dropped 2026-11-29). Done 2026-11-29: `docs/curvy-cli.md`.
- Decide EXR alpha convention (straight) and linear vs sRGB handling.
- Engine changes go in `3rdparty/jitnodes` (source of truth); keep its tests (`jitnodesTests`) passing in curvy's build.

Acceptance
- Open a document with a keyed shape, scrub and play without UI stalls on a 2000-object document (existing budget: about 1.5 ms per timeline step).
- Save, reopen: keys, fps, range intact; undo/redo of key edits works.
- Export 3 frames; read each EXR back and compare pixels to an on-screen render of the same frames. Cancelling mid-range leaves no partial file.
- `onFrameChanged` reports `playing` correctly.

### Phase 1b: float render path (for real HDR EXR)

Runs alongside or right after phase 1; EXR export from phase 1 can ship with the existing 8-bit path first, then switch to this one.

Tasks
- Float rasterizer for filled paths, strokes, gradients and clip/opacity/blend that outputs a float RGBA image (`FloatImage`), independent of Blend2D (which is 8-bit and stays for the on-screen view unless Decision 5 says otherwise).
- Define colour handling: linear-light working space, gradient interpolation space, values above 1.0 preserved; how CMYK and gray documents convert to float RGB.
- Optional AOVs written as named EXR channels (object ID as `uint32` via existing `ExrSampleType::uint32`, depth `Z`, per-vertex attribute passes); per-pixel motion vectors from cooking t and t+1.
- Anti-aliasing and coverage rules that match the on-screen render closely enough to compare.
- Hook the float path into `ImageOutNode`/export so a document renders to float EXR without passing through 8-bit.

Acceptance
- A gradient or glow value above 1.0 survives to the EXR (pixel read-back above 1.0).
- Float render and Blend2D render of the same simple frame agree within a stated tolerance (for example a few 8-bit levels, except at AA edges).
- Object-ID channel lets you identify a shape by pixel in a read-back test.

### Phase 2: keys and easing

Tasks
- Bezier easing in `3rdparty/jitnodes`: add a `bezier` mode to `KeyInterp` with in/out tangent handles per key (time/value or influence/slope), evaluation in `evaluateKeyframes`, serialization in the JSON5 graph format, undo, and Python (`Keyframe` is `@scriptable`) access; ease presets (in, out, in-out); optional tangent modes (auto, flat, free). Old files without tangents must evaluate unchanged. Update `architecture.md` in jitnodes and the format notes in `native-format.md`.
- Per-key interpolation editing API; key copy/paste/retime helpers.
- Keyed-parameter indicators on canvas objects and in the graph view.
- Dopesheet panel: keyed rows (Selected / All), key selection model, drag-to-retime with snapping, G move / E scale, copy/paste/duplicate, ripple insert/remove, interpolation change for selection.
- Curves view (normalized curves, two-axis key drag).
- Time ruler with ticks and current-frame marker.

Acceptance
- A key can be created, retimed, eased and deleted entirely from the dopesheet, each as one undo step.
- Old files without tangents still load and evaluate identically.
- A Bezier segment's value at known times matches a reference calculation in a unit test; save/load round trips tangents byte-for-byte.

### Phase 3: typed keys and document model

Tasks
- (jit) Typed keys: int, bool, choice/enum, colour (blocks switch layers and visibility keys today; only floats are keyable).
- Keyable object visibility; per-object lifetime (in/out bars); group/subnet time offset and remap.
- Decide and implement expression vs keys mixing (the engine allows only one per parameter).
- Schema updates in `native-format.md`: work range, markers, onion settings, tangents. Bump version only if an older reader would misread.
- Colour keys with CMYK rules (section 6, open decision 2).

Acceptance
- Stepped keys switch a layer's visibility on a given frame; round-trips through save/load.

### Phase 4: content types

Choose order using open decision 1.
- **Frame-by-frame:** Drawings node with Timing (1s to 4s), exposure strip, onion skin (ranges, colours), switch layers from stepped keys.
- **Cut-out rigs:** pivot and parenting UI first (no new engine concept: transform nodes with parent), then bones as transform nodes, rest/bind pose, IK, linear blend skinning with per-point weights, bend/squash/wave deformers, gesture scrubs that write keys. Path morphing needs point-count matching.

Acceptance (per type)
- A short sample (a walk or bounce) can be authored, saved, played and exported.

### Phase 5: output and polish

Tasks
- PNG sequence, then SVG/PDF per frame (PDF keeps CMYK), then GIF/APNG, then video via external encoder.
- Remaining AOVs and motion vectors if not finished in phase 1b.
- Audio track import/scrub.
- Python API: playhead, play, range, fps, key edit, render range.
- Performance and robustness: scrub/play regression test, ASan/leak check over a 1000-frame cook loop, playback + cancel thread-safety tests, GUI tests for the timeline.

## 6. CMYK interaction (settle with phase 1 to 3)

- Which space colour keys interpolate in: per-channel in the document's space is simplest and keeps K clean; converting through RGB would drift.
- What happens to keys when a document or object changes colour space.
- Key-all-channels behaviour for a colour row in the parameter box.
- Gradient stops and ramps are not animatable today (ramps are string params). Decide whether they should be.
- EXR output is RGB: define the CMYK to RGB conversion at export.

## 7. Risks

- The engine must not be edited while cooking; playback, scrubbing and export all cook. Keep export on a network copy.
- Node ids must stay stable across undo (existing rule); new key editing commands must go through snapshot-based undo like `setGraphKey`.
- Changes in `3rdparty/jitnodes` will diverge from the standalone jitnodes repo; note this in the design doc so it is a deliberate fork, and keep the Python binding generator (`scriptgen`) working after header changes.
- Porting `TimelineBar` from `main` pulls in old document assumptions.
- Simulation nodes make scrubbing expensive; expose bake (`fileCache` record) in UI before large documents rely on them.

## 8. How to work (instructions for Claude)

- Work one phase at a time, one task at a time; each task ends with tests passing and a short note in `docs/design.md` (and the project tracker) of what changed.
- Read the relevant doc first: `design.md`, `ui-design.md`, `native-format.md`, `asset-manager-plan.md`, jitnodes `architecture.md`.
- Edit jitnodes only in `3rdparty/jitnodes`.
- Keep new tests in the existing style (`tests/*.cpp` unit tests, `tests/gui/` GUI tests).
- Ask before making a change that alters the saved file format.

## 9. Source material

`animation-checklist.md` (inventory with file references); curvy `docs/ui-design.md`, `design.md`, `native-format.md`, `asset-manager-plan.md`; jitnodes `docs/architecture.md`, `geometryFiles.md`; newui `include/newui/animation.h`; `main` branch `src/timelinebar.cpp`.

Transform offsets (zero out) and animation layers are planned in `docs/animation-layers-plan.md` (AN-16 to AN-19).
