# V2 Redux — technical reference

The detailed companion to the [README](../README.md): the C++ API, the version
& era support model, the determinism contract, the measured fidelity (ε), and
the test suite. For the *why* and the per-song forensic detail, see
[`ACCURACY.md`](ACCURACY.md).

## API

The public interface is `v2redux.h` (namespace `v2redux`). One song per
`Player`; instances are independent and may run concurrently.

```cpp
#include "v2redux.h"
using namespace v2redux;

Player p;
Result r = p.open(data, length);          // detect version, canonicalize, prepare
if (r != Result::OK) { /* BadFile | UnsupportedVersion | FpEnvBroken */ }
int v = p.fileVersion();                   // detected format version 0..6
Era e = p.era();                           // resolved engine identity
EraSource src = p.eraSource();             // Explicit | Table | VersionDefault
const char *lab = p.eraLabel();            // table entry label, else nullptr
const char *prof = eraProfileName(e);      // "kkrieger2004", "candytron", ...
const char *fpu = hostFpuName(e.hostFpu);  // "PC24 round-down (CW 0x143f)", ...

p.setSeed(0);                              // deterministic default (replaces rdtsc)
p.play();                                  // from the start (full synth reset)

float buf[2 * 4096];
while (p.isPlaying()) {
    p.render(buf, 4096);                   // interleaved stereo f32 @ 44100 Hz
    // ... consume buf ...                 // chunk size is irrelevant to the bits
}
```

Key contracts:
- `lengthMs()` is the song's **loop point**: the time of the last sequence
  event, where `isPlaying()` goes false by default. It is computed once by
  `open()` and cached, so it is a side-effect-free read (safe at any time, also
  during playback or from another thread; 0 if nothing is open). It does not
  include the ring-out after the loop point.
- `setSongEnd(mode, maxTailMs = 15000)` selects what the end means:
  - `SongEnd::AtLoopPoint` (default) — `isPlaying()` goes false at the loop
    point. Reverb/release tails are still ringing (-3..-35 dB in the last 100 ms before the loop point, measured over the 69-file audit of 2026-12-03), and
    a few songs (e.g. kkrieger) end with notes that are never released and
    drone on; a host that stops on `isPlaying() == false` cuts both hard.
  - `SongEnd::AfterTail` — after the loop point `render()` keeps going and
    `isPlaying()` stays true until the stereo peak has been below -60 dBFS for
    500 ms, or `maxTailMs` after the loop point. The last
    min(`maxTailMs`, 2000 ms) before the cap are a linear fade-out for as long
    as the tail has not ended yet, so a capped end is never a hard cut for
    `maxTailMs >= 2000`. `maxTailMs == 0` ends at the loop point (like
    `AtLoopPoint`); with 0 < `maxTailMs` < 2000 the fade covers the whole tail.
    The budget counts from the loop point: `play(fromMs)` at or after loop
    point + `maxTailMs` ends immediately. Afterwards
    `render()` outputs silence. The actual end is only known while rendering
    (it is not part of `lengthMs()`). Chunk-size invariant and allocation-free
    like the default mode; `play()` resets the tail state.
- `render()` is **chunk-size invariant** — any partition of N frames yields
  identical bits — and never allocates. Its output is always finite: any NaN/Inf
  sample the (faithful) synth core produces is replaced by `0.0f`, and
  `AfterTail`'s quiet detection counts it as silence.
- `setSeed()` replaces the historical `rdtsc` noise / S&H / distortion seeding;
  `0` is the reference seed (matches the pinned-rdtsc oracle convention).
- `open(data, len, era)` — the optional third argument is the **engine
  identity** (`Era`, see `v2eras.h`). The format version is a lossy proxy for
  the build that rendered a song (the score, not the orchestra); a few
  behaviours flip mid-version on a build-date timeline the format can't see.
  - `Era::Auto()` (default) — resolves automatically via the built-in
    `sha256_nospeech` exception table (`v2eradb.h`, covering pre-2004 `v5`
    `candytron` releases and `v6` `werkkzeug3` hybrids) and detected format
    version (defaulting `v5` to `eras::kkrieger2004` and `v6` to
    `eras::release2004`). Entries for the traced corpus demos (fr08, flybye,
    fr014, fr019, candytron, kkrieger) also carry that demo's host x87 mode
    (`hostFpu`, below), so plain `Era::Auto()` picks it up. A caller-supplied
    non-default `hostFpu` on the Auto era wins; to force default math on a
    traced song, pass an explicit era (e.g. `Era::v(n)` or `eras::xxx`).
  - `eras::xxx` — a named build profile overriding auto resolution, e.g.
    `eras::kkrieger2004` (format-v5 file on a 2004 fastsin/fastatan engine) or
    `eras::werkkzeug3` (format-v6 hybrid with `POLY=32`, no Moog/DCF, `rdtsc`
    seeds, OSC-only keysync, and no SVF `-fcdcoffset` undo). Each catalog entry
    is one disassembled binary.
  - `Era::v(n)` / `.with(DELTA_X, Era::New)` — a raw version baseline or a
    refined research override. The resolved base must lie in the compiled range.
  - A back-compat `open(data, len, int)` overload remains (`-1` == Auto,
    `0..6` == `Era::v(n)`).
  - **Reporting what was chosen** (display only): `Player::eraSource()` says how
    the era came about (`EraSource::Explicit` = caller passed one,
    `Table` = `Era::Auto()` hit the exception table, `VersionDefault` = Auto
    fell back to the format-version default). `Player::eraLabel()` is the
    matched table entry's short label (e.g. `"kkrieger (2004 beta)"`), `nullptr`
    unless `Table`. `eraProfileName(era)` (`v2eras.h`) names the `eras::`
    catalog profile the era equals ignoring `hostFpu`, else `"custom"`; because
    `fr08/flybye/fr014/fr019/candytron/release2004` are plain `Era::v(0/1/3/4/5/6)`,
    `Era::v(5)` reports `"candytron"` and `Era::v(6)` `"release2004"` (fixed
    lookup order, `kkrieger2004`/`werkkzeug1`/`werkkzeug3` first). `hostFpuName(mode)` names
    the host x87 mode with its traced control word; `renderFpuName(mode)` the render-time one
    (`Era::renderFpu`, `withRenderFpu`: `PC24_NEAREST` default, `PC24_CHOP` 0x0c3f,
    `PC64_CHOP` 0x0f3f = `eras::werkkzeug1`; `Auto` keeps a non-default caller value; a PC64_CHOP request on any other era renders as `PC24_CHOP`, see `effectiveRenderFpu()` and ACCURACY.md#render-time-chop; reduced single-version builds never take the PC64 xr paths, the gate uses the instance's own `old()`).
- Display-only monitors / inspection (outside the determinism contract; zero
  impact on reference render output):
  - `setChannelScopeCallback(cb, user)` — per-channel stereo scope tap, fired
    synchronously from `render()` in exact sample lockstep (the frames
    delivered during one `render()` sum to the frames requested; v0 and v1–v6;
    zero overhead when unset). Signal: each channel after its channel FX
    (boost/dist/chorus/comp) and channel volume, *before* the reverb/delay
    sends and the master chain (DCF, low/high cut, compressor, whose lookahead
    delays the master relative to the scope). The channel's own AuxA/B receive
    is already mixed in. Muting a channel does not change its own scope
    (muted channels still deliver, like `getChannelLevels`), but its aux sends
    no longer reach other channels, so their scopes can change. Not affected
    by the `AfterTail` fade (master only). `chStereo[ch]` is `nullptr` when
    channel `ch` is off; *all* channels are `nullptr` when nothing is open,
    before `play()`, and in every `render()` call after the `AfterTail` tail
    has ended (in the call where it ends, scope still delivers real data to the
    end of the chunk, so that call is chunk-size dependent). Contract: runs on
    the thread calling `render()`; the callback must not call any `Player`
    mutator (`open`, `play`, `setSongEnd`, `setChannelMask`,
    `setChannelScopeCallback`, ...); the setter must not race `render()` (call
    it from the render thread or while idle). Attaching mid-play leaves the
    first partial internal frame (< 128 samples at 44.1 kHz; none for v0) null.
  - `canonicalData(&len)` — read-only pointer to the opened song's canonical
    v6 V2M buffer (upgraded on `open()` from any format v0–v6); valid until
    the next `open()` or destruction, `nullptr` when nothing is open.

### `v2dump` CLI

```sh
v2dump <in.v2m> <out.{wav,f32}> [secs] [chunk]
```

`.wav` is an IEEE-float32 RIFF whose payload is bit-identical to the raw `.f32`
compare format. With `secs` omitted (or `auto`) it renders the whole song plus
the reverb/delay tail rung out to ~−90 dBFS and trimmed; a fixed `secs` is the
deterministic A/B mode. (MP3 is out of scope — pipe to an external encoder.)

## Version & era support

The loader detects the format version by structural fingerprint, parses that
version's layout, and canonicalises value-preservingly to the v6 *layout* as
its internal representation — while the engine switches behaviour on the
**detected source version**, not v6. Era thresholds live in `v2eras.h`.

Every era below was validated by carving the song from its demo binary and
rendering it through *that binary's own engine* (the "oracle"), then matching
the player sample-for-sample. There are **no converted files** anywhere in the
validation — ground truth is always the genuine embedded song at its native era.

| version | reference binary | fidelity |
| --- | --- | --- |
| **v0** | fr-08 *.the .product* (2000) | **whole-song bit-exact in this port** (max\|d\| = 0 over the whole 661 s song; 6.1e-7 before the single-rounding fix, ACCURACY.md#single-rounding) |
| **v1** | *flybye* (2001) | max\|d\| = 0 over the full song vs the oracle under the host control word (4.5e-5 before the single-rounding fix, ACCURACY.md#single-rounding) |
| v2 | — | no period binary *or file* exists anywhere; renders deterministically at native-era behaviour, but era-correctness is **unprovable** until a v2 file surfaces (the farbomat lead carved as v3 — see ACCURACY.md#known-limits) |
| **v3** | fr-014 *mark & sweep* (2001); also fr-022 party, *farbomat* | oracle-proven; whole song max\|d\| = 0 (was corr 0.99989 / 1.46e-5 before ACCURACY.md#single-rounding) |
| **v4** | fr-019 *poem to a horse* (2002) | oracle-proven; bit-exact to 392 s; denormal-tail residual max\|d\| 2.59e-40 (ACCURACY.md#fr019-denormal-tail), was 8.3e-5 before the single-rounding fix |
| **v5** | *candytron* (2003) + fr-024 / fr-029 / *.kkrieger* | candytron and .kkrieger whole song **bit-exact** (incl. Ronan, ACCURACY.md#ronan, ACCURACY.md#single-rounding); fr-024/fr-029 ε-floor |
| **v6** | *synth.asm* (2004) | **bit-exact** (max\|d\| = 0) |

`v2` is the only gap, and an external one: no v2-format demo binary is known to
exist to serve as an oracle. See [`ACCURACY.md`](ACCURACY.md#known-limits).

### Era model

Most behaviours key off the format version directly. A few flip on the engine
*build date* within a single format version — the format can't express which
build wrote a file, so the caller supplies it via `Era`:

- **`Era::Auto()`** (default) hashes raw song bytes up to the end of the patch
  block (`sha256_nospeech`) against the built-in exception table (`v2eradb.h`)
  to identify early `v5` `eras::candytron` releases and `v6` `eras::werkkzeug3`
  hybrids; unmatched `v5` songs default to `eras::kkrieger2004` and all other
  versions resolve to `Era::v(detectedVersion)`.
- **`eras::` catalog** entries pin known straddlers:
  - `eras::kkrieger2004`: format-v5 file on a 2004+ engine (polynomial sine/FM,
    fastatan, folded crusher, no CC6 hicut, while keeping v5's no-DC-offset,
    32-voice pool, and channel-mod source filter).
  - `eras::werkkzeug1`: `kkrieger2004` minus the voice **Note** mod source
    (`DELTA_NO_MODSRC_NOTE` Old: mod sources 8..15 alias AmpEG/EG2/LFO1/LFO2 by
    `src & 3`). Werkkzeug1 v1200 player runtime (Quite *ino*, DiHALT 2010). Its
    render entries run PC64+chop, so the profile carries
    `renderFpu = RENDERFPU_PC64_CHOP` (bit-exact on x86 GCC/Clang via `long double`,
    max|d| 4.3e-7 on ino elsewhere; ACCURACY.md#render-time-chop).
  - `eras::werkkzeug3`: format-v6 hybrid (*fr-048*, *fr-052*, *ELEKTROSPACK*,
    *Short Stuff*) with AuxA/B, fastsin/fastatan, and 14 `fcdcoffset` sites,
    but `POLY=32`, no Moog ladder, no voice/chan/master DCF, `rdtsc` seeds,
    OSC-only keysync, and no SVF `-fcdcoffset` undo (compose with
    `.with(DELTA_NO_RONAN_CHANNEL, Era::Old)` for no-Ronan builds).
- **`Era::hostFpu` / `Era::withHostFpu(HostFpu)`** (chainable, not a DELTA
  row) models the x87 control word the *demo host* ran under while computing
  setup-time values (`synthInit` constants and the global reverb / mod-delay /
  sum-compressor sets). Modes:
  - `HOSTFPU_DEFAULT` -- today's math (byte-identical to before).
  - `HOSTFPU_PC24_NEAREST` (CW 0x007f; fr08, fr019) -- default math already
    matches except the global reverb gains, computed as if
    `DELTA_RVB_E_FULLPREC` were New.
  - `HOSTFPU_PC24_DOWN` (CW 0x143f; candytron, kkrieger) -- table overrides.
  - `HOSTFPU_PC53_CHOP` (CW 0x1e3f; flybye, fr014) -- table overrides.
  - `HOSTFPU_PC53_NEAREST` (CW 0x027f; 12dolls) -- table overrides (Win32 default).

  Domain: 44100 Hz only; `PC24_DOWN` and `PC53_NEAREST` apply to v5 code, `PC53_CHOP` to
  pre-v5 code; the tables touch the *global* FX instances only (per-channel
  chorus/comp are unchanged). Outside the domain the engine falls back to
  default math. No `eras::` profile sets `hostFpu`; it comes from the
  `Era::Auto()` hash DB (traced corpus demos) or from the caller. Under `Auto`,
  an explicit non-default caller `hostFpu` overrides the DB's mode. See
  ACCURACY.md#host-control-word.
- Each `eras::` entry is `constexpr` (two 32-bit masks) and folds every era gate
  at compile time.

## Determinism contract

Identical float32 output, bit-for-bit, across compilers, optimisation levels,
and CPU architectures (verified equal on **x86_64 and aarch64**, whole corpus).
This is enforced two ways:

1. **No approximating libm in the audio path.** All transcendentals
   (`sin`/`cos`/`exp`/`log`/`atan`/`pow`) are the engine's own polynomial
   kernels in `v2math.h`, reproducing the original x87 `PC=24` rounding
   op-for-op. The only `<math.h>` used is the IEEE *correctly-rounded / exact*
   subset (`sqrt`, `fabs`, `ldexp`, `frexp`, `fmod`, `trunc`, `lrint`) — bit-
   identical on every conforming architecture by definition.
2. **Build flags** (pinned by `CMakeLists.txt` per compiler — the float
   arithmetic *is* the spec; flags that change rounding change the bits):

   | flag | requirement | why |
   | --- | --- | --- |
   | `-ffast-math` / `/fp:fast` | **never** | enables FTZ/DAZ → flushes subnormals → breaks v0 envelope semantics; also relaxes rounding |
   | `-ffp-contract=off` / `/fp:precise` | **always** | FMA contraction skips a rounding step → different bits |
   | FTZ/DAZ (any source) | **off** | subnormal arithmetic must round normally; `open()` self-checks this and returns `FpEnvBroken` otherwise |
   | SSE2, never x87 | **forced** | 32-bit builds default to x87 80-bit; `/arch:SSE2` (MSVC) / `-msse2 -mfpmath=sse` (GCC/Clang) keep the bits equal to the 64-bit / NEON path |
   | `-O0` vs `-O2` | either | optimisation level must not change output (verified bit-identical) |

## ε — measured fidelity

ε is the residual between the player and the genuine period binary. It is a
fixed, measured quantity — the documented native-polynomial-vs-x87
transcendental-tie class (a 1-ULP `fsin`/`fpatan` tie nudging a keysync=0
oscillator phase late in a song), **not drift**. Several eras have no ε at all.

| reference | window | result |
| --- | --- | --- |
| **v0** fr-08 vs the year-2000 binary | whole song (661 s) | **bit-exact**, max\|d\| = 0 (this port, after ACCURACY.md#single-rounding) |
| **v1** *flybye* vs the 2001 binary | whole song | max\|d\| = 0 (was 4.5e-5, ~1.5e-4 before that) |
| **v3** fr-014 vs *mark & sweep* | whole song | max\|d\| = 0 (was 1.46e-5 before ACCURACY.md#single-rounding) |
| **v4** fr-019 vs *poem to a horse* | render to 700 s | bit-exact to 392 s; denormal-tail residual max\|d\| 2.59e-40 (ACCURACY.md#fr019-denormal-tail), was 8.3e-5 before the single-rounding fix |
| **v5** *candytron* | whole song | **bit-exact**, max\|d\| = 0 (DSP, voice, sequencer, voice-steal, Ronan; ACCURACY.md#ronan) |
| **v5** fr-024 (own engine) | whole song | corr 0.999991, rms\|d\| 0.0010 (ε-floor) |
| **v5** fr-029 (own engine) | whole song | corr 0.999557, rms\|d\| 0.0051 (ε-floor) |
| **v5** *.kkrieger* (`eras::kkrieger2004`) | whole song | **bit-exact**, max\|d\| = 0 at 700 s (ACCURACY.md#single-rounding) |
| **v6** pzero / zeitmaschine vs *synth.asm* | exact | **bit-exact**, max\|d\| = 0 |
| **cross-arch** x86_64 vs aarch64 | whole corpus | **bit-identical** (every file) |

Full per-song derivations, the two documented build-era sub-cases (early-v5
old-core; the brüllwürfel noise-seed), and the open ε threads are in
[`ACCURACY.md`](ACCURACY.md).

## Test suite

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
ctest --test-dir build
```

| test | checks |
| --- | --- |
| `mathcheck` | owned transcendentals vs genuine x87 at PC=24 (0 mismatches over 25 M+ points) |
| `tablecheck` | per-version parameter size/offset tables vs the original `sounddef.h` |
| `twoinstance` | two concurrent `Player`s are independent; render-before-open is silent |
| `forcecheck` | `Era` / `forceBehaviorVersion` / `eras::werkkzeug3` resolution + out-of-range rejection |
| `eracheck` | SHA-256 self-check + `Era::Auto()` DB (`candytron`, `kkrieger`, `pzero_new`, all 5 `v6` hybrids, `werkkzeug1`/*ino*) + `eras::werkkzeug3` |
| `scopecheck` | per-channel scope callback lockstep/determinism + `canonicalData()` v6 validation across v0/v5/v6 |
| `corpus_hashes` | renders the corpus and checks per-file SHA-256 against `test/baselines.sha256` — the **cross-host determinism gate** |

`corpus_hashes` (via `test/check.py`) is a *determinism* gate: the same bytes on
every host. Fidelity is the era oracles above, not this hash. (`check.py
--oracle-dir DIR` adds the ε comparison when reference renders are available.)
`loadcheck` builds but is not in the default run — it compared the loader's
canonicalisation against a converted file, and the converted corpus was removed
by design.

---

Living threshold ledger: [`v2eras.h`](../src/v2eras.h). Fidelity status and
evidence: [`ACCURACY.md`](ACCURACY.md#status).
