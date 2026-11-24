# Theming

How the editor's colours follow the dark / light theme, and what to do when adding UI.

## The rule

Nothing hard-codes a theme colour, and nothing repaints views by hand when the theme changes. A view **names a colour role** and re-reads it
when the theme changes.

## Pieces

- **`Theme`** (`include/curvy/theme.h`): the workspace's colour tokens, one set per mode (`dark()`, `light()`), and `Theme::current()`.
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

## The pasteboard

`WorkspaceController::applyContentBackground()` overrides `ContentBackground` with the theme's `bgCanvas` or, when `canvasFollowsTheme` is off,
the user's `canvasBackground`. It runs when the theme or the settings change and once at start-up; `CanvasView::paint` reads the role.

## Tests

`WorkspaceTest.TheBarsAndLabelsFollowTheThemeWithoutAnyRestyleCall` loads `workspace.newui` and checks the colours after dark -> light -> dark.
newui has `RootViewThemeChange.*` and `UIColorManagerRoles.*` in `3rdparty/newui/unittests/test_rootview.cpp`.
