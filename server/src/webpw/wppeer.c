/* wppeer.c — see wppeer.h. */
#include "wppeer.h"
#include "../wl/dndgate.h"
#include "../wl/kbinhibit.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* The browsers that may ask: only the ones it was tried with (docs/PASSWORDS-BROWSER.md "Tests of the connector"). */
static const struct { const char *exe, *name; char family; } browsers[] = {
    { "/usr/lib/chromium/chromium", "Chromium", 'c' },
    { "/opt/google/chrome/chrome", "Google Chrome", 'c' },       /* Google's own package, as the Store installs it */
    { "/usr/lib/firefox-esr/firefox-esr", "Firefox", 'f' },
};

/* The extension's identity. Firefox's is in its manifest. Chromium's and Chrome's comes from a key the maintainer hasn't made yet
 * (A11): until there is one, both are refused. A test build gives its own */
#define FIREFOX_ID "passwords@lordos.org"
#ifndef WEBPW_CHROMIUM_ID
#define WEBPW_CHROMIUM_ID ""
#endif

static long slurp(int dir, const char *name, char *buf, size_t cap) {
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t n = 0;
    ssize_t r = 1;
    while (n + 1 < cap && (r = read(fd, buf + n, cap - 1 - n)) > 0) n += (size_t)r;
    close(fd);
    buf[n] = 0;
    return r < 0 ? -1 : (long)n;
}

long wppeer_status(const char *t, const char *name) {
    size_t n = strlen(name);
    for (const char *l = t; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        if (strncmp(l, name, n) || l[n] != ':') continue;
        char *e;
        long v = strtol(l + n + 1, &e, 10);
        return e == l + n + 1 || v < 0 ? -1 : v;
    }
    return -1;
}

int wppeer_args(const char *c, long n, char family, const char *ours) {
    const char *a[4] = { NULL };
    int k = 0;
    if (!ours[0] || n < 1 || c[n - 1]) return 0;
    for (const char *p = c; p < c + n && k < 4; p += strlen(p) + 1) a[k++] = p;
    if (family == 'f') return k >= 3 && !strcmp(a[2], ours);
    char want[96];
    snprintf(want, sizeof want, "chrome-extension://%s/", ours);
    return k >= 2 && !strcmp(a[1], want);
}

static int same_file(int dir, const struct stat *want) {
    struct stat s;
    int fd = openat(dir, "exe", O_PATH | O_CLOEXEC);
    int ok = fd >= 0 && !fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_dev == want->st_dev && s.st_ino == want->st_ino;
    if (fd >= 0) close(fd);
    return ok;
}

static int roots(const struct stat *s) { return S_ISREG(s->st_mode) && s->st_uid == 0 && !(s->st_mode & (S_IWGRP | S_IWOTH)); }

const char *wppeer_browser(int sock, const char **why) {
    static char st[4096], cmd[8192];
    char self[PATH_MAX], path[32];
    struct ucred cr;
    struct stat s;
    socklen_t cl = sizeof cr;
    const char *name = NULL;
    int pd = -1, bd = -1;
    size_t b = 0;
    *why = "another account";
    if (getsockopt(sock, SOL_SOCKET, SO_PEERCRED, &cr, &cl) || cl != sizeof cr || cr.uid != getuid()) return NULL;
#ifdef LORD_TEST_HOOKS                      /* build/lord-server-test only: a test is the browser (tests/webpw_hands_e2e.py) */
    if (getenv("LORD_TEST_WEBPW")) return "Firefox";
#endif
    pd = kbi_peer_proc(sock, (int)cr.pid);
    *why = "a process that can't be looked at, or in a sandbox";
    if (pd < 0 || dndg_proc_sandboxed(pd)) goto out;
    *why = "not the connector's program, or already gone";
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 20);
    if (n <= 0) goto out;
    self[n] = 0;
    char *sl = strrchr(self, '/');
    if (!sl) goto out;
    strcpy(sl + 1, "lord-pwproxy");
    if (stat(self, &s)) goto out;
#ifndef WEBPW_TEST_BUILD                    /* (a build folder's files are the person's own) */
    if (!roots(&s)) goto out;
#endif
    if (!same_file(pd, &s)) goto out;
    *why = "a program that is being traced";
    if (slurp(pd, "status", st, sizeof st) < 0 || wppeer_status(st, "TracerPid") != 0) goto out;
    long pp = wppeer_status(st, "PPid");
    *why = "started by no browser of the system";
    if (pp <= 1) goto out;
    snprintf(path, sizeof path, "/proc/%ld", pp);
    bd = open(path, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (bd < 0 || dndg_proc_sandboxed(bd)) goto out;
    const size_t nb = sizeof browsers / sizeof *browsers;
    while (b < nb && (stat(browsers[b].exe, &s) || !roots(&s) || !same_file(bd, &s))) b++;
    if (b == nb) goto out;
    /* still its parent: the folder is that browser's, not of a later process with its number */
    if (slurp(pd, "status", st, sizeof st) < 0 || wppeer_status(st, "PPid") != pp) goto out;
    *why = "a browser that is being traced";
    if (slurp(bd, "status", st, sizeof st) < 0 || wppeer_status(st, "TracerPid") != 0) goto out;
    *why = "not LordOS's extension";
    long c = slurp(pd, "cmdline", cmd, sizeof cmd);
    if (!wppeer_args(cmd, c, browsers[b].family, browsers[b].family == 'f' ? FIREFOX_ID : WEBPW_CHROMIUM_ID)) goto out;
    name = browsers[b].name;
out:
    if (pd >= 0) close(pd);
    if (bd >= 0) close(bd);
    return name;
}
