# curvy animation: what is in place, what to add

Surveyed 2026-11-27 from `jimcrafton/curvy` branch `v2` and `jimcrafton/jitnodes` (default branch). Based on headers, `docs/design.md`, `docs/ui-design.md`, `docs/asset-manager-plan.md` and a code search. Not built or run.

**Branch context (from you):** v2 is a restart of the node-based architecture, re-adding pieces one at a time. Animation and CMYK colour are the last two foundation features before the tools from `main` come back. So "missing" below mostly means "not yet in v2", and some of it exists on `main`.

**Found on `main`:** `src/timelinebar.cpp` (238 lines) and `include/curvy/timelinebar.h`: transport strip (first/prev/play/next/last, frame field, scrubber, fps), wall-clock Play timer with loop, `setFrame`/`step`/`advance`, `setLastFrame`. It is built on the old `SketchDocument` and `WorkspaceModel`, so port it onto v2's `GraphDocument::setTime` and workspace rather than copying it. v2 already has the `.newui` layout and the `view.timeline` command slot (disabled). Do not port `main`'s code for old document types without checking each dependency.

## 1. In place: engine (jitnodes)

- [x] Float parameters can be driven by a **keyframe list** or an **expression**, one or the other (`Keyframe{time, value, interp}`, `evaluateKeyframes`, `Node::setKeyframes/keyframes/clearAnimation/isAnimated`)
- [x] Key interpolation: `constant`, `linear`, `smooth` (smoothstep). Holds first/last value outside the keyed range
- [x] Expressions with `time` (seconds), `frame` (time*fps), `pi`, own params, `node.param`, `parent.param`
- [x] Playhead on the network: `Network::setTime/time`, `setFps/fps` (default 24)
- [x] Selective invalidation: `setTime` dirties only time-dependent nodes (keys, expressions, `dependsOnPlayhead()` nodes, subnets containing them). Cheap to scrub a mostly static graph
- [x] `anyDependsOnTime()`, `dependsOnTime(id)` queries
- [x] Time-aware nodes and simulations (particles, boids, springs, reactionDiffusion, etc.) with `SimulationCache` checkpoints so scrubbing back does not resimulate from zero
- [x] Baked sequences: `$F` / `$F4` in file paths, `fileCache` record mode, `fileRead`, `fileTrail`; `.jngeo` geometry files
- [x] Frame-numbered image output: `imageOut` with `$F` / `$F4`, EXR and PNG
- [x] Ramps with `monotone` / `catmullRom` / `smooth` interpolation (for value-over-position, not value-over-time)
- [x] `pathMotion` derives arc length and velocity from sample times
- [x] Save/load of keys, expressions, fps and optional time in JSON5; undo/redo (`History`); `Keyframe` exposed to Python via `@scriptable`
- [x] CLI: `jitnodesCli --time T` renders one time to SVG/PNG
- [x] Cancellation and progress callbacks for cooks; threaded cook

## 2. In place: curvy app

- [x] `GraphDocument::setTime(seconds)` (not an undo step), `time()`, `onTimeMoved` callback; `SketchDocument::timeChanged` refreshes time-following objects
- [x] Keying API: `setGraphKey`, `removeGraphKey`, `hasKeyAtTime` (undoable); editing a keyed parameter writes a key at the current time; removing the last key leaves a plain number
- [x] Expression API: `setGraphExpression` (one undo step, returns parser error text). The `ExpressionField` UI (`=expr` in the accent colour) is on `main` only, not in v2
- [x] Key diamond (2026-11-29, v2): `KeyDiamond` at the left of every keyable row of the Node and Transform panels, as in `animation.html` / `rig.html`: hollow muted (not keyed), accent with a dot (keyed, no key here), filled accent (key at the playhead); a click keys or unkeys at the playhead (`GraphDocument::toggleGraphKey`); hidden for expression-driven and non-number rows. The `ParamGrid` / `ExpressionField` diamond and Ctrl+K described in `design.md` (2026-10-25) are `main`'s and were not ported. Not yet: Ctrl+K in a field, colour rows (key all channels, see 4b)
- [x] Expression and keyed fields (2026-11-29): an expression-driven number shows its expression in the theme's `expression` colour (violet), a keyed one its value in the accent (amber); typing text makes an expression, a number replaces one (as the jitnodes editor does). No `fx` button yet
- [x] Driven objects: objects whose chain has expressions/keys/move-points show the cooked result at the current time and snap back on outline edits
- [x] Placement and move-points cooks read **resolved** (time-evaluated) values
- [x] Asset events: `onFrameChanged(node, frame, playing)` fired from `onTimeMoved` (`playing` is true during timeline playback)
- [x] Python console / `PythonNode` access to `set_keyframes`, `set_expression`, `is_animated`
- [x] Documents save `time` and `fps` inside `graph` (`.curvy`)
- [x] Design done on paper: `docs/ui-design.md` (timeline, dopesheet/xsheet, onion skin, rigs, gestures), mockups `docs/mockups/animation.html`, `timelineBar.html`, `rig.html`, `flow.html`
- [x] Symbols in time (2026-12-30, DG-56): an instance loops, plays once or holds one frame, with an offset and a keyable speed or frame; its cycle is a row of the timeline
- [x] Timeline bar: `TimelineBar` (view) and `TimelineController` in v2, shown with `view.timeline` (M); see `design.md`, "WorkspaceController restructure", stage 2

## 2b. newui animation: can it be leveraged?

Surveyed `jimcrafton/newui` (`include/newui/animation.h`, `animationframe.h`, `runloop.h`, `src/animation.cpp`, `unittests/test_animation.cpp`).

What it is: a **UI-property animator**. `AnimationManager` (singleton) holds `Animation`s, each with `Key`s at whole-frame numbers; each `Key` sets values on newui `ObservableProperty` objects. Interpolation is `Linear/EaseIn/EaseOut/EaseInOut`, or a custom function for struct types (Point, Color). It ticks from the run loop's idle task (`addToRunLoop`), has a settable frame rate and loop flag, and `Bundle` can save/load animations in `.newui` files.

**Verdict: use it for the app's own UI, not for document animation.** Document animation should stay on jitnodes keys, because those are what get saved in `.curvy`, undone, cooked, exported and scripted.

| newui piece | Use in curvy |
|---|---|
| `AnimationManager` + run-loop idle hook | Possibly drive the Play loop (replaces the hand-rolled 16 ms timer) and the `onFrameChanged` tick. It is a process-wide singleton with integer frames, so a thin adapter that maps its frame to `GraphDocument::setTime(frame/fps)` is needed. Check it will not also be running UI animations at a different frame rate (`setFrameRate` is global) |
| `Animation`/`Key`/`KeyValue` on `ObservableProperty` | Panel and widget effects only (dock slide, fades, key-diamond feedback). Not suitable for document parameters: keys are bound to live property pointers, whole frames only, not float time |
| `InterpolationKind` ease curves | Fixed four curves, no Bezier handles, so they do not replace the jitnodes Bezier easing item in B. The `ease()` function could be borrowed as a reference for the jitnodes `smooth`/ease modes |
| Custom interpolation function | Pattern for struct-typed values; relevant if typed (colour/point) keys are added in jitnodes |
| `Bundle` save/load of animations | For UI resources only; the document keys go in the `graph` section |
| Timeline UI widgets | None found: no scrubber/dopesheet/key-row control in newui's animation code. The timeline bar and dopesheet are curvy's to build (check `newui/include` for a Slider/ScrollBar to reuse) |

Questions to settle: does the playhead stay a wall-clock timer in curvy (recommended, so frames can drop under load) or become `AnimationManager`-driven; and does the UI want its own animations at all (this is the only place newui's system is a clean fit).

## 3. To add

Ordered roughly by dependency. Items marked (jit) are changes in jitnodes.

### A. Finish the basic timeline (foundation)
- [x] Port `TimelineBar` from `main` onto `GraphDocument::setTime`; wire `view.timeline` (M), enable the dimmed command (2026-11-28; a top-bar Timeline button instead of a menu item)
- [x] Play/Stop on a wall-clock timer, loop; set `playing=true` in `fireFrameChanged` (2026-11-28; no default key, by the owner's choice)
- [x] Document settings, saved: frame range (start/end), work range, fps, edited in the Timeline panel, titled Frame range since 2026-12-12 (2026-11-28)
- [x] Frame-drop behaviour on slow cooks (skip frames, never queue: done 2026-11-28); cancelling an in-flight cook is not needed, cooks are synchronous on the main thread (owner, 2026-11-29)
- [ ] Per-frame result cache so replay of a cooked range is instant (invalidate on graph edit)
- [ ] Ruler/time axis with ticks, current-frame marker, snapping

### B. Keys and easing
- [x] Key at playhead from the UI (2026-11-29): the diamond keys one parameter; `timeline.key` (K) / `timeline.unkey` (Shift+K) key the selection's transforms; auto-key (Timeline panel switch, `timeline.autoKey`) keys any float parameter that is edited
- [x] (jit) Bezier easing / tangents per key; ease in/out presets, key tangent handles (2026-12-02, AN-04: `KeyInterp::bezier`, in / out slope and influence per key, `KeyTangent` free / automatic, `makeBezier`, `easeKey`; timeline Ease ring Bezier / Ease in / out / in-out / Auto; Python `ease_keys`, `key_handles`, `set_key_handles`). Handles are dragged in the timeline's Curves mode (AN-15 stage 5)
- [ ] (jit) Typed keys: int, enum/choice, bool, colour (needed for switch layers, visibility, drawing substitution). Today only float is keyable; string params are not animatable
- [ ] (jit) Per-key interpolation editing API with undo; key copy/paste/retime helpers (curvy-side `putKey` only creates linear keys)
- [ ] Keyed-parameter indicators on canvas objects and in the graph view

### C. Timeline/dopesheet editing UI
- [ ] Keyed rows panel: Selected / All tree, summary rows, collapse, scroll
- [ ] Key selection model (parameter, key) pairs; click, shift-click, box-select, select all/at frame
- [ ] Drag to retime with snapping; G move, E scale about playhead; copy/paste/duplicate; insert/remove frames (ripple)
- [x] Interpolation change for selection (Smooth/Linear/Step/Bezier and the ease presets, timeline Ease ring)
- [x] Curves view (normalized curves, two-axis key drag) (2026-12-02, AN-15 stage 5: timeline Curves mode with Normalise / Fit, handle drag with Alt to break, expression curves, chips, edit one curve, full view; `docs/timeline-research.md` step 5)
- [x] Full dopesheet / xsheet view (Tab) (2026-12-02, AN-15 stages 5-6: full view over the canvas with Tab; Preview panel opens beside it; Xsheet panel with typed exposures; `docs/timeline-research.md` steps 5 and 6)
- [ ] Layer-style rows: eye/solo/lock, in/out bars per object (needs per-object time range support, see D)

### D. Document and object model
- [ ] Per-object lifetime (in/out), visibility keyable
- [ ] Group/subnet time offset and time remap (precomp)
- [ ] Interaction between expression-driven and keyed params (engine allows only one; decide UX for mixing, e.g. expression over a keyed base)
- [ ] Undo semantics for time and for playback (setTime is deliberately not undoable; decide whether playhead position is saved/restored)
- [ ] File format: schema entries for work range, markers, onion settings, per-key tangents; bump version only if older readers would misread (`native-format.md` rules)

### E. Drawn-frame animation (frame by frame)
- [ ] Drawings node (library of drawings) with a Timing of 1s to 4s, exposure strip on the timeline
- [ ] Switch layers / drawing substitution driven by stepped keys (depends on typed keys in B)
- [ ] Onion skin: neighbouring frames as ghosts (ranges, colours, keyed-only option)
- [ ] Line boil and held-frame handling

### F. Rigging and deformation (cut-out)
- [x] Point animation (2026-12-29, PI-27): poses of point offsets as keys of an `edit` node, on any shape; see `docs/pen-plan.md`
- [ ] Skeleton as transform nodes: bones with head, length, parent, attach fraction; rest/bind pose store and restore
- [ ] Pegs/parenting UI and constraints; IK
- [ ] Skinning/deformers: linear blend skinning with per-point weights (weights as point attributes), bend/squash/wave deformers
- [ ] Gesture scrubs (hold S/B/W and move) that write keys at the playhead
- [ ] Path morphing between shapes (point-count matching/resampling; tags and point ids already help)

### G. Rendering and output
Decision: **frame sequences first, EXR preferred.** Other formats come after the sequence export is solid.

Phase 1 (EXR sequence):
- [ ] Range export command: render the work range (start/end frame, fps from document) to `name.$F4.exr`; frame token and padding as in jitnodes `imageOut`
- [ ] Reuse jitnodes rather than writing a new writer. Already there: `ImageOutNode` (`$F`/`$F4` paths, `render()` writes on a worker thread), `exrFile.h` (float32 or half channels, ZIP, `uint32` channels for object IDs, arbitrary named channels such as `Z` or `id`), and a `linear` option that converts from sRGB. The `alpha` option is for PNG only; check how EXR alpha is stored (straight vs premultiplied) since compositors expect a convention
- [ ] Float rasterizer path: Blend2D is 8-bit, so a faithful float EXR needs either a float render path or an honest note that values are 8-bit-derived. Decide this early, since it sets whether EXR gives real HDR/AOV value
- [ ] Optional extra channels in the EXR (object ID via the `uint32` channel type, depth, AOVs) once the float path exists; the file format already supports them
- [ ] Colour management for EXR: linear vs sRGB working space, and how CMYK documents convert to RGB for output (ties to the CMYK work, see 4b)
- [ ] Render on a worker thread with progress, cancel, and resume or skip existing frames; one frame cooked at a time via `setTime`, no UI playhead disturbance (render on a copy of the network, or restore the playhead after)
- [ ] Output settings dialog: folder, base name, range, size/scale, artboard, color depth, compression
- [ ] Honour visibility/solo and artboards
- [ ] (jit) CLI: `--range a:b`, `--fps`, `--out name.$F4.exr`, so headless render works (CLI currently takes a single `--time`)
- [ ] Tests: render 3 frames of a keyed shape and compare pixels per frame; EXR read-back round trip; cancel mid-range leaves no partial file

Later (after the sequence is solid):
- [ ] PNG sequence (8-bit, likely trivial on top of the same loop)
- [ ] SVG / PDF per frame (vector, PDF keeps CMYK)
- [ ] Animated GIF/APNG, then video via an external encoder such as ffmpeg
- [ ] Motion vectors from cooking t and t+1
- [ ] Audio track import/scrub (jitnodes has an audio module; nothing in curvy yet)

### H. Performance and robustness
- [ ] Budget test for scrub/play on large documents (docs record 1.5 ms per timeline step on a 2000-object graph; keep a regression test)
- [ ] Simulation nodes in documents: decide a bake workflow (`fileCache` record) and expose it in UI
- [ ] Thread-safety: edits must not occur while cooking; playback timer + cook cancellation tests
- [ ] ASan/leak check of a 1000-frame cook loop (already listed in `py_scripting_plan.md`)
- [ ] GUI tests for the timeline (tests/gui style) and unit tests for key edit commands

### I. Scripting and events
- [ ] Python API for time (get/set playhead, play), range, fps, key edit, render range
- [ ] Wire `playing` and range into `onFrameChanged`; add onPlay/onStop if wanted

## 4. Suggested phasing for the plan

1. **Foundation:** A (timeline working and saved), B first half (key commands, auto-key), G phase 1 (EXR sequence export of a range).
2. **Editing:** B easing + C dopesheet/curves, D lifetimes.
3. **Content types:** typed keys then E drawn-frame, then F rigs/deformers.
4. **Polish:** G video/GIF, H performance, I scripting.

## 4b. Interaction with CMYK work (the other foundation feature)

v2 already has `colorspace.h`, a CMYK colour picker and CMYK in PDF/EPS/SVG import-export; colour params are float channel rows (`kind:color` with `channel:` tags). Decide these together with animation, since both touch the same parameters:
- [ ] Which space colour keys interpolate in (per-channel in the document's space is simplest and keeps CMYK values clean; converting through RGB would drift K)
- [ ] What happens to keys when a document or object changes colour space (convert key values, or refuse)
- [ ] Keyed colour channels in the parameter box (the diamond works per float; a colour row needs "key all channels")
- [ ] Gradient stops and ramp colours: whether they can be animated at all (ramps are string params, not animatable today)
- [ ] Export of animated frames in CMYK (PNG/EXR sequences are RGB; PDF per-frame would keep CMYK)

## 5. Open questions for you

- ~~Bezier easing in jitnodes~~: decided yes.
- ~~Float render path for true HDR EXR~~: decided yes. Engine source of truth: `curvy/3rdparty/jitnodes`.
- Frame-by-frame animation vs. cut-out rigs first?

## Sources

- jitnodes: `include/jitnodes/graph/animation.h`, `network.h`, `node.h`, `simulationCache.h`, `imageOut.h`; `docs/architecture.md`, `geometryFiles.md`, `fx.md`, `ramps.md`; `tools/jitnodesCli.cpp`
- newui: `include/newui/animation.h`, `animationframe.h`, `property.h` (`InterpolationKind`), `runloop.h`
- curvy v2: `include/curvy/document/graphdocument.h`, `src/document/graphdocument.cpp`, `src/ui/workspace/workspacecontroller.cpp`, `src/scripting/assetevents.cpp`; `docs/design.md`, `ui-design.md`, `asset-manager-plan.md`, `native-format.md`, `command-index.md`; `Resources/timelineBar.newui`
