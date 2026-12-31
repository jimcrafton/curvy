# Image effects plan (EX-27)

Status: **decided 2026-12-24** (section 6, all as recommended; decision 2 changed to a float renderer on the owner's Blend2D, CPU first since 2026-12-31;
the five-stage pipeline of section 2a as the intermediate design). Written against curvy `v2` at `09583bc` (artboards and cameras
built, EX-20 to EX-26). A working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session.
Tracker rows EX-27, EX-29 to EX-34 (section 8).

## 1. Why now

- Cameras (EX-25) and depth (EX-26) make curvy a 2.5D animation tool. The owner wants the look that goes with that: lens flare, bokeh
  and depth of field, plus the usual finishing effects (vignette, bloom, grain, a colour grade, haze, motion blur).
- Today a picture leaves the graph as it was drawn: the render node (`curvyRender`, Blend2D, premultiplied 8-bit ARGB) feeds `imageOut`
  directly. jitnodes already has image wires (`PortType::image`, `ImageHandle` = `shared_ptr<const RenderResult>`) and float pictures
  (`FloatImage`, linear or sRGB, premultiplied, `RenderResult::readFloatPixels`). There are no image nodes in between yet.
- Some effects need more than a flat picture: depth of field and haze need each plane's depth, a lens flare needs to know where a light
  is and whether artwork covers it, and motion blur needs other moments in time. The plan puts each effect where that information is.

## 2. The model

Two homes for effects, the way a real camera and a compositor split the work:

- **Lens and air are settings of the camera** (`curvyCamera`): depth of field with bokeh, haze, and the shutter (motion blur). They
  happen *while* the render node draws, because only it knows the planes and time. They are ordinary parameters: keyable, so a **rack
  focus** is two keys on the focus distance.
- **Finishing effects are image nodes** in the root network, wired between the render node and `imageOut` in a chain:
  `render → colour grade → bloom → lens flare → vignette → grain → imageOut`. Each takes a picture and gives a picture. They work in
  **linear float** (`FloatImage`), so blurs do not band and EXR output keeps light above 1.
- **What is shown:** the root network gets an *image display* node (as it has a geometry display node), the end of the chain; a new
  document's is the render node. Camera view (EX-25) and the Preview panel show the image display node's picture; renders write what
  `imageOut` receives. The normal (drawing) view never shows effects.
- **Depth comes from planes.** The planes of EX-26 are flat and each is at one depth, so depth of field is exact and cheap: each plane
  is drawn into its own picture, blurred by *its* amount with the aperture's shape, hazed by *its* distance, and the planes are put
  together back to front. A blurred near plane over a sharp far one gets soft, correct edges, which a depth-buffer blur cannot do.

## 2a. The pipeline (owner, 2026-12-24)

A render goes through five stages. **This is the intermediate design**: the first stage draws in 8 bits until a full float renderer is
worked out (EX-34 and after); every later stage is float already, so only stage 1 changes when it is. Since EX-34 stage 1 draws in floats
where curvy is built with a Blend2D that can (see its "As built"); the 8-bit renderer stays.

1. **Draw (Blend2D, 8-bit or float).** The render node draws what the camera sees at the output size: the framing (centre, zoom, rotation) and
   parallax are done here, on the vectors, so a push-in stays sharp. One picture per plane when a plane needs its own (depth of field,
   haze or a brightness of its own, EX-30), else one picture of everything.
2. **To float.** Each picture becomes a linear float `FloatImage` (premultiplied).
3. **Camera in float.** Per plane: brightness, haze, depth-of-field blur; then the planes are put together back to front. Plain stacking
   (source over) is done in linear light; **a layer with a blend mode is put on in sRGB-encoded float**, as Blend2D and the canvas blend,
   so a Multiply layer looks the same in a render as on the canvas. Motion blur (EX-33) runs stages 1 to 3 at each sub-frame and averages
   them in linear light.
4. **Effects in float.** The image nodes of the chain, in order (grade, bloom, flare, vignette, grain, ...).
5. **Out.** EXR keeps the floats. PNG, Camera view, the Preview panel and the thumbnail clamp and convert to 8-bit sRGB, with a light
   dither so gradients do not band.

What stage 1's 8 bits lose (a subtle gradient inside one shape, light above white within a shape) is lost for good; the float renderer is
what fixes it. Brightness per plane (EX-30) and lights (EX-32) give light above white before that.

Code layout follows the stages, so stage 1 can be swapped: stage 1 is the renderer (`RenderNode`, later the GPU one), stages 2 and 3 a
plane compositor the render node calls (`include/curvy/document/planecompositor.h`, EX-30), stage 4 the image nodes, stage 5 the
writers and the views. Stages 2 to 5 never call Blend2D.

## 3. Rules

- The document's artwork never changes for an effect; effects only change pictures.
- Image nodes are ordinary jitnodes nodes (bypass, labels, undo, copy and paste, Python), with categories in the node browser (GD-15)
  under **Image**.
- An effect that is off or at zero costs nothing: a node with nothing to do passes its input on (same `ImageHandle`, no copy).
- Every effect is measured in the **picture's own size** (a fraction of its width or height), not in pixels, so a half-size preview
  and a full render look the same.
- Random effects (grain, flare dust) are seeded by the frame and a seed parameter: the same frame always looks the same.
- Picture work runs on the jitnodes `ThreadPool`, and a camera view that is being scrubbed or played draws effects at half size and
  full size when it settles (decision 4).
- **No effect assumes the picture tops out at 1.** Pictures are float and may hold light above white (a bright plane, a light, a float
  renderer); effects clamp only where a format needs it (8-bit display, PNG).
- **The CPU path always works.** Every effect runs on the CPU, so renders work everywhere (Linux, the Mac port, tests, the CLI); the
  float GPU renderer (EX-34) is faster and better where it is there, never required.
- Win32 and DirectX stay inside newui (and the GPU Blend2D); UI classes are views (CLAUDE.md).

## 4. Steps

### EX-27 The image chain, colour grade and vignette

- jitnodes: an image node base (`ImageNode`: one image in, one out, `cookImage(const RenderResult&) → FloatImage`), the result type
  `FloatImageResult` as the output; `Network` gets `imageDisplayNode()` / `setImageDisplayNode()`, saved with the network.
- curvy: the root's image display node is tagged `document:image`; a document without the tag shows the render node (no file version
  change needed beyond that: there are no old files to care for, owner).
- Camera view and the Preview panel cook the image display node instead of the render node; `RenderJob` and `imageOut` already follow
  the wires.
- **Effects in the Camera panel:** a short list of the chain from the render node to the image display node, in order: on/off (bypass),
  add (a menu of the image nodes), remove, drag to reorder; picking one shows its parameters in the node panel. Adding puts the new node
  at the end of the chain and moves the image display node to it. Local Claude makes a mockup first (`docs/mockups/effectsList.html`) for
  the owner.
- **Effects toggle** in Camera view (and its menu command `view.cameraEffects`): off shows the plain render, to work fast.
- Nodes: **Colour grade** (`curvyGrade`): exposure (stops), contrast with a pivot, saturation, temperature and tint, lift / gamma / gain
  (colour each). **Vignette** (`curvyVignette`): amount, size, roundness, softness, colour, centre.
- Python: image nodes through the graph API as any node; `Document.image_display` (get and set).

**As built (2026-12-24):**

- **The list is a panel of its own** (owner: layout B of the mockup): **Effects** in the right dock, always there; curvy has no Camera panel
  and the Side view panel stays as it was. It stores nothing: it reads the wires, the bypass flags and the image display node.
- The Effects button (`view.cameraEffects`) stands beside Camera view in the timeline bar and changes Camera view only; the Preview panel
  always shows the finished picture. Image outputs at the old end follow the chain; one wired elsewhere by hand stays.
- Stages (2a): `ImageNode::apply` makes the render linear float (2) and runs the node (4); `CameraPicture` makes 8-bit sRGB with a light
  dither for Camera view and the Preview panel (5, `FloatImage::toArgb8Dithered`). Stages 2 to 5 do not call Blend2D; the views paint the
  finished bytes. When no effect changes the picture it stays the renderer's 8-bit one, without a trip through float. PNG files are
  dithered too since EX-29.
- Camera view draws at half size while the time moves and in full 0.2 s after it stops.
- Lift, gamma and gain are colours where 0.5 changes nothing (up to 0.1 for lift, one stop for gamma and gain).
- **Image** has the place of Files in the Add node ring (twelve slots at most); the file nodes went to Utility.
- Tests: `tests/test_effects.cpp`, `tests/test_effectspanel.cpp`, the image tests of `jitnodesTests`, `tests/gui/test_curvy_effects.py`.

### EX-29 Bloom, grain and chromatic aberration

- **Bloom** (`curvyBloom`): threshold, knee (soft threshold), radius, intensity, tint; the glow made from several blurs at falling sizes
  (each at half the size of the one before, added back), so a wide glow is cheap.
- **Grain** (`curvyGrain`): amount, size, colour or mono, more in the shadows (response), seed; changes every frame.
- **Chromatic aberration** (`curvyFringe`): amount, from the centre outward (red and blue scaled apart).
- Light above white comes from layer brightness (EX-30), lights (EX-32) and the float renderer (EX-34). For artwork without any of
  those, **highlight boost** on the render node (threshold and gain: colour above the threshold is raised when the picture becomes
  float, as After Effects' Lens Blur does with its specular settings), off by default. Decision 2.

**As built (2026-12-24):**

- jitnodes `geo/imageFilters.h` (for EX-30 and EX-31 too): `blur` (three box passes each way with fractional ends, so the variance is exactly
  sigma squared at any size and cost does not grow with it; the peak is an eighth below a true Gaussian's), `halved`, `doubled`,
  `addWeighted`. `ImageCook` has the frame rate and `frame()`.
- **Bloom**: five blurs, each half as wide as the one before, added with equal weight; the wide ones run on halved pictures. `radius` is a
  fraction of the height (the widest blur's sigma is half of it). `threshold` and `knee` are in linear light, on the brightest channel. Over a
  see-through part the glow brings its own alpha.
- **Chromatic aberration** (`curvyFringe`): red is drawn `1 + amount` as large and blue `1 - amount`, around the centre.
- **Grain**: added to the square root of the light, so it looks as strong in dark and light at a `response` of 0. The noise lies on a grid
  measured in the picture's height, so half size shows the same pattern. `dependsOnPlayhead`, so a still drawing gets new grain each frame.
- **Highlight boost** (`highlightThreshold`, `highlightGain` on the render node): `gain` is in stops, reached at white. It happens when the
  8-bit picture is read as float (`BlendRenderResult::readFloatPixels`, stage 2), so EXR files, Camera view and the Preview panel show it even
  without an effect; the drawing view and Camera view with the effects off do not.
- PNG: `imageOut` dithers a picture that holds float (`RenderResult::holdsFloat`), the same pixels Camera view shows; one no effect or boost
  changed is written as drawn.
- Half size against full (bloom): under 0.6% of the light (RMS); up to 5% in the pixels at a hard edge, where the narrowest blurs are under a pixel wide.
- Tests: `tests/test_effects.cpp`, `ScriptModule.imageEffectsThroughTheGraph`, the `imageFilter*` tests and
  `imageOutDithersAPngOfAFloatPictureOnly` of `jitnodesTests`, `tests/gui/test_curvy_effects.py`.

### EX-30 Plane rendering and haze

- The render node draws through a camera **plane by plane** when the camera's depth of field or haze is on (otherwise in one pass as
  now). A plane is a layer or group with a depth of its own (EX-26 `depthPlanes`); objects with the same total depth share one picture.
  Blend modes of a layer then work on the planes behind it as they were finished (blurred and hazed), which is what a multiplane stand
  does.
- **Haze** on the camera: colour, density, start distance (from the camera). A plane is mixed toward the haze colour by
  `1 − exp(−density · (distance − start))`; its alpha is unchanged, so haze never fills the sky by itself (an option, `fill`, also lays it
  over the background).
- **Brightness** on layers and groups (`brightness`, in stops, 0 by default, keyable): the plane's picture is multiplied by
  `2^brightness` when the planes are put together in float. Real HDR for what should glow (a sun layer, a neon group) with any renderer.
  A layer with a brightness of its own is drawn as its own plane even without depth of field or haze. Python: `Object.brightness`.
- Side view panel: shows the haze start and gets lighter with distance.

**As built (2026-12-25):**

- `RenderNode::renderCamera` draws in one pass when nothing in the picture is changed by haze (off, no density, or starting behind every
  plane) or brightness; its result is then the 8-bit picture as before. Otherwise stage 1 makes a picture per plane and
  `planecompositor::putTogether` (stages 2 and 3, no Blend2D) returns a linear float one. The proxy renderer always draws in one pass.
- **Planes are split only where the look differs:** neighbours in the layer order with the same haze and brightness share a picture, cropped
  to what they cover, and what lies unchanged on the background is drawn with it. An object with a blend mode is a picture of its own, and
  a fading object whose content has several looks is put together first, then faded. What is in front follows the layer order, as in EX-26,
  not the depth.
- **Stacking is in linear light** (owner, 2026-12-25), as compositors do it. So a see-through colour or a soft edge between two planes that
  are drawn apart is lighter than in one pass (half white over black is 188, not 128); opaque parts and blend modes are the same within one
  8-bit step. Layers with a blend mode, and additive splats, go on in sRGB-encoded float.
- **Haze:** `haze`, `hazeR`, `hazeG`, `hazeB`, `hazeDensity` (0.0005 per point), `hazeStart` (1000 points from the camera, the artboard's
  plane for a new camera) and `hazeFill` on the camera node. `fill` covers the background as much as the farthest plane, so that plane does
  not stand out from it. `K` (key the framing) does not key them; `SketchDocument::setCameraHaze` sets them in one undo step.
- **Brightness** (-10 to 10 stops) travels in the points' `plane.brightness` attribute, added up through nested objects as depth is. It
  shows through a camera only; the drawing view, a render of an artboard and the exports leave it out.
- Haze and brightness belong to the camera and the layers, not to the image nodes, so Camera view shows them with the effects off too.
- Side view panel: a line and a soft edge at the haze start, and a plane's colour mixed toward the haze colour by its haze (at most 85%).
- Cost: a 595 x 842 frame of four planes took about 45 ms with haze and 15 ms without, writing the PNG included.
- Tests: `PlaneCompositor` and `CameraPlanes` in `tests/test_cameradepth.cpp`, `SideViewTest.hazeShowsItsStartAndColoursThePlanesWithTheirDistance`,
  `ScriptModule.cameras`, the `Haze` tests of `tests/gui/test_curvy_cameras.py`.

### EX-31 Depth of field and bokeh

- Camera parameters (section **Lens**): `focus` (distance from the camera; default the camera's distance, so the artboard is sharp),
  `aperture` (the lens opening, in points; 0 is everything sharp), `blades` (0 is a round disc, 3 to 12 a polygon), `bladeRotation`,
  `blurLevel` (a percentage for taste). All keyable.
- A plane at distance `D` is blurred by a disc of radius `0.5 · aperture · |D − focus| / D` (in artboard points, then in pixels of the
  picture), the thin-lens rule in the same units as the camera's parallax (EX-26: scale `distance / (distance + depth)`).
- The blur is a convolution with the aperture's shape: **a picture of the shape** (disc or polygon, soft by a pixel) as the kernel, done
  with FFT for big radii and directly for small ones. Each plane has one radius, so it is one convolution per plane. Bright points
  (after highlight boost, EX-29) become the shape: real bokeh. FFT: vendor `pocketfft` (header only, BSD) in jitnodes `3rdparty/`, or
  write a small radix-2 one; decision 5.
- **Focus pick:** in Camera view, a Focus tool (or Alt+click with the Camera tool) sets `focus` to the depth of the plane under the
  pointer; with auto-key on it keys it (rack focus by clicking).
- Side view panel: draws the focus plane and the depth that stays sharp (blur under half a pixel), and lets the focus line be dragged.
- Python: `Camera.focus`, `Camera.aperture`, `Camera.blades`, `Camera.blade_rotation`, `Camera.blur_level`.

**As built (2026-12-25):**

- Parameters of the camera node: `focus` (1000, the default distance, so a new camera has the artboard sharp; it stays where it is when the
  camera moves, as a lens does), `aperture` (0), `blades` (0, else 3 to 12), `bladeRotation`, `blurLevel` (100). `K` does not key them.
  `SketchDocument::setCameraFocus` sets them in one undo step.
- The radius is `CameraFocus::blurAt`, the formula above, times the pixels a point of the artboard's plane takes, so it grows with the zoom
  and the output size. It stops at half the longer side of the picture. Up to half a pixel a plane counts as sharp and stays in the shared picture.
- jitnodes `imageFilters::apertureBlur`: the opening's shape as the kernel (a disc or a polygon inside it, soft by a pixel), spread
  directly up to a reach of 8 pixels and with pocketfft (vendored, decision 5) beyond, two channels in one transform.
- A plane is drawn as far past the picture's edge as it is blurred, so what lies there is spread into it. Artwork that ends exactly at
  the artboard's edge therefore lets the background in at the picture's edge: let it reach further.
- The artboard's own edge (camera `outside` Pasteboard or Transparent) is blurred as a thing on the artboard's plane; a background that fills
  the picture has nothing to blur.
- **Focus tool** (`tool.focus`, F, View menu; the plan's other way, Alt+click with a Camera tool, has no tool to hang on): it opens Camera
  view, a click focuses on the layer clicked, or on the artboard beside the artwork, and leaving Camera view goes back to Select. With
  auto-key on, or keys on the focus, every click sets a key, also when the distance stays, so two clicks make a rack focus.
- Side view panel: a Focus distance row; with the aperture open, a line with a handle under it (it snaps to the planes, Ctrl does not) and a
  band for what is sharp to half a pixel at the output size.
- Cost: the four-plane sample took 58 ms a frame at 595 x 842 with a blur of about 40 pixels (21 ms sharp), 450 ms at three times the size
  (113 ms sharp), writing the PNG included.
- Camera view draws at half size while the time moves when the lens is open, as with effects.
- Tests: `apertureBlur*` in `jitnodesTests`; `CameraFocus`, `CameraFocusTest` in `tests/test_cameradepth.cpp`,
  `CameraToolTest.theFocusToolFocusesOnTheLayerClickedInCameraView`, `SideViewTest.theFocusLineIsDraggedAndSnapsToThePlanes`,
  `ScriptModule.cameras`, the `Focus` tests of `tests/gui/test_curvy_cameras.py`.

### EX-32 Lights and lens flare

- **A light** (`curvyLight`): a point object (x, y, depth, colour, brightness) that lives in a layer or group like a shape, so it moves
  with them and can be parented, keyed and driven by expressions. It draws nothing in renders; the canvas shows it as a small sun glyph.
- The render node puts the **lights it saw** on its result: where each is in the picture, its colour and brightness, and how much of it
  is covered (the alpha of the planes in front of its depth, sampled over a small disc, so a flare fades as artwork passes in front).
  jitnodes: `RenderResult` gets a small list of such scene points (`RenderResult::lights()`), passed along unchanged by image nodes.
- **Lens flare** (`curvyFlare`): uses one light (by name, or every light), with parts that can be turned on one by one: glow, halo ring,
  streaks / starburst (count, length, rotation; the blade count of the lens by default), anamorphic streak, ghosts along the line through
  the centre (count, spread, size, colour shift), dust (seeded). A few **presets** to start from (Soft, Starburst, Anamorphic, Film).
  Off-frame lights still throw ghosts if they are close to the edge (a falloff).
- Python: `Layer.add_light()`, `Light` with its parameters.

**As built (2026-12-25):**

- **Base: a light is a shape object** (`ObjectNode` tagged as one) whose whole chain is one `curvyLight` node, not an object kind with a tag of
  its own. Its geometry is a keyed shape of one primitive with one point, so transforms, groups, bypass, lock, keys, expressions, animation
  layers, copy and paste, the Outline, the timeline and picking treat it as any shape. A primitive of one point has no outline, so nothing that
  draws or exports shapes shows it (the SVG writer skips it by name). `x`, `y`, the colour and `brightness` are on the light node, `depth` is the
  shape object's; the `depth` and `brightness` of the objects around it add up as for shapes.
- **Moving one** writes its own `x` and `y` (also when a group it is selected with is scaled or turned), and no transform is made for it.
- **Making one:** `object.addLight` (Create ring I, "Light"), in the middle of what is shown, into the layer or group drawing goes to.
  `SketchDocument::addLight`, `lights`, `light`, `lightNodeOf`, `isLight` (`sketchlights.cpp`). Renaming a light renames it in the flares that name it.
- **In the result:** `jitnodes::SceneLight` (name and label, place as fractions of the picture, linear colour, stops, cover, distance outside in
  picture heights, the camera's blades and their turn). The render node fills it for a camera and for one artboard, not for the canvas's drawing.
- **Cover** (`SceneLights`): 61 points over a disc of 1% of the picture's height in radius. What hides a light is what has a smaller depth, or the
  same depth and is drawn after it (the layer order, as everywhere since EX-26). Additive splats hide nothing. Plane by plane it is read from the
  planes' pictures, blurred as the lens blurs them; a picture that holds things on both sides of the light, or the background, and a light at or past
  the edge have only what hides it drawn into a small patch, which is also how one pass does it.
- **Lens flare:** light is added in linear light and values above 1 stay. Sizes are fractions of the picture's height, the anamorphic length of its
  width. `streakCount` 0 is the camera's blades, else 6; the streaks and polygon ghosts turn with the blades. Glow, halo, streaks and dust fade
  out within 5% of the height past the edge, ghosts within 60%. `preset` sets the parts in the same undo step
  (`GraphDocument::writeGraphFloat`), and changing a part makes it Custom; `intensity`, `light` and `seed` are no part of a preset.
- Cost: at 595 x 842 a frame took 20 ms without a flare, 43 to 63 ms with one (Film the most); at three times the size 113 ms and 484 ms (Film),
  writing the PNG included.
- **Camera view:** the Select tool picks a light's sun and drags it in its own plane (`LightDrag`); other presses there do nothing, as before.
- Tests: `FlareNode` and `Effects` in `tests/test_effects.cpp`, `SceneLightsTest` in `tests/test_cameradepth.cpp`, `LightToolTest` in
  `tests/test_cameratool.cpp`, `ScriptModule.lights`, `imageNodesHandOnTheLightsOfThePicture` in `jitnodesTests`, the `Light` test of
  `tests/gui/test_curvy_effects.py`.

### EX-33 Motion blur

- Camera parameters (section **Shutter**): `motionBlur` on/off, `shutter` (angle, 180° by default), `samples` (8 by default), `phase`.
- A render of a frame draws several moments inside the shutter (sub-frames, the graph cooked at each time) and averages them in linear
  light. It blurs everything that moves: the camera, objects, keyed points, expressions. Effects after the render work on the averaged
  picture.
- Camera view shows it only when asked (a button **Preview motion blur**, one frame), as it costs `samples` renders.
- CLI: `--no-motion-blur` and `--samples N` for quick test renders.

**As built (2026-12-25):**

- **Parameters** on the camera, keyable like the rest: `motionBlur` (off), `shutter` (degrees, 0 to 360, 180), `samples` (2 to 64, 8), `phase`
  (-0.5 to 0.5 of the time the shutter is open, 0: 0 centres it on the frame, 0.5 opens at the frame, -0.5 closes at it). `CameraShutter`,
  `SketchDocument::setCameraShutter`. The Node panel lists them after the lens's; it has no section headings.
- **The samples** lie in the middles of `samples` equal parts of the open time, so with 360 degrees one frame joins the next without a gap or an
  overlap. The first and the last therefore stand one step less apart than the smear: 48 points a frame at 180 degrees is a smear of 24, drawn as
  8 pictures 3 points apart, 21 from first to last.
- **Where they are cooked:** on a copy of the graph, never the document's. A render uses the copy `RenderJob` already has: before each frame it
  moves the copy's time through the samples (`motionblur::expose`: stages 1 to 3 each time, added up in linear light), hands the average to the
  render node (`RenderNode::setExposure`) and lets `imageOut` cook as before, so the image nodes run once, at the frame's own time. The values of
  the shutter, and the size of the picture, are those of the frame's time. An `imageOut` a script cooks itself, without a `RenderJob`, has no
  motion blur; nor has a render of an artboard, which has no shutter.
- **When nothing moves** the frame is drawn once. Each sample's artwork is cooked and compared with the sample before: the geometry (the same
  handle, or the same contents), the camera, the opacity and blend of the objects and the highlight boost. A sample that is the same is not drawn
  again; when all are, the picture is the renderer's own. Something that moves outside the picture still counts as moving.
- **Lights:** the flare gets the lights of the middle sample (number `samples / 2` counted from 0), where they are and how covered they are then.
- A value that jumps at a frame (a hold key, a cut of the camera) is averaged over both sides with a centred shutter; `phase` 0.5 avoids it.
- **Camera view:** `view.previewMotionBlur`, the timeline bar's **Preview motion blur** button and the View menu. `MotionBlurController` copies the
  graph and draws the frame as a background task, so the task pane shows the progress and can cancel it; the canvas then shows that picture
  (`CanvasView::setExposure`), with the effects on it when they are shown, until the time moves, the document changes, another camera becomes
  active or Camera view is left. Pressing it again goes back too. The Preview panel never shows motion blur.
- `curvyCli --samples` only changes the number, it does not turn motion blur on; Python's `render_output(motion_blur=True)` does.
- **Cost** of a frame at 595 x 842, writing the PNG included: 13 ms without, 65 ms with 8 samples and 93 ms with 16 while everything moves, 13 ms
  with motion blur on and nothing moving. With the lens open 65 and 260 ms; at three times the size 108 and 602 ms.
- Tests: `MotionBlurTest` in `tests/test_renderjob.cpp`, `MotionBlurPreviewTest` in `tests/test_cameratool.cpp`,
  `CurvyCliTest.motionBlurIsLeftOutOrDrawnWithOtherSamples`, the camera test of `tests/test_scriptmodule.cpp`, the `MotionBlur` class of
  `tests/gui/test_curvy_cameras.py`.

### EX-34 Float renderer: Blend2D's float backend on the CPU (rewritten 2026-12-31)

The owner's Blend2D (`blend2d_gpu_port`, `master`, which has merged `float_backend`) draws on the CPU into
`BL_FORMAT_PRGB128F`: four 32-bit floats, premultiplied RGBA, its own C++ pipeline (no JIT), analytic coverage. Its design
(`docs/design-proposal-float-backend.md` there) blends the numbers it is given with no colour conversion, keeps RGB above 1 and
clamps only alpha; gradient stops stay 16-bit (HDR stops later, its F8). About 1.4x to 3.6x the time of 8-bit with JIT, 1.7x with
8 threads. CQ-12 lets newui build with it (`NEWUI_BLEND2D_DIR`) and defines `NEWUI_BLEND2D_FLOAT` when it has the float format.
This step replaces stage 1 of the pipeline (section 2a) for renders; nothing after stage 1 changes.

- **Building with it:** curvy builds both ways. With `NEWUI_BLEND2D_FLOAT` the float path is compiled; without it (the vendored
  Blend2D) everything is as now and the float settings are hidden. The fork must carry newui's PNG checksum fix (`db32554`); check it
  first and say so.
- **Drawing in float:** the render node draws each plane (or everything, in one pass) into a `PRGB128F` `BLImage`, with the same
  painter code as the 8-bit render (one painter, two targets). Colours are passed **sRGB-encoded** (the numbers the canvas uses), so the
  backend's blending matches the 8-bit renderer, the canvas and the exports (section 2a's rule). Stage 2 then turns the float picture
  into linear float with the sRGB curve, with no 8-bit step. The float `RenderResult`'s `readFloatPixels` is that picture; its
  `readPixels` the 8-bit version.
- **Light above white per shape:** fills and strokes get `intensity` (stops, 0 by default, keyable): the colour's linear value times
  `2^intensity`, passed through the **extended** sRGB curve (above 1 continued, as scRGB does), so the backend keeps it. The 8-bit
  renderer clamps it (as now for brightness above 1 before planes). Python `Fill.intensity`, `Stroke.intensity`.
- **Choosing:** a render node setting `renderer` (8-bit / Float, Float by default when built with it) and the same in Settings for
  Camera view and the Preview panel (8-bit by default there, for speed while drawing; Float when the view settles, as effects do at
  half size). The CLI's `--renderer 8bit|float`.
- **The comparison test:** the test documents rendered both ways agree within 2 levels in 8-bit (the float backend's coverage is
  analytic, so edges differ slightly, by design); gradients within their 16-bit stops; a shape with `intensity` 2 is 4 times as bright
  in linear in EXR, and clamps in PNG.
- **Speed:** a frame of the test documents and the OXI manual's first page timed both ways, threads on; recorded here.
- Later: the GPU float target (D3D12; the fork's D1 says it is a separate project), HDR gradient stops (the fork's F8), effects on
  the GPU.

**As built (2026-12-31).**

- **The fork's checksum fix:** `master` carries newui's version of it (newui `db32554`) since `07da204`; before that it had a form of its own.
  With MSVC 19.51 no checksum of 27,000 was wrong, with the fix or without it, so this machine does not show the bug; 19.52, which has it, is
  not here and was not tried.
- **Building:** `docs/building.md` (a personal preset, AsmJit at `c5e044a`). The fork and that AsmJit ask for C++20 of everything that links
  them, which newui's code does not compile as; newui's `CMakeLists.txt` takes that request away.
- **Drawing:** `RenderNode` draws in `RenderPixels::Bits8` or `Float`; `ArtworkPainter` is one painter for both and `styleFor` hands the colour
  over as the target takes it. `BlendRenderResult` holds either picture. Effect layers, planes, splats (jitnodes `renderSplatsFloat`), lights'
  cover and motion blur's moments follow the target. The canvas is always 8-bit. A float picture is limited to 2 GB (about 11500 x 11500);
  a larger one stops the render with a message.
- **Intensity:** the parameter `intensity` of the fill and stroke nodes, -10 to 10 stops. Python has no `Fill` or `Stroke` classes, so it is
  `set_fill(..., intensity=)`, `set_stroke(..., intensity=)`, `fill_intensity(node)`, `stroke_intensity(node)` and the node's own parameter.
  SVG and PDF get the clamped colour.
- **Choosing:** the render node's `renderer` (Float by default, also in a document saved before); Settings > Appearance > **Camera view and
  Preview**: "8-bit" or Float when the view settles (`viewRenderer`), and the **default is Float when it settles**, not 8-bit: nothing is slower
  while drawing or scrubbing, and the settled view shows what a render gives. The views are never float when the render node says 8-bit.
  `EffectsController` switches, 200 ms after the last change. The owner agreed on 2026-12-31: float by default through the camera and in the
  Preview, with 8-bit as the choice to step down to; 8-bit on the canvas without the camera.
- **Scripts and threads:** the GUI tests showed that `Artboard`, `Camera`, `Text`, `Path`, `Image`, `Light`, `Symbol`, `Instance` and the metadata
  classes of the Python module edited the document on the script's own thread (they were missing from the `guardClass` list, so since they were
  made); the timer that settles the views refused that. They go through the main thread now, as `Document` and `Object` always did. After a script the
  Preview is drawn again too, and both views ask the render node anew (`node['renderer'] = 0` is no graph change).
- **The comparison:** away from outlines no pixel of any document is more than 2 levels off (`tests/data/largeDocument.curvy`, the nine samples,
  a generated DG-57 drawing of 1600 objects; also cameras, planes, blend modes, effects, motion blur and instances). **On curved outlines the
  2 levels do not hold**: up to 51 levels in a pixel, in 0 to 4% of a picture's pixels. The fork flattens curves 20 times and simplifies strokes 50 times
  finer for floats (0.01 for 0.2, 0.001 for 0.05). Told to do both alike, at most 0.05% of the pixels are off, by 5 levels at most. Against
  outlines drawn 8 times as large and averaged the float ones are the closer (`randomjunk`: 0.6 to 2.1 levels off on average, 8-bit 4.4 to 7.9), so the 8-bit
  renderer was left as it is.
- **Gradients:** curvy has no gradient fills, so there was nothing to compare.
- **Speed:** milliseconds, the median of 9 frames at 2 pixels a point, `RendererSpeed.DISABLED_bothWays`. "Draw" is the picture, "linear" the step
  to linear light for effects and EXR (stage 2). The 8-bit renderer uses 4 threads from 1000 primitives on, the float one always (without them it
  was 3 to 5 times as slow as 8-bit on the small documents); the pixels do not depend on it.

  | Document | Pixels | Shapes | Draw 8-bit | Draw float | | Linear 8-bit | Linear float |
  |---|---|---|---|---|---|---|---|
  | largeDocument | 3840 x 2160 | 7500 | 28.3 | 39.9 | 1.4x | 43.0 | 101.1 |
  | perf2 | 2160 x 2160 | 23 | 6.2 | 9.5 | 1.5x | 24.0 | 30.7 |
  | randomjunk | 2160 x 2160 | 11 | 5.7 | 9.4 | 1.6x | 23.9 | 31.4 |
  | DG-57's large document | 4000 x 4000 | 22200 | 51.4 | 73.1 | 1.4x | 78.5 | 187.7 |
  | OXI manual, first page | 1191 x 1684 | 800 | 4.9 | 5.7 | 1.2x | 10.7 | 13.6 |

  jitnodes' `FloatImage` conversion now reuses the last pixel's result in a run of one colour: 2 to 4.7 times faster on these.
- Tests: `tests/test_floatrenderer.cpp`, `ManyShapes.lookTheSameInTheFloatRenderer`, `tests/gui/test_curvy_floatrenderer.py`.

### Later (not in this plan's steps)

- **Vector bokeh**: a node that scatters shapes on bright points (the owner's optional idea): after EX-31, if the image bokeh is not
  enough.
- **Planes as EXR layers** (AN-09, deferred): EX-30's plane pictures are what it needs.
- The export card (EX-24) gets an Effects switch once it exists.
- GPU effects (compute shaders), after EX-34.

## 5. Order

EX-27 (chain) → EX-29 (bloom, grain) → EX-30 (planes, haze, brightness) → EX-31 (depth of field, bokeh) → EX-32 (lights, flare) →
EX-33 (motion blur). EX-31 needs EX-30; EX-32 needs EX-30 for its cover test; EX-33 stands alone after EX-27 and may go earlier;
EX-34 (float GPU renderer) any time after EX-27.

## 6. Decisions (owner, 2026-12-24: all as recommended, 2 as changed)

1. **Lens, haze and shutter on the camera; finishing effects as image nodes after the render.** The alternative is everything as image
   nodes, which then need a depth picture and sub-frames from the render node and still cannot blur a near plane's edges correctly.
   Recommended: the split.
2. **A float renderer is the goal** (owner): on the GPU Blend2D, whose float targets make it a step rather than a new rasteriser
   (EX-34). Until then, and wherever there is no GPU, light above white comes from layer brightness (EX-30) and lights (EX-32);
   highlight boost stays as an option, off by default. The CPU Blend2D has 8-bit formats only, so a float CPU renderer is not planned.
3. **The Effects list** (in a panel of its own since EX-27; first meant for a Camera panel) mirrors the chain in the graph (the graph stays the truth). Alternative: only the node graph.
   Recommended: the list, with a mockup first.
4. **Camera view shows effects by default, at half size while scrubbing or playing**, full size when it settles, with the Effects toggle
   to turn them off. Recommended: yes.
5. **FFT for bokeh:** vendor `pocketfft` (header only, BSD-3, well tested) or write a small one. Recommended: pocketfft.
6. **A light object** for flares, rather than tying a flare to any object's centre. A light can be keyed, parented, hidden behind
   artwork and reused by several flares. Recommended: the light.
7. **Motion blur by sub-frames** (every motion, correct, `samples` times the cost) rather than camera motion only (a cheap smear from the
   camera's movement). Recommended: sub-frames.

## 7. Not in this plan

Effects on single layers or shapes (drop shadow, blur on one object, those are appearance work), masks and mattes, a float CPU
renderer, filters for imported bitmaps.

## 8. Tracker

- EX-27 (existing row): "Image chain: image display node, Effects panel, colour grade, vignette".
- New: EX-29 bloom, grain, chromatic aberration, highlight boost; EX-30 plane rendering, haze and brightness; EX-31 depth of field and
  bokeh; EX-32 lights and lens flare; EX-33 motion blur; EX-34 float renderer on the GPU Blend2D. Ids checked with `nextId` on 2026-12-24 (EX-29 is next).
- The notes of EX-27 keep the owner's asks (lens flare, bokeh, rack focus, vector bokeh optional).
