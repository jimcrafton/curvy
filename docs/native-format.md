# Native file format: `.curvy` (design note, 2026-11-06)

**File version 5 (2026-12-22, EX-20, docs/artboards-plan.md).** The page's size and colour are no longer in `document.page` (which keeps
`ppi` and `colorMode`) nor in the render node: they are the parameters of `curvyArtboard` nodes in the root graph (`x y width height bgR bgG
bgB bgAlpha bleed`, left out at their defaults: 0, 0, 612 x 792, white, no bleed), with the page order in a tag `order:<n>` and the name in
`label:<text>`. `view.activeArtboard` is the id of the active artboard, written only when it is not the first; an id that is no artboard is
ignored. Cameras (EX-25) are `curvyCamera` nodes beside them (`artboard` by node name, `x y zoom rotation outside`), `view.activeCamera`
likewise, and the render node's `source` names what it renders. A file without an artboard opens with a default one. Version 4 files are refused, not converted; the repo's sample and test files
were changed to version 5 by hand. Tests: `tests/test_artboards.cpp`, `SampleFiles.everyShippedFileIsWhatTheWriterWritesForIt`.

**Smaller files (2026-12-16, DG-43, file version stays 4).** The text is still JSON5 and diffable, written by jitnodes' `tidyJson5`
(`jitnodes/core/tidyJson.h`), which the graph, clips, asset definitions, the clipboard (`curvy-items 1`) and the settings, key map and ring
files use too: an object or array on one line when it fits in 120 columns from its indent, each node's record on one line however long, long
arrays of numbers or strings packed, two-space indent, unquoted keys. Left out because the reader restores them: a parameter equal to its node
type's default (an asset's: its definition's) unless keyed or expression-driven, empty `floats` / `strings` / `inputs` / `tags` /
`geometries`, and a subnet graph's `fps` equal to its parent's. Changing a node type's default therefore changes files that left it out (jitnodes
`docs/design.md`). Older files read as before. The repo's files were resaved and draw identically: largeDocument 13.3 -> 4.9 MB,
lots-o-shapes 5.2 -> 1.8 MB, 1-strokecurvy 303 -> 101 KB (58-67% smaller; three quarters of the old size was indentation). Load profile
(`ShapeObjectPerf.DISABLED_whereALoadsTimeGoes`): json5 parsing is 3-5% of load plus first cook (numbers at most 1%), building the nodes
82-89%. Tests: `NativeFile.SaveLoadSaveGivesTheSameTextAndTheSamePicture`, `NativeFile.EachShapesNodesAreOneLineAndEmptySectionsAreLeftOut`,
`NativeFileNodeTypes.*`, `ClipboardItemsTest.aKeyedAndDrivenShapeCarriesItsParametersToAnotherDocument`; jitnodes `tidyJson*`,
`savedNodesLeaveOutDefaultsAndEmptySections`, `aSubnetLeavesOutAnFpsEqualToItsParents`, `assetParametersAtTheirDefault*`,
`anOlderAssetVersionsLeftOutParametersReadAsThatVersionsDefaults`, `everyNodeTypeReadsBackAtItsDefaultsWhenTheyAreLeftOut`,
`clipsLeaveOutDefaultsAndPasteIntoAnotherGraph`.

**Bezier keys (2026-12-02, AN-04, additive, file version stays 3).** A key in a graph node's `keyframes` may have `interp: "bezier"` and
the handle fields `tangent: "auto"`, `inSlope`, `inInfluence`, `outSlope`, `outInfluence` (slopes in value per second, influences 0..1
of the segment). Each is written only when it differs from a new key's (free, slopes 0, influences 1/3), so a file without bezier keys is
written exactly as before, and a missing field reads as that default. An older reader refuses `interp: "bezier"` with "unknown keyframe
interpolation" rather than misreading it. Code: jitnodes `serialize.cpp`; test: jitnodes `bezierKeysSurviveSaveAndLoadAndPlainKeysWriteNothingNew`.

**View and parameter tags (2026-11-11, additive, file version stays 3).** Two optional pieces; a file without them opens as before.

- **`view`** (root level, between `document` and `graph`) is where the user was looking:
  `view: { canvas: { zoom, pan: [x, y] }, graph: { open, level: [ids], zoom, pan: [x, y], selected: [ids] } }`. `canvas` is left out while the page is still centred (a file
  opens fitted). In `graph`, `open` is 1 when the graph view covered the canvas, `level` lists the subnet node ids entered from the root (empty is the root), `zoom` and `pan`
  appear only once the view was zoomed, panned or fitted (otherwise it fits itself), and `selected` lists the selected node ids of that level, the one the panel shows last. The
  reader is lenient: a part that is missing or malformed is dropped and the file still opens; a level or node the graph no longer has falls back to the root and no selection. A view
  is not an edit: it is not undoable and does not mark the document modified. Code: `ViewState` (`include/curvy/document/viewstate.h`), `SketchDocument::viewState()` (set by
  `WorkspaceController::captureView` just before a save, applied by `applyView` after an open), `GraphView::state()` / `restore()`, `CanvasView::centered()`. Tests: `NativeFile.*View*`,
  the GUI test `GraphEditing.test_the_graph_view_comes_back_when_the_file_is_opened_again`.
- **`ptags`** (in a graph node, jitnodes): `ptags: { paramName: [tags] }` holds the tags a person added to a float parameter (`Node::setParamTags` / `addParamTag`); it is what keeps the
  tags of a spare parameter. The tags a node type declares in code (`tagParam`) are not written. A missing `ptags` means none, so restoring a snapshot drops tags added since;
  a name that is not a parameter of the node refuses the file. Snapshots, copy and paste and asset updates carry them. Tests: jitnodes `parameterTagsAPersonAdded...`,
  `NativeFile.TheParameterTagsAPersonAddedAreSaved...`.
- **Node positions** were already saved (`pos`, only for nodes the user has placed by dragging; the rest are laid out each time).

**Page snapshot (2026-12-14, additive, file version stays 3; shell plan S8 stage 2, WR-30).** `meta.snapshot` is a base64 PNG of the page as the
renderer draws it, 256 px on its longest side (`renderPageSnapshot`, `include/curvy/document/pagesnapshot.h`), for the recent documents. The app's Save
and a script's `doc.save()` render it on the UI thread just before the save task (rendering cooks the graph, so not on the worker) and hand it over
with `SketchDocument::setSnapshot`, as the view is handed over with `setViewState`; an Open keeps the file's. The key is optional and lenient: a
missing one means none, a damaged one is dropped without refusing the file. `readCurvyFileInfo` reads `meta.saved` and the snapshot without parsing
the rest of the file: `meta` is written right after `format` and `version`, so it reads until meta's closing brace (skipping strings and comments)
and parses only that much. Tests: `tests/test_pagesnapshot.cpp`.

**Document metadata (2026-12-20, additive, file version stays 4; DG-34, docs/io-plan.md MD-1).** `meta` also holds, each only when not empty, written
before `snapshot`: `title`, `authors` (list of strings, the first is the author), `description`, `keywords` (list), `copyright`, `licence`,
`created` and `modified` (UTC ISO 8601; the first save sets `created`, every Save sets `modified`, an autosave copy does not), `custom`
(`[ { name, type: "text" | "number" | "date" | "color", value } ]`, the value as text in its type's form) and `location`
(`{ latitude, longitude, altitude?, place? }`). All optional and lenient: a field of the wrong kind, a custom field whose value is not of its
type (or a second of one name) and a location out of range are dropped without refusing the file. `meta.appVersion` and the root `version` are
kept as the document's saved format and curvy version (`savedFormatVersion`, `savedAppVersion`). Tests: `tests/test_metadata.cpp`.

**Palettes (2026-11-10, additive, file version stays 3).** `document.palettes` is `{ active: n, list: [ { name, swatches: [ { color: [r, g, b, alpha], name? } ] } ] }`: one or
more named palettes of plain swatches (a copy of a colour, 0..1 floats, optional name) and the index of the active one. The key is optional: a file without it opens with the
default palette ("Swatches", 13 colours). A palette with no name, two palettes of one name, an empty list or a colour outside 0..1 refuses the file and leaves the open document
untouched. The automatic Recent palette is not saved. **Linked swatches (2026-11-11, additive):** a swatch may carry `link: n` (a whole number from 1, unique in the document); the colour
rows tied to it are the nodes tagged `swatch:<n>:<group>` in the graph. A missing or invalid `link` is a plain swatch. Code: `SketchDocument::palettes()`, `include/curvy/document/swatchpalettes.h`; tests `tests/test_swatchpalettes.cpp`.

**Version 2 (2026-11-08, N3): the file has no `objects` section.** The writer emits `document` (page, guides, layers, artboards, swatches, graphicStyles), `resources`
(symbols, patterns, brushes, and `images` each with `name`, `key` = `ImageData::key`, and base64 `data`) and `graph`; the reader builds the objects from the graph with
`SketchDocument::objectsFromGraph`, finding pictures by `key`. Group opacity, blend and clip live on the group subnets, so there is no `groups` section either. Version 1
files (with `objects`) still open through the old reader path; `tests/data/skyDreamerV1.curvy` keeps one as a fixture (no longer true: v2
reads only its current version; `skyDreamerV1.curvy` and `Resources/samples/skyDreamer.curvy`, made of v1 node types, were deleted 2026-12-15). Looks are floats in the file (a saved opacity of
0.37 reads back as the float 0.37). There are no generator-backed live shapes any more (see `docs/node-only-plan.md`), so every object has a shape node that holds its name and flags. The sections
below describe version 1 where they mention `objects`. Plan: `docs/node-only-plan.md` (tracker DG-17 to DG-20).

Status (2026-11-07): **F1-F4, F3 slice 2 and F6 built; F5 (SVG export without the graph) waits for the import/export branch.** `Resources/samples/skyDreamer.curvy` is written by
`SampleArt.DISABLED_WriteSkyDreamer` next to the SVG (kept) and checked to open, keep its sparkle expressions and resave identically. The text below is the original design. Decided with the user on 2026-11-06: curvy gets its own native format, text, JSON5; SVG stays as an import and export option and is no longer the
way a document is saved.

## Why

Today a document is saved as SVG (`svgFromDocument`) with the node graph tucked into `<metadata><jitnodes:graph data="..."/></metadata>`, or as `.skb` (binary; version 4 added a `GRPH`
chunk holding the graph text). Problems with SVG as the native file:

- The graph is JSON already, but it sits inside an XML attribute: every quote is `&quot;`. In `Resources/samples/skyDreamer.svg` (697 KB, 183 objects) the graph is 441 KB on one
  line of 440,928 characters. It cannot be read, diffed or merged by a person.
- The picture (paths, styles) and the graph say the same thing twice; on load the importer builds plain paths and then matches them back to nodes (`syncPathNodes`,
  `bindLoadedNode`). That matching exists only because the file is not the graph.
- Anything that rewrites the SVG and drops `<metadata>` silently turns the document into dead paths.
- The SVG importer ignores `<style>` and classes by design, so a file only round-trips if curvy wrote it.

## The format

One UTF-8 text file, JSON5, extension `.curvy`. JSON5 because newui already parses it for `.newui` files, it allows unquoted keys, comments and trailing commas, and a person can
open it. Writers emit it deterministically (sorted keys where the model is a map, fixed order otherwise, two-space indent, **one node per line**; since DG-43 `tidyJson5`) so a version-control diff of
two saves shows only what changed.

```json5
{
  format: "curvy",
  version: 1,
  document: {
    page: { width: 800, height: 600, ppi: 72, colorMode: "rgb", background: "#ffffff" },
    artboards: [ /* ... */ ], activeArtboard: 0,
    activeLayer: 1, activeTag: "tag1",
    guides: [ /* ... */ ],
    swatches: [ "#ff0000", /* ... */ ],
    graphicStyles: [ /* ... */ ],
    defaultStrokeWidth: 1.5,
    origin: [0.5, 0.5],
    time: 0, fps: 24,
  },
  resources: { symbols: [], patterns: [], brushes: [] },   // each entry a nested document, same shape as this one
  graph: {                                                  // jitnodes network as an object, not a string
    nodes: [
      { id: 1, type: "curvySubnet", name: "Sky_hair", /* floats, strings, arrays, inputs, nodes */ },
    ],
  },
  objects: [ /* per-object data the graph does not hold; see "Open: what lives outside the graph" */ ],
}
```

Rules:

- **The graph is stored as data, not as text in a string.** `jitnodes::saveNetwork` already produces JSON; the native writer needs it as a value (or splices its output in
  unescaped) and the reader needs `loadNetwork` to take a parsed value, or the raw slice of the file. This is the only jitnodes change in the plan.
- **No rendered pictures** (placed ones: "Pictures" below). Outlines, placement and paint come from cooking the graph, exactly as after an SVG load today. Nothing is stored twice.
- **Numbers keep the precision the model holds:** six significant digits for outline coordinates (what `pathnode.cpp` and the SVG and `.skb` files already keep), floats as
  floats, ids as integers.
- **Unknown keys are ignored and kept out of the way;** `version` rises only when a reader of an older version would misread the file. A reader refuses a file with a higher major
  version with a message rather than guessing.
- **Compression is optional and sniffed by content,** as `.svgz` is: a gzip stream is inflated first. An extension for it (`.curvyz`) is not needed to read, only to name.
- **Saving writes a temporary file beside the target and renames it.** `writeToFile` today truncates the destination first, so a crash or full disk mid-save destroys the
  previous version; a text format that people keep under version control deserves better.

## Points (PI-24, 2026-12-28)

A path's `geometry` may have the int32 point attribute `ptype`: 0 corner, 1 smooth, 2 symmetric, on its anchors (0 on handles). Without it the
type is read from the handles. The optional `view` section keeps the selected points as `points: [{ path: [ids], anchors: [numbers] }]`: the node
ids from the root down to the path's node, and anchor numbers counted through its subpaths. A path that is not found is dropped.

## Pictures (DG-53, 2026-12-28)

A document without embedded pictures is the plain JSON5 text above. With some it is saved one of two ways (`SketchDocument::PictureStorage`,
chosen by the file type in Save As, kept with the document):

- **Package** (default): the `.curvy` file is a zip with `drawing.json5` (the text above) and `pictures/<hash>.<ext>`, each picture once,
  its own bytes stored as they are. Readers tell the two apart by the first bytes. To see or edit the text, unzip it.
  Saved over a package that has some of its pictures already (same hash and size), only what is new is written: the drawing, new pictures and
  a new list go behind the end of the file (`ZipWriter` on a `ZipReader`), then the old drawing is overwritten with zeros. Until the new list
  is there the file is still the old package: a reader takes the last whole list, so a save cut short loses only itself. The whole file is
  written anew (beside the old one, then renamed over it) when the old one holds a picture the drawing no longer has, when more than a quarter
  of what is kept would be left over, near 4 GB, or when it is no package.
- **Folder**: the file stays plain text and the pictures go in `drawing.assets/` beside `drawing.curvy`, named by hash. A picture already
  there is not written again. Files the drawing no longer uses are left there.

`<hash>` is the SHA-256 of the bytes. The root key `pictures` says which there are: `{ folder?, list: [{ id, type, name, width, height }],
links: [{ file, relative }] }`. A `curvyImage` node names its picture by `picture` (the hash) or `file` (a linked file). A linked file is
looked for beside the document first (`relative`), then at its full path. A picture that is not found keeps its reference and is drawn as a
crossed box. Autosaves are always packages. Items on the clipboard carry their pictures as base64.

A curvy from before DG-53 cannot read a package.

## Symbols (DG-55, DG-56, 2026-12-30)

A symbol's definition is saved as what it is, a `curvyObject` in the root network with the tag `symbol`, its items inside; pictures in it are in the
package like any others. An instance is an object with an `instance` node: its `source` (the definition's path), a spare parameter per exposed one,
`follows`, the names of the texts that follow the definition, and its time (`timeMode` 0 loop, 1 once, 2 frame; `timeOffset`, `timeSpeed`, `timeFrame`).
A length set on a symbol is the spare parameter `cycleLength` of its definition, in frames. What an instance draws is not saved. A curvy from before DG-55 does not know the
`instance` node.

## Open: what lives outside the graph

The graph is the storage model for an object's outline, placement and paint, for layers and groups (subnets), and for live shape parameters. `SketchDocument` still holds, outside
it: `objects_` (names, flags, text state, style indices, the frame angles of the selection), `pageBackground_`, the artboards, `guides_`, `swatches_`, `graphicStyles_`, `brushes_`,
`symbols_`, `patterns_`, `defaultStrokeWidth_`, the origin and the active layer, brush, symbol and pattern. `.skb` version 4 stores those in `PAGE`, `STRS`, `STYL`, `GRPS`, `GSTY`
and `OBJS` chunks, plus the object-to-shape-node ids in `GRPH`.

**Not yet verified:** exactly which per-object fields are not recoverable from the cooked graph. Step F1 below is that audit, and the `objects` table in the file is whatever it
finds, nothing more. The aim is that the table shrinks over time as the migration in `graph-migration-roadmap.md` moves more into nodes; the roadmap's note that
`syncPathNodes` / `bindLoadedNode` stay "until a file format that stores only the graph" becomes actionable once `.curvy` carries the object-to-node mapping.

**Added 2026-11-28 (file version 3):** `document.timeline: { first: 1, last: 120, work: [40, 60] }`, optional and lenient. It is written
only when the frame range is not 0 to 48 or a work range is set; numbers that do not make a range are ignored. The frame rate and the
time stay in `graph`.

**Changed 2026-12-15 (file version 4, DG-36):** a layer's or group's transform is the `curvyObject` node's own parameters (`tx ty rot sx
sy skew px py`, written only when not the default, and the offset `offsetA`..`offsetF`), not an inner `transform` node tagged
`object:xform`; inside, the merge is the display node. Older files are refused with a message naming their version; there is no
converter (owner, 2026-12-15: no compatibility work while there are no users). The repo's sample and test files were resaved as
version 4 once, before the converter was removed.

### F1 result (2026-11-06, read from the headers, `sketchbin.cpp` chunk list and `dg03-node-truth.md`; not yet proven by a test)

`.skb` v4 writes these chunks: `PAGE GUID LAYR SWCH STRS STYL GRPS CLIP SYMB PATN BRSH IMGS ABRD GSTY GRPH OBJS`.

| Data | Where it lives now | In `.curvy` |
|---|---|---|
| Outline, placement matrix, paint warp | Nodes (`curvyPath` / `curvyShape`, `curvyTransform`) | `graph` only |
| Text words, font, size, style, warp; symbol and image references | String parameters of the shape node (mirrored, DG-03) | `graph`; the definitions they point to go in `resources` |
| Fills, strokes, effects (appearance) | Appearance nodes | `graph` |
| Layers and groups: order, visibility, lock, opacity, blend, clip | Subnet floats and strings (`layerId`, `layerOrder`, `groupId`, `visible`, `locked`, `opacity`, `blend`, `clip`) | `graph` (the `LAYR` / `GRPS` / `CLIP` chunks become redundant once the probe below passes) |
| Parametric shape numbers, expressions, keys, time, fps | Nodes and network | `graph` |
| Object name, parent link, `activeFill` / `activeStroke` / `activeEffect` (which row of the appearance is current), `frameAngle_` | **Object only** (the roadmap lists `frameAngle_` as left outside the graph on purpose) | `objects` table |
| Page size, ppi, colour mode, background; artboards; guides; swatches; graphic styles; default stroke width; origin; active layer, brush, symbol, pattern | **Document only** | `document` |
| Symbol, pattern and brush definitions; image pixels | **Document only** (`symbols_`, `patterns_`, `brushes_`, `ImageData`) | `resources` (images need a decision, see "Decisions still open") |

**Probe run (2026-11-06, `tests/graphprobe.cpp`, `GraphProbe.*`, on `Resources/samples/skyDreamer.svg`: 183 objects, 5 layers):**

- Loading the graph text alone into an empty document gives **0 objects** (of 183). There is no way yet to build objects from a graph, so the file needs either the object
  table or a new "objects from graph" builder in F3; the `.skb` v4 loader also relies on the file listing the objects and their shape node ids.
- The graph text itself round-trips exactly through `graphFromText` / `graphToText`.
- Every one of the 183 objects has its shape node, and an object's layer follows from the scope its node is in (183 of 183).
- **The object's name is not in its shape node** (0 of 183 shape nodes carry the name; all 183 objects are named). So the name is outside the graph today; cheapest fix is to
  write it to the shape node's name when the object is named, which removes it from the object table.
- The layer count after a graph-only load was 1 of 5: the layer table is rebuilt by the document's sync (`pullLayerNodes`), which `graphFromText` does not run, so this one
  says nothing about the graph; the F3 loader must run that sync and F3's tests must check it.
- **Not exercised** because the sample has none: text, symbols, images, parent links, a non-zero `frameAngle`, groups, guides, swatches, custom graphic styles, brushes. The
  probe prints zero for those; F3's round-trip tests must add a document with one of each before the table can be called final.
- 183 of 183 objects have more than one appearance row. **Third probe (2026-11-07, `GraphProbe.TheSamplesLookNodesHoldTheLooks`, `EveryKindOfLookSurvivesItsNodes`):** every look
  node is turned back into an item with `itemFrom` (the call the live sync uses to adopt a node's edits, from a default item of the node's kind) and compared field by field with
  the stored item. Sample: 427 rows (183 fills, 183 strokes, 61 effects), chain length and node type right for all, **0 rows lose a field**; 286 come back exactly and 141 differ only
  by a float step (the nodes hold floats, the items doubles). A document built to use every look feature (solid with cmyk and alpha, linear / radial with explicit axis, aspect
  and skew, point gradients, along-stroke, patterns, hidden rows, dashes, caps, joins, miter, variable width, brush, inside / outside, both arrowheads and scale, all seven
  effects with odd tint / softness / offset): 25 rows, 0 lost, 17 exact, 8 to a float step. So the appearance nodes hold every appearance field; what approach B changes is
  precision (an opacity of 0.37 comes back as the float 0.37), which makes the byte-identical `.skb` oracle fail for those rows, so B's check must compare to a float step.
  **Not probed:** the active fill / stroke / effect row, the object's own opacity and blend mode, and a look parameter driven by an expression (the probe reads base values).

**Second probe (2026-11-06, `GraphProbe.BareObjectsBoundToTheLoadedGraphRecoverWhatTheNodesHold`):** load the graph into an empty document, add one bare object per original
(type and geometry only), each bound to its node (`setGraphNode` / `setGraphRef`, as the `.skb` loader does), and compare. Of 183:

| Field | Recovered |
|---|---|
| Layer, geometry bounds | 183 (layer from the scope, geometry from the shape node) |
| Opacity, blend, visible, locked | 183, but the sample has only default values for them, so this proves nothing yet |
| Appearance rows (fills, strokes, effects) | **0**: a bound object keeps its default look. `syncAppearanceNodes` treats an object with no `appearanceSynced_` record as the one that is right and writes its look *over* the loaded nodes. |
| Active fill / stroke row | 122 (the rest differ; they are object state) |

So the appearance nodes are in the graph, but nothing adopts them on load. There are two ways to a file that does not store the looks twice:

- **A. Store the looks in the file** (the `.skb` rule: the object wins, the sync then rewrites the nodes). Safe, same semantics as today, independent of whether the appearance nodes
  hold everything (strokes with variable width, pattern and brush references, point gradients). Costs: the look is in the file twice, in the object table and in the graph.
- **B. Adopt the looks from the nodes on load** (a document method that fills `appearanceSynced_` from the nodes for bound objects). Smaller file, one truth. Costs: a change in
  `SketchDocument` internals, and it is only correct if the appearance nodes hold every appearance field, which is not yet proven.

**Decision: A first, B as a later shrink.** A is checked by an oracle: a document loaded from `.curvy` must write the same uncompressed `.skb` image as the original
(`binaryFromDocument(doc, false)`), which proves nothing was lost without comparing field by field. B then becomes "drop the looks from the file and keep that test green".

**How to prove it instead of trusting this table:** an executable probe. Build a document with one of everything, save the graph text only, load it into an empty
`SketchDocument` with `graphFromText`, and diff the cooked result and every getter against the original. Whatever differs is exactly the `objects` table and the
`document` section. The probe becomes the first F3 test, so the schema comes out of a failing test rather than a guess. Expect the first run to show gaps (object names and
the appearance's active rows are the likely ones); if a gap is cheap to move into a node, the table shrinks.

## Stages

| Stage | Work | Done when |
|---|---|---|
| F1 | **Audit and schema.** List every `SketchDocument` and `SketchObject` field that `.skb` v4 stores; mark each as recoverable from the graph or not. Fix the JSON5 schema from that. | This note gets a table of fields and their keys. |
| F2 | **jitnodes: value in, value out. Done 2026-11-06.** `jitnodes/graph/serializeValue.h`: `saveNetworkValue(builder, net, includeTime, compact)` returns the graph as a `json5::value` inside the caller's document, and `loadNetworkValue(net, value)` loads one (throws and leaves `net` alone on failure); `saveNetwork` / `loadNetwork` are now these plus the text step. The JSON5 reader is the `json5` library jitnodes and newui already share (curvy has its include path), so no new dependency. A writer must `setprecision(9)` on its stream, or coordinates round to six digits (found by the test). | `GraphValue.*` in `tests/graphprobe.cpp`: the sample's graph, stored inside another JSON5 document, comes back byte-for-byte equal to `graphToText()`; a bad value throws and leaves the network alone. Full ctest 2139 pass. |
| F3 (slice 1 done 2026-11-06) | **Writer and reader** (`curvyfile.h/.cpp`, beside `sketchsvg` and `sketchbin`): `curvyFromDocument`, `documentFromCurvy`. Never trusts the input: counts and ids are checked, a failed load leaves the document untouched (as `documentFromBinary` does). | Round-trip tests below pass, including every document `.skb` tests build. |
| F4 | **Wire it in.** `readFromFile` sniffs `.curvy` by its first bytes; `writeToFile` and the Save dialogs default to `.curvy`; SVG and `.skb` become "Export" and "Open" options; a document opened from SVG saves as `.curvy` (Save As) and the title says so. Atomic save. Recent-files and any "unsaved changes" logic follow the new extension. | Save, close, open in the running app round-trips; GUI test added. |
| F5 | **SVG export without the graph by default,** with an "include curvy graph" option that keeps `<metadata>` for tools that want a round trip. `.skb` stays readable; whether it keeps being writable is a decision below. | An exported SVG opens in a browser and in curvy unchanged from today. |
| F6 | **Sample and docs.** Regenerate `Resources/samples/` as `.curvy` (keep the SVG next to it), update `design.md`, `architecture.md`, the migration roadmap, and the tracker. | The sample opens, plays its timeline, and diffs cleanly after a resave. |

## F3 slice 1 (2026-11-06): what is built

`include/curvy/curvyfile.h`, `src/curvyfile.cpp` (in CMake's app and model source lists), tests `tests/curvyfile.cpp` (`CurvyFile.*`, 5 tests). `curvyFromDocument`,
`documentFromCurvy(text, doc, &error)`, `isCurvyDocument`, `curvyFileSupports`. Covered: page, guides, layers, artboards, swatches, graphic styles, groups and clips, the graph,
and path objects with their looks (fills, strokes with dashes, widths, brush ids and arrows, effects, solid / linear / radial / point / pattern paints). Not yet: text, symbols,
patterns, brushes, images (the writer leaves them out and `curvyFileSupports` says so; the reader refuses an object of those types).

- **Layout.** A small model (`Json`) written by an emitter of its own: numbers as the shortest decimal that reads back exactly (floats as the shortest float, so `0.1`), keys
  unquoted, short containers and arrays of numbers on one line, everything else one member per line. `skyDreamer`: 848,800 bytes (the SVG is 701,513), 23,100 lines, longest line
  1,133 characters, no `&quot;`. Enums are still plain numbers (blend mode, cap, join, effect, object type); names for them are a later readability pass.
- **Proof.** A document loaded from `.curvy` writes the same uncompressed `.skb` image and the same graph text as one that went through `.skb`; a saved file reloads and saves
  byte-identically; the sparkle expressions still move things after the trip; 10 kinds of bad file are refused with a message and leave the document untouched.
- **Two things found on the way.** (1) The reader must run inside a `SketchDocument::Batch`: without it every `add` syncs the graph while only some objects exist, and the sync
  deletes the nodes of the objects not added yet (shapes became paths, transforms doubled; fixed by the batch, as `documentFromBinary` does). (2) Outlines of objects whose
  shape node is not in the root graph are written exactly, as `{cmds, xy}`; six-digit path text made them differ from their nodes.
- **`GraphDocument::graphReplaced()`** is new: a loader that replaced the network itself (`jitnodes::loadNetworkValue(document.network(), ...)`) calls it to refresh what
  depends on the graph.

## F3 slice 2 (2026-11-07): what is added

Text, symbol instances, pictures and the libraries. An object row gains `text: { words, font, size, matrix, style?, warp? }`, `symbol: <id>` or `image: <index>`. A `resources`
section holds `symbols` and `patterns` (`{ id, name, box, content }`), `brushes` (`{ id, name, kind, params, art? }`) and `images` (`{ name, data }`, base64 of the original file bytes).
`content` and `art` are whole `.curvy` documents (same shape as the file), so the reader is recursive (depth limit 8) and each is built in a document of its own before the
main one is touched. Proof: `CurvyFile.TextSymbolsPatternsBrushesAndPicturesComeBackAsTheSkbRoundTripDoes` (same `.skb` image as through `.skb`, resave identical),
`BadLibrariesAreRefused`. Not covered by a test: text on a path, and the fallbacks (a symbol or picture that cannot be found becomes a plain path, as in `.skb`).
`curvyFileSupports` is now always true.

## Tests

- Round trip for every kind of object the `.skb` and SVG tests cover (paths, parametric shapes, text, groups, layers and sublayers, effects, gradients and patterns, brushes,
  symbols, artboards, guides, expressions, time-driven parameters): save, load, compare the cooked geometry and the graph text; save again and the two files are byte-identical.
- `skyDreamer`: save as `.curvy`, load, play the timeline, the sparkles still pulse in every layer (the DG-14 case).
- Old files: SVG with metadata, SVG without it, `.skb` v1 to v4 all still open.
- Hostile input: truncated file, wrong `format`, higher `version`, duplicate or dangling node ids, huge counts, deep nesting; none crash, all leave the document untouched.
- Atomic save: a failed write (read-only target, full disk simulated) leaves the previous file intact.
- Size and speed: record the `.curvy` size and load time for `skyDreamer` and for the 1000 shape document next to the SVG figures; no budget test until there are numbers.
- GUI: save, close, open; Save As SVG; opening an SVG then saving offers `.curvy`.

## Autosave and crash recovery (v2, 2026-12-14, DG-19)

The v1 timer (`writeRecoveryCopy`, `%APPDATA%\curvy\autosave`, `.svg` fallback copies, the `CURVY_AUTOSAVE_SECONDS` hook) did not come
over to v2. v2 writes an autosave with the same writer as Save, as a copy: newui's `Document::saveCopy` leaves the document's path and
modified flag alone, and newui's `Document::recover` reads a copy back as the file it was made from. The folder (`autosave` beside the
settings file), the file names, when it writes and what deletes it are in `docs/architecture.md` ("Autosave and recovery").

## Decisions still open

1. **Does `.skb` stay writable?** Settled by v2 (2026-12-14): v2 has no `.skb` reader or writer at all; `.curvy` is the only native format.
2. **Embedded images** (when images are added): inline base64 in the text file, or a zip container `.curvy` with the JSON5 inside and the images beside it? Not needed until
   images exist; the version number allows adding it.
3. **Should the graph part be separable?** A `.curvy` could reference a library graph in another file. Not planned; noted because the text form makes it possible later.
4. **JSON5 reader location** (F2): newui's reader if jitnodes may depend on it, otherwise a small reader in jitnodes.

## Risks

- The per-object table is where fidelity can be lost; the audit (F1) and the `.skb`-equivalence tests are there for that. A field forgotten in F1 shows up as a failing round
  trip, not a silent loss, because the tests compare against what `.skb` keeps.
- Load time of a text parse for very large documents (2000+ objects) against `.skb`'s binary read. Measure in F3 before deciding on item 1; gzip costs little and the reader
  already sniffs it.
- jitnodes changes (F2) must be carried to `D:\code\jitnodes`, like the earlier ones.
