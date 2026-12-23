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
 *   $FF8C00-$FF8C1F  the SCC's DMA controller (below)
 *   $FF8C80-$FF8C87  the SCC (odd bytes): esp32emu's Z8530, level 5,
 *                    vectored; its lines the front end's (st.h)
 *   $FF8E01-$FF8E0F  the SCU (odd bytes; general purpose register 1 reads 1
 *                    after a reset, as the Mega STE's; the even bytes answer,
 *                    reading $FF: System V's kernel writes the system
 *                    interrupt mask as a word at $FF8E00). The system mask
 *                    passes VBL (bit 4) and HBL (bit 2) on (st.c), the VME
 *                    mask the LAN card's IRQ 5 (tt_vme.c)
 *   $FF9200          the configuration switches (TOS 3's _SWI cookie): $BF,
 *                    switch 7 on: a 1.44 MB drive (Hatari's)
 *   $FFFA80-$FFFABF  the TT-MFP (odd bytes): tt_mfp.c, mfp.c's second copy
 *
 * Begun 2026-12-16 (sdltt's start) as enough for TOS 3.06 to find its
 * hardware; the SCC and the TT's own video timing since (2026-12-17).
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

    uint8_t scc_dma[32];            /* $FF8C00-$FF8C1F */

    uint8_t scu[8];                 /* $FF8E01-$FF8E0F, odd bytes */
} tt;

struct tt_frame {
    bool ready;
    int mode;
    uint32_t base, line_bytes;
    int width, height, planes;
    int hz, lines, line_cycles, first, shown, repeat;   /* repeat: scan lines a picture line */
    uint32_t geometry;                  /* bumped when the picture's place or shape changes */
};
static struct tt_frame tf;
static void monitor_follows(void);

void tt_reset(void)
{
    tt.base = 0;
    tt.mode = TT_MODE_ST_LOW << 8;
    monitor_follows();
    tt.sync = 0;
    tf.ready = false;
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

/* ---- The frame: the TT's video timing (2026-12-17) ----
 *
 * The colour modes (ST Low, Medium and High too, on the TT's colour
 * monitor) at a 31.5 kHz line and a fixed 60 Hz frame (Alive 6's TT
 * article; Atari-Forum: a line 1024 pixel clocks of 32 MHz): 521 lines of
 * 257 bus cycles, 59.9 Hz; 480 shown from line 33, ST Low and Medium 200
 * lines each shown twice (400), ST High 400. TT High on the monochrome
 * monitor: 71 Hz, 1000 lines of 113 cycles, 960 shown from line 20 (its
 * rate an assumption: no source found). Display enable is the line's
 * first three quarters from its eighth: Timer B (the ST MFP's event
 * count) steps at its end on every picture line shown, a doubled line's
 * second scan line (ST Low and Medium: 200 events a frame; Alive 6: "a
 * HBL interrupt is only executed after each line has been drawn twice";
 * Hatari's TT also counts 200 there), the video counter moves along it.
 * The frame takes the base and the mode as it begins.
 */


static void mode_geometry(int *w, int *h, int *planes);

void tt_frame_start(void)
{
    if (ST_FALCON()) {
        falcon_frame_start();
        return;
    }
    int w, h, planes;
    mode_geometry(&w, &h, &planes);
    int mode = tt_mode();
    uint32_t base = tt.base;
    if (mode == TT_MODE_TT_HIGH) {
        tf.hz = 71;
        tf.lines = 1000;
        tf.first = 20;
        tf.repeat = 1;
    } else {
        tf.hz = 60;
        tf.lines = 521;
        tf.repeat = h == 200 ? 2 : 1;
        tf.first = 33 + (480 - h * tf.repeat) / 2;
    }
    tf.shown = h * tf.repeat;
    tf.line_cycles = (int)((ST_CPU_HZ + tf.hz * tf.lines / 2) / (tf.hz * tf.lines));   /* (rounded: the rate sdlemu paces by) */
    uint32_t line_bytes = (uint32_t)w * planes / 8;
    /* The presenter's line keys: the screen memory the frame shows (video.c's
     * window, the writes into it counted by video_wrote())
     */
    uint32_t len = base < st.ram_size ? h * line_bytes : 0;
    len = len > st.ram_size - base ? st.ram_size - base : len;
    len = len > (VIDEO_PIECES << VIDEO_PIECE_SHIFT) ? VIDEO_PIECES << VIDEO_PIECE_SHIFT : len;
    if (!tf.ready || mode != tf.mode || base != tf.base || len != video_window.len) {
        video_window.lo = base;
        video_window.len = len;
        __atomic_signal_fence(__ATOMIC_RELEASE);
        tf.geometry++;
    }
    tf.mode = mode;
    tf.base = base;
    tf.line_bytes = line_bytes;
    tf.width = w;
    tf.height = h;
    tf.planes = planes;
    tf.ready = true;
}

int tt_frame_lines(void)
{
    if (ST_FALCON()) {
        return falcon_frame_lines();
    }
    return tf.lines;
}

int tt_line_cycles(void)
{
    if (ST_FALCON()) {
        return falcon_line_cycles();
    }
    return tf.line_cycles;
}

static int de_start(void)
{
    return tf.line_cycles / 8;
}

static int de_end(void)
{
    return tf.line_cycles / 8 + tf.line_cycles * 3 / 4;
}

/* The line's display enable's end (Timer B's event), -1 if it shows nothing */
int tt_line_de_end(int line)
{
    if (ST_FALCON()) {
        return falcon_line_de_end(line);
    }
    if (line < tf.first || line >= tf.first + tf.shown) {
        return -1;
    }
    return (line - tf.first) % tf.repeat == tf.repeat - 1 ? de_end() : -1;
}

/* The video counter: where the shifter reads now */
static uint32_t video_counter(void)
{
    if (!tf.ready || st.line < tf.first) {
        return tt.base;
    }
    if (st.line >= tf.first + tf.shown) {
        return tf.base + (uint32_t)tf.height * tf.line_bytes;
    }
    uint32_t row = (uint32_t)(st.line - tf.first) / tf.repeat;
    int c = st_bus_cycle_in_line() - de_start();
    int span = de_end() - de_start();
    c = c < 0 ? 0 : c > span ? span : c;
    return (tf.base + row * tf.line_bytes + (uint32_t)((uint64_t)tf.line_bytes * c / span)) & ~1u;
}

/* ---- Registers ---- */

static uint8_t shifter_read(uint32_t a)
{
    switch (a) {
    case 0xFF8201: return tt.base >> 16;
    case 0xFF8203: return tt.base >> 8;
    case 0xFF820D: return tt.base;
    case 0xFF8205: return video_counter() >> 16;
    case 0xFF8207: return video_counter() >> 8;
    case 0xFF8209: return video_counter();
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
 *
 * Or Atari's monochrome monitor, the TTM 194 (the config's mono, since
 * 2026-12-23): the line always low, so TOS starts in TT High and keeps
 * it, as on a real TT with one (Hatari's --monitor mono). System V's X
 * server asks its kernel for the monochrome screen and the kernel refuses
 * it on a colour line ("error setting monochrome screen"), whatever the
 * mode: the multisync monitor's line says colour until TT High is set.
 */
static void monitor_follows(void)
{
    st_set_monitor(st.boot_monitor == ST_MONITOR_MONO || tt_mode() == TT_MODE_TT_HIGH ? ST_MONITOR_MONO
                                                                                       : ST_MONITOR_COLOR);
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

/* ---- The SCC's DMA controller ($FF8C01-$FF8C15: the SCSI one's chip
 * strapped for the SCC, the TT030 Hardware Reference Manual's 11.6.1):
 * a 32-bit pointer ($FF8C01-$FF8C07, the odd bytes, the highest first), a
 * byte count ($FF8C09-$FF8C0F), the residue ($FF8C10-$FF8C13), control
 * $FF8C15 (bit 0 out to the port, 1 on, 6 the count ran out, 7 a bus
 * error). Paced by SCC A's W/REQ pin as a request (WR1 bits 7 and 6; bit
 * 5 on a received character, else on an empty transmit buffer with the
 * transmitter on): in, each byte into its lane of the long the pointer is
 * in, the long written once its last lane comes (the manual: a transfer's
 * last bytes short of a long stay in the residue for the program to
 * merge); out, a byte from RAM into the transmit buffer. RAM alone (ST or
 * TT): elsewhere a bus error, the controller stopped. The count's end
 * stops it too; either pulls the TT-MFP's GPIP 2 low (the SCC DMAC
 * interrupt) until the count or control is written, a bus error's bit
 * cleared by reading control. The TT's only: the Falcon's SCC has no DMA.
 * ---- */

#define SD_OUT      0x01
#define SD_ON       0x02
#define SD_ZERO     0x40
#define SD_BERR     0x80

static struct {
    uint32_t addr, count;
    uint8_t residue[4];
    uint8_t lanes;                      /* the residue's lanes taken (bit n: the long's byte n) */
    uint8_t ctrl;
    bool irq;
} sd;

static bool sd_ram(uint32_t a)
{
    return a < st.ram_size || a - TT_RAM_START < st.tt_ram_size;
}

static void sd_irq_update(void)
{
    if (st.model == ST_MODEL_TT) {
        ttmfp_set_gpip(2, !sd.irq);
    }
}

static void sd_bus_error(void)
{
    sd.ctrl = (sd.ctrl & ~SD_ON) | SD_BERR;
    sd.irq = true;
}

static void scc_dma_run(uint64_t now)
{
    if (st.model != ST_MODEL_TT || !(sd.ctrl & SD_ON)) {
        return;
    }
    z8530_channel_t *c = &s_scc.ch[Z8530_A];
    while (sd.count > 0 && (sd.ctrl & SD_ON) && (c->wr[1] & 0xC0) == 0xC0) {
        if (sd.ctrl & SD_OUT) {
            if ((c->wr[1] & 0x20) || c->tx_full || !(c->wr[5] & 0x08)) {
                break;
            }
            if (!sd_ram(sd.addr)) {
                sd_bus_error();
                break;
            }
            uint8_t b;
            st_ram_read(sd.addr, &b, 1);
            z8530_write(&s_scc, Z8530_A, true, b, now);
        } else {
            if (!(c->wr[1] & 0x20) || c->rx_n == 0 || !(c->wr[3] & 0x01)) {
                break;
            }
            int lane = sd.addr & 3;
            sd.residue[lane] = z8530_read(&s_scc, Z8530_A, true, now);
            sd.lanes |= 1 << lane;
            if (lane == 3) {
                uint32_t base = sd.addr & ~3u;
                if (!sd_ram(base)) {
                    sd_bus_error();
                    break;
                }
                for (int i = 0; i < 4; i++) {
                    if (sd.lanes & (1 << i)) {
                        st_ram_write(base + i, &sd.residue[i], 1);
                    }
                }
                sd.lanes = 0;
            }
        }
        sd.addr++;
        sd.count--;
    }
    if (sd.count == 0 && (sd.ctrl & SD_ON)) {
        sd.ctrl = (sd.ctrl & ~SD_ON) | SD_ZERO;
        sd.irq = true;
    }
    sd_irq_update();
}

static uint8_t scc_dma_read(uint32_t a)
{
    if (a >= 0xFF8C01 && a <= 0xFF8C07 && (a & 1)) {
        return sd.addr >> (8 * ((0xFF8C07 - a) >> 1));
    }
    if (a >= 0xFF8C09 && a <= 0xFF8C0F && (a & 1)) {
        return sd.count >> (8 * ((0xFF8C0F - a) >> 1));
    }
    if (a >= 0xFF8C10 && a <= 0xFF8C13) {
        return sd.residue[a - 0xFF8C10];
    }
    if (a == 0xFF8C15) {
        uint8_t v = sd.ctrl;
        if (sd.ctrl & SD_BERR) {
            sd.ctrl &= ~SD_BERR;
            sd.irq = (sd.ctrl & SD_ZERO) && sd.irq;
            sd_irq_update();
        }
        return v;
    }
    return tt.scc_dma[a - 0xFF8C00];
}

static void scc_dma_write(uint32_t a, uint8_t v)
{
    if (a >= 0xFF8C01 && a <= 0xFF8C07 && (a & 1)) {
        int sh = 8 * ((0xFF8C07 - a) >> 1);
        sd.addr = (sd.addr & ~(0xFFu << sh)) | ((uint32_t)v << sh);
        sd.lanes = 0;
    } else if (a >= 0xFF8C09 && a <= 0xFF8C0F && (a & 1)) {
        int sh = 8 * ((0xFF8C0F - a) >> 1);
        sd.count = (sd.count & ~(0xFFu << sh)) | ((uint32_t)v << sh);
        if (sd.count) {
            sd.ctrl &= ~SD_ZERO;
        }
        sd.irq = false;
    } else if (a >= 0xFF8C10 && a <= 0xFF8C13) {
        sd.residue[a - 0xFF8C10] = v;
    } else if (a == 0xFF8C15) {
        sd.ctrl = (sd.ctrl & (SD_ZERO | SD_BERR)) | (v & (SD_ON | SD_OUT));
        sd.irq = false;
        if (sd.count == 0) {
            sd.ctrl |= SD_ZERO;
        }
        scc_dma_run(st_access_now());
    } else {
        tt.scc_dma[a - 0xFF8C00] = v;
    }
    sd_irq_update();
}

void tt_scc_reset(void)
{
    scc_ready();
    z8530_reset(&s_scc, st_bus_now());
    memset(&sd, 0, sizeof(sd));
    sd_irq_update();
}

void tt_scc_line(uint64_t bus_now)
{
    if (s_scc_ready) {
        z8530_sync(&s_scc, bus_now);
        scc_dma_run(bus_now);
    }
}

bool tt_scc_irq(void)
{
    return s_scc_irq;
}

bool tt_scu_vme_mask(int level)
{
    return (tt.scu[(0xFF8E0D - 0xFF8E01) >> 1] >> level) & 1;
}

bool tt_scu_sys_mask(int level)
{
    return (tt.scu[0] >> level) & 1;        /* ($FF8E01) */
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

/* ---- Modem 1 and Serial 1: the two MFPs' USARTs (mfp.c) ---- */

static void (*s_mfp_out)(int line, uint8_t byte);

static void modem1_out(uint8_t byte)
{
    if (s_mfp_out) {
        s_mfp_out(0, byte);
    }
}

static void serial1_out(uint8_t byte)
{
    if (s_mfp_out) {
        s_mfp_out(1, byte);
    }
}

void st_tt_mfp_tx(void (*tx)(int line, uint8_t byte))
{
    s_mfp_out = tx;
    mfp_usart_hook(modem1_out);
    ttmfp_usart_hook(serial1_out);
}

bool st_tt_mfp_receive(int line, uint8_t byte)
{
    return line ? ttmfp_usart_receive(byte) : mfp_usart_receive(byte);
}

/* (the ST's RS-232 receivers invert: an active line reads 0) */
void st_tt_modem1_carrier(bool on)
{
    mfp_set_gpip(1, !on);                   /* DCD */
    mfp_set_gpip(2, !on);                   /* CTS */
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
        *v = scc_dma_read(a);
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        scc_ready();
        *v = (a & 1) ? z8530_read(&s_scc, (a >> 2) & 1, (a & 2) != 0, st_access_now()) : 0xFF;
        scc_dma_run(st_access_now());
        return true;
    }
    if (a >= 0xFF8E01 && a <= 0xFF8E0F && (a & 1)) {
        *v = a == 0xFF8E03 || a == 0xFF8E0F ? 0 : tt.scu[(a - 0xFF8E01) >> 1];
        return true;
    }
    if (a >= 0xFF8E00 && a <= 0xFF8E0E) {
        *v = 0xFF;                          /* (the SCU's even bytes) */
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
        /* the configuration switches (TOS's _SWI; on = 0): switch 7, a 1.44
         * MB drive fitted (TOS 3.06 then reads HD disks through $FF860E) */
        *v = a == 0xFF9200 ? 0xBF : 0xFF;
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
        scc_dma_write(a, v);
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        scc_ready();
        if (a & 1) {
            z8530_write(&s_scc, (a >> 2) & 1, (a & 2) != 0, v, st_access_now());
            scc_dma_run(st_access_now());
        }
        return true;
    }
    if (a >= 0xFF8E01 && a <= 0xFF8E0F && (a & 1)) {
        if (a != 0xFF8E03 && a != 0xFF8E0F) {
            tt.scu[(a - 0xFF8E01) >> 1] = v;
            st_update_irq();                /* (the masks: st.c, tt_vme.c) */
        }
        return true;
    }
    if (a >= 0xFF8E00 && a <= 0xFF8E0E) {
        return true;                        /* (the even bytes: nothing there) */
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
    if (ST_FALCON()) {
        falcon_get_screen_mode(mode);
        return;
    }
    if (!tf.ready) {
        tt_frame_start();
    }
    *mode = (st_screen_mode_t){ tf.width, tf.height, tf.planes, tf.hz };
}

static uint16_t tt_rgb565(uint16_t c)
{
    unsigned r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
    return (uint16_t)((((r << 1) | (r >> 3)) << 11) | (((g << 2) | (g >> 2)) << 5) | ((b << 1) | (b >> 3)));
}

/* A one-plane mode's two colours, $0RGB, the 0s' then the 1s' (the TT030
 * Hardware Reference Manual, 11.8.1, 2026-12-23): TT High is the
 * monochrome output, no palette (its table: no colours), 0 white and 1
 * black; ST High is Duochrome on the TT, colour 254 the 0s and 255 the
 * 1s, swapped by D1 of colour 0 ("just as in the ST", the ST's invert bit
 * 0 in its own order). Hatari has both so. Until then both were black and
 * white, swapped by colour 0's lowest bit (as $0RGB): NetBSD sets the
 * first 16 colours to its defaults on any monitor, colour 0 black, and its
 * console and X came out white on black in TT High (its driver gives TT
 * High no colours).
 */
static void mono_colours(int mode, uint16_t rgb[2])
{
    if (mode == TT_MODE_TT_HIGH) {
        rgb[0] = 0x0FFF;
        rgb[1] = 0x0000;
        return;
    }
    int swap = (tt.palette[0] >> 1) & 1;
    rgb[swap] = tt.palette[254] & 0x0FFF;
    rgb[swap ^ 1] = tt.palette[255] & 0x0FFF;
}

void tt_render_line_rgb565(int y, uint16_t *dst)
{
    if (ST_FALCON()) {
        falcon_render_line_rgb565(y, dst);
        return;
    }
    if (!tf.ready) {
        tt_frame_start();
    }
    int w = tf.width, h = tf.height, planes = tf.planes;
    if (y < 0 || y >= h) {
        return;
    }
    uint32_t line_bytes = tf.line_bytes;
    uint32_t addr = tf.base + (uint32_t)y * line_bytes;
    if (addr + line_bytes > st.ram_size) {
        memset(dst, 0, (size_t)w * sizeof(uint16_t));
        return;
    }
    if (planes == 1) {
        uint16_t rgb[2];
        mono_colours(tf.mode, rgb);
        uint16_t paper = tt_rgb565(rgb[0]), ink = tt_rgb565(rgb[1]);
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
    if (ST_FALCON()) {
        falcon_render_rgb565(dst, stride);
        return;
    }
    if (!tf.ready) {
        tt_frame_start();
    }
    for (int y = 0; y < tf.height; y++, dst += stride) {
        tt_render_line_rgb565(y, dst);
    }
}

/* The colours the mode shows, as $0RGB (4 bits a gun): TT Low's 256, the
 * bank's 16 (ST Low, TT Medium) or 4 (ST Medium), ST High's and TT High's
 * two (paper, then ink: mono_colours()); how many. Plain copies, for the
 * front end's status on its own task
 */
int st_tt_palette(uint16_t rgb[256])
{
    int w, h, planes;
    mode_geometry(&w, &h, &planes);
    if (planes == 1) {
        mono_colours(tt_mode(), rgb);
        return 2;
    }
    const uint16_t *pal = planes == 8 ? tt.palette : &tt.palette[(tt.mode & 15) * 16];
    int n = 1 << planes;
    for (int i = 0; i < n; i++) {
        rgb[i] = pal[i] & 0x0FFF;
    }
    return n;
}

/* Every term only grows: the picture's geometry, its registers' writes
 * (palette, mode, base) and the writes into its screen memory
 */
uint32_t tt_screen_signature(void)
{
    if (ST_FALCON()) {
        return falcon_screen_signature();
    }
    return tf.geometry + tt.changes + video_window.total;
}

/* A line's key: the frame's geometry and register writes, and the writes
 * into the line's 512-byte pieces of screen memory (video_wrote())
 */
uint32_t tt_line_key(int y)
{
    if (ST_FALCON()) {
        return falcon_line_key(y);
    }
    uint32_t key = tf.geometry + tt.changes;
    if (!tf.ready || y < 0 || y >= tf.height) {
        return key;
    }
    uint32_t addr = tf.base + (uint32_t)y * tf.line_bytes;
    if (addr < video_window.lo) {
        return key;
    }
    uint32_t start = addr - video_window.lo, end = start + tf.line_bytes;
    end = end > video_window.len ? video_window.len : end;
    for (uint32_t p = start >> VIDEO_PIECE_SHIFT; start < end && p <= (end - 1) >> VIDEO_PIECE_SHIFT; p++) {
        key += video_window.written[p];
    }
    return key;
}

#else
typedef int tt_unused;                      /* (not a TT build: nothing here) */
#endif
