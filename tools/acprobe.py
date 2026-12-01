#!/usr/bin/env python3
"""An interrupt taken while the 68000 polls the keyboard's ACIA (an access
timed by the E clock), as The Overscan Demos' main loop does: a floppy
whose AUTO program syncs to the display, starts MFP Timer A at a fixed
cycle and loops on `btst #0,$fffc00.w / beq` until the timer's handler
records where it began (the video counter's low byte: a display line's
position to 4 cycles), for comparing an emulator with a reference (Hatari,
cycle exact) or a real STE.

  acprobe.py make out.st         a 720 KB floppy, AUTO\\ACPROBE.PRG
  acprobe.py show dump.bin [ref.bin]
                                 each frame's handler position (RAM from
                                 $60000: a whole-RAM dump, 1 KB from there,
                                 or the floppy), beside a reference's

Per frame (20 of them, so the E clock's phase against the line goes
round: a frame's 160256 cycles leave it 6 on): the sync to line 63 (cycle
140) as tools/vcprobe.py does, NOPs to cycle 60 of line 64, Timer A
started there (delay mode, prescaler 4, data 12, 13, 14 or 15: 157-196
cycles, inside the display), level 6 let in, the loop. The handler reads
$ff8209, stops the timer and returns to the next frame's code (the
stacked PC set). When done the probe writes $600DF00D at $780FC, then the
records to A:\\ACRES.BIN, and loops.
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
BUF = 0x60000
SIZE = 0x400
FRAMES = 20
DATAS = (12, 13, 14, 15)
NOP = 0x4E71
TACR, TADR, IERA, IPRA, ISRA, IMRA = 0xFA19, 0xFA1F, 0xFA07, 0xFA0B, 0xFA0F, 0xFA13
START = 140                                 # the sync's end, line 63
AT = 512 + 60                               # the timer's start: line 64, cycle 60


def program():
    a = Asm()
    w = a.w
    a.branch(0x6000, 'main')
    a.label('sync')                         # (tools/vcprobe.py's)
    a.label('base'); w(0xB412)
    a.branch(0x6600, 'base')
    w(0x4A11)
    a.branch(0x6600, 'base')
    a.label('first'); w(0x1011)
    a.branch(0x6700, 'first')
    w(0x7210, 0x9200, 0xE369, 0x4E75)
    a.label('handler')
    w(0x16D1)                               # move.b (a1),(a3)+: the counter's low byte
    w(0x4238, TACR)                         # stopped
    w(0x11FC, 0x00DF, ISRA)                 # in service no more
    w(0x2F4D, 0x0002)                       # move.l a5,2(sp): back to the next frame
    w(0x4E73)                               # rte
    a.label('main')
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x46FC, 0x2300)                       # two frames on: the frames 50 Hz ones
    w(0x2038, 0x0466, 0x5480)
    a.label('frames')
    w(0xB0B8, 0x0466)
    a.branch(0x6E00, 'frames')
    w(0x46FC, 0x2700)
    for i, reg in enumerate((IERA, 0xFA09, IMRA, 0xFA15, TACR, TADR)):
        w(0x13F8, reg); a.l(RES + 0xE0 + i)     # kept
    w(0x23F8, 0x0134); a.l(RES + 0xF0)
    w(0x4238, IERA, 0x4238, 0xFA09)         # only Timer A from here
    w(0x11FC, 0x0020, IERA, 0x11FC, 0x0020, IMRA)
    a.pea_pc('handler'); w(0x21DF, 0x0134)  # move.l (sp)+,$134.w
    w(0x43F8, 0x8209, 0x45F8, 0x8207)       # lea $8209.w,a1 / lea $8207.w,a2
    w(0x1438, 0x8203)                       # move.b $8203.w,d2: the base's middle byte
    w(0x47F9); a.l(BUF)                     # lea BUF,a3
    for f in range(FRAMES):
        n = DATAS[f % len(DATAS)]
        nxt = 'f%d' % (f + 1)
        w(0x4BFA); a.fixups.append((len(a.words), nxt)); w(0)  # lea next(pc),a5
        w(0x4238, TACR)                     # clr.b TACR
        w(0x11FC, n, TADR)                  # move.b #n,TADR
        w(0x11FC, 0x00DF, IPRA)             # nothing pending
        a.bsr('sync')                       # cycle 140 of line 63 after it
        # to the start: lea/clr/move above came before the sync; NOPs now
        w(*[NOP] * ((AT - START - 8) // 4))
        w(0x11FC, 0x0001, TACR)             # move.b #1,TACR: started (its write 8 cycles in)
        w(0x46FC, 0x2500)                   # level 6 in
        a.label('loop%d' % f)
        w(0x0838, 0x0000, 0xFC00)           # btst #0,$fc00.w
        a.branch(0x6700, 'loop%d' % f)      # beq.w loop
        a.label('stuck%d' % f)
        a.branch(0x6000, 'stuck%d' % f)     # (a key came: stays)
        a.label(nxt)
        w(0x46FC, 0x2700)
    w(0x4238, TACR)
    for i, reg in enumerate((IERA, 0xFA09, IMRA, 0xFA15, TACR, TADR)):
        w(0x11F9); a.l(RES + 0xE0 + i); w(reg)
    w(0x21F9); a.l(RES + 0xF0); w(0x0134)
    w(0x46FC, 0x2300)
    w(0x23FC); a.l(MARK); a.l(DONE)
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)
    w(0x4879); a.l(BUF)
    w(0x2F3C); a.l(SIZE)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\ACRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'ACPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::ACRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    return list(raw[:FRAMES])


def show(path, ref=None):
    """Beside a reference: at the rotation (a multiple of the data's 4
    frames) that matches best. Each frame moves the E clock's phase 6
    cycles on, so the 20 frames give every data its 5 phases; the phase
    the first frame starts at depends on how long TOS took to boot (one
    instruction's time there moves it), not on the E clock's model"""
    mine = results(path)
    theirs = results(ref) if ref else None
    n = len(mine)
    rot = 0
    if theirs:
        rot = max(range(0, n, len(DATAS)), key=lambda r: sum(mine[f] == theirs[(f + r) % n] for f in range(n)))
    same = 0
    for f, v in enumerate(mine):
        line = 'frame %2d data %d: counter $%02x (cycle %d of line 64)' % (
            f, DATAS[f % len(DATAS)], v, 56 + 2 * v)
        if theirs:
            t = theirs[(f + rot) % n]
            line += '   ref $%02x' % t + ('' if t == v else '   (differ)')
            same += t == v
        print(line)
    if theirs:
        print('%d of %d the same%s' % (same, n, ' (the reference %d frames on)' % rot if rot else ''))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
