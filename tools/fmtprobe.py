#!/usr/bin/env python3
"""Formatting a track on the disk in drive B: as TOS does it (XBIOS
Flopfmt: the WD1772's write track), for a Pasti image's side file, an .ST
or a real drive alike: a floppy whose AUTO program formats track 10 side 0
(9 sectors, interleave 1, $E5), writes sector 3 with a pattern, reads the
nine back and saves what it got.

  fmtprobe.py make out.st [read]   a 720 KB floppy, AUTO\\FMTPROBE.PRG;
                                   `read`: the read only (a later boot: is
                                   the formatted track still there?)
  fmtprobe.py check out.st|dump.bin [read]
                                   the results (A:\\FMTRES.BIN on the
                                   floppy, or a whole-RAM dump): each
                                   call's return, and the track as it
                                   should read

Run it with the floppy in A: as the boot drive and the disk to format in
B:. When done it writes $600DF00D at RES + 12, the results to
A:\\FMTRES.BIN, and loops.
"""
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fdcprobe import Asm, mtool  # noqa: E402

TRACK = 10
BUF = 0x60000           # Flopfmt's track buffer
WBUF = 0x64000          # the sector written
RBUF = 0x65000          # the nine read back
RES = 0x67000           # Flopfmt's, Flopwr's and Floprd's returns, the mark
MARK = 0x600DF00D
SECTOR = 512


def pattern():
    return bytes((i + 7) & 0xFF for i in range(SECTOR))


def program(read_only):
    a = Asm()
    w = a.w
    w(0x4BF9); a.l(RES)                     # lea RES,a5
    w(0x429D, 0x429D, 0x429D, 0x429D)       # clr.l (a5)+ x 4
    w(0x4BF9); a.l(RES)
    if not read_only:
        # Flopfmt(BUF, 0, B:, 9, TRACK, 0, 1, $87654321, $E5E5)
        w(0x3F3C, 0xE5E5, 0x2F3C); a.l(0x87654321)
        w(0x3F3C, 1, 0x3F3C, 0, 0x3F3C, TRACK, 0x3F3C, 9, 0x3F3C, 1, 0x42A7, 0x2F3C); a.l(BUF)
        w(0x3F3C, 10, 0x4E4E, 0x4FEF, 26, 0x2AC0)       # trap #14 / move.l d0,(a5)+
        # the pattern at WBUF, then Flopwr(WBUF, 0, B:, 3, TRACK, 0, 1)
        w(0x41F9); a.l(WBUF)
        w(0x303C, SECTOR - 1, 0x7207)       # move.w #511,d0 / moveq #7,d1
        a.label('fill'); w(0x10C1, 0x5201); a.branch(0x51C8, 'fill')
        w(0x3F3C, 1, 0x3F3C, 0, 0x3F3C, TRACK, 0x3F3C, 3, 0x3F3C, 1, 0x42A7, 0x2F3C); a.l(WBUF)
        w(0x3F3C, 9, 0x4E4E, 0x4FEF, 20, 0x2AC0)
    # RBUF cleared, then Floprd(RBUF, 0, B:, 1, TRACK, 0, 9)
    w(0x41F9); a.l(RBUF)
    w(0x303C, 9 * SECTOR - 1)
    a.label('clear'); w(0x4218); a.branch(0x51C8, 'clear')
    w(0x3F3C, 9, 0x3F3C, 0, 0x3F3C, TRACK, 0x3F3C, 1, 0x3F3C, 1, 0x42A7, 0x2F3C); a.l(RBUF)
    w(0x3F3C, 8, 0x4E4E, 0x4FEF, 20, 0x23C0); a.l(RES + 8)
    w(0x23FC); a.l(MARK); a.l(RES + 12)
    # A:\FMTRES.BIN: the returns, then the track
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)    # Fcreate
    w(0x3E00)                               # move.w d0,d7
    for at, n in ((RES, 16), (RBUF, 9 * SECTOR)):
        w(0x4879); a.l(at)                  # pea at
        w(0x2F3C); a.l(n)
        w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)               # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\FMTRES.BIN\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out, read_only):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'FMTPROBE.PRG')
        open(prg, 'wb').write(program(read_only))
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def results(path):
    raw = open(path, 'rb').read()
    if len(raw) == 737280:                  # the floppy: its FMTRES.BIN
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::FMTRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
        res, track = raw[:16], raw[16:16 + 9 * SECTOR]
    else:
        res, track = raw[RES:RES + 16], raw[RBUF:RBUF + 9 * SECTOR]
    return struct.unpack('>4i', res), track


def check(path, read_only):
    (fmt, wr, rd, mark), track = results(path)
    if mark != MARK:
        sys.exit('%s: the probe didn\'t finish' % path)
    bad = []
    if not read_only:
        print('Flopfmt %d, Flopwr %d' % (fmt, wr))
        bad += ['Flopfmt'] if fmt else []
        bad += ['Flopwr'] if wr else []
    print('Floprd %d' % rd)
    bad += ['Floprd'] if rd else []
    for s in range(1, 10):
        got = track[(s - 1) * SECTOR:s * SECTOR]
        want = pattern() if s == 3 else b'\xE5' * SECTOR
        ok = got == want
        print('sector %d: %s' % (s, 'as written' if ok else 'differs (%s...)' % got[:8].hex()))
        bad += [] if ok else ['sector %d' % s]
    print('all right' if not bad else 'wrong: ' + ', '.join(bad))
    return not bad


if __name__ == '__main__':
    read_only = len(sys.argv) >= 4 and sys.argv[3] == 'read'
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], read_only)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'check':
        sys.exit(0 if check(sys.argv[2], read_only) else 1)
    else:
        sys.exit(__doc__)
