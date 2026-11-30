# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-6
are done (the last, a US TOS at 60 Hz, 2026-11-30), 7's borders and
colours within a line too; 7's rest and 8 come from the title survey
against Hatari (2026-11-30, `build/st-survey-2026-11-30/`, not in git).

## 7. Overscan: the rest

The borders (the GLUE line by line, the top and bottom borders, Timer B
at display enable's end, a bordered 416 x 276 picture) and colours
within a line (each palette write at its pixel) are done (2026-11-30;
CLAUDE.md, "The GLUE and the borders", "Colours within a line"). Left:

- Why: The Overscan Demos' pictures are still garbage here (Hatari: its
  flag picture at frame 2750); 60 Hz frames' top and bottom borders
  don't open (only 50 Hz's).
- Where: `video.c` (the GLUE's vertical decisions at 60 Hz); for The
  Overscan Demos, what it does first (its own sync, a line length the
  GLUE doesn't give yet?).
- How: the demo against Hatari as the video counter was found (CLAUDE.md,
  Testing: `ST_PCLOG`'s line and cycle against Hatari's `lock` at a
  breakpoint); `tools/vbprobe.py` with a 60 Hz frame for the borders.
- Check: its pictures against Hatari's AVI frames; vbprobe's sweeps.
  Medium: a day.

## 8. Titles that still fail

Each against Hatari with the host's `ST_PCLOG` (line and cycle) and
Hatari's `lock default` / `lock registers` breakpoints, as the video
counter was found (CLAUDE.md, Testing):

- Dark Side of the Spoon, Syntax Terror, Punish your Machine: past the
  video counter decode (its 384 reads Hatari's) they fail in the next
  stage, a protection with CHK/TAS/TRAPV traps (not the prefetch).
- Mindbomb: past its video counter decode, it ends in TOS's IKBD clock
  wait with the MFP's interrupts off.
- Just Musix 2 (STE): waits for a flag an interrupt never sets, Timer C
  stopped.
- Utopos: its program in an AUTO folder never starts here; Hatari runs
  it from the same disk.
- Froggies Over the Fence: at 60 Hz (a US TOS) its main menu, loaded at
  frame ~8300, runs wild (bus errors from $08C950); Hatari is in the menu
  at frame 8500 ($0C20E6). It reached the menu at 50 Hz.
- European Demos, Phaleon: crash early (PC $00048E, bus errors) and leave
  high resolution set; TOSEC's European Demos "[f for emulators]" may say
  why.
- Turrican II's crack intro: its text black, Hatari's
  white (the boot sector sets colours 0-3 black at frame 141 and nothing
  writes them after here), its top border closed at frame 1000 where
  Hatari's is open.

Medium: a day or so each, some may need item 7.
