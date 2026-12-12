# Background tasks and the message log

How long work runs beside the editor and where its outcome is kept. Plan and owner's decisions: `docs/background-tasks-plan.md`.

## Pieces

| Class | Header | Role |
|---|---|---|
| `TaskCenter` | `include/curvy/services/taskcenter.h` | FIFO queue of tasks, one running at a time on a `BackgroundTask` worker |
| `MessageLog` | `include/curvy/services/messagelog.h` | What is kept to be read later: `{serial, time, severity, source, text}`, capped at 1000 |
| `ActivityController` | `include/curvy/ui/workspace/activitycontroller.h` | Owns both; root-owned, made before the panels and feature controllers so it is freed after them |

`WorkspaceContext` carries `log` and `tasks`; `WorkspaceController::activity()` reaches them from tests.

## TaskCenter

- `enqueue(kind, label, work, finished, owner)` returns an id. `work(TaskProgress&)` runs on the worker and returns a `TaskResult`
  (`done`, `failed` or `cancelled` plus a sentence); an exception fails the task with its `what()`, `TaskCancelled` cancels it.
- The work must not touch anything the main thread uses: it gets copies before it is queued (render: `RenderJob` copies the graph in its
  constructor, on the main thread).
- Progress is polled on a 33 ms run loop timer (no posts from the worker); `onChanged` fires on list or state changes and on whole-percent
  progress steps; `onFinished` and the task's own `finished` callback run on the main thread with the final `TaskInfo`.
- `cancel(id)`: a queued task is dropped at once (its callback runs with `cancelled`); a running one gets `TaskProgress::cancel()` and ends
  when its work notices. `cancelAll()`; `forget(owner)` drops the callbacks queued with that owner.
- The last 50 finished tasks are kept for the Activity panel (`tasks()`, `clearFinished()`).
- Freeing it (in `ActivityController::beforeDestruction`) cancels everything, waits for the running work and calls no callback, so a
  callback may capture only what outlives the ActivityController (the render's captures the `WorkspaceModel` and the `MessageLog`).
- `enqueue` must be called while the run loop runs (`RunLoop::postDelayed` throws before `run()`; it is called before anything starts).

## Who uses it

- Render to disk (`DocumentsController::renderOutput`, kind `"render"`). Open and save do **not**: they rewrite the document and keep
  `DocumentsController`'s busy lock and Esc cancel.
- Closing the window: `DocumentsController::canClose` -> `confirmStopTasks` asks "... is still running. Stop and close anyway?"
  (`askStopTasks` replaces the message box in tests) and cancels on Yes.

## MessageLog

- `add(severity, source, text)` / `info` / `warning` / `error`. `WorkspaceModel::say` is **not** logged (owner's decision): hints such as
  "release for the menu" would bury the log. Code that wants a line kept calls the log as well as `say`.
- Logged today: render done (info), cancelled (warning), failed (error), source `render`; open and save failures (error, source `file`);
  `curvy.log` from scripts (source `script` by default).
- `unseen()` counts warnings and errors since `markSeen()` (the status bar badge); `onAdded`, `onChanged` (cleared or seen).

## Threads

A render cook runs on the worker while the canvas cooks the document on the main thread. They share no node objects (the render has its
own `Network`). The jitnodes `NodeRegistry` (asset definitions) is read and written without a lock, but only by loading and the asset
library calls, which run on the main thread (script calls are guarded onto it too); the cook path does not touch it. Python nodes in the
render copy take the GIL through jitnodes' worker hooks. Not yet tested: a render of a document with Python nodes while the console runs a
long script.

## Status bar

The hint bar (`Resources/workspace.newui`, from `docs/mockups/workspace.html`) has, between `hintKeys` and `hintInfo`:

- `taskPane` (`taskLabel`, `taskProgress`, `taskPercent`, `taskCancel`): shown while a task runs or waits. The label is the running
  task's, with "(+N queued)"; the percent is empty while unknown. **Cancel** (a hot-link label) cancels the running task only.
- `logBadge`: "N problems" in red (`#e5484d`, no theme role for it) while the log has unseen warnings or errors. A click marks them seen
  and fires `ActivityController::onShowLog`: the workspace opens the Activity panel and says the latest problem in the hint bar.

`ActivityController::bindStatus(root)` finds the views (any may be missing) and refreshes on `TaskCenter::onChanged` and the log's
delegates. Flex does not measure text, so the labels and the pane are sized to their text in code. The views are visible in the file
(the validator refuses a hidden SubView) and hidden in code. The `.newui` nodes were converted from the mockup as a fragment and spliced
in by hand, with theme `textRole`s (`ControlText`, `MutedText`) in place of the mockup's fixed colours.

## Activity panel

`ActivityPanel` (`include/curvy/ui/workspace/activitypanel.h`, `Resources/activityPanel.newui` from `docs/mockups/activityPanel.html`), panel id
`activity`, the last row of the panel table (so saved layouts keep the other panels where they were), collapsed by default. Shown by
`panels.activity` (which expands a panel it shows) and by the badge (`WorkspaceController::showActivityPanel`: right dock shown, not
user-hidden, expanded).

- **Tasks**: one row per `TaskCenter::tasks()` entry (`ActivityTaskItem`: label, state or "running 42%" at the right, a thin accent bar
  along the bottom while it runs; failed in red, cancelled in amber). Buttons: **Cancel** (the selected task; the running one when none is
  selected; a selected finished task cancels nothing), **Cancel all** (`TaskCenter::cancelAll`), **Clear finished**.
- **Messages**: the log, oldest first, scrolled to the newest (`ActivityMessageItem`: time, severity dot, source, text). The filter is
  All / Problems (warnings and errors) / Errors. **Clear** empties the log.
- It follows `TaskCenter::onChanged` and the log's delegates itself (`Component::connect`), keeping the selected task by id across
  refreshes. Layout is in code (`layoutAll`, like the Select panel); the `.newui` rows are found by name and their flex layouts dropped.
  It asks the dock for 300 px; the log list takes whatever height the panel gets (down to a small minimum, below which the body scrolls),
  and the log's Clear sits at the right end of the filter row. A full right dock scrolls (`PanelDock`, mouse wheel).
- The hint bar's `taskLabel`, `taskPercent` and `logBadge` have empty text in `workspace.newui` (the mockup keeps sample text for the
  preview).
- The `.newui` was converted from the mockup and then given theme roles (`ControlBackground`, `WindowBackground` + `ControlBorder` for the
  list boxes, `MutedText` for the titles) like `selectPanel.newui`.

## Python

`curvy.log`, `curvy.messages`, `curvy.tasks`: see `docs/py-curvy-module.md`.

## Tests

`tests/test_taskcenter.cpp` (`TaskCenter.*`, `MessageLog.*`), `DocumentsControllerTest.aRenderLeavesTheDocumentFreeAndLogsItsOutcome`,
`aSecondRenderWaitsForTheFirst`, `closingWithARenderGoingAsksAndCancelsOnYes`, `aFailedSaveIsLoggedAsAnError`,
`ScriptModule.scriptsWriteToTheMessageLogAndReadTheBackgroundTasks`, `ActivityStatus.theTextsOfThePaneAndTheBadge`,
`DocumentsControllerTest.theTaskPaneShowsWhileARenderRunsAndItsCancelStopsIt`, `theBadgeCountsUnseenProblemsAndAClickSaysTheLatest`,
`ActivityPanelTexts.statesFiltersAndTheClock`, `DocumentsControllerTest.theActivityPanelFollowsTheLogAndFiltersIt`,
`theActivityPanelListsTheRendersAndItsCancelStopsTheRunningOne`, `theCommandAndTheBadgeOpenTheActivityPanel`; the panel table in
`PanelTableTest.*`. No GUI test yet.

## Not yet

- No per-row cancel button in the task list (rows are painted items); Cancel acts on the selection.
- Not checked in the running app or by the GUI suite.
