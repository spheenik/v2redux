# Reference

API contracts in short form. `src/v2redux.h` and `src/v2eras.h` are the source
of truth. Terms (era, delta, host CW, oracle) are defined in the
[glossary](ACCURACY.md#glossary). Fidelity results are in
[`ACCURACY.md`](ACCURACY.md#status).

## Player

```cpp
#include "v2redux.h"
using namespace v2redux;

Player p;
Result r = p.open(data, length);   // OK, BadFile, UnsupportedVersion or FpEnvBroken
p.play();                          // from the start, full synth reset
float buf[2 * 4096];
while (p.isPlaying())
    p.render(buf, 4096);           // interleaved stereo float32, 44100 Hz
```

- One song per `Player`. Players share no state, so separate instances may run
  on separate threads. Do not call one player from two threads at once.
- `open()` copies the data. `fileVersion()` is the detected format version
  (0 to 6, -1 before any detection), also after a failed `UnsupportedVersion`.
- `render()` writes silence if nothing is open or `play()` has not been called.
  It is chunk-size invariant (any split of N frames gives the same bits) and
  never allocates. Non-finite samples are replaced by `0.0f`.
- `setSeed(seed)` replaces the original's `rdtsc` seeding of the noise,
  sample-and-hold and distortion. Default 0. Takes effect at the next `play()`.
- `lengthMs()` is the loop point: the time of the last sequence event. It is
  computed by `open()`, so it is a cheap read; 0 if nothing is open. It does not
  include the ring-out after the loop point.
- `canonicalData(&len)` returns the opened song as a format-v6 buffer. It is
  valid until the next `open()` or the destruction of the player.
- `fpEnvironmentOk()` checks that subnormals are not flushed. `open()` runs it
  and returns `FpEnvBroken` on failure.

### Song end

`setSongEnd(mode, maxTailMs = 15000)` takes effect at the next `render()`.

- `SongEnd::AtLoopPoint` (default): `isPlaying()` turns false at the loop point.
  Reverb tails and notes that are never released are cut.
- `SongEnd::AfterTail`: `render()` continues past the loop point.
  `isPlaying()` stays true until the stereo peak has been below -60 dBFS for
  500 ms, or until `maxTailMs` after the loop point. The last
  min(`maxTailMs`, 2000) ms before that cap fade out linearly. After the end,
  `render()` writes silence. `maxTailMs == 0` behaves like `AtLoopPoint`.
  `play(fromMs)` at or after loop point + `maxTailMs` ends at once.

### Monitors

These do not change the rendered output. Muting is the one control that does
change what is mixed.

- `setChannelMask(mask)`: bit n set = channel n audible. A muted channel still
  renders, so unmuting is in phase; it just feeds no output bus.
- `getChannelLevels(float[16])`: peak per channel since the last call, then
  cleared. `getChannelPoly(int[16])` and `getChannelNoteOns(uint32_t[16])` give
  active voices and note-on counters.
- `setChannelScopeCallback(cb, user)`: called from inside `render()` on the
  render thread, in sample lockstep with the master output. `chStereo[ch]`
  points to `nframes` interleaved L/R floats, or is `nullptr` for a silent
  channel; all entries are `nullptr` when nothing is open, before `play()`, and
  after the `AfterTail` end. The signal is each channel after its channel FX and
  volume, before the reverb and delay sends and the master chain. The callback
  must not call a `Player` mutator. Set it while idle or from the render thread.

## Era resolution

`open(data, len, era = Era::Auto())` picks the era in this order:

1. An explicit `era` argument (an `eras::` profile, `Era::v(n)` or either with
   `.with(...)` overrides) is used as given. Its base version must be inside the
   compiled range (`V2_VER_MIN` to `V2_VER_MAX`).
2. `Era::Auto()` hashes the song bytes up to the end of the patch block
   (`sha256_nospeech`) and looks the hash up in the table in `src/v2eradb.h`.
   A hit gives the demo's era, its host CW (`hostFpu`) and, for 12dolls, its
   Ronan shape.
3. No hit: v5 files get `eras::kkrieger2004`, every other version `Era::v(n)`.

On an Auto era, a non-default `hostFpu` or `ronanShape` set by the caller wins
over the table. To turn the table off for a song, pass an explicit era.
`open(data, len, int)` is kept for old callers: -1 is Auto, 0 to 6 is `Era::v(n)`.

After `open()`: `era()` is the resolved era, `eraSource()` is `Explicit`,
`Table` or `VersionDefault`, and `eraLabel()` is the table entry's label (only
for `Table`, else `nullptr`). `eraProfileName(era)` returns the catalog name the
era equals (ignoring `hostFpu`), else `"custom"`. `hostFpuName()` and
`renderFpuName()` name the FPU modes.

### Catalog

| profile | meaning |
| --- | --- |
| `fr08`, `flybye`, `fr014`, `fr019`, `candytron` | `Era::v(0)`, `v(1)`, `v(3)`, `v(4)`, `v(5)` |
| `kkrieger2004` | v5 file on the 2004 engine (polynomial sine, fastatan, folded bitcrusher, no channel-15 hi-cut) |
| `werkkzeug1` | `kkrieger2004` without the voice Note mod source, `renderFpu = PC64_CHOP` ([details](ACCURACY.md#render-time-chop)) |
| `werkkzeug3` | v6 file on an intermediate engine: 32 voices, no Moog filter, no DC filters, `rdtsc` seeds |
| `release2004` | `Era::v(6)`, the public `synth.asm` |

Entries are `constexpr`; every behavior gate folds at compile time. Each
behavior is a row in the delta ledger in `src/v2eras.h`.

### Host and render FPU

`Era::withHostFpu(HostFpu)` sets the x87 control word of the demo host, which
the set-time code (`synthInit`, global reverb, delay and compressor setup) ran
under. Modes: `HOSTFPU_DEFAULT`, `PC24_NEAREST`, `PC24_DOWN`, `PC53_CHOP`,
`PC53_NEAREST`. It applies at 44100 Hz only. Per-demo values are in
[`oracle/README.md`](../oracle/README.md#host-x87-control-word); background in
[`ACCURACY.md`](ACCURACY.md#host-control-word).

`Era::withRenderFpu(RenderFpu)` sets the control word of the render entry
points: `PC24_NEAREST` (default), `PC24_CHOP`, `PC64_CHOP`. A `PC64_CHOP`
request on an era other than `werkkzeug1` renders as `PC24_CHOP`
(`effectiveRenderFpu()`).

## v2dump

```sh
v2dump <in.v2m> <out.{wav,f32}> [secs|auto] [chunk]
```

Renders offline. With `secs` omitted or `auto`, it renders the song plus the
tail until about 1 s below -90 dBFS and trims the silence. With a number it
renders exactly that many seconds. `.wav` is float32 stereo; other extensions
get the same samples raw.

## Determinism contract

Same file, seed, era and compiled version range give the same float32 bits on
any conforming host. The audio path uses `float` arithmetic matching the x87
at 24-bit precision, and its own transcendentals in `src/v2math.h`. The build
needs:

| setting | requirement | reason |
| --- | --- | --- |
| `-ffast-math`, `/fp:fast` | never | flushes subnormals and reassociates |
| `-ffp-contract=off` | always | an FMA skips a rounding step |
| SSE2 on 32-bit x86 | forced | x87 excess precision changes bits |
| optimisation level | any | output must not depend on it |

`CMakeLists.txt` sets these. Coding rules are in [`CONVENTIONS.md`](CONVENTIONS.md).

## Tests

`ctest --test-dir build` runs:

| test | checks |
| --- | --- |
| `mathcheck` | the project's transcendentals against the real x87 sequences (x86 only) |
| `tablecheck` | per-version parameter tables against the original `sounddef.h` |
| `hostfpucheck` | the host-FPU modes change only the global FX instances, and only inside their domain |
| `renderfpucheck` | the effective render control word matches the rows the instance executes, also in reduced-range builds |
| `twoinstance` | two concurrent players are independent; render before open is silent |
| `songend` | `AtLoopPoint` and `AfterTail` end behavior, fade, chunk invariance |
| `forcecheck` | explicit era and forced-version resolution, rejection of out-of-range versions |
| `eracheck` | SHA-256 self-check, the `Era::Auto()` table, `werkkzeug1` and `werkkzeug3` resolution |
| `scopecheck` | scope callback lockstep and determinism, `canonicalData()` |
| `corpus_hashes` | renders the corpus and compares SHA-256 with `test/baselines.sha256` (determinism only) |
| `fidelity` | `fidelity/sweep.py` against the oracles; registered only when the oracle binaries exist ([setup](../fidelity/README.md)) |

`loadcheck` is built but not registered, and `mutecheck.cpp` is not built.
