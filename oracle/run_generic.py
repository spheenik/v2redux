#!/usr/bin/env python3
"""run_generic.py -- unpack, auto-locate, carve, and run generic_oracle on any V2 intro.

Accepts either a packed/unpacked Windows PE32 (.exe) or an already-unpacked flat
image (.bin), automatically locates V2 synth entry points, ABI (sr_ret 8/16/20),
rdtsc seed sites, and Ronan lyrics wiring, carves the embedded .v2m (unless
--v2m is supplied), and renders ground-truth stereo float32 audio via
`fidelity/oracles/generic_oracle`.

Examples:
  # End-to-end on a packed UPX / kkrunchy / kkrunchy_k7 / aPLib / plain PE32 exe:
  python3 oracle/run_generic.py demo.exe --out demo_orc.f32 --host-cw 0x027f --secs 40

  # Compare directly against v2redux (portrender):
  python3 oracle/run_generic.py demo.exe --out demo_orc.f32 --host-cw 0x027f --compare-era auto

  # Inspect detected exports / host fldcw hints without rendering:
  python3 oracle/run_generic.py demo.exe --dry-run
"""

import argparse
import math
import os
import pathlib
import shlex
import struct
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE / "depack"))

import carve
import locate
import packers


def is_pe32(data):
    if len(data) < 0x100 or data[:2] != b"MZ":
        return False
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    return pe_off + 0x78 <= len(data) and data[pe_off:pe_off + 4] == b"PE\0\0"


def load_or_unpack(path, force_unpacked=False):
    """Return (flat_image_bytes, image_base, map_size, packer_label)."""
    data = pathlib.Path(path).read_bytes()
    if force_unpacked or not is_pe32(data):
        base, sz = locate.detect_pe_layout(data)
        return data, base, max(sz, len(data)), "flat"

    pe = packers.PE(data)
    packer = packers.detect_packer(data)
    if packer != "none":
        # Images dumped by `images.sh` / `era unpack` preserve the MZ header and
        # packer section names. Detect already-unpacked flat dumps by checking for
        # cleartext V2 synth signatures before running a depacker stub over them.
        if locate.find_synth_cluster(data)[0] >= 4:
            return data, pe.imagebase, max(pe.sizeofimage, len(data)), "flat"
        if packer == "ruletool":
            raise NotImplementedError(
                "ruletool/resultat packer is detect-only; pass an unpacked flat image instead"
            )
        img = packers.unpack(str(path), flat=True)
        return img, pe.imagebase, max(pe.sizeofimage, len(img)), packer

    # Plain PE32: flatten if file still has raw section offsets != virtual RVAs
    # (an already-flattened dump starting with MZ has len >= last section end).
    needs_flatten = any(
        s.rawsize and s.raw != s.va and s.raw + s.rawsize <= len(data)
        for s in pe.sections
    )
    if needs_flatten:
        # Double-check whether V2 cluster is already at RVA layout vs raw layout
        flat_img = packers.flatten_pe(data)
        raw_hits = locate.find_synth_cluster(data)[0]
        flat_hits = locate.find_synth_cluster(flat_img)[0]
        if flat_hits >= raw_hits:
            return flat_img, pe.imagebase, max(pe.sizeofimage, len(flat_img)), "plain_pe32"
    return data, pe.imagebase, max(pe.sizeofimage, len(data)), "flat"


def compare_f32(path_a, path_b):
    """Compare two interleaved stereo f32 files without requiring numpy."""
    ba = pathlib.Path(path_a).read_bytes()
    bb = pathlib.Path(path_b).read_bytes()
    n = min(len(ba), len(bb)) // 4
    if n == 0:
        return 0, 0.0, 1.0, 1.0
    a = struct.unpack(f"<{n}f", ba[:n * 4])
    b = struct.unpack(f"<{n}f", bb[:n * 4])
    maxd = 0.0
    s_aa = s_bb = s_ab = s_diff = 0.0
    peak = 0.0
    for x, y in zip(a, b):
        ax = -x if x < 0.0 else x
        if ax > peak:
            peak = ax
        d = x - y
        ad = -d if d < 0.0 else d
        if ad > maxd:
            maxd = ad
        s_aa += x * x
        s_bb += y * y
        s_ab += x * y
        s_diff += d * d
    corr = s_ab / (math.sqrt(s_aa * s_bb) + 1e-30)
    relrms = math.sqrt(s_diff / n) / (peak if peak > 1e-9 else 1e-9)
    return n // 2, corr, relrms, maxd


def ensure_portrender(lib_path):
    scr = ROOT / "fidelity" / "_scratch"
    scr.mkdir(parents=True, exist_ok=True)
    out = scr / "portrender"
    src = ROOT / "fidelity" / "portrender.cpp"
    if out.exists() and out.stat().st_mtime > max(src.stat().st_mtime, lib_path.stat().st_mtime):
        return out
    subprocess.run([
        "g++", "-std=c++17", "-O2", "-ffp-contract=off",
        "-I", str(ROOT / "src"), str(src), str(lib_path), "-o", str(out),
    ], check=True)
    return out


def main():
    ap = argparse.ArgumentParser(
        description="Unpack, locate, and run generic_oracle on any V2 intro.",
        epilog="Host CW selection without --host-cw: the located fldcw sites whose "
               "PC/RC bits (cw & 0x0f00) agree form one class, and the most frequent "
               "value wins. Conflicting classes fall back to 0x027f with a WARNING. "
               "With no fldcw but a d3d8/d3d9 reference in the image (heuristic: "
               "D3D CreateDevice without FPU_PRESERVE) it uses 0x007f with a NOTICE.",
        formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input", help="Packed/unpacked .exe or flat .bin image")
    ap.add_argument("--out", help="Output stereo float32 path (required unless --dry-run)")
    ap.add_argument("--v2m", help="External .v2m file (default: carve embedded .v2m from image)")
    ap.add_argument("--song-index", type=int, default=0, help="Carved song index (default: 0)")
    ap.add_argument("--unpacked", action="store_true", help="Treat input as an already-unpacked flat image")
    ap.add_argument("--base", type=lambda s: int(s, 0), help="Override ImageBase (hex)")
    ap.add_argument("--map-size", type=lambda s: int(s, 0), help="Override mmap size (hex)")
    ap.add_argument("--host-cw", default=None,
                    help="Host x87 CW for set-time math, hex. Without it the CW is chosen as described at the end of --help; V2_HOST_CW overrides")
    ap.add_argument("--secs", type=float, default=40.0, help="Seconds to render (default: 40)")
    ap.add_argument("--chunk", type=int, default=2048, help="Render chunk size (default: 2048)")
    ap.add_argument("--lyrics", type=lambda s: int(s, 0), help="Override synthSetLyrics VA (hex)")
    ap.add_argument("--lyrics-abi", choices=("stdcall", "eax"), help="Override synthSetLyrics ABI")
    ap.add_argument("--patch", action="append", default=[],
                    help="Patch mapped image bytes before init: 0xVA:newhex[=expectedoldhex] (repeatable; "
                         "generic_oracle aborts if the image bytes at VA differ from expectedoldhex)")
    ap.add_argument("--keep-ch15-ronan", action="store_true",
                    help="Do not auto-NOP uninitialized ch15 Ronan call on v0-v4 (sr_ret=8) binaries")
    ap.add_argument("--iat-alloc", type=lambda s: int(s, 0), help="Optional GlobalAlloc IAT slot VA")
    ap.add_argument("--iat-alloc2", type=lambda s: int(s, 0), help="Optional GlobalLock IAT slot VA")
    ap.add_argument("--iat-free", type=lambda s: int(s, 0), help="Optional GlobalFree IAT slot VA")
    ap.add_argument("--oracle", default=str(ROOT / "fidelity" / "oracles" / "generic_oracle"),
                    help="Path to generic_oracle binary")
    ap.add_argument("--compare-era", help="Also render with portrender using this era (e.g. auto, kkrieger2004)")
    ap.add_argument("--lib", default=str(ROOT / "build" / "libv2redux.a"),
                    help="Path to libv2redux.a for --compare-era")
    ap.add_argument("--keep-image", help="Save unpacked flat image to this path")
    ap.add_argument("--keep-v2m", help="Save carved .v2m to this path")
    ap.add_argument("--dry-run", action="store_true", help="Locate & print command without running oracle")
    args = ap.parse_args()

    if not args.dry_run and not args.out:
        ap.error("--out is required unless --dry-run is set")

    image, img_base, map_size, packer_label = load_or_unpack(args.input, force_unpacked=args.unpacked)
    if args.base is not None:
        img_base = args.base
    if args.map_size is not None:
        map_size = args.map_size

    try:
        raw_input = pathlib.Path(args.input).read_bytes()
    except OSError:
        raw_input = None
    info = locate.locate(image, va_base=img_base)
    print(f"[run_generic] input={args.input} packer={packer_label} image={len(image)} bytes", file=sys.stderr)
    print(locate.format_report(info), file=sys.stderr)

    missing = [k for k in ("synth_init_va", "synth_render_va", "synth_process_midi_va", "synth_set_globals_va")
               if not info[k]]
    if missing:
        sys.exit(f"[run_generic] failed to locate V2 exports: {', '.join(missing)}")

    # Ensure map_size covers BSS / init_bss_va + inst_size when PE sizeofimage wasn't present
    need_end = img_base + len(image) + 0x10000
    if info["init_bss_va"] and info["inst_size"]:
        need_end = max(need_end, info["init_bss_va"] + info["inst_size"] + 0x10000)
    if info["outptr_va"]:
        need_end = max(need_end, info["outptr_va"] + 0x10000)
    map_size = max(map_size, need_end - img_base)

    with tempfile.TemporaryDirectory(prefix="v2_genorc_") as td:
        td_path = pathlib.Path(td)

        if args.keep_image:
            img_path = pathlib.Path(args.keep_image)
            img_path.write_bytes(image)
        elif args.unpacked and not is_pe32(image):
            img_path = pathlib.Path(args.input)
        else:
            img_path = td_path / "image.bin"
            img_path.write_bytes(image)

        if args.v2m:
            v2m_path = pathlib.Path(args.v2m)
        else:
            spans = carve.find_v2ms(image)
            if not spans:
                sys.exit("[run_generic] no embedded .v2m found in image (supply --v2m)")
            if not (0 <= args.song_index < len(spans)):
                sys.exit(f"[run_generic] --song-index {args.song_index} out of range (found {len(spans)})")
            span = spans[args.song_index]
            print(f"[run_generic] carved v2m[{args.song_index}] off={span['start']:#x} size={span['size']} "
                  f"timediv={span['timediv']} maxtime={span['maxtime']} active={span['active']}",
                  file=sys.stderr)
            v2m_bytes = carve.extract(image, span)
            v2m_path = pathlib.Path(args.keep_v2m) if args.keep_v2m else (td_path / "song.v2m")
            v2m_path.write_bytes(v2m_bytes)

        out_path = args.out or "<out.f32>"
        lyr_va = args.lyrics if args.lyrics is not None else info["synth_set_lyrics_va"]
        lyr_abi = args.lyrics_abi or info["lyrics_abi"]

        # Resolve host x87 CW: explicit --host-cw > located fldcw (PC/RC-class aware)
        # > D3D heuristic 0x007f > warn + Win32 default 0x027f
        if args.host_cw is not None:
            host_cw = args.host_cw
        else:
            cw, why = locate.choose_host_cw(info["host_fldcw"])
            if cw is not None:
                host_cw = f"{cw:#06x}"
                print(f"[run_generic] auto-selected host CW {host_cw}: {why}", file=sys.stderr)
            elif not info["host_fldcw"] and locate.imports_d3d(image, raw_input):
                host_cw = "0x007f"
                print("[run_generic] NOTICE: no host fldcw found but image references d3d8/d3d9; "
                      "heuristically using 0x007f (D3D CreateDevice without FPU_PRESERVE sets PC24/nearest). "
                      "Pass --host-cw to override.", file=sys.stderr)
            else:
                host_cw = "0x027f"
                if not os.environ.get("V2_HOST_CW"):
                    print(
                        f"[run_generic] WARNING: {why}; falling back to Win32 default {host_cw}. "
                        "Verify the demo's actual host CW (e.g. D3D 0x007f or explicit fldcw) and pass --host-cw!",
                        file=sys.stderr,
                    )

        patches = list(args.patch)
        if (
            not args.keep_ch15_ronan
            and info["sr_ret"] == 8
            and info["ronan_ch15_call_va"]
            and not lyr_va
        ):
            rva = info["ronan_ch15_call_va"]
            old = image[rva - img_base:rva - img_base + 5]
            patches.append(f"{rva:#x}:9090909090={old.hex()}")
            print(
                f"[run_generic] NOPing uninitialized ch15 Ronan call @{rva:#x} "
                "(sr_ret=8, no lyrics; pass --keep-ch15-ronan to keep)",
                file=sys.stderr,
            )

        cmd = [
            args.oracle,
            "--image", str(img_path),
            "--v2m", str(v2m_path),
            "--out", str(out_path),
            "--base", hex(img_base),
            "--map-size", hex((map_size + 0xFFF) & ~0xFFF),
            "--init", hex(info["synth_init_va"]),
            "--glob", hex(info["synth_set_globals_va"]),
            "--midi", hex(info["synth_process_midi_va"]),
            "--rend", hex(info["synth_render_va"]),
            "--sr-ret", str(info["sr_ret"]),
            "--host-cw", host_cw,
            "--secs", str(args.secs),
            "--chunk", str(args.chunk),
        ]
        if info["inst_size"]:
            cmd += ["--inst-size", hex(info["inst_size"])]
        if lyr_va:
            cmd += ["--lyrics", hex(lyr_va), "--lyrics-abi", lyr_abi]
        if info["rdtsc_sites"]:
            cmd += ["--rdtsc", ",".join(hex(va) for va in info["rdtsc_sites"])]
        for pspec in patches:
            cmd += ["--patch", pspec]
        if args.iat_alloc:
            cmd += ["--iat-alloc", hex(args.iat_alloc)]
        if args.iat_alloc2:
            cmd += ["--iat-alloc2", hex(args.iat_alloc2)]
        if args.iat_free:
            cmd += ["--iat-free", hex(args.iat_free)]

        if args.dry_run:
            print(" ".join(shlex.quote(c) for c in cmd))
            return

        if not pathlib.Path(args.oracle).is_file():
            sys.exit(f"[run_generic] oracle binary not found: {args.oracle} (run oracle/build.sh)")

        subprocess.run(cmd, check=True)

        if args.compare_era:
            lib_path = pathlib.Path(args.lib)
            if not lib_path.is_file():
                sys.exit(f"[run_generic] libv2redux.a not found: {lib_path}")
            pr = ensure_portrender(lib_path)
            port_out = td_path / "port.f32"
            subprocess.run([str(pr), str(v2m_path), str(port_out), str(args.secs), args.compare_era],
                           check=True)
            frames, corr, relrms, maxd = compare_f32(out_path, port_out)
            print(f"[compare] era={args.compare_era} frames={frames} corr={corr:.12f} "
                  f"rel_rms={relrms:.3e} max|d|={maxd:.3e}")


if __name__ == "__main__":
    main()
