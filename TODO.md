# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-6
are done (the last, a US TOS at 60 Hz, 2026-11-30), 7's borders,
colours within a line and the MFP's timers too; 7's rest and 8 come from
the title survey against Hatari (2026-11-30, `build/st-survey-2026-11-30/`,
not in git).

## 7. Overscan: the rest

The borders (the GLUE line by line, the top and bottom borders, Timer B
at display enable's end, a bordered 416 x 276 picture), colours within a
line (each palette write at its pixel) and the MFP's timers to the cycle
(The Overscan Demos' full screen) are done (2026-11-30; CLAUDE.md, "The
GLUE and the borders", "Colours within a line", "The MFP's timers").
Left:

- Why: 60 Hz frames' top and bottom borders don't open (only 50 Hz's).
  The Overscan Demos shear 28% of their frames here, 8% in Hatari: the
  frames whose line-34 50 Hz write comes at cycle 32, which follows the
  Timer B interrupt's latency over its main loop's ACIA poll (E clock).
- Where: `video.c` (the GLUE's vertical decisions at 60 Hz); for the
  demo, the E clock's phase against the frame (`st.e_phase`, which starts
  at 0 at power-on) and the 68000's interrupt sampling during an E-clock
  wait.
- How: `tools/vbprobe.py` with a 60 Hz frame for the borders; for the
  demo, the write's cycle frame by frame against Hatari's (CLAUDE.md,
  Testing, "The MFP's timers"; a breakpoint's cycle may be 4 late, see
  Lessons), and a probe that times an interrupt over an ACIA poll.
- Check: vbprobe's sweeps; the demo's sheared frames' share.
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
