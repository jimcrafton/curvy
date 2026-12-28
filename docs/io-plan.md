# File formats and document metadata (FF-02, DG-34)

Status: plan, first written 2026-12-08 (`e219191`), **rewritten 2026-12-20** against curvy `v2` at `1a19911`, after the object transform
plan (shapes, groups and layers are subnets with their own transforms), labels (TC-16), the clipboard (ED-03), animation layers (AN-17
to AN-23) and the tidy writer (DG-43). A working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One step
per session. Tracker: FF-02 is the umbrella; each step has its own row (section 8).

## 1. What this plan does

- **The io layer** (unchanged from 2026-12-08, agreed): every format other than `.curvy` goes behind `include/curvy/io/fileformat.h`.
  `Importer` / `Exporter` work on bytes; `FormatRegistry` does files (by extension or first bytes, options checked, cancel, write to a
  temporary file and rename); every call returns an `IoResult` (ok / cancelled, one problem, warnings); options are a described key-value
  map, so one dialog, the CLI and Python offer them without knowing the format. The native `.curvy` file is not a `FileFormat`.
- **SVG first, both ways,** then the editor (Open, Export, Place), Python and the CLI; PDF and EPS after.
- **Document metadata** (DG-34, from `docs/editing-and-shapes-plan.md` section 9) before the first export, so exports carry it.

## 2. What changed since 2026-12-08 (read first)

- **Objects are subnets with transforms** (DG-35 to DG-37). An SVG `<g transform>` becomes a group whose object transform holds it; an
  element's own `transform` goes on its shape object. Nothing has to be baked into points, so an imported file stays editable the way it
  was built. Writers can do the reverse: one `<g>` per layer / group with its transform.
- **Labels** (TC-16): objects have a display label besides their node name. SVG `id` maps to the node name (made an identifier, unique),
  `inkscape:label` (or `<title>` of a group) to the label; on export, node name to `id`, label to `inkscape:label`.
- **What v2 can draw today** (ArtworkPainter): a fill colour with even-odd or non-zero rule, a stroke colour and width, object opacity and
  blend, effects per object, splats. No gradients, patterns, dashes, caps / joins, text or clipping yet. So import maps what v2 can show
  and **warns** for the rest (a gradient becomes its average colour, text is skipped or outlined when the importer can, a clip path is
  dropped); export writes everything v2 draws. As v2 gains gradients or text, the importer's warnings become mappings.
- **The clipboard** (ED-03) copies and pastes items between documents: Place (import into the current document) is now a small step:
  import into a scratch document, then paste its items.
- **Animation:** export writes one frame (the current one by default). Animated SVG (SMIL / CSS) or Lottie are later rows.
- **One document at a time** (decision 1 below): Open of an SVG replaces the current document, asking to save it first, as Open does.
- **Python lives in split files** after the scriptmodule split (row DG-49 or whatever nextId gave it): the formats' Python goes in its own
  file (`scriptformats.cpp`), and the API snapshot test changes in the same commit.
- **The attic:** `attic/v1-io` still holds v1's SVG (2,800 lines in `sketchsvg.cpp`), PDF and EPS code. The format parts carry over; the
  document mapping is rewritten. Each step deletes what it moved.
- **No compatibility work** (owner, 2026-12-15): file version bumps are fine.

## 3. Rules for every step

- `CLAUDE.md`, `src/io/CLAUDE.md`. `io` includes `base` and `document` only (no `services`, newui views or `ui`); the check's `layers` rule
  enforces it.
- No static-only classes, no free-standing state: a reader's state lives in an object made per call.
- Readers and writers are tested from strings, with no files (`tests/test_<format>.cpp`). Round trips (write, read back, compare the
  cooked geometry) for every writer that has a reader.
- An import is one undo step when it goes into an existing document (Place); into a new document it is the document's starting state.
- Threads (decided 2026-12-20, owner): the editor runs every import and export on a worker (`BackgroundTask` through
  `DocumentsController::runTask`: progress in the status line, Esc cancels), as Open and Save of `.curvy` files do. So, for every format,
  SVG, PDF / Illustrator, EPS and any later one:
  - A reader only ever fills a **scratch document** nothing else uses: the editor never shows it, paints it or edits it while the reader
    runs, so the reader needs no lock. It touches only that document, its own per-call state and the bytes: no `RunLoop`, no posting, no
    `Settings`, no globals or mutable statics (a `static const` table is fine), no newui views. It reports through the `TaskProgress`
    it is given and calls `check()` between elements (or pages, or objects), and a cancel or failure leaves the scratch document as it
    found it.
  - The swap into what the user sees happens on the UI thread, after the worker has finished (see IO-2), never on the worker.
  - A writer reads a `const SketchDocument&` that is held still for the whole write: the document locked as Save locks it (its setters
    throw, the panels check `isLocked()`), never a document the UI can change under the writer.
  - Each format's tests include one import run on a `std::thread` into a scratch document (as the editor runs it), and one cancelled
    part way (the scratch document unchanged).
- Every step: build (the check runs), its tests, then the full run, its GUI tests, a tracker note. checkViewOwnership, tracker check, git
  status in curvy and each submodule.

## 4. Document metadata (DG-34, split)

Everything from `docs/editing-and-shapes-plan.md` section 9 stands; the split:

### MD-1 (DG-34) Metadata in the document

**Done 2026-12-20, committed (curvy eb25367, 78617c0):** `document/documentmetadata.h`, `SketchDocument` metadata edits (`sketchmetadata.cpp`), the file's
`meta` fields (`native-format.md`), `Settings::defaultAuthor` (no Settings dialog row yet: MD-2), `doc.meta` (`scriptdocumentmetadata.cpp`),
`tests/test_metadata.cpp`. created / modified are stamped by Save only (`SketchDocument::save`), not by an autosave copy.

- A `DocumentMetadata` in `SketchDocument` (setup, not graph content): title, authors (a list; the first is "the author"), description,
  keywords (a list), copyright, licence, created and modified (ISO dates; created set on the first save, modified on every save), custom
  fields (name, type text / number / date / colour, value), location (latitude, longitude, optional altitude, place name; empty unless
  the author fills it).
- Saved in the `.curvy` file's `meta` block beside the snapshot (the reader accepts a file without it); the tidy writer leaves out empty
  fields. The format version and the build that saved the file are recorded there too and shown read-only.
- Each edit is one undo step (decision 5) and marks the document modified. Python: `doc.meta` (attributes for the fixed fields,
  `doc.meta.custom` a dict, `doc.meta.location`), all undoable.
- A `Settings::defaultAuthor` (empty) fills a new document's author.
- Tests: save and load each field, a file without metadata, undo of each edit, created set once, modified on save, Python.

### MD-2 Metadata in the Document panel

**Built 2026-12-20 (DG-50), committed (curvy c5c34ba, 902993c):**
- Mockup `docs/mockups/documentMetadata.html`, generated `Resources/documentMetadata.newui` (a fragment).
- `ui/panels/metadatatab.h`: `MetadataTab`, a `SubView` in the Document panel's third tab. It puts the form in a ScrollView of its own,
  and the panel asks for the form's height up to its limit.
- Each field is one of MD-1's undoable calls, made on Enter or when the field loses the keyboard. Enter on an unchanged field is no
  step. The tab reads the document again on `onMetadataChanged` (edits, undo, redo), after New / Open (the panel's refresh) and after a
  Save (`DocumentsController::onSaved`, on the UI thread: the save's task flips the modified flag on its worker).
- Authors and keywords are typed separated by commas.
- Custom fields: a row each (name, value edited in place, remove), plus a name / type / value row to add one. A value that is not of the
  type, or a name already taken, is said under the rows and nothing changes. Rows are hidden rather than freed, because a row's remove
  button is still handling its click when the removal reads back.
- Location: one Coordinates field takes them typed or pasted, read by `parseCoordinates` (`base/geocoordinates.h`):
  - decimal pairs;
  - degrees-minutes(-seconds), with N/S/E/W before or after, and typographic primes;
  - map links: Google `!3d!4d` / `@` / `q=` / `query=`, OpenStreetMap `mlat` / `#map=`, Apple `ll=`, Bing `cp=`, `geo:`.

  It shows them back as six decimals; leaving the field as shown keeps the full values. Altitude and place need coordinates first. An
  emptied field or Clear removes the location.
- Created / modified (UTC), and the format version and build, are shown read-only ("not saved yet").
- Room is left beside Authors and under the location for DG-51's Use my name / Locate me (MD-3), not built.
- The Settings dialog's Files page has a Default author row (`Settings::defaultAuthor`; added to `settings.html` and by hand to
  `settings.newui`, which already diverges from its mockup).
- Tests: `test_geocoordinates.cpp`, `test_metadatatab.cpp`, a `test_settingsdialog.cpp` row test. GUI: `tests/gui/test_curvy_metadata.py`.

The plan as written:

- A mockup in `docs/mockups/` first (a Metadata section or tab on the Document panel: the fields, custom fields added / removed, the
  location group with its three ways in, the read-only format version and build), then `.newui` with the html-mockup-to-newui skill.
- Pasting coordinates parses the common forms ("48.8584, 2.2945", degrees-minutes-seconds, a map link that carries them).
- Tests and a GUI test: edit fields, add a custom field, undo.

### MD-3 Use my name, Locate me, from a photo (later; newui work)

- `newui::System::userDisplayName()` and `newui::Location::request()` (a Delegate answer) as section 9 describes, Win32 inside newui only;
  the photo's EXIF GPS. Their buttons appear in MD-2's panel only when MD-3 is done. Not needed for FF-02.

## 5. Steps

### IO-1 (FF-03) The interface and the registry

**Done 2026-12-20, committed (curvy fb52416, c2026d6):** `src/io/fileformat.cpp`, `tests/test_fileformat.cpp` (fake formats). `fileformat.h` unchanged. Choices
made in the code: an int given for a number option is accepted as a double (Python and the CLI give whole numbers); `parseOptionValue`
takes true / false, 1 / 0, yes / no, on / off for a flag, and an empty page list as every page; `parsePageList` with `pageCount` 0 has no
upper limit. `addStandardFormats` adds nothing until IO-4a. v1's `parsePageList` was deleted from `attic/v1-io` (pdfimport).

As the 2026-12-08 plan: `src/io/fileformat.cpp` with `FormatRegistry`, `parseOptionValue`, `parsePageList`; `readerFor` by extension
(case-insensitive) then `recognises()` on the first 1 KB; filters with `;`; `importFile` / `exportFile` with `u8path`, option checking, the
temporary file renamed over the target (the target untouched on failure or cancel); `TaskCancelled` caught. Tests with fake formats
(`tests/test_fileformat.cpp`).

### IO-4a (FF-04) SVG import

**Done 2026-12-20, committed (curvy 4bb18e0, a30b989):** `include/curvy/io/svg/` and `src/io/svg/`: `svgxml` (the XML reader and `<style>` rules),
`svgsyntax` (lengths, colours, transforms, path data, subpaths to curvy primitives), `svgformat` (`SvgFormat`, the importer only; the
exporter comes with IO-4b, and the mapping in a per-call `SvgReader`). `addStandardFormats` adds it. `SketchDocument::installMetadata`
sets all the metadata at once, without an undo step, for a reader. Tests: `tests/test_svg.cpp` (21), and `tests/data/svg/inkscapeLayers.svg`
(made for the test). Choices made in the code:
- The page is in points: a user unit (CSS pixel) is 0.75 pt. When the root transform (units to points, the viewBox and
  preserveAspectRatio) only scales evenly and moves, it is converted into the numbers (follow-up, owner 2026-12-20): geometry points
  and live shape positions go through it, sizes (rect width, height, radius; ellipse rx, ry) and stroke widths are scaled, and every
  object transform M is conjugated, C·M·C⁻¹ (turn, skew and scale unchanged, the move in points). So the top-level layers have an identity
  transform and every number is in points. Only an uneven stretch (preserveAspectRatio="none") keeps the root as the top layers'
  transform, with a warning. The cooked geometry is the same as before the change (`ConvertingUnitsLeavesTheCookedGeometryAsItWas`
  against `tests/data/svg/cooked/`).
- A rect with rx different from ry, and a path, become geometry nodes (polyline when every segment is straight, otherwise cubic, with
  lines and quads raised to cubics); a rect with one radius, circle, ellipse and line become `rect`, `ellipse` and `line`. A transform
  with skew stays on the object (the object transform holds skew), so no element falls back to a path because of it.
- The stroke width is multiplied by the uniform scale of the whole transform to the page (curvy does not scale strokes by object
  transforms). An element's own `display:none` or `visibility:hidden` / `collapse` bypasses its object, layer, group or shape, as the
  Outline's eye hides it (owner, 2026-12-20; objects have no visible setting of their own, the eye is a bypass). The look nodes are left
  alone, and what a hidden group holds is hidden with it, not each on its own.
- Objects are made unwired (`objecttree::makeObject`, `makeShapeObject`) and each merge is wired once at the end: wiring one at a time
  read every input already there, so 30 000 shapes took 11.6 s; now 1.6 s (linear).
- `<use>` of a shape becomes a copy of that shape placed by the use; of a group, `<symbol>` or `<svg>`, a group (a viewport for the
  last two); followed to a depth of 16, a missing target or a loop is a warning. A nested `<svg>` becomes a group with its viewport.
- Names are `identifierOf` the id, else of the label; the label tag is kept where it differs. A `dc:date` that is a date becomes `created`,
  anything else a custom field "date". Elements in another namespace (`sodipodi:namedview`) are skipped silently.
- Warnings also count transforms and path data with an error (read up to it), elements a transform flattens, colours that cannot be
  read, CSS selectors not read (descendant, attribute, pseudo, at-rules) and blend modes curvy lacks.

Real files: `tests/data/svg/README.md` lists each file with its source and licence. The owner added three CC0 files from OpenClipart via
FreeSVG (floralLineArt, colorfulVortex, chinesePaintings), which `RealFilesOpenWithTheirWarningsAndStayOnTheirPage` imports. v1 had no
test SVGs to carry over, and no Illustrator or Figma exports have been added yet. The v1 reading code was deleted from `attic/v1-io/src/io/svg/sketchsvg.cpp` (2117 lines: the XML and CSS reader, the
syntax, the v1 mapping and v1's readers of its own data-* attributes) and `documentFromSvg` from its header; the writer is left for IO-4b.

- `src/io/svg/`: `SvgFormat : FileFormat, Importer, Exporter`. Port the XML reader, path syntax (all commands, arcs to cubics), transforms,
  colours (named, hex, rgb(), hsl(), currentColor), `<style>` rules (type, class, id selectors) and `<use>` from v1; write the mapping new:
  - `<svg>`'s width / height / viewBox set the page (units: px at 96 per inch, mm, cm, in, pt, pc); the viewBox becomes a root transform.
  - Inkscape layers (`<g inkscape:groupmode="layer">`) become layers; other `<g>` become groups (inside the current layer; top-level
    non-layer content goes into a layer "Layer 1"); each `transform` goes on the object it is on (layer, group or shape object).
  - `path`, `rect` (rx / ry as the live rect's corner radius), `circle`, `ellipse`, `line`, `polyline`, `polygon`: **live shapes where
    there is a matching generator** (rect, ellipse, line; circle as an ellipse) when the element has no skew that the generator can't
    hold, else paths (decision 2). Each element is a shape object, named from `id`, labelled from `inkscape:label`.
  - fill and stroke colour, `fill-rule`, `stroke-width`, `opacity` / `fill-opacity` / `stroke-opacity` (on the object or the look),
    `mix-blend-mode` where v2 has the blend, `display:none` / `visibility` as hidden.
  - Warnings, not failures, for what v2 cannot show yet: gradients and patterns (average colour), dashes, caps and joins, markers, text
    (skipped, counted), clip paths and masks (dropped), filters, images (later: placed pictures), unknown elements. One warning line per
    kind with a count.
  - `<title>`, `<desc>`, `<metadata>` (RDF / Dublin Core: title, creator, description, subject, rights, date) fill the document's
    metadata (MD-1).
- The importer fills a new document; progress per element; cancel between elements.
- Tests from strings: each element and attribute, units and viewBox, nested transforms (the cooked geometry lands where the SVG says:
  compare against points computed by hand), styles and `<use>`, Inkscape layers, warnings counted, UTF-8 names. v1's test SVGs where
  they still apply. A few real files (Inkscape, Illustrator, Figma exports) in `tests/data/svg/` (small, made for the test or clearly free
  to use; no art of unknown licence).

### IO-4b (FF-05) SVG export

**Done 2026-12-20, committed (curvy a0cfb5a, ed49c3c):** what was built, and the choices made in the code:
- The shared way to the page at a frame is `document/pagecopy.h`. `rendererOf` and `pageGeometryOf` hold the rule for what the page
  draws; `SketchDocument::rendererNode()` and `artwork()` (so the canvas) now call them. `copyGraphOf` copies a document's graph from a
  snapshot (`jitnodes::snapshotNetwork` + `restoreSnapshot`): node clones, no text parsed, so no asset definition is registered and any
  thread may make it while the document is held still. RenderJob now copies its graph this way instead of `graphToText` + `loadNetwork`.
  `PageCopy` holds such a copy; `cookAt(frame)` gives a `CookedPage` (geometry, `effectsOf`, page size) and leaves the copy's nodes at
  that frame for a writer to read. The document's playhead never moves.
- `SketchDocument::runLocked(work)` runs `work` with the document locked the way a save locks it: how an export reads a document held
  still on a worker (the tests write on a `std::thread` inside it).
- The writer is `src/io/svg/svgwriter.cpp`: `SvgFormat` is now an `Exporter` too, with a per-call `SvgWriter`. Each shape of the cooked
  geometry is one `<path>`. Its key's uids give the objects around it. Layers and groups become `<g>` with `id` (the node name, made
  unique), `inkscape:label`, `inkscape:groupmode="layer"` for layers, their object transform, and their `opacity` / `mix-blend-mode`.
  A `<path>` carries the shape object's name as `id`, its label when that differs, its own transform, and the cooked points mapped back
  through the inverse of every transform around it. Stroke widths are divided by the scale of those transforms. Under a stretch that
  scale is the average, with a warning. Flat: page points, no `<g>` and no transforms; the opacity and blend of layers and groups go on
  each shape, with a warning.
- Hidden (bypassed) objects draw nothing, so they are not in the cooked geometry; a shape under a bypassed object is skipped as well.
- Opacity and blend are SVG attributes, so the only thing drawn into a picture is the splats. `effects: image` draws them, as the painter
  does, into one PNG `<image>` over the page (2 px per point, at most 4096 px a side). `omit` leaves them out. Either way there is a
  warning. The option keeps the plan's name `effects`; its label is "Splats".
- Metadata: `<title>`, `<desc>` and an Inkscape-style `rdf:RDF / cc:Work` block (dc:title, description, creator agents, subject bag,
  rights, cc:license as a resource when it is a link, dc:date = created). With `includeLocation` it adds `dc:coverage` (the place name)
  and a W3C `geo:Point` (lat, long, alt). The importer now reads both back. Custom fields are not written: Dublin Core has no place for them.
- width / height are in the page's unit, using CSS units (`px` is 0.75 pt; meters write as `mm`, feet as `in`). viewBox is the page (since
  EX-20 the active artboard's rectangle, so it may start away from 0, 0; since EX-23 with its bleed, or a file per artboard) in points, so a user unit is a point. Coordinates have `precision` decimals (0 to 8, default 3). A matrix's linear part keeps at least 6.
- `frame` is an int, -1 for the current frame (an option's default cannot depend on the document).
- From the attic: `num`, `escape` and `pathData` became `svg::formatNumber`, `escapeXml` and `pathText` in `svgsyntax`, and were
  deleted there. The CSS blend names moved to `svg::cssBlendModes()`, shared with the reader. The rest of the v1 writer (gradients,
  text, symbols, the `data-*` attributes decision 4 dropped) stays in the attic.
- Tests: `tests/test_svgexport.cpp` (12). Round trips (export on a worker inside `runLocked`, import, compare each cooked shape's points,
  colours, stroke width and fill rule) cover `inkscapeLayers.svg`, the three real files, and a curvy document. That document has a layer
  with a moved, turned, half-opacity Multiply group of a live rect (stretched, stroked) and ellipse, and a layer whose star moves on an
  animation layer; it is exported at frames 0 and 24. The other tests cover structure kept, flat, metadata on and off, location off by
  default, a hidden layer left out, splats as an image or omitted, a cancelled write, and the registry writing a file. Export times:
  floral 45 ms, vortex 2.6 s (30171 shapes, 11.5 MB), chinese 45 ms.

The plan as written:

- Writes **the document as drawn at a frame** (option `frame`, default the current one): the same cooked data the canvas paints
  (`ArtworkPainter`'s geometry and `effectsOf`), so the export matches the screen. Find or add one shared way to get "the page's cooked
  geometry and effects at frame f" (RenderJob, the canvas and the writers end up using it).
- Structure (option `structure`: `layers` default, or `flat`): a `<g>` per layer and group, with `id` from the node name,
  `inkscape:label` and `inkscape:groupmode="layer"` for layers, its object transform as `transform` (so the file reopens with the same
  structure); shapes as `<path>` with their own transform; or `flat`: every shape as one `<path>` in page coordinates.
- Looks: `fill` / `stroke` / `stroke-width` / `fill-rule`, opacity and blend on the group (`opacity`, `mix-blend-mode`), hidden objects
  left out. Effects and splats: drawn into a PNG `<image>` per object that has them (as v1 did), with a warning, or left out with option
  `effects` (`image` default / `omit`).
- Metadata: `<title>`, `<desc>` and `<metadata>` (RDF / Dublin Core) from MD-1, unless option `metadata` is off; location only with
  option `includeLocation` (default off).
- Numbers with option `precision` (decimals, default 3); `viewBox` and width / height from the page in its unit.
- Tests: the round trip (export, import, compare cooked geometry per shape within the precision), structure kept (layers, groups,
  transforms, names, labels), flat mode, metadata on and off, location off by default, a hidden object left out, effects as image.

### IO-2 (FF-06) The registry in the editor

**Done 2026-12-20, committed (curvy 67da80b, 9d044fc):** what was built, and the choices made in the code:
- `WorkspaceController` keeps the `FormatRegistry` (filled by `addStandardFormats` in its constructor) and hands it on as
  `WorkspaceContext::formats`.
- `SketchDocument::adoptImport(scratch, name)`: the shown document takes a scratch document's graph (a snapshot restored, so no text
  is parsed), page, units, palettes and metadata, as a replace. It is untitled and modified, with no undo history, and it is refused while
  locked. The scratch document is left as it was.
- `DocumentsController`:
  - Open's dialog lists "Drawings" (`*.curvy` and every readable format), then each format, then All files. A file that is not
    `.curvy` and that a format reads (by extension, else its first 1 KB) goes to `importFile`.
  - `importFile` asks to save the open document first, then makes a scratch `SketchDocument` with `createOwned`. On the worker it runs
    `formats.importFile` into the scratch document (`runTask`: progress, Esc cancels). Back on the UI thread the shown document
    calls `adoptImport` with the file's stem as its name, then `showDocument()`. The scratch document is freed either way.
  - The warnings go to the message log (warning, "file"). The hint says "Opened x.svg" or "Opened x.svg with N warnings: see the log".
    A cancel says "Open cancelled"; a failure goes to the log and the hint. Imported files are not added to the recent documents
    (that list is for `.curvy` files and their pictures).
  - `exportDialog` shows the save dialog with the writable formats (the extension picks the format), then
    `exportoptionsdialog::run`, then `exportFile`. `exportFile` runs `formats.exportFile` inside `SketchDocument::runLocked` on the
    worker. The options are remembered per format for the session (not in Settings).
- The options dialog (`ui/dialogs/exportoptionsdialog.h`, session in `exportoptionsdialogsession.h`; mockup
  `docs/mockups/exportOptions.html`, `Resources/exportOptions.newui`) builds a row per `FormatOption`. A bool is a checkbox, a choice
  a drop-down, and a number, text or page list a text field. Each control is named `option_<key>`. A field that does not read keeps the
  dialog open and says why next to the file name. The dialog grows when a format has more rows than fit. `optionValueText` /
  `parseOptionValue` (`fileformat.h`) hold the text form of a value, for the CLI too.
- Commands:
  - `file.import` replaces the dimmed `file.importPdf` on the New ring (I).
  - `file.export` is in the palette.
  - `file.importSvg` / `file.exportSvg` are new SVG slots (S) on the Import and Export rings, so the Document ring's sub-rings have a
    live slot each (EX-06). `file.importPdf`, `file.exportPdf` and `file.exportEps` stay dimmed until their formats come.
  - Export image stays the render's.
- Tests:
  - `tests/test_svg.cpp`: adoptImport, after an import on a `std::thread`, and refused while locked.
  - `tests/test_exportoptions.cpp`: the dialog's rows, values, a bad number, cancel; option text.
  - GUI: `tests/gui/test_curvy_formats.py`: open an SVG, the warning hint, Esc part way through `colorfulVortex.svg`, an export with
    options, the options remembered, the dialog's rows, cancel, a bad number.

**Polish, built 2026-12-20 (with MD-2), committed (c5c34ba):** a `FormatOption` may carry `choiceLabels` (what the dialog shows for each choice, in order;
`choiceLabel`). The SVG options show "Keep layers and groups" / "Flatten" and "Draw splats as a picture" / "Leave splats out", while the
values stay `layers` / `flat` and `image` / `omit` for the CLI and Python. The dialog's Frame row shows the current frame number:
`DocumentsController::exportDialog` fills it from the document when the remembered value is -1. When the frame is left at the current one,
-1 is remembered, so the next export follows the document. The CLI and Python keep -1 = current.

The plan as written:

As the 2026-12-08 plan, with one document at a time: Open lists `*.curvy` and the readable formats; an SVG opens (asking to save the
current one first, as Open does) into a new untitled, modified document on a background task (progress, Esc cancels); warnings to the
message log with one hint line ("Opened with 3 warnings: see the log"). File > Export: the format, then its options dialog (one dialog
for every format, built from `FormatOption`s), then the export on a task. The `file.*` placeholders that apply become real (Export image
stays the render's); the Document ring's Export / Import slots light up (EX-06). GUI tests: open an SVG, export one, the options dialog.

Threads (section 3; decided 2026-12-20). The same for every format, so PDF and the later readers and writers plug in with no editor work:
- **Import.** `DocumentsController` makes a scratch `SketchDocument` with `createOwned` on the UI thread (as
  `RecentDocumentsController` does for thumbnails), then `runTask("Opening drawing.svg", ...)`. On the worker,
  `FormatRegistry::importFile(path, scratch, options, task progress)` fills it. Back on the UI thread, in `runTask`'s finish:
  - ok: the shown document takes the scratch document's content in one step, a **new `SketchDocument::adoptImport(SketchDocument& scratch)`**
    (document layer). It takes the graph, the page and the metadata, counts as a replace like New and load do (`replaceCount`,
    `graphReplaced`, the undo stack empty, untitled, modified), and is refused while the shown document is locked. Then
    `showDocument()`, and the warnings go to the message log with the hint line.
  - cancelled or failed: the scratch document is thrown away (`free()`), and the shown document was never touched. The problem goes to
    the status line.
  - `SvgReader` already does all its work through the document's own calls, so it runs unchanged on a scratch document. Today it calls
    `setPageSize` and `installMetadata`, which throw on a locked document; that is fine, because a scratch document is never locked.
- **Export.** `runTask("Exporting drawing.svg", ...)` with the shown document locked for the whole write. `LockGuard` is private to
  `SketchDocument`, so add a public way to run a write locked, the way `save` does: an `exportTo(registry, path, options, progress)` on
  the document, or the guard made public. While the task runs, `DocumentsController`'s busy state refuses commands, as it does for Save.
- **Place (IO-9)** uses the same import into a scratch document; only the UI-thread step differs (a paste instead of `adoptImport`).
- **Python and the CLI (IO-3)** run on the main thread with no `runTask`, but still import into a scratch document and adopt it, so
  there is one way in for every caller.
- Tests (`tests/test_svg.cpp`, then each format's file): an import on a `std::thread` into a scratch document, a cancel part way, and
  `adoptImport` (replace count, undo empty, page and metadata carried, refused while locked). GUI tests: open a large SVG and press Esc
  part way, and open one while the canvas is showing another document.

### IO-9 (FF-07) Place

**Built 2026-12-21.** What was built, and the choices made in the code:
- `file.place` ("Place a drawing (SVG, ...) in this document"): the Import ring's Place slot (L) and the palette; only while a document is
  open. `DocumentsController::placeFile(path, at)`: the worker imports into a scratch document and makes `copyItems` text of its layers;
  the UI thread pastes that with `SketchDocument::pasteItems`, which takes the undo step's name now ("Place drawing.svg").
- An SVG's items are always layers, so they go on top of the document's layers, whatever the active layer is, and are selected.
- The middle of what the file draws goes to the pointer when that is over the **page** as the command starts (before the file dialog moves
  it), else to the middle of the view. Paste takes the pointer anywhere on the canvas; the Document ring opens only off the page, so from
  the ring that rule would always place off the page.
- Warnings are reported as for Open. When the file has metadata, an info line in the log says it was not added.
- Tests: `test_svg.cpp` (the paste: order, names, labels, box, undo), `test_documentscontroller.cpp` (the command's outcome, refusals), GUI
  `test_curvy_formats.py` (the ring slot through the file dialog, Esc part way; 9 of 9 OK 2026-12-21).
- Found by the real-files test and fixed: `pasteItems` of a layer failed in a document that had no layer yet (no root merge).
- Known limit: the paste runs on the UI thread. It takes under 0.1 s for 900 shapes and about 4 s for the 30171 of `colorfulVortex.svg`.

The plan as written:

- `file.place` (and the Import ring slot): import into a scratch document, then paste its items into the current one (ED-03's paste,
  carrying names, labels, paths and layers) at the pointer or the view centre, as one undo step "Place drawing.svg"; the placed items
  selected. Its metadata is not merged (a note in the log).
- Tests: placing an SVG into a document with layers, undo, names kept unique.

### IO-3 (FF-08) Python and the CLI

**Built 2026-12-21.** What was built, and the choices made in the code:
- `io/drawingimport.h`: `readDrawing` (import into a scratch document and copy its layers, any thread), `placeDrawing` (paste them, one
  undo step) and `importInto` (scratch document, then `adoptImport`). The editor's Place, the scripts and the CLI share them.
  `FormatRegistry::reads(path)` says whether a file is another format's; Open and the CLI ask it.
- Python (`src/scripting/scriptformats.cpp`): `curvy.formats()`, `doc.import_file(path, format='', discard_changes=False, **options)`,
  `doc.place(path, x=None, y=None, format='', **options)` and `doc.export_file(path, format='', **options)`. The import is a `Document`
  method, not `curvy.import_file` as planned: it replaces that document, as `doc.open` does, and needs the script's undo transaction.
  Details in `docs/py-curvy-module.md`.
- CLI: `curvyCli <document> --export <path> [--format id] [--option key=value ...]`; `--open <document>` is another way to give the document,
  and it may be an SVG, for rendering too. `--help` lists the formats and options. Details in `docs/curvy-cli.md`.
- Tests: `ScriptFormats.*` (`test_scriptmodule.cpp`), `test_curvycli.cpp`, the API snapshot, GUI `test_curvy_pyfiles.py`.

The plan as written:

As the 2026-12-08 plan, in `scriptformats.cpp`: `curvy.formats()`, `curvy.import_file(path, format=None, **options)` (opens, one document
at a time), `doc.place(path, **options)`, `doc.export_file(path, format=None, **options)`; CLI `--open <file> --export <path> [--format id]
[--option key=value ...]`, `--help` lists formats and options from the registry. The API snapshot test updated in the same commit.

### Later rows (planned when reached)

- **FF-09** PDF / Illustrator read (IO-5): **built 2026-12-21** (`src/io/pdf/`, `tests/test_pdf.cpp`; what it reads is in
  `docs/file-formats.md`).
  - Several pages: decision 7 in section 7 (the page dialog, an artboard and a layer per page, side by side). `FormatRegistry::hasPages` / `pageCount`
    (`Importer::pageCount`) count the pages on the worker; `DocumentsController::choosePages` then asks through `askPages`
    (`ui/dialogs/pdfpagesdialog.h`), for Open, Import and Place alike. The file is parsed twice, once to count and once to read.
  - It follows the thread rules in section 3; the font and object caches live in the per-call reader.
  - Since TX-16 (2026-12-27) text is live where its font is installed, with an option `text=outlines`, and since TX-19 a paragraph is one text, with an option `paragraphs=off` (`docs/file-formats.md`). As built then:
    no `textAsOutlines` option, as v2 had no text objects. Text in embedded fonts is always outlines, other text is
    left out with a warning.
  - LZW is new (v1 could not read it). The vendored zlib is built with `Z_SOLO`, so a `z_stream` must be given `zalloc` and `zfree`.
  - Python gives `pages=[...]` and asks nothing; the CLI reads every page.
  - `io/pathgeometry.h` (paths to `Geometry`) is shared with SVG. `file.importPdf` is wired.
- **FF-10** PDF write (IO-6): **built 2026-12-21** (`src/io/pdf/pdfwriter.cpp`, `tests/test_pdfexport.cpp`; what it writes is in
  `docs/file-formats.md`). `file.exportPdf` is wired.
  - `PdfFormat` reads `.pdf` and `.ai` but writes `.pdf` only: `FormatInfo::writeExtensions`, used by `writerFor` and the export filters.
  - Colours are RGB, as v2 keeps no others; v1's gradients, patterns, dashes and clips have nothing to write yet.
  - A page per artboard since EX-23 (`docs/artboards-plan.md`). v1's `pdfexport` is deleted from the attic.
- **FF-11** EPS write (IO-7): writers read the locked document (section 3) through IO-2's export path. An EPS
  *reader* is not planned; if one is added, the same rules apply. **FF-12** retire `attic/v1-io` (IO-8).
- SVG on the clipboard (ED-03's second format, for pasting into other programs), animated SVG / Lottie, the PNG / EXR writers as
  `Exporter`s, mappings that replace warnings as v2 gains gradients, dashes, caps and joins, text and clipping.

## 6. Order

MD-1 (DG-34), IO-1, IO-4a (SVG import), IO-4b (SVG export), IO-2 (editor), MD-2 (metadata panel), IO-9 (Place), IO-3 (Python, CLI); then
PDF / EPS. IO-4a comes before the editor so there is something to open; MD-1 before IO-4b so the export has metadata to write.

## 7. Decisions for the owner

**Decided 2026-12-20 (owner): all as recommended** (1, 2, 3 yes; 4 no curvy-only data in SVG; 5 undoable, one step per field; 6 as listed).

1. **One document at a time** (also decision 5 of `docs/editing-and-shapes-plan.md`): Open and import replace the current document
   (asking to save), Place adds to it. Recommended: yes, for now.
2. **Basic SVG shapes import as live shapes** (a `<rect>` becomes a live rectangle, editable by its width and corner radius) where a
   generator matches, else paths. Recommended: yes.
3. **Transforms stay on the objects** (`<g transform>` on the group, not baked into points). Recommended: yes.
4. **No curvy-only data in SVG** (v1 wrote `data-*` attributes to round-trip what SVG can't say). `.curvy` is the native format and SVG is
   for exchange; only `id`, `inkscape:label`, layers and metadata are written. Recommended: none.
5. **Metadata edits are undoable** (one step per field). Setup changes like units are not undoable today. Recommended: yes.
6. **Export defaults:** the current frame, structure `layers`, effects as images, metadata on, location off. Recommended: as listed.
7. **Multi-page PDFs (FF-09): as v1 (EX-16).** Decided 2026-12-21 (owner), in place of the stacked, hidden layers first built. The page
   dialog is ported (all pages / the first N / a list). Each chosen page becomes a layer "Page N", N its number in the file, and they are
   placed side by side with a 40 pt gap, as v1's artboards were. Since EX-23
   (2026-12-22) each page is also an artboard "Page N" of its size, the first one active; the artwork stays in the layers. The warning about
   pages outside the document's page is gone.

## 8. Tracker

Run `nextId FF` (FF-03 on 2026-12-20) and `nextId DG` first; no `""` arguments.

```
python tools/projectTracker.py set DG-34 --appendNotes "2026-12-20: planned in docs/io-plan.md (MD-1 here; MD-2 panel and MD-3 Locate me / Use my name as new rows)."
python tools/projectTracker.py add --id DG-50 --area "Document & graph" --item "Metadata in the Document panel: mockup, fields, custom fields, location typed or pasted (docs/io-plan.md MD-2)" --status "Not Started" --notes "2026-12-20: planned."
python tools/projectTracker.py add --id DG-51 --area "Document & graph" --item "Metadata helpers: Use my name, Locate me, a photo's GPS (newui userDisplayName and Location; docs/io-plan.md MD-3)" --status "Not Started" --notes "2026-12-20: planned, later."
python tools/projectTracker.py set FF-02 --appendNotes "2026-12-20: plan rewritten (docs/io-plan.md): steps FF-03 to FF-08 now, FF-09 to FF-12 later."
python tools/projectTracker.py add --id FF-03 --area "Export & files" --item "io layer: FileFormat interface and FormatRegistry (docs/io-plan.md IO-1)" --status "Not Started" --notes "2026-12-20: planned."
python tools/projectTracker.py add --id FF-04 --area "Export & files" --item "SVG import: layers, groups and shape objects with their transforms, live shapes, looks, metadata, warnings for the rest (IO-4a)" --status "Not Started" --notes "2026-12-20: planned."
python tools/projectTracker.py add --id FF-05 --area "Export & files" --item "SVG export: the page as drawn at a frame, layers and groups kept, metadata, options (IO-4b)" --status "Not Started" --notes "2026-12-20: planned."
python tools/projectTracker.py add --id FF-06 --area "Export & files" --item "Formats in the editor: Open, Export with the options dialog, Document ring slots (IO-2)" --status "Not Started" --notes "2026-12-20: planned."
python tools/projectTracker.py add --id FF-07 --area "Export & files" --item "Place a file into the current document (import, then paste its items) (IO-9)" --status "Not Started" --notes "2026-12-20: planned."
python tools/projectTracker.py add --id FF-08 --area "Export & files" --item "Formats from Python and the CLI (IO-3)" --status "Not Started" --notes "2026-12-20: planned."
```

DG-50 and DG-51 assume DG-49 is the scriptmodule split; use what `nextId DG` gives.
