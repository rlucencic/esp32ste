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
#include <stdio.h>
#include "st_internal.h"

#ifdef ST_TT
#include "dsp56k.h"
#include "m68k.h"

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

/* Port C written: PC4 (SC1) driven high as an output asks the sound
 * matrix for DMA play's next word in handshake mode (Hatari's; NoCrew's MP2
 * decoder sets it, waits for RDF, clears it) */
static void port_out(void *ctx, int port, uint16_t levels, uint16_t ddr)
{
    (void)ctx;
    if (port == 1 && (ddr & levels & 0x10)) {
        falcon_snd_dsp_request();
    }
    if (port == 1 && (ddr & levels & 0x20)) {
        falcon_snd_dsp_rec_ready();
    }
}

static void ready(void)
{
    if (s_ready) {
        return;
    }
    const dsp56k_bus_t bus = { .read = bus_read, .write = bus_write, .hreq = hreq, .port_out = port_out };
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

/* The host build's DSP stop (ST_DSPSTOP=<P: address>:<frame>): from that
 * frame the DSP runs an instruction at a time, and the first time it is at
 * the address its registers and its X:, Y: and P: memory (the SRAM's 32K
 * words each way, as it sees them) go to ST_DSPDUMP's file, as text */
int st_debug_dsp_stop = -1;
uint32_t st_debug_dsp_stop_frame;
const char *st_debug_dsp_dump;
uint32_t st_debug_dsp_trace;            /* (ST_DSPTRACE=<n>: then n instructions, one a line, to stdout) */

static void dsp_dump(void)
{
    FILE *f = fopen(st_debug_dsp_dump ? st_debug_dsp_dump : "dsp.dump", "w");
    if (f == NULL) {
        return;
    }
    fprintf(f, "frame %u, 68030 PC $%06X, DSP instructions %llu\n", (unsigned)st.frames,
            (unsigned)(m68k_get_reg(NULL, M68K_REG_PPC) & 0xFFFFFF), (unsigned long long)s_dsp.insns);
    fprintf(f, "PC %04X SR %04X OMR %02X SP %02X LA %04X LC %04X\n", s_dsp.pc, s_dsp.sr, s_dsp.omr, s_dsp.sp,
            s_dsp.la, s_dsp.lc);
    fprintf(f, "A %014llX B %014llX\n", (unsigned long long)(dsp56k_acc(&s_dsp, 0) & 0xFFFFFFFFFFFFFFull),
            (unsigned long long)(dsp56k_acc(&s_dsp, 1) & 0xFFFFFFFFFFFFFFull));
    fprintf(f, "X0 %06X X1 %06X Y0 %06X Y1 %06X\n", (unsigned)s_dsp.x0 & 0xFFFFFF, (unsigned)s_dsp.x1 & 0xFFFFFF,
            (unsigned)s_dsp.y0 & 0xFFFFFF, (unsigned)s_dsp.y1 & 0xFFFFFF);
    for (int i = 0; i < 8; i++) {
        fprintf(f, "R%d %04X N%d %04X M%d %04X\n", i, s_dsp.r[i], i, s_dsp.n[i], i, s_dsp.m[i]);
    }
    for (int i = 1; i < 16; i++) {
        fprintf(f, "SS%d %04X %04X\n", i, s_dsp.ssh[i], s_dsp.ssl[i]);
    }
    static const char spaces[] = "XYP";
    static const int space_ids[] = { DSP56K_X, DSP56K_Y, DSP56K_P };
    for (int s = 0; s < 3; s++) {
        for (unsigned a = 0; a < 0x8000; a++) {
            fprintf(f, "%c:%04X %06X\n", spaces[s], a, (unsigned)dsp56k_peek(&s_dsp, space_ids[s], (uint16_t)a));
        }
    }
    fclose(f);
    ST_LOGI("DSP stop: at P:$%04X in frame %u, dumped", s_dsp.pc, (unsigned)st.frames);
}

/* The DSP run up to the bus's time t (falcon_snd.c's, between the sound
 * matrix's slots: everything else goes through falcon_snd_advance()) */
void falcon_dsp_run(uint64_t t)
{
    if (!s_ready) {
        return;
    }
    uint64_t clk = t * 4;
    static bool tracing;
    while (((st_debug_dsp_stop >= 0 && st.frames >= st_debug_dsp_stop_frame) || tracing) && clk > s_dsp.clk) {
        if (!tracing && s_dsp.pc == st_debug_dsp_stop && !s_dsp.in_reset && !s_dsp.in_vector) {
            dsp_dump();
            st_debug_dsp_stop = -1;
            tracing = st_debug_dsp_trace > 0;
        }
        if (tracing) {
            char buf[64];
            dsp56k_disassemble(&s_dsp, s_dsp.pc, buf, sizeof(buf));
            printf("DSP %04X %-34s A %014llX B %014llX X %06X %06X Y %06X %06X R %04X %04X %04X %04X %04X %04X "
                   "%04X %04X SR %04X SP %02X SS %04X %04X LA %04X LC %04X%s\n", s_dsp.pc, buf,
                   (unsigned long long)(dsp56k_acc(&s_dsp, 0) & 0xFFFFFFFFFFFFFFull),
                   (unsigned long long)(dsp56k_acc(&s_dsp, 1) & 0xFFFFFFFFFFFFFFull), (unsigned)s_dsp.x0 & 0xFFFFFF,
                   (unsigned)s_dsp.x1 & 0xFFFFFF, (unsigned)s_dsp.y0 & 0xFFFFFF, (unsigned)s_dsp.y1 & 0xFFFFFF,
                   s_dsp.r[0], s_dsp.r[1], s_dsp.r[2], s_dsp.r[3], s_dsp.r[4], s_dsp.r[5], s_dsp.r[6], s_dsp.r[7],
                   s_dsp.sr, s_dsp.sp, s_dsp.ssh[s_dsp.sp & 15], s_dsp.ssl[s_dsp.sp & 15], s_dsp.la, s_dsp.lc,
                   s_dsp.in_vector ? " (vector)" : "");
            tracing = --st_debug_dsp_trace > 0;
        } else if (st_debug_dsp_stop < 0) {
            break;
        }
        dsp56k_step(&s_dsp);
    }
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
    static int underruns;
    if (st_debug_dsp && (tx_flags & DSP56K_SSI_TX_UNDERRUN) && underruns < 6) {
        underruns++;
        ST_LOGI("DSP SSI underrun at P:$%04X (clock %llu), CRA $%04X CRB $%04X PCC $%04X IPR $%04X SR $%04X, frame %u",
                s_dsp.pc, (unsigned long long)s_dsp.clk, s_dsp.ssi.cra, s_dsp.ssi.crb, s_dsp.pcc, s_dsp.ipr, s_dsp.sr,
                (unsigned)st.frames);
    }
    return *valid ? tx : 0;
}

/* A word to the SSI's receiver on its own clock (the sound matrix's DMA
 * handshake: RX's top 16 bits), its transmitter untouched */
void falcon_dsp_ssi_receive(uint32_t rx)
{
    unsigned tx_flags;
    if (s_ready) {
        (void)dsp56k_ssi_slot(&s_dsp, rx, DSP56K_SSI_RX_VALID | DSP56K_SSI_RX_ONLY, &tx_flags);
    }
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

bool st_debug_dsp;                      /* log each host interface access (the host build's ST_DSPLOG) */

uint8_t falcon_dsp_read(uint32_t a)
{
    ready();
    falcon_snd_advance(st_access_now());
    if (st_debug_dsp && (a & 7) == 7) {
        ST_LOGI("DSP word to host $%02X%02X%02X, ISR $%02X", s_dsp.hi.rx[0], s_dsp.hi.rx[1], s_dsp.hi.rx[2],
                s_dsp.hi.isr);
    }
    uint8_t v = dsp56k_host_read(&s_dsp, a & 7);
    if (st_debug_dsp) {
        ST_LOGI("DSP host read  $%06X = $%02X, DSP PC $%04X%s, frame %u PC $%06X", (unsigned)a, v, s_dsp.pc,
                s_dsp.in_reset ? " (reset)" : "", (unsigned)st.frames,
                (unsigned)(m68k_get_reg(NULL, M68K_REG_PPC) & 0xFFFFFF));
    }
    return v;
}

void falcon_dsp_write(uint32_t a, uint8_t v)
{
    ready();
    falcon_snd_advance(st_access_now());
    if (st_debug_dsp) {
        ST_LOGI("DSP host write $%06X = $%02X, DSP PC $%04X%s, frame %u PC $%06X", (unsigned)a, v, s_dsp.pc,
                s_dsp.in_reset ? " (reset)" : "", (unsigned)st.frames,
                (unsigned)(m68k_get_reg(NULL, M68K_REG_PPC) & 0xFFFFFF));
    }
    if (st_debug_dsp && (a & 7) == 7 && !(s_dsp.hi.isr & 0x02)) {
        ST_LOGI("DSP host word written over one not yet taken (TXDE clear): DSP PC $%04X HSR $%02X, frame %u PC $%06X",
                s_dsp.pc, s_dsp.hi.hsr, (unsigned)st.frames, (unsigned)(m68k_get_reg(NULL, M68K_REG_PPC) & 0xFFFFFF));
    }
    dsp56k_host_write(&s_dsp, a & 7, v);
    if (st_debug_dsp && (a & 7) == 7) {
        ST_LOGI("DSP host word $%02X%02X%02X", s_dsp.hi.tx[0], s_dsp.hi.tx[1], s_dsp.hi.tx[2]);
    }
}

/* The host build's summary at a run's end: where the DSP is, its host
 * interface and SSI, its vectors, the code around its PC (and from P:dis
 * too, unless -1) */
void falcon_dsp_debug_summary(int dis)
{
    if (!s_ready) {
        return;
    }
    ST_LOGI("DSP: PC $%04X SR $%04X%s%s, %u instructions, HCR $%02X HSR $%02X ICR $%02X CVR $%02X ISR $%02X "
            "IVR $%02X, HRX $%06X HTX $%06X", s_dsp.pc, s_dsp.sr, s_dsp.in_reset ? ", reset held" : "",
            s_dsp.wait_state ? ", waiting" : "", (unsigned)s_dsp.insns, s_dsp.hi.hcr, s_dsp.hi.hsr, s_dsp.hi.icr,
            s_dsp.hi.cvr, s_dsp.hi.isr, s_dsp.hi.ivr, (unsigned)s_dsp.hi.hrx, (unsigned)s_dsp.hi.htx);
    ST_LOGI("DSP: IPR $%04X, SSI CRA $%04X CRB $%04X SR $%02X, pending $%08X, vector %d at $%04X",
            s_dsp.ipr, s_dsp.ssi.cra, s_dsp.ssi.crb, s_dsp.ssi.sr, (unsigned)s_dsp.pending, s_dsp.in_vector,
            s_dsp.vec_addr);
    for (uint16_t v = 0; v < 0x40; v += 2) {
        uint32_t w0 = dsp56k_peek(&s_dsp, DSP56K_P, v), w1 = dsp56k_peek(&s_dsp, DSP56K_P, v + 1);
        if (w0 || w1) {
            char b0[64], b1[64];
            dsp56k_disassemble(&s_dsp, v, b0, sizeof(b0));
            dsp56k_disassemble(&s_dsp, v + 1, b1, sizeof(b1));
            ST_LOGI("  vector P:$%04X %s ; %s", v, b0, b1);
        }
    }
    if (dis >= 0) {                             /* (the host's ST_DSPDIS: P: code from there too) */
        uint16_t p = (uint16_t)dis;
        for (int i = 0; i < 24; i++) {
            char buf[64];
            int w = dsp56k_disassemble(&s_dsp, p, buf, sizeof(buf));
            ST_LOGI("  P:$%04X %s", p, buf);
            p += w > 0 ? w : 1;
        }
    }
    uint16_t a = s_dsp.pc >= 8 ? s_dsp.pc - 8 : 0;
    for (int i = 0; i < 20; i++) {
        char buf[64];
        int w = dsp56k_disassemble(&s_dsp, a, buf, sizeof(buf));
        ST_LOGI("  P:$%04X %s%s", a, buf, a == s_dsp.pc ? "   <--" : "");
        a += w > 0 ? w : 1;
    }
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
