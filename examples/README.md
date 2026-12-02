# Examples

Programs built on the public `v2redux::Player` API (`src/v2redux.h`). They are
not part of the library and sit outside its determinism contract.

## v2play

A real-time player/visualizer: sokol_audio output, oscilloscope, log-frequency
spectrum, per-channel VU/polyphony strip, mute/solo, seeking, and a line of text at
the top showing which engine era was chosen and why. Source in
[`v2play/`](v2play/); sokol headers are vendored in `../third_party/sokol/`.

Built by default as `build/v2play` (Linux needs OpenGL, X11 + Xi/Xcursor and
ALSA dev packages; otherwise it is skipped with a warning):

```sh
cmake -S . -B build && cmake --build build -j
build/v2play corpus/embedded/candytron.v2m [--era N]
```

CMake options:

- `-DV2_BUILD_PLAYER=OFF` skips the example.
- `-DV2_EMBED_SONG=path/to/song.v2m` bakes a song into the exe so it plays with
  no file argument.
- `-DV2_WIN_GL=ON` (Windows) uses OpenGL instead of D3D11 (e.g. under Wine).

Windows cross-build: see `cmake/toolchain-mingw64.cmake`.
