# ui

Views and controllers, one folder per feature. A new UI file goes in the folder of its feature; features may include each other.

- `workspace`: the window's workspace, docks, panels' frame, command palette, ring menus, the feature controllers that wire them.
- `canvas`: the canvas view, its input controller, rulers and dimension overlay.
- `widgets`: small reusable controls (colour wheel, number scrubber, key diamond).
- `tools`: the tools, their options card and panel, the perspective picker.
- `graph`: the node graph view, its controller, crumbs and tables.
- `panels`: the Document, Node, Transform, Select, Preview and Side view panels.
- `swatches`: swatches, palettes, the colour picker and ramp editor cards.
- `timeline`: the timeline, its controller, lanes, ruler, panel and the Xsheet.
- `assets`: the asset list, manager, properties dialog and library controller.
- `scripting`: the Python console and script editor panels, code highlighting, the scripting controller.
- `dialogs`: settings, new document, palette from image, keyboard page.

Before writing a UI class, read "UI classes are views" in the root `CLAUDE.md`: views derive from `newui::SubView` / `Panel` and
are owned by the tree, models derive from `newui::Model`, events are `Delegate`s subscribed with `connect`.
