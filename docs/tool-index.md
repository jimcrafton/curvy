# Tool index

The master list of canvas tools. **Update this file whenever a tool is added, renamed, rebound or removed.** Design of the tool system
itself is in `docs/tools.md`; the trace tools are described in `docs/trace-layer.md`; the rings in `docs/ring-menus.md`.

Last updated 2026-12-12 (the toolbox in the left dock, shell plan S4; Direct select, Pen, Scissors, Eraser, Shape builder, Eyedropper, Lasso,
Artboard, Rotate, Scale, Reflect, Hand and Zoom added as planned commands for its buttons). The commands behind the ring slots are in `docs/command-index.md`.

**Toolbox.** The left dock holds the toolbox (`Toolbox`, `include/curvy/ui/tools/toolbox.h`; `Resources/toolDock.newui` from
`docs/mockups/toolDock.html`): two columns of buttons, each running its tool's `tool.<id>` command. Column 1: Select, Dimension, Direct select |
Rectangle, Ellipse, Polygon, Star, Line | Pen, Freehand, Paintbrush, Scatter Brush, Text. Column 2: Scissors, Eraser, Shape builder | Eyedropper,
Lasso, Artboard | Rotate, Scale, Reflect | Hand, Zoom. A tool that is not built is dimmed and takes no click; with the pointer on a button the hint
bar names the tool and its key ("Paintbrush (Shift+B)", "Rectangle: not built yet"). The current tool's button is marked, whatever chose it.
View > Toolbox (`view.toolbar`) hides and shows it.

**Hotkeys.** Since 2026-11-22 a tool has a plain-letter default key, bound in the `canvas` context (Select: V, Freehand: B, Paintbrush: Shift+B, Dimension: M) or the `trace` context (trace tools: L line, R rect,
E ellipse, P polyline, C curve, A arc, M dimension, S trace select, I image, G perspective): it fires only while the canvas has the focus, never while typing. The
keys can be changed on the Settings Keyboard page or with `curvy.commands.set_shortcut`. A tool is also chosen from a ring (Space, or a secondary press on the canvas), and the key is the
letter on its ring slot, pressed while that ring is open. The "Ring key" column gives the ring and the letter. Keys a tool handles once it
is the current tool are in the "Keys in the tool" column.

## Built tools

The current tool's title is shown at the left of the hint bar (`WorkspaceModel::hintTool`, set from `ToolRegistry::onCurrentChanged`); it reads "Nothing open" without a document.

| Tool (id) | Description | Chosen from (ring key) | Keys in the tool |
| --- | --- | --- | --- |
| Select (`select`) | Click, marquee, group isolation, Tab cycling, hold-key scrubbing (pointer at rest on an outline or fill shows the scrub chip; options `scrubKeys`, `scrubHints`). Move, scale and rotate (ED-06): drag a selected item (an unselected one is selected first) to move the selection, snapping; Alt when the drag starts moves copies ("Duplicate", Ctrl+D repeats it); the box has 8 scale handles and a rotate knob; a readout beside the pointer while dragging; each drag one undo step. Default tool. Shows no size labels (the Dimension tool does). | Create ring V (option box: options card); Trace ring Done X returns to it | Esc cancel a drag / leave group / clear; Enter close marquee; Shift+M cycle region; Ctrl+A all; Delete or Backspace delete the selected items (`edit.delete`); Tab / Shift+Tab cycle; arrows nudge by the Nudge distance (Settings, Drawing; 1 pt), Shift+arrows ten times (a run of nudges is one undo step); while dragging: Shift keeps a move to 0/45/90 degrees, keeps a corner's proportions, steps a turn by 15 degrees; Alt scales about the centre, turns about a single item's pivot; Ctrl turns snapping off; while the scrub chip shows, its keys (W O H B R ...) held + move sideways scrub, Shift snaps, Esc puts back |
| Dimension (`dimension`) | Shows and edits the selection's measurements (`DimensionOverlay`): width, height, a circle's radius, a curve's length, and the pivot marks. A click on a shape selects it (Shift or Ctrl adds), on empty canvas clears; drag a size label to scrub it (Shift / Ctrl+Shift finer, Alt about the pivot; one undo step); double-click a label to type a value ("3mm", "1 in"). Only this tool shows dimensions on the canvas; tools that make shapes are to show their own while drawing when `view.toggleDimensions` is on (none do yet: comes with Rectangle / Ellipse). Whole shapes only for now; points once a point-editing tool exists. | Create ring M; M (canvas) | Esc end a scrub / clear the selection |
| Freehand (`pencil`) | Drag to draw; on release cubic Beziers are fitted to the samples (`CurveFit`) and added as one path with a stroke in the isolated group or the top layer (a layer is made when there is none), one undo step. Options: Smoothing (0-100, default 40; greyed while an input asset is chosen, which does its own processing), Stroke width, Input asset (None or an installed input asset, with an "Edit in library..." button; with one the raw samples go through it and the stroke is not curve-fitted, see `docs/input-assets.md`). Pen pressure becomes the point attribute `w` (see `docs/pen-pressure.md`). | Create ring B (option box: options card); B (canvas) | Esc drop the stroke |
| Paintbrush (`paintbrush`) | The Freehand stroke drawn with a calligraphic nib: geometry -> `calligraphy` node -> fill, so the result is editable in the graph (nib size, angle and roundness are node parameters; one closed cubic outline per stroke). Pen pressure scales the nib. While drawing, a proxy band (pressure-scaled, centre line in red) is painted on the overlay; the fitted outline replaces it on release. Options: Smoothing (greyed with an input asset), Nib size, Nib angle, Nib roundness, Input asset. Art and graph brushes are not ported yet. | Shift+B (canvas); command palette (no ring slot yet) | Esc drop the stroke |
| Scatter Brush (`scatter`) | The Freehand stroke drawn as copies of a small shape: geometry -> `strokeScatter` node (with an `artwork` node as its second input) -> fill, editable in the graph. Pen pressure scales the copies. Options: Smoothing (greyed with an input asset), Shape (Dots, Stars, Squares, Diamonds), Size, Spacing, Scatter, Size variation, Rotation, Follow path, Input asset. Art and graph brushes are not ported yet. | command palette only (no key, no ring slot yet) | Esc drop the stroke |
| Trace line (`traceLine`) | Draw a guide line on the trace layer; perpendicular lock, ray snaps, line-up. | Document ring T; Trace Draw ring L | Esc cancel |
| Trace rectangle (`traceRect`) | Drag a rectangle on the trace layer (Shift square, Alt from centre). | Trace Draw ring R | Esc cancel |
| Trace ellipse (`traceEllipse`) | Drag an ellipse (Shift circle, Alt from centre). | Trace Draw ring E | Esc cancel |
| Trace polyline (`tracePolyline`) | Click vertices; Enter or double-click finishes; click first vertex closes. Option: close the shape. | Trace Draw ring P (option box) | Esc cancel; Enter finish; Backspace remove last vertex; Shift 45 degrees |
| Trace curve (`traceCurve`) | Smooth curve through clicked points (Catmull-Rom). Two points are legal. | Trace Draw ring C (option box) | as polyline |
| Trace arc (`traceArc`) | Arc by three points or centre, start, end. Options: place by, clockwise. | Trace Draw ring A (option box) | Esc cancel; Backspace remove last point |
| Trace dimension (`traceDimension`) | Click a trace shape to show its figures; double-click a label to type a value. | Trace ring M | Esc deselect shape |
| Trace select (`traceSelect`) | Select, move and delete trace items. Its card stays open: type Width and Height of the selection (scaled about its top left; "Keep proportions" lock on by default), X and Y (move) and Rotate by (deg) (turns about the box centre; rect and ellipse become polyline and curve); the card labels scrub; the selection box has 8 scale handles and a rotate knob (Alt about centre, Shift flips proportion / 15 deg steps). | Trace ring S | Esc cancel / clear; Delete or Backspace delete |
| Trace image (`traceImage`) | Choose, move (drag), resize in proportion (drag a corner) and delete reference pictures. Its card opens with the tool and stays open: type Width and Height (document unit, "Keep proportions" lock on by default) and set Opacity. | Trace Layer ring I | Esc drop drag / choice; Delete or Backspace delete |
| Perspective (`tracePerspective`) | Set up and edit the perspective rig: a picker of nine setups (1, 2, 3 point, three variants) makes the points and a setup box to drag; press on empty canvas places a point only while the rig is empty, on a point drags it. Guides come from the active point in five styles; spacing and style are its options. See `docs/perspective-setup.md`. | Trace ring P (options: Shift+P) | Esc cancel / deselect; F step the fan spacing; Tab next active point; Enter put the setup box away; B show it; Delete remove the selected point |

The Trace ring opens whenever the current tool's id starts with `trace`. Its other slots: Draw (sub-ring), Snap N (press = snapping on/off; option
box = the Snap card with Points, Edges, Crossings, Guides, Line-up, Perspective rays), Layer... (hub, a sub-ring
with Show / hide H, Lock K, Delete all X), Done X (back to Select).

### Options-only tools (registered, never current)

| Tool (id) | Description | Chosen from |
| --- | --- | --- |
| Snap (`snap`) | Carries the snap settings (`Settings::snap`) for the Snap card. | Trace ring Snap slot's option box |

## Not built yet (ring slots exist, dimmed)

| Tool | Ring slot | Notes |
| --- | --- | --- |
| Rectangle | Create ring R | v1 code in `tmp/`; recommended next tool |
| Ellipse | Create ring E | |
| Polygon | Create ring P (option box) | |
| Star | Create ring S (option box) | |
| Line | Create ring L | |
| Text | Create ring T | |
| Pen | none | still in `WorkspaceController` and `sketchobjects.cpp`; to become a `PenTool` |
| Direct select, Scissors, Eraser, Shape builder, Eyedropper, Lasso, Artboard, Rotate, Scale, Reflect, Hand, Zoom | none | toolbox buttons only (dimmed); planned commands `tool.directSelect`, `tool.scissors`, `tool.eraser`, `tool.shapeBuilder`, `tool.eyedropper`, `tool.lasso`, `tool.artboard`, `tool.rotate`, `tool.scale`, `tool.reflect`, `tool.hand`, `tool.zoom` |

Every tool in the two tables above (built or not) also has a toolbox button, except the trace tools (the Trace ring), Snap and Perspective.

