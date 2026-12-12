# Fixes: callback controllers, checker gaps, window rect

Status: plan, 2026-12-11, rechecked against curvy `v2` at `214541f` (ring menu stage 4, the designer's final step) with newui at `b06869f`. Ready to do. Nothing here has been built or run. The checker changes were prototyped on a scratch copy of `tools/checkViewOwnership.py`, and the findings listed are what that copy reported.

Progress: A + B done 2026-12-11 (CQ-08; curvyTests 1582 pass, 1 skipped; GUI pyeditor 5/5, pyconsole 4/4, scripteditorsettings 4/4 OK). C done 2026-12-12 (CQ-09: newui `Frame::windowRect()` with `unittests/test_framewindowrect.cpp`, Win32 only as newui has no Mac port yet; `openDesigner` and `floatingPosition` use it, no `GetWindowRect` left in either; curvyTests 1583 pass, 1 skipped). D done 2026-12-12 (CQ-10; curvyTests 1584 pass, 1 skipped). The plan is complete.

Order: A and B go in one change (B would fail the build until A is done, and `ALLOWED` must not grow). C is a newui change followed by a small curvy change. D is a small standalone fix.

**Recheck after stage 4 (`214541f`).** The current checker still passes, and the prototype reports the same 10 findings, with the same lines, as before stage 4. Stage 4's new code adds nothing to this plan:

- `RingsPage` is a `SubView`, and its `takePlaceOf` frees the loaded content before returning on failure (the pattern D asks for).
- The Settings dialog session (on the stack, not a Component) holds `ScopedConnection`s to the page, as it does for the Keyboard page.
- `settingsdialog::Rings` carries `std::function`s as plain data passed to `run()`.
- Import and export use newui's `FileDialogOptions`, not raw Win32.

---

## A. Text controllers with `std::function` callbacks become Delegates

Three newui `TextController` subclasses are defined in `.cpp` files. They take `[this]` lambdas from their view and keep them as `std::function` fields. This is the pattern CLAUDE.md forbids ("No `std::function` event members, and never store a lambda in another object's event"). It doesn't crash today, because each controller dies with its own view, but nothing enforces that.

| Class | File | Fields | Set at |
|---|---|---|---|
| `EditorController` | `src/ui/scripting/codeeditorview.cpp:30` | `openFind`, `openReplace`, `stepFind`, `closeFind` (public), `execute_` (constructor argument) | lines 264–272 |
| `FindFieldController` | `src/ui/scripting/codeeditorview.cpp:199` | `step_`, `close_` (constructor arguments) | lines 284, 327 (find and replace fields) |
| `HistoryController` | `src/ui/scripting/pyconsolepanel.cpp:22` | `recall_` (constructor argument) | line 52 |

### Change

Each field becomes a `newui::Delegate` on its controller, and the view subscribes with `connect` (so either side going first drops the subscription):

```cpp
class EditorController : public TextFoldingController {
public:
    EditorController(Control& owner, std::shared_ptr<const CodeLanguage> language);
    newui::Delegate<EditorController> onExecute;                 // Ctrl+Enter, F5
    newui::Delegate<EditorController> onOpenFind;                // Ctrl+F
    newui::Delegate<EditorController> onOpenReplace;             // Ctrl+H
    newui::Delegate<EditorController, bool> onStepFind;          // F3 / Shift+F3: backward
    // Query: Esc closes a find bar when one is open. Nobody answers: false (Esc goes on to the editor).
    newui::Delegate<EditorController, bool&> closeFind;
    ...
};

class FindFieldController : public TextController {
public:
    explicit FindFieldController(Control& owner);
    newui::Delegate<FindFieldController, bool> onStep;           // F3 / Shift+F3
    newui::Delegate<FindFieldController> onClose;                // Esc
};

class HistoryController : public TextController {                // pyconsolepanel.cpp
public:
    explicit HistoryController(Control& owner);
    newui::Delegate<HistoryController, int> onRecall;            // Up -1, Down +1
};
```

- In `handleKeyDown`, Esc becomes `bool closed = false; closeFind.syncCallFirst(*this, closed); if (closed) { return SyncReturn::Handled; }`. This keeps today's behaviour, where Esc only stops at the editor when a find bar was open. Never `postCall` it (it's a query).
- `onExecute` replaces the `execute_` constructor argument and its `if (execute_)` guard. With no listener the key is still `Handled`, as today.
- In `CodeEditorView`'s constructor, create the controller, `connect` its delegates (`connect(controller->onOpenFind, [this](EditorController&) { showFind(); return SyncReturn::Handled; })` and so on), then `text_->setController(controller)`. Both find fields `connect` `onStep` / `onClose` to `findNext` / `hideFind`. `PyConsolePanel` connects `onRecall` to `recall`.
- `dynamic_cast<EditorController*>(&text_->controller())` at line 474 is unchanged.
- The classes can stay in the `.cpp` files: B makes the checker read sources. Move them to a header only if a test needs to reach them.

### Tests

- Unit: `tests/test_codeeditorview.cpp` and `tests/test_pyconsolepanel.cpp`. Add or extend cases for Ctrl+F / Ctrl+H open the bars, F3 and Shift+F3 step, Esc with a bar open closes it and with none open falls through, Ctrl+Enter / F5 fire `onExecuteKey`, and Up / Down recall history. Send the keys through the control's `handleKeyDown`, as the existing tests do.
- GUI (ask before running, one file at a time): `tests/gui/test_curvy_pyeditor.py`, `test_curvy_pyconsole.py`, `test_curvy_scripteditorsettings.py`.

---

## B. Close the two gaps in `tools/checkViewOwnership.py`

### Gap 1: classes defined in `.cpp` files are never parsed

`main()` parses classes only from `--headers`; `--sources` files go only to the line scan (`scan`). So the class rules (`events`, `static`, `views`, `frame`, `model`, `owned` by value) never see a class in a `.cpp`.

Fix, in `main()`'s sources loop:

```python
with open(path, encoding="utf-8", errors="replace") as f:
    text = f.read()
curvy_classes += parse(path, text)
files.append((path, text, layerOf(path, (args.headers, args.sources))))
```

What the prototype reports with this change (everything else stays clean):

- `events`: the 8 fields in section A.
- `static`, two more classes made only of static members:
  - `ViewFile` (`src/document/sketchdocument.cpp:129`, the file's "view" section `write`/`read`). Make them free functions in the same anonymous namespace (`writeViewSection`, `readViewSection`).
  - `ColorMath` (`src/ui/swatches/colorpickercard.cpp:21`, `grayOf`, `toCmyk`, `fromCmyk`). Make them free functions in the same anonymous namespace. The CMYK work may later move proper conversions to `base/colorspace`; not needed for this fix.

### Gap 2: the stored-lambda rule only matches members named `on…`

`FOREIGN_LAMBDA` requires the assigned member to match `on[A-Z]\w*`, so `controller->openFind = [this]() {...}` passes.

Fix: in `check()`, after classes are parsed, collect the names of every `std::function` data member of every Component class, newui and curvy (`cls["events"]` for classes in `components`). In the source scan, report `x->name = [captures]` / `x.name = [captures]` with `this`, `&` or `=` captures when `name` is in that set, as well as the existing `on…` match. Keep the `on…` form for callbacks on non-Component newui types. Plain-data callbacks (command and menu entries' `enabled` / `checked` / `run`, `AssetManagerHooks`, a tool context's `say`, `settingsdialog::Rings`) are on non-Component structs and are not matched; CLAUDE.md allows those.

Prototype result: `codeeditorview.cpp` lines 265–268 (`openFind`, `openReplace`, `stepFind`, `closeFind`). After A, nothing.

### Self-test additions (`selfTest()`)

- A `.cpp`-only Component class with a `std::function` member is reported under `events`.
- A `.cpp`-only class with only static members is reported under `static`.
- `obj->doThing = [this]() {}` is reported when `doThing` is a `std::function` member of a Component class, and not reported when it is a field of a plain struct.

Everything in `ALLOWED` stays empty: land B together with A and the `ViewFile` / `ColorMath` changes.

---

## C. Window position without Win32 calls in curvy (newui first)

Stage 3 added `::GetWindowRect(context_.frame.frameHandle(), &owner)` with a `RECT` in `RingsController::openDesigner` (`src/ui/workspace/ringscontroller.cpp:280` after stage 4) to place the designer next to the main window. `PanelsController::floatingPosition` (`panelscontroller.cpp:269`) does the same for floating panels.

Why not use `Frame::getBounds()`: in newui's `src/frame.cpp`, `WM_SIZE` puts the **client** size into `bounds_`. `WM_MOVE` fires `onPosChanged` with the client origin but **does not update `bounds_`**. So `getBounds()` is not a reliable outer window position, which is presumably why the raw call was used.

### newui change (per the rule that framework fixes go in newui)

- Add `Rect Frame::windowRect() const`: the outer window rectangle in screen coordinates, or an empty rect when there is no native window. Win32: `GetWindowRect(frameHandle_)`. The Mac port implements it from the `NSWindow` frame.
- Separately, decide whether `bounds_` should track `WM_MOVE` (and whether it means client or window rect). That's a behaviour change for every newui user, so make it its own change with its own tests. `windowRect()` doesn't depend on it.
- Test in `unittests/`: create a frame, `moveTo` a known rect, and check that `windowRect()` matches after the messages are pumped.

### curvy change (after the newui submodule pointer is updated)

- `RingsController::openDesigner`: `const Rect owner = context_.frame.windowRect(); if (!owner.isEmpty()) { designerFrame_->moveTo(Rect(owner.left() + 60.0f, owner.top() + 60.0f, 1180.0f, 760.0f)); }`.
- `PanelsController::floatingPosition`: the same, from `f->windowRect()`.
- Not in scope, but the same kind of thing for the Mac port: `SettingsController` (window placement and monitor, about 11 Win32 calls), and `GetCursorPos` in `panelframe.cpp:11` and `swatchstrip.cpp:645`. They would want `Frame` placement and `Application` cursor/monitor helpers in newui later.

---

## D. `RingDesigner` constructor error path

`RingDesigner::RingDesigner` (`src/ui/workspace/ringdesigner.cpp`) calls `addChild(content_)` and then throws if a list, drop-down or the preview host is missing from `ringDesigner.newui`. `~SubView` doesn't delete children, so the loaded content leaks on that path. Stage 4 didn't change `ringdesigner.cpp`, so this still applies (`addChild` at line 68, the throw at line 85).

Fix: look the controls up on `content_`, and throw (after `content_->free()`) before `addChild`, as `RingsPage::takePlaceOf` does. Alternatively, before throwing, `removeChild(content_)` and `content_->free()`. It's only a failure path, so it can go in with A–C or on its own.

---

## Done means

- No `std::function` member remains on any Component class in `include/` or `src/`, and no lambda is stored in another object's callback field.
- `checkViewOwnership.py --self-test` passes with the new cases, and the full check passes with every `ALLOWED` set still empty.
- `python tools/runTests.py --all` passes. The three scripting GUI scripts report `OK`.
- No `GetWindowRect` remains in `ringscontroller.cpp` or `panelscontroller.cpp`.
- `docs/project-tracker.xlsx` has rows for A+B, C and D (through `tools/projectTracker.py`). `docs/cleanup-plan.md` notes the two checker gaps as closed.
