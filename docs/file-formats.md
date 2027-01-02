# File formats

What Curvy reads and writes, and how much of each format is supported.

**v2** reads and writes its native `.curvy` format (`docs/native-format.md`), SVG and PDF, and reads Illustrator files
(`docs/io-plan.md`; PDF in the next two sections). The rest of this page, from "Summary" on, describes the **v1** io code, which is not built:
what is not ported yet is parked in `attic/v1-io/` (`docs/reorganize-plan.md`), what is ported is in git's history.

## PDF and Illustrator import in v2 (`.pdf`, `.ai`; FF-09, 2026-12-21)

Source: `src/io/pdf/` (`pdfobjects` the file's syntax, filters and encryption; `pdfcolor`; `pdffont` and `fontprogram`; `pdfcrypt`; `pdfformat`
the pages and the mapping to the document). Reached through Open, `file.import`, `file.importPdf`, `file.place`, `doc.import_file`,
`doc.place` and `curvyCli`. An `.ai` file must be saved with "Create PDF Compatible File".

- **Pages:** an artboard and a layer per page, both "Page N" with N its number in the file, side by side with a 40 pt gap, tops level
  (`docs/io-plan.md` section 7, decision 7). An artboard has its page's size (crop or media box, and `/Rotate`), a white background and no bleed (a
  trim box is not read). The first page read is the active artboard.
- **Choosing pages:** Open, Import and Place ask first when the file has more than one page (`Resources/pdfpagesdialog.newui`, mockup
  `docs/mockups/pdfpagesdialog.html`): all pages, the first N, or a list such as `1,5,10` or `2-4,9`. Python gives the `pages` option instead
  (`doc.import_file(path, pages=[1, 3])`). The CLI reads every page: its `--option` belongs to the export. At most 500 are read.
- **Drawing:** each painted path is a shape with a fill and / or a stroke, its points in page coordinates. Opacity and blend mode go on the shape; a
  transparency group drawn with either becomes a group object.
- **Colour:** gray, RGB, CMYK, Lab, ICC (by component count), Separation / DeviceN (function types 0, 2, 3) and Indexed become RGB.
- **Text** (TX-16) is live where its font is installed and the file tells its characters: Text objects, each line made of the show operations that
  go on along one baseline in one look. Its letters stand where the file has them, by tracking and kerning; a gap of 0.2 em counts as a space; turned,
  scaled or skewed text has that on its object. Helvetica, Times and Courier are Arial, Times New Roman and Courier New. A font neither installed nor
  embedded is shown in a substitute, tracked to the file's width, with a warning. Text in an embedded font that is not installed, whose characters are
  not told, or that reads from right to left becomes the font's outlines, one path per run, labelled with its characters. The option `text=outlines`
  does that for all text; what no embedded font has is then left out. Type 3 fonts are left out.
- **Paragraphs** (TX-19): lines that follow each other in one look, an even step apart (0.7 to 2 times the size) and level at the left, the centre or
  the right, with nothing drawn between them, become one text with line breaks and that alignment; the step is its leading. Kerning stays on the letters it was found on.
  When both edges line up and the last line is short, the paragraph becomes justified area text, but only if wrapping it in its box gives the same line
  ends and letter places; otherwise it stays left aligned with its line breaks. The option `paragraphs=off` keeps a text per line.
- **Files:** objects are found by scanning, so damaged and incrementally updated files open. Filters: Flate, LZW, ASCIIHex, ASCII85, with PNG
  predictors. RC4 and AES-128 encryption with an empty user password; a file that wants a password, or uses AES-256, is refused with the reason.
- **Metadata:** title, authors, subject (description), keywords and creation date.
- **Approximated, with a warning:** a shape cut by a clip path is drawn whole
  (one wholly outside it is left out); dashes are solid; caps and joins are butt and miter; soft masks are dropped
  (but see "Gradients in imports"); Hue, Saturation and
  the like draw as Normal; layers the file hides are drawn.
- **Images** (DG-54) are Image objects, inline ones too; see "Pictures in PDF and SVG" below. Left out, with a warning: JPEG 2000 and JBIG2
  pictures, and those with mixed (Group 3, 2-D) fax rows.
- **Left out, with a warning:** tiling patterns, Type 3 fonts, shapes outside the page, and streams in other
  filters (RunLength, JBIG2, JPEG 2000).
- **Known limits without a warning of their own:** composite fonts are read with the
  Identity encodings only.

Tests: `tests/test_pdf.cpp`, on files written in the test. By hand with `curvyCli`: the two papers in `docs/` (one a scan of
ten fax pictures, one of 10 pages with some thousands of drawn strokes, about 4 s to read and write as SVG).

## Shared points in `.curvy` (DG-59)

Geometry a node keeps (`geometries`, and `frozen` of a frozen node) has its primitives in `prims` as `[start, count, closed,
kind]`, `start` and `count` being places in the points. When primitives share points (indexed primitives, jitnodes'
`docs/indexedPrimitives.md`), the geometry also has `vertices: [point indices]`, and the entry of an indexed primitive has a fifth number, 1: its
`start` and `count` are places in `vertices`. The kinds are 0 polyline, 1 cubic, and, always indexed, 2 triangles (3 points each), 3 Coons patches
(12 each) and 4 tensor patches (16 each). Example, two triangles on a square: `points: 4, prims: [[0, 6, 0, 2, 1]], vertices: [0, 1, 2, 0, 2, 3]`.

The file version stays 5: a file without indexed primitives is written as before. A curvy from before DG-59 refuses a file that has them
("primitive must be an array of 4 numbers"). Reading refuses an index that is no point and a count the kind cannot have. Tests:
`tests/test_indexedprimitives.cpp`, jitnodes `graphsKeepIndexedPrimitivesAndSnapshotsShareTheirList`.

## Gradients in `.curvy` and SVG (PN-11)

- **`.curvy`:** the parameters of the Fill and Stroke nodes, written when they are not at their defaults: `paint` (0 solid, 1 linear, 2 radial, 3 points, 4 conic, 5 function),
  `spread` (pad, repeat, reflect), `axis` (0 angle, 1 box fractions, 2 the object's space), `startX` `startY` `endX` `endY`, `angle`, `aspect`,
  `skew`, `colorSpace` (sRGB, linear), `alongStroke` (strokes), `perLetter` (on a text: over each letter's box), `stops` as `offset r g b a[ @link]; ...` with numbers in 0..1, and for keyed
  stops `stopsKey` (whose values are list numbers) with `stopLists` as `1=<stops>|2=<stops>`.
- **SVG export:** `linearGradient` and `radialGradient`, one for all shapes that need the same. In `objectBoundingBox` units when the axis is in
  the shape's box and the shape is not turned or leaned on the way to the page, else `userSpaceOnUse`; text always the latter. Aspect, skew and a turn are the
  `gradientTransform`; `spreadMethod`, `stop-opacity`. A linear-light blend or an intensity is written as more stops. A stroke coloured along its
  length is short pieces, with a warning.

- **Point gradients** (PN-07): `paint` is 3, and each stop has a place: `offset r g b a x y radius`, in fractions of the box and of its longer side; a
  stop without them has its place by its offset. Neither SVG nor PDF has them: both get a drawn picture (`pictureResolution`, 144 pixels to the inch, at most 4096
  pixels a side), with the warning "N point gradients, drawn as pictures: " and the objects' names. SVG: a `<pattern>` with the picture as its one tile, and the mean colour after
  it (`url(#points) #555555`). PDF: the picture cut to the path of a fill, a tiling pattern for a stroke.
- **Conic gradients** (PN-14): `paint` is 4. The axis starts at the centre and ends where the turn starts; the colours go round once, clockwise.
  PDF: a mesh shading (type 4), a fan of 360 thin triangles round the centre, so it stays vectors on fills, strokes and text; a second mesh is the
  soft mask when the stops are not equally opaque. SVG has none: a drawn picture as for point gradients, with the warning "N conic gradients, drawn
  as pictures: ...". curvy's own PDF import draws meshes into pictures until PN-16.
- **Function paints** (PN-15): `paint` is 5, `function` the wrangle program and `functionA` to `functionD` its a, b, c, d. PDF: a shading by a function
  (type 1) with the program as a calculator function (type 4), sharp at any zoom; one that cannot be said so is a picture, and the node says why. SVG: a
  picture as for point gradients.
- A text with a gradient for each letter (`perLetter`) is written to SVG as outlines, since a `<text>` has one box for all its letters.

## The export check (PN-17)

An export is drawn in memory first. What had to be drawn as a picture (today point gradients, conic gradients and function paints in SVG, function paints PDF has no function for, splats) is in
`IoResult::pictures` and in the warnings. The editor asks about it before it writes a file (Export, the pictures' resolution, Show on canvas, Cancel);
`curvyCli --strict` and Python's `strict=True` fail instead and write nothing. Design: `docs/gradients-plan.md`, PN-17.

## Gradients in imports (PN-13)

- **SVG:** `linearGradient` and `radialGradient` on fills, strokes and text, with `gradientTransform`, `spreadMethod`, `stop-opacity`, `fx` `fy` `fr`
  and what `href` refers to. `objectBoundingBox` units come in as fractions of the shape's box, `userSpaceOnUse` in the object's space.
  `color-interpolation: linearRGB` is the linear-light blend. Without stops nothing is painted; with one stop, or no length, the last colour.
  A `<text>`'s box is its lines at the height of their fonts.
- **PDF:** axial and radial shadings (types 2 and 3) in patterns and with `sh`, for fills, strokes and text, in the object's space. Functions of every type,
  the calculator's (4) too, are looked up at 257 places and where they are joined, and the stops kept that a straight line between the others
  would miss by more than 0.6 of 255. Where `Extend` is false and the shape goes on, the gradient ends in a clear stop, or in the
  pattern's `Background`.
- **PDF soft masks:** one that is only a gradient goes into the stops' alpha, on one colour or on a gradient along the same axis (how curvy and
  others write see-through gradients). Any other is dropped, with a warning.
- **PDF shadings by a function** (type 1, PN-15) are function paints, in the object's space: the functions as wrangle code. Outside `Domain` they are clear, or
  the pattern's `Background`. A soft mask of that kind, on a colour or on another of them, is the program's alpha.
- **Two circles** (PDF type 3, `fr`): one inside the other is a radial gradient with a focus; the larger one may come first. Circles that do not hold
  each other come out nearly the same, with a warning; so does `fr` with a repeat.
- **Drawn as a picture, with a warning:** PDF meshes (4 to 7), and shadings by a function (type 1) that wrangle code cannot say, three pixels to the point and at most two
  million, cut to the shape, until PN-16. Text painted with one is outlines. A stencil picture painted with a gradient is its middle colour.
- The **focus** is `focusX` and `focusY` of the Fill and Stroke nodes, from the centre along and across the axis in parts of the radius; exported as `fx`
  `fy` and as the first circle.

Tests: `tests/test_gradientimport.cpp`; the round trips in `tests/test_gradients.cpp`; functions in `tests/test_functionpaints.cpp`.

## PDF export in v2 (`.pdf`; FF-10, 2026-12-21)

Source: `src/io/pdf/pdfwriter.cpp`. Reached through `file.export`, `file.exportPdf` (Export ring P), `doc.export_file` and
`curvyCli --export`. `.ai` is not written (`FormatInfo::writeExtensions`).

- **Pages:** PDF 1.4, one page per artboard in page order, as drawn at one frame. A page has its artboard's size; a bleed is added around it, and
  the trim box is then the artboard. A shape is written on every page it reaches; shapes on no artboard are left out, with a warning.
- **Drawing:** each shape is a path with its fill, even-odd rule and stroke, in RGB (v2 keeps every colour as RGB). Alphas are graphics states;
  each layer, group or object with an opacity or blend mode is a transparency group, nested as the objects are. Hidden objects are left out.
- **Gradients** (PN-11): shading patterns, axial (type 2) or radial (type 3), with the stops as stitched exponential functions. Stops with alpha
  are a soft mask (a form with the same shading in gray), the opacity a graphics state. Repeat and reflect are written out over the shape, up to
  200 lengths of the axis each way. A linear-light blend or an intensity is written as more stops, clamped at white. A stroke coloured along its
  length is short pieces of one colour, with a warning.
- **Splats:** a picture with a soft mask over the shapes, `pictureResolution` pixels to the inch and at most 4096 pixels a side, with a warning. Additive
  splats are added to each other in it, but laid over the shapes as a normal picture.
- **Images:** see "Pictures in PDF and SVG" below.
- **Metadata:** title, authors, description, keywords and dates in the document information, and those plus copyright, licence and
  (only when asked) the location as XMP. Custom fields are not written.
- **Options:** `frame` (-1: the current one), `artboards` (their numbers in page order, `1,3-5`; empty: all), `effects` (`image` / `omit`), `pictureResolution`, `symbols` (`once` / `expand`), `pageColor`, `metadata`, `includeLocation`. White and see-through
  page colours are never written.
- **Not written:** object and layer names (no optional content), live text, colour profiles, PDF/A or PDF/X conformance.

Tests: `tests/test_pdfexport.cpp` compares the painted page with the same page read back. By hand: two files drawn with Windows' own PDF
renderer (`Windows.Data.Pdf`), so not only with curvy's reader.

Coverage ratings are judgements, not measurements: **Full** means everything the format normally holds for vector illustration round-trips; **High** means common content works and only rare features are missing; **Partial** means a useful subset; **Minimal** means only the basics. Anything not listed under "Supported" should be assumed unsupported.

## Summary

| Format | Extension | Open | Save / Export | Coverage |
|---|---|---|---|---|
| SVG | `.svg` | yes | yes | Native format. Own files: Full. Foreign files: Partial |
| Compressed SVG | `.svgz` | yes | yes | Same as SVG (gzip detected by content) |
| Sketch Binary | `.skb` | yes | yes | Full (native, lossless for the document model) |
| PDF | `.pdf` | import | export | Export: High. Import: Partial |
| Illustrator | `.ai` | import | no | Partial, only for PDF-compatible files |
| EPS | `.eps` | no | export | Partial |
| PNG / BMP / QOI | `.png` `.bmp` `.qoi` | place / trace | export | PNG: Full. BMP, QOI: Full for opaque or alpha pixels |
| JPEG | `.jpg` `.jpeg` | place / trace | no | Read only (Blend2D cannot write JPEG) |

Formats are told apart by their first bytes, not the file name (`.skb`, gzip, `%PDF-`).

## Text in v2 (TX-11, 2026-12-26)

- **`.curvy`** stores what a text says and how, never outlines: its Text node (`curvyText`) has the strings `text`, `font` (the family's name) and
  `kerning` (`"3:-40,7:20"`: before character 3 the gap is 40/1000 em narrower; characters are code points, line breaks included) and the numbers `x`, `y`
  (the first baseline's start), `size`, `bold`, `italic`, `tracking`, `leading`, `align` (0 left, 1 centre, 2 right, 3 justify), `autoKern`, `kind` (0 point
  text, 1 area text) and for area text the box's `width` and `height`; (`x`, `y`) is then the box's top left corner. Where the lines wrap is not stored.
  TX-17 adds `revealBy` (0 everything, 1 characters, 2 words, 3 lines), `reveal`, `cursor` and `cursorBlink`, and text animators (`curvyTextAnimator`)
  between it and the Glyphs node; scrambled letters are not stored, only their seed. The Glyphs node (`curvyGlyphs`) stores nothing of its own. Opened where the font is not installed, the text is drawn in a substitute and keeps the font's name.
- **SVG and PDF export** write each glyph as a filled outline, as any shape; the raster export draws them.
- **SVG export with `text=live`** (TX-16) writes `<text>`: a `<tspan>` per line with its start, `dx` for kerning, `font-family` with a generic one after it,
  and a `<textPath>` for text on a path. It looks the same only where the font is installed. A text whose letters are changed one by one (a node between
  Text and Glyphs), that is partly revealed or that shows its cursor is written as outlines, with a warning.
- **SVG import** (TX-16) makes live texts of `<text>`, `<tspan>`, `<a>` and `<textPath>`: `x`, `y`, `dx`, `dy`, `font` and its parts, `text-anchor`,
  `letter-spacing`, `word-spacing`, `textLength`, `xml:space`. A text has one style, so an element with several looks becomes a group of texts; evenly
  spaced lines of one look are one text. A font that is not installed keeps its name and is shown in a substitute, with a warning. Not read, with a
  warning each: `rotate`, vertical writing, `text-decoration`, `<flowRoot>`.
- **PDF import**: see "Text" in the PDF section above.

## SVG (`.svg`, `.svgz`) - the native document format

Source: `attic/v1-io/include/curvy/io/svg/sketchsvg.h`, `attic/v1-io/src/io/svg/sketchsvg.cpp`. Curvy files are ordinary SVG plus `data-*` attributes carrying what SVG cannot (object type and name, frame angle, original color space, ppi, artboards, layers, guides, swatches, symbols, patterns, brushes, graphic styles, node graph).

- **Own files:** Full. Everything in the document model round-trips.
- **Other SVG files, supported:** `path` (all commands, arcs), `rect`, `circle`, `ellipse`, `line`, `polyline`, `polygon`, `g`, `transform`, fill/stroke/opacity as attributes or `style=""`, named / `#rgb` / `#rrggbb` / `rgb()` colors, linear and radial gradients (objectBoundingBox or userSpaceOnUse, `href` stops).
- **CSS:** rules in `<style>` elements with a simple selector (`.class`, `#id`, `tag`, `tag.class`, comma lists) are folded into each matching element's `style=""` before reading, in file order; the element's own `style=""` wins. Drawing tools such as CorelDRAW write all their colors this way (`.fil0 {fill:#EFDAC4}`). Not read: descendant / child / attribute / pseudo selectors, `@media`, specificity.
- **Other SVG files, skipped:** `<text>` not written by Curvy, `<image>`, clipping and masks, filters, `<use>` beyond what Curvy writes, animation.
- **Estimate:** roughly 60-70% of what typical exported-from-a-drawing-tool SVG contains; much lower for SVG that leans on filters or clip paths.

## Background Open and Save

Source: `backgroundtask.h`, `sketchcontroller.cpp`, `loadingoverlay.h`, `workspacecontroller.cpp`.

In the app, Open, Import PDF, Save and Save As run on a worker thread (`SketchDocumentController::setBackgroundIo(true)`; headless runs and tests stay synchronous). The worker calls `Document::load` / `save` on the live document: there is no scratch copy.

- **Busy flag:** `SketchDocument::busy()` is `Loading` or `Saving` from the start until the worker's end is handled on the UI thread. Every file command, `runCommand` and the autosave refuse while it is set (`refuseWhileBusy`). The controller holds an outer `SketchDocument::Batch` so the document announces nothing until the worker is done (the announcement, and with it the live-shape sync, then runs on the UI thread).
- **UI during the work:** the root view's children are hidden (the canvas and panels paint the document), the frame window is disabled with `EnableWindow` (no mouse or keys reach the document), and a `LoadingOverlay` shows the task name and a ring with the percentage - or a turning arc while the importer cannot tell. Esc cancels (polled with `GetAsyncKeyState`, since a disabled window gets no keys).
- **Hand-over:** the worker posts its end with `RunLoop::post`; `finishBusy` then waits for the thread (a condition variable in `BackgroundTask::waitFor`), releases the batch and the busy flag, and runs the same completion as the synchronous path. `onModifiedChanged`, which `Document::load` / `save` fire on the worker, is marshalled to the UI thread (`SketchDocumentController::onUiThread`).
- **Progress and cancel:** `TaskProgress` (atomic fraction and cancel flag) is passed to the readers: the SVG reader reports elements read out of all elements, the PDF import reports pages, the SVG writer reports objects. `.skb` and gzip steps are indeterminate and not interruptible.
- **Limits:** a job over 10 minutes (`setBusyLimits`) is cancelled by the controller's 33 ms tick. If the worker still ignores the cancel after 20 s the UI is given back with an error and the document stays busy until the thread really ends.
- **Cancelled / failed:** a cancelled or timed-out Open leaves an empty untitled document (the old content was already replaced). A cancelled Save leaves the file on disk untouched: the text is built before the file is opened for writing.
- **Startup:** a file named on the command line is opened from `RunLoop::onStart` (`WorkspaceController::openStartupFile`), because the worker reports through the loop.
- **Not covered:** the exports (PDF, EPS, image) still run on the UI thread; recovery from an autosave is synchronous.

## Sketch Binary (`.skb`)

Source: `sketchbin.h`, `sketchbin.cpp`. Chunked little-endian binary (`SKB1`), gzip body by default, for documents with very many shapes. Unknown chunks are skipped so newer files stay readable. Versions 1-4 are read.

- **Coverage:** Full for the document model (page, objects, appearance, text, graphic styles, groups). Geometry is stored as float32 steps, so values match to float precision, not exactly.
- Corrupt or truncated files are rejected without changing the open document.

## PDF export in v1 (`.pdf`)

Source, in git's history (up to 6406572): `attic/v1-io/include/curvy/io/pdf/pdfexport.h`, `attic/v1-io/src/io/pdf/pdfexport.cpp`. PDF 1.4, one page per artboard.

- **Supported:** vector paths; RGB, CMYK and gray color; axial and radial gradients (with stitched stops); tiling pattern fills; dashes, caps, joins, miter limit; clipping masks; group and object opacity and blend modes; symbols; pictures (with soft mask); text as outlines; brush strokes and variable-width strokes as outlines.
- **Pages and pictures:** a page holds only the objects whose bounds touch its artboard, so export time and size grow with the content, not with pages times content. A picture is stored once however often it is placed; a baseline JPEG (gray or RGB) is written as its own bytes, any other picture as Flate-compressed RGB (level 1) with a soft mask when it has transparency.
- **Rasterised:** shadows, glows and blurs become a 2x picture placed in position.
- **Not supported:** live text (no fonts embedded, so text is not searchable), ICC profiles, spot colors, layers (OCG), PDF/A or PDF/X conformance, compression beyond Flate.
- **Estimate:** High. Visually faithful for nearly all Curvy documents; not suited to prepress workflows.

## PDF and Illustrator import in v1 (`.pdf`, `.ai`)

Replaced by the v2 reader above; kept for what v2 has no objects for yet (images, gradients, clipping, live text).
Source, in git's history (up to 4825a19): `attic/v1-io/include/curvy/io/pdf/pdfimport.h`, `attic/v1-io/src/io/pdf/pdfimport.cpp`. File > Import PDF / Illustrator. One artboard per page, laid out left to right with a 40 pt gap. The result is an untitled, modified document.

- **Supported:**
  - File structure: objects found by scanning (works without a cross-reference table, after incremental updates, and on slightly damaged files); object streams; page tree with inherited media box, resources and `/Rotate`.
  - Filters: Flate (with PNG predictors), ASCIIHex, ASCII85; JPEG (`DCTDecode`) for images only.
  - Content: paths (`m l c v y h re`), painting (`f F f* S s B B* b b* n`), graphics state (`q Q cm w J j M d gs`, with `LW LC LJ ML D ca CA BM`), form XObjects (nested, with matrix), images (8-bit gray, RGB, CMYK; JPEG; image masks; soft masks of the same size). Images keep the `ca` opacity they are drawn under.
  - Blend modes: `/BM` Multiply, Screen, Overlay, Darken, Lighten, ColorDodge, ColorBurn, HardLight, SoftLight, Difference, Exclusion, Hue, Saturation, Color and Luminosity become the object's blend mode (the last four are blended by hand when an object or group is composited, since Blend2D has no operator for them; on a single fill or stroke inside an object they draw as Normal). A form with `/Group /S /Transparency` drawn under `ca` below 1 or a blend mode becomes a group object that carries that opacity and blend mode; inside the form they start over (as the PDF model says). Isolated / knockout flags and a soft mask on a group are not honored; `Luminosity` and the other non-separable modes are not available.
  - JPEG images are decoded on several threads before the pages are read (`decodeJpegsInParallel`); the 90 MB, 103-page magazine imports in about 2 s.
  - Color: DeviceGray / RGB / CMYK, CalGray / CalRGB, ICCBased (by component count); Separation, DeviceN, Lab and Indexed are approximated (tints become gray, others are guessed by component count).
  - Gradients: shading patterns of type 2 (axial) and 3 (radial) with function types 2 and 3 (sampled at 17 points plus stop boundaries); the `sh` operator fills the current clip with the same gradient.
  - Clipping: `W` / `W*` become clipping groups (one per nested clip level, closed by `Q` or the end of the form); the clip path is the group's topmost member. A clip to the page's own bounds is dropped. `W*` makes the clip path even-odd.
  - Pages: a file of several pages is laid out side by side, so each page's content is wrapped in one clipping group of its page box (what a viewer crops would otherwise show on the neighboring page). A one-page file gets no such group.
  - Even-odd fills: `f*`, `B*` and `b*` set the object's fill rule, which is kept in SVG as `fill-rule="evenodd"`, written back as `f*` in PDF and `eofill` in EPS, and used by hit testing.
  - Soft masks: an ExtGState `/SMask` (luminosity or alpha, with `/BC`) is rendered over the page; every object painted while it is active is drawn through it and kept as a picture, because the document has no opacity masks. Such objects stop being editable vectors.
  - Embedded fonts (`attic/v1-io/src/io/pdf/fontprogram.cpp`, `FontProgram`): TrueType (`glyf`, composites included), OpenType with CFF outlines, Type 1 (`FontFile`: PFB or bare, eexec binary or hex, charstring and `Subrs` decryption, flex, hint replacement, `seac` accents, the font's own `/Encoding`), and bare CFF (`Type1C`, `CIDFontType0C`, with local and global subroutines, flex operators, CID charsets and FDSelect). A run of text in such a font becomes one path made of the font's own glyph outlines (named after its text), so the letterforms are exact whatever is installed; `PdfImportOptions::textAsOutlines = false` asks for live text instead. Glyphs are found by `/Differences` glyph name, then by Unicode through the font's cmap or glyph names, then by the font's own encoding; composite fonts go by CID (or `CIDToGIDMap`). Fonts are read once per file and their glyph paths cached. Not read: hinting, CFF `seac`-style accented endchar, Type 3 glyph procedures. The words are no longer editable text; where the characters are known the path's name keeps them.
  - Live text: each show operation (`Tj TJ ' "`) of a font whose program is missing or unreadable becomes a live Text object, with `BT Tf Td TD Tm T* Tc Tw Tz TL Ts Tr` honored (render modes fill, stroke, both; invisible is skipped). Characters come from the font's `ToUnicode` map, else its encoding (WinAnsi or MacRoman, plus `/Differences` glyph names); advances come from `/Widths` (`/W`, `/DW` for composite fonts), or from the installed font when the file gives none. The font is the installed one of the family in `BaseFont` (subset prefix and `MT`/`PS` suffixes dropped; Helvetica, Times and Courier map to Arial, Times New Roman and Courier New), bold and italic from the name and the descriptor. A `TJ` kern wider than a quarter em becomes a space. The run's length in the file is kept: the object's tracking is set so the stand-in font fills the same width (within 0.3 em per character). A font that is not installed (and has no readable program) is replaced by Courier New (fixed-pitch descriptor), Times New Roman (serif) or Arial, and widths can drift where the file gives none (checked against PyMuPDF's render on a 115-page Courier screenplay and a 103-page magazine with Type1 and Type0 fonts, 90 MB, imported in about 4 s); that magazine is encrypted and opens as it is; composite fonts without `ToUnicode` and Type 3 fonts are skipped.
- **Choosing pages:** in the app a PDF with more than one page first opens the Import PDF Pages dialog (`Resources/pdfpagesdialog.newui`, mockup in `mockup/pdfpagesdialog.html`): all pages, the first N, or a list such as `1,5,10` or `2-4,9` (`parsePageList`). Chosen pages become artboards named by their number in the file (`PdfImportOptions::pages`); when only some pages are chosen the file's pictures are decoded as the pages draw them instead of all up front. Tests and scripts import every page unless `SketchDocument::setPdfPages` is called first.
- **Images with a soft mask:** a JPEG's `/SMask` (any size) becomes its alpha channel.
- **Not supported (skipped, not an error):** mesh shadings (types 4-7), function types 0 and 4, tiling patterns, soft-mask transfer functions, optional content (layers), inline images, 1/2/4/16-bit images, JPEG 2000 / CCITT / JBIG2 / LZW filters, AES-256 encryption (revision 5 / 6) and files that need a password (both refused).
  - Encryption: the standard security handler with an empty user password opens as is: RC4 40 / 128 bit and AES-128 (`/V` 1 to 4, `/R` 2 to 4), with crypt filters (`StmF`, `StrF`, `Identity`), per-object keys, `EncryptMetadata`, and the file key checked against the user entry (so a file that really wants a password is refused, not shown as garbage). Strings are decrypted when the file is read, streams when they are used. `src/pdfcrypt.cpp` holds MD5, RC4 and AES (checked against the published test vectors); decrypting the 90 MB magazine adds about 0.8 s. The Open dialog only says "Could not open" for a refused file; `documentFromPdf` can return the reason.
- **Illustrator `.ai`:** only files saved with "Create PDF Compatible File" (all modern ones) work. The private Illustrator data is ignored, so layers, live effects, symbols and brushes arrive as plain geometry. Pre-CS PostScript-based `.ai` files are not supported.
- **Estimate:** Partial. Good for logos, icons and flat or gradient artwork. Poor for documents that are mostly text. Checked on three real Illustrator exports (`DarkTech_*`), which import with clipping and gradient shading intact.

## EPS export (`.eps`)

Source: `attic/v1-io/include/curvy/io/eps/epsexport.h`, `attic/v1-io/src/io/eps/epsexport.cpp`. Encapsulated PostScript level 2 for the **active artboard** only.

- **Supported:** vector paths; RGB, CMYK and gray color; dashes, caps, joins; clipping groups; symbols; text as outlines; brush strokes as outlines; gradients as 96 vector bands; pictures as ASCIIHex RGB.
- **Approximated:** colors with opacity are mixed with the page color (white if the page is transparent). Gradient and picture transparency is flattened onto the page color. Objects with shadows, glows, blurs or pattern fills become opaque pictures.
- **Not supported:** transparency, group opacity, blend modes, multi-artboard output, preview image (TIFF/EPSI header), embedded fonts or live text, DSC color separation comments, EPS import.
- **Estimate:** Partial. Correct for flat artwork on a plain page; visibly different where transparency overlaps other content.

## Placed pictures in v2 (DG-53, 2026-12-28)

PNG, JPEG, WebP, TIFF and BMP are placed as Image objects (Place, dropping files on the canvas, `layer.add_image`), embedded or linked. newui's
`decodeImage` reads them with the system's decoder, converts an embedded colour profile to sRGB and turns the picture as its EXIF orientation
says. PNG and EXR renders draw them like any object. How the `.curvy` file keeps them: `native-format.md`, "Pictures".

## Symbols in v2 (DG-55, DG-56, 2026-12-30)

A `.curvy` document keeps its symbols: each definition once, each instance as its symbol's name, its own values and its transform
(`native-format.md`, "Symbols"). PNG and EXR get every instance as the artwork it draws, at the instance's own time.

**SVG, read** (DG-56). A `<use>` is an instance, and what it names a symbol, whether a `<symbol>` or any element with an id; uses in it are instances
in that symbol. `x`, `y`, `width`, `height`, the `viewBox` with `preserveAspectRatio`, the use's transform and opacity are the instance's. A second
symbol of the same element ("ring 2") is made for a use that hands down another look (`fill` and the like), and for one at another size when the
element has strokes, because an instance's strokes keep their width. The warnings count those, uses of something in another file, and uses inside themselves.
A `<symbol>` is not clipped to its viewBox.

**SVG, written:** option `symbols`: `expand` (default: every instance as a copy) or `use` (with `structure=layers`): each symbol once in `<defs>`, a
`<use>` for each instance, uses in symbols too. Instances at another time, or at another size with strokes, get a symbol of their own. An
instance with values of its own is written as a copy, with a warning.

**PDF, written:** option `symbols`: `once` (default) or `expand`. What several instances draw alike is one form XObject, used by each; an instance at
another time or with values of its own is drawn separately. The page looks the same either way. Both writers find the instances with
`InstanceShapes` (`include/curvy/io/instanceshapes.h`).

## Pictures in PDF and SVG (DG-54, 2026-12-28)

Source: `src/io/imageobject.cpp` (an Image object from what a file says), `src/io/pdf/pdfimage.cpp`, `src/io/svg/svgimage.cpp`, and the two
readers and writers. Tests: `tests/test_imageformats.cpp`.

**PDF, read** (`pdf::ImageReader`, `pdf::readImages`)
- A JPEG keeps its bytes. Its EXIF part is taken out, because a PDF shows a JPEG as it is stored, whatever its EXIF says.
- Everything else becomes a PNG: 1, 2, 4, 8 and 16 bits a sample; gray, RGB, CMYK, Lab, ICC, Indexed, Separation and DeviceN colours;
  `/Decode`. Fax pages (CCITT G3 and G4) are read by the system's TIFF decoder, so not on Linux.
- A soft mask (`/SMask`, with `/Matte`), a stencil mask (`/Mask`) or a colour key becomes alpha, at the finer of the two sizes; a JPEG that has one becomes a
  PNG. A mask that hides nothing leaves the JPEG as it is.
- An image mask is painted in the fill colour of the moment: one picture for each colour.
- A CMYK JPEG keeps its bytes when its `/Decode` turns the inks round, as standalone CMYK JPEGs store them; otherwise it becomes a PNG
  (`newui::decodeInks`).
- The images of the pages asked for are read before the pages, on up to 16 threads (EX-09). The 89 MB, 103-page magazine imports and is
  written again in 7 s.
- The unit square's place gives position and size; turned, skewed or mirrored it is the object's transform. A clip that is a box along
  the picture's sides is the crop; any other clip is dropped with the usual warning. The fill opacity is the image's opacity.
- Pixels stay squares only for `/Interpolate false` with pixels over 2 pt.

**PDF, written:** each picture once, however often it is placed. A JPEG's own bytes, with its colour profile, turned by the matrix where its EXIF
says so; other pictures as pixels, with a soft mask when they are see-through.

**SVG, read:** `<image>` with a data URI (embedded) or a path beside the file (linked; `FormatOptions::folder()`). Nothing is fetched from the web or from
other computers' shares: those are skipped with a warning. A linked file that is missing gives a marked image that keeps its path.
`preserveAspectRatio` fits, crops (`slice`) or stretches; a clip path of one upright `<rect>` is the crop; `image-rendering: pixelated`.

**SVG, written:** option `images`: `embed` (default: data URIs) or `link` (pictures linked in the document stay links, relative to the SVG
where they can; embedded ones are still in the file). TIFF, BMP and QOI become PNG, as browsers do not show them.

**Limits:** an embedded picture placed several times is in the SVG each time. A picture whose file is missing is left out of both, with a
warning.

## Raster export and pictures

Source: `sketchexport.h`, `imagedata.h`.

- **Export:** File > Export As Image and Export All Artboards write `.png`, `.bmp` or `.qoi` at the document's resolution (pixels per inch / 72). BMP gets a white page when the document is transparent. There is no JPEG, WebP, TIFF or GIF export.
- **Place / trace:** `.png`, `.jpg`/`.jpeg`, `.bmp`, `.qoi` can be placed as image objects (stored as the original bytes) or traced to vectors (Trace Image accepts png, jpg, bmp). No WebP, TIFF, GIF, HEIC or RAW.

## Not supported

DXF, PSD, WebP, TIFF, GIF, EMF/WMF, CDR, Sketch/Figma files, and EPS or PostScript import.

## Tests

`tests/test_sketch_model.cpp`: `SketchPdf*` (export), `SketchEps*`, `SketchPdfImport*` (round trips through Curvy's own PDF output, a hand-written PDF with rotation, a form and dashes, and truncated-file robustness). PDF import has only been tested against Curvy's own exports and a small hand-written file, not against a corpus of real-world PDFs or Illustrator files, so real-world behaviour may be worse than the ratings above suggest.
