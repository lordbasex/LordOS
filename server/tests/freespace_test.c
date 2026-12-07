/* freespace_test.c — the decisions of "install in free space" (src/install/freespace.c), with hostile
 * sgdisk output and hostile GPTs. Any doubt has to end in a refusal: nothing here may say yes by accident. */
#include "install/freespace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

#define HEAD(sectors, last) \
    "Disk /dev/sda: " #sectors " sectors, 100.0 GiB\n" \
    "Sector size (logical/physical): 512/512 bytes\n" \
    "Disk identifier (GUID): F677CE3E-1E7B-457E-8DF2-30BEFF21D1B7\n" \
    "Partition table holds up to 128 entries\n" \
    "Main partition table begins at sector 2 and ends at sector 33\n" \
    "First usable sector is 34, last usable sector is " #last "\n" \
    "Partitions will be aligned on 2048-sector boundaries\n" \
    "Total free space is 69565 sectors (34.0 MiB)\n\n" \
    "Number  Start (sector)    End (sector)  Size       Code  Name\n"

static const char good[] = HEAD(209715200, 209715166)
    "   1            2048         1050623   512.0 MiB   EF00  EFI\n"
    "   3         1050624        41943039   19.5 GiB    8300  Warning: named data\n";

/* what real sgdisk 1.0.10 printed */
static const char real_mbr[] = "\n***************************************************************\n"
    "Found invalid GPT and valid MBR; converting MBR to GPT format\nin memory. \n"
    "***************************************************************\n\n" HEAD(131072, 131038)
    "   1            2048           22527   10.0 MiB    8300  Linux filesystem\n";
static const char real_crc[] = "Caution! After loading partitions, the CRC doesn't check out!\n" HEAD(131072, 131038)
    "   1            2048           43007   20.0 MiB    EF00  EFI\n";
static const char real_after[] = HEAD(131072, 131038)
    "   1            2048           43007   20.0 MiB    EF00  EFI\n"
    "Warning! Main partition table CRC mismatch! Loaded backup partition table\ninstead of main partition table!\n";
static const char real_new[] = "Creating new GPT entries in memory.\n" HEAD(131072, 131038);

static void parse_ok(void) {
    FspTable t;
    T(fsp_parse_print(good, &t) == 0);
    T(t.total == 209715200 && t.lsec == 512 && t.first == 34 && t.last == 209715166 && t.max_entries == 128);
    T(t.n == 2 && t.p[0].num == 1 && t.p[0].esp && t.p[1].num == 3 && !t.p[1].esp);
    T(t.p[1].start == 1050624 && t.p[1].end == 41943039);
    unsigned esp;
    T(fsp_esp_count(&t, &esp) == 1 && esp == 1);
    T(fsp_free_number(&t) == 2);                /* a gap in the numbers is used, nothing is renumbered */
    /* older sgdisk's sector line, and 4K disks */
    T(fsp_parse_print("Disk x: 100 sectors, 1 GiB\nSector size (logical): 512 bytes\nPartition table holds up to 128 entries\n"
                      "First usable sector is 34, last usable sector is 66\nNumber  Start (sector)    End (sector)  Size       Code  Name\n", &t) == 0);
    T(fsp_parse_print("Disk x: 100 sectors, 1 GiB\nSector size (logical/physical): 4096/4096 bytes\nPartition table holds up to 128 entries\n"
                      "First usable sector is 6, last usable sector is 90\nNumber  Start (sector)    End (sector)  Size       Code  Name\n", &t) == 0 && t.lsec == 4096);
}

static void parse_hostile(void) {
    static FspTable t;
    static const char *const bad[] = {
        "", "\n", "garbage", real_mbr, real_crc, real_after, real_new,
        /* cut before the header or in the middle of a row */
        "Disk /dev/sda: 100 sectors, 1 GiB\n",
        HEAD(131072, 131038) "   1            2048",
        HEAD(131072, 131038) "   1            2048           43007",
        HEAD(131072, 131038) "   1            2048           43007   20.0 MiB",
        HEAD(131072, 131038) "   1            2048           43007   20.0 MiB    EF0\n",
        HEAD(131072, 131038) "   1            2048           43007   20.0 MiB    EF00x y\n",
        /* numbers that aren't */
        HEAD(131072, 131038) "  -1            2048           43007   20.0 MiB    EF00  EFI\n",
        HEAD(131072, 131038) "   0            2048           43007   20.0 MiB    EF00  EFI\n",
        HEAD(131072, 131038) " 129            2048           43007   20.0 MiB    EF00  EFI\n",
        HEAD(131072, 131038) "   1            0x10           43007   20.0 MiB    EF00  EFI\n",
        HEAD(131072, 131038) "   1            2048  99999999999999999999999   20.0 MiB    EF00  EFI\n",
        HEAD(131072, 131038) "   1    18446744073709551616   18446744073709551617   20.0 MiB    EF00  EFI\n",
        HEAD(131072, 131038) "   1           43007            2048   20.0 MiB    EF00  EFI\n",
        /* the same number twice; an empty line inside the table; text after it */
        HEAD(131072, 131038) "   1            2048           4095   1.0 MiB    EF00  a\n   1            4096           8191   2.0 MiB    8300  b\n",
        HEAD(131072, 131038) "   1            2048           4095   1.0 MiB    EF00  a\n\n",
        HEAD(131072, 131038) "   1            2048           4095   1.0 MiB    EF00  a\nHere is a free region\n",
        /* a header lying about the disk */
        "Disk x: 0 sectors, 1 GiB\nSector size (logical): 512 bytes\nPartition table holds up to 128 entries\nFirst usable sector is 34, last usable sector is 66\nNumber  Start (sector)    End (sector)  Size       Code  Name\n",
        "Disk x: 100 sectors, 1 GiB\nSector size (logical): 513 bytes\nPartition table holds up to 128 entries\nFirst usable sector is 34, last usable sector is 66\nNumber  Start (sector)    End (sector)  Size       Code  Name\n",
        "Disk x: 100 sectors, 1 GiB\nSector size (logical): 512 bytes\nPartition table holds up to 129 entries\nFirst usable sector is 34, last usable sector is 66\nNumber  Start (sector)    End (sector)  Size       Code  Name\n",
        "Disk x: 100 sectors, 1 GiB\nSector size (logical): 512 bytes\nPartition table holds up to 128 entries\nFirst usable sector is 66, last usable sector is 34\nNumber  Start (sector)    End (sector)  Size       Code  Name\n",
        "Disk x: 100 sectors, 1 GiB\nSector size (logical): 512 bytes\nPartition table holds up to 128 entries\nFirst usable sector is 34, last usable sector is 100\nNumber  Start (sector)    End (sector)  Size       Code  Name\n",
        "Disk x: 100 sectors, 1 GiB\nDisk y: 100 sectors, 1 GiB\nSector size (logical): 512 bytes\nPartition table holds up to 128 entries\nFirst usable sector is 34, last usable sector is 66\nNumber  Start (sector)    End (sector)  Size       Code  Name\n",
        NULL };
    for (int i = 0; bad[i]; i++) { checks++; if (!fsp_parse_print(bad[i], &t)) { fails++; printf("FAILED: hostile text %d accepted\n", i); } }

    /* a line longer than anything sgdisk prints */
    size_t n = 8192;
    char *big = malloc(n + sizeof good);
    strcpy(big, good);
    memset(big + strlen(good), 'A', n);
    big[strlen(good) + n - 1] = 0;
    T(fsp_parse_print(big, &t) != 0);
    free(big);

    /* more rows than a table can hold */
    char *many = malloc(1 << 16), *o = many;
    o += sprintf(o, "%s", HEAD(209715200, 209715166));
    for (int i = 1; i <= 129; i++) o += sprintf(o, "%4d %12d %12d   1.0 MiB   8300  x\n", i > 128 ? 128 : i, i * 4096, i * 4096 + 2047);
    T(fsp_parse_print(many, &t) != 0);
    free(many);
}

static void verify(void) {
    T(fsp_verify_clean("\nNo problems found. 69565 free sectors (34.0 MiB) available in 2\nsegments, the largest of which is 67551 (33.0 MiB) in size.\n") == 0);
    T(fsp_verify_clean("") != 0);
    T(fsp_verify_clean("Identified 1 problems!\n") != 0);
    T(fsp_verify_clean("Caution! After loading partitions, the CRC doesn't check out!\nNo problems found.\n") != 0);
    T(fsp_verify_clean("\n****\nFound invalid GPT and valid MBR; converting MBR to GPT format\nin memory. \n****\n\n\nNo problems found. 1 free\n") != 0);
    T(fsp_verify_clean("No problems found. Warning! but\n") != 0);
    /* a partition off its alignment is a note about performance, not about the table (a full disk gave "damaged") */
#define END_NOTE "\nCaution: Partition 2 doesn't end on a 2048-sector boundary. This may\nresult in problems with some disk encryption tools.\n"
#define CLEAN "\nNo problems found. 2014 free sectors (1007.0 KiB) available in 1\nsegments, the largest of which is 2014 (1007.0 KiB) in size.\n"
    T(fsp_verify_clean(END_NOTE CLEAN) == 0);
    T(fsp_verify_clean(END_NOTE END_NOTE CLEAN) == 0);
    T(fsp_verify_clean("\nCaution: Partition 3 doesn't begin on a 2048-sector boundary. This may\nresult in degraded performance on some modern (2009 and later) hard disks.\n" CLEAN) != 0);
    T(fsp_verify_clean(END_NOTE) != 0);                                 /* a note alone proves nothing */
    T(fsp_verify_clean(END_NOTE "Identified 1 problems!\n") != 0);
    T(fsp_verify_clean(CLEAN END_NOTE) != 0);                           /* after the verdict: not the known shape */
    T(fsp_verify_clean("\nCaution: Partition 2 doesn't end on a 2048-sector boundary. This may\nresult in something else.\n" CLEAN) != 0);
    T(fsp_verify_clean("\nCaution: Partition 2 overlaps partition 3 boundary. This may\nresult in problems with some disk encryption tools.\n" CLEAN) != 0);
    T(fsp_verify_clean("\nCaution: Partition x doesn't end on a 2048-sector boundary. This may\nresult in problems with some disk encryption tools.\n" CLEAN) != 0);
}

static FspTable table(uint64_t last, unsigned lsec) {
    FspTable t;
    memset(&t, 0, sizeof t);
    t.lsec = lsec;
    t.max_entries = 128;
    t.first = lsec == 512 ? 34 : 6;
    t.last = last;
    t.total = last + 34;
    return t;
}
static void add(FspTable *t, unsigned num, uint64_t s, uint64_t e, int esp) {
    FspPart p = { num, s, e, esp, 0 };
    t->p[t->n++] = p;
}

static void region(void) {
    FspRegion r;
    FspTable t = table(209715166, 512);                 /* 100 GiB */
    add(&t, 1, 2048, 1050623, 1);
    add(&t, 2, 1050624, 41943039, 0);
    T(fsp_largest_free(&t, &r) == 0);
    T(r.start == 41943040 && r.end % 2048 == 2047 && r.end <= 209715166 && r.start % 2048 == 0);
    T(r.bytes == (r.end - r.start + 1) * 512);

    /* the largest gap wins, wherever it is, and table order doesn't matter */
    t = table(209715166, 512);
    add(&t, 2, 100000000, 209000000, 0);
    add(&t, 1, 2048, 4095, 1);
    T(fsp_largest_free(&t, &r) == 0 && r.start == 4096 && r.end == 99999743);

    /* unaligned neighbours: never touch them */
    t = table(4194270, 512);
    add(&t, 1, 34, 2100, 1);
    add(&t, 2, 3000000, 3000001, 0);
    T(fsp_largest_free(&t, &r) == 0 && r.start == 4096 && r.end == 2998271);
    T(r.start > 2100 && r.end < 3000000);

    /* 4K sectors: 1 MiB is 256 sectors */
    t = table(26214394, 4096);
    add(&t, 1, 256, 131327, 1);
    T(fsp_largest_free(&t, &r) == 0 && r.start == 131328 && r.start % 256 == 0 && r.end % 256 == 255);
    T(r.bytes == (r.end - r.start + 1) * 4096);

    /* a gap smaller than the alignment is no gap */
    t = table(2048 + 100, 512);
    add(&t, 1, 34, 2047, 1);
    T(fsp_largest_free(&t, &r) == 0 && r.bytes == 0);

    /* a full disk */
    t = table(4194270, 512);
    add(&t, 1, 34, 4194270, 1);
    T(fsp_largest_free(&t, &r) == 0 && r.bytes == 0);

    /* nonsense tables are not believed */
    t = table(4194270, 512);
    add(&t, 1, 2048, 100000, 1);
    add(&t, 2, 50000, 200000, 0);
    T(fsp_largest_free(&t, &r) != 0);                   /* overlap */
    t = table(4194270, 512);
    add(&t, 1, 2048, 100000, 1);
    add(&t, 2, 2048, 100000, 0);
    T(fsp_largest_free(&t, &r) != 0);                   /* the same partition twice */
    t = table(4194270, 512);
    add(&t, 1, 2048, 5000000, 1);
    T(fsp_largest_free(&t, &r) != 0);                   /* past the last usable sector */
    t = table(4194270, 512);
    add(&t, 1, 10, 5000, 1);
    T(fsp_largest_free(&t, &r) != 0);                   /* over the table itself */
    t = table(4194270, 512);
    t.lsec = 0;
    T(fsp_largest_free(&t, &r) != 0);

    t = table(4194270, 512);
    t.max_entries = 2;
    add(&t, 1, 2048, 4095, 1);
    add(&t, 2, 4096, 8191, 0);
    T(fsp_free_number(&t) == 0);
}

static FspTable qual;
static FspFacts facts(void) {
    qual = table(209715166, 512);
    add(&qual, 1, 2048, 1050623, 1);
    add(&qual, 2, 1050624, 41943039, 0);
    FspFacts f = { .uefi = 1, .boot_tool = 1, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual, .esp_fat = 1, .esp_read = 1, .esp_free = 64ull << 20 };
    return f;
}
#define REFUSES(field, value, code) do { FspFacts f = facts(); f.field = value; FspChoice c; const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, code)); } while (0)

static void decide(void) {
    FspFacts f = facts();
    FspChoice c;
    T(fsp_decide(&f, &c) == NULL && c.num == 3 && c.esp_num == 1 && c.region.start == 41943040);
    /* Legacy BIOS is decided by decide_bios() (bios() below), never refused for the firmware alone on x86-64 */
#if !FSP_CAN_BIOS
    REFUSES(uefi, 0, "install.free.needUefi");
#endif
    REFUSES(busy, 1, "install.free.busy");
    REFUSES(mbr, FSP_MBR_DOS, "install.free.mbr");
    REFUSES(mbr, FSP_MBR_HYBRID, "install.free.hybridMbr");
    REFUSES(mbr, FSP_MBR_NONE, "install.free.noTable");
    REFUSES(table_ok, 0, "install.free.tableDamaged");
    REFUSES(esp_fat, 0, "install.free.espNotFat");
    REFUSES(esp_read, 0, "install.free.espUnreadable");
    REFUSES(esp_free, FSP_ESP_MIN_FREE - 1, "install.free.espFull");
    REFUSES(esp_has_ours, 1, "install.free.espHasLordOS");
    REFUSES(boot_tool, 0, "install.free.noBootTool");

    /* no ESP, two ESPs */
    f = facts(); qual.p[0].esp = 0;
    T(!strcmp(fsp_decide(&f, &c), "install.free.noEsp"));
    f = facts(); qual.p[1].esp = 1;
    T(!strcmp(fsp_decide(&f, &c), "install.free.manyEsps"));
    /* exactly the minimum passes, one MiB less doesn't */
    f = facts();
    qual.last = qual.p[1].end + (FSP_MIN_BYTES >> 9);
    T(fsp_decide(&f, &c) == NULL && c.region.bytes == FSP_MIN_BYTES);
    qual.last -= 2048;
    T(!strcmp(fsp_decide(&f, &c), "install.free.noRoom"));
    /* overlapping table */
    f = facts(); qual.p[1].start = 2048;
    T(!strcmp(fsp_decide(&f, &c), "install.free.tableDamaged"));
    /* full table */
    f = facts(); qual.max_entries = 2;
    T(!strcmp(fsp_decide(&f, &c), "install.free.tableFull"));
}

/* ---- raw GPT ---- */
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void put64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static void reseal(uint8_t *h) { memset(h + 16, 0, 4); put32(h + 16, fsp_crc32(h, 92)); }

static void mkhdr(uint8_t *h, uint64_t my, uint64_t alt, uint64_t el, uint32_t ecrc) {
    memset(h, 0, 512);
    memcpy(h, "EFI PART", 8);
    put32(h + 8, 0x10000);
    put32(h + 12, 92);
    put64(h + 24, my);
    put64(h + 32, alt);
    put64(h + 40, 34);
    put64(h + 48, 1000000 - 34);
    memset(h + 56, 0x5a, 16);
    put64(h + 72, el);
    put32(h + 80, 128);
    put32(h + 84, 128);
    put32(h + 88, ecrc);
    reseal(h);
}

static void gpt(void) {
    static uint8_t e[128 * 128], e2[128 * 128], a[512], b[512];
    uint64_t total = 1000000;
    static const uint8_t type[16] = { 1, 2, 3 };
    memset(e, 0, sizeof e);
    memcpy(e, type, 16);
    put64(e + 32, 2048);
    put64(e + 40, 4095);
    uint32_t c = fsp_crc32(e, sizeof e);
    FspGpt g, g2, tmp;
    mkhdr(a, 1, total - 1, 2, c);
    mkhdr(b, total - 1, 1, total - 33, c);
    T(fsp_gpt_header(a, 512, total, 0, &g) == 0 && fsp_gpt_header(b, 512, total, 1, &g2) == 0);
    T(fsp_gpt_pair(&g, &g2, e, e) == 0);
    T(fsp_header_kept(&g, &g));
    FspTable t;
    T(fsp_raw_table(&g, 512, total, e, &t) == 0 && t.n == 1 && t.p[0].start == 2048 && !t.p[0].esp);

    /* every way a header can lie */
    T(fsp_gpt_header(a, 512, total, 1, &tmp) != 0);             /* primary where the backup should be */
    T(fsp_gpt_header(b, 512, total, 0, &tmp) != 0);
    T(fsp_gpt_header(a, 512, total + 1, 0, &tmp) != 0);         /* the backup isn't at the end of the disk */
    T(fsp_gpt_header(a, 1024, total, 0, &tmp) != 0);
    T(fsp_gpt_header(a, 512, 1ull << 60, 0, &tmp) != 0);
#define BREAK(stmt, ok_seal) do { static uint8_t h[512]; memcpy(h, a, 512); stmt; if (ok_seal) reseal(h); T(fsp_gpt_header(h, 512, total, 0, &tmp) != 0); } while (0)
    BREAK(h[0] = 'X', 1);
    BREAK(h[50] ^= 1, 0);                                        /* bad CRC */
    BREAK(put32(h + 12, 91), 0);
    BREAK(put32(h + 12, 4097), 0);
    BREAK(put32(h + 84, 64), 1);
    BREAK(put32(h + 80, 129), 1);
    BREAK(put32(h + 80, 0), 1);
    BREAK(put32(h + 80, 0xffffffffu), 1);
    BREAK(put64(h + 40, 0), 1);
    BREAK(put64(h + 40, 2000000), 1);
    BREAK(put64(h + 48, total), 1);
    BREAK(put64(h + 72, 0), 1);
    BREAK(put64(h + 72, 30), 1);                                 /* entries running into the usable area */

    /* the two copies disagree */
    memcpy(e2, e, sizeof e);
    e2[40] ^= 1;
    T(fsp_gpt_pair(&g, &g2, e, e2) != 0);
    T(fsp_gpt_pair(&g, &g2, e2, e) != 0);
    tmp = g2; tmp.guid[0] ^= 1;
    T(fsp_gpt_pair(&g, &tmp, e, e) != 0);
    T(!fsp_header_kept(&g, &tmp));
    tmp = g2; tmp.last--;
    T(fsp_gpt_pair(&g, &tmp, e, e) != 0);

    /* start after end */
    memcpy(e2, e, sizeof e);
    put64(e2 + 32, 5000);
    T(fsp_raw_table(&g, 512, total, e2, &t) != 0);

    /* what the text says and what the disk says */
    FspTable x, y;
    T(fsp_parse_print(good, &x) == 0);
    y = x;
    T(fsp_tables_agree(&x, &y));
    y.p[1].end--;
    T(!fsp_tables_agree(&x, &y));
    y = x; y.n--;
    T(!fsp_tables_agree(&x, &y));
    y = x; y.p[0].num = 2;
    T(!fsp_tables_agree(&x, &y));
    y = x; y.p[0].esp = 0;
    T(!fsp_tables_agree(&x, &y));
    y = x; y.last--;
    T(!fsp_tables_agree(&x, &y));

    /* after the write: only the one empty entry may change */
    static uint8_t after[128 * 128];
    static const uint8_t root[16] = { 9, 9, 9 };
    memcpy(after, e, sizeof e);
    memcpy(after + 128 * 2, root, 16);
    memset(after + 128 * 2 + 16, 7, 16);
    put64(after + 128 * 2 + 32, 8192);
    put64(after + 128 * 2 + 40, 16383);
    T(fsp_entries_changed_only(e, after, 128, 2, 8192, 16383, root) == 0);
    T(fsp_entries_changed_only(e, after, 128, 2, 8192, 16384, root) != 0);      /* another end */
    T(fsp_entries_changed_only(e, after, 128, 2, 8192, 16383, type) != 0);      /* another type */
    T(fsp_entries_changed_only(e, after, 128, 3, 8192, 16383, root) != 0);      /* another slot */
    T(fsp_entries_changed_only(e, after, 128, 128, 8192, 16383, root) != 0);
    T(fsp_entries_changed_only(e, e, 128, 2, 8192, 16383, root) != 0);          /* nothing was added */
    T(fsp_entries_changed_only(after, after, 128, 2, 8192, 16383, root) != 0);  /* the slot wasn't empty */
    after[33] ^= 1;
    T(fsp_entries_changed_only(e, after, 128, 2, 8192, 16383, root) != 0);      /* an existing entry moved */
    after[33] ^= 1;
    after[127] ^= 1;
    T(fsp_entries_changed_only(e, after, 128, 2, 8192, 16383, root) != 0);      /* its name changed */
}

static void mbr(void) {
    static uint8_t s[512], o[512];
    T(fsp_mbr_kind(s) == FSP_MBR_NONE);
    s[510] = 0x55; s[511] = 0xaa;
    T(fsp_mbr_kind(s) == FSP_MBR_NONE);
    s[446 + 4] = 0xee;
    T(fsp_mbr_kind(s) == FSP_MBR_PROTECTIVE);
    T(!strcmp(fsp_mbr_name(fsp_mbr_kind(s)), "gpt"));
    memcpy(o, s, 512);
    T(fsp_mbr_same(s, o));
    o[100] ^= 1;
    T(!fsp_mbr_same(s, o));                     /* the boot code changed */
    o[100] ^= 1;
    o[511] = 0;
    T(!fsp_mbr_same(s, o));
    o[511] = 0xaa;
    s[446 + 16 + 4] = 0x83;
    T(fsp_mbr_kind(s) == FSP_MBR_HYBRID);
    T(!fsp_mbr_same(s, s));
    s[446 + 4] = 0x07;
    T(fsp_mbr_kind(s) == FSP_MBR_DOS);
    s[446 + 4] = 0xee; s[446 + 16 + 4] = 0xee;
    T(fsp_mbr_kind(s) == FSP_MBR_HYBRID);
    s[511] = 0;
    T(fsp_mbr_kind(s) == FSP_MBR_NONE);
}

static void small(void) {
    T(fsp_mode("") == 0 && fsp_mode("erase") == 0 && fsp_mode("free") == 1);
    T(fsp_mode("FREE") < 0 && fsp_mode("free ") < 0 && fsp_mode("erase;") < 0 && fsp_mode("x") < 0);
    char p[48];
    fsp_part_path("sda", 3, p, sizeof p);
    T(!strcmp(p, "/dev/sda3"));
    fsp_part_path("nvme0n1", 3, p, sizeof p);
    T(!strcmp(p, "/dev/nvme0n1p3"));
    fsp_part_path("mmcblk0", 12, p, sizeof p);
    T(!strcmp(p, "/dev/mmcblk0p12"));
    T(fsp_crc32((const uint8_t *)"123456789", 9) == 0xcbf43926u);
}

/* Legacy BIOS on a GPT disk (scope item 1): one bios_grub partition, made in the region's first MiB when missing. */
static void bios(void) {
#if FSP_CAN_BIOS
    FspChoice c;
    /* no bios_grub: a 1 MiB one at the start of the region, / after it; no ESP, no efibootmgr needed */
    { FspFacts f = facts(); f.uefi = 0; f.boot_tool = 0; f.esp_fat = 0; f.esp_read = 0;
      T(fsp_decide(&f, &c) == NULL && c.bios && c.bios_new && c.num == 3 && c.bios_num == 4);
      T(c.region.start == 41943040 && c.bios_start == 41943040 && c.bios_end == 41943040 + 2047 && c.root_start == 41943040 + 2048 && c.root_end == c.region.end);
      T(c.esp_num == 0); }
    /* a disk without any ESP is fine on BIOS */
    { qual = table(209715166, 512); add(&qual, 1, 2048, 41943039, 0);
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      T(fsp_decide(&f, &c) == NULL && c.bios_new && c.num == 2 && c.bios_num == 3); }
    /* one existing bios_grub is reused: nothing new besides / */
    { qual = table(209715166, 512); add(&qual, 1, 2048, 4095, 0); qual.p[0].bios = 1; add(&qual, 2, 4096, 41943039, 0);
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      T(fsp_decide(&f, &c) == NULL && !c.bios_new && c.bios_num == 1 && c.num == 3 && c.root_start == c.region.start); }
    /* two, too small, too large */
    { qual = table(209715166, 512); add(&qual, 1, 2048, 4095, 0); add(&qual, 2, 4096, 6143, 0); qual.p[0].bios = qual.p[1].bios = 1;
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.manyBiosBoot")); }
    { qual = table(209715166, 512); add(&qual, 1, 34, 1023, 0); qual.p[0].bios = 1;      /* 495 KiB */
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.biosBootSmall")); }
    { qual = table(209715166, 512); add(&qual, 1, 2048, 2048 + 16 * 2048 - 1, 0); qual.p[0].bios = 1;     /* 16 MiB */
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.biosBootBig")); }
    { qual = table(209715166, 512); add(&qual, 1, 2048, 2048 + 1024 - 1, 0); qual.p[0].bios = 1;     /* exactly 512 KiB */
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      T(fsp_decide(&f, &c) == NULL); }
    /* the room has to hold 8 GiB for / plus the new MiB */
    { qual = table(2048 + 8ull * 2097152 + 2048 - 1 + 33, 512);                     /* free: exactly 8 GiB + 1 MiB */
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      T(fsp_decide(&f, &c) == NULL && c.bios_new && c.root_end - c.root_start + 1 == 8ull * 2097152); }
    { qual = table(2048 + 8ull * 2097152 - 1 + 33, 512);                            /* exactly 8 GiB: no room for both */
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.noRoom")); }
    /* MBR and hybrid stay refused on BIOS */
    { FspFacts f = facts(); f.uefi = 0; f.mbr = FSP_MBR_DOS; const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.mbr")); }
    { FspFacts f = facts(); f.uefi = 0; f.mbr = FSP_MBR_HYBRID; const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.hybridMbr")); }
    /* a full table leaves no number for the bios_grub entry */
    { qual = table(209715166, 512); qual.max_entries = 2; add(&qual, 1, 2048, 41943039, 0);
      FspFacts f = { .uefi = 0, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &qual };
      const char *w = fsp_decide(&f, &c); T(w && !strcmp(w, "install.free.tableFull")); }
#endif
    /* the raw entries say which one is bios_grub */
    { static uint8_t ent[4 * FSP_ENTRY_SIZE];
      memset(ent, 0, sizeof ent);
      memcpy(ent, fsp_bios_guid, 16); ent[16] = 1; ent[32] = 0x00; ent[33] = 0x08; ent[40] = 0xff; ent[41] = 0x0f;   /* 2048..4095 */
      FspGpt g = { .first = 34, .last = 200000, .count = 4 };
      FspTable t;
      T(fsp_raw_table(&g, 512, 200100, ent, &t) == 0 && t.n == 1 && t.p[0].bios && !t.p[0].esp && t.p[0].start == 2048 && t.p[0].end == 4095);
      unsigned n; T(fsp_bios_count(&t, &n) == 1 && n == 1); }
    /* the proof of several new entries */
    { static uint8_t a[4 * FSP_ENTRY_SIZE], b[4 * FSP_ENTRY_SIZE];
      static const uint8_t root[16] = { 0xe3, 0xbc, 0x68, 0x4f, 0xcd, 0xe8, 0xb1, 0x4d, 0x96, 0xe7, 0xfb, 0xca, 0xf9, 0x84, 0xb7, 0x09 };
      memset(a, 0, sizeof a); memset(b, 0, sizeof b);
      a[0] = b[0] = 0x77; a[16] = b[16] = 9;                                            /* entry 1 stays */
      uint8_t *e2 = b + FSP_ENTRY_SIZE, *e3 = b + 2 * FSP_ENTRY_SIZE;
      memcpy(e2, root, 16); e2[16] = 1; e2[32] = 0x00; e2[34] = 0x01; e2[40] = 0xff; e2[42] = 0x02;
      memcpy(e3, fsp_bios_guid, 16); e3[16] = 2; e3[32] = 0x00; e3[33] = 0x08; e3[40] = 0xff; e3[41] = 0x0f;
      FspNewEntry n[2] = { { 1, 0x10000, 0x200ff, root }, { 2, 2048, 4095, fsp_bios_guid } };
      T(fsp_entries_new_only(a, b, 4, n, 2) == 0);
      T(fsp_entries_new_only(a, b, 4, n, 1) != 0);                                     /* an entry nobody asked for */
      FspNewEntry wrong[2] = { n[0], { 2, 2048, 4096, fsp_bios_guid } };
      T(fsp_entries_new_only(a, b, 4, wrong, 2) != 0);
      FspNewEntry dup[2] = { n[0], n[0] };
      T(fsp_entries_new_only(a, b, 4, dup, 2) != 0);
      b[1] = 0x78; T(fsp_entries_new_only(a, b, 4, n, 2) != 0); b[1] = 0;               /* a kept entry changed */
      e3[16] = 0; T(fsp_entries_new_only(a, b, 4, n, 2) != 0); }                         /* without a GUID of its own */
}

/* #361: tables made by util-linux (fdisk, sfdisk, cfdisk: the first usable sector is 2048, so sgdisk -v
 * prints a note about the gap after the entries), by parted (first usable 34) and with the main table
 * moved (sgdisk -j) are valid GPTs; each refusal names its reason. Texts as sgdisk 1.0.10 printed them. */
#define UL_GAP "\nWarning: There is a gap between the main partition table (ending sector 33)\nand the first usable sector (2048). This is helpful in some exotic configurations,\nbut is unusual. The util-linux fdisk program often creates disks like this.\nUsing 'j' on the experts' menu can adjust this gap.\n"
#define J_GAP "\nWarning: There is a gap between the main metadata (sector 1) and the main\npartition table (sector 64). This is helpful in some exotic configurations,\nbut is generally ill-advised. Using 'j' on the experts' menu can adjust this\ngap.\n"
#define UL_CLEAN "\nNo problems found. 2015 free sectors (1007.5 KiB) available in 1\nsegments, the largest of which is 2015 (1007.5 KiB) in size.\n"
static const char ul_print[] =
    "Disk /dev/vda: 209715200 sectors, 100.0 GiB\n"
    "Sector size (logical/physical): 512/512 bytes\n"
    "Disk identifier (GUID): 0112DD17-769A-4251-A476-935B6FEA7810\n"
    "Partition table holds up to 128 entries\n"
    "Main partition table begins at sector 2 and ends at sector 33\n"
    "First usable sector is 2048, last usable sector is 209715166\n"
    "Partitions will be aligned on 2048-sector boundaries\n"
    "Total free space is 2015 sectors (1007.5 KiB)\n\n"
    "Number  Start (sector)    End (sector)  Size       Code  Name\n"
    "   1            2048         1050623   512.0 MiB   EF00  \n"
    "   2         1050624         5244927   2.0 GiB     8200  \n"
    "   3         5244928        47187967   20.0 GiB    8300  \n"
    "   4        47187968       209713151   77.5 GiB    8300  \n";

static void utillinux(void) {
    T(fsp_verify_clean(UL_GAP UL_CLEAN) == 0);
    T(fsp_verify_clean(J_GAP UL_CLEAN) == 0);
    T(fsp_verify_clean(UL_GAP END_NOTE UL_CLEAN) == 0);
    T(fsp_verify_clean(END_NOTE UL_GAP UL_CLEAN) == 0);
    T(fsp_verify_clean("\nWarning: There is a gap between the main partition table (ending sector 2047)\nand the first usable sector (4096). This is helpful in some exotic configurations,\nbut is unusual. The util-linux fdisk program often creates disks like this.\nUsing 'j' on the experts' menu can adjust this gap.\n" UL_CLEAN) == 0);
    /* a note proves nothing alone, after the verdict, or reworded */
    T(fsp_verify_clean(UL_GAP) != 0);
    T(fsp_verify_clean(UL_CLEAN UL_GAP) != 0);
    T(fsp_verify_clean(UL_GAP "Identified 1 problems!\n") != 0);
    T(fsp_verify_clean("\nWarning: There is a gap between the main partition table (ending sector x)\nand the first usable sector (2048). This is helpful in some exotic configurations,\nbut is unusual. The util-linux fdisk program often creates disks like this.\nUsing 'j' on the experts' menu can adjust this gap.\n" UL_CLEAN) != 0);
    T(fsp_verify_clean("\nWarning: There is a gap between the main partition table (ending sector 33)\nand the first usable sector (2048). This is helpful in some exotic configurations,\nbut is unusual.\n" UL_CLEAN) != 0);
#define K_GAP "\nWarning: There is a gap between the secondary partition table (ending at sector\n52426784) and the secondary metadata (sector 52428799).\nThis is helpful in some exotic configurations, but is generally ill-advised.\nUsing 'k' on the experts' menu can adjust this gap.\n"
    T(fsp_verify_clean(K_GAP UL_GAP UL_CLEAN) == 0);                   /* sgdisk -e after the disk was enlarged */
    T(fsp_verify_clean(K_GAP) != 0);
    T(fsp_verify_clean("\nWarning: There is a gap between the secondary partition table (ending at sector\n52426784) and the secondary metadata (sector 52428799).\nUsing 'k' on the experts' menu can adjust this gap.\n" UL_CLEAN) != 0);
    T(fsp_verify_clean("\nWarning: The 0xEE protective partition in the MBR is marked as active. This is\ntechnically a violation of the GPT specification, and can cause some EFIs to\nignore the disk, but it is required to boot from a GPT disk on some BIOS-based\ncomputers. You can clear this flag by creating a fresh protective MBR using\nthe 'n' option on the experts' menu.\n" UL_CLEAN) != 0);
    T(fsp_verify_clean(UL_GAP "\nCaution: something new\n" UL_CLEAN) != 0);

    /* the issue's disk, as cfdisk/sfdisk wrote it: sgdisk -p and the raw bytes agree */
    FspTable t, raw;
    T(fsp_parse_print(ul_print, &t) == 0 && t.first == 2048 && t.last == 209715166 && t.n == 4 && t.p[0].esp && !t.p[2].esp);
    static uint8_t e[128 * 128], h1[512], h2[512];
    uint64_t total = 209715200;
    static const uint64_t span[4][2] = { { 2048, 1050623 }, { 1050624, 5244927 }, { 5244928, 47187967 }, { 47187968, 209713151 } };
    static const uint8_t esp[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };
    static const uint8_t linux_fs[16] = { 0xaf, 0x3d, 0xc6, 0x0f, 0x83, 0x84, 0x72, 0x47, 0x8e, 0x79, 0x3d, 0x69, 0xd8, 0x47, 0x7d, 0xe4 };
    memset(e, 0, sizeof e);
    for (int i = 0; i < 4; i++) {
        memcpy(e + i * 128, i ? linux_fs : esp, 16);
        memset(e + i * 128 + 16, 0x11 * (i + 1), 16);
        put64(e + i * 128 + 32, span[i][0]);
        put64(e + i * 128 + 40, span[i][1]);
    }
    uint32_t c = fsp_crc32(e, sizeof e);
    FspGpt g1, g2;
    mkhdr(h1, 1, total - 1, 2, c);
    mkhdr(h2, total - 1, 1, total - 33, c);
    put64(h1 + 40, 2048); put64(h1 + 48, total - 34); reseal(h1);
    put64(h2 + 40, 2048); put64(h2 + 48, total - 34); reseal(h2);
    T(fsp_gpt_header(h1, 512, total, 0, &g1) == 0 && fsp_gpt_header(h2, 512, total, 1, &g2) == 0);
    T(fsp_gpt_pair(&g1, &g2, e, e) == 0);
    T(fsp_raw_table(&g1, 512, total, e, &raw) == 0 && fsp_tables_agree(&t, &raw));
    FspRegion r;
    T(fsp_largest_free(&t, &r) == 0);
    /* the ESP left as "Linux filesystem" (cfdisk's default type): no EFI partition, said so */
    FspTable t2 = t;
    t2.p[0].esp = 0;
    FspFacts f = { .uefi = 1, .boot_tool = 1, .mbr = FSP_MBR_PROTECTIVE, .table_ok = 1, .table = &t2, .esp_fat = 1, .esp_read = 1, .esp_free = 400ull << 20 };
    FspChoice ch;
    T(!strcmp(fsp_decide(&f, &ch), "install.free.noEsp"));
    f.fat_not_esp = 1;                                          /* and blkid found FAT on a partition: that's the reason */
    T(!strcmp(fsp_decide(&f, &ch), "install.free.fatNotEsp"));
    f.fat_not_esp = 0;
    /* full disk: no free region, but the table is fine */
    f.table = &t;
    T(!strcmp(fsp_decide(&f, &ch), "install.free.noRoom"));

    /* parted's layout: first usable 34, a 1 MiB-aligned first partition */
    mkhdr(h1, 1, total - 1, 2, c);
    T(fsp_gpt_header(h1, 512, total, 0, &g1) == 0 && g1.first == 34);
    /* the table moved after the header (sgdisk -j 64): first usable after it */
    mkhdr(h1, 1, total - 1, 64, c);
    put64(h1 + 40, 96); reseal(h1);
    T(fsp_gpt_header(h1, 512, total, 0, &g1) == 0);
    put64(h1 + 40, 95); reseal(h1);
    T(fsp_gpt_header(h1, 512, total, 0, &g1) != 0);                /* first usable inside the entries: refused */

    /* the reasons */
    mkhdr(h1, 1, total - 1, 2, c);
    T(!strcmp(fsp_gpt_why(h1, 512, total, 1, 1), "install.gpt.copiesDiffer"));
    T(!strcmp(fsp_gpt_why(h1, 512, total, 1, 0), "install.gpt.backupBad"));
    T(!strcmp(fsp_gpt_why(h1, 512, total + 2048, 0, 0), "install.gpt.notAtEnd"));     /* the disk was enlarged */
    T(!strcmp(fsp_gpt_why(h1, 512, total + 2048, 0, 1), "install.gpt.notAtEnd"));
    { uint8_t z[512]; memcpy(z, h1, 512); z[100] ^= 1; z[30] ^= 1;                    /* CRC no longer matches */
      T(!strcmp(fsp_gpt_why(z, 512, total + 2048, 0, 0), "install.gpt.primaryBad")); }
    { uint8_t z[512]; memset(z, 0, 512);
      T(!strcmp(fsp_gpt_why(z, 512, total, 0, 1), "install.gpt.primaryBad")); }
    /* a disk shrunk below the table's end */
    T(!strcmp(fsp_gpt_why(h1, 512, total - 4096, 0, 0), "install.gpt.notAtEnd"));
    f = (FspFacts){ .uefi = 1, .boot_tool = 1, .mbr = FSP_MBR_PROTECTIVE, .table_why = "install.gpt.toolProblem" };
    T(!strcmp(fsp_decide(&f, &ch), "install.gpt.toolProblem"));
    f.table_why = NULL;
    T(!strcmp(fsp_decide(&f, &ch), "install.free.tableDamaged"));
}

int main(void) {
    bios();
    parse_ok();
    parse_hostile();
    verify();
    region();
    decide();
    gpt();
    utillinux();
    mbr();
    small();
    printf("freespace-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
