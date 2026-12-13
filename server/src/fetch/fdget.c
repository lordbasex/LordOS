/* fdget.c — FQ_FDROID's checks (see fdget.h). Pure: used by lord-fetch and lord-server alike. */
#define FDG_NO_EXCHANGE
#include "fdget.h"
#include "../droidstore/fdindex.h"

#include <stdio.h>
#include <string.h>

/* copied from LordOS-bridge store/src/store.c BUILTIN (d37c4d9), never retyped: the SHA-256 of each repository's
 * signing certificate, as every F-Droid client pins it */
static const struct { const char *id, *name, *host, *base, *fp; } REPOS[FDG_REPOS] = {
    { "fdroid", "F-Droid", "f-droid.org", "/repo", "43238d512c1e5eb2d6569f4a3afbf5523418b82e0a3ed1552770abb9a9c9ccab" },
    { "izzyondroid", "IzzyOnDroid", "apt.izzysoft.de", "/fdroid/repo", "3bf0d6abfeae2f401707b6d966be743bf0eee49c2561b9ba39073711f628937a" },
    /* microG's own repository (X10+): entry.jar is signed by NOGAPPS.RSA, "C=DE, O=NOGAPPS Project", the certificate
     * that also signs microG's APKs and that LineageOS's spoofing rule hard-codes (checked 2026-12-08) */
    { "microg", "microG", "microg.org", "/fdroid/repo", "9bd06727e62796c0130eb6dab39b73157451582cbd138e86c468acc395d14165" },
};

const char *fdg_host(int r) { return r >= 0 && r < FDG_REPOS ? REPOS[r].host : NULL; }
const char *fdg_base(int r) { return r >= 0 && r < FDG_REPOS ? REPOS[r].base : NULL; }
const char *fdg_id(int r) { return r >= 0 && r < FDG_REPOS ? REPOS[r].id : NULL; }
const char *fdg_name(int r) { return r >= 0 && r < FDG_REPOS ? REPOS[r].name : NULL; }
const char *fdg_fingerprint(int r) { return r >= 0 && r < FDG_REPOS ? REPOS[r].fp : NULL; }

int fdg_what(const char *s) {
    if (!s) return -1;
    return !strcmp(s, "entry") ? FDG_ENTRY : !strcmp(s, "index") ? FDG_INDEX : !strcmp(s, "file") ? FDG_FILE : -1;
}
const char *fdg_what_name(int w) { return w == FDG_ENTRY ? "entry" : w == FDG_INDEX ? "index" : w == FDG_FILE ? "file" : NULL; }

uint64_t fdg_cap(int what, const char *path) {
    if (!path) return 0;
    if (what == FDG_ENTRY) return !strcmp(path, "/entry.jar") ? FDG_ENTRY_MAX : 0;
    if (what == FDG_INDEX) return !strcmp(path, "/index-v2.json") ? FDG_INDEX_MAX : 0;
    if (what != FDG_FILE || strlen(path) > FDG_PATH_MAX || !fd_path_ok(path)) return 0;
    if (!strcmp(path, "/entry.jar") || !strcmp(path, "/index-v2.json")) return 0;     /* those only by their own names */
    size_t n = strlen(path);
    return n > 4 && !strcmp(path + n - 4, ".apk") ? FDG_APK_MAX : FDG_ASSET_MAX;
}

int fdg_request_ok(int repo, int what, const char *path, uint64_t max) {
    uint64_t cap = fdg_host(repo) ? fdg_cap(what, path) : 0;
    return cap && max >= 1 && max <= cap;
}

int fdg_url_path(int repo, const char *path, char *out, size_t n) {
    const char *base = fdg_base(repo);
    if (!base || !path || !fd_path_ok(path)) return -1;
    size_t o = (size_t)snprintf(out, n, "%s", base);
    if (o >= n) return -1;
    for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
        int plain = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("/._~-", *p);
        int k = plain ? snprintf(out + o, n - o, "%c", *p) : snprintf(out + o, n - o, "%%%02X", *p);
        if (k <= 0 || (size_t)k >= n - o) return -1;
        o += (size_t)k;
    }
    return 0;
}
