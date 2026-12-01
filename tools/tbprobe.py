#!/usr/bin/env python3
"""When Timer B's interrupt comes (event count mode: display enable's end),
as programs see it: a floppy whose AUTO program has Timer B interrupt every
line and its handler read the video counter's low byte 24 times, 12
cycles apart, into the next line's fetch; for comparing an emulator with a
reference (Hatari, cycle exact) or a real STE.

  tbprobe.py make out.st [poll]  a 720 KB floppy, AUTO\\TBPROBE.PRG
  tbprobe.py show dump.bin [ref.bin] [poll]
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

poll: The Overscan Demos' wait in its Timer B handler (TODO 13): data 2,
an interrupt every second line, its handler (from STOP: always the same
start) runs k NOPs (k the interrupt's number, 0-11: 4 cycles more each),
then `moveq #1,d0 / cmp.b (a0),d0 / bne` on $FFFA21 until the counter's
next step, then the 24 reads: where the poll leaves for each start.

delay: The Overscan Demos' whole chain: each of 12 frames synced to the
display (tools/vcprobe.py's sync), k NOPs (k the frame's number), then its
`move.b #$77,$fa21.w / move.b #4,$fa1b.w` (delay mode, /50), STOP #$2500;
Timer B's interrupt ~38 lines later, its handler as the demo's
(`movem.l d0-d7/a0-a6,-(a7) / lea $fa21.w,a0 / moveq #$75,d0`, then `cmp.b
(a0),d0 / bne`), then the 24 reads. `show` compares the records raw.
step: the same start, no interrupt: the program polls for the first step
($77 to $76) at once, then the 24 reads. late: the same for $01 (118
steps on). irq: delay's interrupt, its handler's reads at once.
acia: delay's chain over the demo's main loop instead of STOP (`btst
#0,$fc00.w / beq`: the keyboard ACIA, E clock waits), 60 frames (k the
frame's number mod 12, the E clock's phase every 5 frames), 8 reads each;
the handler returns past the loop. acia2: the same, 4 reads at the
handler's entry (the interrupt's time) and 4 after the poll.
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
POLLS = 12
SCREEN = 0x68000
ACIA_FRAMES, ACIA_READS = 60, 8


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


def program_poll():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x46FC, 0x2300)                       # two frames on (as program())
    w(0x2038, 0x0466)                       # move.l $466.w,d0
    w(0x5480)                               # addq.l #2,d0
    a.label('frames')
    w(0xB0B8, 0x0466)                       # cmp.l $466.w,d0
    a.branch(0x6E00, 'frames')              # bgt.w frames
    w(0x46FC, 0x2700)
    for i, reg in enumerate((0xFA07, 0xFA09, 0xFA13, 0xFA15, 0xFA1B, 0xFA21)):
        w(0x13F8, reg); a.l(RES + 0xE0 + i)
    w(0x23F8, 0x0120); a.l(RES + 0xF0)
    w(0x4238, 0xFA07, 0x4238, 0xFA09)       # clr.b IERA, IERB
    w(0x4238, 0xFA1B)                       # Timer B stopped
    w(0x11FC, 0x0002, 0xFA21)               # move.b #2,TBDR
    a.pea_pc('tb'); w(0x21DF, 0x0120)       # move.l (sp)+,$120.w
    w(0x41F8, 0xFA21)                       # lea $fa21.w,a0
    w(0x43F8, 0x8209)                       # lea $8209.w,a1
    w(0x47F9); a.l(BUF)                     # lea BUF,a3
    w(0x7E00)                               # moveq #0,d7
    w(0x11FC, 0x0001, 0xFA07)               # IERA: Timer B
    w(0x11FC, 0x0001, 0xFA13)               # IMRA
    w(0x11FC, 0x0008, 0xFA1B)               # event count
    a.label('wait')
    w(0x4E72, 0x2500)                       # stop #$2500
    w(0x0C47, POLLS)                        # cmpi.w #POLLS,d7
    a.branch(0x6600, 'wait')
    w(0x46FC, 0x2700)
    w(0x4238, 0xFA1B)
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
    a.label('tb')
    w(0x49FA); a.fixups.append((len(a.words), 'sled_end')); w(0)   # lea sled_end(pc),a4
    w(0x3A07, 0xDA45, 0x98C5, 0x4ED4)       # move.w d7,d5 / add.w d5,d5 / suba.w d5,a4 / jmp (a4)
    w(*[0x4E71] * (POLLS - 1))              # the NOPs
    a.label('sled_end')
    w(0x7001)                               # moveq #1,d0
    w(0xB010, 0x66FC)                       # cmp.b (a0),d0 / bne.s *-2
    w(*[0x16D1] * READS)                    # move.b (a1),(a3)+
    w(0x5247)                               # addq.w #1,d7
    w(0x0C47, POLLS)
    a.branch(0x6600, 'more')
    w(0x4238, 0xFA1B)
    a.label('more')
    w(0x11FC, 0x00FE, 0xFA0F)               # ISRA
    w(0x4E73)                               # rte
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\TBRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def program_delay(step=False, target=0x76, irq=False, acia=False, entry=0):
    a = Asm()
    reads = ACIA_READS if acia else READS
    frames = ACIA_FRAMES if acia else POLLS
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    w(0x46FC, 0x2700)
    w(0x11FC, 0x0002, 0x820A)               # 50 Hz
    w(0x11FC, 0x0000, 0x8260)               # low resolution
    w(0x46FC, 0x2300)                       # two frames on (as program())
    w(0x2038, 0x0466)                       # move.l $466.w,d0
    w(0x5480)                               # addq.l #2,d0
    a.label('frames')
    w(0xB0B8, 0x0466)                       # cmp.l $466.w,d0
    a.branch(0x6E00, 'frames')              # bgt.w frames
    w(0x46FC, 0x2700)
    for i, reg in enumerate((0xFA07, 0xFA09, 0xFA13, 0xFA15, 0xFA1B, 0xFA21)):
        w(0x13F8, reg); a.l(RES + 0xE0 + i)
    w(0x23F8, 0x0120); a.l(RES + 0xF0)
    w(0x4238, 0xFA07, 0x4238, 0xFA09)       # clr.b IERA, IERB
    w(0x4238, 0xFA1B)                       # Timer B stopped
    a.pea_pc('tb'); w(0x21DF, 0x0120)       # move.l (sp)+,$120.w
    w(0x11FC, SCREEN >> 16, 0x8201)         # the screen's base
    w(0x11FC, (SCREEN >> 8) & 0xFF, 0x8203)
    w(0x43F8, 0x8209, 0x45F8, 0x8207)       # lea $8209.w,a1 / lea $8207.w,a2
    w(0x7400 | ((SCREEN >> 8) & 0xFF))      # moveq #base's middle byte,d2
    w(0x47F9); a.l(BUF)                     # lea BUF,a3
    w(0x7E00)                               # moveq #0,d7: frames done
    w(0x7C00)                               # moveq #0,d6: the NOPs
    if not step:
        w(0x11FC, 0x0001, 0xFA07)           # IERA: Timer B
        w(0x11FC, 0x0001, 0xFA13)           # IMRA
    a.label('frame')
    a.bsr('sync')                           # the first display line, a fixed cycle
    w(0x49FA); a.fixups.append((len(a.words), 'sled_end')); w(0)   # lea sled_end(pc),a4
    w(0x3A06, 0xDA45, 0x98C5, 0x4ED4)       # move.w d6,d5 / add.w d5,d5 / suba.w d5,a4 / jmp (a4)
    w(*[0x4E71] * (POLLS - 1))
    a.label('sled_end')
    w(0x11FC, 0x0077, 0xFA21)               # move.b #$77,$fa21.w
    w(0x11FC, 0x0004, 0xFA1B)               # move.b #4,$fa1b.w
    if acia:
        w(0x46FC, 0x2500)                   # move.w #$2500,sr
        a.label('acia')
        w(0x0838, 0x0000, 0xFC00)           # btst #0,$fc00.w
        a.branch(0x6700, 'acia')            # beq.w acia
        a.label('after')
    elif step:
        w(0x41F8, 0xFA21, 0x7000 | target)  # lea $fa21.w,a0 / moveq #target,d0
        w(0xB010, 0x66FC)                   # cmp.b (a0),d0 / bne.s *-2
        w(*[0x16D1] * READS)                # move.b (a1),(a3)+
        w(0x4238, 0xFA1B)
        w(0x5247)                           # addq.w #1,d7
    else:
        w(0x4E72, 0x2500)                   # stop #$2500
    w(0x46FC, 0x2700)
    w(0x5246, 0x0C46, POLLS)                # addq.w #1,d6 / cmpi.w #12,d6
    w(0x6602, 0x7C00)                       # bne.s +2 / moveq #0,d6
    w(0x0C47, frames)                       # cmpi.w #frames,d7
    a.branch(0x6600, 'frame')
    w(0x4238, 0xFA1B)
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
    a.label('sync')                         # (tools/vcprobe.py's)
    a.label('base'); w(0xB412)
    a.branch(0x6600, 'base')
    w(0x4A11)
    a.branch(0x6600, 'base')
    a.label('first'); w(0x1011)
    a.branch(0x6700, 'first')
    w(0x7210, 0x9200, 0xE369, 0x4E75)
    a.label('tb')                           # the demo's handler's start
    w(*[0x16D1] * entry)                    # (acia2: the entry's reads)
    if irq:
        w(*[0x16D1] * READS)                # move.b (a1),(a3)+ at once
    w(0x48E7, 0xFFFE)                       # movem.l d0-d7/a0-a6,-(a7)
    w(0x41F8, 0xFA21)                       # lea $fa21.w,a0
    w(0x7075)                               # moveq #$75,d0
    w(0xB010, 0x66FC)                       # cmp.b (a0),d0 / bne.s *-2
    if not irq:
        w(*[0x16D1] * (reads - entry))      # move.b (a1),(a3)+
    w(0x4238, 0xFA1B)                       # Timer B stopped
    w(0x4FEF, 60)                           # lea 60(a7),a7: the registers dropped (a3, d6, d7 live)
    if acia:
        w(0x49FA); a.fixups.append((len(a.words), 'after')); w(0)   # lea after(pc),a4
        w(0x2F4C, 0x0002)                   # move.l a4,2(a7): back past the loop
    w(0x5247)                               # addq.w #1,d7
    w(0x08B8, 0x0000, 0xFA0F)               # bclr #0,$fa0f.w (the demo's)
    w(0x4E73)                               # rte
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\TBRES.BIN\0\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out, kind=''):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'TBPROBE.PRG')
        open(prg, 'wb').write(program_poll() if kind == 'poll' else
                              program_delay(kind in ('step', 'late'), 0x01 if kind == 'late' else 0x76,
                                            kind == 'irq', kind in ('acia', 'acia2'),
                                            4 if kind == 'acia2' else 0)
                              if kind in ('delay', 'step', 'late', 'irq', 'acia', 'acia2') else program())
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def results(path, count=COUNT):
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
    for k in range(count):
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


def raw_records(path, n=POLLS, size=READS):
    raw = open(path, 'rb').read()
    if len(raw) == 737280:
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::TBRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > BUF + SIZE:
        raw = raw[BUF:BUF + SIZE]
    return [raw[k * size:(k + 1) * size] for k in range(n)]


def show(path, ref=None, kind=''):
    if kind in ('delay', 'step', 'late', 'irq', 'acia', 'acia2'):
        n, size = (ACIA_FRAMES, ACIA_READS) if kind in ('acia', 'acia2') else (POLLS, READS)
        mine = raw_records(path, n, size)
        theirs = raw_records(ref, n, size) if ref else None
        same = 0
        for k, r in enumerate(mine):
            line = '%2d NOPs: %s' % (k, r.hex())
            if theirs:
                same += r == theirs[k]
                line += '' if r == theirs[k] else '\n   ref:  %s' % theirs[k].hex()
            print(line)
        if theirs:
            print('%d of %d the same' % (same, n))
        return
    count = POLLS if kind == 'poll' else COUNT
    mine = results(path, count)
    theirs = results(ref, count) if ref else None
    for k, (start, r) in enumerate(mine):
        if kind == 'poll':
            line = '%2d NOPs: the poll left, its first read at cycle %s' % (k, start)
        else:
            line = 'interrupt %d: handler from cycle %s of its line' % (k, start)
        if theirs:
            line += '   ref: %s' % theirs[k][0]
        print(line)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else '')
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        args = sys.argv[2:]
        kind = args.pop() if args[-1] in ('poll', 'delay', 'step', 'late', 'irq', 'acia', 'acia2') else ''
        show(args[0], args[1] if len(args) > 1 else None, kind)
    else:
        sys.exit(__doc__)
