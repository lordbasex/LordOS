/* paint.c — pinta el árbol de nodos en el canvas y resuelve qué nodo está bajo el cursor. */
#include "ui.h"
#include "../term/term.h"
#include "../wl/wl.h"
#include "../media/media.h"
#include "wave.h"
#include "rectsub.h"
#include "grab.h"
#include "../gpu/gpu.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <time.h>

/* Perfil por primitiva (solo con --debug). */
int paint_profile;
static double prof[6];
static const char *const prof_name[6] = {"sombra", "blur", "fondo", "imagen", "texto", "borde"};
static double clk(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define PROF(i, call) do { double _t = paint_profile ? clk() : 0; call; if (paint_profile) prof[i] += clk() - _t; } while (0)

#define MAX_KIDS 1024

static char text_buf[8192];

/* The display being painted (docs/DISPLAYS.md): layout is in logical px, the canvas is that display's
 * physical frame. Every coordinate, radius, border, shadow, blur and font size goes through it, so
 * text and vectors are rasterized at the display's resolution (150 % is sharp, not upscaled). */
PaintView paint_view = { 0, 0, 1, 0, 0, 0 };
static inline float VX(float x) { return (x - paint_view.x) * paint_view.k + paint_view.dx; }
static inline float VY(float y) { return (y - paint_view.y) * paint_view.k + paint_view.dy; }

static float reach_dev(int r) { return (float)canvas_blur_reach(r); }
/* How far around its box a backdrop blur reads (canvas_blur_reach), in logical pixels: the widest of the scales it is
 * painted at (the displays, the one being painted). Until 0.8.8.10 the margin was 2·blur + 1 everywhere: 61 px for the
 * widgets' 30 instead of 45, so a change further from a frosted node than it can see still re-blurred it. */
static float blur_reach(float blur) {
    if (blur < 1) return 0;
    /* the old, wider margin with the displays' scales unknown, and in the one-box mode (LORD_DAMAGE=one), whose
     * growth passes were tuned to it (engine-test fuzz seed 259 there) */
    if (paint_nviews <= 0 || !paint_multi_damage) return ceilf(blur * 2) + 1;
    float best = reach_dev((int)(blur + 0.5f));
    float ks[PAINT_VIEWS_MAX + 1];
    int nk = 0;
    for (int v = 0; v < paint_nviews && v < PAINT_VIEWS_MAX; v++) ks[nk++] = paint_views[v].k;
    ks[nk++] = paint_view.k;
    for (int i = 0; i < nk; i++) if (ks[i] > 0) { float m = reach_dev((int)(blur * ks[i] + 0.5f)) / ks[i]; if (m > best) best = m; }
    return ceilf(best);
}

static uint32_t with_opacity(uint32_t argb, float op) {
    uint32_t a = (uint32_t)((argb >> 24) * op + 0.5f);
    return a << 24 | (argb & 0xffffff);
}

/* Cuadro de video que tapa todo lo que cambió (media_cover_node): lo anterior a ese nodo en el
 * orden de pintado no se ve, así que no se pinta (solo se recorre, por los recortes). */
static int skip_until, skip_reached;
/* skip_until's ancestors (paint_root stamps them): the only nodes before it that are still walked */
enum { SKIP_PATH_MAX = 64 };
static const Node *skip_path[SKIP_PATH_MAX];
static int skip_depth, skip_path_ok;
static int paint_cull;                  /* paint_node may skip clipped subtrees outside the clip (CPU path) */
/* GPU path, the opaque cover (paint_root_body): the subtrees skip_until leaves out are not painted, but their app
 * windows and GPU pictures are noted in the frame's list, in paint order, as painting them would (skip_note_walk) */
static int skip_note;

static int layer_paint(Canvas *c, Node *n, float opacity);
static int tf_paint(Canvas *c, Node *n, float opacity);
static int tf_self, tf_unit;    /* the transformed node being rasterized; the one painted at opacity 1 */
int paint_tf_nocache;           /* tests: transformed subtrees rasterized again, the cache untouched */
static int tf_nest;             /* > 0: painting into a transformed node's raster, not the canvas */
static int blur_from_cache(Canvas *c, const Node *n);
static int frost_source(const Node *n);
static void blur_to_cache(Canvas *c, const Node *n, float x, float y, float w, float h, int radius);
static void below_note_blur(float x, float y, float w, float h, int radius);
static void below_note_affine(const float fwd[6], int sw, int sh);
static int below_collect;       /* building the copy of what is below the dragged window (below_build) */

static float max4(const float r[4]) { return fmaxf(fmaxf(r[0], r[1]), fmaxf(r[2], r[3])); }

/* Lines that fit in the box (textOverflow: 'ellipsis' on wrapped text without numberOfLines). */
static int text_max_lines(const Node *n, float box_h) {
    const Style *s = &n->s;
    if (s->line_clamp) return s->line_clamp;
    if (!s->text_overflow || s->nowrap) return 0;
    float lh = text_line_height(s->font_size, s->line_height);
    int fit = lh > 0 ? (int)floorf((box_h + 0.5f) / lh) : 0;
    return fit < 1 ? 1 : fit;
}

/* Stamps skip_until's ancestors. A chain deeper than skip_path keeps every node walked, as before. */
static void skip_stamp(void) {
    skip_depth = 0;
    skip_path_ok = 0;
    const Node *n = skip_until ? node_get(skip_until) : NULL;
    if (!n) return;
    for (n = n->parent; n; n = n->parent) {
        if (skip_depth == SKIP_PATH_MAX) return;
        skip_path[skip_depth++] = n;
    }
    skip_path_ok = 1;
}

static int skip_ancestor(const Node *n) {
    if (!skip_path_ok) return 1;
    for (int i = 0; i < skip_depth; i++) if (skip_path[i] == n) return 1;
    return 0;
}

/* paint_capture_until: the last node painted (a window, Screenshots' window capture); once it is done, nothing
 * after it in painting order (the windows, menus and panels above it) is painted. */
static int cap_last, cap_done;

static void paint_node_body(Canvas *c, Node *n, float opacity);
static void skip_note_walk(Canvas *c, Node *n, float opacity);
static void paint_node(Canvas *c, Node *n, float opacity) {
    if (cap_done) return;
    paint_node_body(c, n, opacity);
    if (cap_last && n->id == cap_last) cap_done = 1;
}

/* A wavy line across (x, y, w, h), device pixels: a sine of period 4 logical px whose peaks touch the box's top and
 * bottom, 1 logical px thick, antialiased by its distance to each pixel's centre; drawn as one alpha mask, so the box
 * is all it touches (a misspelled word's underline, docs/SPELLING.md). */
static void paint_wavy(Canvas *c, float x, float y, float w, float h, float k, uint32_t argb) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), pw = (int)ceilf(x + w) - x0, ph = (int)ceilf(y + h) - y0;
    if (pw <= 0 || ph <= 0 || pw > 8192 || ph > 64) return;
    uint8_t stack[4096], *a = (size_t)pw * (size_t)ph <= sizeof stack ? stack : malloc((size_t)pw * (size_t)ph);
    if (!a) return;
    float th = k * 1.0f, amp = (h - th) / 2, mid = y + h / 2, per = 4 * k;
    if (amp < 0) amp = 0;
    for (int j = 0; j < ph; j++) {
        float py = y0 + j + 0.5f;
        for (int i = 0; i < pw; i++) {
            float px = x0 + i + 0.5f;
            if (px < x || px > x + w) { a[j * pw + i] = 0; continue; }
            float cy = mid - amp * sinf((px - x) * 6.2831853f / per);
            float d = fabsf(py - cy) - th / 2;
            float v = d <= 0 ? 1 : d >= 1 ? 0 : 1 - d;
            a[j * pw + i] = (uint8_t)(v * 255 + 0.5f);
        }
    }
    canvas_alpha_mask(c, x0, y0, a, pw, ph, pw, argb);
    if (a != stack) free(a);
}

static void paint_node_body(Canvas *c, Node *n, float opacity) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    if (paint_hands_capture && paint_capture_mode && n->id == paint_hands_cursor) return;    /* the agent's own cursor */
    if (layer_paint(c, n, opacity)) return;
    if (n->own_tf && n->id != tf_self && tf_paint(c, n, opacity)) return;
    const Style *s = &n->s;
    float op = n->id == tf_unit ? 1 : opacity * s->opacity;
    if (op < 0.004f) return;
    const float k = paint_view.k;
    float x = VX(n->ax), y = VY(n->ay), w = n->w * k, h = n->h * k, rad = s->radius * k;
    /* A box that clips its children and lies outside the region being painted: nothing of it or of
     * its subtree can land there (0.8.2; each of several damaged rectangles is a walk of the tree,
     * and this keeps that walk to the branches that reach it). Not through transforms, not on the
     * GPU path (its list of app windows is built while painting) and not before the node a
     * partial repaint starts from (its ancestors are inside the region by construction). */
    if (paint_cull && s->overflow_hidden && !n->has_tf) {
        float e = (s->shadow_color >> 24) ? (s->shadow_blur + fmaxf(fabsf(s->shadow_x), fabsf(s->shadow_y))) * k + 1 : 1;
        if (x - e >= c->clip.x1 || y - e >= c->clip.y1 || x + w + e <= c->clip.x0 || y + h + e <= c->clip.y0) return;
    }
    /* per-corner radii and per-side borders (not plain): the *4 canvas functions */
    int plain = node_edges_plain(n);
    const StyleExt *ex = s->ext;
    float r4[4] = { rad, rad, rad, rad };
    if (!plain) for (int i = 0; i < 4; i++) r4[i] = ex->r.rad[i] * k;
    if (!plain) rad = max4(r4);
    int corners_differ = !plain && (r4[1] != r4[0] || r4[2] != r4[0] || r4[3] != r4[0]);
    /* a protected window, or a picture of a protected source (a protected machine's, lord.vm.protect) wherever it is shown:
     * the neutral fill and the lock in every capture */
    /* an AI agent's screenshot: what it must not see is solid black, its whole box (no rounded corners that would make a
     * blacked-out switch look like a dark one) */
    if (paint_capture_mode && n->hands_black) {
        canvas_rrect(c, floorf(x), floorf(y), ceilf(x + w) - floorf(x), ceilf(y + h) - floorf(y), 0, 0xff000000u);
        return;
    }
    if (paint_capture_mode && (n->protect || (n->type == NODE_MEDIA && media_id_protected(n->term)))) {
        float rr[4] = { rad, rad, rad, rad };
        paint_protected_fill(c, x, y, w, h, corners_differ ? r4 : rr);
        return;
    }
    if (skip_until && n->id == skip_until) skip_reached = 1;
    int own = !skip_until || skip_reached;     /* ¿se pinta este nodo (o solo sus hijos)? */
    /* A node before skip_until that isn't one of its ancestors: nothing of it or of its subtree is
     * painted, and its corners aren't saved and restored either. That restore blended each saved
     * pixel over the same pixel (the copy of what is below already has it), one level darker than a
     * full repaint at the corners of rounded windows below the dragged one (step 9, approved
     * 2026-10-28: the only pixel change of the drag-frame work, towards what a full repaint gives). */
    if (!own && !skip_ancestor(n)) {
        if (skip_note) skip_note_walk(c, n, opacity);
        return;
    }

    if (own && (s->shadow_color >> 24) && (s->shadow_blur > 0 || s->shadow_x || s->shadow_y))
        PROF(0, canvas_shadow(c, x, y, w, h, rad, s->shadow_x * k, s->shadow_y * k, s->shadow_blur * k,
                              with_opacity(s->shadow_color, op)));

    Corners corners = {0};
    int round_clip = s->overflow_hidden && rad > 0;
    if (round_clip) {
        if (corners_differ) canvas_corners_save4(c, &corners, x, y, w, h, r4);
        else canvas_corners_save(c, &corners, x, y, w, h, rad);
    }

    if (own && s->backdrop_blur >= 1) {
        if (below_collect && !tf_nest) below_note_blur(x, y, w, h, (int)(s->backdrop_blur * k + 0.5f));
        /* only a moving wallpaper drawn by the GPU below it: the GPU blurs it there with each frame (wl_paint_frost), the
         * canvas keeps the transparent hole the picture left, and the node's own paint goes over it */
        int src = corners_differ ? 0 : frost_source(n);
        if (src && wl_paint_frost(src, n->id, n->ax, n->ay, n->w, n->h, s->radius, s->backdrop_blur)) paint_frost_gpu++;
        /* what is below unchanged since it was blurred: the blurred pixels kept ("Blurred backdrop cache") */
        else if (!blur_from_cache(c, n)) {
            PROF(1, canvas_backdrop_blur(c, x, y, w, h, rad, (int)(s->backdrop_blur * k + 0.5f)));
            blur_to_cache(c, n, x, y, w, h, (int)(s->backdrop_blur * k + 0.5f));
        }
    }
    if (own && s->bg >> 24) {
        if (corners_differ) PROF(2, canvas_rrect4(c, x, y, w, h, r4, with_opacity(s->bg, op)));
        else PROF(2, canvas_rrect(c, x, y, w, h, rad, with_opacity(s->bg, op)));
    }
    if (own && s->ext && (s->ext->wavy >> 24)) PROF(2, paint_wavy(c, x, y, w, h, k, with_opacity(s->ext->wavy, op)));
    if (own && s->has_gradient) {
        if (corners_differ) PROF(2, canvas_rrect4_gradient(c, x, y, w, h, r4, s->grad_from, s->grad_to, s->grad_angle, op));
        else PROF(2, canvas_rrect_gradient(c, x, y, w, h, rad, s->grad_from, s->grad_to, s->grad_angle, op));
    }

    float bw = node_border(n, EDGE_L);
    /* content box: logical (Wayland surfaces take logical coordinates and scale themselves) and physical */
    const float *pd = node_padding(n);
    float bl = bw, bt = node_border(n, EDGE_T), br = node_border(n, EDGE_R), bb = node_border(n, EDGE_B);
    float lix = n->ax + pd[EDGE_L] + bl, liy = n->ay + pd[EDGE_T] + bt;
    float liw = n->w - pd[EDGE_L] - pd[EDGE_R] - bl - br;
    float lih = n->h - pd[EDGE_T] - pd[EDGE_B] - bt - bb;
    float ix = VX(lix), iy = VY(liy), iw = liw * k, ih = lih * k;

    if (!own) goto children;
    if (n->type == NODE_IMAGE && n->img) {
        if (corners_differ) {               /* the image clipped by the per-corner shape */
            Corners ic = {0};
            canvas_corners_save4(c, &ic, x, y, w, h, r4);
            PROF(3, image_draw(c, n->img, ix, iy, iw, ih, 0, s->object_fit, op));
            canvas_corners_restore4(c, &ic, x, y, w, h, r4);
        } else PROF(3, image_draw(c, n->img, ix, iy, iw, ih, (s->radius - bw) * k, s->object_fit, op));
    }
    if (n->type == NODE_TERM) term_paint(c, n->term, ix, iy, iw, ih, op);
    if (n->type == NODE_SURFACE) wl_paint(c, n->term, n->id, lix, liy, liw, lih, op);
    if (n->type == NODE_MEDIA) media_paint(c, n->term, n->id, ix, iy, iw, ih, (s->radius - bw) * k, op);
    if (n->type == NODE_WAVE) wave_paint(c, n, ix, iy, iw, ih, k, op);
    /* text is clipped to its box: a label outside the clip (a list row scrolled away) isn't laid out */
    if (n->type == NODE_TEXT && (s->color >> 24) && x < c->clip.x1 && x + w > c->clip.x0 && y < c->clip.y1 && y + h > c->clip.y0) {
        node_gather_text(n, text_buf, sizeof text_buf);
        Rect old = canvas_push_clip(c, x, y, w, h);
        int al = s->text_align;
        if (al == TEXT_START) al = n->rtl ? TEXT_RIGHT : TEXT_LEFT;
        else if (al == TEXT_END) al = n->rtl ? TEXT_LEFT : TEXT_RIGHT;
        /* line breaks come from the logical metrics (the ones layout measured), glyphs at the display's size */
        text_paint_scale = k;
        int max_lines = text_max_lines(n, lih);
        int ellipsis = s->text_overflow || s->line_clamp;
        PROF(4, text_draw_ex(c, text_buf, TEXT_WEIGHT(s), s->font_size * k, s->line_height > 4 ? s->line_height * k : s->line_height,
                             ix, iy, iw, al, s->nowrap, max_lines, ellipsis, with_opacity(s->color, op)));
        text_paint_scale = 1;
        canvas_set_clip(c, old);
    }

children:;
    Rect old_clip = c->clip;
    if (s->overflow_hidden) canvas_push_clip(c, x, y, w, h);
    if (n->type != NODE_TEXT) {
        Node *kids[MAX_KIDS];
        int k = node_children_ordered(n, kids, MAX_KIDS);
        for (int i = 0; i < k; i++) paint_node(c, kids[i], op);
    }
    canvas_set_clip(c, old_clip);
    /* The border goes over the children. A partial repaint that starts from a node inside this
     * subtree (the opaque cover, a video) reached it among the children: the border is above it,
     * so it is painted (before 0.8.6 it was skipped, and a child that overflows its parent lost
     * the parent's border line where a small damaged rectangle fell; engine-test
     * test_damage_fuzz). */
    if (!own && skip_until && skip_reached) own = 1;

    if (own && plain && bw > 0 && (s->border_color >> 24))
        PROF(5, canvas_rrect_stroke(c, x, y, w, h, rad, bw * k, with_opacity(s->border_color, op)));
    if (own && !plain) {
        float b4[4];
        uint32_t c4[4];
        int any = 0;
        for (int i = 0; i < 4; i++) {
            b4[i] = ex->r.bw[i] * k;
            c4[i] = with_opacity(ex->r.bc[i], op);
            any |= b4[i] > 0 && (c4[i] >> 24);
        }
        if (any) PROF(5, canvas_border4(c, x, y, w, h, r4, b4, c4));
    }
    if (round_clip) {
        if (corners_differ) canvas_corners_restore4(c, &corners, x, y, w, h, r4);
        else canvas_corners_restore(c, &corners, x, y, w, h, rad);
    }
}

/* Área que ocupa un nodo en pantalla, incluida su sombra. */
static Box visual_box(const Node *n) {
    float e = 1;
    const Style *s = &n->s;
    if ((s->shadow_color >> 24) && (s->shadow_blur > 0 || s->shadow_x || s->shadow_y))
        e += s->shadow_blur + fmaxf(fabsf(s->shadow_x), fabsf(s->shadow_y));
    return (Box){ floorf(n->ax - e), floorf(n->ay - e), ceilf(n->ax + n->w + e), ceilf(n->ay + n->h + e) };
}

/* The same on screen: through the transforms of the node and its ancestors (bounding box). */
static inline Box screen_box(const Node *n) {
    Box b = visual_box(n);
    if (!n->has_tf) return b;
    Box t = affine_box(n->tf->world, b);
    return (Box){ floorf(t.x0) - 1, floorf(t.y0) - 1, ceilf(t.x1) + 1, ceilf(t.y1) + 1 };
}

static int box_eq(Box a, Box b) {
    return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

/* ---- transformed subtrees (transform: scale/rotate; docs/DESIGN.md "Engine notes") ----
 * A node with its own scale or rotation is painted, with its subtree, once into an offscreen raster
 * in its untransformed layout space, and that raster is composited with the transform (bilinear).
 * The raster scale is the display's (paint_view.k) times the transform scale rounded up to a step
 * (1/8 … 4), so it stays sharp at 150 % or when scaled up, and an animation of the scale (the Dock's
 * minimize, a button's press) only re-rasterizes when it crosses a step: in between it is the same
 * raster composited at another scale. Anything that changes inside (a style, a text, a child's box)
 * invalidates it (damage_walk). The GPU path composites the same CPU canvas, so it gets the same
 * result. Subtrees with an app window or a video on the GPU are painted untransformed; terminals,
 * backdrop blurs (blurring only the subtree's own pixels) and app windows on the CPU path are
 * rasterized at the display's scale and never cached. */
#define TF_CACHE 16
#define TF_MAX_PX (2048 * 2048)
typedef struct {
    int node;
    float kr;                   /* raster px per logical px */
    uint32_t *px;
    int w, h;
    size_t cap;
    float ox, oy;               /* raster origin relative to the node (logical px, padding included) */
    int valid;
    unsigned used;
    uint64_t used_at;           /* CLOCK_MONOTONIC ms of the last use (paint_release_idle) */
    uint64_t sig;               /* the subtree's geometry when it was rasterized (damage_walk) */
    Style st;                   /* the node's style without transform and opacity (tf_norm) */
    StyleExt xst;
} TfLayer;
static TfLayer tfl[TF_CACHE];
static unsigned tf_tick;
static long tf_renders, tf_composites;

/* The style that decides what the raster looks like: without the transform, the opacity and the
 * position (those are applied when compositing). */
static void tf_norm(const Style *s, Style *o, StyleExt *ox) {
    *o = *s;
    o->opacity = 1;
    o->translate_x = o->translate_y = 0;
    o->z_index = 0;
    o->ext = NULL;
    memset(ox, 0, sizeof *ox);
    if (s->ext) memcpy(ox, s->ext, STYLE_EXT_VALUES);
    ox->scale_x = ox->scale_y = 1;
    ox->rotate = 0;
    ox->origin_x = ox->origin_y = (Dim){ 0, 0 };
}

/* Bounding box of the subtree in the raster's space; *ok = 0 if it can't be rasterized, *live = 1
 * if something in it changes on its own (terminal, app window: never cached). */
static void tf_bounds(const Node *n, Affine rel, Box *b, int *ok, int *live) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    /* a backdrop blur inside only sees what the subtree painted under it in the raster (a window's
     * own content, not the desktop): good enough for a scaled preview (the Classic task view, the
     * Dock's minimize), and much better than painting the subtree untransformed. Never cached. */
    if (n->s.backdrop_blur >= 1) *live = 1;
    if (n->type == NODE_MEDIA) *ok = 0;
    if (n->type == NODE_SURFACE) *live = 1;     /* GPU path: its quad goes at the scaled place (wl_tf_begin) */
    if (n->type == NODE_TERM || n->type == NODE_WAVE) *live = 1;
    Affine r = n->own_tf ? affine_mul(rel, n->tf->own) : rel;
    Box v = affine_box(r, visual_box(n));
    b->x0 = fminf(b->x0, v.x0); b->y0 = fminf(b->y0, v.y0);
    b->x1 = fmaxf(b->x1, v.x1); b->y1 = fmaxf(b->y1, v.y1);
    if (n->type != NODE_TEXT) for (const Node *c = n->first; c; c = c->next) tf_bounds(c, r, b, ok, live);
}

static float tf_step(float sc) {
    static const float steps[] = { 0.125f, 0.25f, 0.5f, 0.75f, 1, 1.5f, 2, 3, 4 };
    for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) if (sc <= steps[i] + 1e-4f) return steps[i];
    return 4;
}

static uint64_t tf_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static TfLayer *tf_slot(int node, float kr) {
    TfLayer *lru = &tfl[0];
    for (int i = 0; i < TF_CACHE; i++) {
        if (tfl[i].node == node && tfl[i].kr == kr) return &tfl[i];
        if (tfl[i].used < lru->used) lru = &tfl[i];
    }
    lru->node = node;
    lru->kr = kr;
    lru->valid = 0;
    lru->sig = 0;
    return lru;
}

static int subtree_protected(const Node *n, int depth);
static int tf_paint(Canvas *c, Node *n, float opacity) {
    if (skip_until && !skip_reached) return 0;      /* the normal path knows how to skip */
    float sc = fmaxf(fabsf(n->s.ext->scale_x), fabsf(n->s.ext->scale_y));
    if (sc < 1e-3f) return 1;                       /* scale(0): nothing to paint */
    Box b = visual_box(n);
    int ok = 1, live = 0;
    Box sub = b;
    if (n->type != NODE_TEXT)
        for (const Node *k = n->first; k; k = k->next) tf_bounds(k, affine_identity(), &sub, &ok, &live);
    if (!ok) return 0;
    if (!n->s.overflow_hidden) b = sub;
    float kr = live ? paint_view.k : paint_view.k * tf_step(sc);
    const int pad = 1;                              /* a transparent edge: antialiased borders */
    /* The raster's pixel grid is fixed to the node (whole raster pixels from its corner), not to the
     * bounds: a child that moves changes the bounds, and a grid that moved with them resampled every
     * edge of the subtree a fraction of a pixel away, outside the damage of the child that moved
     * (0.8.6, engine-test test_damage_fuzz). */
    int w, h;
    float gx0, gy0;
    for (;;) {
        gx0 = floorf((b.x0 - n->ax) * kr);
        gy0 = floorf((b.y0 - n->ay) * kr);
        w = (int)(ceilf((b.x1 - n->ax) * kr) - gx0) + 2 * pad;
        h = (int)(ceilf((b.y1 - n->ay) * kr) - gy0) + 2 * pad;
        if (w <= 0 || h <= 0) return 1;
        if ((size_t)w * h <= TF_MAX_PX || kr < 0.05f) break;
        kr *= 0.7f;
    }
    if ((size_t)w * h > TF_MAX_PX) return 0;
    /* paint_tf_nocache (tests): a raster of its own per nesting level, the cache untouched */
    static TfLayer scratch[8];
    static int depth;
    if (paint_tf_nocache && depth >= 8) return 0;
    TfLayer *e = paint_tf_nocache ? &scratch[depth] : tf_slot(n->id, kr);
    if (paint_tf_nocache) e->valid = 0;
    e->used = ++tf_tick;
    e->used_at = tf_now_ms();
    float ox = (gx0 - pad) / kr, oy = (gy0 - pad) / kr;
    /* In a capture, a raster the screen's frames left in the cache holds a protected window's real pixels (a window
     * scaled in the overview or by an effect, a protected node of its own transformed): a subtree with a protected node
     * is always painted again here, in capture mode, and that raster is never kept (valid below). */
    int cap_redo = paint_capture_mode && subtree_protected(n, 0);
    if (!e->valid || live || cap_last || cap_redo || e->w != w || e->h != h || fabsf(e->ox - ox) > 0.01f || fabsf(e->oy - oy) > 0.01f) {
        /* a slot keeps its buffer for the next raster, but not a window-sized one for a 9x9 icon: the 16
         * slots held 57 MB of small rasters at rest (0.8.9.1) */
        if ((size_t)w * h > e->cap || e->cap > 4 * (size_t)w * h + 65536) {
            uint32_t *px = realloc(e->px, (size_t)w * h * 4);
            if (!px) return 0;
            e->px = px;
            e->cap = (size_t)w * h;
        }
        e->w = w; e->h = h; e->ox = ox; e->oy = oy;
        memset(e->px, 0, (size_t)w * h * 4);
        Canvas rc;
        canvas_init(&rc, e->px, w, h, w);
        PaintView keep = paint_view;
        paint_view = (PaintView){ n->ax + ox, n->ay + oy, kr, 0, 0, keep.index };
        int ks = skip_until, kr_self = tf_self, ku = tf_unit;
        skip_until = 0;
        tf_self = tf_unit = n->id;
        depth++;
        const Affine *own = &n->tf->own;
        if (tf_nest) wl_tf_nested(1);
        else wl_tf_begin(n->id, own->a, own->d, own->e, own->f, opacity * n->s.opacity, own->b != 0 || own->c != 0);
        tf_nest++;
        paint_node(&rc, n, 1);
        tf_nest--;
        if (tf_nest) wl_tf_nested(-1);
        else wl_tf_end();
        depth--;
        skip_until = ks; tf_self = kr_self; tf_unit = ku;
        paint_view = keep;
        tf_norm(&n->s, &e->st, &e->xst);
        e->sig = n->tf->sig;
        e->valid = !live && !paint_capture_mode;
        tf_renders++;
    }
    /* raster px → logical (Ri) → transformed (own) → this canvas (V) */
    const float k = paint_view.k;
    Affine ri = { 1 / kr, 0, 0, 1 / kr, n->ax + ox, n->ay + oy };
    Affine v = { k, 0, 0, k, paint_view.dx - paint_view.x * k, paint_view.dy - paint_view.y * k };
    Affine fwd = affine_mul(v, affine_mul(n->tf->own, ri)), inv;
    if (!affine_invert(fwd, &inv)) return 1;
    float f6[6] = { fwd.a, fwd.b, fwd.c, fwd.d, fwd.e, fwd.f }, i6[6] = { inv.a, inv.b, inv.c, inv.d, inv.e, inv.f };
    if (below_collect && !tf_nest) below_note_affine(f6, e->w, e->h);
    if (!tf_nest) wl_tf_open_holes(c);      /* GPU path: the raster has alpha 0 there, and blending opens nothing */
    canvas_blit_affine(c, e->px, e->w, e->h, i6, f6, opacity * n->s.opacity);
    tf_composites++;
    return 1;
}

void paint_tf_stats(long *renders, long *composites) {
    *renders = tf_renders;
    *composites = tf_composites;
    tf_renders = tf_composites = 0;
}

/* damage_walk: the geometry of a transformed subtree (each node's box relative to its parent) and
 * whether a style or text changed in it; the node's own transform and opacity don't count.
 * A change is seen by the walk only once (paint_dirty is cleared), and the walk only checks a
 * subtree while it is visible and transformed: a change made while it was hidden, or while its
 * scale was 1, left a raster cached for that node valid, and it came back with the old content
 * when the subtree was shown or scaled again (0.8.6, engine-test test_damage_fuzz). So the
 * signature also holds every descendant's generation (Node.gen, bumped by node_invalidate and
 * never cleared), and the node's own style is compared every time. */
typedef struct {
    uint64_t h;
    int dirty;
    int live;                   /* what tf_bounds decides the raster by: 1 live (blur, terminal, app window), 2 not rasterized (video) */
    Box area;                   /* the subtree on screen (the nodes' visible boxes) */
} TfSig;
static TfSig *walk_sig;

static void sig_mix(TfSig *g, const void *p, size_t len) {
    const unsigned char *b = p;
    for (size_t i = 0; i < len; i++) { g->h ^= b[i]; g->h *= 1099511628211ull; }
}

static void sig_node(TfSig *g, const Node *n, int self) {
    float f[6] = { self ? 0 : n->x, self ? 0 : n->y, n->w, n->h, self ? 0 : n->s.translate_x, self ? 0 : n->s.translate_y };
    sig_mix(g, f, sizeof f);
    sig_mix(g, &n->id, sizeof n->id);
    if (!self) sig_mix(g, &n->gen, sizeof n->gen);   /* its own: compared as a style (tf_check) */
    if (!self && n->own_tf) {
        float t[3] = { n->s.ext->scale_x, n->s.ext->scale_y, n->s.ext->rotate };
        sig_mix(g, t, sizeof t);
    }
}

static void tf_check(Node *n, const TfSig *g) {
    n->tf->sig = g->h;
    for (int i = 0; i < TF_CACHE; i++) {
        TfLayer *e = &tfl[i];
        if (e->node != n->id) continue;
        int changed = g->dirty || e->sig != g->h;
        if (!changed) {
            Style st;
            StyleExt xst;
            tf_norm(&n->s, &st, &xst);
            changed = memcmp(&st, &e->st, sizeof st) != 0 || memcmp(&xst, &e->xst, STYLE_EXT_VALUES) != 0;
        }
        if (changed) e->valid = 0;
    }
}

/* Rasters not used for a while give their memory back. */
static void tf_gc(void) {
    for (int i = 0; i < TF_CACHE; i++)
        if (tfl[i].px && tf_tick - tfl[i].used > 600) {
            free(tfl[i].px);
            memset(&tfl[i], 0, sizeof tfl[i]);
        }
}

/* ---- capa de la ventana que se mueve (grab.h) ----
 * Al empezar a mover una ventana su árbol se pinta una vez en un búfer aparte (con su sombra) y
 * en cada cuadro solo se copia en la posición nueva: no se vuelve a pintar texto, terminal ni
 * sombra. If something inside changes (a style, a text, the terminal, a Linux app), the layer is
 * painted again: only the part that changed when that gives the same pixels (layer_tree_part,
 * layer_part_exact), otherwise all of it. Sin capa (se pinta como siempre): con desenfoque de fondo adentro (necesita
 * lo de abajo) y, en el camino GPU, si adentro hay una ventana de app (va como textura aparte).
 *
 * Lo de abajo (todo lo que se pinta antes que la ventana: fondo, escritorio, las otras ventanas)
 * también se guarda una vez («below»): por cuadro se copia la región que cambió, encima va la capa
 * y después se pinta normal solo lo que está por encima (barra de menú, Dock). Si algo de abajo
 * cambia, se vuelve a armar: only what changed (below_update), see "The copy of what is below". */
static struct {
    int node, want, valid, rendering;
    uint32_t *px;
    int w, h, cap;
    float ox, oy;               /* esquina de la capa respecto del nodo (logical px) */
    float pox, poy;             /* the same in physical px of the view it was painted for */
    int view;                   /* paint_view.index of the display that uses the layer (paint_layer_view) */
    float k;                    /* that display's scale when the layer was painted */
    float op;                   /* opacidad con la que se pintó */
    float gdx, gdy;             /* corrimiento del último cuadro (damage_walk) */
    Box at;                     /* dónde estaba en pantalla al pintarla */
    /* lo de abajo */
    uint32_t *below;
    int bw, bh, stop, stopped;
    int since, no_below;        /* cuadros desde que se armó; si cambia seguido (un video), no se usa */
    /* 001633b's rule for the copy, kept as a shadow (below_ready): whether it held its copy valid, had
     * built one, and for which canvas size */
    int lg_valid, lg_has, lg_bw, lg_bh;
    DamageList bdmg;            /* what of the copy is stale (logical px) */
    int bdmg_full;              /* all of it */
    uint64_t osig, bsig;        /* the paint order around the window (below_order): now, and at the last whole build */
    PaintView bview;            /* the view the copy was built for */
    int reached;                /* the last build reached the window (it stopped there) */
    int switched;               /* this frame copies it where 001633b's rule painted everything (below_switch) */
    Box part;                   /* parte de la capa a repintar (coordenadas de la capa), p. ej. el cursor de la terminal */
    int resize;                 /* cambiando el tamaño: sin capa, solo lo de abajo */
    uint8_t *hole;              /* camino GPU: dónde la capa tiene el hueco de una app (alfa 0 de verdad) */
    int has_holes;              /* 0: every byte of hole is 0 (no app surface in the window) */
    int painted;                /* la capa se pintó en este cuadro (las apps ya quedaron anotadas) */
    /* a node inside the window changed: layer.part also holds its boxes (layer_tree_part) */
    int tree_part;
    int inexact;                /* something in the window may not paint the same when moved (layer_note_exact) */
    float rx, ry;               /* where the window was (physical px) when the layer was last painted whole */
    int in_range;               /* and the layer lay within [0, LAYER_EXACT_MAX) px (rounding is not
                                 * shift-exact across 0: roundf, (int) truncation, canvas_corners_save) */
    int ext_part;               /* outside damage went into layer.part through layer.at since then */
    int odd_text;               /* text in it took a path that may not move exactly (text_drew_inexact) */
    int premul_bad;             /* GPU path: a pixel of it has a colour above its alpha (layer_holes; GPU drag needs none) */
} layer;

/* ---- GPU drag: the dragged window composited on the GPU (paint_root_gdrag, docs/GPU.md) ----
 * What of the layer and of the copy of what is below changed since the GPU last got them: the
 * rectangles (in their own pixels) or all of it. They add up over frames that don't use GPU drag and are
 * consumed only when one does (paint_gdrag_done). */
typedef struct { Rect r[GDRAG_DIRTY]; int n, full; } GdragDirty;
static GdragDirty gdrag_ld, gdrag_bd;
static GdragStats gdragstat;
static Rect gdrag_join(Rect a, Rect b) {
    return (Rect){ a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1 };
}
static long gdrag_area(Rect r) { return r.x1 > r.x0 && r.y1 > r.y0 ? (long)(r.x1 - r.x0) * (r.y1 - r.y0) : 0; }
static void gdrag_dirty(GdragDirty *d, Rect r) {
    if (d->full || r.x1 <= r.x0 || r.y1 <= r.y0) return;
    for (int i = 0; i < d->n; i++)              /* already inside one */
        if (r.x0 >= d->r[i].x0 && r.y0 >= d->r[i].y0 && r.x1 <= d->r[i].x1 && r.y1 <= d->r[i].y1) return;
    if (d->n < GDRAG_DIRTY) { d->r[d->n++] = r; return; }
    /* no room: of the rectangles and r, the two whose box adds the fewest pixels become that box (the
     * last one growing, as before, could turn a few small changes into most of the screen) */
    int bi = 0, bj = GDRAG_DIRTY;                  /* bj == GDRAG_DIRTY: r itself */
    long best = -1;
    for (int i = 0; i < GDRAG_DIRTY; i++)
        for (int j = i + 1; j <= GDRAG_DIRTY; j++) {
            Rect b = j < GDRAG_DIRTY ? d->r[j] : r;
            long w = gdrag_area(gdrag_join(d->r[i], b)) - gdrag_area(d->r[i]) - gdrag_area(b);
            if (best < 0 || w < best) { best = w; bi = i; bj = j; }
        }
    if (bj == GDRAG_DIRTY) { d->r[bi] = gdrag_join(d->r[bi], r); return; }
    d->r[bi] = gdrag_join(d->r[bi], d->r[bj]);
    d->r[bj] = r;
}
/* bumped whenever a GpuDrag filled earlier may no longer be submitted as it is (its buffers or the textures'
 * bookkeeping changed): see paint_gdrag_epoch */
static unsigned gdrag_epoch;
unsigned paint_gdrag_epoch(void) { return gdrag_epoch; }
static void gdrag_dirty_all(void) { gdrag_ld = (GdragDirty){ .full = 1 }; gdrag_bd = (GdragDirty){ .full = 1 }; gdrag_epoch++; }
void paint_gdrag_done(void) { gdrag_ld = (GdragDirty){ 0 }; gdrag_bd = (GdragDirty){ 0 }; }
void paint_gdrag_stats(GdragStats *out) {
    *out = gdragstat;
    memset(&gdragstat, 0, sizeof gdragstat);
}
typedef struct { int taken, why, sub; } GdragLast;
static GdragLast gdrag_last = { -1, -1, -1 };
int paint_gdrag_last(int *why, int *sub) {
    *why = gdrag_last.why;
    *sub = gdrag_last.sub;
    return gdrag_last.taken;
}

void paint_layer_begin(int node, int resize) {
    layer.node = node;
    layer.want = 1;
    layer.resize = resize;
    layer.valid = 0;
    layer.lg_valid = 0;
    layer.bdmg_full = 1;
    gdrag_dirty_all();
}

void paint_layer_end(void) {
    if (!layer.node) return;
    Node *n = node_get(layer.node);
    if (n) damage_add(n->prev_box);
    free(layer.px);
    free(layer.below);
    free(layer.hole);
    memset(&layer, 0, sizeof layer);
    wl_paint_layer(WL_LAYER_GONE, 0, 0);
    gdrag_dirty_all();
}

void paint_layer_external_damage(void) { layer.valid = 0; }

/* Several displays: only the one with most of the window uses the layer and the copy of what is
 * below; the others paint the window as usual. Moving to another display rebuilds both. */
int paint_layer_node(void) { return layer.want ? layer.node : 0; }


void paint_layer_view(int index) {
    if (layer.view == index) return;
    gdrag_epoch++;
    wl_paint_layer(WL_LAYER_GONE, 0, 0);
    layer.view = index;
    layer.valid = 0;
    layer.lg_valid = 0;
    layer.bdmg_full = 1;
}

static long layer_renders, layer_blits, below_renders, layer_parts;
static BelowStats bstat;
void paint_below_stats(BelowStats *out) {
    *out = bstat;
    memset(&bstat, 0, sizeof bstat);
}
void paint_layer_stats(long *renders, long *blits) {
    *renders = layer_renders + 1000 * below_renders;
    *blits = layer_blits;
    layer_renders = layer_blits = below_renders = 0;
}

/* How many of those renders were only layer.part (layer_render_part), since the last call. */
long paint_layer_parts(void) {
    long n = layer_parts;
    layer_parts = 0;
    return n;
}

static void subtree_box(Node *n, Box *b, int *ok) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    if (n->s.backdrop_blur >= 1) *ok = 0;
    if (gpu_active() && n->type == NODE_MEDIA) *ok = 0;
    Box v = screen_box(n);
    if (v.x0 < b->x0) b->x0 = v.x0;
    if (v.y0 < b->y0) b->y0 = v.y0;
    if (v.x1 > b->x1) b->x1 = v.x1;
    if (v.y1 > b->y1) b->y1 = v.y1;
    if (n->type != NODE_TEXT) for (Node *c = n->first; c; c = c->next) subtree_box(c, b, ok);
}

/* Camino GPU: la capa empieza con un valor centinela (alfa 1) y no con 0, así después se distingue el
 * hueco de una app (canvas_clear deja 0) de lo que quedó vacío o las esquinas redondeadas. */
#define SENTINEL 0x01000000u
static void layer_fill(int x0, int y0, int x1, int y1) {
    if (x0 >= x1 || y0 >= y1) return;
    size_t bytes = (size_t)(x1 - x0) * 4;
    uint32_t *first = layer.px + (size_t)y0 * layer.w + x0;
    if (!gpu_active()) {
        for (int y = y0; y < y1; y++) memset(layer.px + (size_t)y * layer.w + x0, 0, bytes);
        return;
    }
    for (int x = 0; x < x1 - x0; x++) first[x] = SENTINEL;      /* one row, then copied */
    for (int y = y0 + 1; y < y1; y++) memcpy(layer.px + (size_t)y * layer.w + x0, first, bytes);
}
/* Where the window's app surfaces are, in layer pixels: only there can a 0 pixel be an app's hole.
 * Elsewhere a 0 is what a rounded clip left outside its corner, and taking it for a hole made the
 * corners of a dragged window black on the GPU path (nothing shows through where there is no app). */
#define LAYER_SURF_MAX 32
typedef struct { int x0, y0, x1, y1; } LSurf;
static LSurf lsurf[LAYER_SURF_MAX];
static int nlsurf, lsurf_all;
static void layer_surfaces(Node *n, int ox, int oy) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    if (n->type == NODE_SURFACE) {
        if (nlsurf == LAYER_SURF_MAX) lsurf_all = 1;        /* too many: every 0 counts, as before */
        else lsurf[nlsurf++] = (LSurf){ (int)floorf(VX(n->ax)) - ox, (int)floorf(VY(n->ay)) - oy,
                                                   (int)ceilf(VX(n->ax + n->w)) - ox, (int)ceilf(VY(n->ay + n->h)) - oy };
    }
    if (n->type != NODE_TEXT) for (Node *k = n->first; k; k = k->next) layer_surfaces(k, ox, oy);
}
static int in_surface(int x, int y) {
    if (lsurf_all) return 1;
    for (int i = 0; i < nlsurf; i++) if (x >= lsurf[i].x0 && x < lsurf[i].x1 && y >= lsurf[i].y0 && y < lsurf[i].y1) return 1;
    return 0;
}
/* layer.has_holes == 0 stands for a map of zeros, which is what the loop below writes for a window
 * with no app surfaces: then it neither writes the map nor does layer_paint walk it. The bytes it
 * left are made zeros only when a part brings a hole into a map that had none. */
/* A valid premultiplied pixel has no colour above its alpha; with one that does, blit_row's sum
 * carries into the next channel (C) or wraps (NEON), and GPU drag would not match: noted, GPU drag refuses. */
static inline int premul_bad(uint32_t p) {
    uint32_t a = p >> 24;
    return (p >> 16 & 255) > a || (p >> 8 & 255) > a || (p & 255) > a;
}
static void layer_holes(int x0, int y0, int x1, int y1) {
    /* no map (the CPU path): the pixels are not checked either, so GPU drag must not trust them */
    if (!gpu_active() || !layer.hole) { layer.premul_bad = 1; return; }
    int any = nlsurf || lsurf_all, bad = 0;
    if (!any && !layer.has_holes) {
        for (int y = y0; y < y1; y++) {
            uint32_t *row = layer.px + (size_t)y * layer.w;
            for (int x = x0; x < x1; x++) {
                if (row[x] == SENTINEL) row[x] = 0;
                bad |= premul_bad(row[x]);
            }
        }
        layer.premul_bad |= bad;
        return;
    }
    int whole = x0 == 0 && y0 == 0 && x1 == layer.w && y1 == layer.h;
    if (!layer.has_holes && !whole) memset(layer.hole, 0, (size_t)layer.w * layer.h);   /* what it stood for */
    uint8_t set = 0;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = layer.px + (size_t)y * layer.w;
        uint8_t *m = layer.hole + (size_t)y * layer.w;
        for (int x = x0; x < x1; x++) {
            m[x] = row[x] == 0 && any && in_surface(x, y);
            set |= m[x];
            if (row[x] == SENTINEL) row[x] = 0;
            bad |= premul_bad(row[x]);
        }
    }
    layer.premul_bad |= bad;
    if (whole) layer.has_holes = set;
    else layer.has_holes |= set;
}

/* Vuelve a anotar las ventanas de apps de la capa (camino GPU) en su lugar de ahora, sin tocar el canvas. */
static void layer_register(Canvas *c, Node *n, float op) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    op *= n->s.opacity;
    if (n->type == NODE_SURFACE) {
        const float *pd = node_padding(n);
        float bl = node_border(n, EDGE_L), bt = node_border(n, EDGE_T), br = node_border(n, EDGE_R), bb = node_border(n, EDGE_B);
        wl_paint(c, n->term, n->id, n->ax + pd[EDGE_L] + bl, n->ay + pd[EDGE_T] + bt,
                 n->w - pd[EDGE_L] - pd[EDGE_R] - bl - br, n->h - pd[EDGE_T] - pd[EDGE_B] - bt - bb, op);
    }
    if (n->type == NODE_MEDIA) {        /* a machine's GPU picture: noted like an app window */
        const float *pd = node_padding(n);
        float bl = node_border(n, EDGE_L), bt = node_border(n, EDGE_T), br = node_border(n, EDGE_R), bb = node_border(n, EDGE_B);
        const float k = paint_view.k;
        media_paint_note(c, n->term, n->id, VX(n->ax + pd[EDGE_L] + bl), VY(n->ay + pd[EDGE_T] + bt),
                         (n->w - pd[EDGE_L] - pd[EDGE_R] - bl - br) * k, (n->h - pd[EDGE_T] - pd[EDGE_B] - bt - bb) * k, op);
    }
    if (n->type != NODE_TEXT) for (Node *k = n->first; k; k = k->next) layer_register(c, k, op);
}

/* A subtree the opaque cover leaves out on the GPU path (skip_note): its app windows and GPU pictures noted as
 * paint_node_body notes them (the same early returns, children in paint order), nothing painted. Their holes, opened
 * inside the damage, are painted over by the cover. paint_root_body takes the cover only when nothing before it in
 * paint order is transformed (cover_notable): tf_paint places those windows through wl_tf_begin. */
static void skip_note_walk(Canvas *c, Node *n, float opacity) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    float op = opacity * n->s.opacity;
    if (op < 0.004f) return;
    const float *pd = node_padding(n);
    float bl = node_border(n, EDGE_L), bt = node_border(n, EDGE_T), br = node_border(n, EDGE_R), bb = node_border(n, EDGE_B);
    float lix = n->ax + pd[EDGE_L] + bl, liy = n->ay + pd[EDGE_T] + bt;
    float liw = n->w - pd[EDGE_L] - pd[EDGE_R] - bl - br, lih = n->h - pd[EDGE_T] - pd[EDGE_B] - bt - bb;
    if (n->type == NODE_SURFACE) wl_paint(c, n->term, n->id, lix, liy, liw, lih, op);
    if (n->type == NODE_MEDIA) media_paint_note(c, n->term, n->id, VX(lix), VY(liy), liw * paint_view.k, lih * paint_view.k, op);
    if (n->type == NODE_TEXT) return;
    Node *kids[MAX_KIDS];
    int k = node_children_ordered(n, kids, MAX_KIDS);
    for (int i = 0; i < k; i++) skip_note_walk(c, kids[i], op);
}

/* The layer's box: the window's and its subtree's (logical px) in *b, its pixels on the view's
 * physical ones. 0: no layer (a blur, a transformed window, too big). */
static int layer_box(Node *n, Box *b, int *x0, int *y0, int *w, int *h) {
    *b = visual_box(n);
    int ok = !n->has_tf;                /* a transformed window is painted as usual */
    subtree_box(n, b, &ok);
    *x0 = (int)floorf(VX(b->x0));
    *y0 = (int)floorf(VY(b->y0));
    *w = (int)ceilf(VX(b->x1)) - *x0;
    *h = (int)ceilf(VY(b->y1)) - *y0;
    return ok && *w > 0 && *h > 0 && (size_t)*w * *h <= 4096u * 4096u;
}

/* Painting part of the layer again gives what painting it all at the window's new place would only
 * if every pixel outside that part comes out the same when moved there. That holds when the window
 * moved by whole physical pixels and every coordinate the paint computes from a position is a
 * binary fraction small enough for a float to hold exactly at both places: positions and sizes in
 * sixteenths of a logical pixel within ±LAYER_EXACT_MAX, a whole display scale, whole font sizes
 * and text drawn by text.c's own path in a font with a power-of-two em (text_drew_inexact). A transformed node composites through its
 * matrix, which is not exact when moved, so it must be inside the part (changed this frame). App
 * windows and videos are left out (painting them registers them). */
#define LAYER_EXACT_MAX 4096
static int fine(float v) { float s = v * 16; return s == floorf(s) && fabsf(v) < LAYER_EXACT_MAX; }

static void layer_note_exact(const Node *n, int dirty) {
    const Style *s = &n->s;
    const float *pd = node_padding(n);
    int ok = fine(n->ax) && fine(n->ay) && fine(n->w) && fine(n->h);
    for (int e = EDGE_L; e <= EDGE_B && ok; e++) ok = fine(pd[e]) && fine(node_border(n, e));
    if (n->own_tf && !dirty) ok = 0;
    if (n->type == NODE_SURFACE || n->type == NODE_MEDIA) ok = 0;
    if (n->type == NODE_TEXT && (s->font_size != floorf(s->font_size) || !fine(s->line_height))) ok = 0;
    if (!ok) layer.inexact = 1;
}

/* Whether the layer, kept and painted again only in layer.part, gives the pixels and the layer
 * state of layer_render at the window's place now: the same box, offsets and scale. *bp: that box. */
static int layer_part_exact(Node *n, Box *bp) {
    const float k = paint_view.k;
    if (layer.inexact || layer.odd_text || !layer.in_range || k != layer.k || k < 1 || k != floorf(k)) return 0;
    if (!fine(paint_view.x) || !fine(paint_view.y) || !fine(paint_view.dx) || !fine(paint_view.dy)) return 0;
    float sx = VX(n->ax) - layer.rx, sy = VY(n->ay) - layer.ry;
    if (sx != floorf(sx) || sy != floorf(sy)) return 0;
    Box b;
    int x0, y0, w, h;
    if (!layer_box(n, &b, &x0, &y0, &w, &h) || w != layer.w || h != layer.h) return 0;
    if (x0 != (int)lroundf(VX(n->ax) + layer.pox) || y0 != (int)lroundf(VY(n->ay) + layer.poy)) return 0;
    if (b.x0 - n->ax != layer.ox || b.y0 - n->ay != layer.oy || x0 - VX(n->ax) != layer.pox || y0 - VY(n->ay) != layer.poy) return 0;
    if (x0 < 0 || y0 < 0 || x0 + w >= LAYER_EXACT_MAX || y0 + h >= LAYER_EXACT_MAX) return 0;
    *bp = b;
    return 1;
}

/* where the layer's pixel (0, 0) was when it was last painted whole (physical px; whole numbers by layer_render) */
static int layer_x0(void) { return (int)lroundf(layer.rx + layer.pox); }
static int layer_y0(void) { return (int)lroundf(layer.ry + layer.poy); }

static int layer_render(Node *n, float opacity) {
    Box b;
    int x0, y0, w, h;
    wl_paint_layer(WL_LAYER_GONE, 0, 0);
    if (!layer_box(n, &b, &x0, &y0, &w, &h)) { layer.want = 0; return 0; }
    if ((size_t)w * h > (size_t)layer.cap) {
        uint32_t *px = realloc(layer.px, (size_t)w * h * 4);
        uint8_t *hole = realloc(layer.hole, (size_t)w * h);
        if (px) layer.px = px;
        if (hole) layer.hole = hole;
        gdrag_epoch++;
        if (!px || !hole) { layer.want = 0; return 0; }
        layer.cap = w * h;
    }
    layer.w = w;
    layer.h = h;
    layer_fill(0, 0, w, h);
    layer.ox = b.x0 - n->ax;
    layer.oy = b.y0 - n->ay;
    layer.pox = x0 - VX(n->ax);
    layer.poy = y0 - VY(n->ay);
    layer.k = paint_view.k;
    layer.op = opacity;
    layer.at = b;
    layer.part = (Box){ 0, 0, 0, 0 };
    layer.tree_part = layer.inexact = layer.ext_part = 0;
    layer.rx = VX(n->ax);
    layer.ry = VY(n->ay);
    layer.in_range = x0 >= 0 && y0 >= 0 && x0 + w < LAYER_EXACT_MAX && y0 + h < LAYER_EXACT_MAX;
    /* canvas con el origen corrido: el árbol se pinta en sus coordenadas de pantalla (así la terminal
     * y las apps Linux siguen anotando dónde están), pero cae en el búfer de la capa */
    Canvas lc;
    canvas_init(&lc, layer.px - ((ptrdiff_t)y0 * w + x0), x0 + w, y0 + h, w);
    canvas_set_clip(&lc, (Rect){ x0, y0, x0 + w, y0 + h });
    int skip = skip_until;
    skip_until = 0;
    layer.rendering = 1;
    text_drew_inexact();
    wl_paint_layer(WL_LAYER_WHOLE, 0, 0);
    paint_node(&lc, n, opacity);
    wl_paint_layer(WL_LAYER_NONE, 0, 0);
    layer.odd_text = text_drew_inexact();
    layer.rendering = 0;
    skip_until = skip;
    nlsurf = lsurf_all = 0;
    layer_surfaces(n, x0, y0);
    layer.premul_bad = 0;
    layer_holes(0, 0, w, h);
    gdrag_ld = (GdragDirty){ .full = 1 };
    layer.valid = 1;
    layer.painted = 1;
    layer_renders++;
    return 1;
}

/* ---- GPU drag's textures catching up between frames (docs/GPU.md, "Uploads without a stall") ----
 * A whole copy of what is below (a drag's start, a copy built again whole) is a screen of pixels: sent in
 * one frame it took that frame past its vblank. Now a frame that uses GPU drag sends at most GDRAG_FEED_PX
 * (gdrag_backlog_now; else the CPU paints it, the same pixels), and what is left is sent after a frame's
 * flip is queued, a slice a frame (paint_gdrag_feed), while the CPU waits for the vblank anyway. */
static long gdrag_backlog_one(const GdragDirty *d, int w, int h) {
    if (d->full) return (long)w * h;
    long a = 0;
    for (int i = 0; i < d->n; i++) {
        Rect q = d->r[i];
        a += gdrag_area((Rect){ q.x0 < 0 ? 0 : q.x0, q.y0 < 0 ? 0 : q.y0, q.x1 > w ? w : q.x1, q.y1 > h ? h : q.y1 });
    }
    return a;
}
static long gdrag_backlog_now(void) {
    return gdrag_backlog_one(&gdrag_bd, layer.bw, layer.bh) + (layer.px ? gdrag_backlog_one(&gdrag_ld, layer.w, layer.h) : 0);
}
static int gdrag_max_w, gdrag_max_h;       /* paint_gdrag_limit */
void paint_gdrag_limit(int w, int h) { gdrag_max_w = w; gdrag_max_h = h; }
static int gdrag_too_big(void) { return gdrag_max_w > 0 && (layer.w > gdrag_max_w || layer.h > gdrag_max_h); }
/* whether GPU drag could use the layer on display view soon: else sending it is wasted work */
static int gdrag_feedable(int view) {
    return gpu_active() && layer.want && layer.node && layer.view == view && !layer.resize && !layer.rendering && !gdrag_too_big() &&
           layer.below && !layer.bdmg_full && !layer.has_holes && !layer.premul_bad && !nlsurf && !lsurf_all;
}
long paint_gdrag_backlog(int view) { return gdrag_feedable(view) ? gdrag_backlog_now() : 0; }

long paint_gdrag_feed(int view, long budget, int (*up)(void *ctx, int which, const uint32_t *px, int w, int h, Rect r),
                   void *ctx) {
    if (!gdrag_feedable(view)) return 0;
    long sent = 0;
    for (int which = 0; which < 2 && sent < budget; which++) {
        GdragDirty *d = which ? &gdrag_ld : &gdrag_bd;
        const uint32_t *px = which ? layer.px : layer.below;
        int w = which ? layer.w : layer.bw, h = which ? layer.h : layer.bh;
        if (!px || w <= 0 || h <= 0 || (which && !layer.valid)) continue;
        /* an empty rectangle first: does the texture hold this at all? */
        int k = up(ctx, which, px, w, h, (Rect){ 0, 0, 0, 0 });
        if (k < 0) return sent;
        if (k > 0) *d = (GdragDirty){ .full = 1 };
        while (d->full || d->n) {
            if (d->full) *d = (GdragDirty){ .r = { { 0, 0, w, h } }, .n = 1 };
            Rect *l = &d->r[d->n - 1];
            Rect q = { l->x0 < 0 ? 0 : l->x0, l->y0 < 0 ? 0 : l->y0, l->x1 > w ? w : l->x1, l->y1 > h ? h : l->y1 };
            long a = gdrag_area(q), room = budget - sent;
            if (!a) { d->n--; continue; }
            if (room <= 0) break;
            Rect part = q;
            if (a > room) {                         /* its top rows, as many as fit */
                int rows = (int)(room / (q.x1 - q.x0));
                if (rows < 1) break;
                part.y1 = q.y0 + rows;
            }
            k = up(ctx, which, px, w, h, part);
            if (k < 0) return sent;
            if (k > 0) { *d = (GdragDirty){ .full = 1 }; break; }     /* lost meanwhile: all again, next time */
            sent += gdrag_area(part);
            if (part.y1 >= q.y1) d->n--;
            else *l = (Rect){ q.x0, part.y1, q.x1, q.y1 };
        }
    }
    return sent;
}

/* Repinta solo layer.part (lo que cambió adentro: una línea de la terminal, el cursor que parpadea).
 * 0: a part with a node's change (layer.tree_part) cut a transformed node's image on its left edge,
 * which a full paint would not have cut (canvas_affine_watch): the caller paints the layer whole. */
static int layer_render_part(Node *n, float opacity) {
    int x0 = (int)lroundf(VX(n->ax) + layer.pox), y0 = (int)lroundf(VY(n->ay) + layer.poy);
    Box p = layer.part;
    int tree = layer.tree_part;
    layer.part = (Box){ 0, 0, 0, 0 };
    layer.tree_part = 0;
    int px0 = (int)fmaxf(0, floorf(p.x0)), py0 = (int)fmaxf(0, floorf(p.y0));
    int px1 = (int)fminf((float)layer.w, ceilf(p.x1)), py1 = (int)fminf((float)layer.h, ceilf(p.y1));
    if (px0 >= px1 || py0 >= py1) return 1;
    layer_fill(px0, py0, px1, py1);
    Canvas lc;
    canvas_init(&lc, layer.px - ((ptrdiff_t)y0 * layer.w + x0), x0 + layer.w, y0 + layer.h, layer.w);
    canvas_set_clip(&lc, (Rect){ x0 + px0, y0 + py0, x0 + px1, y0 + py1 });
    int skip = skip_until;
    skip_until = 0;
    layer.rendering = 1;
    if (tree) canvas_affine_watch(&lc, x0 + px0);
    text_drew_inexact();
    wl_paint_layer(WL_LAYER_PART, x0 - layer_x0(), y0 - layer_y0());
    paint_node(&lc, n, opacity);
    wl_paint_layer(WL_LAYER_NONE, 0, 0);
    layer.odd_text |= text_drew_inexact();
    int cut = tree && canvas_affine_cut();
    layer.rendering = 0;
    skip_until = skip;
    if (cut) return 0;
    nlsurf = lsurf_all = 0;
    layer_surfaces(n, x0, y0);
    layer_holes(px0, py0, px1, py1);
    gdrag_dirty(&gdrag_ld, (Rect){ px0, py0, px1, py1 });
    layer.painted = 1;
    float k = paint_view.k, lx = (x0 - paint_view.dx) / k + paint_view.x, ly = (y0 - paint_view.dy) / k + paint_view.y;
    layer.at = (Box){ lx, ly, lx + layer.w / k, ly + layer.h / k };
    layer_renders++;
    layer_parts++;
    return 1;
}

static int layer_paint(Canvas *c, Node *n, float opacity) {
    if (layer.stop && n->id == layer.stop) layer.stopped = 1;     /* armando lo de abajo: hasta acá */
    if (layer.stopped) return 1;
    if (!layer.want || layer.rendering || n->id != layer.node || paint_capture_mode || layer.resize || paint_view.index != layer.view) return 0;
    if (skip_until && !skip_reached && skip_until != layer.node) return 0;   /* lo tapa un video */
    /* a node inside changed: only its part, when that paints what a full render would */
    Box b = layer.at;
    if (layer.valid && layer.tree_part && layer.op == opacity && !layer_part_exact(n, &b)) layer.valid = 0;
    if ((!layer.valid || layer.op != opacity) && !layer_render(n, opacity)) return 0;
    if (layer.part.x1 > layer.part.x0) {
        int tree = layer.tree_part;
        if (layer_render_part(n, opacity)) { if (tree) layer.at = b; }     /* layer_render's box */
        else if (!layer_render(n, opacity)) return 0;
    }
    if (skip_until == layer.node) skip_reached = 1;
    int bx = (int)lroundf(VX(n->ax) + layer.pox), by = (int)lroundf(VY(n->ay) + layer.poy);
    canvas_blit(c, layer.px, layer.w, layer.h, bx, by, 0, 1, 0);
    if (gpu_active()) {
        /* los huecos de las apps: alfa 0 de verdad (la mezcla no los abre) y la app anotada donde está ahora */
        Rect r = c->clip;
        int x0 = bx > r.x0 ? bx : r.x0, x1 = bx + layer.w < r.x1 ? bx + layer.w : r.x1;
        if (layer.has_holes)                                    /* else the map is all 0 */
        for (int y = by > r.y0 ? by : r.y0; y < by + layer.h && y < r.y1; y++) {
            const uint8_t *m = layer.hole + (size_t)(y - by) * layer.w - bx;
            uint32_t *row = c->px + (size_t)y * c->stride;
            for (int x = x0; x < x1; x++) if (m[x]) row[x] = 0;
        }
        if (!layer.painted) {
            wl_paint_layer(WL_LAYER_NOTE, bx - layer_x0(), by - layer_y0());
            layer_register(c, n, opacity);
            wl_paint_layer(WL_LAYER_NONE, 0, 0);
        }
    }
    layer.painted = 0;
    layer_blits++;
    return 1;
}

/* ---- The copy of what is below the dragged window (layer.below) ----
 * Lo de abajo de la ventana, en pantalla completa: se pinta el árbol hasta llegar a ella. En el camino
 * GPU sus ventanas de apps (huecos en la UI) se guardan y se vuelven a anotar en cada cuadro.
 *
 * Which frames use it is still decided by 001633b's rule, kept as a shadow (lg_*, since, no_below):
 * any change outside the window made it stale, and two within 8 frames stopped it for the rest of the
 * drag (no_below). On top of that rule (0.8.6, in development):
 *   - Only what changed is painted again (below_update): the boxes of the nodes painted before the
 *     window that changed (damage_walk knows the paint order, below_order) and outside damage, grown
 *     for what makes a primitive depend on where the clip starts: a backdrop blur reads around its box
 *     and starts its grid at the clip, a turned or scaled node's image steps from its first painted
 *     pixel (canvas_blit_affine). Every other primitive gives the same pixel whatever the clip, so the
 *     copy is the same as painting it whole. A change painted after the window (the menu bar's clock)
 *     no longer touches it.
 *   - Where the rule painted everything, a frame copies it anyway when that gives the same pixels
 *     (below_switch, paint_below_switch): no blurred or transformed node before the window where
 *     those would differ (with the damaged box as the clip instead of the whole canvas), no ancestor of
 *     the window that paints after its children there (a border, the restore of rounded corners: over
 *     the copy they would be painted twice), the window reached, and less to paint than the frame's box.
 * paint_below_verify (tests) paints every such frame again the old way and counts differing pixels. */
#define BELOW_LIST_MAX 64
static Rect bl_blur[BELOW_LIST_MAX], bl_near[BELOW_LIST_MAX], bl_tf[BELOW_LIST_MAX];
static int nbl_blur, nbl_tf, bl_over;          /* bl_over: more than the lists hold */
int paint_below_switch = 1, paint_below_verify;
long paint_below_bad, paint_below_checked;

static int rect_meets(Rect a, Rect b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }
static int rect_inside(Rect a, Rect b) { return a.x0 >= b.x0 && a.y0 >= b.y0 && a.x1 <= b.x1 && a.y1 <= b.y1; }
static Rect rect_join(Rect a, Rect b) {
    return (Rect){ a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1 };
}
static Rect rect_clamp(Rect a, int w, int h) {
    Rect r = { a.x0 < 0 ? 0 : a.x0, a.y0 < 0 ? 0 : a.y0, a.x1 > w ? w : a.x1, a.y1 > h ? h : a.y1 };
    if (r.x1 < r.x0) r.x1 = r.x0;
    if (r.y1 < r.y0) r.y1 = r.y0;
    return r;
}
static long rect_area(Rect r) { return r.x1 > r.x0 && r.y1 > r.y0 ? (long)(r.x1 - r.x0) * (r.y1 - r.y0) : 0; }

/* During a build: a backdrop blur (its box and, with what it reads around it, its reach) */
static void below_note_blur(float x, float y, float w, float h, int radius) {
    if (nbl_blur == BELOW_LIST_MAX) { bl_over = 1; return; }
    Rect b = { (int)floorf(x), (int)floorf(y), (int)ceilf(x + w), (int)ceilf(y + h) };
    int m = 2 * radius + 2;                     /* canvas_backdrop_blur reads 2 * radius around it (the drag's copy keeps
                                                 * the old, wider margin: its frames are pinned by drag_golden_*.txt) */
    bl_blur[nbl_blur] = b;
    bl_near[nbl_blur++] = (Rect){ b.x0 - m, b.y0 - m, b.x1 + m, b.y1 + m };
}

/* and a transformed node's image: canvas_blit_affine's bounds (the same float operations), one more
 * pixel on each side */
static void below_note_affine(const float fwd[6], int sw, int sh) {
    if (nbl_tf == BELOW_LIST_MAX) { bl_over = 1; return; }
    float bx0 = 1e30f, by0 = 1e30f, bx1 = -1e30f, by1 = -1e30f;
    const float cs[4][2] = { {0, 0}, {(float)sw, 0}, {(float)sw, (float)sh}, {0, (float)sh} };
    for (int q = 0; q < 4; q++) {
        float px = fwd[0] * cs[q][0] + fwd[2] * cs[q][1] + fwd[4], py = fwd[1] * cs[q][0] + fwd[3] * cs[q][1] + fwd[5];
        bx0 = fminf(bx0, px); by0 = fminf(by0, py); bx1 = fmaxf(bx1, px); by1 = fmaxf(by1, py);
    }
    bl_tf[nbl_tf++] = (Rect){ (int)floorf(bx0 - 1) - 1, (int)floorf(by0 - 1) - 1, (int)ceilf(bx1 + 1) + 1, (int)ceilf(by1 + 1) + 1 };
}

static void below_damage(Box b) { dlist_add(&layer.bdmg, b); }

/* A node painted before the window changed: where it was and where it is, with the reach of its blur
 * (blur_walk's margin) or of its image's bounds (a transform) */
static void below_damage_node(const Node *n, Box cur) {
    float m = 0;
    if (n->s.backdrop_blur >= 1) m = ceilf(n->s.backdrop_blur * 2) + 1;    /* the drag's copy: the old margin */
    if (n->own_tf && m < 4) m = 4;
    Box p = n->prev_box;
    if (p.x1 > p.x0 && p.y1 > p.y0) below_damage((Box){ p.x0 - m, p.y0 - m, p.x1 + m, p.y1 + m });
    if (cur.x1 > cur.x0 && cur.y1 > cur.y0) below_damage((Box){ cur.x0 - m, cur.y0 - m, cur.x1 + m, cur.y1 + m });
}

static int view_eq(PaintView a, PaintView b) { return a.x == b.x && a.y == b.y && a.k == b.k && a.dx == b.dx && a.dy == b.dy; }

/* The copy's buffer for this canvas (0: out of memory) */
static int below_alloc(const Canvas *c) {
    if (layer.below && layer.bw == c->w && layer.bh == c->h) return 1;
    free(layer.below);
    gdrag_epoch++;
    layer.below = malloc((size_t)c->w * c->h * 4);
    layer.bw = layer.below ? c->w : 0;
    layer.bh = layer.below ? c->h : 0;
    layer.bdmg_full = 1;
    gdrag_bd = (GdragDirty){ .full = 1 };
    return layer.below != NULL;
}

/* What of the copy has to be painted again, in the canvas's pixels: 0 nothing, 1 the rectangles r
 * (*n of them, at most BELOW_RECTS, apart), 2 all of it. Each one grows for the blurs and transformed
 * images the last build met until none of those reaches into it from outside, so a build of only
 * those rectangles reads nothing outside them: each one is exact on its own. */
#define BELOW_RECTS 4
static int below_stale(const Canvas *c, Rect *r, int *n) {
    *n = 0;
    if (layer.bdmg_full || !view_eq(paint_view, layer.bview)) return 2;
    Rect q[DAMAGE_MAX];
    int k = 0;
    for (int i = 0; i < layer.bdmg.n; i++) {
        Box b = layer.bdmg.r[i];
        Rect e = rect_clamp((Rect){ (int)floorf(VX(b.x0)) - 1, (int)floorf(VY(b.y0)) - 1, (int)ceilf(VX(b.x1)) + 1, (int)ceilf(VY(b.y1)) + 1 }, c->w, c->h);
        if (rect_area(e)) q[k++] = e;
    }
    if (!k) { layer.bdmg.n = 0; return 0; }     /* not on this display */
    if (bl_over) return 2;
    int changed = 1;
    for (int pass = 0; changed && pass < 16; pass++) {
        changed = 0;
        for (int i = 0; i < k; i++)                     /* the reach of a blur or an image */
            for (int j = 0; j < nbl_blur + nbl_tf; j++) {
                Rect e = rect_clamp(j < nbl_blur ? bl_near[j] : bl_tf[j - nbl_blur], c->w, c->h);
                if (rect_area(e) && rect_meets(q[i], e) && !rect_inside(e, q[i])) { q[i] = rect_join(q[i], e); changed = 1; }
            }
        for (int i = 0; i < k; i++)                     /* rectangles that overlap: one */
            for (int j = i + 1; j < k; j++)
                if (rect_meets(q[i], q[j])) { q[i] = rect_join(q[i], q[j]); q[j--] = q[--k]; changed = 1; }
        if (k > BELOW_RECTS) {                          /* too many walks: the two that waste least */
            int bi = 0, bj = 1;
            long best = -1;
            for (int i = 0; i < k; i++)
                for (int j = i + 1; j < k; j++) {
                    long w = rect_area(rect_join(q[i], q[j])) - rect_area(q[i]) - rect_area(q[j]);
                    if (best < 0 || w < best) { best = w; bi = i; bj = j; }
                }
            q[bi] = rect_join(q[bi], q[bj]);
            q[bj] = q[--k];
            changed = 1;
        }
    }
    long area = 0;
    for (int i = 0; i < k; i++) area += rect_area(q[i]);
    if (changed || area * 2 > (long)c->w * c->h) return 2;
    for (int i = 0; i < k; i++) r[i] = q[i];
    *n = k;
    return 1;
}

/* After a build of only r: whether that was exact with what it met now (else it is built whole) */
static int below_part_ok(const Rect *r, int n, int w, int h) {
    if (bl_over) return 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < nbl_blur + nbl_tf; j++) {
            Rect e = rect_clamp(j < nbl_blur ? bl_near[j] : bl_tf[j - nbl_blur], w, h);
            if (rect_area(e) && rect_meets(r[i], e) && !rect_inside(e, r[i])) return 0;
        }
    return 1;
}

/* Paints the copy up to the window, all of it or only the n rectangles r (a walk of the tree each;
 * the first one notes the blurs and images). Its app windows (GPU path) are kept for wl_paint_kept
 * and left out of the frame's list. */
static void below_build(const Canvas *c, Node *root, const Rect *r, int n) {
    int whole = !n, cull = paint_cull;
    paint_cull = 0;                     /* every node noted, the window always reached */
    nbl_blur = nbl_tf = bl_over = 0;
    for (int i = 0; i < (whole ? 1 : n); i++) {
        Canvas bc;
        canvas_init(&bc, layer.below, c->w, c->h, c->w);
        if (!whole) canvas_set_clip(&bc, r[i]);
        canvas_clear(&bc, 0x000000);
        below_collect = !i;
        layer.stop = layer.node;
        layer.stopped = 0;
        wl_paint_save();
        paint_node(&bc, root, 1);
        wl_paint_keep();                /* las ventanas de apps de abajo (camino GPU) */
        wl_paint_restore();
        layer.reached = layer.stopped;
        layer.stop = layer.stopped = 0;
        below_collect = 0;
    }
    if (whole) {
        layer.bsig = layer.osig;
        layer.bview = paint_view;
        bstat.full++;
        gdrag_bd = (GdragDirty){ .full = 1 };
    } else {
        bstat.part++;
        for (int i = 0; i < n; i++) gdrag_dirty(&gdrag_bd, r[i]);
    }
    paint_cull = cull;
    layer.bdmg.n = 0;
    layer.bdmg_full = 0;
    below_renders++;
}

/* Brings the copy up to date: the stale part, or all of it */
static void below_update(const Canvas *c, Node *root) {
    Rect r[BELOW_RECTS];
    int n, st = below_stale(c, r, &n);
    if (!st) return;
    /* the window (or an ancestor) not drawn: a part built now would hold what is above it only in
     * that part, so build it whole, as 001633b did */
    const Node *w = node_get(layer.node);
    for (const Node *a = w; a && st == 1; a = a->parent) if (a->type == NODE_RAW || a->s.display_none) st = 2;
    if (!w) st = 2;
    below_build(c, root, r, st == 2 ? 0 : n);
    if (st == 1 && !below_part_ok(r, n, c->w, c->h)) below_build(c, root, r, 0);
}

/* An ancestor of the window paints its border and restores its rounded corners after its children,
 * the window included. The copy already has that once; a frame that copies it and paints from the
 * window has it twice. 1 if no such pixel of an ancestor lies in d. */
static int below_ancestors_ok(const Node *w, Rect d) {
    const float k = paint_view.k;
    int depth = 0;
    for (const Node *a = w->parent; a; a = a->parent) {
        if (++depth >= SKIP_PATH_MAX) return 0;         /* skip_stamp would walk every node */
        const Style *s = &a->s;
        int plain = node_edges_plain(a);
        float rad = (plain ? s->radius : max4(s->ext->r.rad)) * k;
        int x0 = (int)floorf(VX(a->ax)) - 1, y0 = (int)floorf(VY(a->ay)) - 1;
        int x1 = (int)ceilf(VX(a->ax + a->w)) + 1, y1 = (int)ceilf(VY(a->ay + a->h)) + 1;
        float bw = fmaxf(fmaxf(node_border(a, EDGE_L), node_border(a, EDGE_T)), fmaxf(node_border(a, EDGE_R), node_border(a, EDGE_B)));
        if (bw > 0) {                                   /* the border: four strips along the edges */
            int b = (int)ceilf(bw * k) + 2;
            Rect q[4] = { { x0, y0, x0 + b, y1 }, { x1 - b, y0, x1, y1 }, { x0, y0, x1, y0 + b }, { x0, y1 - b, x1, y1 } };
            for (int i = 0; i < 4; i++) if (rect_meets(q[i], d)) return 0;
        }
        if ((s->overflow_hidden || bw > 0) && rad > 0) {
            /* canvas_corners_save's squares (ceil(r) + 1), where a rounded border curves too */
            int n = (int)ceilf(rad + bw * k) + 2;
            Rect q[4] = { { x0, y0, x0 + n, y0 + n }, { x1 - n, y0, x1, y0 + n }, { x0, y1 - n, x0 + n, y1 }, { x1 - n, y1 - n, x1, y1 } };
            for (int i = 0; i < 4; i++) if (rect_meets(q[i], d)) return 0;
        }
    }
    return 1;
}

/* Whether copying gives what painting everything clipped to d gives (0), or why not */
static int below_exact(Rect d) {
    const Node *w = node_get(layer.node);
    if (!w || !layer.reached) return BR_UNREACHED;
    /* the frame must reach the window and paint it through its layer, as it does painting everything */
    if (w->has_tf) return BR_TRANSFORM;
    float op = 1;
    for (const Node *a = w; a; a = a->parent) if (a->type == NODE_RAW || a->s.display_none) return BR_UNREACHED;
    for (const Node *a = w->parent; a; a = a->parent) op *= a->s.opacity;
    if (op < 0.004f) return BR_UNREACHED;
    if (!below_ancestors_ok(w, d)) return BR_ANCESTOR;
    if (bl_over) return BR_BLUR;
    for (int i = 0; i < nbl_blur; i++) if (rect_meets(bl_blur[i], d)) return BR_BLUR;
    /* an image's rows start at the clip's left edge if it cuts it there */
    for (int i = 0; i < nbl_tf; i++) if (rect_meets(bl_tf[i], d) && (bl_tf[i].x0 > 0 ? bl_tf[i].x0 : 0) < d.x0) return BR_TRANSFORM;
    return 0;
}

/* A frame where 001633b's rule paints everything: the copy instead, if exact and cheaper */
static int below_switch(const Canvas *c, Node *root, int may) {
    Rect d = c->clip;
    if (!paint_below_switch || !may || !rect_area(d) || !below_alloc(c)) return 0;
    Rect r[BELOW_RECTS];
    int n, st = below_stale(c, r, &n);
    long cost = st == 2 ? (long)c->w * c->h : 0;
    for (int i = 0; st == 1 && i < n; i++) cost += rect_area(r[i]);
    if (cost > rect_area(d)) { bstat.refused[BR_COST]++; return 0; }
    int why = below_exact(d);
    if (!why && st) {
        below_build(c, root, r, st == 2 ? 0 : n);
        if (st == 1 && !below_part_ok(r, n, c->w, c->h)) { layer.bdmg_full = 1; why = BR_COST; }
        else why = below_exact(d);
    }
    if (why) { bstat.refused[why]++; return 0; }
    wl_paint_kept();
    layer.switched = 1;
    bstat.switched++;
    return 1;
}

/* may: the canvas was to be cleared to black, as the copy is (a frame that switches must equal one
 * that paints everything) */
static int below_ready(const Canvas *c, Node *root, int may) {
    if (!layer.want || layer.rendering || paint_capture_mode || paint_view.index != layer.view) return 0;
    layer.since++;
    int lg;                         /* 001633b: 0 no copy, 1 its copy as it is, 2 built again */
    if (layer.no_below) lg = 0;
    else if (layer.lg_valid && layer.lg_bw == c->w && layer.lg_bh == c->h) lg = 1;
    else if (layer.lg_has && layer.since < 8) { layer.no_below = 1; lg = 0; }   /* lo de abajo cambia a cada rato */
    else { layer.since = 0; lg = 2; }
    if (!lg) return below_switch(c, root, may);
    if (!below_alloc(c)) { layer.lg_has = layer.lg_valid = 0; return 0; }
    if (lg == 2) {
        layer.lg_has = layer.lg_valid = 1;
        layer.lg_bw = c->w;
        layer.lg_bh = c->h;
    }
    if (lg == 2) below_update(c, root);     /* lg 1: 001633b's copy as it was (outside damage inside the window's boxes waits in bdmg) */
    wl_paint_kept();
    return 1;
}

static void below_copy(Canvas *c) {
    Rect r = c->clip;
    for (int y = r.y0; y < r.y1; y++)
        memcpy(c->px + (size_t)y * c->stride + r.x0, layer.below + (size_t)y * layer.bw + r.x0, (size_t)(r.x1 - r.x0) * 4);
}

/* in_layer: el nodo está dentro de la ventana que se mueve; ahí un nodo que solo se corrió lo
 * mismo que la ventana no invalida la capa (sí hay que repintar la pantalla donde estaba y donde
 * está). Afuera, cualquier cambio invalida lo de abajo. */
/* clip: lo visible según los ancestros con overflow: hidden. Un hijo que se corre adentro de una
 * caja recortada (el mapa del Monitor al moverlo) solo daña lo que se ve, no lo de alrededor. */
static Box box_and(Box a, Box b) {
    Box r = { fmaxf(a.x0, b.x0), fmaxf(a.y0, b.y0), fminf(a.x1, b.x1), fminf(a.y1, b.y1) };
    return r.x1 > r.x0 && r.y1 > r.y0 ? r : (Box){0, 0, 0, 0};
}

static Box box_or(Box a, Box b) {
    if (a.x1 <= a.x0 || a.y1 <= a.y0) return b;
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return a;
    return (Box){ fminf(a.x0, b.x0), fminf(a.y0, b.y0), fmaxf(a.x1, b.x1), fmaxf(a.y1, b.y1) };
}

/* A node inside the dragged window changed or moved inside it: its old box (moved with the window)
 * and its new one go into layer.part, in layer pixels from the window's place now, with a margin
 * for the rounding of both (4 px: a transformed node's image reaches up to 3 px past its box).
 * 0: the layer is painted whole (outside the layer, more than half of it, already invalid). */
static int layer_tree_part(Box cur, Box moved) {
    Node *w = node_get(layer.node);
    int hc = cur.x1 > cur.x0 && cur.y1 > cur.y0, hm = moved.x1 > moved.x0 && moved.y1 > moved.y0;
    /* outside damage mapped through layer.at, which may be stale (a node removed after copies only):
     * until a full render, a node's change repaints the layer whole, as it always did */
    if (!layer.valid || layer.ext_part || !w || (!hc && !hm)) return 0;
    Box u = !hm ? cur : !hc ? moved : (Box){ fminf(cur.x0, moved.x0), fminf(cur.y0, moved.y0), fmaxf(cur.x1, moved.x1), fmaxf(cur.y1, moved.y1) };
    float k = layer.k > 0 ? layer.k : 1, ox = roundf(w->ax + layer.ox), oy = roundf(w->ay + layer.oy);
    Box q = { floorf((u.x0 - ox) * k), floorf((u.y0 - oy) * k), ceilf((u.x1 - ox) * k), ceilf((u.y1 - oy) * k) };
    if (q.x0 < 0 || q.y0 < 0 || q.x1 > layer.w || q.y1 > layer.h) return 0;
    q = (Box){ q.x0 - 4, q.y0 - 4, q.x1 + 4, q.y1 + 4 };
    Box *p = &layer.part;
    if (p->x1 <= p->x0) *p = q;
    else { p->x0 = fminf(p->x0, q.x0); p->y0 = fminf(p->y0, q.y0); p->x1 = fmaxf(p->x1, q.x1); p->y1 = fmaxf(p->y1, q.y1); }
    float aw = fminf(p->x1, (float)layer.w) - fmaxf(p->x0, 0), ah = fminf(p->y1, (float)layer.h) - fmaxf(p->y0, 0);
    if (aw * ah * 2 > (float)layer.w * layer.h) return 0;
    layer.tree_part = 1;
    return 1;
}

/* Paint order around the dragged window (below_order): its ancestors, and for each child of one of
 * them whether it is painted before or after the window. Anything not known is "before". */
enum { ORD_BEFORE, ORD_AFTER, ORD_PATH };
#define ORD_MAX 64
static Node *ord_anc[ORD_MAX];          /* the window, its parent, … the root */
static int ord_n;

static void sig_u64(uint64_t *h, const void *p, size_t len) {
    const unsigned char *b = p;
    for (size_t i = 0; i < len; i++) { *h ^= b[i]; *h *= 1099511628211ull; }
}

/* The window's ancestors and the order's signature: their children (ids and zIndex, which decide the
 * paint order with node_children_ordered). The copy is built again whole when it changed. Returns the
 * root's order. */
static int below_order(Node *root) {
    ord_n = 0;
    if (!layer.want || !root) return ORD_BEFORE;
    uint64_t h = 1469598103934665603ull;
    for (Node *a = node_get(layer.node); a && ord_n < ORD_MAX; a = a->parent) ord_anc[ord_n++] = a;
    if (!ord_n || ord_anc[ord_n - 1] != root) ord_n = 0;
    sig_u64(&h, &ord_n, sizeof ord_n);
    for (int i = 0; i < ord_n; i++) {
        sig_u64(&h, &ord_anc[i]->id, sizeof ord_anc[i]->id);
        if (i) for (const Node *c = ord_anc[i]->first; c; c = c->next) {
            sig_u64(&h, &c->id, sizeof c->id);
            sig_u64(&h, &c->s.z_index, sizeof c->s.z_index);
        }
    }
    layer.osig = h;
    if (h != layer.bsig) layer.bdmg_full = 1;
    return ord_n ? ORD_PATH : ORD_BEFORE;
}

/* GPU drag: the nodes painted after the window that paint something (their box on screen, grown by what a
 * backdrop blur reads around it or a turned image's bilinear edge, logical px). A frame GPU drag composes
 * must have none of them in its damaged box (paint_root_gdrag). */
#define GDRAG_AFTER_MAX 65536                      /* the menu bar and the Dock alone are a few hundred */
static Box *gdrag_after;
static int ngdrag_after, gdrag_after_cap, gdrag_after_over;
static int node_paints(const Node *n) {
    const Style *s = &n->s;
    if (n->type != NODE_VIEW) return 1;             /* text, image, terminal, app window, video */
    if ((s->bg >> 24) || s->has_gradient || (s->shadow_color >> 24) || s->backdrop_blur >= 1 || n->own_tf) return 1;
    if (s->ext && (s->ext->wavy >> 24)) return 1;
    for (int e = EDGE_L; e <= EDGE_B; e++) if (node_border(n, e) > 0) return 1;
    /* rounded and clipping: its corners are saved and restored around its children (paint_node), which
     * changes what is below them even when it paints nothing itself */
    if (s->overflow_hidden && (node_edges_plain(n) ? s->radius : max4(s->ext->r.rad)) > 0) return 1;
    return 0;
}
static void gdrag_note_after(const Node *n, Box cur) {
    if (cur.x1 <= cur.x0 || cur.y1 <= cur.y0 || !node_paints(n)) return;
    if (gdrag_after_over) return;
    float m = 0;
    if (n->s.backdrop_blur >= 1) m = ceilf(n->s.backdrop_blur * 2) + 1;    /* GPU drag: the old margin */
    if (n->has_tf && m < 4) m = 4;
    Box b = { cur.x0 - m, cur.y0 - m, cur.x1 + m, cur.y1 + m };
    if (ngdrag_after) {                /* inside the box noted last (a child in its bar): meets D only if that one does */
        const Box *p = &gdrag_after[ngdrag_after - 1];
        if (b.x0 >= p->x0 && b.y0 >= p->y0 && b.x1 <= p->x1 && b.y1 <= p->y1) return;
    }
    if (ngdrag_after == gdrag_after_cap) {
        int cap = gdrag_after_cap ? gdrag_after_cap * 2 : 256;
        Box *nb = cap <= GDRAG_AFTER_MAX ? realloc(gdrag_after, (size_t)cap * sizeof *nb) : NULL;
        if (!nb) { gdrag_after_over = 1; return; }
        gdrag_after = nb;
        gdrag_after_cap = cap;
    }
    gdrag_after[ngdrag_after++] = b;
}

/* ord: ORD_PATH for the window's ancestors, else whether the node is painted before or after it */
/* ---- Blurred backdrop cache (0.8.8.10) ----
 * A backdrop blur depends only on what is painted below the blurred node. Its blurred pixels (the node's box right
 * after canvas_backdrop_blur, before its own background) are kept per display and reused while nothing below it
 * changed: a clock's hand or a network speed inside a frosted widget, or a line of a translucent Terminal, is then
 * painted alone, without blurring the backdrop again, and without the blur rule (blur_walk) growing the damage to
 * the whole node and its margin, which joined every widget of a desktop into one repaint.
 *   - Kept only when the blur was computed with every pixel it reads painted this pass (the clip holds the node
 *     and the margin it samples), so the copy is what a full repaint gives.
 *   - Dropped when any damage other than the node's own subtree meets the node or its margin (damage_walk, and
 *     the external rectangles of terminals, app windows and videos outside the node), when the node changes or
 *     moves, when the damage was set directly, and at a display change.
 *   - Not used inside transforms, while a window is dragged (its layer) or outside a display's own paint.
 * engine-test test_blur_cache and test_damage_fuzz compare it with full repaints. */
#define BC_MAX 32
#define BC_OWN 4
typedef struct {
    uint64_t id;                    /* the node's serial (ids are reused, serials never) */
    int view, valid;
    float k, vx, vy, vdx, vdy, blur, rad;
    Box box;                        /* the node's logical box when kept */
    int x0, y0, x1, y1;             /* the physical pixels kept */
    uint32_t *px;
    size_t cap;
    unsigned used;
    Box own[BC_OWN]; int nown;      /* this walk: its terminals, app windows and videos (their own damage) */
} BlurCache;
static BlurCache bcache[BC_MAX];
static unsigned bc_clock;
int paint_blur_cache_on;            /* main.c: 1 while a display's scene is painted (paint_out) */
PaintViewBox paint_views[PAINT_VIEWS_MAX];
int paint_nviews;

static int bc_meets(Box a, Box b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }
static int bc_inside(Box in, Box out) { return in.x0 >= out.x0 && in.y0 >= out.y0 && in.x1 <= out.x1 && in.y1 <= out.y1; }
static Box bc_near(Box b, float blur) {
    float m = blur_reach(blur);
    return (Box){ floorf(b.x0 - m), floorf(b.y0 - m), ceilf(b.x1 + m), ceilf(b.y1 + m) };
}
void paint_blur_cache_reset(void) {
    for (int i = 0; i < BC_MAX; i++) { free(bcache[i].px); bcache[i] = (BlurCache){ 0 }; }
}
static void bc_drop_all(void) { for (int i = 0; i < BC_MAX; i++) bcache[i].valid = 0; }
/* a damage box b from node `from` (0: from outside the tree); anc: from's ancestors, nanc of them */
static void bc_damage(Box b, uint64_t from, const uint64_t *anc, int nanc) {
    for (int i = 0; i < BC_MAX; i++) {
        BlurCache *e = &bcache[i];
        if (!e->valid || !bc_meets(bc_near(e->box, e->blur), b)) continue;
        int mine = 0;
        if (from && from != e->id) for (int a = 0; a < nanc; a++) if (anc[a] == e->id) { mine = 1; break; }
        if (!mine) e->valid = 0;
    }
}
static BlurCache *bc_get(uint64_t id, int view) {
    for (int i = 0; i < BC_MAX; i++) if (bcache[i].px && bcache[i].id == id && bcache[i].view == view) return &bcache[i];
    return NULL;
}
static int bc_usable(void) { return paint_blur_cache_on && !layer.want && !tf_nest && !paint_capture_mode; }
static int bc_geom(const BlurCache *e, const Node *n, float k, float vx, float vy, float vdx, float vdy) {
    return e->valid && e->k == k && e->vx == vx && e->vy == vy && e->vdx == vdx && e->vdy == vdy && e->blur == n->s.backdrop_blur &&
           e->rad == n->s.radius && e->box.x0 == n->prev_box.x0 && e->box.y0 == n->prev_box.y0 && e->box.x1 == n->prev_box.x1 &&
           e->box.y1 == n->prev_box.y1;
}
/* the damage pass: may the blur rule leave this node alone? Every display that shows it holds it */
static int blur_cached(const Node *n) {
    if (!paint_multi_damage || layer.want || n->has_tf || n->own_tf || paint_nviews <= 0) return 0;
    Box near = bc_near(n->prev_box, n->s.backdrop_blur);
    int seen = 0;
    for (int v = 0; v < paint_nviews; v++) {
        const PaintViewBox *pv = &paint_views[v];
        if (!bc_meets(pv->b, near)) continue;
        const BlurCache *e = bc_get(n->serial, pv->index);
        if (!e || !bc_geom(e, n, pv->k, pv->x, pv->y, pv->dx, pv->dy)) return 0;
        seen = 1;
    }
    return seen;
}
static int blur_from_cache(Canvas *c, const Node *n) {
    if (!bc_usable() || n->has_tf || n->own_tf) return 0;
    BlurCache *e = bc_get(n->serial, paint_view.index);
    if (!e || !bc_geom(e, n, paint_view.k, paint_view.x, paint_view.y, paint_view.dx, paint_view.dy)) return 0;
    int x0 = e->x0 > c->clip.x0 ? e->x0 : c->clip.x0, y0 = e->y0 > c->clip.y0 ? e->y0 : c->clip.y0;
    int x1 = e->x1 < c->clip.x1 ? e->x1 : c->clip.x1, y1 = e->y1 < c->clip.y1 ? e->y1 : c->clip.y1;
    int ew = e->x1 - e->x0;
    e->used = ++bc_clock;
    if (x1 <= x0 || y1 <= y0) return 1;     /* this part of the repaint doesn't reach it */
    for (int y = y0; y < y1; y++)
        memcpy(c->px + (size_t)y * c->stride + x0, e->px + (size_t)(y - e->y0) * ew + (x0 - e->x0), (size_t)(x1 - x0) * 4);
    e->used = ++bc_clock;
    return 1;
}
static void blur_to_cache(Canvas *c, const Node *n, float x, float y, float w, float h, int radius) {
    if (!bc_usable() || n->has_tf || n->own_tf || radius < 1) return;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w;
    if (y1 > c->h) y1 = c->h;
    if (x1 <= x0 || y1 <= y0) return;
    /* every pixel canvas_backdrop_blur read was painted in this pass */
    int m = (int)reach_dev(radius);
    int nx0 = x0 - m < 0 ? 0 : x0 - m, ny0 = y0 - m < 0 ? 0 : y0 - m;
    int nx1 = x1 + m > c->w ? c->w : x1 + m, ny1 = y1 + m > c->h ? c->h : y1 + m;
    if (nx0 < c->clip.x0 || ny0 < c->clip.y0 || nx1 > c->clip.x1 || ny1 > c->clip.y1) return;
    size_t need = (size_t)(x1 - x0) * (y1 - y0);
    if (need > (size_t)4096 * 2160) return;
    BlurCache *e = bc_get(n->serial, paint_view.index);
    if (!e) {
        int pick = 0;
        for (int i = 0; i < BC_MAX; i++) {
            if (!bcache[i].px) { pick = i; break; }
            if (bcache[i].used < bcache[pick].used) pick = i;
        }
        e = &bcache[pick];
        e->id = n->serial;
        e->view = paint_view.index;
    }
    if (e->cap < need) {
        uint32_t *p = realloc(e->px, need * 4);
        if (!p) { e->valid = 0; return; }
        e->px = p;
        e->cap = need;
    }
    for (int yy = y0; yy < y1; yy++) memcpy(e->px + (size_t)(yy - y0) * (x1 - x0), c->px + (size_t)yy * c->stride + x0, (size_t)(x1 - x0) * 4);
    e->x0 = x0; e->y0 = y0; e->x1 = x1; e->y1 = y1;
    e->k = paint_view.k; e->vx = paint_view.x; e->vy = paint_view.y; e->vdx = paint_view.dx; e->vdy = paint_view.dy;
    e->blur = n->s.backdrop_blur;
    e->rad = n->s.radius;
    e->box = n->prev_box;
    e->valid = 1;
    e->used = ++bc_clock;
}

/* damage_walk's ancestors (the cache keeps a blurred node through its own subtree's changes) and the node whose
 * damage it is adding: every damage_add of the walk (a node's boxes, a transformed subtree's raster area) goes
 * through bc_hook */
#define DW_ANC 512
static uint64_t dw_anc[DW_ANC];
static int dw_nanc;
static uint64_t dw_cur;

/* Paint order (0.8.8.10). A change painted above a blurred node is not in what it blurs, so it keeps its cache:
 * the Workspaces widgets sit 16 px apart, inside each other's sampling margin, and a ring changing every 3 s in one
 * card used to blur the next one again, which grew the damage over the next, and so on over the whole column.
 * Paint order is each parent's children in tree order, stable by zIndex (node.c); two nodes compare at the children
 * of their deepest common ancestor. Each damage of the walk is kept with the path to its node (serial, zIndex, place
 * among its siblings), each kept blur notes its own path when the walk passes it, and after the walk a damage near a
 * blur invalidates it unless it comes from inside it or from above it. Anything unsure invalidates, as before: a path
 * deeper than BC_DEPTH, more than BC_EVENTS damages, a blur the walk didn't reach, or a child of the common ancestor
 * whose style changed (a zIndex) or whose place among its siblings changed this frame. */
#define BC_DEPTH 48
#define BC_EVENTS 256
typedef struct { uint64_t s; float z; uint32_t ix; uint8_t moved; } BcStep;
typedef struct { Box b; int depth; BcStep p[BC_DEPTH]; } BcEvent;
static BcStep dw_path[DW_ANC], dw_me;
static uint32_t dw_next_ix;
static BcEvent bc_ev[BC_EVENTS];
static int bc_nev;
static unsigned bc_walk;
typedef struct { unsigned walk; int depth; BcStep p[BC_DEPTH]; } BcPath;
static BcPath bc_path[BC_MAX];                  /* parallel to bcache: each kept blur's path this walk */

static void bc_hook(Box b) {
    int nanc = dw_nanc < DW_ANC ? dw_nanc : DW_ANC;
    if (nanc + 1 > BC_DEPTH || dw_nanc > DW_ANC || bc_nev >= BC_EVENTS) { bc_damage(b, dw_cur, dw_anc, nanc); return; }
    BcEvent *e = &bc_ev[bc_nev++];
    e->b = b;
    e->depth = nanc + 1;
    memcpy(e->p, dw_path, (size_t)nanc * sizeof *e->p);
    e->p[nanc] = dw_me;
}

/* after the walk: what each damage does to the kept blurs near it */
static void bc_settle(void) {
    for (int v = 0; v < bc_nev; v++) {
        const BcEvent *ev = &bc_ev[v];
        for (int i = 0; i < BC_MAX; i++) {
            BlurCache *e = &bcache[i];
            if (!e->valid || !bc_meets(bc_near(e->box, e->blur), ev->b)) continue;
            const BcPath *bp = &bc_path[i];
            if (bp->walk != bc_walk || bp->depth <= 0) { e->valid = 0; continue; }
            int l = 0, m = ev->depth < bp->depth ? ev->depth : bp->depth;
            while (l < m && ev->p[l].s == bp->p[l].s) l++;
            if (l == bp->depth) {                   /* the blurred node itself (invalid) or inside it (its own) */
                if (ev->depth == bp->depth) e->valid = 0;
                continue;
            }
            if (l == ev->depth || l == 0) { e->valid = 0; continue; }   /* an ancestor of it: below */
            const BcStep *x = &ev->p[l], *y = &bp->p[l];
            int above = !x->moved && !y->moved && (x->z > y->z || (x->z == y->z && x->ix > y->ix));
            if (!above) e->valid = 0;
        }
    }
    bc_nev = 0;
}

static void damage_walk(Node *n, int parent_dirty, int visible, int in_layer, Box clip, int ord) {
    if (n->type == NODE_RAW) {
        if (walk_sig && visible) sig_mix(walk_sig, &n->gen, sizeof n->gen);   /* the text, for a cached raster */
        n->paint_dirty = 0;
        return;
    }
    int vis = visible && !n->s.display_none;
    int dirty = parent_dirty || n->paint_dirty;
    Box full = vis ? screen_box(n) : (Box){0, 0, 0, 0};
    Box cur = vis ? box_and(full, clip) : (Box){0, 0, 0, 0};
    dw_cur = n->serial;
    /* its step in paint order (bc_settle): a style change (a zIndex) or a new place among its siblings is unsure */
    uint32_t my_ix = dw_next_ix;
    BcStep me = { n->serial, n->s.z_index, my_ix, (uint8_t)(n->paint_dirty || n->walk_ix != my_ix || n->prev_box.x1 <= n->prev_box.x0) };
    n->walk_ix = my_ix;
    dw_me = me;
    if (vis && n->s.backdrop_blur >= 1)
        for (int i = 0; i < BC_MAX; i++) {
            if (!bcache[i].px || bcache[i].id != n->serial) continue;
            BcPath *bp = &bc_path[i];
            bp->walk = bc_walk;
            bp->depth = dw_nanc + 1 <= BC_DEPTH && dw_nanc <= DW_ANC ? dw_nanc + 1 : -1;
            if (bp->depth > 0) { memcpy(bp->p, dw_path, (size_t)dw_nanc * sizeof *bp->p); bp->p[dw_nanc] = me; }
        }
    TfSig *outer_sig = walk_sig, sig;
    if (walk_sig && vis) {
        sig_node(walk_sig, n, 0);
        if (n->paint_dirty) walk_sig->dirty = 1;
        /* as tf_bounds */
        if (n->s.backdrop_blur >= 1 || n->type == NODE_TERM || n->type == NODE_SURFACE || n->type == NODE_WAVE) walk_sig->live |= 1;
        if (n->type == NODE_MEDIA) walk_sig->live |= 2;
        walk_sig->area = box_or(walk_sig->area, cur);
    }
    if (vis && n->own_tf) {
        sig = (TfSig){ 1469598103934665603ull, 0, 0, cur };
        sig_node(&sig, n, 1);
        walk_sig = &sig;
    }
    if (layer.want && n->id == layer.node) {
        in_layer = 1;
        layer.gdx = cur.x0 - n->prev_box.x0;
        layer.gdy = cur.y0 - n->prev_box.y0;
    }
    if (in_layer && vis) layer_note_exact(n, dirty);
    if (ord == ORD_AFTER && vis) gdrag_note_after(n, cur);
    /* GitHub #296: a node wider than its clip that moved inside it (the editor's long lines scrolled sideways) has the
     * same clipped box as before; its content moved, so what it showed is damaged too, unless it is out of sight */
    int shifted = cur.x1 > cur.x0 && cur.y1 > cur.y0 && !box_eq(full, n->prev_full);
    if (dirty || shifted || !box_eq(cur, n->prev_box)) {
        damage_add(n->prev_box);
        damage_add(cur);
        Box moved = { n->prev_box.x0 + layer.gdx, n->prev_box.y0 + layer.gdy, n->prev_box.x1 + layer.gdx, n->prev_box.y1 + layer.gdy };
        /* the window itself (its style, its size): the whole layer; a node inside: its part */
        if (in_layer && (dirty || !box_eq(cur, moved)) && (n->id == layer.node || !layer_tree_part(cur, moved))) layer.valid = 0;
        if (!in_layer) {
            layer.lg_valid = 0;
            if (layer.want && ord != ORD_AFTER) below_damage_node(n, cur);  /* in the copy of what is below */
        }
    }
    n->prev_box = cur;
    n->prev_full = full;
    n->paint_dirty = 0;
    Box inner = clip;
    if (n->s.overflow_hidden) {
        Box own_box = { floorf(n->ax), floorf(n->ay), ceilf(n->ax + n->w), ceilf(n->ay + n->h) };
        if (n->has_tf) {
            Box t = affine_box(n->tf->world, own_box);
            own_box = (Box){ floorf(t.x0) - 1, floorf(t.y0) - 1, ceilf(t.x1) + 1, ceilf(t.y1) + 1 };
        }
        inner = box_and(clip, own_box);
    }
    /* an ancestor's children: after the one on the way to the window in paint order (stable by zIndex) */
    const Node *p = NULL;
    if (ord == ORD_PATH && !in_layer)
        for (int i = 1; i < ord_n; i++) if (ord_anc[i] == n) { p = ord_anc[i - 1]; break; }
    int seen = 0;
    /* a terminal, an app window, a video or a sound wave inside a kept blur: its own changes (outside damage) are the node's */
    if (vis && (n->type == NODE_TERM || n->type == NODE_SURFACE || n->type == NODE_MEDIA || n->type == NODE_WAVE))
        for (int a = 0; a < dw_nanc && a < DW_ANC; a++)
            for (int i = 0; i < BC_MAX; i++) {
                BlurCache *e = &bcache[i];
                if (!e->valid || e->id != dw_anc[a]) continue;
                if (e->nown < BC_OWN) e->own[e->nown++] = cur;
                else e->nown = BC_OWN + 1;          /* too many: none of them counts */
            }
    if (dw_nanc < DW_ANC) { dw_anc[dw_nanc] = n->serial; dw_path[dw_nanc] = me; }
    dw_nanc++;
    uint32_t cix = 0;
    for (Node *c = n->first; c; c = c->next) {
        dw_next_ix = cix++;
        int co = ord;
        if (ord == ORD_PATH) {
            if (!p) co = ORD_BEFORE;
            else if (c == p) seen = 1;
            else co = c->s.z_index > p->s.z_index || (c->s.z_index == p->s.z_index && seen) ? ORD_AFTER : ORD_BEFORE;
        }
        damage_walk(c, dirty, vis, in_layer, inner, co);
    }
    dw_nanc--;
    dw_cur = n->serial;
    dw_me = me;
    if (walk_sig == &sig) {
        tf_check(n, &sig);
        /* The raster's kind changed (a blur, a terminal or an app window came into the subtree or
         * left it): it is now drawn at another resolution, or untransformed, so every pixel of the
         * subtree changes, not only the node that came or went (0.8.6, engine-test
         * test_damage_fuzz: a blurred node moved into a scaled, unclipped subtree changed the
         * text next to it, outside the damage). */
        if (n->tf->live_known && n->tf->live != sig.live) damage_add(sig.area);
        n->tf->live = (uint8_t)sig.live;
        n->tf->live_known = 1;
        walk_sig = outer_sig;
        /* a transformed subtree inside another one: the outer raster holds the inner one's pixels,
         * so whatever changes the inner raster changes the outer one (before 0.8.6 only the inner
         * node's own box reached the outer signature, and the outer raster stayed cached with old
         * content of the inner subtree; engine-test test_damage_fuzz with nested transforms) */
        if (walk_sig) {
            sig_mix(walk_sig, &sig.h, sizeof sig.h);
            walk_sig->dirty |= sig.dirty;
            walk_sig->live |= sig.live;
            walk_sig->area = box_or(walk_sig->area, sig.area);
        }
    }
}

static int box_inside(Box a, Box b) { return a.x0 >= b.x0 && a.y0 >= b.y0 && a.x1 <= b.x1 && a.y1 <= b.y1; }
static int box_meets(Box a, Box b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }

/* A backdrop blur reads the canvas around its box (canvas_backdrop_blur samples a margin of twice
 * the radius), and outside the region being repainted the canvas still holds the last frame, with
 * this node's own tint already on it. Blurring that in made the repainted part lighter: the band
 * left in the menu bar where a menu or the Control Center had just closed (0.8.1, docs/LAYERS.md).
 * So a damage that touches a blurred node, or the margin it samples, repaints the whole node: what
 * it blurs is then this frame's, as in a full repaint. Same on the GPU path (same CPU canvas).
 * (0.8.6) The margin is repainted too: outside the region the canvas holds the last frame's final
 * pixels, with whatever is painted above the blurred node (a sibling's shadow, a menu) already in
 * it, while a full repaint blurs only what lies below it. The node's edges took those in, and the
 * difference stayed until the next full repaint (engine-test test_damage_fuzz). */
static Box blur_near(const Node *n) {
    Box b = n->prev_box;
    /* while a window is dragged its copy of what is below has the old, wider margin (drag_golden_*.txt pins those
     * frames); at rest, what the blur really reads */
    float m = layer.want ? ceilf(n->s.backdrop_blur * 2) + 1 : blur_reach(n->s.backdrop_blur);
    Box near = { floorf(b.x0 - m), floorf(b.y0 - m), ceilf(b.x1 + m), ceilf(b.y1 + m) };
    if (ui.width > 0 && ui.height > 0) {        /* the canvas ends there: so does what it samples */
        near.x0 = fmaxf(near.x0, 0); near.y0 = fmaxf(near.y0, 0);
        near.x1 = fminf(near.x1, ui.width); near.y1 = fminf(near.y1, ui.height);
    }
    return near;
}

/* (0.8.6) A blurred node that an opaque node painted after it covers whole (a translucent Terminal
 * behind Monitor's window) shows nothing of its blur: wherever a repaint cuts through it, the
 * opaque node paints over the result. The rule above is left out for it; otherwise every change
 * near it, such as Monitor's moving dots over the hidden Terminal, repainted it and its margin
 * (45 % of a 1280x800 screen per frame on VM 116, in one box even with several rectangles on,
 * instead of a few small rectangles; docs/MONITOR.md). Same test as cover_walk below (opaque
 * background, opacity 1 down the tree, no transform, away from rounded corners, clipped by its
 * ancestors), in paint order: only a cover met after the node counts. Without a dragged window only,
 * as the opaque-cover skip; on the GPU path too since 0.8.9.6.2 (engine-test test_hidden_blur_damage,
 * test_gpu_cover). */
typedef struct { int target, seen, covered; Box d; } HideWalk;

static void hide_walk(Node *n, Box clip, HideWalk *h) {
    const Style *s = &n->s;
    if (h->covered || n->type == NODE_RAW || s->display_none || n->own_tf) return;
    if (n->id == h->target) h->seen = 1;
    if (s->opacity < 0.999f) return;
    Box box = box_and((Box){ n->ax, n->ay, n->ax + n->w, n->ay + n->h }, clip);
    if (h->seen && n->id != h->target && (s->bg >> 24) == 0xff && !s->has_gradient && s->backdrop_blur < 1) {
        float k = s->radius * 0.3f;
        if (box_inside(h->d, (Box){ box.x0 + k, box.y0 + k, box.x1 - k, box.y1 - k })) { h->covered = 1; return; }
    }
    if (n->type == NODE_TEXT) return;
    /* a node clipping its children that doesn't hold the box: none of them covers it (and the
     * target is not inside, or only partly seen: then it isn't counted as hidden) */
    if (s->overflow_hidden && !box_inside(h->d, box)) return;
    Box inner = s->overflow_hidden ? box : clip;
    float rr = node_edges_plain(n) ? s->radius : max4(s->ext->r.rad);
    if (s->overflow_hidden && rr > 0) inner = (Box){ inner.x0 + rr, inner.y0 + rr, inner.x1 - rr, inner.y1 - rr };
    Node *kids[MAX_KIDS];
    int k = node_children_ordered(n, kids, MAX_KIDS);
    for (int i = 0; i < k && !h->covered; i++) hide_walk(kids[i], inner, h);
}

static int blur_hidden(Node *n) {
    if (layer.want || !ui.root || n->has_tf) return 0;
    Box b = n->prev_box;
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return 0;
    HideWalk h = { n->id, 0, 0, { floorf(b.x0), floorf(b.y0), ceilf(b.x1), ceilf(b.y1) } };
    hide_walk(ui.root, (Box){ -1e9f, -1e9f, 1e9f, 1e9f }, &h);
    return h.covered;
}

static void blur_walk(Node *n, int *grew) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    Box b = n->prev_box;
    if (n->s.backdrop_blur >= 1 && b.x1 > b.x0 && b.y1 > b.y0) {
        Box near = blur_near(n);
        if (box_meets(ui.damage, near) && !box_inside(near, ui.damage) && !blur_hidden(n) && !blur_cached(n)) { damage_add(near); *grew = 1; }
    }
    for (Node *c = n->first; c; c = c->next) blur_walk(c, grew);
}

/* ---- Several damaged rectangles (0.8.2) ----
 * damage_add keeps, besides the box around everything (ui.damage), the changes as a short list of
 * rectangles (ui.dlist). When the changes are small and far apart, the Monitor's moving dots on a
 * world map, each one is repainted on its own: the box around them was most of the map (0.3 % of a
 * core per frame per second, docs/MONITOR.md). Every rectangle is a complete repaint of its pixels
 * (clear, paint the tree clipped to it), so the result is the same as with the one box.
 *   - Two rectangles whose union wastes less than DAMAGE_PASS_PX are joined (each one is a walk of
 *     the tree), and when they cover most of their box it is one box again.
 *   - Blurred surfaces (backdropFilter) read the canvas around them. The 0.8.1 rule stays: a
 *     rectangle that touches a blurred node or the margin its blur samples grows to the whole node,
 *     and every rectangle that touches that margin joins it, so the margin is either repainted in
 *     the same pass or not repainted this frame at all (then it still holds what it showed).
 *   - Only on the CPU path and without a window being dragged (its layer and the GPU's window list
 *     are built for one paint_root per frame); otherwise one box, as before. */
/* Off by default since the 0.8.2 release: once, out of five tries during the 0.8.2 integration
 * test, a window minimized over Monitor's animated map left a grey rectangle until it came back,
 * and the cause was not found (engine-test test_minimize_damage, a full-repaint comparison of that
 * scene, passes). Correctness first: one box, exactly as in 0.8.1, unless lord-server runs with
 * LORD_DAMAGE=multi (main.c). The clipped-subtree skip (paint_cull) and the copy of only the
 * painted rectangles (present_cpu) follow the same switch.
 * (0.8.6) engine-test test_damage_pipeline (that scene through a copy of main.c's whole
 * bookkeeping: pending flips, both KMS buffers, the cursor) and test_damage_fuzz (random trees)
 * found and fixed here: a parent's border lost where an opaque child started a partial repaint,
 * cached rasters kept after changes made while hidden or unscaled or inside a nested transform, a
 * raster grid that moved with the subtree's extent, a raster changing kind outside the damage,
 * blurs taking in what is painted above them from outside the repainted area, and several frames'
 * rectangles cutting through a blurred node (paint_damage_settle). Each one could leave a stale
 * area until something repainted it, with one box or several; which one the 0.8.2 report was is
 * not proven. The 0.8.2 scene was tried again on VM 116 (docs/MONITOR.md) with both modes and no
 * stale area appeared, before or after these fixes: the report is still not reproduced, so the
 * switch stays off. */
int paint_multi_damage = 1;
static Box drects[DAMAGE_MAX];
static int ndrects;

#ifndef DAMAGE_PASS_PX
#define DAMAGE_PASS_PX 1024.0f          /* about what one more pass costs, in pixels (measured, docs/MONITOR.md) */
#endif
#define DAMAGE_COVER   0.7f             /* rectangles covering this much of their box: one box */
#define BLUR_MAX 48

static Box dl_bbox(const DamageList *l) {
    Box b = l->n ? l->r[0] : (Box){ 0, 0, 0, 0 };
    for (int i = 1; i < l->n; i++)
        b = (Box){ fminf(b.x0, l->r[i].x0), fminf(b.y0, l->r[i].y0), fmaxf(b.x1, l->r[i].x1), fmaxf(b.y1, l->r[i].y1) };
    return b;
}

static void blur_collect(Node *n, Box *bb, int *k) {
    if (n->type == NODE_RAW || n->s.display_none) return;
    Box b = n->prev_box;
    if (n->s.backdrop_blur >= 1 && b.x1 > b.x0 && b.y1 > b.y0 && !blur_hidden(n) && !blur_cached(n)) {
        if (*k < BLUR_MAX) bb[*k] = blur_near(n);   /* the node and the margin it samples, as blur_walk */
        (*k)++;
    }
    for (Node *c = n->first; c; c = c->next) blur_collect(c, bb, k);
}

/* The blur rule on a list of rectangles: every rectangle that touches a blurred node's margin joins
 * the rectangle holding that node and its whole margin. 1 if it did not settle in 8 passes. */
static int blur_rule(DamageList *l, const Box *bb, int nb) {
    int changed = 1;
    for (int pass = 0; changed && pass < 8; pass++) {
        changed = 0;
        for (int k = 0; k < nb; k++) {
            Box near = bb[k];
            int hits = 0, inside = 0;
            Box u = near;
            for (int i = 0; i < l->n; i++) {
                if (!box_meets(l->r[i], near)) continue;
                hits++;
                if (box_inside(near, l->r[i])) inside = 1;
                u = (Box){ fminf(u.x0, l->r[i].x0), fminf(u.y0, l->r[i].y0), fmaxf(u.x1, l->r[i].x1), fmaxf(u.y1, l->r[i].y1) };
            }
            if (!hits || (hits == 1 && inside)) continue;
            for (int i = 0; i < l->n; i++) if (box_meets(l->r[i], near)) l->r[i--] = l->r[--l->n];
            dlist_add(l, (Box){ floorf(u.x0), floorf(u.y0), ceilf(u.x1), ceilf(u.y1) });
            changed = 1;
        }
    }
    return changed;
}

/* Damage gathered over several frames (main.c: a display whose page flip was pending keeps adding
 * each frame's rectangles to its list, and dlist_add joins the ones that overlap): each frame's
 * rectangles kept the blur rule, but a join of two of them, or a rectangle of an older frame after
 * a blurred node moved, can cut through a blurred node, whose blur then depends on where the cut
 * falls (0.8.6, engine-test test_damage_pipeline/test_damage_fuzz). The rule again, on the tree as
 * it is painted now; if it doesn't settle, one box grown to every margin it touches. */
void paint_damage_settle(DamageList *l) {
    if (!ui.root || l->n < 1) return;
    Box bb[BLUR_MAX];
    int nb = 0;
    blur_collect(ui.root, bb, &nb);
    if (!nb) return;
    if (nb <= BLUR_MAX && !blur_rule(l, bb, nb)) return;
    Box all = dl_bbox(l);
    if (nb > BLUR_MAX) nb = BLUR_MAX;          /* (more than 48 blurred nodes: the first ones) */
    for (int pass = 0, grew = 1; grew && pass < 8; pass++) {
        grew = 0;
        for (int k = 0; k < nb; k++)
            if (box_meets(all, bb[k]) && !box_inside(bb[k], all)) { all = box_or(all, bb[k]); grew = 1; }
    }
    l->n = 0;
    dlist_add(l, (Box){ floorf(all.x0), floorf(all.y0), ceilf(all.x1), ceilf(all.y1) });
}

/* The list for this frame, or 0 if it has to be one box. */
static int multi_rects(Node *root) {
    if (!paint_multi_damage || layer.want || !root) return 0;
    Box *d = &ui.damage;
    if (d->x0 != ui.dlast.x0 || d->y0 != ui.dlast.y0 || d->x1 != ui.dlast.x1 || d->y1 != ui.dlast.y1) return 0;   /* set directly */
    if (ui.dlist.n < 2) return 0;
    DamageList l = { .n = 0 };
    for (int i = 0; i < ui.dlist.n; i++) {
        Box b = ui.dlist.r[i];
        dlist_add(&l, (Box){ floorf(b.x0), floorf(b.y0), ceilf(b.x1), ceilf(b.y1) });
    }
    /* join what is cheaper to paint together */
    while (l.n > 1) {
        int bi = -1, bj = -1;
        float best = DAMAGE_PASS_PX;
        for (int i = 0; i < l.n; i++)
            for (int j = i + 1; j < l.n; j++) {
                Box u = { fminf(l.r[i].x0, l.r[j].x0), fminf(l.r[i].y0, l.r[j].y0), fmaxf(l.r[i].x1, l.r[j].x1), fmaxf(l.r[i].y1, l.r[j].y1) };
                float w = box_area(u) - box_area(l.r[i]) - box_area(l.r[j]);
                if (w < best) { best = w; bi = i; bj = j; }
            }
        if (bi < 0) break;
        Box u = { fminf(l.r[bi].x0, l.r[bj].x0), fminf(l.r[bi].y0, l.r[bj].y0), fmaxf(l.r[bi].x1, l.r[bj].x1), fmaxf(l.r[bi].y1, l.r[bj].y1) };
        l.r[bj] = l.r[--l.n];
        l.r[bi] = l.r[--l.n];
        dlist_add(&l, u);
    }
    /* blurred surfaces: see above */
    Box bb[BLUR_MAX];
    int nb = 0;
    blur_collect(root, bb, &nb);
    if (nb > BLUR_MAX) return 0;
    int changed = blur_rule(&l, bb, nb);
    if (changed || l.n < 2) return 0;
    Box all = dl_bbox(&l);
    float sum = 0;
    for (int i = 0; i < l.n; i++) sum += box_area(l.r[i]);
    if (sum >= DAMAGE_COVER * box_area(all)) return 0;
    for (int i = 0; i < l.n; i++) drects[i] = l.r[i];
    ndrects = l.n;
    *d = all;
    ui.dlast = all;
    return 1;
}

int paint_damage_rects(Box *out, int max) {
    int n = ndrects < max ? ndrects : max;
    for (int i = 0; i < n; i++) out[i] = drects[i];
    return n;
}

int paint_damage(Node *root) {
    /* lo que llegó de afuera desde el cuadro anterior (terminal, apps Linux, video): si toca la
     * ventana, se vuelve a pintar su capa; si cae afuera, lo de abajo */
    Box ext = ui.damage;
    if (!layer.tree_part) layer.inexact = 0;        /* layer_note_exact, for the part still to paint */
    if (layer.want && ext.x1 > ext.x0 && ext.y1 > ext.y0) {
        Node *n = node_get(layer.node);
        Box now = n ? n->prev_box : layer.at;
        if (box_inside(ext, layer.at)) {        /* adentro, donde se pintó: solo esa parte */
            float k = layer.k > 0 ? layer.k : 1, e = k != 1 ? 1 : 0;      /* layer coordinates are physical */
            Box q = { floorf((ext.x0 - layer.at.x0) * k) - e, floorf((ext.y0 - layer.at.y0) * k) - e,
                      ceilf((ext.x1 - layer.at.x0) * k) + e, ceilf((ext.y1 - layer.at.y0) * k) + e };
            Box *p = &layer.part;
            if (p->x1 <= p->x0) *p = q;
            else { p->x0 = fminf(p->x0, q.x0); p->y0 = fminf(p->y0, q.y0); p->x1 = fmaxf(p->x1, q.x1); p->y1 = fmaxf(p->y1, q.y1); }
            layer.ext_part = 1;
        } else if (box_meets(ext, layer.at) || box_meets(ext, now)) layer.valid = 0;
        if (!box_inside(ext, layer.at) && !box_inside(ext, now)) layer.lg_valid = 0;
        /* the copy: noted always, but rebuilt only when the old rule rebuilds it (below_ready), so
         * damage inside the window's boxes keeps 001633b's copy until then, as it did */
        below_damage(ext);
    }
    int ord = below_order(root);
    ngdrag_after = gdrag_after_over = 0;
    /* the blurred backdrop cache: what came from outside the tree (terminals, app windows, videos) and a damage set
     * directly, before the walk adds the nodes' own */
    int bc_some = ext.x1 > ext.x0 && ext.y1 > ext.y0;
    int bc_direct = bc_some && (ext.x0 != ui.dlast.x0 || ext.y0 != ui.dlast.y0 || ext.x1 != ui.dlast.x1 || ext.y1 != ui.dlast.y1);
    DamageList bc_ext = { .n = 0 };
    if (bc_some && !bc_direct) bc_ext = ui.dlist;
    if (layer.want || bc_direct) bc_drop_all();
    for (int i = 0; i < BC_MAX; i++) bcache[i].nown = 0;
    dw_nanc = 0;
    dw_next_ix = 0;
    bc_nev = 0;
    bc_walk++;
    damage_hook = bc_hook;
    if (root) damage_walk(root, 0, 1, 0, (Box){ -1e9f, -1e9f, 1e9f, 1e9f }, ord);
    damage_hook = NULL;
    bc_settle();
    for (int r = 0; r < bc_ext.n; r++)
        for (int i = 0; i < BC_MAX; i++) {
            BlurCache *e = &bcache[i];
            if (!e->valid || !bc_meets(bc_near(e->box, e->blur), bc_ext.r[r])) continue;
            int own = 0;
            for (int k = 0; k < e->nown && e->nown <= BC_OWN; k++) if (bc_inside(bc_ext.r[r], e->own[k])) { own = 1; break; }
            if (!own) e->valid = 0;
        }
    ndrects = 0;
    if (multi_rects(root)) return 1;
    /* the damage is one box: growing it for a blurred node can reach another one (the bar and a menu) */
    for (int pass = 0, grew = 1; root && grew && pass < 4 && ui.damage.x1 > ui.damage.x0; pass++) { grew = 0; blur_walk(root, &grew); }
    /* esa parte, donde está ahora la ventana; not with a node's change, where the whole layer used to be
     * painted again and nodes' own boxes are the damage */
    if (layer.want && layer.valid && !layer.tree_part && layer.part.x1 > layer.part.x0) {
        Node *n = node_get(layer.node);
        if (n) {
            float x0 = roundf(n->ax + layer.ox), y0 = roundf(n->ay + layer.oy), k = layer.k > 0 ? layer.k : 1;
            damage_add((Box){ floorf(x0 + layer.part.x0 / k), floorf(y0 + layer.part.y0 / k), ceilf(x0 + layer.part.x1 / k), ceilf(y0 + layer.part.y1 / k) });
        }
    }
    Box *d = &ui.damage;
    if (d->x1 > d->x0 && d->y1 > d->y0) { drects[0] = *d; ndrects = 1; }
    return d->x1 > d->x0 && d->y1 > d->y0;
}

/* El nodo opaco de más arriba que tapa toda la región dañada (fondo opaco, opacidad 1, sin
 * desenfoque de fondo; la caja sin las esquinas redondeadas y recortada por sus ancestros): lo
 * anterior a él (fondo de pantalla, sombras, ventanas de atrás) no se ve y no se pinta. Con un
 * mapa o una lista que se mueve adentro de una tarjeta, se pinta desde la tarjeta. */
static void cover_walk(Node *n, Box d, Box clip, int *found) {
    const Style *s = &n->s;
    if (n->type == NODE_RAW || s->display_none || s->opacity < 0.999f || n->own_tf) return;   /* transformed: not where layout says */
    Box box = box_and((Box){ n->ax, n->ay, n->ax + n->w, n->ay + n->h }, clip);
    if ((s->bg >> 24) == 0xff && !s->has_gradient && s->backdrop_blur < 1) {
        float k = s->radius * 0.3f;             /* adentro de las esquinas redondeadas */
        Box in = { box.x0 + k, box.y0 + k, box.x1 - k, box.y1 - k };
        if (d.x0 >= in.x0 && d.y0 >= in.y0 && d.x1 <= in.x1 && d.y1 <= in.y1) *found = n->id;
    }
    if (n->type == NODE_TEXT) return;
    /* its children are clipped to its box: if that doesn't hold the region, none of them can */
    if (s->overflow_hidden && !(d.x0 >= box.x0 && d.y0 >= box.y0 && d.x1 <= box.x1 && d.y1 <= box.y1)) return;
    Box inner = s->overflow_hidden ? box : clip;
    /* rounded corners clip the children too: what lies in them shows this node's background, so
     * a child only covers away from the corners (0.8.2) */
    float rr = node_edges_plain(n) ? s->radius : max4(s->ext->r.rad);
    if (s->overflow_hidden && rr > 0) inner = (Box){ inner.x0 + rr, inner.y0 + rr, inner.x1 - rr, inner.y1 - rr };
    Node *kids[MAX_KIDS];
    int k = node_children_ordered(n, kids, MAX_KIDS);
    for (int i = 0; i < k; i++) cover_walk(kids[i], d, inner, found);
}

/* Whether node `target`'s box is hidden behind something opaque painted after it (paint_node_covered): a walk in
 * paint order that, once past the target (and its subtree), looks for an opaque node holding the whole box, with the
 * same rules as cover_walk (no transparency, no blur, no gradient, inside the rounded corners and the clipping
 * ancestors). */
static void cover_after(Node *n, const Node *target, Box d, Box clip, int *seen, int *found) {
    if (*found) return;
    if (n == target) { *seen = 1; return; }
    const Style *s = &n->s;
    if (n->type == NODE_RAW || s->display_none || s->opacity < 0.999f || n->own_tf || n->has_tf) {
        /* not a cover, but the target may be inside: walk it for the order only */
        if (!*seen && n->type != NODE_RAW && !s->display_none) {
            Node *kids[MAX_KIDS];
            int k = node_children_ordered(n, kids, MAX_KIDS);
            Box none = { 0, 0, 0, 0 };
            for (int i = 0; i < k && !*seen; i++) cover_after(kids[i], target, d, none, seen, found);
        }
        return;
    }
    Box box = box_and((Box){ n->ax, n->ay, n->ax + n->w, n->ay + n->h }, clip);
    if (*seen && (s->bg >> 24) == 0xff && !s->has_gradient && s->backdrop_blur < 1) {
        float k = s->radius * 0.3f;
        Box in = { box.x0 + k, box.y0 + k, box.x1 - k, box.y1 - k };
        if (d.x0 >= in.x0 && d.y0 >= in.y0 && d.x1 <= in.x1 && d.y1 <= in.y1) { *found = 1; return; }
    }
    if (n->type == NODE_TEXT) return;
    Box inner = s->overflow_hidden ? box : clip;
    float rr = node_edges_plain(n) ? s->radius : max4(s->ext->r.rad);
    if (s->overflow_hidden && rr > 0) inner = (Box){ inner.x0 + rr, inner.y0 + rr, inner.x1 - rr, inner.y1 - rr };
    Node *kids[MAX_KIDS];
    int k = node_children_ordered(n, kids, MAX_KIDS);
    for (int i = 0; i < k && !*found; i++) cover_after(kids[i], target, d, inner, seen, found);
}

int paint_node_covered(const Node *target) {
    Node *root = ui.root;
    if (!root || !target || target == root) return 0;
    Box d = { floorf(target->ax), floorf(target->ay), ceilf(target->ax + target->w), ceilf(target->ay + target->h) };
    if (d.x1 <= d.x0 || d.y1 <= d.y0) return 0;
    int seen = 0, found = 0;
    cover_after(root, target, d, (Box){ -1e9f, -1e9f, 1e9f, 1e9f }, &seen, &found);
    return seen && found;
}

/* Whether node target's box is wholly hidden behind the union of opaque nodes painted after it (paint_node_hidden): the
 * walk of cover_after, but each cover takes its part away from what is left of the box (rectsub.h), so two windows side
 * by side, or a window and the menu bar, hide it together. A moving wallpaper's view asks it (media/mambient.c). */
static void hidden_after(Node *n, const Node *target, Box clip, int *seen, RsLeft *left) {
    if (rs_empty(left) || left->over) return;
    if (n == target) { *seen = 1; return; }
    const Style *s = &n->s;
    if (n->type == NODE_RAW || s->display_none || s->opacity < 0.999f || n->own_tf || n->has_tf) {
        if (!*seen && n->type != NODE_RAW && !s->display_none) {
            Node *kids[MAX_KIDS];
            int k = node_children_ordered(n, kids, MAX_KIDS);
            Box none = { 0, 0, 0, 0 };
            for (int i = 0; i < k && !*seen; i++) hidden_after(kids[i], target, none, seen, left);
        }
        return;
    }
    Box box = box_and((Box){ n->ax, n->ay, n->ax + n->w, n->ay + n->h }, clip);
    if (*seen && (s->bg >> 24) == 0xff && !s->has_gradient && s->backdrop_blur < 1) {
        float k = s->radius * 0.3f;
        rs_sub(left, (RsBox){ box.x0 + k, box.y0 + k, box.x1 - k, box.y1 - k });
        if (rs_empty(left)) return;
    }
    if (n->type == NODE_TEXT) return;
    Box inner = s->overflow_hidden ? box : clip;
    float rr = node_edges_plain(n) ? s->radius : max4(s->ext->r.rad);
    if (s->overflow_hidden && rr > 0) inner = (Box){ inner.x0 + rr, inner.y0 + rr, inner.x1 - rr, inner.y1 - rr };
    Node *kids[MAX_KIDS];
    int k = node_children_ordered(n, kids, MAX_KIDS);
    for (int i = 0; i < k && !rs_empty(left); i++) hidden_after(kids[i], target, inner, seen, left);
}

int paint_node_hidden(const Node *target) {
    Node *root = ui.root;
    if (!root || !target || target == root) return 0;
    Box d = { floorf(target->ax), floorf(target->ay), ceilf(target->ax + target->w), ceilf(target->ay + target->h) };
    if (d.x1 <= d.x0 || d.y1 <= d.y0) return 1;                 /* no box at all: nothing of it shows */
    for (const Node *p = target; p; p = p->parent) if (p->s.display_none || p->s.opacity <= 0.004f) return 1;
    static RsLeft left;
    rs_start(&left, (RsBox){ d.x0, d.y0, d.x1, d.y1 });
    int seen = 0;
    hidden_after(root, target, (Box){ -1e9f, -1e9f, 1e9f, 1e9f }, &seen, &left);
    return seen && rs_empty(&left);
}

/* The nodes with a backdrop blur painted over target (after it in paint order) that meet its box: each one's box and the
 * margin its blur reads (blur_near), cut to target's box, at most max. A moving wallpaper drawn by the GPU below the UI
 * keeps the CPU's pixels there, so the Dock and the menu bar still blur it (media/mview.c). Their count (≤ max). */
/* ---- frosted glass on the GPU (docs/MOVING-WALLPAPERS.md, "The frosted surfaces over the video") ----
 * A frosted node whose backdrop is nothing but a moving wallpaper the GPU draws below the UI (wl_paint_media) is blurred
 * by the GPU from the picture's texture with each frame (wl_paint_frost, gpu_draw_frosted): a new frame then costs the
 * CPU nothing there, no rows read back and no repaint (ws170 QA BUG-14). Decided in paint order: the picture's view
 * must cover the node's box, and nothing painted after it and before the node may reach that box (another window, its
 * shadow, a desktop icon, an ancestor's background, an app window): those are only in the CPU's canvas, so the CPU
 * blurs then, as always. Never in a capture, a transform, a per-corner radius or an ancestor's rounded clip, and only
 * while paint_gpu_frost is on (main.c: a GPU display, no remote viewer or recording reading the canvas). */
int paint_gpu_frost;
long paint_frost_gpu;
/* does m paint anything of its own (not its children)? */
static int paints_self(const Node *m) {
    const Style *s = &m->s;
    if (m->type != NODE_VIEW || (s->bg >> 24) || s->has_gradient || s->backdrop_blur >= 1) return 1;
    if ((s->shadow_color >> 24) && (s->shadow_blur > 0 || s->shadow_x || s->shadow_y)) return 1;
    if (s->ext && (s->ext->wavy >> 24)) return 1;
    for (int e = 0; e < 4; e++) if (node_border(m, e) > 0) return 1;
    return 0;
}
/* the box m paints in, with its shadow's reach */
static Box paint_reach(const Node *m) {
    float e = 1;
    if ((m->s.shadow_color >> 24) && (m->s.shadow_blur > 0 || m->s.shadow_x || m->s.shadow_y))
        e += m->s.shadow_blur * 2 + fmaxf(fabsf(m->s.shadow_x), fabsf(m->s.shadow_y));
    return (Box){ m->ax - e, m->ay - e, m->ax + m->w + e, m->ay + m->h + e };
}
typedef struct { const Node *n; Box b; int src, bad, done, steps; } FrostWalk;
static void frost_walk(Node *m, FrostWalk *w) {
    if (w->done || m->type == NODE_RAW || m->s.display_none || m->s.opacity <= 0.004f) return;
    if (++w->steps > 20000) { w->bad = 1; w->done = 1; return; }
    if (m == w->n) { w->done = 1; return; }
    int anc = 0;
    for (const Node *p = w->n->parent; p && !anc; p = p->parent) anc = p == m;
    if (m->own_tf) {                                    /* a turned or scaled node: its raster isn't this canvas */
        if (anc || box_meets(paint_reach(m), w->b)) { w->bad = 1; w->done = 1; return; }
        return;
    }
    if (anc && m->s.overflow_hidden && m->s.radius > 0) { w->bad = 1; w->done = 1; return; }    /* its rounded clip */
    if (box_meets(paint_reach(m), w->b)) {
        int src = m->type == NODE_MEDIA ? media_frost_source(m->id, w->b.x0, w->b.y0, w->b.x1, w->b.y1) : 0;
        if (src) { w->src = src; w->bad = 0; return; }    /* the picture: what was painted before it is under it */
        if (paints_self(m)) w->bad = 1;                    /* over the picture (or under it, until it comes) */
    }
    Node *kids[MAX_KIDS];
    int nk = node_children_ordered(m, kids, MAX_KIDS);
    for (int i = 0; i < nk && !w->done; i++) frost_walk(kids[i], w);
}
static int frost_source(const Node *n) {
    if (!paint_gpu_frost || paint_capture_mode || tf_nest || !n || n->s.backdrop_blur < 1 || !gpu_active() || !ui.root) return 0;
    if (!node_edges_plain(n) || n->own_tf) return 0;
    FrostWalk w = { .n = n, .b = { n->ax, n->ay, n->ax + n->w, n->ay + n->h } };
    if (w.b.x1 <= w.b.x0 || w.b.y1 <= w.b.y0) return 0;
    frost_walk(ui.root, &w);
    return w.done && !w.bad ? w.src : 0;
}

/* A blurred node whose own background is opaque (no gradient, no transparency in it or above it) covers its blur
 * entirely: what moves under it never shows, so a new video frame need not repaint it (ws170 QA BUG-14). */
static int blur_covered(const Node *n) {
    if ((n->s.bg >> 24) != 255 || n->s.has_gradient) return 0;
    for (const Node *p = n; p; p = p->parent) if (p->s.opacity < 0.999f) return 0;
    return 1;
}
static void blurs_after(Node *n, const Node *target, Box d, int *seen, Box *out, int max, int *k) {
    if (n->type == NODE_RAW || n->s.display_none || *k >= max) return;
    if (n == target) { *seen = 1; return; }
    if (*seen && n->s.backdrop_blur >= 1 && n->s.opacity > 0.004f && !blur_covered(n) && !frost_source(n)) {
        Box b = n->prev_box;
        if (b.x1 <= b.x0 || b.y1 <= b.y0) b = (Box){ n->ax, n->ay, n->ax + n->w, n->ay + n->h };
        if (b.x1 > b.x0 && b.y1 > b.y0 && box_meets(b, d)) {
            Box near = blur_near(n);
            Box c = box_and(box_or(near, b), d);
            if (c.x1 > c.x0 && c.y1 > c.y0) out[(*k)++] = (Box){ floorf(c.x0), floorf(c.y0), ceilf(c.x1), ceilf(c.y1) };
        }
    }
    Node *kids[MAX_KIDS];
    int nk = node_children_ordered(n, kids, MAX_KIDS);
    for (int i = 0; i < nk && *k < max; i++) blurs_after(kids[i], target, d, seen, out, max, k);
}

int paint_blurs_over(const Node *target, Box *out, int max) {
    Node *root = ui.root;
    if (!root || !target || max <= 0) return 0;
    Box d = { floorf(target->ax), floorf(target->ay), ceilf(target->ax + target->w), ceilf(target->ay + target->h) };
    if (d.x1 <= d.x0 || d.y1 <= d.y0) return 0;
    int seen = 0, k = 0;
    blurs_after(root, target, d, &seen, out, max, &k);
    return k;
}

static int opaque_cover_node(Node *root) {
    int found = 0;
    if (ui.damage.x1 > ui.damage.x0) cover_walk(root, ui.damage, (Box){ -1e9f, -1e9f, 1e9f, 1e9f }, &found);
    return found == root->id ? 0 : found;
}

/* GPU path: whether every node met before the cover in paint order can be left to skip_note_walk: none of them
 * transformed (1), or one is (0). *reached: the cover was met. */
static int cover_notable(const Node *n, int cover, int *reached) {
    if (n->id == cover) { *reached = 1; return 1; }
    if (n->type == NODE_RAW || n->s.display_none) return 1;
    if (n->own_tf) return 0;
    if (n->type == NODE_TEXT) return 1;
    Node *kids[MAX_KIDS];
    int k = node_children_ordered((Node *)n, kids, MAX_KIDS);
    for (int i = 0; i < k && !*reached; i++) if (!cover_notable(kids[i], cover, reached)) return 0;
    return 1;
}

/* paint_below_verify: the canvas before a frame that switched to the copy (below_switch) */
static uint32_t *below_snapshot(const Canvas *c) {
    uint32_t *p = malloc((size_t)c->w * c->h * 4);
    if (p) for (int y = 0; y < c->h; y++) memcpy(p + (size_t)y * c->w, c->px + (size_t)y * c->stride, (size_t)c->w * 4);
    return p;
}

/* and the same frame painted as 001633b's rule did (clear the clip, paint everything in it) on that
 * snapshot: the pixels that differ go to paint_below_bad. The frame's list of app windows and the
 * counters stay as they were. */
static void below_verify(const Canvas *c, Node *root, uint32_t *pre) {
    Canvas sc;
    canvas_init(&sc, pre, c->w, c->h, c->w);
    canvas_set_clip(&sc, c->clip);
    canvas_clear(&sc, 0x000000);
    long lb = layer_blits, lr = layer_renders, tr = tf_renders, tc = tf_composites;
    int su = skip_until;
    skip_until = skip_reached = 0;
    wl_paint_save();
    paint_node(&sc, root, 1);
    wl_paint_restore();
    skip_until = su;
    skip_reached = 1;
    layer_blits = lb; layer_renders = lr; tf_renders = tr; tf_composites = tc;
    for (int y = 0; y < c->h; y++) {
        const uint32_t *a = c->px + (size_t)y * c->stride, *b = pre + (size_t)y * c->w;
        for (int x = 0; x < c->w; x++) paint_below_bad += a[x] != b[x];
    }
    paint_below_checked++;
    free(pre);
}

/* ---- GPU drag: the dragged window composited on the GPU (docs/GPU.md, "The dragged window on the GPU") ----
 * On a frame that uses the copy of what is below (below_ready), the CPU's pixels inside the window's
 * rectangle W are the layer blitted over that copy (canvas_blit, k = 256: blit_row) and nothing else,
 * when: the layer is painted as it is (valid, the same opacity, no full render pending, no app window
 * or invalid premultiplied pixel in it), no ancestor paints over W afterwards (border, rounded
 * corners), no app window is drawn under W (the GPU draws those below the UI) and no node painted
 * after the window meets the frame's box at all (a blurred one would read the stale W; one turned or
 * blurred paints differently when the box is cut into strips). Then only the strips around W are
 * painted, each a walk clipped to it (every primitive left gives the same pixel whatever the clip),
 * and the GPU writes W from two textures with the same arithmetic (gpu.c, checked against blit_row
 * once by a self-test). Anything that changes while painting the strips (the layer painted again
 * elsewhere, an app window) sends W back to the CPU in the same frame. */
static Rect rect_and(Rect a, Rect b) {
    Rect r = { a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0, a.x1 < b.x1 ? a.x1 : b.x1, a.y1 < b.y1 ? a.y1 : b.y1 };
    if (r.x1 < r.x0) r.x1 = r.x0;
    if (r.y1 < r.y0) r.y1 = r.y0;
    return r;
}
static int rect_eq(Rect a, Rect b) { return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1; }
static int gdrag_bx, gdrag_by;                /* where the layer's pixel (0, 0) lands (layer_paint's bx, by) */

/* W for this frame (-1), or why there is none (GDRAG_R_*): where layer_paint's blit lands, cut by the
 * ancestors' clips and by c->clip, the frame's box (inside the canvas). */
static int gdrag_sub;                      /* the GDRAG_L_* of gdrag_gate's last GDRAG_R_LAYER */
static int gdrag_cut;                      /* gdrag_gate's W lost rows to what is painted after the window */
#define GDRAG_NO_LAYER(why) do { gdrag_sub = (why); return GDRAG_R_LAYER; } while (0)
static int gdrag_gate(const Canvas *c, Node *root, Rect *wout) {
    Node *w = node_get(layer.node);
    gdrag_sub = -1;
    if (!w || !layer.want) GDRAG_NO_LAYER(GDRAG_L_GONE);
    if (!layer.valid) GDRAG_NO_LAYER(GDRAG_L_INVALID);
    if (layer.resize) GDRAG_NO_LAYER(GDRAG_L_RESIZE);
    if (layer.rendering) GDRAG_NO_LAYER(GDRAG_L_RENDERING);
    if (paint_capture_mode) GDRAG_NO_LAYER(GDRAG_L_CAPTURE);
    if (paint_view.index != layer.view) GDRAG_NO_LAYER(GDRAG_L_VIEW);
    if (w->has_tf) GDRAG_NO_LAYER(GDRAG_L_TRANSFORM);
    if (w->type == NODE_RAW || w->s.display_none) GDRAG_NO_LAYER(GDRAG_L_RAW);
    if (layer.has_holes) GDRAG_NO_LAYER(GDRAG_L_HOLES);
    if (nlsurf || lsurf_all) GDRAG_NO_LAYER(GDRAG_L_SURFACES);
    if (layer.premul_bad) GDRAG_NO_LAYER(GDRAG_L_PREMUL);
    if (!layer.px || !layer.below) GDRAG_NO_LAYER(GDRAG_L_NOBUF);
    if (gdrag_too_big()) GDRAG_NO_LAYER(GDRAG_L_SIZE);   /* this window only: the next one may fit */
    const Node *anc[SKIP_PATH_MAX];
    int na = 0;
    for (const Node *a = w->parent; a; a = a->parent) {
        if (na == SKIP_PATH_MAX) return GDRAG_R_ANCESTOR;
        if (a->type == NODE_RAW || a->s.display_none) GDRAG_NO_LAYER(GDRAG_L_RAW);
        anc[na++] = a;
    }
    if (!na || anc[na - 1] != root) GDRAG_NO_LAYER(GDRAG_L_TREE);
    const float k = paint_view.k;
    int bx = (int)lroundf(VX(w->ax) + layer.pox), by = (int)lroundf(VY(w->ay) + layer.poy);
    Rect r = { bx, by, bx + layer.w, by + layer.h };
    /* the opacity layer_paint gets (paint_node's product, root first) and the ancestors' clips */
    float op = 1;
    for (int i = na - 1; i >= 0; i--) {
        const Node *a = anc[i];
        op = op * a->s.opacity;
        if (op < 0.004f) GDRAG_NO_LAYER(GDRAG_L_OPACITY);
        if (a->s.overflow_hidden) {
            float x = VX(a->ax), y = VY(a->ay), aw = a->w * k, ah = a->h * k;
            r = rect_and(r, (Rect){ (int)floorf(x), (int)floorf(y), (int)ceilf(x + aw), (int)ceilf(y + ah) });
        }
    }
    if (op != layer.op) GDRAG_NO_LAYER(GDRAG_L_OPACITY);
    Box pb;
    if (layer.tree_part && !layer_part_exact(w, &pb)) GDRAG_NO_LAYER(GDRAG_L_PART);    /* it would be painted whole */
    r = rect_and(r, c->clip);                   /* the blit is clipped to the frame's box too */
    if (!rect_area(r)) return GDRAG_R_CLIP;
    if (!below_ancestors_ok(w, r)) return GDRAG_R_ANCESTOR;
    if (wl_draws_meet(r)) return GDRAG_R_APP;
    if (!ord_n || gdrag_after_over) return GDRAG_R_AFTER;
    /* What is painted after the window and meets the frame's box (the menu bar, the Dock) stays on the CPU: W
     * loses the rows it would meet, so the node falls wholly in the strip above or below W, which is as wide as
     * the frame's box, and is painted over the window's own pixels there as in any frame (step 12, docs/GPU.md). */
    gdrag_cut = 0;
    for (int i = 0; i < ngdrag_after; i++) {
        Box b = gdrag_after[i];
        Rect q = { (int)floorf(VX(b.x0)) - 1, (int)floorf(VY(b.y0)) - 1, (int)ceilf(VX(b.x1)) + 1, (int)ceilf(VY(b.y1)) + 1 };
        if (!rect_meets(q, c->clip) || q.y1 <= r.y0 || q.y0 >= r.y1) continue;
        if (r.y1 - q.y1 >= q.y0 - r.y0) r.y0 = q.y1; else r.y1 = q.y0;
        gdrag_cut = 1;
        if (r.y1 <= r.y0) return GDRAG_R_AFTER;
    }
    gdrag_bx = bx;
    gdrag_by = by;
    *wout = r;
    return -1;
}

/* One walk of a frame that uses the copy, clipped to c->clip: the copy, then from the window on */
static void gdrag_walk(Canvas *c, Node *root) {
    wl_paint_begin();
    wl_paint_kept();
    below_copy(c);
    skip_until = layer.node;
    skip_reached = 0;
    skip_stamp();
    paint_node(c, root, 1);
}

/* LORD_GPU_VERIFY=N: every N-th GPU drag frame, W painted by the CPU (a walk clipped to W on a scratch
 * canvas the scene's size: the save of an ancestor's rounded corners reads outside the clip), leaving
 * the frame's list of app windows and the counters as they were. W's rows are returned packed (W's
 * width a row). */
static const uint32_t *gdrag_reference(const Canvas *c, Node *root, Rect w) {
    static uint32_t *buf;
    static size_t cap;
    size_t n = (size_t)c->w * c->h;
    if (n > cap) {
        free(buf);
        buf = calloc(n, 4);
        cap = buf ? n : 0;
        if (!buf) return NULL;
    }
    Canvas rc;
    canvas_init(&rc, buf, c->w, c->h, c->w);
    canvas_set_clip(&rc, w);
    long lb = layer_blits, lr = layer_renders, tr = tf_renders, tc = tf_composites;
    wl_paint_save();
    gdrag_walk(&rc, root);
    wl_paint_restore();
    layer_blits = lb; layer_renders = lr; tf_renders = tr; tf_composites = tc;
    int ww = w.x1 - w.x0;
    for (int y = w.y0; y < w.y1; y++)           /* forwards: a row never lands past where it is read */
        memmove(buf + (size_t)(y - w.y0) * ww, buf + (size_t)y * c->w + w.x0, (size_t)ww * 4);
    return buf;
}

/* The strips around w, then the post-check. 1: g is filled and w is left to the GPU; 0: w was painted
 * too (the frame is the same as without GPU drag). */
static int gdrag_paint(Canvas *c, Node *root, Rect w, GpuDrag *g) {
    static int every = -1;
    static long frames;
    if (every < 0) {
        const char *e = getenv("LORD_GPU_VERIFY");
        every = e ? atoi(e) : 0;
        if (every < 0) every = 0;
    }
    Rect d = c->clip, st[4];
    int ns = 0;
    if (w.y0 > d.y0) st[ns++] = (Rect){ d.x0, d.y0, d.x1, w.y0 };
    if (w.y1 < d.y1) st[ns++] = (Rect){ d.x0, w.y1, d.x1, d.y1 };
    if (w.x0 > d.x0) st[ns++] = (Rect){ d.x0, w.y0, w.x0, w.y1 };
    if (w.x1 < d.x1) st[ns++] = (Rect){ w.x1, w.y0, d.x1, w.y1 };
    long lb = layer_blits;
    for (int i = 0; i < (ns ? ns : 1); i++) {
        /* no strip: one walk with nothing to paint (the layer's part is rendered, app windows noted) */
        canvas_set_clip(c, ns ? st[i] : (Rect){ w.x0, w.y0, w.x0, w.y0 });
        gdrag_walk(c, root);
    }
    layer_blits = lb + 1;
    canvas_set_clip(c, d);
    Rect w2;
    if (gdrag_gate(c, root, &w2) >= 0 || !rect_eq(w, w2)) {
        canvas_set_clip(c, w);
        gdrag_walk(c, root);
        canvas_set_clip(c, d);
        return 0;
    }
    *g = (GpuDrag){ .w = w, .lpx = layer.px, .lw = layer.w, .lh = layer.h, .lx = gdrag_bx, .ly = gdrag_by,
                  .bpx = layer.below, .bw = layer.bw, .bh = layer.bh, .nl = gdrag_ld.n, .nb = gdrag_bd.n,
                  .lfull = gdrag_ld.full, .bfull = gdrag_bd.full, .nstrip = ns };
    memcpy(g->ldirty, gdrag_ld.r, sizeof gdrag_ld.r);
    memcpy(g->bdirty, gdrag_bd.r, sizeof gdrag_bd.r);
    memcpy(g->strip, st, sizeof st);
    g->frame = ++frames;
    g->ref = every && frames % every == 0 ? gdrag_reference(c, root, w) : NULL;
    gdragstat.frames++;
    gdragstat.cut += gdrag_cut;
    for (int i = 0; i < ns; i++) gdragstat.strip_px += rect_area(st[i]);
    return 1;
}

/* clear: fill the clip with rgb first, unless the copy of what is below the dragged window is
 * about to write every pixel of that same clip (below_copy), which makes the fill wasted work.
 * g (GPU drag, paint_root_gdrag): the window's rectangle may be left to the GPU; 1 if it was. */
static int paint_root_body(Canvas *c, Node *root, int clear, uint32_t rgb, GpuDrag *g) {
    if (!root) { if (clear) canvas_clear(c, rgb); return 0; }
    wl_paint_begin();
    /* solo cambió un cuadro de video que tapa esa región: se pinta desde ese nodo (no en el camino
     * GPU, que arma acá la lista de ventanas de las apps) */
    skip_until = gpu_active() ? 0 : media_cover_node(ui.damage.x0, ui.damage.y0, ui.damage.x1, ui.damage.y1);
    /* the opaque cover: also on the GPU path (ws174, Monitor over 18 windows at 4K: each of its changes painted every
     * window under it again), where what it leaves out is only noted (skip_note); not in a capture */
    skip_note = 0;
    if (!skip_until && !layer.want && (!gpu_active() || !paint_capture_mode)) {
        skip_until = opaque_cover_node(root);
        if (skip_until && gpu_active()) {
            int reached = 0;
            if (cover_notable(root, skip_until, &reached) && reached) skip_note = 1;
            else skip_until = 0;
        }
    }
    skip_reached = 0;
    paint_cull = !gpu_active() && paint_multi_damage;
    /* una ventana que se mueve: lo de abajo se copia y se pinta desde ella (capa del arrastre) */
    layer.switched = 0;
    /* once per call: it counts layer.since */
    int below = !skip_until && below_ready(c, root, clear && rgb == 0x000000);
    uint32_t *pre = below && layer.switched && paint_below_verify ? below_snapshot(c) : NULL;
    int done = 0, taken = 0;
    gdrag_last = (GdragLast){ -1, -1, -1 };
    if (below && g && gpu_active()) {           /* GPU drag: only after below_ready, so its decisions are the same */
        Rect w;
        int why = gdrag_gate(c, root, &w);
        /* what the textures still lack goes first, a slice a frame after the flip (paint_gdrag_feed): a
         * frame that would have to send more is painted here, the same pixels */
        if (why < 0 && gdrag_backlog_now() > GDRAG_FEED_PX) why = GDRAG_R_FEED;
        gdragstat.tried++;
        if (why < 0) {
            done = 1;
            taken = gdrag_paint(c, root, w, g);
            if (!taken) why = GDRAG_R_POST;
        }
        if (!taken) {
            gdragstat.refused[why]++;
            if (why == GDRAG_R_LAYER && gdrag_sub >= 0) gdragstat.layer[gdrag_sub]++;
        }
        gdrag_last = (GdragLast){ taken, taken ? -1 : why, !taken && why == GDRAG_R_LAYER ? gdrag_sub : -1 };
    }
    if (!done) {
        if (below) {
            below_copy(c);
            skip_until = layer.node;
        } else if (clear) {
            canvas_clear(c, rgb);
        }
        skip_stamp();
        paint_node(c, root, 1);
    }
    if (pre && taken) free(pre);                /* W is the GPU's: the old way is compared there by LORD_GPU_VERIFY */
    else if (pre) below_verify(c, root, pre);
    skip_until = 0;
    skip_note = 0;
    paint_cull = 0;
    tf_gc();
    wl_paint_popups(c);                     /* menús de las apps Wayland, encima de todo */
    if (paint_profile) {
        fprintf(stderr, "  paint:");
        for (int i = 0; i < 6; i++) { fprintf(stderr, " %s %.2f", prof_name[i], prof[i]); prof[i] = 0; }
        fprintf(stderr, " ms\n");
    }
    return taken;
}

void paint_root(Canvas *c, Node *root) {
    paint_root_body(c, root, 0, 0, NULL);
}

/* canvas_clear(c, rgb) followed by paint_root(c, root), with the same pixels */
void paint_root_clear(Canvas *c, Node *root, uint32_t rgb) {
    paint_root_body(c, root, 1, rgb, NULL);
}

/* paint_root_clear(c, root, 0) with the dragged window's rectangle left to the GPU when exact (GPU drag, above) */
int paint_root_gdrag(Canvas *c, Node *root, GpuDrag *g) {
    return paint_root_body(c, root, 1, 0x000000, g);
}

/* The whole tree painted again with nothing kept from earlier frames: no drag layer, no copy of what
 * is below it, no node skipped (LORD_PAINT_VERIFY in main.c and engine-test compare it with the
 * frame). Like paint_root it starts a new list of app windows on the GPU path: the caller keeps the
 * frame's (wl_paint_save/wl_paint_restore). The canvas must be cleared first. */
void paint_root_full(Canvas *c, Node *root) {
    if (!root) return;
    wl_paint_begin();
    int want = layer.want;
    layer.want = 0;
    skip_until = skip_reached = 0;
    paint_cull = 0;
    paint_node(c, root, 1);
    layer.want = want;
    wl_paint_popups(c);
}

int paint_capture_mode;

/* ---- what a protected window is in a capture (docs/PRIVACY.md "Protected windows") ----
 * One opaque neutral fill in the node's own box and corners, and when there is room a small lock with the label the
 * shell set in the person's language (lord.media.setProtectedLabel): the same in a screenshot, a recording, the remote
 * desktop, a share and a portal still, whatever paints it (paint_node_body, tf_paint through a transform, wl.c for a
 * protected Linux window's menus and its full screen). */
static char protect_label[PAINT_PROTECT_LABEL_MAX + 1];

void paint_set_protected_label(const char *s) {
    size_t n = 0;
    int cut = 0;
    /* printable text only, cut on a character boundary */
    for (size_t i = 0; s && s[i]; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch < 0x20 || ch == 0x7f) continue;
        if (n >= PAINT_PROTECT_LABEL_MAX) { cut = 1; break; }
        protect_label[n++] = (char)ch;
    }
    if (cut) {                                      /* the last character whole, or not at all */
        size_t p = n;
        while (p > 0 && ((unsigned char)protect_label[p - 1] & 0xc0) == 0x80) p--;
        if (p > 0) {
            unsigned char l = (unsigned char)protect_label[p - 1];
            size_t need = l >= 0xf0 ? 4 : l >= 0xe0 ? 3 : l >= 0xc0 ? 2 : 1;
            if (n - (p - 1) < need) n = p - 1;
        }
    }
    protect_label[n] = 0;
}

const char *paint_protected_label(void) { return protect_label; }

void paint_protected_fill(Canvas *c, float x, float y, float w, float h, const float r4[4]) {
    if (w <= 0 || h <= 0) return;
    if (r4[1] != r4[0] || r4[2] != r4[0] || r4[3] != r4[0]) canvas_rrect4(c, x, y, w, h, r4, PAINT_PROTECT_FILL);
    else canvas_rrect(c, x, y, w, h, r4[0], PAINT_PROTECT_FILL);
    const float k = paint_view.k > 0 ? paint_view.k : 1;
    if (w < 28 * k || h < 28 * k) return;           /* a password field: the fill alone */
    int label = protect_label[0] && w >= 96 * k && h >= 64 * k;
    float lh = label ? 18 * k : 0, gap = label ? 6 * k : 0;
    float ih = 17 * k, iw = 14 * k;                  /* the lock: a shackle over a body */
    float top = y + (h - (ih + gap + lh)) / 2, cx = x + w / 2;
    Rect old = canvas_push_clip(c, x, y, w, h);
    canvas_rrect_stroke(c, cx - 4.5f * k, top, 9 * k, 12 * k, 4.5f * k, 2 * k, PAINT_PROTECT_INK);
    canvas_rrect(c, cx - iw / 2, top + 6 * k, iw, 11 * k, 2.5f * k, PAINT_PROTECT_INK);
    canvas_rrect(c, cx - 1 * k, top + 9.5f * k, 2 * k, 4 * k, 1 * k, PAINT_PROTECT_FILL);   /* the keyhole */
    if (label) {
        text_paint_scale = k;
        text_draw_ex(c, protect_label, 500, 12 * k, 0, x + 8 * k, top + ih + gap, w - 16 * k, TEXT_CENTER, 1, 1, 1, PAINT_PROTECT_INK);
        text_paint_scale = 1;
    }
    canvas_set_clip(c, old);
}

void paint_capture(Canvas *c, Node *root) {
    if (!root) return;
    paint_capture_mode = 1;
    paint_node(c, root, 1);
    wl_paint_popups(c);
    paint_capture_mode = 0;
}

/* n is in root's tree (a node removed from it, or another tree's, is not painted) */
static int in_tree(const Node *n, const Node *root) {
    for (int depth = 0; n && depth < 4096; n = n->parent, depth++) if (n == root) return 1;
    return 0;
}

/* a protected node in n's subtree; with marks, a node an agent's screenshot blacks out too (a cached raster of it must be
 * painted again: tf_paint) */
static int subtree_hidden(const Node *n, int depth, int marks) {
    if (n->protect || (marks && n->hands_black) || (n->type == NODE_MEDIA && media_id_protected(n->term))) return 1;
    if (depth > 4096) return 1;                     /* deeper than any real tree: treated as protected, never captured */
    for (const Node *k = n->first; k; k = k->next) if (subtree_hidden(k, depth + 1, marks)) return 1;
    return 0;
}
static int subtree_protected(const Node *n, int depth) { return subtree_hidden(n, depth, 1); }

int paint_hands_capture, paint_hands_cursor;

int paint_node_protected(const Node *n) {
    if (!n) return 0;
    for (const Node *a = n->parent; a; a = a->parent) if (a->protect) return 1;
    return subtree_hidden(n, 0, 0);
}

int paint_capture_until(Canvas *c, Node *root, int last, const int *also, int n) {
    if (!root || last <= 0) return 0;
    Node *w = node_get(last);
    /* a protected window alone: refused (an agent's capture: only when the window itself or what holds it is protected;
     * what is protected inside it is painted as the protected fill) */
    int refuse = 0;
    if (w && in_tree(w, root)) {
        if (!paint_hands_capture) refuse = paint_node_protected(w);
        else for (const Node *a = w; a && !refuse; a = a->parent) refuse = a->protect;
    }
    if (refuse) return -1;
    paint_capture_mode = 1;
    cap_last = last;
    cap_done = 0;
    paint_node(c, root, 1);
    int reached = cap_done;
    cap_last = cap_done = 0;
    /* the window's sheets, over it: their layer has no opacity, clip or transform of its own to inherit */
    for (int i = 0; reached && also && i < n && i < PAINT_ALSO_MAX; i++) {
        Node *s = also[i] > 0 && also[i] != last ? node_get(also[i]) : NULL;
        if (s && s != root && in_tree(s, root)) paint_node(c, s, 1);
    }
    paint_capture_mode = 0;
    return reached;
}

int paint_capture_node(Canvas *c, Node *root, int node, const int *also, int n) {
    Node *w = node > 0 ? node_get(node) : NULL;
    if (!root || !w || !in_tree(w, root)) return 0;
    for (const Node *a = w; a; a = a->parent) if (a->s.display_none) return 0;   /* minimized, or on another desktop */
    paint_capture_mode = 1;
    paint_node(c, w, 1);
    for (int i = 0; also && i < n && i < PAINT_ALSO_MAX; i++) {
        Node *s = also[i] > 0 && also[i] != node ? node_get(also[i]) : NULL;
        if (s && s != root && in_tree(s, root)) paint_node(c, s, 1);
    }
    paint_capture_mode = 0;
    return 1;
}

/* ---- the safety band over a full-screen Linux window (wl.c wl_paint_fullscreen, wl_gpu_draw_layer, wl_try_scanout) ----
 * A Linux window in its own full screen is presented over the whole scene. The layers at PAINT_SAFETY_Z and above are
 * painted again over it: notification (95: the privacy pill, the remote badge, banners), the agent's cursor (99.5) and
 * the system band (100 prompts, 105 Hands' banner, its turn card and the paused notice, 110 the input method, 120
 * Screenshots' selection). Only what draws something counts, so an empty band leaves direct scanout on. */

/* n draws pixels of its own (not a bare container): a box with a fill, a border, a shadow or a blur, text, an image… */
static int safety_draws(const Node *n) {
    if (n->type != NODE_VIEW) return 1;
    const Style *s = &n->s;
    return (s->bg >> 24) || s->has_gradient || s->ext || (s->border_width > 0 && (s->border_color >> 24)) ||
           ((s->shadow_color >> 24) && (s->shadow_blur > 0 || s->shadow_x || s->shadow_y)) || s->backdrop_blur >= 1;
}

static void safety_walk(const Node *n, float op, Box *acc, int depth) {
    if (n->type == NODE_RAW || n->s.display_none || depth > 256) return;
    op *= n->s.opacity;
    if (op < 0.004f) return;
    if (n->w > 0 && n->h > 0 && safety_draws(n)) *acc = box_or(*acc, screen_box(n));
    for (const Node *k = n->first; k; k = k->next) safety_walk(k, op, acc, depth + 1);
}

int paint_safety_from = PAINT_SAFETY_Z;

int paint_safety_layer(const Node *n) {
    int from = paint_safety_from >= PAINT_BAR_Z && paint_safety_from <= PAINT_SAFETY_Z ? paint_safety_from : PAINT_SAFETY_Z;
    return n && ui.root && n->parent == ui.root && n->s.z_index >= from;
}

int paint_safety_box(Box *out) {
    Box acc = { 0, 0, 0, 0 };
    for (const Node *l = ui.root ? ui.root->first : NULL; l; l = l->next)
        if (paint_safety_layer(l)) safety_walk(l, 1, &acc, 0);
    if (out) *out = acc;
    return acc.x1 > acc.x0 && acc.y1 > acc.y0;
}

int paint_safety_node(const Node *n) {
    for (int depth = 0; n && depth < 4096; n = n->parent, depth++) if (paint_safety_layer(n)) return 1;
    return 0;
}

/* something in n's subtree draws, its layout not asked: a prompt just mounted has no size until the next layout, and
 * the shell hands the keys over (lord.wayland.focus) in the same commit */
static int safety_any(const Node *n, float op, int depth) {
    if (n->type == NODE_RAW || n->s.display_none || depth > 256) return 0;
    op *= n->s.opacity;
    if (op < 0.004f) return 0;
    if (depth && safety_draws(n)) return 1;
    for (const Node *k = n->first; k; k = k->next) if (safety_any(k, op, depth + 1)) return 1;
    return 0;
}

int paint_safety_prompt(void) {
    for (const Node *l = ui.root ? ui.root->first : NULL; l; l = l->next) {
        int z = (int)l->s.z_index;
        if (l->parent == ui.root && (z == PAINT_PROMPT_Z || z == PAINT_CAPTURE_Z) && safety_any(l, 1, 0)) return 1;
    }
    return 0;
}

void paint_safety(Canvas *c, Box clip) {
    Node *root = ui.root;
    if (!root || clip.x1 <= clip.x0 || clip.y1 <= clip.y0) return;
    const float k = paint_view.k;
    Rect pc = { (int)floorf((clip.x0 - paint_view.x) * k + paint_view.dx), (int)floorf((clip.y0 - paint_view.y) * k + paint_view.dy),
                (int)ceilf((clip.x1 - paint_view.x) * k + paint_view.dx), (int)ceilf((clip.y1 - paint_view.y) * k + paint_view.dy) };
    Rect old = c->clip;
    Rect nc = { pc.x0 > old.x0 ? pc.x0 : old.x0, pc.y0 > old.y0 ? pc.y0 : old.y0, pc.x1 < old.x1 ? pc.x1 : old.x1, pc.y1 < old.y1 ? pc.y1 : old.y1 };
    if (nc.x1 <= nc.x0 || nc.y1 <= nc.y0) return;
    /* what the scene's paint kept is not this picture's: a blurred backdrop is blurred again over the window, and a
     * frosted node is not handed to the GPU's moving wallpaper */
    int cache = paint_blur_cache_on, frost = paint_gpu_frost;
    paint_blur_cache_on = 0;
    paint_gpu_frost = 0;
    canvas_set_clip(c, nc);
    Node *kids[MAX_KIDS];
    int nk = node_children_ordered(root, kids, MAX_KIDS);
    for (int i = 0; i < nk; i++) if (paint_safety_layer(kids[i])) paint_node(c, kids[i], 1);
    canvas_set_clip(c, old);
    paint_blur_cache_on = cache;
    paint_gpu_frost = frost;
}

/* Does the window surface drawn by n take the pointer at (x, y) (layout coordinates)? Set by the compositor (wl.c):
 * a surface's input region (with its subsurfaces') can be smaller than its box. Android's composer (Waydroid's
 * multi-window mode) draws each app as a display-sized transparent window whose input region is only that app's task,
 * and other clients shape their input too: without this check the whole box would take the clicks meant for the
 * windows under it, while the app itself is never given them (wl.c's surface_at already follows the region). */
int (*paint_surface_takes)(const Node *n, float x, float y);

/* The surfaces that let this hit through (a few: one per window the point went through), and whether a is one of
 * their ancestors no bigger than it plus a shadow margin: such a wrapper (the window's frame, its AppHost box) lets
 * the point through too; a larger one (the desktop, a panel holding the window) is hit as before. */
#define HIT_PASS_MAX 8
#define HIT_PASS_MARGIN 64.0f
static const Node *hit_passed[HIT_PASS_MAX];
static int nhit_passed;
static int passes_with(const Node *a) {
    for (int i = 0; i < nhit_passed; i++) {
        const Node *s = hit_passed[i];
        const float m = HIT_PASS_MARGIN;
        if (a->ax < s->ax - m || a->ay < s->ay - m || a->ax + a->w > s->ax + s->w + m || a->ay + a->h > s->ay + s->h + m)
            continue;
        for (const Node *p = s->parent; p; p = p->parent) if (p == a) return 1;
    }
    return 0;
}

static Node *hit(Node *n, float x, float y) {
    if (n->type == NODE_RAW || n->s.display_none || n->s.pointer_none == POINTER_NONE) return NULL;
    float lx = x, ly = y;              /* through the transforms: the box as it is painted */
    if (n->has_tf) affine_apply(n->tf->inv, x, y, &lx, &ly);
    int inside = lx >= n->ax && ly >= n->ay && lx < n->ax + n->w && ly < n->ay + n->h;
    if (n->s.overflow_hidden && !inside) return NULL;
    if (n->type != NODE_TEXT) {
        Node *kids[MAX_KIDS];
        int k = node_children_ordered(n, kids, MAX_KIDS);
        for (int i = k - 1; i >= 0; i--) {
            Node *h = hit(kids[i], x, y);
            if (h) return h;
        }
    }
    if (!inside || n->s.pointer_none == POINTER_BOX_NONE) return NULL;
    /* a window surface outside its input region: the point goes on to what lies under it. Not inside a transform (the
     * Overview's, the app switcher's previews): the box there is not where the surface's own coordinates are. */
    if (n->type == NODE_SURFACE && !n->has_tf && paint_surface_takes && !paint_surface_takes(n, lx, ly)) {
        if (nhit_passed < HIT_PASS_MAX) hit_passed[nhit_passed++] = n;
        return NULL;
    }
    return nhit_passed && passes_with(n) ? NULL : n;
}

Node *hit_test(Node *root, float x, float y) {
    nhit_passed = 0;
    Node *h = root ? hit(root, x, y) : NULL;
    nhit_passed = 0;
    return h;
}

/* The desktop at rest: tf_gc counts paints of transformed subtrees, and with nothing animating that count
 * stands still, so rasters of a window scaled once (the Dock's minimize, a preview, an opening animation)
 * stayed allocated for the whole session (0.8.9.1: 57 to 114 MB on three 1080p displays). Rasters not used
 * for 30 s are freed here; one that is needed again is painted again on its next frame. */
void paint_release_idle(void) {
    uint64_t now = tf_now_ms();
    for (int i = 0; i < TF_CACHE; i++)
        if (tfl[i].px && now - tfl[i].used_at > 30000) {
            free(tfl[i].px);
            memset(&tfl[i], 0, sizeof tfl[i]);
        }
}

/* (memory report) the transform rasters one by one: node, size, scale, valid */
void paint_tf_detail(char *b, size_t n) {
    size_t o = 0;
    uint64_t now = tf_now_ms();
    b[0] = 0;
    for (int i = 0; i < TF_CACHE && o + 64 < n; i++)
        if (tfl[i].px)
            o += (size_t)snprintf(b + o, n - o, " #%d %dx%d k%.2f v%d %lus", tfl[i].node, tfl[i].w, tfl[i].h,
                                  tfl[i].kr, tfl[i].valid, (unsigned long)((now - tfl[i].used_at) / 1000));
}

/* (memory report) the blur cache and the transform rasters: entries holding pixels and their bytes */
void paint_mem_stats(int *nb, size_t *blur, int *nt, size_t *tf, size_t *lay) {
    *lay = (size_t)layer.cap * 5;
    *nb = *nt = 0; *blur = *tf = 0;
    for (int i = 0; i < BC_MAX; i++) if (bcache[i].px) { (*nb)++; *blur += bcache[i].cap * sizeof(uint32_t); }
    for (int i = 0; i < TF_CACHE; i++) if (tfl[i].px) { (*nt)++; *tf += tfl[i].cap * sizeof(uint32_t); }
}
