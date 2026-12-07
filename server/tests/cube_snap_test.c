/* cube_snap_test.c — the cube's snapshots and guards without a GPU (src/cube/snap.c, src/cube/guard.c; docs/CUBE.md):
 * the budget and its LRU, which boxes are filled and how they map into a snapshot (a property test over random views:
 * every pixel a protected box touches is inside a filled rectangle), the rules for taking one (every guard refuses, a
 * display whose frame is not settled keeps nothing, a failed draw keeps nothing, more boxes than the limit keeps
 * nothing), inertness (nothing allocated before a take), freeing on lock and on a new GPU context, the kill switch and
 * the input origins. */
#include "cube/snap.h"
#include "cube/guard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: FAILED %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the budget (agent E's rules) ---- */

static int freed;
static void count_free(void *t) { (void)t; freed++; }

static void test_budget(void) {
    cube_snap_forget("*", count_free);
    cube_snap_config_for(0);
    CHECK(cube_snap_budget() == 128L << 20);
    int w, h;
    cube_snap_size(3840, 2160, &w, &h);
    CHECK(w == 1920 && h == 1080);
    cube_snap_size(1280, 800, &w, &h);
    CHECK(w == 1280 && h == 800);
    cube_snap_config_for(1);
    CHECK(cube_snap_budget() == 64L << 20);
    cube_snap_size(3840, 2160, &w, &h);
    CHECK(w == 1280 && h == 720);
    cube_snap_config_for(0);
    CHECK(cube_snap_id_ok("d1") && cube_snap_id_ok("a.b_c:d-9") && !cube_snap_id_ok("") && !cube_snap_id_ok("a b") &&
          !cube_snap_id_ok("../x") && !cube_snap_id_ok(NULL));
    char longid[80];
    memset(longid, 'a', 65);
    longid[65] = 0;
    CHECK(!cube_snap_id_ok(longid));
    /* 1920x1080x4 = 8.3 MB: 16 fit in 128 MB, the 17th evicts the least recently used */
    static int tex[40];
    freed = 0;
    for (int i = 0; i < 16; i++) {
        char id[16];
        snprintf(id, sizeof id, "d%d", i);
        w = 1920, h = 1080;
        CubeSnap *s = cube_snap_reserve(0, id, &w, &h, count_free);
        CHECK(s && w == 1920 && h == 1080);
        if (s) s->tex = &tex[i];
    }
    CHECK(cube_snap_count() == 15 || cube_snap_count() == 16);
    CHECK(cube_snap_total() <= cube_snap_budget());
    CHECK(cube_snap_find(0, "d1") != NULL);     /* d1 used now: d0 or d2 goes first */
    w = 1920, h = 1080;
    CubeSnap *n = cube_snap_reserve(0, "new", &w, &h, count_free);
    CHECK(n != NULL && cube_snap_total() <= cube_snap_budget() && freed >= 1);
    CHECK(cube_snap_find(0, "d1") != NULL);
    /* the same (out, id), same size: the same slot, its texture kept */
    CubeSnap *a = cube_snap_find(0, "d5");
    if (a) {
        void *t = a->tex;
        w = 1920, h = 1080;
        CHECK(cube_snap_reserve(0, "d5", &w, &h, count_free) == a && a->tex == t);
    }
    /* larger than the whole budget alone: halved until it fits; under 64 px refused */
    cube_snap_config(10L << 20, 8192);
    w = 8192, h = 4096;
    CubeSnap *big = cube_snap_reserve(1, "big", &w, &h, count_free);
    CHECK(big && (long)w * h * 4 <= 10L << 20 && w == 2048 && h == 1024);
    cube_snap_config(1000, 1920);
    w = 1920, h = 1080;
    CHECK(cube_snap_reserve(1, "tiny", &w, &h, count_free) == NULL);
    cube_snap_config_for(0);
    cube_snap_forget("*", count_free);
    CHECK(cube_snap_count() == 0 && cube_snap_total() == 0);
    w = 100, h = 100;
    CHECK(cube_snap_reserve(0, "bad id", &w, &h, count_free) == NULL);
    w = 100, h = 100;
    CubeSnap *x = cube_snap_reserve(2, "x", &w, &h, count_free);
    w = 100, h = 100;
    CubeSnap *y = cube_snap_reserve(3, "x", &w, &h, count_free);
    CHECK(x && y && x != y);
    cube_snap_forget_out(2, count_free);
    CHECK(cube_snap_find(2, "x") == NULL && cube_snap_find(3, "x") != NULL);
    cube_snap_forget("x", count_free);
    CHECK(cube_snap_count() == 0);
}

/* ---- trees ---- */

static Node *node(Node *parent, float x0, float y0, float x1, float y1) {
    Node *n = calloc(1, sizeof *n);
    n->type = NODE_VIEW;
    n->prev_box = (Box){ x0, y0, x1, y1 };
    if (parent) {
        n->parent = parent;
        if (parent->last) { parent->last->next = n; n->prev = parent->last; } else parent->first = n;
        parent->last = n;
    }
    return n;
}
static void free_tree(Node *n) {
    for (Node *k = n->first, *nx; k; k = nx) { nx = k->next; free_tree(k); }
    free(n);
}

static int media_prot(int id) { return id == 7; }

static void test_boxes(void) {
    Node *root = node(NULL, 0, 0, 1920, 1080);
    Node *win = node(root, 100, 100, 500, 400);             /* a plain window */
    Node *pw = node(win, 120, 300, 300, 330);               /* a secret field (protected) */
    pw->protect = 1;
    Node *deny = node(root, 600, 100, 900, 400);            /* a handsDeny surface */
    deny->hands_deny = 1;
    node(deny, 650, 150, 1000, 450);                        /* a child drawn outside its parent: covered too */
    Node *person = node(root, 1000, 500, 1200, 700);        /* person-only */
    person->hands_deny = 2;
    Node *vm = node(root, 1300, 100, 1500, 300);            /* a protected machine picture */
    vm->type = NODE_MEDIA;
    vm->term = 7;
    Node *vm2 = node(root, 1300, 400, 1500, 600);           /* not protected */
    vm2->type = NODE_MEDIA;
    vm2->term = 3;
    Node *hidden = node(root, 0, 0, 0, 0);                  /* on a hidden desktop: no box in the last frame */
    hidden->protect = 1;
    Box b[16];
    int n = cube_protect_boxes(root, media_prot, b, 16);
    CHECK(n == 4);
    int seen_pw = 0, seen_deny = 0, seen_person = 0, seen_vm = 0;
    for (int i = 0; i < n; i++) {
        if (b[i].x0 == 120 && b[i].y0 == 300 && b[i].x1 == 300 && b[i].y1 == 330) seen_pw = 1;
        if (b[i].x0 == 600 && b[i].y0 == 100 && b[i].x1 == 1000 && b[i].y1 == 450) seen_deny = 1;
        if (b[i].x0 == 1000 && b[i].x1 == 1200) seen_person = 1;
        if (b[i].x0 == 1300 && b[i].y0 == 100) seen_vm = 1;
    }
    CHECK(seen_pw && seen_deny && seen_person && seen_vm);
    /* without the media answer every machine picture counts (fail closed) */
    CHECK(cube_protect_boxes(root, NULL, b, 16) == 5);
    /* more than max: -1 */
    CHECK(cube_protect_boxes(root, media_prot, b, 3) == -1);
    CHECK(cube_protect_boxes(NULL, media_prot, b, 3) == -1);
    /* a deep tree past the walk's limit: -1, never a partial list */
    Node *deep = node(root, 0, 0, 10, 10), *d = deep;
    for (int i = 0; i < 1100; i++) d = node(d, 0, 0, 10, 10);
    CHECK(cube_protect_boxes(root, media_prot, b, 16) == -1);
    free_tree(root);
}

static unsigned rng = 12345;
static unsigned rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static float frand(float a, float b) { return a + (b - a) * (float)(rnd() % 100000) / 100000.0f; }

/* every snapshot pixel whose area overlaps a box's physical area is inside a mapped rectangle */
static void test_map(void) {
    static Rect r[CUBE_PROTECT_MAX];
    for (int iter = 0; iter < 2000; iter++) {
        CubeSnapView v = { frand(-2000, 2000), frand(-500, 500), frand(0.5f, 3), frand(0, 40), frand(0, 40), 0, 0 };
        v.W = 640 + (int)(rnd() % 3200);
        v.H = 480 + (int)(rnd() % 1800);
        int w = 64 + (int)(rnd() % (unsigned)v.W), h = 64 + (int)(rnd() % (unsigned)v.H);
        Box b[4];
        for (int i = 0; i < 4; i++) {
            float x = frand(v.x - 200, v.x + v.W / v.k + 200), y = frand(v.y - 200, v.y + v.H / v.k + 200);
            b[i] = (Box){ x, y, x + frand(0.2f, 400), y + frand(0.2f, 300) };
        }
        int n = cube_snap_map(b, 4, &v, w, h, r);
        CHECK(n >= 0 && n <= 4);
        for (int i = 0; i < n; i++) CHECK(r[i].x0 >= 0 && r[i].y0 >= 0 && r[i].x1 <= w && r[i].y1 <= h && r[i].x1 > r[i].x0 && r[i].y1 > r[i].y0);
        /* sample points inside each box: their snapshot pixel must be covered */
        for (int i = 0; i < 4; i++)
            for (int k = 0; k < 20; k++) {
                double lx = frand(b[i].x0, b[i].x1), ly = frand(b[i].y0, b[i].y1);
                double px = (lx - v.x) * v.k + v.dx, py = (ly - v.y) * v.k + v.dy;
                if (px < 0 || py < 0 || px >= v.W || py >= v.H) continue;
                int sx = (int)(px * w / v.W), sy = (int)(py * h / v.H);
                int in = 0;
                for (int j = 0; j < n; j++) in |= sx >= r[j].x0 && sx < r[j].x1 && sy >= r[j].y0 && sy < r[j].y1;
                CHECK(in);
                if (!in) { fprintf(stderr, "  iter %d box %d point %.2f,%.2f -> %d,%d\n", iter, i, lx, ly, sx, sy); return; }
            }
    }
    /* garbage in, nothing out */
    CubeSnapView bad = { 0, 0, 0, 0, 0, 100, 100 };
    Box one = { 0, 0, 10, 10 };
    CHECK(cube_snap_map(&one, 1, &bad, 50, 50, r) == 0);
    Box nan = { 0.0f / 0.0f, 0, 10, 10 };
    CubeSnapView ok = { 0, 0, 1, 0, 0, 100, 100 };
    CHECK(cube_snap_map(&nan, 1, &ok, 50, 50, r) == 0);
}

/* ---- taking them, with a fake lord-server ---- */

static struct {
    int gpu, software, capture, prompt, agent, display_ok, greeter, busy, settled, compose_fail, gen, open;
    int cube_frame[2];                  /* that display's newest frame is the cube's (cube/snap.h) */
    int composed, last_nfill, closed_why;
    Rect last_fill[CUBE_PROTECT_MAX];
} F;
static Node *froot;
static int f_gpu(void) { return F.gpu; }
static int f_soft(void) { return F.software; }
static int f_cap(void) { return F.capture; }
static int f_prompt(void) { return F.prompt; }
static int f_agent(void) { return F.agent; }
static int f_dok(void) { return F.display_ok; }
static int f_greeter(void) { return F.greeter; }
static const Node *f_root(void) { return froot; }
static int f_busy(void) { return F.busy; }
static int f_display(int i, CubeSnapDisplay *d) {
    if (i > 1) return 0;
    d->gpu_out = i;
    d->v = (CubeSnapView){ (float)(i * 1920), 0, 1, 0, 0, 1920, 1080 };
    d->settled = F.settled;
    d->upright = 1;
    d->cube_frame = F.cube_frame[i];
    return 1;
}
static int texes_alive;
static int f_compose(int out, void **dst, int w, int h, const Rect *fill, int nfill, unsigned argb) {
    (void)out; (void)w; (void)h;
    CHECK(argb == PAINT_PROTECT_FILL);
    F.composed++;
    F.last_nfill = nfill;
    memcpy(F.last_fill, fill, sizeof *fill * (size_t)nfill);
    if (!*dst) { *dst = malloc(16); texes_alive++; }
    return F.compose_fail ? -1 : 0;
}
static void f_free(void *t) { if (t) { free(t); texes_alive--; } }
static unsigned f_gen(void) { return (unsigned)F.gen; }
static double clk = 1e6;
static double f_now(void) { return clk += 60; }
/* the person pressed a key just before: what a desktop switch looks like */
static int take(const char *id) { cube_guard_person_press(clk); return cube_snap_take(id); }
static void f_close(int why) { F.closed_why = why; F.open = 0; }
static int f_open(void) { return F.open; }

static void good_env(void) {
    F.gpu = 1; F.software = 0; F.capture = 0; F.prompt = 0; F.agent = 0; F.display_ok = 1; F.greeter = 0; F.busy = 0;
    F.settled = 1; F.compose_fail = 0; F.gen = 1;
    F.cube_frame[0] = F.cube_frame[1] = 0;
}

static void test_take(void) {
    cube_snap_forget("*", NULL);
    unsetenv("LORD_CUBE");
    cube_guard_reset_kill();
    /* inert: no host, nothing kept, nothing allocated */
    cube_snap_host(NULL);
    CHECK(take("d1") == 0 && cube_snap_count() == 0 && texes_alive == 0);
    CubeGuardHost gh = { f_gpu, f_soft, f_cap, f_prompt, f_agent, f_dok, f_greeter };
    cube_guard_host(&gh);
    cube_guard_closer(f_close, f_open);
    froot = node(NULL, 0, 0, 3840, 1080);
    Node *pw = node(froot, 100, 100, 300, 130);
    pw->protect = 1;
    Node *other = node(froot, 2000, 500, 2100, 600);        /* on the second display */
    other->hands_deny = 2;
    CubeSnapHost sh = { f_root, media_prot, f_busy, f_display, f_compose, f_free, f_gen, f_now, 0 };
    cube_snap_host(&sh);
    good_env();
    CHECK(take("d1") == 1);
    CHECK(cube_snap_count() == 2 && texes_alive == 2 && F.composed == 2);
    CHECK(cube_snap_tex(0, "d1") != NULL && cube_snap_tex(1, "d1") != NULL && cube_snap_tex(0, "d2") == NULL);
    /* the second display's fill: its own box, mapped into it, one pixel wider */
    CHECK(F.last_nfill >= 1);
    int hit = 0;
    for (int i = 0; i < F.last_nfill; i++)
        hit |= F.last_fill[i].x0 <= 79 && F.last_fill[i].x1 >= 181 && F.last_fill[i].y0 <= 499 && F.last_fill[i].y1 >= 601;
    CHECK(hit);
    /* every guard refuses, and nothing new is drawn */
    int before = F.composed;
    int *flags[] = { &F.software, &F.capture, &F.prompt, &F.agent, &F.greeter, &F.busy };
    for (size_t i = 0; i < sizeof flags / sizeof *flags; i++) {
        good_env();
        *flags[i] = 1;
        CHECK(take("d2") == 0);
    }
    good_env();
    F.gpu = 0;
    CHECK(take("d2") == 0);
    CHECK(F.composed == before && cube_snap_tex(0, "d2") == NULL);
    /* a frame not settled: nothing kept for it */
    good_env();
    F.settled = 0;
    CHECK(take("d3") == 0 && cube_snap_tex(0, "d3") == NULL);
    /* the newest frame is the cube's own (open, or closed before a desktop frame was shown): never kept, on that display
     * only. Its live face is drawn smaller and turned, where no box of the tree lies: a protected window's pixels in
     * it would be kept unfilled (cube VM QA, 2026-12-06: faces showed the cube inside the cube) */
    good_env();
    F.cube_frame[0] = F.cube_frame[1] = 1;
    before = F.composed;
    CHECK(take("d6") == 0 && cube_snap_tex(0, "d6") == NULL && cube_snap_tex(1, "d6") == NULL && F.composed == before);
    good_env();
    F.cube_frame[0] = 1;
    CHECK(take("d6") == 1 && cube_snap_tex(0, "d6") == NULL && cube_snap_tex(1, "d6") != NULL && F.composed == before + 1);
    cube_snap_forget("d6", f_free);
    /* a failed draw: nothing kept, its texture freed */
    good_env();
    F.compose_fail = 1;
    int alive = texes_alive;
    CHECK(take("d4") == 0 && cube_snap_tex(0, "d4") == NULL && texes_alive == alive);
    /* a failed redraw of a kept one drops it (a half drawn texture may be unfilled) */
    CHECK(cube_snap_tex(0, "d1") != NULL);
    CHECK(take("d1") == 0 && cube_snap_tex(0, "d1") == NULL);
    /* more protected boxes than the limit: nothing kept */
    good_env();
    for (int i = 0; i < CUBE_PROTECT_MAX + 1; i++) { Node *p = node(froot, (float)i, 900, (float)i + 1, 901); p->protect = 1; }
    before = F.composed;
    CHECK(take("d5") == 0 && F.composed == before);
    free_tree(froot);
    froot = node(NULL, 0, 0, 3840, 1080);
    /* bad ids */
    CHECK(take("") == 0 && take("a/b") == 0 && take(NULL) == 0);
    /* the kill switch */
    good_env();
    setenv("LORD_CUBE", "0", 1);
    cube_guard_reset_kill();
    CHECK(take("d6") == 0);
    unsetenv("LORD_CUBE");
    cube_guard_reset_kill();
    CHECK(take("d6") == 1);
    /* a new GPU context: every snapshot freed */
    CHECK(cube_snap_count() > 0);
    F.gen = 2;
    cube_snap_poll();
    CHECK(cube_snap_count() == 0 && texes_alive == 0);
    /* the lock frees every snapshot and closes the cube; the login scale message does not */
    CHECK(take("d7") == 1 && cube_snap_count() == 2);
    cube_guard_session("{\"a\":\"display\",\"main\":\"DP-1\"}");
    CHECK(cube_snap_count() == 2 && !cube_guard_away());
    F.open = 1;
    cube_guard_session("{\"a\":\"lock\",\"dark\":false}");
    CHECK(cube_snap_count() == 0 && texes_alive == 0 && cube_guard_away() && !F.open && F.closed_why == CUBE_GUARD_LOCK);
    CHECK(take("d8") == 0);                       /* away: nothing kept */
    cube_guard_session_back();
    CHECK(take("d8") == 1);
    const char *aways[] = { "{\"a\":\"vt\",\"n\":3}", "{\"a\":\"switch\"}", "{\"a\":\"logout\"}", NULL };
    for (int i = 0; i < 4; i++) {
        cube_guard_session_back();
        CHECK(take("d9") == 1);
        cube_guard_session(aways[i]);
        CHECK(cube_snap_count() == 0 && cube_guard_away());
    }
    cube_guard_session_back();
    free_tree(froot);
    froot = NULL;
    cube_snap_free_all();
    CHECK(texes_alive == 0);
}

static void test_guard(void) {
    CHECK(cube_guard_kill_parse("0", "") == 1);
    CHECK(cube_guard_kill_parse("1", "") == 0);
    CHECK(cube_guard_kill_parse(NULL, "quiet lordos.cube=0 splash") == 1);
    CHECK(cube_guard_kill_parse(NULL, "lordos.cube=0") == 1);
    CHECK(cube_guard_kill_parse(NULL, "root=/dev/sda lordos.cube=0\n") == 1);
    CHECK(cube_guard_kill_parse(NULL, "xlordos.cube=0") == 0);
    CHECK(cube_guard_kill_parse(NULL, "lordos.cube=00") == 0);
    CHECK(cube_guard_kill_parse(NULL, "lordos.cube=1") == 0);
    CHECK(cube_guard_kill_parse(NULL, NULL) == 0);
    /* no host: every answer the unsafe one */
    cube_guard_host(NULL);
    CubeEnv e;
    cube_guard_env(&e);
    CHECK(!e.gpu && e.software && e.capture && e.prompt && e.locked && e.agent && !e.display_ok);
    CHECK(!cube_guard_snap_ok());
    CubeGuardHost gh = { f_gpu, f_soft, f_cap, f_prompt, f_agent, f_dok, f_greeter };
    cube_guard_host(&gh);
    good_env();
    CHECK(cube_guard_snap_ok());
    /* input: the person's passes; anyone else's closes the cube and is dropped; nothing happens while closed */
    cube_guard_closer(f_close, f_open);
    F.open = 1;
    CHECK(cube_guard_input(CUBE_IN_PERSON) == 0 && F.open);
    int origins[] = { CUBE_IN_AGENT, CUBE_IN_REMOTE, CUBE_IN_TESTHOOK, CUBE_IN_SHARE };
    for (size_t i = 0; i < 4; i++) {
        F.open = 1;
        F.closed_why = -1;
        CHECK(cube_guard_input(origins[i]) == 1 && !F.open && F.closed_why == CUBE_GUARD_AGENT);
    }
    CHECK(cube_guard_input(CUBE_IN_AGENT) == 0);
    /* the tick closes it at once for each guard, with the guard's reason */
    struct { int *flag; int why; } t[] = { { &F.capture, CUBE_GUARD_CAPTURE }, { &F.prompt, CUBE_GUARD_PROMPT },
                                            { &F.agent, CUBE_GUARD_AGENT }, { &F.greeter, CUBE_GUARD_LOCK },
                                            { &F.software, CUBE_GUARD_GPU } };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        good_env();
        F.open = 1;
        *t[i].flag = 1;
        CHECK(cube_guard_tick() == 1 && !F.open && F.closed_why == t[i].why);
    }
    good_env();
    F.open = 1;
    F.display_ok = 0;
    CHECK(cube_guard_tick() == 1 && F.closed_why == CUBE_GUARD_GPU);
    good_env();
    F.open = 1;
    CHECK(cube_guard_tick() == 0 && F.open);
    setenv("LORD_CUBE", "0", 1);
    cube_guard_reset_kill();
    CHECK(cube_guard_tick() == 1 && !F.open);
    unsetenv("LORD_CUBE");
    cube_guard_reset_kill();
    F.open = 0;
    CHECK(cube_guard_tick() == 0);
}

/* Theme code is untrusted: it can't make lord-server keep pictures on its own schedule (community themes, 2026-12-06) */
static void test_theme_cant_drive(void) {
    cube_snap_forget("*", NULL);
    CubeGuardHost gh = { f_gpu, f_soft, f_cap, f_prompt, f_agent, f_dok, f_greeter };
    cube_guard_host(&gh);
    froot = node(NULL, 0, 0, 3840, 1080);
    CubeSnapHost sh = { f_root, media_prot, f_busy, f_display, f_compose, f_free, f_gen, f_now, 0 };
    cube_snap_host(&sh);
    good_env();
    cube_guard_session_back();
    clk += 10000;
    /* no press of the person's: a theme calling snapshot on its own gets nothing, however often */
    int before = F.composed;
    for (int i = 0; i < 200; i++) CHECK(cube_snap_take("d1") == 0);
    CHECK(F.composed == before && cube_snap_count() == 0);
    /* one press: at most CUBE_TAKES_PER_PRESS takes, whatever the ids (no flood, no eviction storm) */
    cube_guard_person_press(clk);
    int kept = 0;
    for (int i = 0; i < 100; i++) {
        char id[16];
        snprintf(id, sizeof id, "x%d", i);
        kept += cube_snap_take(id);
    }
    CHECK(kept == CUBE_TAKES_PER_PRESS);
    CHECK(F.composed - before == CUBE_TAKES_PER_PRESS * 2);     /* two displays each */
    /* a press too long ago */
    cube_guard_person_press(clk);
    clk += CUBE_PRESS_MS + 1;
    CHECK(cube_snap_take("late") == 0);
    /* takes closer together than the gap: the second refused */
    cube_guard_person_press(clk);
    CHECK(cube_guard_take_allowed(clk + 1) == 1 && cube_guard_take_allowed(clk + 2) == 0);
    /* a clock that runs backwards or a press "in the future": refused */
    cube_guard_person_press(clk + 5000);
    CHECK(cube_guard_take_allowed(clk) == 0);
    /* the kill switch can't be turned back on from inside: once read off, it stays off until the process reads again */
    setenv("LORD_CUBE", "0", 1);
    cube_guard_reset_kill();
    CHECK(cube_guard_killed());
    unsetenv("LORD_CUBE");
    CHECK(cube_guard_killed());                 /* cached: changing the environment later changes nothing */
    cube_guard_person_press(clk);
    CHECK(cube_snap_take("k") == 0);
    cube_guard_reset_kill();
    cube_snap_free_all();
    free_tree(froot);
    froot = NULL;
    CHECK(texes_alive == 0);
}

int main(void) {
    test_budget();
    test_boxes();
    test_map();
    test_guard();
    test_take();
    test_theme_cant_drive();
    printf("cube-snap-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
