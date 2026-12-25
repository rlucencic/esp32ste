/*
 * STE I/O area $FF8000-$FFFFFF. Unmapped addresses raise a bus error, which
 * TOS relies on to detect what hardware is present (Mega STE cache/VME,
 * RTC, ...). The ST and the Mega STE (st.h's st_model_t) as Hatari's
 * machine types have them: the ST without the STE's blitter, DMA sound and
 * joypad ports, the Mega STE with its SCU and cache/speed register and
 * the SCC (scc.c); the Mega ST an ST with the blitter; both Megas the
 * RP5C15 clock (mega_rtc.c).
 */
#include <string.h>
#include "st_internal.h"

static bool in_range(uint32_t a, uint32_t start, uint32_t end)
{
    return a >= start && a <= end;
}

/* ---- The Mega STE's SCU and cache/speed register ----
 *
 * $FF8E01 system interrupt mask, $FF8E03 system interrupt state (read
 * only), $FF8E05 system interrupter, $FF8E07 VME interrupter, $FF8E09 and
 * $FF8E0B general purpose registers 1 and 2, $FF8E0D VME interrupt mask,
 * $FF8E0F VME interrupt state (read only). The masks gate the CPU's
 * interrupts (st_update_irq(), since 2026-12-24, Hatari's SCU and the
 * TT030 Hardware Reference Manual): the system mask's bit 1 the software
 * interrupt ($FF8E05 bit 0, level 1, autovectored), 2 HBL, 4 VBL; the
 * VME mask's 5 the SCC and 6 the MFP, wired through the VME bus's lines.
 * Both are 0 after a reset; TOS 2.0x writes $14 and $60. The states read
 * the requests before the masks (system: 1 software, 2 HBL, 4 VBL; VME: 5
 * the SCC, 6 the MFP), and reading or writing the system mask clears its
 * pending requests (HBL, VBL, the software one: Hatari's; the MFP's and
 * the SCC's are lines, held while their chips hold them). $FF8E07 (a VME
 * level 3 request) is kept, no VME bus behind it. TOS 2.0x tells a Mega
 * STE by $FF8E09 answering, and crashes unless it reads 1 (Hatari's
 * SCU_Reset). $FF8E20, $FF8E22 and $FF8E23 answer without a register; the
 * rest of $FF8E00-$FF8E3F faults
 */
#define SCU_SYS_MASK    0                   /* (st.scu's indexes) */
#define SCU_SYS_STATE   1
#define SCU_SOFT        2
#define SCU_VME_MASK    6
#define SCU_VME_STATE   7

void st_megaste_reset(void)
{
    memset(st.scu, 0, sizeof(st.scu));
    st.scu_soft = false;
    st_megaste_cache_flush();
    st.scu[(0xFF8E09 - 0xFF8E01) >> 1] = 0x01;
    st.megaste_ctrl = 0;
    if (st.model == ST_MODEL_MEGA_STE) {
        /* 16 MHz and the cache from power-on: TOS 2.05 and 2.06 never
         * write the register (the user's call, 2026-12-16: a Mega STE runs
         * at 16 MHz; Hatari starts it at 8 MHz)
         */
        st.megaste_ctrl = 0x03;
        st_want_cpu_speed(2 * ST_CPU_SPEED_8MHZ);
    }
    st_megaste_cache_update();
}

/* Reading or writing the system mask: its pending requests gone */
static void scu_clear_requests(void)
{
    st.vbl_pending = false;
    st.hbl_pending = false;
    st.scu_soft = false;
    st_update_irq();
}

/* $FF8E21: bit 1 16 MHz, bit 0 the cache (cleared at 8 MHz: $FD reads
 * back $FC), the other bits kept as written (Hatari's)
 */
static void megaste_ctrl_write(uint8_t v)
{
    if (!(v & 0x02)) {
        v &= ~0x01;
    }
    if (!(v & 0x01)) {
        st_megaste_cache_flush();           /* (off: its lines gone, mem.c) */
    }
    st.megaste_ctrl = v;
    st_megaste_cache_update();
    st_want_cpu_speed(v & 0x02 ? 2 * ST_CPU_SPEED_8MHZ : ST_CPU_SPEED_8MHZ);
}

/* The Mega STE's $FF8E00-$FF8E3F: true if a register answers there */
static bool megaste_read(uint32_t a, uint8_t *v)
{
    if (a == 0xFF8E21) {
        *v = st.megaste_ctrl;
        return true;
    }
    if ((a & 1) && a <= 0xFF8E0F) {
        int r = (a - 0xFF8E01) >> 1;
        if (r == SCU_SYS_STATE) {
            *v = (st.scu_soft ? 0x02 : 0) | (st.hbl_pending ? 0x04 : 0) | (st.vbl_pending ? 0x10 : 0);
        } else if (r == SCU_VME_STATE) {
            *v = (scc_irq() ? 0x20 : 0) | (mfp_irq() ? 0x40 : 0);
        } else {
            *v = st.scu[r];
            if (r == SCU_SYS_MASK) {
                scu_clear_requests();
            }
        }
        return true;
    }
    if (a == 0xFF8E20 || a == 0xFF8E22 || a == 0xFF8E23) {
        *v = 0xFF;
        return true;
    }
    return false;
}

static bool megaste_write(uint32_t a, uint8_t v)
{
    if (a == 0xFF8E21) {
        megaste_ctrl_write(v);
        return true;
    }
    if ((a & 1) && a <= 0xFF8E0F) {
        int r = (a - 0xFF8E01) >> 1;
        if (r != SCU_SYS_STATE && r != SCU_VME_STATE) {
            st.scu[r] = v;
        }
        if (r == SCU_SYS_MASK) {
            scu_clear_requests();
        } else if (r == SCU_SOFT) {
            st.scu_soft = v & 1;
        }
        st_update_irq();
        return true;
    }
    return a == 0xFF8E20 || a == 0xFF8E22 || a == 0xFF8E23;
}

void st_io_reset(void)
{
    mfp_reset();
#ifdef ST_TT
    if (st.model == ST_MODEL_TT) {
        ttmfp_reset();
        tt_scsi_reset();
        tt_rtc_reset();
        tt_scc_dma_reset();
        vme_reset();
    }
    if (ST_FALCON()) {
        falcon_reset();
        falcon_snd_reset();
        falcon_ide_reset();
        tt_scsi_reset();                    /* (the 5380 behind its DMA chip) */
        tt_rtc_reset();
    }
#endif
    if (ST_SCC()) {
        scc_reset();
    }
    if (st.model == ST_MODEL_MEGA_STE && st.vme_lan) {
        vme_reset();
    }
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
        if (st.megaste16) {
            st_e_wait_own(6);               /* (the 16 MHz Mega STE's own E clock: st.c) */
        } else {
            st_cpu_wait(st_e_wait(6));
        }
    } else if (in_range(a, 0xFF8800, 0xFF88FF)) {
        st_cpu_wait(1);
    } else if (in_range(a, 0xFFFA00, 0xFFFA3F) || in_range(a, 0xFF8604, 0xFF8605)) {
        st_cpu_wait(st.megaste16 ? 2 : 4);  /* (the 16 MHz Mega STE: 4 of its own cycles, Hatari's) */
    }
}

/* What an ST's bus doesn't answer though an STE's does (Hatari's plain ST,
 * tools/ioprobe.py's sweep, 2026-12-24). Hatari raises a bus error only
 * when every byte of an access is such a byte, so these fault whole (any
 * access): the MMU's block's words past its register, $FF9000; and these
 * as bytes alone, their word's other byte a register
 * (st_st_byte_faults()): $FF8000, the video block's even bytes but the
 * sync register, the DMA chip's even bytes past its registers (Life's a
 * Bitch writes the video base as a long at $FF8200)
 */
static bool st_faults(uint32_t a)
{
    return in_range(a, 0xFF8002, 0xFF800F) || in_range(a, 0xFF9000, 0xFF9001);
}

static bool st_st_byte_faults(uint32_t a)
{
    return !(a & 1) && (a == 0xFF8000 || (in_range(a, 0xFF8200, 0xFF820F) && a != 0xFF820A) ||
                        in_range(a, 0xFF8608, 0xFF860F));
}

bool st_io_byte_write_faults(uint32_t a)
{
    return ST_ST_CHIPS() && st_st_byte_faults(a);
}

uint8_t st_io_read8(uint32_t a)
{
#ifdef ST_TT
    uint8_t tv;
    if (st.model == ST_MODEL_TT && tt_io_read8(a, &tv)) {
        return tv;                          /* (the TT's own: tt.c) */
    }
    if (ST_FALCON()) {
        if (falcon_io_read8(a, &tv)) {
            return tv;                      /* (the Falcon's own: falcon.c) */
        }
        if (in_range(a, 0xFF8000, 0xFF800F)) {
            return a == 0xFF8001 ? st.mmu_config : 0xFF;
        }
    }
#endif
    if (ST_ST_CHIPS() && st_faults(a)) {
        st_bus_error(a, false);
        return 0xFF;
    }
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
    if (in_range(a, 0xFF8900, 0xFF893F) && !ST_ST_CHIPS()) {
        return audio_read(a);
    }
    if (st.blitter && in_range(a, 0xFF8A00, 0xFF8A3F)) {
        return blitter_read(a);
    }
    if (st.model == ST_MODEL_MEGA_STE && in_range(a, 0xFF8C80, 0xFF8C87)) {
        return scc_read(a);
    }
    if (st.model == ST_MODEL_MEGA_STE && in_range(a, 0xFF8E00, 0xFF8E3F)) {
        uint8_t v;
        if (megaste_read(a, &v)) {
            return v;
        }
        st_bus_error(a, false);
        return 0xFF;
    }
    if (in_range(a, 0xFF9000, 0xFF9001)) {
        return 0xFF;
    }
    if (in_range(a, 0xFF9200, 0xFF923F) && !ST_ST_CHIPS()) {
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
    if (ST_MEGA() && in_range(a, 0xFFFC20, 0xFFFC3F)) {
        return mega_rtc_read(a);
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
#ifdef ST_TT
    if (st.model == ST_MODEL_TT && ((a >= 0xFF8200 && a <= 0xFF85FF) || (a >= 0xFFFA80 && a <= 0xFFFABF))) {
        return false;                       /* (tt.c's: the TT-MFP's even bytes fault there) */
    }
    if (ST_FALCON() && (a == 0xFF9200 || (a >= 0xFF8200 && a <= 0xFF82FF))) {
        return false;                       /* (the switches' byte; the Videl's bytes) */
    }
#endif
    return in_range(a, 0xFF8600, 0xFF8607) || a == 0xFF9200 ||
           (in_range(a, 0xFFFA00, 0xFFFA3F) && !(a & 1)) ||
           (ST_ST_CHIPS() && st_st_byte_faults(a));
}

void st_io_write16(uint32_t a, uint16_t v)
{
#ifdef ST_TT
    if (st.model == ST_MODEL_TT) {
        st_io_write8(a, v >> 8);            /* (the TT's palettes a byte at a time: tt.c) */
        st_io_write8(a + 1, v & 0xFF);
        return;
    }
    if (ST_FALCON()) {
        if (falcon_io_write16(a, v)) {
            return;                         /* (the Videl's words: falcon.c) */
        }
        if (!(st.blitter && in_range(a, 0xFF8A00, 0xFF8A3F))) {
            st_io_write8(a, v >> 8);
            st_io_write8(a + 1, v & 0xFF);
            return;
        }
    }
#endif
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
#ifdef ST_TT
    if (st.model == ST_MODEL_TT && tt_io_write8(a, v)) {
        return;
    }
    if (ST_FALCON()) {
        if (falcon_io_write8(a, v)) {
            return;
        }
    }
#endif
    if (ST_ST_CHIPS() && st_faults(a)) {
        st_bus_error(a, true);
        return;
    }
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
    if (in_range(a, 0xFF8900, 0xFF893F) && !ST_ST_CHIPS()) {
        audio_write(a, v);
        return;
    }
    if (st.blitter && in_range(a, 0xFF8A00, 0xFF8A3F)) {
        blitter_write(a, v);
        return;
    }
    if (st.model == ST_MODEL_MEGA_STE && in_range(a, 0xFF8C80, 0xFF8C87)) {
        scc_write(a, v);
        return;
    }
    if (st.model == ST_MODEL_MEGA_STE && in_range(a, 0xFF8E00, 0xFF8E3F) && megaste_write(a, v)) {
        return;
    }
    if (in_range(a, 0xFF9200, 0xFF923F) && !ST_ST_CHIPS()) {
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
    if (in_range(a, 0xFFFC20, 0xFFFC3F)) {
        /* The Megas' RP5C15; on the ST and the STE nothing (its writes go
         * nowhere and it reads $FF, as on Hatari's ST and STE: Mega ST TOS
         * 1.02 writes there to look for it and bombed on a bus error,
         * 2026-12-16)
         */
        if (ST_MEGA()) {
            mega_rtc_write(a, v);
        }
        return;
    }
    st_bus_error(a, true);
}

/* ---- Modem 1 and the TT's Serial 1: the MFPs' USARTs (mfp.c) ---- */

static void (*s_mfp_out)(int line, uint8_t byte);

static void modem1_out(uint8_t byte)
{
    if (s_mfp_out) {
        s_mfp_out(0, byte);
    }
}

#ifdef ST_TT
static void serial1_out(uint8_t byte)
{
    if (s_mfp_out) {
        s_mfp_out(1, byte);
    }
}
#endif

void st_mfp_tx(void (*tx)(int line, uint8_t byte))
{
    s_mfp_out = tx;
    mfp_usart_hook(modem1_out);
#ifdef ST_TT
    ttmfp_usart_hook(serial1_out);
#endif
}

bool st_mfp_receive(int line, uint8_t byte)
{
#ifdef ST_TT
    if (line == 1) {
        return st.model == ST_MODEL_TT && ttmfp_usart_receive(byte);
    }
#endif
    return line == 0 && mfp_usart_receive(byte);
}

/* (the ST's RS-232 receivers invert: an active line reads 0) */
void st_modem1_carrier(bool on)
{
    mfp_set_gpip(1, !on);                   /* DCD */
    mfp_set_gpip(2, !on);                   /* CTS */
}
