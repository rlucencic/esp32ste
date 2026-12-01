#!/usr/bin/env python3
"""Each line's length and each frame's lines when the frequency changes
and stays changed: a floppy whose AUTO program switches the GLUE at a line
and cycle and then runs a loop of 128-cycle passes at $7F002, for
comparing an emulator's log of that PC (line and cycle each pass) with a
reference's (Hatari's `lock default` at `b pc = $7f002 :trace :lock`).

  lenprobe.py make out.st <kind>     a 720 KB floppy, AUTO\\LENPROBE.PRG
  lenprobe.py show <kind> log [ref]  each test's lines of another length
                                     and its frame's last line, beside a
                                     reference's (a log: Hatari's output or
                                     the host's ST_PCLOG=7f002 lines)

Kinds: len50: 50 Hz frames, 60 Hz from line 100's cycle c (0-504, every 8)
on, 24 passes (lines 100-105); fine50, fine60: the same from cycles 24-72,
every 4; len60: 60 Hz frames (lines of 508 cycles),
50 Hz from line 100's cycle c on, the same; frame50: 50 Hz frames, 60 Hz
from a line around 263 on, passes into the next frame; frame60: 60 Hz
frames, 50 Hz from a line around 263 (or 100) on, the same; pulse50: 50 Hz
frames, 60 Hz for a few cycles across the frame's end (from line 312's or
311's cycle c to the next line's cycle d), passes to the next frame's line
280: whether that frame has 313 lines or 263 (Turrican II's crack intro
opens its right border so on every line, the last too). Each test
syncs to the display as tools/vcprobe.py does (line 63 cycle 140 at 50 Hz,
line 34 cycle 136 at 60 Hz), waits to the switch, makes it, runs the
passes, and switches back. A line's length comes from the passes either
side of its end: P - c' + c. When done the probe writes $600DF00D at $780FC
and loops. hpulse50, hblwin50, hblwin50m, hblwin50t, hblwin50s: see their
lists below (the hblwin kinds show each test's first pass).
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fdcprobe import Asm, mtool  # noqa: E402

RES = 0x78000
DONE = RES + 0xFC
MARK = 0x600DF00D
LOOP = 0x7F000                              # move.w d6,d7 / pass: 29 nops / dbra d7,pass / rts
PASS = 128
NOP = 0x4E71


def timing(kind):
    """(lines a frame, cycles a line, the sync's end cycle, its line)"""
    return (263, 508, 136, 34) if kind.endswith('60') else (313, 512, 140, 63)


PULSES = [(312, c, d) for c in (400, 464, 488, 496, 500, 504, 508) for d in (4, 12, 28)] + \
         [(312, 496, 512 + 24), (312, 504, 512 + 56), (311, 504, 4), (311, 504, 12), (312, 0, 4)]
# hblwin50: at mask 3 (TOS's VBL taken at the frame's top, HBL masked),
# `stop #$2100` at line 100's cycle c: woken by that line's HBL, still
# pending, or the next line's (an HBL handler that returns at mask 3); the
# passes after it say when; hblwin50m: `move #$2700,sr` first (16 cycles
# before the STOP), as Sleepwalker's Timer B handler does; hblwin50t: the
# STOP in a Timer B handler (event count 1, line 63's end, its handler
# `jmp (a5)`) after k NOPs
HBLT = list(range(0, 13))
# hblwin50s: two STOPs, the first at line 100's cycle c (woken by its HBL),
# the second after the handler: woken by line 101's HBL, or by 102's when
# the first one's acknowledge came after 101's began (Sleepwalker's two
# STOPs at a line's end)
HBLS = list(range(440, 512, 4))
HBLWIN = [0, 64, 128, 200, 300, 400, 440, 460, 468, 476, 480, 484, 488, 492, 496, 500, 504, 508]
# hpulse50: high resolution ($FF8260 = 2) from a line's cycle c to c + 12
# (the writes' accesses), in line 0 and as a control line 100
HPULSES = [(0, c) for c in (40, 48, 52, 56, 60, 64, 68, 72, 100)] + [(100, c) for c in (40, 56, 64)]
if os.environ.get('PULSES') == 'fine':
    # the 60 Hz ends at line 0's cycle d; or lies within line 0 (from c - 512)
    PULSES = [(312, 504, d) for d in (32, 40, 48, 52, 56, 60, 64, 68, 72, 76, 80, 96, 128, 256, 504)] + \
             [(0, c, c + 8) for c in (32, 48, 56, 60, 64, 68, 72, 80, 96)]


def tests(kind):
    """(name, the switch's (line, cycle), passes)"""
    if kind in ('len50', 'len60'):
        return [('100:%d' % c, (100, c), 24) for c in range(0, 512 if kind == 'len50' else 508, 8)]
    if kind in ('fine50', 'fine60'):
        return [('100:%d' % c, (100, c), 24) for c in range(24, 76, 4)]
    if kind == 'hpulse50':
        return [('hi %d:%d' % (l, c), (l, c - 12), 24) for l, c in HPULSES]
    if kind in ('hblwin50', 'hblwin50m'):
        return [('stop 100:%d' % c, (100, c), 12) for c in HBLWIN]
    if kind == 'hblwin50t':
        return [('tb+%d' % (4 * k), (63, 140), 12) for k in HBLT]
    if kind == 'hblwin50s':
        return [('stops 100:%d' % c, (100, c), 12) for c in HBLS]
    if kind == 'pulse50':
        # (the back write's cycle: d after the next line's start; passes to
        # the next frame's line 280 at most)
        return [('%d:%d+%d' % (l, c, d), (l, c), ((313 - l) % 313 + 280) * 4) for l, c, d in PULSES]
    lines = timing(kind)[0]
    out = []
    for line in ((258, 261, 262, 263) if kind == 'frame50' else (100, 230, 261, 262)):
        for c in (0, 200, 400, 496):
            # into the next frame's line 20
            n = ((313 if kind == 'frame50' else 313) - line + 20) * 4
            out.append(('%d:%d' % (line, c), (line, c), n))
    return out


def wait(a, n, label):
    """n cycles: up to 15 NOPs, else move.w #k-1,d3 (8) and k passes of
    nop / dbra d3 (16, the last 20), then up to 3 NOPs"""
    if n < 64:
        a.w(*[NOP] * (n // 4))
        return
    k = (n - 12) // 16
    a.w(0x363C, k - 1)                      # move.w #k-1,d3
    a.label(label)
    a.w(NOP)
    a.branch(0x51CB, label)                 # dbra d3
    a.w(*[NOP] * ((n - 12 - 16 * k) // 4))


def program(kind):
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
    a.label('loop')                         # copied to LOOP
    w(0x3E06)                               # move.w d6,d7
    w(*[NOP] * 29)
    w(0x51CF, (-(29 * 2) - 2) & 0xFFFF)     # dbra d7,pass
    w(0x4E75)
    a.label('loop_end')
    a.label('main')
    w(0x4DFA); a.fixups.append((len(a.words), 'sync')); w(0)   # lea sync(pc),a6
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    w(0x41FA); a.fixups.append((len(a.words), 'loop')); w(0)   # lea loop(pc),a0
    w(0x43F9); a.l(LOOP)                    # lea LOOP,a1
    w(0x303C, 31 + 1)                       # move.w #words-1,d0 (33 words)
    a.label('copy'); w(0x32D8)              # move.w (a0)+,(a1)+
    a.branch(0x51C8, 'copy')                # dbra d0,copy
    v60 = kind.endswith('60')
    w(0x11FC, 0x0000 if v60 else 0x0002, 0x820A)   # 60 Hz or 50 Hz
    w(0x46FC, 0x2300)                       # two frames on (VBLs)
    w(0x2038, 0x0466, 0x5480)
    a.label('frames')
    w(0xB0B8, 0x0466)
    a.branch(0x6E00, 'frames')
    w(0x46FC, 0x2700)
    w(0x13F8, 0xFA07); a.l(RES + 0xE8)
    w(0x13F8, 0xFA09); a.l(RES + 0xE9)
    w(0x4238, 0xFA07, 0x4238, 0xFA09)
    if kind.startswith('hblwin'):           # HBL: move.w #$2300,(sp) / rte; TOS's kept at RES+$F0
        w(0x23F8, 0x0068); a.l(RES + 0xF0)
        a.pea_pc('hblh'); w(0x21DF, 0x0068)
        w(0x46FC, 0x2300)
    if kind == 'hblwin50t':                 # Timer B: jmp (a5); TOS's kept at RES+$F4
        w(0x23F8, 0x0120); a.l(RES + 0xF4)
        a.pea_pc('tbh'); w(0x21DF, 0x0120)
    w(0x43F8, 0x8209, 0x45F8, 0x8207)       # lea $8209.w,a1 / lea $8207.w,a2
    w(0x41F8, 0x820A)                       # lea $820a.w,a0
    w(0x7800, 0x7A02)                       # moveq #0,d4 / moveq #2,d5
    w(0x1438, 0x8203)                       # move.b $8203.w,d2
    lines, length, start, sync_line = timing(kind)
    for k, (name, (line, cycle), n) in enumerate(tests(kind)):
        w(0x4E96)                           # jsr (a6): sync
        if kind == 'hblwin50t':
            w(0x4BFA); a.fixups.append((len(a.words), 't%d' % k)); w(0)   # lea tk(pc),a5
            w(0x4238, 0xFA1B)               # clr.b $fa1b.w
            w(0x11FC, 0x0001, 0xFA21)       # move.b #1,$fa21.w
            w(0x08F8, 0x0000, 0xFA07)       # bset #0,$fa07.w (IERA)
            w(0x08F8, 0x0000, 0xFA13)       # bset #0,$fa13.w (IMRA)
            w(0x11FC, 0x0008, 0xFA1B)       # move.b #8,$fa1b.w: event count, line 63's end
            w(0x4E72, 0x2300)               # stop #$2300: Timer B's handler jumps to tk
            a.label('t%d' % k)
            w(*[NOP] * HBLT[k])
            w(0x4E72, 0x2100)               # stop #$2100
            w(0x3C3C, n - 1)
            w(0x4EB9); a.l(LOOP)
            w(0x4238, 0xFA1B)               # clr.b $fa1b.w
            w(0x08B8, 0x0000, 0xFA07)       # bclr #0,$fa07.w
            w(0x11FC, 0x00FE, 0xFA0F)       # move.b #$fe,$fa0f.w (ISRA)
            w(0x5C8F)                       # addq.l #6,sp (the interrupt's frame)
            continue
        when = ((line - sync_line) % lines) * length + cycle - start   # (line 0: the next frame's)
        assert when % 4 == 0
        if kind == 'hblwin50m':             # move #$2700,sr (16), then the STOP at c
            wait(a, when - 16, 'w%d' % k)
            w(0x46FC, 0x2700)
        else:
            wait(a, when, 'w%d' % k)
        if kind.startswith('hblwin'):       # stop #$2100 (woken by HBL: back at mask 3)
            w(0x4E72, 0x2100)
            if kind == 'hblwin50s':
                w(0x4E72, 0x2100)
            w(0x3C3C, n - 1)
            w(0x4EB9); a.l(LOOP)
            continue
        if kind == 'hpulse50':              # move.b #2,$8260.w / move.b #0,$8260.w
            w(0x11FC, 0x0002, 0x8260)       # (16 cycles, the write at 12)
            w(0x11FC, 0x0000, 0x8260)
            w(0x3C3C, n - 1)
            w(0x4EB9); a.l(LOOP)
            continue
        w(0x1085 if v60 else 0x1084)        # the switch
        if kind == 'pulse50':               # (8 cycles: its write the last 4)
            l, c, d = PULSES[k]
            wait(a, d - c - 8 if l == 0 else 512 - c + d - 8, 'p%d' % k)
            w(0x1085)                       # back to 50 Hz
        w(0x3C3C, n - 1)                    # move.w #n-1,d6
        w(0x4EB9); a.l(LOOP)                # jsr LOOP
        w(0x1084 if v60 else 0x1085)        # back
    w(0x11F9); a.l(RES + 0xE8); w(0xFA07)
    w(0x11F9); a.l(RES + 0xE9); w(0xFA09)
    if kind.startswith('hblwin'):
        w(0x21F9); a.l(RES + 0xF0); w(0x0068)
    if kind == 'hblwin50t':
        w(0x21F9); a.l(RES + 0xF4); w(0x0120)
    w(0x46FC, 0x2300)
    w(0x23FC); a.l(MARK); a.l(DONE)
    a.label('done'); a.branch(0x6000, 'done')
    a.label('hblh'); w(0x3EBC, 0x2300, 0x4E73)   # move.w #$2300,(sp) / rte
    a.label('tbh'); w(0x4ED5)                     # jmp (a5)
    text = a.text()
    assert a.labels['loop_end'] - a.labels['loop'] == 33 * 2
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out, kind):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'LENPROBE.PRG')
        open(prg, 'wb').write(program(kind))
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def passes(path):
    """(line, cycle) of each pass, from Hatari's breakpoint log or the
    host's, and whether Hatari's"""
    text = open(path, errors='replace').read()
    hatari = [(int(l), int(c)) for l, c in
              re.findall(r'CPU=\$7f002, VBL=\d+, FrameCycles=\d+, HBL=(\d+), LineCycles=(\d+)', text)]
    if hatari:
        return hatari, True
    return [(int(l), int(c)) for l, c in re.findall(r'-- \$07f002 frame \d+ line (\d+) cycle (\d+)', text)], False


def normalised(test, hatari):
    """A test's passes as the host reports them: Hatari reports a
    breakpoint's cycle 4 later, so its records move back by 4 (one at a
    line's cycle 0 to the line before's end, 128 after the pass before; a
    test's first pass there left out)"""
    if not hatari:
        return test
    out = []
    for l, c in test:
        if c >= 4:
            out.append((l, c - 4))
        elif out:
            out.append((out[-1][0], out[-1][1] + PASS))
    return out


def results(path, kind):
    """each test: {line: length} for lines not the frame's own length, and
    the last line of the frame it began in (None: still going)"""
    p, hatari = passes(path)
    nominal = timing(kind)[1]
    out = []
    i = 0
    for name, _, n in tests(kind):
        mine = p[i:i + n]
        i += n
        if len(mine) < n:
            out.append((name, None, None))
            continue
        mine = normalised(mine, hatari)
        if kind.startswith('hblwin'):
            out.append((name, {}, mine[0] if mine else None))
            continue
        odd, last = {}, None
        for (l0, c0), (l1, c1) in zip(mine, mine[1:]):
            if l1 == l0:
                continue
            if l1 == l0 + 1:
                if PASS - c1 + c0 != nominal:
                    odd[l0] = PASS - c1 + c0
            elif l1 == 0 and kind == 'pulse50':
                last = l0 if last is None else (last, l0)
            elif l1 == 0 and last is None:
                last = l0
                if PASS - c1 + c0 != nominal:
                    odd[l0] = PASS - c1 + c0
        if kind == 'pulse50':
            odd = {}                        # (the frames' lines only)
            if not isinstance(last, tuple):
                last = (last, None)         # (the next frame still going at its line 280)
        out.append((name, odd, last))
    if i != len(p):
        print('(%d passes, %d expected)' % (len(p), i))
    return out


def show(kind, path, ref=None):
    mine = results(path, kind)
    theirs = results(ref, kind) if ref else None
    same = 0
    for k, (name, odd, last) in enumerate(mine):
        def fmt(o, l):
            if o is None:
                return 'missing'
            s = ' '.join('%d:%d' % (x, o[x]) for x in sorted(o)) or '-'
            if kind.startswith('hblwin'):
                return 'first pass at %d:%d' % l if l else 'none'
            if isinstance(l, tuple):
                return 'ends %s, next %s' % l
            return s + ('  last %d' % l if l is not None else '')
        line = '%-8s %-40s' % (name, fmt(odd, last))
        if theirs:
            t = theirs[k]
            line += ' ref ' + fmt(t[1], t[2])
            if (t[1], t[2]) == (odd, last):
                same += 1
            else:
                line += '  (differ)'
        print(line)
    if theirs:
        print('%d of %d the same' % (same, len(mine)))


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3], sys.argv[4] if len(sys.argv) > 4 else None)
    else:
        sys.exit(__doc__)
