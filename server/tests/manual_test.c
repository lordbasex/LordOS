/* manual_test.c — manual partitioning's pure decisions (src/install/manual.c): the plan's text
 * fields, every rule a plan has to pass, the numbers new partitions get, sgdisk's exact arguments and
 * the proof of the table afterwards. Nothing here touches a disk. */
#include "install/manual.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
#define WHY(f, pl, code) do { const char *w_ = mp_decide(f, pl); checks++; \
        if (!(code ? w_ && !strcmp(w_, code) : !w_)) { fails++; printf("FAILED line %d: wanted %s, got %s\n", __LINE__, code ? code : "OK", w_ ? w_ : "OK"); } } while (0)

#define GIB (2097152ull)        /* sectors of 512 bytes */
#define MIB (2048ull)

/* A 64 GiB disk: 1 EFI (100 MiB), 3 other system (20 GiB, ntfs), 4 Linux (10 GiB, ext4), the rest free. */
static FspTable table;
static MpFacts facts;

static void setup(void) {
    memset(&table, 0, sizeof table);
    table.lsec = 512;
    table.max_entries = 128;
    table.total = 64 * GIB;
    table.first = 34;
    table.last = 64 * GIB - 34;
    table.p[0] = (FspPart){ 1, MIB, MIB + 100 * MIB - 1, 1, 0 };
    table.p[1] = (FspPart){ 3, 101 * MIB, 101 * MIB + 20 * GIB - 1, 0, 0 };
    table.p[2] = (FspPart){ 4, 101 * MIB + 20 * GIB, 101 * MIB + 30 * GIB - 1, 0, 0 };
    table.n = 3;
    memset(&facts, 0, sizeof facts);
    facts.uefi = facts.boot_tool = 1;
    facts.mbr = FSP_MBR_PROTECTIVE;
    facts.table_ok = 1;
    facts.table = &table;
    strcpy(facts.fstype[1], "vfat");
    strcpy(facts.fstype[3], "ntfs");
    strcpy(facts.fstype[4], "ext4");
    facts.esp_fat = facts.esp_read = 1;
    facts.esp_free = 60ull << 20;
}

/* free space starts after partition 4 */
static const uint64_t FREE0 = 101 * MIB + 30 * GIB;

static void plan(MpPlan *p) { memset(p, 0, sizeof *p); }

static void parse(void) {
    static MpPlan p;
    plan(&p);
    T(mp_parse_delete("", &p) == 0 && p.ndel == 0);
    T(mp_parse_delete("3", &p) == 0 && p.ndel == 1 && p.del[0] == 3);
    T(mp_parse_delete("3,4,128", &p) == 0 && p.ndel == 3 && p.del[2] == 128);
    const char *bad_del[] = { "0", "129", "3,3", "3,", ",3", " 3", "3 ", "03", "a", "3;4", "-3", "+3", "3,,4", "1000", "99999999999999999999", NULL };
    for (int i = 0; bad_del[i]; i++) { T(mp_parse_delete(bad_del[i], &p) != 0); }
    char longlist[MP_LIST_MAX + 8];
    memset(longlist, '1', sizeof longlist - 1);
    longlist[sizeof longlist - 1] = 0;
    T(mp_parse_delete(longlist, &p) != 0);

    T(mp_parse_create("", &p) == 0 && p.nadd == 0);
    T(mp_parse_create("root:2048:16779263", &p) == 0 && p.nadd == 1 && p.add[0].role == MP_ROOT && p.add[0].start == 2048 && p.add[0].end == 16779263);
    T(mp_parse_create("root:2048:4095,home:4096:8191,swap:8192:9215,esp:9216:10239", &p) == 0 && p.nadd == 4 && p.add[3].role == MP_ESP);
    const char *bad_add[] = { "root", "root:", "root:1", "root:1:", "root:2:1", "root:1:2,root:3:4", "bogus:1:2", "ROOT:1:2", "root:01:2",
        "root:1:2:3", "root:1:2,", ",root:1:2", "root:-1:2", "root: 1:2", "root:1:2;home:3:4", "root:1:2,home:3:4,swap:5:6,esp:7:8,root:9:10",
        "root:1:99999999999999999999", "root:1:281474976710657", "verylongrole:1:2", NULL };
    for (int i = 0; bad_add[i]; i++) { T(mp_parse_create(bad_add[i], &p) != 0); }

    T(mp_role("root") == MP_ROOT && mp_role("esp") == MP_ESP && mp_role("") < 0 && mp_role("efi") < 0);
}

static void disk(void) {
    static MpPlan p;
    plan(&p);
    p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1;
    setup(); WHY(&facts, &p, NULL);
#if FSP_CAN_BIOS
    setup(); facts.uefi = 0; WHY(&facts, &p, "install.manual.espOnBios");        /* BIOS is offered; its rules in bios() */
    setup(); facts.uefi = 0; facts.boot_tool = 0; T(mp_disk_why(&facts) == NULL);  /* efibootmgr isn't needed on BIOS */
#else
    setup(); facts.uefi = 0; WHY(&facts, &p, "install.manual.needUefi");
#endif
    setup(); facts.boot_tool = 0; WHY(&facts, &p, "install.manual.noBootTool");
    setup(); facts.busy = 1; WHY(&facts, &p, "install.manual.busy");
    setup(); facts.mbr = FSP_MBR_DOS; WHY(&facts, &p, "install.manual.mbr");
    setup(); facts.mbr = FSP_MBR_HYBRID; WHY(&facts, &p, "install.manual.hybridMbr");
    setup(); facts.mbr = FSP_MBR_NONE; WHY(&facts, &p, "install.manual.notBlank");     /* no table, but not proven blank */
    setup(); facts.table_ok = 0; WHY(&facts, &p, "install.manual.tableDamaged");
    setup(); facts.table = NULL; WHY(&facts, &p, "install.manual.tableDamaged");
    /* #361: the probe's specific reason is what the person reads */
    setup(); facts.table_ok = 0; facts.table_why = "install.gpt.toolProblem"; WHY(&facts, &p, "install.gpt.toolProblem");
    setup(); facts.table_ok = 0; facts.table_why = "install.gpt.notAtEnd"; WHY(&facts, &p, "install.gpt.notAtEnd");
    setup(); facts.mbr = FSP_MBR_NONE; facts.table_ok = 0; facts.table_why = "install.gpt.unreadable"; WHY(&facts, &p, "install.gpt.unreadable");
    setup(); facts.busy = 1; facts.table_ok = 0; facts.table_why = "install.gpt.unreadable"; WHY(&facts, &p, "install.manual.busy");
    setup(); facts.table_why = "install.gpt.toolProblem"; T(mp_disk_why(&facts) == NULL);     /* only read when the table is refused */
    setup(); T(mp_disk_why(&facts) == NULL);
}

static void roles(void) {
    static MpPlan p;
    /* reinstall: format partition 4 as /, keep the EFI partition */
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1;
    WHY(&facts, &p, NULL);
    T(p.slot[MP_ROOT].num == 4 && p.slot[MP_ROOT].format && !p.slot[MP_ESP].format && !p.slot[MP_HOME].num && !mp_changes_table(&p));
    /* nothing chosen */
    setup(); plan(&p); p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.noRoot");
    setup(); plan(&p); p.part[MP_ROOT] = 4; WHY(&facts, &p, "install.manual.noEsp");
    /* partitions that aren't there, or are being deleted */
    setup(); plan(&p); p.part[MP_ROOT] = 2; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.noSuchPartition");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.del[0] = 2; p.ndel = 1; WHY(&facts, &p, "install.manual.noSuchPartition");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.del[0] = 4; p.ndel = 1; WHY(&facts, &p, "install.manual.deletedInUse");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.del[0] = 1; p.ndel = 1; WHY(&facts, &p, "install.manual.deletedInUse");
    /* one role per partition, one partition per role */
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_HOME] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.usedTwice");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_SWAP] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.usedTwice");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1;
    mp_parse_create("root:" "68786585600:68803362815", &p);    /* also a new root */
    p.add[0].start = FREE0; p.add[0].end = FREE0 + 10 * GIB - 1;
    WHY(&facts, &p, "install.manual.usedTwice");
    /* the EFI partition is only for the EFI role, and that role only takes an EFI partition */
    setup(); plan(&p); p.part[MP_ROOT] = 1; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.espForData");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 3; WHY(&facts, &p, "install.manual.notEsp");
    setup(); table.p[0].esp = 1; table.p[2].esp = 1; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.espForData");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_SWAP] = 1; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.espForData");
    /* / at least 8 GiB */
    setup(); table.p[2].end = table.p[2].start + 8 * GIB - 2; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.rootTooSmall");
    setup(); table.p[2].end = table.p[2].start + 8 * GIB - 1; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, NULL);
    /* a kept /home needs a file system Linux keeps a home on; formatted, anything goes */
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_HOME] = 3; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.homeUnknownFs");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_HOME] = 3; p.part[MP_ESP] = 1; p.home_format = 1; WHY(&facts, &p, NULL);
    T(p.slot[MP_HOME].format);
    setup(); strcpy(facts.fstype[3], "btrfs"); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_HOME] = 3; p.part[MP_ESP] = 1; WHY(&facts, &p, NULL);
    T(!p.slot[MP_HOME].format);
    setup(); facts.fstype[3][0] = 0; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_HOME] = 3; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.homeUnknownFs");
    /* a kept EFI partition has to be FAT, readable and have room; a formatted one doesn't */
    setup(); facts.esp_fat = 0; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.espNotFat");
    setup(); facts.esp_read = 0; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.espUnreadable");
    setup(); facts.esp_free = FSP_ESP_MIN_FREE - 1; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.espFull");
    setup(); facts.esp_fat = facts.esp_read = 0; facts.esp_free = 0; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.esp_format = 1; WHY(&facts, &p, NULL);
    T(p.slot[MP_ESP].format);
    /* an earlier LordOS's folder on it doesn't stop a reinstall */
    setup(); facts.esp_has_ours = 1; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, NULL);
    setup(); table.p[0].end = table.p[0].start + 64 * MIB - 2; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.esp_format = 1; WHY(&facts, &p, "install.manual.espTooSmall");
    /* swap: a partition or a file, not both; a sensible size */
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.part[MP_SWAP] = 3; WHY(&facts, &p, NULL);
    T(p.slot[MP_SWAP].format);
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.part[MP_SWAP] = 3; p.swap_file = 2048; WHY(&facts, &p, "install.manual.twoSwaps");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.swap_file = 2048; WHY(&facts, &p, NULL);
    setup(); table.p[1].end = table.p[1].start + 255 * MIB - 1; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; p.part[MP_SWAP] = 3; WHY(&facts, &p, "install.manual.swapSize");
}

static void geometry(void) {
    static MpPlan p;
    char s[200];
    /* a new / in free space beside the other systems, keeping the EFI partition */
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 20 * GIB - 1));
    T(mp_parse_create(s, &p) == 0);
    WHY(&facts, &p, NULL);
    T(p.add[0].num == 2 && p.slot[MP_ROOT].num == 2 && p.slot[MP_ROOT].is_new && mp_changes_table(&p));
    /* misaligned, outside, overlapping */
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)FREE0 + 1, (unsigned long long)(FREE0 + 20 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.notAligned");
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 20 * GIB - 2)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.notAligned");
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)(64 * GIB - 20 * GIB), (unsigned long long)(64 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.outside");
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)(FREE0 - MIB), (unsigned long long)(FREE0 + 20 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.overlap");
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu,home:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 20 * GIB - 1),
             (unsigned long long)(FREE0 + 10 * GIB), (unsigned long long)(FREE0 + 30 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.overlap");
    /* over a partition that is deleted, it is allowed; its number is free again */
    setup(); plan(&p); p.part[MP_ESP] = 1; mp_parse_delete("3", &p);
    snprintf(s, sizeof s, "root:%llu:%llu,swap:%llu:%llu", (unsigned long long)(101 * MIB), (unsigned long long)(101 * MIB + 18 * GIB - 1),
             (unsigned long long)(101 * MIB + 18 * GIB), (unsigned long long)(101 * MIB + 20 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
    T(p.add[0].num == 2 && p.add[1].num == 3 && p.slot[MP_SWAP].num == 3);
    /* sizes of new partitions */
    setup(); plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 8 * GIB - MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.rootTooSmall");
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "home:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 1023 * MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.homeTooSmall");
    setup(); plan(&p); p.part[MP_ROOT] = 4;
    snprintf(s, sizeof s, "esp:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 99 * MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.espTooSmall");
    setup(); plan(&p); p.part[MP_ROOT] = 4;
    snprintf(s, sizeof s, "esp:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 512 * MIB - 1)); mp_parse_create(s, &p);
    facts.esp_fat = 0;                         /* a new one is formatted: what was there doesn't matter */
    WHY(&facts, &p, NULL);
    T(p.slot[MP_ESP].is_new && p.slot[MP_ESP].format && p.slot[MP_ESP].num == 2);
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "swap:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 65 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.outside");
    /* a full table */
    setup(); table.max_entries = 4; table.p[3] = (FspPart){ 2, 34, 2047, 0, 0 }; table.n = 4;
    plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 20 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.tableFull");
    /* a 4 KiB sector disk aligns on 256 sectors */
    setup(); table.lsec = 4096; table.last = 8 * GIB - 6; table.first = 6;
    table.p[0] = (FspPart){ 1, 256, 256 + 25600 - 1, 1, 0 }; table.n = 1;
    plan(&p); p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "root:%llu:%llu", 256ull * 101, 256ull * 101 + 2621440 - 1); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
}

static void argv_built(void) {
    static MpPlan p;
    char s[200], buf[4096];
    const char *argv[MP_ARGV_MAX];
    setup(); plan(&p); p.part[MP_ESP] = 1; mp_parse_delete("3", &p);
    snprintf(s, sizeof s, "root:%llu:%llu,swap:%llu:%llu", (unsigned long long)(101 * MIB), (unsigned long long)(101 * MIB + 18 * GIB - 1),
             (unsigned long long)(101 * MIB + 18 * GIB), (unsigned long long)(101 * MIB + 20 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
    int n = mp_sgdisk_argv(&p, "/usr/sbin/sgdisk", "/dev/sda", "8304", buf, sizeof buf, argv);
    static const char *const want[] = { "/usr/sbin/sgdisk", "-d", "3", "-n", "2:206848:37955583", "-t", "2:8304", "-c", "2:LordOS",
                                        "-n", "3:37955584:42149887", "-t", "3:8200", "-c", "3:swap", "/dev/sda", NULL };
    T(n == 16);
    for (int i = 0; want[i] && i < n; i++) if (strcmp(argv[i], want[i])) { fails++; printf("FAILED argv[%d]: %s, wanted %s\n", i, argv[i], want[i]); }
    T(argv[n] == NULL);
    /* it never overflows its buffer */
    T(mp_sgdisk_argv(&p, "/usr/sbin/sgdisk", "/dev/sda", "8304", buf, 40, argv) < 0);
    /* a plan with numbers not decided yet builds nothing */
    plan(&p); mp_parse_create("root:2048:4095", &p);
    T(mp_sgdisk_argv(&p, "/usr/sbin/sgdisk", "/dev/sda", "8304", buf, sizeof buf, argv) < 0);
}

static const uint8_t root_type[16] = { 0xe3, 0xbc, 0x68, 0x4f, 0xcd, 0xe8, 0xb1, 0x4d, 0x96, 0xe7, 0xfb, 0xca, 0xf9, 0x84, 0xb7, 0x09 };
static const uint8_t swap_type[16] = { 0x6d, 0xfd, 0x57, 0x06, 0xab, 0xa4, 0xc4, 0x43, 0x84, 0xe5, 0x09, 0x33, 0xc8, 0x4b, 0x4f, 0x4f };

static void put_entry(uint8_t *e, const uint8_t *type, uint8_t guidbyte, uint64_t start, uint64_t end) {
    memset(e, 0, FSP_ENTRY_SIZE);
    memcpy(e, type, 16);
    memset(e + 16, guidbyte, 16);
    for (int i = 0; i < 8; i++) { e[32 + i] = (uint8_t)(start >> (8 * i)); e[40 + i] = (uint8_t)(end >> (8 * i)); }
    e[56] = 'x';
}

static void proof(void) {
    static MpPlan p;
    static uint8_t before[128 * FSP_ENTRY_SIZE], after[128 * FSP_ENTRY_SIZE];
    char s[200];
    setup(); plan(&p); p.part[MP_ESP] = 1; mp_parse_delete("3", &p);
    snprintf(s, sizeof s, "root:%llu:%llu,swap:%llu:%llu", (unsigned long long)(101 * MIB), (unsigned long long)(101 * MIB + 18 * GIB - 1),
             (unsigned long long)(101 * MIB + 18 * GIB), (unsigned long long)(101 * MIB + 20 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
    memset(before, 0, sizeof before);
    put_entry(before + 0 * FSP_ENTRY_SIZE, root_type, 1, table.p[0].start, table.p[0].end);
    put_entry(before + 2 * FSP_ENTRY_SIZE, root_type, 3, table.p[1].start, table.p[1].end);
    put_entry(before + 3 * FSP_ENTRY_SIZE, root_type, 4, table.p[2].start, table.p[2].end);
    memcpy(after, before, sizeof after);
    /* 3 is deleted and the new swap takes its number, with its own new GUID */
    put_entry(after + 1 * FSP_ENTRY_SIZE, root_type, 0x22, p.add[0].start, p.add[0].end);
    put_entry(after + 2 * FSP_ENTRY_SIZE, swap_type, 0x55, p.add[1].start, p.add[1].end);
    T(mp_entries_proven(before, after, 128, &p, root_type) == 0);
    /* the reused number still holding the old partition's GUID is not a new partition */
    memset(after + 2 * FSP_ENTRY_SIZE + 16, 3, 16); T(mp_entries_proven(before, after, 128, &p, root_type) != 0);
    memset(after + 2 * FSP_ENTRY_SIZE + 16, 0x55, 16);
    /* the old entry left as it was (nothing written there) */
    memcpy(after + 2 * FSP_ENTRY_SIZE, before + 2 * FSP_ENTRY_SIZE, FSP_ENTRY_SIZE); T(mp_entries_proven(before, after, 128, &p, root_type) != 0);
    put_entry(after + 2 * FSP_ENTRY_SIZE, swap_type, 0x55, p.add[1].start, p.add[1].end);
    /* any other byte, anywhere */
    after[3 * FSP_ENTRY_SIZE + 60] ^= 1; T(mp_entries_proven(before, after, 128, &p, root_type) != 0); after[3 * FSP_ENTRY_SIZE + 60] ^= 1;
    after[100 * FSP_ENTRY_SIZE + 3] = 1; T(mp_entries_proven(before, after, 128, &p, root_type) != 0); after[100 * FSP_ENTRY_SIZE + 3] = 0;
    /* a byte of the reused entry's name */
    after[2 * FSP_ENTRY_SIZE + 70] ^= 1; T(mp_entries_proven(before, after, 128, &p, root_type) == 0); after[2 * FSP_ENTRY_SIZE + 70] ^= 1;
    /* a new one elsewhere, of another type, or without its own GUID */
    after[1 * FSP_ENTRY_SIZE + 32] ^= 1; T(mp_entries_proven(before, after, 128, &p, root_type) != 0); after[1 * FSP_ENTRY_SIZE + 32] ^= 1;
    after[2 * FSP_ENTRY_SIZE + 0] ^= 1; T(mp_entries_proven(before, after, 128, &p, root_type) != 0); after[2 * FSP_ENTRY_SIZE + 0] ^= 1;
    memset(after + 2 * FSP_ENTRY_SIZE + 16, 0, 16); T(mp_entries_proven(before, after, 128, &p, root_type) != 0);
    memset(after + 2 * FSP_ENTRY_SIZE + 16, 0x55, 16);
    /* a new entry where nothing was planned */
    put_entry(after + 4 * FSP_ENTRY_SIZE, swap_type, 0x66, p.add[1].start, p.add[1].end); T(mp_entries_proven(before, after, 128, &p, root_type) != 0);
    memset(after + 4 * FSP_ENTRY_SIZE, 0, FSP_ENTRY_SIZE);
    T(mp_entries_proven(before, after, 128, &p, root_type) == 0);
    /* a deleted partition that was empty before isn't a deletion */
    memset(before + 2 * FSP_ENTRY_SIZE, 0, FSP_ENTRY_SIZE); T(mp_entries_proven(before, after, 128, &p, root_type) != 0);
    /* nonsense counts */
    T(mp_entries_proven(before, after, 0, &p, root_type) != 0);
    T(mp_entries_proven(before, after, 2, &p, root_type) != 0);       /* number 3 is outside 2 entries */
}

static void small(void) {
    FspGpt g;
    char tag[64];
    memset(&g, 0, sizeof g);
    for (int i = 0; i < 16; i++) g.guid[i] = (uint8_t)(i * 17);
    g.entries_crc = 0xdeadbeef;
    mp_table_tag(&g, tag, sizeof tag);
    T(!strcmp(tag, "00112233445566778899aabbccddeeff-deadbeef"));
    T(mp_home_fs_ok("ext4") && mp_home_fs_ok("xfs") && mp_home_fs_ok("btrfs") && !mp_home_fs_ok("ntfs") && !mp_home_fs_ok("vfat") && !mp_home_fs_ok(""));
    T(mp_fsck_pass("ext4") == 2 && mp_fsck_pass("btrfs") == 0 && mp_fsck_pass("xfs") == 0);
    T(mp_loader_name_ok("debian") && mp_loader_name_ok("Microsoft") && mp_loader_name_ok("a.b_c-d"));
    T(!mp_loader_name_ok("") && !mp_loader_name_ok(".") && !mp_loader_name_ok("..") && !mp_loader_name_ok("a b") && !mp_loader_name_ok("a\"b")
      && !mp_loader_name_ok("a/b") && !mp_loader_name_ok("\x1b[31m") && !mp_loader_name_ok("123456789012345678901234567890123"));
    T(fsp_mode("manual") == 2 && fsp_mode("Manual") < 0 && fsp_mode("manual ") < 0);
}

/* The #333 layout on Legacy BIOS: 1 bios_grub (1 MiB), 2 EFI (513 MiB, another system's, unused on BIOS),
 * 3 Zorin (40 GiB ext4), 4 and 5 data (8 GiB each), then free space to 128 GiB. */
static void setup_bios(void) {
    memset(&table, 0, sizeof table);
    table.lsec = 512;
    table.max_entries = 128;
    table.total = 128 * GIB;
    table.first = 34;
    table.last = 128 * GIB - 34;
    table.p[0] = (FspPart){ 1, MIB, 2 * MIB - 1, 0, 1 };
    table.p[1] = (FspPart){ 2, 2 * MIB, 515 * MIB - 1, 1, 0 };
    table.p[2] = (FspPart){ 3, 515 * MIB, 515 * MIB + 40 * GIB - 1, 0, 0 };
    table.p[3] = (FspPart){ 4, 515 * MIB + 40 * GIB, 515 * MIB + 48 * GIB - 1, 0, 0 };
    table.p[4] = (FspPart){ 5, 515 * MIB + 48 * GIB, 515 * MIB + 56 * GIB - 1, 0, 0 };
    table.n = 5;
    memset(&facts, 0, sizeof facts);
    facts.uefi = 0;
    facts.fs_avail = 1u << MP_FS_EXT4;
    facts.mbr = FSP_MBR_PROTECTIVE;
    facts.table_ok = 1;
    facts.table = &table;
    strcpy(facts.fstype[2], "vfat");
    strcpy(facts.fstype[3], "ext4");
    strcpy(facts.fstype[4], "ext4");
    strcpy(facts.fstype[5], "ext4");
}
static const uint64_t BFREE = 515 * MIB + 56 * GIB;

static void bios(void) {
#if FSP_CAN_BIOS
    static MpPlan p;
    char s[400];
    unsigned er[16];
    /* replace Zorin in place: sda3 becomes /, everything else (EF02, ESP, data) untouched */
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; p.swap_file = 4096;
    WHY(&facts, &p, NULL);
    T(p.slot[MP_BIOS].num == 1 && !p.slot[MP_BIOS].is_new && !p.slot[MP_BIOS].format && !p.slot[MP_ESP].num && !mp_changes_table(&p));
    T(mp_erased(&p, er, 16) == 1 && er[0] == 3);
    /* the ESP is left alone on BIOS: keeping, formatting or making one is refused */
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; p.part[MP_ESP] = 2; WHY(&facts, &p, "install.manual.espOnBios");
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; p.esp_format = 1; WHY(&facts, &p, "install.manual.espOnBios");
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3;
    snprintf(s, sizeof s, "esp:%llu:%llu", (unsigned long long)BFREE, (unsigned long long)(BFREE + 200 * MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.espOnBios");
    /* the bios_grub partition: never a data role, never named, never deleted without a new one */
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; p.part[MP_SWAP] = 1; WHY(&facts, &p, "install.manual.biosForData");
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; p.part[MP_BIOS] = 1; WHY(&facts, &p, "install.badPlan");
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; mp_parse_delete("1", &p); WHY(&facts, &p, "install.manual.noBiosBoot");
    /* none on the disk: one made in free space, exactly 1 MiB */
    setup_bios(); table.p[0] = table.p[4]; table.n = 4; plan(&p); p.part[MP_ROOT] = 3; WHY(&facts, &p, "install.manual.noBiosBoot");
    setup_bios(); table.p[0] = table.p[4]; table.n = 4; plan(&p); p.part[MP_ROOT] = 3;
    snprintf(s, sizeof s, "bios:%llu:%llu", (unsigned long long)BFREE, (unsigned long long)(BFREE + MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
    T(p.slot[MP_BIOS].is_new && p.slot[MP_BIOS].num == 1 && !p.slot[MP_BIOS].format && mp_changes_table(&p));
    { char buf[2048]; const char *argv[MP_ARGV_MAX];
      int n = mp_sgdisk_argv(&p, "/usr/sbin/sgdisk", "/dev/sda", "8304", buf, sizeof buf, argv);
      char want[64]; snprintf(want, sizeof want, "1:%llu:%llu", (unsigned long long)BFREE, (unsigned long long)(BFREE + MIB - 1));
      T(n == 8 && !strcmp(argv[1], "-n") && !strcmp(argv[2], want) && !strcmp(argv[4], "1:ef02") && !strcmp(argv[6], "1:biosboot")); }
    setup_bios(); table.p[0] = table.p[4]; table.n = 4; plan(&p); p.part[MP_ROOT] = 3;
    snprintf(s, sizeof s, "bios:%llu:%llu", (unsigned long long)BFREE, (unsigned long long)(BFREE + 2 * MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.biosBootSize");
    /* one on the disk and one more: two */
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3;
    snprintf(s, sizeof s, "bios:%llu:%llu", (unsigned long long)BFREE, (unsigned long long)(BFREE + MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.manyBiosBoot");
    /* the old one deleted and a new one made: one */
    setup_bios(); plan(&p); p.part[MP_ROOT] = 3; mp_parse_delete("1", &p);
    snprintf(s, sizeof s, "bios:%llu:%llu", (unsigned long long)BFREE, (unsigned long long)(BFREE + MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
    T(p.slot[MP_BIOS].is_new && p.slot[MP_BIOS].num == 1);   /* the deleted one's number: the lowest free */
    /* two on the disk already */
    setup_bios(); table.p[3].bios = 1; table.p[3].end = table.p[3].start + MIB - 1; plan(&p); p.part[MP_ROOT] = 3; WHY(&facts, &p, "install.manual.manyBiosBoot");
    /* sizes of an existing one */
    setup_bios(); table.p[0].end = table.p[0].start + 1023 - 1; plan(&p); p.part[MP_ROOT] = 3; WHY(&facts, &p, "install.manual.biosBootSmall");
    setup_bios(); table.p[0].end = table.p[0].start + 1024 - 1; plan(&p); p.part[MP_ROOT] = 3; WHY(&facts, &p, NULL);
    setup_bios(); table.p[0].end = table.p[0].start + 8 * MIB; plan(&p); p.part[MP_ROOT] = 3; WHY(&facts, &p, "install.manual.biosBootBig");
    /* a bios role on UEFI is refused */
    setup(); plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1;
    snprintf(s, sizeof s, "bios:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.biosOnUefi");
    /* on UEFI an EF02 partition stays usable as before (nothing changes there) */
    setup(); table.p[2].bios = 1; plan(&p); p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, NULL);
    /* the hand-made plan of contract.md example D: delete 3, new / + /boot + /var, reuse 4 as swap, keep 5 as /home */
    setup_bios(); plan(&p); mp_parse_delete("3", &p);
    snprintf(s, sizeof s, "root:%llu:%llu,boot:%llu:%llu,var:%llu:%llu",
             (unsigned long long)(515 * MIB), (unsigned long long)(515 * MIB + 20 * GIB - 1),
             (unsigned long long)(515 * MIB + 20 * GIB), (unsigned long long)(515 * MIB + 20 * GIB + 512 * MIB - 1),
             (unsigned long long)(515 * MIB + 21 * GIB), (unsigned long long)(515 * MIB + 25 * GIB - 1));
    T(mp_parse_create(s, &p) == 0 && mp_parse_fs("root:ext4,boot:ext4,var:ext4", &p) == 0);
    p.part[MP_SWAP] = 4; p.part[MP_HOME] = 5;
    WHY(&facts, &p, NULL);
    /* numbers: the lowest free, a deleted one included (contract §3): 3, then 6, 7 */
    T(p.slot[MP_ROOT].num == 3 && p.slot[MP_BOOT].num == 6 && p.slot[MP_VAR].num == 7 && p.slot[MP_SWAP].format && !p.slot[MP_HOME].format);
    T(p.slot[MP_BIOS].num == 1 && !p.slot[MP_ESP].num);
    { int n = mp_erased(&p, er, 16); T(n == 2 && er[0] == 3 && er[1] == 4); }
#endif
}

/* The closed mount-point list and the file systems. */
static void mounts(void) {
    static MpPlan p;
    char s[600];
    T(mp_role("boot") == MP_BOOT && mp_role("var") == MP_VAR && mp_role("varlib") == MP_VARLIB && mp_role("varlog") == MP_VARLOG
      && mp_role("srv") == MP_SRV && mp_role("opt") == MP_OPT && mp_role("bios") == MP_BIOS);
    T(mp_role("/var") < 0 && mp_role("tmp") < 0 && mp_role("usr") < 0 && mp_role("etc") < 0 && mp_role("var/lib") < 0);
    T(!strcmp(mp_role_mount(MP_ROOT), "/") && !strcmp(mp_role_mount(MP_VARLIB), "/var/lib") && !strcmp(mp_role_mount(MP_ESP), "/boot/efi")
      && !strcmp(mp_role_mount(MP_SWAP), "swap") && !strcmp(mp_role_mount(MP_BIOS), ""));
    T(mp_role_mounted(MP_VARLOG) && !mp_role_mounted(MP_SWAP) && !mp_role_mounted(MP_BIOS));
    /* fs: a closed list per role; swap, esp and bios never take one */
    plan(&p);
    T(mp_parse_fs("", &p) == 0 && p.fs_named == 0 && p.fs[MP_ROOT] == MP_FS_EXT4);
    T(mp_parse_fs("root:xfs,home:btrfs,varlib:ext4", &p) == 0 && p.fs[MP_ROOT] == MP_FS_XFS && p.fs[MP_HOME] == MP_FS_BTRFS && (p.fs_named & 1u << MP_VARLIB));
    const char *bad[] = { "root", "root:", "root:ntfs", "root:EXT4", "swap:ext4", "esp:ext4", "bios:ext4", "root:ext4,root:xfs", "root:ext4,",
                          ",root:ext4", "root:ext4;home:xfs", "tmp:ext4", "root:ext4 ", "verylongname:ext4", "root:verylongfs", NULL };
    for (int i = 0; bad[i]; i++) { T(mp_parse_fs(bad[i], &p) != 0); }
    /* template "Server" on UEFI: /, /var/log, /home, swap, rest /var/lib, all new in the free space */
    setup(); facts.fs_avail = 1u << MP_FS_EXT4; table.total = 400 * GIB; table.last = 400 * GIB - 34;
    plan(&p); p.part[MP_ESP] = 1;
    uint64_t a = FREE0;
    snprintf(s, sizeof s, "root:%llu:%llu,varlog:%llu:%llu,home:%llu:%llu,swap:%llu:%llu,varlib:%llu:%llu",
             (unsigned long long)a, (unsigned long long)(a + 30 * GIB - 1), (unsigned long long)(a + 30 * GIB), (unsigned long long)(a + 34 * GIB - 1),
             (unsigned long long)(a + 34 * GIB), (unsigned long long)(a + 100 * GIB - 1), (unsigned long long)(a + 100 * GIB), (unsigned long long)(a + 108 * GIB - 1),
             (unsigned long long)(a + 108 * GIB), (unsigned long long)(a + 300 * GIB - 1));
    T(mp_parse_create(s, &p) == 0 && p.nadd == 5);
    WHY(&facts, &p, NULL);
    T(p.slot[MP_VARLOG].format && p.slot[MP_VARLIB].format && p.slot[MP_ROOT].num == 2 && p.slot[MP_VARLOG].num == 5 && p.slot[MP_HOME].num == 6 && p.slot[MP_VARLIB].num == 8);
    /* xfs only when its mkfs is on the live system (this ISO: ext4 only) */
    T(mp_parse_fs("varlib:xfs", &p) == 0); WHY(&facts, &p, "install.manual.fsUnavailable");
    facts.fs_avail |= 1u << MP_FS_XFS; WHY(&facts, &p, NULL);
    /* /boot on xfs or btrfs (GRUB reads both: tests/bootfs_qemu.sh); a kept /home or a role not used takes no file system */
    facts.fs_avail = 1u << MP_FS_EXT4 | 1u << MP_FS_XFS | 1u << MP_FS_BTRFS;
    plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4; p.part[MP_BOOT] = 3; T(mp_parse_fs("boot:btrfs,root:xfs", &p) == 0); WHY(&facts, &p, NULL);
    T(p.fs[MP_BOOT] == MP_FS_BTRFS && p.fs[MP_ROOT] == MP_FS_XFS);
    facts.fs_avail = 1u << MP_FS_EXT4 | 1u << MP_FS_XFS;
    WHY(&facts, &p, "install.manual.fsUnavailable");
    plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4; T(mp_parse_fs("home:ext4", &p) == 0); WHY(&facts, &p, "install.badPlan");
    /* every mount point once: a role in create and as an existing partition is twice */
    plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4; p.part[MP_VAR] = 3;
    snprintf(s, sizeof s, "var:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 4 * GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.usedTwice");
    T(mp_parse_create("var:2048:4095,var:4096:8191", &p) != 0);
    /* minimum sizes */
    plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4;
    snprintf(s, sizeof s, "boot:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 256 * MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.partTooSmall");
    plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4;
    snprintf(s, sizeof s, "varlib:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + GIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, "install.manual.partTooSmall");
    plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4;
    snprintf(s, sizeof s, "srv:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + 512 * MIB - 1)); mp_parse_create(s, &p);
    WHY(&facts, &p, NULL);
    /* an existing data partition used as /var gets a new file system: it is erased */
    { unsigned er[8];
      plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4; p.part[MP_VAR] = 3; WHY(&facts, &p, NULL);
      int n = mp_erased(&p, er, 8); T(n == 2 && er[0] == 4 && er[1] == 3);
      /* a kept /home and a kept ESP are not */
      plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4; strcpy(facts.fstype[3], "ext4"); p.part[MP_HOME] = 3; WHY(&facts, &p, NULL);
      n = mp_erased(&p, er, 8); T(n == 1 && er[0] == 4); }
    /* new-partition argv: /var gets 8300 and its label */
    { char buf[2048]; const char *argv[MP_ARGV_MAX];
      plan(&p); p.part[MP_ESP] = 1; p.part[MP_ROOT] = 4;
      snprintf(s, sizeof s, "varlog:%llu:%llu", (unsigned long long)FREE0, (unsigned long long)(FREE0 + GIB - 1)); mp_parse_create(s, &p);
      WHY(&facts, &p, NULL);
      int n = mp_sgdisk_argv(&p, "/usr/sbin/sgdisk", "/dev/sda", "8304", buf, sizeof buf, argv);
      T(n == 8 && !strcmp(argv[4], "2:8300") && !strcmp(argv[6], "2:varlog")); }
}

/* A blank disk (0.8.10.1): no table and nothing on it (fp_blank), a new GPT with the whole disk free. */
static void blank_setup(uint64_t total, unsigned lsec) {
    setup();
    memset(&table, 0, sizeof table);
    table.lsec = lsec;
    table.total = total;
    table.max_entries = 128;
    T(fsp_new_gpt(lsec, total, &table.first, &table.last) == 0);
    facts.mbr = FSP_MBR_NONE;
    facts.blank = 1;
    memset(facts.fstype, 0, sizeof facts.fstype);
    facts.esp_fat = facts.esp_read = 0;
    facts.esp_free = 0;
}

static void blank(void) {
    static MpPlan p;
    uint64_t f, l;
    /* the geometry sgdisk -o writes (measured with sgdisk 1.0.10 on 512- and 4096-byte sectors) */
    T(fsp_new_gpt(512, 20971520, &f, &l) == 0 && f == 34 && l == 20971486);
    T(fsp_new_gpt(4096, 2621440, &f, &l) == 0 && f == 6 && l == 2621434);
    T(fsp_new_gpt(1024, 2621440, &f, &l) < 0 && fsp_new_gpt(512, 10, &f, &l) < 0 && fsp_new_gpt(512, FSP_MAX_TOTAL + 1, &f, &l) < 0);

    const uint64_t D = 40 * GIB;                 /* the VM's new 40 GB disk */
    /* UEFI: Separate /home's shape, ESP + / + swap + /home, all new */
    blank_setup(D, 512); T(mp_disk_why(&facts) == NULL);
    plan(&p);
    T(mp_parse_create("esp:2048:1050623,root:1050624:53479423,swap:53479424:57673727,home:57673728:83884031", &p) == 0);
    WHY(&facts, &p, NULL);
    T(p.new_table == 1 && p.slot[MP_ESP].num == 1 && p.slot[MP_ROOT].num == 2 && p.slot[MP_SWAP].num == 3 && p.slot[MP_HOME].num == 4);
    T(p.slot[MP_ESP].format && p.slot[MP_ROOT].format && p.slot[MP_HOME].format);
    { unsigned er[8]; T(mp_erased(&p, er, 8) == 0); }             /* nothing existing is erased: nothing to type */
    { static char buf[4096]; const char *argv[MP_ARGV_MAX];
      int n = mp_sgdisk_argv(&p, "/usr/sbin/sgdisk", "/dev/vdb", "8304", buf, sizeof buf, argv);
      T(n == 3 + 4 * 6 && !strcmp(argv[1], "-o") && !strcmp(argv[2], "-n") && !strcmp(argv[3], "1:2048:1050623") && !strcmp(argv[n - 1], "/dev/vdb") && !argv[n]); }
    /* the last MiB the usable area allows, and one sector past it */
    plan(&p); T(mp_parse_create("esp:2048:1050623,root:1050624:83884031", &p) == 0); WHY(&facts, &p, NULL);
    plan(&p); T(mp_parse_create("esp:2048:1050623,root:1050624:83886079", &p) == 0); WHY(&facts, &p, "install.manual.outside");
    /* an ESP is still required on UEFI; a bios_grub partition isn't allowed there */
    plan(&p); T(mp_parse_create("root:2048:20973567", &p) == 0); WHY(&facts, &p, "install.manual.noEsp");
    /* nothing to delete or reuse on a new table */
    plan(&p); T(mp_parse_create("esp:2048:1050623,root:1050624:20973567", &p) == 0); T(mp_parse_delete("1", &p) == 0); WHY(&facts, &p, "install.manual.noSuchPartition");
    plan(&p); T(mp_parse_create("root:1050624:20973567", &p) == 0); p.part[MP_ESP] = 1; WHY(&facts, &p, "install.manual.noSuchPartition");
    plan(&p); p.part[MP_ROOT] = 1; WHY(&facts, &p, "install.manual.noSuchPartition");
    /* blank is only believed with no table at all and an empty usable area */
    blank_setup(D, 512); facts.mbr = FSP_MBR_PROTECTIVE; T(mp_disk_why(&facts) && !strcmp(mp_disk_why(&facts), "install.manual.tableDamaged"));
    blank_setup(D, 512); facts.mbr = FSP_MBR_DOS; T(mp_disk_why(&facts) && !strcmp(mp_disk_why(&facts), "install.manual.tableDamaged"));
    blank_setup(D, 512); table.n = 1; table.p[0] = (FspPart){ 1, 2048, 4095, 0, 0 }; T(mp_disk_why(&facts) && !strcmp(mp_disk_why(&facts), "install.manual.tableDamaged"));
    blank_setup(D, 512); facts.table_ok = 0; T(mp_disk_why(&facts) && !strcmp(mp_disk_why(&facts), "install.manual.tableDamaged"));
    blank_setup(D, 512); facts.busy = 1; T(mp_disk_why(&facts) && !strcmp(mp_disk_why(&facts), "install.manual.busy"));
    /* new_table comes from the disk only: a plan that sets it on a GPT disk is reset by mp_decide */
    setup(); plan(&p); p.new_table = 1; p.part[MP_ROOT] = 4; p.part[MP_ESP] = 1; WHY(&facts, &p, NULL); T(p.new_table == 0);
    /* proof: every entry but the new ones empty, the new ones as planned */
    { static uint8_t before[128 * FSP_ENTRY_SIZE], after[128 * FSP_ENTRY_SIZE];
      static const uint8_t rt[16] = { 0xe3, 0xbc, 0x68, 0x4f, 0xcd, 0xe8, 0xb1, 0x4d, 0x96, 0xe7, 0xfb, 0xca, 0xf9, 0x84, 0xb7, 0x09 };
      static const uint8_t esp_t[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };
      blank_setup(D, 512); plan(&p); T(mp_parse_create("esp:2048:1050623,root:1050624:20973567", &p) == 0); WHY(&facts, &p, NULL);
      memset(before, 0, sizeof before); memset(after, 0, sizeof after);
      memcpy(after, esp_t, 16); memset(after + 16, 1, 16); for (int i = 0; i < 8; i++) { after[32 + i] = (uint8_t)(2048ull >> (8 * i)); after[40 + i] = (uint8_t)(1050623ull >> (8 * i)); }
      uint8_t *e2 = after + FSP_ENTRY_SIZE;
      memcpy(e2, rt, 16); memset(e2 + 16, 2, 16); for (int i = 0; i < 8; i++) { e2[32 + i] = (uint8_t)(1050624ull >> (8 * i)); e2[40 + i] = (uint8_t)(20973567ull >> (8 * i)); }
      T(mp_entries_proven(before, after, 128, &p, rt) == 0);
      after[5 * FSP_ENTRY_SIZE] = 1; T(mp_entries_proven(before, after, 128, &p, rt) != 0); after[5 * FSP_ENTRY_SIZE] = 0;   /* an entry nobody planned */
    }

#if FSP_CAN_BIOS
    /* Legacy BIOS: GPT + a new 1 MiB bios_grub, as an erase install makes; no ESP */
    blank_setup(D, 512); facts.uefi = 0; facts.boot_tool = 0; T(mp_disk_why(&facts) == NULL);
    plan(&p); T(mp_parse_create("bios:2048:4095,root:4096:62918655,swap:62918656:67112959", &p) == 0);
    WHY(&facts, &p, NULL);
    T(p.new_table && p.slot[MP_BIOS].num == 1 && p.slot[MP_ROOT].num == 2 && !p.slot[MP_BIOS].format);
    plan(&p); T(mp_parse_create("root:4096:62918655", &p) == 0); WHY(&facts, &p, "install.manual.noBiosBoot");
    plan(&p); T(mp_parse_create("esp:2048:1050623,bios:1050624:1052671,root:1052672:62918655", &p) == 0); WHY(&facts, &p, "install.manual.espOnBios");
#endif
    /* 4096-byte sectors: 1 MiB is 256 sectors, the usable area starts at 6 */
    blank_setup(10 * 262144ull, 4096); T(table.first == 6 && table.last == 10 * 262144ull - 6);
    plan(&p); T(mp_parse_create("esp:256:131327,root:131328:2490367", &p) == 0); WHY(&facts, &p, NULL);
}

int main(void) {
    bios();
    mounts();
    parse();
    disk();
    roles();
    geometry();
    argv_built();
    proof();
    small();
    blank();
    printf("manual-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
