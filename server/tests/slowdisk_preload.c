/* slowdisk_preload.c — a test tool, never installed: a disk that takes 1.5 s (SLOW_DISK_MS) for each write and each fsync of a file below a folder
 * called "slow" (LD_PRELOAD in tests/app_scene_headless.sh fs_slowsave_scene), and for making, renaming and deleting one there with SLOW_DISK_MAKE=1
 * (fs_export_scene). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void wait_disk(void) { const char *ms = getenv("SLOW_DISK_MS"); poll(NULL, 0, ms ? atoi(ms) : 1500); }
static void slow(int fd) {
    char l[64], p[4096];
    int e = errno;
    snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(l, p, sizeof p - 1);
    if (n > 0) { p[n] = 0; if (strstr(p, "/slow/")) wait_disk(); }
    errno = e;
}
/* a name in a folder: dir's path and the name */
static void slow_name(int dir, const char *name) {
    static int on = -1;
    char l[64], p[4096] = "";
    int e = errno;
    if (on < 0) on = getenv("SLOW_DISK_MAKE") != NULL;
    if (!on || !name) return;
    if (name[0] != '/' && dir != AT_FDCWD) {
        snprintf(l, sizeof l, "/proc/self/fd/%d", dir);
        ssize_t n = readlink(l, p, sizeof p - 1);
        p[n > 0 ? n : 0] = 0;
        if (n > 0) { strncat(p, "/", sizeof p - strlen(p) - 1); }
    }
    if (strstr(p, "/slow/") || strstr(name, "/slow/")) wait_disk();
    errno = e;
}
#define OPENS(fn) \
    int fn(const char *path, int flags, ...) { \
        static int (*real)(const char *, int, ...); \
        va_list a; va_start(a, flags); int mode = flags & (O_CREAT | __O_TMPFILE) ? va_arg(a, int) : 0; va_end(a); \
        if (!real) *(void **)&real = dlsym(RTLD_NEXT, #fn); \
        if (flags & O_CREAT) slow_name(AT_FDCWD, path); \
        return real(path, flags, mode); \
    }
#define OPENATS(fn) \
    int fn(int dir, const char *path, int flags, ...) { \
        static int (*real)(int, const char *, int, ...); \
        va_list a; va_start(a, flags); int mode = flags & (O_CREAT | __O_TMPFILE) ? va_arg(a, int) : 0; va_end(a); \
        if (!real) *(void **)&real = dlsym(RTLD_NEXT, #fn); \
        if (flags & O_CREAT) slow_name(dir, path); \
        return real(dir, path, flags, mode); \
    }
#undef open
#undef open64
#undef openat
#undef openat64
OPENS(open) OPENS(open64) OPENATS(openat) OPENATS(openat64)
int renameat2(int a, const char *from, int b, const char *to, unsigned flags) {
    static int (*real)(int, const char *, int, const char *, unsigned);
    if (!real) *(void **)&real = dlsym(RTLD_NEXT, "renameat2");
    slow_name(b, to);
    return real(a, from, b, to, flags);
}
int unlinkat(int dir, const char *name, int flags) {
    static int (*real)(int, const char *, int);
    if (!real) *(void **)&real = dlsym(RTLD_NEXT, "unlinkat");
    slow_name(dir, name);
    return real(dir, name, flags);
}
ssize_t write(int fd, const void *b, size_t n) {
    static ssize_t (*real)(int, const void *, size_t);
    if (!real) *(void **)&real = dlsym(RTLD_NEXT, "write");
    if (fd > 2) slow(fd);
    return real(fd, b, n);
}
int fsync(int fd) {
    static int (*real)(int);
    if (!real) *(void **)&real = dlsym(RTLD_NEXT, "fsync");
    slow(fd);
    return real(fd);
}
