/* safecopy.c — see safecopy.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safecopy.h"
#include "safelist.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#define DEPTH 200
#define PIECE (1u << 20)

/* a file with more than one name: where it was copied first */
typedef struct Link { struct Link *next; ino_t ino; char *path; } Link;
typedef struct {
    SafeCopy *c;
    dev_t dev;
    int to;                             /* the top folder of the new one */
    Link *link[1024];
    uint8_t *a, *b;
    char path[PATH_MAX];                /* of what is being looked at, from the top */
    char t[PATH_MAX], u[PATH_MAX];      /* what a link says. Here and not in item(): it calls itself for each folder, up to DEPTH times, on a thread with 512 KB of stack */
} Walk;

static int fails(Walk *w, int code, int e) {
    if (!w->c->err) { w->c->err = e ? e : EIO; snprintf(w->c->where, sizeof w->c->where, "%.511s", w->path[0] ? w->path + 1 : ""); }
    return code;
}
static int stop(const Walk *w) { return w->c->stop && __atomic_load_n(w->c->stop, __ATOMIC_ACQUIRE); }
static void step(Walk *w, uint64_t n) { if (w->c->step && n) w->c->step(w->c->ud, n); }

static int left_out(const Walk *w, const char *name, const struct stat *st) {
    if (S_ISSOCK(st->st_mode)) return 1;
    return !w->path[0] && S_ISDIR(st->st_mode) && (!strcmp(name, SAFELIST_SEEN) || (!strcmp(name, "lost+found") && st->st_uid == 0));
}

static Link **slot(Walk *w, ino_t ino) { Link **l = &w->link[ino % 1024]; while (*l && (*l)->ino != ino) l = &(*l)->next; return l; }
static int remember(Walk *w, ino_t ino) {
    Link *n = malloc(sizeof *n);
    if (!n || !(n->path = strdup(w->path + 1))) { free(n); return -1; }
    n->ino = ino;
    n->next = w->link[ino % 1024];
    w->link[ino % 1024] = n;
    return 0;
}

/* ---- marks and access lists ---- */

static int ours(const char *n) { return !strncmp(n, "user.", 5) || !strcmp(n, "system.posix_acl_access") || !strcmp(n, "system.posix_acl_default"); }
/* the names it has, one after another with their ends; how many bytes, or -1. *out is freed by the caller */
static ssize_t names(int fd, char **out) {
    *out = NULL;
    for (int i = 0; i < 5; i++) {
        ssize_t n = flistxattr(fd, NULL, 0);
        if (n <= 0) return n < 0 && errno == ENOTSUP ? 0 : n;
        char *b = realloc(*out, (size_t)n + 1);
        if (!b) return -1;
        *out = b;
        n = flistxattr(fd, b, (size_t)n);
        if (n >= 0) { b[n] = 0; return n; }
        if (errno != ERANGE) return -1;
    }
    return -1;
}
static int marks_to(int from, int to, int compare) {
    char *l, *m, v[4096], x[4096];
    ssize_t n = names(from, &l), k = 0;
    int r = n < 0 ? -1 : 0, a = 0, b = 0;
    char *big = malloc(65536 * 2);
    if (!big) r = -1;
    for (char *p = l; !r && p < l + n; p += strlen(p) + 1) {
        if (!ours(p)) continue;
        a++;
        char *q = v;
        ssize_t s = fgetxattr(from, p, v, sizeof v);
        if (s < 0 && errno == ERANGE) s = fgetxattr(from, p, q = big, 65536);
        if (s < 0) r = -1;
        else if (!compare) r = fsetxattr(to, p, q, (size_t)s, 0) ? -1 : 0;
        else {
            char *y = q == v ? x : big + 65536;
            ssize_t t = fgetxattr(to, p, y, q == v ? sizeof x : 65536);
            if (t != s || memcmp(q, y, (size_t)s)) r = 1;
        }
    }
    if (!r && compare) {
        k = names(to, &m);
        for (char *p = m; k > 0 && p < m + k; p += strlen(p) + 1) b += ours(p);
        r = k < 0 ? -1 : a != b;
        free(m);
    }
    free(l);
    free(big);
    return r;
}

/* ---- one file ---- */

static int copy_file(Walk *w, int in, int out, const struct stat *st) {
    off_t at = 0, end = st->st_size;
    while (at < end) {
        off_t d = lseek(in, at, SEEK_DATA), h;
        if (d < 0) { if (errno == ENXIO) break; d = at; h = end; }
        else if ((h = lseek(in, d, SEEK_HOLE)) < 0) h = end;
        for (at = d; at < h;) {
            if (stop(w)) return SAFECOPY_STOPPED;
            ssize_t n = pread(in, w->a, h - at < PIECE ? (size_t)(h - at) : PIECE, at);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return fails(w, SAFECOPY_READ, n ? errno : EIO);       /* shorter than it said */
            for (ssize_t o = 0; o < n;) {
                ssize_t k = pwrite(out, w->a + o, (size_t)(n - o), at + o);
                if (k < 0 && errno == EINTR) continue;
                if (k <= 0) return fails(w, SAFECOPY_WRITE, k ? errno : EIO);
                o += k;
            }
            at += n;
            step(w, (uint64_t)n);
        }
    }
    return ftruncate(out, end) ? fails(w, SAFECOPY_WRITE, errno) : 0;
}

static int same_file(Walk *w, int a, int b, const struct stat *st) {
    posix_fadvise(b, 0, 0, POSIX_FADV_DONTNEED);
    for (off_t at = 0; at < st->st_size;) {
        if (stop(w)) return SAFECOPY_STOPPED;
        size_t want = st->st_size - at < PIECE ? (size_t)(st->st_size - at) : PIECE;
        for (int k = 0; k < 2; k++) for (size_t o = 0; o < want;) {
            ssize_t n = pread(k ? b : a, (k ? w->b : w->a) + o, want - o, at + (off_t)o);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return k ? fails(w, SAFECOPY_DIFFERS, n ? errno : 0) : fails(w, SAFECOPY_READ, n ? errno : EIO);
            o += (size_t)n;
        }
        if (memcmp(w->a, w->b, want)) return fails(w, SAFECOPY_DIFFERS, 0);
        at += (off_t)want;
        step(w, want);
    }
    return 0;
}

/* ---- the walk: what 0 count, 1 copy, 2 compare. a: the folder it is read from; b: the other ---- */

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
/* its names, sorted; how many, or -1 */
static int list(int dir, char ***out) {
    char **l = NULL;
    int n = 0, cap = 0, fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); *out = NULL; return -1; }
    struct dirent *e;
    int bad = 0;
    while (!bad && (errno = 0, e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (n == cap) { char **x = realloc(l, (size_t)(cap = cap ? cap * 2 : 64) * sizeof *l); if (!x) { bad = 1; break; } l = x; }
        if (!(l[n] = strdup(e->d_name))) bad = 1; else n++;
    }
    if (!e && errno) bad = 1;
    closedir(d);
    if (bad) { while (n) free(l[--n]); free(l); *out = NULL; return -1; }
    if (n) qsort(l, (size_t)n, sizeof *l, by_name);
    *out = l;
    return n;
}

static int same_stat(const struct stat *a, const struct stat *b) {
    return a->st_mode == b->st_mode && (S_ISDIR(a->st_mode) || (a->st_size == b->st_size && a->st_nlink == b->st_nlink)) && a->st_mtim.tv_sec == b->st_mtim.tv_sec && a->st_mtim.tv_nsec == b->st_mtim.tv_nsec;
}

static int walk(Walk *w, int a, int b, int what, int depth);
static int item(Walk *w, int a, int b, const char *name, const struct stat *st, int what, int depth) {
    SafeCopy *c = w->c;
    struct stat o;
    c->items++;
    if (st->st_dev != w->dev) return fails(w, SAFECOPY_KIND, EXDEV);
    if (what == 2 && (fstatat(b, name, &o, AT_SYMLINK_NOFOLLOW) || !same_stat(st, &o))) return fails(w, SAFECOPY_DIFFERS, 0);
    const struct timespec times[2] = { st->st_atim, st->st_mtim };
    if (S_ISLNK(st->st_mode)) {
        char *const t = w->t, *const u = w->u;
        ssize_t n = readlinkat(a, name, t, PATH_MAX - 1);
        if (n < 0) return fails(w, SAFECOPY_READ, errno);
        t[n] = 0;
        if (what == 1) return symlinkat(t, b, name) || utimensat(b, name, times, AT_SYMLINK_NOFOLLOW) ? fails(w, SAFECOPY_WRITE, errno) : 0;
        if (what == 2) { ssize_t k = readlinkat(b, name, u, PATH_MAX - 1); return k != n || memcmp(t, u, (size_t)n) ? fails(w, SAFECOPY_DIFFERS, 0) : 0; }
        return 0;
    }
    if (S_ISFIFO(st->st_mode)) return what != 1 ? 0 : mkfifoat(b, name, 0600) || fchmodat(b, name, st->st_mode & 07777, 0) || utimensat(b, name, times, AT_SYMLINK_NOFOLLOW) ? fails(w, SAFECOPY_WRITE, errno) : 0;
    const int dir = S_ISDIR(st->st_mode);
    if (!dir && !S_ISREG(st->st_mode)) return fails(w, SAFECOPY_KIND, ENODEV);
    if (dir && depth >= DEPTH) return fails(w, SAFECOPY_KIND, ELOOP);
    /* another name of one that was copied already */
    if (!dir && st->st_nlink > 1) {
        Link **l = slot(w, st->st_ino);
        if (*l) {
            if (what == 1) return linkat(w->to, (*l)->path, b, name, 0) ? fails(w, SAFECOPY_WRITE, errno) : 0;
            struct stat first;
            if (what == 2) return fstatat(w->to, (*l)->path, &first, AT_SYMLINK_NOFOLLOW) || first.st_ino != o.st_ino ? fails(w, SAFECOPY_DIFFERS, 0) : 0;
            return 0;
        }
        if (remember(w, st->st_ino)) return fails(w, SAFECOPY_READ, ENOMEM);
    }
    if (!dir) c->bytes += (uint64_t)st->st_size;
    if (!dir && !what) return 0;
    int in = openat(a, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | (dir ? O_DIRECTORY : 0)), out = -1, r = 0;
    struct stat now;
    if (in < 0 || fstat(in, &now) || now.st_ino != st->st_ino) { r = fails(w, SAFECOPY_READ, in < 0 ? errno : ESTALE); goto done; }
    if (what == 1) {
        if (dir) { if (mkdirat(b, name, 0700)) { r = fails(w, SAFECOPY_WRITE, errno); goto done; } out = openat(b, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); }
        else out = openat(b, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (out < 0) { r = fails(w, SAFECOPY_WRITE, errno); goto done; }
    } else if (what == 2 && (out = openat(b, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | (dir ? O_DIRECTORY : 0))) < 0) { r = fails(w, SAFECOPY_DIFFERS, errno); goto done; }
    r = dir ? walk(w, in, out, what, depth + 1) : what == 1 ? copy_file(w, in, out, st) : same_file(w, in, out, st);
    if (r || !what) goto done;
    int m = marks_to(in, out, what == 2);
    if (m) { r = fails(w, what == 2 && m == 1 ? SAFECOPY_DIFFERS : what == 1 ? SAFECOPY_WRITE : SAFECOPY_READ, m == 1 ? 0 : errno); goto done; }
    /* last: writing in it changes its time, and it may not be writable */
    if (what == 1 && (fchmod(out, st->st_mode & 07777) || futimens(out, times))) r = fails(w, SAFECOPY_WRITE, errno);
done:
    if (in >= 0) close(in);
    if (out >= 0 && close(out) && what == 1 && !r) r = fails(w, SAFECOPY_WRITE, errno);
    return r;
}

static int walk(Walk *w, int a, int b, int what, int depth) {
    char **l, **m = NULL;
    int n = list(a, &l), k = 0, r = n < 0 ? fails(w, SAFECOPY_READ, errno) : 0, kept = 0;
    const size_t pl = strlen(w->path);
    for (int i = 0; i < n && !r; i++) {
        struct stat st;
        if (stop(w)) { r = SAFECOPY_STOPPED; break; }
        if (fstatat(a, l[i], &st, AT_SYMLINK_NOFOLLOW)) { r = fails(w, SAFECOPY_READ, errno); break; }
        if (left_out(w, l[i], &st)) continue;
        kept++;
        if ((size_t)snprintf(w->path + pl, sizeof w->path - pl, "/%s", l[i]) >= sizeof w->path - pl) { w->path[pl] = 0; r = fails(w, SAFECOPY_KIND, ENAMETOOLONG); break; }
        r = item(w, a, b, l[i], &st, what, depth);
        w->path[pl] = 0;
    }
    /* and nothing more is in the other */
    if (!r && what == 2) {
        k = list(b, &m);
        int there = 0;
        for (int i = 0; i < k; i++) { struct stat st; there += fstatat(b, m[i], &st, AT_SYMLINK_NOFOLLOW) || !left_out(w, m[i], &st); }
        if (k < 0 || there != kept) r = fails(w, SAFECOPY_DIFFERS, 0);
    }
    for (int i = 0; i < n; i++) free(l[i]);
    for (int i = 0; i < k; i++) free(m[i]);
    free(l);
    free(m);
    return r;
}

static int run(const char *from, const char *to, SafeCopy *c, int what) {
    Walk *w = calloc(1, sizeof *w);
    struct stat st;
    int a = open(from, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), b = to ? open(to, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1, r = SAFECOPY_READ;
    c->bytes = 0; c->items = 0; c->err = 0; c->where[0] = 0;
    if (w && a >= 0 && (b >= 0 || !to) && !fstat(a, &st) && (w->a = malloc(PIECE)) && (w->b = malloc(PIECE))) {
        w->c = c; w->dev = st.st_dev; w->to = b;
        if (what == 2 && syncfs(b)) r = fails(w, SAFECOPY_WRITE, errno);
        else r = walk(w, a, b, what, 0);
        if (!r && what) {                                       /* the top folder's own */
            int m = marks_to(a, b, what == 2);
            if (m) r = fails(w, what == 2 ? SAFECOPY_DIFFERS : SAFECOPY_WRITE, m == 1 ? 0 : errno);
        }
        if (!r && what == 1 && syncfs(b)) r = fails(w, SAFECOPY_WRITE, errno);
    } else c->err = errno;
    for (int i = 0; w && i < 1024; i++) while (w->link[i]) { Link *l = w->link[i]; w->link[i] = l->next; free(l->path); free(l); }
    if (w) { free(w->a); free(w->b); }
    free(w);
    if (a >= 0) close(a);
    if (b >= 0) close(b);
    return r;
}

int safecopy_count(const char *from, SafeCopy *c) { return run(from, NULL, c, 0); }
int safecopy_all(const char *from, const char *to, SafeCopy *c) { return run(from, to, c, 1); }
int safecopy_same(const char *a, const char *b, SafeCopy *c) { return run(a, b, c, 2); }

/* ---- what came out of a damaged one ---- */

/* files only readable and writable by the person, folders theirs: no owner, permission or link of the damaged one's comes with them (sandbox.h makes none), but they were made in the group "disk" */
static __thread long plain_files;
static int plain(const char *path, const struct stat *st, int kind, struct FTW *f) {
    (void)f;
    if (kind == FTW_F && S_ISREG(st->st_mode)) plain_files++;
    if (!S_ISREG(st->st_mode) && !S_ISDIR(st->st_mode)) return 0;
    if (st->st_gid != getgid() && lchown(path, (uid_t)-1, getgid())) { /* a disk without owners */ }
    if ((st->st_mode & 07777) != (S_ISDIR(st->st_mode) ? 0700 : 0600) && fchmodat(AT_FDCWD, path, S_ISDIR(st->st_mode) ? 0700 : 0600, 0)) { /* or without permissions */ }
    return 0;
}
long safecopy_plain(const char *dir) {
    char lost[PATH_MAX];
    plain_files = 0;
    if (nftw(dir, plain, 32, FTW_PHYS | FTW_MOUNT)) return plain_files;
    if ((size_t)snprintf(lost, sizeof lost, "%s/lost+found", dir) < sizeof lost && rmdir(lost)) { /* there is something in it, or there is none */ }
    return plain_files;
}
