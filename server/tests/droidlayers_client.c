/* droidlayers_client.c — stands in for Android's composer with lordos-layer-source-v1 against a headless
 * build/lord-server-test (tests/droidlayers_headless.sh): a window of one app, in a security context named as lord-droid's,
 * whose picture is two subsurfaces. It says who owns each and asks the server ("droid", testhooks.h) what an agent's input
 * would be judged by. With "old" it is a composer that doesn't speak the protocol. Exit 1 on a failure. */
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>

#include "client/lordos-layer-source-v1-client-protocol.h"
#include "client/security-context-v1-client-protocol.h"
#include "client/xdg-shell-client-protocol.h"

#define PKG "org.example.app"
static struct wl_compositor *comp;
static struct wl_subcompositor *sub;
static struct wl_shm *shm;
static struct xdg_wm_base *wm;
static struct wp_security_context_manager_v1 *scm;
static struct lordos_layer_source_manager_v1 *lsm;
static struct wl_display *dpy;
static int configured, bad;

static void guard(void *d, struct lordos_layer_source_manager_v1 *m, const char *pkg) { (void)d; (void)m; (void)pkg; }
static const struct lordos_layer_source_manager_v1_listener lsm_l = { guard };
static void ping(void *d, struct xdg_wm_base *b, uint32_t s) { (void)d; xdg_wm_base_pong(b, s); }
static const struct xdg_wm_base_listener wm_l = { ping };
static void global(void *d, struct wl_registry *r, uint32_t id, const char *i, uint32_t v) {
    (void)d; (void)v;
    if (!strcmp(i, wl_compositor_interface.name)) comp = wl_registry_bind(r, id, &wl_compositor_interface, 4);
    else if (!strcmp(i, wl_subcompositor_interface.name)) sub = wl_registry_bind(r, id, &wl_subcompositor_interface, 1);
    else if (!strcmp(i, wl_shm_interface.name)) shm = wl_registry_bind(r, id, &wl_shm_interface, 1);
    else if (!strcmp(i, xdg_wm_base_interface.name)) { wm = wl_registry_bind(r, id, &xdg_wm_base_interface, 1); xdg_wm_base_add_listener(wm, &wm_l, NULL); }
    else if (!strcmp(i, wp_security_context_manager_v1_interface.name)) scm = wl_registry_bind(r, id, &wp_security_context_manager_v1_interface, 1);
    else if (!strcmp(i, lordos_layer_source_manager_v1_interface.name)) {
        lsm = wl_registry_bind(r, id, &lordos_layer_source_manager_v1_interface, 1);
        lordos_layer_source_manager_v1_add_listener(lsm, &lsm_l, NULL);
    }
}
static void gone(void *d, struct wl_registry *r, uint32_t id) { (void)d; (void)r; (void)id; }
static const struct wl_registry_listener reg_l = { global, gone };
static void conf(void *d, struct xdg_surface *x, uint32_t s) { (void)d; xdg_surface_ack_configure(x, s); configured = 1; }
static const struct xdg_surface_listener xs_l = { conf };
static void top_conf(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static const struct xdg_toplevel_listener top_l = { .configure = top_conf, .close = top_close };

static struct wl_buffer *picture(int w, int h, uint32_t color) {
    int fd = memfd_create("droidlayers", MFD_CLOEXEC);
    size_t n = (size_t)w * (size_t)h * 4;
    if (fd < 0 || ftruncate(fd, (off_t)n)) exit(2);
    uint32_t *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) exit(2);
    for (size_t i = 0; i < n / 4; i++) p[i] = color;
    munmap(p, n);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int)n);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return b;
}
static void show(struct wl_surface *s, struct wl_buffer *b) { wl_surface_attach(s, b, 0, 0); wl_surface_damage(s, 0, 0, 4096, 4096); wl_surface_commit(s); }

/* what the server says of the window now, once everything sent so far was handled */
static void expect(const char *what, const char *want) {
    static int fd = -1;
    char r[320] = "";
    if (wl_display_roundtrip(dpy) < 0) { printf("FAIL %s: the connection ended (%s)\n", what, strerror(wl_display_get_error(dpy))); exit(1); }
    if (fd < 0) {
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-test-hooks.sock", getenv("XDG_RUNTIME_DIR"));
        fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) exit(77);
    }
    ssize_t n = send(fd, "droid", 5, 0) == 5 ? recv(fd, r, sizeof r - 1, 0) : -1;
    if (n >= 0) r[n] = 0;
    int ok = !strcmp(r, want);
    printf("%s %s: %s%s%s\n", ok ? "ok  " : "FAIL", what, r, ok ? "" : ", expected ", ok ? "" : want);
    bad |= !ok;
}

int main(int argc, char **argv) {
    int old = argc > 1 && !strcmp(argv[1], "old");
    struct wl_display *host = wl_display_connect(NULL);
    if (!host) return 77;
    wl_registry_add_listener(wl_display_get_registry(host), &reg_l, NULL);
    wl_display_roundtrip(host);
    if (!scm) return 77;
    if (lsm) { printf("FAIL an ordinary client is offered lordos_layer_source_manager_v1\n"); return 1; }
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/droidlayers.sock", getenv("XDG_RUNTIME_DIR"));
    unlink(a.sun_path);
    int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), live[2];
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 1) || pipe(live)) return 2;
    struct wp_security_context_v1 *sc = wp_security_context_manager_v1_create_listener(scm, l, live[0]);
    wp_security_context_v1_set_sandbox_engine(sc, "lordos.android");
    wp_security_context_v1_set_app_id(sc, "lordos-android");
    wp_security_context_v1_set_instance_id(sc, "test");
    wp_security_context_v1_commit(sc);
    wl_display_roundtrip(host);
    comp = NULL; sub = NULL; shm = NULL; wm = NULL; lsm = NULL;
    dpy = wl_display_connect(a.sun_path);
    if (!dpy) return 2;
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !sub || !shm || !wm || !lsm) { printf("FAIL a global is missing in the security context\n"); return 1; }

    struct wl_surface *root = wl_compositor_create_surface(comp), *app = wl_compositor_create_surface(comp), *over = wl_compositor_create_surface(comp);
    wl_subcompositor_get_subsurface(sub, app, root);
    wl_subsurface_set_position(wl_subcompositor_get_subsurface(sub, over, root), 100, 80);
    struct lordos_layer_source_v1 *r_s = NULL, *app_s = NULL, *over_s = NULL;
    if (!old) {
        r_s = lordos_layer_source_manager_v1_get_layer_source(lsm, root);
        app_s = lordos_layer_source_manager_v1_get_layer_source(lsm, app);
        over_s = lordos_layer_source_manager_v1_get_layer_source(lsm, over);
    }
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, root);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_app_id(top, "waydroid." PKG);
    wl_surface_commit(root);
    while (!configured) if (wl_display_dispatch(dpy) < 0) return 2;
    struct wl_buffer *back = picture(600, 400, 0xff000000), *pic = picture(600, 400, 0xff3ddc84), *box = picture(300, 200, 0xff444a50);
    if (app_s) lordos_layer_source_v1_set_owner(app_s, 10123, PKG);
    show(app, pic);
    show(root, back);
    if (old) {
        expect("a composer that doesn't say whose the layers are", "ok 0 " PKG);
        return bad;
    }
    expect("the layer has an owner, the frame isn't said to be whole", "ok 0 " PKG);
    lordos_layer_source_v1_set_frame(r_s, LORDOS_LAYER_SOURCE_V1_FRAME_COMPLETE);
    expect("\"complete\" waits for the window's commit", "ok 0 " PKG);
    wl_surface_commit(root);
    expect("every layer is the app's, but Android doesn't say it keeps an agent's input to it", "ok 0 " PKG);
    lordos_layer_source_manager_v1_ready(lsm);
    expect("every layer is the app's", "ok 1 " PKG);

    lordos_layer_source_v1_set_owner(over_s, 10034, "com.android.packageinstaller");
    show(over, box);
    expect("the installer drawn over it", "ok -1 " PKG);
    show(over, NULL);
    expect("the installer gone", "ok 1 " PKG);
    lordos_layer_source_v1_set_owner(over_s, 10123, PKG);
    show(over, box);
    expect("a menu of the app's own", "ok 1 " PKG);
    lordos_layer_source_v1_set_owner(over_s, UINT32_MAX, "");
    wl_surface_commit(over);
    expect("a layer nobody vouches for", "ok 0 " PKG);
    lordos_layer_source_v1_set_owner(over_s, 10999, PKG);
    wl_surface_commit(over);
    expect("the app's name with another uid", "ok -1 " PKG);
    show(over, NULL);
    lordos_layer_source_v1_set_frame(r_s, LORDOS_LAYER_SOURCE_V1_FRAME_UNKNOWN);
    expect("\"unknown\" counts without a commit", "ok 0 " PKG);
    lordos_layer_source_v1_set_frame(r_s, LORDOS_LAYER_SOURCE_V1_FRAME_COMPLETE);
    wl_surface_commit(root);
    expect("whole again", "ok 1 " PKG);
    /* more layers than the server keeps for a window: the last one, which it doesn't, is the installer's */
    struct wl_surface *many[16];
    struct wl_subsurface *subs[16];
    struct lordos_layer_source_v1 *who[16];
    for (int i = 0; i < 16; i++) {
        many[i] = wl_compositor_create_surface(comp);
        subs[i] = wl_subcompositor_get_subsurface(sub, many[i], root);
        who[i] = lordos_layer_source_manager_v1_get_layer_source(lsm, many[i]);
        if (i == 15) lordos_layer_source_v1_set_owner(who[i], 10034, "com.android.packageinstaller");
        else lordos_layer_source_v1_set_owner(who[i], 10123, PKG);
        show(many[i], box);
    }
    expect("more layers than the server keeps", "ok 0 " PKG);
    for (int i = 15; i >= 0; i--) { lordos_layer_source_v1_destroy(who[i]); wl_subsurface_destroy(subs[i]); wl_surface_destroy(many[i]); }
    expect("those layers gone", "ok 1 " PKG);
    lordos_layer_source_v1_destroy(app_s);
    expect("the layer's source was destroyed", "ok 0 " PKG);
    return bad;
}
