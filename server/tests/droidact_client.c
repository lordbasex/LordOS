/* droidact_client.c — Android's composer (lord-droid's hwcomposer) as LordOS sees it, for two QA Round 10 checks
 * (tests/droidact_headless.sh). Test only, never installed.
 *
 *   droidact-client stack N SECONDS
 *     N windows, app_id waydroid.org.example.w<k>, with the theme's frame (xdg-decoration SERVER_SIDE), each a buffer of
 *     the size it is configured to. As the composer does, it asks LordOS to raise a window whenever Android's focus moves
 *     to its task: each wl_keyboard.enter on a window, and each configure that changes a window's size (a theme switch
 *     configures them again), asks for an xdg-activation token with the newest keyboard serial it got and activates that
 *     window with it, RAISE_DELAY_MS later (Android's focus change reaches the composer after a while) (TS-1: after a theme switch the window raised took the front and the keyboard from Settings).
 *     Prints "enter <k> <ms>" and "activate <k> <ms> <why>"; ends after SECONDS or when lord-server goes.
 *
 *   droidact-client click
 *     CI-1: one window waydroid.org.example.click, 1200x700 at least, over the pointer parked at the middle of the 1280x800
 *     headless screen before it maps (the test hooks: build/lord-server-test --test-hooks). Clicks right after it shows,
 *     first with no motion at all and then after one, as a person's first click on a window that just opened. Prints
 *     "button <n> <ms after its first frame> pressed|released" for each button that reaches it and
 *     "clicked <n> <ms>" when each click was sent. The first is 0.3 s after lord-server drew the window's first buffer.
 *     Ends half a second after the six have arrived, or 20 s after the last click.
 *
 *   droidact-client link [plain]
 *     Android's Settings asks for LordOS's Bluetooth page (src/droid/droidlink.h), over a security context with lord-droid's
 *     engine (plain: as an ordinary program). A window waydroid.com.android.settings, a click in it (the test hooks), and
 *     the request in its variants. Prints "ask <what> none|token" for each answer. tests/droidlink_headless.sh.
 *
 * Exit 2 when there is no Wayland display or a global it needs, 77 without the hooks' socket (click, link). */
#include <poll.h>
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
#include "client/xdg-activation-v1-client-protocol.h"
#include "client/xdg-decoration-unstable-v1-client-protocol.h"
#include "client/security-context-v1-client-protocol.h"

#define MAXW 8

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *wmbase;
static struct xdg_activation_v1 *act;
static struct zxdg_decoration_manager_v1 *decm;
static struct wp_security_context_manager_v1 *secman;
static uint32_t up_serial;             /* the last release's */
static double t0;
static uint32_t kb_serial;              /* the newest serial wl_keyboard gave (enter or key) */
static int have_serial;

typedef struct {
    int k;
    struct wl_surface *surf;
    struct xdg_surface *xs;
    struct xdg_toplevel *top;
    struct wl_buffer *buf;
    int w, h, cw, ch, has_conf, mapped;
    double raise_at;                    /* when the raise asked for goes out (0: none) */
    const char *raise_why;
} Win;
static Win wins[MAXW];
static int nwin;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static double since(void) { return now_ms() - t0; }

static struct wl_buffer *buffer(int W, int H) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("droidact-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < W * H; i++) px[i] = 0xff3ddc84u;        /* Android green */
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, W, H, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    munmap(px, (size_t)size);
    return b;
}

/* ---- the raise the composer asks for (WaydroidWindow.cpp taskFocusChanged → request_window_activation) ---- */
typedef struct { Win *w; const char *why; } Ask;
static void tok_done(void *d, struct xdg_activation_token_v1 *t, const char *token) {
    Ask *a = d;
    xdg_activation_v1_activate(act, token, a->w->surf);
    printf("activate %d %.0f %s\n", a->w->k, since(), a->why);
    fflush(stdout);
    xdg_activation_token_v1_destroy(t);
    free(a);
}
static const struct xdg_activation_token_v1_listener tok_l = { tok_done };
static void send_raise(Win *w, const char *why) {
    if (!act || !w->mapped) return;
    Ask *a = calloc(1, sizeof *a);
    if (!a) return;
    a->w = w;
    a->why = why;
    struct xdg_activation_token_v1 *t = xdg_activation_v1_get_activation_token(act);
    xdg_activation_token_v1_add_listener(t, &tok_l, a);
    if (have_serial && seat) xdg_activation_token_v1_set_serial(t, kb_serial, seat);
    xdg_activation_token_v1_set_surface(t, w->surf);
    xdg_activation_token_v1_commit(t);
}

/* Android answers a moment later: its focus change goes through WindowManager before taskFocusChanged reaches the
 * composer (QA saw the raises land after LordOS had already put its order back) */
#define RAISE_DELAY_MS 1500
static void ask_raise(Win *w, const char *why) {
    w->raise_at = now_ms() + RAISE_DELAY_MS;
    w->raise_why = why;
}
static void due_raises(void) {
    for (int i = 0; i < nwin; i++)
        if (wins[i].raise_at > 0 && now_ms() >= wins[i].raise_at) { wins[i].raise_at = 0; send_raise(&wins[i], wins[i].raise_why); }
}

static Win *win_of(struct wl_surface *s) {
    for (int i = 0; i < nwin; i++) if (wins[i].surf == s) return &wins[i];
    return NULL;
}

/* ---- keyboard: Android's focus follows it ---- */
static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t s) { (void)d; (void)k; (void)f; (void)s; close(fd); }
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {
    (void)d; (void)k; (void)keys;
    kb_serial = serial;
    have_serial = 1;
    Win *w = win_of(s);
    if (!w) return;
    printf("enter %d %.0f\n", w->k, since());
    fflush(stdout);
    ask_raise(w, "focus");
}
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { (void)d; (void)k; (void)serial; (void)s; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t st) { (void)d; (void)k; (void)t; (void)key; (void)st; kb_serial = serial; have_serial = 1; }
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t a, uint32_t b, uint32_t c, uint32_t g) { (void)d; (void)k; (void)s; (void)a; (void)b; (void)c; (void)g; }
static void kb_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) { (void)d; (void)k; (void)r; (void)dl; }
static const struct wl_keyboard_listener kb_l = { kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, kb_repeat };

/* ---- pointer: what reaches the window (click mode) ---- */
static int nbuttons;
static void p_enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)s; (void)sf; (void)x; (void)y;
    printf("pointer-enter %.0f\n", since());
    fflush(stdout);
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf) { (void)d; (void)p; (void)s; (void)sf; }
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)p; (void)t; (void)x; (void)y; }
static void p_button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t b, uint32_t st) {
    (void)d; (void)p; (void)t; (void)b;
    if (st == WL_POINTER_BUTTON_STATE_RELEASED) up_serial = s;
    printf("button %d %.0f %s\n", ++nbuttons, since(), st == WL_POINTER_BUTTON_STATE_PRESSED ? "pressed" : "released");
    fflush(stdout);
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) { (void)d; (void)p; (void)t; (void)a; (void)v; }
static void p_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void p_source(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void p_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d; (void)p; (void)t; (void)a; }
static void p_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) { (void)d; (void)p; (void)a; (void)v; }
static const struct wl_pointer_listener ptr_l = { p_enter, p_leave, p_motion, p_button, p_axis, p_frame, p_source, p_stop, p_discrete, NULL, NULL };

static int want_pointer;
static int kb, ptr;                      /* the seat's keyboard and pointer were taken */
static void seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !kb) { kb = 1; wl_keyboard_add_listener(wl_seat_get_keyboard(s), &kb_l, NULL); }
    if (want_pointer && (caps & WL_SEAT_CAPABILITY_POINTER) && !ptr) { ptr = 1; wl_pointer_add_listener(wl_seat_get_pointer(s), &ptr_l, NULL); }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, xdg_activation_v1_interface.name)) act = wl_registry_bind(r, name, &xdg_activation_v1_interface, 1);
    else if (!strcmp(iface, wp_security_context_manager_v1_interface.name)) secman = wl_registry_bind(r, name, &wp_security_context_manager_v1_interface, 1);
    else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name)) decm = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name) && !seat) { seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5); wl_seat_add_listener(seat, &seat_l, NULL); }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

/* ---- the windows ---- */
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
    Win *w = d;
    xdg_surface_ack_configure(xs, serial);
    int W = w->has_conf && w->cw > 0 ? w->cw : w->w, H = w->has_conf && w->ch > 0 ? w->ch : w->h;
    w->has_conf = 0;
    int resized = w->mapped && (W != w->w || H != w->h);
    if (!w->buf || W != w->w || H != w->h) {
        if (w->buf) wl_buffer_destroy(w->buf);
        w->buf = buffer(W, H);
        w->w = W;
        w->h = H;
    }
    wl_surface_attach(w->surf, w->buf, 0, 0);
    wl_surface_damage(w->surf, 0, 0, W, H);
    wl_surface_commit(w->surf);
    w->mapped = 1;
    if (resized) ask_raise(w, "configure");     /* Android's focus moves when its task is configured again */
}
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    (void)t; (void)st;
    Win *x = d;
    x->cw = w; x->ch = h; x->has_conf = 1;
}
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, NULL, NULL };

static void open_window(int k, const char *app, int W, int H) {
    Win *w = &wins[nwin++];
    w->k = k;
    w->w = W;
    w->h = H;
    w->surf = wl_compositor_create_surface(comp);
    w->xs = xdg_wm_base_get_xdg_surface(wmbase, w->surf);
    xdg_surface_add_listener(w->xs, &xs_l, w);
    w->top = xdg_surface_get_toplevel(w->xs);
    xdg_toplevel_add_listener(w->top, &top_l, w);
    xdg_toplevel_set_title(w->top, app);
    xdg_toplevel_set_app_id(w->top, app);
    if (decm) zxdg_toplevel_decoration_v1_set_mode(zxdg_decoration_manager_v1_get_toplevel_decoration(decm, w->top), ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    wl_surface_commit(w->surf);
}

/* dispatches for ms; -1 when lord-server went away */
static int pump(double ms) {
    double end = now_ms() + ms;
    for (;;) {
        while (wl_display_prepare_read(dpy) != 0) if (wl_display_dispatch_pending(dpy) < 0) return -1;
        wl_display_flush(dpy);
        int left = (int)(end - now_ms());
        for (int i = 0; i < nwin; i++)
            if (wins[i].raise_at > 0 && wins[i].raise_at - now_ms() < left) left = (int)(wins[i].raise_at - now_ms()) + 1;
        struct pollfd p = { wl_display_get_fd(dpy), POLLIN, 0 };
        if (left > 0 && poll(&p, 1, left) > 0) { if (wl_display_read_events(dpy) < 0) return -1; }
        else wl_display_cancel_read(dpy);
        if (wl_display_dispatch_pending(dpy) < 0) return -1;
        due_raises();
        if (now_ms() >= end) return 0;
    }
}

/* the window's first buffer is with lord-server and a frame was drawn since: on a busy computer that is after the commit,
 * and a click before it would be on what is under the window. 0, or -1 */
static int drawn;
static void frame_done(void *d, struct wl_callback *c, uint32_t t) { (void)d; (void)t; wl_callback_destroy(c); drawn = 1; }
static const struct wl_callback_listener frame_l = { frame_done };
static int first_frame(Win *w) {
    wl_callback_add_listener(wl_surface_frame(w->surf), &frame_l, NULL);
    wl_surface_commit(w->surf);
    for (double end = now_ms() + 30000; !drawn && now_ms() < end;) if (pump(5) < 0) return -1;
    return drawn ? 0 : -1;
}

/* a test hooks command; 0 when "ok" */
static int th(const char *cmd) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (!rt || (size_t)snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-test-hooks.sock", rt) >= sizeof a.sun_path) return -1;
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    char buf[128];
    struct pollfd p = { s, POLLIN, 0 };
    ssize_t n = -1;
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, cmd, strlen(cmd), MSG_NOSIGNAL) >= 0 && poll(&p, 1, 3000) == 1)
        n = recv(s, buf, sizeof buf - 1, 0);
    close(s);
    if (n <= 0) return -1;
    buf[n] = 0;
    return strncmp(buf, "ok", 2) ? -1 : 0;
}
/* The first command: 0, 77 when there are no hooks (no socket), -1 when they never answer. Their socket is there before the
 * theme is, and nothing answers while it loads: seconds on a busy computer. */
static int th_first(const char *cmd) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    char path[128];
    if (!rt || (size_t)snprintf(path, sizeof path, "%s/lordos-test-hooks.sock", rt) >= sizeof path || access(path, F_OK)) return 77;
    for (double end = now_ms() + 30000; now_ms() < end; usleep(100000))
        if (!th(cmd)) return 0;
    return -1;
}

/* ---- link mode ---- */
static void link_done(void *d, struct xdg_activation_token_v1 *t, const char *token) {
    printf("ask %s %s\n", (const char *)d, strcmp(token, "none") ? "token" : "none");
    fflush(stdout);
    xdg_activation_token_v1_destroy(t);
}
static const struct xdg_activation_token_v1_listener link_l = { link_done };
static void link_ask(const char *what, Win *w, int with_serial, uint32_t serial) {
    struct xdg_activation_token_v1 *t = xdg_activation_v1_get_activation_token(act);
    xdg_activation_token_v1_add_listener(t, &link_l, (void *)(uintptr_t)what);
    xdg_activation_token_v1_set_app_id(t, "org.lordos.open.bluetooth");
    if (with_serial) xdg_activation_token_v1_set_serial(t, serial, seat);
    if (w) xdg_activation_token_v1_set_surface(t, w->surf);
    xdg_activation_token_v1_commit(t);
    wl_display_roundtrip(dpy);
}
/* the same connection as lord-droid makes for Android: 0, or -1 */
static int as_android(void) {
    if (!secman) return -1;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%.80s/droidact-%d", getenv("XDG_RUNTIME_DIR"), (int)getpid());
    int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), p[2];
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 4) || pipe(p)) return -1;
    struct wp_security_context_v1 *sc = wp_security_context_manager_v1_create_listener(secman, l, p[0]);
    wp_security_context_v1_set_sandbox_engine(sc, "lordos.android");
    wp_security_context_v1_set_app_id(sc, "android");
    wp_security_context_v1_set_instance_id(sc, "0");
    wp_security_context_v1_commit(sc);
    wl_display_roundtrip(dpy);
    int c = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (c < 0 || connect(c, (struct sockaddr *)&a, sizeof a) || !(dpy = wl_display_connect_to_fd(c))) return -1;
    unlink(a.sun_path);
    kb = ptr = 0;
    comp = NULL; shm = NULL; wmbase = NULL; seat = NULL; act = NULL; decm = NULL;
    return 0;
}
static int link_click(void) { return th("btn 0 1") || pump(60) < 0 || th("btn 0 0") || pump(200) < 0 ? -1 : 0; }
static int run_link(void) {
    link_ask("probe", NULL, 0, 0);
    open_window(0, "waydroid.org.example.other", 1200, 700);
    while (!wins[0].mapped) if (pump(20) < 0) return 1;
    if (pump(1000) < 0 || link_click()) return 1;
    link_ask("other-app", &wins[0], 1, up_serial);
    open_window(1, "waydroid.com.android.settings", 1200, 700);
    while (!wins[1].mapped) if (pump(20) < 0) return 1;
    if (pump(1500) < 0) return 1;
    link_ask("focus-serial", &wins[1], have_serial, kb_serial);     /* it has the keyboard, nobody clicked */
    if (link_click()) return 1;
    uint32_t s = up_serial;
    link_ask("other-window", &wins[0], 1, s);                       /* the click was in Settings' window */
    if (link_click()) return 1;
    s = up_serial;
    if (pump(3300) < 0) return 1;
    link_ask("old-click", &wins[1], 1, s);
    if (link_click()) return 1;
    s = up_serial;
    link_ask("click", &wins[1], 1, s);
    link_ask("again", &wins[1], 1, s);
    return pump(3000) < 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: droidact-client stack N SECONDS | click\n"); return 1; }
    int click = !strcmp(argv[1], "click"), link = !strcmp(argv[1], "link");
    if (!click && !link && (strcmp(argv[1], "stack") || argc < 4)) { fprintf(stderr, "usage: droidact-client stack N SECONDS | click\n"); return 1; }
    want_pointer = click || link;
    int hooks = want_pointer ? th_first("ptr 640 400") : 0;
    if (hooks == 77) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    if (hooks) { fprintf(stderr, "droidact-client: the test hooks don't answer\n"); return 1; }
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "droidact-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (link && argc < 3) {
        if (as_android()) { fprintf(stderr, "droidact-client: no security context\n"); return 2; }
        wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
        wl_display_roundtrip(dpy);
        wl_display_roundtrip(dpy);
    }
    if (!comp || !shm || !wmbase || !seat || !act || !decm) { fprintf(stderr, "droidact-client: a global is missing\n"); return 2; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    t0 = now_ms();
    if (link) return run_link();
    if (click) {
        open_window(0, "waydroid.org.example.click", 1200, 700);
        while (!wins[0].mapped) if (pump(20) < 0) return 1;
        if (first_frame(&wins[0])) { fprintf(stderr, "droidact-client: the window was never drawn\n"); return 1; }
        t0 = now_ms();                  /* from its first frame */
        printf("mapped\n");
        fflush(stdout);
        /* the first click at once (no motion since the pointer was parked), the next ones as the window settles */
        static const int at[] = { 300, 1000, 2000 };
        for (int i = 0; i < 3; i++) {
            if (pump(at[i] - since()) < 0) return 1;
            if (i == 2 && th("ptr 660 420")) return 1;          /* one with a motion first */
            if (th("btn 0 1") || pump(30) < 0 || th("btn 0 0")) return 1;
            printf("clicked %d %.0f\n", i + 1, since());
            fflush(stdout);
        }
        /* until all of them are here; and then a moment more, for one that comes twice */
        for (double end = now_ms() + 20000; nbuttons < 6 && now_ms() < end;) if (pump(20) < 0) return 1;
        pump(500);
        wl_display_disconnect(dpy);
        return 0;
    }
    int n = atoi(argv[2]), secs = atoi(argv[3]);
    if (n < 1 || n > MAXW || secs < 1 || secs > 600) return 1;
    for (int k = 0; k < n; k++) {
        char app[64];
        snprintf(app, sizeof app, "waydroid.org.example.w%d", k + 1);
        open_window(k + 1, app, 700 + 20 * k, 460);
        if (pump(400) < 0) return 1;
    }
    int r = pump(secs * 1000.0 - since());
    if (r < 0) { printf("lord-server went away\n"); return 1; }
    wl_display_disconnect(dpy);
    return 0;
}
