/* droidclip_client.c — the host side of the Android clipboard rule (wl.c, hooks X29/X30; docs/ANDROID.md):
 * lord-server accepts a clipboard change (wl_data_device.set_selection) from a client in the "lordos.android"
 * security context only while one of its windows holds the keyboard AND lord-server delivered real input (a key or a
 * button, not a focus enter) to it recently; an ordinary Linux client is unchanged. It never offers a secret selection
 * to Android, and a read of an Android source is dropped if the window loses the keyboard or takes too long (TOCTOU).
 * "Accepted" is observed exactly as primary_client.c observes it: lord-server asks a source for its data (the source's
 * send event) only once it has taken that source as the selection.
 *
 *   make -C server build/droidclip-client
 *   WAYLAND_DISPLAY=wayland-0 build/droidclip-client            (the Wayland rule; prints ok/FAIL, exit 1 on failure)
 *   WAYLAND_DISPLAY=wayland-0 build/droidclip-client x11secret  (observe an X11 clipboard the owner marked secret)
 *   WAYLAND_DISPLAY=wayland-0 build/droidclip-client x11plain   (observe a plain X11 clipboard)
 *
 * Needs lord-server-test --test-hooks: a real key press is put into the focused window through wl.c's input path
 * (tests/droidclip_headless.sh).
 */
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"
#include "client/security-context-v1-client-protocol.h"

#define KEY_A 30                        /* an evdev key code, for the test hooks' "key" command */

/* one Wayland connection's globals and state */
typedef struct {
    struct wl_display *dpy;
    struct wl_compositor *comp;
    struct wl_shm *shm;
    struct xdg_wm_base *wm;
    struct wl_seat *seat;
    struct wl_data_device_manager *ddm;
    struct wp_security_context_manager_v1 *secman;
    int configured, focused, keys, saw_primary_mgr, sel_events;
    uint32_t enter_serial;
} Conn;

/* a data source: the text it serves and how many times it was asked for it */
typedef struct { struct wl_data_source *src; const char *text; int sends, cancelled; } Src;

/* a mapped toplevel, kept so it can be torn down to hand the keyboard back */
typedef struct { struct wl_surface *s; struct xdg_surface *xs; struct xdg_toplevel *top; struct wl_buffer *buf; int fd; void *px; size_t map; } Win;

static int fails, checks;
static void check(const char *what, long got, long want) {
    checks++;
    if (got == want) printf("ok   %s\n", what);
    else { fails++; printf("FAIL %s: got %ld, want %ld\n", what, got, want); }
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }

/* ---- the test hooks (src/testhooks.h): one command per connection, "ok" or "err …". Used to put a real key press
 *      into the focused window, which is what lord-server records as recent input (xact_input_recent). ---- */
static int th(const char *fmt, ...) {
    char cmd[128], buf[64];
    va_list ap; va_start(ap, fmt); vsnprintf(cmd, sizeof cmd, fmt, ap); va_end(ap);
    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (!rt || (size_t)snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-test-hooks.sock", rt) >= sizeof a.sun_path) return -1;
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    struct pollfd p = { s, POLLIN, 0 };
    int ok = -1;
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, cmd, strlen(cmd), MSG_NOSIGNAL) >= 0 && poll(&p, 1, 3000) == 1) {
        ssize_t n = recv(s, buf, sizeof buf - 1, 0);
        if (n >= 2) { buf[n] = 0; ok = strncmp(buf, "ok", 2) ? 1 : 0; }
    }
    close(s);
    return ok;      /* 0 "ok", 1 "err …", -1 no hooks */
}

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    Conn *c = d;
    if (!strcmp(iface, wl_compositor_interface.name)) c->comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) c->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) c->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name)) c->seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    else if (!strcmp(iface, wl_data_device_manager_interface.name)) c->ddm = wl_registry_bind(r, name, &wl_data_device_manager_interface, 3);
    else if (ver >= 1 && !strcmp(iface, wp_security_context_manager_v1_interface.name)) c->secman = wl_registry_bind(r, name, &wp_security_context_manager_v1_interface, 1);
    else if (!strcmp(iface, "zwp_primary_selection_device_manager_v1")) c->saw_primary_mgr = 1;
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };
static void bind_globals(Conn *c) {
    struct wl_registry *r = wl_display_get_registry(c->dpy);
    wl_registry_add_listener(r, &reg_l, c);
    wl_display_roundtrip(c->dpy);
}

static void wm_ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial) { Conn *c = d; xdg_surface_ack_configure(s, serial); c->configured = 1; }
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static const struct xdg_toplevel_listener top_l = { .configure = top_configure, .close = top_close };

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t n) { (void)d; (void)k; (void)f; (void)n; close(fd); }
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *keys) {
    (void)k; (void)sf; (void)keys;
    Conn *c = d;
    c->focused = 1;
    c->enter_serial = s;
}
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) { (void)k; (void)s; (void)sf; ((Conn *)d)->focused = 0; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t, uint32_t key, uint32_t st) { (void)k; (void)s; (void)t; (void)key; if (st == WL_KEYBOARD_KEY_STATE_PRESSED) ((Conn *)d)->keys++; }
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t a, uint32_t b, uint32_t g, uint32_t gr) { (void)d; (void)k; (void)s; (void)a; (void)b; (void)g; (void)gr; }
static const struct wl_keyboard_listener kb_l = { kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, NULL };

static void src_target(void *d, struct wl_data_source *s, const char *m) { (void)d; (void)s; (void)m; }
static void src_send(void *d, struct wl_data_source *s, const char *mime, int32_t fd) {
    (void)s; (void)mime;
    Src *x = d;
    x->sends++;
    size_t n = strlen(x->text), off = 0;
    while (off < n) { ssize_t w = write(fd, x->text + off, n - off); if (w <= 0) break; off += (size_t)w; }
    close(fd);
}
static void src_cancelled(void *d, struct wl_data_source *s) { (void)s; ((Src *)d)->cancelled = 1; }
static const struct wl_data_source_listener src_l = { .target = src_target, .send = src_send, .cancelled = src_cancelled };

/* a source whose answer is withheld: on send it keeps the fd (held_fd) and only counts the ask, so the test can let
 * lord-server's read sit until focus moves or the deadline passes, then answer late (write_held). */
static int held_fd = -1;
static void hsrc_send(void *d, struct wl_data_source *s, const char *mime, int32_t fd) { (void)s; (void)mime; ((Src *)d)->sends++; if (held_fd >= 0) close(held_fd); held_fd = fd; }
static const struct wl_data_source_listener hsrc_l = { .target = src_target, .send = hsrc_send, .cancelled = src_cancelled };
static void write_held(const char *text) {
    if (held_fd < 0) return;
    size_t n = strlen(text), off = 0;
    while (off < n) { ssize_t w = write(held_fd, text + off, n - off); if (w <= 0) break; off += (size_t)w; }   /* SIGPIPE ignored */
    close(held_fd); held_fd = -1;
}

static void new_source(Conn *c, Src *x, const char *text) {
    memset(x, 0, sizeof *x);
    x->text = text;
    x->src = wl_data_device_manager_create_data_source(c->ddm);
    wl_data_source_add_listener(x->src, &src_l, x);
    wl_data_source_offer(x->src, "text/plain;charset=utf-8");
    wl_data_source_offer(x->src, "text/plain");
}
/* like new_source, but marked secret (a password manager's x-kde-passwordManagerHint) */
static void new_secret_source(Conn *c, Src *x, const char *text) {
    new_source(c, x, text);
    wl_data_source_offer(x->src, "x-kde-passwordManagerHint");
}
/* like new_source, but its data is withheld until write_held() */
static void new_hold_source(Conn *c, Src *x, const char *text) {
    memset(x, 0, sizeof *x);
    x->text = text;
    x->src = wl_data_device_manager_create_data_source(c->ddm);
    wl_data_source_add_listener(x->src, &hsrc_l, x);
    wl_data_source_offer(x->src, "text/plain;charset=utf-8");
    wl_data_source_offer(x->src, "text/plain");
}

/* what the Android data device is told about the selection: -1 nothing yet, 0 none (NULL), 1 an offer */
static int droid_last_sel = -1;
static void doffer_offer(void *d, struct wl_data_offer *o, const char *m) { (void)d; (void)o; (void)m; }
static void doffer_source_actions(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static void doffer_action(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static const struct wl_data_offer_listener doffer_l = { doffer_offer, doffer_source_actions, doffer_action };
static void ddev_data_offer(void *d, struct wl_data_device *dev, struct wl_data_offer *o) { (void)d; (void)dev; if (o) wl_data_offer_add_listener(o, &doffer_l, NULL); }
static void ddev_enter(void *d, struct wl_data_device *dev, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o) { (void)d; (void)dev; (void)s; (void)sf; (void)x; (void)y; (void)o; }
static void ddev_leave(void *d, struct wl_data_device *dev) { (void)d; (void)dev; }
static void ddev_motion(void *d, struct wl_data_device *dev, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)dev; (void)t; (void)x; (void)y; }
static void ddev_drop(void *d, struct wl_data_device *dev) { (void)d; (void)dev; }
static void ddev_selection(void *d, struct wl_data_device *dev, struct wl_data_offer *o) { (void)dev; droid_last_sel = o ? 1 : 0; if (d) ((Conn *)d)->sel_events++; }
static const struct wl_data_device_listener ddev_l = { ddev_data_offer, ddev_enter, ddev_leave, ddev_motion, ddev_drop, ddev_selection };

/* the ordinary client's data device, to receive (paste) the current selection */
static struct wl_data_offer *plain_cur;
static void pddev_data_offer(void *d, struct wl_data_device *dev, struct wl_data_offer *o) { (void)d; (void)dev; if (o) wl_data_offer_add_listener(o, &doffer_l, NULL); }
static void pddev_selection(void *d, struct wl_data_device *dev, struct wl_data_offer *o) { (void)dev; plain_cur = o; if (d) ((Conn *)d)->sel_events++; }
static const struct wl_data_device_listener pddev_l = { pddev_data_offer, ddev_enter, ddev_leave, ddev_motion, ddev_drop, pddev_selection };
static size_t recv_offer(struct wl_display *dpy, struct wl_data_offer *o, const char *mime, char *buf, size_t size) {
    int p[2];
    buf[0] = 0;
    if (!o || pipe(p)) return 0;
    wl_data_offer_receive(o, mime, p[1]);
    close(p[1]);
    wl_display_flush(dpy);
    size_t n = 0;
    double end = now() + 2;
    while (n + 1 < size && now() < end) {
        wl_display_dispatch_pending(dpy);
        struct pollfd q = { p[0], POLLIN, 0 };
        if (poll(&q, 1, 50) <= 0) continue;
        ssize_t r = read(p[0], buf + n, size - 1 - n);
        if (r <= 0) break;
        n += (size_t)r;
    }
    buf[n] = 0;
    close(p[0]);
    return n;
}

/* dispatch c->dpy until cond(c) or the timeout */
static int wait_for(Conn *c, int (*cond)(Conn *), double secs) {
    double end = now() + secs;
    while ((!cond || !cond(c)) && now() < end) {
        wl_display_flush(c->dpy);
        struct pollfd p = { wl_display_get_fd(c->dpy), POLLIN, 0 };
        if (poll(&p, 1, 50) > 0) { if (wl_display_dispatch(c->dpy) < 0) return 0; }
        else wl_display_dispatch_pending(c->dpy);
    }
    return cond ? cond(c) : 1;
}
static int focus_cond(Conn *c) { return c->focused; }

/* dispatch c->dpy until x was asked for its data (x->sends > 0) or the timeout */
static int wait_sends(Conn *c, Src *x, double secs) {
    double end = now() + secs;
    while (x->sends == 0 && now() < end) {
        wl_display_flush(c->dpy);
        struct pollfd p = { wl_display_get_fd(c->dpy), POLLIN, 0 };
        if (poll(&p, 1, 50) > 0) { if (wl_display_dispatch(c->dpy) < 0) break; }
        else wl_display_dispatch_pending(c->dpy);
    }
    return x->sends;
}
/* flush a request and let the server act on it, deterministically (no fixed sleep) */
static void settle(Conn *c, int n) { for (int i = 0; i < n; i++) if (wl_display_roundtrip(c->dpy) < 0) return; }
/* dispatch two connections together for secs */
static void pump2(Conn *a, Conn *b, double secs) {
    double end = now() + secs;
    while (now() < end) {
        wl_display_flush(a->dpy); wl_display_flush(b->dpy);
        struct pollfd ps[2] = { { wl_display_get_fd(a->dpy), POLLIN, 0 }, { wl_display_get_fd(b->dpy), POLLIN, 0 } };
        if (poll(ps, 2, 50) > 0) {
            if (ps[0].revents && wl_display_dispatch(a->dpy) < 0) break;
            if (ps[1].revents && wl_display_dispatch(b->dpy) < 0) break;
        } else { wl_display_dispatch_pending(a->dpy); wl_display_dispatch_pending(b->dpy); }
    }
}

/* put one real key press+release into whatever window holds the keyboard (the hooks go through wl.c's real input
 * path, so lord-server records it as recent input), and wait until the observer connection has seen the press. */
static int press_real_key(Conn *observer, double secs) {
    int before = observer->keys;
    if (th("key %d 1", KEY_A) != 0 || th("key %d 0", KEY_A) != 0) return -1;   /* -1: no test hooks */
    double end = now() + secs;
    while (observer->keys == before && now() < end) {
        wl_display_flush(observer->dpy);
        struct pollfd p = { wl_display_get_fd(observer->dpy), POLLIN, 0 };
        if (poll(&p, 1, 50) > 0) { if (wl_display_dispatch(observer->dpy) < 0) break; }
        else wl_display_dispatch_pending(observer->dpy);
    }
    return observer->keys > before;
}

/* prepare a toplevel up to its first configure (the slow part) without a buffer: it is not mapped yet and takes no
 * keyboard. win_show then attaches a buffer, which maps it and hands it the keyboard — the quick part. */
static int win_prepare(Conn *c, Win *w, const char *app_id) {
    memset(w, 0, sizeof *w);
    w->fd = -1;
    c->configured = 0;
    w->s = wl_compositor_create_surface(c->comp);
    w->xs = xdg_wm_base_get_xdg_surface(c->wm, w->s);
    xdg_surface_add_listener(w->xs, &xs_l, c);
    w->top = xdg_surface_get_toplevel(w->xs);
    xdg_toplevel_add_listener(w->top, &top_l, c);
    xdg_toplevel_set_title(w->top, "droidclip test");
    xdg_toplevel_set_app_id(w->top, app_id);
    wl_surface_commit(w->s);
    double end = now() + 10;
    while (!c->configured && now() < end) if (wl_display_dispatch(c->dpy) < 0) return 0;
    if (!c->configured) return 0;
    int wd = 240, ht = 120, stride = wd * 4;
    w->map = (size_t)stride * ht;
    w->fd = memfd_create("droidclip", MFD_CLOEXEC);
    if (w->fd < 0 || ftruncate(w->fd, (off_t)w->map)) return 0;
    w->px = mmap(NULL, w->map, PROT_READ | PROT_WRITE, MAP_SHARED, w->fd, 0);
    if (w->px == MAP_FAILED) { w->px = NULL; return 0; }
    for (int i = 0; i < wd * ht; i++) ((uint32_t *)w->px)[i] = 0xff30a060;
    struct wl_shm_pool *pool = wl_shm_create_pool(c->shm, w->fd, stride * ht);
    w->buf = wl_shm_pool_create_buffer(pool, 0, wd, ht, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    return 1;
}
static void win_show(Conn *c, Win *w) { (void)c; wl_surface_attach(w->s, w->buf, 0, 0); wl_surface_commit(w->s); }
static void win_destroy(Win *w) {
    if (w->top) xdg_toplevel_destroy(w->top);
    if (w->xs) xdg_surface_destroy(w->xs);
    if (w->s) wl_surface_destroy(w->s);
    if (w->buf) wl_buffer_destroy(w->buf);
    if (w->px) munmap(w->px, w->map);
    if (w->fd >= 0) close(w->fd);
    memset(w, 0, sizeof *w);
    w->fd = -1;
}
/* prepare and map one window (the common case) */
static int map_window(Conn *c, Win *w, const char *app_id) {
    if (!win_prepare(c, w, app_id)) return 0;
    win_show(c, w);
    return 1;
}

/* open a second connection in the lordos.android security context, as droidbuf_client.c does */
static struct wl_display *android_connect(Conn *first) {
    if (!first->secman) { fprintf(stderr, "no security context manager\n"); return NULL; }
    char path[108];
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(path, sizeof path, "%.80s/droidclip-%d", getenv("XDG_RUNTIME_DIR"), (int)getpid());
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), p[2];
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 4) || pipe(p)) { perror("socket"); return NULL; }
    struct wp_security_context_v1 *sc = wp_security_context_manager_v1_create_listener(first->secman, l, p[0]);
    wp_security_context_v1_set_sandbox_engine(sc, "lordos.android");
    wp_security_context_v1_set_app_id(sc, "org.lordos.android");
    wp_security_context_v1_set_instance_id(sc, "test");
    wp_security_context_v1_commit(sc);
    wl_display_roundtrip(first->dpy);
    int cfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct wl_display *dpy = NULL;
    if (cfd < 0 || connect(cfd, (struct sockaddr *)&a, sizeof a) || !(dpy = wl_display_connect_to_fd(cfd))) perror("connect");
    unlink(path);
    return dpy;
}

/* bring up an Android (sandboxed) connection on `droid`, using `plain` only for the security-context manager */
static int droid_up(Conn *plain, Conn *droid, struct wl_data_device **ddev) {
    droid->dpy = android_connect(plain);
    if (!droid->dpy) { fprintf(stderr, "no Android connection\n"); return 0; }
    bind_globals(droid);
    if (!droid->comp || !droid->shm || !droid->wm || !droid->seat || !droid->ddm) { fprintf(stderr, "a global is missing on the Android connection\n"); return 0; }
    xdg_wm_base_add_listener(droid->wm, &wm_l, NULL);
    struct wl_keyboard *kb = wl_seat_get_keyboard(droid->seat);
    wl_keyboard_add_listener(kb, &kb_l, droid);
    *ddev = wl_data_device_manager_get_data_device(droid->ddm, droid->seat);
    wl_data_device_add_listener(*ddev, &ddev_l, droid);
    return 1;
}

/* the x11secret / x11plain modes: an xcb owner has already put a clipboard on lord-server's X side (the headless
 * script ran build/droidclip-x11own first). A focused Android window is offered a secret one as nothing, a plain
 * one as an offer. */
static int run_x11_observe(int secret) {
    Conn plain = { 0 };
    plain.dpy = wl_display_connect(NULL);
    if (!plain.dpy) { fprintf(stderr, "no Wayland\n"); return 2; }
    bind_globals(&plain);
    if (!plain.secman) { fprintf(stderr, "no security context manager\n"); return 2; }
    xdg_wm_base_add_listener(plain.wm, &wm_l, NULL);
    Conn droid = { 0 };
    struct wl_data_device *ddev = NULL;
    if (!droid_up(&plain, &droid, &ddev)) return 2;
    Win w;
    droid_last_sel = -1;
    if (!map_window(&droid, &w, "org.lordos.android")) { printf("FAIL: could not map the Android window\n"); return 1; }
    if (!wait_for(&droid, focus_cond, 10)) { printf("FAIL: the Android window got no keyboard focus\n"); return 1; }
    pump2(&plain, &droid, 1.5);     /* let lord-server offer the current (X11) selection to the focused window */
    if (secret) check("a secret X11 clipboard is offered to the focused Android window as nothing", droid_last_sel, 0);
    else        check("a plain X11 clipboard is offered to the focused Android window", droid_last_sel, 1);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}

/* after a plain window is destroyed, the keyboard returns to the Android window: flush the destroy to the server and
 * pump both connections until the Android window is focused again. */
static int wait_droid_refocus(Conn *plain, Conn *droid) {
    wl_display_flush(plain->dpy);
    droid->focused = 0;
    double end = now() + 10;
    while (!droid->focused && now() < end) pump2(plain, droid, 0.1);
    return droid->focused;
}

/* one TOCTOU round: steal the keyboard to a fresh plain window and paste the current selection into `got`.
 * win_prepare is done first (the slow part) so win_show (the steal) is quick; `prepped` returns the prepared
 * window so the caller can set a held droid source between prepare and show. */
static int steal_and_paste(Conn *plain, Conn *droid, char *got, size_t gotsz, Win *prepped) {
    plain_cur = NULL;
    plain->sel_events = 0;
    plain->focused = 0;
    win_show(plain, prepped);
    double end = now() + 10;
    while ((droid->focused || !plain->focused || plain->sel_events == 0) && now() < end) pump2(plain, droid, 0.1);
    if (droid->focused) { printf("FAIL: the Android window kept the keyboard\n"); return -1; }
    if (!plain->focused || plain->sel_events == 0) { printf("FAIL: the plain window got no focus or no selection\n"); return -1; }
    recv_offer(plain->dpy, plain_cur, "text/plain;charset=utf-8", got, gotsz);
    return (int)strlen(got);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);           /* a late write_held() goes to a pipe lord-server already closed */
    if (argc > 1 && !strcmp(argv[1], "x11secret")) return run_x11_observe(1);
    if (argc > 1 && !strcmp(argv[1], "x11plain")) return run_x11_observe(0);

    Conn plain = { 0 };
    plain.dpy = wl_display_connect(NULL);
    if (!plain.dpy) { fprintf(stderr, "no Wayland\n"); return 2; }
    bind_globals(&plain);
    if (!plain.comp || !plain.shm || !plain.wm || !plain.seat || !plain.ddm || !plain.secman) { fprintf(stderr, "a global is missing\n"); return 2; }
    xdg_wm_base_add_listener(plain.wm, &wm_l, NULL);
    struct wl_keyboard *pkb = wl_seat_get_keyboard(plain.seat);
    wl_keyboard_add_listener(pkb, &kb_l, &plain);
    struct wl_data_device *pdev = wl_data_device_manager_get_data_device(plain.ddm, plain.seat);
    wl_data_device_add_listener(pdev, &pddev_l, &plain);

    /* an ordinary client with no window sets the selection: lord-server still reads it (clipboard managers,
     * wl-copy and the like do this without the keyboard) */
    Src po;
    new_source(&plain, &po, "plain-client-text");
    wl_data_device_set_selection(pdev, po.src, 0);
    wait_for(&plain, NULL, 0.8);
    check("an ordinary client's selection is accepted without focus", po.sends >= 1, 1);

    /* the Android (sandboxed) connection */
    Conn droid = { 0 };
    struct wl_data_device *ddev = NULL;
    if (!droid_up(&plain, &droid, &ddev)) return 2;

    /* the primary-selection manager is hidden from the Android connection (no primary selection for Android, so no
     * secret can ride one there), and still present for the ordinary connection. */
    check("the primary-selection manager is present for an ordinary client", plain.saw_primary_mgr, 1);
    check("the primary-selection manager is hidden from an Android client", droid.saw_primary_mgr, 0);

    /* the Android client has no window: no keyboard, no input. Its set_selection is refused, so the source is never
     * asked for data and the ordinary client's selection stays. */
    Src dno;
    new_source(&droid, &dno, "android-no-focus");
    wl_data_device_set_selection(ddev, dno.src, 0);
    settle(&droid, 2);
    settle(&plain, 2);
    check("an Android client's selection is refused without focus", dno.sends, 0);
    check("the refused Android source is cancelled so the client frees it", dno.cancelled, 1);
    check("the refused attempt did not replace the ordinary selection", po.cancelled, 0);

    /* the Android window takes the keyboard. */
    Win dwin;
    if (!map_window(&droid, &dwin, "org.lordos.android")) { printf("FAIL: could not map the Android window\n"); return 1; }
    if (!wait_for(&droid, focus_cond, 10)) { printf("FAIL: the Android window got no keyboard focus\n"); return 1; }
    wait_for(&droid, NULL, 0.3);

    /* focus alone, with no real input, is not enough: a set_selection with only the enter serial is refused. */
    Src dent;
    new_source(&droid, &dent, "android-enter-only");
    wl_data_device_set_selection(ddev, dent.src, droid.enter_serial);
    settle(&droid, 2);
    check("an Android selection with only a focus enter (no real input) is refused", dent.sends, 0);

    /* re-binding the keyboard does not count as input either (seat_get_keyboard must not refresh the record). */
    struct wl_keyboard *kb2 = wl_seat_get_keyboard(droid.seat);
    wl_keyboard_add_listener(kb2, &kb_l, &droid);
    settle(&droid, 2);
    Src dgk;
    new_source(&droid, &dgk, "android-get-keyboard");
    wl_data_device_set_selection(ddev, dgk.src, droid.enter_serial);
    settle(&droid, 2);
    check("a repeated wl_seat.get_keyboard does not stand in for input: still refused", dgk.sends, 0);

    /* a real key press reaches the focused Android window: now its set_selection is accepted. */
    int kp = press_real_key(&droid, 3);
    if (kp < 0) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }
    check("a real key press reached the focused Android window", kp, 1);
    Src dok;
    new_source(&droid, &dok, "android-focused");
    wl_data_device_set_selection(ddev, dok.src, droid.enter_serial);
    check("an Android selection is accepted after a real key press while focused", wait_sends(&droid, &dok, 3) >= 1, 1);

    /* a selection the person marked secret in LordOS is never offered to the focused Android window. */
    droid_last_sel = -1;
    Src psec;
    new_secret_source(&plain, &psec, "s3cr3t");
    wl_data_device_set_selection(pdev, psec.src, 0);
    settle(&plain, 2);
    double se = now() + 3;
    while (droid_last_sel < 0 && now() < se) pump2(&plain, &droid, 0.1);
    check("a secret selection is offered to the focused Android window as nothing", droid_last_sel, 0);

    /* ---- TOCTOU rounds: each puts a droid-owned selection in place while the window is focused, then steals the
     *      keyboard to a fresh plain window and pastes. A good copy comes back; a dropped read comes back empty. ---- */

    /* round 1 (positive control): a good droid copy is served to a Linux paster from lord-server's stored copy, and
     * the Android client is not asked for it again. */
    press_real_key(&droid, 3);
    Src dok1;
    new_source(&droid, &dok1, "android-stored");
    wl_data_device_set_selection(ddev, dok1.src, droid.enter_serial);
    if (wait_sends(&droid, &dok1, 3) < 1) { printf("FAIL: round 1 copy was refused\n"); return 1; }
    Win p1; if (!win_prepare(&plain, &p1, "plain-1")) { printf("FAIL: could not prepare plain window\n"); return 1; }
    char got[256];
    int n1 = steal_and_paste(&plain, &droid, got, sizeof got, &p1);
    if (n1 < 0) return 1;
    check("a Linux app pasting a good Android selection gets lord-server's stored copy", !strcmp(got, "android-stored"), 1);
    check("and the Android client is not asked for it a second time", dok1.sends, 1);
    win_destroy(&p1);
    if (!wait_droid_refocus(&plain, &droid)) { printf("FAIL: the keyboard did not return to the Android window\n"); return 1; }

    /* round 2 (deadline): the read is left unanswered past the 1 s deadline while the window keeps the keyboard, then
     * answered late. lord-server has dropped it, so the paste is empty and the source is not asked again. */
    press_real_key(&droid, 3);
    Src dh1;
    new_hold_source(&droid, &dh1, "android-deadline");
    wl_data_device_set_selection(ddev, dh1.src, droid.enter_serial);
    if (wait_sends(&droid, &dh1, 3) < 1) { printf("FAIL: round 2 source was never asked\n"); return 1; }
    pump2(&plain, &droid, 1.4);         /* past the 1 s deadline, still focused */
    write_held("android-deadline");     /* answer late: lord-server has already given up the read */
    settle(&droid, 2);
    Win p2; if (!win_prepare(&plain, &p2, "plain-2")) { printf("FAIL: could not prepare plain window\n"); return 1; }
    int n2 = steal_and_paste(&plain, &droid, got, sizeof got, &p2);
    if (n2 < 0) return 1;
    check("a droid read answered after the 1 s deadline is dropped: the paste is empty", got[0], 0);
    check("the deadline-dropped source is not asked a second time", dh1.sends, 1);
    win_destroy(&p2);
    if (!wait_droid_refocus(&plain, &droid)) { printf("FAIL: the keyboard did not return to the Android window\n"); return 1; }

    /* round 3 (focus leaves): the read is pending when the keyboard moves away. lord-server drops it, so the late
     * answer never lands: empty paste, no second ask. The window is prepared first so the steal is well under 1 s and
     * cannot be confused with the deadline. */
    press_real_key(&droid, 3);
    Win p3; if (!win_prepare(&plain, &p3, "plain-3")) { printf("FAIL: could not prepare plain window\n"); return 1; }
    Src dh2;
    new_hold_source(&droid, &dh2, "android-focusleave");
    wl_data_device_set_selection(ddev, dh2.src, droid.enter_serial);
    if (wait_sends(&droid, &dh2, 3) < 1) { printf("FAIL: round 3 source was never asked\n"); return 1; }
    double t0 = now();
    plain_cur = NULL; plain.sel_events = 0; plain.focused = 0;
    win_show(&plain, &p3);
    double end3 = now() + 10;
    while (droid.focused && now() < end3) pump2(&plain, &droid, 0.1);
    double leave_dt = now() - t0;
    write_held("android-focusleave");
    settle(&droid, 2);              /* let the late write land (nowhere: the reader is gone) before the paste */
    if (droid.focused) { printf("FAIL: the Android window kept the keyboard\n"); return 1; }
    if (leave_dt > 0.8) { printf("inconclusive: the keyboard took %.2fs to move, near the 1s deadline\n", leave_dt); }
    else {
        while ((!plain.focused || plain.sel_events == 0) && now() < end3) pump2(&plain, &droid, 0.1);
        recv_offer(plain.dpy, plain_cur, "text/plain;charset=utf-8", got, sizeof got);
        check("a droid read still pending when the keyboard leaves is dropped: the paste is empty", got[0], 0);
        check("the focus-dropped source is not asked a second time", dh2.sends, 1);
    }

    /* focus, not just recent input, is required: the Android client still had a key moments ago (its serial is recent)
     * but no longer holds the keyboard, so a new set_selection is refused. */
    Src dlost;
    new_source(&droid, &dlost, "android-lost-focus");
    wl_data_device_set_selection(ddev, dlost.src, droid.enter_serial);
    settle(&droid, 2);
    check("an Android selection is refused once the window has lost the keyboard", dlost.sends, 0);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
