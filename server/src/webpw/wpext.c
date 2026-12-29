/* wpext.c — see wpext.h. Folders are walked one by one with descriptors: in the system's, no link is followed and every one of
 * them must be root's alone; what is in the place is read as a link and never opened. */
#include "wpext.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PKG "/usr/lib/lordos/assets/browser/"
#ifndef WPEXT_PKG
#define WPEXT_PKG PKG
#endif

static const struct { const char *id, *name, *exe, *leaf, *to; int system; const char *dir[7]; } E[WPX_N] = {
    [WPX_CHROMIUM] = { "chromium", "Chromium", "/usr/lib/chromium/chromium", WEBPW_CHROMIUM_ID ".json", WPEXT_PKG "passwords.json", 0,
                       { ".config", "chromium", "External Extensions" } },
    [WPX_CHROME]   = { "google-chrome", "Google Chrome", "/opt/google/chrome/chrome", WEBPW_CHROMIUM_ID ".json", WPEXT_PKG "passwords.json", 1,
                       { "usr", "share", "google-chrome", "extensions" } },
    [WPX_FIREFOX]  = { "firefox-esr", "Firefox", "/usr/lib/firefox-esr/firefox-esr", WPEXT_FIREFOX_ID, WPEXT_PKG "passwords", 1,
                       { "usr", "share", "mozilla", "extensions", "{ec8030f7-c20a-464f-9b0e-13a3a9e97384}" } },
};

const char *wpext_id(int i) { return E[i].id; }
const char *wpext_name(int i) { return E[i].name; }
int wpext_system(int i) { return E[i].system; }

int wpext_find(const char *id, size_t n) {
    for (int i = 0; i < WPX_N; i++) if (strlen(E[i].id) == n && !memcmp(E[i].id, id, n)) return i;
    return -1;
}

int wpext_offered(int i) {
    struct stat s;
    return !stat(E[i].exe, &s) && S_ISREG(s.st_mode) && !s.st_uid && !(s.st_mode & 022) && !stat(E[i].to, &s) && !s.st_uid && !(s.st_mode & 022);
}

int wpext_path(int i, const char *base, char *out, size_t n) {
    size_t at = (size_t)snprintf(out, n, "%s", strcmp(base, "/") ? base : "");
    for (int k = 0; at < n && E[i].dir[k]; k++) at += (size_t)snprintf(out + at, n - at, "/%s", E[i].dir[k]);
    if (at < n) at += (size_t)snprintf(out + at, n - at, "/%s", E[i].leaf);
    return at < n ? 0 : -1;
}

/* the folder, or -1 (ENOENT: not there). make: the ones that are missing are made */
static int folder(int i, const char *base, int make) {
    int f = open(base, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    for (int k = 0; f >= 0 && E[i].dir[k]; k++) {
        int how = O_RDONLY | O_DIRECTORY | O_CLOEXEC | (E[i].system ? O_NOFOLLOW : 0), made = 0;
        int d = openat(f, E[i].dir[k], how);
        if (d < 0 && errno == ENOENT && make) {
            made = !mkdirat(f, E[i].dir[k], 0700);
            d = made || errno == EEXIST ? openat(f, E[i].dir[k], how) : -1;
        }
        int e = errno;
        close(f);
        f = d;
        errno = e;
        if (f < 0) break;
        if (made && E[i].system && fchmod(f, 0755)) { close(f); return -1; }
        struct stat s;
        if (E[i].system && (fstat(f, &s) || s.st_uid != geteuid() || (s.st_mode & 022))) { close(f); errno = EPERM; return -1; }
    }
    return f;
}

static int state_in(int i, int dir) {
    char at[256];
    ssize_t n = readlinkat(dir, E[i].leaf, at, sizeof at);
    if (n < 0) return errno == ENOENT ? WPX_OFF : errno == EINVAL ? WPX_OTHER : -1;
    return (size_t)n == strlen(E[i].to) && !memcmp(at, E[i].to, (size_t)n) ? WPX_ON : WPX_OTHER;
}

int wpext_state(int i, const char *base) {
    char p[4096], at[256];
    if (wpext_path(i, base, p, sizeof p)) return WPX_OFF;
    ssize_t n = readlink(p, at, sizeof at);     /* to look at it, anybody's way there will do */
    if (n < 0) return errno == EINVAL ? WPX_OTHER : WPX_OFF;
    return (size_t)n == strlen(E[i].to) && !memcmp(at, E[i].to, (size_t)n) ? WPX_ON : WPX_OTHER;
}

int wpext_set(int i, const char *base, int on) {
    int dir = folder(i, base, on);
    if (dir < 0) return !on && errno == ENOENT ? 0 : -1;
    int st = state_in(i, dir), r = st < 0 ? -1 : st == WPX_OTHER ? -2 : 0;
    if (!r && on && st == WPX_OFF) r = symlinkat(E[i].to, dir, E[i].leaf) ? (errno == EEXIST ? -2 : -1) : 0;
    if (!r && !on && st == WPX_ON) r = unlinkat(dir, E[i].leaf, 0) ? -1 : 0;
    close(dir);
    return r;
}

int wpext_on(const char *browser) {
    const char *home = getenv("HOME");
    for (int i = 0; i < WPX_N; i++)
        if (!strcmp(E[i].name, browser)) return wpext_state(i, E[i].system ? "/" : home && home[0] == '/' ? home : "/nonexistent") == WPX_ON;
    return 0;
}
