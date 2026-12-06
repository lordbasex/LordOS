/* js_cube.c — lord.cube (docs/CUBE.md; contract /var/tmp/lordos-cube/api.md section 2).
 *
 *   lord.cube.available()          { ok, why }        why: '' | off cpu software capture slow display prompt locked agent
 *   lord.cube.open(opts)           '' | 'bad-args' | 'busy' | 'unavailable:<why>' | 'refused' | 'no-activation' | 'rate'
 *   lord.cube.close()              true if it was open (closes back to the desktop it was opened from)
 *   lord.cube.state()              { open, mode, face, faces, quality, why }
 *   lord.cube.snapshot(id)         true when a snapshot of what each GPU display shows now was kept for desktop id
 *   lord.cube.forget(id)           its snapshots freed ('*': all)
 *   lord.cube.background(o)        media id of a display's live background (the aquarium; media/cubebg.h), 0 none
 *   lord.cube.config(o)            '' | 'bad-args' | 'refused' (a community theme's code on the stack)   { quality: auto|low|medium|high, glass: 0.5..1, fish: 0..60, reduceMotion }
 *   events: __lordCube(type, data) 'open' | 'face' | 'closed' (js.c js_cube_event)
 *
 * Closed values only: ids of [A-Za-z0-9._:-]{1,64}, at most 9 faces and 32 frames a face (and a display), at most 4
 * displays' own miniatures a face named by connector, numbers clamped. No call
 * takes pixels, shaders, meshes, paths or URLs, and none returns a snapshot or any other pixel. Official and community
 * themes alike (maintainer, 2026-12-06): the engine's guards are the protection. open needs the person's own fresh
 * press, checked in C (gate.h, cube_gate_open) and rate-limited; anything an AI agent's input started is refused; an
 * isolated app has no lord.cube. No call changes a guard, the kill switch or the quality steps. */
#include "js_cube.h"
#include "js.h"
#include "js_theme.h"
#include "../cube/gate.h"
#include "../cube/guard.h"
#include "../cube/input.h"
#include "../cube/snap.h"
#include "../gpu/gpu.h"
#include "../hands/hands.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static JsCubeHost host;
static void snap_free(void *t) { gpu_tex_free(t); }
static double mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}
void js_cube_host(const JsCubeHost *h) { if (h) host = *h; }

/* never anything an AI agent's input started (the person's fresh press is checked again in C: cube_core_open) */
static int refused(JSContext *c) {
    (void)c;
    return js_run_origin() == HANDS_ORIGIN_AGENT || hands_injecting();
}

static int get_str(JSContext *c, JSValueConst o, const char *k, char *out, size_t n) {
    JSValue v = JS_GetPropertyStr(c, o, k);
    int r = -1;
    if (JS_IsString(v)) {
        size_t len = 0;
        const char *s = JS_ToCStringLen(c, &len, v);
        if (s && len < n && strlen(s) == len) { memcpy(out, s, len + 1); r = 0; }
        if (s) JS_FreeCString(c, s);
    } else if (JS_IsUndefined(v)) r = 1;
    JS_FreeValue(c, v);
    return r;
}
/* an integer property: 0 ok, 1 absent, -1 not an integer in [lo, hi] */
static int get_int(JSContext *c, JSValueConst o, const char *k, int lo, int hi, int *out) {
    JSValue v = JS_GetPropertyStr(c, o, k);
    int r = 1;
    if (!JS_IsUndefined(v)) {
        double d;
        r = -1;
        if (JS_IsNumber(v) && !JS_ToFloat64(c, &d, v) && isfinite(d) && d == floor(d) && d >= lo && d <= hi) { *out = (int)d; r = 0; }
    }
    JS_FreeValue(c, v);
    return r;
}
static int get_num(JSContext *c, JSValueConst o, const char *k, double *out) {
    JSValue v = JS_GetPropertyStr(c, o, k);
    int r = 1;
    if (!JS_IsUndefined(v)) {
        r = -1;
        if (JS_IsNumber(v) && !JS_ToFloat64(c, out, v) && isfinite(*out)) r = 0;
    }
    JS_FreeValue(c, v);
    return r;
}
static int array_len(JSContext *c, JSValueConst a, int max) {
    if (!JS_IsArray(c, a)) return -1;
    JSValue l = JS_GetPropertyStr(c, a, "length");
    double d = -1;
    if (!JS_IsNumber(l) || JS_ToFloat64(c, &d, l)) d = -1;
    JS_FreeValue(c, l);
    return d >= 0 && d <= max && d == floor(d) ? (int)d : -1;
}

static int parse_hex(const char *s, uint32_t *rgb) {
    if (strlen(s) != 7 || s[0] != '#') return -1;
    uint32_t v = 0;
    for (int i = 1; i < 7; i++) {
        char ch = s[i];
        int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v << 4 | (uint32_t)d;
    }
    *rgb = v;
    return 0;
}

/* [[x,y,w,h]...] (at most CUBE_MINI_MAX, finite numbers; clamped later by cube_core_open); absent: none */
static int parse_frames(JSContext *c, JSValueConst fr, CubeRect *out, int *nout) {
    *nout = 0;
    int n = JS_IsUndefined(fr) ? 0 : array_len(c, fr, CUBE_MINI_MAX), r = n < 0 ? -1 : 0;
    for (int i = 0; r == 0 && i < n; i++) {
        JSValue q = JS_GetPropertyUint32(c, fr, (uint32_t)i);
        double v[4];
        if (array_len(c, q, 4) != 4) r = -1;
        for (int k = 0; r == 0 && k < 4; k++) {
            JSValue e = JS_GetPropertyUint32(c, q, (uint32_t)k);
            if (!JS_IsNumber(e) || JS_ToFloat64(c, &v[k], e) || !isfinite(v[k])) r = -1;
            JS_FreeValue(c, e);
        }
        if (r == 0) out[(*nout)++] = (CubeRect){ (float)v[0], (float)v[1], (float)v[2], (float)v[3] };
        JS_FreeValue(c, q);
    }
    return r;
}

/* a display's connector name as lord.screen.displays gives it ("DP-1", "HDMI-A-1", "LORD-1") */
static int connector_ok(const char *s) {
    size_t n = strlen(s);
    if (n < 1 || n > 31) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-' || s[i] == '_' || s[i] == '.'))
            return 0;
    return 1;
}

/* mini.displays: [{ connector, frames }] at most CUBE_MINI_OUTS, each connector once; one lord-server doesn't drive now
 * is skipped (the display went away), a malformed entry refuses the open */
static int parse_displays(JSContext *c, JSValueConst ds, CubeFace *out) {
    if (JS_IsUndefined(ds)) return 0;
    int n = array_len(c, ds, CUBE_MINI_OUTS), r = n < 0 ? -1 : 0;
    char seen[CUBE_MINI_OUTS][32];
    for (int i = 0; r == 0 && i < n; i++) {
        JSValue d = JS_GetPropertyUint32(c, ds, (uint32_t)i);
        char conn[32];
        if (!JS_IsObject(d) || get_str(c, d, "connector", conn, sizeof conn) != 0 || !connector_ok(conn)) r = -1;
        for (int k = 0; r == 0 && k < i; k++) if (!strcmp(seen[k], conn)) r = -1;
        if (r == 0) {
            snprintf(seen[i], sizeof seen[i], "%s", conn);
            CubeMiniOut mo;
            memset(&mo, 0, sizeof mo);
            JSValue fr = JS_GetPropertyStr(c, d, "frames");
            r = parse_frames(c, fr, mo.frames, &mo.nframes);
            JS_FreeValue(c, fr);
            mo.out = host.out_of ? host.out_of(conn) : -1;
            if (r == 0 && mo.out >= 0 && mo.out < CUBE_MINI_OUTS && out->nouts < CUBE_MINI_OUTS) out->outs[out->nouts++] = mo;
        }
        JS_FreeValue(c, d);
    }
    return r;
}

/* one face: { id, mini?: { frames: [[x,y,w,h]...], displays?: [{ connector, frames }], accent?: '#rrggbb' } } */
static int parse_face(JSContext *c, JSValueConst f, CubeFace *out) {
    memset(out, 0, sizeof *out);
    if (!JS_IsObject(f) || get_str(c, f, "id", out->id, sizeof out->id) != 0 || !cube_id_ok(out->id)) return -1;
    JSValue m = JS_GetPropertyStr(c, f, "mini");
    int r = 0;
    if (JS_IsObject(m)) {
        out->has_mini = 1;
        char acc[16];
        int a = get_str(c, m, "accent", acc, sizeof acc);
        if (a < 0 || (a == 0 && parse_hex(acc, &out->accent))) r = -1;
        JSValue fr = JS_GetPropertyStr(c, m, "frames");
        if (r == 0 && parse_frames(c, fr, out->frames, &out->nframes)) r = -1;
        JS_FreeValue(c, fr);
        JSValue ds = JS_GetPropertyStr(c, m, "displays");
        if (r == 0 && parse_displays(c, ds, out)) r = -1;
        JS_FreeValue(c, ds);
    } else if (!JS_IsUndefined(m)) r = -1;
    JS_FreeValue(c, m);
    return r;
}

static int parse_open(JSContext *c, JSValueConst o, CubeOpenReq *r) {
    memset(r, 0, sizeof *r);
    r->to = -1;
    if (!JS_IsObject(o)) return -1;
    char mode[16], dir[8];
    if (get_str(c, o, "mode", mode, sizeof mode) != 0) return -1;
    if (!strcmp(mode, "rotate")) r->mode = CUBE_M_ROTATE;
    else if (!strcmp(mode, "switch")) r->mode = CUBE_M_SWITCH;
    else return -1;
    int d = get_str(c, o, "dir", dir, sizeof dir);
    if (d < 0 || (d == 0 && strcmp(dir, "ltr") && strcmp(dir, "rtl"))) return -1;
    r->rtl = d == 0 && !strcmp(dir, "rtl");
    JSValue fs = JS_GetPropertyStr(c, o, "faces");
    int n = array_len(c, fs, CUBE_FACES_MAX), bad = n < CUBE_FACES_MIN;
    for (int i = 0; !bad && i < n; i++) {
        JSValue f = JS_GetPropertyUint32(c, fs, (uint32_t)i);
        bad = parse_face(c, f, &r->faces[i]) != 0;
        JS_FreeValue(c, f);
    }
    JS_FreeValue(c, fs);
    if (bad) return -1;
    r->n = n;
    if (get_int(c, o, "current", 0, n - 1, &r->current) != 0) return -1;
    int t = get_int(c, o, "to", 0, n - 1, &r->to);
    if (t < 0 || (t == 1 && r->mode == CUBE_M_SWITCH)) return -1;
    if (t == 1) r->to = -1;
    return 0;
}

/* The SDK asks only while the running style supports the cube and the person chose it (sdk/cube.js cubeOn): the cube
 * may open soon, so lord-server compiles its programs and reads its models between frames from now on, and the first
 * open doesn't stop the screen for seconds (cube VM QA, 2026-12-06: 3.4 s, the watchdog fired). Nothing else follows
 * from it: no pixel, no guard, no open. */
static void warm(void) { if (host.warm) host.warm(); }

static JSValue f_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    warm();
    CubeEnv e;
    cube_guard_env(&e);
    int why = cube_core_available(&e);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ok", JS_NewBool(c, why == CUBE_WHY_OK));
    JS_SetPropertyStr(c, o, "why", JS_NewString(c, cube_why_word(why)));
    return o;
}

static JSValue f_open(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (refused(c)) return JS_NewString(c, "refused");
    CubeOpenReq r;
    warm();
    if (argc < 1 || parse_open(c, argv[0], &r)) return JS_NewString(c, "bad-args");
    /* the person's own cube shortcut or trigger press, once, and the rate limit (gate.h), before anything else opens */
    int g = cube_gate_open(mono_ms(), r.mode == CUBE_M_SWITCH);
    if (g != CUBE_GATE_OK) return JS_NewString(c, cube_gate_word(g));
    CubeEnv e;
    cube_guard_env(&e);
    float aspect = host.aspect ? host.aspect() : 0;
    if (!(aspect > 0)) e.gpu = 0;
    int rc = cube_core_open(&r, &e, aspect > 0 ? aspect : 1.78f, mono_ms());
    if (rc == CUBE_E_BUSY) return JS_NewString(c, "busy");
    if (rc == CUBE_E_ARGS) return JS_NewString(c, "bad-args");
    if (rc == CUBE_E_UNAVAILABLE) {
        char w[48];
        snprintf(w, sizeof w, "unavailable:%s", cube_why_word(cube_core_available(&e)));
        return JS_NewString(c, w);
    }
    if (host.opened) host.opened();
    return JS_NewString(c, "");
}

/* lord.cube.background({ connector, faces? }) → the media id of that display's live background (draw it with
 * a <MediaView media={id}>), 0 when there is none (no GPU composition: the style shows its still picture);
 * lord.cube.background(null) closes them all. The aquarium only: nothing here takes pixels, shaders or paths, and the
 * picture holds no desktop. */
static JSValue f_background(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (!host.background) return JS_NewInt32(c, 0);
    if (argc < 1 || JS_IsNull(argv[0]) || JS_IsUndefined(argv[0])) { host.background(0, NULL, 0); return JS_NewInt32(c, 0); }
    if (!JS_IsObject(argv[0])) return JS_NewInt32(c, 0);
    char conn[32];
    int faces = 4;
    if (get_str(c, argv[0], "connector", conn, sizeof conn) != 0 || !connector_ok(conn)) return JS_NewInt32(c, 0);
    if (get_int(c, argv[0], "faces", 1, CUBE_FACES_MAX, &faces) < 0) return JS_NewInt32(c, 0);
    warm();                                 /* its programs and models: prepared between frames */
    return JS_NewInt32(c, host.background(1, conn, faces));
}

static JSValue f_close(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int was = cube_core_is_open();
    cube_core_close(CUBE_C_API);         /* closing is never refused: it only gives the screen back */
    return JS_NewBool(c, was);
}

static JSValue f_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    const CubeState *s = cube_core();
    static const char *const q[] = { "low", "medium", "high" };
    CubeEnv e;
    cube_guard_env(&e);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "open", JS_NewBool(c, s->open));
    JS_SetPropertyStr(c, o, "mode", JS_NewString(c, s->mode == CUBE_M_SWITCH ? "switch" : "rotate"));
    JS_SetPropertyStr(c, o, "face", JS_NewInt32(c, s->open ? s->front : -1));
    JS_SetPropertyStr(c, o, "faces", JS_NewInt32(c, s->open ? s->n : 0));
    JS_SetPropertyStr(c, o, "quality", JS_NewString(c, q[s->quality >= 0 && s->quality <= 2 ? s->quality : 1]));
    JS_SetPropertyStr(c, o, "why", JS_NewString(c, cube_why_word(cube_core_available(&e))));
    return o;
}

static JSValue f_snapshot(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsString(argv[0])) return JS_FALSE;
    const char *id = JS_ToCString(c, argv[0]);
    int ok = id && cube_id_ok(id) && cube_gate_snapshot(mono_ms()) == CUBE_GATE_OK && cube_snap_take(id);
    if (id) JS_FreeCString(c, id);
    return JS_NewBool(c, ok);
}

static JSValue f_forget(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsString(argv[0])) return JS_UNDEFINED;
    const char *id = JS_ToCString(c, argv[0]);
    if (id && !strcmp(id, "*")) cube_snap_free_all();
    else if (id && cube_id_ok(id)) cube_snap_forget(id, snap_free);
    if (id) JS_FreeCString(c, id);
    return JS_UNDEFINED;
}

static JSValue f_config(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    warm();
    /* the person's settings, pushed by LordOS's own SDK: never a community theme's code (its realm on the stack) */
    if (jst_on_stack(c)) return JS_NewString(c, "refused");
    if (argc < 1 || !JS_IsObject(argv[0])) return JS_NewString(c, "bad-args");
    CubeConfig cfg = cube_core()->cfg;
    char q[16];
    int r = get_str(c, argv[0], "quality", q, sizeof q);
    if (r < 0) return JS_NewString(c, "bad-args");
    if (r == 0) {
        if (!strcmp(q, "auto")) cfg.quality = CUBE_Q_AUTO;
        else if (!strcmp(q, "low")) cfg.quality = CUBE_Q_LOW;
        else if (!strcmp(q, "medium")) cfg.quality = CUBE_Q_MEDIUM;
        else if (!strcmp(q, "high")) cfg.quality = CUBE_Q_HIGH;
        else return JS_NewString(c, "bad-args");
    }
    double g;
    r = get_num(c, argv[0], "glass", &g);
    if (r < 0) return JS_NewString(c, "bad-args");
    if (r == 0) cfg.glass = (float)g;
    r = get_num(c, argv[0], "fish", &g);
    if (r < 0) return JS_NewString(c, "bad-args");
    if (r == 0) cfg.fish = g < 0 ? 0 : g > 60 ? 60 : (int)g;
    JSValue rm = JS_GetPropertyStr(c, argv[0], "reduceMotion");
    if (JS_IsBool(rm)) cfg.reduce = JS_ToBool(c, rm);
    else if (!JS_IsUndefined(rm)) { JS_FreeValue(c, rm); return JS_NewString(c, "bad-args"); }
    JS_FreeValue(c, rm);
    cube_core_config(&cfg);
    return JS_NewString(c, "");
}

static const JSCFunctionListEntry cube_funcs[] = {
    JS_CFUNC_DEF("available", 0, f_available),
    JS_CFUNC_DEF("open", 1, f_open),
    JS_CFUNC_DEF("close", 0, f_close),
    JS_CFUNC_DEF("state", 0, f_state),
    JS_CFUNC_DEF("snapshot", 1, f_snapshot),
    JS_CFUNC_DEF("forget", 1, f_forget),
    JS_CFUNC_DEF("config", 1, f_config),
    JS_CFUNC_DEF("background", 1, f_background),
};

void js_cube_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, cube_funcs, sizeof cube_funcs / sizeof cube_funcs[0]);
    JS_SetPropertyStr(c, lord, "cube", o);
}
