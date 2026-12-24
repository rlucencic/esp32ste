/*
 * The blitter's fast loops against its generic one: random blits (every HOP
 * and logic op, skews, masks, FXSR, NFSR, smudge, increments of any sign,
 * addresses past RAM's end), each run both ways from the same state; RAM,
 * the registers, the CPU time charged and the line keys' write counts
 * compared.
 *
 *   blit_test [cases] [seed]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../blitter.c"

st_machine_t st;
video_window_t video_window;
int m68ki_remaining_cycles;
static bool s_gpip;

void mfp_set_gpip(int line, bool level)
{
    s_gpip = level;
}

/* The time charged, in bus time as st.c's (its speed's ratio) */
void st_cpu_wait(int bus)
{
    m68ki_remaining_cycles -= (int)((int64_t)bus * st.cpu_speed / ST_CPU_SPEED_8MHZ);
}

/* (a shared blit's turns: the 68000 isn't run here) */
void st_count_accesses(bool on)
{
    (void)on;
}

/* (the 16 MHz Mega STE's cache, flushed at the blitter's turns: not here) */
void st_megaste_cache_flush(void)
{
}

unsigned int m68k_get_reg(void *context, m68k_register_t reg)
{
    return 0;
}

/* Past RAM: something that depends on the address */
uint16_t st_peek16(uint32_t a)
{
    return (uint16_t)(a * 0x9E37u + 0x1234);
}

#define RAM_SIZE    (256 * 1024)

static uint32_t s_rng;

static uint32_t rnd(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

static int pick(const int *v, int n)
{
    return v[rnd() % n];
}

typedef struct {
    uint16_t words[0x20];       /* $00-$3E, $3C (control, skew) last */
} setup_t;

static void make(setup_t *b)
{
    static const int incs[] = { 2, -2, 4, 8, -8, 0, 6, 160, -160, 320, -320, 168 };
    for (int i = 0; i < 16; i++) {
        b->words[i] = rnd();
    }
    b->words[0x20 / 2] = rnd() % 4 ? pick(incs, 12) : (int)(rnd() % 801) - 400;
    b->words[0x22 / 2] = rnd() % 4 ? pick(incs, 12) : (int)(rnd() % 801) - 400;
    uint32_t src = rnd() % 10 ? rnd() % RAM_SIZE : RAM_SIZE - 64 + rnd() % 256;
    uint32_t dst = rnd() % 10 ? rnd() % RAM_SIZE : RAM_SIZE - 64 + rnd() % 256;
    b->words[0x24 / 2] = src >> 16;
    b->words[0x26 / 2] = src;
    for (int i = 0; i < 3; i++) {
        b->words[0x28 / 2 + i] = rnd() % 2 ? 0xFFFF : rnd();
    }
    b->words[0x2E / 2] = rnd() % 4 ? pick(incs, 12) : (int)(rnd() % 801) - 400;
    b->words[0x30 / 2] = rnd() % 4 ? pick(incs, 12) : (int)(rnd() % 801) - 400;
    b->words[0x32 / 2] = dst >> 16;
    b->words[0x34 / 2] = dst;
    b->words[0x36 / 2] = 1 + rnd() % 24;
    b->words[0x38 / 2] = 1 + rnd() % 8;
    b->words[0x3A / 2] = (rnd() % 4) << 8 | rnd() % 16;
    uint8_t ctrl = 0x80 | (rnd() % 2 ? 0x40 : 0) | (rnd() % 5 == 0 ? 0x20 : 0) | rnd() % 16;
    uint8_t skew = (rnd() % 3 == 0 ? 0x80 : 0) | (rnd() % 3 == 0 ? 0x40 : 0) | rnd() % 16;
    b->words[0x3C / 2] = ctrl << 8 | skew;
}

typedef struct {
    uint8_t regs[0x40];
    int cycles;
    bool gpip;
    uint32_t total, written[VIDEO_PIECES];
} result_t;

static void run(const setup_t *b, const uint8_t *ram0, uint8_t *ram, bool generic, int speed,
                result_t *r)
{
    memcpy(ram, ram0, RAM_SIZE);
    memset(&video_window, 0, sizeof(video_window));
    video_window.lo = 0x10000;
    video_window.len = 0x20000;
    st.ram = ram;
    st.ram_size = RAM_SIZE;
    st.cpu_speed = speed;
    m68ki_remaining_cycles = 1 << 30;
    s_gpip = true;
    st_blit_generic = generic;
    blitter_reset();
    for (int i = 0; i < 0x1E; i++) {
        blitter_write16(0xFF8A00 + 2 * i, b->words[i]);
    }
    blitter_write16(0xFF8A3C, b->words[0x3C / 2]);
    for (int i = 0; i < 0x40; i++) {
        r->regs[i] = blitter_read(0xFF8A00 + i);
    }
    r->cycles = m68ki_remaining_cycles;
    r->gpip = s_gpip;
    r->total = video_window.total;
    memcpy(r->written, video_window.written, sizeof(r->written));
}

int main(int argc, char **argv)
{
    long cases = argc > 1 ? atol(argv[1]) : 100000;
    s_rng = argc > 2 ? strtoul(argv[2], NULL, 0) : 0x5EED;
    s_rng = s_rng ? s_rng : 1;
    uint8_t *ram0 = malloc(RAM_SIZE), *a = malloc(RAM_SIZE), *b = malloc(RAM_SIZE);
    static result_t ra, rb;
    long fast = 0, words = 0;
    for (long n = 0; n < cases; n++) {
        for (int i = 0; i < RAM_SIZE; i += 4) {
            uint32_t v = rnd();
            memcpy(ram0 + i, &v, 4);
        }
        setup_t s;
        make(&s);
        int speed = rnd() % 2 ? ST_CPU_SPEED_8MHZ : 2 * ST_CPU_SPEED_8MHZ;
        run(&s, ram0, a, true, speed, &ra);
        run(&s, ram0, b, false, speed, &rb);
        uint8_t ctrl = s.words[0x3C / 2] >> 8, skew = s.words[0x3C / 2];
        fast += !(ctrl & 0x20) && !(skew & 0x40);
        words += (long)s.words[0x36 / 2] * s.words[0x38 / 2];
        const char *what = memcmp(a, b, RAM_SIZE) ? "RAM" :
                           memcmp(ra.regs, rb.regs, sizeof(ra.regs)) ? "registers" :
                           ra.cycles != rb.cycles ? "cycles" :
                           ra.gpip != rb.gpip ? "GPIP" :
                           ra.total != rb.total || memcmp(ra.written, rb.written, sizeof(ra.written)) ?
                           "line keys' counts" : NULL;
        if (what) {
            printf("FAIL case %ld: %s differ (hop %d op %d ctrl %02x skew %02x x %d y %d "
                   "sxi %d syi %d dxi %d dyi %d)\n", n, what, s.words[0x3A / 2] >> 8 & 3,
                   s.words[0x3A / 2] & 15, ctrl, skew, s.words[0x36 / 2], s.words[0x38 / 2],
                   (int16_t)s.words[0x10], (int16_t)s.words[0x11], (int16_t)s.words[0x17],
                   (int16_t)s.words[0x18]);
            return 1;
        }
    }
    printf("PASS %ld blits (%ld through the fast loops, %ld words), seed %lu\n", cases, fast,
           words, argc > 2 ? strtoul(argv[2], NULL, 0) : 0x5EEDul);
    return 0;
}
