# io

File formats other than the native `.curvy` file: SVG, PDF / Illustrator, EPS. Every one goes through the interface in
`fileformat.h` (`Importer`, `Exporter`, `FileFormat`, `FormatRegistry`); the plan and its steps are `docs/io-plan.md` (FF-02).

- Includes `base`, `document` and `io` only: no `services`, no newui views, no `ui`.
- A format works on bytes, never on files: the registry reads and writes the files, picks the format, checks the options and
  turns a cancel into a result. The one exception is pictures an SVG links: they are read through `pictures::link`, relative to
  `FormatOptions::folder()`, which the registry sets. Readers and writers are tested from strings.
- An import fills a new, empty document. A reader that fails leaves that document as it found it.
- Imports and exports run on a worker thread (`docs/io-plan.md` section 3). A reader fills a scratch document nothing else uses: it touches
  only that document, its own per-call state and the bytes (no `RunLoop`, posting, settings, globals or mutable statics; a `static const` table is fine), and calls
  `progress.check()` between elements. The editor swaps the result in on the UI thread. A writer reads a document held locked for the
  whole write. Each format's tests run one import on a `std::thread`, and cancel one part way.
- Writers read what is drawn (the page's cooked geometry and effects, what `ArtworkPainter` paints), not the node graph.
- Every call returns an `IoResult`: one problem the user can act on, and a warning for each thing skipped or approximated.
- Options are `FormatOption`s the format describes; read them with `options.get<T>(key, default)`.
- No static-only classes and no state outside the call: what a reader needs while reading lives in an object made per call.
- `attic/v1-io` is the v1 code being ported: the format code (parsing, writing syntax) carries over, the mapping to the document
  does not. Move a file's code here and delete it from `attic/` in the same step.
