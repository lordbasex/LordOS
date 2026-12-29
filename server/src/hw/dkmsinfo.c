/* dkmsinfo.c — DKMS drivers and the installed kernels (see dkmsinfo.h). */
#include "dkmsinfo.h"
#include "jbuf.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_K 64
#define NAME_K 96

static const char *const drivers[] = { "broadcom-sta", "v4l2loopback", "linux-apfs-rw" };

/* a kernel's name as Debian writes them ("6.12.122+deb13-amd64") */
static int kernel_ok(const char *s) {
    if (!isdigit((unsigned char)*s) || strlen(s) >= NAME_K) return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr("+.~_-", *s)) return 0;
    return 1;
}

static int by_version(const void *a, const void *b) { return strverscmp(a, b); }

/* the kernels in /lib/modules whose own modules are there (the headers alone make a folder too) */
static int kernels(const char *root, char k[][NAME_K]) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/lib/modules", root);
    DIR *d = opendir(p);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while (n < MAX_K && (e = readdir(d))) {
        struct stat st;
        if (!kernel_ok(e->d_name)) continue;
        snprintf(p, sizeof p, "%s/lib/modules/%s/kernel", root, e->d_name);
        if (stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        snprintf(k[n++], NAME_K, "%.*s", NAME_K - 1, e->d_name);
    }
    closedir(d);
    qsort(k, (size_t)n, NAME_K, by_version);
    return n;
}

/* DKMS marks a module installed for a kernel with the link "kernel-<kernel>-<arch>" beside the module's versions */
static int installed_for(const char *root, const char *drv, const char *kernel) {
    char p[PATH_MAX], want[NAME_K + 16];
    snprintf(p, sizeof p, "%s/var/lib/dkms/%s", root, drv);
    int w = snprintf(want, sizeof want, "kernel-%s-", kernel), found = 0;
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && !found && (e = readdir(d))) found = !strncmp(e->d_name, want, (size_t)w) && !strchr(e->d_name + w, '-');
    if (d) closedir(d);
    return found;
}

/* Why a driver isn't there for a kernel, from the notes of /usr/lib/lordos/dkms-try (<driver>--<version>--<kernel>: "<package's
 * version> <word>"): "build" the compiler refused it, "no" it isn't for this kernel, "again" it was cut short and is tried
 * again (also with an empty note); "" without a note (the kernel's headers aren't there, for one). */
static const char *why_not(const char *root, const char *drv, const char *kernel) {
    char p[PATH_MAX], q[PATH_MAX + 300], t[160];
    snprintf(p, sizeof p, "%s/var/lib/lordos/dkms", root);
    size_t dl = strlen(drv), kl = strlen(kernel);
    const char *why = "";
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < dl + kl + 2 || strncmp(e->d_name, drv, dl) || strncmp(e->d_name + dl, "--", 2) ||
            strcmp(e->d_name + l - kl, kernel) || strncmp(e->d_name + l - kl - 2, "--", 2)) continue;
        snprintf(q, sizeof q, "%s/%s", p, e->d_name);
        int fd = open(q, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) continue;
        ssize_t r = read(fd, t, sizeof t - 1);
        close(fd);
        t[r > 0 ? r : 0] = 0;
        t[strcspn(t, "\n")] = 0;
        const char *w = strrchr(t, ' ');
        if (w && !strcmp(w, " build") && strcmp(why, "again")) why = "build";
        else if (w && !strcmp(w, " no")) { if (!*why) why = "no"; }
        else why = "again";
    }
    if (d) closedir(d);
    return why;
}

char *dkmsinfo_json(const char *root) {
    if (!root) root = "";
    char k[MAX_K][NAME_K], p[PATH_MAX], rel[NAME_K] = "";
    int n = kernels(root, k);
    snprintf(p, sizeof p, "%s/proc/sys/kernel/osrelease", root);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t r = read(fd, rel, sizeof rel - 1);
        rel[r > 0 ? r : 0] = 0;
        rel[strcspn(rel, "\n")] = 0;
        close(fd);
    }
    if (!kernel_ok(rel)) rel[0] = 0;
    HBuf b = { 0 };
    hb_printf(&b, "{\"running\":");
    hb_str(&b, rel);
    hb_printf(&b, ",\"kernels\":[");
    for (int i = 0; i < n; i++) { hb_printf(&b, "%s", i ? "," : ""); hb_str(&b, k[i]); }
    hb_printf(&b, "],\"drivers\":[");
    int any = 0;
    for (size_t i = 0; i < sizeof drivers / sizeof *drivers; i++) {
        struct stat st;
        snprintf(p, sizeof p, "%s/var/lib/dkms/%s", root, drivers[i]);
        if (stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        hb_printf(&b, "%s{\"id\":\"%s\",\"built\":[", any++ ? "," : "", drivers[i]);
        int c = 0;
        for (int j = 0; j < n; j++) {
            if (!installed_for(root, drivers[i], k[j])) continue;
            hb_printf(&b, "%s", c++ ? "," : "");
            hb_str(&b, k[j]);
        }
        hb_printf(&b, "],\"why\":{");
        c = 0;
        for (int j = 0; j < n; j++) {
            if (installed_for(root, drivers[i], k[j])) continue;
            hb_printf(&b, "%s", c++ ? "," : "");
            hb_str(&b, k[j]);
            hb_printf(&b, ":\"%s\"", why_not(root, drivers[i], k[j]));
        }
        hb_printf(&b, "}}");
    }
    hb_printf(&b, "]}");
    return hb_take(&b);
}
