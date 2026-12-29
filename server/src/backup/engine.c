/* engine.c — the backup engine: hard-linked snapshots, retention and restore (see engine.h and
 * docs/SYSTEM.md, "Backups").
 *
 * Rules:
 *   - a symbolic link is never followed: the walk uses lstat and opens with O_NOFOLLOW; links are
 *     stored as links (their text is copied, not their target);
 *   - never crosses into another filesystem (a disk mounted inside the home folder);
 *   - fifos, sockets and devices are skipped;
 *   - a file is copied to "<name>.bkpart~" and renamed when done, so a final name is always a
 *     complete file (which is what makes resuming an interrupted run possible);
 *   - holes stay holes: only what a file really holds is read and written (sparse_copy). Such a file is on the disk
 *     (fsync) before it gets its final name: its size alone no longer says that it is complete;
 *   - an open safe is never copied, not even one opened while it is being copied (engine.h);
 *   - a job's marks (engine.h incl) only leave out: the walk is the same one from the top, and their paths are never opened by
 *     themselves;
 *   - deletion only happens inside the machine folder and with validated names;
 *   - an outside source (engine.h BkSrc) is read from the descriptor that was checked, in its own file system, by this same walk. Nothing that its listing
 *     says isn't there is believed before its disk is asked for after it;
 *   - virtual machines ("*.lordvm" folders, see engine.h): temporary files left out, a shared flock
 *     on the machine's lock while its folder is copied, and a running machine's disks carried over
 *     from the previous snapshot instead of copied half-written. */
#include "engine.h"
#include "../share/shserved.h"
#include "../errcode.h"
#include "../fsops.h"
#include "../sec/json.h"
#include "crypt.h"
#include "store.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <limits.h>
#include <linux/fs.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "bkgate.h"

#define CHUNK (1u << 20)                /* how much of a file between one question whether to stop and the next */
#define MAX_DEPTH 128
#define BIG (1 << 20)                   /* from here on: worth sharing blocks with the previous copy, and worth an fsync on restore */
#define DELTA 4096                      /* what is compared and written then: the block of the file systems that share */
#ifndef USE_EVERY_MS
#define USE_EVERY_MS 1000u              /* how often a file being copied is asked for again: is it an open safe now? */
#endif

/* The folder walks below recurse once per level, up to MAX_DEPTH. Their path buffers live on the heap, one block per
 * level, never in the frame: with PATH_MAX arrays on the stack a level took about 21 KB, and a home 22 levels deep
 * overflowed the worker thread's 512 KB stack, which ended the whole session without a word (0.8.9.6.3). */
#define LEVEL_BUF(name, n) char *name = malloc((size_t)(n) * PATH_MAX)

__attribute__((format(printf, 3, 4)))
static int pathf(char *out, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(out, n, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= n) { if (n) out[0] = 0; return -1; }
    return 0;
}

static int under(const char *p, const char *root) {
    size_t n = strlen(root);
    return n > 0 && !strncmp(p, root, n) && (p[n] == 0 || p[n] == '/' || root[n - 1] == '/');
}

int bk_dest_in_source(const char *dest_real, const char *home_real) {
    if (!dest_real || !home_real || !home_real[0] || !under(dest_real, home_real)) return 0;
    struct stat d, h;
    if (stat(dest_real, &d) || stat(home_real, &h)) return 1;
    return d.st_dev == h.st_dev;
}

int bk_dest_shared(const char *dest_real) {
    char p[PATH_MAX];
    return snprintf(p, sizeof p, "%s/" BK_DIRNAME, dest_real) >= (int)sizeof p || sh_tree_served(p, 1);
}

/* ---- our own folders on a destination ---- */

#define FD_PATH "/proc/self/fd/"
int bk_open(const char *machine, int make, char at[BK_AT]) {
    char p[PATH_MAX];
    int fd = -1, e;
    at[0] = 0;
    if (!strncmp(machine, FD_PATH, sizeof FD_PATH - 1)) fd = fcntl(atoi(machine + sizeof FD_PATH - 1), F_DUPFD_CLOEXEC, 3);
    else {
        /* above LordOS-Backups (or above the folder, when it isn't in one) is the place the person chose */
        char *names[2] = { NULL, NULL };
        int n = 0;
        if (pathf(p, sizeof p, "%s", machine)) { errno = ENAMETOOLONG; return -1; }
        for (char *s; n < 2 && (s = strrchr(p, '/')) && s != p; n++) {
            if (n && strcmp(s + 1, BK_DIRNAME)) break;
            *s = 0;
            names[n] = s + 1;
        }
        fd = n ? open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
        while (fd >= 0 && n--) {
            int d = openat(fd, names[n], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (d < 0 && errno == ENOENT && make && (!mkdirat(fd, names[n], 0700) || errno == EEXIST))
                d = openat(fd, names[n], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            e = errno;
            struct stat st;
            if (d < 0 && !fstatat(fd, names[n], &st, AT_SYMLINK_NOFOLLOW) && S_ISLNK(st.st_mode)) e = ELOOP;
            close(fd);
            fd = d;
            errno = e;
        }
    }
    if (fd >= 0) snprintf(at, BK_AT, FD_PATH "%d", fd);
    return fd;
}

int bk_lock(int fd) {
    int r;
    while ((r = flock(fd, LOCK_EX | LOCK_NB)) && errno == EINTR) {}
    return r && errno == EWOULDBLOCK ? -1 : 0;
}

/* a folder of a snapshot, or what is left of one: a link in its place is nobody's backup */
static int real_dir(const char *p) { struct stat st; return !lstat(p, &st) && S_ISDIR(st.st_mode); }

/* Deletes name of dfd and all below it, never through a link nor on another disk (dev), one entry at a time, asking at each whether to stop. A folder
 * stored without permission to write in it is given it. 0 gone (or it wasn't there), 1 stopped, -1 something of it stays */
static int rm_at(int dfd, const char *name, const dev_t *dev, int depth) {
    struct stat st;
    if (bk_stop()) return 1;
    if (fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlinkat(dfd, name, 0) && errno != ENOENT ? -1 : 0;
    if (depth >= MAX_DEPTH || (dev && st.st_dev != *dev)) return -1;
    if ((st.st_mode & 0700) != 0700) fchmodat(dfd, name, 0700, 0);
    int fd = openat(dfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), r = 0, some = 1;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return -1; }
    /* again while something goes: not every file system goes on well with a listing whose names are being deleted */
    for (int again = 0; some && !r && again < 64; again++) {
        some = 0;
        if (again) rewinddir(d);
        for (struct dirent *e; r != 1 && (e = readdir(d));) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            int q = rm_at(fd, e->d_name, &st.st_dev, depth + 1);
            if (q < 0 && errno == ECANCELED) { closedir(d); errno = ECANCELED; return -1; }        /* nothing there is ours to delete any more */
            if (q) r = q; else some = 1;
        }
    }
    closedir(d);
    if (r) return r;
    return unlinkat(dfd, name, AT_REMOVEDIR) && errno != ENOENT ? -1 : 0;
}
static int rm_tree(const char *p) { return rm_at(AT_FDCWD, p, NULL, 0); }

/* ---- snapshot names ---- */

int bk_id_valid(const char *id) {
    static const char pat[] = "dddd-dd-dd-dddddd";
    if (strlen(id) != sizeof pat - 1) return 0;
    for (size_t i = 0; pat[i]; i++) {
        if (pat[i] == 'd' ? (id[i] < '0' || id[i] > '9') : id[i] != pat[i]) return 0;
    }
    /* a day and a time that there are, in any time zone. Nothing of ours has another name: a folder 9999-12-31-235959 isn't a backup,
     * and it would be the newest one for ever */
    struct tm tm = { 0 }, was;
    if (sscanf(id, "%4d-%2d-%2d-%2d%2d%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6 || tm.tm_year < 1970 || tm.tm_year > 3000) return 0;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    was = tm;
    return timegm(&tm) >= 0 && tm.tm_mon == was.tm_mon && tm.tm_mday == was.tm_mday && tm.tm_hour == was.tm_hour && tm.tm_min == was.tm_min && tm.tm_sec == was.tm_sec;
}

time_t bk_id_time(const char *id) {
    if (!bk_id_valid(id)) return -1;
    struct tm tm = { 0 };
    if (sscanf(id, "%4d-%2d-%2d-%2d%2d%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6) return -1;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

void bk_id_make(time_t t, char out[BK_ID_LEN]) {
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(out, BK_ID_LEN, "%04u-%02u-%02u-%02u%02u%02u", (unsigned)(tm.tm_year + 1900) % 10000u, (unsigned)(tm.tm_mon + 1) % 100u,
             (unsigned)tm.tm_mday % 100u, (unsigned)tm.tm_hour % 100u, (unsigned)tm.tm_min % 100u, (unsigned)tm.tm_sec % 100u);
}

/* The name of a backup made right after that one, however far off a wrong clock put it. -1: there is none.
 * (More than one second only when the clock goes back an hour: those names were already) */
int bk_id_after(const char *last, char out[BK_ID_LEN]) {
    time_t t = bk_id_time(last);
    for (int i = 0; i < 4 * 3600; i++) {
        bk_id_make(++t, out);
        if (strcmp(out, last) > 0) return bk_id_valid(out) ? 0 : -1;
    }
    return -1;
}
/* the backups of a list that others can come after: one without a next name isn't the newest, nor is it deleted */
static int with_next(char (*ids)[BK_ID_LEN], int n) {
    char next[BK_ID_LEN];
    for (int all = n; n > 0 && (bk_id_after(ids[n - 1], next) || (n < all && !strcmp(next, ids[n]))); n--) {}
    return n;
}

static int cmp_id(const void *a, const void *b) { return strcmp(a, b); }

int bk_list(const char *machine, char (*ids)[BK_ID_LEN], int max) {
    char at[BK_AT];
    int fd = bk_open(machine, 0, at);
    DIR *d = fd >= 0 ? opendir(at) : NULL;
    if (!d) { if (fd >= 0) close(fd); return 0; }
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (!bk_id_valid(e->d_name)) continue;
        char p[PATH_MAX];
        struct stat st;
        if (pathf(p, sizeof p, "%s/%s", at, e->d_name) || lstat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        memcpy(ids[n++], e->d_name, BK_ID_LEN);
    }
    closedir(d);
    close(fd);
    qsort(ids, (size_t)n, BK_ID_LEN, cmp_id);
    return n;
}

int bk_rel_valid(const char *rel) {
    size_t n = strlen(rel);
    if (n >= PATH_MAX / 2 || rel[0] == '/') return 0;
    if (!n) return 1;
    if (rel[n - 1] == '/') return 0;
    const char *s = rel;
    while (*s) {
        const char *e = strchr(s, '/');
        size_t k = e ? (size_t)(e - s) : strlen(s);
        if (!k || (k == 1 && s[0] == '.') || (k == 2 && s[0] == '.' && s[1] == '.')) return 0;
        for (size_t i = 0; i < k; i++) if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f) return 0;
        s += k;
        if (*s == '/') s++;
    }
    return 1;
}

/* ---- retention ---- */

static long floordiv(long a, long b) { long q = a / b; return (a % b && (a < 0) != (b < 0)) ? q - 1 : q; }

void bk_retention(const time_t *t, int n, time_t now, long tz_off, int *keep) {
    for (int i = 0; i < n; i++) keep[i] = 0;
    if (n <= 0) return;
    keep[n - 1] = 1;
    long lastday = LONG_MIN, lastweek = LONG_MIN;
    for (int i = n - 1; i >= 0; i--) {
        long age = (long)(now - t[i]);
        if (age < 86400) { keep[i] = 1; continue; }
        long lt = (long)t[i] + tz_off;
        if (age < 30L * 86400) {
            long day = floordiv(lt, 86400);
            if (day != lastday) { keep[i] = 1; lastday = day; }
        } else {
            long week = floordiv(lt - 4L * 86400, 7L * 86400);      /* weeks start on Monday (1970-01-05) */
            if (week != lastweek) { keep[i] = 1; lastweek = week; }
        }
    }
}

static uint64_t free_bytes(const char *p) {
    struct statvfs v;
    if (statvfs(p, &v)) return UINT64_MAX;
    return (uint64_t)v.f_bavail * v.f_frsize;
}

int bk_delete(const char *machine, const char *id) {
    if (!bk_id_valid(id)) return -1;
    char p[PATH_MAX], at[BK_AT];
    int fd = bk_open(machine, 0, at), r = -1;
    if (fd < 0) return -1;
    /* first out of the list (rename is atomic), then deleted at leisure */
    char gone[PATH_MAX];
    if (!pathf(p, sizeof p, "%s/%s", at, id) && !pathf(gone, sizeof gone, "%s/.deleting-%s", at, id) && !rename(p, gone)) r = rm_tree(gone) < 0 ? -1 : 0;     /* stopped: it is in no list, and the rest goes with the next ones */
    close(fd);
    return r;
}

/* on the heap: several runs go at once, each with its own (docs/BACKUP-JOBS.md 16.5) */
typedef struct { char ids[BK_MAX_SNAPS][BK_ID_LEN]; time_t t[BK_MAX_SNAPS]; int keep[BK_MAX_SNAPS]; } Prune;
static int prune(const char *machine, time_t now, uint64_t need, const char *const *stay, int nstay, const char *id, Prune *v);
int bk_prune(const char *machine, time_t now, uint64_t need) { return bk_thin(machine, now, need, NULL, 0, NULL); }
int bk_thin(const char *machine, time_t now, uint64_t need, const char *const *stay, int nstay, const char *id) {
    char at[BK_AT];
    int fd = bk_open(machine, 0, at);
    Prune *v = fd >= 0 ? malloc(sizeof *v) : NULL;
    int gone = v ? prune(at, now, need, stay, nstay, id, v) : 0;             /* without memory nothing is deleted */
    free(v);
    if (fd >= 0) close(fd);
    return gone;
}
static int kind_in(const char *machine, const char *id, const char *rel);
static int prune(const char *machine, time_t now, uint64_t need, const char *const *stay, int nstay, const char *id, Prune *v) {
    char (*ids)[BK_ID_LEN] = v->ids;
    time_t *t = v->t;
    int *keep = v->keep;
    int n = with_next(ids, bk_list(machine, ids, BK_MAX_SNAPS)), gone = 0;
    for (int i = 0; i < n; i++) t[i] = bk_id_time(ids[i]);
    struct tm tm;
    localtime_r(&now, &tm);
    bk_retention(t, n, now, tm.tm_gmtoff, keep);
    for (int i = 0; id && i < n; i++) if (!strcmp(ids[i], id)) keep[i] = 2;
    for (int k = 0; k < nstay; k++)
        for (int i = n - 1; i >= 0; i--) if (kind_in(machine, ids[i], stay[k]) == 1) { keep[i] = 2; break; }
    for (int i = 0; i < n; i++) if (!keep[i] && !bk_stop() && !bk_delete(machine, ids[i])) { gone++; ids[i][0] = 0; }
    /* leftovers of interrupted deletions */
    DIR *d = opendir(machine);
    struct dirent *e;
    while (d && !bk_stop() && (e = readdir(d))) {
        if (strncmp(e->d_name, ".deleting-", 10)) continue;
        char p[PATH_MAX];
        if (!pathf(p, sizeof p, "%s/%s", machine, e->d_name)) rm_tree(p);
    }
    if (d) closedir(d);
    /* short on space: the oldest go, never the newest */
    if (need) {
        int left = 0;
        for (int i = 0; i < n; i++) if (ids[i][0]) left++;
        for (int i = 0; i < n && left > 1 && free_bytes(machine) < need && !bk_stop(); i++) {
            if (!ids[i][0] || i == n - 1 || keep[i] == 2) continue;
            if (!bk_delete(machine, ids[i])) { gone++; left--; ids[i][0] = 0; }
        }
    }
    return gone;
}

/* ---- snapshot ---- */

/* One of BkRun incl. The walk tells which are there: a mark's path is never opened by itself */
enum { MARK_NO, MARK_COUNTED, MARK_OUT, MARK_HERE, MARK_KEPT };     /* not met; met by the count; left out by another rule; met by this pass; of a place that isn't read */
typedef struct { const char *rel; int state; } Mark;
typedef struct { dev_t dev; ino_t ino; } Skip;

typedef struct {
    BkRun *r;
    int mfd;
    char at[BK_AT];                             /* the machine folder (bk_open) */
    char src[PATH_MAX], dst[PATH_MAX];          /* roots */
    char link1[PATH_MAX], link2[PATH_MAX];      /* what an interrupted run had copied (dst itself, or ""), the previous snapshot */
    int resumed, made;                          /* the folder being written is an interrupted run's: what is there may be old. made: the entry left something there */
    dev_t home_dev;
    Skip *skip;                                 /* folders never entered: skip_real and skips */
    int nskip;
    Mark *marks;                                /* incl, sorted, each once; NULL: everything */
    int nmarks;
    int in;                                     /* what is being walked is a mark, or under one. Always without marks */
    int counting, stop, fatal;
    struct {                                    /* the machine folder being walked, if any */
        int on, busy, lockfd;                   /* lockfd: our shared flock on its lock, or -1 */
        int loose;                              /* of a place, which is only read: it had no lock, and none was made. Nothing keeps it from being started */
        size_t len;                             /* strlen(rel) */
        char rel[PATH_MAX];
    } vm;
    char *started[BK_VM_NAMES];                 /* the loose ones that were started while they were copied: this pass is over, and the next one finds their lock */
    int nstarted, redo;
    struct {                                    /* the file being copied */
        int on, busy;                           /* busy: it is an open safe now */
        dev_t dev;
        ino_t ino;
        uint64_t asked;                         /* ms */
    } cur;
    char (*ids)[BK_ID_LEN];                     /* the snapshots there were, oldest first */
    int nids;
    BkStore *bs;                                /* a backup of the new kind (store.h): what is met goes there, not to dst */
    /* the outside sources (r->srcs) */
    const BkSrc *pl;                            /* the one being walked, NULL: the home; its number in srcs, where it is read, and how much of rel is its name in the backup */
    int pi;
    char root[40];
    size_t cut;
    int lost;                                   /* its disk went away: this pass is over, and another one begins without it */
    dev_t home;                                 /* home_dev, while a place's is there */
    int took;                                   /* the place's top went in */
    int whole;                                  /* vm_carry: all there is, and not only a machine's disks. 2: and only by links */
    int nolinks;                                /* (2) this disk has none */
    int looked;                                 /* places_last was asked */
    time_t now;
    uint64_t tot_files, tot_bytes;              /* what the count said, without the places lost since then */
    uint64_t carried;                           /* what the last keeping of a last copy put in, folders too */
    int order[BK_PLACES];                       /* as the walk meets them: 1, 10, 2 */
    struct {
        char rel[32];
        int in, keep;                           /* this destination takes it; it isn't read */
        char was[BK_ID_LEN];                    /* places_last: the newest snapshot that has it */
        int had, some, how;                     /* there is one, and there is something in it; what the place is now if it isn't read */
        time_t when;                            /* and since when */
        uint64_t files, bytes;                  /* what the count said of it */
    } place[BK_PLACES];
    const char **keepv, **rels;                 /* r->keep and the places'; r->incl and the places' */
    int nrels;
} Walk;

static int excluded(const Walk *w, const char *rel) {
    for (int i = 0; i < w->r->nexcl; i++) if (under(rel, w->r->excl[i])) return 1;
    return 0;
}

/* The first mark that is rel (end 0) or that is somewhere under it (end '/'), or -1. The marks are sorted, so those under one
 * folder are together: they all begin with "rel/" */
static int mark_find(const Walk *w, const char *rel, char end) {
    size_t k = strlen(rel);
    if (!k && end) return w->nmarks > 0 ? 0 : -1;           /* the top: all of them */
    int lo = 0, hi = w->nmarks, c;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        const char *m = w->marks[mid].rel;
        if (!(c = strncmp(m, rel, k))) c = (unsigned char)m[k] - (unsigned char)end;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return lo < w->nmarks && !strncmp(w->marks[lo].rel, rel, k) && w->marks[lo].rel[k] == end ? lo : -1;
}
/* Does rel go into the copy? 0 no; 1 only as a folder that leads to a mark; 2 yes, it is one or is under one */
static int mark_way(const Walk *w, const char *rel) {
    return w->in || mark_find(w, rel, 0) >= 0 ? 2 : mark_find(w, rel, '/') >= 0;
}
/* The walk is at rel, and it is there */
static void mark_here(Walk *w, const char *rel) {
    int i = mark_find(w, rel, 0);
    if (i >= 0) w->marks[i].state = MARK_HERE;
}
/* What is under rel, and rel itself (self), isn't met because of another rule (an exclusion, a machine's temporary file…). Not
 * the same as not being there: it isn't told as missing. from: only the marks in that state (-1: any) */
static void mark_all(Walk *w, const char *rel, int self, int from, int to) {
    size_t k = strlen(rel);
    int i = self ? mark_find(w, rel, 0) : -1;
    if (i >= 0 && (from < 0 || w->marks[i].state == from)) w->marks[i].state = to;
    for (i = mark_find(w, rel, '/'); i >= 0 && i < w->nmarks && (!k || (!strncmp(w->marks[i].rel, rel, k) && w->marks[i].rel[k] == '/')); i++)
        if (from < 0 || w->marks[i].state == from) w->marks[i].state = to;
}

/* a: the original; b: the one in the snapshot (encrypted: its size is the encrypted size of a) */
static int same_file(const struct stat *a, const struct stat *b, const uint8_t *key) {
    uint64_t want = key ? bkc_enc_size((uint64_t)a->st_size) : (uint64_t)a->st_size;
    return S_ISREG(b->st_mode) && (uint64_t)b->st_size == want && a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
           (a->st_mtim.tv_nsec == b->st_mtim.tv_nsec || b->st_mtim.tv_nsec == 0) &&
           (a->st_mode & 07777) == (b->st_mode & 07777);
}

static int cancelled(volatile int *c) { return c && __atomic_load_n(c, __ATOMIC_RELAXED); }        /* another thread says it */
static int check(Walk *w) {
    if (w->stop) return 1;
    if ((cancelled(w->r->cancel)) || (w->r->checkpoint && w->r->checkpoint(w->r)) || bk_shut("check")) w->stop = 1;
    return w->stop;
}

/* nothing else is done in this pass */
static int over(Walk *w) { return check(w) || w->fatal || w->lost || w->redo; }
/* where rel is read */
static int src_path(const Walk *w, const char *rel, char *out) {
    if (!w->pl) return pathf(out, PATH_MAX, "%s%s%s", w->src, rel[0] ? "/" : "", rel);
    if (w->pl->file) return pathf(out, PATH_MAX, "%s", w->root);            /* the file that was checked, and not whatever has its name now */
    return pathf(out, PATH_MAX, "%s/%s", w->root, strlen(rel) > w->cut ? rel + w->cut : ".");
}
static int src_nofollow(const Walk *w) { return w->pl && w->pl->file ? 0 : O_NOFOLLOW; }
/* Is the place being walked still there? Its disk may have been pulled out, and then its folders say that they are empty, or give errors. Asked after
 * reading and before believing it */
static int still_there(Walk *w) {
    struct stat st;
    if (!w->pl) return 1;
    if (!w->lost && (fstat(w->pl->fd, &st) || st.st_dev != w->pl->dev || (w->r->src_there && !w->r->src_there(w->r, w->pi)))) w->lost = 1;
    return !w->lost;
}

/* What thinning in the middle of a run may not take: r->keep, and the last backup that has each place, for that one may be all there is of it. */
static int keeps(Walk *w) {
    int n = 0;
    for (; n < w->r->nkeep && w->r->keep; n++) w->keepv[n] = w->r->keep[n];
    for (int i = 0; i < w->r->nsrcs; i++) {
        if (!w->place[i].in) continue;
        /* (a store deletes nothing when it doesn't know which one has it: only asked for one that it has, or that an index that was lost knew of) */
        if (w->r->sealed && !(w->place[i].keep && w->place[i].how == BKS_LEFT) && bst_last_as(w->r->sealed, w->place[i].rel) != 1) continue;
        w->keepv[n++] = w->place[i].rel;
    }
    return n;
}
static int walk_stop(void *w) { return check(w); }
static int phase(Walk *w, int p) { w->r->phase = p; return check(w); }       /* told at once */
/* old backups go, to make room: how many */
static int room_made(Walk *w, uint64_t need) {
    int was = w->r->phase;
    phase(w, BKP_CLEAN);
    int n = bk_thin(w->at, time(NULL), need, w->keepv, keeps(w), w->r->keep_id);
    phase(w, was);
    return w->stop ? 0 : n;
}

/* Hard-links dst to base/rel if it is the same file. 1: linked. */
__attribute__((noinline)) static int try_link(const char *base, const char *rel, const struct stat *st, const char *dst, const BkRun *r) {
    if (!base[0]) return 0;
    char p[PATH_MAX];
    struct stat o;
    if (pathf(p, sizeof p, "%s/%s", base, rel) || lstat(p, &o) || !same_file(st, &o, r->key) || (r->key && r->wrong && r->wrong(o.st_dev, o.st_ino))) return 0;
    if (link(p, dst) == 0) return 1;
    if (errno == EEXIST) { unlink(dst); return link(p, dst) == 0; }
    return 0;                           /* EMLINK, EPERM (FAT/exFAT): copy instead */
}

static uint64_t mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }

/* Is the file being copied an open safe? Asked by its device and inode, never by a path. now = 0: at most once a second */
static int cur_busy(Walk *w, int now) {
    if (!w->cur.on || w->cur.busy || !w->r->in_use) return w->cur.busy;
    uint64_t t = mono_ms();
    if (!now && w->cur.asked + USE_EVERY_MS > t) return 0;
    w->cur.asked = t;
    return w->cur.busy = w->r->in_use(w->r, w->cur.dev, w->cur.ino) != 0;
}

/* all: how far it got, holes included; data: what was written. != 0 stops */
typedef int (*Tick)(void *ud, uint64_t all, uint64_t data);

static int walk_tick(void *ud, uint64_t all, uint64_t data) {
    Walk *w = ud;
    w->r->bytes += all;
    w->r->copied_bytes += data;
    return check(w) || cur_busy(w, 0);
}
static int enc_tick(void *ud, size_t n) { return walk_tick(ud, n, n); }

static int no_room(int e) { return e == ENOSPC || e == EDQUOT; }

static int pwrite_all(int fd, const char *b, size_t n, off_t at) {
    while (n) {
        ssize_t k = pwrite(fd, b, n, at);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return k < 0 && no_room(errno) ? -2 : -1;
        b += k; at += k; n -= (size_t)k;
    }
    return 0;
}

/* From at (< end): is it data or a hole there, and up to where? A file system that can't say: all data */
static int next_part(int fd, off_t at, off_t end, off_t *to) {
    off_t d = lseek(fd, at, SEEK_DATA);
    if (d < 0 && errno == ENXIO) { *to = end; return 0; }           /* nothing but a hole is left */
    if (d > at) { *to = d < end ? d : end; return 0; }
    off_t h = d < 0 ? end : lseek(fd, at, SEEK_HOLE);
    *to = h > at && h < end ? h : end;
    return 1;
}

/* in into out, an empty file: the same bytes, and the same holes. *holes: it has some, and then its size was set, not
 * reached by writing. -1 file error, -2 out of space, 1 stopped, 0 ok */
static int sparse_copy(int in, int out, Tick tick, void *ud, int *holes) {
    struct stat st;
    *holes = 0;
    if (fstat(in, &st)) return -1;
    off_t at = 0, end = st.st_size, to;
    char *buf = NULL;
    int use_cfr = 1, r = 0;
    while (at < end && !r) {
        if (!next_part(in, at, end, &to)) {
            *holes = 1;
            r = tick(ud, (uint64_t)(to - at), 0) ? 1 : 0;
            at = to;
            continue;
        }
        while (at < to && !r) {
            ssize_t k;
            size_t want = to - at < (off_t)CHUNK ? (size_t)(to - at) : CHUNK;
            if (use_cfr) {
                off_t i = at, o = at;
                k = copy_file_range(in, &i, out, &o, want, 0);
                if (k < 0 && (errno == EXDEV || errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP || errno == EBADF)) { use_cfr = 0; continue; }
                if (k < 0 && errno != EINTR) { r = no_room(errno) ? -2 : -1; break; }
            } else {
                if (!buf && !(buf = malloc(BIG))) { r = -1; break; }
                k = pread(in, buf, want < BIG ? want : BIG, at);
                if (k < 0 && errno != EINTR) { r = -1; break; }
                if (k > 0 && (r = pwrite_all(out, buf, (size_t)k, at))) break;
            }
            if (k < 0) continue;
            if (k == 0) { end = to = at; break; }                   /* it was cut short meanwhile */
            at += k;
            r = tick(ud, (uint64_t)k, (uint64_t)k) ? 1 : 0;
        }
    }
    free(buf);
    if (!r && *holes && ftruncate(out, end)) r = no_room(errno) ? -2 : -1;
    return r;
}

/* On a file system that shares blocks between files (Btrfs, XFS): out starts as the previous copy, taking no space, and
 * only the blocks that differ are written. What is stored is a file like any other. 2: not here, out is empty; else as
 * sparse_copy. Every block is compared, so a previous copy that went bad is put right */
static int share_copy(int in, int prev, int out, Tick tick, void *ud) {
    struct stat st;
    if (fstat(in, &st) || bk_clone(out, prev)) return 2;
    char *a = malloc(2 * BIG), *b = a ? a + BIG : NULL;
    off_t at = 0, end = st.st_size, to;
    int r = !a ? -1 : ftruncate(out, end) ? (no_room(errno) ? -2 : -1) : 0;
    while (at < end && !r) {
        if (!next_part(in, at, end, &to)) {
            if (fallocate(out, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, at, to - at)) { r = no_room(errno) ? -2 : errno == EOPNOTSUPP ? 2 : -1; break; }
            r = tick(ud, (uint64_t)(to - at), 0) ? 1 : 0;
            at = to;
            continue;
        }
        size_t n = 0, m = 0, want = to - at < BIG ? (size_t)(to - at) : BIG, wrote = 0;
        while (n < want) {
            ssize_t k = pread(in, a + n, want - n, at + (off_t)n);
            if (k < 0 && errno == EINTR) continue;
            if (k < 0) r = -1;
            if (k <= 0) break;
            n += (size_t)k;
        }
        if (r) break;
        if (!n) { if (ftruncate(out, at)) r = -1; break; }          /* it was cut short meanwhile */
        while (m < n) {                                             /* what can't be read of the previous copy differs */
            ssize_t k = pread(prev, b + m, n - m, at + (off_t)m);
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) break;
            m += (size_t)k;
        }
        for (size_t o = 0; o < n && !r;) {
            size_t e = o;
            while (e < n && (e + DELTA > m || memcmp(a + e, b + e, n - e < DELTA ? n - e : DELTA))) e += DELTA;
            if (e > n) e = n;
            if (e > o) { r = pwrite_all(out, a + o, e - o, at + (off_t)o); wrote += e - o; }
            o = e + DELTA;
        }
        at += (off_t)n;
        if (!r) r = tick(ud, n, wrote) ? 1 : 0;
    }
    free(a);
    if (r == 2 && ftruncate(out, 0)) r = -1;
    return r;
}

/* The folder rel of a snapshot ("" its top), opened one folder at a time without following links. -1: none */
static int snap_dir(const char *base, const char *rel) {
    int fd = base[0] ? open(base, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    char tmp[PATH_MAX], *save = NULL;
    snprintf(tmp, sizeof tmp, "%s", rel);
    for (char *tok = strtok_r(tmp, "/", &save); tok && fd >= 0; tok = strtok_r(NULL, "/", &save)) {
        int nfd = openat(fd, tok, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(fd);
        fd = nfd;
    }
    return fd;
}
/* The folder that holds rel in a snapshot, and rel's name in it */
static int snap_parent(const char *base, const char *rel, const char **name) {
    char dir[PATH_MAX];
    const char *slash = strrchr(rel, '/');
    *name = slash ? slash + 1 : rel;
    if (pathf(dir, sizeof dir, "%.*s", (int)(slash ? slash - rel : 0), rel)) return -1;
    return snap_dir(base, dir);
}
/* What rel is in that backup: 1 a folder or a file, 2 a link, 0 it isn't there */
static int kind_in(const char *machine, const char *id, const char *rel) {
    char base[PATH_MAX];
    const char *name;
    struct stat st;
    if (pathf(base, sizeof base, "%s/%s", machine, id)) return 0;
    if (!rel[0]) return real_dir(base);
    int d = snap_parent(base, rel, &name), r = d < 0 || fstatat(d, name, &st, AT_SYMLINK_NOFOLLOW) ? 0 : S_ISLNK(st.st_mode) ? 2 : 1;
    if (d >= 0) close(d);
    return r;
}
int bk_last_as(const char *machine, const char *rel) {
    char at[BK_AT], (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    int fd = ids ? bk_open(machine, 0, at) : -1, r = 0;
    for (int i = fd >= 0 ? bk_list(at, ids, BK_MAX_SNAPS) : 0; i-- > 0 && !r;) r = kind_in(at, ids[i], rel);
    if (fd >= 0) close(fd);
    free(ids);
    return r;
}
int bk_drop_partial(const char *machine) {
    char at[BK_AT], p[PATH_MAX];
    int fd = bk_open(machine, 0, at), r = 0;
    DIR *d = fd >= 0 ? opendir(at) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) {
        if (strncmp(e->d_name, ".inprogress-", 12) && strncmp(e->d_name, ".resume-", 8) && strncmp(e->d_name, ".deleting-", 10)) continue;
        if (pathf(p, sizeof p, "%s/%s", at, e->d_name) || rm_tree(p)) r = -1;
    }
    if (d) closedir(d); else r = -1;
    if (fd >= 0) close(fd);
    return r;
}
/* The last copy of rel: what an interrupted run had copied, else the previous snapshot's. An open fd, or -1 */
static int prev_file(const Walk *w, const char *rel) {
    const char *bases[2] = { w->link1, w->link2 }, *name;
    for (int i = 0; i < 2; i++) {
        int d = snap_parent(bases[i], rel, &name), fd = d < 0 ? -1 : openat(d, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
        struct stat st;
        if (d >= 0) close(d);
        if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode)) return fd;
        if (fd >= 0) close(fd);
    }
    return -1;
}

static int is_luks(int fd) {
    char m[6];
    return pread(fd, m, sizeof m, 0) == (ssize_t)sizeof m && !memcmp(m, "LUKS\xba\xbe", sizeof m);
}

/* -1 file error, -2 out of space (fatal), 1 interrupted, R_BUSY an open safe: not copied, 0 ok */
#define R_BUSY 3
static int copy_file_at(Walk *w, const char *rel, const char *src, const char *dst);
static int copy_file(Walk *w, const char *rel, const char *src, const char *dst) {
    w->cur.on = w->cur.busy = 0;
    int r = copy_file_at(w, rel, src, dst);
    w->cur.on = w->cur.busy = 0;            /* what comes next, its last copy too, isn't that file */
    return r;
}
static int copy_file_at(Walk *w, const char *rel, const char *src, const char *dst) {
    char tmp[PATH_MAX];
    if (pathf(tmp, sizeof tmp, "%s.bkpart~", dst)) return -1;
    uint64_t before = w->r->bytes;
    if (w->resumed) unlink(tmp);            /* whatever has that name there is never written over: it may be a link to a file of another backup */
    for (int attempt = 0; attempt < 3; attempt++) {
        int in = open(src, O_RDONLY | src_nofollow(w) | O_NOCTTY | O_CLOEXEC);
        if (in < 0) return -1;
        struct stat a;
        if (fstat(in, &a) || !S_ISREG(a.st_mode)) { close(in); return -1; }
        w->cur.on = a.st_size >= BK_SAFE_MIN;
        w->cur.dev = a.st_dev;
        w->cur.ino = a.st_ino;
        if (cur_busy(w, 1)) { close(in); return R_BUSY; }
        int out = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (out < 0) { int e = errno; close(in); return no_room(e) ? -2 : -1; }
        posix_fadvise(in, 0, 0, POSIX_FADV_SEQUENTIAL);
        int r = 2, set = 0, prev = -1;
        struct stat o;
        if (w->r->key) r = bkc_encrypt_fd(in, out, w->r->key, enc_tick, w);
        else {
            /* (between two files of the same file system, copy_file_range shares what can be shared) */
            if (a.st_size >= BIG && !fstat(out, &o) && o.st_dev != a.st_dev && (prev = prev_file(w, rel)) >= 0) {
                r = share_copy(in, prev, out, walk_tick, w);
                set = r != 2;
                posix_fadvise(prev, 0, 0, POSIX_FADV_DONTNEED);
                close(prev);
            }
            if (r == 2) { w->r->bytes = before; r = sparse_copy(in, out, walk_tick, w, &set); }
        }
        struct stat b;
        int changed = !fstat(in, &b) && (b.st_size != a.st_size || b.st_mtim.tv_sec != a.st_mtim.tv_sec || b.st_mtim.tv_nsec != a.st_mtim.tv_nsec);
        if (cur_busy(w, 1)) r = R_BUSY;                             /* opened while it was copied */
        else if (!r && changed && attempt == 2 && is_luks(in)) r = R_BUSY;    /* opened and closed, or its ways changed, three times over */
        /* do not pollute the desktop's page cache with the copy */
        posix_fadvise(in, 0, 0, POSIX_FADV_DONTNEED);
        if (r == 0) {
            fchmod(out, a.st_mode & 07777);
            struct timespec ts[2] = { a.st_atim, a.st_mtim };
            futimens(out, ts);
            /* no fsync per file (too slow with many small files): syncfs at the end, before the
             * snapshot is renamed. But a file whose size was set has it before its data: after a power
             * cut a resumed run would take it for a complete one */
            if (set && (!changed || attempt == 2) && fsync(out)) r = no_room(errno) ? -2 : -1;
            posix_fadvise(out, 0, 0, POSIX_FADV_DONTNEED);
        }
        close(in);
        if (close(out) && r == 0) r = -1;
        if (r != 0) { unlink(tmp); if (r == R_BUSY) w->r->bytes = before; return r; }
        if (changed && attempt < 2) { w->r->bytes = before; continue; }   /* changed while being copied */
        if (rename(tmp, dst)) { unlink(tmp); return -1; }
        return 0;
    }
    return -1;
}

/* ---- virtual machines ("*.lordvm", docs/VIRTUALIZATION.md 3.5 and 6.14) ---- */

static int ends_with(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a > b && !strcmp(s + a - b, suf);
}

/* A machine's name for the status: valid UTF-8 (anything else becomes '?'), no control or bidi
 * control characters, at most n - 1 bytes cut on a character boundary. */
static void vm_clean_name(const char *in, char *out, size_t n) {
    size_t o = 0;
    const unsigned char *s = (const unsigned char *)in;
    while (*s && o + 1 < n) {
        unsigned c = *s, len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
        unsigned cp = len == 1 ? c : len == 2 ? c & 0x1f : len == 3 ? c & 0x0f : c & 0x07;
        for (unsigned i = 1; i < len; i++) {
            if ((s[i] & 0xc0) != 0x80) { len = 0; break; }
            cp = cp << 6 | (s[i] & 0x3fu);
        }
        if (len && ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10ffff)) ||
                    (cp >= 0xd800 && cp <= 0xdfff))) len = 0;
        if (!len) { out[o++] = '?'; s++; continue; }
        int drop = cp < 0x20 || (cp >= 0x7f && cp < 0xa0) || (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) ||
                   cp == 0x200e || cp == 0x200f || cp == 0x2028 || cp == 0x2029;
        if (!drop) {
            if (o + len >= n) break;
            memcpy(out + o, s, len);
            o += len;
        }
        s += len;
    }
    out[o] = 0;
}

/* machine.json of the folder dfd: 0 read (backup, name set), -1 unreadable. Never follows a link,
 * never blocks on a fifo, never reads more than BK_VM_JSON_MAX bytes. */
static int vm_read_meta(Walk *w, int dfd, int *backup, char *name, size_t n) {
    *backup = 1;
    name[0] = 0;
    int fd = openat(dfd, "machine.json", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    char *buf = NULL;
    size_t len = 0;
    int r = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && (uint64_t)st.st_size <= BK_VM_JSON_MAX &&
        (buf = malloc((size_t)st.st_size + 1))) {
        while (len < (size_t)st.st_size) {           /* it may grow meanwhile: never read past its size then */
            ssize_t k = read(fd, buf + len, (size_t)st.st_size - len);
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) break;
            len += (size_t)k;
        }
        buf[len] = 0;
        r = 0;
    }
    close(fd);
    if (!r && w->r->vm_meta && w->r->vm_meta(buf, len, backup, name, n)) { *backup = 1; name[0] = 0; }
    free(buf);
    return r;
}

/* Takes the machine's lock shared, without waiting. 1: taken (*fd holds it); 0: not running and it
 * cannot be started (no lock file and none can be made: a read-only folder), or, without make, there
 * is none; -1: busy (lord-vm holds it, or the lock is not a plain file: a link is never followed). */
static int vm_lock(int dfd, int make, int *fd) {
    *fd = -1;
    int lfd = openat(dfd, "lock", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (lfd < 0 && errno == ENOENT && !make) return 0;
    if (lfd < 0 && errno == ENOENT) {
        /* lord-vm makes it the same way when it starts: made now, a start during the copy waits for us */
        lfd = openat(dfd, "lock", O_RDONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC, 0600);
        if (lfd < 0 && errno == EEXIST) lfd = openat(dfd, "lock", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
        else if (lfd < 0 && (errno == EROFS || errno == EACCES || errno == EPERM)) return 0;
    }
    if (lfd < 0) return -1;
    struct stat st;
    if (fstat(lfd, &st) || !S_ISREG(st.st_mode)) { close(lfd); return -1; }
    int r;
    while ((r = flock(lfd, LOCK_SH | LOCK_NB)) && errno == EINTR) {}
    if (r) { close(lfd); return -1; }
    *fd = lfd;
    return 1;
}

static int was_started(const Walk *w, const char *rel) {
    for (int i = 0; i < w->nstarted; i++) if (!strcmp(w->started[i], rel)) return 1;
    return 0;
}
static void vm_leave(Walk *w) {
    if (w->vm.lockfd >= 0) { flock(w->vm.lockfd, LOCK_UN); close(w->vm.lockfd); }
    w->vm.lockfd = -1;
    w->vm.on = w->vm.busy = w->vm.loose = 0;
}
/* A machine that was copied without its lock: was it started meanwhile (lord-vm makes it then)? Its disks may be of two moments: they are gone over again,
 * now with the lock that there is, and if it is running its earlier copy goes on */
__attribute__((noinline)) static void vm_started(Walk *w, const char *rel, const char *src) {
    char p[PATH_MAX];
    struct stat st;
    if (!w->vm.loose || w->stop || (!pathf(p, sizeof p, "%s/lock", src) && lstat(p, &st))) return;
    if (!was_started(w, rel) && w->nstarted < BK_VM_NAMES && (w->started[w->nstarted] = strdup(rel))) { w->nstarted++; w->redo = 1; }
    else w->r->errors++;                /* a lock that comes and goes */
}

/* The walk reached a folder named "*.lordvm" (st: its lstat). 0: an ordinary folder (no machine.json);
 * 1: a machine (w->vm set; vm_leave once its folder is done); 2: not copied. as: rel, or the folder's own name where rel hasn't it (a place) */
static int vm_enter(Walk *w, const char *rel, const char *as, const char *src, const struct stat *st) {
    int dfd = open(src, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dfd < 0) return 0;                          /* the walk reports it */
    struct stat ds, ms;
    if (fstat(dfd, &ds) || ds.st_dev != st->st_dev || ds.st_ino != st->st_ino ||
        fstatat(dfd, "machine.json", &ms, AT_SYMLINK_NOFOLLOW)) { close(dfd); return 0; }
    /* anything there named machine.json makes it a machine; only a plain file is read (a link is not
     * followed: such a machine is backed up, like one whose machine.json does not parse) */
    int backup = 1;
    char raw[BK_VM_NAME * 4] = "", name[BK_VM_NAME];
    if (S_ISREG(ms.st_mode)) vm_read_meta(w, dfd, &backup, raw, sizeof raw);
    if (!raw[0]) {
        const char *base = strrchr(as, '/');
        base = base ? base + 1 : as;
        snprintf(raw, sizeof raw, "%.*s", (int)(strlen(base) - 7), base);     /* without ".lordvm" */
    }
    vm_clean_name(raw, name, sizeof name);
    if (!backup) {
        close(dfd);
        if (!w->counting) w->r->vm_left_out++;
        return 2;
    }
    w->vm.on = 1;
    w->vm.busy = 0;
    w->vm.lockfd = -1;
    w->vm.len = strlen(rel);
    snprintf(w->vm.rel, sizeof w->vm.rel, "%s", rel);
    if (w->counting) { close(dfd); return 1; }
    int lk = vm_lock(dfd, !w->pl, &w->vm.lockfd);
    w->vm.loose = w->pl && !lk;
    close(dfd);
    if (lk > 0) {
        /* locked: is the path still that folder? (one swapped in meanwhile is not copied) */
        struct stat again;
        if (lstat(src, &again) || again.st_dev != ds.st_dev || again.st_ino != ds.st_ino) {
            vm_leave(w);
            w->r->errors++;
            return 2;
        }
    } else if (lk < 0) {
        w->vm.busy = 1;
        if (was_started(w, rel)) {
            if (w->r->vm_started < BK_VM_NAMES) snprintf(w->r->vm_started_names[w->r->vm_started], BK_VM_NAME, "%s", name);
            w->r->vm_started++;
            w->r->errors++;
            return 1;
        }
        w->r->vm_busy++;
        if (w->r->vm_nnames < BK_VM_NAMES) snprintf(w->r->vm_busy_names[w->r->vm_nnames++], BK_VM_NAME, "%s", name);
    }
    return 1;
}

/* rel is inside the machine folder being walked: is it one of its temporary files? */
static int vm_temp(const Walk *w, const char *rel) {
    if (strncmp(rel, w->vm.rel, w->vm.len) || rel[w->vm.len] != '/') return 0;
    const char *sub = rel + w->vm.len + 1, *last = strrchr(sub, '/');
    last = last ? last + 1 : sub;
    if (last == sub && (!strcmp(sub, "lock") || !strcmp(sub, "run.json") || !strcmp(sub, "operation.json") || !strcmp(sub, "log")))
        return 1;
    if (ends_with(last, ".part")) return 1;
    /* in disks/: session overlays, ".x.fresh", compaction temporaries */
    return !strncmp(sub, "disks/", 6) && last[0] == '.';
}

static int vm_is_disks(const Walk *w, const char *rel) {
    return !strncmp(rel, w->vm.rel, w->vm.len) && rel[w->vm.len] == '/' && !strcmp(rel + w->vm.len + 1, "disks");
}

/* The file name of the snapshot folder sfd (st: its lstat) into dst, as it is stored (already encrypted, if the destination
 * is): a hard link, or a copy where there are none (FAT). tmp: PATH_MAX of the caller's */
static void carry_file(Walk *w, int sfd, const char *name, const struct stat *st, const char *dst, char *tmp) {
    int ok = linkat(sfd, name, AT_FDCWD, dst, 0) == 0;
    if (!ok && errno == EEXIST) { unlink(dst); ok = linkat(sfd, name, AT_FDCWD, dst, 0) == 0; }
    if (!ok && w->whole == 2 && errno != EMLINK && errno != EIO && !no_room(errno)) { w->nolinks = 1; return; }      /* (EMLINK: only that file has too many) */
    if (ok) {
        w->r->linked++;
        w->r->bytes += (uint64_t)st->st_size;
        return;
    }
    int in = openat(sfd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC), out = -1, r = -1, set = 0;
    struct stat a;
    if (in >= 0 && !fstat(in, &a) && S_ISREG(a.st_mode) && !pathf(tmp, PATH_MAX, "%s.bkpart~", dst) && (!w->resumed || !unlink(tmp) || errno == ENOENT) &&
        (out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600)) >= 0) {
        r = sparse_copy(in, out, walk_tick, w, &set);
        if (!r) {
            fchmod(out, a.st_mode & 07777);
            struct timespec ts[2] = { a.st_atim, a.st_mtim };
            futimens(out, ts);
            if (set && fsync(out)) r = no_room(errno) ? -2 : -1;
        }
        if (close(out) && !r) r = -1;
        if (!r && rename(tmp, dst)) r = -1;
        if (r) unlink(tmp);
    }
    if (in >= 0) close(in);
    if (r == -2) { w->fatal = 1; lerr_set(w->r->error, sizeof w->r->error, "backup.noSpace", NULL); }
    else if (r == 0) w->r->copied++;
    else if (r < 0) w->r->errors++;
}

/* When a snapshot's copy of rel was made (st: its lstat; name in the folder dfd): the date of the oldest snapshot with that
 * same copy, or of the file itself when it is older (that snapshot may have been deleted since) */
__attribute__((noinline)) static time_t copied_when(const Walk *w, const char *rel, int dfd, const char *name, const struct stat *st) {
    time_t t = 0;
    for (int i = w->nids - 1; i >= 0; i--) {
        char p[PATH_MAX];
        struct stat o;
        if (pathf(p, sizeof p, "%s/%s/%s", w->at, w->ids[i], rel) || lstat(p, &o)) break;
        if ((o.st_dev != st->st_dev || o.st_ino != st->st_ino) &&
            (o.st_size != st->st_size || o.st_mtim.tv_sec != st->st_mtim.tv_sec || o.st_mtim.tv_nsec != st->st_mtim.tv_nsec)) break;
        t = bk_id_time(w->ids[i]);
    }
    struct statx x;
    if (!statx(dfd, name, AT_SYMLINK_NOFOLLOW, STATX_BTIME, &x) && (x.stx_mask & STATX_BTIME) && x.stx_btime.tv_sec > 0 && (t <= 0 || x.stx_btime.tv_sec < t))
        t = (time_t)x.stx_btime.tv_sec;
    return t > 0 ? t : st->st_mtim.tv_sec;
}

/* ---- into a store (store.h) ---- */
static int store_room(Walk *w, uint64_t need) {
    int was = w->r->phase;
    phase(w, BKP_CLEAN);
    int n = bst_room(w->bs, time(NULL), need, w->keepv, keeps(w), w->r->keep_id);
    phase(w, was);
    return w->stop ? 0 : n;
}
/* What a bst_… answered. 1: ask it again, there is more room now. Otherwise w says that it is over, when it is */
static int more_room(Walk *w, int r, uint64_t need) {
    if (r == -2 && !w->stop && store_room(w, need + (w->r->min_free ? w->r->min_free : (512u << 20))) > 0) return 1;
    if (r == 1) w->stop = 1;
    if (r != -2 && r != -3) return 0;
    w->fatal = 1;
    if (r == -2) lerr_set(w->r->error, sizeof w->r->error, "backup.noSpace", NULL);
    else lerr_set(w->r->error, sizeof w->r->error, "backup.destUnwritable", "errno", lerr_errno(errno), NULL);
    return 0;
}
#define ROOMY (64u << 20)                       /* what a list may need */
static void store_dir(Walk *w, const char *rel, const struct stat *st) { int r; while (more_room(w, r = bst_dir(w->bs, rel, st), ROOMY)) {} }
static void store_link(Walk *w, const char *rel, const struct stat *st, const char *to) { int r; while (more_room(w, r = bst_link(w->bs, rel, st, to), ROOMY)) {} if (r == -1) w->r->errors++; }

/* as copy_file */
static int store_file_at(Walk *w, const char *rel, const char *src) {
    uint64_t was = w->r->bytes;
    for (int attempt = 0;; attempt++) {
        int in = open(src, O_RDONLY | src_nofollow(w) | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
        struct stat a, b;
        if (in < 0) return -1;
        if (fstat(in, &a) || !S_ISREG(a.st_mode)) { close(in); return -1; }
        w->cur.on = a.st_size >= BK_SAFE_MIN;
        w->cur.dev = a.st_dev;
        w->cur.ino = a.st_ino;
        if (cur_busy(w, 1)) { close(in); return R_BUSY; }
        posix_fadvise(in, 0, 0, POSIX_FADV_SEQUENTIAL);
        int r = bst_file(w->bs, rel, &a, in, enc_tick, w), changed = !fstat(in, &b) && (b.st_size != a.st_size || b.st_mtim.tv_sec != a.st_mtim.tv_sec || b.st_mtim.tv_nsec != a.st_mtim.tv_nsec);
        int busy = cur_busy(w, 1) || (!r && changed && attempt == 2 && is_luks(in));
        posix_fadvise(in, 0, 0, POSIX_FADV_DONTNEED);
        close(in);
        if (busy && r != -3) r = r ? R_BUSY : (bst_undo(w->bs), R_BUSY);
        if (r || busy) { if (r != 1) w->r->bytes = was; return r; }
        if (!changed || attempt == 2) return 0;
        bst_undo(w->bs);
        w->r->bytes = was;
    }
}
static int store_file(Walk *w, const char *rel, const char *src) {
    w->cur.on = w->cur.busy = 0;
    int r = store_file_at(w, rel, src);
    w->cur.on = w->cur.busy = 0;
    return r;
}
static void safe_told(Walk *w, const char *rel, time_t when);
static void store_entry(Walk *w, const char *rel, const char *src, const struct stat *st) {
    int r;
    while ((r = bst_same(w->bs, rel, st)) != 1 && more_room(w, r, ROOMY)) {}
    if (r == 1) { w->r->linked++; w->r->bytes += (uint64_t)st->st_size; return; }
    if (r) return;
    while (more_room(w, r = store_file(w, rel, src), (uint64_t)st->st_blocks * 512 < (uint64_t)st->st_size ? (uint64_t)st->st_blocks * 512 : (uint64_t)st->st_size)) {}
    if (r == R_BUSY) {
        uint64_t size = 0;
        time_t when = bst_keep(w->bs, rel, &size);          /* its last copy, as keep_safe */
        if (when) w->r->linked++;
        w->r->bytes += when ? size : (uint64_t)st->st_size;
        safe_told(w, rel, when);
    } else if (!r) w->r->copied++;
    else if (r == -1) {
        uint64_t size = 0;
        w->r->errors++;
        if (w->pl && still_there(w) && bst_keep(w->bs, rel, &size)) { w->r->linked++; w->r->bytes += size; }     /* its last copy goes on */
    }
}
/* mark_way where rel comes by itself and not from the walk of its folders: one of those above it may be the mark */
static int mark_way_deep(const Walk *w, const char *rel) {
    int way = mark_way(w, rel);
    char *p = way == 2 ? NULL : strdup(rel);
    for (char *s; p && way != 2 && (s = strrchr(p, '/'));) { *s = 0; if (mark_find(w, p, 0) >= 0) way = 2; }
    free(p);
    return way;
}
/* a running machine's disks: vm_carry's rules */
static int carry_want(void *ud, const char *rel, int dir) {
    Walk *w = ud;
    const char *n = strrchr(rel, '/');
    n = n ? n + 1 : rel;
    int way = mark_way_deep(w, rel);
    return n[0] != '.' && !ends_with(n, ".part") && !ends_with(n, ".bkpart~") && (way == 2 || (way == 1 && dir));
}
/* a place's last copy: all but what the person has left out since then */
static int place_want(void *ud, const char *rel, int dir) {
    Walk *w = ud;
    int way = mark_way_deep(w, rel);
    return !excluded(w, rel) && (way == 2 || (way == 1 && dir));
}
static void carry_did(void *ud, const char *rel, int64_t size) {
    Walk *w = ud;
    if (size == -2) { w->r->errors++; return; }         /* its last copy isn't whole any more */
    w->carried++;
    if (size < 0) return;
    if (w->whole) { w->r->total_files++; w->r->total_bytes += (uint64_t)size; }
    if (w->r->progress) w->r->progress(w->r, rel);
    w->r->files++;
    w->r->linked++;
    w->r->bytes += (uint64_t)size;
}

/* rel can't be copied now (an open safe; a file of a place that can't be read): its last copy (an interrupted run's, else the previous snapshot's) goes
 * into this snapshot too, or deleting the old ones would lose it. When it was made; 0: there is none */
static time_t keep_last(Walk *w, const char *rel, const char *dst, char *tmp) {
    const char *bases[2] = { w->link1, w->link2 }, *name = rel;
    time_t when = 0;
    for (int i = 0; i < 2 && !when; i++) {
        struct stat st;
        int d = bases[i][0] ? snap_parent(bases[i], rel, &name) : -1;
        if (d < 0) continue;
        if (!fstatat(d, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode)) {
            when = copied_when(w, rel, d, name, &st);
            if (i) carry_file(w, d, name, &st, dst, tmp);
            else { w->r->linked++; w->r->bytes += (uint64_t)st.st_size; }       /* it is there already */
            w->made = 1;
        }
        close(d);
    }
    return when;
}
static void keep_safe(Walk *w, const char *rel, const struct stat *src, const char *dst, char *tmp) {
    time_t when = keep_last(w, rel, dst, tmp);
    if (!when) w->r->bytes += (uint64_t)src->st_size;
    safe_told(w, rel, when);
}
static void safe_told(Walk *w, const char *rel, time_t when) {
    const char *name = strrchr(rel, '/');
    name = name ? name + 1 : rel;
    if (w->r->safes_open < BK_SAFES) {
        char raw[NAME_MAX + 1];
        size_t n = strlen(name);
        snprintf(raw, sizeof raw, "%.*s", (int)(ends_with(name, ".safe") ? n - 5 : n), name);
        vm_clean_name(raw, w->r->safes[w->r->safes_open].name, BK_VM_NAME);
        w->r->safes[w->r->safes_open].copied = when;
    }
    w->r->safes_open++;
}

/* A running machine's disks: the previous snapshot's copy (sfd: that disks/ folder) is linked into
 * dst. A link is never followed and temporary names are skipped; where hard links are not possible
 * (FAT) the stored file is copied as it is (already encrypted, if the destination is).
 * w->whole: the same with what a place had, and there no name is a machine's temporary one. */
static void vm_carry_at(Walk *w, int sfd, const char *dst, const char *rel, int depth, char *buf);
static void vm_carry(Walk *w, int sfd, const char *dst, const char *rel, int depth) {
    if (depth >= MAX_DEPTH) { w->r->errors++; return; }
    LEVEL_BUF(buf, 4);
    if (!buf) { w->r->errors++; return; }
    vm_carry_at(w, sfd, dst, rel, depth, buf);
    free(buf);
}
static void vm_carry_at(Walk *w, int sfd, const char *dst, const char *rel, int depth, char *buf) {
    int dupfd = dup(sfd);
    DIR *d = dupfd >= 0 ? fdopendir(dupfd) : NULL;
    if (!d) { if (dupfd >= 0) close(dupfd); w->r->errors++; return; }
    char **names = NULL;
    size_t n = 0, cap = 0;
    struct dirent *e;
    for (;;) {
        errno = 0;
        if (!(e = readdir(d))) { if (errno) w->r->errors++; break; }
        /* ".", "..", the machine's temporaries and our own "*.bkpart~" */
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || ends_with(e->d_name, ".bkpart~") || (!w->whole && (e->d_name[0] == '.' || ends_with(e->d_name, ".part")))) continue;
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 16;
            char **nn = realloc(names, nc * sizeof *nn);
            if (!nn) break;
            names = nn;
            cap = nc;
        }
        if (!(names[n] = strdup(e->d_name))) break;
        n++;
    }
    closedir(d);
    for (size_t i = 0; i < n; i++) {
        char *dp = buf, *rp = buf + PATH_MAX, *tmp = buf + 2 * PATH_MAX, *target = buf + 3 * PATH_MAX;
        struct stat st;
        int way, was = w->in;
        if (check(w) || w->fatal || (w->whole == 2 && w->nolinks) || pathf(dp, PATH_MAX, "%s/%s", dst, names[i]) || pathf(rp, PATH_MAX, "%s/%s", rel, names[i]) ||
            !(way = mark_way(w, rp)) || (w->whole && excluded(w, rp)) || fstatat(sfd, names[i], &st, AT_SYMLINK_NOFOLLOW) || (way == 1 && !S_ISDIR(st.st_mode))) {
            free(names[i]);
            continue;
        }
        w->in = way == 2;
        w->carried++;
        if (w->whole && !S_ISDIR(st.st_mode)) { w->r->total_files++; if (S_ISREG(st.st_mode)) w->r->total_bytes += (uint64_t)st.st_size; }
        if (S_ISDIR(st.st_mode)) {
            int cfd = openat(sfd, names[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (cfd < 0 || (mkdir(dp, 0700) && errno != EEXIST)) {
                if (cfd >= 0) close(cfd);
                w->r->errors++;
            } else {
                vm_carry(w, cfd, dp, rp, depth + 1);
                close(cfd);
                chmod(dp, (st.st_mode & 07777) | 0700);
                struct timespec ts[2] = { st.st_atim, st.st_mtim };
                utimensat(AT_FDCWD, dp, ts, AT_SYMLINK_NOFOLLOW);
            }
        } else if (S_ISREG(st.st_mode)) {
            if (w->r->progress) w->r->progress(w->r, rp);
            w->r->files++;
            carry_file(w, sfd, names[i], &st, dp, tmp);
        } else if (S_ISLNK(st.st_mode)) {
            ssize_t k = readlinkat(sfd, names[i], target, PATH_MAX - 1);
            w->r->files++;
            if (k < 0) w->r->errors++;
            else {
                target[k] = 0;
                unlink(dp);
                if (symlink(target, dp)) w->r->errors++;
            }
        }
        w->in = was;
        free(names[i]);
    }
    free(names);
}

/* The previous copy of rel (a running machine's disks/) into dst, which is there: the previous snapshot's, else what an interrupted run had copied.
 * Opened one folder at a time, without following links */
static void vm_prev_disks(Walk *w, const char *rel, const char *dst, int depth, char *aside) {
    int fd = snap_dir(w->link2, rel), old = w->resumed;
    if (old) {
        /* what is there of the interrupted run steps aside: it is taken from there, or it is in the way */
        if (pathf(aside, PATH_MAX, "%s.bkpart~", dst) || rm_tree(aside) || rename(dst, aside) || mkdir(dst, 0700)) { if (!w->stop) w->r->errors++; if (fd >= 0) close(fd); return; }
        w->resumed = 0;
        /* (not of a machine of a place: it may have been read without its lock, and started) */
        if (fd < 0 && !(w->pl && w->vm.on && !w->whole)) fd = open(aside, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    }
    if (fd >= 0) { vm_carry(w, fd, dst, rel, depth); close(fd); }
    if (old) { rm_tree(aside); w->resumed = 1; }
}

/* In an interrupted run's folder: rel isn't in this backup. (Never inside the walk's own frames, which are one for each folder level) */
__attribute__((noinline)) static void drop(Walk *w, const char *rel) {
    char p[PATH_MAX];
    if (w->resumed && !w->stop && !w->fatal && !w->lost && (pathf(p, sizeof p, "%s/%s", w->dst, rel) || rm_tree(p) < 0)) w->r->errors++;
}

static void walk(Walk *w, const char *rel, int depth);

static void entry_at(Walk *w, const char *rel, int depth, char *buf);
static void entry(Walk *w, const char *rel, int depth) {
    if (over(w)) return;
    LEVEL_BUF(buf, 3);
    if (!buf) { w->r->errors++; return; }
    int was = w->in;
    w->in = mark_way(w, rel) == 2;
    w->made = 0;
    entry_at(w, rel, depth, buf);
    if (!w->made && !w->counting && !w->bs && w->resumed && still_there(w)) drop(w, rel);
    w->in = was;
    free(buf);
}
/* dst, the folder that goes there, made. In an interrupted run's: only a folder of its own. A link or a file with that name isn't one, and nothing is
 * written through it. 0; -1: it can't be */
__attribute__((noinline)) static int dir_there(Walk *w, const char *dst) {
    struct stat o;
    if (w->resumed && !lstat(dst, &o) && !S_ISDIR(o.st_mode)) unlink(dst);
    if (!mkdir(dst, 0700)) { w->resumed = 0; return 0; }            /* a new one: nothing old is below */
    return w->resumed && errno == EEXIST && !lstat(dst, &o) && S_ISDIR(o.st_mode) ? 0 : -1;
}
static void entry_at(Walk *w, const char *rel, int depth, char *buf) {
    char *src = buf, *dst = buf + PATH_MAX, *target = buf + 2 * PATH_MAX;
    if (src_path(w, rel, src) || pathf(dst, PATH_MAX, "%s/%s", w->dst, rel)) { w->r->errors++; return; }
    struct stat st;
    if (w->pl && w->pl->file ? stat(src, &st) : lstat(src, &st)) { if (errno != ENOENT) w->r->errors++; return; }
    if (w->vm.on && vm_temp(w, rel)) { mark_all(w, rel, 1, -1, MARK_OUT); return; }
    if (!w->in && !S_ISDIR(st.st_mode)) return;             /* a link or a file in the middle of a mark: it leads nowhere */
    if (S_ISDIR(st.st_mode)) {
        if (st.st_dev != w->home_dev) return;
        for (int i = 0; i < w->nskip; i++)
            if (st.st_dev == w->skip[i].dev && st.st_ino == w->skip[i].ino) { mark_all(w, rel, 1, -1, MARK_OUT); return; }
        const char *as = w->pl && strlen(rel) <= w->cut ? w->pl->name : rel, *own = strrchr(as, '/');
        if (w->pl && !w->pl->file && !strcasecmp(own ? own + 1 : as, BK_DIRNAME)) { if (!w->counting) w->r->skipped++; mark_all(w, rel, 1, -1, MARK_OUT); return; }     /* no backup of a backup */
        if (depth >= MAX_DEPTH) { w->r->errors++; return; }
        mark_here(w, rel);
        /* a machine inside a machine is an ordinary folder there (one lock at a time) */
        int vm = !w->vm.on && ends_with(as, ".lordvm") ? vm_enter(w, rel, as, src, &st) : 0;
        if (vm == 2) { mark_all(w, rel, 0, -1, MARK_OUT); return; }
        if (w->pl && strlen(rel) <= w->cut) w->took = 1;
        int old = w->resumed;
        if (!w->counting && w->bs) { store_dir(w, rel, &st); if (w->fatal) { if (vm) vm_leave(w); return; } }
        else if (!w->counting && dir_there(w, dst)) { w->r->errors++; if (vm) vm_leave(w); return; }
        if (!w->counting && w->vm.on && w->vm.busy && vm_is_disks(w, rel)) {
            /* running: the previous snapshot's disks, not a half-written copy (no previous one: none) */
            int r;
            if (w->bs) while (more_room(w, r = bst_keep_under(w->bs, rel, carry_want, carry_did, w), ROOMY)) {}
            else vm_prev_disks(w, rel, dst, depth + 1, target);
            mark_all(w, rel, 0, MARK_COUNTED, MARK_HERE);           /* there, as the count saw: vm_busy says what became of them */
        } else walk(w, rel, depth + 1);
        if (!w->counting && !w->bs) {
            chmod(dst, (st.st_mode & 07777) | 0700);            /* the owner can always get back in */
            struct timespec ts[2] = { st.st_atim, st.st_mtim };
            utimensat(AT_FDCWD, dst, ts, AT_SYMLINK_NOFOLLOW);
        }
        w->resumed = old;
        w->made = 1;
        if (vm) { vm_started(w, rel, src); vm_leave(w); }
        return;
    }
    mark_here(w, rel);
    struct stat o;
    int there = !w->counting && !w->bs && w->resumed && !lstat(dst, &o);
    if (there && S_ISDIR(o.st_mode)) { if (rm_tree(dst)) { if (!w->stop) w->r->errors++; return; } there = 0; }
    if (S_ISREG(st.st_mode)) {
        if (w->counting) { w->r->total_files++; w->r->total_bytes += (uint64_t)st.st_size; return; }
        if (w->r->progress) w->r->progress(w->r, rel);
        w->r->files++;
        if (w->bs) { store_entry(w, rel, src, &st); return; }
        if ((there && same_file(&st, &o, w->r->key) && !(w->r->key && w->r->wrong && w->r->wrong(o.st_dev, o.st_ino))) || try_link(w->link2, rel, &st, dst, w->r)) {
            w->made = 1;
            w->r->linked++;
            w->r->bytes += (uint64_t)st.st_size;
            return;
        }
        int r = copy_file(w, rel, src, dst);
        /* out of space: delete old snapshots (never the newest) and retry. First for what the file really takes; for its
         * whole size only if the destination turned out not to keep holes */
        uint64_t whole = (uint64_t)st.st_size, takes = (uint64_t)st.st_blocks * 512, room = w->r->min_free ? w->r->min_free : (512u << 20);
        if (w->r->key || takes > whole) takes = whole;
        if (r == -2 && room_made(w, takes + room) > 0) r = copy_file(w, rel, src, dst);
        if (r == -2 && takes < whole && room_made(w, whole + room) > 0) r = copy_file(w, rel, src, dst);
        if (w->stop) return;
        if (r == -2) { w->fatal = 1; lerr_set(w->r->error, sizeof w->r->error, "backup.noSpace", NULL); return; }
        if (r == R_BUSY) { keep_safe(w, rel, &st, dst, target); return; }
        if (r == 0) { w->r->copied++; w->made = 1; }
        else if (r < 0) { w->r->errors++; if (w->pl && still_there(w)) keep_last(w, rel, dst, target); }        /* its last copy goes on */
        return;
    }
    if (S_ISLNK(st.st_mode)) {
        if (w->counting) { w->r->total_files++; return; }
        w->r->files++;
        ssize_t k = readlink(src, target, PATH_MAX - 1);
        if (k < 0) { w->r->errors++; return; }
        target[k] = 0;
        if (w->bs) { store_link(w, rel, &st, target); return; }
        unlink(dst);
        if (symlink(target, dst)) { w->r->errors++; return; }   /* FAT has no symlinks */
        w->made = 1;
        struct timespec ts[2] = { st.st_atim, st.st_mtim };
        utimensat(AT_FDCWD, dst, ts, AT_SYMLINK_NOFOLLOW);
        return;
    }
    if (!w->counting) w->r->skipped++;   /* fifos, sockets, devices */
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* rel in an interrupted run's folder: what isn't in the home any more, and copies that were cut (names: what there is, sorted) */
static void gone_since(Walk *w, const char *rel, char **names, size_t n, char *p) {
    int fd = snap_dir(w->dst, rel);
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); w->r->errors++; return; }
    int sure = !w->pl;                  /* asked once for a folder, after it was listed */
    for (struct dirent *e; !check(w) && (e = readdir(d));) {
        const char *name = e->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..") || (!ends_with(name, ".bkpart~") && n && bsearch(&name, names, n, sizeof *names, cmp_str))) continue;
        if (!rel[0] && w->r->nsrcs && !strcmp(name, BK_PLACES_DIR)) continue;       /* it isn't the home's: places() */
        if (!sure && !(sure = still_there(w))) break;
        if (!pathf(p, PATH_MAX, "%s%s%s", rel, rel[0] ? "/" : "", name)) drop(w, p);
    }
    closedir(d);
}

static void walk_at(Walk *w, const char *rel, int depth, char *buf);
static void walk(Walk *w, const char *rel, int depth) {
    LEVEL_BUF(buf, 2);
    if (!buf) { w->r->errors++; return; }
    walk_at(w, rel, depth, buf);
    free(buf);
}
static void places(Walk *w);
/* A folder of a place can't be read, or not to its end: its last copy goes on, all of it, instead of what could be read. 1: there was one. bufs: two paths */
__attribute__((noinline)) static int keep_dir(Walk *w, const char *rel, int depth, char *bufs) {
    int r, was = w->whole;
    if (w->counting) return 0;
    w->whole = 1;
    w->carried = 0;
    if (w->bs) while (more_room(w, r = bst_keep_under(w->bs, rel, place_want, carry_did, w), ROOMY)) {}
    else if (!pathf(bufs, PATH_MAX, "%s/%s", w->dst, rel)) vm_prev_disks(w, rel, bufs, depth, bufs + PATH_MAX);
    w->whole = was;
    return w->carried > 0;
}
static void walk_at(Walk *w, const char *rel, int depth, char *buf) {
    char *dir = buf, *r = buf + PATH_MAX;
    int top = !rel[0] && !w->pl, bad = 0;
    if (src_path(w, rel, dir)) { w->r->errors++; return; }
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) {
        if (fd >= 0) close(fd);
        w->r->errors++;
        if (w->pl) { if (still_there(w)) keep_dir(w, rel, depth, buf); return; }
        if (top) places(w);
        /* it can't be read now: what an interrupted run had of it isn't today's */
        if (w->resumed && !w->counting && !w->bs && rel[0] && !pathf(r, PATH_MAX, "%s/%s", w->dst, rel) && !rm_tree(r)) mkdir(r, 0700);
        return;
    }
    /* names first (the folder is closed before descending: fds do not pile up) */
    char **names = NULL;
    size_t n = 0, cap = 0;
    struct dirent *e;
    while (!check(w)) {
        errno = 0;
        if (!(e = readdir(d))) { bad = errno != 0; break; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (top && !strcmp(e->d_name, BK_PLACES_DIR))) continue;
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 64;
            char **nn = realloc(names, nc * sizeof *nn);
            if ((bad = !nn)) break;
            names = nn;
            cap = nc;
        }
        if ((bad = !(names[n] = strdup(e->d_name)))) break;
        n++;
    }
    closedir(d);
    /* a listing that broke off isn't the folder: an error, and what it doesn't name isn't gone */
    if (bad) {
        w->r->errors++;
        if (w->pl && (!still_there(w) || keep_dir(w, rel, depth, buf))) { while (n) free(names[--n]); free(names); return; }
    }
    if (n) qsort(names, n, sizeof *names, cmp_str);
    if (w->resumed && !w->counting && !w->bs && !bad) gone_since(w, rel, names, n, r);
    for (size_t i = 0; i < n; i++) {
        if (top && strcmp(names[i], BK_PLACES_DIR) > 0) { places(w); top = 0; }          /* where it sorts */
        size_t len = strlen(names[i]);
        int skip = len > 8 && !strcmp(names[i] + len - 8, ".bkpart~");
        if (!skip && !pathf(r, PATH_MAX, "%s%s%s", rel, rel[0] ? "/" : "", names[i])) {
            int out = !mark_way(w, r);
            /* the file system's own, which only root reads: not an error each time */
            if (!out && w->pl && strlen(rel) == w->cut && !strcmp(names[i], "lost+found") && !src_path(w, r, dir) && access(dir, R_OK | X_OK)) { mark_all(w, r, 1, -1, MARK_OUT); out = 1; }
            if (!out && excluded(w, r)) { mark_all(w, r, 1, -1, MARK_OUT); out = 1; }
            else if (!out && w->r->hold && w->r->hold(w->r, r)) { if (!w->counting) w->r->skipped++; mark_all(w, r, 1, -1, MARK_OUT); out = 1; }
            if (!out) entry(w, r, depth);
            else if (!w->counting && !w->bs) drop(w, r);
        }
        free(names[i]);
    }
    free(names);
    if (top) places(w);
}

/* ---- the outside sources (engine.h BkSrc; docs/BACKUP-JOBS.md 17.10) ---- */

void bk_place_rel(int n, char out[32]) { snprintf(out, 32, BK_PLACES_DIR "/%d", n); }
/* rel as a place's: its number, and in *sub what comes after it ("" for the place itself). 0: rel is of the home; -1: neither */
static int place_of(const char *rel, const char **sub) {
    size_t k = sizeof BK_PLACES_DIR - 1;
    if (strncmp(rel, BK_PLACES_DIR, k) || (rel[k] && rel[k] != '/')) return 0;
    if (!rel[k]) return -1;
    const char *p = rel + k + 1;
    int n = 0;
    if (*p < '1' || *p > '9') return -1;
    for (; *p >= '0' && *p <= '9'; p++) { if (n > 100000000) return -1; n = n * 10 + (*p - '0'); }
    if (*p && *p != '/') return -1;
    *sub = *p ? p + 1 : p;
    return n;
}

static const char *const SAID[] = { [BKS_KEPT] = "kept", [BKS_PART] = "part", [BKS_LEFT] = "left", [BKS_NONE] = "none" };
#define SAID_MOST (2u << 20)            /* the longest places.json read: 64 long paths, with escapes */
static int said_text(const char *s, char *out, size_t n) {
    if (!s || !s[0] || strlen(s) >= n) return -1;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) if (*c < 0x20 || *c == 0x7f) return -1;
    snprintf(out, n, "%s", s);
    return 0;
}
int bk_places_parse(const char *text, size_t len, time_t at, BkSaid *out, int max) {
    JDoc d;
    int n = 0;
    if (!len || json_parse(text, len, &d, NULL, 0)) return 0;
    const JVal *all = json_get(d.root, "places");
    if (json_num(d.root, "v", 0) != 1 || !all || all->type != J_ARR) n = -1;
    for (const JVal *p = n < 0 ? NULL : all->kid; p && n >= 0 && n < max; p = p->next) {
        BkSaid *s = &out[n];
        const char *state = json_str(p, "state");
        double k = json_num(p, "n", 0), when = json_num(p, "copied", 0);
        memset(s, 0, sizeof *s);
        s->state = state ? 0 : BKS_COPIED;
        for (int i = 0; state && i < (int)(sizeof SAID / sizeof *SAID); i++) if (SAID[i] && !strcmp(SAID[i], state)) s->state = i;
        if (!(k >= 1 && k <= 1e9) || k != (int)k || !s->state || said_text(json_str(p, "name"), s->name, sizeof s->name) || said_text(json_str(p, "path"), s->path, sizeof s->path)) { n = -1; break; }
        s->n = (int)k;
        s->copied = s->state == BKS_COPIED ? at : when >= 1 && when <= (double)at ? (time_t)when : 0;
        for (int i = 0; i < n; i++) if (out[i].n == s->n) { n = -2; break; }
        n++;
    }
    json_free(&d);
    return n < 0 ? 0 : n;
}
static void quoted(FILE *f, const char *s) {
    char *clean = malloc(PATH_MAX);
    if (clean) vm_clean_name(s, clean, PATH_MAX);
    fputc('"', f);
    for (const char *c = clean && clean[0] ? clean : "?"; *c; c++) { if (*c == '"' || *c == '\\') fputc('\\', f); fputc(*c, f); }
    fputc('"', f);
    free(clean);
}
char *bk_places_text(const BkSaid *v, int n) {
    char *text = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&text, &len);
    if (!f) return NULL;
    fputs("{\"v\":1,\"places\":[", f);
    for (int i = 0; i < n; i++) {
        fprintf(f, "%s{\"n\":%d,", i ? "," : "", v[i].n);
        if (v[i].state != BKS_COPIED) fprintf(f, "\"state\":\"%s\",\"copied\":%lld,", SAID[v[i].state], (long long)v[i].copied);
        fputs("\"name\":", f);
        quoted(f, v[i].name);
        fputs(",\"path\":", f);
        quoted(f, v[i].path);
        fputc('}', f);
    }
    fputs("]}\n", f);
    int bad = ferror(f);
    if (fclose(f) || bad) { free(text); return NULL; }
    return text;
}
static int no_tick(void *ud, size_t n) { (void)ud; (void)n; return 0; }
int bk_places_said(const char *machine, const char *id, const uint8_t *key, struct BkView *view, BkSaid *out, int max) {
    static const char rel[] = BK_PLACES_DIR "/places.json";
    char at[BK_AT], base[PATH_MAX], *b = NULL;
    const char *name;
    struct stat st;
    int fd = -1, n = 0;
    if (!bk_id_valid(id)) return 0;
    if (view) {
        if (!bst_stat(view, rel, &st) && S_ISREG(st.st_mode) && st.st_size <= (off_t)SAID_MOST && (fd = memfd_create("places", MFD_CLOEXEC)) >= 0 && bst_read(view, rel, fd, no_tick, NULL)) { close(fd); fd = -1; }
    } else {
        int m = bk_open(machine, 0, at), d = m < 0 || pathf(base, sizeof base, "%s/%s", at, id) ? -1 : snap_parent(base, rel, &name);
        if (d >= 0) { fd = openat(d, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC); close(d); }
        if (m >= 0) close(m);
        if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > (off_t)SAID_MOST)) { close(fd); fd = -1; }
        if (fd >= 0 && key) {
            int open_ = memfd_create("places", MFD_CLOEXEC);
            if (open_ >= 0 && bkc_decrypt_fd(fd, open_, key, no_tick, NULL)) { close(open_); open_ = -1; }
            close(fd);
            fd = open_;
        }
    }
    if (fd >= 0 && !fstat(fd, &st) && st.st_size > 0 && st.st_size <= (off_t)SAID_MOST && (b = malloc((size_t)st.st_size))) {
        size_t got = 0;
        for (ssize_t k; got < (size_t)st.st_size && (k = pread(fd, b + got, (size_t)st.st_size - got, (off_t)got)) > 0;) got += (size_t)k;
        if (got == (size_t)st.st_size) n = bk_places_parse(b, got, bk_id_time(id), out, max);
    }
    free(b);
    if (fd >= 0) close(fd);
    return n;
}
int bk_places_keep(const BkRun *r, char (*out)[32], int max) {
    int n = 0;
    for (int i = 0; i < r->nsrcs && i < BK_PLACES && n < max; i++) if (r->places[i].state == BKS_LEFT) bk_place_rel(r->srcs[i].n, out[n++]);
    return n;
}

/* Is there anything in that folder? But for lost+found, and what a cut copy leaves. 1, 0, -1 it can't be read. It takes fd */
static int has_some(int fd) {
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    struct dirent *e = NULL;
    if (!d) { if (fd >= 0) close(fd); return -1; }
    errno = 0;
    while ((e = readdir(d)) && (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, "lost+found") || ends_with(e->d_name, ".bkpart~"))) errno = 0;
    int r = e ? 1 : errno ? -1 : 0;
    closedir(d);
    return r;
}

/* What the last backup that has each place says of it. Only asked when one isn't going to be copied. Before anything old is deleted */
static void places_last(Walk *w) {
    BkRun *r = w->r;
    char at[BK_AT];
    if (w->looked) return;
    w->looked = 1;
    BkSaid *said = calloc(BK_PLACES, sizeof *said);
    int fd = bk_open(r->machine, 0, at), nsaid = 0;
    for (int i = 0; i < r->nsrcs; i++) w->place[i].how = BKS_NONE;
    if (fd >= 0 && r->sealed) {
        const char *rels[BK_PLACES];
        int had[BK_PLACES] = { 0 };
        char last[BK_ID_LEN] = "";
        for (int i = 0; i < r->nsrcs; i++) rels[i] = w->place[i].rel;
        int known = bst_had(fd, r->sealed, rels, r->nsrcs, had, last);
        if (known > 0 && said) nsaid = bst_places_hint(r->sealed, last, said, BK_PLACES);
        for (int i = 0; i < r->nsrcs; i++) {
            const BkSaid *s = NULL;
            for (int k = 0; k < nsaid; k++) if (said[k].n == r->srcs[i].n) s = &said[k];
            w->place[i].had = had[i] > 0;
            w->place[i].some = had[i] == 1;
            /* had, and nothing noted down of since when: that index was made again from a backup, perhaps from another computer's, whose places are others */
            if (known < 0 || (had[i] && !s) || (s && s->state == BKS_LEFT)) w->place[i].how = BKS_LEFT;
            else if (had[i]) w->place[i].how = s->state == BKS_PART ? BKS_PART : BKS_KEPT;
            if (s && (had[i] || s->state == BKS_LEFT)) w->place[i].when = s->copied;
        }
    } else if (fd >= 0) {
        char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids), base[PATH_MAX];
        int n = ids ? with_next(ids, bk_list(at, ids, BK_MAX_SNAPS)) : 0, of = -1;
        for (int i = 0; i < r->nsrcs; i++) for (int k = n - 1; k >= 0; k--) {
            int d = pathf(base, sizeof base, "%s/%s", at, ids[k]) ? -1 : snap_dir(base, w->place[i].rel);
            if (d < 0) continue;
            snprintf(w->place[i].was, BK_ID_LEN, "%s", ids[k]);
            w->place[i].had = 1;
            w->place[i].some = has_some(d) != 0;
            w->place[i].how = BKS_KEPT;             /* one that says nothing: it isn't known since when */
            if (of != k && said) nsaid = bk_places_said(at, ids[k], r->key, NULL, said, BK_PLACES);
            of = k;
            for (int q = 0; q < nsaid; q++) if (said[q].n == r->srcs[i].n) {
                if (said[q].state == BKS_PART) w->place[i].how = BKS_PART;
                if (said[q].state != BKS_LEFT && said[q].state != BKS_NONE) w->place[i].when = said[q].copied;
            }
            break;
        }
        free(ids);
    }
    if (fd >= 0) close(fd);
    free(said);
}
/* That place isn't read (any more) in this run */
static void place_keep(Walk *w, int i, int why) {
    w->place[i].keep = 1;
    w->r->places[i].why = why;
    mark_all(w, w->place[i].rel, 1, -1, MARK_KEPT);
    places_last(w);
}
static void place_on(Walk *w, int i) {
    w->pl = &w->r->srcs[i];
    w->pi = i;
    w->cut = strlen(w->place[i].rel);
    w->lost = 0;
    w->home = w->home_dev;
    w->home_dev = w->pl->dev;
    snprintf(w->root, sizeof w->root, FD_PATH "%d", w->pl->fd);
}
static void place_off(Walk *w) { w->pl = NULL; w->home_dev = w->home; }

static int by_rel(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
/* The outside sources of this run: which of them are read, and which only go on with their last copy. -1: r->error */
static int places_ready(Walk *w) {
    BkRun *r = w->r;
    int n = r->srcs && r->nsrcs > 0 ? r->nsrcs : 0, nincl = r->incl && r->nincl > 0 ? r->nincl : 0, all = !w->marks;      /* ("" is the home, and no place) */
    r->nsrcs = n;
    w->keepv = calloc((size_t)(r->nkeep > 0 ? r->nkeep : 0) + (size_t)n + 1, sizeof *w->keepv);
    w->rels = calloc((size_t)nincl + (size_t)n + 1, sizeof *w->rels);
    if (!w->keepv || !w->rels) { lerr_set(r->error, sizeof r->error, "sys.outOfMemory", NULL); return -1; }
    for (int i = 0; i < nincl; i++) w->rels[w->nrels++] = r->incl[i];
    for (int i = 0; i < n; i++) {
        const BkSrc *s = &r->srcs[i];
        int bad = n > BK_PLACES || s->n < 1 || s->n > 100000000 || !s->name || !s->path || (s->file && (!bk_rel_valid(s->file) || !s->file[0] || strchr(s->file, '/')));
        for (int k = 0; k < i && !bad; k++) bad = r->srcs[k].n == s->n;
        if (bad) { lerr_set(r->error, sizeof r->error, "backup.badPath", NULL); return -1; }
        bk_place_rel(s->n, w->place[i].rel);
    }
    const char *order[BK_PLACES];
    for (int i = 0; i < n; i++) order[i] = w->place[i].rel;
    if (n) qsort(order, (size_t)n, sizeof *order, by_rel);
    for (int i = 0; i < n; i++) for (int k = 0; k < n; k++) if (order[i] == w->place[k].rel) w->order[i] = k;
    int empty[BK_PLACES] = { 0 };
    for (int i = 0; i < n; i++) {
        const char *rel = w->place[i].rel;
        r->places[i].state = BKS_OUT;
        if (!all && mark_find(w, rel, 0) < 0 && mark_find(w, rel, '/') < 0) continue;
        if (excluded(w, rel)) { mark_all(w, rel, 1, -1, MARK_OUT); continue; }
        w->place[i].in = 1;
        if (all || mark_find(w, rel, 0) < 0) w->rels[w->nrels++] = rel;         /* (the others are in incl) */
        if (r->srcs[i].carry) { place_keep(w, i, BKY_AWAY); continue; }
        place_on(w, i);
        char top[PATH_MAX];
        empty[i] = !r->srcs[i].file && !src_path(w, rel, top) && !has_some(open(top, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        int gone = !still_there(w);
        w->lost = 0;
        place_off(w);
        if (gone) { place_keep(w, i, BKY_LOST); empty[i] = 0; }
        else if (empty[i] && !r->srcs[i].empty) places_last(w);
        else empty[i] = 0;
    }
    for (int i = 0; i < n; i++) if (empty[i] && (w->place[i].some || w->place[i].how == BKS_LEFT)) place_keep(w, i, BKY_EMPTY);
    return 0;
}

/* What an interrupted run had of a place that was never whole: it stays where it is, but for what the person has left out since then */
static void part_stays(Walk *w, const char *rel, int depth) {
    LEVEL_BUF(p, 1);
    int fd = p && depth < MAX_DEPTH ? snap_dir(w->dst, rel) : -1;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); free(p); w->r->errors++; return; }
    for (struct dirent *e; !check(w) && (e = readdir(d));) {
        struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || pathf(p, PATH_MAX, "%s/%s", rel, e->d_name) || fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
        int was = w->in, dir = S_ISDIR(st.st_mode);
        if (ends_with(e->d_name, ".bkpart~") || !place_want(w, p, dir)) { drop(w, p); continue; }
        w->in = mark_way(w, p) == 2;
        if (dir) part_stays(w, p, depth + 1);
        else {
            uint64_t size = S_ISREG(st.st_mode) ? (uint64_t)st.st_size : 0;
            w->carried++;
            w->r->files++; w->r->linked++; w->r->bytes += size;
            w->r->total_files++; w->r->total_bytes += size;
        }
        w->in = was;
    }
    closedir(d);
    free(p);
}
/* Place i as its last copy has it. Never mixed with what an interrupted run had copied of it: that would be a folder that never was */
__attribute__((noinline)) static void place_kept(Walk *w, int i) {
    BkRun *r = w->r;
    BkPlace *p = &r->places[i];
    const char *rel = w->place[i].rel;
    uint64_t files = r->files, bytes = r->bytes, copied = r->copied, linked = r->linked, tf = r->total_files, tb = r->total_bytes, errors = r->errors;
    int was = w->in, q = 0;
    p->state = w->place[i].how;
    p->copied = w->place[i].how == BKS_PART ? 0 : w->place[i].when;
    w->in = mark_way(w, rel) == 2;
    w->carried = 0;
    w->whole = 2;
    if (w->bs) {
        int part = !w->place[i].had;
        if (p->state != BKS_LEFT) while ((q = bst_keep_top(w->bs, rel, part)) != 1 && more_room(w, q, ROOMY)) {}
        if (q == 1) while (more_room(w, part ? bst_keep_part(w->bs, rel, place_want, carry_did, w) : bst_keep_under(w->bs, rel, place_want, carry_did, w), ROOMY)) {}
        if (p->state == BKS_NONE && w->carried) p->state = BKS_PART;
    } else {
        LEVEL_BUF(b, 2);
        char *dst = b, *base = b ? b + PATH_MAX : NULL;
        struct stat st;
        int fd = !b || pathf(dst, PATH_MAX, "%s/%s", w->dst, rel) || !w->place[i].had || pathf(base, PATH_MAX, "%s/%s", w->at, w->place[i].was) ? -1 : snap_dir(base, rel);
        if (!b) r->errors++;
        else if (w->place[i].had) {
            int old = w->resumed;
            drop(w, rel);
            w->nolinks = 0;
            if (check(w)) {}
            else if (fd < 0 || fstat(fd, &st) || dir_there(w, dst)) { r->errors++; p->state = BKS_LEFT; }
            else {
                vm_carry(w, fd, dst, rel, 1);
                chmod(dst, (st.st_mode & 07777) | 0700);
                struct timespec ts[2] = { st.st_atim, st.st_mtim };
                utimensat(AT_FDCWD, dst, ts, AT_SYMLINK_NOFOLLOW);
            }
            if (w->nolinks && !w->stop) {
                /* a disk without links: the same again in each backup would fill it. Its last copy stays where it is (keeps) */
                w->resumed = 1;
                drop(w, rel);
                p->state = BKS_LEFT;
                r->files = files; r->bytes = bytes; r->copied = copied; r->linked = linked; r->total_files = tf; r->total_bytes = tb; r->errors = errors;
            }
            w->resumed = old;
        } else if (w->resumed && !lstat(dst, &st)) {
            if (S_ISDIR(st.st_mode)) part_stays(w, rel, 1);
            if (w->carried) p->state = BKS_PART; else drop(w, rel);
        }
        if (fd >= 0) close(fd);
        free(b);
    }
    w->whole = 0;
    w->in = was;
    p->files = r->files - files; p->bytes = r->bytes - bytes; p->errors = r->errors - errors;
}

/* a source that is a file: a folder of ours with only that file in it */
static void place_file(Walk *w, const char *rel) {
    static const struct stat ours = { .st_mode = S_IFDIR | 0700 };
    LEVEL_BUF(b, 2);
    char *dst = b, *p = b ? b + PATH_MAX : NULL, *name = (char *)(uintptr_t)w->pl->file;
    struct stat st;
    int was = w->in, old = w->resumed;
    if (!b || pathf(dst, PATH_MAX, "%s/%s", w->dst, rel) || pathf(p, PATH_MAX, "%s/%s", rel, name) || fstat(w->pl->fd, &st) || !S_ISREG(st.st_mode)) { w->r->errors++; free(b); return; }
    w->in = mark_way(w, rel) == 2;
    mark_here(w, rel);
    w->took = 1;
    if (!w->counting && w->bs) store_dir(w, rel, &ours);
    else if (!w->counting && dir_there(w, dst)) { w->r->errors++; goto out; }
    if (w->resumed && !w->counting && !w->bs) gone_since(w, rel, &name, 1, dst);
    if (excluded(w, p) || (w->r->hold && w->r->hold(w->r, p))) { if (!w->counting) w->r->skipped++; mark_all(w, p, 1, -1, MARK_OUT); if (!w->counting && !w->bs) drop(w, p); }
    else entry(w, p, 1);
    if (!w->counting && !w->bs && !pathf(dst, PATH_MAX, "%s/%s", w->dst, rel)) {
        struct timespec ts[2] = { { 0 }, { 0 } };
        utimensat(AT_FDCWD, dst, ts, AT_SYMLINK_NOFOLLOW);
    }
out:
    w->in = was;
    w->resumed = old;
    free(b);
}

static void place_walk(Walk *w, int i) {
    BkRun *r = w->r;
    BkPlace *p = &r->places[i];
    const char *rel = w->place[i].rel;
    uint64_t files = r->files, bytes = r->bytes, errors = r->errors, tf = r->total_files, tb = r->total_bytes;
    if (w->place[i].keep) { if (!w->counting) place_kept(w, i); return; }
    place_on(w, i);
    w->took = 0;
    if (!still_there(w)) {}
    else if (r->hold && r->hold(r, rel)) { if (!w->counting) r->skipped++; mark_all(w, rel, 1, -1, MARK_OUT); if (!w->counting && !w->bs) drop(w, rel); }
    else if (w->pl->file) place_file(w, rel);
    else entry(w, rel, 0);
    if (!w->stop && !w->fatal) still_there(w);
    place_off(w);
    if (w->stop || w->fatal || (w->redo && !w->lost)) return;
    if (w->lost) {
        /* what was read of it isn't it, nor are its errors ones of the backup */
        r->errors = errors;
        place_keep(w, i, BKY_LOST);
        if (w->counting) { r->total_files = tf; r->total_bytes = tb; w->lost = 0; }
        else { w->tot_files -= w->place[i].files; w->tot_bytes -= w->place[i].bytes; }        /* (w->lost: again()) */
        return;
    }
    if (w->counting) { w->place[i].files = r->total_files - tf; w->place[i].bytes = r->total_bytes - tb; return; }
    p->state = w->took ? BKS_COPIED : BKS_OUT;
    p->copied = w->took ? w->now : 0;
    p->files = r->files - files; p->bytes = r->bytes - bytes; p->errors = r->errors - errors;
}

/* .lordos-places/places.json. It isn't a file of the person's: not counted */
__attribute__((noinline)) static void places_told(Walk *w) {
    static const char rel[] = BK_PLACES_DIR "/places.json";
    BkRun *r = w->r;
    char *text = NULL, dst[PATH_MAX], tmp[PATH_MAX];
    int q = -1, nsaid = 0, nns = 0, ns[BK_PLACES], in = -1;
    BkSaid *said = calloc(BK_PLACES, sizeof *said);
    for (int i = 0; said && i < r->nsrcs; i++) {
        const BkPlace *p = &r->places[i];
        ns[nns++] = r->srcs[i].n;
        if (p->state == BKS_OUT) continue;
        BkSaid *s = &said[nsaid++];
        s->n = r->srcs[i].n;
        s->state = p->state;
        s->copied = p->copied;
        snprintf(s->name, sizeof s->name, "%s", r->srcs[i].name);
        snprintf(s->path, sizeof s->path, "%s", r->srcs[i].path);
    }
    size_t n = said && (text = bk_places_text(said, nsaid)) ? strlen(text) : 0;
    if (!n || (in = memfd_create("places", MFD_CLOEXEC)) < 0 || pwrite_all(in, text, n, 0)) { if (in >= 0) close(in); free(text); free(said); r->errors++; return; }
    if (w->bs) {
        /* the same text has the same date, and then nothing is written for it */
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)text[i]) * 16777619u;
        struct stat st = { .st_mode = S_IFREG | 0600, .st_size = (off_t)n, .st_mtim = { .tv_sec = (time_t)(h & 0x7fffffff) } };
        while ((q = bst_same(w->bs, rel, &st)) != 1 && more_room(w, q, ROOMY)) {}
        if (!q) while (more_room(w, q = bst_file(w->bs, rel, &st, in, NULL, NULL), ROOMY)) {}
        if (q == -1) r->errors++;
        else bst_say(w->bs, said, nsaid, ns, nns);
    } else if (!pathf(dst, sizeof dst, "%s/%s", w->dst, rel) && !pathf(tmp, sizeof tmp, "%s.bkpart~", dst)) {
        for (int turn = 0; turn < 2; turn++) {
            struct stat o;
            if (w->resumed) { unlink(tmp); if (!lstat(dst, &o) && S_ISDIR(o.st_mode)) rm_tree(dst); }
            int out = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
            q = out < 0 ? (no_room(errno) ? -2 : -1) : r->key ? (lseek(in, 0, SEEK_SET) ? -1 : bkc_encrypt_fd(in, out, r->key, no_tick, NULL)) : pwrite_all(out, text, n, 0);
            if (out >= 0 && close(out) && !q) q = -1;
            if (!q && rename(tmp, dst)) q = -1;
            if (q) unlink(tmp);
            if (q != -2 || turn || room_made(w, ROOMY + (r->min_free ? r->min_free : (512u << 20))) <= 0) break;
        }
        if (q == -2) { w->fatal = 1; lerr_set(r->error, sizeof r->error, "backup.noSpace", NULL); }
        else if (q) r->errors++;
    }
    close(in);
    free(text);
    free(said);
}

/* .lordos-places, where it sorts among the names of the home */
__attribute__((noinline)) static void places(Walk *w) {
    static const struct stat ours = { .st_mode = S_IFDIR | 0700 };
    BkRun *r = w->r;
    char dst[PATH_MAX], *names[BK_PLACES];
    int n = 0, old = w->resumed, was = w->in;
    if (!r->nsrcs || over(w)) return;
    for (int i = 0; i < r->nsrcs; i++) if (w->place[w->order[i]].in) names[n++] = strrchr(w->place[w->order[i]].rel, '/') + 1;
    w->in = !w->marks;                  /* a mark on the home isn't one on what is outside of it */
    if (!w->counting) {
        if (!n) { if (!w->bs) drop(w, BK_PLACES_DIR); w->in = was; return; }
        if (w->bs) store_dir(w, BK_PLACES_DIR, &ours);
        else if (pathf(dst, sizeof dst, "%s/" BK_PLACES_DIR, w->dst) || dir_there(w, dst)) { r->errors++; w->resumed = old; w->in = was; return; }
        else if (w->resumed) gone_since(w, BK_PLACES_DIR, names, (size_t)n, dst);          /* those that the job doesn't have any more */
    }
    for (int i = 0; i < r->nsrcs && !over(w); i++) if (w->place[w->order[i]].in) place_walk(w, w->order[i]);
    if (!w->counting && !over(w)) places_told(w);
    if (!w->counting && !w->bs && !pathf(dst, sizeof dst, "%s/" BK_PLACES_DIR, w->dst)) {
        struct timespec ts[2] = { { 0 }, { 0 } };
        utimensat(AT_FDCWD, dst, ts, AT_SYMLINK_NOFOLLOW);
    }
    w->resumed = old;
    w->in = was;
}
/* A place's disk went away in the pass that ends: what it counted is counted again. What it copied is there, and is found again */
static void again(Walk *w) {
    BkRun *r = w->r;
    r->files = r->bytes = r->linked = r->skipped = r->errors = 0;
    r->vm_busy = r->vm_left_out = r->safes_open = 0;
    r->vm_nnames = 0;
    r->vm_started = 0;
    r->total_files = w->tot_files;
    r->total_bytes = w->tot_bytes;
    for (int i = 0; i < w->nmarks; i++) if (w->marks[i].state == MARK_HERE) w->marks[i].state = MARK_COUNTED;
    w->lost = w->redo = 0;
}

/* One pass over the home, counting or copying */
static void pass(Walk *w, int counting) {
    w->counting = counting;
    phase(w, counting ? BKP_COUNT : BKP_COPY);
    w->in = !w->marks || mark_find(w, "", 0) >= 0;
    mark_here(w, "");
    walk(w, "", 0);
    w->counting = 0;
    if (!counting) return;
    w->r->errors = 0;                   /* what can't be read is told once, by the pass that copies */
    w->tot_files = w->r->total_files;
    w->tot_bytes = w->r->total_bytes;
}

static int mark_cmp(const void *a, const void *b) { return strcmp(((const Mark *)a)->rel, ((const Mark *)b)->rel); }

/* incl and skips into w. -1: r->error says why */
static int marks_read(Walk *w) {
    BkRun *r = w->r;
    int nincl = r->incl && r->nincl > 0 ? r->nincl : 0, nskips = r->skips && r->nskips > 0 ? r->nskips : 0;
    w->skip = calloc((size_t)nskips + 1, sizeof *w->skip);
    if (nincl) w->marks = calloc((size_t)nincl, sizeof *w->marks);
    if (!w->skip || (nincl && !w->marks)) { lerr_set(r->error, sizeof r->error, "sys.outOfMemory", NULL); return -1; }
    for (int i = -1; i < nskips; i++) {
        const char *p = i < 0 ? r->skip_real : r->skips[i];
        struct stat ss;
        if (p && p[0] && !stat(p, &ss)) w->skip[w->nskip++] = (Skip){ ss.st_dev, ss.st_ino };
    }
    for (int i = 0; i < nincl; i++) {
        /* one that can't be a path of the backup would never be met, and be told as missing: it is the caller's mistake */
        if (!r->incl[i] || !bk_rel_valid(r->incl[i])) { lerr_set(r->error, sizeof r->error, "backup.badPath", NULL); return -1; }
        w->marks[i].rel = r->incl[i];
    }
    if (!nincl) return 0;
    qsort(w->marks, (size_t)nincl, sizeof *w->marks, mark_cmp);
    for (int i = 0; i < nincl; i++)
        if (!w->nmarks || strcmp(w->marks[w->nmarks - 1].rel, w->marks[i].rel)) w->marks[w->nmarks++] = w->marks[i];
    return 0;
}

/* The marks the last pass didn't meet, in the order they were given. Added to those told before */
static void marks_missing(Walk *w) {
    BkRun *r = w->r;
    for (int i = 0; w->marks && i < r->nincl; i++) {
        int k = mark_find(w, r->incl[i], 0);
        if (k < 0 || w->marks[k].state == MARK_OUT || w->marks[k].state == MARK_HERE || w->marks[k].state == MARK_KEPT) continue;
        w->marks[k].state = MARK_OUT;                       /* told: given twice, it is still one */
        if (r->missing < BK_MISSING) vm_clean_name(r->incl[i], r->missing_names[r->missing], sizeof r->missing_names[0]);
        r->missing++;
    }
}

/* After the count: only the marks it met are looked for from here on, so that no folder is made that leads to nothing.
 * How many of what can be read are left */
static int marks_counted(Walk *w) {
    marks_missing(w);
    int n = 0, here = 0;
    for (int i = 0; i < w->nmarks; i++) {
        int state = w->marks[i].state;
        if (state == MARK_HERE) here++;
        if (state == MARK_HERE || state == MARK_KEPT) w->marks[n++] = (Mark){ w->marks[i].rel, state == MARK_HERE ? MARK_COUNTED : state };
    }
    w->nmarks = n;
    return here;
}
/* nothing could be read: is it that a disk isn't there? Then what each place is without this backup is told all the same */
static void nothing_read(Walk *w) {
    const char *code = "backup.sourceMissing";
    for (int i = 0; i < w->r->nsrcs; i++) if (w->place[i].in && w->place[i].keep) {
        code = "backup.placeAway";
        w->r->places[i].state = w->place[i].how;
        w->r->places[i].copied = w->place[i].how == BKS_PART ? 0 : w->place[i].when;
    }
    w->r->id[0] = 0;
    lerr_set(w->r->error, sizeof w->r->error, code, NULL);
}
/* A place's disk went away: is there anything else to read? If not, what was copied of it isn't touched: it is for the next run */
static int none_left(const Walk *w) {
    if (!w->marks) return 0;
    for (int i = 0; i < w->nmarks; i++) if (w->marks[i].state == MARK_HERE || w->marks[i].state == MARK_COUNTED) return 0;
    return 1;
}

static int snapshot(Walk *w, time_t now, char (*ids)[BK_ID_LEN]);
static int snapshot_store(Walk *w, time_t now);
int bk_snapshot(BkRun *r, time_t now) {
    r->files = r->bytes = r->copied = r->linked = r->copied_bytes = r->errors = r->skipped = 0;
    r->total_files = r->total_bytes = 0;
    r->vm_busy = r->vm_left_out = 0;
    r->vm_nnames = 0;
    r->vm_started = 0;
    r->safes_open = 0;
    r->missing = 0;
    memset(r->missing_names, 0, sizeof r->missing_names);
    memset(r->places, 0, sizeof r->places);
    r->error[0] = r->id[0] = 0;
    /* each run's own, on the heap: several go at once, on small stacks */
    Walk *w = calloc(1, sizeof *w);
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    int rc = -1;
    if (w && ids) {
        w->r = r;
        w->now = now;
        w->vm.lockfd = w->mfd = -1;
        BkGate was = bk_gate;               /* what is deleted on the way stops with it too */
        bk_gate.stop = walk_stop;
        bk_gate.sud = w;
        r->phase = BKP_START;
        rc = r->sealed ? snapshot_store(w, now) : snapshot(w, now, ids);
        bk_gate = was;
        if (w->mfd >= 0) close(w->mfd);
        free(w->skip);
        free(w->marks);
        free(w->keepv);
        free(w->rels);
        for (int i = 0; i < w->nstarted; i++) free(w->started[i]);
    } else lerr_set(r->error, sizeof r->error, "sys.outOfMemory", NULL);
    free(w);
    free(ids);
    return rc;
}
/* Everything written since fd was opened is on the disk (all: of the whole file system, else the folder's own names). -1 with errno when it
 * says it isn't; a file system that can't tell isn't a failure */
static int flushed(int fd, int all) {
    int r;
    while ((r = all ? syncfs(fd) : fsync(fd)) && errno == EINTR) {}
    return r && (errno == EIO || errno == ENOSPC || errno == EDQUOT) ? -1 : 0;
}

/* the newest folder that a LordOS from before 0.8.10.6 left to go on from */
static void resume_name(const char *at, char *out, size_t n) {
    DIR *d = opendir(at);
    for (struct dirent *e; d && (e = readdir(d));) if (!strncmp(e->d_name, ".resume-", 8) && strcmp(e->d_name, out) > 0) snprintf(out, n, "%s", e->d_name);
    if (d) closedir(d);
}

static int snapshot(Walk *w, time_t now, char (*ids)[BK_ID_LEN]) {
    BkRun *r = w->r;
    struct stat hs;
    if (pathf(w->src, sizeof w->src, "%s", r->home) || lstat(w->src, &hs) || !S_ISDIR(hs.st_mode)) {
        lerr_set(r->error, sizeof r->error, "backup.sourceUnreadable", NULL);
        return -1;
    }
    w->home_dev = hs.st_dev;
    if (marks_read(w) || places_ready(w)) return -1;
    if (w->marks) {
        /* before anything is written or deleted there: without a single mark there is nothing to do */
        pass(w, 1);
        if (w->stop) return 1;
        if (!marks_counted(w)) { nothing_read(w); return -1; }
    }
    if ((w->mfd = bk_open(r->machine, 1, w->at)) < 0) {
        if (errno == ELOOP) lerr_set(r->error, sizeof r->error, "backup.folderIsLink", NULL);
        else lerr_set(r->error, sizeof r->error, "backup.createFailed", "path", r->machine, "errno", lerr_errno(errno), NULL);
        return -1;
    }
    if (bk_lock(w->mfd)) { lerr_set(r->error, sizeof r->error, "backup.destBusy", NULL); return -1; }

    /* the last word on writing in the clear, whatever the caller believes */
    uint8_t salt[BKC_SALT], chk[16], mine[16];
    int info = bkc_info_read(w->at, salt, chk);
    if (r->key) bkc_check(r->key, mine);
    const char *no = info < 0 || (info > 0 && r->key) ? "backup.encUnreadable" : !info && (!r->key || memcmp(mine, chk, sizeof mine)) ? "backup.locked" : NULL;
    if (no) { lerr_set(r->error, sizeof r->error, no, NULL); return -1; }

    int n = with_next(ids, bk_list(w->at, ids, BK_MAX_SNAPS));
    w->ids = ids;
    w->nids = n;
    bk_id_make(now, r->id);
    if (n && strcmp(r->id, ids[n - 1]) <= 0) bk_id_after(ids[n - 1], r->id);   /* always later than the previous one */
    if (!bk_id_valid(r->id)) { lerr_set(r->error, sizeof r->error, "backup.snapshotFailed", "errno", lerr_errno(ERANGE), NULL); r->id[0] = 0; return -1; }    /* the clock is at no date that has a name */
    if (n) pathf(w->link2, sizeof w->link2, "%s/%s", w->at, ids[n - 1]);

    /* what was left there: this run goes on in the newest interrupted one. The rest only gets another name, and goes after the copy (prune) */
    char part[256] = "", p[PATH_MAX], q[PATH_MAX];
    for (int turn = 0; turn < 2; turn++) {
        DIR *d = opendir(w->at);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            int run = !strncmp(e->d_name, ".inprogress-", 12) && bk_id_valid(e->d_name + 12);
            if ((!run && strncmp(e->d_name, ".resume-", 8)) || pathf(p, sizeof p, "%s/%s", w->at, e->d_name)) continue;
            if (!real_dir(p)) { unlink(p); continue; }          /* a link: what it leads to isn't ours */
            if (!turn) { if (run && strcmp(e->d_name, part) > 0) snprintf(part, sizeof part, "%s", e->d_name); }     /* (.resume-…: a LordOS from before made them) */
            else if (strcmp(e->d_name, part) && !pathf(q, sizeof q, "%s/.deleting-%s", w->at, e->d_name + 1)) rename(p, q);
        }
        if (d) closedir(d);
        if (!turn && !part[0]) resume_name(w->at, part, sizeof part);
    }
    if (pathf(w->dst, sizeof w->dst, "%s/.inprogress-%s", w->at, r->id)) { lerr_set(r->error, sizeof r->error, "backup.destUnwritable", "errno", lerr_errno(ENAMETOOLONG), NULL); return -1; }
    if (part[0] && !pathf(p, sizeof p, "%s/%s", w->at, part) && real_dir(p) && (!strcmp(p, w->dst) || !rename(p, w->dst)) && !chmod(w->dst, 0700)) {
        w->resumed = 1;
        snprintf(w->link1, sizeof w->link1, "%s", w->dst);
    }

    /* minimum free space before starting */
    uint64_t min_free = r->min_free ? r->min_free : (512u << 20);
    if (free_bytes(w->at) < min_free) room_made(w, min_free);

    /* count (for progress) */
    if (!w->marks) pass(w, 1);
    if (w->stop) return 1;

    if (!w->resumed && mkdir(w->dst, 0700)) {
        lerr_set(r->error, sizeof r->error, "backup.destUnwritable", "errno", lerr_errno(errno), NULL);
        return -1;
    }
    for (pass(w, 0); (w->lost || w->redo) && !w->stop && !w->fatal; pass(w, 0)) {
        /* a disk went away: once more, over what there is already, and that place's last copy instead. Or a machine was started: the same, with its disks */
        if (w->lost && none_left(w)) { nothing_read(w); return -1; }
        again(w);
        w->resumed = 1;
        snprintf(w->link1, sizeof w->link1, "%s", w->dst);
    }
    if (w->fatal) {
        /* left half done, to resume when there is space */
        return -1;
    }
    if (w->stop) return 1;
    if (w->marks) {                     /* gone since the count */
        int here = 0;
        for (int i = 0; i < w->nmarks; i++) here += w->marks[i].state == MARK_HERE;
        marks_missing(w);
        if (!here) {
            nothing_read(w);
            if (lerr_has(r->error, "backup.sourceMissing")) rm_tree(w->dst);      /* (else what was copied before its disk went away is for the next run) */
            return -1;
        }
    }
    chmod(w->dst, (hs.st_mode & 07777) | 0700);
    char final[PATH_MAX];
    if (phase(w, BKP_SAVE)) return 1;       /* the last chance: from here on it is all there, and it takes what the disk takes */
    if (flushed(w->mfd, 1)) {
        /* something of it didn't reach the disk, and nobody knows what: not a backup, nor something to link the next one from */
        lerr_set(r->error, sizeof r->error, "backup.snapshotFailed", "errno", lerr_errno(errno), NULL);
        if (!pathf(final, sizeof final, "%s/.deleting-%s", w->at, r->id) && !rename(w->dst, final)) rm_tree(final); else rm_tree(w->dst);
        r->id[0] = 0;
        return -1;
    }
    if (pathf(final, sizeof final, "%s/%s", w->at, r->id) || rename(w->dst, final)) {
        lerr_set(r->error, sizeof r->error, "backup.snapshotFailed", "errno", lerr_errno(errno), NULL);
        return -1;
    }
    if (flushed(w->mfd, 0)) {           /* its name may not be on the disk: the old ones stay */
        lerr_set(r->error, sizeof r->error, "backup.snapshotFailed", "errno", lerr_errno(errno), NULL);
        return -1;
    }
    if (!r->thin_later) { phase(w, BKP_CLEAN); bk_thin(w->at, now, 0, w->keepv, keeps(w), r->keep_id); }
    return 0;
}

/* The same into a store: the counts, the marks, the lock and the thinning as above */
static int snapshot_store(Walk *w, time_t now) {
    BkRun *r = w->r;
    struct stat hs;
    char last[BK_ID_LEN];
    int known;
    if (pathf(w->src, sizeof w->src, "%s", r->home) || lstat(w->src, &hs) || !S_ISDIR(hs.st_mode)) { lerr_set(r->error, sizeof r->error, "backup.sourceUnreadable", NULL); return -1; }
    w->home_dev = hs.st_dev;
    if (marks_read(w) || places_ready(w)) return -1;
    if (w->marks) {
        pass(w, 1);
        if (w->stop) return 1;
        if (!marks_counted(w)) { nothing_read(w); return -1; }
    }
    if ((w->mfd = bk_open(r->machine, 1, w->at)) < 0) {
        if (errno == ELOOP) lerr_set(r->error, sizeof r->error, "backup.folderIsLink", NULL);
        else lerr_set(r->error, sizeof r->error, "backup.createFailed", "path", r->machine, "errno", lerr_errno(errno), NULL);
        return -1;
    }
    if (bk_lock(w->mfd)) { lerr_set(r->error, sizeof r->error, "backup.destBusy", NULL); return -1; }
    bk_id_make(now, r->id);
    uint64_t wrote = 0;
    if (bst_last_id(w->mfd, last) && strcmp(r->id, last) <= 0) bk_id_after(last, r->id);
    if (!bk_id_valid(r->id)) { lerr_set(r->error, sizeof r->error, "backup.snapshotFailed", "errno", lerr_errno(ERANGE), NULL); r->id[0] = 0; return -1; }
    uint64_t min_free = r->min_free ? r->min_free : (512u << 20);
    if (free_bytes(w->at) < min_free) { phase(w, BKP_CLEAN); bst_thin(w->mfd, r->sealed, now, min_free, w->keepv, keeps(w), r->keep_id); }
    if (!(w->bs = bst_begin(w->mfd, r->sealed, r->id, now, w->rels, w->nrels, &known, r->error, sizeof r->error))) return -1;
    int rc = 0;
    if (!known && r->all_again && r->all_again(r)) { lerr_set(r->error, sizeof r->error, "backup.openFirst", NULL); rc = -1; }
    if (!rc && !w->marks) pass(w, 1);
    if (!rc && !w->stop) pass(w, 0);
    while (!rc && (w->lost || w->redo) && !w->stop && !w->fatal) {           /* as in snapshot() */
        if (w->lost && none_left(w)) { nothing_read(w); rc = -1; break; }
        again(w);
        wrote += bst_wrote(w->bs);
        bst_stop(w->bs);
        if (!(w->bs = bst_begin(w->mfd, r->sealed, r->id, now, w->rels, w->nrels, &known, r->error, sizeof r->error))) return -1;
        pass(w, 0);
    }
    if (!rc && !w->fatal && !w->stop && w->marks) {
        int here = 0;
        for (int i = 0; i < w->nmarks; i++) here += w->marks[i].state == MARK_HERE;
        marks_missing(w);
        if (!here) { nothing_read(w); rc = -1; }
    }
    r->copied_bytes = wrote + bst_wrote(w->bs);
    if (!rc && !w->fatal) phase(w, BKP_SAVE); else r->phase = BKP_SAVE;       /* also what is whole of an interrupted one is saved */
    if (rc || w->fatal || w->stop) { bst_stop(w->bs); return rc || w->fatal ? -1 : 1; }
    if (bst_finish(w->bs, r->files, r->bytes, r->error, sizeof r->error)) { r->id[0] = 0; return -1; }
    if (!r->thin_later) { phase(w, BKP_CLEAN); bst_thin(w->mfd, r->sealed, now, 0, w->keepv, keeps(w), r->keep_id); }
    return 0;
}

/* ---- restore ---- */

typedef struct {
    BkRestore *o;
    const char *suffix;
    int replace;
    struct BkLinks *links;                      /* of an encrypted backup: only listed (link_listed) */
    char snapreal[PATH_MAX];
} Rest;

/* a file's path in the backup, for the answer: clean, and cut between two characters */
static void name_empty(Rest *x, const char *src) {
    if (x->o->empty < BK_NAMED) {
        size_t n = strlen(x->snapreal);
        vm_clean_name(under(src, x->snapreal) && src[n] ? src + n + 1 : src, x->o->names[x->o->empty], sizeof x->o->names[0]);
    }
    x->o->empty++;
}

#define RECOVERED "LordOS-Recovered-"

/* A new name in the home that nobody could know before: <what><backup>-16 random digits<end> */
static int new_name(char *out, size_t n, const char *what, const char *id, const char *end) {
    uint8_t r[8];
    if (bkc_random(r, sizeof r)) return -1;
    return pathf(out, n, "%s%s-%02x%02x%02x%02x%02x%02x%02x%02x%s", what, id, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], end);
}

/* Links of an encrypted backup are not restored: they aren't encrypted, so nothing says who made them, and what a link does depends
 * on everything around it. They are written in a list that the person can read (LordOS-Links-….txt in the home, 0600): one per
 * line, its place and where it leads, with clean names. The list is made with the first one. */
struct BkLinks { FILE *f; int bad; char id[BK_ID_LEN]; };
static void link_listed(Rest *x, const char *src, const char *to) {
    struct BkLinks *l = x->links;
    x->o->links++;
    if (!l->f && !l->bad) {
        char name[96];
        int home = open(fsops_home(), O_RDONLY | O_DIRECTORY | O_CLOEXEC), fd = -1;
        if (home >= 0 && !new_name(name, sizeof name, "LordOS-Links-", l->id, ".txt"))
            fd = openat(home, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (home >= 0) close(home);
        l->f = fd >= 0 ? fdopen(fd, "w") : NULL;
        if (!l->f && fd >= 0) close(fd);
        l->bad = !l->f || pathf(x->o->links_file, sizeof x->o->links_file, "%s/%s", fsops_home(), name);
    }
    if (!l->f) return;
    char *a = malloc(PATH_MAX * 2);
    if (!a) { l->bad = 1; return; }
    vm_clean_name(src + strlen(x->snapreal) + 1, a, PATH_MAX);
    vm_clean_name(to, a + PATH_MAX, PATH_MAX);
    if (fprintf(l->f, "%s -> %s\n", a, a + PATH_MAX) < 0) l->bad = 1;
    free(a);
}
/* a list that isn't whole is an error: it is all there is of those links */
static void links_done(struct BkLinks *l, BkRestore *o) {
    if (l->f && fclose(l->f)) l->bad = 1;
    if (l->bad) o->errors++;
    l->f = NULL;
}

static int rcancel(Rest *x) { return cancelled(x->o->cancel); }

/* May dst be written? Its (resolved) folder must be inside the lord.fs roots and the final name
 * must not fall inside a protected folder. */
static int writable_target(const char *dst) {
    char parent[PATH_MAX], real[PATH_MAX], full[PATH_MAX + 256];
    if (pathf(parent, sizeof parent, "%s", dst)) return 0;
    char *slash = strrchr(parent, '/');
    if (!slash || slash == parent) return 0;
    *slash = 0;
    if (!realpath(parent, real) || !fsops_allowed(real)) return 0;
    if (pathf(full, sizeof full, "%s/%s", real, slash + 1)) return 0;
    return !fsops_protected(full) && !fsops_protected(real);
}

/* "photo.jpg" + " (restored)" → "photo (restored).jpg", and if that exists "photo (restored) 2.jpg" */
static int alt_name(const char *dst, const char *suffix, char *out, size_t n) {
    const char *slash = strrchr(dst, '/');
    const char *name = slash ? slash + 1 : dst;
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) dot = name + strlen(name);
    for (int k = 1; k < 1000; k++) {
        char num[16] = "";
        if (k > 1) snprintf(num, sizeof num, " %d", k);
        if (pathf(out, n, "%.*s%s%s%s", (int)(dot - dst), dst, suffix, num, dot)) return -1;
        struct stat st;
        if (lstat(out, &st) && errno == ENOENT) return 0;
    }
    return -1;
}

static int rest_tick(void *ud, size_t n) {
    Rest *x = ud;
    x->o->bytes += n;
    return rcancel(x);
}
static int rest_part(void *ud, uint64_t all, uint64_t data) { (void)data; return rest_tick(ud, (size_t)all); }

/* An open safe's file is never replaced: what is written to the safe afterwards would go to a file without a name */
static int in_use_now(const char *dst) {
    char parent[PATH_MAX], real[PATH_MAX], full[PATH_MAX + NAME_MAX + 2];
    if (pathf(parent, sizeof parent, "%s", dst)) return 1;
    char *slash = strrchr(parent, '/');
    if (!slash || slash == parent) return 1;
    *slash = 0;
    if (!realpath(parent, real) || pathf(full, sizeof full, "%s/%s", real, slash + 1)) return 1;
    return fsops_in_use(full);
}

/* *beside: an open safe was there by the time the copy was done, so the copy went next to it */
static int restore_file(Rest *x, const char *src, const char *dst, const struct stat *st, int *beside) {
    char tmp[PATH_MAX];
    BkView *v = x->o->view;
    if (pathf(tmp, sizeof tmp, "%s.bkpart~", dst)) return -1;
    int in = v ? -1 : open(src, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (in < 0 && !v) return -1;
    int out = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW | O_EXCL | O_CLOEXEC, 0600);
    if (out < 0 && errno == EEXIST) { unlink(tmp); out = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW | O_EXCL | O_CLOEXEC, 0600); }
    if (out < 0) { if (in >= 0) close(in); return -1; }
    int r = 0, holes = 0;
    if (v) {
        if ((r = bst_read(v, src, out, rest_tick, x)) == -3) lerr_set(x->o->error, sizeof x->o->error, "backup.verifyFailed", NULL);
    } else if (x->o->key) {
        r = bkc_decrypt_fd(in, out, x->o->key, rest_tick, x);        /* 64 KiB of zeros comes back as a hole */
        if (r == -3) {                      /* the real key and nothing else: what it doesn't open isn't restored, whatever else would */
            int empty = 0;
            uint64_t was = x->o->bytes;
            if (lseek(in, 0, SEEK_SET) || lseek(out, 0, SEEK_SET) || ftruncate(out, 0) || bkc_rescue_fd(in, out, x->o->key, rest_tick, x, &empty)) empty = 0;
            x->o->bytes = was;              /* read only to say what it is: r stays -3, and this copy is thrown away */
            if (empty) name_empty(x, src);
            lerr_set(x->o->error, sizeof x->o->error, empty ? "backup.unprotectedFile" : "backup.verifyFailed", NULL);
        }
    } else r = sparse_copy(in, out, rest_part, x, &holes);
    if (r == -2) lerr_set(x->o->error, sizeof x->o->error, "backup.noSpace", NULL);
    if (r < 0) r = -1;
    fchmod(out, st->st_mode & 07777);
    struct timespec ts[2] = { st->st_atim, st->st_mtim };
    futimens(out, ts);
    /* its final name only once it is on the disk: after a power cut, one with its size and date but not all its data would be
     * taken for a restored one. Small files without holes don't have that problem (their size comes with their data) */
    struct stat o;
    if (!r && (fstat(out, &o) || o.st_size >= BIG || lseek(out, 0, SEEK_HOLE) < o.st_size) && fsync(out)) r = -1;
    if (in >= 0) close(in);
    if (close(out) && !r) r = -1;
    char alt[PATH_MAX];
    if (!r && !lstat(dst, &o) && in_use_now(dst)) {
        if (alt_name(dst, x->suffix, alt, sizeof alt)) r = -1;
        else { dst = alt; *beside = 1; }
    }
    if (r || rename(tmp, dst)) { unlink(tmp); return r ? r : -1; }
    return 0;
}

/* the names in the folder src of the backup. NULL with n 0: none, or an error (counted) */
typedef struct { char **v; size_t n, cap; int bad; } Names;
static int name_add(void *ud, const char *name, const struct stat *st) {
    Names *k = ud;
    (void)st;
    if (k->n == k->cap) {
        size_t nc = k->cap ? k->cap * 2 : 64;
        char **nn = realloc(k->v, nc * sizeof *nn);
        if (!nn) return k->bad = 1;
        k->v = nn;
        k->cap = nc;
    }
    if (!(k->v[k->n] = strdup(name))) return k->bad = 1;
    k->n++;
    return 0;
}
static Names names_in(Rest *x, const char *src) {
    Names k = { 0 };
    if (x->o->view) { if (bst_under(x->o->view, src, name_add, &k)) k.bad = 1; }
    else {
        DIR *d = opendir(src);
        struct dirent *e;
        if (!d) k.bad = 1;
        while (d && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && name_add(&k, e->d_name, NULL)) break;
        if (d) closedir(d);
    }
    if (k.bad) x->o->errors++;
    return k;
}

static void restore_entry_at(Rest *x, const char *src, const char *dst, int depth, char *buf);
static void restore_entry(Rest *x, const char *src, const char *dst, int depth) {
    if (rcancel(x) || depth > MAX_DEPTH) return;
    LEVEL_BUF(buf, 5);
    if (!buf) { x->o->errors++; return; }
    restore_entry_at(x, src, dst, depth, buf);
    free(buf);
}
static void restore_entry_at(Rest *x, const char *src, const char *dst, int depth, char *buf) {
    char *target = buf, *s2 = buf + PATH_MAX, *d2 = buf + 2 * PATH_MAX, *l = buf + 3 * PATH_MAX, *tmp = buf + 4 * PATH_MAX;
    struct stat st, cur;
    BkView *v = x->o->view;
    if (v ? bst_stat(v, src, &st) : lstat(src, &st)) { x->o->errors++; return; }
    if (!v && x->o->key && S_ISLNK(st.st_mode)) {             /* never made; the ones the person still has aren't news */
        ssize_t k = readlink(src, l, PATH_MAX - 1), h = readlink(dst, tmp, PATH_MAX - 1);
        l[k > 0 ? k : 0] = 0;
        if (k > 0 && k == h && !memcmp(l, tmp, (size_t)k)) x->o->skipped++;
        else link_listed(x, src, l);
        return;
    }
    if (!writable_target(dst)) { x->o->skipped++; return; }
    int exists = lstat(dst, &cur) == 0;
    snprintf(target, PATH_MAX, "%s", dst);

    if (S_ISDIR(st.st_mode)) {
        if (exists && !S_ISDIR(cur.st_mode)) {
            if (x->replace && !in_use_now(dst)) { if (unlink(dst)) { x->o->errors++; return; } x->o->replaced++; exists = 0; }
            else if (alt_name(dst, x->suffix, target, PATH_MAX)) { x->o->errors++; return; }
            else { x->o->kept_both++; exists = 0; }
        }
        if (!exists && mkdir(target, 0700)) { x->o->errors++; return; }
        Names k = names_in(x, src);
        for (size_t i = 0; i < k.n; i++) {
            if (!pathf(s2, PATH_MAX, "%s/%s", src, k.v[i]) && !pathf(d2, PATH_MAX, "%s/%s", target, k.v[i]))
                restore_entry(x, s2, d2, depth + 1);
            free(k.v[i]);
        }
        free(k.v);
        if (!exists) {
            chmod(target, (st.st_mode & 07777) | 0700);
            struct timespec ts[2] = { st.st_atim, st.st_mtim };
            utimensat(AT_FDCWD, target, ts, AT_SYMLINK_NOFOLLOW);
        }
        return;
    }
    if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode)) { x->o->skipped++; return; }
    if (exists) {
        uint64_t plain = (uint64_t)st.st_size;
        if (!v && x->o->key && S_ISREG(st.st_mode) && bkc_plain_size((uint64_t)st.st_size, &plain)) plain = UINT64_MAX;
        if (S_ISREG(st.st_mode) && S_ISREG(cur.st_mode) && (uint64_t)cur.st_size == plain && cur.st_mtim.tv_sec == st.st_mtim.tv_sec) {
            x->o->skipped++;                    /* identical: nothing to do */
            return;
        }
        if (S_ISDIR(cur.st_mode) || !x->replace || in_use_now(dst)) {
            if (alt_name(dst, x->suffix, target, PATH_MAX)) { x->o->errors++; return; }
            x->o->kept_both++;
        } else x->o->replaced++;
    }
    int r, beside = 0, over = exists && !strcmp(target, dst);
    if (S_ISREG(st.st_mode)) {
        r = restore_file(x, src, target, &st, &beside);
        if (beside) { x->o->kept_both++; if (over) x->o->replaced--; }
    }
    else {
        ssize_t k = v ? bst_readlink(v, src, l, PATH_MAX - 1) : readlink(src, l, PATH_MAX - 1);
        r = -1;
        if (k >= 0 && !pathf(tmp, PATH_MAX, "%s.bkpart~", target)) {
            l[k] = 0;
            unlink(tmp);
            r = symlink(l, tmp) || rename(tmp, target) ? -1 : 0;   /* rename replaces the link, it does not follow it */
            if (r) unlink(tmp);
        }
    }
    if (r < 0) {
        x->o->errors++;
        if (beside) x->o->kept_both--; else if (exists) { if (over) x->o->replaced--; else x->o->kept_both--; }     /* nothing was put there after all */
    } else if (r == 0) x->o->files++;
}

static int restore_one(const char *machine, const char *id, const char *rel, const char *base, int replace, const char *suffix, BkRestore *out);
/* What is under the folder src of the backup, into the folder dst that is there. leave: a name that isn't */
static void restore_under(Rest *x, const char *src, const char *dst, const char *leave) {
    Names k = names_in(x, src);
    char s2[PATH_MAX], d2[PATH_MAX];
    for (size_t i = 0; i < k.n; i++) {
        if (!rcancel(x) && !(leave && !strcmp(k.v[i], leave)) && !pathf(s2, sizeof s2, "%s%s%s", src, src[0] ? "/" : "", k.v[i]) && !pathf(d2, sizeof d2, "%s/%s", dst, k.v[i])) restore_entry(x, s2, d2, 0);
        free(k.v[i]);
    }
    free(k.v);
}
/* The one thing src into breal/rel. Makes the missing folders up to it, never through links to forbidden places */
static int restore_to(Rest *x, const char *src, const char *breal, const char *rel) {
    BkRestore *out = x->o;
    char cur[PATH_MAX], tmp[PATH_MAX], dst[PATH_MAX];
    snprintf(cur, sizeof cur, "%s", breal);
    snprintf(tmp, sizeof tmp, "%s", rel);
    char *save = NULL, *tok = strtok_r(tmp, "/", &save);
    while (tok) {
        char *next = strtok_r(NULL, "/", &save);
        if (!next) break;
        char p[PATH_MAX];
        if (pathf(p, sizeof p, "%s/%s", cur, tok)) return -1;
        struct stat st;
        if (lstat(p, &st) && mkdir(p, 0700)) { lerr_set(out->error, sizeof out->error, "backup.createFailed", "path", p, "errno", lerr_errno(errno), NULL); return -1; }
        char pr[PATH_MAX];
        if (!realpath(p, pr) || !fsops_allowed(pr) || fsops_protected(pr)) { lerr_set(out->error, sizeof out->error, "backup.destNotAllowed", NULL); return -1; }
        snprintf(cur, sizeof cur, "%s", pr);
        tok = next;
    }
    if (!tok || pathf(dst, sizeof dst, "%s/%s", cur, tok)) return -1;
    restore_entry(x, src, dst, 0);
    return 0;
}
/* said to be done: on the disk */
static void restored(BkRestore *out, const char *dir) {
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) { if (flushed(fd, 1)) out->errors++; close(fd); }
}
static int one_name(const char *s) { return s[0] && bk_rel_valid(s) && !strchr(s, '/'); }
/* Place n of the backup, or sub in it, to where this computer's settings say (to), and never to where the disk does. snap: x->snapreal, or "" with a view */
__attribute__((noinline)) static int restore_place(Rest *x, const char *snap, int n, const char *sub) {
    BkRestore *out = x->o;
    const BkPlaceTo *t = NULL;
    char rel[32], real[PATH_MAX], src[PATH_MAX], up[PATH_MAX], as[PATH_MAX];
    struct stat st;
    for (int i = 0; i < out->nto; i++) if (out->to[i].n == n) t = &out->to[i];
    if (!t || !t->base) { lerr_set(out->error, sizeof out->error, "backup.placeAway", NULL); return -1; }
    bk_place_rel(n, rel);
    if ((t->file && (!one_name(t->file) || (sub[0] && strcmp(sub, t->file)))) || (t->as && !t->file && !one_name(t->as))) { lerr_set(out->error, sizeof out->error, "backup.badPath", NULL); return -1; }
    if (t->file) sub = t->file;
    int bad = pathf(src, sizeof src, "%s%s%s%s%s", snap, snap[0] ? "/" : "", rel, sub[0] ? "/" : "", sub);
    if (!bad) {
        /* its own folder, and each one down to what is asked for, is a folder of the backup and not a link in one */
        if (out->view) bad = bst_stat(out->view, rel, &st) || !S_ISDIR(st.st_mode) || (sub[0] && bst_stat(out->view, src, &st));
        else {
            snprintf(up, sizeof up, "%s%s%s", rel, sub[0] ? "/" : "", sub);
            if (sub[0]) *strrchr(up, '/') = 0;
            int d = snap_dir(snap, up);
            bad = d < 0 || (sub[0] && lstat(src, &st));
            if (d >= 0) close(d);
        }
        if (!bad && t->file) bad = !S_ISREG(st.st_mode);
    }
    if (bad) { lerr_set(out->error, sizeof out->error, "backup.badPath", NULL); return -1; }
    if (!realpath(t->base, real) || !fsops_allowed(real) || fsops_protected(real) || (t->ino && (stat(real, &st) || st.st_ino != t->ino || st.st_dev != t->dev))) {
        lerr_set(out->error, sizeof out->error, "backup.destNotAllowed", NULL);
        return -1;
    }
    uint64_t was = out->files;
    int r = 0;
    if (t->as && !t->file) {            /* (as restore_to: one more folder) */
        if (pathf(as, sizeof as, "%s/%s", real, t->as)) return -1;
        if (lstat(as, &st) && mkdir(as, 0700)) { lerr_set(out->error, sizeof out->error, "backup.createFailed", "path", as, "errno", lerr_errno(errno), NULL); return -1; }
        if (!realpath(as, up) || !fsops_allowed(up) || fsops_protected(up)) { lerr_set(out->error, sizeof out->error, "backup.destNotAllowed", NULL); return -1; }
        snprintf(real, sizeof real, "%s", up);
    }
    if (sub[0]) r = restore_to(x, src, real, sub); else restore_under(x, src, real, NULL);
    if (out->files > was) restored(out, real);
    return r;
}
static int by_n(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
/* restoring everything: each place that there is and that has where to go. The others in left */
__attribute__((noinline)) static void restore_places(Rest *x, const char *snap) {
    BkRestore *out = x->o;
    char dir[PATH_MAX];
    const char *sub;
    int v[BK_PLACES], n = 0;
    struct stat st;
    if (pathf(dir, sizeof dir, "%s%s" BK_PLACES_DIR, snap, snap[0] ? "/" : "") || (out->view ? bst_stat(out->view, dir, &st) : lstat(dir, &st)) || !S_ISDIR(st.st_mode)) return;
    Names k = names_in(x, dir);
    for (size_t i = 0; i < k.n; i++) {
        char rel[NAME_MAX + sizeof BK_PLACES_DIR + 2];
        int p = pathf(rel, sizeof rel, BK_PLACES_DIR "/%s", k.v[i]) ? -1 : place_of(rel, &sub);
        if (p > 0 && n < BK_PLACES) v[n++] = p;
        free(k.v[i]);
    }
    free(k.v);
    qsort(v, (size_t)n, sizeof *v, by_n);
    for (int i = 0; i < n && !rcancel(x); i++) {
        char was[sizeof out->error];
        memcpy(was, out->error, sizeof was);
        if (restore_place(x, snap, v[i], "")) { out->left[out->nleft++] = v[i]; memcpy(out->error, was, sizeof was); }
    }
}
int bk_restore(const char *machine, const char *id, const char *rel, const char *base,
               int replace, const char *suffix, BkRestore *out) {
    char at[BK_AT] = "";
    int fd = out->view ? -1 : bk_open(machine, 0, at), r = restore_one(at, id, rel, base, replace, suffix, out);     /* (without it: no such backup) */
    if (fd >= 0) close(fd);
    return r;
}
static int restore_one(const char *machine, const char *id, const char *rel, const char *base, int replace, const char *suffix, BkRestore *out) {
    out->files = out->bytes = out->kept_both = out->replaced = out->skipped = out->errors = out->empty = out->links = 0;
    out->links_file[0] = 0;
    out->error[0] = 0;
    out->nleft = 0;
    const char *sub = "";
    int place = bk_rel_valid(rel) ? place_of(rel, &sub) : 0;
    if (!bk_id_valid(id) || !bk_rel_valid(rel) || place < 0) { lerr_set(out->error, sizeof out->error, "backup.badPath", NULL); return -1; }
    size_t sl = strlen(suffix);
    if (!sl || sl > 64 || strchr(suffix, '/')) { lerr_set(out->error, sizeof out->error, "backup.badSuffix", NULL); return -1; }
    for (const char *p = suffix; *p; p++) if ((unsigned char)*p < 0x20) { lerr_set(out->error, sizeof out->error, "backup.badSuffix", NULL); return -1; }
    struct BkLinks mine = { 0 };
    snprintf(mine.id, sizeof mine.id, "%s", id);
    Rest x = { .o = out, .suffix = suffix, .replace = replace, .links = out->list ? out->list : &mine };
    char snap[PATH_MAX], src[PATH_MAX], breal[PATH_MAX];
    if (out->view) snprintf(src, sizeof src, "%s", rel);
    else if (!machine[0] || pathf(snap, sizeof snap, "%s/%s", machine, id) || !real_dir(snap) || !realpath(snap, x.snapreal)) {
        lerr_set(out->error, sizeof out->error, "backup.noSuchBackup", "id", id, NULL);
        return -1;
    } else if (pathf(src, sizeof src, "%s%s%s", x.snapreal, rel[0] ? "/" : "", rel)) return -1;
    if (place) {
        int r = restore_place(&x, x.snapreal, place, sub);
        if (!out->list) links_done(&mine, out);
        return r ? r : rcancel(&x);
    }
    /* no links along the path inside the snapshot: the resolved folder must stay inside */
    if (rel[0] && !out->view) {
        char parent[PATH_MAX], preal[PATH_MAX];
        snprintf(parent, sizeof parent, "%s", src);
        *strrchr(parent, '/') = 0;
        if (!realpath(parent, preal) || !under(preal, x.snapreal)) { lerr_set(out->error, sizeof out->error, "backup.badPath", NULL); return -1; }
    }
    if (!realpath(base, breal) || !fsops_allowed(breal)) { lerr_set(out->error, sizeof out->error, "backup.destNotAllowed", NULL); return -1; }
    if (!rel[0]) {
        restore_under(&x, src, breal, BK_PLACES_DIR);           /* everything: the snapshot's contents, inside base */
        restore_places(&x, x.snapreal);
    } else if (restore_to(&x, src, breal, rel)) return -1;
    if (!out->list) links_done(&mine, out);
    if (out->files) restored(out, breal);
    if (rcancel(&x)) return 1;
    return 0;
}

/* ---- the files that only the empty key opens, apart (engine.h) ---- */

/* a name that nobody acts on by itself */
static int quiet_name(const char *raw, char *out, size_t n) {
    char in[NAME_MAX + 1];
    vm_clean_name(raw, in, sizeof in);          /* a direction mark can make a launcher look like a photo */
    if (!in[0]) snprintf(in, sizeof in, "_");
    static const char *const ends[] = { ".desktop", ".directory", ".lordvm", ".lordgroup", ".lpk", ".deb", ".safe", ".appimage", NULL };
    size_t k = strlen(in);
    int loud = 0;
    for (int i = 0; ends[i]; i++) if (k >= strlen(ends[i]) && !strcasecmp(in + k - strlen(ends[i]), ends[i])) loud = 1;
    int r = snprintf(out, n, "%s%s%s", in[0] == '.' ? "_" : "", in, loud ? ".recovered" : "");
    return r < 0 || (size_t)r >= n || (size_t)r > NAME_MAX ? -1 : 0;
}

typedef struct { Rest x; const char *id; char home[PATH_MAX], root[PATH_MAX]; int made; } Recover;

/* the folders from the root down to the one that holds dst, all of them this one's own */
static int recover_dirs(Recover *c, const char *dst) {
    if (!c->made) {
        /* a name that nobody could know before, so that nothing leads here already; and never what is there */
        char name[96];
        if (new_name(name, sizeof name, RECOVERED, c->id, "")) return -1;
        int home = open(c->home, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int bad = home < 0 || mkdirat(home, name, 0700) || pathf(c->root, sizeof c->root, "%s/%s", c->home, name);
        if (home >= 0) close(home);
        if (bad) return -1;
        c->made = 1;
    }
    char p[PATH_MAX];
    if (pathf(p, sizeof p, "%s/%s", c->root, dst)) return -1;
    for (char *s = p + strlen(c->root) + 1; (s = strchr(s, '/')); s++) {
        *s = 0;
        struct stat st;
        if (mkdir(p, 0700) && (errno != EEXIST || lstat(p, &st) || !S_ISDIR(st.st_mode))) return -1;
        *s = '/';
    }
    return 0;
}

static void recover_file(Recover *c, const char *src, const char *dst) {
    BkRestore *o = c->x.o;
    struct stat st;
    int in = open(src, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC), empty = 0;
    if (in < 0 || fstat(in, &st) || !S_ISREG(st.st_mode)) { if (in >= 0) close(in); o->errors++; return; }
    if (bkc_probe_fd(in, (uint64_t)st.st_size, o->key) != BKC_EMPTY) { close(in); return; }
    char p[PATH_MAX], q[PATH_MAX];
    int out = -1;
    if (!recover_dirs(c, dst) && !pathf(p, sizeof p, "%s/%s", c->root, dst)) {
        snprintf(q, sizeof q, "%s", p);
        for (int i = 2; (out = open(q, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)) < 0 && errno == EEXIST && i < 100; i++)
            if (pathf(q, sizeof q, "%s (%d)", p, i)) break;
    }
    int r = out < 0 ? -1 : bkc_rescue_fd(in, out, o->key, rest_tick, &c->x, &empty);
    if (r == -2) lerr_set(o->error, sizeof o->error, "backup.noSpace", NULL);
    if (r == -3) lerr_set(o->error, sizeof o->error, "backup.verifyFailed", NULL);
    if (!r && !empty) r = -1;
    if (out >= 0) {
        struct timespec ts[2] = { st.st_atim, st.st_mtim };
        futimens(out, ts);
        if (close(out) && !r) r = -1;
        if (r) unlink(q);
    }
    close(in);
    if (!r) o->files++;
    else if (r < 0) o->errors++;
}

static void recover_tree(Recover *c, const char *src, const char *dst, int depth) {
    struct stat st;
    if (rcancel(&c->x) || depth > MAX_DEPTH || lstat(src, &st)) return;
    if (S_ISREG(st.st_mode)) { recover_file(c, src, dst); return; }
    if (!S_ISDIR(st.st_mode)) return;
    char *s2 = malloc(PATH_MAX * 2), *d2 = s2 ? s2 + PATH_MAX : NULL, nm[NAME_MAX + 32];
    DIR *d = s2 ? opendir(src) : NULL;
    if (!d) { free(s2); c->x.o->errors++; return; }
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (quiet_name(e->d_name, nm, sizeof nm) || pathf(s2, PATH_MAX, "%s/%s", src, e->d_name) || pathf(d2, PATH_MAX, "%s%s%s", dst, dst[0] ? "/" : "", nm)) {
            c->x.o->errors++;
            continue;
        }
        recover_tree(c, s2, d2, depth + 1);
    }
    closedir(d);
    free(s2);
}

static int recover(const char *machine, const char *id, const char *const *rels, int n, const char *home, BkRestore *out, char *folder, size_t fn);
int bk_recover(const char *machine, const char *id, const char *const *rels, int n, const char *home, BkRestore *out,
               char *folder, size_t fn) {
    char at[BK_AT];
    int fd = bk_open(machine, 0, at), r = recover(at, id, rels, n, home, out, folder, fn);
    if (fd >= 0) close(fd);
    return r;
}
static int recover(const char *machine, const char *id, const char *const *rels, int n, const char *home, BkRestore *out, char *folder, size_t fn) {
    out->files = out->bytes = out->kept_both = out->replaced = out->skipped = out->errors = out->empty = out->links = 0;
    out->links_file[0] = 0;
    out->error[0] = 0;
    folder[0] = 0;
    char snap[PATH_MAX], hreal[PATH_MAX];
    if (!bk_id_valid(id) || !bk_restore_list_valid(rels, n)) { lerr_set(out->error, sizeof out->error, "backup.badPath", NULL); return -1; }
    if (!out->key) { lerr_set(out->error, sizeof out->error, "backup.notEncrypted", NULL); return -1; }
    Recover *c = calloc(1, sizeof *c);
    if (!c) return -1;
    c->x.o = out;
    c->id = id;
    int r = -1;
    if (!machine[0] || pathf(snap, sizeof snap, "%s/%s", machine, id) || !real_dir(snap) || !realpath(snap, c->x.snapreal)) lerr_set(out->error, sizeof out->error, "backup.noSuchBackup", "id", id, NULL);
    else if (!realpath(home, hreal) || !fsops_allowed(hreal) || pathf(c->home, sizeof c->home, "%s", hreal)) lerr_set(out->error, sizeof out->error, "backup.destNotAllowed", NULL);
    else r = 0;
    for (int i = 0; !r && i < n && !rcancel(&c->x); i++) {
        char src[PATH_MAX], real[PATH_MAX], dst[PATH_MAX] = "", words[PATH_MAX], nm[NAME_MAX + 32];
        if (pathf(src, sizeof src, "%s%s%s", c->x.snapreal, rels[i][0] ? "/" : "", rels[i]) || !realpath(src, real) || strcmp(src, real)) {
            lerr_set(out->error, sizeof out->error, "backup.badPath", NULL);      /* through a link, or not there */
            out->errors++;
            continue;
        }
        snprintf(words, sizeof words, "%s", rels[i]);
        size_t o = 0;
        int bad = 0;
        for (char *save = NULL, *t = strtok_r(words, "/", &save); t && !bad; t = strtok_r(NULL, "/", &save)) {
            bad = quiet_name(t, nm, sizeof nm) || o + strlen(nm) + 2 > sizeof dst;
            if (!bad) o += (size_t)snprintf(dst + o, sizeof dst - o, "%s%s", o ? "/" : "", nm);
        }
        if (bad) out->errors++;
        else recover_tree(c, src, dst, 0);
    }
    if (c->made) {
        int fd = open(c->root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0) { if (flushed(fd, 1)) out->errors++; close(fd); }
        if (!out->files) rm_tree(c->root); else snprintf(folder, fn, "%s", c->root);
    }
    if (!r && rcancel(&c->x)) r = 1;
    free(c);
    return r;
}

/* ---- are they encrypted as they should be? ---- */

typedef struct { dev_t dev; ino_t ino; int what; } Seen;
typedef struct { Seen *v; size_t n, cap; } SeenSet;
static Seen *seen_at(SeenSet *s, dev_t dev, ino_t ino) {
    size_t i = ((size_t)ino * 0x9e3779b97f4a7c15ull ^ (size_t)dev) & (s->cap - 1);
    while (s->v[i].what && (s->v[i].ino != ino || s->v[i].dev != dev)) i = (i + 1) & (s->cap - 1);
    return &s->v[i];
}
static Seen *seen_get(SeenSet *s, dev_t dev, ino_t ino) {
    if ((s->n + 1) * 2 > s->cap) {
        SeenSet t = { calloc(s->cap ? s->cap * 2 : 4096, sizeof(Seen)), s->n, s->cap ? s->cap * 2 : 4096 };
        if (!t.v) return NULL;
        for (size_t i = 0; i < s->cap; i++) if (s->v[i].what) *seen_at(&t, s->v[i].dev, s->v[i].ino) = s->v[i];
        free(s->v);
        *s = t;
    }
    return seen_at(s, dev, ino);
}
static int wrong_cmp(const void *a, const void *b) {
    const struct { dev_t dev; ino_t ino; } *x = a, *y = b;
    return x->dev != y->dev ? (x->dev < y->dev ? -1 : 1) : x->ino != y->ino ? (x->ino < y->ino ? -1 : 1) : 0;
}
int bk_check_wrong(const BkCheck *c, dev_t dev, ino_t ino) {
    struct { dev_t dev; ino_t ino; } k = { dev, ino };
    return c->nwrong && bsearch(&k, c->wrong, c->nwrong, sizeof *c->wrong, wrong_cmp) != NULL;
}
void bk_check_free(BkCheck *c) { free(c->backups); free(c->wrong); c->backups = NULL; c->wrong = NULL; c->nbackups = 0; c->nwrong = 0; }

static int check_tree(BkCheck *c, SeenSet *s, const char *dir, BkCheckOne *one) {
    char *roots[] = { (char *)dir, NULL };
    FTS *f = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if (!f) return -1;
    int r = 0;
    for (FTSENT *e; !r && (e = fts_read(f));) {
        if (e->fts_info == FTS_DNR || e->fts_info == FTS_ERR || (e->fts_info == FTS_NS && e->fts_errno != ENOENT)) c->errors++;
        if (e->fts_info != FTS_F || !S_ISREG(e->fts_statp->st_mode)) continue;
        if (c->between && c->between()) { r = 1; break; }
        Seen *q = seen_get(s, e->fts_statp->st_dev, e->fts_statp->st_ino);
        if (!q) { r = -1; break; }
        if (!q->what) {
            struct stat st;
            int fd = open(e->fts_accpath, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
            int what = fd < 0 || fstat(fd, &st) ? BKC_IO : bkc_probe_fd(fd, (uint64_t)st.st_size, c->key);
            if (fd >= 0) { posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); close(fd); }
            if (fd < 0 && errno == ENOENT) continue;            /* that backup is being deleted */
            *q = (Seen){ e->fts_statp->st_dev, e->fts_statp->st_ino, what + 1 };
            s->n++;
            c->files++;
            if (what == BKC_CLEAR) c->clear++;
            else if (what == BKC_EMPTY) c->empty++;
            else if (what == BKC_UNKNOWN) c->unknown++;
            else if (what == BKC_IO) c->errors++;
        }
        if (q->what - 1 == BKC_CLEAR) one->clear++;
        else if (q->what - 1 == BKC_EMPTY) one->empty++;
        else if (q->what - 1 == BKC_UNKNOWN) one->unknown++;
    }
    fts_close(f);
    return r;
}

static int check_all(BkCheck *c, const char *machine);
int bk_check(BkCheck *c) {
    char at[BK_AT];
    int fd = bk_open(c->machine, 0, at), r = check_all(c, at);      /* (without it there is nothing to look at) */
    if (fd >= 0) close(fd);
    return r;
}
static int check_all(BkCheck *c, const char *machine) {
    c->files = c->clear = c->empty = c->unknown = c->errors = 0;
    c->backups = NULL; c->wrong = NULL; c->nbackups = 0; c->nwrong = 0;
    snprintf(c->through, sizeof c->through, "%s", c->after ? c->after : "");
    SeenSet s = { 0 };
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids), p[PATH_MAX];
    int r = ids ? 0 : -1;
    /* the interrupted ones first, then the backups, and the ones made meanwhile */
    DIR *d = r ? NULL : machine[0] ? opendir(machine) : NULL;
    for (struct dirent *e; d && !r && (e = readdir(d));) {
        BkCheckOne none = { .id = "" };
        if ((!strncmp(e->d_name, ".inprogress-", 12) || !strncmp(e->d_name, ".resume-", 8)) && !pathf(p, sizeof p, "%s/%s", machine, e->d_name) && real_dir(p))
            r = check_tree(c, &s, p, &none);
    }
    if (d) closedir(d);
    for (int more = 1; !r && more;) {
        more = 0;
        int n = machine[0] ? bk_list(machine, ids, BK_MAX_SNAPS) : 0;
        for (int i = 0; !r && i < n; i++) {
            if (strcmp(ids[i], c->through) <= 0) continue;
            BkCheckOne one = { .id = "" };
            memcpy(one.id, ids[i], BK_ID_LEN);
            if (pathf(p, sizeof p, "%s/%s", machine, ids[i])) continue;
            r = check_tree(c, &s, p, &one);
            if (r) break;
            memcpy(c->through, ids[i], BK_ID_LEN);
            more = 1;
            if (!one.clear && !one.empty && !one.unknown) continue;
            BkCheckOne *nb = realloc(c->backups, (size_t)(c->nbackups + 1) * sizeof *nb);
            if (!nb) { r = -1; break; }
            c->backups = nb;
            c->backups[c->nbackups++] = one;
        }
    }
    size_t bad = 0;
    for (size_t i = 0; i < s.cap; i++) if (s.v[i].what - 1 == BKC_CLEAR || s.v[i].what - 1 == BKC_EMPTY || s.v[i].what - 1 == BKC_UNKNOWN) bad++;
    if (r >= 0 && bad && !(c->wrong = malloc(bad * sizeof *c->wrong))) r = -1;
    for (size_t i = 0; c->wrong && i < s.cap; i++) {
        int w = s.v[i].what - 1;
        if (w == BKC_CLEAR || w == BKC_EMPTY || w == BKC_UNKNOWN) { c->wrong[c->nwrong].dev = s.v[i].dev; c->wrong[c->nwrong++].ino = s.v[i].ino; }
    }
    if (c->nwrong) qsort(c->wrong, c->nwrong, sizeof *c->wrong, wrong_cmp);
    free(s.v);
    free(ids);
    return r;
}

int bk_restore_list_valid(const char *const *rels, int n) {
    if (!rels || n < 1 || n > BK_RESTORE_MAX) return 0;
    for (int i = 0; i < n; i++) {
        if (!rels[i] || !bk_rel_valid(rels[i])) return 0;
        if (!rels[i][0] && n > 1) return 0;     /* everything: only on its own */
    }
    return 1;
}

/* is a equal to b or inside the folder b? ("Docs/a.txt" in "Docs", never "Docs2/x" in "Docs") */
static int rel_within(const char *a, const char *b) {
    size_t k = strlen(b);
    return !strncmp(a, b, k) && (a[k] == 0 || a[k] == '/');
}

int bk_restore_list(const char *machine, const char *id, const char *const *rels, int n, const char *base, int replace,
                    const char *suffix, BkRestore *out, BkItem *items, void (*step)(void *ud, int i), void *ud) {
    out->files = out->bytes = out->kept_both = out->replaced = out->skipped = out->errors = out->empty = out->links = 0;
    out->links_file[0] = 0;
    out->error[0] = 0;
    out->nleft = 0;
    if (!bk_restore_list_valid(rels, n) || !items) { lerr_set(out->error, sizeof out->error, "backup.badPath", NULL); return -1; }
    for (int i = 0; i < n; i++) {
        memset(&items[i], 0, sizeof items[i]);
        items[i].r = 1;
        for (int k = 0; k < n; k++)             /* inside another listed item (the first of two equal ones stays) */
            if (k != i && rel_within(rels[i], rels[k]) && (strcmp(rels[i], rels[k]) || k < i)) { items[i].r = BK_ITEM_COVERED; break; }
    }
    struct BkLinks list = { 0 };           /* one for all of them */
    snprintf(list.id, sizeof list.id, "%s", bk_id_valid(id) ? id : "");
    int stopped = 0;
    for (int i = 0; i < n; i++) {
        if (items[i].r == BK_ITEM_COVERED) continue;
        if (cancelled(out->cancel)) { stopped = 1; break; }
        if (step) step(ud, i);
        BkRestore one = { .cancel = out->cancel, .key = out->key, .view = out->view, .list = &list, .to = out->to, .nto = out->nto };
        int r = bk_restore(machine, id, rels[i], base, replace, suffix, &one);
        BkItem *it = &items[i];
        it->r = r > 0 ? 1 : r < 0 || one.errors ? -1 : 0;
        it->files = one.files; it->kept_both = one.kept_both; it->replaced = one.replaced;
        it->skipped = one.skipped; it->errors = one.errors;
        snprintf(it->error, sizeof it->error, "%s", one.error);
        for (uint64_t k = 0; k < one.empty && k < BK_NAMED && out->empty + k < BK_NAMED; k++) memcpy(out->names[out->empty + k], one.names[k], sizeof out->names[0]);
        out->empty += one.empty;
        out->links += one.links;
        for (int k = 0; k < one.nleft && out->nleft < BK_PLACES; k++) out->left[out->nleft++] = one.left[k];
        if (one.links_file[0]) memcpy(out->links_file, one.links_file, sizeof out->links_file);
        out->files += one.files; out->bytes += one.bytes; out->kept_both += one.kept_both;
        out->replaced += one.replaced; out->skipped += one.skipped; out->errors += one.errors + (r < 0 ? 1 : 0);
        if (!out->error[0] && one.error[0]) snprintf(out->error, sizeof out->error, "%s", one.error);
        if (r > 0) { stopped = 1; break; }
    }
    links_done(&list, out);
    return stopped;
}
