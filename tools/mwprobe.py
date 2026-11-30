#!/usr/bin/env python3
"""The STE's Microwire interface ($FF8922 data, $FF8924 mask) during a
transfer, as programs see it: a floppy whose AUTO program writes the mask
($07FF) and an LMC1992 command ($04E8: master volume 0 dB), then reads the
mask 64 times 16 cycles apart (move.w $8924.w,(a0)+); then again reading
the data register; for comparing an emulator with a reference (Hatari).

  mwprobe.py make out.st         a 720 KB floppy, AUTO\\MWPROBE.PRG
  mwprobe.py show dump.bin [ref.bin]
                                 the words read (RAM from $60000: a whole-RAM
                                 dump, 256 bytes from there, or the floppy),
                                 beside a reference's

When done the probe writes $600DF00D at $780FC, then the words to
A:\\MWRES.BIN, and loops (cpuprobe.py's Hatari breakpoint fits it, saving
256 bytes from $60000).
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
N = 64
TESTS = [('mask', 0x8924, 0), ('data', 0x8922, 2 * N)]


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)                       # move.w #$2700,sr
    for name, reg, off in TESTS:
        w(0x41F9); a.l(BUF + off)           # lea buf,a0
        w(0x31FC, 0x07FF, 0x8924)           # move.w #$07ff,$8924.w
        w(0x31FC, 0x04E8, 0x8922)           # move.w #$04e8,$8922.w
        for _ in range(N):
            w(0x30F8, reg)                  # move.w reg.w,(a0)+
        w(0x323C, 0x0FFF)                   # move.w #4095,d1: a while, the transfer done
        a.label('wait' + name)
        a.branch(0x51C9, 'wait' + name)     # dbra d1
    w(0x46FC, 0x2300)                       # move.w #$2300,sr
    w(0x23FC); a.l(MARK); a.l(DONE)
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)                               # move.w d0,d7
    w(0x4879); a.l(BUF)
    w(0x2F3C); a.l(4 * N)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\MWRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'MWPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::MWRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + 4 * N:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + 4 * N]
    return {name: struct.unpack_from('>%dH' % N, raw, off) for name, _, off in TESTS}


def show(path, ref=None):
    mine = results(path)
    theirs = results(ref) if ref else None
    for name, _, _ in TESTS:
        print('%-5s %s' % (name, ' '.join('%04x' % v for v in mine[name][:24])))
        if theirs:
            same = mine[name] == theirs[name]
            print('%-5s %s%s' % ('ref', ' '.join('%04x' % v for v in theirs[name][:24]),
                                 '' if same else '   (differ)'))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
