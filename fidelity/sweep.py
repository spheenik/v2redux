#!/usr/bin/env python3
"""Fidelity sweep: render each corpus song through its genuine period-engine
oracle and through the v2redux port, and compare. This is the CORRECTNESS gate
that test/check.py (determinism only, sha256 vs port-generated baselines) can't
provide -- it is what would have caught the ch15-Ronan silencing bug.

The period images (fidelity/images/*.bin) and the oracle binary
(fidelity/oracles/generic_oracle, or $ORACLE_OUT) are gitignored (third-party code / build
output); oracle/images.sh and oracle/build.sh regenerate them. See fidelity/README.md.

Usage:
  python3 fidelity/sweep.py [--lib build/libv2redux.a] [--secs 40]
  python3 fidelity/sweep.py --secs 240      # longer window
  python3 fidelity/sweep.py --only fr041,brullwurfel_b11
Samples after the last one above 1e-30 (post-song denormal tail) are not compared.
Exit code is nonzero if any song fails its correlation OR max|d| threshold.
max|d| = max abs sample difference over the stereo float output (full scale 1.0).
"""
import os, sys, subprocess, argparse, tempfile, shutil, fcntl
import numpy as np

FID  = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(FID)
SCR  = os.path.join(FID, "_scratch")
SR   = 44100
RUNGEN = os.path.join(ROOT, "oracle", "run_generic.py")
# ORACLE_OUT (same variable as oracle/build.sh) selects the oracle build directory
ORACLE_DIR = os.environ.get("ORACLE_OUT") or os.path.join(FID, "oracles")
ORACLE = os.path.join(ORACLE_DIR, "generic_oracle")
ORACLE_SRC = [os.path.join(ROOT, "oracle", n) for n in ("generic_oracle.c", "oracle.h", "build.sh")]

# Every song goes through the one generic oracle:
#   oracle/run_generic.py <image> --v2m <v2m> --out <out.f32> --host-cw <cw> --secs <secs>
# which locates the synth entry points (and the Ronan lyrics hook, ch15 NOP patch)
# itself. hostcw is the demo's traced host x87 CW, passed explicitly (the heuristic
# is only a fallback); the port side reads it from the hash DB (era="auto") or the
# named profile in era.
SONGS = [
    dict(name="fr08",      img="fr08.bin",
         v2m="fr08.v2m",      hostcw="0x007f", era="fr08",         corr=0.9999, maxd=0,     note="bit-exact"),
    dict(name="flybye",    img="flybye.bin",
         v2m="flybye.v2m",    hostcw="0x1e3f", era="flybye",       corr=0.9999, maxd=0,     note="bit-exact"),
    dict(name="fr014",     img="fr014.bin",
         v2m="fr014.v2m",     hostcw="0x1e3f", era="fr014",        corr=0.999, maxd=0,     note="bit-exact"),
    dict(name="fr019",     img="fr019.bin",
         v2m="fr019.v2m",     hostcw="0x007f", era="fr019",        corr=0.9999, maxd=0,     note="bit-exact (post-song denormal tail not compared; docs/ACCURACY.md#fr019-denormal-tail)"),
    dict(name="candytron", img="candytron.bin",
         v2m="candytron.v2m", hostcw="0x143f", era="candytron",    corr=0.9999, maxd=0,     note="bit-exact (Ronan x87-exact)"),
    dict(name="kkrieger",  img="kkrieger.bin",
         v2m="kkrieger.v2m",  hostcw="0x143f", era="kkrieger2004", corr=0.9999, maxd=0,      note="kkrieger2004 era; bit-exact (single-rounded fastatan/fastsin)"),
    # Werkkzeug1 (Quite "ino"): image + song come from quite_ino_afterparty.zip via
    # oracle/images.sh (optional; see oracle/SOURCES.md).
    # Port policy: non-finite oracle samples (ino's own synth goes NaN from 386.74 s)
    # must be exactly +0.0 in the port (Player sanitizes); every other sample
    # u32-identical; a non-finite port sample anywhere is a failure. The entry always
    # renders at least minsecs (NaN tail starts at 386.74 s) regardless of --secs.
    dict(name="ino",       img="ino.bin",       hostcw="0x007f",
         v2m="ino.v2m",    v2mdir="images",     era="auto", corr=0.9999, maxd=0, minsecs=405,
         note="bit-exact; werkkzeug1 PC64_CHOP render, NaN tail -> 0",
         optional=True, skipmsg="fidelity/images/ino.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # Early-v5 old core (eras::fr022): fr-022 final and fr-027 run the 2000-2001
    # synth core inside a format-v5 file. Era comes from the hash DB (auto), host CW
    # 0x007f. Whole-song exact except the x87 denormal tail after the last note
    # (fr-022 from 345.07 s, max 5.8e-40; fr-027 from 438.6 s, max 3.6e-39), which the
    # sweep does not compare (audible_end). Images from fr-022_final.zip / fr-027_final.zip via
    # oracle/images.sh (optional; oracle/SOURCES.md).
    dict(name="fr022",     img="fr022.bin",     hostcw="0x007f",
         v2m="fr022_final.v2m", era="auto",     corr=0.9999, maxd=0,
         note="bit-exact (post-song denormal tail not compared; docs/ACCURACY.md#early-v5-old-core)",
         optional=True, skipmsg="fidelity/images/fr022.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    dict(name="fr027",     img="fr027.bin",     hostcw="0x007f",
         v2m="fr027.v2m",  era="auto",          corr=0.9999, maxd=0,
         note="bit-exact (post-song denormal tail not compared; docs/ACCURACY.md#early-v5-old-core)",
         optional=True, skipmsg="fidelity/images/fr027.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # v3 party versions on the fr014 engine (hash DB: eras::fr014 + traced host CW).
    dict(name="fr022_party", img="fr022_party.bin", hostcw="0x1e3f",
         v2m="fr022_party.v2m", era="auto",     corr=0.9999, maxd=0,
         note="bit-exact; fr014 engine + PC53_CHOP (fldcw 0x1e3f @0x40dfb5)",
         optional=True, skipmsg="fidelity/images/fr022_party.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    dict(name="farbomat",  img="farbomat.bin",  hostcw="0x007f",
         v2m="farbomat.v2m", era="auto",        corr=0.9999, maxd=0,
         note="bit-exact; fr014 engine + PC24_NEAREST (no fldcw, D3D8 default)",
         optional=True, skipmsg="fidelity/images/farbomat.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # v5 candytron engine under host CW 0x1e3f (PC53 chop; hash DB: candytron +
    # HOSTFPU_PC53_CHOP). Images from fr024.zip / fr029.zip via oracle/images.sh.
    dict(name="fr024",     img="fr024.bin",     hostcw="0x1e3f",
         v2m="fr024.v2m",  era="auto",          corr=0.9999, maxd=0,
         note="bit-exact; candytron + PC53_CHOP (fldcw 0x1e3f)",
         optional=True, skipmsg="fidelity/images/fr024.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    dict(name="fr029",     img="fr029.bin",     hostcw="0x1e3f",
         v2m="fr029.v2m",  era="auto",          corr=0.9999, maxd=0,
         note="bit-exact; candytron + PC53_CHOP (fldcw 0x1e3f)",
         optional=True, skipmsg="fidelity/images/fr029.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # fr-028 brullwurfel musicdisk: its own engine (eras::brullwurfel) under the WinMain
    # host CW 0x1e3f (fldcw @0x40270b). The disk's DSound wrapper normally stores the
    # osc-phase constant 0.25 at 0x55ee71; the oracle skips the wrapper, so --patch
    # replays it (without it every osc frequency collapses -> silence). Song b0
    # (hash DB: brullwurfel + PC53_CHOP). Image from fr-028.zip via oracle/images.sh.
    dict(name="brullwurfel", img="brullwurfel.bin", hostcw="0x1e3f",
         v2m="brullwurfel.v2m", era="auto",     corr=0.9999, maxd=0,
         patch="0x55ee71:0000803e",
         note="bit-exact; brullwurfel core + PC53_CHOP (fldcw 0x1e3f @0x40270b)",
         optional=True, skipmsg="fidelity/images/brullwurfel.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # b1 = fr08 main re-exported v5: the only disk song with the song-table flag
    # byte set, so the disk runs its own ch15 speech routine (0x405701). The oracle
    # bypasses the loader that copies the flag, so 0x55ee70:01 sets it.
    dict(name="brullwurfel_b1", img="brullwurfel.bin", hostcw="0x1e3f",
         v2m="brullwurfel_b1.v2m", era="auto", corr=0.9999, maxd=0,
         patch="0x55ee71:0000803e 0x55ee70:01", minsecs=700,
         note="bit-exact; brullwurfel + ch15 speech routine (RONAN_SHAPE_BRULLWURFEL), flag set",
         optional=True, skipmsg="fidelity/images/brullwurfel.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # b11 (fr-021 unreleased; image 0x4bb960, not in the disk's song table): the only
    # real song using channel comp RMS + MONO (ch2 pgm2, ch13 pgm13). Song 253.2 s, but
    # the FX tail never decays below audibility (still audible at 1500 s, measured exact
    # over that window), so the entry renders a fixed minsecs=1500: long enough to
    # cover the song plus its slow tail ~5x over, the cost being ~0.5 GB of f32 per
    # side (deleted on pass). Header flag byte 0 -> no ch15 routine, like b0.
    dict(name="brullwurfel_b11", img="brullwurfel.bin", hostcw="0x1e3f",
         v2m="brullwurfel_b11.v2m", era="auto", corr=0.9999, maxd=0,
         patch="0x55ee71:0000803e", minsecs=1500,
         note="bit-exact; brullwurfel + PC53_CHOP; channel comp RMS+MONO (ch2, ch13)",
         optional=True, skipmsg="fidelity/images/brullwurfel.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    dict(name="12dolls",   img="12dolls.bin",   hostcw="0x027f",
         v2m="12dolls.v2m",   era="12dolls",      corr=0.9999, maxd=0,      note="bit-exact; eras::v5public + PC53_NEAREST (0x027f)",
         optional=True, skipmsg="zip dlz-dlls.zip not present; see oracle/SOURCES.md"),
    # fr-044 patient zero (Simulaatio 2005; kkrunchy_k7, base 0x7d0000): kkrieger2004
    # engine under the D3D9 default CW 0x007f (no host fldcw). The song's master output
    # goes NaN at 228.3 s (ch11 channel comp RMS<0 -> fsqrt NaN, level check @0x804af2),
    # like ino: same NaN policy (oracle non-finite -> port exactly +0.0, rest u32-identical).
    # minsecs covers the whole 300 s song. Image from fr-044_patient_zero.zip via oracle/images.sh.
    dict(name="fr044",     img="fr044.bin",     hostcw="0x007f",
         v2m="pzero_fr044.v2m", era="kkrieger2004+hostfpu=nearest", corr=0.9999, maxd=0, minsecs=300,
         note="bit-exact; kkrieger2004 + PC24_NEAREST (0x007f), NaN tail -> 0",
         optional=True, skipmsg="fidelity/images/fr044.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # fr-041 debris (Breakpoint 2007; kkrunchy_k7, base 0x790000): the v6 release2004
    # synth with the old rdtsc seeding (hash DB: release2004 + DELTA_RDTSC_SEED old +
    # PC24_NEAREST), host `fldcw` 0x103f @0x839dbf before the main-tune Start. The
    # song is 429.4 s (+2 s tail); minsecs covers all of it. Covers the Moog filter
    # (lo/hi), AuxA osc and aux A send/receive; Aux B (osc, send, receive) is
    # covered by spherical, not by this song.
    # Image from fr-041_debris.zip via oracle/images.sh (the unpack takes ~100 s).
    dict(name="fr041",     img="fr041.bin",     hostcw="0x103f",
         v2m="debris_fr041.v2m", era="auto",    corr=0.9999, maxd=0, minsecs=435,
         note="bit-exact; release2004 + RDTSC_SEED old + PC24_NEAREST (fldcw 0x103f @0x839dbf)",
         optional=True, skipmsg="fidelity/images/fr041.bin not present; run oracle/images.sh (zip: oracle/SOURCES.md)"),
    # Third-party 1.5-core productions (regression coverage for features that only
    # they exercise). Image + carved song come from oracle/images.sh (FETCH=1
    # downloads the zips; provenance in oracle/SOURCES.md); no third-party song is
    # committed. Era from the hash DB (auto); host CW traced per exe.
    # spark (Rebels, Evoke 2010): LFO sample&hold (the rdtsc-seeded S&H, pinned 0).
    dict(name="spark",     img="spark.bin",     hostcw="0x027f",
         v2m="spark.v2m",  v2mdir="images",     era="auto", corr=0.9999, maxd=0, minsecs=230,
         note="bit-exact; LFO S&H (rdtsc seed 0), keysync",
         optional=True, skipmsg="fidelity/images/spark.bin not present; run oracle/images.sh (FETCH=1; oracle/SOURCES.md)"),
    # spherical (wayfinder, Breakpoint 2009): Aux B osc (ch14 pgm15), aux B sends (ch2,
    # ch3, ch8) and aux B receive (ch14), Moog filter, keysync full.
    dict(name="spherical", img="spherical.bin", hostcw="0x027f",
         v2m="spherical.v2m", v2mdir="images",  era="auto", corr=0.9999, maxd=0, minsecs=250,
         note="bit-exact; Aux B + Moog + keysync full",
         optional=True, skipmsg="fidelity/images/spherical.bin not present; run oracle/images.sh (FETCH=1; oracle/SOURCES.md)"),
    # scottie (Nonoil & System K, Revision 2012): Moog filter, keysync full.
    dict(name="scottie",   img="scottie.bin",   hostcw="0x007f",
         v2m="scottie.v2m", v2mdir="images",    era="auto", corr=0.9999, maxd=0, minsecs=215,
         note="bit-exact; Moog + keysync full",
         optional=True, skipmsg="fidelity/images/scottie.bin not present; run oracle/images.sh (FETCH=1; oracle/SOURCES.md)"),
    # TO-MA-TO (Map + Dgazz, Revision 2011): global compressor (RMS + mono).
    dict(name="tomato",    img="tomato.bin",    hostcw="0x007f",
         v2m="tomato.v2m", v2mdir="images",     era="auto", corr=0.9999, maxd=0, minsecs=165,
         note="bit-exact; global compressor RMS + mono",
         optional=True, skipmsg="fidelity/images/tomato.bin not present; run oracle/images.sh (FETCH=1; oracle/SOURCES.md)"),
    # Applied Mediocrity (KakiArts, Evoke 2009; music Tristan): light CC4 Ronan reset,
    # the fist pow, ch7 Moog HP.
    dict(name="applied",   img="applied.bin",   hostcw="0x027f",
         v2m="applied.v2m", v2mdir="images",    era="auto", corr=0.9999, maxd=0, minsecs=198,
         note="bit-exact; light CC4 Ronan reset, fist pow, ch7 Moog HP",
         optional=True, skipmsg="fidelity/images/applied.bin not present; run oracle/images.sh (FETCH=1; oracle/SOURCES.md)"),
    # muddle in the artificial universe (Abyss-Connection, Breakpoint 2006; music DaFunk):
    # Werkkzeug1 core: Ronan under PC64+chop (Xr policy), the xr64 pan law.
    dict(name="muddle",    img="muddle.bin",    hostcw="0x007f",
         v2m="muddle.v2m", v2mdir="images",     era="auto", corr=0.9999, maxd=0, minsecs=205,
         note="bit-exact; werkkzeug1 Ronan PC64+chop, xr64 pan law",
         optional=True, skipmsg="fidelity/images/muddle.bin not present; run oracle/images.sh (FETCH=1; oracle/SOURCES.md)"),
]


def read_mono(x):
    x = np.nan_to_num(x, nan=0.0, posinf=0.0, neginf=0.0)
    return x[:len(x) // 2 * 2].reshape(-1, 2).mean(axis=1)


TAIL_EPS = 1e-30   # below this (-600 dB) a render is the post-song x87 denormal tail

def audible_end(a, b):
    """Index just past the last sample either render holds above TAIL_EPS. The
    oracle renders the whole --secs window; past the song's end the FX tails decay
    into x87 denormals (< 1e-30), where the port's SSE arithmetic differs. That
    region is not compared (docs/ACCURACY.md#fr019-denormal-tail)."""
    n = min(len(a), len(b))
    with np.errstate(invalid="ignore"):
        loud = np.nonzero((np.abs(a[:n]) > TAIL_EPS) | (np.abs(b[:n]) > TAIL_EPS) |
                          ~np.isfinite(a[:n]) | ~np.isfinite(b[:n]))[0]
    return int(loud[-1]) + 1 if len(loud) else 0   # 0: nothing audible at all


def max_abs_diff(a, b):
    """max|d| of the port (b) against the oracle (a), float32 arrays already cut
    to the audible region. Compared as u32 bit
    patterns so NaN positions are exact: where the ORACLE is non-finite the
    port must be 0.0 (Player::render sanitizes), anywhere else the bits must be
    identical (else the abs difference counts; a non-finite port sample = inf)."""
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


def _oracle_fresh():
    return os.path.exists(ORACLE) and os.path.getmtime(ORACLE) >= max(map(os.path.getmtime, ORACLE_SRC))


def ensure_oracle():
    """Rebuild generic_oracle (oracle/build.sh) when missing or older than its
    sources. Serialized with a lock file so concurrent sweeps do not build into
    the same output at once; the second one finds it fresh and skips."""
    if _oracle_fresh():
        return
    os.makedirs(ORACLE_DIR, exist_ok=True)
    with open(os.path.join(ORACLE_DIR, ".build.lock"), "w") as lk:
        fcntl.flock(lk, fcntl.LOCK_EX)
        if _oracle_fresh():          # another sweep built it while we waited
            return
        print("sweep: (re)building generic_oracle via oracle/build.sh", file=sys.stderr)
        r = subprocess.run(["sh", os.path.join(ROOT, "oracle", "build.sh"), ORACLE_DIR])
        if r.returncode or not os.path.exists(ORACLE):
            sys.exit("generic_oracle missing and oracle/build.sh failed (needs gcc -m32)")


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
    ap.add_argument("--only", help="comma-separated song names to run (default: all)")
    args = ap.parse_args()
    os.makedirs(SCR, exist_ok=True)
    # per-run scratch: concurrent sweeps must not delete each other's renders
    run_dir = tempfile.mkdtemp(prefix="run_", dir=SCR)

    if not os.path.exists(args.lib):
        sys.exit("libv2redux.a not found: %s\n  build it: cmake -S . -B build "
                 "-DV2_RONAN=ON && cmake --build build --target v2redux" % args.lib)
    ensure_oracle()
    render = build_portrender(args.lib)

    fails = 0
    skipped = 0
    kept = []
    print("%-10s %-8s %-9s %-9s %-10s %s" % ("song", "verdict", "corr", "rel-rms", "max|d|", "note"))
    only = set(args.only.split(",")) if args.only else None
    songs = [s for s in SONGS if only is None or s["name"] in only]
    if only and len(songs) != len(only):
        sys.exit("--only: unknown song name(s): %s" % ", ".join(sorted(only - {s["name"] for s in SONGS})))
    for s in songs:
        img = os.path.join(FID, "images", s["img"])
        if s.get("v2mdir") == "images":
            v2m = os.path.join(FID, "images", s["v2m"])
        else:
            v2m = os.path.join(ROOT, "corpus", "embedded", s["v2m"])
        secs = "%g" % max(args.secs, s.get("minsecs", 0))
        for p in (img, v2m):
            if not os.path.exists(p):
                if s.get("optional"):
                    print("%-10s SKIPPED  (%s)" % (s["name"], s.get("skipmsg", p))); skipped += 1; break
                print("%-10s MISSING  (%s)" % (s["name"], p)); fails += 1; break
        else:
            of = os.path.join(run_dir, s["name"] + "_oracle.f32")
            pf = os.path.join(run_dir, s["name"] + "_port.f32")
            ocmd = [sys.executable, RUNGEN, img, "--v2m", v2m, "--out", of,
                    "--host-cw", s["hostcw"], "--secs", secs,
                    "--oracle", ORACLE]
            for pt in s.get("patch", "").split():
                ocmd += ["--patch", pt]
            subprocess.run(ocmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            subprocess.run([render, v2m, pf, secs, s["era"]],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            fa = np.fromfile(of, dtype=np.float32)
            fb = np.fromfile(pf, dtype=np.float32)
            end = (audible_end(fa, fb) + 1) // 2 * 2   # round up to a whole stereo frame
            if end == 0:
                print("%-10s FAIL     nothing audible in either render (oracle %d, port %d floats)" % (
                    s["name"], len(fa), len(fb)))
                fails += 1
                kept.extend([of, pf])
                continue
            corr, relrms = corr_relrms(read_mono(fa[:end]), read_mono(fb[:end]))
            maxd = max_abs_diff(fa[:end], fb[:end])
            ok = corr >= s["corr"] and maxd <= s["maxd"]
            # max_abs_diff compares min(len): a truncated render must not pass.
            # The oracle renders the whole --secs window and may overshoot it by
            # less than one chunk, so: the port must cover the oracle (within one
            # chunk), and both must reach minsecs.
            la, lb = os.path.getsize(of) // 4, os.path.getsize(pf) // 4
            need = int(s.get("minsecs", 0) * SR) * 2
            if min(la, lb) < need or lb < la - 2 * 4096:
                print("%-10s FAIL     render length: oracle %d, port %d floats (need >= %d, port covers oracle)" % (
                    s["name"], la, lb, need))
                ok = False
            fails += not ok
            if ok:                  # up to ~529 MB each (b11, 1500 s)
                for f in (of, pf):
                    os.remove(f)
            else:                   # keep the evidence of a failure
                kept.extend([of, pf])
            print("%-10s %-8s %-9.5f %-9.5f %-10.3g %s" % (
                s["name"], "PASS" if ok else "FAIL", corr, relrms, maxd, s["note"]))

    if kept:
        print("\nrenders kept for the failing songs:")
        for f in kept:
            print("  " + f)
    else:
        shutil.rmtree(run_dir, ignore_errors=True)
    print()
    total = len(songs) - skipped
    print("FIDELITY: %s (%d/%d songs match their oracle%s)" % (
        "OK" if fails == 0 else "FAIL", total - fails, total,
        ", %d skipped" % skipped if skipped else ""))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
