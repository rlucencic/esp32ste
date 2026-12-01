# esp32ste: to do

In order: "what's next" is the first item here. Each one says why, where,
how, how it's checked, and roughly how big it is. Done items leave this
list (what they taught goes into CLAUDE.md); the others keep their
numbers. Smaller open points are in CLAUDE.md, "Open items". Items 1-10
are done (the last, 10, the titles that differed from Hatari at 50 Hz:
Grotesque, DMA sound's GPIP 7 pulse and the blitter's source reads, and
Sleepwalker, the HBL acknowledge, 2026-12-01; 9, a 50 Hz start: the
Video row, 2026-12-01; 8, the titles the survey against Hatari found
failing, 2026-11-30 to 2026-12-01, `build/st-survey-2026-11-30/`, not in
git: fixed, or the title's own at 60 Hz or on TOS 2.06 as in Hatari,
CLAUDE.md Open items; before it overscan, 2026-11-30).

## 11. Pasti (.STX) floppy images

**Why**: the user's TOSEC set has 1442 game disks as Pasti images
("Atari ST - Games - [STX]"), most of them originals with their copy
protection: none of them runs here (CLAUDE.md's first open item).
`tools/stx.py scan` over that set (2026-12-01): 894 revision 2, 471
revision 0; track images in 1208, fuzzy sectors in 285, data CRC errors
in 638, ID CRC errors 47, sectors with no data 68, duplicate IDs 18,
sizes 128-1024, read times in 1130, intra-sector bit widths in 63 (53
with timing records, 10 revision 0's Macrodos table); up to 71 sectors
and 45 KB a track record.

**How**: `floppy.c` reads an STX's track records from the file as the
head reaches them (one record's buffer a drive: the MaTouch's PSRAM
can't hold whole images) and gives the controller a track as Pasti
recorded it: each ID with its position, flags, read time, its data with
fuzzy bits, the track image; an .ST's tracks the same, made up as TOS
formats them (the positions `fdc.c` has now). `fdc.c` searches a
track's IDs in the order they pass the head (the WD1772's rules from
its datasheet: track and sector compared, an ID's CRC error sets CRC and
the search goes on, an ID without its data mark searched again, five
index pulses), the data field's time from the read time, CRC and record
type into the status, read address the next ID, read track the track
image. STX images always at real speed, write-protected. The .ST
titles must stay as they are (the surveys' pictures, `fdcprobe.py`).
Then the bit width tracks (Macrodos/Speedlock): the DMA's address moving
through the sector by the timing values, if the titles that have them
look at it.

**Check**: the STX set's protected titles on the host against Hatari
2.6.1 (which reads STX), by protection; the .ST surveys unchanged; a few
on the Tab5. **Size**: several days.
