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
