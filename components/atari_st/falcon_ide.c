/*
 * The Falcon030's IDE port, for ST_TT builds only (sdltt, tt_host): two
 * drives (master and slave) on hard disk images, read and written through.
 * The drive is esp32ami's gayle.c's (from esp32pc's hdc.c: the AT's task
 * file as IDE drives answer it), at the Falcon's addresses (24 bits; Hatari's
 * decoding):
 *
 *   $F00000/$F00002  the data register (16 bits; a long is two of them)
 *   $F00005-$F0001D  the task file's registers 1-7, four bytes apart (error
 *                    and features, count, sector, cylinder low and high,
 *                    drive and head, status and command)
 *   $F00039          alternate status and device control
 *
 * Commands: recalibrate, read and write sectors (and MULTIPLE), verify,
 * seek, diagnostics, initialize device parameters (the CHS geometry from
 * then on), identify, set multiple, set features, flush and the power
 * ones (accepted); CHS or LBA. A drive's geometry: up to 16 heads and 63
 * sectors that divide the image exactly, else 16 x 63. The bus is straight,
 * as Hatari has it: a word read gives a sector's bytes in their order (high,
 * low), so an image in the order TOS sees its bytes (the same as an ACSI or
 * SCSI one) works on either bus, and IDENTIFY's words read as their
 * values. Each sector takes a line, then the interrupt: the drive's INTRQ
 * on GPIP 5 with the floppy's and the DMA chip's (low while raised).
 *
 * The port is there only while an image is in: without one its space is a
 * bus error, which TOS 4 takes for no IDE at once (with the port and no
 * drive it waits out its scan: Hatari leaves the port out for a fast boot
 * the same way).
 */
#include <stdio.h>
#include <string.h>
#include "st_internal.h"

#ifdef ST_TT

#define SECTOR          512
#define BLOCK_MAX       16
#define LINES_A_SECTOR  1
#define LIGHT_FRAMES    10

enum {
    ST_ERR = 0x01, ST_DRQ = 0x08, ST_DSC = 0x10, ST_DRDY = 0x40, ST_BSY = 0x80,
    ER_ABRT = 0x04, ER_IDNF = 0x10, ER_UNC = 0x40,
    CTL_NIEN = 0x02, CTL_SRST = 0x04,
};

typedef struct {
    FILE *file;
    char path[256];
    bool write_protected;
    uint32_t blocks;
    uint16_t cylinders, heads, sectors;         /* its own geometry (IDENTIFY's) */
    uint16_t cur_heads, cur_sectors;            /* INITIALIZE DEVICE PARAMETERS' */
    uint32_t reads, writes;
    uint32_t last_frame;
    bool used;
} drive_t;

static drive_t s_drive[ST_IDE_DEVICES];

static struct {
    uint8_t error, features, count, sector, cyl_lo, cyl_hi, sdh, status, control;
    uint8_t command;
    bool intrq;
    uint8_t buf[SECTOR * BLOCK_MAX];
    int pos, len;                   /* the data transfer: bytes */
    int wait;                       /* lines until the command's next step (0: none) */
    int left;                       /* sectors left */
    int multiple;                   /* SET MULTIPLE's block (0: a sector a DRQ) */
    uint32_t lba;                   /* the next sector */
} g;

static drive_t *selected(void)
{
    drive_t *d = &s_drive[(g.sdh >> 4) & 1];
    return d->file ? d : NULL;
}

bool falcon_ide_present(void)
{
    return s_drive[0].file != NULL || s_drive[1].file != NULL;
}

static void set_intrq(bool on)
{
    g.intrq = on && !(g.control & CTL_NIEN);
    fdc_set_ide_irq(g.intrq);
}

void falcon_ide_reset(void)
{
    uint8_t control = 0;
    memset(&g, 0, sizeof(g));
    g.control = control;
    g.status = ST_DRDY | ST_DSC;
    g.count = 1;
    g.sector = 1;
    for (int i = 0; i < ST_IDE_DEVICES; i++) {
        s_drive[i].cur_heads = s_drive[i].heads;
        s_drive[i].cur_sectors = s_drive[i].sectors;
    }
    fdc_set_ide_irq(false);
}

/* ---- The images ---- */

static void geometry(drive_t *d)
{
    uint32_t best = 0;
    d->heads = 16;
    d->sectors = 63;
    for (int s = 63; s >= 1; s--) {
        for (int h = 16; h >= 1; h--) {
            uint32_t per = (uint32_t)h * s;
            if (per > best && d->blocks % per == 0 && d->blocks / per <= 65535) {
                best = per;
                d->heads = (uint16_t)h;
                d->sectors = (uint16_t)s;
            }
        }
    }
    uint32_t c = d->blocks / ((uint32_t)d->heads * d->sectors);
    d->cylinders = (uint16_t)(c > 65535 ? 65535 : c);
    d->cur_heads = d->heads;
    d->cur_sectors = d->sectors;
}

void st_ide_eject(int n)
{
    if (n >= 0 && n < ST_IDE_DEVICES && s_drive[n].file) {
        fclose(s_drive[n].file);
        memset(&s_drive[n], 0, sizeof(s_drive[n]));
    }
}

bool st_ide_insert(int n, const char *path)
{
    if (n < 0 || n >= ST_IDE_DEVICES) {
        return false;
    }
    st_ide_eject(n);
    drive_t *d = &s_drive[n];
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
    if (size < SECTOR || size / SECTOR > 0x0FFFFFFF) {
        ST_LOGW("%s: not an IDE disk image (%lld bytes)", path, (long long)size);
        fclose(f);
        return false;
    }
    d->file = f;
    d->write_protected = write_protected;
    d->blocks = (uint32_t)(size / SECTOR);
    snprintf(d->path, sizeof(d->path), "%s", path);
    geometry(d);
    ST_LOGI("IDE %d: %s, %lu MB, %u/%u/%u%s", n, path, (unsigned long)(d->blocks >> 11), d->cylinders, d->heads,
            d->sectors, write_protected ? ", write-protected" : "");
    return true;
}

const char *st_ide_path(int n)
{
    return n >= 0 && n < ST_IDE_DEVICES && s_drive[n].file ? s_drive[n].path : NULL;
}

bool st_ide_write_protected(int n)
{
    return n >= 0 && n < ST_IDE_DEVICES && s_drive[n].write_protected;
}

uint64_t st_ide_size(int n)
{
    return n >= 0 && n < ST_IDE_DEVICES && s_drive[n].file ? (uint64_t)s_drive[n].blocks * SECTOR : 0;
}

void st_ide_status(st_ide_status_t *s)
{
    s->light = -1;
    for (int i = 0; i < ST_IDE_DEVICES; i++) {
        s->reads[i] = s_drive[i].reads;
        s->writes[i] = s_drive[i].writes;
        if (s->light < 0 && s_drive[i].used && st.frames - s_drive[i].last_frame < LIGHT_FRAMES) {
            s->light = i;
        }
    }
}

FILE *falcon_ide_file(int n, uint32_t *sectors)
{
    if (n < 0 || n >= ST_IDE_DEVICES || s_drive[n].file == NULL) {
        return NULL;
    }
    *sectors = s_drive[n].blocks;
    return s_drive[n].file;
}

static bool io(drive_t *d, uint32_t lba, int count, bool write_it)
{
    if (lba + (uint32_t)count > d->blocks || fseeko(d->file, (off_t)lba * SECTOR, SEEK_SET) != 0) {
        return false;
    }
    d->used = true;
    d->last_frame = st.frames;
    size_t bytes = (size_t)count * SECTOR;
    if (write_it) {
        d->writes += (uint32_t)count;
        if (fwrite(g.buf, 1, bytes, d->file) != bytes) {
            return false;
        }
        fflush(d->file);
        return true;
    }
    d->reads += (uint32_t)count;
    return fread(g.buf, 1, bytes, d->file) == bytes;
}

/* ---- Commands ---- */

/* The task file's address: LBA, or CHS through the current geometry */
static bool address(drive_t *d, uint32_t *lba)
{
    if (g.sdh & 0x40) {
        *lba = ((uint32_t)(g.sdh & 15) << 24) | ((uint32_t)g.cyl_hi << 16) | ((uint32_t)g.cyl_lo << 8) | g.sector;
        return true;
    }
    uint32_t c = (uint32_t)g.cyl_hi << 8 | g.cyl_lo, h = g.sdh & 15;
    if (g.sector == 0 || g.sector > d->cur_sectors || h >= d->cur_heads) {
        return false;
    }
    *lba = (c * d->cur_heads + h) * d->cur_sectors + g.sector - 1;
    return true;
}

/* The task file after the sectors so far (the next one, as drives leave it) */
static void advance(uint32_t lba)
{
    drive_t *d = selected();
    if (g.sdh & 0x40) {
        g.sector = (uint8_t)lba;
        g.cyl_lo = (uint8_t)(lba >> 8);
        g.cyl_hi = (uint8_t)(lba >> 16);
        g.sdh = (uint8_t)((g.sdh & 0xF0) | ((lba >> 24) & 15));
    } else if (d) {
        uint32_t s = lba % d->cur_sectors, t = lba / d->cur_sectors;
        g.sector = (uint8_t)(s + 1);
        g.sdh = (uint8_t)((g.sdh & 0xF0) | (t % d->cur_heads));
        g.cyl_lo = (uint8_t)(t / d->cur_heads);
        g.cyl_hi = (uint8_t)((t / d->cur_heads) >> 8);
    }
}

static void finish(uint8_t error)
{
    g.error = error;
    g.status = (uint8_t)(ST_DRDY | ST_DSC | (error ? ST_ERR : 0));
    g.pos = g.len = 0;
    g.wait = 0;
    set_intrq(true);
}

static void put_string(uint16_t *w, int words, const char *s)
{
    for (int i = 0; i < words; i++) {
        char a = *s ? *s++ : ' ';
        char b = *s ? *s++ : ' ';
        w[i] = (uint16_t)(a << 8 | b);
    }
}

static void identify(drive_t *d)
{
    uint16_t w[256];
    memset(w, 0, sizeof(w));
    w[0] = 0x0040;
    w[1] = d->cylinders;
    w[3] = d->heads;
    w[4] = (uint16_t)(SECTOR * d->sectors);
    w[5] = SECTOR;
    w[6] = d->sectors;
    put_string(&w[10], 10, "ESP32STE");
    w[20] = 3;
    w[21] = BLOCK_MAX;
    put_string(&w[23], 4, "1.0");
    put_string(&w[27], 20, "ESP32STE IDE DISK IMAGE");
    w[47] = 0x8000 | BLOCK_MAX;
    w[49] = 0x0200;                 /* LBA */
    w[51] = 0x0200;
    w[53] = 1;
    w[54] = (uint16_t)(d->cur_heads && d->cur_sectors ? d->blocks / (d->cur_heads * d->cur_sectors) : 0);
    w[55] = d->cur_heads;
    w[56] = d->cur_sectors;
    uint32_t cur = (uint32_t)w[54] * w[55] * w[56];
    w[57] = (uint16_t)cur;
    w[58] = (uint16_t)(cur >> 16);
    w[59] = g.multiple ? (uint16_t)(0x100 | g.multiple) : 0;
    w[60] = (uint16_t)d->blocks;
    w[61] = (uint16_t)(d->blocks >> 16);
    /* (high byte first: the data register gives each word as its value) */
    for (int i = 0; i < 256; i++) {
        g.buf[2 * i] = (uint8_t)(w[i] >> 8);
        g.buf[2 * i + 1] = (uint8_t)w[i];
    }
}

static int block(void)
{
    int n = (g.command == 0xC4 || g.command == 0xC5) && g.multiple ? g.multiple : 1;
    return n < g.left ? n : g.left;
}

static void read_block(void)
{
    drive_t *d = selected();
    int n = block();
    if (!d || !io(d, g.lba, n, false)) {
        finish(ER_IDNF);
        return;
    }
    g.lba += (uint32_t)n;
    g.left -= n;
    advance(g.lba);
    g.pos = 0;
    g.len = n * SECTOR;
    g.status = ST_DRDY | ST_DSC | ST_DRQ;
    set_intrq(true);
}

static void command(uint8_t cmd)
{
    drive_t *d = selected();
    g.command = cmd;
    if (!d) {
        return;                     /* no drive answers */
    }
    set_intrq(false);
    g.error = 0;
    switch (cmd) {
    case 0x20: case 0x21: case 0xC4:            /* READ SECTORS, READ MULTIPLE */
    case 0x30: case 0x31: case 0xC5: {          /* WRITE SECTORS, WRITE MULTIPLE */
        if ((cmd == 0xC4 || cmd == 0xC5) && !g.multiple) {
            finish(ER_ABRT);
            return;
        }
        uint32_t lba;
        if (!address(d, &lba)) {
            finish(ER_IDNF);
            return;
        }
        g.lba = lba;
        g.left = g.count ? g.count : 256;
        if (cmd == 0x30 || cmd == 0x31 || cmd == 0xC5) {
            if (d->write_protected) {
                finish(ER_ABRT);
                return;
            }
            g.pos = 0;
            g.len = block() * SECTOR;
            g.status = ST_DRDY | ST_DSC | ST_DRQ;     /* the first block's data now, no interrupt */
            return;
        }
        g.status = ST_DRDY | ST_DSC | ST_BSY;
        g.wait = LINES_A_SECTOR * block();
        return;
    }
    case 0x40: case 0x41:                       /* READ VERIFY */
    case 0x70:                                  /* SEEK */
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
        g.status = ST_DRDY | ST_DSC | ST_BSY;
        g.wait = LINES_A_SECTOR;
        return;
    case 0x90:                                  /* EXECUTE DEVICE DIAGNOSTIC: passed */
        g.error = 0x01;
        g.status = ST_DRDY | ST_DSC;
        set_intrq(true);
        return;
    case 0x91:                                  /* INITIALIZE DEVICE PARAMETERS */
        d->cur_heads = (uint16_t)((g.sdh & 15) + 1);
        d->cur_sectors = g.count;
        finish(0);
        return;
    case 0xC6:                                  /* SET MULTIPLE MODE */
        if (g.count > BLOCK_MAX || (g.count & (g.count - 1))) {
            finish(ER_ABRT);
        } else {
            g.multiple = g.count;
            finish(0);
        }
        return;
    case 0xEC:                                  /* IDENTIFY DEVICE */
        identify(d);
        g.pos = 0;
        g.len = SECTOR;
        g.status = ST_DRDY | ST_DSC | ST_DRQ;
        set_intrq(true);
        return;
    case 0xEF:                                  /* SET FEATURES */
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE5: case 0xE6: case 0xE7:
    case 0x94: case 0x95: case 0x96: case 0x97: case 0x98: case 0x99:
        finish(0);
        return;
    default:
        finish(ER_ABRT);
        return;
    }
}

/* Each line: a command's next step after its time */
void falcon_ide_line(void)
{
    if (g.wait == 0 || --g.wait > 0) {
        return;
    }
    switch (g.command) {
    case 0x20: case 0x21: case 0xC4:
        read_block();
        break;
    case 0x30: case 0x31: case 0xC5:
        if (g.left == 0) {
            finish(0);
        } else {
            g.pos = 0;
            g.len = block() * SECTOR;
            g.status = ST_DRDY | ST_DSC | ST_DRQ;
            set_intrq(true);
        }
        break;
    case 0x40: case 0x41: {
        drive_t *d = selected();
        uint32_t lba;
        int n = g.count ? g.count : 256;
        finish(d && address(d, &lba) && lba + (uint32_t)n <= d->blocks ? 0 : ER_IDNF);
        break;
    }
    default:
        finish(0);
        break;
    }
}

/* ---- The data register ---- */

static uint16_t data_read(void)
{
    if (g.pos >= g.len) {
        return 0xFFFF;
    }
    uint16_t v = (uint16_t)(g.buf[g.pos] << 8 | g.buf[g.pos + 1]);
    g.pos += 2;
    if (g.pos >= g.len) {
        g.status &= (uint8_t)~ST_DRQ;
        if ((g.command == 0x20 || g.command == 0x21 || g.command == 0xC4) && g.left > 0) {
            g.status |= ST_BSY;
            g.wait = LINES_A_SECTOR * block();
        }
    }
    return v;
}

static void data_write(uint16_t v)
{
    if (g.pos >= g.len) {
        return;
    }
    g.buf[g.pos] = (uint8_t)(v >> 8);
    g.buf[g.pos + 1] = (uint8_t)v;
    g.pos += 2;
    if (g.pos < g.len) {
        return;
    }
    drive_t *d = selected();
    int n = g.len / SECTOR;
    g.status &= (uint8_t)~ST_DRQ;
    if (!d || !io(d, g.lba, n, true)) {
        finish(ER_IDNF);
        return;
    }
    g.lba += (uint32_t)n;
    g.left -= n;
    advance(g.lba);
    g.status |= ST_BSY;
    g.wait = LINES_A_SECTOR * n;
}

/* ---- The bus ($F00000-$F0003F: the 24-bit address) ---- */

uint8_t falcon_ide_read8(uint32_t a)
{
    drive_t *d = selected();
    switch (a & 0x3F) {
    case 0x05: return g.error;
    case 0x09: return g.count;
    case 0x0D: return g.sector;
    case 0x11: return g.cyl_lo;
    case 0x15: return g.cyl_hi;
    case 0x19: return (uint8_t)(g.sdh | 0xA0);
    case 0x1D:
        if (!d) {
            return 0;               /* (no drive: nothing pulls the bus up) */
        }
        set_intrq(false);
        return g.status;
    case 0x39: return d ? g.status : 0;     /* alternate status */
    default: return 0xFF;
    }
}

uint16_t falcon_ide_read16(uint32_t a)
{
    if ((a & 0x3C) == 0) {
        return data_read();         /* ($F00000, $F00002) */
    }
    uint8_t v = falcon_ide_read8(a | 1);
    return (uint16_t)(0xFF00 | v);
}

void falcon_ide_write8(uint32_t a, uint8_t v)
{
    switch (a & 0x3F) {
    case 0x05: g.features = v; break;
    case 0x09: g.count = v; break;
    case 0x0D: g.sector = v; break;
    case 0x11: g.cyl_lo = v; break;
    case 0x15: g.cyl_hi = v; break;
    case 0x19: g.sdh = v; break;
    case 0x1D: command(v); break;
    case 0x39:
        if ((v & CTL_SRST) && !(g.control & CTL_SRST)) {
            falcon_ide_reset();
        }
        g.control = v;
        set_intrq(g.intrq);
        break;
    default:
        break;
    }
}

void falcon_ide_write16(uint32_t a, uint16_t v)
{
    if ((a & 0x3C) == 0) {
        data_write(v);
        return;
    }
    falcon_ide_write8(a | 1, (uint8_t)v);
}

#else
typedef int falcon_ide_unused;              /* (not a TT build: nothing here) */
#endif
