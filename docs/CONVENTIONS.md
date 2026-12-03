# Coding conventions

For contributors. These rules keep the output bit-exact with the original
engines.

The original synths run the x87 at 24-bit precision (PC24): every ordinary
operation rounds its result to a 24-bit significand. An IEEE binary32 operation
on SSE or NEON rounds the same way, so plain `float` arithmetic reproduces the
original operation by operation, as long as nothing adds or removes precision.
This holds for the render path and `ProcessMIDI`. Set-time code (`synthInit`,
`synthSetGlobals`) ran under the demo host's own control word, which the
`HostFpu` tables model ([host control word](ACCURACY.md#host-control-word)).

## Build flags

`CMakeLists.txt` enforces these:

- `-ffp-contract=off` (MSVC `/fp:precise`). An FMA skips a rounding step.
- Never `-ffast-math`, `-Ofast` or `-funsafe-math-optimizations`. They
  reassociate, and linking `crtfastmath` turns on flush-to-zero, which breaks
  the subnormal envelopes of v0. `Player::open()` checks for this.
- SSE2 on 32-bit x86, never x87.
- `-frounding-math`, because the render path changes the rounding mode at run
  time ([render-time chop](ACCURACY.md#render-time-chop)).
- Output must be the same at every optimisation level.

## Code rules

1. **`float` in the audio path.** More precision than the original gives
   different bits. `double` is allowed only where the original used more:
   the kernels in `v2math.h`, polynomial coefficients that are `dq` constants in
   the asm (fastsin, fastatan), constants the asm loads as doubles, and `ronan.cpp`.
   Intermediate `double` expressions that the asm rounds per operation must be
   rounded per operation too ([single rounding](ACCURACY.md#single-rounding)).
2. **Literal suffixes.** `x * 0.5` promotes to double. Write `0.5f`.
3. **No approximating libm.** Do not call `exp`, `log`, `pow`, `sin`, `cos` or
   `atan` in engine code; use the `vm::` kernels. The libm functions that are
   exact or correctly rounded by definition are allowed: `sqrt(f)`, `fabs(f)`,
   `floor`, `trunc(f)`, `fmod(f)`, `ldexp(f)`, `frexp`, `rintf`, `lrint(f)`.
4. **Integer conversion.** A plain `(int)` cast truncates, while the asm's
   `fistp` rounds to nearest even and stores `0x80000000` on overflow. Use
   `vm::fistp` when the value can be out of range. `lrint`/`lrintf` is used
   where the value is always in range, such as the bitcrusher in `v2core.cpp`
   and the table indexing in `v2math.h`; it rounds to nearest even in the
   default rounding mode, like `fistp`, but its result is unspecified when the
   value is out of range.
5. **Keep the order of operations.** Accumulate in the asm's order; do not
   simplify sums or reassociate. Order is part of the result.
6. **Constants verbatim.** Copy `dd` and `dq` constants from the asm with their
   exact value and width. `vm::kFci12` is a 24-bit 0.083333333333f that is
   deliberately not 1/12.
7. **`long double` only in the PC64 path.** The `xr` type in `v2math.h` is
   `long double` on x86 GCC/Clang and `double` elsewhere. It is used only for
   `renderFpu = PC64_CHOP` (`eras::werkkzeug1`). Everything else is `float` and
   `double`, with no x87.
8. **`trisaw_flt`** in `v2core.cpp` is a typedef for the working type of the
   tri/saw/pulse oscillator helpers. It is `float`. Do not change it to `double`
   without re-running the sweep.

## Verification

`test/mathcheck` compares each `vm::` kernel with the real x87 sequence at
PC24. It runs on x86 only; the kernels are plain C++, so a pass there covers
every host. Run `ctest` after any change in `src/`. For changes that can alter
audio, also run the sweep ([how to verify](ACCURACY.md#how-to-verify)): a hash
change in `corpus_hashes` must be explained, and `test/baselines.sha256` is
updated only for an intended change.
