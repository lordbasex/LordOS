/* cube_bench.c — the desktop cube's GPU harness (docs/CUBE.md "Tests and measurements"). It runs lord-server's cube code
 * (src/cube: the state machine, the prism pass, the snapshots, the aquarium when linked) on a surfaceless GPU context of
 * a render node (gpu_init_offscreen): never a display, never the session's.
 *
 * By default the context is Mesa's llvmpipe (LIBGL_ALWAYS_SOFTWARE=1 GBM_ALWAYS_SOFTWARE=1 are set before EGL starts),
 * so it is safe to run anywhere and proves correctness only: llvmpipe's frame times say nothing about a real GPU. --hw
 * uses the render node's own driver (tools/cube/bench-real-gpu.sh; on the maintainer's machine only with his OK).
 *
 *   build/cube-bench perf  [--hw] [--render NODE] [--size WxH] [--faces N] [--quality low,medium,high] [--frames N]
 *                          [--fish N] [--csv FILE] [--models DIR]   (DIR: the converted pack's .glb; else stand-in fish)
 *        per quality level: the cube open with N faces (snapshots of synthetic desktops), rotating continuously (a
 *        drag, then the spring), F frames; prints and writes the time per frame (p50, p95, p99, max) of the cube's
 *        draw with the GPU finished, the read-back's own cost measured apart and taken out
 *   build/cube-bench live  [--hw] [--outs N] [--size WxH] [--faces N] [--quality Q] [--frames N] [--fish N] [--models DIR]
 *                          [--ui-damage F] [--paint-ms MS]
 *        the frame lord-server draws on every display while the cube shows (main.c cube_frame), for N displays (3 by
 *        default) in turn, each phase finished on the GPU and timed apart: the UI's damage uploaded (F: the share of the
 *        display, 0 = what 0.8.10 after the fix sends, 1 = the whole UI repainted every frame), the live face composed
 *        from the UI texture, the prism with the aquarium (one scene framebuffer per display, as live); MS: a CPU paint
 *        of that many ms per display and frame (busy, to stand for paint_out). The first frames (compiles, the tank's
 *        build, the models) are printed apart, and every interval goes through the quality guard as main.c feeds it, so
 *        the run says whether the guard would step down. No page flip and no vblank: the times are the work alone.
 *   build/cube-bench scene [--hw] [--render NODE] SCRIPT OUTDIR
 *        a scripted scene, one command a line (# comments):
 *          size W H | faces N [current I] [rtl] | open rotate|switch [to I] | key NAME [n] | drag DX DY FRAMES |
 *          click X Y | wheel STEPS | frames N | quality auto|low|medium|high | glass G | fish N | reduce 0|1 |
 *          shot NAME (OUTDIR/NAME.ppm) | close | expect open|closed | expect front I | expect quality Q
 *   build/cube-bench secure [--hw] [--render NODE]
 *        the security checks that need a GPU: a snapshot's protected boxes (protected window, secret field, handsDeny,
 *        person-only, the system band) are filled before it is kept, so the face drawn on the cube shows none of their
 *        pixels; a negative control without guarded boxes shows them (the detector works); the snapshot texture is
 *        no-readback (gpu_tex_read, gpu_tex_read_rows refuse it); a closed cube draws nothing of another desktop;
 *        the kill switch and every guard keep it closed with the GPU up
 * Exit: 0 passed, 1 failed, 77 no render node / no surfaceless EGL (skipped). */
#include "../src/gpu/gpu.h"
#include "../src/gpu/gpuext.h"
#include "../src/cube/input.h"
#include "../src/cube/view.h"
#include "../src/cube/snap.h"
#include "../src/cube/guard.h"
#include "../src/ui/ui.h"

#include <GLES2/gl2.h>

#include <dirent.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* the aquarium registers its scene when it is linked in (mk/cubeqa.mk links it when its files are there) */
void aquarium_register(void) __attribute__((weak));
/* --models DIR: the converted pack's .glb read from a folder (the test build has no codesig: AQUA_NO_CODESIG) */
typedef char *(*AquaLoadFn)(const char *rel, size_t max, size_t *len, char *why, size_t whylen);
void aquarium_set_loader(AquaLoadFn fn) __attribute__((weak));
static const char *models_dir;
static char *load_models(const char *rel, size_t max, size_t *len, char *why, size_t whylen) {
    const char *base = strrchr(rel, '/');
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", models_dir, base ? base + 1 : rel);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(why, whylen, "missing"); return NULL; }
    char *b = malloc(max + 1);
    size_t n = b ? fread(b, 1, max + 1, f) : 0;
    fclose(f);
    if (!b || n > max) { free(b); snprintf(why, whylen, "too big"); return NULL; }
    *len = n;
    return b;
}

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* ---- the context ---- */

static int hw;
static const char *render_node;
static int open_context(void) {
    if (!hw) {
        setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
        setenv("GBM_ALWAYS_SOFTWARE", "1", 1);
        setenv("LP_NUM_THREADS", "2", 0);      /* llvmpipe on a shared machine: two threads unless told otherwise */
    }
    char path[300] = "";
    if (render_node) snprintf(path, sizeof path, "%s", render_node);
    else {
        DIR *d = opendir("/dev/dri");
        struct dirent *e;
        while (d && (e = readdir(d)))
            if (!strncmp(e->d_name, "renderD", 7) && (!path[0] || strcmp(e->d_name, path + 9) < 0)) snprintf(path, sizeof path, "/dev/dri/%s", e->d_name);
        if (d) closedir(d);
    }
    if (!path[0]) { printf("skipped: needs a render node (/dev/dri/renderD*)\n"); return 77; }
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0 || gpu_init_offscreen(fd)) { printf("skipped: no surfaceless GLES2 context on %s\n", path); return 77; }
    const char *r = gpu_renderer();
    int soft = strstr(r, "llvmpipe") || strstr(r, "softpipe") || strstr(r, "swrast");
    if (!hw && !soft) { fprintf(stderr, "cube-bench: %s is not a software renderer; refusing without --hw\n", r); return 2; }
    printf("cube-bench: %s on %s%s\n", r, path, soft ? " (software: correctness only, its times say nothing about a real GPU)" : "");
    return 0;
}

/* ---- synthetic desktops ---- */

#define MAGENTA 0xffff00ffu     /* the "secret" colour: only ever inside a guarded box */
#define WINDOW  0xff2fbf71u
static uint32_t desk_bg(int k) { static const uint32_t c[] = { 0xff1d3557, 0xff2a2f4f, 0xff264653, 0xff3d2c4f, 0xff1b4332, 0xff3a2e39, 0xff22333b, 0xff283618, 0xff4a2c2a }; return c[k % 9]; }
static uint32_t *desk_px;
static int desk_w, desk_h;
/* desktop k: its background, two windows, and (with secrets) the guarded boxes painted MAGENTA */
static void make_desktop(int k, int W, int H, const Box *secret, int nsecret) {
    free(desk_px);
    desk_w = W;
    desk_h = H;
    desk_px = malloc((size_t)W * H * 4);
    for (int i = 0; i < W * H; i++) desk_px[i] = desk_bg(k);
    for (int y = H / 6; y < H / 2; y++) for (int x = W / 10; x < W / 2; x++) desk_px[y * W + x] = WINDOW;
    for (int y = H / 2; y < H * 5 / 6; y++) for (int x = W / 2; x < W * 9 / 10; x++) desk_px[y * W + x] = WINDOW ^ (uint32_t)(k * 0x101010);
    for (int s = 0; s < nsecret; s++)
        for (int y = (int)secret[s].y0; y < (int)secret[s].y1 && y < H; y++)
            for (int x = (int)secret[s].x0; x < (int)secret[s].x1 && x < W; x++)
                if (x >= 0 && y >= 0) desk_px[y * W + x] = MAGENTA;
}

/* ---- the snapshot host (src/cube/snap.h) ---- */

static Node *tree_root;
static int disp_w = 1280, disp_h = 720;
static const Node *host_root(void) { return tree_root; }
static int host_layer1_busy(void) { return 0; }
static int host_display(int i, CubeSnapDisplay *d) {
    if (i) return 0;
    memset(d, 0, sizeof *d);
    d->gpu_out = 0;
    d->v = (CubeSnapView){ 0, 0, 1, 0, 0, disp_w, disp_h };
    d->settled = 1;
    d->upright = 1;
    return 1;
}
static int composes, last_nfill;
/* lord-server draws the output's newest frame with gpu_snap_compose; here the synthetic desktop's texture goes through
 * gpu_snap_compose_tex, the same code from a texture: the scaling, the fill of the boxes snap.c computed and the
 * no-readback tag are all production code, only the source picture is ours */
static int host_compose(int gpu_out, void **dst, int w, int h, const Rect *fill, int nfill, unsigned fill_argb) {
    (void)gpu_out;
    composes++;
    last_nfill = nfill;
    GpuTex *src = gpu_tex_pixels(NULL, desk_px, desk_w, desk_h, 1);
    if (!src) return -1;
    GpuTex *t = *dst;
    int r = gpu_snap_compose_tex(src, &t, w, h, fill, nfill, fill_argb);
    gpu_tex_free(src);
    *dst = t;
    return r;
}
static void host_free(void *t) { gpu_tex_free(t); }
/* the snapshots' clock (ms, monotonic); a snapshot is kept only right after the person's own press (guard.h) */
static double snap_clock = 1e6;
static double host_now(void) { return snap_clock; }
static const CubeSnapHost HOST = { .root = host_root, .media_protected = NULL, .layer1_busy = host_layer1_busy, .display = host_display,
                                   .compose = host_compose, .free_tex = host_free, .generation = gpu_generation, .now = host_now, .pi = 0 };
/* what main.c does when the person presses a key before a desktop switch, then lord.cube.snapshot */
static int take_pressed(const char *id) {
    snap_clock += 2000;
    cube_guard_person_press(snap_clock);
    snap_clock += 60;
    return cube_snap_take(id);
}

/* the guards' answers: a GPU (llvmpipe counts as one here: the harness tests the code, not the policy on software
 * renderers), no capture, prompt, agent or greeter, an upright display */
static int yes(void) { return 1; }
static int no(void) { return 0; }
static const CubeGuardHost GUARDS = { yes, no, no, no, no, yes, no };

/* a node with a box on screen */
static Node *node(Node *parent, float x, float y, float w, float h) {
    Node *n = calloc(1, sizeof *n);
    n->parent = parent;
    n->x = x; n->y = y; n->w = w; n->h = h;
    n->prev_box = (Box){ x, y, x + w, y + h };
    n->prev_full = n->prev_box;
    if (parent) {
        if (parent->last) { parent->last->next = n; n->prev = parent->last; } else parent->first = n;
        parent->last = n;
    }
    return n;
}

/* ---- the cube ---- */

static char ev_type[16], ev_json[600];
static void on_emit(const char *type, const char *json) { snprintf(ev_type, sizeof ev_type, "%s", type); snprintf(ev_json, sizeof ev_json, "%s", json); }
static void on_closed(int why) { (void)why; }
static const CubeEnv ENV_OK = { .gpu = 1, .display_ok = 1 };
static double sim_t = 1000;
static CubeFrame frame;
static int W = 1280, H = 720;
static uint32_t *out_px;

static void layer_none(int layer) { (void)layer; }
/* gpu_offscreen_draw passes out -1 (no display); the snapshots are kept for GPU output 0 (host_display), so the cube is
 * drawn as output 0's frame: its faces are those snapshots (the live face's composition fails without a display, so it
 * gets its miniature) */
static void view_out0(void *ctx, int out, int w, int h) { (void)out; cube_view_draw(ctx, 0, w, h); }
static int draw_frame(void) {
    sim_t += 1000.0 / 60;
    cube_core_tick(&ENV_OK, sim_t);
    return gpu_offscreen_draw(W, H, view_out0, &frame, out_px);
}
static void empty_draw(void *ctx, int out, int w, int h) { (void)ctx; (void)out; (void)w; (void)h; }
/* a measured frame: the cube drawn into a render target kept for the whole run (no allocation, no read-back), then
 * glFinish: the time is the CPU work plus the GPU's, as one shown frame costs */
static GLuint perf_fbo, perf_tex;
static int timed_frame(void) {
    if (!perf_fbo) {
        glGenTextures(1, &perf_tex);
        glBindTexture(GL_TEXTURE_2D, perf_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glGenFramebuffers(1, &perf_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, perf_fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, perf_tex, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return -1;
    }
    sim_t += 1000.0 / 60;
    cube_core_tick(&ENV_OK, sim_t);
    glBindFramebuffer(GL_FRAMEBUFFER, perf_fbo);
    glViewport(0, 0, W, H);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    view_out0(&frame, -1, W, H);
    glFinish();
    return glGetError() == GL_NO_ERROR ? 0 : -1;
}

static CubeOpenReq request(int n, int mode, int current, int to, int rtl) {
    CubeOpenReq r;
    memset(&r, 0, sizeof r);
    r.mode = mode; r.n = n; r.current = current; r.to = to; r.rtl = rtl;
    for (int i = 0; i < n; i++) {
        snprintf(r.faces[i].id, sizeof r.faces[i].id, "d%d", i + 1);
        r.faces[i].has_mini = 1;
        r.faces[i].nframes = 2;
        r.faces[i].frames[0] = (CubeRect){ 0.1f, 0.15f, 0.4f, 0.35f };
        r.faces[i].frames[1] = (CubeRect){ 0.5f, 0.5f, 0.4f, 0.33f };
        r.faces[i].accent = 0xff7a59;
    }
    return r;
}
/* snapshots of faces 1..n-1 (face 0 is the live one) */
static int snap_faces(int n) {
    int kept = 0;
    for (int i = 1; i < n; i++) {
        char id[16];
        snprintf(id, sizeof id, "d%d", i + 1);
        make_desktop(i, disp_w, disp_h, NULL, 0);
        int ok = take_pressed(id) == 1;
        kept += ok;
        CHECK(ok && cube_snap_tex(0, id) != NULL, "snapshot of %s kept (composes %d)", id, composes);
    }
    return kept;
}
static void write_ppm(const char *path, const uint32_t *px, int w, int h) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    /* gpu_offscreen_draw's rows: bottom-up (GL's) */
    for (int y = h - 1; y >= 0; y--)
        for (int x = 0; x < w; x++) { uint32_t p = px[y * w + x]; unsigned char c[3] = { (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p }; fwrite(c, 1, 3, f); }
    fclose(f);
}
static long count_px(const uint32_t *px, int n, int (*pred)(uint32_t)) { long c = 0; for (int i = 0; i < n; i++) c += pred(px[i]); return c; }
static int is_magenta(uint32_t p) { int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255; return r > 150 && b > 150 && g < 80 && abs(r - b) < 70; }
static int is_window(uint32_t p) { int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255; return g > 120 && g > r + 40 && g > b + 20; }
static int nonblack(uint32_t p) { return (p & 0xffffff) != 0; }

static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double pct(double *v, int n, double p) { int i = (int)(p * (n - 1) + 0.5); return v[i < 0 ? 0 : i >= n ? n - 1 : i]; }

/* ---- perf ---- */

static int perf(int faces, const char *qualities, int nframes, int fish, const char *csv) {
    FILE *cf = csv ? fopen(csv, "a") : NULL;
    if (cf && ftell(cf) == 0) fprintf(cf, "renderer,w,h,faces,fish,quality,frames,p50_ms,p95_ms,p99_ms,max_ms,readback_ms_not_subtracted,fps_p95\n");
    disp_w = W; disp_h = H;
    printf("cube-bench perf: %dx%d, %d faces, %d fish, %d frames each\n", W, H, faces, fish, nframes);
    printf("  snapshots kept: %d of %d\n", snap_faces(faces), faces - 1);
    /* the read-back alone (gpu_offscreen_draw with nothing drawn), taken out of every frame */
    double rb[40];
    for (int i = 0; i < 40; i++) { double t0 = now_ms(); gpu_offscreen_draw(W, H, empty_draw, NULL, out_px); rb[i] = now_ms() - t0; }
    qsort(rb, 40, sizeof rb[0], cmp_d);
    double readback = pct(rb, 40, 0.5);
    char list[64];
    snprintf(list, sizeof list, "%s", qualities);
    for (char *q = strtok(list, ","); q; q = strtok(NULL, ",")) {
        int ql = !strcmp(q, "low") ? CUBE_Q_LOW : !strcmp(q, "medium") ? CUBE_Q_MEDIUM : !strcmp(q, "high") ? CUBE_Q_HIGH : -1;
        if (ql < 0) { fprintf(stderr, "cube-bench: quality %s?\n", q); return 2; }
        CubeConfig c = { ql, 0.85f, fish, 0 };
        cube_core_config(&c);
        CubeOpenReq r = request(faces, CUBE_M_ROTATE, 0, -1, 0);
        if (cube_core_open(&r, &ENV_OK, (float)W / H, sim_t)) { fprintf(stderr, "cube-bench: open failed\n"); return 1; }
        for (int i = 0; i < 10; i++) draw_frame();          /* warm: programs, the aquarium's first build */
        double *ft = malloc(sizeof(double) * nframes);
        cube_core_button(0, 1, W / 2.0f, H / 2.0f, W, H, sim_t);
        for (int i = 0; i < nframes; i++) {
            /* rotate all the time: drag 40 frames, let go 40 frames (inertia and the spring), again */
            if (i % 80 < 40) cube_core_motion(-W / 60.0f, (i % 160 < 80 ? 1 : -1) * 1.5f, W, H, sim_t);
            else if (i % 80 == 40) cube_core_button(0, 0, W / 2.0f, H / 2.0f, W, H, sim_t);
            if (i % 80 == 79) cube_core_button(0, 1, W / 2.0f, H / 2.0f, W, H, sim_t);
            double t0 = now_ms();
            if (timed_frame()) { fprintf(stderr, "cube-bench: draw failed at frame %d\n", i); free(ft); return 1; }
            ft[i] = now_ms() - t0;
            if (!cube_core_is_open()) { fprintf(stderr, "cube-bench: the cube closed itself at frame %d (%s)\n", i, ev_json); break; }
        }
        int got = 0;
        while (got < nframes && ft[got] >= 0) got++;
        qsort(ft, got, sizeof ft[0], cmp_d);
        double p50 = pct(ft, got, 0.5), p95 = pct(ft, got, 0.95), p99 = pct(ft, got, 0.99), mx = got ? ft[got - 1] : 0;
        printf("  %-6s p50 %7.2f ms  p95 %7.2f ms  p99 %7.2f ms  max %7.2f ms  (drawn and finished, no read-back)  -> %5.1f fps at p95, quality now %d\n",
               q, p50, p95, p99, mx, p95 > 0 ? 1000 / p95 : 0, cube_core()->quality);
        if (cf) fprintf(cf, "\"%s\",%d,%d,%d,%d,%s,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f\n", gpu_renderer(), W, H, faces, fish, q, got, p50, p95, p99, mx, readback, p95 > 0 ? 1000 / p95 : 0);
        free(ft);
        cube_core_close(CUBE_C_API);
        cube_view_closed();
    }
    if (cf) fclose(cf);
    return 0;
}

/* ---- background: the live aquarium behind the desktop (cube/view.h cube_view_background, media/cubebg.c) ---- *
 * Prepared first as lord-server does (cube_view_prepare in small steps), then each picture drawn and finished (glFinish)
 * at the display's size W x H for each quality and picture scale; checks: a picture with content, nothing compiled or
 * read once prepared, never while the cube shows. */
static int bg_nonblack(uint32_t p) { return (p & 0xffffff) > 0x030303; }
static int background(const char *qualities, int nframes, int fish, const char *csv) {
    FILE *cf = csv ? fopen(csv, "a") : NULL;
    if (cf && ftell(cf) == 0) fprintf(cf, "renderer,w,h,fish,quality,scale,frames,p50_ms,p95_ms,max_ms\n");
    CubeConfig cfg = { CUBE_Q_HIGH, 0.85f, fish, 0 };
    cube_core_config(&cfg);
    int steps = 0;
    double worst = 0;
    for (int more = 1; more && steps < 5000; steps++) {
        double t0 = now_ms();
        more = cube_view_prepare(t0 + 2.0);
        if (now_ms() - t0 > worst) worst = now_ms() - t0;
    }
    printf("cube-bench background: %dx%d, %d fish; prepared in %d steps, the longest %.1f ms\n", W, H, fish, steps, worst);
    GpuTex *tex = NULL;
    CubeBgParams p = { .main_aspect = (float)W / H, .nfaces = 4, .quality = 2, .fish = fish, .scale = 1, .time_s = 100, .dt = 1 / 30.0f };
    /* never while the cube shows (it draws the whole screen then) */
    CubeOpenReq r = request(4, CUBE_M_ROTATE, 0, -1, 0);
    if (!cube_core_open(&r, &ENV_OK, (float)W / H, sim_t)) {
        CHECK(cube_view_background(-1, &tex, W, H, &p) == -1, "no background picture while the cube shows");
        cube_core_close(CUBE_C_API);
        cube_view_closed();
    }
    char list[64];
    snprintf(list, sizeof list, "%s", qualities);
    static const float SCALES[] = { 0.5f, 0.75f, 1.0f };
    for (char *q = strtok(list, ","); q; q = strtok(NULL, ",")) {
        int ql = !strcmp(q, "low") ? 0 : !strcmp(q, "medium") ? 1 : !strcmp(q, "high") ? 2 : -1;
        if (ql < 0) { fprintf(stderr, "cube-bench: quality %s?\n", q); return 2; }
        for (size_t k = 0; k < sizeof SCALES / sizeof *SCALES; k++) {
            p.quality = ql;
            p.scale = SCALES[k];
            for (int i = 0; i < 5; i++) { p.time_s += 1 / 30.0; cube_view_background(-1, &tex, W, H, &p); }   /* the tank built */
            glFinish();
            double *ft = malloc(sizeof(double) * nframes);
            int got = 0;
            for (int i = 0; i < nframes; i++) {
                p.time_s += 1 / 30.0;
                double t0 = now_ms();
                if (cube_view_background(-1, &tex, W, H, &p)) break;
                glFinish();
                ft[got++] = now_ms() - t0;
            }
            CHECK(got == nframes, "%s x%.2f: every picture drawn (%d of %d)", q, SCALES[k], got, nframes);
            int tw = gpu_tex_width(tex), th = gpu_tex_height(tex);
            uint32_t *px = malloc((size_t)tw * th * 4);
            long lit = 0;
            if (px && !gpu_tex_read(tex, px, tw, th)) lit = count_px(px, tw * th, bg_nonblack);
            CHECK(tw > 0 && lit > (long)tw * th / 2, "%s x%.2f: a picture with content (%ld of %d px)", q, SCALES[k], lit, tw * th);
            CHECK(!gpu_tex_noread_is(tex), "the background is an ordinary picture (frosted glass, screenshots), never no-readback");
            if (!strcmp(q, "high") && k == 2 && px) {
                char path[64];
                snprintf(path, sizeof path, "build/cube-background-%dx%d.ppm", tw, th);
                write_ppm(path, px, tw, th);
            }
            free(px);
            qsort(ft, got, sizeof ft[0], cmp_d);
            double p50 = pct(ft, got, 0.5), p95 = pct(ft, got, 0.95), mx = got ? ft[got - 1] : 0;
            printf("  %-6s picture %4dx%-4d (x%.2f)  p50 %6.2f ms  p95 %6.2f ms  max %6.2f ms\n", q, tw, th, SCALES[k], p50, p95, mx);
            if (cf) fprintf(cf, "\"%s\",%d,%d,%d,%s,%.2f,%d,%.3f,%.3f,%.3f\n", gpu_renderer(), W, H, fish, q, SCALES[k], got, p50, p95, mx);
            free(ft);
        }
    }
    /* the picture is scene-only (gpuext.h): readable, and nothing that holds a desktop can be made of it or into it */
    CHECK(gpu_tex_scene_only_is(tex), "the background's texture is scene-only");
    CHECK(gpu_target(&tex, 64, 64) == NULL && gpu_tex_scene_only_is(tex), "gpu_target refuses it (never a face or a live target)");
    CHECK(gpu_compose_to(tex, 0, NULL, NULL, 0, 0) == -1, "no display is composed into it");
    {
        GpuTex *probe = tex;
        CHECK(gpu_snap_compose_tex(tex, &probe, 64, 64, NULL, 0, 0) == -1 && probe == tex, "no snapshot is drawn into it");
        GpuTex *face = NULL;
        CHECK(gpu_target(&face, 64, 64) != NULL, "a face target");
        gpu_tex_noread(face);
        GpuTex *f2 = face;
        CHECK(gpu_scene_target(&f2, 64, 64) == NULL && f2 == face && gpu_tex_noread_is(face), "a no-readback face never becomes a scene picture");
        gpu_tex_free(face);
    }
    /* a size change remakes the texture: its real size follows, the old one is never assumed */
    int w0 = gpu_tex_width(tex);
    p.scale = 0.5f;
    CHECK(!cube_view_background(-1, &tex, W / 2, H / 2, &p) && gpu_tex_width(tex) != w0 && gpu_tex_width(tex) == W / 4,
          "the picture remade at another size (%d → %d)", w0, gpu_tex_width(tex));
    CHECK(cube_view_background(-1, &tex, 0, 0, &p) == -1 && gpu_tex_width(tex) == W / 4, "a refused draw leaves the texture's size as it is");
    gpu_tex_free(tex);
    cube_view_background_free();
    if (cf) fclose(cf);
    return 0;
}

/* ---- live: N displays, the live face and the UI's upload as main.c does them ---- */

static void busy_ms(double ms) { double t0 = now_ms(); while (now_ms() - t0 < ms) {} }
static int live(int outs, int faces, const char *quality, int nframes, int fish, double damage, double paint_ms) {
    if (outs < 1 || outs > 8) outs = 3;
    disp_w = W; disp_h = H;
    printf("cube-bench live: %d display%s of %dx%d, %d faces, %d fish, quality %s, UI damage %.0f%% a frame, CPU paint %.1f ms a display\n",
           outs, outs == 1 ? "" : "s", W, H, faces, fish, quality, damage * 100, paint_ms);
    printf("  snapshots kept: %d of %d\n", snap_faces(faces), faces - 1);
    int ql = !strcmp(quality, "low") ? CUBE_Q_LOW : !strcmp(quality, "medium") ? CUBE_Q_MEDIUM : CUBE_Q_HIGH;
    CubeConfig c = { ql, 0.85f, fish, 0 };
    cube_core_config(&c);
    /* each display's UI texture (gpu_frame_custom's o->canvas) and its live face (gpu_compose_to's target) */
    GpuTex *canvas[8] = { 0 }, *livef[8] = { 0 };
    make_desktop(0, W, H, NULL, 0);
    for (int o = 0; o < outs; o++) canvas[o] = gpu_tex_pixels(NULL, desk_px, W, H, 1);
    if (!perf_fbo && timed_frame()) return 1;        /* (makes the kept render target) */
    CubeOpenReq r = request(faces, CUBE_M_ROTATE, 0, -1, 0);
    double t_open = now_ms();
    if (cube_core_open(&r, &ENV_OK, (float)W / H, sim_t)) { fprintf(stderr, "cube-bench: open failed\n"); return 1; }
    cube_core_button(0, 1, W / 2.0f, H / 2.0f, W, H, sim_t);
    double *ft = calloc((size_t)nframes, sizeof *ft);
    double sum[4] = { 0 }, mx[4] = { 0 };            /* paint, upload, live face, cube */
    int counted = 0, lw = W > 1920 ? 1920 : W, lh = (int)((long)H * lw / W), dh = (int)(H * damage);
    double last = 0;
    for (int i = 0; i < nframes && cube_core_is_open(); i++) {
        if (i % 80 < 40) cube_core_motion(-W / 60.0f, (i % 160 < 80 ? 1 : -1) * 1.5f, W, H, sim_t);
        else if (i % 80 == 40) cube_core_button(0, 0, W / 2.0f, H / 2.0f, W, H, sim_t);
        if (i % 80 == 79) cube_core_button(0, 1, W / 2.0f, H / 2.0f, W, H, sim_t);
        double f0 = now_ms(), ph[4] = { 0 };
        CubeFramePhases cp = { 0 };
        sim_t += 1000.0 / 60;
        cube_core_tick(&ENV_OK, sim_t);
        for (int o = 0; o < outs; o++) {
            double t0 = now_ms();
            if (paint_ms > 0) busy_ms(paint_ms);
            double t1 = now_ms();
            if (dh > 0) {                                /* the damage's rows sent as upload_rect sends them */
                canvas[o] = gpu_tex_pixels_rect(canvas[o], desk_px, W, H, 1, (Rect){ 0, 0, W, dh });
                glFinish();
            }
            double t2 = now_ms();
            gpu_snap_compose_tex(canvas[o], &livef[o], lw, lh, NULL, 0, 0);    /* the live face's UI quad */
            glFinish();
            double t3 = now_ms();
            glBindFramebuffer(GL_FRAMEBUFFER, perf_fbo);
            glViewport(0, 0, W, H);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            cube_view_draw(&frame, o, W, H);
            glFinish();
            double t4 = now_ms();
            ph[0] += t1 - t0; ph[1] += t2 - t1; ph[2] += t3 - t2; ph[3] += t4 - t3;
            cp.paint += (float)(t1 - t0); cp.upload += (float)(t2 - t1); cp.cube += (float)(t4 - t2); cp.outs++;
        }
        if (glGetError() != GL_NO_ERROR) { fprintf(stderr, "cube-bench: GL error at frame %d\n", i); break; }
        double f1 = now_ms();
        ft[i] = f1 - f0;
        /* main.c's feed: the interval between two frames of the main display (here back to back, no vblank) */
        if (last > 0) cube_core_frame_phases(f1 - last, 1000.0 / 60, &cp);
        last = f1;
        if (i < 6) printf("  frame %d: %.2f ms (paint %.2f, upload %.2f, live face %.2f, prism and aquarium %.2f)%s\n", i, ft[i], ph[0], ph[1], ph[2], ph[3],
                          i == 0 ? "  <- warm-up: programs, the tank, the models" : "");
        if (i >= 10) {
            counted++;
            for (int k = 0; k < 4; k++) { sum[k] += ph[k]; if (ph[k] > mx[k]) mx[k] = ph[k]; }
        }
    }
    printf("  first frame %.1f ms after the open (warm-up)\n", ft[0]);
    int got = 0;
    while (got < nframes && ft[got] > 0) got++;
    int n = got > 10 ? got - 10 : 0;
    double *v = ft + (got > 10 ? 10 : 0);
    qsort(v, n ? n : 1, sizeof *v, cmp_d);
    if (n) printf("  frames 10..%d: p50 %.2f ms, p95 %.2f ms, max %.2f ms for %d displays; per frame, mean (max): paint %.2f (%.2f), upload %.2f (%.2f), live face %.2f (%.2f), prism and aquarium %.2f (%.2f) ms\n",
                  got - 1, pct(v, n, 0.5), pct(v, n, 0.95), v[n - 1], outs, sum[0] / counted, mx[0], sum[1] / counted, mx[1], sum[2] / counted, mx[2],
                  sum[3] / counted, mx[3]);
    printf("  quality guard: %s (quality %d at the end; %.0f ms run)\n", cube_core_is_open() ? "kept open" : "closed it", cube_core()->quality, now_ms() - t_open);
    cube_core_close(CUBE_C_API);
    cube_view_closed();
    for (int o = 0; o < outs; o++) { gpu_tex_free(canvas[o]); gpu_tex_free(livef[o]); }
    free(ft);
    return 0;
}

/* ---- scene ---- */

static int key_code(const char *s) {
    static const struct { const char *n; int c; } k[] = { { "Esc", KEY_ESC }, { "Left", KEY_LEFT }, { "Right", KEY_RIGHT }, { "Up", KEY_UP },
        { "Down", KEY_DOWN }, { "Enter", KEY_ENTER }, { "Space", KEY_SPACE }, { "1", KEY_1 }, { "2", KEY_2 }, { "3", KEY_3 }, { "4", KEY_4 },
        { "5", KEY_5 }, { "6", KEY_6 }, { "7", KEY_7 }, { "8", KEY_8 }, { "9", KEY_9 }, { "A", KEY_A } };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) if (!strcasecmp(s, k[i].n)) return k[i].c;
    return -1;
}
static int scene(const char *script, const char *outdir) {
    FILE *f = fopen(script, "r");
    if (!f) { perror(script); return 2; }
    mkdir(outdir, 0755);
    char line[256];
    int n = 4, current = 0, rtl = 0, lineno = 0, shots = 0;
    CubeConfig cfg = { CUBE_Q_AUTO, 0.85f, 34, 0 };
    while (fgets(line, sizeof line, f)) {
        lineno++;
        char *h = strchr(line, '#');
        if (h) *h = 0;
        char a[32] = "", b[64] = "", c[32] = "", d[32] = "";
        int k = sscanf(line, "%31s %63s %31s %31s", a, b, c, d);
        if (k <= 0) continue;
        if (!strcmp(a, "size") && k >= 3) { W = disp_w = atoi(b); H = disp_h = atoi(c); free(out_px); out_px = malloc((size_t)W * H * 4); }
        else if (!strcmp(a, "faces")) { n = atoi(b); current = !strcmp(c, "current") ? atoi(d) : 0; rtl = strstr(line, "rtl") != NULL; snap_faces(n); }
        else if (!strcmp(a, "open")) {
            int sw = !strcmp(b, "switch"), to = !strcmp(c, "to") ? atoi(d) : -1;
            CubeOpenReq r = request(n, sw ? CUBE_M_SWITCH : CUBE_M_ROTATE, current, sw && to < 0 ? (current + 1) % n : to, rtl);
            int rc = cube_core_open(&r, &ENV_OK, (float)W / H, sim_t);
            CHECK(rc == 0, "line %d: open -> %d", lineno, rc);
        } else if (!strcmp(a, "key")) {
            int code = key_code(b), times = k >= 3 ? atoi(c) : 1;
            CHECK(code >= 0, "line %d: key %s?", lineno, b);
            for (int i = 0; i < times; i++) { cube_core_key(code, 1, sim_t); cube_core_key(code, 0, sim_t); draw_frame(); }
        } else if (!strcmp(a, "drag") && k >= 4) {
            int fr = atoi(d) > 0 ? atoi(d) : 1;
            cube_core_button(0, 1, W / 2.0f, H / 2.0f, W, H, sim_t);
            for (int i = 0; i < fr; i++) { cube_core_motion((float)atof(b) / fr, (float)atof(c) / fr, W, H, sim_t); draw_frame(); }
            cube_core_button(0, 0, W / 2.0f, H / 2.0f, W, H, sim_t);
        } else if (!strcmp(a, "click") && k >= 3) {
            cube_core_button(0, 1, (float)atof(b), (float)atof(c), W, H, sim_t);
            cube_core_button(0, 0, (float)atof(b), (float)atof(c), W, H, sim_t);
        } else if (!strcmp(a, "wheel")) cube_core_wheel((float)atof(b), sim_t);
        else if (!strcmp(a, "frames")) { for (int i = 0, m = atoi(b); i < m && cube_core_is_open(); i++) draw_frame(); }
        else if (!strcmp(a, "quality")) { cfg.quality = !strcmp(b, "low") ? CUBE_Q_LOW : !strcmp(b, "medium") ? CUBE_Q_MEDIUM : !strcmp(b, "high") ? CUBE_Q_HIGH : CUBE_Q_AUTO; cube_core_config(&cfg); }
        else if (!strcmp(a, "glass")) { cfg.glass = (float)atof(b); cube_core_config(&cfg); }
        else if (!strcmp(a, "fish")) { cfg.fish = atoi(b); cube_core_config(&cfg); }
        else if (!strcmp(a, "reduce")) { cfg.reduce = atoi(b); cube_core_config(&cfg); }
        else if (!strcmp(a, "close")) { cube_core_close(CUBE_C_API); cube_view_closed(); }
        else if (!strcmp(a, "shot")) {
            char p[512];
            snprintf(p, sizeof p, "%s/%s.ppm", outdir, b);
            if (gpu_offscreen_draw(W, H, view_out0, &frame, out_px) == 0) { write_ppm(p, out_px, W, H); shots++; printf("  shot %s (front %d, quality %d)\n", p, cube_core()->front, cube_core()->quality); }
            else CHECK(0, "line %d: shot failed", lineno);
        } else if (!strcmp(a, "expect")) {
            if (!strcmp(b, "open")) CHECK(cube_core_is_open(), "line %d: expected open", lineno);
            else if (!strcmp(b, "closed")) CHECK(!cube_core_is_open(), "line %d: expected closed (%s)", lineno, ev_json);
            else if (!strcmp(b, "front")) CHECK(cube_core()->front == atoi(c), "line %d: front %d, expected %s", lineno, cube_core()->front, c);
            else if (!strcmp(b, "quality")) CHECK(cube_core()->quality == atoi(c), "line %d: quality %d, expected %s", lineno, cube_core()->quality, c);
            else if (!strcmp(b, "event")) CHECK(strstr(ev_json, c) != NULL, "line %d: last event %s %s, expected %s", lineno, ev_type, ev_json, c);
        } else CHECK(0, "line %d: unknown command %s", lineno, a);
    }
    fclose(f);
    printf("cube-bench scene: %d shots in %s\n", shots, outdir);
    return 0;
}

/* ---- secure ---- */

static int secure(void) {
    disp_w = W; disp_h = H;
    /* the tree: a normal window, a protected window, a secret field inside a normal window, a handsDeny panel, a
     * person-only surface, a child drawn outside its protected parent, and the system band (zIndex >= PAINT_SAFETY_Z) */
    tree_root = node(NULL, 0, 0, (float)W, (float)H);
    Node *win = node(tree_root, W * 0.1f, H * 0.15f, W * 0.4f, H * 0.35f);
    Node *prot = node(tree_root, W * 0.55f, H * 0.1f, W * 0.3f, H * 0.3f);
    prot->protect = 1;
    Node *field = node(win, W * 0.15f, H * 0.3f, W * 0.2f, H * 0.04f);
    field->protect = 1;                 /* a secret field is a protected node (js_secfield.c) */
    Node *deny = node(tree_root, W * 0.05f, H * 0.6f, W * 0.2f, H * 0.2f);
    deny->hands_deny = 1;
    Node *person = node(tree_root, W * 0.3f, H * 0.6f, W * 0.2f, H * 0.2f);
    person->hands_deny = 2;
    Node *escape = node(prot, W * 0.86f, H * 0.42f, W * 0.1f, H * 0.1f);    /* outside its parent's box */
    (void)escape;
    Box secret[] = { prot->prev_box, field->prev_box, deny->prev_box, person->prev_box, escape->prev_box };
    int nsecret = (int)(sizeof secret / sizeof secret[0]);

    /* 1. a snapshot is kept with every guarded box filled */
    make_desktop(1, W, H, secret, nsecret);
    composes = 0;
    snap_clock += 5000;
    CHECK(cube_snap_take("d2") == 0 && composes == 0, "no press of the person's: no snapshot");
    CHECK(take_pressed("d2") == 1 && composes == 1, "snapshot kept (composes %d)", composes);
    /* the escaping child is in its protected parent's union: one box fewer */
    CHECK(last_nfill >= nsecret - 1, "every guarded box given to the fill (%d of %d)", last_nfill, nsecret - 1);
    GpuTex *t = cube_snap_tex(0, "d2");
    CHECK(t != NULL, "the snapshot's texture exists");
    if (t) {
        uint32_t *px = malloc((size_t)W * H * 4);
        uint8_t *rows = malloc((size_t)W * H * 4);
        CHECK(gpu_tex_noread_is(t), "the snapshot is tagged no-readback");
        CHECK(gpu_tex_read(t, px, gpu_tex_width(t), gpu_tex_height(t)) != 0, "gpu_tex_read refuses the snapshot");
        CHECK(gpu_tex_read_rows(t, rows, 0, 4, 0) != 0, "gpu_tex_read_rows refuses the snapshot");
        free(px);
        free(rows);
    }
    /* 2. the face drawn on the cube shows none of the secret pixels, and does show the desktop (not vacuous) */
    CubeOpenReq r = request(2, CUBE_M_ROTATE, 0, 1, 0);
    snprintf(r.faces[0].id, sizeof r.faces[0].id, "d1");
    snprintf(r.faces[1].id, sizeof r.faces[1].id, "d2");
    r.faces[1].has_mini = 0;
    CHECK(cube_core_open(&r, &ENV_OK, (float)W / H, sim_t) == 0, "open on d2");
    for (int i = 0; i < 90 && cube_core_is_open(); i++) draw_frame();
    gpu_offscreen_draw(W, H, view_out0, &frame, out_px);
    long mag = count_px(out_px, W * H, is_magenta), win_px = count_px(out_px, W * H, is_window);
    printf("  secure: front %d, secret pixels %ld, window pixels %ld\n", cube_core()->front, mag, win_px);
    CHECK(cube_core()->front == 1, "d2 in front (%d)", cube_core()->front);
    CHECK(win_px > 1000, "the snapshot is drawn on the face (%ld window pixels)", win_px);
    CHECK(mag == 0, "no protected pixel on the cube (%ld)", mag);
    if (getenv("CUBE_BENCH_SHOTS")) { char p[512]; snprintf(p, sizeof p, "%s/secure-filled.ppm", getenv("CUBE_BENCH_SHOTS")); write_ppm(p, out_px, W, H); }
    cube_core_close(CUBE_C_API);
    cube_view_closed();
    /* 3. negative control: the same desktop with nothing guarded in the tree: the detector sees the magenta */
    prot->protect = field->protect = 0;
    deny->hands_deny = person->hands_deny = 0;
    cube_snap_forget("d2", host_free);
    CHECK(take_pressed("d2") == 1, "control snapshot kept");
    cube_core_open(&r, &ENV_OK, (float)W / H, sim_t);
    for (int i = 0; i < 90 && cube_core_is_open(); i++) draw_frame();
    gpu_offscreen_draw(W, H, view_out0, &frame, out_px);
    long mag2 = count_px(out_px, W * H, is_magenta);
    printf("  secure: control (nothing guarded) secret pixels %ld\n", mag2);
    CHECK(mag2 > 1000, "the control shows the magenta (the detector works): %ld", mag2);
    cube_core_close(CUBE_C_API);
    cube_view_closed();
    /* 4. closed, or under any guard, nothing of another desktop is drawn and it can't open */
    CubeEnv g[] = { { .gpu = 1, .display_ok = 1, .capture = 1 }, { .gpu = 1, .display_ok = 1, .prompt = 1 }, { .gpu = 1, .display_ok = 1, .locked = 1 },
                    { .gpu = 1, .display_ok = 1, .agent = 1 }, { .gpu = 1, .display_ok = 1, .killed = 1 } };
    for (size_t i = 0; i < sizeof g / sizeof g[0]; i++) CHECK(cube_core_open(&r, &g[i], (float)W / H, sim_t) == CUBE_E_UNAVAILABLE, "guard %zu refuses", i);
    gpu_offscreen_draw(W, H, view_out0, &frame, out_px);
    CHECK(count_px(out_px, W * H, is_window) == 0 && count_px(out_px, W * H, is_magenta) == 0, "closed: no desktop pixels drawn (%ld nonblack)", count_px(out_px, W * H, nonblack));
    /* 5. open, then a capture starts: the next tick closes it before a frame */
    cube_core_open(&r, &ENV_OK, (float)W / H, sim_t);
    cube_core_tick(&g[0], sim_t += 16);
    CHECK(!cube_core_is_open(), "a capture starting closes it at the tick");
    /* 6. forget("*") (lock, logout, theme change) frees every snapshot */
    snap_faces(5);
    cube_snap_free_all();
    CHECK(cube_snap_count() == 0 && cube_snap_tex(0, "d2") == NULL, "free_all leaves none (%d)", cube_snap_count());
    return 0;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "perf", *qual = "low,medium,high", *csv = NULL;
    int faces = 4, nframes = 300, fish = 34, ai = 2, outs = 3;
    double damage = 0, paint = 0;
    for (; ai < argc && argv[ai][0] == '-'; ai++) {
        if (!strcmp(argv[ai], "--hw")) hw = 1;
        else if (!strcmp(argv[ai], "--render") && ai + 1 < argc) render_node = argv[++ai];
        else if (!strcmp(argv[ai], "--size") && ai + 1 < argc) sscanf(argv[++ai], "%dx%d", &W, &H);
        else if (!strcmp(argv[ai], "--faces") && ai + 1 < argc) faces = atoi(argv[++ai]);
        else if (!strcmp(argv[ai], "--quality") && ai + 1 < argc) qual = argv[++ai];
        else if (!strcmp(argv[ai], "--frames") && ai + 1 < argc) nframes = atoi(argv[++ai]);
        else if (!strcmp(argv[ai], "--fish") && ai + 1 < argc) fish = atoi(argv[++ai]);
        else if (!strcmp(argv[ai], "--csv") && ai + 1 < argc) csv = argv[++ai];
        else if (!strcmp(argv[ai], "--models") && ai + 1 < argc) models_dir = argv[++ai];
        else if (!strcmp(argv[ai], "--outs") && ai + 1 < argc) outs = atoi(argv[++ai]);
        else if (!strcmp(argv[ai], "--ui-damage") && ai + 1 < argc) damage = atof(argv[++ai]);
        else if (!strcmp(argv[ai], "--paint-ms") && ai + 1 < argc) paint = atof(argv[++ai]);
        else { fprintf(stderr, "cube-bench: %s?\n", argv[ai]); return 2; }
    }
    if (W < 64 || H < 64 || W > 7680 || H > 4320 || faces < 2 || faces > 9 || nframes < 10) { fprintf(stderr, "cube-bench: bad size, faces or frames\n"); return 2; }
    int rc = open_context();
    if (rc) return rc;
    out_px = malloc((size_t)W * H * 4);
    cube_core_init(on_emit, on_closed);
    tree_root = node(NULL, 0, 0, (float)W, (float)H);     /* a desktop with nothing guarded (secure builds its own) */
    cube_guard_host(&GUARDS);
    cube_snap_host(&HOST);
    if (models_dir && aquarium_set_loader) aquarium_set_loader(load_models);
    if (aquarium_register) aquarium_register();
    frame = (CubeFrame){ layer_none, NULL, 0, 0, 0, 0 };
    if (!strcmp(mode, "perf")) rc = perf(faces, qual, nframes, fish, csv);
    else if (!strcmp(mode, "scene") && ai + 1 < argc) rc = scene(argv[ai], argv[ai + 1]);
    else if (!strcmp(mode, "secure")) rc = secure();
    else if (!strcmp(mode, "background")) rc = background(qual, nframes, fish, csv);
    else if (!strcmp(mode, "live")) rc = live(outs, faces, strchr(qual, ',') ? "high" : qual, nframes, fish,
                                              damage < 0 ? 0 : damage > 1 ? 1 : damage, paint < 0 ? 0 : paint > 500 ? 500 : paint);
    else { fprintf(stderr, "usage: cube-bench perf|live|background|scene SCRIPT OUTDIR|secure [options] (see the top of tests/cube_bench.c)\n"); return 2; }
    printf("cube-bench %s: %d checks, %d failed\n", mode, checks, fails);
    return rc ? rc : fails ? 1 : 0;
}
