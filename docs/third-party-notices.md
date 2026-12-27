# Third-party notices

What `curvy.exe` and `curvyCli.exe` are built with, and what the installed folder bundles beside them. The licence texts are in this `licenses`
folder.

## Python scripting

| Component | Version | Licence | File |
|---|---|---|---|
| CPython (embedded interpreter, standard library; `3rdparty/python`) | 3.13.18 | Python Software Foundation License | `python-LICENSE.txt` |
| NumPy (read-only views of geometry attributes) | 2.5.5 | BSD-3-Clause, plus the licences of the libraries it bundles (OpenBLAS and others, listed inside the file and in `python/Lib/site-packages/numpy-2.5.5.dist-info/licenses`) | `numpy-LICENSE.txt` |
| pybind11 (the C++/Python binding; compiled into `curvy.exe`; `3rdparty/pybind11`) | 3.1.0 | BSD-3-Clause | `pybind11-LICENSE.txt` |

## Libraries of newui and jitnodes

Compiled into both programs.

| Component | Version | Licence | File |
|---|---|---|---|
| tinyexr (OpenEXR reading and writing for the Image Out node; compiled into `curvy.exe`; `3rdparty/jitnodes/3rdparty/tinyexr`) | 1.0.12 | BSD-3-Clause (it contains some code from OpenEXR, also BSD-3-Clause) | `tinyexr-LICENSE.txt` |
| miniz (the deflate tinyexr uses; same folder; one change for C++, marked in `miniz.c`) | 11.0.2 as bundled by tinyexr | Public domain (Unlicense text at the end of `miniz.c`) | none needed |
| pocketfft (the Fourier transform of a camera's depth of field; compiled into `curvy.exe`; `3rdparty/jitnodes/3rdparty/pocketfft`) | `cpp` branch, commit 2b80f5e (2026-12-01) | BSD-3-Clause | `pocketfft-LICENSE.txt` |
| Blend2D (2D drawing; `3rdparty/newui/3rdparty/blend2d`) | 0.21.2, commit 6dbc2cef | Zlib | `blend2d-LICENSE.txt` |
| AsmJit (the machine code Blend2D and jitnodes generate; `3rdparty/newui/3rdparty/asmjit`, and the same version in `3rdparty/jitnodes/3rdparty/asmjit`, not used when curvy is built) | 1.21.0, commit 0bd5787b | Zlib | `asmjit-LICENSE.txt` |
| HarfBuzz (text shaping, variable fonts; `3rdparty/newui/3rdparty/harfbuzz`) | 15.2.0 | "Old MIT" | `harfbuzz-LICENSE.txt` |
| SheenBidi (right-to-left text; `3rdparty/newui/3rdparty/sheenbidi`) | 3.1.0, commit ad1e91b | Apache-2.0 | `sheenbidi-LICENSE.txt`, `sheenbidi-NOTICE.txt` |
| libunibreak (where lines and words may break; `3rdparty/newui/3rdparty/libunibreak`) | 8.0.1 | Zlib | `libunibreak-LICENSE.txt` |
| svgandme (SVG reading; `3rdparty/newui/3rdparty/svgandme`; its `core_utf8.h` is based on the UTF-8 decoder of Bjoern Hoehrmann, copyright 2008-2009, http://bjoern.hoehrmann.de/utf-8/decoder/dfa/) | commit 2bacca9c | MIT | `svgandme-LICENSE.txt` |
| json5 (JSON5 reading and writing, by P-i-N; patched; `3rdparty/newui/3rdparty/json5`, and a copy in `3rdparty/jitnodes/3rdparty/json5`, not used when curvy is built) | none stated | MIT | `json5-LICENSE.txt` |
| zlib (compression; `3rdparty/newui/3rdparty/zlib`) | 1.3.1 | Zlib | `zlib-LICENSE.txt` |
| WIL, the Windows Implementation Libraries (headers only, Windows builds; `3rdparty/newui/3rdparty/wil`) | 1.0.260126.7 | MIT | `wil-LICENSE.txt`, `wil-NOTICES.txt` |

## In newui's folder, not in the Windows programs

| Component | Version | Licence | Used for |
|---|---|---|---|
| Selawik (fonts; `3rdparty/newui/3rdparty/selawik`) | 1.01 | SIL OFL 1.1 | Linux builds: compiled in, `selawik-LICENSE.txt` is installed there |
| wayland-protocols (`3rdparty/newui/3rdparty/wayland-protocols`) | 1.45 | MIT, the text is in each file | Linux builds |
| volk (`3rdparty/newui/3rdparty/volk`) | header version 370 | MIT, `LICENSE.md` in the folder | newui's Vulkan demo on Linux only, no part of curvy |
| Vulkan headers (`3rdparty/newui/3rdparty/vulkan-headers`) | header version 370 | Apache-2.0 or MIT, `LICENSE.md` in the folder | the same demo, no part of curvy |

`3rdparty/lex` is our own code. GoogleTest is only in the test programs. `ThirdPartyNoticesTest` fails when a folder is missing here, or when
a licence file named here is not installed by `cmake/python.cmake`.

To address later (flagged 2026-11-16):
- Our own code (curvy, newui, jitnodes, lex) has no licence yet. Choose one before any public release.
- The Microsoft Visual C++ runtime DLLs next to `curvy.exe` (`concrt140`, `msvcp140*`, `vcruntime140*`) come from `VC\Redist\MSVC\<version>\x64\
  Microsoft.VC145.CRT`. The Visual Studio 2026 "Distributable Code" list allows redistributing any file under `VC\redist` except the
  `debug_nonredist` folders, unmodified, provided the person shipping holds a valid Visual Studio licence whose terms allow it (Community
  included, subject to its eligibility limits: check them against how curvy is distributed). Release builds only; never copy the debug runtime.
  They are shipped by the CMake install step (`InstallRequiredSystemLibraries`), so no extra file is needed; keep it that way.
- NumPy's `numpy.libs` holds OpenBLAS (BSD-3-Clause, LAPACK under BSD-3-Clause-Open-MPI, a statically linked GCC runtime under GPL-3.0 with the
  GCC Runtime Library Exception) and a renamed copy of Microsoft's `msvcp140.dll`. `numpy-LICENSE.txt` already carries all of those texts, which is
  what the licences require; keep that file with the install and mention OpenBLAS in the table above.
- The icons in `Resources/icons` and the other mockup-derived artwork were generated for this project (by Claude, in the mockup sessions), so they
  need no third-party notice.

When a version changes, update its row; for NumPy also the `numpy-<version>.dist-info` path in
`curvyInstallPython()` in `cmake/python.cmake`.
