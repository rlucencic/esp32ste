#!/usr/bin/env python3
"""A Spectrum 512 picture as the format says it shows, for checking an
emulator's colours within a line without a reference emulator.

  spcref.py png in.spc out.png       the picture (320 x 200, line 0 black)
  spcref.py check in.spc pic [...]   each picture (a host PPM or a PNG, the
                                     320 x 200 screen) against it: pixels
                                     that differ, by 4-bit levels

.SPC (Trio Engineering's compressed Spectrum 512): "SP", a reserved word,
the bitmap's and the palettes' lengths, the bitmap (RLE: a byte x < 128
then x + 1 bytes, else one byte 258 - x times; the four planes one after
another, 199 lines of 40 bytes each, the first line not stored), then 597
palettes (3 a line) of a 15-bit mask and the colours it names (colour 15
black). Pixel x of colour c takes the line's palette 0, 1 or 2 by the
format's rule: x1 = 10c + 1 (c even) or 10c - 5 (c odd); palette 1 from x1,
2 from x1 + 160. The viewer's colour writes put them there: a picture the
emulator shows the same is timed to the pixel.
"""
import struct
import sys

from PIL import Image


def unpack_bitmap(data, length):
    out = bytearray()
    i = 0
    while i < length and len(out) < 31840:
        x = data[i]
        i += 1
        if x < 128:
            out += data[i:i + x + 1]
            i += x + 1
        else:
            out += bytes([data[i]]) * (258 - x)
            i += 1
    return bytes(out[:31840])


def unpack_palettes(data):
    pals = []
    i = 0
    for _ in range(597):
        mask = struct.unpack_from('>H', data, i)[0]
        i += 2
        pal = []
        for c in range(16):
            if c < 15 and mask >> c & 1:
                pal.append(struct.unpack_from('>H', data, i)[0])
                i += 2
            else:
                pal.append(0)
        pals.append(pal)
    return pals


def levels(c):
    """An STE colour's 4-bit levels (bit 3 of each nibble the lowest)"""
    return tuple(((c >> s & 7) << 1) | (c >> s >> 3 & 1) for s in (8, 4, 0))


def decode(path):
    """200 rows of 320 (r, g, b) levels 0-15"""
    raw = open(path, 'rb').read()
    flag, _, blen, clen = struct.unpack_from('>HHII', raw, 0)
    if flag != 0x5350:
        sys.exit('%s: not an SPC picture' % path)
    planes = unpack_bitmap(raw[12:], blen)
    pals = unpack_palettes(raw[12 + blen:12 + blen + clen])
    rows = [[(0, 0, 0)] * 320]
    for y in range(1, 200):
        row = []
        for x in range(320):
            byte, bit = x // 8, 7 - x % 8
            c = 0
            for p in range(4):
                c |= (planes[p * 7960 + (y - 1) * 40 + byte] >> bit & 1) << p
            x1 = 10 * c + (-5 if c & 1 else 1)
            k = c + 16 if x1 <= x < x1 + 160 else c + 32 if x >= x1 + 160 else c
            row.append(levels(pals[(y - 1) * 3 + k // 16][k % 16]))
        rows.append(row)
    return rows


def check(spc, pics):
    ref = decode(spc)
    for path in pics:
        im = Image.open(path).convert('RGB')
        if im.size != (320, 200):
            print('%s: %dx%d, not the 320 x 200 screen' % ((path,) + im.size))
            continue
        px = im.load()
        bad = sum(tuple(round(v * 15 / 255) for v in px[x, y]) != ref[y][x]
                  for y in range(1, 200) for x in range(320))
        print('%s: %d of %d pixels differ' % (path, bad, 199 * 320))


def png(spc, out):
    im = Image.new('RGB', (320, 200))
    px = im.load()
    for y, row in enumerate(decode(spc)):
        for x, lv in enumerate(row):
            px[x, y] = tuple(v * 17 for v in lv)
    im.save(out)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'png':
        png(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'check':
        check(sys.argv[2], sys.argv[3:])
    else:
        sys.exit(__doc__)
