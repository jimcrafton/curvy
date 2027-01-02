# Hand tests

What only a person can check. About 20 minutes in all, without check 1 (put off) and Acrobat if it is not installed. Write
"passed" or "problem: ..." with the date after **Result**; the row id says which tracker row a problem belongs to.

## Typing (5 minutes)

**1. A real input method** (TX-06). Needs a language pack: Windows Settings, Time & language, Language & region, Add a language (Chinese
Simplified with Pinyin, Japanese, Korean). Do it for each one that is installed.
1. Choose the input method with Win+Space. Pick the Text tool, click on the canvas and type `nihao` (Pinyin), `nihon` (Japanese), or
   `gksrmf` (Korean, gives 한글).
2. Look for: what is composed shows underlined in the text itself; the list of candidates is beside the line, not over it.
3. Choose a candidate. The text is there once. Ctrl+Z takes the whole word back in one step.
4. Do the same in the name field of the Node panel. Start to compose and click elsewhere: what was composed stays.
5. Click the canvas, with the input method still on, and press V, then P: the tools change, nothing is composed.

Result: put off by the owner, 2026-12-29: no input method is installed. Not on the to-do list.

**2. Colour emoji and CJK in labels** (TX-08).
1. Name a layer `日本語 한국어 😀👍🏽` (Win+. gives the emoji).
2. Look for: every character is drawn, no empty boxes; the emoji are in colour in the Outline, the Node panel and the graph.

Result: passed, 2026-12-29 (seen in the Outline), after a first try the same day showed the emoji as outlines, with the skin tone of 👍🏽 as
a hatched square beside the hand (fixed by TX-20).

## Pictures and fonts (5 minutes)

**3. Dragging pictures in** (DG-53).
1. Drag a PNG and a JPEG together from Explorer onto the canvas. Then drag a picture out of a web page in a browser.
2. Look for: each lands where it is dropped, the right way up; Ctrl+Z takes the drop back in one step; a photo taken in portrait stands
   upright.

Result: passed, 2026-12-29.

**4. A linked picture whose file is moved** (DG-53).
1. Place a picture with the Import ring's Linked picture (K). Picture (P) and dropping a file embed it: there is no file to lose then,
   and no Relink. With the image selected the Node panel says "linked".
2. Save, close. Rename the picture's file in Explorer. Open the document.
3. Look for: the picture is marked as missing. Select it: the Node panel says "The file is missing", with Relink beside it (the button is
   only there then). Press it and choose the renamed file: it comes back in the same place and size. Two images linked to the same file
   come back together.

Result: passed, 2026-12-29 (a crossed box while the file was missing, and Relink brought the picture back). The owner's wish from it, a
double-click on the Outline's mark to relink, is DG-58.

**5. A font that is not installed** (TX-11, TX-14).
1. Open `docs/samples/missingFont.curvy`: two texts in "Curvy Missing Sans", which nobody has, and one in Georgia.
2. Look for: the text shows in another font and is marked; the Document panel's Fonts tab lists the font as missing.
3. Press Replace there and choose a font: every text with the missing font changes; one Ctrl+Z puts them back.

Result: passed, 2026-12-29: the texts show in another font, and Replace works. A problem on the way: the font card's list had no scroll bar, and one notch of the
wheel went to its end (fixed by TX-21).

## Pen tablet (3 minutes)

**6. Pressure** (PI-08).
1. Draw a stroke with the Paintbrush, light to heavy, then one with the mouse.
2. Look for: the pen's stroke swells smoothly, without a blob at its start or end; the mouse's does not change with pressure.

Result:

**7. The eraser end** (PI-26). In Settings the pen's eraser end is set to Erase.
1. Choose Direct Select, click a path and touch one of its points with the pen's eraser end. Then the same with the Pen tool.
2. Look for: only that point goes, and Ctrl+Z brings it back.

Result:

## Files (6 minutes)

**8. Recovery after a crash** (DG-19).
1. In Settings set Autosave to 1 minute. Open a saved document, draw something, do not save, and wait two minutes. End curvy.exe in Task Manager (Details, End task).
2. Start curvy again. Look for: it asks whether to recover; Yes brings the drawing back, titled "(recovered)" and unsaved.
3. Do it once more and answer No: the old document is as it was saved and the question does not come again.

Result: passed, both answers, 2026-12-29.

**9. Exported PDF and SVG in other programs** (FF-10, FF-06, DG-54, TX-16).
1. Export one document with a text, a picture, a thick dashed line and a half-transparent shape as PDF and as SVG.
2. Open the PDF in Acrobat and in a browser, the SVG in a browser and in Inkscape. Print the PDF once (Microsoft Print to PDF will do).
3. Look for: the same picture as in curvy in each; no warning on opening; the PDF's text is outlines and cannot be
   selected (that is so on purpose); nothing is cut off at the edges of the
   printed page.

Result: passed, 2026-12-29, but for printing (no printer; Microsoft Print to PDF not tried).

## Now and then (1 minute)

**10. Crash dumps** (EX-36).
1. Open `%LOCALAPPDATA%\CrashDumps` in Explorer (the folder is made by the first crash; without one there is no folder).
2. Look for files named `curvy.exe.*.dmp`. If there is one, note its date and what you were doing, and do not build curvy again before it
   has been looked at: the dump needs the build that made it.

Result:

**11. Autosave before a file dialog** (CQ-14).
1. Open your largest drawing, change something and press Ctrl+O.
2. Look for: the Open dialog comes as quickly as ever. Cancel it and press Ctrl+O again: no difference.

Result:

**12. The grid** (TC-20).
1. Press Ctrl+' in a drawing, then zoom in and out. Press Ctrl+Shift+' and drag a shape.
2. Look for: the grid is easy to see on white and on dark artwork but not in the way; far out it thins instead of turning grey; the shape
   settles on its lines with the label "grid".

Result:

**13. The float renderer** (EX-34; the build of `docs/building.md`).
1. Open a drawing with a camera, switch Camera view on and scrub, then draw a shape.
2. Look for: scrubbing and drawing as smooth as before; the picture hardly changes when it settles (curved outlines get a little smoother).
3. Give a fill `intensity` 2 in the Node panel and add Bloom: it glows more than the same shape at 0.

Result:

**14. Gradients** (PN-11).
1. Draw a shape, pick its Fill node in the graph view and choose Linear in the Node panel. Add, drag and recolour stops, then try Radial,
   the angle and the spread.
2. Look for: the bar and its markers are easy to hit and read in the dark and the light theme, and the shape follows a drag without lag.
3. Export it as PDF and SVG and open both in the programs you use.

Result:

**15. Gradients on the canvas** (PN-12).
1. Press G and drag on a shape with the pen and with the mouse. Move the ends and the stops, add one on the line, drag one away.
2. Save the gradient as a swatch on the colour card, link it in the Swatches tab, use it on two more shapes and change it.
3. With several shapes selected, switch "One gradient across all shapes" on and off.
4. Look for: the handles are easy to hit with the pen and to see on light and dark artwork; the card does not feel crowded.

Result:

**16. Gradients in imports** (PN-13).
1. Open a few of your own SVG and PDF files with gradients (Illustrator, Inkscape, Affinity), next to the program that made them.
2. Look for: the same colours in the same places, also on strokes, text and turned shapes; the import message names only what really looks different.
3. Pick a shape and press G: the gradient's handles are where its colours are.

Result:

**17. Point gradients** (PN-07).
1. Choose the point gradient on the colour card, press G and arrange four or five points on a large shape: dragging feels immediate, also with a
   small reach and zoomed in.
2. Play an animation with keyed points: the colours flow without steps.
3. Open an SVG and a PDF export in Illustrator, Inkscape or Affinity: fills, strokes and texts look as on the canvas.

Result:

**18. Conic gradients and gradients on text** (PN-14).
1. Choose the conic gradient on the colour card, press G: drag the end round the centre, drag stops round the ring past each other, add one on the ring.
   The handles are easy to tell apart and to catch with the pen.
2. Give a text a gradient and set `perLetter` to Each letter in the Node panel; animate its colour with a text animator and play it.
3. Open a PDF export with a conic gradient in Acrobat, Illustrator or Affinity: no thin lines between the triangles, sharp where the turn closes.

Result:

**19. The export check** (PN-17).
1. Export a drawing of your own with conic or point gradients to SVG. The list names the objects as you know them, and Show on canvas goes to the right one,
   also for one in a group, in a symbol and far outside the view.
2. Export it with 72 and with 600 pixels to the inch and open both in a browser, zoomed in: the difference is clear.
3. Look for: the words say what happens without reading twice; the question does not get in the way when you export often.

Result:

**20. Function paints** (PN-15).
1. Select a shape's Fill node, choose Function in the Node panel and write a program, such as `Cd.x = sin(x * 30) * 0.5 + 0.5; Cd.y = y; Cd.z = a;`. Key
   `functionA` and play it. Zoom far in on a large shape: it stays sharp, and panning stays smooth.
2. Write `Cd.x = min(x < 0.5, y);`: the line under the code and the triangle on the node in the graph are easy to see and to understand.
3. Export shapes with function paints, one with a changing alpha, to PDF and open it in Edge, Acrobat or Illustrator: the same as on the canvas.

Result:

**21. Shared points and mesh outlines** (DG-61).
1. Run the sample script `pythonNodeNetwork`, press A and drag the middle with the pen: it feels like one point, and the card says "1 point selected".
2. Make Path, then add, convert and delete points with the Pen near the middle: what stays together and what comes apart is what you expect.
3. In the sample's code, replace the three lines by `geo.add_indexed_primitive([0, 1, 2, 0, 2, 3], kind=jitnodes.PrimKind.triangles)`: the grey outline
   is easy to see on a light and a dark page, and it is clear that the mesh is not rendered.

Result:
