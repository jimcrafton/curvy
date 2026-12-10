# File formats: an io layer, and SVG, PDF and EPS ported onto it (FF-02)

Status: plan, 2026-12-08, against curvy `v2` at `e219191`. A working brief for Claude. **The owner makes all commits: Claude never
commits or pushes.** One step per session.

## Why

The v1 io code (`attic/v1-io`: SVG read and write, PDF / Illustrator read, PDF write, EPS write; about 7,600 lines) is free functions,
and each format made its own rules: progress is a parameter for SVG, an option field for PDF import and missing from the writers;
failure is a `bool`, an empty string or a `problem` out-parameter; some write a path, some return the file. Nothing can list the formats,
so every dialog, the CLI and Python would each write the list out again.

The formats go behind one interface instead, `include/curvy/io/fileformat.h` (agreed 2026-12-08):

- `Importer` and `Exporter`, tied to a description by `FileFormat`; a format provides one or both.
- Formats work on bytes. `FormatRegistry` does the files: it picks the format by extension or first bytes, checks the options, turns
  `TaskCancelled` into a cancelled result, and writes exports to a temporary file renamed over the target.
- Every call returns an `IoResult`: ok or cancelled, one problem the user can act on, and warnings for what was skipped.
- Options are a key-value map each format describes (`FormatOption`), so the options dialog, the CLI and Python offer them without
  knowing the format.
- An import always fills a new, empty document. Placing a file into the current document is a later UI command that copies across.
- The native `.curvy` file stays with newui's `Document` (`readFromFile` / `writeToFile`); it is not a `FileFormat`.
- The registry is a plain object, not a singleton: `WorkspaceController` keeps one and hands it on; the CLI makes its own.

## What porting means here

The v1 code can't be built as it is: it needs five headers v2 doesn't have (`imagedata`, `gzip`, `textoutline`, `sketchexport`,
`graphbrush`) and 38 `SketchDocument` members v2 doesn't have (`artboards`, `objects`, `clearObjects`, `setSwatches`, `undoStack` ...).
v2 is one page and a node graph (`addLayer`, `addGroup`, `addPath(..., PathLook)`), not artboards of flat objects.

So each format splits in two:

- **The format itself**: SVG's XML and path syntax, PDF's lexer, object streams, filters, content streams, font programs
  (`fontprogram.cpp`) and decryption (`pdfcrypt.cpp`), EPS's PostScript. This carries over from `attic/` with little change.
- **The mapping to the document**: rewritten for v2. Readers build layers, groups and paths with the `SketchDocument` API. Writers read
  what is drawn: the page's cooked `jitnodes::Geometry` with its `fill.*` / `stroke.*` attributes and the effect map, the same data
  `ArtworkPainter` paints. Writing what is drawn is what makes an export match the screen, effects and all.

## Rules for every step

- Follow `CLAUDE.md`; the io layer's own rules are in `src/io/CLAUDE.md`.
- `io` includes `base` and `document` only: no `services`, no newui views, no `ui`. The check's `layers` rule enforces it.
- A format has no static-only class and no free-standing state; what it needs while reading lives in an object made per call.
- Port the format code from `attic/` file by file, and delete what has moved, so `attic/v1-io` shrinks with each step.
- Every step adds unit tests (`tests/test_<format>.cpp`); readers and writers are tested from strings, with no files.
- Done when: the build passes (the check runs in it), the affected tests and then the full run pass, the step's GUI scripts pass (ask
  first, one file at a time, read each `OK` / `FAILED` line), and FF-02 has a note for the step.

---

Already in place (2026-12-08): `include/curvy/io/fileformat.h` (declared, not yet implemented), `src/io/CLAUDE.md`, the `io` layer in
`CLAUDE.md` and in `checkViewOwnership.py`'s `LAYERS`.

### IO-1: the interface and the registry

- `include/curvy/io/fileformat.h` as agreed; `src/io/fileformat.cpp` with `FormatRegistry`, `parseOptionValue` and `parsePageList`
  (the last from v1's `pdfimport.cpp`). `addStandardFormats` adds nothing yet. Add the sources to `curvy_core` in CMake.
- `readerFor`: the extension (case-insensitive) first, then `recognises()` on the first 1 KB. Filters use `;` between patterns
  (`*.pdf;*.ai`); Open's first filter is "All readable files".
- `importFile` / `exportFile`: files opened with `std::filesystem::u8path`; options checked against the format's `FormatOption`s before
  it runs (an unknown key, a value of the wrong type, a string outside `choices` are a problem, not a crash); `TaskCancelled` caught.
  `exportFile` writes `<name>.<random>.tmp` next to the target and renames it over; on failure or cancel it removes the temporary file
  and the target is untouched.
- Tests (`tests/test_fileformat.cpp`, with fake formats): selection by extension, by case, by first bytes; filters; every option
  problem; a cancel; an export failing midway leaves the old file as it was and no temporary file behind; `parsePageList` cases from v1.

### IO-2: the registry in the editor

- `WorkspaceController` keeps a `FormatRegistry` (a member, filled by `addStandardFormats`) and puts a pointer in `WorkspaceContext`.
- Open (`DocumentsController::openFile`): the filters are `*.curvy` and `openFilters()`. A `.curvy` file opens as now. Any other
  readable file: a new `SketchDocument`, `importFile` on a task through `context_.tasks` (as FF-01 does for `.curvy`: progress in the
  hint bar, Esc cancels), and on success it becomes the document, untitled and modified, so Save asks for a `.curvy` path. Warnings go
  to the message log; a problem is reported as open failures are now.
- File > Export (`file.export`): `exportFilters()`, then the format's options in a dialog, then `exportFile` on a task.
- The options dialog is one dialog for every format, built from `FormatOption`s: a bool is a checkbox, an int or double a number field,
  a string with `choices` a dropdown, a page list a text field read with `parsePageList`. A stack `Dialog` with a `Session`, like
  `NewDocumentDialog`. No dialog when a format has no options.
- GUI scripts: `test_curvy_native_file.py`, `test_curvy_unsaved.py`; add `test_curvy_import.py` once IO-4 gives it a format to open.

### IO-3: Python and the CLI

- Scripting: a host in `scriptmodule.h` (`ScriptFormatsHost { FormatRegistry* formats; ... }`) registered by the controller that owns
  the registry and cleared when it goes. `curvy.formats()` lists id, name, extensions, can-read, can-write and the options;
  `curvy.importFile(path, format=None, **options)` opens into a new document as Open does; `curvy.exportFile(path, format=None,
  **options)`. Keyword arguments become `OptionValue`s by Python type (bool, int, float, str, list of int). Tests in
  `tests/test_scriptmodule.cpp`, as `CLAUDE.md` asks.
- CLI: `curvy --open <file> --export <path> [--format <id>] [--option key=value ...]` (`parseOptionValue` for the values); `--help`
  lists the formats and their options from the registry.
- GUI script: `test_curvy_pyfiles.py`.

### IO-4: SVG (read and write)

- `src/io/svg/`: `SvgFormat : public FileFormat, public Importer, public Exporter`. No options to start with.
- Read: the XML reader, path syntax, transforms, colours, gradients and `<style>` rules carry over. Build layers from `<g>` and paths
  with `addPath` and a `PathLook`. v1's `data-*` attributes said what plain SVG can't (object type, frame angle, CMYK colours): keep
  the ones v2 still has a meaning for, and note the dropped ones in FF-02.
- Write: one `<path>` per cooked shape from the page geometry, gradients as `<linearGradient>` / `<radialGradient>`, effects as v1 did.
- First find or add the way to get the page's cooked geometry and effects at a frame (what the render node paints). The PDF and EPS
  writers use the same, and `RenderJob` should end up sharing it.
- Tests: reading v1's SVG cases; writing then reading back gives the same shapes; non-ASCII names survive (UTF-8 throughout).

### IO-5: PDF and Illustrator (read)

- `src/io/pdf/`: the lexer, objects, filters, content streams, `fontprogram`, `pdfcrypt` carry over; the mapping to the document is new.
- Options: `textAsOutlines` (bool, true), `pages` (page list, empty: every page).
- v2 has one page and no artboards. **Decide at the start of this step** how several PDF pages come in: v1 made one artboard per page.
  The likely choice is one top-level layer per page ("Page 3"), side by side, with the document page the size of the first; until v2
  has artboards. Ask the owner.
- `recognises()`: `%PDF-` within the first 1 KB. Extensions `.pdf`, `.ai`.
- Tests: v1's cases (filters, encryption with an empty password, object streams, a damaged cross-reference table, text as outlines and
  as text, the page list).

### IO-6: PDF (write)

- One page, the document's page, in points. Paths, colours in the document's colour model, gradients as shading patterns, opacity and
  blend modes as transparency groups, text as outlines, effects drawn into images as v1 did.
- Tests: the output parses with the IO-5 reader and gives the same shapes back.

### IO-7: EPS (write)

- The page, PostScript level 2, as v1: no transparency, so opacity mixes with the page colour and effects become images.
- Tests: the header (`%!PS-Adobe-3.0 EPSF-3.0`, `%%BoundingBox` = the page in points) and the drawing operators per shape kind.

### IO-8: retire the attic

- `attic/v1-io` is empty by now: delete it, and the `CLAUDE.md` and `src/io/CLAUDE.md` lines about it.

### Later

- The PNG / EXR frame writers `RenderJob` has become `Exporter`s, with the frame range as options, so Export and the CLI offer them too.
- Place (import into the current document): a UI command that imports into a new document and copies its layers across.

## Order

| # | Step | Size | Depends on |
|---|------|------|------------|
| IO-1 | interface and registry | small | |
| IO-2 | the registry in the editor | medium | IO-1 |
| IO-3 | Python and the CLI | medium | IO-1 |
| IO-4 | SVG | large | IO-1 |
| IO-5 | PDF read | large; one decision | IO-1 |
| IO-6 | PDF write | medium | IO-4's cooked page |
| IO-7 | EPS write | medium | IO-4's cooked page |
| IO-8 | retire the attic | small | IO-4 to IO-7 |

IO-2 and IO-3 can come before or after the first format; with no formats they only show `.curvy`. Doing IO-4 right after IO-1 gives
them something to test with.
