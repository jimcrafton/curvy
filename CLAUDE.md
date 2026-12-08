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

## jitnodes
- Edit jitnodes only in `3rdparty/jitnodes`; the user commits it on its `main` branch (the former `python` branch has been merged into it). `C:\code\jitnodes` is a separate
  checkout: never edit it and never carry edits there. Older notes in `docs/` that say "carry to `D:\code\jitnodes`" are obsolete.

## Python scripting
- The `curvy` Python module (`src/scriptmodule.cpp`, `include/curvy/scriptmodule.h`) is a hand-written pybind11 wrapper, not generated. It does
  not follow the C++ API automatically: when a feature is added to `SketchDocument`, layers/groups, palettes or the graph operations that
  scripts should reach, update the wrapper (and its tests in `tests/test_scriptmodule.cpp`) in the same task.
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
- Unit tests are GoogleTest only: the `curvyTests` executable, sources in `tests/`. Run `curvyTests.exe` directly. We do not use ctest
  (no `add_test` / `gtest_discover_tests`), and no test or check code goes into the app: no `--check-*` flags in `main.cpp`, no `check()`
  methods in `src/`.
- `curvyTests` links the same `curvy_core` library as `curvy.exe`. Code that tests need to reach (such as a dialog's session class)
  lives in a header under `include/curvy/`, not inside a `.cpp` and not in a private header under `src/`.
- reflectgen scans every header in `include/curvy/` and fails the build or the startup on a class it cannot register (a class whose base
  class is not reflected, such as a jitnodes `Node` or `SubnetNode`, or a helper class). Mark such a class with `// @reflect ignore=true` on
  the line directly above it (as `SketchDocument` does); a nested-namespace helper struct needs the marker too.
- GUI tests (real mouse and keyboard through the automation pipe) are Python, in `tests/gui/`, run by hand; ask before running them.

## Layout
- `include/curvy/` headers (every header goes here, none under `src/`), `src/` implementation (core, geo, graph, jit).
- `docs/design.md` research notes and phased plan.
- `.claude/skills/` project skills: `html-mockup-to-newui` (HTML mockup to newui `.newui` UI document) and
  `newui-view-json5` (the `.newui` format plus schema lookup and validator scripts).

## UI classes are views
- A class that loads a `.newui` tree or holds pointers to views it wires **derives from `newui::SubView` (or `Panel`)** and loads its
  content as its own child; the view it sits in owns it, others keep a plain pointer. Subscriptions go through `connect`, never raw
  `+=` or a `Connections` member. Only newui `Controller` / `FrameController` subclasses, dialogs and their sessions, and stateless
  builders/painters may drive views they do not derive from. No wrapper classes (`Component` or plain) owned from outside the tree.
- Before writing any new class, state its base class and owner in one line; ask first if a UI class is not a `SubView` / `Panel`.
- A class whose state views show is a model: it **derives from `newui::Model`** and fires `onChanged` on every change; views subscribe
  instead of being refreshed by hand. A model is not copyable (copying a `Delegate` copies its subscribers): give it `assign(other)`.
  A class named `*Model` must be one; a class that only computes or edits is not a model and is not named one.
- No class of only static members: write free functions, or make them members of the class that uses them.
- Never invent a design reason in a code comment (for splitting a class, for a pattern): a comment states what the code does, and a
  reason only when the owner gave it.
- `tools/checkViewOwnership.py` enforces these at build time (views kept by a non-view, a `Frame` or `Connections` member, static-only
  classes, `*Model` not a `newui::Model`). Its `ALLOWED` lists are what is not fixed yet; they only ever shrink.
- Plan and status of the fix for the existing ones: `docs/view-ownership-plan.md` (CQ-02).

## Editor UI
The editor front end uses newui, a submodule at `3rdparty/newui`: read and edit newui only there. `C:\code\newui` is a separate
checkout outside this project: never read, search or edit it (the skill scripts default to `3rdparty/newui`; `NEWUI_DIR` overrides). See "Editor UI" in
`docs/design.md`. UI screens are HTML mockups converted to `.newui` with the `html-mockup-to-newui` skill, never
hand-written first; validate generated files with `validateNewui.py`.
