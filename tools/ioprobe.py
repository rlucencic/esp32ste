#!/usr/bin/env python3
"""Which I/O addresses answer and which raise a bus error, as programs that
tell the machines apart probe them: a floppy whose AUTO program reads each
byte below with its own bus error handler, for comparing an emulator with
a reference (Hatari, an STE) or a real STE.

  ioprobe.py make out.st         a 720 KB floppy, AUTO\\IOPROBE.PRG (KIND=sweep:
                                 every byte of the registers' blocks, the
                                 rest in steps, 1300 addresses; `show` the
                                 same KIND)
  ioprobe.py show dump.bin [ref.bin]
                                 each address: bus error or the byte read
                                 (RAM from $60000: a whole-RAM dump, 4 KB
                                 from there, or the floppy), beside a
                                 reference's

The handler (vector 2) takes the group 0 frame off, sets a flag and
returns to the next read. When done the probe writes $600DF00D at $780FC,
then the records to A:\\IORES.BIN, and loops.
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
SIZE = 0x1000
QUICK = (
    list(range(0xFF8000, 0xFF8010)) +       # the MMU's block (Falcon: $ff8006 the monitor)
    [0xFF8010, 0xFF8100, 0xFF8200, 0xFF820B, 0xFF820C, 0xFF8240, 0xFF8260, 0xFF8262, 0xFF8264,
     0xFF8282,                              # TT shifter
     0xFF8400, 0xFF8604, 0xFF8606, 0xFF8800, 0xFF8802, 0xFF8900, 0xFF8901, 0xFF8920, 0xFF8960,
     0xFF8A00, 0xFF8C80, 0xFF8C81,          # blitter, SCC (TT, Mega STE)
     0xFF8E01, 0xFF8E21,                    # Mega STE
     0xFF9000, 0xFF9200, 0xFF9201, 0xFF9202, 0xFF9211, 0xFF9800,   # STE ports, Falcon palette
     0xFFFA01, 0xFFFA81,                    # MFP, TT's second
     0xFFFC00, 0xFFFC20, 0xFFFC21, 0xFFFD00, 0xFFFE00])


def sweep():
    """Every byte of the registers' blocks, the space between in steps"""
    out = []
    for lo, hi, step in ((0xFF8000, 0xFF8100, 1), (0xFF8100, 0xFF8200, 0x10), (0xFF8200, 0xFF8300, 1),
                         (0xFF8300, 0xFF8600, 0x40), (0xFF8600, 0xFF8610, 1), (0xFF8610, 0xFF8800, 0x10),
                         (0xFF8800, 0xFF8900, 2), (0xFF8900, 0xFF8A00, 1), (0xFF8A00, 0xFF8A40, 1),
                         (0xFF8A40, 0xFF8B00, 0x10), (0xFF8B00, 0xFF9000, 0x80), (0xFF9000, 0xFF9200, 0x10),
                         (0xFF9200, 0xFF9240, 1), (0xFF9240, 0xFF9300, 0x10), (0xFF9300, 0xFFA000, 0x100),
                         (0xFFA000, 0xFFFA00, 0x400), (0xFFFA00, 0xFFFA40, 1), (0xFFFA40, 0xFFFC00, 0x10),
                         (0xFFFC00, 0xFFFC40, 1), (0xFFFC40, 0x1000000, 0x40)):
        out += list(range(lo, hi, step))
    return out


ADDRESSES = sweep() if os.environ.get('KIND') == 'sweep' else QUICK


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    w(0x23F8, 0x0008); a.l(RES + 0xF0)      # the bus error vector kept
    a.pea_pc('handler'); w(0x21DF, 0x0008)  # move.l (sp)+,$8.w
    w(0x47F9); a.l(BUF)                     # lea BUF,a3
    for i, addr in enumerate(ADDRESSES):
        nxt = 'n%d' % i
        w(0x4DFA); a.fixups.append((len(a.words), nxt)); w(0)  # lea next(pc),a6
        w(0x7E00, 0x7000)                   # moveq #0,d7 / moveq #0,d0
        w(0x1039); a.l(addr)                # move.b addr,d0
        a.label(nxt)
        w(0x16C7, 0x16C0)                   # move.b d7,(a3)+ / move.b d0,(a3)+
    w(0x21F9); a.l(RES + 0xF0); w(0x0008)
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
    w(0x504F)                               # addq.w #8,sp: the group 0 frame's first 8 bytes
    w(0x7E01)                               # moveq #1,d7
    w(0x2F4E, 0x0002)                       # move.l a6,2(sp): on to the next read
    w(0x4E73)                               # rte
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\IORES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'IOPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::IORES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    return [(raw[2 * i], raw[2 * i + 1]) for i in range(len(ADDRESSES))]


def describe(r):
    return 'bus error' if r[0] else '$%02x' % r[1]


def show(path, ref=None):
    mine = results(path)
    theirs = results(ref) if ref else None
    same = 0
    for i, addr in enumerate(ADDRESSES):
        line = '$%06x  %-10s' % (addr, describe(mine[i]))
        if theirs:
            line += ' ref %-10s' % describe(theirs[i])
            if (mine[i][0], mine[i][0] or mine[i][1]) == (theirs[i][0], theirs[i][0] or theirs[i][1]):
                same += 1
            else:
                line += ' (differ)'
        print(line)
    if theirs:
        print('%d of %d the same' % (same, len(mine)))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
