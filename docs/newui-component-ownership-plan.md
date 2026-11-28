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
- Who owns frames today: curvy's main frame is a stack object in `main`; tool frames are `std::unique_ptr` members (`WorkspaceController::pointFrame_`, `FloatingPanels` entries `std::unique_ptr<PanelFrame>`).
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
- **Settings:** a frame can use `Component` settings and `loadSettings` / `storeSettings` for window placement (curvy's `restoreWindow` / `saveWindow` could move onto this later; not required by this plan).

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

### Stage 4: free notification and `Callback<R(Args...)>`

- `freeNotification`, `notification(other, Removing)`, `onFreeing`, `Callback<Sig>`.
- Tests: mutual notification in both orders; a `Callback` whose owner is freed reports unset and returns the fallback; setting a `Callback` again replaces the owner.

### Stage 5: controllers and window close

- `RootView::destroy()` frees root-owned components first (already from stage 3) — add a test with a `FrameController` subclass that creates feature controllers with `rootView().createOwned<...>()` in `frameDidLoad()`, subscribes them to views' delegates through `connections()`, and closes the window: no listener runs after its controller is freed, no access to freed views.
- Decide the `onClosed` vs `WM_DESTROY` point (4.2) from that test.
- Optional `ViewController` child ownership (4.6), behind an explicit argument.
- Update the comments in `component.h` ("Not a Delphi TComponent ...") and `controllers.h` to describe the new model and the recommended pattern.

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

### Stage 7: adopt inside newui where it removes manual cleanup

- Search newui for places that null pointers in `onDestroyed` handlers or keep raw back-pointers to views (`RootView`'s hovered/captured/focused pointers already have `notifySubViewRemoved`; leave those unless simpler with `ComponentRef`).
- Convert only where it clearly simplifies; record what was converted. No behaviour change.

### Stage 8: docs and demos

- Short "Lifetime and ownership" section in newui's `README.md`: the rule (heap + owner, never `delete`), `free` vs `release`, `ComponentRef`, `Connections` / `ScopedConnection`, `Callback`, the close order, frames owned by the application and tool frames by their opener.
- Convert one demo (for example `demos/sketch`) to the pattern as the reference example.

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

## 10. References

- `include/newui/component.h`, `view.h`, `subview.h`, `rootview.h`, `controllers.h`, `delegate.h`, `frame.h`, `toolframe.h`, `popupframe.h`, `application.h`; `src/view.cpp` (`View::destroy`), `src/subview.cpp`, `src/rootview.cpp` (`RootView::destroy`, `removeChild`), `src/frame.cpp` (`WM_CLOSE`, `WM_DESTROY`, `Frame::destroy`, `~Frame`), `src/toolframe.cpp`, `src/popupframe.cpp`, `src/application.cpp`.
- curvy: `src/floatingpanels.cpp` (reparenting; `std::unique_ptr<PanelFrame>` per floating panel), `src/main.cpp` (stack `Frame`), `src/workspacecontroller.cpp` (destructor that this replaces), `WorkspaceController-restructure-plan.md`.
- Delphi VCL: `TApplication` owning forms, `TComponent.Owner`, `InsertComponent`/`RemoveComponent` (here `addComponent`/`removeComponent`), `FindComponent`, `Components[]`/`ComponentCount`, `FreeNotification`/`Notification(opRemove)`, `Release`, `csDestroying`.
