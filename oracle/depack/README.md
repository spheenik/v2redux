# oracle/depack

Offline tools that turn a demo executable into a flat image, its embedded
`.v2m` songs, and the addresses of its V2 synth. The oracle harnesses
(`../oracle.h`, `../harness/`) are described in [../README.md](../README.md).

## Modules

| file | purpose |
| --- | --- |
| `packers.py` | `detect_packer(exe)` + `unpack(exe)` (aPLib, kkrunchy, kkrunchy_k7, UPX, PE32 flatten) → flat image |
| `carve.py`   | `find_v2ms(image)` → embedded v2m spans (the canonical `findv2m3` parser) |
| `locate.py`  | `locate(image)` → auto-locate V2 synth exports, ABI (`sr_ret`), `rdtsc` sites, and host `fldcw` hints |
| `eras.py`    | `assay(image)` → era-delta constants/opcodes present in a synth image |
| `disasm.py`  | `disasm(image, va, n)` → decoded instructions (image base `0x400000`) |
| `tap.py`     | `read(image, va, type, n)` → typed data at a VA (static image peek; data-side of disasm) |
| `bufcmp.py`  | `compare(a, b, eps)` → oracle contract: `max|d|`/rms/divergence (numpy-accelerated) |
| `era`        | CLI front end: `era {detect|unpack|carve|locate|assay|disasm|tap|compare} <file>` |

## CLI

```
./era detect  <exe>                    # → aplib | kkrunchy | kkrunchy_k7 | upx | ruletool | none
./era unpack  <exe> <out.bin> [--flat] # depack to a flat image (--flat maps plain PE32 sections)
./era carve   <image.bin>              # list embedded v2m spans
./era carve   <image.bin> --extract i --out song.v2m
./era locate  <image.bin> [--base 0x.] # auto-locate V2 synth VAs, ABI, rdtsc, host fldcw hints
./era assay   <image.bin>              # era-delta const/opcode report
./era disasm  <image.bin> <va> [n]     # disassemble n insns at a VA
./era tap     <image.bin> <va> [type] [n]  # read typed data at a VA (u32/i32/f32/f64/u16/u8/hex)
./era compare <a.f32> <b.f32> [eps] # oracle contract: max|d|, rms, first divergence
```

### `era tap` (static) vs `oracle.h` taps (live)

`era tap` reads the unpacked image file: constants, header fields, the value at a
VA. It cannot read runtime data (oscillator, filter and voice buffers); those
exist only inside a running oracle and are read with the `oracle.h` helpers
(`oracle_buf`, `oracle_field_f32`, `oracle_tap_*`). A pointer slot the binary
fills at startup reads as 0 statically.

## Packer routes (`unpack`)

- **aplib** (`rygs and`/`packer.` stub) and **kkrunchy** (early single-section stub):
  the depacker stub runs under Unicorn. The image is mapped, emulation starts at
  the PE entry, the stub decompresses in place, and the run stops when it jumps to
  the unresolved OEP (`UC_ERR_INSN_INVALID`). The image at `0x400000` is dumped.
- **kkrunchy_k7** (PAQ8L MMX mixer) and **upx** (`UPX0`/`UPX1` or `UPX!`): unpacked
  under Unicorn with tiny PE Import Directory stubs (`LoadLibraryA`/`GetProcAddress`/
  `VirtualProtect`/`VirtualAlloc`/`VirtualFree`) so post-import un-filtering
  (`DisUnFilter`) completes before stopping on the OEP's first unmapped API call.
- **none** (conventional `.text/.rdata/...`): not packed — `unpack` returns the file
  image unchanged by default (for direct carving), or RVA-flattened with `--flat`.
- **ruletool** (`ruletool`/`resultat`, fr011): detected but **not** unpacked — raises
  a clear error. Reverse-engineering this earlier packer is out of scope.

## Oracle scaffold (`oracle.h`)

`oracle.h` runs natively (`-m32` on the host CPU), never under Unicorn. The V2
audio path uses x87 `fsin`/`fpatan`/`f2xm1`; the host x87 reproduces the demos'
results bit for bit, while QEMU/Unicorn rounds those instructions through
double (measured: `fsin` ~679 ULP, `f2xm1` ~1936, `fpatan` ~837). Unicorn is used
for unpacking only.

A harness includes `oracle.h`, supplies its image size, init/render VAs and rdtsc
sites, and drives the in-image player. Build:
`gcc -m32 -no-pie -O0 harness.c -o harness`.

`oracle.h` also reads data out of the running image:

- typed reads: `oracle_u32(va)`, `oracle_i32`, `oracle_f32_at`, `oracle_ptr`;
  buffers `oracle_buf(va)` (at va) and `oracle_bufptr(va)` (pointed to by va);
  `oracle_field_u32(base, off)` / `oracle_field_f32` (through a workspace pointer;
  0 if null).
- env-gated sinks: `oracle_tap t = oracle_tap_open("C1_OSC", "ch7.osc")` does
  nothing unless `C1_OSC` is set; then `oracle_tap_f32(&t, oracle_buf(VA), n)`,
  `oracle_tap_va`, `oracle_tap_bytes` stream to it; `oracle_tap_close` ends it.
- signal-chain tables: declare an array of `oracle_chan_tap` and call
  `oracle_taps_open(T, n, getenv("PFX"))`, then per render chunk
  `oracle_taps_reset`, `oracle_tap_add(&T[i], buf, n)`, `oracle_taps_dump`, and
  finally `oracle_taps_close`. Only the point where a live buffer is accumulated
  is per binary.

## Dependencies

- `unicorn` (tested 2.1.4): `unpack` for aPLib, kkrunchy, kkrunchy_k7 and UPX
  images, and `kkr_unpack.py`.
- `capstone` (tested 5.0.7): `disasm.py`, and `locate.py`, which the `era` CLI
  imports at startup, so `era` needs both packages installed.

Everything else (`carve`, `assay`, `tap`, `compare`, `detect`, plain-PE `unpack`)
is pure Python. Arch: `pacman -S python-unicorn python-capstone`.
