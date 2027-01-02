# curvyCli (headless render and export)

A console exe next to `curvy.exe` that renders a document's image output node to disk, or exports the document to another format (SVG, PDF), without
opening the editor. The document is a `.curvy` file or one of the readable formats, SVG and PDF / Illustrator (`docs/io-plan.md` IO-3); every
page of a PDF is read, each an artboard, and the first is the one rendered unless `--artboard "Page 2"` says otherwise. Rendering is phase 1 of
`docs/animation-plan.md`; the render itself is the one described in `docs/render-output.md`.

```
curvyCli <document> [--node <name>] [--artboard <name> | --camera <name>] [--range a:b[:step]] [--out <path>]
         [--samples <n> | --no-motion-blur] [--renderer 8bit|float] [--quiet]
curvyCli <document> --export <path> [--format <id>] [--option key=value ...] [--strict] [--quiet]
```

| Option | Meaning |
|---|---|
| `--node <name>` | The `imageOut` node of the root graph to render. Default: the one wired from the render node (`SketchDocument::outputNode`); when there is none, one is made in memory writing `--out`, or `render/<name>.$F4.exr` beside the document (`RenderJob::defaultPath`) |
| `--artboard <name>` | The artboard to render, by its name (else its node's name). Default: the render node's `source`. A name that is not there exits with 4 |
| `--camera <name>` | The camera to render through, likewise. Not with `--artboard` |
| `--range a:b[:step]` | The frames instead of the node's `start`/`end`/`step`. `a` alone is one frame. Refused when `b < a` or `step < 1` |
| `--out <path>` | The file path instead of the node's `path`. `$F` is the frame, `$F4` padded to 4 digits. The extension picks the format when the node's `format` is `auto` |
| `--samples <n>` | How many moments a frame with motion blur is averaged from, 2 to 64, instead of the camera's `samples`. Does not turn motion blur on |
| `--no-motion-blur` | Leave out the camera's motion blur, for a quick test render. Not with `--samples` |
| `--renderer 8bit\|float` | What to draw in, instead of the render node's `renderer` (`docs/render-output.md`). `float` exits with 2 in a build without the float renderer |
| `--open <document>` | The same as giving the document bare |
| `--export <path>` | Write the document in another format instead of rendering. Not with `--node`, `--artboard`, `--camera`, `--range`, `--out`, `--samples`, `--no-motion-blur` or `--renderer`. A PDF has a page per artboard (`--option artboards=1,3`); an SVG is the active artboard, or a file for each with `--option artboard=each` (`--option fileName={doc}-{artboard}`). Existing files are replaced |
| `--format <id>` | The format to export. Default: by the path's extension |
| `--option key=value` | An option of the format (`--option frame=12 --option structure=flat`); may be repeated. Checked before the document is opened |
| `--strict` | Write nothing and exit with 1 when the format would have to draw something as a picture instead of keeping it as vectors (`docs/gradients-plan.md`, PN-17). Only with `--export`; `--option effects=omit` leaves splats out |
| `--quiet` | Print only errors (no import or export warnings either). Otherwise one `frame N (i/n)` line per frame and a summary |
| `--help` | The usage text, with the formats and their options from the registry |

Exit codes (`curvy::CliExit`): 0 done, 1 the render failed part way (the frames before it stay on disk) or the export failed, 2 bad command line
(an unknown format or option too),
3 the document cannot be opened, 4 nothing to render (no such node, not an `imageOut`, nothing wired into it, no render node, bad path).

The document file is never written: overrides apply to the job's copy of the graph (`RenderOverrides`), and an output node made for a
document that has none lives only in memory. Resolution is the render node's `outputScale` (through a camera `outputWidth` and
`outputHeight`), as in the editor.

## Code

- `include/curvy/app/curvycli.h`, `src/app/curvycli.cpp`: `parseCliOptions`, `parseFrameRange`, `runCli(options, out, err)`. In `curvy_core`
  so the tests reach them.
- `src/app/curvyclimain.cpp`: `main`, calls the above. The arguments are UTF-8 (the manifest newui gives every executable), so non-ASCII paths work.
- CMake target `curvyCli`, linked to `curvy_core`; `curvyCopyPython` puts the Python DLLs next to it because `curvy_core` links Python.
  It needs no window, no reflection registration and no Python start-up: `GraphDocument` registers curvy's node types itself.
- Python scripts get the same overrides: `doc.render_output(path=..., start=..., end=..., step=..., artboard=..., camera=..., motion_blur=..., samples=..., renderer=...)`.

## Tests

`tests/test_curvycli.cpp`: option and range parsing (including a non-ASCII default path), a document's own output node, `--range`/`--out`
over a keyed `end` (frames read back), the default path for a document with no output node, the exit codes for a missing file, an
unknown node and a node that is not an output; an export with options, an SVG exported again, and the refusals.
