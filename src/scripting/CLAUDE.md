# scripting

The `curvy` Python module (`scriptmodule`), the script console, the checks of wrangle code and Python node trust, asset events and
the asset properties session. How the module works: `docs/py-curvy-module.md`.

- Never include `ui`. The module reaches the editor only through a host in `scriptmodule.h` (`ScriptCommandHost`,
  `ScriptTimelineHost` with its `ScriptTimeline`, `ScriptActivityHost`) that a ui controller implements or fills, sets, and clears in
  `beforeDestruction`.
- A script needs something new from the editor: add it to a host (a method on its interface), never include the controller.
- When the module changes, update its tests (`tests/test_scriptmodule.cpp`) and `docs/py-curvy-module.md` in the same task, and the API
  snapshot `tests/data/curvyPythonApi.txt` (run `curvyTests` with `CURVY_UPDATE_PYTHON_API=1`, then read its diff).
- The module is split by area: `scriptmodule.cpp` (registration, hosts, main-thread guards), one `script<area>.cpp` per bind function, the
  `Document` methods in `scriptdocument*.cpp`. What several of them share is in the private `scriptmoduleinternal.h`, namespace
  `curvy::scripting::detail` (no anonymous namespace for shared code). Keep each file under ~800 lines; a new area gets its own file.
