/* resize.c — the pure decisions of Disks' partition resize (resize.h; tests/resize_test.c). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "resize.h"
#include "disk.h"

#include <ctype.h>
#include <inttypes.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void wr64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static uint64_t align_down(uint64_t v) { return v & ~(RZ_ALIGN - 1); }
static uint64_t align_up(uint64_t v) { return v > UINT64_MAX - RZ_ALIGN ? 0 : align_down(v + RZ_ALIGN - 1); }

int rz_fs_kind(const char *fs) {
    if (!fs) return RZ_FS_NONE;
    if (!strcmp(fs, "ntfs")) return RZ_FS_NTFS;
    if (!strcmp(fs, "ext2") || !strcmp(fs, "ext3") || !strcmp(fs, "ext4")) return RZ_FS_EXT;
    if (!strcmp(fs, "btrfs")) return RZ_FS_BTRFS;
    if (!strcmp(fs, "xfs")) return RZ_FS_XFS;
    return RZ_FS_NONE;
}

static const char *refuse(RzLimits *l, const RzFacts *f, const char *why) {
    l->refuse = why;
    l->min = l->max = f->size;
    l->can_shrink = l->can_grow = 0;
    return why;
}

const char *rz_decide(const RzFacts *f, RzLimits *l) {
    memset(l, 0, sizeof *l);
    /* BitLocker first, on any table: its explanation is the one the person needs */
    if (f->bitlocker) return refuse(l, f, "disk.resize.bitlocker");
    if (f->table == FSP_MBR_HYBRID) return refuse(l, f, "disk.resize.hybridMbr");
    if (f->table != FSP_MBR_PROTECTIVE) return refuse(l, f, "disk.resize.notGpt");
    if (!f->table_ok) return refuse(l, f, "disk.resize.tableDamaged");
    if (f->reserved || f->use == DISK_USE_RESERVED) return refuse(l, f, "disk.resize.reservedEntry");
    if (f->use == DISK_USE_MOUNTED) return refuse(l, f, "disk.alreadyMounted");
    if (f->use != DISK_USE_FREE || f->busy) return refuse(l, f, "disk.partInUse");
    int k = rz_fs_kind(f->fs);
    if (k == RZ_FS_NONE) return refuse(l, f, "disk.resize.fsUnsupported");
    if (f->tool_missing) return refuse(l, f, "disk.missingTool");
    if (k == RZ_FS_NTFS) {
        if (f->ntfs_hib < 0 || f->ntfs_dirty < 0) return refuse(l, f, "disk.resize.ntfsUnchecked");
        if (f->ntfs_hib) return refuse(l, f, "disk.resize.hibernated");
        if (f->ntfs_dirty) return refuse(l, f, "disk.resize.ntfsDirty");
    }
    if (k == RZ_FS_EXT && (f->ext_fsck < 0 || f->ext_fsck >= 4)) return refuse(l, f, "disk.resize.extNeedsFsck");
    if (k == RZ_FS_BTRFS && f->btrfs_devices != 1) return refuse(l, f, "disk.resize.multiDevice");
    if (!f->size || f->start > UINT64_MAX - f->size || f->limit < f->start + f->size) return refuse(l, f, "disk.resize.tableDamaged");
    if (k != RZ_FS_XFS && !f->tool_min) return refuse(l, f, "disk.resize.minUnknown");

    l->max = align_down(f->limit) > f->start ? align_down(f->limit) - f->start : 0;
    if (l->max < f->size) l->max = f->size;
    l->can_grow = l->max >= f->size + RZ_ALIGN;
    if (!l->can_grow) l->max = f->size;

    l->min = f->size;
    if (k != RZ_FS_XFS) {
        uint64_t need = f->tool_min > UINT64_MAX / 2 ? UINT64_MAX / 2 : f->tool_min;
        need += need * RZ_MARGIN_PCT / 100;
        if (need < RZ_MIN_BYTES) need = RZ_MIN_BYTES;
        uint64_t end = f->start > UINT64_MAX - need ? 0 : align_up(f->start + need);
        if (end && end - f->start + RZ_ALIGN <= f->size) {
            l->min = end - f->start;
            l->can_shrink = 1;
        }
    }
    return NULL;
}

const char *rz_check_size(const RzLimits *l, uint64_t start, uint64_t size, uint64_t want) {
    if (l->refuse) return l->refuse;
    if (want == size) return "disk.resize.sameSize";
    if (want < size && (!l->can_shrink || want < l->min)) return "disk.resize.tooSmall";
    if (want > size && (!l->can_grow || want > l->max)) return "disk.resize.tooLarge";
    if (want != l->max && (start + want) % RZ_ALIGN) return "disk.resize.notAligned";
    return NULL;
}

/* ---- tool output ---- */

static uint64_t number_after(const char *text, const char *head) {
    const char *p = text ? strstr(text, head) : NULL;
    if (!p) return 0;
    p += strlen(head);
    while (*p == ' ') p++;
    if (!isdigit((unsigned char)*p)) return 0;
    char *e;
    unsigned long long v = strtoull(p, &e, 10);
    if (e - p > 19) return 0;
    return (uint64_t)v;
}

uint64_t rz_ntfs_min(const char *text) {
    const char *p = text ? strstr(text, "You might resize at ") : NULL;
    if (!p) return 0;
    uint64_t v = number_after(p, "You might resize at ");
    const char *e = p + strlen("You might resize at ");
    while (isdigit((unsigned char)*e)) e++;
    return strncmp(e, " bytes", 6) ? 0 : v;
}

uint64_t rz_ext_min_blocks(const char *text) { return number_after(text, "Estimated minimum size of the filesystem:"); }

int rz_ext_super(const uint8_t *sb, size_t n, RzExt *e) {
    memset(e, 0, sizeof *e);
    if (n < 1024 || rd16(sb + 56) != 0xef53) return -1;
    uint32_t log = rd32(sb + 24);
    if (log > 6) return -1;
    e->block = 1024u << log;
    e->blocks = rd32(sb + 4);
    e->free_blocks = rd32(sb + 12);
    if (rd32(sb + 0x60) & 0x80) {                  /* INCOMPAT_64BIT */
        e->blocks |= (uint64_t)rd32(sb + 0x150) << 32;
        e->free_blocks |= (uint64_t)rd32(sb + 0x158) << 32;
    }
    if (!e->blocks || e->free_blocks > e->blocks) return -1;
    return 0;
}

int rz_ntfs_boot(const uint8_t *b, size_t n, uint64_t *bytes) {
    *bytes = 0;
    if (n < 512 || memcmp(b + 3, "NTFS    ", 8) || b[510] != 0x55 || b[511] != 0xaa) return -1;
    unsigned bps = rd16(b + 11);
    if (bps < 256 || bps > 4096 || (bps & (bps - 1))) return -1;
    uint64_t sectors = rd64(b + 0x28);
    if (!sectors || sectors > (UINT64_MAX / bps) - 1) return -1;
    *bytes = (sectors + 1) * bps;           /* + the backup boot sector right after the volume */
    return 0;
}

/* ---- GPT ---- */

void rz_tag(const FspGpt *g, char *out, size_t n) {
    char hex[33];
    for (int i = 0; i < 16; i++) snprintf(hex + i * 2, 3, "%02x", g->guid[i]);
    snprintf(out, n, "%s-%08x", hex, (unsigned)g->entries_crc);
}

static const uint8_t zero16[16];

static int entry_used(const uint8_t *e) { return memcmp(e, zero16, 16) != 0; }

uint64_t rz_gpt_limit(const FpSnap *s, unsigned idx) {
    if (!s->ok || idx >= s->g1.count) return 0;
    const uint8_t *me = s->ent1 + (size_t)idx * FSP_ENTRY_SIZE;
    if (!entry_used(me)) return 0;
    uint64_t start = rd64(me + 32), end = rd64(me + 40);
    if (start > end || start < s->g1.first || end > s->g1.last) return 0;
    uint64_t limit = s->g1.last;
    for (uint32_t j = 0; j < s->g1.count; j++) {
        if (j == idx) continue;
        const uint8_t *e = s->ent1 + (size_t)j * FSP_ENTRY_SIZE;
        if (!entry_used(e)) continue;
        uint64_t a = rd64(e + 32), b = rd64(e + 40);
        if (a > b) return 0;
        if (a <= end && b >= start) return 0;          /* overlaps: not to be believed */
        if (a > end && a - 1 < limit) limit = a - 1;
    }
    return limit;
}

static void header_crc(uint8_t *h) {
    uint32_t hsize = rd32(h + 12);
    wr32(h + 16, 0);
    wr32(h + 16, fsp_crc32(h, hsize));
}

int rz_gpt_set_end(FpSnap *s, unsigned idx, uint64_t end) {
    if (!s->ok || idx >= s->g1.count || s->g1.count != s->g2.count) return -1;
    uint32_t h1 = rd32(s->hdr1 + 12), h2 = rd32(s->hdr2 + 12);
    if (h1 < 92 || h1 > s->lsec || h2 < 92 || h2 > s->lsec) return -1;
    uint8_t *e1 = s->ent1 + (size_t)idx * FSP_ENTRY_SIZE, *e2 = s->ent2 + (size_t)idx * FSP_ENTRY_SIZE;
    uint64_t limit = rz_gpt_limit(s, idx);
    if (!limit || end < rd64(e1 + 32) || end > limit) return -1;
    wr64(e1 + 40, end);
    wr64(e2 + 40, end);
    uint32_t crc = fsp_crc32(s->ent1, (size_t)s->g1.count * FSP_ENTRY_SIZE);
    wr32(s->hdr1 + 88, crc);
    wr32(s->hdr2 + 88, crc);
    header_crc(s->hdr1);
    header_crc(s->hdr2);
    s->g1.entries_crc = s->g2.entries_crc = crc;
    return 0;
}

int rz_table_writes(const FpSnap *s, unsigned idx, uint64_t end, char out[2][RZ_WRITE_LINE]) {
    if (!s->ok || idx >= s->g1.count || s->g1.count != s->g2.count) return 0;
    const uint8_t *e1 = s->ent1 + (size_t)idx * FSP_ENTRY_SIZE;
    uint64_t limit = rz_gpt_limit(s, idx), start = rd64(e1 + 32), from = rd64(e1 + 40);
    if (!limit || end < start || end > limit) return 0;
    snprintf(out[0], RZ_WRITE_LINE, "{\"op\":\"gpt\",\"entry\":%u,\"copy\":\"backup\",\"from\":%" PRIu64 ",\"to\":%" PRIu64
             ",\"entriesLba\":%" PRIu64 ",\"headerLba\":%" PRIu64 "}", idx + 1, from, end, (uint64_t)s->g2.entries_lba, s->total - 1);
    snprintf(out[1], RZ_WRITE_LINE, "{\"op\":\"gpt\",\"entry\":%u,\"copy\":\"primary\",\"from\":%" PRIu64 ",\"to\":%" PRIu64
             ",\"entriesLba\":%" PRIu64 ",\"headerLba\":1}", idx + 1, from, end, (uint64_t)s->g1.entries_lba);
    return 2;
}

/* Every byte the same but [a,b) and [c,d). */
static int same_except(const uint8_t *x, const uint8_t *y, size_t n, size_t a, size_t b, size_t c, size_t d) {
    for (size_t i = 0; i < n; i++) {
        if ((i >= a && i < b) || (i >= c && i < d)) continue;
        if (x[i] != y[i]) return 0;
    }
    return 1;
}

int rz_gpt_proven(const FpSnap *a, const FpSnap *b, unsigned idx, uint64_t end) {
    if (!a->ok || !b->ok || a->lsec != b->lsec || a->total != b->total) return -1;
    if (memcmp(a->mbr, b->mbr, sizeof a->mbr)) return -1;
    FspGpt g1, g2;
    if (fsp_gpt_header(b->hdr1, b->lsec, b->total, 0, &g1) || fsp_gpt_header(b->hdr2, b->lsec, b->total, 1, &g2)) return -1;
    if (g1.count != a->g1.count || g2.count != a->g2.count || idx >= g1.count) return -1;
    size_t bytes = (size_t)g1.count * FSP_ENTRY_SIZE;
    if (fsp_gpt_pair(&g1, &g2, b->ent1, b->ent2)) return -1;
    if (!fsp_header_kept(&a->g1, &g1) || !fsp_header_kept(&a->g2, &g2)) return -1;
    /* headers: only their own CRC (16..19) and the entries CRC (88..91) */
    if (!same_except(a->hdr1, b->hdr1, a->lsec, 16, 20, 88, 92) || !same_except(a->hdr2, b->hdr2, a->lsec, 16, 20, 88, 92)) return -1;
    size_t off = (size_t)idx * FSP_ENTRY_SIZE + 40;
    if (!same_except(a->ent1, b->ent1, bytes, off, off + 8, 0, 0) || !same_except(a->ent2, b->ent2, bytes, off, off + 8, 0, 0)) return -1;
    if (rd64(b->ent1 + off) != end || rd64(b->ent2 + off) != end) return -1;
    return 0;
}

size_t rz_backup_file(const FpSnap *s, uint8_t *out, size_t cap) {
    if (!s->ok || s->lsec < 512 || !s->g1.count || s->g1.count > FSP_MAX_PARTS) return 0;
    size_t n = 3 * 512 + (size_t)s->g1.count * FSP_ENTRY_SIZE;
    if (n > cap) return 0;
    memcpy(out, s->mbr, 512);
    memcpy(out + 512, s->hdr1, 512);
    memcpy(out + 1024, s->hdr2, 512);
    memcpy(out + 1536, s->ent1, (size_t)s->g1.count * FSP_ENTRY_SIZE);
    return n;
}

/* ---- power ---- */

static int read_small(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "re");
    if (!f) return -1;
    char *ok = fgets(out, (int)n, f);
    fclose(f);
    if (!ok) return -1;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

void rz_power_read(const char *root, int *battery, int *pct) {
    *battery = 0;
    *pct = -1;
    char dir[512];
    snprintf(dir, sizeof dir, "%s/sys/class/power_supply", root ? root : "");
    DIR *d = opendir(dir);
    if (!d) return;
    int discharging = 0, mains = 0, low = -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1024], v[64], sc[32];
        snprintf(p, sizeof p, "%s/%s/type", dir, e->d_name);
        if (read_small(p, v, sizeof v)) continue;
        snprintf(p, sizeof p, "%s/%s/scope", dir, e->d_name);
        if (!read_small(p, sc, sizeof sc) && !strcmp(sc, "Device")) continue;
        if (!strcmp(v, "Battery")) {
            snprintf(p, sizeof p, "%s/%s/status", dir, e->d_name);
            if (!read_small(p, v, sizeof v) && !strcmp(v, "Discharging")) discharging = 1;
            snprintf(p, sizeof p, "%s/%s/capacity", dir, e->d_name);
            if (!read_small(p, v, sizeof v) && isdigit((unsigned char)v[0])) {
                int c = atoi(v);
                if (c > 100) c = 100;
                if (low < 0 || c < low) low = c;            /* two batteries: the weaker one decides */
            }
        } else if (!strcmp(v, "Mains") || !strcmp(v, "USB") || !strcmp(v, "USB_C")) {
            snprintf(p, sizeof p, "%s/%s/online", dir, e->d_name);
            if (!read_small(p, v, sizeof v) && !strcmp(v, "1")) mains = 1;
        }
    }
    closedir(d);
    *battery = discharging && !mains;
    *pct = low;
}

const char *rz_power_check(int battery, int pct) {
    return battery && (pct < 0 || pct < RZ_BATTERY_MIN) ? "disk.resize.battery" : NULL;
}
