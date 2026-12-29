/* lastpress_client.c — one window that says what reaches it (tests/lastpress_headless.py): "pid N", "mapped", and then
 * "in", "out", "press", "release", "focus", "blur", "key", "touch" and "lift", a line each. Arguments: the window's
 * title, width and height. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"

static int W = 420, H = 300;

static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct wl_seat *seat;
static struct wl_surface *surf;
static int drawn;

static void draw(void) {
    int size = W * H * 4, fd = memfd_create("lastpress-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < W * H; i++) px[i] = 0xff30a050u;
    munmap(px, (size_t)size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    wl_surface_attach(surf, wl_shm_pool_create_buffer(pool, 0, W, H, W * 4, WL_SHM_FORMAT_XRGB8888), 0, 0);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_damage(surf, 0, 0, W, H);
}
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
    (void)d;
    xdg_surface_ack_configure(xs, serial);
    if (!drawn) draw();
    wl_surface_commit(surf);
    if (!drawn) puts("mapped");
    drawn = 1;
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static const struct xdg_toplevel_listener top_l = { .configure = top_configure, .close = top_close };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

static void p_enter(void *d, struct wl_pointer *p, uint32_t n, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)p; (void)n; (void)s; (void)x; (void)y; puts("in"); }
static void p_leave(void *d, struct wl_pointer *p, uint32_t n, struct wl_surface *s) { (void)d; (void)p; (void)n; (void)s; puts("out"); }
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)p; (void)t; (void)x; (void)y; }
static void p_button(void *d, struct wl_pointer *p, uint32_t n, uint32_t t, uint32_t b, uint32_t st) { (void)d; (void)p; (void)n; (void)t; (void)b; puts(st ? "press" : "release"); }
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) { (void)d; (void)p; (void)t; (void)a; (void)v; }
static const struct wl_pointer_listener ptr_l = { .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button, .axis = p_axis };
static void k_map(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t n) { (void)d; (void)k; (void)f; (void)n; close(fd); }
static void k_enter(void *d, struct wl_keyboard *k, uint32_t n, struct wl_surface *s, struct wl_array *a) { (void)d; (void)k; (void)n; (void)s; (void)a; puts("focus"); }
static void k_leave(void *d, struct wl_keyboard *k, uint32_t n, struct wl_surface *s) { (void)d; (void)k; (void)n; (void)s; puts("blur"); }
static void k_key(void *d, struct wl_keyboard *k, uint32_t n, uint32_t t, uint32_t c, uint32_t st) { (void)d; (void)k; (void)n; (void)t; (void)c; if (st == 1) puts("key"); }
static void k_mods(void *d, struct wl_keyboard *k, uint32_t n, uint32_t a, uint32_t b, uint32_t c, uint32_t g) { (void)d; (void)k; (void)n; (void)a; (void)b; (void)c; (void)g; }
static const struct wl_keyboard_listener kbd_l = { .keymap = k_map, .enter = k_enter, .leave = k_leave, .key = k_key, .modifiers = k_mods };

static struct wl_touch *touch;
static void t_down(void *d, struct wl_touch *t, uint32_t n, uint32_t tm, struct wl_surface *s, int32_t id, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)t; (void)n; (void)tm; (void)s; (void)id; (void)x; (void)y; puts("touch"); }
static void t_up(void *d, struct wl_touch *t, uint32_t n, uint32_t tm, int32_t id) { (void)d; (void)t; (void)n; (void)tm; (void)id; puts("lift"); }
static void t_motion(void *d, struct wl_touch *t, uint32_t tm, int32_t id, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)t; (void)tm; (void)id; (void)x; (void)y; }
static void t_none(void *d, struct wl_touch *t) { (void)d; (void)t; }
static const struct wl_touch_listener tch_l = { .down = t_down, .up = t_up, .motion = t_motion, .frame = t_none, .cancel = t_none };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d; (void)ver;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name)) seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

int main(int argc, char **argv) {
    if (argc > 3) { W = atoi(argv[2]); H = atoi(argv[3]); }
    if (W < 1 || H < 1 || W > 2000 || H > 2000) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "lastpress-client: no Wayland display\n"); return 2; }
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase || !seat) { fprintf(stderr, "lastpress-client: something is missing\n"); return 2; }
    printf("pid %d\n", (int)getpid());
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    wl_pointer_add_listener(wl_seat_get_pointer(seat), &ptr_l, NULL);
    wl_keyboard_add_listener(wl_seat_get_keyboard(seat), &kbd_l, NULL);
    touch = wl_seat_get_touch(seat);
    wl_touch_add_listener(touch, &tch_l, NULL);
    surf = wl_compositor_create_surface(comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wmbase, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, argc > 1 ? argv[1] : "window");
    xdg_toplevel_set_app_id(top, "lastpress-client");
    wl_surface_commit(surf);
    while (wl_display_dispatch(dpy) >= 0) { }
    return 0;
}
