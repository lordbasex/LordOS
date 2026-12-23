/* safe_room.c — an open safe waits while the disk that holds its file is about to fill (docs/ENCRYPTED-DISKS.md 16.5 and 17.4;
 * AGENTS.md "2026-12-23, Safes: five more steps", e). Without it what programs write in the safe is accepted and lost.
 *
 *   safe-freeze  <major.minor.inode>
 *                LOG frozen         once its file system is (FIFREEZE): who writes in it waits
 *                OK <why>           when it is thawed again: room, asked, stuck; or "room" at once, when there was no need
 *                ERR safe.<word>    not frozen
 *   safe-thaw    <major.minor.inode>
 *                OK thawed
 *
 * safe-freeze STAYS: this process is the safe's keeper, and nothing is frozen without one. It looks at the disk itself before it freezes,
 * whatever lord-server says, and it thaws:
 *   - when there is room again;
 *   - when somebody asks (safe-thaw before a sleep, safe-close, a sign-out): a SIGTERM and it lets go of its lock;
 *   - when lord-server or the helper dies: the same signal, from the kernel (PR_SET_PDEATHSIG);
 *   - when lord-server's own thread waits for the disk (state D) for a second: it is writing in this safe, and with the desktop stuck
 *     nobody could make room.
 * Killed itself (SIGKILL), it leaves its mark without a lock, and the first of these that comes thaws: lord-server, which sees it end
 * without an OK; safe-close; lord-sessiond, which looks every few seconds (remote/sess.c).
 *
 * Only a file system on a mapping of that person's safes is ever frozen: which mount the folder is on is asked of the kernel before it is
 * opened, and the call is made with that descriptor (safe_end.c k_top). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe_admin.h"
#include "safe_end.h"
#include "saferoom.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define LOOK_MS 250
#define STUCK_LOOKS 4

static void no(const char *word) { admin_say("ERR", "safe.%s", word); }   /* i18n-ok */

/* ---- what is asked of the system ---- */

/* the safe's file, by the path the kernel has for the loop device, only to ask how full its disk is: it has to be that very file.
 * A name (O_PATH), not an open file */
static int k_below(unsigned mi, const SafeId *id) {
    char p[400], path[PATH_MAX];
    int fd = -ENOENT;
    snprintf(p, sizeof p, "/sys/block/dm-%u/slaves", mi);
    DIR *d = opendir(p);
    struct dirent *x;
    while (d && fd < 0 && (x = readdir(d))) {
        if (strncmp(x->d_name, "loop", 4)) continue;
        snprintf(p, sizeof p, "/sys/block/%.32s/loop/backing_file", x->d_name);
        struct stat st;
        if (safe_sysline(p, path, sizeof path) || (fd = open(path, O_PATH | O_NOFOLLOW | O_CLOEXEC)) < 0) { fd = -ENOENT; continue; }
        if (fstat(fd, &st) || major(st.st_dev) != id->maj || minor(st.st_dev) != id->min || st.st_ino != id->ino) { close(fd); fd = -ESTALE; }
    }
    if (d) closedir(d);
    return fd;
}
static int k_room(int below, uint64_t *free_, uint64_t *limit) {
    char mem[4096];
    struct statvfs v;
    int fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
    ssize_t r = fd >= 0 ? read(fd, mem, sizeof mem - 1) : 0;
    if (fd >= 0) close(fd);
    mem[r > 0 ? r : 0] = 0;
    if (fstatvfs(below, &v)) return -errno;
    *free_ = (uint64_t)v.f_bavail * v.f_frsize;
    *limit = saferoom_limit(mem);
    return 0;
}
/* a number of /proc/<pid>/stat: its state's letter, or its parent */
static int stat_of(int pid, char *state) {
    char p[64], t[512];
    snprintf(p, sizeof p, "/proc/%d/stat", pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC), parent = 0;
    ssize_t r = fd >= 0 ? read(fd, t, sizeof t - 1) : -1;
    if (fd >= 0) close(fd);
    if (r <= 0) return 0;
    t[r] = 0;
    char *e = strrchr(t, ')');
    return e && sscanf(e + 1, " %c %d", state, &parent) == 2 ? parent : 0;
}
/* lord-server's main thread waits for a disk: it is the parent of the helper, which is ours */
static int k_stuck(void) { char s = 0, h = 0; int ls = stat_of(getppid(), &h); return ls > 1 && stat_of(ls, &s) && s == 'D'; }
static int k_orphan(void) { return admin_parent_gone(); }
/* 1 a signal said to stop, 0 the time went by */
static int k_wait(int ms) {
    sigset_t s;
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 };
    sigemptyset(&s);
    sigaddset(&s, SIGTERM); sigaddset(&s, SIGINT); sigaddset(&s, SIGHUP);
    return sigtimedwait(&s, NULL, &t) > 0;
}
/* from before it freezes: a signal in between must not end us */
static void k_signals(void) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGTERM); sigaddset(&s, SIGINT); sigaddset(&s, SIGHUP);
    sigprocmask(SIG_BLOCK, &s, NULL);
}

#ifndef SAFE_TEST
static
#endif
const SafeRoomSys safe_room_kernel = { k_below, k_room, k_stuck, k_orphan, k_wait, k_signals };
const SafeRoomSys *safe_room_sys = &safe_room_kernel;

/* ---- the keeper ---- */

void safe_act_freeze(const AdminReq *r, const char *arg, size_t len) {
    const SafeRoomSys *k = safe_room_sys;
    const SafeEndSys *s = safe_end_sys;
    static char dir[PATH_MAX * 2];
    SafeId id;
    SafeMap m;
    uint64_t left = 0, limit = 0;
    int below = -1, h = -1, top = -1, frozen = 0, e;
    if (len > 80 || safedm_id(arg, &id)) { no("numbers"); return; }
    k->signals();
    if (safe_live((unsigned)r->uid, &id, &m) || s->mounts(m.minor, r->user, dir, sizeof dir) <= 0) { no("missing"); return; }
    *strchr(dir, '\n') = 0;
    if ((below = k->below(m.minor, &id)) < 0 || (e = k->room(below, &left, &limit))) { safe_failed("asking how full the disk is", below < 0 ? below : e); no("failed"); goto out; }
    if (left >= limit) { admin_say("OK", "room"); goto out; }                /* i18n-ok */
    /* not while it is being closed, and never two */
    if ((h = s->hold(m.name, 0, &frozen)) < 0) { no("in-use"); goto out; }
    /* kept until it is thawed, with this and not by its path: by then the person may have mounted something over the folder. Whoever unmounts it
     * asks us to let go first */
    if ((top = s->top(dir, m.minor)) < 0) { safe_failed("opening its folder", top); no("failed"); goto out; }
    /* the mark first: killed between one and the other, it is thawed for nothing. frozen here: a keeper that was killed left it so */
    s->mark(h, (int)r->uid);
    e = s->freeze(top, 1);
    if (e && !(e == -EBUSY && frozen)) {
        /* EBUSY: root froze it by hand (fsfreeze); it isn't ours to thaw */
        safe_failed("freezing it", e);
        s->mark(h, 0);
        no("failed");
        goto out;
    }
    SAFE_STEP(30);
    admin_say("LOG", "frozen");                                             /* i18n-ok */
    const char *why = NULL;
    for (int stuck = 0; !why;) {
        if (k->wait(LOOK_MS) || k->orphan()) why = "asked";
        else if ((stuck = k->stuck() ? stuck + 1 : 0) >= STUCK_LOOKS) why = "stuck";
        else if (k->room(below, &left, &limit) || left >= limit + SAFE_ROOM_MORE) why = "room";     /* it can't be known: never kept for that */
    }
    for (int t = 0; (e = s->freeze(top, 0)) && t < 20; t++) s->nap(100);
    if (e) { safe_failed("thawing it", e); no("failed"); goto out; }        /* the mark stays: lord-sessiond goes on trying */
    s->mark(h, 0);
    s->close(top);
    top = -1;
    s->let_go(h, m.name, 0);
    h = -1;
    admin_say("OK", "%s", why);                                             /* i18n-ok */
out:
    if (top >= 0) s->close(top);                                            /* before the lock: who waits for it unmounts next */
    if (h >= 0) s->let_go(h, m.name, 0);
    if (below >= 0) s->close(below);
}

void safe_act_thaw(const AdminReq *r, const char *arg, size_t len) {
    SafeId id;
    if (len > 80 || safedm_id(arg, &id)) { no("numbers"); return; }
    int e = safe_thaw((unsigned)r->uid, r->user, &id, 1);
    if (e) no(e == -ENXIO ? "missing" : "failed"); else admin_say("OK", "thawed");   /* i18n-ok */
}
