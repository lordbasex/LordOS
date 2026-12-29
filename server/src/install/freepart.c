/* freepart.c — the disk side of "install in free space" (docs/ISO.md, "Installing to disk").
 *
 * Reads the first sector and both GPT copies itself, asks sgdisk to verify and print, and believes
 * a disk only when all of that agrees: freespace.c decides. The only write to the table is one
 * `sgdisk -n N:start:end`; before it the table is saved with `sgdisk --backup`, and afterwards the
 * raw entries are compared with the ones read before. Every program has a fixed path. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "freepart.h"
#include "../admin.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define SGDISK     "/usr/sbin/sgdisk"
#define EFIBOOTMGR "/usr/bin/efibootmgr"
#define RUNDIR     "/run/lordos-install"
#define ESP_PROBE  RUNDIR "/esp-probe"
#define TEXT_MAX   32768

/* The architecture's Linux root type, as sgdisk's code and as it lies on disk. */
#if defined(__x86_64__)
#define ROOT_CODE "8304"
const uint8_t fp_root_type[16] = { 0xe3, 0xbc, 0x68, 0x4f, 0xcd, 0xe8, 0xb1, 0x4d, 0x96, 0xe7, 0xfb, 0xca, 0xf9, 0x84, 0xb7, 0x09 };
#elif defined(__aarch64__)
#define ROOT_CODE "8305"
const uint8_t fp_root_type[16] = { 0x45, 0xb0, 0x21, 0xb9, 0xf0, 0x1d, 0xc3, 0x41, 0xaf, 0x44, 0x4c, 0x6f, 0x28, 0x0d, 0x3f, 0xae };
#else
#error "the disk installer knows x86-64 and arm64"
#endif
const char fp_root_code[] = ROOT_CODE;

#ifdef FP_TEST
int fp_test_uefi, fp_test_fail;
#endif

int fp_sys_ull(const char *path, unsigned long long *out) {
    char v[64] = "";
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char *ok = fgets(v, sizeof v, f);
    fclose(f);
    if (!ok || !isdigit((unsigned char)v[0])) return -1;
    *out = strtoull(v, NULL, 10);
    return 0;
}

static int read_at(int fd, void *buf, size_t n, uint64_t off) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = pread(fd, (char *)buf + got, n - got, (off_t)(off + got));
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    return 0;
}

/* Reads the boot structures. Sets s->ok only when both GPT copies are sound and agree; the first
 * sector is always read if the disk can be read at all. Returns -1 if it can't. */
int fp_snapshot(const char *disk, FpSnap *s) {
    char p[128], dev[48];
    unsigned long long v, sectors512;
    memset(s, 0, sizeof *s);
    snprintf(p, sizeof p, "/sys/block/%s/queue/logical_block_size", disk);
    if (fp_sys_ull(p, &v) || (v != 512 && v != 4096)) return -1;
    s->lsec = (unsigned)v;
    snprintf(p, sizeof p, "/sys/block/%s/size", disk);
    if (fp_sys_ull(p, &sectors512) || !sectors512) return -1;
    s->total = sectors512 / (s->lsec / 512);
    snprintf(dev, sizeof dev, "/dev/%s", disk);
    int fd = open(dev, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    int r = -1;
    if (read_at(fd, s->mbr, sizeof s->mbr, 0)) goto out;
    r = 0;
    int ok1 = !read_at(fd, s->hdr1, s->lsec, s->lsec) && !fsp_gpt_header(s->hdr1, s->lsec, s->total, 0, &s->g1);
    int ok2 = !read_at(fd, s->hdr2, s->lsec, (s->total - 1) * s->lsec) && !fsp_gpt_header(s->hdr2, s->lsec, s->total, 1, &s->g2);
    s->why = fsp_gpt_why(s->hdr1, s->lsec, s->total, ok1, ok2);
    if (!ok1 || !ok2) goto out;
    size_t bytes = (size_t)s->g1.count * FSP_ENTRY_SIZE;
    if (s->g2.count != s->g1.count) goto out;
    if (read_at(fd, s->ent1, bytes, s->g1.entries_lba * s->lsec) || read_at(fd, s->ent2, bytes, s->g2.entries_lba * s->lsec)) goto out;
    if (fsp_gpt_pair(&s->g1, &s->g2, s->ent1, s->ent2)) goto out;
    s->ok = 1;
    s->why = NULL;
out:
    close(fd);
    return r;
}

int fp_same_snapshot(const FpSnap *a, const FpSnap *b) {
    if (!a->ok || !b->ok || a->lsec != b->lsec || a->total != b->total) return 0;
    size_t bytes = (size_t)a->g1.count * FSP_ENTRY_SIZE;
    return !memcmp(a->mbr, b->mbr, sizeof a->mbr) && !memcmp(a->hdr1, b->hdr1, a->lsec) && !memcmp(a->hdr2, b->hdr2, a->lsec)
        && a->g1.count == b->g1.count && !memcmp(a->ent1, b->ent1, bytes) && !memcmp(a->ent2, b->ent2, bytes);
}

/* "/dev/sdb1 ..." names a partition of disk "sdb" (not of "sdba"): the name, then nothing, a digit or "p<digit>". */
int fp_dev_of_disk(const char *line, const char *disk, char *part, size_t n) {
    size_t dl = strlen(disk);
    if (strncmp(line, "/dev/", 5) || strncmp(line + 5, disk, dl)) return 0;
    const char *t = line + 5 + dl;
    if (*t == 'p' && isdigit((unsigned char)t[1])) t++;
    while (isdigit((unsigned char)*t)) t++;
    if (*t != ' ' && *t != '\t') return 0;
    size_t l = (size_t)(t - (line + 5));
    if (l >= n) l = n - 1;
    memcpy(part, line + 5, l);
    part[l] = 0;
    return 1;
}

/* Mounted, swapped or held by device-mapper, md or anything else that claims a partition. */
int fp_in_use(const char *disk) {
    char line[1024], p[PATH_MAX], part[40];
    int busy = 0;
    FILE *f = fopen("/proc/self/mounts", "r");
    /* whole device names only: "sdb" is not "sdba" (fp_dev_of_disk) */
    while (f && !busy && fgets(line, sizeof line, f)) if (fp_dev_of_disk(line, disk, part, sizeof part)) busy = 1;
    if (f) fclose(f);
    f = fopen("/proc/swaps", "r");
    while (f && !busy && fgets(line, sizeof line, f)) if (fp_dev_of_disk(line, disk, part, sizeof part)) busy = 1;
    if (f) fclose(f);
    snprintf(p, sizeof p, "/sys/block/%s", disk);
    DIR *d = opendir(p);
    struct dirent *e;
    size_t nl = strlen(disk);
    while (d && !busy && (e = readdir(d))) {
        if (strncmp(e->d_name, disk, nl) && strcmp(e->d_name, "holders")) continue;
        if (strcmp(e->d_name, "holders")) snprintf(p, sizeof p, "/sys/block/%s/%s/holders", disk, e->d_name);
        else snprintf(p, sizeof p, "/sys/block/%s/holders", disk);
        DIR *h = opendir(p);
        struct dirent *x;
        while (h && (x = readdir(h))) if (x->d_name[0] != '.') busy = 1;
        if (h) closedir(h);
    }
    if (d) closedir(d);
    return busy;
}

int fp_busy_what(const char *disk, FpBusy *b) {
    char line[1024], p[PATH_MAX];
    memset(b, 0, sizeof *b);
    FILE *f = fopen("/proc/self/mounts", "r");
    while (f && fgets(line, sizeof line, f)) {
        if (!fp_dev_of_disk(line, disk, b->part, sizeof b->part)) continue;
        char dev[256], mnt[256];
        if (sscanf(line, "%255s %255s", dev, mnt) == 2) { snprintf(b->how, sizeof b->how, "mount"); snprintf(b->at, sizeof b->at, "%s", mnt); fclose(f); return 1; }
    }
    if (f) fclose(f);
    f = fopen("/proc/swaps", "r");
    while (f && fgets(line, sizeof line, f)) {
        if (!fp_dev_of_disk(line, disk, b->part, sizeof b->part)) continue;
        snprintf(b->how, sizeof b->how, "swap");
        fclose(f);
        return 1;
    }
    if (f) fclose(f);
    snprintf(p, sizeof p, "/sys/block/%s", disk);
    DIR *d = opendir(p);
    struct dirent *e;
    size_t nl = strlen(disk);
    while (d && (e = readdir(d))) {
        int whole = !strcmp(e->d_name, "holders");
        if (!whole && strncmp(e->d_name, disk, nl)) continue;
        if (whole) snprintf(p, sizeof p, "/sys/block/%s/holders", disk);
        else snprintf(p, sizeof p, "/sys/block/%s/%s/holders", disk, e->d_name);
        DIR *h = opendir(p);
        struct dirent *x;
        while (h && (x = readdir(h))) {
            if (x->d_name[0] == '.') continue;
            snprintf(b->part, sizeof b->part, "%.39s", whole ? disk : e->d_name);
            snprintf(b->how, sizeof b->how, "holder");
            snprintf(b->at, sizeof b->at, "%s", x->d_name);
            char nm[PATH_MAX], name[128] = "";
            snprintf(nm, sizeof nm, "/sys/block/%s/dm/name", x->d_name);
            FILE *g = fopen(nm, "r");
            if (g && fgets(name, sizeof name, g)) { name[strcspn(name, "\n")] = 0; if (name[0]) snprintf(b->at, sizeof b->at, "%s", name); }
            if (g) fclose(g);
            closedir(h);
            closedir(d);
            return 1;
        }
        if (h) closedir(h);
    }
    if (d) closedir(d);
    return 0;
}

static int capture(const char *const argv[], char *out, size_t cap) {
    int r = admin_run_capture(argv, out, cap);
    return r || strlen(out) >= cap - 1 ? -1 : 0;         /* a cut text says nothing about the disk */
}

/* ---- a blank disk (manual partitioning on a new table) ---- */

/* The kernel shows a partition of the disk (/sys/block/<disk>/<part>/partition). */
static int kernel_has_parts(const char *disk) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "/sys/block/%s", disk);
    DIR *d = opendir(p);
    struct dirent *e;
    size_t nl = strlen(disk);
    int any = 0;
    while (d && !any && (e = readdir(d))) {
        if (strncmp(e->d_name, disk, nl) || !e->d_name[nl]) continue;
        snprintf(p, sizeof p, "/sys/block/%s/%s/partition", disk, e->d_name);
        if (!access(p, F_OK)) any = 1;
    }
    if (d) closedir(d);
    return d ? any : 1;                         /* a disk sysfs can't show is not believed blank */
}

int fp_blank(const char *disk, char *tag, size_t n) {
    static FpSnap s;
    static uint8_t buf[65536];                  /* at most 6 + 5 sectors of 4096 (34 + 33 of 512) */
    uint64_t first, last;
    char dev[48], out[256] = "";
    tag[0] = 0;
    if (fp_snapshot(disk, &s) || s.ok || fsp_mbr_kind(s.mbr) != FSP_MBR_NONE) return 0;
    if (fsp_new_gpt(s.lsec, s.total, &first, &last)) return 0;
    if (fp_in_use(disk) || kernel_has_parts(disk)) return 0;
    snprintf(dev, sizeof dev, "/dev/%s", disk);
    /* what the new table will overwrite, and no "EFI PART" at either end (a GPT whose first sector was wiped is not blank) */
    size_t head = (size_t)(first * s.lsec), tail = (size_t)((s.total - 1 - last) * s.lsec);
    if (head + tail > sizeof buf) return 0;
    int fd = open(dev, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    int bad = read_at(fd, buf, head, 0) || read_at(fd, buf + head, tail, (last + 1) * s.lsec);
    close(fd);
    if (bad || !memcmp(buf + s.lsec, "EFI PART", 8) || !memcmp(buf + head + tail - s.lsec, "EFI PART", 8)) return 0;
    /* nothing blkid knows on the whole disk: no file system, LUKS, LVM, RAID or partition table of any kind
     * (blkid answers 2 when it finds nothing; any other answer, or any output, is not blank) */
    const char *const argv[] = { "/usr/sbin/blkid", "-p", "-o", "export", dev, NULL };
    if (admin_run_capture(argv, out, sizeof out) != 2 || out[0]) return 0;
    snprintf(tag, n, "blank-%u-%llu-%08x", s.lsec, (unsigned long long)s.total, (unsigned)fsp_crc32(buf, head + tail));
    return 1;
}

/* Mounts the ESP read-only, without exec, to measure it and look for our folder. */
void fp_look_at_esp(const char *esp, FspFacts *f) {
    const char *const argv[] = { "/usr/sbin/blkid", "-p", "-s", "TYPE", "-o", "value", esp, NULL };
    char type[64] = "";
    if (admin_run_capture(argv, type, sizeof type)) return;
    type[strcspn(type, "\n")] = 0;
    if (strcmp(type, "vfat")) return;
    f->esp_fat = 1;
    mkdir(RUNDIR, 0700);
    mkdir(ESP_PROBE, 0700);
    if (mount(esp, ESP_PROBE, "vfat", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL)) return;
    struct statvfs st;
    int measured = statvfs(ESP_PROBE, &st) == 0;
    int ours = access(ESP_PROBE "/EFI/" FP_BOOT_FOLDER, F_OK) == 0;
    if (umount2(ESP_PROBE, 0)) { umount2(ESP_PROBE, MNT_DETACH); return; }
    if (!measured) return;
    f->esp_free = (uint64_t)st.f_bavail * st.f_frsize;
    f->esp_has_ours = ours;
    f->esp_read = 1;
}

/* NULL when sgdisk finds nothing wrong and what it prints is what the bytes say; otherwise which of them failed. */
static const char *disk_table(const char *dev, FpProbe *p) {
    static char text[TEXT_MAX];
    FspTable raw;
    const char *const verify[] = { SGDISK, "-v", dev, NULL }, *const print[] = { SGDISK, "-p", dev, NULL };
    if (capture(verify, text, sizeof text) || fsp_verify_clean(text)) return "install.gpt.toolProblem";
    if (capture(print, text, sizeof text) || fsp_parse_print(text, &p->table)) return "install.gpt.unclear";
    if (fsp_raw_table(&p->snap.g1, p->snap.lsec, p->snap.total, p->snap.ent1, &raw)) return "install.gpt.overlap";
    return fsp_tables_agree(&p->table, &raw) ? NULL : "install.gpt.unclear";
}

int fp_booted_uefi(void) {
#ifdef FP_TEST
    if (fp_test_uefi) return fp_test_uefi > 0;
#endif
    return access("/sys/firmware/efi", F_OK) == 0;
}

int fp_efi32(const char *root) {
#if defined(__x86_64__)
    char p[512], b[8];
    int w = snprintf(p, sizeof p, "%s/sys/firmware/efi/fw_platform_size", root ? root : "");
    if (w < 0 || (size_t)w >= sizeof p) return 0;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t r = read(fd, b, sizeof b);
    close(fd);
    return (r == 2 || (r == 3 && b[2] == '\n')) && b[0] == '3' && b[1] == '2';
#else
    (void)root;
    return 0;
#endif
}

void fp_probe(const char *disk, FpProbe *p) {
    char dev[48];
    memset(p, 0, sizeof *p);
    FspFacts *f = &p->facts;
    snprintf(dev, sizeof dev, "/dev/%s", disk);
    f->uefi = fp_booted_uefi();
    f->boot_tool = access(EFIBOOTMGR, X_OK) == 0;
#ifdef FP_TEST
    if (fp_test_uefi > 0) f->boot_tool = 1;
#endif
    f->busy = fp_in_use(disk);
    f->table = &p->table;
    if (fp_snapshot(disk, &p->snap)) { p->why = f->table_why = "install.gpt.unreadable"; return; }
    f->mbr = fsp_mbr_kind(p->snap.mbr);
    /* sgdisk only ever sees a disk that already looks like a clean GPT */
    if (f->mbr == FSP_MBR_PROTECTIVE) f->table_why = p->snap.ok ? disk_table(dev, p) : p->snap.why;
    if (f->mbr == FSP_MBR_PROTECTIVE && p->snap.ok && !f->table_why) {
        f->table_ok = 1;
        unsigned esp;
        if (fsp_largest_free(&p->table, &p->region)) { f->table_ok = 0; f->table_why = "install.gpt.overlap"; }
        p->esps = fsp_esp_count(&p->table, &esp);
        if (f->table_ok && p->esps == 1 && !f->busy) {
            char path[48];
            fsp_part_path(disk, esp, path, sizeof path);
            fp_look_at_esp(path, f);
        }
        /* no EFI partition: is there a FAT one whose type was left as something else? Only to say so */
        for (int i = 0; f->table_ok && !p->esps && !f->busy && !f->fat_not_esp && i < p->table.n; i++) {
            char path[48], type[64] = "";
            fsp_part_path(disk, p->table.p[i].num, path, sizeof path);
            const char *const argv[] = { "/usr/sbin/blkid", "-p", "-s", "TYPE", "-o", "value", path, NULL };
            if (admin_run_capture(argv, type, sizeof type)) continue;
            type[strcspn(type, "\n")] = 0;
            if (!strcmp(type, "vfat")) f->fat_not_esp = 1;
        }
    }
    p->why = fsp_decide(f, &p->choice);
}

/* ---- creating the partition ---- */

int fp_create_argv(const FspChoice *c, const char *dev, char *buf, size_t n, const char *argv[24]) {
    int k = 0;
    size_t used = 0;
#define PUT(...) do { \
        if (k >= 22 || used >= n) return -1; \
        int w_ = snprintf(buf + used, n - used, __VA_ARGS__); \
        if (w_ < 0 || (size_t)w_ >= n - used) return -1; \
        argv[k++] = buf + used; used += (size_t)w_ + 1; \
    } while (0)
    if (!c->num || !c->root_start || c->root_start > c->root_end) return -1;
    PUT("%s", SGDISK);
    /* the root entry first: argv[4] is its type (FP_TEST's fail 3 replaces it) */
    PUT("-n"); PUT("%u:%llu:%llu", c->num, (unsigned long long)c->root_start, (unsigned long long)c->root_end);
    PUT("-t"); PUT("%u:%s", c->num, ROOT_CODE);
    PUT("-c"); PUT("%u:LordOS", c->num);
    if (c->bios_new) {
        if (!c->bios_num || c->bios_num == c->num) return -1;
        PUT("-n"); PUT("%u:%llu:%llu", c->bios_num, (unsigned long long)c->bios_start, (unsigned long long)c->bios_end);
        PUT("-t"); PUT("%u:ef02", c->bios_num);
        PUT("-c"); PUT("%u:biosboot", c->bios_num);
    }
    PUT("%s", dev);
#undef PUT
    argv[k] = NULL;
    return k;
}

int fp_settle(void) {
    const char *const a[] = { "/usr/bin/udevadm", "settle", "--timeout=10", NULL };
    return admin_run(a);
}

/* The kernel sees the new partition exactly where it was asked to be. */
int fp_kernel_sees(const char *disk, const char *part, unsigned lsec, uint64_t start, uint64_t end) {
    const char *base = strrchr(part, '/') + 1;
    char p[128];
    unsigned long long s, n;
    uint64_t scale = lsec / 512;                 /* sysfs counts 512-byte units */
    for (int i = 0; i < 50; i++) {
        if (!access(part, F_OK)) break;
        usleep(200000);
    }
    if (access(part, F_OK)) return 0;
    snprintf(p, sizeof p, "/sys/block/%s/%s/start", disk, base);
    if (fp_sys_ull(p, &s)) return 0;
    snprintf(p, sizeof p, "/sys/block/%s/%s/size", disk, base);
    if (fp_sys_ull(p, &n)) return 0;
    return s == start * scale && n == (end - start + 1) * scale;
}

/* The write did what it should, and only that. */
static int proven(const FpUndo *u, const char *disk, const FspChoice *c) {
    static FpSnap now;
    if (fp_snapshot(disk, &now) || !now.ok) return 0;
    const FpSnap *b = &u->before;
    if (!fsp_mbr_same(b->mbr, now.mbr)) return 0;
    if (!fsp_header_kept(&b->g1, &now.g1) || !fsp_header_kept(&b->g2, &now.g2)) return 0;
    FspNewEntry n[2] = { { u->num - 1, c->root_start, c->root_end, fp_root_type },
                         { c->bios_num - 1, c->bios_start, c->bios_end, fsp_bios_guid } };
    return fsp_entries_new_only(b->ent1, now.ent1, b->g1.count, n, c->bios_new ? 2 : 1) == 0;
}

const char *fp_create(const char *disk, uint64_t start, uint64_t end, FpUndo *u) {
    static FpProbe p;
    static FpSnap again;
    memset(u, 0, sizeof *u);
    /* everything again, now: nothing the wizard or an earlier check said counts */
    fp_probe(disk, &p);
    if (p.why) return p.why;
    if (!start || p.choice.region.start != start || p.choice.region.end != end) return "install.free.diskChanged";

    snprintf(u->dev, sizeof u->dev, "/dev/%s", disk);
    snprintf(u->backup, sizeof u->backup, RUNDIR "/gpt-%s.backup", disk);
    const FspChoice *ch = &p.choice;
    u->num = ch->num;
    u->esp_num = ch->esp_num;
    u->bios = ch->bios;
    u->bios_new = ch->bios_new;
    u->bios_num = ch->bios_num;
    if (ch->bios_new) { u->bios_off = ch->bios_start * p.snap.lsec; u->bios_len = (ch->bios_end - ch->bios_start + 1) * p.snap.lsec; }
    else if (ch->bios)
        for (int i = 0; i < p.table.n; i++) if (p.table.p[i].num == ch->bios_num) {
            u->bios_off = p.table.p[i].start * p.snap.lsec;
            u->bios_len = (p.table.p[i].end - p.table.p[i].start + 1) * p.snap.lsec;
        }
    u->before = p.snap;
    fsp_part_path(disk, u->num, u->root, sizeof u->root);
    if (u->esp_num) fsp_part_path(disk, u->esp_num, u->esp, sizeof u->esp);

    mkdir(RUNDIR, 0700);
    unlink(u->backup);
    char arg[140];
    snprintf(arg, sizeof arg, "--backup=%s", u->backup);
    { const char *const a[] = { SGDISK, arg, u->dev, NULL };
      struct stat st;
      if (admin_run(a) || stat(u->backup, &st) || !st.st_size) { unlink(u->backup); return "install.free.backupFailed"; } }

    /* the region and the table one last time, against the bytes taken above */
    if (fp_snapshot(disk, &again) || !fp_same_snapshot(&p.snap, &again) || fp_in_use(disk)) { unlink(u->backup); return "install.free.diskChanged"; }

    static char buf[512];
    const char *a[24];
    if (fp_create_argv(ch, u->dev, buf, sizeof buf, a) < 0) { unlink(u->backup); return "install.badPlan"; }
#ifdef FP_TEST
    char bad[24];
    if (fp_test_fail == 3) { snprintf(bad, sizeof bad, "%u:zzzz", u->num); a[4] = bad; }
#endif
    u->active = 1;
    if (admin_run(a)) { fp_undo(u); return "install.partitionFailed"; }
#ifdef FP_TEST
    if (fp_test_fail == 1) { fp_undo(u); return "install.free.verifyFailed"; }
#endif
    fp_settle();
    if (!proven(u, disk, ch)) { fp_undo(u); return "install.free.verifyFailed"; }
    if (!fp_kernel_sees(disk, u->root, u->before.lsec, ch->root_start, ch->root_end)) { fp_undo(u); return "install.noPartitions"; }
    if (ch->bios_new) {
        char bp[48];
        fsp_part_path(disk, ch->bios_num, bp, sizeof bp);
        if (!fp_kernel_sees(disk, bp, u->before.lsec, ch->bios_start, ch->bios_end)) { fp_undo(u); return "install.noPartitions"; }
    }
#ifdef FP_TEST
    if (fp_test_fail == 2) { fp_undo(u); return "install.formatRootFailed"; }
#endif
    { const char *const m[] = { "/usr/sbin/mkfs.ext4", "-F", "-q", "-L", "LordOS", u->root, NULL };
      if (admin_run(m)) { fp_undo(u); return "install.formatRootFailed"; } }
    return NULL;
}

int fp_undo(FpUndo *u) {
    static FpSnap now;
    if (!u->active) return 0;
    u->active = 0;
    const char *disk = strrchr(u->dev, '/') + 1;
    if (u->blank) {
        /* the disk was blank: the new table goes with the same `sgdisk --zap-all` an erase install runs, and
         * the disk must then be blank again (no table, nothing blkid knows). The bytes of the new table's sectors
         * are zero afterwards, not what they were: blank before, blank after */
        char tag[48];
        if (fp_blank(disk, tag, sizeof tag) && !strcmp(tag, u->blank_tag)) return 0;     /* nothing was written */
        admin_log("install.free.rollingBack", NULL);
        const char *const a[] = { SGDISK, "--zap-all", u->dev, NULL };
        int r = admin_run(a);
        sync();
        fp_settle();
        for (int i = 0; !r && i < 25 && !fp_blank(disk, tag, sizeof tag); i++) usleep(200000);
        if (r || !fp_blank(disk, tag, sizeof tag)) {
            admin_log("install.free.rollbackFailed", "path", u->dev, NULL);
            return -1;
        }
        admin_log("install.free.rolledBack", NULL);
        return 0;
    }
    /* sgdisk refused before saving anything: there is nothing to write back */
    if (!fp_snapshot(disk, &now) && fp_same_snapshot(&u->before, &now)) { unlink(u->backup); return 0; }
    admin_log("install.free.rollingBack", NULL);
    char arg[140];
    snprintf(arg, sizeof arg, "--load-backup=%s", u->backup);
    const char *const a[] = { SGDISK, arg, u->dev, NULL };
    int r = admin_run(a);
    sync();
    fp_settle();
    if (r || fp_snapshot(disk, &now) || !fp_same_snapshot(&u->before, &now)) {
        admin_log("install.free.rollbackFailed", "path", u->backup, NULL);
        return -1;
    }
    unlink(u->backup);
    admin_log("install.free.rolledBack", NULL);
    return 0;
}

void fp_commit(FpUndo *u) {
    if (u->active) unlink(u->backup);
    u->active = 0;
}

/* ---- Legacy BIOS: the first sector and the bios_grub partition (AGENTS.md, exception E1) ---- */

static int write_at(int fd, const void *buf, size_t n, uint64_t off) {
    size_t done = 0;
    while (done < n) {
        ssize_t w = pwrite(fd, (const char *)buf + done, n - done, (off_t)(off + done));
        if (w <= 0) return -1;
        done += (size_t)w;
    }
    return 0;
}

static int save_file(const char *path, const void *buf, size_t n) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int r = write_at(fd, buf, n, 0);
    if (fsync(fd)) r = -1;
    if (close(fd)) r = -1;
    return r;
}

/* Reads n bytes at off past the page cache (O_DIRECT, 4096-aligned), so a proof is of what the disk
 * holds; a file system without O_DIRECT (tests on tmpfs) is read normally. */
static int read_direct(const char *dev, void *out, size_t n, uint64_t off) {
    uint64_t a0 = off / 4096 * 4096, a1 = (off + n + 4095) / 4096 * 4096;
    int fd = open(dev, O_RDONLY | O_CLOEXEC | O_DIRECT);
    if (fd < 0) {
        fd = open(dev, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return -1;
        int r = read_at(fd, out, n, off);
        close(fd);
        return r;
    }
    void *al = NULL;
    if (posix_memalign(&al, 4096, (size_t)(a1 - a0))) { close(fd); return -1; }
    int r = read_at(fd, al, (size_t)(a1 - a0), a0);
    if (!r) memcpy(out, (char *)al + (off - a0), n);
    free(al);
    close(fd);
    return r;
}

int fp_boot_save(const char *dev, uint64_t bios_off, uint64_t bios_len, const char *dir, FpBoot *b) {
    memset(b, 0, sizeof *b);
    if (!bios_len || bios_len > FSP_BIOS_MAX || bios_off < 512 || strlen(dev) >= sizeof b->dev) return -1;
    snprintf(b->dev, sizeof b->dev, "%s", dev);
    b->bios_off = bios_off;
    b->bios_len = bios_len;
    if (!(b->bios = malloc((size_t)bios_len))) return -1;
    if (read_direct(dev, b->mbr, sizeof b->mbr, 0) || read_direct(dev, b->bios, (size_t)bios_len, bios_off)) goto fail;
    const char *base = strrchr(dev, '/') ? strrchr(dev, '/') + 1 : dev;
    mkdir(dir, 0700);
    if (snprintf(b->mbr_file, sizeof b->mbr_file, "%s/sector0-%s.bin", dir, base) >= (int)sizeof b->mbr_file) goto fail;
    if (snprintf(b->bios_file, sizeof b->bios_file, "%s/biosgrub-%s.bin", dir, base) >= (int)sizeof b->bios_file) goto fail;
    if (save_file(b->mbr_file, b->mbr, sizeof b->mbr) || save_file(b->bios_file, b->bios, (size_t)bios_len)) {
        unlink(b->mbr_file);
        unlink(b->bios_file);
        goto fail;
    }
    b->active = 1;
    return 0;
fail:
    free(b->bios);
    b->bios = NULL;
    return -1;
}

int fp_boot_table_kept(const FpBoot *b) {
    uint8_t now[512];
    if (!b->active || read_direct(b->dev, now, sizeof now, 0)) return -1;
    return memcmp(now + 440, b->mbr + 440, 512 - 440) ? -1 : 0;
}

int fp_boot_restore(FpBoot *b) {
    if (!b->active) return 0;
    admin_log("install.bios.restoring", NULL);
    int fd = open(b->dev, O_WRONLY | O_CLOEXEC);
    int r = fd < 0 ? -1 : 0;
    if (!r && (write_at(fd, b->mbr, sizeof b->mbr, 0) || write_at(fd, b->bios, (size_t)b->bios_len, b->bios_off))) r = -1;
    if (fd >= 0) { if (fsync(fd)) r = -1; close(fd); }
    if (!r) {
        uint8_t now[512];
        uint8_t *bn = malloc((size_t)b->bios_len);
        if (!bn || read_direct(b->dev, now, sizeof now, 0) || read_direct(b->dev, bn, (size_t)b->bios_len, b->bios_off)
            || memcmp(now, b->mbr, sizeof now) || memcmp(bn, b->bios, (size_t)b->bios_len)) r = -1;
        free(bn);
    }
    if (r) {
        admin_log("install.bios.restoreFailed", "sector0", b->mbr_file, "biosgrub", b->bios_file, NULL);
        b->active = 0;                          /* the files stay for a manual restore */
        free(b->bios);
        b->bios = NULL;
        return -1;
    }
    admin_log("install.bios.restored", NULL);
    fp_boot_commit(b);
    return 0;
}

void fp_boot_commit(FpBoot *b) {
    if (b->mbr_file[0]) unlink(b->mbr_file);
    if (b->bios_file[0]) unlink(b->bios_file);
    free(b->bios);
    memset(b, 0, sizeof *b);
}

int fp_same_table(const FpSnap *a, const FpSnap *b) {
    if (!a->ok || !b->ok || a->lsec != b->lsec || a->total != b->total || a->g1.count != b->g1.count) return 0;
    size_t bytes = (size_t)a->g1.count * FSP_ENTRY_SIZE;
    return !memcmp(a->hdr1, b->hdr1, a->lsec) && !memcmp(a->hdr2, b->hdr2, a->lsec) && !memcmp(a->ent1, b->ent1, bytes) && !memcmp(a->ent2, b->ent2, bytes);
}

const char *fp_bios_grub(const char *disk, uint64_t off, uint64_t len, const char *dir,
                         int (*grub)(const char *dev, void *ctx), void *ctx, FpBoot *b) {
    static FpSnap pre, post;
    char dev[48];
    snprintf(dev, sizeof dev, "/dev/%s", disk);
    if (fp_snapshot(disk, &pre) || !pre.ok) return "install.bios.saveFailed";
    /* the bios_grub partition is one the table says, inside the disk */
    if (!len || off % pre.lsec || len % pre.lsec || off / pre.lsec < pre.g1.first || (off + len) / pre.lsec > pre.g1.last + 1) return "install.bios.saveFailed";
    if (fp_boot_save(dev, off, len, dir, b)) return "install.bios.saveFailed";
    if (grub(dev, ctx)) { fp_boot_restore(b); return "install.grubBiosFailed"; }
#ifdef FP_TEST
    if (fp_test_fail == 4) { fp_boot_restore(b); return "install.grubBiosFailed"; }
#endif
    sync();
    /* grub wrote only the boot code and bios_grub: the table bytes and both GPT copies are as they were */
    if (fp_boot_table_kept(b) || fp_snapshot(disk, &post) || !fp_same_table(&pre, &post)) { fp_boot_restore(b); return "install.bios.verifyFailed"; }
    return NULL;
}
