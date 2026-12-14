/* hitregion_client.c — the UI's hit test follows a window's input region (server/src/ui/paint.c hit(), wl.c
 * node_surface_takes). A window whose toplevel is larger than its input region (Waydroid's multi-window mode draws every
 * Android app as a display-sized transparent toplevel whose input region is only the task's rectangle; a GTK window's
 * shadow; any shaped client) must not take the clicks meant for the windows under it. Against a headless
 * build/lord-server-test with --test-hooks (tests/hitregion_headless.sh): the hooks' socket moves the pointer and presses
 * the buttons. Two windows of this client:
 *   B: an opaque 400 × 300 window, mapped first;
 *   A: a transparent window mapped over it (the theme places it a little down and right of B), first with no input region (its whole box takes input), then with an
 *      input region of a small rectangle over B's top left corner, and a 60 × 40 subsurface (no region of its own)
 *      over B's bottom right part.
 * Checks, as the app sees them:
 *   - with no region, a click over B's middle is A's (the box takes the pointer, as before);
 *   - with the region: a click inside it is A's even though B lies under it;
 *   - a click on A's subsurface outside the region is the subsurface's;
 *   - a click outside the region, over B, reaches B and B is never left without the press;
 *   - a click outside the region and outside B goes to neither window (the desktop's).
 * The window's region is one that was emptied and filled again for 100000 frames first (Android's composer keeps one
 * wl_region and rebuilds it on every frame; lord-server kept every request and disconnected the app at the 16384th), so
 * the checks above are also about what such a region ends up as; and a second connection whose region only grows is
 * still refused at the limit ("no memory") without this one or lord-server noticing.
 * "ssd" as first argument asks for server-side decorations (xdg-decoration): the theme's title bar and border are a
 * frame up to 64 px bigger than A's surface, which lets the point through too.
 * Prints ok/FAIL per check; exit 1 on a failure, 77 without the test hooks. */
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"
#include "client/xdg-decoration-unstable-v1-client-protocol.h"

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_subcompositor *subcomp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct zxdg_decoration_manager_v1 *decm;
static struct wl_seat *seat;
static int fails, checks;

static void check(const char *what, int ok, const char *fmt, ...) {
    checks++;
    char detail[200] = "";
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof detail, fmt, ap);
    va_end(ap);
    if (ok) printf("ok   %s\n", what);
    else { fails++; printf("FAIL %s: %s\n", what, detail); }
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* ---- the test hooks (src/testhooks.h): one command per connection, "ok" or "err …" ---- */
static int th(const char *fmt, ...) {
    char cmd[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (!rt || (size_t)snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-test-hooks.sock", rt) >= sizeof a.sun_path) return -1;
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    char buf[64];
    struct pollfd p = { s, POLLIN, 0 };
    ssize_t n = -1;
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, cmd, strlen(cmd), MSG_NOSIGNAL) >= 0 && poll(&p, 1, 3000) == 1)
        n = recv(s, buf, sizeof buf - 1, 0);
    close(s);
    if (n <= 0) return -1;
    buf[n] = 0;
    return strncmp(buf, "ok", 2) ? -1 : 0;
}

/* ---- the windows ---- */
typedef struct {
    struct wl_surface *surf;
    struct xdg_surface *xs;
    struct xdg_toplevel *top;
    int w, h, pw, ph, configured;
    uint32_t color;
} Win;
static Win wa, wb;
static struct wl_surface *sub_surf;     /* A's subsurface */

static struct wl_buffer *buffer(int W, int H, uint32_t color, uint32_t fmt) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("hitregion-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < W * H; i++) px[i] = color;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, W, H, stride, fmt);
    wl_shm_pool_destroy(pool);
    close(fd);
    munmap(px, (size_t)size);
    return b;
}
static void draw(Win *w) {
    /* A: fully transparent (ARGB with alpha 0), as Waydroid's display-sized windows are outside the task */
    wl_surface_attach(w->surf, buffer(w->w, w->h, w->color, w == &wa ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888), 0, 0);
    wl_surface_damage(w->surf, 0, 0, w->w, w->h);
    wl_surface_commit(w->surf);
}
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
    Win *w = d;
    xdg_surface_ack_configure(xs, serial);
    if (w->pw > 0 && w->ph > 0) { w->w = w->pw; w->h = w->ph; }
    w->configured++;
    draw(w);
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    (void)t; (void)st;
    Win *win = d;
    win->pw = w;
    win->ph = h;
}
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

static void make_window(Win *w, int W, int H, uint32_t color, const char *title, int ssd) {
    w->w = W; w->h = H; w->pw = w->ph = 0; w->color = color;
    w->surf = wl_compositor_create_surface(comp);
    w->xs = xdg_wm_base_get_xdg_surface(wmbase, w->surf);
    xdg_surface_add_listener(w->xs, &xs_l, w);
    w->top = xdg_surface_get_toplevel(w->xs);
    xdg_toplevel_add_listener(w->top, &top_l, w);
    xdg_toplevel_set_title(w->top, title);
    xdg_toplevel_set_app_id(w->top, "hitregion-client");
    if (ssd && decm) {
        struct zxdg_toplevel_decoration_v1 *d = zxdg_decoration_manager_v1_get_toplevel_decoration(decm, w->top);
        zxdg_toplevel_decoration_v1_set_mode(d, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    wl_surface_commit(w->surf);
}

/* ---- the pointer, as the app sees it ---- */
static struct wl_surface *ptr_on;       /* the surface the pointer is on (NULL: none of ours) */
static double lx, ly;                   /* where on it */
static int presses_a, presses_b, presses_sub;
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)serial;
    ptr_on = s;
    lx = wl_fixed_to_double(x);
    ly = wl_fixed_to_double(y);
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
    (void)d; (void)p; (void)serial;
    if (ptr_on == s) ptr_on = NULL;
}
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)t;
    lx = wl_fixed_to_double(x);
    ly = wl_fixed_to_double(y);
}
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t b, uint32_t state) {
    (void)d; (void)p; (void)serial; (void)t; (void)b;
    if (state != WL_POINTER_BUTTON_STATE_PRESSED) return;
    if (ptr_on == wa.surf) presses_a++;
    else if (ptr_on == wb.surf) presses_b++;
    else if (ptr_on && ptr_on == sub_surf) presses_sub++;
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) { (void)d; (void)p; (void)t; (void)a; (void)v; }
static void p_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void p_source(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void p_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d; (void)p; (void)t; (void)a; }
static void p_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) { (void)d; (void)p; (void)a; (void)v; }
static const struct wl_pointer_listener ptr_l = { .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button, .axis = p_axis,
    .frame = p_frame, .axis_source = p_source, .axis_stop = p_stop, .axis_discrete = p_discrete };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_subcompositor_interface.name)) subcomp = wl_registry_bind(r, name, &wl_subcompositor_interface, 1);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
    else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name)) decm = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name)) seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

static void pump(int ms) {
    double end = now_ms() + ms;
    while (now_ms() < end) {
        wl_display_flush(dpy);
        struct pollfd p = { wl_display_get_fd(dpy), POLLIN, 0 };
        int left = (int)(end - now_ms());
        if (left < 1) left = 1;
        if (poll(&p, 1, left > 40 ? 40 : left) > 0 && wl_display_dispatch(dpy) < 0) { fprintf(stderr, "hitregion-client: connection lost\n"); exit(1); }
        else wl_display_dispatch_pending(dpy);
    }
}
static int wait_for(int *flag, int ms) {
    double end = now_ms() + ms;
    while (!*flag && now_ms() < end) pump(30);
    return *flag;
}
static void step(const char *fmt, ...) {
    char cmd[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    if (th("%s", cmd)) { fprintf(stderr, "hitregion-client: the test hooks refused \"%s\"\n", cmd); exit(1); }
    pump(60);
}
/* the pointer to (x, y), from a corner so it enters again; then a left click there */
static void move(int x, int y) { step("ptr 2 2"); pump(80); step("ptr %d %d", x, y); pump(250); }
static void click(int x, int y) {
    move(x, y);
    presses_a = presses_b = presses_sub = 0;
    step("btn 0 1");
    step("btn 0 0");
    pump(300);
}

/* frames of subtract(everything) + the frame's rectangles on one wl_region; the last frame adds (x, y, w, h) alone.
 * 0, or the connection's error. */
static int refill(struct wl_region *rg, int x, int y, int w, int h) {
    for (int f = 0; f < 100000; f++) {
        wl_region_subtract(rg, 0, 0, INT32_MAX, INT32_MAX);
        if (f == 99999) wl_region_add(rg, x, y, w, h);
        else {
            wl_region_add(rg, f % 300, (f * 7) % 200, 40 + f % 90, 30 + f % 50);
            wl_region_add(rg, (f * 3) % 500, f % 400, 25, 60);
        }
        if (f % 500 == 499 && wl_display_roundtrip(dpy) < 0) return wl_display_get_error(dpy) ? wl_display_get_error(dpy) : -1;
    }
    if (wl_display_roundtrip(dpy) < 0) return wl_display_get_error(dpy) ? wl_display_get_error(dpy) : -1;
    return 0;
}
static void reg2_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)ver;
    if (!strcmp(iface, wl_compositor_interface.name)) *(struct wl_compositor **)d = wl_registry_bind(r, name, &wl_compositor_interface, 4);
}
static const struct wl_registry_listener reg2_l = { reg2_global, reg_remove };

int main(int argc, char **argv) {
    int ssd = argc > 1 && !strcmp(argv[1], "ssd");
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "hitregion-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !subcomp || !shm || !wmbase || !seat) { fprintf(stderr, "hitregion-client: no compositor, subcompositor, shm, xdg_wm_base or seat\n"); return 2; }
    if (th("ptr 2 2")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    struct wl_pointer *ptr = wl_seat_get_pointer(seat);
    wl_pointer_add_listener(ptr, &ptr_l, NULL);

    /* B first: find its top left on screen by putting the pointer over it */
    make_window(&wb, 400, 300, 0xff30a050u, "below", ssd);
    check("B is mapped", wait_for(&wb.configured, 4000), "never configured");
    pump(800);
    static const int pts[][2] = { { 640, 400 }, { 600, 380 }, { 680, 430 }, { 560, 340 }, { 720, 470 } };
    int bx = -1, by = -1;
    for (size_t i = 0; i < sizeof pts / sizeof *pts && bx < 0; i++) {
        move(pts[i][0], pts[i][1]);
        if (ptr_on == wb.surf && lx > 60 && ly > 60 && lx < wb.w - 60 && ly < wb.h - 60) { bx = pts[i][0] - (int)lx; by = pts[i][1] - (int)ly; }
    }
    check("the pointer finds B", bx >= 0, "it never entered B's middle");
    if (bx < 0) { printf("%d checks, %d failed\n", checks, fails); return 1; }
    const int bmx = bx + wb.w / 2, bmy = by + wb.h / 2;         /* B's middle on screen */

    /* A over it: large, transparent, no input region yet */
    make_window(&wa, 1000, 660, 0x00000000u, "above", ssd);
    check("A is mapped", wait_for(&wa.configured, 4000), "never configured");
    pump(800);
    click(bmx, bmy);
    check("no region: a click over B's middle is A's (its whole box takes input)", ptr_on == wa.surf && presses_a == 1 && presses_b == 0,
          "A %d, B %d presses, pointer on %s", presses_a, presses_b, ptr_on == wa.surf ? "A" : ptr_on == wb.surf ? "B" : "neither");
    if (ptr_on != wa.surf) { printf("A does not cover B's middle: placement not as expected\n%d checks, %d failed\n", checks, fails); return 1; }
    const int ax = bmx - (int)lx, ay = bmy - (int)ly;           /* A's top left on screen */

    /* the region: 120 × 80 over B's top left corner (20 px in); the subsurface: 60 × 40 over B's bottom right part */
    const int rx = bx + 20 - ax, ry = by + 20 - ay, rw = 120, rh = 80;
    const int sx = bx + wb.w - 100 - ax, sy = by + wb.h - 70 - ay;
    /* A wl_region kept for the window's whole life and rebuilt on every frame, as Android's composer does it: subtract
     * everything, add the frame's rectangles. Every request used to stay in lord-server's list, and the app was
     * disconnected ("no memory") at the 16384th. First one the subtract empties, then the window's: with a rectangle
     * the subtract does not reach (off the surface), so its list is compacted again and again. The last frame adds the
     * region the checks below are about. */
    struct wl_region *scratch = wl_compositor_create_region(comp);
    int lost = refill(scratch, rx, ry, rw, rh);
    wl_region_destroy(scratch);
    check("a region emptied and filled again 100000 times: still connected", !lost, "protocol error %d", lost);
    struct wl_region *rg = wl_compositor_create_region(comp);
    wl_region_add(rg, -60, -60, 8, 8);
    lost = refill(rg, rx, ry, rw, rh);
    check("a region it cannot empty, filled again 100000 times: still connected", !lost, "protocol error %d", lost);
    if (lost) { printf("%d checks, %d failed\n", checks, fails); return 1; }
    wl_surface_set_input_region(wa.surf, rg);
    wl_region_destroy(rg);
    sub_surf = wl_compositor_create_surface(comp);
    struct wl_subsurface *sub = wl_subcompositor_get_subsurface(subcomp, sub_surf, wa.surf);
    wl_subsurface_set_position(sub, sx, sy);
    wl_subsurface_set_desync(sub);
    wl_surface_attach(sub_surf, buffer(60, 40, 0xffc04030u, WL_SHM_FORMAT_XRGB8888), 0, 0);
    wl_surface_damage(sub_surf, 0, 0, 60, 40);
    wl_surface_commit(sub_surf);
    draw(&wa);                                                  /* the region and the subsurface's place with A's commit */
    pump(600);

    click(ax + rx + rw / 2, ay + ry + rh / 2);
    check("inside the region: A's, though B lies under it", presses_a == 1 && presses_b == 0,
          "A %d, B %d presses", presses_a, presses_b);
    click(ax + sx + 30, ay + sy + 20);
    check("on A's subsurface, outside the region: the subsurface's", presses_sub == 1 && presses_a == 0 && presses_b == 0,
          "subsurface %d, A %d, B %d presses", presses_sub, presses_a, presses_b);
    /* outside the region and away from B: nobody's (the desktop's). Before B is raised by the next click. */
    int ex = -1, ey = bmy;
    if (ax + wa.w - (bx + wb.w) >= 12) ex = (ax + wa.w + bx + wb.w) / 2;     /* the strip of A right of B */
    else if (bx - ax >= 12) ex = (ax + bx) / 2;                             /* or left of it */
    if (ey < ay + 10) ey = ay + 10;
    if (ey > ay + wa.h - 10) ey = ay + wa.h - 10;
    if (ex >= 0) {
        click(ex, ey);
        check("outside the region and off B: neither window's", presses_a == 0 && presses_b == 0 && ptr_on == NULL,
              "A %d, B %d presses, pointer on %s", presses_a, presses_b, ptr_on == wa.surf ? "A" : ptr_on == wb.surf ? "B" : "neither");
    } else check("A reaches past B's side", 0, "A at (%d, %d) %d × %d, B at (%d, %d) %d × %d", ax, ay, wa.w, wa.h, bx, by, wb.w, wb.h);
    click(bmx, bmy);
    check("outside the region, over B: B's (the click reaches the window below)", ptr_on == wb.surf && presses_b == 1 && presses_a == 0,
          "A %d, B %d presses, pointer on %s", presses_a, presses_b, ptr_on == wa.surf ? "A" : ptr_on == wb.surf ? "B" : "neither");

    /* a client that only makes a region grow (single pixels on a diagonal, nothing to compact) is still refused at the
     * limit, on a connection of its own; this one and lord-server go on */
    {
        struct wl_display *d2 = wl_display_connect(NULL);
        struct wl_compositor *comp2 = NULL;
        struct wl_registry *reg2 = d2 ? wl_display_get_registry(d2) : NULL;
        if (reg2) wl_registry_add_listener(reg2, &reg2_l, &comp2);
        if (d2) wl_display_roundtrip(d2);
        check("a second connection", d2 && comp2, "no display or no wl_compositor");
        if (d2 && comp2) {
            struct wl_region *big = wl_compositor_create_region(comp2);
            int at_limit = -1;
            for (int i = 0; i < 16384; i++) {
                wl_region_add(big, 2 * i, 2 * i, 1, 1);
                if (i % 2048 == 2047 && wl_display_roundtrip(d2) < 0) { at_limit = i; break; }
            }
            check("16384 rectangles that cannot be joined: accepted", at_limit < 0 && wl_display_get_error(d2) == 0, "lost after %d, error %d", at_limit, wl_display_get_error(d2));
            wl_region_add(big, -5, -5, 1, 1);
            int r = wl_display_roundtrip(d2);
            check("one more: refused with \"no memory\"", r < 0 && wl_display_get_error(d2) == ENOMEM, "roundtrip %d, error %d", r, wl_display_get_error(d2));
        }
        if (d2) wl_display_disconnect(d2);
    }

    wl_display_roundtrip(dpy);
    check("still connected at the end", wl_display_get_error(dpy) == 0, "protocol error %d", wl_display_get_error(dpy));
    printf("%d checks, %d failed\n", checks, fails);
    wl_display_disconnect(dpy);
    return fails ? 1 : 0;
}
