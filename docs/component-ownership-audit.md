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
      `test_menus` (waits for the MenuItem redesign), stack `Dialog`s (newui `test_dialogs`, curvy dialog tests),
      `TextStyleSheet` and `SketchDocument` `shared_ptr`s.

## newui library

- `MenuItem`: `children_` raw owning vector deleted by hand, `addChild(unique_ptr)`, `Separator()` returning
  `unique_ptr`, `MenuBar::setMenuItems(vector<unique_ptr>)`, `MenuBar::root_` by value, `MenuBar::rebuildButtons()`
  deleting button views.
- `TextStyleSheet` held by `shared_ptr` (`TextControl::styleSheet_`), deleting its `TextStyle`s by hand.
- `Application::frameOwner_` (`unique_ptr<Component>`, `release()`d at static destruction).
- `ViewController` deleting an unowned view; `TabControl` deleting tab buttons; `ViewBuilder` holding a raw view.
- reflection: the reader calls `unique_ptr` setters and deletes a replaced unowned collection element.

## curvy

- Code languages' `shared_ptr<const TextStyleSheet>`; `pythonhighlight.cpp` `new TextStyle`.
- Stack `Dialog`s (5 dialogs) and stack `MenuItem` popup menus (2).
- `delete` of a loaded view whose type was wrong (about 10 load-failure paths), and of child views after
  `removeChild` (about 8 sites); `PanelDock` deleting an unowned panel.
- `RingsController::menu_` (`new RadialMenu`, a raw view until `attachMenu()`).

## newui demos

- sketch: `main.cpp` stack `SketchDocument` and `Frame`; stack `Dialog`s (4); stack scratch `SketchDocument`s (3);
  `SymbolDef::content` / brush art `shared_ptr<SketchDocument>` (6 sites); `parkedMenuItems_`; menu items made with
  `new`.

## Tests

Done (see "Done" above) except the files left on purpose: stack controllers inside `test_viewownership.cpp`,
`test_frameownership.cpp` (death tests) and `test_windowclose.cpp`, which test the unowned paths themselves.
