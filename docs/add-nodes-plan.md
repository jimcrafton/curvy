# Adding nodes by hand: plan

Status: proposal, 2026-12-17, against curvy `v2` at `01f155f` (DG-39 done). A working brief for Claude.
**The owner makes all commits: Claude never commits or pushes.** One step per session. Tracker rows GD-14 to GD-17 (section 7).
Mockup: `docs/mockups/addNode.html` (interactive: the Add node ring, a category ring, the node browser, a wire dropped in empty space).

## 1. Why

The graph is meant to be built by hand as well as by the tools, and DG-38 / DG-39 were written for hand-built graphs, but the graph view
cannot create a node. It already wires (drag from a port, rewire an input), deletes, copies, pastes, renames, displays, bypasses, freezes,
groups, enters and leaves networks; the Node panel edits parameters; Python has `doc.add_node(type, name, parent)`. Picking and placing a
node is the missing piece.

The owner chose rings over a Tab menu (2026-12-17): adding a node goes through the ring mechanism, so it is configurable in the ring
designer, keys work as everywhere else, and the same muscle memory applies.

## 2. How a user picks a node (the mockup)

1. **The Add node ring.** The ring key (or right-click, as rings open today) over **empty graph space** opens the Add node ring: twelve
   categories, each a ring of nodes. Two flicks, or two letters: S then C adds a circle. The new node lands where the ring opened.
2. **The node browser.** The Add node ring's hub ("Browse..."), or typing a letter that is not a slot key while the ring is open, opens a
   card at the pointer: a search field, a Recent row, the categories down the left (with counts), the nodes on the right with a one-line
   description each. Typing filters names, categories and descriptions; Up / Down move; Enter adds; Tab steps through categories; a row can
   be dragged into the graph. Every type and every asset is here, including anything left out of the rings.
3. **A wire dropped in empty space.** Dragging from an output port and letting go over nothing opens the Add node ring there; the new node
   is wired to that output.
4. **Add after (the Node ring).** Over a selected node the ring key keeps opening the Node ring; it gains an "Add after" slot that opens the
   Add node ring with the new node wired to this node's output.

Today the ring key over the graph with nothing selected says "Select a node first": that becomes case 1.

## 3. Categories (first draft; owner reviews in the data file)

Twelve, filling the ring's twelve slots. Each has at most twelve nodes; one that grows past twelve gets a "More..." slot that opens the
browser on that category.

| Key | Category | Nodes |
|---|---|---|
| S | Shapes | circle, rect, ellipse, polygon, star, line |
| P | Paint | curvyFill, curvyStroke, calligraphy, strokeScatter, strokeClean, pathMotion |
| D | Deform | transform, shapeTransform, twist, peak, lattice, polar, mirror, smooth, offset, bevel |
| T | Topology | resample, subdivide, flatten, blast, copyToPoints, join, sort |
| G | Generate | generate, scatter, grow, streamlines, colonize, lsystem, curveSample, ribbon, trail |
| N | Pattern | noise, warp, colorRamp, voronoi, lloyd, relax, remap, attractor, flow, wave, oscillator, reactionDiffusion |
| M | Simulate | particles, boids, springs, fluid, solver, foreach |
| A | Attributes | attribCreate, attribString, groupByString, attribBlur, wrangle |
| U | Utility | merge, mix, switch, null, subnet, render, imageOut |
| F | Files | geometry, fileRead, fileCache, fileTrail |
| O | Audio | samplePlayer, voices, adsr, biquad, fir, delay, fbSource, fbSink |
| K | Assets | filled when the ring opens: recently used assets, then "More..." |

Since EX-27 (2026-12-24) **Image** (I: curvyGrade, curvyVignette, curvyRender, imageOut; since EX-29 curvyBloom, curvyFringe, curvyGrain, since EX-32 curvyFlare too) has the place of Files, whose four nodes are in
Utility: a ring has twelve slots.

Hidden (never offered): `subnet0`, `subnet2`, `subnet3`, `subnet4`, `subnetInput`, `proxyRender`, `curvyObject` (made by Group and the
shape tools; Utility offers `subnet`). Labels in the rings and browser may be friendlier than type names ("Fill" for `curvyFill`):
decide in GD-14.

## 4. Rules

`CLAUDE.md` and checkViewOwnership. State each new class's base and owner before writing it. Every add is one undo step (node, its
position, any wire, any insertion), refused with a message when it cannot apply (a locked network, a type that cannot go here). Python
reaches everything. Rings stay data: nothing about categories is hard-coded in C++.

## 5. Steps

### GD-14 Node catalogue and add-node commands

- **Descriptions on the node types (jitnodes):** each registered type gets a one-line description (`NodeRegistry::registerType(name,
  creator, description)` or a `description()` on the node; say which). Write them for every type; assets give theirs from their definition.
  Python's `help` and the browser read the same text.
- **Curvy's catalogue, `Resources/nodes.json5`:** categories in order (id, label, key, colour), each with its node types in order (type,
  label, key), and the hidden list. User override beside the settings (`CommandRegistry::userFilePath`), as rings and scrubs. A loader
  (`NodeCatalogue`, a `newui::Model` if it is watched) with a problem list like `RingSet`'s: unknown types, duplicate keys, a category
  over twelve, a registered type in no category (listed, shown in the browser under "Other", not an error).
- **Commands:** `node.add.<type>` for every registered, non-hidden type and every asset, registered from the registry at start and when the
  asset library changes. Running one adds the node at the graph's add point (section 2: where the ring opened, else the graph view's
  centre), in the network the graph shows, as one undo step, selected, and remembered in Recent (settings, last eight).
  `SketchDocument::addGraphNode(scope, type, position)` (or the existing graph add path) does the document part.
- **Tests:** the catalogue loads and lists problems; every type in the registry is either catalogued or hidden or reported; a command per
  type; running one adds one node in the shown network (root, a layer, a shape object) at the point, one undo step; Recent updates;
  Python `doc.add_node` unchanged.

**Done 2026-12-17** (docs/architecture.md, "Adding nodes by hand"). Decisions taken in the step:
- **Descriptions on the registry**, not on the node: `NodeRegistry::registerType(name, creator, description)` and
  `NodeRegistry::description(type)`, so a browser lists them without making a node. Every built-in type has one (each file's local `add`
  helper takes it), as do curvy's (`curvyFill`, `curvyStroke`, `curvyObject`, `curvyRender`, `curvyProxyRender`) and jitnodesPython's
  `python`. An asset takes its definition's `description` in `registerAsset`; `unregisterAsset` drops it. Drafts: review in GD-17.
- **Labels:** the type name unless the catalogue gives one; given only where the type name says little: `curvyFill` "Fill",
  `curvyStroke` "Stroke", `curvyRender` "Curvy render".
- **Real type names in the catalogue:** the table's `proxyRender` is `curvyProxyRender`. Not in the table, placed by me (owner to review):
  `gasField` in Simulate (key G), `python` in Attributes (key P), `curvyRender` in Utility (key C), beside `render` (jitnodes' own).
- **The user's file** has the shipped file's shape: a category replaces the default with the same id (or is added after them), a `hidden`
  list replaces the default's. Finer overrides (one node of a category) were not needed for GD-14; the ring designer edits the rings in GD-15.
- `NodeCatalogue` is plain values (`services`), owned by `GraphController`; not a `newui::Model` because nothing watches it yet (the
  browser in GD-16 may make it one). The Assets category is `assets: true` with no nodes: assets belong to it by being assets.
- `node.add.<type>` is registered at start and again when `LibraryController::onAssetsChanged` fires (that also removes the commands of
  types that are gone). A type registered some other way after start (an asset a loaded file embeds) gets its command at the next refresh.
- The add point: `GraphView::setAddPoint(graph point)` (for GD-15's ring), else the middle of the view; the box is centred on it and the
  point is used once. No grid snap yet (the mockup's notes mention one).
- Refusals: an unknown type, a network that is gone, and (`SketchDocument::refuseGraphAdd`) a locked layer, group or shape object, or one
  inside a locked one.
- Recent: `Settings::recentNodes` (file group `graph`, last eight, once each), fed by `GraphController::onNodeAdded`.
- Python: `curvy.node_types()`, `curvy.node_description(type)`; the catalogue itself is not in Python yet.
- Tests: `tests/test_nodecatalogue.cpp` (5), `tests/test_addnode.cpp` (7), `ScriptModule.nodeTypesListEveryTypeWithItsDescription`,
  jitnodes `everyBuiltInNodeTypeHasAOneLineDescription`, `anAssetTakesItsDescriptionFromItsDefinitionAndLosesItWhenRemoved`.

### GD-15 The Add node rings

- `rings.json5`: `ring.nodes` (the twelve categories, hub `graph.browseNodes`) and one ring per category (`ring.nodes.shapes` ...), built
  from `nodes.json5` the first time (a generator script or the loader: say which; afterwards they are ordinary rings the ring designer
  edits). Category rings' hub: back to `ring.nodes`.
- New ring context `graphEmpty`: the ring key over the graph with no node under the pointer opens `ring.nodes` at the pointer. Over a node
  (or with a node selected, as today) the Node ring, which gains slot "Add after" (`graph.addAfter`: opens `ring.nodes` with a pending wire
  from the selected node's output).
- The Assets ring is filled when it opens (recent assets, up to eleven, then "More..." to the browser on Assets): a ring whose slots come
  from code. If `RingSet` has no way for that, add one small one (a ring marked `dynamic: "assets"`), not a special case in the controller.
- **Wire drop:** in `GraphView::endWire`, a release over empty space (no port, no node) opens `ring.nodes` there with a pending wire from
  the dragged output; Esc or a click away cancels and leaves the graph unchanged. The add and the wire are one undo step.
- **Drop on a wire:** a node added (from any of the ways) while the pointer is over a wire is inserted into it (the wire's source into the
  node's first input, its output into the wire's target), one undo step. Applies to a node dragged onto a wire too, if cheap; else a row.
- **Tests:** contexts (empty graph, over a node, nothing selected), the category ring adds the right type, wire drop adds and wires, cancel
  leaves nothing, insertion into a wire, undo of each is one step. GUI: ring key over empty graph, S then C, check the circle is in the shown
  network at the pointer; wire drop from a node's output; ring designer still opens and edits `ring.nodes`.

**Done 2026-12-17** (docs/ring-menus.md, "The Add node rings"; docs/architecture.md, "Adding nodes by hand"). Decisions taken in the step:
- The rings were written into `rings.json5` by hand from `nodes.json5` (no generator, no loader step); a test
  (`NodeCatalogue.theShippedAddNodeRingsFollowTheShippedCatalogue`) keeps the shipped files in step. A user's own changes to either file
  are theirs to keep in step.
- Over the graph: a node under the pointer gives the Node ring for it (selected first); empty graph or a wire gives `ring.nodes`; only
  with the pointer not over the graph does "a node selected" decide (the Node ring), as before.
- The pending add lives on `GraphView` (`beginAdd`, `GraphWiring`); one undo step through `GraphDocument::addGraphNodeAt(..., wiring)`.
  A node that takes no input is added unwired (an insertion leaves the wire); the message says so.
- "Add after" places the node right of the selected one, not at the pointer; the ring opens at the pointer.
- Insertion happens for the ring opened over a wire (the ring key or a right press); a node added from the command palette is not
  inserted. Dragging an existing node onto a wire was split off as GD-18 (built 2026-12-19, below).
- `graph.browseNodes` was a planned command until GD-16 (built). The Assets ring's slot keys are the first free letter of each name.
- Python: `Ring.dynamic` (read only). Tests: `AddNodeTest` (8 new), `RingSet` (2 new, 2 changed), the shipped-ring test above.
  GUI: `tests/gui/test_curvy_addnode.py` (ring key over empty graph then S, C; wire drop then D, T and one undo; Esc after a wire
  drop; the designer shows `ring.nodes` and the empty `ring.nodes.assets`).

### GD-16 The node browser

- A card (owned by the graph view's controller, newui card / SubView as the others; `.newui` from a mockup under `docs/mockups/`, built
  with the html-mockup-to-newui skill: make a static mockup of the card first from `addNode.html`'s browser).
- Search field (focused on open), Recent row, categories with counts (All first), node rows with colour, name, category (in All) and
  description; matches highlighted. Keys: Up / Down, Enter adds at the add point, Tab / Shift+Tab categories, Esc closes. Click adds;
  dragging a row into the graph adds there (and onto a wire inserts).
- Opened by `graph.browseNodes` (the Add node ring's hub), by typing a letter that is no slot's key while `ring.nodes` or a category ring is
  open (the letter goes into the search), and by "More..." slots (opens on that category).
- Search order: name starts with the text, then name contains it, then description / category; ties in catalogue order.
- **Tests:** filtering and order, keys, adding from it (with a pending wire too), More... opens the category. GUI: open from the hub, type
  "sca", Enter adds scatter.

**Built 2026-12-19** (owner picked variation E of `docs/mockups/nodeBrowserVariations.html`: the list of B and the tiles of C in one card
with a toggle; `docs/mockups/nodeBrowserCard.html` -> `Resources/nodeBrowser.newui`):
- `NodeBrowserCard` (`ui/graph/nodebrowsercard.h`, a SubView owned by the graph view) with the drawn views of
  `ui/graph/nodebrowserviews.h` (category column, results as rows or tiles, Recent chips, icon) in the `.newui`'s placeholders. The list
  view has a detail pane (icon, description, ports from an instance the registry makes, and the type's metadata); the tile view has a
  strip under the tiles. Ctrl+L or the two buttons switch; Settings `graph.nodeBrowserTiles` keeps the choice.
- A press picks, a double click or Enter adds, a result dragged out of the card is added where it was let go (onto a wire it inserts).
  Up / Down move, Left / Right also in the tiles, Tab / Shift+Tab step through All, the categories and Other, Esc closes and forgets the
  pending add.
- Commands `graph.browseNodes` and `graph.browseNodes.<category id>`; the Assets ring's More... is `graph.browseNodes.assets`. A letter
  that is no slot's key in an open `ring.nodes*` ring closes it and opens the browser searching for that letter (the pending add stays).
- Search (`services/nodesearch.h`, plain values): label or type starts with the text, then contains it, then description, category label
  or a tag; ties in catalogue order.
- Node metadata, added in jitnodes for this: `NodeTypeInfo` (description, icon, author, version, created, modified, tags, help) in
  `NodeRegistry` (`info(type)`); built-in types are authored "jitnodes", curvy's "curvy"; an asset's comes from its definition, which
  gained `created`, `modified` and `tags` (`AssetLibrary::save` dates it). Icons: `Resources/icons/nodes/<name>.svg`, white, tinted
  with the category colour; a type's `icon` (a name, or SVG text for an asset), else its type name, else its category's `icon` in
  `nodes.json5`, else `node.svg` (`ui/graph/nodeicons.h`).
- Python: `curvy.node_info(type)`.
- The search field opens with its text selected, so the character of a letter typed in a ring replaces the letter instead of doubling
  it; while the card is open, `GraphController::focus` gives the keyboard to it (a ring command hands the keyboard back to the graph).
- Tests: `tests/test_nodebrowser.cpp` (search, keys, toggle, choose with a pending wire, ring typing, category commands); GUI
  `tests/gui/test_curvy_nodebrowser.py` (hub then "sca" Enter adds scatter; a typed letter then "ave", Ctrl+L, Enter adds wave; Esc).
- Asset Properties dialog (owner's go-ahead 2026-12-19): Basic page rows Tags (`typeTags`, comma separated, kept trimmed and once
  each), Icon (`typeIcon`) and Dates (`datesText`, read only: "Dated when saved" until Save dates it). Added by hand to
  `Resources/assetProperties.newui` (hand-edited past its mockup, so not reconverted) and to `docs/mockups/assetProperties.html`, in
  step; `AssetPropertiesSession::setTags / tagsText / setTagsText / setIcon / datesText`.

### GD-17 Polish (after the owner has used it)

- Friendlier labels, icons per category or node, descriptions reviewed, keys reviewed in the ring designer, the node's inputs / outputs
  shown in the browser row, favourites. Decide from use; not planned in detail.

**Built 2026-12-19** (owner picked labels, favourites and the key review; icons and ports came with GD-16; descriptions not now):
- Labels: every catalogue entry has one, as approved in `docs/node-labels-review.md`, in `nodes.json5` and on the Add node rings'
  slots in `rings.json5`; six keys changed (Simplify stroke I, Push along normals N, Delete group D, Random points P, Grow G, Motion
  trail M). Search also puts the shorter of the labels that start with the text first ("Scatter" before "Scatter along stroke").
- Favourites, variation F1 of `docs/mockups/nodeBrowserFavourites.html`: a Favourites row under All in the category column (the starred
  types in the order starred; searched as the others are), a star on favourite rows and tiles, and a star button beside the name in the
  detail pane and in the strip. Ctrl+B, the star or a right press on a result stars or unstars the picked node. Settings
  `graph.favouriteNodes` keeps them; `graph.browseNodes.favourites` opens the browser on them.
- Tests: `NodeSearch.favourites...`, `NodeBrowserTest.starringFillsTheFavouritesRowAndTheSettingsKeepIt`,
  `NodeBrowserSettings.favouritesAreWrittenAndReadBackInOrder`; GUI `test_curvy_nodebrowser.py` Ctrl+B then Tab to Favourites.

### GD-18 Drag an existing node onto a wire

**Built 2026-12-19.** While one node (not a multiple selection) is dragged, the wire under the pointer is drawn lit (accent, thicker)
when the node can go into it; let go there, the node goes in: the wire's source feeds its first input and its output feeds the
wire's target. The move and the insertion are one undo step ("Insert <name>"); the status line says "Inserted <name> into the wire".
A node can go in when it has a first input that is not wired, its output feeds nothing, and it is neither end of the wire
(`GraphDocument::refuseInsert`); otherwise nothing is lit and the drag is a plain move. Python: `doc.insert_node(node, into, input=0)`.
Tests: `AddNodeTest.theDocumentInsertsAnExistingNode...`, `AddNodeTest.draggingALooseNodeOntoAWire...`,
`ScriptModule.insertNodePutsANodeIntoAWireAsOneStep`; GUI `test_curvy_addnode.py` (a transform added on empty graph, dragged onto
the circle > fill wire, one undo).

## 6. Order

GD-14, GD-15, GD-16; GD-17 later. Independent of TC-15 and AN-17.

## 7. Tracker

Run `python tools/projectTracker.py nextId GD` first (GD-14 on 2026-12-17); no `""` arguments.

```
python tools/projectTracker.py add --id GD-14 --area "Graph dock & panels" --item "Node catalogue: descriptions on node types, Resources/nodes.json5 categories, node.add.<type> commands, Recent (docs/add-nodes-plan.md)" --status "Not Started" --notes "2026-12-17: planned; owner chose rings over a Tab menu. Mockup docs/mockups/addNode.html."
python tools/projectTracker.py add --id GD-15 --area "Graph dock & panels" --item "Add node rings: ring key over empty graph, category rings, Add after on the Node ring, wire dropped in empty space, insert into a wire" --status "Not Started" --notes "2026-12-17: planned."
python tools/projectTracker.py add --id GD-16 --area "Graph dock & panels" --item "Node browser card: search, Recent, categories, descriptions; from the ring hub, typing, More..." --status "Not Started" --notes "2026-12-17: planned."
python tools/projectTracker.py add --id GD-17 --area "Graph dock & panels" --item "Add node polish: labels, icons, reviewed descriptions and keys, ports in the browser, favourites" --status "Not Started" --notes "2026-12-17: after use."
```
