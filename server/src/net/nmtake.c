/* nmtake.c — the one file net-manage writes for NetworkManager (nmtake.h). */
#include "nmtake.h"
#include "netpriv.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NM_FILE_FMT "00-lordos-%s.conf"

int nm_conf_path(const char *root, const char *ifname, char *out, size_t n) {
    if (!root || !ifname || !valid_ifname(ifname)) return NM_E_NAME;
    int k = snprintf(out, n, "%s" NM_CONF_DIR "/" NM_FILE_FMT, root, ifname);
    return k > 0 && (size_t)k < n ? 0 : NM_E_NAME;
}

int nm_conf_body(const char *ifname, char *out, size_t n) {
    if (!ifname || !valid_ifname(ifname)) return NM_E_NAME;
    int k = snprintf(out, n,
                     "# LordOS manages this interface (net-manage). Remove this file to give it back to NetworkManager.\n"
                     "[device-lordos-%s]\nmatch-device=interface-name:%s\nmanaged=0\n", ifname, ifname);
    return k > 0 && (size_t)k < n ? k : NM_E_NAME;
}

/* a folder that is ours alone: a real folder (never a link), owned by the caller, writable by nobody else */
static int dir_ok(int fd) {
    struct stat st;
    return fd >= 0 && fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

/* conf.d under root, opened part by part without following a link; make: create conf.d when NetworkManager's own
 * folder is there without it. The fd, or -1. */
static int open_conf_dir(const char *root, int make) {
    char base[PATH_MAX];
    if (!root || snprintf(base, sizeof base, "%s/etc/NetworkManager", root) >= (int)sizeof base) return -1;
    int nm = open(base, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (!dir_ok(nm)) { if (nm >= 0) close(nm); return -1; }
    if (make && mkdirat(nm, "conf.d", 0755) && errno != EEXIST) { close(nm); return -1; }
    int d = openat(nm, "conf.d", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(nm);
    if (!dir_ok(d)) { if (d >= 0) close(d); return -1; }
    return d;
}

/* in the opened folder: 1 ours, 0 none, NM_E_FOREIGN */
static int ours_at(int d, const char *file, const char *body, size_t len) {
    int fd = openat(d, file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? 0 : NM_E_FOREIGN;        /* a link (ELOOP) is not ours */
    struct stat st;
    char buf[512];
    int r = NM_E_FOREIGN;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() && (size_t)st.st_size == len && len < sizeof buf &&
        read(fd, buf, sizeof buf) == (ssize_t)len && !memcmp(buf, body, len)) r = 1;
    close(fd);
    return r;
}

static int names(const char *ifname, char *file, size_t fn, char *body, size_t bn) {
    if (!ifname || !valid_ifname(ifname)) return NM_E_NAME;
    int k = snprintf(file, fn, NM_FILE_FMT, ifname);
    if (k <= 0 || (size_t)k >= fn) return NM_E_NAME;
    return nm_conf_body(ifname, body, bn);
}

int nm_conf_ours(const char *root, const char *ifname) {
    char file[64], body[320];
    int len = names(ifname, file, sizeof file, body, sizeof body);
    if (len < 0) return len;
    int d = open_conf_dir(root, 0);
    if (d < 0) return NM_E_DIR;
    int r = ours_at(d, file, body, (size_t)len);
    close(d);
    return r;
}

int nm_conf_write(const char *root, const char *ifname) {
    char file[64], tmp[80], body[320];
    int len = names(ifname, file, sizeof file, body, sizeof body);
    if (len < 0) return len;
    int d = open_conf_dir(root, 1);
    if (d < 0) return NM_E_DIR;
    int have = ours_at(d, file, body, (size_t)len);
    if (have) { close(d); return have == 1 ? NM_OK : have; }
    snprintf(tmp, sizeof tmp, ".%s.tmp", file);
    unlinkat(d, tmp, 0);                                           /* a leftover of ours from a run that died */
    int fd = openat(d, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) { close(d); return NM_E_IO; }
    int ok = fchmod(fd, 0644) == 0 && write(fd, body, (size_t)len) == (ssize_t)len && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    /* renameat replaces nothing here: no file of that name was there a moment ago, and one that appeared since is
     * looked at again first (the folder is root's alone, so only root could have put it) */
    if (ok && ours_at(d, file, body, (size_t)len) != 0) ok = 0;
    if (!ok || renameat(d, tmp, d, file)) { unlinkat(d, tmp, 0); close(d); return NM_E_IO; }
    fsync(d);
    close(d);
    return NM_OK;
}

int nm_conf_remove(const char *root, const char *ifname) {
    char file[64], body[320];
    int len = names(ifname, file, sizeof file, body, sizeof body);
    if (len < 0) return len;
    int d = open_conf_dir(root, 0);
    if (d < 0) return NM_E_DIR;
    int have = ours_at(d, file, body, (size_t)len);
    int r = have;
    if (have == 1) r = unlinkat(d, file, 0) == 0 ? 1 : NM_E_IO;
    close(d);
    return r;
}

int nm_installed(const char *root) {
    char p[PATH_MAX];
    if (!root || snprintf(p, sizeof p, "%s" NM_NMCLI, root) >= (int)sizeof p || access(p, X_OK)) return 0;
    int nm = open_conf_dir(root, 0);
    if (nm >= 0) { close(nm); return 1; }
    /* conf.d may not exist yet: NetworkManager's own folder is enough (nm_conf_write makes conf.d) */
    if (snprintf(p, sizeof p, "%s/etc/NetworkManager", root) >= (int)sizeof p) return 0;
    int fd = open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int ok = dir_ok(fd);
    if (fd >= 0) close(fd);
    return ok;
}
