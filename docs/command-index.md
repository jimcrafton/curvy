# Command index

The master list of editor commands (the strings `WorkspaceController::runCommand` takes). **Update this file whenever a command is added,
renamed, rebound, wired or removed.** Tools are described in `docs/tool-index.md`, the rings in `docs/ring-menus.md`, the planned command
registry and Keyboard settings page in `docs/actions-plan.md` (tracker AC-01).

Last updated 2027-01-01 (PN-12: `tool.gradient`, G on the canvas, and `options.gradient` added); before that 2026-12-31 (TC-20: `view.toggleGrid`, Ctrl+', and `view.snapToGrid`, Ctrl+Shift+', added); before that 2026-12-30 (DG-55: `symbol.make`, `symbol.edit`, `symbol.detach`, `symbol.done`, `ring.symbol`, `panels.symbols` added); before that 2026-12-29 (PI-28: `view.snapToArtwork` and `view.smartGuides` added; PI-27: `path.makePath` and `node.add.edit` added; the `path.*` commands ask before they change a live shape; PI-26: `path.*` (Join Ctrl+J, canvas) and `ring.points` added); before that 2026-12-28 (PI-25: `tool.pen` wired (P); `edit.undo` takes back the last point of a path being drawn; PI-24: `tool.directSelect` wired (A), `view.allHandles` added, `edit.delete` deletes the selected points with Direct Select; DG-54: `trace.toImage` added; DG-53: `file.saveAs` (Ctrl+Shift+S), `file.placeLinkedImage`, `image.replace`, `image.relink`, `image.embed` added; `file.placeImage` wired); before that 2026-12-27 (TX-17: `ring.textAnimate`, `text.animate.*`); before that the same day (TX-16: `text.toOutlines` wired); before that the same day (TX-15: `text.toPath` wired, its ring slot says To path or Detach); before that the same day (TX-14: `text.font` opens the font card, Ctrl+T, canvas and graph); before that 2026-12-26 (TX-13: `text.edit`, `text.font`, `text.style`, `text.align`, `text.fill`, `text.clearKerning`, `view.kerning`, `view.typographyGuides`, `ring.text`; planned `text.toPath`, `text.toOutlines`); before that (TX-12: `tool.text` (T, canvas) wired and out of the planned list, `text.undo` / `text.redo` also for text typed on the canvas); before that (TX-11: `node.add.curvyText`, `node.add.curvyGlyphs`); before that 2026-12-25 (EX-33: `view.previewMotionBlur`); before that EX-32: `object.addLight`, `node.add.curvyFlare`; before that EX-31: `tool.focus`, F, canvas; before that 2026-12-24 (EX-29: `node.add.curvyBloom`, `node.add.curvyFringe`, `node.add.curvyGrain`); before that EX-27 (`view.cameraEffects`, `panels.effects`, `ring.nodes.image` in the place of `ring.nodes.files`, `node.add.curvyGrade`, `node.add.curvyVignette`); before that 2026-12-23 (EX-26: `camera.parallax`, `panels.sideView`); before that EX-25: `camera.add`, `camera.view`, `camera.delete`; before that 2026-12-22 (EX-22: `tool.artboard` (O, canvas), `doc.newArtboard` wired, `options.artboard`, `artboard.*`, `ring.artboard`, `ring.newArtboard`); before that 2026-12-21 (IO-6: `file.exportPdf` wired (Export ring P); before that IO-5: `file.importPdf` wired (Import ring F); before that IO-9: `file.place` (Import ring L); before that 2026-12-20 IO-2: `file.import` (New ring I, instead of `file.importPdf`), `file.export`, `file.importSvg` (Import ring S), `file.exportSvg` (Export ring S); `file.open` reads the other formats too; before that AN-22: `param.copyReference`, `param.pasteReference`, `param.pasteReferenceAbsolute`; before that AN-19: `layers.add`, `layers.remove`, `layers.mergeDown`, `layers.bake`, `layers.next`, `layers.previous`,
`layers.toggleMute`, `layers.toggleSolo`, `layers.toggleLock`, `panels.animLayers`; before that 2026-12-19 TC-15: `tool.polygon` (Y, canvas), `tool.star` (Shift+Y, canvas), `tool.line` (\, canvas), `options.polygon` and `options.star` wired and out of the planned list; GD-17: `graph.browseNodes.favourites`, Ctrl+B in the node browser, six Add node ring keys changed with the new labels; GD-16: `graph.browseNodes` wired, `graph.browseNodes.<category>`, Ctrl+L in the node browser; before that GD-15: `graph.addAfter` (A), `graph.browseNodes` planned, `ring.nodes` and its category rings; before that GD-14: the `node.add.<type>` family; before that 2026-12-16 DG-39: `select.transformMode` (`` ` ``, canvas), `select.objectMode`, `select.localMode`, `workspace.draw`,
`workspace.animate`; before that 2026-12-14 TC-14: `tool.rect` (R, canvas) and `tool.ellipse` (E, canvas) wired and out of the planned list, `options.rect` added; before that ED-06: `edit.duplicate` repeats a Select tool Alt-drag; before that 2026-12-13 scrub designer stage 3: `scrubs.designer`; stage 1: `scrubs.reload`; before that 2026-12-12 the Outline panel, shell plan S6: `panels.outline`, `outline.newLayer`, `outline.newGroup`, `outline.delete`; before that the colour button, shell plan S3: `card.color` and `card.stroke` wired, `color.swap` (X) added; before that the shell S1/S4 review: `panel.activity`, `panel.preview`, `panel.xsheet` removed, `panels.<id>` expands the panel it shows,
the Timeline panel is titled "Frame range"; before that the toolbox, shell plan S4: planned `tool.directSelect`, `tool.pen`, `tool.scissors`, `tool.eraser`, `tool.shapeBuilder`,
`tool.eyedropper`, `tool.lasso`, `tool.artboard`, `tool.rotate`, `tool.scale`, `tool.reflect`, `tool.hand`, `tool.zoom`; before that the top bar, shell plan S1: `app.about`, `panels.<id>`, `panels.resetLayout`, `script.run`, `script.openFolder`; `view.toolbar`, `view.graph`, `view.timeline` are switches now; before that 2026-12-11: `rings.import`, `rings.export` and the Settings dialog's Rings page; `rings.designer`, the user's own `ring.*`, switch commands report on / off to the rings; `rings.resetAll`; before that 2026-12-10: `ring.node`, `rings.reload`, rings from `Resources/rings.json5`, `tool.dimension`, `view.toggleDimensions`). Since 2026-11-22 a command is **wired** when it is registered in `CommandRegistry`
(`include/curvy/services/commandregistry.h`, filled by `WorkspaceController::registerCommands`, which has each feature controller add its own block);
the `runCommand` if-chain is gone. This file is the inventory (plan phase 1) the registry's ids, titles and categories were taken from.

**Hotkeys.** There are no global hotkeys yet: commands are reached from rings (Space tap, or a secondary press on the canvas) and from the
graph view's node ring. The "Hotkey" column gives the key as `Ring + letter`, which works only while that ring is open (Shift + letter = the
slot's option box). A key written bare (`D`) works directly in the context named. "none" = no key at all (reachable only by a ring click or
from code). Status: **wired** = does something, **dimmed** = a ring slot exists but the command is not built yet (the ring shows it
disabled). A dimmed command is registered as a disabled `planned` entry, so the command palette and the Keyboard page list it; running it only says it is not built yet.

## Files and documents

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `file.open` | Open a document (file dialog listing `.curvy` and the readable formats); a file of another format (SVG) is imported as `file.import` does | New ring O; Document ring O | wired |
| `file.save` | Save the document | Document ring S | wired |
| `file.saveAs` | Save the document in another file; the dialog's second file type puts embedded pictures in a folder beside it (`drawing.assets`) instead of in the file (DG-53) | Ctrl+Shift+S | wired |
| `file.import` | Import a drawing of another format (SVG) as a new untitled, modified document: asks to save the open one first, reads the file on a background task (progress, Esc cancels), warnings to the message log with a hint line (`docs/io-plan.md` IO-2) | New ring I | wired |
| `file.importSvg` | `file.import` with the file dialog listing SVG only | Import ring S | wired |
| `file.place` | Place a drawing of another format (SVG) in the open document: read on a background task (progress, Esc cancels), then its layers go on top of the document's as one undo step "Place drawing.svg" and are selected; centred on the pointer when it is over the page, else in the middle of the view; the page and metadata stay the document's own (`docs/io-plan.md` IO-9) | Import ring L | wired |
| `file.export` | Export to another format: the save dialog lists the writable formats (the extension picks one), then the export options dialog built from the format's options (remembered for the session), then the export on a background task with the document locked; what the format can only have as a picture is asked about before the file is written | - (palette) | wired |
| `file.exportSvg` | `file.export` with the save dialog listing SVG only | Export ring S | wired |
| `dialog.new` | New document dialog | New ring hub "Create..." | wired |
| `dialog.setup` | Document setup dialog | Document ring hub "Setup..." | wired |
| `dialog.settings` | Settings dialog | New ring S; View ring S | wired |
| `new.letter` | New document, Letter (612 x 792) | New ring 1 | wired |
| `new.a4` | New document, A4 (595 x 842) | New ring 2 | wired |
| `new.fullhd` | New document, Full HD (1920 x 1080) | New ring 3 | wired |
| `new.square` | New document, Square 1080 | New ring 4 | wired |
| `file.importPdf` | `file.import` with the open dialog listing PDF / Illustrator files only: a new document, an artboard and a layer per page, side by side; a file of several pages opens the page dialog first (as do `file.open`, `file.import` and `file.place`) | Import ring F | wired |
| `file.placeImage` | Place a picture (PNG, JPEG, WebP, TIFF, BMP) as an image on top of the active layer or group, embedded, centred as `file.place`; one undo step "Place photo.png". `file.place` and files dropped on the canvas do the same for pictures (DG-53) | Import ring P | wired |
| `file.placeLinkedImage` | The same, linked to its file | Import ring K | wired |
| `image.replace` | Show another picture file in the images selected, embedded or linked as the first is; also the Node panel's Replace button | | wired |
| `image.relink` | Find the missing file of the image selected, for every image linked to it; also the Node panel's Relink button and a double-click on the mark of a missing picture in the Outline | | wired |
| `image.embed` | Take the linked files of the images selected into the document; also the Node panel's Embed button | | wired |
| `file.traceImage` | Trace a picture | Import ring T | dimmed |
| `file.exportImage` | Export image | Export ring I | dimmed (port from `tmp/`) |
| `file.exportPdf` | Export PDF, a page per artboard: `file.export` with the save dialog on PDF, then the options dialog | Export ring P | wired |
| `file.exportEps` | Export EPS | Export ring E | dimmed |
| `file.exportArtboards` | Export artboards | Export ring A; Artboard ring E | dimmed |
| `file.renderOutput` | Render output to disk: the frames of the document's image output node (made beside the saved document, or where a save dialog says, when there is none), from a copy of the graph, queued on the TaskCenter so the document stays free; the outcome goes to the message log (see `docs/render-output.md`, `docs/task-center.md`); the Node panel's Render frames to disk button does the same for the output node it shows | Export ring R | wired |
| `tasks.cancelAll` | Cancel all background tasks (renders): the queued ones are dropped, the running one stops between frames; says how many (allowed while busy; see `docs/task-center.md`) | - (Activity panel's Cancel all button) | wired |

## Artboards

`artboard.*` act on the selected artboard, else on the active one (`ArtboardsController`, EX-22).

| Command | What it does | Hotkey / ring | Status |
| --- | --- | --- | --- |
| `doc.newArtboard` | Opens the New artboard ring where the Document ring opened (else at the pointer) | Document ring A | wired |
| `artboard.new.letter` / `artboard.new.a4` / `artboard.new.fullhd` / `artboard.new.square` | A new artboard 612 x 792, 595 x 842, 1920 x 1080 or 1080 x 1080 points, centred on that point and moved right past what it would overlap | New artboard ring 1 / 2 / 3 / 4 | wired |
| `artboard.new.same` | The same, the size of the selected or active artboard | New artboard ring S | wired |
| `artboard.new.custom` | The New Artboard dialog: name, size, background | New artboard ring C | wired |
| `artboard.fitToArt` | Makes it the box of the artwork on it | Artboard ring F | wired |
| `artboard.duplicate` | A copy to its right, with its artwork while `artboard.moveArtwork` is on (`edit.duplicate`, Ctrl+D, does this for a selected artboard) | Artboard ring D | wired |
| `artboard.rename` | Shows the Document panel and renames it there in place | Artboard ring N | wired |
| `artboard.orientation` | Swaps its width and height | Artboard ring O | wired |
| `artboard.background` | White, transparent, dark, and white again | Artboard ring B | wired |
| `artboard.delete` | Deletes it; the artwork stays (`edit.delete` does this for a selected artboard) | Artboard ring X; Delete / Backspace in the Artboard tool | wired |
| `artboard.moveArtwork` | Switch (setting `artboardsMoveArtwork`): moving or duplicating an artboard takes the artwork whose middle is on it | Document panel; the Artboard tool's options | wired |

## Cameras

`CamerasController`, EX-25 and EX-26. A document has no camera until `camera.add`.

| Command | What it does | Hotkey / ring | Status |
| --- | --- | --- | --- |
| `camera.add` | "New camera": one that frames the active artboard exactly; it is selected and becomes the active camera. The top bar's View menu | View ring W; Timeline rows ring W | wired |
| `camera.view` | "Camera view", a switch: the canvas shows what the active camera sees, and nothing can be picked or edited there; Esc leaves it too. Disabled without a camera. The top bar's View menu; the timeline bar's button (shown while there is a camera) | 0, on the number pad or the top row (canvas); View ring C; Timeline rows ring C | wired |
| `view.cameraEffects` | "Effects in Camera view" (EX-27), a switch, on by default and not saved: Camera view sends the picture through the document's image effects, or shows it as it is drawn. The Preview panel and renders always have the effects. Enabled in Camera view only. The top bar's View menu; the timeline bar's Effects button (beside Camera view) | none (command palette; bindable on the Keyboard page) | wired |
| `view.previewMotionBlur` | "Preview motion blur" (EX-33), a switch: Camera view shows the current frame with the active camera's motion blur, drawn once as a background task, until the time moves, the document changes, another camera becomes active or Camera view is left; again goes back. Says so when the camera's motion blur is off. Enabled in Camera view only. The top bar's View menu; the timeline bar's button beside Effects | none (command palette; bindable on the Keyboard page) | wired |
| `camera.parallax` | "Show parallax" (EX-26), a switch, off by default: the canvas draws each layer where the active camera sees it by its depth. While it shows, artwork cannot be picked or edited, but the camera's frame can still be moved. Disabled without a camera; ends with the last camera and with the document. The top bar's View menu; the Side view panel's button | none (command palette; bindable on the Keyboard page) | wired |
| `camera.delete` | Deletes the selected camera, else the active one (`edit.delete` does this for a selected camera) | Delete / Backspace with a camera selected | wired |

## Rings (open another ring)

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `ring.new` | New ring (the ring shown when no document is open) | Document ring N | wired |
| `ring.create` | Create ring: shape tools and Select | Space tap over the page (no shape under the pointer) | wired |
| `ring.document` | Document ring | Space tap over the grey workspace around the page; Back from Export / Import / View | wired |
| `ring.export` | Export sub-ring | Document ring E | wired |
| `ring.import` | Import sub-ring | Document ring I | wired |
| `ring.view` | View sub-ring | Document ring V; Back from Rulers | wired |
| `ring.rulers` | Rulers / guides sub-ring | View ring G | wired |
| `ring.object` | Object ring | Space tap over a shape (selects it first) | wired |
| `ring.points` | Points ring (the context `overPoint`: Direct Select or the Pen, over a point or with points selected; PI-26) | none | wired |
| `ring.text` | Text ring (the context `overText`: the pointer over a text; TX-13) | none | wired |
| `ring.textAnimate` | Animate sub-ring of the text ring (TX-17) | Text ring M | wired |
| `ring.arrange` | Arrange sub-ring | Object ring 1 | wired |
| `ring.symbol` | Symbol sub-ring (DG-55) | Object ring S | wired |
| `ring.trace` | Trace ring (opens by itself while a trace tool is current) | Document ring T chooses the Trace line tool, which opens it | wired |
| `ring.traceDraw` | Trace Draw sub-ring | Trace ring D | wired |
| `ring.traceLayer` | Trace Layer sub-ring | Trace ring hub "Layer..." | wired |
| `ring.timeline` | Timeline ring (hub titled with the number of selected keys, or "Timeline"); opens where it last opened | Space over the timeline, a right press (pen barrel) on its lanes, a tap on keys already selected | wired |
| `ring.timelineEase` | Timeline Ease sub-ring (Linear, Smooth, Step) | Timeline ring E | wired |
| `ring.timelineScale` | Timeline Scale sub-ring (50%, 80%, 125%, 200%) | Timeline ring S | wired |
| `ring.timelineRows` | Timeline Rows sub-ring (Selected / All, Pin) | Timeline ring hub "Rows..." | wired |
| `ring.node` | Node ring (hub titled with the selected node's name) | Space or a right press over the graph with a node selected | wired |
| `rings.reload` | Read the ring menus again (`Resources/rings.json5` and the user's `rings.json5` beside the settings), register a command for a new ring and log what the files get wrong | - (palette) | wired |
| `scrubs.reload` | Read the scrub keys again (`Resources/scrubs.json5` and the user's `scrubs.json5` beside the settings) and log what the files get wrong | - (palette) | wired |
| `scrubs.designer` | Design the scrub keys: opens the scrub designer window (a draft of the scrub set with a sample shape and the real chip, made live by Save) | - (palette) | wired |
| `rings.resetAll` | Put every ring menu back as shipped: drops the user's ring overrides and own rings, and removes their `rings.json5` | - (palette) | wired |
| `rings.designer` | Design the ring menus: opens the ring designer window (a draft of the rings, made live by Save); also Settings > Rings, Open designer | - (palette) | wired |
| `rings.import` | Import a ring file: replaces your ring changes and own rings with the file's (asks for the file; what it skips goes to the message log) | - (palette); Settings > Rings | wired |
| `rings.export` | Export your ring changes and own rings to a ring file (asks where) | - (palette); Settings > Rings | wired |
| `ring.<yours>` | Opens a ring of the user's own (made in the designer or with `curvy.rings.add_ring`); registered when the ring is made and removed with it | - (a slot, a context or the palette) | wired |

Every `ring.*` command is registered from `Resources/rings.json5` (one per ring of the file); adding a ring there adds its command.

## Tools and options cards

Details of each tool are in `docs/tool-index.md`. `tool.*` makes the tool current; `options.*` makes it current and opens its options card.

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `tool.select` | Select tool | V (canvas); Create ring V; Trace ring X (Done) | wired |
| `options.select` | Select tool options card | Create ring Shift+V | wired |
| `tool.directSelect` | Direct Select tool (selects and edits the points of paths) and its card; PI-24 | A (canvas); Create ring A; toolbox | wired |
| `tool.pen` | Pen tool (draws paths, draws on from their ends, adds, deletes and converts points); PI-25 | P (canvas); Create ring N; toolbox | wired |
| `tool.dimension` | Dimension tool (shows and edits the selection's sizes) | M (canvas); Create ring M | wired |
| `tool.traceLine` | Trace line | L (trace); Document ring T; Trace Draw ring L | wired |
| `tool.traceRect` | Trace rectangle | R (trace); Trace Draw ring R | wired |
| `tool.traceEllipse` | Trace ellipse | E (trace); Trace Draw ring E | wired |
| `tool.tracePolyline` | Trace polyline | P (trace); Trace Draw ring P | wired |
| `options.tracePolyline` | Polyline options card | Trace Draw ring Shift+P | wired |
| `tool.traceCurve` | Trace curve | C (trace); Trace Draw ring C | wired |
| `options.traceCurve` | Curve options card | Trace Draw ring Shift+C | wired |
| `tool.traceArc` | Trace arc | A (trace); Trace Draw ring A | wired |
| `options.traceArc` | Arc options card | Trace Draw ring Shift+A | wired |
| `tool.traceDimension` | Trace dimension (figures on trace shapes) | M (trace); Trace ring M | wired |
| `tool.traceSelect` | Trace select | S (trace); Trace ring S | wired |
| `tool.tracePerspective` | Perspective rig (opens the setup picker while the rig has no points) | G (trace); Trace ring P | wired |
| `options.tracePerspective` | Perspective options card (Setup, Spacing, Guide style) | Trace ring Shift+P | wired |
| `tool.rect` | Rectangle tool (drag a live rectangle; TC-14) | R (canvas); Create ring R; toolbox | wired |
| `options.rect` | Rectangle options (corner radius for the next rectangle) | command palette | wired |
| `tool.ellipse` | Ellipse tool (drag a live ellipse; TC-14) | E (canvas); Create ring E; toolbox | wired |
| `tool.polygon` | Polygon tool (drag a live polygon from its centre; TC-15) | Y (canvas); Create ring P; toolbox | wired |
| `options.polygon` | Polygon options (sides and corner radius for the next polygon) | Create ring Shift+P | wired |
| `tool.star` | Star tool (drag a live star from its centre; TC-15) | Shift+Y (canvas); Create ring S; toolbox | wired |
| `options.star` | Star options (points, inner % and corner radius for the next star) | Create ring Shift+S | wired |
| `tool.line` | Line tool (drag a live line from end to end; TC-15) | \ (canvas); Create ring L; toolbox | wired |
| `tool.pencil` | Freehand | B (canvas); Create ring B | wired |
| `options.pencil` | Freehand options | Create ring Shift+B | wired |
| `tool.paintbrush` | Paintbrush (calligraphic nib) | Shift+B (canvas) | wired |
| `options.paintbrush` | Paintbrush options | - | wired |
| `tool.scatter` | Scatter Brush (copies of a shape along the stroke) | - | wired |
| `options.scatter` | Scatter Brush options | - | wired |
| `library.show` | Show the input asset library graph | - | wired |
| `library.back` | Back to the document graph (also the "Back to document" button of the library banner) | Alt+Left (graph context) | wired |
| `library.newAsset` | New input asset (in the library graph) | - | wired |
| `library.publish` | Publish an asset subnet: the one holding the selection, else the one the view is inside, else the only one with unpublished changes. Also the library banner's Publish button, beside its unpublished marker (any asset; a new one gets category Input, a registered one keeps its category). Also the Assets panel "..." menu line "Publish to library", which acts on the selected asset | - | wired |
| `library.revert` | Revert the selected asset subnet to its published version (also the panel menu line "Revert to published version") | - | wired |
| `library.duplicate` | Duplicate the selected asset subnet (also the panel menu line "Duplicate") | - | wired |
| `library.restoreDefault` | Restore the shipped version of the selected asset (also the panel menu line "Restore shipped version") | - | wired |
| `library.updateStrokes` | Update strokes made with the selected input asset (a published subnet in the library graph, or a stroke in the document graph) | - | wired |
| `tool.text` | Text tool (click to type, drag a box, click a curve for text on it, click a text to edit it; TX-12, TX-15) | T (canvas); Create ring T; toolbox | wired |
| `dialog.shape` | Shape options (hub of the Create ring) | Create ring hub | dimmed |
| `tool.scissors` | Scissors | toolbox | dimmed |
| `tool.eraser` | Eraser | toolbox | dimmed |
| `tool.shapeBuilder` | Shape builder | toolbox | dimmed |
| `tool.eyedropper` | Eyedropper | toolbox | dimmed |
| `tool.lasso` | Lasso | toolbox | dimmed |
| `tool.gradient` | Gradient tool | G (canvas); toolbox | wired |
| `options.gradient` | Gradient tool options (fill or stroke, several shapes) | command palette | wired |
| `tool.artboard` | Artboard tool | O (canvas); toolbox | wired |
| `tool.focus` | Focus tool: opens Camera view; a click focuses the active camera on the layer clicked. Disabled without a camera | F (canvas); the top bar's View menu ("Focus tool") | wired |
| `options.artboard` | Artboard tool options | - | wired |
| `tool.rotate` | Rotate | toolbox | dimmed |
| `tool.scale` | Scale | toolbox | dimmed |
| `tool.reflect` | Reflect | toolbox | dimmed |
| `tool.hand` | Hand | toolbox | dimmed |
| `tool.zoom` | Zoom | toolbox | dimmed |

Every `tool.*` command above except the trace tools and `tool.focus` also has a button in the toolbox (the left dock, shell plan S4), which runs it; a dimmed one's
button is dimmed and takes no click.

## Select

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `select.by` | Show the Select by panel | Select options card "By..." button | wired |
| `select.transformMode` | DG-39: switch what the Select tool, the Transform panel's active page, the dimensions' pivots, K and the offsets change between Object (the shape object's own transform: handles in the `objectMode` colour) and Local (the shape's local transform); a switch, ticked in Object mode. The Select options card's first row | `` ` `` (canvas) | wired |
| `select.objectMode` | DG-39: the Select tool changes objects' own transforms | none (command palette) | wired |
| `select.localMode` | DG-39: the Select tool changes shapes' local transforms | none (command palette) | wired |
| `outline.newLayer` | A new layer on top, selected (so it is the active layer); one undo step. The Outline panel's Layer button | none (command palette) | wired |
| `outline.newGroup` | A new group in the selected layer or group, else the active layer (a layer is made when there is none); selected. The Outline panel's Group button | none (command palette) | wired |
| `outline.delete` | Delete the rows selected in the Outline panel (a shape row takes its whole chain), one undo step. The Outline panel's Delete button | none (command palette) | wired |
| `select.similar` | Select shapes sharing the selection's value | Select options card "Similar" button | wired |

## View

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `view.fitPage` | "Fit artboard": zoom to fit the active artboard. The top bar's View menu | View ring A | wired |
| `view.fitAll` | "Fit all artboards": zoom to show every artboard. The top bar's View menu | View ring 0 | wired |
| `view.nextArtboard` / `view.previousArtboard` | Make the next / previous artboard in page order active and fit it, going round at the ends; disabled with one artboard. The top bar's View menu | Page Down / Page Up (canvas) | wired |
| `view.toolbar` | Show / hide the left dock, which holds the toolbox and shows by default; a switch (ticked while the dock shows). The top bar's View menu, "Toolbox" | View ring T | wired |
| `view.properties` | Show / hide the right dock | View ring P | wired |
| `topBar.middle.path` | The middle of the top bar shows Path and search (the isolation path, or the subnet path while the graph shows, and a search field that opens the command palette); a switch, saved as `workspace.topBarMiddle`. The top bar's mode button, "Path and search" | none | wired |
| `topBar.middle.recent` | The middle of the top bar shows the recent documents (the default; empty until S8 stage 2); a switch. The top bar's mode button, "Recent documents" | none | wired |
| `view.theme` | Toggle dark / light theme (allowed while busy) | View ring L | wired |
| `view.graph` | Show / hide the node graph (allowed while busy); a switch. The top bar's View menu, "Graph" | View ring N; Tab (graph context; in the canvas the key filter still handles it) | wired |
| `workspace.draw` | DG-39: the Draw workspace: hides the timeline and puts the Select tool in Local mode; kept in the settings (`workspace.workspaceKind`) and applied at start-up. The top bar's View menu, "Draw workspace" (ticked when chosen) | none | wired |
| `workspace.animate` | DG-39: the Animate workspace: shows the timeline and puts the Select tool in Object mode; kept like `workspace.draw`. View menu, "Animate workspace" | none | wired |
| `view.timeline` | Show / hide the timeline, in the bottom dock (hidden by default, saved with the docks; hiding it stops playback); a switch. The top bar's View menu, "Timeline" | View ring M | wired |
| `panels.<id>` | Show / hide one panel (`document`, `node`, `transform`, `toolOptions`, `select`, `assets`, `pyconsole`, `pyeditor`, `timeline` (titled "Frame range"), `activity`, `preview`, `xsheet`, `outline`, `animLayers` (titled "Anim Layers", AN-19: starts collapsed, the Animate workspace shows it and Draw puts it away), `sideView` (titled "Side view", EX-26: starts collapsed, only while the document has a camera), `effects` (titled "Effects", EX-27: starts collapsed), `symbols` (titled "Symbols", DG-55: starts collapsed); the Python two only with Python); a switch, ticked while the panel is not put away. A panel it shows is expanded, and a docked one opens the right dock and is scrolled into view (allowed while busy). The only command per panel: `panel.activity`, `panel.preview`, `panel.xsheet` were removed 2026-12-12. The top bar's Panels menu; `pyeditor` and `pyconsole` are also the Scripts menu's "Script editor" and "Console" | none (command palette; bindable on the Keyboard page) | wired |
| `panels.resetLayout` | Every panel back as the panel table has it: docked in the table's order, shown, collapsed as its row says, the right dock open (heights the user dragged stay). The Panels menu's last line (allowed while busy) | none | wired |
| `app.about` | Open / close the About card (versions, app and artwork memory, shapes / points, last cook pass, frame time, threads and tasks; Copy to clipboard). The top bar's logo; Escape or the card's x closes it (allowed while busy) | none | wired |
| `view.toggleDimensions` | Dimensions while drawing on / off (`Settings::showDimensions`, saved; also the Settings dialog toggle). Shape-making tools are to show and offer the new shape's sizes while it is on; none reads it yet (Rectangle / Ellipse will). The Dimension tool shows sizes either way | View ring D | wired |
| `view.kerning` | Kerning ticks on / off (`Settings::showKerning`, saved): a tick on every gap of the selected texts with the Select tool; dragging one sideways kerns that pair (TX-13) | Rulers ring K | wired |
| `view.allHandles` | Direct Select shows every handle of the chosen paths, not only those at the selected points (`Settings::showAllHandles`, saved; PI-24) | none (command palette; the tool's card) | wired |
| `view.typographyGuides` | Typography guides on / off (`Settings::showTypeGuides`, saved): baseline, x-height and cap height of the selected or edited text. They also show while its size or leading is scrubbed (TX-13) | Rulers ring T | wired |
| `timeline.play` | Play / stop the animation by the wall clock, whole frames, looping over the work range (the frame range without one), or stopping on its last frame with Loop off; shows the timeline (needs a document, like the other `timeline.*` commands); also the timeline's Play button | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.loop` | Loop playback on / off (on by default, not saved); also the timeline's Loop button | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.previousFrame` | Previous frame | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.nextFrame` | Next frame | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.firstFrame` | First frame of the work range (of the animation without one) | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.lastFrame` | Last frame of the work range (of the animation without one) | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.setWorkStart` | Start the work range at the current frame | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.setWorkEnd` | End the work range at the current frame | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.clearWorkRange` | Clear the work range | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.key` | Key the move, turn, scale and skew of the selection at the current frame, one undo step: a layer's or group's transform, a shape's local transform (made when it has none) | K (canvas) | wired |
| `timeline.unkey` | Remove the selection's transform keys at the current frame, one undo step (the last key leaves the value as a plain number) | Shift+K (canvas) | wired |
| `timeline.autoKey` | Auto-key on / off: while on, an edit of a parameter that is not keyed makes a key at the current frame (not saved); also the Timeline panel's Auto-key switch | none (command palette; bindable on the Keyboard page) | wired |
| `timeline.easeLinear` / `timeline.easeSmooth` / `timeline.easeStep` | Set the interpolation after each selected key (Step holds the value), one undo step; disabled with no key selected | Ease ring L / S / T | wired |
| `timeline.easeBezier` | Make the segment after each selected key bezier with the shape it has now (handles added where the curve already is), one undo step | Ease ring B | wired |
| `timeline.easeIn` / `timeline.easeOut` / `timeline.easeInOut` | Ease into / out of / into and out of each selected key: the segments on that side become bezier, the key's handle goes flat reaching half the segment (`TimelineController::kEaseInfluence`), one undo step | Ease ring I / O / N | wired |
| `timeline.autoTangents` | Give the selected keys automatic tangents (slopes from the neighbouring keys, flat at peaks and ends, no overshoot); the segments on both sides become bezier, one undo step | Ease ring A | wired |
| `timeline.copyKeys` | Copy the selected keys (values, ease, spacing); disabled with no key selected | Timeline ring C | wired |
| `timeline.pasteKeys` | Paste the copied keys on the parameters they came from, the earliest at the playhead, one undo step; a key already there is replaced; parameters gone or driven by an expression are skipped; the pasted keys become the selection. Disabled until something is copied; New / open forgets the copy | Timeline ring V | wired |
| `timeline.deleteKeys` | Delete the selected keys, one undo step (a parameter's last key leaves a plain number) | Timeline ring X | wired |
| `timeline.scaleKeys50` / `80` / `125` / `200` | Scale the selected keys' timing about the playhead, one undo step, keys on whole frames | Scale ring 1 / 2 / 3 / 4 | wired |
| `timeline.scope` | Timeline rows: the selection's layers / all layers | Rows ring A | wired |
| `timeline.pin` | Pin the timeline rows to the objects selected now / follow the selection again (New / open unpins) | Rows ring P | wired |
| `timeline.curves` | Switch the timeline between Keys and Curves mode (the ring slot reads "Keys" in Curves mode); shows the timeline when hidden | Timeline ring U | wired |
| `timeline.fullView` | The timeline over the canvas area with a "Canvas > Dope sheet" crumb, the bottom dock collapsed meanwhile; leaving puts both back. Needs an open document; showing the graph leaves it | Timeline ring F; Tab over the timeline (and Tab, Esc or a click on the crumb to leave) | wired |
| `timeline.normalise` | Curves mode: each curve spans the height / one shared value scale with a value axis (the bar's Normalise) | Rows ring N | wired |
| `timeline.fit` | Curves mode: frame the shown curves again (the bar's Fit); disabled in Keys mode | Rows ring T | wired |
| `view.renderer` | Switch the document's renderer between the full Render node and the outline-only Proxy Renderer (one undo step; disabled while there is no render node) | none (command palette; bindable on the Keyboard page) | wired |
| `view.toggleRulers` | Show / hide rulers | Rulers ring R | wired |
| `view.toggleGuides` | Show / hide guides | Rulers ring G | wired |
| `view.lockGuides` | Lock / unlock guides | Rulers ring L | wired |
| `view.clearGuides` | Delete all guides | Rulers ring C | wired |
| `view.snapToArtwork` | Snap to the artwork's anchors, midpoints, paths, boxes and baselines on / off (`Settings::snap.artwork`, saved, on by default) | Rulers ring A; the View menu | wired |
| `view.smartGuides` | Line up with the artwork's anchors, corners and centres on / off (`Settings::snap.smartGuides`, saved, on by default) | Rulers ring S; the View menu | wired |
| `view.toggleGrid` | Show / hide the grid (`Settings::gridVisible`, saved); it shows while Snap to grid is on whatever this says | Ctrl+' (global); Rulers ring D; the View menu | wired |
| `view.snapToGrid` | Snap to the grid's lines on / off (`Settings::snap.grid`, saved, off by default; the distance is Settings > Drawing) | Ctrl+Shift+' (global); Rulers ring N; the View menu | wired |
| `view.resetRulerOrigin` | Ruler origin back to the active artboard's top left corner | Rulers ring O | wired |

## Scripts

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `script.run` | Run script...: choose a `.py` file and run it in the console panel, as a Scripts menu line does; it becomes the first recent script (`Settings::recentScripts`, five kept) | none (command palette; bindable on the Keyboard page) | wired |
| `script.openFolder` | Open the user's scripts folder (beside the settings file) in Explorer, making it first | none | wired |

The top bar's Scripts menu lists the recent scripts, the scripts folder and the samples (each runs its file; these lines are files, not
commands), then `script.run`, `panels.pyeditor` ("Script editor"), `panels.pyconsole` ("Console") and `script.openFolder`.

## Trace layer and snapping

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `view.toggleTrace` | Show / hide the trace layer | Trace Layer ring H | wired |
| `trace.toggleGuides` | Show / hide the perspective guides alone (vanishing points, horizon, fan; hidden guides are not snapped to; choosing the Perspective tool shows them again) | Trace Layer ring G | wired |
| `trace.lock` | Lock / unlock the trace layer | Trace Layer ring K | wired |
| `trace.clear` | Delete every trace item (one undo step) | Trace Layer ring X | wired |
| `trace.placeImage` | Choose an image file and place it on the trace layer (linked, fitted to the page, then the Trace image tool is current) | Trace Layer ring P | wired |
| `trace.toImage` | Make the trace image (the one chosen with the Trace image tool, or the only one) an embedded image in the drawing, in the same place; it leaves the trace layer (one undo step) | Trace Layer ring O | wired |
| `tool.traceImage` | Trace image tool: choose, move, resize and delete reference pictures | I (trace); Trace Layer ring I | wired |
| `options.traceImage` | Trace image options card (width, height, keep proportions, opacity of the chosen picture); it also opens with `tool.traceImage` and `trace.placeImage` | Trace Layer ring Shift+I | wired |
| `snap.toggle` | Snapping on / off (`Settings::snap.enabled`) | Trace ring N | wired |
| `options.snap` | Snap options card | Trace ring Shift+N | wired |

## Node graph

These work in the graph view; `D B F R G U E X` are also bare hotkeys there (no Shift, Ctrl or Alt), as well as slots of the node ring.

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `graph.display` | Show the selected node on the canvas | D (graph focus); node ring D | wired |
| `graph.bypass` | Bypass / enable the selected node | B | wired |
| `graph.freeze` | Freeze / unfreeze the selected node | F | wired |
| `graph.rename` | Focus the Node panel name field | R | wired |
| `graph.group` | Group the selected node | G | wired |
| `graph.ungroup` | Ungroup the selected group | U | wired |
| `graph.enter` | Enter the selected layer or group | E | wired |
| `graph.exit` | Leave the current network (one level up) | X | wired |
| `graph.data` | Point table for the selected node (node ring hub "Data...") | none | wired |
| `graph.addAfter` | GD-15: opens the Add node ring (`ring.nodes`) at the pointer; the node chosen goes right of the selected one, wired from its output, one undo step. Says "Select a node in the graph first" without one | A (graph focus); node ring A | wired |
| `graph.browseNodes` | GD-16: opens the node browser on All (hub "Browse..." of `ring.nodes`); a letter no slot has in an open `ring.nodes*` ring opens it searching for that letter. In the card: Up / Down (and Left / Right in tiles) move, Enter adds, Tab / Shift+Tab step categories, Ctrl+L switches list / tiles, Esc closes | none | wired |
| `graph.browseNodes.<category id>` | GD-16: opens the node browser on that category of `nodes.json5` (`graph.browseNodes.assets` is the Assets ring's More...) | none | wired |
| `graph.browseNodes.favourites` | GD-17: opens the node browser on Favourites (the starred types). In the card Ctrl+B, the star button or a right press on a result stars or unstars the picked node | none (Ctrl+B in the card) | wired |
| `ring.nodes`, `ring.nodes.<category>` | GD-15: the Add node ring (context `graphEmpty`: the ring key over empty graph or a wire, a wire dropped on empty graph) and one ring per catalogue category; `ring.nodes.assets` lists the installed assets when it opens | none (ring keys inside) | wired |
| `node.add.<type>` | GD-14: one per registered node type the node catalogue (`Resources/nodes.json5`, user `nodes.json5`) does not hide, and one per installed asset (refreshed when the asset library changes). Adds a node of that type to the network the graph shows, at the graph view's add point (where a ring opened, else the middle of the view), selected, one undo step ("Add <type>"); shows the graph first; a Text node (`node.add.curvyText`) comes with its Glyphs and Fill, in a layer or group as a new shape object; refused in a locked layer, group or shape object; the type goes first in Settings `recentNodes` (last eight). Titled "Add node: <label>" / "Add asset: <name>", category "Add node". Reached from the command palette and (GD-15) the Add node rings, which also wire it from a node or put it into a wire | none | wired |

## Edit (keys, through run-loop Actions)

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `edit.undo` | Undo (allowed while busy) | Ctrl+Z (global) | wired |
| `edit.redo` | Redo (allowed while busy) | Ctrl+Y, Ctrl+Shift+Z (global) | wired |
| `text.undo` | Undo in the focused text control, or in the text being typed on the canvas | Ctrl+Z (textInput) | wired |
| `text.redo` | Redo in the focused text control, or in the text being typed on the canvas | Ctrl+Y, Ctrl+Shift+Z (textInput) | wired |
| `text.edit` | Edit the (first) selected text, the caret at its end; the tool before is current again after (TX-13). This and the `text.*` below are enabled with a text selected | Text ring T | wired |
| `text.font` | Opens the font card for the selected texts: type to search, the arrow keys or the pointer try a font on them, Enter or a click keeps it (one undo step), Esc puts it back. In the card Tab / Shift+Tab step through the filters, Ctrl+B stars the lit font. Also the font button of the Node panel | Ctrl+T (canvas, graph); Text ring F | wired |
| `text.style` | Next style of the selected texts: regular, bold, italic, bold italic; one undo step | Text ring B | wired |
| `text.align` | Next alignment of the selected texts: left, centre, right, and justify for a text in a box; one undo step | Text ring A | wired |
| `text.fill` | Fills the selected texts with the active palette's next swatch; one undo step | Text ring C | wired |
| `text.clearKerning` | Takes out the selected texts' hand-set kerning; one undo step | Text ring K | wired |
| `text.toPath` | Put the text on a curve, or detach it (TX-15): detaches the path texts among the selected ones; without any, each goes on the curve selected with it, else on the nearest visible one without a text. One undo step ("Text To Path", "Detach Text") | Text ring P (the slot says To path or Detach); the Node panel's button | wired |
| `text.toOutlines` | The selected texts become paths holding the outlines they make now (one undo step, "Convert to Outlines"); also the Node panel's button | Text ring O | wired |
| `text.animate.fade`, `.wave`, `.typewriter`, `.bounce`, `.scramble` | Animates the selected texts with a preset, keyed from the current frame (TX-17); one undo step, "Animate Text". Also in the Node panel's "Add..." menu | Animate ring F, W, T, B, S | wired |
| `text.animate.animator` | Adds a text animator that changes nothing yet to the selected texts; one undo step, "Add Text Animator" | Animate ring A; the Node panel's "Add..." menu | wired |
| `edit.selectAll` | Select all shapes (allowed while busy) | Ctrl+A (canvas) | wired |
| `app.commandPalette` | Command palette: search every command, Enter runs it (allowed while busy). Once something is typed it also lists the layers, groups and shapes whose name holds it (the Outline's rows); Enter on one selects it and edits inside the group around it. The tool button's "All tools..." opens it with "tools" typed; typing into Path and search's field opens it with what was typed | Ctrl+Shift+P (global) | wired |

## Path points (PI-26; the Edit menu's Path submenu, the point ring, command palette)

On the points selected with Direct Select. Those marked * take the selected paths whole when no point is selected. Each is one undo step; one that
cannot run says why.

| Command | Description | Hotkey | Status |
|---|---|---|---|
| `path.smooth` | Smooth points: the handles in one line | Points ring S | wired |
| `path.corner` | Corner points: no handles | Points ring C | wired |
| `path.symmetric` | Symmetric points: handles in one line and equally long | Points ring Y | wired |
| `path.deletePoints` | Deletes the points and joins what is left | Points ring X; Delete with Direct Select | wired |
| `path.addMidpoints` | Adds a point in the middle of the segment after each point | Points ring A | wired |
| `path.cut` | Cuts an open path in two there; opens a closed one | Points ring T | wired |
| `path.join` | Joins two end points: closes one path, or makes two into one | Ctrl+J (canvas) | wired |
| `path.close` | * Closes the path with a segment | none | wired |
| `path.open` | * Opens the path at the point, or at its first | none | wired |
| `path.closeOrOpen` | * Close for an open path, Open for a closed one | Points ring O | wired |
| `path.reverse` | * Turns the path's direction around | Points ring R | wired |
| `path.makePath` | Bakes the selected shapes or texts into paths, up to the selected node, with their point edits | Points ring M; the Node panel | wired |
| `path.average` | Moves the points to their mean | none | wired |
| `path.alignH` | Puts the points on one horizontal line | none | wired |
| `path.alignV` | Puts the points on one vertical line | none | wired |
| `path.simplify` | * Takes out points while the curve stays within the tolerance of Direct Select's card | the tool's card | wired |
| `path.smoothPath` | * A smooth curve through the same points | the tool's card | wired |

## Object and edit (ring slots only)

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `dialog.object` | Object properties (hub of the Object ring) | Object ring hub | dimmed |
| `object.addLight` | New light (EX-32): a light in the middle of what the canvas or Camera view shows, in the group being edited or the active layer; it becomes the selection. Create ring I | - | Done |
| `object.group` | Group the selected items (shapes, groups; read as Delete reads them, locked ones left) into a new group in the topmost item's layer or group, where that item was; items from elsewhere move there. Each keeps what it draws on every frame (the change of space goes into its transform offset, or an animated one rewrites its keys). One undo step "Group"; the group becomes the selection. Refused with the reason (also in the message log): layers, an expression that would break, an item that cannot keep its place (`SketchDocument::groupItems`, ED-04) | Ctrl+G (canvas); Object ring 2 | wired |
| `object.ungroup` | Each selected group gives way to its items, which keep what they draw: the group's transform goes into each item's offset, an animated one rewrites their keys, checked at every frame. One undo step "Ungroup" per group; the items become the selection. Refused with the reason (also in the message log): a locked group, an expression across its edge, an item that cannot keep its place (`SketchDocument::ungroup`, ED-04) | Ctrl+Shift+G (canvas) | wired |
| `symbol.make` | Makes a symbol of the selected objects of one layer; an instance takes their place and is selected (DG-55) | Symbol ring M; the Symbols panel | wired |
| `symbol.edit` | Edits the selected instance's symbol in place; a double-click on it does too | Symbol ring E; the Node panel; the Symbols panel's Edit | wired |
| `symbol.detach` | The selected instances become plain objects | Symbol ring D | wired |
| `symbol.done` | Leaves the symbol being edited, as Esc and the bar's Done do | Symbol ring X | wired |
| `object.flipHorizontal` | Flip horizontally | Object ring F | dimmed |
| `object.lock` | Lock the selection | Object ring K | dimmed |
| `card.color` | Colour card on its Fill tab, under the top bar's colour button (again: closes it). Edits the selected shapes' fill, or the next shape's with no shape selected | Object ring 3 | wired |
| `card.stroke` | Colour card on its Stroke tab (again: closes it) | Object ring 4 | wired |
| `color.swap` | Swap fill and stroke of the selected shapes (one undo step), or of the next shape; the card's Swap button | X (canvas) | wired |
| `edit.duplicate` | Duplicate the selected items (shapes, groups, layers) as one undo step: each copy directly above its original, moved by the Duplicate offset (Settings, Drawing; 10 pt), named `<name>_copy`; the copies become the selection; locked ones are left. After the copies are moved (and nothing else), the next Duplicate of them repeats that move (`SketchDocument::duplicateItems`, `DuplicateController`, ED-02); so does an Alt-drag of the Select tool, which makes moved copies as one "Duplicate" step (ED-06; arrows nudge in that tool, a tool key, not a command: `docs/tool-index.md`) | Ctrl+D (canvas); Object ring D | wired |
| `edit.cut` | Cut the selected items (shapes, groups, layers): they go to the clipboard as text (`curvy-items 1`, see `edit.copy`) and are deleted as one undo step, "Cut" / "Cut 3 shapes"; locked ones are left (and not copied); the selection empties (`SketchDocument::cutItems`, ED-03) | Ctrl+X (canvas) | wired |
| `edit.copy` | Copy the selected items to the clipboard as text: the line `curvy-items 1`, then their box and each item's nodes (a shape's chain, a layer's or group's node with all it holds) as jitnodes clip text, so a paste works after a restart and in another curvy window (`SketchDocument::copyItems`, ED-03). The graph view keeps its own Ctrl+C for nodes | Ctrl+C (canvas) | wired |
| `edit.paste` | Paste the clipboard's items into the active layer (layers on top of the layers), centred on the pointer when it is over the canvas, else on the middle of the view; one undo step "Paste" / "Paste 3 shapes"; they become the selection. A swatch tie stays only where this document has that swatch with the same colour (`SketchDocument::pasteItems`, ED-03). Instances bring their symbols along (DG-56); a document without layers gets one | Ctrl+V (canvas) | wired |
| `edit.pasteInPlace` | Paste the clipboard's items where they were copied (their box in the same place, also into another layer) | Ctrl+Shift+V (canvas) | wired |
| `edit.delete` | Delete the selected items (shapes, groups, layers) as one undo step and empty the selection; locked ones are left and counted (`SketchDocument::removeItems`, ED-01). With another tool than Select the keys stay that tool's (the trace tools delete trace shapes); the graph view keeps its own Delete for nodes | Delete, Backspace (canvas, Select tool); Object ring X | wired |
| `arrange.bringToFront` | Bring to front: the selected items go above everything in their own layer or group (layers above the layers), keeping their order; one undo step; locked ones are left (`SketchDocument::arrangeItems`, ED-05) | Ctrl+Shift+] (canvas); Arrange ring F | wired |
| `arrange.bringForward` | Bring forward: each selected item passes the next item above it that is not selected | Ctrl+] (canvas); Arrange ring W | wired |
| `arrange.sendBackward` | Send backward: each selected item passes the next item below it that is not selected | Ctrl+[ (canvas); Arrange ring B | wired |
| `arrange.sendToBack` | Send to back: the selected items go below everything in their own layer or group | Ctrl+Shift+[ (canvas); Arrange ring K | wired |

## Parameter references (AN-22; command palette and a number field's right-click menu)

They act on the number field that had the keyboard last, in the Node panel or the Transform panel (whichever was used later); with none,
the hint line says to click one. The right-click menu of such a field has the same three items for that field.

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `param.copyReference` | Copy reference: puts `ch("/<layer>/<group>/<node>/<param>")` (the parameter's path from the root) on the clipboard (`SketchDocument::parameterReference`) | none | wired |
| `param.pasteReference` | Paste reference: the field's parameter gets the expression `ch("<path>")` to the copied parameter, relative from the pasting node, as one undo step "Paste Reference"; the field then shows the expression. Refused (in the log) when the clipboard holds no reference, the parameter is not in this document, or it would read itself (`SketchDocument::pasteReference`) | none | wired |
| `param.pasteReferenceAbsolute` | Paste reference (absolute): the same with the path from the root | none | wired |

## Transform offset (AN-16; command palette and the Transform panel's buttons)

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `transform.zero` | Zero the selected items' transforms as they are at the current time: the values read zero (scale 1) and what they did is kept as each item's transform offset, so nothing moves on any frame; keyed values are rewritten and checked at every frame. A selected shape's local transform, a selected layer's or group's own. One undo step "Zero Transform"; an item that cannot be kept so is left and its reason goes to the message log (`SketchDocument::zeroTransforms`) | none | wired |
| `transform.zeroMove` | The same for the move only ("Zero Move") | none | wired |
| `transform.zeroRotate` | The same for the rotation only, about where the pivot shows ("Zero Rotation") | none | wired |
| `transform.zeroScale` | The same for the scale and skew ("Zero Scale") | none | wired |
| `transform.extractOffset` | Put the offset back into the values, nothing moves ("Extract Offset", `SketchDocument::extractOffsets`) | none | wired |
| `transform.resetOffset` | Drop the offset; the values stay, so the item moves ("Reset Offset", `SketchDocument::resetOffsets`) | none | wired |

## Animation layers (AN-19; command palette, the Anim Layers panel and the timeline bar's chooser)

Every one works on the active layer; with the Base active those that need a layer are refused in the hint bar (the refusal colour) and
change nothing. Each document change is one undo step. Registered by `AnimLayersController`.

| Command | Description | Hotkey | Status |
| --- | --- | --- | --- |
| `layers.add` | New animation layer directly above the active one (above the Base when the Base is active), in the next colour of the set; it becomes the active layer. One step "Add Animation Layer" (`GraphDocument::addAnimLayerAbove`); the panel's + | none (command palette; bindable on the Keyboard page) | wired |
| `layers.remove` | Delete the active layer and every parameter's animation on it; the Base becomes active ("Delete Layer X"); the panel's − | none | wired |
| `layers.mergeDown` | Merge the active layer into the one below (the Base under the bottom one), keeping what every parameter shows ("Merge Layer X", `SketchDocument::mergeAnimLayer`); refused when either layer is locked, muted or cannot take the value. The panel's Merge down and its ⋯ menu | none | wired |
| `layers.bake` | Merge the active layer down step by step until the Base holds it and every layer below it, as one step "Bake Layer X into Base" (`SketchDocument::bakeAnimLayer`); the ⋯ menu's Bake into Base | none | wired |
| `layers.next` | The layer above the active one becomes active (stops at the top) | none | wired |
| `layers.previous` | The layer below the active one becomes active, the Base below the bottom one (stops at the Base) | none | wired |
| `layers.toggleMute` | Mute / unmute the active layer (its timeline rows are dimmed while muted); the row's M | none | wired |
| `layers.toggleSolo` | Solo / unsolo the active layer; the row's S | none | wired |
| `layers.toggleLock` | Lock / unlock the active layer: a locked layer refuses keys and edits (the reason flashes by the pointer and shows in the hint bar); the row's L | none | wired |

## Keys and gestures that are not commands

These are handled directly by a key filter (`WorkspaceController::filterKey` for the canvas, `GraphController::filterKey` for the graph; each
asks in a fixed order) or by a tool, not through `runCommand`. They become commands when the registry in `docs/actions-plan.md` is built.

| Key / gesture | Does | Where |
| --- | --- | --- |
| Space (tap) | Open the ring for what is under the pointer: New (no document), Node ring (graph), Trace ring (trace tool), Object, Create, Document | canvas, graph |
| Space (hold) + drag | Pan; with Ctrl, zoom around the press | canvas |
| Secondary press (right button, pen barrel) | Open the ring (pen barrel can be set to pan) | canvas, graph |
| Esc | Close the ring; close the options card; cancel a running open or save (not a background render); tool cancel | canvas |
| Tab / Shift+Tab | Select tool: cycle shapes; otherwise Tab toggles the graph | canvas |
| Tab | Toggle the graph | graph |
| 1 to 8 | Apply a recent colour while the Node panel colour card is open | canvas, graph |
| A ring's letter / number | Run that slot (Shift = its option box) | ring open |
| A scrub chip's key (hold + move sideways) | Select tool, pointer resting on a shape's outline or fill: scrub that parameter (`scrub:<key>` tag; Shift snaps, release = one undo step, Esc puts it back). While the chip shows its keys are taken from the key map (B scrubs brightness instead of choosing Freehand); off the shape every key does its usual job. Select options `scrubKeys` / `scrubHints` | canvas |

Keys inside a tool (Enter, Backspace, Delete, M, F and so on) are in the "Keys in the tool" column of `docs/tool-index.md`.
