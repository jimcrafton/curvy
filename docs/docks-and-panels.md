# Docks and panels

`PanelsController` (`include/curvy/ui/workspace/panelscontroller.h`, `src/ui/workspace/panelscontroller.cpp`) is the one class for the workspace's dock areas and
panels. It is a `newui::Controller` owned by the root view, built before the panels and the `WorkspaceContext` (which refers to its
layout). It does not own the panels: the root view does, and the dock and the floating frames parent them.

Until 2026-12-02 this was four classes: `DockController` (dock areas), `FloatingPanels` (floating windows), `PanelsMenu` (static menu
builders) and `PanelsController`. They were merged under CQ-02 (docs/view-ownership-plan.md): `DockController` held splitters and areas
without being a view or a controller and kept a `Connections` member; `PanelsMenu` was a class of static functions.

## Dock areas

`Resources/workspace.newui`: topSplitter > bottomSplitter > leftSplitter > rightSplitter, each holding its area and the rest.

- A double-click on a splitter hides the area beside it; a second one brings it back at the size it had.
- Dragging resizes it, never below `Settings::minDockSize` and never leaving the canvas less than that; a drag step that would is ignored
  and the divider stays where it was last valid. Dragging a hidden area's splitter opens it.
- Sizes and hidden flags live in `Settings::docks`. Each change fires `onSettingsChanged` (save) and `onVisibilityChanged`.
- A fixed area (`setDockFixedSize`, 0 undoes it) is always that size and its divider does not drag (newui's `Splitter::setResizable(false)`);
  it can still be hidden and shown, and the size in the settings is kept for when it is not fixed. The left area is fixed to the toolbox's
  width (`Toolbox`, `include/curvy/ui/tools/toolbox.h`, shell plan S4), which is all it holds, and starts shown; the other three start hidden.
  When `toolDock.newui` does not load, the Activity log says so and the left area stays at its saved, draggable size.
- API: `dockCollapsed`, `dockSize`, `setDockCollapsed`, `setDockSize`, `setDockFixedSize`, `dockFixedSize`, `refreshDocks` (after the settings
  changed elsewhere; saves nothing), `ensureShown`, `toggle` (also says "Left area hidden" in the status), `setRightDockWidened`, `dockSplitter`,
  `dockArea`.

## Scrolling to a panel

A panel that is shown is also scrolled into view (WR-38): from the Panels menu or its `panels.<id>` command (`togglePanel`), and from
`WorkspaceController::showDockPanel` / `showSelectPanel`. `PanelsController::scrollToPanel` lays the window out first, since the dock may
have just opened and the panel just expanded; `PanelDock::scrollToPanel` then scrolls no farther than it takes to see the whole panel, or
from its title when it is taller than the dock. The timeline's full view shows the Preview panel this way and puts the dock's scroll back when
it ends.

## Floating windows

One `newui::PanelFrame` (a `ToolFrame`) for every panel `DockLayout` says is floating, made on its first tear-off and owned by the controller.

- The panel view moves into the frame and back into its dock, so it keeps its state and its controllers.
- Closing the frame, or the panel's own Close while it floats, docks the panel back at the bottom of its dock (the layout does that; the
  frames follow on the layout's `onChanged`).
- A frame is hidden, never destroyed, when its panel goes back: the close arrives from inside the frame's own message handler. The next
  tear-off reuses it. A frame whose window the main window took down frees itself; `notification` forgets it.
- Dragging the caption over the dock outlines the drop line (`hoverFloating`); releasing over the dock docks it there (`dropFloating`).
- API: `floatingFrame`, `floatingShowing`, `floatingPosition`, `hoverFloating`, `dropFloating`.

## Menus

Menus are built as `PanelMenuEntry` lists and shown with `presentMenu`, which is `popupMenu()` (`include/curvy/ui/workspace/popupmenu.h`, a native
popup that blocks until the user picks) unless a test replaces it.

- The top bar's Panels button (`WorkspaceController::panelsMenuEntries`, shell plan S1): every panel with a tick on the shown ones, each line
  the panel's `panels.<id>` command (`togglePanel`: a panel shown from it is expanded, and a docked one opens the dock and is scrolled into view), the one command per
  panel (the Scripts menu's Console and Script editor run the same `panels.pyconsole` / `panels.pyeditor`; the timeline's side panel is
  titled "Frame range", so "Timeline" is only the View menu's bottom timeline); then Show / Hide panel dock
  (`view.properties`) and Reset panel layout (`panels.resetLayout`, `resetLayout()`: docked in the table's order, shown, collapsed as its row
  says). The lines come from `CommandsController::menuEntry`, so the key map, the palette and the rings reach the same things.
- `panelMenuEntries(panel, floatAt)`: a panel's own "..." button. Collapse / Expand (not while floating), Float or Dock, Hide.

## Saved state

`restore()` applies `Settings::panels` (order, hidden, collapsed, floating position, a height the user dragged); from then on every
layout change is captured back (`capture()`) and reported through `onSettingsChanged`.
Panels added to the table since the layout was saved (those after the last saved one in the table) go after the saved ones.
