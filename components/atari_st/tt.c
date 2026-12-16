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
 *   $FF8700-$FF871F  the SCSI DMA controller and $FF8780-$FF878F the NCR
 *                    5380: tt_scsi.c, with esp32emu's SCSI disks
 *   $FF8960-$FF8963  the MC146818 clock: tt_rtc.c
 *   $FF8C00-$FF8C1F  the SCC's DMA: address, count, control ($FF8C14), kept
 *   $FF8C80-$FF8C87  the SCC (odd bytes): esp32emu's Z8530, level 5,
 *                    vectored; its lines the front end's (st.h)
 *   $FF8E01-$FF8E0F  the SCU (odd bytes; general purpose register 1 reads 1
 *                    after a reset, as the Mega STE's)
 *   $FF9200          the configuration switches (TOS 3's _SWI cookie): $FF
 *   $FFFA80-$FFFABF  the TT-MFP (odd bytes): tt_mfp.c, mfp.c's second copy
 *
 * A first cut (2026-12-16, sdltt's start): enough for TOS 3.06 to find its
 * hardware; the TT's own video timing comes later (sdltt's TODO.md).
 */
#include <string.h>
#include <time.h>
#include "st_internal.h"

#ifdef ST_TT
#include "z8530.h"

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

    /* The SCC: two channels' write registers, the register pointers */
    uint8_t scc_dma[32];            /* $FF8C00-$FF8C1F */

    uint8_t scu[8];                 /* $FF8E01-$FF8E0F, odd bytes */
} tt;

static void monitor_follows(void);

void tt_reset(void)
{
    tt.base = 0;
    tt.mode = TT_MODE_ST_LOW << 8;
    monitor_follows();
    tt.sync = 0;
    memset(tt.scc_dma, 0, sizeof(tt.scc_dma));
    memset(tt.scu, 0, sizeof(tt.scu));
    tt.scu[(0xFF8E09 - 0xFF8E01) >> 1] = 0x01;
    tt.changes++;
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

/* ---- The SCC: esp32emu's Z8530 (channel 0 A, 1 B), PCLK 8 MHz, the RTxC
 * pins 3.672 MHz, timed by the bus clock; its interrupt the 68030's level
 * 5, vectored (tt_scc_ack()); characters out through the front end's
 * callback, in through st_tt_scc_receive() ---- */

static z8530_t s_scc;
static bool s_scc_ready, s_scc_irq;
static void (*s_scc_out)(int channel, uint8_t byte);

static void scc_tx(void *ctx, int channel, uint8_t byte)
{
    (void)ctx;
    if (s_scc_out) {
        s_scc_out(channel, byte);
    }
}

static void scc_irq(void *ctx, bool on)
{
    (void)ctx;
    s_scc_irq = on;
    st_update_irq();
}

static void scc_ready(void)
{
    if (!s_scc_ready) {
        static const z8530_config_t cfg = {
            .pclk = 8000000, .rtxc = 3672000, .time_hz = ST_CPU_HZ, .tx = scc_tx, .irq = scc_irq,
        };
        z8530_init(&s_scc, &cfg);
        s_scc_ready = true;
    }
}

void tt_scc_reset(void)
{
    scc_ready();
    z8530_reset(&s_scc, st_bus_now());
}

void tt_scc_line(uint64_t bus_now)
{
    if (s_scc_ready) {
        z8530_sync(&s_scc, bus_now);
    }
}

bool tt_scc_irq(void)
{
    return s_scc_irq;
}

/* The interrupt acknowledge: the SCC's vector (status in it as WR9 asks),
 * the autovector if WR9 says no vector
 */
int tt_scc_ack(void)
{
    bool none;
    uint8_t v = z8530_vector(&s_scc, &none);
    return none ? -1 : v;
}

void st_tt_scc_tx(void (*tx)(int channel, uint8_t byte))
{
    s_scc_out = tx;
}

bool st_tt_scc_receive(int channel, uint8_t byte)
{
    scc_ready();
    return z8530_receive(&s_scc, channel & 1, byte, st_bus_now());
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
    if (tt_scsi_read8(a, v)) {
        return true;                        /* (tt_scsi.c) */
    }
    if (a >= 0xFF8960 && a <= 0xFF8963) {
        *v = tt_rtc_read(a);                /* (tt_rtc.c) */
        return true;
    }
    if (a >= 0xFF8C00 && a <= 0xFF8C1F) {
        *v = tt.scc_dma[a - 0xFF8C00];
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        scc_ready();
        *v = (a & 1) ? z8530_read(&s_scc, (a >> 2) & 1, (a & 2) != 0, st_access_now()) : 0xFF;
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
    if (tt_scsi_write8(a, v)) {
        return true;
    }
    if (a >= 0xFF8960 && a <= 0xFF8963) {
        tt_rtc_write(a, v);
        return true;
    }
    if (a >= 0xFF8C00 && a <= 0xFF8C1F) {
        tt.scc_dma[a - 0xFF8C00] = v;
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        scc_ready();
        if (a & 1) {
            z8530_write(&s_scc, (a >> 2) & 1, (a & 2) != 0, v, st_access_now());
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
