# oracle/ -- the demos' own V2 synths as ground truth

Each oracle is a small 32-bit Linux program that maps a demo's depacked image
at its original virtual address and calls the demo's own V2 synth code
in-process, replaying the demo's player glue (reset, MIDI tick, render). What
it renders is, by definition, what that build of V2 sounded like.
`fidelity/sweep.py` compares the port against these renderings. Terms: see the
[glossary](../docs/ACCURACY.md#glossary).

The demo images and the built harnesses contain third-party code and are not
committed (`fidelity/images/` and `fidelity/oracles/` are gitignored). Both are
regenerated from the original demo zips.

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
| `harness/c1_{fr08,flybye,fr014,fr019}.c` | one harness per 2000-2002 demo |
| `harness/c2_candytron.c`, `harness/c3_brullwurfel.c` | candytron (v5), brullwurfel (v5 musicdisk) |
| `v5_oracle.c` | v5 harness; `build.sh` builds it as `kkrieger` and `12dolls` with per-demo `-D` addresses |
| `generic_oracle.c` | runtime-configured oracle for any unpacked V2 binary (ABIs `sr_ret=8/16/20`, arbitrary base, `--host-cw`, `rdtsc` pinning, Ronan lyrics) |
| `run_generic.py` | driver for `generic_oracle`: unpack, locate the V2 exports, carve the song, render, optionally compare with the port. Host-CW selection is described in `--help`. Used by the sweep for ino, fr-022 final and fr-027. |
| `depack/` | static depackers, no Wine: the `era` CLI and `kkr_unpack.py` ([README](depack/README.md)) |
| `build.sh` | builds the 9 harnesses (`c1_fr08`, `c1_flybye`, `c1_fr014`, `c1_fr019`, `c2_candytron`, `c3_brullwurfel`, `kkrieger`, `12dolls`, `generic_oracle`) |
| `images.sh` | regenerates all images from the zips |
| `SOURCES.md` | zip origin and sha256 |

## Get the images

    oracle/images.sh                       # zips from your download dir (xdg-user-dir DOWNLOAD) -> fidelity/images/*.bin
    ZIPDIR=/path/to/zips oracle/images.sh [outdir]

`images.sh` unpacks fr08, flybye, fr014, fr019, candytron, brullwurfel, 12dolls
and ino with `depack/era unpack`, and kkrieger with `depack/kkr_unpack.py`
(kkrieger-beta's kkrunchy_k7 needs its import loop stubbed; image base
0x7c0000, all others 0x400000). 12dolls, ino and brullwurfel are optional: a
missing zip is skipped with a warning. ino also yields `ino.v2m`, the song
shipped beside the exe. Each image is md5-checked against the value in
`images.sh` and `SOURCES.md`. `stub stop: ...` lines from `era unpack` are the
normal end of the packer stub.

## Build

    oracle/build.sh [outdir]       # default fidelity/oracles; or env ORACLE_OUT

## Run (invocation styles)

    c1_<song>      <image> <out.f32> <chunk> <secs>     # carves the v2m embedded in the image
    c2_candytron   <image> <song.v2m> <out.f32> <secs>
    kkrieger       <image> <song.v2m> <out.f32> <secs>
    12dolls        <image> <song.v2m> <out.f32> <secs>
    c3_brullwurfel <image> <song.v2m> <out.f32> [secs]
    generic_oracle --image <image> --v2m <song.v2m> --out <out.f32> \
                   --init 0x... --glob 0x... --midi 0x... --rend 0x... \
                   [--base 0x400000] [--map-size 0x...] [--sr-ret 8|16|20] \
                   [--host-cw 0x027f] [--rdtsc 0x...,0x...] [--patch 0xVA:newhex[=oldhex] ...] \
                   [--lyrics 0x...] [--secs 40]
    python3 oracle/run_generic.py <exe_or_image> --out <out.f32> [--host-cw 0x...] [--compare-era auto]

**Security:** the eight per-demo harnesses execute only md5-pinned demo images
at hand-verified addresses. `generic_oracle` and `run_generic.py` jump into
auto-located native 32-bit x86 code of any `.exe` you give them, with your
privileges. Run them on trusted binaries only, or in a container or VM.

Output is interleaved stereo float32 at 44100 Hz. The songs are in
`corpus/embedded/` (ino's comes from `images.sh`). `python3 fidelity/sweep.py`
runs all of them except brullwurfel, which is a v5 cross-check only; see
[fidelity/README.md](../fidelity/README.md). Debug variables are listed in
[Debug taps](#debug-taps) and at the top of each harness.

`--patch 0xVA:newhex[=oldhex]` overwrites image bytes before init. With
`=oldhex` (same length) `generic_oracle` first checks the bytes at VA and exits
2 on mismatch; `run_generic.py` always passes it for its automatic ch15 Ronan
NOP. Address, size, `--host-cw` and `--patch` values reject trailing junk, signs
and out-of-range input; `--secs`, `--chunk` and `--sr-ret` are parsed leniently.

## Host x87 control word

Set-time code (`synthInit`/`synthSetGlobals`) runs under the demo host's x87
control word, not Linux's default 0x037f (PC64). Harnesses call
`oracle_load_host_cw(default, tag)` before the first call into the image. The
word is what the demo's host program had at that point. Where the demo has an
explicit `fldcw` it is the last one before `synthSetGlobals`; otherwise it is
the default of the API the demo initialises. The port stores the same value in
`src/v2eradb.h`.

| harness | CW | mode | provenance | confidence |
|---|---|---|---|---|
| kkrieger, c2_candytron | 0x143f | PC24, round down | explicit `fldcw` | high |
| c1_flybye, c1_fr014 | 0x1e3f | PC53, chop | explicit `fldcw`; no `CreateDevice`/`Reset` between it and the last `SetGlobals` | moderate-high |
| c1_fr08 | 0x007f | PC24, nearest | Direct3D 8 default | high |
| c1_fr019 | 0x007f | PC24, nearest | Direct3D 8 default | moderate |
| fr-022 final, fr-027 (`run_generic.py`; the sweep passes `--host-cw`) | 0x007f | PC24, nearest | Direct3D 8 default (both import `Direct3DCreate8`; the only `fldcw` sites are in render and ProcessMIDI, fr-022 0x40f280 to 0x40f50d, fr-027 0x40ec60 to 0x40eeed). Whole-song bit-exact at 0x007f; the chop mode 0x1e3f leaves a 1.6e-6 residual in fr-022 | moderate-high |
| 12dolls | 0x027f | PC53, nearest | Win32 CRT default; imports only KERNEL32, DSOUND, USER32 and has no `fldcw` outside render and ProcessMIDI | high |
| ino (`run_generic.py`; the sweep passes `--host-cw`) | 0x007f | PC24, nearest | Direct3D 9 `CreateDevice` without `FPU_PRESERVE` (ino.bin 0x10035ff to 0x100363d); synth init runs lazily from the audio callback, so the order against `CreateDevice` is not proven | moderate; the render is identical at 0x007f and 0x027f |
| c3_brullwurfel | not loaded | process default 0x037f | not traced | unknown |
| generic_oracle | `--host-cw`, default 0x027f | Win32 CRT default, PC53 nearest | | |

`V2_HOST_CW` (hex) overrides any of these, e.g. `V2_HOST_CW=0x037f` for PC64.
Background: [ACCURACY.md](../docs/ACCURACY.md#host-control-word). The port's
matching modes are `Era::withHostFpu` (tables in `src/v2hostfpu_tables.h`, made
by [toolkit/hostfpu](../toolkit/hostfpu/README.md)).

## Adding a new demo harness

1. Get the zip, add it to `SOURCES.md` (sha256), add a row to `images.sh`
   (or `kkr_unpack.py` style if `era unpack` stops early); check the image
   with `era carve` / `era assay`.
2. Carve the embedded v2m into `corpus/embedded/<song>.v2m`
   (`era carve <image> --extract I --out ...`) and record it in
   `corpus/embedded/PROVENANCE.md`.
3. Find the host CW in the disassembly (`era disasm`): the last `fldcw`
   before the demo's `synthSetGlobals`, with no D3D `CreateDevice`/`Reset`
   in between. Add it to the table above.
4. Write `harness/<name>.c` on `oracle.h`: locate synthInit / ProcessMIDI /
   SetGlobals / Render and the rdtsc seed sites by disasm, replay any demo
   globals the skipped wrapper would have set (brullwurfel: `[0x55ee71]=0.25`),
   call `oracle_load_host_cw`. For a v5 demo, prefer `v5_oracle.c` with
   `-D` addresses (see the kkrieger line in `build.sh`). Add to `build.sh`.
5. Add a row to `fidelity/sweep.py` (`SONGS`, thresholds, era), add the era
   to the port if new, render and compare. Add the song to the status table in
   [ACCURACY.md](../docs/ACCURACY.md#status).

## Debug taps

Environment variables read by the oracle harnesses and by the port. Those in
`src/` are compiled only without `NDEBUG`. They localize a divergence by
channel or stage.

| variable | where | effect |
| --- | --- | --- |
| `V2_HOST_CW` | `oracle/oracle.h` | override the demo host control word (hex) |
| `RONAN_DUMP=<file>` | `oracle/oracle.h` | dump Ronan's workspace after init |
| `C1_RONAN` | `c1_fr08.c`, `c1_flybye.c` | switch Ronan on in the harness |
| `C1_BRK` | `c1_fr08.c` | `int3` before rendering |
| `C2_NORONAN` | `c2_candytron.c` | switch Ronan off |
| `C2_CHUNK`, `C3_CHUNK`, `ORC_CHUNK` | `c2_candytron.c`, `c3_brullwurfel.c`, `v5_oracle.c` | render chunk size |
| `FR014_SOLO`, `FR019_SOLO`, `C3_SOLO` | `c1_fr014.c`, `c1_fr019.c`, `c3_brullwurfel.c` | render one channel only |
| `FR014_NOCOMP`, `FR014_NOBOOST`, `FR014_NODIST`, `FR014_NOCHORUS` | `c1_fr014.c` | skip one channel-chain stage |
| `FR014_NOISERAW`, `FR014_STAGE`, `FR014_DUMPVOX`, `FR014_BUFPEAK`, `FR019_BUFPEAK` | `c1_fr014.c`, `c1_fr019.c` | noise, stage, voice and buffer-peak probes; see the harness headers |
| `C3_VOICES`, `KK_MIDITRACE`, `KK_NORONAN`, `KK_VTRACE` | `c3_brullwurfel.c`, `v5_oracle.c` | voice, MIDI and Ronan probes |
| `V2SEQ_SOLO=<ch>` | `src/v2seq.cpp` | port: render one channel only |
| `KK_MUTECH=<ch>` | `src/v2core.cpp` | port: drop one channel |
| `V2_PATCHDUMP=<ch>`, `V2_CHANPARM=<ch>` | `src/v2core.cpp` | port: dump a channel's patch or parameters |
| `V2_MIXTAP`, `V2_CHANTRACE`, `V2_VCETAP` | `src/v2core.cpp` | port: tap the mix, channel or voice output |
| `V2_NOCOMP`, `V2_NOCHORUS` | `src/v2core.cpp` | port: bypass the channel compressor or chorus (the FR014 variables above do the same in the oracle) |
