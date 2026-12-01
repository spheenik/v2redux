# Host-FPU ground-truth tools

How `src/v2hostfpu_tables.h` is produced. Each demo image's OWN set routines
(synthInit constants, global syReverbSet / syModDelSet / syCompSet) are called
in-process under chosen host x87 control words over the full integer parameter
range; the outputs are dumped as hex float bits / ints.

- `gt.c`      -- 32-bit harness (maps the image, calls the image's set code per CW)
- `build.sh`  -- `./build.sh <candytron|kkrieger|fr014|flybye|fr019|fr08>` -> `gt_<name>`
                 (per-image VAs/flags; needs `gcc -m32`; set env var
                 `V2_ORACLE_TOOLKIT` to the fr_public `v2/v2m/toolkit` dir
                 (the `oracle.h` include dir); errors out if unset)
- `analyze.py`-- turns the raw `gt_<name>` output into `tbl_<name>.json`
                 (tables, multi-input deps, outvol3d, validation, init, cpu)

Needs the gitignored period images (`fidelity/images/*.bin`; see
`fidelity/README.md`). Then regenerate the header:

    python3 toolkit/gen_hostfpu_tables.py tbl_candytron.json tbl_kkrieger.json \
        tbl_fr014.json tbl_flybye.json

Findings: CW 0x143f (PC24 round-down) = candytron + kkrieger; CW 0x1e3f
(PC53 chop) = fr014 + flybye; fr08 / fr019 = 0x007f (PC24 nearest, no table).
