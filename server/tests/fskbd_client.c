/* fskbd_client.c — the keyboard with a Linux window full screen on one of several displays (0.8.10, full screen in its
 * own desktop; src/wl/fsfocus.h, wl.c wl_set_focus). The maintainer's report on ws229: YouTube full screen in a browser
 * on one monitor, a click into a terminal on another, and Space still paused the video. Against a headless
 * build/lord-server-test with --test-hooks only (tests/fskbd_headless.sh): "displays 3" splits the screen into three
 * displays, the hooks move the pointer, click and type. Two windows of this client, "video" on display 1 (asks for full
 * screen) and "term" on display 2, and a LordOS window (the Calculator, opened by the test theme) on display 3. Checks, as
 * the app sees them (wl_keyboard enter, leave and key):
 *   - the video goes full screen on its own display only (configured to that display's size) and has the keys;
 *   - a click into "term" on display 2: term has the keys, and Space goes to term, not to the video;
 *   - the pointer back over the video without a click: term keeps them (issue #175);
 *   - a click on the video gives them back to it; a click into term again takes them again (twice, the second time
 *     with the click on the video away from where its window was before full screen: the theme's tree has only the
 *     desktop there, so the theme never heard of that click, and its own record of who has the keys went stale);
 *   - a click on the LordOS window on display 3: no window of this app has the keys and Space reaches neither;
 *   - the video is still full screen at the end.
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

#define KEY_SPACE 57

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

/* ---- the windows ---- */
typedef struct {
    const char *name;
    struct wl_surface *surf;
    struct xdg_surface *xs;
    struct xdg_toplevel *top;
    int w, h, pend_w, pend_h, pend_fs, fs, configured;
} Win;
static Win video = { .name = "video", .w = 500, .h = 360 }, term = { .name = "term", .w = 420, .h = 300 };

static struct wl_buffer *buffer(int W, int H, uint32_t color) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("fskbd-client", MFD_CLOEXEC);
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
static void draw(Win *w) {
    wl_surface_attach(w->surf, buffer(w->w, w->h, w == &video ? 0xff202020u : 0xff3070c0u), 0, 0);
    wl_surface_damage(w->surf, 0, 0, w->w, w->h);
    wl_surface_commit(w->surf);
}
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
    Win *w = d;
    xdg_surface_ack_configure(xs, serial);
    if (w->pend_w > 0 && w->pend_h > 0) { w->w = w->pend_w; w->h = w->pend_h; }
    w->fs = w->pend_fs;
    w->configured++;
    draw(w);
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    Win *win = d;
    (void)t;
    win->pend_w = w;
    win->pend_h = h;
    win->pend_fs = 0;
    uint32_t *s;
    wl_array_for_each(s, st) if (*s == XDG_TOPLEVEL_STATE_FULLSCREEN) win->pend_fs = 1;
}
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

static void open_win(Win *w) {
    w->surf = wl_compositor_create_surface(comp);
    w->xs = xdg_wm_base_get_xdg_surface(wmbase, w->surf);
    xdg_surface_add_listener(w->xs, &xs_l, w);
    w->top = xdg_surface_get_toplevel(w->xs);
    xdg_toplevel_add_listener(w->top, &top_l, w);
    xdg_toplevel_set_title(w->top, w->name);
    xdg_toplevel_set_app_id(w->top, w == &video ? "fskbd-video" : "fskbd-term");   /* two apps: a second window of one app opens by its first */
    wl_surface_commit(w->surf);
}

/* ---- the pointer and the keyboard, as the app sees them ---- */
static struct wl_surface *ptr_surf, *kb_surf;
static int keys_video, keys_term, keys_none;
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)serial; (void)x; (void)y;
    ptr_surf = s;
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) { (void)d; (void)p; (void)serial; (void)s; ptr_surf = NULL; }
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)p; (void)t; (void)x; (void)y; }
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t b, uint32_t state) { (void)d; (void)p; (void)serial; (void)t; (void)b; (void)state; }
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) { (void)d; (void)p; (void)t; (void)a; (void)v; }
static void p_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void p_source(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void p_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d; (void)p; (void)t; (void)a; }
static void p_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) { (void)d; (void)p; (void)a; (void)v; }
static const struct wl_pointer_listener ptr_l = { .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button, .axis = p_axis,
    .frame = p_frame, .axis_source = p_source, .axis_stop = p_stop, .axis_discrete = p_discrete };
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd, uint32_t size) { (void)d; (void)k; (void)f; (void)size; close(fd); }
static void k_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) { (void)d; (void)k; (void)serial; (void)keys; kb_surf = s; }
static void k_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { (void)d; (void)k; (void)serial; (void)s; kb_surf = NULL; }
static void k_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)serial; (void)t;
    if (key != KEY_SPACE || state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    if (kb_surf && kb_surf == video.surf) keys_video++;
    else if (kb_surf && kb_surf == term.surf) keys_term++;
    else keys_none++;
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
        if (poll(&p, 1, left > 40 ? 40 : left) > 0 && wl_display_dispatch(dpy) < 0) { fprintf(stderr, "fskbd-client: connection lost\n"); exit(1); }
        else wl_display_dispatch_pending(dpy);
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
    if (th("%s", b)) { fprintf(stderr, "fskbd-client: the test hooks refused \"%s\"\n", b); exit(1); }
    pump(60);
}
static void click_at(int x, int y) { step("ptr %d %d", x, y); step("btn 0 1"); step("btn 0 0"); pump(400); }
static void space(void) { step("key %d 1", KEY_SPACE); step("key %d 0", KEY_SPACE); pump(300); }
/* a point over window w on the display that starts at x0, from its middle outwards (the pointer's enter says which
 * surface it is over) */
static int find_win(Win *w, int x0, int dw, int dh, int *px, int *py) {
    for (int r = 0; r < 8; r++)
        for (int i = -r; i <= r; i++)
            for (int j = -r; j <= r; j++) {
                if (i > -r && i < r && j > -r && j < r) continue;     /* the ring at distance r only */
                int x = dw / 2 + j * 60, y = dh / 2 + i * 50;
                if (x < 20 || x > dw - 20 || y < 40 || y > dh - 20) continue;
                th("ptr %d %d", x0 + x, y);
                pump(60);
                if (ptr_surf == w->surf) { *px = x0 + x; *py = y; return 1; }
            }
    return 0;
}

int main(void) {
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "fskbd-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase || !seat) { fprintf(stderr, "fskbd-client: no compositor, shm, xdg_wm_base or seat\n"); return 2; }
    if (th("ptr 3 3")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    if (th("displays 3")) { printf("FAIL the test hooks split no displays\n"); return 1; }
    pump(1500);                                 /* the theme lays out its three displays (and opens the Calculator on the third) */
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    struct wl_pointer *ptr = wl_seat_get_pointer(seat);
    wl_pointer_add_listener(ptr, &ptr_l, NULL);
    struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
    wl_keyboard_add_listener(kb, &kb_l, NULL);
    const char *sw = getenv("FSKBD_W"), *sh = getenv("FSKBD_H");
    int W = sw ? atoi(sw) : 3840, H = sh ? atoi(sh) : 800, dw = W / 3;

    /* a new window opens on the display with the pointer (sdk/windows.js place) */
    step("ptr %d %d", dw + dw / 2, H / 2);
    open_win(&term);
    check("term is mapped", wait_for(&term.configured, 4000), "never configured");
    pump(800);
    step("ptr %d %d", dw / 2, H / 2);
    open_win(&video);
    check("video is mapped", wait_for(&video.configured, 4000), "never configured");
    pump(800);
    int tx = 0, ty = 0, vx = 0, vy = 0;
    check("video is on display 1", find_win(&video, 0, dw, H, &vx, &vy), "the pointer found it nowhere on display 1");
    check("term is on display 2", find_win(&term, dw, dw, H, &tx, &ty), "the pointer found it nowhere on display 2");

    int before = video.configured;
    xdg_toplevel_set_fullscreen(video.top, NULL);
    wl_surface_commit(video.surf);
    double end = now_ms() + 4000;
    while (now_ms() < end && !(video.fs && video.configured > before)) pump(40);
    pump(1500);                                 /* its desktop of its own comes into view */
    check("video is full screen on display 1 only", video.fs && video.w == dw && video.h == H, "fs %d, %d × %d (display %d × %d)", video.fs, video.w, video.h, dw, H);
    check("video has the keys", kb_surf == video.surf, "the keys are with %s", kb_surf == term.surf ? "term" : "nobody");
    keys_video = keys_term = keys_none = 0;
    space();
    check("Space goes to the video", keys_video == 1 && !keys_term, "video %d, term %d", keys_video, keys_term);

    for (int round = 1; round <= 2; round++) {
        if (!find_win(&term, dw, dw, H, &tx, &ty)) { check("term is still on display 2", 0, "round %d", round); break; }
        click_at(tx, ty);
        check(round == 1 ? "a click into term on display 2 gives it the keys" : "and again after the video had them back",
              kb_surf == term.surf, "round %d: the keys are with %s", round, kb_surf == video.surf ? "the video" : "nobody");
        keys_video = keys_term = keys_none = 0;
        space();
        check(round == 1 ? "Space goes to term, not to the video" : "Space goes to term again", keys_term == 1 && !keys_video,
              "round %d: term %d, video %d", round, keys_term, keys_video);
        step("ptr %d %d", dw / 2, H / 2);       /* the pointer back over the video, no click */
        pump(300);
        keys_video = keys_term = keys_none = 0;
        space();
        check(round == 1 ? "the pointer back over the video: term keeps the keys" : "the pointer back over the video again: term keeps them",
              keys_term == 1 && !keys_video && kb_surf == term.surf, "round %d: term %d, video %d", round, keys_term, keys_video);
        /* a click on the video gives it the keys back: in its middle (over the place its window had before full
         * screen) the first time, near its left edge (only the desktop of its own there, in the theme's tree) the second */
        if (round == 1) click_at(dw / 2, H / 2);
        else click_at(60, H / 2);
        check(round == 1 ? "a click on the video gives the keys back to it" : "a click on the video again", kb_surf == video.surf,
              "round %d: the keys are with %s", round, kb_surf == term.surf ? "term" : "nobody");
        keys_video = keys_term = keys_none = 0;
        space();
        check(round == 1 ? "Space goes to the video after its click" : "Space goes to the video again", keys_video == 1 && !keys_term,
              "round %d: video %d, term %d", round, keys_video, keys_term);
    }

    /* the LordOS window on display 3 (the Calculator the test theme opened there): no Linux window has the keys */
    const char *lx = getenv("FSKBD_LORD_X"), *ly = getenv("FSKBD_LORD_Y");
    if (lx && ly) {
        click_at(atoi(lx), atoi(ly));
        check("a click on a LordOS window on display 3 takes the keys from the video", kb_surf == NULL, "the keys are with %s",
              kb_surf == video.surf ? "the video" : "term");
        keys_video = keys_term = keys_none = 0;
        space();
        check("Space reaches no Linux window", !keys_video && !keys_term && !keys_none, "video %d, term %d", keys_video, keys_term);
        step("ptr %d %d", dw / 2, H / 2);
        pump(300);
        keys_video = keys_term = keys_none = 0;
        space();
        check("the pointer back over the video: still none (the LordOS window keeps them)", !keys_video && !keys_term, "video %d, term %d", keys_video, keys_term);
        if (find_win(&term, dw, dw, H, &tx, &ty)) {
            click_at(tx, ty);
            keys_video = keys_term = keys_none = 0;
            space();
            check("then a click into term: term", kb_surf == term.surf && keys_term == 1 && !keys_video, "term %d, video %d", keys_term, keys_video);
        }
    }
    check("video is still full screen", video.fs, "it left full screen");

    wl_display_roundtrip(dpy);
    check("still connected at the end", wl_display_get_error(dpy) == 0, "protocol error %d", wl_display_get_error(dpy));
    printf("%d checks, %d failed\n", checks, fails);
    wl_display_disconnect(dpy);
    return fails ? 1 : 0;
}
