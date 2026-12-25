/* slowdisk_preload.c — a test tool, never installed: a disk that takes 1.5 s (SLOW_DISK_MS) for each write and each fsync of a file below a folder
 * called "slow" (LD_PRELOAD in tests/app_scene_headless.sh fs_slowsave_scene). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void slow(int fd) {
    char l[64], p[4096];
    int e = errno;
    snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(l, p, sizeof p - 1);
    if (n > 0) { p[n] = 0; if (strstr(p, "/slow/")) { const char *ms = getenv("SLOW_DISK_MS"); poll(NULL, 0, ms ? atoi(ms) : 1500); } }
    errno = e;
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
