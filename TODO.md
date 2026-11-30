# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-6
are done (the last, a US TOS at 60 Hz, 2026-11-30), 7's borders too; 7's
rest and 8 come from the title survey against Hatari (2026-11-30, `build/st-survey-2026-11-30/`,
not in git).

## 7. Overscan: colours within a line, the rest

The borders themselves are done (2026-11-30: the GLUE line by line, the
top and bottom borders, Timer B at display enable's end, a bordered
416 x 276 picture; CLAUDE.md, "The GLUE and the borders"). Left:

- Why: colours changed within a line show as one colour a line (taken
  at Timer B's event): Spectrum 512 pictures, colour bars across the
  borders, The Overscan Demos' pictures (still garbage here; they may need
  more than colours).
- Where: `video.c`'s palette writes (record each with its cycle, as the
  Amiga's line records do), the renderer (a colour change at its pixel).
- How: a line's palette writes with their bus cycles (the pixel: cycle -
  display enable's start, a pixel a cycle in low resolution); the line's
  record keeps them; the renderer applies them where they fall. Also 60 Hz
  frames' top and bottom borders (only 50 Hz's open now).
- Check: a probe that writes colours at known cycles, pictures against
  Hatari's (its AVI frames); the Tab5's core 0 with many changes a line.
  Medium: a day or two.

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
- Ooh Crickey Wot a Scorcher: its title picture's data is sheared in
  memory (a normal 160-byte screen): its unpacker goes wrong earlier.

Medium: a day or so each, some may need item 7.
