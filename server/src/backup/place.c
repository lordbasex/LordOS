/* place.c — the folders outside the home that a backup reads, and the disks it is written on (place.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "place.h"
#include "engine.h"
#include "../errcode.h"
#include "../safe/safelist.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <unistd.h>

const char *bkp_sys = "/sys", *bkp_mounts = "/proc/self/mountinfo", *bkp_uuids = "/dev/disk/by-uuid";

static char person_home[PATH_MAX], person_media[PATH_MAX];

/* why not. GONE is the only one that is "away" */
enum { FINE, GONE, ELSEWHERE, NOTLOCAL, NOID, HASHOME, SYSTEM, INSAFE, ISBACKUP, NOTYOURS, READONLY, WHYS };
static const char *const codes[WHYS][2] = {             /* a source's, a destination's */
    [GONE] = { "backup.placeAway", "backup.destMissing" },
    [ELSEWHERE] = { "backup.sourceElsewhere", "backup.destOutside" },
    [NOTLOCAL] = { "backup.sourceNotLocal", "backup.destOutside" },
    [NOID] = { "backup.diskNoId", "backup.diskNoId" },
    [HASHOME] = { "backup.sourceHasHome", "backup.destInHome" },
    [SYSTEM] = { "backup.sourceSystem", "backup.destOutside" },
    [INSAFE] = { "backup.sourceInSafe", "backup.destOutside" },
    [ISBACKUP] = { "backup.sourceIsBackup", "backup.destOutside" },
    [NOTYOURS] = { "backup.sourceNotYours", "backup.destNotYours" },
    [READONLY] = { "backup.sourceUnreadable", "backup.destUnwritable" },
};
static int say(int why, int dest, char *err, size_t en) {
    if (err && en) err[0] = 0;
    if (why != FINE && err && en) lerr_set(err, en, codes[why][!!dest], NULL);
    return why == FINE ? BKP_OK : why == GONE ? BKP_AWAY : BKP_REFUSED;
}

static int fmt(char *out, size_t n, const char *f, ...) __attribute__((format(printf, 3, 4)));
static int fmt(char *out, size_t n, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int r = vsnprintf(out, n, f, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= n) { out[0] = 0; return -1; }
    return 0;
}

/* p is root, or in it. "" is the top of everything */
static int in(const char *p, const char *root) {
    size_t n = strlen(root);
    return !n || !strcmp(root, "/") || (!strncmp(p, root, n) && (!p[n] || p[n] == '/'));
}

/* ---- the mounts of this computer ---- */

typedef struct { unsigned long long id; dev_t dev; char *root, *point, *type, *src, *line; } Mnt;
typedef struct { Mnt *v; int n; } Mnts;

static void mounts_free(Mnts *t) {
    for (int i = 0; i < t->n; i++) free(t->v[i].line);
    free(t->v);
    memset(t, 0, sizeof *t);
}

static char *unescape(char *s) {
    char *o = s, *r = s;
    for (; *r; r++) {
        if (r[0] == '\\' && r[1] >= '0' && r[1] <= '3' && r[2] >= '0' && r[2] <= '7' && r[3] >= '0' && r[3] <= '7') {
            *o++ = (char)((r[1] - '0') * 64 + (r[2] - '0') * 8 + (r[3] - '0'));
            r += 3;
        } else *o++ = *r;
    }
    *o = 0;
    return s;
}

/* "36 35 98:0 /root /point rw,noatime master:1 - ext4 /dev/sda1 rw" */
static int mounts_read(Mnts *t) {
    char *line = NULL;
    size_t cap = 0;
    int bad = 0;
    memset(t, 0, sizeof *t);
    FILE *f = fopen(bkp_mounts, "re");
    if (!f) return -1;
    while (getline(&line, &cap, f) > 0) {
        Mnt m = { 0 };
        unsigned ma, mi;
        char *next = line, *w[5], *dash = strstr(line, " - ");
        if (!dash) continue;
        *dash = 0;
        for (int i = 0; i < 5; i++) w[i] = strsep(&next, " ");
        if (!w[4] || sscanf(w[0], "%llu", &m.id) != 1 || sscanf(w[2], "%u:%u", &ma, &mi) != 2) continue;
        next = dash + 3;
        m.type = strsep(&next, " ");
        m.src = strsep(&next, " \n");
        if (!m.src) continue;
        m.dev = makedev(ma, mi);
        m.root = unescape(w[3]);
        m.point = unescape(w[4]);
        unescape(m.src);
        m.line = line;                  /* its texts are in it */
        line = NULL;
        cap = 0;
        Mnt *v = realloc(t->v, sizeof *v * (size_t)(t->n + 1));
        if (!v) { free(m.line); bad = 1; break; }
        t->v = v;
        v[t->n++] = m;
    }
    bad |= ferror(f);
    free(line);
    fclose(f);
    if (bad) mounts_free(t);
    return bad ? -1 : 0;
}

/* the one a path is on, by the table alone: the last of those whose point is deepest */
static const Mnt *covering(const Mnts *t, const char *path) {
    const Mnt *b = NULL;
    for (int i = 0; i < t->n; i++) if (in(path, t->v[i].point) && (!b || strlen(t->v[i].point) >= strlen(b->point))) b = &t->v[i];
    return b;
}

/* The disks' own file systems: the name in the table and what fstatfs says. All of FUSE has the same number, so there it is the
 * name that tells a disk (fuseblk: ntfs-3g) from a network or a cloud */
static const struct { const char *type; unsigned long magic; } locals[] = {
    { "ext4", 0xEF53 }, { "ext3", 0xEF53 }, { "ext2", 0xEF53 }, { "xfs", 0x58465342 }, { "btrfs", 0x9123683E }, { "f2fs", 0xF2F52010 },
    { "bcachefs", 0xCA451A4E }, { "zfs", 0x2FC12FC1 }, { "exfat", 0x2011BAB0 }, { "vfat", 0x4D44 }, { "msdos", 0x4D44 }, { "ntfs3", 0x7366746E },
    { "fuseblk", 0x65735546 },
};
static unsigned long local_magic(const char *type) {
    for (size_t i = 0; i < sizeof locals / sizeof *locals; i++) if (!strcmp(type, locals[i].type)) return locals[i].magic;
    return strncmp(type, "fuseblk.", 8) ? 0 : 0x65735546;
}
static int is_btrfs(const Mnt *m) { return !strcmp(m->type, "btrfs"); }

/* ---- the devices, from /sys ---- */

static dev_t read_dev(const char *path) {
    char b[32];
    unsigned ma, mi;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t r = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
    if (fd >= 0) close(fd);
    if (r <= 0) return 0;
    b[r] = 0;
    return sscanf(b, "%u:%u", &ma, &mi) == 2 ? makedev(ma, mi) : 0;
}

/* "sda1", "dm-0": 0 and its name, -1 the kernel has no such disk */
static int dev_name(dev_t dev, char *out, size_t n) {
    char p[PATH_MAX], l[PATH_MAX];
    if (fmt(p, sizeof p, "%s/dev/block/%u:%u", bkp_sys, major(dev), minor(dev))) return -1;
    ssize_t r = readlink(p, l, sizeof l - 1);
    if (r <= 0) return -1;
    l[r] = 0;
    char *b = strrchr(l, '/');
    return fmt(out, n, "%s", b ? b + 1 : l);
}

/* "/dev/mapper/data", "/dev/sda1" */
static dev_t src_dev(const char *src) {
    char real[PATH_MAX], p[PATH_MAX];
    if (strncmp(src, "/dev/", 5)) return 0;
    const char *b = strrchr(realpath(src, real) ? real : src, '/') + 1;
    return !b[0] || fmt(p, sizeof p, "%s/class/block/%s/dev", bkp_sys, b) ? 0 : read_dev(p);
}

/* a mount's disk. In Btrfs neither the table's number nor stat's is a disk's */
static dev_t mnt_dev(const Mnt *m) {
    char name[256];
    dev_t d = is_btrfs(m) ? src_dev(m->src) : m->dev;
    return d && !dev_name(d, name, sizeof name) ? d : 0;
}

/* The devices of the file system that is on dev: itself, and in Btrfs and bcachefs the rest. -1: some can't be told */
static int members(const Mnts *t, dev_t dev, dev_t *v, int max) {
    char name[256], p[PATH_MAX];
    int n = 0, bad = 0;
    v[n++] = dev;
    if (dev_name(dev, name, sizeof name)) return -1;
    fmt(p, sizeof p, "%s/fs/btrfs", bkp_sys);
    DIR *d = opendir(p);
    for (struct dirent *e; d && (e = readdir(d));) {
        if (e->d_name[0] == '.' || fmt(p, sizeof p, "%s/fs/btrfs/%s/devices/%s", bkp_sys, e->d_name, name) || access(p, F_OK)) continue;
        fmt(p, sizeof p, "%s/fs/btrfs/%s/devices", bkp_sys, e->d_name);
        DIR *s = opendir(p);
        for (struct dirent *x; s && (x = readdir(s));) {
            if (x->d_name[0] == '.' || !strcmp(x->d_name, name)) continue;
            dev_t o = fmt(p, sizeof p, "%s/fs/btrfs/%s/devices/%s/dev", bkp_sys, e->d_name, x->d_name) ? 0 : read_dev(p);
            if (!o || n == max) bad = 1; else v[n++] = o;
        }
        if (s) closedir(s); else bad = 1;
    }
    if (d) closedir(d);
    for (int i = 0; i < t->n; i++) {                        /* "/dev/sda1:/dev/sdb1" */
        if (strcmp(t->v[i].type, "bcachefs") || t->v[i].dev != dev || !strchr(t->v[i].src, ':')) continue;
        char *all = strdup(t->v[i].src), *next = all;
        if (!all) bad = 1;
        for (char *s; next && (s = strsep(&next, ":"));) {
            dev_t o = src_dev(s);
            if (!o || n == max) bad = 1; else if (o != dev) v[n++] = o;
        }
        free(all);
        break;
    }
    return bad ? -n : n;
}

enum { DISK_UNKNOWN = 1, DISK_SAFE = 2, DISK_FAR = 4 };

/* Down from a device to the physical disks it is on, all added to g. What was met: DISK_ flags. FAR: a network has a part of it */
static int down(const Mnts *t, dev_t dev, int depth, BkGroup *g) {
    char name[256], p[PATH_MAX], b[PATH_MAX];
    if (depth > 12 || dev_name(dev, name, sizeof name)) return DISK_UNKNOWN;
    int r = safelist_dev(dev) ? DISK_SAFE : 0, below = 0;
    if (!strncmp(name, "nbd", 3) || !strncmp(name, "rbd", 3) || !strncmp(name, "etherd!", 7)) r |= DISK_FAR;
    fmt(p, sizeof p, "%s/dev/block/%u:%u/partition", bkp_sys, major(dev), minor(dev));
    if (!access(p, F_OK)) {
        fmt(p, sizeof p, "%s/dev/block/%u:%u/../dev", bkp_sys, major(dev), minor(dev));
        dev_t up = read_dev(p);
        return up ? r | down(t, up, depth + 1, g) : r | DISK_UNKNOWN;
    }
    fmt(p, sizeof p, "%s/dev/block/%u:%u/slaves", bkp_sys, major(dev), minor(dev));
    DIR *d = opendir(p);
    for (struct dirent *e; d && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        dev_t s = fmt(p, sizeof p, "%s/dev/block/%u:%u/slaves/%s/dev", bkp_sys, major(dev), minor(dev), e->d_name) ? 0 : read_dev(p);
        r |= s ? down(t, s, depth + 1, g) : DISK_UNKNOWN;
        below++;
    }
    if (d) closedir(d);
    if (below) return r;
    if (!strncmp(name, "loop", 4)) {                        /* a file on another disk, found by the table: that disk isn't touched */
        fmt(p, sizeof p, "%s/dev/block/%u:%u/loop/backing_file", bkp_sys, major(dev), minor(dev));
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        ssize_t n = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
        if (fd >= 0) close(fd);
        b[n > 0 ? n : 0] = 0;
        b[strcspn(b, "\n")] = 0;
        const Mnt *m = b[0] == '/' ? covering(t, b) : NULL;
        if (!m) return r | DISK_UNKNOWN;
        if (!local_magic(m->type)) return r | DISK_UNKNOWN | DISK_FAR;
        dev_t v[BKG_DISKS], on = mnt_dev(m);
        int k = on ? members(t, on, v, BKG_DISKS) : 0;
        if (k <= 0) r |= DISK_UNKNOWN;
        for (int i = 0; i < abs(k); i++) r |= down(t, v[i], depth + 1, g);
        return r;
    }
    if (!strncmp(name, "dm-", 3)) return r | DISK_UNKNOWN;  /* it has no disk below any more */
    for (int i = 0; i < g->n; i++) if (g->disk[i] == dev) return r;
    if (g->n == BKG_DISKS) return r | DISK_UNKNOWN;
    g->disk[g->n++] = dev;
    return r;
}

static int disks(const Mnts *t, dev_t dev, BkGroup *g) {
    dev_t v[BKG_DISKS];
    memset(g, 0, sizeof *g);
    int k = members(t, dev, v, BKG_DISKS), r = k < 0 ? DISK_UNKNOWN : 0;
    for (int i = 0; i < abs(k); i++) r |= down(t, v[i], 0, g);
    g->unknown = !g->n || (r & DISK_UNKNOWN);
    return r;
}

int bkp_group(dev_t disk, BkGroup *out) {
    Mnts t;
    if (mounts_read(&t)) { memset(out, 0, sizeof *out); return out->unknown = 1; }
    disks(&t, disk, out);
    mounts_free(&t);
    return out->unknown;
}

/* the id of the file system on dev: the name in by-uuid that leads to one of its devices. "": none */
static void uuid_of(const Mnts *t, dev_t dev, char *out, size_t n) {
    dev_t v[BKG_DISKS];
    char name[256], p[PATH_MAX], l[PATH_MAX];
    int k = abs(members(t, dev, v, BKG_DISKS));
    out[0] = 0;
    DIR *d = opendir(bkp_uuids);
    for (struct dirent *e; d && !out[0] && (e = readdir(d));) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= n || fmt(p, sizeof p, "%s/%s", bkp_uuids, e->d_name)) continue;
        ssize_t r = readlink(p, l, sizeof l - 1);
        if (r <= 0) continue;
        l[r] = 0;
        const char *b = strrchr(l, '/');
        for (int i = 0; i < k && !out[0]; i++) if (!dev_name(v[i], name, sizeof name) && !strcmp(b ? b + 1 : l, name)) fmt(out, n, "%s", e->d_name);
    }
    if (d) closedir(d);
}

/* ---- what was opened ---- */

static int open_at(int dir, const char *path, unsigned long long resolve) {
    struct open_how how = { .flags = O_PATH | O_CLOEXEC, .resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS | resolve };
    return (int)syscall(SYS_openat2, dir, path, &how, sizeof how);
}
static int why_errno(int e) { return e == ELOOP || e == EXDEV ? ELSEWHERE : e == EACCES || e == EPERM ? NOTYOURS : GONE; }

static int mnt_id(int fd, unsigned long long *id) {
    struct statx x;
    if (statx(fd, "", AT_EMPTY_PATH | AT_STATX_DONT_SYNC, STATX_MNT_ID, &x) || !(x.stx_mask & STATX_MNT_ID)) return -1;
    *id = x.stx_mnt_id;
    return 0;
}

typedef struct { const Mnt *m; dev_t disk; char uuid[64], real[PATH_MAX], sub[PATH_MAX]; } Where;

/* Where a descriptor is now: its mount, its path, and its path inside the file system. The table is read again if its mount
 * is newer than it */
static int where(int fd, Mnts *t, Where *w) {
    unsigned long long id;
    char self[40];
    struct stat st;
    memset(w, 0, sizeof *w);
    snprintf(self, sizeof self, "/proc/self/fd/%d", fd);
    if (mnt_id(fd, &id)) return -1;
    for (int again = 0; !w->m && again < 2; again++) {
        if (again) { mounts_free(t); if (mounts_read(t)) return -1; }
        for (int i = 0; i < t->n; i++) if (t->v[i].id == id) w->m = &t->v[i];
    }
    ssize_t n = readlink(self, w->real, sizeof w->real - 1);
    if (!w->m || n <= 0 || fstat(fd, &st) || !st.st_nlink) return -1;
    w->real[n] = 0;
    if (w->real[0] != '/' || !in(w->real, w->m->point)) return -1;
    const char *rest = w->real + (strcmp(w->m->point, "/") ? strlen(w->m->point) : 0), *root = strcmp(w->m->root, "/") ? w->m->root + 1 : "";
    while (*rest == '/') rest++;
    if (fmt(w->sub, sizeof w->sub, "%s%s%s", root, root[0] && rest[0] ? "/" : "", rest)) return -1;
    if (local_magic(w->m->type) && (w->disk = mnt_dev(w->m))) uuid_of(t, w->disk, w->uuid, sizeof w->uuid);
    return 0;
}

/* The mount shows a folder of its file system under another name (mount --bind) and not all of it. In Btrfs a subvolume is
 * mounted the same way: its top has the number 256 */
static int is_bind(const Mnt *m) {
    unsigned long long id;
    struct stat st;
    if (!strcmp(m->root, "/")) return 0;
    if (!is_btrfs(m)) return 1;
    int fd = open_at(AT_FDCWD, m->point, 0), r = fd < 0 || mnt_id(fd, &id) || id != m->id || fstat(fd, &st) || st.st_ino != 256;
    if (fd >= 0) close(fd);
    return r;
}

/* The system: a mount at one of its places, or a disk that is also there (all of the disk of "/", mounted once more) */
static int is_system(const Mnts *t, const Where *w) {
    static const char *const own[] = { "/usr", "/etc", "/var", "/boot", "/efi", "/opt", "/root", "/home", NULL };
    static const char *const run[] = { "/tmp", "/proc", "/sys", "/dev", "/run", NULL };
    const char *at = w->m->point;
    for (int i = 0; run[i]; i++) if (in(at, run[i]) && !(in(at, person_media) && strcmp(at, person_media))) return 1;
    for (int i = 0; i < t->n; i++) {
        const Mnt *m = &t->v[i];
        int sys = !strcmp(m->point, "/");
        for (int j = 0; own[j] && !sys; j++) sys = in(m->point, own[j]);
        if (!sys || (in(m->point, person_home) && strcmp(m->point, person_home))) continue;
        if (m->id == w->m->id || (m->dev == w->m->dev && in(w->sub, strcmp(m->root, "/") ? m->root + 1 : ""))) return 1;
    }
    return 0;
}

/* It is the home, in it, or has it inside, by any name: by where both are in the file system, which ".." can't tell from the
 * top of a mount */
static int is_home(int fd, const Where *w, int dest) {
    struct stat st, h;
    int hfd = open(person_home, O_PATH | O_DIRECTORY | O_CLOEXEC), r = 1;
    Mnts own;                           /* one of its own: where() may read it again, and w points into the other */
    Where *hw = malloc(sizeof *hw);
    if (hw && hfd >= 0 && !fstat(hfd, &h) && !fstat(fd, &st)) {
        if (h.st_dev != st.st_dev) r = 0;
        else if (!mounts_read(&own)) {
            if (!where(hfd, &own, hw)) r = in(w->sub, hw->sub) || (!dest && in(hw->sub, w->sub));
            mounts_free(&own);
        }
    }
    if (hfd >= 0) close(hfd);
    free(hw);
    return r;
}

static int has_backups(const char *path) {
    size_t n = strlen(BK_DIRNAME);
    for (const char *s = path; *s; s += strcspn(s, "/")) {
        while (*s == '/') s++;
        if (strcspn(s, "/") == n && !strncasecmp(s, BK_DIRNAME, n)) return 1;      /* FAT, exFAT and NTFS don't tell capitals */
    }
    return 0;
}

/* a folder of the person's; only_theirs: where nobody else may write (an access list shows in the group's permission) */
static int not_theirs(const struct stat *st, int only_theirs) { return st->st_uid != geteuid() || (only_theirs && (st->st_mode & (S_IWGRP | S_IWOTH))); }

/* The table of 17.3, all of it on fd. The order is only which reason is said */
static int judge(int fd, int dest, Mnts *t, const Where *w) {
    struct statfs fs;
    struct stat st;
    BkGroup g;
    unsigned long magic = local_magic(w->m->type);
    if (!magic || fstatfs(fd, &fs) || (unsigned long)fs.f_type != magic || !w->disk) return NOTLOCAL;
    int d = disks(t, w->disk, &g);
    if (d & DISK_FAR) return NOTLOCAL;
    if (d & DISK_SAFE) return INSAFE;
    if (is_home(fd, w, dest)) return HASHOME;
    if (is_system(t, w)) return SYSTEM;
    if (is_bind(w->m)) return ELSEWHERE;
    if (has_backups(w->sub) || has_backups(w->real)) return ISBACKUP;
    if (fstat(fd, &st) || !(S_ISDIR(st.st_mode) || (!dest && S_ISREG(st.st_mode)))) return GONE;
    if (not_theirs(&st, dest)) return NOTYOURS;
    if (!w->uuid[0]) return NOID;
    if (dest && faccessat(fd, "", W_OK | X_OK, AT_EMPTY_PATH | AT_EACCESS)) return READONLY;
    return FINE;
}

int bkp_person(const char *home, const char *user) {
    person_home[0] = person_media[0] = 0;
    if (!home || home[0] != '/' || !realpath(home, person_home) || !strcmp(person_home, "/")) { person_home[0] = 0; return -1; }
    return fmt(person_media, sizeof person_media, "/run/media/%s", user && user[0] && !strchr(user, '/') ? user : "-");
}

int bkp_choose(const char *path, int dest, BkpPlace *out, char *err, size_t en) {
    Mnts t = { 0 };
    char real[PATH_MAX];
    struct stat st;
    Where *w = malloc(sizeof *w);
    int fd = -1, why = GONE;
    if (!w || !person_home[0] || !path || path[0] != '/' || mounts_read(&t)) goto out;
    if (!realpath(path, real)) { why = why_errno(errno); goto out; }
    if ((fd = open_at(AT_FDCWD, real, 0)) < 0) { why = why_errno(errno); goto out; }
    if (where(fd, &t, w) || !bk_rel_valid(w->real + 1) || !bk_rel_valid(w->sub) || fstat(fd, &st)) goto out;
    if ((why = judge(fd, dest, &t, w)) != FINE) goto out;
    snprintf(out->path, sizeof out->path, "%s", w->real);
    snprintf(out->uuid, sizeof out->uuid, "%s", w->uuid);
    snprintf(out->sub, sizeof out->sub, "%s", w->sub);
    out->file = !S_ISDIR(st.st_mode);
out:
    if (fd >= 0) close(fd);
    mounts_free(&t);
    free(w);
    return say(why, dest, err, en);
}

/* fd is the place p: the same file system, the same folder in it. Otherwise GONE. It is closed when it isn't FINE */
static int settle(int fd, const BkpPlace *p, int dest, Mnts *t, Where *w, BkpOpen *out) {
    struct stat st;
    int why = GONE;
    if (!where(fd, t, w) && !strcmp(w->uuid, p->uuid) && !strcmp(w->sub, p->sub) && !fstat(fd, &st) && !S_ISDIR(st.st_mode) == !!p->file) why = judge(fd, dest, t, w);
    if (why != FINE) { close(fd); return why; }
    out->fd = fd;
    out->dev = st.st_dev;
    out->disk = w->disk;
    snprintf(out->real, sizeof out->real, "%s", w->real);
    return FINE;
}

int bkp_open(const BkpPlace *p, int dest, BkpOpen *out, char *err, size_t en) {
    Mnts t = { 0 }, look = { 0 };
    char id[64];
    Where *w = malloc(sizeof *w);
    int why = GONE, fd;
    memset(out, 0, sizeof *out);
    out->fd = -1;
    if (!w || !person_home[0] || p->path[0] != '/' || !bk_rel_valid(p->path + 1) || !bk_rel_valid(p->sub) || !p->uuid[0] || mounts_read(&t) || mounts_read(&look)) goto out;
    /* a network mount in its place isn't touched: one that doesn't answer holds whoever asks */
    const Mnt *c = covering(&t, p->path);
    if (!c || !local_magic(c->type)) why = c ? NOTLOCAL : GONE;
    else if ((fd = open_at(AT_FDCWD, p->path, 0)) < 0) why = why_errno(errno);
    else why = settle(fd, p, dest, &t, w, out);
    if (why == FINE) goto out;
    /* wherever its disk is now. The tables say which mount it is, and only that one is opened */
    for (int i = 0; i < look.n; i++) {
        const Mnt *m = &look.v[i];
        const char *root = strcmp(m->root, "/") ? m->root + 1 : "";
        dev_t dev = local_magic(m->type) && in(p->sub, root) ? mnt_dev(m) : 0;
        if (dev) uuid_of(&look, dev, id, sizeof id);
        if (!dev || strcmp(id, p->uuid)) continue;
        if (covering(&look, m->point) != m) continue;                           /* another one is over it, maybe of a network: not touched */
        const char *rel = p->sub + strlen(root);
        unsigned long long on;
        int top = open_at(AT_FDCWD, m->point, 0), r;
        while (*rel == '/') rel++;
        if (top < 0) continue;
        if (mnt_id(top, &on) || on != m->id) { close(top); continue; }          /* or has come since */
        if (rel[0]) {
            fd = open_at(top, rel, RESOLVE_BENEATH | RESOLVE_NO_XDEV);
            r = fd < 0 ? why_errno(errno) : FINE;
            close(top);
        } else { fd = top; r = FINE; }
        if (r == FINE) r = settle(fd, p, dest, &t, w, out);
        if (r == FINE || why == GONE) why = r;
        if (r == FINE) break;
    }
out:
    mounts_free(&t);
    mounts_free(&look);
    free(w);
    return say(why, dest, err, en);
}

int bkp_dest_folder(const BkpOpen *d, const char *name, int make, char *err, size_t en) {
    const char *const step[] = { BK_DIRNAME, name };
    unsigned long long top, id;
    struct stat st;
    int fd = d->fd, why = FINE;
    if (!name || !name[0] || name[0] == '.' || strchr(name, '/') || !bk_rel_valid(name) || fd < 0 || mnt_id(fd, &top)) { say(GONE, 1, err, en); return -1; }
    for (int i = 0; i < 2 && why == FINE; i++) {
        int next = -1;
        if (make && mkdirat(fd, step[i], 0700) && errno != EEXIST) why = READONLY;
        else if ((next = openat(fd, step[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)) < 0) why = errno == ENOENT ? GONE : NOTYOURS;
        else if (fstat(next, &st) || mnt_id(next, &id) || id != top || not_theirs(&st, 1)) why = NOTYOURS;
        if (fd != d->fd) close(fd);
        fd = next;
    }
    say(why, 1, err, en);
    if (why != FINE && fd >= 0 && fd != d->fd) close(fd);
    return why == FINE ? fd : -1;
}
