#!/usr/bin/env python3
"""Boot disks that scroll the STE's low resolution screen, and their check.

  scrollboot.py <cpu|blit|hw> out.st     a 720 KB disk whose boot sector takes the machine over
  scrollboot.py check <cpu|blit|hw> shot.ppm [frame]
                                         the picture against the scroll's positions

The boot sector fills a pattern of words (each the last plus $9E37) and scrolls it every VBL
(50 Hz, its own handler at $70):

  cpu   the 320 x 200 screen at $40000 one line up with the 68000's MOVEM (31840 bytes a step),
        the new bottom line from a 400-line pattern at $20000; steps wait for the next VBL
  blit  the same copy by the blitter (HOG mode)
  hw    STE hardware scrolling over a 640 x 400 pattern at $20000: each VBL the video base,
        the fine scroll ($FF8265) and the line offset ($FF820F) move it one pixel right and
        one line down (x = k mod 320, y = k mod 200; k the VBLs counted at $3FF00)

check renders what an STE shows for each step (or position) and says which one the picture is.
The steps done are a long at $3FF04 (cpu, blit), the VBLs at $3FF00.
"""
import struct
import sys

PATTERN = 0x20000
SCREEN = 0x40000
VBLS = 0x3FF00
STEPS = 0x3FF04
SEED, ADD = 0x1234, 0x9E37
PALETTE = [0x000, 0x00F, 0x0F0, 0x0FF, 0xF00, 0xF0F, 0xFF0, 0xFFF,
           0x888, 0x008, 0x080, 0x088, 0x800, 0x808, 0x880, 0x444]


class Code:
    """68000 words with labels and PC-relative fixups (8-bit and 16-bit)"""

    def __init__(self, origin):
        self.words, self.labels, self.fixups, self.origin = [], {}, [], origin

    def here(self):
        return self.origin + 2 * len(self.words)

    def label(self, name):
        self.labels[name] = self.here()

    def w(self, *words):
        for x in words:
            self.words.append(x & 0xFFFF)

    def l(self, v):
        self.w(v >> 16, v)

    def bcc(self, opcode, name):          # Bcc.S: opcode's low byte the displacement
        self.fixups.append(('s', len(self.words), name))
        self.w(opcode)

    def disp16(self, opcode, name):       # DBcc, LEA (d16,PC), BRA.W: displacement word after
        self.w(opcode)
        self.fixups.append(('w', len(self.words), name))
        self.w(0)

    def resolve(self):
        for kind, i, name in self.fixups:
            if kind == 's':
                d = self.labels[name] - (self.origin + 2 * i + 2)
                assert -128 <= d < 128 and d != 0, name
                self.words[i] = (self.words[i] & 0xFF00) | (d & 0xFF)
            else:
                d = self.labels[name] - (self.origin + 2 * i)
                assert -32768 <= d < 32768, name
                self.words[i] = d & 0xFFFF
        return b''.join(struct.pack('>H', x) for x in self.words)


def move_b_imm_abs(c, v, a):              # move.b #v,a.l
    c.w(0x13FC, v)
    c.l(a)


def program(kind):
    c = Code(0)                           # position independent: only PC-relative references
    c.w(0x46FC, 0x2700)                   # move.w #$2700,sr
    c.w(0x41F9); c.l(0xFF8240)            # lea $ff8240,a0
    c.disp16(0x43FA, 'palette')           # lea palette(pc),a1
    c.w(0x7007)                           # moveq #7,d0
    c.label('pal')
    c.w(0x20D9)                           # move.l (a1)+,(a0)+
    c.disp16(0x51C8, 'pal')               # dbra d0,pal
    move_b_imm_abs(c, 0, 0xFF8260)        # low resolution
    move_b_imm_abs(c, 2, 0xFF820A)        # 50 Hz
    move_b_imm_abs(c, 0, 0xFF8265)        # no fine scroll
    move_b_imm_abs(c, 0, 0xFF820F)        # no line offset
    c.w(0x42B9); c.l(VBLS)                # clr.l VBLS
    c.w(0x42B9); c.l(STEPS)               # clr.l STEPS
    # The pattern: 400 lines of 160 bytes (cpu, blit) or 320 (hw)
    words = 400 * (160 if kind != 'hw' else 320) // 2
    c.w(0x41F9); c.l(PATTERN)             # lea PATTERN,a0
    c.w(0x343C, words - 1)                # move.w #words-1,d2
    c.w(0x303C, SEED)                     # move.w #SEED,d0
    c.label('fill')
    c.w(0x30C0)                           # move.w d0,(a0)+
    c.w(0xD07C, ADD)                      # add.w #ADD,d0
    c.disp16(0x51CA, 'fill')              # dbra d2,fill
    if kind != 'hw':
        # The screen: the pattern's first 200 lines, at SCREEN
        c.w(0x41F9); c.l(PATTERN)         # lea PATTERN,a0
        c.w(0x43F9); c.l(SCREEN)          # lea SCREEN,a1
        c.w(0x303C, 7999)                 # move.w #7999,d0
        c.label('copy')
        c.w(0x22D8)                       # move.l (a0)+,(a1)+
        c.disp16(0x51C8, 'copy')          # dbra d0,copy
        move_b_imm_abs(c, (SCREEN >> 16) & 0xFF, 0xFF8201)
        move_b_imm_abs(c, (SCREEN >> 8) & 0xFF, 0xFF8203)
        move_b_imm_abs(c, SCREEN & 0xFF, 0xFF820D)
    c.disp16(0x41FA, 'vbl')               # lea vbl(pc),a0
    c.w(0x21C8, 0x0070)                   # move.l a0,$70.w
    c.w(0x46FC, 0x2300)                   # move.w #$2300,sr: VBL (4) and the MFP (6)
    if kind == 'hw':
        c.label('idle')
        c.bcc(0x6000, 'idle')             # bra.s idle
    else:
        c.label('main')
        c.w(0x2E39); c.l(VBLS)            # move.l VBLS,d7
        c.label('wait')
        c.w(0xBEB9); c.l(VBLS)            # cmp.l VBLS,d7
        c.bcc(0x6700, 'wait')             # beq.s wait
        if kind == 'cpu':
            c.w(0x4DF9); c.l(SCREEN)              # lea SCREEN,a6
            c.w(0x4BF9); c.l(SCREEN + 160)        # lea SCREEN+160,a5
            c.w(0x3C3C, 31840 // 40 - 1)          # move.w #795,d6
            c.label('up')
            c.w(0x4CDD, 0x0F3F)                   # movem.l (a5)+,d0-d5/a0-a3
            c.w(0x48D6, 0x0F3F)                   # movem.l d0-d5/a0-a3,(a6)
            c.w(0x4DEE, 40)                       # lea 40(a6),a6
            c.disp16(0x51CE, 'up')                # dbra d6,up
        else:
            c.w(0x41F9); c.l(0xFF8A20)            # lea $ff8a20,a0
            c.w(0x30FC, 2)                        # source x increment
            c.w(0x30FC, 2)                        # source y increment
            c.w(0x20FC); c.l(SCREEN + 160)        # source
            c.w(0x30FC, 0xFFFF)                   # end masks 1, 2, 3
            c.w(0x30FC, 0xFFFF)
            c.w(0x30FC, 0xFFFF)
            c.w(0x30FC, 2)                        # destination x increment
            c.w(0x30FC, 2)                        # destination y increment
            c.w(0x20FC); c.l(SCREEN)              # destination
            c.w(0x30FC, 80)                       # x count: 80 words
            c.w(0x30FC, 199)                      # y count: 199 lines
            c.w(0x30FC, 0x0203)                   # HOP 2 (source), OP 3 (source)
            c.w(0x30BC, 0xC000)                   # move.w #$c000,(a0): BUSY, HOG; skew 0
        # The new bottom line: the pattern's line (199 + step) mod 400
        c.w(0x52B9); c.l(STEPS)               # addq.l #1,STEPS
        c.w(0x2039); c.l(STEPS)               # move.l STEPS,d0
        c.w(0xD0BC); c.l(199)                 # add.l #199,d0
        c.w(0x80FC, 400)                      # divu #400,d0
        c.w(0x4840)                           # swap d0
        c.w(0xC0FC, 160)                      # mulu #160,d0
        c.w(0x4BF9); c.l(PATTERN)             # lea PATTERN,a5
        c.w(0xDBC0)                           # adda.l d0,a5
        c.w(0x4DF9); c.l(SCREEN + 31840)      # lea SCREEN+31840,a6
        c.w(0x7C27)                           # moveq #39,d6
        c.label('line')
        c.w(0x2CDD)                           # move.l (a5)+,(a6)+
        c.disp16(0x51CE, 'line')              # dbra d6,line
        c.disp16(0x6000, 'main')              # bra.w main
    # The VBL handler
    c.label('vbl')
    if kind == 'hw':
        c.w(0x48E7, 0xE000)                   # movem.l d0-d2,-(sp)
        c.w(0x52B9); c.l(VBLS)                # addq.l #1,VBLS
        c.w(0x2039); c.l(VBLS)                # move.l VBLS,d0
        c.w(0x2200)                           # move.l d0,d1
        c.w(0x80FC, 320)                      # divu #320,d0
        c.w(0x4840)                           # swap d0: x = k mod 320
        c.w(0x82FC, 200)                      # divu #200,d1
        c.w(0x4841)                           # swap d1: y = k mod 200
        c.w(0xC2FC, 320)                      # mulu #320,d1
        c.w(0x3400)                           # move.w d0,d2
        c.w(0xE84A)                           # lsr.w #4,d2
        c.w(0xE74A)                           # lsl.w #3,d2
        c.w(0x48C2)                           # ext.l d2
        c.w(0xD282)                           # add.l d2,d1
        c.w(0xD2BC); c.l(PATTERN)             # add.l #PATTERN,d1
        c.w(0x2401)                           # move.l d1,d2
        c.w(0x4842)                           # swap d2
        c.w(0x13C2); c.l(0xFF8201)            # move.b d2,$ff8201 (clears the low byte)
        c.w(0x2401)                           # move.l d1,d2
        c.w(0xE04A)                           # lsr.w #8,d2
        c.w(0x13C2); c.l(0xFF8203)            # move.b d2,$ff8203
        c.w(0x13C1); c.l(0xFF820D)            # move.b d1,$ff820d
        c.w(0xC07C, 15)                       # and.w #15,d0
        c.w(0x13C0); c.l(0xFF8265)            # move.b d0,$ff8265: fine scroll
        c.w(0x7450)                           # moveq #80,d2: 160 words a line less 80 shown
        c.w(0x4A40)                           # tst.w d0
        c.bcc(0x6700, 'noprefetch')           # beq.s noprefetch
        c.w(0x5942)                           # subq.w #4,d2: the 4 words fetched ahead
        c.label('noprefetch')
        c.w(0x13C2); c.l(0xFF820F)            # move.b d2,$ff820f
        c.w(0x4CDF, 0x0007)                   # movem.l (sp)+,d0-d2
    else:
        c.w(0x52B9); c.l(VBLS)                # addq.l #1,VBLS
    c.w(0x4E73)                               # rte
    c.label('palette')
    for v in PALETTE:
        c.w(v)
    return c.resolve()


def boot_disk(kind, path):
    code = program(kind)
    sector = bytearray(512)
    sector[0:2] = b'\x60\x1C'                 # bra.s $1E
    sector[2:8] = b'SCROLL'
    sector[8:11] = b'\x12\x34\x56'
    sector[11:30] = struct.pack('<HBHBHHBHHHH', 512, 2, 1, 2, 112, 1440, 0xF9, 5, 9, 2, 0)
    assert len(code) <= 480, len(code)
    sector[30:30 + len(code)] = code
    total = sum(struct.unpack('>255H', bytes(sector[:510]))) & 0xFFFF
    sector[510:512] = struct.pack('>H', (0x1234 - total) & 0xFFFF)
    disk = bytearray(737280)
    disk[0:512] = sector
    # Empty FATs (media byte), so TOS reads it as a disk
    for fat in (1, 6):
        disk[fat * 512:fat * 512 + 3] = b'\xF9\xFF\xFF'
    open(path, 'wb').write(disk)
    print('%s: %d bytes of code' % (path, len(code)))


# ---- The check ----

def memory(kind):
    words = 400 * (160 if kind != 'hw' else 320) // 2
    mem = bytearray(words * 2 + 1024)
    v = SEED
    for i in range(words):
        struct.pack_into('>H', mem, 2 * i, v)
        v = (v + ADD) & 0xFFFF
    return mem


def rgb(c):
    """STE colour -> 8-bit RGB as the emulator's RGB565 then the host's PPM (bits repeated)"""
    def level(n):
        return ((n << 1) & 0xE) | ((n >> 3) & 1)
    r, g, b = level((c >> 8) & 15), level((c >> 4) & 15), level(c & 15)
    r5, g6, b5 = (r << 1) | (r >> 3), (g << 2) | (g >> 2), (b << 1) | (b >> 3)
    return (r5 << 3 | r5 >> 2, g6 << 2 | g6 >> 4, b5 << 3 | b5 >> 2)


def pixels(mem):
    """Low resolution pixels of memory read in order: group g (8 bytes, 4 planes) is 16 of them"""
    import numpy as np
    words = np.frombuffer(bytes(mem[:len(mem) // 8 * 8]), dtype='>u2').reshape(-1, 4)
    bits = 15 - np.arange(16)
    planes = (words[:, :, None] >> bits) & 1                 # group, plane, pixel
    return (planes * (1 << np.arange(4))[None, :, None]).sum(axis=1).reshape(-1)


def shot_indexes(path):
    import numpy as np
    w, h, px = read_ppm(path)
    if (w, h) != (320, 200):
        sys.exit('%s: %dx%d, not the 320 x 200 low resolution screen' % (path, w, h))
    a = np.frombuffer(px[:w * h * 3], dtype=np.uint8).reshape(h, w, 3).astype(np.int32)
    packed = a[:, :, 0] << 16 | a[:, :, 1] << 8 | a[:, :, 2]
    out = np.full((h, w), -1, dtype=np.int64)
    for i, c in enumerate(PALETTE):
        r, g, b = rgb(c)
        out[packed == (r << 16 | g << 8 | b)] = i
    return out


def expected(kind, flat, k):
    """The picture an STE shows: hw at position k (the shifter reads 21 groups a line with
    fine scroll, the line offset skipping the rest), cpu and blit after k steps"""
    import numpy as np
    cols = np.arange(320)
    if kind == 'hw':
        x, y = k % 320, k % 200
        start = 16 * ((y * 320 + (x >> 4) * 8) // 8) + (x & 15)
        return flat[start + np.arange(200)[:, None] * 640 + cols[None, :]]
    lines = (np.arange(200) + k) % 400
    return flat[lines[:, None] * 320 + cols[None, :]]


def read_ppm(path):
    data = open(path, 'rb').read()
    parts, pos = [], 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b'#':
            pos = data.index(b'\n', pos)
            continue
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(data[pos:end])
        pos = end
    w, h = int(parts[1]), int(parts[2])
    return w, h, data[pos + 1:]


def check(kind, path, frame=None):
    shot = shot_indexes(path)
    flat = pixels(memory(kind))
    span = 1600 if kind == 'hw' else 400       # hw: (x, y) repeats after lcm(320, 200)
    # cpu, blit: the bottom line is written after the scroll, and a picture taken at
    # the frame's end may catch it half copied: the scrolled 199 lines are compared
    rows = 200 if kind == 'hw' else 199
    best = None
    for k in range(span):
        bad = int((expected(kind, flat, k)[:rows] != shot[:rows]).sum())
        if best is None or bad < best[1]:
            best = (k, bad)
        if bad == 0:
            break
    k, bad = best
    what = 'step' if kind != 'hw' else 'position'
    if bad == 0:
        print('%s: %s %d exactly%s' % (path, what, k,
              '' if frame is None else ' (frame %s)' % frame))
        return True
    print('%s: no %s matches: the nearest, %d, has %d of %d pixels wrong' % (path, what, k, bad, rows * 320))
    return False


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'check':
        sys.exit(0 if check(sys.argv[2], sys.argv[3], sys.argv[4] if len(sys.argv) > 4 else None) else 1)
    if len(sys.argv) == 3 and sys.argv[1] in ('cpu', 'blit', 'hw'):
        boot_disk(sys.argv[1], sys.argv[2])
        sys.exit(0)
    sys.exit(__doc__)
