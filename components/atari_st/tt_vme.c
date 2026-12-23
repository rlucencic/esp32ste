/*
 * The TT's VME bus with one card in it (ST_TT builds, the TT alone): Riebl's
 * VME LAN card, an AMD Am7990 LANCE (esp32emu's am7990) with 64 KB of RAM
 * of its own, which is all the LANCE sees. Its map as FreeMiNT's LANCE
 * driver has it for the TT (RIEBLTT.XIF; read as a hardware reference
 * only), in the TT's A24 VME space at $FE000000:
 *
 *   $FE00FFF0  the LANCE's register data port (RDP, a word)
 *   $FE00FFF2  its register address port (RAP)
 *   $FE010000-$FE01FFFF  the card's RAM (battery backed: the Ethernet
 *              address in its first bytes, where the initialization block
 *              begins, and after Riebl's magic at $EE8A; its last byte the
 *              vector the card answers its interrupt acknowledge with)
 *   $FEC0FFF0, $FEC10000  the same again: System V's jumper setting
 *              (card_addr())
 *
 * The rest of the VME spaces ($FE000000-$FEFFFFFF) gives bus errors: no
 * other card. The LANCE's INTR is VME IRQ 5: the 68030's level 5 while the
 * SCU's VME mask ($FF8E0D) has bit 5 (TOS 3.06 sets it), acknowledged
 * after the SCC (the manual: the motherboard's first). The LANCE's
 * addresses are the RAM's offsets (their low 16 bits); a word of the RAM is
 * the 68030's word and the LANCE's (DAL15:8 the even byte), as on the
 * SPARCstation. The cable is the front end's (st_tt_lan_tx(),
 * st_tt_lan_receive()); without one the LANCE has no transceiver (a frame
 * sent: loss of carrier).
 */
#ifdef ST_TT

#include <string.h>
#include "st_internal.h"
#include "am7990.h"

#define VME_START       0xFE000000u
#define VME_END         0xFF000000u
#define CARD_RDP        0xFE00FFF0u
#define CARD_RAP        0xFE00FFF2u
#define CARD_RAM        0xFE010000u
#define RAM_SIZE        0x10000u
#define RIEBL_MAGIC_AT  0xEE8Au         /* (in the card's RAM) */

/* The card's Ethernet address: Riebl's 00:00:36, 04 for a VME card (the
 * driver checks those four), then the card's own two */
static const uint8_t s_mac[6] = { 0x00, 0x00, 0x36, 0x04, 0x54, 0x54 };

static uint8_t s_ram[RAM_SIZE];         /* in address order (the 68030's bytes) */
static am7990_t s_lance;
static bool s_ready, s_irq;
static void (*s_tx)(const uint8_t *frame, int len);

static int lance_dma_read(void *ctx, uint32_t addr, uint8_t *buf, int n)
{
    (void)ctx;
    for (int i = 0; i < n; i++) {
        buf[i] = s_ram[(addr + i) & (RAM_SIZE - 1)];
    }
    return 0;
}

static int lance_dma_write(void *ctx, uint32_t addr, const uint8_t *buf, int n)
{
    (void)ctx;
    for (int i = 0; i < n; i++) {
        s_ram[(addr + i) & (RAM_SIZE - 1)] = buf[i];
    }
    return 0;
}

static void lance_irq(void *ctx, bool on)
{
    (void)ctx;
    s_irq = on;
    st_update_irq();
}

static void lance_send(void *ctx, const uint8_t *frame, int len)
{
    (void)ctx;
    if (s_tx) {
        s_tx(frame, len);
    }
}

/* The card at power-on: its RAM's Ethernet address as the driver reads it
 * (the init block's PADR, the bytes of each word swapped: the LANCE takes a
 * word's low byte first) */
static void card_ready(void)
{
    if (s_ready) {
        return;
    }
    memset(s_ram, 0, sizeof(s_ram));
    for (int i = 0; i < 6; i++) {
        s_ram[2 + (i ^ 1)] = s_mac[i];
    }
    /* The battery-backed copy the drivers look for: Riebl's magic at $EE8A
     * and the address after it at $EE8E, in the 68030's byte order
     * (System V's la driver: "Ethernet address not set" without it, its
     * network down; NetBSD's le: "without battery", a default address) */
    static const uint8_t magic[4] = { 0x09, 0x05, 0x19, 0x90 };
    memcpy(s_ram + RIEBL_MAGIC_AT, magic, 4);
    memcpy(s_ram + RIEBL_MAGIC_AT + 4, s_mac, 6);
    am7990_config_t cfg = {
        .time_hz = ST_CPU_HZ, .dma_read = lance_dma_read, .dma_write = lance_dma_write,
        .irq = lance_irq, .wire_send = s_tx ? lance_send : NULL,
    };
    am7990_init(&s_lance, &cfg);
    s_ready = true;
}

void tt_vme_reset(void)
{
    card_ready();
    s_irq = false;
    am7990_reset(&s_lance, st_bus_now());
}

void tt_vme_line(uint64_t bus_now)
{
    if (s_ready) {
        am7990_sync(&s_lance, bus_now);
    }
}

bool tt_vme_irq(void)
{
    return s_irq && tt_scu_vme_mask(5);
}

int tt_vme_ack(void)
{
    return s_ram[RAM_SIZE - 1];
}

/* The card's jumpers set its base in the A24 space: FreeMiNT's driver and
 * NetBSD's le look for it at $00FFF0/$010000, UniSoft's System V at
 * $C0FFF0/$C10000 (atariunix.com's readme: "the Riebl card at VME
 * 0xC10000"). It answers at both here (a real card at one), so each
 * finds it with no setting: none of them probes the other's place
 * (2026-12-23). An address at the second base, as at the first
 */
#define ALT_BASE        0x00C00000u
static uint32_t card_addr(uint32_t a)
{
    if (a - (CARD_RDP + ALT_BASE) < (CARD_RAM + RAM_SIZE) - CARD_RDP) {
        return a - ALT_BASE;
    }
    return a;
}

/* An access to the VME spaces: false for a bus error (no card there) */
static bool card_word(uint32_t a)
{
    return a == CARD_RDP || a == CARD_RAP;
}

bool tt_vme_read16(uint32_t a, uint16_t *v)
{
    card_ready();
    a = card_addr(a);
    if (card_word(a)) {
        *v = am7990_read(&s_lance, a == CARD_RAP, st_access_now());
        return true;
    }
    if (a - CARD_RAM < RAM_SIZE - 1) {
        uint32_t o = (a - CARD_RAM) & ~1u;
        *v = (uint16_t)(s_ram[o] << 8 | s_ram[o + 1]);
        return true;
    }
    return false;
}

bool tt_vme_read8(uint32_t a, uint8_t *v)
{
    card_ready();
    a = card_addr(a);
    if (card_word(a & ~1u)) {
        uint16_t w = am7990_read(&s_lance, (a & ~1u) == CARD_RAP, st_access_now());
        *v = (a & 1) ? w : w >> 8;
        return true;
    }
    if (a - CARD_RAM < RAM_SIZE) {
        *v = s_ram[a - CARD_RAM];
        return true;
    }
    return false;
}

bool tt_vme_write16(uint32_t a, uint16_t v)
{
    card_ready();
    a = card_addr(a);
    if (card_word(a)) {
        am7990_write(&s_lance, a == CARD_RAP, v, st_access_now());
        return true;
    }
    if (a - CARD_RAM < RAM_SIZE - 1) {
        uint32_t o = (a - CARD_RAM) & ~1u;
        s_ram[o] = v >> 8;
        s_ram[o + 1] = v;
        return true;
    }
    return false;
}

bool tt_vme_write8(uint32_t a, uint8_t v)
{
    card_ready();
    a = card_addr(a);
    if (card_word(a & ~1u)) {
        return true;                        /* (the LANCE's registers are words: a byte goes nowhere) */
    }
    if (a - CARD_RAM < RAM_SIZE) {
        s_ram[a - CARD_RAM] = v;
        return true;
    }
    return false;
}

void st_tt_lan_tx(void (*tx)(const uint8_t *frame, int len))
{
    s_tx = tx;
    if (s_ready) {
        s_lance.cfg.wire_send = tx ? lance_send : NULL;
    }
}

int st_tt_lan_receive(const uint8_t *frame, int len)
{
    if (!s_ready || st.model != ST_MODEL_TT) {
        return ST_LAN_DROPPED;
    }
    int r = am7990_wire_receive(&s_lance, frame, len, st_bus_now());
    return r == AM7990_WIRE_BUSY ? ST_LAN_BUSY : r == AM7990_WIRE_TAKEN ? ST_LAN_TAKEN : ST_LAN_DROPPED;
}

void st_tt_lan_status(st_tt_lan_status_t *s)
{
    memset(s, 0, sizeof(*s));
    if (!s_ready) {
        return;
    }
    memcpy(s->mac, s_mac, 6);
    s->running = (s_lance.csr0 & (AM7990_RXON | AM7990_TXON)) != 0;
}

#endif
