# services

What the editor keeps besides the document: the command registry, the key map, settings, background tasks, the message log.

- Includes `base`, `document` and `services` only.
- No views: newui's core and its actions only.
- Anything the UI should hear about is a `newui::Delegate` (or a `newui::Model` firing `onChanged`); the UI subscribes, nothing here
  calls into it.
