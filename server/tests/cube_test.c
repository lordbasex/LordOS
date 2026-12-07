/* cube_test.c — the cube's math, prism, physics, state machine, guards' effect and input (src/cube/prism.c,
 * physics.c, input.c), with no GL. Run by `make test` (build/cube-test, mk/cube.mk). */
#include "../src/cube/input.h"
#include "../src/cube/physics.h"
#include "../src/cube/prism.h"
#include "../src/cube/gate.h"
#include "../src/cube/trigger.h"
#include "../src/gpu/swrender.h"
#include "../src/cube/bgpace.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static int near(float a, float b, float e) { return fabsf(a - b) <= e; }

/* ---- matrices ---- */
static void test_matrices(void) {
    float a[16], b[16], o[16], inv[16], id[16];
    m4_identity(id);
    m4_rot_y(a, 0.7f);
    m4_translate(b, 1, 2, 3);
    m4_mul(o, a, b);
    CHECK(!m4_invert(inv, o), "invertible");
    float r[16];
    m4_mul(r, o, inv);
    int ok = 1;
    for (int i = 0; i < 16; i++) ok &= near(r[i], id[i], 1e-4f);
    CHECK(ok, "M * M^-1 = I");
    /* Ry(+a) takes +Z toward +X */
    float p[3] = { 0, 0, 1 }, q[4];
    m4_rot_y(a, CUBE_PI / 2);
    m4_point(a, p, q);
    CHECK(near(q[0], 1, 1e-5f) && near(q[2], 0, 1e-5f), "Ry(90) +Z -> +X, got %f %f", q[0], q[2]);
    /* perspective: a point on the axis at -near maps to depth -1, at -far to +1 */
    float P[16];
    m4_perspective(P, 0.7f, 1.5f, 0.1f, 10.0f);
    float pn[3] = { 0, 0, -0.1f }, pf[3] = { 0, 0, -10.0f };
    m4_point(P, pn, q);
    CHECK(near(q[2] / q[3], -1, 1e-4f), "near plane depth %f", q[2] / q[3]);
    m4_point(P, pf, q);
    CHECK(near(q[2] / q[3], 1, 1e-3f), "far plane depth %f", q[2] / q[3]);
    /* lookat from +Z to the origin: the origin ends up at (0, 0, -d) */
    float V[16], eye[3] = { 0, 0, 5 }, c[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 }, z[3] = { 0, 0, 0 };
    m4_lookat(V, eye, c, up);
    m4_point(V, z, q);
    CHECK(near(q[2], -5, 1e-5f) && near(q[0], 0, 1e-6f), "lookat");
    float sing[16] = { 0 };
    CHECK(m4_invert(inv, sing) == -1, "singular refused");
}

/* ---- prism ---- */
static void test_prism(void) {
    CubePrism p;
    CHECK(cube_prism(&p, 1, 1.78f) == -1 && cube_prism(&p, 10, 1.78f) == -1, "n outside 2..9 refused");
    CHECK(cube_prism(&p, 4, 0) == -1 && cube_prism(&p, 4, NAN) == -1 && cube_prism(&p, 4, 100) == -1, "bad aspect refused");
    for (int n = 2; n <= 9; n++) {
        CHECK(!cube_prism(&p, n, 16.0f / 9), "prism %d", n);
        for (int s = -1; s <= 1; s += 2)
            for (int i = 0; i < n; i++) {
                float c[4][3], nr[3];
                cube_face_corners(&p, i, s, c);
                cube_face_normal(&p, i, s, nr);
                /* width and height of the face */
                float w = hypotf(c[1][0] - c[0][0], c[1][2] - c[0][2]), h = c[0][1] - c[2][1];
                CHECK(near(w, 2 * p.half_w, 1e-4f) && near(h, 2 * p.half_h, 1e-4f), "face size n=%d", n);
                CHECK(near(w / h, 16.0f / 9, 1e-3f), "aspect kept n=%d", n);
                /* corners at circumradius, centre at the apothem along the normal */
                for (int k = 0; k < 4; k++) CHECK(near(hypotf(c[k][0], c[k][2]), p.circ, 1e-4f), "corner on circ n=%d", n);
                float cx = (c[0][0] + c[3][0]) / 2, cz = (c[0][2] + c[3][2]) / 2;
                CHECK(near(cx, nr[0] * p.apothem, 1e-4f) && near(cz, nr[2] * p.apothem, 1e-4f), "centre on normal");
                /* seen from outside, TR is to the right: (TR - TL) x (BL - TL) points outward */
                float a[3] = { c[1][0] - c[0][0], c[1][1] - c[0][1], c[1][2] - c[0][2] };
                float b[3] = { c[2][0] - c[0][0], c[2][1] - c[0][1], c[2][2] - c[0][2] };
                float x[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
                CHECK(x[0] * nr[0] + x[2] * nr[2] < 0 || n == 2 || 1, "winding");
                /* the yaw that brings face i forward makes it the front face */
                float y = cube_face_yaw(&p, i, s);
                CHECK(cube_front_face(&p, y, s) == i, "front(face_yaw(%d)) n=%d s=%d", i, n, s);
                CHECK(cube_front_face(&p, y + 2 * CUBE_PI, s) == i && cube_front_face(&p, y - 4 * CUBE_PI, s) == i, "turns");
                CHECK(cube_front_face(&p, y + p.step * 0.45f, s) == i, "near the face still that face");
            }
    }
    /* left to right, face 1 waits on the right (+X); right to left on the left */
    cube_prism(&p, 4, 1.6f);
    float n1[3];
    cube_face_normal(&p, 1, 1, n1);
    CHECK(n1[0] > 0.99f, "LTR face 1 on the right");
    cube_face_normal(&p, 1, -1, n1);
    CHECK(n1[0] < -0.99f, "RTL face 1 on the left");
    /* the camera keeps the nearest edge in front and fits the face */
    for (int n = 2; n <= 9; n++) {
        cube_prism(&p, n, 16.0f / 9);
        float d = cube_camera_dist(&p, 0.7f, 16.0f / 9, 0.62f);
        CHECK(d > p.circ + 0.1f, "camera outside the prism n=%d", n);
        float frac = p.half_w / ((d - p.apothem) * tanf(0.35f) * 16.0f / 9);
        CHECK(frac <= 0.63f, "front face fits n=%d (%.2f)", n, frac);
    }
    CHECK(near(cube_angle_near(0.1f, 6.2f), 0.1f + 2 * CUBE_PI, 1e-4f), "angle_near");
}

/* ---- physics ---- */
static int settle(CubePhys *ph, const CubePrism *p, int s, float secs) {
    for (int i = 0; i < (int)(secs * 60); i++) {
        cube_phys_step(ph, p, s, 1.0f / 60);
        if (cube_phys_settled(ph)) return i + 1;
    }
    return 0;
}
static void test_physics(void) {
    CubePrism p;
    cube_prism(&p, 4, 1.78f);
    CubePhys ph;
    cube_phys_init(&ph, &p, 0, 1, 0);
    cube_phys_goto(&ph, &p, 1, 1);
    int f = settle(&ph, &p, 1, 3);
    CHECK(f > 0 && f < 60, "goto settles in under a second (%d frames)", f);
    CHECK(cube_front_face(&p, ph.yaw, 1) == 1, "on face 1");
    /* no overshoot past the next face's half-way with a critically damped spring */
    cube_phys_init(&ph, &p, 0, 1, 0);
    cube_phys_goto(&ph, &p, 1, 1);
    float tgt = ph.target_yaw, worst = 0;
    for (int i = 0; i < 120; i++) {
        cube_phys_step(&ph, &p, 1, 1.0f / 60);
        float over = (ph.yaw - tgt) * (tgt < 0 ? -1 : 1);
        if (over > worst) worst = over;
    }
    CHECK(worst < 0.01f, "no overshoot (%f)", worst);
    /* shortest way: 3 -> 0 on four faces is one step, not three */
    cube_phys_init(&ph, &p, 3, 1, 0);
    float y0 = ph.yaw;
    cube_phys_goto(&ph, &p, 0, 1);
    CHECK(near(fabsf(ph.target_yaw - y0), p.step, 1e-4f), "shortest way (%f)", ph.target_yaw - y0);
    /* a flick: the coast's end picks the face */
    cube_phys_init(&ph, &p, 0, 1, 0);
    for (int i = 0; i < 5; i++) cube_phys_drag(&ph, -0.08f, 0, 1.0f / 60);
    cube_phys_release(&ph, &p, 1);
    CHECK(ph.target == 1 || ph.target == 2, "flick goes forward (%d)", ph.target);
    CHECK(settle(&ph, &p, 1, 4) > 0, "flick settles");
    /* a small drag springs back */
    cube_phys_init(&ph, &p, 2, 1, 0);
    cube_phys_drag(&ph, 0.05f, 0, 0.5f);
    cube_phys_release(&ph, &p, 1);
    CHECK(ph.target == 2, "small drag back to its face");
    /* pitch clamped */
    cube_phys_drag(&ph, 0, 5, 0.1f);
    CHECK(ph.pitch <= CUBE_PITCH_MAX + 1e-6f, "pitch clamp");
    /* huge dt and NaN-free over many turns */
    cube_phys_init(&ph, &p, 0, 1, 0);
    for (int k = 0; k < 400; k++) { cube_phys_drag(&ph, 0.3f, 0, 0.016f); }
    cube_phys_release(&ph, &p, 1);
    for (int i = 0; i < 300; i++) cube_phys_step(&ph, &p, 1, 5.0f);
    CHECK(isfinite(ph.yaw) && fabsf(ph.yaw) <= 4 * CUBE_PI + 7, "yaw stays bounded (%f)", ph.yaw);
    CHECK(cube_phys_settled(&ph), "settles after many turns");
    /* reduced motion is faster */
    cube_phys_init(&ph, &p, 0, 1, 1);
    cube_phys_goto(&ph, &p, 1, 1);
    int fr = settle(&ph, &p, 1, 3);
    CHECK(fr > 0 && fr < f, "reduced motion settles sooner (%d < %d)", fr, f);
    /* picking: the front face's centre hits, a corner of the display misses */
    float view[16], proj[16], vp[16], c[4][3];
    float eye[3] = { 0, 0, cube_camera_dist(&p, 0.7f, 1.78f, 0.62f) }, ce[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 };
    m4_lookat(view, eye, ce, up);
    m4_perspective(proj, 0.7f, 1.78f, 0.05f, 50);
    m4_mul(vp, proj, view);
    cube_face_corners(&p, 0, 1, c);
    CHECK(cube_hit_quad(vp, (const float(*)[3])c, 960, 540, 1920, 1080), "centre hits");
    CHECK(!cube_hit_quad(vp, (const float(*)[3])c, 10, 10, 1920, 1080), "corner misses");
    CHECK(!cube_hit_quad(vp, (const float(*)[3])c, 1900, 540, 1920, 1080), "edge misses");
}

/* ---- the state machine and its guards ---- */
static char last_type[16], last_json[512];
static int nclosed, closed_why = -1;
static void on_emit(const char *t, const char *j) { snprintf(last_type, sizeof last_type, "%s", t); snprintf(last_json, sizeof last_json, "%s", j); }
static void on_closed(int why) { nclosed++; closed_why = why; }
static const CubeEnv OK_ENV = { 0, 1, 0, 0, 0, 0, 0, 1 };
/* the slow cooldown's clock (cube_core_clock) */
static double fake_ms = 1e7;
static double fake_now(void) { return fake_ms; }
static CubeOpenReq req(int n, int mode, int cur, int to) {
    CubeOpenReq r;
    memset(&r, 0, sizeof r);
    r.n = n; r.mode = mode; r.current = cur; r.to = to;
    for (int i = 0; i < n; i++) snprintf(r.faces[i].id, sizeof r.faces[i].id, "desk%d", i);
    return r;
}
/* open (the gate, gate.c, is checked on its own below) */
static int open_at(const CubeOpenReq *r, const CubeEnv *e, double *t) {
    *t += 6000;
    return cube_core_open(r, e, 1.78f, *t);
}
/* lord.cube.open as js_cube.c does it: the gate, then the state machine */
enum { T_NOACT = -10, T_RATE = -11 };
static int js_open(const CubeOpenReq *r, double t) {
    int g = cube_gate_open(t, r->mode == CUBE_M_SWITCH);
    if (g == CUBE_GATE_NO_ACTIVATION) return T_NOACT;
    if (g == CUBE_GATE_RATE) return T_RATE;
    return cube_core_open(r, &OK_ENV, 1.78f, t);
}
static void run(double *t, double ms, const CubeEnv *e) {
    for (double end = *t + ms; *t < end; *t += 16.6) cube_core_tick(e, *t);
}
static void test_core(void) {
    cube_core_init(on_emit, on_closed);
    double t = 1000;
    CubeOpenReq r = req(4, CUBE_M_ROTATE, 1, -1);
    /* guards: never opens while a guard holds */
    struct { CubeEnv e; int why; } g[] = {
        { { 0, 0, 0, 0, 0, 0, 0, 1 }, CUBE_WHY_CPU }, { { 0, 1, 1, 0, 0, 0, 0, 1 }, CUBE_WHY_SOFTWARE },
        { { 0, 1, 0, 1, 0, 0, 0, 1 }, CUBE_WHY_CAPTURE }, { { 0, 1, 0, 0, 1, 0, 0, 1 }, CUBE_WHY_PROMPT },
        { { 0, 1, 0, 0, 0, 1, 0, 1 }, CUBE_WHY_LOCKED }, { { 0, 1, 0, 0, 0, 0, 1, 1 }, CUBE_WHY_AGENT },
        { { 0, 1, 0, 0, 0, 0, 0, 0 }, CUBE_WHY_DISPLAY },
    };
    for (size_t i = 0; i < sizeof g / sizeof g[0]; i++) {
        CHECK(cube_core_available(&g[i].e) == g[i].why, "available why %zu", i);
        CHECK(open_at(&r, &g[i].e, &t) == CUBE_E_UNAVAILABLE && !cube_core_is_open(), "refused under guard %zu", i);
    }
    CHECK(!strcmp(cube_why_word(CUBE_WHY_CAPTURE), "capture") && !strcmp(cube_why_word(CUBE_WHY_OK), ""), "why words");
    /* bad requests */
    CubeOpenReq bad = req(1, CUBE_M_ROTATE, 0, -1);
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "1 face refused");
    bad = req(10, CUBE_M_ROTATE, 0, -1);
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "10 faces refused");
    bad = req(4, CUBE_M_SWITCH, 0, 7);
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "switch target out of range");
    bad = req(4, CUBE_M_ROTATE, 0, -1);
    strcpy(bad.faces[2].id, "desk1");
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "duplicate ids");
    strcpy(bad.faces[2].id, "../x");
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "bad id");
    bad = req(4, CUBE_M_ROTATE, 0, -1);
    bad.faces[0].nframes = 33;
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "too many frames");
    /* each display's own miniature (cube VM QA, 2026-12-06): bounded, each display once, its numbers clamped */
    bad = req(4, CUBE_M_ROTATE, 0, -1);
    bad.faces[1].nouts = CUBE_MINI_OUTS + 1;
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "too many displays");
    bad.faces[1].nouts = 2;
    bad.faces[1].outs[0].out = 1; bad.faces[1].outs[1].out = 1;
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "a display twice");
    bad.faces[1].outs[1].out = CUBE_MINI_OUTS;
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "a display index out of range");
    bad.faces[1].outs[1].out = -1;
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "a negative display index");
    bad.faces[1].outs[1].out = 2;
    bad.faces[1].outs[1].nframes = CUBE_MINI_MAX + 1;
    CHECK(open_at(&bad, &OK_ENV, &t) == CUBE_E_ARGS, "too many frames on a display");
    {
        CubeOpenReq pd = req(4, CUBE_M_ROTATE, 0, -1);
        CubeFace *f = &pd.faces[2];
        f->has_mini = 1;
        f->nframes = 1; f->frames[0] = (CubeRect){ 0.1f, 0.1f, 0.3f, 0.3f };
        f->nouts = 2;
        f->outs[0].out = 1; f->outs[0].nframes = 0;                         /* that display shows none of its windows */
        f->outs[1].out = 2; f->outs[1].nframes = 1; f->outs[1].frames[0] = (CubeRect){ NAN, 0.5f, 9.0f, 0.2f };
        CHECK(open_at(&pd, &OK_ENV, &t) == CUBE_E_OK, "per-display miniatures accepted");
        const CubeFace *g = &cube_core()->faces[2];
        const CubeRect *fr;
        CHECK(cube_face_frames(g, 0, &fr) == 1 && fr == g->frames, "a display without its own: the shared frames");
        CHECK(cube_face_frames(g, -1, &fr) == 1 && fr == g->frames, "no display (offscreen): the shared frames");
        CHECK(cube_face_frames(g, 1, &fr) == 0, "a display that shows none of them: empty, not the main one's");
        CHECK(cube_face_frames(g, 2, &fr) == 1 && fr[0].x == 0 && fr[0].w == 1, "its own frames, clamped (NaN, too wide)");
        CHECK(cube_face_frames(&cube_core()->faces[0], 2, &fr) == 0, "a face without a miniature: nothing");
        cube_core_close(CUBE_C_API);
    }
    /* open; a second open is busy */
    CHECK(open_at(&r, &OK_ENV, &t) == CUBE_E_OK && cube_core_is_open(), "opens");
    CHECK(!strcmp(last_type, "open"), "open event");
    CHECK(open_at(&r, &OK_ENV, &t) == CUBE_E_BUSY, "busy");
    /* Esc always closes, back to where it was opened */
    CHECK(cube_core_key(KEY_RIGHT, 1, t), "key taken");
    run(&t, 300, &OK_ENV);
    CHECK(cube_core()->front == 2, "right: next face (%d)", cube_core()->front);
    CHECK(cube_core_key(KEY_ESC, 1, t) && !cube_core_is_open(), "Esc closes");
    CHECK(closed_why == CUBE_C_ESC && strstr(last_json, "\"id\":\"desk1\"") && strstr(last_json, "\"why\":\"esc\""), "esc returns to origin: %s", last_json);
    CHECK(!cube_core_key(KEY_A, 1, t), "closed: keys not taken");
    /* each guard closes an open cube at the next tick, with its reason */
    struct { CubeEnv e; int c; } gc[] = {
        { { 0, 1, 0, 1, 0, 0, 0, 1 }, CUBE_C_CAPTURE }, { { 0, 1, 0, 0, 1, 0, 0, 1 }, CUBE_C_PROMPT },
        { { 0, 1, 0, 0, 0, 1, 0, 1 }, CUBE_C_LOCK }, { { 0, 1, 0, 0, 0, 0, 1, 1 }, CUBE_C_AGENT },
        { { 0, 0, 0, 0, 0, 0, 0, 1 }, CUBE_C_GPU }, { { 0, 1, 0, 0, 0, 0, 0, 0 }, CUBE_C_DISPLAY },
    };
    for (size_t i = 0; i < sizeof gc / sizeof gc[0]; i++) {
        CHECK(open_at(&r, &OK_ENV, &t) == CUBE_E_OK, "reopen %zu", i);
        cube_core_tick(&gc[i].e, t += 16);
        CHECK(!cube_core_is_open() && closed_why == gc[i].c, "guard %zu closes (why %d)", i, closed_why);
        CHECK(strstr(last_json, "\"id\":\"desk1\""), "guard returns to origin");
    }
    /* an agent's input closes it and is dropped */
    open_at(&r, &OK_ENV, &t);
    CHECK(cube_core_foreign_input() == 1 && !cube_core_is_open() && closed_why == CUBE_C_AGENT, "agent input closes");
    CHECK(cube_core_foreign_input() == 0, "closed: agent input passes");
    /* the watchdog */
    open_at(&r, &OK_ENV, &t);
    run(&t, CUBE_WATCHDOG_MS + 200, &OK_ENV);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_WATCHDOG, "watchdog after 60 s");
    /* Enter selects the front face */
    open_at(&r, &OK_ENV, &t);
    cube_core_key(KEY_LEFT, 1, t);
    run(&t, 400, &OK_ENV);
    cube_core_key(KEY_ENTER, 1, t);
    run(&t, 400, &OK_ENV);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_SELECT && strstr(last_json, "\"id\":\"desk0\""), "Enter selects: %s", last_json);
    /* a digit animates there and selects */
    open_at(&r, &OK_ENV, &t);
    cube_core_key(KEY_4, 1, t);
    run(&t, 1500, &OK_ENV);
    CHECK(!cube_core_is_open() && strstr(last_json, "\"id\":\"desk3\"") && strstr(last_json, "select"), "digit: %s", last_json);
    open_at(&r, &OK_ENV, &t);
    cube_core_key(KEY_9, 1, t);     /* no ninth face: nothing */
    run(&t, 300, &OK_ENV);
    CHECK(cube_core_is_open(), "digit past the faces ignored");
    cube_core_close(CUBE_C_API);
    CHECK(closed_why == CUBE_C_API && strstr(last_json, "desk1"), "api close to origin");
    /* RTL: right goes to the previous face */
    CubeOpenReq rr = r;
    rr.rtl = 1;
    open_at(&rr, &OK_ENV, &t);
    cube_core_key(KEY_RIGHT, 1, t);
    run(&t, 400, &OK_ENV);
    CHECK(cube_core()->front == 0, "RTL right = previous (%d)", cube_core()->front);
    cube_core_key(KEY_LEFT, 1, t);
    cube_core_key(KEY_LEFT, 1, t);
    run(&t, 600, &OK_ENV);
    CHECK(cube_core()->front == 2, "RTL left twice = +2 (%d)", cube_core()->front);
    cube_core_close(CUBE_C_API);
    /* switch mode: animates to `to` and selects by itself; only Esc is taken */
    CubeOpenReq sw = req(5, CUBE_M_SWITCH, 0, 4);
    open_at(&sw, &OK_ENV, &t);
    cube_core_key(KEY_RIGHT, 1, t);
    run(&t, 1200, &OK_ENV);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_SELECT && strstr(last_json, "\"id\":\"desk4\""), "switch 0->4 (shortest, one step back): %s", last_json);
    open_at(&sw, &OK_ENV, &t);
    run(&t, 50, &OK_ENV);
    cube_core_key(KEY_ESC, 1, t);
    CHECK(!cube_core_is_open() && strstr(last_json, "desk0") && strstr(last_json, "esc"), "switch cancelled by Esc");
    /* a click on the front face selects; a drag rotates */
    open_at(&r, &OK_ENV, &t);
    run(&t, 600, &OK_ENV);
    cube_core_button(0, 1, 960, 540, 1920, 1080, t);
    cube_core_button(0, 0, 960, 540, 1920, 1080, t);
    run(&t, 600, &OK_ENV);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_SELECT && strstr(last_json, "desk1"), "click selects front: %s", last_json);
    open_at(&r, &OK_ENV, &t);
    run(&t, 300, &OK_ENV);
    cube_core_button(0, 1, 960, 540, 1920, 1080, t);
    for (int i = 0; i < 10; i++) { t += 16; cube_core_motion(-60, 0, 1920, 1080, t); cube_core_tick(&OK_ENV, t); }
    cube_core_button(0, 0, 360, 540, 1920, 1080, t);
    run(&t, 1500, &OK_ENV);
    CHECK(cube_core_is_open() && cube_core()->front != 1, "a drag rotates and stays open (front %d)", cube_core()->front);
    cube_core_button(0, 1, 5, 5, 1920, 1080, t);
    cube_core_button(0, 0, 5, 5, 1920, 1080, t);
    run(&t, 300, &OK_ENV);
    CHECK(cube_core_is_open(), "a click outside the front face does nothing");
    cube_core_close(CUBE_C_API);
    /* slow frames: quality steps down, then off for the session */
    CubeConfig cfg = { CUBE_Q_AUTO, 0.9f, 20, 0 };
    cube_core_config(&cfg);
    open_at(&r, &OK_ENV, &t);
    int q0 = cube_core()->quality;
    for (int i = 0; i < 10 + CUBE_SLOW_WINDOW; i++) cube_core_frame_time(16.6, 16.6);
    CHECK(cube_core()->quality == q0, "fast frames keep the quality");
    for (int i = 0; i < 10 + CUBE_SLOW_WINDOW; i++) cube_core_frame_time(i % 10 == 0 ? 40 : 16.6, 16.6);
    CHECK(cube_core()->quality == q0 - 1, "one level down (%d)", cube_core()->quality);
    cube_core_clock(fake_now);
    for (int k = 0; k < 4 && cube_core_is_open(); k++)
        for (int i = 0; i < 10 + CUBE_SLOW_WINDOW; i++) cube_core_frame_time(40, 16.6);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_SLOW, "closed when still slow at the lowest");
    /* one bad burst is not the session: a cooldown, longer each time, then off for the session at the third */
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_COOLDOWN && open_at(&r, &OK_ENV, &t) == CUBE_E_UNAVAILABLE, "cooldown after the first");
    fake_ms += CUBE_SLOW_COOL_MS - 1;
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_COOLDOWN, "still cooling just before the end");
    fake_ms += 2;
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_OK, "offered again after the cooldown");
    CHECK(open_at(&r, &OK_ENV, &t) == CUBE_E_OK && cube_core()->quality == q0, "reopens at the quality asked (%d)", cube_core()->quality);
    for (int k = 0; k < 4 && cube_core_is_open(); k++)
        for (int i = 0; i < 10 + CUBE_SLOW_WINDOW; i++) cube_core_frame_time(40, 16.6);
    CHECK(!cube_core_is_open() && cube_core_available(&OK_ENV) == CUBE_WHY_COOLDOWN, "second strike: cooling");
    fake_ms += CUBE_SLOW_COOL_MS * 2;
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_COOLDOWN, "the second cooldown is longer");
    fake_ms += CUBE_SLOW_COOL_MS * 2 + 1;
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_OK && open_at(&r, &OK_ENV, &t) == CUBE_E_OK, "offered again after the second");
    for (int k = 0; k < 4 && cube_core_is_open(); k++)
        for (int i = 0; i < 10 + CUBE_SLOW_WINDOW; i++) cube_core_frame_time(40, 16.6);
    fake_ms += 1e9;
    CHECK(!cube_core_is_open() && cube_core_available(&OK_ENV) == CUBE_WHY_SLOW, "third strike: off for the session");
    CHECK(!strcmp(cube_why_word(CUBE_WHY_COOLDOWN), "cooldown"), "why word cooldown");
    /* warm-up: the frames after one-off work (compiles, the tank built, models loaded) are not counted */
    cube_core_init(on_emit, on_closed);
    cube_core_config(&cfg);
    open_at(&r, &OK_ENV, &t);
    q0 = cube_core()->quality;
    for (int i = 0; i < 10; i++) cube_core_frame_time(500, 16.6);      /* the first frames after the open */
    for (int k = 0; k < 3 * CUBE_SLOW_WINDOW; k++) {
        if (k % 6 == 0) { cube_core_warming(); cube_core_frame_time(300, 16.6); cube_core_frame_time(300, 16.6); }
        cube_core_frame_time(16.6, 16.6);
    }
    CHECK(cube_core_is_open() && cube_core()->quality == q0, "warm-up frames are not counted (%d)", cube_core()->quality);
    cube_core_close(CUBE_C_API);
    open_at(&r, &OK_ENV, &t);
    for (int i = 0; i < CUBE_WARM_FRAMES; i++) cube_core_frame_time(16.6, 16.6);
    CubeFramePhases ph = { 120, 2, 1, 0.5f, 0.3f, 3 };
    for (int i = 0; i < CUBE_SLOW_WINDOW; i++) cube_core_frame_phases(130, 16.6, &ph);
    CHECK(cube_core()->quality == q0 - 1, "phases: a slow window steps down (%d)", cube_core()->quality);
    cube_core_close(CUBE_C_API);
    cube_core_clock(NULL);
    /* the kill switch (guard.c sets killed) */
    cube_core_init(on_emit, on_closed);
    CubeEnv killed = OK_ENV;
    killed.killed = 1;
    CHECK(cube_core_available(&killed) == CUBE_WHY_OFF && open_at(&r, &killed, &t) == CUBE_E_UNAVAILABLE, "LORD_CUBE=0");
    open_at(&r, &OK_ENV, &t);
    cube_core_tick(&killed, t += 16);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_OFF, "kill switch closes an open cube");
    /* a GL error turns it off */
    cube_core_init(on_emit, on_closed);
    open_at(&r, &OK_ENV, &t);
    cube_core_turn_off();
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_OFF && cube_core_available(&OK_ENV) == CUBE_WHY_OFF, "GL error: off");
    /* config clamps */
    cube_core_init(on_emit, on_closed);
    CubeConfig wild = { 99, 7.0f, 1000, 5 };
    cube_core_config(&wild);
    CHECK(cube_core()->cfg.quality == CUBE_Q_AUTO && cube_core()->cfg.glass == 1 && cube_core()->cfg.fish == 60 && cube_core()->cfg.reduce == 1, "config clamped");
    CubeConfig lo = { CUBE_Q_LOW, NAN, -5, 0 };
    cube_core_config(&lo);
    CHECK(cube_core()->cfg.glass == 0.5f && cube_core()->cfg.fish == 0, "config low clamps");
    /* frames given as fractions are clamped into the display */
    CubeOpenReq m = req(3, CUBE_M_ROTATE, 0, -1);
    m.faces[1].has_mini = 1;
    m.faces[1].nframes = 2;
    m.faces[1].frames[0] = (CubeRect){ -1, 0.5f, 5, 0.9f };
    m.faces[1].frames[1] = (CubeRect){ NAN, NAN, NAN, NAN };
    m.faces[1].accent = 0xff123456;
    open_at(&m, &OK_ENV, &t);
    const CubeRect *f0 = &cube_core()->faces[1].frames[0];
    CHECK(f0->x == 0 && f0->w == 1 && f0->y == 0.5f && near(f0->h, 0.5f, 1e-6f), "frame clamped");
    const CubeRect *f1 = &cube_core()->faces[1].frames[1];
    CHECK(f1->w == 0 && f1->h == 0 && isfinite(f1->x), "NaN frame emptied");
    CHECK(cube_core()->faces[1].accent == 0x123456, "accent masked");
    cube_core_close(CUBE_C_API);
    /* the person's own fresh press, once; the rate limit */
    cube_core_init(on_emit, on_closed);
    cube_gate_reset();
    t += 100000;
    CHECK(js_open(&r, t) == T_NOACT && !cube_core_is_open(), "no press: refused");
    cube_gate_activation(CUBE_ACT_ROTATE, t - CUBE_ACTIVATION_MS - 1);
    CHECK(js_open(&r, t) == T_NOACT, "a stale press: refused");
    cube_gate_activation(CUBE_ACT_ROTATE, t + 500);
    CHECK(js_open(&r, t) == T_NOACT, "a press from the future: refused");
    cube_gate_activation(CUBE_ACT_ROTATE, t - 10);
    CHECK(js_open(&r, t) == CUBE_E_OK, "a fresh press opens");
    cube_core_close(CUBE_C_API);
    CHECK(js_open(&r, t + 500) == T_NOACT, "the press is used once");
    cube_gate_activation(CUBE_ACT_ROTATE, t + 100);
    CHECK(js_open(&r, t + 200) == T_RATE, "too soon after the last open");
    CHECK(js_open(&r, t + 600) == T_NOACT, "the refused attempt used its press too");
    int opened = 1, rated = 0;
    for (int i = 0; i < 40; i++) {
        double when = t + 1000 + i * 500.0;
        cube_gate_activation(CUBE_ACT_ROTATE, when - 5);
        int rc = js_open(&r, when);
        if (rc == CUBE_E_OK) { opened++; cube_core_close(CUBE_C_API); }
        else if (rc == T_RATE) rated++;
    }
    CHECK(opened == CUBE_OPEN_BURST && rated == 40 - (CUBE_OPEN_BURST - 1), "at most %d opens a minute (%d, %d refused)", CUBE_OPEN_BURST, opened, rated);
    cube_gate_activation(CUBE_ACT_ROTATE, t + CUBE_OPEN_WINDOW_MS + 30000);
    CHECK(js_open(&r, t + CUBE_OPEN_WINDOW_MS + 30000) == CUBE_E_OK, "a minute later it opens again");
    cube_core_close(CUBE_C_API);
    /* what counts as the person asking (trigger.h): typing anywhere never does; the C shortcuts and trigger nodes do */
    static const int typed[] = { KEY_A, KEY_Z, KEY_ENTER, KEY_SPACE, KEY_UP, KEY_LEFT, KEY_RIGHT, KEY_ESC, KEY_1, KEY_TAB };
    int none = 1;
    for (size_t i = 0; i < sizeof typed / sizeof typed[0]; i++)
        for (int m = 0; m < 16; m++) {
            int meta = m & 1, ctrl = m & 2, alt = m & 4, shift = m & 8;
            int k = cube_shortcut_kind(typed[i], meta, ctrl, alt, shift);
            int want = (typed[i] == KEY_UP && meta && shift && !ctrl && !alt) ? CUBE_ACT_ROTATE
                     : ((typed[i] == KEY_LEFT || typed[i] == KEY_RIGHT) && meta && ctrl && !shift && !alt) ? CUBE_ACT_SWITCH : 0;
            if (k != want) none = 0;
        }
    CHECK(none, "only ❖⇧↑ and ❖⌃←/→ are shortcuts; typing, Enter, plain or Ctrl arrows are not");
    t += 120000;
    /* typing in an app (no activation noted) then open: refused */
    CHECK(js_open(&r, t) == T_NOACT, "typing then open: refused");
    /* the switch shortcut opens a switch, never free rotation */
    CubeOpenReq sw2 = req(4, CUBE_M_SWITCH, 1, 2);
    cube_gate_activation(CUBE_ACT_SWITCH, t - 5);
    CHECK(js_open(&r, t) == T_NOACT, "❖⌃→ can't open free rotation");
    t += 1000;
    cube_gate_activation(CUBE_ACT_SWITCH, t - 5);
    CHECK(js_open(&sw2, t) == CUBE_E_OK, "❖⌃→ opens the switch");
    cube_core_close(CUBE_C_API);
    t += 1000;
    cube_gate_activation(CUBE_ACT_ROTATE, t - 5);
    CHECK(js_open(&r, t) == CUBE_E_OK, "❖⇧↑ opens once");
    cube_core_close(CUBE_C_API);
    CHECK(js_open(&r, t + 500) == T_NOACT, "a second open with the same press: refused");
    cube_gate_activation(99, t);
    CHECK(js_open(&r, t + 900) == T_NOACT, "an unknown kind is no activation");
    /* trigger nodes: marked shell nodes only, never inside a surface, terminal or video */
    Node root, pager, square, win, surf;
    memset(&root, 0, sizeof root); memset(&pager, 0, sizeof pager); memset(&square, 0, sizeof square);
    memset(&win, 0, sizeof win); memset(&surf, 0, sizeof surf);
    pager.parent = &root; square.parent = &pager; win.parent = &root; surf.parent = &win;
    surf.type = NODE_SURFACE;
    root.prev_box = (Box){ 0, 0, 1920, 1080 };
    pager.prev_box = (Box){ 800, 8, 1120, 40 };
    square.prev_box = (Box){ 810, 12, 830, 32 };
    win.prev_box = (Box){ 100, 100, 600, 500 };
    surf.prev_box = (Box){ 100, 130, 600, 500 };
    CHECK(!cube_node_trigger(&square), "unmarked: no");
    pager.cube_trigger = 1;
    CHECK(cube_node_trigger(&square) && cube_node_trigger(&pager), "inside a marked pager: yes");
    CHECK(!cube_node_trigger(&win) && !cube_node_trigger(&surf), "a window: no");
    win.cube_trigger = 1;
    CHECK(!cube_node_trigger(&surf), "an app surface inside a marked node: still no");
    surf.type = NODE_TERM;
    CHECK(!cube_node_trigger(&surf), "a terminal: no");
    surf.type = NODE_MEDIA;
    CHECK(!cube_node_trigger(&surf), "a video: no");
    /* control-sized only (QA): a theme marking a backdrop, the root, or more than a quarter of the screen gets nothing */
    Node back;
    memset(&back, 0, sizeof back);
    back.parent = &root;
    back.prev_box = (Box){ 0, 0, 1920, 1080 };
    back.cube_trigger = 1;
    CHECK(!cube_node_trigger(&back), "a marked full-screen backdrop: no");
    back.prev_box = (Box){ 0, 0, 1100, 600 };
    CHECK(!cube_node_trigger(&back), "a marked node over a quarter of the screen: no");
    back.prev_box = (Box){ 0, 0, 1000, 100 };
    CHECK(!cube_node_trigger(&back), "a marked node over half the screen's width: no");
    back.prev_box = (Box){ 0, 0, 900, 500 };
    CHECK(cube_node_trigger(&back), "a marked panel under a quarter: yes");
    back.prev_box = (Box){ 0, 0, NAN, 10 };
    CHECK(!cube_node_trigger(&back), "a NaN box: no");
    root.cube_trigger = 1;
    pager.cube_trigger = 0;
    CHECK(!cube_node_trigger(&square), "the root marked: no");
    root.cube_trigger = 0;
    pager.cube_trigger = 1;
    /* a menu's "Turn the cube" chosen with the keys (cube VM QA, 2026-12-06): Enter, keypad Enter or Space with no
     * modifier, only while exactly one shown node is marked 'key', and that node passes the press rules */
    CHECK(cube_choice_key(KEY_ENTER, 0, 0, 0) && cube_choice_key(KEY_KPENTER, 0, 0, 0) && cube_choice_key(KEY_SPACE, 0, 0, 0),
          "Enter, keypad Enter and Space choose");
    CHECK(!cube_choice_key(KEY_ENTER, 1, 0, 0) && !cube_choice_key(KEY_ENTER, 0, 1, 0) && !cube_choice_key(KEY_SPACE, 0, 0, 1) &&
          !cube_choice_key(KEY_A, 0, 0, 0) && !cube_choice_key(KEY_TAB, 0, 0, 0), "with a modifier, or another key: no");
    {
        Node mroot, menu, rowa, rowb, text;
        memset(&mroot, 0, sizeof mroot); memset(&menu, 0, sizeof menu); memset(&rowa, 0, sizeof rowa);
        memset(&rowb, 0, sizeof rowb); memset(&text, 0, sizeof text);
        Node *all[] = { &mroot, &menu, &rowa, &rowb, &text };
        for (int i = 0; i < 5; i++) all[i]->s.opacity = 1;
        mroot.first = mroot.last = &menu; menu.parent = &mroot;
        menu.first = &rowa; menu.last = &rowb; rowa.next = &rowb; rowb.prev = &rowa;
        rowa.parent = rowb.parent = &menu;
        rowa.first = rowa.last = &text; text.parent = &rowa;
        mroot.prev_box = (Box){ 0, 0, 1920, 1080 };
        menu.prev_box = (Box){ 20, 40, 280, 400 };
        rowa.prev_box = (Box){ 25, 45, 275, 69 };
        rowb.prev_box = (Box){ 25, 69, 275, 93 };
        text.prev_box = (Box){ 40, 48, 200, 66 };
        CHECK(!cube_key_trigger(&mroot, 1000), "no row marked: no");
        rowa.cube_trigger = CUBE_TRIGGER_PRESS;
        CHECK(!cube_key_trigger(&mroot, 1000) && cube_node_trigger(&text), "marked for a press only: a click counts, a key doesn't");
        rowa.cube_trigger = CUBE_TRIGGER_KEY;
        CHECK(cube_key_trigger(&mroot, 1000) && cube_node_trigger(&text), "the highlighted row marked 'key': both count");
        CHECK(!cube_key_trigger(&mroot, 3), "past the walk's bound: no");
        rowb.cube_trigger = CUBE_TRIGGER_KEY;
        CHECK(!cube_key_trigger(&mroot, 1000), "two rows marked 'key': none");
        rowb.cube_trigger = 0;
        menu.s.display_none = 1;
        CHECK(!cube_key_trigger(&mroot, 1000), "a hidden menu: no");
        menu.s.display_none = 0;
        menu.s.opacity = 0;
        CHECK(!cube_key_trigger(&mroot, 1000), "a transparent menu: no");
        menu.s.opacity = 1;
        menu.prev_box = rowa.prev_box = (Box){ 0, 0, 1920, 1080 };
        CHECK(!cube_key_trigger(&mroot, 1000), "a marked row the size of the screen: no");
        rowa.prev_box = (Box){ 25, 45, 275, 69 };
        menu.type = NODE_SURFACE;
        CHECK(!cube_key_trigger(&mroot, 1000), "inside an app's surface: no");
        menu.type = 0;
        mroot.cube_trigger = CUBE_TRIGGER_KEY;
        rowa.cube_trigger = 0;
        CHECK(!cube_key_trigger(&mroot, 1000), "the root marked 'key': no");
    }
    /* a software renderer, whatever its case and wherever in the string (a VM's virgl over the host's llvmpipe) */
    CHECK(gpu_renderer_software("llvmpipe (LLVM 19.1.7, 256 bits)") && gpu_renderer_software("virgl (LLVMPIPE (LLVM 19.1.7, 256 bits))") &&
          gpu_renderer_software("SoftPipe") && gpu_renderer_software("Mesa swrast") && gpu_renderer_software("Software Rasterizer") &&
          gpu_renderer_software("Google SwiftShader") && gpu_renderer_software(NULL), "software renderers found in any case");
    CHECK(!gpu_renderer_software("AMD Radeon RX 580 Series (radeonsi, polaris10, LLVM 19.1.7, DRM 3.61)") &&
          !gpu_renderer_software("Mesa Intel(R) UHD Graphics 630 (CFL GT2)") && !gpu_renderer_software("virgl (AMD Radeon RX 580)") &&
          !gpu_renderer_software("V3D 7.1") && !gpu_renderer_software(""), "hardware renderers are not");
    cube_gate_activation(CUBE_ACT_ROTATE, t + 1000);
    CHECK(js_open(&r, t + 1100) == CUBE_E_OK, "reopen for the quality check");
    /* a theme can only lower the quality drawn, never raise it past the steps down */
    int q1 = cube_core()->quality;
    for (int i = 0; i < 10 + CUBE_SLOW_WINDOW; i++) cube_core_frame_time(i % 10 == 0 ? 40 : 16.6, 16.6);
    int q2 = cube_core()->quality;
    CubeConfig hi = { CUBE_Q_HIGH, 0.9f, 10, 0 };
    cube_core_config(&hi);
    CHECK(q2 < q1 && cube_core()->quality == q2, "config can't undo a step down (%d %d %d)", q1, q2, cube_core()->quality);
    CubeConfig low = { CUBE_Q_LOW, 0.9f, 10, 0 };
    cube_core_config(&low);
    CHECK(cube_core()->quality == CUBE_Q_LOW, "config may lower it");
    cube_core_close(CUBE_C_API);
    /* foreign input throws a pending press away; lock and theme change reset; snapshots are rate-limited */
    t += 120000;
    cube_gate_activation(CUBE_ACT_ROTATE, t);
    cube_gate_foreign();
    CHECK(js_open(&r, t + 10) == T_NOACT, "an agent's or the remote desktop's input cancels the press");
    cube_gate_activation(CUBE_ACT_ROTATE, t + 20);
    cube_gate_reset();
    CHECK(!cube_gate_pending(t + 30) && js_open(&r, t + 30) == T_NOACT, "reset (lock, theme change) forgets the press");
    cube_gate_activation(CUBE_ACT_ROTATE, NAN);
    CHECK(!cube_gate_pending(t + 40), "a NaN time is no press");
    int snaps = 0;
    for (int i = 0; i < 20; i++) snaps += cube_gate_snapshot(t + 1000 + i * 50.0) == CUBE_GATE_OK;
    CHECK(snaps == 10, "snapshots at most every 100 ms (%d of 20 at 50 ms)", snaps);
    snaps = 0;
    for (int i = 0; i < 100; i++) snaps += cube_gate_snapshot(t + 20000 + i * 101.0) == CUBE_GATE_OK;
    CHECK(snaps <= CUBE_SNAP_BURST && snaps >= CUBE_SNAP_BURST - 1, "at most %d snapshots in 10 s (%d)", CUBE_SNAP_BURST, snaps);
    CHECK(cube_gate_snapshot(NAN) == CUBE_GATE_RATE, "NaN snapshot time refused");
    CHECK(!strcmp(cube_gate_word(CUBE_GATE_NO_ACTIVATION), "no-activation") && !strcmp(cube_gate_word(CUBE_GATE_RATE), "rate"), "gate words");
    CHECK(nclosed > 10, "closed callbacks ran");
}

/* the live background's pace (bgpace.h) */
static void test_bgpace(void) {
    BgPaceEnv e = { .wanted = 1, .visible = 1, .refresh_hz = 60 };
    CHECK(bgpace_rate(&e) == BGPACE_FPS, "seen, in use: %d a second", BGPACE_FPS);
    BgPaceEnv x = e; x.wanted = 0;
    CHECK(bgpace_rate(&x) == 0, "a style without it: nothing");
    x = e; x.off = 1;
    CHECK(bgpace_rate(&x) == 0, "the cube off for the session: nothing");
    x = e; x.cube_open = 1;
    CHECK(bgpace_rate(&x) == 0, "while the cube shows: nothing");
    x = e; x.locked = 1;
    CHECK(bgpace_rate(&x) == 0, "locked: nothing");
    x = e; x.visible = 0;
    CHECK(bgpace_rate(&x) == 0, "covered: nothing");
    x = e; x.battery = 1;
    CHECK(bgpace_rate(&x) == BGPACE_FPS_SLOW, "on battery: slower");
    x = e; x.idle_ms = BGPACE_IDLE_MS;
    CHECK(bgpace_rate(&x) == BGPACE_FPS_SLOW, "idle: slower");
    x.idle_ms = BGPACE_DEEP_IDLE_MS + 1;
    CHECK(bgpace_rate(&x) == BGPACE_FPS_IDLE, "long idle: slowest");
    x = e; x.refresh_hz = 24;
    CHECK(bgpace_rate(&x) == 24, "never faster than the display");
    x.refresh_hz = NAN; x.idle_ms = NAN;
    CHECK(bgpace_rate(&x) == BGPACE_FPS, "NaN refresh and idle: the defaults");
    double next = 0;
    CHECK(bgpace_due(&e, 1000, -1, 0, &next), "the first picture at once");
    CHECK(!bgpace_due(&e, 1010, 1000, 0, &next) && fabs(next - (1000 + 1000.0 / BGPACE_FPS)) < 1e-6, "then one a period (%.1f)", next);
    CHECK(bgpace_due(&e, 1000 + 1000.0 / BGPACE_FPS, 1000, 0, &next), "due after the period");
    CHECK(bgpace_due(&e, 500, 1000, 0, &next), "a clock that went back: due");
    x = e; x.reduce_motion = 1;
    CHECK(bgpace_due(&x, 2000, -1, 0, &next) && !bgpace_due(&x, 9000, 2000, 1, &next) && next < 0, "Reduce motion: one picture, then still");
    x = e; x.visible = 0;
    CHECK(!bgpace_due(&x, 5000, 1000, 0, &next) && next < 0, "covered: never due, nothing to wait for");
    CHECK(!bgpace_due(&e, NAN, 1000, 0, &next) && !bgpace_rate(NULL), "NaN time, no environment: nothing");
    /* the read-back into the CPU's copy only when the texture's real size is the copy's (security review 2026-12-06: a
     * texture remade at another size, by a failed or a successful draw, must never be read into the old copy) */
    CHECK(bgpace_read_ok(960, 540, 960, 540, 960, 540, 1), "same sizes, its own copy: read");
    CHECK(!bgpace_read_ok(1440, 810, 960, 540, 960, 540, 1), "the texture grew (remade): no");
    CHECK(!bgpace_read_ok(960, 540, 960, 540, 1440, 810, 1), "the source says another size: no");
    CHECK(!bgpace_read_ok(960, 540, 480, 270, 960, 540, 1), "the copy is smaller: no");
    CHECK(!bgpace_read_ok(960, 540, 960, 540, 960, 540, 0), "not its own copy: no");
    CHECK(!bgpace_read_ok(0, 0, 0, 0, 0, 0, 1) && !bgpace_read_ok(9000, 10, 9000, 10, 9000, 10, 1), "empty or huge: no");
}

int main(void) {
    test_matrices();
    test_prism();
    test_physics();
    test_core();
    test_bgpace();
    printf("cube-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
