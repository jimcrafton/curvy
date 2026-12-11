# Ring menus: what opens where

The ring (`RadialMenu`, `include/curvy/ui/workspace/radialmenu.h`) is the editor's only menu. Right press (pen barrel or mouse), a Space tap, or a click that the Select
tool treats as a "ring click" opens it at the pointer. Which ring opens depends only on context; it is decided in one place,
`RingsController::openRing` (`src/ui/workspace/ringscontroller.cpp`), which names a context (`timeline`, `node`, `noDocument`, `tracing`,
`overShape`, `page`, `workspace`); `contexts` in `Resources/rings.json5` says which ring each one opens. Ring contents are data in that same file
(`RingSet`, `include/curvy/services/ringset.h`; plan and schema in `docs/ring-menu-designer-plan.md`): edit the file, not C++, and run
`rings.reload` to see a change without restarting. A `null` slot is an empty position. Problems in the file go to the message log (source `rings`).

How a ring works, the same for every ring:

- Slots sit clockwise from the top (slot 0). Each has a label, a key (press it while the ring is open) and a command. A slot with an option box (a small
  circle at its outer end, or Shift + key) runs a second command, usually a card of options.
- The hub (centre) names the ring. Tapping it runs the hub command: the "..." dialog for a context ring, or "Back" (`ring.<parent>`) for a sub-ring.
- Choosing a slot closes the ring and runs the command. A `ring.*` command opens another ring at once (that is how sub-rings work). Esc closes the ring.
  There is no history: "Back" is just a hub command that names the parent.
- A press that opened the ring also works as a flick: release over a slot to choose it.

## 1. Which ring opens (as built)

Checked in this order, first match wins:

| # | Context | Ring | Hub tap |
|---|---|---|---|
| 0 | A document open, the mouse over the timeline (Space) | **Timeline** (see "The timeline ring") | Rows... |
| 1 | Node graph shown, a node selected | **Node** (title = node name) | Data... |
| 1b | Node graph shown, no node selected | none ("Select a node first") | |
| 2 | No document open | **New** | Create... (new-document dialog) |
| 3 | Pointer over a shape that is not dimmed | **Object** (selects the shape first unless it is already selected) | Properties... |
| 4 | Pointer on the page, no shape | **Create** | Shape options... |
| 5 | Pointer on the grey workspace around the page | **Document** | Setup... |

The trace layer takes no part in this: its tools return `false` for a right press, so the ring opens by the table above. Trace shapes are not
"shapes" (rule 3 only sees artwork), so over a trace line you get Create or Document.

## 2. The rings and where their slots go

```
(no document) -> NEW ........ Letter, A4, Full HD, Square -> new document
                              Open -> file.open ; Import -> file.importPdf ; Settings -> dialog.settings
                              hub: Create... -> dialog.new

page, no shape -> CREATE .... Rectangle, Ellipse, Polygon*, Star*, Line, Freehand*, Text -> tools
                              Select* -> tool.select          (* = has an option box)
                              Dimension -> tool.dimension     (M; added 2026-12-10, nine slots)
                              hub: Shape options... -> dialog.shape

on a shape ----> OBJECT ..... Arrange -> ARRANGE (front, forward, backward, back; hub Back -> OBJECT)
                              Group, Color (card), Stroke (card), Duplicate, Delete, Flip, Lock
                              hub: Properties... -> dialog.object

grey workspace -> DOCUMENT .. New artboard, Open, Save
                              New document -> NEW
                              Export -> EXPORT (Image, PDF, EPS, Artboards)
                              Import -> IMPORT (Picture, Trace image, PDF / AI)
                              View   -> VIEW
                              Select -> SELECT (By..., Similar)
                              hub: Setup... -> dialog.setup

VIEW ........................ Toolbar, Properties, Fit page, Theme, Graph, Timeline, Settings,
                              Dimensions -> view.toggleDimensions (D; added 2026-12-10, nine slots)
                              Rulers -> RULERS
                              hub: Back -> DOCUMENT

RULERS ...................... Rulers, Guides, Lock guides, Clear guides, Reset origin,
                              Trace rect, Trace line, Trace layer (show/hide), Trace select, Perspective     <- 10 slots
                              hub: Back -> VIEW

graph + node --> NODE ....... Display, Bypass, Freeze, Rename, Group, Ungroup, Enter, Exit
                              hub: Data... -> graph.data
```

Path to a trace tool today: empty grey area -> Document -> View -> Rulers -> Trace line. Three ring hops, from a ring that only
exists when the pointer is off the page. That is the confusion: the trace tools live in the Rulers ring because it was the nearest free place, and
the Rulers ring now has ten slots (the others have at most eight).

## 3. Problems to fix

1. Trace tools are buried three rings deep and only reachable from the grey workspace.
2. The Rulers ring mixes two unrelated things (ruler/guide switches, trace tools); at ten slots it is the most crowded ring.
3. While drawing guide shapes the user is always on the page, so the ring shown is Create (artwork tools), which is the wrong one for the job.
4. Nothing says "you are tracing". The sheet appears, but the ring does not change, so there is no quick way to switch trace tools or get out.
5. Nothing in the ring can be done to a trace shape or a vanishing point (delete, move, clear), because it is not an "object".

## 4. Proposal: a Trace ring, chosen by context

Make the trace layer a mode, the way the node graph is: a trace tool being current (`tracing`, the same test as `CanvasView::traceSheetActive`:
the current tool's id starts with `trace`) means the ring is the Trace ring wherever the pointer is. Leaving the mode is one slot.

New order in `openRing`:

| # | Context | Ring |
|---|---|---|
| 1 | Graph shown | Node (unchanged) |
| 2 | No document | New (unchanged) |
| 3 | **A trace tool is current** | **Trace** (new), anywhere on the canvas |
| 4 | Over a shape | Object (unchanged) |
| 5 | Page / grey workspace | Create / Document (unchanged) |

**TRACE ring** (8 slots, hub "Layer options..." opens the layer card: opacity, locked, clear; until that card exists the hub can just toggle lock):

```
TRACE ....................... Select -> tool.traceSelect          (key S)
                              Line   -> tool.traceLine            (key L)
                              Rect   -> tool.traceRect            (key R)
                              Perspective* -> tool.tracePerspective (key P; option box: clear perspective)
                              Show / hide layer -> view.toggleTrace (key H)
                              Lock layer -> trace lock toggle      (key K; new command)
                              Delete all -> clear trace            (key X; new command, one undo step)
                              Done -> tool.select                  (key D; leaves the mode, back to Create/Object rings)
                              hub: Layer options...
```

(The slot for the tool in use shows as the current one; room is left to add Ellipse / Polygon / Curve / Image by moving Lock and Delete into the
layer card.)

**How the user gets in.** One entry point, not three hops:

- **Document ring**: replace the `Select` slot (a sub-ring of two items, By... and Similar) with `Trace` -> `tool.traceLine`, and move By... / Similar
  to the Select tool's own options card (they are selection things). Then grey area -> Document -> Trace is one hop.
- **Create ring**: no change (it is full at eight; since 2026-12-10 it has a ninth, Dimension M, which the owner approved). Alternative if one hop from the page is wanted: swap the `Select` slot for `Trace` since Select is
  also reachable by the V key and the Select tool's card.
- Keyboard: a global key (suggest `T` when no text is being edited) runs `tool.traceLine` directly.

**Over a trace shape or vanishing point while in the mode**: the Trace ring still opens; a later step can make it a small "Trace shape" ring (Delete, Move
to... , Duplicate) when the pointer is over a trace outline, picked by `TraceLayer::hitTest` / `PerspectiveRig::hitTest` before rule 3.

**Rulers ring after the change** drops its trace slots and goes back to five: Rulers, Guides, Lock guides, Clear guides, Reset origin. Perspective is no
longer there; it is a Trace ring slot.

### Transitions with the proposal

```
no document ------------------------------> NEW

graph shown + node -----------------------> NODE
trace tool current (any pointer position) -> TRACE ---- Select/Line/Rect/Perspective -> stays in the mode (ring closes, tool changes)
                                                    |-- Done -> tool.select -> Create / Object / Document again
                                                    |-- hub -> layer card
page, no shape --------------------------> CREATE ---- Select -> tool.select
over a shape ----------------------------> OBJECT --- Arrange -> ARRANGE (Back -> OBJECT)
grey workspace --------------------------> DOCUMENT -- Trace -> tool.traceLine (enters the mode)
                                                    |-- View -> VIEW -> Rulers -> RULERS (Back -> VIEW -> DOCUMENT)
                                                    |-- Export / Import / New document -> sub-rings
```

### Update: the trace layer needs more tools

The trace layer is to get Line, Rect/Square, Ellipse/Circle, Curve, Arc and PolyLine, plus Select, Dimension (every shape can show and edit its figures)
and Snap toggles (Points, Edges, Crossings, Guides, Line-up, Perspective rays). That does not fit one 8-slot ring, so the proposal above changes to
two layouts, both mocked up and playable in `docs/mockups/ringMenus.html` (switch "As built" / "Proposed" and "Trace ring layout"):

- **A, tools flat:** TRACE = Line, Rect/Square, Ellipse/Circle, Curve, Arc, PolyLine, Select, Dimension (one tap to switch tools); the hub ("Layer...") opens
  TRACE LAYER = Snap (a ring of toggles that stays open), Perspective, Show/hide, Lock, Delete all, Done. Done and Snap take two taps.
- **B, grouped:** TRACE = Draw (sub-ring of the six drawing tools), Select, Dimension, Snap (sub-ring), Perspective, Layer (sub-ring), Done. Done is one tap,
  switching between drawing tools is two.

Option boxes on the slots carry per-tool defaults (Rect: square, from centre; Ellipse: circle, from centre; Arc: three points or centre-start-end;
PolyLine: closed; Curve: smooth through points or bezier handles, closed). A Curve is two or more clicked points, finished with Enter or a double-click.

**Decision (user, 2026-11-20): layout B, grouped.** The mockup opens on B.

### Built (2026-11-20): the Trace ring

`openRing` opens TRACE whenever the current tool's id starts with `trace` (before the shape test). Slots: Draw >, Select, Dimension, Snap >, Perspective, Done
(-> `tool.select`); the hub "Layer..." opens the Layer ring (Show / hide, Guides `trace.toggleGuides` key G, Lock `trace.lock`, Delete all `trace.clear`, Place image `trace.placeImage` key P,
Image tool `tool.traceImage` key I with option box `options.traceImage`; there is no Calibrate: a picture's size is typed on its card), so Layer is the hub,
not a slot, and the Layer ring has five slots.
Sub-rings: Draw (Line, Rect, Ellipse, Curve, Arc, PolyLine) and Layer, each with hub Back -> TRACE. **Snap is not a sub-ring** (changed 2026-11-21, mockup
`docs/mockups/selectShortcutsAndSnap.html`): the Snap slot is `snap.toggle` (master on/off, ring closes) with an option box `options.snap` that opens the
Snap card (`SnapTool`, never current: Snapping, Points, Edges, Crossings, Guides, Line-up, Perspective rays; the rows grey out while the master is off).
The flags are `Settings::snap` (`SnapOptions`, `include/curvy/document/snapoptions.h`), saved in the Drawing group of the settings file; `Snapper` reads them at every query.
Slots whose tool or switch is not built (Dimension was built 2026-11-20 as `traceDimension`; Ellipse, PolyLine, Curve and Arc were built 2026-11-20, the PolyLine and Curve slots' option boxes open their "Close the shape" card, the Arc slot's its "Place by" / "Clockwise" card) are dead until the command is registered (`WorkspaceController::registerCommands` or a feature controller's block that it calls).
The Document ring's `Select` slot became `Trace` (-> `tool.traceLine`); the Rulers ring is back to five slots. `ring.select` (By..., Similar) is still
registered and its commands still work, but no ring links to it any more: the Select tool options card now has By... / Similar buttons (2026-11-21), and
the Select by panel stays the only place with the property list. `ring.select` itself is dead and can be removed. No "keep open" ring flag was needed.

## The timeline ring (built 2026-12-02, AN-15 stage 4)

Design: `docs/timeline-research.md` (layout 4: verbs in a ring, no tool row) and `docs/mockups/timelineChosen.html`. The menu is the canvas's
`RadialMenu`; the timeline is in the bottom dock, so the ring opens at the pointer's place mapped onto the canvas and the menu's own clamp puts
it just above the timeline. It never acts as a flick (the press went to the timeline): it stays open for a tap or a key.

How it opens (`RingsController::openTimelineRing`, wired in `WorkspaceController`):

- **Space** tapped with the mouse over the timeline: `openRing` checks `timelinePointer` first (before the graph and every other rule), which is
  `TimelineView::pointer()` (the hovered view is inside the timeline) mapped to the canvas.
- **Right press or pen barrel** on the lanes (`TimelineLanes::onRingRequested`).
- **A tap on keys that were already selected** (`TimelineLanes::onKeyTap`, a press that moved less than `kDragSlop`; `pickKeys` returns
  whether the keys were all selected). A tap on unselected keys only picks them; a drag still moves them.

```
TIMELINE (hub: "N keys" or "Timeline"; "Rows..." -> ROWS)
  Ease  E -> EASE (Linear L, Smooth S, Step T, Bezier B, Ease in I, Ease out O, In-out N, Auto A; hub Back)
  Copy  C -> timeline.copyKeys          Paste V -> timeline.pasteKeys
  Scale S -> SCALE (50% 1, 80% 2, 125% 3, 200% 4, about the playhead; hub Back)
  Delete X -> timeline.deleteKeys       Key K -> timeline.key
  Curves U -> timeline.curves ("Keys" in Curves mode)   Full view F -> timeline.fullView
ROWS: Selected / All A -> timeline.scope, Pin P -> timeline.pin, Normalise N -> timeline.normalise, Fit T -> timeline.fit; hub Back
```

Key verbs are dimmed with no key selected, Paste until something is copied, Fit in Keys mode. The sub-rings open where the timeline
ring last opened. Bezier, the ease presets (in, out, in-out) and Auto came with jitnodes bezier keys (AN-04, 2026-12-02); the handles
are dragged in Curves mode (stage 5). In the full view the whole canvas area is the timeline, so Space anywhere there opens this ring.

## 5. Decisions needed

1. Trace ring chosen by "a trace tool is current" (proposed), or by an explicit toggle you switch on and off with a key?
2. Which slot gives way for the entry point: Document's `Select` (proposed), Create's `Select`, or both?
3. Are Lock and Delete-all slots wanted in the ring, or only in the layer card?
4. Should the Trace ring show on a right press over the grey workspace too (proposed: yes, same ring everywhere in the mode)?

## 6. Implementation notes (when decided)

- (Historical: rings were `*Ring()` functions in `ringscontroller.cpp` then; they are now entries in `Resources/rings.json5`.) `traceRing()` next to
  the other `*Ring()` functions; register `ring.trace` in `kRings`; register the new commands with the controller that runs them.
- `openRing`: one new branch before the shape hit test, using the tool id check already used for `traceSheetActive`.
- `rulersRing()` loses the four trace slots; `documentRing()` swaps `Select` for `Trace`; the By... / Similar commands (`select.by`, `select.similar`) get a
  home in the Select tool's options card (`docs/tools.md`).
- Tests: ring contents per context (the existing ring tests in `tests/test_workspace.cpp` pattern), and the entry/exit commands.
