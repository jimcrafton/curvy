# Text plan (TX-11 to TX-17)

Status: **decided 2026-12-26** (section 6, all as recommended). Written against curvy `v2` at `c17ffbc`, newui `fe1c376`. A
working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session. Tracker rows TX-11 to
TX-17 (section 8); PI-03 ("Text tool and fonts") and the Text part of PN-01 are this plan.

## 1. What there is

- **The foundations are in:** typing any character (TX-05), input methods composed in place (TX-06), UTF-8 file names (TX-07), font
  fallback for Blend2D text with outlines (`newui/font.h`: `fillText`, `textWidth`, `addTextOutlines`, `fontRuns`, TX-08).
- **The design is mocked:** `docs/mockups/text.html` (the owner's; its "How it works" and "What this means for the graph" lists are part
  of this plan) and, for scrubbing, **`docs/mockups/scrub2.html`**, whose word "Curvy" has two parts: the **gaps between the letters**
  (an amber line at the gap; keys for spacing, height, baseline) and **the letters** (height, hue, opacity). Hovering a part shows its key
  chips before any key is held. That is the HUD curvy built (`Resources/scrubs.json5`, `ScrubSet`, `ScrubParts`, `selectscrub.cpp`,
  docs/scrub-designer-plan.md), which has outline and fill parts today; text adds two.
- **v1 had text** (point and area text, alignment, tracking, leading, bold and italic, text on a path, text stretched between two
  paths, convert to outlines). Its code is in git history at `84b92ee^`: `src/textoutline.cpp`, `src/textwarp.cpp` (path and envelope
  warps, worth reusing), `src/texttool.cpp`, `src/textpanel.cpp`, `src/documenttextpath.cpp`.
- **Today:** no Text node. SVG import skips `<text>` (tallied "curvy has no text yet"); PDF import makes outlines from embedded fonts
  (`fontprogram.cpp`, EX-08 and EX-14 code) and drops runs in fonts it cannot read.
- **Watch out (TX-06):** a view that takes text through `onKeyPress` gets no input method. Editing on the canvas must go through newui's
  text input (`TextComposition`), not raw key presses.

## 2. The model

- **A text object is a shape object** (ObjectNode, tag shape) whose network is **Text › Glyphs › Fill** (and Stroke if wanted), as the
  mockup has it:
  - **Text** (`curvyText`): the string (UTF-8), font family and face (or weight and italic, or variable axes), size, tracking, leading,
    alignment, auto kern (metrics or off), pair kerning overrides, the kind (point, area with a box, path with a path input). It shapes
    and lays out and outputs **one point per glyph**, with attributes: glyph id, font face, size, advance, character index, word, line,
    `kern`, `shift` (baseline), `rotate`, `scale`, `opacity`.
  - **Glyphs** (`curvyGlyphs`): puts each glyph's outline at its point, applying those attributes, one primitive per glyph.
  - So **anything between them is ordinary attribute work**: a wave on `shift`, random `rotate`, the text animator of TX-17. Hand-set
    kerning is an attribute too (the mockup: "in the same spirit as the pen's pressure attribute").
- **Exports work from the first step**: Glyphs gives geometry, so SVG, PDF and PNG draw the outlines with no text code in the writers.
  Live text in SVG is TX-16.
- **Fonts are document resources**: a text keeps its font's name; a font that is missing renders with a substitute, marked, until it is
  replaced (the mockup's Replace). Shaping and outlines go through newui (`fontRuns`, `addTextOutlines`), so fallback (TX-08) holds in
  documents as in the UI.
- **Text on a path** is the same Text node with a path input (a link to another shape's path, like the `ch()` links of AN-21 and the
  pathLinks of paste): the text follows when the path is edited or animated; the text never owns the curve.

## 3. Rules

- All text parameters are ordinary, keyable parameters (the string as hold keys), with undo, copy and paste, Python.
- Layout is cached: shaping per (string, font, size, features), outlines per (face, glyph id); a change of colour never reshapes.
- One measure for drawing and editing: the caret, the selection, hit testing and the drawn glyphs come from the same layout.
- Editing on the canvas takes text only through newui's text input (input methods, TX-06), never raw key presses.
- UI classes are views; no Win32 in curvy (checkNoWin32).
- Keys follow the shell's rules: tool keys are taps; hold-key scrubs act on the part under the pointer (or the selection), along the
  scrub axis of the Scrubbing settings (sideways by default, as in scrub2.html), release commits one step, Shift snaps, Esc puts it back.

## 4. Steps

### TX-11 Text and Glyphs nodes, point text

- `curvyText` and `curvyGlyphs` as in section 2, point text only (lines by `\n`), alignment left / centre / right, tracking, leading,
  auto kern; fallback fonts for characters the font lacks.
- **First, a check of Blend2D's shaping** (`BLFont::shape`): pair kerning (GPOS and `kern`), standard ligatures (fi, fl), combining marks,
  CJK. Write the result in the As built; it decides whether HarfBuzz comes in now or with right-to-left (decision 2).
- A text shape type for `curvy.shape_types()` and the node browser (Shapes); `Layer.add_text(text, x, y, font=, size=)` and a `Text`
  object in Python; save and load; hit testing and bounds as for any shape.
- Missing font: renders with a substitute; the object is marked (Outline badge, hint), and `Document.missing_fonts()` lists them.

**Shaping check (2026-12-26): Blend2D fails for Latin. The owner chose HarfBuzz for the text of documents (decision 2); controls stay on
Blend2D, and right-to-left order stays with TX-09.** `BLFont::shape`
on 14 installed fonts at 1000 px, compared with DirectWrite; asking for `kern` and `liga` explicitly changes nothing.

- **Pair kerning: fails.** DirectWrite kerns "AV", "To" and "Ty" in 10 of the fonts, and Blend2D matches it in none. "AV" (Blend2D,
  DirectWrite): Segoe UI 1266, 1198; Georgia 1357, 1337; Arial 1334, 1260; Times New Roman 1444, 1315; in these four Blend2D moves nothing.
  Verdana is kerned by the wrong amount (1408, 1338; unkerned 1437). The other four (Consolas, Tahoma, Trebuchet MS, Bahnschrift) are not
  kerned by DirectWrite either.
- **Ligatures (fi): fail** in Calibri, Constantia, Candara and Corbel (two glyphs, DirectWrite makes one). Palatino Linotype works. Segoe UI,
  Georgia, Arial, Times New Roman and Verdana have no Latin `liga`, so none is expected. Cambria was not checked: newui does not find it by that name.
- **Combining marks (e + U+0301): not reliable.** The mark is a glyph of its own and is never placed by the font's mark table. In Segoe UI and
  Georgia it also takes its full width (791 against 523 for é in Segoe UI).
- **CJK and emoji: work** through newui's `fontRuns` (中文 and 日本語 in Yu Gothic UI, 😀 in Segoe UI Emoji), with outlines and no missing glyph.
- Likely cause for ligatures: the fonts that fail keep them in extension lookups (GSUB type 7), the one that works does not. Kerning also fails
  in Georgia and Palatino, which have plain pair lookups, so that is not the whole reason there.

**As built (2026-12-26).**

- **newui** (`newui/textshaping.h`): `shapeLine(font, utf8, options)` shapes a line with HarfBuzz on every platform, with the fallback faces of
  TX-08 (`detail::fontRanges`, shared with `fontRuns`) and a run per script; each glyph knows its character (code point). HarfBuzz and SheenBidi
  are compiled into the newui library on Windows and the Mac too. Kerning now matches DirectWrite ("AV" at 1000 px: Segoe UI 1198, Georgia 1337,
  Verdana 1338). A right-to-left word is shaped and joined, but words are not reordered (TX-09). Fonts of a collection file are found by
  their own names (Cambria, Cambria Math); before, only "Cambria & Cambria Math" was.
- **Text** (`curvyText`): `text`, `font`, `kerning`, `x`, `y`, `size`, `bold`, `italic`, `tracking`, `leading`, `align`, `autoKern`, `kind` (Point only).
  Bold and italic look for the family's own face and fall back to the nearest one there is. Ligatures are off while tracking is not 0, and tracking is
  not added after a line's last letter.
- **Attributes**: `glyph`, `font` (text), `size`, `advance`, `character`, `word`, `line`, `kern`, `shift`, `rotate`, `scale`, `opacity`. `kern` is the space
  before a glyph in 1/1000 em, as the mockup numbers its pairs; the Glyphs node moves the rest of the line by it and realigns the line, so a node
  between the two may change it. `rotate` and `scale` are about the middle of the advance on the baseline; `shift` is up.
- **Glyphs** (`curvyGlyphs`): **a shape per glyph, not a primitive**: a letter with a counter is two primitives with one key (`...#g3`), or its hole would
  fill. `opacity` goes to the primitives as `glyph.opacity`, which fills and strokes multiply their own by.
- **Caches**: a shaped line is kept per string, face, kerning and ligatures and scaled to any size, so animating the size does not shape again.
- An Inside marquee takes a text only when all its letters are inside (`ShapeGeometry::keysInRegion`).
- **Node browser and rings**: Shapes has Text (T) and Glyphs (G). Text comes with its Glyphs and Fill; in a layer or group it is a new shape object, its first
  line just below the top edge.
- `doc.to_path` refuses a text (until TX-16, which made it outlines).
- **A click selects the Glyphs node**, as it does the node that made any shape; the text's own values are in the Text node before it (TX-13's panel is for them).
- **Missing font**: the hint is `SketchDocument::missingFontHint`; the Select tool and the command palette say it in place of the object's name.
- **Checks**: curvyTests 2568 pass, 2 skipped; jitnodesTests 420; newui_tests Release and Debug pass but for one load-sensitive idle-task test that passes
  alone, Linux (WSL) 1022 pass, 20 skipped; GUI suite 76 files, 449 tests, 4 skipped, OK. PNG, SVG and PDF of a sample looked right. Not built on the Mac.

### TX-12 The Text tool and editing on the canvas

- **Text tool (T)**: click empty canvas for point text (grows as typed), drag for area text (wraps in the box; justify added; a red +
  marks overflow), click existing text to edit it. Esc or a click elsewhere finishes; text left empty disappears. One undo step per
  editing session. The hint bar and the hover badge say what a click will do ("text on path" over a curve: TX-15).
- **Editing in place**: caret, selection, Shift and Ctrl moves by clusters and words, double-click a word, copy and paste, input methods
  composed in place. newui: a small text-input client interface (caret rectangle, insert, delete, composition) that a view other than
  `TextControl` can implement, so the canvas gets the TX-06 behaviour (decision 5). The composition is drawn in the text's own font on
  the canvas.
- **Select tool (V)**: drag text to move it; area text has handles to resize its box (wrapping again); double-click edits.

**As built (2026-12-26).**

- **newui** (`newui/textinputclient.h`): `TextInputClient` is what the input methods of Windows, Wayland and the Mac talk to: length, text, selection,
  replace, composition marks and a caret's place on the screen. `TextController` is reached through an adapter, and any view may name a client of
  its own (`SubView::setTextInputClient`). `lineBreaks` (`newui/textshaping.h`) says where a line may wrap (UAX #14, libunibreak).
- **Text node**: `kind` Point or Area, `width` and `height` (the box, keyable), `align` has Justify. A paragraph is shaped once and cut into rows; a word
  wider than the box is broken; justify spreads the spaces of every row but a paragraph's last. The box's top left corner is (`x`, `y`) and the first
  line hangs from its top. Rows that do not fit are not drawn.
- **One measure**: `TextCarets` (`textcaret.h`) works on the layout the node draws with, kerning overrides included. What a node between Text and Glyphs
  moves is not followed by the caret.
- **`TextEditor`** (`ui/tools/texteditor.h`, owned by `CanvasInputController`) is the canvas's `TextInputClient`: caret, selection, keys, clipboard, its own undo and
  the drawing. Every change goes into the node at once without an undo step; the end of the session records one, "Add Text" or "Edit Text". Hand-set
  kerning moves along with the letters (`kerningAfterEdit`); an override whose pair is split goes. Since TX-18 the document does this for every change
  of a text (`editTextLive`, `mendAfterString`), so Python's `Text.text` and `set_string` keep the pairs too.
- **`TextTool`** derives from `BoxDragTool`, which now has `finishClick`. A new text is filled with the next fill, or the next stroke's colour when there is no fill, at 48 points.
  A press elsewhere while typing ends the session and starts nothing. The badge beside the pointer says "click to type" or "edit text".
- **Keys while typing**: the canvas counts as text input (`CommandsController::editingText`), so letters, Space, Tab and Delete are not shortcuts; Ctrl+Z and
  Ctrl+Y step within the text. Any command but `text.*` and `view.*` ends the session first (`onBeforeCommand`), so an Undo from the menu undoes all of
  it. A press in a panel ends it too; another window coming to the front does not. Closing or replacing the document ends it before the question about
  unsaved changes (`DocumentsController::onBeforeDiscard`).
- **Select**: a double-click on a text edits it, then Select is current again. The handles of one selected area text resize its box ("Resize Text Box"). **A box
  that is turned, sheared or flipped is scaled instead**, letters and all, like any shape.
- **Python**: `add_text(..., box=(w, h))`, `Text.box`, `Text.overflows`, `align = 'justify'`.
- **Checks**: curvyTests 2606 pass, 2 skipped; jitnodesTests 420; newui_tests Windows Release and Debug pass (the load-sensitive idle-task test alone), Linux
  (WSL) 1028 pass, 20 skipped; GUI suite 77 files, 455 tests, OK (new: `test_curvy_texttool.py`). Not built on the Mac.
- **Not done**: on the Mac, Command and Option with the arrow keys do not move by line and word on the canvas (newui's key map for that is inside its text
  controls). Composing with a real Chinese or Japanese input method was not tried, here as in TX-06: only the calls it makes are tested.

### TX-13 The text HUD: scrub parts, kerning and the text ring

The hold-key HUD of `docs/mockups/scrub2.html` (its text example) with the text keys of `docs/mockups/text.html`, built on curvy's scrub
system:

- **Two new scrub parts for text** (`ScrubParts` and `selectscrub.cpp` know outline and fill today): **gap**, the space between two
  letters under the pointer, and **glyph**, a letter. Hit testing from the layout (section 3). Hovering a gap draws the amber line at it;
  hovering a letter outlines it, as scrub2.html does. Each part shows its key chips on hover, by the hint setting (names, keys only, off).
- **Gap** (as scrub2's "Between characters"): **K** kerning of that pair (the amber line stays, and a label shows the pair and its
  value, `A|V −40`, while scrubbing and for a moment after), **Y** size, **B** baseline shift.
- **Glyph** (scrub2's "Text"): **Y** size, **K** tracking, **L** leading (needs two lines), **E** weight and **N** width (variable fonts
  only, TX-14; a toast otherwise), **hold F** steps through the installed fonts with the text updating; plus the fill's own entries
  (**H** hue, **O** opacity) as for any shape. Shift snaps size to common sizes.
- Entries in `scrubs.json5` (`curvyText`, with `part: "gap"` or `"glyph"`), remappable like the rest; the Scrub designer shows the new
  parts in its preview (a word, as scrub2.html) and its coverage lists.
- **Kerning in the text** (Illustrator's way): with the caret between two letters Alt+←/→ moves the pair by 20/1000 em, Ctrl+Alt five
  times that; with a range selected the same keys track the range. The same amber line and pair label flash at the gap.
- **Kerning view** (a view toggle): a tick on every gap of the selected text; drag a tick sideways to kern that pair.
- **Typography guides** (a view toggle, and shown while scrubbing size or leading): baseline, x-height and cap-height lines from the
  font's own metrics.
- **The node box** for a text (as text.html's HUD panel): font button, style chips (Regular, Bold, Italic, Bold Italic, or the weight),
  auto kern (Metrics / Off), alignment, the kerning overrides list (pair, value, remove; Clear), Convert to outlines (TX-16), missing font
  with Replace.
- **The text ring** (Space over text): Edit, Font, Style (cycles), Align (cycles), To path / Detach (TX-15), Outlines (TX-16), Fill
  (cycles the swatches), Clear kern. Over empty canvas the creation ring gets a Text slot.
- docs/ui-design.md, ring-menus.md and the scrubs table (`tools/scrubsDoc.py`) updated.

**As built (2026-12-26).**

- **Gaps and letters**: `TextCarets::gaps()` and `letters()` come from the layout the text is drawn with, overrides included; a gap is found within a few
  pixels of its middle, and a narrow letter keeps its own middle. White space a line wrapped at has no gap. A right-to-left pair belongs to the
  letter on its right.
- **Scrubs**: `ShapePart` and `ScrubParts` have Gap and Glyph, and `text` for both. K may be kerning on a gap and tracking on a letter; two entries of
  one letter may not share a key. A letter has its fill's entries, or its stroke's when it has no fill; on a visible stroke the outline's keys show. Another shape lying over the
  text is scrubbed instead. The chip stays while the pointer goes from letter to letter.
- **Baseline shift** is a parameter of the Text node (`baseline`, keyable): it raises the whole text, not one letter.
- **F**: held and moved it steps through the installed families, with a card of five names; a tap shorter than 0.4 s runs the key's own command (the Focus
  tool). L on a one-line text says "Leading needs two lines".
- **Kerning while typing** belongs to the session's own undo, in order with the letters. With a selection the keys kern every gap inside it.
- **`view.kerning`, `view.typographyGuides`**: Rulers ring K and T, saved with the settings; they show for the selected texts (guides also for the one being typed).
- **Node box**: `TextSection` (`ui/panels/textsection.h`) in the Node panel, shown when any node of a text is selected. The font button is a list of the
  installed families; Replace puts the keyboard in it. It lists up to six pairs and their number. It follows edits made on the canvas.
- **Text ring** (`ring.text`, context `overText`): also between the letters, where no shape is hit. Its hub opens the Object ring, which has Duplicate, Delete and
  Arrange. `TextController` has its commands; they work on every selected text as one step.
- **Python**: `Text.kerning`, `Text.baseline`, `doc.scrubs` / `doc.scrub` with 'gap' and 'glyph'.
- **Checks**: curvyTests 2636 pass, 2 skipped; GUI suite 78 files, 460 tests, 4 skipped, OK (new: `test_curvy_textscrub.py`). newui was not changed.
- **Left for later steps**: E weight and N width and the font card (built with TX-14); To path (built with TX-15); Outlines (TX-16), dimmed.

### TX-14 Fonts

- **Font card** (Ctrl+T, the ring's Font, the HUD's font button): search, filters (Document, Recent, Favourites, Serif, Sans, Mono,
  Script, Display), each family drawn in itself; hovering a row previews it on the real text, a click or Enter keeps it (one undo step),
  Esc puts it back. Favourites and recent fonts stored with the settings.
- **The document's Fonts tab** (document card): fonts used, installed or missing; Replace for a missing one (the same card), for every
  text that uses it.
- **Variable fonts**: axes (weight, width, and others the font has) as parameters; E and N scrubs. Blend2D has
  `BLFontVariationSettings`: check that outlines follow the axes; if not, record it and leave variable fonts for later.

**As built (2026-12-27)**

- **Variable fonts, the check**: Blend2D accepts `BLFontVariationSettings` and draws the same outlines: it does not apply the font's `gvar`. HarfBuzz does, in all
  six variable fonts of this PC (Bahnschrift, Segoe UI Variable, Sitka Text and its Italic, Cascadia Code, Ubuntu Sans Mono), at 1 to 70 µs a glyph. The owner
  chose to draw them with HarfBuzz (2026-12-27), for text in documents; the controls stay on Blend2D.
- **newui**: `fontAxes`, `ShapingOptions::axes`, `addGlyphOutline` (`textshaping.h`).
- **Text node**: `weight`, `fontWidth`, `slant`, `opticalSize` (keyable) and `axes` (a string, for the font's own axes such as GRAD; not keyable). Each is kept in the font's
  range when drawn. Bold on a font with a weight axis is a weight of at least 700, not a separate face.
- **E and N**: on a letter, in the font's range. For another font the key says that the font has no weight or width. Scrubbing the weight turns `bold` off.
- **Font card** (`FontCard`, `FontsController`): as planned, beside the texts. Its All filter comes first; a family says "variable" and "in document"; Ctrl+B or the star
  marks a favourite. The kinds are the font's own (OS/2 class, PANOSE, fixed pitch), else its name. Recent holds the last 12 fonts kept with the card, not those
  scrubbed with F. Closing it without keeping one leaves the document as it was, unmodified too. Ctrl+T works on the canvas and in the graph, not while text is typed.
  The list is the content of a `ScrollView`, with a scroll bar and three rows to a wheel notch (TX-21).
- **Fonts tab** (`FontsTab`, Document panel): each font with its number of texts; a missing one has Replace. Texts in asset instances are counted apart and not replaced.
- **Node panel**: the font list became a button that opens the card; a slider for each of up to five axes, one undo step a drag.
- **Python**: `Text.weight`, `font_width`, `slant`, `optical_size`, `axes`, `font_axes`; `doc.fonts()`, `doc.replace_font()`; `curvy.font_families()`.
- **Checks**: curvyTests 2659 pass, 2 skipped; newui 2276 (Windows Release), 2280 (Debug), 1029 with 24 skipped (Linux) pass; GUI suite 79 files, 466 tests, 4 skipped, OK (new: `test_curvy_fontcard.py`). Mac not built.

### TX-15 Text on a path

- With the Text tool, click a curve (the badge says "text on path"; "edit path text" for one that has text) to type along it. The path
  stays its own shape; the text links to it and follows edits and animation.
- Start offset (an amber handle at the start that slides along the curve in the Select tool), side (above or below), alignment along
  the path; past the end the text goes on straight (as v1, `textwarp.cpp`).
- To path / Detach in the ring and the HUD; deleting the path detaches the text (it stays where it was, as point text).

**As built (2026-12-27).**

- **Link**: the Text node's `kind` has a third choice, Path, with `path` (the curve's shape object), `pathOffset` (percent of the length, keyable), `side` and
  `reverse`. `path` is a new kind of jitnodes parameter, a *node path*: edits, keys and moves of the curve reach the text, and renaming, grouping,
  moving and pasting rewrite it. A copy of the two follows the copied curve; a copy of the text alone the same curve.
- **On the curve** (`textpath.h`): each letter stays as it is and stands by the middle of its width. The alignment is about the start point: centred text has its middle there.
  A closed curve goes round; an open one goes on straight past both ends. Fill, stroke and brush of the shape are left out: the text follows its outline.
- **Always on it**: the text's own object transform and its groups do not take it off its curve, so a move, scale or turn of a path text alone is refused with a
  message, and together with its curve it goes along once. Its box handles do not show.
- **Text tool**: within 6 px of a shape's outline (amber); the inside of a filled shape is still "click to type", and a drag there makes a box. On a curve that
  runs leftwards at the click a new text gets `reverse`, so that it reads from left to right.
- **Select tool**: the amber handle (`PathTextDrag`), "Slide Text". The caret, selection, kerning ticks, guides and scrub keys follow the curve.
- **To path / Detach** (`text.toPath`): the ring slot's label changes; the Node panel has the button, a start slider, Above / Below and Along / Backwards. It takes
  the curve selected with the text, else the nearest visible one without a text. A scale of the text's local transform goes into its size.
- **Detach** leaves point text at the start point, straight. Deleting the curve, or the group or layer it is in, does it in the same undo step.
- **Python**: `Text.path`, `path_offset`, `path_side`, `path_reverse`; `add_text(..., path=, path_offset=)`.
- **Checks**: curvyTests 2685 pass, 2 skipped; jitnodesTests 421 pass; GUI suite 80 files, 471 tests, 4 skipped, OK (new: `test_curvy_textpath.py`). Mac not built.

### TX-16 Outlines, import and export

- **Convert to outlines**: the Text and Glyphs nodes become plain path geometry (a bake, as for fitCurve); undo brings the text back.
- **SVG import**: `<text>`, `<tspan>` (x, y, dx, dy), `font-family`, `font-size`, `font-weight`, `font-style`, `text-anchor`,
  `letter-spacing` as live text; `<textPath>` as text on a path (TX-15). The tally entry for skipped text goes.
- **SVG export**: an option, live `<text>` (with `font-family`) or outlines (the default, so it looks the same everywhere).
- **PDF import**: runs of text as live Text objects (EX-07, which then closes) where the font is installed or readable, positioned as
  in the PDF; an option keeps outlines (as now).
- **PDF export**: outlines (as from TX-11). Embedded fonts later (section 7).

**As built (2026-12-27).** What each format reads and writes is in `docs/file-formats.md`.

- **Convert to outlines**: `text.toOutlines` (text ring O, the Node panel's button) and Python's `doc.to_path(text)`. Several texts are one undo step; a text
  that draws nothing stays. A text on a path keeps its place there.
- **Shared by the readers** (`io/textobject.h`): `addTextNodes` makes a text's nodes, `advanceOf` measures a line.
- **SVG import** (`io/svg/svgtext.h`): `textBlocks` turns characters with their `x`, `y`, `dx`, `dy` into texts of one style each. Places given letter by letter
  become kerning. `<textPath>` follows the drawn shape it names, else an unseen curve made for it.
- **SVG export** (`svgtextwriter.cpp`): the option `text`, `outlines` (default) or `live`. `liveTextAt` finds the matrix between the text's own outline and the page's
  points, so a text is written live only when that alone explains what the page shows.
- **PDF import**: the option `text`, `live` (default) or `outlines`; there is no choice in the pages dialog yet. Show operations on one baseline become one
  text, and lines of one paragraph one text since TX-19 (`paragraphs=off` keeps them apart). Even letter spacing becomes tracking. A font that is embedded but not installed keeps its outlines.
- **Not read**: right-to-left runs in a PDF (outlines), letters turned one by one, vertical text, underlines.
- **Checks**: `tests/test_textio.cpp`, `tests/gui/test_curvy_textoutlines.py`; a page printed to PDF by Edge, imported, exported as live SVG and opened again,
  looks as the browser shows it.

#### Speed (TX-19)

Measured with `tests/test_textspeed.cpp` (disabled; its header says how to run it), release build, 2026-12-27, before any fix. Each file is read with
live text / as outlines. Times in ms unless they say s. Edits are medians of 7, and include everything that listens to the change.

| | OXI ONE manual, 272 p | Canon 650D manual, 372 p | Trek paint guide, 154 p | Artemis II, 14 p | 3DCreative 125, 103 p | 3DCreative 120, 129 p |
|---|---|---|---|---|---|---|
| Objects | 60,728 / 61,154 | 62,608 / 65,928 | 3,256 / 349 | 9,487 / 9,487 | 3,703 | 4,656 |
| Nodes | 216,328 / 201,321 | 202,482 / 197,538 | 12,816 / 1,049 | 29,311 / 29,287 | 11,084 | 13,947 |
| Live texts | 16,520 | 14,904 | 3,046 | 24 | 0 | 0 |
| Read | 6.8 s / 6.6 s | 6.7 s / 6.8 s | 468 / 113 | 793 / 812 | 315 / 346 | 420 / 430 |
| Adopt and changed() | 10.3 s / 9.5 s | 10.1 s / 10.4 s | 508 / 43 | 1483 / 1037 | 241 / 247 | 321 / 311 |
| First cook | 2779 / 1211 | 2430 / 1117 | 148 / 4 | 224 / 146 | 53 / 55 | 72 / 72 |
| First draw | 1671 / 761 | 1494 / 730 | 86 / 12 | 65 / 45 | 55 / 54 | 75 / 77 |
| **To the first page** | 21.5 s / 18.1 s | 20.7 s / 19.0 s | 1209 / 171 | 2565 / 2040 | 664 / 703 | 888 / 890 |
| Move | 13.4 s / 13.0 s | 17.5 s / 17.6 s | 512 / 36 | 633 / 597 | 218 / 222 | 319 / 311 |
| Colour | 6.7 s / 6.4 s | 8.6 s / 8.7 s | 277 / 19 | 292 / 380 | 109 / 109 | 157 / 158 |
| Retype | 6.6 s | not reached | 277 | 295 | no texts | no texts |
| Redraw after an edit | 1.5 to 1.8 s / 0.8 to 0.9 s | 1.5 to 1.8 s / 0.8 to 0.9 s | 74 to 85 / 11 to 12 | 50 to 54 / 54 to 71 | 63 / 63 to 65 | 83 to 85 / 83 to 84 |
| Memory, MB | 2897 / 2274 | 2599 / 2143 | 239 / 46 | 284 / 282 | 212 / 203 | 267 / 267 |
| Save, MB in the file | 3744, 86.6 / 26.0 s, 685 | not reached / 23.5 s, 625 | 107, 2.1 / 87, 2.4 | 518, 15.1 / 599, 15.2 | 1530, 82 / 1541, 82 | 2228, 118 / 2219, 118 |
| Load | 9.5 s / 24.1 s | not reached / 23.0 s | 486 / 98 | 1378 / 1586 | 1310 / 1288 | 1774 / 1810 |

"Not reached": the run was stopped after 280 s. The two magazines have no live text: their fonts are not installed, so every run stays an outline. The
HK100 manual is a scan (images only), so there is nothing to measure. The screenplay of EX-11 was not at hand.

Where the time goes in the OXI ONE manual with live text (VS CPU profiler, `x64-profile`):

- **To the first page**: copying the whole graph from the imported document into the open one, about 5.4 s; an undo step made inside the reader, 2.5 s; the
  Outline panel, 3.3 s, and the timeline, 1.0 s, on the one changed(); reading the pages and making the nodes, 3.9 s (of it the texts 1.3 s); the
  cook 2.8 s; the draw 1.6 s. Across all of these, making the nodes' parameter tags (`Node::tagParam`) is about 4.8 s, and each node is made three times.
- **One edit**: the Outline panel rebuilds all its rows, about 76 %; the timeline's rows about 15 %. A move tells the panels twice (preview and commit).
- Shaping and outlines are a small part of both.

**After the fixes** (the same test and build, live / outlines; edits are medians of 3). The machine ran about 2 times
faster than for the "before" table: a build without the fixes, measured again then, took 10.6 s to the OXI manual's first page, not 21.5 s. So halve the "before"
times when comparing the two tables.

| | OXI ONE manual, 272 p | Canon 650D manual, 372 p | Trek paint guide, 154 p | Artemis II, 14 p | 3DCreative 125, 103 p | 3DCreative 120, 129 p |
|---|---|---|---|---|---|---|
| Objects | 57,278 / 61,154 | 58,710 / 65,928 | 3,239 / 349 | 9,487 / 9,487 | 3,703 | 4,656 |
| Nodes | 202,487 / 201,321 | 186,890 / 197,538 | 12,748 / 1,049 | 29,311 / 29,287 | 11,084 | 13,947 |
| Live texts (before) | 13,070 (16,520) | 11,006 (14,904) | 3,029 (3,046) | 24 (24) | 0 | 0 |
| Glyphs | 440,243 | 391,414 | 23,634 | 24 | 0 | 0 |
| Read | 2295 / 2455 | 2433 / 2676 | 183 / 54 | 283 / 279 | 257 | 359 |
| Adopt and changed() | 1181 / 1043 | 1038 / 1075 | 63 / 7 | 134 / 139 | 43 | 60 |
| First cook | 895 / 818 | 803 / 801 | 65 / 2 | 105 / 106 | 52 | 70 |
| First draw | 26 / 29 | 33 / 25 | 9 / 7 | 14 / 14 | 13 | 18 |
| **To the first page** | 4.4 s / 4.3 s | 4.3 s / 4.6 s | 319 / 71 | 535 / 539 | 366 | 507 |
| Every page, first time | 1379 / 370 | 1428 / 399 | 81 / 7 | 35 / 34 | 91 | 108 |
| Move | 17 / 19 | 22 / 25 | 3.5 / 3.2 | 1.9 / 2.1 | 3.0 | 5.3 |
| Colour | 9 / 9 | 12 / 12 | 2.3 / 1.6 | 0.8 / 1.7 | 2.1 | 3.6 |
| Retype | 9 | 13 | 2.2 | 0.8 | no texts | no texts |
| The first edit after the import | 202 / 231 | 191 / 294 | 13 / 4 | 25 / 25 | 11 | 15 |
| Redraw after an edit | 71 / 72 | 72 / 65 | 12 / 6 | 18 / 18 | 18 | 26 |
| Memory with one page seen, MB | 1453 / 1844 | 1335 / 1735 | 141 / 41 | 217 / 214 | 183 | 238 |
| Memory with all pages seen, MB | 1982 / 1883 | 1931 / 1753 | 170 / 42 | 228 / 225 | 187 | 240 |
| Text caches: lines, outlines, MB | 9937, 260, 31 | 10,967, 185, 29 | 1809, 184, 2.4 | 9, 9, 0 | 0 | 0 |
| Save, MB in the file | 1720, 84 / 13.1 s, 685 | 2092, 105 / not run | 58, 2.1 / 46, 2.4 | 270, 15 / 278, 15 | 1517, 82 | 2289, 118 |
| Load | 4.2 s / 11.9 s | 4.3 s / not run | 235 / 50 | 605 / 628 | 1250 | 2428 |
| Undo of placing all of it | 994 / 560 | 923 / not run | 62 / 1 | 78 / 105 | 32 | 45 |

The targets: live within 1.5 times outlines, met for the manuals in time and memory (the Trek guide is 319 against 71 ms: with outlines its text, in
fonts that are not embedded, is left out, so there is less to import). One edit under 100 ms with its redraw, met but for the first move after an import
of a big manual (about 200 ms). The first page under 1 s: **met for the four smaller files, not for the two manuals** (4.3 and 4.4 s). What is left
there is making 200,000 nodes and their snapshot on the worker (2.3 s), filling the Outline and timeline (1.1 s) and merging 57,000 shapes (0.9 s); live text
is no longer what costs.

What was done: the Outline and timeline follow an edit by what changed (`changesSince`); the imported graph is handed over, not copied, and nodes share
their tag lists; lines become paragraphs; the import's shaped lines serve the first cook; letters of one fill are one path; a text is outlined when it
is seen; the text caches have a limit (96 MB), and importing the OXI manual five times in a row leaves memory level. A Text node already saved only
what was changed; a test keeps it so.

### TX-17 Animating text

- **Reveal** on the Text node: how much shows (characters, words or lines; keyable), for a typewriter; a cursor option.
- **Text animator** (`curvyTextAnimator`, between Text and Glyphs): a range selector (start, end, offset; by characters, words or
  lines; shape square, ramp, triangle, round; ease) that sets position, rotation, scale, opacity, colour and baseline shift on the glyphs
  in range, as After Effects' text animators do. Several can be stacked.
- Presets in the ring and the Effects-like add menu: Fade in by letter, Wave, Typewriter, Bounce in, Scramble (random characters
  settling).
- Python: the animator through the graph API; `Text.reveal`.

**As built (2026-12-27).**

- **Reveal**: `revealBy` (Everything, Characters, Words, Lines) and `reveal` on the Text node. It sets the glyphs' opacity, so nothing moves; a fraction fades
  the next unit in. A line break is not a character of the count. A word is counted on across lines.
- **Cursor**: `cursor` and `cursorBlink` (frames shown, then as many hidden; 0 is steady). The bar stands after the last letter that shows, also one fading
  in, and before the first when none does; in right-to-left text on the left. It takes the text's fill.
- **Animator** (`textanimator.h`): each unit has its place in the range, 0 to 100 percent or 0 to the count. Square gives the share of the unit the range
  covers, so a moving end passes over the letters smoothly; the other shapes are read at the unit's middle. Ends may be swapped. Position, rotation, baseline
  shift and tracking add to what is there; scale and opacity multiply; the colour is mixed in over the fill (`glyph.tint`, read by the Fill node only; into every stop of a gradient, PN-14).
  Position is in points. An animator with nothing to do hands its input on as it is, so the text stays one path.
- **On a path** x and tracking move the glyph along the curve (it turns with it), y across it.
- **Random order** and the scrambled letters depend on the seed only, never on when they are cooked.
- **Presets** (`SketchDocument::animateTexts`): ring Text › Animate (M), and "Add..." in the Node panel's text section. Keys start at the current frame and,
  where at least half a second is left, end within the play range. Bounce in is three animators. "Animator" adds one that changes nothing yet.
- **Scramble** takes letters of the text's own font, a new one every `scrambleFrames`; white space stays. The places stay those of the real letters.
- Live SVG export writes a text with a cursor, a partial reveal or a working animator as outlines, with a warning. After a load such a text is
  outlined at once instead of when it is first seen (TX-19).
- **Speed** (TX-19's test on the OXI manual, two runs each, build before / after): first page 6.1, 5.7 / 5.9, 5.6 s; move 25, 33 / 24, 25 ms; redraw
  about 78 / 77 ms; memory the same; the picture is the same byte for byte.
- jitnodes: a parameter that changes whether a node follows the playhead (`cursor`, `cursorBlink`, `scramble`) now counts from the next `setTime`.

## 5. Order

TX-11 → TX-12 → TX-13 → TX-14 → TX-15 → TX-16 → TX-17. TX-15 and TX-16 can swap; TX-17 needs only TX-11 and TX-12.

## 6. Decisions (owner, 2026-12-26: all as recommended)

1. **Two nodes, Text › Glyphs**, as the mockup has (glyph points in between, so per-letter work is attribute work), rather than one node
   that outputs outlines. Recommended: two.
2. **Shaping: Blend2D (with newui's fallback runs) now, HarfBuzz when right-to-left comes (TX-09)**, unless TX-11's check finds
   kerning or ligatures missing for Latin. HarfBuzz is the standard (MIT) and handles every script, but is a big new dependency.
   Recommended: Blend2D now, decided by TX-11's check.
3. **One style per text object** (with kerning overrides) now; styled runs inside one text (one word bold) later. Recommended: later.
4. **A missing font shows a substitute** and is marked, with Replace, rather than storing outlines of the used glyphs in the file.
   Storing them would make a file look the same on any machine (and the Mac), but it is embedding a font, with licences to respect.
   Recommended: substitute now, embedding later.
5. **A newui text-input client interface** for the canvas (caret, insert, composition), so input methods work on canvas text as in
   fields. Recommended: yes.
6. **Exports draw outlines by default**; live `<text>` in SVG as an option (TX-16); PDF with outlines until font embedding.
   Recommended: yes.
7. **Hold F over text scrubs fonts; the font card opens with Ctrl+T, the ring and the HUD.** Tapping F stays the Focus tool (EX-31), so
   the mockup's "tap F for the font card" moves to Ctrl+T (Illustrator's character panel shortcut). Recommended: yes.

## 7. Not in this plan

Styled runs in one text, OpenType features (small caps, stylistic sets, alternates and a glyph palette), threading text between boxes,
columns, vertical text, hyphenation, right-to-left (TX-09), text on a closed shape (inside or outside), text stretched between two paths
(v1's envelope, `textwarp.cpp`; a later row), fonts embedded in PDF export and in documents, optical kerning.

## 8. Tracker

- New rows TX-11 to TX-17 as in section 4 (Not Started, Medium; TX-12 and TX-13 High as the everyday ones). Ids checked with `nextId` on
  2026-12-26 (TX-11 is next).
- PI-03: item "Text tool and fonts (docs/text-plan.md, TX-11 to TX-17)", notes pointing here; Done when TX-17 is.
- PN-01: a note that the Text node is TX-11.
- EX-07: a note that TX-16 builds it.
