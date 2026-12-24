# Artboards plan (EX-03)

Status: decided 2026-12-21 (section 6). **EX-20 to EX-23 (2026-12-22) and EX-25, EX-26 (2026-12-23) are built**, see "As built" there. Written against curvy `v2` at
`ea9a153` (SVG and PDF read and write done, FF-03 to FF-10). A working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session. Tracker rows EX-20 to EX-26 (section 8).
Updated 2026-12-21 with the owner's camera idea (section 2, EX-25).
Earlier design: `docs/mockups/artboards.html` (v1 era, its "How it works" and "What this means for the graph" sections); this plan keeps
its model and adapts it to v2's graph.

## 1. Why now

- A v2 document has **one page**, held as parameters of the root render node (`pageWidth`, `pageHeight`, the background colour), and the
  canvas clips to it.
- A multi-page PDF imports as layers "Page N" side by side (FF-09, decision 7), and only the first is visible.
- PDF export writes one page (FF-10); SVG export writes one view of the page.
- Print and screen work (a poster, its icon and its banner in one file) needs several boards.

## 2. The model (from the mockup, adapted)

- **Artboards are crops; artwork is shared.** All artwork lives on one canvas (the layers, groups and shapes as today). An artboard is a
  named rectangle that decides what an export or a render contains. Artwork can overhang an artboard and is cut off in its export.
- **An artboard is a graph node** (`curvyArtboard`, in the root network, beside the render node): name (its label), x, y, width, height,
  background colour (transparent allowed), bleed. Its parameters are ordinary parameters: keyable, scrubbable, driven by expressions and
  animation layers, so **an animated artboard is a camera move** for renders. The order of the artboard nodes (a list the document keeps,
  like layer order) is the page order of a PDF.
- **The page becomes the active artboard.** Every document has at least one artboard; "the page" in today's code (`pageWidth`,
  `setPageSize`, `pageColor`, the canvas page, the thumbnail, a render) means the active artboard. The render node's page parameters move
  to the artboards; the render node renders an artboard (a parameter naming it; the active one by default).
- **Cameras look at artboards** (owner, 2026-12-21). A camera is its own graph node (`curvyCamera`): pointed at one artboard, it frames
  any part of it, a rectangle given by a centre, a zoom and a rotation in the artboard's space, and its output is a picture of a fixed
  size and aspect (the render's). All of it is keyable, layerable and expression-driven, so pans, zooms, push-ins, a slow turn, a shake
  (`sin($T*...)`) or following a character (`worldx("/Layer1/hero")`) are ordinary animation. Artboards stay still compositions (what an
  export prints); the camera is what a render or an animated export films. An artboard rendered without a camera is a camera that frames
  it exactly.
- **Artboards do not own artwork.** Moving an artboard can take the artwork whose centre is inside it (an editing convenience that moves
  those items' transforms through ED-06's path, one undo step), switched on by default (decision 4).

## 3. Rules

`CLAUDE.md`, checkViewOwnership; state each new class's base and owner before writing it; every change one undo step, refused with a
message when it cannot apply, reachable from Python; no compatibility work (file version bump to 5; samples rebuilt).

## 4. Steps

### EX-20 Artboards in the document

- `curvyArtboard` node type (curvy, like `curvyRender`), its parameters tagged as lengths; description and catalogue entry (hidden from
  the Add node ring: artboards are made by the artboard commands).
- `SketchDocument`: `artboards()` (in page order), `addArtboard(rect, name)`, `removeArtboard` (refused for the last one),
  `renameArtboard`, `reorderArtboards`, `setArtboardRect`, `setArtboardBackground`, `setArtboardBleed`, `activeArtboard` /
  `setActiveArtboard` (kept with the view, not an undo step). Each change one undo step.
- Today's page API keeps its names and means the active artboard: `pageWidth` / `pageHeight` / `setPageSize` / `pageColor` /
  `setPageColor`, so existing callers (Document panel, New document, imports, exports, thumbnails, RenderJob) keep working. The render
  node's page parameters go; it reads the artboard it renders.
- A new document has one artboard at 0, 0 with the size the New document dialog gives (today's page). Files: version 5; the samples and
  test files rebuilt (their page becomes the one artboard).
- Python: `doc.artboards`, `doc.add_artboard(...)`, `Artboard` objects with name, rect, background, bleed, `doc.active_artboard`.
- Tests: add / remove / rename / reorder / rect / background / bleed with undo; the last one refused; page API follows the active one;
  a keyed artboard rect moves over time; save and load; RenderJob renders the active artboard.

**As built (2026-12-22):**

- `ArtboardNode` and the `artboards::` functions on a network: `document/artboardnode.h`; the document's operations:
  `src/document/sketchartboards.cpp`. Parameters `x y width height bgR bgG bgB bgAlpha bleed`. The page order is in a tag `order:<n>`,
  the name people see in the `label:` tag, as objects have it. Pasting or adding an artboard inside a layer is refused, and so is
  deleting all of them.
- The render node has a string parameter `artboard`, a node name, used by a render to disk only: empty is the active one, and a name
  that is not there stops the render with a message. A rename follows. EX-25's Source takes its place. The canvas shows them all
  (EX-21).
- The document tells every root render node which artboards there are and which is active (view state, not saved in the node). The render
  node names the artboards it reads through jitnodes' new `Node::readNodes`, so an edit, a key, the time or a rename of it redraws the page.
- The active artboard is saved in the file's `view` (`activeArtboard`, a node id) when it is not the first. Undoing the removal of the
  active artboard brings it back, but the first one stays active.
- The SVG and the PDF take the active artboard's own area (the snapshot the first one's, EX-21), also when it is not at 0, 0; the PDF page starts at its corner.
- Keying an artboard's width or height changes the size of the pictures from frame to frame; keying x and y is the camera move.
- Left for later steps: the timeline has no row for an artboard's keys (the Node panel and the graph view key them).

### EX-21 The canvas shows the artboards

- The canvas draws the pasteboard (`bgCanvas`), every artboard (its background, a thin outline, its name above it, the bleed as a dashed
  outline), and **artwork everywhere** (not clipped to the page any more); the active artboard's outline is the accent colour.
- View: Fit artboard (the active one), Fit all (`0`, as today's fit), Next / previous artboard (keys from the mockup if free).
- Thumbnail and recent-documents snapshot: the first artboard.
- Snapping: artboard edges and centres are snap targets.
- Tests and GUI: a document with three artboards draws all three; overhanging artwork shows outside; fit commands.

**As built (2026-12-22):**

- With a view (the canvas) `RenderNode` draws every artboard's background in page order and the artwork over them, unclipped. Without one
  (a render to disk, an export, the snapshot) it still draws one artboard, clipped to it. `CanvasView` adds each artboard's outline, name
  and dashed bleed. Artwork outside the artboards can be picked too.
- Overlapping artboards: the last in page order is on top (`SketchDocument::artboardAt`). A press over any artboard opens the Create ring (since EX-22 the Artboard ring over the selected one, a name, or with the Artboard tool).
- `view.fitPage` keeps its id and is titled "Fit artboard" (View ring A); `view.fitAll` "Fit all artboards" has the ring's 0;
  `view.nextArtboard` / `view.previousArtboard` are Page Down / Page Up on the canvas (the mockup names no keys), go round, make the
  artboard active and fit it. All four are in the View menu. A document without a saved view still opens with its active artboard fitted.
  Another artboard becoming active does not move the view by itself.
- The snapshot (thumbnails, recent documents) is the first artboard, whichever is active.
- Snapping: corners, side midpoints and the centre of every artboard, its edges, lining up with its edges and centre, and ray crossings; one
  flag, `SnapOptions::artboards` (Snap card "Artboards", setting `snapArtboards`, Python `SnapOptions.artboards`), on by default. It does
  not depend on the trace layer being visible.
- **Rulers and guides:** the rulers read zero at the active artboard's top left plus `rulerOrigin` (`SketchDocument::rulerZero`), so they
  follow the active artboard. A guide's position stays in document points: another active artboard, or moving one, leaves it in place.
- Tests: `test_artboards`, `test_canvasrender`, `test_snapper`, `test_view`, `test_rulers`; GUI `tests/gui/test_curvy_artboards.py`.

### EX-22 The Artboard tool and editing

- `tool.artboard` made real (the toolbox's Artboard button; key from the mockup's O, checked against the key map): drag on the pasteboard
  to create, drag an artboard to move it (with its artwork when the switch is on; Alt-drag duplicates it, with its artwork), handles to
  resize, edges snap to other artboards, Shift keeps proportions, Esc cancels, the readout as other tools.
- Select tool: clicking an artboard's empty area (no artwork under the pointer) or its name picks the artboard (Object mode) and
  makes it active; its parameters show in the Node / Transform panel and the scrub chip (W / H as in the mockup's hold-key size).
- Rings: the document ring's New artboard slot (`doc.newArtboard`) opens a ring of sizes (Letter, A4, Full HD, Square 1080, Same size,
  Custom) placed at the pointer; over an artboard, an Artboard ring (Export, Fit to art, Duplicate, Rename, Orientation, Background,
  Delete) as the mockup.
- Document panel: an Artboards list (name, size, order by drag, the active one marked), the "artwork moves with its artboard" switch.
- Tests and GUI: create, move with and without artwork, duplicate, resize, rename, reorder, delete, undo each.

**As built (2026-12-22)**

- Document: `ArtboardSession` (live move and resize, one undo step), `artworkOn`, `moveArtboard`, `duplicateArtboard`, `fitArtboardToArt`,
  `turnArtboard`, `freeArtboardPlace`, `onActiveArtboardChanged`; Python `Artboard.artwork`, `move`, `duplicate`, `fit_to_art`, `turn`.
- What goes with an artboard is the items directly in the layers (a group as a whole) whose middle is on it at the current time. Locked
  ones stay. A place driven by an expression refuses the move.
- `ArtboardTool` (key O) and the Select tool share `ArtboardDrag`. The Select tool moves an artboard only by its name; a click on an
  empty part selects it in Object mode only, because in Local mode (Draw) that click clears the selection. It draws no resize handles.
- The switch is the setting `artboardsMoveArtwork` (command `artboard.moveArtwork`), on by default: Document panel and tool options. It
  also decides whether a duplicate takes the artwork.
- Rings: `ring.artboard` opens over any artboard with the Artboard tool; with another tool only on a name or on the selected artboard,
  so the Create ring still opens over the others (its hub also leads there). Export is dimmed until EX-24. `ring.newArtboard`
  centres the new one where the Document ring opened and moves it right past artboards in the way. Custom is the New Document dialog
  with the document's own settings disabled.
- The parameters show in the Node panel. The Transform panel is for object transforms, which an artboard does not have.
- A fitted view stays centred on what it was fitted to (`CanvasView::fittedBox_`), so it does not move while an artboard is dragged. It
  used to follow the artboards, also when a page size changed; now a fit command does that.
- Tests: `test_artboards`, `test_artboardtool`, `test_view`, `test_snapper`, `test_scriptmodule`; GUI `tests/gui/test_curvy_artboards.py`.

### EX-23 Artboards in imports, exports and renders

- PDF import: each chosen page becomes an artboard (named "Page N", side by side as today) and its artwork stays in its layer "Page N";
  replaces the decision-7 workaround (update `docs/io-plan.md`).
- PDF export: one page per artboard in page order; option `artboards` (all, or a page list like PDF import's); bleed included when set.
- SVG export: option `artboard` (the active one, default; or `each` with a file-name template `{doc}-{artboard}`, one file per artboard);
  the viewBox is the artboard (plus bleed).
- SVG import: one artboard from the SVG's size (as today's page).
- Render / RenderJob / the image export / `curvyCli --render`: the render node renders an artboard (the active one until EX-25 adds its
  Source parameter), or `--artboard <name>`.
- Python: `doc.export_file(..., artboards=...)`.
- Tests: a three-page PDF round trip keeps three pages and their sizes; SVG each-artboard export; render of a named artboard; an
  animated artboard renders a camera move.

**As built (2026-12-22)**

- Several files from one export: `Exporter::parts` names them, `writeParts` writes their texts, `FormatRegistry::exportPaths` gives the
  paths. Every file is written to a temporary one first, then all are renamed; `IoResult::files` lists them. A rename that fails part way
  leaves the files already renamed.
- File names: `{doc}` is the name typed in the save dialog, `{artboard}` the label. What a file name cannot hold becomes `_`, a name used
  twice gets `-2`. The editor asks before it replaces existing ones (`DocumentsController::askReplaceFiles`); the CLI and Python replace.
- PDF export writes every artboard by default, artwork that overhangs two artboards on both pages. The bleed enlarges the MediaBox (and
  BleedBox); the TrimBox is the artboard. PDF import does not read a TrimBox back: the page's whole size becomes the artboard.
- PDF import: the artboards are the nodes `Artboard_N`, so the layers keep the names `Page_N`; both have the label "Page N". Place still adds
  layers only.
- SVG: in a document with several artboards a file leaves out the shapes that do not reach its artboard. With one artboard everything is
  written, as before.
- Render: `RenderOverrides::artboard` (a label, else a node name), `curvyCli --artboard`, `doc.render_output(artboard=...)`. The spec's
  `curvyCli --render` does not exist: rendering is what it does without `--export`. `file.exportImage` is still a planned command (EX-24).
- The options dialog reads a list option with ranges (`1,3-5`), as the CLI does; Python takes a list of numbers.
  It grows by its title bar too (`Session::overflow(chrome)`): a `Dialog`'s bounds are its outer window, so the buttons covered the last row.
- Tests: `test_fileformat`, `test_pdf`, `test_pdfexport`, `test_svgexport`, `test_renderjob`, `test_curvycli`, `test_scriptmodule`,
  `test_documentscontroller`, `test_exportoptions`; GUI `tests/gui/test_curvy_formats.py`.

### EX-25 Cameras

- `curvyCamera` node: target artboard (a reference that follows renames), centre x / y (in the artboard's space, default its centre),
  zoom (1 = the artboard's height fills the frame; or width, decide and say which), rotation, output width / height in pixels and frame
  rate taken from the render settings (one place), and what shows outside the artboard (its background colour, the pasteboard, or
  transparent). Every parameter keyable; the AN animation layers apply.
- **No camera by default** (owner, 2026-12-21): a new document, an import and every sample have none, so Auto renders the active
  artboard and nothing about cameras shows until one is added. Cameras are an animation option: `camera.add` ("New camera", in the
  Animate workspace's rings and menus and the View menu) aims a new camera at the active artboard, framing it exactly; removing the last
  camera returns renders to the artboard.
- `SketchDocument`: add / remove / rename cameras, `activeCamera` (none when there are none), Python (`doc.cameras`,
  `doc.add_camera(artboard, ...)`), undo.
- The render node gets a **Source** parameter (owner, 2026-12-21): **Auto** (default: the active camera if the document has one, else the
  active artboard framed exactly), a named camera, or a named artboard. Several render nodes may each have their own source (a camera
  animation and a still of an artboard). Renders, RenderJob, the image and animation exports and the CLI follow it; the CLI overrides it
  with `--camera <name>` or `--artboard <name>` (neither: the render node's own source).
- Canvas: the camera's frame drawn over its artboard (outline, a corner mark for up, its name), a **Camera view** (the canvas shows what
  the camera sees at the current frame, Numpad 0 or a View menu item; leaving it returns to the normal view), and the Select tool moves,
  scales (zoom) and turns the frame with handles in Object mode, like any object, through the keying path. The scrub chip holds
  Zoom, Rotation and the centre.
- The timeline shows a camera's channels like an object's; the Animate workspace's layout gets a small camera preview (or the Camera view
  toggle in the timeline bar: decide with a mockup).
- Tests: a camera framing part of an artboard renders that part at the output size; keyed pan / zoom / rotation over frames; a camera
  following a shape with worldx; Camera view matches a render; undo of each change.
- Built so EX-26 fits: the camera's framing is computed in one place (a function from the camera's parameters and a layer's depth to
  that layer's view transform), with depth 0 meaning "on the artboard plane" so EX-25 is EX-26 with every layer at depth 0.
- Later rows, not here: several cameras with cuts over time (a camera switcher), motion blur from camera movement, lens effects.

**As built (2026-12-23)** (mockup `docs/mockups/camera.html`; the owner chose look B, the timeline bar button and the Preview panel):

- Zoom 1 fits the whole artboard into the picture, whichever side is the tighter. Output width and height are the render node's
  (`outputWidth`, `outputHeight`; 0 follows from the other and the artboard). Off the artboard: its background, the pasteboard's grey or
  transparent; artwork there is drawn whichever it is.
- `cameras::view(camera, width, height, depth)` is the one place the framing is worked out; a depth other than 0 throws until EX-26.
- The frame: grey when not selected; the selected one in the Object-mode colour, with everything outside it dimmed. A click on the edge or
  the name selects it, a click inside picks artwork. Handles in Object mode only. The name is raised where it would cover another's.
- Camera view: `0` (newui does not tell Numpad 0 from the top row's), View menu, View and Timeline rows rings, the timeline bar. No
  editing in it; the ring opened there is the Document ring. It is not saved.
- The Preview panel shows the active camera's picture. The timeline has a row per camera, and one per artboard that has keys (left from
  EX-20). K and Shift+K key a selected camera's centre, zoom and rotation.
- Limits: a sprite (splat) longer than wide keeps its own direction when the camera is turned; a `source` that names nothing stops the
  render with a message; an artboard a camera looks at cannot be deleted; a camera cannot be copied or duplicated.
- `SketchDocument::itemOf` no longer takes an artboard or a camera for an item of artwork: Cut used to remove a selected artboard without
  copying it.
- The timeline catches up when a script is done (`TimelineController::documentChanged`): what a script did to the graph used to show in its
  rows only after the next change.

### EX-26 Multiplane camera (2.5D)

The owner's aim for cameras (2026-12-21): depth and parallax, the classic multiplane camera.

- **Depth per layer:** layers (and groups, so a layer can hold planes) get a `depth` parameter, keyable like any other: 0 is the artboard
  plane, positive is farther away, negative nearer. Shapes take their object's depth.
- **The camera** gains a distance from the artboard plane (z) and a focal length (or field of view), keyable; it still looks straight
  ahead at the artboard (no tilt). Moving the camera in z pushes in or pulls out; panning it makes near layers slide faster than far ones.
- **Each plane is moved and scaled by its depth** (a pinhole camera looking straight ahead: scale = focal / (camera distance + depth),
  and the pan scaled the same way), so every layer stays an exact vector and the work reuses the object transforms. A plane behind the
  camera, or at the camera, is not drawn.
- **Canvas:** in Camera view the canvas shows the parallax as the render does; in the normal view the art stays flat (as drawn), with an
  option to show the parallax at the current frame. A side view (a small panel showing the planes from the side, the camera and its field
  of view, depths draggable), as Moho and Harmony offer: decide with a mockup.
- **Artboards** keep printing flat (depth ignored) in SVG / PDF exports; only renders through a camera use depth.
- **Tests:** two layers at different depths move by different amounts under a pan; a push-in scales near layers more; depth 0 matches
  EX-25 exactly; keyed depth over time; a plane behind the camera is not drawn; Camera view matches a render.
- Left out: tilting the camera (perspective of the planes: curves would need re-sampling), depth of field blur (a later effect).

**As built (2026-12-23):** the document, renders, Camera view and the Preview panel, Python, the Side view panel and Show parallax. Tests:
`tests/test_cameradepth.cpp`, `tests/test_sideview.cpp`, `tests/gui/test_curvy_sideview.py`. The owner's answers to
`docs/mockups/cameraDepth.html`: 1 side view B (the drawing plus a list), 2 Show parallax as proposed, 3 layer order, 4 "keep size" later.

- `depth` on every object, in points, counted from the object it is in: a group's adds to its layer's. A shape object has one too, as it
  has an opacity.
- A camera's `distance` and `focal`, both 1000 points by default and at least 1. A plane is seen at zoom x focal / (distance + depth), so
  depth 0 with the defaults is EX-25 to the last bit. The camera's frame on the canvas is what it sees of the artboard's plane. K keys both
  with the framing.
- A plane nearer than 0.01 points or behind the camera is not drawn, by either renderer.
- What is in front follows the layer order, whatever the depths are (question 3 of the mockup).
- **Show parallax** (`camera.parallax`; View menu, the panel's button): off by default, not saved. While it shows, artwork cannot be picked
  or edited; the Select tool still moves the camera's frame (Object mode). Camera view goes before it; both end with the last camera.
- **Side view panel** (`sideView`, only while the document has a camera, starts collapsed; mockup `docs/mockups/sideViewPanel.html`): the
  drawing drags a plane's depth, the camera and the edge of its field of view, each drag one undo step, and a key at the current time when
  the number is animated. A plane within 5 pixels of the artboard goes onto it (Ctrl: no snapping), Shift takes steps ten times as big, a
  click selects the layer. The list has the camera's distance and focal length and the depth of every layer and group, with key diamonds,
  to scrub or type; at most 200 rows. What the camera does not see is struck out.
- Later: "keep size" (a drag that changes the depth and scales the layer so that it looks the same through the camera; question 4).

### EX-24 The export card (later)

The mockup's export card (`file.exportArtboards`): output rows (format, scale, quality, transparent), a name template, a set of artboards
or objects, one click exports all. Plan it when the formats it needs (PNG / JPEG / WebP writers as `Exporter`s) exist.

## 5. Order

EX-20, EX-21, EX-22, EX-23, EX-25 (cameras need artboards on the canvas and the render path from EX-23), EX-26; EX-24 later. EX-20 changes
what "the page" means everywhere, so it runs every test and GUI test.

## 6. Decisions

**Decided by the owner, 2026-12-21: all as recommended, and 7 as written.** So: 1 crops on shared artwork; 2 graph nodes, keyable; 3 the
page is the active artboard and the render node renders an artboard; 4 moving an artboard takes the artwork whose centre is inside, the
switch on by default; 5 the canvas stops clipping (EX-21); 6 the Artboard tool on O if it is free; 7 cameras: none by default, 2.5D
(EX-26), no tilt, may look past the artboard's edge (what shows there is a camera setting), zoom 1 fits the whole artboard inside the
frame, several cameras with one active. The questions as they were put:

1. **Crops on shared artwork** (Illustrator) rather than frames that contain their artwork (Figma). The mockup's model. Recommended: crops.
2. **Artboards are graph nodes**, keyable, rather than a list of rectangles in the document's setup. Recommended: nodes. With cameras
   (decision 7) an artboard normally stays still and the camera moves; keying an artboard stays possible.
3. **"The page" means the active artboard**: today's page calls keep their names; the render node renders an artboard. Recommended: yes.
4. **Moving an artboard takes the artwork whose centre is inside it**, with a switch to turn that off. Recommended: on by default.
5. **The canvas stops clipping to the page:** artwork outside every artboard shows on the pasteboard (Illustrator does; it is how
   overhangs are seen and edited). Recommended: yes.
6. **The Artboard tool's key:** O (the mockup's), if free. Recommended: O.
7. **Cameras** (owner's idea, 2026-12-21): a camera node points at one artboard and frames any part of it (centre, zoom, rotation),
   keyable; renders and animated exports film through a camera; artboards stay what static exports print. Open questions for EX-25:
   whether a camera may look past its artboard's edge (recommended: yes, showing the artboard's background, the pasteboard or nothing,
   as a camera setting), whether zoom 1 fits the artboard's height or width (recommended: fits the whole artboard inside the frame),
   and whether a document may have several cameras (recommended: yes, one active; cuts between them later). Decided by the owner: a
   document has **no camera by default**; cameras are added when animating. Cameras are **2.5D** (EX-26): layers at depths and a camera
   that moves through them, looking straight ahead; no tilt.

## 7. Not in this plan

Slices (export regions that are not artboards), colour profiles, artboard presets editing, per-artboard guides, the export card (EX-24).

## 8. Tracker

Run `nextId EX` first (EX-20 on 2026-12-21); no `""` arguments.

```
python tools/projectTracker.py set EX-03 --status "In Progress" --appendNotes "2026-12-21: planned in docs/artboards-plan.md (EX-20 to EX-26)."
python tools/projectTracker.py add --id EX-20 --area "Export & files" --item "Artboards in the document: curvyArtboard nodes (keyable), page = active artboard, file version 5, Python (docs/artboards-plan.md)" --status "Not Started" --notes "2026-12-21: planned."
python tools/projectTracker.py add --id EX-21 --area "Export & files" --item "Canvas draws the artboards and the pasteboard; artwork not clipped; fit and next / previous artboard" --status "Not Started" --notes "2026-12-21: planned."
python tools/projectTracker.py add --id EX-22 --area "Export & files" --item "Artboard tool, picking artboards with Select, artboard rings, Artboards list in the Document panel" --status "Not Started" --notes "2026-12-21: planned."
python tools/projectTracker.py add --id EX-23 --area "Export & files" --item "Artboards in PDF import and export, SVG export per artboard, renders of a named artboard" --status "Not Started" --notes "2026-12-21: planned."
python tools/projectTracker.py add --id EX-25 --area "Export & files" --item "Cameras: an animatable camera node aimed at an artboard (centre, zoom, rotation), renders through a camera, Camera view on the canvas" --status "Not Started" --notes "2026-12-21: planned (owner's idea)."
python tools/projectTracker.py add --id EX-26 --area "Export & files" --item "Multiplane camera (2.5D): a keyable depth per layer, camera distance and focal length, parallax; each plane moved and scaled by its depth; no tilt" --status "Not Started" --notes "2026-12-21: planned (owner chose 2.5D)."
python tools/projectTracker.py add --id EX-24 --area "Export & files" --item "Export card: output rows, name template, artboards or objects (mockup artboards.html)" --status "Not Started" --notes "2026-12-21: planned, later."
```
