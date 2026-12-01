#!/usr/bin/env python3
"""Magic Shadow Archiver (.MSA) images, written independently of the
emulator's floppy.c to check what it writes back.

  msa.py pack in.st out.msa      a raw image (its BPB's geometry) packed
  msa.py unpack in.msa out.st    an MSA unpacked
  msa.py check in.msa [raw.st]   the header, each track's coding checked
                                 (lengths, the data's end); with raw.st,
                                 compared with it

The format: a header of five big-endian words ($0E0F, sectors a track,
sides - 1, first and last track), then each track (side 0, side 1, ...):
its length, then its bytes, run-length coded as $E5 <byte> <count.w>
(any $E5 in the data coded that way) unless the length is the whole
track's (stored as is).
"""
import struct
import sys

SECTOR = 512


def unpack_track(data, track_bytes):
    if len(data) == track_bytes:
        return bytes(data), None
    out = bytearray()
    i = 0
    while i < len(data):
        if data[i] == 0xE5:
            if i + 3 >= len(data):
                return None, 'a run cut short at %d' % i
            out += bytes([data[i + 1]]) * struct.unpack('>H', data[i + 2:i + 4])[0]
            i += 4
        else:
            out.append(data[i])
            i += 1
    if len(out) != track_bytes:
        return None, '%d bytes unpacked, not %d' % (len(out), track_bytes)
    return bytes(out), None


def pack_track(raw):
    out = bytearray()
    i = 0
    while i < len(raw):
        run = 1
        while i + run < len(raw) and raw[i + run] == raw[i]:
            run += 1
        if run >= 4 or raw[i] == 0xE5:
            out += bytes([0xE5, raw[i]]) + struct.pack('>H', run)
            i += run
        else:
            out.append(raw[i])
            i += 1
    return bytes(out) if len(out) < len(raw) else bytes(raw)


def read_msa(path):
    data = open(path, 'rb').read()
    magic, spt, sides, first, last = struct.unpack('>5H', data[:10])
    if magic != 0x0E0F:
        sys.exit('%s: not an MSA image' % path)
    sides += 1
    track_bytes = spt * SECTOR
    raw = bytearray(track_bytes * sides * first)
    pos, problems, packed = 10, [], 0
    for t in range(first, last + 1):
        for s in range(sides):
            n = struct.unpack('>H', data[pos:pos + 2])[0]
            track, err = unpack_track(data[pos + 2:pos + 2 + n], track_bytes)
            if err:
                problems.append('track %d side %d: %s' % (t, s, err))
                track = bytes(track_bytes)
            packed += n < track_bytes
            raw += track
            pos += 2 + n
    if pos != len(data):
        problems.append('%d bytes after the last track' % (len(data) - pos))
    return (spt, sides, first, last), bytes(raw), problems, packed


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    cmd = sys.argv[1]
    if cmd == 'pack':
        raw = open(sys.argv[2], 'rb').read()
        spt, sides = struct.unpack('<HH', raw[0x18:0x1C])
        track_bytes = spt * SECTOR
        tracks = len(raw) // (track_bytes * sides)
        out = bytearray(struct.pack('>5H', 0x0E0F, spt, sides - 1, 0, tracks - 1))
        for i in range(tracks * sides):
            t = pack_track(raw[i * track_bytes:(i + 1) * track_bytes])
            out += struct.pack('>H', len(t)) + t
        open(sys.argv[3], 'wb').write(out)
        print('%d tracks, %d sides, %d sectors: %d bytes from %d' % (tracks, sides, spt, len(out), len(raw)))
    elif cmd in ('unpack', 'check'):
        (spt, sides, first, last), raw, problems, packed = read_msa(sys.argv[2])
        print('%d sectors, %d side(s), tracks %d-%d, %d of %d tracks packed' %
              (spt, sides, first, last, packed, (last - first + 1) * sides))
        for p in problems:
            print('  ' + p)
        if cmd == 'unpack':
            open(sys.argv[3], 'wb').write(raw)
        elif len(sys.argv) > 3:
            ref = open(sys.argv[3], 'rb').read()
            if ref == raw:
                print('the same as %s' % sys.argv[3])
            else:
                diff = [i for i in range(0, min(len(ref), len(raw)), SECTOR)
                        if ref[i:i + SECTOR] != raw[i:i + SECTOR]]
                print('differs from %s: %d bytes against %d, %d sectors (first %s)' %
                      (sys.argv[3], len(raw), len(ref), len(diff), diff[:1]))
        sys.exit(1 if problems else 0)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
