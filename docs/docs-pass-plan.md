# Documentation pass plan

A working brief for Claude running locally with Claude Code against `jimcrafton/curvy`, branch `v2`, with git access and a filesystem.

## Goal

Bring the `docs/` folder into a known state:

- every doc tagged with a status so nobody plans from the wrong page
- main-era docs archived or removed
- the load-bearing docs (the ones code comments point at) matched against v2 code
- short reference docs for the pieces that have no doc yet

Set the mechanics up so future updates stay cheap: one stage per session, one doc at a time inside a stage, owner commits.

## Scope

In scope:

- every `.md` under `docs/`
- `docs/renderer-design.html`
- `docs/archive/` as a destination

Out of scope:

- `.docx` brainstorming files (leave them)
- `project-tracker.xlsx`, sample PDFs, `docs/mockups/`, `docs/samples/`
- code comments and headers (a separate pass if needed)

## Workflow rule

**Owner makes all commits. Claude never commits, never pushes, never deletes files from git.** One stage per session. Each session ends with a clean diff and a summary of what changed and what is left.

Work on a branch cut off `v2`:

```
git checkout v2
git pull
git checkout -b docs-pass
```

Within a session, Claude may stage files for move with `git mv --dry-run` style listings, but does not run the mv.

## Status values

Add this frontmatter to every doc (above any existing content, Markdown comment-safe):

```markdown
<!--
status: current | needs-update | main-only | superseded | draft
verified: 2026-12-31
notes: optional one line
-->
```

Definitions:

- **current**: describes v2 code accurately; no main-era claims presented as present
- **needs-update**: at least one claim disagrees with v2 code, but the doc is salvageable; `notes` lists what is wrong
- **main-only**: describes the pre-v2 architecture; does not apply to v2
- **superseded**: replaced by another doc; `notes` names the replacement
- **draft**: planning doc for unbuilt work; the plan is still live but not shipped

A doc that opens with its own status line (for example `architecture.md`: "State of 2026-12-08") keeps that line; the frontmatter is added above it.

## Stage 1: inventory and status tag

For every `.md` in `docs/` (and `renderer-design.html`):

1. Read the doc end-to-end.
2. For each section, check whether it describes something v2 has: look up the named class, struct, file or function in `src/` or `include/`.
3. If the doc is a plan, check whether the plan shipped — grep for referenced symbols in `src/`; look at the tracker IDs (EX-, CQ-, TC-, PI-) in commit messages (`git log --oneline | grep EX-27`).
4. Assign exactly one status.
5. Add the frontmatter block at the top. Do not touch the body.
6. For `needs-update`, add a one-line `notes:` listing what disagrees.
7. For `superseded`, add `notes: superseded by docs/other.md`.

Flags for "main-era" without marking everything stale:

- A doc may mention `SketchObject` or `SketchDocument` purely historically (architecture.md does this). That is fine — status is still `current` if the body describes v2.
- A doc that presents the old object-list model, `timeChanged` object refresh, "driven objects", resolved-value cooks in placement/move-points, or the sync pass as present-tense v2 behaviour is `main-only` or `needs-update`.

Output per session:

- A branch with frontmatter added to N docs (aim for 15–25 per session)
- `docs/status-report.md`: a table with one row per doc, columns `path | status | verified | notes`. Overwrite on each session so the current state is one file.
- A short summary in chat: how many docs tagged, which bucket they fell into, which were tricky.

Do not do in stage 1:

- rewrite any body text
- delete anything
- move files
- touch code or comments
- edit the archive folder

## Stage 2: archive or delete main-only

Precondition: stage 1 merged.

For every `status: main-only` doc:

1. Search the repo for references to the doc path (grep `src/`, `include/`, `docs/`, `tools/`, `tests/`).
2. If anything references it: it goes to `docs/archive/`. Update the referrers to point at the archive path.
3. If nothing references it: it is a candidate for deletion. List it under "Orphans" in the stage summary and let the owner decide.
4. If the doc has a successor named in `superseded`, make sure the successor exists and covers the same ground; if not, flag it.

Output:

- A list of proposed `git mv` commands for the owner to run
- Diff that updates references to the archive path
- Orphans list

Edge case: `docs/design.md` describes the "port the sketch demo" phase and is probably `main-only` by v2's standards, but is referenced widely. Treat it as `main-only`, propose moving to `docs/archive/design-sketch-port.md`, and update references.

## Stage 3: update load-bearing docs

Top docs by reference count from code (run `grep -rEoh "docs/[a-zA-Z0-9_-]+\.md" --include="*.cpp" --include="*.h" src include | sort | uniq -c | sort -rn` to recompute).

As of 2026-12-31:

1. `docs/shell-plan.md` (22)
2. `docs/io-plan.md` (22)
3. `docs/text-plan.md` (15)
4. `docs/pen-plan.md` (11)
5. `docs/scrub-designer-plan.md` (10)
6. `docs/image-effects-plan.md` (10) — probably `current`, re-verify
7. `docs/images-symbols-undo-plan.md` (7)
8. `docs/artboards-plan.md` (6)
9. `docs/timeline-research.md` (5)
10. `docs/asset-manager-plan.md` (5)
11. `docs/architecture.md` (5) — probably `current`, re-verify

Per doc per session:

- read the doc and the code it references
- fix claims that disagree, in the smallest possible edit; prefer deletion of a stale claim to rewriting it
- flip the status to `current` and set `verified` to today
- summary in chat: what was wrong, what changed, what is still weak

One doc per session.

## Stage 4: write missing reference docs

Short, factual docs for pieces that have no reference:

- `docs/camera.md`: `CameraNode` structure, `CameraOutside` enum, `CameraHaze`, `CameraFocus` (aperture, blades, bladeRotation, level), `CameraShutter` (angle, samples, phase). Point at `image-effects-plan.md` for intent. One page.
- `docs/effect-nodes.md`: the five image effect nodes (grade, bloom, fringe, grain, vignette). For each: inputs, outputs, parameters, which depend on the playhead (`grain`), where they belong in a chain. Point at `image-effects-plan.md` for intent.
- `docs/motion-blur.md`: the camera shutter model, how samples are taken, what `motionblurcontroller` does. Only if the controller needs documenting beyond what the camera doc covers.
- `docs/ring-menu-designer.md`: the ring designer utility if there is no reference for it (there is a plan: `ring-menu-designer-plan.md`).

Reference docs, not plans. Short. Describe what is, not what is coming.

## Stage 5: reconcile animation-checklist.md

- re-verify each `[x]` against v2 code
- remove items flagged "(main-era doc, verify)" that are now confirmed either way
- add items for what has shipped since the last update: effects chain, camera node, haze, focus, shutter, motion blur
- update the correction note at the top with today's date

One session.

## Verification rules

Before marking a doc `current`:

- every class, struct or function named in the doc exists in `src/` or `include/` (check with `grep -r "class Foo" include src`)
- file paths referenced exist (`ls` them)
- no claims about sync passes, object mirrors, `SketchObject`, or main-era `SketchDocument::timeChanged` behaviour presented as v2 behaviour
- dates in the doc are either marked historical or match what the code shows

Before marking a doc `main-only`:

- at least one central claim in the doc describes the pre-v2 architecture as if it were present
- the doc is not already labelled "v1" or "old" in its own body (if it is, `superseded` may fit better)

## Session hygiene

- cut a branch per stage (`docs-pass-s1`, `docs-pass-s2`, etc.) or share one `docs-pass` branch if the owner prefers
- one stage per session
- each session ends with a clean working tree (frontmatter added, `status-report.md` updated, no half-edited bodies left behind)
- Claude posts a summary at the end of each session: how many docs touched, what stage looks like after this session, what is next
- owner reviews and commits; next session rebases on `v2` if the owner has merged in between

## What Claude does not do

- commit, push, delete files from git
- rewrite bodies in stage 1 or 2
- touch `.docx`, `.xlsx`, `.pdf`, `mockups/`, `samples/`
- edit code or comments as part of this pass (a separate pass if needed)
- change file formats, headings or doc structure in stages 1–2 (that is stage 3 work)
