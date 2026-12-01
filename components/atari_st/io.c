/*
 * STE I/O area $FF8000-$FFFFFF. Unmapped addresses raise a bus error, which
 * TOS relies on to detect what hardware is present (Mega STE cache/VME,
 * RTC, ...).
 */
#include "st_internal.h"

static bool in_range(uint32_t a, uint32_t start, uint32_t end)
{
    return a >= start && a <= end;
}

void st_io_reset(void)
{
    mfp_reset();
    audio_reset();
    blitter_reset();
    video_reset();
    fdc_reset();
    psg_reset();
    acia_reset();
    st_update_irq();
}

/* The 68000's wait states in the I/O area, an access (a word one included):
 * the MFP and the DMA chip's floppy/hard disk register 4 more cycles; the
 * YM2149 1, the instruction then rounded to whole bus slots, so 4 more an
 * instruction up to four accesses (move.l 16, movep.l 28: ULM's music
 * players fit their line so; until 2026-11-30 4 an access, and Dark Side
 * of the Spoon's overscan lines ran 16 cycles long); the ACIAs, 6800-style,
 * 6 and then to the E clock's next edge (6-15). The video, palette, DMA
 * sound and blitter registers none. Hatari's, measured with
 * tools/cpuprobe.py
 */
void st_io_wait(uint32_t a)
{
    if (!st.cpu_running) {
        return;
    }
    if (in_range(a, 0xFFFC00, 0xFFFC07)) {
        st_cpu_wait(st_e_wait(6));
    } else if (in_range(a, 0xFF8800, 0xFF88FF)) {
        st_cpu_wait(1);
    } else if (in_range(a, 0xFFFA00, 0xFFFA3F) || in_range(a, 0xFF8604, 0xFF8605)) {
        st_cpu_wait(4);
    }
}

uint8_t st_io_read8(uint32_t a)
{
    /* The MMU's block answers in full, $ff without a register (as Hatari's
     * STE: tools/ioprobe.py; Utopos reads $ff8007, the Falcon's, and stopped
     * on the bus error)
     */
    if (in_range(a, 0xFF8000, 0xFF800F)) {
        return a == 0xFF8001 ? st.mmu_config : 0xFF;
    }
    if (in_range(a, 0xFF8200, 0xFF82FF)) {
        if (in_range(a, 0xFF8210, 0xFF823F) || a >= 0xFF8280) {
            st_bus_error(a, false);         /* (no register there: as Hatari's STE) */
            return 0xFF;
        }
        return video_read(a);
    }
    if (in_range(a, 0xFF8600, 0xFF860F)) {
        return fdc_read(a);
    }
    if (in_range(a, 0xFF8800, 0xFF88FF)) {
        return psg_read(a);
    }
    if (in_range(a, 0xFF8900, 0xFF893F)) {
        return audio_read(a);
    }
    if (st.blitter && in_range(a, 0xFF8A00, 0xFF8A3F)) {
        return blitter_read(a);
    }
    if (in_range(a, 0xFF9000, 0xFF9001)) {
        return 0xFF;
    }
    if (in_range(a, 0xFF9200, 0xFF923F)) {
        /* joypads (buttons, directions), paddles (odd bytes): nothing
         * pressed; the rest (the light pen's too) a bus error, as Hatari's
         */
        if (a <= 0xFF9203 || ((a & 1) && in_range(a, 0xFF9211, 0xFF9217))) {
            return 0xFF;
        }
        st_bus_error(a, false);
        return 0xFF;
    }
    if (in_range(a, 0xFFFA00, 0xFFFA3F)) {
        return mfp_read(a);
    }
    if (in_range(a, 0xFFFC00, 0xFFFC07)) {
        return acia_read(a);
    }
    if (in_range(a, 0xFFFC08, 0xFFFDFF)) {
        return 0xFF;                        /* (no bus error: as Hatari's STE) */
    }
    st_bus_error(a, false);
    return 0xFF;
}

/* A byte read that faults where a word read doesn't (the registers on one
 * byte lane or word-wide, as Hatari's STE: tools/ioprobe.py's sweep): the
 * DMA chip's, the joypads' buttons, the MFP's even addresses
 */
bool st_io_byte_read_faults(uint32_t a)
{
    return in_range(a, 0xFF8600, 0xFF8607) || a == 0xFF9200 ||
           (in_range(a, 0xFFFA00, 0xFFFA3F) && !(a & 1));
}

void st_io_write16(uint32_t a, uint16_t v)
{
    if (st.blitter && in_range(a, 0xFF8A00, 0xFF8A3F)) {
        blitter_write16(a, v);
        return;
    }
    if (in_range(a, 0xFF8240, 0xFF825F)) {
        video_palette_write16(a, v);
        return;
    }
    st_io_write8(a, v >> 8);
    st_io_write8(a + 1, v & 0xFF);
}

void st_io_write8(uint32_t a, uint8_t v)
{
    if (in_range(a, 0xFF8000, 0xFF800F)) {
        if (a == 0xFF8001) {
            st.mmu_config = v;
        }
        return;
    }
    if (in_range(a, 0xFF8200, 0xFF82FF)) {
        video_write(a, v);
        return;
    }
    if (in_range(a, 0xFF8600, 0xFF860F)) {
        fdc_write(a, v);
        return;
    }
    if (in_range(a, 0xFF8800, 0xFF88FF)) {
        psg_write(a, v);
        return;
    }
    if (in_range(a, 0xFF8900, 0xFF893F)) {
        audio_write(a, v);
        return;
    }
    if (st.blitter && in_range(a, 0xFF8A00, 0xFF8A3F)) {
        blitter_write(a, v);
        return;
    }
    if (in_range(a, 0xFF9200, 0xFF923F)) {
        return;
    }
    if (in_range(a, 0xFFFA00, 0xFFFA3F)) {
        mfp_write(a, v);
        return;
    }
    if (in_range(a, 0xFFFC00, 0xFFFC07)) {
        acia_write(a, v);
        return;
    }
    st_bus_error(a, true);
}
