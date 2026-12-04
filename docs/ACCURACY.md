# Accuracy

"Accurate" here means: a song rendered by this player matches, sample for
sample, the same song rendered by the V2 synth inside the demo it shipped with.
The reference is the demo's own engine, never a converted file. For the songs
in the sweep the match is bit-exact. `test/check.py` only checks that the player
still reproduces its own stored hashes (determinism). `fidelity/sweep.py` checks
correctness against the demo engines. See [How to verify](#how-to-verify).

## Glossary

**Format version.** The layout version of the `.v2m` file, 0 to 6. The file
stores no version number; the loader detects it by structural fingerprint (the
sizes of the global and patch blocks against the per-version tables,
`src/v2load.cpp`). It says what the file contains, not which synth build played
it.

**Era.** The set of synth behaviors a song is rendered with (`Era` in
`src/v2eras.h`). A format version gives a default era. A build that the format
version cannot name is a named profile in the `eras::` catalog.

**Delta.** One behavior that differs between synth builds, for example the
voice pool size or the noise generator. Each delta is a row in the ledger in
`src/v2eras.h` (`kDeltas`). `flipsAt` is the first format version that has the
new behavior. Evidence is `EV_PROVEN` (read from a period binary on both sides),
`EV_ANCHORED` (implied by the parameter tables) or `EV_ASSUMED` (a proxy, not
observed).

**Hash DB, `Era::Auto()`.** `Player::open` resolves `Era::Auto()` to a concrete
era: see [Era model](#era-model). The hash DB is `src/v2eradb.h`.

**Host CW (`Era::hostFpu`).** The x87 control word the demo's host program had
when the synth's set-time code ran (`synthInit`, `synthSetGlobals`). The values
are either the Windows or Direct3D default or an explicit `fldcw` in the
demo. Set-time constants depend on it.

**Render FPU (`Era::renderFpu`).** The x87 control word the synth's own render
entry points set. Only Werkkzeug1 (ino) differs from the default.

**Oracle.** The demo's own synth, run offline through a small harness
(`oracle/`) to produce reference audio.

**PC24, PC53, PC64.** The x87 precision-control field: 24, 53 or 64 mantissa
bits for `fadd`, `fmul` and the like. The synth runs at PC24, which is what
float arithmetic gives. A control word is named by precision plus rounding, for
example "PC24 nearest" is 0x007f.

**Chop.** Rounding toward zero (x87 RC field 11). "Round down" is toward minus
infinity.

**OSM.** The oscillator state machine of the later builds: tri, saw and pulse
are computed analytically, tracking up and down phase transitions per sample.
Earlier builds (flybye) render them through a 4x box filter.

## Status

Every sweep row is bit-exact (max|d| = 0, u32 compare) against the demo's own
engine over the audible part of the render; the sweep does not compare the
post-song tail where the signal is below 1e-30 and the x87 and port arithmetic differ ([details](#fr019-denormal-tail)). Songs not in the sweep carry the date of
the last measurement. The sweep renders each song with a named era (what
`portrender` takes) for fr08, flybye, fr014, fr019, candytron, kkrieger, 12dolls and fr-044; every other entry (ino, spark, spherical, scottie, TO-MA-TO, fr-022 final and party, fr-027, farbomat, fr-024, fr-029, the brullwurfel songs, fr-041) uses `Era::Auto()`. The hash DB and
`Auto()` resolution are covered separately by `test/eracheck`, which checks that
the candytron, kkrieger, 12dolls, fr-044, fr-041, pzero, fr-022, fr-027, fr-024 and fr-029 songs, and the v3 party songs,
resolve to the expected era and
host CW and that an unknown song falls back to the version default. It does not
compare against an oracle.

| song | format | era profile | host CW | result | gate |
| --- | --- | --- | --- | --- | --- |
| fr08 (2000) | v0 | `fr08` | PC24 nearest | bit-exact, whole 661 s song | sweep |
| flybye (fr-013) | v1 | `flybye` | PC53 chop | bit-exact, whole song | sweep |
| fr014 | v3 | `fr014` | PC53 chop | bit-exact, whole song | sweep |
| fr-022 party (ms2002) | v3 | `fr014` via `Auto()` | PC53 chop (`fldcw` 0x1e3f at 0x40dfb5) | bit-exact, whole song | sweep, optional (needs `fr-022.zip`) |
| fr-minus-03 farbomat (party) | v3 | `fr014` via `Auto()` | PC24 nearest (no `fldcw`, D3D8 default) | bit-exact, whole song | sweep, optional (needs `fr-minus-03-party.zip`) |
| fr019 | v4 | `fr019` | PC24 nearest | bit-exact, whole song; denormal tail after 392 s (2.59e-40) not compared ([details](#fr019-denormal-tail)) | sweep |
| candytron (fr-030) | v5 | `candytron` | PC24 round-down | bit-exact incl. Ronan; final and party versions carry the same song | sweep |
| kkrieger (2004 beta) | v5 | `kkrieger2004` | PC24 round-down | bit-exact | sweep |
| ino (Quite, 2010) | v5 | `werkkzeug1` | PC24 nearest | bit-exact, 405 s, PC64 chop render, NaN tail becomes 0 | sweep, optional (needs `oracle/images.sh`) |
| muddle in the artificial universe (Dafunk) | v5 | `werkkzeug1` via `Auto()` | PC24 nearest (D3D9 CreateDevice flags 0x40/0x20, no `FPU_PRESERVE`: 0x007f) | bit-exact vs its own engine, 210 s, PC64 chop render incl. Ronan; host code byte-identical to ino | sweep, optional (needs `oracle/images.sh`) |
| applied mediocrity (KakiArts, Evoke 2009) | v6 | `release2004` via `Auto()` | PC53 nearest (host CW 0x027f, moderate confidence) | bit-exact, 198 s; light CC4 Ronan reset, fist pow, ch7 Moog HP | sweep, optional (needs `oracle/images.sh`) |
| fr-044 patient zero (Simulaatio 2005) | v5 | `kkrieger2004` | PC24 nearest (host `fldcw` 0x103f @0x817330 before Open/Play) | bit-exact vs its own engine, whole 300 s song incl. the NaN tail (ch11 channel comp, from 228.3 s; NaN becomes 0). Needed the unconditional main-mix add ([bug list](#known-asm-bugs-reproduced)) | sweep, optional (needs `fr-044_patient_zero.zip`) |
| fr-041 debris (Breakpoint 2007) | v6 | `release2004` + `DELTA_RDTSC_SEED` old (via `Auto()`) | PC24 nearest (host `fldcw` 0x103f @0x839dbf before the main-tune Start) | bit-exact vs its own engine, whole 429.4 s song plus tail (sweep renders 435 s). Covers the Moog filter (lo/hi), the AuxA oscillator and aux A send/receive; Aux B is covered by spherical (next row: AuxB osc, aux B sends and aux B receive) | sweep, optional (needs `fr-041_debris.zip`) |
| spark, spherical, scottie, TO-MA-TO (third-party 64k intros and exe music, 2009 to 2012) | v6 | `release2004` via `Auto()` | spark, spherical PC53 nearest (0x027f); scottie, TO-MA-TO PC24 nearest (0x007f) | bit-exact over the whole song (+10 s tail). The public V2 1.5 core is verified on these four third-party productions: LFO sample&hold (spark), Aux B osc (spherical), Moog filter (spherical, scottie), keysync full (spark, spherical, scottie), global compressor RMS + mono (TO-MA-TO) | sweep, optional (`FETCH=1 oracle/images.sh`; [oracle/SOURCES.md](../oracle/SOURCES.md)) |
| 12dolls (Dalezy, 2005) | v5 | `v5public` (`kkrieger2004` with the fist Ronan pow), Ronan shape `12dolls` | PC53 nearest | bit-exact | sweep, optional (needs `dlz-dlls.zip`) |
| fr-024 (breakpoint 2003), fr-029 (dopplerdefekt) | v5 | `candytron` via `Auto()` | PC53 chop (`fldcw` 0x1e3f) | bit-exact, whole song | sweep, optional (needs `fr024.zip`, `fr029.zip`) |
| brullwurfel (fr-028), songs b0, b2 to b7, b9 | v5 | `brullwurfel` via `Auto()` (ch15 Ronan routing off) | PC53 chop (`fldcw` 0x1e3f at 0x40270b) | bit-exact, whole songs (max abs diff 0; b2 1.2e-41, denormal scale); transition build ([limits](#known-limits)) | sweep (b0), optional (needs `fr-028.zip`) |
| brullwurfel b11 (fr-021 unreleased) | v5 | `brullwurfel` via `Auto()` | PC53 chop | bit-exact over a 1500 s window (song 253 s; the FX tail stays audible); the only real song with channel comp RMS + MONO (ch2, ch13) | sweep (`brullwurfel_b11`, optional) |
| brullwurfel b1 (fr08 main) | v5 | `brullwurfel` + `RONAN_SHAPE_BRULLWURFEL` via `Auto()` | PC53 chop | bit-exact vs the disk with its ch15 flag set, 700 s (max abs diff 1.6e-35, denormal tail from 692 s); the disk's own ch15 speech routine (phoneme sequencer + formant cascade @0x405701) | sweep (`brullwurfel_b1`, optional) |
| brullwurfel b8, b10 (fr-022 final, fr-027 re-exports) | v5 | `fr022` via `Auto()` | PC24 nearest | those demos' own engine; the disk engine renders them bit-exact only with the `brullwurfel` era | none |
| fr-022 final (ein.schlag) | v5 | `fr022` | PC24 nearest | bit-exact; denormal tail after 345 s (5.8e-40) not compared ([details](#early-v5-old-core)) | sweep, optional (needs `fr-022_final.zip`) |
| fr-027 (out of the blue) | v5 | `fr022` | PC24 nearest | bit-exact; denormal tail after 438.6 s (3.6e-39) not compared ([details](#early-v5-old-core)) | sweep, optional (needs `fr-027_final.zip`) |
| werkkzeug3 hybrids (ELEKTROSPACK, Short Stuff, tristar, fr-048, fr-052) | v6 | `werkkzeug3` | n/a | profile from disassembly of the three hybrid builds and a 180 s oracle comparison | none |
| public release (pzero, zeitmaschine, ...) | v6 | `release2004` | n/a | bit-exact against `synth.asm` (earlier record, June 2026) | none |
| any | v2 | `Era::v(2)` | n/a | no test song exists | none |

"Sweep" rows run in `fidelity/sweep.py` and fail the build on any difference.
The host CW per demo is tabulated in [`oracle/README.md`](../oracle/README.md#host-x87-control-word).
The 18 corpus songs in `test/baselines.sha256` are additionally pinned by
`test/check.py` (determinism only).

## Era model

A format version names the file layout, but the synth build behind it can differ.
Format v5 spans 2002 onwards (ino, 2010, is still v5) and two different cores. So an era is a format
version plus overrides of individual ledger rows.

Catalog (`eras::` in `src/v2eras.h`), one entry per disassembled period binary:

| profile | what it is |
| --- | --- |
| `fr08`, `flybye`, `fr014`, `fr019`, `candytron` | `Era::v(0)`, `v(1)`, `v(3)`, `v(4)`, `v(5)`: the clean cases |
| `fr022` | `candytron` with the five build-date rows old plus the LFO S&H LCG: a v5 file played by the 2000-2001 core (fr-022 final, fr-027) |
| `brullwurfel` | `candytron` with the osc noise LCG and the osc phase constant old: the 2002-09 transition build (render driver, reverb set and LFO S&H LCG already new) |
| `kkrieger2004` | a v5 file played by the 2004 engine: native fsin and fpatan replaced by the polynomials, folded bitcrusher gain, no ch15 CC6 hicut, Note mod source present |
| `werkkzeug1` | `kkrieger2004` without the Note mod source, rendering at PC64 chop (ino) |
| `v5public` | `kkrieger2004` with the fist Ronan pow (`DELTA_RONAN_POW_FIST` new): the default for a v5 file with no table entry (public VSTi 1.0/1.5 and third-party v5 tools); 12dolls uses it |
| `werkkzeug3` | v6 file played by an intermediate engine: pool 32, no Moog, no DC filters, rdtsc seeds, osc-only keysync, SVF without the DC undo |
| `release2004` | `Era::v(6)`, the public `synth.asm` |

How `Era::Auto()` resolves (`src/v2eradb.h`): hash the raw v2m bytes up to the
end of the patch block (`sha256_nospeech`, so stripped or reattached speech
trailers do not matter) and look it up in the exception table. A hit gives the
era and its host CW. Otherwise a v5 file gets `v5public` and every other
version gets `Era::v(version)`. The table has 35 entries: 5 early v5
Farbrausch songs (`candytron`), 10 songs of the brullwurfel musicdisk
(`brullwurfel`), 12 traced corpus demo songs (fr-022 final and fr-027 as
`fr022`; the v3 fr-022 party and farbomat as `fr014` with their host CW), ino and muddle
(`werkkzeug1`), applied mediocrity (`release2004`),
and 5 v6 hybrid songs (`werkkzeug3`, two of them without Ronan). `v5public` is the
v5 default because 59 of 60 ripped v5 demos and most Modland v5 files run that
engine, and the public VSTi and third-party v5 Ronan binaries use the fist pow. `Era::operator==` compares behavior, not construction.

Evidence per row is in the comments of `src/v2eras.h`. Rows backed by addresses
in a period binary or by a render comparison against one:

- `DELTA_OSC_BOXFILTER`, flipsAt 3, proven. flybye (v1) renders the 4x box
  filter (`mov cl,4; fldz` at 0x40e70a). fr014 (v3) and fr019 (v4) render the
  analytic OSM (pulse 0x40e6cf and 0x428111). The OSM at v3 and v4 still
  advances the phase at freq<<2, so the freq constant is a separate row.
- `DELTA_OSC_FREQ_CONST`: oscillators advance at freq<<2 while old. The FM
  carrier does too, in v4 only (fr019 `shl edx,2` at 0x4282a7; candytron's FM at
  0x41e060 has none).
- FM modulation depth is 4.0 in both integer-scheme builds, v4 and v5 (fr019
  0x427e7c, candytron 0x41dbd0), not gated. Only the v6 float scheme uses 2.0.
- `DELTA_CHANMOD_NO_VOICE_SRC`, flipsAt 6, proven. The channel mod matrix skips
  sources >= 8 (`cmp al,8; jae`) in fr014 0x40fe39, fr019 0x429900, candytron
  0x41f741, kkrieger 0x449d8b and 12dolls 0x404192. fr014 channel 8 had an
  aenv to comp.outgain mod that inflated makeup gain about 3.7x when applied.
  The same loop reads source 0 ("velocity") from the channel struct, so it is the
  channel's `a1gain` there, not a voice velocity ([bug list](#known-asm-bugs-reproduced)).
- `DELTA_POLY_16` flips at 3 and `DELTA_POLY_32` at 6: the voice pool is 16 in
  fr08 and flybye, 32 in fr014, fr019, fr-022 and candytron, 64 in the 2004 asm.
  flybye diverged at 66.42 s, its first moment with more than 16 voices. The
  16 to 32 step happened at v2 or v3, so this row stays `EV_ASSUMED`.
- `DELTA_PGMCHANGE_V0` and `DELTA_NO_FM_OSC`, flipsAt 4, proven on both sides
  (fr014 vs fr019).
- `DELTA_NO_MODSRC_NOTE`, flipsAt 6, proven. Builds without a Note source alias
  voice mod sources 12..15 to AmpEG, EG2, LFO1, LFO2: fr08, flybye, fr014,
  fr019, candytron, brullwurfel, ino. Builds with it: kkrieger, 12dolls, `synth.asm`.
- `DELTA_NO_RONAN_CHANNEL` (flipsAt 5, assumed). fr08 does not route ch15
  through Ronan, and its ch15 music is silenced if the port does. Fixed by
  this row; candytron and kkrieger need the routing for speech.

- `DELTA_RONAN_MEMSET_RESET` (flipsAt 6, proven). A CC4 text-select on ch15
  resets the Ronan sequencer. Old (memset: every sequencer/DSP field zeroed):
  candytron (`rep stosd` of 0x5b dwords @0x1445d), kkrieger, 12dolls, ino,
  Werkkzeug3 hybrids (pinned in `eras::werkkzeug3`), VSTi 1.0. New (light
  reset): the public V2 1.5 core, e.g. applied mediocrity @0x418229. It
  re-points `res[]`, rebuilds the "off" frames at the current pitch (@0x41807f),
  sets curp1=curp2=18 and spos=4, and leaves wait4on/wait4off, framecount,
  scounter, cursyl, durfactor, invdur and the filter state alone. In applied
  mediocrity a leading "!" sets wait4on before the CC4 at tick 1; the CC4 does
  not clear it, so the first note-on only clears it and speech starts with the
  second note. The state is zeroed once at synthInit and init runs the reset
  once. Applied mediocrity has a hash DB entry (`release2004` + `PC53_NEAREST`,
  host CW 0x027f, moderate confidence: no host `fldcw` outside render/ProcessMIDI).
- `DELTA_RONAN_POW_FIST` (flipsAt 6, proven). Ronan's phoneme-transition
  `pow(x, rank1/rank2)` exists in two builds. Old (fprem pow: `fyl2x; fld1; fld
  st1; fprem; f2xm1; faddp; fscale`, truncating split): candytron (file 0x12c73),
  kkrieger beta (0x456db), ino/muddle (0x3278b). New (fist pow: `fyl2x; fist`
  round-to-nearest, `fisub` fraction rounded at PC24, `f2xm1`, `faddp` at PC24,
  2^int built directly): applied mediocrity 0x417f06..0x417f71 (whole song
  bit-exact), byte-identical in 12dolls (file 0x20ce), VSTi 1.0/1.5, spark,
  spherical, scottie, tomato and ~42 other binaries, and the Werkkzeug3 hybrids
  (so `eras::werkkzeug3` gets it new from v6). The v5 builds straddle:
  `kkrieger2004` stays old (fprem is proven only in candytron, kkrieger beta and
  ino/Werkkzeug1 (muddle)), while `v5public`, the v5 `Auto()` default, takes it new. The fist pow only exists under the N24 render policy; the
  Werkkzeug1 (Xr) policy keeps fprem.

Still `EV_ASSUMED`: `NO_RONAN_CHANNEL` at flipsAt 5 and `POLY_16` at 3.
`NOISE_LCG_MSVC`, `OSC_FREQ_CONST`, `TICK_BEFORE_SET`, `SUBFRAME_RENDER` and
`RVB_E_FULLPREC` (see [Host control word](#host-control-word)) are proven on both
sides: old in fr-022 final, fr-027 and flybye (the first two by whole-song match,
`RVB_E_FULLPREC` by code shape only), new in candytron. They are the same
build-date change (old core through fr-027 and fr-022 final, 2002-07/08; new core
in brullwurfel, 2002-09; brullwurfel is the transition build, `eras::brullwurfel`).
Format v5 straddles it, so flipsAt 5 is only the proxy for unnamed v5 files; the
two early songs are named in the hash DB (`fr022`). The LFO sample&hold LCG
(`DELTA_LFO_SH_LCG_MSVC`, flipsAt 5, proven) is a separate row: new in
brullwurfel (0x404367) and candytron (0x41e455), old in fr-022 (0x40de67).

## Bug classes

These are the places where plain float/double code differs from the x87 code of
the demos. Each was found as a residual against an oracle and fixed until the
residual was 0, except the fr019 tail.

### Single rounding

On the x87 a transcendental result stays in a 64-bit register, and an `fmul` or
`fadd` that consumes it rounds once to 24 bits when the result is stored. Code
that rounds the intermediate to float first rounds twice. Sites:

- `fsin; fmul gain` in the sine oscillator, `fpatan; fmul gain2` in the
  overdrive: `sinMulf24` and `atanMulf24` in `src/v2math.h` compute
  `(float)((double)g * core(x))`. This equals the x87 single rounding except at
  near-ties (the core is about 2^-55 accurate against the x87's 2^-64); checked
  against the binaries, not proven. Candytron shows the same shape at 0x41dfc3,
  0x41e094 (fsin) and 0x41e60b (fpatan). Fixing it took fr08 from 6.1e-7 to 0,
  flybye from 4.5e-5, fr014 from 1.5e-5, fr019 from 8.3e-5.
- `fmul`/`fadd qword [const]` in the 2004 fastatan and fastsin polynomials:
  `vm::mulf24` and `vm::addf24` compute the exact result as a double pair and
  round once. Found by running kkrieger's own fastatan (0x808128) over every
  float in range: 33 of 251M inputs differed, up to 2 ULP. That was the whole
  kkrieger residual (2.76e-6) and the 12dolls one (7.45e-9).

`test/mathcheck.cpp` checks `mulf24`/`addf24` against an exact reference. Any
residual of a few float ULPs: look for an `f*` result consumed before any `fstp`.

### Ronan

Ronan is x87 code. Its init arithmetic (`SetSR` at candytron 0x4144c4, the "off"
frames, `d_peq1`) runs under the demo's host CW: PC24 round-down for candytron
and kkrieger, PC53 nearest for 12dolls, else PC24 nearest. `ronanCBSetHostFpu`
re-runs it when the era's host CW is set. Three more details were needed for
candytron to be bit-exact: `db2lin` multiplies by the float 1/6 (0x41426b),
`ResDef::set` keeps `fcos` unrounded into the `fmul` and rounds `x*log2e` to 24
bits (0x4141e9), and `Resonator::tick` associates as
`(c*p2 + b*p1) + a*in` (0x414231). The code rounds per operation by explicit
policy (`N24`, `D24`, `N53`), with no `fesetround`, so it is the same on x86-64,
ARM64 and MSVC.

The phoneme-transition pow has two builds, picked per instance by
`DELTA_RONAN_POW_FIST` (`ronanCBSetFistPow`): the fprem pow (`sFPow`) and the
fist pow (`sFPowFist`, N24 only). Both are separate from the code shape.

Code shape is separate from rounding. `Era::ronanShape` is a property of the
Ronan build (except `RONAN_SHAPE_BRULLWURFEL`, which selects the brullwurfel
disk's own ch15 speech routine instead of Ronan and only acts when
`DELTA_NO_RONAN_CHANNEL` is old): `RONAN_SHAPE_DEFAULT` (candytron, kkrieger) keeps register values
across stores, `RONAN_SHAPE_12DOLLS` re-reads stored floats and multiplies
`db2lin` by the double 1/6 (`ResDef::set` 0x401a1b, `db2lin` 0x401aa6). The
shape was derived from 12dolls only. Evidence beyond the song renders: the
oracle harnesses dump Ronan's workspace after `synthInit` + `synthSetGlobals`
(`RONAN_DUMP`, `oracle_dump_ronan` in `oracle/oracle.h`) and it matches the
port bit for bit for candytron, kkrieger and 12dolls. 12dolls' own engine
driven with kkrieger's ch15 matches the port's `12dolls` profile to 2.8e-9
(whole mix); forcing the default shape there gives 7.3e-6. `PC53_CHOP` Ronan
init is not modelled (no corpus demo uses it) and falls back to the `N24` path.

### fr019 denormal tail

fr019 is bit-exact until 392.59 s. The last note is at 332 s, after which the
post-mix effects decay into float denormals. About 25M samples then differ by a
few denormal steps, worst case 2.59e-40 (oracle 0x045458c7, port 0x04545322 at
398.286 s). x87 intermediates live in registers with a 24-bit mantissa but a
15-bit exponent, so they never denormalize; only a store to memory rounds to
float. The port rounds every intermediate as an IEEE float. The differing places
in fr019 are the reverb render (0x4294a5), the master low/high-cut EQ loop
(0x429c0b) and the compressor (0x42934a). A scratch port emulating register
semantics at exactly these places rendered all 700 s with 0 differing samples.
It is not in the player because it costs speed in hot paths, which values stay
in registers is code-specific, and the effect is inaudible. The sweep (`audible_end`) does not compare samples after the last one above
1e-30. Rendered to 700 s, every song diverges there, up to 2.2e-36 (12dolls;
fr08 1.8e-38): in the decaying FX state the x87 register exponent range and the
port's IEEE float intermediates give different results. Those samples are
excluded from the compare, not counted as 0.

### Early v5 old core

fr-022 final and fr-027 are v5 files played by the 2000-2001 synth core, so
`eras::fr022` is `candytron` with `NOISE_LCG_MSVC`, `OSC_FREQ_CONST`,
`TICK_BEFORE_SET`, `SUBFRAME_RENDER` and `RVB_E_FULLPREC` old (the last is not
discriminated by the render: the PC24-nearest host mode overrides it, see
[Host control word](#host-control-word); it is old by code shape: no SRfclinfreq fmuls after the square, at flybye
0x40f8ab, fr-022 0x40ec86, fr-027 0x40e666; candytron has them at 0x41f27d). The host CW is
0x007f (PC24 nearest) for both; with it each song renders bit-exact against its
own engine (`oracle/run_generic.py` on the unpacked demo) up to a denormal tail
after the last note, the same x87-register effect as [fr019](#fr019-denormal-tail):
fr-022 from 345.07 s (max 5.8e-40), fr-027 from 438.6 s (max 3.6e-39). The sweep does not compare that tail. No other ledger row was needed. fr-027 also exercised the
channel-velocity source quirk in the [bug list](#known-asm-bugs-reproduced).

### Host control word

Set-time code runs under the host's control word, not the synth's PC24 nearest.
Sensitive values are the reverb gains, mod-delay constants, compressor tables
and the `synthInit` sample-rate constants. `Era::hostFpu` selects one of
`PC24_NEAREST`, `PC24_DOWN`, `PC53_CHOP`, `PC53_NEAREST` (`PC53_CHOP` has three tables, picked by code variant: no-lin for v1/v3, v5 "lin" for fr-024/fr-029, `kPc53ChopLin` for the brullwurfel core: old noise LCG and old osc freq constant) (default: the port's
own math, equal to PC24 nearest). The tables in `src/v2hostfpu_tables.h` were
generated by calling each demo image's own set routines under each control word
(`toolkit/gen_hostfpu_tables.py`). `test/hostfpucheck` pins a FNV-1a hash of the
16384-entry compressor grid per mode. The CW per demo is traced from `fldcw`
sites or the demo's D3D device flags; see `oracle/README.md`.

`DELTA_RVB_E_FULLPREC` (old: keep the `64/(revtime+1)` quotient at full
precision through the square) was derived from the oracle harness's default CW
(PC64), which no demo host used. A host mode therefore overrides it: with
`PC24_NEAREST` at 44100 Hz the global reverb computes `e` as if the row were
new, and the table-driven modes read their gains from `src/v2hostfpu_tables.h`.
Without a host mode the row applies as in the ledger.
Boost EQ: `fsincos` at CW 0x007f gives boost sin `0x3caf0f9f` where the port's
`v2_fsin` gave one ULP less; that constant is set for `PC24_NEAREST` at 44100 Hz
(validated by kkrieger and ino).

### Render-time chop

ino's render and ProcessMIDI entries set CW `(saved & 0xf0ff) | 0x0f3f`, PC64
with chop, and never restore it (ino.bin 0x10086c3 and 0x10089b7). That belongs
to the Werkkzeug1 player build, so `eras::werkkzeug1` carries
`RENDERFPU_PC64_CHOP`. Rendering ino at PC24 nearest gave max|d| 3.3.

`RENDERFPU_PC24_CHOP` (CW 0x0c3f) runs render and ProcessMIDI under
`FE_TOWARDZERO` (`RenderFpuScope` in `v2core.cpp`, built with
`-frounding-math`). `vm::g_rz` makes `mulf24`/`addf24` plain double ops, and the
double cores run under round-to-nearest. Bit-exact against kkrieger's own synth
with its render CW patched, 385 s. The patch changes the `or ax,0x3f`
immediate after `and ax,0xf0ff` at 0x809f1a and 0x80a234 in the kkrieger image
(base 0x7c0000) from 0x003f to 0x0c3f (PC24 chop) or 0x0f3f (PC64 chop). Precision and direction both matter: patched
render CWs of PC64 nearest, PC24 chop and PC24 nearest each differ by 0.36 to
0.40.

`RENDERFPU_PC64_CHOP` (CW 0x0f3f) needs a 64-bit mantissa, which PC53 does not
give (the two oracles differ by 4.3e-7). Register-carried intermediates use the
type `vm::xr`: `long double` on x86 GCC and Clang (bit-exact), `double` on MSVC,
ARM and with `-DV2_FORCE_XR_DOUBLE`. The double fallback measured on ino over
405 s: max|d| 4.32e-7, 0.34% of samples differ. `fprem` is replaced by `fmodl`
(exact, equal to `fprem`).

Validity gate: the `*_xr` paths hardcode what was proven on ino. A request for
`PC64_CHOP` is honoured only if every ledger row resolves like
`eras::werkkzeug1` (`renderFpuPc64Valid`); otherwise the era renders as
`PC24_CHOP` (`effectiveRenderFpu`). The gate is per instance, so a single-version
build (`V2_VER_MIN == V2_VER_MAX`) degrades PC64 to PC24 chop.
`test/renderfpucheck` pins this.

Ronan follows the render mode too. `ronanCBSetRenderMode` (set from
`synthApplyEra` / `synthSetRenderFpu` when `xr64()` holds) selects the `Xr`
policy and the `ShXr` shape in `ronan.cpp` for `tick`, the CC4 reset's "off"
frames and `process`: the asm (process 0x1005dd3, resonator tick 0x1005708,
noise 0x10058ab, SetFrame 0x1005760, `ResDef::set` 0x10056bf, `db2lin` 0x100572c,
pow 0x100278b, exp 0x1002766, muddle image base 0xfd0000, same code as ino) keeps
register values between float stores, so the frequency/bandwidth lerps are stored
as floats, `ResDef::set` keeps `b2` and `rr` in registers, `db2lin` multiplies by
the float 1/6 and stores the exponent as a double, `fistp` truncates
(`scounter`, the rank-difference test), and the phoneme curve is
`fyl2x` plus the pow2 tail. Needs `V2_XR_EXACT`; the double fallback is an
approximation. Muddle (210 s) and ino are bit-exact.

Converted `xr` routines are the ones ino exercises: sine, FM and noise
oscillators, pulse OSM (UP, DOWN, UP_DOWN, DOWN_UP), envelopes, LFO, mod
matrices, voice mix, VCF LOW/BAND/HIGH/ALL, overdrive and clip, channel
compressor (PEAK stereo, RMS stereo), boost EQ, reverb, global compressor and
global cut filters, and the voice pan law (`syV2Set` at render time, via modulated panning). Written but unproven: tri/saw OSM, pulse UP_DOWN_UP and
DOWN_UP_DOWN, VCF notch, compressor RMS mono, bitcrusher. Not converted, still
PC24 chop under `PC64_CHOP`: Moog filter modes, aux oscillators, distortion
decimator and filter-mode renders.

With `-frounding-math` the compiler stops folding literal arithmetic, so
constants the asm holds round-to-nearest (`1.0f/6.0f`, the 1/3 to 1/11 series
terms, double to float narrowings) are written as literals in `v2math.h`,
`ronan.cpp` and `v2core.cpp`.

### Player NaN policy

ino's own synth outputs NaN from 386.74 s, in the global RMS compressor under
PC64 chop on near-silent input. The port's synth core reproduces the NaNs.
`Player::render` replaces every non-finite output sample with 0.0f
(`src/v2sanitize.h`), so callers never see NaN and `SongEnd::AfterTail` reads
the tail as silence. The sweep requires 0.0 exactly where the oracle is
non-finite, u32-identical everywhere else, and fails on any non-finite port
sample.

### Smaller faithful details

- Compressor level: the asm compares the level's bit pattern as an unsigned
  integer (`cmp eax,3f800000h; jae`), so NaN takes the compress branch. The port
  does the same for `era.base != 0`; fr08 uses the signed form and keeps the
  float compare. `-DBUG_V2_COMP_NAN_LEVEL=0` selects the float compare everywhere.
- Boost sin constant: see [Host control word](#host-control-word).

### Known ASM bugs reproduced

(Port bug, fixed: the bitcrusher set truncated `crush2` and `crxor`; the asm
does `fld; fistp` under the ProcessMIDI CW, so they round to nearest, fr-024
0x40c817/0x40c81d. Under the PC64 chop render modes they still truncate.)

Compile-time switches in `src/v2core.cpp`, default 1 = faithful to the demos:

- `BUG_V2_FM_RANGE`: broken sine range reduction in FM oscillators.
- `BUG_V2_ATAN_TABLE`: `fastatan` picks the wrong rational table for |x| >= 2
  (`cmovge` vs `cmovae`); affects overdrive.
- `BUG_V2_COMP_OLDMODE`: `syCompInit` leaves `oldmode` at 0, which also encodes
  peak/mono/on. Such a compressor starts at gain 0.0 and fades in over about
  25 ms.
- `BUG_V2_COMP_NAN_LEVEL`: see above.
- Channel main-mix add at gain 0: only the mono aux1/aux2 loops are skipped on a zero gain word
  (`mov eax,[ebp+4]; or eax,eax; je`, fr-044 loops 0x804faa/0x804fca, branches 0x804fa0/0x804fc6); the stereo main-mix add
  (`fld src; fmul chgain; fadd dest; fstp dest`, 0x804fec) is unconditional in every
  corpus engine and the public `synth.asm`, so a NaN channel reaches the mix as NaN*0 = NaN.
  The port used to skip it at gain 0 and dropped fr-044's NaN tail (not a compile switch).
- Osc noise frequency lin multiply (`DELTA_NOISE_LCG_MSVC` old): `chgPitch`
  scales the noise osc frequency by `SRfclinfreq` only from candytron on
  (@0x41dcaf, `fmul` between `call calcfreq` and `fstp [ebp+0x14]`). The old
  cores do not rate-compensate the noise filter frequency: `call calcfreq; fstp`
  with no multiply in fr08 @0x40a49b, flybye @0x40e60b, fr014 @0x40e4a7, fr019
  @0x427eeb, fr-022 @0x40d6bf and brullwurfel @0x403bb9, so the port skips the
  multiply for the old row at every sample rate (not only 44.1 kHz). Era-gated on
  the noise LCG row.
- Channel mod "velocity" source (`DELTA_CHANMOD_NO_VOICE_SRC`, old through v5):
  the channel mod loop runs with `ebp` on the channel struct, so source 0 is
  `fld [ebp+4]` = the channel's `a1gain` (fr-027 0x40eb03, candytron 0x41f739,
  same code in fr-022 and fr-027), not the voice velocity. The v6 asm
  (`storeChanValues`) reads `syWV2.velo`. Era-gated, not a compile switch. It
  shows only in songs with a velocity to channel-parameter mod (fr-027 patch 1, played by
  channel index 1 (0-based): velocity to comp outgain, which with a voice velocity would cut the channel
  to 1/16).
- LFO S&H seed (port bug, fixed): v6 seeded the LFO S&H `nseed` from a `rand()`
  emulation (the C++ source's `rand(); // not really`). Every shipped engine uses
  rdtsc there (public `synth.asm` `syLFOInit`; spark.exe 0x402794), so the port
  now seeds 0 (the pinned-rdtsc convention) in all eras, `setSeed` for variation.

## Known limits

- **brullwurfel (fr-028, 2002-09).** A transition build, now `eras::brullwurfel`:
  the osc noise (MSVC LCG and filter @0x403f02 = fr-022 @0x40da08) and the osc
  phase advance (`shl edx,2` @0x403eb4/0x403f75, `fmul [0x408030]` @0x403be6) are
  still old; the render driver (0x40588f = candytron 0x41f8c2), the reverb set
  (`fmul [0x408034]` @0x40517e) and the LFO S&H LCG are new. The hash DB maps
  the disk's own songs to `brullwurfel` + PC53 chop (host CW 0x1e3f, `fldcw` in
  `WinMain` at 0x40270b); the noise frequency has no `SRfclinfreq` multiply
  here (see the bug list), so the chop table is the `kPc53ChopLin` one.
  The era has the ch15 to Ronan routing off (`DELTA_NO_RONAN_CHANNEL` old). The
  disk's song table (0x408048) carries a flag byte per song (bit 0); 0x401c9e copies
  it to 0x55ee70, and the render loop (0x405a95) calls the ch15 routine 0x405701
  (one autonomous two-pole stage, state at 0x718e9d/a1 never seeded so it always
  outputs 0, plus three input-driven two-pole sections summed in parallel with a
  direct term, state at 0x718e65: an early speech filter, not the port's Ronan) only for channel 15 with
  that flag set. Only song b1 (fr08 main) has it set; b0, b2 to b7 and b9 render
  with it clear, which the era reproduces bit-exactly against the oracle (b8 and
  b10 are fr-022 and fr-027 and stay on their own era). b11 sits in the image but
  not in the 11-entry song table; its header flag byte is 0.
  b1 is exact too: `RONAN_SHAPE_BRULLWURFEL` ports the disk's routine (0x405701
  filter over ch15's channel sum; sequencer 0x402847 driven by the ch15 note on/off
  and CC4 hooks, phoneme table at 0x4071c0). Checked against the oracle with the flag
  set (`--patch 0x55ee70:01`; `generic_oracle` bypasses 0x401c9e): max abs diff 0 up
  to 692 s, 1.6e-35 in the tail. Forcing the shape on b7 matches to 2e-34.
- **Format v2.** No song or binary of that version is known. fr-minus-03
  farbomat, the only lead, is v3 (it sits in the sweep as a v3 song). Behavior at v2 is the proxy of its neighbors,
  and the 16 to 32 voice pool step cannot be pinned further.
- **CC1 mod destination remap.** The v5 to v6 remap of mod3 dest67 (boost),
  mod4 dest65 (aux2/delay send) and mod5 dest13 (osc2 vol) has not been
  re-audited. No divergence observed.
- **Seek and loop.** The original never restores the control word after render,
  so a later `SetGlobals` or reset ran under the render CW (chop in ino). The
  port runs them under the host CW. kkrieger's loop restart re-runs setup on the
  sound thread under CW 0x027f; the port does not model that. Affects seeks and
  loops only.
- **Int16 output** conversion in the demos used the host CW; the port renders
  float.
- **Intel CPUs.** The PC64 hashes in `test/eracheck.cpp` and the ino oracle
  comparison were produced on AMD Zen 5. The `xr` path executes host x87
  `f2xm1`, `fscale`, `fprem` and `fpatan` (set time), whose last bit is not
  architecturally pinned across vendors. Unverified on Intel; a `pc64hash`
  failure on another CPU points here first.
- **Unconverted PC64 routines.** See [Render-time chop](#render-time-chop).
- **Reduced builds.** Single-version builds ignore era masks, so a v5-only build
  gives `kkrieger2004`, `v5public` and plain v5 the same Note source behavior.
- **Cross-arch.** The corpus renders bit-identical on x86_64 and aarch64
  (cross-built `v2dump` under qemu-user, `test/check.py --dump`), checked in
  June 2026 on 14 songs. qemu uses the host glibc, so this shows the player's own
  arithmetic is architecture independent, not that a real ARM libm agrees. The
  audio path uses no approximating libm function (`src/v2math.h` provides its own
  polynomials and `cosCore`; only correctly rounded functions such as `sqrt`,
  `fabs`, `ldexp`, `frexp`, `fmod`, `trunc` remain). Compiled with
  `-ffp-contract=off`.

## How to verify

```sh
cmake -S . -B build && cmake --build build
ctest --test-dir build             # unit tests, determinism hashes, and the sweep if the images are present
oracle/build.sh                    # build generic_oracle (needs gcc -m32)
oracle/images.sh                   # unpack the demo images from the zips
python3 fidelity/sweep.py          # 40 s per song
python3 fidelity/sweep.py --secs 700   # whole songs
```

`ctest` runs the sweep with its default of 40 s per song (ino always renders 405 s).
That is a quick check, not a whole-song one. A whole-song check needs
`--secs 700`, which is longer than every song. The lengths below are from
`v2dump song.v2m out.f32 auto`: song to the loop point plus ring-out.

| song | length |
| --- | --- |
| fr08 | 661 s (657 s + 4 s) |
| flybye | 144 s |
| fr014 | 136 s |
| fr019 | 338 s |
| candytron | 198 s |
| kkrieger | 200 s (140 s + 60 s ring-out) |
| ino | 394 s |
| 12dolls | 195 s |

**Sequencer coverage.** The oracle's sequencer is a copy, not the demo's own
player. The earlier per-demo harnesses (since deleted) drove each demo's own
in-image player (fr08, flybye, fr014, fr019); `generic_oracle`
(`oracle/generic_oracle.c`, "V2M sequencer") replays the MIDI stream with its own
copy of the sequencer and calls only the demo's synth. Before the old harnesses
were deleted, the generic oracle and the in-image players were measured
u32-identical over the whole songs for all seven (fr08 661 s, flybye 144 s,
fr014 136 s, fr019 400 s, candytron, kkrieger, 12dolls), so for these songs the
copy is verified equal to the period players. Future changes to the port's
sequencer (`src/v2seq.cpp`) are checked only against that copy, not against a
period player.

Era handling: `generic_oracle.c` has none (it does not look at the format
version; it parses the MIDI layout, which is the same in v0 to v6, and hands the
raw patch and global bytes to the period synth). `src/v2seq.cpp` has no era rows
either: it only forwards the era, host CW, render CW and Ronan shape to the
synth. Every `kDeltas` row, including `DELTA_PGMCHANGE_V0`,
`DELTA_TICK_BEFORE_SET` and `DELTA_SUBFRAME_RENDER`, is applied in the synth
core (`src/v2core.cpp`), which the oracle does check. What the oracle cannot
check is anything the port's sequencer or loader does differently for a format
version or build that no corpus song exercises, since both sides share one
sequencer logic there and the period player is out of the loop.

- `test/check.py` renders the corpus and compares sha256 against
  `test/baselines.sha256`. Determinism only: it passes if the player is wrong
  the same way twice.
- `fidelity/sweep.py` renders each song through its oracle and the port and
  compares. Needs the demo images (`fidelity/images/`, not committed) and
  `generic_oracle` (`fidelity/oracles/`). Setup in
  [`fidelity/README.md`](../fidelity/README.md).
- The oracle, sources of the images and how to add a demo:
  [`oracle/README.md`](../oracle/README.md), [`oracle/SOURCES.md`](../oracle/SOURCES.md).
- Cross-arch: build `v2dump` with an aarch64 cross compiler and run
  `python3 test/check.py --dump <wrapper script running the aarch64 v2dump under qemu>`.
