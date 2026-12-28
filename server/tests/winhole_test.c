/* winhole_test.c: no pixel of what is behind an app's window shows between the window's frame and its content (GitHub #691).
 * wl.c, ui/paint.c and gpu.c are the real ones; the frame is composed offscreen on a render node, never on a display.
 *
 *   build/winhole-test <render node>        77 when there is no EGL on it
 *
 * On the GPU path the UI has a hole where an app's content goes, and the GPU draws the content under it. A hole that
 * covers a pixel the content doesn't lets the windows below show in that pixel. A screen capture opens no hole, so it
 * never had it: the reporter had to photograph the screen.
 *
 * The scene: an app's window (magenta) that fills the desktop, and over it a window with a frame as themes/default draws
 * it (nothing in it is magenta) whose content is another app's. It is painted still at many places, and dragged with the
 * drag layer (ui/paint.c), at the display scales LordOS offers. */
#include "../src/wl/wl.c"

#include "../src/gpu/gpuext.h"
#include "../src/media/media_int.h"
#include "../src/ui/grab.h"
#include "winhole.h"

#include <fcntl.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

enum { LW = 480, LH = 320, TITLE = 40, WW = 260, WH = 200 };        /* logical */
#define BEHIND 0xffff00ffu
#define CONTENT 0xff20c040u

static Node *view(Node *parent, int type) {
    Node *n = node_new(type);
    if (parent) node_append(parent, n);
    return n;
}
static void sn(Node *n, const char *k, double v) { if (style_set_number(&n->s, k, v)) { printf("unknown style %s\n", k); fails++; } node_invalidate(n); }
static void ss(Node *n, const char *k, const char *v) { if (style_set_string(&n->s, k, v)) { printf("unknown style %s=%s\n", k, v); fails++; } node_invalidate(n); }

/* an app's surface with a buffer of one colour, as a client that renders at the display's scale sends it */
static Surf *app(int slot, int id, int lw, int lh, float k, uint32_t argb) {
    Surf *s = calloc(1, sizeof *s);
    s->id = id;
    s->role = R_TOPLEVEL;
    s->mapped = s->content = s->opaque = 1;
    s->bscale = 1;
    s->alpha = UINT32_MAX;
    s->lw = lw;
    s->lh = lh;
    s->conf_w = lw;
    s->conf_h = lh;
    s->w = (int)lroundf(lw * k);
    s->h = (int)lroundf(lh * k);
    s->px = malloc((size_t)s->w * s->h * 4);
    for (int i = 0; i < s->w * s->h; i++) s->px[i] = argb;
    s->tex_dirty = s->tex_full = 1;
    surfs[slot] = s;
    return s;
}
static void app_free(int slot) {
    Surf *s = surfs[slot];
    surfs[slot] = NULL;
    gpu_tex_free(s->tex);
    free(s->px);
    free(s);
}

typedef struct { Node *root, *win; Canvas c; uint32_t *px, *shown; float k; } Scene;

/* what the window over it has: an app's surface; one whose app draws a 10 px shadow around its window, outside the box
 * the theme gives it; or a machine's picture that is a GPU texture (media/mview.c, wl_paint_media) */
enum { K_APP, K_CSD, K_MEDIA, K_ALL };
static int kind;
static const char *const kname[K_ALL] = { "app", "app with a shadow", "machine" };
static MediaSrc *vm;
static void scene_open(Scene *s, float k, float x, float y) {
    ui_reset();
    s->k = k;
    s->root = view(NULL, NODE_VIEW);
    ui.root = s->root;
    ui.width = LW;
    ui.height = LH;
    Node *b = view(s->root, NODE_SURFACE);
    b->term = 1;
    ss(b, "position", "absolute");
    sn(b, "left", 0); sn(b, "top", 0); sn(b, "width", LW); sn(b, "height", LH);
    Node *w = s->win = view(s->root, NODE_VIEW);
    ss(w, "position", "absolute");
    sn(w, "left", x); sn(w, "top", y); sn(w, "width", WW); sn(w, "height", WH);
    sn(w, "borderWidth", 1); sn(w, "borderColor", 0xff3a3a40); sn(w, "borderRadius", 12);
    sn(w, "backgroundColor", 0xff1f1f23);
    ss(w, "overflow", "hidden");
    Node *t = view(w, NODE_VIEW);
    sn(t, "height", TITLE); sn(t, "backgroundColor", 0xff2b2b30);
    Node *sep = view(w, NODE_VIEW);
    sn(sep, "height", 1); sn(sep, "backgroundColor", 0xff3a3a40);
    Node *a = view(w, kind == K_MEDIA ? NODE_MEDIA : NODE_SURFACE);
    a->term = 2;
    sn(a, "flexGrow", 1);
    app(0, 1, LW, LH, k, BEHIND);
    const int csd = kind == K_CSD;
    Surf *f = app(1, 2, WW - 2 + csd * 20, WH - 2 - TITLE - 1 + csd * 20, k, CONTENT);
    f->gx = f->gy = csd * 10;
    f->conf_w = WW - 2;
    f->conf_h = WH - 2 - TITLE - 1;
    if (kind == K_MEDIA) {                      /* its picture: the other app's pixels, filling the box */
        vm = media_src_new(SK_IMAGE, "");
        vm->px = f->px;
        vm->w = f->w;
        vm->h = f->h;
        vm->opaque = 1;
        vm->view.fit = 1;
        vm->gtex = gpu_tex_pixels(NULL, f->px, f->w, f->h, 1);
        a->term = vm->id;
    }
    int W = (int)ceilf(LW * k), H = (int)ceilf(LH * k);
    s->px = calloc((size_t)W * H, 4);
    s->shown = calloc((size_t)W * H, 4);
    canvas_init(&s->c, s->px, W, H, W);
    paint_view = (PaintView){ 0, 0, k, 0, 0, 0 };
}
static void scene_close(Scene *s) {
    ui_reset();
    if (vm) { gpu_tex_free(vm->gtex); memset(vm, 0, sizeof *vm); vm = NULL; }
    app_free(0);
    app_free(1);
    free(s->px);
    free(s->shown);
    paint_view = (PaintView){ 0, 0, 1, 0, 0, 0 };
}

/* another display repaints (its clock), which makes the list of app windows again, and then this one shows an app's new
 * content alone: it composes with that list and its own UI as it was */
static void other_display(Scene *s) {
    int W = s->c.w, H = s->c.h;
    uint32_t *px = calloc((size_t)W * H, 4);
    Canvas c;
    canvas_init(&c, px, W, H, W);
    PaintView keep = paint_view;
    paint_view = (PaintView){ LW, 0, 1, 0, 0, 1 };      /* beside this one, at 100 % */
    ui.damage = (Box){ LW, 0, 2 * LW, LH };
    paint_root_clear(&c, s->root, 0);
    ui.damage = (Box){ 0, 0, 0, 0 };
    paint_view = keep;
    free(px);
}

/* one frame, as main.c's paint_out and the GPU's compose (paint 0: composed again with nothing painted). How many of the
 * window's pixels show what is behind it; the rounded corners, where what is behind does belong, are left out. at: where
 * the first one is */
static int frame(Scene *s, int paint, int capture, int *atx, int *aty) {
    if (paint) {
        layout_root(s->root, LW, LH);
        paint_damage(s->root);
        ui.damage = (Box){ 0, 0, LW, LH };
        canvas_set_clip(&s->c, (Rect){ 0, 0, s->c.w, s->c.h });
        paint_capture_mode = capture;
        paint_root_clear(&s->c, s->root, 0);
        paint_capture_mode = 0;
        ui.damage = (Box){ 0, 0, 0, 0 };
    }
    if (capture) memcpy(s->shown, s->px, (size_t)s->c.w * s->c.h * 4);
    else if (winhole_compose(&s->c, wl_gpu_draw_layer, s->shown)) { CHECK(0, "the GPU didn't compose the frame"); return 0; }
    const float k = s->k, r = 14 * k;
    /* inside the frame's own edge, whose pixels it covers only in part */
    const float fx0 = s->win->ax * k, fy0 = s->win->ay * k, fx1 = fx0 + WW * k, fy1 = fy0 + WH * k;
    int n = 0, green = 0;
    for (int y = (int)ceilf(fy0) + 1; y < (int)floorf(fy1) - 1; y++)
        for (int x = (int)ceilf(fx0) + 1; x < (int)floorf(fx1) - 1; x++) {
            if (((float)x < fx0 + r || (float)x > fx1 - r) && ((float)y < fy0 + r || (float)y > fy1 - r)) continue;
            uint32_t p = s->shown[(size_t)y * s->c.w + x];
            int red = (int)(p >> 16 & 255), g = (int)(p >> 8 & 255);
            green += g > red + 60;
            if (red <= g + 24) continue;        /* the frame is grey and the content green: only what is behind is redder */
            if (!n++) { *atx = x; *aty = y; }
        }
    CHECK(green > (WW - 8) * k * (WH - TITLE - 8) * k * 0.9f, "the app's content isn't there: %d pixels", green);
    return n;
}

static void at_rest(float k) {
    int bad = 0, holes = 0, cap = 0, n = 0, fx = 0, fy = 0;
    float bx = 0, by = 0;
    for (int i = 0; i < 24; i++) {
        /* whole places, as a drag leaves them, and the halves and thirds a centred or tiled window gets */
        float x = 20 + i + (i % 3 == 1 ? 0.5f : i % 3 == 2 ? 1 / 3.0f : 0), y = 30 + i % 7 + (i % 4 == 3 ? 0.5f : 0);
        Scene s;
        int ax = 0, ay = 0;
        scene_open(&s, k, x, y);
        int h = frame(&s, 1, 0, &ax, &ay);
        if (h && !bad++) { bx = x; by = y; fx = ax; fy = ay; }
        holes += h;
        cap += frame(&s, 1, 1, &ax, &ay);
        n++;
        scene_close(&s);
    }
    CHECK(!bad, "%s, %g %%, still: at %d of %d places what is behind shows (%d pixels; the first at window %g,%g: pixel %d,%d)",
          kname[kind], k * 100, bad, n, holes, bx, by, fx, fy);
    CHECK(!cap, "%s, %g %%, still: %d pixels of what is behind in a screen capture", kname[kind], k * 100, cap);
}

static void dragged(float k, float x0, float y0) {
    Scene s;
    int bad = 0, two = 0, holes = 0, fx = 0, fy = 0, first = -1, n = 0, ax, ay;
    scene_open(&s, k, x0, y0);
    frame(&s, 1, 0, &ax, &ay);
    paint_layer_begin(s.win->id, 0);            /* the press on the title bar (ui/grab.c) */
    paint_layer_view(0);
    long renders, blits;
    paint_layer_stats(&renders, &blits);
    for (int i = 0; i < 40; i++, n++) {
        /* whole logical steps and nothing laid out again, as grab_motion does it: the layer is painted once */
        s.win->s.pos[EDGE_L] = (Dim){ x0 + (float)(i < 20 ? i : 40 - i), UNIT_PX };
        s.win->s.pos[EDGE_T] = (Dim){ y0 + (float)(i / 3), UNIT_PX };
        node_moved(s.win);
        int h = frame(&s, 1, 0, &ax, &ay);
        if (h && !bad++) { first = i; fx = ax; fy = ay; }
        holes += h;
        other_display(&s);
        two += frame(&s, 0, 0, &ax, &ay) > 0;
    }
    paint_layer_stats(&renders, &blits);
    paint_layer_end();
    CHECK(!two, "%s, %g %%, dragged from %g,%g: in %d of %d frames composed after another display's what is behind shows", kname[kind], k * 100, x0, y0, two, n);
    int h = frame(&s, 1, 0, &ax, &ay);                      /* released */
    CHECK(!h, "%s, %g %%, dragged from %g,%g and released: %d pixels of what is behind", kname[kind], k * 100, x0, y0, h);
    renders %= 1000;                        /* (with 1000 for each copy of what is below) */
    CHECK(blits == n && renders == 1, "%s, %g %%, dragged: the drag layer was used in %ld of %d frames and painted %ld times, so the test checks nothing",
          kname[kind], k * 100, blits, n, renders);
    CHECK(!bad, "%s, %g %%, dragged from %g,%g: in %d of %d frames what is behind shows (%d pixels; the first in frame %d: pixel %d,%d)",
          kname[kind], k * 100, x0, y0, bad, n, holes, first, fx, fy);
    scene_close(&s);
}

int main(int argc, char **argv) {
    if (argc != 2) { printf("usage: winhole-test RENDER_NODE\n"); return 2; }
    int fd = open(argv[1], O_RDWR | O_CLOEXEC);
    if (fd < 0 || gpu_init_offscreen(fd)) { printf("skipped: no surfaceless GLES2 context on %s\n", argv[1]); return 77; }
    /* every scale of outputs.h */
    static const float ks[] = { 0.75f, 0.8f, 1, 1.25f, 1.5f, 1.75f, 2, 2.25f, 2.5f, 2.75f, 3 };
    const size_t nk = sizeof ks / sizeof *ks;
    for (size_t i = 0; i < K_ALL * nk; i++) {
        const float k = ks[i % nk];
        kind = (int)(i / nk);
        at_rest(k);
        if (kind == K_MEDIA) continue;          /* a window with one has no drag layer: every frame is painted as at rest */
        dragged(k, 20, 30);
        dragged(k, 21, 31);
        dragged(k, 20.5f, 30.5f);
        dragged(k, 20 + 1 / 3.0f, 30 + 2 / 3.0f);
    }
    printf("winhole (%s): %d checks, %d failed\n", winhole_renderer(), checks, fails);
    return fails != 0;
}
