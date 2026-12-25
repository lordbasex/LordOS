/* saferescue.c — saferescue.h */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "saferescue.h"

#include "../fsops.h"
#include "../sec/json.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MOST 32
typedef struct { char path[PATH_MAX], name[NAME_MAX + 1]; unsigned long long dev, ino; } Row;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
#ifdef SAFE_TEST
int saferescue_no_rename;                   /* 1 the flag isn't known; 2 nothing can be renamed */
#define RENAME_NEW(a, b, c, d) (saferescue_no_rename ? (errno = EINVAL, -1) : renameat2(a, b, c, d, RENAME_NOREPLACE))
#define RENAME_ANY(a, b, c, d) (saferescue_no_rename == 2 ? (errno = EPERM, -1) : renameat(a, b, c, d))
#else
#define RENAME_NEW(a, b, c, d) renameat2(a, b, c, d, RENAME_NOREPLACE)
#define RENAME_ANY(a, b, c, d) renameat(a, b, c, d)
#endif
#ifdef SAFE_TEST
const char *saferescue_file;
#endif

static int file_of(char *p, size_t n, const char *more) {
#ifdef SAFE_TEST
    if (saferescue_file) return snprintf(p, n, "%s%s", saferescue_file, more) >= (int)n;
#endif
    return snprintf(p, n, "%s/.config/lordos/safes-rescued.json%s", fsops_home(), more) >= (int)n;
}

static int load(Row *r) {
    char p[PATH_MAX], *t = malloc(1 << 20);
    int n = 0, fd = t && !file_of(p, sizeof p, "") ? open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC) : -1;
    ssize_t l = 0, k;
    while (fd >= 0 && l < (1 << 20) - 1 && (k = read(fd, t + l, (size_t)((1 << 20) - 1 - l))) > 0) l += k;
    if (fd >= 0) close(fd);
    JDoc d;
    if (l > 0 && !json_parse(t, (size_t)l, &d, NULL, 0)) {
        for (const JVal *v = d.root && d.root->type == J_ARR ? d.root->kid : NULL; v && n < MOST; v = v->next) {
            const char *a = json_str(v, "path"), *b = json_str(v, "name"), *dev = json_str(v, "dev"), *ino = json_str(v, "ino");
            if (!a || a[0] != '/' || strlen(a) >= PATH_MAX || !b || !dev || !ino) continue;
            snprintf(r[n].path, sizeof r[n].path, "%s", a);
            snprintf(r[n].name, sizeof r[n].name, "%s", b);
            r[n].dev = strtoull(dev, NULL, 10);
            r[n++].ino = strtoull(ino, NULL, 10);
        }
        json_free(&d);
    }
    free(t);
    return n;
}

static int save(const Row *r, int n) {
    char p[PATH_MAX], tmp[PATH_MAX], q[NAME_MAX * 6 + 8], *w = malloc(PATH_MAX * 6 + 8);
    if (!w || file_of(p, sizeof p, "") || file_of(tmp, sizeof tmp, ".tmp")) { free(w); return -1; }
    unlink(tmp);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    FILE *f = fd >= 0 ? fdopen(fd, "w") : NULL;
    if (!f) { if (fd >= 0) close(fd); free(w); return -1; }
    fputc('[', f);
    for (int i = 0; i < n; i++) {
        json_quote(w, PATH_MAX * 6 + 8, r[i].path);
        json_quote(q, sizeof q, r[i].name);
        fprintf(f, "%s{\"path\":%s,\"name\":%s,\"dev\":\"%llu\",\"ino\":\"%llu\"}", i ? "," : "", w, q, r[i].dev, r[i].ino);
    }
    fputc(']', f);
    int bad = fflush(f) || ferror(f) || fsync(fd);
    bad |= fclose(f) != 0;
    free(w);
    if (bad || rename(tmp, p)) { unlink(tmp); return -1; }
    return 0;
}

static int same(const Row *r, const struct stat *st) { return S_ISDIR(st->st_mode) && st->st_uid == getuid() && r->dev == (unsigned long long)st->st_dev && r->ino == (unsigned long long)st->st_ino; }

int saferescue_add(const char *path, const char *name, const struct stat *st) {
    pthread_mutex_lock(&mu);
    Row *r = calloc(MOST + 1, sizeof *r);
    int n = r ? load(r) : 0, e = -1;
    if (r && strlen(path) < PATH_MAX) {
        /* one that isn't there any more makes room; one that is never does: it would be left there untold */
        for (int i = 0; i < n;) { struct stat x; if (!strcmp(r[i].path, path) || lstat(r[i].path, &x) || !same(&r[i], &x)) memmove(&r[i], &r[i + 1], sizeof *r * (size_t)(--n - i)); else i++; }
        if (n < MOST) {
            snprintf(r[n].path, sizeof r[n].path, "%s", path);
            snprintf(r[n].name, sizeof r[n].name, "%s", name);
            r[n].dev = (unsigned long long)st->st_dev; r[n].ino = (unsigned long long)st->st_ino;
            e = save(r, n + 1);
        }
    }
    free(r);
    pthread_mutex_unlock(&mu);
    return e;
}

void saferescue_forget(const char *path) {
    pthread_mutex_lock(&mu);
    Row *r = calloc(MOST + 1, sizeof *r);
    int n = r ? load(r) : 0, was = n;
    for (int i = 0; i < n;) if (!strcmp(r[i].path, path)) memmove(&r[i], &r[i + 1], sizeof *r * (size_t)(--n - i)); else i++;
    if (n != was && save(r, n)) fprintf(stderr, "safes: the list of rescued folders couldn't be written: %s\n", strerror(errno));
    free(r);
    pthread_mutex_unlock(&mu);
}

void saferescue_tidy(void) {
    pthread_mutex_lock(&mu);
    Row *r = calloc(MOST + 1, sizeof *r);
    int n = r ? load(r) : 0;
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < n; i++) {
        struct stat st;
        int d = open(r[i].path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (d >= 0 && !fstat(d, &st) && same(&r[i], &st)) saferescue_plain(d);
        if (d >= 0) close(d);
    }
    free(r);
}

char *saferescue_json(void) {
    pthread_mutex_lock(&mu);
    Row *r = calloc(MOST + 1, sizeof *r);
    int n = r ? load(r) : 0;
    pthread_mutex_unlock(&mu);
    const size_t each = (PATH_MAX + NAME_MAX) * 6 + 64;
    char *o = malloc((size_t)(n + 1) * each);
    if (o) {
        size_t l = 0;
        int k = 0;
        struct stat st;
        o[l++] = '[';
        for (int i = 0; i < n; i++) {
            if (lstat(r[i].path, &st) || !same(&r[i], &st)) continue;
            l += (size_t)sprintf(o + l, "%s{\"path\":", k++ ? "," : "");
            l += json_quote(o + l, PATH_MAX * 6 + 8, r[i].path);
            l += (size_t)sprintf(o + l, ",\"name\":");
            l += json_quote(o + l, NAME_MAX * 6 + 8, r[i].name);
            o[l++] = '}';
        }
        o[l++] = ']';
        o[l] = 0;
    }
    free(r);
    return o;
}

/* a name that nobody has, in a folder where only this writes. Not every disk knows the flag (NFS answers EINVAL): then it is looked at first. 0, or errno */
static int move_new(int from, const char *name, int top, const char *to) {
    struct stat st;
    if (!RENAME_NEW(from, name, top, to)) return 0;
    if (errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP) return errno;
    if (!fstatat(top, to, &st, AT_SYMLINK_NOFOLLOW)) return EEXIST;
    return RENAME_ANY(from, name, top, to) ? errno : 0;
}

/* Without recursion and with two descriptors, however deep it is (folders that go round in a damaged safe come out thousands deep): what is in a folder of the top is taken to the top,
 * with a name nobody has, and then that folder is empty */
int saferescue_empty(int top) {
    unsigned long next = 0;
    for (int left = 1; left;) {
        left = 0;
        int c = openat(top, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *d = c >= 0 ? fdopendir(c) : NULL;
        if (!d) { int e = -errno; if (c >= 0) close(c); return e; }
        for (struct dirent *x; (x = readdir(d));) {
            if (!strcmp(x->d_name, ".") || !strcmp(x->d_name, "..")) continue;
            if (!unlinkat(top, x->d_name, 0)) continue;
            if (errno != EISDIR && errno != EPERM) { int e = -errno; closedir(d); return e; }
            if (!unlinkat(top, x->d_name, AT_REMOVEDIR)) continue;
            if (errno != ENOTEMPTY && errno != EEXIST) { int e = -errno; closedir(d); return e; }
            left = 1;
            int s = openat(top, x->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            DIR *in = s >= 0 ? fdopendir(s) : NULL;
            if (!in) { int e = -errno; if (s >= 0) close(s); closedir(d); return e; }
            for (struct dirent *y; (y = readdir(in));) {
                if (!strcmp(y->d_name, ".") || !strcmp(y->d_name, "..") || !unlinkat(s, y->d_name, 0) || !unlinkat(s, y->d_name, AT_REMOVEDIR)) continue;
                char to[48];
                int e;
                do { snprintf(to, sizeof to, ".lordos-gone-%lu", next++); e = move_new(s, y->d_name, top, to); } while (e == EEXIST);
                if (e) { closedir(in); closedir(d); return -e; }
            }
            closedir(in);
        }
        closedir(d);
    }
    return 0;
}

#define DEEP 128
static void plain(int top, int d, int depth, long *files, unsigned long *next, unsigned long *moved) {
    int c = openat(d, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *in = c >= 0 ? fdopendir(c) : NULL;
    if (!in) { if (c >= 0) close(c); return; }
    for (struct dirent *x; (x = readdir(in));) {
        struct stat st;
        if (!strcmp(x->d_name, ".") || !strcmp(x->d_name, "..") || fstatat(d, x->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
        const int dir = S_ISDIR(st.st_mode);
        if (!dir && !S_ISREG(st.st_mode)) continue;
        if (dir && depth >= DEEP) {
            char to[48];
            int e;
            do { snprintf(to, sizeof to, "deep %lu", ++*next); e = move_new(d, x->d_name, top, to); } while (e == EEXIST);
            /* never deeper than this, whatever happened: each level takes some of a small stack. What can't be moved stays as it came out */
            if (!e) ++*moved;
            continue;
        }
        /* (a disk without owners or permissions refuses both) */
        int f = openat(d, x->d_name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | (dir ? O_DIRECTORY : 0));
        if (f >= 0) {
            if (st.st_gid != getgid() && fchown(f, (uid_t)-1, getgid())) { }
            if ((st.st_mode & 07777) != (dir ? 0700u : 0600u) && fchmod(f, dir ? 0700 : 0600)) { }
        }
        if (!dir) ++*files;
        else if (f >= 0) plain(top, f, depth + 1, files, next, moved);
        if (f >= 0) close(f);
    }
    closedir(in);
}
long saferescue_plain(int top) {
    long files = 0;
    unsigned long next = 0, moved;
    do { moved = 0; files = 0; plain(top, top, 0, &files, &next, &moved); } while (moved);
    if (unlinkat(top, "lost+found", AT_REMOVEDIR)) { /* there is something in it, or there is none */ }
    return files;
}

int saferescue_delete(const char *path) {
    Row *r = calloc(MOST + 1, sizeof *r);
    pthread_mutex_lock(&mu);
    int n = r ? load(r) : 0, i = 0, e = -ENOENT;
    pthread_mutex_unlock(&mu);
    while (i < n && strcmp(r[i].path, path)) i++;
    struct stat st, now;
    int d = i < n ? open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    if (d >= 0 && !fstat(d, &st)) {
        if (!same(&r[i], &st)) e = -ESTALE;
        else if (!(e = saferescue_empty(d))) {
            /* and the folder itself, only if its name still is this one's */
            if (lstat(path, &now) || now.st_ino != st.st_ino || now.st_dev != st.st_dev) e = -ESTALE;
            else e = rmdir(path) ? -errno : 0;
        }
    }
    if (d >= 0) close(d);
    if (!e) saferescue_forget(path);
    free(r);
    return e;
}
