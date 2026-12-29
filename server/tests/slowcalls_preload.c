/* slowcalls_preload.c — a test tool, never installed: a disk that takes its time for some calls (LD_PRELOAD in tests/backup_stop_scene.sh). What is slow is
 * said, and changed while it runs, in ~/slow.txt: a line "MS PART-OF-THE-PATH call call …"; an empty file: nothing is. The program's first thread
 * is never made to wait: what is looked at is what the desktop does while others do. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define REAL(ret, name, ...) static ret (*real)(__VA_ARGS__); if (!real) *(void **)&real = dlsym(RTLD_NEXT, #name)
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static char rule[1024];
static double rule_at;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }
static void drag(const char *call, int dir, const char *path) {
    const char *home = getenv("HOME");
    char f[4096];
    if (!home || snprintf(f, sizeof f, "%s/slow.txt", home) >= (int)sizeof f || syscall(SYS_gettid) == getpid()) return;
    int e = errno, ms = 0;
    char r[1024], part[256] = "", full[8192] = "", w[40];
    pthread_mutex_lock(&m);
    if (now() - rule_at > 0.05) {
        rule_at = now();
        long fd = syscall(SYS_openat, AT_FDCWD, f, O_RDONLY | O_CLOEXEC, 0), n = fd >= 0 ? syscall(SYS_read, fd, rule, sizeof rule - 1) : 0;
        if (fd >= 0) syscall(SYS_close, fd);
        rule[n > 0 ? n : 0] = 0;
    }
    memcpy(r, rule, sizeof r);
    pthread_mutex_unlock(&m);
    r[strcspn(r, "\n")] = 0;
    snprintf(w, sizeof w, " %s ", call);
    strncat(r, " ", sizeof r - strlen(r) - 1);
    if (sscanf(r, "%d %255s", &ms, part) == 2 && ms > 0 && strstr(r, w)) {
        if (dir != AT_FDCWD && !(path && path[0] == '/')) {
            char l[64];
            snprintf(l, sizeof l, "/proc/self/fd/%d", dir);
            ssize_t n = readlink(l, full, 4096);
            full[n > 0 ? n : 0] = 0;
            strcat(full, "/");
        } else if (path && !strncmp(path, "/proc/self/fd/", 14)) {       /* the engine reaches its folders so */
            char l[64];
            snprintf(l, sizeof l, "%.*s", (int)(14 + strcspn(path + 14, "/")), path);
            ssize_t n = readlink(l, full, 4096);
            full[n > 0 ? n : 0] = 0;
            path += strlen(l);
        }
        if (path) strncat(full, path, sizeof full - strlen(full) - 1);
        if (strstr(full, part)) { struct timespec t = { ms / 1000, ms % 1000 * 1000000L }; while (nanosleep(&t, &t) && errno == EINTR) {} }
    }
    errno = e;
}

#undef open
#undef openat
int open(const char *p, int f, ...) {
    va_list a; va_start(a, f); int mode = f & (O_CREAT | __O_TMPFILE) ? va_arg(a, int) : 0; va_end(a);
    REAL(int, open, const char *, int, ...);
    drag("open", AT_FDCWD, p);
    return real(p, f, mode);
}
int openat(int d, const char *p, int f, ...) {
    va_list a; va_start(a, f); int mode = f & (O_CREAT | __O_TMPFILE) ? va_arg(a, int) : 0; va_end(a);
    REAL(int, openat, int, const char *, int, ...);
    drag("open", d, p);
    return real(d, p, f, mode);
}
DIR *opendir(const char *p) { REAL(DIR *, opendir, const char *); drag("open", AT_FDCWD, p); return real(p); }
int lstat(const char *p, struct stat *s) { REAL(int, lstat, const char *, struct stat *); drag("lstat", AT_FDCWD, p); return real(p, s); }
int fstatat(int d, const char *p, struct stat *s, int f) { REAL(int, fstatat, int, const char *, struct stat *, int); drag("lstat", d, p); return real(d, p, s, f); }
int link(const char *a, const char *b) { REAL(int, link, const char *, const char *); drag("link", AT_FDCWD, b); return real(a, b); }
int linkat(int a, const char *p, int b, const char *q, int f) { REAL(int, linkat, int, const char *, int, const char *, int); drag("link", b, q); return real(a, p, b, q, f); }
int unlinkat(int d, const char *p, int f) { REAL(int, unlinkat, int, const char *, int); drag("unlink", d, p); return real(d, p, f); }
int syncfs(int fd) { REAL(int, syncfs, int); drag("syncfs", fd, ""); return real(fd); }
ssize_t pwrite(int fd, const void *b, size_t n, off_t o) { REAL(ssize_t, pwrite, int, const void *, size_t, off_t); drag("write", fd, ""); return real(fd, b, n, o); }
ssize_t copy_file_range(int in, off_t *i, int out, off_t *o, size_t n, unsigned f) {
    REAL(ssize_t, copy_file_range, int, off_t *, int, off_t *, size_t, unsigned);
    drag("write", out, "");
    return real(in, i, out, o, n, f);
}
