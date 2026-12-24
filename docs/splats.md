# Splats: jitnodes point sprites in curvy

curvy draws the soft point sprites of jitnodes' `render` node (the look of jitnodes' FX examples: nebulas, glows, particle
clouds) as part of the artwork. Built 2026-12-20 to port `nebula.json` and `dnaWave.json` from `3rdparty/jitnodes/examples/graphs`.

## How it works

- A jitnodes `render` node passes its geometry through and writes its settings as detail values (`render.enabled`, `render.additive`,
  `render.exposure`, `render.gamma`, `render.bloom`, `render.bloomRadius`, ...). Merges keep the details of their first input that
  has them, so the settings reach curvy's render node through the group, layer and root merges.
- `ArtworkPainter::paint` (`src/document/artworkpainter.cpp`) draws the shapes as before, then, when the geometry carries
  `render.enabled` and a point attribute `radius`, draws every point with a radius as a sprite with jitnodes' `renderSplats`
  (`geo/raster.h`): colour `Cd.x/y/z`, `alpha`, `softness`, `aspect`, `shape`, as in jitnodes. Points with a radius but no render node
  upstream are not drawn.
- The sprites are drawn for the page's pixels inside the target only, in page coordinates (`RenderSettings::yDown`), with no background
  (`RenderSettings::transparent`: premultiplied, coverage as alpha), and composited clipped to the page: additive sprites with a plus
  operator (they light up what is below them), the others source over.
- Exposure, gamma and bloom come from the render node. `bloomRadius` is read as page points (scaled by the zoom), so the glow keeps its
  size at every zoom. The render node's own size, view window (`viewCx`, `viewCy`, `viewWidth`) and background are not used: the page
  is the window.
- The document's graph cooks on one thread; the sprites are drawn on a pool of their own (`splatPool`, up to 8 threads) that every
  renderer shares.

## Limits (as built)

- Sprites are drawn over all the shapes of the picture, whatever their place in the layer order.
- A group's opacity and blend, and the faded look of isolation mode, do not apply to sprites.
- The proxy renderer (`ProxyRenderNode`) draws outlines only and skips sprites.
- A point's `radius` is in page points: an object's transform moves and scales the points but not their radius. A camera scales the radius
  with the layer's depth, but not the bloom.
- Cost: a redraw of `dnaWave` (1.9 million points) at 1400 px takes about 630 ms, `nebula` (646 000 points) about 115 ms; the same as
  jitnodes itself (`Splats.DISABLED_howLongASampleTakesToDraw`).

## The ported samples

`Resources/samples/nebula.curvy` and `dnaWave.curvy` are written by `Splats.DISABLED_writeThePortedSamples` (`tests/test_splats.cpp`)
from the jitnodes graphs: a page the size of the render node's picture in its background colour, one layer, one group holding a copy of
the graph, and after the graph's display node a wrangle `fitToPage` that maps the render node's view window onto the page (y flipped,
`radius` scaled with it). Rerun it after the jitnodes graphs change:

```
out/build/x64-release/curvyTests.exe --gtest_also_run_disabled_tests --gtest_filter=Splats.DISABLED_writeThePortedSamples
```

It writes each file's thumbnail too, and removes the `.bak` the save leaves.
