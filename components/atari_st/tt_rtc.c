/*
 * The TT's MC146818 clock, for ST_TT builds only: $FF8961 selects a
 * register, $FF8963 reads or writes it; its interrupt is the TT-MFP's GPIP
 * 6 (low while raised). After esp32pc's rtc.c (the AT's), with the TT's
 * ways:
 *
 * - The machine's wall clock on the TT (acia.c's ikbd_clock_now() comes
 *   here: GEMDOS's patched tick and the folder drive's file dates).
 * - The time (registers 0-9) is the host's plus an offset: setting it (TOS
 *   raises SET in register B, writes the fields, clears SET; or a field
 *   alone) moves the offset, so the time set on the TT stays set, as with
 *   its battery (st_tt_clock_offset(): the front end keeps it across runs).
 *   Binary or BCD, 12 or 24 hours as register B says; the year is counted
 *   from 1968, as TOS 3.06 writes it (GEMDOS's years since 1980, plus 12).
 * - Register A's update-in-progress bit: the last 244 us before each
 *   emulated second's update, while the divider runs and SET is off (TOS
 *   waits for it to clear before it reads the time).
 * - Interrupts (register C says which; reading it clears them): periodic
 *   (register A's rate, B's PIE), the alarm (registers 1, 3, 5; $C0 and up
 *   match any) and the update's end (B's UIE), looked at each line.
 * - Registers 14-63 are the NVRAM (bytes 62 and 63 its checksum over 14-61,
 *   as TOS checks): kept across resets (st_tt_nvram_get/set(): the front
 *   end keeps them across runs).
 */
#include <string.h>
#include <time.h>
#include "st_internal.h"

#ifdef ST_TT

#define REG_A       10
#define REG_B       11
#define REG_C       12
#define REG_D       13

#define B_SET       0x80
#define B_PIE       0x40
#define B_AIE       0x20
#define B_UIE       0x10
#define B_DM        0x04                /* binary */
#define B_24H       0x02

#define C_IRQF      0x80
#define C_PF        0x40
#define C_AF        0x20
#define C_UF        0x10

static struct {
    uint8_t index;
    uint8_t ram[64];                    /* A-D, the alarms, the NVRAM */
    int64_t offset;                     /* seconds the clock is from the host's */
    struct tm set_tm;                   /* the fields written while SET is on */
    bool setting;
    uint64_t next_periodic;             /* bus time of the next periodic interrupt, 0 none */
    time_t last_second;                 /* the clock's second last looked at (update, alarm) */
    bool ready;
} rtc;

/* The host's time: in the host build from ST_TIME on by emulated time, as
 * the IKBD's clock (acia.c's st_clock_base: runs that must match; the
 * System V kernel's timing follows the clock), -1 on the boards and in
 * sdltt: real time
 */
static time_t host_time(void)
{
    extern time_t st_clock_base;
    if (st_clock_base >= 0) {
        return st_clock_base + (time_t)(st_bus_now() / ST_CPU_HZ);
    }
    return time(NULL);
}

static time_t clock_time(void)
{
    return host_time() + (time_t)rtc.offset;
}

/* The machine's wall clock (GEMDOS's patched tick, the folder drive's file
 * dates: acia.c's ikbd_clock_now() asks here on the TT)
 */
time_t tt_rtc_now(void)
{
    return clock_time();
}

static uint8_t to_bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

static int from_reg(uint8_t v)
{
    return (rtc.ram[REG_B] & B_DM) ? v : ((v >> 4) * 10 + (v & 15));
}

static void checksum(void)
{
    uint8_t sum = 0;
    for (int i = 14; i < 62; i++) {
        sum += rtc.ram[i];
    }
    rtc.ram[62] = ~sum;
    rtc.ram[63] = sum;
}

static void power_on(void)
{
    if (rtc.ready) {
        return;
    }
    memset(rtc.ram, 0, sizeof(rtc.ram));
    rtc.ram[REG_A] = 0x26;                  /* 32 kHz, 1024 Hz periodic rate */
    rtc.ram[REG_B] = B_DM | B_24H;
    rtc.ram[REG_D] = 0x80;                  /* the battery's good */
    if (ST_FALCON()) {
        /* The Falcon's boot video mode (bytes 28-29, TOS 4's VsetMode
         * word), a European machine's: TOS 4 keeps PAL or NTSC from the
         * current mode's bit 5 whatever a program asks for (its Setscreen
         * copies it), and a zeroed NVRAM made every RGB mode 60 Hz. 640 x
         * 480 in 16 colours on VGA ($003A: VGA's timing ignores the bit,
         * kept for a change of monitor), 640 x 400 interlaced on RGB and TV
         * ($012A), as Hatari's defaults
         */
        unsigned mode = st.falcon_monitor == ST_FALCON_VGA ? 0x003A : 0x012A;
        rtc.ram[28] = mode >> 8;
        rtc.ram[29] = mode & 0xFF;
    }
    checksum();
    rtc.ready = true;
}

static uint8_t clock_value(int reg, const struct tm *tm)
{
    bool binary = rtc.ram[REG_B] & B_DM, h24 = rtc.ram[REG_B] & B_24H;
    int v;
    switch (reg) {
    case 0: v = tm->tm_sec; break;
    case 2: v = tm->tm_min; break;
    case 4:
        v = tm->tm_hour;
        if (!h24) {
            int h = v % 12 ? v % 12 : 12;
            uint8_t b = binary ? (uint8_t)h : to_bcd(h);
            return (uint8_t)(b | (v >= 12 ? 0x80 : 0));
        }
        break;
    case 6: v = tm->tm_wday + 1; break;
    case 7: v = tm->tm_mday; break;
    case 8: v = tm->tm_mon + 1; break;
    default: v = tm->tm_year - 68; break;  /* 9: the year since 1968 */
    }
    return binary ? (uint8_t)v : to_bcd(v);
}

/* A time field written into tm (the hour with its PM bit in 12 hours) */
static void field_into(struct tm *tm, int reg, uint8_t v)
{
    switch (reg) {
    case 0: tm->tm_sec = from_reg(v); break;
    case 2: tm->tm_min = from_reg(v); break;
    case 4:
        if (rtc.ram[REG_B] & B_24H) {
            tm->tm_hour = from_reg(v);
        } else {
            int h = from_reg(v & 0x7F) % 12;
            tm->tm_hour = h + ((v & 0x80) ? 12 : 0);
        }
        break;
    case 7: tm->tm_mday = from_reg(v); break;
    case 8: tm->tm_mon = from_reg(v) - 1; break;
    case 9: tm->tm_year = from_reg(v) + 68; break;
    default: break;                         /* (6, the weekday: follows the date) */
    }
}

static void take_time(const struct tm *tm)
{
    struct tm t = *tm;
    t.tm_isdst = -1;
    time_t when = mktime(&t);
    if (when != (time_t)-1) {
        rtc.offset = (int64_t)(when - host_time());
        gemdos_clock_set();                 /* (GEMDOS's time words at once) */
    }
}

/* The interrupt line: low while IRQF stands for an enabled source */
static void irq_update(void)
{
    uint8_t c = rtc.ram[REG_C], b = rtc.ram[REG_B];
    bool irq = ((c & C_PF) && (b & B_PIE)) || ((c & C_AF) && (b & B_AIE)) || ((c & C_UF) && (b & B_UIE));
    rtc.ram[REG_C] = irq ? (c | C_IRQF) : (c & ~C_IRQF);
    if (st.model == ST_MODEL_TT) {
        ttmfp_set_gpip(6, !irq);            /* (the Falcon's isn't wired) */
    }
}

/* The periodic rate's bus cycles (register A's RS), 0: none */
static uint32_t period(void)
{
    int rate = rtc.ram[REG_A] & 0x0F;
    if (!(rtc.ram[REG_B] & B_PIE) || rate == 0) {
        return 0;
    }
    if (rate < 3) {
        rate += 7;
    }
    uint32_t hz = 32768u >> (rate - 1);
    return (uint32_t)(ST_CPU_HZ / hz);
}

static void plan(void)
{
    uint32_t p = period();
    rtc.next_periodic = p ? st_bus_now() + p : 0;
}

uint8_t tt_rtc_read(uint32_t a)
{
    power_on();
    if (a == 0xFF8961) {
        return rtc.index;
    }
    if (a != 0xFF8963) {
        return 0xFF;
    }
    int reg = rtc.index;
    if (reg < REG_A) {
        if (reg == 1 || reg == 3 || reg == 5) {
            return rtc.ram[reg];            /* the alarms */
        }
        time_t t = clock_time();
        struct tm tm;
        localtime_r(&t, &tm);
        return clock_value(reg, &tm);
    }
    uint8_t v = rtc.ram[reg];
    if (reg == REG_A) {
        uint64_t into = st_bus_now() % ST_CPU_HZ;
        if ((v & 0x70) == 0x20 && !(rtc.ram[REG_B] & B_SET) && into >= ST_CPU_HZ - ST_CPU_HZ / 4096) {
            v |= 0x80;
        }
    } else if (reg == REG_C) {
        rtc.ram[REG_C] = 0;                 /* read: cleared, the line let go */
        irq_update();
    }
    return v;
}

void tt_rtc_write(uint32_t a, uint8_t v)
{
    power_on();
    if (a == 0xFF8961) {
        rtc.index = v & 63;
        return;
    }
    if (a != 0xFF8963) {
        return;
    }
    int reg = rtc.index;
    if (reg < REG_A) {
        if (reg == 1 || reg == 3 || reg == 5) {
            rtc.ram[reg] = v;               /* an alarm */
            return;
        }
        if (rtc.setting) {
            field_into(&rtc.set_tm, reg, v);
        } else {
            time_t t = clock_time();
            struct tm tm;
            localtime_r(&t, &tm);
            field_into(&tm, reg, v);
            take_time(&tm);
        }
        return;
    }
    switch (reg) {
    case REG_A:
        rtc.ram[REG_A] = v & 0x7F;
        plan();
        break;
    case REG_B:
        if ((v & B_SET) && !rtc.setting) {
            time_t t = clock_time();        /* SET: the fields go into a copy */
            localtime_r(&t, &rtc.set_tm);
            rtc.setting = true;
        } else if (!(v & B_SET) && rtc.setting) {
            rtc.ram[REG_B] = v;
            take_time(&rtc.set_tm);         /* SET cleared: the time taken */
            rtc.setting = false;
        }
        rtc.ram[REG_B] = v;
        plan();
        irq_update();
        break;
    case REG_C:
    case REG_D:
        break;                              /* (read only) */
    default:
        rtc.ram[reg] = v;                   /* the NVRAM */
        break;
    }
}

/* Each line: the periodic interrupt at its rate, the update's end and the
 * alarm at each new second of the clock
 */
void tt_rtc_line(uint64_t bus_now)
{
    if (!rtc.ready) {
        return;
    }
    bool changed = false;
    if (rtc.next_periodic && bus_now >= rtc.next_periodic) {
        uint32_t p = period();
        rtc.ram[REG_C] |= C_PF;
        rtc.next_periodic = p ? rtc.next_periodic + p : 0;
        if (p && rtc.next_periodic <= bus_now) {
            rtc.next_periodic = bus_now + p;
        }
        changed = true;
    }
    if (!(rtc.ram[REG_B] & B_SET)) {
        time_t t = clock_time();
        if (t != rtc.last_second) {
            rtc.last_second = t;
            rtc.ram[REG_C] |= C_UF;
            struct tm tm;
            localtime_r(&t, &tm);
            const int regs[3] = { 0, 2, 4 };
            bool alarm = true;
            for (int i = 0; i < 3; i++) {
                uint8_t want = rtc.ram[regs[i] + 1];
                if (want < 0xC0 && want != clock_value(regs[i], &tm)) {
                    alarm = false;
                }
            }
            if (alarm) {
                rtc.ram[REG_C] |= C_AF;
            }
            changed = true;
        }
    }
    if (changed) {
        irq_update();
    }
}

/* The machine's reset: the chip's interrupt enables cleared (its RESET pin
 * clears PIE, AIE, UIE and the flags), the time and NVRAM kept
 */
void tt_rtc_reset(void)
{
    power_on();
    rtc.ram[REG_B] &= ~(B_PIE | B_AIE | B_UIE);
    rtc.ram[REG_C] = 0;
    rtc.setting = false;
    rtc.next_periodic = 0;
    irq_update();
}

/* ---- The front end's: the NVRAM and the clock across runs ---- */

void st_tt_nvram_get(uint8_t nvram[ST_TT_NVRAM_SIZE])
{
    power_on();
    memcpy(nvram, rtc.ram + 14, ST_TT_NVRAM_SIZE);
}

void st_tt_nvram_set(const uint8_t nvram[ST_TT_NVRAM_SIZE])
{
    power_on();
    memcpy(rtc.ram + 14, nvram, ST_TT_NVRAM_SIZE);
}

int64_t st_tt_clock_offset(void)
{
    return rtc.offset;
}

void st_tt_set_clock_offset(int64_t seconds)
{
    rtc.offset = seconds;
}

#else
typedef int tt_rtc_unused;                  /* (not a TT build: nothing here) */
#endif
