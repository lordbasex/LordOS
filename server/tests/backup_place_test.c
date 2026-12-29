/* backup_place_test.c — backup/place.c (docs/BACKUP-JOBS.md 17.3): each rule, on folders that are really opened.
 *
 * The first part needs nothing: the physical disks under a device, with a /sys, a table of mounts and ids made up here. The
 * second one makes a user and a mount namespace, and in it an empty root of its own: nothing of this computer's disks is there. Its
 * mounts are real (ids, roots, points, one over another), of tmpfs, since only the system's root can mount a disk; what a tmpfs
 * can't be is told by the wrapped calls: the type and the number of the disk in the table, and what fstatfs says.
 *
 * The races: every call by which place.c looks at a disk is wrapped, and the folder is changed for another one before the
 * first, the second... until there is no call left. Whatever is given in the end has to be the folder itself.
 * 77: it can't make the namespace; the first part was run. */
#include "../src/backup/place.h"
#include "../src/safe/safelist.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, failed;
static void ok(int c, const char *f, ...) __attribute__((format(printf, 2, 3)));
static void ok(int c, const char *f, ...) {
    va_list ap;
    checks++;
    if (c) return;
    failed++;
    va_start(ap, f);
    printf("  FAIL ");
    vprintf(f, ap);
    printf("\n");
    va_end(ap);
}

/* ---- the wrapped calls ---- */

static struct Disk { char src[64], type[32]; unsigned long magic; dev_t shown, st; } known[64];
static int nknown;
static ino_t other_ino, top_ino;                /* belongs to somebody else; is the top of a Btrfs subvolume */
static dev_t other_dev;
static int calls, at_call, touched;             /* at_call: change() before that one. touched: openat2 calls */
static void (*change)(void);
static __thread int inside;
static void step(void) {
    if (inside || !change) return;
    if (++calls == at_call) { inside = 1; change(); inside = 0; }
}

FILE *__real_fopen(const char *p, const char *m);
FILE *__wrap_fopen(const char *p, const char *m);
FILE *__wrap_fopen(const char *p, const char *m) {
    if (strcmp(p, "/proc/self/mountinfo")) return __real_fopen(p, m);
    step();
    FILE *f = __real_fopen(p, m), *o = tmpfile();
    char *l = NULL;
    size_t cap = 0;
    while (f && o && getline(&l, &cap, f) > 0) {
        unsigned id, up, ma, mi;
        int n = 0;
        char *d = strstr(l, " - "), type[64], src[256];
        struct Disk *k = NULL;
        if (!d || sscanf(l, "%u %u %u:%u%n", &id, &up, &ma, &mi, &n) != 4 || sscanf(d + 3, "%63s %255s", type, src) != 2) continue;
        for (int i = nknown - 1; i >= 0 && !k; i--) if (known[i].st == makedev(ma, mi)) k = &known[i];
        if (!k) { fputs(l, o); continue; }
        *d = 0;
        dev_t s = k->shown ? k->shown : k->st;
        fprintf(o, "%u %u %u:%u%s - %s %s rw\n", id, up, major(s), minor(s), l + n, k->type, k->src);
    }
    free(l);
    if (f) fclose(f);
    if (o) rewind(o);
    return o;
}
int __real_fstat(int fd, struct stat *st);
int __wrap_fstat(int fd, struct stat *st);
int __wrap_fstat(int fd, struct stat *st) {
    step();
    int r = __real_fstat(fd, st);
    if (!r && other_ino && st->st_ino == other_ino && st->st_dev == other_dev) st->st_uid = 1001;
    if (!r && top_ino && st->st_ino == top_ino) st->st_ino = 256;
    return r;
}
int __real_fstatfs(int fd, struct statfs *s);
int __wrap_fstatfs(int fd, struct statfs *s);
int __wrap_fstatfs(int fd, struct statfs *s) {
    struct stat st;
    step();
    int r = __real_fstatfs(fd, s);
    if (r || __real_fstat(fd, &st)) return -1;
    for (int i = nknown - 1; i >= 0; i--) if (known[i].st == st.st_dev) { s->f_type = (__typeof__(s->f_type))known[i].magic; break; }
    return 0;
}
long __real_syscall(long n, long a, long b, long c, long d, long e, long f);
long __wrap_syscall(long n, long a, long b, long c, long d, long e, long f);
long __wrap_syscall(long n, long a, long b, long c, long d, long e, long f) { step(); if (n == SYS_openat2) touched++; return __real_syscall(n, a, b, c, d, e, f); }
int __real_statx(int d, const char *p, int fl, unsigned m, struct statx *x);
int __wrap_statx(int d, const char *p, int fl, unsigned m, struct statx *x);
int __wrap_statx(int d, const char *p, int fl, unsigned m, struct statx *x) { step(); return __real_statx(d, p, fl, m, x); }
char *__real_realpath(const char *p, char *o);
char *__wrap_realpath(const char *p, char *o);
char *__wrap_realpath(const char *p, char *o) { step(); return __real_realpath(p, o); }
ssize_t __real_readlink(const char *p, char *o, size_t n);
ssize_t __wrap_readlink(const char *p, char *o, size_t n);
ssize_t __wrap_readlink(const char *p, char *o, size_t n) { if (!strncmp(p, "/proc/", 6)) step(); return __real_readlink(p, o, n); }
int __real_mkdirat(int d, const char *p, mode_t m);
int __wrap_mkdirat(int d, const char *p, mode_t m);
int __wrap_mkdirat(int d, const char *p, mode_t m) { step(); return __real_mkdirat(d, p, m); }
int __real_openat(int d, const char *p, int fl, ...);
int __wrap_openat(int d, const char *p, int fl, ...);
int __wrap_openat(int d, const char *p, int fl, ...) { step(); return __real_openat(d, p, fl); }
int __real_faccessat(int d, const char *p, int m, int fl);
int __wrap_faccessat(int d, const char *p, int m, int fl);
int __wrap_faccessat(int d, const char *p, int m, int fl) { step(); return __real_faccessat(d, p, m, fl); }

/* ---- a /sys made up ---- */

static char S[512];                             /* "" or a folder */
static void mk(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void mk(const char *f, ...) {            /* mkdir -p */
    char p[PATH_MAX];
    va_list ap;
    va_start(ap, f);
    vsnprintf(p, sizeof p, f, ap);
    va_end(ap);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    if (mkdir(p, 0755) && errno != EEXIST) { printf("mkdir %s: %s\n", p, strerror(errno)); exit(1); }
}
static void put(const char *text, const char *f, ...) __attribute__((format(printf, 2, 3)));
static void put(const char *text, const char *f, ...) {
    char p[PATH_MAX];
    va_list ap;
    va_start(ap, f);
    vsnprintf(p, sizeof p, f, ap);
    va_end(ap);
    FILE *o = __real_fopen(p, "w");
    if (!o) { printf("%s: %s\n", p, strerror(errno)); exit(1); }
    fputs(text, o);
    fclose(o);
}
static void ln(const char *to, const char *f, ...) __attribute__((format(printf, 2, 3)));
static void ln(const char *to, const char *f, ...) {
    char p[PATH_MAX];
    va_list ap;
    va_start(ap, f);
    vsnprintf(p, sizeof p, f, ap);
    va_end(ap);
    unlink(p);
    if (symlink(to, p)) { printf("symlink %s: %s\n", p, strerror(errno)); exit(1); }
}
/* path below /sys/devices, whose last part is the name; its number; whether it is a partition */
static void blk(const char *path, unsigned ma, unsigned mi, int part) {
    char t[PATH_MAX];
    mk("%s/sys/devices/%s", S, path);
    mk("%s/sys/dev/block", S);
    mk("%s/sys/class/block", S);
    snprintf(t, sizeof t, "%u:%u\n", ma, mi);
    put(t, "%s/sys/devices/%s/dev", S, path);
    if (part) put("1\n", "%s/sys/devices/%s/partition", S, path); else mk("%s/sys/devices/%s/slaves", S, path);
    snprintf(t, sizeof t, "../../devices/%s", path);
    ln(t, "%s/sys/dev/block/%u:%u", S, ma, mi);
    ln(t, "%s/sys/class/block/%s", S, strrchr(path, '/') + 1);
}
static void slave(const char *of, const char *on) {
    char t[PATH_MAX];
    snprintf(t, sizeof t, "%s/sys/devices/%s", S, on);
    ln(t, "%s/sys/devices/%s/slaves/%s", S, of, strrchr(on, '/') + 1);
}
static void id(const char *uuid, const char *name) {
    char t[PATH_MAX];
    mk("%s/uuids", S);
    snprintf(t, sizeof t, "../../%s", name);
    ln(t, "%s/uuids/%s", S, uuid);
}

#define U_ROOT "aaaaaaaa-0000-4000-8000-000000000001"
#define U_DATA "0f3c2a1e-5b77-4c1d-9a51-2f6c1e0b7d42"
#define U_PROJ "77AC-21F0"
static void sys_make(void) {
    static char p[3][600];
    blk("pci0/block/sda", 8, 0, 0); blk("pci0/block/sda/sda1", 8, 1, 1); blk("pci0/block/sda/sda2", 8, 2, 1);
    blk("pci0/usb1/block/sdb", 8, 16, 0); blk("pci0/usb1/block/sdb/sdb1", 8, 17, 1); blk("pci0/usb1/block/sdb/sdb2", 8, 18, 1);
    blk("pci0/block/sdc", 8, 32, 0); blk("pci0/block/sdc/sdc1", 8, 33, 1);
    blk("pci0/block/sdd", 8, 48, 0);            /* a disk without partitions */
    blk("virtual/block/dm-0", 253, 0, 0);       /* LUKS on sdb2 */
    mk("%s/sys/devices/virtual/block/dm-0/dm", S); put("CRYPT-LUKS2-0011\n", "%s/sys/devices/virtual/block/dm-0/dm/uuid", S);
    slave("virtual/block/dm-0", "pci0/usb1/block/sdb/sdb2");
    blk("virtual/block/dm-1", 253, 1, 0); slave("virtual/block/dm-1", "virtual/block/dm-0");       /* LVM on it */
    blk("virtual/block/dm-2", 253, 2, 0);       /* LVM on two disks */
    slave("virtual/block/dm-2", "pci0/block/sdc/sdc1"); slave("virtual/block/dm-2", "pci0/block/sdd");
    blk("virtual/block/md0", 9, 0, 0); blk("virtual/block/md0/md0p1", 259, 9, 1);                  /* RAID, with a partition */
    slave("virtual/block/md0", "pci0/block/sda/sda1"); slave("virtual/block/md0", "pci0/block/sdc/sdc1");
    blk("virtual/block/dm-3", 253, 3, 0);       /* its disk is gone */
    blk("virtual/block/nbd0", 43, 0, 0); blk("virtual/block/nbd0/nbd0p1", 43, 1, 1);
    blk("virtual/block/dm-4", 253, 4, 0); slave("virtual/block/dm-4", "virtual/block/nbd0");
    blk("virtual/block/loop0", 7, 0, 0); blk("virtual/block/loop1", 7, 1, 0); blk("virtual/block/loop2", 7, 2, 0); blk("virtual/block/loop3", 7, 3, 0);
    static const char *const file[3] = { "/media/ana/Data/disk.img", "/mnt/net/disk.img", "/media/ana/Safe/disk.img" };
    for (int i = 0; i < 3; i++) {
        mk("%s/sys/devices/virtual/block/loop%d/loop", S, i);
        snprintf(p[i], sizeof p[i], "%s\n", file[i]);
        put(p[i], "%s/sys/devices/virtual/block/loop%d/loop/backing_file", S, i);
    }
    blk("virtual/block/dm-5", 253, 5, 0);       /* an open safe, whose file is on the disk of "/" */
    blk("virtual/block/loop4", 7, 4, 0); mk("%s/sys/devices/virtual/block/loop4/loop", S);
    put("/home/ana/Safe.lordsafe\n", "%s/sys/devices/virtual/block/loop4/loop/backing_file", S);
    mk("%s/sys/devices/virtual/block/dm-5/dm", S); put("LORDSAFE-1000-8.2.77\n", "%s/sys/devices/virtual/block/dm-5/dm/uuid", S);
    slave("virtual/block/dm-5", "virtual/block/loop4");
    blk("pci1/block/sde", 8, 64, 0); blk("pci1/block/sdf", 8, 80, 0);                              /* Btrfs on two */
    mk("%s/sys/fs/btrfs/features", S);
    mk("%s/sys/fs/btrfs/bbbb-01/devices", S);
    static const char *const two[2] = { "pci1/block/sde", "pci1/block/sdf" };
    for (int i = 0; i < 2; i++) { snprintf(p[i], sizeof p[i], "%s/sys/devices/%s", S, two[i]); ln(p[i], "%s/sys/fs/btrfs/bbbb-01/devices/%s", S, strrchr(two[i], '/') + 1); }
    id(U_ROOT, "sda2"); id(U_DATA, "sdb1"); id(U_PROJ, "sdc1"); id("LUKS-1", "dm-0"); id("LVM-1", "dm-1"); id("SAFE-1", "dm-5"); id("bbbb-01", "sde");
    id("NBD-1", "nbd0p1"); id("NBD-2", "dm-4"); id("LOOP-0", "loop0"); id("LOOP-1", "loop1"); id("LOOP-2", "loop2");
    static char a[600], b[600];
    snprintf(a, sizeof a, "%s/sys", S); snprintf(b, sizeof b, "%s/uuids", S);
    bkp_sys = safelist_sys = a;
    bkp_uuids = b;
}

/* ---- groups: no namespace ---- */

static int grp(dev_t d, BkGroup *g, const dev_t *want, int n) {
    int r = bkp_group(d, g), hit = 0;
    for (int i = 0; i < n; i++) for (int j = 0; j < g->n; j++) hit += g->disk[j] == want[i];
    return r == g->unknown && g->n == n && hit == n;
}
#define G(d, ...) ({ const dev_t w_[] = { __VA_ARGS__ }; grp(d, &g, w_, (int)(sizeof w_ / sizeof *w_)); })
static void test_groups(void) {
    BkGroup g, h;
    static char m[600];
    snprintf(m, sizeof m, "%s/mounts", S);
    put("20 1 8:2 / / rw - ext4 /dev/sda2 rw\n"
        "21 20 8:17 / /media/ana/Data rw shared:3 - ext4 /dev/sdb1 rw\n"
        "22 20 0:50 / /mnt/net rw - nfs4 server:/x rw\n"
        "23 20 253:5 / /media/ana/Safe rw - ext4 /dev/dm-5 rw\n"
        "24 20 8:48 / /mnt/b\\040c rw - bcachefs /dev/sdd:/dev/sdc rw\n", "%s/mounts", S);
    bkp_mounts = m;
    dev_t sda = makedev(8, 0), sdb = makedev(8, 16), sdc = makedev(8, 32), sdd = makedev(8, 48), sde = makedev(8, 64), sdf = makedev(8, 80);
    ok(G(makedev(8, 17), sdb) && !g.unknown, "a partition is on its disk");
    ok(G(makedev(8, 18), sdb) && !g.unknown, "the other one too");
    h = g; bkp_group(makedev(8, 17), &g);
    ok(bkg_clash(&g, &h), "two partitions of a disk don't work at once");
    ok(G(makedev(253, 1), sdb) && !g.unknown && bkg_clash(&g, &h), "LVM on LUKS on a partition");
    ok(G(makedev(253, 2), sdc, sdd) && !g.unknown && !bkg_clash(&g, &h), "LVM on two disks");
    ok(G(makedev(259, 9), sda, sdc) && !g.unknown, "a partition of a RAID of two");
    bkp_group(makedev(253, 2), &h);
    ok(bkg_clash(&g, &h), "with one disk in common");
    ok(G(sde, sde, sdf) && !g.unknown, "Btrfs on two disks, by the first");
    ok(G(sdf, sde, sdf) && !g.unknown, "and by the second");
    ok(G(makedev(7, 0), sdb) && !g.unknown, "a loop: the disk its file is on");
    ok(G(sdd, sdd, sdc) && !g.unknown, "bcachefs on two disks");
    ok(bkp_group(makedev(7, 1), &g) == 1 && !g.n, "a loop with its file on the network: unknown");
    ok(bkp_group(makedev(7, 3), &g) == 1, "a loop without a file: unknown");
    ok(bkp_group(makedev(253, 3), &g) == 1, "a mapping without a disk: unknown");
    ok(bkp_group(makedev(0, 40), &g) == 1 && bkp_group(makedev(8, 99), &h) == 1 && bkg_clash(&g, &h), "no such device: unknown, and one at a time");
    ok(G(makedev(7, 2), sda) && !g.unknown, "a loop in a safe, whose file is on the first disk");
    bkp_mounts = "/nonexistent";
    ok(bkp_group(sda, &g) == 1, "without the table: unknown");
    bkp_mounts = "/proc/self/mountinfo";
}

/* ---- the namespace ---- */

static void disk(const char *point, const char *src, const char *type, unsigned long magic, dev_t shown) {
    struct stat st;
    mk("%s", point);
    if (mount(src, point, "tmpfs", 0, "mode=0755") || stat(point, &st)) { printf("mount %s: %s\n", point, strerror(errno)); exit(1); }
    struct Disk *k = &known[nknown++];
    if (nknown == 64) { printf("too many disks\n"); exit(1); }
    snprintf(k->src, sizeof k->src, "%s", src);
    snprintf(k->type, sizeof k->type, "%s", type);
    k->magic = magic; k->shown = shown; k->st = st.st_dev;
}
#define EXT 0xEF53
#define FUSE 0x65735546
#define BTR 0x9123683E
static void data(const char *at) { disk(at, "/dev/sdb1", "ext4", EXT, makedev(8, 17)); mk("%s/Code/sub", at); put("x", "%s/Code/a.c", at); put("y", "%s/plan.ods", at); mk("%s/Backup", at); }
static void off(const char *p) { if (umount2(p, MNT_DETACH)) printf("umount %s: %s\n", p, strerror(errno)); }
static void bind(const char *a, const char *b) { mk("%s", b); if (mount(a, b, NULL, MS_BIND, NULL)) { printf("bind %s: %s\n", b, strerror(errno)); exit(1); } }

static char e[512];
static const char *code(void) { static char c[64]; const char *s = strstr(e, "backup."); snprintf(c, sizeof c, "%.*s", s ? (int)strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.") : 0, s ? s : ""); return c; }
static BkpPlace P;
static int pick(const char *p, int dest) { memset(&P, 0, sizeof P); return bkp_choose(p, dest, &P, e, sizeof e); }
static void yes(const char *p, int dest, const char *uuid, const char *sub) {
    int r = pick(p, dest);
    ok(r == BKP_OK && !strcmp(P.uuid, uuid) && !strcmp(P.sub, sub) && !e[0], "%s (%s): %d %s, uuid %s, sub \"%s\"", p, dest ? "destination" : "source", r, code(), P.uuid, P.sub);
    BkpOpen o;
    struct stat a, b;
    r = bkp_open(&P, dest, &o, e, sizeof e);
    ok(r == BKP_OK && !stat(p, &a) && !__real_fstat(o.fd, &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev && o.dev == a.st_dev && !strcmp(o.real, P.path), "%s: opened as chosen: %d %s", p, r, code());
    if (o.fd >= 0) close(o.fd);
}
static void no(const char *p, int dest, const char *why) {
    int r = pick(p, dest);
    ok(r == BKP_REFUSED && !strcmp(code(), why) && !P.path[0], "%s (%s): %d %s, not %s", p, dest ? "destination" : "source", r, code(), why);
}
static int away(const BkpPlace *p, int want, const char *why) {
    BkpOpen o;
    int r = bkp_open(p, 0, &o, e, sizeof e), good = r == want && !strcmp(code(), why) && (want == BKP_OK) == (o.fd >= 0);
    if (o.fd >= 0) close(o.fd);
    return good;
}
static int entries(const char *p) { DIR *d = opendir(p); int n = 0; for (struct dirent *x; d && (x = readdir(d));) n += x->d_name[0] != '.' || x->d_name[1] > '.'; if (d) closedir(d); return n; }

static void test_accepted(void) {
    mk("/srv/ana");
    ok(pick("/srv/ana", 0) != BKP_OK, "before bkp_person nothing is taken");
    ok(bkp_person("/nowhere", "ana") == -1 && bkp_person("/", "ana") == -1 && !bkp_person("/home/ana", "ana"), "the person");
    data("/media/ana/Data");
    yes("/media/ana/Data/Code", 0, U_DATA, "Code");
    yes("/media/ana/Data", 0, U_DATA, "");
    yes("/media/ana/Data/plan.ods", 0, U_DATA, "plan.ods");
    ok(P.file == 1, "a file is told from a folder");
    yes("/media/ana/Data/Backup", 1, U_DATA, "Backup");
    ok(pick("/media/ana/Data/plan.ods", 1) != BKP_OK, "a file isn't a destination");
    mkfifo("/media/ana/Data/pipe", 0600);
    ok(pick("/media/ana/Data/pipe", 0) != BKP_OK, "nor a pipe a source");
    ok(pick("/media/ana/Data/None", 0) == BKP_AWAY && pick("Code", 0) == BKP_AWAY, "what isn't there");
    mk("/media/ana/Data/Mis fotos \\ 2");
    yes("/media/ana/Data/Mis fotos \\ 2", 0, U_DATA, "Mis fotos \\ 2");
    disk("/srv", "/dev/sdc1", "exfat", 0x2011BAB0, makedev(8, 33));
    mk("/srv/projects/x");
    yes("/srv/projects", 0, U_PROJ, "projects");
    yes("/srv/projects", 1, U_PROJ, "projects");
    off("/srv");
    disk("/run/media/ana/A b", "/dev/sdc1", "vfat", 0x4D44, makedev(8, 33)); mk("/run/media/ana/A b/c");
    yes("/run/media/ana/A b/c", 0, U_PROJ, "c");
    off("/run/media/ana/A b");
    disk("/home/ana/Disk", "/dev/sdc1", "xfs", 0x58465342, makedev(8, 33)); mk("/home/ana/Disk/c");
    yes("/home/ana/Disk/c", 0, U_PROJ, "c");
    yes("/home/ana/Disk", 1, U_PROJ, "");
    off("/home/ana/Disk");
    disk("/mnt/l", "/dev/mapper/x", "ext4", EXT, makedev(253, 1)); mk("/mnt/l/c");
    yes("/mnt/l/c", 0, "LVM-1", "c");
    off("/mnt/l");
    disk("/mnt/l", "/dev/loop0", "ext4", EXT, makedev(7, 0));
    yes("/mnt/l", 0, "LOOP-0", "");
    off("/mnt/l");
}

static void test_theirs(void) {
    struct stat st;
    stat("/media/ana/Data/Code", &st);
    other_ino = st.st_ino; other_dev = st.st_dev;
    no("/media/ana/Data/Code", 0, "backup.sourceNotYours");
    no("/media/ana/Data/Code", 1, "backup.destNotYours");
    other_ino = 0;
    static const mode_t open_to[] = { 0775, 0757, 0777 };
    for (int i = 0; i < 3; i++) {
        chmod("/media/ana/Data/Code", open_to[i]);
        no("/media/ana/Data/Code", 1, "backup.destNotYours");
        yes("/media/ana/Data/Code", 0, U_DATA, "Code");
    }
    chmod("/media/ana/Data/Code", 0755);
    mount(NULL, "/media/ana/Data", NULL, MS_REMOUNT | MS_RDONLY | MS_BIND, NULL);
    no("/media/ana/Data/Code", 1, "backup.destUnwritable");
    yes("/media/ana/Data/Code", 0, U_DATA, "Code");
    mount(NULL, "/media/ana/Data", NULL, MS_REMOUNT | MS_BIND, NULL);
}

static void test_local(void) {
    static const struct { const char *type; unsigned long magic; int good; } t[] = {
        { "nfs4", 0x6969, 0 }, { "cifs", 0xFF534D42, 0 }, { "smb3", 0xFE534D42, 0 }, { "fuse.sshfs", FUSE, 0 }, { "fuse.rclone", FUSE, 0 }, { "fuse", FUSE, 0 },
        { "tmpfs", 0x01021994, 0 }, { "overlay", 0x794C7630, 0 }, { "9p", 0x01021997, 0 }, { "virtiofs", FUSE, 0 }, { "fuse.fuseblk", FUSE, 0 },
        { "ext4", 0x6969, 0 }, { "fuseblk", EXT, 0 },               /* the table and the folder don't agree */
        { "fuseblk", FUSE, 1 }, { "fuseblk.ntfs-3g", FUSE, 1 }, { "ntfs3", 0x7366746E, 1 }, { "f2fs", 0xF2F52010, 1 }, { "ext3", EXT, 1 }, { "bcachefs", 0xCA451A4E, 1 },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        disk("/mnt/t", "/dev/sdc1", t[i].type, t[i].magic, makedev(8, 33)); mk("/mnt/t/c");
        if (t[i].good) yes("/mnt/t/c", 0, U_PROJ, "c");
        else { no("/mnt/t/c", 0, "backup.sourceNotLocal"); no("/mnt/t/c", 1, "backup.destOutside"); }
        off("/mnt/t");
    }
    static const struct { const char *src; unsigned ma, mi; const char *what; } far[] = {
        { "/dev/nbd0p1", 43, 1, "a disk of the network" }, { "/dev/dm-4", 253, 4, "LVM on one" }, { "/dev/loop1", 7, 1, "a file on NFS" }, { "/dev/sdz", 65, 1, "not in /sys" } };
    disk("/mnt/net", "server:/x", "nfs4", 0x6969, 0);
    for (int i = 0; i < 4; i++) {
        disk("/mnt/t", far[i].src, "ext4", EXT, makedev(far[i].ma, far[i].mi));
        int r = pick("/mnt/t", 0);
        ok(r == BKP_REFUSED && !strcmp(code(), "backup.sourceNotLocal"), "%s: %d %s", far[i].what, r, code());
        off("/mnt/t");
    }
    off("/mnt/net");
    disk("/mnt/t", "/dev/sdd", "ext4", EXT, makedev(8, 48));
    no("/mnt/t", 0, "backup.diskNoId");
    no("/mnt/t", 1, "backup.diskNoId");
    off("/mnt/t");
}

static void test_safe(void) {
    disk("/media/ana/Safe", "/dev/dm-5", "ext4", EXT, makedev(253, 5)); mk("/media/ana/Safe/c");
    no("/media/ana/Safe/c", 0, "backup.sourceInSafe");
    no("/media/ana/Safe", 1, "backup.destOutside");
    disk("/mnt/t", "/dev/loop2", "ext4", EXT, makedev(7, 2));
    no("/mnt/t", 0, "backup.sourceInSafe");                         /* a disk's image inside it */
    off("/mnt/t");
    off("/media/ana/Safe");
    disk("/mnt/t", "/dev/dm-5", "btrfs", BTR, 0);
    no("/mnt/t", 0, "backup.sourceInSafe");                         /* stat's number isn't the disk's */
    off("/mnt/t");
    disk("/mnt/t", "/dev/dm-0", "ext4", EXT, makedev(253, 0));
    yes("/mnt/t", 0, "LUKS-1", "");
    off("/mnt/t");
}

static void test_home(void) {
    mk("/home/ana/Docs/x"); mk("/home/ana2/x");
    no("/home/ana", 0, "backup.sourceHasHome");
    no("/home/ana/Docs", 0, "backup.sourceHasHome");
    no("/home", 0, "backup.sourceHasHome");
    no("/", 0, "backup.sourceHasHome");
    no("/home/ana/Docs", 1, "backup.destInHome");
    bind("/home/ana", "/mnt/h");
    no("/mnt/h", 0, "backup.sourceHasHome");
    no("/mnt/h/Docs", 0, "backup.sourceHasHome");
    off("/mnt/h");
    bind("/home/ana/Docs", "/mnt/h");                               /* ".." never finds the home from here */
    no("/mnt/h", 0, "backup.sourceHasHome");
    no("/mnt/h/x", 1, "backup.destInHome");
    off("/mnt/h");
    /* the home on a disk of its own, mounted at a place that isn't the system's */
    disk("/mnt/homes", "/dev/sdc1", "ext4", EXT, makedev(8, 33)); mk("/mnt/homes/ana/Docs"); mk("/mnt/homes/ana2"); mk("/mnt/homes/shared");
    bkp_person("/mnt/homes/ana", "ana");
    bind("/mnt/homes", "/media/ana/again");
    no("/media/ana/again/ana/Docs", 0, "backup.sourceHasHome");
    no("/media/ana/again", 0, "backup.sourceHasHome");
    yes("/media/ana/again/ana2", 0, U_PROJ, "ana2");
    yes("/mnt/homes", 1, U_PROJ, "");                               /* a destination next to the home, not in it */
    bkp_person("/home/ana", "ana");
    off("/media/ana/again"); off("/mnt/homes");
}

static void test_system(void) {
    static const char *const at[] = { "/usr/local/x", "/etc/x", "/var/lib/x", "/boot/x", "/efi", "/opt/x", "/root/x", "/home/bob/x", "/home/x", "/tmp/x", "/dev/x", "/run/x", "/run/media/bob/x", "/run/media/ana" };
    for (size_t i = 0; i < sizeof at / sizeof *at; i++) {
        disk(at[i], "/dev/sdc1", "ext4", EXT, makedev(8, 33));
        no(at[i], 0, "backup.sourceSystem");
        no(at[i], 1, "backup.destOutside");
        off(at[i]);
    }
    disk("/mnt/usr2", "/dev/sdc1", "ext4", EXT, makedev(8, 33)); yes("/mnt/usr2", 0, U_PROJ, ""); off("/mnt/usr2");
    mk("/srv/ana");
    no("/srv/ana", 0, "backup.sourceSystem");                       /* in the disk of "/", without a mount of its own */
    no("/srv/ana", 1, "backup.destOutside");
    bind("/", "/mnt/again");
    no("/mnt/again/srv/ana", 0, "backup.sourceSystem");             /* all of that disk, once more */
    off("/mnt/again");
    bind("/srv/ana", "/mnt/again");
    no("/mnt/again", 0, "backup.sourceSystem");
    off("/mnt/again");
}

static void test_binds(void) {
    struct stat st;
    bind("/media/ana/Data/Code", "/mnt/b");
    no("/mnt/b", 0, "backup.sourceElsewhere");
    no("/mnt/b/sub", 0, "backup.sourceElsewhere");
    no("/mnt/b", 1, "backup.destOutside");
    off("/mnt/b");
    bind("/media/ana/Data", "/mnt/b");                              /* all of the disk: the same as mounting it twice */
    yes("/mnt/b/Code", 0, U_DATA, "Code");
    off("/mnt/b");
    /* Btrfs: a subvolume is mounted, and a folder of one isn't told from it but by its number */
    disk("/mnt/top", "/dev/sde", "btrfs", BTR, 0); mk("/mnt/top/@data/c");
    yes("/mnt/top/@data", 0, "bbbb-01", "@data");
    bind("/mnt/top/@data", "/mnt/b");
    no("/mnt/b/c", 0, "backup.sourceElsewhere");
    stat("/mnt/b", &st); top_ino = st.st_ino;
    yes("/mnt/b/c", 0, "bbbb-01", "@data/c");
    BkpOpen o;
    bkp_open(&P, 0, &o, e, sizeof e);
    ok(o.disk == makedev(8, 64) && o.dev == st.st_dev, "in Btrfs the disk isn't what stat says");
    if (o.fd >= 0) close(o.fd);
    off("/mnt/b");
    BkpPlace p = P;
    ok(away(&p, BKP_OK, ""), "a subvolume that isn't mounted by itself any more is found from the top");
    top_ino = 0;
    off("/mnt/top");
    /* links */
    ln("/media/ana/Data/Code", "/home/ana/code");
    int r = pick("/home/ana/code", 0);
    ok(!r && !strcmp(P.path, "/media/ana/Data/Code"), "a link that is picked: what it leads to");
    ln("/home/ana/Docs", "/media/ana/Data/docs");
    no("/media/ana/Data/docs", 0, "backup.sourceHasHome");
    unlink("/media/ana/Data/docs");
}

static void test_backups(void) {
    mk("/media/ana/Data/LordOS-Backups/pc-ana/x"); mk("/media/ana/Data/a/lordos-BACKUPS/x"); mk("/media/ana/Data/LordOS-Backups2/x");
    no("/media/ana/Data/LordOS-Backups", 0, "backup.sourceIsBackup");
    no("/media/ana/Data/LordOS-Backups/pc-ana/x", 0, "backup.sourceIsBackup");
    no("/media/ana/Data/LordOS-Backups/pc-ana", 1, "backup.destOutside");
    no("/media/ana/Data/a/lordos-BACKUPS/x", 0, "backup.sourceIsBackup");
    yes("/media/ana/Data/LordOS-Backups2/x", 0, U_DATA, "LordOS-Backups2/x");
    bind("/media/ana/Data/LordOS-Backups/pc-ana", "/mnt/b");
    ok(pick("/mnt/b/x", 0) == BKP_REFUSED, "inside one, by another name");
    off("/mnt/b");
}

static void test_again(void) {
    pick("/media/ana/Data/Code", 0);
    BkpPlace p = P, q;
    BkpOpen o;
    ok(away(&p, BKP_OK, ""), "it is there");
    q = p; q.file = 1;
    ok(away(&q, BKP_AWAY, "backup.placeAway"), "a folder where a file was chosen");
    q = p; snprintf(q.sub, sizeof q.sub, "../x"); ok(away(&q, BKP_AWAY, "backup.placeAway"), "a sub that goes up");
    q = p; q.uuid[0] = 0; ok(away(&q, BKP_AWAY, "backup.placeAway"), "without an id");
    q = p; snprintf(q.sub, sizeof q.sub, "Backup");
    ok(!bkp_open(&q, 0, &o, e, sizeof e) && !strcmp(o.real, "/media/ana/Data/Backup"), "the id and the path inside say which one it is, not the name");
    if (o.fd >= 0) close(o.fd);
    /* a link in its place, and one in the middle */
    rename("/media/ana/Data/Code", "/media/ana/Data/Moved");
    ok(away(&p, BKP_AWAY, "backup.placeAway"), "moved");
    ln("Moved", "/media/ana/Data/Code");
    ok(away(&p, BKP_REFUSED, "backup.sourceElsewhere"), "a link in its place is refused");
    unlink("/media/ana/Data/Code");
    rename("/media/ana/Data/Moved", "/media/ana/Data/Code");
    snprintf(q.path, sizeof q.path, "/media/ana/Data/Code/sub"); snprintf(q.sub, sizeof q.sub, "Code/sub");
    rename("/media/ana/Data/Code", "/media/ana/Data/Moved"); ln("Moved", "/media/ana/Data/Code");
    ok(away(&q, BKP_REFUSED, "backup.sourceElsewhere"), "and in the middle");
    unlink("/media/ana/Data/Code"); rename("/media/ana/Data/Moved", "/media/ana/Data/Code");
    /* a mount over it */
    disk("/media/ana/Data/Code", "/dev/sdc1", "ext4", EXT, makedev(8, 33));
    ok(away(&p, BKP_REFUSED, "backup.sourceElsewhere"), "another disk over it: %s", code());
    off("/media/ana/Data/Code");
    /* the disk goes, and its folder stays */
    off("/media/ana/Data");
    mk("/media/ana/Data/Code");
    ok(away(&p, BKP_AWAY, "backup.placeAway"), "the disk isn't there, and its folder is: away, %s", code());
    ok(bkp_open(&p, 1, &o, e, sizeof e) == BKP_AWAY && o.fd < 0 && !strcmp(code(), "backup.destMissing"), "a destination too");
    ok(!entries("/media/ana/Data/Code"), "and nothing was made in it");
    disk("/media/ana/Data", "/dev/sdc1", "ext4", EXT, makedev(8, 33)); mk("/media/ana/Data/Code");
    ok(away(&p, BKP_AWAY, "backup.placeAway"), "another disk with the same name");
    /* back as Data1 */
    data("/media/ana/Data1");
    ok(!bkp_open(&p, 0, &o, e, sizeof e) && !strcmp(o.real, "/media/ana/Data1/Code"), "the disk with another name: %s %s", o.real, code());
    if (o.fd >= 0) close(o.fd);
    disk("/media/ana/Data1", "/dev/sdd", "ext4", EXT, makedev(8, 48)); mk("/media/ana/Data1/Code");
    ok(away(&p, BKP_AWAY, "backup.placeAway"), "with another one mounted over it");
    off("/media/ana/Data1");
    disk("/media/ana/Data1", "server:/x", "nfs4", 0x6969, 0);
    off("/media/ana/Data"); disk("/media/ana/Data", "server:/y", "nfs4", 0x6969, 0);
    touched = 0;
    ok(away(&p, BKP_REFUSED, "backup.sourceNotLocal") && !touched, "a network folder mounted over the disk isn't touched (%d)", touched);
    off("/media/ana/Data1"); off("/media/ana/Data1"); off("/media/ana/Data");
    /* a network folder in its place: not even opened */
    disk("/media/ana/Data", "server:/x", "nfs4", 0x6969, 0); mk("/media/ana/Data/Code");
    touched = 0;
    ok(away(&p, BKP_REFUSED, "backup.sourceNotLocal") && !touched, "a network folder in its place isn't touched (%d)", touched);
    off("/media/ana/Data");
    rmdir("/media/ana/Data/Code");
    data("/media/ana/Data");
    /* the system's now */
    pick("/media/ana/Data/Code", 0); p = P;
    bind("/media/ana/Data", "/var/lib/x");
    ok(away(&p, BKP_REFUSED, "backup.sourceSystem"), "its disk is the system's now");
    off("/var/lib/x");
}

static void test_dest(void) {
    BkpOpen o;
    struct stat st;
    char r[64], b[PATH_MAX];
    pick("/media/ana/Data/Backup", 1);
    BkpPlace p = P;
    int before = entries("/media/ana/Data");
#define OPEN() ok(!bkp_open(&p, 1, &o, e, sizeof e), "the destination opens")
    OPEN();
    ok(bkp_dest_folder(&o, "pc-ana", 0, e, sizeof e) == -1 && !strcmp(code(), "backup.destMissing") && !entries("/media/ana/Data/Backup"), "looking makes nothing");
    int fd = bkp_dest_folder(&o, "pc-ana~9b1d22f7", 1, e, sizeof e);
    ok(fd >= 0 && !e[0] && !stat("/media/ana/Data/Backup/LordOS-Backups/pc-ana~9b1d22f7", &st) && (st.st_mode & 07777) == 0700, "made, 0700");
    snprintf(r, sizeof r, "/proc/self/fd/%d", fd);
    ssize_t n = __real_readlink(r, b, sizeof b - 1); b[n > 0 ? n : 0] = 0;
    ok(!strcmp(b, "/media/ana/Data/Backup/LordOS-Backups/pc-ana~9b1d22f7"), "and it is that one");
    ok(!stat("/media/ana/Data/Backup/LordOS-Backups", &st) && (st.st_mode & 07777) == 0700, "LordOS-Backups too");
    ok(entries("/media/ana/Data/Backup") == 1 && entries("/media/ana/Data/Backup/LordOS-Backups") == 1 && entries("/media/ana/Data") == before, "and nothing else");
    if (fd >= 0) close(fd);
    fd = bkp_dest_folder(&o, "pc-ana~9b1d22f7", 0, e, sizeof e); ok(fd >= 0, "there already"); if (fd >= 0) close(fd);
    static const char *const bad[] = { "", ".", "..", ".x", "a/b", "../x", "/x", "a\nb" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) ok(bkp_dest_folder(&o, bad[i], 1, e, sizeof e) == -1, "a name that isn't one: %s", bad[i]);
    ok(entries("/media/ana/Data/Backup/LordOS-Backups") == 1, "made nothing");
    /* what somebody else prepared: a link, a file, open to others, another person's, a mount */
#define NOT(what) ok(bkp_dest_folder(&o, "pc-ana", 1, e, sizeof e) == -1 && !strcmp(code(), "backup.destNotYours") && !entries("/home/ana/Victim"), what ": %s", code())
    mk("/home/ana/Victim");
    ln("/home/ana/Victim", "/media/ana/Data/Backup/LordOS-Backups/pc-ana"); NOT("the job's folder is a link"); unlink("/media/ana/Data/Backup/LordOS-Backups/pc-ana");
    rename("/media/ana/Data/Backup/LordOS-Backups", "/media/ana/Data/kept");
    ln("/home/ana/Victim", "/media/ana/Data/Backup/LordOS-Backups"); NOT("LordOS-Backups is a link"); unlink("/media/ana/Data/Backup/LordOS-Backups");
    ln("../Code", "/media/ana/Data/Backup/LordOS-Backups"); NOT("a link to a folder of the same disk"); unlink("/media/ana/Data/Backup/LordOS-Backups");
    ok(entries("/media/ana/Data/Code") == 2, "where nothing was made");
    put("", "/media/ana/Data/Backup/LordOS-Backups"); NOT("a file"); unlink("/media/ana/Data/Backup/LordOS-Backups");
    mk("/media/ana/Data/Backup/LordOS-Backups");
    chmod("/media/ana/Data/Backup/LordOS-Backups", 0770); NOT("open to a group");
    chmod("/media/ana/Data/Backup/LordOS-Backups", 0702); NOT("open to all");
    chmod("/media/ana/Data/Backup/LordOS-Backups", 0755);
    stat("/media/ana/Data/Backup/LordOS-Backups", &st); other_ino = st.st_ino; other_dev = st.st_dev; NOT("another person's"); other_ino = 0;
    mk("/media/ana/Data/Backup/LordOS-Backups/pc-ana"); chmod("/media/ana/Data/Backup/LordOS-Backups/pc-ana", 0777); NOT("the job's folder open to all"); rmdir("/media/ana/Data/Backup/LordOS-Backups/pc-ana");
    bind("/home/ana/Victim", "/media/ana/Data/Backup/LordOS-Backups"); NOT("a folder mounted there"); off("/media/ana/Data/Backup/LordOS-Backups");
    bind("/media/ana/Data/Code", "/media/ana/Data/Backup/LordOS-Backups"); NOT("one of the same disk"); off("/media/ana/Data/Backup/LordOS-Backups");
    ok(entries("/media/ana/Data/Code") == 2, "it has what it had");
    rmdir("/media/ana/Data/Backup/LordOS-Backups");
    /* the disk is pulled out after it was opened: its folder on the system's disk gets nothing */
    off("/media/ana/Data");
    mk("/media/ana/Data/Backup");
    fd = bkp_dest_folder(&o, "pc-ana", 1, e, sizeof e);
    ok(!entries("/media/ana/Data/Backup"), "pulled out after it was opened: nothing on the system's disk");
    if (fd >= 0) close(fd);
    close(o.fd);
    rmdir("/media/ana/Data/Backup");
    data("/media/ana/Data");
}

/* ---- the races ---- */

static void swap_link(void) { rename("/media/ana/Data/R", "/media/ana/Data/R.was"); if (symlink("/home/ana/Victim", "/media/ana/Data/R")) printf("symlink: %s\n", strerror(errno)); }
static void swap_dir(void) { rename("/media/ana/Data/R", "/media/ana/Data/R.was"); rename("/media/ana/Data/evil", "/media/ana/Data/R"); }
static void swap_mount(void) { bind("/home/ana/Victim", "/media/ana/Data/R"); }
static void swap_disk(void) { off("/media/ana/Data"); }
static void swap_made(void) { if (!rename("/media/ana/Data/R/LordOS-Backups", "/media/ana/Data/taken") && symlink("/home/ana/Victim", "/media/ana/Data/R/LordOS-Backups")) printf("symlink: %s\n", strerror(errno)); }
static void swap_same(void) { if (!rename("/media/ana/Data/R/LordOS-Backups", "/media/ana/Data/taken") && symlink("../evil", "/media/ana/Data/R/LordOS-Backups")) printf("symlink: %s\n", strerror(errno)); }
static void swap_job(void) { if (!rename("/media/ana/Data/R/LordOS-Backups/pc-ana", "/media/ana/Data/taken") && symlink("/home/ana/Victim", "/media/ana/Data/R/LordOS-Backups/pc-ana")) printf("symlink: %s\n", strerror(errno)); }

static void test_races(void) {
    static void (*const how[])(void) = { swap_link, swap_dir, swap_mount, swap_disk, swap_made, swap_job, swap_same };
    static const char *const name[] = { "a link", "another folder", "a mount", "the disk pulled out", "a link for LordOS-Backups", "a link for the job's folder", "a link to a folder of the same disk" };
    int points = 0, given = 0;
    off("/media/ana/Data");
    mk("/media/ana/Data/R");                                        /* the folder that a disk leaves */
    int left = entries("/media/ana/Data/R");
    for (int h = 0; h < 7; h++) for (int choose = 0; choose < 2; choose++) for (int k = 1;; k++) {
        disk("/media/ana/Data", "/dev/sdb1", "ext4", EXT, makedev(8, 17));
        mk("/media/ana/Data/R"); mk("/media/ana/Data/evil");
        struct stat good, st;
        stat("/media/ana/Data/evil", &st);                          /* the other folder is another person's */
        other_ino = st.st_ino; other_dev = st.st_dev;
        stat("/media/ana/Data/R", &good);
        BkpPlace p = { .path = "/media/ana/Data/R", .uuid = U_DATA, .sub = "R" }, got = { 0 };
        BkpOpen o = { .fd = -1 };
        calls = 0; at_call = k; change = how[h];
        int r, fd = -1;
        if (choose) r = bkp_choose("/media/ana/Data/R", 1, &got, e, sizeof e);
        else if (!(r = bkp_open(&p, 1, &o, e, sizeof e))) fd = bkp_dest_folder(&o, "pc-ana", 1, e, sizeof e);
        int seen = calls;
        change = NULL;
        points++;
        if (!choose && r == BKP_OK) { given++; ok(!__real_fstat(o.fd, &st) && st.st_dev == good.st_dev && st.st_ino == good.st_ino, "%s before call %d: another folder was given", name[h], k); }
        if (choose && r == BKP_OK) ok(!strcmp(got.uuid, U_DATA) && (!strcmp(got.sub, "R") || !strcmp(got.sub, "R.was")), "%s before call %d: %s was chosen", name[h], k, got.sub);
        if (fd >= 0) { ok(!__real_fstat(fd, &st) && st.st_dev == good.st_dev, "%s before call %d: written elsewhere", name[h], k); close(fd); }
        if (o.fd >= 0) close(o.fd);
        ok(!entries("/home/ana/Victim"), "%s before call %d: something was made where the link leads", name[h], k);
        if (h == 2) umount2("/media/ana/Data/R", MNT_DETACH);
        ok(entries("/media/ana/Data/evil") <= 0 && (h != 1 || seen < k || entries("/media/ana/Data/R") <= 0), "%s before call %d: something was made in the other folder", name[h], k);
        umount2("/media/ana/Data", MNT_DETACH);
        ok(entries("/media/ana/Data/R") == left, "%s before call %d: something was made on the system's disk", name[h], k);
        nknown--;
        if (seen < k) break;
    }
    other_ino = 0;
    ok(points > 150 && given > 30, "the points were tried: %d, given %d", points, given);
    printf("  races: %d points, %d of them given the folder itself\n", points, given);
}

static volatile int stop;
static void *swapper(void *a) {
    (void)a;
    inside = 1;
    while (!stop) syscall(SYS_renameat2, AT_FDCWD, "/media/ana/Data/R", AT_FDCWD, "/media/ana/Data/L", 2 /* RENAME_EXCHANGE */, 0);
    return NULL;
}
static void test_hammer(void) {
    data("/media/ana/Data");
    mk("/media/ana/Data/R");
    ln("/home/ana/Victim", "/media/ana/Data/L");
    struct stat good, st;
    stat("/media/ana/Data/R", &good);
    BkpPlace p = { .path = "/media/ana/Data/R", .uuid = U_DATA, .sub = "R" };
    int given = 0, bad = 0;
    pthread_t t;
    if (pthread_create(&t, NULL, swapper, NULL)) return;
    for (int i = 0; i < 3000; i++) {
        BkpOpen o;
        if (bkp_open(&p, 1, &o, e, sizeof e)) continue;
        given++;
        bad += __real_fstat(o.fd, &st) || st.st_dev != good.st_dev || st.st_ino != good.st_ino;
        int fd = bkp_dest_folder(&o, "pc-ana", 1, e, sizeof e);
        if (fd >= 0) close(fd);
        close(o.fd);
    }
    stop = 1;
    pthread_join(t, NULL);
    ok(!bad && !entries("/home/ana/Victim"), "with a thread that swaps it with a link: %d of %d wrong", bad, given);
    printf("  swapped by a thread: given %d times of 3000\n", given);
}

extern int nodisks_own_root;                 /* nodisks.c */
static int own_root(const char *dir) {
    unsigned u = getuid(), g = getgid();
    char m[64];
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) return -1;
    int f = open("/proc/self/setgroups", O_WRONLY), bad = f < 0 || write(f, "deny", 4) != 4;
    if (f >= 0) close(f);
    snprintf(m, sizeof m, "%u %u 1", u, u); f = open("/proc/self/uid_map", O_WRONLY); bad |= f < 0 || write(f, m, strlen(m)) < 0; if (f >= 0) close(f);
    snprintf(m, sizeof m, "%u %u 1", g, g); f = open("/proc/self/gid_map", O_WRONLY); bad |= f < 0 || write(f, m, strlen(m)) < 0; if (f >= 0) close(f);
    if (bad || mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) || mount("root", dir, "tmpfs", 0, "mode=0755") || chdir(dir) || mkdir("proc", 0755) ||
        mount("/proc", "proc", NULL, MS_BIND | MS_REC, NULL) || chroot(".") || chdir("/")) return -1;
    nodisks_own_root = 1;
    struct stat st;
    if (stat("/", &st)) return -1;
    known[nknown++] = (struct Disk){ "/dev/sda2", "ext4", EXT, makedev(8, 2), st.st_dev };
    mk("/home/ana"); mk("/media/ana"); mk("/tmp");
    return 0;
}

int main(void) {
    char t[] = "/tmp/backup-place-sys-XXXXXX", cmd[600];
    umask(022);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!mkdtemp(t)) return 1;
    snprintf(S, sizeof S, "%s", t);
    sys_make();
    test_groups();
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", t);
    if (system(cmd)) return 1;
    fflush(stdout);
    char root[] = "/tmp/backup-place-XXXXXX";
    if (!mkdtemp(root)) return 1;
    pid_t p = fork();
    if (!p) {
        if (own_root(root)) _exit(77);
        S[0] = 0;
        sys_make();
        test_accepted(); test_theirs(); test_local(); test_safe(); test_home(); test_system(); test_binds(); test_backups(); test_again(); test_dest(); test_races(); test_hammer();
        printf("  %d checks, %d failed\n", checks, failed);
        fflush(stdout);
        _exit(failed != 0);
    }
    int st = 0;
    waitpid(p, &st, 0);
    rmdir(root);                                                    /* its mounts were only in there */
    if (WIFEXITED(st) && WEXITSTATUS(st) == 77) { printf("backup-place-test: %d checks of the groups, %d failed; skipped: needs user namespaces\n", checks, failed); return failed ? 1 : 77; }
    if (failed || !WIFEXITED(st) || WEXITSTATUS(st)) { printf("backup-place-test: FAILED\n"); return 1; }
    printf("backup-place-test: ok\n");
    return 0;
}
