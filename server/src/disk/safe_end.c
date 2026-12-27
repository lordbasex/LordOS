/* safe_end.c — closing a safe (safe_end.h). Used by safe-close and safe-thaw in the session's root helper, and by lord-sessiond when a
 * session has ended.
 *
 *   plain     what is frozen is thawed, unused space goes back to the disk, umount2. With a file open: nothing changes, "busy"
 *   certain   only lord-sessiond asks for it, and only after a sign-out. When the plain way fails: syncfs, the table replaced by
 *             `error` (the kernel wipes the key as the cipher's table goes, and frees the loop device), a lazy unmount. A program that
 *             still has a file open gets "Input/output error" for what isn't in memory, and holds a mapping without a key until it ends
 *
 * With the disk its file is on pulled out, in both: who writes in it stops waiting for that disk first (AGENTS.md "2026-12-27, safes whose
 * disk was pulled out").
 *
 * Killed in the middle of the certain one: before the swap the safe is open as it was; after it the key is gone, and the folder that
 * is left goes with the next safe-open, or the next time lord-sessiond looks. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe_end.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/dm-ioctl.h>
#include <linux/fs.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* the log (lordlog.h): which step failed and why, never whose file or what it is called */
void safe_failed(const char *step, int e) { fprintf(stderr, "safe: %s failed: %s\n", step, e < 0 ? strerror(-e) : "its program said no"); }

/* ================= what is asked of the system ================= */

int safe_sysline(const char *path, char *out, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r <= 0) return -1;
    out[r] = 0;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

int safe_in_safe(unsigned maj, unsigned min) {
    char p[64], u[160];
    snprintf(p, sizeof p, "/sys/dev/block/%u:%u/dm/uuid", maj, min);
    return !safe_sysline(p, u, sizeof u) && !strncmp(u, SAFEDM_UUID, sizeof SAFEDM_UUID - 1);
}

int safe_mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int)((t.tv_sec % 1000000) * 1000 + t.tv_nsec / 1000000); }
/* what is left of ms since t0 (the clock above starts again every 11 days) */
int safe_left_ms(int t0, int ms) { int d = safe_mono_ms() - t0; if (d < 0) d += 1000000000; return d < ms ? ms - d : 0; }

/* one file for each person: nothing that one does holds another's */
static int k_lock(unsigned uid) {
    char p[64];
    mkdir(SAFE_LOCK_DIR, 0755);
    snprintf(p, sizeof p, SAFE_LOCK_DIR "/safe-%u.lock", uid);
    int fd = open(p, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600), t0 = safe_mono_ms();
    if (fd < 0) return -errno;
    while (flock(fd, LOCK_EX | LOCK_NB)) {
        int e = errno;
        if ((e != EWOULDBLOCK && e != EINTR) || !safe_left_ms(t0, SAFE_LOCK_MS)) { close(fd); return e == EWOULDBLOCK ? -EBUSY : -e; }
        usleep(20000);
    }
    return fd;
}

int safe_dm_call(unsigned long req, const char *name, const char *uuid, uint32_t flags, void *buf, size_t n) {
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

int safe_dm_load(const char *name, uint64_t sectors, const char *type, const char *params, uint32_t flags) {
    struct { struct dm_ioctl d; struct dm_target_spec t; char p[512]; } b;
    memset(&b, 0, sizeof b);
    size_t n = strlen(params);
    if (n >= sizeof b.p) return -EINVAL;
    b.d.target_count = 1;
    b.t.length = sectors;
    snprintf(b.t.target_type, sizeof b.t.target_type, "%s", type);
    memcpy(b.p, params, n + 1);
    b.t.next = (uint32_t)((sizeof b.t + n + 1 + 7) & ~(size_t)7);
    return safe_dm_call(DM_TABLE_LOAD, name, NULL, flags, &b, sizeof b);
}

typedef struct { struct dm_ioctl d; char x[512]; } DmSmall;

/* the table at work: its kind only (the status asked for is the short one, which has no parameters) */
static int state_of(const char *name, uint64_t *sectors) {
    DmSmall b;
    memset(&b, 0, sizeof b);
    if (safe_dm_call(DM_TABLE_STATUS, name, NULL, DM_NOFLUSH_FLAG, &b, sizeof b) || !(b.d.flags & DM_ACTIVE_PRESENT_FLAG) || !b.d.target_count) return SAFE_EMPTY;
    if (b.d.data_start + sizeof(struct dm_target_spec) > sizeof b) return SAFE_LIVE;
    const struct dm_target_spec *t = (const void *)((const char *)&b + b.d.data_start);
    *sectors = t->length;
    return !strncmp(t->target_type, "error", sizeof t->target_type) ? SAFE_DEAD : SAFE_LIVE;
}

/* Asked of the device mapper itself: a mapping without a table (safe-open killed at step 3) is in no folder of /sys */
static int k_list(unsigned uid, SafeMap *m, int max) {
    static union { struct dm_ioctl d; char b[65536]; } l;
    memset(&l, 0, sizeof l);
    int e = safe_dm_call(DM_LIST_DEVICES, "", NULL, 0, &l, sizeof l), n = 0;
    if (e) return e;
    if (l.d.flags & DM_BUFFER_FULL_FLAG) return -ENOBUFS;
    for (size_t at = l.d.data_start; at + sizeof(struct dm_name_list) < sizeof l;) {
        const struct dm_name_list *x = (const void *)(l.b + at);
        unsigned who;
        DmSmall b;
        if (!x->dev) break;
        memset(&b, 0, sizeof b);
        if (!strncmp(x->name, "lordos-safe-", 12) && strlen(x->name) < sizeof m->name && !safe_dm_call(DM_DEV_STATUS, x->name, NULL, 0, &b, sizeof b)) {
            SafeMap s = { .major = major(b.d.dev), .minor = minor(b.d.dev), .opened = b.d.open_count, .ro = !!(b.d.flags & DM_READONLY_FLAG) };
            b.d.uuid[sizeof b.d.uuid - 1] = 0;
            if (!safedm_parse(b.d.uuid, &who, &s.id, &s.gen) && who == uid && n < max) {
                snprintf(s.name, sizeof s.name, "%s", x->name);
                s.state = state_of(x->name, &s.sectors);
                m[n++] = s;
            }
        }
        if (!x->next) break;
        at += x->next;
    }
    return n;
}

/* what a killed safe-open left of the mapping under a cipher: without a table or with only the placeholder, so it holds nothing */
static void k_sweep_in(unsigned uid) {
    static union { struct dm_ioctl d; char b[65536]; } l;
    char want[40];
    memset(&l, 0, sizeof l);
    if (safe_dm_call(DM_LIST_DEVICES, "", NULL, 0, &l, sizeof l) || l.d.flags & DM_BUFFER_FULL_FLAG) return;
    snprintf(want, sizeof want, SAFEDM_IN_UUID "%u-", uid);
    for (size_t at = l.d.data_start; at + sizeof(struct dm_name_list) < sizeof l;) {
        const struct dm_name_list *x = (const void *)(l.b + at);
        DmSmall b;
        if (!x->dev) break;
        memset(&b, 0, sizeof b);
        if (!strncmp(x->name, "lordos-safein-", 14) && strlen(x->name) < 96 && !safe_dm_call(DM_DEV_STATUS, x->name, NULL, 0, &b, sizeof b) &&
            !strncmp(b.d.uuid, want, strlen(want)) && !b.d.open_count) { memset(&b, 0, sizeof b); safe_dm_call(DM_DEV_REMOVE, x->name, NULL, 0, &b, sizeof b); }
        if (!x->next) break;
        at += x->next;
    }
}

static int k_dm_status(const char *name) { DmSmall b; memset(&b, 0, sizeof b); return safe_dm_call(DM_DEV_STATUS, name, NULL, 0, &b, sizeof b); }

static int k_dm_remove(const char *name, int deferred) {
    DmSmall b;
    memset(&b, 0, sizeof b);
    int r = safe_dm_call(DM_DEV_REMOVE, name, NULL, deferred ? DM_DEFERRED_REMOVE : 0, &b, sizeof b);
    /* the promise, not the removal: without the flag in the answer it is already gone */
    return !r && deferred && !(b.d.flags & DM_DEFERRED_REMOVE) ? -ENXIO : r;
}

static int k_dm_load_error(const char *name, uint64_t sectors) { return safe_dm_load(name, sectors, "error", "", 0); }

/* with a table waiting, the kernel suspends the mapping (which writes what the file system has pending, unless quick), swaps and goes on */
static int k_dm_resume(const char *name, int quick) {
    DmSmall b;
    memset(&b, 0, sizeof b);
    return safe_dm_call(DM_DEV_SUSPEND, name, NULL, quick ? DM_SKIP_LOCKFS_FLAG : 0, &b, sizeof b);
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

/* Read whole: the paths in it are the person's (what they mount, and where), and part of a long line must never be taken for another.
 * fn: 1 to stop */
static int mountinfo(int (*fn)(void *ud, unsigned id, unsigned ma, unsigned mi, char *at), void *ud) {
    FILE *f = fopen("/proc/self/mountinfo", "re");
    char *line = NULL;
    size_t cap = 0;
    if (!f) return -errno;
    for (int stop = 0; !stop && getline(&line, &cap, f) > 0;) {
        unsigned id, ma, mi;
        int n = 0;
        if (sscanf(line, "%u %*u %u:%u %*s %n", &id, &ma, &mi, &n) != 3 || !n) continue;
        line[n + strcspn(line + n, " ")] = 0;
        unescape(line + n);
        stop = fn(ud, id, ma, mi, line + n);
    }
    free(line);
    fclose(f);
    return 0;
}

typedef struct { unsigned mi; char base[96]; size_t bl, o, n; char *dirs; int k; } Where;
static int where(void *ud, unsigned id, unsigned ma, unsigned mi, char *at) {
    Where *w = ud;
    size_t l = strlen(at);
    (void)id;
    if (mi != w->mi || !safe_in_safe(ma, mi) || strncmp(at, w->base, w->bl) || strchr(at, '\n') || w->o + l + 2 > w->n) return 0;
    memcpy(w->dirs + w->o, at, l);
    w->o += l;
    w->dirs[w->o++] = '\n';
    w->dirs[w->o] = 0;
    w->k++;
    return 0;
}
static int k_mounts(unsigned mi, const char *user, char *dirs, size_t n) {
    Where w = { .mi = mi, .dirs = dirs, .n = n };
    dirs[0] = 0;
    w.bl = (size_t)snprintf(w.base, sizeof w.base, "/media/%.64s/", user);
    int e = mountinfo(where, &w);
    return e ? e : w.k;
}

static int k_umount(const char *dir) { return umount2(dir, UMOUNT_NOFOLLOW) ? -errno : 0; }
static int k_detach(const char *dir) { return umount2(dir, MNT_DETACH | UMOUNT_NOFOLLOW) ? -errno : 0; }
static void k_rmpoint(const char *dir) { rmdir(dir); }

typedef struct { unsigned id, mi; int ours; } Which;
static int which(void *ud, unsigned id, unsigned ma, unsigned mi, char *at) {
    Which *w = ud;
    (void)at;
    if (id != w->id) return 0;
    w->ours = mi == w->mi && safe_in_safe(ma, mi);
    return 1;
}
/* The top folder of that mapping's file system, and of no other. It belongs to the person, who can mount something over it (a FUSE file
 * system, which a program of theirs answers for). So first only its name is held (O_PATH), which asks nothing of whoever is there; the kernel
 * says which mount that is; and only when it is the safe's is it opened, from that same place */
static int k_top(const char *dir, unsigned mi) {
    char p[64], t[256];
    int name = open(dir, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), fd = -EBUSY;
    if (name < 0) return -errno;
    snprintf(p, sizeof p, "/proc/self/fdinfo/%d", name);
    int f = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t r = f >= 0 ? read(f, t, sizeof t - 1) : -1;
    if (f >= 0) close(f);
    t[r > 0 ? r : 0] = 0;
    const char *m = strstr(t, "mnt_id:");
    Which w = { m ? (unsigned)strtoul(m + 7, NULL, 10) : 0, mi, 0 };
    if (w.id) mountinfo(which, &w);
    if (w.ours && (fd = openat(name, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) fd = -errno;
    close(name);
    return fd;
}

/* a piece at a time until ms are over, from one chosen at random: a big safe is done over several closings */
static int k_trim(int fd, int ms) {
    int t0 = safe_mono_ms(), r = 0;
    struct statvfs v;
    const uint64_t piece = 1ull << 30;
    uint64_t n = !fstatvfs(fd, &v) ? ((uint64_t)v.f_blocks * v.f_frsize + piece) / piece + 1 : 1, at = 0;
    if (getrandom(&at, sizeof at, GRND_NONBLOCK) != sizeof at) at = 0;
    if (syncfs(fd)) r = -errno;                                /* what was just deleted counts as unused only once it is written down */
    for (uint64_t i = 0; i < n && safe_left_ms(t0, ms); i++) {
        struct fstrim_range g = { .start = (at + i) % n * piece, .len = piece };
        if (ioctl(fd, FITRIM, &g) && errno != EINVAL) { r = -errno; break; }     /* EINVAL: past the end */
    }
    return r;
}

/* in a process of its own, which stays behind if the disk doesn't answer */
static int k_sync(int fd, int ms) {
    pid_t p = fork();
    if (p < 0) return -errno;
    if (!p) _exit(syncfs(fd) != 0);
    for (int t0 = safe_mono_ms(), st;; usleep(10000)) {
        pid_t r = waitpid(p, &st, WNOHANG);
        if (r == p) return WIFEXITED(st) && !WEXITSTATUS(st) ? 0 : -EIO;
        if ((r < 0 && errno != EINTR) || !safe_left_ms(t0, ms)) { kill(p, SIGKILL); return -ETIMEDOUT; }
    }
}

/* Who may freeze or thaw a safe has the lock on its file, and the file says whether it is frozen ("<uid>") or not (""). The lock goes
 * when its process ends, however it ends; what the file says stays: frozen and without a lock is a keeper that was killed. A record
 * lock, not flock, because the kernel then says whose it is */
static int k_hold(const char *name, int ms, int *frozen) {
    char p[160], c[16];
    int t0 = safe_mono_ms();
    pid_t asked = 0;                                            /* the last one: if another keeper took its place, that one too */
    mkdir(SAFE_LOCK_DIR, 0755);
    snprintf(p, sizeof p, SAFE_LOCK_DIR "/safe-room-%s", name);
    for (;;) {
        int fd = open(p, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
        struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
        struct stat a, b;
        if (fd < 0) return -errno;
        if (!fcntl(fd, F_SETLK, &l)) {
            if (!fstat(fd, &a) && !lstat(p, &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev) {      /* (not one removed meanwhile) */
                ssize_t r = pread(fd, c, sizeof c - 1, 0);
                c[r > 0 ? r : 0] = 0;
                if (frozen) *frozen = r > 0 ? atoi(c) : 0;
                return fd;
            }
            close(fd);
            continue;
        }
        if (ms > 0 && !fcntl(fd, F_GETLK, &l) && l.l_type != F_UNLCK && l.l_pid > 1 && l.l_pid != asked) { kill(l.l_pid, SIGTERM); asked = l.l_pid; }
        close(fd);
        if (ms <= 0 || !safe_left_ms(t0, ms)) return -EBUSY;
        usleep(20000);
    }
}
static void k_mark(int h, int uid) {
    char t[24];
    int n = uid ? snprintf(t, sizeof t, "%d\n", uid) : 0;
    if (ftruncate(h, 0) || (n && pwrite(h, t, (size_t)n, 0) != n)) safe_failed("its mark", -errno);
}
static int k_freeze(int fd, int on) {
    int r = ioctl(fd, on ? FIFREEZE : FITHAW, 0) ? -errno : 0;
    return !on && r == -EINVAL ? 0 : r;                        /* it wasn't frozen */
}
static void k_let_go(int h, const char *name, int gone) {
    char p[160];
    snprintf(p, sizeof p, SAFE_LOCK_DIR "/safe-room-%s", name);
    if (gone) unlink(p);
    close(h);
}
static void k_close(int fd) { close(fd); }
static int k_disk_gone(const SafeId *id) { return safedm_disk_gone("/sys", id); }
/* undoes safe_admin.c k_less_waiting, for a safe's own mapping and no other device */
static int k_no_limit(unsigned maj, unsigned min) {
    char p[80];
    if (!safe_in_safe(maj, min)) return -ENODEV;
    snprintf(p, sizeof p, "/sys/class/bdi/%u:%u/strict_limit", maj, min);
    int fd = open(p, O_WRONLY | O_CLOEXEC), e = fd < 0 ? -errno : write(fd, "0", 1) == 1 ? 0 : -errno;
    if (fd >= 0) close(fd);
    return e == -ENOENT ? 0 : e;                               /* older than 6.2: it never had one */
}
static void k_nap(int ms) { usleep((useconds_t)ms * 1000); }

#ifndef SAFE_TEST
static
#endif
const SafeEndSys safe_end_kernel = { k_lock, k_list, k_sweep_in, k_dm_status, k_dm_remove, k_dm_load_error, k_dm_resume, k_mounts, k_umount, k_detach, k_rmpoint,
                                     k_top, k_trim, k_sync, k_hold, k_mark, k_freeze, k_let_go, k_close, k_nap, k_disk_gone, k_no_limit };
const SafeEndSys *safe_end_sys = &safe_end_kernel;

/* ================= the rules ================= */

int safe_wait_gone(const char *name, int ms) {
    for (int t = 0;; t += 20) {
        if (safe_end_sys->dm_status(name) == -ENXIO) return 0;
        if (t >= ms) return -1;
        safe_end_sys->nap(20);
    }
}

/* the folders of a mapping: all of them, unmounted lazily (only without its key), with whatever the person mounted over them: from the top,
 * until the safe's own is gone */
static void bury(const SafeMap *m, const char *user) {
    static char dirs[PATH_MAX * 2];
    for (int i = 0; i < 64 && safe_end_sys->mounts(m->minor, user, dirs, sizeof dirs) > 0; i++) {
        *strchr(dirs, '\n') = 0;
        int e = safe_end_sys->detach(dirs);
        if (e) { safe_failed("leaving its folder", e); return; }
        safe_end_sys->rmpoint(dirs);
    }
}

int safe_sweep(unsigned uid, const SafeId *id, int *is, int *gen) {
    static SafeMap m[SAFE_MAPS_MAX];
    int n = safe_end_sys->list(uid, m, SAFE_MAPS_MAX), open = 0, used = 0;
    if (is) *is = 0;
    for (int i = 0; i < n; i++) {
        /* an open safe is always held, by its mount; and with the lock none of these is one that is being made */
        if (!m[i].opened && !safe_end_sys->dm_remove(m[i].name, 0)) continue;
        if (m[i].state != SAFE_DEAD) open++;
        if (!id || !safedm_same(&m[i].id, id)) continue;
        used |= 1 << m[i].gen;
        if (is && m[i].state != SAFE_DEAD) *is = 1;
    }
    safe_end_sys->sweep_in(uid);                               /* after: one that held it may just have gone */
    if (gen) { *gen = 0; while (*gen <= SAFE_GEN_MAX && used & 1 << *gen) ++*gen; if (*gen > SAFE_GEN_MAX) *gen = -1; }
    return n < 0 ? n : open;
}

int safe_live(unsigned uid, const SafeId *id, SafeMap *out) {
    static SafeMap m[SAFE_MAPS_MAX];
    int n = safe_end_sys->list(uid, m, SAFE_MAPS_MAX);
    for (int i = 0; i < n; i++) if (m[i].state != SAFE_DEAD && safedm_same(&m[i].id, id)) { *out = m[i]; return 0; }
    return n < 0 ? n : -ENXIO;
}

/* only for the certain way: what the person mounted over it goes first (the lazy unmount that follows would take it along anyway), so that what
 * waits in it can be thawed and written */
static int uncovered(const char *dir, unsigned mi) {
    int top;
    for (int i = 0; (top = safe_end_sys->top(dir, mi)) == -EBUSY && i < 32; i++) if (safe_end_sys->detach(dir)) break;
    return top;
}

static const char *certain(unsigned uid, const SafeMap *m, const char *user, const char *dir) {
    const SafeEndSys *s = safe_end_sys;
    int top = dir ? uncovered(dir, m->minor) : -ENOENT, e = top >= 0 ? s->sync(top, SAFE_SYNC_MS) : 0;
    if (top >= 0) s->close(top);
    if (e) safe_failed("writing what was pending", e);          /* and it goes on: the key has to go */
    if ((e = s->dm_load_error(m->name, m->sectors))) { safe_failed("loading the end's table", e); return "failed"; }
    SAFE_STEP(20);
    if ((e = s->dm_resume(m->name, 0)) && (safe_failed("the swap", e), e = s->dm_resume(m->name, 1))) { safe_failed("the quick swap", e); return "failed"; }
    SAFE_STEP(21);
    bury(m, user);
    SAFE_STEP(22);
    /* said only when it is so: no cipher's table, and so no key, for that file */
    SafeMap now;
    return safe_live(uid, &m->id, &now) == -ENXIO ? NULL : "held";
}

const char *safe_end(unsigned uid, const char *user, const SafeId *id, int how) {
    const SafeEndSys *s = safe_end_sys;
    static char dirs[PATH_MAX * 2];
    SafeMap m;
    int lock = s->lock(uid), frozen = 0;                       /* not while a safe-open is setting up */
    if (lock < 0) return "failed";
    int e = safe_live(uid, id, &m);
    if (e) { s->close(lock); return e == -ENXIO ? "missing" : "failed"; }
    int n = s->mounts(m.minor, user, dirs, sizeof dirs);
    if (n <= 0 && m.ro) {
        /* its files are being copied out (safe_admin.c rescue): whoever does it is asked to end, and then everything of it goes */
        s->close(lock);
        int r = s->hold(m.name, SAFE_HOLD_MS, &frozen);
        if (r >= 0) s->let_go(r, m.name, 1);
        if (!safe_wait_gone(m.name, 3000)) return NULL;
        return how == SAFE_CERTAIN ? certain(uid, &m, user, NULL) : "held";
    }
    if (n <= 0) {
        /* no folder: either a leftover nobody holds, or something still holds what was unmounted */
        e = m.opened ? -EBUSY : s->dm_remove(m.name, 0);
        s->close(lock);
        if (!e || !safe_wait_gone(m.name, 0)) return NULL;
        return how == SAFE_CERTAIN ? certain(uid, &m, user, NULL) : "held";
    }
    s->close(lock);
    /* Its disk was pulled out: nothing that waits can be written any more, and the kernel's share of the 16 MB for a disk that writes nothing can come down to
     * none, with who writes in it waiting for ever — the growth's own writer included, which would then never let the hold below take it. So lift the limit first:
     * they go on, get their error and end, and the hold can succeed. It drops no data, and stays gated on root itself seeing the disk gone */
    if (s->disk_gone(&m.id) && (e = s->no_limit(m.major, m.minor))) safe_failed("letting who writes in it go on", e);
    /* nobody freezes it from here on; and unmounted while frozen it would stay in the kernel, key and all */
    int h = s->hold(m.name, SAFE_HOLD_MS, &frozen);
    if (h < 0) { safe_failed("its keeper", h); if (how == SAFE_PLAIN) return "failed"; }
    const char *why = NULL;
    char *d = dirs, *nl;
    for (; !why && (nl = strchr(d, '\n')); d = nl + 1) {
        *nl = 0;
        int top = how == SAFE_CERTAIN ? uncovered(d, m.minor) : s->top(d, m.minor);
        /* something of the person's is mounted over it: it is in use, and that isn't ours to unmount */
        if (top < 0) { why = top == -EBUSY ? "busy" : "failed"; break; }
        if (d == dirs) {
            if ((frozen || h < 0) && (e = s->freeze(top, 0))) { safe_failed("thawing it", e); if (how == SAFE_PLAIN) why = "failed"; }
            else if (frozen) s->mark(h, 0);
            /* on a full disk what waited is writing again: no longer than needed */
            if (!why && !frozen && (e = s->trim(top, SAFE_TRIM_MS)) && e != -EOPNOTSUPP && e != -EROFS) safe_failed("giving space back", e);
        }
        s->close(top);
        if (why) break;
        /* a thumbnailer or a folder being listed lets go in a moment; an open file doesn't */
        for (int t = 0; t < (frozen ? 3 : 10) && (e = s->umount(d)) == -EBUSY; t++) s->nap(100);
        if (e) { why = e == -EBUSY ? "busy" : "failed"; break; }
        SAFE_STEP(19);
        s->rmpoint(d);
    }
    /* unmounted is not closed: a program with its own view of the disks may hold it, and then the key is still there (16.2) */
    if (!why && safe_wait_gone(m.name, 3000)) why = "held";
    /* and the one under it, with the loop device: the file is let go a moment later (a safe that doesn't grow has none) */
    if (!why) {
        char in[96];
        safedm_in_name(&m.id, m.gen, in, sizeof in);
        if (safe_wait_gone(in, 3000)) safe_failed("letting go of its file", -EBUSY);
    }
    if (why && how == SAFE_CERTAIN) why = certain(uid, &m, user, strcmp(why, "held") ? d : NULL);
    if (h >= 0) s->let_go(h, m.name, !why);
    return why;
}

int safe_end_all(unsigned uid, const char *user, int how) {
    static SafeMap m[SAFE_MAPS_MAX];
    int lock = safe_end_sys->lock(uid);
    if (lock < 0) return -1;
    safe_sweep(uid, NULL, NULL, NULL);
    int n = safe_end_sys->list(uid, m, SAFE_MAPS_MAX), left = n < 0;
    safe_end_sys->close(lock);
    for (int i = 0; i < n; i++) {
        if (m[i].state == SAFE_DEAD) { bury(&m[i], user); continue; }
        const char *why = safe_end(uid, user, &m[i].id, how);
        if (why && strcmp(why, "missing")) left++;
    }
    return left;
}

int safe_thaw(unsigned uid, const char *user, const SafeId *id, int ask) {
    const SafeEndSys *s = safe_end_sys;
    static char dirs[PATH_MAX * 2];
    SafeMap m;
    int frozen = 0, e = safe_live(uid, id, &m);
    if (e && e != -ENXIO) return e;
    for (int g = 0; e && g <= SAFE_GEN_MAX; g++) {              /* closed meanwhile: only its mark is left */
        safedm_name(id, g, m.name, sizeof m.name);
        int h = s->hold(m.name, 0, &frozen);
        if (h >= 0) s->let_go(h, m.name, !frozen || frozen == (int)uid);     /* never another person's: it is how that one is found */
    }
    if (e) return -ENXIO;
    int h = s->hold(m.name, ask ? SAFE_HOLD_MS : 0, &frozen);
    if (h < 0) return h;
    if (frozen && s->mounts(m.minor, user, dirs, sizeof dirs) > 0) {
        *strchr(dirs, '\n') = 0;
        int top = s->top(dirs, m.minor);
        e = top < 0 ? top : 0;
        for (int t = 0; top >= 0 && t < 3 && (e = s->freeze(top, 0)); t++) s->nap(50);
        if (top >= 0) s->close(top);
        if (e) safe_failed("thawing it", e); else s->mark(h, 0);
        s->let_go(h, m.name, 0);
        return e;
    }
    s->let_go(h, m.name, 0);
    return frozen ? -ENOENT : 0;
}

/* ================= what is there, without asking the device mapper ================= */

int safe_users(unsigned *uids, int max) {
    DIR *d = opendir("/sys/block");
    struct dirent *x;
    int n = 0;
    while (d && (x = readdir(d))) {
        char p[300], u[160];
        unsigned uid;
        SafeId id;
        if (!safedm_devname(x->d_name)) continue;
        snprintf(p, sizeof p, "/sys/block/%.32s/dm/uuid", x->d_name);
        if (safe_sysline(p, u, sizeof u) || safedm_parse(u, &uid, &id, NULL)) continue;
        /* without a disk below it there is no key either: what a certain close left */
        snprintf(p, sizeof p, "/sys/block/%.32s/slaves", x->d_name);
        DIR *s = opendir(p);
        struct dirent *l;
        int below = 0;
        while (s && (l = readdir(s))) below |= l->d_name[0] != '.';
        if (s) closedir(s);
        int i = 0;
        while (i < n && uids[i] != uid) i++;
        if (below && i == n && n < max) uids[n++] = uid;
    }
    if (d) closedir(d);
    return n;
}

void safe_frozen_left(void (*fn)(unsigned uid, const SafeId *id)) {
    DIR *d = opendir(SAFE_LOCK_DIR);
    struct dirent *x;
    while (d && (x = readdir(d))) {
        char p[400], t[32], *e;
        SafeId id;
        if (strncmp(x->d_name, "safe-room-lordos-safe-", 22)) continue;
        char n[96];
        snprintf(n, sizeof n, "%.95s", x->d_name + 22);
        n[strcspn(n, "+")] = 0;
        snprintf(p, sizeof p, SAFE_LOCK_DIR "/%s", x->d_name);
        if (safedm_id(n, &id) || safe_sysline(p, t, sizeof t)) continue;
        unsigned long uid = strtoul(t, &e, 10);
        if (uid && !*e && uid < UINT32_MAX) fn((unsigned)uid, &id);
    }
    if (d) closedir(d);
}
