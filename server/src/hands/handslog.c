/* handslog.c — the person's record of what AI agents did through Hands (see handslog.h) */
#include "handslog.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static char dir[PATH_MAX], path[PATH_MAX + 16], old[PATH_MAX + 16];
static size_t cap = HANDSLOG_MAX;
static unsigned long dropped;
static long long (*clock_fn)(void);
static size_t home_len;
static char real_dir[PATH_MAX];
static int make_dirs(void);

void handslog_clock(long long (*now)(void)) { clock_fn = now; }
unsigned long handslog_dropped(void) { return dropped; }

void handslog_open(const char *home, size_t max) {
    dir[0] = path[0] = old[0] = 0;
    cap = max ? max : HANDSLOG_MAX;
    if (!home || home[0] != '/') return;
    if (snprintf(dir, sizeof dir, "%s%s", home, HANDSLOG_DIR) >= (int)sizeof dir - 16) { dir[0] = 0; return; }
    home_len = strlen(home);
    snprintf(path, sizeof path, "%s/actions.log", dir);
    snprintf(old, sizeof old, "%s/actions.log.1", dir);
    /* where the folder really is (~/.local or ~/.local/state may be a link to another disk): made now, resolved once */
    real_dir[0] = 0;
    char r[PATH_MAX];
    if (!make_dirs() && realpath(dir, r)) snprintf(real_dir, sizeof real_dir, "%s", r);
}
const char *handslog_dir_real(void) { return real_dir; }

void handslog_ensure(const char *home) { if (!path[0] && home && home[0] == '/') handslog_open(home, 0); }

/* the folders below the home, 0700 for the ones made here (the home itself is there) */
static int make_dirs(void) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", dir);
    for (char *s = p + home_len + 1; *s; s++) {
        if (*s != '/') continue;
        *s = 0;
        if (mkdir(p, 0700) && errno != EEXIST) return -1;
        *s = '/';
    }
    if (mkdir(p, 0700) && errno != EEXIST) return -1;
    return 0;
}

/* the log's folder, opened without following a link at its last step: a link planted there is refused */
static int open_dir(void) {
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0 && errno == ENOENT && !make_dirs()) d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    return d;
}

int handslog_write(const char *line) {
    if (!line || !path[0]) return -1;
    char buf[HANDSLOG_LINE + 40];
    time_t t = clock_fn ? (time_t)clock_fn() : time(NULL);
    struct tm tm;
    if (!gmtime_r(&t, &tm)) memset(&tm, 0, sizeof tm);
    size_t k = strftime(buf, 32, "%Y-%m-%dT%H:%M:%SZ ", &tm);
    for (size_t i = 0; line[i] && k < sizeof buf - 2 && i < HANDSLOG_LINE; i++) {
        unsigned char c = (unsigned char)line[i];
        buf[k++] = c < 0x20 || c == 0x7f ? ' ' : (char)c;       /* one line, whatever came */
    }
    buf[k++] = '\n';
    int d = open_dir();
    if (d < 0) { dropped++; return -1; }
    int fd = openat(d, "actions.log", O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid())) { close(fd); fd = -1; }
    if (fd >= 0 && (size_t)st.st_size + k > cap) {
        /* full: it becomes the old one (the one before it goes), and a new one starts */
        close(fd);
        fd = -1;
        if (!renameat(d, "actions.log", d, "actions.log.1"))
            fd = openat(d, "actions.log", O_WRONLY | O_APPEND | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    }
    close(d);
    if (fd < 0) { dropped++; return -1; }
    ssize_t w = write(fd, buf, k);
    close(fd);
    if (w != (ssize_t)k) { dropped++; return -1; }
    return 0;
}

static char *slurp(const char *p, size_t limit, size_t *len) {
    *len = 0;
    int fd = p[0] ? open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC) : -1;
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) { close(fd); return NULL; }
    size_t n = (size_t)st.st_size > limit ? limit : (size_t)st.st_size;
    char *b = malloc(n + 1);
    if (!b) { close(fd); return NULL; }
    ssize_t r = pread(fd, b, n, st.st_size - (off_t)n);
    close(fd);
    if (r <= 0) { free(b); return NULL; }
    b[r] = 0;
    *len = (size_t)r;
    return b;
}

char *handslog_tail(int max, size_t bytes) {
    if (max < 1 || !bytes || !path[0]) return NULL;
    if (bytes > 4 * (size_t)HANDSLOG_MAX) bytes = 4 * (size_t)HANDSLOG_MAX;
    size_t an = 0, bn = 0;
    char *b = slurp(path, bytes, &bn);
    char *a = bn < bytes ? slurp(old, bytes - bn, &an) : NULL;
    char *all = malloc(an + bn + 2);
    if (!all) { free(a); free(b); return NULL; }
    if (a) memcpy(all, a, an);
    if (b) memcpy(all + an, b, bn);
    size_t n = an + bn;
    free(a);
    free(b);
    if (!n) { free(all); return NULL; }
    if (all[n - 1] != '\n') all[n++] = '\n';
    all[n] = 0;
    /* the last `max` whole lines (the first one may be a cut one: dropped unless the text starts a file) */
    size_t start = n;
    int lines = 0;
    while (start > 0) {
        size_t s = start - 1;
        while (s > 0 && all[s - 1] != '\n') s--;
        if (s == 0 && an + bn >= bytes) break;          /* cut at the front */
        start = s;
        if (++lines >= max) break;
    }
    if (start >= n) { free(all); return NULL; }
    memmove(all, all + start, n - start + 1);
    return all;
}
