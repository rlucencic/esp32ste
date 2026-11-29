#!/usr/bin/env python3
"""The blitter's time as programs see it: a floppy whose AUTO program times
blits on TOS's 200 Hz clock, in HOG mode and in the shared mode (the
blitter and the 68000 taking turns on the bus), for comparing an emulator
with a reference (Hatari) or a real STE.

  blitprobe.py make out.st       a 720 KB floppy, AUTO\\BLTPROBE.PRG
  blitprobe.py show dump.bin [ref.bin]
                                 each blit's cycles (RAM from $78000: a
                                 whole-RAM dump, 256 bytes from there, or
                                 the floppy), beside a reference's

Each test repeats one blit, its registers set again each time, for about
a second with VBL masked: five shapes (a copy, an XOR with the
destination, a fill, a copy shifted with FXSR, one word a line through a
mask), each in HOG mode, in the shared mode with TOS's VDI's wait (TAS on
the control register, NOP, BMI back: the TAS sets BUSY again, which hands
the bus straight back to the blitter) and in the shared mode with a plain
BTST poll, each at two heights: the difference is the cost a line, the
rest the blit's own start and the 68000's code around it (the same on
any machine whose 68000 is timed alike: tools/cpuprobe.py). A NOP test
and a DBRA one give the clock, as in cpuprobe.py. When done the probe
writes $600DF00D at $780FC, then the results to A:\\BLTRES.BIN, and loops.
"""
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fdcprobe import Asm, mtool  # noqa: E402

RES = 0x78000
DONE = RES + 0xFC
MARK = 0x600DF00D
SRC, DST = 0x60000, 0x68000
TARGET = 8000000            # cycles a test, about a second

# (name, HOP, OP, skew byte, end masks, words a line, bus accesses a word, a line's extra)
SHAPES = [
    ('copy', 2, 3, 0x00, (0xFFFF, 0xFFFF, 0xFFFF), 20, 2, 0),
    ('xor', 2, 6, 0x00, (0xFFFF, 0xFFFF, 0xFFFF), 20, 3, 0),
    ('fill', 0, 3, 0x00, (0xFFFF, 0xFFFF, 0xFFFF), 20, 1, 0),
    ('copy FXSR skew 4', 2, 3, 0x84, (0xFFFF, 0xFFFF, 0xFFFF), 20, 2, 1),
    ('1 word, mask', 2, 3, 0x00, (0x0FF0, 0x0FF0, 0x0FF0), 1, 3, 0),
]
MODES = [('HOG', 0xC0, 'tas'), ('shared, TAS', 0x80, 'tas'), ('shared, BTST', 0x80, 'btst')]
# the copy also with polls that take the bus less or more often: what ends
# the 68000's turn, its accesses or the time
MORE_MODES = [('shared, BTST 4 NOP', 0x80, 'nops'), ('shared, BTST MULU', 0x80, 'mulu')]
HEIGHTS = (40, 80)
CALIB = [('dbra alone', [], 0), ('nop', [0x4E71] * 64, 64)]


def tests():
    out = [('calib', c) for c in CALIB]
    for shape in SHAPES:
        for mode in MODES + (MORE_MODES if shape is SHAPES[0] else []):
            for y in HEIGHTS:
                out.append(('blit', (shape, mode, y)))
    return out


def estimate(kind, t):
    """A test's cycles an iteration, roughly (for its loop count)"""
    if kind == 'calib':
        return 4 * t[2] + 12
    (name, hop, op, skew, masks, x, acc, extra), mode, y = t
    return y * (x * acc + extra) * 4 * (2 if mode[1] == 0x80 else 1) + 120


def sizes(kind, t):
    total = max(1, TARGET // estimate(kind, t))
    outer = (total + 64999) // 65000
    return total // outer, outer


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x47F9); a.l(RES)                     # lea RES,a3
    w(0x4BF9); a.l(0xFF8A00)                # lea $ff8a00,a5
    w(0x49F9); a.l(0xFF8A3C)                # lea $ff8a3c,a4
    w(0x41F9); a.l(0xFF8A00)                # halftone RAM all ones
    w(0x700F, 0x30FC, 0xFFFF, 0x51C8, 0xFFFA)
    for off in (0x20, 0x22, 0x2E, 0x30):    # increments: 2
        w(0x3B7C, 0x0002, off)
    w(0x46FC, 0x2500)                       # VBL masked
    for i, (kind, t) in enumerate(tests()):
        inner, outer = sizes(kind, t)
        if kind == 'blit':
            (name, hop, op, skew, masks, x, acc, extra), (mname, ctrl, wait), y = t
            for off, m in zip((0x28, 0x2A, 0x2C), masks):
                w(0x3B7C, m, off)           # move.w #m,off(a5)
            w(0x1B7C, hop, 0x003A, 0x1B7C, op, 0x003B, 0x1B7C, skew, 0x003D)
        a.bsr('sync')
        w(0x383C, outer - 1)                # move.w #outer-1,d4
        a.label('o%d' % i)
        w(0x3E3C, inner - 1)                # move.w #inner-1,d7
        a.label('i%d' % i)
        if kind == 'calib':
            w(*t[1])
        else:
            w(0x2B7C); a.l(SRC); w(0x0024)  # move.l #SRC,$24(a5)
            w(0x2B7C); a.l(DST); w(0x0032)
            w(0x3B7C, x, 0x0036)            # X count
            w(0x3B7C, y, 0x0038)            # Y count
            w(0x18BC, ctrl)                 # move.b #ctrl,(a4): go
            if wait == 'tas':
                w(0x4AD4, 0x4E71, 0x6BFA)   # tas (a4) / nop / bmi.s back
            elif wait == 'btst':
                w(0x0814, 0x0007, 0x66FA)   # btst #7,(a4) / bne.s back
            elif wait == 'nops':            # btst / 4 nop / bne.s back
                w(0x0814, 0x0007, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x66F2)
            else:                           # mulu d2,d1 / btst / bne.s back
                w(0xC2C2, 0x0814, 0x0007, 0x66F8)
        a.branch(0x51CF, 'i%d' % i)         # dbra d7
        a.branch(0x51CC, 'o%d' % i)         # dbra d4
        a.bsr('store')
    w(0x46FC, 0x2300)
    w(0x23FC); a.l(MARK); a.l(DONE)
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)
    w(0x4879); a.l(RES)
    w(0x2F3C); a.l(0x100)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    a.label('sync')                         # d5: _hz_200 just after it moved
    w(0x2A38, 0x04BA)
    a.label('s1'); w(0xBAB8, 0x04BA); a.branch(0x6700, 's1')
    w(0x2A38, 0x04BA, 0x4E75)
    a.label('store')                        # move.l _hz_200,d0 / sub.l d5,d0 / move.l d0,(a3)+
    w(0x2038, 0x04BA, 0x9085, 0x26C0, 0x4E75)
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\BLTRES.BIN\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


assert 4 * len(tests()) <= DONE - RES


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'BLTPROBE.PRG')
        open(prg, 'wb').write(program())
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def results(path):
    raw = open(path, 'rb').read()
    if len(raw) == 737280:
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::BLTRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > RES:
        raw = raw[RES:RES + 256]
    if struct.unpack_from('>I', raw, DONE - RES)[0] != MARK:
        sys.exit('%s: the probe didn\'t finish' % path)
    return struct.unpack_from('>%dI' % len(tests()), raw, 0)


def cycles(ticks):
    """Each test's cycles an iteration, from the clock the NOP and DBRA
    tests give (cpuprobe.py's way)"""
    ts = tests()
    n = [sizes(k, t)[0] * sizes(k, t)[1] for k, t in ts]
    t0, t1 = ticks[0] * 0.005, ticks[1] * 0.005
    d = 256 * n[1] * t0 / (n[0] * t1 - n[1] * t0)
    f = n[0] * d / t0
    return {ts[i][1]: f * ticks[i] * 0.005 / n[i] for i in range(2, len(ts))}, f / 1e6


def show(path, ref=None):
    mine, f = cycles(results(path))
    theirs, rf = cycles(results(ref)) if ref else (None, None)
    print('%-18s %-13s %7s %7s %8s %8s %8s' % ('cycles a line;', '', 'HOG', 'this', 'ref', 'start', 'ref'))
    print('%-18s %-13s %7s %7s %8s %8s %8s' % ('a blit\'s start', '', '4/acc.', '', '', '+code', ''))
    for shape in SHAPES:
        (name, hop, op, skew, masks, x, acc, extra) = shape
        for mode in MODES + (MORE_MODES if shape is SHAPES[0] else []):
            ya, yb = HEIGHTS
            line = (mine[(shape, mode, yb)] - mine[(shape, mode, ya)]) / (yb - ya)
            start = mine[(shape, mode, ya)] - ya * line
            out = '%-18s %-13s %7d %7.1f' % (name, mode[0], (x * acc + extra) * 4, line)
            if ref:
                rline = (theirs[(shape, mode, yb)] - theirs[(shape, mode, ya)]) / (yb - ya)
                out += ' %8.1f %8.0f %8.0f' % (rline, start, theirs[(shape, mode, ya)] - ya * rline)
            else:
                out += ' %8s %8.0f' % ('', start)
            print(out)
    print('clock seen (MHz) %.3f%s' % (f, '  ref %.3f' % rf if ref else ''))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
