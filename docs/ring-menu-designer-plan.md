# Ring menu designer plan

Status: proposal, 2026-12-09. Written without reading the current ring code; the only source is the WorkspaceController restructure plan (`kRings` loop in `registerCommands`, `openRing`, `showRing`, `ringPoint`, `handleRingCommand`, `nodeRing`, `rulerMenuEntries`, `showRulerMenu`). **Read that code first and adjust names and stage boundaries to what is actually there.**

## 1. Goal

See and arrange ring menus graphically during development: which rings exist, slot count and positions, item order, which command each slot runs, which slots have a tool-options (preference) menu, sub-rings, and what the centre hub does. Later the same tool can become user-facing ring customization (as in Maya marking menus and Blender pie menus).

## 2. Principles

- **Rings are data, not code.** The designer only edits a model; it never builds rings itself.
- **Slots refer to commands by `CommandRegistry` id.** No lambdas or behaviour in ring definitions.
- **One owner.** `RingsController` (restructure stage 6) owns the ring model and the ring view. The designer is a separate controller that edits the model through `RingsController`'s API.
- **Preview with the real ring view**, never a second renderer.
- **Fixed compass positions.** Muscle memory depends on direction. Changing what is in one slot must never move another item.
- Keep it small. If a stage starts needing new framework features, stop and decide whether they belong in newui (lifetime and ownership work goes in newui, not curvy).

## 3. Data model

### 3.1 File

Shipped defaults in a resource file (e.g. `resources/rings.json`), plus a user override layer stored next to settings. Effective rings = defaults with user overrides applied per ring and per slot, so a new release can change defaults without overwriting user edits. Keep a format `version` field from the start.

### 3.2 Schema (sketch)

```json
{
  "version": 1,
  "rings": [
    {
      "id": "canvas.main",
      "label": "Canvas",
      "context": "canvas",
      "positions": 8,
      "startAngle": 90,
      "hub": { "command": "tool.select", "label": "Select" },
      "slots": [
        { "pos": 0, "command": "tool.pen" , "options": true },
        { "pos": 2, "command": "tool.shape", "ring": "canvas.shapes" },
        { "pos": 4, "command": "edit.undo", "label": "Undo", "icon": "undo" }
      ]
    }
  ]
}
```

- `context`: when the ring can open (canvas, node in graph view, ruler, ...). Map from the existing `nodeRing` / ruler / canvas cases.
- `positions`: 4 or 8 (maybe 12 later). Slots use `pos` indices; gaps are allowed and drawn empty.
- `startAngle`, direction (clockwise) fixed globally unless a ring really needs otherwise.
- Slot fields: `command` (required unless `ring` only), optional `label` / `icon` overrides (default comes from the command), `options` (has a tool-preference menu), `ring` (opens a sub-ring).
- `hub`: command run on click-release in the centre, or `null` for "cancel".

### 3.3 Validation at load

Report (log + status line in dev builds, never crash):
- unknown command id, unknown sub-ring id, sub-ring cycles
- duplicate `pos` within a ring, `pos` out of range
- `options: true` on a command whose tool has no options panel
- a ring where every slot is a missing command

Unknown entries are skipped; the rest of the ring still loads.

## 4. Stages

### Stage 1: move rings to data (do now)

1. Read the `kRings` loop and the ring functions; list every ring, its context and its entries. Note anything behavioural hidden in the table (inline lambdas, special cases in `handleRingCommand`) and turn each into a registered command first.
2. Add a `RingSet` model (plain data, load/save/validate) and load it from the default file at startup, in the place `kRings` is used now. Startup order stays the same: commands are registered before rings are resolved (the restructure plan notes the ring menu's `isEnabled` depends on this).
3. Write the default file so the rings come out **identical** to today.
4. Add a `rings.reload` command (dev builds, or always) that reloads the file and rebuilds the rings. Optionally a file watcher.

Acceptance: existing ring tests and GUI ring tests pass unchanged; a unit test loads the default file and compares it to a snapshot of the old table; validation tests for each error in 3.3.

### Stage 2: user override layer

1. Save and load overrides; merge rules per ring and per slot (override replaces a slot; an explicit `null` removes one).
2. A "reset ring to default" command.

Acceptance: round-trip test; a changed default shows through for slots the user did not touch.

### Stage 3: designer (do when tools come back from `main`)

A `RingDesignerController` with its own panel or window, opened by a command (dev-only at first).

- **Preview**: the real ring view, rendered static in the panel, at the selected ring. Toggle "live enabled state" to show `isEnabled` against the current selection.
- **Ring list**: all rings, grouped by context, with sub-ring nesting. New / duplicate / delete ring.
- **Command list**: searchable from `CommandRegistry`, with category. Drag into a slot; drag between slots to swap; drag out to clear.
- **Slot inspector**: command, label and icon override, options flag, sub-ring, and an "inherited from default / overridden" marker.
- **Hub inspector**: hub command or cancel.
- **Positions**: 4/8 switch. Changing it maps old slots to the nearest new compass direction and warns about any item that moved.
- **Coverage view**: commands not reachable by any ring or key binding; commands bound in several places.
- **Try it**: open the edited ring at the cursor and use it as normal (flick and release), without running commands, just showing which would run.
- Save writes the user override layer; "save as default" (dev only) writes the shipped file.
- Undo inside the designer (its own small history; it is not document undo).

Acceptance: GUI script that drags a command into a slot, saves, reloads, opens the ring on the canvas and checks the item is there; coverage view test against a known registry.

### Stage 4 (optional): user-facing

Expose the designer from settings, hide "save as default", add import/export of a ring set.

## 5. Open questions

- Is the ruler menu a ring or a regular menu? If regular, leave it out of the model.
- Should rings be per-tool (the active tool adds its own ring) or only per context? If per-tool, add a `tool` field to `context`.
- Labels and icons: does the ring view need icons now, or text only until icon assets exist?
- Where does the file live in tests (`testsupport.h`) so tests do not depend on the user's overrides? Tests should load defaults only.

## 6. Out of scope

- Gesture recognition changes (flick speed, marking without opening).
- Keyboard shortcut editing (the key map already has its own path; the coverage view only reads it).
