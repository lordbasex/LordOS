/* droidlayers_test.c — which Android app drew each layer of a window (src/wl/droidlayers.h): the judgement, and the
 * protocol on the wire, a libwayland client as Android's composer against the real src/wl/droidlayers.c. */
#include "../src/wl/droidlayers.h"
#include "../src/wl/wlshell.h"
#include "client/lordos-layer-source-v1-client-protocol.h"

#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <wayland-client.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>

static int n, bad;
#define CHECK(c, ...) do { n++; if (!(c)) { bad++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define WA "com.whatsapp"
#define PC "com.android.permissioncontroller"

typedef struct { int told; uint32_t uid; const char *pkg; } L;
static int judge(const char *pkg, int frame, const L *l, int k) {
    DroidLayers j;
    droidlayers_begin(&j, pkg, frame);
    for (int i = 0; i < k; i++) droidlayers_add(&j, l[i].told, l[i].uid, l[i].pkg);
    return droidlayers_end(&j);
}
#define J(frame, ...) judge(WA, frame, (L[]){ __VA_ARGS__ }, (int)(sizeof((L[]){ __VA_ARGS__ }) / sizeof(L)))

static void judgement(void) {
    CHECK(J(1, { 1, 10123, WA }) == 1, "the app's own layer");
    CHECK(J(1, { 1, 10123, WA }, { 1, 10123, WA }) == 1, "its menu over it");
    CHECK(J(1, { 1, 10123, WA }, { 1, 10077, PC }) == -1, "a permission question over it");
    CHECK(J(1, { 1, 10077, PC }, { 1, 10123, WA }) == -1, "under it too: what the click does isn't known");
    CHECK(J(0, { 1, 10123, WA }, { 1, 10077, PC }) == -1, "and whatever the frame is");
    CHECK(J(1, { 1, 10123, WA }, { 1, 10080, "com.android.inputmethod.latin" }) == -1, "the keyboard: another app's");
    CHECK(J(0, { 1, 10123, WA }) == 0, "not every layer is told");
    CHECK(judge(WA, 1, NULL, 0) == 0, "no layer at all");
    CHECK(J(1, { 1, 10123, WA }, { 0, 0, NULL }) == 0, "one the composer said nothing about");
    CHECK(J(1, { 1, 10123, "" }) == 0, "a uid no package has");
    CHECK(J(1, { 1, 1000, WA }) == -1, "the system's uid under the app's name");
    CHECK(J(1, { 1, 1001000, WA }) == -1, "in another Android user as well");
    CHECK(J(1, { 1, 1010123, WA }) == 1, "an app in another Android user");
    CHECK(J(1, { 1, 10123, WA }, { 1, 10200, WA }) == -1, "two uids under one name");
    CHECK(J(1, { 1, 10123, "com.whatsapp.w4b" }) == -1, "a longer name");
    CHECK(judge("", 1, (L[]){ { 1, 10123, "" } }, 1) == 0 && judge(NULL, 1, (L[]){ { 1, 10123, WA } }, 1) != 1, "a window without a package");
}

/* ---- the wire ---- */
static struct wl_display *sd;
static struct wl_client *sc;
static int android = 1;
static int is_android(struct wl_client *c) { (void)c; return android; }
int wl__surface_id(struct wl_resource *s) { return s ? (int)wl_resource_get_id(s) : 0; }      /* droidlayers.c's only question to wl.c */
static void s_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void s_commit(struct wl_client *c, struct wl_resource *r) { (void)c; droidlayers_commit(wl__surface_id(r)); }
static const struct wl_surface_interface surf_impl = { .destroy = s_destroy, .commit = s_commit };
static void c_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) { (void)r; wl_resource_set_implementation(wl_resource_create(c, &wl_surface_interface, 4, id), &surf_impl, NULL, NULL); }
static const struct wl_compositor_interface comp_impl = { .create_surface = c_surface };
static void bind_comp(struct wl_client *c, void *d, uint32_t v, uint32_t id) { (void)d; wl_resource_set_implementation(wl_resource_create(c, &wl_compositor_interface, (int)v, id), &comp_impl, NULL, NULL); }

static struct wl_display *cd;
static struct wl_compositor *comp;
static struct lordos_layer_source_manager_v1 *mgr;
static char guard[300] = "-";
static int guards;
static void on_guard(void *d, struct lordos_layer_source_manager_v1 *m, const char *p) { (void)d; (void)m; snprintf(guard, sizeof guard, "%s", p); guards++; }
static const struct lordos_layer_source_manager_v1_listener mgr_l = { .guard = on_guard };
static void reg_add(void *d, struct wl_registry *r, uint32_t name, const char *i, uint32_t v) {
    (void)d; (void)v;
    if (!strcmp(i, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    if (!strcmp(i, lordos_layer_source_manager_v1_interface.name)) {
        mgr = wl_registry_bind(r, name, &lordos_layer_source_manager_v1_interface, 1);
        lordos_layer_source_manager_v1_add_listener(mgr, &mgr_l, NULL);
    }
}
static void reg_del(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener reg_l = { reg_add, reg_del };
static void turn(void) {
    for (int i = 0; i < 4; i++) {
        wl_display_flush(cd);
        wl_event_loop_dispatch(wl_display_get_event_loop(sd), 0);
        wl_display_flush_clients(sd);
        while (wl_display_prepare_read(cd)) wl_display_dispatch_pending(cd);
        struct timeval none = { 0, 0 };
        fd_set f; FD_ZERO(&f); FD_SET(wl_display_get_fd(cd), &f);
        if (select(wl_display_get_fd(cd) + 1, &f, NULL, NULL, &none) > 0) wl_display_read_events(cd); else wl_display_cancel_read(cd);
        wl_display_dispatch_pending(cd);
    }
}
static void join(void) {
    int s[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s)) { perror("socketpair"); return; }
    comp = NULL; mgr = NULL;
    sc = wl_client_create(sd, s[0]);
    cd = wl_display_connect_to_fd(s[1]);
    wl_registry_add_listener(wl_display_get_registry(cd), &reg_l, NULL);
    turn(); turn();
}
static int owner_is(int id, const char *pkg, uint32_t uid) {
    uint32_t u = 0; const char *p = NULL;
    return droidlayers_owner(id, &u, &p) && u == uid && !strcmp(p, pkg);
}
static int told(int id) { uint32_t u; const char *p; return droidlayers_owner(id, &u, &p); }

static void wire(void) {
    CHECK(!droidlayers_spoken() && !told(3) && !droidlayers_frame(3), "before anything: nothing is known");
    sd = wl_display_create();
    wl_global_create(sd, &wl_compositor_interface, 4, NULL, bind_comp);
    droidlayers_globals(sd, is_android);
    android = 0;
    join();
    CHECK(comp && mgr && !droidlayers_spoken(), "a client that isn't Android's socket doesn't turn it on");
    struct wl_surface *f = wl_compositor_create_surface(comp);
    int fid = (int)wl_proxy_get_id((struct wl_proxy *)f);
    struct lordos_layer_source_v1 *fs = lordos_layer_source_manager_v1_get_layer_source(mgr, f);
    lordos_layer_source_v1_set_owner(fs, 10123, WA);
    lordos_layer_source_v1_set_frame(fs, 1);
    wl_surface_commit(f);
    turn();
    CHECK(!told(fid) && !droidlayers_frame(fid) && !wl_display_get_error(cd), "and what it says is nothing");
    lordos_layer_source_manager_v1_ready(mgr);
    droidlayers_guard(sc, 1, WA);
    turn();
    CHECK(!guards && !droidlayers_ready() && !droidlayers_spoken(), "nor is it told anything, nor is its ready one");
    wl_display_disconnect(cd);
    wl_client_destroy(sc);

    android = 1;
    join();
    CHECK(mgr && !droidlayers_spoken() && !droidlayers_ready(), "Android's composer speaks it: that isn't enough");
    lordos_layer_source_manager_v1_ready(mgr);
    turn();
    CHECK(droidlayers_ready() && droidlayers_spoken(), "its dispatcher keeps an agent's input to the app it is for");
    struct wl_surface *a = wl_compositor_create_surface(comp), *b = wl_compositor_create_surface(comp);
    int ia = (int)wl_proxy_get_id((struct wl_proxy *)a), ib = (int)wl_proxy_get_id((struct wl_proxy *)b);
    struct lordos_layer_source_v1 *sa = lordos_layer_source_manager_v1_get_layer_source(mgr, a), *sb = lordos_layer_source_manager_v1_get_layer_source(mgr, b);
    lordos_layer_source_v1_set_owner(sa, 10123, WA);
    turn();
    CHECK(!told(ia), "not before the commit that shows it");
    wl_surface_commit(a);
    turn();
    CHECK(owner_is(ia, WA, 10123) && !told(ib), "from it on, for that surface alone");
    lordos_layer_source_v1_set_owner(sa, 10077, PC);
    turn();
    CHECK(owner_is(ia, WA, 10123), "the next picture's owner comes with the next picture");
    wl_surface_commit(a);
    turn();
    CHECK(owner_is(ia, PC, 10077), "then it is");
    lordos_layer_source_v1_set_frame(sb, 1);
    turn();
    CHECK(!droidlayers_frame(ib), "a frame is complete with its commit");
    wl_surface_commit(b);
    turn();
    CHECK(droidlayers_frame(ib), "complete");
    lordos_layer_source_v1_set_frame(sb, 0);
    turn();
    CHECK(!droidlayers_frame(ib), "and no longer complete at once, before any commit");
    lordos_layer_source_v1_set_frame(sb, 7);
    wl_surface_commit(b);
    turn();
    CHECK(!droidlayers_frame(ib), "a value it doesn't know isn't complete");
    char big[400]; memset(big, 'a', sizeof big - 1); big[sizeof big - 1] = 0;
    lordos_layer_source_v1_set_owner(sa, 10123, big);
    wl_surface_commit(a);
    turn();
    CHECK(!told(ia), "a name too long is no name");
    lordos_layer_source_v1_set_owner(sa, 10123, WA);
    wl_surface_commit(a);
    turn();
    CHECK(told(ia), "a good one again");
    lordos_layer_source_v1_destroy(sa);
    turn();
    CHECK(!told(ia), "its source destroyed: unknown at once");
    wl_surface_destroy(b);
    turn();
    lordos_layer_source_v1_set_frame(sb, 1);
    turn();
    CHECK(!droidlayers_frame(ib) && !wl_display_get_error(cd), "its surface gone: the object is inert");

    droidlayers_guard(sc, 0, NULL);
    turn();
    CHECK(!guards, "a person's press with no guard before it says nothing");
    droidlayers_guard(sc, 1, WA);
    droidlayers_guard(sc, 1, WA);
    droidlayers_guard(sc, 1, NULL);
    turn();
    CHECK(guards == 1 && !strcmp(guard, WA), "an agent's: the composer is told which app it is for");
    droidlayers_guard(sc, 0, NULL);
    droidlayers_guard(sc, 0, NULL);
    turn();
    CHECK(guards == 2 && !guard[0], "then a person's: taken back, once");
    droidlayers_guard(sc, 1, NULL);
    turn();
    CHECK(guards == 3 && !strcmp(guard, "-"), "an agent's that is allowed nothing is never told as a person's");
    droidlayers_guard(sc, 1, PC);
    turn();
    CHECK(guards == 4 && !strcmp(guard, PC), "then for another app");

    struct wl_surface *c = wl_compositor_create_surface(comp);
    lordos_layer_source_manager_v1_get_layer_source(mgr, c);
    lordos_layer_source_manager_v1_get_layer_source(mgr, c);
    turn();
    CHECK(wl_display_get_error(cd) != 0, "two sources for one surface: a protocol error");
    wl_display_disconnect(cd);
    wl_display_destroy_clients(sd);
    CHECK(droidlayers_spoken() && !droidlayers_ready(), "gone: this session's image did, but nobody does now");
    droidlayers_guard(sc, 1, WA);
    wl_display_destroy(sd);
}

int main(void) {
    judgement();
    wire();
    printf("droidlayers-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
