# Reorganise curvy into layers (v2)

Status: plan (CQ-04), 2026-12-08, against curvy `v2` at `dedf166`. A working brief for Claude. **The owner makes all commits:
Claude never commits or pushes.** Do this before `docs/cleanup-plan.md` (CQ-03); the move in step R5 rewrites that plan's paths.
Do R5 between CQ-02 steps, never in the middle of one: the move touches every file.

## Why

`include/curvy/` holds 158 headers and `src/` 144 sources, side by side, all built into one library (`curvy_core`).
Nothing shows which files belong together or which may depend on which, and nothing stops a dependency from going the
wrong way. Claude copies whatever it sees nearby, so a flat folder means any file is a template for any other.

The layering already exists in the code: the document, render, snapping, units and palette code use only newui's core
(Delegate, Model, UndoStack, Color, geometry), never a view. Checked against the full include graph, only four
includes go the wrong way (steps R1-R4). So this is a move, not a redesign.

## The layers

```
base < document < services < scripting < ui < app
```

A layer may include its own headers and those of the layers before it, never after. Below `ui`, only newui's core.

| Layer | What | Modules |
|-------|------|---------|
| `base` | plain values and arithmetic; no newui | 9: `utf8`, `units`, `colorspace`, `framerange`, `curvefit`, `rulers`, `timelinescale`, `syntaxproblem`, `backgroundtask` |
| `document` | the document and what it is made of: graph, objects, nodes, render, selection, dimensions, swatches, the trace layer, snapping, strokes and input assets, the timeline's row model and curves | 46 |
| `services` | what the editor keeps besides the document: commands, key map, settings, tasks, messages | 5 |
| `scripting` | the `curvy` Python module and script checks; reaches the workspace only through its host structs | 6 |
| `ui/<feature>` | views and controllers: `workspace`, `canvas`, `widgets`, `tools`, `graph`, `panels`, `swatches`, `timeline`, `assets`, `scripting`, `dialogs`. Features may include each other. | 96 |
| `app` | `main`, `curvyCli` | 3 |

The module-by-module assignment is `tools/layout.txt`. Headers go to `include/curvy/<folder>/`, sources to
`src/<folder>/`, and includes become `#include "curvy/<folder>/<stem>.h"`. `tests/` stays flat for now.

The v1 `io` code (`include/curvy/io`, `src/io`: SVG, PDF, EPS; about 7,700 lines) is not in CMake and includes
headers that no longer exist. It was written before the node graph and has not been ported to v2. It moves to
`attic/v1-io/`, outside the build and the checks, so it is not taken for live code. Porting it is a separate
project; ported code goes in a new `io` layer between `document` and `services`.

## Tools

- `tools/layout.txt`: stem -> folder, for every module.
- `tools/reorganize.py`: dry run by default; `--apply` does the move (step R5); `--verify` re-checks afterwards.
  Rehearsed on a copy of `dedf166` with R1-R2's new headers stubbed in (see R5 for the figures).
- `tools/checkViewOwnership.py`, rule `layers`: refuses an include that goes up the layers, or a newui view header below
  `ui`. It reads the layer from the path, so it starts working with the move, and `ALLOWED["layers"]` is empty: R1-R4 must
  be done first or the build fails after the move. It walks `include/curvy` and `src` recursively (skipping `io`), so the
  move needs no change to it or to its CMake step.

## Steps

Each step: build (the check runs in it), `curvyTests`, the GUI scripts the step names (ask before running them; one file at a
time; read each `OK` / `FAILED` line), and a note on CQ-04 (`python tools/projectTracker.py set CQ-04 --appendNotes "..."`).
One step per session.

### R1: `ToolEvent` out of `tool.h`

`strokerecorder.h` (document) includes `tool.h` (ui/tools) for `ToolEvent` alone.

- New `include/curvy/document/toolevent.h` holding `ToolEvent` and `ToolKeyEvent` (`tool.h:22-46`), both `// @reflect
  ignore=true`, needing only `<blend2d/blend2d.h>`, `<newui/geometry.h>`, `<cstdint>`.
- `tool.h` includes `toolevent.h` instead of defining them. `strokerecorder.h` includes `toolevent.h`, not `tool.h`.
- No behaviour change; nothing else moves.

### R2: key state out of `KeyDiamond`

`timelinerows.cpp` (document) includes `keydiamond.h` (a view) for `KeyDiamond::State` and `keyStateOf()`.

- New `include/curvy/document/keystate.h`: `enum class KeyState { NotKeyed, Between, OnKey };` and
  `std::optional<KeyState> keyStateOf(const GraphDocument&, const NodeRef&, const std::string&)`, moved from
  `keydiamond.h:22,54` and its `.cpp` (the function body moves to a new `src/document/keystate.cpp`).
- `KeyDiamond` keeps `using State = KeyState;` so its users don't change. `timelinerows.cpp` includes `keystate.h`.
- Add `src/document/keystate.cpp` to CMake's source list.

### R3: key contexts into `KeyMap`

`scriptmodule.cpp` (scripting) includes `keyboardpage.h` (a dialog page) for `KeyboardPage::contexts()`, the list of
key contexts (`keyboardpage.cpp:43`).

- Move it to `KeyMap::contexts()` (static, `keymap.h`): the contexts are the key map's, not the page's.
- `KeyboardPage` and `scriptmodule.cpp:1937,2192` call `KeyMap::contexts()`; `scriptmodule.cpp` drops the include.
- GUI script: `test_curvy_keyboard.py`.

### R4: the timeline host behind an interface

`ScriptTimelineHost` (`scriptmodule.h:63`) holds a `TimelineController*`, so the scripting layer includes the timeline
controller. The other hosts already reach the workspace through plain members; the timeline is the one exception.

- In `scriptmodule.h`, an interface the scripts need, with exactly what `scriptmodule.cpp` calls
  (`:2388-2538`):
  ```cpp
  class ScriptTimeline {
  public:
      virtual ~ScriptTimeline() = default;
      virtual TimelineRowModel& rows() = 0;
      virtual std::vector<KeyRef> selectedKeys() const = 0;
      virtual void setSelectedKeys(const std::vector<KeyRef>& keys) = 0;
      virtual void copySelectedKeys() = 0;
      virtual void pasteKeys(std::optional<int> frame) = 0;
      virtual const std::vector<KeyCopy>& copiedKeys() const = 0;
  };
  ```
  `ScriptTimelineHost::timeline` becomes `ScriptTimeline*`.
  Done 2026-12-07 with 17 calls, not six: since this plan was written the scripts also reach Curves mode, Normalise, Fit, the full
  view and which curves are shown and edited (`isCurves` / `setCurves`, `isNormalised` / `setNormalised`, `fitCurves`, `isFullView` /
  `setFullView`, `isCurveShown` / `setCurveShown`, `editedCurve` / `setEditedCurve`; the last four forward to `TimelineView`).
- `TimelineController : public newui::Controller, public ScriptTimeline`, marking the six as `override`
  (`timelinecontroller.h:55-86`; `pasteKeys` keeps its default argument on the controller).
- `scriptmodule.cpp` drops `#include "curvy/timelinecontroller.h"` and uses `timelinerows.h` / `graphdocument.h`.
- Tests: the `curvyTests` cases for the timeline and for `curvy.timeline` in scripts; add one that drives the timeline
  through the `ScriptTimeline` interface if none does. GUI script: `test_curvy_timeline.py`.

### R5: the move

On a clean tree, after R1-R4 are committed:

```
python tools/reorganize.py            # dry run: the folder counts and any blocker
python tools/reorganize.py --apply
```

It moves the files with `git mv`, parks the v1 io code in `attic/v1-io/`, rewrites the includes, CMake's source list,
the reflectgen glob (now recursive, so the moved headers stay reflected) and the paths in `docs/*.md`, `CLAUDE.md` and
`tools/*.py`, then verifies that everything resolves. `checkViewOwnership.py`'s `ALLOWED` keys are class names and file
stems, so they don't change.

Rehearsed on `dedf166` with R1-R2's new headers stubbed in: 317 renames (git sees every one as a rename), 127 files with
include edits, no other C++ line changed, every include and CMake source resolves, and the check reported exactly the four
R1-R4 includes and nothing else (so after R1-R4 it reports none).

Then: configure from scratch (delete `out/build/x64-release`, since CMake caches the old globs), build (the check now
judges the layers too: expect it to pass), run `curvyTests`, then every GUI script once (the move touches every file, and
the scripts load the real workspace, so they also show that `curvy.newui` still finds every reflected class).

Commit it on its own, with a message saying it only moves files and rewrites includes, so `git log --follow` and
`git blame -M` follow the files. After that commit, delete `tools/layout.txt` and `tools/reorganize.py` (history keeps
them); new files go straight into their folder.

### R6: say where things go

- Root `CLAUDE.md`, "Layout": replace "both flat for now" with the layer order, what goes in each, and "a new file goes
  in the folder of its layer; a UI file in the folder of its feature"; the v1 io line becomes `attic/v1-io`.
- A short `CLAUDE.md` in each layer's `src/<layer>/` (Claude Code reads it when working on files there):
  - `base`: no newui and no curvy outside `base`; plain values and functions.
  - `document`: newui core only (Delegate, Model, UndoStack, Color, geometry), never a view; events are `Delegate`s;
    nothing here knows about panels or tools.
  - `services`: no views; anything the UI should hear about is a `Delegate`.
  - `scripting`: never include `ui`; reach the workspace only through a host struct that a controller registers and
    clears; add to a host rather than including the controller.
  - `ui`: the feature folders, and a pointer to the root file's "UI classes are views".
- `include/curvy/<layer>/CLAUDE.md` holds one line importing its `src/` twin: `@../../../src/<layer>/CLAUDE.md`.

### R7: one library per layer (optional, can wait)

The folders and the `layers` rule already keep the layers apart; separate libraries make the linker enforce it as well, and let
`curvyCli` link without the UI.

- `curvy_base`, `curvy_document`, `curvy_services`, `curvy_scripting`, `curvy_ui`: one `add_library(... STATIC)`
  each over its folder's sources, each linking the one below it. Start each with `curvy_core`'s current link list and
  remove what it doesn't use: `curvy_base` needs Blend2D and jitnodes (`curvefit`); `curvy_scripting` adds pybind11;
  `curvy_ui` adds `lex` and `newui_automation`.
- reflectgen's output goes on `curvy_ui` (the reflected classes are views).
- Keep `curvy_core` as an `INTERFACE` library linking all five, so `curvy`, `curvyTests` and the presets don't change.
- `curvyCli` links `curvy_scripting` only if it really needs nothing from `ui`; if it does, note what and leave it on
  `curvy_core`.

### R8: newui core and views (optional, in the newui repo)

Split newui into `newui_core` (component, delegate, models, undostack, color, geometry, runloop) and `newui` (views,
frames, controls), with `newui` linking `newui_core`. Then `curvy_document` links only `newui_core`, and a view in
the document layer fails to link, not only the check.

## Order

| # | Step | Size | Notes |
|---|------|------|-------|
| 0 | the `layers` rule in `checkViewOwnership.py`, the hook | done | commit with CQ-03's check changes |
| R1 | `ToolEvent` header | done | |
| R2 | `KeyState` header | done | |
| R3 | `KeyMap::contexts()` | done | |
| R4 | `ScriptTimeline` interface | done | 17 calls, not 6 (see R4) |
| R5 | the move | done | committed on its own; `tools/layout.txt` and `tools/reorganize.py` deleted in R6 |
| R6 | layout notes and per-layer `CLAUDE.md` | done | `src/<layer>/CLAUDE.md` for base, document, services, scripting, ui; `include/curvy/<layer>/CLAUDE.md` imports it |
| R7 | libraries per layer | medium | optional; any time after R5 |
| R8 | newui core split | medium | optional, newui repo |
| | then `docs/cleanup-plan.md` (CQ-03) | | |
