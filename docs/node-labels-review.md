# Node labels and ring keys: review table (GD-17)

Proposed 2026-12-19 for GD-17 (`docs/add-nodes-plan.md`); **approved by the owner as written and applied the same day** (`nodes.json5`
and `rings.json5`).

**What changes when this is approved:** the `label` of each entry in `Resources/nodes.json5`, the same label on its slot in
`Resources/rings.json5` (a test keeps the two in step), and the keys marked **changed**. The type names stay as they are: scripts, saved
files and `node.add.<type>` commands keep using them, and the node browser still finds a node by its type name as well as its label.

**Rules used:**
- Labels are sentence case, spelled out ("Rectangle", not "rect"), British spelling as the UI uses ("Colour").
- A ring key is the label's first letter when it is free in that ring, else another letter of the label. Keys stay as they are unless the
  new label no longer contains the old key.
- Today 80 of the 83 entries show the type name (only Fill, Stroke and Curvy render have labels).

Edit the "Proposed label" and "Proposed key" columns as you like; a blank "Proposed label" means keep the type name.

## Shapes (S)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| circle | C | Circle | C | |
| rect | R | Rectangle | R | |
| ellipse | E | Ellipse | E | |
| polygon | P | Polygon | P | |
| star | S | Star | S | |
| line | L | Line | L | |
| curvyText | | Text | T | TX-11; added with its Glyphs and Fill |
| curvyGlyphs | | Glyphs | G | TX-11 |
| curvyTextAnimator | | Text animator | A | TX-17; goes between Text and Glyphs |

## Paint (P)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| curvyFill | F | Fill | F | already labelled |
| curvyStroke | S | Stroke | S | already labelled |
| calligraphy | C | Calligraphy | C | |
| strokeScatter | T | Scatter along stroke | T | C and S are taken |
| strokeClean | N | Simplify stroke | **I** (changed) | the description says "simplify"; N is not in the new label |
| pathMotion | M | Stroke motion | M | it recomputes a stroke's length, velocity and heading |

## Deform (D)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| transform | T | Transform | T | |
| shapeTransform | H | Shape transform | H | |
| twist | W | Twist | W | |
| peak | K | Push along normals | **N** (changed) | "peak" says little; P is Polar |
| lattice | L | Lattice | L | |
| polar | P | Polar bend | P | |
| mirror | M | Mirror | M | |
| smooth | S | Smooth | S | |
| offset | O | Offset curves | O | |
| bevel | B | Bevel corners | B | |

## Topology (T)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| resample | R | Resample | R | |
| subdivide | S | Subdivide | S | |
| flatten | F | Flatten to polylines | F | |
| blast | B | Delete group | **D** (changed) | "blast" is jargon; B is not in the new label |
| copyToPoints | C | Copy to points | C | |
| join | J | Join curves | J | |
| sort | O | Sort | O | S is Subdivide |

## Generate (G)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| generate | G | Random points | **P** (changed) | "generate" says nothing; G is not in the new label |
| scatter | S | Scatter | S | |
| grow | R | Grow | **G** (changed) | G is free once Random points takes P |
| streamlines | T | Streamlines | T | |
| colonize | C | Colonize | C | |
| lsystem | L | L-system | L | |
| curveSample | A | Sample curves | A | S is Scatter |
| ribbon | B | Ribbon | B | |
| trail | I | Motion trail | **M** (changed) | |

## Pattern (N)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| noise | N | Noise | N | |
| warp | W | Warp | W | |
| colorRamp | C | Colour ramp | C | |
| voronoi | V | Voronoi cells | V | |
| lloyd | L | Lloyd relax | L | |
| relax | X | Relax | X | R is Remap |
| remap | R | Remap | R | |
| attractor | A | Attractor | A | |
| flow | F | Flow lines | F | |
| wave | E | Wave | E | W is Warp |
| oscillator | O | Oscillator | O | |
| reactionDiffusion | D | Reaction-diffusion | D | |

## Simulate (M)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| particles | P | Particles | P | |
| boids | B | Boids (flocking) | B | |
| springs | S | Springs | S | |
| fluid | F | Fluid | F | |
| gasField | G | Gas field | G | |
| solver | O | Solver | O | S is Springs |
| foreach | E | For each | E | F is Fluid |

## Attributes (A)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| attribCreate | C | Create attribute | C | |
| attribString | S | String attribute | S | |
| groupByString | G | Group by text | G | |
| attribBlur | B | Blur attribute | B | |
| wrangle | W | Wrangle | W | |
| python | P | Python | P | |

## Utility (U)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| merge | M | Merge | M | |
| mix | X | Mix | X | M is Merge |
| switch | S | Switch | S | |
| null | N | Null | N | |
| subnet | B | Subnet | B | S is Switch |
| render | R | Render | R | |
| curvyRender | C | Curvy render | C | already labelled |
| imageOut | I | Image out | I | |

## Files (F)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| geometry | G | Stored geometry | G | holds geometry such as a drawn path |
| fileRead | R | Read file | R | |
| fileCache | C | File cache | C | |
| fileTrail | T | File trail | T | |

## Audio (O)

| Type | Key | Proposed label | Proposed key | Note |
|---|---|---|---|---|
| samplePlayer | P | Sample player | P | |
| voices | V | Voices | V | |
| adsr | A | ADSR envelope | A | |
| biquad | B | Biquad filter | B | |
| fir | F | FIR filter | F | |
| delay | D | Delay | D | |
| fbSource | S | Feedback source | S | |
| fbSink | K | Feedback sink | K | F is FIR |

## Ring key review

- No ring has a repeated key (the shipped-catalogue tests check that).
- Six keys change: five because the proposed label no longer contains the old key (Simplify stroke N to I, Push along normals K to N,
  Delete group B to D, Random points G to P, Motion trail I to M), and Grow (R to G), which can take its first letter once Random points
  leaves G. Where you keep an old label, its key stays.
- The top ring's category keys are unchanged: Pattern N, Simulate M, Audio O and Assets K are not first letters, because S, P and A
  are taken by Shapes, Paint and Attributes. Typing a letter that no slot has opens the browser searching for it.
- After a label changes, the browser lists the node under its new label; search finds both the label and the type name.
