/* view.c — the cube's GL pass (view.h, docs/CUBE.md).
 *
 * Per display and frame: the desktop shown now composed into its live face (gpu_compose_to); the scene framebuffer
 * (colour + 16-bit depth, the display's size × the quality's scale) cleared to the reef background; the back faces
 * (only when the glass lets them show); the interior scene (scene.h, depth on); the front faces, glass-blended with a
 * light rim; then that framebuffer drawn to the screen and the safety band over it. Our own static GLSL only: nothing
 * here comes from a theme. Programs are compiled at the first open in a context, never at gpu_init; a failed compile
 * or any GL error turns the cube off for the session (never the GPU path). */
#include "view.h"
#include "input.h"
#include "scene.h"
#include "snap.h"
#include "../gpu/gpuext.h"
#include "../outputs.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const CubeScene *scene;
static int scene_ok = -2;               /* -2 not tried in this context, -1 refused, 0 ready */
void cube_scene_set(const CubeScene *s) { scene = s; scene_ok = -2; }

#ifndef LORD_GPU

void cube_view_draw(void *ctx, int out, int W, int H) { (void)ctx; (void)out; (void)W; (void)H; }
void cube_view_closed(void) {}
void cube_view_lost(void) {}
double cube_view_last_ms(void) { return 0; }
int cube_view_prepare(double deadline_ms) { (void)deadline_ms; return 0; }
int cube_view_background(int out, GpuTex **dst, int W, int H, const CubeBgParams *p) { (void)out; (void)dst; (void)W; (void)H; (void)p; return -1; }
void cube_view_background_free(void) {}

#else

#include <GLES2/gl2.h>

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static const char *vs_face =
    "attribute vec3 a_pos; attribute vec2 a_uv; uniform mat4 u_mvp; varying vec2 v_uv;\n"
    "void main() { v_uv = a_uv; gl_Position = u_mvp * vec4(a_pos, 1.0); }\n";
static const char *fs_face =
    "precision mediump float; varying vec2 v_uv; uniform sampler2D u_tex;\n"
    "uniform float u_op, u_shade, u_rim, u_swap;\n"
    "void main() { vec4 c = texture2D(u_tex, v_uv); c = mix(c, c.bgra, u_swap);\n"
    "  float e = min(min(v_uv.x, 1.0 - v_uv.x), min(v_uv.y, 1.0 - v_uv.y));\n"
    "  float rim = (1.0 - smoothstep(0.0, 0.008, e)) * u_rim;\n"
    "  vec3 rgb = c.rgb * u_shade + vec3(0.72, 0.88, 1.0) * rim;\n"
    "  gl_FragColor = vec4(rgb, 1.0) * u_op; }\n";
static const char *vs_2d =
    "attribute vec2 a_pos; attribute vec2 a_uv; varying vec2 v_uv;\n"
    "void main() { v_uv = a_uv; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
/* the reef background: deep blue, lighter above, a soft vignette */
static const char *fs_bg =
    "precision mediump float; varying vec2 v_uv; uniform vec3 u_top, u_bot;\n"
    "void main() { vec3 c = mix(u_bot, u_top, smoothstep(0.0, 1.0, v_uv.y));\n"
    "  vec2 d = v_uv - vec2(0.5, 0.62); float v = 1.0 - 0.45 * dot(d, d) * 2.2;\n"
    "  gl_FragColor = vec4(c * v, 1.0); }\n";
static const char *fs_blit =
    "precision mediump float; varying vec2 v_uv; uniform sampler2D u_tex;\n"
    "void main() { gl_FragColor = vec4(texture2D(u_tex, v_uv).rgb, 1.0); }\n";

static struct {
    unsigned gen;
    int tried, ok, stage;
    GLuint face, bg, blit;
    GLint f_mvp, f_tex, f_op, f_shade, f_rim, f_swap, b_top, b_bot, l_tex;
} P;

typedef struct {
    GpuTex *live, *scol;                /* the live face; the scene's colour */
    GLuint depth, fbo;
    int sw, sh;
    GpuTex *mini[CUBE_FACES_MAX];
    char miniid[CUBE_FACES_MAX][CUBE_ID_MAX + 1];
    double opened;                      /* the open these miniatures were made for */
} OutGL;
static OutGL V[OUT_MAX];
static unsigned vgen;
static double last_ms;
double cube_view_last_ms(void) { return last_ms; }

static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[256];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "cube: shader: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
static GLuint program(const char *vs, const char *fs) {
    GLuint v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_uv");
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(p); return 0; }
    return p;
}

/* one program a step (cube_view_prepare between frames, or all at once at the first open in this context):
 * 1 all ready, 0 a step done, -1 failed */
static int program_step(void) {
    if (P.gen != gpu_generation()) { memset(&P, 0, sizeof P); P.gen = gpu_generation(); }
    if (P.tried) return P.ok ? 1 : -1;
    cube_core_warming();                    /* compiling: not a frame the quality is judged by */
    GLuint *dst = P.stage == 0 ? &P.face : P.stage == 1 ? &P.bg : &P.blit;
    *dst = P.stage == 0 ? program(vs_face, fs_face) : program(vs_2d, P.stage == 1 ? fs_bg : fs_blit);
    P.stage++;
    if (!*dst) { P.tried = 1; fprintf(stderr, "cube: programs failed: the cube is off\n"); P.ok = 0; return -1; }
    if (P.stage < 3) return 0;
    P.tried = 1;
    P.f_mvp = glGetUniformLocation(P.face, "u_mvp");
    P.f_tex = glGetUniformLocation(P.face, "u_tex");
    P.f_op = glGetUniformLocation(P.face, "u_op");
    P.f_shade = glGetUniformLocation(P.face, "u_shade");
    P.f_rim = glGetUniformLocation(P.face, "u_rim");
    P.f_swap = glGetUniformLocation(P.face, "u_swap");
    P.b_top = glGetUniformLocation(P.bg, "u_top");
    P.b_bot = glGetUniformLocation(P.bg, "u_bot");
    P.l_tex = glGetUniformLocation(P.blit, "u_tex");
    return P.ok = 1;
}
static int programs(void) {
    int r;
    while ((r = program_step()) == 0) {}
    return r == 1;
}

static void forget_all(int delete_gl) {
    for (int o = 0; o < OUT_MAX; o++) {
        OutGL *v = &V[o];
        gpu_tex_free(v->live);
        gpu_tex_free(v->scol);
        for (int i = 0; i < CUBE_FACES_MAX; i++) gpu_tex_free(v->mini[i]);
        if (delete_gl && vgen == gpu_generation() && gpu_generation()) {
            if (v->depth) glDeleteRenderbuffers(1, &v->depth);
            if (v->fbo) glDeleteFramebuffers(1, &v->fbo);
        }
        memset(v, 0, sizeof *v);
    }
}
void cube_view_closed(void) {
    forget_all(1);
    if (scene && scene->close && scene_ok == 0) scene->close();
}
void cube_view_lost(void) {
    forget_all(0);
    memset(&P, 0, sizeof P);
    if (scene && scene->lost && scene_ok == 0) scene->lost();
    scene_ok = -2;
}

int cube_view_prepare(double deadline) {
    if (!gpu_make_current()) return 0;
    if (vgen != gpu_generation()) { forget_all(0); vgen = gpu_generation(); }
    int did = 0, r;
    while ((r = program_step()) == 0) { did = 1; if (now_ms() >= deadline) break; }
    if (did) cube_core_warming();
    if (r < 0) return 0;
    if (r == 0) return 1;
    if (!scene) return 0;
    if (scene_ok == -2) {
        if (now_ms() >= deadline) return 1;
        scene_ok = scene->init ? scene->init() : 0;
        cube_core_warming();
    }
    if (scene_ok != 0 || !scene->prepare || now_ms() >= deadline) return scene_ok == 0 && scene->prepare ? 1 : 0;
    int q = cube_core_start_quality();
    int more = scene->prepare(q == CUBE_Q_LOW ? CUBE_SQ_LOW : q == CUBE_Q_MEDIUM ? CUBE_SQ_MEDIUM : CUBE_SQ_HIGH, cube_core()->cfg.fish, deadline);
    if (scene->warming && scene->warming()) cube_core_warming();
    return more > 0;
}

static void quad2d(float u0, float v0, float u1, float v1) {
    const GLfloat q[] = { -1, -1, u0, v0, 1, -1, u1, v0, -1, 1, u0, v1, 1, 1, u1, v1 };
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, q);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, q + 2);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void background(float tr, float tg, float tb, float br, float bg, float bb) {
    glUseProgram(P.bg);
    glUniform3f(P.b_top, tr, tg, tb);
    glUniform3f(P.b_bot, br, bg, bb);
    glDisable(GL_BLEND);
    quad2d(0, 0, 1, 1);
    glEnable(GL_BLEND);
}

/* A face with no snapshot (never visited this session): the Overview-style miniature, frames over a dark reef */
_Static_assert(CUBE_MINI_OUTS >= OUT_MAX, "a miniature for every display");
static GpuTex *miniature(OutGL *v, int i, const CubeFace *f, int out, int W, int H) {
    int w = W > 960 ? 960 : W, h = (int)((long)H * w / (W > 0 ? W : 1));
    if (h < 16) h = 16;
    if (v->mini[i] && !strcmp(v->miniid[i], f->id) && gpu_tex_current(v->mini[i])) return v->mini[i];
    if (!gpu_target(&v->mini[i], w, h)) return NULL;
    cube_core_warming();
    gpu_tex_noread(v->mini[i]);
    snprintf(v->miniid[i], sizeof v->miniid[i], "%s", f->id);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu_tex_gl(v->mini[i], NULL, NULL, NULL), 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        background(0.09f, 0.27f, 0.42f, 0.02f, 0.08f, 0.16f);
        float ar = (float)((f->accent >> 16) & 255) / 255, ag = (float)((f->accent >> 8) & 255) / 255, ab = (float)(f->accent & 255) / 255;
        if (!f->accent) { ar = 1.0f; ag = 0.48f; ab = 0.35f; }
        glEnable(GL_SCISSOR_TEST);
        const CubeRect *frames;
        int nframes = cube_face_frames(f, out, &frames);     /* this display's own windows (sdk/cube.js minisFor) */
        for (int k = 0; k < nframes; k++) {
            const CubeRect *r = &frames[k];
            int x0 = (int)(r->x * (float)w), x1 = (int)((r->x + r->w) * (float)w);
            int y0 = (int)(r->y * (float)h), y1 = (int)((r->y + r->h) * (float)h);
            if (x1 - x0 < 2 || y1 - y0 < 2) continue;
            int bar = (y1 - y0) / 10 < 3 ? 3 : (y1 - y0) / 10;
            glScissor(x0, h - y1, x1 - x0, y1 - y0);            /* the frame's body */
            glClearColor(0.20f, 0.28f, 0.36f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glScissor(x0 + 1, h - y1 + 1, x1 - x0 - 2, y1 - y0 - 2 - bar);
            glClearColor(0.12f, 0.18f, 0.25f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glScissor(x0, h - y0 - bar, x1 - x0, bar);           /* its title bar in the accent */
            glClearColor(ar * 0.8f, ag * 0.8f, ab * 0.8f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glDisable(GL_SCISSOR_TEST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return v->mini[i];
}

/* the scene framebuffer at that size (remade when it changes) */
static int scene_target(OutGL *v, int w, int h) {
    if (v->scol && v->sw == w && v->sh == h && gpu_tex_current(v->scol) && v->fbo) return 0;
    if (!gpu_target(&v->scol, w, h)) return -1;
    cube_core_warming();
    gpu_tex_noread(v->scol);
    if (!v->fbo) glGenFramebuffers(1, &v->fbo);
    if (!v->depth) glGenRenderbuffers(1, &v->depth);
    glBindRenderbuffer(GL_RENDERBUFFER, v->depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, v->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu_tex_gl(v->scol, NULL, NULL, NULL), 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, v->depth);
    int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    v->sw = w;
    v->sh = h;
    return ok ? 0 : -1;
}

static void draw_face(const float mvp[16], const float c[4][3], GpuTex *t, float op, float shade, float rim) {
    int swap = 0;
    unsigned id = gpu_tex_gl(t, NULL, &swap, NULL);
    if (!id) return;
    /* the textures are framebuffer pictures, rows bottom-up: the top of the face is v = 1 */
    const GLfloat q[] = { c[0][0], c[0][1], c[0][2], 0, 1,  c[1][0], c[1][1], c[1][2], 1, 1,
                          c[2][0], c[2][1], c[2][2], 0, 0,  c[3][0], c[3][1], c[3][2], 1, 0 };
    glUseProgram(P.face);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, id);
    glUniformMatrix4fv(P.f_mvp, 1, GL_FALSE, mvp);
    glUniform1i(P.f_tex, 0);
    glUniform1f(P.f_op, op);
    glUniform1f(P.f_shade, shade);
    glUniform1f(P.f_rim, rim);
    glUniform1f(P.f_swap, swap ? 1.0f : 0.0f);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, q);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, q + 3);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static float face_shade(const float n[3]) {
    const float L[3] = { 0.28f, 0.45f, 0.85f };            /* normalized below */
    float l = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    float d = (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) / l;
    return 0.55f + 0.45f * (d > 0 ? d : 0);
}

void cube_view_draw(void *ctx, int out, int W, int H) {
    const CubeFrame *fr = ctx;
    const CubeState *st = cube_core();
    double t0 = now_ms();
    if (!st->open || W <= 0 || H <= 0) return;
    if (!programs()) { cube_core_turn_off(); return; }
    if (vgen != gpu_generation()) { forget_all(0); vgen = gpu_generation(); }
    GLint screen = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen);
    while (glGetError() != GL_NO_ERROR) {}
    OutGL *v = &V[out >= 0 && out < OUT_MAX ? out : 0];
    int s = st->rtl ? -1 : 1;

    /* the faces' pictures: the desktop shown now live, the others their snapshots or miniatures */
    GpuTex *tex[CUBE_FACES_MAX] = { 0 };
    if (out >= 0) {
        int lw = W > 1920 ? 1920 : W, lh = (int)((long)H * lw / W);
        if (gpu_target(&v->live, lw, lh)) {
            gpu_tex_noread(v->live);
            if (!gpu_compose_to(v->live, out, fr ? fr->layer : NULL, NULL, 0, 0)) tex[st->current] = v->live;
        }
    }
    for (int i = 0; i < st->n; i++) {
        if (tex[i]) continue;
        tex[i] = out >= 0 ? (GpuTex *)cube_snap_tex(out, st->faces[i].id) : NULL;
        if (!tex[i] || !gpu_tex_noread_is(tex[i])) tex[i] = miniature(v, i, &st->faces[i], out, W, H);
    }

    /* the scene framebuffer at the quality's scale, at most 1920 px wide (1280 on a small GPU) */
    static const float scale[3] = { 0.5f, 0.75f, 1.0f };
    int q = st->quality < 0 ? 0 : st->quality > 2 ? 2 : st->quality;
    int cap = gpu_lowend() ? 1280 : 1920;
    GLint maxtex = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxtex);
    if (cap > maxtex) cap = maxtex;
    int sw = (int)((float)W * scale[q]), sh = (int)((float)H * scale[q]);
    if (sw > cap) { sh = (int)((long)sh * cap / sw); sw = cap; }
    if (sh > maxtex) { sw = (int)((long)sw * maxtex / sh); sh = maxtex; }
    if (sw < 16 || sh < 16 || scene_target(v, sw, sh)) { cube_core_turn_off(); return; }

    float view[16], proj[16], vp[16], eye[3], ry[16], rx[16], model[16], mvp[16];
    float aspect = (float)W / (float)H;
    cube_core_camera(aspect, view, proj, vp, eye);
    m4_rot_y(ry, st->ph.yaw);
    m4_rot_x(rx, st->ph.pitch);
    m4_mul(model, rx, ry);
    m4_mul(mvp, vp, model);

    glBindFramebuffer(GL_FRAMEBUFFER, v->fbo);
    glViewport(0, 0, sw, sh);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    background(0.05f, 0.22f, 0.36f, 0.01f, 0.05f, 0.11f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    /* which faces look at the camera */
    int front[CUBE_FACES_MAX];
    float shade[CUBE_FACES_MAX], corners[CUBE_FACES_MAX][4][3];
    for (int i = 0; i < st->n; i++) {
        float n[3], c4[4], nw[4], cw[4], ctr[3];
        cube_face_corners(&st->pr, i, s, corners[i]);
        cube_face_normal(&st->pr, i, s, n);
        for (int k = 0; k < 3; k++) ctr[k] = (corners[i][0][k] + corners[i][3][k]) / 2;
        m4_point(model, ctr, cw);
        float n0[3] = { 0, 0, 0 };
        m4_point(model, n, nw);
        m4_point(model, n0, c4);
        float nn[3] = { nw[0] - c4[0], nw[1] - c4[1], nw[2] - c4[2] };
        float to[3] = { eye[0] - cw[0], eye[1] - cw[1], eye[2] - cw[2] };
        front[i] = nn[0] * to[0] + nn[1] * to[1] + nn[2] * to[2] > 0;
        shade[i] = face_shade(nn);
    }
    float glass = st->cfg.glass;
    /* back faces, seen through the glass */
    if (glass < 0.999f)
        for (int i = 0; i < st->n; i++)
            if (!front[i]) draw_face(mvp, (const float(*)[3])corners[i], tex[i], 1.0f, 0.42f, 0.0f);
    /* the interior */
    if (scene && scene_ok == -2) { scene_ok = scene->init ? scene->init() : 0; cube_core_warming(); }
    if (scene && scene_ok == 0) {
        CubeSceneCtx sc;
        memset(&sc, 0, sizeof sc);
        m4_mul(sc.view, view, model);
        memcpy(sc.proj, proj, sizeof sc.proj);
        m4_mul(sc.viewproj, proj, sc.view);
        float inv[16], e4[4];
        if (!m4_invert(inv, model)) { m4_point(inv, eye, e4); memcpy(sc.eye, e4, sizeof sc.eye); }
        sc.nfaces = st->n;
        sc.apothem = st->pr.apothem;
        sc.circumradius = st->pr.circ;
        sc.half_h = st->pr.half_h;
        sc.yaw = st->ph.yaw;
        sc.pitch = st->ph.pitch;
        sc.time = st->time_s;
        sc.dt = st->dt;
        sc.quality = q;
        sc.vw = sw;
        sc.vh = sh;
        sc.reduce_motion = st->cfg.reduce;
        sc.fish = st->cfg.fish;
        sc.out = out;
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        scene->draw(&sc);
        if (scene->warming && scene->warming()) cube_core_warming();    /* it built or loaded something */
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, v->fbo);
        glViewport(0, 0, sw, sh);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        for (int k = 0; k < 8; k++) glDisableVertexAttribArray((GLuint)k);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    /* the front faces: glass over the interior, with a light rim */
    for (int i = 0; i < st->n; i++)
        if (front[i]) draw_face(mvp, (const float(*)[3])corners[i], tex[i], glass, shade[i], 0.45f);

    /* to the screen, then the safety band over everything */
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)screen);
    glViewport(0, 0, W, H);
    glUseProgram(P.blit);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, gpu_tex_gl(v->scol, NULL, NULL, NULL));
    glUniform1i(P.l_tex, 0);
    glDisable(GL_BLEND);
    quad2d(0, 0, 1, 1);
    glEnable(GL_BLEND);
    if (fr && fr->band && fr->band_w > 0 && fr->band_h > 0 && out >= 0)
        gpu_draw(fr->band, fr->band_x, fr->band_y, fr->band_w, fr->band_h, fr->band_x, fr->band_y, fr->band_w, fr->band_h,
                 (Rect){ 0, 0, W, H }, 1);
    GLenum err = glGetError();
    last_ms = now_ms() - t0;
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "cube: GL error 0x%x: the cube is off for this session\n", (unsigned)err);
        cube_core_turn_off();
    }
}


/* ---- the live background (view.h cube_view_background; docs/CUBE.md "The live background") ----
 * The same tank the cube holds, seen from just in front of its front glass: the scene alone, no faces, filling the
 * display. Its own colour target and depth per display, at the caller's resolution. */
static struct { GLuint fbo, depth; int w, h; unsigned gen; } BG[OUT_MAX + 1];

void cube_view_background_free(void) {
    for (int i = 0; i <= OUT_MAX; i++) {
        if (BG[i].gen && BG[i].gen == gpu_generation() && gpu_make_current()) {
            if (BG[i].fbo) glDeleteFramebuffers(1, &BG[i].fbo);
            if (BG[i].depth) glDeleteRenderbuffers(1, &BG[i].depth);
        }
        memset(&BG[i], 0, sizeof BG[i]);
    }
}

int cube_view_background(int out, GpuTex **dst, int W, int H, const CubeBgParams *bp) {
    if (!dst || !bp || W <= 0 || H <= 0 || !(bp->scale > 0) || !(bp->main_aspect > 0) || cube_core_is_open()) return -1;
    if (!programs()) return -1;
    if (vgen != gpu_generation()) { forget_all(0); vgen = gpu_generation(); }
    int bi = out >= 0 && out < OUT_MAX ? out : OUT_MAX;
    if (BG[bi].gen != gpu_generation()) memset(&BG[bi], 0, sizeof BG[bi]);
    int cap = gpu_lowend() ? 1280 : 1920;
    GLint maxtex = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxtex);
    if (cap > maxtex) cap = maxtex;
    float sc = bp->scale > 1 ? 1 : bp->scale;
    int w = (int)((float)W * sc), h = (int)((float)H * sc);
    if (w > cap) { h = (int)((long)h * cap / w); w = cap; }
    if (h > maxtex) { w = (int)((long)w * maxtex / h); h = maxtex; }
    /* a scene-only texture (gpuext.h): nothing composes a desktop into it, so it is a readable picture */
    if (w < 16 || h < 16 || !gpu_scene_target(dst, w, h)) return -1;
    GLint prev_fb = 0, prev_vp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fb);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    while (glGetError() != GL_NO_ERROR) {}
    if (!BG[bi].fbo || BG[bi].w != w || BG[bi].h != h) {
        if (!BG[bi].fbo) glGenFramebuffers(1, &BG[bi].fbo);
        if (!BG[bi].depth) glGenRenderbuffers(1, &BG[bi].depth);
        glBindRenderbuffer(GL_RENDERBUFFER, BG[bi].depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
        BG[bi].w = w; BG[bi].h = h; BG[bi].gen = gpu_generation();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, BG[bi].fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu_tex_gl(*dst, NULL, NULL, NULL), 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, BG[bi].depth);
    int rc = -1;
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_DEPTH_TEST);
        background(0.05f, 0.22f, 0.36f, 0.01f, 0.05f, 0.11f);
        /* the tank of the cube (the main display's prism, so opening the cube finds the same fish), and a camera just in
         * front of face 0 that fills this display with it (cropping the side that doesn't fit) */
        CubePrism pr;
        int n = bp->nfaces >= 3 && bp->nfaces <= CUBE_FACES_MAX ? bp->nfaces : 4;
        if (!cube_prism(&pr, n, bp->main_aspect)) {
            const float fovy = 0.70f;
            float aspect = (float)W / (float)H, t = tanf(fovy / 2);
            float dh = pr.half_h / t, dw = pr.half_w / (t * aspect);
            float d = pr.apothem + 0.96f * (dh < dw ? dh : dw);
            float eye[3] = { 0, 0, d }, ctr[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 };
            CubeSceneCtx c;
            memset(&c, 0, sizeof c);
            m4_lookat(c.view, eye, ctr, up);
            m4_perspective(c.proj, fovy, aspect, 0.05f, d + pr.circ * 4 + 4);
            m4_mul(c.viewproj, c.proj, c.view);
            memcpy(c.eye, eye, sizeof eye);
            c.nfaces = n;
            c.apothem = pr.apothem;
            c.circumradius = pr.circ;
            c.half_h = pr.half_h;
            c.time = bp->time_s;
            c.dt = bp->dt;
            c.quality = bp->quality < 0 ? 0 : bp->quality > 2 ? 2 : bp->quality;
            c.vw = w;
            c.vh = h;
            c.reduce_motion = bp->reduce_motion;
            c.fish = bp->fish;
            c.out = out;
            if (scene && scene_ok == -2) scene_ok = scene->init ? scene->init() : 0;
            if (scene && scene_ok == 0) {
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_LESS);
                glDepthMask(GL_TRUE);
                glClear(GL_DEPTH_BUFFER_BIT);
                scene->draw(&c);
                if (scene->warming) scene->warming();
                glDisable(GL_DEPTH_TEST);
            }
            rc = 0;
        }
    }
    for (int k = 0; k < 8; k++) glDisableVertexAttribArray((GLuint)k);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glUseProgram(0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fb);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (glGetError() != GL_NO_ERROR) rc = -1;
    return rc;
}

#endif
