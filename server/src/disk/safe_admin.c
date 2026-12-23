/* safe_admin.c — safe-open and safe-close: a person's encrypted file opens as a disk, and closes (safe_admin.h).
 *
 *   safe-open   <new|old> \n <offset> \n <length> \n <major.minor.inode> \n <path>     + a pipe with the 64 bytes of the key
 *               OK <the folder it is mounted on>
 *   safe-close  <major.minor.inode>
 *               OK closed
 *   ERR safe.<word>: only lord-server's own code reads them (safe/safe.c)
 *
 * Root is given two numbers and a key, and never the LUKS2 header, a password, a PIN or a recovery key. It opens the file as
 * the person does, checks the numbers against it, and makes ONE table. `major.minor.inode` is the file lord-vault read: if
 * another file has that name by now, nothing is done.
 *
 * THE ORDER, and what a helper killed in the middle leaves behind:
 *   1 the file is open       nothing
 *   2 loop device            nothing: it frees itself at its last close (LO_FLAGS_AUTOCLEAR)
 *   3 mapping created        an empty mapping: no key, no loop device. The next safe-open of that person removes it
 *   4 table loaded           the KEY, the mapping and the loop device stay in the kernel <- the one bad moment
 *   5 removal promised       nothing from here on: the kernel removes the mapping, wipes the key and frees the loop device
 *                            as soon as nobody holds it (DM_DEFERRED_REMOVE), and this process holds it
 *   6 resumed, 7 checked     nothing
 *   8 mounted                the safe is open; unmounting it is enough to clean everything
 * Between 4 and 5 there are two system calls (open the device, promise), with every signal held, so only a SIGKILL or a crash
 * of the computer in those microseconds hits it; what it leaves is removed by the next safe-open or safe-close.
 * The `error` table of section 16.2 would close that moment: it is NOT approved (16.12 b), and would go between 3 and 4.
 *
 * NOT here, because it is not approved (16.12): discards (`allow_discards`, FITRIM before the unmount), swapping the table to
 * close with a file open, a lazy or a forced unmount, freezing. safe-close is a plain unmount. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe_admin.h"
#include "disk.h"
#include "fstool.h"
#include "safedm.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <linux/dm-ioctl.h>
#include <linux/keyctl.h>
#include <linux/loop.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/fsuid.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#ifdef SAFE_TEST
void (*safe_test_step)(int step);
#define STEP(n) do { if (safe_test_step) safe_test_step(n); } while (0)
#else
#define STEP(n) do { } while (0)
#endif

/* the answers are lord-server's own code's (safe/safe.c), never shown */
static void no(const char *word) { admin_say("ERR", "safe.%s", word); }   /* i18n-ok */

/* admin.log (lordlog.h): which step failed and why, never whose file or what it is called */
static void failed(const char *step, int e) { fprintf(stderr, "safe: %s failed: %s\n", step, e < 0 ? strerror(-e) : "its program said no"); }

/* ================= what is asked of the system ================= */

static int k_open_file(const AdminReq *r, const char *path) {
    setfsgid(r->gid);
    setfsuid(r->uid);
    int fd = open(path, O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC), e = errno;
    setfsuid(0);
    setfsgid(0);
    return fd < 0 ? -e : fd;
}

static int k_stat_file(int fd, unsigned *maj, unsigned *min, uint64_t *ino, uint64_t *size, unsigned *uid, int *regular) {
    struct stat st;
    if (fstat(fd, &st)) return -errno;
    *maj = major(st.st_dev); *min = minor(st.st_dev); *ino = st.st_ino;
    *size = st.st_size > 0 ? (uint64_t)st.st_size : 0;
    *uid = st.st_uid; *regular = S_ISREG(st.st_mode);
    return 0;
}

static int k_local_fs(int fd) {
    struct statfs s;
    return !fstatfs(fd, &s) && safedm_local_fs((unsigned long)s.f_type);
}

static int sysline(const char *path, char *out, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r <= 0) return -1;
    out[r] = 0;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

static int k_in_safe(unsigned maj, unsigned min) {
    char p[64], u[160];
    snprintf(p, sizeof p, "/sys/dev/block/%u:%u/dm/uuid", maj, min);
    return !sysline(p, u, sizeof u) && !strncmp(u, SAFEDM_UUID, sizeof SAFEDM_UUID - 1);
}

static int mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int)((t.tv_sec % 1000000) * 1000 + t.tv_nsec / 1000000); }
/* what is left of ms since t0 (the clock above starts again every 11 days) */
static int left_ms(int t0, int ms) { int d = mono_ms() - t0; if (d < 0) d += 1000000000; return d < ms ? ms - d : 0; }

/* one file for each person: nothing that one does holds another's */
static int k_lock(unsigned uid) {
    char p[64];
    mkdir(SAFE_LOCK_DIR, 0755);
    snprintf(p, sizeof p, SAFE_LOCK_DIR "/safe-%u.lock", uid);
    int fd = open(p, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600), t0 = mono_ms();
    if (fd < 0) return -errno;
    while (flock(fd, LOCK_EX | LOCK_NB)) {
        int e = errno;
        if ((e != EWOULDBLOCK && e != EINTR) || !left_ms(t0, SAFE_LOCK_MS)) { close(fd); return e == EWOULDBLOCK ? -EBUSY : -e; }
        usleep(20000);
    }
    return fd;
}

static int dm_call(unsigned long req, const char *name, const char *uuid, uint32_t flags, void *buf, size_t n);
static int k_dm_status(const char *name, char *uuid, size_t n, unsigned *mi, int *opened);

/* every mapping of a safe of uid's. Asked of the device mapper itself: one without a table (killed at step 3) is in no folder
 * of /sys */
static int k_list(unsigned uid, SafeId *ids, int max) {
    static union { struct dm_ioctl d; char b[65536]; } l;
    memset(&l, 0, sizeof l);
    if (dm_call(DM_LIST_DEVICES, "", NULL, 0, &l, sizeof l) || (l.d.flags & DM_BUFFER_FULL_FLAG)) return SAFE_OPEN_MAX;    /* can't tell: no more */
    int n = 0;
    for (size_t at = l.d.data_start; at + sizeof(struct dm_name_list) < sizeof l;) {
        const struct dm_name_list *e = (const void *)(l.b + at);
        char u[160];
        unsigned who;
        SafeId id;
        if (!e->dev) break;
        if (!strncmp(e->name, "lordos-safe-", 12) && !k_dm_status(e->name, u, sizeof u, NULL, NULL) && !safedm_parse(u, &who, &id) && who == uid) { if (n < max) ids[n] = id; n++; }
        if (!e->next) break;
        at += e->next;
    }
    return n;
}

static int k_loop_attach(int fd, uint64_t off, uint64_t len, unsigned *maj, unsigned *min) {
    int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    if (ctl < 0) return -errno;
    int err = EBUSY;
    for (int tries = 0; tries < 16; tries++) {
        int n = ioctl(ctl, LOOP_CTL_GET_FREE);
        if (n < 0) { err = errno; break; }
        char p[32];
        snprintf(p, sizeof p, "/dev/loop%d", n);
        int l = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
        if (l < 0) { err = errno; if (err == ENXIO || err == ENOENT) { usleep(20000); continue; } break; }
        struct loop_config c;
        memset(&c, 0, sizeof c);
        c.fd = (uint32_t)fd;
        c.block_size = SAFE_SECTOR_SIZE;
        c.info.lo_offset = off;
        c.info.lo_sizelimit = len;
        c.info.lo_flags = LO_FLAGS_AUTOCLEAR | LO_FLAGS_DIRECT_IO;
        if (!ioctl(l, LOOP_CONFIGURE, &c)) {
            struct stat st;
            if (fstat(l, &st) || !S_ISBLK(st.st_mode)) { close(l); err = ENODEV; break; }
            *maj = major(st.st_rdev); *min = minor(st.st_rdev);
            close(ctl);
            return l;
        }
        err = errno;
        close(l);
        if (err != EBUSY) break;                      /* somebody else took that one: another */
    }
    close(ctl);
    return -err;
}

/* one dm ioctl by name; buf: struct dm_ioctl and what follows it */
static int dm_call(unsigned long req, const char *name, const char *uuid, uint32_t flags, void *buf, size_t n) {
    struct dm_ioctl *d = buf;
    d->version[0] = 4; d->version[1] = 0; d->version[2] = 0;
    d->data_size = (uint32_t)n;
    d->data_start = sizeof *d;
    d->flags = flags;
    snprintf(d->name, sizeof d->name, "%s", name);
    if (uuid) snprintf(d->uuid, sizeof d->uuid, "%s", uuid);
    int c = open("/dev/mapper/control", O_RDWR | O_CLOEXEC);
    if (c < 0) return -errno;
    int r = ioctl(c, req, d) ? -errno : 0;
    close(c);
    return r;
}

static int k_dm_create(const char *name, const char *uuid, unsigned *minor_) {
    struct { struct dm_ioctl d; char x[64]; } b;
    memset(&b, 0, sizeof b);
    int r = dm_call(DM_DEV_CREATE, name, uuid, 0, &b, sizeof b);
    if (!r) *minor_ = minor(b.d.dev);
    return r;
}

static int k_dm_load(const char *name, uint64_t sectors, const char *params) {
    struct { struct dm_ioctl d; struct dm_target_spec t; char p[512]; } b;
    memset(&b, 0, sizeof b);
    size_t n = strlen(params);
    if (n >= sizeof b.p) return -EINVAL;
    b.d.target_count = 1;
    b.t.sector_start = 0;
    b.t.length = sectors;
    snprintf(b.t.target_type, sizeof b.t.target_type, "crypt");
    memcpy(b.p, params, n + 1);
    b.t.next = (uint32_t)((sizeof b.t + n + 1 + 7) & ~(size_t)7);
    return dm_call(DM_TABLE_LOAD, name, NULL, DM_SECURE_DATA_FLAG, &b, sizeof b);
}

static int k_dm_open(unsigned mi) {
    char p[32];
    snprintf(p, sizeof p, "/dev/dm-%u", mi);
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    struct stat st;
    if (fd < 0) return -errno;
    if (fstat(fd, &st) || !S_ISBLK(st.st_mode) || minor(st.st_rdev) != mi || !k_in_safe(major(st.st_rdev), mi)) { close(fd); return -ENODEV; }
    /* root:disk 0660, what Debian's udev rules give every disk, but a moment later: the file-system tools run as nobody in that
     * group (fstool.c) and would find it closed */
    struct group *g = getgrnam("disk");
    if (!g || fchown(fd, 0, g->gr_gid) || fchmod(fd, 0660)) { int e = g ? errno : ENOENT; close(fd); return -e; }
    return fd;
}

static int k_dm_remove(const char *name, int deferred) {
    struct { struct dm_ioctl d; char x[64]; } b;
    memset(&b, 0, sizeof b);
    int r = dm_call(DM_DEV_REMOVE, name, NULL, deferred ? DM_DEFERRED_REMOVE : 0, &b, sizeof b);
    /* the promise, not the removal: without the flag in the answer it is already gone */
    return !r && deferred && !(b.d.flags & DM_DEFERRED_REMOVE) ? -ENXIO : r;
}

static int k_dm_resume(const char *name) {
    struct { struct dm_ioctl d; char x[64]; } b;
    memset(&b, 0, sizeof b);
    return dm_call(DM_DEV_SUSPEND, name, NULL, 0, &b, sizeof b);
}

static int k_dm_status(const char *name, char *uuid, size_t n, unsigned *mi, int *opened) {
    struct { struct dm_ioctl d; char x[64]; } b;
    memset(&b, 0, sizeof b);
    int r = dm_call(DM_DEV_STATUS, name, NULL, 0, &b, sizeof b);
    if (r) return r;
    b.d.uuid[sizeof b.d.uuid - 1] = 0;
    if (uuid) snprintf(uuid, n, "%s", b.d.uuid);
    if (mi) *mi = minor(b.d.dev);
    if (opened) *opened = b.d.open_count;
    return 0;
}

static int k_read_key(uint8_t key[SAFE_KEY_BYTES]) {
    int fd = admin_request_fd();
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISFIFO(st.st_mode)) { if (fd >= 0) close(fd); return -EBADF; }
    size_t got = 0;
    uint8_t more;
    int r = 0, t0 = mono_ms();
    /* 64 bytes and the end: anything else is not a key. One deadline for all of it, so a byte now and then doesn't add to it */
    while (!r) {
        struct pollfd p = { fd, POLLIN, 0 };
        int wait = left_ms(t0, SAFE_KEY_MS), k = poll(&p, 1, wait);
        if (k < 0 && errno == EINTR && wait) continue;
        if (k <= 0 || !wait) { r = -ETIMEDOUT; break; }
        ssize_t n = got < SAFE_KEY_BYTES ? read(fd, key + got, SAFE_KEY_BYTES - got) : read(fd, &more, 1);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) r = -errno;
        else if (!n) { if (got != SAFE_KEY_BYTES) r = -EIO; break; }
        else if (got == SAFE_KEY_BYTES) r = -E2BIG;
        else got += (size_t)n;
    }
    close(fd);
    return r;
}

static long k_key_add(const char *desc, const uint8_t key[SAFE_KEY_BYTES]) {
    long id = syscall(SYS_add_key, "logon", desc, key, (size_t)SAFE_KEY_BYTES, KEY_SPEC_PROCESS_KEYRING);
    return id < 0 ? -(long)errno : id;
}
static void k_key_drop(long id) { syscall(SYS_keyctl, KEYCTL_UNLINK, id, KEY_SPEC_PROCESS_KEYRING); }

static int k_tool(const char *prog, const char *const args[], const char *dev) { return fstool_run(prog, args, dev, NULL, NULL, 0, 1); }

static int k_mkpoint(const AdminReq *r, const char *leaf, char *dir, size_t n) {
    char base[96];
    struct stat st;
    mkdir("/media", 0755);
    snprintf(base, sizeof base, "/media/%.64s", r->user);
    if (mkdir(base, 0750) && errno != EEXIST) return -errno;
    if (lstat(base, &st) || !S_ISDIR(st.st_mode) || st.st_uid != 0) return -EPERM;
    if (chown(base, 0, r->gid) || chmod(base, 0750)) return -errno;
    if (snprintf(dir, n, "%s/%s", base, leaf) >= (int)n) return -ENAMETOOLONG;
    for (int i = 2; mkdir(dir, 0700); i++) {
        if (errno != EEXIST || i > 99) return -errno;
        /* an empty folder left there (rmdir refuses a mount point) is used again */
        if (!lstat(dir, &st) && S_ISDIR(st.st_mode) && !rmdir(dir) && !mkdir(dir, 0700)) break;
        if (snprintf(dir, n, "%s/%s %d", base, leaf, i) >= (int)n) return -ENAMETOOLONG;
    }
    return 0;
}

static int k_mount(const char *dev, const char *dir) {
    return mount(dev, dir, "ext4", MS_NOSUID | MS_NODEV, "errors=remount-ro") ? -errno : 0;
}

static int k_own(const char *dir) {
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0) return -errno;
    int r = fchmod(d, 0700) ? -errno : 0;
    close(d);
    return r;
}

static void unescape(char *s) {
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
            s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}

static int k_mounts(unsigned mi, const char *user, char *dirs, size_t n) {
    FILE *f = fopen("/proc/self/mountinfo", "re");
    static char line[PATH_MAX * 3], root[PATH_MAX], at[PATH_MAX];
    char base[96];
    int k = 0;
    size_t o = 0;
    dirs[0] = 0;
    if (!f) return -errno;
    size_t bl = (size_t)snprintf(base, sizeof base, "/media/%.64s/", user);
    while (fgets(line, sizeof line, f)) {
        unsigned ma, m;
        if (sscanf(line, "%*u %*u %u:%u %4095s %4095s", &ma, &m, root, at) != 4 || m != mi || !k_in_safe(ma, m)) continue;
        unescape(at);
        if (strncmp(at, base, bl) || strchr(at, '\n')) continue;
        size_t l = strlen(at);
        if (o + l + 2 > n) break;
        memcpy(dirs + o, at, l);
        o += l;
        dirs[o++] = '\n';
        dirs[o] = 0;
        k++;
    }
    fclose(f);
    return k;
}

static int k_umount(const char *dir) { return umount2(dir, UMOUNT_NOFOLLOW) ? -errno : 0; }
static void k_rmpoint(const char *dir) { rmdir(dir); }
static void k_close(int fd) { close(fd); }
static void k_nap(int ms) { usleep((useconds_t)ms * 1000); }
/* the action runs in a child of the session's helper: without its parent, nobody is waiting and nothing should be mounted */
static int k_orphan(void) { return admin_parent_gone(); }

#ifndef SAFE_TEST
static
#endif
const SafeSys safe_kernel = {
    k_open_file, k_stat_file, k_local_fs, k_in_safe, k_lock, k_list, k_loop_attach, k_dm_create, k_dm_load, k_dm_open, k_dm_remove,
    k_dm_resume, k_dm_status, k_read_key, k_key_add, k_key_drop, k_tool, k_mkpoint, k_mount, k_own, k_mounts, k_umount, k_rmpoint,
    k_close, k_nap, k_orphan,
};
const SafeSys *safe_sys = &safe_kernel;

/* ================= safe-open ================= */

typedef struct { int fresh; uint64_t off, len; SafeId id; const char *path; } OpenArg;

/* the argument, taken apart in place; 0 */
static int parse_open(char *a, OpenArg *o) {
    char *f[5];
    for (int i = 0; i < 5; i++) {
        f[i] = a;
        char *nl = strchr(a, '\n');
        if (!nl != (i == 4)) return -1;
        if (nl) { *nl = 0; a = nl + 1; }
    }
    const char *e;
    if (!strcmp(f[0], "new")) o->fresh = 1; else if (!strcmp(f[0], "old")) o->fresh = 0; else return -1;
    if (!(e = safedm_num(f[1], INT64_MAX, &o->off)) || *e || !(e = safedm_num(f[2], INT64_MAX, &o->len)) || *e || safedm_id(f[3], &o->id)) return -1;
    o->path = f[4];
    return o->path[0] == '/' && strlen(o->path) < PATH_MAX ? 0 : -1;
}

/* the folder's name: the file's without .safe, never hidden, no control characters; "Safe" when nothing is left */
static void leaf_of(const char *path, char *out, size_t n) {
    const char *b = strrchr(path, '/') + 1;
    size_t l = strlen(b), o = 0;
    if (l > 5 && !strcasecmp(b + l - 5, ".safe")) l -= 5;
    for (size_t i = 0; i < l && o + 1 < n; i++) out[o++] = (unsigned char)b[i] < 0x20 || b[i] == 0x7f ? '_' : b[i];
    while (o && ((unsigned char)out[o - 1] & 0xc0) == 0x80 && l >= n) o--;      /* cut, but not inside a character */
    if (l >= n && o && (unsigned char)out[o - 1] >= 0xc0) o--;
    out[o] = 0;
    if (out[0] == '.') out[0] = '_';
    if (!out[0]) snprintf(out, n, "Safe");
}

/* That person's mappings that nobody holds: what a killed helper left (steps 3 and 4 above). An open safe is always held, by
 * its mount, and this runs with the lock, so it is never one another safe-open is making. How many stay */
static int sweep(unsigned uid) {
    SafeId id[SAFE_OPEN_MAX * 4];
    int n = safe_sys->list(uid, id, SAFE_OPEN_MAX * 4), stay = n;
    for (int i = 0; i < n && i < SAFE_OPEN_MAX * 4; i++) {
        char name[96], uuid[128], u[160];
        int opened = 1;
        safedm_name(&id[i], name, sizeof name);
        safedm_uuid(&id[i], uid, uuid, sizeof uuid);
        if (!safe_sys->dm_status(name, u, sizeof u, NULL, &opened) && !strcmp(u, uuid) && !opened && !safe_sys->dm_remove(name, 0)) stay--;
    }
    return stay;
}

static int wait_gone(const char *name, int ms) {
    for (int t = 0;; t += 20) {
        if (safe_sys->dm_status(name, NULL, 0, NULL, NULL) == -ENXIO) return 0;
        if (t >= ms) return -1;
        safe_sys->nap(20);
    }
}

static const char *do_open(const AdminReq *r, const OpenArg *a, char *dir, size_t dn) {
    const SafeSys *s = safe_sys;
    int file = -1, lock = -1, loop = -1, dev = -1, made = 0;
    const char *why = NULL;
    char name[96], uuid[128], dm[24], leaf[224];
    uint8_t key[SAFE_KEY_BYTES] = { 0 };
    /* 1 the file, as the person: a regular one of theirs, on a local disk and not inside a safe, and the one lord-vault read */
    if ((file = s->open_file(r, a->path)) < 0) return file == -ENOENT ? "missing" : "place";
    SafeId id = { 0 };
    uint64_t size = 0;
    unsigned uid = 0, lmaj = 0, lmin = 0, mi = 0;
    int regular = 0;
    if (s->stat_file(file, &id.maj, &id.min, &id.ino, &size, &uid, &regular) || !regular || uid != (unsigned)r->uid ||
        !s->local_fs(file) || s->in_safe(id.maj, id.min)) why = "place";
    else if (id.maj != a->id.maj || id.min != a->id.min || id.ino != a->id.ino) why = "changed";
    else if (!safedm_range_ok(a->off, a->len, size)) why = "numbers";
    if (why) goto out;
    STEP(1);
    safedm_name(&id, name, sizeof name);
    safedm_uuid(&id, (unsigned)r->uid, uuid, sizeof uuid);
    /* the key, whole, before anything is held or made: how long that takes is up to who asks */
    mlock(key, sizeof key);
    int e = s->read_key(key), others;
    if (e) { failed("reading the key", e); why = "failed"; goto out; }
    if ((lock = s->lock((unsigned)r->uid)) < 0) { failed("the lock", lock); why = "failed"; goto out; }
    others = sweep((unsigned)r->uid);
    e = s->dm_status(name, NULL, 0, NULL, NULL);
    if (e != -ENXIO) { why = e ? "failed" : "in-use"; goto out; }
    if (others >= SAFE_OPEN_MAX) { why = "too-many"; goto out; }
    /* 2 the loop device, over the encrypted part only */
    if ((loop = s->loop_attach(file, a->off, a->len, &lmaj, &lmin)) < 0) { failed("the loop device", loop); why = "failed"; goto out; }
    STEP(2);
    /* 3 the mapping: the kernel refuses a second one of the same file */
    e = s->dm_create(name, uuid, &mi);
    if (e) { failed("making the mapping", e); why = e == -EBUSY ? "in-use" : "failed"; goto out; }
    made = 1;
    STEP(3);
    /* 4 and 5: the key goes to the kernel only now; from the table to the promise nothing may interrupt us */
    {
        char desc[128], params[320];
        sigset_t all, was;
        snprintf(desc, sizeof desc, "lordsafe:%s", name);
        snprintf(params, sizeof params, "aes-xts-plain64 :%d:logon:%s 0 %u:%u 0 1 sector_size:%u", SAFE_KEY_BYTES, desc, lmaj, lmin, SAFE_SECTOR_SIZE);
        long k = s->key_add(desc, key);
        explicit_bzero(key, sizeof key);
        if (k < 0) { failed("the keyring", (int)k); why = "failed"; goto out; }
        sigfillset(&all);
        sigprocmask(SIG_SETMASK, &all, &was);
        const char *at = "loading the table";
        e = s->dm_load(name, a->len / 512, params);
        STEP(4);
        if (!e) { at = "opening the mapping"; if ((dev = s->dm_open(mi)) < 0) e = dev; }
        if (!e) { at = "promising its removal"; if (!(e = s->dm_remove(name, 1))) made = 0; }     /* from here the kernel removes it, not us */
        STEP(5);
        sigprocmask(SIG_SETMASK, &was, NULL);
        s->key_drop(k);
        if (e) failed(at, e);
    }
    s->close(lock);
    lock = -1;
    /* 6 */
    if (!e && (e = s->dm_resume(name))) failed("starting the mapping", e);
    if (e) { why = "failed"; goto out; }
    STEP(6);
    /* 7 the file system, made and checked by its tools without root's powers (fstool.c) */
    snprintf(dm, sizeof dm, "dm-%u", mi);
    if (a->fresh) {
        char ext[96];
        snprintf(ext, sizeof ext, "root_owner=%u:%u,nodiscard", (unsigned)r->uid, (unsigned)r->gid);
        const char *const mk[] = { "-q", "-F", "-m", "0", "-i", "65536", "-J", "size=32", "-E", ext, FSTOOL_FD_PATH, NULL };
        if ((e = s->tool("/usr/sbin/mkfs.ext4", mk, dm))) { fprintf(stderr, "safe: mkfs.ext4: %d\n", e); why = "failed"; goto out; }
    }
    const char *const ck[] = { "-p", "-f", FSTOOL_FD_PATH, NULL };
    e = s->tool("/usr/sbin/e2fsck", ck, dm);
    if (e != 0 && e != 1) { fprintf(stderr, "safe: e2fsck: %d\n", e); why = e < 0 ? "failed" : "check"; goto out; }
    STEP(7);
    if (s->orphan()) { why = "failed"; goto out; }
    /* 8 */
    leaf_of(a->path, leaf, 220);
    if ((e = s->mkpoint(r, leaf, dir, dn))) { failed("its folder", e); why = "failed"; goto out; }
    char node[32];
    snprintf(node, sizeof node, "/dev/%s", dm);
    if ((e = s->mount(node, dir))) { failed("the mount", e); s->rmpoint(dir); why = "check"; goto out; }
    if (a->fresh && s->own(dir)) { s->umount(dir); s->rmpoint(dir); why = "failed"; goto out; }
    STEP(8);
out:
    explicit_bzero(key, sizeof key);
    if (dev >= 0) s->close(dev);
    if (made) s->dm_remove(name, 0);
    if (loop >= 0) s->close(loop);
    if (lock >= 0) s->close(lock);
    if (file >= 0) s->close(file);
    /* said only when it is so: after a failure the mapping, and the key with it, are gone */
    if (why && !made && dev >= 0) wait_gone(name, 3000);
    return why;
}

void safe_act_open(const AdminReq *r, const char *arg, size_t len) {
    static char a[ADMIN_ARG_MAX + 1];
    static char dir[PATH_MAX];
    OpenArg o;
    if (len >= sizeof a) { no("numbers"); return; }
    memcpy(a, arg, len);
    a[len] = 0;
    if (parse_open(a, &o)) { no("numbers"); return; }
    const char *why = do_open(r, &o, dir, sizeof dir);
    if (why) no(why); else admin_say("OK", "%s", dir);   /* i18n-ok */
}

/* ================= safe-close ================= */

static const char *do_close(const AdminReq *r, const SafeId *id) {
    const SafeSys *s = safe_sys;
    static char dirs[PATH_MAX * 2];
    char name[96], uuid[128], u[160];
    unsigned mi = 0;
    int opened = 0;
    safedm_name(id, name, sizeof name);
    safedm_uuid(id, (unsigned)r->uid, uuid, sizeof uuid);
    int lock = s->lock((unsigned)r->uid);                                    /* not while a safe-open is between 3 and 5 */
    if (lock < 0) return "failed";
    if (s->dm_status(name, u, sizeof u, &mi, &opened) || strcmp(u, uuid)) { s->close(lock); return "missing"; }
    int n = s->mounts(mi, r->user, dirs, sizeof dirs);
    if (n <= 0) {
        /* no folder: either a leftover nobody holds, or something still holds what was unmounted */
        int e = opened ? -EBUSY : s->dm_remove(name, 0);
        s->close(lock);
        return e && wait_gone(name, 0) ? "held" : NULL;
    }
    s->close(lock);
    for (char *d = dirs, *nl; (nl = strchr(d, '\n')); d = nl + 1) {
        *nl = 0;
        int e = 0;
        /* a thumbnailer or a folder being listed lets go in a moment; an open file doesn't */
        for (int t = 0; t < 10 && (e = s->umount(d)) == -EBUSY; t++) s->nap(100);
        if (e) return e == -EBUSY ? "busy" : "failed";
        STEP(9);
        s->rmpoint(d);
    }
    /* unmounted is not closed: a program with its own view of the disks may hold it, and then the key is still there (16.2) */
    return wait_gone(name, 3000) ? "held" : NULL;
}

void safe_act_close(const AdminReq *r, const char *arg, size_t len) {
    SafeId id;
    if (len > 80 || safedm_id(arg, &id)) { no("numbers"); return; }
    const char *why = do_close(r, &id);
    if (why) no(why); else admin_say("OK", "closed");   /* i18n-ok */
}
