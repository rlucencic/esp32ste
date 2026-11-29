#!/usr/bin/env python3
"""The floppy's timing as a loader sees it: a floppy whose AUTO program
drives the WD1772 itself (TOS's floppy lock set, drive A:, side 0) and times
each operation on TOS's 200 Hz clock (5 ms steps), for comparing an
emulator with a reference (Hatari, real floppy timing) or a real ST.

  fdcprobe.py make out.st        a 720 KB floppy (9 sectors), AUTO\\FDCPROBE.PRG
  fdcprobe.py show dump.bin [ref.bin]
                                 the results (RAM from $78000: a whole-RAM
                                 dump, or 256 bytes from there), beside a
                                 reference's

Run it with the floppy in A: as the boot drive. When done it writes
$600DF00D at $780FC, then the results to A:\\FDCRES.BIN (TOS's floppy lock
off again: on a board, eject the floppy and download it; `show` reads a
floppy too), and loops. Each result is the 200 Hz ticks x 5 ms.
In Hatari: a breakpoint on the marker that saves the RAM and quits (it
takes memory addresses only once the ST runs: set it from one at VBL 20).
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

RES = 0x78000
BUF = 0x79000
DONE = RES + 0xFC
MARK = 0x600DF00D

# What each result is, and what a real drive (WD1772, 300 rpm, 9 sectors
# a track) takes: roughly, in ms
RESULTS = [
    ('motor off after a restore (9 index pulses)', 1800),
    ('restore from track 0 with spin-up (6 index pulses)', 1000),
    ('5 index periods', 1000),
    ('seek 0 -> 79 at 3 ms a step', 237),
    ('seek 79 -> 0 at 3 ms', 237),
    ('seek 0 -> 40 at 3 ms, with verify', 135),
    ('the same sector read 5 times', 1000),
    ('sectors 2-9 read one by one after 1', 178),
    ('sectors 1-9 in one read after 9 (then not found)', 1200),
    ('read address 9 times', 200),
    ('read track right after an index pulse', 400),
    ('a sector that isn\'t there (record not found)', 1000),
    ('the same sector written 4 times', 800),
    ('seek 40 -> 0 at 6 ms', 240),
    ('seek 0 -> 40 at 12 ms', 480),
    ('seek 40 -> 0 at 2 ms', 80),
    ('motor off after the last command', 1800),
]
STATUS = [(0x80, 'status after record not found'), (0x84, 'status after seek with verify'),
          (0x88, 'status after read track'), (0x8C, 'status after the writes')]


class Asm:
    def __init__(self):
        self.words, self.labels, self.fixups = [], {}, []

    def w(self, *v):
        self.words += [x & 0xFFFF for x in v]

    def l(self, v):
        self.w(v >> 16, v)

    def label(self, name):
        self.labels[name] = 2 * len(self.words)

    def branch(self, op, name):         # Bcc.w / BSR.w / DBcc to a label
        self.w(op)
        self.fixups.append((len(self.words), name))
        self.w(0)

    def bsr(self, name):
        self.branch(0x6100, name)

    def pea_pc(self, name):             # pea name(pc)
        self.w(0x487A)
        self.fixups.append((len(self.words), name))
        self.w(0)

    def text(self):
        for at, name in self.fixups:
            self.words[at] = (self.labels[name] - 2 * at) & 0xFFFF
        return b''.join(struct.pack('>H', x) for x in self.words)


BRA, BNE, BEQ = 0x6000, 0x6600, 0x6700


def program():
    a = Asm()
    w = a.w
    # Super(0); TOS's floppy VBL routine off (flock); results at RES
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)
    w(0x31FC, 0x0001, 0x043E)               # move.w #1,flock
    w(0x4BF9); a.l(RES)                     # lea RES,a5
    # drive A:, side 0 (PSG port A: bit 0 side 0, bit 1 A: active low, bit 2 B:)
    w(0x11FC, 0x000E, 0x8800)               # move.b #14,$ff8800
    w(0x1038, 0x8800)                       # move.b $ff8800,d0
    w(0x0200, 0x00F8, 0x0000, 0x0005)       # and.b #$f8,d0 / or.b #5,d0
    w(0x11C0, 0x8802)                       # move.b d0,$ff8802

    def cmd(c):                             # a command, then wait for it
        w(0x303C, c)                        # move.w #c,d0
        a.bsr('cmd')
        a.bsr('waitirq')

    def timed(c, data=None):
        if data is not None:
            w(0x303C, data)
            a.bsr('setdata')
        a.bsr('tick0')
        cmd(c)
        a.bsr('tickstore')

    cmd(0x0B)                               # restore, no spin-up, 3 ms
    w(0x303C, 0xD0); a.bsr('cmd')           # force interrupt: type I status
    a.bsr('tick0')
    a.label('m1'); a.bsr('status'); w(0x0800, 7); a.branch(BNE, 'm1')   # btst #7,d0
    a.bsr('tickstore')                      # 0: motor off
    timed(0x03)                             # 1: restore with spin-up
    w(0x303C, 0xD0); a.bsr('cmd')
    a.bsr('waitindex'); a.bsr('tick0'); w(0x7E04)   # moveq #4,d7
    a.label('m3'); a.bsr('waitindex'); a.branch(0x51CF, 'm3')       # dbra d7
    a.bsr('tickstore')                      # 2: 5 index periods
    timed(0x1B, 79)                         # 3: seek 0 -> 79, 3 ms
    timed(0x1B, 0)                          # 4: seek 79 -> 0
    timed(0x1F, 40)                         # 5: seek 0 -> 40 with verify
    a.bsr('status'); w(0x23C0); a.l(RES + 0x84)
    w(0x7201); a.bsr('readsec')             # moveq #1,d1: the first, in step
    a.bsr('tick0'); w(0x7E04)
    a.label('m7'); w(0x7201); a.bsr('readsec'); a.branch(0x51CF, 'm7')
    a.bsr('tickstore')                      # 6: the same sector 5 times
    w(0x7201); a.bsr('readsec'); a.bsr('tick0'); w(0x7A02)   # moveq #2,d5
    a.label('m8'); w(0x3205); a.bsr('readsec')               # move.w d5,d1
    w(0x5245, 0x0C45, 0x000A); a.branch(BNE, 'm8')           # addq.w #1,d5 / cmp.w #10,d5
    a.bsr('tickstore')                      # 7: sectors 2-9 one by one
    w(0x7209); a.bsr('readsec'); a.bsr('tick0')
    w(0x7201, 0x7409); a.bsr('readmulti')   # moveq #1,d1 / moveq #9,d2
    a.bsr('tickstore')                      # 8: sectors 1-9 in one read
    a.bsr('tick0'); w(0x7E08)
    a.label('m10'); w(0x7401); a.bsr('dmaread'); cmd(0xC0); a.branch(0x51CF, 'm10')
    a.bsr('tickstore')                      # 9: read address 9 times
    w(0x303C, 0xD0); a.bsr('cmd'); a.bsr('waitindex'); a.bsr('tick0')
    w(0x740D); a.bsr('dmaread'); cmd(0xE0)  # moveq #13,d2: 6656 bytes
    a.bsr('tickstore')                      # 10: read track
    a.bsr('status'); w(0x23C0); a.l(RES + 0x88)
    w(0x721E); a.bsr('tick0'); a.bsr('readsec'); w(0x2800)          # move.l d0,d4
    a.bsr('tickstore')                      # 11: sector 30
    w(0x23C4); a.l(RES + 0x80)
    w(0x7201); a.bsr('writesec'); a.bsr('tick0'); w(0x7E03)
    a.label('m13'); w(0x7201); a.bsr('writesec'); a.branch(0x51CF, 'm13')
    w(0x2800); a.bsr('tickstore')           # 12: the same sector written 4 times
    w(0x23C4); a.l(RES + 0x8C)
    timed(0x18, 0)                          # 13: 40 -> 0 at 6 ms
    timed(0x19, 40)                         # 14: 0 -> 40 at 12 ms
    timed(0x1A, 0)                          # 15: 40 -> 0 at 2 ms
    w(0x303C, 0xD0); a.bsr('cmd'); a.bsr('tick0')
    a.label('m15'); a.bsr('status'); w(0x0800, 7); a.branch(BNE, 'm15')
    a.bsr('tickstore')                      # 16: motor off
    w(0x23FC); a.l(MARK); a.l(DONE)         # move.l #MARK,DONE
    # The results to A:\FDCRES.BIN through GEMDOS (TOS's floppy lock off)
    w(0x31FC, 0x0000, 0x043E)               # clr flock
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)                               # move.w d0,d7
    w(0x4879); a.l(RES)                     # pea RES
    w(0x2F3C); a.l(0x100)                   # move.l #256,-(sp)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(BRA, 'done')

    # ---- subroutines ----
    a.label('cmd')                          # d0: command register
    w(0x31FC, 0x0080, 0x8606, 0x31C0, 0x8604, 0x4E75)
    a.label('status')                       # d0: status register (clears INTRQ)
    w(0x31FC, 0x0080, 0x8606, 0x3038, 0x8604, 0x4E75)
    a.label('waitirq')                      # INTRQ: GPIP bit 5 low
    w(0x0838, 0x0005, 0xFA01); a.branch(BNE, 'waitirq'); w(0x4E75)
    a.label('setdata')                      # d0: data register
    w(0x31FC, 0x0086, 0x8606, 0x31C0, 0x8604, 0x4E75)
    a.label('setsector')                    # d1: sector register
    w(0x31FC, 0x0084, 0x8606, 0x31C1, 0x8604, 0x4E75)
    a.label('dmaaddr')
    w(0x11FC, BUF >> 16, 0x8609, 0x11FC, (BUF >> 8) & 0xFF, 0x860B, 0x11FC, BUF & 0xFF, 0x860D, 0x4E75)
    a.label('dmaread')                      # d2 sectors into BUF
    a.bsr('dmaaddr')
    w(0x31FC, 0x0190, 0x8606, 0x31FC, 0x0090, 0x8606, 0x31C2, 0x8604, 0x4E75)
    a.label('readsec')                      # d1: one sector; d0: status
    w(0x7401)
    a.label('readmulti')                    # d1: first sector, d2: count
    a.bsr('setsector'); a.bsr('dmaread')
    w(0x303C, 0x0080)
    w(0xB47C, 0x0001); a.branch(BEQ, 'rs1')     # cmp.w #1,d2
    w(0x303C, 0x0090)
    a.label('rs1'); a.bsr('cmd'); a.bsr('waitirq'); a.bsr('status'); w(0x4E75)
    a.label('writesec')                     # d1: one sector from BUF
    a.bsr('setsector'); a.bsr('dmaaddr')
    w(0x31FC, 0x0090, 0x8606, 0x31FC, 0x0190, 0x8606, 0x31FC, 0x0001, 0x8604)
    w(0x31FC, 0x0180, 0x8606, 0x31FC, 0x00A0, 0x8604)
    a.bsr('waitirq'); a.bsr('status'); w(0x4E75)
    a.label('waitindex')                    # the index bit's next rising edge
    a.bsr('status'); w(0x0800, 1); a.branch(BNE, 'waitindex')
    a.label('wi2'); a.bsr('status'); w(0x0800, 1); a.branch(BEQ, 'wi2'); w(0x4E75)
    a.label('tick0')
    w(0x2C38, 0x04BA, 0x4E75)               # move.l _hz_200,d6
    a.label('tickstore')
    w(0x2038, 0x04BA, 0x9086, 0x2AC0, 0x4E75)   # move.l _hz_200,d0 / sub.l d6,d0 / move.l d0,(a5)+
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\FDCRES.BIN\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def mtool(name):
    return shutil.which(name) or os.path.expanduser('~/.local/bin/' + name)


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'FDCPROBE.PRG')
        open(prg, 'wb').write(program())
        if os.path.exists(out):
            os.remove(out)
        subprocess.run([mtool('mformat'), '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([mtool('mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([mtool('mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def results(path):
    raw = open(path, 'rb').read()
    if len(raw) == 737280:                  # the floppy: its FDCRES.BIN
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::FDCRES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > RES:
        raw = raw[RES:RES + 256]
    if struct.unpack_from('>I', raw, DONE - RES)[0] != MARK:
        sys.exit('%s: the probe didn\'t finish' % path)
    ticks = struct.unpack_from('>%dI' % len(RESULTS), raw, 0)
    status = {off: struct.unpack_from('>I', raw, off)[0] & 0xFF for off, _ in STATUS}
    return ticks, status


def show(path, ref=None):
    ticks, status = results(path)
    rticks, rstatus = results(ref) if ref else (None, None)
    print('%-52s %8s %8s %8s' % ('', 'ms', 'ref ms' if ref else '', 'real ~'))
    for i, (what, real) in enumerate(RESULTS):
        print('%-52s %8d %8s %8d' % (what, ticks[i] * 5, rticks[i] * 5 if ref else '', real))
    for off, what in STATUS:
        print('%-52s %8s %8s' % (what, '$%02X' % status[off], '$%02X' % rstatus[off] if ref else ''))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
