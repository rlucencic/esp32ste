/*
 * The Atari Falcon030's own hardware, for ST_TT builds only (sdltt and the
 * host's tt_host): the boards' component lists leave this file out; sdlste
 * compiles it empty. The Falcon is the ST core with a 68030 at 16 MHz
 * (Musashi's M68K_68030, no FPU) on a 16-bit bus with 24 address lines
 * (mem.c: the 16 MB space repeats through the 4 GB), up to 14 MB of
 * ST-RAM, TOS 4.0x at $E00000, the ST's MFP, ACIAs, YM2149, DMA chip and
 * blitter, the TT's SCC and MC146818 (tt.c, tt_rtc.c; the clock's
 * interrupt isn't wired), and here:
 *
 *   $FF8006          the monitor and memory configuration (read only:
 *                    the monitor in bits 7-6, the memory in 5, 4 and 1)
 *   $FF8007          the bus control: bit 0 the 68030 at 16 MHz, bit 2 the
 *                    blitter at 16 MHz, bit 5 the Falcon's bus (not the
 *                    STE's), bit 6 a warm start (kept through resets)
 *   $FF8200-$FF82C3  the Videl: video base, counter, sync, line offset and
 *                    width, the ST palette and shift mode, fine scroll, the
 *                    Falcon shift mode (SPSHIFT), the horizontal and
 *                    vertical counters and timers, VCO and VMD
 *   $FF9200          (its high byte) the configuration switches: $BF
 *   $FF9800-$FF9BFF  the Falcon palette, 256 longs: R, G, 0, B (6 bits a
 *                    gun in each byte's top bits)
 *   $FFA200-$FFA207  the DSP's host interface: falcon_dsp.c
 *
 * The picture: the frame as the Videl's registers are when it begins (no
 * raster tricks), its size worked out from them as Hatari does it (the
 * line width in words times 16 over the bits a pixel; the vertical display
 * between VDB and VDE in half-lines, halved again for doubled lines), no
 * borders; 1, 2, 4 and 8 planes and 16-bit true colour (5-6-5, the RGB565
 * the front end draws in), the ST palette after a write to the ST shift
 * mode, the Falcon's after one to SPSHIFT. The timing: the line rate from
 * HHT and the pixel clock (VCO: 25.175 MHz for VGA, 32 MHz otherwise),
 * the frame's lines from VFT (half-lines), the rate rounded to the whole
 * hertz sdlemu paces by; Timer B's event at display enable's end on each
 * scan line shown.
 *
 * Begun 2026-12-17, enough for TOS 4.04 to reach its desktop; the DSP,
 * the sound matrix, IDE and SCSI are sdltt's TODO.md.
 */
#include <string.h>
#include "st_internal.h"

#ifdef ST_TT

#define MON_MONO    0x00                /* $FF8006 bits 7-6 */
#define MON_RGB     0x40
#define MON_VGA     0x80
#define MON_TV      0xC0

#define VGA_CLOCK   25175000u
#define RGB_CLOCK   32084988u           /* (the PAL Falcon's) */

static struct {
    uint8_t monitor;                    /* $FF8006's bits 7-6 */
    uint8_t bus;                        /* $FF8007 */

    /* The Videl */
    uint32_t base;                      /* $FF8201, $FF8203, $FF820D */
    uint8_t sync;                       /* $FF820A (bits 1-0) */
    uint16_t line_offset;               /* $FF820E (9 bits): words after each line */
    uint16_t line_width;                /* $FF8210 (10 bits): a line's words */
    uint16_t st_palette[16];            /* $FF8240: the STE's $0RGB (each gun's bit 3 its lowest) */
    uint8_t st_shift;                   /* $FF8260 (bits 1-0) */
    uint8_t hscroll_hi, hscroll;        /* $FF8264, $FF8265 (bits 3-0) */
    uint16_t spshift;                   /* $FF8266 */
    bool st_shifter;                    /* the ST shift mode written since SPSHIFT: its planes, its palette */
    uint16_t h[9];                      /* $FF8280-$FF8290: HHC, HHT, HBB, HBE, HDB, HDE, HSS, HFS, HEE */
    uint16_t v[7];                      /* $FF82A0-$FF82AC: VFC, VFT, VBB, VBE, VDB, VDE, VSS */
    uint16_t vco, vmd;                  /* $FF82C0, $FF82C2 */
    uint32_t palette[256];              /* $FF9800: RRRRRR00 GGGGGG00 00000000 BBBBBB00 */
    uint32_t changes;                   /* the picture's register writes: the signature */
} fv;

enum { HHC, HHT, HBB, HBE, HDB, HDE, HSS, HFS, HEE };
enum { VFC, VFT, VBB, VBE, VDB, VDE, VSS };

/* The frame as it began */
static struct {
    bool ready;
    int width, height, bpp;
    uint32_t base, stride;              /* bytes from a line to the next */
    int hscroll;
    bool st_palette;
    int hz, lines, line_cycles, first, shown, repeat;   /* repeat: scan lines a picture line */
    int videl_load;                     /* st_videl_load on a line shown */
    uint32_t geometry;                  /* bumped when the picture's place or shape changes */
    uint16_t rgb[256];                  /* its colours as RGB565 (the palette's writes redo them) */
    bool rgb_stale;
} ff;

static uint8_t monitor_bits(st_falcon_monitor_t m)
{
    switch (m) {
    case ST_FALCON_RGB:  return MON_RGB;
    case ST_FALCON_TV:   return MON_TV;
    case ST_FALCON_MONO: return MON_MONO;
    default:             return MON_VGA;
    }
}

/* $FF8006's memory bits by the ST-RAM's size (Hatari's: TOS 4 reads them
 * at a cold start; bits 3-2 the ROM's 2 waits)
 */
static uint8_t memory_bits(uint32_t ram_size)
{
    if (ram_size >= 14u << 20) {
        return 0x26;
    }
    if (ram_size >= 8u << 20) {
        return 0x24;
    }
    if (ram_size >= 4u << 20) {
        return 0x16;
    }
    if (ram_size >= 2u << 20) {
        return 0x14;
    }
    return ram_size >= 1u << 20 ? 0x06 : 0x04;
}

void falcon_set_monitor(st_falcon_monitor_t m)
{
    fv.monitor = monitor_bits(m);
    st_set_monitor(m == ST_FALCON_MONO ? ST_MONITOR_MONO : ST_MONITOR_COLOR);
}

/* The RESET line (power-on, the RESET instruction): the Videl keeps its
 * timing and base (TOS sets them again), the line offset and fine scroll
 * go to 0 and the Falcon palette is the one shown, as Hatari has it
 */
void falcon_reset(void)
{
    fv.line_offset = 0;
    fv.hscroll = fv.hscroll_hi = 0;
    fv.st_shifter = false;
    ff.rgb_stale = true;
    fv.changes++;
}

/* Power-on (st_reset()): every register 0, a cold start (the bus
 * control's warm bit clear), 16 MHz and the Falcon's bus
 */
void falcon_power_on(void)
{
    uint8_t monitor = fv.monitor;
    memset(&fv, 0, sizeof(fv));
    fv.monitor = monitor;
    fv.bus = 0x21;
    ff.ready = false;
    falcon_reset();
}

/* ---- The frame ---- */

static bool vga(void)
{
    return fv.monitor == MON_VGA;
}

static int screen_bpp(void)
{
    if (fv.spshift & 0x400) {
        return 1;
    }
    if (fv.spshift & 0x100) {
        return 16;
    }
    if (fv.spshift & 0x010) {
        return 8;
    }
    if (!fv.st_shifter) {
        return 4;
    }
    return fv.st_shift == 0 ? 4 : fv.st_shift == 1 ? 2 : 1;
}

/* The line rate: HHT counts the line in units of two dividers of the pixel
 * clock (VCO bit 2: 25.175 MHz, else 32 MHz): 16 in the ST modes on any
 * monitor (VGA's ST Low: HHT $17, 31.47 kHz), else by VMD's pixel width
 * (bits 3-2: VGA 4 or 2, RGB 4, 2 or 1). Hatari's reading of the
 * registers TOS sets (VGA 640 x 480: HHT $C6, 31.47 kHz), but the ST
 * modes' 16 before the monitor's, which Hatari has the other way round
 * (its VGA ST Low comes out at 252 kHz)
 */
static uint32_t line_rate(void)
{
    unsigned vdm = fv.vmd & 0xC;
    unsigned cycles = vdm == 0 ? 4 : vdm == 4 ? 2 : 1;
    unsigned divider = fv.st_shifter ? 16 : vga() ? (vdm == 0 ? 4 : 2) : cycles;
    uint32_t clock = (fv.vco & 4) ? VGA_CLOCK : RGB_CLOCK;
    unsigned hht = fv.h[HHT] & 0x1FF;
    return clock / (2u * divider * (hht + 2));
}

static void mode_geometry(int *w, int *h, int *bpp)
{
    *bpp = screen_bpp();
    *w = (fv.line_width & 0x3FF) * 16 / *bpp;
    while (*w > 2048) {
        *w /= 2;
    }
    int vdb = fv.v[VDB] & 0x7FF, vde = fv.v[VDE] & 0x7FF;
    int y = vde > vdb ? vde - vdb : 0;
    if (!(fv.vmd & 2)) {
        y >>= 1;                        /* (half-lines, but interlaced) */
    }
    if (fv.vmd & 1) {
        y >>= 1;                        /* (lines doubled) */
    }
    *h = y;
}

static void rgb_update(void)
{
    if (ff.st_palette) {
        for (int i = 0; i < 16; i++) {
            uint16_t c = fv.st_palette[i];
            unsigned r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
            r = ((r & 7) << 1) | (r >> 3);
            g = ((g & 7) << 1) | (g >> 3);
            b = ((b & 7) << 1) | (b >> 3);
            ff.rgb[i] = (uint16_t)((((r << 1) | (r >> 3)) << 11) | (((g << 2) | (g >> 2)) << 5) | ((b << 1) | (b >> 3)));
        }
    } else {
        for (int i = 0; i < 256; i++) {
            uint32_t c = fv.palette[i];
            unsigned r = (c >> 26) & 63, g = (c >> 18) & 63, b = (c >> 2) & 63;
            ff.rgb[i] = (uint16_t)(((r >> 1) << 11) | (g << 5) | (b >> 1));
        }
    }
    ff.rgb_stale = false;
}

/* Colours line by line (2026-12-17): a palette written during a frame
 * takes effect from the next scan line (a Timer B handler's at a line's
 * end, a VBL handler's: Obsession's table and its panel below each have
 * their own; the whole frame was drawn with the last one). Each frame
 * keeps a copy of the colours (RGB565) from each line where they changed,
 * the presenter drawing the last finished frame's (`s_pal[s_pal_done]`)
 * while the next one is made; a line's key has its copy's checksum. */
#define PAL_COPIES  64
typedef struct {
    int n;
    int line[PAL_COPIES];               /* the scan line it begins at */
    uint32_t sum[PAL_COPIES];
    uint16_t rgb[PAL_COPIES][256];
} pal_frame_t;
static pal_frame_t s_pal[2];
static int s_pal_done = -1;             /* the set the presenter draws from (-1: none yet) */
static int s_pal_now;                   /* the set being made */

static void pal_copy(int line)
{
    if (ff.rgb_stale) {
        rgb_update();
    }
    pal_frame_t *f = &s_pal[s_pal_now];
    int i = f->n < PAL_COPIES ? f->n++ : PAL_COPIES - 1;
    memcpy(f->rgb[i], ff.rgb, sizeof(ff.rgb));
    uint32_t sum = 0;
    for (int k = 0; k < 256; k++) {
        sum = sum * 31 + ff.rgb[k];
    }
    f->line[i] = line;
    f->sum[i] = sum;
}

/* Each Falcon line's start (st.c): colours changed since the last copy */
void falcon_line_start(int line)
{
    if (ff.rgb_stale && line > 0) {
        pal_copy(line);
    }
}

/* The colours a picture row is drawn with, and their checksum */
static const uint16_t *row_colours(int y, uint32_t *sum)
{
    if (s_pal_done < 0) {
        if (ff.rgb_stale) {
            rgb_update();
        }
        *sum = 0;
        return ff.rgb;
    }
    const pal_frame_t *f = &s_pal[s_pal_done];
    int line = ff.first + y * ff.repeat, i = 0;
    while (i + 1 < f->n && f->line[i + 1] <= line) {
        i++;
    }
    *sum = f->sum[i];
    return f->rgb[i];
}

void falcon_frame_start(void)
{
    int w, h, bpp;
    mode_geometry(&w, &h, &bpp);

    /* The timing: lines of the line rate, VFT's half-lines a frame; until
     * TOS has set them, the monitor's own (VGA 60 Hz, RGB 50, mono 71)
     */
    uint32_t hfreq = line_rate();
    int vft = fv.v[VFT] & 0x7FF;
    int lines = (vft + 1) / 2;
    if (fv.h[HHT] == 0 || vft < 200 || hfreq < 10000 || hfreq > 40000) {
        bool mono = fv.monitor == MON_MONO;
        hfreq = vga() ? 31469 : mono ? 35714 : 15625;
        lines = vga() ? 525 : mono ? 501 : 313;
    }
    int hz = (int)((hfreq + lines / 2) / lines);
    hz = hz < 40 ? 40 : hz > 100 ? 100 : hz;
    ff.hz = hz;
    ff.lines = lines;
    ff.line_cycles = (int)((ST_CPU_HZ + hz * lines / 2) / (hz * lines));
    int first = (fv.v[VDB] & 0x7FF) / 2;
    int shown = (fv.vmd & 1) ? h * 2 : h;
    if (fv.vmd & 2) {
        shown /= 2;                     /* (interlaced: a field shows every other line) */
    }
    first = first >= lines ? 0 : first;
    shown = shown > lines - first ? lines - first : shown;
    ff.first = first;
    ff.shown = h > 0 ? shown : 0;
    ff.repeat = (fv.vmd & 1) ? 2 : 1;

    /* The Videl's share of ST-RAM's bus on each scan line it shows (a
     * doubled line read again: it keeps no line): its words x TT_VIDEL /
     * 16 of the line's 16 MHz bus clocks; what's left is the CPU's, so its
     * accesses take 1 / (1 - share) of their time, L / (1 - L) more
     */
    uint32_t words = h > 0 ? (uint32_t)w * bpp / 16 : 0;
    uint32_t line_bus = 2u * 16 * (uint32_t)ff.line_cycles;
    uint32_t used = words * (uint32_t)st_tt_timing[TT_VIDEL];
    used = used > line_bus * 15 / 16 ? line_bus * 15 / 16 : used;
    ff.videl_load = line_bus > 0 ? (int)(used * 256 / (line_bus - used)) : 0;

    uint32_t base = fv.base;
    uint32_t stride = ((uint32_t)(fv.line_width & 0x3FF) + (fv.line_offset & 0x1FF)) * 2;
    if (bpp < 16 && (fv.hscroll & 15)) {
        stride += 0;                    /* (the Videl reads the extra words itself: its line width stays) */
    }
    bool st_pal = fv.st_shifter && bpp <= 4;
    /* The presenter's line keys: the screen memory the frame shows */
    uint32_t len = base < st.ram_size && h > 0 ? (uint32_t)h * stride : 0;
    len = len > st.ram_size - base ? st.ram_size - base : len;
    len = len > (VIDEO_PIECES << VIDEO_PIECE_SHIFT) ? VIDEO_PIECES << VIDEO_PIECE_SHIFT : len;
    if (!ff.ready || w != ff.width || h != ff.height || bpp != ff.bpp || base != ff.base ||
        stride != ff.stride || len != video_window.len) {
        video_window.lo = base;
        video_window.len = len;
        __atomic_signal_fence(__ATOMIC_RELEASE);
        ff.geometry++;
    }
    if (st_pal != ff.st_palette) {
        ff.rgb_stale = true;
    }
    ff.width = w;
    ff.height = h;
    ff.bpp = bpp;
    ff.base = base;
    ff.stride = stride;
    ff.hscroll = bpp < 16 ? fv.hscroll & 15 : 0;
    ff.st_palette = st_pal;
    if (ff.rgb_stale) {
        rgb_update();
    }
    if (ff.ready) {
        s_pal_done = s_pal_now;         /* (the frame just finished) */
        s_pal_now ^= 1;
    }
    s_pal[s_pal_now].n = 0;
    pal_copy(0);
    ff.ready = true;
}

int falcon_frame_lines(void)
{
    return ff.lines;
}

int falcon_line_cycles(void)
{
    return ff.line_cycles;
}

static int de_start(void)
{
    return ff.line_cycles / 8;
}

static int de_end(void)
{
    return ff.line_cycles / 8 + ff.line_cycles * 3 / 4;
}

int falcon_videl_load(int line)
{
    return line >= ff.first && line < ff.first + ff.shown ? ff.videl_load : 0;
}

int falcon_line_de_end(int line)
{
    return line >= ff.first && line < ff.first + ff.shown ? de_end() : -1;
}

/* The video counter: where the Videl reads now */
static uint32_t video_counter(void)
{
    if (!ff.ready || st.line < ff.first) {
        return fv.base;
    }
    if (st.line >= ff.first + ff.shown) {
        return ff.base + (uint32_t)ff.height * ff.stride;
    }
    uint32_t row = (uint32_t)(st.line - ff.first) / ff.repeat;
    uint32_t bytes = (uint32_t)ff.width * ff.bpp / 8;
    int c = st_bus_cycle_in_line() - de_start();
    int span = de_end() - de_start();
    c = c < 0 ? 0 : c > span ? span : c;
    return (ff.base + row * ff.stride + (uint32_t)((uint64_t)bytes * c / span)) & ~1u;
}

/* ---- Registers ---- */

static uint16_t videl_read16(uint32_t a)
{
    switch (a) {
    case 0xFF820E: return fv.line_offset & 0x1FF;
    case 0xFF8210: return fv.line_width & 0x3FF;
    case 0xFF8266: return fv.spshift;
    case 0xFF82A0: {                    /* VFC: the half-line now */
        int c = st_bus_cycle_in_line();
        return (uint16_t)(st.line * 2 + (c >= st.line_cycles / 2));
    }
    case 0xFF8280: {                    /* HHC: where in the line */
        int c = st_bus_cycle_in_line();
        return st.line_cycles > 0 ? (uint16_t)((uint32_t)c * ((fv.h[HHT] & 0x1FF) + 2) / st.line_cycles) : 0;
    }
    case 0xFF82C0: return fv.vco;
    case 0xFF82C2: return fv.vmd;
    }
    if (a >= 0xFF8240 && a <= 0xFF825E) {
        return fv.st_palette[(a - 0xFF8240) >> 1];
    }
    if (a >= 0xFF8282 && a <= 0xFF8290) {
        return fv.h[(a - 0xFF8280) >> 1];
    }
    if (a >= 0xFF82A2 && a <= 0xFF82AC) {
        return fv.v[(a - 0xFF82A0) >> 1];
    }
    return 0;
}

static uint8_t videl_read8(uint32_t a)
{
    switch (a) {
    case 0xFF8201: return fv.base >> 16;
    case 0xFF8203: return fv.base >> 8;
    case 0xFF820D: return fv.base;
    case 0xFF8205: return video_counter() >> 16;
    case 0xFF8207: return video_counter() >> 8;
    case 0xFF8209: return video_counter();
    case 0xFF820A: return fv.sync;
    case 0xFF8260: return fv.st_shift;
    case 0xFF8264: return fv.hscroll_hi;
    case 0xFF8265: return fv.hscroll;
    }
    if ((a >= 0xFF820E && a <= 0xFF8211) || (a >= 0xFF8240 && a <= 0xFF825F) || (a >= 0xFF8266 && a <= 0xFF8267) ||
        (a >= 0xFF8280 && a <= 0xFF8291) || (a >= 0xFF82A0 && a <= 0xFF82AD) || (a >= 0xFF82C0 && a <= 0xFF82C3)) {
        uint16_t w = videl_read16(a & ~1u);
        return (a & 1) ? w : w >> 8;
    }
    return a == 0xFF8200 || a == 0xFF8202 || a == 0xFF8204 || a == 0xFF8206 || a == 0xFF8208 ? 0xFF : 0;
}

/* The ST shift mode: the ST's planes and palette, and the line width and
 * video mode it stands for on this monitor (Hatari's table)
 */
static void st_shift_write(uint8_t v)
{
    fv.st_shift = v & 3;
    fv.st_shifter = true;
    switch (fv.st_shift) {
    case 0:
        fv.line_width = 0x50;
        fv.vmd = vga() ? 0x5 : 0x0;
        break;
    case 1:
        fv.line_width = 0x50;
        fv.vmd = vga() ? 0x9 : 0x4;
        break;
    case 2:
        fv.line_width = 0x28;
        fv.vmd = fv.monitor == MON_MONO ? 0x0 : vga() ? 0x8 : 0x6;
        break;
    default:
        fv.line_width = 0x50;
        fv.vmd = 0;
        break;
    }
}

static void videl_write16(uint32_t a, uint16_t v)
{
    switch (a) {
    case 0xFF820E: fv.line_offset = v & 0x1FF; return;
    case 0xFF8210: fv.line_width = v & 0x3FF; return;
    case 0xFF8266:
        fv.spshift = v & 0x07FF;
        fv.st_shifter = false;
        ff.rgb_stale = true;
        return;
    case 0xFF82C0: fv.vco = v; return;
    case 0xFF82C2: fv.vmd = v; return;
    }
    if (a >= 0xFF8240 && a <= 0xFF825E) {
        fv.st_palette[(a - 0xFF8240) >> 1] = v & 0x0FFF;
        ff.rgb_stale = true;
        return;
    }
    if (a >= 0xFF8282 && a <= 0xFF8290) {
        fv.h[(a - 0xFF8280) >> 1] = v;
        return;
    }
    if (a >= 0xFF82A2 && a <= 0xFF82AC) {
        fv.v[(a - 0xFF82A0) >> 1] = v;
        return;
    }
}

static void videl_write8(uint32_t a, uint8_t v)
{
    switch (a) {
    case 0xFF8201:                      /* (the high and middle bytes clear the low one, Hatari's) */
        fv.base = ((uint32_t)v << 16) | (fv.base & 0x00FF00);
        break;
    case 0xFF8203:
        fv.base = (fv.base & 0xFF0000) | ((uint32_t)v << 8);
        break;
    case 0xFF820D: fv.base = (fv.base & 0xFFFF00) | (v & 0xFE); break;
    case 0xFF820A: fv.sync = v & 3; break;
    case 0xFF8260: st_shift_write(v); ff.rgb_stale = true; break;
    case 0xFF8264: fv.hscroll_hi = v & 15; break;
    case 0xFF8265: fv.hscroll = v & 15; break;
    default:
        if (a >= 0xFF8240 && a <= 0xFF825F) {
            /* A byte goes to both halves, then the mask (Hatari's) */
            videl_write16(a & ~1u, (uint16_t)((v << 8) | v));
            return;                     /* (the palette: the lines' colours' checksums) */
        }
        if ((a >= 0xFF820E && a <= 0xFF8211) || (a >= 0xFF8266 && a <= 0xFF8267) || (a >= 0xFF8280 && a <= 0xFF8291) ||
            (a >= 0xFF82A0 && a <= 0xFF82AD) || (a >= 0xFF82C0 && a <= 0xFF82C3)) {
            uint16_t w = videl_read16(a & ~1u);
            if (a == 0xFF8266 || a == 0xFF8267) {
                w = fv.spshift;
            }
            w = (a & 1) ? (uint16_t)((w & 0xFF00) | v) : (uint16_t)((w & 0x00FF) | (v << 8));
            videl_write16(a & ~1u, w);
        }
        break;
    }
    fv.changes++;
}

/* True if the Falcon answers at a (its value in *v); false: the ST's map */
bool falcon_io_read8(uint32_t a, uint8_t *v)
{
    if (a == 0xFF8006) {
        *v = fv.monitor | memory_bits(st.ram_size);
        return true;
    }
    if (a == 0xFF8007) {
        *v = fv.bus;
        return true;
    }
    if (a >= 0xFF8200 && a <= 0xFF82FF) {
        *v = videl_read8(a);
        return true;
    }
    if (a >= 0xFF9800 && a <= 0xFF9BFF) {
        uint32_t c = fv.palette[(a - 0xFF9800) >> 2];
        *v = (uint8_t)(c >> (8 * (3 - (a & 3))));
        return true;
    }
    if (a >= 0xFF8900 && a <= 0xFF8943) {
        *v = falcon_snd_read(a);            /* (the sound matrix: falcon_snd.c) */
        return true;
    }
    if (a >= 0xFF8960 && a <= 0xFF8963) {
        *v = (a & 1) ? tt_rtc_read(a) : 0xFF;
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        *v = scc_read(a);                   /* (the SCC: scc.c) */
        return true;
    }
    if (a == 0xFF9200) {
        *v = 0xBF;                          /* the switches: the AJAX floppy controller, DMA sound */
        return true;
    }
    if (a >= 0xFFA200 && a <= 0xFFA207) {
        *v = falcon_dsp_read(a);            /* (the DSP's host interface: falcon_dsp.c) */
        return true;
    }
    return false;
}

bool falcon_io_write8(uint32_t a, uint8_t v)
{
    if (a == 0xFF8006) {
        return true;                        /* (read only) */
    }
    if (a == 0xFF8007) {
        fv.bus = v;
        st_want_cpu_speed(v & 1 ? 2 * ST_CPU_SPEED_8MHZ : ST_CPU_SPEED_8MHZ);
        return true;
    }
    if (a >= 0xFF8200 && a <= 0xFF82FF) {
        videl_write8(a, v);
        return true;
    }
    if (a >= 0xFF9800 && a <= 0xFF9BFF) {
        uint32_t *p = &fv.palette[(a - 0xFF9800) >> 2];
        int s = 8 * (3 - (a & 3));
        *p = ((*p & ~(0xFFu << s)) | ((uint32_t)v << s)) & 0xFCFC00FCu;
        ff.rgb_stale = true;
        return true;
    }
    if (a >= 0xFF8900 && a <= 0xFF8943) {
        falcon_snd_write(a, v);
        return true;
    }
    if (a >= 0xFF8960 && a <= 0xFF8963) {
        if (a & 1) {
            tt_rtc_write(a, v);
        }
        return true;
    }
    if (a >= 0xFF8C80 && a <= 0xFF8C87) {
        scc_write(a, v);
        return true;
    }
    if (a >= 0xFFA200 && a <= 0xFFA207) {
        falcon_dsp_write(a, v);
        return true;
    }
    return false;
}

/* A word the Falcon takes whole (the Videl's word registers and the ST
 * palette: a byte there goes to both halves); false: as two bytes, or the
 * ST's (the blitter)
 */
/* $FF8007 bit 2: the blitter at 16 MHz (TOS 4 sets it: $65) */
bool falcon_blitter_fast(void)
{
    return (fv.bus & 0x04) != 0;
}

bool falcon_io_write16(uint32_t a, uint16_t v)
{
    if ((a >= 0xFF8240 && a <= 0xFF825E) || (a >= 0xFF820E && a <= 0xFF8210) || a == 0xFF8266 ||
        (a >= 0xFF8280 && a <= 0xFF8290) || (a >= 0xFF82A0 && a <= 0xFF82AC) || a == 0xFF82C0 || a == 0xFF82C2) {
        videl_write16(a, v);
        if (!(a >= 0xFF8240 && a <= 0xFF825E)) {
            fv.changes++;                   /* (the palette: the lines' colours' checksums) */
        }
        return true;
    }
    return false;
}

/* ---- The picture ---- */

void falcon_get_screen_mode(st_screen_mode_t *mode)
{
    if (!ff.ready) {
        falcon_frame_start();
    }
    *mode = (st_screen_mode_t){ ff.width, ff.height, ff.bpp > 8 ? 16 : ff.bpp, ff.hz };
}

void falcon_render_line_rgb565(int y, uint16_t *dst)
{
    if (!ff.ready) {
        falcon_frame_start();
    }
    int w = ff.width, bpp = ff.bpp;
    if (y < 0 || y >= ff.height || w <= 0) {
        return;
    }
    uint32_t sum;
    const uint16_t *rgb = row_colours(y, &sum);
    uint32_t addr = ff.base + (uint32_t)y * ff.stride;
    uint32_t need = (uint32_t)(w + ff.hscroll + 15) / 16 * 2 * bpp;
    if (addr >= st.ram_size || need > st.ram_size - addr) {
        memset(dst, 0, (size_t)w * sizeof(uint16_t));
        return;
    }
    if (bpp == 16) {
        const uint16_t *p = (const uint16_t *)(st.ram + addr);
        for (int x = 0; x < w; x++) {
            dst[x] = p[x];                  /* (5-6-5 already) */
        }
        return;
    }
    int s = ff.hscroll;
    for (int x = 0; x < w; x++) {
        int px = x + s;
        const uint16_t *group = (const uint16_t *)(st.ram + addr + (uint32_t)(px >> 4) * 2 * bpp);
        unsigned bit = 0x8000u >> (px & 15), index = 0;
        for (int p = 0; p < bpp; p++) {
            if (group[p] & bit) {
                index |= 1u << p;
            }
        }
        dst[x] = rgb[index];
    }
}

void falcon_render_rgb565(uint16_t *dst, int stride)
{
    if (!ff.ready) {
        falcon_frame_start();
    }
    for (int y = 0; y < ff.height; y++, dst += stride) {
        falcon_render_line_rgb565(y, dst);
    }
}

int st_falcon_palette(uint32_t rgb[256])
{
    int w, h, bpp;
    mode_geometry(&w, &h, &bpp);
    if (bpp > 8) {
        return 0;
    }
    int n = 1 << bpp;
    for (int i = 0; i < n; i++) {
        if (fv.st_shifter && bpp <= 4) {
            uint16_t c = fv.st_palette[i];
            uint32_t r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
            r = ((r & 7) << 1) | (r >> 3);
            g = ((g & 7) << 1) | (g >> 3);
            b = ((b & 7) << 1) | (b >> 3);
            rgb[i] = (r * 17) << 16 | (g * 17) << 8 | b * 17;
        } else {
            uint32_t c = fv.palette[i];
            uint32_t r = (c >> 26) & 63, g = (c >> 18) & 63, b = (c >> 2) & 63;
            rgb[i] = ((r << 2) | (r >> 4)) << 16 | ((g << 2) | (g >> 4)) << 8 | ((b << 2) | (b >> 4));
        }
    }
    return n;
}

uint32_t falcon_screen_signature(void)
{
    uint32_t sum = 0;
    if (s_pal_done >= 0) {
        for (int i = 0; i < s_pal[s_pal_done].n; i++) {
            sum += s_pal[s_pal_done].sum[i];
        }
    }
    return ff.geometry + fv.changes + video_window.total + sum;
}

uint32_t falcon_line_key(int y)
{
    uint32_t key = ff.geometry + fv.changes;
    if (!ff.ready || y < 0 || y >= ff.height) {
        return key;
    }
    uint32_t sum;
    (void)row_colours(y, &sum);
    key += sum;
    uint32_t addr = ff.base + (uint32_t)y * ff.stride;
    if (addr < video_window.lo) {
        return key;
    }
    uint32_t start = addr - video_window.lo, end = start + ff.stride;
    end = end > video_window.len ? video_window.len : end;
    for (uint32_t p = start >> VIDEO_PIECE_SHIFT; start < end && p <= (end - 1) >> VIDEO_PIECE_SHIFT; p++) {
        key += video_window.written[p];
    }
    return key;
}

#else
typedef int falcon_unused;                  /* (not a TT build: nothing here) */
#endif
