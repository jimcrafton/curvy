# Timeline research (2026-12-01)

Why: the timeline bar (`docs/mockups/timelineBar.html`) is only a transport strip. The owner asked for web research on what exists and what suits
2D vector animation best, then 3 to 4 HTML design variations (`docs/mockups/timelineVariations.html` links them). After Effects is one candidate,
not the default.

Adobe help pages and docs.blender.org refused automated fetches; those two are described from general knowledge plus the community threads cited.

## Tools

| Tool | Layout | Row is | Keys and interpolation | Graph / curves | Scale | Worth taking |
|---|---|---|---|---|---|---|
| Moho ([timeline](https://www.lostmarble.com/moho/manual/timelinewnd.html)) | frame field, ruler, onion-skin tick strip, channel bars; active layer only | a channel (transform, points, bones, switch) | right-click per key: smooth, ease, linear, step, noisy, cycle; selected bone keys red | Graph Mode replaces the channels in place | one layer at a time (users miss the overview) | onion range on the ruler, in-place graph toggle, actions as reusable clips |
| Toon Boom Harmony ([timeline](https://docs.toonboom.com/help/harmony-24/premium/reference/view/timeline-view.html), [xsheet](https://docs.toonboom.com/help/harmony-24/premium/reference/view/xsheet-view.html)) | Timeline (rows) and Xsheet (columns, a row per frame) on one data model | a layer, expanding to function rows | keys on function curves; exposures as grey blocks | separate Function view; Xsheet shows function values as numbers | Selection Only mode | two views of one model; shared functions; Timeline for cut-out, Xsheet for drawn frames |
| OpenToonz ([xsheet](https://opentoonz.readthedocs.io/en/latest/working_in_xsheet.html)) | xsheet columns (or horizontal timeline) | a column of cells, each a drawing | function editor spreadsheet or curves | Function Editor | fold columns | compact column header (render, camstand + opacity, lock, thumbnail, parent); colour by content type; level strip |
| Adobe Animate ([timeline](https://helpx.adobe.com/animate/using/timeline.html)) | layer rows over a frame-cell grid | a layer | filled dot key, hollow blank key, tinted tween span | Motion Editor eases per property | layer folders | holds readable as cell runs; onion markers on the header |
| Synfig ([timetrack](https://synfig.readthedocs.io/en/latest/ui/panel_timetrack.html)) | timetrack aligned with the Params panel | a parameter | waypoint shape and colour = interpolation, in and out halves separate | curves panel | | document keyframes as dashed lines that lock neighbours; marked constant segments |
| Spine ([dopesheet](https://en.esotericsoftware.com/spine-dopesheet), [graph](https://en.esotericsoftware.com/spine-graph.md)) | dopesheet with a top summary row | a bone, collapsing to its properties | span lines: straight = linear, curved = bezier, dotted = stepped | separate Graph, shared key selection, synced zoom | property-type filters, current-tool filter, lock rows | summary row that scales the whole animation; span lines; graph crowded so dopesheet for timing |
| Rive ([timeline](https://rive.app/docs/editor/animate-mode/timeline)) | hierarchy + properties left, keys right | object and property rows, summary per object | key snapping to fps, quantize | value and speed graphs | search, Show Selected, single-key filters | drag the top bar to scroll, its ends to zoom; lockable work area fit to keys; one-shot/loop/ping-pong |
| Cavalry ([time editor](https://cavalry.studio/docs/user-interface/menus/window-menu/scene-window/time-editor/)) | rows per layer with clip bars (visibility) | a layer, expanding to keyed attributes | keybars join two keys: solid = changes, dashed = holds; drag a keybar | separate Graph Editor, previews procedural curves | | keybars as objects; align / scale keys; copy easing; pacing markers (seconds or BPM) |
| LottieFiles Creator ([timeline](https://docs.lottiefiles.com/en/creator/07_animation/timeline.md)) | bottom panel, layer tree, animated properties only | layer / property | J / L jump to keys across layers | | | work area limits export; named segments; Keyframe Assistant (retime, distribute, reverse) |
| Jitter ([help](https://help.jitter.video/en/articles/16415500-understand-operations-vs-keyframes)) | lanes of operations | an animation operation on a layer (move, fade) | an end value over the resting state | | | very approachable; no per-property keys |
| Figma Motion ([blog](https://www.figma.com/blog/introducing-figma-motion/)) | timeline beside a frame in Motion mode | | auto-key; key spacing sets the pace | | | handoff shows easing |
| After Effects | switch columns, parent, time display, search; navigator, work area, in / out bars | a layer, twirling down to properties | keys per property | graph editor toggles in place | search, shy, solo | users ask for folders ([thread](https://community.adobe.com/feature-requests-530/folders-in-after-effects-timeline-1215286/index3.html)), a real dope sheet ([thread](https://community.adobe.com/feature-requests-530/an-animation-dope-sheet-in-after-effects-1629664)) and active-range indicators ([thread](https://community.adobe.com/feature-requests-530/visual-active-animation-range-indicators-in-the-timeline-1629615)) |
| Blender ([thread](https://blenderartists.org/t/dope-sheet-vs-graph-editor/599522)) | channel region + keys; Summary, object, action, group, F-curve rows | a channel | key icons by key type and handle type; hold bars | separate Graph Editor (split or swapped) | Only Selected, search, filters | timing in the dope sheet, polish in the graph |
| Krita, TVPaint (no source fetched) | layer rows over frame cells | a drawing layer | exposures and holds as cells | separate docker | | simple, pen-friendly drawn-frame timing |

## Patterns across the 2D tools

- Timing and value are separate jobs: every 2D tool keeps a timing view (dopesheet, xsheet, keybars) apart from the curves, and AE users ask for that split.
- Summary rows retime many keys at once (Spine overview, Rive object rows, Blender Summary).
- The span between two keys is an object to show and drag (Spine lines, Cavalry keybars, Synfig constant segments, Blender hold bars).
- Rows follow the selection, with a pin (Spine lock, Rive Show Selected, Harmony Selection Only, Moho active layer).
- Exposure / visibility spans matter in 2D (Harmony blocks, OpenToonz cells, Cavalry clips, AE in/out bars).

## Directions (the four variations)

| | Direction | From | Strong | Weak |
|---|---|---|---|---|
| A | Dopesheet with summary rows and an in-place curves toggle; lifetime bar folded into the layer summary row | Spine, Rive, Blender, Moho, Synfig | matches curvy's keys on node parameters; retimes groups with one drag; pen-friendly; scales | shows layer lifetime less strongly than B |
| B | Layer timeline: lifetime bars, twirl-down parameters, switch columns, work area, folders | After Effects, Cavalry, Lottie Creator | familiar to motion designers; trims and offsets layers | dense; switch columns mouse-heavy; repeats state the node graph has |
| C | Exposure grid, xsheet-capable: frame cells for drawings and switches, function sub-rows, vertical xsheet mode | Harmony, OpenToonz, Animate, Krita | best for frame-by-frame vector drawing, swaps, lip sync | needs drawings / switch layers (phase 3 and 4); too much for procedural motion |
| D | Clip / operation lanes: one lane per object, bars are named moves with an easing chip, keys hidden until zoomed | Jitter, Figma Motion, Rive | fast, ring- and pen-native, scriptable | ceiling for character animation and fine timing |

Research ranking for a pen-first node-based 2D vector editor: A (with B's lifetime bar in the layer summary row), then C as a second mode of the
same panel, D as a "simple" density, B alone last.

## Owner's decision (2026-12-01)

- **Timeline = variation A** (keys and summary rows, curves in place) in the bottom dock, with **C's exposure grid as a mode** of the same panel
  (Keys / Curves / Exposure).
- **Xsheet = a right-dock panel**: the vertical exposure grid (frames down, layers across), which fits the narrow, tall right dock; it tears off
  into a floating window like every right-dock panel.
- **Full dope sheet = a view that takes over the canvas area**, as the graph view does, for heavy timing work (the bottom dock stays compact).
- B and D are not built. D's named motions may come back later as a simple density of A.
- **Workspace layout (2026-12-01, from `docs/mockups/timelineLayouts.html`): layout 4 with layout 3's inline exposure.** One thin timeline bar and no
  tool row; modes and key verbs in a timeline ring (Space, or press on a selected key); the full dope sheet is entered like the graph view with a
  "Canvas > Dope sheet" crumb. No Exposure mode: drawing and switch rows always draw as frame cells, float parameters as keys; the ring switches
  Keys / Curves. The bar's time display and transport read like layout 1 (`0018 / 48  24 fps`, First / Previous / Play / Next / Last, Loop, Key,
  Auto-key). A **Preview panel** in the right dock shows the page at the playhead, so the picture stays visible while the dope sheet has the
  canvas area. Final mockup: `docs/mockups/timelineChosen.html`.

## newui mockups and build plan (2026-12-01)

Convertible mockups (converted with `--fragment`, 0 validator errors; `MutedText` text roles added by hand to the captions):

| Mockup | `.newui` | Drawn in code (placeholder views) |
|---|---|---|
| `docs/mockups/timeline.html` | `Resources/timeline.newui` (replaces `timelineBar.newui` when built) | `timelineHeaders`, `timelineRuler`, `timelineRows` |
| `docs/mockups/previewPanel.html` | `Resources/previewPanel.newui` | `previewView` |
| `docs/mockups/xsheetPanel.html` | `Resources/xsheetPanel.newui` | `xsheetView` |

The bar's crumb row (`timelineCrumb`) shows only in the full view; `timelineNormalise`, `timelineFit` and `timelineReadout` only in Curves. The
current frame field's accent colour is set in code (newui has no accent text role). The timeline ring is a `RadialMenu` made in code.

Build stages (each built and tested before the next):
1. Timeline view from `timeline.newui` in the bottom dock in place of `TimelineBar` (same transport commands); ruler with ticks, work range and playhead.
   **Done 2026-12-01:** `TimelineView` (`include/curvy/ui/timeline/timelineview.h`) loads `timeline.newui` and fills the bottom dock; `TimelineRuler` draws
   ticks (steps of 1, 2, 5, 6, 10, 12, 24 ... frames chosen from the width), frame numbers, the work range bar with the outside shaded and the
   playhead flag, and a press or drag on it picks frames (one move per new frame, clamped; the keyboard goes back on release);
   `TimelineScale` maps frames to x for the ruler and, later, the rows. Loop is a toggle (`TimelineController::setLooping`, command
   `timeline.loop`, not saved; off stops on the last frame); Key and Auto-key buttons call the existing commands. The crumb and the Curves-only
   parts are hidden; headers and rows are empty placeholders. `TimelineBar`, `timelineBar.newui` and `timelineBar.html` are removed.
   Tests: `TimelineTest.*` (37 with teardown), `TimelineScaleTest`.
2. Row model from the node tree (summary rows, parameter rows, Selected / pinned), headers, keys and spans, inline exposure cells, expression tracks.
   **Done 2026-12-01:** `TimelineRowModel` (`include/curvy/document/timelinerows.h`): rows for the document, each layer and group (front first,
   nested by depth, a label colour picked by node uid, the frames of every key under it), and each animated float parameter (keys or an
   expression) of the object's own node and the nodes in its network (a transform's parameters by their Transform panel captions, others as
   "node param"). `TimelineScope::Selected` (default) lists the objects the selection is in, with the layers and groups around them and
   everything inside a selected object; with nothing selected, or `All`, every object. Objects open and close (twirl); a closed one keeps its
   summary keys. `values()` gives each parameter's value at the playhead and its key mark. Rebuilt on graph change (edit, undo, load),
   selection change and New / open; values on every time move. Views (`include/curvy/ui/timeline/timelinelanes.h`): `TimelineHeaders` (twirl, colour chip,
   name, value in accent when keyed or the expression colour, key diamond) and `TimelineLanes` (faint bar + summary keys on object rows; keys by
   interpolation: diamond linear, circle smooth, square constant; a line where the value changes, dashed where it holds; expression track;
   work-range shading; playhead), scrolled together by the wheel. **Exposure cells, until typed keys exist:** a parameter whose keys are all
   constant (held) draws as runs of cells labelled with the value. Pin, Selected / All in the UI and eye / solo / lock wait for the ring
   (stage 4) and phase 3. Tests: `TimelineRowsTest.*` (9).
3. Key selection (click, Shift, box), drag to retime, scale; undo steps; Python access to the row model and the selection.
   **Done 2026-12-01:** `GraphDocument::retimeGraphKeys` / `deleteGraphKeys` / `setGraphKeyInterp` (one undo step each) on `KeyRef`s
   (node, param, time), built on the pure `retimeKeyframes` (new time = pivot + (time - pivot) * factor + offset on a whole frame; a moved key
   replaces a still one it lands on; of moved keys on one frame the later wins), and `setGraphKeyframesLive` for drags. `TimelineController`
   keeps the selected keys (`selectedKeys` / `setSelectedKeys`, pruned after an edit or undo, followed when moved, cleared by New / open):
   a press on a key picks it, on a summary mark every key at that frame under the row; a press on a key already selected keeps the
   selection; Shift toggles; a box on empty lanes selects the keys inside (summary rows bring every key under them); a click on nothing
   clears. Dragging from a key moves the selection by whole frames live and records one undo step at the release; Ctrl+drag scales it about
   the playhead. `moveSelectedKeys`, `scaleSelectedKeys`, `deleteSelectedKeys`, `setSelectedInterp` are ready for the ring (stage 4).
   Python: `doc.keys` / `retime_keys` / `delete_keys` / `set_key_interp` and the `curvy.timeline` submodule (`docs/py-curvy-module.md`).
   Tests: `TimelineKeysTest.*` (8), `RetimeKeyframesTest`, `ScriptModule.readsRetimesDeletesAndHoldsKeysInFrames`.
4. The timeline ring and its `timeline.*` commands (ring docs, command index).
   **Done 2026-12-02:** the ring opens with Space over the timeline, a right press (pen barrel) on the lanes, or a tap on keys already
   selected; it sits on the canvas just above the timeline. Slots Ease > (Linear / Smooth / Step), Copy, Paste, Scale > (50 / 80 / 125 / 200%
   about the playhead), Delete, Key, Curves and Full view (built in stage 5); the hub "Rows..." has Selected / All and Pin
   (`TimelineRowModel::setPinned`: the Selected scope keeps the objects selected when pinned). Copy / Paste: `GraphDocument::copyGraphKeys` /
   `pasteGraphKeys` (`KeyCopy`: back on the parameters they came from, the earliest at the playhead, one undo step). Python:
   `curvy.timeline.copy_keys` / `paste_keys` / `pinned` / `set_pinned`. Layout and commands: `docs/ring-menus.md`, `docs/command-index.md`.
   Not built: pasting onto other objects' parameters, Reverse. Tests: `TimelineKeysTest.*` (14), `RingChoiceTest` lists.
   **Bezier keys (AN-04, 2026-12-02):** the Ease sub-ring gained Bezier (keeps the curve, adds handles), Ease in / Ease out / In-out
   (flat handles reaching half the segment) and Auto (automatic tangents); bezier keys draw as rounded diamonds; copy / paste carry
   the handles; scaling keys keeps each segment's shape (slopes scale with the segment's length). Test
   `TimelineKeysTest.theEaseRingHasBezierPresetsAndAutomaticTangents`.
5. Full view in the canvas area with the crumb; Curves mode (move keys in time and value, and drag bezier handles: the data, ease
   presets and automatic tangents exist since AN-04).
   **Done 2026-12-02:**
   - Curves mode (`timeline.curves`, ring U, "Keys" there while on). The lanes become one graph of value against time over the same
     ruler: every parameter row with keys that are not all held is a curve in its parameter's colour (`timelinecurves::colourOf`), an
     expression is drawn violet and dashed from samples taken over the frame range when the rows are built
     (`jitnodes::Network::paramValueAt`, which leaves the network's time and dirty flags alone), held (switch / drawing) rows have none.
   - Headers: a curve's row has a chip (hollow while hidden); a press on it shows / hides the curve, a double press on the name edits
     only that curve (the others are thin guides, "(editing)" after the name).
   - Normalise (bar button, `timeline.normalise`, Rows ring N): on, each curve spans the height (grid 0..100%); off, one shared scale
     whose values label the grid. The framing is kept while editing, so keys do not jump: Fit (bar, `timeline.fit`, Rows ring T)
     frames the shown curves again; entering Curves mode fits, and a curve seen for the first time is framed on its own.
   - Editing: a drag from a key moves the selection in time (whole frames) and value (each curve by its own scale), Shift keeps to the
     axis moved most, Ctrl scales the timing about the playhead as in Keys mode; one undo step "Move Keys". A selected bezier key shows
     its handles; dragging one sets its slope and reach (`timelinecurves::setHandle`: an automatic key becomes free, the reach stays
     between the key and its neighbour), the other handle turns with it unless Alt is held; one undo step "Shape Key Handle". A box
     selects the keys inside it, Shift adds. The readout says "Move Y, frame 24: 120.0" for the key under the pointer (or whose handle
     is dragged).
   - Full view (`timeline.fullView`, ring F, Tab over the timeline): the timeline view moves onto the canvas (as the graph overlay
     does) with the "Canvas > Dope sheet" crumb, and the bottom dock collapses; Esc, Tab or a click on the crumb put both back. The
     canvas tools stand down meanwhile (the input's "graph shown" test covers it), showing the graph leaves it, closing the document
     leaves it, and hiding the timeline (`view.timeline`) leaves it first. Works in Keys and Curves mode. In the full view the timeline paints
     its own background (the app colour); docked it has none, so the dock shows behind its bar and header strip as before (without it,
     the canvas's rulers and page showed through, found in the app 2026-12-02).
     Since 2026-12-09 (CQ-02 step 2) `TimelineView` is itself a `SubView` (it loads `timeline.newui` as its own child): the workspace
     adds it to the bottom dock, which frees it with the dock, and the full view moves the whole `TimelineView`, wiring and all, onto
     the canvas and back to the parent it had.
   - Python: `curvy.timeline.mode` / `set_mode`, `normalised` / `set_normalised`, `fit_curves`, `full_view` / `set_full_view`,
     `curve_shown` / `set_curve_shown`, `edited_curve` / `set_edited_curve` (`docs/py-curvy-module.md`).
   - Found on the way: jitnodes `Node::hasSameStateAs` ignored key handles, so an edit that only changed handles left no undo step;
     it now compares the tangent, slopes and influences.
   - Not built: zooming or panning the value axis by hand (Fit only), scaling values of a box of keys (the Preview panel beside the full
     view came in stage 6). Tests: `TimelineCurvesMath.*`, `TimelineCurvesTest.*` (8), jitnodes `paramValueAtReadsAnotherTimeAndKeepsTheCurrentOne`.
6. Preview panel and Xsheet panel in the right dock.
   **Done (2026-12-02).** Two right-dock panels after Activity, both collapsed by default, both tear off like the others.
   - Preview (`PreviewPanel` / `PreviewView`, `Resources/previewPanel.newui`, `panels.preview`): the page at the playhead, drawn by the
     document's renderer through its second render view (`RenderNode::renderAt`, cached on geometry, scale, origin, size and renderer
     revision), so the canvas's picture is untouched. Fit, or 100% centred on the selection and panned by dragging. The selected shapes
     are outlined in the accent; a click on a shape selects it (Shift adds), a click on nothing clears. "frame N" follows the time.
     Entering the full view shows the right dock and opens the Preview; leaving puts the panel, its hidden state and the dock back.
   - Xsheet (`XsheetPanel` / `XsheetView`, `Resources/xsheetPanel.newui`, `panels.xsheet`): a frame column and a column per keyed
     parameter of the timeline's rows (expressions left out), headed by the object's colour chip and "object parameter"; the caption is
     the rows' caption. A held column (every key holds: drawings, switches) writes the value where it changes and a bar while it holds;
     another writes the value on its keys. The playhead's row is highlighted, each second has a stronger line; Follow scrolls to it.
     A press on a frame number moves the playhead; a press on a cell selects it, a drag or Shift press a run of the column; Up / Down
     move it. Typed digits, `.` and `-` go into the run's first cell, Return sets it, Esc drops the typing or hands the keyboard back.
     Setting goes through `GraphDocument::setGraphExposure` (`exposeKeyframes`): held, one hold key at the first frame, the keys inside
     go, and a key at last + 1 gives back what followed (unless a key is there or the value is the same); not held, a key on every frame
     (an existing key keeps its ease, a new one takes the ease before it). One undo step ("Expose" / "Key Frames"), said in the status bar.
   - Python: `doc.set_exposure(node, param, first, last, value, held=True)`.
   - Not built: Onion (the Preview's button is disabled; onion skin needs cooking at other times), drawing-swap columns from a drawing
     list (columns are parameters for now), a scroll bar on the sheet (it scrolls by the wheel and by Follow). Tests: `ExposeKeyframes.*`,
     `XsheetTest.*` (7), `ScriptModule.setsAnExposureOverFrames`.

## Must-haves in every variation

- Rows from the node tree (subnet = group), search, show selected with a pin, parameter-type filters, collapse to summary rows.
- Summary rows that move and scale keys; a timing-scale gesture on a box selection.
- Interpolation visible at a glance (key shape plus span line), holds marked, expression-driven parameters as a distinct non-key track.
- Work area / playback range and saved named segments; the work area feeds render output.
- Ruler in frames and seconds, markers, onion-skin range on the ruler, jump to previous / next key across rows.
- Pen zoom and pan by dragging the scroll bar's ends (no wheel needed); fit to selection or work area.
- Shared key selection and zoom between the key rows and the curves.
- Ring verbs: interpolation, align, distribute, reverse, copy easing, key all, delete.
- Solo, mute, lock per row; pacing markers.
- All of it reachable from Python (row model, selection, segments, interpolation).
