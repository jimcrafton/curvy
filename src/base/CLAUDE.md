# base

Plain values and functions: units, colour spaces, frame ranges, curve fitting, rulers, the timeline's scale, UTF-8 text, a
background task. The lowest layer.

- No newui, and no curvy header outside `base`. The standard library, Blend2D and jitnodes are fine. One exception: `utf8.cpp` wraps
  newui's UTF-8 / UTF-16 conversion (`newui/utils.h`, no view).
- Plain values and free functions; nothing here knows about the document, the editor or a view.
