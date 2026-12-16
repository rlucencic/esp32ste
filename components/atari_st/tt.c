/*
 * The Atari TT030's own hardware, for ST_TT builds only (sdltt and the
 * host's tt_host): the boards' component lists its sources and leaves this
 * file out; sdlste compiles it empty. The TT is the ST core with a 68030 at
 * 32 MHz (Musashi's M68K_68030), TT-RAM at $01000000 (mem.c), the 24-bit
 * space mirrored at $FF000000, and here:
 *
 *   $FF8200-$FF82FF  the TT shifter: video base, the ST mode register and
 *                    the TT's ($FF8262: bits 10-8 the mode, 3-0 the bank),
 *                    the ST palette as a window on the TT's
 *   $FF8400-$FF85FF  the TT palette, 256 entries of $0RGB (4 bits a gun)
 *   $FF8700-$FF871F  the SCSI DMA's address, count and control (kept)
 *   $FF8780-$FF878F  the NCR 5380 (odd bytes): a bus without targets, so a
 *                    selection times out
 *   $FF8960-$FF8963  the MC146818 clock ($FF8961 the register, $FF8963 its
 *                    data): the host's time, 50 bytes of NVRAM
 *   $FF8C00-$FF8C1F  the SCC's DMA: address, count, control ($FF8C14), kept
 *   $FF8C80-$FF8C87  the SCC (odd bytes): its registers kept, the
 *                    transmitters always empty
 *   $FF8E01-$FF8E0F  the SCU (odd bytes; general purpose register 1 reads 1
 *                    after a reset, as the Mega STE's)
 *   $FF9200          the configuration switches (TOS 3's _SWI cookie): $FF
 *   $FFFA80-$FFFABF  the TT-MFP (odd bytes): tt_mfp.c, mfp.c's second copy
 *
 * A first cut (2026-12-16, sdltt's start): enough for TOS 3.06 to find its
 * hardware; the SCC's interrupts, SCSI targets on
 * images and the TT's own video timing come later (sdltt's TODO.md).
 */
#include <string.h>
#include <time.h>
#include "st_internal.h"

#ifdef ST_TT

#define TT_MODE_ST_LOW      0
#define TT_MODE_ST_MED      1
#define TT_MODE_ST_HIGH     2
#define TT_MODE_TT_MED      4
#define TT_MODE_TT_HIGH     6
#define TT_MODE_TT_LOW      7

static struct {
    /* The shifter */
    uint32_t base;                  /* $FF8201, $FF8203, $FF820D */
    uint16_t mode;                  /* $FF8262 */
    uint8_t sync;                   /* $FF820A */
    uint16_t palette[256];          /* $FF8400: $0RGB */
    uint32_t changes;               /* the picture's writes (palette, mode, base): the signature */

    /* The NCR 5380 and its DMA */
    uint8_t ncr[8];                 /* the registers as written */
    uint8_t scsi_dma[32];           /* $FF8700-$FF871F */

    /* The MC146818 */
    uint8_t rtc_index;
    uint8_t rtc[64];

    /* The SCC: two channels' write registers, the register pointers */
    uint8_t scc_wr[2][16];
    uint8_t scc_ptr[2];
    uint8_t scc_dma[32];            /* $FF8C00-$FF8C1F */

    uint8_t scu[8];                 /* $FF8E01-$FF8E0F, odd bytes */
} tt;

static void monitor_follows(void);

/* ---- The NVRAM's checksum: bytes 62 and 63 over 14-61, as TOS checks ---- */

static void rtc_checksum(void)
{
    uint8_t sum = 0;
    for (int i = 14; i < 62; i++) {
        sum += tt.rtc[i];
    }
    tt.rtc[62] = ~sum;
    tt.rtc[63] = sum;
}

void tt_reset(void)
{
    tt.base = 0;
    tt.mode = TT_MODE_ST_LOW << 8;
    monitor_follows();
    tt.sync = 0;
    memset(tt.ncr, 0, sizeof(tt.ncr));
    memset(tt.scsi_dma, 0, sizeof(tt.scsi_dma));
    memset(tt.scc_wr, 0, sizeof(tt.scc_wr));
    memset(tt.scc_ptr, 0, sizeof(tt.scc_ptr));
    memset(tt.scc_dma, 0, sizeof(tt.scc_dma));
    memset(tt.scu, 0, sizeof(tt.scu));
    tt.scu[(0xFF8E09 - 0xFF8E01) >> 1] = 0x01;
    tt.changes++;
    /* The clock and its NVRAM keep their contents across resets (a
     * battery); at power-on binary, 24 hours, the time valid
     */
    if (tt.rtc[13] == 0) {
        memset(tt.rtc, 0, sizeof(tt.rtc));
        tt.rtc[11] = 0x06;
        tt.rtc[13] = 0x80;
        rtc_checksum();
    }
}

/* ---- The palette: the TT's $0RGB, the ST window's STE order (each gun's
 * bit 3 its lowest), as programs written for the STE expect ---- */

static uint16_t ste_to_tt(uint16_t v)
{
    uint16_t r = 0;
    for (int s = 0; s < 12; s += 4) {
        unsigned g = (v >> s) & 15;
        r |= (((g & 7) << 1) | (g >> 3)) << s;
    }
    return r;
}

static uint16_t tt_to_ste(uint16_t v)
{
    uint16_t r = 0;
    for (int s = 0; s < 12; s += 4) {
        unsigned g = (v >> s) & 15;
        r |= ((g >> 1) | ((g & 1) << 3)) << s;
    }
    return r;
}

static int tt_mode(void)
{
    return (tt.mode >> 8) & 7;
}

/* The ST palette's 16 registers are the bank's 16 entries */
static int st_window(uint32_t a)
{
    return (tt.mode & 15) * 16 + ((a - 0xFF8240) >> 1);
}

/* ---- Registers ---- */

static uint8_t shifter_read(uint32_t a)
{
    switch (a) {
    case 0xFF8201: return tt.base >> 16;
    case 0xFF8203: return tt.base >> 8;
    case 0xFF820D: return tt.base;
    case 0xFF8205: return tt.base >> 16;    /* (the counter: the frame's base for now) */
    case 0xFF8207: return tt.base >> 8;
    case 0xFF8209: return tt.base;
    case 0xFF820A: return tt.sync;
    case 0xFF8260: return tt_mode() <= TT_MODE_ST_HIGH ? tt_mode() : 0;
    case 0xFF8262: return tt.mode >> 8;
    case 0xFF8263: return tt.mode;
    }
    if (a >= 0xFF8240 && a <= 0xFF825F) {
        uint16_t v = tt_to_ste(tt.palette[st_window(a & ~1u)]);
        return (a & 1) ? v : v >> 8;
    }
    return 0;
}

/* A multisync monitor (the user's call, 2026-12-16: every TT mode, as on
 * the ST and STE): the monochrome-detect line (the MFP's GPIP 7) follows
 * the mode, low in TT High alone. TOS 3.06's VBL handler watches that line
 * and goes to TT High when it says monochrome, back to a colour mode when
 * it says colour in TT High: with a colour monitor's line TT High lasted a
 * frame. (ST High is the colour monitor's too on a TT.)
 */
static void monitor_follows(void)
{
    st_set_monitor(tt_mode() == TT_MODE_TT_HIGH ? ST_MONITOR_MONO : ST_MONITOR_COLOR);
}

static void shifter_write(uint32_t a, uint8_t v)
{
    switch (a) {
    case 0xFF8201: tt.base = (tt.base & 0x00FFFF) | ((uint32_t)v << 16); break;
    case 0xFF8203: tt.base = (tt.base & 0xFF00FF) | ((uint32_t)v << 8); break;
    case 0xFF820D: tt.base = (tt.base & 0xFFFF00) | (v & 0xFE); break;
    case 0xFF820A: tt.sync = v; break;
    case 0xFF8260:
        if ((v & 3) != 3) {
            tt.mode = (tt.mode & ~0x0700) | ((v & 3) << 8);
            monitor_follows();
        }
        break;
    case 0xFF8262:
        tt.mode = (tt.mode & 0x00FF) | (v << 8);
        monitor_follows();
        break;
    case 0xFF8263: tt.mode = (tt.mode & 0xFF00) | v; break;
    default:
        if (a >= 0xFF8240 && a <= 0xFF825F) {
            uint16_t *p = &tt.palette[st_window(a & ~1u)];
            uint16_t ste = tt_to_ste(*p);
            ste = (a & 1) ? (ste & 0xF00) | v : (ste & 0x0FF) | ((v & 0x0F) << 8);
            *p = ste_to_tt(ste);
        }
        break;
    }
    tt.changes++;
}

/* The NCR 5380's registers (n 0-7): no target ever answers, so the bus shows
 * only what the TT itself drives (the initiator command register's RST, BSY
 * and SEL), and the phase always matches
 */
static uint8_t ncr_read(int n)
{
    uint8_t icr = tt.ncr[1];
    switch (n) {
    case 0: return tt.ncr[0];               /* current data: ours, if driven */
    case 1: return icr & 0x9F;              /* initiator command (AIP, LA: 0) */
    case 2: return tt.ncr[2];
    case 3: return tt.ncr[3];
    case 4: return (icr & 0x80) | ((icr & 0x08) << 3) | ((icr & 0x04) >> 1);   /* RST, BSY, SEL */
    case 5: return 0x08;                    /* bus and status: phase match */
    default: return 0;
    }
}

static void ncr_write(int n, uint8_t v)
{
    tt.ncr[n] = v;
}

/* The MC146818: the host's time, in binary or BCD as register B says
 * (bit 2), the year since 1968 (as TOS counts it: the leap years line up)
 */
static uint8_t rtc_value(int v)
{
    return (tt.rtc[11] & 0x04) ? v : (uint8_t)(((v / 10) << 4) | (v % 10));
}

static uint8_t rtc_read(int r)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    switch (r) {
    case 0: return rtc_value(tm.tm_sec);
    case 2: return rtc_value(tm.tm_min);
    case 4: return rtc_value(tm.tm_hour);
    case 6: return rtc_value(tm.tm_wday + 1);
    case 7: return rtc_value(tm.tm_mday);
    case 8: return rtc_value(tm.tm_mon + 1);
    case 9: return rtc_value(tm.tm_year - 68);
    case 10: return tt.rtc[10] & 0x7F;      /* (no update in progress) */
    case 12: return 0;
    case 13: return 0x80;                   /* (the battery's good) */
    default: return tt.rtc[r & 63];
    }
}

static void rtc_write(int r, uint8_t v)
{
    if (r >= 10 && r != 12 && r != 13) {    /* (the time itself stays the host's) */
        tt.rtc[r & 63] = v;
    }
}

/* The SCC (channel 0 A, 1 B): a write to the control port sets the register
 * pointer, then the next one writes that register (WR0's bits 5-3 = 001:
 * the upper eight); reads of RR0 say the transmitter's empty and the
 * modem lines are up
 */
static uint8_t scc_read(int ch, bool data)
{
    if (data) {
        return 0;
    }
    int r = tt.scc_ptr[ch];
    tt.scc_ptr[ch] = 0;
    switch (r) {
    case 0: return 0x2C;                    /* Tx empty, DCD, CTS */
    case 1: return 0x01;                    /* all sent */
    case 2: return tt.scc_wr[0][2];         /* the vector */
    case 3: return 0;
    case 12: case 13: case 15: return tt.scc_wr[ch][r];
    default: return 0;
    }
}

static void scc_write(int ch, bool data, uint8_t v)
{
    if (data) {
        return;                             /* (no line behind it yet) */
    }
    int r = tt.scc_ptr[ch];
    if (r == 0) {
        r = v & 7;
        if (((v >> 3) & 7) == 1) {
            r += 8;
        }
        if (r != 0) {
            tt.scc_ptr[ch] = r;
            return;
        }
        tt.scc_wr[ch][0] = v;
        return;
    }
    tt.scc_wr[r == 2 || r == 9 ? 0 : ch][r] = v;    /* (WR2 and WR9 are the chip's) */
    tt.scc_ptr[ch] = 0;
}

/* True if the TT answers at a (its value in *v); false: the ST's map */
bool tt_io_read8(uint32_t a, uint8_t *v)
{
    if (a >= 0xFF8200 && a <= 0xFF82FF) {
        *v = shifter_read(a);
        return true;
    }
    if (a >= 0xFF8400 && a <= 0xFF85FF) {
        uint16_t w = tt.palette[(a - 0xFF8400) >> 1];
        *v = (a & 1) ? w : w >> 8;
        return true;
    }
    if (a >= 0xFF8700 && a <= 0xFF871F) {
        *v = tt.scsi_dma[a - 0xFF8700];
        return true;
    }
    if (a >= 0xFF8780 && a <= 0xFF878F) {
        *v = (a & 1) ? ncr_read((a - 0xFF8781) >> 1) : 0xFF;
        return true;
    }
    if (a >= 0xFF8960 && a <= 0xFF8963) {
        *v = a == 0xFF8963 ? rtc_read(tt.rtc_index) : a == 0xFF8961 ? tt.rtc_index : 0xFF;
        return true;
    }
    if (a >= 0xFF8C00 && a <= 0xFF8C1F) {
        *v = tt.scc_dma[a - 0xFF8C00];
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        *v = (a & 1) ? scc_read((a - 0xFF8C80) >> 2, (a & 2) != 0) : 0xFF;
        return true;
    }
    if (a >= 0xFF8E01 && a <= 0xFF8E0F && (a & 1)) {
        *v = a == 0xFF8E03 || a == 0xFF8E0F ? 0 : tt.scu[(a - 0xFF8E01) >> 1];
        return true;
    }
    if (a >= 0xFFFA80 && a <= 0xFFFABF) {
        if (!(a & 1)) {
            st_bus_error(a, false);         /* (the even bytes: as the ST's MFP) */
            *v = 0xFF;
            return true;
        }
        *v = ttmfp_read(a);                 /* (tt_mfp.c) */
        return true;
    }
    if (a == 0xFF9200 || a == 0xFF9201) {
        *v = 0xFF;                          /* the configuration switches (TOS's _SWI): all open */
        return true;
    }
    if ((a >= 0xFF8A00 && a <= 0xFF8A3F) || (a >= 0xFF9202 && a <= 0xFF923F)) {
        st_bus_error(a, false);             /* (no blitter, no joypad ports) */
        *v = 0xFF;
        return true;
    }
    return false;
}

bool tt_io_write8(uint32_t a, uint8_t v)
{
    if (a >= 0xFF8200 && a <= 0xFF82FF) {
        shifter_write(a, v);
        return true;
    }
    if (a >= 0xFF8400 && a <= 0xFF85FF) {
        uint16_t *p = &tt.palette[(a - 0xFF8400) >> 1];
        *p = (a & 1) ? (*p & 0x0F00) | v : (*p & 0x00FF) | ((v & 0x0F) << 8);
        tt.changes++;
        return true;
    }
    if (a >= 0xFF8700 && a <= 0xFF871F) {
        tt.scsi_dma[a - 0xFF8700] = v;
        return true;
    }
    if (a >= 0xFF8780 && a <= 0xFF878F) {
        if (a & 1) {
            ncr_write((a - 0xFF8781) >> 1, v);
        }
        return true;
    }
    if (a >= 0xFF8960 && a <= 0xFF8963) {
        if (a == 0xFF8961) {
            tt.rtc_index = v & 63;
        } else if (a == 0xFF8963) {
            rtc_write(tt.rtc_index, v);
        }
        return true;
    }
    if (a >= 0xFF8C00 && a <= 0xFF8C1F) {
        tt.scc_dma[a - 0xFF8C00] = v;
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        if (a & 1) {
            scc_write((a - 0xFF8C80) >> 2, (a & 2) != 0, v);
        }
        return true;
    }
    if (a >= 0xFF8E01 && a <= 0xFF8E0F && (a & 1)) {
        if (a != 0xFF8E03 && a != 0xFF8E0F) {
            tt.scu[(a - 0xFF8E01) >> 1] = v;
        }
        return true;
    }
    if (a >= 0xFFFA80 && a <= 0xFFFABF) {
        if (a & 1) {
            ttmfp_write(a, v);
        }
        return true;
    }
    if ((a >= 0xFF8A00 && a <= 0xFF8A3F) || (a >= 0xFF9200 && a <= 0xFF923F)) {
        st_bus_error(a, true);
        return true;
    }
    return false;
}

/* ---- The picture ----
 *
 * The frame as the registers are when it's drawn (no raster tricks: the
 * TT's programs rarely play them), each mode at its own size: ST low 320 x
 * 200, ST medium 640 x 200, ST high 640 x 400, TT medium 640 x 480, TT low
 * 320 x 480 (8 planes, all 256 colours), TT high 1280 x 960
 */

static void mode_geometry(int *w, int *h, int *planes)
{
    switch (tt_mode()) {
    case TT_MODE_ST_MED:  *w = 640;  *h = 200; *planes = 2; break;
    case TT_MODE_ST_HIGH: *w = 640;  *h = 400; *planes = 1; break;
    case TT_MODE_TT_MED:  *w = 640;  *h = 480; *planes = 4; break;
    case TT_MODE_TT_HIGH: *w = 1280; *h = 960; *planes = 1; break;
    case TT_MODE_TT_LOW:  *w = 320;  *h = 480; *planes = 8; break;
    default:              *w = 320;  *h = 200; *planes = 4; break;
    }
}

void tt_get_screen_mode(st_screen_mode_t *mode)
{
    int w, h, planes;
    mode_geometry(&w, &h, &planes);
    *mode = (st_screen_mode_t){ w, h, planes, 50 };
}

static uint16_t tt_rgb565(uint16_t c)
{
    unsigned r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
    return (uint16_t)((((r << 1) | (r >> 3)) << 11) | (((g << 2) | (g >> 2)) << 5) | ((b << 1) | (b >> 3)));
}

void tt_render_line_rgb565(int y, uint16_t *dst)
{
    int w, h, planes;
    mode_geometry(&w, &h, &planes);
    if (y < 0 || y >= h) {
        return;
    }
    uint32_t line_bytes = (uint32_t)w * planes / 8;
    uint32_t addr = tt.base + (uint32_t)y * line_bytes;
    if (addr + line_bytes > st.ram_size) {
        memset(dst, 0, (size_t)w * sizeof(uint16_t));
        return;
    }
    if (planes == 1) {
        /* Monochrome: colour 0's lowest bit inverts, as on the ST */
        bool invert = tt.palette[(tt.mode & 15) * 16] & 1;
        uint16_t ink = invert ? 0x0000 : 0xFFFF, paper = invert ? 0xFFFF : 0x0000;
        for (int x = 0; x < w; x += 16) {
            uint16_t word = *(const uint16_t *)(st.ram + addr + x / 8);
            for (int b = 0; b < 16; b++) {
                dst[x + b] = (word & (0x8000 >> b)) ? ink : paper;
            }
        }
        return;
    }
    const uint16_t *pal = planes == 8 ? tt.palette : &tt.palette[(tt.mode & 15) * 16];
    for (int x = 0; x < w; x += 16) {
        const uint8_t *group = st.ram + addr + (uint32_t)(x / 16) * planes * 2;
        uint16_t words[8];
        for (int p = 0; p < planes; p++) {
            words[p] = *(const uint16_t *)(group + p * 2);
        }
        for (int b = 0; b < 16; b++) {
            unsigned index = 0, bit = 0x8000 >> b;
            for (int p = 0; p < planes; p++) {
                if (words[p] & bit) {
                    index |= 1u << p;
                }
            }
            dst[x + b] = tt_rgb565(pal[index]);
        }
    }
}

void tt_render_rgb565(uint16_t *dst, int stride)
{
    int w, h, planes;
    mode_geometry(&w, &h, &planes);
    for (int y = 0; y < h; y++, dst += stride) {
        tt_render_line_rgb565(y, dst);
    }
}

/* Every frame a new signature and new keys: the whole picture drawn again
 * each time (the desktop's presenter has the time; line keys for the TT's
 * screens later)
 */
uint32_t tt_screen_signature(void)
{
    return st.frames + tt.changes;
}

uint32_t tt_line_key(int y)
{
    return st.frames + tt.changes + (uint32_t)y;
}

#else
typedef int tt_unused;                      /* (not a TT build: nothing here) */
#endif
