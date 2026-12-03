#!/usr/bin/env python3
"""Fidelity sweep: render each corpus song through its genuine period-engine
oracle and through the v2redux port, and compare. This is the CORRECTNESS gate
that test/check.py (determinism only, sha256 vs port-generated baselines) can't
provide -- it is what would have caught the ch15-Ronan silencing bug.

The period images (fidelity/images/*.bin) and oracle harnesses
(fidelity/oracles/*) are gitignored (third-party code); oracle/images.sh and
oracle/build.sh regenerate them. See fidelity/README.md.

Usage:
  python3 fidelity/sweep.py [--lib build/libv2redux.a] [--secs 40]
  python3 fidelity/sweep.py --secs 240      # longer window
Exit code is nonzero if any song fails its correlation OR max|d| threshold.
max|d| = max abs sample difference over the stereo float output (full scale 1.0).
"""
import os, sys, subprocess, argparse
import numpy as np

FID  = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(FID)
SCR  = os.path.join(FID, "_scratch")
SR   = 44100

# style "c1": harness <image> <out.f32> <chunk> <secs>   (carves in-image v2m)
# style "c2": harness <image> <v2m>    <out.f32> <secs>   (takes a v2m arg)
# style "generic": oracle/run_generic.py <exe> --v2m <v2m> --out <out.f32> --host-cw <cw> --secs <secs>
#                  (the oracle is oracle/run_generic.py; image/song from fidelity/images/)
SONGS = [
    dict(name="fr08",      img="fr08.bin",      orc="c1_fr08",      style="c1",
         v2m="fr08.v2m",      era="fr08",         corr=0.9999, maxd=0,     note="bit-exact"),
    dict(name="flybye",    img="flybye.bin",    orc="c1_flybye",    style="c1",
         v2m="flybye.v2m",    era="flybye",       corr=0.9999, maxd=0,     note="bit-exact"),
    dict(name="fr014",     img="fr014.bin",     orc="c1_fr014",     style="c1",
         v2m="fr014.v2m",     era="fr014",        corr=0.999, maxd=0,     note="bit-exact"),
    dict(name="fr019",     img="fr019.bin",     orc="c1_fr019",     style="c1",
         v2m="fr019.v2m",     era="fr019",        corr=0.9999, maxd=1e-38, note="bit-exact to 392 s; denormal tail (docs/ACCURACY.md#fr019-denormal-tail)"),
    dict(name="candytron", img="candytron.bin", orc="c2_candytron", style="c2",
         v2m="candytron.v2m", era="candytron",    corr=0.9999, maxd=0,     note="bit-exact (Ronan x87-exact)"),
    dict(name="kkrieger",  img="kkrieger.bin",  orc="kkrieger",     style="c2",
         v2m="kkrieger.v2m",  era="kkrieger2004", corr=0.9999, maxd=0,      note="kkrieger2004 era; bit-exact (single-rounded fastatan/fastsin)"),
    # Werkkzeug1 (Quite "ino"): image + song come from quite_ino_afterparty.zip via
    # oracle/images.sh (optional; see oracle/SOURCES.md).
    # Port policy: non-finite oracle samples (ino's own synth goes NaN from 386.74 s)
    # must be exactly +0.0 in the port (Player sanitizes); every other sample
    # u32-identical; a non-finite port sample anywhere is a failure. The entry always
    # renders at least minsecs (NaN tail starts at 386.74 s) regardless of --secs.
    dict(name="ino",       img="ino.bin",       orc="run_generic.py", style="generic", hostcw="0x007f",
         v2m="ino.v2m",    v2mdir="images",     era="auto", corr=0.9999, maxd=0, minsecs=405,
         note="bit-exact; werkkzeug1 PC64_CHOP render, NaN tail -> 0",
         optional=True, skipmsg="fidelity/images/ino.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # Early-v5 old core (eras::fr022): fr-022 final and fr-027 run the 2000-2001
    # synth core inside a format-v5 file. Era comes from the hash DB (auto), host CW
    # 0x007f. Whole-song exact except the x87 denormal tail after the last note
    # (fr-022 from 345.07 s, max 5.8e-40; fr-027 from 438.6 s, max 3.6e-39), gated
    # like fr019's at 1e-38. Images from fr-022_final.zip / fr-027_final.zip via
    # oracle/images.sh (optional; oracle/SOURCES.md).
    dict(name="fr022",     img="fr022.bin",     orc="run_generic.py", style="generic", hostcw="0x007f",
         v2m="fr022_final.v2m", era="auto",     corr=0.9999, maxd=1e-38,
         note="bit-exact to 345 s; denormal tail (docs/ACCURACY.md#early-v5-old-core)",
         optional=True, skipmsg="fidelity/images/fr022.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    dict(name="fr027",     img="fr027.bin",     orc="run_generic.py", style="generic", hostcw="0x007f",
         v2m="fr027.v2m",  era="auto",          corr=0.9999, maxd=1e-38,
         note="bit-exact to 438 s; denormal tail (docs/ACCURACY.md#early-v5-old-core)",
         optional=True, skipmsg="fidelity/images/fr027.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    dict(name="12dolls",   img="12dolls.bin",   orc="12dolls",      style="c2",
         v2m="12dolls.v2m",   era="12dolls",      corr=0.9999, maxd=0,      note="bit-exact; kkrieger2004 + PC53_NEAREST (0x027f)",
         optional=True, skipmsg="zip dlz-dlls.zip not present; see oracle/SOURCES.md"),
]


def read_mono(path):
    x = np.nan_to_num(np.fromfile(path, dtype=np.float32), nan=0.0, posinf=0.0, neginf=0.0)
    return x[:len(x) // 2 * 2].reshape(-1, 2).mean(axis=1)


def max_abs_diff(path_a, path_b):
    """max|d| of the port (b) against the oracle (a). Compared as u32 bit
    patterns so NaN positions are exact: where the ORACLE is non-finite the
    port must be 0.0 (Player::render sanitizes), anywhere else the bits must be
    identical (else the abs difference counts; a non-finite port sample = inf)."""
    a = np.fromfile(path_a, dtype=np.float32)
    b = np.fromfile(path_b, dtype=np.float32)
    n = min(len(a), len(b))
    if not n:
        return 1.0
    a, b = a[:n], b[:n]
    a_bits, b_bits = a.view(np.uint32), b.view(np.uint32)
    oracle_nonfinite = ~np.isfinite(a)
    # oracle non-finite: the port must be exactly +0.0 (bits 0); else bit-identical
    same = np.where(oracle_nonfinite, b_bits == 0, a_bits == b_bits)
    port_nonfinite = ~np.isfinite(b)
    if same.all() and not port_nonfinite.any():
        return 0.0
    if port_nonfinite.any():
        return float("inf")
    with np.errstate(invalid="ignore"):
        d = np.abs(a[~same].astype(np.float64) - b[~same].astype(np.float64))
    d[~np.isfinite(d)] = np.inf          # oracle NaN but port != +0.0
    return float(np.max(d))


def corr_relrms(a, b):
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    va, vb = np.std(a), np.std(b)
    corr = float(np.corrcoef(a, b)[0, 1]) if va > 0 and vb > 0 else 0.0
    rms = float(np.sqrt(np.mean((a - b) ** 2)))
    peak = float(np.max(np.abs(a))) or 1e-9
    return corr, rms / peak


def build_portrender(lib):
    # next to the lib, not in the shared _scratch: a second build dir (e.g. a
    # v6-only one) must not overwrite the binary another build's run reuses
    out = os.path.join(os.path.dirname(os.path.abspath(lib)), "portrender")
    src = os.path.join(FID, "portrender.cpp")
    if os.path.exists(out) and os.path.getmtime(out) > max(os.path.getmtime(src),
                                                           os.path.getmtime(lib)):
        return out
    cmd = ["g++", "-std=c++17", "-O2", "-ffp-contract=off",
           "-I", os.path.join(ROOT, "src"), src, lib, "-o", out]
    subprocess.run(cmd, check=True)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib", default=os.path.join(ROOT, "build", "libv2redux.a"),
                    help="path to a Ronan-ON libv2redux.a (cmake -DV2_RONAN=ON)")
    ap.add_argument("--secs", type=float, default=40.0)
    args = ap.parse_args()
    os.makedirs(SCR, exist_ok=True)

    if not os.path.exists(args.lib):
        sys.exit("libv2redux.a not found: %s\n  build it: cmake -S . -B build "
                 "-DV2_RONAN=ON && cmake --build build --target v2redux" % args.lib)
    render = build_portrender(args.lib)

    fails = 0
    skipped = 0
    print("%-10s %-8s %-9s %-9s %-10s %s" % ("song", "verdict", "corr", "rel-rms", "max|d|", "note"))
    for s in SONGS:
        img = os.path.join(FID, "images", s["img"])
        if s["style"] == "generic":
            orc = os.path.join(ROOT, "oracle", s["orc"])
        else:
            orc = os.path.join(FID, "oracles", s["orc"])
        if s.get("v2mdir") == "images":
            v2m = os.path.join(FID, "images", s["v2m"])
        else:
            v2m = os.path.join(ROOT, "corpus", "embedded", s["v2m"])
        secs = "%g" % max(args.secs, s.get("minsecs", 0))
        for p in (img, orc, v2m):
            if not os.path.exists(p):
                if s.get("optional"):
                    print("%-10s SKIPPED  (%s)" % (s["name"], s.get("skipmsg", p))); skipped += 1; break
                print("%-10s MISSING  (%s)" % (s["name"], p)); fails += 1; break
        else:
            of = os.path.join(SCR, s["name"] + "_oracle.f32")
            pf = os.path.join(SCR, s["name"] + "_port.f32")
            if s["style"] == "generic":
                ocmd = [sys.executable, orc, img, "--v2m", v2m, "--out", of,
                        "--host-cw", s["hostcw"], "--secs", secs]
            elif s["style"] == "c1":
                ocmd = [orc, img, of, "4096", secs]
            else:
                ocmd = [orc, img, v2m, of, secs]
            subprocess.run(ocmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            subprocess.run([render, v2m, pf, secs, s["era"]],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            corr, relrms = corr_relrms(read_mono(of), read_mono(pf))
            maxd = max_abs_diff(of, pf)
            ok = corr >= s["corr"] and maxd <= s["maxd"]
            # max_abs_diff compares min(len): a truncated render must not pass.
            # The oracle stops where the song ends (the port keeps rendering
            # silence up to --secs; the c1 oracle may overshoot by < 1 chunk),
            # so: the port must cover the whole oracle, and both must reach minsecs.
            la, lb = os.path.getsize(of) // 4, os.path.getsize(pf) // 4
            need = int(s.get("minsecs", 0) * SR) * 2
            if min(la, lb) < need or lb < la - 2 * 4096:
                print("%-10s FAIL     render length: oracle %d, port %d floats (need >= %d, port covers oracle)" % (
                    s["name"], la, lb, need))
                ok = False
            fails += not ok
            print("%-10s %-8s %-9.5f %-9.5f %-10.3g %s" % (
                s["name"], "PASS" if ok else "FAIL", corr, relrms, maxd, s["note"]))

    print()
    total = len(SONGS) - skipped
    print("FIDELITY: %s (%d/%d songs match their oracle%s)" % (
        "OK" if fails == 0 else "FAIL", total - fails, total,
        ", %d skipped" % skipped if skipped else ""))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
