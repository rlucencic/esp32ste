# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items".

5. **The blitter's time against a real STE's.** Small to medium. Found
   with GEMBench like for like (2026-11-29, TOS 2.06, medium, blitter
   on): every test within 3% of its reference STE but Blitting 107% and
   VDI Scroll 106%. `blitter.c` runs a blit whole and charges 4 cycles a
   bus access, as in HOG mode; TOS's VDI blits in the shared mode, where
   the blitter and the 68000 take turns of 64 bus cycles and the 68000
   restarts it (BUSY set again), so a real one takes longer. Time a few
   blits in both modes with a `tools/cpuprobe.py`-style probe in Hatari
   (its blitter is timed per access) and here, charge what's missing,
   check GEMBench's two tests and the blitter boot disk
   (`tools/scrollboot.py blit`) after.
