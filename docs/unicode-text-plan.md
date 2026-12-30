# Unicode text plan (TX-05 to TX-09)

Status: **decided 2026-12-25** (section 6, all as recommended); **TX-05, TX-07 and TX-10 built 2026-12-25, TX-06 and TX-08 2026-12-26**, next TX-09 (later, with the Text node). Written against curvy `v2` at `d1bc7d0`, newui `20eebf9`. A
working brief for Claude. **The owner makes all commits: Claude never commits or pushes.** One step per session. Most of the work is in
**newui** (commit and push newui first, then curvy's submodule pointer).

## 1. Why now

Text (PI-03, the Text node) needs a framework that takes any character. Today newui does not:

- **The windows are ANSI.** `RegisterClassExA`, `CreateWindowExA`, `DefWindowProcA` (frame.cpp, rootview.cpp, popupframe.cpp,
  toolframe.cpp, dialogs.cpp, application.cpp), and the generic `GetMessage` / `PeekMessage` / `DispatchMessage` / `SetWindowLongPtr`
  macros resolve to their A forms because `UNICODE` is not defined. `WM_CHAR` then carries a byte of the ANSI code page: rootview.cpp
  turns bytes 0x80..0xFF back with `MultiByteToWideChar(CP_ACP)`, which covers one code page only. Greek on a Western system, Cyrillic,
  and every input method (Chinese, Japanese, Korean) give `?` or nothing.
- **Characters past U+FFFF** (emoji, rarer CJK) arrive as two UTF-16 halves (surrogates). `TextController::handleKeyPress` inserts each
  half as its own `wchar_t`, and Backspace, Delete and the arrows move by one UTF-16 unit, so they can split a character in two.
  Combining marks and emoji sequences (one character on screen, several code points) are split the same way.
- **No placing of the input method's window.** Nothing handles `WM_IME_*`, so the composition and candidate windows appear wherever
  Windows puts them, not at the caret.
- **Labels, buttons, menus and lists draw with Blend2D in one font** (`fill_utf8_text`, controls.cpp), which has no font fallback: a
  character the UI font lacks (CJK in Segoe UI, emoji) draws as an empty box. The text editor lays out with DirectWrite, which does fall
  back.
- **Narrow file names.** curvy's `main(int, char**)` and the `std::ifstream` / `fopen` / `std::filesystem::path(std::string)` calls (about
  37 in curvy's src) use the ANSI code page, so a file whose name is outside it (`日本.svg`) may not open from the command line or a
  stored path. The dialogs already go through UTF-16 (IFileDialog) and UTF-8 (`utf8ToWide`).

Strings themselves are already fine: newui and curvy keep UTF-8 `std::string`, the text editor UTF-16, the clipboard and drag and drop
`CF_UNICODETEXT`.

## 2. The model

- **Every newui window is a Unicode window**, and the message loops are the W forms. `WM_CHAR` then carries UTF-16, the input methods
  work through `DefWindowProcW`, and the code-page workaround in rootview.cpp goes.
- **A key press carries a whole code point** (`keKeyPress`'s `keyCharVal`, an `int` already): rootview joins a surrogate pair before
  sending it, so a control never sees half a character.
- **The text editor moves and deletes by what the reader sees as one character**: DirectWrite's cluster metrics (the layout the editor
  already has) give the boundaries for the caret, Backspace, Delete, selection by word and double-click.
- **The process code page is UTF-8** (an `activeCodePage` entry in the application manifest, Windows 10 1903 and later): every narrow
  string API and the C runtime (`fopen`, `std::ifstream`, `argv`, `std::filesystem::path` from a `std::string`) then take UTF-8, which
  is what newui and curvy hold. The W windows stay: a UTF-8 code page does not make `WM_CHAR` of an ANSI window carry whole characters.
- **Font fallback for Blend2D text**: newui finds, per run of characters, a font that has them (DirectWrite's system font fallback,
  `IDWriteFontFallback::MapCharacters`) and draws each run in its font. The same service later serves curvy's Text node (PI-03).
  The interface is newui's own, so the Mac port (Core Text) and the Linux port (fontconfig) give their own.

## 3. Rules

- No A function and no generic (macro) Win32 call stays in newui's src: the W form by name. A check (a small script in newui `tools/`,
  run by the tests or CI) fails on `RegisterClassExA`, `CreateWindowExA`, `DefWindowProcA`, `GetMessageA`, `SetWindowTextA`, ... and on
  the generic names. `UNICODE` and `_UNICODE` defined **privately** for newui's own sources as a second net (decision 1); newui's public
  headers must not need them.
- Strings at newui's API stay UTF-8 `std::string` (a text control's text is `std::u16string`, TX-10); newui converts to wide text only at the
  Win32 boundary (`utf8ToWide` / `wideToUtf8`).
- Win32 stays inside newui; curvy changes only its manifest, its `main`, and its file opening where needed.
- Keyboard shortcuts keep working as now: they go by virtual key, not by character (check Ctrl+Z, Alt+number pad, the ring keys and
  dead keys on a non-English layout).

## 4. Steps

### TX-05 Unicode windows and whole characters (newui)

- W forms throughout: window classes, `CreateWindowExW`, `DefWindowProcW`, `CallWindowProcW` for any subclassing, `GetMessageW` /
  `PeekMessageW` / `DispatchMessageW` / `TranslateMessage`, `IsDialogMessageW` and `TranslateAcceleratorW` if used,
  `SetWindowTextW` (window titles with any character), `MessageBoxW`, `GetWindowLongPtrW` / `SetWindowLongPtrW`, `OutputDebugStringW`.
- rootview.cpp: drop the `CP_ACP` workaround; join a high and a low surrogate into one code point before `keKeyPress` (a lone half is
  dropped); `WM_SYSCHAR` and `WM_DEADCHAR` checked.
- `TextController`: inserts a code point as one or two UTF-16 units; caret, Backspace, Delete, Shift+arrows, Ctrl+arrows (words),
  double-click and the selection move by clusters (DirectWrite `GetClusterMetrics`, plus Backspace removing one code point of a
  cluster where that is the norm for combining marks, decision 3).
- The check script of section 3; `UNICODE` private to newui (decision 1).
- Tests (newui unittests): `SendMessageW(WM_CHAR)` with Greek, Cyrillic, CJK and a surrogate pair reaches `keKeyPress` as one code point;
  a text field takes `é`, `Ω`, `Ж`, `中`, `😀` and `é` as e + combining accent; Backspace and arrows over them; window title round trip.
  curvy GUI test: type those into a text field and a name field with `SendInput` and `KEYEVENTF_UNICODE` (types any character without
  an input method), check the stored UTF-8.

**As built (2026-12-25).**

- `newui.h`, a public header, defined `UNICODE` and `_UNICODE` itself, so section 1 was wrong on one point: the generic names already
  meant W, and the windows were ANSI through the explicit A calls. The defines are gone from the header; newui, newui_automation, newui_app
  and newui_tests have them privately. curvy builds without them.
- 91 narrow or generic names replaced in 17 source files, the fonts registry, menus, message box, environment and `Bundle`'s paths among them.
  `Bundle` paths are UTF-8 now, and the files newui reads by them open through `utf8ToWide`, so an install folder outside the code page
  works before TX-07.
- The check is `tools/checkWin32Wide.py` (names in `tools/win32WideNames.txt`, from the Windows SDK). newui's build runs it, so curvy's
  does too. `--self-test` checks the check.
- `RootView` joins the two halves of a character; losing the focus forgets a waiting half. A character from U+0080 up carries no key code: an
  injected one's scan code could read as Tab, and the character was swallowed.
- `TextLayoutEngine::nextCluster` / `previousCluster` give the steps from `GetClusterMetrics`. "\r\n" is one step, and a ligature of plain
  letters ("fi") one step per letter, though DirectWrite counts it as one cluster.
- Ctrl+Left and Ctrl+Right moved by one character; they move by words now. Overwrite mode replaces a whole character. A key press that is refused
  (read-only, maximum length) leaves the caret where it was.
- `HistoryTextModel` counts a surrogate pair as one typed character when it joins typing into one undo step.
- A layer's typed name is its `label`; its `name` stays an ASCII identifier made from it ("object" when nothing is left).
- The GUI driver (`newui_guitest`) sends a character past U+FFFF as its two halves.

### TX-06 Input methods at the caret (newui)

- A focused text control tells its root view where its caret is (a small newui API, e.g. `View::textInputRect()`); on
  `WM_IME_STARTCOMPOSITION` and as the caret moves, `ImmSetCompositionWindow` and `ImmSetCandidateWindow` put the input method's windows
  there. The composition stays in the input method's own window (decision 2).
- The font of the composition window follows the control's (`ImmSetCompositionFont`).
- Test: by hand with the Microsoft Pinyin and Japanese input methods (a test can check the rectangles passed to IMM32 but not the
  input method itself); the result arrives as `WM_CHAR` and goes through TX-05.

**As built (2026-12-26).** Decision 2 changed: what is composed is drawn inside the field (the owner, 2026-12-26), because the merge with
`cpptools` brought `TextComposition` (`src/textcomposition.h`), which macOS and Linux already use.

- `src/win32/textinput_win32.{h,cpp}`: `Win32TextInput`, one per `RootView` window, gets each message first. `WM_IME_COMPOSITION` goes into the
  focused text control, underlined, the clause being converted thicker; a whole composition is one undo step. What is chosen is typed
  as key presses, so length limits and events work as for typing. There is no `WM_CHAR` for it.
- The candidate list goes to the caret: `ImmSetCompositionWindow`, `ImmSetCandidateWindow` (beside the line, not over it) and the answer to
  `IMR_QUERYCHARPOSITION`. No `View::textInputRect()` and no composition font were needed.
- A click, or the focus moving, keeps what is composed as typed text and cancels it in the input method.
- The input method is on only while an editable `TextField` or `TextControl` has the focus. Elsewhere (a canvas, a password, a read-only
  text) it is off, so curvy's single-letter shortcuts work with a Chinese or Japanese keyboard selected. A view of an app's own that
  takes text through `onKeyPress` gets no input method, as on Linux.
- With several cursors, only the main one shows what is composed.
- Tests: `unittests/test_textinput_win32.cpp`, without an input method. Reading the text from a real one is checked by hand only.

### TX-07 UTF-8 code page and file names (curvy and newui)

- The application manifest gets `<activeCodePage>UTF-8</activeCodePage>` (curvy.exe, curvyCli.exe, newui's demos and test runners).
- curvy: `main` keeps `char** argv` (UTF-8 now); a check at start that `GetACP()` is 65001, with a message in the log if not (an old
  Windows).
- Audit of the file opening in curvy and newui (`fopen`, streams, `std::filesystem::path` from `std::string`): with the UTF-8 code page
  they are right; any place that converts with `CP_ACP` by hand changes to UTF-8.
- Tests: open, save, autosave, import and export a document named `日本 Ω.curvy` in a folder named `Ж`; the CLI renders it; recent files
  show its name.

**As built (2026-12-25).**

- The manifest is `cmake/utf8CodePage.manifest` in newui, an interface source of the `newui` target: every executable that links newui gets
  it (curvy, curvyCli, curvyTests, newui_tests, the demos and the examples), merged with the Common-Controls one. An app does not add it itself.
- The audit found no conversion with `CP_ACP` left (TX-05 took the last). The narrow openings that were wrong before and are right now:
  jitnodes' files (`fopen` for PNG, streams for EXR, `.geo` and assets, `path::string()`), `main`'s arguments (`--open`, `--run`,
  `--settings`), and the script panel's open, save and file names. `u8path` / `u8string` calls stay: they are right with either code page.
- curvyCli's `wmain` and its conversion are gone: a plain `main`, as in curvy.
- When `GetACP()` is not 65001, newui prints a warning at start, for every application (since CQ-11; before, curvy logged it).
- Python's `open()` without an `encoding` is UTF-8 in curvy's scripts now.
- jitnodesTests and jitnodesStress do not link newui and have no manifest; their file names are ASCII.

### TX-10 curvy on newui's merged main (curvy)

**As built (2026-12-25).** newui's `main` and `cpptools` are one line since `ecab380`; curvy was written against the older `main`.

- newui's text is `std::u16string` (it was `std::wstring`), and so is curvy's: `utf8ToWide` / `wideToUtf8` became `utf8ToUtf16` /
  `utf16ToUtf8` (`include/curvy/base/utf8.h`). The checks in `tools/checkViewOwnership.py` know the new names.
- `lex` and `std::wregex` take wide text only: the Python highlighter and the script editor's regex search convert at those calls
  (`newui::toWideString`, `fromWide`). Offsets are the same on Windows, where `wchar_t` is UTF-16.
- newui's window handles are `NativeWindowHandle` (`void*`). curvy's own Win32 calls convert with `newui::win32::toHWND`
  (`newui/win32/nativehandles.h`). newui's public headers no longer bring in `windows.h`: a file that calls Win32 includes
  `newui/win32/winheaders.h` or `nativehandles.h` itself.

### TX-08 Font fallback for Blend2D text (newui)

- newui `FontFallback`: for a UTF-8 string and a font, the runs and the font face of each (DirectWrite's system fallback on Windows);
  faces loaded once and cached (`BLFontFace` from the font file, as text.cpp already loads files).
- Every Blend2D text drawing and measuring in controls.cpp (labels, buttons, menus, lists, tooltips, the hint bar, tabs) goes through it,
  so measured width and drawn text agree.
- Emoji: colour emoji (Segoe UI Emoji's COLR layers) are not drawn by Blend2D; they draw as their outline in the text colour (decision 4).
- Tests: a label with Latin, Greek, CJK and Arabic measures and draws each run in a face that has its glyphs (no notdef glyph drawn);
  a missing character with no font at all draws one box.

**As built (2026-12-26).**

- newui `font.h`: `fillText`, `textWidth`, `addTextOutlines` and `fontRuns` take a font and a UTF-8 string and use another font for what the
  font lacks. `Font::measureText` measures with them. Text the font has goes straight to Blend2D, as before.
- **Draw text with `newui::fillText` and measure it with `newui::textWidth` or `Font::measureText`, never `BLContext::fill_utf8_text` or a
  `BLGlyphBuffer` of your own**: those draw boxes. newui's controls and all of curvy's own drawing do.
- `src/fontfallback.cpp` has the shared part: it works by whole clusters (an accent or an emoji sequence stays with its base), keeps a word
  in one font while that font has the next character, and caches the font found for each cluster. The system is asked in
  `src/win32/fontfallback_win32.cpp` (DirectWrite, with the user's locale, which picks between Chinese and Japanese shapes),
  `src/linux/fontfallback_linux.cpp` (fontconfig) and `src/apple/fontfallback_apple.cpp` (Core Text).
- Emoji draw as outlines on Windows, in colour on Linux; on macOS they draw as boxes in Blend2D text.
- The text editor (`TextControl`) does its own fallback, as before.
- Tests: newui `unittests/test_fontfallback.cpp`; GUI `tests/gui/test_curvy_unicode.py` (names in Chinese, Japanese and Korean are not
  boxes) and `tests/gui/test_curvy_inputmethod.py` (typing with a real input method; skipped for a language that is not installed).

### TX-20 Emoji in colour, and sequences joined (changes decision 4)

**As built (2026-12-29).**

- Emoji are drawn in colour on Windows too, in everything drawn with `fillText` and in newui's text fields. The painter that Linux had
  is shared now (`src/colorglyphs.cpp`, was `src/linux/colorglyphs_linux.cpp`): HarfBuzz reads the font's colour layers, Blend2D fills
  them. The fill's alpha fades the emoji with its text. Text fields draw through Direct2D, which is told to use colour fonts.
- What is in a colour font is shaped with HarfBuzz, not Blend2D, which left a skin tone (👍🏽) as a square beside the hand.
- `addTextOutlines` and text on the canvas (`shapeLine`) still give outlines.
- Open: a keycap (1️⃣) draws as a digit with a square beside it, as Segoe UI has both characters itself and no other font is looked for.
- macOS: as before, emoji draw as boxes (Apple Color Emoji has only bitmaps, which Blend2D cannot load).

### TX-09 Right-to-left and shaping check (later, decision 5)

- Arabic and Hebrew: the text editor through DirectWrite already shapes and orders; Blend2D labels need bidi order and shaping per run
  (Blend2D shapes with its OpenType support; bidi order from DirectWrite's text analyzer). Planned after the Text node exists, as curvy's
  text needs the same.

## 5. Order

TX-05 → TX-07 (both small and independent of each other) → TX-06 → TX-08. TX-09 later with text (PI-03). TX-05 and TX-07 make typing and
file names work; TX-06 makes Chinese and Japanese pleasant; TX-08 makes every character visible in the UI.

## 6. Decisions (owner, 2026-12-25: all as recommended)

1. **`UNICODE` and `_UNICODE` defined privately for newui's sources** as well as W calls by name: the compiler then rejects any narrow
   string passed to a generic call, and the generic names cannot fall back to A. Not in the public headers, so apps are not forced.
   Recommended: yes, both.
2. **Input methods in their own window at the caret (IMM32) rather than drawing the composition inline** in the field (TSF or IMM32
   `GCS_COMPSTR` drawn by newui). Inline is nicer and a lot more work; it can come later. Recommended: own window at the caret.
   **Changed 2026-12-26: inline**, as on macOS and Linux (TX-06, As built).
3. **Caret and deletion by clusters** (DirectWrite), with Backspace taking one code point of a combining sequence (as Windows' own edit
   controls do) and the whole of an emoji sequence. Recommended: yes.
4. **Colour emoji drawn as outlines** in the text colour for now; Blend2D draws no colour fonts. Recommended: outlines.
   **Changed 2026-12-29: in colour** (TX-20, section 4); text on the canvas stays outlines.
5. **Right-to-left later** (TX-09), with the Text node. Recommended: later.
6. **The UTF-8 code page by manifest** rather than converting every narrow path by hand (`std::filesystem::u8path`, `_wfopen`). Needs
   Windows 10 1903 or later (2019); curvy runs on Windows 11. Recommended: the manifest.

## 7. Not in this plan

curvy's Text node and text tool (PI-03), fonts in documents (embedding, missing fonts), spell checking, the Mac and Linux ports' own
input (they will need their own versions of TX-05 to TX-08 behind the same newui interfaces).

## 8. Tracker

- TX-05 (existing row): rename to "Unicode windows and message loops in newui; whole characters in key presses and the text editor";
  priority Medium (it blocks the Text work).
- New: TX-06 input methods at the caret; TX-07 UTF-8 code page and file names; TX-08 font fallback for Blend2D text; TX-09 right-to-left
  and shaping in labels (later). Ids checked with `nextId` on 2026-12-25 (TX-06 is next).
