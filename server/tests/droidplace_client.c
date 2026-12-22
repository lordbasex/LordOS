/* droidplace_client.c — a Wayland window that maps as an Android app's does through lord-droid's hwcomposer
 * (tests/droidplace_headless.sh): app_id waydroid.<package>, one buffer of the app's own size (Android's freeform
 * bounds) committed right after the first configure, and nothing more drawn until the compositor asks: no animation,
 * nothing that would wake the session by itself. Every configure is printed with the milliseconds since that first
 * buffer was committed, so the script can check its size and that it came at once (in the same tick as the map).
 *
 *   droidplace-client APP_ID W H HOLD_MS [ssd] [stubborn] [cells] [once]
 * ssd: asks for the theme's frame (xdg-decoration SERVER_SIDE), so the window's frame is larger than its content.
 * stubborn: answers every configure with a commit of its own W x H again, whatever size it was asked for (an Android
 * app at the size of Android's whole display, a window with a minimum size).
 * cells: answers a configure with the largest surface of whole 9x17 cells that fits the size asked, as a terminal with
 * size increments does (the size it commits is its own, a little under the one configured).
 * once: answers the first configure of another size than its own with a commit of its own W x H again (an app on its
 * way to the size asked, its old buffer still going), then takes every other size asked.
 * Prints on stdout: "commit" when the first buffer went, then "configure <ms> <w> <h>" for each configure after it.
 * Exit 2 when there is no Wayland display. Test only, never installed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <sys/mman.h>
#include <time.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"
#include "client/xdg-decoration-unstable-v1-client-protocol.h"

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct zxdg_decoration_manager_v1 *decm;
static double t0 = -1;
static int conf_w, conf_h, have_conf;
static int stubborn, cells, once, once_done, own_w, own_h;
#define CELL_W 9
#define CELL_H 17
static struct wl_surface *own_surf;
static struct wl_buffer *own_buf;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
    else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name)) decm = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

static struct wl_buffer *buffer(int w, int h);
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
    (void)d;
    xdg_surface_ack_configure(xs, serial);
    int cw = have_conf ? conf_w : 0, ch = have_conf ? conf_h : 0;
    if (t0 >= 0 && have_conf) { printf("configure %.0f %d %d\n", now_ms() - t0, conf_w, conf_h); fflush(stdout); }
    have_conf = 0;
    int refuse = stubborn;
    if (t0 >= 0 && once && own_surf && cw > 0 && ch > 0 && (cw != own_w || ch != own_h)) {
        if (!once_done) once_done = refuse = 1;             /* the first size asked that isn't its own: refused once */
        else {
            if (own_buf) wl_buffer_destroy(own_buf);
            own_buf = buffer(cw, ch); own_w = cw; own_h = ch;
            wl_surface_attach(own_surf, own_buf, 0, 0);
            wl_surface_damage(own_surf, 0, 0, own_w, own_h);
            wl_surface_commit(own_surf);
        }
    }
    if (t0 >= 0 && refuse && own_surf && own_buf) {
        wl_surface_attach(own_surf, own_buf, 0, 0);
        wl_surface_damage(own_surf, 0, 0, own_w, own_h);
        wl_surface_commit(own_surf);
    }
    if (t0 >= 0 && cells && own_surf && cw >= CELL_W && ch >= CELL_H) {
        int w = cw - cw % CELL_W, h = ch - ch % CELL_H;
        if (w != own_w || h != own_h) {
            if (own_buf) wl_buffer_destroy(own_buf);
            own_buf = buffer(w, h); own_w = w; own_h = h;
        }
        wl_surface_attach(own_surf, own_buf, 0, 0);
        wl_surface_damage(own_surf, 0, 0, own_w, own_h);
        wl_surface_commit(own_surf);
    }
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    (void)d; (void)t; (void)st;
    conf_w = w; conf_h = h; have_conf = 1;
}
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };

static struct wl_buffer *buffer(int w, int h) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("droidplace-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < w * h; i++) px[i] = 0xff3ddc84u;        /* Android green */
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    munmap(px, (size_t)size);
    return b;
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: droidplace-client APP_ID W H HOLD_MS [ssd] [stubborn] [cells] [once]\n"); return 1; }
    int ssd = 0;
    for (int i = 5; i < argc; i++) { if (!strcmp(argv[i], "ssd")) ssd = 1; else if (!strcmp(argv[i], "stubborn")) stubborn = 1; else if (!strcmp(argv[i], "cells")) cells = 1; else if (!strcmp(argv[i], "once")) once = 1; }
    const char *app = argv[1];
    int W = atoi(argv[2]), H = atoi(argv[3]), hold = atoi(argv[4]);
    if (W < 1 || H < 1 || W > 8192 || H > 8192) return 1;
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "droidplace-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase) return 2;
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    struct wl_surface *surf = wl_compositor_create_surface(comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wmbase, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, "Android app");
    xdg_toplevel_set_app_id(top, app);
    if (ssd) {
        if (!decm) { fprintf(stderr, "droidplace-client: no xdg-decoration\n"); return 2; }
        struct zxdg_toplevel_decoration_v1 *deco = zxdg_decoration_manager_v1_get_toplevel_decoration(decm, top);
        zxdg_toplevel_decoration_v1_set_mode(deco, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    wl_surface_commit(surf);
    wl_display_roundtrip(dpy);                                  /* the first configure (its size the app's choice) */
    struct wl_buffer *b = buffer(W, H);
    own_surf = surf; own_buf = b; own_w = W; own_h = H;
    wl_surface_attach(surf, b, 0, 0);
    wl_surface_damage(surf, 0, 0, W, H);
    wl_surface_commit(surf);
    wl_display_flush(dpy);
    t0 = now_ms();
    printf("commit\n");
    fflush(stdout);
    /* only answers from here on: an idle Android app draws nothing until it is asked */
    while (now_ms() - t0 < hold) {
        while (wl_display_prepare_read(dpy) != 0) wl_display_dispatch_pending(dpy);
        wl_display_flush(dpy);
        struct pollfd p = { wl_display_get_fd(dpy), POLLIN, 0 };
        int left = (int)(hold - (now_ms() - t0)) + 1;
        if (poll(&p, 1, left > 0 ? left : 0) > 0) wl_display_read_events(dpy);
        else wl_display_cancel_read(dpy);
        if (wl_display_dispatch_pending(dpy) < 0) break;
    }
    wl_display_disconnect(dpy);
    return 0;
}
