#!/usr/bin/env python3
"""Where a palette write shows: a floppy whose AUTO program writes a colour
at a sweep of cycles, one position a line, every frame, for comparing an
emulator's picture with a reference's (Hatari, cycle exact: its AVI
frames) or a real STE's.

  palprobe.py make out.st [kind] a 720 KB floppy, AUTO\\PALPROBE.PRG
  palprobe.py show pic [ref]     each swept line's first white pixel and
                                 its white pixels (a 416 x 276 PPM or PNG,
                                 or Hatari's 832 x 552 frame), beside a
                                 reference's

The screen ($68000) is colour 1 in every display pixel (plane 0 all ones),
the palette black. The program syncs to the first display line as
tools/vcprobe.py does, then runs blocks of exactly 512 cycles from cycle
440 of a line (outside the picture): a block sets the colour black at
its start, then white at cycle X of the next line (the instruction's
start), X = 4 x its number in the sweep. So each swept line is black up
to the write and white from it. Colour 1 for lines 64-167 (the display's
pixels: X from 0 to 412), colour 0 for lines 168-271 (the borders: the
same X). The kind is the white write's instruction:
  w   move.w d1,(a5) or (a4): the write at its first cycle
  l   move.l (a3),(a4): colour 0 then 1 (both lines' kinds the same), after
      the source's two reads
  m   movem.l d1/d3,(a4): colours 0-3, after the mask's fetch
  p   move.l d1,-(a3), a3 at colour 2 (set at the block's start): the low
      word first, colour 1 then 0 (the reverse of l)
  q   move.w d1,-(a3), a3 one word past the colour (set at the block's
      start)
  c   white at the block's start, clr.w (a5) or (a4) at X: black from it
      (a read first)
In line 262's block 60 Hz over cycles 472-496 opens the bottom border, so
the picture has its borders in both emulators (416 x 276 from cycle 8 and
line 34). Interrupts stay off; the program never ends.
"""
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fdcprobe import Asm, mtool  # noqa: E402

SCREEN = 0x68000
FILL = 0xA000               # (lines 63-308: 39360 bytes)
SYNCED = 140                # the cycle the sync returns at (line 63)
PHASE = 440                 # a block's first cycle in its line
SWEEP = 104                 # X = 0, 4, ... 412
FIRST = 64                  # the first swept line
BOTTOM = 262
NOP = 0x4E71
FREQ60, FREQ50 = 0x1084, 0x1085             # move.b d4/d5,(a0)
ROW0, LEFT = 34, 8                          # the picture's first line and cycle
MOVEW0, MOVEW1 = (0x3881, 8), (0x3A81, 8)   # move.w d1,(a4) / (a5): white
BLACKW0, BLACKW1 = (0x3880, 8), (0x3A80, 8)  # move.w d0,(a4) / (a5)
BLACKL = (0x2880, 12)                       # move.l d0,(a4): colours 0 and 1
BLACKL_A3 = ((0x2880, 0x47F8, 0x8244), 20)  # the same, lea $8244.w,a3
MOVEL_PD = ((0x2701,), 12)                  # move.l d1,-(a3)
BLACKL_A3_1 = ((0x2880, 0x47F8, 0x8242), 20)  # move.l d0,(a4), lea $8242.w,a3
MOVEW_PD = ((0x3701,), 8)                   # move.w d1,-(a3)
# kind: (the block's first write, colour 1 lines; colour 0 lines), the same
# for the write at X
KINDS = {
    'w': ((BLACKW1, BLACKW0), (MOVEW1, MOVEW0)),
    'l': ((BLACKL, BLACKL), ((0x2893, 20),) * 2),                   # move.l (a3),(a4)
    'm': ((BLACKL, BLACKL), (((0x48D4, 0x000A), 24),) * 2),         # movem.l d1/d3,(a4)
    'c': ((MOVEW1, MOVEW0), ((0x4255, 12), (0x4254, 12))),         # clr.w (a5) / (a4)
    'p': ((BLACKL_A3, BLACKL_A3), (MOVEL_PD, MOVEL_PD)),            # move.l d1,-(a3)
    'q': ((BLACKL_A3, BLACKL_A3_1), (MOVEW_PD, MOVEW_PD)),          # move.w d1,-(a3)
}


def block(a, writes):
    """512 cycles from cycle PHASE of a line: the writes ((words, cycles))
    at cycles from that line's start"""
    t = PHASE
    for at, (op, cycles) in sorted(writes, key=lambda e: e[0]):
        assert at >= t and at % 4 == 0 and at + cycles <= PHASE + 512, (at, t)
        a.w(*[NOP] * ((at - t) // 4))
        a.w(*(op if isinstance(op, tuple) else (op,)))
        t = at + cycles
    a.w(*[NOP] * ((PHASE + 512 - t) // 4))


def program(kind):
    first_ops, x_ops = KINDS[kind]
    a = Asm()
    w = a.w
    a.branch(0x6000, 'main')                # bra.w main: the sync first
    a.label('sync')                         # (tools/vcprobe.py's)
    a.label('base'); w(0xB412)
    a.branch(0x6600, 'base')
    w(0x4A11)
    a.branch(0x6600, 'base')
    a.label('first'); w(0x1011)
    a.branch(0x6700, 'first')
    w(0x7210, 0x9200, 0xE369, 0x4E75)
    a.label('white'); a.l(0x0FFF0FFF)
    a.label('main')
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)                       # move.w #$2700,sr: for good
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x11FC, 0x0000, 0x8260)               # low resolution
    w(0x43F8, 0x8240)                       # lea $8240.w,a1
    w(*[0x4299] * 8)                        # clr.l (a1)+: all black
    w(0x43F9); a.l(SCREEN)                  # lea SCREEN,a1
    w(0x3E3C, FILL // 8 - 1)                # move.w #n,d7
    a.label('fill')
    w(0x22FC); a.l(0xFFFF0000)              # move.l #$ffff0000,(a1)+
    w(0x4299)                               # clr.l (a1)+
    a.branch(0x51CF, 'fill')                # dbra d7,fill
    w(0x11FC, SCREEN >> 16, 0x8201)         # the base (its low byte cleared)
    w(0x11FC, (SCREEN >> 8) & 0xFF, 0x8203)
    w(0x43F8, 0x8209, 0x45F8, 0x8207)       # lea $8209.w,a1 / lea $8207.w,a2
    w(0x41F8, 0x820A)                       # lea $820a.w,a0
    w(0x49F8, 0x8240, 0x4BF8, 0x8242)       # lea $8240.w,a4 / lea $8242.w,a5
    w(0x47FA); a.fixups.append((len(a.words), 'white')); w(0)  # lea white(pc),a3
    w(0x7800, 0x7A02)                       # moveq #0,d4 / moveq #2,d5
    w(0x7400 | ((SCREEN >> 8) & 0xFF))      # moveq #base's middle byte,d2
    w(0x4DFA); a.fixups.append((len(a.words), 'frame')); w(0)  # lea frame(pc),a6 (bra.w: too far)
    a.label('frame')
    a.bsr('sync')                           # cycle 140 of line 63 after it
    w(0x7000)                               # moveq #0,d0: black
    w(0x223C); a.l(0x0FFF0FFF)              # move.l #$0fff0fff,d1: white
    w(0x2601)                               # move.l d1,d3
    w(*[NOP] * ((PHASE - SYNCED - 20) // 4))
    for k in range(2 * SWEEP):
        line = FIRST - 1 + k                # the block's line; its write is on the next
        part = 0 if k < SWEEP else 1
        x = 4 * (k % SWEEP)
        writes = [(PHASE, first_ops[part]), (512 + x, x_ops[part])]
        if line == BOTTOM:
            writes += [(472, (FREQ60, 8)), (496, (FREQ50, 8))]
        block(a, writes)
    w(0x2880, 0x2A80)                       # move.l d0,(a4) / (a5): colours 0-3 black
    w(0x4ED6)                               # jmp (a6)
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out, kind='w'):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'PALPROBE.PRG')
        open(prg, 'wb').write(program(kind))
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def picture(path):
    """416 x 276 rows of (r, g, b): Hatari's 832 x 552 halved"""
    from PIL import Image
    im = Image.open(path).convert('RGB')
    if im.size == (832, 552):
        im = im.resize((416, 276), Image.NEAREST)
    if im.size != (416, 276):
        sys.exit('%s: %dx%d, not a bordered picture' % ((path,) + im.size))
    px = im.load()
    return [[px[x, y] for x in range(416)] for y in range(276)]


def edges(path):
    """Each swept line: its first white pixel after a black one (None: none)"""
    rows = picture(path)
    out = []
    for k in range(2 * SWEEP):
        row = rows[FIRST + k - ROW0]
        white = [sum(p) > 600 for p in row]
        first = next((x for x in range(1, 416) if white[x] and not white[x - 1]), None)
        if first is None and white[0]:
            first = 0
        out.append((first, sum(white)))
    return out


def show(path, ref=None):
    mine = edges(path)
    theirs = edges(ref) if ref else None
    same = 0
    for k, (first, n) in enumerate(mine):
        x = 4 * (k % SWEEP)
        line = 'line %3d colour %d write at %3d: white from %s (%d pixels)' % (
            FIRST + k, 1 if k < SWEEP else 0, x, first, n)
        if theirs:
            t = theirs[k]
            line += '   ref: from %s (%d)' % t
            if t == (first, n):
                same += 1
            else:
                line += '   (differ)'
        print(line)
    if theirs:
        print('%d of %d lines the same' % (same, len(mine)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'w')
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
