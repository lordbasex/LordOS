/* manual.c — see manual.h. No I/O, nothing here can touch a disk. */
#include "manual.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const role_names[MP_ROLES] = { "root", "home", "swap", "esp", "boot", "var", "varlib", "varlog", "srv", "opt", "bios" };
static const char *const role_mounts[MP_ROLES] = { "/", "/home", "swap", "/boot/efi", "/boot", "/var", "/var/lib", "/var/log", "/srv", "/opt", "" };
/* sgdisk's codes and names of the new partitions; root's code is the architecture's (install.c) */
static const char *const role_codes[MP_ROLES] = { NULL, "8302", "8200", "ef00", "8300", "8300", "8300", "8300", "8300", "8300", "ef02" };
static const char *const role_labels[MP_ROLES] = { "LordOS", "home", "swap", "EFI", "boot", "var", "varlib", "varlog", "srv", "opt", "biosboot" };
static const char *const fs_names[MP_FS_COUNT] = { "ext4", "xfs", "btrfs" };
/* the same types as they lie on disk: Linux /home, Linux swap, EFI system, Linux file system */
static const uint8_t home_guid[16] = { 0xe1, 0xc7, 0x3a, 0x93, 0xb4, 0x2e, 0x13, 0x4f, 0xb8, 0x44, 0x0e, 0x14, 0xe2, 0xae, 0xf9, 0x15 };
static const uint8_t swap_guid[16] = { 0x6d, 0xfd, 0x57, 0x06, 0xab, 0xa4, 0xc4, 0x43, 0x84, 0xe5, 0x09, 0x33, 0xc8, 0x4b, 0x4f, 0x4f };
static const uint8_t esp_guid[16]  = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };
static const uint8_t data_guid[16] = { 0xaf, 0x3d, 0xc6, 0x0f, 0x83, 0x84, 0x72, 0x47, 0x8e, 0x79, 0x3d, 0x69, 0xd8, 0x47, 0x7d, 0xe4 };

static const uint8_t *role_guid(MpRole r, const uint8_t *root_type) {
    switch (r) {
    case MP_ROOT: return root_type;
    case MP_HOME: return home_guid;
    case MP_SWAP: return swap_guid;
    case MP_ESP:  return esp_guid;
    case MP_BIOS: return fsp_bios_guid;
    default:      return data_guid;
    }
}

const char *mp_role_mount(MpRole r) { return r < MP_ROLES ? role_mounts[r] : ""; }
int mp_role_mounted(MpRole r) { return r < MP_ROLES && r != MP_SWAP && r != MP_BIOS; }
const char *mp_fs_name(MpFs f) { return f < MP_FS_COUNT ? fs_names[f] : "?"; }

static uint64_t rd64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

int mp_role(const char *s) {
    for (int r = 0; r < MP_ROLES; r++) if (!strcmp(s, role_names[r])) return r;
    return -1;
}

const char *mp_role_name(MpRole r) { return r < MP_ROLES ? role_names[r] : "?"; }

/* A decimal number of at most `digits` digits, no sign, no spaces, no leading zero. */
static int number(const char *s, const char **end, int digits, uint64_t *out) {
    if (!isdigit((unsigned char)*s) || (s[0] == '0' && isdigit((unsigned char)s[1]))) return -1;
    char *e;
    errno = 0;
    unsigned long long v = strtoull(s, &e, 10);
    if (errno || e - s > digits) return -1;
    *out = v;
    *end = e;
    return 0;
}

int mp_parse_delete(const char *s, MpPlan *pl) {
    pl->ndel = 0;
    if (strlen(s) > MP_LIST_MAX) return -1;
    if (!*s) return 0;
    for (;;) {
        uint64_t n;
        if (number(s, &s, 3, &n) || n < 1 || n > FSP_MAX_PARTS) return -1;
        for (int i = 0; i < pl->ndel; i++) if (pl->del[i] == n) return -1;
        pl->del[pl->ndel++] = (unsigned)n;
        if (!*s) return 0;
        if (*s++ != ',' || pl->ndel >= FSP_MAX_PARTS) return -1;
    }
}

int mp_parse_create(const char *s, MpPlan *pl) {
    pl->nadd = 0;
    if (strlen(s) > MP_LIST_MAX) return -1;
    if (!*s) return 0;
    for (;;) {
        char name[8];
        size_t l = strcspn(s, ":");
        if (!s[l] || l >= sizeof name) return -1;
        memcpy(name, s, l);
        name[l] = 0;
        int r = mp_role(name);
        if (r < 0) return -1;
        for (int i = 0; i < pl->nadd; i++) if ((int)pl->add[i].role == r) return -1;
        uint64_t a, b;
        s += l + 1;
        if (number(s, &s, 19, &a) || *s++ != ':' || number(s, &s, 19, &b) || a > b || b > FSP_MAX_TOTAL) return -1;
        pl->add[pl->nadd].role = (MpRole)r;
        pl->add[pl->nadd].start = a;
        pl->add[pl->nadd].end = b;
        pl->add[pl->nadd].num = 0;
        pl->nadd++;
        if (!*s) return 0;
        if (*s++ != ',' || pl->nadd >= MP_ROLES) return -1;
    }
}

int mp_parse_fs(const char *s, MpPlan *pl) {
    pl->fs_named = 0;
    for (int r = 0; r < MP_ROLES; r++) pl->fs[r] = MP_FS_EXT4;
    if (strlen(s) > MP_LIST_MAX) return -1;
    if (!*s) return 0;
    for (;;) {
        char name[8], fs[8];
        size_t l = strcspn(s, ":");
        if (!s[l] || l >= sizeof name) return -1;
        memcpy(name, s, l);
        name[l] = 0;
        int r = mp_role(name);
        if (r < 0 || !mp_role_mounted((MpRole)r) || r == MP_ESP || (pl->fs_named & 1u << r)) return -1;
        s += l + 1;
        l = strcspn(s, ",");
        if (l >= sizeof fs) return -1;
        memcpy(fs, s, l);
        fs[l] = 0;
        int f = -1;
        for (int k = 0; k < MP_FS_COUNT; k++) if (!strcmp(fs, fs_names[k])) f = k;
        if (f < 0) return -1;
        pl->fs[r] = (MpFs)f;
        pl->fs_named |= 1u << r;
        s += l;
        if (!*s) return 0;
        if (*s++ != ',' || !*s) return -1;
    }
}

const char *mp_disk_why(const MpFacts *f) {
    if (!f->uefi && !FSP_CAN_BIOS) return "install.manual.needUefi";
    if (f->uefi && !f->boot_tool) return "install.manual.noBootTool";
    if (f->busy) return "install.manual.busy";
    if (f->table_why && !strcmp(f->table_why, "install.gpt.unreadable")) return f->table_why;
    /* a blank disk: a new GPT, with the whole disk as free space (fp_blank proved there is nothing on it) */
    if (f->blank) return f->mbr == FSP_MBR_NONE && f->table_ok && f->table && f->table->n == 0 ? NULL : "install.manual.tableDamaged";
    if (f->mbr == FSP_MBR_NONE) return "install.manual.notBlank";
    if (f->mbr == FSP_MBR_DOS) return "install.manual.mbr";
    if (f->mbr == FSP_MBR_HYBRID) return "install.manual.hybridMbr";
    if (f->mbr != FSP_MBR_PROTECTIVE) return "install.manual.noTable";
    if (!f->table_ok || !f->table) return f->table_why ? f->table_why : "install.manual.tableDamaged";
    return NULL;
}

static const FspPart *by_num(const FspTable *t, unsigned num) {
    for (int i = 0; i < t->n; i++) if (t->p[i].num == num) return &t->p[i];
    return NULL;
}

static int deleted(const MpPlan *pl, unsigned num) {
    for (int i = 0; i < pl->ndel; i++) if (pl->del[i] == num) return 1;
    return 0;
}

static int overlaps(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { return a <= d && c <= b; }

static uint64_t role_min(MpRole r) {
    switch (r) {
    case MP_ROOT:   return MP_ROOT_MIN;
    case MP_HOME:   return MP_HOME_MIN;
    case MP_SWAP:   return MP_SWAP_MIN;
    case MP_ESP:    return MP_ESP_NEW_MIN;
    case MP_BOOT:   return MP_BOOT_MIN;
    case MP_VAR: case MP_VARLIB: return MP_VAR_MIN;
    case MP_BIOS:   return FSP_BIOS_NEW;
    default:        return MP_SMALL_MIN;
    }
}

const char *mp_decide(const MpFacts *f, MpPlan *pl) {
    memset(pl->slot, 0, sizeof pl->slot);
    pl->new_table = 0;
    const char *why = mp_disk_why(f);
    if (why) return why;
    const FspTable *t = f->table;
    const int bios = !f->uefi;
    if (t->n < 0 || t->n > FSP_MAX_PARTS || (t->lsec != 512 && t->lsec != 4096) || t->first > t->last) return "install.manual.tableDamaged";
    if (pl->ndel < 0 || pl->ndel > FSP_MAX_PARTS || pl->nadd < 0 || pl->nadd > MP_ROLES) return "install.badPlan";
    if (pl->part[MP_BIOS]) return "install.badPlan";            /* the bios_grub partition is found here, never named */
    /* a new table holds only what the plan creates: nothing to delete or reuse (by_num finds nothing either) */
    if (f->blank && (pl->ndel || t->n)) return "install.manual.noSuchPartition";
    pl->new_table = f->blank != 0;

    for (int i = 0; i < pl->ndel; i++) if (!by_num(t, pl->del[i])) return "install.manual.noSuchPartition";

    /* existing partitions chosen for a role: there, kept in the table, one role each, of the right kind */
    for (int r = 0; r < MP_ROLES; r++) {
        unsigned n = pl->part[r];
        if (!n) continue;
        const FspPart *p = by_num(t, n);
        if (!p) return "install.manual.noSuchPartition";
        if (deleted(pl, n)) return "install.manual.deletedInUse";
        for (int q = 0; q < r; q++) if (pl->part[q] == n) return "install.manual.usedTwice";
        if (r == MP_ESP && !p->esp) return "install.manual.notEsp";
        if (r != MP_ESP && p->esp) return "install.manual.espForData";
        if (bios && p->bios) return "install.manual.biosForData";
        pl->slot[r].num = n;
        pl->slot[r].start = p->start;
        pl->slot[r].end = p->end;
    }
    for (int i = 0; i < pl->nadd; i++) {
        MpRole r = pl->add[i].role;
        if (r >= MP_ROLES) return "install.badPlan";
        if (pl->part[r] || pl->slot[r].is_new) return "install.manual.usedTwice";
        pl->slot[r].is_new = 1;
        pl->slot[r].start = pl->add[i].start;
        pl->slot[r].end = pl->add[i].end;
    }
    if (!pl->slot[MP_ROOT].num && !pl->slot[MP_ROOT].is_new) return "install.manual.noRoot";
    if (bios) {
        /* Legacy BIOS: the EFI partition is left alone (not mounted, not formatted, not made) */
        if (pl->part[MP_ESP] || pl->slot[MP_ESP].is_new || pl->esp_format) return "install.manual.espOnBios";
        /* exactly one bios_grub partition once the plan is carried out */
        int kept = 0;
        const FspPart *kb = NULL;
        for (int k = 0; k < t->n; k++) if (t->p[k].bios && !deleted(pl, t->p[k].num)) { kept++; kb = &t->p[k]; }
        int total = kept + (pl->slot[MP_BIOS].is_new ? 1 : 0);
        if (!total) return "install.manual.noBiosBoot";
        if (total > 1) return "install.manual.manyBiosBoot";
        if (kb) {
            uint64_t b = (kb->end - kb->start + 1) * t->lsec;
            if (b < FSP_BIOS_MIN) return "install.manual.biosBootSmall";
            if (b > FSP_BIOS_MAX) return "install.manual.biosBootBig";
            pl->slot[MP_BIOS].num = kb->num;
            pl->slot[MP_BIOS].start = kb->start;
            pl->slot[MP_BIOS].end = kb->end;
        }
    } else {
        if (pl->slot[MP_BIOS].is_new) return "install.manual.biosOnUefi";
        if (!pl->slot[MP_ESP].num && !pl->slot[MP_ESP].is_new) return "install.manual.noEsp";
    }
    if ((pl->slot[MP_SWAP].num || pl->slot[MP_SWAP].is_new) && pl->swap_file > 0) return "install.manual.twoSwaps";

    /* the new partitions: aligned, inside the usable area, over nothing that stays or is also new */
    uint64_t align = FSP_ALIGN_BYTES / t->lsec;
    for (int i = 0; i < pl->nadd; i++) {
        uint64_t s = pl->add[i].start, e = pl->add[i].end;
        if (s % align || (e + 1) % align) return "install.manual.notAligned";
        if (s < t->first || e > t->last || s > e) return "install.manual.outside";
        for (int k = 0; k < t->n; k++)
            if (!deleted(pl, t->p[k].num) && overlaps(s, e, t->p[k].start, t->p[k].end)) return "install.manual.overlap";
        for (int j = 0; j < i; j++) if (overlaps(s, e, pl->add[j].start, pl->add[j].end)) return "install.manual.overlap";
    }
    /* their numbers: the lowest free one (contract §3), a deleted partition's number included; the proof
     * afterwards tells that new entry from the old one by its place, its type and its own new GUID */
    unsigned next = 1;
    for (int i = 0; i < pl->nadd; i++) {
        while (next <= t->max_entries && next <= FSP_MAX_PARTS && by_num(t, next) && !deleted(pl, next)) next++;
        if (next > t->max_entries || next > FSP_MAX_PARTS) return "install.manual.tableFull";
        pl->add[i].num = next;
        pl->slot[pl->add[i].role].num = next;
        next++;
    }

    /* sizes */
    uint64_t sz[MP_ROLES];
    for (int r = 0; r < MP_ROLES; r++) sz[r] = pl->slot[r].num ? (pl->slot[r].end - pl->slot[r].start + 1) * t->lsec : 0;
    if (sz[MP_ROOT] < MP_ROOT_MIN) return "install.manual.rootTooSmall";
    if (pl->slot[MP_HOME].is_new && sz[MP_HOME] < MP_HOME_MIN) return "install.manual.homeTooSmall";
    if (pl->slot[MP_SWAP].num && (sz[MP_SWAP] < MP_SWAP_MIN || sz[MP_SWAP] > MP_SWAP_MAX)) return "install.manual.swapSize";
    if (pl->slot[MP_ESP].is_new && sz[MP_ESP] < MP_ESP_NEW_MIN) return "install.manual.espTooSmall";
    if (pl->slot[MP_BIOS].is_new && sz[MP_BIOS] != FSP_BIOS_NEW) return "install.manual.biosBootSize";
    for (int r = MP_BOOT; r <= MP_OPT; r++) if (pl->slot[r].num && sz[r] < role_min((MpRole)r)) return "install.manual.partTooSmall";

    /* what gets a new file system: everything but a kept /home or EFI partition, and never bios_grub */
    for (int r = 0; r < MP_ROLES; r++) pl->slot[r].format = pl->slot[r].num != 0;
    pl->slot[MP_HOME].format = pl->slot[MP_HOME].num && (pl->slot[MP_HOME].is_new || pl->home_format);
    pl->slot[MP_ESP].format = pl->slot[MP_ESP].is_new || pl->esp_format;
    pl->slot[MP_BIOS].format = 0;
    if (!pl->slot[MP_ESP].is_new && pl->esp_format && sz[MP_ESP] < MP_ESP_FMT_MIN) return "install.manual.espTooSmall";

    /* file systems: only for a role that gets one, only those whose tools are here. /boot may be any of
     * them: GRUB 2.12 reads ext4, xfs and plain btrfs on BIOS and UEFI (tests/bootfs_qemu.sh boots each) */
    for (int r = 0; r < MP_ROLES; r++) {
        if (!(pl->fs_named & 1u << r)) { if (pl->fs[r] != MP_FS_EXT4) return "install.badPlan"; continue; }
        if (!mp_role_mounted((MpRole)r) || r == MP_ESP || !pl->slot[r].format) return "install.badPlan";
        if (pl->fs[r] >= MP_FS_COUNT) return "install.badPlan";
        if (pl->fs[r] != MP_FS_EXT4 && !(f->fs_avail & 1u << pl->fs[r])) return "install.manual.fsUnavailable";
    }

    if (pl->slot[MP_HOME].num && !pl->slot[MP_HOME].format && !mp_home_fs_ok(f->fstype[pl->slot[MP_HOME].num])) return "install.manual.homeUnknownFs";
    if (!bios && !pl->slot[MP_ESP].format) {
        if (!f->esp_fat) return "install.manual.espNotFat";
        if (!f->esp_read) return "install.manual.espUnreadable";
        if (f->esp_free < FSP_ESP_MIN_FREE) return "install.manual.espFull";
    }
    return NULL;
}

int mp_erased(const MpPlan *pl, unsigned *out, int max) {
    int n = 0;
    for (int i = 0; i < pl->ndel && n < max; i++) out[n++] = pl->del[i];
    for (int r = 0; r < MP_ROLES && n < max; r++)
        if (pl->slot[r].num && !pl->slot[r].is_new && pl->slot[r].format) out[n++] = pl->slot[r].num;
    return n;
}

int mp_changes_table(const MpPlan *pl) { return pl->ndel > 0 || pl->nadd > 0; }

int mp_sgdisk_argv(const MpPlan *pl, const char *sgdisk, const char *dev, const char *root_code,
                   char *buf, size_t n, const char *argv[MP_ARGV_MAX]) {
    int c = 0;
    size_t used = 0;
#define PUT(...) do { \
        if (c >= MP_ARGV_MAX - 2 || used >= n) return -1; \
        int w_ = snprintf(buf + used, n - used, __VA_ARGS__); \
        if (w_ < 0 || (size_t)w_ >= n - used) return -1; \
        argv[c++] = buf + used; used += (size_t)w_ + 1; \
    } while (0)
    PUT("%s", sgdisk);
    if (pl->new_table) { if (pl->ndel) return -1; PUT("-o"); }
    for (int i = 0; i < pl->ndel; i++) { PUT("-d"); PUT("%u", pl->del[i]); }
    for (int i = 0; i < pl->nadd; i++) {
        MpRole r = pl->add[i].role;
        unsigned k = pl->add[i].num;
        if (!k || r >= MP_ROLES) return -1;
        PUT("-n"); PUT("%u:%llu:%llu", k, (unsigned long long)pl->add[i].start, (unsigned long long)pl->add[i].end);
        PUT("-t"); PUT("%u:%s", k, r == MP_ROOT ? root_code : role_codes[r]);
        PUT("-c"); PUT("%u:%s", k, role_labels[r]);
    }
    PUT("%s", dev);
#undef PUT
    argv[c] = NULL;
    return c;
}

int mp_entries_proven(const uint8_t *before, const uint8_t *after, uint32_t count, const MpPlan *pl,
                      const uint8_t *root_type) {
    static const uint8_t empty[FSP_ENTRY_SIZE];
    if (!count || count > FSP_MAX_PARTS) return -1;
    for (int i = 0; i < pl->ndel; i++) if (pl->del[i] < 1 || pl->del[i] > count) return -1;
    for (int i = 0; i < pl->nadd; i++) if (pl->add[i].num < 1 || pl->add[i].num > count) return -1;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *a = before + (size_t)i * FSP_ENTRY_SIZE, *b = after + (size_t)i * FSP_ENTRY_SIZE;
        unsigned num = i + 1;
        int k = -1;
        for (int j = 0; j < pl->nadd; j++) if (pl->add[j].num == num) k = j;
        if (k >= 0) {
            MpRole r = pl->add[k].role;
            const uint8_t *type = role_guid(r, root_type);
            /* an empty entry before, or the deleted partition's whose number it takes (then a new GUID) */
            if (deleted(pl, num) ? !memcmp(a, empty, 16) || !memcmp(a + 16, b + 16, 16) : !!memcmp(a, empty, FSP_ENTRY_SIZE)) return -1;
            if (memcmp(b, type, 16) || rd64(b + 32) != pl->add[k].start || rd64(b + 40) != pl->add[k].end) return -1;
            if (!memcmp(b + 16, empty, 16)) return -1;          /* a partition without its own GUID */
        } else if (deleted(pl, num)) {
            if (!memcmp(a, empty, 16) || memcmp(b, empty, FSP_ENTRY_SIZE)) return -1;
        } else if (memcmp(a, b, FSP_ENTRY_SIZE)) return -1;
    }
    return 0;
}

void mp_table_tag(const FspGpt *g, char *out, size_t n) {
    char hex[33];
    for (int i = 0; i < 16; i++) snprintf(hex + i * 2, 3, "%02x", g->guid[i]);
    snprintf(out, n, "%s-%08x", hex, (unsigned)g->entries_crc);
}

int mp_home_fs_ok(const char *s) {
    return !strcmp(s, "ext4") || !strcmp(s, "ext3") || !strcmp(s, "ext2") || !strcmp(s, "xfs") || !strcmp(s, "btrfs");
}

int mp_fsck_pass(const char *s) { return !strncmp(s, "ext", 3) ? 2 : 0; }

int mp_loader_name_ok(const char *s) {
    size_t n = strlen(s);
    if (!n || n > 32 || s[0] == '.') return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr("._-", *s)) return 0;
    return 1;
}
