/*
 * Pasti images formatted (floppy.c): a small single-sided STX made here,
 * then through the controller's calls: a track formatted as TOS does
 * (the sector written there before gone), one with odd IDs (a wrong ID
 * CRC, no data field, a deleted mark, a data field of the wrong length,
 * 1024 bytes, another track's number), a sector written over a formatted
 * one, all of it again after an eject and insert; a track formatted twice
 * (the last one counts), a track the image doesn't have, and a write-
 * protected image refusing it.
 *
 *   stx_test
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../floppy.c"

void fdc_disk_changed(int drive)
{
}

static int failures;

#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static char s_dir[256];

static void path(char *out, const char *name)
{
    snprintf(out, 300, "%s/%s", s_dir, name);
}

#define TRACKS  4
#define SPT     9

static uint8_t pattern(int track, int sector, int i, int salt)
{
    return (uint8_t)(track * 37 + sector * 11 + i * 3 + salt);
}

static uint8_t want(int track, int sector, int i, int salt);

static void put16(uint8_t *p, int v)
{
    p[0] = v;
    p[1] = v >> 8;
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v & 0xFFFF);
    put16(p + 2, v >> 16);
}

/* Tracks 0..TRACKS-1, side 0: standard sectors (no descriptors) */
static void make_stx(const char *file)
{
    FILE *f = fopen(file, "wb");
    uint8_t h[16] = { 'R', 'S', 'Y', 0 };
    put16(h + 4, 3);
    h[10] = TRACKS;
    h[11] = 2;
    fwrite(h, 1, sizeof(h), f);
    for (int t = 0; t < TRACKS; t++) {
        uint8_t r[16] = { 0 };
        put32(r, 16 + SPT * SECTOR);
        put16(r + 8, SPT);
        put16(r + 12, TRACK_BYTES);
        r[14] = t;
        fwrite(r, 1, sizeof(r), f);
        for (int s = 1; s <= SPT; s++) {
            for (int i = 0; i < SECTOR; i++) {
                fputc(want(t, s, i, 0), f);
            }
        }
    }
    fclose(f);
}

/* A write track's bytes as a formatter writes them */
typedef struct {
    uint8_t b[TRACK_BYTES];
    int n;
} raw_t;

static void raw_put(raw_t *r, uint8_t v, int count)
{
    while (count-- > 0 && r->n < TRACK_BYTES) {
        r->b[r->n++] = v;
    }
}

/* An ID; crc false: two bytes of its own instead of $F7 */
static void raw_id(raw_t *r, int track, int side, int sector, int size, bool crc)
{
    raw_put(r, 0x00, 12);
    raw_put(r, 0xF5, 3);
    raw_put(r, 0xFE, 1);
    raw_put(r, track, 1);
    raw_put(r, side, 1);
    raw_put(r, sector, 1);
    raw_put(r, size, 1);
    if (crc) {
        raw_put(r, 0xF7, 1);
    } else {
        raw_put(r, 0x12, 1);
        raw_put(r, 0x34, 1);
    }
    raw_put(r, 0x4E, 22);
}

/* A data field of n bytes (its CRC after them) */
static void raw_data(raw_t *r, int mark, int n, int track, int sector, int salt)
{
    raw_put(r, 0x00, 12);
    raw_put(r, 0xF5, 3);
    raw_put(r, mark, 1);
    for (int i = 0; i < n; i++) {
        uint8_t v = pattern(track, sector, i, salt);
        raw_put(r, v >= 0xF5 && v <= 0xF7 ? 0xE5 : v, 1);   /* (those three are the formatter's own) */
    }
    raw_put(r, 0xF7, 1);
    raw_put(r, 0x4E, 40);
}

static uint8_t want(int track, int sector, int i, int salt)
{
    uint8_t v = pattern(track, sector, i, salt);
    return v >= 0xF5 && v <= 0xF7 ? 0xE5 : v;
}

/* As TOS formats: 9 sectors 512 bytes, interleave 1 */
static void tos_track(raw_t *r, int track, int side, int salt)
{
    r->n = 0;
    raw_put(r, 0x4E, 60);
    for (int s = 1; s <= SPT; s++) {
        raw_id(r, track, side, s, 2, true);
        raw_data(r, 0xFB, SECTOR, track, s, salt);
    }
    raw_put(r, 0x4E, TRACK_BYTES);
}

static bool data_is(int drive, int index, int track, int sector, int n, int salt)
{
    static uint8_t buf[1024];
    if (floppy_sector_data(drive, index, buf) != n) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        if (buf[i] != want(track, sector, i, salt)) {
            return false;
        }
    }
    return true;
}

static void check_tos_track(int track, int side, int salt, const char *when)
{
    const floppy_track_t *t = floppy_track(0, track, side);
    CHECK(t && t->count == SPT, "%s: track %d: %d IDs", when, track, t ? t->count : -1);
    for (int i = 0; t && i < t->count && i < SPT; i++) {
        const floppy_sector_t *s = &t->sector[i];
        uint8_t id[6];
        make_id(id, track, side, i + 1, 2);
        CHECK(memcmp(s->id, id, 6) == 0, "%s: track %d ID %d: %02X %02X %02X %02X %02X %02X", when, track, i,
              s->id[0], s->id[1], s->id[2], s->id[3], s->id[4], s->id[5]);
        CHECK(s->flags == 0, "%s: track %d ID %d flags %02X", when, track, i, s->flags);
        CHECK(s->bit == (TRACK_GAP + i * SECTOR_SPACING + ID_MARK) * 8, "%s: track %d ID %d at bit %d", when,
              track, i, s->bit);
        CHECK(data_is(0, i, track, i + 1, SECTOR, salt), "%s: track %d sector %d's data", when, track, i + 1);
    }
}

static void check_odd_track(const char *when)
{
    const floppy_track_t *t = floppy_track(0, 2, 0);
    CHECK(t && t->count == 6, "%s: odd track: %d IDs", when, t ? t->count : -1);
    if (!t || t->count != 6) {
        return;
    }
    CHECK(t->sector[0].flags == FLOPPY_ID_CRC && t->sector[0].id[4] == 0x12 && t->sector[0].id[5] == 0x34,
          "%s: the wrong ID CRC: flags %02X, %02X %02X", when, t->sector[0].flags, t->sector[0].id[4],
          t->sector[0].id[5]);
    CHECK(t->sector[1].flags == FLOPPY_NO_DATA, "%s: no data: flags %02X", when, t->sector[1].flags);
    CHECK(t->sector[2].flags == FLOPPY_DELETED && data_is(0, 2, 2, 3, SECTOR, 5),
          "%s: deleted: flags %02X", when, t->sector[2].flags);
    CHECK(t->sector[3].flags == FLOPPY_DATA_CRC, "%s: a short data field: flags %02X", when, t->sector[3].flags);
    CHECK(t->sector[4].flags == 0 && t->sector[4].id[2] == 0xFF && t->sector[4].id[3] == 3 &&
          data_is(0, 4, 2, 0xFF, 1024, 5), "%s: 1024 bytes: flags %02X size %d", when, t->sector[4].flags,
          t->sector[4].id[3]);
    uint8_t id[6];
    make_id(id, 0x50, 1, 6, 2);
    CHECK(memcmp(t->sector[5].id, id, 6) == 0 && t->sector[5].flags == 0, "%s: another track's ID", when);
    for (int i = 1; i < t->count; i++) {
        CHECK(t->sector[i].bit > t->sector[i - 1].bit, "%s: IDs out of order", when);
    }
}

int main(void)
{
    snprintf(s_dir, sizeof(s_dir), "%s", "build/stx_test.XXXXXX");
    if (mkdtemp(s_dir) == NULL) {
        printf("FAIL: no folder\n");
        return 1;
    }
    char stx[300], side[300];
    path(stx, "GAME.STX");
    make_stx(stx);
    st_floppy_unpacked_path(stx, side, sizeof(side));
    static raw_t r;

    CHECK(st_floppy_insert(0, stx), "insert");
    CHECK(!st_floppy_write_protected(0), "write-protected");
    const floppy_track_t *t = floppy_track(0, 1, 0);
    CHECK(t && t->count == SPT && data_is(0, 2, 1, 3, SECTOR, 0), "the image's track 1");

    /* A sector written, then its track formatted: the format's data */
    uint8_t buf[SECTOR];
    memset(buf, 0xAA, sizeof(buf));
    CHECK(floppy_write_data(0, 2, buf, false) == SECTOR, "write before the format");
    tos_track(&r, 1, 0, 1);
    CHECK(floppy_format_track(0, 1, 0, r.b, r.n) == SPT, "format track 1");
    check_tos_track(1, 0, 1, "formatted");

    /* Odd IDs */
    r.n = 0;
    raw_put(&r, 0x4E, 60);
    raw_id(&r, 2, 0, 1, 2, false);
    raw_data(&r, 0xFB, SECTOR, 2, 1, 5);
    raw_id(&r, 2, 0, 2, 2, true);                       /* (no data field) */
    raw_id(&r, 2, 0, 3, 2, true);
    raw_data(&r, 0xF8, SECTOR, 2, 3, 5);
    raw_id(&r, 2, 0, 4, 2, true);
    raw_data(&r, 0xFB, 300, 2, 4, 5);                   /* (its CRC too early) */
    raw_id(&r, 2, 0, 0xFF, 3, true);
    raw_data(&r, 0xFB, 1024, 2, 0xFF, 5);
    raw_id(&r, 0x50, 1, 6, 2, true);
    raw_data(&r, 0xFB, SECTOR, 0x50, 6, 5);
    raw_put(&r, 0x4E, TRACK_BYTES);
    CHECK(floppy_format_track(0, 2, 0, r.b, r.n) == 5, "format the odd track");
    check_odd_track("formatted");

    /* A sector written over a formatted one */
    floppy_track(0, 1, 0);
    memset(buf, 0x5A, sizeof(buf));
    CHECK(floppy_write_data(0, 4, buf, true) == SECTOR, "write after the format");
    t = floppy_track(0, 1, 0);
    CHECK(t->sector[4].flags == FLOPPY_DELETED && floppy_sector_data(0, 4, buf) == SECTOR && buf[0] == 0x5A &&
          buf[511] == 0x5A, "the sector written after the format: flags %02X", t->sector[4].flags);

    /* All of it again from the side file */
    st_floppy_eject(0);
    CHECK(st_floppy_insert(0, stx), "insert again");
    t = floppy_track(0, 1, 0);
    CHECK(t && t->count == SPT && t->sector[4].flags == FLOPPY_DELETED && floppy_sector_data(0, 4, buf) == SECTOR &&
          buf[0] == 0x5A, "after insert: the sector written after the format");
    CHECK(data_is(0, 2, 1, 3, SECTOR, 1), "after insert: the sector written before the format came back");
    check_odd_track("after insert");
    t = floppy_track(0, 0, 0);
    CHECK(t && t->count == SPT && data_is(0, 8, 0, 9, SECTOR, 0), "track 0 not as the image has it");

    /* Formatted again: the last format counts, the write before it gone */
    tos_track(&r, 1, 0, 2);
    CHECK(floppy_format_track(0, 1, 0, r.b, r.n) == SPT, "format track 1 again");
    check_tos_track(1, 0, 2, "formatted again");
    /* ... and a track the image doesn't have */
    CHECK(floppy_track(0, 5, 1)->count == 0, "track 5 side 1 not empty");
    tos_track(&r, 5, 1, 3);
    CHECK(floppy_format_track(0, 5, 1, r.b, r.n) == SPT, "format track 5 side 1");
    st_floppy_eject(0);
    CHECK(st_floppy_insert(0, stx), "insert a third time");
    check_tos_track(1, 0, 2, "the second format after insert");
    check_tos_track(5, 1, 3, "a new track after insert");
    CHECK(disks[0].stx->written_count == 2 * SPT + 5, "%d sectors written count",
          disks[0].stx->written_count);

    /* Formatted with an ID and no data where a sector was: none there now */
    r.n = 0;
    raw_put(&r, 0x4E, 60);
    raw_id(&r, 1, 0, 1, 2, true);
    raw_put(&r, 0x4E, TRACK_BYTES);
    CHECK(floppy_format_track(0, 1, 0, r.b, r.n) == 0, "an ID alone: data made");
    t = floppy_track(0, 1, 0);
    CHECK(t && t->count == 1 && t->sector[0].flags == FLOPPY_NO_DATA && floppy_sector_data(0, 0, buf) == 0,
          "an ID alone: %d IDs, flags %02X", t ? t->count : -1, t && t->count ? t->sector[0].flags : 0);
    CHECK(disks[0].stx->written_count == SPT + 5, "an ID alone: %d sectors written count",
          disks[0].stx->written_count);

    /* Enough sectors for the table to grow (32 at first) */
    for (int k = 20; k < 30; k++) {
        tos_track(&r, k, 0, k);
        CHECK(floppy_format_track(0, k, 0, r.b, r.n) == SPT, "format track %d", k);
    }
    CHECK(disks[0].stx->written_count == 11 * SPT + 5, "grown: %d sectors written count",
          disks[0].stx->written_count);
    check_tos_track(21, 0, 21, "grown");
    st_floppy_eject(0);

    /* Write-protected: refused, the side file as it was */
    struct stat before, after;
    CHECK(stat(side, &before) == 0, "no side file");
    chmod(stx, 0444);
    CHECK(st_floppy_insert(0, stx) && st_floppy_write_protected(0), "a read-only image not write-protected");
    tos_track(&r, 3, 0, 4);
    CHECK(floppy_format_track(0, 3, 0, r.b, r.n) == 0, "formatted while write-protected");
    CHECK(stat(side, &after) == 0 && after.st_size == before.st_size, "the side file changed");
    check_tos_track(5, 1, 3, "write-protected");
    check_tos_track(29, 0, 29, "grown, after insert");
    t = floppy_track(0, 1, 0);
    CHECK(t && t->count == 1 && t->sector[0].flags == FLOPPY_NO_DATA && floppy_sector_data(0, 0, buf) == 0,
          "an ID alone after insert");
    st_floppy_eject(0);
    chmod(stx, 0644);

    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_dir);
    if (system(cmd) != 0) {
        printf("(couldn't remove %s)\n", s_dir);
    }
    printf(failures ? "%d failures\n" : "all right\n", failures);
    return failures != 0;
}
