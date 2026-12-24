/* droid_gpu_test.c — whether the desktop's graphics card is offered to Android (src/droid/droid_gpu.c,
 * docs/ANDROID-GPU.md), with a fake /sys and /dev under build/droidgpu. No GPU is opened. Run from server/. */
#include "../src/droid/droid_gpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int bad, n;
#define CHECK(c, ...) do { n++; if (!(c)) { bad++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define D "build/droidgpu"

static void card(int minor, const char *driver, const char *vendor, const char *device) {
    char c[900];
    snprintf(c, sizeof c, "mkdir -p " D "/dev/dri " D "/sys/dev/char/226:%d/device && touch " D "/dev/dri/renderD%d && ln -sfn ../../../bus/pci/drivers/%s "
             D "/sys/dev/char/226:%d/device/driver && printf '%s\\n' > " D "/sys/dev/char/226:%d/device/vendor && printf '%s\\n' > " D "/sys/dev/char/226:%d/device/device",
             minor, minor, driver, minor, vendor, minor, device, minor);
    if (system(c)) { printf("cannot make the fake card\n"); exit(1); }
}
static DroidGpu offer(int active, int dmabuf, const char *renderer, const char *node) {
    DroidGpuFacts f = { .active = active, .dmabuf = dmabuf, .renderer = renderer, .render_node = node };
    DroidGpu g;
    droidgpu_offer(&f, D "/sys", D "/dev", &g);
    return g;
}
static int refused(DroidGpu g, const char *why) { return !strcmp(g.why, why) && !g.render[0] && !g.card[0]; }

int main(void) {
    if (system("rm -rf " D)) return 1;
    card(128, "i915", "0x8086", "0x3e98");
    card(129, "amdgpu", "0x1002", "0x67df");
    card(130, "nvidia", "0x10de", "0x2504");
    card(131, "nouveau", "0x10de", "0x1287");
    card(132, "virtio_gpu", "0x1af4", "0x0010");
    card(133, "radeon", "0x1002", "0x68e0");
    card(134, "xe", "0x8086", "0x64a0");
    static const char rx[] = "AMD Radeon RX 580 Series (radeonsi, polaris10, ACO, DRM 3.61, 6.12.122)";

    /* two cards: the one the desktop renders on, never the other */
    DroidGpu g = offer(1, 1, rx, "/dev/dri/renderD129");
    CHECK(!g.why[0] && !strcmp(g.render, "renderD129") && !strcmp(g.card, "amdgpu:1002:67df") && !strcmp(g.name, "AMD Radeon RX 580 Series"),
          "amdgpu offered: '%s' %s %s %s", g.why, g.render, g.card, g.name);
    g = offer(1, 1, "Mesa Intel(R) UHD Graphics 630 (CFL GT2)", "/dev/dri/renderD128");
    CHECK(!g.why[0] && !strcmp(g.render, "renderD128") && !strcmp(g.card, "i915:8086:3e98") && !strcmp(g.name, "Mesa Intel(R) UHD Graphics 630"),
          "i915 offered: '%s' %s %s", g.why, g.card, g.name);
    g = offer(1, 1, "Mesa Intel(R) Arc", "/dev/dri/renderD134");
    CHECK(!g.why[0] && !strcmp(g.card, "xe:8086:64a0"), "xe offered: '%s' %s", g.why, g.card);
    g = offer(1, 1, "virgl (AMD Radeon RX 580 Series)", "/dev/dri/renderD132");
    CHECK(!g.why[0] && !strcmp(g.card, "virtio_gpu:1af4:10"), "a virtio-gpu with 3D: '%s' %s", g.why, g.card);

    /* no GPU path (LORD_GPU=0, a virtio-gpu without 3D, a session off the monitor), no dma-buf import */
    CHECK(refused(offer(0, 0, "", ""), "gpu"), "no GPU path");
    CHECK(refused(offer(0, 1, rx, "/dev/dri/renderD129"), "gpu"), "not active");
    CHECK(refused(offer(1, 0, rx, "/dev/dri/renderD129"), "gpu"), "no dma-buf import");
    /* a software renderer, forced or behind a virgl */
    CHECK(refused(offer(1, 1, "llvmpipe (LLVM 19.1.7, 256 bits)", "/dev/dri/renderD132"), "software"), "llvmpipe");
    CHECK(refused(offer(1, 1, "virgl (LLVMPIPE (LLVM 19.1.7, 256 bits))", "/dev/dri/renderD132"), "software"), "virgl over llvmpipe");
    CHECK(refused(offer(1, 1, NULL, "/dev/dri/renderD129"), "software"), "no renderer known");
    /* cards the image has no driver for */
    CHECK(refused(offer(1, 1, "NVIDIA GeForce RTX 3060/PCIe/SSE2", "/dev/dri/renderD130"), "driver"), "NVIDIA's own driver");
    CHECK(refused(offer(1, 1, "NVE7", "/dev/dri/renderD131"), "driver"), "nouveau");
    CHECK(refused(offer(1, 1, "AMD CEDAR", "/dev/dri/renderD133"), "driver"), "radeon");
    /* the node: only the shape android-start takes, there, and the person's to open */
    static const char *const nodes[] = { "", "/dev/dri/card0", "/dev/dri/renderD12", "/dev/dri/renderD0129", "/dev/dri/renderD256",
        "/dev/dri/../dri/renderD129", "renderD129", "/dev/dri/renderD129 mic=on", "/dev/dri/renderD140", NULL };
    for (int i = 0; nodes[i]; i++) CHECK(refused(offer(1, 1, rx, nodes[i]), "node"), "node refused: '%s'", nodes[i]);
    CHECK(refused(offer(1, 1, rx, NULL), "node"), "no node");
    if (geteuid() != 0) {
        if (system("chmod 000 " D "/dev/dri/renderD129")) return 1;
        CHECK(refused(offer(1, 1, rx, "/dev/dri/renderD129"), "node"), "a node the person can't open");
        if (system("chmod 600 " D "/dev/dri/renderD129")) return 1;
    }
    if (system("rm " D "/sys/dev/char/226:129/device/driver")) return 1;
    CHECK(refused(offer(1, 1, rx, "/dev/dri/renderD129"), "node"), "a card whose driver isn't known");
    /* the real /dev: a plain file or another number behind the name never counts */
    DroidGpuFacts f = { .active = 1, .dmabuf = 1, .renderer = rx, .render_node = "/dev/dri/renderD255" };
    droidgpu_offer(&f, D "/sys", "/dev", &g);
    CHECK(refused(g, "node"), "no such node on this computer");

    static const char *const no[] = { "", "nvidia", "nvidia-drm", "nouveau", "radeon", "vmwgfx", "v3d", "amdgpu ", "AMDGPU", NULL };
    for (int i = 0; no[i]; i++) CHECK(!droidgpu_driver_ok(no[i]), "driver '%s'", no[i]);
    CHECK(!droidgpu_driver_ok(NULL), "no driver");
    /* a virtio-gpu in a PC: the DRM device is the PCI one, bound to virtio-pci */
    card(135, "virtio-pci", "0x1af4", "0x1050");
    g = offer(1, 1, "virgl (AMD Radeon RX 580 Series)", "/dev/dri/renderD135");
    CHECK(!g.why[0] && !strcmp(g.card, "virtio-pci:1af4:1050"), "virtio-pci: '%s' %s", g.why, g.card);

    /* Android's System UI among its cgroup's processes */
    if (system("mkdir -p " D "/cg " D "/proc/7 " D "/proc/8 " D "/proc/9 && printf '7\\n8\\n5\\n9\\n' > " D "/cg/cgroup.procs && printf 'system_server\\n' > "
               D "/proc/7/comm && printf 'ndroid.systemui2\\n' > " D "/proc/8/comm && printf 'ndroid.systemui\\n' > " D "/proc/9/comm")) return 1;
    CHECK(droidgpu_systemui(D "/cg", D "/proc") == 9, "System UI found by its whole name");
    if (system("printf '7\\n8\\n' > " D "/cg/cgroup.procs")) return 1;
    CHECK(droidgpu_systemui(D "/cg", D "/proc") == 0, "none among them");
    CHECK(droidgpu_systemui(D "/none", D "/proc") == 0, "no cgroup");
    char nm[8];
    droidgpu_name("A\nB\tC\x80 name too long", nm, sizeof nm);
    CHECK(!strcmp(nm, "ABC nam"), "name cut and printable: '%s'", nm);
    printf("droid-gpu-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
