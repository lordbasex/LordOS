/* emojikbd_client.c — the emoji and clipboard panels over an isolated LordOS app take the keyboard (E-1, QA Round 7 and 8),
 * and their pick lands in it as a paste (E-2, QA Round 9).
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
 *   - each paste is a paste for both kinds of client (E-2): one that reads Ctrl from wl_keyboard.modifiers (GTK, Qt) and
 *     one that follows Ctrl's own key (an isolated app, app/appclient.c; Android's windows), which saw a bare V and typed
 *     "v"; Ctrl is up again both ways after it, and the selection the window is offered holds the pick;
 *   - a Qt-like field (zwp_text_input_v3 enabled, so the shell's input method has it as 'linux'): the emoji pick is
 *     pasted the same way (it went to the shell as a typed key before, and wasn't even copied: FeatherPad got nothing);
 *   - Flow's ❖ → Ctrl (wl.c send_remapped), which Android's windows get too: ❖C is Ctrl+C for both kinds of client, and
 *     ❖C held then ❖V presses Ctrl's key once, held until the last remapped key is released;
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
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"
#include "client/text-input-unstable-v3-client-protocol.h"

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
#define KEY_U 22
#define KEY_C 46
#define KEY_M 50
#define KEY_T 20
#define KEY_N 49
#define KEY_B 48
#define KEY_DOT 52
#define KEY_SPACE 57
#define KEY_DOWN 108
#define KEY_LEFTMETA 125
#define KEY_RIGHTCTRL 97

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct wl_seat *seat;
static struct wl_data_device_manager *ddm;
static struct zwp_text_input_manager_v3 *tim;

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

/* ---- the keyboard, as the app sees it: every key pressed while it had the focus ----
 * Ctrl is followed the two ways clients do (E-2, QA Round 9): from wl_keyboard.modifiers, as GTK and Qt read it
 * (mods_ctrl), and from Ctrl's own key events, as an isolated LordOS app does (app/appclient.c: "held modifiers come
 * from the keys themselves", its state reset at each enter) and Android's windows (keys_ctrl). A V is a paste for a
 * client of either kind only when its own Ctrl is held; otherwise that client types a bare "v". */
static int has_keys, presses, v_presses, sol_presses;
static int mods_ctrl, keys_ctrl, paste_mods, paste_keys, bare_v_mods, bare_v_keys;
static int copy_mods, copy_keys, bare_c_keys, ctrl_key_presses;
/* Android-like (argv "android"): like Android's composer, the client takes each selection as it is offered, a while
 * later (fetch_due), into its own copy, and a Ctrl+V pastes that copy, never asking at the time */
static int android_mode;
static double fetch_due;
static char own_copy[256];
static char pasted[8][256];
static int npasted;
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t size) { (void)d; (void)k; (void)f; (void)size; close(fd); }
static void k_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {
    (void)d; (void)k; (void)serial; (void)keys;
    has_keys = s == surf;
    keys_ctrl = 0;                              /* as appclient.c k_enter: keys released meanwhile */
}
static void k_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { (void)d; (void)k; (void)serial; (void)s; has_keys = 0; keys_ctrl = 0; }
static void k_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)serial; (void)t;
    if (key == KEY_LEFTCTRL || key == KEY_RIGHTCTRL) {
        keys_ctrl = state == WL_KEYBOARD_KEY_STATE_PRESSED;
        if (keys_ctrl) ctrl_key_presses++;
        return;
    }
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    presses++;
    if (key == KEY_V) {
        v_presses++;
        if (mods_ctrl) paste_mods++; else bare_v_mods++;
        if (android_mode && keys_ctrl && npasted < 8) snprintf(pasted[npasted++], sizeof pasted[0], "%s", own_copy);
        if (keys_ctrl) paste_keys++; else bare_v_keys++;
    }
    if (key == KEY_S || key == KEY_O || key == KEY_L) sol_presses++;
    if (key == KEY_C) { if (mods_ctrl) copy_mods++; if (keys_ctrl) copy_keys++; else bare_c_keys++; }
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t a, uint32_t b, uint32_t c, uint32_t g) {
    (void)d; (void)k; (void)serial; (void)b; (void)c; (void)g;
    mods_ctrl = !!(a & (1u << 2));              /* the core modifiers: bit 2 is Control */
}
static void k_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t delay) { (void)d; (void)k; (void)r; (void)delay; }
static const struct wl_keyboard_listener kb_l = { k_keymap, k_enter, k_leave, k_key, k_mods, k_repeat };

/* ---- the clipboard, as the app sees it: the latest selection offered to it, read as text ---- */
static struct wl_data_offer *sel_offer;
static void o_offer(void *d, struct wl_data_offer *o, const char *mime) { (void)d; (void)o; (void)mime; }
static void o_actions(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static void o_action(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static const struct wl_data_offer_listener offer_l = { o_offer, o_actions, o_action };
static void dd_offer(void *d, struct wl_data_device *dd, struct wl_data_offer *o) { (void)d; (void)dd; wl_data_offer_add_listener(o, &offer_l, NULL); }
static void dd_enter(void *d, struct wl_data_device *dd, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o) {
    (void)d; (void)dd; (void)s; (void)sf; (void)x; (void)y; if (o) wl_data_offer_destroy(o);
}
static void dd_leave(void *d, struct wl_data_device *dd) { (void)d; (void)dd; }
static void dd_motion(void *d, struct wl_data_device *dd, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)dd; (void)t; (void)x; (void)y; }
static void dd_drop(void *d, struct wl_data_device *dd) { (void)d; (void)dd; }
static void dd_selection(void *d, struct wl_data_device *dd, struct wl_data_offer *o) {
    (void)d; (void)dd;
    if (sel_offer && sel_offer != o) wl_data_offer_destroy(sel_offer);
    sel_offer = o;
    if (android_mode) fetch_due = now_ms() + 150;
}
/* the offer read into out, on the pipe alone (no Wayland events handled meanwhile: they wait until it is read) */
static void fetch_offer(char *out, size_t n) {
    out[0] = 0;
    if (!sel_offer) return;
    int p[2];
    if (pipe2(p, O_CLOEXEC) < 0) return;
    wl_data_offer_receive(sel_offer, "text/plain;charset=utf-8", p[1]);
    close(p[1]);
    wl_display_flush(dpy);
    size_t got = 0;
    for (;;) {
        struct pollfd q = { p[0], POLLIN, 0 };
        if (got + 1 >= n || poll(&q, 1, 2000) <= 0) break;
        ssize_t r = read(p[0], out + got, n - 1 - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    out[got] = 0;
    close(p[0]);
}
static const struct wl_data_device_listener dd_l = { dd_offer, dd_enter, dd_leave, dd_motion, dd_drop, dd_selection };

/* ---- a text field as Qt and GTK have one (zwp_text_input_v3): enabled at each enter, as those toolkits do; LordOS's
 * shell then has it on its input method's stack as 'linux' (sdk/wayland.js linuxIme). commits: commit_string's text ---- */
static struct zwp_text_input_v3 *ti;
static int ti_on;
static char ti_text[256];
static void ti_enter(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
    (void)d; (void)s;
    zwp_text_input_v3_enable(t);
    zwp_text_input_v3_set_content_type(t, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
    zwp_text_input_v3_set_cursor_rectangle(t, 40, 60, 2, 20);
    zwp_text_input_v3_commit(t);
    ti_on = 1;
}
static void ti_leave(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) { (void)d; (void)s; zwp_text_input_v3_disable(t); zwp_text_input_v3_commit(t); ti_on = 0; }
static void ti_preedit(void *d, struct zwp_text_input_v3 *t, const char *text, int32_t b, int32_t e) { (void)d; (void)t; (void)text; (void)b; (void)e; }
static void ti_commit_string(void *d, struct zwp_text_input_v3 *t, const char *text) {
    (void)d; (void)t;
    if (text && strlen(ti_text) + strlen(text) < sizeof ti_text) strcat(ti_text, text);
}
static void ti_delete(void *d, struct zwp_text_input_v3 *t, uint32_t b, uint32_t a) { (void)d; (void)t; (void)b; (void)a; }
static void ti_done(void *d, struct zwp_text_input_v3 *t, uint32_t serial) { (void)d; (void)t; (void)serial; }
static const struct zwp_text_input_v3_listener ti_l = { ti_enter, ti_leave, ti_preedit, ti_commit_string, ti_delete, ti_done };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
    else if (!strcmp(iface, wl_seat_interface.name)) seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
    else if (!strcmp(iface, wl_data_device_manager_interface.name)) ddm = wl_registry_bind(r, name, &wl_data_device_manager_interface, ver < 3 ? ver : 3);
    else if (!strcmp(iface, zwp_text_input_manager_v3_interface.name)) tim = wl_registry_bind(r, name, &zwp_text_input_manager_v3_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

static void pump(int ms) {
    double end = now_ms() + ms;
    while (now_ms() < end) {
        if (fetch_due && now_ms() >= fetch_due) { fetch_due = 0; fetch_offer(own_copy, sizeof own_copy); }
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

/* the selection the window was last offered, as text ("" none or unreadable) */
static void read_selection(char *out, size_t n) {
    out[0] = 0;
    if (!sel_offer) return;
    int p[2];
    if (pipe2(p, O_CLOEXEC) < 0) return;
    wl_data_offer_receive(sel_offer, "text/plain;charset=utf-8", p[1]);
    close(p[1]);
    wl_display_flush(dpy);
    size_t got = 0;
    double end = now_ms() + 2000;
    while (got + 1 < n && now_ms() < end) {
        struct pollfd q = { p[0], POLLIN, 0 };
        pump(1);
        if (poll(&q, 1, 30) <= 0) continue;
        ssize_t r = read(p[0], out + got, n - 1 - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    out[got] = 0;
    close(p[0]);
}

static void reset_paste(void) { presses = v_presses = sol_presses = paste_mods = paste_keys = bare_v_mods = bare_v_keys = 0; }
/* what a pick must do in the window: one Ctrl+V for a client of either kind, no bare "v", Ctrl up again for both, and
 * the clipboard it pastes holds want (NULL: anything but empty and ASCII, an emoji) */
static void check_paste(const char *what, const char *want) {
    char m[160];
    snprintf(m, sizeof m, "%s: a client reading wl_keyboard.modifiers (GTK, Qt) gets one Ctrl+V", what);
    check(m, paste_mods == 1 && bare_v_mods == 0, "%d pastes, %d bare V", paste_mods, bare_v_mods);
    snprintf(m, sizeof m, "%s: a client following Ctrl's key (an isolated app, Android) gets Ctrl+V, not a bare \"v\"", what);
    check(m, paste_keys == 1 && bare_v_keys == 0, "%d pastes, %d bare V", paste_keys, bare_v_keys);
    snprintf(m, sizeof m, "%s: Ctrl is up again both ways", what);
    check(m, !mods_ctrl && !keys_ctrl, "modifiers %d, keys %d", mods_ctrl, keys_ctrl);
    char sel[256];
    read_selection(sel, sizeof sel);
    int ok = want ? !strcmp(sel, want) : (sel[0] && (unsigned char)sel[0] >= 0x80);
    snprintf(m, sizeof m, "%s: the clipboard it pastes holds the pick", what);
    check(m, ok, "\"%s\"", sel);
}

static int android_run(void);

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "android")) return android_run();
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
    if (!ddm || !tim) { fprintf(stderr, "emojikbd-client: no wl_data_device_manager or zwp_text_input_manager_v3\n"); return 2; }
    wl_data_device_add_listener(wl_data_device_manager_get_data_device(ddm, seat), &dd_l, NULL);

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
    reset_paste();
    type_sol();
    tap(KEY_ENTER);
    check("Return picks an emoji: the window has the keys back", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    pump(800);
    check("no letter of the search reached the window", sol_presses == 0, "%d of s, o, l", sol_presses);
    check_paste("the emoji pick", NULL);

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
    reset_paste();
    tap(KEY_H); tap(KEY_E); tap(KEY_L);
    pump(300);
    int typed = presses;
    tap(KEY_ENTER);
    check("Return picks the item: the window has the keys back", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    pump(800);
    check("no letter of the clipboard search reached the window", typed == 0, "%d presses", typed);
    check_paste("the clipboard pick", "hello-clip");

    /* a Qt or GTK field (zwp_text_input_v3 enabled): the shell's input method has it on its stack, and the emoji pick
     * went to the shell as a typed key instead, so FeatherPad got nothing and the emoji wasn't even copied (E-2). It is
     * pasted the same way */
    ti = zwp_text_input_manager_v3_get_text_input(tim, seat);
    zwp_text_input_v3_add_listener(ti, &ti_l, NULL);
    pump(200);
    tap(KEY_B);                                 /* a key of its own: the field is in use */
    pump(300);
    check("the Qt-like field: the window's text input is enabled", ti_on, "no zwp_text_input_v3.enter");
    chord(KEY_LEFTMETA, KEY_LEFTCTRL, KEY_SPACE);
    check("the Qt-like field: the panel takes the keys", wait_until(&has_keys, 0, 2000), "the window kept them");
    reset_paste();
    ti_text[0] = 0;
    tap(KEY_L); tap(KEY_U); tap(KEY_N); tap(KEY_A);
    pump(400);
    tap(KEY_ENTER);
    check("the Qt-like field: Return picks an emoji and the window has the keys back", wait_until(&has_keys, 1, 2000), "no wl_keyboard.enter");
    pump(800);
    check("the Qt-like field: nothing of the search reached it", presses == v_presses && !ti_text[0], "%d presses, commit \"%s\"", presses, ti_text);
    check_paste("the Qt-like field's emoji pick", NULL);
    zwp_text_input_v3_destroy(ti);
    ti = NULL;

    /* Flow's ❖ → Ctrl over a Linux window (wl.c send_remapped), which Android's windows get too: ❖C is Ctrl+C for both
     * kinds of client, and ❖C then ❖V with ❖ held press Ctrl's key once, released with the last one (E-2 follow-up) */
    reset_paste();
    copy_mods = copy_keys = bare_c_keys = ctrl_key_presses = 0;
    step("key %d 1", KEY_LEFTMETA);
    tap(KEY_C);
    pump(200);
    check("❖C: a client reading wl_keyboard.modifiers gets Ctrl+C", copy_mods == 1, "%d", copy_mods);
    check("❖C: a client following Ctrl's key gets Ctrl+C, not a bare \"c\"", copy_keys == 1 && bare_c_keys == 0, "%d Ctrl+C, %d bare", copy_keys, bare_c_keys);
    check("❖C: Ctrl is up again both ways once C is released", !mods_ctrl && !keys_ctrl, "modifiers %d, keys %d", mods_ctrl, keys_ctrl);
    step("key %d 1", KEY_C);
    pump(100);
    tap(KEY_V);
    check("❖C held, then ❖V: a paste for both kinds of client", paste_mods == 1 && paste_keys == 1 && bare_v_keys == 0, "%d, %d, %d bare", paste_mods, paste_keys, bare_v_keys);
    check("…and Ctrl still down while C is held", mods_ctrl && keys_ctrl, "modifiers %d, keys %d", mods_ctrl, keys_ctrl);
    step("key %d 0", KEY_C);
    step("key %d 0", KEY_LEFTMETA);
    pump(300);
    check("…Ctrl's key pressed once for the two, and up again both ways", ctrl_key_presses == 2 && !mods_ctrl && !keys_ctrl,
          "%d presses of Ctrl in all, modifiers %d, keys %d", ctrl_key_presses, mods_ctrl, keys_ctrl);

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

/* "android": a window of a client that fetches each selection as it is offered and pastes its own copy (E-2, QA Round 12:
 * the emoji panel's pick into Markor or Lyricistant pasted the clipboard as it was before the pick). A connection of its
 * own, so lord-server learns how it fetches from its first window. Three picks in a row, each a different emoji: each
 * paste is the pick just made, never the one before. */
static int android_run(void) {
    android_mode = 1;
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "emojikbd-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase || !seat || !ddm) { fprintf(stderr, "emojikbd-client: missing globals\n"); return 2; }
    if (th("ptr 3 3")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    wl_keyboard_add_listener(wl_seat_get_keyboard(seat), &kb_l, NULL);
    wl_data_device_add_listener(wl_data_device_manager_get_data_device(ddm, seat), &dd_l, NULL);
    surf = wl_compositor_create_surface(comp);
    xs = xdg_wm_base_get_xdg_surface(wmbase, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, "Markor");
    xdg_toplevel_set_app_id(top, "markor");
    wl_surface_commit(surf);
    check("android-like: the window is mapped", wait_until(&configured, 1, 4000), "never configured");
    check("android-like: the window has the keys", wait_until(&has_keys, 1, 4000), "no wl_keyboard.enter");
    pump(500);                                  /* it takes the selection offered with the keys */
    check("android-like: it took the selection offered with the keys, unasked (so lord-server knows it fetches eagerly)", own_copy[0] != 0, "nothing fetched");
    static const int words[3][4] = { { KEY_S, KEY_U, KEY_N, 0 }, { KEY_M, KEY_O, KEY_O, KEY_N }, { KEY_C, KEY_A, KEY_T, 0 } };
    static const char *names[3] = { "sun", "moon", "cat" };
    for (int w = 0; w < 3; w++) {
        chord(KEY_LEFTMETA, KEY_LEFTCTRL, KEY_SPACE);
        char m[160];
        snprintf(m, sizeof m, "android-like pick %d (\"%s\"): the panel takes the keys", w + 1, names[w]);
        check(m, wait_until(&has_keys, 0, 2000), "the window kept them");
        for (int k = 0; k < 4 && words[w][k]; k++) tap(words[w][k]);
        pump(400);
        int before = npasted;
        tap(KEY_ENTER);
        wait_until(&has_keys, 1, 2000);
        pump(1500);
        char now[256];
        fetch_offer(now, sizeof now);           /* what the clipboard holds now: the pick */
        snprintf(m, sizeof m, "android-like pick %d (\"%s\"): one paste, of the emoji just picked, not the clipboard before", w + 1, names[w]);
        int ok = npasted == before + 1 && now[0] && (unsigned char)now[0] >= 0x80 && !strcmp(pasted[before], now);
        check(m, ok, "%d pastes, pasted \"%s\", clipboard \"%s\"", npasted - before, npasted > before ? pasted[before] : "", now);
        if (w) {
            snprintf(m, sizeof m, "android-like pick %d: a different emoji from the pick before", w + 1);
            check(m, npasted >= 2 && strcmp(pasted[npasted - 1], pasted[npasted - 2]), "\"%s\" twice", npasted ? pasted[npasted - 1] : "");
        }
    }
    check("android-like: still connected", wl_display_get_error(dpy) == 0, "protocol error %d", wl_display_get_error(dpy));
    printf("%d checks, %d failed\n", checks, fails);
    wl_display_disconnect(dpy);
    return fails ? 1 : 0;
}
