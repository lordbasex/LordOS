/* input.c — the cube's state machine, input and quality steps (input.h). */
#include "input.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *const why_words[CUBE_WHY_N] = { "", "off", "cpu", "software", "capture", "slow", "display", "prompt",
                                                   "locked", "agent", "cooldown" };
static const char *const close_words[CUBE_C_N] = { "select", "esc", "api", "agent", "prompt", "lock", "capture", "slow",
                                                   "gpu", "display", "watchdog", "off" };
const char *cube_why_word(int w) { return w >= 0 && w < CUBE_WHY_N ? why_words[w] : "off"; }
const char *cube_close_word(int c) { return c >= 0 && c < CUBE_C_N ? close_words[c] : "api"; }

static CubeState S;
static CubeClick on_click;
void cube_core_on_click(CubeClick fn) { on_click = fn; }
static struct {
    int off, slow, lowend;
    CubeEmit emit;
    CubeClosed closed;
    int select_on_settle;       /* switch mode, a digit or Enter: closes with "select" when it rests on its target */
    int press, moved;           /* a button held (drag), and whether it moved past the click slop */
    float press_x, press_y, slop;
    double last_input;
    float slow_ms[CUBE_SLOW_WINDOW];
    CubeFramePhases slow_ph[CUBE_SLOW_WINDOW];
    int nslow, warm;
    int strikes;                /* closes for slow frames this session */
    double cool_until;          /* closed for slow frames: not offered before this (cube_core_clock's ms) */
    int closing;
} C;

static double mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static double (*clock_now)(void) = mono_ms;
void cube_core_clock(double (*now_ms)(void)) { clock_now = now_ms ? now_ms : mono_ms; }


void cube_core_init(CubeEmit emit, CubeClosed closed) {
    memset(&S, 0, sizeof S);
    memset(&C, 0, sizeof C);
    C.emit = emit;
    C.closed = closed;
    S.cfg = (CubeConfig){ CUBE_Q_AUTO, 0.92f, 24, 0 };
}

int cube_id_ok(const char *id) {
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

void cube_core_lowend(int lowend) { C.lowend = lowend != 0; }
const CubeState *cube_core(void) { return &S; }
int cube_core_is_open(void) { return S.open; }

int cube_core_available(const CubeEnv *e) {
    if (e->killed || C.off) return CUBE_WHY_OFF;
    if (C.slow) return CUBE_WHY_SLOW;
    if (C.cool_until > 0 && clock_now() < C.cool_until) return CUBE_WHY_COOLDOWN;
    if (!e->gpu) return CUBE_WHY_CPU;
    if (e->software) return CUBE_WHY_SOFTWARE;
    if (!e->display_ok) return CUBE_WHY_DISPLAY;
    if (e->locked) return CUBE_WHY_LOCKED;
    if (e->capture) return CUBE_WHY_CAPTURE;
    if (e->prompt) return CUBE_WHY_PROMPT;
    if (e->agent) return CUBE_WHY_AGENT;
    return CUBE_WHY_OK;
}

static void emit(const char *type, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void emit(const char *type, const char *fmt, ...) {
    if (!C.emit) return;
    char j[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(j, sizeof j, fmt, ap);
    va_end(ap);
    C.emit(type, j);
}

static int start_quality(void) {
    if (S.cfg.quality != CUBE_Q_AUTO) return S.cfg.quality;
    return C.lowend ? CUBE_Q_MEDIUM : CUBE_Q_HIGH;
}
int cube_core_start_quality(void) { return start_quality(); }

static void clamp_frames(CubeRect *fr, int n) {
    for (int k = 0; k < n; k++) {
        CubeRect *f = &fr[k];
        f->x = !(f->x >= 0) ? 0 : f->x > 1 ? 1 : f->x;     /* (NaN too) */
        f->y = !(f->y >= 0) ? 0 : f->y > 1 ? 1 : f->y;
        f->w = !(f->w > 0) ? 0 : f->w > 1 - f->x ? 1 - f->x : f->w;
        f->h = !(f->h > 0) ? 0 : f->h > 1 - f->y ? 1 - f->y : f->h;
    }
}

int cube_face_frames(const CubeFace *f, int out, const CubeRect **frames) {
    *frames = NULL;
    if (!f || !f->has_mini) return 0;
    for (int o = 0; out >= 0 && o < f->nouts && o < CUBE_MINI_OUTS; o++)
        if (f->outs[o].out == out) { *frames = f->outs[o].frames; return f->outs[o].nframes; }
    *frames = f->frames;
    return f->nframes;
}

int cube_core_open(const CubeOpenReq *r, const CubeEnv *e, float aspect, double now) {
    if (S.open) return CUBE_E_BUSY;
    if (!r || r->n < CUBE_FACES_MIN || r->n > CUBE_FACES_MAX || r->current < 0 || r->current >= r->n ||
        (r->mode != CUBE_M_ROTATE && r->mode != CUBE_M_SWITCH) || (r->mode == CUBE_M_SWITCH && (r->to < 0 || r->to >= r->n)) ||
        (r->mode == CUBE_M_ROTATE && (r->to < -1 || r->to >= r->n)))
        return CUBE_E_ARGS;
    for (int i = 0; i < r->n; i++) {
        if (!cube_id_ok(r->faces[i].id) || r->faces[i].nframes < 0 || r->faces[i].nframes > CUBE_MINI_MAX) return CUBE_E_ARGS;
        const CubeFace *f = &r->faces[i];
        if (f->nouts < 0 || f->nouts > CUBE_MINI_OUTS) return CUBE_E_ARGS;
        for (int o = 0; o < f->nouts; o++) {
            if (f->outs[o].out < 0 || f->outs[o].out >= CUBE_MINI_OUTS || f->outs[o].nframes < 0 || f->outs[o].nframes > CUBE_MINI_MAX)
                return CUBE_E_ARGS;
            for (int k = 0; k < o; k++) if (f->outs[k].out == f->outs[o].out) return CUBE_E_ARGS;
        }
        for (int k = 0; k < i; k++) if (!strcmp(r->faces[k].id, r->faces[i].id)) return CUBE_E_ARGS;
    }
    if (cube_core_available(e) != CUBE_WHY_OK) return CUBE_E_UNAVAILABLE;
    CubePrism pr;
    if (cube_prism(&pr, r->n, aspect)) return CUBE_E_ARGS;
    S.pr = pr;
    S.aspect = aspect;
    S.mode = r->mode;
    S.n = r->n;
    S.current = r->current;
    S.rtl = r->rtl != 0;
    memcpy(S.faces, r->faces, sizeof S.faces);
    for (int i = 0; i < S.n; i++) {             /* the frames clamped into the display */
        CubeFace *fc = &S.faces[i];
        clamp_frames(fc->frames, fc->nframes);
        for (int o = 0; o < fc->nouts; o++) clamp_frames(fc->outs[o].frames, fc->outs[o].nframes);
        fc->accent &= 0xffffff;
    }
    int s = S.rtl ? -1 : 1;
    cube_phys_init(&S.ph, &S.pr, S.current, s, S.cfg.reduce);
    C.select_on_settle = 0;
    if (S.mode == CUBE_M_SWITCH) {
        S.ph.fill = S.ph.fill_to = 0.8f;
        S.ph.rest_pitch = 0.04f;
        cube_phys_goto(&S.ph, &S.pr, r->to, s);
        C.select_on_settle = 1;
    } else if (r->to >= 0) cube_phys_goto(&S.ph, &S.pr, r->to, s);
    S.front = S.current;
    S.quality = start_quality();
    S.open = 1;
    S.opened_ms = S.last_ms = now;
    S.time_s = 0;
    S.dt = 0;
    C.press = C.moved = 0;
    C.last_input = now;
    C.nslow = 0;
    C.warm = CUBE_WARM_FRAMES;
    emit("open", "{\"mode\":\"%s\",\"face\":%d,\"faces\":%d}", S.mode == CUBE_M_SWITCH ? "switch" : "rotate", S.current, S.n);
    return CUBE_E_OK;
}

static void close_now(int why, int face) {
    if (!S.open || C.closing) return;
    C.closing = 1;
    if (face < 0 || face >= S.n || why != CUBE_C_SELECT) face = S.current;
    S.open = 0;
    C.press = 0;
    C.select_on_settle = 0;
    emit("closed", "{\"face\":%d,\"id\":\"%s\",\"why\":\"%s\"}", face, S.faces[face].id, cube_close_word(why));
    if (C.closed) C.closed(why);
    C.closing = 0;
}

void cube_core_close(int why) { close_now(why, S.front); }

int cube_core_config(const CubeConfig *c) {
    CubeConfig n = *c;
    if (n.quality < CUBE_Q_LOW || n.quality > CUBE_Q_AUTO) n.quality = CUBE_Q_AUTO;
    if (!(n.glass >= 0.5f)) n.glass = 0.5f;
    if (n.glass > 1) n.glass = 1;
    if (n.fish < 0) n.fish = 0;
    if (n.fish > 60) n.fish = 60;
    n.reduce = n.reduce != 0;
    S.cfg = n;
    if (S.open && n.quality != CUBE_Q_AUTO && n.quality < S.quality) S.quality = n.quality;   /* only ever down */
    return 0;
}

void cube_core_turn_off(void) {
    C.off = 1;
    close_now(CUBE_C_OFF, -1);
}

void cube_core_warming(void) {
    if (S.open && C.warm < 2) C.warm = 2;   /* this frame's interval and the next (the other displays' part of it) */
}

/* the window's frames, the mean of each phase and the slowest frame's, for the log line */
static void phases_line(char *b, size_t n) {
    CubeFramePhases sum = { 0 };
    int slow = 0, outs = 0;
    for (int i = 0; i < CUBE_SLOW_WINDOW; i++) {
        const CubeFramePhases *p = &C.slow_ph[i];
        sum.paint += p->paint; sum.layout += p->layout; sum.cube += p->cube; sum.upload += p->upload; sum.swap += p->swap;
        if (p->outs > outs) outs = p->outs;
        if (C.slow_ms[i] > C.slow_ms[slow]) slow = i;
    }
    if (!outs) { snprintf(b, n, "no breakdown"); return; }
    const CubeFramePhases *w = &C.slow_ph[slow];
    float k = 1.0f / CUBE_SLOW_WINDOW;
    float mean = 0;
    for (int i = 0; i < CUBE_SLOW_WINDOW; i++) mean += C.slow_ms[i] * k;
    float wo = C.slow_ms[slow] - (w->paint + w->layout + w->cube + w->upload + w->swap);
    float mo = mean - (sum.paint + sum.layout + sum.cube + sum.upload + sum.swap) * k;
    snprintf(b, n, "per frame, mean / slowest (%.1f ms): UI paint %.1f / %.1f, layout and JS %.1f / %.1f, cube draw %.1f / %.1f, "
             "UI upload %.1f / %.1f, swap and flip %.1f / %.1f, the rest (waits, other work) %.1f / %.1f ms; %d display%s",
             C.slow_ms[slow], sum.paint * k, w->paint, sum.layout * k, w->layout, sum.cube * k, w->cube, sum.upload * k, w->upload,
             sum.swap * k, w->swap, mo > 0 ? mo : 0, wo > 0 ? wo : 0, outs, outs == 1 ? "" : "s");
}

void cube_core_frame_phases(double interval, double period, const CubeFramePhases *ph) {
    if (!S.open || !(period > 0) || !(interval >= 0) || !isfinite(interval)) return;
    if (C.warm > 0) { C.warm--; return; }
    C.slow_ph[C.nslow] = ph ? *ph : (CubeFramePhases){ 0 };
    C.slow_ms[C.nslow++] = (float)interval;
    if (C.nslow < CUBE_SLOW_WINDOW) return;
    C.nslow = 0;
    /* p95 of 30: the second slowest */
    float a = 0, b = 0;
    for (int i = 0; i < CUBE_SLOW_WINDOW; i++) {
        float v = C.slow_ms[i];
        if (v > a) { b = a; a = v; } else if (v > b) b = v;
    }
    if (b <= 1.2 * period) return;
    char line[400];
    phases_line(line, sizeof line);
    if (S.quality > CUBE_Q_LOW) {
        S.quality--;
        C.warm = CUBE_WARM_FRAMES;
        fprintf(stderr, "cube: frames slow (p95 %.1f ms of %.1f): quality %d; %s\n", b, period, S.quality, line);
        return;
    }
    /* still slow at the lowest: closed, and not offered again for a while (longer each time); the last strike is the
     * session's. A burst of slow frames (a heavy app starting, the first frames of a new context) no longer costs the
     * cube for the rest of the session. */
    C.strikes++;
    if (C.strikes >= CUBE_SLOW_STRIKES) {
        fprintf(stderr, "cube: still slow at the lowest quality (p95 %.1f ms of %.1f), %d times: off for this session; %s\n",
                b, period, C.strikes, line);
        C.slow = 1;
    } else {
        double cool = CUBE_SLOW_COOL_MS;
        for (int i = 1; i < C.strikes; i++) cool *= 4;
        C.cool_until = clock_now() + cool;
        fprintf(stderr, "cube: still slow at the lowest quality (p95 %.1f ms of %.1f): closed, offered again in %.0f s; %s\n",
                b, period, cool / 1000, line);
    }
    close_now(CUBE_C_SLOW, -1);
}

void cube_core_frame_time(double interval, double period) { cube_core_frame_phases(interval, period, NULL); }

static int guard_reason(const CubeEnv *e) {
    if (e->killed || C.off) return CUBE_C_OFF;
    if (!e->gpu || e->software) return CUBE_C_GPU;
    if (!e->display_ok) return CUBE_C_DISPLAY;
    if (e->locked) return CUBE_C_LOCK;
    if (e->capture) return CUBE_C_CAPTURE;
    if (e->prompt) return CUBE_C_PROMPT;
    if (e->agent) return CUBE_C_AGENT;
    return -1;
}

int cube_core_tick(const CubeEnv *e, double now) {
    if (!S.open) return 0;
    int g = guard_reason(e);
    if (g >= 0) { close_now(g, -1); return 0; }
    if (now - C.last_input > CUBE_WATCHDOG_MS && S.mode == CUBE_M_ROTATE) { close_now(CUBE_C_WATCHDOG, -1); return 0; }
    double dt = (now - S.last_ms) / 1000.0;
    if (dt < 0) dt = 0;
    if (dt > 0.1) dt = 0.1;
    S.dt = (float)dt;
    S.last_ms = now;
    S.time_s = (now - S.opened_ms) / 1000.0;
    int s = S.rtl ? -1 : 1;
    cube_phys_step(&S.ph, &S.pr, s, S.dt);
    int f = cube_front_face(&S.pr, S.ph.yaw, s);
    if (f != S.front) {
        S.front = f;
        emit("face", "{\"face\":%d,\"id\":\"%s\"}", f, S.faces[f].id);
    }
    if (C.select_on_settle && cube_phys_settled(&S.ph)) { close_now(CUBE_C_SELECT, S.ph.target); return 0; }
    /* switch mode is an animation: it ends within a second whatever happens */
    if (S.mode == CUBE_M_SWITCH && now - S.opened_ms > 1500) { close_now(CUBE_C_SELECT, S.ph.target >= 0 ? S.ph.target : S.front); return 0; }
    return 1;
}

static void select_face(int face) {
    if (face < 0 || face >= S.n) return;
    int s = S.rtl ? -1 : 1;
    cube_phys_goto(&S.ph, &S.pr, face, s);
    C.select_on_settle = 1;
}

int cube_core_key(int code, int value, double now) {
    if (!S.open) return 0;
    C.last_input = now;
    if (value == 0) return 1;                       /* releases are taken and ignored */
    if (code == KEY_ESC) { if (value == 1) close_now(CUBE_C_ESC, -1); return 1; }
    if (S.mode == CUBE_M_SWITCH) return 1;          /* the switch's short animation: only Esc */
    int s = S.rtl ? -1 : 1, base = S.ph.target >= 0 ? S.ph.target : S.front;
    switch (code) {
    case KEY_LEFT:
    case KEY_RIGHT: {
        /* right brings the next face (left to right); mirrored right to left, where the next desktop comes from the left */
        int next = (code == KEY_RIGHT) == (s > 0);
        int f = (base + (next ? 1 : S.n - 1)) % S.n;
        C.select_on_settle = 0;
        cube_phys_goto(&S.ph, &S.pr, f, s);
        break;
    }
    case KEY_UP: S.ph.rest_pitch = fminf(S.ph.rest_pitch + 0.15f, CUBE_PITCH_MAX); break;
    case KEY_DOWN: S.ph.rest_pitch = fmaxf(S.ph.rest_pitch - 0.15f, -CUBE_PITCH_MAX); break;
    case KEY_ENTER:
    case KEY_KPENTER:
    case KEY_SPACE:
        if (value == 1) select_face(base);
        break;
    default:
        if (value == 1 && code >= KEY_1 && code <= KEY_9 && code - KEY_1 < S.n) select_face(code - KEY_1);
        break;
    }
    return 1;
}

int cube_core_button(int button, int down, float x, float y, int w, int h, double now) {
    if (S.open && (!isfinite(x) || !isfinite(y) || !isfinite(now))) return 1;   /* taken, but a non-finite number never moves the cube */
    if (!S.open) return 0;
    C.last_input = now;
    if (button != 0 || S.mode == CUBE_M_SWITCH) return 1;
    int s = S.rtl ? -1 : 1;
    if (down) {
        C.press = 1;
        C.moved = 0;
        C.press_x = x;
        C.press_y = y;
        C.slop = 6;
        return 1;
    }
    if (!C.press) return 1;
    C.press = 0;
    if (!C.moved && w > 0 && h > 0) {
        /* a click: on the front face it chooses that desktop */
        float view[16], proj[16], vp[16], eye[3], c[4][3], rot[16], m[16];
        cube_core_camera((float)w / (float)h, view, proj, vp, eye);
        m4_rot_y(rot, S.ph.yaw);
        float pit[16];
        m4_rot_x(pit, S.ph.pitch);
        m4_mul(m, pit, rot);
        cube_face_corners(&S.pr, S.front, s, c);
        for (int i = 0; i < 4; i++) {
            float o[4];
            m4_point(m, c[i], o);
            c[i][0] = o[0]; c[i][1] = o[1]; c[i][2] = o[2];
        }
        if (cube_hit_quad(vp, (const float(*)[3])c, x, y, w, h)) select_face(S.front);
        else {
            /* elsewhere in the tank: food on the water, a tap on the glass (the person's own click only) */
            float o[3], d[3], p[3];
            int k = cube_core_click_kind(x, y, w, h, o, d, p);
            if (k && on_click) on_click(k, o, d, p);
            cube_phys_release(&S.ph, &S.pr, s);
        }
        return 1;
    }
    cube_phys_release(&S.ph, &S.pr, s);
    return 1;
}

int cube_core_motion(float dx, float dy, int w, int h, double now) {
    if (S.open && (!isfinite(dx) || !isfinite(dy) || !isfinite(now))) return 1;   /* taken, but a non-finite number never moves the cube */
    if (!S.open) return 0;
    C.last_input = now;
    if (!C.press || w <= 0 || h <= 0 || S.mode == CUBE_M_SWITCH) return 1;
    C.press_x += dx;                                /* (the distance travelled since the press) */
    C.press_y += dy;
    if (!C.moved && fabsf(dx) + fabsf(dy) < C.slop) { C.slop -= fabsf(dx) + fabsf(dy); return 1; }
    C.moved = 1;
    C.select_on_settle = 0;
    /* half the display's width turns one face; up and down tilt */
    float dyaw = dx / ((float)w * 0.5f) * S.pr.step, dpitch = dy / (float)h * 1.4f;
    double dt = (now - S.last_ms) / 1000.0;
    cube_phys_drag(&S.ph, dyaw, dpitch, (float)(dt > 0.002 ? dt : 0.008));
    return 1;
}

int cube_core_wheel(float steps, double now) {
    if (S.open && (!isfinite(steps) || !isfinite(now))) return 1;   /* taken, but a non-finite number never moves the cube */
    if (!S.open) return 0;
    C.last_input = now;
    S.ph.fill_to -= steps * 0.04f;
    if (S.ph.fill_to < 0.35f) S.ph.fill_to = 0.35f;
    if (S.ph.fill_to > 0.9f) S.ph.fill_to = 0.9f;
    return 1;
}

int cube_core_swipe(int phase, float dx, float dy, int w, int h, double now) {
    if (S.open && (!isfinite(dx) || !isfinite(dy) || !isfinite(now))) return 1;   /* taken, but a non-finite number never moves the cube */
    if (!S.open) return 0;
    C.last_input = now;
    if (S.mode == CUBE_M_SWITCH || w <= 0 || h <= 0) return 1;
    int s = S.rtl ? -1 : 1;
    if (phase == 2) { cube_phys_release(&S.ph, &S.pr, s); return 1; }
    if (phase == 1) {
        C.select_on_settle = 0;
        double dt = (now - S.last_ms) / 1000.0;
        cube_phys_drag(&S.ph, dx / ((float)w * 0.5f) * S.pr.step, dy / (float)h * 1.4f, (float)(dt > 0.002 ? dt : 0.008));
    }
    return 1;
}

int cube_core_foreign_input(void) {
    if (!S.open) return 0;
    close_now(CUBE_C_AGENT, -1);
    return 1;
}

void cube_core_camera(float aspect, float view[16], float proj[16], float vp[16], float eye[3]) {
    const float fovy = 0.70f;                       /* 40 degrees */
    CubePrism pr = S.pr;
    if (pr.n < CUBE_FACES_MIN) cube_prism(&pr, 4, aspect > 0 ? aspect : 1.78f);
    float d = cube_camera_dist(&pr, fovy, aspect, S.ph.fill > 0 ? S.ph.fill : 0.62f);
    eye[0] = 0;
    eye[1] = 0;
    eye[2] = d;
    const float c[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 };
    m4_lookat(view, eye, c, up);
    m4_perspective(proj, fovy, aspect, 0.05f, d + pr.circ * 4 + 4);
    m4_mul(vp, proj, view);
}

/* The display point (x, y) as a ray in the prism's own coordinates, then what it meets first inside the prism: the
 * water surface (the top cap, y = half_h, inside the n-gon) or a face's glass. The front face is the caller's (a click
 * there chooses the desktop). */
int cube_core_click_kind(float x, float y, int w, int h, float o[3], float d[3], float p[3]) {
    if (!S.open || w <= 0 || h <= 0 || !isfinite(x) || !isfinite(y)) return 0;
    float view[16], proj[16], vp[16], eye[3], rot[16], pit[16], m[16], mvp[16], inv[16];
    cube_core_camera((float)w / (float)h, view, proj, vp, eye);
    m4_rot_y(rot, S.ph.yaw);
    m4_rot_x(pit, S.ph.pitch);
    m4_mul(m, pit, rot);
    m4_mul(mvp, vp, m);
    if (m4_invert(inv, mvp)) return 0;
    float nx = 2.0f * x / (float)w - 1.0f, ny = 1.0f - 2.0f * y / (float)h;
    float a[4], b[4];
    const float pn[3] = { nx, ny, -1 }, pf[3] = { nx, ny, 1 };
    m4_point(inv, pn, a);
    m4_point(inv, pf, b);
    if (fabsf(a[3]) < 1e-9f || fabsf(b[3]) < 1e-9f) return 0;
    float len = 0;
    for (int i = 0; i < 3; i++) { o[i] = a[i] / a[3]; d[i] = b[i] / b[3] - o[i]; len += d[i] * d[i]; }
    len = sqrtf(len);
    if (!(len > 1e-9f)) return 0;
    for (int i = 0; i < 3; i++) d[i] /= len;
    int s = S.rtl ? -1 : 1, best = 0;
    float bt = 1e30f;
    /* the water surface */
    if (fabsf(d[1]) > 1e-6f) {
        float t = (S.pr.half_h - o[1]) / d[1];
        float q[3] = { o[0] + d[0] * t, o[1] + d[1] * t, o[2] + d[2] * t };
        int in = t > 0;
        for (int i = 0; in && i < S.pr.n; i++) {
            float nrm[3];
            cube_face_normal(&S.pr, i, s, nrm);
            if (q[0] * nrm[0] + q[2] * nrm[2] > S.pr.apothem + 1e-4f) in = 0;
            /* a card (2 faces) is bounded by its faces' width too */
            if (S.pr.n == 2 && fabsf(-q[0] * nrm[2] + q[2] * nrm[0]) > S.pr.half_w + 1e-4f) in = 0;
        }
        if (in && t < bt) { bt = t; best = CUBE_CLICK_WATER; }
    }
    /* each face but the front one */
    for (int i = 0; i < S.pr.n; i++) {
        if (i == S.front) continue;
        float nrm[3];
        cube_face_normal(&S.pr, i, s, nrm);
        float dn = d[0] * nrm[0] + d[1] * nrm[1] + d[2] * nrm[2];
        if (fabsf(dn) < 1e-6f) continue;
        float t = (S.pr.apothem - (o[0] * nrm[0] + o[1] * nrm[1] + o[2] * nrm[2])) / dn;
        if (!(t > 0) || t >= bt) continue;
        float q[3] = { o[0] + d[0] * t, o[1] + d[1] * t, o[2] + d[2] * t };
        if (fabsf(q[1]) > S.pr.half_h) continue;
        if (fabsf(-q[0] * nrm[2] + q[2] * nrm[0]) > S.pr.half_w + 1e-4f) continue;   /* beyond the face's own width */
        int in = 1;
        for (int k = 0; in && k < S.pr.n; k++) {
            if (k == i) continue;
            float nk[3];
            cube_face_normal(&S.pr, k, s, nk);
            if (q[0] * nk[0] + q[2] * nk[2] > S.pr.apothem + 1e-4f) in = 0;
        }
        if (in) { bt = t; best = CUBE_CLICK_GLASS; p[0] = q[0]; p[1] = q[1]; p[2] = q[2]; }
    }
    return best;
}
