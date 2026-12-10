# newui: component ownership plan (Delphi-style owner, free notification, safe delegates)

Status: plan, 2026-11-27 (revised the same day: commit rule, and the decisions marked **Decision** below), against `jimcrafton/newui` (default branch, as vendored in curvy `v2` at `3c2d8a9`). Written as a working brief for Claude. **All of this work is in newui. curvy only uses the result** (see `WorkspaceController-restructure-plan.md`). Nothing here has been built or run; file names and behaviour were read from the code and must be re-checked before editing.

---

## 1. Goal

Give newui one lifetime model, borrowed from Delphi's VCL:

- **Everything that needs managed lifetime is a `Component`** (views, controllers, models already are).
- **A component has an owner**, separate from a view's visual parent. The owner frees what it owns. Views only clean up UI-specific state; they do not decide when objects are deleted.
- **The setup rule for any controller or view:** create it on the heap, give it an owner (the root view, or another component), never delete it yourself. When the root goes, everything goes, in a defined order.
- **References and callbacks between components clean themselves up** when either side is freed (Delphi's free notification), so no application has to clear callbacks by hand.

**Done means:**
1. A component can be given an owner and is then freed by it, in reverse order of ownership, with every descendant marked `Destroying` first.
2. A view with an owner is not deleted by its parent: reparenting (dock to floating frame and back) never changes who frees it.
3. At window close, components owned by the root view are freed **before** the view tree is torn down.
4. `Connections` (and a new `ScopedConnection`) are safe whichever side is destroyed first.
5. A `ComponentRef<T>` becomes null when its target is freed.
6. `release()` frees a component later, from the run loop, so a component can ask to be freed from inside its own event handler.
7. Existing code that never sets an owner behaves exactly as before (opt-in), and the newui unit tests and demos still pass.
8. `Frame` is a `Component` too (stage 6): `Application` owns frames, a frame owns its root view and its controller, tool and popup frames are owned by whoever opened them, and freeing a frame takes its native window down first.

## 2. Non-goals

- No garbage collection, reference counting of views, or `shared_ptr` ownership of views.
- No change to layout, painting, input routing, reflection or `.newui` file format (except possibly reading an owner name later, see section 9).
- Not a requirement that every existing newui class adopt owners now.

## 3. Current state (what Claude will find)

### 3.1 `Component` (`include/newui/component.h`)

- Base of `View`, `Model`, `Controller`. Holds a name, design-time flags, `ComponentState` (`None`, `Destroying`, `Initializing`, `Initialized`), settings, `onPropertyChanged`.
- Its comment says: "Not a Delphi TComponent - just a name and the design-time flags." **No owner, no owned list, no free notification.**
- `virtual ~Component() = default`.

### 3.2 Views

- `View::addChild` / `SubView::addChild` attach a child (raw pointer list `childViews_`, `internal_setParent`, `propagateRootView`, `initialize()`).
- `SubView::removeChild` / `RootView::removeChild` detach **without deleting**; the caller then owns the child. curvy's `FloatingPanels` relies on this (`panel->setParent(dock)` / `setParent(&frame->rootView())`).
- `View::destroy()` (`src/view.cpp`): `markDestroying()` on the subtree, then repeatedly takes `childViews_.front()`, calls `child->destroy()` and **`delete child`** (front to back, creation order), then fires `onDestroyed(*this)`. So **the visual parent owns and deletes its children**.
- `SubView::destroy()` marks destroying, detaches from its parent, then `View::destroy()`.
- `RootView::destroy()` is `View::destroy()`, its own `onDestroyed`, then `releaseWindow()`.
- `View::onDestroyed` is a `Delegate` (`DestroyedDelegate`).

### 3.3 Window close sequence (`src/frame.cpp`)

`WM_CLOSE` → `onClosing(canClose)` (`FrameController::frameShouldClose`) → `onClosed` (`frameWillClose`) → `DestroyWindow` → `WM_DESTROY` → `destroy()` (tears down the root view and everything in it) → `PostQuitMessage`. `Frame`'s destructor throws "root view not destroyed!!!" if a live window's root was never destroyed.

An application's `FrameController` (curvy's `WorkspaceController`) usually lives on the stack in `main` and is destroyed **after** `app.run()` returns, that is **after** all its views are gone. That inversion is the root cause of curvy's hand-written teardown.

### 3.3b Frame types (checked in `src/frame.cpp`, `toolframe.cpp`, `popupframe.cpp`, `application.cpp`)

- `Frame` is **not** a `Component` (its own hierarchy: `Frame`, `ToolFrame : Frame`, `PopupFrame : Frame`; also `Dialog`, `DropDownList` per comments). It already has `setName()`, binding/converter/group ownership (deleted in its destructor before the views), and delegates `onCreated`, `onDestroyed`, `onClosing`, `onClosed`, size/position/title.
- `Frame::destroy()` fires `onDestroyed`, then `rootView_->destroy()` and `delete rootView_`. The root view is created and deleted by the frame itself.
- Base `Frame` `WM_DESTROY`: `destroy()` then **`PostQuitMessage(0)`**, so any plain `Frame` is "the main window". `ToolFrame` and `PopupFrame` override `WM_DESTROY` without quitting.
- `ToolFrame`: `initialize(HWND owner)` requires an owner window (stays above it, Windows destroys it with it). `WM_CLOSE` only **hides** it and fires `onClosed` (curvy re-docks the panel); the window is destroyed in `~ToolFrame` (`DestroyWindow` if the handle is alive), because `Frame`'s destructor throws on a live window.
- `PopupFrame`: owner required, `WM_DESTROY` without quit.
- The main frame's owner `HWND` is the application's dummy window. `Application::setFrame(Frame*)` stores one **non-owning** pointer; there is no list of frames.
- Who owns frames today: curvy's main frame is a stack object in `main`; tool frames are `std::unique_ptr` members (`WorkspaceController::pointFrame_`, `FloatingPanels` entries `std::unique_ptr<PanelFrame>`). (Superseded 2026-11-29: the main frame comes from `Application::createFrame`, and the tool frames are owned by `GraphController` and `FloatingPanels`.)
- I did not find where `frameHandle_` is reset to null after `WM_DESTROY` / `WM_NCDESTROY` (in `frame.cpp`, `toolframe.cpp` and `popupframe.cpp` the only assignment found is at creation, `frame.cpp:102`); check that before relying on `frameHandle() == nullptr` as "window gone".

### 3.4 Controllers (`include/newui/controllers.h`)

- `Controller : Component` owns one `Model` (`unique_ptr`) and a `Connection` to its `onChanged`.
- `FrameController : Controller` drives one `Frame`: waits for `onCreated`, calls `frameDidLoad()`, forwards `frameShouldClose`, `frameWillClose`, `frameDidResize`. Does not own the frame.
- `ViewController : Controller` owns one root `SubView`, `present` / `dismiss`, and a **non-owning** `std::vector<ViewController*> childControllers_`.

### 3.5 Delegates (`include/newui/delegate.h`)

- `Delegate<Sender, Args...>`: lock-free multicast; `slots_` is a `shared_ptr<const SlotList>` published with atomic CAS. `add()` returns a `Connection`, which is **only an id**. `remove(Connection)` must be called on the delegate object itself.
- `syncCall` / `syncCallFirst` iterate a snapshot; `postCall` captures the snapshot and a raw `sender` pointer and runs later on the run loop.
- `Connections` stores, per connection, a lambda capturing **`&delegate` by reference** and calls `delegate.remove(connection)` on `clear()` / destruction. Its comment: "Every delegate added here must still exist when the Connections is cleared or destroyed - an observer has to be destroyed before the subjects it observes."
- Consequences: (1) safe only if the observer dies first; (2) no single-connection RAII handle; (3) a listener removed while a `syncCall` is running, or after a `postCall` was queued, can still run once.
- `Delegate` is copyable; a copy starts with the same snapshot pointer and then evolves independently.

## 4. Design

### 4.1 Ownership on `Component`

```cpp
class Component {
public:
    Component* owner() const;
    const std::vector<Component*>& components() const;   // owned, in insertion order

    // Add / remove an owned component: see 4.1a for the full contract.
    void addComponent(Component* child);
    void removeComponent(Component* child);
    void setOwner(Component* newOwner);                   // same as newOwner->addComponent(this), or removal when null
    std::size_t componentCount() const;
    Component* findComponent(const std::string& name) const;   // direct owned component with that name, or nullptr

    // Convenience: new T(args...), owned by this. The normal way to create an owned component.
    template<typename T, typename... A> T* createOwned(A&&... args);

    // Frees this component now: see 4.2. Never call `delete` on an owned component.
    void free();
    // Frees it later, on the application run loop (Delphi's Release). Idempotent. Marks it Destroying at once.
    void release();
    ...
private:
    Component* owner_ = nullptr;
    std::vector<Component*> components_;
};
```

- **Ownership operations are UI-thread only.** Assert it in debug builds (record the thread that created the run loop).
- **Owner and parent are independent.** A view can be owned by the root view (or a controller) while its parent is any container. When no owner is set, today's rule stays: the visual parent deletes it.

### 4.1a `addComponent` / `removeComponent` contract

Named after newui's `addChild` / `removeChild` (Delphi calls them `InsertComponent` / `RemoveComponent`). They manage **ownership only**: they never attach or detach a view from its visual parent, and never free anything.

`owner.addComponent(child)`:
- `child` must be a heap object (made with `new` or `createOwned`) and must not be held by a `unique_ptr`, the stack, or another container that deletes it. Debug builds mark it as owned and assert on that later in `~Component` (4.7).
- If `child` already has a different owner, it is first removed from that owner (a **move** of ownership, as in Delphi). If `owner` already owns it, nothing happens (it keeps its place in the order).
- Appended to the end of `owner`'s list. Freeing order is reverse of this list (4.2), so later-added components are freed first.
- Errors (assert in debug, ignore in release): `child` is null; `child == owner`; `child` is an owner of `owner` at any level (a cycle); either is `Destroying`; called off the UI thread.
- Fires `onComponentAdded(owner, child)` (a `Delegate` on the owner), and the virtual `notification(child, Operation::Inserted)` on the owner, so containers such as a designer can track what they own.
- Does **not** change `child`'s visual parent, root view, name, or settings registration.

`owner.removeComponent(child)`:
- If `owner` does not own `child`, nothing happens.
- Removes `child` from the list and sets `child->owner()` to null. **`child` is not freed:** the caller now owns it and must free it, give it a new owner, or let its visual parent delete it (a view with no owner falls back to today's parent ownership).
- Not allowed while `owner` is freeing its owned components (step 5 of 4.2); assert in debug.
- Fires `onComponentRemoved(owner, child)` and `notification(child, Operation::Removing)` on the owner.

`child.setOwner(newOwner)`:
- Convenience: `newOwner->addComponent(this)`, or `owner()->removeComponent(this)` when `newOwner` is null.

`createOwned<T>(args...)`:
- `auto* c = new T(args...); addComponent(c); return c;` with the "made by createOwned" debug flag set. The normal way to make an owned component in one step.

`components()`, `componentCount()`, `findComponent(name)`:
- Read-only access to the owned list in insertion order; `findComponent` searches direct owned components only (as Delphi's `FindComponent`), not the visual tree and not recursively.
- Iterating `components()` while adding or removing is not supported; take a copy first.

Name uniqueness: owned components are not required to have unique names (newui's `RootView` name manager already handles view names). `findComponent` returns the first match.

Tests for this contract are in stage 2: add, add again (no-op), move between owners, remove hands ownership back, remove then free manually, `setOwner(nullptr)`, cycle and self-ownership assertions, add during the owner's free asserts, `findComponent` by name, ordering after a move.

### 4.2 Freeing order (the core of the design)

`free()` on component C:

1. If C is already being freed, return (re-entrancy guard). **Decision:** this is its own flag, set here. It is not the `Destroying` state: `release()` marks C `Destroying` at once, and the deferred `free()` must still run on it.
2. Mark C and **everything it owns, recursively** `Destroying` (views also mark their visual subtree, as `markDestroying()` does today). From here, layout, resize and delegate calls on them do nothing (see 4.4).
3. **Free notification:** tell every component that asked to hear about C (4.3) that C is going, expire C's lifetime token and clear its component-owned `connections()`, so every `ComponentRef<C>` and every connection to C's delegates is dead. **Decision:** this happens before `beforeDestruction()`, so nothing calls back into C while or after it stops its work. Work stopped in step 4 must therefore finish synchronously (cancel, then wait) and must not depend on a delegate, a `Callback` or a posted completion reaching C.
4. Call the virtual hook `beforeDestruction()` on C (most-derived override runs while the whole object is intact). This is where a controller stops timers, cancels work, unregisters actions.
5. Free C's owned components **in reverse insertion order** (each through `free()`, so the same steps apply recursively).
6. If C is a view: first detach C from its visual parent if it still has one, as `SubView::destroy()` does today (including the root view's hover, focus and capture cleanup, `notifySubViewRemoved`), so no parent keeps a pointer to it. Then run the existing view teardown for its visual children (`View::destroy()`), but **children that have an owner are detached, not deleted** (their owner frees them; normally they were already freed in step 5).
7. Remove C from its owner's list, then `delete C`.

`release()` on component C marks it `Destroying` and posts the `free()` to the run loop. **Decisions:**

- The posted task holds C's lifetime token and does nothing if it has expired. C may be gone by then, because its owner was freed or something called `free()` first. (`release()` itself does not expire the token; step 3 does.)
- A released view is hidden at once (`setVisible(false)`), so it is not left on screen unable to lay out or respond. It stays attached until the deferred `free()`, because detaching during its own event dispatch is what `release()` exists to avoid.

Why explicit `free()` and not "the base destructor deletes owned components": in C++ the base destructor runs after the derived object's members are gone, so owned components that refer to their owner's derived state would run against a half-destroyed object. `~Component` keeps a fallback: if the owned list is not empty (someone used `delete`), free them and assert in debug builds.

**Order at window close.** `RootView::destroy()` (called from `WM_DESTROY`) becomes: mark the whole tree `Destroying`, **free the root view's owned components first** (reverse order; typically controllers), then tear down the view tree as today, fire `onDestroyed`, release the window. So a controller owned by the root view is always gone before the views it observes, which is exactly the order `Connections` was designed for.

Option to evaluate (not required): `Frame` could also free root-owned components on `onClosed` (`frameWillClose`), before `DestroyWindow`, so controllers are gone while the HWND still exists. Decide by testing whether any controller needs the window during its own teardown (for example to save window placement); if one does, free in `WM_DESTROY` before the root view, as above.

### 4.3 Free notification and `ComponentRef<T>`

Two layers, both in newui:

1. **Lifetime token.** Every `Component` holds a `std::shared_ptr<ComponentLife>` (a tiny control block, created lazily on first use) and exposes `std::weak_ptr<const void> lifetime() const`. Step 3 of `free()` resets it. This is the same pattern curvy already uses on `GraphDocument::lifetime()` and jitnodes `Network::lifetime()`.
2. **`ComponentRef<T>`** (`include/newui/componentref.h`): holds `T*` plus the target's weak lifetime. `get()` returns null once the target is freed; `operator->` asserts. Replaces every "set my pointer to null in your `onDestroyed`" handler.
3. **Delphi-style notification** for components that must *do* something when another goes (not only forget a pointer): `void freeNotification(Component& other)` registers interest (both directions are cleaned up when either is freed); the virtual `notification(Component& other, Operation::Removing)` is called in step 3, and a `Delegate onFreeing` fires for non-component listeners. Keep the registry small: a vector of raw pointers on each side, removed in step 3.

### 4.4 Safe delegates and connections

Change `Delegate` so a `Connection` can outlive its delegate safely:

- Move `slots_` into a small shared state: `std::shared_ptr<State>` where `State { std::shared_ptr<const SlotList> slots; }` (atomic publish as today). A copy of a `Delegate` gets a **new** `State` with the same slots (keeps today's independent-after-copy semantics).
- `Delegate::add` returns a `Connection` that holds `{id, std::weak_ptr<State>}`. Add `Connection::disconnect()`: if the state is still alive, remove the slot; otherwise do nothing. Keep `Delegate::remove(Connection)` for existing callers.
- `Connections` stores `Connection`s (no `&delegate` lambdas), so `clear()` is safe in **any** destruction order. Remove the "observer must be destroyed first" restriction from its comment once tested.
- Add **`ScopedConnection`**: move-only, disconnects in its destructor.
- **In-flight calls:** give each `Slot` a `std::shared_ptr<std::atomic<bool>> active`; `remove` / `disconnect` clear it; `syncCall`, `syncCallFirst` and the `postCall` task skip slots whose flag is false. This closes "removed but still called once" for both synchronous re-entrancy and posted calls. `postCall` also skips if the sender component is `Destroying` or freed (check its lifetime token when the sender is a `Component`).
- **Component-owned connections:** `Component` gets a protected `Connections& connections()` (lazily created) and a helper `connect(delegate, fn)`. They are cleared in step 3 of `free()`, so any component's subscriptions disappear with it without a destructor.

### 4.5 Single-listener callbacks with a return value

Some callbacks need a value back and one listener only (curvy examples: `onCheckPython` returning `std::optional<SyntaxProblem>`, `presentMenu`). `Delegate` returns only `SyncReturn`. Add:

```cpp
// include/newui/callback.h
template<typename Sig> class Callback;           // Callback<R(Args...)>
template<typename R, typename... Args>
class Callback<R(Args...)> {
public:
    // Installs fn on behalf of `owner`; cleared automatically when owner is freed (or when set again).
    void set(Component& owner, std::function<R(Args...)> fn);
    void clear();
    explicit operator bool() const;               // set and owner alive
    R operator()(Args... args) const;              // requires operator bool; R must be default-constructible or use call(default)
    R call(R fallback, Args... args) const;        // fallback when unset or owner freed
};
```

It holds the owner's weak lifetime, so it behaves as unset once the owner is gone, even if nobody cleared it.

### 4.6 Controllers

- `Controller` is already a `Component`, so it can be owned like any other. The recommended pattern, documented in `controllers.h`: a `FrameController` builds its feature controllers in `frameDidLoad()` with `frame().rootView().createOwned<FeatureController>(...)`, so the root view frees them first at close (4.2).
- Add `virtual void beforeDestruction()` usage notes for controllers: stop timers (`RunLoop::cancelDelayed`), cancel background work, unregister run-loop actions.
- `ViewController::addChildController` may set the child's owner to the parent controller (so dismissing a parent frees its children). Make this an explicit option, not a silent change, because existing callers may own child controllers themselves.
- The top-level `FrameController` (application's window controller) can stay where it is (stack in `main`); once its features are owned components it has little left to tear down.

### 4.7 Rules and assertions

- An owned component is never deleted with `delete`, never held in a `unique_ptr`, never on the stack. Debug check: `createOwned` / `addComponent` set a flag; `~Component` asserts that an owned component is being destroyed by `free()`.
- `addComponent` on a component that already has an owner moves it (Delphi semantics); adding a component to itself or to one of its own owned components is an error (see 4.1a).
- Freeing during a callback of the component itself must use `release()`; `free()` asserts if the component is inside one of its own delegate calls (track a call depth on the sender when it is a `Component`, cheap).
- Everything stays opt-in: a component with no owner is untouched by any of this.

### 4.8 Frames as components

`Frame` derives from `Component` (keep its existing API). Then:

- **`Application` owns frames.** Add `Application::createFrame<T>(args...)` (heap, owned by the application) and a list of owned frames; `setFrame` / `getFrame` stay and mean "the main frame". Quitting moves from `Frame`'s `WM_DESTROY` to `Application`: when the **main** frame is freed (or its window destroyed), the application posts quit. Then a plain `Frame` used as a secondary window no longer quits the app by accident.
- **A frame owns its root view** as an owned component (created in `initialize`/`WM_CREATE` as today). This is where "free root-owned components first, then the view tree" (4.2) runs.
- **A frame owns its controller.** The recommended setup becomes `auto* frame = app.createFrame<Frame>(); frame->createOwned<MyFrameController>(*frame);`. `FrameController` already requires the frame to outlive it; ownership makes that guaranteed. A `FrameController` not owned by its frame (today's stack pattern) still works.
- **Tool and popup frames are owned components** of whatever opened them: a controller, another frame, or the panel manager. Component owner and native owner `HWND` usually coincide but are separate concepts, as owner and parent are for views.
- **Freeing a frame (`free()` on a `Frame`)**, in this order:
  1. Mark the frame and everything it owns `Destroying`; free notification (4.3).
  2. `beforeDestruction()`.
  3. **Free owned components in reverse order, which includes owned tool/popup frames, before this frame's window goes.** Windows destroys owned windows when their owner `HWND` is destroyed; freeing them first means each child frame takes its own window down through its own path, never underneath its object.
  4. If the native window is alive: `DestroyWindow`. It sends `WM_DESTROY` synchronously, which runs `destroy()`: root-owned components (controllers) first, then the view tree. If there is no live window (never created, or already destroyed), run `destroy()` directly as `~Frame` does today for a never-shown frame.
  5. Delete the frame.
  Freeing a frame from inside its own message handling (its close button, a key handler in one of its views) must use `release()`.
- **Window destroyed from outside** (Windows destroying an owned window because its owner went, or a `DestroyWindow` not called by `free()`): the frame's `WM_DESTROY` runs `destroy()` as today, and if the frame is an owned component that is not already being freed, it then `release()`s itself so the object does not outlive its window.
- **Close is not free.** `WM_CLOSE` keeps today's meaning per frame type: a main `Frame` asks (`onClosing`), then destroys; a `ToolFrame` hides and fires `onClosed`. Whether closing a tool frame should also free it is the owner's decision, made in its `onClosed` handler (with `release()`).
- **`~Frame` stays strict:** it still throws on a live window with an undestroyed root view; `free()` guarantees it never gets there. `~ToolFrame`'s `DestroyWindow` fallback stays for frames not created as owned components.
- **Settings:** a frame can use `Component` settings and `loadSettings` / `storeSettings` for window placement (curvy's `restoreWindow` / `saveWindow` could move onto this later; not required by this plan). Not built: newui has no
  component settings, and curvy's placement stays in its `SettingsController` (owner's decision, 2026-11-29).

## 5. Stages

Each stage is one change, with tests, keeping newui's existing unit tests (`unittests/`) and demos green. Bump `VERSION.state` per newui's convention. At the end of each stage, confirm curvy still builds and its tests pass (curvy builds newui from the submodule), then stop for the owner to commit newui and update curvy's submodule pointer before the next stage starts.

### Stage 1: safe connections (no ownership yet)

- `Delegate` shared state, `Connection` with weak state, `Connection::disconnect()`, `Connections` without `&delegate`, `ScopedConnection`, slot `active` flags honoured by `syncCall`, `syncCallFirst`, `postCall`.
- Tests (`unittests/test_delegate.cpp` or the existing delegate tests):
  - `Connections` destroyed after its delegate: no crash, no call.
  - Delegate destroyed after `Connections`: listener removed.
  - Listener removed by another listener during `syncCall`: not called afterwards in that pass.
  - `postCall` queued, then listener removed: not called. `postCall` queued, then delegate destroyed: task runs safely and calls nothing.
  - `Delegate` copy: copies have independent slot lists, as today.
  - Thread test: `add` / `remove` from two threads while a third `syncCall`s (existing lock-free guarantee kept).
  - Benchmark `syncCall` before/after; the `active` flag check must not add measurable cost on the hot paths (layout and paint delegates). If it does, keep a fast path when no slot was ever removed.

**Done 2026-11-27 (awaiting the owner's commit).** As listed above, in `include/newui/delegate.h` with tests in `unittests/test_delegate.cpp` and `test_runloop.cpp`. Notes:

- **Moved to stage 2:** `postCall` skipping a sender that is `Destroying` or freed. It needs the component lifetime token. A queued call already does nothing once the delegate itself is destroyed.
- A `Delegate` now declares its copy and move operations: a move takes the listeners and their `Connection`s and leaves a usable empty delegate; copy assignment deactivates the listeners it replaces.
- Benchmark (release, before to after): `syncCall` 17.5 to 17.3 ns with 1 listener, 19.2 to 19.6 with 4, 29.9 to 32.4 with 16; construct and destroy 43 to 50 ns; add and remove 183 to 236 ns, 296 to 492 ns with 8 other listeners. No fast path was added: the cost on calls is about 0.15 ns per listener.

### Stage 2: ownership on `Component`

- `owner()`, `components()`, `componentCount()`, `findComponent()`, `addComponent`, `removeComponent`, `setOwner`, `onComponentAdded` / `onComponentRemoved`, `createOwned`, `free()`, `release()`, `beforeDestruction()`, lifetime token, `ComponentRef<T>`, component-owned `connections()`.
- Non-view components only in this stage (models, controllers).
- Tests:
  - Owner frees owned components in reverse insertion order; each `beforeDestruction` sees its owner intact.
  - Recursive ownership; all marked `Destroying` before any is freed.
  - `ComponentRef` becomes null; `lifetime()` expires.
  - `release()` frees on the next run-loop turn; calling it twice is safe; `free()` after `release()` before the loop runs frees once.
  - `release()` a component, then free its owner before the loop runs: freed once, and the posted task touches nothing.
  - `beforeDestruction()` runs with C's connections already cleared and its lifetime expired: a delegate fired from inside it does not reach C.
  - The 4.1a contract: add, add again (no-op), move between owners, `removeComponent` hands ownership back without freeing, `setOwner(nullptr)`, `findComponent`, ordering after a move, add/remove during the owner's free asserts.
  - Debug assertions: `delete` of an owned component, owning yourself or an ancestor.

**Done 2026-11-27 (awaiting the owner's commit).** `component.h`, new `componentref.h` and `src/component.cpp`, tests in `unittests/test_component.cpp`; includes the `postCall` sender check moved from stage 1. Differences from section 4:

- `onComponentAdded()` / `onComponentRemoved()` are accessor functions, not public members, and all ownership data is allocated on first use, so a component that uses none of it grows by one pointer.
- The thread rule is "the thread that first used this component's ownership", not the thread that created the application's run loop; `release()` posts to the calling thread's run loop.
- `onComponentRemoved` and `notification(Removing)` also fire when an owned component is freed while its owner is not.
- **Not done:** the 4.7 assertion for `free()` inside the component's own delegate call (it needs call-depth tracking in `Delegate`). Use `release()` there.
- Views came with stage 3.
- Name clashes to settle before relying on these through a subclass: `TextController::owner()` (protected, returns the `Control`) and curvy's `GraphDocument::lifetime()` hide the new `Component` members. newui's own code calls them through the base class. (curvy's was removed on 2026-11-28 in favour of the inherited one.)

### Stage 3: views with owners

- `View::destroy()`: children with an owner are detached, not deleted. `SubView::destroy()` / `RootView::destroy()` follow the order in 4.2: mark destroying, free owned components, tear down the visual tree, `onDestroyed`, release window.
- `free()` on a view runs the view's own teardown (`destroy()`) as part of step 6.
- Tests:
  - A view owned by the root view but parented in a container: closing the frame frees it exactly once.
  - Reparent an owned view between two containers and between two frames (the curvy floating-panel case: `RootView` of a tool frame and back): never deleted by the move, freed once by its owner.
  - A view with no owner: behaviour identical to today (parent deletes it).
  - Freeing an owned view while it is displayed: it is removed from its parent and the root view's hover/focus/capture pointers are cleared (`notifySubViewRemoved`), as `removeChild` does today.
  - `release()` a displayed view: hidden at once, still attached until the loop runs, then detached and freed.
  - The `Frame` "root view not destroyed" check still fires when it should.

**Done 2026-11-27 (awaiting the owner's commit).** Tests for each item above, and more, in `unittests/test_viewownership.cpp`. Notes:

- `View::destroy()` is now a teardown in the 4.2 sense for every view, owned or not: it expires `lifetime()`, disconnects the view's `connections()`, calls `beforeDestruction()` once, frees what the view owns, then handles its children. A `ComponentRef` is null from that point.
- An owned child that outlives its parent is not marked `Destroying` and stays fully usable. `notifySubViewRemoved` no longer recovers focus to a view that is `Destroying`.
- Other places that deleted views now leave owned ones alone: `ViewController` (which also no longer deletes a view already destroyed elsewhere), the `.newui` reader's collection replacement (no test of its own), and `PopupTool`'s self-dismissal (now `free()`). A `Frame` whose root view fails to initialize destroys it before deleting it.
- A `Dialog` destroys its view tree in `~Frame`, after the subclass is gone: a component owned by a dialog's root view must not reach back into the dialog subclass while being freed.

### Stage 4: free notification and `Callback<R(Args...)>`

- `freeNotification`, `notification(other, Removing)`, `onFreeing`, `Callback<Sig>`.
- Tests: mutual notification in both orders; a `Callback` whose owner is freed reports unset and returns the fallback; setting a `Callback` again replaces the owner.

**2026-12-09:** `Callback` was removed (curvy `cleanup-plan.md` step 9): a value is asked through a query `Delegate` subscribed with
`connect`, and `callback.h` and its tests are deleted (replaced by `QueryDelegate.*` in `test_freenotification.cpp`).

**Done 2026-11-27 (awaiting the owner's commit).** `component.h` / `component.cpp` and new `include/newui/callback.h`, tests in `unittests/test_freenotification.cpp`. Notes:

- `a.freeNotification(b)` means `a` is told when `b` goes. There is no call to withdraw a registration (section 4.3 lists none); it ends when either goes.
- A component about to be freed in the same sweep, but not yet being torn down, is still told: it is whole and may hold a pointer. One already being torn down is not.
- An owner that also asked with `freeNotification` gets one `notification(Removing)`, at the free notification step rather than when the child leaves its list.
- `Callback` releases what its function captured only when set again, cleared or destroyed.
- Also fixed, from stage 3: `release()` on a view already `destroy()`ed never freed it.

### Stage 5: controllers and window close

- `RootView::destroy()` frees root-owned components first (already from stage 3) — add a test with a `FrameController` subclass that creates feature controllers with `rootView().createOwned<...>()` in `frameDidLoad()`, subscribes them to views' delegates through `connections()`, and closes the window: no listener runs after its controller is freed, no access to freed views.
- Decide the `onClosed` vs `WM_DESTROY` point (4.2) from that test.
- Optional `ViewController` child ownership (4.6), behind an explicit argument.
- Update the comments in `component.h` ("Not a Delphi TComponent ...") and `controllers.h` to describe the new model and the recommended pattern.

**Done 2026-11-27 (awaiting the owner's commit).** `controllers.h` / `controllers.cpp` and the class comment in `component.h`, tests in new `unittests/test_windowclose.cpp`. Notes:

- **Close point decided: `WM_DESTROY`**, as stage 3 left it; `Frame` does not free anything on `onClosed`. The test shows a root-owned controller's `beforeDestruction()` still has the frame window, the root view's window and the whole view tree, so nothing needs an earlier point. It also covers a `DestroyWindow` that bypasses `WM_CLOSE`, and a vetoed close frees nothing.
- Child ownership is `addChildController(child, ChildOwnership::Parent)`; the default `ChildOwnership::Caller` is today's behaviour. The child goes when the parent is **freed**; dismissing either frees nothing (4.6 said "dismissing a parent"). A parent that owns children must be ended with `free()` / `release()`, not `delete`.
- Also fixed, in `ViewController`: a parent destroyed before a caller-owned child left the child's `parentController()` dangling; `dismiss()` after the view or its container was destroyed elsewhere touched freed memory; a controller freed while waiting for an appear / disappear animation was still called back.

### Stage 6: frames as components

Prerequisite: stages 1 to 5. Design in 4.8.

- `Frame : Component`; `Application::createFrame<T>()` and its owned frame list; quit-on-main-frame moves to `Application` (base `Frame` `WM_DESTROY` stops calling `PostQuitMessage` directly; `Application` does it when the main frame's window is destroyed). Keep behaviour identical for an app that uses one stack `Frame` plus `setFrame` (the application still quits when that frame's window is destroyed).
- Root view as an owned component of its frame.
- `free()` for frames in the order of 4.8, `release()` for frames, "destroyed from outside" handling.
- Optional ownership of a `FrameController` by its frame.
- Check and fix where `frameHandle_` becomes null after the window is gone (section 3.3b), since `free()` depends on knowing whether the window is alive.
- Tests (`unittests/`, with real windows where the existing tests already create them):
  - Close the main frame (`WM_CLOSE`) with two owned tool frames and a popup open: every frame object is freed once, child frames before the main window, the app posts quit once.
  - Close a tool frame with its close button: it hides and fires `onClosed` (unchanged); its owner `release()`s it from the handler; it is freed on the next loop turn, its window destroyed, no access afterwards.
  - `free()` a tool frame from code while it is shown; `free()` it while hidden.
  - Owner `HWND` destroyed directly (`DestroyWindow` on the main window, bypassing `free()`): owned tool frames see `WM_DESTROY` from Windows, tear down their views and `release()` themselves; no leak, no use after free.
  - A frame that never got a native window: `free()` frees its root view without `DestroyWindow`.
  - Free a frame from inside one of its own view's event handlers via `release()`; `free()` there asserts.
  - A floating panel (owned by a controller, parented in a tool frame's root view) whose tool frame is freed: the panel is detached, not deleted, and can be re-parented into the main frame.
  - Backward compatibility: a stack `Frame` with `setFrame` and no owners behaves exactly as before (existing demos).

**Done 2026-11-27 (awaiting the owner's commit).** `frame.h/.cpp`, `application.h/.cpp`, `toolframe.cpp`, `popupframe.cpp`, `dialogs.h/.cpp`, `rootview.cpp`, `component.h/.cpp`, `controllers.h/.cpp`, tests in new `unittests/test_frameownership.cpp`. Notes and differences from 4.8:

- `Frame`'s own `name_` and `setName()` are gone; `Component`'s are used. `getName()` stays; the reflected `name` property now comes from `Component`.
- **Quit:** destroying a window quits when the frame is the main one **or no main frame is set** (so an app that never calls `setFrame` behaves as before). A frame that goes stops being the main frame.
- `Application::createFrame<T>()`, `frames()`, `freeFrames()`. `run()` frees the frames it owns once the loop ends. Any still owned at static destruction are left alone (leaked).
- **Dialog is the exception to release-on-destroyed-window:** closing a dialog destroys its window and callers still read its views, so an owned `Dialog` stays until freed.
- **`free()` inside a handler asserts** (debug only) while the frame is dispatching a message to its own window or its root view's. It does not see run-loop tasks or other frames' handlers that happen to hold a pointer to it.
- `frameHandle()` is null from `WM_NCDESTROY` on. `initialize()` does nothing on a live window and fails once the window has been destroyed.
- A frame takes the thread that creates its window as its ownership thread, whichever thread constructed it.
- A **stack** frame that itself owns more than its root view (`frame.createOwned<...>()`) breaks the component rule and asserts in debug when it goes; make such a frame with `createFrame` or `new` and `free()` it. Owning through `rootView()` is fine either way.
- `Component` gained two protected members: virtual `freeOwnedComponent()` (the frame destroys its window before its root view is freed) and `moveOwnershipToCurrentThread()`.
- **Decision (owner):** a `FrameController` belongs to its frame, which frees it. The caller attaches it explicitly, `frame->addComponent(new T(*frame));` (the constructor does not attach itself). This replaces what 4.6 and 4.8 say about a stack controller still being a supported pattern.

### Stage 7: adopt inside newui where it removes manual cleanup

- Search newui for places that null pointers in `onDestroyed` handlers or keep raw back-pointers to views (`RootView`'s hovered/captured/focused pointers already have `notifySubViewRemoved`; leave those unless simpler with `ComponentRef`).
- Convert only where it clearly simplifies; record what was converted. No behaviour change.

**Done 2026-11-27 (awaiting the owner's commit).** Tests in new `unittests/test_backpointers.cpp`.

Converted to `ComponentRef`:

| Where | Before | Gain |
|---|---|---|
| `Model::views_` | parallel connection list, `onDestroyed` handler, unsubscribing destructor | all three gone; a view deleted without `destroy()` no longer dangles |
| automation's exposed roots | `onDestroyed` handler (subscribed again on each re-expose) | handler gone |
| `FocusGuide::redirectTarget_` | raw pointer | dangled once the target was destroyed |
| `COMDropTarget::hoverView_` | raw pointer | dangled if the hovered view was destroyed mid-drag |
| `DropDownList` popup views | raw pointers | dangled once Windows destroyed the popup with its owner window; reopening crashed. The popup is now rebuilt |

Fixed without converting: `RootView::notifySubViewRemoved` did not clear `activeDragView_`, so a view removed between press and drag was still asked for drag data.

The one observable change: a `Model` and automation drop a view when its teardown **starts** (as `ComponentRef` defines), not when `onDestroyed` fires.

Left as they are:

- `ViewController`'s `view_`, `container_`, `parentController_`, `childControllers_`: a reference would not be simpler (the view needs a separate "loaded" state), `dismiss()` would stop calling its hooks once the container had gone, and a parent reads as gone while it is still freeing its children.
- `RootController::view_`: a component's lifetime expires before what it owns is freed, so a root-owned controller would read `view()` as null in its own `beforeDestruction()`. **The same applies to any `ComponentRef` an owned component holds to its owner.**
- `Control` / `MenuItem` `action_`: `Action` is not a `Component`. Making it one is a design change.
- `RootView`'s hover, capture, focus and tap pointers (covered by `notifySubViewRemoved`), parent / root / layout / style back-pointers (their holder dies with the target), and `Application::frame_` (a reference would read null while the main frame is still being freed, which decides quitting).

### Stage 8: docs and demos

- Short "Lifetime and ownership" section in newui's `README.md`: the rule (heap + owner, never `delete`), `free` vs `release`, `ComponentRef`, `Connections` / `ScopedConnection`, `Callback`, the close order, frames owned by the application and tool frames by their opener.
- Convert one demo (for example `demos/sketch`) to the pattern as the reference example.

**Done 2026-11-28 (awaiting the owner's commit).** "Lifetime and ownership" section in newui's `README.md`; `demos/sketch` converted. Notes:

- `demos/sketch`: the frame comes from `Application::createFrame` and owns `SketchWindowController`, now a `FrameController` that wires the views in `frameDidLoad()` and answers the close question in `frameShouldClose()`. The command-line file is opened by a run-loop task. The panel controllers are not components and stay `unique_ptr` members.
- **Correction to 4.2 / 4.8:** "the frame frees its controller while the window exists" holds only for `frame->free()`. When the user closes the window, a frame-owned controller is freed after the window and views are gone (`frameWillClose()` still has them). The `controllers.h` comment said otherwise; fixed, and pinned by a new test in `unittests/test_frameownership.cpp`.

### Between stages 7 and 8: enforce `FrameController` ownership (owner's decision)

**Done 2026-11-27 (awaiting the owner's commit).** Not opt-in, unlike the rest of section 6: a `FrameController` its frame does not own no longer loads.

- Checked in `FrameController::load()`, which `Frame::onCreated` calls: unless `owner()` is the frame it asserts in debug builds, leaves `frameDidLoad()` unrun and sets `loadError()` (which quits the application when the window was being created). A later `load()` after attaching it succeeds.
- The constructor does not attach the controller, and no new method was added: the caller writes `frame->addComponent(new T(*frame));`.
- curvy converted with it: `src/app/main.cpp` makes the frame with `Application::createFrame` and the frame owns `WorkspaceController` (read the script exit code from `onFreeing()`, as the frame is freed before `run()` returns); `tests/testsupport.h` uses a heap frame ended with `free()`.

## 6. Compatibility

- Opt-in throughout: no owner set means today's behaviour, so other projects using newui are not broken.
- `Delegate::remove(Connection)` and `Connections::add(delegate, fn)` keep their signatures.
- `Connection` grows from one integer to an integer plus a weak pointer; check for code that stores huge numbers of connections or relies on `sizeof`.
- `Delegate` copy semantics unchanged.
- C++ standard: newui and curvy build at C++17; keep it C++17 (`std::atomic_load` on `shared_ptr` is used today and is fine in C++17).

## 7. Risks

| Risk | Mitigation |
|---|---|
| Double delete when an owned view is also deleted by its parent or a `unique_ptr` | Stage 3 rule (owned children are detached, not deleted) and debug assertions in `~Component` |
| Freeing while the component is inside its own event | `release()`; debug assertion in `free()` on call depth |
| Delegate change slows hot paths | Stage 1 benchmark; fast path when nothing was ever removed |
| Order surprises at close (a controller needs the window in its teardown) | Stage 5 test decides `onClosed` vs `WM_DESTROY`; document the choice |
| Reparenting across frames (`RootView` per frame) mishandles `propagateRootView` / hover pointers | Stage 3 tests copy curvy's floating-panel moves |
| Reflection/serialization of views assumes parent ownership | Owner is runtime-only and not serialized (section 9); `ObjectReader` still builds parent-owned trees |
| Threading: ownership changed from a worker | UI-thread assertion |
| Windows destroys owned windows underneath their `Frame` objects | Free owned frames before the owner's `DestroyWindow` (4.8 step 3); "destroyed from outside" handling with `release()`; stage 6 tests |
| Moving quit out of `Frame::WM_DESTROY` changes when single-frame apps exit | Keep "main frame's window destroyed means quit" in `Application`; test with the existing demos |
| `frameHandle_` not reliably null after the window is gone | Fix and test in stage 6 before `free()` relies on it |

## 8. Instructions for Claude

- Work in the newui repository or curvy's `3rdparty/newui` submodule. **Never commit or push; the owner makes all commits,** including the submodule pointer in curvy. Leave each stage's edits uncommitted and say which files changed in which repository.
- Before the first stage: the submodule was on a detached HEAD (`e857ff6`) with uncommitted changes on 2026-11-27. Ask the owner to put it on a branch with those committed, so a stage's diff holds only that stage.
- One stage per change; full newui tests, then curvy build and tests, after each. Then stop.
- Do not convert curvy code in these changes; curvy adopts it in its own plan.
- Ask before changing any public signature beyond what section 4 lists, or before making ownership mandatory anywhere.
- Keep new headers small and documented in the style of the existing ones (long explanatory comments are the house style).

## 9. Later (not in this plan)

- `.newui` files naming an owner for a view (Delphi forms own everything on them). Possible once runtime ownership is proven.
- Designer support for owned non-visual components (Delphi's non-visual components on a form).

## 11. Revision (2026-11-29): one teardown order, no weak references

Owner's rule, which replaces the tolerant parts of sections 4.2 to 4.6:

> **An object may refer only to something that outlives it. Where the target can legitimately go first, the dying target tells the holder.** A reference or callback that outlives its target is a design bug, and newui must not hide it by turning null or doing nothing.

Pairs with stage 9 of `WorkspaceController-restructure-plan.md`, which gives the order between the two repositories. Everything below was read from the code on 2026-11-29; re-check before editing.

### 11.1 Rules

1. **Owners free last-added first**, so a dependency is created before what depends on it.
2. **Subscribing:** a subscriber that dies before its publisher uses `connect()` (removed as the subscriber goes). A subscriber that outlives its publisher uses plain `add()`; there is nothing to remove.
3. **Holding a pointer:** if the target outlives the holder, a raw pointer. If it can go first, `freeNotification()` / `notification(Removing)`, or the container's own removal call, clears it.
4. **Queued work** is cancelled by its owner as the owner goes. A queued task never checks whether its object still exists.

`freeNotification()` therefore **stays** (an earlier discussion suggested removing it as unused): it is how a dying target tells a holder.

### N1: one teardown order for a frame

**Problem.** Closing the window destroys the view tree first (`WM_DESTROY` → `Frame::destroy()` → root view freed) and frees the frame's other components later (`release()`). `frame->free()` does the reverse for them: components added after the root view (a `FrameController`) are freed first, while the window exists. An application has to be correct under both, which is what curvy's two close orders, `ComponentRef`s and hand-written destructor are for.

**Change.** `frame->free()` takes the same order as closing the window:

1. owned **frames** (tool, popup), last added first, while this frame's window still exists (unchanged);
2. the window and the root view: root-owned components, then the views;
3. the frame's other owned components, last added first;
4. the frame.

- `src/frame.cpp`, `Frame::freeOwnedComponent()`: when asked to free a component that is neither the root view nor a `Frame` while the root view still exists, free the root view first (through the same function, so a live window is destroyed), then the component. It must still leave the list before returning.
- A frame with no window, and a `Dialog` (whose `WM_DESTROY` keeps its tree), reach the same order through the same path: `DestroyWindow` if there is a window, then `free()` on the root view if it is still there.
- Check: an owned frame added **before** a non-frame component is freed after the root view has gone, when Windows has already destroyed its window. Owned frames must come out first whatever the order they were added in; test that case.
- Behaviour change: a `FrameController`'s `beforeDestruction()` no longer has the window or the views under `free()`. It never had them when the user closed the window. Work that needs the window belongs in `frameShouldClose()` / `frameWillClose()`.

**Tests** (`unittests/test_frameownership.cpp`):
- `FreeingAFrameTakesOwnedFramesThenTheWindowThenTheViews`: new order is tool and popup frames, root-owned, views, controller, frame; the controller's `windowAlive` check becomes "window and views gone".
- New: `free()` and `WM_CLOSE` give the same relative order for a root-owned component, a view and a frame-owned component.
- New: a tool frame added before the controller is freed while the main window exists.
- New: a never-shown frame, and a shown and closed `Dialog`, with a frame-owned component.
- Re-read `test_windowclose.cpp`, `test_viewownership.cpp`, `test_component.cpp` for assumptions about the old order.

**Docs:** `README.md` "Lifetime and ownership", the comment in `controllers.h`, section 4.8 here. Check `demos/sketch`'s controller for anything that used the window while being freed. Run `newui_tests` in release and debug, and run the demos and examples.

**Done 2026-11-29 (awaiting the owner's commit).** This replaces step 3 and 4 of "Freeing a frame" in section 4.8. `src/frame.cpp`, comments in `frame.h` and `controllers.h`, `README.md`, tests in `unittests/test_frameownership.cpp` (the new and changed ones failed before the fix). `newui_tests`: release 1904 pass; debug 1870 pass with the clipboard tests excluded (a full debug run stopped in a clipboard test, the known issue). `sketch_tests` 253 pass 4 skipped, `manyrows_tests` 128 pass 1 skipped, `sketch.exe` starts and closes with exit code 0; the other examples were not run.

### N2: cancellable queued work

**Needed because** `RunLoop` can cancel only `postDelayed()` timers. `post()` and `postIdle()` cannot be withdrawn, so queued code checks a token.

- Add a way for a component to queue work that is dropped when the component starts being freed, covering `post`, `postIdle` and `postDelayed`. Cancelling must be safe against a post from another thread. **New public API: agree the shape with the owner first.**
- Move to it: `Component::release()` (drop `Ownership::exists`), `ViewController::waitForAnimationThen`, the two posts in `controls.cpp` and the two in `popuptool.cpp`, `RootView`'s repaint task (`aliveFlag_`), and `Delegate::postCall` (a component sender cancels its own queued calls).
- `filewatcher.cpp` posts from its watcher thread: its owner cancels as it stops watching.
- Tests: freed with work queued, nothing runs; released and then freed by its owner before the loop runs; post from a second thread while the owner is freed.

### N3: holders are told

Replace each `ComponentRef` in newui by rule 3. For each, a test that destroys the target first.

| Holder | Target can go first? | Replacement |
|---|---|---|
| `Model::views_` | yes (a model outlives its views) | a view removes itself from its models as it is destroyed |
| `COMDropTarget::hoverView_` | yes (during a drag) | cleared from `notifySubViewRemoved` |
| `FocusGuide::redirectTarget_` | yes | `freeNotification` |
| automation's exposed roots | yes | `onFreeing` |
| `DropDownList::popupScroll_`, `popupListView_` | yes (Windows destroys the popup with its owner window) | `onFreeing` of the popup |
| `ViewController` `view_` / `viewLife_` | decide: either the container outlives the controller (raw) or the controller is told | `onFreeing` of the view |

### N4: remove the weak mechanisms

Only after curvy stage 9 has removed its last use, and `Grep` shows none in newui, demos or examples:

- `componentref.h`; `Component::lifetime()` and `Ownership::life`.
- The owner token in `Callback`. A `Callback` still has to be cleared when an owner that dies before the publisher goes: `set(owner, fn)` records the removal with the owner, as `connect()` does.
- The sender check in `postCall` (covered by N2).
- `std::atomic<Ownership*>` becomes a plain pointer (it exists for `lifetime()` on any thread).
- One state field: `teardownStarted_`, `Ownership::freeing` and `releasePending` become bits beside `Destroying`. While doing it, fix `initialize()` overwriting the state after `internal_init()` (a component released during its own initialization loses `Destroying`; found by reading, not reproduced: write the failing test first).
- `ownerTold` stays while an owner may also ask for `freeNotification`.

**Open question: `Connection`'s weak delegate state.** It lets `disconnect()` run after the publisher has gone. Under rule 2 that should never happen. Before removing it, make the debug build assert there and run both test suites and both applications; every hit is either fixed or shows a case that needs it. Report to the owner before deciding.

**Out of scope:** `onComponentAdded` / `onComponentRemoved` (unused outside tests; remove only if the owner asks).

### N2-N4 done together (2026-11-29, awaiting the owner's commit)

Owner's decision: `Component::Ownership` goes now, with `lifetime()`. "Each component has an owner, initially null, and an array of the
components it owns; deleting it deletes them."

- **`Component`**: the side record and its lazy atomic allocation are gone. `owner_`, `components_`, `connections_`, the watcher lists,
  the three delegates and `releaseLoop_` are plain members. No thread tracking (`moveOwnershipToCurrentThread` removed). `refuse()` is
  gone: each misuse is a visible `assert(condition && "why")` followed by the early return. Deleting an owned component is allowed: it
  leaves its owner and deletes what it owns, last added first.
- **`ComponentState` is a real bit mask** (`Destroying 1, Initializing 2, Initialized 4, Freeing 8, TornDown 16, OwnerTold 32`), with
  `hasComponentState()` and protected `setComponentState()`. `freeing`, `teardownStarted_` and `ownerTold` are bits. This fixes
  `initialize()` overwriting `Destroying` (test `InitializingAComponentThatIsDestroyingKeepsItDestroying`). `releasePending` is
  `releaseLoop_ != nullptr`. `free()` marks the tree only if nothing has marked it yet (`release()` or an owner going did), so it is
  marked once.
- **N2, shape chosen:** `RunLoop::post(owner, fn)`, `postIdle(owner, fn)`, `postDelayed(owner, ms, fn)` and `cancelPosts(owner)`; the
  owner-less overloads stay. `cancelPosts` takes the same mutex as `post`, so posts from other threads are safe; it runs on the loop's
  thread once the other threads have stopped posting. `drainTasks()` runs one task at a time under the lock, so a task that frees an
  object withdraws that object's later tasks in the same batch. An idle or timer task cancelled from inside itself is not run again.
  **`Component::release()` is removed (owner's decision, 2026-11-29):** its only production use was a frame freeing itself after its
  window's `WM_DESTROY`, which is now `Frame`'s private `freeAfterWindowGone()` (marks it Destroying, posts its `free()` under the
  frame; `~Frame` withdraws it). `aboutToBeReleased()` (View and Frame) is gone, `releasesWithWindow()` is `freesWithWindow()`. To
  close a window from one of its own handlers, post `WM_CLOSE` (as `Dialog` already did); to free a `ToolFrame` from its `onClosed`,
  destroy its window. The `release()` tests are removed or rewritten that way. `Delegate::postCall` posts under the sender (its
  `Component` part); a sender that goes first calls `cancelPosts(sender)`, and the `AsyncReturn` of a withdrawn call never completes.
  `ViewController::waitForAnimationThen` posts under the controller, cancelled in its destructor. Not moved yet: the posts in
  `controls.cpp` / `popuptool.cpp`, `RootView`'s `aliveFlag_`, `filewatcher.cpp` (none used `lifetime()`).
- **N3:** `Model::views_` (freeNotification), `COMDropTarget::hoverView_` (`onFreeing`, removed in its destructor),
  `FocusGuide::redirectTarget_` (freeNotification), automation's exposed roots (`onFreeing`), `DropDownList`'s popup views (`onFreeing`
  of the list view, through `connect`), `ViewController::view_` (`onFreeing` of the view; not rebuilt once gone).
- **N4:** `componentref.h` deleted. `Callback::set(owner, fn)` listens to the owner's `onFreeing()` and clears itself; a callback that
  goes first removes the listener. Copies register their own. `postCall`'s sender check is the cancellation above.
- Still open: `Connection`'s weak delegate state (the open question above; not touched).
- Tests: unit tests use `unittests/watched.h` (a pointer cleared from `onFreeing`) where they used `ComponentRef`. New: state bits,
  deleting an owned component, deleting a component deletes what it owns, `cancelPosts` for all three kinds, an idle task cancelling
  itself, `postCall` withdrawn. Removed: the `lifetime()` tests and the other-thread misuse test.

### Next: every component owned (2026-11-29, owner's order)

"All of them need to be fixed": every component held in a `unique_ptr` / `shared_ptr`, by value, on the stack or
deleted by hand moves into the ownership tree. The list and its progress are in `component-ownership-audit.md`.

Controls' controllers (done 2026-11-29): `TextField`, `TextControl`, `ListView`, `TreeView`, `TableView` and
`DropDownList` hold a plain pointer and own the controller they make. `setController(T*)` adopts a controller nobody
owns and frees the replaced one if the control owned it; an owned controller is only used (that is how one controller
backs several views). `sharedController()` is gone. The views' destructors disconnect `onDataChanged` through their
`Connection` (weak), never through the controller, because an owned controller is freed at the start of the view's
teardown. `DropDownList` owns its `PopupFrame` (it frees itself with its window; `notification()` clears the pointer).
`TextController::owner()` / `owner_` (its `Control&`) became `control()` / `control_`, as they hid `Component::owner()`.

Controllers' models (done 2026-11-29, not yet committed): `Controller::setModel(Model*)` and the narrowed `setModel`s of
the list/tree/table/text controllers and their views follow the `setController` rule: a model nobody owns becomes the
controller's (`addComponent`), one owned elsewhere is only used (one model can back several controllers), the replaced
one is freed if the controller owned it. `model_` is a plain pointer, cleared in `notification(Removing)` and in
`freeOwnedComponent` (a subclass destructor still reads `model()` after a `free()`). `TextController`, `TextControl` and
`TextFoldingController` keep their model subscriptions as `Connection`s and drop them on a swap, so a shared model never
calls a controller that left it. Reflection treats a `T&` getter with a `T*` setter like one with a `unique_ptr` setter.
Callers write `setModel(new X)`; tests that keep a `unique_ptr` until the hand-off use `release()`.

### One way to be told that a component goes (2026-11-29, owner's decision)

The owner found `watchers_` / `watching_` / `freeingEvent_` / `added_` / `removed_` needlessly complicated. Now:

- `freeNotification()`, the two watcher lists and the `OwnerTold` state bit are removed. A component that holds a
  pointer to one it does not own subscribes with `connect(other.onFreeing(), fn)`; the subscription ends when either
  goes (the holder's `connections()` at the start of its teardown, the weak `Connection` if the other goes first).
  Moved: `Model::views_` (a `Connection` per view, so `removeView()` drops it), `FocusGuide::redirectTarget_`,
  curvy's `PanelDock::panels_` and `WorkspaceController`'s root view (`forgetRootOwned()`); their `notification()`
  overrides are gone. This supersedes section 11.1's "`freeNotification()` stays".
- `onFreeing()` is a plain `Delegate` member, fired as teardown starts while the component is whole; listeners run in
  the order they subscribed.
- `onComponentAdded()` / `onComponentRemoved()` are removed (no users); an owner hears through `notification()`
  (`Inserted`, and `Removing` as a component leaves its list, after what that one owns is gone: compare addresses only).
- `Component` holds `owner_`, `components_`, `connections_` and `onFreeing_`. `ComponentState`: Destroying 1,
  Initializing 2, Initialized 4, Freeing 8, TornDown 16.
- Tests: `test_freenotification.cpp` is rewritten against `onFreeing` (ordering, either side first, a handler freeing a
  watcher or itself, an owner being freed not told); `test_component.cpp` checks the owner's `notification()` instead of
  the removed delegates. Release: newui_tests 1880 (no clipboard), sketch 253 / 4 skipped, manyrows 128 / 1 skipped,
  curvyTests 1342 / 1 skipped.

### `Model::views_` is a plain list (2026-11-29, owner's decision)

The `Connection` per registered view (`RegisteredView`) was a weak guard: it dropped a view freed while still
registered. Now `views_` is a `std::vector<View*>` and whoever calls `addView()` calls `removeView()` before the view
goes; a model freed first needs nothing. The registrations that relied on the guard now unregister:
`TextController::beforeDestruction()` (its destructor ran after free() had freed the model it owns and read it),
sketch's `CanvasView::beforeDestruction()`, curvy's `WorkspaceController::forgetRootOwned()` (canvas from the
document and the workspace model, graph view from the document) and the timeline test's repaint counter. The three
tests of the guard are gone; new ones: a model keeps a view until it is removed, a freed text field leaves its own
model before the model goes, the workspace's views leave both models before they go.

### Tests own their components (2026-11-29, owner's decision)

A test's components are owned like everyone else's: a RAII `TestOwner` (`testowner.h` in newui `unittests/`, the
manyrows and sketch `tests/` and curvy `tests/`, one copy per tree) holds a heap `newui::Component` and frees it in its
destructor, so an `ASSERT` that returns early frees too. `make<T>(args)` is `createOwned<T>`; tests keep references
(`auto& doc = *owner.make<SketchDocument>();`) so their bodies did not change. One owner per test; a scope or loop that
needs its component gone before the test goes on gets its own; fixtures hold `TestOwner owner_` as their first member
and references to what it makes. Helpers that returned a component by value take the owner and return a reference.
The demos' copies carry `@reflect ignore=true`, as their reflectgen scans `tests/`. Left as they are: the tests of the
unowned and plain-delete paths, stack `Dialog`s, and `shared_ptr` shared data (`test_menus` followed with the menu
change below). Same counts as before: newui_tests 1880 release / 1883 debug (no clipboard), manyrows 131 / 1 skipped,
sketch 253 / 4 skipped, curvyTests 1351 / 1 skipped (release and debug).

### Menu items own their submenus (2026-11-29, owner's decision)

`MenuItem` kept its children in a raw vector it deleted by hand and took them as `unique_ptr`s. Now the tree is the
ownership tree:

- `addChild(MenuItem*)` makes the item the child's owner (moving it from a previous parent or owner) and returns it,
  null when refused (the item itself or one of its parents, or either being destroyed). `removeChild()` takes the child
  out and gives it up, so the caller owns it again. `children_` is the ordered list only; `notification(Removing)`
  drops a child freed while attached (address only). `deleteChildren()` frees them. `~MenuItem` is gone: the
  `Component` teardown frees the children.
- Removed: `addChild(unique_ptr<MenuItem>)`; `Separator()` returns a new unowned item for `addChild()`.
- `MenuBar` owns its root item (`createOwned` in the constructor, `root()` still returns a reference);
  `setMenuItems(const vector<MenuItem*>&)` frees the old top-level items and adopts the new ones; `rebuildButtons()`
  frees its buttons instead of `destroy()` + `delete`.
- A popup menu is owned by whoever opens it, for as long as the blocking `ContextMenu::show()` runs, then freed:
  curvy's `PanelsMenu::popup(Frame&, ...)` (was an `HWND`; owned by the frame) and `SwatchStrip::showMenu()`, sketch's
  `StylePanel::showEffectMenu()`, the jitnodes editor's viewport menu (its frame). None of their lines frees the
  opener. Sketch's Open Recent rebuild runs inside a clicked item's handler, so the items it replaces are owned by the
  `SketchWindowController` and freed by the next rebuild.
- reflectgen took a collection's `add=` only when it returned `void`, and silently registered none for
  `addChild` once it returned the item (a saved menu bar lost its submenus on load). It now accepts any return type;
  `propertyCollection()` drops the result. No other registration changed.
- Tests: `test_menus.cpp` uses `TestOwner`; new: the child's owner after `addChild`, an item owned elsewhere moves,
  `removeChild` gives up ownership, a freed child leaves its parent, freeing an item frees its subtree,
  `deleteChildren` frees, `addChild` refuses the item and its parents, the bar owns its root, `setMenuItems` frees the
  old items; the bundle round trip checks the loaded items' owners.

### No hand deletes of components (2026-11-29, audit leftovers)

A component that is not a child view goes through `free()`, never `delete`:

- newui: `Application::frameOwner_` is a raw `Component*` (`free()`d when an empty one is replaced and at static
  destruction; one that still holds frames is left alone then, as before). `ViewController`'s destructor `free()`s an
  unowned view; `TabControl::pageRemoved` `free()`s the tab button; the reflection reader `free()`s a replaced
  collection element that is a Component (other element types are still deleted).
- curvy: the load-failure paths `free()` the wrongly typed loaded view; the mockup sample rows, option rows and form
  rows are `free()`d (it takes them out of their parent); `PanelDock::addPanel` `free()`s a refused panel whether or
  not it has an owner; `RingsController` owns its `RadialMenu` from the constructor, and `attachMenu()` only makes it
  a child of the canvas.
- Not changed: `ViewBuilder` (it hands its view on; comment corrected), the reader's `unique_ptr` setters (the
  types they take are not Components), `View::destroy()` deleting unowned child views.
- Tests: newui `TheApplicationOwnsFramesMadeAfterAllItsFramesWereFreed`,
  `AViewControllerFreesAViewNothingOwnsSoItsTeardownRuns`, `ARemovedPagesButtonIsFreedWithItsOwnedComponentsFirst`,
  the bundle type-swap test checks the replaced child is freed; curvy `theControllerOwnsTheMenuTheCanvasShows`.

### Modal dialogs on the stack (2026-11-29, owner's decision)

A modal `Dialog` may be a stack value in the function that shows it. It works without any library change:

- A frame frees itself after its window is destroyed only when it has an owner (`Frame`'s WM_DESTROY handling), so a
  stack dialog with no owner stays put once `showModal()` returns, and its views stay readable.
- When it leaves scope, `~Frame` sees the window gone and frees the root view with everything on it.
- Stack destruction is not `free()`: the destructors run first and the `Component` teardown last, so the dialog's own
  `beforeDestruction()` never runs, and `onFreeing` and its owned components go after a subclass's members are gone.

The rule: never `free()` a stack dialog or give it an owner; keep its state in a plain session object declared after
it, not in components the dialog owns. A dialog that owns controllers, or stays open without blocking, is a heap object
with an owner (as the popup menus are). curvy's four dialog functions and sketch's two (plus their two `check()`s)
already follow it: a plain `Dialog` and a plain `Session` class. Test: newui
`Dialog.AStackDialogKeepsItselfAfterClosingAndFreesItsViewsAtTheEndOfItsScope`. The rule is also in `dialogs.h`.

### Style sheets have one owner (2026-11-29, owner's decision)

`TextStyleSheet` and `TextStyle` are Components; the sheet was held by `shared_ptr` and deleted its styles by hand.

- `TextStyleSheet` owns its styles: `addStyle(TextStyle*)` makes the sheet the owner (moving it from another) and
  returns it, null when refused; `removeStyle` takes it out and gives it up; `notification(Removing)` drops a style
  freed while in the sheet. The destructor is gone (the `Component` teardown frees the styles).
- `TextControl::setStyleSheet(TextStyleSheet*)`, the same shape as `Controller::setModel`: an unowned sheet is
  adopted, one owned elsewhere is only used (its owner keeps it while the control uses it), a replaced sheet the
  control owns is freed; a sheet taken from the control (`notification(Removing)`) or freed with it
  (`freeOwnedComponent`) is forgotten. `styleSheet()` returns `const TextStyleSheet*`.
- curvy: `CodeLanguage::styleSheet()` and `pythonStyleSheet()` return a new unowned sheet; `CodeEditorView` and the
  Settings preview hand it to their control, which adopts it and frees the previous one on the next settings change.
- sketch `main.cpp`: the `SketchDocument` is owned by the frame, made before the window controller.
- Tests: newui `TextStyles.ASheetOwnsItsStyles`, `RemovingAStyleGivesItUp`, `AFreedStyleLeavesItsSheet`,
  `FreeingASheetFreesItsStyles`, `ATextControlAdoptsAnUnownedSheetAndFreesItWhenReplaced`,
  `ATextControlOnlyUsesASheetOwnedElsewhere`, `ATextControlForgetsItsSheetWhenItIsTakenAway`, and the save/load test
  checks the loaded styles' owner; curvy `theEditorOwnsItsStyleSheetAndFreesTheOldOneWhenTheSettingsChange`.

### Known design debt: sketch's definition artwork (2026-11-29)

`SymbolDef::content` stays a `shared_ptr<SketchDocument>`; see "Known design debt" in
`component-ownership-audit.md` for why (definitions copied on rename, import and brush presets share their artwork)
and the proper fix (artwork as plain, non-Component data). sketch's three scratch documents stay on the stack (a demo).

### A delegate tells its handles (2026-11-29, owner's decision)

This closes the open question on `Connection`'s weak delegate state. A `Connection` held a `weak_ptr` to its delegate's
listener list so that `disconnect()` could run after the delegate was gone. Now the dying target tells the holder:

- The listener list (`detail::DelegateStateBase`) keeps a list of the handles made from it, under a mutex; its
  destructor clears each one (`connected()` false, no pointer kept), so `disconnect()` afterwards does nothing.
- `Connection` is move-only (one handle per listener); a move re-registers the handle, so handles moved by a growing
  vector stay known. Destroying a handle still leaves the listener in place (`ScopedConnection` and `Connections`
  remove theirs). `Delegate::remove` takes `const Connection&`.
- A moved delegate keeps its handles (they follow its listener list); a delegate assigned over clears the old ones.
- A queued `postCall` no longer holds the listener list weakly (see "Queued calls belong to their sender").
- Rule: a handle and its delegate are used from one thread at a time.
- Changed callers: `automation.cpp` (moves the handle into its list), `test_delegate.cpp` (a test copied a handle).
- Tests: `Connection.ADelegateThatGoesClearsEveryHandleMadeFromIt`, `AMovedHandleIsStillClearedByItsDelegate`,
  `HandlesMovedByAGrowingVectorStayRegistered`, `AHandleDestroyedBeforeItsDelegateLeavesTheListenerInPlace`,
  `AMovedDelegateKeepsItsHandlesAndAReplacedOneClearsThem`; `DisconnectAfterTheDelegateIsGoneDoesNothing` now expects
  the handle to be cleared.

### Queued calls belong to their sender (2026-11-29, owner's order)

`postCall` kept a `weak_ptr` to the delegate's listener list so a call queued on a delegate that was then destroyed
did nothing. That only covered a delegate outliving nothing that withdraws its calls, so it went:

- The call is queued under its sender (as before). The sender and the delegate must outlive it: the sender withdraws
  it with `RunLoop::cancelPosts(sender)` before either goes. A sender that holds its delegate (the usual shape) does
  that once and it covers both.
- Kept: the call stops at a component sender that is `Destroying` (live state, not a guard), and a removed listener is
  skipped (its `active` flag).
- No caller in newui or curvy relied on the guard (`postCall` is used by `examples/delegates1.cpp` and tests only).
- Test: `RunLoopPostCall.ACallQueuedOnADelegateThatIsThenDestroyedCallsNothing` replaced by
  `ASenderThatHoldsItsDelegateWithdrawsTheCallsQueuedOnItBeforeItGoes`.
- Checked at the same time (curvy): no worker-thread callback can reach a controller after its `cancelPosts`. The jitnodes
  `AssetLibrary` (no mutex) is changed and notifies on the main thread only (scripts reach it through `callOnMain`), and
  the documents controller, which owns the load worker, is made after the assets controller, so it is freed first and
  joins the worker before the assets controller removes its library listener. A wrong comment in `assetscontroller.cpp`
  that said the library changes on a load's thread was corrected.

### 11.2 Checklist

- [x] N1: one teardown order (curvy stage 9a, 2026-11-29)
- [x] N2: cancellable queued work (2026-11-29)
- [x] N3: holders are told (2026-11-29)
- [x] N4: weak mechanisms removed (2026-11-29; `Connection`'s weak state too, see "A delegate tells its handles")

## 10. References

- `include/newui/component.h`, `view.h`, `subview.h`, `rootview.h`, `controllers.h`, `delegate.h`, `frame.h`, `toolframe.h`, `popupframe.h`, `application.h`; `src/view.cpp` (`View::destroy`), `src/subview.cpp`, `src/rootview.cpp` (`RootView::destroy`, `removeChild`), `src/frame.cpp` (`WM_CLOSE`, `WM_DESTROY`, `Frame::destroy`, `~Frame`), `src/toolframe.cpp`, `src/popupframe.cpp`, `src/application.cpp`.
- curvy: `src/floatingpanels.cpp` (reparenting; `std::unique_ptr<PanelFrame>` per floating panel), `src/app/main.cpp` (stack `Frame`), `src/ui/workspace/workspacecontroller.cpp` (destructor that this replaces), `WorkspaceController-restructure-plan.md`.
- Delphi VCL: `TApplication` owning forms, `TComponent.Owner`, `InsertComponent`/`RemoveComponent` (here `addComponent`/`removeComponent`), `FindComponent`, `Components[]`/`ComponentCount`, `FreeNotification`/`Notification(opRemove)`, `Release`, `csDestroying`.
