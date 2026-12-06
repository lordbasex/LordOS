/* winprobe.c — Windows, BitLocker, hibernation and dirty NTFS on a disk the installer may touch (root side).
 * See winprobe.h for what it reads and what it never does (no NTFS parsing as root). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "winprobe.h"
#include "../disk/disk.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *root = "";
static WpMountHook mount_hook;
static WpUmountHook umount_hook;

void winprobe_set_root(const char *r) { root = r ? r : ""; }
void winprobe_set_mount_hook(WpMountHook m, WpUmountHook u) { mount_hook = m; umount_hook = u; }

/* The FVE metadata GUID {4967d63b-2e29-4ad8-8399-f6a339e3d001} as stored on disk; libblkid checks it at 0x1a8 in the
 * To Go form, whose OEM ID is an ordinary FAT one. */
static const unsigned char FVE_GUID[16] = { 0x3b, 0xd6, 0x67, 0x49, 0x29, 0x2e, 0xd8, 0x4a,
                                            0x83, 0x99, 0xf6, 0xa3, 0x39, 0xe3, 0xd0, 0x01 };
#define TOGO_GUID_AT 0x1a8

int winprobe_boot_sig(const unsigned char *b, size_t n) {
    if (!b || n < 11) return WPS_OTHER;
    if (!memcmp(b + 3, "-FVE-FS-", 8)) return WPS_FVE;
    if (!memcmp(b + 3, "MSWIN4.1", 8) && n >= TOGO_GUID_AT + 16 && !memcmp(b + TOGO_GUID_AT, FVE_GUID, 16)) return WPS_TOGO;
    if (!memcmp(b + 3, "NTFS    ", 8)) return WPS_NTFS;
    return WPS_OTHER;
}

int winprobe_volinfo_dirty(const char *t) {
    int dirty = 0, clean = 0;
    for (const char *l = t; l && *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        if (len == 5 && !memcmp(l, "dirty", 5)) dirty = 1;
        if (len == 5 && !memcmp(l, "clean", 5)) clean = 1;
        l = e ? e + 1 : NULL;
    }
    return dirty == clean ? -1 : dirty;
}

unsigned winprobe_warnings(const WpDisk *d, int uefi, int tpm) {
    unsigned w = 0;
    for (int i = 0; i < d->n; i++) {
        const WpPart *p = &d->p[i];
        if (p->bitlocker) { w |= WP_W1; continue; }
        if (!p->ntfs) continue;
        if (p->hib) w |= WP_W3;
        if (p->dirty) w |= WP_W4;
    }
    if (uefi && ((w & WP_W1) || (d->windows && tpm))) w |= WP_W2;
    return w;
}

static int name_ok(const char *s, size_t max) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n >= max) return 0;
    for (size_t i = 0; i < n; i++) if (!islower((unsigned char)s[i]) && !isdigit((unsigned char)s[i])) return 0;
    return 1;
}

static int read_small(const char *path, char *out, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) { out[0] = 0; return -1; }
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    out[r > 0 ? r : 0] = 0;
    return r > 0 ? 0 : -1;
}

static int exists(const char *rel) {
    char p[512];
    snprintf(p, sizeof p, "%s%s", root, rel);
    return access(p, F_OK) == 0;
}

/* E:KEY=value from udev's database entry for the block device maj:min */
static void udev_prop(const char *devno, const char *key, char *out, size_t n) {
    char p[256], buf[8192];
    out[0] = 0;
    snprintf(p, sizeof p, "%s/run/udev/data/b%s", root, devno);
    if (read_small(p, buf, sizeof buf)) return;
    size_t kl = strlen(key);
    for (char *l = buf, *next; l && *l; l = next) {
        next = strchr(l, '\n');
        if (next) *next++ = 0;
        if (!strncmp(l, "E:", 2) && !strncmp(l + 2, key, kl) && l[2 + kl] == '=') {
            snprintf(out, n, "%s", l + 3 + kl);
            return;
        }
    }
}

/* libblkid's To Go check: the FAT OEM id behind the eb 58 90 jump, and at the little-endian offset stored at 440
 * (non-zero, a multiple of 64) the FVE metadata block's "-FVE-FS-". Only fixed offsets, nothing parsed. */
unsigned long long winprobe_togo_meta(const unsigned char *b, size_t n) {
    if (!b || n < 448 || b[0] != 0xeb || b[1] != 0x58 || b[2] != 0x90 || memcmp(b + 3, "MSWIN4.1", 8)) return 0;
    unsigned long long off = 0;
    for (int i = 7; i >= 0; i--) off = off << 8 | b[440 + i];
    return off && !(off % 64) && off < (1ull << 40) ? off : 0;
}

/* The first sector into b (bytes read, or -1), and the To Go metadata signature when the sector points at one. */
static int first_sector(const char *part, unsigned char *b, size_t n, int *togo) {
    char p[256];
    *togo = 0;
    snprintf(p, sizeof p, "%s/dev/%s", root, part);
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return -1;
    struct stat st;
    ssize_t r = -1;
    /* a block device; only the tests' images are files */
    if (!fstat(fd, &st) && (S_ISBLK(st.st_mode) || (root[0] && S_ISREG(st.st_mode)))) r = pread(fd, b, n, 0);
    unsigned long long off = r > 0 ? winprobe_togo_meta(b, (size_t)r) : 0;
    unsigned char m[8];
    if (off && pread(fd, m, sizeof m, (off_t)off) == (ssize_t)sizeof m && !memcmp(m, "-FVE-FS-", 8)) *togo = 1;
    close(fd);
    return r < 0 ? -1 : (int)r;
}

static int has_windows_dir(int dfd) {
    static const char *const names[] = { "Windows/System32", "WINDOWS/system32", "Windows/system32", "WINDOWS/System32", "windows/system32" };
    struct stat st;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!fstatat(dfd, names[i], &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode)) return 1;
    return 0;
}

/* The #122 probe: ntfs3 read-only, nosuid, nodev, noexec, in a folder only root can enter. */
static int real_mount(const char *dev, const char *part, char *dir, size_t n) {
    (void)part;
    mkdir("/run/lordos", 0755);
    char probe[] = "/run/lordos/install-probe-XXXXXX";
    if (!mkdtemp(probe)) return -1;
    if (mount(dev, probe, "ntfs3", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL)) { rmdir(probe); return -1; }
    snprintf(dir, n, "%s", probe);
    return 0;
}

static void real_umount(const char *dir) {
    if (umount2(dir, UMOUNT_NOFOLLOW)) umount2(dir, MNT_DETACH | UMOUNT_NOFOLLOW);
    rmdir(dir);
}

/* Through the kernel only: the Windows folder, 4 bytes of hiberfil.sys, ntfs3's dirty line. */
static void probe_mounted(WpPart *p) {
    char dev[256], dir[512];
    snprintf(dev, sizeof dev, "%s/dev/%s", root, p->name);
    WpMountHook m = mount_hook ? mount_hook : real_mount;
    WpUmountHook u = mount_hook ? umount_hook : real_umount;
    if (m(dev, p->name, dir, sizeof dir)) return;
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd >= 0) {
        p->hib = disk_ntfs_hibernated(dfd);              /* 1 also when hiberfil.sys is there but can't be read */
        p->win_dir = has_windows_dir(dfd);
        close(dfd);
        char vp[256], vt[1024];
        snprintf(vp, sizeof vp, "%s/proc/fs/ntfs3/%s/volinfo", root, p->name);
        p->dirty = read_small(vp, vt, sizeof vt) ? -1 : winprobe_volinfo_dirty(vt);
    }
    if (u) u(dir);
}

static int part_cmp(const void *a, const void *b) {
    const WpPart *x = a, *y = b;
    return x->num < y->num ? -1 : x->num > y->num;
}

int winprobe_disk(const char *disk, int flags, WpDisk *out) {
    memset(out, 0, sizeof *out);
    if (!name_ok(disk, 32)) return -1;
    char sp[256];
    snprintf(sp, sizeof sp, "%s/sys/class/block/%s", root, disk);
    DIR *dir = opendir(sp);
    if (!dir) return -1;
    size_t dl = strlen(disk);
    struct dirent *e;
    while ((e = readdir(dir)) && out->n < WP_MAX_PARTS) {
        if (strncmp(e->d_name, disk, dl) || !name_ok(e->d_name, sizeof out->p[0].name)) continue;
        char pp[1024], num[16], devno[32];
        snprintf(pp, sizeof pp, "%s/%s/partition", sp, e->d_name);
        if (read_small(pp, num, sizeof num)) continue;
        snprintf(pp, sizeof pp, "%s/%s/dev", sp, e->d_name);
        if (read_small(pp, devno, sizeof devno)) continue;
        devno[strcspn(devno, "\n")] = 0;
        if (!*devno || strspn(devno, "0123456789:") != strlen(devno)) continue;
        WpPart *p = &out->p[out->n++];
        memcpy(p->name, e->d_name, strlen(e->d_name) + 1);   /* name_ok: shorter than p->name */
        p->num = (unsigned)strtoul(num, NULL, 10);
        p->hib = p->dirty = -1;
        char fs[32], type[64];
        udev_prop(devno, "ID_FS_TYPE", fs, sizeof fs);
        udev_prop(devno, "ID_PART_ENTRY_TYPE", type, sizeof type);
        unsigned char b[512];
        int togo, r = first_sector(p->name, b, sizeof b, &togo);
        int sig = r > 0 ? winprobe_boot_sig(b, (size_t)r) : WPS_OTHER;
        if (sig == WPS_OTHER && togo) sig = WPS_TOGO;
        /* either check alone is BitLocker: when blkid and the signature disagree, the safer answer wins */
        p->bitlocker = sig == WPS_FVE ? WPB_FVE : sig == WPS_TOGO ? WPB_TOGO : !strcasecmp(fs, "BitLocker") ? WPB_BLKID : WPB_NONE;
        p->ntfs = !p->bitlocker && (!strcmp(fs, "ntfs") || sig == WPS_NTFS);
        int recovery = !strcasecmp(type, "de94bba4-06d1-4d40-a16a-bfd50179d6ac") || !strcasecmp(type, "0x27");
        if (p->bitlocker) p->kind = recovery ? WPK_RECOVERY : WPK_ENCRYPTED;
        else if (p->ntfs) {
            p->win_dir = -1;
            if (flags & WP_MOUNT) probe_mounted(p);
            p->kind = recovery ? WPK_RECOVERY : p->win_dir < 0 ? WPK_UNKNOWN : p->win_dir ? WPK_WINDOWS : WPK_DATA;
        } else if (recovery) p->kind = WPK_RECOVERY;
        else out->n--;                                  /* nothing Windows about it */
    }
    closedir(dir);
    qsort(out->p, (size_t)out->n, sizeof *out->p, part_cmp);
    for (int i = 0; i < out->n; i++)
        if (out->p[i].kind == WPK_WINDOWS || out->p[i].kind == WPK_ENCRYPTED || out->p[i].kind == WPK_UNKNOWN) out->windows = 1;
    out->warn = winprobe_warnings(out, exists("/sys/firmware/efi"), exists("/sys/class/tpm/tpm0"));
    return 0;
}

const WpPart *winprobe_find(const WpDisk *d, const char *part) {
    for (int i = 0; d && part && i < d->n; i++) if (!strcmp(d->p[i].name, part)) return &d->p[i];
    return NULL;
}

static void tri(FILE *f, const char *k, int v) {
    if (v < 0) fprintf(f, ",\"%s\":null", k);
    else fprintf(f, ",\"%s\":%d", k, v ? 1 : 0);
}

void winprobe_json_part(FILE *f, const WpPart *p) {
    static const char *const kinds[] = { "", "windows", "recovery", "data", "encrypted", "unknown" };
    if (!p || p->kind <= WPK_NONE || p->kind > WPK_UNKNOWN) return;
    fprintf(f, ",\"win\":\"%s\",\"enc\":\"%s\"", kinds[p->kind], p->bitlocker ? "bitlocker" : "");
    tri(f, "hib", p->hib);
    tri(f, "dirty", p->dirty);
}

void winprobe_json_disk(FILE *f, const WpDisk *d) {
    fprintf(f, ",\"windows\":%s,\"warnings\":[", d->windows ? "true" : "false");
    int first = 1;
    for (unsigned i = 0; i < 4; i++)
        if (d->warn & (1u << i)) { fprintf(f, "%s\"W%u\"", first ? "" : ",", i + 1); first = 0; }
    fputc(']', f);
}

int winprobe_acks_parse(const char *s, unsigned *mask) {
    *mask = 0;
    if (!s) return 0;
    if (strlen(s) > 256) return -1;
    for (const char *c = s; *c;) {
        if (*c == ' ' || *c == '[' || *c == ']' || *c == ',' || *c == '"') { c++; continue; }
        if (c[0] != 'W' || c[1] < '1' || c[1] > '4' || isalnum((unsigned char)c[2])) return -1;
        unsigned bit = 1u << (c[1] - '1');
        if (*mask & bit) return -1;
        *mask |= bit;
        c += 2;
    }
    return 0;
}

const char *winprobe_acks_check(const WpDisk *d, const char *acks) {
    unsigned m;
    if (winprobe_acks_parse(acks, &m) || m != d->warn) return "install.warningNotAcknowledged";
    return NULL;
}
