/* shfile.c — see shfile.h. libc only. */
#include "shfile.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

char *shfile_read(const char *path, size_t max, size_t *len) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    char *buf = NULL;
    int e = EPERM;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 022) && st.st_size >= 0 && (size_t)st.st_size <= max) {
        size_t want = (size_t)st.st_size, n = 0;
        buf = malloc(want + 1);
        while (buf && n < want) {
            ssize_t r = read(fd, buf + n, want - n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            n += (size_t)r;
        }
        if (buf && n != want) { free(buf); buf = NULL; e = EIO; }
        if (buf) { buf[n] = 0; if (len) *len = n; }
    }
    close(fd);
    if (!buf) errno = e;
    return buf;
}

int shfile_load(const char *path, ShList *l) {
    memset(l, 0, sizeof *l);
    size_t n = 0;
    char *t = shfile_read(path, SH_FILE_MAX, &n);
    if (!t) return errno == ENOENT ? 0 : -1;
    int r = sh_parse(t, n, l);
    free(t);
    return r;
}

int shfile_write(const char *path, const char *text, size_t n, mode_t mode, gid_t gid) {
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof tmp, "%s.new", path) >= (int)sizeof tmp) return -1;
    if (unlink(tmp) && errno != ENOENT) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    size_t o = 0;
    while (o < n) {
        ssize_t w = write(fd, text + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        o += (size_t)w;
    }
    int bad = o != n || (gid != (gid_t)-1 && fchown(fd, (uid_t)-1, gid)) || fchmod(fd, mode) || fsync(fd);
    if (close(fd)) bad = 1;
    if (bad || rename(tmp, path)) { unlink(tmp); return -1; }
    shfile_sync(path);
    return 0;
}

void shfile_sync(const char *path) {
    char d[PATH_MAX];
    const char *s = strrchr(path, '/');
    if (!s || snprintf(d, sizeof d, "%.*s", (int)(s - path), path) >= (int)sizeof d) return;
    int fd = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) { fsync(fd); close(fd); }
}
