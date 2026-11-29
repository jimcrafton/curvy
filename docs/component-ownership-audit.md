# Components held outside the ownership tree (audit, 2026-11-29)

The owner's rule: every `newui::Component` (views, frames, models, controllers, menu items, text styles and everything
derived from them) is a heap object with an owner, or a child view in a parent view. Nothing holds one in a
`unique_ptr` / `shared_ptr`, by value or on the stack, or deletes it by hand. Found by a read-only search on
2026-11-29; line numbers move, re-check before editing. Ticks mark what is fixed.

## Done

- [x] `WorkspaceController::documents_` (was a by-value `DocumentController`): owned by the workspace controller.
- [x] `DocumentController` owns its documents (`addComponent`, `free()`; was `delete`).
- [x] sketch demo: `SketchWindowController`'s controllers and panels (were `unique_ptr`) are owned by the root view;
      `StylePanel` is now a `Controller`; their subscriptions use `connect()`; `NumberScrubber::attach` takes the
      caller's `Connections`; `LayersPanel` clears the layer tree's actions as it goes; the two
      `SketchDocumentController`s `sketchchecks.cpp` leaked are owned and freed.
- [x] newui controls' controllers: `TextField`, `TextControl`, `ListView`, `TreeView`, `TableView`, `DropDownList`,
      `TextFoldingControl` own their controllers (`setController(T*)` adopts an unowned one; `sharedController()` gone).
      `DropDownList::popup_` is owned by the list. curvy's `AssetManagerPanel::controller_`,
      `AssetPropertiesDialogSession::eventController_`, `SelectPanel`, `CodeEditorView` and `PyConsolePanel` controllers
      are owned by their list or text control; the tests that handed controllers over in `make_unique` / `make_shared`
      use `new`.
- [x] `Controller::setModel(Model*)` (was `unique_ptr<Model>`), with the List/Tree/Table/Text narrowings, the controls'
      `setModel`, and `TextController`'s default `TextModel`: an unowned model is adopted, one owned elsewhere is only
      used, a replaced one is freed if the controller owns it. All `setModel(std::make_unique<...>)` sites in curvy,
      the newui demos and tests pass `new` (or `release()` a test's `unique_ptr`); `WorkspaceController`'s
      `WorkspaceModel` is owned through `setModel`.
- [x] One way to be told a component goes: `onFreeing()` only. `freeNotification`, the watcher lists,
      `onComponentAdded/Removed` and `OwnedComponentDelegate` are gone; `Model`'s views, `FocusGuide`, `PanelDock` and
      `WorkspaceController` subscribe to `onFreeing()` through `connect()`.
- [x] curvy tool frames and the library document: `FloatingPanels` is a `Component` owned by the `PanelsController` and
      owns its `PanelFrame`s; `GraphController` owns the data `ToolFrame`; `LibraryController` owns its
      `LibraryDocument`. A frame frees itself once the main window took its window down: its owner forgets it in
      `notification()` (the data window's `PointTable` goes with it; `FloatingPanels::sync()` docks a panel whose
      frame is gone). `LibraryController::beforeDestruction()` disconnects from the library and points the graph view
      and Node panel back at the document before the library is freed.

- [x] manyrows demo: `ManyRowsWindow` is a `Controller` owned by the root view and owns the `SpreadsheetController`,
      `ManyRowsDocument` and `ManyRowsController` (were `unique_ptr`); every subscription is a `connect()` or a
      `Connections` (`bindMenuItem` takes the binder's); `FilterStrip` / `ManyRowsToolbar` go in the window's
      `beforeDestruction()`. `ManyRowsLoader` fills a staging table its caller owns (`ManyRowsController` owns it
      while a load runs; was by value) and the controller cancels and joins the worker in `beforeDestruction()`.
      Both `main()`s use `app.createFrame`; lite's `SpreadsheetController` is owned by the root view.
      (The manyrows tests' stack `ManyRowsModel`s / `ManyRowsDocument`s belong to the Tests item below.)
- [x] Tests' stack components (2026-11-29): newui unittests, manyrows, sketch and curvy tests make their components
      through a `TestOwner` (`testowner.h` in each test folder: a heap `Component` freed by the destructor,
      `make<T>(args)` = `createOwned<T>`). One owner per test, or per scope where a test needs a component gone early;
      fixtures hold `TestOwner owner_` first and references to what it makes. Includes the 6 stack `LibraryDocument`s
      in `tests/test_librarydocument.cpp`. Left on purpose: tests of the unowned and plain-delete paths
      (`test_frameownership`, `test_component`, `test_freenotification`, `test_viewownership`, `test_windowclose`),
      stack `Dialog`s (newui `test_dialogs`, curvy dialog tests), `TextStyleSheet` and `SketchDocument` `shared_ptr`s.
- [x] Menu trees (2026-11-29): a child `MenuItem` is owned by its parent item (`addChild(MenuItem*)` takes it and
      returns it, `removeChild()` gives it up, a child freed while attached leaves `children()`); `~MenuItem`, the
      `addChild(unique_ptr)` overload and `Separator()`'s `unique_ptr` are gone (`Separator()` returns a new item).
      `MenuBar` owns its root item (`createOwned`), `setMenuItems(vector<MenuItem*>)`, `rebuildButtons()` frees its
      buttons. Popup menus are owned by whoever opens them and freed after `show()`: curvy `PanelsMenu::popup` (now
      takes the `Frame`) and `SwatchStrip::showMenu`, sketch `StylePanel::showEffectMenu`, the jitnodes editor's
      viewport menu; sketch's parked Open Recent items are owned by `SketchWindowController` until the next rebuild.
      `test_menus` uses `TestOwner`. reflectgen accepts a collection `add=` that returns something (it had dropped
      `addChild` silently).
- [x] Hand deletes (2026-11-29): `Application::frameOwner_` is a raw heap `Component` (an empty one is `free()`d when
      replaced and at static destruction; one still holding frames is left alone there, as before).
      `ViewController` `free()`s an unowned view, `TabControl::pageRemoved` `free()`s the tab button, and the reflection
      reader `free()`s a replaced Component collection element (plain objects are still deleted). curvy: the ten
      load-failure paths `free()` the wrongly typed view, the mockup sample rows / option rows / form rows are
      `free()`d (no `removeChild` + `delete`), `PanelDock::addPanel` always `free()`s a refused panel.
      `RingsController` owns its `RadialMenu` from construction (`createOwned`); `attachMenu()` only puts it on the
      canvas. Left as they are: `ViewBuilder` (it hands its view to `addChild` / `addComponent`; comment corrected),
      the reflection reader's `unique_ptr` setters (they take `Layout`, `ViewStyle`, `LayoutParams`, `Overlay`, which
      are not Components), `View::destroy()` deleting its unowned child views (that is the child-view rule).
- [x] Style sheets (owner's decision, 2026-11-29): `TextStyleSheet` owns its `TextStyle`s through the tree
      (`addStyle` adopts and returns the style, `removeStyle` gives it up, a freed style leaves `styles()`; its
      destructor is gone). `TextControl::setStyleSheet(TextStyleSheet*)` adopts an unowned sheet, only uses one owned
      elsewhere, frees a replaced one it owns, and forgets a sheet taken from it. curvy's `CodeLanguage::styleSheet` and
      `pythonStyleSheet` return a new unowned sheet that the editor's control adopts.
- [x] sketch `main.cpp` (owner's decision, 2026-11-29): the frame was already made by `app.createFrame`; the
      `SketchDocument` is now owned by the frame (added before the window controller, so it goes last).
- [x] Stack `Dialog`s: allowed (owner's decision, 2026-11-29). curvy's assetproperties, newdocument, paletteimage and
      settings dialogs already keep the safe shape (plain `Dialog`, no owner, state in a plain `Session` declared after
      it); the dialog tests' stack dialogs too. See the plan's "Modal dialogs on the stack".

- [x] sketch stack scratch `SketchDocument`s (3: `sketchdocument.cpp` x2, `sketchsvg.cpp`) stay on the stack: owner's
      decision (2026-11-29), it is a demo. Its 4 stack `Dialog`s are allowed under the dialog rule.

## Known design debt

- sketch `SymbolDef::content` (`shared_ptr<SketchDocument>`, also brush art): left as it is (owner, 2026-11-29). A
  definition's artwork is a whole `SketchDocument` (a `Document` Component) used as shared, read-only value data, so it
  cannot sit under a Component owner. A sole owner (`unique_ptr` with a `free()` deleter, tried and reverted) does not
  fit either: renaming a symbol or pattern, importing one, and adding the brush presets copy the `SymbolDef` and share
  the same artwork between the old and new definition (`documentsymbols.cpp`, `documentbrushes.cpp`). The proper fix
  is artwork as plain data: a non-Component type holding the objects, group properties and the symbols / brushes it
  uses, shared like any value, with painting and the SVG, binary and PDF readers and writers able to work on it.

## Tests

Done (see "Done" above) except the files left on purpose: stack controllers inside `test_viewownership.cpp`,
`test_frameownership.cpp` (death tests) and `test_windowclose.cpp`, which test the unowned paths themselves.
