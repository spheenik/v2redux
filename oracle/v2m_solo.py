#!/usr/bin/env python3
"""v2m_solo.py -- rewrite a .v2m so only selected channels sound.

    v2m_solo.py in.v2m out.v2m --keep 3,4        # only channels 3 and 4 play
    v2m_solo.py in.v2m out.v2m --mute 0,4        # everything but 0 and 4

Works on every format version (v0..v6): the MIDI section (header, global
events, 16 channel streams) has the same layout in all of them and is left
verbatim by the loader's upgrade path, so the file keeps its version, its
globals and its patches byte-for-byte.

Method: for each muted channel the note-on velocity stream is zeroed. Events
are kept, so tick timing, song length, program/controller/pitch-bend events
and every global (reverb, delay, compressor ...) stay identical; the muted
channel sends "note-on vel 0" = note-off for a note that is not sounding,
which the synth ignores, and never allocates a voice. (Deleting the events
instead would shorten the song, because the song ends with the last event of
any channel, and would drop the channel's program/controller setup.)

NOT equivalent to the port's channel mask (portrender ... chan_mask_hex) in
general: the mask silences a channel's output but the muted channels' notes
still take voice slots, so the kept notes can land on other voices than in the
solo file. Voices carry state from earlier notes (oscillator phase without
keysync, filter, distortion and noise state, the v6 seeds[idx] noise seeds), so
the two renders differ even without voice stealing. For oracle-vs-port
comparison use the solo file on both sides, not the mask.

A channel's note stream (n = note count) is five byte planes of n bytes:
3 time bytes, note delta, velocity delta (running sums, mod 256); the
velocity plane is the last n bytes.
"""
import argparse, struct, sys


def parse(d):
    """Return (list of (note_count, notes_offset) for the 16 channels)."""
    pos = 8
    gdnum, = struct.unpack_from("<I", d, pos); pos += 4
    pos += 10 * gdnum
    chans = []
    for _ in range(16):
        n, = struct.unpack_from("<I", d, pos); pos += 4
        if not n:
            chans.append((0, 0))
            continue
        chans.append((n, pos))
        pos += 5 * n
        pcn, = struct.unpack_from("<I", d, pos); pos += 4 + 4 * pcn
        pbn, = struct.unpack_from("<I", d, pos); pos += 4 + 5 * pbn
        for _c in range(7):
            ccn, = struct.unpack_from("<I", d, pos); pos += 4 + 4 * ccn
    if pos > len(d):
        raise ValueError("truncated v2m")
    return chans


def chanlist(s):
    out = set()
    for t in s.split(","):
        t = t.strip()
        if t:
            c = int(t, 0)
            if not 0 <= c <= 15:
                raise ValueError("channel %d out of range 0..15" % c)
            out.add(c)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src"); ap.add_argument("dst")
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--keep", help="comma list of channels (0..15) that keep playing")
    g.add_argument("--mute", help="comma list of channels (0..15) to silence")
    a = ap.parse_args()
    d = bytearray(open(a.src, "rb").read())
    chans = parse(d)
    sel = chanlist(a.keep if a.keep is not None else a.mute)
    muted = set(range(16)) - sel if a.keep is not None else sel
    for ch in sorted(muted):
        n, off = chans[ch]
        if n:
            d[off + 4 * n: off + 5 * n] = bytes(n)
    open(a.dst, "wb").write(d)
    played = [c for c in range(16) if chans[c][0] and c not in muted]
    print("channels with notes kept: %s; muted: %s" % (
        ",".join(map(str, played)) or "-",
        ",".join(str(c) for c in sorted(muted) if chans[c][0]) or "-"), file=sys.stderr)


if __name__ == "__main__":
    main()
