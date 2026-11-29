/* handscur.c — the agent's cursor on the screen (see handscur.h) */
#include "handscur.h"
#include "hands.h"
#include "../ui/ui.h"

#include <math.h>
#include <string.h>

/* its state: hidden; active (an action now or a moment ago, opaque); idle (no action for HANDSCUR_IDLE_MS, a little
 * dimmer, static at its last spot); resting (the person's turn, dimmer still); leaving (the session ended: fading out) */
enum { ST_HIDDEN = 0, ST_ACTIVE, ST_IDLE, ST_REST, ST_LEAVING };

static struct {
    int root, ring;
    uint64_t root_serial, ring_serial;
    double x, y;                    /* the tip, logical */
    int shown;                      /* display: flex */
    int st;                         /* ST_* */
    double opacity;                 /* the root's, as last set (-1 unknown) */
    double last;                    /* its last event */
    int keep;
    /* the ring's effect: kind, start, length, sizes, opacity */
    int fx;
    double fx_t0, fx_ms, fx_s0, fx_s1, fx_o0;
    /* the root's opacity going from f_o0 to f_o1 (idle, rest, leaving) */
    int fading;
    double f_t0, f_o0, f_o1;
} C;

/* the root: a child of the desktop's root at the cursor's zIndex that takes no clicks; the ring inside it */
static Node *root_node(void) {
    Node *n = node_ref(C.root, C.root_serial);
    if (!n || !ui.root || n->parent != ui.root || fabsf(n->s.z_index - HANDSCUR_Z) > 0.01f || n->s.pointer_none != POINTER_NONE) return NULL;
    return n;
}
static Node *ring_node(Node *root) {
    Node *n = node_ref(C.ring, C.ring_serial);
    if (!n || !root) return NULL;
    for (const Node *a = n->parent; a; a = a->parent) if (a == root) return n;
    return NULL;
}

static void place(Node *r);
static void set_str(Node *n, const char *key, const char *v);
static void set_opacity(Node *r, double o);
static double st_opacity(int st);

int handscur_set(int root, int ring) {
    Node *r = root > 0 ? node_get(root) : NULL, *g = ring > 0 ? node_get(ring) : NULL;
    if (!r || !g) return -1;
    C.root = root;
    C.root_serial = r->serial;
    C.ring = ring;
    C.ring_serial = g->serial;
    if (!root_node() || !ring_node(r)) { C.root = C.ring = 0; return -1; }
    C.shown = 0;
    C.fx = 0;
    C.fading = 0;
    C.opacity = -1;
    /* a new shell (a theme switch) while the session goes on: the cursor where it was, as it was */
    if (C.st == ST_LEAVING) C.st = ST_HIDDEN;
    if (C.st != ST_HIDDEN) {
        place(r);
        set_str(r, "display", "flex");
        C.shown = 1;
        set_opacity(r, st_opacity(C.st));
    }
    return 0;
}

int handscur_root(void) { Node *n = root_node(); return n ? n->id : 0; }

/* a style of the node through the engine's own path (node_restyled: the damage is its box, before and after) */
static void set_num(Node *n, const char *key, double v) {
    Style before = n->s;
    StyleExt eb;
    if (n->s.ext) memcpy(&eb, n->s.ext, STYLE_EXT_VALUES);
    style_set_number(&n->s, key, v);
    node_restyled(n, &before, before.ext ? &eb : NULL);
}
static void set_str(Node *n, const char *key, const char *v) {
    Style before = n->s;
    StyleExt eb;
    if (n->s.ext) memcpy(&eb, n->s.ext, STYLE_EXT_VALUES);
    style_set_string(&n->s, key, v);
    node_restyled(n, &before, before.ext ? &eb : NULL);
}

static void place(Node *r) {
    set_num(r, "left", round(C.x) - HANDSCUR_TIP);
    set_num(r, "top", round(C.y) - HANDSCUR_TIP);
}

static double st_opacity(int st) {
    return st == ST_IDLE ? HANDSCUR_IDLE_OPACITY : st == ST_REST ? HANDSCUR_REST_OPACITY : st == ST_LEAVING ? 0 : 1;
}

/* in a few steps: no repaint for every millisecond, and none when it doesn't change */
static void set_opacity(Node *r, double o) {
    o = round(o * 20) / 20;
    if (o != C.opacity) { C.opacity = o; set_num(r, "opacity", o); }
}

static void fade_to(double o1, double now) {
    C.fading = 1;
    C.f_t0 = now;
    C.f_o0 = C.opacity < 0 ? 1 : C.opacity;
    C.f_o1 = o1;
}

static void show(Node *r, double now) {
    if (!C.shown) { set_str(r, "display", "flex"); C.shown = 1; }
    C.st = ST_ACTIVE;
    C.fading = 0;
    set_opacity(r, 1);
    C.last = now;
}

static void ring_at(Node *g, double size, double op) {
    if (size < 1) size = 1;
    set_num(g, "width", size);
    set_num(g, "height", size);
    set_num(g, "left", HANDSCUR_TIP - size / 2);
    set_num(g, "top", HANDSCUR_TIP - size / 2);
    set_num(g, "borderRadius", size / 2);
    set_num(g, "opacity", op);
}

static void hide(Node *r) {
    if (r && C.shown) set_str(r, "display", "none");
    C.shown = 0;
    C.st = ST_HIDDEN;
    C.fx = 0;
    C.fading = 0;
}

void handscur_event(int what, double x, double y, double w, double h, double now) {
    (void)w; (void)h;
    Node *r = root_node();
    if (!r) {
        /* no layer now (a new shell not up yet): only the state, which the next handscur_set shows */
        if (what == HANDS_CUR_HIDE) C.st = ST_HIDDEN;
        else if (what == HANDS_CUR_REST) { if (C.st == ST_ACTIVE || C.st == ST_IDLE) C.st = ST_REST; }
        else {
            if (what != HANDS_CUR_PULSE && isfinite(x) && isfinite(y) && x > -1e5 && x < 1e5 && y > -1e5 && y < 1e5) { C.x = x; C.y = y; }
            C.st = ST_ACTIVE;
            C.last = now;
        }
        C.shown = 0;
        C.fx = C.fading = 0;
        return;
    }
    /* the session ended: it fades out where it is (at once if it wasn't on the screen) */
    if (what == HANDS_CUR_HIDE) {
        if (!C.shown || C.st == ST_HIDDEN) hide(r);
        else if (C.st != ST_LEAVING) { C.st = ST_LEAVING; fade_to(0, now); }
        return;
    }
    /* the person's turn: it stays at its spot, dimmed, until the agent acts again or the session ends */
    if (what == HANDS_CUR_REST) {
        if (C.shown && (C.st == ST_ACTIVE || C.st == ST_IDLE)) { C.st = ST_REST; fade_to(HANDSCUR_REST_OPACITY, now); }
        return;
    }
    if (what != HANDS_CUR_PULSE && isfinite(x) && isfinite(y) && x > -1e5 && x < 1e5 && y > -1e5 && y < 1e5) {
        C.x = x;
        C.y = y;
        place(r);
    }
    show(r, now);
    if (what == HANDS_CUR_MOVE) return;
    /* the ring: a ripple (click), a quick ring (a machine-mode landing), a small pulse (keys) */
    C.fx = what;
    C.fx_t0 = now;
    if (what == HANDS_CUR_CLICK) { C.fx_ms = 420; C.fx_s0 = 8; C.fx_s1 = 44; C.fx_o0 = 0.9; }
    else if (what == HANDS_CUR_FLASH) { C.fx_ms = 340; C.fx_s0 = 6; C.fx_s1 = 36; C.fx_o0 = 1; }
    else { C.fx_ms = 260; C.fx_s0 = 14; C.fx_s1 = 30; C.fx_o0 = 0.6; }
    Node *g = ring_node(r);
    if (g) ring_at(g, C.fx_s0, C.fx_o0);
}

void handscur_keep(int on) { C.keep = !!on; }

void handscur_tick(double now) {
    if (!C.shown) return;
    Node *r = root_node();
    if (!r) { C.shown = 0; C.fx = C.fading = 0; return; }
    /* while an action goes on it stays opaque */
    if (C.keep && (C.st == ST_ACTIVE || C.st == ST_IDLE)) { if (C.st == ST_IDLE) show(r, now); C.last = now; }
    if (C.fx) {
        Node *g = ring_node(r);
        double t = (now - C.fx_t0) / C.fx_ms;
        if (t >= 1 || !g) { if (g) ring_at(g, C.fx_s0, 0); C.fx = 0; }
        else {
            double e = 1 - (1 - t) * (1 - t);           /* ease out */
            ring_at(g, C.fx_s0 + (C.fx_s1 - C.fx_s0) * e, C.fx_o0 * (1 - t));
        }
    }
    /* no action for a while: a little dimmer, then static where it last acted until the next event (no frame while idle) */
    if (C.st == ST_ACTIVE && now - C.last >= HANDSCUR_IDLE_MS) { C.st = ST_IDLE; fade_to(HANDSCUR_IDLE_OPACITY, now); }
    if (C.fading) {
        double t = (now - C.f_t0) / HANDSCUR_FADE_MS;
        if (t >= 1) {
            C.fading = 0;
            if (C.st == ST_LEAVING) { hide(r); return; }
            set_opacity(r, C.f_o1);
        } else set_opacity(r, C.f_o0 + (C.f_o1 - C.f_o0) * t);
    }
}

double handscur_timeout(double now) {
    if (!C.shown) return -1;
    if (C.fx || C.fading) return 16;
    if (C.st == ST_ACTIVE) { double d = HANDSCUR_IDLE_MS - (now - C.last); return d > 0 ? d : 0; }
    return -1;                                          /* idle or resting: static, nothing to wake for */
}

int handscur_state(void) {
    if (!C.shown) return HANDSCUR_HIDDEN;
    return C.st == ST_IDLE ? HANDSCUR_IDLE : C.st == ST_REST ? HANDSCUR_REST : C.st == ST_LEAVING ? HANDSCUR_LEAVING : HANDSCUR_ACTIVE;
}
