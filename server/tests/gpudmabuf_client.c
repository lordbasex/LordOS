/* gpudmabuf_client.c — a Wayland app that draws into GPU buffers, as Chromium and Brave do (GitHub #398), for
 * tests/gpudmabuf_headless.sh: against a headless lord-server on the CPU path (a session a remote viewer watches in the
 * background), its buffers used to end in the protocol error "could not import" (the app died) or were held unshown.
 *
 * Its buffers are made with GBM on a render node in ABGR8888 (Chromium's format, which the CPU path can't map) with the
 * driver's own layout (tiled where the driver tiles), filled through gbm_bo_map, and sent with create_immed. It shows
 * one colour, waits until lord-server gives the buffer back, then a second colour on the other buffer, and again: that
 * the second one is released too is what a frozen app never saw. Then it prints "SHOWN <top> <bottom>" (the RGB of the
 * upper and lower half the display should show) and stays up until stdin closes, so the script can take the frame.
 *
 * With "argb" its buffers are ARGB8888, which the CPU path could also map: on a card whose driver names no modifier (AMD's
 * before Vega) they are tiled all the same, and mapped as linear they showed scrambled (docs/ANDROID-GPU.md).
 *
 *   gpudmabuf-client [render node [argb]]     exit 77: no render node or GBM; 1: a protocol error or no release */
#include <fcntl.h>
#include <gbm.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <drm/drm_fourcc.h>
#include "client/xdg-shell-client-protocol.h"
#include "client/linux-dmabuf-v1-client-protocol.h"

#define W 420
#define H 300

typedef struct { struct gbm_bo *bo; struct wl_buffer *b; int fd, busy, released; } Buf;

static struct wl_compositor *comp;
static struct xdg_wm_base *wm;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static struct wl_surface *surf;
static Buf bufs[2];
static int configured, argb;

static void buf_release(void *data, struct wl_buffer *b) { (void)b; Buf *f = data; f->busy = 0; f->released++; }
static const struct wl_buffer_listener buf_listener = { buf_release };
static void xs_configure(void *d, struct xdg_surface *x, uint32_t serial) { (void)d; xdg_surface_ack_configure(x, serial); configured = 1; }
static const struct xdg_surface_listener xs_listener = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_listener = { top_configure, top_close, top_bounds, top_caps };
static void wm_ping(void *d, struct xdg_wm_base *w, uint32_t serial) { (void)d; xdg_wm_base_pong(w, serial); }
static const struct xdg_wm_base_listener wm_listener = { wm_ping };
static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) { wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1); xdg_wm_base_add_listener(wm, &wm_listener, NULL); }
    else if (!strcmp(iface, zwp_linux_dmabuf_v1_interface.name)) dmabuf = wl_registry_bind(r, name, &zwp_linux_dmabuf_v1_interface, ver < 3 ? ver : 3);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

/* top: 0xRRGGBB for the upper half, bottom for the lower one (a flipped or sheared read shows), written as ABGR8888
 * (bytes R, G, B, A in memory), opaque */
static int fill(Buf *b, uint32_t top, uint32_t bottom) {
    uint32_t stride = 0;
    void *map_data = NULL;
    uint8_t *m = gbm_bo_map(b->bo, 0, 0, W, H, GBM_BO_TRANSFER_WRITE, &stride, &map_data);
    if (!m) return -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint32_t rgb = y < H / 2 ? top : bottom;
            uint8_t *p = m + (size_t)y * stride + (size_t)x * 4;
            p[0] = (uint8_t)(argb ? rgb : rgb >> 16);
            p[1] = (uint8_t)(rgb >> 8);
            p[2] = (uint8_t)(argb ? rgb >> 16 : rgb);
            p[3] = 0xff;
        }
    gbm_bo_unmap(b->bo, map_data);
    return 0;
}

static int make(struct gbm_device *g, Buf *b) {
    b->bo = gbm_bo_create(g, W, H, argb ? GBM_FORMAT_ARGB8888 : GBM_FORMAT_ABGR8888, GBM_BO_USE_RENDERING);
    if (!b->bo) return -1;
    b->fd = gbm_bo_get_fd(b->bo);
    if (b->fd < 0) return -1;
    uint64_t mod = gbm_bo_get_modifier(b->bo);
    struct zwp_linux_buffer_params_v1 *p = zwp_linux_dmabuf_v1_create_params(dmabuf);
    zwp_linux_buffer_params_v1_add(p, b->fd, 0, gbm_bo_get_offset(b->bo, 0), gbm_bo_get_stride(b->bo), (uint32_t)(mod >> 32), (uint32_t)mod);
    b->b = zwp_linux_buffer_params_v1_create_immed(p, W, H, argb ? DRM_FORMAT_ARGB8888 : DRM_FORMAT_ABGR8888, 0);
    zwp_linux_buffer_params_v1_destroy(p);
    wl_buffer_add_listener(b->b, &buf_listener, b);
    printf("buffer: %s modifier 0x%016llx\n", argb ? "ARGB8888" : "ABGR8888", (unsigned long long)mod);
    return 0;
}

static int wait_for(struct wl_display *dpy, int *flag, int want, int ms) {
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (*flag < want) {
        if (wl_display_dispatch_pending(dpy) < 0) return -1;
        wl_display_flush(dpy);
        struct pollfd pf = { wl_display_get_fd(dpy), POLLIN, 0 };
        if (wl_display_prepare_read(dpy) != 0) continue;
        int r = poll(&pf, 1, 100);
        if (r > 0) { if (wl_display_read_events(dpy) < 0) return -1; }
        else wl_display_cancel_read(dpy);
        clock_gettime(CLOCK_MONOTONIC, &t);
        if ((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000 > ms) return -1;
    }
    return 0;
}

static void show(Buf *b) {
    b->busy = 1;
    wl_surface_attach(surf, b->b, 0, 0);
    wl_surface_damage_buffer(surf, 0, 0, W, H);
    wl_surface_commit(surf);
}

int main(int argc, char **argv) {
    const char *node = argc > 1 ? argv[1] : "/dev/dri/renderD128";
    argb = argc > 2 && !strcmp(argv[2], "argb");
    int dfd = open(node, O_RDWR | O_CLOEXEC);
    struct gbm_device *g = dfd >= 0 ? gbm_create_device(dfd) : NULL;
    if (!g) { printf("skipped: needs a render node with GBM (%s)\n", node); return 77; }
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "no Wayland\n"); return 1; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !wm || !dmabuf) { fprintf(stderr, "missing globals\n"); return 1; }
    surf = wl_compositor_create_surface(comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, surf);
    xdg_surface_add_listener(xs, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, "GPU buffers");
    xdg_toplevel_set_app_id(top, "lordos.gpudmabuf-client");
    wl_surface_commit(surf);
    if (wait_for(dpy, &configured, 1, 5000)) { fprintf(stderr, "no configure\n"); return 1; }
    for (int i = 0; i < 2; i++) if (make(g, &bufs[i])) { printf("skipped: GBM can't make the buffer\n"); return 77; }
    static const uint32_t colour[2] = { 0x2080e0, 0xe04020 };
    for (int i = 0; i < 2; i++) if (fill(&bufs[i], colour[i], colour[1 - i])) { printf("skipped: GBM can't map the buffer\n"); return 77; }
    /* the first colour, then the second; each must come back (wl_buffer.release): a held buffer never does */
    show(&bufs[0]);
    if (wait_for(dpy, &bufs[0].released, 1, 5000)) { fprintf(stderr, "FAIL first buffer: %s\n", wl_display_get_error(dpy) ? "protocol error (could not import)" : "never released"); return 1; }
    show(&bufs[1]);
    if (wait_for(dpy, &bufs[1].released, 1, 5000)) { fprintf(stderr, "FAIL second buffer: %s\n", wl_display_get_error(dpy) ? "protocol error" : "never released"); return 1; }
    /* again with the first buffer: refilled and sent a second time */
    if (fill(&bufs[0], 0x30c060, 0xc0a020)) return 1;
    show(&bufs[0]);
    if (wait_for(dpy, &bufs[0].released, 2, 5000)) { fprintf(stderr, "FAIL buffer sent again: never released\n"); return 1; }
    printf("SHOWN 30c060 c0a020\n");
    fflush(stdout);
    /* up until the script is done with the frame */
    for (;;) {
        struct pollfd pf[2] = { { wl_display_get_fd(dpy), POLLIN, 0 }, { 0, POLLIN, 0 } };
        wl_display_flush(dpy);
        if (poll(pf, 2, 1000) < 0) break;
        if (pf[1].revents) break;
        if (pf[0].revents && wl_display_dispatch(dpy) < 0) { fprintf(stderr, "FAIL protocol error later\n"); return 1; }
    }
    return 0;
}
