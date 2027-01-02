# Gradients plan (PN-11 to PN-17, with PN-07 and GD-06)

Status: **decided 2027-01-01** (section 6: all as recommended, except decision 4, changed to full support of PDF's function and mesh
shadings; steps PN-15 to PN-17 added the same day; mesh gradients rewritten 2027-01-02, decisions 9 to 14 open). Written against curvy `v2` at `0e84280`. A working brief for
Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session; each ends with `tools/stepCheck.py`.
Tracker rows in section 8; GD-06 ("Gradient fills and strokes, and their rows in the Node panel"), PN-07 (point gradients) and PN-08
(perspective paints, later) are this plan.

## 1. What there is

- **v2 has no gradients.** A fill or stroke is a flat colour: the appearance node (`src/document/appearancenode.cpp`) stamps per-primitive
  columns (`fill.r`, `fill.g`, `fill.b`, `fill.a`, `fill.intensity`, `evenOdd`; the stroke's width, cap, join, miter), and the artwork
  painter fills with one colour. SVG import draws a gradient as its stops' average colour, PDF import a shading as its average (and drops
  mesh shadings); both tally it.
- **v1 had them** (git history at `84b92ee^`, `include/curvy/sketchobject.h` and `src/sketchobject.cpp`, `src/gradientbar.cpp`):
  - `SketchGradient`: linear and radial, sorted stops (`GradientStop`: offset and colour), spread (pad, repeat, reflect), an angle, an
    optional explicit **axis kept as fractions of the object's bounding box** (so a gradient follows its object through moves, resizes and
    rotations with no bookkeeping), an **aspect** (an elliptical radial) and a **skew** (a gradient under a skewing transform), and
    **along the stroke** for stroke paints (colours by length along the path).
  - **Point gradients** (`GradientPoint`: a place as box fractions, a radius, a colour; the colour anywhere is the points' colours
    weighted by nearness in units of their radius), drawn into an image.
  - `PaintWarp`: a perspective map on paints (PN-08).
  - `GradientBar` (250 lines): the stop bar: markers in their own colour, click the bar to add a stop coloured as the gradient is there,
    drag a stop (kept selected past its neighbours), the selected one outlined.
  - The Gradient tool drew the axis on the canvas (in v1's canvas tools).
- **Blend2D** has linear, radial and conic gradients with pad, repeat and reflect, on both renderers; the float backend takes 16-bit
  stops (HDR stops are on the fork's list, its F8). Swatches tie colours (AN-23).
- **Mockups:** `docs/mockups/fillStrokeCard.html` (the fill and stroke card); v1's gradient bar in `Resources` history.

## 2. The model

- **A paint is solid, linear, radial, conic or points**, a parameter of the Fill or Stroke node, as v1's kinds. A gradient's parameters
  live on the same node: stops, spread, axis (start and end as box fractions), aspect, skew, angle, along-stroke (strokes), colour space of
  the blend (decision 6). Every value is an ordinary parameter, so **stops, the axis and the colours can be keyed**, driven by
  expressions and tied to swatches.
- **Stops are a list parameter** (each: offset, colour with alpha); a key holds the whole list (its colours and offsets interpolate between
  keys when the counts agree; a key with a different count holds, as the edit node's poses do).
- **Drawing:** the appearance node stamps a paint index on its primitives (a column `fill.paint`, 0 for solid), and the geometry carries
  its paints in a detail attribute (the table of gradients its primitives refer to), so many primitives share one gradient and a solid
  fill costs nothing new. The painter makes a `BLGradient` per paint (per primitive bounds when the axis is in box fractions), on the 8-bit
  and float renderers alike; `intensity` scales a gradient as it scales a colour (float renders keep it).
- **Box fractions by default** (decision 2): a gradient's axis is stored relative to the primitive's bounding box, as v1, so it follows the
  shape; a **user space** option pins it in the object's own space (what imports need when a gradient spans several shapes).
- **Point gradients** (PN-07) are drawn into a picture of the primitive's box (cached by parameters and size) and filled as an image
  pattern; on the float renderer as float pixels.
- **Function paints** (PN-15): a paint whose colour at each place is computed by a **wrangle program** of x and y (and the paint's
  own parameters a, b, c, d, time), run over a grid of points, one per pixel of the primitive's box at the target's resolution, and drawn
  as a cached picture. PDF's function shadings become such paints (their functions translated to wrangle), and a function paint goes
  back to PDF as a real function shading when its program can be written in PDF's calculator language.
- **Mesh gradients** (PN-16): a mesh is geometry: points with a colour attribute, joined into triangles or four-sided patches (Coons or
  tensor-product); Direct Select edits its points, poses animate them, colours are keyed or set by an upstream node; drawn by cutting
  patches into small triangles and blending colours across them, into a picture clipped to the shape. PDF's mesh shadings (types 4 to 7)
  come in and go out exactly; Inkscape's SVG `meshgradient` comes in.
- **Export check** (PN-17): before any export writes a file, it lists what will be drawn as a picture instead of kept as vectors.
- **Node graph flexibility:** since the paint is per primitive, an attribute upstream can set it: a node can give each copy of a copy
  network its own stops (a wrangle on `fill.stop1.r`, say), text glyphs can share one gradient across the word (box of the whole text) or
  each have their own (per glyph), and a symbol's exposed parameters can include its gradient.

## 3. Rules

- Gradients look the same on the canvas, in renders (8-bit and float) and in SVG and PDF exports; a test compares them.
- A solid fill draws exactly as today, at the same speed.
- Imports keep gradients as gradients wherever the format allows; nothing is flattened to an average any more.
- **No silent pictures:** anything an export must draw as a picture instead of vectors is listed before the file is written (PN-17), and
  a function paint that cannot go to PDF as a function says so on its node as soon as its program is written (PN-15).
- UI classes are views; no Win32 in curvy (checkNoWin32).

## 4. Steps

### PN-11 Linear and radial gradients on fills and strokes

- The paint kinds and gradient parameters on the Fill and Stroke nodes (section 2); the paint index and the paint table in the geometry;
  the painter's `BLGradient` per paint; pad, repeat, reflect; aspect and skew; along-stroke for strokes.
- Keyable stops (the list as one keyed parameter, as section 2 says); swatches tie a stop's colour (AN-23).
- The Node panel's Fill and Stroke sections: the paint kind, a gradient bar (v1's `GradientBar`, ported: markers, add by clicking the bar,
  drag, delete by dragging off or Delete, the selected stop's colour and offset fields), spread, angle, aspect; GD-06's rows.
- SVG export: `linearGradient` / `radialGradient` with `gradientUnits="objectBoundingBox"` (or user space), `gradientTransform` for aspect
  and skew, `spreadMethod`; PDF export: axial and radial shadings (type 2 and 3, with sampled or stitched functions), the right matrix.
- Python: `Fill.gradient` (kind, stops, spread, axis, aspect, skew), `Stroke.gradient`; the API snapshot.

**As built (2027-01-01).**

From v1 as it was: linear and radial, pad / repeat / reflect, the axis as box fractions, the angle while there is no axis, aspect and skew,
colours by length along a stroke (short pieces with a disc at each corner), the starting stops (the colour fading to white), and the
`GradientBar` (marker size, metrics, the last marker on top, a click adds a stop in the gradient's colour there, a dragged stop stays selected
past its neighbours, the selected one outlined).

What changed for v2's nodes:

- **The parameters** are on the Fill and Stroke nodes (`appearancenode.h`): `paint` (Solid, Linear, Radial; later kinds are added at the end),
  `spread`, `axis` (Angle, Box, User: v1's "an axis is set" became a choice), `startX` .. `endY`, `angle`, `aspect`, `skew`, `colorSpace`, the
  strings `stops` and `stopLists`, and on strokes `alongStroke`. Aspect and skew work with the angle too, which v1 only did with an axis.
- **Stops** are one text, `offset r g b a[ @link]; ...`. Empty means the starting stops, which follow the node's colour. A key of `stopsKey` is
  the number of a list in `stopLists`, as the edit node numbers its poses; lists with as many stops blend, another count holds. A swatch's link
  is in the stop, and a changed swatch changes the stops of every key.
- **The paint table** is not a detail attribute (jitnodes' hold only floats) but the string table of the primitive column `fill.paint` /
  `stroke.paint`: 0 is solid, any other number one gradient as text. Merging geometries renumbers it by itself. A solid fill has no such column.
- **Following the shape:** the node also stamps the columns `fill.u`, `fill.v` (`stroke.u`, `stroke.v`) on the points: where each point is in
  the gradient's space, with the transforms right before the node undone. `PaintColumns` fits the map from that space to the page and takes the
  box there, so a gradient goes through any later move, turn, scale or skew. The letters of a text share the text's box.
- **Alpha:** with a gradient the node's `alpha` does not count (the stops have their own); `opacity` does.
- **Drawing:** `BLGradient` per paint and shape. Linear light and an intensity put more stops between two (`Gradient::drawnStops`). On the float
  renderer Blend2D's stops stop at white, so a brighter gradient is drawn darker into a layer and multiplied up.
- **The Node panel:** `GradientSection` (`docs/mockups/nodePanelGradient.html`) has the kind, the bar, the stops' key and the selected stop's
  colour (with the colour card) and offset. The other numbers are ordinary rows, so they scrub, key and take expressions; rows that do not count
  are left out. New in the bar: dragging a stop off it or Delete removes it (two stay).
- **Setting a colour** (the colour button, `setShapeLook` with `r`, Python's `set_fill`) makes the paint solid; Swap swaps gradients too.
- **Exports:** `docs/file-formats.md`. A stroke coloured along its length is written as short pieces of one colour, with a warning.

Checked outside curvy with a page of 13 gradients: the SVG in Edge and the PDF in MuPDF and Windows' own PDF renderer look as on the canvas.
Windows bevels the corners of the gradient stroke in the PDF; MuPDF draws them sharp.

### PN-12 Editing gradients on the canvas

- **The Gradient tool (G)**: click a shape to show its gradient's axis (start and end handles; for radial, the centre, the radius handle and
  the aspect handle); drag on a shape to draw a new axis (a solid fill becomes v1's starting gradient: its colour fading to white); stops on
  the axis line as markers, draggable, Alt-drag to copy one, drag off to delete, double-click one for its colour; Shift keeps 45 degrees.
- The fill and stroke card (`fillStrokeCard.html`) gets the gradient bar and the paint kinds; the object ring's Fill and Stroke cards too.
- Scrubs (`scrubs.json5`) for gradients: angle, the selected stop's offset, aspect.
- Several selected shapes: one gradient across them (user space) or each its own (box fractions), a choice on the card.
- Gradient swatches: a gradient can be saved as a swatch and applied; tied shapes follow it (AN-23's ties).

**As built (2027-01-01).**

- **The tool** (`GradientTool`, `docs/tool-index.md`) does what is asked above, on the fill or the stroke (an option). Two details: the stops sit
  13 pixels beside the axis line, so that the first and the last do not cover the end handles, and a press on the line adds a stop. Dragging
  the centre of a radial gradient moves all of it.
- **The card** has the kinds (Solid, Linear, Radial), Reverse, Save as a swatch, the gradient bar and, with several shapes, "One gradient across
  all shapes". The picker below edits the chosen stop. The ring's Fill and Stroke slots open the same card. Kinds are offered only with a shape
  selected: the next shape's fill stays one colour.
- **One gradient across several shapes** is in user space, each its own in box fractions. The switch converts the gradients there are at once, as
  one undo step; the shape selected last leads.
- **Scrubs:** G angle (while there is no axis of its own), A aspect (radial), U the chosen stop's offset, between its neighbours. A gradient shows
  these in place of the colour's hue and brightness, which it does not use.
- **Gradient swatches** hold kind, stops, spread and blend, not the axis: each shape keeps its own. A linked one ties the whole Fill or Stroke node;
  changing its colour, kind, stops, spread or blend by hand unties it, its axis, angle and aspect do not, and keys untie it as they do a colour. A
  linked swatch cannot change from a gradient to a colour or back. A gradient swatch cannot be used on one stop or in the Node panel's colour card.
  Python: `Swatch.gradient`, `Fill.use_swatch`.

### PN-13 Gradients in imports

- SVG: `linearGradient` and `radialGradient` (objectBoundingBox and userSpaceOnUse, `gradientTransform`, `spreadMethod`, `href`
  inheritance of stops and attributes, `stop-opacity`, `fx`/`fy` focal points as near as Blend2D's radial allows, the tally for what is
  left); the "average colour" fallback goes.
- PDF: axial and radial shadings (types 2 and 3, with their functions sampled into stops, `Extend` as pad), in patterns and with `sh`,
  as gradients. Function-based shadings (type 1) and mesh shadings (types 4 to 7) until PN-15 and PN-16 are built: drawn into a picture and
  tallied; PN-15 and PN-16 then import them as function paints and meshes (decision 4).
- Round trips: an SVG and a PDF with gradients come back with the same look (pixel comparison within a few levels).

**As built (2027-01-01).**

- The details are in `docs/file-formats.md`, "Gradients in imports". Importers fill `PathLook::fillGradient` / `strokeGradient`.
- `Gradient` has a focus (`focusX`, `focusY`; Node panel, Python, both exports), `through(matrix)` (any transform of a user-space axis as axis,
  aspect and skew, exact), `inBox`, `offsetAt` and `setCircles`. A gradient swatch does not carry the focus.
- PDF shadings are read by `pdf::ShadingReader` (`pdfshading.h`), functions by `pdf::ColorReader::evaluate`, now with the calculator's type 4, so spot
  colours with such a tint are right instead of gray.
- Two faults of the vendored Blend2D are fixed in `3rdparty/newui/3rdparty/blend2d`, both visible since PN-11: a turned or skewed radial was up to a
  pixel off (`pipedefs.cpp`; the float fork had this fix), and two stops within one step of the colour table gave it wrong entries, at the end
  black everywhere past it (`interpolation_avx2.cpp`; fixed in the fork too).
- Round trips: no pixel away from an edge is more than 2 levels off. The stroke coloured along itself is left out for PDF: its corners are
  round caps there, which the importer does not read.
- Left: soft masks of anything but one gradient (dropped with a warning, as before).

### PN-07 Point gradients

- The points kind (v1's `GradientPoint`: place as box fractions, radius, colour), drawn into a cached picture of the primitive's box (8-bit
  or float); points keyable (place, radius, colour).
- The Gradient tool on a point gradient: points shown as dots with their radius; drag to move, Alt-click to add, drag off to delete, the
  colour on double-click; v1's starting gradient (the colour at the top left fading to white at the bottom right).
- Exports (decision 3): SVG and PDF get the drawn picture, clipped to the shape (it looks right everywhere); PNG and EXR through the
  renderer.

**As built (2027-01-01).**

- **The model:** a point is a stop with a place (`GradientStop::x`, `y`, `radius`), so keys, swatch ties, undo, swatches and Python work on points as
  on stops. Its text is `offset r g b a x y radius`. Switching between the kinds loses nothing: a stop without a place has one by its offset, from
  a quarter into the box to three quarters with a reach of 0.45, which is v1's starting gradient; the offset stays for a linear one.
- **The colour** at a place is the mean of the points' colours, each weighing exp(-2 d²) with d its distance in units of its radius; the radius is
  in parts of the box's longer side. Past all points the nearest one's colour goes on. Linear light and intensity as for the other kinds.
- **Drawing** (`src/document/gradientpoints.cpp`): a picture of the box, with room for a stroke, filled as a pattern. It has only as many pixels as
  the smallest reach needs, stretched smoothly; the last ones drawn are kept (64 MB).
- **The tool:** dots with a ring at their reach; the chosen one's ring has a handle. A point goes when it is dragged more than 32 pixels off the
  box, two stay. Alt-click on the shape adds one in the colour that is there, Alt-drag on a point copies it. A plain drag draws no axis.
- **The card and the Node panel:** the bar shows the points as fields side by side, to choose and delete; the Node panel's second field is the
  reach. Reverse swaps the colours between the places. "One gradient across all shapes" is not offered: points go by each shape's box. The scrub U
  is the chosen point's reach. The colour button and the swatch tiles show the points' colours from left to right, not their places.
- **Exports:** SVG as a `<pattern>` of one tile, which works on strokes and text too, with the mean colour for programs without patterns; PDF as a
  picture cut to a fill's path, and as a tiling pattern on a stroke. Two pixels to the point, at most 2048 a side, with a warning. Checked in Edge and
  MuPDF. curvy's own import brings an upright rectangle's back as a picture; others come in uncut (PDF) or in the mean colour (SVG), with a warning.

### PN-14 Conic gradients, gradients along strokes, gradients on text

- **Conic** (sweep) gradients: centre and start angle; SVG export as a picture (SVG has none), PDF as a function-based shading or a picture.
- **Along the stroke** for every stroke paint, with pen pressure and brushes later (the brushes plan uses it).
- **Text:** a gradient across the whole text (its box) or per glyph, an option on the text's fill; the text animator (TX-17) can key
  stops' colours per glyph.
- Animated gradients in renders: stops, axis and colours interpolated per frame (in the same colour space as the blend).

**As built (2027-01-01).**

- **Conic:** a kind of its own (`paint` 4). Its axis starts at the centre and ends where the turn starts, so angle, box and user axes, skew, keys,
  scrubs, swatches and Python work as for the others; the colours go round once, clockwise. Spread, aspect and focus do not count and are hidden.
- **The tool:** a ring through the axis's end with the stops outside it, kept a little off the place where the turn closes, so that the first and last
  do not cover each other. The centre moves it all, the end turns it. The card has a fifth button, the Node panel's list a fifth entry.
- **Exports:** PDF as a mesh of 360 triangles round the centre (shading type 4), not a function: some viewers sample functions on a coarse grid,
  which shows at the centre and the closing edge. It stays vectors, also on strokes and text. SVG as a picture, with a warning. Checked in Edge (SVG)
  and MuPDF (PDF). curvy's import draws the mesh into a picture until PN-16.
- **Along the stroke** was built with PN-11; it works with linear, radial and conic, whose kind does not matter there. Points have no order along
  a path and keep their places. Pen pressure and brushes are left to the brushes plan: a brushed stroke is a filled outline.
- **Text:** `perLetter` on the Fill and Stroke nodes ("Whole text", "Each letter"), shown in the Node panel for texts; SVG writes such a text as
  outlines. The text animator's colour is mixed into every stop of each letter's own copy of the gradient, by how much of the range the letter gets; it has one
  colour, not one for each stop.
- **Animated:** keyed stops now go from key to key in the blend's colour space (they always went through sRGB); the axis and the other numbers
  were keyed already. Linear-light gradients with keyed stops therefore look different between their keys than before.

### PN-15 Function paints (wrangle) and PDF functions

- **The function paint:** a paint kind whose colour comes from a wrangle program run at each pixel of the primitive's box: inputs `x`,
  `y` (0 to 1 over the box, or in the object's space, an option), `a`, `b`, `c`, `d` and `time`; outputs the colour (`Cd` and alpha).
  Run over a grid of points at the target's resolution (the wrangle JIT, about a millisecond a million points), drawn as a picture, cached
  by the program, its parameters, the time and the size; 8-bit and float. Edited in the Node panel (the wrangle editor), keyable through
  a, b, c, d.
- **PDF functions to wrangle (import):** type 2 (exponential) and type 3 (stitching) as formulas with `?:`; type 4 (the PostScript
  calculator: a stack language without loops) by running through the program once with each stack slot held as an expression, so what is
  left on the stack is the wrangle (its `sin`, `cos` and `atan` in degrees, `round` and `truncate` by the idioms of jitnodes'
  `docs/wrangle.md`); type 0 (sampled) as a ramp (1-D) or a small table lookup (2-D, the one new thing). PDF function-based shadings (type
  1) import as function paints, with their `Domain` and `Matrix`.
- **Wrangle to PDF functions (export):** a function paint's program translated into a type 4 calculator function, so the PDF viewer
  computes it (sharp at any zoom): maths, comparisons and `?:` map across (`sin` and `cos` in degrees, `atan2` as PostScript's two-argument
  `atan`, `pow`, `fract` and the rest rewritten from what exists). A program that cannot be translated (it reads attributes, uses a
  function PDF has not) goes as a picture.
- **The warning on the node:** whenever the program changes, the translation is tried; when it fails, the node shows a badge in the graph
  and a line in the Node panel naming the reason and the line ("Exports to PDF as a picture: line 3 reads the attribute Cd").
- **Checking the translations:** a plain interpreter of PDF functions (all four types) as the test oracle; translated wrangle and the
  interpreter agree at sample points for every function in the test PDFs and a set of generated ones; wrangle to type 4 and back gives
  the same colours.
- SVG export: a picture (SVG has no function paints), listed by the export check (PN-17). Python: `Fill.function` (the program, a, b, c,
  d).

**As built (2027-01-01).**

- **The paint:** `paint` 5 ("Function") on the Fill and Stroke nodes; the program is the parameter `function`, its a, b, c, d are `functionA` to
  `functionD` (`b` is the fill's blue), which are keyed like any number. `FunctionPaint` (`document/functionpaint.h`) compiles a program once. `x`, `y`
  are fractions of the box, or the object's units with the axis "the object's space". `Cd.x`, `Cd.y`, `Cd.z` and `alpha` start as the node's plain colour.
  Any other name it reads is a number attribute of the shape, 0 where there is none. Ramps and parameters declared between bars work, with their defaults.
- **Drawing:** four places a pixel, 45 ms for a million pixels (four million places); kept until the program, numbers, attributes, time or size change.
  A shape much larger than the window is drawn only where it shows, so it stays sharp zoomed in. A program that does not compile paints the plain colour.
- **PDF export:** `pdf::Calculator` translates the compiled program's expression graph, not its text, into a type 4 function for a shading of type 1; an
  alpha that changes is a soft mask made the same way. Everything wrangle has can be said, so, **other than planned, attributes do not make it a picture**:
  they are one number for each shape and are written as numbers. Two things do: a comparison used inside sums or functions (`min(x < 0.5, y)`), and
  a program over 100 KB or deeper than PDF's stack (a ramp is about 8 KB).
- **The warning:** a triangle on the node in the graph and a line under the code in the Node panel, naming the line; also for a program that cannot run.
- **PDF import:** `pdf::WrangleBuilder` holds what a function works out as expressions and prints them as wrangle. Types 0 (one input, or two up to 12288
  samples), 2, 3 and 4; gray, RGB, CMYK and tint colour spaces; `Domain`, `Matrix`, `Background`; also as a soft mask on a colour or on another function
  shading. Operators on bits, `if`s that leave stacks of different heights, samples of three inputs and Lab stay pictures, with the warning as before.
- **Checked** with `ColorReader`'s own interpreter at sample points, both ways and back again. It did not cut results to a function's `Range` except in type 4;
  it does now.
- **Viewers:** MuPDF works a function shading out on a 32 x 32 grid and blends between, so fine patterns look soft there and only there.
- **Not offered:** the Gradient tool and the colour card's buttons (a program has no axis and no stops); along the stroke. The card shows no kind for it.

### PN-16, PN-18, PN-19 Mesh gradients

Status: **rewritten 2027-01-02 on indexed geometry** (DG-59 to DG-61, `indexed-primitives-plan.md`); **proposed, not decided**: decisions 9 to 14 in
section 6. It was one step; it is three now, each useful by itself.

**The model** (all three steps)

- **A mesh is geometry**, not a list in a parameter: one indexed primitive of `triangles`, `coons` or `tensor` cells (PDF's types 4 and 5, 6, 7) whose
  corners are shared points. Colours are the point attributes `Cd.x`, `Cd.y`, `Cd.z` and `alpha`, which wrangle, `colorRamp`, noise and the Python node
  already write. Only a patch's four corners count; its handles' colours are not read. Where neighbours have different colours on one edge, they
  do not share its points.
- **Two uses:**
  - **A paint:** the Fill and Stroke nodes get a second, optional input, the mesh, and the paint kind "Mesh". The mesh is clipped to the fill or the
    stroke.
  - **An object:** a shape whose own geometry has a mesh draws it. With `Cd` it has its own colours, without it the fill's; with neither it stays an
    outline, as since DG-61.
- **Where a paint's mesh is:** in the units of the shape's points before its transforms. The Fill node takes it through the transforms between the
  shape's source and itself, as it does a gradient's box, so the mesh moves, turns and scales with the shape.
- **How it reaches the painter:** the Fill node adds the mesh to the geometry it hands on, as a primitive marked as a paint (`paint.mesh`, a string column),
  and `fill.paint` names it. Everything after the node (group transforms, copies, symbols) then moves the mesh with the shape without knowing it. What
  reads shapes leaves marked primitives out: `ShapeGeometry`, `PathPoints`, the snapper, dimensions, the exporters' mesh warning.
  The cost: a node behind the fill that refuses meshes (`offset`, `resample`) fails there, with its message. Looks go last, so that takes wiring by hand.

#### PN-16 The paint: drawing, the node, the panel

- **`MeshPainter`** (`document/`, beside the point gradient's drawing) draws any mesh into a picture, 8-bit or float, which the painter clips with the shape's coverage:
  - Patches are cut into triangles, finer where they are large on the screen or curve. Cells that share an edge cut it at the same places, or cracks show.
  - Triangles are filled without antialiasing by one rule for shared edges, so each pixel belongs to one of them: no seams, and no double cover with alpha.
    The mesh's outer edge is softened by clipping to its outline.
  - Colours blend in sRGB or linear light by the node's `blend`; `intensity` scales them. Where a patch folds over itself, PDF's order decides what is on top.
  - Kept until the points, colours, size or blend change. Zoomed in, only what shows is drawn, as for function paints.
  - `ShadingReader::drawn` uses it from then on, so there is one mesh rasterizer.
- **The `meshGrid` node** (jitnodes): `rows` by `columns` Coons patches over the box of its input, with shared points. Each corner's colour is a parameter list
  like the stops. Choosing "Mesh" on a fill puts one in the shape object, wired from the shape's source to the fill, 3 by 3 patches, in the colours the fill
  had at those places (a gradient keeps its look, roughly).
- **The Node panel:** "Mesh" in the paint list, rows and columns. The colour card shows the kind. Without a wired mesh the fill paints its plain colour and says why.
- **The canvas** outlines only meshes that are not drawn; `meshHint` says so only for those.
- **The export check** gets the kind "mesh gradient": until PN-19 a picture in PDF as well as in SVG.
- **Python:** `Fill.set_mesh(rows, columns)`, `Fill.mesh` (the node that makes it, for `doc.connect` and parameters), `Fill.kind == "mesh"`. No `Mesh` class: a
  mesh is the geometry that `geo.add_indexed_primitive` makes. Snapshot, `py-curvy-module.md` and a sample script.
- **Tests:** a patch with straight edges against the formula, pixel by pixel; no seams (a mesh in one colour is that colour, also with alpha); 8-bit and
  float agree; a shared corner moved moves all its patches; the mesh follows transforms, groups and symbols; a marked mesh changes no bounds, picks or snaps;
  undo; save and load; a time for a million pixels (function paints take 45 ms), and the old timings for shapes without meshes.

#### PN-18 Editing and animating

- **The Gradient tool (G)** on a shape with a mesh paint shows its corners in their colours, its edges, and the handles of the chosen corners. Corners and handles are
  dragged, several at once; Shift keeps to 45 degrees; a double-click asks for the colour; the colour card changes the chosen corners. Direct Select
  stays with the shape's own points. For a mesh that is an object, both tools work.
- **Handles:** a corner inside the grid has up to four. Dragging one turns the one opposite on the same grid line, as at a smooth point; Alt breaks them.
- **The moves go into an edit node** behind `meshGrid`, made at the first drag as for live shapes. So they are poses, keyed with auto-key, and shown in the timeline
  like any point edit (PI-27).
- **Colours are in the poses too:** jitnodes' `EditNode` keeps, for a point, an optional change of colour and alpha beside its move. One key then holds the
  whole look of the mesh. Files without them load and save as before.
- **Rows and columns** change freely before the first point edit. Afterwards the edits would land on other points, so the panel asks, and drops them.
- **Python:** `Object.edit_points` takes the mesh of a fill, and colours. **Tests:** real tool input on the canvas, poses between keys, undo, and a GUI test.

#### PN-19 Files

- **PDF import:** types 4 to 7 become meshes, as a paint of what they fill, or as an object for the `sh` operator without a clip. Points are shared as the file's
  edge flags and lattice rows say. A soft mask that is the same mesh becomes `alpha`; any other stays as it is today.
  - Meshes with a `Function` have one number at each corner, and the function makes the colours. They are cut finer until blending between corners
    shows the same; one that would need more than the limit stays a picture, tallied as now.
- **PDF export:** the same types back: `triangles` as type 4, `coons` as 6, `tensor` as 7, alpha as a soft mask in gray, as conic gradients do it. Linear light and
  `intensity` are not PDF's: cut finer, with the colours worked out at the new corners.
  - **What "exactly" means** (decision 4): the same cells, shared points and corner colours, to the file's 32 bits a coordinate and 16 a colour. Colours other
    than RGB become RGB, as everywhere in curvy.
- **SVG import:** Inkscape's `meshgradient` (rows of Coons patches, `gradientUnits`, `gradientTransform`). Its bicubic smoothing is read as the plain blend, and tallied.
- **SVG export:** a picture, listed by the export check.
- **Tests:** PDF there and back compares cells and colours for all four types and every edge flag; files of our own against MuPDF's drawing; the files in
  the PDF test set that have meshes; a mesh in Inkscape's own output.

### PN-17 The export check

- Every exporter (SVG, PDF, and any later one) first lists what it will draw as a picture instead of vectors, with why: a mesh or a
  function paint in SVG, a function paint whose program cannot go to PDF, a point or conic gradient in SVG, and any other fallback.
- Shown before the file is written ("3 objects will be pictures in this SVG: Sky (mesh gradient), Sunset (function paint), Halo (conic
  gradient)"): Export anyway, the pictures' resolution, Cancel and jump to an object. Nothing to list: no question.
- Scripts and the CLI get the same list as warnings; `--strict` (and `strict=True` in Python) fails the export instead.
- The importers' tallies and this list use the same wording for the same things.

**As built (2027-01-01).**

- **How it knows:** the export is drawn in full in memory first (`FormatRegistry::prepareExport`); the writers note each thing they draw as a picture
  (`DrawnPictures`, in `IoResult::pictures`), so the list is what the file has, not a guess. Only then are files written (`writeExport`).
- **What is listed today:** point and conic gradients in SVG, point gradients in PDF, and splats in both (one line for the artboard). An object is
  listed once for its fill and once for its stroke; a text, and a symbol with many instances, once. Function paints and meshes (PN-15, PN-16) add their
  kind to `DrawnPictures::Kind`. Strokes coloured along their length stay vectors (short pieces) and are only a warning, as before.
- **The dialog** (`docs/mockups/exportCheck.html`, `exportcheckdialog`) comes after the format's options: the list, the pixels to the inch, Export, Cancel
  and Show on canvas, which exports nothing, selects the chosen row's object and brings it into view. Another resolution draws the export again,
  without a second question, and is remembered for the session.
- **The resolution** is an option of both formats, `pictureResolution` (144 pixels to the inch, 36 to 1200), so the options dialog, the CLI and Python have
  it too; it counts for splats as well. A picture has at most 4096 pixels a side (gradients had 2048).
- **Scripts:** the warnings name the objects (at most ten a line); `curvyCli --strict` and `export_file(strict=True)` write nothing and fail;
  `doc.check_export` gives the list without a file.

### Later: PN-08 perspective paints

With the warp node (ED-08): a paint warped with the shape's perspective, as v1's `PaintWarp`.

## 5. Order

PN-11 → PN-12 → PN-13 → PN-07 → PN-14 → PN-17 → PN-15 → PN-16 → PN-19 → PN-18 (the last two
proposed 2027-01-02). PN-13 can come right after PN-11 if imports matter sooner; PN-17 comes
before PN-15 and PN-16 so their fallbacks are listed from the start.

## 6. Decisions (owner, 2027-01-01: all as recommended, except 4)

1. **Gradients are parameters of the Fill and Stroke nodes** (with gradient swatches for sharing, and per-primitive attributes for nodes
   that set them), rather than a separate Paint node wired into the fill. Recommended: parameters.
2. **The axis in box fractions by default** (follows the shape, as v1), with a user-space option for gradients that span shapes and for
   imports. Recommended: yes.
3. **Point gradients export as a drawn picture** (clipped to the shape) in SVG and PDF, since neither format has them (v1's exports showed
   only the first colour). Recommended: a picture.
4. **PDF mesh and function shadings get full support** (owner, 2027-01-01): function shadings become function paints (wrangle, PN-15),
   mesh shadings become mesh gradients (PN-16 and PN-19), both exported back to PDF exactly where the format allows. (The draft recommended drawing
   them into a picture.)
8. **No PostScript node** (owner, 2027-01-01): PDF's calculator language is only translated to and from wrangle (PN-15); as a language to
   write in it is worse than wrangle, and Python nodes already generate geometry. EPS import, which needs a real PostScript interpreter,
   stays its own later project (EX-04).
5. **Gradient tool on G** (free on the canvas; Ctrl+G stays Group). Recommended: yes.
6. **Stops blend in sRGB by default** (as SVG, PDF and most apps, so exports match), with an option for linear light (smoother, the look of
   paint and light). Recommended: sRGB, with the option.
7. **Stops keyed as one list** (colours and offsets interpolate when the counts agree, a key with another count holds). Recommended: yes.

**Proposed 2027-01-02, for the owner to decide** (mesh gradients, rewritten):

9. **Three steps** instead of one: the paint (PN-16), files (PN-19), editing (PN-18). Recommended: yes, in that order; imported meshes then show what
   editing has to cope with.
10. **The mesh comes in through a second input of the Fill and Stroke nodes**, made by a `meshGrid` node or any node that makes a mesh. This is an exception to
    decision 1: a mesh is geometry, and its points are edited and keyed like other points. Recommended: yes.
11. **The Fill node hands the mesh on inside the shape's geometry**, marked as a paint, so that transforms, groups and symbols move it. The other way is a text in
    the paint table, as gradients have; it would be written and read again at every frame that moves the mesh. Recommended: in the geometry.
12. **G edits a mesh paint, Direct Select the shape's own points.** Recommended: yes; with one tool for both, points on top of each other could not be told apart.
13. **Colours in the edit node's poses** (a change in jitnodes), so that one key holds places and colours. Without it colours are animated only by nodes before
    the fill, such as a wrangle. Recommended: yes.
14. **Changing rows or columns after point edits drops the edits**, after a question. Keeping them means splitting patches, which belongs to the later Mesh
    tool. Recommended: yes, for now.

## 7. Not in this plan

A Mesh tool for drawing mesh lines by hand (PN-18 edits meshes point by point), freeform gradients with lines, a PostScript node and EPS
import (EX-04), gradient annotations on strokes beyond
along-stroke, HDR stops above 1 (waiting for the fork's 32-bit stops; `intensity` lifts a whole gradient until then), dithering of gradients
in 8-bit renders beyond EX-27's output dither, PN-08.

## 8. Tracker

- New: PN-11 linear and radial gradients; PN-12 editing gradients on the canvas; PN-13 gradients in imports; PN-14 conic, along-stroke and
  text gradients; PN-15 function paints and PDF functions; PN-16 mesh gradients; PN-17 the export check. Ids checked with `nextId` on
  2026-12-31 (PN-11 is next).
- PN-16 rewritten 2027-01-02. When decision 9 is made: PN-16 becomes the paint; new rows PN-18 (editing and animating meshes) and PN-19 (meshes in PDF and SVG).
- EX-04 (EPS): notes that it needs its own PostScript interpreter and is a separate project (decision 8).
- GD-06: item "Gradient fills and strokes and their Node panel rows (docs/gradients-plan.md, PN-11 and PN-12)"; Done with PN-12.
- PN-07: notes pointing to this plan's PN-07 step. PN-08: notes that it waits for ED-08.
