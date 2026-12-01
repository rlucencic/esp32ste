#!/usr/bin/env python3
"""Pasti .STX floppy images: dump one, or check the structure of many.

  stx.py dump disk.stx [track]     tracks, sectors, flags, positions
  stx.py scan <zip or folder> ...  every image (TOSEC's zips of zips too):
                                   the layout's checks and the features used

The format as Jean Louis-Guerin's "Pasti File Documentation" (0.5, 2014)
describes it: little-endian except the ID's CRC (as on the disk) and the
timing values (big-endian).
"""
import io
import os
import struct
import sys
import zipfile
from collections import Counter

TRK_SECT, TRK_PROT, TRK_IMAGE, TRK_SYNC = 0x01, 0x20, 0x40, 0x80
F_BITWIDTH, F_CRC, F_RNF, F_DELETED, F_FUZZY = 0x01, 0x08, 0x10, 0x20, 0x80


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


class Sector:
    pass


class Track:
    pass


def parse(data):
    """The tracks of an image; raises ValueError on what doesn't fit"""
    if len(data) < 16 or data[:4] != b"RSY\0":
        raise ValueError("not a Pasti image")
    version, tool, _, count, revision = struct.unpack_from("<HHHBB", data, 4)
    if version != 3:
        raise ValueError(f"version {version}")
    tracks = []
    pos = 16
    for _ in range(count):
        if pos + 16 > len(data):
            raise ValueError(f"track record at {pos} past the end")
        t = Track()
        t.pos = pos
        (t.size, t.fuzzy_count, t.nsect, t.flags, t.length, t.number,
         t.type) = struct.unpack_from("<IIHHHBB", data, pos)
        t.track, t.side = t.number & 0x7F, t.number >> 7
        end = pos + t.size
        if t.size < 16 or end > len(data):
            raise ValueError(f"track record at {pos}: size {t.size}")
        p = pos + 16
        t.sectors = []
        if t.flags & TRK_SECT:
            for i in range(t.nsect):
                s = Sector()
                (s.offset, s.bitpos, s.read_time, s.c, s.h, s.r, s.n, s.crc_bytes,
                 s.flags, s.reserved) = struct.unpack_from("<IHHBBBB2sBB", data, p)
                s.size = 128 << (s.n & 3)
                t.sectors.append(s)
                p += 16
            t.fuzzy = data[p:p + t.fuzzy_count]
            p += t.fuzzy_count
            t.data_start = p
            t.image = None
            t.sync = None
            if t.flags & TRK_IMAGE:
                if t.flags & TRK_SYNC:
                    t.sync, isize = struct.unpack_from("<HH", data, p)
                    hdr = 4
                else:
                    (isize,) = struct.unpack_from("<H", data, p)
                    hdr = 2
                t.image = data[p + hdr:p + hdr + isize]
                t.image_end = p + hdr + isize
            fz = 0
            for s in t.sectors:
                s.fuzzy = None
                if s.flags & F_FUZZY:
                    s.fuzzy = t.fuzzy[fz:fz + s.size]
                    fz += s.size
                s.data = None if s.flags & F_RNF else data[p + s.offset:p + s.offset + s.size]
            t.fuzzy_used = fz
            t.timing = None
            t.timing_pos = None
            if revision == 2 and any(s.flags & F_BITWIDTH for s in t.sectors):
                # Just after the track data: its last byte, the image's or a
                # sector image's, rounded up to a word
                last = t.image_end if t.image is not None else p
                for s in t.sectors:
                    if not s.flags & F_RNF:
                        last = max(last, p + s.offset + s.size)
                last += last & 1
                t.timing_pos = last
                if last + 4 <= end:
                    tflags, tsize = struct.unpack_from("<HH", data, last)
                    t.timing_flags = tflags
                    t.timing = data[last + 4:last + tsize]
                    t.timing_end = last + tsize
        else:
            for i in range(t.nsect):
                s = Sector()
                s.offset, s.bitpos, s.read_time = i * 512, 0, 0
                s.c, s.h, s.r, s.n = t.track, t.side, i + 1, 2
                s.crc_bytes = None
                s.flags, s.reserved, s.size = 0, 0, 512
                s.fuzzy = None
                s.data = data[p + i * 512:p + i * 512 + 512]
                t.sectors.append(s)
            t.fuzzy = b""
            t.image = None
            t.sync = None
            t.timing = None
            t.fuzzy_used = 0
        t.end = end
        tracks.append(t)
        pos = end
    return {"tool": tool, "revision": revision, "tracks": tracks, "end": pos, "len": len(data)}


def id_crc(s):
    return crc16(bytes([0xA1, 0xA1, 0xA1, 0xFE, s.c, s.h, s.r, s.n]))


def dump(path, only=None):
    img = parse(open(path, "rb").read())
    print(f"tool ${img['tool']:02X} revision {img['revision']}, {len(img['tracks'])} tracks,"
          f" records end at {img['end']} of {img['len']}")
    for t in img["tracks"]:
        if only is not None and t.track != only:
            continue
        extra = []
        if t.image is not None:
            extra.append(f"image {len(t.image)}" + (f" sync {t.sync}" if t.sync is not None else ""))
        if t.fuzzy_count:
            extra.append(f"fuzzy {t.fuzzy_count}")
        if t.timing is not None:
            extra.append(f"timing {len(t.timing)} flags {t.timing_flags}")
        print(f"track {t.track:2d}.{t.side} flags ${t.flags:02X} {t.nsect:2d} sectors length {t.length}"
              f" {' '.join(extra)}")
        if not t.flags & TRK_SECT:
            continue
        for s in t.sectors:
            crc = "    " if s.crc_bytes is None else s.crc_bytes.hex()
            ok = "" if s.crc_bytes is None or int.from_bytes(s.crc_bytes, "big") == id_crc(s) else " idcrc!"
            print(f"   @{s.bitpos:5d} ({s.bitpos // 8:4d}) id {s.c:3d} {s.h:3d} {s.r:3d} {s.n:3d} {crc}"
                  f" flags ${s.flags:02X} time {s.read_time:5d} off {s.offset:5d}{ok}")


def images(arg):
    """(name, bytes) of every .stx under a folder or in a zip (of zips)"""
    if os.path.isdir(arg):
        for root, _, files in os.walk(arg):
            for f in sorted(files):
                p = os.path.join(root, f)
                if f.lower().endswith(".stx"):
                    yield p, open(p, "rb").read()
                elif f.lower().endswith(".zip"):
                    yield from images(p)
        return
    z = zipfile.ZipFile(arg)
    for name in z.namelist():
        if name.lower().endswith(".stx"):
            yield name, z.read(name)
        elif name.lower().endswith(".zip"):
            inner = zipfile.ZipFile(io.BytesIO(z.read(name)))
            for n in inner.namelist():
                if n.lower().endswith(".stx"):
                    yield f"{name}/{n}", inner.read(n)


def scan(args):
    c = Counter()
    notes = []
    for arg in args:
        for name, data in images(arg):
            c["images"] += 1
            try:
                img = parse(data)
            except (ValueError, struct.error) as e:
                c["unreadable"] += 1
                notes.append(f"{name}: {e}")
                continue
            c[f"revision {img['revision']}"] += 1
            c[f"tool ${img['tool']:02X}"] += 1
            if img["end"] != img["len"]:
                c["trailing bytes"] += 1
            feats = set()
            for t in img["tracks"]:
                c["tracks"] += 1
                if t.track >= 80:
                    feats.add("track 80+")
                if not t.flags & TRK_SECT:
                    c["tracks without descriptors"] += 1
                    continue
                if t.image is not None:
                    feats.add("track image")
                    if t.sync is not None:
                        c["images with sync"] += 1
                        if t.sync < len(t.image) and t.image[t.sync] != 0xA1:
                            c["sync offset not on $A1"] += 1
                    if len(t.image) != t.length:
                        c["image size != track length"] += 1
                if t.fuzzy_used != t.fuzzy_count:
                    c["fuzzy count != sectors' sizes"] += 1
                ids = Counter((s.c, s.r) for s in t.sectors)
                if any(v > 1 for v in ids.values()):
                    feats.add("duplicate IDs")
                prev = -1
                for s in t.sectors:
                    c["sectors"] += 1
                    if s.bitpos < prev:
                        c["positions not in order"] += 1
                    prev = s.bitpos
                    if s.crc_bytes is not None:
                        be = int.from_bytes(s.crc_bytes, "big")
                        if be == id_crc(s):
                            c["id crc big-endian right"] += 1
                        elif int.from_bytes(s.crc_bytes, "little") == id_crc(s):
                            c["id crc little-endian right"] += 1
                        else:
                            c["id crc wrong"] += 1
                            if not (s.flags & F_CRC and s.flags & F_RNF):
                                c["id crc wrong, not flagged"] += 1
                    if s.flags & F_RNF and s.flags & F_CRC:
                        feats.add("ID CRC error")
                    elif s.flags & F_RNF:
                        feats.add("no data")
                    elif s.flags & F_CRC:
                        feats.add("data CRC error")
                    if s.flags & F_DELETED:
                        feats.add("deleted data")
                    if s.flags & F_FUZZY:
                        feats.add("fuzzy")
                    if s.flags & F_BITWIDTH:
                        feats.add(f"bit width rev {img['revision']}")
                    if s.read_time:
                        feats.add("read time")
                    if s.n & 3 != 2:
                        feats.add(f"size {128 << (s.n & 3)}")
                    if s.n > 3:
                        feats.add("size code > 3")
                    if s.r > 20 or s.r == 0:
                        feats.add("odd sector numbers")
                    if s.c != t.track:
                        feats.add("ID track != track")
                    if s.data is not None and t.image is not None:
                        st = t.data_start
                        if t.image_end - len(t.image) <= st + s.offset < t.image_end:
                            c["sector data inside the image"] += 1
                if t.timing_pos is not None:
                    if t.timing is None:
                        c["timing record missing"] += 1
                        notes.append(f"{name}: track {t.track}.{t.side} timing at {t.timing_pos}, "
                                     f"record ends {t.end}")
                    else:
                        c[f"timing flags {t.timing_flags}"] += 1
                        if t.timing_end != t.end and t.timing_end + 1 != t.end:
                            c["timing record not at the end"] += 1
                            notes.append(f"{name}: track {t.track}.{t.side} timing ends {t.timing_end},"
                                         f" record {t.end}")
                        need = sum(s.size // 16 * 2 for s in t.sectors if s.flags & F_BITWIDTH)
                        if need != len(t.timing):
                            c["timing size != sectors'"] += 1
                            notes.append(f"{name}: track {t.track}.{t.side} timing {len(t.timing)},"
                                         f" sectors want {need}")
            for f in feats:
                c["images with " + f] += 1
    for k, v in sorted(c.items()):
        print(f"{v:7d}  {k}")
    for n in notes[:60]:
        print(n)
    if len(notes) > 60:
        print(f"... {len(notes) - 60} more")


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "dump":
        dump(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else None)
    elif len(sys.argv) >= 3 and sys.argv[1] == "scan":
        scan(sys.argv[2:])
    else:
        print(__doc__)
        sys.exit(1)
