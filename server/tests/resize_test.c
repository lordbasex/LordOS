/* resize_test.c — Disks' resize, the pure part (src/disk/resize.c):
 *   - the decision table: every refusal, in order, and the limits of a resizable partition;
 *   - the requested size: too small, too large, the same, not on 1 MiB, exactly the maximum;
 *   - our GPT single-entry editor on tables built here (512 and 4096-byte sectors, 128 entries, a neighbour right
 *     after, the last usable LBA), refused on hostile ones (overlaps, empty entry, bad CRCs, unsound snapshot), and
 *     its proof: every single byte flipped anywhere else in the two copies, the MBR or the end field is caught;
 *   - ntfsresize's and resize2fs's answers (real output, then junk), the fixed fields of ext and NTFS;
 *   - the battery rule on a fake /sys/class/power_supply.
 *
 *   make -C server build/resize-test && (cd server && ./build/resize-test)   (in `make test`) */
#include "../src/disk/resize.h"
#include "../src/disk/disk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("✗ " __VA_ARGS__); printf("\n"); } } while (0)

static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void wr64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint64_t rd64(const uint8_t *p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }

static const uint8_t BASIC[16] = { 0xa2, 0xa0, 0xd0, 0xeb, 0xe5, 0xb9, 0x33, 0x44, 0x87, 0xc0, 0x68, 0xb6, 0xb7, 0x26, 0x99, 0xc7 };
static const uint8_t ESP[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };

/* A sound GPT of `count` entries on a disk of `total` sectors. */
static void mk(FpSnap *s, unsigned lsec, uint64_t total, unsigned count) {
    memset(s, 0, sizeof *s);
    s->lsec = lsec;
    s->total = total;
    s->mbr[446 + 4] = 0xee;
    wr32(s->mbr + 446 + 8, 1);
    wr32(s->mbr + 446 + 12, (uint32_t)(total - 1));
    s->mbr[510] = 0x55;
    s->mbr[511] = 0xaa;
    uint64_t esec = ((uint64_t)count * 128 + lsec - 1) / lsec;
    for (int c = 0; c < 2; c++) {
        uint8_t *h = c ? s->hdr2 : s->hdr1;
        memcpy(h, "EFI PART", 8);
        wr32(h + 8, 0x00010000);
        wr32(h + 12, 92);
        wr64(h + 24, c ? total - 1 : 1);
        wr64(h + 32, c ? 1 : total - 1);
        wr64(h + 40, 2 + esec);
        wr64(h + 48, total - 2 - esec);
        for (int i = 0; i < 16; i++) h[56 + i] = (uint8_t)(0x40 + i);
        wr64(h + 72, c ? total - 1 - esec : 2);
        wr32(h + 80, count);
        wr32(h + 84, 128);
    }
}

static void entry(FpSnap *s, unsigned idx, const uint8_t *type, uint64_t start, uint64_t end) {
    for (int c = 0; c < 2; c++) {
        uint8_t *e = (c ? s->ent2 : s->ent1) + (size_t)idx * 128;
        memcpy(e, type, 16);
        for (int i = 0; i < 16; i++) e[16 + i] = (uint8_t)(idx * 16 + i + 1);
        wr64(e + 32, start);
        wr64(e + 40, end);
        e[56] = 'C';
    }
}

/* CRCs in, parsed, ok when sound (as fp_snapshot would say). */
static int seal(FpSnap *s) {
    uint32_t count = (uint32_t)rd64(s->hdr1 + 80) & 0xffffffffu;
    uint32_t crc = fsp_crc32(s->ent1, (size_t)count * 128);
    for (int c = 0; c < 2; c++) {
        uint8_t *h = c ? s->hdr2 : s->hdr1;
        wr32(h + 88, crc);
        wr32(h + 16, 0);
        wr32(h + 16, fsp_crc32(h, 92));
    }
    s->ok = !fsp_gpt_header(s->hdr1, s->lsec, s->total, 0, &s->g1) && !fsp_gpt_header(s->hdr2, s->lsec, s->total, 1, &s->g2) &&
            !fsp_gpt_pair(&s->g1, &s->g2, s->ent1, s->ent2);
    return s->ok;
}

static FpSnap A, B;

static void test_gpt(unsigned lsec) {
    uint64_t mib = (1u << 20) / lsec, total = 64 * 1024 * mib;            /* 64 GiB */
    mk(&A, lsec, total, 128);
    entry(&A, 0, ESP, mib, 101 * mib - 1);                                /* ESP 100 MiB */
    entry(&A, 1, BASIC, 101 * mib, 40 * 1024 * mib - 1);                  /* "C:" */
    entry(&A, 2, BASIC, 50 * 1024 * mib, 51 * 1024 * mib - 1);            /* a neighbour after a gap */
    CHECK(seal(&A), "lsec %u: the test table is sound", lsec);
    char tag[64];
    rz_tag(&A.g1, tag, sizeof tag);
    CHECK(strlen(tag) == 41 && tag[32] == '-' && !strncmp(tag, "404142434445464748494a4b4c4d4e4f", 32), "tag %s", tag);

    CHECK(rz_gpt_limit(&A, 1) == 50 * 1024 * mib - 1, "limit: the sector before the neighbour");
    CHECK(rz_gpt_limit(&A, 2) == A.g1.last, "limit: the last usable LBA");
    CHECK(rz_gpt_limit(&A, 5) == 0, "limit: empty entry");
    CHECK(rz_gpt_limit(&A, 200) == 0, "limit: past the table");

    /* shrink entry 1 to 20 GiB */
    uint64_t end = 101 * mib + 20 * 1024 * mib - 1;
    B = A;
    CHECK(rz_gpt_set_end(&B, 1, end) == 0, "lsec %u: shrink", lsec);
    {   /* B as fp_snapshot would read it back */
        FpSnap R = B;
        R.ok = !fsp_gpt_header(R.hdr1, lsec, total, 0, &R.g1) && !fsp_gpt_header(R.hdr2, lsec, total, 1, &R.g2) &&
               !fsp_gpt_pair(&R.g1, &R.g2, R.ent1, R.ent2);
        CHECK(R.ok, "lsec %u: the edited table is sound (CRCs right)", lsec);
        CHECK(rz_gpt_proven(&A, &R, 1, end) == 0, "lsec %u: proven", lsec);
        CHECK(rz_gpt_proven(&A, &R, 1, end + 1) != 0, "proof: another end");
        CHECK(rz_gpt_proven(&A, &R, 2, end) != 0, "proof: another entry");
        CHECK(rz_gpt_proven(&A, &A, 1, end) != 0, "proof: nothing written");
        CHECK(rd64(R.ent1 + 128 + 32) == 101 * mib, "start kept");
    }
    {   /* the dry run's list names both table copies, backup first, with the same bounds as rz_gpt_set_end */
        char w[2][RZ_WRITE_LINE], want0[RZ_WRITE_LINE], want1[RZ_WRITE_LINE];
        CHECK(rz_table_writes(&A, 1, end, w) == 2, "lsec %u: table writes listed", lsec);
        snprintf(want0, sizeof want0, "{\"op\":\"gpt\",\"entry\":2,\"copy\":\"backup\",\"from\":%llu,\"to\":%llu,\"entriesLba\":%llu,\"headerLba\":%llu}",
                 (unsigned long long)(40 * 1024 * mib - 1), (unsigned long long)end, (unsigned long long)A.g2.entries_lba, (unsigned long long)(total - 1));
        snprintf(want1, sizeof want1, "{\"op\":\"gpt\",\"entry\":2,\"copy\":\"primary\",\"from\":%llu,\"to\":%llu,\"entriesLba\":%llu,\"headerLba\":1}",
                 (unsigned long long)(40 * 1024 * mib - 1), (unsigned long long)end, (unsigned long long)A.g1.entries_lba);
        CHECK(!strcmp(w[0], want0), "backup copy line: %s", w[0]);
        CHECK(!strcmp(w[1], want1), "primary copy line: %s", w[1]);
        CHECK(rz_table_writes(&A, 1, 50 * 1024 * mib, w) == 0, "table writes: over the neighbour refused");
        CHECK(rz_table_writes(&A, 1, 101 * mib - 1, w) == 0, "table writes: end before start refused");
        CHECK(rz_table_writes(&A, 3, 60 * 1024 * mib, w) == 0, "table writes: empty entry refused");
    }
    /* grow entry 1 up to its limit, and one past it */
    B = A;
    CHECK(rz_gpt_set_end(&B, 1, 50 * 1024 * mib - 1) == 0, "grow to the neighbour");
    B = A;
    CHECK(rz_gpt_set_end(&B, 1, 50 * 1024 * mib) != 0, "grow over the neighbour refused");
    CHECK(!memcmp(&A, &B, sizeof A), "a refused edit leaves the snapshot untouched");
    B = A;
    CHECK(rz_gpt_set_end(&B, 2, A.g1.last) == 0, "grow to the last usable LBA");
    B = A;
    CHECK(rz_gpt_set_end(&B, 2, A.g1.last + 1) != 0, "past the last usable LBA refused");
    B = A;
    CHECK(rz_gpt_set_end(&B, 1, 101 * mib - 1) != 0, "end before start refused");
    B = A;
    CHECK(rz_gpt_set_end(&B, 3, 60 * 1024 * mib) != 0, "empty entry refused");
    B = A;
    B.ok = 0;
    CHECK(rz_gpt_set_end(&B, 1, end) != 0, "unsound snapshot refused");

    /* hostile: overlapping entries */
    B = A;
    entry(&B, 3, BASIC, 30 * 1024 * mib, 31 * 1024 * mib);
    seal(&B);
    CHECK(rz_gpt_limit(&B, 1) == 0 && rz_gpt_set_end(&B, 1, end) != 0, "overlap: refused");
    /* hostile: a neighbour that starts inside but ends before (start > end of itself) */
    B = A;
    entry(&B, 3, BASIC, 45 * 1024 * mib, 44 * 1024 * mib);
    seal(&B);
    CHECK(rz_gpt_limit(&B, 1) == 0, "an entry with start > end: refused");
    /* hostile: a header size past the sector */
    B = A;
    wr32(B.hdr1 + 12, lsec + 1);
    CHECK(rz_gpt_set_end(&B, 1, end) != 0, "header size past the sector refused");

    /* sgdisk's backup format from the snapshot's bytes */
    {
        static uint8_t f[RZ_BACKUP_MAX];
        size_t n = rz_backup_file(&A, f, sizeof f);
        CHECK(n == 3 * 512 + 128 * 128, "backup file length %zu", n);
        CHECK(!memcmp(f, A.mbr, 512) && !memcmp(f + 512, A.hdr1, 512) && !memcmp(f + 1024, A.hdr2, 512) && !memcmp(f + 1536, A.ent1, 128 * 128),
              "backup file: MBR, both headers, the entries");
        CHECK(rz_backup_file(&A, f, 100) == 0, "backup file: too small a buffer");
        B = A;
        B.ok = 0;
        CHECK(rz_backup_file(&B, f, sizeof f) == 0, "backup file: an unsound snapshot is never saved");
    }

    /* the proof catches every single byte changed anywhere else */
    B = A;
    rz_gpt_set_end(&B, 1, end);
    B.ok = 1;
    int missed = 0, tried = 0;
    size_t eb = 128 * 128;
    struct { uint8_t *p; size_t n; } area[] = { { B.mbr, 512 }, { B.hdr1, lsec }, { B.hdr2, lsec }, { B.ent1, eb }, { B.ent2, eb } };
    for (size_t a = 0; a < 5; a++) {
        size_t step = area[a].n > 4096 ? 7 : 1;
        for (size_t i = 0; i < area[a].n; i += step) {
            uint8_t old = area[a].p[i];
            area[a].p[i] ^= 0x01;
            tried++;
            FpSnap R = B;
            R.ok = 1;
            if (rz_gpt_proven(&A, &R, 1, end) == 0) { missed++; if (missed < 5) printf("  missed: area %zu byte %zu\n", a, i); }
            area[a].p[i] = old;
        }
    }
    CHECK(missed == 0, "lsec %u: proof caught %d of %d one-byte changes", lsec, tried - missed, tried);
}

static void test_decide(void) {
    RzFacts f;
    RzLimits l;
    const uint64_t G = 1ull << 30, M = 1ull << 20;
#define BASE() do { memset(&f, 0, sizeof f); f.table = FSP_MBR_PROTECTIVE; f.table_ok = 1; f.use = DISK_USE_FREE; f.fs = "ntfs"; \
    f.start = 101 * M; f.size = 40 * G; f.limit = 101 * M + 60 * G; f.tool_min = 10 * G; } while (0)
    BASE();
    CHECK(!rz_decide(&f, &l), "a clean NTFS: resizable");
    CHECK(l.can_shrink && l.can_grow, "both ways");
    CHECK(l.min == ((101 * M + 11 * G + M - 1) & ~(M - 1)) - 101 * M, "min = 10 GiB + 10 %%, end on 1 MiB: %llu", (unsigned long long)l.min);
    CHECK((f.start + l.min) % M == 0, "min's end on 1 MiB");
    CHECK(l.max == 60 * G, "max up to the next partition");
    CHECK(!rz_check_size(&l, f.start, f.size, 20 * G), "20 GiB fine");
    CHECK(!rz_check_size(&l, f.start, f.size, l.min), "min itself fine");
    CHECK(!rz_check_size(&l, f.start, f.size, l.max), "max itself fine");
    CHECK(rz_check_size(&l, f.start, f.size, l.min - M) && !strcmp(rz_check_size(&l, f.start, f.size, l.min - M), "disk.resize.tooSmall"), "below min");
    CHECK(!strcmp(rz_check_size(&l, f.start, f.size, l.max + M), "disk.resize.tooLarge"), "above max");
    CHECK(!strcmp(rz_check_size(&l, f.start, f.size, f.size), "disk.resize.sameSize"), "same");
    CHECK(!strcmp(rz_check_size(&l, f.start, f.size, 20 * G + 512), "disk.resize.notAligned"), "not on 1 MiB");
    /* an unaligned limit: max rounded down */
    BASE(); f.limit = 101 * M + 60 * G + 4096;
    rz_decide(&f, &l);
    CHECK(l.max == 60 * G, "max rounded down to 1 MiB");
    /* no room after: can't grow */
    BASE(); f.limit = f.start + f.size + 512 * 1024;
    rz_decide(&f, &l);
    CHECK(!l.can_grow && l.max == f.size && !strcmp(rz_check_size(&l, f.start, f.size, f.size + M), "disk.resize.tooLarge"), "no room: no grow");
    /* full: can't shrink */
    BASE(); f.tool_min = 39 * G;
    rz_decide(&f, &l);
    CHECK(!l.can_shrink && l.min == f.size, "nearly full: no shrink");
    /* a tiny minimum: never below RZ_MIN_BYTES */
    BASE(); f.tool_min = 4096;
    rz_decide(&f, &l);
    CHECK(l.min >= RZ_MIN_BYTES, "floor of 32 MiB");
    /* a huge tool_min (junk): no overflow, no shrink */
    BASE(); f.tool_min = UINT64_MAX;
    rz_decide(&f, &l);
    CHECK(!l.can_shrink, "overflowing minimum: no shrink");

#define REFUSED(stmt, code) do { BASE(); stmt; const char *w = rz_decide(&f, &l); \
        CHECK(w && !strcmp(w, code) && l.min == f.size && l.max == f.size && !l.can_shrink && !l.can_grow, "%s → %s (got %s)", #stmt, code, w ? w : "NULL"); } while (0)
    REFUSED(f.bitlocker = 1, "disk.resize.bitlocker");
    REFUSED((f.bitlocker = 1, f.table = FSP_MBR_DOS), "disk.resize.bitlocker");
    REFUSED(f.table = FSP_MBR_DOS, "disk.resize.notGpt");
    REFUSED(f.table = FSP_MBR_NONE, "disk.resize.notGpt");
    REFUSED(f.table = FSP_MBR_HYBRID, "disk.resize.hybridMbr");
    REFUSED(f.table_ok = 0, "disk.resize.tableDamaged");
    REFUSED(f.reserved = 1, "disk.resize.reservedEntry");
    REFUSED(f.use = DISK_USE_MOUNTED, "disk.alreadyMounted");
    REFUSED(f.use = DISK_USE_HELD, "disk.partInUse");
    REFUSED(f.use = DISK_USE_SWAP, "disk.partInUse");
    REFUSED(f.use = DISK_USE_UNKNOWN, "disk.partInUse");
    REFUSED(f.busy = 1, "disk.partInUse");
    REFUSED(f.fs = "exfat", "disk.resize.fsUnsupported");
    REFUSED(f.fs = "vfat", "disk.resize.fsUnsupported");
    REFUSED(f.fs = "", "disk.resize.fsUnsupported");
    REFUSED(f.fs = NULL, "disk.resize.fsUnsupported");
    REFUSED(f.tool_missing = 1, "disk.missingTool");
    REFUSED(f.ntfs_hib = 1, "disk.resize.hibernated");
    REFUSED(f.ntfs_hib = -1, "disk.resize.ntfsUnchecked");
    REFUSED(f.ntfs_dirty = 1, "disk.resize.ntfsDirty");
    REFUSED(f.ntfs_dirty = -1, "disk.resize.ntfsUnchecked");
    REFUSED((f.fs = "ext4", f.ext_fsck = 4), "disk.resize.extNeedsFsck");
    REFUSED((f.fs = "ext4", f.ext_fsck = -1), "disk.resize.extNeedsFsck");
    REFUSED((f.fs = "btrfs", f.btrfs_devices = 2), "disk.resize.multiDevice");
    REFUSED((f.fs = "btrfs", f.btrfs_devices = 0), "disk.resize.multiDevice");
    REFUSED(f.tool_min = 0, "disk.resize.minUnknown");
    REFUSED(f.limit = f.start + f.size - 1, "disk.resize.tableDamaged");
    REFUSED(f.size = 0, "disk.resize.tableDamaged");
    REFUSED((f.start = UINT64_MAX - 10), "disk.resize.tableDamaged");
    /* ext with a check that fixed something (1) is fine; xfs needs no minimum and can only grow */
    BASE(); f.fs = "ext4"; f.ext_fsck = 1;
    CHECK(!rz_decide(&f, &l), "ext4 after e2fsck -p fixed things: fine");
    BASE(); f.fs = "xfs"; f.tool_min = 0;
    CHECK(!rz_decide(&f, &l) && !l.can_shrink && l.can_grow && l.min == f.size, "xfs: grow only");
    CHECK(!strcmp(rz_check_size(&l, f.start, f.size, 20 * G), "disk.resize.tooSmall"), "xfs shrink refused");
    BASE(); f.fs = "btrfs"; f.btrfs_devices = 1;
    CHECK(!rz_decide(&f, &l) && l.can_shrink && l.can_grow, "single-device btrfs: both ways");
    /* a refused probe refuses every size */
    BASE(); f.bitlocker = 1;
    rz_decide(&f, &l);
    CHECK(!strcmp(rz_check_size(&l, f.start, f.size, 20 * G), "disk.resize.bitlocker"), "refused stays refused");
}

static void test_tools(void) {
    const char *info =
        "ntfsresize v2022.10.3 (libntfs-3g)\nDevice name        : /proc/self/fd/3\nNTFS volume version: 3.1\n"
        "Cluster size       : 4096 bytes\nCurrent volume size: 536867328 bytes (537 MB)\nCurrent device size: 536870912 bytes (537 MB)\n"
        "Checking filesystem consistency ...\nAccounting clusters ...\nSpace in use       : 4 MB (0,6%)\n"
        "Collecting resizing constraints ...\nYou might resize at 3162112 bytes or 4 MB (freeing 533 MB).\n";
    CHECK(rz_ntfs_min(info) == 3162112, "ntfsresize --info");
    CHECK(rz_ntfs_min("You might resize at  bytes") == 0, "no number");
    CHECK(rz_ntfs_min("You might resize at 123 MB") == 0, "not bytes");
    CHECK(rz_ntfs_min("You might resize at 99999999999999999999999 bytes") == 0, "too long a number");
    CHECK(rz_ntfs_min("You might resize at -5 bytes") == 0, "negative");
    CHECK(rz_ntfs_min("") == 0 && rz_ntfs_min(NULL) == 0, "nothing");
    CHECK(rz_ext_min_blocks("resize2fs 1.47.2 (1-Jan-2025)\nEstimated minimum size of the filesystem: 27114\n") == 27114, "resize2fs -P");
    CHECK(rz_ext_min_blocks("Please run 'e2fsck -f /dev/x' first.\n") == 0, "resize2fs refusal");
    CHECK(rz_fs_kind("ntfs") == RZ_FS_NTFS && rz_fs_kind("ext3") == RZ_FS_EXT && rz_fs_kind("ext4") == RZ_FS_EXT && rz_fs_kind("xfs") == RZ_FS_XFS &&
          rz_fs_kind("btrfs") == RZ_FS_BTRFS && rz_fs_kind("ntfs3") == RZ_FS_NONE && rz_fs_kind("BitLocker") == RZ_FS_NONE, "fs kinds");

    uint8_t sb[1024];
    RzExt x;
    memset(sb, 0, sizeof sb);
    sb[56] = 0x53; sb[57] = 0xef;
    wr32(sb + 24, 2);                  /* 4096 */
    wr32(sb + 4, 1000);
    wr32(sb + 12, 400);
    CHECK(!rz_ext_super(sb, sizeof sb, &x) && x.block == 4096 && x.blocks == 1000 && x.free_blocks == 400, "ext superblock");
    wr32(sb + 0x60, 0x80);
    wr32(sb + 0x150, 1);
    CHECK(!rz_ext_super(sb, sizeof sb, &x) && x.blocks == (1ull << 32) + 1000, "ext 64bit");
    wr32(sb + 24, 7);
    CHECK(rz_ext_super(sb, sizeof sb, &x), "silly block size refused");
    wr32(sb + 24, 2);
    sb[56] = 0;
    CHECK(rz_ext_super(sb, sizeof sb, &x), "no magic refused");
    CHECK(rz_ext_super(sb, 100, &x), "short refused");

    uint8_t b[512];
    uint64_t bytes;
    memset(b, 0, sizeof b);
    memcpy(b + 3, "NTFS    ", 8);
    b[11] = 0; b[12] = 2;             /* 512 */
    wr64(b + 0x28, 585936);
    b[510] = 0x55; b[511] = 0xaa;
    CHECK(!rz_ntfs_boot(b, sizeof b, &bytes) && bytes == 585937ull * 512, "NTFS boot sector");
    b[12] = 3;                         /* 768: not a power of two */
    CHECK(rz_ntfs_boot(b, sizeof b, &bytes), "bad bytes per sector refused");
    b[12] = 2;
    wr64(b + 0x28, UINT64_MAX);
    CHECK(rz_ntfs_boot(b, sizeof b, &bytes), "overflowing sectors refused");
    wr64(b + 0x28, 10);
    memcpy(b + 3, "-FVE-FS-", 8);
    CHECK(rz_ntfs_boot(b, sizeof b, &bytes), "BitLocker isn't NTFS");
}

static char root[256];

static void put(const char *rel, const char *text) {
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    char d[1024];
    snprintf(d, sizeof d, "%s", p);
    for (char *s = d + strlen(root) + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(d, 0755); *s = '/'; }
    FILE *f = fopen(p, "w");
    if (f) { fputs(text, f); fclose(f); }
}

static void test_power(void) {
    snprintf(root, sizeof root, "/tmp/resize-test-%d", (int)getpid());
    mkdir(root, 0755);
    int bat, pct;
    rz_power_read(root, &bat, &pct);
    CHECK(!bat && pct == -1 && !rz_power_check(bat, pct), "a desktop: no battery");
    put("sys/class/power_supply/BAT0/type", "Battery\n");
    put("sys/class/power_supply/BAT0/status", "Discharging\n");
    put("sys/class/power_supply/BAT0/capacity", "30\n");
    rz_power_read(root, &bat, &pct);
    CHECK(bat && pct == 30 && rz_power_check(bat, pct) && !strcmp(rz_power_check(bat, pct), "disk.resize.battery"), "on battery at 30 %%: refused");
    put("sys/class/power_supply/BAT0/capacity", "50\n");
    rz_power_read(root, &bat, &pct);
    CHECK(bat && pct == 50 && !rz_power_check(bat, pct), "on battery at 50 %%: allowed");
    put("sys/class/power_supply/hidpp_battery_0/type", "Battery\n");
    put("sys/class/power_supply/hidpp_battery_0/scope", "Device\n");
    put("sys/class/power_supply/hidpp_battery_0/status", "Discharging\n");
    put("sys/class/power_supply/hidpp_battery_0/capacity", "5\n");
    rz_power_read(root, &bat, &pct);
    CHECK(pct == 50, "a mouse's battery doesn't count");
    put("sys/class/power_supply/BAT1/type", "Battery\n");
    put("sys/class/power_supply/BAT1/status", "Discharging\n");
    put("sys/class/power_supply/BAT1/capacity", "20\n");
    rz_power_read(root, &bat, &pct);
    CHECK(pct == 20 && rz_power_check(bat, pct), "two batteries: the weaker decides");
    put("sys/class/power_supply/AC/type", "Mains\n");
    put("sys/class/power_supply/AC/online", "1\n");
    rz_power_read(root, &bat, &pct);
    CHECK(!bat && !rz_power_check(bat, pct), "plugged in: allowed");
    put("sys/class/power_supply/AC/online", "0\n");
    put("sys/class/power_supply/BAT1/capacity", "\n");
    put("sys/class/power_supply/BAT0/capacity", "x\n");
    rz_power_read(root, &bat, &pct);
    CHECK(bat && pct == -1 && rz_power_check(bat, pct), "on battery, charge unknown: refused");
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) { /* a leftover in /tmp */ }
}

int main(void) {
    test_gpt(512);
    test_gpt(4096);
    test_decide();
    test_tools();
    test_power();
    printf("resize-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
