#!/usr/bin/env python3
"""The MFP's timers as programs see them: a floppy whose AUTO program reads
a running timer's count and times its interrupt, for comparing an emulator
with a reference (Hatari, cycle exact) or a real STE.

  mfpprobe.py make out.st        a 720 KB floppy, AUTO\\MFPPROBE.PRG
  mfpprobe.py show dump.bin [ref.bin]
                                 the reads and the interrupts' times (RAM
                                 from $60000: a whole-RAM dump, 1 KB from
                                 there, or the floppy), beside a reference's

Reads: with interrupts masked, Timer A stopped and its data 200, a write
of the control register starts it in delay mode (prescaler 4 or 10), then
k nops (k = 0-15) and 24 reads of its data register, 12 cycles apart
(`move.b (a1),(a3)+`): each row the count as it goes down, the start swept
4 cycles at a time against the reads. Interrupts: Timer A with data n
(prescaler 4, 10 or 50) started, the 68000 let take level 6 and counting
`addq.w #1,d7` (4 cycles each) until the handler records d7: the
interrupt's time from the start, to 4 cycles. When done the probe writes
$600DF00D at $780FC, then the records to A:\\MFPRES.BIN, and loops (save
1 KB from $60000).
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
READS, SHIFTS = 24, 16
PRESCALERS = [(1, 4), (2, 10)]              # (control value, divider) for the reads
INTS = [(1, 4, 1), (1, 4, 2), (1, 4, 5), (1, 4, 10), (1, 4, 50), (2, 10, 1), (2, 10, 5),
        (2, 10, 20), (4, 50, 1), (4, 50, 3)]  # (control, divider, data)
INT_AT = BUF + len(PRESCALERS) * SHIFTS * READS
NOP = 0x4E71
TACR, TADR, IERA, IPRA, ISRA, IMRA = 0xFA19, 0xFA1F, 0xFA07, 0xFA0B, 0xFA0F, 0xFA13


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    for i, reg in enumerate((IERA, 0xFA09, IMRA, 0xFA15, TACR, TADR)):
        w(0x13F8, reg); a.l(RES + 0xE0 + i)     # kept
    w(0x23F8, 0x0134); a.l(RES + 0xF0)      # Timer A's vector kept
    w(0x4238, IERA, 0x4238, 0xFA09)         # clr.b IERA, IERB
    w(0x43F8, TADR)                         # lea $fa1f.w,a1
    w(0x47F9); a.l(BUF)                     # lea BUF,a3
    for ctl, _ in PRESCALERS:
        for k in range(SHIFTS):
            w(0x4238, TACR)                 # clr.b TACR: stopped
            w(0x11FC, 200, TADR)            # move.b #200,TADR
            w(0x11FC, ctl, TACR)            # move.b #ctl,TACR: started (the write 8 cycles in)
            w(*[NOP] * k)
            w(*[0x16D1] * READS)            # move.b (a1),(a3)+
    a.pea_pc('handler'); w(0x21DF, 0x0134)  # move.l (sp)+,$134.w
    w(0x47F9); a.l(INT_AT)                  # lea INT_AT,a3
    for ctl, div, n in INTS:
        w(0x4238, TACR)                     # clr.b TACR
        w(0x11FC, n, TADR)                  # move.b #n,TADR
        w(0x11FC, 0x00DF, IPRA)             # nothing pending
        w(0x11FC, 0x0020, IERA)             # Timer A enabled
        w(0x11FC, 0x0020, IMRA)
        w(0x7E00)                           # moveq #0,d7
        w(0x11FC, ctl, TACR)                # started
        w(0x46FC, 0x2500)                   # move.w #$2500,sr
        adds = (n * div * 33) // 40 + 60    # (MFP clocks x 3.26 / 4 cycles, and more)
        w(*[0x5247] * adds)                 # addq.w #1,d7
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
    a.label('handler')
    w(0x36C7)                               # move.w d7,(a3)+
    w(0x4238, TACR)                         # stopped
    w(0x11FC, 0x00DF, ISRA)                 # in service no more
    w(0x4E73)                               # rte
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\MFPRES.BIN\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'MFPPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::MFPRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    rows = [list(raw[r * READS:(r + 1) * READS]) for r in range(len(PRESCALERS) * SHIFTS)]
    o = INT_AT - BUF
    ints = [struct.unpack_from('>H', raw, o + 2 * i)[0] for i in range(len(INTS))]
    return rows, ints


def show(path, ref=None):
    rows, ints = results(path)
    theirs = results(ref) if ref else None
    same = 0
    for p, (_, div) in enumerate(PRESCALERS):
        print('prescaler %d: the count after the start (k nops, then a read every 12 cycles)' % div)
        for k in range(SHIFTS):
            r = rows[p * SHIFTS + k]
            line = '  k=%2d  %s' % (k, ' '.join('%3d' % v for v in r))
            if theirs:
                t = theirs[0][p * SHIFTS + k]
                if t == r:
                    same += 1
                else:
                    line += '\n   ref  %s' % ' '.join('%3d' % v for v in t)
            print(line)
    print("interrupts: the addq.w's before the handler (4 cycles each)")
    for i, (_, div, n) in enumerate(INTS):
        line = '  prescaler %2d, data %2d: %4d' % (div, n, ints[i])
        if theirs:
            line += '   ref %4d' % theirs[1][i]
            same += theirs[1][i] == ints[i]
        print(line)
    if theirs:
        print('%d of %d the same' % (same, len(rows) + len(ints)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
