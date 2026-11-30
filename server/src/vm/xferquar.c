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

/* ---- the watches this process holds (inotify gives the same wd for the same folder again) ---- */
static int wds[XQ_WATCHES], nwds;

static int wd_find(int wd, int *at) {
    int lo = 0, hi = nwds;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (wds[mid] < wd) lo = mid + 1; else hi = mid;
    }
    *at = lo;
    return lo < nwds && wds[lo] == wd;
}
static void wd_keep(int wd) {
    int at;
    if (wd < 0 || wd_find(wd, &at) || nwds >= XQ_WATCHES) return;
    memmove(&wds[at + 1], &wds[at], (size_t)(nwds - at) * sizeof wds[0]);
    wds[at] = wd;
    nwds++;
}
void xq_forget(int wd) {
    int at;
    if (!wd_find(wd, &at)) return;
    memmove(&wds[at], &wds[at + 1], (size_t)(nwds - at - 1) * sizeof wds[0]);
    nwds--;
}

static void watch(int ino, int dfd, XqStats *st) {
    if (ino < 0) return;
    char self[40];
    snprintf(self, sizeof self, "/proc/self/fd/%d", dfd);
    int at;
    if (nwds >= XQ_WATCHES) {
        /* full: a folder already watched still answers with its wd, a new one isn't added */
        st->unwatched++;
        return;
    }
    int wd = inotify_add_watch(ino, self, XQ_MASK);
    if (wd < 0) { st->unwatched++; return; }
    if (!wd_find(wd, &at)) wd_keep(wd);
}

static int budget;

static void walk(int dfd, int depth, const char *mname, const char *mid, int ino, XqStats *st) {
    watch(ino, dfd, st);
    /* a description of its own (lord-vm's descriptor of the transfer folder is O_PATH, and a dup would share the offset) */
    int own = openat(dfd, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *d = own >= 0 ? fdopendir(own) : NULL;
    if (!d) { if (own >= 0) close(own); return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!name_ok(e->d_name)) continue;
        if (budget-- <= 0) { st->truncated = 1; break; }
        struct stat s;
        if (fstatat(dfd, e->d_name, &s, AT_SYMLINK_NOFOLLOW)) continue;
        if (S_ISREG(s.st_mode)) {
            st->files++;
            if (xq_mark_at(dfd, e->d_name, mname, mid, &st->unmarked) > 0) st->changed++;
        } else if (S_ISDIR(s.st_mode) && depth < XQ_DEPTH) {
            int sub = openat(dfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (sub < 0) { st->skipped++; continue; }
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

/* ---- the child's loop ---- */
static volatile sig_atomic_t stop;
static void on_term(int sig) { (void)sig; stop = 1; }

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* → how many folders were left unwatched, -1 when the folder can't be walked */
static int sweep_log(int root, const char *mname, const char *mid, int ino, int first) {
    XqStats st;
    if (xq_sweep(root, mname, mid, ino, &st)) return -1;
    if (st.changed || st.truncated || (first && (st.unmarked || st.unwatched)))
        fprintf(stderr, "transfer: quarantine: %d of %d files marked or made not executable%s%s%s\n", st.changed, st.files,
                st.unmarked ? " (this file system keeps no marks: only the exec bits)" : "",
                st.truncated ? " (stopped at the walk's limit)" : "", st.unwatched ? " (some folders aren't watched: walked again every 10 s)" : "");
    return st.unwatched;
}

int xq_watch(int root, const char *machine_name, const char *machine_id) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term;                     /* no SA_RESTART: poll returns at once */
    sigaction(SIGTERM, &sa, NULL);
    int ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    int unwatched_left = sweep_log(root, machine_name, machine_id, ino, 1) != 0 || ino < 0;
    long long first = 0, last = 0;
    while (!stop) {
        int timeout = -1;
        long long t = now_ms();
        if (first) {
            long long due = last + XQ_SETTLE_MS < first + XQ_LATEST_MS ? last + XQ_SETTLE_MS : first + XQ_LATEST_MS;
            timeout = due > t ? (int)(due - t) : 0;
        } else if (unwatched_left) timeout = XQ_RESCAN_MS;
        struct pollfd p = { ino, POLLIN, 0 };
        int r = poll(&p, ino >= 0 ? 1 : 0, timeout);
        if (r < 0 && errno != EINTR) break;
        if (r > 0 && (p.revents & POLLIN)) {
            char buf[16384] __attribute__((aligned(__alignof__(struct inotify_event))));
            ssize_t n;
            while ((n = read(ino, buf, sizeof buf)) > 0) {
                for (char *q = buf; q < buf + n;) {
                    struct inotify_event *ev = (struct inotify_event *)q;
                    if (ev->mask & IN_IGNORED) xq_forget(ev->wd);
                    q += sizeof *ev + ev->len;
                }
            }
            t = now_ms();
            if (!first) first = t;
            last = t;
            continue;
        }
        t = now_ms();
        if (first ? (t >= last + XQ_SETTLE_MS || t >= first + XQ_LATEST_MS) : (unwatched_left && r == 0)) {
            first = last = 0;
            unwatched_left = sweep_log(root, machine_name, machine_id, ino, 0) != 0 || ino < 0;
        }
    }
    /* stopping (the machine is off: virtiofsd is gone or going): one last walk for what came in at the very end */
    sweep_log(root, machine_name, machine_id, -1, 0);
    if (ino >= 0) close(ino);
    return ino < 0 ? -1 : 0;
}
