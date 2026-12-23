/*
 * The TT's SCSI, for ST_TT builds only: an NCR 5380 at $FF8781-$FF878F (odd
 * bytes, register = address >> 1 & 7) as the initiator, the SCSI DMA
 * controller at $FF8701-$FF8715, and esp32emu's SCSI targets (scsi.h: a
 * disk on an image) at IDs 0-6; the TT itself is ID 7. The 5380's
 * interrupt is the TT-MFP's GPIP 7 (high while it's raised), the DMA
 * controller's GPIP 5 (low from a transfer's count running out until the
 * controller is set up again).
 *
 * The bus a byte at a time, as the 5380 shows it: the target holds REQ with
 * its phase (MSG, C/D, I/O) for each byte; the initiator answers with ACK
 * (the initiator command register's bit 4): on ACK the target takes an
 * outgoing byte or lets an incoming one go, REQ falls; when ACK falls the
 * target moves on to the next byte or phase. TOS 3.06's own driver works
 * that way, polled (its select, command, data, status and message
 * routines at $E01B68-$E01D16); a driver's DMA moves a data phase through
 * the DMA controller at once, when both the 5380 (mode bit 1, then "start
 * DMA send" or "initiator receive") and the controller (control bit 1) are
 * set going, and raises the interrupts at its end.
 *
 *   Arbitration (mode bit 0, 2026-12-23): won at once on a free bus, the TT
 *   alone on it: AIP (the initiator command register's bit 6), BSY and the
 *   output data register's ID on the bus until the bit is cleared; that ID
 *   isn't a target at the selection after. TOS selects without it,
 *   UniSoft's System V loader and kernel arbitrate as ID 6 and waited for
 *   AIP forever ("get_fs: failed to get VTOC").
 *   Selection: the initiator drives SEL and the target's ID bit on the data
 *   bus and lets BSY go; a target there answers BSY (scsi_select()).
 *   Phases: DATA OUT 000, DATA IN 001, COMMAND 010, STATUS 011, MESSAGE
 *   OUT 110, MESSAGE IN 111; the bus-and-status register's phase match
 *   compares the target command register's three bits with them. In DMA
 *   mode a REQ with another phase raises the interrupt (phase mismatch,
 *   2026-12-23: System V's kernel sets DMA mode after a command's last
 *   byte and waits for it to learn the next phase).
 *
 * Images open "r+b" (else read-only), written through; they stay in across
 * resets as the ACSI ones do.
 *
 * The Falcon (2026-12-17) has the same 5380 behind its DMA chip (Hatari's
 * wiring): with the mode register's HDC bit (3) set, $FF8604 reaches the
 * 5380's register in the mode's bits 2-0 (fdc.c); its DMA moves through
 * the DMA chip's address and sector count (512 bytes a count:
 * fdc_dma_to_ram()/fdc_dma_from_ram()) while the mode's bits 7-6 are 0, set
 * going by the 5380's start registers or the mode's write; its interrupt
 * joins GPIP 5 with the floppy's and IDE's (low while raised).
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include "st_internal.h"

#ifdef ST_TT
#include "scsi.h"

#define SCSI_IDS        8
#define OWN_ID          7
#define SECTOR          512
#define LIGHT_FRAMES    25

/* The initiator command register */
#define ICR_RST     0x80
#define ICR_ACK     0x10
#define ICR_BSY     0x08
#define ICR_SEL     0x04
#define ICR_ATN     0x02
#define ICR_DBUS    0x01

/* The mode register */
#define MODE_ARB    0x01
#define MODE_DMA    0x02
#define MODE_EOP_IRQ 0x08

/* The DMA controller's control byte ($FF8715) */
#define DMAC_WRITE  0x01                /* memory to SCSI */
#define DMAC_ON     0x02
#define DMAC_ZERO   0x40                /* the byte count ran out */
#define DMAC_BERR   0x80

typedef struct {
    char path[1024];
    FILE *file;
    uint64_t bytes;
    bool write_protected;
    uint32_t last_frame;
    bool used;
} image_t;

static image_t images[SCSI_IDS];
static scsi_target_t targets[SCSI_IDS];
static bool targets_ready;

static struct {
    uint8_t odr, icr, mode, tcr;
    int cur;                            /* the connected target, -1: none */
    scsi_phase_t bus;                   /* the phase of the byte on the bus */
    bool req;                           /* the target's REQ */
    uint8_t data;                       /* the byte it drives (the incoming phases) */
    uint8_t cdb[16];
    int cdb_len, cdb_want;
    bool irq, end_of_dma;
    bool dmac_irq;                      /* the DMA controller's count ran out (GPIP 5 low) */
    bool dma_started, dma_send;         /* the 5380's DMA, and which way */
    uint32_t dma_addr, dma_count;
    uint8_t dma_ctrl;
    uint8_t residue[4];
    uint8_t lanes;                      /* the residue's lanes a transfer in has filled */
    bool arb;                           /* arbitrating (won at once) */
    uint8_t arb_ids;                    /* the output data register as it began: the initiator's ID */
} n = { .cur = -1 };

/* ---- the images ---------------------------------------------------------- */

static bool image_read(void *ctx, uint64_t offset, void *buf, uint32_t bytes)
{
    image_t *im = ctx;
    im->used = true;
    im->last_frame = st.frames;
    return fseeko(im->file, (off_t)offset, SEEK_SET) == 0 && fread(buf, 1, bytes, im->file) == bytes;
}

static bool image_write(void *ctx, uint64_t offset, const void *buf, uint32_t bytes)
{
    image_t *im = ctx;
    im->used = true;
    im->last_frame = st.frames;
    bool ok = fseeko(im->file, (off_t)offset, SEEK_SET) == 0 && fwrite(buf, 1, bytes, im->file) == bytes;
    fflush(im->file);
    return ok;
}

static const scsi_drive_t disk_drive = {
    .type = SCSI_DISK, .vendor = "EMU", .product = "TT SCSI disk", .revision = "1.0", .block = SECTOR,
};

static void targets_init(void)
{
    if (targets_ready) {
        return;
    }
    for (int i = 0; i < SCSI_IDS; i++) {
        scsi_init(&targets[i]);
    }
    targets_ready = true;
}

void st_scsi_eject(int id)
{
    if (id < 0 || id >= OWN_ID) {
        return;
    }
    targets_init();
    image_t *im = &images[id];
    if (im->file) {
        fclose(im->file);
        ST_LOGI("SCSI %d: empty", id);
    }
    memset(im, 0, sizeof(*im));
    if (n.cur == id) {
        n.cur = -1;
        n.req = false;
    }
    scsi_init(&targets[id]);
}

bool st_scsi_insert(int id, const char *path)
{
    if (id < 0 || id >= OWN_ID) {
        return false;
    }
    st_scsi_eject(id);
    image_t *im = &images[id];
    bool write_protected = false;
    FILE *f = fopen(path, "r+b");
    if (f == NULL) {
        f = fopen(path, "rb");
        write_protected = true;
    }
    if (f == NULL) {
        return false;
    }
    off_t size = fseeko(f, 0, SEEK_END) == 0 ? ftello(f) : -1;
    if (size < SECTOR) {
        ST_LOGW("%s: not a hard disk image (%lld bytes)", path, (long long)size);
        fclose(f);
        return false;
    }
    im->file = f;
    im->bytes = (uint64_t)size / SECTOR * SECTOR;
    im->write_protected = write_protected;
    snprintf(im->path, sizeof(im->path), "%s", path);
    scsi_attach(&targets[id], &disk_drive);
    scsi_io_t io = { image_read, image_write, im };
    scsi_medium(&targets[id], &io, im->bytes, write_protected);
    ST_LOGI("SCSI %d: %s, %llu MB%s", id, path, (unsigned long long)(im->bytes >> 20),
            write_protected ? ", write-protected" : "");
    return true;
}

const char *st_scsi_path(int id)
{
    return id >= 0 && id < OWN_ID && images[id].file ? images[id].path : NULL;
}

bool st_scsi_write_protected(int id)
{
    return id >= 0 && id < OWN_ID && images[id].write_protected;
}

uint64_t st_scsi_size(int id)
{
    return id >= 0 && id < OWN_ID && images[id].file ? images[id].bytes : 0;
}

void st_scsi_status(st_scsi_status_t *s)
{
    s->light = -1;
    for (int i = 0; i < ST_SCSI_DEVICES; i++) {
        s->reads[i] = targets_ready ? targets[i].reads : 0;
        s->writes[i] = targets_ready ? targets[i].writes : 0;
        if (s->light < 0 && images[i].used && st.frames - images[i].last_frame < LIGHT_FRAMES) {
            s->light = i;
        }
    }
}

bool tt_scsi_present(void)
{
    for (int i = 0; i < OWN_ID; i++) {
        if (images[i].file) {
            return true;
        }
    }
    return false;
}

FILE *tt_scsi_file(int id, uint32_t *sectors)
{
    if (id < 0 || id >= OWN_ID || images[id].file == NULL) {
        return NULL;
    }
    *sectors = (uint32_t)(images[id].bytes / SECTOR);
    return images[id].file;
}

/* ---- the bus ------------------------------------------------------------- */

static unsigned phase_bits(scsi_phase_t p)
{
    switch (p) {
    case SCSI_PHASE_DATA_IN:  return 1;
    case SCSI_PHASE_COMMAND:  return 2;
    case SCSI_PHASE_STATUS:   return 3;
    case SCSI_PHASE_MSG_OUT:  return 6;
    case SCSI_PHASE_MSG_IN:   return 7;
    default:                  return 0;     /* DATA OUT (and free) */
    }
}

static bool phase_match(void)
{
    return (n.tcr & 7) == phase_bits(n.bus);
}

/* The interrupt lines: the 5380's on the TT-MFP's GPIP 7, the DMA
 * controller's on GPIP 5
 */
static void irq_update(void)
{
    if (ST_FALCON()) {
        fdc_set_scsi_irq(n.irq);            /* (the Falcon's: GPIP 5, with the floppy's) */
        return;
    }
    ttmfp_set_gpip(7, n.irq);
    ttmfp_set_gpip(5, !n.dmac_irq);
}

/* The phase mismatch interrupt: in DMA mode, REQ with a phase the target
 * command register doesn't have
 */
static void check_mismatch(void)
{
    if ((n.mode & MODE_DMA) && n.cur >= 0 && n.req && !phase_match() && !n.irq) {
        n.irq = true;
        irq_update();
    }
}

static void disconnect(void)
{
    n.cur = -1;
    n.req = false;
    n.bus = SCSI_PHASE_FREE;
    n.cdb_len = 0;
}

/* The target moves on (after selection, or ACK falling): the next byte of
 * its phase, or a new phase, or the bus let go
 */
static void target_next(void)
{
    if (n.cur < 0) {
        return;
    }
    scsi_target_t *t = &targets[n.cur];
    for (int guard = 0; guard < 4; guard++) {
        switch (t->phase) {
        case SCSI_PHASE_FREE:
            disconnect();
            return;
        case SCSI_PHASE_DATA_IN: {
            uint8_t b;
            if (scsi_data_in(t, &b, 1) == 1) {
                n.data = b;
                n.bus = SCSI_PHASE_DATA_IN;
                n.req = true;
                return;
            }
            continue;                       /* (nothing more: its phase moved on) */
        }
        case SCSI_PHASE_STATUS:
            n.data = scsi_status(t);
            n.bus = SCSI_PHASE_STATUS;
            n.req = true;
            return;
        case SCSI_PHASE_MSG_IN:
            n.data = scsi_message_in(t);
            n.bus = SCSI_PHASE_MSG_IN;
            n.req = true;
            return;
        default:                            /* the outgoing phases: a byte wanted */
            n.bus = t->phase;
            n.req = true;
            return;
        }
    }
}

/* The byte the initiator gives on ACK, in an outgoing phase */
static void target_take(uint8_t b)
{
    scsi_target_t *t = &targets[n.cur];
    switch (n.bus) {
    case SCSI_PHASE_MSG_OUT:
        scsi_message_out(t, b);
        break;
    case SCSI_PHASE_COMMAND:
        if (n.cdb_len == 0) {
            n.cdb_want = scsi_cdb_length(b);
            if (n.cdb_want == 0) {
                n.cdb_want = 6;
            }
        }
        n.cdb[n.cdb_len++] = b;
        if (n.cdb_len >= n.cdb_want) {
            scsi_command(t, n.cdb, n.cdb_len);
            n.cdb_len = 0;
        }
        break;
    case SCSI_PHASE_DATA_OUT:
        scsi_data_out(t, &b, 1);
        break;
    default:
        break;
    }
}

/* ACK rises: the target takes the byte (or lets it go), REQ falls */
static void ack_rise(void)
{
    if (n.cur < 0 || !n.req) {
        return;
    }
    if (n.bus == SCSI_PHASE_MSG_OUT || n.bus == SCSI_PHASE_COMMAND || n.bus == SCSI_PHASE_DATA_OUT) {
        target_take(n.odr);
    }
    n.req = false;
}

static void select_target(void)
{
    uint8_t ids = n.odr & ~(1u << OWN_ID) & ~n.arb_ids;
    for (int id = 0; id < OWN_ID; id++) {
        if ((ids & (1u << id)) && scsi_present(&targets[id]) &&
            scsi_select(&targets[id], (n.icr & ICR_ATN) != 0)) {
            n.cur = id;
            n.cdb_len = 0;
            target_next();
            return;
        }
    }
}

static void bus_reset(void)
{
    targets_init();
    for (int i = 0; i < SCSI_IDS; i++) {
        scsi_bus_reset(&targets[i]);
    }
    disconnect();
}

static void icr_write(uint8_t v)
{
    uint8_t old = n.icr;
    n.icr = v & 0x9F;
    if ((v & ICR_RST) && !(old & ICR_RST)) {
        bus_reset();
    }
    if (n.cur >= 0) {
        scsi_attention(&targets[n.cur], (v & ICR_ATN) != 0);
    }
    /* Selection: SEL and the target's ID bit driven, BSY let go */
    if (n.cur < 0 && (v & ICR_SEL) && !(v & ICR_BSY) && (v & ICR_DBUS)) {
        select_target();
    }
    if ((v & ICR_ACK) && !(old & ICR_ACK)) {
        ack_rise();
    } else if (!(v & ICR_ACK) && (old & ICR_ACK) && n.cur >= 0 && !n.req) {
        target_next();
        check_mismatch();
    }
}

/* ---- DMA ---------------------------------------------------------------- */

/* A data phase through the DMA controller, as soon as both the 5380 and the
 * controller are set going: bytes until the count runs out or the target
 * leaves the phase; then the end of DMA, the count's zero and the 5380's
 * interrupt (a phase change, or the EOP the mode asks for)
 */
/* The Falcon's: a data phase through the DMA chip, a sector at a time
 * while its count lasts (fdc.c), the DMA chip's mode on (bits 7-6 0)
 */
static void falcon_dma_run(void)
{
    if (!n.dma_started || n.cur < 0 || (fdc_dma_mode() & 0xC0) != 0) {
        return;
    }
    scsi_phase_t want = n.dma_send ? SCSI_PHASE_DATA_OUT : SCSI_PHASE_DATA_IN;
    uint8_t buf[SECTOR];
    while (n.req && n.bus == want && phase_match() && fdc_dma_sectors() > 0) {
        if (n.dma_send) {
            fdc_dma_from_ram(buf, SECTOR);
            for (int i = 0; i < SECTOR && n.req && n.bus == want; i++) {
                target_take(buf[i]);
                n.req = false;
                target_next();
            }
        } else {
            int k = 0;
            while (k < SECTOR && n.req && n.bus == want) {
                buf[k++] = n.data;
                n.req = false;
                target_next();
            }
            fdc_dma_to_ram(buf, k);
        }
    }
    if (fdc_dma_sectors() == 0) {
        n.end_of_dma = true;
        if (n.mode & MODE_EOP_IRQ) {
            n.irq = true;
        }
    }
    if (n.cur < 0 || (n.req && !phase_match())) {
        n.irq = true;                       /* (the phase changed: the target wants status) */
    }
    n.dma_started = false;
    irq_update();
}

/* Bytes in from the bus as the TT's DMA controller writes them (the TT030
 * Hardware Reference Manual's 11.6.1): into the lanes of the long the
 * pointer is in, a long written once its last lane comes; a transfer's
 * last bytes short of a long stay in the residue ($FF8710-$FF8713) for the
 * driver to merge (AHDI 6 does; written at once, its merge put stale
 * residue bytes over a transfer's end: FreeMiNT, loaded from a SCSI disk
 * into TT-RAM, had a relocated word broken) */
static void dma_in(const uint8_t *buf, uint32_t k)
{
    for (uint32_t i = 0; i < k; i++) {
        int lane = n.dma_addr & 3;
        if (lane == 0 && n.lanes == 0 && k - i >= 4) {
            uint32_t whole = (k - i) & ~3u;
            st_ram_write(n.dma_addr, buf + i, whole);
            n.dma_addr += whole;
            i += whole - 1;
            continue;
        }
        n.residue[lane] = buf[i];
        n.lanes |= 1 << lane;
        if (lane == 3) {
            uint32_t base = n.dma_addr & ~3u;
            for (int l = 0; l < 4; l++) {
                if (n.lanes & (1 << l)) {
                    st_ram_write(base + l, &n.residue[l], 1);
                }
            }
            n.lanes = 0;
        }
        n.dma_addr++;
    }
}

static void dma_run(void)
{
    if (ST_FALCON()) {
        falcon_dma_run();
        return;
    }
    if (!n.dma_started || !(n.dma_ctrl & DMAC_ON) || n.cur < 0) {
        return;
    }
    scsi_phase_t want = n.dma_send ? SCSI_PHASE_DATA_OUT : SCSI_PHASE_DATA_IN;
    uint8_t buf[512];
    while (n.dma_count > 0 && n.req && n.bus == want && phase_match()) {
        if (n.dma_send) {
            uint32_t k = n.dma_count < sizeof(buf) ? n.dma_count : sizeof(buf);
            st_ram_read(n.dma_addr, buf, k);
            uint32_t i = 0;
            while (i < k && n.req && n.bus == want) {
                target_take(buf[i++]);
                n.req = false;
                target_next();
            }
            n.dma_addr += i;
            n.dma_count -= i;
        } else {
            uint32_t k = 0;
            while (k < sizeof(buf) && k < n.dma_count && n.req && n.bus == want) {
                buf[k++] = n.data;
                n.req = false;
                target_next();
            }
            dma_in(buf, k);
            n.dma_count -= k;
        }
    }
    if (n.dma_count == 0) {
        n.dma_ctrl |= DMAC_ZERO;
        n.dmac_irq = true;
        n.end_of_dma = true;
        if (n.mode & MODE_EOP_IRQ) {
            n.irq = true;
        }
    }
    if (n.cur < 0 || (n.req && !phase_match())) {
        n.irq = true;                       /* (the phase changed: the target wants status) */
    }
    n.dma_started = false;
    irq_update();
}

/* ---- registers ---------------------------------------------------------- */

static uint8_t ncr_read(int r)
{
    switch (r) {
    case 0:                                 /* current SCSI data */
        if (n.cur >= 0 && (n.bus == SCSI_PHASE_DATA_IN || n.bus == SCSI_PHASE_STATUS || n.bus == SCSI_PHASE_MSG_IN)) {
            return n.data;
        }
        return (n.icr & ICR_DBUS) || n.arb ? n.odr : 0;
    case 1:
        return n.icr | (n.arb ? 0x40 : 0); /* (AIP; never LA, 20h: no one else arbitrates) */
    case 2:
        return n.mode;
    case 3:
        return n.tcr;
    case 4: {                               /* current SCSI bus status */
        uint8_t v = (n.icr & ICR_RST) ? 0x80 : 0;
        if (n.cur >= 0 || (n.icr & ICR_BSY) || n.arb) {
            v |= 0x40;
        }
        if (n.cur >= 0) {
            v |= (n.req ? 0x20 : 0) | (uint8_t)(phase_bits(n.bus) << 2);
        }
        if (n.icr & ICR_SEL) {
            v |= 0x02;
        }
        return v;
    }
    case 5: {                               /* bus and status */
        uint8_t v = 0;
        if (n.end_of_dma) {
            v |= 0x80;
        }
        if ((n.mode & MODE_DMA) && n.req && phase_match()) {
            v |= 0x40;
        }
        if (n.irq) {
            v |= 0x10;
        }
        if (n.cur < 0 || phase_match()) {
            v |= 0x08;
        }
        if (n.icr & ICR_ATN) {
            v |= 0x02;
        }
        if (n.icr & ICR_ACK) {
            v |= 0x01;
        }
        return v;
    }
    case 6:                                 /* input data */
        return n.data;
    default:                                /* reset parity and interrupt */
        n.irq = false;
        irq_update();
        return 0;
    }
}

static void ncr_write(int r, uint8_t v)
{
    switch (r) {
    case 0:
        n.odr = v;
        break;
    case 1:
        icr_write(v);
        break;
    case 2:
        if ((v & MODE_ARB) && !(n.mode & MODE_ARB) && n.cur < 0) {
            n.arb = true;
            n.arb_ids = n.odr;
        } else if (!(v & MODE_ARB)) {
            n.arb = false;
        }
        n.mode = v;
        if (!(v & MODE_DMA)) {
            n.end_of_dma = false;           /* (DMA mode off clears the end) */
            n.dma_started = false;
        }
        check_mismatch();
        break;
    case 3:
        n.tcr = v & 0x0F;
        check_mismatch();
        break;
    case 4:                                 /* select enable: no reselection here */
        break;
    case 5:                                 /* start DMA send */
        n.dma_started = true;
        n.dma_send = true;
        n.end_of_dma = false;
        dma_run();
        break;
    case 7:                                 /* start DMA initiator receive */
        n.dma_started = true;
        n.dma_send = false;
        n.end_of_dma = false;
        dma_run();
        break;
    default:                                /* (6: start DMA target receive) */
        break;
    }
}

/* The DMA controller: address $FF8701-$FF8707, count $FF8709-$FF870F (the
 * highest byte first), the rest data $FF8710-$FF8713, control $FF8715
 */
static uint8_t dmac_read(uint32_t a)
{
    if (a >= 0xFF8701 && a <= 0xFF8707 && (a & 1)) {
        return n.dma_addr >> (8 * ((0xFF8707 - a) >> 1));
    }
    if (a >= 0xFF8709 && a <= 0xFF870F && (a & 1)) {
        return n.dma_count >> (8 * ((0xFF870F - a) >> 1));
    }
    if (a >= 0xFF8710 && a <= 0xFF8713) {
        return n.residue[a - 0xFF8710];
    }
    if (a == 0xFF8715) {
        return n.dma_ctrl;
    }
    return 0;
}

static void dmac_write(uint32_t a, uint8_t v)
{
    if (a >= 0xFF8701 && a <= 0xFF8707 && (a & 1)) {
        int s = 8 * ((0xFF8707 - a) >> 1);
        n.dma_addr = (n.dma_addr & ~(0xFFu << s)) | ((uint32_t)v << s);
        n.lanes = 0;
    } else if (a >= 0xFF8709 && a <= 0xFF870F && (a & 1)) {
        int s = 8 * ((0xFF870F - a) >> 1);
        n.dma_count = (n.dma_count & ~(0xFFu << s)) | ((uint32_t)v << s);
        if (n.dma_count) {
            n.dma_ctrl &= ~DMAC_ZERO;
        }
        n.dmac_irq = false;
    } else if (a >= 0xFF8710 && a <= 0xFF8713) {
        n.residue[a - 0xFF8710] = v;
    } else if (a == 0xFF8715) {
        n.dma_ctrl = (n.dma_ctrl & (DMAC_ZERO | DMAC_BERR)) | (v & (DMAC_ON | DMAC_WRITE));
        n.dmac_irq = false;
        if (n.dma_count == 0) {
            n.dma_ctrl |= DMAC_ZERO;
        }
        dma_run();
    }
    irq_update();
}

/* The Falcon's 5380 through its DMA chip (fdc.c): register r, and the
 * DMA chip's mode written (a DMA the 5380 has started may go now) */
uint8_t falcon_scsi_read(int r)
{
    return ncr_read(r & 7);
}

void falcon_scsi_write(int r, uint8_t v)
{
    ncr_write(r & 7, v);
}

void falcon_scsi_dma_mode(void)
{
    dma_run();
}

bool tt_scsi_read8(uint32_t a, uint8_t *v)
{
    if (a >= 0xFF8780 && a <= 0xFF878F) {
        *v = (a & 1) ? ncr_read((a >> 1) & 7) : 0xFF;
        return true;
    }
    if (a >= 0xFF8700 && a <= 0xFF871F) {
        *v = dmac_read(a);
        return true;
    }
    return false;
}

bool tt_scsi_write8(uint32_t a, uint8_t v)
{
    if (a >= 0xFF8780 && a <= 0xFF878F) {
        if (a & 1) {
            ncr_write((a >> 1) & 7, v);
        }
        return true;
    }
    if (a >= 0xFF8700 && a <= 0xFF871F) {
        dmac_write(a, v);
        return true;
    }
    return false;
}

/* The machine's reset (power-on, the RESET instruction): the 5380 and the
 * DMA controller cleared, the bus let go; the images stay
 */
void tt_scsi_reset(void)
{
    targets_init();
    memset(&n, 0, sizeof(n));
    n.cur = -1;
    n.dma_ctrl = DMAC_ZERO;
    for (int i = 0; i < SCSI_IDS; i++) {
        scsi_release(&targets[i]);
    }
    irq_update();
}

#else
typedef int tt_scsi_unused;                 /* (not a TT build: nothing here) */
#endif
