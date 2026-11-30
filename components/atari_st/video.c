/*
 * STE shifter + video timing ($FF8200-$FF82FF) and screen rendering.
 */
#include <string.h>
#include "m68k.h"
#include "st_internal.h"

static struct {
    uint8_t base_hi, base_mid, base_lo;     /* $FF8201, $FF8203, $FF820D */
    uint8_t sync;                           /* $FF820A: bit 1 = 50 Hz */
    uint8_t shift_mode;                     /* $FF8260: 0 low, 1 medium, 2 high */
    uint8_t line_offset;                    /* $FF820F: extra words per line */
    uint8_t hscroll;                        /* $FF8265 */
    uint16_t palette[16];                   /* $FF8240-$FF825F */

    /* Latched at the start of the frame */
    uint32_t frame_base;
    uint8_t frame_mode;
    uint8_t frame_line_offset;
    uint8_t frame_hscroll;
    int hz;

    uint32_t pal_version;                   /* bumped by a palette write that changes it */
} vid;

/* Each visible line's colours as it was shown (raster colours change them
 * between lines), and how often they changed (16 KB: PSRAM on the boards)
 */
#define MAX_LINES   400
static struct lines {
    uint16_t pal[MAX_LINES][16];
    uint32_t seen[MAX_LINES];               /* the palette version copied */
    uint32_t changes[MAX_LINES];
} *s_lines;
static uint32_t s_pal_changes;              /* all lines' */

/* The frame's base, mode, line offset, fine scroll and memory: changes */
static uint32_t s_geometry;
static uint32_t s_last_geometry[4];

video_window_t video_window;

void video_reset(void)
{
    memset(&vid, 0, sizeof(vid));
    if (s_lines == NULL) {
        s_lines = ST_PSRAM_CALLOC(sizeof(*s_lines));
    }
    if (s_lines != NULL) {
        memset(s_lines->seen, 0xFF, sizeof(s_lines->seen));    /* (copied at the next frame) */
    }
    vid.shift_mode = st.monitor == ST_MONITOR_MONO ? 2 : 0;
    vid.sync = 0x02;
    video_start_frame();
}

static void update_window(void);

static int bytes_per_line(uint8_t mode)
{
    return mode == 2 ? 80 : 160;
}

/* The bytes from one line's start to the next's. With fine scroll the
 * shifter reads one 16-pixel group more (a word a plane: 8 bytes in low
 * resolution, 4 in medium, 2 in high); the line offset (words) skips the rest
 * of a wider picture, so programs take those words off it.
 */
static int line_stride(void)
{
    int extra = vid.frame_hscroll ? (vid.frame_mode == 0 ? 8 : vid.frame_mode == 1 ? 4 : 2) : 0;
    return bytes_per_line(vid.frame_mode) + extra + vid.frame_line_offset * 2;
}

void video_start_frame(void)
{
    vid.frame_base = ((uint32_t)vid.base_hi << 16) | (vid.base_mid << 8) | (vid.base_lo & 0xFE);
    vid.frame_mode = vid.shift_mode & 3;
    vid.frame_line_offset = vid.line_offset;
    vid.frame_hscroll = vid.hscroll;
    update_window();

    if (st.monitor == ST_MONITOR_MONO) {
        /* SM124: 71.2 Hz, 400 lines */
        st.line_cycles = 224;
        st.lines_per_frame = 501;
        st.first_visible_line = 34;
        st.visible_lines = 400;
        vid.hz = 71;
    } else if (vid.sync & 0x02) {
        st.line_cycles = 512;
        st.lines_per_frame = 313;
        st.first_visible_line = 63;
        st.visible_lines = 200;
        vid.hz = 50;
    } else {
        st.line_cycles = 508;
        st.lines_per_frame = 263;
        st.first_visible_line = 34;
        st.visible_lines = 200;
        vid.hz = 60;
    }
}

/* Display enable within a line, in bus cycles from the line's start (where
 * HBL is raised): 320 cycles in colour, 160 in monochrome
 */
#define DE_START_50     56
#define DE_START_60     52
#define DE_START_71     0

/* Video address counter: where the shifter is reading right now. While
 * display enable is on the MMU fetches a word every 4 cycles (a colour
 * line's 160 bytes in 320 cycles, a monochrome one's 80 in 160); with fine
 * scroll one 16-pixel group more, fetched before (16 cycles earlier in low
 * resolution). Outside it the counter stands: at the line's start before,
 * at the next line's (the line offset added) after; at the frame's base in
 * the top border, past the last line in the bottom one. Demos sync to it
 * and loaders decode with it (tools/vcprobe.py: as Hatari's)
 */
static uint32_t video_counter(void)
{
    int visible = st.line - st.first_visible_line;
    int stride = line_stride();
    if (visible < 0) {
        return vid.frame_base;
    }
    if (visible >= st.visible_lines) {
        return vid.frame_base + st.visible_lines * stride;
    }
    uint32_t line = vid.frame_base + visible * stride;
    int extra = vid.frame_hscroll ? (vid.frame_mode == 0 ? 8 : vid.frame_mode == 1 ? 4 : 2) : 0;
    int bytes = bytes_per_line(vid.frame_mode) + extra;
    int start = (st.monitor == ST_MONITOR_MONO ? DE_START_71 : vid.hz == 60 ? DE_START_60 : DE_START_50) -
                extra * 2;
    int c = st_access_cycle_in_line() - start;
    if (c < 0) {
        return line;
    }
    int fetched = c / 4 * 2;                /* (a read in display enable's first 4 cycles sees none) */
    return fetched >= bytes ? line + stride : line + fetched;
}

uint8_t video_read(uint32_t a)
{
    if (a >= 0xFF8240 && a < 0xFF8260) {
        uint16_t c = vid.palette[(a - 0xFF8240) >> 1];
        return (a & 1) ? (c & 0xFF) : (c >> 8);
    }
    switch (a) {
    case 0xFF8201: return vid.base_hi;
    case 0xFF8203: return vid.base_mid;
    case 0xFF820D: return vid.base_lo;
    case 0xFF8205: return video_counter() >> 16;
    case 0xFF8207: return video_counter() >> 8;
    case 0xFF8209: return video_counter();
    case 0xFF820A: return vid.sync | 0xFC;
    case 0xFF820F: return vid.line_offset;
    case 0xFF8260: return vid.shift_mode | 0xFC;
    case 0xFF8265: return vid.hscroll;
    }
    return 0xFF;
}

void video_write(uint32_t a, uint8_t v)
{
    if (a >= 0xFF8240 && a < 0xFF8260) {
        uint16_t *c = &vid.palette[(a - 0xFF8240) >> 1];
        uint16_t was = *c;
        if (a & 1) {
            *c = (*c & 0xFF00) | v;
        } else {
            *c = (*c & 0x00FF) | ((v & 0x0F) << 8);
        }
        vid.pal_version += *c != was;
        if (s_lines == NULL && *c != was) {
            s_geometry++;           /* (no lines' colours: every line drawn again) */
        }
        return;
    }
    switch (a) {
    case 0xFF8201:
        vid.base_hi = v & 0x3F;
        vid.base_lo = 0;        /* STE: writing the high/mid byte clears the low byte */
        break;
    case 0xFF8203:
        vid.base_mid = v;
        vid.base_lo = 0;
        break;
    case 0xFF820D:
        vid.base_lo = v & 0xFE;
        break;
    case 0xFF820A:
        vid.sync = v & 0x03;
        break;
    case 0xFF820F:
        vid.line_offset = v;
        break;
    case 0xFF8260: {
        uint8_t mode = (v & 3) == 3 ? 0 : (v & 3);
        if (st.any_resolution) {
            /* Multisync: the monitor follows the mode */
            st_set_monitor(mode == 2 ? ST_MONITOR_MONO : ST_MONITOR_COLOR);
            vid.shift_mode = mode;
        } else if (st.monitor != ST_MONITOR_MONO) {
            vid.shift_mode = mode;
        }
        break;
    }
    case 0xFF8265:
        vid.hscroll = v & 0x0F;
        break;
    }
}

void st_get_screen_mode(st_screen_mode_t *mode)
{
    switch (vid.frame_mode) {
    case 0:
        *mode = (st_screen_mode_t){ 320, 200, 4, vid.hz };
        break;
    case 1:
        *mode = (st_screen_mode_t){ 640, 200, 2, vid.hz };
        break;
    default:
        *mode = (st_screen_mode_t){ 640, 400, 1, vid.hz };
        break;
    }
}

/* The screen memory the frame shows (the line keys count writes there) and
 * whether its geometry changed
 */
static void update_window(void)
{
    st_screen_mode_t mode;
    st_get_screen_mode(&mode);
    uint32_t lo = vid.frame_base, len = 0;
    if (lo < st.ram_size) {
        /* (the last line's group read ahead for fine scroll included) */
        len = mode.height * line_stride() + 8;
        len = len > st.ram_size - lo ? st.ram_size - lo : len;
        len = len > (VIDEO_PIECES << VIDEO_PIECE_SHIFT) ? VIDEO_PIECES << VIDEO_PIECE_SHIFT : len;
    }
    uint32_t g[4] = { lo, len, vid.frame_mode | vid.frame_hscroll << 8 | vid.frame_line_offset << 16,
                      (uint32_t)st.visible_lines };
    if (memcmp(g, s_last_geometry, sizeof(g)) != 0) {
        memcpy(s_last_geometry, g, sizeof(g));
        video_window.lo = lo;
        video_window.len = len;
        __atomic_signal_fence(__ATOMIC_RELEASE);
        s_geometry++;
    }
}

void video_wrote_range(uint32_t a, uint32_t len)
{
    for (uint32_t i = 0; i < len; i += 1 << VIDEO_PIECE_SHIFT) {
        video_wrote(a + i);
    }
    if (len) {
        video_wrote(a + len - 1);
    }
}

void video_line_end(int y)
{
    if (s_lines == NULL || y >= MAX_LINES || s_lines->seen[y] == vid.pal_version) {
        return;
    }
    s_lines->seen[y] = vid.pal_version;
    if (memcmp(s_lines->pal[y], vid.palette, sizeof(vid.palette)) != 0) {
        memcpy(s_lines->pal[y], vid.palette, sizeof(vid.palette));
        __atomic_signal_fence(__ATOMIC_RELEASE);
        s_lines->changes[y]++;
        s_pal_changes++;
    }
}

void st_get_video_status(st_video_status_t *status)
{
    status->mode = vid.frame_mode;
    status->hz = vid.hz;
    status->base = vid.frame_base;
    status->line_offset = vid.frame_line_offset;
    status->hscroll = vid.hscroll;
    memcpy(status->palette, vid.palette, sizeof(status->palette));
}

/* STE colour nibble: bit 3 is the least significant bit of a 4-bit level */
static uint16_t ste_to_rgb565(uint16_t c)
{
    unsigned r = ((c >> 7) & 0x0E) | ((c >> 11) & 1);
    unsigned g = ((c >> 3) & 0x0E) | ((c >> 7) & 1);
    unsigned b = ((c << 1) & 0x0E) | ((c >> 3) & 1);
    return ((r << 1 | r >> 3) << 11) | ((g << 2 | g >> 2) << 5) | (b << 1 | b >> 3);
}

static inline uint16_t screen_word(uint32_t a)
{
    return a < st.ram_size ? *(const uint16_t *)(st.ram + a) : 0;
}

/* A line's palette as RGB565 for the current mode */
static void line_colors(uint16_t colors[16], int planes, const uint16_t *palette)
{
    if (planes == 1) {
        /* Mono: palette 0 bit 0 selects normal (white paper) or inverted */
        bool white_paper = palette[0] & 1;
        colors[0] = white_paper ? 0xFFFF : 0x0000;
        colors[1] = white_paper ? 0x0000 : 0xFFFF;
    } else {
        for (int i = 0; i < 16; i++) {
            colors[i] = ste_to_rgb565(palette[i]);
        }
    }
}

/* Four consecutive pixels, one palette index per nibble. */
static const uint16_t spread[16] = {
    0x0000, 0x1000, 0x0100, 0x1100,
    0x0010, 0x1010, 0x0110, 0x1110,
    0x0001, 0x1001, 0x0101, 0x1101,
    0x0011, 0x1011, 0x0111, 0x1111,
};

/* A plane's word for the 16 pixels from group's: with fine scroll the
 * word moved left by hs pixels, the next group's word filling in
 */
static inline uint16_t plane_word(uint32_t group, int plane, int group_bytes, int hs)
{
    uint16_t w = screen_word(group + plane * 2);
    if (hs) {
        w = (uint16_t)(w << hs) | (screen_word(group + group_bytes + plane * 2) >> (16 - hs));
    }
    return w;
}

static void render_line(int y, uint16_t *out, const uint16_t colors[16], const st_screen_mode_t *mode)
{
    int planes = mode->planes;
    int hs = vid.frame_hscroll;
    uint32_t addr = vid.frame_base + y * line_stride();

    if (planes == 4) {
        for (int x = 0; x < mode->width; x += 16) {
            uint32_t group = addr + (x / 16) * 8;
            uint16_t p[4];
            for (int i = 0; i < 4; i++) {
                p[i] = plane_word(group, i, 8, hs);
            }
            for (int shift = 12; shift >= 0; shift -= 4) {
                unsigned indexes = spread[(p[0] >> shift) & 15] |
                                   (spread[(p[1] >> shift) & 15] << 1) |
                                   (spread[(p[2] >> shift) & 15] << 2) |
                                   (spread[(p[3] >> shift) & 15] << 3);
                *out++ = colors[indexes & 15];
                *out++ = colors[(indexes >> 4) & 15];
                *out++ = colors[(indexes >> 8) & 15];
                *out++ = colors[indexes >> 12];
            }
        }
        return;
    }

    if (planes == 2) {
        for (int x = 0; x < mode->width; x += 16) {
            uint32_t group = addr + (x / 16) * 4;
            uint16_t p0 = plane_word(group, 0, 4, hs);
            uint16_t p1 = plane_word(group, 1, 4, hs);
            for (int shift = 12; shift >= 0; shift -= 4) {
                unsigned indexes = spread[(p0 >> shift) & 15] |
                                   (spread[(p1 >> shift) & 15] << 1);
                *out++ = colors[indexes & 15];
                *out++ = colors[(indexes >> 4) & 15];
                *out++ = colors[(indexes >> 8) & 15];
                *out++ = colors[indexes >> 12];
            }
        }
        return;
    }

    for (int x = 0; x < mode->width; x += 16) {
        uint16_t word = plane_word(addr + (x / 16) * 2, 0, 2, hs);
        for (int bit = 15; bit >= 0; bit--) {
            *out++ = colors[(word >> bit) & 1];
        }
    }
}

/* Line y's colours: as it was shown (the palette now without the tables) */
static const uint16_t *line_palette(int y)
{
    return s_lines != NULL ? s_lines->pal[y < MAX_LINES ? y : MAX_LINES - 1] : vid.palette;
}

void st_render_line_rgb565(int y, uint16_t *dst)
{
    st_screen_mode_t mode;
    uint16_t colors[16];
    st_get_screen_mode(&mode);
    line_colors(colors, mode.planes, line_palette(y));
    render_line(y, dst, colors, &mode);
}

void st_render_rgb565(uint16_t *dst, int stride)
{
    st_screen_mode_t mode;
    uint16_t colors[16];
    st_get_screen_mode(&mode);
    for (int y = 0; y < mode.height; y++, dst += stride) {
        line_colors(colors, mode.planes, line_palette(y));
        render_line(y, dst, colors, &mode);
    }
}

/* Every term only grows: a change anywhere gives another value */
uint32_t st_screen_signature(void)
{
    return s_geometry + s_pal_changes + video_window.total;
}

uint32_t st_line_key(int y)
{
    st_screen_mode_t mode;
    st_get_screen_mode(&mode);
    uint32_t key = s_geometry;
    if (y < 0 || y >= mode.height || y >= MAX_LINES) {
        return key;
    }
    key += s_lines != NULL ? s_lines->changes[y] : 0;
    int extra = vid.frame_hscroll ? mode.planes * 2 : 0;
    uint32_t start = y * line_stride(), end = start + bytes_per_line(vid.frame_mode) + extra;
    uint32_t len = video_window.len;
    end = end > len ? len : end;
    for (uint32_t p = start >> VIDEO_PIECE_SHIFT; start < end && p <= (end - 1) >> VIDEO_PIECE_SHIFT; p++) {
        key += video_window.written[p];
    }
    return key;
}
