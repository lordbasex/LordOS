/* fskbd_x11.c — fskbd_client.c for X11 apps under Xwayland (an X11 Chromium full screen, an xterm on another display):
 * the keyboard with an X window full screen on one of three displays. Against a headless build/lord-server-test with
 * --test-hooks and --user (its X socket), run by tests/fskbd_headless.sh with DISPLAY and XAUTHORITY after
 * build/fskbd-client, which split the screen into three displays ("displays 3"). Two X windows: "video" on display 1
 * (asks for _NET_WM_STATE_FULLSCREEN) and "term" on display 2. Checks, as the X app sees them (KeyPress on which window):
 * the video full screen on its own display has the keys; a click into term takes them, Space goes to term; the pointer
 * back over the video keeps them with term; a click on the video gives them back; again, the click on the video away
 * from where its window was before full screen. Prints ok/FAIL; exit 1 on a failure, 77 without the hooks. */
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <xcb/xcb.h>

#define KEY_SPACE 57                    /* evdev; X's keycode is 8 more */

static xcb_connection_t *X;
static int fails, checks;
typedef struct { const char *name; xcb_window_t id; int mapped, w, h, keys; } Win;
static Win video = { .name = "video", .w = 500, .h = 360 }, term = { .name = "term", .w = 420, .h = 300 };
static xcb_window_t ptr_win;
static int keys_other;

static void check(const char *what, int ok, const char *fmt, ...) {
    checks++;
    char detail[200] = "";
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof detail, fmt, ap);
    va_end(ap);
    if (ok) printf("ok   X11: %s\n", what);
    else { fails++; printf("FAIL X11: %s: %s\n", what, detail); }
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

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

static Win *win_of(xcb_window_t w) { return w == video.id ? &video : w == term.id ? &term : NULL; }
static void handle(xcb_generic_event_t *e) {
    switch (e->response_type & 0x7f) {
    case XCB_MAP_NOTIFY: { xcb_map_notify_event_t *v = (void *)e; Win *w = win_of(v->window); if (w) w->mapped = 1; break; }
    case XCB_ENTER_NOTIFY: { xcb_enter_notify_event_t *v = (void *)e; ptr_win = v->event; break; }
    case XCB_LEAVE_NOTIFY: { xcb_leave_notify_event_t *v = (void *)e; if (ptr_win == v->event) ptr_win = 0; break; }
    case XCB_MOTION_NOTIFY: { xcb_motion_notify_event_t *v = (void *)e; ptr_win = v->event; break; }
    case XCB_KEY_PRESS: {
        xcb_key_press_event_t *v = (void *)e;
        if (v->detail != KEY_SPACE + 8) break;
        Win *w = win_of(v->event);
        if (w) w->keys++; else keys_other++;
        break;
    }
    case XCB_CONFIGURE_NOTIFY: { xcb_configure_notify_event_t *v = (void *)e; Win *w = win_of(v->window); if (w) { w->w = v->width; w->h = v->height; } break; }
    default: break;
    }
}
static void pump(int ms) {
    double end = now_ms() + ms;
    while (now_ms() < end) {
        xcb_flush(X);
        struct pollfd p = { xcb_get_file_descriptor(X), POLLIN, 0 };
        poll(&p, 1, 30);
        xcb_generic_event_t *e;
        while ((e = xcb_poll_for_event(X))) { handle(e); free(e); }
        if (xcb_connection_has_error(X)) { fprintf(stderr, "fskbd-x11: connection lost\n"); exit(1); }
    }
}
static int wait_for(int *flag, int ms) {
    double end = now_ms() + ms;
    while (!*flag && now_ms() < end) pump(30);
    return *flag;
}
static void step(const char *fmt, ...) {
    char b[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (th("%s", b)) { fprintf(stderr, "fskbd-x11: the test hooks refused \"%s\"\n", b); exit(1); }
    pump(60);
}
static void click_at(int x, int y) { step("ptr %d %d", x, y); step("btn 0 1"); step("btn 0 0"); pump(500); }
static void space(void) { video.keys = term.keys = keys_other = 0; step("key %d 1", KEY_SPACE); step("key %d 0", KEY_SPACE); pump(400); }
static int find_win(Win *w, int x0, int dw, int dh, int *px, int *py) {
    for (int r = 0; r < 8; r++)
        for (int i = -r; i <= r; i++)
            for (int j = -r; j <= r; j++) {
                if (i > -r && i < r && j > -r && j < r) continue;
                int x = dw / 2 + j * 60, y = dh / 2 + i * 50;
                if (x < 20 || x > dw - 20 || y < 40 || y > dh - 20) continue;
                th("ptr %d %d", x0 + x, y);
                pump(80);
                if (ptr_win == w->id) { *px = x0 + x; *py = y; return 1; }
            }
    return 0;
}
static xcb_atom_t atom(const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(X, xcb_intern_atom(X, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_NONE;
    free(r);
    return a;
}
static void open_win(xcb_screen_t *scr, Win *w) {
    w->id = xcb_generate_id(X);
    uint32_t vals[2] = { scr->white_pixel, XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_ENTER_WINDOW |
                         XCB_EVENT_MASK_LEAVE_WINDOW | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_FOCUS_CHANGE };
    xcb_create_window(X, XCB_COPY_FROM_PARENT, w->id, scr->root, 0, 0, (uint16_t)w->w, (uint16_t)w->h, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, vals);
    xcb_change_property(X, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, (uint32_t)strlen(w->name), w->name);
    char cls[64];                       /* two apps: a second window of one app opens by its first */
    int n = snprintf(cls, sizeof cls, "fskbd-x11-%s", w->name);
    memcpy(cls + n + 1, cls, (size_t)n + 1);
    xcb_change_property(X, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, (uint32_t)(2 * n + 2), cls);
    xcb_map_window(X, w->id);
    xcb_flush(X);
}

int main(void) {
    X = xcb_connect(NULL, NULL);
    if (!X || xcb_connection_has_error(X)) { fprintf(stderr, "fskbd-x11: no X display\n"); return 2; }
    if (th("ptr 3 3")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    const char *sw = getenv("FSKBD_W"), *sh = getenv("FSKBD_H");
    int W = sw ? atoi(sw) : 3840, H = sh ? atoi(sh) : 800, dw = W / 3;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(X)).data;

    step("ptr %d %d", dw + dw / 2, H / 2);
    open_win(scr, &term);
    check("term is mapped", wait_for(&term.mapped, 5000), "no MapNotify");
    pump(1500);
    step("ptr %d %d", dw / 2, H / 2);
    open_win(scr, &video);
    check("video is mapped", wait_for(&video.mapped, 5000), "no MapNotify");
    pump(1500);
    int tx = 0, ty = 0, vx = 0, vy = 0;
    check("video is on display 1", find_win(&video, 0, dw, H, &vx, &vy), "the pointer found it nowhere on display 1");
    check("term is on display 2", find_win(&term, dw, dw, H, &tx, &ty), "the pointer found it nowhere on display 2");

    /* _NET_WM_STATE add _NET_WM_STATE_FULLSCREEN, as Chromium asks (EWMH) */
    xcb_client_message_event_t m = { .response_type = XCB_CLIENT_MESSAGE, .format = 32, .window = video.id, .type = atom("_NET_WM_STATE") };
    m.data.data32[0] = 1;
    m.data.data32[1] = atom("_NET_WM_STATE_FULLSCREEN");
    m.data.data32[3] = 1;
    xcb_send_event(X, 0, scr->root, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, (const char *)&m);
    xcb_flush(X);
    double end = now_ms() + 5000;
    while (now_ms() < end && video.w != dw) pump(50);
    pump(1500);
    check("video is full screen on display 1 only", video.w == dw && video.h == H, "%d × %d (display %d × %d)", video.w, video.h, dw, H);
    click_at(dw / 2, H / 2);
    space();
    check("Space goes to the video", video.keys == 1 && !term.keys, "video %d, term %d", video.keys, term.keys);

    for (int round = 1; round <= 2; round++) {
        if (!find_win(&term, dw, dw, H, &tx, &ty)) { check("term is still on display 2", 0, "round %d", round); break; }
        click_at(tx, ty);
        space();
        check(round == 1 ? "a click into term on display 2: Space goes to term" : "again after the video had the keys back",
              term.keys == 1 && !video.keys, "round %d: term %d, video %d", round, term.keys, video.keys);
        step("ptr %d %d", dw / 2, H / 2);
        pump(300);
        space();
        check(round == 1 ? "the pointer back over the video: term keeps the keys" : "the pointer back over the video again: term",
              term.keys == 1 && !video.keys, "round %d: term %d, video %d", round, term.keys, video.keys);
        if (round == 1) click_at(dw / 2, H / 2); else click_at(60, H / 2);
        space();
        check(round == 1 ? "a click on the video gives the keys back to it" : "a click on the video away from its old place",
              video.keys == 1 && !term.keys, "round %d: video %d, term %d", round, video.keys, term.keys);
    }
    check("video is still full screen", video.w == dw && video.h == H, "%d × %d", video.w, video.h);
    check("still connected at the end", !xcb_connection_has_error(X), "connection error");
    printf("%d checks, %d failed\n", checks, fails);
    xcb_disconnect(X);
    return fails ? 1 : 0;
}
