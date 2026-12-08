# Perspective setup and guide styles

How the Perspective tool (`tracePerspective`) starts a rig and shows its guides. The mockups are `docs/mockups/perspectiveSetup.html` (the whole
flow, in a browser) and `docs/mockups/perspectivePicker.html` (the picker card, converted to `Resources/perspectivePicker.newui`).

## The flow

1. A new document has no rig. Choosing the Perspective tool (Trace ring P) opens the **picker**: nine pictures, a column per point count (1, 2, 3) and a
   row per variant. The same picker opens from the tool's options card, row Setup, "Choose type...".
2. Picking one calls `SketchDocument::setupPerspective(kind, variant, x, y, scale)`: the rig's points are replaced (one undo step; spacing and style are
   kept) with the points of that setup, round the middle of the canvas, and the **setup box** shows.
3. Dragging a face of the box moves the point it heads for. Dragging right or up moves the point further away, left or down closer; 200 screen pixels are
   one doubling (the same drag as Space + Ctrl zoom). The left face moves the left point, the right face the right point, the top or bottom face both;
   in three point the secondary button moves the vertical point. In one point the point simply follows the mouse in both directions. One undo step per drag.
4. Enter puts the box away (the guides stay); B brings it back (or the options card's "Show / hide box"). The rig, its spacing and style are saved with
   the document, so the picker only shows for a document with no points.

## The nine setups

| Kind | Variant 1 | Variant 2 | Variant 3 |
|---|---|---|---|
| 1 point | looking into the box (point inside it) | level, point to the side | point above, box below |
| 2 point | eye above the box | eye level with the box | eye below the box |
| 3 point | looking down | slight tilt down (vertical point far away) | looking up (vertical point above) |

## Geometry (`PerspectiveGizmo`, `include/curvy/document/perspectivegizmo.h`)

The rig stays a list of points. The gizmo is worked out from them every time, so nothing about the box is saved. Sizes are screen pixels times
`scale` (1 / zoom), so the box keeps its size at any zoom. `anchor` is where the box sits (the middle of the canvas when the tool starts) in one and
two point.

- **Three point is not free.** The centre of vision is the orthocenter of the triangle the three points make, and the box is drawn round it. With the
  horizon level and `d_L`, `d_R` the distances of the left and right points from the vertical point's x, and `h` the vertical point's y minus the
  horizon, the centre of vision is `d_L * d_R / h` below the horizon (above it when `h` is negative). Dragging a horizontal point therefore moves the
  horizon, not the box; the vertical point cannot come closer than `1.05 * sqrt(d_L * d_R)` and a horizontal point stops where the product would pass
  `(h / 1.05)^2`, which keeps the triangle acute (the centre of vision inside it). Hand-placed points that are not a valid setup still draw a box when
  the three points allow one, and nothing is clamped until they are dragged.
- **Two point** has no such constraint; the box's near edge is on `anchor.x` (the middle of the two points when the anchor is outside them).
- Distances are at least 160 pixels from the axis and at most 6000.
- `PerspectiveGizmo::setup(kind, variant, anchor, scale)` gives the points of a fresh rig; `layout()` the faces (back to front, tagged Left, Right or
  Top for the drag), the gray rays to the corners, the centre of vision and the triangle; `dragged(side, secondary, factor)` and `moved(delta)` the points
  after a drag. All of it is plain geometry with unit tests (`PerspectiveGizmo.*`).

## Guide styles

The fan (a full line every `step` degrees through a point) is drawn from the **active point** only, in the layer's style
(`PerspectiveRig::GuideStyle`, saved as `trace.perspectiveStyle` when not Active, one undo step through `setPerspectiveStyle`). The active point is
set by a press on a point or a face of the box, Tab, or `perspective_active`; it is not saved and not an undo step.

| Style | What is drawn |
|---|---|
| Active (default) | the active point's full fan; the other points are only markers |
| +Faint | the active fan, the others very faint |
| Cone | only the half-lines of the active fan that head within 35 degrees of the box |
| Fade | the active fan, each line fading out along its length away from the pointer (radius 260 px) |
| Rays | no fan; one ray from every point through the pointer, the active one strongest |

Fade and Rays follow the pointer, so the tool repaints on every move while one of them is the style. Cone needs the box's position (`aim`); a style that
is missing what it needs paints the plain fan. While the Perspective tool is current the tool paints the rig itself (`CanvasView::traceRigByTool`,
`TraceLayer::paint(..., withRig = false)`), so the pointer and the box reach the painting; with any other tool the layer paints it with no pointer.

## Options card

Rows: **Setup** (Choose type..., Show / hide box), **Spacing** (Off, 5, 10, 15, 30, 45 degrees; a spacing a script set to another value shows as the
nearest), **Guide style** (the five above). Spacing and style change the document, one undo step each; Reset puts back 15 degrees and Active.
Keys in the tool: F steps the spacing, Tab the active point, Enter / B the box, Delete removes the selected point, Esc drops a drag or the selection.

## Python

`doc.setup_perspective(kind, variant, x, y, scale=1.0)`, `doc.perspective_style` (`'active'`, `'faint'`, `'cone'`, `'fade'`, `'rays'`; a script has no pointer,
so Rays draws nothing for it) and `doc.perspective_active`. See `docs/py-curvy-module.md`.

## Not built yet

- A GUI test for the picker and the box drag (`tests/gui/`; ask before running).
- Dragging the horizon after the setup (Change type... picks a new variant instead).
- A Settings choice of the default style.
