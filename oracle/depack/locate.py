#!/usr/bin/env python3
"""locate -- auto-locate V2 synth entry points, ABI, rdtsc sites, and host fldcw.

Given an unpacked flat PE32 image (at its native ImageBase), finds:
  - the V2 synth code cluster (11 version-invariant x87 opcode signatures)
  - synthInit, synthRender, synthProcessMIDI, synthSetGlobals, synthSetLyrics (+ ABI)
  - calling convention (sr_ret = 8, 16, or 20) and instance size (for ret 20)
  - rdtsc seed/perf-counter sites inside the synth span
  - host fldcw instructions outside the synth span (diagnostic hint for --host-cw)
"""

import struct

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import (
    X86_INS_CALL,
    X86_INS_MOV,
    X86_INS_RET,
    X86_OP_IMM,
    X86_OP_MEM,
    X86_OP_REG,
    X86_REG_EBP,
    X86_REG_EDI,
    X86_REG_ESP,
    X86_REG_INVALID,
)

# 11 version-invariant x87 opcode-cluster patterns covering V2 v0 through v6
V2_SIGS = (
    bytes([0x00, 0xd9, 0xf1, 0xd9, 0xe8, 0xd9, 0xc1, 0xd9, 0xf8, 0xd9, 0xf0, 0xde, 0xc1, 0xd9, 0xfd, 0xdd]),
    bytes([0x00, 0xd9, 0x5d, 0x10, 0xd9, 0x5d, 0x0c, 0xdd, 0xd8, 0xdd, 0xd8, 0x61, 0xc3, 0xd9, 0x06, 0xd9]),
    bytes([0xd8, 0xce, 0xd9, 0xc9, 0xde, 0xc4, 0xde, 0xe9, 0xd8, 0xe2, 0xd9, 0xc0, 0xd8, 0xcc, 0xde, 0xc2]),
    bytes([0xff, 0xd9, 0xc0, 0xdc, 0xc8, 0xd9, 0xe8, 0xde, 0xc1, 0xd9, 0xc1, 0xd9, 0xe8, 0xde, 0xe9, 0xdc]),
    bytes([0x00, 0xd9, 0xc4, 0xd8, 0xc1, 0xd8, 0xc3, 0xd9, 0xe8, 0xde, 0xf1, 0xd9, 0xc4, 0xd8, 0xe3, 0xdc]),
    bytes([0xde, 0xe9, 0xd9, 0xc9, 0xde, 0xcb, 0xd9, 0xc0, 0xd8, 0xc2, 0xd8, 0xcb, 0xd9, 0x5d, 0x0c, 0xde]),
    bytes([0xd9, 0x06, 0xd9, 0xcc, 0xd9, 0xc4, 0xd8, 0x4d, 0x0c, 0xd9, 0xca, 0xde, 0xc3, 0xd9, 0xca, 0xde]),
    bytes([0x24, 0xde, 0xca, 0xde, 0xc1, 0xd9, 0xc1, 0xd8, 0xcd, 0xd9, 0xc1, 0xd8, 0xcd, 0xd9, 0xca, 0xd8]),
    bytes([0xde, 0xca, 0xde, 0xc1, 0xd9, 0xc1, 0xd8, 0xcd, 0xd9, 0xc1, 0xd8, 0xcd, 0xd9, 0xca, 0xd8, 0xcf]),
    bytes([0xd9, 0xc9, 0xd9, 0x06, 0xdc, 0xc8, 0xdc, 0xc1, 0xd9, 0x1c, 0xc2, 0xd9, 0xc0, 0xd9, 0xfa, 0xd8]),
    bytes([0xd9, 0x07, 0xd9, 0xe8, 0xde, 0xe9, 0xd8, 0x4d, 0x0c, 0xd9, 0xe8, 0xde, 0xc1, 0xd9, 0xe8, 0xde]),
)
V2_FLOAT_HDR = bytes([0xab, 0xaa, 0xaa, 0x3d, 0x00, 0x00, 0x00, 0x40])
V2_CLUSTER_WINDOW = 16384


def detect_pe_layout(data):
    """If `data` starts with a PE32 header, return (imagebase, sizeofimage); else (0x400000, len)."""
    if len(data) >= 0x100 and data[:2] == b"MZ":
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if pe + 0x78 <= len(data) and data[pe:pe + 4] == b"PE\0\0":
            base = struct.unpack_from("<I", data, pe + 52)[0]
            szimg = struct.unpack_from("<I", data, pe + 80)[0]
            if 0x10000 <= base <= 0x70000000:
                return base, max(szimg, len(data))
    return 0x400000, len(data)


def find_synth_cluster(data):
    """Return (distinct_hits, start_off, first_hit, last_hit)."""
    hits = []
    for pid, pat in enumerate(V2_SIGS):
        pos = 0
        while len(hits) < 256:
            off = data.find(pat, pos)
            if off < 0:
                break
            hits.append((off, pid))
            pos = off + 1
    if not hits:
        return 0, 0, 0, 0

    hits.sort()
    best_count = 0
    best_start = 0
    best_end = 0
    for i, (s, _) in enumerate(hits):
        mask = 0
        distinct = 0
        e = s
        for j in range(i, len(hits)):
            off_j, pid_j = hits[j]
            if off_j - s > V2_CLUSTER_WINDOW:
                break
            bit = 1 << pid_j
            if not (mask & bit):
                mask |= bit
                distinct += 1
            e = off_j
        if distinct > best_count:
            best_count = distinct
            best_start = s
            best_end = e

    start_off = best_start
    hdr_lo = max(0, best_start - 1024)
    hdr_pos = data.find(V2_FLOAT_HDR, hdr_lo, best_start)
    if hdr_pos >= 0:
        start_off = hdr_pos
    return best_count, start_off, best_start, best_end


def _is_pushal_prolog(data, b):
    size = len(data)
    if b < 0 or b + 2 > size or data[b] != 0x60:
        return False
    n = data[b + 1]
    if n in (0x9B, 0xD9, 0xDB, 0x31):
        return True
    if n == 0x8B and b + 4 <= size and (data[b + 2] & 0xC7) == 0x44 and data[b + 3] == 0x24:
        return True
    return False


def _find_rdtsc_sites(cs, data, base, lo, hi):
    """Find rdtsc (0f 31) seed or perf-counter sites inside [lo, hi)."""
    sites = []
    start = max(0, lo - base)
    end = min(len(data), hi - base)
    idx = start
    while True:
        pos = data.find(b"\x0f\x31", idx, end)
        if pos < 0:
            break
        va = base + pos
        insns = list(cs.disasm(data[pos:pos + 24], va))
        if len(insns) >= 2 and insns[0].mnemonic == "rdtsc":
            m1 = insns[1].mnemonic
            op1 = insns[1].op_str
            if (m1 == "mov" and "eax" in op1 and "ebp" in op1) or (m1 in ("sub", "add") and "eax" in op1):
                sites.append(va)
        idx = pos + 2
    return sites


def _find_synth_lyrics(cs, data, base, exp):
    """Locate synthSetLyrics VA and ABI ('stdcall' or 'eax') if Ronan is linked."""
    si = exp["synth_init_va"]
    if not (base <= si < base + len(data)):
        return 0, "stdcall"

    meta_lyr = exp["synth_set_lyrics_va"]
    if meta_lyr and base <= meta_lyr < base + len(data):
        insns = list(cs.disasm(data[meta_lyr - base:meta_lyr - base + 16], meta_lyr))
        if insns and insns[0].mnemonic != "ret":
            return meta_lyr, "stdcall"

    pre_off = max(0, (si - base) - 48)
    ronan_proc = 0
    for ins in cs.disasm(data[pre_off:si - base], base + pre_off):
        if ins.id == X86_INS_CALL and ins.operands and ins.operands[0].type == X86_OP_IMM:
            tgt = ins.operands[0].imm & 0xFFFFFFFF
            if base <= tgt < base + len(data):
                ronan_proc = tgt
    if not ronan_proc:
        return 0, "stdcall"

    off = ronan_proc - base
    first_ret_va = 0
    for ins in cs.disasm(data[off:min(len(data), off + 0x300)], ronan_proc):
        if ins.mnemonic == "ret":
            first_ret_va = ins.address + ins.size
            break
    if not first_ret_va:
        return 0, "stdcall"

    scan_off = first_ret_va - base
    scan_end = min(len(data), scan_off + 0x500)
    # Split into functions at each ret or int3. Inter-function padding (int3 in some
    # builds, zero bytes or nops in others) is skipped at the byte level before
    # each function: disassembling zero padding would swallow the first bytes of
    # the real function (spark: start landed 15 bytes early).
    funcs = []
    pos = scan_off
    while pos < scan_end:
        while pos < scan_end and data[pos] in (0x00, 0x90, 0xCC):
            pos += 1
        cur = []
        for ins in cs.disasm(data[pos:scan_end], base + pos):
            if ins.mnemonic == "int3":   # also ends a function (excluded, then skipped as padding)
                break
            cur.append(ins)
            if ins.mnemonic == "ret":
                break
        if not cur:
            break
        funcs.append(cur)
        pos = cur[-1].address + cur[-1].size - base

    for fn in funcs:
        if not (6 <= len(fn) <= 35):
            continue
        txt = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in fn)
        has_64 = ("0x40" in txt)
        has_store_pair = (
            ("0x140]" in txt and "0x144]" in txt) or
            ("0x248]" in txt and "0x24c]" in txt)
        )
        if has_64 and has_store_pair:
            abi = "stdcall"
            if fn[-1].mnemonic == "ret" and fn[-1].op_str == "" and "mov esi, eax" in txt:
                abi = "eax"
            return fn[0].address, abi
    return 0, "stdcall"


_CS = Cs(CS_ARCH_X86, CS_MODE_32)


def _find_ronan_ch15_call(data, base, sr_va, pm_va):
    """Locate the ch15 Ronan speech-process `call` inside synthRender, if present.

    Matches `cmp cl, 0xf; jne +disp8` (80 f9 0f 75 <disp>) where the 5-byte
    instruction immediately before the jne target is `call rel32` (0xe8).
    Early v0-v4 demos (e.g. fr08, flybye) invoke this on ch15 even when Ronan
    was never initialized; callers can NOP the 5-byte call to match DELTA_NO_RONAN_CHANNEL.
    """
    if not (sr_va and pm_va and sr_va < pm_va):
        return 0
    s0 = max(0, sr_va - base)
    s1 = min(len(data), pm_va - base)
    pos = s0
    while True:
        q = data.find(b"\x80\xf9\x0f\x75", pos, s1)
        if q < 0 or q + 5 > s1:
            break
        disp = data[q + 4]
        tgt = q + 5 + disp
        if 5 <= disp <= 64 and tgt <= s1 and data[tgt - 5] == 0xE8:
            # Confirm a `call rel32` really starts at tgt-5 by linear decode from the
            # instruction after the jne (a stray 0xE8 inside another insn is rejected).
            want = tgt - 5
            off = q + 5
            ok = False
            for ins in _CS.disasm(bytes(data[off:tgt]), base + off):
                a = ins.address - base
                if a == want:
                    ok = ins.mnemonic == "call" and ins.size == 5 and ins.bytes[0] == 0xE8
                    break
                if a > want:
                    break
            if ok:
                return base + want
        pos = q + 4
    return 0


def find_host_fldcw(data, base, synth_render_va, synth_glob_va):
    """Scan outside V2's own render/MIDI fldcw brackets for constant host `fldcw` sites.

    Matches:
      - `push imm32/imm16; fldcw word ptr [esp]` (never emitted by V2 itself)
      - `fldcw word ptr [va32]` outside [synth_render_va, synth_glob_va)
    Returns a list of (va, cw_u16) tuples sorted by VA (advisory hint only).
    """
    hits = []
    n = len(data)
    # Pattern 1: 68 XX XX 00 00 d9 2c 24  (push imm32; fldcw word ptr [esp])
    #            66 68 XX XX    d9 2c 24  (push imm16; fldcw word ptr [esp])
    pos = 0
    while True:
        p = data.find(b"\xd9\x2c\x24", pos)
        if p < 0:
            break
        pos = p + 3
        va = base + p
        if p >= 5 and data[p - 5] == 0x68:
            cw = struct.unpack_from("<I", data, p - 4)[0]
            if (cw & ~0x1FFF) == 0 and (cw & 0x3F) == 0x3F:
                hits.append((va, cw & 0xFFFF))
        elif p >= 4 and data[p - 4:p - 2] == b"\x66\x68":
            cw = struct.unpack_from("<H", data, p - 2)[0]
            if (cw & 0x3F) == 0x3F:
                hits.append((va, cw))

    # Pattern 2: d9 2d <va32> (fldcw word ptr [va32]) outside synthRender..synthSetGlobals
    pos = 0
    while True:
        p = data.find(b"\xd9\x2d", pos)
        if p < 0 or p + 6 > n:
            break
        pos = p + 2
        va = base + p
        if synth_render_va and synth_glob_va and synth_render_va <= va < synth_glob_va:
            continue
        tva = struct.unpack_from("<I", data, p + 2)[0]
        if base <= tva < base + n - 2:
            cw = struct.unpack_from("<H", data, tva - base)[0]
            if (cw & ~0x1FFF) == 0 and (cw & 0x3F) == 0x3F:
                hits.append((va, cw))

    hits.sort()
    return hits


_D3D_MARKERS = (b"d3d8.dll", b"d3d9.dll", b"direct3dcreate8", b"direct3dcreate9")


def imports_d3d(*blobs):
    """True if any blob mentions d3d8/d3d9 (case-insensitive ASCII scan; works on
    packed exes whose import directory is hidden, and on flat image dumps)."""
    for b in blobs:
        if b is None:
            continue
        low = bytes(b).lower()
        if any(m in low for m in _D3D_MARKERS):
            return True
    return False


def choose_host_cw(hits):
    """Pick a host CW from located (va, cw) hits. Candidates are equivalent when
    their PC/RC fields (cw & 0x0f00) match; within a class take the most frequent
    value, tie -> all six exception masks set, then lowest value.
    Returns (cw or None, reason string)."""
    if not hits:
        return None, "no host fldcw located"
    classes = {}
    for _, cw in hits:
        classes.setdefault(cw & 0x0F00, []).append(cw)
    if len(classes) > 1:
        return None, "conflicting PC/RC classes: " + ", ".join(
            f"{k:#06x}->{sorted(set(v))}" for k, v in sorted(classes.items()))
    vals = next(iter(classes.values()))
    counts = {}
    for v in vals:
        counts[v] = counts.get(v, 0) + 1
    best = sorted(counts, key=lambda v: (-counts[v], -((v & 0x3F) == 0x3F), v))[0]
    why = (f"all {len(vals)} located fldcw share PC/RC class {next(iter(classes)):#06x}; "
           f"picked most frequent value {best:#06x} (x{counts[best]}; candidates "
           + ", ".join(f"{v:#06x}x{c}" for v, c in sorted(counts.items())) + ")")
    return best, why


def locate(data, va_base=None):
    """Locate V2 synth exports, ABI, rdtsc sites, and host fldcw hints in `data`."""
    pe_base, pe_sz = detect_pe_layout(data)
    if va_base is None:
        va_base = pe_base

    distinct, start_off, first_hit, last_hit = find_synth_cluster(data)
    res = {
        "image_base": va_base,
        "map_size": max(pe_sz, len(data)),
        "cluster_hits": distinct,
        "cluster_start": va_base + start_off if distinct else 0,
        "synth_init_va": 0,
        "synth_render_va": 0,
        "synth_process_midi_va": 0,
        "synth_set_globals_va": 0,
        "synth_set_lyrics_va": 0,
        "lyrics_abi": "stdcall",
        "sr_ret": 0,
        "pm_ret": 0,
        "pthis_global_va": 0,
        "outptr_va": 0,
        "inst_size": 0,
        "init_bss_va": 0,
        "rdtsc_sites": [],
        "ronan_ch15_call_va": 0,
        "host_fldcw": [],
    }
    if distinct == 0:
        return res

    cs = Cs(CS_ARCH_X86, CS_MODE_32)
    cs.detail = True
    size = len(data)
    s0 = max(0, start_off - 0x400)
    s1 = min(size, last_hit + 0x4000)

    # 1. synthRender & synthProcessMIDI via DB E3 (fninit) preceded by 0x60 (pushal)
    pos = s0
    while pos + 2 <= s1:
        off = data.find(b"\xdb\xe3", pos, s1)
        if off < 0:
            break
        pos = off + 1
        lo = max(s0, off - 48)
        p60 = -1
        for b in range(off - 1, lo - 1, -1):
            if _is_pushal_prolog(data, b):
                p60 = b
                break
        if p60 < 0:
            continue

        dlen = min(180, size - p60)
        rval = 0
        pthis_g = 0
        outptr_g = 0
        expect_buf_store = False
        for insn in cs.disasm(data[p60:p60 + dlen], va_base + p60):
            ops = insn.operands
            if (
                not pthis_g
                and insn.id == X86_INS_MOV
                and len(ops) == 2
                and ops[0].type == X86_OP_MEM
                and ops[0].mem.base == X86_REG_INVALID
                and ops[1].type == X86_OP_REG
                and ops[1].reg == X86_REG_EBP
            ):
                pthis_g = ops[0].mem.disp & 0xFFFFFFFF
            if (
                insn.id == X86_INS_MOV
                and len(ops) == 2
                and ops[0].type == X86_OP_REG
                and ops[0].reg == X86_REG_EDI
                and ops[1].type == X86_OP_MEM
                and ops[1].mem.base == X86_REG_ESP
            ):
                d = ops[1].mem.disp
                if (pthis_g == 0 and d == 0x24) or (pthis_g != 0 and d == 0x28):
                    expect_buf_store = True
            elif expect_buf_store:
                if (
                    insn.id == X86_INS_MOV
                    and len(ops) == 2
                    and ops[0].type == X86_OP_MEM
                    and ops[0].mem.base == X86_REG_INVALID
                    and ops[1].type == X86_OP_REG
                    and ops[1].reg == X86_REG_EDI
                ):
                    outptr_g = ops[0].mem.disp & 0xFFFFFFFF
                expect_buf_store = False
            if insn.id == X86_INS_RET and len(ops) == 1 and ops[0].type == X86_OP_IMM:
                rval = ops[0].imm & 0xFFFFFFFF
                break

        if not res["synth_render_va"] and rval in (8, 0x10, 0x14):
            res["synth_render_va"] = va_base + p60
            res["sr_ret"] = rval
            res["pthis_global_va"] = pthis_g if rval == 0x14 else 0
            res["outptr_va"] = outptr_g
        elif res["synth_render_va"] and not res["synth_process_midi_va"] and rval in (4, 8):
            res["synth_process_midi_va"] = va_base + p60
            res["pm_ret"] = rval
            break

    if not res["synth_render_va"]:
        return res

    # 2. synthInit immediately before synthRender
    sr_off = res["synth_render_va"] - va_base
    si_lo = max(s0, sr_off - 0x180)
    for b in range(sr_off - 8, si_lo - 1, -1):
        if not _is_pushal_prolog(data, b):
            continue
        hi = min(sr_off, b + 24)
        for k in range(b + 1, hi - 6):
            if data[k] == 0x31 and data[k + 1] == 0xC0 and data[k + 2] == 0xB9:
                sz = struct.unpack_from("<I", data, k + 3)[0]
                if 0x10000 <= sz <= 0x1000000:
                    res["synth_init_va"] = va_base + b
                    res["inst_size"] = sz
                    if k + 12 <= sr_off and data[k + 7] == 0xBF:
                        res["init_bss_va"] = struct.unpack_from("<I", data, k + 8)[0]
                    break
        if res["synth_init_va"]:
            break

    # 3. synthSetGlobals and optional synthSetLyrics after synthProcessMIDI
    if res["synth_process_midi_va"]:
        pm_off = res["synth_process_midi_va"] - va_base
        scan_end = min(size, pm_off + 0x500)
        for k in range(pm_off + 0x40, scan_end - 3):
            if data[k:k + 4] == b"\x31\xc0\x31\xc9":
                plo = max(pm_off, k - 24)
                for b in range(k - 1, plo - 1, -1):
                    if _is_pushal_prolog(data, b):
                        res["synth_set_globals_va"] = va_base + b
                        break
                if res["synth_set_globals_va"]:
                    sg_off = res["synth_set_globals_va"] - va_base
                    sg_hi = min(size, sg_off + 0x120)
                    for e in range(sg_off + 16, sg_hi - 15):
                        if data[e:e + 4] == b"\x61\xc2\x08\x00":
                            nxt = e + 4
                            if nxt + 9 <= size and data[nxt:nxt + 9] == b"\x60\x8b\x6c\x24\x24\x8b\x44\x24\x28":
                                res["synth_set_lyrics_va"] = va_base + nxt
                            break
                    break

    # 4. Synth span -> rdtsc sites, Ronan lyrics fallback, host fldcw hints
    vas = [res[k] for k in ("synth_init_va", "synth_render_va", "synth_process_midi_va", "synth_set_globals_va") if res[k]]
    if vas:
        min_exp, max_exp = min(vas), max(vas)
        min_off = min_exp - va_base
        fa = data.find(b"\x66\xd1\xe0\xd9\xe8", max(0, min_off - 0x4000), min_off)
        synth_lo = (va_base + fa) if fa >= 0 else max(va_base, min(va_base + start_off, min_exp - 0x2400))
        synth_hi = min(va_base + size, max_exp + 0x200)
        res["rdtsc_sites"] = _find_rdtsc_sites(cs, data, va_base, synth_lo, synth_hi)
        res["ronan_ch15_call_va"] = _find_ronan_ch15_call(
            data, va_base, res["synth_render_va"], res["synth_process_midi_va"]
        )
        lyr_va, lyr_abi = _find_synth_lyrics(cs, data, va_base, res)
        res["synth_set_lyrics_va"] = lyr_va
        res["lyrics_abi"] = lyr_abi
        res["host_fldcw"] = find_host_fldcw(
            data, va_base, res["synth_render_va"], res["synth_set_globals_va"]
        )

    return res


def format_report(info):
    lines = [
        f"base={info['image_base']:#x}  map_size={info['map_size']:#x}  cluster_hits={info['cluster_hits']}/11",
        f"  synthInit        = {info['synth_init_va']:#x}",
        f"  synthRender      = {info['synth_render_va']:#x}  (sr_ret={info['sr_ret']})",
        f"  synthProcessMIDI = {info['synth_process_midi_va']:#x}  (pm_ret={info['pm_ret']})",
        f"  synthSetGlobals  = {info['synth_set_globals_va']:#x}",
    ]
    if info["synth_set_lyrics_va"]:
        lines.append(f"  synthSetLyrics   = {info['synth_set_lyrics_va']:#x}  (abi={info['lyrics_abi']})")
    if info["ronan_ch15_call_va"]:
        hint = ("  (NOP 5B to gate ch15 Ronan off)"
                if info["sr_ret"] == 8 and not info["synth_set_lyrics_va"] else "")
        lines.append(f"  ronan ch15 call  = {info['ronan_ch15_call_va']:#x}{hint}")
    if info["inst_size"]:
        lines.append(f"  inst_size        = {info['inst_size']:#x}")
    if info["rdtsc_sites"]:
        lines.append("  rdtsc            = " + ", ".join(f"{va:#x}" for va in info["rdtsc_sites"]))
    if info["host_fldcw"]:
        lines.append("  host fldcw hints = " + ", ".join(f"{cw:#06x} @{va:#x}" for va, cw in info["host_fldcw"]))
    else:
        lines.append("  host fldcw hints = (none detected statically; trace host CW manually -- e.g. D3D 0x007f, Win32 default 0x027f, or custom fldcw)")
    return "\n".join(lines)
