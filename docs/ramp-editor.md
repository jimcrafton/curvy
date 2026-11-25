# Ramp editor

How a ramp parameter (jitnodes `Ramp`, see `3rdparty/jitnodes/docs/ramps.md`) is edited in the Node panel. Mockups: `docs/mockups/rampEditor.html` (whole
design) and `docs/mockups/rampEditorCard.html` (the card, converted to `Resources/rampEditor.newui` with the `html-mockup-to-newui` skill).

## For the user

Select a node with a ramp parameter (`remap`, an `oscillator` set to the `ramp` waveform). Its **ramp** row is the first row of the Node panel: a
thumbnail of the curve and the ramp's text. Type a ramp into the text and press Enter to store it (one undo step; text that is not a ramp is
refused with the parser's message). Click the thumbnail to open the editor card (a floating box at the top right of the canvas, like the colour
card; click the thumbnail again, the close button or another node to close it).

In the card: drag a point to move it (it stays between its neighbours; hold Shift to let it sit on one, which makes a step), press on the curve to add a
point there, right-click a point to remove it (the last two stay). The selected point is amber; its position, value and the interpolation to the next
point are fields below the curve. Add puts a point halfway to the next one, Delete (or the Delete / Backspace key with the curve focused) removes the selected one, Preset replaces the curve, Reset goes
back to the ramp the card opened with, and the TEXT field edits the whole ramp as text. Every change applies to the node as it is made; a drag, a
typed value or a button is one undo step.

## Code map

| Piece | Where |
|---|---|
| `RampModel`: the points kept sorted, the selection, move / add / remove / presets, text in and out. No UI, no document; the rules live here | `include/curvy/rampmodel.h`, `src/rampmodel.cpp` |
| `RampPainter` (grid, curve, points), `RampThumbView` (the picture in the row), `RampCurveView` (the editable curve; announces a gesture as started / changed / finished) | `include/curvy/rampcurveview.h`, `src/rampcurveview.cpp` |
| `RampEditorCard`: loads `Resources/rampEditor.newui`, wires the controls to one `RampModel`, announces the ramp text | `include/curvy/rampeditorcard.h`, `src/rampeditorcard.cpp` |
| `NodePanel`: ramp entries (`Entry::ramp`, first in the list), the thumbnail, `toggleRampEditor`, `commitRamp`; `GraphDocument::setGraphStringLive` for the live edits | `nodepanel.h/.cpp`, `graphdocument.h/.cpp` |
| Tests | `tests/test_rampmodel.cpp`, `tests/test_rampeditor.cpp`, GUI `tests/gui/test_curvy_rampeditor.py` |

## Differences from the mockup

- The row is one line tall (the Node panel's rows are fixed at 24 px): thumbnail, "N pts", an Edit button (opens the card like the thumbnail) and the text.
- The card has no live-data ghost line (the mockup marks it optional).
- The card writes the ramp in the ramp's own text form (`0 0 linear, 1 1 linear`); a text typed in the row is kept as typed.

## Not done

- A ramp parameter of an asset's inner node is edited by entering the asset; promoted asset parameters are floats only (jitnodes limit).
- Python: ramps are plain strings (`node.ramp = "..."`, `jitnodes.Ramp`), so there is no separate wrapper for `RampModel`.
