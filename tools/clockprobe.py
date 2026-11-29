#!/usr/bin/env python3
"""The wall clock through TOS on the board: a floppy whose AUTO folder runs a
probe (no assembler needed: the 68000 words are made here).

  clockprobe.py make out.st     a 720 KB floppy, AUTO\\CLKPROBE.PRG (mtools)
  clockprobe.py check out.st|CLKRES.BIN [YYYY-MM-DD HH:MM:SS]

The probe, run at boot with the floppy in A: (the boot drive) and the SD
folder as C: (no ACSI image in), does three rounds, each: GEMDOS Tgetdate
and Tgettime, XBIOS Gettime, a file written on A: (TOS's own FAT) and on C:
(the folder drive, gemdos.c) and their dates read back with Fsfirst:

  1  as it finds the clock (the board's time, or 1980 before it's synced)
  2  after Tsetdate/Tsettime to 2066-03-09 10:14:00 (the year's BCD wrap)
  3  the files given 1999-12-31 23:59:58 by Fdatime before they close

then writes the results to A:\\CLKRES.BIN (eject the floppy, download it
from the web page or curl http://<board>/disks/<name>.ST: the board serves
disk images only). `check` decodes them: every round's
values must agree within 4 s (DOS times have 2 s steps), round 2 be the
setting, round 3's files Fdatime's; with the board's clock given, round 1
is shown against it. The ST's clock stays at 2066 until the board restarts.
components/atari_st/host/clock_test.c does the same on the host, with an
AHDI disk and any TOS image.
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from datetime import datetime

R = 0x78400             # results: three rounds 0x100 apart (in the program's TPA)
DTA = R + 0x340
SET_DATE = (2066 - 1980) << 9 | 3 << 5 | 9
SET_TIME = 10 << 11 | 14 << 5
DATED_DATE = (1999 - 1980) << 9 | 12 << 5 | 31
DATED_TIME = 23 << 11 | 59 << 5 | 29


class Asm:
    def __init__(self):
        self.words, self.labels, self.fixups = [], {}, []

    def w(self, *v):
        self.words += [x & 0xFFFF for x in v]

    def l(self, v):
        self.w(v >> 16, v)

    def label(self, name):
        self.labels[name] = 2 * len(self.words)

    def pea_pc(self, name):         # pea name(pc)
        self.w(0x487A)
        self.fixups.append((len(self.words), name))
        self.w(0)

    def pea(self, a):               # pea a.l
        self.w(0x4879)
        self.l(a)

    def push_w(self, v):            # move.w #v,-(sp)
        self.w(0x3F3C, v)

    def store_w(self, a):           # move.w d0,a.l
        self.w(0x33C0)
        self.l(a)

    def store_l(self, a):           # move.l d0,a.l
        self.w(0x23C0)
        self.l(a)

    def pop(self, n):
        if n <= 8:
            self.w(0x508F | (n & 7) << 9)       # addq.l #n,sp
        else:
            self.w(0x4FEF, n)                   # lea n(sp),sp

    def gemdos(self, f, args):
        self.push_w(f)
        self.w(0x4E41)
        self.pop(args + 2)

    def text(self):
        for at, name in self.fixups:
            self.words[at] = (self.labels[name] - 2 * at) & 0xFFFF
        return b''.join(struct.pack('>H', x) for x in self.words)


def file(a, path, r, base, dated):
    a.w(0x4267)                     # clr.w -(sp): attributes
    a.pea_pc(path)
    a.gemdos(0x3C, 6)               # Fcreate
    a.store_w(r)
    a.w(0x3E00)                     # move.w d0,d7
    a.pea(base)
    a.w(0x2F3C)                     # move.l #8,-(sp)
    a.l(8)
    a.w(0x3F07)                     # move.w d7,-(sp)
    a.gemdos(0x40, 10)              # Fwrite
    a.store_l(r + 8)
    if dated:
        a.push_w(1)
        a.w(0x3F07)
        a.pea_pc('dostime')
        a.gemdos(0x57, 8)           # Fdatime(set)
    a.w(0x3F07)
    a.gemdos(0x3E, 2)               # Fclose
    a.w(0x4267)
    a.pea_pc(path)
    a.gemdos(0x4E, 6)               # Fsfirst
    a.store_w(r + 2)
    a.w(0x33F9)                     # move.w dta+22,r+4 (time)
    a.l(DTA + 22)
    a.l(r + 4)
    a.w(0x33F9)                     # move.w dta+24,r+6 (date)
    a.l(DTA + 24)
    a.l(r + 6)


def rnd(a, base, set_clock=False, dated=False):
    if set_clock:
        a.push_w(SET_DATE)
        a.gemdos(0x2B, 2)           # Tsetdate
        a.push_w(SET_TIME)
        a.gemdos(0x2D, 2)           # Tsettime
    a.gemdos(0x2A, 0)               # Tgetdate
    a.store_w(base)
    a.gemdos(0x2C, 0)               # Tgettime
    a.store_w(base + 2)
    a.push_w(23)                    # XBIOS Gettime
    a.w(0x4E4E)
    a.pop(2)
    a.store_l(base + 4)
    file(a, 'a', base + 0x10, base, dated)
    file(a, 'c', base + 0x20, base, dated)


def program():
    a = Asm()
    a.w(0x41F9)                     # lea R,a0
    a.l(R)
    a.w(0x303C, 0x1BF)              # move.w #$1BF,d0
    a.w(0x4258, 0x51C8, 0xFFFC)     # clr.w (a0)+ / dbra d0,*-2
    a.pea(DTA)
    a.gemdos(0x1A, 4)               # Fsetdta
    rnd(a, R)
    rnd(a, R + 0x100, set_clock=True)
    rnd(a, R + 0x200, dated=True)
    a.w(0x4267)
    a.pea_pc('res')
    a.gemdos(0x3C, 6)               # Fcreate A:\CLKRES.BIN
    a.w(0x3E00)
    a.pea(R)
    a.w(0x2F3C)
    a.l(0x300)
    a.w(0x3F07)
    a.gemdos(0x40, 10)              # Fwrite
    a.w(0x3F07)
    a.gemdos(0x3E, 2)               # Fclose
    a.w(0x4267, 0x4E41)             # Pterm0
    for name, s in (('a', b'A:\\CLKTEST.BIN'), ('c', b'C:\\CLKTEST.BIN'), ('res', b'A:\\CLKRES.BIN')):
        a.label(name)
        s += b'\0' * (2 - len(s) % 2)
        a.w(*struct.unpack('>%dH' % (len(s) // 2), s))
    a.label('dostime')
    a.w(DATED_TIME, DATED_DATE)
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    tool = shutil.which('mformat') or os.path.expanduser('~/.local/bin/mformat')
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'CLKPROBE.PRG')
        open(prg, 'wb').write(program())
        if os.path.exists(out):
            os.remove(out)
        bindir = os.path.dirname(tool)
        subprocess.run([tool, '-i', out, '-C', '-f', '720', '::'], check=True, env=env)
        subprocess.run([os.path.join(bindir, 'mmd'), '-i', out, '::AUTO'], check=True, env=env)
        subprocess.run([os.path.join(bindir, 'mcopy'), '-i', out, prg, '::AUTO/'], check=True, env=env)


def when(date, time):
    try:
        return datetime(1980 + (date >> 9), (date >> 5) & 15, date & 31, time >> 11,
                        (time >> 5) & 63, (time & 31) * 2)
    except ValueError:
        return None


def results(path):
    """CLKRES.BIN, or read out of the floppy"""
    if os.path.getsize(path) != 0x300:
        tool = shutil.which('mcopy') or os.path.expanduser('~/.local/bin/mcopy')
        env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
        return subprocess.run([tool, '-i', path, '::CLKRES.BIN', '-'], check=True, env=env,
                              capture_output=True).stdout
    return open(path, 'rb').read()


def check(path, board=None):
    raw = results(path)
    wrong = 0
    names = ('1, as found', '2, set to 2066-03-09 10:14:00', '3, Fdatime before Fclose')
    for k in range(3):
        b = raw[0x100 * k:0x100 * k + 0x30]
        date, time, xb = struct.unpack_from('>HHI', b, 0)
        a_err, a_find, a_t, a_d = struct.unpack_from('>hhHH', b, 0x10)
        c_err, c_find, c_t, c_d = struct.unpack_from('>hhHH', b, 0x20)
        dos, x = when(date, time), when(xb >> 16, xb & 0xFFFF)
        print('round %s:' % names[k])
        rows = [('GEMDOS Tgetdate/time', dos), ('XBIOS Gettime', x)]
        for disk, err, find, t, d in (('A: (TOS, floppy)', a_err, a_find, a_t, a_d),
                                      ('C: (folder)', c_err, c_find, c_t, c_d)):
            rows.append(('file on ' + disk, None if err < 0 or find < 0 else when(d, t)))
        ref = dos if k < 2 else None
        if k == 1:
            ref = datetime(2066, 3, 9, 10, 14, 0)
        for i, (what, v) in enumerate(rows):
            want = ref
            if k == 2 and i >= 2:
                want = datetime(1999, 12, 31, 23, 59, 58)
            elif k == 2:
                want = dos
            ok = v is not None and want is not None and abs((v - want).total_seconds()) <= 4
            wrong += not ok
            print('    %-22s %s %s' % (what, v if v else 'error', 'ok' if ok else 'WRONG, want %s' % want))
        if k == 0 and board:
            print('    (the board said %s as the results were fetched)' % board)
    print('%s: %d wrong' % ('PASS' if not wrong else 'FAIL', wrong))
    return wrong == 0


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'check':
        sys.exit(0 if check(sys.argv[2], ' '.join(sys.argv[3:]) or None) else 1)
    else:
        sys.exit(__doc__)
