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
Hatari's too: CLAUDE.md, Open items) and Just Musix 2 (the STE's
writable video counter); Froggies Over the Fence's menu at 60 Hz is the
demo's (Hatari's faults alike: CLAUDE.md, Open items). Left:

- Turrican II's crack intro: its text black, Hatari's white, its top
  border shut. Its VBL handler is the full screen (about 290 lines from
  line 0, a fade-in in the main loop between frames). Its first frame is
  60 Hz (the survey's US TOS; 263 lines), so the handler runs into the
  next frame, starts ~15 lines late from then on and never catches up:
  the main loop never runs its fade, the borders stay shut. Hatari's runs
  into the next frame too but catches up there, because its line 0 is 224
  cycles long: the handler writes high resolution around cycle 64, where
  Hatari's VBL event falls (`lenprobe.py hpulse50`: 224 for some cycles,
  not others; not modelled). The rest of the frame now matches Hatari to
  the cycle (2026-12-01: the frame's lines and line 0's length decided at
  line 0's cycle 64, the counter after a 50 Hz write in a 60 Hz frame).
  With a 50 Hz TOS its first frame would be 50 Hz: not tried (no PAL TOS
  1.62 image here).

Medium: a day or so each.
