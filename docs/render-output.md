# Render output (EXR / PNG frame sequences)

Phase 1 of `docs/animation-plan.md`. The model follows Houdini: one node says how a picture is drawn, another writes it to disk.

## Nodes

- **Render node** (`curvyRender`, `include/curvy/document/rendernode.h`): `outputScale`, the pixels per point of a render to
  disk, and `artboard`, the node name of the artboard to render (empty: the active one; a name that is not there stops the render with a
  message). The canvas sets a view on the node, ignores both and shows every artboard, the artwork not clipped; a node with no view (the copy a render works on)
  draws the whole artboard at `outputScale`. The artboard's x and y may be keyed (a camera move); a keyed width or height changes the
  size of the pictures from frame to frame. Whatever is wired in is drawn, so a document switched to the Proxy Renderer renders outlines.
- **Image output** (jitnodes `imageOut`, `3rdparty/jitnodes/include/jitnodes/graph/imageOut.h`), wired from the render node:
  - `path`: `$F` is the frame, `$F4` the frame padded to 4 digits (`render/shot.$F4.exr`).
  - `format`: `auto` (from the extension), `exr` or `png`.
  - `linear` (EXR, on): converts the 8-bit sRGB picture to linear light. Colour stays **premultiplied** by alpha (the OpenEXR convention).
  - `half` (EXR, off): 16-bit float channels instead of 32-bit. `compress` (EXR, on): ZIP. `alpha` (PNG, on): RGBA with straight colour.
  - `start`, `end`, `step`: the frames `renderRange` writes. A new node gets the document's frame range.

EXR files are written with tinyexr, vendored in jitnodes (`3rdparty/jitnodes/3rdparty/tinyexr`, `src/geo/exrFile.cpp`).

## Rendering

- `ImageOutNode::renderRange(network, progress)` (jitnodes) cooks and writes each frame on the calling thread, then puts the network's time
  back. `write` saves to `<path>.part` and renames it into place, so a failed or stopped render never leaves a half-written file; the frames
  finished before it stay.
- `curvy::RenderJob` (`include/curvy/document/renderjob.h`) copies the document's graph in its constructor (on the UI thread: loading registers the
  asset definitions the graph embeds) and runs `renderRange` on the copy, so the document and its playhead are never touched.
- `SketchDocument::outputNode()` finds the first `imageOut` at the root wired from the render node; `ensureOutputNode(path)` makes one in one
  undo step.
- `file.renderOutput` (File, Export ring R; `DocumentsController::renderOutput`) queues the render on the workspace's `TaskCenter`
  (`docs/task-center.md`): the document stays free for edits, open and save meanwhile; a second render waits for the first. The outcome
  is said in the hint bar and kept in the message log (info when done, warning when cancelled, error when it failed). While it runs the
  hint bar's task pane shows its label, a progress bar and the percentage, with a Cancel link; Esc does not cancel it; closing the window
  asks first and cancels. Without an output node it makes one writing `render/<name>.$F4.exr` beside the saved
  document, or asks where with a save dialog for an unsaved one.
- Node panel: an image output node of the document's root graph shows a **Render frames to disk** button under "View points and
  attributes..." (row `graphRenderRow`, from `docs/mockups/graphView.html`). It renders that node (`NodePanel::onRenderOutput` ->
  `DocumentsController::renderOutput(node)`), the same way as `file.renderOutput`. Hidden for other nodes, for one inside a layer or group,
  and in the library graph.
- `RenderOverrides` (path, start, end, step, artboard) passed to `RenderJob` replace the node's settings on the copy only; an override beats an
  expression or keys on that parameter. `artboard` is an artboard's label or node name and sets the render node's `artboard`; one that is not
  there throws. `RenderJob::defaultPath(file)` is `render/<name>.$F4.exr` beside the file.
- Headless: `curvyCli doc.curvy [--node n] [--artboard name] [--range a:b[:step]] [--out path]` (see `docs/curvy-cli.md`).
- Python: `doc.output_node`, `doc.ensure_output_node(path)`, `doc.render_output(node=None, *, path, start, end, step, artboard)` (see
  `docs/py-curvy-module.md`).

## Tests

`tests/test_renderjob.cpp` (three frames read back and compared with the renderer's own picture of the same frames, cancel, refusals,
`outputScale`), jitnodes `imageOutRenderRange*`, `ScriptModule.makesAnOutputNodeAndRendersItsFramesToDisk`,
`NodePanelTest.theRenderRowIsShownOnlyForAnOutputNodeOfTheDocumentsGraph`,
`DocumentsControllerTest.theNodePanelsRenderButtonRendersTheShownOutputNodeOnTheBackgroundTask` (presses the button, waits for the task),
`DocumentsControllerTest.aRenderLeavesTheDocumentFreeAndLogsItsOutcome`, `aSecondRenderWaitsForTheFirst`,
`closingWithARenderGoingAsksAndCancelsOnYes`,
`tests/test_curvycli.cpp` (`CurvyCliOptions.*`, `CurvyCliTest.*`).

## Not yet

- The picture is the 8-bit Blend2D render widened to float (phase 1b brings the float rasterizer and AOV channels).
- `jitnodesCli` gets no range flags (not needed; `curvyCli` covers documents).
- A per-row cancel button in the Activity panel (Cancel acts on the selected task; `docs/task-center.md`).
