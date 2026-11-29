/* themesget.c — FQ_THEMES's checks (see themesget.h). Pure: used by lord-fetch and lord-server alike. */
#include "themesget.h"

#include <stdio.h>
#include <string.h>

static int lower(char c) { return c >= 'a' && c <= 'z'; }
static int digit(char c) { return c >= '0' && c <= '9'; }
static int hexl(char c) { return digit(c) || (c >= 'a' && c <= 'f'); }

/* a run of [a-z0-9_.+-] (a release tag or a file name), at least one character, no ".." */
static size_t name_run(const char *p) {
    size_t n = 0;
    while (lower(p[n]) || digit(p[n]) || p[n] == '_' || p[n] == '.' || p[n] == '+' || p[n] == '-' || (p[n] >= 'A' && p[n] <= 'Z')) n++;
    for (size_t i = 0; i + 1 < n; i++) if (p[i] == '.' && p[i + 1] == '.') return 0;
    return n;
}

static int release_path_ok(const char *p) {
    static const char head[] = "/lordbasex/LordOS-themes-community/releases/download/";
    if (strncmp(p, head, sizeof head - 1)) return 0;
    p += sizeof head - 1;
    size_t t = name_run(p);
    if (!t || p[t] != '/') return 0;
    p += t + 1;
    size_t f = name_run(p);
    return f > 4 && !p[f] && !strcmp(p + f - 4, ".zip");
}

static int shot_path_ok(const char *p) {
    static const char a[] = "/lordbasex/LordOS-themes-official/", b[] = "/lordbasex/LordOS-themes-community/";
    if (!strncmp(p, a, sizeof a - 1)) p += sizeof a - 1;
    else if (!strncmp(p, b, sizeof b - 1)) p += sizeof b - 1;
    else return 0;
    for (int i = 0; i < 40; i++) if (!hexl(p[i])) return 0;
    p += 40;
    if (*p++ != '/') return 0;
    size_t f = 0;
    while (lower(p[f]) || digit(p[f]) || p[f] == '_' || p[f] == '-') f++;
    if (!f) return 0;
    p += f;
    static const char *const tails[] = { "/screenshots/dark.png", "/screenshots/dark.jpg", "/screenshots/light.png", "/screenshots/light.jpg", NULL };
    for (int i = 0; tails[i]; i++) if (!strcmp(p, tails[i])) return 1;
    return 0;
}

int tf_redirect_host(const char *host) {
    return host && (!strcmp(host, "objects.githubusercontent.com") || !strcmp(host, "release-assets.githubusercontent.com"));
}

/* printable ASCII, no space, starting with '/' */
static int printable_path(const char *p) {
    size_t n = p ? strlen(p) : 0;
    if (!n || n > TF_PATH_MAX || p[0] != '/') return 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)p[i] <= 0x20 || (unsigned char)p[i] >= 0x7f) return 0;
    return 1;
}

int tf_asset_ok(const char *host, const char *path) {
    if (!host || !path) return 0;
    if (!strcmp(host, "github.com")) return release_path_ok(path);
    if (!strcmp(host, "raw.githubusercontent.com")) return shot_path_ok(path);
    if (tf_redirect_host(host)) return printable_path(path);
    return 0;
}

static int split(const char *url, char *host, size_t hn, char *path, size_t pn) {
    if (!url || strncmp(url, "https://", 8)) return 0;
    const char *h = url + 8, *slash = strchr(h, '/');
    if (!slash || slash == h || (size_t)(slash - h) >= hn) return 0;
    for (const char *p = h; p < slash; p++) if (!lower(*p) && !digit(*p) && *p != '.' && *p != '-') return 0;   /* no port, no user */
    memcpy(host, h, (size_t)(slash - h));
    host[slash - h] = 0;
    if (strlen(slash) >= pn) return 0;
    snprintf(path, pn, "%s", slash);
    return 1;
}

int tf_redirect_ok(const char *location, char *host, size_t hn, char *path, size_t pn) {
    if (!split(location, host, hn, path, pn)) return 0;
    return tf_redirect_host(host) && printable_path(path);
}

int tf_split(const char *url, char *host, size_t hn, char *path, size_t pn) {
    if (!split(url, host, hn, path, pn)) return 0;
    return (!strcmp(host, "github.com") || !strcmp(host, "raw.githubusercontent.com")) && tf_asset_ok(host, path);
}
