/* safe_admin.c — safe-open and safe-close: a person's encrypted file opens as a disk, and closes (safe_admin.h).
 *
 *   safe-open   <new|old|ro> \n <offset> \n <length> \n <maximum, or 0> \n <major.minor.inode> \n <path>     + a pipe with the 64 bytes of the key
 *               OK <the folder it is mounted on>
 *   safe-close  <major.minor.inode>
 *               OK closed
 *   ERR safe.<word>: only lord-server's own code reads them (safe/safe.c)
 *
 * Root is given three numbers and a key, and never the LUKS2 header, a password, a PIN or a recovery key. It opens the file as
 * the person does, checks the numbers against it, and makes ONE table with the key. `major.minor.inode` is the file lord-vault read: if
 * another file has that name by now, nothing is done.
 *
 * THE ORDER, and what a helper killed in the middle leaves behind:
 *   1 the file is open       nothing
 *   2 loop device            nothing: it frees itself at its last close (LO_FLAGS_AUTOCLEAR)
 *   3 mapping created        an empty mapping: no key, no loop device. The next safe-open of that person removes it
 *   4 placeholder loaded     the same: a table with only dm's `error` target, which is never put to work. It is there because the
 *                            device has to be open to promise its removal, and it can't be opened without a table
 *   5 removal promised       nothing from here on: the kernel removes the mapping, wipes the key and frees the loop device
 *                            as soon as nobody holds it (DM_DEFERRED_REMOVE), and this process holds it
 *   6 the table loaded       nothing. Only now is the key in the kernel
 *   7 resumed, 8 checked     nothing
 *   9 mounted                the safe is open; unmounting it is enough to clean everything
 *
 * With a maximum (a file that grows, safe_grow.c) there is one more mapping between 2 and 3, made in the same way: created, the placeholder, its
 * removal promised, and only then the table that has the loop device in it. Killed in there it leaves at most an empty one, which goes with the next safe-open.
 *
 * ro: only to be read, for comparing it with a smaller copy: the file, the loop device, the mappings and the mount are all read-only, and it is checked with
 * e2fsck -n, which changes nothing. One that wasn't closed well isn't opened so.
 *
 *   safe-open   rescue \n (the same) \n <the new folder>
 *               LOG rescued <bytes so far>
 *               OK <things that couldn't be read> <bytes> <all | stopped | space | much | died>
 *
 * rescue: the files of one that a check couldn't repair, copied out when the person asks. It is NEVER mounted: the kernel's ext4 driver doesn't read an image known to be corrupt, which may be
 * somebody else's. The file, the loop device and the mappings are read-only as with ro; e2fsck -n has to end finding errors in one that says it was given up; and debugfs, with none of
 * root's powers, writes what it finds in a new and empty folder of the person's and nowhere else (fstool.c fstool_rescue). Then everything goes. safe-close of it stops it.
 *
 * One that grows has at most SAFE_WAITING_MAX waiting to be written (the bdi of the mapping made here, and only that): the freeze before each growth writes it down first, and
 * without a limit that was 45 seconds on a slow stick. If the kernel doesn't take it, the safe opens all the same.
 *
 * Closing is safe_end.c, freezing when the disk below fills safe_room.c. A close with a file open is not for lord-server to ask
 * for: only lord-sessiond does it, once the session has ended. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe_admin.h"
#include "disk.h"
#include "fstool.h"
#include "safe_end.h"

#include <dirent.h>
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
#endif
#define STEP SAFE_STEP

/* the answers are lord-server's own code's (safe/safe.c), never shown */
static void no(const char *word) { admin_say("ERR", "safe.%s", word); }   /* i18n-ok */

/* ================= what is asked of the system ================= */

static int k_open_file(const AdminReq *r, const char *path, int ro) {
    setfsgid(r->gid);
    setfsuid(r->uid);
    int fd = open(path, (ro ? O_RDONLY : O_RDWR) | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC), e = errno;
    setfsuid(0);
    setfsgid(0);
    return fd < 0 ? -e : fd;
}

/* where the files of a rescue go: a folder of the person's, opened as them, with nothing in it, and not inside a safe */
static int k_open_new_dir(const AdminReq *r, const char *path) {
    setfsgid(r->gid);
    setfsuid(r->uid);
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), e = fd < 0 ? errno : 0, at = fd < 0 ? -1 : openat(fd, ".", O_PATH | O_DIRECTORY | O_CLOEXEC);
    setfsuid(0);
    setfsgid(0);
    if (fd < 0) return -e;
    struct stat st;
    if (at < 0 || fstat(fd, &st)) e = EIO;
    else if (st.st_uid != (uid_t)r->uid) e = EPERM;
    else if (safe_in_safe(major(st.st_dev), minor(st.st_dev))) e = EXDEV;
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); if (at >= 0) close(at); return -EIO; }
    for (struct dirent *x; !e && (x = readdir(d));) if (strcmp(x->d_name, ".") && strcmp(x->d_name, "..")) e = ENOTEMPTY;
    closedir(d);
    if (e && at >= 0) close(at);
    return e ? -e : at;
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

static int k_loop_attach(int fd, uint64_t off, uint64_t len, int ro, unsigned *maj, unsigned *min) {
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
        c.info.lo_flags = LO_FLAGS_AUTOCLEAR | LO_FLAGS_DIRECT_IO | (ro ? LO_FLAGS_READ_ONLY : 0);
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

static int k_dm_create(const char *name, const char *uuid, unsigned *major_, unsigned *minor_) {
    struct { struct dm_ioctl d; char x[64]; } b;
    memset(&b, 0, sizeof b);
    int r = safe_dm_call(DM_DEV_CREATE, name, uuid, 0, &b, sizeof b);
    if (!r) { *major_ = major(b.d.dev); *minor_ = minor(b.d.dev); }
    return r;
}

static int k_dm_load(const char *name, uint64_t sectors, const char *params, int ro) { return safe_dm_load(name, sectors, "crypt", params, DM_SECURE_DATA_FLAG | (ro ? DM_READONLY_FLAG : 0)); }

static int k_dm_open(unsigned mi, int inner) {
    char p[64];
    snprintf(p, sizeof p, "/dev/dm-%u", mi);
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    struct stat st;
    if (fd < 0) return -errno;
    if (fstat(fd, &st) || !S_ISBLK(st.st_mode) || minor(st.st_rdev) != mi) { close(fd); return -ENODEV; }
    if (inner) {
        char u[160];
        snprintf(p, sizeof p, "/sys/block/dm-%u/dm/uuid", mi);
        if (safe_sysline(p, u, sizeof u) || strncmp(u, SAFEDM_IN_UUID, sizeof SAFEDM_IN_UUID - 1)) { close(fd); return -ENODEV; }
        return fd;                                             /* no tool runs on it */
    }
    if (!safe_in_safe(major(st.st_rdev), mi)) { close(fd); return -ENODEV; }
    /* root:disk 0660, what Debian's udev rules give every disk, but a moment later: the file-system tools run as nobody in that
     * group (fstool.c) and would find it closed */
    struct group *g = getgrnam("disk");
    if (!g || fchown(fd, 0, g->gr_gid) || fchmod(fd, 0660)) { int e = g ? errno : ENOENT; close(fd); return -e; }
    return fd;
}

static int k_fs_bytes(int dev, uint64_t *n) { return safe_super(dev, n, NULL); }

static int k_read_key(uint8_t key[SAFE_KEY_BYTES]) {
    int fd = admin_request_fd();
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISFIFO(st.st_mode)) { if (fd >= 0) close(fd); return -EBADF; }
    size_t got = 0;
    uint8_t more;
    int r = 0, t0 = safe_mono_ms();
    /* 64 bytes and the end: anything else is not a key. One deadline for all of it, so a byte now and then doesn't add to it */
    while (!r) {
        struct pollfd p = { fd, POLLIN, 0 };
        int wait = safe_left_ms(t0, SAFE_KEY_MS), k = poll(&p, 1, wait);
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

static int k_mount(const char *dev, const char *dir, int ro) {
    return mount(dev, dir, "ext4", MS_NOSUID | MS_NODEV | (ro ? MS_RDONLY : 0), "errors=remount-ro") ? -errno : 0;
}

/* /sys/class/bdi/<the mapping's own numbers>/: strict_limit, so that the limit counts always and not only when the whole computer has a lot waiting, and max_bytes */
static int k_less_waiting(unsigned maj, unsigned min) {
    char p[80], v[16];
    const char *const f[] = { "strict_limit", "max_bytes" };
    for (int i = 0; i < 2; i++) {
        snprintf(p, sizeof p, "/sys/class/bdi/%u:%u/%s", maj, min, f[i]);
        int n = snprintf(v, sizeof v, "%u", i ? SAFE_WAITING_MAX : 1u), fd = open(p, O_WRONLY | O_CLOEXEC), e = fd < 0 ? -errno : 0;
        if (!e && write(fd, v, (size_t)n) != n) e = errno ? -errno : -EIO;
        if (fd >= 0) close(fd);
        if (e) return e;
    }
    return 0;
}

static int k_own(const char *dir) {
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0) return -errno;
    int r = fchmod(d, 0700) ? -errno : 0;
    close(d);
    return r;
}

static void k_close(int fd) { close(fd); }
/* the action runs in a child of the session's helper: without its parent, nobody is waiting and nothing should be mounted */
static int k_orphan(void) { return admin_parent_gone(); }

#ifndef SAFE_TEST
static
#endif
const SafeSys safe_kernel = {
    k_open_file, k_stat_file, k_local_fs, safe_in_safe, k_loop_attach, k_dm_create, safe_load_inner, k_dm_load, k_dm_open, safe_given_up, k_fs_bytes, k_read_key, k_key_add, k_key_drop, k_tool,
    k_mkpoint, k_mount, k_less_waiting, k_own, k_close, k_orphan, k_open_new_dir, fstool_rescue,
};
const SafeSys *safe_sys = &safe_kernel;

/* ================= safe-open ================= */

typedef struct { int fresh, ro, rescue; uint64_t off, len, max; SafeId id; const char *path, *to; } OpenArg;

/* the argument, taken apart in place; 0 */
static int parse_open(char *a, OpenArg *o) {
    char *f[7];
    const int n = strncmp(a, "rescue\n", 7) ? 6 : 7;        /* one more: where to */
    for (int i = 0; i < n; i++) {
        f[i] = a;
        char *nl = strchr(a, '\n');
        if (!nl != (i == n - 1)) return -1;
        if (nl) { *nl = 0; a = nl + 1; }
    }
    const char *e;
    if (!strcmp(f[0], "new")) o->fresh = 1; else if (!strcmp(f[0], "old") || !strcmp(f[0], "ro") || !strcmp(f[0], "rescue")) o->fresh = 0; else return -1;
    o->ro = f[0][0] == 'r';
    o->rescue = n == 7;
    o->to = o->rescue ? f[6] : "";
    if (o->rescue && (o->to[0] != '/' || strlen(o->to) >= PATH_MAX)) return -1;
    if (!(e = safedm_num(f[1], INT64_MAX, &o->off)) || *e || !(e = safedm_num(f[2], INT64_MAX, &o->len)) || *e ||
        !(e = safedm_num(f[3], INT64_MAX, &o->max)) || *e || safedm_id(f[4], &o->id)) return -1;
    o->path = f[5];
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

/* the ext4 inside doesn't go past the end of the file */
static int whole(const OpenArg *a, int dev) {
    uint64_t n = 0;
    int e = a->max ? safe_sys->fs_bytes(dev, &n) : -ENOENT;
    if (e == -ENOENT) return 1;                                /* e2fsck will say */
    if (e || n > a->len) { fprintf(stderr, "safe: its file is shorter than what is in it\n"); return 0; }
    return 1;
}

static int rescue_step(void *ud, uint64_t bytes) {
    (void)ud;
    admin_say("LOG", "rescued %llu", (unsigned long long)bytes);     /* i18n-ok */
    return safe_room_sys->wait(0) || safe_room_sys->orphan();
}
/* The files, out. The mapping is this process's meanwhile: whoever closes the safe (the person, a sleep, a sign-out) finds the keeper's lock taken and asks it to let go, as with
 * the pause of one that grows (safe_end.c hold) */
static const char *rescue(const AdminReq *r, const OpenArg *a, const char *name, const char *dm, char *said, size_t n) {
    const SafeSys *s = safe_sys;
    const SafeEndSys *k = safe_end_sys;
    FsToolRescue how;
    int out = s->open_new_dir(r, a->to), h, e;
    if (out < 0) { safe_failed("the folder for its files", out); return "folder"; }
    safe_room_sys->signals();
    if ((h = k->hold(name, 0, NULL)) < 0) { s->close(out); return "in-use"; }
    e = s->rescue(dm, out, (unsigned)r->uid, a->len, rescue_step, NULL, &how);
    k->let_go(h, name, 1);
    s->close(out);
    if (e) { fprintf(stderr, "safe: the files couldn't be copied out: %d\n", e); return "failed"; }
    snprintf(said, n, "%ld %llu %s", how.unread, (unsigned long long)how.bytes, how.stopped ? "stopped" : how.no_space ? "space" : how.too_much ? "much" : how.died ? "died" : "all");
    return NULL;
}

static const char *do_open(const AdminReq *r, const OpenArg *a, char *dir, size_t dn) {
    const SafeSys *s = safe_sys;
    const SafeEndSys *k = safe_end_sys;
    int file = -1, lock = -1, loop = -1, dev = -1, in = -1, made = 0, made_in = 0;
    const char *why = NULL;
    char name[96], uuid[128], iname[96], dm[24], leaf[224];
    uint8_t key[SAFE_KEY_BYTES] = { 0 };
    /* 1 the file, as the person: a regular one of theirs, on a local disk and not inside a safe, and the one lord-vault read */
    if ((file = s->open_file(r, a->path, a->ro)) < 0) return file == -ENOENT ? "missing" : "place";
    SafeId id = { 0 };
    uint64_t size = 0;
    unsigned uid = 0, lmaj = 0, lmin = 0, bmaj = 0, bmin = 0, dma = 0, mi = 0;
    const uint64_t sectors = (a->max ? a->max : a->len) / 512;
    int regular = 0;
    if (s->stat_file(file, &id.maj, &id.min, &id.ino, &size, &uid, &regular) || !regular || uid != (unsigned)r->uid ||
        !s->local_fs(file) || s->in_safe(id.maj, id.min)) why = "place";
    else if (id.maj != a->id.maj || id.min != a->id.min || id.ino != a->id.ino) why = "changed";
    else if (!safedm_range_ok(a->off, a->len, size) || !safedm_max_ok(a->max, a->len)) why = "numbers";
    if (why) goto out;
    STEP(1);
    /* the key, whole, before anything is held or made: how long that takes is up to who asks */
    mlock(key, sizeof key);
    int e = s->read_key(key), others, is, gen;
    if (e) { safe_failed("reading the key", e); why = "failed"; goto out; }
    if ((lock = k->lock((unsigned)r->uid)) < 0) { safe_failed("the lock", lock); why = "failed"; goto out; }
    others = safe_sweep((unsigned)r->uid, &id, &is, &gen);
    if (others < 0) { safe_failed("the list of what is open", others); why = "failed"; goto out; }
    if (is || gen < 0) { why = "in-use"; goto out; }
    safedm_name(&id, gen, name, sizeof name);
    safedm_uuid(&id, gen, (unsigned)r->uid, uuid, sizeof uuid);
    if (others >= SAFE_OPEN_MAX) { why = "too-many"; goto out; }
    /* 2 the loop device, over the encrypted part only */
    if ((loop = s->loop_attach(file, a->off, a->max ? 0 : a->len, a->ro, &lmaj, &lmin)) < 0) { safe_failed("the loop device", loop); why = "failed"; goto out; }
    STEP(2);
    bmaj = lmaj; bmin = lmin;
    if (a->max) {
        safedm_in_name(&id, gen, iname, sizeof iname);
        safedm_in_uuid(&id, gen, (unsigned)r->uid, uuid, sizeof uuid);
        if ((e = s->dm_create(iname, uuid, &bmaj, &bmin))) { safe_failed("making the inner mapping", e); why = e == -EBUSY ? "in-use" : "failed"; goto out; }
        made_in = 1;
        STEP(10);
        if ((e = k->dm_load_error(iname, sectors))) { safe_failed("its placeholder", e); why = "failed"; goto out; }
        if ((in = s->dm_open(bmin, 1)) < 0) { safe_failed("opening the inner mapping", in); why = "failed"; goto out; }
        if ((e = k->dm_remove(iname, 1))) { safe_failed("promising its removal", e); why = "failed"; goto out; }
        made_in = 0;
        STEP(11);
        if ((e = s->dm_load_in(iname, a->len / 512, sectors, lmaj, lmin, a->ro)) || (e = k->dm_resume(iname, 0))) { safe_failed("the inner mapping's table", e); why = "failed"; goto out; }
        STEP(12);
        safedm_uuid(&id, gen, (unsigned)r->uid, uuid, sizeof uuid);
    }
    /* 3 the mapping: the kernel refuses a second one of the same file */
    e = s->dm_create(name, uuid, &dma, &mi);
    if (e) { safe_failed("making the mapping", e); why = e == -EBUSY ? "in-use" : "failed"; goto out; }
    made = 1;
    STEP(3);
    /* 4 and 5: from the promise on, whatever happens to this process, the kernel removes the mapping. A kill before it leaves one
     * without a key: there isn't any in the kernel yet */
    if ((e = k->dm_load_error(name, sectors))) { safe_failed("the placeholder", e); why = "failed"; goto out; }
    STEP(4);
    if ((dev = s->dm_open(mi, 0)) < 0) { safe_failed("opening the mapping", dev); why = "failed"; goto out; }
    if ((e = k->dm_remove(name, 1))) { safe_failed("promising its removal", e); why = "failed"; goto out; }
    made = 0;
    STEP(5);
    /* 6 the key goes to the kernel only now */
    {
        char desc[128], params[320];
        snprintf(desc, sizeof desc, "lordsafe:%s", name);
        snprintf(params, sizeof params, "aes-xts-plain64 :%d:logon:%s 0 %u:%u 0 %s", SAFE_KEY_BYTES, desc, bmaj, bmin, a->ro ? "1 sector_size:4096" : "2 sector_size:4096 allow_discards");
        long ring = s->key_add(desc, key);
        explicit_bzero(key, sizeof key);
        if (ring < 0) { safe_failed("the keyring", (int)ring); why = "failed"; goto out; }
        e = s->dm_load(name, sectors, params, a->ro);
        STEP(6);
        s->key_drop(ring);
        if (e) { safe_failed("loading the table", e); why = "failed"; goto out; }
    }
    s->close(lock);
    lock = -1;
    /* 7 */
    if ((e = k->dm_resume(name, 0))) { safe_failed("starting the mapping", e); why = "failed"; goto out; }
    STEP(7);
    if (a->max && !a->ro && (e = s->less_waiting(dma, mi))) safe_failed("a limit on what waits to be written (it opens all the same)", e);
    /* 8 the file system, made and checked by its tools without root's powers (fstool.c) */
    snprintf(dm, sizeof dm, "dm-%u", mi);
    if (a->fresh) {
        char ext[160], blocks[24];
        int n = snprintf(ext, sizeof ext, "root_owner=%u:%u,nodiscard", (unsigned)r->uid, (unsigned)r->gid);
        const char *const mk[] = { "-q", "-F", "-m", "0", "-i", "65536", "-J", "size=32", "-E", ext, FSTOOL_FD_PATH, NULL };
        /* one that grows: as large as its file and not as the device, with room kept for the group descriptors of its maximum; and more files for each byte,
         * because each piece it grows by brings only its own */
        const char *const mg[] = { "-q", "-F", "-m", "0", "-b", "4096", "-i", "16384", "-J", "size=32", "-E", ext, FSTOOL_FD_PATH, blocks, NULL };
        uint64_t most = a->max / 4096 < UINT32_MAX ? a->max / 4096 : UINT32_MAX;
        snprintf(blocks, sizeof blocks, "%llu", (unsigned long long)(a->len / 4096));
        if (a->max) n += snprintf(ext + n, sizeof ext - (size_t)n, ",lazy_itable_init=0");
        if (a->max && most > a->len / 4096) snprintf(ext + n, sizeof ext - (size_t)n, ",resize=%llu", (unsigned long long)most);
        if ((e = s->tool("/usr/sbin/mkfs.ext4", a->max ? mg : mk, dm))) { fprintf(stderr, "safe: mkfs.ext4: %d\n", e); why = "failed"; goto out; }
    }
    if (!whole(a, dev)) { why = "check"; goto out; }
    /* only what can't lose anything (-p). What it doesn't dare to repair isn't repaired here, ever: -y answers yes to everything, and leaves files without a name or
     * without contents. And nothing is guessed from the marks in the file system: they look the same whatever left them there */
    const char *const ck[] = { a->ro ? "-n" : "-p", "-f", FSTOOL_FD_PATH, NULL };
    /* and one that it couldn't repair before isn't tried again, not to write a byte more in it */
    if (a->rescue && !s->given_up(dev)) { fprintf(stderr, "safe: a rescue of one that no check gave up\n"); why = "failed"; goto out; }
    if (!a->ro && !a->fresh && s->given_up(dev) == 1) { fprintf(stderr, "safe: a check gave it up before: not touched\n"); why = "check"; goto out; }
    e = s->tool("/usr/sbin/e2fsck", ck, dm);
    /* a rescue: 4 and nothing else, the check ended and found errors that it left there. Any other says nothing about what is inside: 8 it couldn't work, 32 it was stopped, 128 and more
     * it died, which an image made to do that can bring about */
    if (a->rescue ? e != 4 : e != 0 && (e != 1 || a->ro)) { fprintf(stderr, "safe: e2fsck: %d\n", e); why = e < 0 || (a->rescue && !e) ? "failed" : "check"; goto out; }
    if (!whole(a, dev)) { why = "check"; goto out; }            /* its journal may have said more */
    STEP(8);
    if (s->orphan()) { why = "failed"; goto out; }
    if (a->rescue) { why = rescue(r, a, name, dm, dir, dn); goto out; }
    /* 9 */
    leaf_of(a->path, leaf, 220);
    if ((e = s->mkpoint(r, leaf, dir, dn))) { safe_failed("its folder", e); why = "failed"; goto out; }
    char node[32];
    snprintf(node, sizeof node, "/dev/%s", dm);
    if ((e = s->mount(node, dir, a->ro))) { safe_failed("the mount", e); k->rmpoint(dir); why = "check"; goto out; }
    if (a->fresh && s->own(dir)) { k->umount(dir); k->rmpoint(dir); why = "failed"; goto out; }
    STEP(9);
out:
    explicit_bzero(key, sizeof key);
    if (dev >= 0) s->close(dev);
    if (made) k->dm_remove(name, 0);
    if (in >= 0) s->close(in);                                 /* the cipher's table holds it, if there is one */
    if (made_in) k->dm_remove(iname, 0);
    if (loop >= 0) s->close(loop);
    if (lock >= 0) s->close(lock);
    if (file >= 0) s->close(file);
    /* said only when it is so: after a failure the mapping, and the key with it, are gone */
    if ((why || a->rescue) && !made && dev >= 0) safe_wait_gone(name, 3000);
    if ((why || a->rescue) && !made_in && in >= 0) safe_wait_gone(iname, 3000);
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

void safe_act_close(const AdminReq *r, const char *arg, size_t len) {
    SafeId id;
    if (len > 80 || safedm_id(arg, &id)) { no("numbers"); return; }
    const char *why = safe_end((unsigned)r->uid, r->user, &id, SAFE_PLAIN);
    if (why) no(why); else admin_say("OK", "closed");   /* i18n-ok */
}
