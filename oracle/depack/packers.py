#!/usr/bin/env python3
"""packers -- detect the packer of a period farbrausch binary and unpack it.

detect_packer() reads PE section names (an exact, zero-ambiguity signature across
all the era 64ks). unpack() depacks aPLib- and kkrunchy-packed binaries by running
their depacker stub under Unicorn: map the image, emulate from the PE entry, let the
stub decompress in place, stop when it jumps to the unresolved OEP
(UC_ERR_INSN_INVALID -- imports are never patched, decompression is already done),
and dump the image. This is the proven flybye/fr08 recipe (the aPLib stub is pure
integer; the flybye image round-trips byte-identically), generalized to the kkrunchy
single-section stub via the same generic PE-stub emulation.

  detect_packer('fr-022.exe')           -> 'aplib'
  unpack('fr-022.exe', 'out.bin')       -> bytes (also writes out.bin if given)
"""

import struct

IMG_BASE = 0x400000


class Section:
    __slots__ = ("name", "va", "vsize", "raw", "rawsize")

    def __init__(self, name, va, vsize, raw, rawsize):
        self.name, self.va, self.vsize, self.raw, self.rawsize = name, va, vsize, raw, rawsize


class PE:
    """Minimal 32-bit PE view: entry, imagebase, sizeofimage, sections."""

    def __init__(self, data):
        if data[:2] != b"MZ":
            raise ValueError("not an MZ/PE image")
        self.data = data
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        self.nsec = struct.unpack_from("<H", data, pe + 6)[0]
        opt = struct.unpack_from("<H", data, pe + 20)[0]
        self.entry_rva = struct.unpack_from("<I", data, pe + 40)[0]
        self.imagebase = struct.unpack_from("<I", data, pe + 52)[0]
        self.sizeofimage = struct.unpack_from("<I", data, pe + 80)[0]
        self.sections = []
        off = pe + 24 + opt
        for _ in range(self.nsec):
            # strip NUL padding and ryg's trailing-space padding ("packer. ")
            name = data[off:off + 8].rstrip(b"\0 ").decode("latin1")
            vsz, va, rsz, ro = struct.unpack_from("<IIII", data, off + 8)
            self.sections.append(Section(name, va, vsz, ro, rsz))
            off += 40

    @property
    def entry(self):
        return self.imagebase + self.entry_rva

    def section_names(self):
        return [s.name for s in self.sections]


# packer signatures keyed on the set of section names present
def _rva_to_off(data, pe, rva):
    for s in pe.sections:
        if s.va <= rva < s.va + max(s.vsize, s.rawsize):
            off = s.raw + (rva - s.va)
            if off < len(data):
                return off
    return rva if rva < len(data) else None


def _is_kkrunchy_k7(data, pe):
    """True if a kkrunchy PE runs a post-import stage-2 un-filter (DisUnFilter),
    so LoadLibraryA/GetProcAddress must be stubbed for coherent code:
      - 2006+ kkrunchy_k7 (PAQ8L MMX mixer: pmulhw + paddsw + psraw in stub section)
      - 2004+ kkrunchy_k7 / 0.22 / 0.23a (e.g. kkrieger-beta: register-indirect
        import loop `call [ebx]` / `call [ebx+4]` ending in `pop ebp; ret` to stage 2).
    Early kkrunchy 0.20 (candytron; brullwurfel detects as aplib, not kkrunchy) uses `call [imm32]` + `jmp OEP`
    and stays on the original un-stubbed 'kkrunchy' route (exact MD5 preserved).
    """
    ep_off = _rva_to_off(data, pe, pe.entry_rva)
    if ep_off is not None:
        win = data[ep_off:min(len(data), ep_off + 0x180)]
        if b"\xff\x13" in win and b"\xff\x53\x04" in win and b"\x5d\xc3" in win:
            return True
    for s in pe.sections:
        if s.name == "kkrunchy" and s.rawsize and s.raw < len(data):
            sdata = data[s.raw:s.raw + s.rawsize]
            pos = 0
            while True:
                q = sdata.find(b"\x0f\xe5", pos)  # pmulhw
                if q < 0:
                    break
                w = sdata[max(0, q - 16):q + 16]
                if b"\x0f\xed" in w and b"\x0f\x71" in w:  # paddsw + psraw/psrlw
                    return True
                pos = q + 2
    return False


def detect_packer(arg):
    """Return 'aplib' | 'kkrunchy' | 'kkrunchy_k7' | 'upx' | 'ruletool' | 'none'."""
    data = arg if isinstance(arg, (bytes, bytearray)) else open(arg, "rb").read()
    pe = PE(data)
    names = set(pe.section_names())
    if {"rygs and", "packer."} & names == {"rygs and", "packer."}:
        return "aplib"
    if "kkrunchy" in names:
        return "kkrunchy_k7" if _is_kkrunchy_k7(data, pe) else "kkrunchy"
    if {"ruletool", "resultat"} & names == {"ruletool", "resultat"}:
        return "ruletool"
    if ({"UPX0", "UPX1"} <= names) or (b"UPX!" in data[:0x1000]):
        return "upx"
    return "none"


def _parse_import_slots(data, pe):
    """Return {iat_rva: func_name} from the PE32 Import Directory."""
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_off + 24 + 96 + 16 > len(data):
        return {}
    imp_rva = struct.unpack_from("<I", data, pe_off + 24 + 96 + 8)[0]
    if not imp_rva:
        return {}
    slots = {}
    ioff = _rva_to_off(data, pe, imp_rva)
    while ioff is not None and ioff + 20 <= len(data):
        ilt, _, _, name_rva, iat_rva = struct.unpack_from("<IIIII", data, ioff)
        if not name_rva and not iat_rva:
            break
        toff = _rva_to_off(data, pe, ilt or iat_rva)
        idx = 0
        while toff is not None and toff + 4 <= len(data):
            tv = struct.unpack_from("<I", data, toff)[0]
            if not tv:
                break
            if not (tv & 0x80000000):
                foff = _rva_to_off(data, pe, tv + 2)
                if foff is not None:
                    end = data.find(b"\0", foff)
                    if end > foff:
                        slots[iat_rva + idx * 4] = data[foff:end].decode("latin1")
            toff += 4
            idx += 1
        ioff += 20
    return slots


def flatten_pe(data):
    """Map a plain (unpacked) PE32's headers and sections to virtual RVAs."""
    pe = PE(data)
    end_rva = 0
    for s in pe.sections:
        if s.rawsize:
            end_rva = max(end_rva, s.va + max(s.vsize, s.rawsize))
    size = ((max(end_rva, len(data)) + 0xFFF) & ~0xFFF)
    # Cap huge zero-BSS tail (caller maps full pe.sizeofimage via --map-size)
    max_data_end = 0x1000
    for s in pe.sections:
        if s.rawsize and s.raw < len(data):
            max_data_end = max(max_data_end, s.va + min(s.rawsize, len(data) - s.raw))
    size = min(size, ((max_data_end + 0xFFF) & ~0xFFF))
    out = bytearray(size)
    hdr_end = min(len(data), size, pe.sections[0].va if pe.sections and pe.sections[0].va else 0x400)
    out[:hdr_end] = data[:hdr_end]
    for s in pe.sections:
        if s.rawsize and s.raw < len(data):
            chunk = data[s.raw:s.raw + s.rawsize]
            if s.va + len(chunk) <= size:
                out[s.va:s.va + len(chunk)] = chunk
    return bytes(out)


def _emulate_stub_imports(data, pe, flat_load=False, timeout_s=300):
    """Run a self-decompressing stub (kkrunchy_k7 / UPX) under Unicorn with
    PE Import Directory stubs so post-import un-filtering (DisUnFilter) runs.

    GetProcAddress returns an unmapped sentinel VA (0x50ff0000), so emulation
    stops cleanly at the OEP's first Win32 API call after decompression +
    un-filtering have completed.
    """
    from unicorn import (
        Uc, UcError, UC_ARCH_X86, UC_MODE_32,
        UC_HOOK_MEM_READ_UNMAPPED, UC_HOOK_MEM_WRITE_UNMAPPED, UC_HOOK_MEM_FETCH_UNMAPPED,
    )
    from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EBP, UC_X86_REG_EIP

    base = pe.imagebase
    total = (pe.sizeofimage + 0xFFF) & ~0xFFF
    init_map = min(total, 0x2000000)
    mu = Uc(UC_ARCH_X86, UC_MODE_32)
    mu.mem_map(base, init_map)
    if flat_load:
        mu.mem_write(base, data)
    else:
        hdr_end = min(len(data), pe.sections[0].va if pe.sections and pe.sections[0].va else 0x400)
        mu.mem_write(base, data[:hdr_end])
        for s in pe.sections:
            if s.rawsize and s.raw < len(data):
                chunk = data[s.raw:s.raw + s.rawsize]
                if s.va + len(chunk) <= init_map:
                    mu.mem_write(base + s.va, chunk)

    # Scratch page for tiny stdcall Win32 import stubs
    STUBP = 0x50000000
    mu.mem_map(STUBP, 0x1000)
    # LoadLibraryA(name): return fake handle 0x50000100; ret 4
    mu.mem_write(STUBP + 0x00, b"\xb8\x00\x01\x00\x50\xc2\x04\x00")
    # GetProcAddress(mod, name): return unmapped sentinel 0x50ff0000; ret 8
    mu.mem_write(STUBP + 0x10, b"\xb8\x00\x00\xff\x50\xc2\x08\x00")
    # VirtualProtect(addr, sz, prot, lpold): return 1; ret 16
    mu.mem_write(STUBP + 0x20, b"\xb8\x01\x00\x00\x00\xc2\x10\x00")
    # VirtualAlloc(addr, sz, type, prot): return addr ? addr : 0x60000000; ret 16
    mu.mem_write(STUBP + 0x30, b"\x8b\x44\x24\x04\x85\xc0\x75\x05\xb8\x00\x00\x00\x60\xc2\x10\x00")
    # VirtualFree(addr, sz, type): return 1; ret 12
    mu.mem_write(STUBP + 0x50, b"\xb8\x01\x00\x00\x00\xc2\x0c\x00")

    stub_map = {
        "LoadLibraryA":   STUBP + 0x00,
        "GetProcAddress": STUBP + 0x10,
        "VirtualProtect": STUBP + 0x20,
        "VirtualAlloc":   STUBP + 0x30,
        "VirtualFree":    STUBP + 0x50,
    }
    for iat_rva, fn in _parse_import_slots(data, pe).items():
        if fn in stub_map and iat_rva + 4 <= init_map:
            mu.mem_write(base + iat_rva, struct.pack("<I", stub_map[fn]))

    stk = 0x70000000
    mu.mem_map(stk, 0x100000)
    mu.reg_write(UC_X86_REG_ESP, stk + 0x80000)
    mu.reg_write(UC_X86_REG_EBP, stk + 0x80000)

    BLK = 0x100000
    mapped = set()

    def on_fetch_unmapped(mu_, access, addr, size, value, ud):
        _emulate_stub.last_stop = ("fetch-unmapped (OEP/import)", addr)
        mu_.emu_stop()
        return False

    def on_data_unmapped(mu_, access, addr, size, value, ud):
        blk = addr & ~(BLK - 1)
        if blk in mapped:
            return True
        try:
            mu_.mem_map(blk, BLK)
            mapped.add(blk)
            return True
        except Exception:
            try:
                mu_.mem_map(addr & ~0xFFF, 0x1000)
                return True
            except Exception:
                return False

    mu.hook_add(UC_HOOK_MEM_FETCH_UNMAPPED, on_fetch_unmapped)
    mu.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED, on_data_unmapped)

    _emulate_stub.last_stop = None
    try:
        mu.emu_start(pe.entry, 0, timeout=timeout_s * 1_000_000)
    except UcError as e:
        eip = mu.reg_read(UC_X86_REG_EIP)
        _emulate_stub.last_stop = (str(e), eip)

    # Dump mapped region within [base, base + total), trimming trailing zero pages
    dump_lim = min(total, 0x2000000)
    out = bytearray(dump_lim)
    last_nz = 0
    for a in range(0, dump_lim, 0x1000):
        try:
            pg = bytes(mu.mem_read(base + a, 0x1000))
            if any(pg):
                out[a:a + 0x1000] = pg
                last_nz = a + 0x1000
        except Exception:
            pass
    return bytes(out[:max(last_nz, min(dump_lim, len(data)))])


def _emulate_stub(data, pe, packer):
    """Run a self-decompressing depacker stub under Unicorn; return the dumped image.

    Imports are never resolved -- the stub faults on its jump to the OEP once
    decompression has finished (fetch-unmapped / invalid-insn), which is our stop
    signal. The INITIAL load differs by packer, matching each proven native route:
      - kkrunchy: flat-load the whole file at base (the original native depacker did the same); the stub
        reads pointers from the header-gap bytes that proper PE loading would zero.
      - aplib:    headers + per-section raw->va placement (as the original native flybye depacker did).
    """
    from unicorn import (
        Uc, UcError, UC_ARCH_X86, UC_MODE_32,
        UC_HOOK_MEM_READ_UNMAPPED, UC_HOOK_MEM_WRITE_UNMAPPED, UC_HOOK_MEM_FETCH_UNMAPPED,
    )
    from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EBP, UC_X86_REG_EIP

    base = pe.imagebase
    total = (pe.sizeofimage + 0xFFF) & ~0xFFF
    mu = Uc(UC_ARCH_X86, UC_MODE_32)
    mu.mem_map(base, total)
    if packer == "kkrunchy":
        mu.mem_write(base, data)  # flat-load whole file (as the original native depacker did)
    else:
        mu.mem_write(base, data[:0x400])  # headers
        for s in pe.sections:
            if s.rawsize:
                mu.mem_write(base + s.va, data[s.raw:s.raw + s.rawsize])

    stk = 0x200000
    mu.mem_map(stk, 0x100000)
    mu.reg_write(UC_X86_REG_ESP, stk + 0x80000)
    mu.reg_write(UC_X86_REG_EBP, stk + 0x80000)

    # The two stubs need different unmapped-access strategies (they are different
    # packers); each matches its proven native route exactly.
    if packer == "kkrunchy":
        # Finish signal: an instruction FETCH from unmapped memory == the stub has
        # finished and jumped to the OEP, whose first unresolved-import call lands
        # in the void (imports never patched) -- the analogue of the native
        # native depacker's SIGSEGV-on-import. Stop there. Data (READ/WRITE) unmapped =
        # scratch: map and continue, COALESCED into 1 MB blocks, because a
        # decompressor over a ~12 MB image touches enough scattered pages that
        # per-4 KB mapping blows QEMU's section cap (1024 -> `phys_section_add`).
        BLK = 0x100000
        mapped = set()

        def on_fetch_unmapped(mu_, access, addr, size, value, ud):
            _emulate_stub.last_stop = ("fetch-unmapped (OEP/import)", addr)
            mu_.emu_stop()
            return False

        def on_data_unmapped(mu_, access, addr, size, value, ud):
            blk = addr & ~(BLK - 1)
            if blk in mapped:
                return True
            try:
                mu_.mem_map(blk, BLK)
                mapped.add(blk)
                return True
            except Exception:
                try:
                    mu_.mem_map(addr & ~0xFFF, 0x1000)
                    return True
                except Exception:
                    return False

        mu.hook_add(UC_HOOK_MEM_FETCH_UNMAPPED, on_fetch_unmapped)
        mu.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED, on_data_unmapped)
    else:
        # aPLib (proven flybye/fr-022 route, unchanged): per-page map ALL unmapped
        # accesses (read/write/fetch) and continue; the stub halts itself with an
        # invalid instruction when it jumps to the unresolved OEP within the image.
        def on_unmapped(mu_, access, addr, size, value, ud):
            try:
                mu_.mem_map(addr & ~0xFFF, 0x1000)
                return True
            except Exception:
                return False

        mu.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED |
                    UC_HOOK_MEM_FETCH_UNMAPPED, on_unmapped)

    try:
        mu.emu_start(pe.entry, 0, count=200000000)
    except UcError as e:
        # expected: stub jumps to unresolved OEP -> invalid instruction
        eip = mu.reg_read(UC_X86_REG_EIP)
        _emulate_stub.last_stop = (str(e), eip)

    out = bytearray(total)
    for a in range(0, total, 0x1000):
        try:
            out[a:a + 0x1000] = mu.mem_read(base + a, 0x1000)
        except Exception:
            pass
    return bytes(out)


def unpack(path, out=None, flat=False):
    """Depack `path` to its flat image (bytes). Writes `out` too if given.

    aplib / kkrunchy -> Unicorn stub emulation (original MD5-exact routes)
    kkrunchy_k7      -> Unicorn stub emulation with PE import-directory stubs
    upx              -> Unicorn stub emulation with PE import-directory stubs
    none             -> raw file bytes by default; RVA-flattened PE32 if flat=True
    ruletool         -> NotImplementedError (earlier ryg packer, out of scope)
    """
    data = open(path, "rb").read()
    packer = detect_packer(data)
    if packer == "ruletool":
        raise NotImplementedError(
            "ruletool/resultat packer (e.g. fr011) is detect-only; "
            "reverse-engineering it is out of scope")
    pe = PE(data)
    if packer == "none":
        image = flatten_pe(data) if flat else data
    elif packer == "kkrunchy_k7":
        image = _emulate_stub_imports(data, pe, flat_load=True)
    elif packer == "upx":
        image = _emulate_stub_imports(data, pe, flat_load=False)
    else:
        image = _emulate_stub(data, pe, packer)
    if out:
        open(out, "wb").write(image)
    return image
