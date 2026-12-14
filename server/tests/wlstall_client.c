/* wlstall_client.c — a busy client across a compositor that stops for a while. lord-server can be stalled for seconds
 * (a long paint, a suspended machine, a debugger, SIGSTOP); an app that goes on committing by its own clock (Android's
 * composer, several windows on every frame) queues its requests meanwhile, and when lord-server is back it answers them
 * all at once: frame callbacks, buffer releases, a delete_id for every callback, buffer and region. If the app is not
 * reading right then (it is still writing its backlog), those events wait in lord-server's buffer for that client.
 * libwayland-server's default for that buffer is 4096 bytes: past it the event cannot be queued and the client is
 * destroyed ("error in client communication"), which the app sees as "Connection reset by peer" with no protocol error.
 * wl.c raises the limit (WL_CLIENT_BUFFER_MAX).
 *
 * Usage: wlstall-client <lord-server's pid> [windows] [frames per second] [ms without reading after each stop]
 *        wlstall-client <lord-server's pid> flood
 * The pid is the headless test server tests/wlstall_headless.sh started, never a session's. Four times: SIGSTOP, two
 * seconds of frames from every window (a new buffer, attach, damage, frame, a region set as the input region and
 * destroyed, commit, the old buffer destroyed) with nothing read, SIGCONT, then more frames while only writing, and only
 * then the events are read. With flood nothing is stopped: 8 windows send frames and never read, up to FLOOD_FRAMES of
 * them (their delete_ids alone are several times the limit): the limit is still a limit, and lord-server must close
 * this client. Prints ok/FAIL per check; exit 1 on a failure. */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"

#define MAXWIN 16
#define FLOOD_FRAMES 100000     /* window frames: 24 bytes of delete_id each at the least, 2.4 MB */
#define SIDE 64

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct wl_shm_pool *pool;
static int fails, checks;
static long done_events, release_events;

typedef struct { struct wl_surface *surf; struct xdg_surface *xs; struct xdg_toplevel *top; struct wl_buffer *buf; int configured; } Win;
static Win win[MAXWIN];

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

static void cb_done(void *d, struct wl_callback *cb, uint32_t t) { (void)d; (void)t; done_events++; wl_callback_destroy(cb); }
static const struct wl_callback_listener cb_l = { cb_done };
static void buf_release(void *d, struct wl_buffer *b) { (void)d; (void)b; release_events++; }
static const struct wl_buffer_listener buf_l = { buf_release };
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) { Win *w = d; xdg_surface_ack_configure(xs, serial); w->configured = 1; }
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };
static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

/* one frame of one window, as a composer that does not wait for the frame callback sends it */
static void frame(Win *w, int f) {
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, SIDE, SIDE, SIDE * 4, WL_SHM_FORMAT_XRGB8888);
    wl_buffer_add_listener(b, &buf_l, NULL);
    wl_surface_attach(w->surf, b, 0, 0);
    wl_surface_damage(w->surf, 0, 0, SIDE, SIDE);
    wl_callback_add_listener(wl_surface_frame(w->surf), &cb_l, NULL);
    struct wl_region *rg = wl_compositor_create_region(comp);
    wl_region_add(rg, f % 8, 0, SIDE - 8, SIDE);
    wl_surface_set_input_region(w->surf, rg);
    wl_region_destroy(rg);
    wl_surface_commit(w->surf);
    if (w->buf) wl_buffer_destroy(w->buf);
    w->buf = b;
}
/* write what is queued; with wait, until all of it is out (POLLOUT only: nothing is read, as an app in the middle of
 * its frame does). 0, or -1 when the connection is gone. */
static int flush_out(int wait) {
    for (;;) {
        if (wl_display_flush(dpy) >= 0) return 0;
        if (errno != EAGAIN) return -1;
        if (!wait) return 0;
        struct pollfd p = { wl_display_get_fd(dpy), POLLOUT, 0 };
        if (poll(&p, 1, 5000) <= 0) return -1;
    }
}
/* read and dispatch for ms. 0, or -1 when the connection is gone. */
static int pump(int ms) {
    double end = now_ms() + ms;
    while (now_ms() < end) {
        if (flush_out(0)) return -1;
        struct pollfd p = { wl_display_get_fd(dpy), POLLIN, 0 };
        int left = (int)(end - now_ms());
        if (poll(&p, 1, left < 1 ? 1 : left > 20 ? 20 : left) > 0) { if (wl_display_dispatch(dpy) < 0) return -1; }
        else if (wl_display_dispatch_pending(dpy) < 0) return -1;
    }
    return 0;
}
static void nap(double ms) {
    struct timespec t = { (time_t)(ms / 1000), (long)((ms - (long)(ms / 1000) * 1000) * 1e6) };
    nanosleep(&t, NULL);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: wlstall-client <pid of the test lord-server> [windows] [fps] [ms without reading]\n"); return 2; }
    const pid_t server = (pid_t)atol(argv[1]);
    const int flood = argc > 2 && !strcmp(argv[2], "flood");
    int nwin = flood ? 8 : argc > 2 ? atoi(argv[2]) : 6, fps = argc > 3 ? atoi(argv[3]) : 60, blind = argc > 4 ? atoi(argv[4]) : 300;
    if (server <= 1 || nwin < 1 || nwin > MAXWIN || fps < 1 || fps > 2000 || blind < 0 || blind > 5000) { fprintf(stderr, "wlstall-client: bad arguments\n"); return 2; }
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "wlstall-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase) { fprintf(stderr, "wlstall-client: no compositor, shm or xdg_wm_base\n"); return 2; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    int size = SIDE * SIDE * 4, fd = memfd_create("wlstall-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); return 2; }
    pool = wl_shm_create_pool(shm, fd, size);
    for (int i = 0; i < nwin; i++) {
        Win *w = &win[i];
        w->surf = wl_compositor_create_surface(comp);
        w->xs = xdg_wm_base_get_xdg_surface(wmbase, w->surf);
        xdg_surface_add_listener(w->xs, &xs_l, w);
        w->top = xdg_surface_get_toplevel(w->xs);
        xdg_toplevel_add_listener(w->top, &top_l, w);
        xdg_toplevel_set_title(w->top, "stall");
        xdg_toplevel_set_app_id(w->top, "wlstall-client");
        wl_surface_commit(w->surf);
    }
    int lost = 0;
    for (double end = now_ms() + 5000; now_ms() < end && !lost;) {
        int all = 1;
        for (int i = 0; i < nwin; i++) all &= win[i].configured;
        if (all) break;
        lost = pump(50);
    }
    for (int i = 0; i < nwin; i++) if (win[i].configured) frame(&win[i], 0);
    lost = lost || pump(800);
    check("the windows are mapped and get frame callbacks", !lost && done_events >= nwin, "%ld callbacks for %d windows, lost %d", done_events, nwin, lost);
    if (lost || done_events < nwin) { printf("%d checks, %d failed\n", checks, fails); return 1; }

    long sent = 0;
    int f = 0;
    if (flood) {
        while (sent < FLOOD_FRAMES && !lost) {
            for (int i = 0; i < nwin; i++) frame(&win[i], ++f);
            sent += nwin;
            lost = flush_out(1);
        }
        check("a client that reads nothing is closed", lost, "%ld window frames sent and still connected", sent);
        printf("closed after %ld window frames\n%d checks, %d failed\n", sent, checks, fails);
        return fails ? 1 : 0;
    }
    for (int round = 0; round < 4 && !lost; round++) {
        if (kill(server, SIGSTOP)) { perror("SIGSTOP"); return 2; }
        for (double end = now_ms() + 2000; now_ms() < end;) {       /* lord-server is stopped: what is sent waits */
            for (int i = 0; i < nwin; i++) frame(&win[i], ++f);
            sent += nwin;
            flush_out(0);
            nap(1000.0 / fps);
        }
        kill(server, SIGCONT);
        /* it is back and answers; the app is in the middle of its frames: it writes and does not read yet */
        for (double end = now_ms() + blind; now_ms() < end && !lost;) {
            for (int i = 0; i < nwin; i++) frame(&win[i], ++f);
            sent += nwin;
            lost = flush_out(1);
            nap(1000.0 / fps);
        }
        lost = lost || pump(700);
        char what[96];
        snprintf(what, sizeof what, "stop %d: still connected after lord-server was stopped for 2 s", round + 1);
        check(what, !lost, "errno %d (%s), wl_display error %d", errno, strerror(errno), wl_display_get_error(dpy));
    }
    kill(server, SIGCONT);
    if (!lost) {
        int r = wl_display_roundtrip(dpy);
        check("a roundtrip at the end", r >= 0 && wl_display_get_error(dpy) == 0, "roundtrip %d, error %d", r, wl_display_get_error(dpy));
        check("the frames were answered", done_events > nwin && release_events > 0, "%ld callbacks, %ld releases for %ld frames", done_events, release_events, sent);
    }
    printf("%ld window frames sent, %ld frame callbacks, %ld releases\n%d checks, %d failed\n", sent, done_events, release_events, checks, fails);
    if (!lost) wl_display_disconnect(dpy);
    return fails ? 1 : 0;
}
