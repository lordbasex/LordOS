/* snap.c — the cube's pictures of desktops: budget and LRU, what is filled, taking them (snap.h). The budget's rules
 * and API are agent E's (gpu/cubesnap.c), moved here unchanged. */
#include "snap.h"
#include "guard.h"

#include <math.h>
#include <string.h>

static CubeSnap snaps[CUBE_SNAP_MAX];
static long budget = CUBE_BUDGET_PC, total;
static int max_w = CUBE_SNAP_W_PC;
static unsigned long ticks;

void cube_snap_config(long b, int mw) {
    budget = b > 0 ? b : CUBE_BUDGET_PC;
    max_w = mw >= 64 ? mw : CUBE_SNAP_W_PC;
}
void cube_snap_config_for(int pi) { cube_snap_config(pi ? CUBE_BUDGET_PI : CUBE_BUDGET_PC, pi ? CUBE_SNAP_W_PI : CUBE_SNAP_W_PC); }
long cube_snap_budget(void) { return budget; }
long cube_snap_total(void) { return total; }

int cube_snap_count(void) {
    int n = 0;
    for (int i = 0; i < CUBE_SNAP_MAX; i++) n += snaps[i].used;
    return n;
}

int cube_snap_id_ok(const char *id) {
    if (!id) return 0;
    size_t n = strlen(id);
    if (n < 1 || n > CUBE_ID_MAX) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == ':' || c == '-'))
            return 0;
    }
    return 1;
}

void cube_snap_size(int W, int H, int *w, int *h) {
    if (W <= 0 || H <= 0) { *w = *h = 0; return; }
    if (W > 16384) W = 16384;
    if (H > 16384) H = 16384;
    if (W <= max_w) { *w = W; *h = H; return; }
    *w = max_w;
    *h = (int)((long)H * max_w / W);
    if (*h < 1) *h = 1;
}

static void drop(CubeSnap *s, CubeSnapFree fr) {
    if (!s || !s->used) return;
    if (s->tex && fr) fr(s->tex);
    total -= s->bytes;
    memset(s, 0, sizeof *s);
}
void cube_snap_drop(CubeSnap *s, CubeSnapFree fr) { drop(s, fr); }

CubeSnap *cube_snap_find(int out, const char *id) {
    if (!cube_snap_id_ok(id)) return NULL;
    for (int i = 0; i < CUBE_SNAP_MAX; i++)
        if (snaps[i].used && snaps[i].out == out && !strcmp(snaps[i].id, id)) {
            snaps[i].tick = ++ticks;
            return &snaps[i];
        }
    return NULL;
}

CubeSnap *cube_snap_reserve(int out, const char *id, int *w, int *h, CubeSnapFree fr) {
    if (!cube_snap_id_ok(id) || *w <= 0 || *h <= 0) return NULL;
    int W = *w, H = *h;
    /* too big for the whole budget alone: smaller, down to 64 px */
    while ((long)W * H * 4 > budget) {
        W /= 2;
        H /= 2;
        if (W < 64 || H < 64) return NULL;
    }
    long bytes = (long)W * H * 4;
    CubeSnap *same = NULL;
    for (int i = 0; i < CUBE_SNAP_MAX; i++)
        if (snaps[i].used && snaps[i].out == out && !strcmp(snaps[i].id, id)) same = &snaps[i];
    if (same && (same->w != W || same->h != H)) { drop(same, fr); same = NULL; }
    if (same) {
        same->tick = ++ticks;
        *w = W;
        *h = H;
        return same;
    }
    /* the least recently used others go until it fits and a slot is free */
    for (;;) {
        int freeslot = 0;
        for (int i = 0; i < CUBE_SNAP_MAX; i++) freeslot |= !snaps[i].used;
        if (total + bytes <= budget && freeslot) break;
        CubeSnap *old = NULL;
        for (int i = 0; i < CUBE_SNAP_MAX; i++)
            if (snaps[i].used && (!old || snaps[i].tick < old->tick)) old = &snaps[i];
        if (!old) return NULL;
        drop(old, fr);
    }
    for (int i = 0; i < CUBE_SNAP_MAX; i++)
        if (!snaps[i].used) {
            CubeSnap *s = &snaps[i];
            s->used = 1;
            s->out = out;
            memcpy(s->id, id, strlen(id) + 1);
            s->w = W;
            s->h = H;
            s->bytes = bytes;
            s->tick = ++ticks;
            s->tex = NULL;
            total += bytes;
            *w = W;
            *h = H;
            return s;
        }
    return NULL;
}

void cube_snap_forget(const char *id, CubeSnapFree fr) {
    int all = id && !strcmp(id, "*");
    for (int i = 0; i < CUBE_SNAP_MAX; i++)
        if (snaps[i].used && (all || (id && !strcmp(snaps[i].id, id)))) drop(&snaps[i], fr);
}

void cube_snap_forget_out(int out, CubeSnapFree fr) {
    for (int i = 0; i < CUBE_SNAP_MAX; i++)
        if (snaps[i].used && snaps[i].out == out) drop(&snaps[i], fr);
}

/* ---- what is filled ---- */

int cube_node_guarded(const Node *n, int (*media_protected)(int id)) {
    if (!n) return 0;
    if (n->protect || n->hands_deny) return 1;
    if (n->type == NODE_MEDIA && (!media_protected || media_protected(n->term))) return 1;   /* unknown: guarded */
    return 0;
}

static int box_has(Box b) { return b.x1 > b.x0 && b.y1 > b.y0; }
static Box box_union(Box a, Box b) {
    if (!box_has(a)) return b;
    if (!box_has(b)) return a;
    return (Box){ fminf(a.x0, b.x0), fminf(a.y0, b.y0), fmaxf(a.x1, b.x1), fmaxf(a.y1, b.y1) };
}

#define WALK_DEPTH 1024

/* the union of n's subtree's boxes on screen in the last frame; -1 too deep (fail closed) */
static int subtree_box(const Node *n, Box *acc, int depth) {
    if (depth > WALK_DEPTH) return -1;
    if (n->type == NODE_RAW) return 0;
    *acc = box_union(*acc, n->prev_box);
    for (const Node *k = n->first; k; k = k->next)
        if (subtree_box(k, acc, depth + 1)) return -1;
    return 0;
}

static int collect(const Node *n, int (*mp)(int), Box *out, int max, int *cnt, int depth) {
    if (depth > WALK_DEPTH) return -1;
    if (n->type == NODE_RAW) return 0;
    if (cube_node_guarded(n, mp)) {
        Box b = { 0, 0, 0, 0 };
        if (subtree_box(n, &b, depth)) return -1;
        if (!box_has(b)) return 0;                          /* not on screen in the last frame */
        if (*cnt >= max) return -1;
        out[(*cnt)++] = b;
        return 0;                                           /* its subtree is inside b */
    }
    for (const Node *k = n->first; k; k = k->next)
        if (collect(k, mp, out, max, cnt, depth + 1)) return -1;
    return 0;
}

int cube_protect_boxes(const Node *root, int (*media_protected)(int id), Box *out, int max) {
    if (!root || !out || max < 0) return -1;
    int n = 0;
    return collect(root, media_protected, out, max, &n, 0) ? -1 : n;
}

int cube_snap_map(const Box *in, int n, const CubeSnapView *v, int w, int h, Rect *out) {
    if (!in || !v || !out || n <= 0 || w <= 0 || h <= 0 || v->W <= 0 || v->H <= 0 || !(v->k > 0)) return 0;
    const double sx = (double)w / v->W, sy = (double)h / v->H;
    int m = 0;
    for (int i = 0; i < n; i++) {
        const Box b = in[i];
        if (!box_has(b)) continue;
        /* logical → the display's physical pixels, one pixel wider (antialiased edges, a shadow's start) */
        double px0 = ((double)b.x0 - v->x) * v->k + v->dx - 1, px1 = ((double)b.x1 - v->x) * v->k + v->dx + 1;
        double py0 = ((double)b.y0 - v->y) * v->k + v->dy - 1, py1 = ((double)b.y1 - v->y) * v->k + v->dy + 1;
        /* → the snapshot's pixels, rounded outward: a pixel touched at all is filled */
        double x0 = floor(px0 * sx), x1 = ceil(px1 * sx), y0 = floor(py0 * sy), y1 = ceil(py1 * sy);
        if (!(x0 < w) || !(y0 < h) || !(x1 > 0) || !(y1 > 0)) continue;   /* NaN goes here too */
        Rect r = { x0 < 0 ? 0 : (int)x0, y0 < 0 ? 0 : (int)y0, x1 > w ? w : (int)x1, y1 > h ? h : (int)y1 };
        if (r.x1 > r.x0 && r.y1 > r.y0) out[m++] = r;
    }
    return m;
}

/* ---- taking them ---- */

static CubeSnapHost H;
static int host_set;
static unsigned snap_gen;               /* the GPU context the kept snapshots belong to */

void cube_snap_host(const CubeSnapHost *h) {
    if (h) { H = *h; host_set = 1; cube_snap_config_for(h->pi); }
    else { memset(&H, 0, sizeof H); host_set = 0; }
}

static void free_tex(void *t) { if (t && H.free_tex) H.free_tex(t); }

static unsigned gen_now(void) { return host_set && H.generation ? H.generation() : 0; }

void cube_snap_poll(void) {
    if (cube_snap_count() && snap_gen != gen_now()) cube_snap_free_all();
}

int cube_snap_take(const char *id) {
    if (!host_set || !H.root || !H.display || !H.compose || !H.free_tex || !H.generation || !H.now || !cube_snap_id_ok(id)) return 0;
    cube_snap_poll();
    if (!H.now || !cube_guard_snap_ok()) return 0;
    if (!gen_now()) return 0;
    if (!cube_guard_take_allowed(H.now())) return 0;      /* the person's press, a few takes per press */
    /* a Linux menu, popup, drag icon or fullscreen surface: pixels outside any node's box (fail closed) */
    if (!H.layer1_busy || H.layer1_busy()) return 0;
    const Node *root = H.root();
    static Box boxes[CUBE_PROTECT_MAX];
    static Rect rects[CUBE_PROTECT_MAX];
    int nb = cube_protect_boxes(root, H.media_protected, boxes, CUBE_PROTECT_MAX);
    if (nb < 0) return 0;
    int kept = 0;
    for (int i = 0; i < CUBE_SNAP_DISPLAYS; i++) {
        CubeSnapDisplay d;
        memset(&d, 0, sizeof d);
        if (!H.display(i, &d) || d.gpu_out < 0) continue;
        /* the boxes would not be this frame's, or the frame is not a plain picture: nothing new kept for it */
        if (!d.settled || !d.upright || d.cube_frame) continue;
        int w, h;
        cube_snap_size(d.v.W, d.v.H, &w, &h);
        CubeSnap *s = cube_snap_reserve(d.gpu_out, id, &w, &h, free_tex);
        if (!s) continue;
        int nr = cube_snap_map(boxes, nb, &d.v, w, h, rects);
        void *tex = s->tex;
        s->tex = NULL;                      /* not this desktop's face until it is drawn and filled */
        if (H.compose(d.gpu_out, &tex, w, h, rects, nr, PAINT_PROTECT_FILL) || !tex) {
            free_tex(tex);                  /* what failed half way may hold unfilled pixels */
            cube_snap_drop(s, free_tex);
            continue;
        }
        s->tex = tex;
        snap_gen = gen_now();
        kept++;
    }
    return kept > 0;
}

void *cube_snap_tex(int out, const char *id) {
    cube_snap_poll();
    CubeSnap *s = cube_snap_find(out, id);
    return s ? s->tex : NULL;
}

void cube_snap_free_all(void) { cube_snap_forget("*", free_tex); }
