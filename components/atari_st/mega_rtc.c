/*
 * The Mega ST's and the Mega STE's clock: a Ricoh RP5C15 at $FFFC21-$FFFC3F,
 * register n at $FFFC21 + 2n on the low byte lane (4 bits: TOS masks the
 * rest; the even bytes read $FF, as the area does on every model).
 *
 *   bank 0: 0-12 the time in BCD digits (seconds, minutes, hours, the
 *           weekday, day, month and year: years from 1980)
 *   bank 1: 0 CLKOUT's rate, 1 the 30-second adjust, 2-8 the alarm's
 *           minutes, hours, weekday and day, 10 12 or 24 hours, 11 the
 *           years since a leap year
 *   13 mode (bit 0 the bank, bit 2 the alarm, bit 3 the timer), 14 test,
 *   15 reset (both written only)
 *
 * It's a view of the machine's one clock, the IKBD's (acia.c), as the TT's
 * MC146818 is the TT's (tt_rtc.c): reading it reads that clock, and setting
 * it sets that clock, so TOS, GEMDOS's patched tick and the folder drive's
 * file dates keep one time, and a time set on the Mega stays set as the
 * IKBD's does. TOS writes the digits one by one while the clock runs
 * (1.04's Settime: the 24-hour bit and the leap year counter in bank 1,
 * then the 13 digits from the seconds up). Each write is the clock's time
 * at once (GEMDOS stores its own time, then calls Settime, then reads it
 * back: a clock set a frame later went back to the old time, 2026-12-24),
 * made from the digits as written so far, which are kept until the writes
 * end (a read of the time, a mode write, a whole frame without writes): a
 * field half written can't move the rest by a carry (Feb 31st while the
 * month comes next).
 *
 * TOS 1.02 and later find it by writing $A and 5 into bank 1's alarm
 * minutes and reading them back (a Mega ST's TOS, 1.04 and 2.06 alike).
 * Not there: the alarm (its pin isn't wired on the Megas), CLKOUT, the
 * adjust, a stopped timer (the clock always runs: it's the IKBD's too).
 * Hatari's (rtc.c) reads the host's clock and keeps only the alarm minutes
 * for that test; its reads in bank 0 have 0 in the upper bits, its mode
 * register's read 1s there: so do these
 */
#include <string.h>
#include <time.h>
#include "st_internal.h"

#define REG_MODE        13
#define REG_TEST        14
#define REG_RESET       15

#define MODE_BANK1      0x01
#define MODE_WRITABLE   0x0D            /* (bit 1 isn't there) */
#define MODE_TIMER      0x08

#define B1_24H          10
#define B1_LEAP         11

/* The bits each register has (the rest read 0) */
static const uint8_t digit_bits[13] = { 0xF, 0x7, 0xF, 0x7, 0xF, 0x3, 0x7, 0xF, 0x3, 0xF, 0x1, 0xF, 0xF };
static const uint8_t bank1_bits[13] = { 0x7, 0x1, 0xF, 0x7, 0xF, 0x3, 0x7, 0xF, 0x3, 0x0, 0x1, 0x3, 0x0 };

static struct {
    uint8_t mode;
    uint8_t bank1[13];
    uint8_t digits[13];         /* bank 0 as written, while writing */
    bool writing;               /* digits being written: the clock's time is made from them */
    uint32_t write_frame;       /* st.frames at the last of them */
} rtc;

static bool hours_24(void)
{
    return rtc.bank1[B1_24H] & 1;
}

/* The clock's time now as bank 0's digits */
static void now_digits(uint8_t d[13])
{
    time_t t = ikbd_clock_now();
    struct tm tm;
    localtime_r(&t, &tm);
    int hour = tm.tm_hour, pm = 0;
    if (!hours_24()) {
        pm = hour >= 12 ? 2 : 0;        /* (the hours' tens: bit 1 PM) */
        hour %= 12;
        hour = hour ? hour : 12;
    }
    int year = ((tm.tm_year - 80) % 100 + 100) % 100;
    d[0] = tm.tm_sec % 10;
    d[1] = tm.tm_sec / 10;
    d[2] = tm.tm_min % 10;
    d[3] = tm.tm_min / 10;
    d[4] = hour % 10;
    d[5] = hour / 10 | pm;
    d[6] = tm.tm_wday;
    d[7] = tm.tm_mday % 10;
    d[8] = tm.tm_mday / 10;
    d[9] = (tm.tm_mon + 1) % 10;
    d[10] = (tm.tm_mon + 1) / 10;
    d[11] = year % 10;
    d[12] = year / 10;
}

/* The digits as written are the clock's time (the weekday follows the date) */
static void apply(void)
{
    const uint8_t *d = rtc.digits;
    int hour = (d[5] & (hours_24() ? 3 : 1)) * 10 + d[4];
    if (!hours_24()) {
        hour = hour % 12 + (d[5] & 2 ? 12 : 0);
    }
    int year = 1980 + d[12] * 10 + d[11];
    ikbd_clock_set(year % 100, d[10] * 10 + d[9], d[8] * 10 + d[7], hour, d[3] * 10 + d[2], d[1] * 10 + d[0]);
}

/* Power-on: the battery kept it set up as TOS sets it (24 hours, running) */
void mega_rtc_init(void)
{
    memset(&rtc, 0, sizeof(rtc));
    rtc.mode = MODE_TIMER;
    rtc.bank1[B1_24H] = 1;
    time_t t = ikbd_clock_now();
    struct tm tm;
    localtime_r(&t, &tm);
    rtc.bank1[B1_LEAP] = (uint8_t)(((tm.tm_year - 80) % 4 + 4) % 4);
}

/* A reset doesn't reach the clock */
void mega_rtc_reset(void)
{
    rtc.writing = false;
}

/* Each frame's end: the writes ended a whole frame ago */
void mega_rtc_frame(void)
{
    if (rtc.writing && st.frames - rtc.write_frame >= 2) {
        rtc.writing = false;
    }
}

uint8_t mega_rtc_read(uint32_t a)
{
    if (!(a & 1)) {
        return 0xFF;
    }
    int reg = (int)(a - 0xFFFC21) >> 1;
    if (reg == REG_MODE) {
        return 0xF0 | rtc.mode;
    }
    if (reg > REG_MODE) {
        return 0xF0;                    /* (test and reset: written only) */
    }
    if (rtc.mode & MODE_BANK1) {
        return 0xF0 | rtc.bank1[reg];
    }
    rtc.writing = false;
    uint8_t d[13];
    now_digits(d);
    return d[reg];
}

void mega_rtc_write(uint32_t a, uint8_t v)
{
    if (!(a & 1)) {
        return;
    }
    int reg = (int)(a - 0xFFFC21) >> 1;
    v &= 0x0F;
    if (reg == REG_MODE) {
        rtc.writing = false;
        rtc.mode = v & MODE_WRITABLE;
        return;
    }
    if (reg > REG_MODE) {
        return;                         /* (test, reset: nothing they do is here) */
    }
    if (rtc.mode & MODE_BANK1) {
        if (reg == B1_24H) {
            rtc.writing = false;        /* (the hours counted the other way from now on) */
        }
        rtc.bank1[reg] = v & bank1_bits[reg];
        return;
    }
    if (!rtc.writing) {
        now_digits(rtc.digits);
        rtc.writing = true;
    }
    rtc.digits[reg] = v & digit_bits[reg];
    rtc.write_frame = st.frames;
    apply();
}
