# Ring menu designer plan

Status: proposal, 2026-12-09; revised 2026-12-10 against curvy `v2` at `6fb7330` (`src/ui/workspace/ringscontroller.cpp`,
`include/curvy/ui/workspace/radialmenu.h`, `docs/ring-menus.md`). A working brief for Claude. **The owner makes all commits: Claude never commits
or pushes.** One stage per session.

## 1. Goal

See and arrange ring menus during development: which rings exist, their slots and order, each slot's key, command and option box, sub-rings,
and what the hub does. Today every change is a C++ edit to a `*Ring()` function plus a hand edit of `docs/ring-menus.md`, which drifts. Later the
same tool can become user-facing ring customization (Maya marking menus, Blender pie menus).

## 2. What is there now (read 2026-12-10)

- **The ring type is already plain data.** `RadialRing` = `title` (hub name), `caption` (under the hub's "..."), `hubCommand`, `slots`, `bottomSlot`
  (turns the ring so that slot sits at the bottom; -1 = slot 0 at the top). `RadialSlot` = `label`, `key` (picked while the ring is open),
  `command`, `optionsCommand` (the option box; Shift + key runs it). `shortcut` is filled in by `showRing` from the key map and is not stored.
- **Rings are made by 16 functions.** 12 are listed in `kRings` and registered as `ring.*` commands by `registerRingCommands`; 3 timeline sub-rings
  are in `kTimelineRings` (they open where the timeline ring opened, `timelineAt_`); `timelineRing(title, curves)` and `nodeRing(name)` are built
  on the fly.
- **Sub-rings are ordinary commands.** A slot or hub whose command is `ring.x` opens ring x; "Back" is a hub command naming the parent. No `ring`
  field is needed in the model.
- **Slot count varies: 3 to 9** (Import 3, New 7, Create 9, View 9). `radiallayout::slotCenter(index, count, phase)` spaces the slots evenly, so
  adding or removing a slot moves every other slot's direction.
- **Which ring opens is behaviour, not data.** `openRing` checks, in order: pointer over the timeline, graph shown (node ring, or "Select a node
  first"), no document, a trace tool current, a shape under the pointer (selects it first), page vs grey workspace. These need hit tests.
- **Two rings have live text.** The node ring's title is the node's name; the timeline ring's title is "N keys" or "Timeline", and its Curves slot
  reads "Keys" in Curves mode.
- **Placeholder commands exist.** `CommandRegistry::Entry::planned` marks commands listed before their implementation (tool.rect, object.group,
  card.color, file.exportPdf, ...). They are registered, so they are not "unknown" to validation.
- **The ruler menu is a regular popup menu** (`rulerMenuEntries`, `PanelMenuEntry` with lambdas for units and guides), not a ring. It stays out of
  the model.
- **The key map is the precedent to copy.** `KeyMap` keeps the registry's defaults plus the user's overrides, saves only the overrides in
  `keymap.json5` next to `settings.json5`, and is used the same way by Python and the Keyboard settings page. Rings should work the same way.

## 3. Principles

- **Rings are data, not code.** The designer only edits a model; it never builds rings itself.
- **Slots and hubs refer to commands by `CommandRegistry` id.** No lambdas or behaviour in ring definitions.
- **The context logic stays in code; the file says which ring each context opens.** `openRing` keeps its hit tests and order, but looks the ring
  up by context name instead of calling `createRing()` and the rest.
- **One owner.** `RingsController` owns the ring set and the ring view. The designer is a separate controller that edits the set through
  `RingsController`'s API.
- **Preview with the real `RadialMenu`**, never a second renderer.
- **Directions are stable within a slot count** (see decision 1).
- Keep it small. If a stage needs new framework features, stop and decide whether they belong in newui.

## 4. Data model

### 4.1 Files

- Shipped defaults: `Resources/rings.json5` (json5 like the settings, key map and `.curvy` files; read with the same reader).
- User overrides: `rings.json5` next to `settings.json5`, holding only what the user changed (as `keymap.json5` does).
- Effective rings = defaults with overrides applied per ring and per slot, so a new release can change defaults the user did not touch.
- A `version` field from the start.

### 4.2 Schema

Matches `RadialRing` / `RadialSlot` one to one, so loading is a copy:

```json5
{
  version: 1,
  contexts: {                       // which ring each openRing case shows; the order of the cases stays in code
    timeline: "ring.timeline", node: "ring.node", noDocument: "ring.new", tracing: "ring.trace",
    overShape: "ring.object", page: "ring.create", workspace: "ring.document",
  },
  rings: [
    {
      id: "ring.create",            // also the command that opens it
      title: "Create",
      caption: "Shape options...", hub: "dialog.shape",
      slots: [
        { label: "Rectangle", key: "R", command: "tool.rect" },
        { label: "Polygon", key: "P", command: "tool.polygon", options: "options.polygon" },
        null,                       // an empty position (decision 1)
        // ...
      ],
    },
    {
      id: "ring.timelineEase", title: "Ease", caption: "Back", hub: "ring.timeline",
      openAt: "parent",             // opens where ring.timeline opened (today kTimelineRings / timelineAt_); default "pointer"
      slots: [ /* ... */ ],
    },
    {
      id: "ring.node", title: "{node}",    // live title, filled by the opener
      caption: "Data...", hub: "graph.data", slots: [ /* ... */ ],
    },
  ],
}
```

- `bottomSlot` is kept as an optional field (only the New ring uses it today).
- **Live text**: a `{token}` in `title` filled by whoever opens the ring (`{node}`, `{timeline}`), and a slot label taken from the command
  whenever the command reports one (`CommandRegistry::Entry::label`; decision 3), so the file needs no flag for it.
- No `context` field per ring and no `ring` field per slot: contexts are in `contexts`, and sub-rings are `ring.*` commands.
- No `icon` yet: `RadialSlot` has no icon. Add the field when the ring view draws icons.

### 4.3 Validation at load

Report (log, and the status line in debug builds); never crash. Skip the bad entry and keep the rest of the ring:

- unknown command id (in a slot, an option box or a hub); a `ring.*` command naming no ring; a sub-ring cycle that no "Back" breaks is fine,
  so only report a ring that no context and no other ring can reach
- **two slots with the same key in one ring**, or a key that is not one letter or digit (what `RingsController::keyName` can produce)
- a `contexts` entry naming no ring, or a context name `openRing` does not know
- more slots than the layout allows (decision 1)
- a ring whose slots are all unknown or `planned`: a warning, not an error, since planned slots are how held features are shown

## 5. Stages

### Stage 1: rings from data, identical to today

1. Add `RingSet` (plain data in `services/`, like `KeyMap`: load, merge, save, validate; no views). `RadialRing` and `RadialSlot` stay as they
   are; `RingSet` hands out `RadialRing` values.
2. Write `Resources/rings.json5` so every ring comes out exactly as the `*Ring()` functions make it today, including the node and timeline rings.
3. `registerRingCommands` registers one `ring.*` command per ring in the set (replacing `kRings` and `kTimelineRings`); `openAt: "parent"`
   replaces the timeline special case. `openRing` asks `RingSet` for `contexts.<name>`; `nodeRing` and `timelineRing` become lookups with the
   title token filled in. Delete the 16 functions.
4. Startup order stays the same: commands are registered before rings are resolved (the menu's `isEnabled` depends on it). Validation runs
   after registration.
5. A `rings.reload` command re-reads both files and reopens nothing.

Acceptance: `test_ringscontroller.cpp`, the ring checks in `test_canvasselect.cpp` and `test_timelinekeys.cpp`, and the ring GUI scripts pass
unchanged; a snapshot test compares every ring from the file with the old functions' output (keep a copy of them in the test until stage 1 is
committed, then delete it); one validation test per rule in 4.3.

**Stage 1 as built (2026-12-10, WR-10, uncommitted):**

- `RadialSlot` / `RadialRing` moved from `ui/workspace/radialmenu.h` to `include/curvy/services/ringset.h` (the `services` layer cannot include
  `ui`). `RadialRing` gained `id` and `openAtParent`; `RadialSlot::isGap()` is an empty command.
- `RingSet` (`src/services/ringset.cpp`): `fromText` / `load`, `find`, `ringFor(context)`, `commandForKey`, `problems()` (what reading found) and
  `check(registry)` (what the rings ask of the commands). No saving yet (stage 2).
- Validation as built differs from 4.3 in one place: a slot with an **unknown command is kept** (shown dimmed, as an unregistered command always
  was) and reported, because a script may register it later; a repeated or malformed key is cleared, slots past `maxSlots` (12) are left out.
- `openAt: "parent"` opens at the point **the last ring** opened (`openedAt_`), replacing `timelineAt_`; `ring.timeline` and its three sub-rings
  carry it.
- Live text: `{timeline}` and `{node}` title tokens, filled in `showRing`; `CommandRegistry::Entry::label` (a function, empty = the slot's own
  label) gives the Curves/Keys slot its text, replacing the `timelineCurves` delegate. A checked state is not built: it needs a look (mockup first).
- `ring.node` is now a command like the rest. The graph view's bare node keys ask `GraphController::nodeKeyCommand` (answered from the `node`
  context's ring) instead of calling the deleted `nodeRing`.
- Problems go to the message log (source `rings`), not to the status line.
- The json5 reader reads `null` as the number 0, so a number in a slot list counts as a gap.
- Python (`curvy.rings`) and `Entry::label` in the `curvy` module wait for stage 2.

### Stage 2: user overrides and the generated doc

1. Overrides in `rings.json5` next to the settings: an override replaces a ring's fields or one slot; an explicit `null` removes a slot. A
   "reset ring to default" command.
2. Python: `curvy.rings` (list, get, set_slot, reset), the same shape as `curvy.commands`, so a startup script can customize rings.
3. `tools/ringsDoc.py` writes section 2 of `docs/ring-menus.md` (the rings and their slots) from `Resources/rings.json5`, so the doc stops
   drifting. The prose sections stay hand-written.

Acceptance: a round-trip test; a changed default shows through for slots the user did not touch; a Python test per call.

**Stage 2 as built (2026-12-11, WR-11, uncommitted):**

- `RingSet` keeps the defaults (`fromText` / `load`, `findDefault`) and the overrides apart and rebuilds the effective rings after each change. An
  override holds a ring's `title`, `caption` and `hub` (each optional) and single slots by index; a slot with no command is a gap. `openAt` and
  `bottomSlot` cannot be overridden. Setting what the default holds drops that override, so the file only ever lists real changes.
- The override file is `rings.json5` beside `settings.json5` (`CommandsController::userFilePath`, shared with `keymap.json5`): `{ version, contexts:
  { page: "ring.x" }, rings: [ { id, title?, caption?, hub?, slots: [ { index, label, key, command, options } ] } ] }`. A slot is an entry with an
  `index`, not a list position, because the json5 reader reads `null` as 0 and an entry with no command is the gap. A window without a settings path
  (the tests) reads and writes none. Saving with no overrides deletes the file.
- An index past a ring's last slot adds slots (gaps between); trailing gaps past the shipped count are trimmed, so a gap there changes nothing.
- When a newer default gives a slot the key a user's slot has, the user's slot keeps it and the default slot loses it (a warning in the log).
- An override for a ring or context the defaults no longer have is kept (saved again) but not applied, as the key map keeps keys of commands not
  registered yet.
- The "reset ring to default" command is `rings.resetAll` (every ring and context): a command has no argument to name one ring. One ring or context
  is reset from Python (`curvy.rings.reset`, `reset_context`).
- Python: `curvy.rings` (`list`, `get(id, shipped)`, `set_slot`, `set_ring`, `contexts`, `set_context`, `reset`, `reset_context`, `reset_all`,
  `problems`) through `ScriptRings`, which `RingsController` implements; `Command.label` in `curvy.commands`. Documented in `docs/py-curvy-module.md`.
- `tools/ringsDoc.py` rewrites section 2 of `docs/ring-menus.md` from `Resources/rings.json5` (a small json5-to-JSON step, no json5 module is
  installed); `--check` exits 1 when the section is stale, `--print` shows it. The old hand-written section 2 (and its paragraph about reaching trace
  tools through Rulers, which described the layout before the Trace ring) was replaced.
- Tests: `RingSetOverrides` (11) in `test_ringset.cpp`, `RingsOverridesTest` (2, a window with a settings folder) in `test_ringscontroller.cpp`,
  seven `ScriptModule.rings*` and `aCommandGivesTheLabelItReportsNow` in `test_scriptmodule.cpp`.

### Stage 3: the designer

Mock it up first (extend `docs/mockups/ringMenus.html`, which already plays the rings), then build a `RingDesignerController` with its own
panel or window, opened by a command (debug builds at first).

- **Preview**: a real `RadialMenu` in the panel, showing the selected ring. "Live enabled state" shows `isEnabled` against the current selection.
- **Ring list**: every ring, grouped by the context that opens it, sub-rings nested under the ring whose slot opens them. New, duplicate, delete.
- **Command list**: searchable from `CommandRegistry`, by category, with planned commands marked. Drag into a slot; drag between slots to swap;
  drag out to clear.
- **Slot inspector**: label, key (refuses a key already used in the ring), command, option-box command, "inherited / overridden" marker.
- **Hub inspector**: title, caption, hub command.
- **Coverage view**: commands no ring, key binding or menu reaches; commands reachable from several rings. Planned commands listed apart.
- **Try it**: open the edited ring at the pointer and use it as normal (flick and release); show which command would run instead of running it
  (`onCommand` goes to the designer while trying).
- Save writes the user override file; "Save as default" (debug only) writes `Resources/rings.json5`.
- Undo inside the designer: its own small history, not the document's undo.

Acceptance: a GUI script that drags a command into a slot, saves, reloads, opens the ring on the canvas and checks the slot; a coverage test
against a known registry.

**Stage 3 mockup (2026-12-11, WR-12): `docs/mockups/ringDesigner.html`.** A new file rather than an extension of `ringMenus.html`: that page is
the 2026-11 trace-ring study with its own drawing simulation, and links to the new one. Playable in a browser with the real `Resources/rings.json5`
and the commands of `docs/command-index.md`; `#ring=ring.view&live` opens a ring with the live state shown, `&try` starts Try it.

- **A window of its own**, 1180 x 760: title bar (Undo / Redo of the designer's own history), three columns, footer (status, Show file, Revert,
  Save as default, Save).
- **Left**: the rings grouped by the context that opens them, sub-rings nested under the ring whose slot or hub opens them, then "nothing opens
  these"; an amber dot marks a changed ring, a "yours" badge a ring the user made. New / Duplicate / Delete (Delete only for the user's own rings;
  a shipped ring is reset instead). Below it the seven contexts, each with a drop-down of rings and a reset button.
- **Centre**: the ring as `RadialMenu` draws it (`ringPreview` is an empty view the real menu goes into). Click a slot or the hub to inspect it;
  drag a slot onto another to swap, out of the ring to make it a gap; drop a command on a slot or gap; double-click a sub-ring slot to go to that
  ring. Gaps show as dashed outlines here only. Planned commands are dashed, unknown ones red, changed slots carry an amber dot, and the slot
  index is beside each slot. The bar above says the slot count and warns when it differs from the shipped ring (every direction moved).
  **Add slot** appends a gap. **Live state** shows what the editor would: dimmed when disabled, the command's own label (Curves / Keys), the
  filled-in title, the key map's shortcut under the slot, and a **checked state: green fill and a tick** for toggles that are on (rulers,
  snapping, dimensions, ...). **Try it** makes the preview behave like the real ring (tap or key; Shift + key or the box for the option box;
  sub-rings and Back navigate) and the footer says which command would run instead of running it; Esc ends it.
- **Inspector** under the ring: Hub (title, caption, command; where it opens, read-only; Reset ring) and Slot (label, key, command, option box;
  "shipped" / "changed" / "yours"; what the shipped slot was; Make gap, Reset slot). A key already used in the ring is refused with a message.
- **Right**, three tabs: **Commands** (search, category, planned badge, the key, how many slots use it; drag or double-click), **Coverage**
  (reached by nothing, in several rings, planned and in a ring), **Problems** (the `RingSet::check` rules, live).
- **Show file** shows the override file a save would write (`RingSet::overridesToText`'s shape); Save as default (debug builds) would write the
  whole set to `Resources/rings.json5`.

Owner decisions 2026-12-11: **1** user rings (New / Duplicate / Delete) are built in stage 3; **2** a window; **3** the checked look is
approved (green fill and a tick); **4** `openAt` and `bottomSlot` stay read-only.

The questions as asked:

1. **New / Duplicate / Delete rings.** Stage 2 overrides cannot add a ring: an override for an id the defaults lack is kept but not applied.
   Building these needs user rings in `RingSet` (a whole ring in the override file, its `ring.*` command registered on load). In stage 3, or
   leave the three buttons out until stage 4?
2. **Window or dock panel.** The mockup is a window (the ring needs room). A panel in the right dock would be narrower than the inspector needs.
3. **The checked state look** (green fill and a tick, as `ringMenus.html` drew the snap toggles) is what every ring would show once commands
   report it. Approve, or another look?
4. **Overridable fields.** `openAt` and `bottomSlot` cannot be overridden (stage 2); the inspector shows them read-only. Keep it so?

The owner added while it was being built: it could be a non-modal dialog. It is one: a `newui::ToolFrame` (non-modal, owned by the main window,
always above it, no taskbar button, its close button hides it so the draft is kept), the kind of window the graph's Data table uses.

**Stage 3 as built (2026-12-11, WR-12).**

- **User rings in `RingSet`**: `addRing` / `removeRing` / `isUserRing`, kept whole in `rings.json5` under `userRings` (`readRing` / `writeRing`,
  the shipped file's shape). setSlot and setRing edit them in place (no override). A user ring with a shipped ring's id is ignored with a warning.
  removeRing turns slots that opened it into gaps (an override for a shipped ring) and drops a context that named it. `resetAll` removes them.
  `RingSet::uses()` and `coverage(registry, hasKey)` (built commands no ring and no key reach, commands in several places, planned commands a
  ring shows) are plain functions with tests. `toText()` writes the rings in use as a shipped file (Save as default).
- **Checked state**: `CommandRegistry::Entry::checked`; `showRing` fills `RadialSlot::checked`; `RadialMenu` draws a checked slot in the new
  `Theme::on` green with a tick before its label. The seven switches report it (`snap.toggle`, `view.toggleRulers`, `view.toggleGuides`,
  `view.lockGuides`, `view.toggleDimensions`, `view.toggleTrace`, `trace.toggleGuides`). Python `Command.checked`.
- **Commands for late rings**: `RingsController::defineRingCommands` (through `CommandsController::define`, which now returns the entry) adds a
  `ring.*` command for a ring made after startup and removes the command of one removed; `ringsChanged` runs it and fires `onRingsChanged`.
  `rings.reload` uses it too (it called `add` after `registerActions`, which only works before).
- **`RingDesignModel`** (`services`, a `newui::Model`): the draft (a `RingSet` copy), the ring and slot picked, `shownRing()` (with the gaps Add
  slot made, which the draft drops until a command fills one), every edit one undo step (a whole `RingSet` copy, small), `unsaved()` against the
  last `start` / `markSaved`.
- **`RingDesigner`** (`ui/workspace`, a `SubView`): loads `Resources/ringDesigner.newui` (converted from the mockup with `--fragment`; the
  Coverage and Problems pages are now hidden by the mockup's script, because the converter drops `display:none`). The preview is the real
  `RadialMenu` in a new **design mode** (`design(ring, picked)`: stays open, gaps drawn as outlines with a +, the picked slot lit, a press picks
  (`onPicked`), a drag from one slot onto another swaps them (`onMoved`), `setDropTarget` lights the slot under a dragged command).
  **Try it** opens it as the real ring; `onCommand` says what would run, a sub-ring of the draft opens in its place.
- **`RingsController`** owns the window (`openDesigner`, command `rings.designer`): Save copies the draft into the rings in use and runs
  `ringsChanged`; Revert starts the draft again; a change made elsewhere (a script, `rings.resetAll`) reaches the designer when it holds
  nothing unsaved. Show file puts the draft's override text in the message log. Save as default writes `Resources/rings.json5` in the source
  folder (`CURVY_SOURCE_DIR`), only in a build without `NDEBUG`; the button is hidden otherwise.

Differences from the mockup, all closed the same evening (owner: "finish off the open items"):

- The ring list is grouped by context (`ringOutline`, `services/ringdesignmodel.h`: a "WHEN <context>" heading, the ring, the rings its slots
  and hub open indented below it; a ring already listed is listed again as "(also above)"; then "NOTHING OPENS THESE"). A heading row
  cannot be picked.
- Contexts: a list row per context (`*` when changed), and under it one drop-down of rings and a Reset button acting on the row picked. A
  `ListView` row cannot hold its own drop-down, so the mockup was changed to this and converted again.
- A slot dragged out of the ring becomes a gap (`RadialMenu::onDraggedOut`); a double click on a slot or hub that opens a ring goes to that
  ring (`onDoubleClicked`).
- The preview writes each slot's index beside it, puts an amber dot on a slot that differs from the shipped one, draws a slot whose command
  does not exist in the new `Theme::danger` red (`RadialMenu::design`'s marks), and the bar above says the slot count and warns when it differs
  from the shipped ring's.

Tests: `RingSetUserRings.*` (4), `RingSetCoverage.*`, `RingSet.toTextWritesTheRingsInUseAsAShippedFile`, `RingDesignModel.*` (8),
`RingsOverridesTest.aRingOfYourOwnGetsItsCommandAndLosesItWhenRemoved`, `RingsOverridesTest.theDesignerEditsADraftThatSaveMakesTheRingsInUse`,
`RingsControllerTest.aSwitchThatIsOnIsCheckedInTheRing`, `ScriptModule.ringsAddAndRemoveRingsOfYourOwn`, `ScriptModule.aSwitchCommandSaysWhetherItIsOn`.
Acceptance GUI script `tests/gui/test_curvy_ringdesigner.py` (2026-12-11, OK): opens the designer from the palette, types "hide rulers" in the
command search, drags the first row onto the New ring's bottom slot (slot 3, key 4), checks Undo / Redo, saves, starts the editor again and
presses Space then 4 on the canvas: the rulers toggle instead of a square document starting. Writing it found two bugs the unit test missed
(the designer view was never made visible, and it and its preview had no size until the window was resized); the unit test checks both now.

**How to open it:** the command palette (Ctrl+Shift+P), "Design the ring menus" (`rings.designer`). No key and no ring slot yet.

Owner's look 2026-12-11: the UI looks good (nothing edited by hand yet). Stage 3 is done, and the differences from the mockup are closed
(tests `RingDesignModel.theOutlineListsRingsByContextWithTheRingsTheyOpen`, `aContextIsChangedAndResetAsOneUndoStepEach`,
`RingsControllerTest.theDesignerGroupsRingsSetsContextsAndTakesPreviewGestures`; the GUI script also drags a slot out of the ring and undoes it).
The GUI script waits the double-click time between two clicks on the same button: newui's Button takes the second click of a double click as
no click.

### Stage 4 (optional): user-facing

A "Rings" page in the Settings dialog next to Keyboard, without "Save as default"; import and export of a ring set.

Mockup `docs/mockups/settingsRings.html` (2026-12-11; converts with 0 errors, the usual warnings). The dialog's page is 538 x 570 and the
designer needs 1180 x 760, so the page does not hold the designer: it lists what differs from the shipped rings (rings changed, rings of
your own, contexts that open another ring), resets one or all, imports and exports a ring file, and has an "Open designer" button. Edits
apply as made and Cancel puts the rings back, as on the Keyboard page.

Owner decisions 2026-12-11 ("yes to all four"): **1** Settings holds the summary, resets and file buttons, the editing stays in the designer
window; **2** Export writes only the user's changes and own rings (the override file's shape), so a file keeps working when the shipped rings
change; **3** Import replaces the user's changes with the file's and lists what it skipped; **4** "Open designer" closes Settings as OK does,
then opens the designer. Also `rings.import` / `rings.export` commands and Python.

**Stage 4 as built (2026-12-11, WR-13).**

- `RingSet::importOverrides` / `exportOverrides` (a file that cannot be read or is not a json5 object is refused and changes nothing; export
  writes even with no changes), `differences()` (one `Difference` per changed ring, own ring and context, with a one-line summary and a slot by
  slot detail) and `resetDifference`.
- `RingsPage` (`ui/dialogs`, a `SubView`): loads `Resources/settingsRings.newui` (converted from the mockup with `--fragment`, colours mapped to
  theme roles as on the Keyboard page) in place of the `pageRings` placeholder that `settings.newui` now has, with the `navRings` button under
  Keyboard. It edits the dialog's working copy of the rings; `settingsdialog::Rings` applies it live (`RingsController::useRings`, which runs
  `ringsChanged`), Cancel applies the original, Reset page resets all rings. Import / Export ask through the page's `choosePath` query.
  An import says how many changes it brought, what it skipped, and how many slots name a command this editor does not have.
- `SettingsController::runDialog` and `registerDialogCommand` take the `RingsController` (none: no Rings page).
- Commands `rings.import` and `rings.export` (palette); Python `rings.import_file`, `rings.export_file`, `rings.differences`.

Tests: `RingSetFile.*` (3), `RingsPageTest.*` (5), `ScriptModule.ringsExportAndImportARingFileAndListTheDifferences`;
`KeyboardPageTest.thePageIsTheDialogsViewInThePlaceOfTheLoadedOne` now finds the Keyboard page by index (the Rings page comes after it).
GUI script `tests/gui/test_curvy_ringspage.py` (2026-12-11, OK): starts with a user ring file that makes the no-document context open the
View ring, exports it through the page and the native save dialog, resets and cancels (Space still opens View), resets and presses OK (New
again, the user's ring file gone), imports the exported file and presses OK (View again, saved). The Import / Export clicks use `settle=False`:
the file dialog's own loop does not answer the driver's idle check.

Storage, asked by the owner with the build ("maybe in the application settings we store the complete ring set, and a separate file that has
their custom settings?"): that is the arrangement already, except that the complete set ships with the program (`Resources/rings.json5`), and
only the user's own changes live in the settings folder (`rings.json5` beside `settings.json5`). Owner 2026-12-11: keep the storage as it is.

## 6. Decisions for the owner

Decided 2026-12-10: **1 = (c)** (even spacing, `null` gaps); **2 = allowed**, restorable per context; **3 = general live titles**: any command
can report its current label (and, later, a checked state), and every ring slot showing that command uses it, so `labelFromCommand` is not a
field; **4** = WR-10 to WR-13.

1. **Slot directions.** Today slots are spaced evenly by count, so adding a slot to an 8-slot ring moves every slot. Options:
   (a) keep it: the designer warns when a change alters the count;
   (b) fixed 8 positions with gaps (`null`) allowed, and a ring may declare 12 when it needs more; Create and View (9 today) become 12 or lose a
   slot;
   (c) as (a), but `null` gaps are allowed so a slot can be removed without moving the others.
   Recommended: **(c)**. It changes nothing today, and the designer can keep directions stable from now on.
2. **Contexts in the file**: may a user change which ring a context opens (the `contexts` map), or only edit the rings themselves?
   Recommended: allowed, with the default restorable per context.
3. **Live text**: is `{token}` titles plus `labelFromCommand` enough, or should command titles be able to change in general (a checked state, a
   toggle label)? Recommended: just these two until a third case appears.
4. **Tracker**: one row per stage (suggest WR-10 to WR-13 under "Workspace & rings"), stage 1 first, before TC-01.

## 7. Out of scope

- Gesture changes (flick speed, marking without opening).
- Keyboard shortcut editing (the key map has its own path; the coverage view only reads it).
- The ruler popup menu.
