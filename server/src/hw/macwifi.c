/* macwifi.c — the Macs that need Broadcom's own Wi-Fi driver (see macwifi.h). */
#include "macwifi.h"
#include "jbuf.h"
#include "../sec/json.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIST_MAX (64 * 1024)

/* one line of a small file, without the newline and the spaces after it; "" when it can't be read */
static void line_of(const char *path, char *out, size_t n) {
    out[0] = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    out[r > 0 ? r : 0] = 0;
    out[strcspn(out, "\n")] = 0;
    for (size_t l = strlen(out); l && out[l - 1] == ' ';) out[--l] = 0;
}

static int has(const JVal *arr, const char *s) {
    if (!arr || arr->type != J_ARR) return 0;
    for (const JVal *v = arr->kid; v; v = v->next) if (v->type == J_STR && !strcmp(v->str, s)) return 1;
    return 0;
}

/* The computer's Broadcom Wi-Fi card: its id (four hex digits) and slot. 1 one id, 0 none, -1 cards of two ids. */
static int card(const char *root, char id[8], char *slot, size_t n) {
    char p[PATH_MAX], v[32];
    snprintf(p, sizeof p, "%s/sys/bus/pci/devices", root);
    DIR *d = opendir(p);
    if (!d) return 0;
    int got = 0;
    struct dirent *e;
    while (got >= 0 && (e = readdir(d))) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= n) continue;
#define ATTR(name) (snprintf(p, sizeof p, "%s/sys/bus/pci/devices/%s/" name, root, e->d_name), line_of(p, v, sizeof v), v)
        if (strcmp(ATTR("vendor"), "0x14e4") || strncmp(ATTR("class"), "0x0280", 6)) continue;
        if (strncmp(ATTR("device"), "0x", 2) || strlen(v) != 6) continue;
#undef ATTR
        if (got && strcmp(id, v + 2)) { got = -1; break; }
        got = 1;
        snprintf(id, 8, "%.4s", v + 2);
        snprintf(slot, n, "%s", e->d_name);
    }
    closedir(d);
    return got;
}

/* Is there a network interface in this folder of /sys (its net/ isn't empty)? */
static int has_net(const char *dir) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/net", dir) >= (int)sizeof p) return 0;
    DIR *d = opendir(p);
    struct dirent *e;
    int yes = 0;
    while (d && !yes && (e = readdir(d))) yes = e->d_name[0] != '.';
    if (d) closedir(d);
    return yes;
}

/* The card already works with another driver: it has a network interface, on it or on the bus b43 and brcmsmac make under it
 * (bcma0:1, ssb0:0), and the driver isn't wl. b43 makes its interface only once it has found its firmware. */
static int works_already(const char *root, const MacWifi *m) {
    char dir[PATH_MAX], p[PATH_MAX + 300], drv[64];
    macwifi_bound(root, m, drv, sizeof drv);
    if (!strcmp(drv, "wl")) return 0;
    snprintf(dir, sizeof dir, "%s/sys/bus/pci/devices/%s", root, m->slot);
    int yes = has_net(dir);
    DIR *d = yes ? NULL : opendir(dir);
    struct dirent *e;
    while (d && !yes && (e = readdir(d))) {
        if (strncmp(e->d_name, "bcma", 4) && strncmp(e->d_name, "ssb", 3)) continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        yes = has_net(p);
    }
    if (d) closedir(d);
    return yes;
}

int macwifi_match(const char *root, const char *list, MacWifi *m) {
    memset(m, 0, sizeof *m);
#if !defined(__x86_64__)
    (void)root; (void)list;
    return 0;
#else
    if (!root) root = "";
    char p[PATH_MAX], maker[64], model[48], id[8] = "", slot[32] = "";
    snprintf(p, sizeof p, "%s/sys/class/dmi/id/sys_vendor", root);
    line_of(p, maker, sizeof maker);
    snprintf(p, sizeof p, "%s/sys/class/dmi/id/product_name", root);
    line_of(p, model, sizeof model);
    if (!maker[0] || !model[0] || card(root, id, slot, sizeof slot) != 1) return 0;

    int fd = open(list, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), yes = 0;
    if (fd < 0) return 0;
    struct stat st;
    char *text = NULL;
    ssize_t r = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < LIST_MAX && (text = malloc((size_t)st.st_size)))
        r = read(fd, text, (size_t)st.st_size);
    close(fd);
    JDoc doc;
    if (r > 0 && r == st.st_size && !json_parse(text, (size_t)r, &doc, NULL, 0)) {
        const JVal *chips = json_get(doc.root, "chips");
        if (has(json_get(doc.root, "vendors"), maker) && chips && chips->type == J_ARR)
            for (const JVal *c = chips->kid; c && !yes; c = c->next) {
                const char *dev = json_str(c, "device"), *name = json_str(c, "chip");
                if (!dev || !name || strcmp(dev, id) || !has(json_get(c, "models"), model)) continue;
                yes = 1;
                snprintf(m->model, sizeof m->model, "%s", model);
                snprintf(m->chip, sizeof m->chip, "%s", name);
                snprintf(m->slot, sizeof m->slot, "%s", slot);
            }
        json_free(&doc);
    }
    free(text);
    if (yes && works_already(root, m)) { memset(m, 0, sizeof *m); yes = 0; }
    return yes;
#endif
}

void macwifi_bound(const char *root, const MacWifi *m, char *out, int n) {
    char p[PATH_MAX], t[PATH_MAX];
    out[0] = 0;
    snprintf(p, sizeof p, "%s/sys/bus/pci/devices/%s/driver", root ? root : "", m->slot);
    ssize_t l = m->slot[0] ? readlink(p, t, sizeof t - 1) : -1;
    if (l <= 0) return;
    t[l] = 0;
    const char *b = strrchr(t, '/');
    snprintf(out, (size_t)n, "%.63s", b ? b + 1 : t);
}

/* the kernel in use, "" and 0 when it can't be read */
static int running(const char *root, char *out, size_t n) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/proc/sys/kernel/osrelease", root);
    line_of(p, out, n);
    if (strchr(out, '/') || strchr(out, '*')) out[0] = 0;
    return out[0] != 0;
}

/* Is the driver's module there for the kernel in use? (.ko, .ko.xz, .ko.zst: as DKMS compresses it) */
static int built(const char *root) {
    char p[PATH_MAX], kernel[128];
    if (!running(root, kernel, sizeof kernel)) return 0;
    snprintf(p, sizeof p, "%s/lib/modules/%s/updates/dkms", root, kernel);
    DIR *d = opendir(p);
    struct dirent *e;
    int yes = 0;
    while (d && !yes && (e = readdir(d))) yes = !strncmp(e->d_name, "wl.ko", 5);
    if (d) closedir(d);
    return yes;
}

/* What the driver is built with, for the kernel in use: without it "Prepare Driver" has to install a package, so it asks. The
 * root action looks at the same file (pkg.c macwifi_install). */
static int headers(const char *root) {
    char p[PATH_MAX], kernel[128];
    if (!running(root, kernel, sizeof kernel)) return 0;
    snprintf(p, sizeof p, "%s/lib/modules/%s/build/Makefile", root, kernel);
    return !access(p, F_OK);
}

/* Do the packages on this disk serve for the kernel in use? The ISO's are for the kernel it was made with: after an update
 * its headers have to be downloaded, unless they are installed. */
static int store_serves(const char *root) {
    char p[PATH_MAX], kernel[128], want[180], line[1024];
    if (!running(root, kernel, sizeof kernel)) return 0;
    snprintf(p, sizeof p, "%s" MACWIFI_STORE "/Packages", root);
    FILE *f = fopen(p, "re");
    if (!f) return 0;
    snprintf(want, sizeof want, "Package: linux-headers-%s\n", kernel);
    int yes = 0;
    while (!yes && fgets(line, sizeof line, f)) yes = !strcmp(line, want);
    fclose(f);
    return yes || headers(root);
}

/* Did an installation of the driver stay half done: dpkg doesn't have it whole, or the root action's own list of what it was
 * bringing is still there? Finishing it may install packages. When dpkg's list can't be read it may be, too. */
static int unfinished(const char *root) {
    char p[PATH_MAX], *line = NULL;
    size_t cap = 0;
    struct stat st;
    snprintf(p, sizeof p, "%s" MACWIFI_NEW, root);
    if (!lstat(p, &st)) return 1;
    snprintf(p, sizeof p, "%s/var/lib/dpkg/status", root);
    FILE *f = fopen(p, "re");
    int in = 0, whole = 0;
    while (f && getline(&line, &cap, f) > 0) {
        line[strcspn(line, "\n")] = 0;
        if (!strncmp(line, "Package: ", 9)) in = !strcmp(line + 9, MACWIFI_PKG);
        else if (in && !strncmp(line, "Status: ", 8)) {
            whole = strstr(line, " ok installed") || strstr(line, " ok triggers-");       /* waiting for a trigger is configured */
            break;
        }
    }
    free(line);
    if (f) fclose(f);
    return !whole;
}

char *macwifi_json(const char *root, const char *list) {
    MacWifi m;
    char p[PATH_MAX], drv[64] = "";
    if (!root) root = "";
    int yes = macwifi_match(root, list, &m);
    if (yes) macwifi_bound(root, &m, drv, sizeof drv);
    snprintf(p, sizeof p, "%s/var/lib/dpkg/info/" MACWIFI_PKG ".postinst", root);
    int installed = !access(p, F_OK);
    HBuf b = { 0 };
    hb_printf(&b, "{\"match\":%s,\"model\":", yes ? "true" : "false");
    hb_str(&b, m.model);
    hb_printf(&b, ",\"chip\":");
    hb_str(&b, m.chip);
    hb_printf(&b, ",\"headers\":%s,\"installed\":%s,\"unfinished\":%s,\"built\":%s,\"active\":%s,\"store\":%s}", headers(root) ? "true" : "false", installed ? "true" : "false", yes && installed && unfinished(root) ? "true" : "false", built(root) ? "true" : "false",
              yes && !strcmp(drv, "wl") ? "true" : "false", store_serves(root) ? "true" : "false");
    return hb_take(&b);
}
