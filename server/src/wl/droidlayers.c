/* droidlayers.c — which Android app drew each layer of an Android window (droidlayers.h). */
#include "droidlayers.h"

#include <string.h>

#define FIRST_APP_UID 10000             /* below: the system's own (android.uid.system, phone, shell…): never an app the person allows */
#define USER_UIDS     100000

void droidlayers_begin(DroidLayers *j, const char *pkg, int frame) {
    memset(j, 0, sizeof *j);
    j->pkg = pkg ? pkg : "";
    j->frame = frame;
}
void droidlayers_add(DroidLayers *j, int told, uint32_t uid, const char *owner) {
    j->n++;
    if (!told || !owner || !*owner) { j->unknown = 1; return; }
    if (uid % USER_UIDS < FIRST_APP_UID || strcmp(owner, j->pkg)) { j->other = 1; return; }
    if (j->n > 1 && j->uid && j->uid != uid) j->other = 1;      /* one package has one uid */
    j->uid = uid;
}
int droidlayers_end(const DroidLayers *j) {
    if (j->other) return DROIDLAYERS_OTHER;
    return j->frame == 1 && j->n > 0 && !j->unknown && *j->pkg ? DROIDLAYERS_OWN : DROIDLAYERS_UNKNOWN;
}

#ifndef DROIDLAYERS_PURE
#include "wlshell.h"
#include "lordos-layer-source-v1-protocol.h"
#include <stdio.h>
#include <stdlib.h>
#include <wayland-server-core.h>

typedef struct { int told; uint32_t uid; char pkg[DROIDLAYERS_PKG + 1]; int frame; } Said;
typedef struct {
    int id;                             /* its surface */
    struct wl_listener surf_gone;
    struct wl_resource *res;
    Said next, now;
    int pending;
    struct wl_list link;
} Src;
typedef struct { struct wl_resource *res; int ready; char guard[DROIDLAYERS_PKG + 1]; struct wl_list link; } Mgr;

static struct wl_list srcs, mgrs;
static int ready, spoken;
static int (*is_android)(struct wl_client *);

static Src *of(int id) {
    Src *s;
    if (ready) wl_list_for_each(s, &srcs, link) if (s->id == id) return s;
    return NULL;
}
static void drop(Src *s) {
    if (s->res) wl_resource_set_user_data(s->res, NULL);
    wl_list_remove(&s->surf_gone.link);
    wl_list_remove(&s->link);
    free(s);
}
static void on_surf_gone(struct wl_listener *l, void *data) { (void)data; Src *s = wl_container_of(l, s, surf_gone); drop(s); }

static void src_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void src_owner(struct wl_client *c, struct wl_resource *r, uint32_t uid, const char *pkg) {
    (void)c;
    Src *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->next.told = strlen(pkg) <= DROIDLAYERS_PKG;
    s->next.uid = uid;
    s->next.pkg[0] = 0;
    if (s->next.told) strcpy(s->next.pkg, pkg);
    s->pending = 1;
}
static void src_frame(struct wl_client *c, struct wl_resource *r, uint32_t state) {
    (void)c;
    Src *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->next.frame = state == LORDOS_LAYER_SOURCE_V1_FRAME_COMPLETE;
    /* a window that is no longer all told is so at once; only "complete" waits for its picture */
    if (!s->next.frame) s->now.frame = 0;
    s->pending = 1;
}
static const struct lordos_layer_source_v1_interface src_impl = { .destroy = src_destroy, .set_owner = src_owner, .set_frame = src_frame };
static void src_gone(struct wl_resource *r) { Src *s = wl_resource_get_user_data(r); if (s) { s->res = NULL; drop(s); } }

static void mgr_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void mgr_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    int sid = wl_resource_get_user_data(r) ? wl__surface_id(surface) : 0;
    if (sid && of(sid)) { wl_resource_post_error(r, LORDOS_LAYER_SOURCE_MANAGER_V1_ERROR_EXISTS, "the surface already has a source"); return; }
    struct wl_resource *res = wl_resource_create(c, &lordos_layer_source_v1_interface, wl_resource_get_version(r), id);
    Src *s = res && sid ? calloc(1, sizeof *s) : NULL;
    if (!res || (sid && !s)) { if (res) wl_resource_destroy(res); wl_client_post_no_memory(c); return; }
    if (s) {
        s->id = sid;
        s->res = res;
        s->surf_gone.notify = on_surf_gone;
        wl_resource_add_destroy_listener(surface, &s->surf_gone);
        wl_list_insert(&srcs, &s->link);
    }
    wl_resource_set_implementation(res, &src_impl, s, src_gone);    /* s NULL: inert */
}
static void mgr_ready(struct wl_client *c, struct wl_resource *r) { (void)c; Mgr *m = wl_resource_get_user_data(r); if (m) m->ready = spoken = 1; }
static const struct lordos_layer_source_manager_v1_interface mgr_impl = { .destroy = mgr_destroy, .get_layer_source = mgr_get, .ready = mgr_ready };
static void mgr_gone(struct wl_resource *r) { Mgr *m = wl_resource_get_user_data(r); if (m) { wl_list_remove(&m->link); free(m); } }
static void bind_mgr(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &lordos_layer_source_manager_v1_interface, (int)ver, id);
    Mgr *m = r && is_android(c) ? calloc(1, sizeof *m) : NULL;
    if (!r || (!m && is_android(c))) { if (r) wl_resource_destroy(r); wl_client_post_no_memory(c); return; }
    if (m) { m->res = r; wl_list_insert(&mgrs, &m->link); }
    wl_resource_set_implementation(r, &mgr_impl, m, mgr_gone);      /* m NULL: not Android's socket, what it says is nothing */
}

/* only Android's connection is told that this exists (secctx.c's filter asks) */
int droidlayers_gate(struct wl_client *c, const char *iface) {
    return strcmp(iface, lordos_layer_source_manager_v1_interface.name) || (is_android && is_android(c));
}
void droidlayers_globals(struct wl_display *dpy, int (*android)(struct wl_client *)) {
    wl_list_init(&srcs);
    wl_list_init(&mgrs);
    is_android = android;
    ready = 1;
    wl_global_create(dpy, &lordos_layer_source_manager_v1_interface, 1, NULL, bind_mgr);
}
void droidlayers_commit(int id) {
    Src *s = of(id);
    if (s && s->pending) { s->now = s->next; s->pending = 0; }
}
int droidlayers_frame(int id) { Src *s = of(id); return s && s->now.frame; }
int droidlayers_owner(int id, uint32_t *uid, const char **pkg) {
    Src *s = of(id);
    if (!s || !s->now.told) return 0;
    *uid = s->now.uid;
    *pkg = s->now.pkg;
    return 1;
}
int droidlayers_spoken(void) { return spoken; }
int droidlayers_ready(void) {
    Mgr *m;
    if (ready) wl_list_for_each(m, &mgrs, link) if (m->ready) return 1;
    return 0;
}
void droidlayers_guard(struct wl_client *c, int agent, const char *pkg) {
    Mgr *m;
    if (ready) wl_list_for_each(m, &mgrs, link) {
        if (wl_resource_get_client(m->res) != c) continue;
        /* an agent's that is allowed nothing now (a release after its call): what was said of it stays, else nobody's */
        const char *say = !agent ? "" : pkg && *pkg && strlen(pkg) <= DROIDLAYERS_PKG ? pkg : m->guard[0] ? m->guard : "-";
        if (!strcmp(say, m->guard)) continue;
        if (say != m->guard) snprintf(m->guard, sizeof m->guard, "%s", say);
        lordos_layer_source_manager_v1_send_guard(m->res, m->guard);
    }
}
#endif
