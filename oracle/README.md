# oracle/ -- the demos' own V2 synths as ground truth

Each oracle is a small 32-bit Linux program that maps a demo's depacked image
at its original virtual address and calls the demo's own V2 synth code
in-process, replaying the demo's player glue (reset, MIDI tick, render). What
it renders is, by definition, what that build of V2 sounded like.
`fidelity/sweep.py` compares the port against these renderings. Terms: see the
[glossary](../docs/ACCURACY.md#glossary).

The demo images and the built oracle contain third-party code and are not
committed (`fidelity/images/` and `fidelity/oracles/` are gitignored). Both are
regenerated from the original demo zips.

There is one oracle, `generic_oracle`, for every demo. `run_generic.py` finds
the synth entry points of any V2 binary itself; nothing is hand-written per demo.

## Requirements

- 32-bit toolchain: `gcc -m32` that can link (Debian/Ubuntu `gcc-multilib`;
  Arch `lib32-glibc` + multilib gcc). `build.sh` checks and says so.
- python3 with `unicorn` (tested 2.1.4) for the depackers and `capstone`
  (tested 5.0.7), which the `era` CLI imports at startup, so `images.sh` needs
  both (`pip install unicorn capstone`). `unzip`. numpy for `fidelity/sweep.py`.
- The demo zips (`SOURCES.md` lists files, sha256 and origin).

## Layout

| path | what |
|---|---|
| `oracle.h` | shared scaffold: mmap image at its base, SEGV-safe stubs, rdtsc patching, live taps, host x87 CW loader |
| `generic_oracle.c` | runtime-configured oracle for any unpacked V2 binary (ABIs `sr_ret=8/16/20`, arbitrary base, `--host-cw`, `rdtsc` pinning, Ronan lyrics) |
| `run_generic.py` | driver for `generic_oracle`: unpack, locate the V2 exports (and the Ronan lyrics hook and ch15 call), carve the song, render, optionally compare with the port. Host-CW selection is described in `--help`. The sweep runs every song through it. |
| `v2m_solo.py` | rewrite a `.v2m` so only chosen channels play ([Debug taps](#debug-taps)) |
| `depack/` | static depackers, no Wine: the `era` CLI and `kkr_unpack.py` ([README](depack/README.md)) |
| `build.sh` | builds `generic_oracle` (`fidelity/sweep.py` rebuilds it when the source is newer) |
| `images.sh` | regenerates all images from the zips |
| `SOURCES.md` | zip origin and sha256 |

## Get the images

    oracle/images.sh                       # zips from your download dir (xdg-user-dir DOWNLOAD, else oracle/zips/) -> fidelity/images/*.bin
    ZIPDIR=/path/to/zips oracle/images.sh [outdir]
    FETCH=1 oracle/images.sh               # also download spark, spherical, scottie, to-ma-to.exe into oracle/zips/ (gitignored)

`images.sh` unpacks fr08, flybye, fr014, fr019, candytron, brullwurfel, 12dolls,
fr-022 (final and party), fr-027, farbomat, fr-044, fr-041 and ino with `depack/era unpack`, and kkrieger with `depack/kkr_unpack.py`
(kkrieger-beta's kkrunchy_k7 needs its import loop stubbed; image base
0x7c0000, fr-044 0x7d0000 (its stub run yields a coherent image through `era unpack`), fr-041 0x790000 (same; the unpack takes ~100 s), all others 0x400000). Everything after kkrieger is optional: a
missing zip is skipped with a warning. The two v3 party demos (fr-022 party, farbomat)
are also checked for the exe md5 and for the carved song being the corpus file. ino also yields `ino.v2m`, the song
shipped beside the exe. Each image is md5-checked against the value in
`images.sh` and `SOURCES.md`. `stub stop: ...` lines from `era unpack` are the
normal end of the packer stub.

## Build

    oracle/build.sh [outdir]       # default fidelity/oracles; or env ORACLE_OUT (the sweep honours it too)

## Run (invocation styles)

    generic_oracle --image <image> --v2m <song.v2m> --out <out.f32> \
                   --init 0x... --glob 0x... --midi 0x... --rend 0x... \
                   [--base 0x400000] [--map-size 0x...] [--sr-ret 8|16|20] \
                   [--host-cw 0x027f] [--rdtsc 0x...,0x...] [--patch 0xVA:newhex[=oldhex] ...] \
                   [--lyrics 0x...] [--secs 40]
    python3 oracle/run_generic.py <exe_or_image> --v2m <song.v2m> --out <out.f32> \
                   --host-cw 0x... [--secs 40] [--compare-era auto]

`run_generic.py` fills in every address, `--lyrics` and the ch15 NOP patch from
the image; `--dry-run` prints what it found and the resulting `generic_oracle`
command. The lyrics locator skips the zero/nop/int3 padding between functions
before taking the function start (spark's `synthSetLyrics` once landed 15 bytes
early, inside the padding, and the oracle segfaulted). The sweep passes `--host-cw` explicitly for every song.

**Security:** `generic_oracle` and `run_generic.py` jump into auto-located native
32-bit x86 code of any `.exe` you give them, with your privileges. Run them on
trusted binaries only, or in a container or VM. The sweep uses md5-pinned images.

Output is interleaved stereo float32 at 44100 Hz. The songs are in
`corpus/embedded/` (ino's comes from `images.sh`). `python3 fidelity/sweep.py`
runs all of them, brullwurfel (song b0) included, which needs
`--patch 0x55ee71:0000803e`: the demo's DSound wrapper sets the base constant
`[0x55ee71]=0.25`, which a render that skips the wrapper must replay or the
osc frequency collapses to silence); see
[fidelity/README.md](../fidelity/README.md). Debug aids are listed in
[Debug taps](#debug-taps).

`--patch 0xVA:newhex[=oldhex]` overwrites image bytes before init. With
`=oldhex` (same length) `generic_oracle` first checks the bytes at VA and exits
2 on mismatch; `run_generic.py` always passes it for its automatic ch15 Ronan
NOP. Address, size, `--host-cw` and `--patch` values reject trailing junk, signs
and out-of-range input; `--secs`, `--chunk` and `--sr-ret` are parsed leniently.

## Host x87 control word

Set-time code (`synthInit`/`synthSetGlobals`) runs under the demo host's x87
control word, not Linux's default 0x037f (PC64). `generic_oracle` calls
`oracle_load_host_cw` with `--host-cw` before the first call into the image. The
word is what the demo's host program had at that point. Where the demo has an
explicit `fldcw` it is the last one before `synthSetGlobals`; otherwise it is
the default of the API the demo initialises. The port stores the same value in
`src/v2eradb.h`.

| song | CW | mode | provenance | confidence |
|---|---|---|---|---|
| kkrieger, candytron | 0x143f | PC24, round down | explicit `fldcw` | high |
| fr-024, fr-029 | 0x1e3f | PC53, chop | explicit `fldcw`. Whole-song bit-exact with `candytron` + PC53 chop (v5 table) | moderate-high |
| flybye, fr014 | 0x1e3f | PC53, chop | explicit `fldcw`; no `CreateDevice`/`Reset` between it and the last `SetGlobals` | moderate-high |
| fr-022 party (v3) | 0x1e3f | PC53, chop | one explicit `fldcw` at 0x40dfb5. Whole-song bit-exact with the `fr014` era | moderate-high |
| fr08 | 0x007f | PC24, nearest | Direct3D 8 default | high |
| fr019 | 0x007f | PC24, nearest | Direct3D 8 default | moderate |
| farbomat (v3) | 0x007f | PC24, nearest | Direct3D 8 default; no `fldcw` in the image. Whole-song bit-exact with the `fr014` era | moderate |
| fr-022 final, fr-027 | 0x007f | PC24, nearest | Direct3D 8 default (both import `Direct3DCreate8`; no absolute-address `fldcw` outside the render and ProcessMIDI routines, fr-022 0x40f280 to 0x40f50d, fr-027 0x40ec60 to 0x40eeed). Whole-song bit-exact at 0x007f | moderate-high |
| 12dolls | 0x027f | PC53, nearest | Win32 CRT default; imports only KERNEL32, DSOUND, USER32 and has no `fldcw` outside render and ProcessMIDI | high |
| fr-044 | 0x007f | PC24, nearest | the player-start handler 0x816fb3 runs `fldcw` 0x103f (PC24 nearest, same as 0x007f) at 0x817330, and again at 0x8165ec (in 0x8165c3, via 0x816aac), before `Open` 0x803565 / `Play` 0x8034a0 (calls at 0x8173e4/0x8173f0) reach `synthInit` 0x80511c and `SetGlobals` 0x8057a5; the 0x143f `fldcw` at 0x80ff66 is a save/restore inside a 3D routine. Whole 300 s song bit-exact incl. the NaN mask at 0x007f; under 0x143f a finite post-song tail differs from 270 s (~3e-33) | high |
| fr-041 debris | 0x103f | PC24, nearest | `fldcw` 0x103f at 0x839dbf before the main-tune Start at 0x839eb4 (precalc 0x83889b); render 0x807ad4, ProcessMIDI 0x807ecb, SetGlobals 0x808196. Whole 429 s song bit-exact at 0x103f and 0x007f; PC53 nearest CWs give ~1.2e-7 | high |
| ino | 0x007f | PC24, nearest | Direct3D 9 `CreateDevice` without `FPU_PRESERVE` (ino.bin 0x10035ff to 0x100363d); synth init runs lazily from the audio callback, so the order against `CreateDevice` is not proven | moderate; the render is identical at 0x007f and 0x027f |
| brullwurfel | 0x1e3f | PC53, chop | `WinMain` `fldcw` at 0x40270b. Disk songs b0, b2 to b7, b9, b11 bit-exact at 0x1e3f with `brullwurfel` + PC53 chop (per-song flag clear, as the oracle runs them; b8, b10 only with that era, the hash DB keeps them on `fr022`; b1 has the flag set (`--patch 0x55ee70:01`) and is bit-exact with `RONAN_SHAPE_BRULLWURFEL`, its own ch15 speech routine) | high |
| any other (`--host-cw`) | default 0x027f | Win32 CRT default, PC53 nearest | `run_generic.py` without `--host-cw` picks the located `fldcw` or the D3D heuristic, see `--help` | |

`V2_HOST_CW` (hex) overrides any of these, e.g. `V2_HOST_CW=0x037f` for PC64.
Background: [ACCURACY.md](../docs/ACCURACY.md#host-control-word). The port's
matching modes are `Era::withHostFpu` (tables in `src/v2hostfpu_tables.h`, made
by [toolkit/hostfpu](../toolkit/hostfpu/README.md)).

## Sequencer coverage

The oracle runs the demo's own synth, but the sequencer around it is a copy
(`generic_oracle.c`, "V2M sequencer"), not the demo's own player. The deleted
per-demo harnesses drove the in-image players of fr08, flybye, fr014 and fr019.
Before they were deleted, the generic oracle and those players were measured
u32-identical over the whole songs for all seven (fr08 661 s, flybye 144 s,
fr014 136 s, fr019 400 s, candytron, kkrieger, 12dolls), so the copy is verified
equal to the period players for these songs. Future changes to the port's
sequencer are checked only against that copy.

The copy has no era or format-version handling, and `src/v2seq.cpp` has no era
rows: all `kDeltas` rows, including `PGMCHANGE_V0`, `TICK_BEFORE_SET` and
`SUBFRAME_RENDER`, live in the synth core, which the oracle does check. Sequencer
or loader behavior for a version or build outside the seven songs cannot be
checked by the oracle. See [ACCURACY.md](../docs/ACCURACY.md#how-to-verify).

## Adding a new demo

1. Get the zip, add it to `SOURCES.md` (sha256), add a row to `images.sh`
   (or `kkr_unpack.py` style if `era unpack` stops early) with the exe and
   image md5; check the image with `era carve` / `era assay`.
2. Carve the embedded v2m into `corpus/embedded/<song>.v2m`
   (`era carve <image> --extract I --out ...`) and record it in
   `corpus/embedded/PROVENANCE.md`.
3. `python3 oracle/run_generic.py <image> --dry-run` shows the located entry
   points, Ronan hook and `fldcw` sites. Find the host CW in the disassembly
   (`era disasm`): the last `fldcw` before the demo's `synthSetGlobals`, with no
   D3D `CreateDevice`/`Reset` in between; with none, the API default. Add it to
   the table above. A demo whose wrapper sets constants the synth needs gets a
   `--patch` (brullwurfel above).
4. Add a row to `fidelity/sweep.py` (`SONGS`: image, song, `hostcw`, thresholds,
   era), add the era to the hash DB (`src/v2eradb.h`, `test/eracheck.cpp`) or
   the port if new, render and compare. Add the song to the status table in
   [ACCURACY.md](../docs/ACCURACY.md#status).

## Debug taps

Localizing a divergence: channel solo, port variables, oracle environment.

**Channel solo, both sides.** `v2m_solo.py` rewrites the song itself, so the
oracle and the port render the same soloed file and are compared like any
other song:

    python3 oracle/v2m_solo.py in.v2m out.v2m --keep 3,4     # only channels 3 and 4 play
    python3 oracle/v2m_solo.py in.v2m out.v2m --mute 0,4     # all but 0 and 4
    python3 oracle/run_generic.py <image> --v2m out.v2m --out o.f32 --host-cw 0x... --secs 60
    build/portrender out.v2m p.f32 60 <era>

It zeroes the note-on velocity plane of every muted channel (the MIDI section
has the same layout in v0..v6, so any version works and the file stays
byte-identical elsewhere). Events, timing, song length, program changes,
controllers and all globals are unchanged; the muted channel sends note-off for
notes that are not sounding and never takes a voice. Checked on fr08 (v0),
fr014 (v3) and candytron (v5): the port renders the soloed file bit-identically
to the port's debug `V2SEQ_SOLO`, and the generic oracle matches the port on
it (fr08, candytron identical; fr014 differs only by a 1.8e-43 denormal tail).
It is not equivalent to the port's `chan_mask` (`portrender ... <mask>`) in
general: the mask silences output but the muted channels' notes still take voice
slots, so the kept notes land on other voices, which carry different retained
state (oscillator phase without keysync, filter, distortion and noise state,
the v6 `seeds[idx]`). The two can differ even without voice stealing. Use the
solo file for oracle-vs-port comparison, not the mask.

Port variables, compiled only without `NDEBUG`:

| variable | where | effect |
| --- | --- | --- |
| `V2SEQ_SOLO=<ch>` | `src/v2seq.cpp` | port: render one channel only |
| `KK_MUTECH=<ch>` | `src/v2core.cpp` | port: drop one channel |
| `V2_PATCHDUMP=<ch>`, `V2_CHANPARM=<ch>` | `src/v2core.cpp` | port: dump a channel's patch or parameters |
| `V2_MIXTAP`, `V2_CHANTRACE`, `V2_VCETAP` | `src/v2core.cpp` | port: tap the mix, channel or voice output |
| `V2_NOCOMP`, `V2_NOCHORUS` | `src/v2core.cpp` | port: bypass the channel compressor or chorus |

Oracle side (`oracle.h`, read by `generic_oracle`):

| variable | effect |
| --- | --- |
| `V2_HOST_CW` | override the host control word (hex) |
| `RONAN_DUMP=<file>` | dump Ronan's workspace after init |

Stage-level oracle probes (skip a channel-chain stage, dump voices, trace MIDI)
need a `generic_oracle` tap built on the `oracle_tap_*` helpers of `oracle.h`;
the removed per-demo harnesses had them hard-wired.
