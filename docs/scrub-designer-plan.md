# Scrub designer plan

Status: **approved by the owner, 2026-12-13** (decisions in section 6). Written against curvy `v2` at `6c1d72d` (shell plan S5 steps 0-2 committed; step 3, `SelectScrub`, in progress).
A working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One stage per session. Follows the ring designer
(`docs/ring-menu-designer-plan.md`, WR-10 to WR-13) on purpose: same layering (data set, overrides, Python, designer, Settings page), so the
two read and work alike.

## 1. Goal

Let a person choose what the scrub HUD offers: which numbers each kind of node shows on the outline and the fill, under which key, in which
order, with what name, range, speed and snaps. Today that is fixed in C++: `tagParam(..., "scrub:...")` calls in `appearancenode.cpp` (fill
and stroke) and in jitnodes' `topologyNodes.cpp` (the circle's radius). Changing a key means a rebuild, and jitnodes carries tags that only
curvy's HUD reads.

## 2. What is there now (read 2026-12-13)

- **The entry model is already plain data.** `ScrubEntry` (`include/curvy/document/scrubtags.h`): key, label, node, param, channel (value,
  or a colour group's hue / saturation / brightness), range, rate, scale, unit, digits, snaps, `expression`.
- **Entries come from parameter tags.** `scrub:<key>`, `scrubName:`, `scrubRange:`, `scrubRate:`, `snaps:`, with `min:` / `max:` /
  `unit:` as fallbacks. `scrubEntriesOf(document, node)` reads one node's tags; `scrubEntries(document, node, part)` walks the shape's chain
  (stroke nodes for the outline, fill nodes for the fill, the other nodes for both; a later key wins).
- **Two kinds of tag.** Declared tags (`tagParam` in a node type's constructor, the same on every node of that type) and a person's own tags
  on one node (`ptags`, saved since DG-24 was fixed in S5 step 0). A person can already add `scrub:` tags to one node in the Node panel.
- **The order in the chip is parameter order.** The screenshot of 2026-12-13 shows Outline: O opacity, H hue, W width.
- **The ring designer is the model to copy:** `RingSet` (plain data in `services/`: defaults from `Resources/rings.json5`, the user's
  overrides in `rings.json5` next to the settings, only overrides saved, `problems()` for what could not be used), `RingDesignModel` (a
  `newui::Model` holding a draft with its own undo), `RingDesigner` (a `SubView` in its own window), a Rings page in Settings, `curvy.rings`
  in Python, `rings.reload` / `rings.designer` commands.

## 3. Principles

- **Per node type is data, per node is tags.** What every stroke offers comes from a data file a person can change; what one shape offers
  beyond that stays a tag on that node (the Node panel), as now.
- **One reader.** `scrubEntriesOf` asks one place for a node's entries: the node's own tags first, then the type's entries from the set. The
  HUD, S8's context strip and Python all go through it.
- **jitnodes knows nothing of scrubbing.** Its `scrub*` tags move into curvy's data file; jitnodes keeps the general tags (`unit:`, `min:`,
  `max:`, `group:`, `kind:color`) that any editor may read.
- **The designer edits a draft.** Nothing reaches the live HUD until Save, as in the ring designer.
- **Preview with the real chip and card painting** (`SelectScrub`'s overlay), never a second renderer.

## 4. Data model

### 4.1 Files

- Shipped defaults: `Resources/scrubs.json5`.
- User overrides: `scrubs.json5` next to `settings.json5` (`CommandRegistry::userFilePath`, as `rings.json5`), only what the person changed.
- Effective set = defaults with overrides applied per node type and per entry.

### 4.2 Schema

```json5
{
  version: 1,
  types: {
    curvyStroke: [
      { key: "W", param: "width", name: "Width", range: [0.5, 40], rate: 0.08, unit: " pt", digits: 1, snaps: [1, 2, 4, 8, 16, 32] },
      { key: "O", param: "opacity", name: "Opacity", rate: 0.004, snaps: [0, 0.25, 0.5, 0.75, 1] },
      { key: "H", group: "color", channel: "hue" },
    ],
    curvyFill: [
      { key: "O", param: "opacity", name: "Opacity", rate: 0.004, snaps: [0, 0.25, 0.5, 0.75, 1] },
      { key: "H", group: "color", channel: "hue" },
      { key: "B", group: "color", channel: "brightness" },
    ],
    circle: [ { key: "R", param: "radius", low: 0.5, rate: 0.5, part: "both" } ],
  },
}
```

- Values are stored values, as the tags have them today (opacity 0..1); the chip's unit and scale (0..1 shown as %) come from the parameter's
  `unit:` / `quantity:` tags as now, or `scale` / `unit` / `digits` in the entry.
- The array order is the chip's order.
- A field left out falls back as today: name from the parameter, range from `min:` / `max:` / floatMinimum / floatMaximum, rate from `unit:`.
- `part`: `outline`, `fill` or `both`. Default as today: a stroke node's entries go on the outline, a fill node's on the fill, other nodes'
  on both. Set it to put, say, a generator's corner radius on the outline only.
- An override replaces one type's list or one entry (matched by `param` / `group` + `channel`); `null` removes an entry; `"key": ""` keeps the
  entry but takes its key away.
- Node types are jitnodes type names (`Node::typeName()`); entries name parameters as the type declares them.

### 4.3 Validation at load (into `problems()`, never a crash)

- an unknown node type or parameter, a colour channel on a parameter that is not in a `kind:color` group
- a key that is not one letter or digit; **two entries of one type with the same key**
- a range with low above high; a rate of zero or less; snaps outside the range
- across a typical chain (each stroke type with each fill type and each generator): two types giving the same key to the same part, so
  "later in the chain wins" would hide one. A warning, not an error: it may be what the person wants.

## 5. Stages

### Stage 1: scrubs from data, identical to today (WR-25)

1. `ScrubSet` in `services/` (plain data, like `RingSet`): load the defaults, load / save overrides, the effective entries per node type,
   `problems()`. Its entries are the `ScrubEntry` fields minus node and expression (a "template" the reader fills in).
2. `Resources/scrubs.json5` written so every node gives exactly the entries it gives today.
3. `scrubEntriesOf(document, node)`: the node's own tags (`ptags` and anything a person added), then the set's entries for its type; an own
   tag with the same key as a type entry replaces it. `scrubEntries` (the chain walk) does not change.
4. Remove the `scrub*` `tagParam` calls from `appearancenode.cpp` and from jitnodes' `topologyNodes.cpp` (a jitnodes commit; its tests too).
5. Commands `scrubs.reload` (read both files again). `SelectScrub` and the strip read entries per hover, so nothing to refresh.

Acceptance: a snapshot test listing every node type's entries before and after (keep the old output in the test until stage 1 is committed);
`ScrubTagsTest` and the S5 tests pass unchanged; one test per validation rule; a node's own tag still overrides its type.

**Built (2026-12-13).**
- `ScrubSet` (`include/curvy/services/scrubset.h`, `@reflect ignore=true`) is held by value by `ScrubsController` (moved there from `CanvasInputController` on 2026-12-13). `loadScrubs()`
  reads `Resources/scrubs.json5`, then the user's `scrubs.json5` (`CommandRegistry::userFilePath`) if there is one. Problems go to the message
  log under "scrubs". The workspace calls it, and `registerScrubCommands()` (`scrubs.reload`), right after the ring commands.
- `ScrubTemplate` and `ScrubTypes` (type name to its templates) sit in `document/scrubtags.h`. That is because the document cannot include
  `services`. `GraphDocument::setScrubTypes(shared_ptr<const ScrubTypes>)` hands the set's current list to the document, and
  `scrubEntriesOf(document, node)` reads it from there. Its signature is unchanged, so `SelectScrub` and `doc.scrubs` in Python need
  nothing. A document with no set gives only the node's own tags (a test's bare document; `ScriptModule` gives it the shipped file).
- `scrubEntries` takes an entry's `part` when one is given. Without one it is as before.
- What the json5 reader decided:
  - It reads `null` as the number 0. So an open range end is written by giving only `low` or only `high` (`range: [low, high]` needs both).
    In an override, `null` (read as 0) or `false` removes an entry.
  - It allows only identifier characters in keys, even quoted. So an override names a colour entry `color_hue` / `color_saturation` /
    `color_brightness`, not `color.hue`.
- Override file (stage 1 reads it; stage 2 edits it): `{ version: 1, types: { <type>: [ ...entries ] | { <id>: { fields } | null } } }`.
  - A list replaces the type's list.
  - An object changes entries by id (the param, or `<group>_<channel>`): the given fields replace the default's, `null` removes the entry,
    `key: ""` keeps it without a key, and an id the defaults lack is added.
  - `overridesToText()` writes only what differs.
- Tests: `ScrubTagsTest.everyNodeTypeGivesTheEntriesItGaveBeforeTheScrubSet` (the before list, to remove once committed) and `ScrubSetTest`
  (each rule, a missing file, overrides and their round trip, own tag over type entry).

### Stage 2: overrides, Python, generated doc (WR-26)

1. Overrides in the user's `scrubs.json5`; "reset type" and "reset entry".
2. Python `curvy.scrubs`: `types()`, `entries(type)`, `set_entry(type, param, **fields)`, `remove_entry`, `reset(type)`, `problems()`,
   in the shape of `curvy.rings`.
3. `tools/scrubsDoc.py` writes the "what scrubs" table in `docs/ui-design.md` ("Property scrubbing") from `Resources/scrubs.json5`, as
   `tools/ringsDoc.py` does for `docs/ring-menus.md`.

Acceptance: round trip; a changed default shows through for entries the user did not touch; a Python test per call.

**Built (2026-12-13).**
- `ScrubSet` edits its overrides:
  - `setEntry(type, id, fields, given)` stores only the given fields, so the shipped file's later changes show through for the rest. When the
    type's override is a whole list, it edits that list instead.
  - The range is stored one way: both ends as `range`, one end alone as `low` or `high`.
  - It applies the change, checks the type again, and undoes the change (and says why) when a new error appears for that type. So a key
    another entry has, low above high, a rate of 0, a snap outside the range, or a parameter the type lacks is refused, not saved.
  - Chain-clash warnings do not stop a change.
  - Also: `removeEntry`, `resetEntry` (an added entry goes away; a removed one comes back in its shipped place), `resetType`, `resetAll`,
    `isOverridden(type[, id])` and `defaultEntries(type)`.
- `curvy.scrubs` (`types`, `entries(type, shipped=False)`, `set_entry(type, id, **fields)`, `remove_entry`, `reset(type, id=None)`, `reset_all`,
  `problems`) works through `ScriptScrubs`. `ScrubsController` implements it: `scrubsChanged` saves `scrubs.json5` (removed when nothing
  differs) and hands the document the new list. The plan's `set_entry(type, param, ...)` takes the entry id, which is the parameter, or
  `color_hue` for a colour channel. `docs/py-curvy-module.md` has the details.
- `tools/scrubsDoc.py` (`--check`, `--print`) writes "What scrubs" at the end of "Property scrubbing" in `docs/ui-design.md`, reusing
  `ringsDoc.json5ToJson`.
- No new commands. Reset type / entry are reached from Python now and from the designer in stage 3.
- Stage 1's snapshot test is removed, now that stage 1 is committed.
- Tests:
  - `ScrubSetTest`: set only the given fields and save only them; a changed default shows through; add an entry, with one end of the range
    staying one end; refusals change nothing; remove and reset.
  - `ScriptModule.scrubs*`: one test per call, plus the case with no window.

### Stage 3: the designer (WR-27)

Mock it up first (`docs/mockups/scrubDesigner.html`, playable with the real `Resources/scrubs.json5`), then build it from the mockup.

- **Window and command:** `scrubs.designer`, its own window as the ring designer's, opened from the Scrubbing page in Settings (stage 4) and
  from the palette.
- **Left: node types**, grouped (Looks: fill, stroke; Shapes: circle and the generators as they are built; Transforms), each with its entry
  count; a filter field. A mark on types the person changed.
- **Middle: preview and entries.**
  - A sample shape of the picked type (or a circle with that look) drawn on a small canvas, with the real chip for the outline and the fill
    as `SelectScrub` paints them, so the person sees exactly what hovering will show.
  - **Try it:** hover the sample, hold a key, scrub it, as on the canvas; the draft's values are used.
  - The entry list in chip order: drag to reorder; add an entry from the type's parameters (float parameters, and each colour group with a
    channel); remove; the eye of an entry keeps it but takes its key away.
- **Inspector** for the picked entry: key (refuses a key the type already uses, and says which part of a typical chain also uses it), name,
  part (outline / fill / both), range, rate, scale and unit, digits, snaps; "reset to default" per field.
- **Right: problems and coverage:** the set's `problems()`; per typical chain, the keys each part shows, so clashes are visible.
- **Draft, undo, save:** a `ScrubDesignModel` (`newui::Model`) holding a draft `ScrubSet` with its own undo, as `RingDesignModel`. Save
  writes the user's overrides; "Save as default" (debug builds) writes `Resources/scrubs.json5`.

Acceptance: a GUI script that changes the stroke width key, saves, hovers a shape's outline on the canvas and finds the new key in the chip;
unit tests for the model's edits and undo.

**Stage 3 mockup (2026-12-13, WR-27): `docs/mockups/scrubDesigner.html`.**
- Playable in a browser with the real `Resources/scrubs.json5` and the node types' float parameters.
- `#type=twist&add=amount&key=O&tab=coverage&all` opens a state directly, for screenshots.
- It converts with 0 errors and the usual warnings (buttons keep their text only; the drop-downs are filled in code).
- **A window of its own**, 1180 x 760, as the ring designer: title bar (Undo / Redo of the designer's own history), three columns, footer
  (status, Show file, Revert, Save as default, Save).
- **Left: node types**, under LOOKS (Stroke, Fill), SHAPES and TRANSFORMS AND DEFORMERS.
  - Each row has its entry count and an amber dot when changed. A filter field sits above the list.
  - "Types without keys" also lists the types that have no entries (the rest of the three groups), so one can be given keys.
  - Reset type.
- **Centre: preview, then the entries.**
  - The preview is a sample chain on paper: a circle, the picked type (a deformer goes after the circle), a stroke and a fill.
  - At rest it shows both parts' chips, one above the shape and one below, as hovering would; Names / Keys only switches the hint style.
  - **Try it**: hover a part, hold a key, move sideways. The card shows the value and its slider, Shift snaps, and Esc puts the value back.
    The draft's entries are used.
  - Below the preview, the entry list in chip order. Each row: grip, key (amber when it clashes), name, what it scrubs, part, a dot when
    changed (blue when the person added it), and the eye (keeps the entry, takes its key away).
  - Rows reorder by drag in the mockup, and by Up / Down. Add takes a parameter or colour channel the type does not use yet; Remove.
- **Right: inspector, then Problems / Coverage.**
  - The inspector: key (No key; refuses a key the type already has, and names the types that give the same key to the same part), name,
    part, range low / high, rate and scale, unit and digits, snaps.
  - A field left out shows what the parameter's tags give, greyed; ↺ per changed field puts it back; Reset entry.
  - A line under the inspector says what the entry shows ("0% to 100%, 0.4% a pixel").
  - Problems are the `ScrubSet` rules, live; a row goes to its type.
  - Coverage lists, per typical chain (each shape and deformer type with keys, plus a stroke and a fill), the keys each part shows. A key
    given by two types is amber.
- Show file shows the override text a save would write; Save as default (debug builds) shows the whole file.

Owner's answers 2026-12-13:
- **Reorder**: add row dragging to newui's `ListView` (a drop marker and an event, with newui tests), and keep Up / Down.
- **Types**: the three groups only (about 25 types).
- **The mockup**: the owner will send changes before anything is built. (Later the same day: "the mockup is ok"; built from it as it is.)

**Built (2026-12-13, WR-27):**
- newui: `ListView::setRowDragEnabled` / `onRowMoved(from, to)` / `rowDropGap()`. A plain press and a move past `kRowDragThreshold` drags the
  row, a 2 px line marks the gap, and the release fires `onRowMoved` with the row's index once moved. The view moves nothing itself. Four
  newui tests.
- `ScrubSet` gains:
  - `setTypeEntries(type, entries)`: stores the smallest override. That is none when the entries are as shipped. It is by id when the shipped
    entries keep their order, added ones come last and no field the shipped entry sets is cleared. Otherwise it is the whole list. It refuses
    a new error, as `setEntry` does.
  - `availableIds`, `chainTypesUsing(type, key)` (the inspector's warning), `toText` (Save as default) and `nodeTypes()`.
- `scrubtags.h` gains `scrubEntryFrom(node, template)` for the inspector's greyed fallbacks.
- `ScrubDesignModel` (`services/scrubdesignmodel.h`, a `newui::Model`): a draft `ScrubSet` with whole-copy undo, as `RingDesignModel`.
  - Edits: `change(fn)`, `addEntry(id)` (takes a free key, the parameter's first letter when free), `removeEntry`, `moveEntry`, `toggleKey`
    (the eye), `resetField` / `resetEntry` / `resetType`. They all go through `setTypeEntries`.
  - `scrubTypeGroups(set, all)` makes the left column: the three groups; Other only for a type outside them that has entries.
- `ScrubDesigner` (`ui/workspace/scrubdesigner.h`, a SubView loading `Resources/scrubDesigner.newui`):
  - The preview is a `CanvasView` on a sample `SketchDocument` of its own. `buildScrubSample` makes a circle, fill and stroke: a deformer
    goes after the circle, and a generator takes the circle's place.
  - A real `SelectScrub` on that canvas shows the draft's chip on hover. With Try it on, a held key scrubs the sample. Names / Keys only set
    the sample's own `Settings::scrubHints`.
  - Differences from the mockup:
    - At rest no chip is drawn: hovering shows it, as on the canvas.
    - The eye is the inspector's "No key" / "Give a key" button.
    - Rows are text (a clashing key is marked `!`, changed ones `* changed`, added ones `(yours)`).
    - The active tab and hint style show as a disabled button.
- `ScrubsController` owns the window (a `ToolFrame`) and the command `scrubs.designer`. Save copies the draft into the set in use and
  calls `scrubsChanged`. Show file logs the override text. Save as default (debug builds) writes `Resources/scrubs.json5` from `toText`.
- Python: `curvy.scrubs.move_entry(type, id, index)` and `curvy.scrubs.available(type)`.
- Tests:
  - `ScrubSetTest` (setTypeEntries, availableIds, toText).
  - `ScrubDesignModelTest` (10: edits, undo, groups, chain warning).
  - `ScrubDesignerTest` (5: the command, the sample chain, the real chip on the sample showing a draft key before Save, Save, the inspector).
  - `ScriptModule.scrubsMoveEntry...`.
  - GUI: `tests/gui/test_curvy_scrubdesigner.py`. It gives the stroke width the key K, saves, starts again, finds K in the line's outline
    chip, and holding K scrubs the width. Run 2026-12-13: OK (and `test_curvy_scrub.py` 6 OK).

### Stage 4: Settings page and per-shape scrubs (WR-28)

1. **Settings, "Scrubbing" page** next to Rings: the S5 switches (Scrubbing on / off, hints, axis, sensitivity) move here from the Drawing
   group, plus "Open designer", "Reset all", import / export of a scrub set.
2. **Per shape, in the Node panel:** a key field on each float parameter row (and each colour group) that writes that node's own `scrub:`
   tag, so one shape can offer more than its type without editing tags by hand. The designer shows a type's entries only; per-node tags are
   listed read-only under "this shape adds" when the designer is opened from a selected shape.

Acceptance: the Settings page round trip; the Node panel field adds and removes a node's tag, saved with the document, undoable.

Owner's answers 2026-12-13 (stage 4):
- There was no "Drawing group": scrub direction and sensitivity were on the Pen page, and scrub keys on / off and hints only on the Select tool's card.
  All four go on the Scrubbing page; direction and sensitivity leave the Pen page; the Select tool's card keeps its two switches (both edit the same
  setting).
- A colour row's key field takes any of H, S and B.
- The mockups (`docs/mockups/settingsScrubbing.html`, and "This shape adds" in `scrubDesigner.html`): built as they are.

**Built (2026-12-13, WR-28):**
- `ScrubSet` gains `differences()` (one row per changed type: a summary and a detail line), `importOverrides` / `exportOverrides` and
  `overrideProblems()` (what an import skipped).
- `Settings`: a `Scrubbing` page; its Reset puts `scrubKeys`, `scrubHints`, `scrubAxis` and `scrubSensitivity` back (the Pen page's no longer does).
- `ScrubsPage` (`ui/dialogs/scrubspage.h`, a SubView like `RingsPage`) loads `Resources/settingsScrubbing.newui` in place of `pageScrubbing`
  (a nav button `navScrubbing` under Rings in `settings.newui`; the two scrub rows left the Pen page there and in `settings.html`). The dialog
  session wires the four switches with the other settings. The page lists the differences, resets one type or all, imports and exports a scrub file
  and opens the designer (the dialog closes as with OK first). `settingsdialog::Scrubs` carries the set; `SettingsController::runDialog` gets it from
  `ScrubsController`, whose `useScrubs` applies the working copy live (Cancel applies the original).
- One shape's keys: `ownScrubKeys(node, name)` / `setOwnScrubKeys(document, ref, name, keys)` (`document/scrubtags.h`). A number has at most one
  key; a colour group any of H, S, B, stored on its r channel and taken off g and b. Other tags stay. One `setGraphTags` undo step, saved with the
  document. Refused: a name the node lacks, a bad key, a key another parameter of the node has as its own.
- Node panel: a key field (`nodeScrubKey<n>`, 34 px) at the right of each number row (not a choice or ramp) and each colour row. Enter or leaving
  it stores the keys; a refusal goes to `onRefused` and the field goes back.
- Designer: "This shape adds" (`shapeAdds`, under the type list) shows the selected shape's own keys (`ownScrubEntries`, the chain's nodes in flow
  order) as "K  Count  (circle1, circle)", read-only, and is hidden with nothing selected.
- Python: `curvy.scrubs.differences()`, `import_file(path)`, `export_file(path)`; `doc.scrub_keys(node, name)`, `doc.set_scrub_keys(node, name, keys)`.
- No new commands.
- Tests:
  - `ScrubsPageTest` (6): the page in its place, the four switches and their reset, Pen's reset leaving them, differences and reset, file in and out,
    Open designer.
  - `ScrubSetTest` (2): differences, file in and out.
  - `ScrubTagsTest` (4): own keys on a number, the refusals, a colour's H / S / B, `ownScrubEntries`.
  - `NodePanelTest` (2): the key field adds a tag as one undo step saved with the document; a refusal and a colour row.
  - `ScrubDesignerTest` (2): "This shape adds"; `useScrubs`.
  - `ScriptModule` (2).
  - GUI: `tests/gui/test_curvy_scrubkeyfield.py` types S in the red circle's colour row key field, finds S in the fill's chip, and holding S on the
    canvas lowers the saturation. Run 2026-12-13: OK (and `test_curvy_scrub.py` 6 OK).

## 6. Owner's decisions (2026-12-13)

1. **Defaults live in data** (`Resources/scrubs.json5`), not in `tagParam` calls; curvy's scrub tags leave jitnodes.
2. **A change applies per node type for everyone** (as rings); one shape can add more through its own tags (the Node panel). No per-document
   scrub sets.
3. **The chip's order is the data file's order**, which the designer controls (not parameter order).
4. **W / O / H / B are defaults, not reserved:** a person may take them away or reassign them; the designer shows the clashes.
5. **Stage 4 moves the S5 switches** (Scrubbing on / off, hints, axis, sensitivity) from the Drawing group to the new Scrubbing page in
   Settings.

## 7. Out of scope

- Which tools show the chip (Select only, per the shell plan).
- The scrub display variants of `scrub2.html` (nib, quick strip): a separate choice.
- Text (letter spacing on a gap between letters, as `scrub2.html` drew): waits for text objects.

## 8. Tracker

The colour card fix-up took WR-24, so these are WR-25 to WR-28 (added 2026-12-13). No `""` arguments
(PowerShell drops them).

```
python tools/projectTracker.py add --id WR-25 --area "Workspace & rings" --item "Scrub designer stage 1: scrubs from data (Resources/scrubs.json5), identical to today; scrub tags out of jitnodes (docs/scrub-designer-plan.md)" --status "Not Started" --notes "2026-12-13: planned."
python tools/projectTracker.py add --id WR-26 --area "Workspace & rings" --item "Scrub designer stage 2: user overrides, curvy.scrubs in Python, generated table in ui-design.md" --status "Not Started" --notes "2026-12-13: planned."
python tools/projectTracker.py add --id WR-27 --area "Workspace & rings" --item "Scrub designer stage 3: the designer (types, preview with the real chip, try it, inspector, problems)" --status "Not Started" --notes "2026-12-13: planned."
python tools/projectTracker.py add --id WR-28 --area "Workspace & rings" --item "Scrub designer stage 4: Scrubbing page in Settings, per-shape scrub keys in the Node panel" --status "Not Started" --notes "2026-12-13: planned."
```
