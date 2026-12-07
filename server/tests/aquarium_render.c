/* aquarium_render.c — the Cube aquarium (src/cube/aquarium.c) drawn headless: an EGL surfaceless GLES2 context on
 * Mesa's software renderer (llvmpipe; a hardware renderer is refused unless --hw is given, so the maintainer's GPU
 * is never used by accident), an FBO like the engine's (RGBA8 + DEPTH_COMPONENT16) and a camera like the engine's
 * prism (api.md §1). Checks the scene hook's contract (GL state on return, no GL error), that the picture has
 * content, the fish models loaded through the loader, and measures frame times per quality level.
 *
 * Each timing line names the renderer it ran on (GL_RENDERER).
 *   aquarium-render [--models DIR] [--out DIR] [--size WxH] [--frames N] [--faces N] [--still FILE.png] [--hw]
 *
 * Without --models the fish are the procedural stand-ins. --still renders one picture at --size (the 4K wallpaper
 * for agent F) after 20 s of simulated swimming. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cube/aquarium.h"
#include "cube/aquaspecies.h"
#include "cube/gltf.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "stb_image_write.h"
#pragma GCC diagnostic pop

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const CubeScene *scene;
void cube_scene_set(const CubeScene *s) { scene = s; }

static const char *models_dir;
static char *load_dir(const char *rel, size_t max, size_t *len, char *why, size_t whylen) {
    if (!models_dir) { snprintf(why, whylen, "no models folder"); return NULL; }
    const char *base = strrchr(rel, '/');
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", models_dir, base ? base + 1 : rel);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(why, whylen, "missing"); return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || (size_t)n > max) { fclose(f); snprintf(why, whylen, "size"); return NULL; }
    char *b = malloc((size_t)n + 1);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); snprintf(why, whylen, "read"); return NULL; }
    fclose(f);
    b[n] = 0;
    *len = (size_t)n;
    return b;
}

/* ---- camera, like the engine's ---- */
static void rt_m4_mul(float *o, const float *a, const float *b) {
    float r[16];
    for (int c = 0; c < 4; c++) for (int rw = 0; rw < 4; rw++) { float s = 0; for (int k = 0; k < 4; k++) s += a[k * 4 + rw] * b[c * 4 + k]; r[c * 4 + rw] = s; }
    memcpy(o, r, sizeof r);
}
static void perspective(float *m, float fovy, float aspect, float zn, float zf) {
    float f = 1 / tanf(fovy / 2);
    memset(m, 0, 16 * sizeof *m);
    m[0] = f / aspect; m[5] = f; m[10] = (zf + zn) / (zn - zf); m[11] = -1; m[14] = 2 * zf * zn / (zn - zf);
}
static void lookat(float *m, const float *e, const float *c) {
    float f[3] = { c[0] - e[0], c[1] - e[1], c[2] - e[2] }, up[3] = { 0, 1, 0 };
    float l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]); for (int i = 0; i < 3; i++) f[i] /= l;
    float s[3] = { f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0] };
    l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); for (int i = 0; i < 3; i++) s[i] /= l;
    float u[3] = { s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0] };
    float r[16] = { s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0,
                    -(s[0] * e[0] + s[1] * e[1] + s[2] * e[2]), -(u[0] * e[0] + u[1] * e[1] + u[2] * e[2]), f[0] * e[0] + f[1] * e[1] + f[2] * e[2], 1 };
    memcpy(m, r, sizeof r);
}

static void make_ctx(CubeSceneCtx *c, int nfaces, int w, int h, float yaw, float pitch, float dist, double t, int q) {
    memset(c, 0, sizeof *c);
    c->nfaces = nfaces;
    c->apothem = nfaces == 2 ? 0.12f : 1.0f;
    float face_w = nfaces == 2 ? 2.0f : 2 * tanf(3.14159265f / nfaces);
    c->half_h = face_w / 2 * 9.0f / 16.0f;
    c->circumradius = nfaces == 2 ? 1.0f : 1 / cosf(3.14159265f / nfaces);
    c->yaw = yaw; c->pitch = pitch;
    c->eye[0] = sinf(yaw) * cosf(pitch) * dist; c->eye[1] = sinf(pitch) * dist; c->eye[2] = cosf(yaw) * cosf(pitch) * dist;
    float at[3] = { 0, -0.05f, 0 };
    lookat(c->view, c->eye, at);
    perspective(c->proj, 40 * 3.14159265f / 180, (float)w / (float)h, 0.05f, 50);
    rt_m4_mul(c->viewproj, c->proj, c->view);
    c->time = t; c->dt = 1.0f / 60; c->quality = q; c->vw = w; c->vh = h; c->fish = 60;
}

typedef struct { GLuint fbo, col, dep; int w, h; } Target;
static int target(Target *t, int w, int h) {
    t->w = w; t->h = h;
    glGenFramebuffers(1, &t->fbo); glGenRenderbuffers(1, &t->col); glGenRenderbuffers(1, &t->dep);
    glBindRenderbuffer(GL_RENDERBUFFER, t->col);
    glRenderbufferStorage(GL_RENDERBUFFER, 0x8058 /* GL_RGBA8_OES */, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, t->dep);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t->col);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t->dep);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE ? 0 : -1;
}
static void target_free(Target *t) { glDeleteFramebuffers(1, &t->fbo); glDeleteRenderbuffers(1, &t->col); glDeleteRenderbuffers(1, &t->dep); }

/* the engine's entry state (api.md §1), then the scene, then the exit state checked */
static void frame(Target *t, const CubeSceneCtx *c, int check) {
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glViewport(0, 0, t->w, t->h);
    glClearColor(0.012f, 0.06f, 0.09f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE0);
    scene->draw(c);
    if (!check) return;
    GLint v = 0;
    CHECK(glGetError() == GL_NO_ERROR, "a GL error after draw");
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &v); CHECK(v == (GLint)t->fbo, "FBO changed");
    GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp); CHECK(vp[2] == t->w && vp[3] == t->h, "viewport changed");
    CHECK(glIsEnabled(GL_BLEND), "blending left off");
    glGetIntegerv(GL_BLEND_SRC_RGB, &v); CHECK(v == GL_ONE, "blend src");
    glGetIntegerv(GL_BLEND_DST_RGB, &v); CHECK(v == GL_ONE_MINUS_SRC_ALPHA, "blend dst");
    CHECK(!glIsEnabled(GL_CULL_FACE), "culling left on");
    CHECK(!glIsEnabled(GL_SCISSOR_TEST), "scissor left on");
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &v); CHECK(v == 0, "VBO left bound");
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &v); CHECK(v == 0, "IBO left bound");
    for (int i = 0; i < 8; i++) { glGetVertexAttribiv((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &v); CHECK(!v, "attrib %d left enabled", i); }
}

static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }

static int save(Target *t, const char *path, double *content) {
    uint8_t *px = malloc((size_t)t->w * t->h * 4), *fl = malloc((size_t)t->w * t->h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glReadPixels(0, 0, t->w, t->h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    long diff = 0;
    for (int y = 0; y < t->h; y++) memcpy(fl + (size_t)y * t->w * 4, px + (size_t)(t->h - 1 - y) * t->w * 4, (size_t)t->w * 4);
    for (long i = 0; i < (long)t->w * t->h; i++) {
        const uint8_t *p = fl + i * 4;
        if (abs(p[0] - 3) + abs(p[1] - 15) + abs(p[2] - 23) > 24) diff++;
        fl[i * 4 + 3] = 255;
    }
    if (content) *content = (double)diff / ((double)t->w * t->h);
    int ok = path ? stbi_write_png(path, t->w, t->h, 4, fl, t->w * 4) : 1;
    free(px); free(fl);
    return ok ? 0 : -1;
}

int main(int argc, char **argv) {
    const char *out = NULL, *still = NULL;
    int W = 1920, H = 1080, frames = 60, faces = 4, hw = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--models") && i + 1 < argc) models_dir = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--still") && i + 1 < argc) still = argv[++i];
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &W, &H);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--faces") && i + 1 < argc) faces = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--hw")) hw = 1;
    }
    if (!hw) setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = gpd ? gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL)) { printf("aquarium-render: skipped: needs EGL surfaceless (Mesa)\n"); return 0; }
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint ca[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLContext ctx = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ca);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) { printf("aquarium-render: skipped: no GLES2 context\n"); return 0; }
    const char *rend = (const char *)glGetString(GL_RENDERER);
    /* the renderer's name for the timing lines, without the driver details in brackets */
    static char rshort[96];
    snprintf(rshort, sizeof rshort, "%s", rend ? rend : "?");
    char *br = strchr(rshort, '(');
    if (br && br > rshort) { *br = 0; while (br > rshort && br[-1] == ' ') *--br = 0; }
    printf("renderer: %s\n", rend);
    if (!hw && !strstr(rend, "llvmpipe") && !strstr(rend, "softpipe")) { printf("aquarium-render: refusing a hardware renderer without --hw\n"); return 1; }

    aquarium_set_loader(load_dir);
    if (models_dir) {
        int fo = 0, po = 0;
        int rc = aquarium_check_models(&fo, &po, getenv("AQUA_VERBOSE") != NULL);
        printf("pack: %d of %d fish and %d of %d props convert\n", fo, aq_fish_nkinds, po, aq_prop_nkinds);
        CHECK(rc == 0, "every model of the pack converts");
    }
    aquarium_register();
    CHECK(scene && scene->init && scene->draw && scene->lost, "the scene registered");
    if (!scene) return 1;
    CHECK(scene->init() == 0, "init");

    if (still) {
        Target t;
        CHECK(!target(&t, W, H), "still target %dx%d", W, H);
        CubeSceneCtx c;
        make_ctx(&c, faces, W, H, 0.0f, 0.12f, 2.35f, 0, CUBE_SQ_HIGH);
        frame(&t, &c, 1);                      /* builds the tank */
        aquarium_warm(20);
        make_ctx(&c, faces, W, H, 0.0f, 0.12f, 2.35f, 20, CUBE_SQ_HIGH);
        frame(&t, &c, 1);
        double content = 0;
        CHECK(!save(&t, still, &content), "write %s", still);
        printf("still: %s %dx%d, %.0f%% of pixels drawn\n", still, W, H, content * 100);
        target_free(&t);
        printf(fails ? "aquarium-render: %d FAILED\n" : "aquarium-render: ok\n", fails);
        return fails != 0;
    }

    static const char *QN[3] = { "low", "medium", "high" };
    static const float QS[3] = { 0.5f, 0.75f, 1.0f };
    for (int q = 0; q < 3; q++) {
        int w = (int)(W * QS[q]), h = (int)(H * QS[q]);
        Target t;
        CHECK(!target(&t, w, h), "target");
        CubeSceneCtx c;
        double t0 = 0, worst = 0, sum = 0;
        for (int f = 0; f < frames + 3; f++) {
            make_ctx(&c, faces, w, h, 0.4f + f * 0.01f, 0.25f, 3.6f, f / 60.0, q);
            t0 = now();
            frame(&t, &c, f == 1);
            glFinish();
            double ms = (now() - t0) * 1e3;
            if (f >= 3) { sum += ms; if (ms > worst) worst = ms; }   /* the first frames build the tank */
        }
        AquaStats st;
        aquarium_stats(&st);
        double content = 0;
        char path[1024];
        if (out) snprintf(path, sizeof path, "%s/aquarium-%s-%dfaces.png", out, QN[q], faces);
        save(&t, out ? path : NULL, &content);
        printf("%-6s %4dx%-4d fish %2d draws %3d tris %6d | frame %.1f ms avg, %.1f worst (%s; draw() %.2f ms CPU, physics %.2f, poses %.2f) | %.0f%% drawn\n",
               QN[q], w, h, st.fish, st.draws, st.tris, sum / frames, worst, rshort, st.cpu_ms, st.sim_ms, st.pose_ms, content * 100);
        CHECK(content > 0.12, "%s: the picture has content (%.2f)", QN[q], content);
        CHECK(st.fish > 0 && st.draws > st.fish, "%s: fish drawn", QN[q]);
        target_free(&t);
    }
    AquaStats st;
    aquarium_stats(&st);
    printf("models: %d species from the pack, %d refused, %d stand-ins, %d props placed\n", st.models_loaded, st.models_refused, st.standins, st.props);
    if (models_dir) CHECK(st.models_refused == 0 && st.standins == 0, "every fish shown came from the pack");
    /* every face count, every quality: no GL error, contract kept */
    for (int n = 2; n <= 9; n++) {
        Target t; target(&t, 320, 180);
        CubeSceneCtx c;
        for (int q = 0; q < 3; q++) { make_ctx(&c, n, 320, 180, 0.3f, 0.2f, 3.6f, 1.0 + q, q); frame(&t, &c, 1); }
        target_free(&t);
    }
    /* feeding through a ray from above, a tap, reduce motion, context loss and rebuild */
    { float o[3] = { 0, 2, 0 }, dr[3] = { 0, -1, 0 }; CHECK(aquarium_feed_ray(o, dr) > 0, "food from a ray"); }
    { float p[3] = { 0, 0, 0.9f }; aquarium_tap(p); }
    {
        Target t; target(&t, 320, 180);
        CubeSceneCtx c;
        make_ctx(&c, 4, 320, 180, 0.3f, 0.2f, 3.6f, 5, 1); c.reduce_motion = 1; frame(&t, &c, 1);
        scene->lost();
        CHECK(scene->init() == 0, "init again after a lost context");
        make_ctx(&c, 4, 320, 180, 0.3f, 0.2f, 3.6f, 6, 1); frame(&t, &c, 1);
        target_free(&t);
    }
    /* prepared between frames (scene.h prepare; cube VM QA 2026-12-06: the first open took 3.4 s): from a fresh context,
     * small steps until done, none much longer than one compile; then the first frame compiles and reads nothing */
    if (scene->prepare) {
        scene->lost();
        CHECK(scene->init() == 0, "init for preparing");
        double worst = 0, total = 0;
        int steps = 0, r = 1;
        while (r > 0 && steps < 5000) {
            double t0 = now();
            r = scene->prepare(CUBE_SQ_HIGH, 34, t0 * 1e3 + 2.0);
            double ms = (now() - t0) * 1e3;
            total += ms; steps++;
            if (ms > worst) worst = ms;
        }
        printf("prepare: %d steps, %.1f ms in all, the longest %.1f ms (%s)\n", steps, total, worst, rshort);
        CHECK(r == 0, "prepared (%d)", r);
        CHECK(worst < 60, "no step much longer than one compile (%.1f ms)", worst);
        Target t; target(&t, 640, 360);
        CubeSceneCtx c;
        make_ctx(&c, 4, 640, 360, 0.3f, 0.2f, 3.6f, 7, CUBE_SQ_HIGH);
        frame(&t, &c, 1);                       /* builds the tank (not prepared: it depends on the face count) */
        if (scene->warming) scene->warming();
        make_ctx(&c, 4, 640, 360, 0.35f, 0.2f, 3.6f, 7.1, CUBE_SQ_HIGH);
        frame(&t, &c, 1);                       /* every fish's model and program was ready: nothing read or compiled */
        CHECK(!scene->warming || !scene->warming(), "after preparing, a frame reads and compiles nothing");
        double content = 0;
        save(&t, NULL, &content);
        CHECK(content > 0.12, "prepared: the picture has content (%.2f)", content);
        target_free(&t);
    }
    printf(fails ? "aquarium-render: %d FAILED\n" : "aquarium-render: ok\n", fails);
    return fails != 0;
}
