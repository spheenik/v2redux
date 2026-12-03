#!/usr/bin/env python3
"""Generate src/v2hostfpu_tables.h from the host-FPU ground-truth JSON dumps.

The JSONs (tbl_<image>.json) are produced by toolkit/hostfpu/ (gt.c +
analyze.py): each demo image's OWN set routines are run under the host x87
control word and every sensitive setup output is tabulated per integer
parameter value. See toolkit/hostfpu/README.md.

  PC24_DOWN    : CW 0x143f, from candytron (kkrieger asserted identical)
  PC53_CHOP    : CW 0x1e3f, from fr014    (flybye   asserted identical)
  PC53_NEAREST : CW 0x027f, from 12dolls  (v5 "lin" code variant, Win32 default)
  PC53_CHOP_V5 : CW 0x1e3f, from candytron (v5 "lin" code variant; fr-024/fr-029
                 run their v5 set code under this host CW). The candytron dump
                 must have been made with CWs 143f,1e3f,027f.
  PC53_CHOP_LIN: CW 0x1e3f, from brullwurfel (fr-028 musicdisk: v5 "lin" code
                 variant under the fr014/flybye-style host CW 0x1e3f)

Usage:
  python3 toolkit/gen_hostfpu_tables.py \
      tbl_candytron.json tbl_kkrieger.json tbl_fr014.json tbl_flybye.json \
      tbl_12dolls.json tbl_brullwurfel.json [-o src/v2hostfpu_tables.h]
"""
import argparse, json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (C++ field, JSON word, optional)
FIELDS = [
    ("rvGainc0",   "rv_gainc0",  False), ("rvGainc1", "rv_gainc1", False),
    ("rvGainc2",   "rv_gainc2",  False), ("rvGainc3", "rv_gainc3", False),
    ("rvGaina0",   "rv_gaina0",  False), ("rvGaina1", "rv_gaina1", False),
    ("rvGainin",   "rv_gainin",  False), ("rvDamp",   "rv_damp",   False),
    ("rvLowcut",   "rv_lowcut",  True),
    ("mdMfreq",    "md_mfreq",   False), ("mdMmaxoffs", "md_mmaxoffs", False),
    ("mdFbval",    "md_fbval",   False), ("mdDryout", "md_dryout", False),
    ("mdEffout",   "md_effout",  False),
    ("cpInvol",    "cp_invol",   False), ("cpAttack", "cp_attack", False),
    ("cpRelease",  "cp_release", False), ("cpDblen",  "cp_dblen",  False),
]


def load(path):
    with open(path) as f:
        return json.load(f)


def pick(a, b, cw, label):
    if a["tables"][cw] != b["tables"][cw] or a["outvol3d"][cw] != b["outvol3d"][cw] \
       or a["init"][cw] != b["init"][cw]:
        sys.exit("%s: %s and %s tables differ at CW %s" % (label, a["image"], b["image"], cw))
    return a


def hexv(h):
    return "0x%08xu" % int(h, 16)


def arr(vals, per_line=8):
    assert len(vals) == 128, len(vals)
    lines = []
    for i in range(0, 128, per_line):
        lines.append("    " + ", ".join(hexv(v) for v in vals[i:i + per_line]) + ",")
    return "{\n" + "\n".join(lines) + "\n  }"


def recon(T, G):
    """Integer mirror of hostfpu::outvol0Factored (header): truncated product."""
    if T == 0 or G == 0:
        return 0
    m1 = (T & 0x7fffff) | 0x800000
    m2 = (G & 0x7fffff) | 0x800000
    e = ((T >> 23) & 0xff) + ((G >> 23) & 0xff) - 127
    p = m1 * m2                       # 47 or 48 bits
    if p >= (1 << 47):
        m = p >> 24; e += 1
    else:
        m = p >> 23
    assert 0 < e < 255, "reconstruction leaves the normal range"
    return (e << 23) | (m & 0x7fffff)


def factorable(og0, og1):
    """outvol0[t][g] == recon(outvol0[t][64], outvol1[g]) for all 16384 entries?"""
    T = [int(r[64], 16) for r in og0]
    G = [int(v, 16) for v in og1]
    try:
        ok = all(recon(T[t], G[g]) == int(og0[t][g], 16)
                 for t in range(128) for g in range(128))
    except AssertionError:
        ok = False
    return ok, T


def fnv1a64(words):
    """FNV-1a 64 over uint32 words, each as 4 little-endian bytes."""
    h = 0xcbf29ce484222325
    for w in words:
        for sh in (0, 8, 16, 24):
            h ^= (w >> sh) & 0xff
            h = (h * 0x100000001b3) & 0xffffffffffffffff
    return h


def emit_set(name, d, cw, has_init):
    t = d["tables"][cw]
    o = d["outvol3d"][cw]
    out = ["inline constexpr Table %s = {\n" % name]
    for cf, jw, optional in FIELDS:
        if jw not in t:
            assert optional, jw
            out.append("  // %s: not traced for this variant (no low-cut stage)\n" % cf)
            out.append("  {0},\n")
            continue
        assert t[jw]["param"], jw
        out.append("  // %s <- %s (param %s)\n" % (cf, jw, t[jw]["param"]))
        out.append("  " + arr(t[jw]["values"]) + ",\n")
    og0 = o["autogain0"]["outvol[threshold][outgain]"]
    og1 = o["autogain1"]["outvol[threshold][outgain]"]
    assert len(og0) == 128 and all(len(r) == 128 for r in og0)
    assert all(r == og1[0] for r in og1), "autogain!=0 outvol depends on threshold"
    ok, T = factorable(og0, og1[0])
    # hash of the GROUND-TRUTH grid (JSON data, not the reconstruction),
    # [threshold][outgain] order; hostfpucheck recomputes it via outvol0()
    gh = fnv1a64(int(v, 16) for r in og0 for v in r)
    print("%s: outvol0 factorization %s" % (name, "HOLDS (16384/16384)" if ok else "FAILS -> full grid"),
          file=sys.stderr)
    if ok:
        out.append("  // cpThr[threshold] = outvol(autogain==0) at outgain 64; the full\n"
                   "  // [threshold][outgain] grid is rebuilt by hostfpu::outvol0 (asserted exact\n"
                   "  // over all 16384 entries by the generator)\n")
        out.append("  " + arr([ "%08x" % v for v in T]) + ",\n")
        out.append("  // cpOutvol1[outgain], autogain != 0\n  " + arr(og1[0]) + ",\n")
        out.append("  nullptr,\n")
        out.append("  0x%016xull,  // FNV-1a64 of the 16384 ground-truth outvol0 words\n" % gh)
        grid = ""
    else:
        out.append("  {0},  // cpThr unused (full grid kept)\n")
        out.append("  // cpOutvol1[outgain], autogain != 0\n  " + arr(og1[0]) + ",\n")
        out.append("  %s,\n" % (name + "Outvol0"))
        out.append("  0x%016xull,  // FNV-1a64 of the 16384 ground-truth outvol0 words\n" % gh)
        g = ["inline constexpr uint32_t %sOutvol0[128][128] = {  // [threshold][outgain], autogain == 0\n" % name]
        for r in og0:
            g.append(arr(r, 16).replace("{\n", "{\n  ", 1) + ",\n")
        g.append("};\n\n")
        grid = "".join(g)
    out.append("};\n\n")
    return grid + "".join(out)


OUTVOL0_FN = """// comp outvol for autogain == 0 at (threshold j, outgain k). Where the traced
// 2-D grid factors as outvol0[j][k] = trunc_f32(double(outvol0[j][64]) *
// double(outvol1[k])) (positive values: both round-down and chop truncate), it
// is rebuilt with pure integer bit-ops (24x24-bit mantissa product, truncated
// to 24 bits; portable, no FP mode / FMA dependence). The generator asserts the
// reconstruction over all 16384 entries per set; sets where it fails keep the
// full grid (cpOutvol0Full).
inline uint32_t outvol0(const Table &t, int j, int k)
{
  if (t.cpOutvol0Full)
    return t.cpOutvol0Full[j][k];
  const uint32_t a = t.cpThr[j], b = t.cpOutvol1[k];
  const uint64_t p = (uint64_t)((a & 0x7fffffu) | 0x800000u) *
                     (uint64_t)((b & 0x7fffffu) | 0x800000u);
  int e = (int)((a >> 23) & 0xffu) + (int)((b >> 23) & 0xffu) - 127;
  uint32_t m;
  if (p >= ((uint64_t)1 << 47)) { m = (uint32_t)(p >> 24); e++; }
  else                          { m = (uint32_t)(p >> 23); }
  return ((uint32_t)e << 23) | (m & 0x7fffffu);
}

"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("candytron"); ap.add_argument("kkrieger")
    ap.add_argument("fr014"); ap.add_argument("flybye")
    ap.add_argument("dolls12"); ap.add_argument("brull")
    ap.add_argument("-o", "--out", default=os.path.join(ROOT, "src", "v2hostfpu_tables.h"))
    a = ap.parse_args()
    c, k, f, b, d12, bw = (load(p) for p in (a.candytron, a.kkrieger, a.fr014, a.flybye,
                                             a.dolls12, a.brull))
    if c["cpu"] != f["cpu"] or c["cpu"] != k["cpu"] or c["cpu"] != b["cpu"] or c["cpu"] != d12["cpu"]:
        print("warning: CPU strings differ between dumps", file=sys.stderr)
    down = pick(c, k, "143f", "PC24_DOWN")
    chop = pick(f, b, "1e3f", "PC53_CHOP")
    init = down["init"]["143f"]  # cobase, lin, sin, cos, frame
    assert len(init) == 5 and init[4] == "00000080"

    hdr = []
    hdr.append("""// GENERATED FILE -- do not edit. Host x87 setup-mode tables for v2redux
// (Era::withHostFpu, see v2eras.h HostFpu).
//
// Source: each demo image's OWN synthInit / syReverbSet / syModDelSet /
// syCompSet code, run under the host x87 control word over the full integer
// parameter range (toolkit/hostfpu/gt.c + analyze.py).
//   PC24_DOWN    (CW 0x143f): %s, identical to %s  (v5 "lin" code variant)
//   PC53_CHOP    (CW 0x1e3f): %s, identical to %s  (v1/v3 no-lin code variant)
//   PC53_NEAREST (CW 0x027f): %s  (v5 "lin" code variant, Win32 default)
//   PC53_CHOP_V5 (CW 0x1e3f): %s  (v5 "lin" code variant, fr-024/fr-029 host CW)
//   PC53_CHOP_LIN(CW 0x1e3f): %s  (brullwurfel; "lin" code variant, host CW of fr-028)
// Ground-truth host CPU: %s
// Valid at 44100 Hz only. Entries are IEEE-754 binary32 bit patterns (ints for
// the integer words: mfreq, mmaxoffs, dblen), indexed by the integer parameter.
// Regenerate:
//   python3 toolkit/gen_hostfpu_tables.py tbl_candytron.json tbl_kkrieger.json \\
//       tbl_fr014.json tbl_flybye.json tbl_12dolls.json tbl_brullwurfel.json
// or end to end: toolkit/hostfpu/regen.sh
#ifndef V2HOSTFPU_TABLES_H_
#define V2HOSTFPU_TABLES_H_

#include <stdint.h>

namespace v2redux {
namespace hostfpu {

struct Table {
""" % (down["image"], k["image"], chop["image"], b["image"], d12["image"], c["image"], bw["image"], c["cpu"]))
    for cf, jw, optional in FIELDS:
        hdr.append("  uint32_t %s[128];\n" % cf)
    hdr.append("  uint32_t cpThr[128];     // outvol, autogain == 0, at outgain 64 (factored sets)\n")
    hdr.append("  uint32_t cpOutvol1[128]; // [outgain], autogain != 0\n")
    hdr.append("  const uint32_t (*cpOutvol0Full)[128]; // [threshold][outgain] grid, or nullptr if factored\n")
    hdr.append("  uint64_t cpOutvol0Hash; // FNV-1a 64 (4 LE bytes/word) of the ground-truth outvol0[threshold][outgain] grid\n};\n\n")
    hdr.append(OUTVOL0_FN)
    hdr.append("// PC24_DOWN init constants (synthInit / calcNewSampleRate), CW 0x143f.\n")
    hdr.append("inline constexpr uint32_t kPc24DownCobase = %s;\n" % hexv(init[0]))
    hdr.append("inline constexpr uint32_t kPc24DownLin    = %s;\n" % hexv(init[1]))
    hdr.append("inline constexpr uint32_t kPc24DownBoostSin = %s;\n" % hexv(init[2]))
    hdr.append("inline constexpr uint32_t kPc24DownBoostCos = %s;\n\n" % hexv(init[3]))
    init5 = c["init"]["1e3f"]
    assert len(init5) == 5 and init5[4] == "00000080"
    hdr.append("// PC53_CHOP_V5 init constants, CW 0x1e3f.\n")
    hdr.append("inline constexpr uint32_t kPc53ChopV5Cobase = %s;\n" % hexv(init5[0]))
    hdr.append("inline constexpr uint32_t kPc53ChopV5Lin    = %s;\n" % hexv(init5[1]))
    hdr.append("inline constexpr uint32_t kPc53ChopV5BoostSin = %s;\n" % hexv(init5[2]))
    hdr.append("inline constexpr uint32_t kPc53ChopV5BoostCos = %s;\n\n" % hexv(init5[3]))
    initl = bw["init"]["1e3f"]
    assert len(initl) == 5 and initl[4] == "00000080"
    hdr.append("// PC53_CHOP_LIN init constants (brullwurfel), CW 0x1e3f.\n")
    hdr.append("inline constexpr uint32_t kPc53ChopLinCobase = %s;\n" % hexv(initl[0]))
    hdr.append("inline constexpr uint32_t kPc53ChopLinLin    = %s;\n" % hexv(initl[1]))
    hdr.append("inline constexpr uint32_t kPc53ChopLinBoostSin = %s;\n" % hexv(initl[2]))
    hdr.append("inline constexpr uint32_t kPc53ChopLinBoostCos = %s;\n\n" % hexv(initl[3]))
    body = (emit_set("kPc24Down", down, "143f", True) +
            emit_set("kPc53Chop", chop, "1e3f", False) +
            emit_set("kPc53Nearest", d12, "027f", True) +
            emit_set("kPc53ChopV5", c, "1e3f", True) +
            emit_set("kPc53ChopLin", bw, "1e3f", True))
    tail = "}  // namespace hostfpu\n}  // namespace v2redux\n\n#endif\n"
    with open(a.out, "w") as fo:
        fo.write("".join(hdr) + body + tail)
    print("wrote", a.out)


if __name__ == "__main__":
    main()
