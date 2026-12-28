/* vfsrescue.c — see vfsrescue.h. */
#include "vfsrescue.h"
#include "cloud_pure.h"
#include "../sec/json.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define RECORD_MAX (64u << 20)      /* a big file read in many pieces has a long record */
#define FOLDER "Recovered Files"    /* i18n-ok: a folder's name */

/* Folder and file names come from a server: any depth and any length. No recursion, no path buffer: the folders still to look at
 * are a list on the heap, and each is opened from the cache's root one name at a time, never through a link. */
typedef struct { char **v; size_t n, cap; int waited; } List;

static int push(List *l, const char *dir, const char *name) {
    if (l->n == l->cap) {
        size_t c = l->cap ? l->cap * 2 : 64;
        char **v = realloc(l->v, c * sizeof *v);
        if (!v) return -1;
        l->v = v;
        l->cap = c;
    }
    size_t a = strlen(dir), b = strlen(name);
    char *p = malloc(a + b + 2);
    if (!p) return -1;
    memcpy(p, dir, a);
    if (a && b) p[a++] = '/';
    memcpy(p + a, name, b + 1);
    l->v[l->n++] = p;
    return 0;
}

/* the folder rel under root, made on the way with make: a descriptor, or -1 */
static int open_dir(int root, const char *rel, int make) {
    int fd = openat(root, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    while (fd >= 0 && *rel) {
        char name[NAME_MAX + 1];
        size_t l = strcspn(rel, "/");
        if (l > NAME_MAX) { close(fd); errno = ENAMETOOLONG; return -1; }
        memcpy(name, rel, l);
        name[l] = 0;
        rel += l + (rel[l] == '/');
        if (!l) continue;
        int next = make && mkdirat(fd, name, 0700) && errno != EEXIST ? -1 : openat(fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int e = errno;
        close(fd);
        errno = e;
        fd = next;
    }
    return fd;
}

/* the computer's trouble (no descriptors, no memory), which says nothing about the record */
static int ours(int e) { return e == EMFILE || e == ENFILE || e == ENOMEM; }

/* a size of -1 (a document the service exports: it doesn't say) is a good record for rclone, not for cloud_meta_parse */
static int no_size(const char *b, size_t n, CloudMeta *m) {
    JDoc d;
    if (json_parse(b, n, &d, NULL, 0)) return 0;
    int yes = d.root->type == J_OBJ && json_num(d.root, "Size", 0) < 0;
    if (yes) { memset(m, 0, sizeof *m); m->size = -1; m->dirty = json_bool(d.root, "Dirty", 0); }
    json_free(&d);
    return yes;
}

/* 1 rclone can use this record; 0 it would delete the file; -1 can't tell now. dir: the record's folder, -1 when there is none */
static int record_read(int dir, const char *name, CloudMeta *m) {
    if (dir < 0) return 0;
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK), ok = 0;
    struct stat st;
    if (fd < 0) return ours(errno) ? -1 : 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (off_t)RECORD_MAX) {
        char *b = malloc((size_t)st.st_size + 1);
        if (b) {
            size_t n = 0;
            for (ssize_t k; n < (size_t)st.st_size && (k = read(fd, b + n, (size_t)st.st_size - n)) > 0; ) n += (size_t)k;
            b[n] = 0;
            ok = n == (size_t)st.st_size && (!cloud_meta_parse(b, n, m) || no_size(b, n, m));
            free(b);
        } else ok = -1;
    }
    close(fd);
    return ok;
}

static int no_data(int fd) { errno = 0; return lseek(fd, 0, SEEK_DATA) < 0 && errno == ENXIO; }     /* one hole */

static int all_zeros(int fd) {
    char b[4096];
    for (off_t o = 0; ; ) {
        ssize_t n = pread(fd, b, sizeof b, o);
        if (n <= 0) return !n;
        for (ssize_t i = 0; i < n; i++) if (b[i]) return 0;
        o += n;
    }
}

enum { STAYS, MOVES, MOVES_EMPTY, COMES_AGAIN, UNSURE };

static int judge(int md, const char *n, int in, int flags) {
    struct stat st;                                         /* in: the copy */
    CloudMeta m;
    int ok = record_read(md, n, &m), bad = flags & VFS_UNCLEAN;
    if (ok < 0 || fstat(in, &st)) return UNSURE;
    if (!ok) return st.st_size && !no_data(in) ? MOVES : bad ? MOVES_EMPTY : STAYS;
    if (flags & VFS_WAITING) return !m.dirty ? STAYS : st.st_size ? MOVES : m.size > 0 ? MOVES_EMPTY : STAYS;
    if (!bad || m.size < 0) return STAYS;                   /* -1: the service doesn't say (an exported document) */
    if (!m.size) return st.st_size ? MOVES : STAYS;
    if (!st.st_size || no_data(in)) return m.dirty ? MOVES_EMPTY : m.cached > 0 ? COMES_AGAIN : STAYS;
    if (st.st_size != m.size) return MOVES;
    return m.dirty && all_zeros(in) ? MOVES_EMPTY : STAYS;
}

/* a record written just now may be one being written (an account mounted again while rclone still finishes with it): looked
 * at again for a second, two in all for the whole cache */
static int judge_settled(int md, const char *n, int in, int flags, int *waited) {
    for (int i = 0; ; i++) {
        struct stat st;
        int v = judge(md, n, in, flags);
        if (v == STAYS || v == UNSURE || (flags & VFS_WAITING)) return v;
        long long age = md < 0 || fstatat(md, n, &st, AT_SYMLINK_NOFOLLOW) ? 60 : (long long)time(NULL) - st.st_mtime;
        if (i == 5 || age < 0 || age > 10 || (*waited)++ >= 10) return v;
        struct timespec ts = { 0, 200 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
}

/* to another disk: whole and on the disk before the cache's one goes */
static int copy_over(int in, int from, const char *name, int to, const char *as) {
    int out = openat(to, as, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (out < 0) return -1;
    char *b = malloc(1 << 20);
    int bad = !b || lseek(in, 0, SEEK_SET) < 0;
    for (ssize_t n; !bad && (n = read(in, b, 1 << 20)) != 0; ) {
        if (n < 0) { bad = 1; break; }
        for (ssize_t o = 0; o < n; ) {
            ssize_t w = write(out, b + o, (size_t)(n - o));
            if (w <= 0) { bad = 1; break; }
            o += w;
        }
    }
    free(b);
    bad |= fsync(out) != 0;
    int e = errno;
    bad |= close(out) != 0;
    if (bad) { unlinkat(to, as, 0); errno = e == EEXIST ? EIO : e; return -1; }          /* our own half copy */
    return unlinkat(from, name, 0);
}

/* "name.ext", "name (incomplete) 2.ext": the name is cut, at a whole character, so that it fits */
static void name_for(const char *base, const char *mark, int i, char out[NAME_MAX + 1]) {
    char num[16] = "";
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base || strlen(dot) > 32) dot = base + strlen(base);
    if (i > 1) snprintf(num, sizeof num, " %d", i);
    size_t l = (size_t)(dot - base), max = NAME_MAX - strlen(dot) - strlen(mark) - strlen(num);
    if (l > max) for (l = max; l && ((unsigned char)base[l] & 0xc0) == 0x80; ) l--;
    memcpy(out, base, l);
    out[l] = 0;
    strcat(strcat(strcat(out, mark), num), dot);            /* fits: l was cut to leave room */
}

static int make_dirs(const char *path) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s", path) >= (int)sizeof p) return -1;
    for (char *s = p + 1; ; s++) {
        if (*s && *s != '/') continue;
        char c = *s;
        *s = 0;
        if (mkdir(p, 0700) && errno != EEXIST) return -1;
        *s = c;
        if (!c) return open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    }
}

/* one folder of the cache; droot: where the files go, opened at the first one */
static void look(const char *dest, int *droot, int vfs, int meta, const char *rel, List *todo, int flags, VfsRescue *r) {
    int fd = open_dir(vfs, rel, 0), md = meta < 0 ? -1 : open_dir(meta, rel, 0), to = -1;
    DIR *d = fd >= 0 && !(md < 0 && meta >= 0 && ours(errno)) ? fdopendir(fd) : NULL;
    if (!d) {
        fprintf(stderr, "cloud: a folder of the cache couldn't be looked at: %s\n", strerror(errno));
        r->failed++;
        if (fd >= 0) close(fd);
        if (md >= 0) close(md);
        return;
    }
    for (struct dirent *e; errno = 0, (e = readdir(d)); ) {
        const char *n = e->d_name;
        struct stat st;
        if (!strcmp(n, ".") || !strcmp(n, "..")) continue;
        if (fstatat(fd, n, &st, AT_SYMLINK_NOFOLLOW)) { r->failed++; continue; }
        if (S_ISDIR(st.st_mode)) { if (push(todo, rel, n)) r->failed++; continue; }
        if (!S_ISREG(st.st_mode)) continue;
        int in = openat(fd, n, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        CloudMeta m;
        /* a copy that can't be opened is rclone's trouble while its record is good; without one it would be deleted */
        int v = in >= 0 ? judge_settled(md, n, in, flags, &todo->waited) : !(flags & VFS_WAITING) && !ours(errno) && record_read(md, n, &m) == 1 ? STAYS : UNSURE;
        if (v == STAYS) { if (in >= 0) close(in); continue; }
        if (v == UNSURE || (v == COMES_AGAIN && unlinkat(md, n, 0))) {
            r->failed++;
            if (in >= 0) close(in);
            continue;
        }
        if (v == COMES_AGAIN) { close(in); continue; }      /* without its record rclone lets that copy go */
        off_t hole = lseek(in, 0, SEEK_HOLE);
        int moved = 0, empty = v == MOVES_EMPTY, partial = !empty && hole >= 0 && hole < st.st_size;
        const char *mark = empty ? " (empty)" : partial ? " (incomplete)" : "";     /* i18n-ok: a file name */
        fsync(in);
        if (*droot < 0) *droot = make_dirs(dest);
        if (*droot >= 0 && to < 0) to = open_dir(*droot, rel, 1);
        for (int i = 1; to >= 0 && !moved && i < 1000; i++) {
            char as[NAME_MAX + 1];
            name_for(n, mark, i, as);
            if (!renameat2(fd, n, to, as, RENAME_NOREPLACE)) moved = 1;
            else if (errno == EEXIST) continue;
            else if (errno != EXDEV && errno != EINVAL && errno != ENOSYS) break;
            else if (!copy_over(in, fd, n, to, as)) moved = 1;
            else if (errno != EEXIST) break;
        }
        if (moved) {
            if (md >= 0) unlinkat(md, n, 0);                /* a record of nothing now */
            if (r->files < VFS_NAMES) snprintf(r->names[r->files], sizeof r->names[0], "%s", n);
            r->files++;
            r->partial += partial;
            r->empty += empty;
            r->bytes += (long long)st.st_blocks * 512;
        } else {
            fprintf(stderr, "cloud: a file whose record can't be used couldn't be moved: %s\n", strerror(errno));
            r->failed++;
        }
        close(in);
    }
    if (errno) r->failed++;                                 /* not the whole folder was read */
    closedir(d);
    if (md >= 0) close(md);
    if (to >= 0) close(to);
}

static int open_root(const char *cache, const char *kind, const char *name) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/%s/%s", cache, kind, name) >= (int)sizeof p) { errno = ENAMETOOLONG; return -1; }
    return open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

int vfs_rescue(const char *cache, const char *name, const char *dest, int flags, VfsRescue *r) {
    memset(r, 0, sizeof *r);
    int vfs = open_root(cache, "vfs", name), droot = -1;
    if (vfs < 0) { r->failed = errno != ENOENT; return r->failed ? -1 : 0; }
    int meta = open_root(cache, "vfsMeta", name);
    List todo = { 0 };
    if ((meta < 0 && ours(errno)) || push(&todo, "", "")) r->failed++;
    while (todo.n) {
        char *rel = todo.v[--todo.n];
        look(dest, &droot, vfs, meta, rel, &todo, flags, r);
        free(rel);
    }
    free(todo.v);
    close(vfs);
    if (meta >= 0) close(meta);
    if (droot >= 0) close(droot);
    if (r->files) fprintf(stderr, "cloud: %d files moved from the cache to %s (%lld bytes, %d incomplete, %d empty)\n", r->files, dest, r->bytes, r->partial, r->empty);
    if (r->failed) fprintf(stderr, "cloud: %d in the cache couldn't be saved: not mounted\n", r->failed);
    return r->failed ? -1 : 0;
}

static int marks(const char *cache, int make) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/ended", cache) >= (int)sizeof p) { errno = ENAMETOOLONG; return -1; }
    if (make) mkdir(p, 0700);
    return open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

int vfs_unclean(const char *cache, const char *name) {
    struct stat st;
    int d = marks(cache, 0), no = d < 0 || fstatat(d, name, &st, AT_SYMLINK_NOFOLLOW);
    if (d >= 0) close(d);
    return no;
}

int vfs_begin(const char *cache, const char *name) {
    int d = marks(cache, 0);
    if (d < 0) return errno == ENOENT ? 0 : -1;
    int bad = unlinkat(d, name, 0) ? errno != ENOENT : fsync(d) != 0;       /* on the disk before rclone writes there */
    close(d);
    return bad ? -1 : 0;
}

/* what waits in one folder, to the disk with its record */
static int sync_waiting(int vfs, int meta, const char *rel, List *todo) {
    int md = open_dir(meta, rel, 0), fd = open_dir(vfs, rel, 0), bad = md < 0, any = 0;
    DIR *d = md < 0 ? NULL : fdopendir(md);
    if (!d && md >= 0) close(md);
    for (struct dirent *e; d && !bad && (e = readdir(d)); ) {
        const char *n = e->d_name;
        struct stat st;
        CloudMeta m;
        if (!strcmp(n, ".") || !strcmp(n, "..")) continue;
        if (fstatat(md, n, &st, AT_SYMLINK_NOFOLLOW)) bad = 1;
        else if (S_ISDIR(st.st_mode)) bad = push(todo, rel, n) != 0;
        else if (record_read(md, n, &m) != 1) bad = 1;
        else if (m.dirty) {
            any = 1;
            int in = fd < 0 ? -1 : openat(fd, n, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), rec = openat(md, n, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            bad = in < 0 || rec < 0 || fsync(in) || fsync(rec);
            if (in >= 0) close(in);
            if (rec >= 0) close(rec);
        }
    }
    if (any && !bad) bad = fsync(md) || fsync(fd);
    if (d) closedir(d);
    if (fd >= 0) close(fd);
    return bad;
}

void vfs_ended(const char *cache, const char *name) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    int vfs = open_root(cache, "vfs", name), meta = open_root(cache, "vfsMeta", name), bad = 0;
    List todo = { 0 };
    if (vfs >= 0 && meta >= 0) bad = push(&todo, "", "") != 0;
    while (todo.n) {
        char *rel = todo.v[--todo.n];
        clock_gettime(CLOCK_MONOTONIC, &b);
        if (!bad) bad = b.tv_sec - a.tv_sec >= 3 || sync_waiting(vfs, meta, rel, &todo);
        free(rel);
    }
    free(todo.v);
    if (vfs >= 0) close(vfs);
    if (meta >= 0) close(meta);
    int d = bad ? -1 : marks(cache, 1);
    if (d < 0) return;                                      /* no mark: looked at closely next time */
    int f = openat(d, name, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (f >= 0) { fsync(f); close(f); fsync(d); }
    close(d);
}

int vfs_rescue_dest(const char *home, const char *from, int crypt, char *out, size_t cap) {
    time_t now = time(NULL);
    struct tm tm;
    char when[32];
    if (!localtime_r(&now, &tm) || !strftime(when, sizeof when, "%Y-%m-%d %H.%M.%S", &tm)) return -1;
    int n = snprintf(out, cap, "%s/" FOLDER "/%s%s/%s", home, crypt ? VFS_CRYPT_FOLDER "/" : "", from, when);
    return n < 0 || (size_t)n >= cap ? -1 : 0;
}

void (*vfs_rescue_told)(void);
static pthread_mutex_t note_mu = PTHREAD_MUTEX_INITIALIZER;
static VfsRescue note;
static char note_dir[PATH_MAX];
static long long note_at;

void vfs_rescue_note(const char *home, const VfsRescue *r) {
    if (!r->files) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    pthread_mutex_lock(&note_mu);
    for (int i = 0; i < VFS_NAMES && i < r->files && note.files + i < VFS_NAMES; i++) memcpy(note.names[note.files + i], r->names[i], sizeof note.names[0]);
    note.files += r->files;
    note.partial += r->partial;
    note.empty += r->empty;
    note.crypt += r->crypt;
    note.bytes += r->bytes;
    snprintf(note_dir, sizeof note_dir, "%s/" FOLDER, home);
    note_at = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    pthread_mutex_unlock(&note_mu);
    if (vfs_rescue_told) vfs_rescue_told();
}

int vfs_rescue_noted(VfsRescue *sum, char *folder, size_t cap, long long *at_ms) {
    pthread_mutex_lock(&note_mu);
    *sum = note;
    *at_ms = note_at;
    snprintf(folder, cap, "%s", note_dir);
    pthread_mutex_unlock(&note_mu);
    return sum->files;
}
