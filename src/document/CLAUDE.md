# document

The document and what it is made of: the graph and its nodes, objects, layers and groups, render, selection, dimensions, swatches,
the trace layer, snapping, strokes and input assets, the timeline's rows and curves.

- Includes `base` and `document` only.
- newui's core only (Delegate, Model, UndoStack, Color, geometry, utils), never a view: no controls, no SubView, no Panel.
- Events are `newui::Delegate`s; a class whose state views show is a `newui::Model` and fires `onChanged`.
- Nothing here knows about panels, tools, docks or the workspace. What the UI needs to hear about is an event here, not a call into
  the UI.
- What scripts should reach is reachable here; the `curvy` module wraps it (`scripting`).
