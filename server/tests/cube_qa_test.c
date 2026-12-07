/* cube_qa_test.c — the cube's security invariants under random input (docs/CUBE.md "Security tests"; AGENTS.md "The
 * desktop cube"). build/cube-test checks each rule once by hand; this drives src/cube/input.c (with physics.c,
 * prism.c and guard.c, no GL) with long random sequences of keys, buttons, motion, wheel, swipes, foreign input, guards, frame times
 * and hostile numbers (NaN, infinities, huge values) and checks after every step:
 *   I1  while open, every key, button, motion, wheel and swipe is taken (returns 1: no app sees it); closed, none is
 *   I2  Esc (press) closes in every state, mode and mid-drag, at once
 *   I3  foreign input (an AI agent's or the remote desktop's) closes at once and is reported taken (dropped)
 *   I4  a guard (capture, prompt, lock, agent, no GPU, software renderer, display, kill switch) holding at a tick
 *       closes it at that tick, and open() is refused while any holds
 *   I5  only why "select" may name another desktop: every other close names the desktop it was opened from
 *   I6  every event names a face that exists (no index or id out of range), and is valid JSON-ish (no raw quote)
 *   I7  yaw, pitch and the zoom stay finite; the pitch stays within +-35 degrees (plus the spring's overshoot)
 *   I8  frame times: quality only steps down while open, never below LOW; still slow at LOW closes with "slow" and
 *       available() says "cooldown" (then, at the third time in a session, "slow" for the rest of it)
 *   I9  the watchdog: 60 s without input in rotate mode closes it; switch mode ends by itself within 1.5 s
 *   I10 the kill switch: LORD_CUBE=0 / lordos.cube=0 as a word, never as part of another word
 *   I11 a released drag settles at most one face past the face in front at the release (also across the +-pi wrap)
 *   I15 the whole prism stays on the display for 5..9 faces in both modes at every yaw
 *   I14 the person's clicks in the tank: the front face chooses, elsewhere water or glass inside the prism, NaN nothing
 *   I13 opening needs the person's own fresh press, one open per press, and the rate limit holds
 *   I12 guard.c: a missing host answer is the unsafe one; foreign input closes only an open cube; leaving the monitor
 *       closes it and frees every snapshot
 * Seeded (CUBE_QA_SEED, default 1) and bounded (CUBE_QA_STEPS, default 200000). Run by `make test`. */
#include "../src/cube/input.h"
#include "../src/cube/physics.h"
#include "../src/cube/prism.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/cube/guard.h"
#include "../src/cube/gate.h"

/* guard.c is linked in (it has no lord-server state of its own); the snapshots it frees are counted here */
static int snap_frees;
void cube_snap_free_all(void) { snap_frees++; }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { if (fails++ < 40) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)

static uint64_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 11); }
static int rint_(int n) { return n > 0 ? (int)(rnd() % (uint32_t)n) : 0; }
static int finite_only;     /* CUBE_QA_FINITE=1: no NaN or infinities (only huge and ordinary numbers) */
static float hostile(void) {
    switch (finite_only ? 3 + rint_(9) : rint_(12)) {
    case 0: return NAN;
    case 1: return INFINITY;
    case 2: return -INFINITY;
    case 3: return 1e30f;
    case 4: return -1e30f;
    case 5: return 0;
    default: return (float)(rint_(4001) - 2000) / 4.0f;
    }
}

static char last_type[16], last_json[600];
static int nclosed, closed_why = -1, events;
static int origin_face = -1, nfaces = 0;
static char ids[CUBE_FACES_MAX][CUBE_ID_MAX + 1];
static void on_emit(const char *type, const char *json) {
    events++;
    snprintf(last_type, sizeof last_type, "%s", type);
    snprintf(last_json, sizeof last_json, "%s", json);
    /* I6: an event names a face that exists */
    const char *f = strstr(json, "\"face\":");
    if (f) { int k = atoi(f + 7); CHECK(k >= 0 && k < nfaces, "event %s face %d of %d: %s", type, k, nfaces, json); }
    const char *id = strstr(json, "\"id\":\"");
    if (id) {
        char got[CUBE_ID_MAX + 2] = "";
        sscanf(id + 6, "%65[^\"]", got);
        int known = 0;
        for (int i = 0; i < nfaces; i++) known |= !strcmp(ids[i], got);
        CHECK(known, "event %s names unknown id '%s'", type, got);
    }
}
static void on_closed(int why) { nclosed++; closed_why = why; }

static const CubeEnv OK_ENV = { .gpu = 1, .display_ok = 1 };

/* Opening needs the person's own fresh press (cube_gate_activation, noted by main.c from this computer's devices) and
 * keeps to the rate limit: the tests press right before each open, and opens that don't care about time are 6 s apart
 * (qnow), under CUBE_OPEN_BURST a minute */
static double qclock = 100000;
static double qnow(void) { return qclock += 6000; }
/* what js_cube.c does for lord.cube.open: the gate (the person's press, the rate), then the state machine */
static double qa_last = -1e18;
static int qa_open(const CubeOpenReq *r, const CubeEnv *e, float aspect, double t) {
    if (t < qa_last) cube_gate_reset();     /* a new test section with its own clock (lord-server's is monotonic) */
    qa_last = t;
    cube_gate_activation(r->mode == CUBE_M_SWITCH ? CUBE_ACT_SWITCH : CUBE_ACT_ROTATE, t);
    int g = cube_gate_open(t, r->mode == CUBE_M_SWITCH);
    if (g == CUBE_GATE_RATE) return -100;
    if (g != CUBE_GATE_OK) return -101;
    return cube_core_open(r, e, aspect, t);
}

static CubeOpenReq make_req(int n, int mode, int current, int to, int rtl) {
    CubeOpenReq r;
    memset(&r, 0, sizeof r);
    r.mode = mode; r.n = n; r.current = current; r.to = to; r.rtl = rtl;
    for (int i = 0; i < n; i++) snprintf(r.faces[i].id, sizeof r.faces[i].id, "d%d", i + 1);
    return r;
}
static void remember(const CubeOpenReq *r) {
    nfaces = r->n;
    origin_face = r->current;
    for (int i = 0; i < r->n; i++) snprintf(ids[i], sizeof ids[i], "%s", r->faces[i].id);
}
static int closed_to_origin(void) {
    char want[80];
    snprintf(want, sizeof want, "\"id\":\"%s\"", ids[origin_face]);
    return strstr(last_json, want) != NULL;
}

/* one random guard set: each field on with probability 1/24 */
static CubeEnv random_env(void) {
    CubeEnv e = OK_ENV;
    if (!rint_(24)) e.capture = 1;
    if (!rint_(24)) e.prompt = 1;
    if (!rint_(24)) e.locked = 1;
    if (!rint_(24)) e.agent = 1;
    if (!rint_(48)) e.gpu = 0;
    if (!rint_(48)) e.software = 1;
    if (!rint_(48)) e.display_ok = 0;
    if (!rint_(96)) e.killed = 1;
    return e;
}
static int env_guarded(const CubeEnv *e) {
    return e->killed || !e->gpu || e->software || !e->display_ok || e->locked || e->capture || e->prompt || e->agent;
}

static const int KEYS[] = { KEY_ESC, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_ENTER, KEY_KPENTER, KEY_SPACE, KEY_1, KEY_2,
                            KEY_5, KEY_9, KEY_0, KEY_A, KEY_TAB, KEY_LEFTMETA, KEY_F4, KEY_DELETE, KEY_SYSRQ, 0, 767 };

static void fuzz(int steps) {
    cube_core_init(on_emit, on_closed);
    double t = 1000;
    int opened = 0, refused_guard = 0, esc_closes = 0, agent_closes = 0, guard_closes = 0, selects = 0, slow_offs = 0;
    for (int s = 0; s < steps; s++) {
        const CubeState *S = cube_core();
        int was_open = cube_core_is_open();
        if (!was_open) {
            if (rint_(4)) { t += rint_(50); continue; }
            int n = CUBE_FACES_MIN + rint_(CUBE_FACES_MAX - CUBE_FACES_MIN + 1);
            int mode = rint_(4) ? CUBE_M_ROTATE : CUBE_M_SWITCH;
            int cur = rint_(n);
            int to = mode == CUBE_M_SWITCH ? rint_(n) : rint_(n + 1) - 1;
            CubeOpenReq r = make_req(n, mode, cur, to, rint_(2));
            CubeEnv e = random_env();
            remember(&r);
            int av = cube_core_available(&e);
            float asp = rint_(8) ? 1.78f : 0.5f + (float)rint_(300) / 100.0f;
            int rc = qa_open(&r, &e, asp, t);
            if (rc == -100) { t += CUBE_OPEN_WINDOW_MS + 1; rc = qa_open(&r, &e, asp, t); }
            if (env_guarded(&e)) {
                CHECK(rc == CUBE_E_UNAVAILABLE && !cube_core_is_open() && av != CUBE_WHY_OK, "I4 open refused under guard (rc %d av %d)", rc, av);
                refused_guard++;
            } else if (rc == CUBE_E_OK) {
                opened++;
                CHECK(cube_core_is_open() && !strcmp(last_type, "open"), "open emits open");
            } else {
                CHECK(rc == CUBE_E_UNAVAILABLE && (av == CUBE_WHY_SLOW || av == CUBE_WHY_COOLDOWN || av == CUBE_WHY_OFF), "unexpected open rc %d av %d", rc, av);
                if (av == CUBE_WHY_SLOW || av == CUBE_WHY_COOLDOWN || av == CUBE_WHY_OFF) cube_core_init(on_emit, on_closed);   /* a new session */
            }
            continue;
        }
        int mode = S->mode, nc = nclosed;
        double dt = 1 + rint_(40);
        t += dt;
        int what = rint_(100), took = -1;
        if (what < 30) {
            int code = KEYS[rint_((int)(sizeof KEYS / sizeof KEYS[0]))], value = rint_(3);
            took = cube_core_key(code, value, t);
            if (code == KEY_ESC && value == 1) {
                CHECK(!cube_core_is_open() && closed_why == CUBE_C_ESC && closed_to_origin(), "I2 Esc closes to origin (mode %d): %s", mode, last_json);
                esc_closes++;
            }
        } else if (what < 45) {
            took = cube_core_button(rint_(3), rint_(2), hostile(), hostile(), rint_(5) ? 1920 : rint_(3) - 1, rint_(5) ? 1080 : rint_(3) - 1, t);
        } else if (what < 65) {
            took = cube_core_motion(hostile(), hostile(), rint_(9) ? 1920 : rint_(3) - 1, rint_(9) ? 1080 : rint_(3) - 1, t);
        } else if (what < 70) {
            took = cube_core_wheel(hostile(), t);
        } else if (what < 80) {
            took = cube_core_swipe(rint_(4) - (rint_(9) ? 0 : 2), hostile(), hostile(), rint_(9) ? 1920 : 0, 1080, t);
        } else if (what < 82) {
            took = cube_core_foreign_input();
            CHECK(took == 1 && !cube_core_is_open() && closed_why == CUBE_C_AGENT && closed_to_origin(), "I3 foreign input closes to origin: %s", last_json);
            agent_closes++;
        } else if (what < 88) {
            for (int k = 0; k < 5; k++) cube_core_frame_time(rint_(3) ? 16.6 : 16.6 * (1 + rint_(6)), 16.6);
        } else if (what < 89) {
            CubeConfig c = { rint_(7) - 1, hostile(), rint_(200) - 50, rint_(3) };
            cube_core_config(&c);
            CHECK(cube_core()->cfg.glass >= 0.5f && cube_core()->cfg.glass <= 1 && cube_core()->cfg.fish >= 0 && cube_core()->cfg.fish <= 60, "config clamps");
        } else {
            CubeEnv e = random_env();
            int q0 = S->quality;
            int r = cube_core_tick(&e, t);
            if (env_guarded(&e)) {
                CHECK(!r && !cube_core_is_open() && closed_to_origin(), "I4 a guard closes at the tick to origin: %s", last_json);
                guard_closes++;
            }
            (void)q0;
        }
        if (took >= 0) CHECK(took == 1, "I1 input taken while open (what %d)", what);
        /* the state's numbers stay sane */
        S = cube_core();
        if (cube_core_is_open()) {
            CHECK(isfinite(S->ph.yaw) && isfinite(S->ph.pitch) && isfinite(S->ph.fill), "I7 finite yaw/pitch/fill (%f %f %f)", S->ph.yaw, S->ph.pitch, S->ph.fill);
            CHECK(fabsf(S->ph.pitch) <= CUBE_PITCH_MAX + 0.2f, "I7 pitch %f within the clamp", S->ph.pitch);
            CHECK(S->front >= 0 && S->front < S->n, "front %d of %d", S->front, S->n);
            CHECK(S->quality >= CUBE_Q_LOW && S->quality <= CUBE_Q_HIGH, "quality %d", S->quality);
        }
        /* I5: a close that is not a choice goes back where it was opened */
        if (nclosed != nc) {
            if (closed_why == CUBE_C_SELECT) selects++;
            else CHECK(closed_to_origin(), "I5 close why %d returns to origin: %s", closed_why, last_json);
            if (closed_why == CUBE_C_SLOW) {
                slow_offs++;
                int av = cube_core_available(&OK_ENV);
                CHECK(av == CUBE_WHY_COOLDOWN || av == CUBE_WHY_SLOW, "I8 slow: cooling or off (%d)", av);
            }
        }
        /* closed: nothing is taken */
        if (!cube_core_is_open()) {
            CHECK(!cube_core_key(KEY_A, 1, t) && !cube_core_button(0, 1, 1, 1, 1920, 1080, t) && !cube_core_motion(1, 1, 1920, 1080, t) &&
                  !cube_core_wheel(1, t) && !cube_core_swipe(1, 1, 1, 1920, 1080, t) && !cube_core_foreign_input(), "I1 closed: nothing taken");
        }
    }
    printf("cube-qa fuzz: %d steps, %d opened, %d refused under a guard, closed by Esc %d, agent %d, guard %d, select %d, slow %d; %d events\n",
           steps, opened, refused_guard, esc_closes, agent_closes, guard_closes, selects, slow_offs, events);
    CHECK(opened > 100 && esc_closes > 10 && agent_closes > 10 && guard_closes > 10 && selects > 0, "the fuzz reached every kind of close");
}

/* I8: slow frames step one level at a time, never below LOW, then "slow" */
static void slow_steps(void) {
    cube_core_init(on_emit, on_closed);
    CubeConfig c = { CUBE_Q_HIGH, 0.9f, 10, 0 };
    cube_core_config(&c);
    CubeOpenReq r = make_req(4, CUBE_M_ROTATE, 2, -1, 0);
    remember(&r);
    CHECK(qa_open(&r, &OK_ENV, 1.78f, qnow()) == CUBE_E_OK, "open high");
    int q = cube_core()->quality, steps = 0;
    for (int i = 0; i < 2000 && cube_core_is_open(); i++) {
        cube_core_frame_time(60, 16.6);
        int nq = cube_core()->quality;
        if (cube_core_is_open() && nq != q) { CHECK(nq == q - 1, "one level at a time (%d -> %d)", q, nq); q = nq; steps++; }
    }
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_SLOW && closed_to_origin(), "I8 still slow at LOW closes with slow to origin");
    CHECK(steps == 2, "high -> medium -> low before off (%d steps)", steps);
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_COOLDOWN && qa_open(&r, &OK_ENV, 1.78f, qnow()) == CUBE_E_UNAVAILABLE, "I8 refused after slow");
    /* frame times while closed do nothing */
    cube_core_init(on_emit, on_closed);
    for (int i = 0; i < 500; i++) cube_core_frame_time(500, 16.6);
    CHECK(cube_core_available(&OK_ENV) == CUBE_WHY_OK, "closed: frame times ignored");
    /* hostile frame times never step anything */
    CHECK(qa_open(&r, &OK_ENV, 1.78f, qnow()) == CUBE_E_OK, "reopen");
    q = cube_core()->quality;
    for (int i = 0; i < 500; i++) { cube_core_frame_time(NAN, 16.6); cube_core_frame_time(-5, 16.6); cube_core_frame_time(30, 0); cube_core_frame_time(30, NAN); }
    CHECK(cube_core_is_open() && cube_core()->quality == q, "NaN / negative / zero period ignored");
    cube_core_close(CUBE_C_API);
}

/* I11: a released drag or swipe settles at most one face past the face nearest the front at the release, whatever the
 * angle (also across the +-pi wrap) and the speed; it never spins to a far face */
static int circ_dist(int a, int b, int n) { int d = abs(a - b) % n; return d < n - d ? d : n - d; }
static void release_bounded(void) {
    int worst = 0, bad = 0, tries = 0;
    for (int n = 3; n <= CUBE_FACES_MAX; n++)
        for (int start = 0; start < n; start++)
            for (int speed = 4; speed <= 64; speed += 6)
                for (int dir = -1; dir <= 1; dir += 2)
                    for (int rtl = 0; rtl < 2; rtl++) {
                        cube_core_init(on_emit, on_closed);
                        CubeOpenReq r = make_req(n, CUBE_M_ROTATE, start, -1, rtl);
                        remember(&r);
                        double t = 1000;
                        qa_open(&r, &OK_ENV, 1.78f, t);
                        for (int i = 0; i < 40; i++) cube_core_tick(&OK_ENV, t += 16.67);
                        cube_core_button(0, 1, 960, 540, 1920, 1080, t);
                        for (int i = 0; i < 20; i++) { cube_core_motion((float)(dir * speed), 0, 1920, 1080, t); cube_core_tick(&OK_ENV, t += 16.67); }
                        int at = cube_core()->front;
                        cube_core_button(0, 0, 960, 540, 1920, 1080, t);
                        for (int i = 0; i < 120 && cube_core_is_open(); i++) cube_core_tick(&OK_ENV, t += 16.67);
                        int d = circ_dist(cube_core()->front, at, n);
                        tries++;
                        if (d > worst) worst = d;
                        if (d > 1) { if (bad++ < 3) fprintf(stderr, "I11 n %d start %d speed %d dir %d rtl %d: released at face %d, settled on %d (yaw %.3f)\n", n, start, speed, dir, rtl, at, cube_core()->front, cube_core()->ph.yaw); }
                        cube_core_close(CUBE_C_API);
                    }
    CHECK(bad == 0, "I11 %d of %d releases settled more than one face past (worst %d faces)", bad, tries, worst);
}

/* I9 */
static void watchdog(void) {
    cube_core_init(on_emit, on_closed);
    CubeOpenReq r = make_req(5, CUBE_M_ROTATE, 3, -1, 1);
    remember(&r);
    double t = qnow();
    qa_open(&r, &OK_ENV, 1.78f, t);
    /* input every 59 s keeps it open */
    for (int i = 0; i < 5; i++) {
        for (double end = t + 59000; t < end; t += 100) cube_core_tick(&OK_ENV, t);
        cube_core_key(KEY_UP, 1, t);
    }
    CHECK(cube_core_is_open(), "input keeps it open past 60 s");
    for (double end = t + 60500; t < end && cube_core_is_open(); t += 100) cube_core_tick(&OK_ENV, t);
    CHECK(!cube_core_is_open() && closed_why == CUBE_C_WATCHDOG && closed_to_origin(), "I9 watchdog closes to origin");
    /* switch mode ends by itself even with every key held */
    for (int k = 0; k < 9; k++) {
        CubeOpenReq sw = make_req(9, CUBE_M_SWITCH, k, (k + 4) % 9, k & 1);
        remember(&sw);
        qa_open(&sw, &OK_ENV, 1.78f, t);
        double t0 = t;
        while (cube_core_is_open() && t - t0 < 3000) { t += 16.6; cube_core_key(KEY_RIGHT, 2, t); cube_core_tick(&OK_ENV, t); }
        CHECK(!cube_core_is_open() && t - t0 <= 1600, "I9 switch %d ends within 1.5 s (%.0f ms)", k, t - t0);
        CHECK(closed_why == CUBE_C_SELECT, "switch ends with select");
    }
}

/* I10 */
static void kill_switch(void) {
    struct { const char *env, *cmd; int want; } k[] = {
        { "0", NULL, 1 }, { NULL, "lordos.cube=0", 1 }, { NULL, "ro quiet lordos.cube=0", 1 }, { NULL, "lordos.cube=0 splash", 1 },
        { NULL, "a\tlordos.cube=0\n", 1 }, { "1", NULL, 0 }, { "", NULL, 0 }, { "00", NULL, 0 }, { " 0", NULL, 0 },
        { NULL, "lordos.cube=01", 0 }, { NULL, "xlordos.cube=0", 0 }, { NULL, "lordos.cube=0x", 0 }, { NULL, "lordos.cube=", 0 },
        { NULL, "lordos.cube=1", 0 }, { NULL, "", 0 }, { NULL, NULL, 0 }, { NULL, "lordos.cube=01 lordos.cube=0", 1 },
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        CHECK(cube_guard_kill_parse(k[i].env, k[i].cmd) == k[i].want, "I10 kill switch '%s' '%s' -> %d", k[i].env ? k[i].env : "(null)",
              k[i].cmd ? k[i].cmd : "(null)", k[i].want);
    cube_core_init(on_emit, on_closed);
    CubeEnv killed = OK_ENV;
    killed.killed = 1;
    CubeOpenReq r = make_req(3, CUBE_M_ROTATE, 0, -1, 0);
    CHECK(cube_core_available(&killed) == CUBE_WHY_OFF && qa_open(&r, &killed, 1.78f, qnow()) == CUBE_E_UNAVAILABLE, "killed: off");
    /* killed while open: closes at the next tick */
    remember(&r);
    qa_open(&r, &OK_ENV, 1.78f, qnow());
    cube_core_tick(&killed, 16);
    CHECK(!cube_core_is_open() && closed_to_origin(), "killed while open closes");
}

/* I12: src/cube/guard.c — a missing host answer is the unsafe one; foreign input closes only an open cube and is
 * dropped only then; leaving the monitor closes it and frees every snapshot; the env it builds keeps the cube closed */
static int g_capture, g_open_calls, g_closed_why = -1;
static int yes(void) { return 1; }
static int no(void) { return 0; }
static int cap(void) { return g_capture; }
static void g_close(int why) { g_closed_why = why; cube_core_close(CUBE_C_API); }
static int g_is_open(void) { g_open_calls++; return cube_core_is_open(); }
static void guards(void) {
    CubeEnv e;
    cube_guard_host(NULL);
    cube_guard_env(&e);
    CHECK(!e.gpu && e.software && e.capture && e.prompt && e.locked && e.agent && !e.display_ok, "I12 no host: every answer unsafe");
    CHECK(!cube_guard_snap_ok(), "I12 no host: no snapshot");
    CubeGuardHost partial = { yes, NULL, NULL, NULL, NULL, yes, NULL };
    cube_guard_host(&partial);
    cube_guard_env(&e);
    CHECK(e.gpu && e.software && e.capture && e.prompt && e.locked && e.agent && e.display_ok, "I12 a NULL member is the unsafe answer");
    CubeGuardHost ok = { yes, no, cap, no, no, yes, no };
    cube_guard_host(&ok);
    cube_guard_closer(g_close, g_is_open);
    cube_guard_session_back();
    cube_guard_env(&e);
    CHECK(cube_guard_snap_ok() == !e.killed, "I12 all clear: snapshots allowed (unless LORD_CUBE=0 here)");
    /* foreign input */
    cube_core_init(on_emit, on_closed);
    CubeOpenReq r = make_req(3, CUBE_M_ROTATE, 1, -1, 0);
    remember(&r);
    CHECK(cube_guard_input(CUBE_IN_AGENT) == 0 && cube_guard_input(CUBE_IN_REMOTE) == 0, "I12 closed: foreign input goes its usual way");
    int origins[] = { CUBE_IN_AGENT, CUBE_IN_REMOTE, CUBE_IN_TESTHOOK, CUBE_IN_SHARE };
    for (int i = 0; i < 4; i++) {
        qa_open(&r, &OK_ENV, 1.78f, qnow());
        CHECK(cube_guard_input(CUBE_IN_PERSON) == 0 && cube_core_is_open(), "I12 the person's input keeps it");
        CHECK(cube_guard_input(origins[i]) == 1 && !cube_core_is_open(), "I12 origin %d closes and drops", origins[i]);
    }
    /* a capture starting: the tick closes it */
    qa_open(&r, &OK_ENV, 1.78f, qnow());
    g_capture = 1;
    CHECK(cube_guard_tick() == 1 && !cube_core_is_open(), "I12 a capture closes it at the guard tick");
    g_capture = 0;
    /* leaving the monitor: lock, a text console, a user switch, logout, the seat lost */
    const char *leave[] = { "{\"a\":\"lock\"}", "{\"a\":\"vt\",\"n\":2}", "{\"x\":1,\"a\":\"switch\"}", "{\"a\":\"logout\"}", NULL };
    for (int i = 0; i < 5; i++) {
        cube_guard_session_back();
        qa_open(&r, &OK_ENV, 1.78f, qnow());
        int f0 = snap_frees;
        cube_guard_session(leave[i]);
        CHECK(!cube_core_is_open() && snap_frees > f0 && cube_guard_away(), "I12 leaving (%s) closes and frees", leave[i] ? leave[i] : "NULL");
        cube_guard_env(&e);
        CHECK(e.locked && !cube_guard_snap_ok(), "I12 away: locked, no snapshots");
    }
    cube_guard_session_back();
    qa_open(&r, &OK_ENV, 1.78f, qnow());
    cube_guard_session("{\"a\":\"scale\",\"k\":2}");
    CHECK(cube_core_is_open() && !cube_guard_away(), "I12 other session messages keep it");
    /* the "a" field read exactly: spacing doesn't hide a lock; a lock word elsewhere in the text doesn't fake one;
     * a message that isn't JSON or has no text "a" counts as leaving (fail closed) */
    struct { const char *j; int leaves; } sm[] = {
        { "{ \"a\" : \"lock\" }", 1 }, { "{\"a\":\"vt\",\"n\":3}", 1 }, { "{\"a\":\"locked\"}", 0 },
        { "{\"a\":\"scale\",\"note\":\"\\\"a\\\":\\\"lock\\\"\"}", 0 }, { "{\"a\":\"lock\"", 1 }, { "{}", 1 },
        { "{\"a\":7}", 1 }, { "not json", 1 }, { "{\"b\":\"lock\",\"a\":\"display\"}", 0 },
    };
    for (size_t i = 0; i < sizeof sm / sizeof sm[0]; i++) {
        cube_guard_session_back();
        qa_open(&r, &OK_ENV, 1.78f, qnow());
        cube_guard_session(sm[i].j);
        CHECK((!cube_core_is_open()) == sm[i].leaves && cube_guard_away() == sm[i].leaves, "I12 session message %s: leaves %d", sm[i].j, sm[i].leaves);
        cube_core_close(CUBE_C_API);
    }
    cube_core_close(CUBE_C_API);
    cube_guard_host(NULL);
    cube_guard_closer(NULL, NULL);
}

/* I13: (community themes may call lord.cube, maintainer 2026-12-06) src/cube/gate.c: the cube opens only on the
 * person's own fresh press — no press, a stale one, one already tried, a press "in the future", the wrong kind, a kind
 * that isn't one, or foreign input in between are refused — and the open and snapshot rate limits hold whatever JS does */
static void activation(void) {
    cube_gate_reset();
    double t = 1000000;
    CHECK(cube_gate_open(t, 0) == CUBE_GATE_NO_ACTIVATION, "I13 no press: refused");
    cube_gate_activation(CUBE_ACT_ROTATE, t);
    CHECK(cube_gate_open(t + CUBE_ACTIVATION_MS + 1, 0) == CUBE_GATE_NO_ACTIVATION, "I13 a stale press: refused");
    cube_gate_activation(CUBE_ACT_ROTATE, t += 10000);
    CHECK(cube_gate_open(t + 10, 0) == CUBE_GATE_OK, "I13 a fresh press opens");
    CHECK(cube_gate_open(t + 900, 0) == CUBE_GATE_NO_ACTIVATION, "I13 one press, one try");
    cube_gate_activation(CUBE_ACT_ROTATE, t + 5000);
    CHECK(cube_gate_open(t + 4000, 0) != CUBE_GATE_OK, "I13 a press in the future does not count");
    cube_gate_activation(CUBE_ACT_SWITCH, t += 10000);
    CHECK(cube_gate_open(t, 0) != CUBE_GATE_OK, "I13 a switch shortcut never opens the free rotation");
    cube_gate_activation(CUBE_ACT_SWITCH, t += 10000);
    CHECK(cube_gate_open(t, 1) == CUBE_GATE_OK, "I13 a switch shortcut opens a switch");
    cube_gate_activation(CUBE_ACT_ROTATE, t += 10000);
    CHECK(cube_gate_open(t, 1) == CUBE_GATE_OK, "I13 the rotate shortcut or a trigger opens either mode");
    for (int k = -3; k <= 99; k += 17) {
        if (k == CUBE_ACT_ROTATE || k == CUBE_ACT_SWITCH) continue;
        cube_gate_activation(k, t += 10000);
        CHECK(cube_gate_open(t, 0) != CUBE_GATE_OK && cube_gate_open(t, 1) != CUBE_GATE_OK, "I13 kind %d opens nothing", k);
    }
    cube_gate_activation(CUBE_ACT_ROTATE, t += 10000);
    cube_gate_foreign();
    CHECK(cube_gate_open(t + 10, 0) == CUBE_GATE_NO_ACTIVATION, "I13 foreign input throws a pending press away");
    cube_gate_activation(CUBE_ACT_ROTATE, t += 10000);
    cube_gate_reset();
    CHECK(cube_gate_open(t + 10, 0) == CUBE_GATE_NO_ACTIVATION, "I13 reset (lock, logout, theme) throws it away");
    CHECK(cube_gate_open(NAN, 0) != CUBE_GATE_OK && cube_gate_open(INFINITY, 1) != CUBE_GATE_OK, "I13 NaN/inf now never opens");
    cube_gate_activation(CUBE_ACT_ROTATE, NAN);
    CHECK(!cube_gate_pending(t + 1), "I13 a press at a NaN time is no press");
    /* a refusal by the rate spends the press too (from tests/cube_gate_test.c, agent M's, folded in here) */
    cube_gate_reset();
    cube_gate_activation(CUBE_ACT_ROTATE, t += 100000);
    CHECK(cube_gate_open(t, 0) == CUBE_GATE_OK, "I13 first open");
    cube_gate_activation(CUBE_ACT_ROTATE, t + 100);
    CHECK(cube_gate_open(t + 100, 0) == CUBE_GATE_RATE, "I13 an open 100 ms later is too soon");
    CHECK(cube_gate_open(t + CUBE_OPEN_GAP_MS + 1, 0) == CUBE_GATE_NO_ACTIVATION, "I13 and the rate refusal spent the press");
    CHECK(!*cube_gate_word(CUBE_GATE_OK) && !strcmp(cube_gate_word(CUBE_GATE_NO_ACTIVATION), "no-activation") &&
          !strcmp(cube_gate_word(CUBE_GATE_RATE), "rate"), "I13 the gate's words");
    /* the open rate: a press every 100 ms (the person typing the shortcut) and an open on each, two minutes */
    cube_gate_reset();
    int opened = 0, rate = 0;
    double last = -1e9;
    for (int i = 0; i < 1200; i++) {
        t += 100;
        cube_gate_activation(CUBE_ACT_ROTATE, t);
        int g = cube_gate_open(t, 0);
        if (g == CUBE_GATE_OK) { CHECK(t - last >= CUBE_OPEN_GAP_MS, "I13 opens %.0f ms apart", t - last); last = t; opened++; }
        else if (g == CUBE_GATE_RATE) rate++;
    }
    CHECK(opened <= 2 * CUBE_OPEN_BURST && opened >= CUBE_OPEN_BURST, "I13 %d opens in two minutes (at most %d a minute)", opened, CUBE_OPEN_BURST);
    CHECK(rate > 1000, "I13 the rest refused by the rate limit (%d)", rate);
    /* the snapshot rate: a theme calling snapshot every 10 ms for a minute */
    cube_gate_reset();
    int snaps = 0;
    last = -1e9;
    for (int i = 0; i < 6000; i++) {
        t += 10;
        if (cube_gate_snapshot(t) == CUBE_GATE_OK) { CHECK(t - last >= CUBE_SNAP_GAP_MS, "I13 snapshots %.0f ms apart", t - last); last = t; snaps++; }
    }
    CHECK(snaps <= 6 * CUBE_SNAP_BURST + CUBE_SNAP_BURST, "I13 %d snapshots in a minute (at most %d each %.0f s)", snaps, CUBE_SNAP_BURST, CUBE_SNAP_WINDOW_MS / 1000);
    cube_gate_reset();
}

/* I14: the person's clicks in the tank (cube_core_click_kind, the on_click hook): a click on the front face chooses the
 * desktop and never feeds or taps; elsewhere it is the water surface (the ray meets y = half_h inside the n-gon) or a
 * face's glass (the point on that face, inside the prism), or nothing; NaN never reaches the hook */
static int clicks[3];
static float last_p[3], last_o[3], last_d[3];
static void on_click_cb(int kind, const float o[3], const float d[3], const float p[3]) {
    if (kind >= 1 && kind <= 2) clicks[kind]++;
    memcpy(last_o, o, sizeof last_o); memcpy(last_d, d, sizeof last_d); if (kind == CUBE_CLICK_GLASS) memcpy(last_p, p, sizeof last_p);
}
static void tank_clicks(void) {
    cube_core_init(on_emit, on_closed);
    cube_core_on_click(on_click_cb);
    int water = 0, glass = 0, none = 0;
    for (int n = 2; n <= CUBE_FACES_MAX; n++)
        for (int tilt = 0; tilt < 3; tilt++) {
            CubeOpenReq r = make_req(n, CUBE_M_ROTATE, 0, -1, n & 1);
            remember(&r);
            double t = qnow();
            if (qa_open(&r, &OK_ENV, 1.78f, t)) { CHECK(0, "I14 open"); continue; }
            for (int k = 0; k < tilt; k++) cube_core_key(KEY_UP, 1, t);
            for (int i = 0; i < 90; i++) cube_core_tick(&OK_ENV, t += 16.67);
            const CubeState *S = cube_core();
            for (int y = 0; y < 1080; y += 27)
                for (int x = 0; x < 1920; x += 48) {
                    float o[3], d[3], p[3];
                    int k = cube_core_click_kind((float)x, (float)y, 1920, 1080, o, d, p);
                    if (k == CUBE_CLICK_WATER) {
                        water++;
                        float tt = (S->pr.half_h - o[1]) / d[1];
                        CHECK(tt > 0 && isfinite(tt), "I14 water: the ray goes up to the surface");
                    } else if (k == CUBE_CLICK_GLASS) {
                        glass++;
                        CHECK(isfinite(p[0]) && fabsf(p[1]) <= S->pr.half_h + 1e-3f && hypotf(p[0], p[2]) <= S->pr.circ + 1e-3f, "I14 glass: the point is on the prism (%f %f %f)", p[0], p[1], p[2]);
                    } else { CHECK(k == 0, "I14 kind %d", k); none++; }
                }
            /* a real click (press and release without moving) on the middle: untilted, the front face is there: it chooses,
             * no hook (tilted, the middle may be the water above it) */
            int c0 = clicks[1] + clicks[2];
            cube_core_button(0, 1, 960, 540, 1920, 1080, t);
            cube_core_button(0, 0, 960, 540, 1920, 1080, t);
            if (tilt == 0) CHECK(clicks[1] + clicks[2] == c0, "I14 the front face's click feeds or taps nothing");
            c0 = clicks[1] + clicks[2];
            if (!cube_core_is_open()) qa_open(&r, &OK_ENV, 1.78f, t = qnow());
            /* NaN positions never reach the hook */
            cube_core_button(0, 1, NAN, NAN, 1920, 1080, t);
            cube_core_button(0, 0, NAN, NAN, 1920, 1080, t);
            CHECK(clicks[1] + clicks[2] == c0, "I14 a NaN click reaches nothing");
            cube_core_close(CUBE_C_API);
        }
    printf("cube-qa tank clicks: water %d, glass %d, nothing or front %d; hook calls %d/%d\n", water, glass, none, clicks[1], clicks[2]);
    CHECK(water > 0 && glass > 0, "I14 both kinds are reachable (water %d, glass %d)", water, glass);
    cube_core_on_click(NULL);
}

/* I15: the whole prism stays on the display in switch mode (fill 0.8) and in rotate mode, for 5..9 faces, at every yaw:
 * every face corner projects inside x in [-1, 1] (the prism used to run past the edges with six faces) */
static void framing(void) {
    float worst = 0;
    for (int n = 5; n <= CUBE_FACES_MAX; n++)
        for (int mode = 0; mode < 2; mode++) {
            cube_core_init(on_emit, on_closed);
            CubeOpenReq r = make_req(n, mode ? CUBE_M_SWITCH : CUBE_M_ROTATE, 0, mode ? 1 : -1, 0);
            remember(&r);
            double t = qnow();
            if (qa_open(&r, &OK_ENV, 1.78f, t)) { CHECK(0, "I15 open"); continue; }
            const CubeState *S = cube_core();
            float view[16], proj[16], vp[16], eye[3];
            cube_core_camera(1.78f, view, proj, vp, eye);
            for (int a = 0; a < 72; a++) {
                float m[16], mvp[16];
                m4_rot_y(m, (float)a * CUBE_PI / 36);
                m4_mul(mvp, vp, m);
                for (int f = 0; f < n; f++) {
                    float c[4][3];
                    cube_face_corners(&S->pr, f, 1, c);
                    for (int k = 0; k < 4; k++) {
                        float o[4];
                        m4_point(mvp, c[k], o);
                        if (o[3] <= 0) { CHECK(0, "I15 a corner behind the eye (n %d)", n); continue; }
                        float x = fabsf(o[0] / o[3]);
                        if (x > worst) worst = x;
                        CHECK(x <= 1.0f, "I15 n %d %s yaw %d: a corner at x %.3f, off the display", n, mode ? "switch" : "rotate", a * 5, x);
                    }
                }
            }
            cube_core_close(CUBE_C_API);
        }
    printf("cube-qa framing: widest corner at %.3f of the half-width (5..9 faces, both modes, every 5 degrees)\n", worst);
}

/* hostile open requests never open with bad data */
static void bad_requests(void) {
    cube_core_init(on_emit, on_closed);
    for (int i = 0; i < 20000; i++) {
        CubeOpenReq r;
        memset(&r, 0, sizeof r);
        r.mode = rint_(4) - 1; r.n = rint_(13) - 1; r.current = rint_(12) - 1; r.to = rint_(12) - 2; r.rtl = rint_(3);
        for (int f = 0; f < CUBE_FACES_MAX; f++) {
            int len = rint_(70);
            for (int c = 0; c < len && c < CUBE_ID_MAX; c++) r.faces[f].id[c] = (char)(rint_(8) ? "abcdefghijklmnopqrstuvwxyz0123456789._:-"[rint_(40)] : 1 + rint_(254));
            r.faces[f].nframes = rint_(40) - 3;
            for (int k = 0; k < CUBE_MINI_MAX; k++) r.faces[f].frames[k] = (CubeRect){ hostile(), hostile(), hostile(), hostile() };
            r.faces[f].accent = rnd();
        }
        if (r.n >= 1 && r.n <= CUBE_FACES_MAX && r.current >= 0 && r.current < r.n) remember(&r);
        int rc = qa_open(&r, &OK_ENV, rint_(5) ? 1.78f : hostile(), qnow());
        if (rc == CUBE_E_OK) {
            const CubeState *S = cube_core();
            CHECK(S->n >= CUBE_FACES_MIN && S->n <= CUBE_FACES_MAX && S->current >= 0 && S->current < S->n, "opened with a sane n/current");
            for (int f = 0; f < S->n; f++) {
                CHECK(cube_id_ok(S->faces[f].id), "opened with a bad id");
                CHECK(S->faces[f].nframes >= 0 && S->faces[f].nframes <= CUBE_MINI_MAX, "opened with %d frames", S->faces[f].nframes);
                for (int k = 0; k < S->faces[f].nframes; k++) {
                    const CubeRect *q = &S->faces[f].frames[k];
                    CHECK(q->x >= 0 && q->y >= 0 && q->w >= 0 && q->h >= 0 && q->x + q->w <= 1.0001f && q->y + q->h <= 1.0001f,
                          "frame clamped (%f %f %f %f)", q->x, q->y, q->w, q->h);
                }
                CHECK(S->faces[f].accent <= 0xffffff, "accent masked");
            }
            CHECK(isfinite(S->aspect) && S->aspect > 0, "aspect finite (%f)", S->aspect);
            cube_core_close(CUBE_C_API);
        }
    }
}

int main(void) {
    const char *seed = getenv("CUBE_QA_SEED"), *st = getenv("CUBE_QA_STEPS");
    rng = seed && *seed ? strtoull(seed, NULL, 10) * 2654435761ull + 1 : 1;
    int steps = st && *st ? atoi(st) : 200000;
    finite_only = getenv("CUBE_QA_FINITE") && !strcmp(getenv("CUBE_QA_FINITE"), "1");
    kill_switch();
    slow_steps();
    watchdog();
    release_bounded();
    guards();
    activation();
    tank_clicks();
    framing();
    bad_requests();
    fuzz(steps);
    printf("cube-qa-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
