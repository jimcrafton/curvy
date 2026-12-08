# scripting

The `curvy` Python module (`scriptmodule`), the script console, the checks of wrangle code and Python node trust, asset events and
the asset properties session. How the module works: `docs/py-curvy-module.md`.

- Never include `ui`. The module reaches the editor only through a host in `scriptmodule.h` (`ScriptCommandHost`,
  `ScriptTimelineHost` with its `ScriptTimeline`, `ScriptActivityHost`) that a ui controller implements or fills, sets, and clears in
  `beforeDestruction`.
- A script needs something new from the editor: add it to a host (a method on its interface), never include the controller.
- When the module changes, update its tests (`tests/test_scriptmodule.cpp`) and `docs/py-curvy-module.md` in the same task.
