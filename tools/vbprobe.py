#!/usr/bin/env python3
"""The top and bottom borders opened as demos open them: a floppy whose
AUTO program switches the GLUE to 60 Hz for a while at a line and cycle,
one position a frame, and records the video counter (middle and low bytes)
at cycle 300 of each line around the border, for comparing an emulator
with a reference (Hatari, cycle exact) or a real STE.

  vbprobe.py make out.st [coarse|fine|fine4|step|start34|v60|mid50|len|len2]
                                 a 720 KB floppy, AUTO\\VBPROBE.PRG
  vbprobe.py show dump.bin [ref.bin]
                                 each position's first and last line that
                                 fetched (RAM from $60000: a whole-RAM
                                 dump, 16 KB from there, or the floppy),
                                 beside a reference's

Each test syncs to frame N's first display line as tools/vcprobe.py does
(the next instruction at cycle 140 of line 63), then counts cycles: a loop
of 512-cycle iterations and NOPs to the events, in frame N (the bottom
border, lines 250-312) or frame N+1 (the top, lines 25-70). 50 Hz, low
resolution. A control first: the counter at frame N+1's line 100, cycle
300 (base + 37 x 160 + 122). The step kind: 60 Hz from cycle 456 of line
33 or 262 (the border opened) to cycle 16-44 of the next line, which
`show` gives the bytes of: a line begun at 60 Hz, back at 50 Hz by then.
start34: the same on line 34 (50 Hz at 16, 24, 32), its counter read at
cycles 76-104: when its fetch begins (all 25 reads Hatari's; a low byte
read 12 cycles after the middle byte's at 84, or 80, sees the base in both).
v60: in 60 Hz frames (the sync at line 34, cycle 136; lines of 508
cycles) 50 Hz for 8 cycles at line 33 or 233, or from 233 for good;
mid50: in 50 Hz frames 60 Hz for 8 cycles at line 62 or 233. All kinds
wait two frames after setting the frequency. When done the probe writes
$600DF00D at
$780FC, then the records to A:\\VBRES.BIN, and loops (save 16 KB from
$60000 at the breakpoint).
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
SIZE = 0x4000
LINES, LINE, START, SYNC_LINE = 313, 512, 140, 63
READ_AT = 300


def timing(kind):
    """(lines a frame, cycles a line, the sync's end cycle, its line):
    the 60 Hz kinds' frames 263 lines of 508 cycles, display enable from
    52 of line 34"""
    return (263, 508, 136, 34) if kind.startswith('v60') else (LINES, LINE, START, SYNC_LINE)
FREQ60, FREQ50 = 0x1084, 0x1085             # move.b d4,(a0) / move.b d5,(a0)
NOP = 0x4E71
SLOT = 0x100                                # bytes of records a test


def tests(kind):
    """(name, frame 0 or 1, the switch's (line, cycle), 60 Hz's length,
    the lines read) for the sweep"""
    out = [('control', 1, None, 0, [100])]
    if kind == 'coarse':
        for line in (31, 32, 33, 34, 35):
            for cycle in range(0, 512, 128):
                out.append(('top %d:%d' % (line, cycle), 1, (line, cycle), 128, list(range(25, 71))))
        for line in (259, 260, 261, 262, 263, 264):
            for cycle in range(0, 512, 128):
                out.append(('bottom %d:%d' % (line, cycle), 0, (line, cycle), 128, list(range(250, 313))))
    elif kind == 'v60':
        # a 60 Hz frame: 50 Hz for 8 cycles where its display starts (line
        # 33) and ends (233)
        for cycle in range(384, 508, 8):
            out.append(('top 33:%d' % cycle, 1, (33, cycle), 8, list(range(25, 71))))
        for cycle in range(384, 508, 8):
            out.append(('bottom 233:%d' % cycle, 0, (233, cycle), 8, list(range(220, 263))))
        # 50 Hz from 233:448 for good: where its display ends then
        for last in (240, 250, 258, 261):
            out.append(('50 Hz 233-%d' % last, 0, (233, 448), (last - 233) * 508, list(range(220, 263))))
    elif kind == 'mid50':
        # a 50 Hz frame: 60 Hz for 8 cycles where a 60 Hz frame's display
        # ends (233) and where its own starts (62)
        for cycle in range(384, 512, 8):
            out.append(('end 233:%d' % cycle, 0, (233, cycle), 8, list(range(220, 270))))
        for cycle in range(384, 512, 8):
            out.append(('start 62:%d' % cycle, 1, (62, cycle), 8, list(range(25, 90))))
    elif kind == 'len':
        # a 50 Hz frame: 60 Hz for 8 cycles at a sweep of line 100's cycles,
        # the lines after it read: a line of 508 cycles moves every read after
        for cycle in list(range(0, 288, 8)) + list(range(328, 512, 8)):   # (the read at 300-324)
            out.append(('len 100:%d' % cycle, 1, (100, cycle), 8, list(range(98, 106))))
    elif kind == 'len2':
        # the same, the reads at cycle 100 (the window len's reads hid)
        for cycle in range(136, 512, 8):
            out.append(('len 100:%d' % cycle, 1, (100, cycle), 8, [(l, 100) for l in range(98, 106)]))
    elif kind == 'start34':
        # the counter on the top border's first line, read at cycle r
        # (its middle byte; the low byte 12 cycles later)
        for y in (16, 24, 32):
            for r in range(max(y + 8, 64), 96, 4):
                out.append(('34:%d read %d' % (y, r + 12), 1, (33, 456), 56 + y, [(34, r)]))
    elif kind == 'fine4':
        # 60 Hz for 8 cycles at every 4th cycle around the decision (cycle
        # 488 of lines 33 and 262: the ST's GLUE decides 4 cycles later than
        # the STE's)
        for cycle in range(468, 512, 4):
            out.append(('top 33:%d' % cycle, 1, (33, cycle), 8, list(range(25, 71))))
        for cycle in range(468, 512, 4):
            out.append(('bottom 262:%d' % cycle, 0, (262, cycle), 8, list(range(250, 313))))
    elif kind == 'step':
        for y in range(16, 48, 4):
            out.append(('top 34:%d' % y, 1, (33, 456), 56 + y, list(range(25, 71))))
            out.append(('bottom 263:%d' % y, 0, (262, 456), 56 + y, list(range(250, 313))))
    else:
        for line, lo, hi in ((33, 384, 512), (34, 0, 64)):
            for cycle in range(lo, hi, 8):
                out.append(('top %d:%d' % (line, cycle), 1, (line, cycle), 8, list(range(25, 71))))
        # 64 cycles of 60 Hz from 262:400 to 263:56, across the lines' boundary
        for c in range(400, 512 + 64, 8):
            line, cycle = (262, c) if c < 512 else (263, c - 512)
            out.append(('bottom %d:%d' % (line, cycle), 0, (line, cycle), 64, list(range(250, 313))))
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


def at(frame, line, cycle, kind='coarse'):
    """cycles from the sync's end (frame N's line 63, cycle 140)"""
    lines, length, start, sync_line = timing(kind)
    return (frame * lines + line - sync_line) * length + cycle - start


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
    a.label('main')
    w(0x4DFA); a.fixups.append((len(a.words), 'sync')); w(0)   # lea sync(pc),a6
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    v60 = kind.startswith('v60')
    w(0x11FC, 0x0000 if v60 else 0x0002, 0x820A)   # 60 Hz or 50 Hz
    # two frames on (VBLs, TOS's _frclock): the frames then that frequency's
    w(0x46FC, 0x2300)
    w(0x2038, 0x0466)                       # move.l $466.w,d0
    w(0x5480)                               # addq.l #2,d0
    a.label('frames')
    w(0xB0B8, 0x0466)                       # cmp.l $466.w,d0
    a.branch(0x6E00, 'frames')              # bgt.w frames
    w(0x46FC, 0x2700)
    w(0x13F8, 0xFA07); a.l(RES + 0xE8)
    w(0x13F8, 0xFA09); a.l(RES + 0xE9)
    w(0x4238, 0xFA07, 0x4238, 0xFA09)
    w(0x43F8, 0x8209, 0x45F8, 0x8207)       # lea $8209.w,a1 / lea $8207.w,a2
    w(0x41F8, 0x820A)                       # lea $820a.w,a0
    w(0x7800, 0x7A02)                       # moveq #0,d4 / moveq #2,d5
    w(0x1438, 0x8203)                       # move.b $8203.w,d2
    for k, (name, frame, switch, length, lines) in enumerate(tests(kind)):
        w(0x47F9); a.l(BUF + k * SLOT)      # lea buf,a3
        w(0x4E96)                           # jsr (a6): sync
        events = [(at(frame, l, READ_AT, kind) if isinstance(l, int) else at(frame, *l, kind), 'read')
                  for l in lines]
        if switch:
            pulse, back = (FREQ50, FREQ60) if v60 else (FREQ60, FREQ50)
            events += [(at(frame, *switch, kind), pulse), (at(frame, *switch, kind) + length, back)]
        events.sort(key=lambda e: e[0])
        t = 0
        for j, (when, what) in enumerate(events):
            assert when >= t and (when - t) % 4 == 0, (name, when, t)
            wait(a, when - t, 'w%d_%d' % (k, j))
            t = when
            if what == 'read':
                w(0x16D2, 0x16D1)           # move.b (a2),(a3)+ / move.b (a1),(a3)+
                t += 24
            else:
                w(what)
                t += 8
        w(0x1084 if v60 else 0x1085)        # the frequency again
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
    w(*struct.unpack('>8H', b'A:\\VBRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out, kind):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'VBPROBE.PRG')
        open(prg, 'wb').write(program(kind))
        open(os.path.join(d, 'KIND'), 'w').write(kind)
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, os.path.join(d, 'KIND'), '::KIND'], check=True, env=env)


def results(path, kind):
    raw = open(path, 'rb').read()
    if len(raw) == 737280:
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::VBRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        if struct.unpack_from('>I', raw, DONE)[0] != MARK:
            sys.exit('%s: the probe didn\'t finish' % path)
        raw = raw[BUF:BUF + SIZE]
    out = []
    for k, (name, _, _, _, lines) in enumerate(tests(kind)):
        vals = [raw[k * SLOT + 2 * i] << 8 | raw[k * SLOT + 2 * i + 1] for i in range(len(lines))]
        moving = [lines[i] for i in range(1, len(vals)) if vals[i] != vals[i - 1]] if \
            all(isinstance(l, int) for l in lines) else []
        moving = moving if all(isinstance(m, int) for m in moving) else [m[0] for m in moving]
        out.append((name, vals, (moving[0] - 1, moving[-1]) if moving else None))
    return out


def show(path, ref=None, kind='coarse'):
    mine = results(path, kind)
    theirs = results(ref, kind) if ref else None
    for i, (name, vals, span) in enumerate(mine):
        if kind == 'start34' and name != 'control':
            line = '%-18s low byte %02x' % (name, vals[0] & 0xFF)
            if theirs:
                t = theirs[i][1][0] & 0xFF
                line += '   ref: %02x' % t + ('' if t == vals[0] & 0xFF else '   (differ)')
            print(line)
            continue
        line = '%-14s %s' % (name, ('%04x' % vals[0]) if name == 'control' else
                             ('lines %d-%d fetch' % span if span else 'no fetch'))
        if kind == 'step' and name != 'control':
            # the 50 Hz write's line: the counter from the line before's read to its own (cycle 300)
            first = 34 - 25 if name.startswith('top') else 263 - 250
            mine_bytes = (vals[first] - vals[first - 1]) & 0xFFFF
            line = '%-14s line %s: %d bytes' % (name, name.split()[1].split(':')[0], mine_bytes)
            if theirs:
                t = theirs[i][1]
                tb = (t[first] - t[first - 1]) & 0xFFFF
                line += '   ref: %d' % tb + ('' if tb == mine_bytes else '   (differ)')
            print(line)
            continue
        if theirs:
            t = theirs[i]
            tl = ('%04x' % t[1][0]) if name == 'control' else ('lines %d-%d fetch' % t[2] if t[2] else 'no fetch')
            line += '   ref: ' + tl + ('' if t[1] == vals else '   (differ)')
        print(line)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'coarse')
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        kind = os.environ.get('KIND', 'coarse')
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None, kind)
    else:
        sys.exit(__doc__)
