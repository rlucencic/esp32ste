/*
 * The Falcon030's DSP56001, for ST_TT builds only (sdltt, tt_host):
 * esp32emu's dsp56k core (the SGI Indigo's, ../esp32sgi; its header says
 * what it models) as the Falcon wires it:
 *
 * - Its clock 32 MHz, the 68030's oscillator: 4 DSP clocks a bus cycle
 *   (16 MIPS at most). It runs up to the 68030's present before every
 *   host interface access, and at each line's end, through the sound
 *   matrix's slots (falcon_snd.c: its SSI's words between runs).
 * - 32K words of SRAM (96 KB) outside it: P: all 32K (P:$8000 up again),
 *   X: its upper 16K, Y: its lower 16K (each 16K again through the
 *   space), as Hatari has the Falcon's decoding; Y:$FF00-$FFFF through
 *   the bus callback (the core's I/O page), the SRAM there too: the Falcon
 *   has no I/O on Y:. Cleared at power-on only (a reset keeps it).
 * - The host interface at $FFA200-$FFA207 (ICR, CVR, ISR, IVR, unused,
 *   RXH/TXH, RXM/TXM, RXL/TXL), byte registers; its HREQ the 68030's level
 *   6 interrupt (beside the MFP's), vectored by IVR (Hatari's).
 * - RESET from the YM2149's port A bit 4 (high: held), so the DSP waits in
 *   reset from power-on until TOS lets it go; the mode pins 1, the
 *   bootstrap ROM's (it loads 512 words, or fewer and HF0, through the host
 *   interface: TOS's Dsp_ExecBoot, then runs them in mode 2 from P:$0000).
 *   The ROM reads P:$C000 to choose: the SRAM's word $4000, 0 after power-on
 *   (the host interface: bit 23 clear).
 * - The SSI by the sound matrix's slots (falcon_dsp_ssi()); not yet the
 *   port connector's pins.
 */
#include <string.h>
#include "st_internal.h"

#ifdef ST_TT
#include "dsp56k.h"

#define SRAM_WORDS  32768u

static dsp56k_t s_dsp;
static uint32_t s_sram[SRAM_WORDS];
static uint32_t s_ops[DSP56K_OPS_FULL];     /* (the core's decoded words, one a P: address) */
static bool s_ready, s_reset, s_hreq;

/* Y:$FF00-$FFFF: the SRAM's $3F00-$3FFF (the core's I/O page goes here) */
static uint32_t bus_read(void *ctx, int space, uint16_t a)
{
    (void)ctx;
    return s_sram[space == DSP56K_X ? (a & 0x3FFF) | 0x4000 : space == DSP56K_Y ? a & 0x3FFF : a & 0x7FFF];
}

static void bus_write(void *ctx, int space, uint16_t a, uint32_t v)
{
    (void)ctx;
    uint32_t *w = &s_sram[space == DSP56K_X ? (a & 0x3FFF) | 0x4000 : space == DSP56K_Y ? a & 0x3FFF : a & 0x7FFF];
    *w = v & DSP56K_WORD_MASK;
    dsp56k_wrote(&s_dsp, w, 1);
}

static void hreq(void *ctx, bool asserted)
{
    (void)ctx;
    if (asserted != s_hreq) {
        s_hreq = asserted;
        st_update_irq();
    }
}

static void ready(void)
{
    if (s_ready) {
        return;
    }
    const dsp56k_bus_t bus = { .read = bus_read, .write = bus_write, .hreq = hreq };
    dsp56k_init(&s_dsp, &bus);
    dsp56k_set_ops(&s_dsp, s_ops);
    for (uint32_t a = 0; a < 0x10000; a += 0x4000) {
        dsp56k_map(&s_dsp, DSP56K_X, a, 0x4000, s_sram + 0x4000);
        dsp56k_map(&s_dsp, DSP56K_Y, a, 0x4000, s_sram);
        dsp56k_map(&s_dsp, DSP56K_P, a, 0x4000, s_sram + (a & 0x4000));
    }
    dsp56k_map(&s_dsp, DSP56K_Y, 0xFF00, 256, NULL);
    dsp56k_code_memory(&s_dsp, s_sram, SRAM_WORDS);
    s_reset = true;
    s_ready = true;
}

/* The DSP run up to the bus's time t (falcon_snd.c's, between the sound
 * matrix's slots: everything else goes through falcon_snd_advance()) */
void falcon_dsp_run(uint64_t t)
{
    if (!s_ready) {
        return;
    }
    uint64_t clk = t * 4;
    if (clk > s_dsp.clk) {
        s_dsp.until = clk;
        dsp56k_run(&s_dsp);
    }
}

/* A slot of the sound matrix's on the SSI, now: the word received (its 16
 * bits at RX's top, as a serial line shifts them in whatever the word
 * length) and the one sent (TX, its top 16 bits the line's), *valid when
 * STD drove one */
uint32_t falcon_dsp_ssi(uint32_t rx, bool rx_valid, bool first, bool *valid)
{
    unsigned flags = (rx_valid ? DSP56K_SSI_RX_VALID : 0) | (first ? DSP56K_SSI_FIRST : 0), tx_flags = 0;
    uint32_t tx = s_ready ? dsp56k_ssi_slot(&s_dsp, rx, flags, &tx_flags) : 0;
    *valid = (tx_flags & DSP56K_SSI_TX_VALID) != 0;
    return *valid ? tx : 0;
}

/* Power-on: the SRAM cleared, the DSP held in reset (the YM's port A
 * resets to inputs, high) at the bus's present
 */
void falcon_dsp_power_on(void)
{
    ready();
    memset(s_sram, 0, sizeof(s_sram));
    dsp56k_wrote(&s_dsp, s_sram, SRAM_WORDS);
    s_dsp.clk = s_dsp.until = st_bus_now() * 4;
    dsp56k_set_reset(&s_dsp, true, 1);
    s_reset = true;
    hreq(NULL, false);
}

/* The YM2149's port A (its bit 4 the DSP's RESET, high: held) */
void falcon_dsp_port_a(uint8_t v)
{
    ready();
    bool held = (v & 0x10) != 0;
    if (held != s_reset) {
        falcon_snd_advance(st_bus_now());
        s_reset = held;
        dsp56k_set_reset(&s_dsp, held, 1);
    }
}

uint8_t falcon_dsp_read(uint32_t a)
{
    ready();
    falcon_snd_advance(st_access_now());
    return dsp56k_host_read(&s_dsp, a & 7);
}

void falcon_dsp_write(uint32_t a, uint8_t v)
{
    ready();
    falcon_snd_advance(st_access_now());
    dsp56k_host_write(&s_dsp, a & 7, v);
}

bool falcon_dsp_irq(void)
{
    return s_hreq;
}

/* The interrupt acknowledge: the host interface's IVR */
int falcon_dsp_vector(void)
{
    return s_dsp.hi.ivr;
}

#else
typedef int falcon_dsp_unused;              /* (not a TT build: nothing here) */
#endif
