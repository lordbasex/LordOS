/* May this thread still change the folder of backups it works in? Asked right before each thing that changes one: a destination can be removed, or
 * become one that only restores (docs/BACKUP-JOBS.md 16.7), hours after the job that writes there began, and from then on nothing of it changes:
 * nothing more is written, renamed or deleted, not even what the job itself had half done.
 *
 * Included last by engine.c, store.c, crypt.c and bkfiles.c, whose calls below are these from there on, so that none is forgotten. A thread that
 * says nothing (a restore, which writes in the home folder; the tests) is asked nothing. The one call that was already being made ends.
 *
 * And was this thread told to stop? bk_stop() is asked at each file of whatever may take minutes on a slow disk: a count, a deletion, a sweep. What is
 * half deleted then has a name that the next run cleans. It may wait there, while it is paused. */
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct { int (*may)(void *ud); void *ud; int (*stop)(void *sud); void *sud; } BkGate;
__attribute__((weak)) _Thread_local BkGate bk_gate;     /* one for all of them (weak: whoever is linked first has it) */
#ifdef BK_GATE_TEST
extern void (*bk_gate_step)(const char *what);          /* a test changes the settings right there */
#endif

static inline int bk_shut(const char *what) {
    (void)what;
#ifdef BK_GATE_TEST
    if (bk_gate_step) bk_gate_step(what);
#endif
    if (!bk_gate.may || bk_gate.may(bk_gate.ud)) return 0;
    errno = ECANCELED;
    return 1;
}

static inline int bk_stop(void) { return bk_gate.stop && bk_gate.stop(bk_gate.sud); }

static inline ssize_t bk_write(int fd, const void *p, size_t n) { return bk_shut("write") ? -1 : write(fd, p, n); }
static inline ssize_t bk_pwrite(int fd, const void *p, size_t n, off_t at) { return bk_shut("write") ? -1 : pwrite(fd, p, n, at); }
static inline ssize_t bk_copy_range(int in, off_t *i, int out, off_t *o, size_t n, unsigned f) { return bk_shut("write") ? -1 : copy_file_range(in, i, out, o, n, f); }
static inline int bk_ftruncate(int fd, off_t n) { return bk_shut("write") ? -1 : ftruncate(fd, n); }
static inline int bk_fallocate(int fd, int how, off_t at, off_t n) { return bk_shut("write") ? -1 : fallocate(fd, how, at, n); }
static inline int bk_clone(int out, int in) { return bk_shut("write") ? -1 : ioctl(out, FICLONE, in); }
static inline int bk_rename(const char *a, const char *b) { return bk_shut("rename") ? -1 : rename(a, b); }
static inline int bk_renameat(int d1, const char *a, int d2, const char *b) { return bk_shut("rename") ? -1 : renameat(d1, a, d2, b); }
static inline int bk_renameat2(int d1, const char *a, int d2, const char *b, unsigned f) { return bk_shut("rename") ? -1 : renameat2(d1, a, d2, b, f); }
static inline int bk_unlink(const char *p) { return bk_shut("unlink") ? -1 : unlink(p); }
static inline int bk_unlinkat(int d, const char *p, int f) { return bk_shut("unlink") ? -1 : unlinkat(d, p, f); }
static inline int bk_rmdir(const char *p) { return bk_shut("unlink") ? -1 : rmdir(p); }
static inline int bk_mkdir(const char *p, mode_t m) { return bk_shut("create") ? -1 : mkdir(p, m); }
static inline int bk_mkdirat(int d, const char *p, mode_t m) { return bk_shut("create") ? -1 : mkdirat(d, p, m); }
static inline int bk_link(const char *a, const char *b) { return bk_shut("create") ? -1 : link(a, b); }
static inline int bk_linkat(int d1, const char *a, int d2, const char *b, int f) { return bk_shut("create") ? -1 : linkat(d1, a, d2, b, f); }
static inline int bk_symlink(const char *to, const char *p) { return bk_shut("create") ? -1 : symlink(to, p); }
static inline int bk_chmod(const char *p, mode_t m) { return bk_shut("mode") ? -1 : chmod(p, m); }
static inline int bk_fchmod(int fd, mode_t m) { return bk_shut("mode") ? -1 : fchmod(fd, m); }
static inline int bk_futimens(int fd, const struct timespec t[2]) { return bk_shut("mode") ? -1 : futimens(fd, t); }
static inline int bk_utimensat(int d, const char *p, const struct timespec t[2], int f) { return bk_shut("mode") ? -1 : utimensat(d, p, t, f); }
/* to read, as ever; to make one or to empty it, asked */
#define BK_OPENS(f, call) \
    mode_t m = 0; \
    if ((f) & (O_CREAT | O_TRUNC)) { va_list ap; va_start(ap, f); m = va_arg(ap, mode_t); va_end(ap); if (bk_shut("create")) return -1; } \
    return call
static inline int bk_open2(const char *p, int f, ...) { BK_OPENS(f, open(p, f, m)); }
static inline int bk_openat(int d, const char *p, int f, ...) { BK_OPENS(f, openat(d, p, f, m)); }
static inline FILE *bk_fopen(const char *p, const char *how) { return how[0] != 'r' && bk_shut("create") ? NULL : fopen(p, how); }

#ifndef BK_GATE_ONLY
#define write bk_write
#define pwrite bk_pwrite
#define copy_file_range bk_copy_range
#define ftruncate bk_ftruncate
#define fallocate bk_fallocate
#define rename bk_rename
#define renameat bk_renameat
#define renameat2 bk_renameat2
#define unlink bk_unlink
#define unlinkat bk_unlinkat
#define rmdir bk_rmdir
#define mkdir bk_mkdir
#define mkdirat bk_mkdirat
#define link bk_link
#define linkat bk_linkat
#define symlink bk_symlink
#define chmod bk_chmod
#define fchmod bk_fchmod
#define futimens bk_futimens
#define utimensat bk_utimensat
#define open bk_open2
#define openat bk_openat
#define fopen bk_fopen
#endif
