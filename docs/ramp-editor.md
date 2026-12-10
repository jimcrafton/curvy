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
| `RampModel` (a `newui::Model`): the points kept sorted, the selection, move / add / remove / presets, text in and out (`load` replaces everything). Every change, the selection included, fires `onChanged` once; not copyable (assigning would drop the subscribers). No UI, no document; the rules live here | `include/curvy/ui/swatches/rampmodel.h`, `src/ui/swatches/rampmodel.cpp` |
| `ramppainter` (grid, curve, points), `RampThumbView` (the picture in the row; owns its model), `RampCurveView` (the editable curve, given the card's model; announces a user's gesture as started / changed / finished). Both repaint on the model's `onChanged` | `include/curvy/ui/swatches/rampcurveview.h`, `src/ui/swatches/rampcurveview.cpp` |
| `RampEditorCard`: loads `Resources/rampEditor.newui`, owns one `RampModel` and refreshes its fields on its `onChanged`; announces the ramp text only for changes made with its own controls (not for `showText`, undo or a script) | `include/curvy/ui/swatches/rampeditorcard.h`, `src/ui/swatches/rampeditorcard.cpp` |
| `NodePanel`: ramp entries (`Entry::kind` from `Node::paramKind`, first in the list; only a `scalar` row drags by its caption or has a slider), the thumbnail, `toggleRampEditor`, `commitRamp`; `GraphDocument::setGraphStringLive` for the live edits | `nodepanel.h/.cpp`, `graphdocument.h/.cpp` |
| Tests | `tests/test_rampmodel.cpp`, `tests/test_rampeditor.cpp`, GUI `tests/gui/test_curvy_rampeditor.py` |

## Differences from the mockup

- The row is one line tall (the Node panel's rows are fixed at 24 px): thumbnail, "N pts", an Edit button (opens the card like the thumbnail) and the text.
- Live-data ghost (built 2026-11-26): for a `remap` node the card draws faint dots on the curve for the input attribute of the last stroke wired into it (at most about 200 samples) and a vertical line at the stroke's last value, positions as `(value - inMin) / (inMax - inMin)`. `NodePanel::rampGhost` reads the data (the cooked input), `RampEditorCard::setGhost` / `RampCurveView::setGhost` hold it, `ramppainter::paintGhost` paints it. It refreshes when the card opens and whenever the panel re-shows the node; other nodes (an `oscillator` ramp waveform) have none.
- The card writes the ramp in the ramp's own text form (`0 0 linear, 1 1 linear`); a text typed in the row is kept as typed.

## Not done

- Nothing else outstanding for promotion (see "Promoting a ramp").

## Promoting a ramp

A ramp row of a node inside a subnet has a **Promote** button: the subnet gets a ramp with the same curve (same name, numbered when taken) and
the row's text becomes `parent.<name>`, as one undo step (`GraphDocument::promoteRamp`; Python `doc.promote_ramp(node, name)`). A following
row shows the followed curve and its editor is disabled; edit the curve on the subnet or asset node. An asset's properties can also declare
one: a ramp's text typed as a parameter's Default makes it a ramp parameter.
- Python: ramps are plain strings (`node.ramp = "..."`, `jitnodes.Ramp`), so there is no separate wrapper for `RampModel`.
