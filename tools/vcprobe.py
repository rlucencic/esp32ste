#!/usr/bin/env python3
"""The video address counter ($FF8205/07/09) as programs read it: a floppy
whose AUTO program records the counter's low byte every 12 cycles, for
comparing an emulator with a reference (Hatari, cycle exact) or a real STE.

  vcprobe.py make out.st         a 720 KB floppy, AUTO\\VCPROBE.PRG
  vcprobe.py show dump.bin [ref.bin]
                                 each test's records (RAM from $60000: a
                                 whole-RAM dump, 12 KB from there, or the
                                 floppy), beside a reference's

With interrupts masked, each test waits for the counter to stand at the
screen's base (the top border), then for its first change (the first line's
display enable) and syncs to it the way demos do (`lsl.w` by 16 less the
low byte read), then runs `move.b (a1),(a0)+` 2700 times: 12 cycles apart,
63 lines. Tests: 50 Hz; HBL (a STOP woken by the next HBL, then 64 records, 8
times); 60 Hz; STE fine scroll 4; line offset 4 words. When done the probe
writes $600DF00D at $780FC, then the records to A:\\VCRES.BIN, and loops
(cpuprobe.py's and fdcprobe.py's Hatari breakpoint fits it).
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
SIZE = 0x3000
N = 2700
HBL_RUNS, HBL_N = 8, 64
TESTS = [   # (name, offset in BUF, records)
    ('50 Hz', 0x0000, N),
    ('HBL', 0x0B00, HBL_RUNS * HBL_N),
    ('60 Hz', 0x0D00, N),
    ('fine scroll 4', 0x1800, N),
    ('line offset 4', 0x2300, N),
]
# KIND=w50 (make and show alike): a 60 Hz frame, synced to its first line
# as above, then 50 Hz written in that line (at once, or after 32 or 64
# cycles of NOPs): the counter through the rest of the frame (Turrican II's
# crack intro syncs after such a write)
W50 = [('60 Hz', 0x0000, N), ('60 Hz, 50 Hz at once', 0x0B00, N),
       ('60 Hz, 50 Hz after 32', 0x1600, N), ('60 Hz, 50 Hz after 64', 0x2100, N)]
# KIND=w50c: the same, 50 Hz written at the next line's cycle c (its
# access), 300 records from there
W50C = [0, 16, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 100, 200, 300, 356, 364, 368, 372, 380]
if os.environ.get('KIND') == 'w50':
    TESTS = W50
elif os.environ.get('KIND') == 'w50c':
    TESTS = [('50 Hz at %d' % c, k * 0x200, 300) for k, c in enumerate(W50C)]


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)                       # move.w #$2700,sr
    w(0x11FC, 0x0002, 0x820A)               # move.b #2,$820a.w: 50 Hz (a US TOS boots at 60)
    w(0x13F8, 0xFA07); a.l(RES + 0xE8)      # move.b $fa07.w,RES+$e8 (IERA)
    w(0x13F8, 0xFA09); a.l(RES + 0xE9)      # move.b $fa09.w,RES+$e9 (IERB)
    w(0x4238, 0xFA07, 0x4238, 0xFA09)       # clr.b IERA, IERB
    w(0x23F8, 0x0068); a.l(RES + 0xF0)      # TOS's HBL and VBL vectors kept
    w(0x23F8, 0x0070); a.l(RES + 0xF4)
    a.pea_pc('hbl'); w(0x21DF, 0x0068)      # move.l (sp)+,$68.w
    a.pea_pc('rte'); w(0x21DF, 0x0070)      # VBL: rte
    w(0x43F8, 0x8209)                       # lea $8209.w,a1 (low byte)
    w(0x45F8, 0x8207)                       # lea $8207.w,a2 (middle byte)
    w(0x1438, 0x8203)                       # move.b $8203.w,d2: the base's middle byte

    def record(name, n):
        w(0x41F9); a.l(BUF + dict((t[0], t[1]) for t in TESTS)[name])     # lea buf,a0
        a.bsr('sync')
        for _ in range(n):
            w(0x10D1)                       # move.b (a1),(a0)+

    if os.environ.get('KIND') == 'w50':
        for name, off, n in W50:
            w(0x11FC, 0x0000, 0x820A)       # 60 Hz
            w(0x41F9); a.l(BUF + off)
            a.bsr('sync')
            if name != '60 Hz':
                nops = 0 if name.endswith('once') else int(name.split()[-1]) // 4
                w(*[0x4E71] * nops)
                w(0x11FC, 0x0002, 0x820A)   # 50 Hz
            for _ in range(n):
                w(0x10D1)
            w(0x11FC, 0x0002, 0x820A)       # 50 Hz
        return finish(a)
    if os.environ.get('KIND') == 'w50c':
        for k, c in enumerate(W50C):
            w(0x11FC, 0x0000, 0x820A)       # 60 Hz
            w(0x41F9); a.l(BUF + k * 0x200)
            a.bsr('sync')                   # (leaves at line 34's cycle 136: 60 Hz)
            # move.b #2,$820a.w (16 cycles) writes at its start + 12:
            # start at the next line's (508 cycles) c - 12
            n = 508 - 136 + c - 12
            k16 = (n - 12) // 16            # move.w #k-1,d3 (8), k passes of nop / dbra (16, the last 20)
            w(0x363C, k16 - 1)
            a.label('wc%d' % k)
            w(0x4E71)
            a.branch(0x51CB, 'wc%d' % k)
            rest = n - 12 - 16 * k16
            assert rest % 4 == 0 and rest >= 0
            w(*[0x4E71] * (rest // 4))
            w(0x11FC, 0x0002, 0x820A)       # 50 Hz
            for _ in range(300):
                w(0x10D1)
        return finish(a)
    record('50 Hz', N)
    # HBL: wake from STOP on HBL (its handler returns with interrupts masked), 64 records, 8 times
    w(0x41F9); a.l(BUF + TESTS[1][1])
    w(0x3E3C, HBL_RUNS - 1)                 # move.w #7,d7
    a.label('hblrun')
    for k in (1, 2):                        # the first takes the HBL pending meanwhile, the second
        a.label('retry%d' % k)              # wakes on the next line's
        w(0x4E72, 0x2100)                   # stop #$2100
        w(0x40C6, 0x0246, 0x0700, 0x0C46, 0x0700)   # move.w sr,d6 / andi.w #$700 / cmpi.w #$700
        a.branch(0x6600, 'retry%d' % k)     # (a VBL: again)
    for _ in range(HBL_N):
        w(0x10D1)
    a.branch(0x51CF, 'hblrun')              # dbra d7
    w(0x11FC, 0x0000, 0x820A)               # move.b #0,$820a.w: 60 Hz
    record('60 Hz', N)
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x11FC, 0x0004, 0x8265)               # fine scroll 4
    record('fine scroll 4', N)
    w(0x4238, 0x8265)                       # clr.b $8265.w
    w(0x11FC, 0x0004, 0x820F)               # line offset 4 words
    record('line offset 4', N)
    w(0x4238, 0x820F)
    return finish(a)


def finish(a):
    w = a.w
    w(0x21F9); a.l(RES + 0xF0); w(0x0068)   # vectors back
    w(0x21F9); a.l(RES + 0xF4); w(0x0070)
    w(0x11F9); a.l(RES + 0xE8); w(0xFA07)   # IERA, IERB back
    w(0x11F9); a.l(RES + 0xE9); w(0xFA09)
    w(0x46FC, 0x2300)                       # move.w #$2300,sr
    w(0x23FC); a.l(MARK); a.l(DONE)
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)                               # move.w d0,d7
    w(0x4879); a.l(BUF)
    w(0x2F3C); a.l(SIZE)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    # The counter at the base (the top border), then its first change:
    # d0 (2, 4, ...) says how late the loop saw it; lsl.w by 16 - d0 takes
    # 2 cycles less a byte, so every test leaves here at the same point
    a.label('sync')
    a.label('base'); w(0xB412)              # cmp.b (a2),d2
    a.branch(0x6600, 'base')
    w(0x4A11)                               # tst.b (a1)
    a.branch(0x6600, 'base')
    a.label('first'); w(0x1011)             # move.b (a1),d0
    a.branch(0x6700, 'first')
    w(0x7210, 0x9200, 0xE369, 0x4E75)       # moveq #16,d1 / sub.b d0,d1 / lsl.w d1,d1 / rts
    a.label('hbl'); w(0x3EBC, 0x2700)       # move.w #$2700,(sp): back with interrupts masked
    a.label('rte'); w(0x4E73)
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\VCRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'VCPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::VCRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    return {name: raw[off:off + n] for name, off, n in TESTS}


def runs(rec):
    """The records as runs: (first value, its step, how many)"""
    out, i = [], 0
    while i < len(rec):
        j = i + 1
        step = (rec[j] - rec[i]) & 0xFF if j < len(rec) else 0
        while j + 1 < len(rec) and (rec[j + 1] - rec[j]) & 0xFF == step:
            j += 1
        out.append((rec[i], step, j - i + 1))
        i = j + 1
    return out


def show(path, ref=None):
    mine = results(path)
    theirs = results(ref) if ref else None
    for name, _, n in TESTS:
        r = mine[name]
        if theirs:
            t = theirs[name]
            diff = [i for i in range(n) if r[i] != t[i]]
            print('%-14s %s' % (name, 'the same' if not diff else
                                '%d of %d differ, the first at record %d' % (len(diff), n, diff[0])))
            if diff:
                i = max(0, diff[0] - 8)
                print('   this:', ' '.join('%02x' % v for v in r[i:i + 24]))
                print('   ref: ', ' '.join('%02x' % v for v in t[i:i + 24]))
        else:
            if name == 'HBL':
                for k in range(HBL_RUNS):
                    print('%-14s %s' % (name if k == 0 else '', ' '.join(
                        '%02x' % v for v in r[k * HBL_N:k * HBL_N + 32])))
            else:
                print('%-14s %s' % (name, ' '.join('%02x+%d x%d' % x for x in runs(r)[:12])))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
