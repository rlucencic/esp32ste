# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items".

3. **Compare 8 MHz floppy timing with a real loader.** Medium. Use a title with
   a repeatable disk-loading checkpoint to compare step, sector and index
   timing in `components/atari_st/fdc.c`. Keep GEMBench and AHDI boot as
   controls and check that the 16 MHz option preserves the peripherals’ timing.
