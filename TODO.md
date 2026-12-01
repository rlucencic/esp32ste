# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-7
are done (the last, overscan: the GLUE line by line, the borders of 50
and 60 Hz frames, colours within a line, the MFP's timers to the cycle,
2026-11-30; lines of 512 cycles in a 60 Hz frame since too; The Overscan
Demos' 11% sheared frames against Hatari's 8% are in CLAUDE.md, Open
items); 8 comes from the title survey against Hatari
(2026-11-30, `build/st-survey-2026-11-30/`, not in git).

## 8. Titles that still fail

Each against Hatari with the host's `ST_PCLOG` (line and cycle),
`ST_TRACE` (each instruction's line and cycle) and Hatari's `lock
default` / `lock registers` breakpoints or `trace cpu_disasm`, as the
video counter and ULM's loaders were found (CLAUDE.md, Testing). Done on
2026-11-30: Utopos (the MMU's I/O block), European Demos (the bus error
frame, trace after a trap, the cartridge port), Phaleon (VBL 64 cycles
into line 0), Delirious 4, and ULM's Dark Side of the Spoon, Syntax
Terror and Punish your Machine (lines' lengths, the bus error frame's
address and flags, the YM's wait, ADDQ.W #n,An); on 2026-12-01 Mindbomb
(pairing, the trace exception's slots, Timer B on line 309: its intro and
menu as Hatari's; Prince of Persia's halt on TOS 2.06 is the game's,
Hatari's too: CLAUDE.md, Open items). Left:

- Just Musix 2 (STE): waits for a flag an interrupt never sets, Timer C
  stopped.
- Froggies Over the Fence: at 60 Hz (a US TOS) its main menu, loaded at
  frame ~8300, goes wrong (bus errors; black at frame 9000 since
  2026-11-30); Hatari is in the menu at frame 8500 ($0C20E6). It reached
  the menu at 50 Hz.
- Turrican II's crack intro: its text black, Hatari's
  white (the boot sector sets colours 0-3 black at frame 141 and nothing
  writes them after here), its top border closed at frame 1000 where
  Hatari's is open.

Medium: a day or so each.
