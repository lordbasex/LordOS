/* rconnect_cache.c — see rconnect_cache.h. */
#include "rconnect_cache.h"
#include "../cloud/vfsrescue.h"
#include "../pkg/crypto.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define REMOTE "r"      /* the name every server has in its configuration (rconnect_config) */

static void part(Sha256 *s, const char *t) { sha256_update(s, t, strlen(t) + 1); }     /* with its NUL: "ab","c" isn't "a","bc" */

int rconnect_cache_dir(const char *home, const char *kind, const char *host, int port, const char *user, const char *path, char *out, size_t cap) {
    static const struct { const char *kind; int port; } def[] = { { "sftp", 22 }, { "ftp", 21 }, { "ftps", 21 }, { "webdav", 80 }, { "davs", 443 } };
    char h[256], p[12];
    size_t n = strlen(host);
    if (n >= sizeof h) return -1;
    for (size_t i = 0; i <= n; i++) h[i] = (char)tolower((unsigned char)host[i]);
    for (size_t i = 0; !port && i < sizeof def / sizeof *def; i++) if (!strcmp(def[i].kind, kind)) port = def[i].port;
    snprintf(p, sizeof p, "%d", port);
    Sha256 s;
    unsigned char d[32];
    char hex[33];
    sha256_init(&s);
    part(&s, kind); part(&s, h); part(&s, p); part(&s, user); part(&s, path);
    sha256_final(&s, d);
    for (int i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]);
    int r = snprintf(out, cap, "%s/.cache/lordos/remote/%s", home, hex);
    return r < 0 || (size_t)r >= cap ? -1 : 0;
}

static int save(const char *home, const char *cache, const char *from, int flags) {
    char dest[PATH_MAX];
    VfsRescue r;
    if (vfs_rescue_dest(home, from, 0, dest, sizeof dest)) return -1;
    int bad = vfs_rescue(cache, REMOTE, dest, flags, &r);
    vfs_rescue_note(home, &r);
    return bad;
}

int rconnect_cache_ready(const char *home, const char *dir, const char *from) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s", dir) >= (int)sizeof p) return -1;
    for (char *s = p + strlen(home) + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0700); *s = '/'; }
    mkdir(p, 0700);
    if (access(p, W_OK | X_OK)) return -1;
    return save(home, p, from, vfs_unclean(p, REMOTE) ? VFS_UNCLEAN : 0) || vfs_begin(p, REMOTE) ? -1 : 0;
}

void rconnect_cache_ended(const char *dir) { vfs_ended(dir, REMOTE); }

/* the person's own rclone may have a remote with that name: its cache isn't ours to look at */
static int own_remote(const char *file) {
    FILE *f = fopen(file, "re");
    if (!f) return 0;
    char line[512];
    int yes = 0;
    while (!yes && fgets(line, sizeof line, f)) yes = !strncmp(line + strspn(line, " \t"), "[" REMOTE "]", sizeof "[" REMOTE "]" - 1);
    fclose(f);
    return yes;
}

void rconnect_cache_old(const char *home, const char *mounts) {
    char p[PATH_MAX];
    int open_now = 0;
    FILE *f = fopen(mounts, "re");
    if (!f) return;
    char line[4096];
    /* this person's: the folder in /proc's own spelling (a space is \040), as the second field */
    size_t n = 0;
    p[n++] = ' ';
    for (const char *h = home; *h && n < sizeof p - 64; h++) {
        if (strchr(" \t\n\\", *h)) n += (size_t)sprintf(p + n, "\\%03o", (unsigned char)*h);
        else p[n++] = *h;
    }
    strcpy(p + n, "/.local/share/lordos/remote/");
    while (fgets(line, sizeof line, f)) open_now |= strstr(line, " fuse.rclone ") && strstr(line, p);
    fclose(f);
    if (open_now) return;
    snprintf(p, sizeof p, "%s/.config/rclone/rclone.conf", home);
    if (own_remote(p)) return;
    snprintf(p, sizeof p, "%s/.rclone.conf", home);
    if (own_remote(p)) return;
    snprintf(p, sizeof p, "%s/.cache/rclone", home);
    save(home, p, "Connect to Server", VFS_WAITING);      /* i18n-ok: a folder's name */
}
