# Render output (EXR / PNG frame sequences)

Phase 1 of `docs/animation-plan.md`. The model follows Houdini: one node says how a picture is drawn, another writes it to disk.

## Nodes

- **Render node** (`curvyRender`, `include/curvy/document/rendernode.h`): `outputScale`, the pixels per point of a render to
  disk, and `source`, the node name of the artboard or camera to render. Empty is Auto: the active camera when the document has one, else the
  active artboard; a name that is not there stops the render with a message. Several render nodes may each have their own source. The canvas
  sets a view on the node, ignores these and shows every artboard, the artwork not clipped; a node with no view (the copy a render works on)
  draws its source. An artboard is drawn whole at `outputScale`; its x and y may be keyed, and a keyed width or height changes the size of
  the pictures from frame to frame.
  A camera's picture is `outputWidth` x `outputHeight` pixels; one that is 0 follows from the other by the artboard's aspect, both 0 is the
  artboard's size at `outputScale`. Artwork past the artboard's edge is drawn; the camera's `outside` says what is behind it there: the
  artboard's background, the pasteboard's grey or nothing. With haze on the camera, its `aperture` open (EX-31) or a `brightness` on a layer or group (EX-30) the picture is
  put together plane by plane in linear float (`planecompositor.h`), so an EXR keeps light above white; otherwise it is drawn in one pass. A render of an artboard has neither. Lights (EX-32) are not drawn: the result lists them with their place, light and cover (`RenderResult::lights`) for a
  lens flare after it, and they never make it draw plane by plane. The frame rate is the document's. Whatever is wired in is drawn, so a document switched to the Proxy Renderer renders outlines.
  With `motionBlur` on the camera (EX-33) `RenderJob` draws the frame at `samples` times while the shutter is open, averages them in linear
  light and gives the render node the result (`motionblur.h`); a frame in which nothing moves is drawn once.
  `highlightGain` (stops, 0 is off) raises colour above `highlightThreshold` (linear light) when the picture becomes float: for EXR files and
  the image effects.
  `renderer` (EX-34) is what the picture is drawn in: `8-bit`, or `Float`, the default. In floats nothing is rounded to 256 levels and a fill or
  stroke with `intensity` above 0 (stops: the colour's linear light times 2^intensity) keeps its light above white; the 8-bit renderer clamps
  it. Float needs a curvy built with a Blend2D that has float pixels (`docs/building.md`); one without draws in 8 bits whatever the setting says,
  and the Node panel leaves the row out. A float picture may not be larger than 2 GB (about 11500 x 11500): the render stops with a message.
- **Image output** (jitnodes `imageOut`, `3rdparty/jitnodes/include/jitnodes/graph/imageOut.h`), wired from the render node:
  - `path`: `$F` is the frame, `$F4` the frame padded to 4 digits (`render/shot.$F4.exr`).
  - `format`: `auto` (from the extension), `exr` or `png`.
  - `linear` (EXR, on): converts the sRGB picture to linear light (a float one with no 8-bit step). Colour stays **premultiplied** by alpha (the OpenEXR convention).
  - `half` (EXR, on in a new node since 2026-12-30; an output saved before keeps its setting): 16-bit float channels instead of 32-bit. `compress` (EXR, on): ZIP. `alpha` (PNG, on): RGBA with straight colour.
    A picture the float renderer, the image effects or the highlight boost made is dithered lightly in a PNG, as on the screen.
  - `start`, `end`, `step`: the frames `renderRange` writes. A new node gets the document's frame range.

EXR files are written with tinyexr, vendored in jitnodes (`3rdparty/jitnodes/3rdparty/tinyexr`, `src/geo/exrFile.cpp`).

## Rendering

- `ImageOutNode::renderRange(network, progress)` (jitnodes) cooks and writes each frame on the calling thread, then puts the network's time
  back. `write` saves to `<path>.part` and renames it into place, so a failed or stopped render never leaves a half-written file; the frames
  finished before it stay.
- `curvy::RenderJob` (`include/curvy/document/renderjob.h`) copies the document's graph in its constructor (on the UI thread: loading registers the
  asset definitions the graph embeds) and runs `renderRange` on the copy, so the document and its playhead are never touched.
- `SketchDocument::outputNode()` finds the first `imageOut` at the root wired from the end of the image effects (`docs/image-effects-plan.md`),
  else from a node before it back to the render node; `ensureOutputNode(path)` makes one in one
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
- `RenderOverrides` (path, start, end, step, artboard, camera, motionBlur, samples, renderer) passed to `RenderJob` replace the node's settings on the copy only; an override beats an
  expression or keys on that parameter. `artboard` or `camera` (not both) is a label or node name and sets the render nodes' `source`; one
  that is not there throws. `motionBlur` and `samples` (2 to 64) are used instead of the camera's, `renderer` instead of the render nodes' (Float throws in a build without it). `RenderJob::defaultPath(file)` is `render/<name>.$F4.exr` beside the file.
- Headless: `curvyCli doc.curvy [--node n] [--artboard name | --camera name] [--range a:b[:step]] [--out path] [--samples n | --no-motion-blur] [--renderer 8bit|float]` (see `docs/curvy-cli.md`).
- Python: `doc.output_node`, `doc.ensure_output_node(path)`, `doc.render_output(node=None, *, path, start, end, step, artboard, camera, motion_blur, samples, renderer)`, `doc.render_source` (see
  `docs/py-curvy-module.md`).

## Gradients (PN-11)

- A fill or stroke whose `paint` is Linear or Radial is drawn with a Blend2D gradient, the same in the 8-bit and the float renderer (within 2
  levels away from edges, `tests/test_gradients.cpp`). Colours blend in sRGB, or in linear light with `colorSpace` Linear.
- `intensity` brightens every colour of it. The 8-bit renderer clamps at white; the float one keeps the light, drawing such a gradient through a
  layer of its own.
- `alongStroke` draws the stroke in at most 400 short pieces; `spread` and the kind do not count there (a point gradient cannot go along a stroke).
- A conic gradient (PN-14) is Blend2D's own on both renderers.
- Keyed stops go from key to key in the space of `colorSpace`, as the colours between two stops do.
- A solid fill goes the way it did.

## Symbols

An instance is drawn at its own time in every frame rendered (loop, once or one frame: `images-symbols-undo-plan.md`, DG-56). With motion blur it is
cooked at each moment of the open shutter, as anything that moves; instances alike share those cooks too.

## Tests

`tests/test_renderjob.cpp` (three frames read back and compared with the renderer's own picture of the same frames, cancel, refusals,
`outputScale`; `MotionBlurTest`: the smear, the phase, linear light, what is drawn once), jitnodes `imageOutRenderRange*`, `ScriptModule.makesAnOutputNodeAndRendersItsFramesToDisk`,
`NodePanelTest.theRenderRowIsShownOnlyForAnOutputNodeOfTheDocumentsGraph`,
`DocumentsControllerTest.theNodePanelsRenderButtonRendersTheShownOutputNodeOnTheBackgroundTask` (presses the button, waits for the task),
`DocumentsControllerTest.aRenderLeavesTheDocumentFreeAndLogsItsOutcome`, `aSecondRenderWaitsForTheFirst`,
`closingWithARenderGoingAsksAndCancelsOnYes`,
`tests/test_curvycli.cpp` (`CurvyCliOptions.*`, `CurvyCliTest.*`), `tests/test_floatrenderer.cpp` (both renderers compared, intensity, the
settings), `ManyShapes.lookTheSameInTheFloatRenderer`, `tests/gui/test_curvy_floatrenderer.py`.

## Not yet

- AOV channels (depth, the planes as layers of an EXR).
- `jitnodesCli` gets no range flags (not needed; `curvyCli` covers documents).
- A per-row cancel button in the Activity panel (Cancel acts on the selected task; `docs/task-center.md`).
