/*
 * The SCC: esp32emu's Z8530 (channel 0 A, 1 B) at $FF8C80-$FF8C87 (odd
 * bytes, channel A's control and data, then B's; the even bytes read $FF)
 * in the Mega STE, the TT and the Falcon. PCLK 8 MHz, the RTxC pins 3.672
 * MHz (both channels' in the Mega STE and the Falcon; the TT's channel B
 * has the TT-MFP's Timer C output there, not followed), timed by the bus
 * clock. Its interrupt is the CPU's level 5, vectored (scc_ack()).
 * Characters go out through the front end's callback (st_scc_tx()) and
 * come in through st_scc_receive().
 *
 * The lines (Hatari's notes): A Serial 2 or the LAN port (RS422), B
 * Modem 2 in the Mega STE and the TT; the Falcon's B its one serial port,
 * Modem 2. The TT's DMA controller for channel A is tt.c's.
 */
#include "st_internal.h"
#include "z8530.h"

static z8530_t s_scc;
static bool s_ready, s_irq;
static void (*s_out)(int channel, uint8_t byte);

static void scc_tx(void *ctx, int channel, uint8_t byte)
{
    (void)ctx;
    if (s_out) {
        s_out(channel, byte);
    }
}

static void scc_irq_pin(void *ctx, bool on)
{
    (void)ctx;
    s_irq = on;
    st_update_irq();
}

static void ready(void)
{
    if (!s_ready) {
        static const z8530_config_t cfg = {
            .pclk = 8000000, .rtxc = 3672000, .time_hz = ST_CPU_HZ, .tx = scc_tx, .irq = scc_irq_pin,
        };
        z8530_init(&s_scc, &cfg);
        s_ready = true;
    }
}

z8530_t *scc_chip(void)
{
    ready();
    return &s_scc;
}

void scc_reset(void)
{
    ready();
    z8530_reset(&s_scc, st_bus_now());
}

void scc_line(uint64_t bus_now)
{
    if (s_ready) {
        z8530_sync(&s_scc, bus_now);
    }
}

bool scc_irq(void)
{
    return s_irq;
}

/* The interrupt acknowledge: the SCC's vector (status in it as WR9 asks),
 * -1 (the autovector) if WR9 says no vector
 */
int scc_ack(void)
{
    bool none;
    uint8_t v = z8530_vector(&s_scc, &none);
    return none ? -1 : v;
}

uint8_t scc_read(uint32_t a)
{
    ready();
    return (a & 1) ? z8530_read(&s_scc, (a >> 2) & 1, (a & 2) != 0, st_access_now()) : 0xFF;
}

void scc_write(uint32_t a, uint8_t v)
{
    ready();
    if (a & 1) {
        z8530_write(&s_scc, (a >> 2) & 1, (a & 2) != 0, v, st_access_now());
    }
}

void st_scc_tx(void (*tx)(int channel, uint8_t byte))
{
    s_out = tx;
}

bool st_scc_receive(int channel, uint8_t byte)
{
    ready();
    return z8530_receive(&s_scc, channel & 1, byte, st_bus_now());
}
