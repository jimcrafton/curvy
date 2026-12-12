# Background tasks and the message log

Goal: render to disk without holding the document busy, and give long work a place to report progress and results that other features
can reuse. Planned 2026-11-30 (animation phase 1, "render without holding the document busy").

## Today

- `file.renderOutput` runs on `DocumentsController`'s one `BackgroundTask`, shared with open and save. While it runs `busy_` is set and
  every command and edit is refused.
- `RenderJob` already copies the graph on the main thread and renders only the copy, so the lock is not needed for render.
- Progress and results go through `WorkspaceModel::say()` into the hint bar's one text slot; any later message overwrites them.

## Owner's decisions (2026-11-30)

| Question | Decision |
|---|---|
| Panel shape | One **Activity** panel: running and queued tasks on top, the message log below |
| Concurrency | One render at a time; more are queued |
| `say()` and the log | `say()` stays a passing hint and is **not** logged; only explicit `log()` calls are kept |
| Order | Core first (TaskCenter, MessageLog, tests, Python), then the status bar pane, then the mockup and panel |

## Design

### 1. TaskCenter (core, `include/curvy/services/taskcenter.h`)

- Owned by the workspace; its API is main thread only. The work of a task runs on a worker (`BackgroundTask`).
- A task: id, label, kind (`"render"`, ...), state (queued, running, done, failed, cancelled), `TaskProgress`, result message.
- A FIFO queue, one task running at a time.
- Delegates: added, changed (state or progress, polled on a timer for progress), finished.
- `cancel(id)`, `cancelAll()`. A queued task is dropped at once; a running one stops between frames.
- Render moves here and no longer sets the document busy. Open and save keep `DocumentsController`'s busy lock, because they really do
  change the document.
- Closing the document leaves a render running (it owns its copy). Quitting with tasks running or queued asks first.
- Esc does not cancel background tasks.

### 2. MessageLog (core, `include/curvy/services/messagelog.h`)

- Entries `{time, severity (info / warning / error), source, text}`, capped (about 1000; the oldest go).
- `onAdded` delegate; `clear()`; an unread count of warnings and errors for the status bar badge.
- Logged: render finished, failed or cancelled; open and save errors. Others add calls as they need them.

### 3. UI

- Status bar: a task pane right of `hintKeys`: label, percent and a small bar while something runs; a badge for unread warnings and
  errors. Clicking opens the Activity panel.
- Activity panel: tasks (progress bar, cancel button each), then the log (severity filter, Clear). HTML mockup first, converted with
  `html-mockup-to-newui`.
- Commands: `tasks.cancelAll`, `panels.activity` (was `panel.activity` until 2026-12-12; see `docs/command-index.md`).

### Python

- `curvy.tasks()` read-only list; `curvy.log(text, severity="info")`; `curvy.messages()`.
- `render_output()` stays synchronous.

## Risks to check first

- An on-screen cook and a render cook running at once: shared jitnodes registries (asset definitions edited while a render runs).
  Audit, and cover with a test.
- Python nodes on the render worker: jitnodes gives up the GIL around worker cooks; check with the console running a script.

## Steps

1. Core: `MessageLog`, `TaskCenter`, tests; move render onto `TaskCenter`; logging of render and open/save results; Python bindings;
   `docs/task-center.md`. Done 2026-11-30.
2. Status bar task pane and badge. Done 2026-11-30 (`docs/task-center.md`, "Status bar").
3. Activity panel: mockup, `.newui`, panel class, commands, docs. Done 2026-11-30 (`docs/task-center.md`, "Activity panel"). One
   deviation: Cancel acts on the selected task instead of a button on each row.
