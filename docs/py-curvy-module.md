# The `curvy` Python module (developer notes)

How scripts reach the document, and what to change when the C++ side grows. Background: `docs/py-binding-plan.md` (the generator and
jitnodes bindings) and `docs/py_scripting_plan.md` (the whole feature). User-facing behaviour of the console panel is in `PyConsolePanel`.

## Pieces

| File | Role |
|---|---|
| `src/scripting/scriptmodule.cpp`, `include/curvy/scripting/scriptmodule.h` | The `curvy` module: `registerCurvyModule`, the host setters, the main-thread poster and the guards (`callOnMain`, `guarded`, `guardClass`), the file hook and progress. Hand-written pybind11. |
| `src/scripting/scriptmoduleinternal.h` (private), `scriptmoduleinternal.cpp` | What the module's files share, in `curvy::scripting::detail`: `DocumentGuard`, `HistoryChange`, `ScriptDocument`, `ScriptAssets`, `ScriptObject`, `ScriptSelection`, `ScriptStroke`; the conversions (`refOf`, `wrapNode` / `wrapObject` / `wrapAny`, `keyTuples`, `colorOf` ...); the bind functions' declarations. |
| `src/scripting/script<area>.cpp` | One bind function each: `scriptswatches` (`Swatch`, `Palette`, `SnapOptions`, `Dimension`, `Guide`, trace items), `scriptselection`, `scriptobject`, `scriptcommands`, `scriptrings`, `scriptscrubs`, `scriptactivity`, `scriptformats`, `scripttimeline`, `scriptinput`. `curvy.Document` is made in `scriptdocument.cpp` (core: page, files, layers, nodes, assets; then ruler, palettes, undo), which calls the files that add its methods by area, in this order: `scriptdocumentitems` (items, clipboard, groups, transforms, arrange, graph edits), `scriptdocumentshapes` (selection, points, shape transforms, looks, scrubs, finding shapes, dimensions, pivots), `scriptdocumenttrace` (artwork, guides, trace layer, snapping, perspective), `scriptdocumentanimation` (frame range, keys, animation layers, output node, expressions and references, swatch ties, key editing), `scriptdocumentmetadata` (`doc.meta`). `scriptartboards` (`Artboard` and the document's artboards) is called by `registerCurvyModule` after those. Each takes the class with `documentClass(module)`. |
| `tools/dumpPythonApi.py`, `tests/test_scriptapi.cpp`, `tests/data/curvyPythonApi.txt` | The whole module as sorted text (submodules, classes, functions, properties, docstrings with the overload signatures) against a checked-in snapshot. A change to the Python API updates the snapshot on purpose, in the same commit: run `curvyTests` with `CURVY_UPDATE_PYTHON_API=1` and read the snapshot's diff. |
| `src/scripting/scriptconsole.cpp`, `include/curvy/scripting/scriptconsole.h` | `ScriptConsole`: starts the interpreter, owns the one scope console input runs in, runs code with `doc` and `network` bound. |
| `src/ui/scripting/pyconsolepanel.cpp`, `include/curvy/ui/scripting/pyconsolepanel.h` | The right-dock panel that feeds `ScriptConsole::run`. |
| `src/ui/scripting/scripteditorpanel.cpp`, `include/curvy/ui/scripting/scripteditorpanel.h` | The script editor panel (open, save, run through the console, scratch file, title); the editor itself is a `CodeEditorView`. |
| `src/ui/scripting/codeeditorview.cpp`, `include/curvy/ui/scripting/codeeditorview.h` | `CodeEditorView`: the reusable code editor (text, line numbers, folds, editing keys, find and replace, problem line, highlight and syntax-check timers). Also meant for the wrangle code section of the Node panel. |
| `src/ui/scripting/codelanguage.cpp`, `include/curvy/ui/scripting/codelanguage.h` | `CodeLanguage`: what an editor asks of a language (style sheet, style ranges, new-line indent, folds). The base is plain text; `PythonLanguage` (in `pythonhighlight.h`) overrides all four. |
| `include/curvy/base/syntaxproblem.h` | `SyntaxProblem` (line, column, message), shared by `ScriptConsole::checkSyntax` and the editor view. |
| `src/ui/scripting/pythonhighlight.cpp`, `include/curvy/ui/scripting/pythonhighlight.h`, `3rdparty/lex` | Python colours and folds for the editor (see "The `lex` library"). |
| `cmake/python.cmake` | Builds jitnodes' `jitnodesPython`, links pybind11 and the bundled Python (`3rdparty/python`), copies the DLLs. |
| `3rdparty/jitnodes/python/` | The `jitnodes` module (graph handles, Geometry, NumPy views) and `PythonRuntime`. |

The module is **hand-written, not generated**. `SketchDocument` takes `NodeRef`, `newui::Color` and palette types and must be reached through
a lifetime guard, which scriptgen does not produce. The price is that nothing updates it for you: see "Adding a feature".

## How a script sees the document

`ScriptConsole::run(code, document, selection)` sets `doc` to `makeScriptDocument(*document, ..., selection)`, `network` to
`jitnodes::python::wrapNetwork(document->network())` and `selection` to `doc.selection` before every run (all `None` when there is no
document). Names the script defines persist between runs because
there is one scope for the process.

`doc` is a `curvy.Document`; layers and groups come back as `curvy.Object`; graph nodes come back as `jitnodes` `Node` handles.

### Lifetime guard

Python objects can outlive the document (`kept = doc`, then File > New). Raw pointers would then dangle, so:

- `DocumentGuard` holds a `ScriptDocumentRef` (`include/curvy/scripting/scriptmodule.h`): a pointer plus a listener on the document's `onFreeing()`.
  The document tells it as it starts being freed (`free()`) or destroyed, and the pointer is cleared; a holder that goes first removes its
  listener. `get()` then throws `std::runtime_error("the document is closed")`. Pybind11 turns that into a Python `RuntimeError`.
  `ScriptTransaction` holds one too, so ending a run whose document has gone does nothing. This is the one guard kept on purpose: scripts
  are user code and may keep objects after the document is gone.
- `ScriptDocument` and `ScriptObject` both hold a `shared_ptr<DocumentGuard>` and call `get()` on **every** member call, never caching the
  reference.
- A `ScriptObject` also checks `hasNode(ref)` (`node()`): undo or `move_to` can remove or replace the node, and a stale object
  raises "the object no longer exists".
- `new_blank` and `open` replace the whole document, and node ids then start again, so `hasNode` alone would let an object from before
  silently point at an unrelated new one. `SketchDocument::replaceCount()` (bumped in `install()`, which New and every load go through) is
  noted by each `ScriptObject` when it is made; `ScriptObject::document()` and `liveRef()` (used by `refOf`, so also by `doc.remove_node(old)`)
  raise "the object no longer exists" when it differs. `repr` shows `Object(<gone>)`. Not checked for plain `jitnodes` node handles.
- Node handles are `jitnodes` handles (id + network token + generation); they go stale on their own, with `StaleHandleError`.

Every new wrapper type that reaches into the document must hold a `DocumentGuard` and use it the same way.

### Naming nodes: `NodeRef` and handles

The C++ document names a node by `NodeRef{scope, id}`: `scope` is an interned number for the network the node lives in (0 is the root graph;
each layer/group subnet has its own). Python names a node by a `PyNode` (a pointer to a network plus an id), or by a `curvy.Object`.

- `refOf(document, value)` accepts either. For a `ScriptObject` it returns the stored `NodeRef`. For a `PyNode` it asks
  `GraphDocument::scopeOfNetwork(handle.network().raw())` for the scope and builds `NodeRef(scope, id)`. That looks at the known scopes first,
  then walks the subnets and interns a scope for one not seen yet (a network reached with `child_network()`); no match means the node is not
  in this document and it throws `invalid_argument`. That is why a node from another document is refused.
- `wrapNode(document, ref)` goes the other way: a borrowed `NetworkRef` to `networkOf(ref.scope)` plus the id.
- `scopeFor(document, parent)` turns the `parent=` argument of `add_node` into a scope (`scopeOfSubnet`); `None` is the root.
- `Object.network` wraps the object's inner network, so a script can read what is inside a layer with the `jitnodes` API.
  Edits made on a `jitnodes` network directly are **not** undo steps; use `doc` for changes.

## Undo

Each mutating `Document` or `Object` method calls one `SketchDocument` / `GraphDocument` operation, and each of those is one undo step (the
document already says so in its header comments). The wrapper adds no undo logic of its own. `doc.undo()`, `redo()`, `can_undo()` and
`can_redo()` go to the document's `UndoStack`; `doc.undo_description` is the name of the step Ctrl+Z would undo (empty when none).

### One script, one undo step

`ScriptTransaction` (declared in `scriptmodule.h`, owned by `ScriptConsole::Impl`) makes every `run` that has a document a single step:

1. `run` calls `begin(document)`, which notes `UndoStack::depth()`.
2. The script's edits push their own steps as usual.
3. After the script (finished, failed or cancelled) `run` calls `end()`, which calls `UndoStack::mergeSince(mark, "Script")`. The steps
   pushed in between become one composite step (undo runs the parts last to first, redo first to last). A single step is only renamed; no
   steps leaves the stack alone. `end()` is safe when the document closed meanwhile.

`mergeSince` and `depth` were added to newui's `UndoStack` (`3rdparty/newui`; carry to `D:\code\newui`).

`doc.undo()`, `doc.redo()` and `doc.new_blank()` move or clear the history, so a depth noted earlier would be wrong afterwards. Each wraps
itself in `HistoryChange`: it ends the transaction (what the script did so far becomes one step), runs the call, and begins a new
transaction. So `add B, add C, undo, add D` undoes the B+C step and leaves D as the script's step. Any new wrapper method that clears or
rewinds the history needs the same `HistoryChange` line.

Setters that the C++ side documents as not undoable stay that way (`ppi`, `unit`, `angle_unit`, `new_blank`); they are not part of the step.
`set_page_size` and `page_color` are graph edits like any other: they write the active artboard's node.

**Artboards (EX-20, 2026-12-22, `scriptartboards.cpp`).** `doc.artboards` is the list of `curvy.Artboard` in page order, `doc.active_artboard`
(get and set, not undoable) the one `page_width`, `page_height`, `page_color` and `set_page_size` mean. `doc.add_artboard(x, y, width,
height, name='')`, `doc.remove_artboard(a)` (`RuntimeError` for the last one) and `doc.reorder_artboards([...])` (`ValueError` unless every
artboard is named once). An `Artboard` has `name` (the label; `ValueError` for a blank one), `rect` (x, y, width, height), `background`,
`bleed`, `id` and `node` (key its parameters to animate it). Since EX-22 also `artwork` (the items whose middle is on it), `move(dx, dy,
with_artwork=True)`, `duplicate(dx, dy, with_artwork=True)` (returns the copy), `fit_to_art()` and `turn()`; a refused one raises
`RuntimeError` and changes nothing. `with_artwork` does not follow the editor's "Artwork moves with its artboard" switch. It holds the document guard and its `NodeRef` like `Object`, and raises
"the artboard no longer exists" once it is deleted or the document was replaced; two are equal when they are the same node. To render
one that is not active, set `doc.render_source` to it.

**Cameras (EX-25, 2026-12-23, `scriptcameras.cpp`).** `doc.cameras` is the list of `curvy.Camera` (a new document has none),
`doc.active_camera` (get and set, not undoable; `None` without cameras), `doc.add_camera(artboard=None, name='')` (frames the artboard, the
active one by default, exactly) and `doc.remove_camera(c)`. A `Camera` has `name`, `artboard`, `center` (points from the artboard's top
left), `zoom` (1 fits the whole artboard), `rotation` (degrees), `outside` (`'background'`, `'pasteboard'` or `'transparent'`),
`set_framing(center=None, zoom=None, rotation=None)` (one undo step), `frame` (the four document points at the picture's corners),
`output_size`, `id` and `node` (key its `x`, `y`, `zoom`, `rotation`, `distance`, `focal`, the `haze*` parameters, `focus`, `aperture`, `blades`, `bladeRotation` and `blurLevel`, or `motionBlur`, `shutter`, `samples` and `phase`). EX-26: `distance` (points to the
artboard's plane) and `focal_length`, both 1000 and at least 1 (`ValueError`); `Object.depth` is how far a layer or group lies behind the
artboard, in points, counted from the object it is in. EX-30: `haze` (bool), `haze_colour` (an `(r, g, b, a)` tuple, the alpha always 1),
`haze_density` (per point), `haze_start` (points from the camera; both at least 0, else `ValueError`) and `haze_fill` (bool), each set one
undo step; `Object.brightness` is in stops, kept within -10 to 10, and a camera adds up those of nested objects. EX-31: `focus` (points from the camera to what is
sharp), `aperture` (points; 0 has everything sharp), `blades` (0 or 3 to 12), `blade_rotation` (degrees) and `blur_level` (percent), each set
one undo step; `ValueError` for a value out of range. EX-33: `motion_blur` (bool), `shutter` (degrees, 0 to 360), `samples` (2 to 64) and
`phase` (-0.5 to 0.5 of the time the shutter is open), set in the same way; only renders and the Preview motion blur button show it. A `Camera`'s lifetime rule is the Artboard's. `doc.render_source` is what the
document's render node draws to disk: a `Camera`, an `Artboard`, or `None` for Auto. `ScriptArtboard` is in `scriptmoduleinternal.h`
because both files use it.

`doc.proxy_renderer` (bool; `SketchDocument::rendererIsProxy` / `setRendererProxy`) swaps the render node between the full Render node and
the outline-only Proxy Renderer as one undo step, and raises `RuntimeError` when the document has no render node.

### Sub-transactions: `with doc.transaction(name):`

An all-or-nothing block inside a script (`ScriptBlock`, bound as `curvy.Transaction`). `__enter__` notes `UndoStack::depth()`. Leaving
normally calls `mergeSince(mark, name)` (the block's edits become one step, which the run's own step then contains). Leaving with an
exception calls `UndoStack::rollbackTo(mark)`: the steps since the mark are undone and dropped (no redo entries remain) and the exception
carries on, so the script can catch it and continue with the document as it was before the block. `curvy.Cancelled` counts as an
exception, so a cancel inside a block takes that block back (edits made before it stay, per the run rule). A `doc.undo()`, `redo()` or
`new_blank()` inside a block moves the history under its mark; the block then merges or rolls back nothing rather than something wrong
(`mergeSince` and `rollbackTo` ignore a mark at or beyond the current depth). Not undone by a rollback: the non-undoable setters above.
`rollbackTo` was added to newui's `UndoStack` (carry to `D:\code\newui`).

## Node types: `curvy.node_types()`, `curvy.node_description(type)`

GD-14 (docs/add-nodes-plan.md). `node_types()` lists every type `doc.add_node` takes, read from jitnodes' `NodeRegistry` (assets
included): dicts with `type`, `description` (the one-line text registered with the type, `NodeRegistry::description`; an asset's from its
definition) and `asset`. `node_description(type)` is that text alone (`''` when the type has none; `ValueError` for an unknown type). The
Add node browser shows the same text. `node_info(type)` (GD-16) is everything the browser shows about a type, from
`NodeRegistry::info`: a dict with `type`, `description`, `icon` (an icon name under `Resources/icons/nodes`, SVG text, or `''`), `author`,
`version`, `created` and `modified` (`'YYYY-MM-DD'` or `''`), `tags` (a list) and `help`; `ValueError` for an unknown type. The editor's catalogue (`Resources/nodes.json5`: categories, labels, hidden types) is not reachable
from Python yet; its commands are, as `curvy.commands.run("node.add.<type>")`.

`doc.insert_node(node, into, input=0)` (GD-18) puts an existing node into the wire that feeds input `input` of `into`, as a drag onto
that wire does in the graph view (`GraphDocument::insertGraphNode`): the wire's source feeds the node's first input, the node's output
feeds `into`. The node's first input and its output must be free and it must not be an end of the wire (`refuseInsert` says why;
`RuntimeError` with that text). Inside a script it is part of the script's one undo step.

## Shapes, paths and points

There are two kinds of shape, both a chain wired on top of the object's merge and ending in a `curvyFill` and/or `curvyStroke`:

- **Live shapes** (TC-13): a jitnodes generator (`rect`, `ellipse`, `polygon`, `star`, `circle`, `line`; `curvy.shape_types()`), built by
  `SketchDocument::addShape(object, type, params, look, name)` as one undo step "Add Rectangle" and so on. Their values (width, corner
  radius, points ...) stay parameters, editable, keyable and driven by expressions; the outline is a closed cubic path the generator makes (a `line`'s is an open polyline from `x1 y1` to `x2 y2`).
- **Paths**: a **`geometry` node** whose `geometry` parameter holds the points and one primitive (`SketchDocument::addPath`).

| `Object` method | What it makes |
|---|---|
| `add_rect(x, y, w, h, radius=0, fill, stroke, stroke_width, rotation=0, name='')` | `rect` generator: x, y the top-left corner |
| `add_ellipse(cx, cy, rx, ry, fill, stroke, stroke_width, rotation=0, name='')` | `ellipse` generator (four cubic arcs) |
| `add_polygon(cx, cy, radius, sides, rotation=-90, fill, stroke, stroke_width, corner_radius=0, name='')` | `polygon` generator, 3..64 sides |
| `add_star(cx, cy, outer, inner, points=5, rotation=-90, fill, stroke, stroke_width, corner_radius=0, name='')` | `star` generator, 3..64 points |
| `add_text(text, x, y, font='', size=48, fill, stroke, stroke_width, name='', box=None)` | a text (below); returns its `Text` object, not a node |
| `add_shape(type, fill, stroke, stroke_width, name='', **params)` | any generator of `shape_types()` with its parameters by name |
| `add_circle(cx, cy, radius, fill)` | `circle` generator (96 points), fill only |
| `add_line(x1, y1, x2, y2, stroke, stroke_width, name='')` | `line` generator (TC-15): open, its ends `x1 y1 x2 y2`, `count` points (2), stroke only |
| `add_path(points, closed=False, curve=False, fill=None, stroke, stroke_width, name)` | path: the points as given; `curve=True` takes Bezier control points in SVG order (3n+1 open, 3n closed) |

The new arguments (`rotation` on rect and ellipse, `corner_radius`, `name`) come after `stroke_width`, so older positional calls keep
their meaning. `add_polygon` / `add_star` keep their own `rotation` meaning (the first vertex's angle, -90 straight up); the generator's
`rotation` is that plus 90. Each makes the chain inside a shape object of its own (DG-37) and returns the chain's last node (stroke,
else fill, else the source node); `doc.item_of(node)` gives the shape object, an `Object` whose `is_shape` is True. Fill and stroke are
`(r, g, b, a)` or `None`. A path gets the shape key `keyPrefix + uidText` at creation (the same key a generator's cook gives), so the canvas
can select either kind; `shapeKeyOf` stays correct because the key is made from the node's own uid.

`doc.shape_node(node)` is the node a chain starts with (the generator or the points node; `selection.h`'s `shapeOf`), `doc.path_node(node)`
the points node only (None for a live shape). `doc.points`, `is_closed` and `is_curve` also read a live shape: what its generator makes now
(`SketchDocument::outlinePoints`; the primitive of a fresh cook). Editing points needs a path: `doc.to_path(node)`
(`SketchDocument::convertToPath`, one undo step "Convert to Path") replaces the generator by a `geometry` node holding its current outline,
under the generator's name and wired where it was; the generator's expressions and keys go. A point edit on a live shape raises with a
hint to call it.

Point editing works on the `geometry` node found by `SketchDocument::pathNodeOf` (walks input 0 upstream), so any node of the chain can be
passed. Each is one undo step: `points`, `set_points`, `set_point`, `move_points(dx, dy, indices=None)`, `insert_point`, `remove_point`,
`is_closed`, `set_closed`, `is_curve`, `path_node`. Rules in `setPathPoints` / `setPathClosed`: the same point count moves the points
(any number of subpaths); another count needs exactly one primitive, which keeps its kind and closed flag, and a curve must still fit 3n / 3n+1.
`insert_point` and `remove_point` refuse curves (handles are points: the layout would break); closing a curve drops its last anchor
(which equals the first) and opening it adds it back. A node that is neither a path nor a live shape (a layer) raises.

### Anchors: `Path` (PI-24, 2026-12-28)

`src/scripting/scriptpath.cpp`. A shape object that is a stored path (`storedPathOf`) comes back as a `curvy.Path`, a kind of `Object`; it is
looked up again on every call, so a path that stopped being one raises RuntimeError. `points` is a list of `PathPoint` copies (`x`, `y`, `in_`,
`out`: positions or None; `type`: 'corner', 'smooth', 'symmetric'; `subpath`, `closed`), in the path's own space.
`set_point(i, x=, y=, in_=, out=, type=)` changes one (one handle given: the other follows by the type; both: taken as they are) and
`delete_points([...])` joins what is left. They count anchors, unlike `doc.points` and `doc.set_point`, which count every handle. Both go through
`PathEditSession` / `deletePathPoints`, as Direct Select does.

`append_point(x, y, in_=, out=, type=, subpath=-1)` adds an anchor at the end of an open piece, `insert_point(segment, t=0.5)` one on a segment
without changing the curve; both return its index. `close()` closes every open piece. `curvy.PathPoint(x, y, in_=, out=, type=, subpath=0,
closed=False)` makes an anchor (without a type, the one its handles show), and `Object.add_path(points, closed=)` has a second form that takes
them, `Path.points` included, and returns the new `Path`; the (x, y) form still returns the chain's last node. The second form is bound in
`bindPath`, on the `Object` class, since it needs `PathPoint`. Test: `PenPython.addsPathsFromAnchorsAndEditsThem`.

Point operations (PI-26, `document/pathoperations.h`): `cut(i)` returns the new `Path` (None when the path only opened, or at an end),
`reverse()`, `simplify(tolerance, corner_angle=30)` in the path's own units (returns how many anchors went), `smooth()`, and
`doc.join(path_a, i_a, path_b, i_b)`, which returns `path_a` (ValueError for a point that is not an end). `set_point(type=)` without a handle
converts as the editor does: 'corner' takes the handles off. `Document.join` is bound with the other `Document` methods, since `Document` is
registered after `Path`. Test: `PathOperationsPython.cutJoinReverseSimplifyAndSmooth`.

Point edits (PI-27): `Object.edit_points([i, ...], dx, dy)` moves anchors of any shape object through its edit node, in the shape's own space; with
auto-key on, or when the node has keys, as a pose at the current time. `Object.make_path()` bakes the shape and returns the `Path`.
`doc.poses(node)` lists `(frame, {point: (dx, dy)})` for an edit node or the shape it is in; the frame is None without keys, and the numbers are those of
the geometry's points, handles counted. The keys are those of the parameter `pose`, so `doc.retime_keys`, `delete_keys`, `set_key_interp` and
`ease_keys` work on them; their values are pose numbers and mean nothing else. A `Path`'s own methods work on its own points, under the poses. The
first two are bound in `bindPath`, on the `Object` class. Test: `PointEditsPython.editPointsMakePathAndPoses`.

`doc.point_selection` is what Direct Select has selected: `[(object, [indices]), ...]`; setting it selects those shapes as well, and is not an
undo step. RuntimeError in a run without an editor. Tests: `PathPointsTest.pythonReadsAndEditsThePoints`, `ScriptModule.pointSelection`.

Paths whose pieces share points (`geo.add_indexed_primitive` in a Python node, then `make_path`): `Path.points` has an anchor for each piece on such a
point, and `set_point`, `edit_points` and `delete_points` change all of them when given one; `delete_points` counts the point once. `point_selection`
selects them all. Sample: `Resources/samples/scripts/pythonNodeNetwork.py`.

## Object transforms

A layer's or group's transform is the object node's own parameters (jitnodes' subnet object transform, DG-36), so the whole object, shapes and subgroups, moves with it.
`Object.node` is that node as a jitnodes node handle (in the graph around the object), for keys and expressions on the transform
(`doc.keys(layer.node, 'tx')`, `layer.node.set_keyframes(...)`); `Object.network` is the graph inside it.
`SketchDocument::objectTransform` / `setObjectTransform` read and write its parameters (`tx ty rot sx sy skew px py`;
degrees; pivot in the object's own space; an unknown name throws before anything changes) as one undo step, through `setGraphFloats`. The
Transform panel's Object tab edits the same node. Python, on `Object`: `transform` (a dict copy), `set_transform(**params)`, and the relative
helpers `translate(dx, dy)` (adds to tx, ty), `rotate(degrees, px=None, py=None)` (adds to rot; px, py set the pivot) and `scale(sx, sy=None)`
(multiplies sx, sy), plus `reset_transform()`. The helpers act on the parameters, not on a composed matrix: rotating and then scaling is the
node's own order (pivot, translate, rotate, skew, scale), and moving the pivot of an already transformed object moves the result.

### Single shapes

A shape's own transform is a `transform` node named `localXform` wired right after its generator (before the fill and stroke, so stroke
width is not scaled), the same node the Transform panel's Local tab edits. `SketchDocument::localTransformOf`, `addLocalTransform`,
`shapeTransform` and `setShapeTransform` find the shape from any node of its chain (through `SelectionModel::find(Role::Shape)` on a
temporary model); a layer or group, or a node that is in no shape, throws. `addLocalTransform` is also what the panel's Add button calls.
`setShapeTransform` creates the node when missing and sets the values in the same undo step; `shapeTransform` only reads (identity values
when there is no node yet, nothing is created). Shapes are `jitnodes` node handles, which cannot take methods, so these are `Document`
calls: `shape_transform(node)`, `set_shape_transform(node, **params)`, `translate_shape`, `rotate_shape`, `scale_shape`,
`reset_shape_transform`, with the same parameter-level meaning as the object helpers. The pivot defaults to the page origin, not the shape's
centre: pass `px`/`py` to `rotate_shape`, or set them with `set_shape_transform`.

## Fills and strokes of existing shapes

A shape's look is the `curvyFill` / `curvyStroke` node in its chain. `SketchDocument::shapeLook(node, LookKind)` reads its parameters (`visible r g b
alpha opacity`, plus `evenOdd` on a fill and `width` on a stroke; nothing when the shape has no such node) and `setShapeLook` sets named ones as
one undo step, making the node first when needed: a fill goes after the shape's local transform (or its generator), a stroke after the fill. An
unknown name throws and changes nothing. The shape is found from any node of its chain, as for transforms.

Python, on `Document`: `fill(node)` and `stroke(node)` give `(r, g, b, a)` or `None` (no node, or hidden), `stroke_width(node)` gives the width or
`None`, `set_fill(node, color, opacity=None, even_odd=None, intensity=None)` and `set_stroke(node, color, width=None, opacity=None, intensity=None)`. `color=None` **hides** the
look (`visible = 0`) rather than deleting the node, so a later colour needs no new node and keeps its width; a colour makes it visible again. To
change only the opacity or width, pass the current colour (`doc.set_fill(s, doc.fill(s), opacity=0.5)`). Not exposed: cap, join and miter, which
the stroke node stores but the canvas does not draw yet (it reads only `stroke.width`); expose them when the renderer honours them.
`fill_intensity(node)` and `stroke_intensity(node)` give the light in stops (EX-34; `None` without the node): `intensity` is limited to -10..10,
ValueError when it is not finite. It is the parameter `intensity` of the fill or stroke node, so the node's handle reads, sets and keys it too
(`node.intensity = 2`, `node.set_keyframes('intensity', keys)`).

Gradients (PN-11, `scriptgradients.cpp`): `fill_of(node)` and `stroke_of(node)` give a `curvy.Fill` / `curvy.Stroke`, handles on the shape
(guarded, in `guardClass`). `gradient` is a `curvy.Gradient` or `None` (one colour, hidden or no node); setting one is one undo step
(`SketchDocument::setShapeGradient`) and makes or shows the node, `None` paints it with its colour again. `Gradient(kind, stops, spread='pad',
axis=None, axis_space='box', angle=0, aspect=1, skew=0, along_stroke=False, space='srgb', focus=(0, 0), per_letter=False,
function=None, numbers=(0, 0, 0, 0))` and `GradientStop(offset, color, link=0)` are copies
that touch no document: change one, then set it back. `Gradient('points', stops)` (PN-07) is a point gradient, whose stops are made with
`GradientStop.point(place, color, radius=0.45, link=0)`: `place` is (x, y) in fractions of the shape's box (`None` on a stop without one), `radius` its
reach in parts of the box's longer side. `stops` takes `GradientStop`s or `(offset, (r, g, b, a))` pairs; `color_at(offset)` blends.
`Gradient('conic', stops, angle=0)` (PN-14) goes once round the start of its axis, clockwise from `angle` or the direction of the axis's end.
`Fill.function` / `Stroke.function` (PN-15) is the wrangle program of a function paint or `None`; setting one paints with it, one undo step, ValueError
with the line when it cannot run. `function_note` says why it goes to PDF as a picture ('' when it does not). The same as a value is
`Gradient('function', function='Cd.x = x * a;', numbers=(0.5, 0, 0, 0))`: `numbers` are a, b, c, d, on the node `functionA` to `functionD`, to key there.
`per_letter` gives each letter of a text the whole gradient instead of its part of the text's.
`focus` is where a radial one's colours start, `(along, across)` its axis from the centre in parts of the radius (ValueError at 1 or more).
`node` is the jitnodes node, to key or drive `angle`, `startX` and the others; `key_stops(time=None)` keys the list; `tie_stop(stop, link)` ties a
stop to a linked swatch. `fill(node)` still gives the node's colour, which a gradient does not show, and `set_fill` makes the fill solid.
`Swatch.gradient` (PN-12) is the `Gradient` of a gradient swatch or `None`; setting one keeps its kind, stops, spread and blend, not its axis, and
makes `r`, `g`, `b`, `a` the first stop's. `fill_of(node).use_swatch(swatch)` (`SketchDocument::applyGradientSwatch`) paints with one, tied when it
is linked.

Scrub keys (the Select tool's hold-key scrubbing, `scrubtags.h`): `scrubs(node, part)` lists what the chip offers on a shape's `'outline'` or
`'fill'` (a text's `'glyph'` or `'gap'`, TX-13) as dicts (`key`, `label`, `value` and `text` in shown units, `minimum`, `maximum`, `expression`), and `scrub(node, part, key, value)`
sets one in shown units (percent, degrees, points), kept in its range, as one undo step (`SketchDocument::setScrubValue`). An unknown part or
key, or an expression-driven parameter, raises `ValueError`. Both take `mode='local'` (DG-45, as the Select tool's mode,
`doc.selection.transform_mode`): with `'object'` the move, rotate and scale keys write the object transform the handles write
(`transformObjectOf`) instead of the local one; each dict's `transform` says which (`'object'`, `'local'`, or None for any other parameter).

## Deleting items: `doc.remove_items(items)`

`doc.remove_items(items)` is the canvas's Delete (ED-01, `SketchDocument::removeItems`): `items` are layers, groups (`Object`s) and shapes (any
node of a shape's chain stands for the whole shape; several nodes of one shape count once). One undo step. Locked layers and groups, and what
is inside them, are left. Returns `(removed, skipped)`. Unlike `remove_node`, which deletes exactly the node given (and raises for a layer's
own transform or merge), it never leaves half a shape behind.

## Duplicating items: `doc.duplicate_items(items, dx=0, dy=0)`

`doc.duplicate_items(items, dx, dy)` is Duplicate (ED-02, `SketchDocument::duplicateItems`): items are read as `remove_items` reads them;
each copy goes directly above its original in the same layer or group, moved by `(dx, dy)` through its transform (keys and auto-key as
any edit), named `<name>_copy`, `<name>_copy2`, ... One undo step; locked ones are left. Returns the copies: a shape's generator node, an
`Object` for a layer or group. The canvas's repeat of the last move (Ctrl+D after moving the copies) is the editor's, not the document's,
so scripts pass the offset they want.

## Copy, cut and paste: `doc.copy_items(items)`, `doc.cut_items(items)`, `doc.paste_items(text, parent=None, dx=0, dy=0)`

These are the canvas's clipboard commands without the clipboard (ED-03): scripts get and give the text. `doc.copy_items(items)` returns
the text Copy puts on the clipboard (`SketchDocument::copyItems`: the line `curvy-items 1`, then the items' box and nodes; empty when no
item is given) and changes nothing. `doc.cut_items(items)` copies the items that are not locked and deletes them as one undo step; it
returns `(text, cut, skipped)`. `doc.paste_items(text, parent, dx, dy)` pastes as one undo step: shapes and groups go on top of `parent`
(a layer or group `Object`), layers on top of the layers (`parent` may then be `None`); their box lands where it was copied, moved by
`(dx, dy)`. It returns the items (a shape's generator node, an `Object` for a layer or group), an empty list for text that is not copied
items, and raises `RuntimeError` for damaged text, for shapes or groups without a layer or group to go into, and for a locked `parent`.

## Grouping: `doc.group_items(items)`, `doc.move_items_into(items, parent)`, `Object.ungroup()`

ED-04 (`SketchDocument::groupItems`, `moveItemsInto`, `ungroup`). `doc.group_items(items)` is Ctrl+G: shapes (any node of one) and groups go into a new group in the topmost item's layer or group, where that item was, and it returns the group (`Object`). `doc.move_items_into(items, parent)` moves them into the layer or group `parent`, on top of what it holds; items already there stay; it returns the moved items (an `Object`: a shape object or a group). `Object.ungroup()` replaces the group by its items and returns them (likewise). Each is one undo step and keeps what every item draws on every frame: the change of space goes into the items' transform offsets (into a group whose transform is G the offset becomes G^-1 x offset; out of it G x offset), an animated group rewrites their values. A refusal raises `RuntimeError` with the reason and changes nothing: layers, nothing to group, a locked parent, a parent scaled to nothing, an expression whose target would be gone afterwards (an ungroup of a group that an item reads with `parent.`, or that something reads by its name or by a path), an item that cannot keep its place. Expressions that the move splits are rewritten instead (AN-20): `name.param` / `parent.param` become `ch()` paths, and relative and absolute paths are relinked so they still read the same nodes, in the same undo step (`set_expression` sets them; `worldx("/A/G/circle2")`, `worldy`, `worldrot`, `worldscale` read a node's place on the page through expressions, no new API).

## Moving, scaling and rotating items: `doc.transform_items(items, matrix)`, `doc.move_items(items, dx, dy)`, `doc.scale_items(items, sx, sy, about=None)`, `doc.rotate_items(items, degrees, about=None)`, `doc.items_box(items)`

ED-06 (`SketchDocument::transformItems`). All four go through `transform_items`, which is what the Select tool's drags, handles and nudges do: the matrix `(a, b, c, d, e, f)` is in document space (x' = a x + c y + e, y' = b x + d y + f), and each item (a shape, any node of its chain standing for it; a group or a layer, which is its own transform,
`SketchDocument::transformItemOf`) gets new values on its own transform so that it is drawn through the matrix, through whatever rotated or scaled layers and groups are around it. A shape without a local transform is given one; pivots and offsets stay. Values are written at the current time as any edit is (a keyed value gets a key there, everything does with auto-key on). Each call is one undo step ("Move", "Scale", "Rotate", "Transform"), inside the script's own step; locked items are left. They return `(changed, skipped)`. `move_items` moves by (dx, dy) in document units; `scale_items` and `rotate_items` work about `about` (x, y), by default the centre of the items' box; degrees turn clockwise on the page (y points down). A shape scaled keeps its stroke width, a group or layer scales its strokes (docs/architecture.md, "Strokes and transforms"). `RuntimeError` with the reason when a value that would change is driven by an expression or the matrix scales to nothing; `ValueError` for a matrix that is not six numbers. `doc.items_box(items)` is the box `(x0, y0, x1, y1)` of what the items draw (paths, not strokes), or None.

## What a move would change: `doc.transform_target(node, mode='local')`

DG-38 (`resolveTransformTarget`, docs/architecture.md, "What a change writes to"). Reads only. Returns a dict: `kind` is `'object'`
(`node` is the subnet whose own transform it is: a layer, group, shape object or asset instance), `'local'` (`node` is the shape's last
`transform` node), `'make_local'` (no transform yet: one would go on the wire from `after` to `before`; `before` None means after the
display node) or `'refused'`; `message` says why it was refused, or what is changed instead of what the mode asks for (a layer or group
in `'local'` mode, a node inside an asset instance). `mode` is `'object'` or `'local'` (`ValueError` otherwise).

**Modes (DG-39).** `transform_items`, `move_items`, `scale_items`, `rotate_items`, `key_transforms` and `unkey_transforms` take
`mode='local'` (the default: a shape's local transform, made when it has none) or `mode='object'` (the transform of the shape object, or
of any subnet with an object transform, including a hand-built one, `transformObjectOf`). `doc.selection.transform_mode` reads and sets the
editor's mode (`SelectionModel::transformMode`, what the Select tool, the Transform panel's active page and the dimensions use; `` ` ``
switches it on the canvas). The bindings parse the name with `transformModeFromName` (`transformModeArg` in `scriptmoduleinternal.cpp`).

## Transform offsets: `doc.transform_offset(item)`, `doc.zero_transforms(items, part='all')`, `doc.extract_offsets(items)`, `doc.reset_offsets(items)`

The transform offset (AN-16, `docs/animation-layers-plan.md`) is a static matrix on an item's transform node (a layer or group itself, a
shape's local one), applied after the values. `doc.transform_offset(item)` returns it as `(a, b, c, d, e, f)` (`x' = a x + c y + e`,
for an `Object`, a shape object included, its own offset, where a move into or out of a group puts the change of space;
for a node of a shape's chain, its local transform's),
`y' = b x + d y + f`), the identity when the item has none or no transform node. `doc.zero_transforms(items, part)` zeroes `'all'`,
`'move'`, `'rotate'` or `'scale'` (scale and skew) of each item's values as they are at the current time and keeps it in the offset, so
nothing moves on any frame (`SketchDocument::zeroTransforms`; keyed values are rewritten and checked); another `part` raises
`ValueError`. `doc.extract_offsets(items)` puts the offset back into the values; `doc.reset_offsets(items)` drops it (the item moves).
Each is one undo step (none when nothing changed) and returns `(changed, refused)`: refused is a list of lines, an item's name and why it
was left as it was (a value driven by an expression would have to change, its animation cannot be kept with keys, it is locked).

## Animation layers: `doc.anim_layers`, `doc.add_anim_layer(name, mode)`, `doc.active_anim_layer`, `doc.merge_anim_layer(layer)`

The document's animation layers (AN-18, `docs/architecture.md` "Animation layers"; jitnodes' own `jn.Network` calls are for networks a
script builds). A `layer` argument is an id or a name; `None` or `'Base'` is the base (id 0) where a call takes it (`layerArg`, which
raises `ValueError` for a name or id the table lacks). Modes are jitnodes' names: `'auto'`, `'replace'`, `'add'`, `'subtract'`,
`'multiply'`, `'divide'`, `'min'`, `'max'`, `'screen'`, `'overlay'`.

- `doc.anim_layers`: the table bottom first, each a dict `{id, name, mode, weight, weight_keys [(frame, weight)], muted, solo, locked,
  colour}` (`colour` an int 0xRRGGBB: the one the editor shows the layer in, from a fixed set in order of creation unless changed).
- `add_anim_layer(name='Layer', mode='auto')` returns the id; `add_anim_layer_above(layer, name='Layer')` adds one directly above
  `layer` (`None` for the bottom) and makes it active, as the Anim Layers panel's + does; `remove_anim_layer`, `rename_anim_layer(layer, name)`,
  `move_anim_layer(layer, index)`, `set_anim_layer_mode`, `set_anim_layer_weight` (a key when the weight is keyed or auto-key is on),
  `key_anim_layer_weight`, `set_anim_layer_weight_keys(layer, [(frame, weight)])`, `set_anim_layer_muted / _solo / _locked(layer,
  on=True)`, `set_anim_layer_colour(layer, colour)` (`'#RRGGBB'` or an int; no step when unchanged), `duplicate_anim_layer(layer)`
  (a copy directly above it, "Walk copy", with every parameter's animation on it; returns its id). Each is one undo step (inside a
  script run, part of the run's one step).
- `doc.anim_layer_keys(layer)`: every key on the layer, of every node, as `(node, param, frame, layer)` tuples (what
  `curvy.timeline.select_keys` takes; the Anim Layers ⋯ menu's "Select keys on this layer"); none for the base.
- `doc.active_anim_layer`: the id of the layer keys go into; set it by id or name. `doc.set_key(node, param, value)`, `key_transforms`
  and any write while `doc.auto_key` is on key the active layer; a plain write (`set_param`, `set_transform`, ...) with auto-key off goes
  to it only when the parameter is already animated there, else to the base as if there were no layers. A write the layer cannot take
  raises `RuntimeError` with the reason and changes nothing.
- `doc.merge_anim_layer(layer)` folds it into the layer below (the base for the bottom one) and returns `{into, params, every_frame}`.
  `doc.bake_anim_layer(layer)` merges it down step by step until the base holds it and every layer below it, one undo step; it returns
  `{params, every_frame}` added up over the steps.
- Keys: `doc.keys(node, param, layer=None)` and `doc.key_handles(..., layer=None)` read one layer (the base by default);
  `doc.animated_layers(node, param)` lists the layers that animate it (0 first when the base does); `doc.set_exposure(..., layer=None)`
  writes one layer. Key tuples taken by the key calls may carry the layer as a 4th element, and those returned carry it when it is not
  the base. `curvy.timeline.rows()` rows have `layer`, `layer_colour` (0 on the base) and `muted`; a keyed layer weight adds a
  `'weights'` row ("Layer weights") and a `'weight'` row per such layer (its `layer`), shown only: their keys are not picked.

## Arranging items: `doc.arrange(items, how)`, `doc.reorder_items(order, parent=None)`

`doc.arrange(items, how)` is the Arrange commands (ED-05, `SketchDocument::arrangeItems`): `how` is `'front'`, `'forward'`, `'backward'` or
`'back'` (anything else raises `ValueError`); items are read as `remove_items` reads them and move only within their own layer or group.
One undo step; returns `(moved, skipped)`. `doc.reorder_items(order, parent=None)` puts the items of a layer or group (`parent.items`;
`None`: the layers, `doc.layers`) in the given order, bottom first (`SketchDocument::reorderItems`; any node of a shape stands for it); an order that is not a permutation of
them raises `RuntimeError`. `Object.reorder_groups(order)` and `doc.reorder_layers(order)` (groups or layers only) keep the shapes in their places.

## Files: `doc.path`, `doc.save()`, `doc.open()`

Only the native `.curvy` format is reachable from scripts. Export (SVG, PDF, EPS, PNG) is not yet. The import/export work is merged on main,
and `tmp/` holds that whole tree (the old Sketch app with the file-formats and skel-strokes branches merged), but it is written for the old
Sketch document (`layers()`, `artboards()`, symbols, brush objects). `attic/v1-io` (formerly `src/io` and `include/curvy/io`) is identical to the `tmp/` copy, is not in
`CMakeLists.txt`, and need headers that exist only in `tmp/` (`gzip.h`, `imagedata.h`, `textoutline.h`, `sketchexport.h`, `graphbrush.h`). Offering
export to scripts therefore means porting the exporters to read the v2 graph document (its cooked geometry), then wrapping them as `doc.export_*`.

- `doc.path`: the file the document was opened from or last saved to, or `None`. `doc.is_modified`: changed since then (the script's own edits count).
- `doc.save(path=None)`: writes the file and returns the path. No argument saves to `doc.path` (`RuntimeError` when there is none yet); with a
  path it is Save As and the document belongs to that file afterwards. Not an undo step. A failure raises `RuntimeError("could not save ...: <reason>")`.
  `Document::save` keeps a one-time `<path>.bak` of an existing file, as the app's Save does. The saved view (zoom and pan) is the one from the last
  Save or Open in the window, since a script has no canvas to ask. Like the app's Save it renders the page snapshot first
  (`renderPageSnapshot`, `document/pagesnapshot.h`; 256 px on the longest side, PNG in the file's `meta.snapshot`), so the recent documents show
  a script's file too. A script's save or open does not add the file to the recent documents (a batch run would fill the list).
- `doc.open(path, discard_changes=False)`: replaces the document with a file, as File > Open does, but **refuses while the document is modified**
  unless `discard_changes=True` (the window would ask; a script cannot). A file that cannot be read leaves the document as it was. Everything from
  before is gone (see "Lifetime guard"), and the undo history starts again, so later edits in the same script are one step of the new
  document (`HistoryChange`, like `new_blank`). Damaged objects are left alone (the window cannot prompt in the middle of a script); the status bar says how many.
- Both run on the main thread (every `Document` call does), so a big file freezes the window for its duration, like a `cook()`.
- The window is told through `ScriptConsole::setDocumentFileHook` (`setScriptDocumentFileHook`): after a save `ScriptingController` refreshes the title,
  after an open it calls `showDocument()` (canvas, graph view, panels, saved view) and says "A script opened <file>". `onExecuted` refreshes the
  title as well, because the modified marker is not updated while a script runs.
- Sample: `Resources/samples/scripts/fileRoundTrip.py`. Tests: `ScriptModule.*` (save, Save As, open, refusals, failures, stale objects, the hook) and
  `tests/gui/test_curvy_pyfiles.py`.

The process code page is UTF-8, so Python's `open(path)` with no `encoding` reads and writes UTF-8 text (it was the Windows code page
before TX-07); a script that needs another encoding names it.

## Running a script from the command line

`curvy.exe --run script.py [--exit-after-run] [-- arg ...]` (main.cpp, `ScriptingController::runFile` through
`WorkspaceController::runScriptFile`):

- The script runs once the window is up, through the same path as Run in the editor: in the background, shown in the console panel, with
  the status bar, Cancel, Esc and the time limit. `--open file` loads first (the run waits while the open is busy).
- `args` in the script is the list of what follows a bare `--` (`ScriptConsole::setArguments`; empty for the editor's runs).
- What the script prints goes to stdout as it goes (a 100 ms timer forwards `ScriptConsole::outputSoFar()`, flushed each time, so a long
  job can be watched or piped); the rest and its error (stderr) arrive when it ends (`PyConsolePanel::onFinished`).
- `--exit-after-run` closes the window when the script ends and sets the exit code: 0 ok, 1 the script raised, 2 cancelled or timed out,
  3 the script file cannot be read, 4 Python is not available. Without it the window stays open and the exit code is 0.
- The window is closed by posting `WM_CLOSE`, so teardown happens in the normal order (an earlier version ended the run loop directly and
  crashed in the destructors). `closingAfterRun()` skips the "discard changes?" prompt and the busy refusal, which a batch run could not answer, and
  does not save the window placement, so a batch run never rewrites the user's settings. A script that wants its changes kept must `doc.save()`.
- A UTF-8 byte order mark at the start of the file is dropped.
- Example: `curvy --open in.curvy --run fix.py --exit-after-run -- out.curvy` with `fix.py` doing the edits and `doc.save(args[0])`.
- Tests: `ScriptConsole.argsIsTheListGiven...` (unit) and `tests/gui/test_curvy_cli.py` (6 tests, each starts the exe with no input: output, error,
  `args`, exit codes 0 to 3, open-change-save as a batch job).

## The Scripts menu

The top bar's **Scripts** button (`scriptsButton`, the right-most icon button, shell plan S1) runs a script without opening the editor. It lists, as
`PanelMenuEntry` lines built by `ScriptingController::menuEntries` (data, then the popup through `PanelsController::presentMenu`):

1. The recent scripts (`Settings::recentScripts`, newest first, five kept, saved in the settings file's `scriptEditor` group), each marked
   "(recent)". A script picked from the menu or with Run script... goes first.
2. Your scripts: the `.py` files directly in the `scripts` folder next to the settings file (`ScriptingController::userScriptsFolder`, so a
   `--settings` file brings its own folder), ordered by name without regard to case. An empty or missing folder shows a line that says so.
   (`scriptsMenuEntries`, a free function the unit tests call.)
3. The samples that come with the app (`Resources/samples/scripts` next to the exe), each marked "(sample)".
4. Commands: **Run script...** (`script.run`, a file dialog), **Script editor** and **Console** (`panels.pyeditor`, `panels.pyconsole`, ticked while
   shown; only with Python), **Open scripts folder** (`script.openFolder`, creates the folder if needed and opens it in Explorer).

A picked script runs like Run in the editor (`runMenuScript`: console panel, status bar, Cancel, time limit; refused with the usual message while another
script or a file task is busy). The menu is built each time it opens, so a new file shows at once. `readScript` (shared with `--run`) drops a UTF-8 byte
order mark. Subfolders are not listed. Tests: `ScriptsMenu.*`, `ScriptsMenuWindow.*` (unit); `tests/gui/test_curvy_scriptsmenu.py` and
`test_curvy_topbar.py` (GUI: the popup reports its lines to the automation pipe while it is open).

## Selection

`doc.selection` (also the global `selection`) is a `curvy.Selection` over the editor's `SelectionModel`, so a script reads what the user
picked and a script's pick shows in the canvas, graph view and panels. `ScriptConsole::run(code, document, selection)` takes the model
(null in tests and for a run without an editor: `selection` is then `None`); `PyConsolePanel::setSelection` is wired to
the graph view's `selectionModel()` in `ScriptingController`. `ScriptSelection` holds the `DocumentGuard` and re-checks
`model.document() == &guard.get()` on every call, because the model outlives a closed document. Items come back as `Object` (layer/group)
or `jitnodes` `Node` (`wrapAny`). Members: `transform_mode` (`'local'` or `'object'`, DG-39; settable), `items`, `primary`, `len`, iteration, `in`, `set`, `add`, `remove`, `toggle`, `replace`,
`clear`, `step_up`, `isolation`, `enter_group(group)`, `exit_group()` (the group being edited on the canvas, see `docs/tools.md`),
`isolation_path` (the layer and groups around the isolated group, outermost first, ending with it; `[]` at the top level), `exit_to(level=None)`
(goes up to one of them, None or a layer being the top level, in one step, selecting the group left; the top bar's path does this),
`reveal(node)` (selects a node and isolates the group around it, as the palette does for a shape found by name), and the role queries `object`, `layer`, `fill`, `stroke`, `shape` (the nodes around the primary, or `None`).
`active_layer` reads and sets `SelectionModel::activeLayer` (where new shapes go; `ValueError` for a node that is not a layer).
Changing the selection is not an undo step.

An `Object` (layer, group or shape object; `is_layer`, `is_shape`) also has `visible` (False is the object bypassed: nothing in it is
drawn or picked), `locked` (a click or a marquee on the canvas passes over its shapes) and `items` (everything its merge takes, bottom
first: `Object`s for groups and shape objects, the last node of a hand-built bare chain; `SketchDocument::itemsOf`). `doc.item_of(node)`
is the item any node stands for (`SketchDocument::itemOf`): the shape object of a node of its chain, a layer or group itself, None for a
node that is no item's. A shape object is not a container: `add_*` on it and `parent=` for its groups are refused, but `doc.add_node(type,
name, parent=shape_object)` adds a node beside its chain, as `brushCorners.py` does. Setting `visible` or `locked` is an edit like any other, so within one script run it
joins the run's single undo step.

### Finding shapes

These `Document` methods read `doc.artwork()` (the cooked geometry the canvas draws) and answer with the node that made each shape, the same
node a canvas click selects (`GraphDocument::nodeForShapeKey`, so every shape needs a key; see the key stamping in the selection plan).
They share the C++ queries of the canvas: `ShapeGeometry::hitAt` and `keysInRegion` (`shapegeometry.h`) and `ShapeTable` (`shapetable.h`:
`having`, `keysWith`, `counts`; what the Select panel uses). Units are document units.

- `doc.shape_at(x, y, tolerance=2.0)`: the topmost shape's node under the point (inside its fill or within `tolerance` of its stroke), or `None`.
- `doc.shapes_in_rect(x, y, width, height, inside=True)`: nodes of the shapes wholly inside the rectangle, or touching it with `inside=False`.
- `doc.shapes_where(tag=, fill=, stroke=, width=, type=, layer=)`: nodes of the shapes matching every given criterion. `fill`/`stroke` are
  `'#RRGGBB'` (any case) or `None` for "not drawn"; `width` is a number rounded to half a unit; `tag` is any user tag of the node or the
  layers and groups around it (tags with a `:` are internal and never match); an unknown criterion raises.
- `doc.select_where(combine='replace', **criteria)`: selects the shapes `shapes_where` finds (`'replace'`, `'add'` or `'subtract'`) and
  returns their nodes; raises when the run has no editor selection.

A node that made several shapes is listed once. The tests are `shapesAreFoundByPointRectangleAndProperty` in `tests/test_scriptmodule.cpp`.

## Values and conversions

- Colours are `(r, g, b, a)` tuples in 0..1 (`Rgba` in the source). `Swatch` is the C++ struct bound directly; palettes come back as copies, so
  editing a returned `Swatch` changes nothing in the document: use `replace_swatch`.
- `doc.tie_swatch(node, group, palette, index, clear_animation=False)` (AN-23, `SketchDocument::tieSwatch`) ties the colour row `group`
  ('color' for a fill or stroke node) to a linked swatch: its colour as plain values, never keys, as one undo step. A row with keys or an
  expression on a channel raises `RuntimeError` with the reason unless `clear_animation=True`, which clears that animation in the same step
  (not on a locked layer: that raises too); a plain swatch raises. `doc.set_expression(node, param, text)` drives a parameter by an
  expression as one undo step (`GraphDocument::setGraphExpression`; '' removes it; a parse error raises `RuntimeError` with the parser's
  message); before it a script could only set one on the jitnodes node, which is no undo step. Keys or an expression on a tied row (through
  `set_expression`, `set_key`, `set_param` with `auto_key`, ...) untie it in the same step, as in the editor. Tests:
  `SwatchAnimationTest.pythonUntiesByItsKeyAndExpressionCallsAndTiesOnlyWhenAskedToClear`.
- `doc.reference(node, param, relative_to=None)` (AN-22, `SketchDocument::parameterReference` / `referenceFrom`) is the text Copy reference
  puts on the clipboard: `ch("/A/G/circle2/circle2/radius")`, the path from the root. With `relative_to` (an `Object` or `NodeRef`) it is
  the path from that node instead, as Paste reference writes it; give either to `set_expression`. A node without that number parameter
  raises `ValueError`. Test: `ReferencesTest.pythonGivesAReferenceForSetExpression`.
- `color_mode` maps to `ColorSpace` by name; only `'rgb'` and `'cmyk'` are accepted (the document ignores other spaces).
- `artwork()` returns the cooked `GeometryHandle` as a `jitnodes.Geometry` (read-only) or `None`. This needs the `jitnodes` module imported
  first so the type is registered; `ScriptConsole`'s constructor does that.
- Index and range errors on the C++ side are `std::runtime_error`/`out_of_range` and arrive in Python as `RuntimeError`/`IndexError`.

## Running code (`ScriptConsole::run`)

1. stdout and stderr are swapped for one C++ `OutputSink` (a `curvy._Output` object with a mutex-guarded string) for the duration of the run,
   and restored afterwards. Being C++, the main thread can read what a background script printed so far (`outputSoFar()`) without the GIL.
2. The code is compiled as an expression first; on `SyntaxError` it is compiled as statements. An expression whose value is not `None`
   prints its `repr`, like the interactive interpreter.
3. A Python exception or a C++ exception sets `ok = false` and `error` (the traceback text); `run` never throws for a script error.
4. Output is whatever the script printed, followed by the `repr` line.

Constraints: one `ScriptConsole` per process (CPython cannot be restarted), created and destroyed on the main thread. `run()` runs the script
on the calling thread and blocks it (tests, and the fallback when no poster is set). The application uses `runInBackground()` (next section).
Declaration order in `ScriptConsole::Impl` matters: the scope (Python objects) must be destroyed before the interpreter.

### Background runs (`ScriptConsole::runInBackground`)

The script runs on a worker thread; the window stays alive, so the console panel can show a Cancel button, live output and progress.

- **Main-thread rule.** The document, graph, undo stack and selection belong to the main thread. Every method and property of the `curvy`
  classes that reach the document (`Document`, `Object` and what derives from it, `Artboard`, `Camera`, `Metadata`, `Selection`, `Transaction`) and of the `jitnodes` handle classes (`Network`, `Node`, `History`) is replaced at
  registration (`guardClass` in `scriptmodule.cpp`) by a C++ wrapper that calls `callOnMain`. On the main thread, or with no poster set, it
  calls straight through. On another thread it releases the GIL, posts a task through the poster (`RunLoop::post` in the app; a queue in
  tests) and waits; the task takes the GIL on the main thread, calls the original, and hands the result or the exception object back.
  Wrappers are C++ (`py::cpp_function`), so they add no frames to a traceback. `__init__`, `__new__`, `__del__` and the pickling hooks stay
  as they are.
- **New bindings are covered automatically** as long as they are methods or properties of those classes. A *new class* that touches the
  document, a subclass of `Object` too, must be added to the `guardClass` list in `registerCurvyModule` (and to
  `BackgroundScript.everyHandleOfTheDocumentEditsItOnTheMainThread`); a plain-data class (like `Swatch`) needs nothing.
- **GIL.** The main thread holds it for the interpreter's whole life, so `runInBackground` gives it up (`mainRelease`) until the run is reaped
  and takes it back in the completion task. While a background script runs, the main thread must not touch Python except inside a posted
  call; `checkSyntax()` therefore answers "no problem" while one runs.
- **Calls cost a thread hand-off** (some tenths of a millisecond, more while the UI is busy painting). A script making thousands of tiny
  calls is slower than on the main thread; batching with `doc.transaction()` does not change that.
- **Completion.** The worker posts a task that joins it, ends the undo step (`ScriptTransaction::end`), restores stdout and calls `done`
  on the main thread. A run id guards against a stale completion that arrives after `abort()`.
- **`abort()`** (window closing, the panel's destructor, `~ScriptConsole`) cancels, makes waiting scripts give up with `curvy.Cancelled`
  (`setScriptDispatchAborting`) because nobody will run their calls, joins the worker and drops `done`.
- **While it runs**, `ScriptingController` makes the `DocumentsController` busy (menu commands, open, save and closing are refused, as during a file task), the editor's
  Run button reads "Stop", and the console shows the output so far, `running... 40% message` and a Cancel button.
- **Status bar.** A script still running after 2 seconds gets the line "A script is running for 35 s (40%) - message - Esc cancels",
  refreshed every 5 seconds by run-loop timers (`ScriptingController::startStatus`), and "Script ended after 1 min 5 s" when it ends. A shorter script
  leaves the status bar alone: the line would replace the hint a script's own selection change just set (the `pyshapes` GUI test caught
  that). The percent and message are what `curvy.progress()` last reported.
- **`curvy.progress(fraction, message="")`** reports progress (0..1, negative for unknown); it needs no main-thread call.
- A callback a script gives to jitnodes (a progress function for `cook`) runs on whichever thread jitnodes calls it from, under the GIL.

### Cancel

Triggers (they work the same for both kinds of run):

- `ScriptConsole::cancel()`, callable from any thread (it only sets a flag, and only while a script runs, so a late call cannot hit the next run).
- The Escape key, polled by the watcher thread (`GetAsyncKeyState`, and the foreground window must belong to this process).
  `setCancelOnEscape(false)` turns it off.
- A time limit: `ScriptConsole::setTimeout(seconds)` (zero, the default, is no limit). The same watcher compares the elapsed wall time
  with the limit (read when the run starts) and raises `curvy.Cancelled`. The result has `cancelled = true` and `timedOut = true`, and
  the error says "Script stopped: it ran longer than N seconds". An explicit cancel that came first is reported as a plain cancel.
  The limit is the **Stop scripts after** row of Settings, Script editor (`Settings::scriptTimeout`, off by default, and
  `scriptTimeoutSeconds`, default 60, range 1 to 86400; file keys `scriptEditor.scriptTimeout` and `scriptTimeoutSeconds`).
  `ScriptingController` applies it at start-up and whenever settings are applied, so it takes effect for the next run. It counts time
  waiting for the main thread too, and has Cancel's limits: a long call into C++ or a `time.sleep` is only interrupted when it returns.

How: every `run` starts a watcher thread (25 ms poll). When a cancel is wanted it takes the GIL and calls `PyThreadState_SetAsyncExc(
scriptThread, curvy.Cancelled)`; the script's thread raises it at its next Python instruction, repeated every poll until the run ends.
The script itself runs untraced, at full speed. `run` then returns `cancelled = true`, `ok = false`, `error = "Script cancelled"`.

- `curvy.Cancelled` derives from `BaseException` (like `KeyboardInterrupt`), so a script's `except Exception:` does not swallow it. A bare
  `except:` or `except BaseException:` can.
- It only fires between Python instructions. A long call into C++ (`network.cook()` of a big graph, `render_png`, one huge NumPy operation)
  finishes first; a script that sleeps in C (`time.sleep`) is interrupted only when the sleep returns.
- Edits made before the cancel stay, as one undo step for the whole run (see "One script, one undo step"); `doc.undo()` takes them back.
- The end of `run` stops and joins the watcher with the GIL released (the watcher may be waiting for it) and then withdraws any pending
  async exception, so a cancel that arrives just as the script finishes cannot fire in later Python code.

## Bundled Python

**On a new machine:** `3rdparty/python` is not in git. Copy it from another checkout, or extract the python-build-standalone 3.13 x64
download there and add NumPy (see `py-binding-plan.md`). Configure fails with "Bundled Python is incomplete" while it is missing. A build
folder that was configured without it has the system Python cached, so configure it again with `cmake --fresh --preset <preset>`.

Where the interpreter comes from (`findPythonHome`, `executableDirectory` in `scriptconsole.h`): the `python` folder next to the executable
when it contains `Lib/os.py`, otherwise `CURVY_PYTHON_HOME` (the `3rdparty/python` the build was configured with, baked in by CMake). Nothing
else is consulted: no PATH, registry, `PYTHONHOME` or user site folder, because `PythonRuntime` builds an isolated `PyConfig`. `main.cpp` and
the tests (`tests/pythonconsole.h`) both go through it, so a test run from an installed folder exercises the bundled copy.

**Making a distributable folder:**

```
cmake --build --preset x64-release
cmake --install out/build/x64-release --prefix <folder>
```

The folder holds `curvy.exe`, `Resources/`, the compiler's runtime DLLs (app-local, from `InstallRequiredSystemLibraries`, so no Visual C++
redistributable is needed), `python313.dll` and `python3.dll` next to the exe, and `python/` (about 83 MB in all, from 123 MB). The rules are
`curvyInstallPython()` in `cmake/python.cmake` and the `install` lines in the root `CMakeLists.txt`.

What `python/` leaves out (an embedded interpreter never uses it): `test`/`tests` packages, IDLE, tkinter and Tcl/Tk, `turtledemo`,
`ensurepip`, `venv`, `lib2to3`, `pydoc_data`, pip, `Scripts`, headers, import libraries, `python.exe`, the launchers and the `_test*.pyd`
modules. It keeps the standard library, `DLLs`, NumPy (the geometry views need it) and the stdlib's `__pycache__` (the install folder may be
read-only, so bytecode could not be written back). `sys.executable` points at `python/python.exe`, which is not shipped; nothing here starts a
subprocess with it.

**Checking a bundle:** copy `curvyTests.exe` into the installed folder and run it there. The suite (410 tests when this was written) passes, and
`ScriptConsole.theInterpreterRunsFromTheFolderFindPythonHomeChose` shows `sys.prefix` is the folder `findPythonHome` chose (so the
installed `python/`, not the development copy). `numpyWorksInTheEmbeddedInterpreter` covers the trimmed NumPy.

**Adding a Python package to the bundle:** install it into `3rdparty/python/Lib/site-packages` (`python.exe -m pip install <pkg> --target
...`); the install rule copies it. Watch the size, and check the exclude patterns do not drop a folder it needs (a package directory named
`test`, `tests`, `bin`, `include`, `libs` or `tcl` is excluded wherever it sits).

**Licences:** the install also writes a `licenses/` folder with the licence text of Python, NumPy, pybind11 and every library of
newui and jitnodes that is compiled in, and `third-party-notices.md` (from `docs/third-party-notices.md`), which lists them.
`ThirdPartyNoticesTest` fails when a folder under a `3rdparty` is not in that list.

Not done: an installer/zip step, code signing, and a smaller Python (a custom stripped build).

## Adding a feature

When a `SketchDocument` or graph feature should be scriptable:

1. Add the method or property to the `Document` file of its area (`scriptdocument*.cpp`, see "Pieces") or to `bindObject` in
   `scriptobject.cpp`; a helper more than one file needs goes in `scriptmoduleinternal.h` / `.cpp`. Call `d.get()` (or `o.document()`) inside
   the lambda, never capture a `SketchDocument&`. Then update `tests/data/curvyPythonApi.txt` (`CURVY_UPDATE_PYTHON_API=1`).
2. Convert node arguments with `refOf` and node results with `wrapNode` / `wrapObject`; colours with `colorOf` / `rgbaOf`.
3. Use snake_case names, keyword arguments with defaults where the C++ has them, and a short docstring for anything non-obvious.
4. Add a test to `tests/test_scriptmodule.cpp` (it shares one console through `tests/pythonconsole.h`, because CPython starts once per
   process). Check the undo behaviour and that a closed document or gone object raises.
5. Update this file and the tracker (PY-01).

If a new C++ class needs to appear in Python, give its wrapper a `DocumentGuard` first; do not expose a raw reference.

## Tests

- `tests/test_scriptconsole.cpp`: running code, output capture, errors, document lifetime, foreign-node refusal, cancel (a loop that never ends,
  `except Exception` cannot swallow it, a cancel with nothing running, edits before the cancel stay and undo, a late cancel). The Escape key
  itself is not covered by a unit test.
- `tests/test_scriptmodule.cpp`: page settings, layers and groups, `add_circle` and `artwork`, shape objects (`item_of`, `is_shape`), `transform_target`, nodes inside an object, palettes, gone objects,
  the shape methods, point editing (undo, curve layout rules, errors) and the selection (read, change, `None` without an editor, a document
  that went away).
- `tests/test_pyconsolepanel.cpp` and `tests/gui/test_curvy_pyconsole.py`: the panel (including the "running" line).
- `tests/test_scripteditorpanel.cpp`: the script editor (text round trip, non-ASCII, save and load, BOM and CR handling, colours and folds,
  the modified marker, run-selection, Ctrl+Enter and F5, the scratch file, Run / Open / Save callbacks).
- `tests/test_pythonhighlight.cpp`: the lexer's styles (keywords, strings, prefixes, escapes, triple quotes, numbers, decorators) and the
  folds.
- `tests/test_scriptmodule.cpp` also covers `with doc.transaction():` (rollback on error, one step on success).

## The script editor panel

`ScriptEditorPanel` (`include/curvy/ui/scripting/scripteditorpanel.h`, id `pyeditor`, title "Python Script Editor", right dock, created next to the
console panel by `ScriptingController`): a `newui::TextFoldingControl` in a `ScrollView` above Open, Save and Run buttons. It is built the
way cpp_codetools' `CppEditor` is (`TextFoldingControl` + `HistoryTextModel` for undo, in a `ScrollView`).

- **Run:** it knows no console. Run calls `onRun(code, name)`, and the owner passes it to `PyConsolePanel::runScript`, which echoes
  `>>> run <name>` and shows the output in the console's transcript (the input history is left alone). With text selected the button
  reads "Run Selection" and sends the *whole lines* the selection touches, dedented (so a block from deep inside a script still runs);
  the name then ends in " (selection)". Ctrl+Enter and F5 do the same as the button (`EditorController`, a `TextFoldingController`
  subclass, because a text control would take Enter).
- **Colours and folds:** `include/curvy/ui/scripting/pythonhighlight.h` / `src/ui/scripting/pythonhighlight.cpp` turn the text into styled ranges and folds with
  the `lex` library (see below). They are recomputed 60 ms after typing stops (at once when no run loop runs, as in tests); the control
  moves the old ones along meanwhile. Folds are indentation blocks (a line ending in `:` to the last line of its block); lines inside
  triple-quoted strings or brackets, blank lines and comment-only lines do not end a block. A fold that was closed stays closed when
  the folds are recomputed (matched by where it starts). Malformed tokens (an unterminated string, a bad number) get a squiggle. The
  sheet is chosen by `Settings::darkTheme()` and re-applied on every restyle, so a theme change is followed.
- **Gutter:** line numbers and the fold markers come with `TextFoldingControl`.
- **Editing keys** (`EditorController`, a `TextFoldingController` subclass in `codeeditorview.cpp`, whose Enter indent comes from the `CodeLanguage`; each is one edit, so one undo step):
  Enter keeps the line's indentation, adds four spaces when the code before the caret ends in `:` (a `#` comment, a colon inside a
  string, or an unclosed bracket does not count; `pythonNewLineIndent`, lexer-based) and takes one level off after a line that starts with
  `pass`, `return`, `break`, `continue` or `raise`. Tab inserts spaces up to the next multiple of four (replacing a selection within one
  line) or, with a multi-line selection, indents every selected line (blank lines stay empty). Shift+Tab takes up to four spaces (or one
  tab character) off the caret's line or the selected lines. The tab character that follows the Tab key press is swallowed
  (`handleKeyPress`), or it would be typed as well.
- **Font:** by default ("Automatic", `automaticEditorFont()` in `include/curvy/ui/scripting/editorfonts.h`) the first installed of
  JetBrainsMono-Medium, Hack-Regular, SourceCodePro-Medium, FiraCode-Medium, Fira Mono, Consolas (then newui's default). The system
  default (Cascadia Mono) looked very thin. newui lists every weight as a face of its own named after the font file
  (`JetBrainsMono-Medium`), so a heavier weight is a different entry in the list.
- **Settings page:** Settings > **Script editor** (`pageScriptEditor` in `docs/mockups/settings.html`, converted to
  `Resources/settings.newui`; wired in `settingsdialogsession.h`, `wireScriptEditor()`). It has the **font** (a drop-down of
  `installedMonospaceFonts()`: installed faces whose names look monospace, without italics, plus "Automatic"; a face from a hand-edited
  file that is not in the list is added), the **size** (8-32), the **tab width** (2-8: what Tab inserts, how far Enter indents after a
  colon, how wide a tab character is drawn), and **one colour per syntax style** (`pythonSyntaxStyles()`: keyword, True/False/None,
  string, number, comment, name, function/class, decorator, operator, punctuation) as a `#RRGGBB` field with a colour well. Typing the
  look's own colour, or nothing, removes the override. A **preview** under the colours (a read-only `TextControl` with sample code)
  follows every change. Changes apply live: the workspace's `restyle()` calls `ScriptEditorPanel::applySettings(settings)`, which
  also makes the editor follow the dark/light theme (the style sheet is chosen by `Settings::darkTheme()`). **Reset page** puts the page
  back. Stored in the settings file under `scriptEditor` (`font`, `fontSize`, `tabWidth`, `colors`: only the changed styles). The
  editor's text colour and background can be overridden too (see "Text and background colours" below). Settings.cpp ignores
  out-of-range numbers and malformed colours.
- **Regenerating the dialog:** `settings.newui` is generated from `settings.html` (command in the mockup's header comment). Two
  properties exist only in the `.newui` and must be put back after a regeneration: `cancelControl: true` on `settingsCancel` and
  `defaultControl: true` on `settingsOk`.
- **Title / modified marker:** `Python Script Editor - <file or untitled>`, plus ` *` while modified. Modified is `!HistoryTextModel::
  isClean()`, so undoing back to the saved text clears it. It is evaluated on the model's `onHistoryChanged`, not `onChanged`: `onChanged`
  fires before the edit is recorded and still sees the old clean state.
- **Across sessions:** `setScratchFile(path)` (the workspace passes `scratch.py` next to the settings file; none when there is no
  settings file) writes the text there 800 ms after typing stops while it is modified, and restores it as an untitled, modified script
  when the editor starts empty. The file is deleted when the script is saved or another file is loaded. The panel's destructor flushes a
  pending write. Which file was open is remembered separately (see "Remembered file" below), so unsaved text comes back under that file's name.
- **Files:** Open and Save ask for a path through `onChooseOpen` / `onChooseSave` (the native dialogs, `*.py`). Files are UTF-8; a BOM and
  carriage returns are dropped on load. The text is converted with `curvy::utf8ToUtf16` / `utf16ToUtf8` (`include/curvy/base/utf8.h`); the
  console panel uses them too (it used to widen byte by byte, which garbled non-ASCII).

- **Find:** Ctrl+F (handled in `EditorController`) opens a find bar between the editor and the buttons: a `TextField`, a match count
  label ("2 of 7", "No match", "7 found" when the selection is not on a match), Prev, Next and a close button. A selection within one
  line pre-fills the field. Typing selects the first match at or after the selection start (so the current match stays while the word is
  extended); Enter, F3 or Next go to the next match, Shift+Enter, Shift+F3 or Prev to the previous one, both wrapping; Esc closes the
  bar and gives the focus back to the editor. The search is smart-case: case-insensitive unless the query has a capital letter. The
  match is the editor's selection, so while it is selected Run says "Run Selection" and runs that line. `revealCaret()` scrolls the
  `ScrollView` bar to the match when it is off screen. The field's own keys (Esc, Shift+Enter, F3) come from `FindFieldController`.
  **Marks:** a `TextControl` does not draw its selection while another control has the focus, so with the find field focused the
  match would be invisible. `updateFindStatus()` therefore sets `TextDecoration`s on the editor: a translucent `Background` on every
  match and a `Box` frame on the current one (the match the selection is on). It runs after every query change, step, selection change
  and text edit (`refreshHighlight`), and clears the marks when the bar closes.
- **Replace:** Ctrl+H (or `showReplace()`) adds a second row under the find row: the replacement field, **Replace** and **All**. Replace
  (also Enter in the replacement field) replaces the selection when it is a match of the query, then selects the next match; **All**
  replaces every match, working from the end so offsets stay valid, inside `HistoryTextModel::beginGroup()/endGroup()` so one Ctrl+Z
  undoes all of it. The replacement is literal text (no regular expressions, no case adaptation). Ctrl+F keeps the replace row if it
  is already open; closing the bar hides both.

- **Find switches:** the row under the find field has three toggle buttons, **Aa** (match case), **W** (whole word) and **.\*** (regular
  expression; `pyEditorMatchCase`, `pyEditorWholeWord`, `pyEditorRegex`). One routine, `collectMatches`, finds every match for the
  status count, the marks, Next/Prev, Replace and All, so they cannot disagree. Plain text is smart-case (case-sensitive only with a
  capital letter) unless Aa is on; a regular expression (`std::wregex`, ECMAScript) is case-insensitive unless Aa is on. Whole word
  drops matches whose word-character edges touch another word character (letters, digits, `_`; an edge that is a symbol is not
  checked, so `(id)` still matches inside `f(id)`). Empty regex matches are skipped. A pattern that does not parse gives the status
  "Bad pattern" and no matches. The replacement of a regex may use `$1`.. and `$&` (`match_results::format`, computed per match so
  lookahead context is right); All replaces from the end inside one undo group as before.
- **Syntax check:** `ScriptEditorPanel::onCheckSyntax` (wired to `ScriptConsole::checkSyntax` in `ScriptingController`) is asked for the
  script's first error 400 ms after typing stops (at once without a run loop, and after `setScript`). `checkSyntax` calls Python's
  `compile(code, "<script>", "exec")` and never runs anything; it reads `msg`, `lineno`, `offset`, `end_lineno`, `end_offset` from the
  `SyntaxError` (IndentationError and TabError are subclasses). The panel shows `Line N, col M: message` in a red line under the editor
  (`pyEditorProblem`, `kProblemHeight`; the editor shrinks by that line) and a squiggle from the column to the end of the token (or
  line). The squiggle goes through `applyMarks`, which also carries the find marks, so neither replaces the other. While a script runs
  (UI blocked anyway) `checkSyntax` returns nothing. The lexer's own squiggles (unterminated strings, bad numbers) are separate and
  still there.
- **Remembered file:** `Settings::editorFile` (under `scriptEditor.file`; not reset by the page's Reset, it is state). The panel's
  `onFileChanged` fires after a successful Open or Save and the workspace stores it and saves the settings. At start
  `restoreFile(path)` runs after `setScratchFile`: unsaved text that came back from `scratch.py` becomes the text of that file (title
  shows it, still modified); otherwise an empty editor loads the file if it still exists; a missing file does nothing.
- **Text and background colours:** Settings > Script editor > Editor colours (rows `syntaxHex_text` / `syntaxHex_background`, from the
  mockup like the others; `pythonBaseColors()` lists them next to `pythonSyntaxStyles()`), stored in `editorColors` under the keys
  `text` and `background`. `applySettings` sets the control's text and caret colour and the background of the text control and its
  scroll view; when the background override is cleared the theme's fill is put back (its kind and colour are kept when the override
  first replaces them, because `gfx::Fill` cannot be copied). Gutter colours are still the theme's.

- **Run and syntax errors:** `run()` (button, Ctrl+Enter, F5) asks `onCheckSyntax` about the code it is about to send (the selected whole
  lines, dedented, or the script) and sends nothing when it does not compile: `onMessage` (the hint bar) gets "Not run - line 4, col 7:
  invalid syntax", with "selection" in front for a selection (its line is counted from the selection's first line). So a selection that
  compiles still runs in a script that does not. While the whole script has a problem the button reads "⚠ Run" (U+26A0) instead of
  "Run"; "Run Selection" is unchanged.

Not done: a find history, editing the gutter and selection colours.

## The `lex` library

`3rdparty/lex` is copied from `D:\code\cpp_codetools` (`include/lex`, `src/lex`): the base lexer (`lexer_base`) and the incremental
highlighter (`highlight`), standard library only, built as the static library `lex` in the root `CMakeLists.txt`. The Python lexer
(`python_lexer`) and language (`python_language`) were written here, modelled on the library's CMake lexer, and still have to be
carried back to cpp_codetools. Notes on the lexer: a triple-quoted string, or a string continued with a backslash, is split per line and
carried in `LexState` (so a line can be lexed on its own); `@` first on a line is a `Decorator` (class Preprocessor, shown as
"decorator"); the name after `def` / `class` is styled as `PropertyName` ("definition"). f-strings are plain strings. Tests:
`tests/test_pythonhighlight.cpp`.
- Run `curvyTests.exe` directly after a build and check that the test count includes the new tests (see CLAUDE.md, Build).

## Known limits and next steps

- Scripts run in the background in the app (see "Background runs"). The time limit is opt-in (see Cancel). A long call into C++ made from a script (a cook)
  runs on the main thread and freezes the window for its duration. `run()` (tests, no poster) still blocks, which is why
  `PyConsolePanel::onBeforeRun` exists. The script editor's own "Run Selection" and the console input share the one running slot.
- No stroke cap/join/miter, effects, boolean operations or text yet; `artwork()` gives
  read-only data. Paths are built from the `geometry` node (see "Shapes, paths and points"), so there is no live rectangle or star to
  re-parameterise: the numbers are baked into the points.
- Packaging stops at `cmake --install` (no installer or zip, no signing); see "Bundled Python".

## Wrangle helpers

`curvy.check_wrangle(code)` compiles wrangle code (`checkWrangle` in `wranglecheck.h`, which runs `jitnodes::parseWrangle`) without running it
and returns `None` when it parses, else `(line, column, message)` (1-based, the message without the parser's offset prefix); the Node panel's
Code editor shows the same problem under the text. `curvy.wrangle_functions()` lists `(name, arity)` of the language's functions (26 since AN-21; `wrangleFunctions()` is kept in step with
the parser by `WrangleCheck.theFunctionListMatchesTheParser`). Parameter expressions share the parser, so scripts reach the same functions
by setting an expression on a node (`Object.node`); there is no separate API for them. A script
sets a wrangle's text with the existing `doc.set_string(node, "code", text)` (declared `| name = v(min, max) |` parameters appear as the
node's spare floats), and `Resources/samples/scripts/wrangleNode.py` shows it. Test: `ScriptModule.checkWrangleNamesTheFirstProblemAndListsTheFunctions`.

## Assets: `jitnodes.assets`

The asset API lives in the `jitnodes` module, not in `curvy` (the library is process-global, not per document); `docs/asset-manager-plan.md`
is the design and `3rdparty/jitnodes/docs/python.md` ("Assets") the API. What curvy adds on top is in `registerCurvyModule`:

- `jitnodes.assets.AssetDef` and `_Restricted` go through `guardClass`, and every function of the submodule (`list`, `has`, `get`, `install`,
  `install_directory`, `reload`, `uninstall`, `update_instances`, `create`, `unlock`, `rename_parameter`, `check_scripts`, `restricted`) is wrapped
  with `guarded`, so a script on a worker thread reaches the registry and the library through the main thread. A new function added to
  `pyAssets.cpp` must be added to that list.
- `AssetDef.validate()` / `apply()` / `save()` refuse a definition whose scripts break the rules: the script check is installed as
  `AssetDefinition::setScriptValidator` when the module registers. The same check is `jitnodes.assets.check_scripts(scripts)` and, from C++,
  `jitnodes::python::checkAssetScripts` (`pyAssets.h`), which the Asset Properties dialog calls for the problem line while the user types.
- **`doc.assets`** (`ScriptAssets`, holds the `DocumentGuard`): `update_instances(name=None) -> int` and `unlock(node) -> node` do what the
  Assets panel does: snapshot the graph, call `jitnodes::updateAssetInstances` / `unlockAssetInstance`, then `commitGraphEdit`, so the change is
  an undo step of the document (merged into the script's single step) and the shapes resync. Use these instead of `jitnodes.assets.update_instances`
  / `unlock` for the open document, which act on a bare network and bypass the undo stack. Both honour `EventRestriction`. Test:
  `ScriptModule.docAssetsUpdateAndUnlockAreUndoStepsOfTheDocument`.
- Events are fired by `AssetEvents` (see the plan). An application that runs an event wraps it in `with jitnodes.assets.restricted(node, event)` (or the C++ `EventRestriction`,
  `pyGuard.h`): `onFrameChanged` then cannot change the node, what is inside it or what it reads from, and `onVersionUpdated` cannot change
  anything; a second restriction for the same node and event raises. What the node "reads from" is found by following its wiring upstream;
  a node that only reaches it through a parameter expression (`other.param`) is not seen.
- **Event scripts and parameters.** An event is a script body (statements, no `def`) stored in the asset's `scripts`; the names it gets are listed in
  the plan (`node`, `kwargs`, and for `onVersionUpdated` `old`, `fresh`, `inputs`, `from_version`, `to_version`). `node`, `old` and `fresh` are
  `jitnodes.Node` handles, and a handle has no `parm()` object: it forwards the engine's `Node` methods under snake_case names (the list is
  generated from `node.h`, `3rdparty/jitnodes/docs/python.md`, "How the binding is built"). The ones an event uses for parameters:

  | Call | Meaning |
  |---|---|
  | `get_float(name)`, `base_float(name)` | the value resolved at the last cook, or the stored value ignoring expressions and keyframes; in `onVersionUpdated` nothing has cooked, so `base_float` is the safer read |
  | `set_float(name, v)` | set the stored value (an edit: refused on a restricted node) |
  | `has_float(name)`, `float_names()`, `spare_names()`, `is_spare(name)` | what the node has; a promoted asset parameter is a spare float |
  | `add_spare_float(name, default)`, `remove_spare_float(name)`, `rename_spare_float(from, to)` | change the spare parameters |
  | `get_string(name)`, `set_string(name, v)`, `string_names()` | string parameters |
  | `add_spare_ramp(name, text)`, `remove_spare_ramp(name)`, `rename_spare_ramp(from, to)`, `spare_ramp_names()`, `ramp_text(name)` | a subnet's or asset's own ramps; an inner ramp whose text is `parent.<name>` follows one (`ramp_text` gives the followed curve). `doc.promote_ramp(node, name)` does both as one undo step |
  | `AssetDef.add_param(name, ramp="0 0, 1 1")` | a ramp parameter of an asset definition (`param.ramp`, `param.default_ramp`). A returned parameter stays valid across later `add_param` calls; after `remove_param` of it, using it raises `StaleHandleError` |
  | `set_expression(name, text)`, `expression(name)`, `is_animated(name)` | expression, also keyframes (`set_keyframes`, `clear_animation`) |
  | `float_minimum(name)` / `float_maximum(name)` | `(ok, value)`, the limit a node type declares |

  For a rename that only moves a value, list it in the asset's `renames` instead of writing a script. A script such as
  `fresh.set_float("sizeCm", old.get_float("size") * 2.54)` is what `onVersionUpdated` is for (`tests/test_assetpanel.cpp`,
  `updatingInstancesRunsOnVersionUpdatedWithTheOldAndTheNewInstance`). Reading `old` and writing `fresh` is allowed; every other node, the document and
  `network` are out of reach (see the restriction above).
- Tests: `ScriptModule.anAssetDefinitionIsEditedRegisteredAndInstancedFromPython`, `aDefinitionIsSavedToAFileAndInstalledAgain`,
  `theScriptCheckNamesWhatAnEventMayNotDo`, `aDefinitionWithAScriptThatBreaksTheRulesIsRefused`,
  `whileAnEventRunsTheHandlesRefuseEditsToTheAssetAndWhatItReadsFrom`.

## Python nodes: the trust gate

jitnodes' `python` node (see `3rdparty/jitnodes/docs/python.md`) runs the code in its `code` parameter, and refuses to until the application
allows it. curvy's answer is `PythonNodeTrust` (`include/curvy/scripting/pythonnodetrust.h`), made by `AssetsController::wirePythonNodeTrust` whenever a
script console is set (without a console there is no Python and no policy, so the nodes fail):

- The policy is `jitnodes::python::setPythonNodePolicy`, asking `PythonNodeTrust::allows(code)` on every cook, from any thread. It is allowed by
  the exact text of the code (a hash, kept in `trustedPythonNodes.txt` next to `trustedAssets.txt`), so an edited text asks again. There is no
  folder rule: a node's code lives in the document.
- The first refused text queues `askPending()` on the run loop (the cook that refused is on a worker thread and cannot show a dialog). One
  prompt covers every refused text at that moment ("N Python nodes in this document have code that has not been allowed yet"). Yes: the texts
  are remembered and the canvas and graph view recook (the nodes that failed are still dirty). No: they are declined for the session, are not
  asked about again and are not saved; the status line says they stay disabled.
- This covers every way code arrives (open, paste, an asset's contents, undo, a script that writes the text), because it is the cook that asks.
  `PythonNodeTrust::trust(code)` allows a text without asking; blank code is always allowed (a node that was just made has none).
- **Node panel editor.** The code row of `NodePanel` (the wrangle one, `Resources/nodePanelCode.newui`) also edits a `python` node: the panel holds
  two `CodeEditorView`s in the one host (a view's language is fixed when it is made), `wrangleEditor_` and `pythonEditor_` (`PythonLanguage`), and
  shows the one for the node on show; the class button is hidden for Python. `NodePanel::onCheckPython` is the syntax check
  (`ScriptConsole::checkSyntax`) and `onPythonCodeCommitted` is called with the text before the edit, so the controller trusts what the user typed and
  the cook that follows does not prompt. Commit, Revert and Ctrl+Enter work as for a wrangle. The cook error line is the first line of the
  exception message (`ValueError: boom`; pybind puts the frames after it). Selecting a python node cooks it, as for a wrangle, so its code runs then
  (and an untrusted text asks). When the cook was refused (the message starts with `jitnodes::python::pythonNodeNotAllowedMessage`) an **Allow** button
  (`wrangleAllow`, at the right end of the error line, from `docs/mockups/nodePanelCodeSection.html`) is shown: `NodePanel::allowCode` calls
  `onPythonCodeAllowed` with the node's own code (the controller trusts it, which also undoes a decline) and shows the node again, so the way back from
  "No" does not need an edit or a restart. Tests: `PythonCodeTest` in `tests/test_nodepanel.cpp`.
- A script can call `jitnodes.allow_python_nodes(True)`, which replaces the policy: scripts are code the user ran, so this is not a
  boundary. The window resets the policy when it closes or its console changes.
- **Time limit and Esc.** A python node runs while the canvas draws, on the main thread, so a runaway script would freeze the application. The window sets
  `jitnodes::python::setPythonNodeTimeLimit` from `Settings::pythonNodeSeconds` (default 10, 0 = no limit; Settings > Script editor > "Stop Python nodes after",
  file key `scriptEditor.pythonNodeSeconds`; it is separate from the script time limit above, which is off by default) and
  `setPythonNodeInterruptCheck` to "Esc is down while this application has the focus" (the check the script console uses). A node that was stopped
  stays stopped until its code, a parameter or an input changes (docs in `3rdparty/jitnodes/docs/python.md`). Tests: `PythonNodeTest` (limit,
  `except Exception`, stopped node, cancel, host check) and the default in `tests/test_settings.cpp`.
- Tests: `tests/test_pythonnodetrust.cpp` (the class, and a window refusing and then allowing).

## Object opacity and blend

`Object.opacity` (0..1, clamped) and `Object.blend` (a name from `curvy.blend_modes()`, case-insensitive; an unknown name raises `ValueError`)
read and set the layer's or group's `opacity` and `blend` parameters as one undo step each. They are ordinary float parameters of the
`curvyObject` node (`doc.set_param(layer, "blend", 1)` works too; `blend` is the index into `blendmodes::names()` in `blendmodes.h`).
Test: `ScriptModule.anObjectsOpacityAndBlendAreParametersOfItsNode`.

## Metadata: `doc.meta` (DG-34, 2026-12-20)

`doc.meta` (`Metadata`, `scriptdocumentmetadata.cpp`) wraps `SketchDocument::metadata()` (`document/documentmetadata.h`, docs/io-plan.md MD-1).
- `title`, `description`, `copyright`, `licence` (str) and `authors`, `keywords` (lists of str; the first author is "the author"; empty names
  dropped) are read and set; each set is `setMetadataText` / `setAuthors` / `setKeywords`, one undo step (a script run is one step, as always).
- `custom` (`MetadataFields`) is a mapping of the custom fields in the order added: `custom['hours'] = 2.5` makes a number field, a str a
  text field, `custom.set(name, value, type='date')` a typed one ('text', 'number', 'date', 'color'); `del custom[name]`, `in`, `len`, `keys()`,
  `type_of(name)`. A number reads back as a float, every other type as its stored text (a date `YYYY-MM-DD` or `YYYY-MM-DDTHH:MM:SSZ`, a
  colour `#rrggbb` / `#rrggbbaa` in lower case). A value that is not of its type is `ValueError`; True / False a `TypeError`.
- `location` is None or a dict (latitude, longitude, altitude or None, place); setting a dict or None is one step; out of range is `ValueError`.
- Read only: `created` and `modified` (UTC, set by `doc.save()` and the app's Save, never by an edit; None before the first save),
  `saved_version` and `saved_by` (the format and curvy version of the file last opened or saved; None before).
- Tests: `Metadata.Python*` in `tests/test_metadata.cpp`.

## Object name and label (TC-16, 2026-12-19)

`Object.name` is the node name (an identifier, unique among its siblings, what expressions use; setting it is `renameGraphNode`).
`Object.label` is what the Outline, the graph view and the timeline show: `objectLabel` (the object's `label:` tag, else its name).
Setting it calls `SketchDocument::renameObject`, as the Outline's rename does: the label becomes the text and the name the text made an
identifier (`identifierOf`), unique, with expressions following; one undo step. An empty text raises `ValueError` (the C++
`runtime_error` is turned into one in the setter). Test: `ScriptModule.layersAndGroups` (the label part follows the name
checks).

### Units (2026-11-18)

`doc.unit` ('px', 'pt', 'mm', 'cm', 'in', 'pc', 'm', 'ft', 'dip') and `doc.angle_unit` ('deg', 'rad') are the units the document is worked in
(`SketchDocument::units()`, saved as `document.units`). They change only how the app shows numbers: every number a script reads or writes
stays in points and degrees. `curvy.to_points(value, unit, ppi=72)` and `curvy.from_points(points, unit, ppi=72)` convert (`'px'` uses the
ppi). Plan: `docs/units-dimensions-guides-plan.md`.

### Dimensions (2026-11-18)

`selection.dimensions()` is a list of read-only `curvy.Dimension` objects, the numbers the canvas labels around the selection (`kind`: `'width'`,
`'height'`, `'radius'` for one circle, `'length'` for one other shape; `value` in points; `anchor`, an `(x, y)` pair in points; `editable`).
`doc.set_dimension(kind, value, about_pivot=False)` resizes the selection so that measurement is `value` points, as one undo step: a width scales along the
document's x axis about the left edge of the selection's box, a height along y about the top edge, a radius uniformly about the centre; with
`about_pivot=True` (Alt in the canvas) the pivot of the transform being edited stays where it is instead. A transform that does nothing yet gets
its pivot at the centre of what it holds the first time it is used (a new shape transform, or `set_transform` on a layer or group that gives no
`px`/`py`); a transform that already changes something keeps its pivot. It edits
the transform of each selected object (a shape gets a local transform when it has none), composed with the objects around it, so it is exact
through rotated or scaled groups; a group and a member of it that are both selected are scaled once. It raises when nothing is selected, the kind
is unknown or not editable now (`'length'`), or the value is not above zero.
`selection.pivots()` lists the pivots the canvas marks as `(level, x, y)` tuples in points (`'shape'`: the shape's own transform; `'object'`: its
layer or group). `doc.move_pivot(x, y, level='shape')` moves the first pivot of that level to `(x, y)` without moving anything on screen (the
transform's translation is adjusted to match), as one undo step; it raises when nothing is selected, the level is unknown, the selection has no
pivot of that level, or a coordinate is not finite. `doc.centre_pivot(level='shape')` puts that pivot back at the centre of the box of the
node it was found from (`DimensionEditor::centrePivot`, as the Select tool's double-click on a mark does), one undo step. C++: `DimensionEditor::movePivot` (`beginPivotMove` / `previewPivotMove` / `commit` are the
live drag). C++: `DimensionEditor` (`include/curvy/document/dimensions.h`; `begin` /
`preview` / `commit` / `cancel` are the live session the canvas scrub uses, `apply` is the three in a row). Tests:
`ScriptModule.selectionDimensionsAreReadAndSetInOneUndoStep`, `tests/test_dimensions.cpp`.

### Guides (2026-11-18)

`doc.guides` is a list of `curvy.Guide` copies (`vertical`, `position` in points from the page's top left, read-only; `curvy.Guide(vertical, position)`
builds one). `doc.add_guide(vertical, position)` (returns the index), `doc.move_guide(i, position)`, `doc.remove_guide(i)` and `doc.clear_guides()`
(False when empty) are one undo step each and raise on a bad index or a non-finite position. `doc.guides_locked = True` makes move, remove and
clear raise (adding stays allowed); `doc.guides_visible` shows them (False in a new document, and `add_guide` does not turn it on). Lock and visibility are view choices: not undoable, not a modification.
`doc.frame_range` and `doc.work_range` are `(first, last)` frame pairs, both ends included, and `doc.fps` is the frame rate. Setting
`frame_range` or `fps` is one undo step; changing `fps` keeps keys at their times, so their frame numbers change. `work_range` is the run
playback repeats: `None` when there is none (set `None` to clear it), clipped to `frame_range`, and not undoable. Bad values raise. On the C++
side: `SketchDocument::frameRange()` and friends (`include/curvy/base/framerange.h`).

**Keys (2026-11-29).** `doc.key_transforms(nodes)` keys `tx ty rot sx sy skew` of each layer's or group's transform, or of each shape's local
transform (made in the same step when the shape has none; any node of the shape's chain stands for it), at the current time; other nodes and
expression-driven parameters are skipped, and it returns how many transforms gained a key. `doc.unkey_transforms(nodes)` removes those keys at
the current time (the last key leaves the value as a plain number) and returns how many transforms lost one. `doc.auto_key` (not saved, not
undoable) makes an edit of a float parameter that is not keyed a key at the current time; `set_transform` on a keyed parameter writes a key
whatever it is, and on a parameter an expression drives it replaces the expression with the number. C++: `SketchDocument::keyTransforms` / `unkeyTransforms`, `GraphDocument::keyGraphParams` / `removeGraphKeys` / `setAutoKey`.
Test: `ScriptModule.keysTransformsAndSwitchesAutoKey`.

**Render output (2026-11-29).** `doc.output_node` is the `imageOut` node wired from the render node (a jitnodes node handle), or `None`.
`doc.ensure_output_node(path)` returns it, or makes one in one undo step (`path` with `$F4` for the frame, `start`/`end` from the frame range).
`doc.render_output(node=None)` renders that node's frames to disk from a copy of the graph and returns the paths; it blocks, releases the GIL
while it renders (Python nodes in the copy take it to cook), does not move the time and is not an undo step. Set the frames and format on the
node (`out['end'] = 12`; `out['half'] = 0` for 32-bit EXR channels, a new node has 16-bit ones) and the resolution on the render node (`outputScale`). Keyword-only `path`, `start`, `end`,
`step` replace the node's own for that one render (`doc.render_output(path='x/$F4.exr', start=3, end=7)`), as `curvyCli --out/--range` do,
and `artboard` or `camera` (a name) picks what is rendered, as `--artboard` and `--camera` do (RuntimeError when it is not there); `motion_blur` (True or False) and `samples` replace what the camera says, `renderer` ('8bit' or 'float') the render node's (ValueError for another word, RuntimeError for 'float' in a build without it); the nodes are not changed (C++ `RenderOverrides`). See `docs/render-output.md`. C++:
`SketchDocument::outputNode` / `ensureOutputNode`, `RenderJob`. Test: `ScriptModule.makesAnOutputNodeAndRendersItsFramesToDisk`.

**Image effects (2026-12-24, EX-27).** The picture goes from the render node through image nodes (`curvyGrade`, `curvyBloom`, `curvyFringe`, `curvyVignette`, `curvyGrain`, `curvyFlare`) to the
image display node. The nodes are ordinary graph nodes. `doc.image_display` is the end of that chain (the render node itself without
effects, `None` without a render node); set it to an image node of the document's own graph, the render node or `None` (the render node):
one undo step, RuntimeError for another node. `ensure_output_node` wires a new output from it, and `output_node` looks for one from the end
of the chain back to the render node. C++: `SketchDocument::imageDisplay` / `setImageDisplay`. Test:
`ScriptModule.imageDisplayIsTheEndOfTheEffects`. To add one: `n = doc.add_node('curvyBloom')`, `doc.connect(doc.image_display, n)`,
`doc.image_display = n`, then its parameters (`n['radius'] = 0.2`). The highlight boost is two parameters of the render node,
`highlightThreshold` and `highlightGain` (EX-29). Test: `ScriptModule.imageEffectsThroughTheGraph`.

**Texts (2026-12-26, TX-11).** `layer.add_text(...)` (a group has it too) adds a text on top in one undo step and returns a `Text`, a subclass of
`Object`; `wrapObject` returns one wherever a text is met (`layer.items`, the selection). `text` (`\n` starts a line), `font` (a family's name),
`size` (points), `bold`, `italic`, `tracking` (1/1000 of the size), `leading` (times the size), `align` ('left', 'centre', 'right') and `auto_kern`
read and set the Text node's parameters, one undo step each. Everything else goes through the graph: `doc.shape_node(t)` is the Text node
(`kerning`, `x`, `y`, keys and expressions). `doc.missing_fonts()` lists the fonts asked for that are not installed. ValueError for a size not above
0, a value that is not finite or another alignment; RuntimeError for a parent that is no layer or group. `doc.to_path(t)` makes a text the outlines
it draws (TX-16; RuntimeError when it draws nothing);
`doc.points(t)` gives the points of the glyphs' outlines. `curvy.shape_types()` has `curvyText`, so `add_shape('curvyText', size=30)` works too.
C++: `SketchDocument::addText`, `ScriptText`. Test: `ScriptModule.texts`.
**Text in a box (TX-12):** `add_text(..., box=(width, height))` makes a text that wraps in a box whose top left corner is (x, y). `Text.box` reads and sets it
(one undo step; `None` makes it point text; ValueError for a side not above 0), `Text.overflows` says whether some lines do not fit and are
not drawn, and `align` may also be 'justify'. Test: `ScriptModule.areaTexts`.
**Kerning (TX-13):** `Text.kerning` is a dict `{character: amount}` of the pairs kerned by hand: the gap before that character of the text (0 is the
first), in 1/1000 of the size; reading gives a copy, setting replaces them all as one undo step, 0 takes a pair out, ValueError outside -500 to 1000.
`Text.baseline` raises the letters (points, keyable as `baseline` on the Text node). `doc.scrubs(t, 'glyph')` and `doc.scrubs(t, 'gap')` list the keys of a letter and of
the gap between two (a `Text` or a node of its chain); `character=` says which gap, and `doc.scrub(t, 'gap', 'K', 60, character=2)` needs it. In
`curvy.scrubs` an entry's `part` may be 'gap', 'glyph' or 'text' (both) for `curvyText`. Test: `ScriptModule.textKerningAndScrubs`.
**Fonts (TX-14):** `curvy.font_families()` lists the installed families. `Text.weight`, `Text.font_width` (percent), `Text.slant` (degrees) and
`Text.optical_size` (points, 0 for the font's own) set a variable font's `wght`, `wdth`, `slnt` and `opsz` axes (the Text node's `weight`, `fontWidth`,
`slant`, `opticalSize`, keyable); `Text.axes` is a dict `{tag: value}` for the font's own other axes. Values are kept in the font's range when it is
drawn, and other fonts take no notice. `Text.font_axes` lists what the font has (`tag`, `name`, `minimum`, `default`, `maximum`). `doc.fonts()` lists the
fonts the texts ask for (`name`, `installed`, `texts`, `in_assets`), and `doc.replace_font(font, by)` gives every text in one font another as one
undo step and returns how many (texts in asset instances stay). The font card is not scripted. Test: `ScriptModule.textFontsAndAxes`.
**On a path (TX-15):** `add_text(..., path=obj, path_offset=25)` makes a text along the outline of a shape object (`x` and `y` are not used, and may be left out).
`Text.path` reads and sets that object (`None` detaches: point text where it started; one undo step), `Text.path_offset` is where it starts in percent of the
length (keyable as `pathOffset` on the Text node), `Text.path_side` 'above' or 'below', `Text.path_reverse` whether it reads from the end. ValueError for a
box as well as a path or an object of another document, TypeError for what is no object, RuntimeError for one without an outline (a layer, a text). Test:
`ScriptModule.textsOnAPath`.

**Animated (TX-17):** `Text.reveal` is how much shows, in the units of `Text.reveal_by` ('characters', 'words', 'lines'): 0 to
`Text.reveal_count(by='characters')`, a fraction fading the next one in, None for all of it. Like `Text.size` it is the stored number; key `reveal` on the
Text node. `Text.cursor` and `Text.cursor_blink` (frames) are the bar after the last letter. `Text.add_animator(preset='', start=None, duration=None)`
adds a preset ('fade', 'wave', 'typewriter', 'bounce', 'scramble'), its keys from the frame `start` (now) for `duration` frames, or with '' a plain
`curvyTextAnimator`; one undo step; it returns the nodes made ('typewriter': the Text node). `Text.animators` lists the animators in the order they work;
their parameters (`by`, `units`, `start`, `end`, `offset`, `shape`, `easeHigh`, `easeLow`, `randomise`, `seed`, `x`, `y`, `rotate`, `scale`, `opacity`,
`baseline`, `tracking`, `colour`, `r`, `g`, `b`, `scramble`, `scrambleFrames`) are set and keyed through the node. ValueError for another unit or a
negative amount, RuntimeError for another preset. C++: `SketchDocument::animateTexts`, `textAnimatorsOf`. Test: `ScriptModule.textRevealAndAnimators`.

**Lights (2026-12-25, EX-32).** `layer.add_light(x, y, colour=(1, 0.95, 0.85, 1), brightness=0, depth=0, name='')` (a group has it too) adds a
light on top in one undo step and returns a `Light`, a subclass of `Object`: `x`, `y` (points, in the layer or group), `colour` (an `(r, g, b, a)`
tuple, the alpha always 1), `brightness` (stops, kept within -10 to 10) and `depth`. `wrapObject` returns a `Light` wherever a light is met
(`layer.items`, the selection). `Light.brightness` is the light node's own, not the object's `brightness` that `Object` has; the graph has both.
Setting a value is one undo step; keys and expressions go on the light's node (`curvyLight` inside the object). A light draws nothing: add a
`curvyFlare` node to the image chain, and name a light in its `light` string to use only that one. ValueError for a value that is not finite,
RuntimeError for a parent that is no layer or group. C++: `SketchDocument::addLight`, `ScriptLight`. Test: `ScriptModule.lights`.

**Images (2026-12-28, DG-53).** `layer.add_image(path, x=0, y=0, width=None, height=None, linked=False, name='')` (a group has it too) adds a
picture on top in one undo step and returns an `Image`, a subclass of `Object` (`wrapObject` returns one wherever an image is met). Without a
size a pixel is a point; one side alone keeps the proportions. `x`, `y`, `width`, `height` are the whole picture's box, crop included; `opacity`;
`smoothing` (bool); `crop` `(left, top, right, bottom)` as shares; `file` (the linked file or `None`), `pixel_size`, `missing` (read only);
`set_file(path, linked=False)`, `embed()`. On the document: `images`, `missing_pictures()`, `relink_picture(missing, path)` (returns how many
images it changed) and `pictures_in_folder` (where `save()` puts embedded pictures, `native-format.md`). RuntimeError for a file that cannot be
read or a wrong parent, ValueError for a crop that leaves nothing or a side of 0. Keys go on the `curvyImage` node inside the object. C++:
`sketchpictures.cpp`, `ScriptImage`. Test: `ScriptModule.images`.

**Symbols (2026-12-30, DG-55, DG-56).** `doc.make_symbol(items, name='')` makes a symbol of shapes and groups of one layer and returns the `Instance` that
takes their place; `doc.symbols` lists the definitions (`Symbol`); `layer.add_instance(symbol, x=0, y=0)` (a group and another symbol have it too)
places one. Both are subclasses of `Object`, and `wrapObject` returns them wherever one is met; editing `symbol.items` changes every instance.
- `Symbol`: `instances`, `exposed` (names), `expose(shape, param, name='')` with `'fill'`, `'stroke'`, a size or `'text'` (returns the name),
  `unexpose(name)`, `delete()` (detaches every instance), `length` (frames; 0 when nothing moves; set it to give it one, 0 for its last key's again).
- `Instance`: `symbol`, `params` (every exposed value by name: an `(r, g, b, a)` tuple, a number or a string), `overrides` (those of its own),
  `set(name, value)`, `reset(name)`, `detach()` (returns the plain objects), `time_mode` (`'loop'`, `'once'`,
  `'frame'`; ValueError for another), `offset`, `speed`, `frame` (at the playhead's frame when keyed). To key them use the node:
  `doc.set_key(instance, 'timeFrame', 3)`; also `timeSpeed`.
- Files: `doc.export_file(path, symbols='use')` for SVG, `symbols='expand'` for a PDF without shared forms.

Each call is one undo step. RuntimeError with the reason for items of two layers, a symbol inside itself or a parameter that cannot be exposed,
KeyError for a name that is not exposed. C++: `sketchsymbols.cpp`, `scriptsymbols.cpp`. Test: `ScriptModule.symbols`.

**Key edits (2026-12-01).** A key is named by a `(node, param, frame)` tuple (node: a node handle or an Object; frames at the document's
frame rate). `doc.keys(node, param)` lists a float parameter's keys as `(frame, value, interpolation)` tuples, interpolation `'constant'`
(holds), `'linear'` or `'smooth'`. `doc.retime_keys(keys, offset=0, factor=1, pivot=0)` moves and scales keys (new frame = pivot + (frame -
pivot) * factor + offset, on the nearest whole frame; a key landing on one that does not move replaces it) and returns where they are now;
`doc.delete_keys(keys)` removes them (a parameter's last key leaves a plain number) and returns how many; `doc.set_key_interp(keys, interp)`
sets the interpolation and returns how many changed. Each is one undo step (inside a script run, the run's one step). C++:
`GraphDocument::retimeGraphKeys` / `deleteGraphKeys` / `setGraphKeyInterp` (and `retimeKeyframes`, `KeyRef`), which the timeline uses too.
Test: `ScriptModule.readsRetimesDeletesAndHoldsKeysInFrames`.

**Bezier keys (2026-12-02, AN-04).** Interpolation can also be `'bezier'`: the segment after the key follows the key's out handle and
the next key's in handle. `doc.set_key_interp(keys, 'bezier')` keeps each segment's shape (linear and smooth exactly) and gives it
handles. `doc.ease_keys(keys, ease_in=True, ease_out=True, influence=0.5)` eases into and / or out of keys (the segments on that side
become bezier, the key's handle goes flat). `doc.key_handles(node, param)` lists each key's handles as dicts: `frame`, `tangent`
(`'free'` or `'auto'`), `in_slope` / `out_slope` in **value per frame** (an `'auto'` key's worked-out slopes), `in_influence` /
`out_influence` (how far the handle reaches, 0..1 of the segment). `doc.set_key_handles(keys, *, in_slope, in_influence, out_slope,
out_influence, tangent)` sets what is given (influences clamped; `tangent='auto'` also makes the segments on both sides bezier). jitnodes
stores slopes per second; the wrapper converts with the document's frame rate. Each is one undo step. C++: `GraphDocument::easeGraphKeys` /
`setGraphKeyHandles` (`KeyHandleEdit`), jitnodes `makeBezier` / `easeKey` / `keySlopes`. Test:
`ScriptModule.easesKeysAndReadsAndSetsBezierHandlesInFrames`.

**Exposures (2026-12-02, AN-15 stage 6).** `doc.set_exposure(node, param, first, last, value, held=True)` does what typing over Xsheet
cells does. Held: one hold key at `first`, the keys inside the run go, and a key at `last + 1` gives back the value that followed (unless a
key is there already or the value is the same). Not held: a key with `value` on every frame of the run (an existing key keeps its
interpolation, a new one takes that of the key before it, or linear). Clears an expression on the parameter. One undo step; returns
whether anything changed; `ValueError` for `last < first` or an unknown parameter. C++: `GraphDocument::setGraphExposure` /
`exposeKeyframes`. Test: `ScriptModule.setsAnExposureOverFrames`.

**The timeline (2026-12-01): `curvy.timeline`.** A submodule that reaches the window's timeline through `ScriptTimelineHost`
(`include/curvy/scripting/scriptmodule.h`), which `TimelineController` sets while it lives and clears in `beforeDestruction` (the same pattern as
`ScriptActivityHost`); without a window the calls raise "the editor's timeline is not available here". The host holds a `ScriptTimeline*`,
an interface in `scriptmodule.h` with exactly the calls the submodule makes; `TimelineController` implements it, so `scripttimeline.cpp`
does not include the controller (2026-12-07, `docs/reorganize-plan.md` R4). A call the submodule needs from the timeline goes on that
interface first. Test with a stand-in timeline: `ScriptModule.theTimelineModuleWorksThroughTheScriptTimelineInterface`. Every call runs on the main thread
(`guarded`). `rows()` gives `curvy.timeline.Row` snapshots (`kind` 'document' / 'layer' / 'group' / 'camera' / 'artboard' (one with keys) / 'instance' (of a symbol in which something moves) / 'param', `depth`, `label`, `object` and
`node` as node handles or None, `param`, `open`, `frames`, `expression`, `stepped`); `scope()` / `set_scope('selected' | 'all')`;
`set_open(object, bool)`; `selected_keys()` and `select_keys(keys)` read and set the keys picked in the timeline (keys that do not exist are
left out). C++: `TimelineRowModel`, `TimelineController::selectedKeys` / `setSelectedKeys`. Test: `TimelineKeysTest.scriptsReadTheRowsAndPickKeys`.
Added 2026-12-02 (the timeline ring): `pinned()` / `set_pinned(bool)` (`TimelineRowModel::setPinned`); `copy_keys()` copies the picked keys
into the timeline's copy (the ring's Copy, `TimelineController::copySelectedKeys`) and returns how many; `paste_keys(frame=None)` pastes
them (`pasteKeys`, `GraphDocument::pasteGraphKeys`, one undo step) and returns the pasted keys as (node, param, frame), now the picked ones.
Test: `TimelineKeysTest.scriptsCopyPasteAndPin`.
Added 2026-12-02 (Curves mode and the full view, timeline stage 5): `mode()` / `set_mode('keys' | 'curves')` (ValueError otherwise;
`TimelineController::setCurves`); `normalised()` / `set_normalised(bool)`; `fit_curves()`; `full_view()` / `set_full_view(bool)` (raises
RuntimeError when asked to show it with no document open); `curve_shown(node, param)` / `set_curve_shown(node, param, bool)` and
`edited_curve()` (a `(node, param)` tuple or None) / `set_edited_curve(node, param)` / `set_edited_curve(None)`. Which curves show and the
edited curve are the view's state (`TimelineView::setCurveShown` / `setEditedCurve`), not the document's: not saved, not undoable. Shaping
handles from a script stays with `doc.set_key_handles` and retiming with `doc.retime_keys`; there is no `doc` call yet that moves a key's
value as the Curves drag does. Test:
`TimelineCurvesTest.scriptsSwitchModesAndPickCurves`.

`doc.ruler_origin` is an `(x, y)` pair, the point the rulers read zero at (points from the active artboard's top left, while a guide's position is in document points; default `(0, 0)`; set it from a tuple; raises
for a non-finite number; not undoable, saved as `document.rulerOrigin`). The C++ side is `SketchDocument::guides()` and friends (`include/curvy/document/guides.h`); the file keeps them in `document.guides`
(`{ list: [["v", 120.5], ["h", 40]], locked, visible }`, lenient reader: bad entries are dropped). Tests: `ScriptModule.guides`, `tests/test_guides.cpp`.

### Trace layer (2026-11-19)

`doc.trace_items` is a list of `curvy.TraceItem` copies (`kind` is `'rect'`, `'ellipse'`, `'polyline'`, `'curve'`, `'arc'` or `'line'`, `x`, `y`, `width`, `height` read-only, points from the page's top
left; `curvy.TraceItem(x1, y1, x2, y2)` builds a rectangle from two opposite corners, `curvy.TraceItem.ellipse(x1, y1, x2, y2)` the ellipse in that box,
`curvy.TraceItem.polyline([(x, y), ...], closed=False)` a polyline (and `curvy.TraceItem.curve(points, closed=False)`, a smooth curve through them, two points being enough; read back with `points` and `closed`; `x`, `y`, `width`, `height` are its bounding box), `curvy.TraceItem.arc(start, via, end)` the circular arc through three (x, y) points (`points` holds
the three) and `curvy.TraceItem.arc_from_centre(centre, start, end, clockwise=False)` the arc about a centre (counterclockwise as seen on the page unless
`clockwise`; stored as the same three points), and
`item.figures()` lists its measurements as `(name, value)` pairs (lengths in points, `angle` and `sweep` in degrees; names per kind in `docs/trace-layer.md`) and
`item.with_figure(name, value)` returns a copy with one set (raises when it is read-only, unknown or does not fit; store it with `set_trace_item`), and
`curvy.TraceItem.line(x1, y1, x2, y2)` a line; for a line
`x`, `y` is the start, `width`, `height` the vector to the end, and `end_x`, `end_y` the end). `doc.add_trace_item(item)` (returns the index),
`doc.set_trace_item(i, item)`, `doc.remove_trace_item(i)`, `doc.move_trace_items([i, ...], dx, dy)`, `doc.remove_trace_items([i, ...])` (several in one step; a bad
index changes nothing) and `doc.clear_trace()` (False when empty) are one undo step each and raise on a bad
index, a shape with no size or a locked layer. `doc.snap_point(x, y, zoom=1.0)` returns `(x, y, kind)`: the point pulled onto the visible trace shapes, the artboards and ruler guides within 8 screen pixels at that zoom
(`kind` is `'none'`, `'corner'`, `'midpoint'`, `'center'`, `'intersection'`, `'edge'` or `'guide'`; for `'none'` the point comes back as given).
`doc.trace_visible`, `doc.trace_guides_visible` (the perspective guides alone), `doc.trace_locked` and `doc.trace_opacity` (0.05 to 1, default 0.6) are view choices like the guides': not undoable. The layer
is guide geometry for snapping and tracing, never a node: see `docs/trace-layer.md`. Tests: `ScriptModule.traceLayer`, `tests/test_trace.cpp`.

Reference pictures (`TraceImage`, linked by path, never embedded): `doc.trace_images` (copies, bottom first), `doc.add_trace_image(path)` (reads the file,
fits it inside the page without enlarging it, centres it, returns the index; raises for a file that is not an image), `doc.set_trace_image(i, image)`
(store an edited copy: `x`, `y`, `width`, `height`, `opacity` 0 to 1 and `visible` are read-write on the copy, `path`, `pixel_width`, `pixel_height` and
`loaded` are read-only; a copy whose `path` differs is read again) and `doc.remove_trace_image(i)`: one undo step each, raising on a bad index, an invalid box or a
locked layer. Setting a size is `im.width = ...; im.height = ...; doc.set_trace_image(i, im)`.
`doc.trace_image_to_image(i, parent)` makes trace image i an embedded, opaque `Image` in that layer or group, in the same place, and takes it off the trace
layer: one undo step. `doc.scale_trace_items(indices, (px, py), sx, sy)` scales trace
shapes about a pivot in one undo step, `doc.rotate_trace_items(indices, (px, py), degrees)` turns them clockwise about a pivot (a rect becomes a closed polyline, an
ellipse a closed curve). `TraceImage` is a value like `TraceItem`, so it has no document handle and is not in `guardClass`. Test:
`ScriptModule.traceImagesAreLinkedAndEdited`.

The perspective rig: `doc.vanishing_points` (a list of `(x, y)`, at most three), `doc.horizon` (y, or `None` with no point), `doc.add_vanishing_point(x, y)`
(returns the index; a fourth raises), `doc.set_vanishing_point(i, x, y)` (for the first two the y moves the shared horizon),
`doc.remove_vanishing_point(i)`, `doc.clear_perspective()` (False when none) and `doc.perspective_step` (degrees between the fan lines from each
point, 0 = none, 1 to 90, default 15): one undo step each, raising on a bad index, a non-finite position or a
locked layer. `doc.snap_point` also snaps to the horizon (`'guide'`) and the points (`'center'`). Tests: `ScriptModule.perspectiveRig`, `tests/test_perspective.cpp`.
Setup and guide styles (docs/perspective-setup.md): `doc.setup_perspective(kind, variant, x, y, scale=1.0)` replaces the points with a setup (kind 1 to 3 points,
variant 1 to 3, the setup box centred on `(x, y)`, sizes in pixels times `scale`; one undo step, raises for a bad kind, variant, position or scale),
`doc.perspective_style` (`'active'` default, `'faint'`, `'cone'`, `'fade'`, `'rays'`; one undo step, raises for another name; a script has no pointer, so `'rays'` draws
nothing for it) and `doc.perspective_active` (the point the guides come from; not undoable, not saved, raises for an index with no point). Test:
`ScriptModule.perspectiveSetupAndGuideStyle`.

Snap flags (2026-11-21): `curvy.SnapOptions` is a plain value (a copy) with `enabled` (the master switch), `points`, `edges`, `crossings`, `guides`, `artboards`, `line_up`
and `perspective`, all True by default. `doc.snap_options` returns a copy of the editor's flags, the ones the Trace ring's Snap card shows, and assigning a
`SnapOptions` writes them back (not an undo step; the settings file is written the next time the editor saves its settings). It is the one place the
wrapper reaches `Settings`: `ScriptConsole::setSnapOptions(&settings.snap)` hands the console the pointer, `makeScriptDocument` passes it to
`ScriptDocument`, and the controller clears it when it goes away (a shared test console must not keep a pointer into a dead window). Without it (a plain
console, a test) `doc.snap_options` raises. `doc.snap_point(x, y, zoom=1.0, options=None)` follows `options` when given, else the editor's flags, else has
everything on. Test: `ScriptModule.theSnapFlagsAreSharedWithTheEditorAndSnapPointFollowsThem`.

Snapping to the artwork (PI-28, 2026-12-29): `SnapOptions` also has `artwork` and `smart_guides` (True by default) and `locked_artwork` (False).
`doc.snap(x, y, kinds=None, zoom=1.0, options=None)` answers what a drawing tool's pointer would snap to, as `(x, y, kind, lines)`: `kind` adds `'anchor'`,
`'path'`, `'baseline'` and `'align'` to those of `snap_point`, `lines` holds the points it lines up with, and `kinds` limits what is looked for (an unknown
name raises). It reads the whole document, not only what is in view, with an `ArtworkSnaps` of its own. `snap_point` is unchanged: it never sees the
artwork. Since TC-20 (2026-12-31) `SnapOptions` has `grid` (False by default) and `grid_size` (points; not above 0 raises), and both answer `'grid'`.
Test: `ScriptModule.snapSaysWhatThePointerWouldSnapTo`.

### Commands: `curvy.commands` (2026-11-22, AC-01 phase 7)

The editor's commands (`CommandRegistry`, docs/actions-plan.md, docs/command-index.md) and their keyboard shortcuts (`KeyMap`). It is a submodule
(`import curvy.commands as commands`, or `curvy.commands`) made by `bindCommands` in `scriptcommands.cpp` and put in `sys.modules["curvy.commands"]`.

- `commands.list(search=None)` returns `Command` snapshots in registration order (`id`, `title`, `category`, `enabled`, `shortcuts`: context to key names);
  `search` is `CommandRegistry::search` (every word, case-insensitive). `commands.get(id)` returns one (ValueError for an unknown id).
  `label` (2026-12-11) is what `CommandRegistry::Entry::label` reports now, the text a ring slot running the command shows (the timeline's Curves / Keys),
  `''` for a command that reports none. Test: `ScriptModule.aCommandGivesTheLabelItReportsNow`. `checked` (2026-12-11, WR-12) is, for a switch
  (`CommandRegistry::Entry::checked`: Snapping, Rulers, Guides, Lock guides, Dimensions, Trace layer, Perspective guides), whether it is on now, the
  state a ring draws as a green slot with a tick; None for a command that is not a switch. Test: `ScriptModule.aSwitchCommandSaysWhetherItIsOn`.
- `commands.run(id)` runs the command as if its key had been pressed. ValueError for an unknown id, RuntimeError when it is disabled (a command with no
  document open, for example). It skips the busy gate that the UI applies (a running script is the busy task), and `edit.undo` / `edit.redo` are refused
  (ValueError): use `doc.undo()` / `doc.redo()`, which end and restart the script's one undo step. A command that replaces the document (`file.open`, the
  `new.*` ones) closes it under the script like `doc.open` does.
- `commands.shortcut(id, context=None)` returns the key names (`['Ctrl+Y', 'Ctrl+Shift+Z']`); without a context, the one the command's first key is bound in
  (`'global'` when it has none). `commands.set_shortcut(id, keys, context=None)` replaces the keys of that command in that context (one name or a list;
  `''` or `[]` unbinds); ValueError for an unknown command or context or a key `KeyMap::parseKey` refuses (Esc, Space, a bare modifier). `commands.reset(id)`
  restores the defaults in every context. `commands.contexts()` lists the context names (`KeyMap::contexts()`).
- Key names are the ones `KeyMap::formatKey` writes (`Ctrl+Shift+Z`, `F5`, `[`). A **key sequence** is two keys pressed one after the other, written `"Ctrl+K, Ctrl+C"`
  (comma and a space between the keys; the comma key itself is `"Ctrl+,"`). It works anywhere a key name does (`set_shortcut`, `register(shortcut=...)`, `shortcut()`
  returns it as one string). Only the first key has to follow `KeyMap::allowedIn` (Ctrl or Alt in `global` / `textInput`); the second may be a bare letter. Esc and
  Space are refused as either key. While the editor waits for the second key the status bar shows `Ctrl+K, ... (Esc cancels)`; any other key ends the wait and
  is swallowed. A key combination that equals a key sequence's first key wins, so the sequence could never start (the Keyboard page and `KeyMap::conflicts` report it).

How it reaches the window: `ScriptCommandHost` (in `scriptmodule.h`) is an interface: `commandRegistry()`, `keyMap()`, `runCommand(id)`,
`keyMapChanged()`, `addScriptCommand(...)` and `removeScriptCommand(id)`. `ScriptingController` implements it (registry and key map are the
`CommandsController`'s), sets itself with `setScriptCommandHost(this)` in `wireCommands` and clears itself in `beforeDestruction`, with `clearScriptCommandHost(this)` (which only
clears when the host is still that one, like the snap pointer). Without a host (a plain console) every call raises RuntimeError "not available". Each
function is wrapped with `guarded(...)`, so a script on a worker thread reaches the registry and key map on the main thread. `keyMapChanged` makes the
window re-bind its Actions (`CommandsController::applyKeyMap`) and save `keymap.json5`, so a script's shortcut survives a restart exactly like one set on the Keyboard page.

Tests (`tests/test_scriptmodule.cpp`, `CommandHostFixture`, a `ScriptCommandHost` with a small registry): `ScriptModule.commandsListAndDescribeTheRegistry`,
`commandsRunAndRefuseWhatCannotRun`, `commandsReadAndChangeShortcuts`, `commandsRejectBadShortcuts`, `commandsAreUnavailableWithoutAWindow`.

#### Registering your own commands: `commands.register` (2026-11-22, AC-01 phase 8)

`commands.register(id, title, callback, category="Script", shortcut="", context="canvas")` adds a command to the editor's registry, so it shows in the command
palette (Ctrl+Shift+P) and on the Settings Keyboard page, and runs from `shortcut` (a default key such as `"Ctrl+K"`, in `context`; the user can change or remove it
on the Keyboard page like any other). `callback(doc)` runs as an ordinary script run (`PyConsolePanel::runScript` with `curvy.commands._invoke(id, doc)`), so it gets
`doc`, is one undo step, prints to the console and has the script time limit. Rules:

- `id` is letters, digits, `.`, `_`, `-`. Registering the same id again replaces title, callback, category and default key (the entry and its Action stay); an id
  that belongs to a built-in command raises ValueError (`ScriptingController::commandIds_` is the set of ids a script may replace).
- A `shortcut` in `global` or `textInput` needs Ctrl or Alt (or is an F key): `KeyMap::allowedIn`, because a bare key there would fire while the user types in a field.
  The Keyboard page and `set_shortcut` apply the same rule. Esc, Space and bare modifiers are refused everywhere.
- The command lasts until the editor closes: put the registering script in the **startup folder** (below) to have it back every time, or run it again.
- `commands.unregister(id)` removes a command a script registered (2026-11-22): its entry, its Action (taken out of the run loop first) and its default keys, and
  the callback in `_callbacks`. ValueError for an unknown id or a built-in command. Keys the user set for it stay in `keymap.json5` (they move to `pending_`) and
  apply again if the command is registered again. `CommandRegistry::remove` erases the entry (so `Entry` pointers die with it), `KeyMap::removeDefaults`
  forgets it, and the controller's Actions live in a `std::list` so removing one leaves the others where the run loop points. Hook:
  `ScriptCommandHost::removeScriptCommand` (implemented by `ScriptingController`).
- A key the user set for a script command is kept in `keymap.json5` even while the script has not run: `KeyMap` keeps overrides of commands it does not know
  (`pending_`) and applies them when `addDefaults` sees the command.
- The callbacks live in `curvy.commands._callbacks` (a dict in the module, released with the interpreter); the module is looked up by name when needed, never
  captured.

**Startup folder (2026-11-22).** Every `.py` in `startup/` next to `settings.json5` (`%LOCALAPPDATA%\curvy\startup`, a sibling of `scripts/`) runs once at launch, in name
order (case-insensitive, so `01_commands.py` before `02_more.py`), after the window is up and before a `--run` script. They run one after the other as ordinary
script runs (`doc`, console output, time limit, one undo step) named `startup/<file>.py` in the console; the next starts from the console's `onFinished`
(`ScriptingController::runStartupScripts` / `runNextStartupScript`, `startupQueue_`). A script that raises is shown in the console and the status bar and the
rest still run; an empty or unreadable file is skipped. If a `--open` file is still loading the run waits for it. The folder is not created for the user, and a
window without a settings path (the unit tests) never reads it. Trust: the folder is the user's own, like `scripts/`, so there is no allow prompt.

`ScriptCommandHost::addScriptCommand` is the hook (`ScriptingController`'s: `CommandRegistry::add` or `replace`, `KeyMap::addDefaults`, one Action).
Tests: `ScriptModule.aScriptRegistersItsOwnCommandAndTheEditorRunsItsCallbackWithTheDocument`, `registeringRefusesBadIdsCallbacksKeysAndBuiltInCommands`, and
`MarqueeTest.aScriptCanRegisterACommandWithAKeyAndRegisteringAgainReplacesIt` (the real window). Key sequences and unregister: `commandsTakeKeySequenceShortcuts`,
`aScriptUnregistersItsOwnCommandButNotABuiltInOne`. The startup runner and `removeScriptCommand` are controller code with no unit test (private members); a GUI
check is still to do.

### Ring menus: `curvy.rings` (2026-12-11, WR-11)

The ring menus (`RingSet`, `include/curvy/services/ringset.h`; docs/ring-menus.md, docs/ring-menu-designer-plan.md stage 2): the shipped rings from
`Resources/rings.json5` with the user's overrides on top. A submodule made by `bindRings` and put in `sys.modules["curvy.rings"]`, like `curvy.commands`.

- `rings.list()` returns `Ring` snapshots (`id`, `title`, `caption`, `hub`, `open_at` `'pointer'` / `'parent'`, `dynamic` (`'assets'` for a ring
  whose slots the editor adds when it opens, else `''`; read only), `bottom_slot`, `overridden`, `slots`:
  `Slot` (`label`, `key`, `command`, `options`) or None for a gap, clockwise from the top). `rings.get(id, shipped=False)` returns one; `shipped=True` gives it
  as the file has it, without the user's changes. ValueError for an unknown id.
- `rings.set_slot(ring, index, command=None, label='', key='', options='')` replaces one slot (`RingSet::setSlot`): no command makes a gap, an index past
  the last adds slots (gaps between), a key is one capital letter or digit not used by another slot of the ring. Setting what the shipped ring has drops
  the override. `rings.set_ring(ring, title=None, caption=None, hub=None)` changes the hub; None leaves a field.
- `rings.contexts()` is `{context: ring id}`; `rings.set_context(context, ring)` makes a context open another ring.
- `rings.reset(ring)`, `rings.reset_context(context)` and `rings.reset_all()` put things back as shipped (`reset_all` also removes your own rings).
- Rings of your own (2026-12-11, WR-12): `rings.add_ring(id, title=None, caption='', hub='', copy_of=None)` adds one (`RingSet::addRing`), empty or
  with `copy_of` a copy of another ring's slots and hub; its id (`'ring.mine'`) is also the command that opens it, registered at once
  (`RingsController::defineRingCommands`). `rings.remove_ring(id)` removes one: slots that opened it become gaps and a context that opened it opens its
  shipped ring again. ValueError for an id that is not `ring.*` or is taken, and for removing a shipped ring. `Ring.user` is True for one of yours.
  They are kept whole in `rings.json5` under `userRings`.
- `rings.problems()` lists what reading the two files found, as `(ring id or '', message, 'error' or 'warning')`.
- Ring files (2026-12-11, WR-13): `rings.export_file(path)` writes your changes and own rings (`RingSet::exportOverrides`, the shape of `rings.json5`);
  `rings.import_file(path)` replaces them with a file's (`RingSet::importOverrides`; what it skips is in `problems()`; ValueError for a file that
  cannot be read or is not a json5 object). `rings.differences()` lists what differs from the shipped rings as `(kind, id, what changed)`, kind
  `'ring'`, `'yours'` or `'context'` (`RingSet::differences`, what Settings > Rings lists).

How it reaches the window: `ScriptRings` (in `scriptmodule.h`) is an interface, `ringSet()` and `ringsChanged()`. `RingsController` implements it, sets itself
with `setScriptRingsHost(this)` in its constructor and clears itself in `beforeDestruction`. `ringsChanged` saves the overrides (`RingSet::saveOverrides`,
`rings.json5` beside `settings.json5`; a window without a settings path saves nothing). A changed ring shows the next time it opens. Every function is
`guarded(...)`. Without a host every call raises RuntimeError "not available".

Tests (`tests/test_scriptmodule.cpp`, `RingsHostFixture`, a `ScriptRings` with three rings): `ScriptModule.ringsListAndGetDescribeTheRings`,
`ringsSetSlotChangesOneSlotAndKeepsTheShippedOne`, `ringsSetRingChangesTheHub`, `ringsSetContextMakesAPlaceOpenAnotherRing`, `ringsResetPutsOneRingOrAllBack`,
`ringsProblemsListWhatReadingFound`, `ringsAddAndRemoveRingsOfYourOwn`, `ringsExportAndImportARingFileAndListTheDifferences`, `ringsWithoutAWindowSaySo`.

### Scrub keys: `curvy.scrubs` (2026-12-13, WR-26)

The scrub keys per node type (`ScrubSet`, `include/curvy/services/scrubset.h`; docs/scrub-designer-plan.md stage 2): the shipped entries from
`Resources/scrubs.json5` with the user's overrides on top. A submodule made by `bindScrubs`, put in `sys.modules["curvy.scrubs"]` like `curvy.rings`.
What a shape offers is still read with `doc.scrubs(node, part)`: the shape's own `scrub:` tags first, then these.

- `scrubs.types()` lists the node types with entries. `scrubs.entries(type, shipped=False)` returns `Entry` snapshots in chip order (`id`, `key` ('' for
  none), `param` (the parameter or colour group), `channel` ('hue' / 'saturation' / 'brightness', '' on a parameter), `name`, `low`, `high`, `rate`,
  `scale`, `unit`, `digits`, `snaps`, `part` ('outline' / 'fill' / 'both', '' for the node's own), `overridden`). A field that is None is left to the
  parameter's tags. `shipped=True` gives them without the user's changes. ValueError for an unknown node type.
- `scrubs.set_entry(type, id, **fields)` changes the given fields of one entry (`ScrubSet::setEntry`) and adds it when the type has none with that id; `id`
  is the parameter, or `'<group>_<channel>'` (`'color_hue'`: json5 keys are identifiers). Fields: `key` (one letter or digit, upper-cased; '' takes the
  key away), `name`, `low`, `high`, `rate`, `scale`, `unit`, `digits`, `snaps`, `part`. Only the given fields are stored, so a later change to the shipped
  file shows through for the rest. ValueError, and nothing changes, for an unknown type or field, a field set to None, a parameter the type lacks, or a
  change the type's entries cannot take (a key another entry has, low above high, a rate of zero or less, a snap outside the range): `setEntry` applies the
  change, checks the type again and undoes it when a new error appears.
- `scrubs.remove_entry(type, id)`; `scrubs.reset(type, id=None)` puts a type, or one entry, back as shipped (an entry you added goes away);
  `scrubs.reset_all()`.
- `scrubs.move_entry(type, id, index)` moves an entry to `index` in the chip's order (stage 3). It goes through `ScrubSet::setTypeEntries`, which stores
  the smallest override: by id while the shipped entries keep their order, else the type's whole list. ValueError for an id the type lacks or an index
  outside the list. `scrubs.available(type)` lists the ids `set_entry` could still add (`ScrubSet::availableIds`): the float parameters (not a colour's
  r, g and b) and each colour group's `_hue`, `_saturation` and `_brightness`, without those the type has.
- `scrubs.problems()` lists what reading the files and checking found, as `(node type or '', message, 'error' or 'warning')`; the warnings are keys two
  types of one typical chain give to one part.
- Stage 4 (WR-28), what Settings > Scrubbing does: `scrubs.differences()` gives one `(node type, summary, detail)` per type you changed
  (`ScrubSet::differences`: "1 entry changed", "curvyStroke: width key W becomes K"). `scrubs.export_file(path)` writes your changes (the user's
  `scrubs.json5` shape); `scrubs.import_file(path)` replaces your changes with a file's, and what it skipped is in `problems()`. ValueError for a file that
  cannot be read or written, or is not a json5 object.
- One shape's own keys (stage 4, the Node panel's key field) are on the document, not here: `doc.scrub_keys(node, name)` returns the node's own keys for a
  number parameter (one letter or digit) or a colour group (any of 'H', 'S', 'B', in that order), '' when it has none or lacks `name`.
  `doc.set_scrub_keys(node, name, keys)` makes them its own `scrub:` tags (`setOwnScrubKeys`: a colour's on its r channel), keeping the other tags; '' takes
  them away. One undo step, saved with the document. ValueError for a name the node lacks, a key that is not one letter or digit (H, S, B for a colour), or
  a key another parameter of the node already has as its own.

How it reaches the window: `ScriptScrubs` (in `scriptmodule.h`), `scrubSet()` and `scrubsChanged()`. `ScrubsController` (`ui/workspace/scrubscontroller.h`) owns the set and implements
it, setting itself in its constructor and clearing itself in `beforeDestruction`. `scrubsChanged` saves the overrides (`scrubs.json5` beside
`settings.json5`; with none left the file is removed) and gives the document the new entries (`GraphDocument::setScrubTypes`), so the chip shows them at
the next hover. Every function is `guarded(...)`; without a host every call raises RuntimeError "not available".

Tests (`tests/test_scriptmodule.cpp`, `ScrubsHostFixture`, a `ScriptScrubs` over a three-type set that also feeds a document):
`ScriptModule.scrubsTypesAndEntriesDescribeTheSet`, `scrubsSetEntryChangesTheGivenFieldsAndTheChipFollows`, `scrubsRemoveEntryTakesAnEntryAway`,
`scrubsMoveEntryReordersTheChipAndAvailableListsWhatCanBeAdded`, `scrubsResetPutsATypeOrOneEntryBack`, `scrubsResetAllPutsEveryTypeBack`,
`scrubsProblemsListWhatTheFilesGetWrong`, `scrubsWithoutAWindowSaySo`, `scrubsDifferencesAndAScrubFileInAndOut`; and
`aNodesOwnScrubKeysAreReadAndSetAsTheNodePanelsKeyFieldDoes` for `doc.scrub_keys` / `doc.set_scrub_keys`.

### Other file formats: `curvy.formats`, `doc.import_file`, `doc.place`, `doc.export_file` (2026-12-21)

`src/scripting/scriptformats.cpp`. The window's `FormatRegistry`, set with `setScriptFormatsHost` by `ScriptingController` in its constructor
and cleared in `beforeDestruction`; without it each call raises RuntimeError "... not available here". Everything runs on the main
thread, so a big file freezes the window while it is read or written, like `doc.open`.

- `curvy.formats()`: dicts with `id`, `name`, `extensions`, `can_read`, `can_write`, `import_options`, `export_options` (each option a dict
  with `key`, `label`, `help`, `default`, `choices`).
- `doc.import_file(path, format='', discard_changes=False, **options)`: replaces the document (`importInto`), as `doc.open` does: refuses
  unsaved changes, starts the undo history again (`HistoryChange`), old objects are gone, and tells the window through the file hook. The
  document is untitled (`doc.path` is None) and modified. Returns the warnings.
- `doc.place(path, x=None, y=None, format='', **options)`: adds the file's layers on top (`readDrawing`, `placeDrawing`), centred on (x, y)
  in points, or where the file has them without. One undo step. Returns `(layers, warnings)`.
- `doc.export_file(path, format='', strict=False, **options)`: writes inside `runLocked`; the document's own file and unsaved state stay. Returns the warnings.
  A PDF gets a page per artboard, or those of `artboards=[1, 3]` (from 1, in page order). An SVG is the active artboard; `artboard='each'` writes a file
  per artboard beside `path`, named by `fileName` (`'{doc}-{artboard}'`), and replaces existing ones without asking.
  What the format has nothing for is drawn as a picture (`pictureResolution=300`), with a warning that names the objects; `strict=True` raises RuntimeError
  instead and writes nothing.
- `doc.check_export(path, format='', **options)` (PN-17): what that would draw as a picture, without a file: dicts with `object` (None for splats), `name`,
  `what` ('conic gradient', ...) and `part` ('fill', 'stroke' or ''). It draws the whole export to find out (`FormatRegistry::prepareExport`).
- Options are keywords named as the format names them (`includeLocation=True`). A Python value becomes an `OptionValue` by its type (bool, int,
  float, str, list of int; TypeError for others); the registry refuses unknown keys and wrong types with RuntimeError.
  A PDF takes `pages=[1, 3]` (the pages to read, by their number in the file) in `import_file` and `place`, `text='outlines'` for no live text and
  `paragraphs='off'` for a text per line.

Tests: `ScriptFormats.*`.

### Message log and background tasks: `curvy.log`, `curvy.messages`, `curvy.tasks` (2026-11-30)

The window's `MessageLog` and `TaskCenter` (`docs/task-center.md`), reached through `ScriptActivityHost` (`setScriptActivityHost`, set by
`ScriptingController` in its constructor and cleared in `beforeDestruction`). Without a host (curvyCli, a bare console) each call raises
RuntimeError "... not available here". All three are `guarded`: from a background script they run on the main thread.

- `curvy.log(text, severity='info', source='script')` adds a line (ValueError for a severity other than info, warning, error). Warnings and
  errors count toward the status bar's unseen badge.
- `curvy.messages()` returns `Message` snapshots, oldest first: `serial`, `time` (seconds since the epoch, as `time.time()`), `severity`,
  `source`, `text`.
- `curvy.tasks()` returns `Task` snapshots: the finished tasks still kept, the running one, the queued ones; `id`, `kind`, `label`, `state`
  ('queued', 'running', 'done', 'failed', 'cancelled'), `fraction` (negative while unknown), `message`.
- `doc.render_output()` stays synchronous; it does not go through the TaskCenter.

Test: `ScriptModule.scriptsWriteToTheMessageLogAndReadTheBackgroundTasks`.

### UI text size: `curvy.ui_text_size`, `curvy.set_ui_text_size` (2026-12-02)

The editor's "UI text size" (Settings > Appearance; `Settings::uiTextSize`, plan `docs/mini-controls-plan.md` stage 4). `ui_text_size()`
returns 'small', 'medium' or 'large' (the one nearest `FontManager::uiScale()`); `set_ui_text_size(name)` sets `FontManager::setUiScale`
to that size's scale (0.9 / 1.0 / 1.15) and raises ValueError for any other name. Both are `guarded` (the change relays out the open views,
so it runs on the main thread). There is no settings pointer in the module: `SettingsController` listens to `FontManager::onUiFontChanged`
and, when the scale is one of the three sizes and not the one in its settings, records it and saves, so a script's choice is kept like the
dialog's. Without an editor (curvyCli) the scale changes for the process only. Not an undo step.

Tests: `ScriptModule.theUiTextSizeIsReadAndSetByName`, `SettingsControllerTest.aTextSizeAScriptSetsIsKeptInTheSettingsAndSaved`.

## Input strokes: `curvy.input`

`bindInput` in `src/scripting/scriptinput.cpp` builds the submodule `curvy.input` (registered in `sys.modules` like `curvy.commands`). Everything in it is a
plain copy that touches no document, so none of it needs the lifetime guard; only `assets` and `process` are wrapped with `guarded()` because they
read the process-global asset library and create nodes.

| Name | What it is |
|---|---|
| `Stroke` | `ScriptStroke { StrokeData data; GeometryHandle processed; }`. `Stroke.from_arrays(x, y, t=None, pressure=None, tilt_x=None, tilt_y=None, twist=None)`, `len`, `duration`, `length`, `pen`, `processed`, `attributes()` (every point attribute as a float32 NumPy array). Before `process()` the attributes are the recorder's (`InputAttributePipeline::standard()`); after it, the asset's output (which can have other points and extra attributes). |
| `attributes()` | The attributes a recorded stroke carries, as `(name, unit, description)`. |
| `assets()` | The installed input assets (category `Input`, first input is the stroke) as `InputAsset(name, label, version, source)`. |
| `process(stroke, asset="")` | Runs the raw samples through an instance of the asset on a scratch `Network` and returns a new `Stroke`; no asset: just the standard attributes. `ValueError` for an asset that is not installed or fewer than two samples. |
| `Object.add_stroke(stroke, asset="", width=2, fill, name)` | Adds the stroke through `SketchDocument::addStroke` (one undo step, like every script call): a round nib scaled by `w`. With an asset the **raw** samples go in with an instance of it in the graph; with none, a processed stroke goes in as it came out. |

`curvy.input.test_strokes()` lists the made-up strokes of the library's test strip and `curvy.input.test_stroke(name)` returns one as a `Stroke` (`teststrokes::make`; `ValueError` for an unknown name); both are wrapped with `guarded()` like `process`.

### Library operations

The library graph (`LibraryDocument`) is owned by the workspace window, so a script does not edit it. What scripts can do reaches the same
files and the same registry through `userassetlibrary` (free functions that take the network and node, or the asset name, so no window is
needed). They find the folders through `userassetlibrary::setFolders`, which the workspace calls at startup (a headless run has none and gets a
`RuntimeError`); tests set it themselves.

| Name | What it is |
|---|---|
| `doc.assets.publish_input(node, name="")` | Publishes a subnet of the document as an input asset (`userassetlibrary::publish`: writes `<name>.asset.json` into the library folder, registers it, version one above the registered one). Returns the name. Not undoable (the document is not changed). `ValueError` for a node that is not a subnet, a bad name or an asset without an input. |
| `doc.assets.revert_input(node, name)` | `userassetlibrary::revert`: puts the registered definition back into the subnet. One undo step. |
| `doc.assets.stroke_asset(node)` | `SketchDocument::strokeAssetOf`: the asset a stroke's chain uses (give it any node of the chain, such as the one `add_stroke` returned or the `geometry` node a canvas selection picks), or `''`. `doc.assets.update_instances(name)` is `reprocessStrokes`: it rebuilds the strokes made with an older version, one undo step. |
| `curvy.input.library.folder()` | The user library folder. |
| `curvy.input.library.duplicate(asset, new_name)` | `userassetlibrary::duplicate`: a new asset file with version 1. `ValueError` when the asset is not installed or the new name is taken or invalid. |
| `curvy.input.library.restore_default(asset)` | Copies the shipped file over the user's copy and installs it. `ValueError` when no shipped asset has that name. |

`library.folder`, `duplicate` and `restore_default` are wrapped with `guarded()` like `assets` and `process`; `publish_input` and `revert_input` live
on `ScriptAssets`, which already holds the `DocumentGuard`.
