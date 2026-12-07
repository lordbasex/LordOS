/* xferquar.c — quarantine for what a machine writes into its transfer folder (xferquar.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "xferquar.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

#define XQ_MASK (IN_CREATE | IN_CLOSE_WRITE | IN_ATTRIB | IN_MOVED_TO | IN_ONLYDIR)

static int name_ok(const char *n) {
    return n && n[0] && strcmp(n, ".") && strcmp(n, "..") && !strchr(n, '/');
}

static int no_xattrs;

/* whether the file carries the quarantine mark: by its name in the list, which needs no read permission on the file (a
 * guest's file of mode 000 is still seen as marked, so it isn't changed again at every walk); the guest can't set
 * xattrs (no --xattr), so the name alone is ours */
static int has_mark(const char *self) {
    char small[1024], *b = small;
    ssize_t n = listxattr(self, small, sizeof small);
    if (n < 0 && errno == ERANGE) {
        ssize_t want = listxattr(self, NULL, 0);
        if (want <= 0 || want > (1 << 16) || !(b = malloc((size_t)want))) return 0;
        n = listxattr(self, b, (size_t)want);
    }
    int found = 0;
    for (ssize_t i = 0; n > 0 && i < n; i += (ssize_t)strlen(b + i) + 1)
        if (!strcmp(b + i, "user.lordos.quarantine")) { found = 1; break; }
    if (b != small) free(b);
    return found;
}

int xq_mark_at(int dfd, const char *name, const char *machine_name, const char *machine_id, int *unmarked) {
    if (dfd < 0 || !name_ok(name)) return -1;
    int fd = openat(dfd, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return -1; }
    /* everything below goes to this very inode, through its descriptor: never the name again */
    char self[40];
    snprintf(self, sizeof self, "/proc/self/fd/%d", fd);
    mode_t cur = st.st_mode & 07777, want = cur & ~(mode_t)07111;
    int marked = has_mark(self);
    int changed = 0;
    /* a file system without user xattrs (seen once): only the exec bits, or every walk would lend and take u+w again */
    if (!marked && no_xattrs) { if (unmarked) (*unmarked)++; marked = 1; }
    if (!marked) {
        /* the person's own user xattrs need write permission on the file: lent for the marks, then the mode it gets */
        if (!(cur & 0200) && !chmod(self, want | 0200)) cur = want | 0200;
        char origin[96];
        snprintf(origin, sizeof origin, "lordos-machine:%s", machine_id ? machine_id : "");
        if (setxattr(self, "user.lordos.quarantine", "1", 1, 0)) {
            if (errno == ENOTSUP || errno == EOPNOTSUPP) no_xattrs = 1;
            if (unmarked) (*unmarked)++;
        }
        else {
            changed = 1;
            if (machine_name && machine_name[0]) setxattr(self, "user.lordos.from", machine_name, strlen(machine_name), 0);
            if (machine_id && machine_id[0]) setxattr(self, "user.lordos.machine", machine_id, strlen(machine_id), 0);
            setxattr(self, "user.xdg.origin.url", origin, strlen(origin), 0);
        }
    }
    if (cur != want) { if (!chmod(self, want)) changed = 1; }
    close(fd);
    return changed;
}

int xq_xattrs_ok(int root) {
    char name[64];
    snprintf(name, sizeof name, ".lordos-xattr-probe-%d", (int)getpid());
    unlinkat(root, name, 0);
    int fd = openat(root, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    int ok = !fsetxattr(fd, "user.lordos.probe", "1", 1, 0);
    close(fd);
    unlinkat(root, name, 0);
    return ok;
}

/* ---- the watches this process holds: wd → an O_PATH descriptor of that folder and its depth, so an event's file is
 * put in quarantine at once, through its own folder (inotify gives the same wd for the same folder again) ---- */
typedef struct { int wd, fd, depth; } XqWatch;
static XqWatch W[XQ_WATCHES];
static int nwds;

static int wd_find(int wd, int *at) {
    int lo = 0, hi = nwds;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (W[mid].wd < wd) lo = mid + 1; else hi = mid;
    }
    *at = lo;
    return lo < nwds && W[lo].wd == wd;
}
void xq_forget(int wd) {
    int at;
    if (!wd_find(wd, &at)) return;
    close(W[at].fd);
    memmove(&W[at], &W[at + 1], (size_t)(nwds - at - 1) * sizeof W[0]);
    nwds--;
}

static void watch(int ino, int dfd, int depth, XqStats *st) {
    if (ino < 0) return;
    char self[40];
    snprintf(self, sizeof self, "/proc/self/fd/%d", dfd);
    int wd = inotify_add_watch(ino, self, XQ_MASK);
    if (wd < 0) { st->unwatched++; return; }
    int at;
    /* known: a folder moved since keeps its wd, its depth is the one this walk found (security review of abad153d4) */
    if (wd_find(wd, &at)) { W[at].depth = depth; return; }
    int fd = nwds < XQ_WATCHES ? openat(dfd, ".", O_PATH | O_DIRECTORY | O_CLOEXEC) : -1;
    if (fd < 0) {
        /* full (or out of descriptors): a folder whose events can't be acted on at once isn't watched at all */
        inotify_rm_watch(ino, wd);
        st->unwatched++;
        return;
    }
    memmove(&W[at + 1], &W[at], (size_t)(nwds - at) * sizeof W[0]);
    W[at] = (XqWatch){ wd, fd, depth };
    nwds++;
}

static int budget;

/* a folder the guest made unreadable (mode 000, 0300…) is given u+rx back through an O_PATH descriptor of exactly that
 * folder, so its files can be walked; 0 nothing to do, 1 given back, -1 when it can't be */
static int give_rx(int fd) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISDIR(st.st_mode)) return -1;
    if ((st.st_mode & 0500) == 0500) return 0;
    char self[40];
    snprintf(self, sizeof self, "/proc/self/fd/%d", fd);
    return chmod(self, (st.st_mode & 07777) | 0500) ? -1 : 1;
}

/* name in parent as a folder to read: O_NOFOLLOW; refused for its mode, given u+rx and opened again. → the descriptor;
 * -1 with *gone set when it isn't a folder any more (removed, or replaced by a link or a file: its own event follows) */
static int open_dir(int parent, const char *name, int *gone) {
    *gone = 0;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0) return fd;
    if (errno == ENOENT || errno == ENOTDIR || errno == ELOOP) { *gone = 1; return -1; }
    if (errno != EACCES) return -1;
    int p = openat(parent, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (p < 0) { *gone = errno == ENOENT; return -1; }
    int ok = give_rx(p) >= 0;
    close(p);
    return ok ? openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
}

static void walk(int dfd, int depth, const char *mname, const char *mid, int ino, XqStats *st) {
    /* a folder that can't be read or watched is a limit reached (fail closed), never skipped */
    if (give_rx(dfd) < 0) { st->unreadable++; return; }
    watch(ino, dfd, depth, st);
    /* a description of its own (lord-vm's descriptor of the transfer folder is O_PATH, and a dup would share the offset) */
    int own = openat(dfd, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *d = own >= 0 ? fdopendir(own) : NULL;
    if (!d) { if (own >= 0) close(own); st->unreadable++; return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!name_ok(e->d_name)) continue;
        if (budget-- <= 0) { st->truncated = 1; break; }
        struct stat s;
        if (fstatat(dfd, e->d_name, &s, AT_SYMLINK_NOFOLLOW)) { if (errno != ENOENT) st->unreadable++; continue; }
        if (S_ISREG(s.st_mode)) {
            st->files++;
            if (xq_mark_at(dfd, e->d_name, mname, mid, &st->unmarked) > 0) st->changed++;
        } else if (S_ISDIR(s.st_mode)) {
            if (depth >= XQ_DEPTH) { st->toodeep++; continue; }
            int gone, sub = open_dir(dfd, e->d_name, &gone);
            if (sub < 0) { if (!gone) st->unreadable++; continue; }
            walk(sub, depth + 1, mname, mid, ino, st);
            close(sub);
            if (st->truncated) break;
        } else st->skipped++;
    }
    closedir(d);
}

int xq_sweep(int root, const char *machine_name, const char *machine_id, int ino, XqStats *st) {
    memset(st, 0, sizeof *st);
    struct stat s;
    if (root < 0 || fstat(root, &s) || !S_ISDIR(s.st_mode)) return -1;
    budget = XQ_ENTRIES;
    walk(root, 0, machine_name, machine_id, ino, st);
    st->watched = nwds;
    return 0;
}

int xq_failed(const XqStats *st) { return st->truncated || st->toodeep || st->unwatched || st->unreadable; }

/* ---- the child's loop ---- */
static volatile sig_atomic_t stop;
static void on_term(int sig) { (void)sig; stop = 1; }

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* a walk's limits reached: what's past them couldn't be quarantined, so the folder must go (lord-vm stops its virtiofsd
 * when this child ends) */
static int limits(const XqStats *st) {
    if (!xq_failed(st)) return 0;
    fprintf(stderr, "transfer: quarantine: %s: the folder is taken from the machine (fail closed)\n",
            st->truncated ? "more than 200,000 entries" : st->toodeep ? "folders deeper than 64 levels"
            : st->unreadable ? "a folder that can't be read" : "a folder that can't be watched (more than 4,096 folders, or inotify's limit)");
    return 1;
}

static int sweep_log(int root, const char *mname, const char *mid, int ino, XqStats *out) {
    XqStats st;
    if (xq_sweep(root, mname, mid, ino, &st)) { memset(out, 0, sizeof *out); out->truncated = 1; return -1; }
    if (st.changed || st.unmarked)
        fprintf(stderr, "transfer: quarantine: %d of %d files marked or made not executable%s\n", st.changed, st.files,
                st.unmarked ? " (some files couldn't be marked)" : "");
    *out = st;
    return 0;
}

/* one event, at once: a file made, written, changed or moved in is put in quarantine through its own folder; a folder
 * made or moved in is walked (and watched). → 1 when a limit was reached */
static int on_event(const struct inotify_event *ev, const char *mname, const char *mid, int ino) {
    int at;
    if (!ev->len || !wd_find(ev->wd, &at)) return 0;
    int dfd = W[at].fd, depth = W[at].depth;
    if (ev->mask & IN_ISDIR) {
        XqStats st;
        memset(&st, 0, sizeof st);
        if (ev->mask & IN_ATTRIB) {
            /* a folder made unreadable: u+rx back at once, then walked (what came in while it was shut wasn't reachable
             * from its events); one that can't be given it back fails closed */
            int p = openat(dfd, ev->name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
            int g = p >= 0 ? give_rx(p) : 0;
            if (p >= 0) close(p);
            if (g < 0) { st.unreadable = 1; return limits(&st); }
            /* walked whether or not it had to be given u+rx: a file made while it was shut and its mode put back
             * before its event was handled is reached this way at once */
            if (depth >= XQ_DEPTH) { st.toodeep = 1; return limits(&st); }
            int gone, sub = open_dir(dfd, ev->name, &gone);
            if (sub < 0) { if (!gone) st.unreadable = 1; return limits(&st); }
            budget = XQ_ENTRIES;
            walk(sub, depth + 1, mname, mid, ino, &st);
            close(sub);
            return limits(&st);
        }
        if (!(ev->mask & (IN_CREATE | IN_MOVED_TO))) return 0;
        if (depth >= XQ_DEPTH) { st.toodeep = 1; return limits(&st); }
        /* made or moved in (with what it holds, at whatever depth it lands: the walk sets each folder's depth again) */
        int gone, sub = open_dir(dfd, ev->name, &gone);
        if (sub < 0) { if (!gone) st.unreadable = 1; return limits(&st); }
        budget = XQ_ENTRIES;
        walk(sub, depth + 1, mname, mid, ino, &st);
        close(sub);
        return limits(&st);
    }
    if (ev->mask & (IN_CREATE | IN_CLOSE_WRITE | IN_ATTRIB | IN_MOVED_TO)) xq_mark_at(dfd, ev->name, mname, mid, NULL);
    return 0;
}

int xq_watch(int root, const char *machine_name, const char *machine_id) { return xq_watch_ready(root, machine_name, machine_id, -1); }

int xq_watch_ready(int root, const char *machine_name, const char *machine_id, int ready_fd) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term;                     /* no SA_RESTART: poll returns at once */
    sigaction(SIGTERM, &sa, NULL);
    /* one descriptor per watched folder, two per level of a walk, a few more: or not at all (fail closed) */
    struct rlimit rl;
    rlim_t need = (rlim_t)XQ_WATCHES + 2 * XQ_DEPTH + 64;
    if (getrlimit(RLIMIT_NOFILE, &rl) || (rl.rlim_cur < need && (rl.rlim_max < need || (rl.rlim_cur = need, setrlimit(RLIMIT_NOFILE, &rl))))) {
        fprintf(stderr, "transfer: quarantine: can't have %llu descriptors: the folder is taken from the machine (fail closed)\n", (unsigned long long)need);
        return XQ_FAIL;
    }
    int ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (ino < 0) { fprintf(stderr, "transfer: quarantine: no inotify (%s): the folder is taken from the machine (fail closed)\n", strerror(errno)); return XQ_FAIL; }
    XqStats st;
    sweep_log(root, machine_name, machine_id, ino, &st);
    if (limits(&st)) { close(ino); return XQ_FAIL; }
    /* the first walk is done and every folder is watched: lord-vm may start the folder's writable virtiofsd now */
    if (ready_fd >= 0) {
        char one = 1;
        while (write(ready_fd, &one, 1) < 0 && errno == EINTR) {}
        close(ready_fd);
    }
    long long first = 0, last = 0;
    int failed = 0;
    while (!stop && !failed) {
        int timeout = -1;
        long long t = now_ms();
        if (first) {
            long long due = last + XQ_SETTLE_MS < first + XQ_LATEST_MS ? last + XQ_SETTLE_MS : first + XQ_LATEST_MS;
            timeout = due > t ? (int)(due - t) : 0;
        }
        struct pollfd p = { ino, POLLIN, 0 };
        int r = poll(&p, 1, timeout);
        if (r < 0 && errno != EINTR) { failed = 1; break; }
        if (r > 0 && (p.revents & POLLIN)) {
            char buf[16384] __attribute__((aligned(__alignof__(struct inotify_event))));
            ssize_t n;
            int overflow = 0;
            while (!failed && (n = read(ino, buf, sizeof buf)) > 0) {
                for (char *q = buf; q < buf + n;) {
                    struct inotify_event *ev = (struct inotify_event *)q;
                    if (ev->mask & IN_Q_OVERFLOW) overflow = 1;
                    else if (ev->mask & IN_IGNORED) xq_forget(ev->wd);
                    else if (on_event(ev, machine_name, machine_id, ino)) failed = 1;
                    q += sizeof *ev + ev->len;
                }
            }
            if (overflow && !failed) {
                /* events were lost: everything is walked again now */
                sweep_log(root, machine_name, machine_id, ino, &st);
                failed = limits(&st);
            }
            t = now_ms();
            if (!first) first = t;
            last = t;
            continue;
        }
        t = now_ms();
        if (first && (t >= last + XQ_SETTLE_MS || t >= first + XQ_LATEST_MS)) {
            /* the safety net: the whole folder again, a moment after the changes */
            first = last = 0;
            sweep_log(root, machine_name, machine_id, ino, &st);
            failed = limits(&st);
        }
    }
    /* stopping: lord-vm stopped the folder's virtiofsd first (xq_stop), so this last walk sees everything the machine
     * wrote. Failing closed: lord-vm stops it when this child ends, then walks once more itself (xq_spawn final) */
    if (!failed) sweep_log(root, machine_name, machine_id, -1, &st);
    close(ino);
    return failed ? XQ_FAIL : 0;
}
