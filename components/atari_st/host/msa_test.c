/*
 * .MSA images written back (floppy.c): the packer against the unpacker on
 * tracks of every kind (runs of any length, $E5 alone and in runs, noise,
 * a track that doesn't get shorter), then the whole way through the
 * public calls in a folder of its own: an MSA inserted, sectors written,
 * packed again (st_floppy_flush(), and at eject) and read back here; its
 * copy reused at the next insert; a copy newer than its MSA (the power
 * went before the packing) packed at insert; a read-only MSA write-
 * protected, left as it was.
 *
 *   msa_test [tracks] [seed]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utime.h>
#include "../floppy.c"

void fdc_disk_changed(int drive)
{
}

static int failures;

#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static uint32_t s_seed = 1;

static uint32_t rnd(void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;
    return s_seed;
}

/* A track of runs and literals: each piece a byte repeated 1-40 times
 * (sometimes hundreds), $E5 a fifth of the time, or noise
 */
static void make_track(uint8_t *t, int n)
{
    int kind = rnd() % 8;
    for (int i = 0; i < n;) {
        uint8_t b = rnd() % 5 == 0 ? 0xE5 : rnd();
        int run = kind == 0 ? 1 : rnd() % 3 == 0 ? 1 + rnd() % 3 : 1 + rnd() % (rnd() % 8 == 0 ? 600 : 40);
        if (kind == 1) {
            b = 0xE5;                       /* all $E5: the worst for the marker */
        }
        for (; run-- > 0 && i < n; i++) {
            t[i] = b;
        }
    }
}

static void test_pack(int tracks)
{
    static const int spts[] = { 9, 10, 11, 18, 22 };
    uint8_t t[MAX_SPT * SECTOR], p[MAX_SPT * SECTOR], u[MAX_SPT * SECTOR];
    int raw = 0;
    for (int k = 0; k < tracks; k++) {
        int n = spts[rnd() % 5] * SECTOR;
        make_track(t, n);
        int len = msa_pack(t, n, p);
        CHECK(len >= 0 && len < n, "packed %d of %d", len, n);
        if (len == 0) {
            raw++;
            memcpy(p, t, n);
            len = n;
        }
        memset(u, 0x55, sizeof(u));
        msa_unpack(p, len, u, n);
        if (memcmp(t, u, n) != 0) {
            failures++;
            printf("FAIL track %d (%d bytes, %d packed): unpacks differently\n", k, n, len);
            if (failures > 10) {
                return;
            }
        }
    }
    printf("pack: %d tracks (%d stored as they are)\n", tracks, raw);
}

/* ---- the whole way ---- */

static char s_dir[256];

static void path(char *out, const char *name)
{
    snprintf(out, 300, "%s/%s", s_dir, name);
}

/* An MSA read back here: false if it doesn't parse */
static bool read_msa(const char *file, uint8_t *raw, long size)
{
    FILE *f = fopen(file, "rb");
    if (f == NULL) {
        return false;
    }
    uint8_t h[10];
    bool ok = fread(h, 1, 10, f) == 10 && be16(h) == 0x0E0F;
    int spt = be16(h + 2), sides = be16(h + 4) + 1, first = be16(h + 6), last = be16(h + 8);
    int n = spt * SECTOR;
    ok = ok && (long)(last + 1) * sides * n == size && first == 0;
    uint8_t p[MAX_SPT * SECTOR];
    for (int i = 0; ok && i < (last + 1) * sides; i++) {
        uint8_t l[2];
        int len = fread(l, 1, 2, f) == 2 ? be16(l) : -1;
        ok = len > 0 && len <= n && (int)fread(p, 1, len, f) == len;
        if (ok) {
            msa_unpack(p, len, raw + (long)i * n, n);
        }
    }
    ok = ok && fgetc(f) == EOF;
    fclose(f);
    return ok;
}

/* From track `first` on (the ones before it then read as zeros); `stored`:
 * every track as it is, unpacked
 */
static bool write_msa_from(const char *file, const uint8_t *raw, int spt, int sides, int tracks,
                           int first, bool stored)
{
    FILE *f = fopen(file, "wb");
    if (f == NULL) {
        return false;
    }
    uint8_t h[10] = { 0x0E, 0x0F, 0, spt, 0, sides - 1, 0, first, 0, tracks - 1 };
    fwrite(h, 1, 10, f);
    int n = spt * SECTOR;
    uint8_t p[MAX_SPT * SECTOR];
    for (int i = first * sides; i < tracks * sides; i++) {
        int len = stored ? 0 : msa_pack(raw + (long)i * n, n, p);
        const uint8_t *src = len ? p : raw + (long)i * n;
        len = len ? len : n;
        uint8_t l[2] = { len >> 8, len };
        fwrite(l, 1, 2, f);
        fwrite(src, 1, len, f);
    }
    return fclose(f) == 0;
}

static bool write_msa(const char *file, const uint8_t *raw, int spt, int sides, int tracks)
{
    return write_msa_from(file, raw, spt, sides, tracks, 0, false);
}

static long file_size(const char *file)
{
    struct stat st;
    return stat(file, &st) == 0 ? (long)st.st_size : -1;
}

/* The old MSA's tracks copied as they are (stored unpacked there: kept
 * so); one that starts above track 0 packed again whole, from track 0
 */
static void test_layouts(void)
{
    enum { SPT = 10, SIDES = 2, TRACKS = 82 };
    const long size = (long)SPT * SIDES * TRACKS * SECTOR;
    const int n = SPT * SECTOR;
    uint8_t *want = calloc(1, size), *got = calloc(1, size);
    char msa[300];
    path(msa, "LAYOUT.MSA");
    for (long i = 2L * SIDES * n; i < size; i += n) {
        make_track(want + i, n);
    }
    for (int first = 0; first <= 2; first += 2) {
        CHECK(write_msa_from(msa, want, SPT, SIDES, TRACKS, first, first == 0), "can't write %s", msa);
        struct utimbuf up = { time(NULL) + 50 + first, time(NULL) + 50 + first };
        utime(msa, &up);                    /* (newer than the last case's copy: unpacked again) */
        CHECK(st_floppy_insert(1, msa), "insert (first track %d)", first);
        uint8_t s[SECTOR];
        memset(s, 0x11 + first, SECTOR);
        CHECK(floppy_write_sector(1, 40, 1, 3, s), "write");
        memcpy(want + sector_offset(&disks[1], 40, 1, 3), s, SECTOR);
        st_floppy_eject(1);
        CHECK(read_msa(msa, got, size) && memcmp(got, want, size) == 0,
              "first track %d: not what was written", first);
        long stored = 10 + (long)(SPT * SIDES * TRACKS / SPT) * (2 + n);
        if (first == 0) {
            CHECK(file_size(msa) > stored - (2 + n), "the old MSA's stored tracks not kept: %ld bytes", file_size(msa));
        } else {
            CHECK(file_size(msa) < stored / 2, "packed again whole: %ld bytes", file_size(msa));
        }
    }
    free(want);
    free(got);
    printf("layouts: done\n");
}

/* The old MSA not to be copied from: replaced on the card while in the
 * drive (the copy's every track then), or cut short (its tracks from
 * there out of the copy)
 */
static void test_edges(void)
{
    enum { SPT = 9, SIDES = 2, TRACKS = 80 };
    const long size = (long)SPT * SIDES * TRACKS * SECTOR;
    uint8_t *want = calloc(1, size), *other = calloc(1, size), *got = calloc(1, size);
    char msa[300];
    path(msa, "EDGE.MSA");
    for (int cut = 0; cut <= 1; cut++) {
        for (long i = 0; i < size; i += SPT * SECTOR) {
            make_track(want + i, SPT * SECTOR);
            make_track(other + i, SPT * SECTOR);
        }
        write_msa(msa, want, SPT, SIDES, TRACKS);
        struct utimbuf up = { time(NULL) + 100 + cut * 10, time(NULL) + 100 + cut * 10 };
        utime(msa, &up);
        CHECK(st_floppy_insert(0, msa), "insert");
        uint8_t s[SECTOR];
        memset(s, 0x33, SECTOR);
        CHECK(floppy_write_sector(0, 10, 0, 4, s), "write");
        memcpy(want + sector_offset(&disks[0], 10, 0, 4), s, SECTOR);
        if (cut) {
            struct stat st;
            stat(msa, &st);
            CHECK(truncate(msa, st.st_size / 2) == 0, "truncate");
            struct utimbuf same = { st.st_mtime, st.st_mtime };
            utime(msa, &same);
        } else {
            write_msa(msa, other, SPT, SIDES, TRACKS);
            struct utimbuf later = { up.modtime + 5, up.modtime + 5 };
            utime(msa, &later);
        }
        CHECK(st_floppy_flush(0), "flush (%s)", cut ? "cut short" : "replaced");
        CHECK(read_msa(msa, got, size) && memcmp(got, want, size) == 0,
              "%s: not the copy's disk", cut ? "an MSA cut short" : "a replaced MSA");
        st_floppy_eject(0);
    }
    free(want);
    free(other);
    free(got);
    printf("edges: done\n");
}

static void test_files(void)
{
    enum { SPT = 9, SIDES = 2, TRACKS = 80 };
    const long size = (long)SPT * SIDES * TRACKS * SECTOR;
    uint8_t *want = calloc(1, size), *got = calloc(1, size);
    char msa[300], copy[300], tmp[300];
    path(msa, "GAME.MSA");
    st_floppy_unpacked_path(msa, copy, sizeof(copy));
    hidden_path(msa, "new", tmp, sizeof(tmp));

    /* a disk with a boot sector's geometry, runs and noise */
    for (long i = 0; i < size; i += SPT * SECTOR) {
        make_track(want + i, SPT * SECTOR);
    }
    want[0x18] = SPT;
    want[0x19] = 0;
    want[0x1A] = SIDES;
    want[0x1B] = 0;
    CHECK(write_msa(msa, want, SPT, SIDES, TRACKS), "can't write %s", msa);
    struct utimbuf old = { time(NULL) - 100, time(NULL) - 100 };
    utime(msa, &old);

    /* inserted: writable, unpacked; sectors written; packed again */
    CHECK(st_floppy_insert(0, msa), "insert");
    CHECK(!st_floppy_write_protected(0), "a writable MSA write-protected");
    uint8_t s[SECTOR];
    for (int k = 0; k < 40; k++) {
        int t = rnd() % TRACKS, side = rnd() % SIDES, sec = 1 + rnd() % SPT;
        for (int i = 0; i < SECTOR; i++) {
            s[i] = k % 3 == 0 ? 0xE5 : rnd() % 4 ? (uint8_t)k : rnd();
        }
        CHECK(floppy_write_sector(0, t, side, sec, s), "write %d/%d/%d", t, side, sec);
        memcpy(want + sector_offset(&disks[0], t, side, sec), s, SECTOR);
    }
    CHECK(disks[0].msa_dirty, "written, not marked");
    CHECK(st_floppy_flush(0), "flush");
    CHECK(!disks[0].msa_dirty, "still marked after the flush");
    CHECK(read_msa(msa, got, size) && memcmp(got, want, size) == 0, "the packed MSA isn't what was written");
    CHECK(access(tmp, F_OK) != 0, "%s left behind", tmp);
    struct stat ms, cs;
    CHECK(stat(msa, &ms) == 0 && stat(copy, &cs) == 0 && cs.st_mtime >= ms.st_mtime,
          "the copy older than the MSA after the flush");

    /* a flush with nothing written leaves the MSA alone */
    utime(msa, &old);
    CHECK(st_floppy_flush(0), "an empty flush");
    CHECK(stat(msa, &ms) == 0 && ms.st_mtime == old.modtime, "an empty flush rewrote the MSA");

    /* written, then ejected: packed at eject */
    memset(s, 0x42, SECTOR);
    CHECK(floppy_write_sector(0, 79, 1, 9, s), "write before eject");
    memcpy(want + sector_offset(&disks[0], 79, 1, 9), s, SECTOR);
    st_floppy_eject(0);
    CHECK(read_msa(msa, got, size) && memcmp(got, want, size) == 0, "not packed at eject");

    /* inserted again: the copy taken as it is, and right */
    CHECK(st_floppy_insert(0, msa), "insert again");
    CHECK(!disks[0].msa_dirty, "an up-to-date copy taken as newer");
    CHECK(read_sector(0, 79, 1, 9, s) && s[0] == 0x42, "the copy's sector");
    st_floppy_eject(0);

    /* the power went after a write: the copy newer than the MSA */
    FILE *c = fopen(copy, "r+b");
    memset(s, 0x77, SECTOR);
    fseek(c, 5 * SECTOR, SEEK_SET);
    fwrite(s, 1, SECTOR, c);
    fclose(c);
    memcpy(want + 5 * SECTOR, s, SECTOR);
    struct utimbuf newer = { time(NULL) + 10, time(NULL) + 10 };
    utime(copy, &newer);
    utime(msa, &old);
    CHECK(st_floppy_insert(0, msa), "insert with a newer copy");
    CHECK(!disks[0].msa_dirty && read_msa(msa, got, size) && memcmp(got, want, size) == 0,
          "a newer copy not packed at insert");
    st_floppy_eject(0);

    /* a read-only MSA: write-protected, untouched */
    chmod(msa, 0444);
    utime(msa, &old);
    CHECK(st_floppy_insert(0, msa), "insert read-only");
    CHECK(st_floppy_write_protected(0), "a read-only MSA writable");
    CHECK(!floppy_write_sector(0, 0, 0, 1, s), "written to a read-only MSA");
    st_floppy_eject(0);
    CHECK(stat(msa, &ms) == 0 && ms.st_mtime == old.modtime, "a read-only MSA rewritten");
    chmod(msa, 0644);

    /* a replaced MSA (another upload) is unpacked again */
    memset(want, 0, size);
    want[0x18] = SPT;
    want[0x1A] = SIDES;
    want[1000] = 1;
    write_msa(msa, want, SPT, SIDES, TRACKS);
    newer.modtime = newer.actime = time(NULL) + 20;
    utime(msa, &newer);
    CHECK(st_floppy_insert(0, msa), "insert a replaced MSA");
    CHECK(read_sector(0, 0, 0, 2, s) && s[1000 - SECTOR] == 1 && s[0] == 0, "a replaced MSA's old copy used");
    st_floppy_eject(0);

    free(want);
    free(got);
    printf("files: done\n");
}

int main(int argc, char **argv)
{
    int tracks = argc > 1 ? atoi(argv[1]) : 20000;
    s_seed = argc > 2 ? strtoul(argv[2], NULL, 0) : 1;
    test_pack(tracks);
    snprintf(s_dir, sizeof(s_dir), "%s", "build/msa_test.XXXXXX");
    if (mkdtemp(s_dir) == NULL) {
        printf("FAIL: no folder\n");
        return 1;
    }
    test_files();
    test_layouts();
    test_edges();
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_dir);
    if (system(cmd) != 0) {
        printf("(couldn't remove %s)\n", s_dir);
    }
    printf(failures ? "%d failures\n" : "all right\n", failures);
    return failures != 0;
}
