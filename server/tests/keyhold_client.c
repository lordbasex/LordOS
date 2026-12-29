/* keyhold_client.c — a key held down in a Linux window, as a browser lives it (GitHub #484: "↓ goes down to the end of the
 * first page and gets stuck", "a click on the page is needed first"). lord-server sends one press and one release and
 * the app repeats on its own, so what can cut a held arrow short is anything that ends an app's repeater or starves it.
 * Against a headless build/lord-server-test with --test-hooks only (tests/keyhold_headless.sh): the keys are evdev
 * events of this computer's own keyboard, with the kernel's repeats (value 2), and this client does what Chromium and
 * Firefox do: it starts repeating after repeat_info's delay, asks wl_display.sync before each repeat and draws a new
 * frame for each. Checks, for ↓ and for ↑:
 *   - a new window has the keyboard without a click;
 *   - one press and one release reach it, and between them no leave, enter, keymap, repeat_info or modifiers event;
 *   - every repeat's sync is answered soon and none of its repeats is held back for long (GAP_MAX_MS), to the end, with
 *     its frames shown meanwhile;
 *   - the window's whole surface is on the display's work area (its bottom edge isn't under the Dock or off the display).
 * Prints ok/FAIL per check; exit 1 on a failure, 77 without the test hooks. */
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

#define KEY_UP 103
#define KEY_DOWN 108
#define HOLD_MS 4000
#define GAP_MAX_MS 700                          /* a loaded computer's; a repeat is due every 33 ms */

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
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

/* ---- the test hooks (src/testhooks.h): one connection, one command per message, "ok" or "err …" ---- */
static int th(const char *fmt, ...) {
    static int s = -1;
    char cmd[64], buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    if (s < 0) {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        if (!rt || (size_t)snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-test-hooks.sock", rt) >= sizeof a.sun_path) return -1;
        s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a)) return -1;
    }
    struct pollfd p = { s, POLLIN, 0 };
    ssize_t n = send(s, cmd, strlen(cmd), MSG_NOSIGNAL) >= 0 && poll(&p, 1, 10000) == 1 ? recv(s, buf, sizeof buf - 1, 0) : -1;
    if (n <= 0) return -1;
    buf[n] = 0;
    return strncmp(buf, "ok", 2) ? -1 : 0;
}

/* ---- the window ---- */
static struct wl_surface *surf;
static int W = 700, H = 500, pend_w, pend_h, configured, frames, frame_wanted, pointer_y = -1;

static struct wl_buffer *buffer(uint32_t color) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("keyhold-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < W * H; i++) px[i] = color;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, W, H, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    munmap(px, (size_t)size);
    return b;
}
static void b_release(void *d, struct wl_buffer *b) { (void)d; wl_buffer_destroy(b); }
static const struct wl_buffer_listener buf_l = { b_release };
static void f_done(void *d, struct wl_callback *cb, uint32_t t) { (void)d; (void)t; wl_callback_destroy(cb); frame_wanted = 0; frames++; }
static const struct wl_callback_listener frame_l = { f_done };
static void draw(void) {
    static unsigned n;
    struct wl_buffer *b = buffer(0xff203040u + (n++ % 64) * 0x020202u);
    wl_buffer_add_listener(b, &buf_l, NULL);
    if (!frame_wanted) { frame_wanted = 1; wl_callback_add_listener(wl_surface_frame(surf), &frame_l, NULL); }
    wl_surface_attach(surf, b, 0, 0);
    wl_surface_damage(surf, 0, 0, W, H);
    wl_surface_commit(surf);
}
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
    (void)d;
    xdg_surface_ack_configure(xs, serial);
    if (pend_w > 0 && pend_h > 0) { W = pend_w; H = pend_h; }
    configured++;
    draw();
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)st; pend_w = w; pend_h = h; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

/* ---- the pointer: only where its events land ---- */
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)serial; (void)x;
    pointer_y = s == surf ? wl_fixed_to_int(y) : -1;
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) { (void)d; (void)p; (void)serial; (void)s; pointer_y = -1; }
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)p; (void)t; (void)x; pointer_y = wl_fixed_to_int(y); }
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t b, uint32_t state) { (void)d; (void)p; (void)serial; (void)t; (void)b; (void)state; }
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) { (void)d; (void)p; (void)t; (void)a; (void)v; }
static const struct wl_pointer_listener ptr_l = { .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button, .axis = p_axis };

/* ---- the keyboard, as an app sees it, and the app's own repeater ---- */
static int kb_here, held, presses, releases, stray, rate = 25, delay = 600;
static char strays[160];
static int repeats, repeat_sync;                 /* repeats drawn; a sync waiting for its answer */
static double next_repeat, sync_sent, sync_worst, last_repeat, gap_worst;

static void note(const char *what) {
    if (!held) return;
    stray++;
    size_t l = strlen(strays);
    snprintf(strays + l, sizeof strays - l, "%s ", what);
}
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t size) { (void)d; (void)k; (void)f; (void)size; close(fd); note("keymap"); }
static void k_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) { (void)d; (void)k; (void)serial; (void)keys; kb_here = s == surf; note("enter"); }
static void k_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { (void)d; (void)k; (void)serial; (void)s; kb_here = 0; note("leave"); held = 0; }
static void k_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)serial; (void)t;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) { presses++; held = (int)key; next_repeat = now_ms() + delay; }
    else { releases++; if (held == (int)key) held = 0; }
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t a, uint32_t b, uint32_t c, uint32_t g) { (void)d; (void)k; (void)serial; (void)a; (void)b; (void)c; (void)g; note("modifiers"); }
static void k_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) { (void)d; (void)k; if (r > 0) { rate = r; delay = dl; } note("repeat_info"); }
static const struct wl_keyboard_listener kb_l = { k_keymap, k_enter, k_leave, k_key, k_mods, k_repeat };

static void s_done(void *d, struct wl_callback *cb, uint32_t v) {
    (void)d; (void)v;
    wl_callback_destroy(cb);
    repeat_sync = 0;
    double t = now_ms();
    if (t - sync_sent > sync_worst) sync_worst = t - sync_sent;
    if (!held) return;
    if (repeats++ && t - last_repeat > gap_worst) gap_worst = t - last_repeat;
    last_repeat = t;
    draw();
}
static const struct wl_callback_listener sync_l = { s_done };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
    else if (!strcmp(iface, wl_seat_interface.name)) seat = wl_registry_bind(r, name, &wl_seat_interface, 4);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

static void pump(int ms) {
    double end = now_ms() + ms;
    for (double t; (t = now_ms()) < end;) {
        if (held && !repeat_sync && t >= next_repeat) {
            repeat_sync = 1;
            sync_sent = t;
            next_repeat = t + 1000.0 / rate;
            wl_callback_add_listener(wl_display_sync(dpy), &sync_l, NULL);
        }
        wl_display_flush(dpy);
        struct pollfd p = { wl_display_get_fd(dpy), POLLIN, 0 };
        int left = (int)(end - now_ms());
        if (left < 1) left = 1;
        if (poll(&p, 1, left > 5 ? 5 : left) > 0 && wl_display_dispatch(dpy) < 0) { fprintf(stderr, "keyhold-client: connection lost\n"); exit(1); }
        else wl_display_dispatch_pending(dpy);
    }
}
static void own(int code, int value) { if (th("own 1 %d %d", code, value) || th("own 0 0 0")) { fprintf(stderr, "keyhold-client: the test hooks refused a key\n"); exit(1); } }

/* code held HOLD_MS with the kernel's repeats */
static void hold(int code, const char *name) {
    char what[96];
    presses = releases = stray = repeats = frames = 0;
    strays[0] = 0;
    sync_worst = last_repeat = gap_worst = 0;
    double t0 = now_ms();
    own(code, 1);
    pump(250);
    while (now_ms() < t0 + HOLD_MS) { own(code, 2); pump(33); }
    double up = now_ms();
    own(code, 0);
    pump(400);
    int due = (int)((up - t0 - delay) * rate / 1000);
    snprintf(what, sizeof what, "%s: one press and one release", name);
    check(what, presses == 1 && releases == 1, "%d and %d", presses, releases);
    snprintf(what, sizeof what, "%s: nothing between them that stops an app's repeat", name);
    check(what, !stray, "%s", strays);
    snprintf(what, sizeof what, "%s: the app's sync before each repeat is answered", name);
    check(what, repeats && sync_worst < GAP_MAX_MS, "the slowest took %.0f ms", sync_worst);
    snprintf(what, sizeof what, "%s: it repeats to the end", name);
    check(what, repeats > 10 && gap_worst < GAP_MAX_MS && up - last_repeat < GAP_MAX_MS, "%d of %d, %.0f ms between two, the last one %.0f ms before the release",
          repeats, due, gap_worst, up - last_repeat);
    snprintf(what, sizeof what, "%s: its frames are shown meanwhile", name);
    check(what, frames > 10, "%d frame callbacks", frames);
    printf("     %s: %d of %d repeats, %d frames, the slowest sync %.1f ms, the longest wait between two %.0f ms\n", name, repeats, due, frames, sync_worst, gap_worst);
}

int main(void) {
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "keyhold-client: no Wayland display\n"); return 2; }
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase || !seat) { fprintf(stderr, "keyhold-client: no compositor, shm, xdg_wm_base or seat\n"); return 2; }
    if (th("ptr 3 3")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    wl_pointer_add_listener(wl_seat_get_pointer(seat), &ptr_l, NULL);
    wl_keyboard_add_listener(wl_seat_get_keyboard(seat), &kb_l, NULL);
    surf = wl_compositor_create_surface(comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wmbase, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, "keyhold");
    xdg_toplevel_set_app_id(top, "keyhold");
    wl_surface_commit(surf);
    for (int i = 0; i < 100 && !(configured && kb_here); i++) pump(50);
    check("a new window has the keyboard without a click", kb_here, "configured %d times, no wl_keyboard.enter", configured);
    pump(500);
    xdg_toplevel_set_maximized(top);
    wl_surface_commit(surf);
    pump(1500);
    hold(KEY_UP, "Up");
    hold(KEY_DOWN, "Down");
    /* maximized, the last row of the app's surface is under the pointer somewhere above the display's bottom edge: nothing
     * of LordOS is over it and it isn't off the display */
    const char *sh = getenv("KEYHOLD_H"), *sw = getenv("KEYHOLD_W");
    int dh = sh ? atoi(sh) : 768, dw = sw ? atoi(sw) : 1366, best = -1, at = -1;
    for (int y = dh / 2; y < dh; y++) {          /* downwards: coming up from the Dock its magnified box would answer */
        pointer_y = -1;
        th("ptr %d %d", dw / 2, y);
        pump(40);
        if (pointer_y < 0) break;
        best = pointer_y; at = y;
    }
    printf("     the window's lowest row in reach: %d of %d, at y %d of %d\n", best, H, at, dh);
    check("maximized, its last row is on the display and not under the Dock", best >= H - 1, "the pointer reaches row %d of %d", best, H);
    check("still connected at the end", wl_display_get_error(dpy) == 0, "protocol error %d", wl_display_get_error(dpy));
    printf("%d checks, %d failed\n", checks, fails);
    wl_display_disconnect(dpy);
    return fails ? 1 : 0;
}
