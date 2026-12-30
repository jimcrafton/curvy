# Control sizes ("mini" controls) and sharper small text - plan

Status: plan, not started (2026-12-02). Touches newui (`3rdparty/newui`) and curvy's `.newui` resources.

## Why

Panels, the timeline bar, the hint bar and the property docks are dense, and every control is drawn at one size: the
`.newui` files hard-code the font on each control (526 of 580 font entries are `Segoe UI 12`, 31 are `Segoe UI 10`, a few 11, 13,
14, 16). A control's height follows its font (`Font::controlHeight()` = line height + 2 x `kControlPadding` (4)), so a 12 px
control is 24 px tall everywhere. There is no way to say "this panel uses compact controls", and no way for a user to make the UI
text larger or smaller.

## How other apps do it

- **macOS AppKit**: `NSControl.ControlSize` regular / small / mini, fonts 13 / 11 / 9 pt (`NSFont.systemFontSize(for:)`), and each
  size has its own control height and padding. The size is a property of the control, not a font the designer picks.
- **Adobe Spectrum** (Photoshop, Illustrator): t-shirt component sizes (S / M / L / XL); one size sets font, height, padding and
  icon size together. Desktop M is about 14 px text, S about 12 px.
- **Photoshop**: Preferences > Interface > UI Font Size (Tiny / Small / Medium / Large), plus "Scale UI to font". One user setting
  scales the whole type ramp.
- **Blender**: one widget text size (11 pt) times a user "Resolution Scale".
- **Windows / Fluent**: the message font (Segoe UI 9 pt = 12 px at 96 DPI) is already the small end; Fluent's smallest ramp step
  ("Caption") is 12 px. Microsoft's long-standing guidance puts the floor for Segoe UI at about 8 pt (11 px at 96 DPI).

Common pattern: **a size class on the control**, derived from **one base UI font** that comes from the system and is scaled by
**one user setting**, with a **legibility floor** in physical pixels.

## Design

### newui

1. `enum class ControlSize { Regular, Small, Mini }`, a reflected property on `Control` (`controlSize`), inherited from the nearest
   ancestor that sets it unless the control sets its own (so a panel or a bar sets it once). Readable from `.newui` files, so the
   mockup converter can map a CSS class (`.mini`, `.small`) to it.
2. `FontManager::uiFont(ControlSize, bool bold = false)`: the base is `getSystemFont(SystemUIFont::Message)` (DPI-aware already) times
   `FontManager::uiScale()` (the user setting). Sizes:

   | size    | text                        | padding | height at 100% (Segoe UI) |
   |---------|-----------------------------|---------|---------------------------|
   | Regular | base (12 px)                | 4       | 16 + 8 = 24               |
   | Small   | base x 11/12, floor (11 px) | 3       | 15 + 6 = 21               |
   | Mini    | base x 10/12, floor (see decision 2) | 2 | 14 or 15 + 4 = 18-19 |

   Rounded to whole pixels. The floor is in physical pixels: 11 px at 96 DPI, so at 150% and 200% mini really is smaller.
3. `Font::controlHeight()` takes the padding from the control's size (`Font::controlHeight(ControlSize)`); Button, TextField,
   ComboBox, Slider, SegmentedControl, list rows use the control's size instead of the fixed `kControlPadding`.
4. A style font that is not set (no `font:` in the file) means "the UI font at this control's size". Files that do set a font keep
   it, so nothing changes until a file is migrated.
5. `UIColorManager`-style change notification (`FontManager::onUiFontChanged`) so a user scale change relayouts.
6. newui unit tests for each piece (size inheritance, the floor, rounding, heights, reflection round-trip), and the newui examples run.

### curvy

1. Migrate the `.newui` files: drop the hard-coded `Segoe UI 12` (it becomes "the UI font"); replace the `10` / `11` ones with
   `controlSize: "Small"` or `"Mini"` on their container. Headings (13 / 14 / 16) become a bold or larger role, not a raw size
   (decision 4). The `validateNewui.py` step catches typos.
2. Use Mini for the timeline bar and ruler numbers, the hint bar, the property docks' captions and the swatch / asset grids;
   Small for the panel bodies (decision 3).
3. Custom-painted views (`TimelineRuler`, `TimelineHeaders`, `TimelineLanes`, graph view, canvas overlays) call
   `FontManager::uiFont(...)` instead of `getSystemFont(SystemUIFont::Message)`.
4. Settings: "UI text size" (Small / Medium / Large -> uiScale 0.9 / 1.0 / 1.15), saved in the app settings, applied live.
5. Python: `curvy.ui_scale` read/write if scripts should reach it; panels built by scripts get `control_size`.

## Small text and hinting

**Blend2D has no hinting.** The bundled copy skips TrueType instructions (`opentype/otglyf.cpp`: "We don't use hinting
instructions, so skip them") and ignores CFF hint masks (`otcff.cpp`: "CFF HINTING: These bits are ignored atm"). There is no flag
to turn it on. Text is drawn from unhinted outlines with grayscale anti-aliasing, which is why 10-11 px text looks softer than in
native Windows apps at 100% scaling. At 150% and above the difference mostly goes away.

What can be done, cheapest first:

1. **Snap text to the pixel grid** (newui, small change). `Button::paint` and the other text paints place the baseline at
   `top + (height - textHeight) / 2 + ascent`, which is usually a fraction of a pixel, so every horizontal stem is smeared over two
   rows. Rounding the baseline (and the start x when the text is not subpixel-positioned) to whole pixels gives a visible
   sharpening at no cost. Worth doing regardless of the rest.
2. **Pick sizes whose x-height and cap height land on whole pixels.** Segoe UI (read from `segoeui.ttf`: 2048 units per em,
   x-height 1024, cap height 1434, ascent 2210, descent 514) has x-height 0.5 em and cap height 0.7 em:

   | px | line | x-height | cap height |
   |----|------|----------|------------|
   | 10 | 14   | 5.0      | 7.0        |
   | 11 | 15   | 5.5      | 7.7        |
   | 12 | 16   | 6.0      | 8.4        |

   So unhinted 10 px Segoe UI is crisper than 11 px (both heights on the grid), and 11 px is the softest of the three. A per-size
   "nudge" table in `FontManager::uiFont` (prefer 10 over 11 when the rounding is close) is cheap.
Items 3 and 4 are recorded as ideas only (owner, 2026-12-02: hinting is not worth the effort for now; not scheduled). newui's text
fields and code editor already draw through DirectWrite (`text::TextRenderer`, `include/newui/text.h`), so they are hinted today;
only the Blend2D-drawn text (labels, buttons, lists, menus, custom-painted views) is not.

3. **Hinted glyphs from DirectWrite, drawn by Blend2D** (idea only; bigger, newui only, Windows). Keep Blend2D's shaping and measuring as they
   are (so layout does not change), but for UI text at small sizes rasterise each glyph with DirectWrite
   (`IDWriteGlyphRunAnalysis` with a natural-symmetric rendering mode: vertical-only grid fitting, unhinted advances, which match
   Blend2D's) into an alpha mask, cache it per font / size / subpixel phase (4 horizontal phases), and composite the masks with
   Blend2D (`fill_mask`). Grayscale only (ClearType needs to know the background and breaks on transparent layers). Text that is
   rotated or scaled (canvas artwork) keeps Blend2D's path rendering. This gives Windows-native sharpness for UI text.
4. **FreeType's light autohinter** (idea only) as the rasteriser instead of DirectWrite: the same idea, cross-platform, but a new dependency.
   Only worth it if newui is meant to leave Windows.

Plan: 1 and 2 only, with the control-size work.

## Stages

1. newui: pixel-snapped text baselines (all text paints), tests; look at it in the app.
   Done 2026-12-02: `newui::pixelSnappedText(ctx, origin)` (`include/newui/font.h`) rounds a text origin to whole device pixels
   through the context's whole transform (left alone under a scale or rotation). Used by every Blend2D text draw in newui (Button,
   Label / LabelStyle, GroupBox caption, the other control and item paints, menus, segmented control, frame proxy title, grouped
   list headings, the code editor's line numbers) and in curvy's custom-painted views (timeline ruler and rows, rulers, ring, graph
   view, activity / select panels, asset list, dimension pills, page / generator previews, canvas text, the empty-workspace text).
   newui tests: PixelSnappedText.* and Button.TextLandsOnWholePixelsWhereverTheButtonIs (fails without the snap: checked).
2. newui: `ControlSize`, `FontManager::uiFont` / `uiScale`, size-aware control heights, inheritance, reflection, tests, examples.
   Done 2026-12-02:
   - `enum class ControlSize { Inherit, Regular, Small, Mini }` (`include/newui/fontmanager.h`). It is a property of **`View`**
     (`controlSize` / `setControlSize`, `effectiveControlSize()` walks up to the nearest one set, Regular at the top), not only
     `Control`, so a plain panel or bar can set it. `Inherit` is a real value rather than an unset optional so the writer only
     ever saves what a file said. Setting it calls `View::uiFontChanged()` on the views that inherit it (not below a descendant
     that sets its own) and lays the parent and the subtree out again.
   - `FontManager::uiScale()` / `setUiScale()` (clamped 0.5..3), `uiFontSize(size)` (system message font x scale; x 11/12 Small,
     x 10/12 Mini; rounded; floor `kMinimumUiTextSize` = 9 px), `uiFont(size, bold)`, `onUiFontChanged` (every RootView answers
     with `refreshUiFonts()`), `refreshSystemUiFont()` (Frame calls it on `WM_SETTINGCHANGE` / `SPI_SETNONCLIENTMETRICS`; the
     system font is read once and cached because `uiFont()` runs on every paint).
   - `Font::controlHeight(size)` with padding 4 / 3 / 2; `Font::isAutomatic()`: a font with no name means "the UI font at the
     control's size". `ViewStyle::resolvedFont()` and `TextController::resolvedFont()` (and the `TextField` / `TextControl`
     forwarders) turn it into a real font; `font()` stays the raw, saved value, so saving never pins the resolved font.
   - Controls no longer bake the system font into their style at construction: Button, ToolbarButton, Label (LabelStyle),
     GroupBox and the text controls start automatic. Every paint and measure in them goes through `resolvedFont()`; Button,
     TextField, Slider, DropDownList and SegmentedControl take their height (and the segmented control its label widths and
     hit areas) from the control size. StatusPane keeps the system status font. A file that sets a font keeps it.
   - Because newui draws in physical pixels, an automatic font is also the DPI-correct one (the system font is already scaled),
     while a file's explicit `Segoe UI 12` stays 12 physical pixels at 150%. The system font comes from the system DPI, not the
     window's monitor (as before); per-monitor UI fonts would need `SystemParametersInfoForDpi`.
   - Not yet size-aware (they stay Regular): list / tree / table / grouped-list rows and item text (the controllers hold the row
     height and items are painted without a view; `defaultItemHeight` is a saved property), tab buttons (sized when built,
     before they have a parent), menus, the frame proxy caption. The 10-over-11 "nudge" table was not needed.
   - The html-mockup-to-newui converter maps a `mini` / `small` class or `data-newui-size` to `controlSize` and leaves the UI
     font at its control size automatic (`--explicit-fonts` for the old output); the newui-view-json5 skill documents both.
   - curvy: the three label-measuring sites use `resolvedFont()`, and the two `setFontSize` helpers start from it (an automatic
     font would otherwise drop the size).
   - Tests: newui `test_controlsize.cpp` (`UiFont.*`, `ControlSize.*`: sizes, scale and clamp, notification through a RootView,
     heights, inheritance, notification only where inherited, automatic vs explicit fonts, text field / drop-down / slider /
     segmented heights, save and load keeps the size and the font automatic); `GroupBox.DefaultConstructedHasAResolvableFont...`
     updated. newui_tests 1996 pass (+ the old textfolding failure), sketch 253, manyrows 131, curvyTests 1436 pass, every
     newui example builds.
3. curvy: migrate the `.newui` files and the custom-painted views; timeline bar, hint bar and docks to Mini / Small.
   `.newui` files done 2026-12-02:
   - newui addition for decision 4: an automatic font's `size` is read relative to 12 (`FontManager::resolveAutomatic()`,
     `kUiReferenceSize`): 12 is the control size's own text, a 14 heading is 14/12 of it, so headings scale with the control
     size and the text-size setting. Test `ControlSize.AnAutomaticFontsSizeIsRelativeToTwelveSoHeadingsScaleWithTheBase`.
   - Pass A: every `Segoe UI` font in the 27 files that had one became automatic (`name: ""`, size and bold kept): pixel-for-pixel
     the same at 100% / 96 DPI with the default text size, but now following DPI, the text size and the control size. Consolas
     (code) fonts stay explicit. A file's explicit Segoe UI 12 was 12 physical px even at 150%; on a scaled display the text
     now grows with it, so fixed heights in the files may need loosening there (not tried: this machine is at 100%).
   - Pass B (decision 3): `panel.newui` (the frame of every dock panel) is Small, so every dock panel body inherits it, and its
     title bar (the dock caption) is Mini. The timeline bar (height 34 -> 30) and the hint bar (28 -> 24) are Mini. The views
     that held 10 px text (section titles in the activity, select and swatches panels, the generator preview captions, the
     ramp preset, the swatch grid, the asset list) became Mini with a plain automatic font (a relative 10 inside a Mini view
     would shrink twice); the select panel's 11 px status follows the panel's Small. The timeline is not a dock (it spans the
     bottom area), so its rows stay Regular. Dialogs (settings, asset properties, palette from image, PDF pages, command
     palette, new document) stay Regular. `swatchestab.cpp` / `assetmanagerpanel.cpp`: the muted description and status
     labels are `ControlSize::Mini` instead of an explicit 11 px.
   - Unused files (`propertyDock`, `canvasDock`, `graphDock`, `pdfpagesdialog`, `previewPanel`, `xsheetPanel`: nothing loads them)
     got pass A only (the first three were deleted 2026-12-30, MD-04). `curvy.newui`'s header names a generator (`tools/gen_newui.py`) that no longer exists.
   - The validator reports the same errors before and after (curvy's own view types are not in newui's schema).
   - Test `WorkspaceTest.TheBarsAndPanelsUseTheirControlSizesAndTheUiFont`. curvyTests 1437 pass.
   Custom-painted views done 2026-12-02:
   - `include/curvy/ui/workspace/uifont.h`: `uiFont(size, controlSize, bold)` / `uiFont(view, size, bold)` (an automatic font resolved:
     `size` is pixels at Regular, 100% and the default text size), `controlSizeOf(ListController&)` (a list item paints with its
     controller; the size is the owning list view's) and `controlRowHeight(size)`.
   - Same pixels as before at 100%, now following DPI and the text size: canvas page labels, dimension and trace-dimension
     pills (11), the empty-workspace message (13), the ring (12 bold / 10), the graph's "(empty)" (11), canvas rulers (9), the
     new-document page preview, the timeline headers and lanes (Regular 12).
   - Following the control size: the timeline ruler is Mini (decision 3); the activity, select and asset list rows paint at
     their list's size (Small panels, Mini asset list, the asset badge relative 10); the generator preview chart captions are
     Mini.
   - Layout rows that hold controls use `controlRowHeight` at the host's size, so they match the controls' heights: the
     activity and select panels' button and tab rows, the tool options form (Small in the dock panel, Regular on the floating
     card), the colour picker card.
   - Left on purpose: graph node text (it scales with the graph zoom inside fixed node boxes, so it must not grow with the text
     size), `NodePanel::paramRowHeight` and the timeline's `kRowHeight` 24 (newui's list rows and the lanes are Regular).
   - Tests `UiFont.*` (tests/test_uifont.cpp). curvyTests 1440 pass.
   - Not size-aware yet in newui: list, tree and table rows (their height stays Regular even where the text is Small / Mini).
     Done 2026-12-02 (below).
   - `NodePanel::paramRowHeight` is not a list: its rows are hand-placed controls with fixed key / caption sizes, so it stays at
     the Regular control height.

   Size-aware list, tree and table rows in newui, done 2026-12-02:
   - `ListController` / `TreeController::defaultItemHeight()` (and `ListView` / `TreeView::rowHeight()`) are the height as set
     and saved: 0, now the default, is automatic. `resolvedItemHeight()` / `resolvedRowHeight()` is the height rows are laid
     out at: the set one, or `FontManager::uiControlHeight(ownerControlSize())`. The same split as `font()` /
     `resolvedFont()`, so the writer never pins an automatic height; the reflected key `rowHeight` is unchanged, and the
     files that set one (sketch, manyrows) keep their fixed heights.
   - `Controller::ownerControlSize()`: the effective control size of the view that owns the controller, Regular without one.
     A drop-down's popup list shares the drop-down's controller, so its rows follow the drop-down's size.
   - `FontManager::uiControlHeight(size)`: `uiFont(size).controlHeight(size)` kept per size until the UI font or the scale
     changes (lists ask for it once per row).
   - Tables: `TableController::rowHeight()` 0 (default) is automatic, 22 px at Regular and 100% scaled with the UI text size
     at the control size; `headerHeight()` negative (default) is automatic from 24 px, 0 still hides it.
     `resolvedRowHeight()` / `resolvedHeaderHeight()` are what the table lays out with.
   - The default `ListItem` / `TreeItem` / `TableItem` text is the UI font at the owner's control size (was the system font).
   - `ListView`, `TreeView` and `TableView` override `uiFontChanged()` to fire `onContentSizeChanged`, so a hosting scroll view
     relays out when the size or the text size changes.
   - newui callers moved to the resolved getters (scroll line step, drop-down popup height, grouped list, table view, the
     manyrows demo); tests that computed click points from `rowHeight()` read `resolvedRowHeight()`.
   - curvy: dock panel lists now have Small rows and the asset list Mini rows; `curvy::controlSizeOf` forwards to
     `ownerControlSize()`. `GroupedList::headingHeight` (26) stays fixed.
   - Tests: `ControlSize.ListAndTreeRowsAreTheRowHeightOfTheirControlSizeUnlessSet`, `RowHeightsFollowTheTextSize`,
     `ADropDownsPopupRowsFollowTheDropDown`, `TableRowsAndHeadersScaleFromTwentyTwoAndTwentyFour`,
     `AnAutomaticRowHeightIsSavedAsAutomatic`; the asset rows check in `WorkspaceTest.TheBarsAndPanelsUseTheirControlSizesAndTheUiFont`.
     newui_tests 2002 pass + the old textfolding failure, sketch 253, manyrows 131, every example builds, curvyTests 1444.
4. curvy: the "UI text size" setting (and Python, if wanted).
   Done 2026-12-02: `Settings::UiTextSize` (Small / Medium / Large, `Settings::uiScale()` 0.9 / 1.0 / 1.15, file key
   `appearance.uiTextSize`, reset by the Appearance page's Reset), a "UI text size" drop-down on the Appearance page (mockup
   `docs/mockups/settings.html` first; the row copied into `Resources/settings.newui` in the file's style rather than reconverting the
   hand-tuned file), applied in `main.cpp` before the layout loads and live in `SettingsController::apply` (so the dialog previews it
   and Cancel puts it back). Python: `curvy.ui_text_size()` / `curvy.set_ui_text_size(name)`; `SettingsController` follows a
   script's change through `FontManager::onUiFontChanged` and saves it. Tests: `SettingsDialogTest.TheUiTextSizeIsAChoiceOfThreeOnAppearance`,
   `SettingsControllerTest.theUiTextSize*` / `aTextSizeAScriptSets*`, `ScriptModule.theUiTextSizeIsReadAndSetByName`, the settings
   file round trip. `WorkspaceTest` resets the scale to 1 in SetUp, since it is process-global. curvyTests 1444 pass.
   Not checked by eye at Large: fixed heights in the `.newui` files (rows, bars) and the 24 px timeline rows may be tight.
(No stage for hinting: see "Small text and hinting".)

Each stage updates `docs/project-tracker.xlsx`; the html-mockup-to-newui skill learns the `controlSize` mapping in stage 2.

## Decisions for the owner

Answered 2026-12-02: 1 three sizes; 2 Mini is 10 px at 100% (Small 11 px); 3 the proposal above; 4 headings are a role scaled
from the base; 5 no hinting work for now (noted as an idea only); 6 yes, Small / Medium / Large. Stage 1 started first;
AN-04 (jitnodes bezier keys) comes before timeline stage 5.

1. Three sizes (Regular / Small / Mini), or two (Regular / Mini)?
2. Mini text at 100% scaling: 11 px (Microsoft's floor, but the softest size unhinted) or 10 px (x-height and cap height on whole
   pixels so it is crisper with Blend2D, one pixel below Microsoft's floor; curvy already uses 10 px in 31 places)? Small would
   then be 11 px, or skipped (decision 1).
3. Which parts of curvy go Mini and which Small (proposed above)?
4. Headings (the 13 / 14 / 16 px titles): a fixed "Title" role scaled from the base, or keep explicit sizes?
5. The DirectWrite glyph cache (hinted small text): plan it now, or wait until stages 1-3 are in the app?
6. A user "UI text size" setting: yes / no, and which steps?
