#!/usr/bin/env python3
"""When the VBL and HBL interrupts' handlers start, the 68000 stopped: a
floppy whose AUTO program waits in `stop` with its own handlers in place,
for comparing an emulator's breakpoint log with a reference's (Hatari's
`lock default` at `b pc = <handler>`: the line and cycle each time).

  vblprobe.py make out.st        a 720 KB floppy, AUTO\\VBLPROBE.PRG
                                 (prints nothing: break on the handlers)

The program (supervisor, 50 Hz, two frames on) installs a VBL handler at
$7F000 and an HBL handler at $7F100 (each a `nop`, then `rte`), then for
ever: `stop #$2300` (VBL only) 4 times, `stop #$2100` (HBL too) for a
frame's worth of interrupts. Break on $7F000 and $7F100.
"""
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fdcprobe import Asm, mtool  # noqa: E402

VBL, HBL = 0x7F000, 0x7F100


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x46FC, 0x2300)
    w(0x2038, 0x0466, 0x5480)               # two frames on
    a.label('frames')
    w(0xB0B8, 0x0466)
    a.branch(0x6E00, 'frames')
    w(0x46FC, 0x2700)
    for at in (VBL, HBL):
        w(0x23FC, 0x4E71, 0x4E73); a.l(at)  # move.l #nop/rte,at
    w(0x21FC); a.l(VBL); w(0x0070)          # move.l #VBL,$70.w
    w(0x21FC); a.l(HBL); w(0x0068)          # move.l #HBL,$68.w
    a.label('loop')
    for _ in range(4):
        w(0x4E72, 0x2300)                   # stop #$2300
    w(0x3E3C, 313)                          # move.w #313,d7
    a.label('hbls')
    w(0x4E72, 0x2100)                       # stop #$2100
    a.branch(0x51CF, 'hbls')                # dbra d7
    a.branch(0x6000, 'loop')
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'VBLPROBE.PRG')
        open(prg, 'wb').write(program())
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    else:
        sys.exit(__doc__)
