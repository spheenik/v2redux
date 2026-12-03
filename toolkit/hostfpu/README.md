# toolkit: host-FPU tables

`toolkit/gen_hostfpu_tables.py` writes `src/v2hostfpu_tables.h`, the tables behind
`Era::withHostFpu` ([why](../../docs/ACCURACY.md#host-control-word)). They come
from the demos themselves: each demo image's own set routines (synthInit
constants, `syReverbSet`, `syModDelSet`, `syCompSet`) are called in-process under
a chosen host x87 control word over the full integer parameter range, and the
results are dumped.

- `gt.c`: 32-bit harness; maps the image and calls its set code per control word.
- `build.sh <candytron|kkrieger|12dolls|fr014|flybye|fr019|fr08|brullwurfel>`: builds
  `gt_<name>` with that image's addresses. Needs `gcc -m32`; takes `oracle.h`
  from `oracle/` (override with `V2_ORACLE_TOOLKIT`).
- `analyze.py`: turns the `gt_<name>` output into `tbl_<name>.json`.

The images come from `oracle/images.sh` (`fidelity/images/*.bin`). Then:

    python3 toolkit/gen_hostfpu_tables.py tbl_candytron.json tbl_kkrieger.json \
        tbl_fr014.json tbl_flybye.json tbl_12dolls.json tbl_brullwurfel.json

`toolkit/hostfpu/regen.sh` does all of it (builds and runs `gt` for the six images,
runs `analyze.py`, then the generator) and writes `src/v2hostfpu_tables.h`
(or `$V2_TABLES_OUT`); the regenerated header is byte-identical to the checked-in
one. The brullwurfel run needs the pre-write of the wrapper constant
`[0x55ee71]=0.25` (done by `build.sh`). `kPc53ChopLin` is selected by
`hostTable()` for `PC53_CHOP` when both `DELTA_NOISE_LCG_MSVC` and
`DELTA_OSC_FREQ_CONST` are old (`test/hostfpucheck` asserts it).

The control word each demo ran under is tabulated in
[oracle/README.md](../../oracle/README.md#host-x87-control-word). fr08 and fr019
run under PC24 nearest (0x007f), which needs no table.

Cross-checks made when the tables were generated: 20000 random parameter
vectors compared against the ground-truth dumps with 0 mismatches. The
generator takes candytron's table for PC24 round-down and fr014's for PC53 chop,
and asserts that kkrieger's and flybye's tables are identical to them.
