# Actions, command registry and hotkeys: plan

Status: planned 2026-11-20, nothing built. Tracker row AC-01.

## Goal

Every command the editor performs goes through one registry and a `newui::Action`, so that hotkeys can be wired and the user can define their own,
per context. The keyboard is supplementary: the pen and the Space / pen rings stay the primary way to work.

## What the code does today (2026-11-20)

- Commands are strings. `WorkspaceController::runCommand` is an if/else chain of about 50 `command ==` tests; `commandWired` is a second, separate set
  that says which commands exist; ring slots (`kRings`, `kPages`) point at commands by string. The two lists can drift apart.
- Only Undo and Redo are `newui::Action`s (`historyActions_`, `registerHistoryActions`, registered with the `RunLoop`).
- Everything else is hard-coded in `filterKey` / `filterGraphKey` (Ctrl+A, Tab, Space, the recent-colour digits, `Tool::keyDown`). Ring letters
  ("R", "E", ...) are ring-local.
- `RunLoop` hotkeys: one key plus a modifier mask per Action, first match wins, no scopes, no chords, and they are matched before any view sees the key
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
8. Optional, later: command palette (Ctrl+Shift+P, almost free from the registry), scripts that register their own commands with a hotkey, chords
   (possible because we own the matcher), tool gesture keys as context bindings.

## Risks and limits

- `3rdparty/newui` is edited here (generic, small); the user commits it with the rest.
- Hotkeys follow virtual-key codes, so layout-dependent keys such as `[` need care.
- Single-letter tool defaults (V, R, E, ...) are a new behaviour to choose, not a migration: ask before choosing defaults.
- GUI tests for the Settings page: ask before running.

## Open questions

1. Separate `keymap.json5` (recommended) or a `keys` section in `settings.json5`?
2. Default single-key tool shortcuts, or only user-assigned ones?
3. Command palette and script-registered commands in this effort, or later phases?
