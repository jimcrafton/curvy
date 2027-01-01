# Booleans, cutting and masks plan (TC-04: TC-21 to TC-26)

Status: **draft, 2026-12-31: decisions in section 6 wait for the owner.** Written against curvy `v2` at `0e84280`. A working brief for
Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session; each ends with `tools/stepCheck.py`.
Tracker rows TC-21 to TC-26 (section 8); TC-04 ("Booleans, clip and opacity masks") is this plan.

## 1. What there is

- **v1 had most of the geometry** (git history at `84b92ee^`, before the node graph):
  - `include/curvy/pathops.h`, `src/pathops.cpp` (707 lines): shapes as polygons (curves flattened to 0.05 pt), non-zero rule;
    `combineLoops` (union, intersect, subtract, exclude, self-crossing outlines allowed), `splitIntoRegions`, `arrangeCells` (the cells
    several shapes cut the plane into, with which shapes cover each: the Shape builder's data), `cutAlongLine` (the knife),
    `clipLineOutside` (the vector eraser), `strokeToLoops`, and `nearestOnSubPath` / `splitSubPath` (scissors that keep curves).
  - `src/cuttools.cpp` (191 lines): the knife, eraser, scissors and Shape builder tools; their icons and cursors are still in v1's
    `Resources/icons/tool-*.svg` and `Resources/cursors/*.svg`.
  - `src/documentclip.cpp`: a clipping mask was a group flag; the topmost member is the mask (an open path closed as its fill is).
  - No opacity masks; no live booleans (they were commands).
- **The design is mocked:** `docs/mockups/booleans.html` (the owner's): a live Boolean node with ordered operands and modes, the Combine
  ring, entering a boolean (operands as ghosts coloured by mode), Separate and Expand, Divide and Shape builder as destructive commands,
  Clip and Opacity mask nodes (Content inputs and one Mask), blend and opacity composing with masks, the rings. Its "How it works" list
  is part of this plan.
- **v2 today:** paths are jitnodes cubic geometry with `ptype` (pen plan); PI-26 cuts and joins at anchors; fills have `evenOdd`; the
  artwork painter clips only to rectangles (Blend2D has no clip to a path); planes, the camera and effects composite in float (EX-30).
  Blend2D's `BLPath::add_stroked_path` turns a stroke into its outline exactly as it is drawn.

## 2. The model

- **A boolean is a node with ordered operands** (as the mockup): the first is the base, each later input has a mode (add, subtract,
  intersect, exclude), folded in order. Union is all adds; Subtract is the base with the rest subtracting; Reverse makes the top one the
  base. Operands keep their own geometry, transforms and animation; the result recomputes when one changes; hidden operands are skipped.
  The result is an ordinary path with the node's own fill and stroke (copied from the base when made). Booleans of booleans, of text
  (its glyph outlines, so the text stays live) and of symbol instances work, since each gives geometry.
- **Fills only:** an operand counts by its filled area (an open path closed as its fill is); strokes do not take part until they are
  outlined (**Outline stroke**, Blend2D's stroker, so the outline is exactly what is drawn).
- **Geometry engine in two stages** (decision 1): first v1's polygon engine, ported into jitnodes (proven, quick, makes everything else
  work); then a **curve-keeping engine** (TC-26) that splits the original cubics where they cross and keeps them, so an expanded result has
  the anchors an artist expects. Until TC-26, Expand refits the polygon result into curves (fitCurve, with `ptype`).
- **Masks are compositing, not geometry** (decision 2): a **Clip** node (Content inputs, one Mask input) draws its content into a
  picture and keeps it only where the mask's fill covers (coverage, so edges are anti-aliased and strokes, gradients, pictures, text and
  nested nodes clip correctly); an **Opacity mask** node uses the mask's luminosity (white shows, black hides, greys fade; Invert). Both work
  through planes, the camera, effects and both renderers. Exports: SVG `clipPath` and `mask`, PDF clipping paths and luminosity soft masks.
  Expand (Clip only) can bake it into geometry with the boolean engine when wanted.
- **Divide, the Shape builder and the knife are live nodes too** (decision 7), where v1 and the mockup made them destructive commands;
  section 2a says how. The eraser and scissors stay commands (they act on a drag, not on inputs).

### 2a. What the node graph adds (owner, 2026-12-31: "keep the node architecture in mind")

Illustrator's booleans and masks are menu commands on selected objects. In curvy they are nodes, so:

- **An operand can be anything that makes geometry:** a generator, a path, text, a symbol instance, a copy-to-points array, a noise or
  wrangle-deformed shape, another boolean. One input may carry **many primitives** (a grid of a hundred circles from one copy node); each
  primitive is an operand of its own, in input order.
- **Modes can come from attributes:** a primitive attribute `boolMode` (add, subtract, intersect, exclude) overrides its input's mode, so
  an attribute or wrangle node upstream can decide per shape (every third circle subtracts; a noise threshold picks). The mode of an
  input is a parameter, so it can be keyed or driven by an expression (a shape that switches from adding to cutting over time).
- **Results carry where they came from:** each piece of a result's outline has an attribute `source` (which operand it came from) and
  each region `members` (which operands cover it). Downstream nodes can then stroke only the cut edges, colour regions by how many shapes
  overlap them, or feed the pieces on.
- **Divide is a node** (`divide`): its output is the cells of its inputs, one primitive per cell, with `members`. A downstream colour
  or attribute node can colour a live Venn diagram, and the cells follow when the inputs move.
- **The Shape builder is a node** (`shapeBuild`): it stores which cells were merged or deleted **by their membership** (the cell covered by
  A and B, not "cell 7"), so the result stays right when the shapes move or are edited; the Shape builder tool edits that list. A cell
  whose membership no longer exists drops out with a note.
- **The knife is a node** (`knife`): a cut path as an input (drawn with the knife tool, or any curve), the pieces as primitives. A keyed
  or animated cut path gives a wipe or a split that opens over time.
- **A mask can be a picture** (TC-25, later part): the Opacity mask's Mask input takes an image wire (from the image chain: a blurred
  render, a gradient image, a photo) as well as geometry, for soft masks that geometry cannot make.
- **Everything bakes:** Expand on any of these nodes (Boolean, Divide, Shape builder, knife, Clip) gives plain paths and forgets the
  inputs, as Make path and Convert to outlines do.
- **Speed:** results are cached per node by its inputs' revisions and parameters, so an unchanged boolean deep in a chain costs nothing,
  and a hundred-operand boolean from one copy node is folded in one pass (an n-way union, not a hundred two-way ones).

## 3. Rules

- Every geometry function is plain (no view, no document) and unit-tested, as v1's were.
- Non-zero fill rule throughout (the even-odd fill of a shape is turned into non-zero loops on the way in).
- A boolean's result is cached by its operands' revisions; a frame where no operand changed costs nothing.
- One undo step per command; editing an operand inside a boolean is an ordinary edit.
- UI classes are views; no Win32 in curvy (checkNoWin32).

## 4. Steps

### TC-21 The geometry engine, Outline stroke, compound paths

- Port v1's `pathops` into jitnodes geo (loops from cubic geometry by flattening, the operations, loops back to geometry), with the v1
  algorithms as they were; unit tests for each (v1 had none in the tree): union, intersect, subtract, exclude of overlapping, touching,
  nested and disjoint shapes, a self-crossing outline, holes, coincident edges, a shared vertex; `arrangeCells` on three and six shapes;
  the knife and eraser; scissors.
- **Outline stroke** (command, the object ring, Python): a stroked shape becomes a filled shape of its stroke's outline
  (`add_stroked_path` with the stroke's width, caps, joins, miter, dashes if any), plus its fill as a second shape if it had one.
- **Compound paths:** Make compound (several shapes become one path with several subpaths, the first's appearance), Release; the fill
  rule (non-zero / even-odd) in the Node panel.
- Speed: a boolean of two 1,000-anchor paths and of 50 shapes, timed.

### TC-22 The live Boolean node

- jitnodes `boolean` node: ordered operands with modes, Reverse, hidden operands skipped, cached by revisions; each primitive of an
  input an operand; `boolMode` attributes; keyable modes; `source` and `members` attributes on the result; an n-way fold (section 2a).
- **Combine ring** (two or more shapes selected, Space): Union, Subtract, Intersect, Exclude (live), Divide and Shape builder (TC-23),
  Clip and Opacity mask (TC-24, TC-25). The commands in the Object menu.
- **Entering** a boolean (double-click, E in the ring): operands as outlined ghosts coloured by mode (blue add, red subtract, green
  intersect, purple exclude); move, rotate and edit one with any tool, the result follows; the operand ring (Add, Subtract, Intersect,
  Exclude, Hide, Duplicate, Delete, Exit). Thin ghost outlines also when the boolean is selected.
- **Separate** (operands back as separate shapes with their own appearance), **Expand** (the result as a plain path; refit into curves
  with `ptype` until TC-26).
- Text and instances as operands; animated operands recompute per frame.
- Python `doc.boolean(items, op=)`, `Boolean` (operands, modes, reverse, separate(), expand()); exports draw the result.

### TC-23 Divide, Shape builder and knife as nodes; eraser and scissors

- **`divide` node** and command (Divide in the Combine ring): the inputs' cells (`arrangeCells`), one primitive per cell with `members`;
  each cell's appearance from the top-most input covering it, as v1; live.
- **`shapeBuild` node** and the **Shape builder tool** (decision 4 for its key): over a selection (or an existing shapeBuild node) the
  tool highlights cells as the pointer passes; drag across cells to merge them, Alt-drag to delete them; the node stores merged and
  deleted cells by their membership (section 2a) and stays live; a cell whose membership is gone drops out with a note.
- **`knife` node** and the **knife tool**: a drag through shapes makes a knife node with the drag as its cut path (an ordinary path
  that Direct Select can edit and animation can key); the pieces as primitives, each keeping its shape's appearance. A curve already in
  the document can be the cut path (drag it onto the node's input, or the ring's "Cut with").
- **Vector eraser** and **scissors** stay commands: the eraser erases lines and fills along a stroke of a set width (v1's
  `clipLineOutside` and booleans); scissors cut a path anywhere, keeping curves (v1's `splitSubPath`), alongside PI-26's cut at anchors.
- v1's icons and cursors brought back; Expand on each node; one undo step each; Python for each node and command.

### TC-24 Clip masks

- jitnodes / curvy `clip` node: Content inputs and one Mask input; the painter draws the content into a picture the size of the mask's
  bounds (at the target's resolution, in the renderer's pixel format, 8-bit or float) and keeps it where the mask's fill covers it
  (destination-in with the mask's coverage). First check which composition operators Blend2D's float backend and the 8-bit pipeline give for
  this (the fork's `design-proposal-fill-mask.md`), and say in the As built.
- **Make clipping mask** (Ctrl+7, the Combine ring's Clip): the topmost selected shape is the mask, as v1; Release (Ctrl+Alt+7).
  Entering shows the unclipped content faded and the mask outlined in orange.
- Planes, the camera, depth and effects: a clip is drawn in its plane like any object; symbol instances and text can be content or mask.
- Exports: SVG `clipPath`, PDF clipping path (`W n`); PNG and EXR through the renderer. Import: SVG `clipPath` and PDF clipping paths
  become Clip nodes instead of being applied or dropped (say what the importers do today first).
- Expand: the clipped geometry baked with the boolean engine (shapes only; pictures and text stay clipped).

### TC-25 Opacity masks

- `opacityMask` node: the mask's luminosity (from its fill, gradient, picture or anything it draws) times its alpha scales the
  content's alpha; Invert; Clip to the mask's bounds (option).
- The Combine ring's Opacity mask; entering as for clips; a white-to-black gradient on the mask for a fade (gradients when they exist;
  until then a grey fill or a picture).
- Exports: SVG `mask` (luminance), PDF soft mask (`/S /Luminosity`). Import: SVG `mask` and PDF soft masks on groups as Opacity mask nodes.
- **A picture as the mask** (section 2a): the Mask input also takes an image wire from the image chain (a blurred render of a shape, a
  photo); exported as an embedded image mask (SVG `mask` with an `<image>`, PDF image soft mask).
- Blend modes and opacity compose with masks (the mask first), as the mockup says.

### TC-26 The curve-keeping engine

- A second engine with the same operations and results as TC-21's, on curves: the cubics are split where they cross (curve-curve
  intersections by subdivision to a tolerance), each piece classified by the winding at its middle, kept or dropped by the operation, and
  stitched; coincident and tangent pieces handled. Untouched curves keep their anchors and handles; new anchors only where outlines cross.
- The polygon engine stays as the test oracle: random shapes through both engines give the same area and the same inside/outside at
  sampled points (within the flattening tolerance), in a fuzz test of thousands of cases.
- Boolean, Divide, Shape builder, knife and Expand switch to it; Expand no longer refits. Speed against TC-21's numbers.

## 5. Order

TC-21 → TC-22 → TC-23 → TC-24 → TC-25 → TC-26. TC-24 and TC-25 can come before TC-22 (they need only the painter); TC-26 can come any time
after TC-22.

## 6. Decisions (for the owner)

1. **The engine in two stages:** v1's polygon engine first (TC-21), the curve-keeping engine last (TC-26), with the polygon one kept as its
   test oracle. The other choices: the curve-keeping engine from the start (better results, but booleans and everything that needs them
   wait longer), or polygons only (expanded results made of straight pieces, poor for the Pen and Direct Select). Recommended: two stages.
2. **Clip and opacity masks are drawn by compositing** (no geometry computed; strokes, gradients, pictures and text clip exactly), with
   Expand to bake a clip when wanted. Recommended: compositing.
3. **Fills only in booleans;** strokes take part after Outline stroke. Recommended: yes.
4. **Keys:** Shape builder Shift+M (Illustrator's; B is Freehand); the knife, eraser and scissors in the toolbox and a ring without
   single-letter keys of their own (most letters are taken); clipping mask Ctrl+7, release Ctrl+Alt+7. Recommended: yes.
5. **Text and symbol instances are live operands** of booleans and masks (they stay editable). Recommended: yes.
6. **Make clipping mask uses the topmost selected shape as the mask**, as v1 and Illustrator. Recommended: yes.
7. **Divide, the Shape builder and the knife as live nodes** (section 2a: cells by membership, the cut as a path input), rather than
   destructive commands as in v1 and the mockup. Live costs more work in TC-23 but keeps them editable and animatable; Expand still
   bakes. Recommended: live nodes.
8. **Modes from attributes and multi-primitive operands** (section 2a). Recommended: yes, in TC-22.

## 7. Not in this plan

Offset path, knockout groups and isolation, gradient mask handles on the canvas (with gradients), trim / merge / crop pathfinder variants
(reachable with operand modes), booleans on open paths as lines (cutting lines by shapes
is the eraser's job), 3D or perspective booleans.

## 8. Tracker

- New: TC-21 the geometry engine, Outline stroke, compound paths; TC-22 the live Boolean node; TC-23 Divide, Shape builder, knife,
  eraser, scissors; TC-24 clip masks; TC-25 opacity masks; TC-26 the curve-keeping engine. Ids checked with `nextId` on 2026-12-31
  (TC-21 is next).
- TC-04: item "Booleans, clip and opacity masks (docs/booleans-plan.md, TC-21 to TC-26)"; Done when TC-26 is.
