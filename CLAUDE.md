# jitnodes

C++17 node based vector graphics editor

## Conventions
- camelCase for functions, variables, enumerators, and file names; PascalCase for type names.
- Member variables of classes have a `_` postfix (`pointCount_`). Plain aggregate structs keep bare field names.
- Keep code comments to a minimum so the code isn't overwhelmed; only comment non-obvious "why". Put documentation in `.md` files (`docs/`), not in source.
- Do not commit or push; the user makes all commits.
- Whenever a tool is added, renamed, rebound or removed, update `docs/tool-index.md` (table of tools, description, ring key and hotkeys).
- Whenever a command (a string `runCommand` takes, a ring slot or a hotkey) is added, renamed, rebound, wired or removed, update `docs/command-index.md` (command, description, hotkey, status).
- After each implemented task, update `docs/project-tracker.xlsx` (Tracker sheet: status, notes, Verified; add a row for new work). Keep the Summary formulas and the Notes snapshot figures in step.
  Always edit it with `python tools/projectTracker.py` (no openpyxl or Excel here; never write a new one-off script): `areas` / `nextId SE`
  / `show ID`, `add --id --area --item --status [--priority --notes --verified]`, `set ID [--status --appendNotes --verified ...]`,
  `snapshot "<what>: curvyTests N pass ..."` (Notes known limits), `addArea "<name>"` (Summary row), `check`. Text is plain (`&`, not `&amp;`).
  `add` refuses an area Summary does not count. Close the workbook in Excel first. Usage is in the script's docstring.
- always use the native file-editing tools instead of falling back to shell scripts or Python one-liners
- do not use single line constructs with For/While/do loops, or with If/Then blocks. Always use braces
- new features should take into account that they potentially need to support scripting via python. Classes and secodnary data structures should be
designed with that in mind.
- Strings are UTF-8 `std::string`; newui controls take `std::u16string`. Convert with `utf8ToUtf16` / `utf16ToUtf8` (`include/curvy/base/utf8.h`),
  never `std::u16string(s.begin(), s.end())` or a local `widen` / `narrow`: a byte-by-byte copy garbles anything outside ASCII.

## jitnodes
- Edit jitnodes only in `3rdparty/jitnodes`; the user commits it on its `main` branch (the former `python` branch has been merged into it). `C:\code\jitnodes` is a separate
  checkout: never edit it and never carry edits there. Older notes in `docs/` that say "carry to `D:\code\jitnodes`" are obsolete.

## Python scripting
- The `curvy` Python module (`src/scripting/scriptmodule.cpp` and the `script<area>.cpp` files beside it, `include/curvy/scripting/scriptmodule.h`) is a hand-written pybind11 wrapper, not generated. It does
  not follow the C++ API automatically: when a feature is added to `SketchDocument`, layers/groups, palettes or the graph operations that
  scripts should reach, update the wrapper (and its tests in `tests/test_scriptmodule.cpp`, and the API snapshot `tests/data/curvyPythonApi.txt`
  that `ScriptApiTest` compares) in the same task.
- Keep developer documentation for it in `docs/` (how the wrapper works: the lifetime guard, `NodeRef`/handle conversion, the undo-step rule,
  how `ScriptConsole` runs code) and update it whenever the wrapper changes. Write it when the module is next touched if it does not exist yet.

## Build
`cmake --preset x64-release && cmake --build --preset x64-release && out/build/x64-release/curvyTests.exe`
(on Windows run from a VS developer prompt so Ninja finds cl.exe).

Running it from the tool (PowerShell), the way that works:
- Locate Visual Studio with `vswhere` (`& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`);
  it is currently `C:\Program Files\Microsoft Visual Studio\18\Community`, not a `2022` folder. Never guess the path.
- Run the whole build in one `cmd /c 'call "<vs>\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 && cd /d C:\code\curvy && cmake --preset x64-release && cmake --build --preset x64-release'`.
  A wrong `vcvars64.bat` path makes the `&&` chain stop silently with exit code 1 and no output, and the old `curvyTests.exe` then still
  runs and "passes". Do not hide that by filtering the build output with `findstr` for the word "error": read the real output (pipe to
  `Select-Object -Last 30`) and look for `FAILED` or `LNK`.
- Confirm the build really happened before trusting a test run: `curvyTests.exe` must be newer than the sources you changed, and the
  test count must include the tests you just added.
- Close `curvy.exe` first (the linker cannot overwrite a running exe). Run `curvyTests.exe` directly, never through ctest.

## Testing
- Unit tests are GoogleTest only: the `curvyTests` executable, sources in `tests/`. Run affected tests while working, the full parallel run once 
before saying a step is done: `python tools/runTests.py` runs the tests the working tree's changes can affect (`--list` shows which);
`python tools/runTests.py --all` runs every test split across processes, and is the run whose counts go in the tracker.
`--times` lists the slowest suites of the last full run. A failure names the test, its message and the worker log to read
(`out/testResults/worker-<n>.log`). Both run the built `curvyTests.exe`, so build first. We do not use ctest
  (no `add_test` / `gtest_discover_tests`), and no test or check code goes into the app: no `--check-*` flags in `main.cpp`, no `check()`
  methods in `src/`.
- `curvyTests` links the same `curvy_core` library as `curvy.exe`. Code that tests need to reach (such as a dialog's session class)
  lives in a header under `include/curvy/`, not inside a `.cpp` and not in a private header under `src/`.
- reflectgen scans every header in `include/curvy/` and fails the build or the startup on a class it cannot register (a class whose base
  class is not reflected, such as a jitnodes `Node` or `SubnetNode`, or a helper class). Mark such a class with `// @reflect ignore=true` on
  the line directly above it (as `SketchDocument` does); a nested-namespace helper struct needs the marker too.
- GUI tests (real mouse and keyboard through the automation pipe) are Python, in `tests/gui/`, run by hand; ask before running them: the
  owner cannot use the computer meanwhile. A step runs only the files its change touches. The whole suite (30 minutes or more) runs at the
  end of a block of work (a finished plan, or about five steps) and before a release, at a time the owner picks; never start it otherwise.
  They are the only tests of real input routing: after a UI change, ask to run the feature's scripts, one file at a time
  (`python tools/runGuiTests.py <feature> <feature>`; without names, all of them) and read its last line, `GUI one run: ...`. A failed test
  leaves a picture of the window and what the app said of itself in `out/guiFailures/`: look there before running it again.
- A GUI test that only needs a file opened or saved hands the app the path (`self.app.answer_file_dialog(path, open_it)`): Windows' file dialog
  is not shown. A test about that dialog is marked `@dialog_test` (`tests/gui/marks.py`; `--no-dialogs` leaves those out, for EX-36). A test
  that cannot be made reliable is marked `@flaky_test("cause")`, with the cause in T-15 too: the runner runs it once more and says so.
  Tests wait for a condition, never for a time.

## Finishing a step
- Run `python tools/stepCheck.py <row id>` (such as `PI-26`) at the end of every step, after the tracker row is set, and show its output.
  It runs the other checks and lists what is left: missing headers, `.newui` files and CMake sources, untracked files, submodules not
  committed or pushed, a row that is not Done with "built" and today's test counts, a plan without its "As built". The user commits, so
  untracked files and submodules are reported until then: say so, and do not work around it.
- `--verified` says the date, `curvyTests N pass` and the line `python tools/runGuiTests.py` ended with, as it is:
  `GUI one run: OK, 90 files, 513 tests` (2 files for a step that runs two; the step that ends a block runs them all). A step whose change
  reaches no GUI test says `GUI: none touched`.
- When that run failed, the line is `GUI one run: failed test_curvy_pen.py, in T-15`, and T-15's notes say in the same step which step it was
  (its id), which file failed and the cause. `stepCheck.py` fails without the line, and without those notes. A later run of only the failed
  files does not make the run OK.
- A test that passes only when it is run again goes into T-15's notes in the same step (the test, what it said, what was going on), never
  only into the row's verified.
- What only a person can check goes into `docs/hand-tests.md`.

## Layout
- Headers go under `include/curvy/<layer>/` (every header, none under `src/`), sources under `src/<layer>/`, in the same folder;
  includes are `#include "curvy/<layer>/<stem>.h"`. `tests/` is flat.
- The layers, lowest first: `base < document < io < services < scripting < ui < app`. A file includes its own layer and the ones before
  it, never one after; below `ui`, only newui's core (Delegate, Model, UndoStack, Color, geometry, actions), never a view.
  `tools/checkViewOwnership.py` (rule `layers`) fails the build on an include that goes up.
  - `base`: plain values and arithmetic, no newui (units, colour spaces, curve fitting, rulers, UTF-8).
  - `document`: the document and what it is made of (graph, objects, nodes, render, selection, swatches, trace layer, snapping,
    strokes, the timeline's rows and curves).
  - `io`: file formats other than `.curvy` (SVG, PDF, EPS), all behind `fileformat.h`'s `Importer` / `Exporter` / `FormatRegistry`.
  - `services`: what the editor keeps besides the document (commands, key map, settings, tasks, messages).
  - `scripting`: the `curvy` Python module and script checks; reaches the editor only through its hosts in `scriptmodule.h`.
  - `ui/<feature>`: views and controllers, one folder per feature (`workspace`, `canvas`, `widgets`, `tools`, `graph`, `panels`,
    `swatches`, `timeline`, `assets`, `scripting`, `dialogs`); features may include each other.
  - `app`: `main`, `curvyCli`.
- A new file goes in the folder of its layer; a UI file in the folder of its feature. Each layer's `src/<layer>/CLAUDE.md` says what
  belongs there.
- `attic/v1-io` holds the v1 code (SVG, PDF, EPS) that is not built and not yet ported to v2: never use it as an example of how to
  write curvy code. It is ported onto the `io` layer's interface step by step (`docs/io-plan.md`, FF-02).
- `docs/design.md` research notes and phased plan. `docs/architecture.md` how v2 is put together (the document, undo, drawing, tools,
  commands, the workspace controllers); keep it current when one of those changes.
- `.claude/skills/` project skills: `html-mockup-to-newui` (HTML mockup to newui `.newui` UI document) and
  `newui-view-json5` (the `.newui` format plus schema lookup and validator scripts).

## UI classes are views
- A class that loads a `.newui` tree or holds pointers to views it wires **derives from `newui::SubView` (or `Panel`)** and loads its
  content as its own child; the view it sits in owns it, others keep a plain pointer. Subscriptions go through `connect`, never raw
  `+=` or a `Connections` member. Only newui `Controller` / `FrameController` subclasses, dialogs and their sessions, and stateless
  builders/painters may drive views they do not derive from. No wrapper classes (`Component` or plain) owned from outside the tree.
  Such a dialog, session, builder or painter says so on the line directly above its class, with why:
  `// @ui role=session: holds the Settings dialog's controls while the dialog is open`. Roles: dialog, session, builder, painter (only
  paints, keeps no state between calls) and tool (a tool, or a part of one, that handles its input and draws its overlay).
  The check refuses a marker without a reason, and a marker only covers holding views: not a `Connections` or `Frame` member.
- Before writing any new class, state its base class and owner in one line; ask first if a UI class is not a `SubView` / `Panel`.
- A class whose state views show is a model: it **derives from `newui::Model`** and fires `onChanged` on every change; views subscribe
  instead of being refreshed by hand. A model is not copyable (copying a `Delegate` copies its subscribers): give it `assign(other)`.
  A class named `*Model` must be one; a class that only computes or edits is not a model and is not named one.
- No class of only static members: write free functions, or make them members of the class that uses them.
- Components (views, controllers, models, frames) are owned by their owner tree: make them with `createOwned` or `new` handed straight
  to `addChild` / `addComponent`, and keep plain pointers. Never hold one in `unique_ptr` / `shared_ptr` or by value, never `delete`
  one (`free()` it). Stop work and cancel posts in `beforeDestruction()`, not in the destructor.
- An event a view or controller raises is a `newui::Delegate`, and listeners subscribe with `connect`. One that asks for a value is a
  query `Delegate`: the result is its last parameter, a reference the caller fills with its fallback, called with `syncCallFirst`
  (`docs/cleanup-plan.md`, step 9). Never `postCall` a query. No `std::function` event members, and never store a lambda in another object's event
  (`strip_->onUse = [this] ...`): nothing removes it when `this` is freed. `std::function` is fine as a parameter called before the
  function returns, and in plain data (a tool option's get/set).
- Never invent a design reason in a code comment (for splitting a class, for a pattern): a comment states what the code does, and a
  reason only when the owner gave it.
- `tools/checkViewOwnership.py` enforces these at build time (views kept by a non-view, a `Frame` or `Connections` member, static-only
  classes, `*Model` not a `newui::Model`, Components in smart pointers, `std::function` events, lambdas stored in another object's
  event, byte-by-byte string conversions, includes that go up the layers). Its `ALLOWED` lists are what is not fixed yet; they only
  ever shrink. A Claude Code hook (`.claude/settings.json`) runs it after every edit: when it reports something, change the design;
  never add to `ALLOWED` to get past it, and ask if a finding looks wrong.
- Plan and status of the fix for the existing ones: `docs/view-ownership-plan.md` (CQ-02, the view classes), then
  `docs/cleanup-plan.md` (events, text, the rest).

## Editor UI
The editor front end uses newui, a submodule at `3rdparty/newui`: read and edit newui only there. `C:\code\newui` is a separate
checkout outside this project: never read, search or edit it (the skill scripts default to `3rdparty/newui`; `NEWUI_DIR` overrides). See "Editor UI" in
`docs/design.md`.

Win32 only inside newui: no file in `src/` or `include/` includes `windows.h`, another Windows SDK header or a `newui/win32/` header, or
calls Win32. Use newui's API (`newui/system.h`: keys, screens, process figures, the executable's path, opening a folder;
`currentKeyModifiers()`, `UIInputManager`, `Frame`, `RootView::paintNow()`, `Dialog::chromeSize()`, `UIColorManager::systemDarkMode()`);
when something is missing, add a platform-neutral function to newui with its Win32 part in newui's `src/win32`.
`tools/checkNoWin32.py` fails the build and `NoWin32Test` on any. Tests in `tests/` may use Win32.

UI screens are HTML mockups converted to `.newui` with the `html-mockup-to-newui` skill, never
hand-written first; validate generated files with `validateNewui.py`.
