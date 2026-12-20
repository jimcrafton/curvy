# Transform offset and animation layers: plan

Planned 2026-12-14 with the owner, after research (sources at the end). **Refreshed 2026-12-20** against curvy `v2` at `2bdd3dd`
(after the object transform plan, DG-35 to DG-39, and DG-41's relative paths): section 0 says what changed; the rest is updated in
place. All decisions in section 5 stand. Two features that work together:

1. **Transform offset** (AN-16): a static matrix on every transform node that sits between the parent and the visible values, so the
   values can read zero ("zero out", "freeze") while the item stays where it is. Group and ungroup (ED-04) put the change of space there.
2. **Animation layers** (AN-17 to AN-19): a stack of named layers whose animation combines on top of a parameter's own animation, for any
   keyable parameter, not only transforms.

They are separate on purpose: the offset is a property of a transform node (composed as a matrix, never animated); layers are a property of
every keyable parameter (combined per number). One never takes the other's name.

**Naming:** curvy already has *layers* (the drawing's layers in the Outline panel). These are **animation layers** in the UI ("Anim
layers") and `AnimLayer` in code, everywhere, so the two never mix.

## 0. What changed since 2026-12-14 (read first)

- **Built:** AN-16 (transform offset) and ED-04 (group and ungroup, including the inverse case: moving an item into a transformed group
  writes the inverse of the new parent's space; a group scaled to nothing refuses).
- **Object transforms are built into subnets** (DG-35 to DG-37, `docs/object-transform-plan.md`): every layer, group and shape object is a
  subnet whose own parameters are the object transform (`tx ty rot sx sy skew px py`) plus the AN-16 offset. The `transform` node is now the
  *local* transform inside a shape. Animation layers apply to **every keyable float**, so they cover both kinds without special code; the
  combine tags must be on both (section 3).
- **Object / Local mode** (DG-38, DG-39, DG-45): the Select tool's handles, the Transform panel and the scrub chip write either the object
  transform or the last local `transform` node, through one resolver. Keying into an animation layer happens below that choice: whatever
  parameter the mode picks, the write goes through the layer keying path.
- **Animate workspace** (DG-39): defaults the Select tool to Object mode and shows the timeline: the natural home for the layer controls.
- **References** (AN-20) are partly built by DG-41: `ch("../circle2/radius")`, relative, Houdini style, rewritten on rename, followed by
  copy / paste / duplicate, refused by moves that would split them. Still missing: absolute paths and the page-position functions. DG-41
  follows names by rewriting them rather than resolving by uid; that works and stays (the uid idea in section 4 is dropped).
- **Names:** a shape's geometry node is `<name>_geo`; a local transform created by a drag is still `localXform<n>` (AN-22 renames it).
  The examples in section 4 use `localXform`: read them as "the shape's local transform node".
- **Files:** version 4, no compatibility work (owner, 2026-12-15). The tidy writer (DG-43) leaves out empty fields, so a parameter with no
  layered animation writes nothing new.
- **Undo memory:** DG-47 (a merge's inputs copied whole per step) is deferred; layer edits must not make it worse (one table, not per node).
- **Splats** (DG-48) ignore a group's opacity and an object's scale: an animated group of splats will show it. Not part of this plan; note
  it when AN-19's GUI tests animate a group.

## 1. What other programs do (summary of the research)

**Transform offsets ("zero out" kept as an offset):** Houdini's pre-transform (Clean Transform moves the transform into it and resets the
parameters; Extract moves it back; Reset drops it; Clean Translates / Rotates / Scales per group); Cinema 4D's Freeze Transformation (frozen
coordinates act as an offset, Freeze P / R / S, Unfreeze All; Maxon: mainly for animation, so curves start at zero); Maya's
offsetParentMatrix (between the parent and the local values; riggers zero the channel box with it); 3ds Max's Freeze Transform (list
controllers, a frozen layer and a zero layer, Transform To Zero). Blender's parent inverse is the warning: a hidden matrix that confuses
people, now shown read-only. All put the offset on the parent side: what you see = parent x offset x values. None animates it.

**Animation layers:**
- Maya: a stack of layers, each **Additive** (adds to what is below) or **Override** (replaces it on shared attributes); a **weight** per
  layer (0..1, animatable; Override has Passthrough, so weight blends); mute, solo, lock; **merge** layers (bake down). Rotation accumulates
  per channel by default (order does not matter) or by quaternion; **scale** accumulates by multiplying (weight as the exponent) or adding.
  Booleans and enums are always Override, even on an additive layer. A keyed attribute is keyed on one layer: the last active one.
- MotionBuilder: the same modes; no additive scale (multiply only).
- Blender NLA: strips blend by **Replace**, **Add**, **Subtract**, **Multiply** or **Combine** (picks add, multiply or quaternion maths by
  the channel's kind); `result = mix(previous, previous op value, influence)`. Blender 4.4's layered (slotted) Actions are the new
  model: layers in an Action, reorderable, with animatable influence, baked together; keys go to the active layer.
- 3ds Max: List controllers (weights per entry, any float track) and the Layer controller (a global weight per layer, animatable).
- Spine (2D): additive tracks (`MixBlend.add`); its known trap is values creeping up when nothing below sets them, so a base must always
  be there. Rive (2D): additive blend states mix timelines by number inputs; people found "additive" misnamed for x/y.
- Unreal: additive animation relative to a base pose (reference pose, a whole animation, or one frame), in local or mesh space. Unity
  Timeline: override tracks only.

What they agree on: a stack evaluated bottom to top over a base; additive and override modes; a weight per layer that can animate; mute
and solo; keys go to one active layer; a way to bake the stack down; discrete values never add.

## 2. Transform offset (AN-16)

Decided by the owner: a **full 2D matrix**; **zero per group** (move, rotate, scale) as well as all.

- **Where:** on the jitnodes `transform` node and, since DG-35, on every subnet with an object transform (layers, groups, shape objects;
  later a bone): six numbers
  (a, b, c, d, e, f), identity by default. Applied after the values: points are transformed by the values (pivot, scale, skew, rotate,
  move), then by the offset, then by the parent. A file without them loads as identity.
- **Static:** the offset is never keyed, never driven by an expression, never in the timeline, never on an animation layer. It is
  part of the node's state for undo, copy and paste, and files.
- **Never hidden:** when the offset is not identity, the Transform panel shows it, decomposed read-only ("Offset: moved 12, 40, rotated
  30 degrees, scaled 120%"), with **Zero** (all, or move / rotate / scale), **Extract** (the offset back into the values) and **Reset**
  (drop it; the item moves). The Node panel shows it read-only too.
- **Zero, Extract on animated values:** the visible values may be keyed or on animation layers. The command works out new values and
  checks them by sampling every frame of the frame range, every key time and between keys: it is done only when every frame looks the
  same; otherwise it is refused, says why, and the message log keeps it. Zeroing a keyed move, for instance, takes the same amount off
  every key and is exact.
- **Rest pose:** the offset is also the rest (bind) pose a bone needs (`docs/animation-plan.md`, cut-out rigs).
- **Python:** `doc.transform_offset(item)` (the matrix and its decomposition), `doc.zero_transform(items, what='all'|'move'|'rotate'|'scale')`,
  `doc.extract_offset(items)`, `doc.reset_offset(items)`.

### Group and ungroup on top of it (ED-04)

What you see of an item in a group is G x L: the group's transform, then the item's. Taking it out (ungroup), or putting it in from another
layer or group (group), must keep G x L:
1. Plain (identity, no keys, no expressions): nothing to do.
2. Static: G goes into the item's offset (offset' = G x offset). Exact whatever the item's own animation, expressions included; nothing
   is rewritten.
3. Animated (keys or an expression on G): the item's values are rewritten. First try: keys at the union of the key times, with their
   easing, worked out from G(t) x L(t), checked at every frame; if that fails, a key on every frame, checked again; if that fails too,
   refuse, say why and log it. Nothing changes on a refusal.
4. Expressions that a move across the group's edge would break (an expression inside that reads `parent.`, or one outside that reads a
   moved node, or the reverse) are refused with the reason and logged.

## 3. Animation layers (AN-17 to AN-19)

### Model

- **Where:** in jitnodes, so it is generic and saved with the graph: the root network keeps the **layer table** (ordered, bottom first):
  each layer has a stable id, a name, a mode (additive or override), a weight (a number that can be keyed), mute, solo and lock. One layer
  is active (where keys go); it is the editor's choice, saved with the document.
- **The base:** every parameter keeps what it has today (a value, keys or an expression). That is the bottom of the stack and always
  there, so additive layers never creep (Spine's trap).
- **Per parameter, per layer:** a parameter may have animation on any layer (keys or an expression). A layer without animation for a
  parameter does nothing to it.
- **Evaluation**, bottom to top, for the layers that are not muted (only soloed ones when any is soloed):
  - additive: `v = v + w * layer(t)`; scale-like parameters multiply: `v = v * layer(t)^w`
  - override: `v = mix(v, layer(t), w)`
  - discrete parameters (choices, switches; and booleans when typed keys arrive) are always override, with the weight read as on/off
  - how a parameter combines comes from its tags (`combine:add`, `combine:multiply`, `combine:override`); without one: add for numbers,
    override for choices. `sx`, `sy` and opacity-like parameters are tagged `combine:multiply`, on the `transform` node **and** on the
    subnet's built-in object transform (DG-35 shares one parameter list: tag it once there). Colours add per channel unless tagged.
- **Layer modes** (decided 2026-12-14: this list; Screen and Overlay only for colour channels and 0..1 parameters). Every mode is `result = mix(below, below op layer, w)`
  (Blender's NLA formula), so a mode is one operation and its inverse (for keying):

  | Mode | Result at full weight | Weight | Use |
  |---|---|---|---|
  | Auto | by the parameter's kind: Add, Multiply for scale-like, Replace for discrete | as that mode | the default |
  | Replace (override) | `layer` | linear mix | take over |
  | Add | `below + layer` | linear | offsets, wiggles |
  | Subtract | `below - layer` | linear | take an amount away |
  | Multiply | `below * layer` | power: `below * layer^w` | scale, opacity, amplify |
  | Divide | `below / layer` | power: `below / layer^w` | the inverse of Multiply; a layer value of 0 holds `below` |
  | Min | `min(below, layer)` | linear mix | a ceiling ("never above") |
  | Max | `max(below, layer)` | linear mix | a floor ("never below") |
  | Screen, Overlay | as the colour modes, on 0..1 values | linear mix | only offered for colour channels and 0..1 parameters |

  The mode is the layer's; a discrete parameter (choice, switch) is always Replace on any layer. Keying through a mode uses its inverse
  (Add: `layer = wanted - below`; Multiply: `layer = wanted / below`, ...); a value the mode cannot give (Multiply when `below` is 0,
  Min above `below`) is refused with a hint saying why.
- **2D transforms are easy:** rotation is one angle, so per-channel addition is exact and the order of layers does not matter (Maya's
  quaternion question does not arise).
- **Keying:** a key goes to the active layer. On an additive layer the key stores what makes the result equal the value set:
  `layer = (wanted - below) / w` (or the ratio for multiply); on override the value itself. **Refused with a hint** (nothing written)
  when the inverse does not exist: the active layer's weight is 0 at that time (its keyed weight may pass through 0), the layer is muted,
  or the mode cannot reach the value (Multiply with `below` 0, Min above `below`). Auto-key, scrubs and the Transform panel all
  go through this. A locked layer takes no keys. The base is a layer in the list ("Base"), always at the bottom, never removed.
  **Where a plain edit goes** (owner, 2026-12-20, option B), with a layer other than Base active:
  - a write to a parameter that already has animation (keys or an expression) on the active layer goes to that layer;
  - a write to a parameter with no animation on the active layer, with auto-key off and not an explicit key, changes the base as if
    there were no layers (the base's own rules: a keyed base gets a key, else the value; the base's own refusal when a layer above
    animates the parameter);
  - auto-key on, the Key button and key commands, and Python's key calls (`set_key`, `key_transforms`) always key the active layer.
  The refusals apply wherever the write goes to the layer (a locked active layer does not stop a plain edit that goes to the base).
  Multi-value edits (a drag, the Transform panel, a colour) decide per parameter, and check every value before writing any.
- **Merge / bake down:** layers fold into the layer below or into the base. Exact (keys at the union of key times) only for Add and
  Subtract at a constant weight; every other mode, or an animated weight, goes straight to a key on every frame. Always checked by
  sampling, as with the transform offset.
- **Undo, copy, paste, files:** layer table edits are undo steps; a parameter's layered animation travels with its node (copy and paste,
  duplicate, the clipboard's items carry the layer ids and names; pasting into a document without that layer makes it, by name).

### How it touches what exists

- `Network::paramValue` / `paramValueAt` evaluate the stack; `dependsOnTime` counts layered animation and animated weights.
- The timeline shows a row per layer that has animation for a parameter (or a layer filter), the active layer picked in the timeline's
  header; the Curves view draws the result and the active layer's curve.
- The transform offset is outside all of this: what you see = parent x offset x values, and the values are the stacked result.
- ED-04's rewrite of an item's values (case 3 above, `carryItem` / `rewriteTransform`) works on the base when the item's transform has
  no layered animation; otherwise it bakes every frame into the base and clears those channels' layers, checked as always.
- **Live previews** (ED-06's `ItemTransformSession`, the scrub chip, the Node panel while dragging) write through the same layer keying
  path as the commit, so the preview and the result match on any layer.
- Everything that reads keys today must read the stack: the timeline rows (`timelinerows.cpp`), the Curves view, the Xsheet, DimensionEditor,
  `dependsOnTime`, the sampling checks (AN-16, ED-04), duplicate's repeat-move, Python's key calls.

### Steps

| Id | Step | What |
|---|---|---|
| AN-16 | Transform offset | jitnodes matrix on `transform`; curvy API (offset, zero per group, extract, reset) with the sampling check; Transform panel line and commands; Python; files; tests. **Built 2026-12-14** (`docs/architecture.md`, "Transform offset") |
| ED-04 | Group and ungroup | on AN-16, as in section 2 |
| AN-17 | Animation layers in jitnodes | layer table in the root network, per-parameter layered animation, evaluation with modes, weight, mute, solo, combine tags; save, load, snapshots, copy and paste; jitnodes Python; tests. **Built 2026-12-20** (`3rdparty/jitnodes/docs/animLayers.md`; see "AN-17 as built" below) |
| AN-18 | Animation layers in the document | `SketchDocument` API (add, remove, rename, reorder, active, mode, weight, mute, solo, lock), keying into the active layer everywhere keys are written, merge and bake with the sampling check; curvy Python; tests. **Built 2026-12-20** (`docs/architecture.md`, "Animation layers"; see "AN-18 as built" below) |
| AN-20 | References across layers and groups | **partly done by DG-41** (relative `ch()` paths, rename / copy / paste / duplicate followed, splitting moves refused). Left: absolute paths (`/Layer1/G/node/tx`), page-position functions (`worldx` ...), and rewriting instead of refusing when a move splits a path |
| AN-21 | More expression functions | tan, asin, acos, atan, atan2, radians, degrees, fmod, fract, smoothstep, fit, hsv, hsl |
| AN-23 | Swatch ties and animated colours | an expression or keys on a tied colour row unties it (hint); tying a swatch to an animated row asks to clear the animation |
| AN-22 | Picking references | Copy reference / Paste reference on parameter fields; transform nodes named after their shape |
| AN-19 | Animation layers in the UI | timeline header (active layer, list with mode, weight, mute, solo, lock), rows per layer, weight curve, merge command; a mockup in `docs/mockups/` first; GUI tests. **Owner's decisions 2026-12-20** (`docs/mockups/animLayers.html`, end): (1) layout C, a layer chooser in the timeline bar left of Key / Auto-key (in the active layer's colour, a lock when locked) and its own right-dock panel "Anim Layers" (collapsed by default; the Animate workspace shows it, Draw hides it); (2) when the active layer is not Base, a thin frame and a badge ("Keying layer Walk (Add)") on the canvas in the layer's colour, plus the hint line, nothing for Base; (3) field marks as in the mockup: the Transform and Node panels' key diamonds say where an edit goes (filled in the layer colour + "→ Walk", hollow grey + "→ Base", a small lock when locked); (4) layer colours from a fixed set in order of creation, changeable per layer from the panel's ⋯ menu (kept in the layer table, saved). **Built 2026-12-20** (see "AN-19 as built" below) |

**AN-17 as built (2026-12-20):**
- The table is `std::vector<AnimLayer>` on the root `Network` (shared, replaced on each edit, so undo snapshots share it); the Base is
  not a row (id 0 names it). A parameter's animation per layer is in `Node::FloatParam::Animation::layers` (keys or an expression), next to
  the base's keys and expression. Types and the mode arithmetic: `jitnodes/graph/animLayers.h`.
- Combine tags: `sx`, `sy` (jitnodes, every object transform and `transform` node) and `opacity` (curvy `ObjectNode`, `AppearanceNode`) are
  `combine:multiply`; `visible` and `locked` are `combine:override`. `override` is the discrete kind: replaced on any layer, the weight
  read as on (0.5 and above) or off.
- For AN-18: `Network::layerValueFor` is the keying inverse (with the refusals and their reasons) over `paramValueBelowLayer`; it also
  refuses when a layer above the target applies and animates the same parameter (the shown value would not be the one set), and leaves
  locked layers to the caller. `Node::keyframes` / `expression` are still the base only: everything in curvy that reads keys reads the
  base until AN-18 changes it.
- Undo: a table edit replaces one shared table (no per-node copies), so it does not add to DG-47.

**AN-18 as built (2026-12-20):**
- `GraphDocument` holds the layer API (each call one step; the active layer is now in `GraphSnapshot`, so it is undone too) and
  `SketchDocument::mergeAnimLayer`. Every float write goes through `writeGraphFloat`; refusals throw `LayerRefusal` after
  `onLayerRefused` (hint + message log), nothing written. Where it goes is option B ("Keying" above, added 2026-12-20 after AN-18):
  the active layer for keys, auto-key and parameters already animated there, else the base. A locked layer refuses every write and key
  edit that goes to it. Python gained `doc.set_key(node, param, value)` for an explicit key.
- Changed to read the stack or a row's layer: timeline rows (a row per animated layer), Curves view and lanes (`KeyRef::layer`), the Xsheet
  (`XsheetColumn::layer`), the key diamonds and key state (active layer), `isAnimated` for "keyed" in the parameter fields, the Transform
  panel's scrub start value, AN-16 / ED-04's `rewriteTransform` (key times of every layer and of weights; layered channels baked into
  the base on every frame, their layers cleared), `brokenPaths` (layer expressions), the asset instance swap (copies layer keys).
  Duplicate's repeat-move and DimensionEditor already read the stacked values.
- Still on the base only, left for AN-19 or later: `setGraphExpression` writes the base's expression; the Curves view's hidden / edited
  state is per parameter (`CurveId` has no layer), so it is shared by a parameter's layer rows; the timeline's expression sampling draws
  the stacked value; an Xsheet layer column with no keys holds the typed value from the run's start.

**AN-19 as built (2026-12-20):**
- jitnodes: `AnimLayer::colour` (0xRRGGBB, 0 for none; saved, pasted, compared), `Network::setAnimLayerColour` (no dirtying, like lock)
  and `duplicateAnimLayer` (a "<name> copy" directly above, with mode, weight and its keys, colour and mute, and every parameter's keys
  or expression on the layer, in every network).
- Document: `animLayerColourSet()` (eight colours; a layer takes `set[(id - 1) % 8]` when added, the Base is `kBaseLayerColour`),
  `animLayerColour` / `setAnimLayerColour`, `addAnimLayerAbove(below, name)` (added and made active in one step), `duplicateAnimLayer`,
  `animLayerKeys(id)` (every key on a layer, for "Select keys on this layer"), `editLayerOf(ref, name, key)` (where an edit or a key
  would go, the field marks' question), `SketchDocument::bakeAnimLayer` (merge down to the Base in one step; `foldAnimLayer` is the merge
  without its step). Python: `colour` in `doc.anim_layers`, `set_anim_layer_colour`, `add_anim_layer_above`, `duplicate_anim_layer`,
  `anim_layer_keys`, `bake_anim_layer`; timeline rows have `layer_colour`, `muted` and the kinds `'weights'` / `'weight'`.
- UI (`src/ui/timeline/`): `AnimLayerList` (the list, from `Resources/animLayerList.newui` / `animLayerRow.newui`) fills `AnimLayersPanel`
  (right dock, id `animLayers`) and `AnimLayersCard` (the chooser's popup, on the canvas above the chooser; a press outside or Esc closes
  it). `AnimLayersController` registers the `layers.*` commands, wires the ⋯ menu (Merge down, Bake into Base, Rename..., Duplicate layer,
  Select keys on this layer, the eight colours), shows the chooser (`TimelineView::showLayer`), the hint ("Keying Walk"), and paints the
  frame, the badge and a refusal's flash (1.6 s by the pointer) over the canvas. A refusal also turns the hint line the refusal colour
  (`WorkspaceModel::sayRefused`) and logs once per message until the next edit.
- Field marks: `KeyDiamond::setTarget` and `showEditTarget` (`keydiamond.h`) in the Transform and Node panels: a caption after the field
  ("→ Walk", "→ Base", "→ Base (keyed)", "→ Walk (locked)"), shown only while a layer other than the Base is active.
- Timeline: a row on a layer has its tag ("[Walk]") and keys in the layer's colour, a muted layer's rows are dimmed; a "Layer weights"
  group after the objects with a row per keyed weight drawing its curve (0 at the bottom, 1 at the top) and its value; shown only.
- Not done: the scrub chip's mark (the chip has no room for the caption; the Transform panel's field shows it next to the chip's
  parameter). The Frame range panel's Auto-key toggle and the timeline bar's Auto-key button share the name `timelineAutoKey`, so the
  GUI test turns auto-key on through the console.

**Order (2026-12-20):** AN-17, AN-18, AN-19 (the feature, usable end to end); then AN-21 (cheap) and AN-23; then the rest of AN-20 and AN-22.
AN-17 and AN-18 can be one session each; AN-19 starts with a mockup for the owner.

## 4. Expressions that read other parameters

**What works today** (jitnodes parameter expressions, `3rdparty/jitnodes/docs/wrangle.md`): any float parameter can hold an expression
that reads `nodeName.param` of another node **in the same network**, with `sin`, `cos`, `pow`, `lerp`, `clamp`, `time`, `frame`, `pi`.
Two shapes in one layer: the second one's rotation `localXform1.rot` can be `30 * sin(localXform.tx * pi / 180)`, reading the first
one's move (`localXform` is the name a shape's local transform node gets). Dependencies are tracked: moving the first shape, or keys on
its `tx`, update the second; the expression counts as time-dependent through the reference.

**What does not work today, and what to add:**
1. **Across layers and groups** (AN-20; relative paths done by DG-41, see section 0). Every layer and group is its own network, and
   `node.param` only reaches nodes of its own network (plus `parent.param`); `ch("../...")` now reaches the rest. A shape cannot read a shape in another layer, a shape in a group cannot
   read one outside, and nothing outside a group reads its `objectXform`. Add **path references** (a decision below: a path like
   `/Layer1/G/localXform.tx` or `../localXform.tx`), resolved by node uid underneath and shown as names, so that a rename, a group,
   an ungroup, a paste or a duplicate keeps the reference pointing at the same node instead of breaking it. With that, ED-04 and the
   clipboard no longer need to refuse for expressions that cross a group's edge: they rewrite them.
2. **Functions** (AN-21). `tan`, `asin`, `acos`, `atan`, `atan2` (a look-at), `radians`, `degrees` (rotations are degrees, `sin` takes
   radians), `fmod` (`%`), `fract`, `smoothstep`, `fit`, and `hsv(h, s, v, channel)` / `hsl(h, s, l, channel)` for colours. Parameter expressions run in the scalar interpreter with the C library, so these are
   cheap there (the JIT for wrangles can follow).
3. **Picking a reference** (AN-22). Nobody should have to know that the node is called `localXform3`: "Copy reference" on a parameter
   field and "Paste reference" into another field's expression (Houdini's Copy Parameter / Paste Relative Reference), and transform nodes
   named after their shape (`circle1_xform`), so references read well.

**Any parameter, colours included.** Every float of every node can hold an expression and be read by one: a stroke's `r` can read
another path's rotation (`clamp(localXform.rot / 360, 0, 1)`), a path's `tx` a stroke's colour (`stroke1.r * 100`). Cycles are found
per parameter, so A's colour reading B's rotation while B's move reads A's colour is fine; only a loop of the same values is an error.
Choice parameters are numbers too, so `localXform.rot > 180 ? 1 : 0` can switch one. Colours need three things on top:
- **A colour is three or four numbers** (r, g, b, a, sRGB 0..1), so driving "the colour" is one expression per channel. For "hue follows
  the rotation" add `hsv(h, s, v, channel)` and `hsl(...)` (AN-21), giving one sRGB channel. Values are not clamped while cooking:
  the functions clamp, a hand-written expression should.
- **Swatch ties and animated colours** (AN-23). A colour row tied to a swatch is set by the swatch; an expression or keys on one of its
  channels override what the swatch writes, so today the row still shows as tied while the swatch no longer reaches it. Rule: an
  expression or keys on a tied row unties it (with a hint), as a colour typed by hand already does, and tying a swatch to an animated row
  asks to clear the animation first.
- **Later, typed colour keys** (`docs/animation-plan.md`, typed keys) may key the colour as one value in another space (interpolating in
  OKLab, say); expressions stay per channel.

**What a reference reads, with the plans above** (to be held by AN-16 and AN-17):
- `node.tx` is the parameter's value as shown: the base animation with every animation layer stacked on top (not one layer). An
  expression on an animation layer may read other parameters; cycles across layers are reported like any other cycle.
- The transform offset is **not** in `tx`: `tx` stays the visible value. Where an item really is on the page (parent x offset x values)
  is a separate question, answered later by functions that read a node's page position or angle (`worldx(path)`, `worldrot(path)`,
  a decision below), not by changing what `tx` means.
- The sampling check (zero, extract, ED-04's rewrite) evaluates expressions at every sampled time, so it covers them. But a rewrite
  must not silently turn a live expression into keys: in ED-04 case 3, an item whose transform values are driven by an expression keeps
  it (the static part goes to the offset, which never touches the values) or the ungroup is refused with the reason; it is not baked.

## 5. Decisions for the owner

1. **Layers document-wide** (named layers that any parameter joins, as Maya, Blender 4.4, 3ds Max's Layer controller) rather than a
   separate list per parameter (3ds Max's List controller). Recommended: document-wide. **Decided 2026-12-14: shared (document-wide).**
2. **Modes:** additive and override from the start, or additive first. Recommended: both (override is a few lines once the stack exists).
   **Decided 2026-12-14: both, and the owner asked for more modes, as colour blending has: see "Layer modes" in section 3; the owner
   accepted that list, with Screen and Overlay for 0..1 values only.**
3. **The weight can be keyed.** Recommended: yes (all of them do). **Decided 2026-12-14: yes.**
4. **Combine by the parameter's kind** (add, multiply for scale-like, override for discrete), with tags to change it. Recommended: yes. **Decided 2026-12-14: yes.**
5. **The base is shown as a layer** ("Base", bottom, cannot be removed or muted). Recommended: yes. **Decided 2026-12-14: yes.**
6. **Path syntax for references across layers and groups:** `/Layer1/G/localXform.tx` (absolute, from the document) and
   `../localXform.tx` (relative), resolved by uid underneath so renames and moves are followed. Recommended: both forms, as Houdini. **Decided 2026-12-14: both.**
7. **Page-position functions** (`worldx`, `worldy`, `worldrot`, `worldscale` of a node, including parents and offsets). Recommended:
   yes, with AN-20, read-only. **Decided 2026-12-14: yes.**
8. **Transform nodes named after their shape** (`circle1_xform` instead of `localXform3`). Recommended: yes, for new ones; old files keep
   their names. **Decided 2026-12-14: yes.**

## Sources

Transform offsets: [Houdini Clean Transform](https://www.sidefx.com/docs/houdini/commands/objcleantransform.html),
[Houdini Extract](https://www.sidefx.com/docs/houdini/commands/objextractpretransform.html),
[Cinema 4D Freeze Transformation](https://help.maxon.net/c4d/en-us/Content/html/OENODES-ID_BASEOBJECT_GROUP1.html),
[Maya Offset Parent Matrix](https://help.autodesk.com/cloudhelp/2025/ENU/Maya-Basics/files/GUID-8AE22982-B840-4E7B-A098-B4D15D01CCE4.htm),
[3ds Max Freeze Transform](https://help.autodesk.com/cloudhelp/2026/ENU/3DSMax-Basics/files/GUID-E76663B7-0019-4126-ACC5-FCB379414DDC.htm),
[Blender transforms (developer docs)](https://developer.blender.org/docs/features/objects/transform/),
[Blender #116689](https://projects.blender.org/blender/blender/issues/116689).

Animation layers: [Maya animation layer modes](https://help.autodesk.com/cloudhelp/ENU/MayaCRE-Animation/files/GUID-BBCA0BC3-7608-4E86-8E9F-B4099C316156.htm),
[Maya layer editor](https://help.autodesk.com/cloudhelp/2022/ENU/Maya-Animation/files/GUID-C7987782-C10D-433C-A78D-94C10D800608.htm),
[MotionBuilder layer modes](https://help.autodesk.com/cloudhelp/2022/ENU/MotionBuilder/files/GUID-84C2673F-828A-4D6B-8003-207B75860789.htm),
[Blender NLA blend modes](https://docs.blender.org/api/4.1/bpy_types_enum_items/nla_mode_blend_items.html),
[Blender NLA properties](https://docs.blender.org/manual/en/2.90/editors/nla/properties_modifiers.html),
[Blender layered actions](https://developer.blender.org/docs/features/animation/animation_system/layered/),
[Blender layered animation workshop](https://code.blender.org/2025/01/laye),
[3ds Max Animation Layers](https://help.autodesk.com/cloudhelp/2023/ENU/3DSMax-Animation/files/GUID-ACAD407C-B079-4DAB-9DD0-6C8DC22389EF.htm),
[3ds Max List controller](https://help.autodesk.com/cloudhelp/2017/ENU/3DSMax/files/GUID-70D656D0-63E3-4A26-B31C-1915DE35BB28.htm),
[Spine runtimes changelog](https://raw.githubusercontent.com/EsotericSoftware/spine-runtimes/4.3/CHANGELOG.md),
[Spine additive forum](https://fr.esotericsoftware.com/forum/d/17309),
[Rive animation mixing](https://rive.app/docs/editor/animate-mode/animation-mixing),
[Unreal additive base pose](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/EAdditiveBasePoseType),
[Unreal aim offset](https://dev.epicgames.com/documentation/unreal-engine/aim-offset-in-unreal-engine),
[Unity Timeline override](https://docs.unity3d.com/Packages/com.unity.timeline@1.8/manual/wf-anim-override.html).
