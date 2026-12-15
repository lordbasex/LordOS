/* wlburst_client.c — Android's composer across a desktop style switch (QA N-9). The composer commits every window by
 * its own clock (a new buffer, a frame callback and presentation feedback each time, never waiting for an answer) and
 * reads its events on its own schedule. A theme switch stalls lord-server for a second or more (the new theme's code
 * loads); meanwhile the composer's requests queue, and when lord-server is back it reads them all and answers each:
 * a frame callback (done, delete_id), presentation feedback (sync_output, presented, delete_id: 16 bytes to ask, 60
 * to answer), the old buffer's release and delete_id. Answered while the composer was still writing and not reading,
 * they filled lord-server's buffer for it: "Data too big for buffer (262140 + 36 > 262144)" (36 bytes: presented),
 * "error in client communication", and Android's four windows were made again with new ids.
 *
 * Usage: wlburst-client <bundle A> <bundle B> [switches] [windows] [frames per second] [ms without reading]
 *        wlburst-client hold
 * Against a headless build/lord-server-test with --test-hooks (tests/wlburst_headless.sh). Each round: the hooks'
 * "theme" switches to A, then B, then A..., and for the given ms every window commits its frames and nothing is read
 * (only written, as an app in the middle of its frames); then the events are read. It must stay connected, and every
 * window must still get frame callbacks after the last switch. Prints what lord-server sent it, by kind, ok/FAIL per
 * check; exit 1 on a failure, 77 without the hooks.
 * With hold: 4 windows that commit with a frame callback and presentation feedback (no new buffer, nothing else to
 * answer) and never read: what waits for a client is bounded too (FRAME_HOLD_MAX in src/wl/wl.c), so lord-server must
 * still close it at the limit. */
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
#include "client/presentation-time-client-protocol.h"

#define MAXWIN 8
#define SIDE 64
#define HOLD_FRAMES 400000      /* window frames of hold: many times FRAME_HOLD_MAX */

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct wp_presentation *pres;
static struct wl_seat *seat;
static struct wl_shm_pool *pool;
static int fails, checks;
static long n_done, n_release, n_presented, n_discarded, n_sync_output, n_xs_conf, n_top_conf, n_bounds, n_enter, n_leave,
    n_kb;

typedef struct { struct wl_surface *surf; struct xdg_surface *xs; struct xdg_toplevel *top; struct wl_buffer *buf; int configured; long done; } Win;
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
static void nap(double ms) {
    struct timespec t = { (time_t)(ms / 1000), (long)((ms - (long)(ms / 1000) * 1000) * 1e6) };
    nanosleep(&t, NULL);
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

static void cb_done(void *d, struct wl_callback *cb, uint32_t t) { Win *w = d; (void)t; n_done++; w->done++; wl_callback_destroy(cb); }
static const struct wl_callback_listener cb_l = { cb_done };
static void buf_release(void *d, struct wl_buffer *b) { (void)d; (void)b; n_release++; }
static const struct wl_buffer_listener buf_l = { buf_release };
static void fb_sync_output(void *d, struct wp_presentation_feedback *f, struct wl_output *o) { (void)d; (void)f; (void)o; n_sync_output++; }
static void fb_presented(void *d, struct wp_presentation_feedback *f, uint32_t a, uint32_t b, uint32_t c, uint32_t r, uint32_t e, uint32_t g, uint32_t k) {
    (void)d; (void)a; (void)b; (void)c; (void)r; (void)e; (void)g; (void)k;
    n_presented++;
    wp_presentation_feedback_destroy(f);
}
static void fb_discarded(void *d, struct wp_presentation_feedback *f) { (void)d; n_discarded++; wp_presentation_feedback_destroy(f); }
static const struct wp_presentation_feedback_listener fb_l = { fb_sync_output, fb_presented, fb_discarded };
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) { Win *w = d; n_xs_conf++; xdg_surface_ack_configure(xs, serial); w->configured = 1; }
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; n_top_conf++; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; n_bounds++; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };
static void surf_enter(void *d, struct wl_surface *s, struct wl_output *o) { (void)d; (void)s; (void)o; n_enter++; }
static void surf_leave(void *d, struct wl_surface *s, struct wl_output *o) { (void)d; (void)s; (void)o; n_leave++; }
static void surf_scale(void *d, struct wl_surface *s, int32_t f) { (void)d; (void)s; (void)f; }
static void surf_tf(void *d, struct wl_surface *s, uint32_t t) { (void)d; (void)s; (void)t; }
static const struct wl_surface_listener surf_l = { surf_enter, surf_leave, surf_scale, surf_tf };
static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t sz) { (void)d; (void)k; (void)f; (void)sz; close(fd); n_kb++; }
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *a) { (void)d; (void)k; (void)s; (void)sf; (void)a; n_kb++; }
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) { (void)d; (void)k; (void)s; (void)sf; n_kb++; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t, uint32_t key, uint32_t st) { (void)d; (void)k; (void)s; (void)t; (void)key; (void)st; n_kb++; }
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t a, uint32_t b, uint32_t c, uint32_t g) { (void)d; (void)k; (void)s; (void)a; (void)b; (void)c; (void)g; n_kb++; }
static void kb_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) { (void)d; (void)k; (void)r; (void)dl; n_kb++; }
static const struct wl_keyboard_listener kb_l = { kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, kb_repeat };
static void seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    (void)d;
    static int have;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !have) { have = 1; wl_keyboard_add_listener(wl_seat_get_keyboard(s), &kb_l, NULL); }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };
static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 6 ? ver : 6);
    else if (!strcmp(iface, wp_presentation_interface.name)) pres = wl_registry_bind(r, name, &wp_presentation_interface, 1);
    else if (!strcmp(iface, wl_output_interface.name)) wl_registry_bind(r, name, &wl_output_interface, 1);   /* sync_output names it */
    else if (!strcmp(iface, wl_seat_interface.name) && !seat) { seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5); wl_seat_add_listener(seat, &seat_l, NULL); }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

/* one frame of one window, as the composer sends it: it never waits for the frame callback */
static void frame(Win *w) {
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, SIDE, SIDE, SIDE * 4, WL_SHM_FORMAT_XRGB8888);
    wl_buffer_add_listener(b, &buf_l, NULL);
    wl_surface_attach(w->surf, b, 0, 0);
    wl_surface_damage_buffer(w->surf, 0, 0, SIDE, SIDE);
    wl_callback_add_listener(wl_surface_frame(w->surf), &cb_l, w);
    wp_presentation_feedback_add_listener(wp_presentation_feedback(pres, w->surf), &fb_l, NULL);
    wl_surface_commit(w->surf);
    if (w->buf) wl_buffer_destroy(w->buf);
    w->buf = b;
}
/* write what is queued without waiting (libwayland-client keeps the rest). 0, or -1 when the connection is gone. */
static int flush_out(void) {
    if (wl_display_flush(dpy) >= 0 || errno == EAGAIN) return 0;
    return -1;
}
/* read and dispatch for ms. 0, or -1 when the connection is gone. */
static int pump(int ms) {
    double end = now_ms() + ms;
    while (now_ms() < end) {
        if (flush_out()) return -1;
        struct pollfd p = { wl_display_get_fd(dpy), POLLIN, 0 };
        int left = (int)(end - now_ms());
        if (poll(&p, 1, left < 1 ? 1 : left > 20 ? 20 : left) > 0) { if (wl_display_dispatch(dpy) < 0) return -1; }
        else if (wl_display_dispatch_pending(dpy) < 0) return -1;
    }
    return 0;
}

/* hold: never reads; only frame callbacks and feedback to answer. 0 when it was closed. */
static int hold_flood(int nwin) {
    long sent = 0;
    int lost = 0;
    while (sent < HOLD_FRAMES && !lost) {
        for (int i = 0; i < nwin; i++) {
            Win *w = &win[i];
            wl_surface_damage_buffer(w->surf, 0, 0, 1, 1);
            wl_callback_add_listener(wl_surface_frame(w->surf), &cb_l, w);
            wp_presentation_feedback_add_listener(wp_presentation_feedback(pres, w->surf), &fb_l, NULL);
            wl_surface_commit(w->surf);
        }
        sent += nwin;
        for (;;) {          /* only writes, waiting for room: nothing is read */
            if (wl_display_flush(dpy) >= 0) break;
            if (errno != EAGAIN) { lost = 1; break; }
            struct pollfd p = { wl_display_get_fd(dpy), POLLOUT, 0 };
            if (poll(&p, 1, 5000) <= 0 || (p.revents & (POLLHUP | POLLERR))) { lost = 1; break; }
        }
    }
    check("a client that never reads, with only frame callbacks and feedback to answer, is closed", lost, "%ld window frames sent and still connected", sent);
    printf("closed after %ld window frames\n%d checks, %d failed\n", sent, checks, fails);
    return fails ? 1 : 0;
}

int main(int argc, char **argv) {
    const int hold = argc == 2 && !strcmp(argv[1], "hold");
    if (argc < 3 && !hold) { fprintf(stderr, "usage: wlburst-client <bundle A> <bundle B> [switches] [windows] [fps] [ms without reading] | hold\n"); return 2; }
    int switches = argc > 3 ? atoi(argv[3]) : 2, nwin = argc > 4 ? atoi(argv[4]) : 8, fps = argc > 5 ? atoi(argv[5]) : 120,
        blind = argc > 6 ? atoi(argv[6]) : 6000;
    if (hold) nwin = 4;
    if (switches < 1 || switches > 20 || nwin < 1 || nwin > MAXWIN || fps < 1 || fps > 1000 || blind < 0 || blind > 20000) {
        fprintf(stderr, "wlburst-client: bad arguments\n");
        return 2;
    }
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "wlburst-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wmbase || !pres) { fprintf(stderr, "wlburst-client: no compositor, shm, xdg_wm_base or wp_presentation\n"); return 2; }
    xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    int size = SIDE * SIDE * 4, fd = memfd_create("wlburst-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); return 2; }
    pool = wl_shm_create_pool(shm, fd, size);
    for (int i = 0; i < nwin; i++) {
        Win *w = &win[i];
        w->surf = wl_compositor_create_surface(comp);
        wl_surface_add_listener(w->surf, &surf_l, w);
        w->xs = xdg_wm_base_get_xdg_surface(wmbase, w->surf);
        xdg_surface_add_listener(w->xs, &xs_l, w);
        w->top = xdg_surface_get_toplevel(w->xs);
        xdg_toplevel_add_listener(w->top, &top_l, w);
        xdg_toplevel_set_title(w->top, "burst");
        xdg_toplevel_set_app_id(w->top, "wlburst-client");
        wl_surface_commit(w->surf);
    }
    int lost = 0;
    for (double end = now_ms() + 5000; now_ms() < end && !lost;) {
        int all = 1;
        for (int i = 0; i < nwin; i++) all &= win[i].configured;
        if (all) break;
        lost = pump(50);
    }
    for (int i = 0; i < nwin; i++) if (win[i].configured) frame(&win[i]);
    lost = lost || pump(800);
    check("the windows are mapped and get frame callbacks", !lost && n_done >= nwin, "%ld callbacks for %d windows, lost %d", n_done, nwin, lost);
    if (lost || n_done < nwin) { printf("%d checks, %d failed\n", checks, fails); return 1; }
    if (hold) return hold_flood(nwin);
    if (th("painted")) { printf("skipped: needs lord-server-test --test-hooks\n"); return 77; }

    long sent = 0;
    for (int k = 0; k < switches && !lost; k++) {
        char cmd[1100];
        snprintf(cmd, sizeof cmd, "theme %s", argv[1 + k % 2]);
        if (th(cmd)) { check("the hooks take the theme switch", 0, "%s refused", cmd); break; }
        /* frames and nothing read: the switch (its stall, the remap into the new theme) falls in it */
        for (double end = now_ms() + blind; now_ms() < end && !lost;) {
            for (int i = 0; i < nwin; i++) frame(&win[i]);
            sent += nwin;
            lost = flush_out();
            nap(1000.0 / fps);
        }
        lost = lost || pump(1500);
        char what[96];
        snprintf(what, sizeof what, "switch %d: still connected", k + 1);
        check(what, !lost, "errno %d (%s), wl_display error %d", errno, strerror(errno), wl_display_get_error(dpy));
    }
    if (!lost) {
        long before[MAXWIN];
        for (int i = 0; i < nwin; i++) before[i] = win[i].done;
        for (int f = 0; f < 30 && !lost; f++) {
            for (int i = 0; i < nwin; i++) frame(&win[i]);
            lost = pump(1000 / 30);
        }
        lost = lost || pump(500);
        int all = !lost;
        for (int i = 0; i < nwin; i++) all &= win[i].done > before[i];
        check("every window still gets frame callbacks after the last switch", all, "lost %d", lost);
    }
    printf("%ld window frames; events read: %ld done, %ld presented, %ld discarded, %ld sync_output, %ld release, %ld xdg_surface.configure, "
           "%ld xdg_toplevel.configure, %ld bounds, %ld enter, %ld leave, %ld keyboard\n",
           sent, n_done, n_presented, n_discarded, n_sync_output, n_release, n_xs_conf, n_top_conf, n_bounds, n_enter, n_leave, n_kb);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
