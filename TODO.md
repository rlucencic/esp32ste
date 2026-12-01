# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-8
are done (the last, the titles the survey against Hatari found failing,
2026-11-30 to 2026-12-01, `build/st-survey-2026-11-30/`, not in git:
fixed, or the title's own at 60 Hz or on TOS 2.06 as in Hatari, CLAUDE.md
Open items; before it overscan, 2026-11-30).

## 9. A 50 Hz start (a PAL TOS's)

Why: both TOS images in `roms/` are US ones (os_conf's PAL bit clear), so
the ST starts at 60 Hz, as a US STE; most demos and many games are
European and expect a PAL machine's 50 Hz from power-on. With a TOS copy
whose os_conf says PAL (bit 0 of the header's word at $1C) Turrican II's
crack intro, Froggies Over the Fence's menu and Decade Demo's intro run
on the host, none of the survey's other titles ending worse (2026-12-01,
`build/st-survey-2026-11-30/host-pal50`).

How: a setup row like the Amiga's Video (PAL/NTSC), saved in NVS; at
each reset `tos_patch.c` sets or clears os_conf's bit 0 in the RAM copy
of the ROM (TOS 1.62 and 2.06; 2.06's CRC check is patched out already),
so TOS writes 50 Hz itself. Which is the default is the user's call (a
PAL STE's clock is emulated already). The web page's machine card shows
it.

Checked: the survey's titles on the host with each setting (Hatari's
reference with the same patched TOS), Turrican II, Froggies and Decade
Demo on the Tab5; GEMBench in both (the desktop's frame rate).

Small: an afternoon.
