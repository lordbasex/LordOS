/* cubebg.c — the cube's live background (cubebg.h). */
#include "cubebg.h"
#include "media_int.h"
#include "../cube/bgpace.h"
#include "../cube/guard.h"
#include "../cube/input.h"
#include "../cube/scene.h"
#include "../cube/view.h"
#include "../gpu/gpu.h"
#include "../gpu/gpuext.h"
#include "../hw/power.h"
#include "../outputs.h"
#include "../ui/ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VIS_MS 250                      /* how often the views' visibility is looked at while nothing is drawn */

typedef struct {
    int used, id, out;
    char conn[32];
    GpuTex *tex;
    uint32_t *px;                       /* the CPU's copy (the source's px; freed here, never by media.c) */
    int pw, ph;                         /* px's size */
} Slot;

static Slot slots[OUT_MAX];
static int nfaces = 4, on_battery, still_done;
static double last_pic = -1, last_vis = -1;
static long pictures;
static double last_ms;

static double mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

void cubebg_stats(long *n, double *ms) { if (n) *n = pictures; if (ms) *ms = last_ms; }
/* on battery: a system battery and no charger online (hw/power.c), looked at every 5 s */
static int battery_now(double now) {
    static double at = -1e18;
    if (now - at >= 5000 || now < at) {
        at = now;
        PowerState ps;
        on_battery = power_read("/sys/class/power_supply", &ps) > 0 && ps.has_battery && !ps.on_ac;
    }
    return on_battery;
}

/* the CPU's copy of the picture (a screenshot, a recording, the CPU path's paint): read back from the texture */
static int cpu_read(int id) {
    for (int i = 0; i < OUT_MAX; i++) {
        Slot *sl = &slots[i];
        if (!sl->used || sl->id != id) continue;
        MediaSrc *s = media_src_get(id);
        /* only the aquarium's own picture (scene-only: nothing ever composes a desktop into it, gpuext.h), and only
         * when its real size is the copy's: a texture remade at another size never writes past the copy */
        if (!s || !s->px || !sl->tex || !gpu_tex_current(sl->tex) || !gpu_tex_scene_only_is(sl->tex)) return -1;
        if (!bgpace_read_ok(gpu_tex_width(sl->tex), gpu_tex_height(sl->tex), sl->pw, sl->ph, s->w, s->h, s->px == sl->px)) return -1;
        return gpu_tex_read_rows(sl->tex, (uint8_t *)s->px, 0, s->h, 1);
    }
    return -1;
}

static void slot_close(Slot *sl) {
    MediaSrc *s = sl->used ? media_src_get(sl->id) : NULL;
    if (s && s->live_gl) {
        s->gtex = NULL;
        s->px = NULL;
        media_src_close(s);
    }
    free(sl->px);
    gpu_tex_free(sl->tex);
    memset(sl, 0, sizeof *sl);
}

void cubebg_release_all(void) {
    for (int i = 0; i < OUT_MAX; i++) if (slots[i].used) slot_close(&slots[i]);
    still_done = 0;
    last_pic = -1;
    cube_view_background_free();
}

void cubebg_lost(void) {
    for (int i = 0; i < OUT_MAX; i++) {
        Slot *sl = &slots[i];
        if (!sl->used) continue;
        MediaSrc *s = media_src_get(sl->id);
        if (s) { s->gtex = NULL; s->cpu_stale = 0; }
        gpu_tex_free(sl->tex);
        sl->tex = NULL;
    }
    still_done = 0;
    last_pic = -1;
}

int cubebg_open(const char *conn, int out, int faces) {
    if (!conn || !*conn || strlen(conn) >= sizeof slots[0].conn || out < 0 || out >= OUT_MAX || !gpu_active()) return 0;
    if (faces >= 3 && faces <= CUBE_FACES_MAX) nfaces = faces;
    Slot *free_sl = NULL;
    for (int i = 0; i < OUT_MAX; i++) {
        Slot *sl = &slots[i];
        if (sl->used && !strcmp(sl->conn, conn)) {
            MediaSrc *s = media_src_get(sl->id);
            if (s && s->live_gl) { sl->out = out; return sl->id; }
            slot_close(sl);
        }
        if (!sl->used && !free_sl) free_sl = sl;
    }
    if (!free_sl) return 0;
    MediaSrc *s = media_src_new(SK_IMAGE, "cube");
    if (!s) return 0;
    s->live_gl = 1;
    s->opaque = 1;
    s->xrgb = 1;
    s->view.fit = 1;                    /* cover the display (the picture has its shape) */
    s->cpu_read = cpu_read;
    free_sl->used = 1;
    free_sl->id = s->id;
    free_sl->out = out;
    snprintf(free_sl->conn, sizeof free_sl->conn, "%s", conn);
    still_done = 0;
    last_pic = -1;                      /* a first picture at the next pass */
    return s->id;
}

/* some view of this source shows (each view's hidden flag set for media_src_present) */
static int visible(MediaSrc *s, int unseen) {
    int any = 0;
    for (int v = 0; v < MEDIA_VIEW_NODES; v++) {
        Node *n = media_src_view_at(s, v);
        int h = n ? media_view_hidden(n, unseen) : 1;
        s->view_hidden[v] = (unsigned char)h;
        if (n && !h) any = 1;
    }
    return any;
}

/* the picture of one display: drawn into its texture, then shown (a present where its views show) */
static void draw_slot(Slot *sl, MediaSrc *s, float main_aspect, double now) {
    int W = 0, H = 0;
    if (gpu_out_size(sl->out, &W, &H) || W <= 0 || H <= 0) return;
    const CubeState *st = cube_core();
    int q = cube_core_start_quality();
    CubeBgParams p = {
        .main_aspect = main_aspect > 0 ? main_aspect : (float)W / (float)H,
        .nfaces = nfaces,
        .quality = q == CUBE_Q_LOW ? CUBE_SQ_LOW : q == CUBE_Q_MEDIUM ? CUBE_SQ_MEDIUM : CUBE_SQ_HIGH,
        .fish = st->cfg.fish,
        .reduce_motion = st->cfg.reduce,
        /* the picture at a part of the display's size, scaled up by the compositor (water is soft anyway): measured
         * per picture at 1080p (docs/CUBE.md): RX 580 0.2-0.3 ms at any scale; UHD 630 about 2 ms at half size */
        .scale = gpu_lowend() || media_gpu_shared_memory() ? 0.5f : 0.75f,
        .time_s = now / 1000.0,
        .dt = last_pic >= 0 ? (float)fmin(0.1, (now - last_pic) / 1000.0) : 0,
    };
    int rc = cube_view_background(sl->out, &sl->tex, W, H, &p);
    /* the texture may have been remade at another size even when drawing failed: whatever happened, the source shows
     * and reads it only while its real size is the copy's (cpu_read checks it again) */
    int tw = gpu_tex_width(sl->tex), th = gpu_tex_height(sl->tex);
    if (rc || !sl->tex || tw <= 0 || th <= 0 || !gpu_tex_scene_only_is(sl->tex)) {
        if (!bgpace_read_ok(tw, th, sl->pw, sl->ph, s->w, s->h, s->px == sl->px)) { s->gtex = NULL; s->cpu_stale = 0; }
        return;
    }
    if (!s->px || s->px != sl->px || sl->pw != tw || sl->ph != th) {
        /* the CPU's copy: zero pages until a capture reads the picture back into it (cpu_read) */
        uint32_t *px = calloc((size_t)tw * th, 4);
        if (!px) { s->gtex = NULL; s->cpu_stale = 0; return; }
        free(sl->px);
        s->px = sl->px = px;
        sl->pw = tw;
        sl->ph = th;
        s->w = tw;
        s->h = th;
    }
    s->gtex = sl->tex;
    s->gtex_flip = 1;                   /* a framebuffer's picture: its first row is the bottom */
    s->cpu_stale = 1;
    s->frame_seq++;
    if (s->gpu_drawn) media_src_present(s);
    else media_src_damage(s);           /* not drawn by the GPU yet: its view is painted once, as a GPU picture */
}

double cubebg_tick(int unseen, double idle_ms, double refresh_hz, float main_aspect) {
    int any = 0;
    for (int i = 0; i < OUT_MAX; i++) any |= slots[i].used;
    if (!any) return -1;
    double now = mono_ms();
    CubeEnv e;
    cube_guard_env(&e);
    int why = cube_core_available(&e);
    BgPaceEnv pe = {
        .wanted = 1,
        .off = why == CUBE_WHY_OFF || why == CUBE_WHY_CPU || why == CUBE_WHY_SOFTWARE || why == CUBE_WHY_SLOW || !gpu_active(),
        .cube_open = cube_core_is_open(),
        .locked = e.locked,
        .battery = battery_now(now),
        .reduce_motion = cube_core()->cfg.reduce,
        .idle_ms = idle_ms,
        .refresh_hz = refresh_hz,
    };
    /* who sees it: looked at with every picture, and every VIS_MS while none is drawn */
    int vis = 0;
    MediaSrc *src[OUT_MAX] = { 0 };
    for (int i = 0; i < OUT_MAX; i++) {
        if (!slots[i].used) continue;
        src[i] = media_src_get(slots[i].id);
        if (!src[i] || !src[i]->live_gl) { slot_close(&slots[i]); src[i] = NULL; continue; }
    }
    int look = last_vis < 0 || now - last_vis >= VIS_MS || now < last_vis;
    static int was_visible;
    if (look) {
        last_vis = now;
        for (int i = 0; i < OUT_MAX; i++) if (src[i]) vis |= visible(src[i], unseen);
        if (vis && !was_visible) last_pic = -1;    /* shown again: a new picture at once */
        was_visible = vis;
    } else vis = was_visible;
    pe.visible = vis;
    double next = -1;
    if (!bgpace_due(&pe, now, last_pic, still_done, &next)) {
        double wait = next >= 0 ? next - now : -1;
        double vwait = VIS_MS - (now - last_vis);
        if (vwait < 1) vwait = 1;
        if (pe.off) return -1;
        return wait >= 0 && wait < vwait ? (wait < 1 ? 1 : wait) : vwait;
    }
    if (!gpu_make_current()) return -1;
    double t0 = mono_ms();
    for (int i = 0; i < OUT_MAX; i++) {
        if (!src[i]) continue;
        int shows = 0;
        for (int v = 0; v < MEDIA_VIEW_NODES; v++) if (media_src_view_at(src[i], v) && !src[i]->view_hidden[v]) shows = 1;
        /* a display that shows none of it keeps its last picture; one never drawn gets its first */
        if (shows || !src[i]->gtex) draw_slot(&slots[i], src[i], main_aspect, now);
    }
    last_ms = mono_ms() - t0;
    pictures++;
    last_pic = now;
    if (pe.reduce_motion) still_done = 1;
    double r = bgpace_rate(&pe);
    return r > 0 ? 1000.0 / r : -1;
}
