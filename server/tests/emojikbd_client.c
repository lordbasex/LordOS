/* emojikbd_client.c — the emoji and clipboard panels over an isolated LordOS app take the keyboard (E-1, QA Round 7 and 8).
 *
 * An isolated app (`lord-server --app <id>`) reaches the desktop as a Wayland window, the same as a Linux app. The emoji
 * panel (sdk/emoji.jsx) lives in the popover layer, which does not take the keys by itself, so with Calendar in front
 * what the person typed to search an emoji went to Calendar's own field, the arrows moved the calendar and Escape
 * never closed the panel. Now the panel holds the keyboard (runtime holdKeyboard) while it shows: the app loses the
 * Wayland keyboard focus, gets none of what is typed into the panel, and has it back as soon as the panel closes.
 *
 * Against a headless build/lord-server-test with --test-hooks (tests/emojikbd_headless.sh), keys typed through the hooks
 * the way a real keyboard's go (wl.c's routing, never the theme's __lordKey). One window of this client with
 * app_id "calendar". Checks, as the app sees them (wl_keyboard enter, leave and key):
 *   - the window has the keys and a letter reaches it;
 *   - ❖⌃Space opens the panel: the window loses the keys; "sol", an arrow and Backspace reach it not at all;
 *   - Escape closes the panel: the window has the keys again and a letter reaches it;
 *   - ❖. opens it again and ❖. closes it: the keys come back too;
 *   - opened again, "sol" and Return pick the first result: the panel closes and the emoji is pasted into the window
 *     (Ctrl+V reaches it, so the keys were back before the paste was tried), and no letter of "sol" reached it;
 *   - the clipboard panel (❖⇧V) the same: the window loses the keys, gets none of "hel" and an arrow, has them back after
 *     Escape, and its pick of the latest item reaches the window as Ctrl+V with no letter of the search;
 *   - the control: the window closes, a LordOS window of the shell's own process is in front, and the panel still types
 *     the picked emoji into that window's field.
 * The shell's side (the panels' fields got "sol" and "hel", the LordOS window's field got the letter and the emoji) is
 * checked by the script in shell.log. A password field typed outside JavaScript can't be had here (the hooks' keys are
 * a remote desktop's, which never type into one): tests/panel_secret_scene.mjs covers the panels over it.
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

#define KEY_ESC 1
#define KEY_BACKSPACE 14
#define KEY_O 24
#define KEY_ENTER 28
#define KEY_LEFTCTRL 29
#define KEY_A 30
#define KEY_S 31
#define KEY_L 38
#define KEY_V 47
#define KEY_X 45
#define KEY_E 18
#define KEY_LEFTSHIFT 42
#define KEY_H 35
#define KEY_B 48
#define KEY_DOT 52
#define KEY_SPACE 57
#define KEY_DOWN 108
#define KEY_LEFTMETA 125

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

/* ---- the window ---- */
static struct wl_surface *surf;
static struct xdg_surface *xs;
static struct xdg_toplevel *top;
static int win_w = 520, win_h = 380, pend_w, pend_h, configured;

static struct wl_buffer *buffer(int W, int H) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("emojikbd-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < W * H; i++) px[i] = 0xff3070c0u;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, W, H, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    munmap(px, (size_t)size);
    return b;
}
static void xs_configure(void *d, struct xdg_surface *x, uint32_t serial) {
    (void)d;
    xdg_surface_ack_configure(x, serial);
    if (pend_w > 0 && pend_h > 0) { win_w = pend_w; win_h = pend_h; }
    configured++;
    wl_surface_attach(surf, buffer(win_w, win_h), 0, 0);
    wl_surface_damage(surf, 0, 0, win_w, win_h);
    wl_surface_commit(surf);
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)st; pend_w = w; pend_h = h; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

/* ---- the keyboard, as the app sees it: every key pressed while it had the focus ---- */
static int has_keys, presses, v_presses, sol_presses;
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t size) { (void)d; (void)k; (void)f; (void)size; close(fd); }
static void k_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) { (void)d; (void)k; (void)serial; (void)keys; has_keys = s == surf; }
static void k_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { (void)d; (void)k; (void)serial; (void)s; has_keys = 0; }
static void k_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)serial; (void)t;
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    presses++;
    if (key == KEY_V) v_presses++;
    if (key == KEY_S || key == KEY_O || key == KEY_L) sol_presses++;
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t a, uint32_t b, uint32_t c, uint32_t g) { (void)d; (void)k; (void)serial; (void)a; (void)b; (void)c; (void)g; }
static void k_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t delay) { (void)d; (void)k; (void)r; (void)delay; }
static const struct wl_keyboard_listener kb_l = { k_keymap, k_enter, k_leave, k_key, k_mods, k_repeat };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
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
        if (poll(&p, 1, left > 40 ? 40 : left) > 0 && wl_display_dispatch(dpy) < 0) { fprintf(stderr, "emojikbd-client: connection lost\n"); exit(1); }
        else wl_display_dispatch_pending(dpy);
    }
}
static int wait_until(int *flag, int want, int ms) {
    double end = now_ms() + ms;
    while (!!*flag != want && now_ms() < end) pump(30);
    return !!*flag == want;
}
static void step(const char *fmt, ...) {
    char b[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (th("%s", b)) { fprintf(stderr, "emojikbd-client: the test hooks refused \"%s\"\n", b); exit(1); }
    pump(40);
}
static void tap(int code) { step("key %d 1", code); step("key %d 0", code); pump(120); }
static void chord(int m1, int m2, int code) {
    step("key %d 1", m1);
    if (m2) step("key %d 1", m2);
    tap(code);
    if (m2) step("key %d 0", m2);
    step("key %d 0", m1);
    pump(600);                                  /* the panel mounts (or goes) and the shell moves the keys */
}
static void type_sol(void) { tap(KEY_S); tap(KEY_O); tap(KEY_L); pump(400); }

int main(void) {
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "emojikbd-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase || !seat) { fprintf(stderr, "emojikbd-client: no compositor, shm, xdg_wm_base or seat\n"); return 2; }
    if (th("ptr 3 3")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
    wl_keyboard_add_listener(kb, &kb_l, NULL);

    surf = wl_compositor_create_surface(comp);
    xs = xdg_wm_base_get_xdg_surface(wmbase, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, "Calendar");
    xdg_toplevel_set_app_id(top, "calendar");
    wl_surface_commit(surf);
    check("the window is mapped", wait_until(&configured, 1, 4000), "never configured");
    check("the window has the keys", wait_until(&has_keys, 1, 4000), "no wl_keyboard.enter");
    presses = 0;
    tap(KEY_A);
    pump(200);
    check("a letter reaches the window", presses == 1, "%d presses", presses);

    /* ❖⌃Space, then what the person types to search */
    chord(KEY_LEFTMETA, KEY_LEFTCTRL, KEY_SPACE);
    check("the emoji panel (❖⌃Space) takes the keys from the window", wait_until(&has_keys, 0, 2000), "the window kept them");
    presses = 0;
    type_sol();
    tap(KEY_DOWN);
    tap(KEY_BACKSPACE);
    tap(KEY_L);
    pump(300);
    check("nothing typed into the panel reaches the window", presses == 0, "%d presses reached it", presses);

    /* Escape closes it: the keys go back */
    tap(KEY_ESC);
    check("Escape closes the panel and the window has the keys again", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    presses = 0;
    tap(KEY_B);
    pump(200);
    check("a letter reaches the window again", presses == 1, "%d presses", presses);

    /* ❖. opens it, ❖. again closes it */
    chord(KEY_LEFTMETA, 0, KEY_DOT);
    check("❖. opens the panel and takes the keys", wait_until(&has_keys, 0, 2000), "the window kept them");
    chord(KEY_LEFTMETA, 0, KEY_DOT);
    check("❖. again closes it and gives them back", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");

    /* opened again: "sol" and Return pick the first result, pasted into the window */
    chord(KEY_LEFTMETA, KEY_LEFTCTRL, KEY_SPACE);
    check("the panel takes the keys once more", wait_until(&has_keys, 0, 2000), "the window kept them");
    presses = v_presses = sol_presses = 0;
    type_sol();
    tap(KEY_ENTER);
    check("Return picks an emoji: the window has the keys back", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    pump(800);
    check("the pick is pasted into the window (Ctrl+V reached it)", v_presses == 1, "%d V presses", v_presses);
    check("no letter of the search reached the window", sol_presses == 0, "%d of s, o, l", sol_presses);

    /* the clipboard panel the same way: its search is LordOS's, its pick pasted into the window, Escape gives back. ❖⇧V,
     * its full panel: over a Linux window ❖V is that app's paste (Flow's ❖ → Ctrl, wl.c send_remapped); over an isolated
     * app ❖V opens the quick panel, which holds the keyboard the same way (sdk/clipboard.js) */
    chord(KEY_LEFTMETA, KEY_LEFTSHIFT, KEY_V);
    check("the clipboard panel (❖⇧V) takes the keys from the window", wait_until(&has_keys, 0, 2000), "the window kept them");
    presses = 0;
    tap(KEY_H); tap(KEY_E); tap(KEY_L);
    tap(KEY_DOWN);
    pump(300);
    check("nothing typed into the clipboard panel reaches the window", presses == 0, "%d presses reached it", presses);
    tap(KEY_ESC);
    check("Escape closes the clipboard panel and the window has the keys again", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    presses = 0;
    tap(KEY_B);
    pump(200);
    check("a letter reaches the window after the clipboard panel", presses == 1, "%d presses", presses);
    chord(KEY_LEFTMETA, KEY_LEFTSHIFT, KEY_V);
    check("the clipboard panel takes the keys once more", wait_until(&has_keys, 0, 2000), "the window kept them");
    presses = v_presses = 0;
    tap(KEY_H); tap(KEY_E); tap(KEY_L);
    pump(300);
    int typed = presses;
    tap(KEY_ENTER);
    check("Return picks the item: the window has the keys back", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    pump(800);
    check("the item is pasted into the window (Ctrl+V reached it)", v_presses == 1, "%d V presses", v_presses);
    check("no letter of the clipboard search reached the window", typed == 0, "%d presses", typed);

    check("still connected", wl_display_get_error(dpy) == 0, "protocol error %d", wl_display_get_error(dpy));

    /* the control: the client's window closes and the LordOS window the test theme opened under it is in front; the
     * panel over it types into its field as before (the script checks the field's changes in shell.log) */
    xdg_toplevel_destroy(top);
    xdg_surface_destroy(xs);
    wl_surface_destroy(surf);
    surf = NULL;
    pump(1000);
    tap(KEY_X);
    pump(300);
    chord(KEY_LEFTMETA, KEY_LEFTCTRL, KEY_SPACE);
    presses = 0;
    type_sol();
    tap(KEY_ENTER);
    pump(800);
    check("with no window of the client, none of its keys arrive", presses == 0, "%d presses", presses);


    wl_display_roundtrip(dpy);
    check("still connected at the end", wl_display_get_error(dpy) == 0, "protocol error %d", wl_display_get_error(dpy));
    printf("%d checks, %d failed\n", checks, fails);
    wl_display_disconnect(dpy);
    return fails ? 1 : 0;
}
