/*
 * Run the STE on the host: boot a TOS image for a number of frames, log
 * progress and write the final screen as a PPM image.
 *
 *   ./st_host <tos.img> [frames] [out.ppm] [ram_kb] [mono]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <time.h>
#include "st.h"
#include "m68k.h"
#include "emudbg.h"
#include "st_internal.h"
#include "usernet.h"

/* Disassemble `count` instructions at `pc` */
static void disassemble(uint32_t pc, int count)
{
    char buf[100];
    for (int i = 0; i < count; i++) {
        #ifdef ST_TT
        unsigned int len = m68k_disassemble(buf, pc, M68K_CPU_TYPE_68030);
#else
        unsigned int len = m68k_disassemble(buf, pc, M68K_CPU_TYPE_68000);
#endif
        printf("  $%06lx  %s\n", (unsigned long)pc, buf);
        pc += len;
    }
}

static uint32_t vec_trail[40];
static uint32_t vec_frame, vec_frame_now;

/* ST_TRACE=<pc hex>:<count>: once execution reaches pc, print the next
 * count instructions
 */
static uint32_t trace_pc = 0xFFFFFFFF;
static int trace_left;


/* ST_RING=n: print the last n instructions when the run ends */
#define RING_SIZE 4096
static uint32_t ring[RING_SIZE];
static uint32_t ring_pos;

void m68k_host_instruction(unsigned int pc)
{
    /* ST_WATCH=<addr hex>: report each change of the word there, with the
     * instruction that made it
     */
    static uint32_t watch = 1;
    static uint16_t watch_val;
    if (watch == 1) {
        watch = getenv("ST_WATCH") ? strtoul(getenv("ST_WATCH"), NULL, 16) : 0;
        watch_val = st_peek16(watch);
    }
    if (watch) {
        uint16_t v = st_peek16(watch);
        if (v != watch_val) {
            printf("-- $%06lx: %04x -> %04x by\n", (unsigned long)watch, watch_val, v);
            /* ST_WATCH_TRAIL=n: also show the n instructions before */
            int trail = getenv("ST_WATCH_TRAIL") ? atoi(getenv("ST_WATCH_TRAIL")) : 1;
            for (uint32_t i = ring_pos - trail; i != ring_pos; i++) {
                disassemble(ring[i % RING_SIZE], 1);
            }
            watch_val = v;
        }
    }

    ring[ring_pos++ % RING_SIZE] = pc;

    /* ST_STOP=<pc hex>[-<end hex>][:<after frame>]: on reaching pc (or the
     * first pc in the range: a jump into data), show how we got there and exit */
    static uint32_t stop_pc = 1, stop_end;
    static int stop_after;
    if (stop_pc == 1) {
        const char *e = getenv("ST_STOP");
        char *end = NULL;
        stop_pc = e ? strtoul(e, &end, 16) : 0;
        stop_end = end && *end == '-' ? strtoul(end + 1, NULL, 16) : stop_pc;
        stop_after = e && strchr(e, ':') ? atoi(strchr(e, ':') + 1) : 0;
    }
    if (stop_pc && pc >= stop_pc && pc <= stop_end && (int)vec_frame_now > stop_after) {
        printf("-- reached $%06x at frame %lu after:\n", pc, (unsigned long)vec_frame_now);
        for (uint32_t i = ring_pos - 80; i != ring_pos; i++) {
            disassemble(ring[i % RING_SIZE], 1);
        }
        exit(0);
    }

    /* ST_GEMDOS=<frame>: log GEMDOS calls (TRAP #1) after that frame */
    static int gemdos_after = -2;
    if (gemdos_after == -2) {
        gemdos_after = getenv("ST_GEMDOS") ? atoi(getenv("ST_GEMDOS")) : -1;
    }
    if (gemdos_after >= 0 && (int)vec_frame_now > gemdos_after && st_peek16(pc) == 0x4E41) {
        uint32_t sp = m68k_get_reg(NULL, M68K_REG_A7);
        uint16_t fn = st_peek16(sp);
        char name[64] = "";
        if (fn == 0x3D || fn == 0x4E || fn == 0x3C || fn == 0x41 || fn == 0x3B || fn == 0x4B) {
            uint32_t p = ((uint32_t)st_peek16(sp + 2) << 16) | st_peek16(sp + 4);
            if (fn == 0x4B || fn == 0x3C) {
                p = ((uint32_t)st_peek16(sp + 4) << 16) | st_peek16(sp + 6);
            }
            for (int i = 0; i < 63; i++) {
                uint16_t w = st_peek16((p + i) & ~1);
                char c = ((p + i) & 1) ? (w & 0xFF) : (w >> 8);
                name[i] = c;
                if (c == 0) {
                    break;
                }
            }
        }
        printf("-- GEMDOS $%02x %s (frame %lu, PC $%06x)\n", fn, name,
               (unsigned long)vec_frame_now, pc);
    }

    /* ST_PCLOG=<pc hex>:<frame>: the line, the cycle in it, D0-D7 and A0-A6
     * each time pc is reached after that frame */
    static uint32_t pclog_pc = 1;
    static int pclog_after;
    if (pclog_pc == 1) {
        const char *e = getenv("ST_PCLOG");
        pclog_pc = e ? strtoul(e, NULL, 16) : 0;
        pclog_after = e && strchr(e, ':') ? atoi(strchr(e, ':') + 1) : 0;
    }
    if (pclog_pc && pc == pclog_pc && (int)vec_frame_now > pclog_after) {
        printf("-- $%06x frame %lu line %d cycle %d:", pc, (unsigned long)vec_frame_now, st.line,
               st_bus_cycle_in_line());
        for (int r = M68K_REG_D0; r <= M68K_REG_D7; r++) {
            printf(" %x", m68k_get_reg(NULL, r));
        }
        printf("  a");
        for (int r = M68K_REG_A0; r <= M68K_REG_A6; r++) {
            printf(" %x", m68k_get_reg(NULL, r));
        }
        uint32_t sp = m68k_get_reg(NULL, M68K_REG_A7);
        printf("  stack");
        for (int i = 0; i < 6; i++) {
            printf(" %04x", st_peek16(sp + 2 * i));
        }
        /* ST_PCLOG_MEM=a,b,...: longs there too */
        const char *m = getenv("ST_PCLOG_MEM");
        while (m && *m) {
            uint32_t addr = strtoul(m, (char **)&m, 16);
            printf("  [%x]=%04x%04x", addr, st_peek16(addr), st_peek16(addr + 2));
            if (*m == ',') {
                m++;
            }
        }
        printf("\n");
    }

    /* ST_AES=<frame>: log AES calls (TRAP #2, D0 = 200) after that frame:
     * opcode, int_in[0..1]
     */
    static int aes_after = -2;
    if (aes_after == -2) {
        aes_after = getenv("ST_AES") ? atoi(getenv("ST_AES")) : -1;
    }
    if (aes_after >= 0 && (int)vec_frame_now > aes_after && st_peek16(pc) == 0x4E42 &&
        (m68k_get_reg(NULL, M68K_REG_D0) & 0xFFFF) == 200) {
        uint32_t pb = m68k_get_reg(NULL, M68K_REG_D1);
        uint32_t control = ((uint32_t)st_peek16(pb) << 16) | st_peek16(pb + 2);
        uint32_t int_in = ((uint32_t)st_peek16(pb + 8) << 16) | st_peek16(pb + 10);
        printf("-- AES %3u (%u, %u) frame %lu\n", st_peek16(control), st_peek16(int_in),
               st_peek16(int_in + 2), (unsigned long)vec_frame_now);
    }

    /* ST_VEC=n: remember what led into exception vector n's handler, the
     * last time it was entered
     */
    static int vec = -2;
    if (vec == -2) {
        vec = getenv("ST_VEC") ? atoi(getenv("ST_VEC")) : -1;
    }
    if (vec >= 0) {
        uint32_t handler = ((uint32_t)st_peek16(vec * 4) << 16) | st_peek16(vec * 4 + 2);
        if (pc == handler && handler != 0) {
            for (int i = 0; i < 40; i++) {
                vec_trail[i] = ring[(ring_pos - 40 + i) % RING_SIZE];
            }
            vec_frame = vec_frame_now;
        }
    }
    /* ST_TRACE_FRAME=n: only start tracing after frame n */
    static int trace_after = -1;
    if (trace_after < 0) {
        trace_after = getenv("ST_TRACE_FRAME") ? atoi(getenv("ST_TRACE_FRAME")) : 0;
    }
    /* (only with ST_TRACE: a program gone wild reached the unset trace_pc) */
    if (pc == trace_pc && trace_left == 0 && (int)vec_frame_now > trace_after && getenv("ST_TRACE")) {
        trace_left = -1;
    }
    if (trace_left < 0) {
        static int count;
        if (count == 0) {
            count = atoi(strchr(getenv("ST_TRACE"), ':') + 1);
        }
        printf("%3d:%3d", st.line, st_bus_cycle_in_line());
        disassemble(pc, 1);
        if (getenv("ST_REGS")) {
            printf("           ");
            for (int r = M68K_REG_D0; r <= M68K_REG_A7; r++) {
                printf(" %c%d=%08x", r < M68K_REG_A0 ? 'D' : 'A', (r - M68K_REG_D0) & 7, m68k_get_reg(NULL, r));
            }
            printf(" SR=%04x\n", m68k_get_reg(NULL, M68K_REG_SR));
        }
        if (--count == 0) {
            trace_left = 1;
        }
    }
}

bool st_host_disk_free(const char *path, uint64_t *total, uint64_t *free_bytes)
{
    struct statvfs v;
    if (statvfs(path, &v) != 0) {
        return false;
    }
    *total = (uint64_t)v.f_blocks * v.f_frsize;
    *free_bytes = (uint64_t)v.f_bavail * v.f_frsize;
    return true;
}

static uint8_t *load_file(const char *path, uint32_t *size)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        perror(path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = malloc(*size);
    if (fread(data, 1, *size, f) != *size) {
        perror(path);
        exit(1);
    }
    fclose(f);
    return data;
}

static void write_ppm(const char *path)
{
    st_screen_mode_t mode;
    st_get_screen_mode(&mode);
    uint16_t *pixels = malloc(mode.width * mode.height * sizeof(uint16_t));
    st_render_rgb565(pixels, mode.width);

    /* Medium resolution pixels are twice as tall as wide */
    int yscale = mode.height == 200 && mode.width == 640 ? 2 : 1;
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", mode.width, mode.height * yscale);
    for (int y = 0; y < mode.height; y++) {
        for (int r = 0; r < yscale; r++) {
            for (int x = 0; x < mode.width; x++) {
                uint16_t p = pixels[y * mode.width + x];
                uint8_t rgb[3] = {
                    (p >> 11) << 3 | (p >> 13),
                    ((p >> 5) & 0x3F) << 2 | ((p >> 9) & 3),
                    (p & 0x1F) << 3 | ((p >> 2) & 7),
                };
                fwrite(rgb, 1, 3, f);
            }
        }
    }
    fclose(f);
    free(pixels);
    printf("screen %dx%d (%d planes, %d Hz) -> %s\n", mode.width, mode.height,
           mode.planes, mode.hz, path);
}

/* ST_KEYCHECK: after each frame every line rendered and compared with the
 * last time; a line whose picture changed while its key (st_line_key(),
 * the presenter's) didn't is a key that missed a change
 */
static struct {
    int w, h;
    uint32_t keys[960];                 /* (the TT's High: 1280 x 960) */
    uint16_t lines[960][1280];
    unsigned long checked, changed, missed;
} s_keys;

static void key_check(int frame)
{
    st_screen_mode_t mode;
    st_get_screen_mode(&mode);
    if (mode.width != s_keys.w || mode.height != s_keys.h) {
        s_keys.w = mode.width;
        s_keys.h = mode.height;
        for (int y = 0; y < mode.height; y++) {
            s_keys.keys[y] = st_line_key(y);
            st_render_line_rgb565(y, s_keys.lines[y]);
        }
        return;
    }
    static uint16_t line[1280];
    for (int y = 0; y < mode.height; y++) {
        uint32_t key = st_line_key(y);
        st_render_line_rgb565(y, line);
        bool differs = memcmp(line, s_keys.lines[y], mode.width * sizeof(uint16_t)) != 0;
        s_keys.checked++;
        s_keys.changed += differs;
        if (differs && key == s_keys.keys[y]) {
            if (s_keys.missed++ < 10) {
                printf("keycheck: frame %d, line %d changed, its key $%08lx didn't\n", frame, y,
                       (unsigned long)key);
            }
        }
        s_keys.keys[y] = key;
        memcpy(s_keys.lines[y], line, mode.width * sizeof(uint16_t));
    }
}

/* ST_SCRIPT=<file>: one command per line, run before the given frame:
 *   <frame> mouse <dx> <dy> <buttons>   buttons bit 0 left, bit 1 right
 *   <frame> key <hex scancode> <0|1>
 *   <frame> joy <port> <hex bits>        bit 0 up, 1 down, 2 left, 3 right, 7 fire
 *   <frame> shot <file.ppm>
 *   <frame> dump <file>                  RAM as big-endian bytes
 *   <frame> type <text>                  typed by the core (st_type(); \n Return)
 */
typedef struct {
    int frame;
    char cmd[8];
    char arg[3][64];
    char text[128];
} script_line_t;

static script_line_t script[4096];
static uint32_t ram_size_for_dump;
static int script_len;

static void load_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        perror(path);
        exit(1);
    }
    char line[256];
    while (fgets(line, sizeof(line), f) && script_len < 4096) {
        script_line_t *l = &script[script_len];
        if (sscanf(line, "%d %7s %63s %63s %63s", &l->frame, l->cmd, l->arg[0], l->arg[1],
                   l->arg[2]) >= 2) {
            const char *t = strstr(line, " type ");
            if (strcmp(l->cmd, "type") == 0 && t) {
                size_t n = 0;
                for (t += 6; *t && *t != '\n' && n < sizeof(l->text) - 1; t++) {
                    if (t[0] == '\\' && t[1] == 'n') {
                        l->text[n++] = '\n';
                        t++;
                    } else {
                        l->text[n++] = *t;
                    }
                }
                l->text[n] = 0;
            }
            script_len++;
        }
    }
    fclose(f);
}

static void run_script(int frame)
{
    for (int i = 0; i < script_len; i++) {
        script_line_t *l = &script[i];
        if (l->frame != frame) {
            continue;
        }
        if (strcmp(l->cmd, "mouse") == 0) {
            int b = atoi(l->arg[2]);
            st_ikbd_mouse(atoi(l->arg[0]), atoi(l->arg[1]), b & 1, b & 2);
        } else if (strcmp(l->cmd, "key") == 0) {
            st_ikbd_key(strtoul(l->arg[0], NULL, 16), atoi(l->arg[1]));
        } else if (strcmp(l->cmd, "type") == 0) {
            st_type(l->text);
        } else if (strcmp(l->cmd, "joy") == 0) {
            st_ikbd_joystick(atoi(l->arg[0]), strtoul(l->arg[1], NULL, 16));
        } else if (strcmp(l->cmd, "shot") == 0) {
            write_ppm(l->arg[0]);
        } else if (strcmp(l->cmd, "insert") == 0) {
            st_floppy_insert(atoi(l->arg[0]), l->arg[1]);
        } else if (strcmp(l->cmd, "eject") == 0) {
            st_floppy_eject(atoi(l->arg[0]));
        } else if (strcmp(l->cmd, "acsi") == 0) {
            if (l->arg[1][0]) {
                st_acsi_insert(atoi(l->arg[0]), l->arg[1]);
            } else {
                st_acsi_eject(atoi(l->arg[0]));
            }
        } else if (strcmp(l->cmd, "reset") == 0) {
            st_reset();
        } else if (strcmp(l->cmd, "dump") == 0) {
            FILE *f = fopen(l->arg[0], "wb");
            for (uint32_t a = 0; a < ram_size_for_dump; a += 2) {
                uint16_t w = st_peek16(a);
                uint8_t b[2] = { w >> 8, w & 0xFF };
                fwrite(b, 1, 2, f);
            }
            fclose(f);
        }
    }
}

/* ST_WAV=<file>: record the sound output */
static FILE *wav;
static uint32_t wav_frames;

static void wav_write_header(void)
{
    uint32_t bytes = wav_frames * 4;
    uint8_t h[44] = { 'R', 'I', 'F', 'F' };
    uint32_t v;
    v = 36 + bytes; memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v = 16; memcpy(h + 16, &v, 4);
    uint16_t pcm = 1, channels = 2, bits = 16, align = 4;
    memcpy(h + 20, &pcm, 2);
    memcpy(h + 22, &channels, 2);
    v = ST_AUDIO_HZ; memcpy(h + 24, &v, 4);
    v = ST_AUDIO_HZ * 4; memcpy(h + 28, &v, 4);
    memcpy(h + 32, &align, 2);
    memcpy(h + 34, &bits, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &bytes, 4);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), wav);
}

static void drain_audio(void)
{
    int16_t buf[1024 * 2];
    int n;
    while ((n = st_audio_render(buf, 1024)) > 0) {
        if (wav) {
            fwrite(buf, 4, n, wav);
            wav_frames += n;
        }
    }
}

#ifdef ST_TT
/* ST_SLIP=<line>[:<port>:<the TT's port>,...]: a serial line (modem1,
 * serial1, modem2, serial2) on esp32emu's usernet as a SLIP link (STinG,
 * MiNT-Net's slattach), the same network as ST_NET's (the guest at
 * 192.0.2.15, the gateway .2, DNS .3)
 */
enum { SLIP_NONE, SLIP_MFP, SLIP_SCC };
static usernet_t *s_slip;
static int s_slip_kind, s_slip_channel;
#endif

/* The SCC's (the Mega STE's, the TT's, the Falcon's) */
static void scc_out(int channel, uint8_t byte)
{
#ifdef ST_TT
    if (s_slip && s_slip_kind == SLIP_SCC && channel == s_slip_channel) {
        usernet_slip_from_guest(s_slip, byte);
        return;
    }
#endif
    printf("SCC %c out: $%02x '%c'\n", channel ? 'B' : 'A', byte, byte >= 32 && byte < 127 ? byte : '.');
}

/* ST_SCC_IN's text into its channel at its frame */
static void scc_in(uint32_t frame)
{
    static int channel = -1;
    static uint32_t at;
    static const char *text;
    if (channel < 0 && getenv("ST_SCC_IN")) {
        char *end;
        channel = (int)strtol(getenv("ST_SCC_IN"), &end, 10);
        at = (uint32_t)strtoul(end + 1, &end, 10);
        text = end + 1;
    }
    if (channel >= 0 && frame == at && text) {
        for (const char *p = text; *p; p++) {
            st_scc_receive(channel, (uint8_t)*p);
        }
        text = NULL;
    }
}

#ifdef ST_TT
static void mfp_out(int line, uint8_t byte)
{
    extern uint64_t st_bus_now(void);       /* (the core's: when the last bit went) */
    if (s_slip && s_slip_kind == SLIP_MFP && line == s_slip_channel) {
        usernet_slip_from_guest(s_slip, byte);
        return;
    }
    printf("%s out: $%02x '%c' at bus cycle %llu\n", line ? "Serial 1" : "Modem 1", byte,
           byte >= 32 && byte < 127 ? byte : '.', (unsigned long long)st_bus_now());
}

/* ST_MFP_IN's text into its line at its frame (from then, a byte a frame
 * while the core's queue is full)
 */
static void mfp_in(uint32_t frame)
{
    static int line = -1;
    static uint32_t at;
    static const char *text;
    if (line < 0 && getenv("ST_MFP_IN")) {
        char *end;
        line = (int)strtol(getenv("ST_MFP_IN"), &end, 10);
        at = (uint32_t)strtoul(end + 1, &end, 10);
        text = end + 1;
    }
    if (line >= 0 && frame >= at && text) {
        while (*text && st_tt_mfp_receive(line, (uint8_t)*text)) {
            text++;
        }
    }
}

#endif

/* ST_NET=1 or <port>:<the TT's port>[,...]: the VME LAN card (the TT's, the
 * Mega STE's) on esp32emu's usernet as sdltt has it (192.0.2.0/24, the gateway .2, DNS .3; the ports
 * forwarded from 127.0.0.1), its clock the emulated one (20 ms a frame);
 * ST_NET_LOG=1 prints each frame's kind
 */
static usernet_t *s_net;
static bool s_net_log;

static void net_show(const char *dir, const uint8_t *f, int len)
{
    int type = len >= 14 ? f[12] << 8 | f[13] : 0;
    printf("net %s %d bytes, type $%04x", dir, len, type);
    if (type == 0x0800 && len >= 34) {
        printf(", IP proto %d %d.%d.%d.%d -> %d.%d.%d.%d", f[23], f[26], f[27], f[28], f[29],
               f[30], f[31], f[32], f[33]);
        int ihl = (f[14] & 15) * 4;
        if ((f[23] == 6 || f[23] == 17) && len >= 18 + ihl) {
            printf(" port %d -> %d", f[14 + ihl] << 8 | f[15 + ihl], f[16 + ihl] << 8 | f[17 + ihl]);
        }
    } else if (type == 0x0806 && len >= 42) {
        printf(", ARP op %d %d.%d.%d.%d asks %d.%d.%d.%d", f[21], f[28], f[29], f[30], f[31],
               f[38], f[39], f[40], f[41]);
    }
    printf("\n");
}

static void net_send(const uint8_t *frame, int len)
{
    if (s_net_log) {
        net_show("out", frame, len);
    }
    usernet_from_guest(s_net, frame, len);
}

static void net_msg(void *ctx, const char *text)
{
    (void)ctx;
    printf("usernet: %s\n", text);
}

/* <port>:<the TT's port>[,...] into a usernet's forwards */
static void net_forwards(usernet_config_t *nc, const char *p, const char *what)
{
    while (p && *p && nc->nfwd < USERNET_FORWARDS) {
        unsigned h, g;
        if (sscanf(p, "%u:%u", &h, &g) != 2 || !h || h > 65535 || !g || g > 65535) {
            fprintf(stderr, "%s: %s: not <port>:<the TT's port>[,...]\n", what, p);
            break;
        }
        nc->fwd[nc->nfwd].host_port = (uint16_t)h;
        nc->fwd[nc->nfwd++].guest_port = (uint16_t)g;
        p = strchr(p, ',');
        p = p ? p + 1 : NULL;
    }
}

#ifdef ST_TT
static void slip_start(void)
{
    static const struct { const char *name; int kind, channel; } lines[] = {
        { "modem1", SLIP_MFP, 0 }, { "serial1", SLIP_MFP, 1 }, { "modem2", SLIP_SCC, 1 }, { "serial2", SLIP_SCC, 0 },
    };
    const char *spec = getenv("ST_SLIP");
    if (!spec) {
        return;
    }
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        size_t n = strlen(lines[i].name);
        if (strncmp(spec, lines[i].name, n) == 0 && (spec[n] == 0 || spec[n] == ':')) {
            s_slip_kind = lines[i].kind;
            s_slip_channel = lines[i].channel;
            usernet_config_t nc = { .loopback_only = true, .follow_guest = true, .log = net_msg };
            net_forwards(&nc, spec[n] == ':' ? spec + n + 1 : NULL, "ST_SLIP");
            s_slip = usernet_new(&nc);
            if (!s_slip) {
                fprintf(stderr, "ST_SLIP: usernet couldn't start\n");
            }
            return;
        }
    }
    fprintf(stderr, "ST_SLIP: %s: not modem1, serial1, modem2 or serial2[:<port>:<the TT's port>,...]\n", spec);
}
#endif

static void net_start(void)
{
#ifdef ST_TT
    slip_start();
#endif
    const char *spec = getenv("ST_NET");
    if (!spec) {
        return;
    }
    usernet_config_t nc = { .loopback_only = true, .follow_guest = true, .log = net_msg };
    net_forwards(&nc, strchr(spec, ':') ? spec : NULL, "ST_NET");
    s_net = usernet_new(&nc);
    if (!s_net) {
        fprintf(stderr, "ST_NET: usernet couldn't start\n");
        return;
    }
    s_net_log = getenv("ST_NET_LOG") != NULL;
    st_lan_tx(net_send);
}

/* Each frame: the sockets and timers, then the frames the card has room for */
static void net_frame(uint32_t frame)
{
#ifdef ST_TT
    if (s_slip) {                           /* (the line's bytes as its receiver takes them) */
        int b;
        usernet_poll(s_slip, frame * 20u);
        while ((b = usernet_slip_peek(s_slip)) >= 0 &&
               (s_slip_kind == SLIP_MFP ? st_tt_mfp_receive(s_slip_channel, (uint8_t)b)
                                        : st_scc_receive(s_slip_channel, (uint8_t)b))) {
            usernet_slip_pop(s_slip);
        }
        if (s_slip_kind == SLIP_MFP && s_slip_channel == 0) {
            st_tt_modem1_carrier(true);     /* (each frame: a reset puts the MFP's lines back) */
        }
    }
#endif
    if (!s_net) {
        return;
    }
    usernet_poll(s_net, frame * 20u);
    const uint8_t *f;
    int n;
    while ((n = usernet_peek(s_net, &f)) > 0 && st_lan_receive(f, n) != ST_LAN_BUSY) {
        if (s_net_log) {
            net_show("in", f, n);
        }
        usernet_pop(s_net);
    }
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--prepare-ahdi") == 0) {
        if (argc != 4) {
            fprintf(stderr, "usage: %s --prepare-ahdi <bootable-source.img> <output.img>\n", argv[0]);
            return 2;
        }
        if (!st_ahdi_prepare_template(argv[3], argv[2])) {
            fprintf(stderr, "Could not create %s from %s. Check the source image and that the output does not exist.\n",
                    argv[3], argv[2]);
            return 1;
        }
        return 0;
    }
    if (argc < 2) {
        fprintf(stderr, "usage: %s <tos.img> [frames] [out.ppm] [ram_kb] [mono]\n", argv[0]);
        return 1;
    }
    int frames = argc > 2 ? atoi(argv[2]) : 600;
    const char *out = argc > 3 ? argv[3] : "screen.ppm";
    uint32_t ram_size = (argc > 4 ? atoi(argv[4]) : 1024) * 1024;

    st_config_t cfg = {
        .ram = malloc(ram_size),
        .ram_size = ram_size,
        .monitor = argc > 5 && strcmp(argv[5], "mono") == 0 ? ST_MONITOR_MONO : ST_MONITOR_COLOR,
        .any_resolution = getenv("ST_ANYRES") != NULL,
        .hd_path = getenv("ST_HD"),             /* folder for drive C: */
        .hd_boot = getenv("ST_HD") != NULL,
        .no_blitter = getenv("ST_NOBLIT") != NULL,
        .start_resolution = getenv("ST_REZ") ? atoi(getenv("ST_REZ")) : -1,
        /* ST_PAL=1: TOS starts at 50 Hz (os_conf PAL), 0: at 60 Hz; unset:
         * as the image has it (Hatari's references here run a US TOS)
         */
        .start_hz = !getenv("ST_PAL") ? ST_START_AS_TOS :
                    atoi(getenv("ST_PAL")) ? ST_START_50HZ : ST_START_60HZ,
        /* ST_MODEL=st|ste|megast|megaste: the machine (the STE unset) */
        .model = !getenv("ST_MODEL") ? ST_MODEL_STE :
                 strcmp(getenv("ST_MODEL"), "st") == 0 ? ST_MODEL_ST :
                 strcmp(getenv("ST_MODEL"), "megast") == 0 ? ST_MODEL_MEGA_ST :
                 strcmp(getenv("ST_MODEL"), "megaste") == 0 ? ST_MODEL_MEGA_STE : ST_MODEL_STE,
        /* The Mega STE's VME LAN card: with ST_NET (its cable) or ST_VMELAN */
        .vme_lan = getenv("ST_NET") != NULL || getenv("ST_VMELAN") != NULL,
    };
#ifdef ST_TT
    /* tt_host (an ST_TT build): ST_MODEL=tt the TT030 (the default here),
     * ST_TTRAM=<MB> its TT-RAM (4 unset, 0 none), ST_TT_FPU=68881 a 68881
     * (its 68882 unset)
     */
    if (!getenv("ST_MODEL") || strcmp(getenv("ST_MODEL"), "tt") == 0) {
        cfg.model = ST_MODEL_TT;
        cfg.tt_ram_size = (getenv("ST_TTRAM") ? atoi(getenv("ST_TTRAM")) : 4) * 1024 * 1024;
        cfg.fpu = getenv("ST_TT_FPU") && strcmp(getenv("ST_TT_FPU"), "68881") == 0 ? ST_FPU_68881 : ST_FPU_68882;
        cfg.tt_ram = cfg.tt_ram_size ? malloc(cfg.tt_ram_size) : NULL;
    }
    /* ST_MODEL=falcon: the Falcon030, ST_FALCON_MON=vga|rgb|tv|mono (VGA) */
    if (getenv("ST_MODEL") && strcmp(getenv("ST_MODEL"), "falcon") == 0) {
        cfg.model = ST_MODEL_FALCON;
        const char *m = getenv("ST_FALCON_MON") ? getenv("ST_FALCON_MON") : "vga";
        cfg.falcon_monitor = !strcmp(m, "rgb") ? ST_FALCON_RGB : !strcmp(m, "tv") ? ST_FALCON_TV :
                             !strcmp(m, "mono") ? ST_FALCON_MONO : ST_FALCON_VGA;
        /* (ST_FALCON_FPU=1: a 68882 in the socket, 68881 a 68881) */
        cfg.fpu = !getenv("ST_FALCON_FPU") ? ST_FPU_NONE :
                  strcmp(getenv("ST_FALCON_FPU"), "68881") == 0 ? ST_FPU_68881 : ST_FPU_68882;
    }
#endif
    cfg.tos = load_file(argv[1], &cfg.tos_size);
    if (cfg.tos == NULL) {
        return 1;
    }
    cfg.rom = malloc(cfg.tos_size);
    st_audio_enable(getenv("ST_WAV") != NULL);
    /* ST_ACSI0/1=image: hard disks, there before the first reset (which
     * decides whether TOS looks for them)
     */
    for (int d = 0; d < ST_ACSI_DEVICES; d++) {
        char name[16];
        snprintf(name, sizeof(name), "ST_ACSI%d", d);
        if (getenv(name) && !st_acsi_insert(d, getenv(name))) {
            fprintf(stderr, "%s: can't use %s\n", name, getenv(name));
            return 1;
        }
    }
    /* The SCC's lines: what the machine sends printed; ST_SCC_IN=<channel
     * 0 A, 1 B>:<frame>:<text> typed into one at that frame
     */
    st_scc_tx(scc_out);
#ifdef ST_TT
    /* ST_NEWHD=<path>:<MB>: a new bootable AHDI disk from roms/ahdi.img (or
     * ST_AHDI=<template>); ST_SCSI0..6=<image>: the TT's SCSI disks
     */
    if (getenv("ST_NEWHD")) {
        char path[512];
        snprintf(path, sizeof(path), "%s", getenv("ST_NEWHD"));
        char *colon = strrchr(path, ':');
        unsigned mb = colon ? (unsigned)atoi(colon + 1) : 32;
        if (colon) {
            *colon = 0;
        }
        const char *tpl = getenv("ST_AHDI") ? getenv("ST_AHDI") : "../../../roms/ahdi.img";
        if (!st_ahdi_create(path, tpl, mb * 1024u * 1024u)) {
            fprintf(stderr, "ST_NEWHD: can't make %s from %s\n", path, tpl);
            return 1;
        }
    }
    /* The MFPs' lines likewise: ST_MFP_IN=<line 0 Modem 1, 1 Serial 1>:
     * <frame>:<text>; ST_MODEM1_CARRIER=1 sets Modem 1's DCD and CTS
     */
    st_tt_mfp_tx(mfp_out);
    extern bool st_tt_no_cache;
    st_tt_no_cache = getenv("ST_TT_NOCACHE") != NULL;
    for (int d = 0; d < ST_SCSI_DEVICES; d++) {
        char name[16];
        snprintf(name, sizeof(name), "ST_SCSI%d", d);
        if (getenv(name) && !st_scsi_insert(d, getenv(name))) {
            fprintf(stderr, "%s: can't use %s\n", name, getenv(name));
            return 1;
        }
    }
    /* ST_IDE0, ST_IDE1=<image>: the Falcon's IDE master and slave */
    for (int d = 0; d < ST_IDE_DEVICES; d++) {
        char name[16];
        snprintf(name, sizeof(name), "ST_IDE%d", d);
        if (getenv(name) && !st_ide_insert(d, getenv(name))) {
            fprintf(stderr, "%s: can't use %s\n", name, getenv(name));
            return 1;
        }
    }
#endif
    net_start();
    if (!st_init(&cfg)) {
        return 1;
    }
#ifdef ST_TT
    /* The TT's or the Falcon's memory timing (mem.c), over st_init()'s
     * defaults: ST_TT_TIMING=<ST word>,<ST long>,<TT-RAM>,<TT-RAM burst>,
     * <ROM>,<fetch> extra clocks, <blitter> (the Falcon's half bus cycles),
     * <Videl> (the Falcon's bus clocks a screen word, in sixteenths)
     * (ST_TT_NOCACHE=1 above: the caches as if off)
     */
    if (getenv("ST_TT_TIMING")) {
        extern int st_tt_timing[];
        const char *p = getenv("ST_TT_TIMING");
        for (int i = 0; i < 8 && *p; i++) {
            char *end;
            st_tt_timing[i] = (int)strtol(p, &end, 10);
            p = *end ? end + 1 : end;
        }
    }
    /* ST_VMODE=<hex>: the NVRAM's boot video mode (TOS 4's VsetMode word,
     * its bytes 28-29; the checksum over 14-61 made again)
     */
    if (getenv("ST_VMODE")) {
        uint8_t nv[ST_TT_NVRAM_SIZE];
        unsigned mode = (unsigned)strtoul(getenv("ST_VMODE"), NULL, 16);
        st_tt_nvram_get(nv);
        nv[28 - 14] = mode >> 8;
        nv[29 - 14] = mode & 0xFF;
        uint8_t sum = 0;
        for (int i = 0; i < 48; i++) {
            sum += nv[i];
        }
        nv[62 - 14] = ~sum;
        nv[63 - 14] = sum;
        st_tt_nvram_set(nv);
    }
#endif
    /* ST_FDC=fast|real|auto: the floppy's timing (st_set_floppy_timing()) */
    if (getenv("ST_FDC")) {
        const char *t = getenv("ST_FDC");
        st_set_floppy_timing(!strcmp(t, "real") ? ST_FLOPPY_REAL :
                             !strcmp(t, "auto") ? ST_FLOPPY_AUTO : ST_FLOPPY_FAST);
    }
    /* ST_CPU=<MHz>: the 68000 faster (or slower) than the STE's 8 MHz */
    if (getenv("ST_CPU")) {
        st_set_cpu_speed((unsigned)(atof(getenv("ST_CPU")) * ST_CPU_SPEED_8MHZ / 8 + 0.5));
    }

    /* ST_NEWDISK=path: write a blank disk; ST_FLOPPY_A/B=image: insert */
    if (getenv("ST_NEWDISK") && !st_floppy_create(getenv("ST_NEWDISK"))) {
        return 1;
    }
    /* ST_EPHASE=n: the E clock's phase at power-on (n bus cycles since its
     * edge as line 0 began; 8 otherwise): another boot's (a real ST's phase
     * against the video depends on how many frames its boot took)
     */
    if (getenv("ST_EPHASE")) {
        st.e_phase = atoi(getenv("ST_EPHASE")) % 10;
    }
    if (getenv("ST_FLOPPY_A")) {
        st_floppy_insert(0, getenv("ST_FLOPPY_A"));
    }
    if (getenv("ST_FLOPPY_B")) {
        st_floppy_insert(1, getenv("ST_FLOPPY_B"));
    }

    if (getenv("ST_TRACE")) {
        trace_pc = strtoul(getenv("ST_TRACE"), NULL, 16);
    }
    /* ST_BORDERS: every colour frame with its borders, as Hatari shows them */
    st_show_borders(getenv("ST_BORDERS") != NULL);

    /* ST_KEY=frame: tap the space bar at that frame */
    int key_frame = getenv("ST_KEY") ? atoi(getenv("ST_KEY")) : -1;

    ram_size_for_dump = ram_size;
    if (getenv("ST_SCRIPT")) {
        load_script(getenv("ST_SCRIPT"));
    }
    extern bool st_debug_blitter;
    st_debug_blitter = getenv("ST_BLITLOG") != NULL;
    extern bool st_debug_acsi;
    st_debug_acsi = getenv("ST_ACSILOG") != NULL;
    extern bool st_debug_fdc;
    st_debug_fdc = getenv("ST_FDCLOG") != NULL;
    /* ST_TIME=<seconds since 1970>: the clock's start (runs that must
     * match); else now. Either way it runs by emulated time here, not the
     * host's (a program timing something by the IKBD's clock would see the
     * host's load: runs of eight at once came out otherwise)
     */
    extern time_t st_clock_base;
    st_clock_base = getenv("ST_TIME") ? (time_t)atoll(getenv("ST_TIME")) : time(NULL);
    extern bool st_debug_ikbd;
    st_debug_ikbd = getenv("ST_IKBDLOG") != NULL;
#ifdef ST_TT
    st_debug_dsp = getenv("ST_DSPLOG") != NULL;     /* the Falcon's DSP: host accesses, and its state at the end */
    /* ST_DSPSTOP=<P: address>:<frame>: the DSP's registers and memory to
     * ST_DSPDUMP's file (dsp.dump) the first time it is there from that frame */
    if (getenv("ST_DSPSTOP")) {
        extern int st_debug_dsp_stop;
        extern uint32_t st_debug_dsp_stop_frame;
        extern const char *st_debug_dsp_dump;
        char *end;
        st_debug_dsp_stop = (int)strtol(getenv("ST_DSPSTOP"), &end, 16);
        st_debug_dsp_stop_frame = *end == ':' ? (uint32_t)atoi(end + 1) : 0;
        st_debug_dsp_dump = getenv("ST_DSPDUMP");
        extern uint32_t st_debug_dsp_trace;
        st_debug_dsp_trace = getenv("ST_DSPTRACE") ? (uint32_t)atoi(getenv("ST_DSPTRACE")) : 0;
    }
#endif
    bool quiet = getenv("ST_QUIET") != NULL;
    /* ST_DEBUG=<port>: serve the debugger (esp32emu's docs/debugger.md) on
     * 127.0.0.1:<port> and run in real time until killed
     */
    emudbg_host_run("ST_DEBUG", st_run_frame, 50);

    if (getenv("ST_WAV")) {
        wav = fopen(getenv("ST_WAV"), "wb");
        wav_write_header();
    }

    clock_t start = clock();
    bool keycheck = getenv("ST_KEYCHECK") != NULL;
    for (int i = 1; i <= frames; i++) {
        if (i == key_frame) {
            st_ikbd_key(0x39, true);
        } else if (i == key_frame + 5) {
            st_ikbd_key(0x39, false);
        }
        run_script(i);
        scc_in((uint32_t)i);
        net_frame((uint32_t)i);
#ifdef ST_TT
        mfp_in((uint32_t)i);
        if (getenv("ST_MODEM1_CARRIER")) {
            st_tt_modem1_carrier(atoi(getenv("ST_MODEM1_CARRIER")) != 0);
        }
#endif
        vec_frame_now = i;
        st_run_frame();
        drain_audio();
        if (keycheck) {
            key_check(i);
        }
        if ((!quiet && i % 60 == 0) || i == frames) {
            st_status_t s;
            st_get_status(&s);
            printf("frame %4lu: PC $%06lx SR $%04x hz_200 %lu vbclock %lu bus errors %lu\n",
                   (unsigned long)s.frames, (unsigned long)s.pc, s.sr,
                   (unsigned long)s.hz_200, (unsigned long)s.vbclock,
                   (unsigned long)s.bus_errors);
        }
    }
    if (keycheck) {
        printf("keycheck: %lu lines checked, %lu changed, %lu missed\n", s_keys.checked,
               s_keys.changed, s_keys.missed);
    }
    if (wav) {
        wav_write_header();
        fclose(wav);
        printf("sound: %lu frames -> %s\n", (unsigned long)wav_frames, getenv("ST_WAV"));
    }
    uint32_t ram_free, ram_largest;
    if (st_ram_free(&ram_free, &ram_largest)) {
        printf("free ST RAM: %lu bytes, largest block %lu\n",
               (unsigned long)ram_free, (unsigned long)ram_largest);
    }
    for (int d = 0; d < 2; d++) {
        st_floppy_flush(d);                     /* (an .MSA packed again) */
        uint64_t free_bytes, size;
        if (st_floppy_space(d, &free_bytes, &size)) {
            printf("%c: %llu bytes free of %llu\n", 'A' + d, (unsigned long long)free_bytes,
                   (unsigned long long)size);
        }
    }
    double secs = (double)(clock() - start) / CLOCKS_PER_SEC;
    printf("68000 at %.0f MHz at the end\n", 8.0 * st_cpu_speed() / ST_CPU_SPEED_8MHZ);
    printf("%d frames in %.2f s host time\n", frames, secs);

    if (vec_frame) {
        printf("-- last entry into vector %s at frame %lu:\n", getenv("ST_VEC"),
               (unsigned long)vec_frame);
        for (int i = 0; i < 40; i++) {
            disassemble(vec_trail[i], 1);
        }
    }

    if (getenv("ST_RING")) {
        uint32_t n = atoi(getenv("ST_RING"));
        n = n > RING_SIZE ? RING_SIZE : n;
        for (uint32_t i = ring_pos - n; i != ring_pos; i++) {
            disassemble(ring[i % RING_SIZE], 1);
        }
    }

    const char *dis = getenv("ST_DIS");
    if (dis != NULL) {
        disassemble(strtoul(dis, NULL, 16), 24);
    }
#ifdef ST_TT
    if (st_debug_dsp) {
        falcon_dsp_debug_summary(getenv("ST_DSPDIS") ? (int)strtol(getenv("ST_DSPDIS"), NULL, 16) : -1);
    }
#endif
    write_ppm(out);
    return 0;
}
