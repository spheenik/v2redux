# oracle/ -- the demos' own V2 synths as ground truth

Each oracle is a small 32-bit Linux program that maps a period demo's depacked
image at its original virtual address and calls the demo's **genuine** 2000-2004
synth/player code in-process (the harness replays the demo's player glue:
Reset, MIDI tick, render). Whatever it renders is by definition what that
build of V2 sounded like. `fidelity/sweep.py` compares the port against these
renderings.

The demo images and the built harness binaries are third-party code/derived
from it, so they are **not committed** (`fidelity/images/`, `fidelity/oracles/`
are gitignored). Both are fully regenerable from the original demo zips.

## Requirements

- 32-bit toolchain: `gcc -m32` that can link (Debian/Ubuntu `gcc-multilib`;
  Arch `lib32-glibc` + multilib gcc). `build.sh` checks and says so.
- python3 + `unicorn` (`pip install unicorn`; tested 2.1.4) for the depackers,
  `unzip`. numpy for `fidelity/sweep.py`.
- The demo zips (see `SOURCES.md` for exact files, sha256, origin).

## Layout

| path | what |
|---|---|
| `oracle.h` | shared scaffold: mmap image at its base, SEGV-safe stubs, rdtsc patching, live taps, host x87 CW loader |
| `harness/c1_{fr08,flybye,fr014,fr019}.c` | one harness per year-2000..2002 demo |
| `harness/c2_candytron.c`, `harness/c3_brullwurfel.c` | candytron (v5), brullwurfel (v5 musicdisk) |
| `v5_oracle.c` | generic v5 harness; `build.sh` builds it as `kkrieger` and `12dolls` with per-demo `-D` addresses |
| `generic_oracle.c` | runtime-configured oracle for any unpacked V2 binary (all ABIs `sr_ret=8/16/20`, arbitrary base, per-intro `--host-cw`, `rdtsc` pinning, Ronan lyrics) |
| `run_generic.py` | one-command driver: unpack (aPLib/kkrunchy/kkrunchy_k7/UPX/PE32), auto-locate V2 exports & `rdtsc`, carve `.v2m`, run `generic_oracle` (and optionally compare with `portrender`) |
| `depack/` | static depackers (no Wine): `era` CLI (`detect`/`unpack`/`carve`/`locate`/`assay`/`disasm`/`tap`/`compare`), `kkr_unpack.py` (kkrieger-beta) |
| `build.sh` | build all 9 harnesses |
| `images.sh` | regenerate all images from the zips |
| `SOURCES.md` | zip provenance and sha256 |

## Get the images

    oracle/images.sh                       # zips from ~/downloads -> fidelity/images/*.bin
    ZIPDIR=/path/to/zips oracle/images.sh [outdir]

It unpacks fr08, flybye, fr014, fr019, candytron, brullwurfel with
`depack/era unpack` and kkrieger with `depack/kkr_unpack.py` (kkrieger-beta's
kkrunchy_k7 needs its import loop stubbed so the split-stream un-filter runs;
image base is **0x7c0000**, all others 0x400000). Expected md5:

    fr08 2c1ebe7e...  flybye 8518a9df...  fr014 7a58590e...  fr019 88742368...
    candytron 02a860c3...  kkrieger 6048eeca...  12dolls a61f189d...  brullwurfel a2952d63...

(`stub stop: ...` lines from `era unpack` are the normal end of the packer stub.)

## Build

    oracle/build.sh [outdir]       # default fidelity/oracles; or env ORACLE_OUT

Produces `c1_fr08 c1_flybye c1_fr014 c1_fr019 c2_candytron c3_brullwurfel kkrieger 12dolls generic_oracle`.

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

**Security note:** unlike the seven corpus harnesses (which only execute
MD5-pinned demo images at hand-verified VAs), `generic_oracle` and
`run_generic.py` jump directly into auto-located native 32-bit x86 code from
arbitrary `.exe` binaries in-process with the user's privileges. Only run them
on trusted binaries or inside an isolated container/VM.

Output is interleaved stereo float32 at 44100 Hz. v2m files are in
`corpus/embedded/`. `python3 fidelity/sweep.py` drives all of them (brullwurfel
is not in the sweep; it is a v5 cross-check only). Debug env vars are documented
at the top of each harness (`C3_SOLO`, `C3_VOICES`, `KK_*`, `V2_CHANPARM`, ...).

`--patch 0xVA:newhex[=oldhex]` overwrites image bytes before init. With the
optional `=oldhex` (same length) `generic_oracle` first compares the image bytes
at VA and aborts with exit 2 on mismatch; `run_generic.py` always passes it for
its automatic ch15 Ronan NOP. Address, size, `--host-cw` and `--patch` values reject trailing junk, signs
and out-of-range input (`--secs`, `--chunk` and `--sr-ret` are parsed leniently).

`run_generic.py` host-CW selection (no `--host-cw`): located `fldcw` sites whose
PC/RC bits (`cw & 0x0f00`) agree are one class (most frequent value wins);
conflicting classes fall back to 0x027f with a WARNING. With no `fldcw` but a
d3d8/d3d9 reference in the image (heuristic: D3D `CreateDevice` without
`FPU_PRESERVE`) it uses 0x007f with a NOTICE.

## Host x87 control word

Set-time code (`synthInit`/`synthSetGlobals`) runs under the demo host's FPU
control word, not Linux's default 0x037f (PC64). Harnesses call
`oracle_load_host_cw(default, tag)` before the first call into the image:

| harness | CW | mode |
|---|---|---|
| kkrieger, c2_candytron | 0x143f | PC24, round down |
| c1_flybye, c1_fr014 | 0x1e3f | PC53, chop |
| c1_fr08, c1_fr019 | 0x007f | PC24, nearest |
| 12dolls | 0x027f | PC53, nearest (Win32 CRT default; no D3D / no `fldcw` before SetGlobals) |
| c3_brullwurfel | not loaded | process default 0x037f; brullwurfel's host CW was never traced |
| generic_oracle | `--host-cw` (default 0x027f) | Win32 CRT default PC53-nearest unless `--host-cw` or `V2_HOST_CW` is given |

Override with env `V2_HOST_CW` (hex), e.g. `V2_HOST_CW=0x037f` for the old
PC64 behaviour. Background: [`docs/ACCURACY.md`](../docs/ACCURACY.md#host-control-word).
The port's matching modes are `Era::withHostFpu` (`src/v2hostfpu_tables.h`).

## Adding a new demo harness

1. Get the zip, add it to `SOURCES.md` (sha256), add a row to `images.sh`
   (or `kkr_unpack.py` style if `era unpack` stops early); check the image
   with `era carve` / `era assay`.
2. Carve the embedded v2m into `corpus/embedded/<song>.v2m`
   (`era carve <image> --extract I --out ...`) and record it in
   `corpus/embedded/PROVENANCE.md`.
3. Find the host CW in the disassembly (`era disasm`): the last `fldcw`
   before the demo's `synthSetGlobals`, with no D3D `CreateDevice`/`Reset`
   in between. Note it in the table above.
4. Write `harness/<name>.c` on `oracle.h`: locate synthInit / ProcessMIDI /
   SetGlobals / Render and the rdtsc seed sites by disasm, replay any demo
   globals the skipped wrapper would have set (brullwurfel: `[0x55ee71]=0.25`),
   call `oracle_load_host_cw`. For a v5 demo, prefer `v5_oracle.c` with
   `-D` addresses (see the kkrieger line in `build.sh`). Add to `build.sh`.
5. Add a row to `fidelity/sweep.py` (`SONGS`, thresholds, era), add the era
   to the port if new, render, compare, and record the baseline in
   `fidelity/README.md`.

## Debug taps

Environment variables read by the oracle harnesses and by debug builds of the
port (`#ifndef NDEBUG` in `src/v2core.cpp`). Meant for localizing a divergence
by channel or stage, not for normal use.

| variable | where | effect |
| --- | --- | --- |
| `V2_HOST_CW` | `oracle/oracle.h` | override the demo host control word (hex) |
| `RONAN_DUMP=<file>` | `oracle/oracle.h` | dump Ronan's workspace after init |
| `C1_RONAN`, `C2_NORONAN` | `c1_fr08.c`, `c1_flybye.c`, `c2_candytron.c` | switch Ronan on (c1) or off (c2) in the harness |
| `C2_CHUNK`, `C3_CHUNK` | `c2_candytron.c`, `c3_brullwurfel.c` | render chunk size |
| `FR014_SOLO`, `FR019_SOLO`, `C3_SOLO` | `c1_fr014.c`, `c1_fr019.c`, `c3_brullwurfel.c` | render one channel only |
| `V2SEQ_SOLO=<ch>` | `src/v2seq.cpp` | port: render one channel only |
| `V2_PATCHDUMP=<ch>`, `V2_CHANPARM=<ch>` | `src/v2core.cpp` | port: dump a channel's patch or parameters |
| `V2_MIXTAP`, `V2_CHANTRACE`, `V2_VCETAP` | `src/v2core.cpp` | port: tap the mix, channel or voice output |
| `V2_NOCOMP`, `V2_NOCHORUS` | `src/v2core.cpp` | port: bypass a stage |
