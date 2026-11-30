#!/usr/bin/env python3
"""Borders opened as demos open them: a floppy whose AUTO program switches
the GLUE's frequency or the Shifter's resolution for 8 cycles at a sweep
of positions in a line, and records where each line's fetch ended (the
video counter's middle and low bytes after display enable), for comparing
an emulator with a reference (Hatari, cycle exact) or a real STE.

  ovprobe.py make out.st         a 720 KB floppy, AUTO\\OVPROBE.PRG
  ovprobe.py show dump.bin [ref.bin]
                                 each test's bytes a line by the switch's
                                 cycle (RAM from $60000: a whole-RAM dump,
                                 4 KB from there, or the floppy), beside a
                                 reference's

Each test syncs to the first line's display enable as tools/vcprobe.py
does (so the next instruction starts at cycle 140 of the line: display
enable starts at 56 at 50 Hz), then runs blocks of exactly 512 cycles,
one a line: 2 lines without a switch, then 16 with it at the sweep's next
position (4 cycles apart; a write counts from its access's cycle). A block
reads the counter's middle and low bytes after display enable: the line's
end. Tests (50 Hz, low resolution), 8, 12 or 16 cycles of:
  right8, right16     60 Hz at cycles 340-400 (display enable ends at 376)
  left8, left12, left16
                      high resolution at cycles 484-544, i.e. -28 to 32
                      of the next line (that line's fetch)
  start60, start60x16 60 Hz at cycles 16-76 of the next line
  hires8              high resolution at cycles 144-204
  full                both borders as demos open them, the right one swept
When done the probe writes $600DF00D at $780FC, then the records to
A:\\OVRES.BIN, and loops (the Hatari breakpoint of tools/vcprobe.py fits
it, saving 4 KB from $60000).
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
SIZE = 0x1000                # (16 tests at most, 256 bytes each)
START = 140                 # the first block's cycle in its line
LEAD, SWEEP = 2, 16
FREQ60, FREQ50, HIRES, LORES = 0x1084, 0x1085, 0x1886, 0x1887   # move.b d4/d5,(a0); d6/d7,(a4)


def pair(on, off, length):
    return lambda x: [(x, on), (x + length, off)]


# (name, the sweep's first cycle (from the block's line start; 512 and up:
# the next line's), the writes for a cycle, the reads' offset in the block,
# whether the writes act on the next block's line)
TESTS = [
    ('right8', 340, pair(FREQ60, FREQ50, 8), 340, False),
    ('right16', 340, pair(FREQ60, FREQ50, 16), 340, False),
    ('left8', 484, pair(HIRES, LORES, 8), 316, True),
    ('left12', 484, pair(HIRES, LORES, 12), 316, True),
    ('left16', 484, pair(HIRES, LORES, 16), 316, True),
    ('start60', 512 + 16, pair(FREQ60, FREQ50, 8), 316, True),
    ('start60x16', 512 + 16, pair(FREQ60, FREQ50, 16), 316, True),
    ('hires8', 144, pair(HIRES, LORES, 8), 340, False),
    # both borders the way demos open them, the right one swept: left
    # (high resolution at -4 to 4) on the next line too
    ('full', 340, lambda x: [(x, FREQ60), (x + 8, FREQ50), (508, HIRES), (516, LORES)], 340, False),
]
NOP = 0x4E71


def block(a, writes, reads):
    """512 cycles from cycle START: the writes (8 cycles each, at cycles from
    the block's line start), the reads (12 cycles each) at the offset
    `reads` from the block's start"""
    t = 0
    events = [(reads, 'reads')] + [(c - START, op) for c, op in writes]
    for at, what in sorted(events, key=lambda e: e[0]):
        assert at >= t and at % 4 == 0, (at, t)
        a.w(*[NOP] * ((at - t) // 4))
        t = at
        if what == 'reads':
            a.w(0x16D2, 0x16D1)             # move.b (a2),(a3)+ / move.b (a1),(a3)+
            t += 24
        else:
            a.w(what)
            t += 8
    assert t <= 512, t
    a.w(*[NOP] * ((512 - t) // 4))


def program():
    a = Asm()
    w = a.w
    a.branch(0x6000, 'main')                # bra.w main: the sync first, called through a6
    a.label('sync')                         # (tools/vcprobe.py's)
    a.label('base'); w(0xB412)
    a.branch(0x6600, 'base')
    w(0x4A11)
    a.branch(0x6600, 'base')
    a.label('first'); w(0x1011)
    a.branch(0x6700, 'first')
    w(0x7210, 0x9200, 0xE369, 0x4E75)
    a.label('main')
    w(0x4DFA); a.fixups.append((len(a.words), 'sync')); w(0)   # lea sync(pc),a6 (bsr.w: too far)
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)                       # move.w #$2700,sr
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x13F8, 0xFA07); a.l(RES + 0xE8)      # IERA, IERB kept, cleared
    w(0x13F8, 0xFA09); a.l(RES + 0xE9)
    w(0x4238, 0xFA07, 0x4238, 0xFA09)
    w(0x43F8, 0x8209, 0x45F8, 0x8207)       # lea $8209.w,a1 / lea $8207.w,a2
    w(0x41F8, 0x820A, 0x49F8, 0x8260)       # lea $820a.w,a0 / lea $8260.w,a4
    w(0x7800, 0x7A02, 0x7C02, 0x7E00)       # moveq #0,d4 / #2,d5 / #2,d6 / #0,d7
    w(0x1438, 0x8203)                       # move.b $8203.w,d2: the base's middle byte
    for k, (name, first, writes, reads, _) in enumerate(TESTS):
        w(0x47F9); a.l(BUF + k * 0x100)     # lea buf,a3
        w(0x4E96)                           # jsr (a6): sync
        for i in range(LEAD + SWEEP):
            block(a, [] if i < LEAD else writes(first + 4 * (i - LEAD)), reads)
        w(0x1887, 0x1085)                   # low resolution, 50 Hz again
    w(0x11F9); a.l(RES + 0xE8); w(0xFA07)
    w(0x11F9); a.l(RES + 0xE9); w(0xFA09)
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
    w(*struct.unpack('>8H', b'A:\\OVRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'OVPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::OVRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    out = {}
    for k, (name, first, _, _, next_line) in enumerate(TESTS):
        ends = [raw[k * 0x100 + 2 * i] << 8 | raw[k * 0x100 + 2 * i + 1] for i in range(LEAD + SWEEP)]
        lens = [(ends[i] - ends[i - 1]) & 0xFFFF for i in range(1, len(ends))]
        # a sweep position's line: its own block's (right, hires) or the next one's
        skip = LEAD if next_line else LEAD - 1
        out[name] = (first, lens[0], (lens[skip:] + [0])[:SWEEP])
    return out


def show(path, ref=None):
    mine = results(path)
    theirs = results(ref) if ref else None
    for name, _, _, _, _ in TESTS:
        first, lead, lens = mine[name]
        print('%-8s (a line without a switch: %d bytes)' % (name, lead))
        cycles = [first + 4 * i for i in range(SWEEP)]
        print('  cycle ' + ' '.join('%4d' % (c if c < 512 else c - 512) for c in cycles))
        print('  this  ' + ' '.join('%4d' % v for v in lens))
        if theirs:
            t = theirs[name][2]
            print('  ref   ' + ' '.join('%4d' % v for v in t) + ('' if t == lens else '   (differ)'))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
