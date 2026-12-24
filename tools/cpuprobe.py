#!/usr/bin/env python3
"""The 68000's speed as programs see it: a floppy whose AUTO program times
instructions in unrolled loops on TOS's 200 Hz clock, register work, RAM
and ROM accesses and the I/O chips, for comparing an emulator with a
reference (Hatari, cycle exact) or a real ST.

  cpuprobe.py make out.st        a 720 KB floppy, AUTO\\CPUPROBE.PRG
  cpuprobe.py show dump.bin [ref.bin]
                                 the cycles each instruction took (RAM from
                                 $78000: a whole-RAM dump, 256 bytes from
                                 there, or the floppy), beside a reference's

Each test runs about half a second with VBL masked (the MFP's interrupts
on: _hz_200 counts). A NOP takes 4 cycles on any 68000, so the NOP test
gives the clock the program saw (less the interrupts' share) and the
DBRA-only test the loop's own cost; the rest is in cycles an instruction.
When done the probe writes $600DF00D at $780FC, then the results to
A:\\CPURES.BIN, and loops (fdcprobe.py's Hatari breakpoint fits it).

MSTE=<value> (make): the program writes it to the Mega STE's $FF8E21
first (3: 16 MHz and the cache, 2: 16 MHz alone, 0: 8 MHz): its bus and
cache as a program sees them. The cycles are then in the clock the NOP
test saw (the cache's, or the bus's): compare the ticks too (`show`'s
last columns).
"""
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fdcprobe import Asm, mtool  # noqa: E402

RES = 0x78000
BUF = 0x79000
DONE = RES + 0xFC
MARK = 0x600DF00D
TARGET = 4000000            # cycles a test, about half a second
TIMER_A = 'Timer A interrupt, handler, rte'
HBL = 'HBL interrupt, rte'
LONG_NOP = 'nop (the interrupts\' baseline)'

# (what, body words, unroll, the 68000's own cycles, setup words): before
# each test d0 = d2 = 0, d1 = 0, d3 = $FFFF, a0 = a RAM buffer, a2 = the ROM,
# d6 = colour 0
TESTS = [
    ('dbra alone (loop)', [], 0, 10, []),
    ('nop', [0x4E71], 64, 4, []),
    ('exg d0,d1', [0xC141], 64, 6, []),
    ('add.l d0,d1', [0xD280], 64, 8, []),
    ('lsl.w #1,d1', [0xE349], 64, 8, []),
    ('lsl.l #1,d1', [0xE389], 64, 10, []),
    ('lsl.l #2,d1', [0xE589], 64, 12, []),
    ('asr.w #3,d1', [0xE641], 64, 12, []),
    ('move.w (a0),d1', [0x3210], 64, 8, []),
    ('move.w d1,(a0)', [0x3081], 64, 8, []),
    ('move.l (a0),d1', [0x2210], 64, 12, []),
    ('move.w 2(a0),d1', [0x3228, 0x0002], 32, 12, []),
    ('move.w 0(a0,d0.w),d1', [0x3230, 0x0000], 32, 14, []),
    ('lea 0(a0,d0.w),a1', [0x43F0, 0x0000], 32, 12, []),
    ('move.w 0(a0,d0.w),0(a0,d0.w)', [0x31B0, 0x0000, 0x0000], 16, 24, []),
    ('pea 0(a0,d0.w) + addq.l #4,sp', [0x4870, 0x0000, 0x588F], 16, 28, []),
    ('add.l -(a0),d1', [0xD2A0], 8, 16, [0x207C, 0x000F, 0x0000]),    # (a0 = $f0000)
    ('lsl.l d3,d1 (63)', [0xE7A9], 16, 134, []),
    # an immediate source (Musashi's table: 2 more for the word sizes too)
    ('add.w #1,d1', [0xD27C, 0x0001], 32, 8, []),
    ('sub.b #1,d1', [0x923C, 0x0001], 32, 8, []),
    ('and.w #$ffff,d1', [0xC27C, 0xFFFF], 32, 8, []),
    ('or.w #0,d1', [0x827C, 0x0000], 32, 8, []),
    ('add.l #1,d1', [0xD2BC, 0x0000, 0x0001], 32, 16, []),
    ('addq.w #1,a1', [0x5249], 64, 8, []),
    ('subq.w #1,a1', [0x5349], 64, 8, []),
    ('adda.w #2,a1', [0xD2FC, 0x0002], 32, 12, []),
    ('suba.l #2,a1', [0x93FC, 0x0000, 0x0002], 32, 16, []),
    ('move.w (a2),d1 (ROM)', [0x3212], 64, 8, []),
    ('movem.l (a0),d1/a1/a3/a4', [0x4CD0, 0x1A02], 16, 44, []),
    ('bra.w to the next', [0x6000, 0x0002], 32, 10, []),
    ('mulu d2,d1 (0)', [0xC2C2], 16, 38, []),
    ('mulu d3,d1 ($FFFF)', [0xC2C3], 16, 70, []),
    ('divu d3,d1 (0 / $FFFF)', [0x82C3], 8, 140, [0x7200]),
    ('divs d3,d1 (0 / -1)', [0x83C3], 8, 158, [0x7200]),
    # move.l a3,d1 (4) before each: the same operands every time
    ('move.l a3,d1 + divu d3,d1 (100000 / 7)', [0x220B, 0x82C3], 8, 144,
     [0x267C, 0x0001, 0x86A0, 0x263C, 0x0000, 0x0007]),
    ('move.l a3,d1 + divs d3,d1 (-100000 / 7)', [0x220B, 0x83C3], 8, 162,
     [0x267C, 0xFFFE, 0x7960, 0x263C, 0x0000, 0x0007]),
    ('move.l a3,d1 + divs d3,d1 (100000 / 1)', [0x220B, 0x83C3], 8, 162,
     [0x267C, 0x0001, 0x86A0, 0x263C, 0x0000, 0x0001]),
    ('trap #15 + rte', [0x4E4F], 8, 54, []),
    ('move.b $fa01.w,d1 (MFP)', [0x1238, 0xFA01], 16, 12, []),
    ('move.b $8800.w,d1 (YM)', [0x1238, 0x8800], 16, 12, []),
    ('move.b d2,$8800.w (YM select)', [0x11C2, 0x8800], 16, 12, []),
    # the YM's accesses in a row (a4 = $ff8800; d2 = 0: register 0 set to 0):
    # music players' move.l and movep.l
    ('move.w d2,(a4) (YM)', [0x3882], 16, 8, [0x49F8, 0x8800]),
    ('move.l d2,(a4) (YM, 2 words)', [0x2882], 16, 12, [0x49F8, 0x8800]),
    ('movep.w d2,0(a4) (YM, 2 bytes)', [0x058C, 0x0000], 16, 16, [0x49F8, 0x8800]),
    ('movep.l d2,0(a4) (YM, 4 bytes)', [0x05CC, 0x0000], 16, 24, [0x49F8, 0x8800]),
    ('movep.l 0(a4),d1 (YM, 4 bytes)', [0x034C, 0x0000], 16, 24, [0x49F8, 0x8800]),
    ('movep.l 1(a4),d1 (MFP, 4 bytes)', [0x034C, 0x0001], 16, 24, [0x49F8, 0xFA00]),
    ('move.b $fc00.w,d1 (ACIA)', [0x1238, 0xFC00], 16, 12, []),
    ('move.b $8209.w,d1 (video counter)', [0x1238, 0x8209], 16, 12, []),
    ('move.w $8240.w,d1 (palette)', [0x3238, 0x8240], 16, 12, []),
    ('move.w d6,$8240.w (palette)', [0x31C6, 0x8240], 16, 12, []),
    ('move.w $8606.w,d1 (DMA status)', [0x3238, 0x8606], 16, 12, []),
    ('move.w $8604.w,d1 (FDC status)', [0x3238, 0x8604], 16, 12, []),
    ('move.w $8a00.w,d1 (blitter)', [0x3238, 0x8A00], 16, 12, []),
    ('move.b $8901.w,d1 (DMA sound)', [0x1238, 0x8901], 16, 12, []),
    # nop ten times as long, then again with MFP Timer A interrupting at 9600 Hz (its handler
    # move.b #$df,$fffffa0f.w / rte): the cycles an interrupt takes
    (LONG_NOP, [0x4E71], 64, 4, []),
    (TIMER_A, [0x4E71], 64, 4,
     [0x11FC, 0x0040, 0xFA1F,               # move.b #64,TADR
      0x11FC, 0x0001, 0xFA19,               # move.b #1,TACR: delay, /4
      0x08F8, 0x0005, 0xFA07, 0x08F8, 0x0005, 0xFA13]),   # bset #5,IERA/IMRA
    # and with HBL (every line) and VBL taken by a bare rte
    (HBL, [0x4E71], 64, 4, []),
]
# KIND=pairs (make and show alike): two instructions in a row, the first
# ending with an odd 2-cycle internal stretch (EXG, CMP.L, a shift, MULU),
# the second starting with one (a taken branch, an index or predecrement
# source), which a 68000 runs back to back: one bus slot less than each
# rounded alone. And their controls (no internal start, or an even one).
# a6 = $f0000 for the predecrement rows; a3 = 0 for cmpa's bne
PAIRS = TESTS[:2] + [
    ('nop + bra.w (control)', [0x4E71, 0x6000, 0x0002], 32, 14, []),
    ('exg d2,d3 + bra.w', [0xC543, 0x6000, 0x0002], 32, 16, []),
    ('cmp.l d0,d1 + beq.w (taken)', [0xB280, 0x6700, 0x0002], 32, 16, []),
    ('cmpa.l a2,a3 + bne.w (taken)', [0xB7CA, 0x6600, 0x0002], 32, 16, [0x97CB]),
    ('cmp.l d0,d1 + bne.s + nop (not taken)', [0xB280, 0x6602, 0x4E71], 32, 18, []),
    ('cmp.l d0,d1 + bne.w (not taken)', [0xB280, 0x6600, 0x0002], 32, 18, []),
    ('btst #0,d1 + beq.w (taken)', [0x0801, 0x0000, 0x6700, 0x0002], 32, 20, []),
    ('lsl.w #8,d1 + bra.w', [0xE149, 0x6000, 0x0002], 32, 32, []),
    ('mulu d2,d1 (0) + bra.w', [0xC2C2, 0x6000, 0x0002], 16, 48, []),
    ('add.l (a0),d1 + bra.w', [0xD290, 0x6000, 0x0002], 32, 24, []),
    ('exg d2,d3 + dbra d6 (taken)', [0xC543, 0x51CE, 0x0002], 32, 16, []),
    ('exg d2,d3 + move.w 0(a0,d0.w),d1', [0xC543, 0x3230, 0x0000], 32, 20, []),
    ('exg d2,d3 + lea 0(a0,d0.w),a1', [0xC543, 0x43F0, 0x0000], 32, 18, []),
    ('exg d2,d3 + move.w d1,0(a0,d0.w)', [0xC543, 0x3181, 0x0000], 32, 20, []),
    ('exg d2,d3 + jmp 2(pc,d0.w)', [0xC543, 0x4EFB, 0x0002], 32, 20, []),
    ('exg d2,d3 + move.w 2(a0),d1 (control)', [0xC543, 0x3228, 0x0002], 32, 18, []),
    ('exg d2,d3 + add.w -(a6),d1', [0xC543, 0xD266], 32, 16, [0x2C7C, 0x000F, 0x0000]),
    ('add.l -(a6),d1 + nop', [0xD2A6, 0x4E71], 32, 20, [0x2C7C, 0x000F, 0x0000]),
    ('add.l -(a6),d1 + bra.w', [0xD2A6, 0x6000, 0x0002], 32, 26, [0x2C7C, 0x000F, 0x0000]),
    ('lsl.w #8,d1 + move.w 0(a0,d0.w),d1', [0xE149, 0x3230, 0x0000], 32, 36, []),
    ('cmp.w d0,d1 + beq.w (control)', [0xB240, 0x6700, 0x0002], 32, 14, []),
    # the other starts: through a displacement, a counter run out, predecrement
    ('exg d2,d3 + jmp 2(pc)', [0xC543, 0x4EFA, 0x0002], 32, 16, []),
    ('exg d2,d3 + bsr.w + addq.l #4,sp', [0xC543, 0x6100, 0x0002, 0x588F], 16, 32, []),
    ('exg d2,d3 + jsr 2(pc) + addq.l #4,sp', [0xC543, 0x4EBA, 0x0002, 0x588F], 16, 32, []),
    ('moveq #0,d6 + exg + dbra d6 (run out)', [0x7C00, 0xC543, 0x51CE, 0x0002], 32, 24, []),
    ('exg d2,d3 + tst.w -(a6)', [0xC543, 0x4A66], 32, 16, [0x2C7C, 0x000F, 0x0000]),
    ('exg d2,d3 + move.w -(a6),d1', [0xC543, 0x3226], 32, 16, [0x2C7C, 0x000F, 0x0000]),
    # the other ends: a result in a register
    ('clr.l d1 + bra.w', [0x4281, 0x6000, 0x0002], 32, 16, []),
    ('neg.l d1 + bra.w', [0x4481, 0x6000, 0x0002], 32, 16, []),
    ('move sr,d1 + bra.w', [0x40C1, 0x6000, 0x0002], 32, 16, []),
    ('st d1 + bra.w', [0x50C1, 0x6000, 0x0002], 32, 16, []),
    ('abcd d0,d1 + bra.w', [0xC300, 0x6000, 0x0002], 32, 16, []),
    ('cmpi.l #0,d1 + bra.w', [0x0C81, 0x0000, 0x0000, 0x6000, 0x0002], 32, 24, []),
    ('andi.l #-1,d1 + bra.w', [0x0281, 0xFFFF, 0xFFFF, 0x6000, 0x0002], 32, 24, []),
    ('asr.w #2,d1 + bra.w', [0xE441, 0x6000, 0x0002], 32, 20, []),
    ('chk d2,d1 + bra.w', [0x4382, 0x6000, 0x0002], 32, 20, []),
    ('move.l a3,d1 + divu d3,d1 (100000 / 7) + bra.w', [0x220B, 0x82C3, 0x6000, 0x0002], 8, 132,
     [0x267C, 0x0001, 0x86A0, 0x263C, 0x0000, 0x0007]),
    ('add.l d0,d1 + bra.w (control)', [0xD280, 0x6000, 0x0002], 32, 18, []),
    ('lsl.w #1,d1 + bra.w (control)', [0xE349, 0x6000, 0x0002], 32, 18, []),
    ('add.l (a0),d1 + nop (control)', [0xD290, 0x4E71], 32, 18, []),
    ('swap d1 + bra.w (control)', [0x4841, 0x6000, 0x0002], 32, 14, []),
]
# KIND=pairs2: more instructions ending with internal steps, and controls
PAIRS2 = TESTS[:2] + [
    ('btst d0,d1 + beq.w', [0x0101, 0x6700, 0x0002], 32, 16, []),
    ('bclr #1,d1 + bra.w', [0x0881, 0x0001, 0x6000, 0x0002], 32, 24, []),
    ('bclr d0,d1 + bra.w', [0x0181, 0x6000, 0x0002], 32, 20, []),
    ('bset d0,d1 + bra.w', [0x01C1, 0x6000, 0x0002], 32, 18, []),
    ('muls d2,d1 (0) + bra.w', [0xC3C2, 0x6000, 0x0002], 16, 48, []),
    ('ror.w #2,d1 + bra.w', [0xE459, 0x6000, 0x0002], 32, 20, []),
    ('lsl.l #1,d1 + bra.w', [0xE389, 0x6000, 0x0002], 32, 20, []),
    ('asl.w d0,d1 (0) + bra.w', [0xE161, 0x6000, 0x0002], 32, 16, []),
    ('not.l d1 + bra.w', [0x4681, 0x6000, 0x0002], 32, 16, []),
    ('nbcd d1 + bra.w', [0x4801, 0x6000, 0x0002], 32, 16, []),
    ('cmp.l (a0),d1 + bra.w', [0xB290, 0x6000, 0x0002], 32, 24, []),
    ('cmpa.l (a0),a1 + bra.w', [0xB3D0, 0x6000, 0x0002], 32, 24, []),
    ('adda.l (a0),a1 + bra.w', [0xD3D0, 0x6000, 0x0002], 32, 24, []),
    ('sub.l d0,d1 + bra.w (control)', [0x9280, 0x6000, 0x0002], 32, 18, []),
    ('adda.l a0,a1 + bra.w (control)', [0xD3C8, 0x6000, 0x0002], 32, 18, []),
    ('ori.l #0,d1 + bra.w (control)', [0x0081, 0x0000, 0x0000, 0x6000, 0x0002], 32, 26, []),
    ('move.l d0,d1 + bra.w (control)', [0x2200, 0x6000, 0x0002], 32, 14, []),
    ('sf d1 + bra.w (control)', [0x51C1, 0x6000, 0x0002], 32, 14, []),
    ('addq.l #1,d1 + bra.w (control)', [0x5281, 0x6000, 0x0002], 32, 18, []),
    ('eor.l d0,d1 + bra.w (control)', [0xB181, 0x6000, 0x0002], 32, 18, []),
    ('bset d3,d1 (bit 31) + bra.w', [0x07C1, 0x6000, 0x0002], 32, 18, []),
    ('bclr #17,d1 + bra.w', [0x0881, 0x0011, 0x6000, 0x0002], 32, 24, []),
    ('bchg d0,d1 + nop', [0x0141, 0x4E71], 32, 10, []),
    ('bclr d0,d1 + nop', [0x0181, 0x4E71], 32, 12, []),
    ('add.l d0,d1 (control)', [0xD280], 64, 8, []),
    ('adda.l a0,a1 (control)', [0xD3C8], 64, 8, []),
]
if os.environ.get('KIND') == 'pairs':
    TESTS = PAIRS
elif os.environ.get('KIND') == 'pairs2':
    TESTS = PAIRS2
TIMER_A_STOP = [0x4238, 0xFA19, 0x08B8, 0x0005, 0xFA07, 0x08B8, 0x0005, 0xFA13]
TIMER_A_HZ = 2457600 / 4 / 64
HBL_HZ = 8016000 / 512             # (PAL lines a second, within 0.1%)
IRQ = {TIMER_A: (TIMER_A_HZ, 80), HBL: (HBL_HZ, 64)}     # (rate, a 68000's cycles)
assert 4 * len(TESTS) <= 0xF0


def sizes(unroll, cycles, what=''):
    """(inner, outer) loop counts for about TARGET cycles (ten times that
    for an interrupt's: its share is a difference of two times)"""
    per = unroll * ((cycles + 3) & ~3) + 12
    total = max(1, TARGET * (10 if what in IRQ or what == LONG_NOP else 1) // per)
    outer = (total + 64999) // 65000
    return total // outer, outer


def program():
    a = Asm()
    w = a.w
    w(0x42A7, 0x3F3C, 0x0020, 0x4E41, 0x5C8F)   # Super(0)
    if os.environ.get('MSTE') is not None:
        w(0x11FC, int(os.environ['MSTE'], 0) & 0xFF, 0x8E21)    # move.b #MSTE,$ff8e21.w
    w(0x4BF9); a.l(RES)                     # lea RES,a5
    w(0x41F9); a.l(BUF)                     # lea BUF,a0
    w(0x45F9); a.l(0xE00000)                # lea $e00000,a2
    a.pea_pc('rte'); w(0x21DF, 0x00BC)      # move.l (sp)+,$bc.w: trap #15
    a.pea_pc('ta'); w(0x21DF, 0x0134)       # move.l (sp)+,$134.w: Timer A
    w(0x3C38, 0x8240)                       # move.w $8240.w,d6
    w(0x46FC, 0x2500)                       # move.w #$2500,sr: VBL masked
    for i, (what, body, unroll, cycles, setup) in enumerate(TESTS):
        inner, outer = sizes(unroll, cycles, what)
        w(0x7000, 0x7200, 0x7400)           # moveq #0,d0/d1/d2
        w(0x41F9); a.l(BUF)                 # lea BUF,a0
        w(0x263C); a.l(0xFFFF)              # move.l #$ffff,d3
        w(*setup)
        if what == HBL:                     # TOS's HBL and VBL vectors kept at RES+$F0
            w(0x23F8, 0x0068); a.l(RES + 0xF0)
            w(0x23F8, 0x0070); a.l(RES + 0xF4)
            a.pea_pc('rte'); w(0x21DF, 0x0068)
            a.pea_pc('rte'); w(0x21DF, 0x0070)
            w(0x46FC, 0x2100)               # move.w #$2100,sr
        a.bsr('sync')
        w(0x383C, outer - 1)                # move.w #outer-1,d4
        a.label('o%d' % i)
        w(0x3E3C, inner - 1)                # move.w #inner-1,d7
        a.label('i%d' % i)
        for _ in range(unroll):
            w(*body)
        a.branch(0x51CF, 'i%d' % i)         # dbra d7
        a.branch(0x51CC, 'o%d' % i)         # dbra d4
        a.bsr('store')
        if what == TIMER_A:
            w(*TIMER_A_STOP)
        if what == HBL:
            w(0x46FC, 0x2500)
            w(0x21F9); a.l(RES + 0xF0); w(0x0068)
            w(0x21F9); a.l(RES + 0xF4); w(0x0070)
    w(0x46FC, 0x2300)                       # move.w #$2300,sr
    w(0x23FC); a.l(MARK); a.l(DONE)
    w(0x4267); a.pea_pc('name'); w(0x3F3C, 0x003C, 0x4E41, 0x508F)   # Fcreate
    w(0x3E00)                               # move.w d0,d7
    w(0x4879); a.l(RES)
    w(0x2F3C); a.l(0x100)
    w(0x3F07, 0x3F3C, 0x0040, 0x4E41, 0x4FEF, 0x000C)   # Fwrite
    w(0x3F07, 0x3F3C, 0x003E, 0x4E41, 0x588F)           # Fclose
    a.label('done'); a.branch(0x6000, 'done')
    a.label('sync')                         # d5: _hz_200 just after it moved
    w(0x2A38, 0x04BA)
    a.label('s1'); w(0xBAB8, 0x04BA); a.branch(0x6700, 's1')
    w(0x2A38, 0x04BA, 0x4E75)
    a.label('store')
    w(0x2038, 0x04BA, 0x9085, 0x2AC0, 0x4E75)
    a.label('rte'); w(0x4E73)
    a.label('ta'); w(0x11FC, 0x00DF, 0xFA0F, 0x4E73)
    a.label('name')
    w(*struct.unpack('>8H', b'A:\\CPURES.BIN\0\0\0'))
    text = a.text()
    return struct.pack('>HIIIIIIH', 0x601A, len(text), 0, 0, 0, 0, 0, 0) + text + b'\0\0\0\0'


def make(out):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    with tempfile.TemporaryDirectory() as d:
        prg = os.path.join(d, 'CPUPROBE.PRG')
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
        raw = subprocess.run([mtool('mcopy'), '-i', path, '::CPURES.BIN', '-'], check=True, env=env,
                             capture_output=True).stdout
    elif len(raw) > RES:
        raw = raw[RES:RES + 256]
    if struct.unpack_from('>I', raw, DONE - RES)[0] != MARK:
        sys.exit('%s: the probe didn\'t finish' % path)
    return struct.unpack_from('>%dI' % len(TESTS), raw, 0)


def cycles(ticks):
    """Each test's cycles an instruction (the loop's for the first), and the
    clock the program saw in MHz"""
    loops = [sizes(u, c, what) for what, _, u, c, _ in TESTS]
    t_dbra, t_nop = ticks[0] * 0.005, ticks[1] * 0.005
    n0 = loops[0][0] * loops[0][1]
    n1 = loops[1][0] * loops[1][1]
    # n1 (4 x 64 + D) / f = t_nop, n0 D / f = t_dbra
    d = 256 * n1 * t_dbra / (n0 * t_nop - n1 * t_dbra)
    f = n0 * d / t_dbra
    out = [d]
    for (what, body, unroll, c, _), (inner, outer), t in zip(TESTS[1:], loops[1:], ticks[1:]):
        if what in IRQ:                     # the time over the nop test's
            t_nop = ticks[[x[0] for x in TESTS].index(LONG_NOP)]
            out.append((t - t_nop) * 0.005 * f / (IRQ[what][0] * t * 0.005))
        else:
            out.append((f * t * 0.005 / (inner * outer) - d) / unroll)
    return out, f / 1e6


def show(path, ref=None):
    ticks = results(path)
    mine, f = cycles(ticks)
    rticks = results(ref) if ref else None
    theirs, rf = cycles(rticks) if ref else (None, None)
    print('%-36s %6s %8s %7s %8s %7s %7s' % ('', '68000', 'cycles', 'ref', 'ref/this' if ref else '',
                                            'ticks', 'ref' if ref else ''))
    for i, (what, _, _, c, _) in enumerate(TESTS):
        line = '%-36s %6s %8.1f' % (what, IRQ[what][1] if what in IRQ else c, mine[i])
        line += ' %7.1f %8.2f' % (theirs[i], theirs[i] / mine[i]) if ref else ' ' * 17
        line += ' %7d' % ticks[i] + (' %7d' % rticks[i] if ref else '')
        print(line)
    print('%-36s %6s %8.3f %7s' % ('clock seen (MHz)', '', f, '%.3f' % rf if ref else ''))


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show':
        show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
