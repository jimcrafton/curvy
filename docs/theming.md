# Theming

How the editor's colours follow the dark / light theme, and what to do when adding UI.

## The rule

Nothing hard-codes a theme colour, and nothing repaints views by hand when the theme changes. A view **names a colour role** and re-reads it
when the theme changes.

## Pieces

- **`Theme`** (`include/curvy/ui/workspace/theme.h`): the workspace's colour tokens, one set per mode (`dark()`, `light()`), and `Theme::current()`.
- **`UIColorRole`** (newui, `uicolormanager.h`): the named colours a view can bind to. `WorkspaceController::applyTheme(dark)` overrides them
  from `Theme::current()` with `UIColorManager::setColorOverride()` and then calls `UIColorManager::notifyThemeChanged()`.
- **`View::themeChanged()`** (newui): every `RootView` subscribes to `onThemeChanged` and calls it on every view in its tree. The default asks
  the view's `ViewStyle` (`ViewStyle::themeChanged()`), which re-reads its roles.

| Role | Theme token | Used for |
|---|---|---|
| `WindowBackground` | `bgApp` | the window, nav columns, inset wells |
| `ControlBackground` | `bgSurface` | panels, bars, dialogs, cards |
| `TitleBackground` | `slot` | a raised strip on a panel: title and header bars, chips |
| `ContentBackground` | `bgCanvas` (or the user's colour when "Follow the theme" is off) | the pasteboard behind the artboards |
| `ControlBorder` | `border` | outlines |
| `WindowText`, `ControlText` | `textPrimary` | normal text |
| `MutedText` | `textMuted` | secondary text, unit suffixes, hints |
| `IconColor` | `iconNeutral` | icons and glyphs at rest |
| `DimensionColor` | `dimension` | selection measurements |
| `HighlightBackground` | `accent` | the accent: active tool, values, "this is being changed" |
| `HighlightText` | `onAccent` | text on an accent fill |
| `LinkHoverText` | `accentHover` | hovered links |

newui derives a default for every role from the system colours, so a role is never undefined; curvy overrides them all.

## In a `.newui` file

```json5
style: { type: "ViewStyle", backgroundRole: "ControlBackground", borderRole: "ControlBorder", borderWidth: 1 }
textRole: "MutedText"            // on a Label, Button, GroupBox, ToolbarButton, StatusPane, TextField, TextControl
style: { type: "LabelStyle", textRole: "MutedText" }
```

A role name written as a colour string (`textColor: "MutedText"`) is resolved once when the file is read and does not follow the theme.
While a role is set it wins over a colour set directly; `""` drops it. In code: `style().setBackgroundRole("TitleBackground")`,
`label->setTextRole("MutedText")`.

Literals are only for colours that are data and not theme: swatch and syntax-colour samples, page white, artwork overlays, severity colours
(an error red), translucent black/white shadows.

## In C++

- Painting code reads `UIColorManager::colorFor(role)` (or `Theme::current()`) on every paint, so it needs no theme hook.
- A view that derives something once from the theme (a cached fill, a computed mix) overrides `themeChanged()` and recomputes it: `Panel`
  (chrome fills from `Theme::current()`), `ToolOptionsView` (card surface and rows), `CodeEditorView` (re-applies the user's settings, whose syntax
  colour set depends on the mode).
- Never add a function that walks the views and pushes colours in.

## Control sizes follow the font

Buttons, list rows and the rows of the panels and cards are one height: the line of their font plus 4 px above and below
(`newui::Font::controlHeight()`, `Font::kControlPadding`; about 24 px for the 12 px UI font, more for a larger one).

- `Button`, `TextField`, `DropDownList`, a horizontal `Slider` and `SegmentedControl` all report that height from `desiredSize()`; `setDesiredSize()` or a `desiredSize` in a `.newui` file only sets the width, so an old
  hard-coded height in a document cannot bring the mismatch back.
- `ListController` and the tree controller default their row height to the UI font's `controlHeight()`. Do not call `setRowHeight` or write
  `rowHeight` with a number; a list whose rows use another font calls `setRowHeight(thatFont.controlHeight())`.
- Code that lays controls out by hand (Assets panel actions, Select panel, Node panel rows, tool options card, colour picker card) takes
  the height from `FontManager::getSystemFont(SystemUIFont::Message).controlHeight()`; no 22/24/26/28 constants.
- Not derived: swatch tiles and other rows that hold more than one line of content.

## The pasteboard

`WorkspaceController::applyContentBackground()` overrides `ContentBackground` with the theme's `bgCanvas` or, when `canvasFollowsTheme` is off,
the user's `canvasBackground`. It runs when the theme or the settings change and once at start-up; `CanvasView::paint` reads the role.

## UI text size

`Settings::uiTextSize` (Appearance page, file key `appearance.uiTextSize`: `"small"`, `"medium"`, `"large"`) is a multiplier on the
system UI font, `FontManager::setUiScale(0.9 / 1.0 / 1.15)`: `main.cpp` sets it before the layout loads and `SettingsController::apply`
sets it live (the dialog previews it; Cancel re-applies the old settings). Every automatic font and every `uiFont()` follows it (see
`docs/mini-controls-plan.md`); Consolas code fonts, the script editor's own font and graph node text do not.

## Tests

`WorkspaceTest.TheBarsAndLabelsFollowTheThemeWithoutAnyRestyleCall` loads `workspace.newui` and checks the colours after dark -> light -> dark.
newui has `RootViewThemeChange.*` and `UIColorManagerRoles.*` in `3rdparty/newui/unittests/test_rootview.cpp`.
