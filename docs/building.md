# Building curvy

The everyday build is in `CLAUDE.md`: preset `x64-release`, from a Visual Studio developer prompt. It uses the Blend2D vendored in newui, which
draws in 8 bits.

## With the float renderer

The float renderer (`docs/image-effects-plan.md`, EX-34) needs a Blend2D that has the pixel format `BL_FORMAT_PRGB128F`: the owner's
`blend2d_gpu_port`, branch `master`. It asks for a newer AsmJit than newui vendors: a clone at commit `c5e044a`.

Both folders are chosen in `CMakeUserPresets.json` beside `CMakePresets.json`. Git ignores the file, so each machine has its own:

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "x64-release-float",
      "inherits": "x64-release",
      "cacheVariables": {
        "NEWUI_BLEND2D_DIR": "D:/code/blend2d_gpu_port",
        "NEWUI_ASMJIT_DIR": "D:/code/asmjit"
      }
    }
  ],
  "buildPresets": [
    { "name": "x64-release-float", "configurePreset": "x64-release-float" }
  ]
}
```

```
cmake --preset x64-release-float
cmake --build --preset x64-release-float
python tools/runTests.py --all --exe out/build/x64-release-float/curvyTests.exe
```

- The build folder is `out/build/x64-release-float`; the vendored build in `out/build/x64-release` is not touched.
- Configuring says `newui: Blend2D from D:/code/blend2d_gpu_port (external), float pixels`. Without "float pixels" the float renderer is not in.
- `NEWUI_BLEND2D_FLOAT` is then 1 for newui and everything that links it. Code that names the float format goes inside
  `#ifdef NEWUI_BLEND2D_FLOAT`; the rest asks `RenderNode::drawsFloat()`.
- The other Blend2D must carry newui's PNG checksum fix (newui's README, "Using another Blend2D"). The fork has it since its `07da204`.
- newui stays C++17, although the fork and this AsmJit ask for C++20 of whoever links them: newui's `CMakeLists.txt` takes that request away.

A change to drawing is built and tested both ways: the vendored build has no float settings and must go on working.
