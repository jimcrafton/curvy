# Input assets (pen and mouse input processing)

User documentation and a map of the code. The design and the decisions are in `docs/input-generator-plan.md`; this file says what exists.

## What it is

An **input asset** is a jitnodes asset of category `Input` whose first input receives a stroke (a polyline with the attributes below) and whose
output is the stroke a shape is made from. A tool can name one: **Freehand, Paintbrush and Scatter Brush have an "Input asset" option** (None, then
the installed ones). With one chosen, a drag is recorded with time, pressure and tilt, processed while the pen moves (the processed stroke is shown
live), and added at pen up as `geometry -> <asset instance> -> nib or scatter -> fill`, one undo step. The `geometry` node keeps the raw samples.

## Attributes of a recorded stroke

`t` (seconds from the start), `s` (arc length), `dt`, `pressure` (1 for a mouse), `w` (width profile, starts as the pressure, never below 0.05),
`tiltX`, `tiltY`, `twist`, `vx`, `vy`, `speed`, `ax`, `ay`, `accel`, `heading`; detail values `strokeLength`, `strokeDuration`, `pen`, `eraser`.
`curvy.input.attributes()` lists them.

## Shipped assets (`Resources/inputassets/`)

`inputPressureCurve` (pressure through an editable ramp into `w`; light pressure draws a hairline), `inputSpeedToWidth` (faster is thinner; it re-smooths the speed with a `pathMotion` node first), `inputCleanStroke` (drops tilt, twist
and acceleration columns and redundant points), `inputWobbleWidth` (width waves along the arc length). They are copied into the user's library
folder `<folder of the settings file>/library/assets` the first time (a file that is already there is never overwritten) and installed at startup.

## The library graph

Command palette: **Show the input asset library graph** (`library.show`) swaps the graph view to the library's own graph (never part of a document,
kept in `library/library.curvy`); **Back to the document graph** (`library.back`, Alt+Left in the graph, or the "Back to document" button) returns. While the library graph is shown a
coloured "MY LIBRARY" banner (`libraryBanner` in `Resources/graphView.newui`, from the mockup `docs/mockups/inputLibraryGraph.html`) sits above the graph toolbar. In it, `library.newAsset` adds a subnet whose first node is
`subnetInput` "stroke", `library.publish` writes the subnet as `<name>.asset.json` into the library folder and registers it (the subnet gets the tag
`inputAsset:<type>`), `library.revert` puts the registered contents back into the subnet, `library.duplicate` copies it. Edit the contents the usual
way (enter the subnet, wire nodes). Publishing again bumps the asset's version; instances in documents then show as outdated until updated.

These operations have no input-asset special handling: `UserAssetLibrary::publish/revert/duplicate` work on any asset subnet (publish keeps a registered
asset's category, a new one gets `Input`; there is no "needs an input" check). The only difference between assets is where their nodes end up: instances
in the document, the editable source subnet in the library graph. The Assets panel's "..." menu (with an asset selected) has **Open in library graph** (shows the library graph with the asset's subnet selected, and so the test-stroke strip),
**Publish to library**,
**Revert to published version**, **Duplicate** and **Restore shipped version**; they call `WorkspaceController::libraryCommand(what, assetName)`, which
opens the asset's subnet in the library graph (made from the installed definition when there is none, `LibraryDocument::openAsset`) without showing the
graph. The panel's "Update instances" banner button and `library.updateStrokes` are the same operation (`updateAssetInstances`); only the way the asset is picked differs.

Also in the palette: `library.restoreDefault` (puts the shipped version of the selected asset back) and `library.updateStrokes` (rebuilds the strokes
made with the selected asset after a publish; it also works in the document graph on a selected stroke). Publishing says how many strokes in the
document use an older version. The tool card's **Edit in library...** button (Freehand, Paintbrush, Scatter, enabled once an asset is chosen) shows the
library graph with the asset's subnet selected, making the subnet from the installed definition when the library has none (`LibraryDocument::openAsset`).

## The test-stroke strip

While the library graph shows, a strip under it (`Resources/generatorPreview.newui`, from `docs/mockups/inputGeneratorPreview.html`) runs a test stroke
through the selected subnet, **including edits that are not published yet**, and shows the result: line plots of pressure, speed and `w` over the
stroke's time (each scaled to its own range; a dashed grey line is the attribute before the asset, a coloured one after it) and the resulting stroke
drawn with its width. Choose the test stroke in the drop down: *Last stroke* (the last stroke a tool drew through an input asset), or a made-up one
(*Slow curve*, *Quick flick*, *Circle, mouse*, *Synthetic ramp*; `TestStrokes`, also `curvy.input.test_strokes()` / `test_stroke(name)` in Python). The
check boxes choose what is plotted. Any change of the library graph or of the selection recooks it. With nothing selected the stroke shows as
recorded; a cook that fails shows no result (`GeneratorPreviewStrip::message()` holds the reason).

## Code map

| Piece | Where |
|---|---|
| time stamp, pen state | newui `PenState::timeSeconds`, `performanceNowSeconds()`; `ToolEvent` time, tilt, twist, flags |
| `InputSample`, `StrokeData` | `include/curvy/inputstroke.h` |
| calculators and pipeline | `inputattributes.h`: `TimeCalculator`, `PressureCalculator`, `TiltCalculator`, `MotionCalculator` (jitnodes `PathMotion`), `InputAttributePipeline::standard().build(stroke)`. The whole stroke is recomputed each time; there is no incremental `append` (strokes are short, motion needs the neighbours) |
| `StrokeRecorder` | `strokerecorder.h`: no document access |
| `CookThrottle`, `StrokeSession` | `cookthrottle.h` (time-gated, stretches when cooks are slow), `strokesession.h`: records, cooks a private copy of the chain on the UI thread (throttled) for the preview, and adds the stroke at the end |
| `SketchDocument::appendLook`, `addStroke`, `PathLook::inputAsset` | `sketchdocument.h`, `sketchobjects.cpp` |
| `UserAssetLibrary` | `userassetlibrary.h` (user folder, seed, load, list, restore default) |
| `LibraryDocument` | `librarydocument.h` (a `GraphDocument`); `GraphView` now holds a `GraphDocument*` (`sketchDocument()` is null while the library shows) |
| `TestStrokes`, `StrokePreview`, the strip | `teststrokes.h`, `strokepreview.h` (cooks a stroke through an installed asset or an unpublished subnet), `generatorpreview.h` (`StrokePlotView`, `StrokeSampleView`, `GeneratorPreviewStrip`); the workspace shows it in `showLibraryGraph` and refreshes it from the library's `onGraphChanged` and the selection |
| Python | `curvy.input`, see `docs/py-curvy-module.md` |

## Known limits

- The plan's `BrushDef::inputAsset` does not exist: brushes are still in `tmp/`, so the tool holds the asset choice. It is saved in the settings (`Settings::pencilInputAsset`, `paintbrushInputAsset`, `scatterInputAsset`, one per tool, group `drawing`) and a tool starts with it again; an asset that is no longer installed is dropped.
- The preview cooks on the UI thread, throttled; a very slow asset makes the preview lag, not the recording.
- Python publishes, reverts, duplicates and restores assets (`doc.assets.publish_input`, `revert_input`, `curvy.input.library`), but cannot edit the library graph itself (it belongs to the window).
- Ramp parameters have an editor in the Node panel (`docs/ramp-editor.md`).
- The other stroke options (smoothing, widths, scatter settings) are not saved between runs; only the Input asset choice is.
