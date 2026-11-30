#!/usr/bin/env python3
"""When Timer B's interrupt comes (event count mode: display enable's end),
as programs see it: a floppy whose AUTO program has Timer B interrupt every
line and its handler read the video counter's low byte 24 times, 12
cycles apart, into the next line's fetch; for comparing an emulator with a
reference (Hatari, cycle exact) or a real STE.

  tbprobe.py make out.st         a 720 KB floppy, AUTO\\TBPROBE.PRG
  tbprobe.py show dump.bin [ref.bin]
                                 each interrupt's handler start, in cycles
                                 from its line's start (RAM from $60000: a
                                 whole-RAM dump, 1 KB from there, or the
                                 floppy), beside a reference's

The main program waits in STOP #$2500 (HBL and VBL masked, the MFP's level
6 not), Timer B alone enabled (data 1). A handler's first read is the
held counter (the line's end); the reads climb again from the next line's
display enable (cycle 56 at 50 Hz, 2 bytes every 4 cycles), so the first
climbing read's value and index give its start: 512 + 56 + 2 x value - 12
x index (the handler's first instruction is the first read). 8
interrupts. When done the probe writes $600DF00D at $780FC, then the
records to A:\\TBRES.BIN, and loops (save 1 KB from $60000).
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
READS, COUNT = 24, 8


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    # two frames on (VBLs, TOS's _frclock): the lines then 50 Hz ones (a
    # frame begun at 60 Hz has display enable from 52, the formula 4 more)
    w(0x46FC, 0x2300)                       # move.w #$2300,sr
    w(0x2038, 0x0466)                       # move.l $466.w,d0
    w(0x5480)                               # addq.l #2,d0
    a.label('frames')
    w(0xB0B8, 0x0466)                       # cmp.l $466.w,d0
    a.branch(0x6E00, 'frames')              # bgt.w frames
    w(0x46FC, 0x2700)
    for i, reg in enumerate((0xFA07, 0xFA09, 0xFA13, 0xFA15, 0xFA1B, 0xFA21)):
        w(0x13F8, reg); a.l(RES + 0xE0 + i)     # IERA, IERB, IMRA, IMRB, TBCR, TBDR kept
    w(0x23F8, 0x0120); a.l(RES + 0xF0)      # Timer B's vector kept
    w(0x4238, 0xFA07, 0x4238, 0xFA09)       # clr.b IERA, IERB
    w(0x4238, 0xFA1B)                       # clr.b TBCR: stopped
    w(0x11FC, 0x0001, 0xFA21)               # move.b #1,TBDR
    a.pea_pc('tb'); w(0x21DF, 0x0120)       # move.l (sp)+,$120.w
    w(0x43F8, 0x8209)                       # lea $8209.w,a1
    w(0x47F9); a.l(BUF)                     # lea BUF,a3
    w(0x7E00)                               # moveq #0,d7: interrupts taken
    w(0x11FC, 0x0001, 0xFA07)               # move.b #1,IERA: Timer B
    w(0x11FC, 0x0001, 0xFA13)               # move.b #1,IMRA
    w(0x11FC, 0x0008, 0xFA1B)               # move.b #8,TBCR: event count
    a.label('wait')
    w(0x4E72, 0x2500)                       # stop #$2500
    w(0x0C47, COUNT)                        # cmpi.w #8,d7
    a.branch(0x6600, 'wait')
    w(0x46FC, 0x2700)
    w(0x4238, 0xFA1B)                       # Timer B stopped
    for i, reg in enumerate((0xFA07, 0xFA09, 0xFA13, 0xFA15, 0xFA1B, 0xFA21)):
        w(0x11F9); a.l(RES + 0xE0 + i); w(reg)
    w(0x21F9); a.l(RES + 0xF0); w(0x0120)
    w(0x46FC, 0x2300)
    w(0x23FC); a.l(MARK); a.l(DONE)
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)
    w(0x4879); a.l(BUF)
    w(0x2F3C); a.l(SIZE)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    a.label('tb')                           # the handler: 24 reads (288 cycles: done before the next line's interrupt)
    w(*[0x16D1] * READS)                    # move.b (a1),(a3)+
    w(0x5247)                               # addq.w #1,d7
    w(0x0C47, COUNT)                        # cmpi.w #8,d7
    a.branch(0x6600, 'more')
    w(0x4238, 0xFA1B)                       # (the last: Timer B stopped)
    a.label('more')
    w(0x11FC, 0x00FE, 0xFA0F)               # move.b #$fe,ISRA: in service no more
    w(0x4E73)                               # rte
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\TBRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'TBPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::TBRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    out = []
    for k in range(COUNT):
        r = raw[k * READS:(k + 1) * READS]
        held = r[0]
        i = next((i for i in range(1, READS) if r[i] != held), None)
        if i is None:
            out.append((None, r))
            continue
        # the line's end is the next line's start address: the climb counts from it
        v = (r[i] - held) & 0xFF
        out.append((512 + 56 + 2 * v - 12 * i, r))
    return out


def show(path, ref=None):
    mine = results(path)
    theirs = results(ref) if ref else None
    for k, (start, r) in enumerate(mine):
        line = 'interrupt %d: handler from cycle %s of its line' % (k, start)
        if theirs:
            line += '   ref: %s' % theirs[k][0]
        print(line)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
