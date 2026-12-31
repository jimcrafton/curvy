# Images, symbols and undo memory: design pass (DG-47, DG-52 to DG-57)

Status: **decided 2026-12-27 (section 6); DG-52 built 2026-12-27; DG-53 and DG-54 built 2026-12-28; DG-55, DG-56 and DG-57 built 2026-12-30 (the whole GUI suite ran once: 86 of 89 files OK; the three others passed when run again, one of them after a fix in the GUI driver, see T-15).** Written against curvy `v2` at `6204b17`. A design pass: it
decides how three things live in the document before documents grow, then builds them in steps. **The owner makes all commits: Claude never
commits or pushes.** One step per session. Tracker rows in section 8; PN-01 (Symbol, Image nodes), PN-09 (instances) and DG-47 are this
plan.

## 1. What there is

**Images.** No placed bitmaps in the artwork. Bitmaps exist only as trace references (`TraceImage`: a file path, read with Blend2D, not
part of the artwork), in renders and thumbnails, and in the PDF writer (`pictureNames_`, JPEG passed through as DCTDecode). PDF import
drops its images (FF-09; EX-09's parallel JPEG decoding and EX-16's soft masks wait for somewhere to put them). SVG `<image>` is skipped.
The `.curvy` file is JSON5 text.

**Symbols.** jitnodes has **assets**: a definition (`AssetDefinition`: a network with a name, label, category, exposed parameters,
version) and instances (`AssetNode`, a `SubnetNode` that knows its definition's revision), in an `AssetLibrary`; curvy has an Asset panel,
asset properties and events (`src/ui/assets`, `librarydocument.cpp`). Assets are library-wide node types today, not document-local
artwork. SVG `<use>` / `<symbol>` import expands each use into copies.

**Undo.** Each step is a `jitnodes::GraphSnapshot`, and snapshots already share structure: nodes in blocks of 64 ids shared between
snapshots, each node's clone reused while its revision is unchanged, a subnet's contents snapshotted the same way, `NodeMeta` (type,
name, spare, inputs) shared while unchanged. **DG-47** is the one known leak: `NodeMeta::inputs` is a whole vector, so a merge with
thousands of inputs copies the whole list when one input changes (30.6 KB per Add Group at 4000 groups). There is no memory budget for the
undo stack (`newui::UndoStack` has no limit by size). Stored geometry is held by handle (columns shared between geometries), so an
unchanged path costs nothing per step, but a point edit makes a new geometry.

## 2. The model

### Images

- **An image is an object**: a shape object whose network is **Image › (Effects) › output**, the `curvyImage` node holding a reference to
  a picture, its placement (x, y, width, height, rotation through the object transform), opacity, smoothing, and an optional crop. It draws
  through Blend2D (`fill_rect` with an image pattern and a transform) in the artwork painter, so it works with blend modes, planes, the
  camera and effects like any object. A clip by a path is a clip group (with booleans, TC-04).
- **Pictures are document resources**, kept once however many objects use them, by content hash: the decoded picture for drawing (cached,
  dropped when off screen and rebuilt from the bytes), and the original file bytes for saving and for exports (a JPEG stays the same JPEG
  in a PDF, as the writer does now).
- **Where the bytes live** (decision 1): next to the `.curvy` file in a folder of the same name (`drawing.curvy` and `drawing.assets/`,
  each picture by its hash), with the file naming them; or inside the file. A linked picture (a path to the original, not copied) is an
  option per image, shown in the Outline when its file is missing.
- **Undo** holds the reference, never the bytes: an image costs a few bytes per step.

### Symbols

- **A symbol is a document-local asset**: a definition stored in the document (its network: shapes, layers, groups, text, images, even
  other symbols), and instances (`AssetNode`s) wherever it is used. Editing the definition (double-click an instance to edit it in place,
  the rest of the drawing dimmed) changes every instance.
- **Overrides**: a definition exposes parameters (its fill colours, a text, a size), and each instance can set its own values for them;
  everything else follows the definition. Detach turns an instance back into plain objects.
- **Symbols and time** (for animation): an instance has a time mode (decision 4): **loop**, **play once**, or **one frame**, a start offset
  and a speed, so a walk cycle symbol plays inside the scene and many instances can be out of step (Flash's graphic symbols, Moho's and
  Toon Boom's equivalents).
- **Exports**: SVG `<symbol>` and `<use>` (an option; expanded copies by default, as for live text); PDF form XObjects drawn once and used
  many times (smaller files). **Import**: SVG `<symbol>` / `<use>` become a symbol and instances instead of copies.
- The **Symbols panel** (the Asset panel's view of document-local definitions): the symbols with previews, drag one onto the canvas for an
  instance, count of instances, rename, delete (asks when used).

### Undo memory

- **Merge inputs in shared blocks** (DG-47): `NodeMeta::inputs` held like `SnapshotNodes` (blocks of 64 shared between snapshots), so
  changing one input copies one block. Equal snapshots stay cheap to compare.
- **A budget**: the undo stack keeps steps while their memory (counted from the snapshots' unshared parts) is under a limit (a setting;
  default 512 MB, decision 5) and drops the oldest steps beyond it; the steps kept and their memory show in System stats.
- **Large data by handle only**: geometry columns, pictures and symbol definitions are shared, never copied by a snapshot; a test watches
  each.
- **Point edits on big paths**: a point drag on a stored path makes a new geometry; its columns are shared except the moved points'
  (copy on write by column block, or the edit node of the pen plan's PI-27 for very large paths); measured in DG-57.

## 3. Rules

- A resource (picture, symbol definition) is kept once per document; objects hold references; saving writes each once.
- Nothing large is copied into an undo step; a step's cost is proportional to what changed.
- Missing resources (a linked picture moved, a symbol definition lost in a paste) are marked, never silently dropped, and can be replaced.
- Copy and paste between documents carries the resources the pasted objects use (pictures, symbol definitions), merged by content hash or
  name (a symbol of the same name with different contents is renamed).
- UI classes are views; no Win32 in curvy.

## 4. Steps

### DG-52 Undo memory: shared merge inputs and a budget (DG-47)

- jitnodes: `NodeMeta::inputs` in shared blocks; `restoreSnapshot` and `sameGraph` skip shared blocks.
- curvy / newui: an undo memory budget (setting, System stats); drop the oldest steps beyond it.
- Tests: Add Group at 250, 1000, 4000 groups (DG-42's measure) costs a constant few hundred bytes; the budget drops the oldest steps and
  keeps redo correct; a stored path, an unchanged subnet and (after DG-53) a picture cost nothing per step.

**As built** (2026-12-27). `SnapshotInputs` (jitnodes `serialize.h`) keeps up to 64 inputs in one list and more in blocks of 64 shared between
snapshots. `unsharedBytes` measures what a snapshot holds alone; `newui::UndoStack` has the memory of its steps, a limit and `trim()`; the
setting is `undoMemoryMegabytes` (Settings, Files, "Undo memory", 16 MB to 64 GB); the About card has an "Undo steps" row. How it fits together:
`docs/architecture.md`, section 4.

Live heap per undo step, over 100 steps (`UndoMemoryTable`, release build):

| Edit | Before | After |
|---|---|---|
| Add Group, 250 groups | 9,168 bytes | 7,972 bytes |
| Add Group, 1000 groups | 13,521 | 8,951 |
| Add Group, 4000 groups | 31,420 | 11,060 |
| Colour change, 1000 shapes | 6,877 | 6,877 |
| Move of one shape, 1000 shapes | 6,981 | 6,981 |
| Colour change, 8 groups deep | 5,070 | 5,070 |
| Move of a stored path of 30,000 points | 2,614 | 2,614 |

Add Group stays within 2x over the sizes, but **the few hundred bytes are not reached**: what is left is not the merge. Any edit copies the
block of 64 node entries it is in (64 x 72 bytes, about 4.6 KB when full) and the changed nodes' states. At these sizes 512 MB holds about
50,000 such steps. Smaller entries would cut it further; not done.

### DG-53 Pictures as document resources and the Image node

- The picture store (by content hash; decoded cache with a memory limit), saved as decision 1 says; `curvyImage` (placement, opacity,
  smoothing, crop); drawing in the artwork painter (planes, camera and effects work); hit testing by the image's box (or alpha, a setting).
- Place (File › Place..., drag and drop of PNG, JPEG, WebP, TIFF, BMP; the existing Place command for curvy and SVG files extends to
  pictures); colour profiles converted to sRGB once on load, EXIF rotation applied.
- Linked or embedded per image; a missing linked picture marked with Relink. A double-click on the mark in the Outline relinks it too, and on a
  text's mark opens Replace for its missing font (DG-58, `OutlinePanel::onMissingRequested`).
- Python `Layer.add_image(path, x, y, width=, height=)`, `Image`.
- Undo (from DG-52): the node holds its picture by handle only, never the bytes; `jitnodes::unsharedBytes` counts a handle a step does not
  share; a test in `tests/test_undomemory.cpp` that a step on an image object, and one beside it, leaves the picture shared.

**As built** (2026-12-28). How it works: `architecture.md` section 3 ("Pictures"), `native-format.md` ("Pictures"), `py-curvy-module.md`.
- Decision 1 as written: a package by default, a folder through Save As' second file type (`file.saveAs`, Ctrl+Shift+S, new).
- Reading is newui's `decodeImage` (new): Windows' own decoder, ImageIO on the Mac (not built yet), Blend2D on Linux.
- The setting is "Click through clear parts of images" (`pickThroughClear`, off).
- Undo: moving an image of 512 x 512 costs about 2.6 KB a step, as a shape does (`UndoMemory` tests).
- Left for DG-54: SVG and PDF export leave pictures out with a warning.
- Limits: an asset published to a library does not take embedded pictures along; unused files stay in the assets folder.
- Found on the way: Blend2D's PNG checksum (Adler-32) was compiled wrongly by MSVC 19.52, so PNGs written by curvy (page snapshots, pictures
  inside exported SVGs) had a bad checksum that strict readers refuse. Fixed in `3rdparty/newui/3rdparty/blend2d`; test
  `ImageDecode.ReadsEveryRowOfWhatBlend2dWrites`.

### DG-54 Images in import and export

- PDF import: image XObjects and inline images as Image objects (JPEG bytes kept as they are; EX-09's parallel decode; EX-16's soft masks
  as alpha); SVG `<image>` (data URIs and linked files).
- SVG export: `<image>` with a data URI or a linked file (option); PDF export: the picture's own bytes (as now for renders); PNG and EXR
  through the renderer as any object.
- Trace references stay separate (not artwork), with a command to turn a trace image into an Image object.

**As built** (2026-12-28). How it works: `file-formats.md`, "Pictures in PDF and SVG".
- PDF: more kinds than asked (fax pages, indexed and CMYK pictures, stencils, colour keys, box clips as crops). JPEG 2000, JBIG2 and
  mixed fax rows are still left out, with a warning.
- The command is `trace.toImage` (Layer ring, "To image", O; Python `doc.trace_image_to_image`): the image is embedded and opaque, in the
  same place, and leaves the trace layer, in one undo step.
- SVG `images=link` links only pictures that are linked in the document. SVG import never fetches from the web or from other computers.
- newui: `decodeInks`, the CMYK samples of a JPEG.
- Limit: an SVG holds an embedded picture once for each place it is in; in a symbol written with `symbols=use` (DG-56) it is there once.

### DG-55 Symbols: definitions, instances, editing in place

- Document-local asset definitions saved in the document; Make symbol (from the selection: the objects become the definition and one
  instance takes their place), instances, edit in place (double-click; Esc or a click outside leaves), Detach, the Symbols panel.
- Overrides: exposing parameters of the definition (from the Node panel: "expose"), each instance's own values, Reset to the definition.
- Python `Document.symbols`, `doc.make_symbol(items)`, `Layer.add_instance(symbol, x, y)`, `Instance.overrides`.
- Undo (from DG-52): instances hold their definition by handle only; a test in `tests/test_undomemory.cpp` that a step on an instance leaves
  the definition shared, and that an edit of the definition costs what changed in it, whatever the number of instances.

**As built (2026-12-30).** The owner chose A below: the definition is part of the document's graph. How it works: `architecture.md`, "Symbols", and
jitnodes' `docs/instances.md`. Where it differs from A as proposed, and what else was settled:

- *Overrides are written onto the instance's copy of the exposed node*, instead of the contents reading `parent.<name>`. The definition then keeps plain
  values and stays editable as any artwork; exposing only adds the tag `expose:<name>=<param>` to its node.
- *Exposed strings* are spare strings of the instance node in jitnodes; one can follow the definition's text (`followString`).
- *A definition in use* can be deleted only through the Symbols panel, `Symbol.delete()` or after its instances are gone; the graph view refuses.
- *Detach* gives plain objects. It gives one group when the instance has an opacity, blend mode, depth, brightness, lock or bypass of its own, or when an item
  could not keep its place alone.
- *The Symbols panel* is a dock panel of its own, collapsed at first, not a part of the Assets panel, which lists the process-wide library.
- *The commands* are in a Symbol ring that opens from the Object ring (S): Make, Edit, Detach, Done.
- *Python* has more than planned: `Symbol.expose` / `unexpose` / `delete`, `Instance.params` / `set` / `reset`.
- *Known limits:* a relative expression in a definition that points out of it is resolved from the instance's copy; an instance could not be pasted
  into a document without its symbol (DG-56 brings it along); while a symbol is edited, a nested group entered in it stays undimmed in the other instances too.
- *Tests:* `test_symbols.cpp`, `test_symbolspanel.cpp`, `ScriptModule.symbols`, a round trip each in the SVG and PDF export tests, one in
  `test_undomemory.cpp`, `instances*` in jitnodesTests, `tests/gui/test_curvy_symbols.py`.

What was found before building, and the two proposals:

**How assets work today:**

- *Where definitions live:* as JSON5 text in `NodeRegistry`, one per type name, **for the whole process**: every open document and the asset library
  share them. `AssetLibrary` adds the source file (`*.asset.json` in the user's asset folder), saving and change notices. curvy's `LibraryDocument` is a graph
  of its own in which library assets are edited and published. A saved graph embeds the text of each asset it uses; on loading, a type that is
  already registered wins unless the file's version is higher.
- *How an instance gets its contents:* `instantiateAsset` parses the text into an `AssetNode` with a child network of its own. The node keeps the
  registry's revision of the text. Nothing rebuilds by itself: an instance with another revision is "outdated" until `updateAssetInstances` makes it anew
  from the text and copies its parameters over (renames and the migration hook apply).
- *What an instance stores:* its type, name, wiring, parameter values and version, never its contents. Undo snapshots leave the contents out too.
- *Exposed parameters:* spare floats and ramps of the instance, with a label, limits and group from the definition. The contents read them as
  `parent.<name>`: a float through an expression, a ramp by that text. There is no exposed string.
- *The Assets panel:* the library by category with search; version and badges (Brush, Outdated); the details of the chosen asset with its
  instance count; New, Edit, Save, Load, Update, Unlock. No previews.

**What the plan did not foresee:**

1. *A definition cannot belong to a document.* Two documents that each have a "Symbol 1" would share one: the second one opened would draw the
   first one's artwork.
2. *A definition is outside undo.* Undoing an edit of it would restore the instances' parameters and leave the new contents in place.
3. *Following an edit live* would mean writing the definition as text and parsing it again for every instance at each move of the pointer.
4. *A text's string cannot be exposed*, only numbers and ramps.

**Proposed (A, recommended): the definition is part of the document's graph.**

- *Stored* as a `curvyObject` subnet in the root network, tagged `symbol` and wired to nothing, as artboards are. Saving, pictures in the package, undo,
  copies for renders, node ids and scripting then work as for any object, and a step that does not touch it shares its snapshot.
- *Instances:* a shape object whose chain is one instance node, as an image is, so transform, opacity, blend mode and depth are the object's. The node is an
  `AssetNode` of a new kind in jitnodes: it names its definition by a node path (which follows renames and recooks on edits, as text on a path
  does) and brings its contents in line with the definition's by snapshot, so only changed nodes are redone.
- *Overrides:* the exposed parameter is a spare parameter of the definition, read inside as `parent.<name>`. Each instance has it too, with its own
  value or the definition's.
- *jitnodes gets* that node and spare strings with a way for a string parameter to follow one.
- *Library assets* stay as they are.

**The other way (B): a registry per document.** Definitions stay text, held by each `Network` and its snapshots. Closer to decision 3 as written, but
it keeps problem 3, has to turn a definition into a graph and back to edit it, and changes loading, pasting and every place that reads the registry.

### DG-56 Symbols in time and in files

- Time modes on instances: loop, play once, one frame; start offset; speed. The timeline shows an instance's cycle.
- SVG import of `<symbol>` / `<use>` as symbols and instances; SVG export option `symbols=use`; PDF export with form XObjects.
- Copy and paste between documents carries definitions (section 3).

**As built (2026-12-30).** Time and the shared cooks are in jitnodes (its `docs/instances.md`); how curvy uses them: `architecture.md`, "Symbols".

- *Time:* an instance has a mode, Loop (the default), Once or Frame, an offset and a speed, or a frame. A symbol is as long as its last key, or as the
  length set on it. Loop wraps, Once holds the last frame, Frame holds the chosen one. An offset of 5 starts the symbol 5 frames later, one of -5 starts
  it 5 frames in. A keyed speed is added up from frame to frame. A symbol inside a symbol runs at the time of the instance around it.
- *Keys on the frame hold* (parameter tag `keys:hold`), so a mouth or hand symbol is swapped without tweening through what is between.
- *While a symbol is edited in place* its instances show it at the document's time, so the playhead is the symbol's frame and new keys land where they show.
- *Detach* keeps the timing in the keys of the plain objects.
- *Timeline:* an instance of a symbol in which something moves has a row that shows where each time round starts, or where it begins and ends.
  Values that only follow the symbol have no row there.
- *One cook for instances alike:* what an instance draws is kept by symbol, its revision and the symbol's time. Instances with values of their own cook
  alone. 200 instances of a looping 24-frame symbol, playing: 1.5 ms a frame, and one cook for each
  of the symbol's frames, however many instances show it (`SymbolTime.twoHundredLoopingInstancesShareTheirCooks`).
- *SVG:* `<symbol>` and `<use>` are read as symbols and instances; the export option `symbols=use` writes them. *PDF:* each symbol is one form for all
  its instances at one time (`symbols=once`, the default). Both: `file-formats.md`.
- *Copy and paste* carries symbols with the symbols and pictures in them. In the same document an instance stays an instance of its symbol; in another,
  a symbol of the same name and contents is used, and one with other contents comes in as "Star 2".
  Pasting into a document without layers makes one.
- *The Node panel* (the two leftovers of DG-55): an exposed value is shown once, in the symbol section, with its key diamond and colour swatch. The Tags
  field hides the tags the program keeps for itself, keeps them in the file, and refuses them when typed. They are: on a node `layer`, `group`, `shape`,
  `symbol` and those that begin with `object:`, `document:`, `label:`, `swatch:` or `expose:`; on a parameter those that begin with `kind:`, `group:`,
  `channel:`, `combine:`, `choices:`, `quantity:` or `keys:`, and on an instance also `unit:`, `min:` and `max:`.
- *Changed from DG-55:* a symbol with keys inside loops now, where it played with the document before.
- *Fixed on the way:* an SVG written with copies lost the opacity and blend mode of an instance (since DG-55); pasting shapes or groups into a document
  without layers was refused.
- *Known limits:*
  - Keys at 0 and 24 make a loop of 24 frames, so the last key's own frame shows only in Once and Frame.
  - Looping, a symbol of held drawings needs a length set, or its last drawing never shows: the loop starts again at that key.
  - The keys of a symbol inside a symbol do not count towards the outer one's length: without keys of its own the outer one runs on, and the inner one
    loops in it as set there. Set a length for an outer one that should end.
  - Detached, a loop plays once; with a speed that is keyed, zero or negative the plain objects keep the symbol's own keys.
  - Strokes keep their width when an instance is scaled, as on any object. SVG scales them, so a `<use>` at another size gets a symbol of its own.
  - A `<symbol>` read from an SVG is not clipped to its viewBox.
- *Tests:* `test_symboltime.cpp`; cases in `test_symbolspanel.cpp`, `test_graphedit.cpp`, `test_timelinerows.cpp`, `test_svg.cpp`, `test_svgexport.cpp`,
  `test_pdfexport.cpp` and `ScriptModule.symbols`; `instance*` in jitnodesTests; two cases in `tests/gui/test_curvy_symbols.py`.

### DG-57 Measure and close

- A measuring test (as TX-19's): a document of 10,000 objects with 200 pictures and 50 symbols with 2,000 instances: memory, undo memory
  over 200 edits, save and load time and size, the first page time. Big-path point edits measured with the pen plan's tools, if built.
- Record the table in this plan; fix what misses: undo memory under the budget, an edit under 100 ms, save of an unchanged picture costs
  nothing (not rewritten).
- The whole GUI suite, once for the block, at a time the owner picks; DG-56's step ran only the GUI files it touches.

**As built (2026-12-30).** The measurement is `tests/test_documentsize.cpp` (disabled; how to run it is at its top). The document: 20 layers of 10
groups with 10,000 circles, 200 pictures of 512 x 512 noise (0.8 MB each, which no format makes smaller), 50 symbols of 6 shapes (10 of them keyed) and
2,000 instances; all of it in view on a 1600 x 1200 canvas, the worst case for a redraw. Release build, medians, one machine.
"Before" is the slower of two runs, the one that timed cook and draw apart; the other gave 119, 98, 129, 160, 181 and 121 ms for the six edits.

| | Before | After |
|---|---|---|
| Move a shape: with its redraw (edit / cook / draw), ms | 145 (39 / 4 / 101) | **61** (21 / 4 / 36) |
| Colour a shape | 110 (7 / 4 / 97) | **45** (5 / 4 / 36) |
| Move a picture | 136 (37 / 4 / 95) | **62** (21 / 4 / 37) |
| Move an instance | 166 (12 / 61 / 93) | **75** (7 / 30 / 37) |
| Colour a shape inside a symbol with 40 instances | 183 (39 / 56 / 87) | **85** (16 / 32 / 37) |
| Add a shape | 120 (30 / 4 / 86) | **61** (20 / 4 / 37) |
| Playing, a frame | 147 to 195 | 85 |
| The first edit after opening | 410 | 295 |
| Undo memory a step | 6.5 to 10.7 KB | the same |
| Load / first cook / first draw: the first page | 1.4 / 0.4 / 0.7 s: 2.5 s | the same |
| Memory once open | 0.74 GB, 266 MB of it decoded pictures | 0.76 GB |
| Save as a package, first / again (173.8 MB) | 0.53 / 0.54 s | the same |
| Save with a folder, first / again (7.3 MB of drawing) | 0.41 / 0.26 s | the same |

Dragging one point of a path (Direct Select, the pen plan's tools), not changed by this step:

| Points in the path | A move of the pointer with its redraw | Undo memory a drag |
|---|---|---|
| 3,000 | 8.5 ms | 25 KB |
| 30,000 | 30 ms | 226 KB |
| 300,000 | 248 ms | 2.2 MB |

- *The targets.* Undo memory: 200 edits hold about 2 MB of the 512 MB budget. An edit under 100 ms with its redraw: met, but for the first one after
  opening and for a path of 300,000 points. An unchanged picture is not written again: met with a folder. A **package** is one file, written whole beside
  the old one and then put in its place, so its pictures are written each time (about 0.3 s for these 166 MB).
  Since CQ-14 (2026-12-31) a package keeps the pictures it has: saving it again takes 0.24 s in place of 0.54 s, as long as with a folder.
- *What was done.*
  - Drawing: Blend2D paints a drawing of more than 1,000 primitives with up to 4 worker threads (`ArtworkPainter::contextFor`), and the painter reads the
    objects' opacity and blend modes and makes the paths on its thread pool. The pixels are the same (`ManyShapes.areDrawnTheSameOnSeveralThreads`).
  - Instances (jitnodes): a layer that cooks makes every instance in it cook again, because each reads its symbol outside the layer. An instance that takes
    the same shared cook as before now hands out the same geometry, which costs little and lets the merge keep its string tables.
  - Outline: a shape inside a symbol, which it does not list, no longer makes it build all rows again; building them makes paths only for rows with children.
  - Timeline: it keeps each instance's cycle until the instance or its symbol changes.
- *Known limits:* the first edit after opening makes the first snapshot of the whole graph and fills the Outline and timeline. Moving a shape for the first
  time gives it a transform node and so a new row, which builds the Outline's rows again (about 10 ms here).
- *Tests:* `test_documentsize.cpp`, `EditSpeed.thePanelsFollowEditsOfSymbolsAndTheirInstances`, `anInstanceGivesTheSameGeometryUntilWhatItShowsChanges` in
  jitnodesTests.

## 5. Order

DG-52 first (small, and every later step leans on cheap undo). Then DG-53 → DG-54 (images) and DG-55 → DG-56 (symbols), in either order;
DG-57 last. The pen plan can run between any of these.

## 6. Decisions (for the owner)

1. **Where picture bytes live.**
   (A) A folder beside the file (`drawing.assets/`, pictures by hash): the `.curvy` stays small, readable text; but it is two things to
   copy or send.
   (B) Inside the `.curvy`, base64 in the JSON5: one file; but the file grows by a third more than the pictures and loading reads it all.
   (C) The `.curvy` becomes a zip package (the JSON5 and the pictures inside, as `.docx` or `.sketch` do): one file, compact; but no longer
   plain text, and git diffs of drawings stop working.
   Recommended: **(C) as the default when a document has pictures, plain JSON5 when it has none**, with Save As offering (A). Pictures
   are the case where one file matters most to people sending drawings.
2. **Linked pictures** (a path to the original, not copied in) as an option per image, with embedded the default. Recommended: yes.
3. **Symbols on jitnodes assets** (document-local definitions, `AssetNode` instances, exposed parameters as overrides), rather than a new
   symbol mechanism. Recommended: assets.
4. **Symbols in time: loop, play once, one frame, offset and speed** per instance, from the first symbol step's design (built in DG-56).
   Recommended: yes.
5. **An undo memory budget**, 512 MB by default (a setting), oldest steps dropped beyond it. Recommended: yes.
6. **Exports expand symbols by default** (SVG `<use>` an option; PDF form XObjects always, as they look the same). Recommended: yes.

## 7. Not in this plan

Image editing (paint, filters on a single image beyond the image effects chain), image tracing to vectors (a later tool), colour management
beyond sRGB, video as an image source, symbol libraries shared between documents (assets already exist library-wide; linking documents'
symbols is later), 9-slice scaling of symbols, nested symbol overrides beyond one level.

## 8. Tracker

- DG-47: becomes DG-52's subject (notes point here); Done with DG-52.
- New: DG-52 undo memory; DG-53 pictures and the Image node; DG-54 images in import and export (with FF-09's images, EX-09, EX-16's soft
  masks); DG-55 symbols; DG-56 symbols in time and files (PN-09); DG-57 measure. Ids checked with `nextId` on 2026-12-27 (DG-52 is next).
- PN-01: notes that Image is DG-53 and Symbol DG-55.
