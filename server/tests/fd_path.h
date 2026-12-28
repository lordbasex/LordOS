/* fd_path.h — the engine reaches its own folders by a descriptor, as /proc/self/fd/N/… (backup/engine.h bk_open). The tests that
 * stand in for a disk know its calls by their path: this gives them the one there is behind. */
#ifndef LORD_TEST_FD_PATH_H
#define LORD_TEST_FD_PATH_H
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *fd_path(const char *p, char out[PATH_MAX]) {
    static const char pre[] = "/proc/self/fd/";
    if (!p || strncmp(p, pre, sizeof pre - 1)) return p;
    size_t k = strcspn(p + sizeof pre - 1, "/");
    char link[64];
    snprintf(link, sizeof link, "%s%.*s", pre, (int)(k < 16 ? k : 16), p + sizeof pre - 1);
    ssize_t n = readlink(link, out, PATH_MAX - 1);
    if (n < 0) return p;
    snprintf(out + n, PATH_MAX - (size_t)n, "%s", p + sizeof pre - 1 + k);
    return out;
}
/* the same for the calls that have the folder's descriptor (openat, mkdirat) */
__attribute__((unused))
static const char *fd_name(int fd, const char *name, char out[PATH_MAX]) {
    char p[64], dir[PATH_MAX];
    if (name[0] == '/' || fd < 0) return name;
    snprintf(p, sizeof p, "/proc/self/fd/%d", fd);
    snprintf(out, PATH_MAX, "%.3800s/%.250s", fd_path(p, dir), name);
    return out;
}
#endif
