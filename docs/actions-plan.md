# Actions, command registry and hotkeys: plan

Status: planned 2026-11-20. **Phases 1-8 done 2026-11-22**, plus key sequences, the startup folder and `unregister` (only tool gesture keys as bindings left) (inventory = `docs/command-index.md`; `CommandRegistry` built and the `runCommand`
chain migrated, `commandWired` removed, curvyTests 1007; newui contexts built, newui_tests 1757; Actions per command + contexts in curvy; KeyMap, curvyTests 1022). Settings Keyboard page + ring hints (curvyTests 1030). Python `curvy.commands` (curvyTests 1035). Phase 8: default tool letters, command palette, script-registered commands (curvyTests 1046). Tracker row AC-01.

**2026-12-09 (CQ-06):** the hotkey handling this plan put in `RunLoop` (registered Actions, `contexts()`, the active-contexts provider,
key sequences and their callback) moved to `newui::UIInputManager` (`registerAction`, `contexts()` / `setContextParent`, the
`activeContexts` query Delegate, the `onWaitingForSecondKey` Delegate, `routeHotkeyDown`). The same day "chord" was renamed
everywhere: a **key sequence** is two keys pressed one after the other (Ctrl+K, then C), a **key combination** a key with its
modifiers pressed together. Also the same day: every key now comes with the view it was sent to (`routeHotkeyDown(target, ...)`, the root
view of the window that got it; the public API names no `HWND`), an Action is registered with an optional scope view
(`registerAction(action, scope)`; curvy passes the window's root view), `activeContexts` gets that view and each listener answers only
for its own window (`UIInputManager::inWindowOf(target, scope)`), and a key sequence
started in one top-level window is ended, not completed, by a key sent to another. Before, with two windows open, one window's
Actions and contexts answered for both. The sections below describe the code as it was built, in the new names.

**Decisions (user, 2026-11-22):** the key map is a separate `keymap.json5`; default single-key tool shortcuts ARE shipped (choose them with the
user before binding); the command palette and script-registered commands are part of this effort (phase 8 is no longer optional/later).

## Goal

Every command the editor performs goes through one registry and a `newui::Action`, so that hotkeys can be wired and the user can define their own,
per context. The keyboard is supplementary: the pen and the Space / pen rings stay the primary way to work.

## What the code does today (2026-11-20)

- Commands are strings. `WorkspaceController::runCommand` is an if/else chain of about 50 `command ==` tests; `commandWired` is a second, separate set
  that says which commands exist; ring slots (`kRings`, `kPages`) point at commands by string. The two lists can drift apart.
- Only Undo and Redo are `newui::Action`s (`historyActions_`, `registerHistoryActions`, registered with the `RunLoop`).
- Everything else is hard-coded in `filterKey` / `filterGraphKey` (Ctrl+A, Tab, Space, the recent-colour digits, `Tool::keyDown`). Ring letters
  ("R", "E", ...) are ring-local.
- `RunLoop` hotkeys: one key plus a modifier mask per Action, first match wins, no scopes, no key sequences, and they are matched before any view sees the key
  (which is why the Undo handler has to check whether a text editor has focus).

## Design

### 1. Action contexts in newui (`3rdparty/newui`, generic)

- `ActionContext`: a name-based id like `CommandId` (open-ended, hashed from a string, no central registration) with an optional parent context
  (`trace` inherits `canvas`, which inherits `global`). Curvy's contexts: `global`, `canvas`, `graph`, `trace` (a trace tool is current), `textInput`
  (a text control has the focus), `ring` (a ring is open).
- `Action` carries a list of bindings, each `(context, key, modifiers)`. `hotkey()` / `setHotkey()` stay as the convenience for the `global` binding, so
  existing code keeps working unchanged.
- The app tells the `RunLoop` which contexts are active, through a callback called on each keystroke (curvy computes it from the focused view, the current
  tool, whether a ring is open and whether the graph is shown).
- Matching picks the binding whose context is active and deepest in the hierarchy, then performs its Action; the old first-match behaviour remains for
  Actions that only have the plain hotkey.
- Same key, different command per context becomes possible (Ctrl+Z in `textInput` is the text undo, in `canvas` the document undo), which removes the
  `dynamic_cast<TextControl*>` workaround. Bare-letter tool keys are bound only in `canvas` / `graph`, so typing in a field never triggers a tool.
- Conflict check: two bindings clash only if their contexts can be active at the same time (one is the other or its ancestor).
- Tests in `newui_tests` (and nothing in the app for testing).

### 2. `CommandRegistry` (curvy, `include/curvy/`, `// @reflect ignore=true`)

One entry per command: id (`tool.traceArc`), title, category, handler, optional `enabled` predicate, flags `allowedWhileBusy` (replaces the special cases at
the top of `runCommand`) and `yieldsToTextFocus`, and the default bindings (context, key). Each entry owns its `newui::Action` (command id, text, enabled
state), and `CommandTable` gives lookup by name. It replaces `commandWired`, the `runCommand` chain and `menu_->isEnabled`: a command either exists or it
does not. Parameterised commands (page sizes, `new.letter`) become one entry with an argument instead of the `kPages` loop. No free functions in headers
(CQ-01): statics on the class.

### 3. `KeyMap` (curvy)

A plain value class: defaults from the registry plus user overrides, as `{command, context, key}`. Parses and formats key strings ("Ctrl+Shift+Z", "Tab",
"F5"), rejects reserved keys (Esc, Space, bare modifiers), reports conflicts per context. Saved as overrides only, in `keymap.json5` next to
`settings.json5`; unknown keys and unparsable entries are skipped so a hand-edited or newer file still loads. Copies each Action's bindings from it.

### 4. Dispatch

Ctrl / Alt combinations go through `RunLoop` (context-aware matching, no focus hack). Plain and Shift keys go through the same matcher, so
`filterKey` / `filterGraphKey` shrink to the things that are not commands. Modal tool keys during a gesture (Esc, Enter, Backspace) stay in
`Tool::keyDown` for now; they may later become bindings of the active tool's context.

### 5. UI

- Settings "Keyboard" page: searchable command list by category and context, a key-capture field, conflict warning, reset one / reset all. Built from an
  HTML mockup with the `html-mockup-to-newui` skill, never hand-written first.
- Ring slots show their hotkey as a hint.

### 6. Python

`curvy.commands`: `list()`, `run(id)`, `shortcut(id, context=None)`, `set_shortcut(id, "Ctrl+K", context=None)`, `reset(id)`. Updates `scriptmodule.cpp`, its
tests in `tests/test_scriptmodule.cpp` and `docs/py-curvy-module.md` in the same task (CLAUDE.md rule).

## Phases (each leaves the tests green)

1. **Inventory**: list every command in `docs/commands.md` (id, title, category, context), including those only reachable from rings.
2. **Registry migration**: move the `runCommand` chain into registered handlers with no behaviour change; delete `commandWired`. Tests: every ring and
   page command is registered; busy gating still works.
3. **Contexts in newui**: `ActionContext`, binding list on `Action`, active-set callback, context-aware matching in `RunLoop`, `newui_tests`.
4. **Actions in curvy**: an Action per registry entry; Undo / Redo / Ctrl+A / Tab move onto bindings; `menu_->isEnabled` from the registry; curvy
   supplies the active contexts.
5. **KeyMap**: parser, formatter, conflicts, persistence, default bindings table; apply to the Actions.
6. **Settings Keyboard page** (mockup first) and ring hints.
7. **Python API**, docs, tracker.
8. Optional, later: command palette (Ctrl+Shift+P, almost free from the registry), scripts that register their own commands with a hotkey, key
   sequences (possible because we own the matcher), tool gesture keys as context bindings.

## Risks and limits

- `3rdparty/newui` is edited here (generic, small); the user commits it with the rest.
- Hotkeys follow virtual-key codes, so layout-dependent keys such as `[` need care.
- Single-letter tool defaults (V, R, E, ...) are a new behaviour to choose, not a migration: ask before choosing defaults.
- GUI tests for the Settings page: ask before running.

## Questions (answered 2026-11-22)

1. Separate `keymap.json5` or a `keys` section in `settings.json5`? **Separate `keymap.json5`.**
2. Default single-key tool shortcuts, or only user-assigned ones? **Ship defaults** (the letters themselves still to be agreed).
3. Command palette and script-registered commands in this effort, or later phases? **In this effort.**

## What phase 8 built (2026-11-22)

- **Default tool keys** (agreed with the user): plain letters bound in the `canvas` context (Select V) and the `trace` context (L line, R rect, E ellipse,
  P polyline, C curve, A arc, M dimension, S trace select, I image, G perspective; `trace` inherits `canvas`, so V returns to Select). They fire only with the
  canvas focused. Create-ring tools (Rectangle, ...) get letters when they are built. `docs/tool-index.md` and `docs/command-index.md` list them.
- **Command palette** (`app.commandPalette`, Ctrl+Shift+P, global, allowed while busy): `CommandPalette::choose` shows `Resources/commandPalette.newui` (from
  `docs/mockups/commandPalette.html`) modally; `CommandPaletteSession` (`include/curvy/ui/workspace/commandpalette.h`) holds the logic: `CommandRegistry::search` filter,
  Up/Down, Enter. Rows read `Title   Category   Key`; a command that cannot run now ends in `(unavailable)` and Enter only says so. The chosen id is run by the
  controller (`runCommand`) after the dialog closed. The palette does not list itself.
- **Script commands**: `curvy.commands.register(...)` (see `docs/py-curvy-module.md`): `CommandRegistry::replace`, `KeyMap::addDefaults` and `pending_` (overrides of
  commands not registered yet are kept), `KeyMap::allowedIn` (a bare key in `global` / `textInput` is refused, here and on the Keyboard page),
  `ScriptingController::addScriptCommand` / `CommandsController::define`.
- **Planned commands**: the commands the rings list that are not built (Rectangle, Ellipse, Polygon, Star, Line, Freehand, Text, the exports, imports, New
  artboard, the Object and Arrange ring actions, ...) are registered as disabled entries with `Entry::planned` (`CommandsController::registerPlannedCommands`). The
  palette and the Keyboard page list them (palette: `(not built yet)`), a key bound to one only says "X is not built yet", `commandWired` is false for them, and
  `curvy.commands.list()` shows them with `enabled` False. When one is built, replace its entry in `registerCommands` (a real `commands_->add` before
  `registerPlannedCommands`, which skips ids that exist) and delete it from the `planned` list.
- Not done here (the three below were built afterwards): tool gesture keys as context bindings.

## What the phase 8 leftovers built (2026-11-22)

- **Key sequences** (two keys one after the other, "Ctrl+K, Ctrl+C"). newui: `ActionBinding::secondKey` / `secondMask` (`isSequence()`),
  `ActionMatcher::findSequence` and `startsSequence` (`find` ignores key sequence bindings), and the hotkey router (then `RunLoop`, now `UIInputManager`)
  keeps one first key: a key that matches no key combination binding but starts an active key sequence is swallowed and waits; the next non-modifier key
  completes the sequence or just cancels (swallowed either way, so Esc cancels and a wrong key does not leak into the view); `onWaitingForSecondKey(bool,
  key, mask)` lets the app show "Ctrl+K, ..." (curvy puts it in the status bar). A key combination binding that matches always wins over a key sequence
  with the same first key. curvy: `KeyMap::Key` has `secondKey` / `secondMask` (`isSequence()`), `parseKey` / `formatKey` read and write
  `"Ctrl+K, Ctrl+C"` (the comma key is `"Ctrl+,"`, a separator is a `", "` not directly after a `+`), `isReserved` checks both keys, `allowedIn` only the
  first, `KeyMap::clashes` (equal keys, or a key combination against a key sequence's first key) drives `conflicts` and the Keyboard page,
  `CommandRegistry::Binding` carries the second key so defaults and `register(shortcut="Ctrl+K, Q")` work, `keymap.json5` stores the text form.
  Keyboard page: a **Then key** button (`keyboardSecondKey`) next to Add turns the captured key into a key sequence's first key and the capture field
  takes the second (`KeyboardPage::startSequence`, `waitingForSecondKey`; the field shows `Ctrl+K, ...` meanwhile). Two keys at most.
- **Startup scripts**: `startup/*.py` next to `settings.json5`, run in name order at launch (`ScriptingController::runStartupScripts`; see docs/py-curvy-module.md).
- **`commands.unregister(id)`**: removes a script's command (`CommandRegistry::remove`, `KeyMap::removeDefaults`, `ScriptingController::removeScriptCommand`; the
  Actions are a `std::list` now). Built-in commands are refused.
- Tests: curvyTests 1062 (keymap 7, registry 1, Keyboard page 3, Python 2), newui_tests 1760 (3 key sequence matcher tests). The key sequence dispatch (then in
  `RunLoop::run`; since CQ-06 `UIInputManager::routeHotkeyDown`, unit tested in newui `test_hotkeys.cpp`) and the startup runner had no unit test; the
  GUI script `test_curvy_keyboard.py` drives a key sequence through the real keyboard.

## What phase 7 built (2026-11-22)

- `curvy.commands`: `list(search=None)`, `get(id)`, `run(id)`, `shortcut(id, context=None)`, `set_shortcut(id, keys, context=None)`, `reset(id)`,
  `contexts()`, and `Command` snapshots (`id`, `title`, `category`, `enabled`, `shortcuts`). Details, the `ScriptCommandHost` hook and the undo / busy
  rules are in `docs/py-curvy-module.md` ("Commands"). Shortcut changes re-bind the Actions and save `keymap.json5`, like the Keyboard page.
- Tests: 5 in `tests/test_scriptmodule.cpp`. Scripts cannot register their own commands yet (phase 8).

## What phase 6 built (2026-11-22)

- Mockup `docs/mockups/settingsKeyboard.html` (fragment, preview.css, amber selection) converted to a page card `pageKeyboard` + nav button `navKeyboard` in
  `Resources/settings.newui` (`settings.html` is older than the `.newui`, so the dialog is not reconverted; the fragment was spliced in).
- `KeyboardPage` (`include/curvy/ui/dialogs/keyboardpage.h`, `src/ui/dialogs/keyboardpage.cpp`): searchable command list (rows `Redo   [Ctrl+Y, Ctrl+Shift+Z]`), a context filter
  (only commands with a key in that context), the selected command's editor (context dropdown, keys, capture field, Add / Unbind / Reset command /
  Reset all keys), and a conflict line (same context: "already used by"; overlapping context: "also used by ...; the more specific context wins").
  The capture field takes the next key combination (Tab included); Esc, Space and bare modifiers are refused with a note.
  Since CQ-02 step 9 (2026-12-09) the page is a `SubView`: the session makes it and it takes the place of the loaded `pageKeyboard`
  (`curvy::takePlaceOf`, `ui/widgets/placeholder.h`), keeping its name, place among the cards and controls; edits raise its `onChanged`.
- `SettingsDialog::run` takes an optional `Keyboard` (commands, the real KeyMap, the context tree, an apply callback). The page edits a working copy;
  every edit calls `WorkspaceController::applyKeyMap` (re-binds each Action live), OK keeps it and writes `keymap.json5`, Cancel re-applies the original.
  The footer "Reset page" on the Keyboard page resets all keys. `SettingsPage::Keyboard` exists but `Settings::resetPage` does nothing for it.
- Ring slots: `RadialSlot::shortcut` (filled by `showRing` from the key map, first key outside the ring / textInput contexts) is drawn as a small chip
  under the slot while the pointer is on it. The slot's own ring letter chip is unchanged.
- Tests: `tests/test_keyboardpage.cpp` (8). Not tried live; GUI suite for the page not written.

## What phases 4 and 5 built (2026-11-22)

- Phase 4: `CommandRegistry::Entry::bindings` (default keys as context name + key + mask). `WorkspaceController::registerActions()` (called after
  `registerCommands()`, in `frameDidLoad`: the order matters, the registry must be full) makes one `newui::Action` per entry and registers all of them
  with the run loop. `activeContexts()` gives `ring` (menu open), `textInput` (a TextControl focused), `trace`/`canvas` (canvas focused, a trace tool
  current or not), `graph` (graph view focused), else none (global only). Bound now: `edit.undo` / `edit.redo` (global), `text.undo` / `text.redo`
  (textInput), `edit.selectAll` (canvas), `view.graph` Tab (graph). Canvas Tab and the tool / ring keys stay in `filterKey`.
- Phase 5: `KeyMap` (`include/curvy/services/keymap.h`, `src/services/keymap.cpp`). Defaults come from the registry; an override replaces the keys of one command in one
  context (empty list = unbound); setting the defaults again drops the override. `parseKey` / `formatKey` ("Ctrl+Shift+Z", "F5", "["; Esc, Space and
  modifier-only keys are refused), `conflicts(tree)` (same key in contexts where one is the other or its ancestor; `shadows` is true when the contexts
  differ, which is normal: the deeper context wins), `applyTo(action, command)`, `toText` / `fromText` / `load` / `save`.
- File: `keymap.json5` next to `settings.json5`, overrides only: `{ bindings: [ { command, context, keys: ["Ctrl+Y"] } ] }`. A list of entries, not an
  object keyed by command, because the newui json5 reader only accepts identifier-like keys (a quoted `"edit.redo"` key fails to parse). Unknown
  commands, unparsable or reserved keys and wrong types are skipped per entry; a file that does not parse leaves the defaults.
- The controller loads it in `registerActions` only when it has a settings path (tests have none, so they never read the user's file). Saving and
  re-applying after an edit is for phase 6 (`keyMap_` is a member; `applyTo` re-binds an Action).

## What phase 3 built (2026-11-22, `3rdparty/newui`)

- `newui/actioncontext.h` + `src/actioncontext.cpp`: `ActionContext` (name-hash id, `global()` is the root), `ActionBinding {context, key, mask}`,
  `ActionContextTree` (`setParent`, `parent`, `depth`, `inherits`, `overlaps`; an unparented context sits under global; cycles are capped), and
  `ActionMatcher::find`, the keystroke lookup kept out of the message loop so it is testable.
- `Action::addBinding`, `clearBindings`, `bindings()` (the `hotkey()` as a global binding first, then the added ones). `hotkey()` /
  `setHotkey()` are unchanged.
- `RunLoop::contexts()` (the tree) and `setActiveContextsProvider(fn)`: `fn` returns the most specific active contexts on each keystroke; a binding
  is active when its context equals or is an ancestor of one of them. Deepest binding context wins, first registered on a tie. With no provider only
  global bindings match, so existing behaviour is unchanged.
- Tests: `unittests/test_actioncontext.cpp` (11). Conflict checks for the KeyMap use `overlaps`.

## What phase 2 built (2026-11-22)

- `CommandRegistry` (`include/curvy/services/commandregistry.h`, `src/services/commandregistry.cpp`): `add(id, title, category, handler)` returns the `Entry` (set
  `enabled` and `allowedWhileBusy` on it), `has`, `find`, `enabled`, `run`, `all`, `search` (every word, case-insensitive: the palette's filter).
  Plain values only, so the Python module can list and run entries. Duplicate or empty ids throw.
- `WorkspaceController::registerCommands()` registers every command that did something before, plus the ring and page commands; titles and
  categories come from `docs/command-index.md`. `runCommand` looks the id up, refuses non-`allowedWhileBusy` commands while a task runs, and says
  "not built yet" / "not wired yet" for an unknown id. The radial menu's `isEnabled` is `commands_.enabled`.
- Commands that are only ring slots with no handler yet (dimmed) are not registered. Registering them as disabled entries (so the palette can
  list them) is a later choice.
