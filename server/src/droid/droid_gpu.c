/* droid_gpu.c — see droid_gpu.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "droid_gpu.h"
#include "droid_admin.h"
#include "../gpu/swrender.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

/* (droid_admin.h) here so that this file needs nothing of the admin helper's */
int droida_render_ok(const char *s) {
    if (!s || strncmp(s, "renderD", 7) || strlen(s) != 10) return 0;
    unsigned v = 0;
    for (int i = 7; i < 10; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (unsigned)(s[i] - '0');
    }
    return v >= 128 && v <= 255;
}

int droidgpu_driver_ok(const char *driver) {
    static const char *const ok[] = { "amdgpu", "i915", "xe", "virtio_gpu", "virtio-pci" };
    for (size_t i = 0; driver && i < sizeof ok / sizeof *ok; i++) if (!strcmp(driver, ok[i])) return 1;
    return 0;
}

void droidgpu_name(const char *renderer, char *out, size_t n) {
    size_t k = 0;
    if (!out || !n) return;
    for (const char *p = renderer ? renderer : ""; *p && k + 1 < n; p++) {
        if (p[0] == ' ' && p[1] == '(') break;
        if (*p >= ' ' && *p < 127) out[k++] = *p;
    }
    out[k] = 0;
}

int droidgpu_systemui(const char *cgroup, const char *proc) {
    char p[320], line[32], comm[32];
    snprintf(p, sizeof p, "%s/cgroup.procs", cgroup);
    FILE *f = fopen(p, "re");
    int found = 0;
    for (int i = 0; f && !found && i < 4096 && fgets(line, sizeof line, f); i++) {
        long pid = strtol(line, NULL, 10);
        if (pid <= 0) continue;
        snprintf(p, sizeof p, "%s/%ld/comm", proc, pid);
        FILE *c = fopen(p, "re");
        if (!c) continue;
        if (fgets(comm, sizeof comm, c) && !strcmp(comm, "ndroid.systemui\n")) found = (int)pid;
        fclose(c);
    }
    if (f) fclose(f);
    return found;
}

/* a sysfs id file ("0x1002\n") as its hex digits; "0" when it isn't one */
static void id_of(const char *path, char out[12]) {
    char b[16] = "";
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    ssize_t r = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    b[r > 0 ? r : 0] = 0;
    unsigned long v = strncmp(b, "0x", 2) ? 0 : strtoul(b + 2, NULL, 16);
    snprintf(out, 12, "%lx", v & 0xffffffffUL);
}

void droidgpu_offer(const DroidGpuFacts *f, const char *sys, const char *dev, DroidGpu *o) {
    memset(o, 0, sizeof *o);
    droidgpu_name(f->active ? f->renderer : "", o->name, sizeof o->name);
    if (!f->active || !f->dmabuf) { o->why = "gpu"; return; }
    if (gpu_renderer_software(f->renderer)) { o->why = "software"; return; }
    o->why = "node";
    const char *node = f->render_node;
    if (!node || strncmp(node, "/dev/dri/", 9) || !droida_render_ok(node + 9)) return;
    const char *name = node + 9;
    char p[256], link[256], ven[12], id[12];
    struct stat st;
    snprintf(p, sizeof p, "%s/dri/%s", dev, name);
    if (lstat(p, &st) || access(p, R_OK | W_OK)) return;
    if (!strcmp(dev, "/dev") && (!S_ISCHR(st.st_mode) || major(st.st_rdev) != 226 || (int)minor(st.st_rdev) != atoi(name + 7))) return;
    snprintf(p, sizeof p, "%s/dev/char/226:%s/device/driver", sys, name + 7);
    ssize_t k = readlink(p, link, sizeof link - 1);
    if (k <= 0) return;
    link[k] = 0;
    const char *drv = strrchr(link, '/');
    drv = drv ? drv + 1 : link;
    if (!droidgpu_driver_ok(drv)) { o->why = "driver"; return; }
    snprintf(p, sizeof p, "%s/dev/char/226:%s/device/vendor", sys, name + 7);
    id_of(p, ven);
    snprintf(p, sizeof p, "%s/dev/char/226:%s/device/device", sys, name + 7);
    id_of(p, id);
    snprintf(o->card, sizeof o->card, "%.24s:%s:%s", drv, ven, id);
    snprintf(o->render, sizeof o->render, "%s", name);
    o->why = "";
}
