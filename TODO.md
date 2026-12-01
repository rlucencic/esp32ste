# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-14
are done (the last, 14, Decade Demo's intro, 2026-12-01: as Hatari's pixel
for pixel at 50 Hz, black in both at 60 Hz; its frame-by-frame black had
gone with the commits after 2026-11-30; CLAUDE.md, the 50 Hz start; 13,
The Overscan Demos' sheared frames, 2026-12-01:
the MFP's interrupt 7 cycles after the count, not 8, and Timer B's
event-count step seen by a read whose data comes after it; 9.4-10.5% of
its frames over the E clock's five power-on phases against Hatari's
9.0-9.5%, the probes that took it apart in `tools/tbprobe.py`; CLAUDE.md
"The MFP's timers", Testing "The borders", Lessons; 12, .MSA images written back, 2026-12-01: the ST's
writes into the unpacked copy, the MSA packed again a second after the
drive's last write, only the tracks written; CLAUDE.md "Floppies",
Testing ".MSA written back"; 11, Pasti (.STX) images, 2026-12-01: the track view,
the WD1772's search, progressive DMA, the side file for writes, the
68000's two-word prefetch; 45 protected titles as in Hatari but
Operation Wolf, which starts in neither, `build/stx-2026-12-01/`, not in
git; CLAUDE.md "Floppies", Testing "Pasti images"; 10, the titles that
differed from Hatari at 50 Hz: Grotesque, DMA sound's GPIP 7 pulse and
the blitter's source reads, and Sleepwalker, the HBL acknowledge,
2026-12-01; 9, a 50 Hz start: the Video row, 2026-12-01; 8, the titles
the survey against Hatari found failing, 2026-11-30 to 2026-12-01,
`build/st-survey-2026-11-30/`, not in git: fixed, or the title's own at
60 Hz or on TOS 2.06 as in Hatari, CLAUDE.md Open items; before it
overscan, 2026-11-30).

No item is open: the next work comes from CLAUDE.md's Open items. Done
besides: formatting on Pasti images (2026-12-01: the track as written,
in the side file; CLAUDE.md "Floppies", Testing "Pasti tracks
formatted"), the wider Pasti survey (three more passes, 400 disks in
all: CLAUDE.md Testing "Pasti images"; the last found a halted 68000
running on, fixed in esp32emu's Musashi) and the MaTouch with the
prefetch (49-51% against 59-61% on the TOS 2.06 high-resolution
desktop: CLAUDE.md, "The 68000's prefetch").
