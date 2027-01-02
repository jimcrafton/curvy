# Curvy v2: architecture

State of 2026-12-08, written from the code. How the editor is put together and how an edit travels from a tool to the screen. The v1
description (an object list mirrored into nodes) is in `archive/architecture-v1.md`; none of it applies any more.

## 1. The big picture

Curvy is a node-based 2D vector editor. **The graph is the document**: a `jitnodes::Network` holds every layer, group and shape, is what
is saved, what undo restores and what the canvas draws (by cooking it). There is no second object list kept in step with it.

A few things a document holds are not nodes: the colour mode and units, guides, the trace layer, palettes, and the frame and
work ranges (`include/curvy/document/sketchdocument.h`).

## 2. Layers of the code

Headers under `include/curvy/<layer>/`, sources under `src/<layer>/`; a file includes its own layer and the ones before it, never one
after (`tools/checkViewOwnership.py`, rule `layers`, fails the build otherwise). Each `src/<layer>/CLAUDE.md` says what belongs there.

| Layer | What is in it |
| --- | --- |
| `base` | Plain values and functions: units, colour spaces, curve fitting, rulers, UTF-8, a background task. No newui views. |
| `document` | The document and what it is made of: `GraphDocument`, `SketchDocument`, the node types, selection, swatches, the trace layer, snapping, render jobs. |
| `services` | What the editor keeps besides the document: commands and key map, settings, tasks, messages. Fires Delegates, never calls the UI. |
| `scripting` | The `curvy` Python module and `ScriptConsole`; reaches the editor only through the hosts in `scriptmodule.h`. |
| `ui/<feature>` | Views and controllers, one folder per feature (`workspace`, `canvas`, `widgets`, `tools`, `graph`, `panels`, `swatches`, `timeline`, `assets`, `scripting`, `dialogs`). |
| `app` | `main` and the headless `curvyCli`. |

`3rdparty/newui` is the UI toolkit (views, controllers, Delegates, undo stack, Blend2D drawing; another Blend2D can be built in with `NEWUI_BLEND2D_DIR`, see "Using another Blend2D" in newui's README and `docs/building.md`); `3rdparty/jitnodes` is the node engine
(networks, subnets, snapshots, cooking).

## 3. The document

- `GraphDocument` (`graphdocument.h`) is a `newui::Document` that owns the `jitnodes::Network` and the one `newui::UndoStack`. It knows
  nothing of sketch node types.
- `SketchDocument : GraphDocument` adds the page, colour mode, units, guides, palettes, the trace layer and the timeline ranges, and the
  operations the tools and scripts use (`addLayer`, `addGroup`, `moveGroup`, `ungroup`, `addPath`, `addShape`, `addStroke`, ...).
- **Artboards** (EX-20, `docs/artboards-plan.md`) are `curvyArtboard` nodes of the root network (`ArtboardNode`, `artboardnode.h`; the
  document's operations in `sketchartboards.cpp`): a rectangle, a background and a bleed as ordinary keyable parameters, wired to nothing.
  There is always at least one. **"The page" is the active artboard** at the current time (`pageRect`, `pageWidth`, `setPageSize`,
  `pageColor`, `onPage`): it need not start at 0, 0, so code that draws or hit-tests the page uses `pageRect()`; `artboardAt` finds the
  artboard at any point. The active artboard is view state: saved in the file's `view`, no undo step. The rulers read zero at its top left
  plus `rulerOrigin` (`rulerZero()`); guides are kept in document points and stay when another becomes active. A graph with nothing but artboards is an empty document (`graphIsEmpty`).
  Moving one (EX-22) is an `ArtboardSession`: its rectangle and, when asked, the items `artworkOn` gives, each by its own transform
  (`ItemTransformSession`), previewed live and committed as one undo step; `moveArtboard`, `duplicateArtboard` and the tools' `ArtboardDrag`
  use it. `ArtboardsController` has the `artboard.*` commands and serves the Document panel's `ArtboardList`.
- **Cameras** (EX-25) are `curvyCamera` nodes of the root network (`CameraNode`, `cameranode.h`; the document's operations in
  `sketchcameras.cpp`): the artboard looked at (a node name that follows renames), centre in points from its top left, zoom (1 fits the
  whole artboard into the picture), rotation, and what fills the picture off the artboard. A document has none until one is added. The
  framing is worked out in one place, `cameras::view(camera, width, height, depth)`. An artboard a camera looks at
  cannot be removed. **Depth** (EX-26): objects have a `depth` (points behind the artboard's plane, counted from the object they are in),
  cameras a `distance` and a `focal` length. `ObjectNode::cook` adds a depth that is not 0 to its points' `plane.depth` attribute; only
  `cameras::parallax` reads it. That gives the artwork as the camera sees it on the artboard's plane (points, stroke widths and sprite
  radii scaled, what is at or behind the camera left out), and everything through a camera draws and picks that geometry; the canvas (unless Show parallax is on), the
  exports and a render of an artboard use the artwork as it is. What is in front follows the layer order, not the depth. `activeCamera` is view state like `activeArtboard` (saved as `view.activeCamera` when it is not the first).
  `CameraSession` previews a pan, zoom or turn and commits it as one undo step; `CameraPicture` keeps the picture a camera sees now.
  In the UI: `CamerasController` has the `camera.*` commands; `CanvasView::cameraFrames` lays the frames out (`cameraframe.h` hits and
  paints them); the Select tool selects one by its edge or name and drags it with `CameraDrag`, in Object mode only. **Camera view**
  (`CanvasView::setCameraView`) paints the active camera's `CameraPicture` instead of the document; `CanvasInputController` then keeps
  presses, moves and keys from the tools (but one with `Tool::worksInCameraView`, the Focus tool), and commands on the selection are disabled (`canEditSelection`). It ends with the last camera
  and with `setDocument`. The Preview panel shows the active camera's picture in the box of its artboard (`PreviewView::toView`). The
  timeline has a row per camera and per artboard with keys (`TimelineRowKind::Camera`, `Artboard`), before the layers.
  **Show parallax** (`CanvasView::setParallax`, `camera.parallax`, view state, off by default) draws `cameras::parallax` in the normal view:
  `shownArtwork()` is what the canvas paints, and `canEditArtwork()` is false, so nothing is picked and the tools get no presses except
  `SelectTool::pressCamera`; commands on the selection work only for a selected camera. It ends as Camera view does, which goes before it.
  The **Side view panel** (`SideViewPanel`, shown while there is a camera) has a drawing of the planes from the side (`SideView`: drags a
  plane's depth, the camera's distance, the focal length, the focus; shows where the haze starts and tints the planes with it) and a list of the same numbers. Both read `depthPlanes(document)` and change
  one number through a `FloatSession` (live, then one undo step; keys an animated one at the current time).
- **Image effects** (EX-27, `docs/image-effects-plan.md`): the picture goes render node -> image nodes (jitnodes `ImageNode`, linear float)
  -> image display node (`Network::imageDisplayNode`, tagged `document:image`). The graph is the only store: `imagechain::of` reads the chain
  from the wires each time. `SketchDocument::addImageEffect` / `removeImageEffect` / `moveImageEffect` / `setImageDisplay` edit it, one undo
  step each; image outputs at the old end follow the new one, one wired elsewhere stays; deleting an effect in the graph view joins its
  neighbours too (`mendBeforeRemoval`). `CameraPicture` (Camera view and the Preview panel) draws with the render node (stage 1), sends the
  result through `imagechain::apply` (stages 2 and 4, no Blend2D) and only then makes dithered 8-bit sRGB of it
  (`FloatImage::toArgb8Dithered`, stage 5). A picture no effect changes stays the renderer's own. The normal canvas view never shows effects.
  The render node's highlight boost (EX-29) is applied when its 8-bit picture is read as float (`BlendRenderResult::readFloatPixels`, stage 2).
  **Stage 1 has two renderers** (EX-34): `RenderNode` draws into 8-bit pixels or, built with a Blend2D that has them (`NEWUI_BLEND2D_FLOAT`,
  `docs/building.md`), into floats. The painter is the same: `ArtworkPainter::styleFor` gives the colour as the target takes it, sRGB-encoded in
  both, and only the float one keeps light above white (`intensity` of a fill or stroke). `RenderPixels` says which: the render node's
  `renderer` for a render to disk; for Camera view and the Preview panel `EffectsController`, 8-bit while the time or the document changes and
  what the render node says 200 ms after, unless Settings says always 8-bit (`viewRenderer`). The normal canvas view is always 8-bit.
  **Planes** (EX-30, EX-31): with haze on the camera, its aperture open or a `brightness` on an object (the points' `plane.brightness`, added by `ObjectNode::cook` as
  `plane.depth` is), `renderCamera` draws a picture per run of shapes with one look (`PlanePictures` in `rendernode.cpp`, stage 1) and
  `planecompositor::putTogether` (stages 2 and 3, no Blend2D) hazes, brightens, blurs (`CameraFocus`, jitnodes `apertureBlur`) and stacks them in linear light, blend modes in sRGB-encoded
  float, giving a `FloatImageResult`. When nothing changes a plane it is one pass and a `BlendRenderResult`.
  **Lights** (EX-32): a light is a shape object whose chain is one `LightNode` (`lightnode.h`, a keyed primitive of one point, so no painter or
  writer draws it). `SceneLights` finds where the camera sees each and how much of it the shapes and planes in front hide; the render node puts
  that on its result (`RenderResult::lights`, handed on by every `ImageNode`), and `FlareNode` draws around them. The canvas shows them itself
  (`CanvasView::shownLights`, `lightglyph`); in Camera view the Select tool drags them (`LightDrag`).
  **Text** (TX-11, docs/text-plan.md): a text is a shape object whose chain is `TextNode`, `GlyphsNode` (`textnode.h`) and its look. The Text node
  makes one point per glyph with its attributes (`textattribs`), the Glyphs node the outlines, a shape of its own for each glyph with the key
  `...#g<n>`, so hit testing, painting and every writer see plain shapes. Layout is `layoutText` (`textlayout.h`): lines shaped by newui's `shapeLine`
  (HarfBuzz, fallback faces) and kept per string, face, kerning and ligatures, for any size; outlines are kept per face and glyph. A kerning override is
  the `kern` of the glyph after the gap, and the Glyphs node moves the rest of the line by it, so a node between the two may change it as it may
  `shift`, `rotate`, `scale` and `opacity`. A font that is not installed is drawn in the UI font and marked in the Outline (`SketchDocument::missingFonts`).
  Shaped lines and outlines are kept up to 64 and 32 MB, the least recently used going first (`base/lrucache.h`).
  **Texts nobody has seen** (TX-19, `sketchunseen.cpp`): after an import or a load a Glyphs node makes one box per line (`GlyphsNode::setBoxes`),
  with the first letter's shape key, and `SketchDocument` remembers which. `artworkIn(area)` gives outlines to those that reach into an area
  and `artworkOf(nodes)` to those of some nodes; `artwork()` and `cook()` to all they cook. The canvas and its tools use `CanvasView::artwork()`
  (the view and as far again around it), so a page is outlined when it is shown. It is no edit: nothing is logged as touched, saved or undone.
  Copies of a node make outlines, so exports, renders and the clipboard need nothing. Code that cooks the document's network itself calls
  `showTexts()` first. A text with a node after it that works on points (anything but looks, transforms and merges) is always outlined.
  **Many shapes**: a context made with `ArtworkPainter::contextFor` paints on worker threads when the drawing has more than 1,000 primitives, and the painter
  collects effects and builds paths on its own pool; the pixels are those of one thread.
  **Drawing letters**: `ArtworkPainter` fills the letters of one text as one path when they share an opaque fill and have no stroke, and skips shapes outside
  the picture before it makes their paths.
  Area text (TX-12) wraps the shaped paragraph in the node's box (`TextLayout::lines`, `overflows`); `TextCarets` (`textcaret.h`) gives the caret,
  selection and hit places from the same layout, and `SketchDocument::textAt`, `textToDocument` and `setTextBoxLive` are what the tools use.
  Variable fonts (TX-14): the outlines of a face at other axis values come from HarfBuzz (`newui::addGlyphOutline`, `ShapingOptions::axes`), as
  Blend2D does not apply them; such a face is named `family@wght:700,...` in `TextLayout::faces`. `FontsController` runs the font card (`FontCard`,
  a child of the canvas): a preview writes the Text nodes' fonts without an undo step (`setTextNodesFontLive`), keeping one puts the old fonts back
  and then makes one step. Anything else the user does (another command, a new selection, the keyboard elsewhere) cancels it.
  Text on a path (TX-15): the Text node's `kind` is Path and its `path` parameter names the curve's shape object. That is a jitnodes *node path parameter*
  (`Node::declareNodePath`): a link, so edits, keys and moves of the curve or of anything around either of them recook the text, and renames, groups,
  moves and pastes rewrite it. `textpaths::bendOf` (`textpath.h`) measures the object's outline before its looks with quiet calls on copies of its nodes, so
  it is safe while other networks cook, and gives a `TextBend`; the Text node writes each glyph's place and `turn`, straight, by the middle of its advance.
  Every transform around the text is taken off again, so it stays on the curve wherever its object goes; `ItemTransformSession` passes over path
  texts. The caret, hits and overlays go through `SketchDocument::textPlace` (`TextPlace::apply`, `back`), not `textToDocument`, which knows no
  curve. Deleting the curve detaches its texts in the same step (`mendBeforeRemoval`). `moveGroup` and `duplicateItems` relink paths as `moveItemsInto` and
  `pasteItems` do; `moveCopiesBy` leaves out a text copied with its curve, which moves with it; a text pasted where its curve is not becomes point text.
  **Animated text** (TX-17): `TextAnimatorNode` (`textanimator.h`) between Text and Glyphs changes the glyph points' columns (`textattribs`): `rotate`,
  `scale`, `opacity`, `shift`, `kern`, `tint`. Reveal is the Text node's and only writes `opacity`. The Glyphs node writes opacity and tint per letter for the
  Fill, and only then are the letters more than one path. A tint on a gradient moves the stops of that letter's own copy of it (PN-14). `SketchDocument::animateTexts` (`sketchtextanimation.cpp`) makes the presets.
  **Kerning overrides follow the text** (TX-18): `setGraphString` and `setGraphStringLive` write through `GraphDocument::writeString`, whose hook
  `mendAfterString` lets `SketchDocument` remap a Text node's `kerning` when its `text` changes, in the same undo step (`kerningAfterChange`: the common
  start and end of the two strings give the edit). `TextEditor` knows its edit exactly and hands it to `editTextLive`. A write straight to the jitnodes
  node (`n['text'] = ...`, no undo step) does not go through the document and remaps nothing. `PathTextDrag` is the Select tool's handle.
  **Motion blur** (EX-33): `motionblur::expose` (`motionblur.h`) moves the time of a copy of the graph through the camera's open shutter, draws
  each sample with `renderCamera` and averages them in linear light. `RenderJob` does it on its copy before each frame and hands the average to
  the render node (`RenderNode::setExposure`), so the image nodes run once. `MotionBlurController` does it for Camera view on a copy of its own as a
  background task (`view.previewMotionBlur`, `CanvasView::setExposure`).
  Filters shared by effects are jitnodes' `imageFilters`; an effect that reads the time says so with `dependsOnPlayhead` (grain).
  UI: `EffectsPanel` lists the chain, `EffectsController` has `view.cameraEffects` and sets `CanvasView::setEffectsDraft` (half size) while the
  time moves.
- **Shapes** are chains inside a shape object (below) on top of its layer's or group's merge: a source, then a local transform, fill and
  stroke when they have one. `addShape`, `addCircle`, `addPath`, `addStroke` (and so Freehand, the shape tools and the Python `add_*`)
  make the shape object and return the chain's last node; `itemOf(node)` gives the shape object. A bare chain wired into a merge by hand
  (the graph view, a script) is still a shape: no tool assumes the layout. The source is either a jitnodes generator (`rect`, `ellipse`, `polygon`, `star`, `circle`: a live shape, `addShape`, `shapeTypes()`),
  whose values stay parameters, or a `geometry` node holding points (a path, `addPath`, `addStroke`). `convertToPath` turns a live shape
  into a path; `drawingTarget(selection)` is the object a drawing tool adds to.
- **Layers and groups** are `curvyObject` subnets (`ObjectNode`, `objectnode.h`). The child network of each is a `merge` (the z-order of
  its contents, the child network's display node), found by its tag `object:merge`, never by a remembered id; the role is the tag
  `layer` or `group`. The object's transform is its own: jitnodes' `SubnetNode` object transform (`tx ty rot sx sy skew px py` plus the
  AN-16 offset, applied after the contents), so the object node itself is the transform node every edit, key and expression goes to,
  and the contents read it as `parent.tx`. Up to file version 3 the transform was an inner `transform` node tagged `object:xform`;
  such files are refused, not converted (no compatibility work while curvy has no users). A **shape object** (tag `shape`, DG-37 in
  `docs/object-transform-plan.md`) is a `curvyObject` with no merge: its display node is the end of the one chain it holds
  (`objecttree::addShapeObject`, `makeShape`; `validate` / `repair` keep it so). It is the item a shape is for z-order, delete,
  duplicate, copy and paste, group and ungroup; it is not a container (`objecttree::asContainer` passes it over, `asShapeObject` finds
  it), so the selection's Object, Layer and ObjectXform roles, isolation and the Outline's folders go past it to its layer or group, and
  the Outline lists it as one shape row. Moves and keys of a shape go to its local transform as before; carrying a shape into another
  parent (group, ungroup, move into) puts the carry on the shape object's own transform (`ownTransformOf`). Expressions inside it read
  its own nodes and `parent.` (the shape object); the shape object's own parameters sit in its parent's network and read the shapes
  beside it. A node inside one reads another shape's node through a jitnodes parameter path, `ch("../../circle2/circle2/radius")`
  (up out of its shape object, down into `circle2`'s); renames rewrite paths, and `duplicateItems` and `pasteItems` rewrite the paths
  and `name.param` references between items copied together so the copies read each other (one copied alone keeps reading the
  original). Absolute paths (`ch("/A/G/circle2/circle2/radius")`) and the page-position functions (`worldx("/A/G/circle2")` ...)
  come from jitnodes; a shape object's page position is its origin after its own object transform and those of the groups and layer
  around it, as `contentToDocument` gives (its local `transform` nodes move its outline, not its origin: name one to include it).
  AN-20 rewrites instead of refusing: `copyItems` writes each item's `from` (the names of the layers and groups it was in), and
  `pasteCopiedItems` relinks the pasted readers' paths from there (`jitnodes::relinkPaths`): a path to something pasted with it reads
  the copy, one to something not pasted reads the original while it exists (else it is left as written). `moveItemsInto` (so
  `groupItems`) first turns the `name.param` / `parent.param` references the move splits into paths (`splitReferencesToPaths`),
  records every path of the document, and after the paste relinks them all (`relinkMovedPaths`), its own undo step merged into the
  move's; `ungroup` does the same around the pasted contents. Only a path whose target no longer exists refuses (a path to the group
  an ungroup takes away; `parent.` and the group's own name references still refuse an ungroup). What was rewritten is fired as
  `onPathsRewritten` after the step, and the workspace logs it ("expressions").
  AN-22, picking a reference (`sketchreferences.cpp`): `parameterReference(node, param)` is the absolute `ch("/A/G/circle2/circle2/radius")`
  that Copy reference puts on the clipboard (the clipboard holds no relative path, which only means something from its reader);
  `pasteReference(reader, param, text, absolute)` turns it into a path from the reader (`jitnodes::pathBetween`, relative unless asked for
  absolute) and sets it with `setGraphExpression`, merged into one step "Paste Reference"; it returns why it refused (not a reference, not
  in this document, the parameter itself). The Node and Transform panels offer it on a number field's right-click menu
  (`showReferenceMenu`, `referencemenu.h`) and the `param.*` commands act on the field used last; the panels' `setClipboard` /
  `getClipboard` queries are asked first, as the canvas's are. A shape's local transform is named after the shape, `circle2_xform`, then
  `circle2_xform2` (`makeLocalTransform`, and `GraphDocument::defaultNodeName` for a transform added without a name inside a shape
  object), so a reference reads `circle2_xform/rot`; transforms in older files keep their `localXform<n>` names.
- The root network's merge (tag `document:merge`) holds the layers in z-order and feeds the `curvyRender` node (`rendernode.h`, tag
  `document:render`), the root's display node.
- **Addressing.** Node ids are unique only per network, so a node is a `NodeRef{scope, id}` (`noderef.h`): scope 0 is the root, every
  subnet has its own scope number. Scopes are interned by their subnet-id path and never reused, so a ref survives an undo that recreates
  its subnet. Shapes also have a stable key from their node uid (`nodeOfUid`, `shapeKeyOf`).

**Pictures** (DG-53; in PDF and SVG files: `file-formats.md`, "Pictures in PDF and SVG"). An image is a shape object whose chain starts with an `ImageNode` (`curvyImage`, `document/imagenode.h`). A `Picture`
(`document/picture.h`) is the file's bytes with its SHA-256 as its key; the `pictures` functions keep each one once for the whole process,
as long as something holds its `PictureHandle`. Decoded pixels are a cache apart, 512 MB by default, with halved levels for drawing small. The
node makes the box as an outline with columns that name the picture (`PictureColumns` reads them), and `ArtworkPainter::drawPicture` draws it
between the fill and the stroke, so transforms, planes, cameras and effects need nothing of their own. The node, and so an undo step, holds
the handle only (`Node::ownStateBytes` counts bytes no other step shares). `sketchpictures.cpp` has the document's operations and what is
saved; `native-format.md` has the file. `ImagesController` has the commands on selected images, `DocumentsController::placePictures` reads on
the worker and adds on the UI thread, `ImageSection` is the Node panel's part. An asset published to a library does not take embedded
pictures along yet.

**Symbols** (DG-55, DG-56, `sketchsymbols.cpp`). A symbol's definition is a `curvyObject` in the root network tagged `symbol` and wired to nothing, with
its items inside as a group has them, about its origin. An instance is a shape object holding one jitnodes `instance` node
(`3rdparty/jitnodes/docs/instances.md`) whose `source` is the definition's path, so its transform, opacity, blend mode, depth and place in the
stack are those of any object. The instance node follows the definition's snapshot when it cooks and its contents are neither saved nor kept by
undo, so an undo step holds what changed in the definition once, whatever the number of instances.
- *Exposed parameters:* the tag `expose:<name>=<param>` on a node in the definition; a colour is three or four of them. Each instance node has a
  spare parameter per name. One that follows holds `ch("<the definition's parameter>")` (a string: `followString`); one with anything else is
  an override. `settleGraphEdit`, which runs inside every step before it is recorded, adds and removes the spares, and says through
  `onEditNote` when an override went with its parameter.
- *Refused:* a symbol inside itself, making one of items of two parents, removing a definition that has instances in the graph view
  (`deleteSymbol` detaches them first), and copying a definition as a node.
- *Time:* the instance node's `timeMode`, `timeOffset`, `timeSpeed` and `timeFrame`; the definition's own length is its spare `cycleLength`
  (`setSymbolLength`). `instanceCycle` says where an instance loops or ends, for the timeline's rows. While a symbol is edited its instances are
  "plain" (`setEditedInstances`): at the document's time, without values of their own. Instances alike share one cook (jitnodes' `InstanceCooks`).
- *Effects by place:* an opacity or blend mode inside a symbol can differ from instance to instance, so `ArtworkPainter::EffectMap` is keyed by the way
  into the graph (`placeIn`), not by the uid that all instances of a symbol share.
- *Copies* (`copyItems`) carry the symbols they need. Pasting looks for the symbol itself when it is the same document (`graphToken`), then for one with
  that name and equal contents, and else adds it under a free name.
- *Editing in place* is the selection's isolation (`SelectionModel::editedSymbol`) with a way in: which instance was entered. The canvas places the
  definition's items at that instance (`placedAs`), so hit testing, handles and snapping work on the definition's own nodes.
- *Views:* `SymbolsPanel` (the dock), `SymbolBar` (over the canvas, while one is edited), `SymbolSection` (the Node panel: values and Reset on an
  instance, "Expose on instances" on an object of a symbol), driven by `SymbolsController`.
- *Limits:* a relative expression in a definition that points out of it is resolved from the instance; while a symbol is edited, a nested group
  entered in it stays undimmed in the other instances too.

## 4. Undo and change events

- Every `GraphDocument` edit call is one undo step. A drag edits the network live (`setGraphFloatLive`) and records one step at the end
  with `snapshotGraph()` and `commitGraphEdit(before, description)`.
- `commitGraphEdit` (`graphdocument.cpp`) compares the before and after `jitnodes::GraphSnapshot`s, does nothing when they are equal, and
  otherwise pushes undo and redo steps that `restoreSnapshot` onto the undo stack.
- **Undo memory** (DG-52): a step holds the parts of its two snapshots they do not share. `commitGraphEdit` counts them
  (`jitnodes::unsharedBytes`) into the step's `undoBytes` and `redoBytes`; `UndoStack::memoryBytes()` is the sum (the About card's "Undo
  steps" row). Steps outside the graph count 0. After a graph change `WorkspaceController::trimUndoSoon` posts `UndoStack::trim()`, which
  drops the oldest steps beyond `Settings::undoMemoryMegabytes` (Settings, Files). It does nothing while the current tool is `busy()`, and
  a script's `ScriptTransaction` holds the stack (`hold` / `release`) until its steps are one. The last step done and the steps to redo are
  never dropped. `depth()` counts the dropped steps too, so a mark taken before a trim stays right; the steps there are is `undoCount()`.
  Large data must be in a node by handle only, so that a step shares it: `tests/test_undomemory.cpp` checks this for a stored path, a subnet
  and a text, and has the table of what steps cost.
- Edits outside the graph (guides, trace items, palettes) push their own before/after steps on the same stack (`editGuides`, ...).
- **Deleting items** (ED-01): `SketchDocument::removeItems` turns what is selected into items (a shape's whole chain, a layer or group
  with its contents; locked ones and those in a locked object are left and counted) and deletes them with `removeGraphNodes(refs,
  description)`, one step named "Delete" / "Delete 3 shapes". The canvas's `edit.delete` calls it and empties the selection; the
  Outline, graph view and canvas follow through `onGraphChanged` and the selection model.
- **Arranging items** (ED-05): an object's merge inputs are its z-order, bottom first; `itemsOf(parent)` lists them (each shape by its
  shape object, a hand-built bare chain by its last node). `reorderItems(parent, order)` sets them; `reorderChildren` (layers and groups only) goes through it and leaves
  the shapes where they are. `arrangeItems(nodes, how)` reads items as `removeItems` does and moves them within their own parent's merge,
  every parent in one undo step; the canvas's `arrange.*` commands call it.
- **Duplicating items** (ED-02): `SketchDocument::duplicateItems(nodes, dx, dy)` reads items as `removeItems` does, copies each with
  jitnodes `copyNode` / `pasteNodes` into its own network (expressions among the copied nodes follow the copies; a group's or layer's
  subnet comes whole), renames it `<name>_copy`, puts it into the merge directly above its original and moves it through its transform
  (`writeGraphFloat`, so keys and auto-key apply), all in one undo step. The canvas's `edit.duplicate` goes through `DuplicateController`
  (a `newui::Component` the `CanvasInputController` owns), which selects the copies and watches the next step (`afterEdit`, the undo
  depth, the selection): when it only moved the copies, the next Duplicate of them uses their whole offset from the originals.
- **Copy, cut and paste** (ED-03, `src/document/sketchclipboard.cpp`): `SketchDocument::copyItems(nodes)` writes items as text, the line
  `curvy-items 1` then a json5 object with the items' box (from the cooked artwork, by the uids in the shape keys) and each item's nodes as
  jitnodes clip text (`copyNode` / `clipsToText`, the node format of the `.curvy` file), bottom first in the document's order.
  `pasteItems(text, parent, dx, dy)` pastes each item with `pasteNodes` into `parent`'s network (a layer into the document's), puts it on
  top of that merge, unties swatch ties this document cannot honour, then measures the pasted box and moves the items (as Duplicate
  moves) so the box is the copied one moved by `(dx, dy)`; a failure restores the graph. `cutItems` is a copy of the unlocked items and
  `removeItems`, merged into one step. The canvas's `edit.cut` / `copy` / `paste` / `pasteInPlace` are `CanvasInputController`'s; it
  reads and writes the system clipboard unless a test answers its `setClipboard` / `getClipboard` queries.
- **Transform offset** (AN-16, `src/document/sketchoffsets.cpp`, plan in `docs/animation-layers-plan.md`): every jitnodes `transform`
  node has a static `Matrix2D` offset applied after its values (`Node::transformOffset`). `SketchDocument::zeroTransforms(items, part)`
  moves part of the values into it, `extractOffsets` back out, `resetOffsets` drops it. Both of the first go through `rewriteTransform`
  (xform, new offset, the matrix wanted at each time): it samples every frame of the frame range, each key and the middle between keys,
  decomposes `offset^-1 x wanted(t)` into values (`jitnodes::decomposeTransform`, the rotation chosen nearest the old one), leaves values
  that do not change, sets plain ones, rewrites keyed ones as keys at the same times with the same easing (slopes by finite difference),
  else as a key on every frame, and checks the result at every sample; a value with an expression that would change, or a failed check,
  refuses the item and changes nothing. ED-04's group and ungroup use the same routine through `carryItem` (`src/document/sketchgroups.cpp`): moving an item from parent Q to parent P keeps what it draws with the relative matrix R(t) = (P's content to document)^-1 x (Q's content to document) (`contentToDocumentAt`); a static R goes into the item's offset (offset x R in drawing order), an animated one goes through `rewriteTransform` with the ancestors' key times. `moveItemsInto` does the carry as one live edit, then copies, removes and pastes the items (`pasteCopiedItems` without re-placing them) and merges the steps; `groupItems` is addGroup, moveItemsInto and a reorder; `ungroup` carries with R = G before it moves the group's contents out. `brokenReferences` (and ungroup's own check) refuses expressions that would read something else across the move. What reads a transform's matrix by hand
  includes the offset: `DimensionEditor::fromNode` (and its decomposition takes the offset back out), `pivotCentre`, and ED-06's
  transforms below. The Transform panel shows the offset under the note with Zero / Move /
  Rotate / Scale and, while there is one, Extract and Reset; the `transform.*` commands do the same for the selection and put refusals in
  the message log.
- **Animation layers** (AN-18, `graphdocument.cpp`, `src/document/sketchanimlayers.cpp`; jitnodes' side in
  `3rdparty/jitnodes/docs/animLayers.md`, plan in `docs/animation-layers-plan.md`). The table lives on the root `Network`;
  `GraphDocument` edits it (`addAnimLayer`, `removeAnimLayer`, `renameAnimLayer`, `moveAnimLayer`, `setActiveAnimLayer`,
  `setAnimLayerMode`, `setAnimLayerWeight` / `keyAnimLayerWeight` / `setAnimLayerWeightKeys`, `setAnimLayerMuted` / `Solo` / `Locked`),
  each one undo step through `editAnimLayers`; the active layer is in the graph snapshots, so choosing it is undone too.
  - **Writes.** Every float write goes through `writeGraphFloat`, and `layerWrite` picks where it goes (the owner's option B,
    `docs/animation-layers-plan.md` "Keying"): to the active layer when auto-key is on or the parameter is already animated (keys or
    an expression) on that layer, else to the base; explicit keys (`setGraphKey`, `keyGraphParams`, so the Key button, key commands,
    `keyTransforms` and Python's `set_key`) always go to the active layer. The value is then turned into what that layer must hold
    (`Network::layerValueFor`, the inverse of the layer's mode and weight over what is below it). On the base that is the old write
    (a key when keyed or auto-key is on, else the plain value); on another layer it is always a key at the current time. A refusal
    (locked, muted, another soloed, weight 0, a mode that cannot reach the value, a layer above animating the parameter too) fires
    `onLayerRefused(message)` and throws `LayerRefusal`; nothing is written. Writes of several values check them all first
    (`refuseGraphFloat`): `setGraphFloats`, the colour (`writeShapeColor`), the scrub chip (`writeScrubValue`), ED-06's
    `solveItemTarget` (preview and commit alike) and DimensionEditor's previews. The live forms (`setGraphFloatLive`,
    `setShapesColorLive`, `setScrubValueLive`) return false instead of throwing. The workspace shows a refusal as a hint and logs it
    once (source `animation`) until the next edit.
  - **Keys.** `KeyRef` and `KeyCopy` carry the layer. Edits named by `KeyRef` (retime, delete, interpolation, ease, paste) act on each
    key's own layer and refuse a locked one; edits named by parameter (`toggleGraphKey`, `keyGraphParams`, `removeGraphKeys`,
    `hasKeyAtTime`, the Xsheet's exposure) act on the active layer. `keysOnLayer` / `setKeysOnLayer` / `expressionOnLayer` /
    `animatedLayersOf` read and write one layer of a parameter (0 the base).
  - **Readers.** Timeline rows are one per animated layer of a parameter (`TimelineRow::layer`, labelled `Move X [Walk]`), with
    their own keys and key state; the Curves view and the Xsheet take the row's layer; the key diamonds read the active layer. Values
    shown (row values, the Node and Transform panels, DimensionEditor) are the stacked result.
  - **Baking.** `rewriteTransform` (AN-16's zero / extract, ED-04's carries) gathers key times from every layer and the weight keys; a
    channel it changes that has layered animation is written into the base on every frame and its layers are cleared (a locked one
    refuses the item). `SketchDocument::mergeAnimLayer(id)` folds a layer into the one below (the base for the bottom one): keys at
    the union of key times when both are Add / Subtract (or the base) at a constant weight without expressions, else a linear key on
    every frame, checked against the stacked value at every frame, key and midpoint; a failure refuses and changes nothing.
    `bakeAnimLayer(id)` repeats that fold (`foldAnimLayer`, the merge without its step) down to the base as one step.
  - **In the editor** (AN-19, layout C; `src/ui/timeline/animlayer*.cpp`). Each layer has a colour (`AnimLayer::colour`, from
    `animLayerColourSet()` in order of creation unless changed). `AnimLayersController` (owned by the root view) registers the
    `layers.*` commands and drives the timeline bar's chooser (`TimelineView::showLayer`), the Anim Layers panel (`AnimLayersPanel`, right
    dock, shown by the Animate workspace) and the chooser's popup (`AnimLayersCard`, a child of the canvas); both hold an `AnimLayerList`,
    which edits the document directly (one step per change) and asks the controller for commands and the ⋯ menu through its delegates.
    The controller paints the frame, the badge and a refusal's flash from `WorkspaceController::paintTop`, sets the hint bar's layer
    text (`WorkspaceModel::setLayerHint`), and fires `onTargetsChanged` when the active layer, its lock or auto-key change, so the
    Transform and Node panels show where an edit goes again (`showEditTarget` over `GraphDocument::editLayerOf`). A refusal reaches
    `reportRefusal`, which uses `sayRefused` (the hint line in the refusal colour) and the controller's flash.
- **Moving, scaling and rotating items** (ED-06, `src/document/itemtransformsession.cpp`): `SketchDocument::transformItems(nodes, M,
  description)` takes a matrix M in document space. For each top item (read as `removeItems` reads them, locked ones skipped) with
  values V, offset O and parent content-to-document matrix P (`contentToDocumentAt`), the new values are decompose(V x O x P x M x P^-1 x
  O^-1) in drawing order, with the pivot kept and the rotation nearest the old one; only the values that change are written
  (`writeGraphFloat`, so keys and auto-key behave as any edit), and a value to change that has an expression refuses everything.
  `ItemTransformSession` (begin / preview / commit / cancel, a plain class the Select tool and `transformItems` own by value) is the live
  form: `begin` snapshots the graph and reads each item (`readItemTarget`, which gives a shape its local transform and centres an
  identity pivot), each `preview` solves from what was read (`solveItemTarget`, then `writeItemTarget`, which also puts back a value an
  earlier preview changed), `commit` records one step from the snapshot, `cancel` restores it. `moveItemBy` (duplicate, paste) is the
  same solve for a translation, without a step.
- **What a change writes to** (DG-38, `include/curvy/document/transformtarget.h`): `resolveTransformTarget(document, picked, mode)` is
  the one rule. Object mode: the first subnet up from the picked node that has an object transform (the node itself when it has one).
  Local mode: from the source of the picked node's chain (`shapeOf`), the one path its output takes to its network's display node; the
  last `transform` node on it. None: `MakeLocal` with the wire it goes on, before the first look (fill, stroke, a stroke asset), the first
  node that joins other geometry to the path, or the display node, whichever comes first; `SketchDocument::transformTargetLive` makes it
  on that wire only (no undo step). Refused, with the reason: a path that reaches the display two ways, none at all, or a last transform
  after a join (it also moves the other geometry). A layer or group in Local mode gives its object transform, with a note in `message`;
  a node inside an asset instance gives the outermost instance in either mode (definitions are not edited from the canvas). Reading a
  target changes nothing. `readItemTarget` (so `transformItems`, `ItemTransformSession` and the Select tool), `ensureLocalTransformLive`
  (keys, carries, dimensions) and `setShapeTransform` go through it in Local mode.
- **The Object / Local mode** (DG-39): `SelectionModel::transformMode()` holds it (it fires `onChanged`, and is kept across documents).
  The `SketchDocument` functions that change or read an item's transform (`transformItems`, `itemsBox`, `transformItemsOf`,
  `keyTransforms` / `unkeyTransforms`, the offsets, `itemTransform`, `defaultPivot`, `ItemTransformSession::begin`, `DimensionEditor::open`)
  take a `TransformMode` defaulting to Local; the UI passes the selection's. Object mode uses `transformObjectOf(document, picked, mode)`,
  the resolver's object (any subnet with `hasObjectTransform()`, so a hand-built subnet works the same as a shape object), and falls back
  to the Local path when there is none. Set by the Select tool's options card and `` ` `` (`select.transformMode`), and by the View menu's
  Draw / Animate workspace (`Settings::workspaceKind`, applied at start-up; a hand switch lasts until the workspace is chosen again). The
  handles take the theme's `objectMode` colour in Object mode. Ctrl+click picks the innermost shape (`SelectionModel::pickInnermostShapeKey`)
  without entering its groups. The scrub chip reads its entries with `scrubEntries(document, node, part, mode)` (DG-45): in Object mode its
  move, rotate and scale entries are moved onto the same object (`ScrubEntry::transform` says which), drawn in the handles' colour.
- **Strokes and transforms.** A shape's local transform sits before its fill and stroke (made after the last geometry node before them), so scaling a shape
  (a handle drag, `scale_items`) scales its path and keeps its stroke width. A layer's, group's or shape object's own transform comes
  after the looks of what it holds, so scaling a group scales its strokes with everything else, and a shape carried out of a scaled
  group (ungroup) keeps its stroke width because the carry goes on its shape object's transform. ED-06 keeps both as they are; a choice to scale strokes
  with shapes, or to write a live shape's size instead of its transform (decision 6 of `docs/editing-and-shapes-plan.md`, TC-16), would be
  an option on top.
- After a graph change `graphChanged()` marks the document modified, updates its views and fires `onGraphChanged`. Other events:
  `onTimeMoved`, `beforeRemove` / `afterRemove` (`GraphDocument`), `onGuidesChanged`, `onTimelineChanged`, `onTraceChanged`,
  `onPalettesChanged` (`SketchDocument`). Views subscribe to these; nothing refreshes a view by hand.

## 5. Drawing: the canvas cooks the graph

`CanvasView` (`ui/canvas/canvasview.h`, a `newui::SubView`) paints the pasteboard, the cooked picture and each artboard's outline (the active
one's in the accent colour), name and dashed bleed. `paintRender` gives the render node the visible window, cooks it and blits the
picture; without a render node it shows a notice. `RenderNode` (a `jitnodes::RendererNode`) draws, for that window, every artboard's
background and the artwork over them, not clipped, without haze or brightness; with no window (a render to disk) its
`source`: an artboard with the artwork clipped to it, or what a camera sees (`renderCamera`); empty is Auto, the active camera, else the
active artboard. For a turned camera the points of a copy of the geometry are turned, since the painters only move and scale; a sprite
longer than wide keeps its own direction. The document gives it the artboards and the active camera in `graphChanged`. It draws the shapes from their fill and stroke attributes, with layer opacity and blend, and supports
isolation and a preview mode. A gradient fill or stroke is a number in the column `fill.paint` / `stroke.paint`, whose string table is the
paints, and `PaintColumns` (`paintcolumns.h`) tells the painter and the exporters where it goes; geometry a jitnodes `render` node set up also has its points drawn as soft sprites (`docs/splats.md`).
The proxy renderer draws outlines only. Tool overlays, guides and the trace layer are painted by the
canvas and the tools on top; the rulers are views of their own (`RulerView`).

## 6. Tools

A tool derives from `Tool` (`ui/tools/tool.h`): `id` / `title`, `activate` / `cancel`, `inputDown` / `inputMove` / `inputUp`, `keyDown`,
`paintOverlay`, and `options` (the rows of the options card and panel). It gets a `ToolContext` (document, selection, canvas, settings,
callbacks) and changes the document through the same operations scripts use, so each finished gesture is one undo step (for example
`TraceRectTool::finishBox` calls `addTraceItem`, the freehand tool `addPath`). `ToolRegistry` holds the tools and the current one;
`CanvasInputController` makes them and registers their commands (`tool.*`). The list of tools and their keys is `tool-index.md`; the
design is `tools.md`. A tool may give the cursor (`cursorAt`, asked after each `inputMove`; `CanvasView::setPointer` shows it over a
guide's own). The Select tool owns its gesture state (press, drag, handle, the nudge run) and an `ItemTransformSession`; its box handles
and their drag arithmetic are free functions in `ui/tools/boxhandles.h`, shared with `TraceSelectTool`. Nudges merge by depth, time and
step name (`UndoStack::mergeSince`); an Alt-drag duplicates, moves the copies, merges the two steps and tells `DuplicateController`
(`ToolContext::duplicatedByDrag`, `DuplicateController::remember`) so Ctrl+D repeats it. The readout label beside the pointer is
`boxhandles::paintReadout`, used by the Select tool and the shape tools. The pivot marks (ED-07) are `DimensionEditor::pivots()`,
painted and hit by `boxhandles::paintPivots` / `pivotAt` (shared with `DimensionOverlay`); the Select tool keeps a `DimensionEditor` for a
mark's drag (begin / preview / commit, "Move Pivot") and its double-click (`centrePivot`), and its knob turns about the shown pivot.
With one upright area text selected, the box handles are that text's box and a drag resizes it (`Drag::TextBox`).
Which transform a selected node means is `SketchDocument::transformItemOf`: a layer or group is its own transform, any node of a
shape's chain is the shape; the Select tool shows the marks of those items only.

Direct Select (`ui/tools/directselecttool.h`, PI-24) edits the points of shapes. The work is in the document layer: `PathPoints`
(`document/pathpoints.h`) reads a geometry as anchors with handles and types, applies the handle rules and writes it back with every
other attribute; `PathPicker` (`document/pathediting.h`) answers what is under a document point, reading a shape only when the pointer is
near it and forgetting everything when the artwork changes; `PathEditSession` previews an edit and makes one undo step. It also decides
where the edit goes (`PathEdit`, PI-27): the geometry of a stored path, or a jitnodes `edit` node behind what makes the outline, for a live shape and
while animating. The `edit` node's poses hang on the keys of its float parameter `pose`, whose values are only the numbers of the poses it holds, so
`GraphDocument`'s key functions treat it apart (`isPoseParam`: base layer only, copies carry the pose, eases work on 0, 1, 2 ...). The selected
points are `SelectionModel::points()` (anchor numbers per path, `onPointsChanged`), pruned with the graph and kept in the file's view section.
The Pen (`ui/tools/pentool.h`, PI-25) keeps what is drawn itself, in document coordinates, and makes one edit when it ends (`addPath` with
`PathPoints`, or `extendPath`). A tool with such a drawing gets undo first (`Tool::stepDrawing`) and is told before a command that changes the
document (`Tool::finishDrawing`). Both tools draw points with `ui/tools/pathoverlay.h`.
The operations on selected points (cut, join, simplify and the rest, PI-26) are functions in `document/pathoperations.h`, which scripts use too;
`PathController` (`ui/workspace/pathcontroller.h`) registers them as the `path.*` commands, and asks before a live shape becomes a path
(`ToolContext::makePathFirst` for the tools; `SketchDocument::makePath` bakes it). A command that can say why it cannot run has a
`CommandRegistry::Entry::refusal`: it is disabled while that returns a text, and `CommandsController::run`, the ring and the palette show it.

Snapping (PI-28): each tool asks its own `Snapper` (`document/snapper.h`), which reads the trace layer, artboards, guides and, through an `ArtworkSnaps`
(`document/artworksnaps.h`), the cooked artwork. The canvas controller owns one `CanvasSnaps`, an `ArtworkSnaps` of what is in view, shared as
`ToolContext::snaps`; it keeps a grid index that is read again when asked after the artwork, the view or a lock changed. A drag holds it with a
`SnapHold`, without the objects being moved. The grid (TC-20) is `SnapOptions::grid` and `gridSize`; the canvas draws it before the guides and
asks for its distance with the query `CanvasView::gridStep` (`Settings::gridShown`: shown, or snapping). `paintSnap` (`ui/tools/snapmark.h`) draws the mark, the smart guides and the label.
`PointDimensions` (`document/pointdimensions.h`) measures the selected points for `DimensionOverlay` and edits them through `PathEditSession`.

The tools that drag out a shape derive from `BoxDragTool` (`ui/tools/boxdragtool.h`): it owns the gesture (press, the snapped ends, Ctrl
no snapping, Esc, the drag threshold and the smallest size) and the snap mark for one of three `DragGesture`s: `box` (Shift square, Alt
from the centre: `dragBox(span)`), `centre` (from the centre out) and `segment` (end to end, Shift on 45-degree steps). With Shift the pointer
snaps only on the locked line. It hands the subclass a `DragSpan` (press, pointer, keys, in the box space) and asks for the box space
(`boxSpace`), what a finished drag does (`finishDrag`; for a box `finishBox`) and how the preview is drawn (`paintDrag`; `paintBox`).
`TraceRectTool` / `TraceEllipseTool` add a trace item. `ShapeTool` (TC-14, TC-15) is configured by a `ShapeKind` (id, title, generator
type, gesture, the span to parameters, the preview outline, the options, the count Up / Down change while dragging, stroke only;
`rectangleShape()`, `ellipseShape()`, `polygonShape()`, `starShape()`, `lineShape()`): its box space is the drawing target's content
space (`SketchDocument::drawingTarget(selection, false)`, `contentToDocument`), so a box drawn in a turned layer is a box of that layer's
axes and the preview, drawn through the same matrix, is what is added. Release: `addShape` into `drawingTarget(selection)`, a layer made
for it merged into the one step ("Add Rectangle"); the shape is selected and the tool stays.

## 7. Commands and keys

- `CommandRegistry` (`services/commandregistry.h`) holds entries: id, title, category, handler, whether it may run while a task is
  busy, and default key bindings. Every entry has an owner, the component that registered it (a script's commands belong to the
  scripting controller); when the owner is freed its entries go, so no handler outlives the object it calls. `KeyMap` is the defaults
  plus the user's overrides (`keymap.json5`).
- The ring menus are data the same way: `RingSet` (`services/ringset.h`) is `Resources/rings.json5` plus the user's overrides (`rings.json5`
  beside the settings, the user's own rings included), owned by `RingsController`, which registers a `ring.*` command per ring (later ones through
  `CommandsController::define`) and is the `curvy.rings` host. It also owns the ring designer, a `ToolFrame` holding a `RingDesigner` view that
  edits a `RingDesignModel` draft until Save (`docs/ring-menus.md`, `docs/ring-menu-designer-plan.md`).
- The node browser (GD-16): `NodeBrowserCard` (a child of the graph view) offers the entries of `nodeBrowserEntries` filtered by
  `searchNodes` (`services/nodesearch.h`); `GraphController` opens it (`browseNodes`, from `graph.browseNodes[.<category>]` through
  `onBrowseRequested`, or from `RingsController::onBrowseTyped`) with the recent types and the view the workspace keeps in Settings, and
  adds a choice through `addNode`, so a pending add of the rings is used.
- Adding nodes by hand (GD-14, `docs/add-nodes-plan.md`): `NodeCatalogue` (`services/nodecatalogue.h`, plain values) is
  `Resources/nodes.json5` (categories in order with their node types, labels and keys, and the hidden types) plus the user's `nodes.json5`
  beside the settings (a category replaces the default with its id or is added; a `hidden` list replaces the default's). `GraphController`
  owns it, logs its problems and what it asks of the registry (unknown types are errors, uncatalogued ones warnings: the browser's
  "Other"), and registers `node.add.<type>` for every registered type it does not hide, assets included; the workspace runs that again
  when the asset library changes, which also removes the commands of types that are gone. A command adds through
  `GraphView::addNode` (at `addPoint()`: the point a ring set, else the middle of the view) and `GraphDocument::addGraphNodeAt` (one undo
  step; `refuseGraphAdd` lets `SketchDocument` refuse a locked layer, group or shape object), then `onNodeAdded` puts the type in
  `Settings::recentNodes`. Descriptions live on the node types (`jitnodes::NodeRegistry::description`), not in the catalogue.
  The Add node rings (GD-15, `docs/ring-menus.md`) are ordinary rings (`ring.nodes`, `ring.nodes.<category>`) opened by the ring
  context `graphEmpty`. What opens them leaves a pending add on `GraphView` (`beginAdd(point, GraphWiring)`: where the node goes and
  the node to wire from or the wire to put it into; `GraphWiring` is in `document/graphdocument.h`); `addNode` uses it up and
  `addGraphNodeAt` adds, places and wires in one undo step. `RingsController` sets it (ring key over empty graph or a wire, which
  `GraphView::nodeAt` / `wireAt` tell apart; `graph.addAfter`; `GraphView::onWireDropped` from `endWire`) and clears it when the ring
  closes without a choice (`RadialMenu::onCancelled`) or a slot runs something that is not another ring. A ring marked
  `dynamic: "assets"` gets its slots from `fillAssetSlots` (`services/ringset.h`) each time it opens. Dragging one node (GD-18) keeps
  `GraphView::dropWire()`, the wire under the pointer that `GraphDocument::refuseInsert` lets it go into, drawn lit; let go there,
  `endDrag` calls `insertGraphNode` with the snapshot taken before the drag, so the move and the insertion are one undo step.
- The scrub keys (the selection chip's letters and the keys held while dragging) are data too. `ScrubSet` (`services/scrubset.h`) is
  `Resources/scrubs.json5` (the entries per node type) plus the user's `scrubs.json5` beside the settings, and is owned by value by
  `ScrubsController` (`ui/workspace/scrubscontroller.h`, a `Controller` the workspace makes next to `RingsController`), which registers
  `scrubs.reload` and is the `curvy.scrubs` host (`ScriptScrubs`). The canvas input holds no scrub set: the Select tool's chip reads the entries
  through the document. The document cannot reach `services`, so the set hands its current list to the
  document (`GraphDocument::setScrubTypes`, a `shared_ptr<const ScrubTypes>` of `ScrubTemplate`s from `document/scrubtags.h`) on load, reload and save.
  `scrubEntriesOf` takes the node's own scrub tags first, then its type's entries; an own key replaces the type's (`docs/scrub-designer-plan.md`).
  Which part of a shape an entry shows on is `ScrubParts` (`scrubShowsOn`); a text has the parts gap and glyph, found with `TextCarets`, and two
  entries that are not strings of digits, its kerning and its font (`ScrubEntry::Channel`), of which kerning also needs the gap (`ScrubEntry::character`).
  `ScrubsController` also owns the scrub designer (`scrubs.designer`), a `ToolFrame` holding a `ScrubDesigner` view that edits a
  `ScrubDesignModel` draft (a `ScrubSet` copy with its own undo) until Save. Its preview is a `CanvasView` on a sample `SketchDocument` of its own
  (`buildScrubSample`: a circle with a fill and a stroke, the picked type in the chain) with a real `SelectScrub`, so the chip and the Try it scrub
  are the canvas's own, fed the draft's entries. Opened with a shape selected, its "This shape adds" lists that shape's own keys (`ownScrubEntries`).
  Settings > Scrubbing (`ScrubsPage`, `ui/dialogs`, loaded in place of `pageScrubbing` like the Rings page) holds the four scrub switches and edits a
  working copy of the set that `ScrubsController::useScrubs` puts in use live (Cancel puts the original back). One shape's own keys are its
  parameters' `scrub:` tags: the Node panel's key field per number and colour row writes them through `setOwnScrubKeys` (`document/scrubtags.h`), one
  `GraphDocument::setGraphTags` step, saved with the document.
- The middle of the top bar (`docs/shell-plan.md` S8) is a `TopBarMiddle` view (`ui/workspace/topbarmiddle.h`) that takes the place of the
  `topBarMiddle` placeholder of `workspace.newui` and owns its two middles: `PathAndSearch` (loaded from `Resources/pathAndSearch.newui`, a
  `GraphCrumbs` in place of its `pathCrumbs`) and `RecentDocumentsView` (`ui/workspace/recentdocumentsview.h`, named `recentDocuments`). `TopBarMiddleController` (a `Controller` the
  workspace makes after the colour controller) shows the middle `Settings::topBarMiddle` names, registers `topBar.middle.path` / `.recent` and gives
  the mode button (`middleButton`) its drop-down. The path is not kept anywhere: it is read again from `GraphView::levelNames()` while the graph
  shows, else from the document's name and `SelectionModel::isolationPath()`, on their change events; a link goes up with `goToLevel` or
  `SelectionModel::exitTo`. Typed text fires `onSearchRequested`, and the workspace opens the command palette with it. The palette's layer,
  group and shape rows are `paletteItems` (`ui/workspace/commandpalette.h`), built from the Outline's own `outlineDocumentRows`; choosing one
  calls `SelectionModel::reveal`.
- `CommandsController::registerActions` builds the key context tree (global, then canvas, trace, graph, text input, ring) and makes one
  `newui::Action` per entry, registered with newui's `UIInputManager` with the window's root view as its scope; the run loop hands every
  key-down, with the root view of the window it was sent to, to `UIInputManager::routeHotkeyDown`. That matches only the Actions of that window (its own
  windows: the frame and the windows it owns) in the contexts that window's `CommandsController` names (its `activeContexts` query, which
  ignores keys sent to other windows; `UIInputManager::inWindowOf`) and runs the action, which runs the command. The contexts come from the
  focus of the window the key was sent to: in an owned window (the scrub and ring designers) a focused text control is text input and
  anything else leaves only the global commands, so the main window's canvas focus never turns a key typed there into a canvas command. So a second workspace
  window keeps its own hotkeys, and a key sequence started in one window never completes in another. A key sequence (Ctrl+K, then C) shows "Ctrl+K, ..." in the hint bar through `onWaitingForSecondKey`. `CommandsController::run` refuses a command
  while a task is busy and reports one that is unwired or still planned.
- Before matching, `routeHotkeyDown` asks `UIInputManager::keyClaimed`; a claimed key is not matched and goes on to the focused view as an
  ordinary key. `CommandsController` answers it only while the canvas (or trace) context is active, through its `canvasClaimsKey` query,
  which `CanvasInputController` answers with the current tool's `Tool::claimsKey`. The Select tool claims its scrub chip's keys
  (`SelectScrub`, docs/shell-plan.md S5), so they reach `WorkspaceController::filterKey` and the tool instead of their commands. Delete
  and Backspace are claimed for every tool but Select: `edit.delete` (canvas) runs only with Select, and the other tools keep the keys
  in `keyDown` (the trace tools delete trace shapes with them).
- Rings, the command palette, menus and scripts all run commands by id. The list is `command-index.md`; the design `actions-plan.md`.

## 8. The workspace window: controllers and teardown

`WorkspaceController` (a `newui::FrameController` owned by the frame) keeps what the whole window shares: the document and its
`DocumentController`, the `WorkspaceModel` (status and hints), the settings, and the forwarders the tests use. Its constructor creates the
`SettingsController` (settings file, theme, window placement, the Settings dialog). `frameDidLoad()` builds the rest, in this order; each
is owned by the root view:

| Order | Component | What it does |
| --- | --- | --- |
| 1 | `WorkspaceModel` | the status line and hints; the canvas is registered as a view of it and of the document |
| 2 | `ActivityController` | background tasks and the message log, with the status pane |
| 3 | `PanelsController` | the dock areas, the panel table, floating panel windows, menus |
| 4 | the graph overlay | loaded by `GraphController::loadOverlay` |
| 5 | the panels (`makePanels`) | Document, Node, Transform, Tool options, Select by, Assets; Python console and editor when there is a console |
| 6 | `GraphController` | the node graph overlay, crumbs, the data window and point table, `graph.*` commands |
| 7 | `CommandsController` | the command registry, key map and actions |
| 8 | `WorkspaceContext` | references to what every feature controller needs (a plain struct, not a component) |
| 9 | `AssetsController` | asset folders, instances, trust of Python nodes |
| 10 | `CanvasInputController`, `RingsController` | pen and mouse input, the tools, the options card; the ring and ruler menus |
| 11 | `TimelineController` | the playhead, playback, the document's time |
| 12 | `DocumentsController` | new, open, save, the load and save tasks, the window title |
| | `ImagesController` | replace, relink and embed for the images selected |
| | `SymbolsController` | the `symbol.*` commands, the Symbols panel and the bar shown while a symbol is edited |
| 13 | `LibraryController` | the input asset library document |
| 14 | `ScriptingController` | the console and editor panels, the Scripts menu, script commands |
| 15 | `SwatchesController` | made by `createPanels()` after the commands, actions and menus are wired |

The panel table's rows are added (`addPanelSpecs`) before the commands are registered, because each panel has a `panels.<id>` command.
It ends with `bindViews()`, `makeTools()` and `start()`.

**The top bar** (`Resources/workspace.newui` `topBar`, from `docs/mockups/shellTopBar.html`; `docs/shell-plan.md`): the logo, the name,
the document name, and icon buttons on the right. `bindTopBar()` wires the logo (`app.about`) and the View and Panels buttons; the
Scripts button is the `ScriptingController`'s. Each drop-down is a list of `PanelMenuEntry` lines made by `CommandsController::menuEntry`
(the command's title or a given text, its key, a tick when the command is a switch that is on), shown under the button through
`PanelsController::presentMenu`. So every line is a registered command, and the key map, the palette and the rings reach the same things;
only the Scripts menu's script files are not, and the tool button's "All tools..." (the palette opened with "tools" typed). The tool button
(S2) shows the current tool and lists the tools used most: every `ToolRegistry::onCurrentChanged` counts in `Settings::toolUsage`
(`useTool`, which fades the other counts) in memory; the next settings save writes them, at the latest the one when the window closes. The logo's `AboutCard` (a `SubView` owned by the canvas, as the options card is) shows
`SystemStats` (`services/systemstats.h`: free functions for the versions, process memory and threads, plus the document's counts and the
canvas's last paint time), refreshed once a second while it is open (a run loop timer; it asks through `statsWanted`).

**The colour button** (shell plan S3): `ColorButton` (`ui/swatches/colorbutton.h`, a painted `Control`) takes the place of the top bar's
`colorButton` placeholder; `FillStrokeCard` (a `SubView` owned by the canvas: Fill / Stroke tabs, None, Swap, over a `ColorPickerCard`) is the
card it opens. Its tabs are `ColorChipTab`s (toggle `ToolbarButton`s that take their placeholders' places) painting the same chips as the
button through the shared `paintFillChip` / `paintStrokeChip`; None and Swap are icon buttons, and the card's hover text goes to the hint bar
(`FillStrokeCard::onHover`), as the toolbox's does: newui has no tooltips. `ColorController` (a `newui::Controller` owned by the root view, made by `createColorController()` before the commands) keeps
them in step: the button shows the selected shapes' fill and stroke (`SketchDocument::shapesAmong`, `shapeColor`), or the next shape's
(`Settings::nextFill` / `nextStroke`, which the freehand tools draw with) when no shape is selected, again on every selection change and
`onGraphChanged` (so undo). Card edits go through `setShapesColor` / `swapShapesColors` (one undo step) or, for a picker drag,
`setShapesColorLive` from a snapshot, committed when the drag ends. They write with `writeGraphFloat`, so keys and auto-key behave as in the
Node panel, and untie the part from a linked swatch; a selected layer or group stands for the shapes inside it. It registers `card.color`,
`card.stroke` and `color.swap`.

**Gradients on the canvas** (PN-12): `GradientEdit` (`document/gradientedit.h`) is one gesture on the gradients of several shapes: `begin` takes a
snapshot, `place` finds each shape's gradient on the page from the artwork, the `set...` calls write live, `finish` makes one undo step and
`cancel` puts everything back. `GradientTool` and `ColorController` (the card) both use it. `GradientFocusModel`, owned by
`CanvasInputController`, holds what they share: fill or stroke, the chosen stop, and whether several shapes get one gradient (user space) or
each its own (box fractions). A point gradient's points (PN-07) are its stops, each with a place; `Gradient::drawnPicture` draws them for the painter
and the exporters, and conic ones (PN-14) for SVG, and keeps the last ones drawn.
A function paint (PN-15) is a `Gradient` of the kind `Function`, which carries its program, numbers and the attributes it reads in the column's text;
`FunctionPaint` compiles and samples it, `pdf::Calculator` and `pdf::WrangleBuilder` translate it to PDF's functions and back. The scrub of a stop (`ScrubEntry::Channel::Stop`) reads the chosen stop from it. A gradient swatch is a `Swatch`
with `gradient` set; `SketchDocument::applyGradientSwatch` paints with it, and a linked one ties the whole Fill or Stroke node with the group
`swatchlinks::paintGroup`. The tie covers kind, stops, spread and blend; changing one of these by hand or keying it unties the node.

**Swatch ties and animation** (AN-23): a colour row tied to a linked swatch (`swatchlinks::tag`) is never animated. `GraphDocument::commitGraphEdit`
looks at the nodes the step changed (those its snapshot does not share with the one before) and unties every tied row that now has keys or an
expression on a channel, on the base or any animation layer (`swatchlinks::animated`), inside the same step, then fires `onSwatchUntied` with a
message naming the rows; the workspace shows it as a hint and logs it. A row a colour set by hand untied in the same edit (the Node panel's picker,
the scrub chip) that auto-key then keyed is named too. So every path that adds keys or an expression (the Node panel, the scrub chip, auto-key,
the Key button and diamonds, animation layers, Python) is covered by the one place they all commit through. Tying goes the other way through
`SketchDocument::tieSwatch(node, group, link, clearAnimation)`: the swatch's colour as plain values (never keys, whatever auto-key says) and the
tag in one step; an animated row is refused unless `clearAnimation`, and animation on a locked layer is never cleared. The Node panel asks first
(`NodePanel::onAskClearAnimation`, answered by `WorkspaceController::confirm`, a Yes / No message box unless an `onConfirm` listener answers, as
tests do). A linked swatch used while the panel shows the library graph applies its colour without a tie.

**The Outline** (shell plan S6): `OutlinePanel` (`ui/panels/outlinepanel.h`, a `Panel` in the right dock) shows the graph as a `TreeView`
whose `OutlineTreeModel` holds flat `OutlineRow`s built by `outlineDocumentRows` (layers, groups, shapes and their chains) or
`outlineFlowRows` (the wiring from the render node), filtered by `filterOutlineRows`. It subscribes to `onGraphChanged` and the
`SelectionModel` (skipped, and marked stale, while the document is locked or the panel collapsed; the
workspace refreshes it when a document is shown, since a load fires no graph change). After an edit (TX-19) it asks
`GraphDocument::changesSince` for what changed since it last looked and makes only those items' rows again: in place
(`OutlineTreeModel::replaceRows`), or, when rows came or went, in a copy of the others (`rowsAfter`). The timeline's `TimelineRowModel` follows the
same way. The flow view and a filtered list are read again whole. Selection goes both ways through the
`SelectionModel`; the eye and lock take the press through `TreeView::onRowPressed` and edit the document (`setObjectVisible` is a bypass,
`setObjectLocked` the object's `locked` parameter, which picking honours). The active layer is the `SelectionModel`'s and is saved in the
view state. Rows show an object's display label (`objectLabel`: a `label:` tag on the subnet, else the node name; TC-16), as do the graph
view, the timeline rows and the hints (`SketchDocument::itemLabel`); a double-click on a layer, group or shape row lays a `TextField`
(a child of the tree) over it, and Enter calls `SketchDocument::renameObject`, which sets the label and an identifier node name as one step.

**The toolbox** (shell plan S4): a `Toolbox` (`ui/tools/toolbox.h`, a `SubView` loading `Resources/toolDock.newui`) in the left dock's
`leftAreaBody`, which owns it. Its buttons only fire `onChosen` with their `tool.*` command and `onHover`; `bindToolbox()` runs the command,
puts the hint in the hint bar, dims the planned tools (again on every `CommandRegistry::onChanged`) and marks the current one from `ToolRegistry::onCurrentChanged` (and in `start()`,
since the first tool becomes current without that event). The left dock is fixed to the toolbox's width (`PanelsController::setDockFixedSize`).

**Free order.** The root view frees what it owns in the reverse of the order it was made, before any view goes; then the views go; the
`WorkspaceController`, with the document, goes last. Closing the window and freeing the frame take the same path.

**The rule.** An object refers only to what outlives it. Where the target can go first, the target tells the holder: `onFreeing()`
through `connect()`, or `notification(Removing)` for an owner. Queued work is posted under its owner and withdrawn with `cancelPosts`.
Subscriptions go through `connect()`. No weak references: a reference that could outlive its target is a design bug. The UI rules
(views derive from `SubView`, models from `newui::Model`, events are Delegates) are in `CLAUDE.md` and enforced by
`tools/checkViewOwnership.py`; `view-ownership-plan.md` and `cleanup-plan.md` track what is not fixed yet.

curvy itself has no Win32: what it needs from the system comes from newui (`newui/system.h`, `Frame`, `UIInputManager`), and
`tools/checkNoWin32.py` fails the build on a Windows header, type or call in `src` and `include`.

A primitive of jitnodes geometry may name its points through a vertex list, so several can share one (`3rdparty/jitnodes/docs/indexedPrimitives.md`).
Code reads points through `Geometry::primPoints(prim)` and `pointIndex(prim, i)`, never from `start`. `tools/checkPrimitiveUses.py` (run by
`PrimitiveUsesTest` and `stepCheck.py`) fails on any use of `start` or `count` outside jitnodes' geometry core. A node keeps indexed primitives, reads their points,
or refuses meshes with an error; `indexed-primitives-plan.md` (DG-60) has the table.

`PathPoints` treats a point that several contours share as one: what moves, converts or deletes one of its anchors does it to all of them, and a selection
holds them all (`withShared`; `onePerPoint` to count points). A mesh (triangles, patches) is not drawn before PN-16: `ShapeGeometry::path`, which the
painter and the exporters use, is empty for it, and `ShapeGeometry::outline`, which picking, selection and measuring use, has its cells (DG-61).

newui's Win32 calls name their W form: `3rdparty/newui/tools/checkWin32Wide.py` fails its build otherwise. Every window is a Unicode window, a
key press carries a whole code point, and text fields move and delete by whole characters (`unicode-text-plan.md`).
Input methods compose inside the focused text field, and are off while anything else has the focus, so the canvas keeps its letter shortcuts.

**Typing on the canvas** (TX-12): `TextEditor` (`ui/tools/texteditor.h`), owned by `CanvasInputController` and driven by `TextTool`, is a
`newui::TextInputClient` that the canvas names (`setTextInputClient`) only while a text is edited. `Tool::editingText` is then true, which makes three
things different: `CommandsController::activeContexts` says text input (its `editingText` query), `WorkspaceController::filterKey` gives the tool every
key first, and `canvas.onKeyPress` goes to `Tool::characterTyped`. Changes are written live, and `finish` records the session as one undo
step. It is ended by `CommandsController::onBeforeCommand` (any command but `text.*` and `view.*`), by the canvas losing the keyboard to another view
(`Tool::focusLost`; not when the whole window loses it), and by `DocumentsController::onBeforeDiscard`; `onShowing` drops one whose document is gone.

File names are UTF-8 too: `3rdparty/newui/cmake/utf8CodePage.manifest`, given to every executable that links newui, makes UTF-8 the process
code page, so `fopen`, the streams, `std::filesystem::path(std::string)`, `.string()` and `argv` take and give UTF-8.

## 9. Scripting

`registerCurvyModule()` (`scripting/scriptmodule.cpp`, hand-written pybind11) registers `curvy` (Document, Object, Selection, Swatch,
Palette); the bind functions are in one file per area (`script<area>.cpp`, the shared classes and helpers in the private
`scriptmoduleinternal.h`, docs/py-curvy-module.md "Pieces"), and `ScriptApiTest` compares the whole module with `tests/data/curvyPythonApi.txt`. `ScriptConsole` is the embedded CPython, one per process, on the main thread; a script gets the document as an argument
(`run(code, document, selection)`, `runInBackground`). A script on a worker thread reaches the document through a main-thread poster. The
editor is reachable only through hosts (`ScriptCommandHost`, `ScriptActivityHost`, `ScriptTimelineHost`, the document file hook), so the
scripting layer never includes `ui`. How the wrapper works and what to change when the C++ side grows: `py-curvy-module.md`.

## 10. Files and output

- The native `.curvy` file (format version 5, older versions refused with a message: meta, the non-node parts, an optional view, the node graph) is read and written by
  `SketchDocument::readFromFile` / `writeToFile`; `DocumentsController` runs the dialogs and the load and save tasks. Format:
  `native-format.md`. The text is laid out by jitnodes' `tidyJson5` (also the clipboard's, settings', key map's and rings' writer), and
  parameters at their node type's default are left out (DG-43). Before a save it renders the page snapshot (`document/pagesnapshot.h`) into `SketchDocument::setSnapshot`; after an Open
  or a Save it puts the file first in `Settings::recentDocuments` and fires `onRecentDocumentsChanged`, on which the workspace writes the
  settings. The recent documents' view (S8 stage 3) reads the list through `Settings::existingRecentDocuments` and each file with
  `readCurvyFileInfo`.
- Other formats (FF-02, `docs/io-plan.md`): the `io` layer's `FormatRegistry` (`io/fileformat.h`, `src/io/fileformat.cpp`, IO-1) picks a
  format by extension (any case) or first bytes, checks the options against the format's `FormatOption`s, reads and writes the files
  (an export through a temporary file renamed over the target) and turns `TaskCancelled` into a result; formats work on bytes. SVG import
  (`io/svg/`, IO-4a) is the one format so far: it builds layers, groups and shape objects with object transforms through the same
  `objecttree` calls the tools use, as one graph edit, then clears the undo stack. SVG export (IO-4b) writes the page as drawn at a
  frame. `document/pagecopy.h` gives that page: `PageCopy` cooks a snapshot copy of the graph (`copyGraphOf`, which RenderJob uses too)
  at any frame, and `pageGeometryOf` / `rendererOf` are the one rule for what the page draws, which `artwork()` and the canvas follow.
  An export reads the document inside `SketchDocument::runLocked`. In the editor (IO-2) `WorkspaceController` keeps the registry
  (`WorkspaceContext::formats`). `DocumentsController::importFile` reads into a scratch document on the worker, and the shown document
  takes it on the UI thread with `SketchDocument::adoptImport`, which moves the graph and its undo snapshot over (`Network::takeContents`) and
  leaves the scratch document blank. `placeFile` (IO-9) uses `io/drawingimport.h`: `readDrawing` reads the same
  way and copies the scratch document's layers on the worker, `placeDrawing` pastes them into the open document as one undo step. Scripts
  (`doc.import_file`, `doc.place`, `doc.export_file`) and `curvyCli --export` use the same functions on the main thread (IO-3). `exportFile` writes inside `runLocked` on the worker, after the export
  options dialog (`ui/dialogs/exportoptionsdialog.h`) built from the format's `FormatOption`s. An export may make several files (EX-23, an SVG
  per artboard): `Exporter::parts` / `writeParts`, named by `FormatRegistry::exportPaths`; `askReplaceFiles` asks about those that exist. An export is drawn
  in memory (`prepareExport`) and written after (`writeExport`); between the two the editor asks about what was drawn as a picture (PN-17: `DrawnPictures`,
  `askPictures`, `ui/dialogs/exportcheckdialog.h`).
- Document metadata (DG-34, `document/documentmetadata.h`): `SketchDocument::metadata()`, setup beside the graph, written into the file's
  `meta` (empty fields left out; the reader drops what it cannot use). Each edit is one undo step through `editMetadata`, which never touches
  `created` / `modified`: `SketchDocument::save` (hiding `newui::Document::save`) stamps those in `writeToFile`, so a `saveCopy` (autosave)
  and the snapshot rewrite leave them as they are. `Settings::defaultAuthor` reaches `newBlank` on New. The Document panel's Metadata tab
  (`ui/panels/metadatatab.h`, MD-2) edits it through those calls and reads it back on `onMetadataChanged`, the panel's refresh and
  `DocumentsController::onSaved`. It does not listen to `onModifiedChanged`, which a save's task fires on its worker thread.
- The recent documents (S8 stage 3): `RecentDocumentsView` (a painted `Control`) draws the snapshots that fit, newest first, centred in the
  middle, then + and the caret; the pointer on them opens its child `RecentDocumentsDock`, a raised, layout-ignored view (newui README
  "Raised views") that paints the magnified row below the bar, the hovered document's preview card (at most 256 x 256, aspect kept) and
  its name with `savedAgoText` (`base/timetext.h`). The arithmetic is in `ui/workspace/dockgeometry.h` (cosine falloff, the row widening
  about the pointer, `DockSpring` stepped every 16 ms by a `postDelayed` timer); `hitsAt` keeps only what it paints, so beside it the canvas
  gets the pointer. Snapshot frames have rounded corners (`paintRecentSnapshot`). `RecentDocumentsController` (a `Controller` the
  workspace makes after the middle's) gives the view its entries: the list from `existingRecentDocuments` (a file that is gone is dropped
  and the settings saved), each file's snapshot and saved time cached per path until its write time changes, the open and unsaved flags; it
  refreshes on `onRecentDocumentsChanged`, `onShown`, the workspace model and `onApplied`. A file whose meta has no snapshot (WR-36) gets one
  drawn, one file per 50 ms post and not while `DocumentsController::busy()`: `drawNextSnapshot` loads it into an owned scratch
  `SketchDocument`, draws it with `renderPageSnapshot` and writes it into the file with `storeSnapshotInFile` (`document/pagesnapshot.h`),
  so later starts read it from the meta. That changes only the meta: the file must be writable, of the current version, unchanged on disk
  since it was read, and give back its own text exactly from `SketchDocument::fileText` with its own `appVersion` and `saved` (FileStamp);
  the new text goes to `<file>.snapshot.tmp` and is renamed over it, the modified time kept. It is not written, the snapshot kept in memory
  only, when it is the open document or `AutosaveController::keptByRunningCurvy` (another curvy holds the lock of an autosave of it). A chosen document goes through
  `DocumentsController::openFile` (the open one only says so); + and the caret raise `onMenu`, which the workspace shows with `presentMenu`.
- Autosave and recovery (DG-19): `AutosaveController` (`ui/workspace/autosavecontroller.h`, a `Controller` the workspace makes after the
  `DocumentsController`) keeps an `autosave` folder beside the settings file (none without a settings path, as in most unit tests). A
  15-second timer calls `autosaveIfDue(now)`: every `Settings::autosaveMinutes`, when autosave is on, the document is modified with edits
  that are neither saved nor autosaved (`GraphDocument::editCount`, bumped by `graphChanged` and `SketchDocument::changed`) and neither
  the documents controller nor the TaskCenter is busy, `DocumentsController::saveCopy` writes it on the worker with newui's
  `Document::saveCopy` (the native writer; the document's path and modified flag stay). The file is `<stem>-<hash of the path>.curvy` for
  a saved document and the first free `Untitled-<n>.curvy` otherwise. Just before any file dialog opens (newui's app-wide
  `Dialog::onFileDialogOpening`; the Windows dialog can crash, EX-36) `autosaveAtOnce()` writes it on the calling thread if there are such
  edits. It comes with a `.source` file beside it naming the document's own file; the
  document's own file is never written. While a document has an autosave, its curvy holds `<autosave>.lock` (newui `FileLock`, an
  exclusive open handle the system lets go of when the process ends, a crash included): `leftovers()` skips an autosave whose lock is
  held, so a second running curvy does not offer the first one's live autosave, and `fileFor` gives a name another curvy holds a `-2`. A save that leaves the document clean, a New or an Open (a new `replaceCount`) and closing the
  window (`frameShouldClose`, after its changes were saved or discarded) delete it; a crash leaves it. At start the workspace posts
  `offerRecovery`: the files left are listed in one Yes/No question (`askRecover`, a message box unless a test answers): Yes opens the
  newest with `DocumentsController::recoverFile` (newui's `Document::recover`: the copy is read, the document takes its own path back
  and is modified; the title says "(recovered)" until it is saved or replaced; the autosave stays its autosave), the others are offered
  again next time; No deletes them all. Tests: `tests/test_autosave.cpp`, GUI `tests/gui/test_curvy_autosave.py`.
- Palettes import from `.ase` and `.aco` (`swatchimport.h`); a trace image is placed from PNG, JPEG, BMP or QOI.
- Frames render to EXR or PNG through the `imageOut` node and `RenderJob`, from the editor or headless with `curvyCli`
  (`render-output.md`, `curvy-cli.md`).
- PDF and Illustrator files are read by `PdfFormat` (`src/io/pdf/`), an artboard and a layer per page, side by side (`file-formats.md`). For a file of
  several pages `DocumentsController::choosePages` counts them on the worker, then asks which to read (`askPages`, the page dialog) before
  the import or place task starts.
- PDF is written by the same `PdfFormat` (`pdfwriter.cpp`), a page per artboard as drawn at a frame (`file-formats.md`).
- Image and EPS export are planned commands only; the v1 code for EPS is in `attic/v1-io` and is not built.

## 11. Services

- `Settings`: the per-user preferences file (json5) plus window and dock state.
- `TaskCenter`: queued tasks on a worker thread with a main-thread API, over `base/BackgroundTask` and `TaskProgress` (`task-center.md`).
- `MessageLog`: kept info, warning and error messages; passing hints go to `WorkspaceModel::say` instead.

## 12. Other documents

| Document | What it covers |
| --- | --- |
| `native-format.md` | the `.curvy` file format |
| `tool-index.md`, `tools.md` | the tools and their keys; the tool system |
| `command-index.md`, `actions-plan.md` | the commands and their keys; actions and the registry |
| `py-curvy-module.md` | the Python wrapper |
| `docks-and-panels.md` | dock areas and panels |
| `task-center.md` | background tasks and messages |
| `render-output.md`, `curvy-cli.md` | rendering frames; the headless renderer |
| `v2-objects-plan.md`, `node-only-plan.md` | how the document became only its graph |
| `view-ownership-plan.md`, `cleanup-plan.md` | the open code-quality work |
| `design.md` | research notes and the phased plan |
