# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items".

4. **The 68000's speed against Hatari's.** Medium. Found comparing the
   floppy (2026-11-29): the Highly Side demo's unpacking ran ~25% faster
   here than in Hatari (its parts 248 frames apart against 309), and
   GEMBench says 107% of an STE at 8 MHz. Hatari models the ST's bus
   (cycles rounded to 4, the shifter's wait states); ours may not.
   Compare with `tools/fdcprobe.py`-style probes (a loop's time on the
   200 Hz clock, from RAM and through the bus) in both, find what's
   missing, check GEMBench and the titles' pictures after.
