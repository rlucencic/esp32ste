/*
 * The wall clock through TOS (tos_patch.c's GEMDOS tick and XBIOS year,
 * acia.c's IKBD clock, gemdos.c's folder drive), for any TOS 1.00 to 2.06
 * image, whatever its language:
 *
 *   clock_test <tos.img> <ahdi.img> [folder]
 *
 * (CLOCK_MODEL=st|megast|megaste the machine, an STE unset; a Mega's TOS
 * reads and sets its RP5C15, mega_rtc.c, which is the same clock; 192 KB
 * images too, at $FC0000: TOS 1.00, 1.02, 1.04)
 *
 * An AHDI-booted copy of <ahdi.img> is C:, a folder (a fresh one under
 * /tmp unless given) D:. The board's time is unset until frame 1300, then
 * synced; the emulation runs at half the wall clock's pace (the board
 * slower than real time). Four times a routine of ours takes over the CPU
 * and asks TOS for the date and time (GEMDOS Tgetdate and
 * Tgettime, XBIOS Gettime), writes a file on C: and on D: and reads their
 * dates back (Fsfirst):
 *
 *   A  before the sync: the IKBD clock runs from 1980-01-01
 *   B  after it: the board's time
 *   C  right after a manual Tsetdate/Tsettime to 2066 (the year's BCD wrap)
 *   D  after the board's time moved an hour: the manual clock keeps going
 *   E  the files given 1999-12-31 23:59:58 by Fdatime before they close
 *
 * Every value must be the IKBD clock's (within 4 s: a probe takes frames,
 * DOS times have 2 s steps), E's files Fdatime's. Exit 0 when all are.
 *
 * TOS 1.00 and 1.02 as they are: their Fdatime turns the caller's DOSTIME
 * into Intel order (each call gets it afresh here), and their Fclose dates
 * a written file anew, Fdatime's date lost (E's file on C: has the IKBD
 * clock's). TOS 1.00 has no C: (AHDI 6.061 booted from the disk there
 * crashes: its extra GEMDOS pool, put after its own memory, overwrites its
 * boot loader), and its Tsetdate and Tsettime set GEMDOS's words alone (the
 * tick hands them to the IKBD clock: C waits a tick before reading it).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "st_internal.h"
#include "m68k.h"

#define SYNC        1795456780          /* 2026-11-23 17:59:40 UTC */
#define SYNC_FRAME  1300
#define MOVE_FRAME  1900                /* the board's time moves an hour */
#define CODE        0x78000
#define R           0x78400             /* results */
#define SSP_TOP     0x7BFF0
#define DATED_DATE  ((1999 - 1980) << 9 | 12 << 5 | 31)
#define DATED_TIME  (23 << 11 | 59 << 5 | 29)  /* 1999-12-31 23:59:58 */

static time_t s_wall_offset;
static unsigned s_frame;
static bool s_synced;

time_t __wrap_time(time_t *t)
{
    time_t now = s_synced ? SYNC + s_wall_offset + s_frame / 25 : s_frame / 25;
    if (t) {
        *t = now;
    }
    return now;
}

int __wrap_clock_gettime(clockid_t which, struct timespec *ts)
{
    ts->tv_sec = which == CLOCK_REALTIME ? __wrap_time(NULL) : s_frame / 25;
    ts->tv_nsec = 0;
    return 0;
}

void m68k_host_instruction(unsigned pc)
{
    (void)pc;
}

bool st_host_disk_free(const char *path, uint64_t *total, uint64_t *free_bytes)
{
    return false;
}

static unsigned s_tos;                  /* the TOS version */

/* ---- the guest routine, 68000 words ---- */

static uint16_t s_code[256];
static int s_n;

static void w(uint16_t v)
{
    s_code[s_n++] = v;
}

static void l(uint32_t v)
{
    w(v >> 16);
    w(v);
}

static void push_w(uint16_t v)          /* move.w #v,-(sp) */
{
    w(0x3F3C);
    w(v);
}

static void pea(uint32_t a)             /* pea a.l */
{
    w(0x4879);
    l(a);
}

static void store_w(uint32_t a)         /* move.w d0,a.l */
{
    w(0x33C0);
    l(a);
}

static void store_l(uint32_t a)         /* move.l d0,a.l */
{
    w(0x23C0);
    l(a);
}

static void pop(int n)                  /* addq.l #n,sp (1-8) or lea n(sp),sp */
{
    if (n <= 8) {
        w(0x508F | (n & 7) << 9);
    } else {
        w(0x4FEF);
        w(n);
    }
}

static void gemdos(uint16_t f, int args)    /* the arguments pushed already */
{
    push_w(f);
    w(0x4E41);
    pop(args + 2);
}

/* Create, write (then Fdatime it a date when dated) and close path, then
 * Fsfirst it: results at r
 */
static bool s_dated;

static void file(uint32_t path, uint32_t r)
{
    w(0x4267);                          /* clr.w -(sp): attributes */
    pea(path);
    gemdos(0x3C, 6);                    /* Fcreate */
    store_w(r);
    w(0x3E00);                          /* move.w d0,d7 */
    pea(R);                             /* the first 8 bytes of results */
    w(0x2F3C);                          /* move.l #8,-(sp) */
    l(8);
    w(0x3F07);                          /* move.w d7,-(sp) */
    gemdos(0x40, 10);                   /* Fwrite */
    store_l(r + 8);
    if (s_dated) {
        w(0x23FC);                      /* move.l #DOSTIME,R+$30: afresh */
        l((uint32_t)DATED_TIME << 16 | DATED_DATE);
        l(R + 0x30);
        push_w(1);                      /* set */
        w(0x3F07);
        pea(R + 0x30);                  /* DOSTIME: time, date */
        gemdos(0x57, 8);                /* Fdatime */
    }
    w(0x3F07);
    gemdos(0x3E, 2);                    /* Fclose */
    w(0x4267);
    pea(path);
    gemdos(0x4E, 6);                    /* Fsfirst */
    store_w(r + 2);
    w(0x33F9);                          /* move.w dta+22,r+4: the time */
    l(R + 0x40 + 22);
    l(r + 4);
    w(0x33F9);                          /* move.w dta+24,r+6: the date */
    l(R + 0x40 + 24);
    l(r + 6);
}

static void make_routine(int set_date, int set_time)
{
    s_n = 0;
    if (set_date >= 0) {
        push_w(set_date);
        gemdos(0x2B, 2);                /* Tsetdate */
        push_w(set_time);
        gemdos(0x2D, 2);                /* Tsettime */
        w(0x2038);                      /* move.l _hz_200.w,d0 */
        w(0x04BA);
        w(0x5A80);                      /* addq.l #5,d0: 25 ms, a GEMDOS tick */
        w(0xB0B8);                      /* cmp.l _hz_200.w,d0 */
        w(0x04BA);
        w(0x62FA);                      /* bhi.s back */
    }
    gemdos(0x2A, 0);                    /* Tgetdate */
    store_w(R);
    gemdos(0x2C, 0);                    /* Tgettime */
    store_w(R + 2);
    push_w(23);                         /* XBIOS Gettime */
    w(0x4E4E);
    pop(2);
    store_l(R + 4);
    pea(R + 0x40);
    gemdos(0x1A, 4);                    /* Fsetdta */
    file(R + 0x80, R + 0x10);
    file(R + 0x90, R + 0x20);
    w(0x33FC);                          /* move.w #1,done */
    w(1);
    l(R + 0x3E);
    w(0x60FE);                          /* bra.s * */
    for (int i = 0; i < s_n; i++) {
        st_poke16(CODE + 2 * i, s_code[i]);
    }
    for (int i = 0; i < 0x40; i += 2) {
        st_poke16(R + i, 0);
    }
    st_poke16(R + 0x30, DATED_TIME);
    st_poke16(R + 0x32, DATED_DATE);
    static const char c[] = "C:\\CLKTEST.BIN", d[] = "D:\\CLKTEST.BIN";
    for (unsigned i = 0; i < sizeof(c); i++) {
        st_poke8(R + 0x80 + i, c[i]);
        st_poke8(R + 0x90 + i, d[i]);
    }
    if (s_tos == 0x0100) {
        st_poke8(R + 0x90, 'C');        /* (no disk: the folder is C:) */
    }
}

/* ---- running it ---- */

static void run_to(unsigned frame)
{
    for (; s_frame < frame; s_frame++) {
        if (s_frame == SYNC_FRAME) {
            s_synced = true;
        }
        if (s_frame == MOVE_FRAME) {
            s_wall_offset = 3600;
        }
        st_run_frame();
    }
}

/* Take the CPU over where no interrupt is being handled (the mask at 3,
 * TOS's: HBL off; VBL handlers run at 4, the MFP's at 6; the desktop waits
 * for events in the AES's trap, supervisor mode), on a stack of its own
 */
static bool take_over(void)
{
    for (int i = 0; i < 500; i++) {
        if ((m68k_get_reg(NULL, M68K_REG_SR) & 0x0700) <= 0x0300) {
            m68k_set_reg(M68K_REG_SR, 0x2300);
            m68k_set_reg(M68K_REG_A7, SSP_TOP);
            m68k_set_reg(M68K_REG_PC, CODE);
            return true;
        }
        run_to(s_frame + 1);
    }
    return false;
}

static time_t from_dos(uint16_t date, uint16_t time)
{
    struct tm tm = {
        .tm_year = 80 + (date >> 9), .tm_mon = ((date >> 5) & 15) - 1, .tm_mday = date & 31,
        .tm_hour = time >> 11, .tm_min = (time >> 5) & 63, .tm_sec = (time & 31) * 2,
    };
    return timegm(&tm);
}

static const char *show(time_t t, char *buf)
{
    struct tm tm;
    gmtime_r(&t, &tm);
    strftime(buf, 24, "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

static int s_failures;

static void check(const char *what, time_t got, time_t want, bool ok_if_error, int16_t error)
{
    char a[24], b[24];
    if (ok_if_error && error < 0) {
        printf("    %-22s error %d\n", what, error);
        s_failures++;
        return;
    }
    long d = (long)(got - want);
    bool ok = d >= -4 && d <= 4;
    s_failures += !ok;
    printf("    %-22s %s %s%s\n", what, show(got, a), ok ? "ok" : "WRONG, the IKBD clock says ",
           ok ? "" : show(want, b));
}

/* A probe: the routine (with a manual setting when date >= 0), its results;
 * the IKBD clock must be want() then (the frame the routine started)
 */
static unsigned s_set_frame;

static time_t want(int which, unsigned start)
{
    switch (which) {
    case 0:                             /* 1980-01-01 and the time running */
        return 315532800 + s_frame / 25;
    case 1:                             /* the board's */
        return __wrap_time(NULL);
    default:                            /* 2066-03-09 10:14:00 and since */
        return 3035355240 + (s_frame - s_set_frame) / 25;
    }
}

static bool probe(const char *name, unsigned frame, int date, int time, int clock)
{
    run_to(frame);
    /* TOS 1.x's GEMDOS isn't reentrant: taken over while the desktop was
     * inside a call, ours finishes that one and returns to the AES. Then
     * GEMDOS is free, and another go works.
     */
    unsigned start = s_frame;
    st_poke16(R + 0x3E, 0);
    for (int go = 0; go < 3 && st_peek16(R + 0x3E) != 1; go++) {
        make_routine(date, time);
        if (!take_over()) {
            printf("%s: the CPU was always handling an interrupt\n", name);
            s_failures++;
            return false;
        }
        start = s_frame;
        if (date >= 0) {
            s_set_frame = start;
        }
        while (st_peek16(R + 0x3E) != 1 && s_frame < start + 200) {
            run_to(s_frame + 1);
        }
        if (st_peek16(R + 0x3E) != 1 && go < 2) {
            printf("%s: GEMDOS was busy at frame %u, again\n", name, start);
        }
    }
    if (st_peek16(R + 0x3E) != 1) {
        printf("%s: the routine didn't finish (PC $%06X)\n", name, m68k_get_reg(NULL, M68K_REG_PC));
        s_failures++;
        return false;
    }
    st_ikbd_status_t ikbd;
    st_get_ikbd_status(&ikbd);
    printf("%s (frames %u-%u):\n", name, start, s_frame);
    check("the IKBD clock", ikbd.clock, want(clock, start), false, 0);
    uint32_t x = (uint32_t)st_peek16(R + 4) << 16 | st_peek16(R + 6);
    check("GEMDOS Tgetdate/time", from_dos(st_peek16(R), st_peek16(R + 2)), ikbd.clock, false, 0);
    check("XBIOS Gettime", from_dos(x >> 16, x), ikbd.clock, false, 0);
    time_t files = s_dated ? from_dos(DATED_DATE, DATED_TIME) : ikbd.clock;
    if (s_tos == 0x0100) {
        printf("    %-22s none on TOS 1.00\n", "file on C: (AHDI)");
    } else {
        check("file on C: (AHDI)", from_dos(st_peek16(R + 0x16), st_peek16(R + 0x14)),
              s_tos < 0x0104 ? ikbd.clock : files, true,
              (int16_t)(st_peek16(R + 0x10) & 0x8000 ? st_peek16(R + 0x10) : st_peek16(R + 0x12)));
    }
    check(s_tos == 0x0100 ? "file on C: (folder)" : "file on D: (folder)", from_dos(st_peek16(R + 0x26), st_peek16(R + 0x24)), files, true,
          (int16_t)(st_peek16(R + 0x20) & 0x8000 ? st_peek16(R + 0x20) : st_peek16(R + 0x22)));
    return true;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: clock_test <tos.img> <ahdi.img> [folder]\n");
        return 2;
    }
    setenv("TZ", "UTC0", 1);
    tzset();
    static uint8_t tos[262144], rom[262144];
    FILE *f = fopen(argv[1], "rb");
    size_t tos_size = f != NULL ? fread(tos, 1, sizeof(tos), f) : 0;
    if (tos_size != 262144 && tos_size != 196608) {
        fprintf(stderr, "%s: not a 192 or 256 KB TOS image\n", argv[1]);
        return 2;
    }
    fclose(f);
    const char *model = getenv("CLOCK_MODEL");

    /* A copy of the AHDI disk, and an empty folder */
    char disk[] = "/tmp/clock_test_XXXXXX";
    char folder_buf[] = "/tmp/clock_test_dir_XXXXXX";
    int fd = mkstemp(disk);
    const char *folder = argc > 3 ? argv[3] : mkdtemp(folder_buf);
    f = fopen(argv[2], "rb");
    if (fd < 0 || folder == NULL || f == NULL) {
        fprintf(stderr, "can't make the test's disk or folder\n");
        return 2;
    }
    static uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (write(fd, buf, n) != (ssize_t)n) {
            return 2;
        }
    }
    fclose(f);
    close(fd);

    st_config_t cfg = {
        .tos = tos, .tos_size = (uint32_t)tos_size, .rom = rom,
        .ram = calloc(1, 1048576), .ram_size = 1048576,
        .hd_path = folder,
        .model = !model ? ST_MODEL_STE : strcmp(model, "st") == 0 ? ST_MODEL_ST :
                 strcmp(model, "megast") == 0 ? ST_MODEL_MEGA_ST :
                 strcmp(model, "megaste") == 0 ? ST_MODEL_MEGA_STE : ST_MODEL_STE,
    };
    s_tos = tos[2] << 8 | tos[3];
    if ((s_tos != 0x0100 && !st_acsi_insert(0, disk)) || !st_init(&cfg)) {
        fprintf(stderr, "the ST didn't start\n");
        return 2;
    }
    printf("TOS %x.%02x, country %d: GEMDOS tick patched %s, XBIOS year patched %s\n",
           tos[2], tos[3], (tos[0x1C] << 8 | tos[0x1D]) >> 1, st.clock_sync_pc ? "yes" : "NO",
           st.clock_decode_pc && st.clock_encode_pc ? "yes" : "NO");
    s_failures += !st.clock_sync_pc || !st.clock_decode_pc || !st.clock_encode_pc;

    /* 2066-03-09 10:14:00 */
    probe("A, before the sync", 900, -1, -1, 0);
    probe("B, after the sync", 1500, -1, -1, 1);
    probe("C, set by hand", 1700, (2066 - 1980) << 9 | 3 << 5 | 9, 10 << 11 | 14 << 5, 2);
    probe("D, the board's time moved", 2300, -1, -1, 2);
    s_dated = true;
    probe("E, Fdatime before Fclose", 2500, -1, -1, 2);

    unlink(disk);
    printf("%s: %d wrong\n", s_failures ? "FAIL" : "PASS", s_failures);
    return s_failures != 0;
}
