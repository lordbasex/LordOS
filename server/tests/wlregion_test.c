/* wlregion_test.c — the wl_region behind wl_surface.set_input_region (src/wl/wlregion.h): which points are inside, and
 * that the list of requests stays short without changing that (a subtract of everything empties it, a long list is
 * compacted), against a reference that keeps every request and never compacts. */
#define WLRGN_STATS
#include "wl/wlregion.h"

#include <limits.h>
#include <stdio.h>

static int fails, total;

static void has(const WlRgn *r, double x, double y, int want, const char *what) {
    total++;
    if (wlrgn_has(r, x, y) != want) { fails++; printf("FAIL %s: (%g, %g) should be %s\n", what, x, y, want ? "in" : "out"); }
}
static void check(int ok, const char *what) {
    total++;
    if (!ok) { fails++; printf("FAIL %s\n", what); }
}

/* ---- the reference: every request kept, as wl_region says it (the code before compaction existed) ---- */
typedef struct { WlRgnOp *op; size_t n, cap; } Ref;
static void ref_push(Ref *r, int sub, int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (r->n == r->cap) {
        r->cap = r->cap ? r->cap * 2 : 64;
        r->op = realloc(r->op, r->cap * sizeof *r->op);
        if (!r->op) { printf("no memory\n"); exit(2); }
    }
    r->op[r->n++] = (WlRgnOp){ sub, x, y, w, h };
}
static int ref_has(const Ref *r, double x, double y) {
    for (size_t i = r->n; i-- > 0;) {
        const WlRgnOp *o = &r->op[i];
        if (x >= o->x && y >= o->y && x < (double)o->x + o->w && y < (double)o->y + o->h) return !o->sub;
    }
    return 0;
}
static void ref_free(Ref *r) { free(r->op); *r = (Ref){ 0 }; }

/* the region against the reference on a grid of points: lo .. hi in halves (the edges and between them), and the far
 * corners of what an int can say. One check per call. */
static const double far_pts[] = { -2147483648.5, -2147483648.0, -2147483647.5, -1073741824.0, 1073741823.5, 2147483645.5, 2147483646.0, 2147483646.5,
    2147483647.0, 2147483647.5, 2147483648.0, 2147483652.5, 3221225470.5, 4294967292.5, 4294967293.5, 4294967294.5 };
#define NFAR ((int)(sizeof far_pts / sizeof *far_pts))
static int same_points(const WlRgn *r, const Ref *ref, int lo, int hi, const char *what) {
    total++;
    const int near = (hi - lo) * 2 + 1, np = near + NFAR;
    for (int a = 0; a < np; a++) for (int b = 0; b < np; b++) {
        double x = a < near ? lo + a / 2.0 : far_pts[a - near], y = b < near ? lo + b / 2.0 : far_pts[b - near];
        if (wlrgn_has(r, x, y) != ref_has(ref, x, y)) {
            fails++;
            printf("FAIL %s: (%.1f, %.1f) is %s, the reference says %s (%d entries, %zu requests)\n", what, x, y,
                   wlrgn_has(r, x, y) ? "in" : "out", ref_has(ref, x, y) ? "in" : "out", r->n, ref->n);
            return 0;
        }
    }
    return 1;
}

static uint32_t rng_s = 0x9e3779b9u;
static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }
static int rnd_in(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }

/* a coordinate and a size: small ones mostly, sometimes the ends of int */
static int rnd_pos(int wild) {
    static const int far[] = { INT_MIN, INT_MIN + 1, -1073741824, INT_MAX - 2, INT_MAX - 1, INT_MAX };
    if (wild && rnd() % 12 == 0) return far[rnd() % (sizeof far / sizeof *far)];
    return rnd_in(-2, 14);
}
static int rnd_len(int wild) {
    static const int far[] = { INT_MAX, INT_MAX - 1, INT_MAX - 3, 1073741824, 5, 9 };
    if (wild && rnd() % 12 == 0) return far[rnd() % (sizeof far / sizeof *far)];
    return rnd() % 16 == 0 ? rnd_in(-1, 0) : rnd_in(1, 8);
}

/* what a client that never empties its region can do to it: the steps compactions took against the requests sent */
#define STEPS_PER_PUSH (6ull * WLRGN_COMPACT_STEPS)
static void bounded(unsigned long long pushes, const char *what) {
    total++;
    if (wlrgn_stat_steps > STEPS_PER_PUSH * (pushes + WLRGN_COMPACT_MIN)) {
        fails++;
        printf("FAIL %s: %llu steps in %llu compactions for %llu requests\n", what, wlrgn_stat_steps, wlrgn_stat_runs, pushes);
    }
    wlrgn_stat_steps = wlrgn_stat_runs = 0;
}

/* ---- an app that rebuilds one wl_region on every frame ---- */
static void test_refill(void) {
    /* Android's composer: subtract(0, 0, INT_MAX, INT_MAX), then the frame's rectangles. 100000 frames. */
    WlRgn r = { 0 };
    Ref ref = { 0 };
    int rc = 0, most = 0;
    for (int f = 0; f < 100000 && !rc; f++) {
        ref_free(&ref);                                     /* the reference of a frame: what it added */
        rc |= wlrgn_push(&r, 1, 0, 0, INT_MAX, INT_MAX);
        for (int k = 0; k < 3; k++) {
            int x = (f + k * 5) % 11, y = (f * 3 + k * 4) % 9, w = 1 + (f + k) % 4, h = 1 + (f / 7 + k) % 3;
            rc |= wlrgn_push(&r, 0, x, y, w, h);
            ref_push(&ref, 0, x, y, w, h);
        }
        if (r.n > most) most = r.n;
        if (f % 9973 == 0) same_points(&r, &ref, -2, 16, "refill, on the way");
    }
    check(!rc, "refill: 100000 frames, no request refused");
    check(most == 3, "refill: the list is the frame's rectangles");
    check(wlrgn_stat_runs == 0, "refill: nothing to compact");
    same_points(&r, &ref, -2, 16, "refill");
    wlrgn_free(&r);
    ref_free(&ref);

    /* the same with a rectangle the subtract does not reach (a shadow at negative coordinates): the list can't be
     * emptied, so it is compacted again and again. The reference keeps all 400000 requests. */
    rc = 0;
    most = 0;
    unsigned long long pushes = 0;
    wlrgn_push(&r, 0, -2, -2, 2, 12);
    ref_push(&ref, 0, -2, -2, 2, 12);
    for (int f = 0; f < 100000 && !rc; f++) {
        rc |= wlrgn_push(&r, 1, 0, 0, INT_MAX, INT_MAX);
        ref_push(&ref, 1, 0, 0, INT_MAX, INT_MAX);
        for (int k = 0; k < 3; k++) {
            int x = (f + k * 5) % 11, y = (f * 3 + k * 4) % 9, w = 1 + (f + k) % 4, h = 1 + (f / 7 + k) % 3;
            rc |= wlrgn_push(&r, 0, x, y, w, h);
            ref_push(&ref, 0, x, y, w, h);
        }
        pushes += 4;
        if (r.n > most) most = r.n;
    }
    check(!rc, "refill past a rectangle that stays: 100000 frames, no request refused");
    check(most <= 2 * WLRGN_COMPACT_MIN + 64, "refill past a rectangle that stays: the list stays short");
    check(wlrgn_stat_runs > 100, "refill past a rectangle that stays: it was compacted");
    total++;
    {
        int bad = 0;
        for (int a = -6; a <= 32 && !bad; a++) for (int b = -6; b <= 32 && !bad; b++)
            if (wlrgn_has(&r, a / 2.0, b / 2.0) != ref_has(&ref, a / 2.0, b / 2.0)) bad = 1;
        if (bad) { fails++; printf("FAIL refill past a rectangle that stays: not the reference's region\n"); }
    }
    bounded(pushes, "refill past a rectangle that stays");
    wlrgn_free(&r);
    ref_free(&ref);

    /* a window's worth of it: rectangles that stay (none, then 600 of them) off the surface, and frames whose
     * rectangles are anywhere on it, so every one has its own edges. What tests/hitregion_client.c sends. */
    for (int base = 0; base <= 600; base += 600) {
        rc = 0;
        most = 0;
        pushes = 0;
        wlrgn_push(&r, 0, -60, -60, 8, 8);
        ref_push(&ref, 0, -60, -60, 8, 8);
        for (int i = 0; i < base; i++) {
            wlrgn_push(&r, 0, -100 - 3 * (i % 40), -100 - 3 * (i / 40), 2, 2);
            ref_push(&ref, 0, -100 - 3 * (i % 40), -100 - 3 * (i / 40), 2, 2);
        }
        for (int f = 0; f < 100000 && !rc; f++) {
            const int fr[3][5] = { { 1, 0, 0, INT_MAX, INT_MAX }, { 0, f % 300, (f * 7) % 200, 40 + f % 90, 30 + f % 50 }, { 0, (f * 3) % 500, f % 400, 25, 60 } };
            for (int k = 0; k < 3; k++) {
                rc |= wlrgn_push(&r, fr[k][0], fr[k][1], fr[k][2], fr[k][3], fr[k][4]);
                ref_push(&ref, fr[k][0], fr[k][1], fr[k][2], fr[k][3], fr[k][4]);
            }
            pushes += 3;
            if (r.n > most) most = r.n;
        }
        check(!rc, "a window rebuilt for 100000 frames past rectangles that stay: no request refused");
        check(most <= 4 * (base + 8) + 2 * WLRGN_COMPACT_MIN, "a window rebuilt for 100000 frames: the list stays short");
        total++;
        {
            int bad = 0;                                    /* a coarse grid over the window, a fine one around the rectangles that stay */
            for (int a = -10; a <= 620 && !bad; a += 31) for (int b = -10; b <= 480 && !bad; b += 23)
                if (wlrgn_has(&r, a + 0.5, b + 0.5) != ref_has(&ref, a + 0.5, b + 0.5)) bad = 1;
            for (int a = -230; a <= -90 && !bad; a += 7) for (int b = -150; b <= -50 && !bad; b += 11)
                if (wlrgn_has(&r, a / 2.0, b) != ref_has(&ref, a / 2.0, b)) bad = 1;
            if (bad) { fails++; printf("FAIL a window rebuilt for 100000 frames (%d rectangles that stay): not the reference's region\n", base); }
        }
        bounded(pushes, "a window rebuilt for 100000 frames");
        wlrgn_free(&r);
        ref_free(&ref);
    }
    wlrgn_stat_kept = 0;

    /* an app that never subtracts and adds its rectangles again on every frame */
    rc = 0;
    most = 0;
    for (int f = 0; f < 100000 && !rc; f++) {
        rc |= wlrgn_push(&r, 0, 0, 0, 10, 2);
        rc |= wlrgn_push(&r, 0, 0, 2, 2, 6);
        rc |= wlrgn_push(&r, 0, 8, 2, 2, 6);
        if (r.n > most) most = r.n;
    }
    ref_push(&ref, 0, 0, 0, 10, 2);
    ref_push(&ref, 0, 0, 2, 2, 6);
    ref_push(&ref, 0, 8, 2, 2, 6);
    check(!rc && most <= 2 * WLRGN_COMPACT_MIN + 64, "adds repeated for 100000 frames: no request refused, the list stays short");
    same_points(&r, &ref, -2, 14, "adds repeated");
    bounded(300000, "adds repeated");
    wlrgn_free(&r);
    ref_free(&ref);

    /* an add that holds all there was replaces it (a toolkit's "everything": 0, 0, INT_MAX, INT_MAX) */
    for (int f = 0; f < 100000; f++) {
        wlrgn_push(&r, 0, 3, 3, 4, 4);
        wlrgn_push(&r, 1, 4, 4, 1, 1);
        wlrgn_push(&r, 0, 0, 0, INT_MAX, INT_MAX);
    }
    ref_push(&ref, 0, 0, 0, INT_MAX, INT_MAX);
    check(r.n == 1, "an add that holds everything replaces the list");
    same_points(&r, &ref, -2, 14, "an add that holds everything");
    wlrgn_push(&r, 1, 100, 100, 5, 5);
    wlrgn_push(&r, 1, -50, -50, 20, 20);                    /* touches nothing that was added: not stored */
    check(r.n == 2, "a subtract off the added rectangles is not stored");
    wlrgn_push(&r, 1, -1, -1, INT_MAX, INT_MAX);            /* misses the last row and column */
    check(r.n == 3, "a subtract that leaves an edge is stored");
    has(&r, 2147483646.5, 5, 1, "the edge it leaves");
    has(&r, 2147483645.5, 5, 0, "what it took");
    wlrgn_push(&r, 1, INT_MIN, INT_MIN, INT_MAX, INT_MAX);  /* ends at -1: touches nothing */
    check(r.n == 3, "a subtract that ends before the added rectangles is not stored");
    wlrgn_push(&r, 1, -1, -1, INT_MAX, INT_MAX);
    wlrgn_push(&r, 1, 0, 0, INT_MAX, INT_MAX);
    check(r.n == 0, "a subtract of everything empties the list");
    wlrgn_stat_steps = wlrgn_stat_runs = 0;
    wlrgn_free(&r);
    ref_free(&ref);
}

/* ---- random requests: the region as wlrgn_push keeps it, and one compacted at random moments, against the reference ---- */
static void test_random(void) {
    int compacted = 0, cut = 0;
    for (int seq = 0; seq < 1500; seq++) {
        WlRgn r = { 0 }, c = { 0 };
        Ref ref = { 0 };
        const int wild = seq % 3 == 0, len = seq % 50 == 0 ? rnd_in(600, 2500) : rnd_in(1, 120);
        int rc = 0;
        for (int i = 0; i < len; i++) {
            /* subtracts less often, and small, so the region is not empty most of the time */
            int sub = rnd() % 3 == 0, x = rnd_pos(wild), y = rnd_pos(wild), w = rnd_len(wild), h = rnd_len(wild);
            if (sub && !wild) { w = (w + 1) / 2; h = (h + 1) / 2; }
            rc |= wlrgn_push(&r, sub, x, y, w, h);
            rc |= wlrgn_push(&c, sub, x, y, w, h);
            ref_push(&ref, sub, x, y, w, h);
            if (rnd() % 7 == 0) {
                int before = c.n;
                if (wlrgn_compact(&c)) {
                    compacted++;
                    if (c.n > before / 2) { fails++; printf("FAIL random %d: compacted %d entries to %d\n", seq, before, c.n); }
                    if (c.n && c.op[0].sub) { fails++; printf("FAIL random %d: the first entry is a subtract\n", seq); }
                    for (int k = 0; k < c.n; k++) {
                        if (c.op[k].w <= 0 || c.op[k].h <= 0) { fails++; printf("FAIL random %d: entry %d has no size\n", seq, k); break; }
                        if (c.op[k].w == INT_MAX && c.op[k].x != 0) cut++;
                    }
                } else if (c.n != before) { fails++; printf("FAIL random %d: a refused compaction changed the list\n", seq); }
            }
            if (len <= 120 && i % 32 == 31 && (!same_points(&r, &ref, -3, 17, "random, kept") || !same_points(&c, &ref, -3, 17, "random, compacted"))) break;
        }
        total++;
        if (rc) { fails++; printf("FAIL random %d: a request was refused\n", seq); }
        same_points(&r, &ref, -3, 17, "random, kept");
        same_points(&c, &ref, -3, 17, "random, compacted");
        /* a copy is the same region, and goes on the same way (set_input_region takes one) */
        WlRgn d = { 0 };
        wlrgn_copy(&d, &c);
        wlrgn_push(&d, 0, 1, 1, 2, 2);
        wlrgn_push(&d, 1, 2, 2, 5, 1);
        ref_push(&ref, 0, 1, 1, 2, 2);
        ref_push(&ref, 1, 2, 2, 5, 1);
        same_points(&d, &ref, -3, 17, "random, a copy");
        wlrgn_free(&d);
        wlrgn_free(&r);
        wlrgn_free(&c);
        ref_free(&ref);
    }
    total++;
    if (compacted < 500) { fails++; printf("FAIL random: only %d compactions made a list shorter\n", compacted); }
    check(cut > 0, "random: rectangles wider than an int says were cut");
    total++;
    if (!wlrgn_stat_kept || wlrgn_stat_kept + 100 > (unsigned long long)compacted) {
        fails++;
        printf("FAIL random: %d compactions, %llu of them only dropped entries: both ways should have run\n", compacted, wlrgn_stat_kept);
    }
    wlrgn_stat_kept = 0;
    wlrgn_stat_steps = wlrgn_stat_runs = 0;
}

/* ---- shapes whose rectangles are known ---- */
static void shape(const char *what, const int (*ops)[5], int nops, int pad, int rects) {
    WlRgn r = { 0 };
    Ref ref = { 0 };
    for (int i = 0; i < nops + pad; i++) {                  /* the last request again and again: more entries, the same region */
        const int *o = ops[i < nops ? i : nops - 1];
        wlrgn_push(&r, o[0], o[1], o[2], o[3], o[4]);
        ref_push(&ref, o[0], o[1], o[2], o[3], o[4]);
    }
    char msg[120];
    int done = wlrgn_compact(&r);
    snprintf(msg, sizeof msg, "%s: %d rectangles (compacted %d, %d entries)", what, rects, done, r.n);
    check(done && r.n == rects, msg);
    same_points(&r, &ref, -3, 14, what);
    wlrgn_free(&r);
    ref_free(&ref);
}
static void test_shapes(void) {
    static const int rows[][5] = { { 0, 0, 0, 5, 2 }, { 0, 0, 5, 5, 2 } };                  /* the same span twice, a gap between */
    static const int ring[][5] = { { 0, 0, 0, 9, 9 }, { 1, 3, 3, 3, 3 } };                  /* above, left, right, below the hole */
    static const int ell[][5] = { { 0, 0, 0, 2, 8 }, { 0, 0, 6, 8, 2 }, { 0, 1, 1, 1, 1 } };
    static const int steps[][5] = { { 0, 0, 0, 2, 2 }, { 0, 2, 0, 2, 2 }, { 0, 0, 2, 4, 3 }, { 0, 4, 0, 2, 5 } };   /* joins into one */
    static const int gone[][5] = { { 0, 0, 0, 4, 4 }, { 1, 0, 0, 2, 4 }, { 1, 2, 0, 2, 4 }, { 0, 1, 1, 1, 1 }, { 1, 1, 1, 1, 1 } };
    static const int over[][5] = { { 0, 0, 0, 6, 6 }, { 1, 1, 1, 4, 4 }, { 0, 2, 2, 2, 2 }, { 1, 0, 0, 1, 1 }, { 0, 0, 0, 1, 1 } };
    shape("two rows apart", rows, 2, 12, 2);
    shape("a ring", ring, 2, 12, 4);
    shape("an L", ell, 3, 12, 2);
    shape("pieces of one rectangle", steps, 4, 12, 1);
    shape("all taken away", gone, 5, 12, 0);
    shape("a ring with its middle back", over, 5, 20, 9);
    /* entries that lie inside a later one decide nothing and go, even where the rectangles would be more than the
     * entries: a comb and a pixel are 9 rectangles and 8 requests, and stay those 8 */
    WlRgn r = { 0 };
    Ref ref = { 0 };
    for (int i = 0; i < 16; i++) {                          /* one far away, 8 that the comb's back covers, the back, 6 slits */
        int o[5] = { 0, 50, 50, 1, 1 };
        if (i >= 1 && i <= 8) { o[1] = i; o[2] = 0; }
        else if (i == 9) { o[1] = 0; o[2] = 0; o[3] = 13; o[4] = 2; }
        else if (i > 9) { o[0] = 1; o[1] = 1 + 2 * (i - 10); o[2] = 1; }
        wlrgn_push(&r, o[0], o[1], o[2], o[3], o[4]);
        ref_push(&ref, o[0], o[1], o[2], o[3], o[4]);
    }
    wlrgn_stat_kept = 0;
    check(r.n == 16 && wlrgn_compact(&r) && r.n == 8 && wlrgn_stat_kept == 1 && !r.op[0].sub && r.op[7].sub, "a comb: the entries that count are kept as they are");
    same_points(&r, &ref, -3, 16, "a comb");
    has(&r, 50.5, 50.5, 1, "a comb: the pixel far away");
    wlrgn_push(&r, 0, 20, 20, 3, 3);                        /* and it goes on as a list */
    wlrgn_push(&r, 1, 21, 21, 1, 1);
    ref_push(&ref, 0, 20, 20, 3, 3);
    ref_push(&ref, 1, 21, 21, 1, 1);
    same_points(&r, &ref, -3, 25, "a comb, more requests");
    wlrgn_free(&r);
    ref_free(&ref);
    wlrgn_stat_steps = wlrgn_stat_runs = wlrgn_stat_kept = 0;
}

/* ---- the far ends of int ---- */
static void test_far(void) {
    WlRgn r = { 0 };
    Ref ref = { 0 };
    /* one span from INT_MIN to 2 * INT_MAX: four adds, on x and on y */
    static const int at[][2] = { { INT_MIN, INT_MAX }, { -1, INT_MAX }, { INT_MAX - 1, INT_MAX }, { INT_MAX, INT_MAX } };
    for (int k = 0; k < 3; k++) for (size_t i = 0; i < sizeof at / sizeof *at; i++) {
        wlrgn_push(&r, 0, at[i][0], 2, at[i][1], 3);
        ref_push(&ref, 0, at[i][0], 2, at[i][1], 3);
    }
    check(wlrgn_compact(&r) && r.n == 4, "far: a row as wide as can be is four adds");
    same_points(&r, &ref, -4, 8, "far, a row");
    wlrgn_free(&r);
    ref_free(&ref);
    for (int k = 0; k < 3; k++) for (size_t i = 0; i < sizeof at / sizeof *at; i++) {
        wlrgn_push(&r, 0, 2, at[i][0], 3, at[i][1]);
        ref_push(&ref, 0, 2, at[i][0], 3, at[i][1]);
    }
    check(wlrgn_compact(&r) && r.n == 4, "far: a column as tall as can be is four adds");
    same_points(&r, &ref, -4, 8, "far, a column");
    wlrgn_free(&r);
    ref_free(&ref);
    for (int i = 0; i < 40; i++) {                          /* the square an int says, in strips, and past it */
        static const int strip[][4] = { { INT_MIN, INT_MIN, INT_MAX, INT_MAX }, { INT_MIN, -1, INT_MAX, INT_MAX }, { -1, INT_MIN, INT_MAX, INT_MAX },
            { INT_MAX, 0, INT_MAX, INT_MAX }, { 3, INT_MAX - 1, 9, INT_MAX }, { INT_MAX - 1, INT_MAX - 1, INT_MAX, 1 } };
        for (size_t k = 0; k < sizeof strip / sizeof *strip; k++) {
            wlrgn_push(&r, 0, strip[k][0], strip[k][1], strip[k][2], strip[k][3]);
            ref_push(&ref, 0, strip[k][0], strip[k][1], strip[k][2], strip[k][3]);
        }
    }
    int before = r.n;
    check(wlrgn_compact(&r) && r.n < before, "far: compacted");
    same_points(&r, &ref, -4, 8, "far");
    wlrgn_free(&r);
    ref_free(&ref);

    /* what a subtract leaves beyond INT_MAX starts where no add can: the list is left as it is */
    for (int i = 0; i < 20; i++) {
        wlrgn_push(&r, 0, INT_MAX - 10, 0, INT_MAX, 4);
        wlrgn_push(&r, 1, INT_MAX - 5, 0, 10, 4);
        ref_push(&ref, 0, INT_MAX - 10, 0, INT_MAX, 4);
        ref_push(&ref, 1, INT_MAX - 5, 0, 10, 4);
    }
    before = r.n;
    check(!wlrgn_compact(&r) && r.n == before, "far: a piece no add can say is not compacted");
    same_points(&r, &ref, -4, 8, "far, not compacted");
    has(&r, 2147483651.5, 1, 0, "far: the hole");
    has(&r, 2147483652.5, 1, 1, "far: past the hole");
    wlrgn_free(&r);
    ref_free(&ref);
    wlrgn_stat_steps = wlrgn_stat_runs = 0;
}

/* ---- clients that try to make it grow, or expensive: refused at the limit, never past it, at a bounded cost ---- */
static void hostile(const char *what, void (*gen)(int i, int *op), int must_fail) {
    WlRgn r = { 0 };
    int rc = 0, most = 0, sent = 0;
    for (int i = 0; i < 3 * WLRGN_MAX_OPS && !rc; i++) {
        int op[5];
        gen(i, op);
        rc = wlrgn_push(&r, op[0], op[1], op[2], op[3], op[4]);
        sent++;
        if (r.n > most) most = r.n;
    }
    char msg[160];
    snprintf(msg, sizeof msg, "%s: never past the limit (%d entries at most)", what, most);
    check(most <= WLRGN_MAX_OPS && r.cap <= WLRGN_MAX_OPS, msg);
    if (must_fail) {
        snprintf(msg, sizeof msg, "%s: refused at the limit (rc %d after %d requests, %d entries)", what, rc, sent, r.n);
        check(rc == -1 && r.n == WLRGN_MAX_OPS && sent > WLRGN_MAX_OPS, msg);
        /* and it stays refused, without another try */
        unsigned long long runs = wlrgn_stat_runs;
        int again = 0;
        for (int i = 0; i < 1000; i++) {
            int op[5];
            gen(sent + i, op);
            again |= wlrgn_push(&r, op[0], op[1], op[2], op[3], op[4]) != -1;
        }
        snprintf(msg, sizeof msg, "%s: stays refused, at no cost", what);
        check(!again && wlrgn_stat_runs == runs && r.n == WLRGN_MAX_OPS, msg);
    } else {
        snprintf(msg, sizeof msg, "%s: never refused", what);
        check(!rc, msg);
    }
    bounded((unsigned long long)sent, what);
    wlrgn_free(&r);
}
/* single pixels on a diagonal: as many rectangles as requests */
static void gen_diagonal(int i, int *op) { op[0] = 0; op[1] = 2 * i; op[2] = 2 * i; op[3] = 1; op[4] = 1; }
/* a staircase of tall columns: every one crosses most bands */
static void gen_stairs(int i, int *op) { op[0] = 0; op[1] = 2 * i; op[2] = 0; op[3] = 1; op[4] = 3 * WLRGN_MAX_OPS - i; }
/* columns, then rows taken out of them: the rectangles are the product of both */
static void gen_cross(int i, int *op) {
    if (i < WLRGN_MAX_OPS / 2) { op[0] = 0; op[1] = 2 * i; op[2] = 0; op[3] = 1; op[4] = 4 * WLRGN_MAX_OPS; }
    else { op[0] = 1; op[1] = -5; op[2] = 2 * (i - WLRGN_MAX_OPS / 2) + 1; op[3] = 4 * WLRGN_MAX_OPS; op[4] = 1; }
}
/* tall columns that overlap, in an order that keeps the spans moving, with holes cut in them */
static void gen_churn(int i, int *op) {
    uint32_t v = (uint32_t)i * 2654435761u;
    op[0] = i % 5 == 4;
    op[1] = (int)(v % 40000u) * 3;
    op[2] = (int)((v >> 7) % 30000u);
    op[3] = op[0] ? 2 : 1;
    op[4] = 30000 + (int)((v >> 3) % 30000u);
}
/* single pixels first, more than half of each list that is tried, then tall rectangles one over the other, above
 * them: those are one rectangle in the end, but one that takes n² steps to find. Refused like a region that cannot be
 * made smaller. */
static void gen_tall(int i, int *op) {
    op[0] = 0;
    if (i < WLRGN_MAX_OPS / 4 + 200) { op[1] = 200 + 2 * i; op[2] = 10 * WLRGN_MAX_OPS + 2 * i; op[3] = 1; op[4] = 1; }
    else { op[1] = 0; op[2] = i; op[3] = 100; op[4] = 5 * WLRGN_MAX_OPS; }
}
/* the ends of int, alternating: nothing that joins */
static void gen_far(int i, int *op) {
    op[0] = i % 7 == 6;
    op[1] = i % 2 ? INT_MAX - (i % 4000) * 2 : INT_MIN + (i % 4000) * 2;
    op[2] = i % 3 ? INT_MAX - (i / 2) * 2 : INT_MIN + i * 2;
    op[3] = i % 5 ? 1 : INT_MAX;
    op[4] = i % 11 ? 1 : INT_MAX;
}
/* many requests, few rectangles: the same row painted over and over, never refused */
static void gen_same(int i, int *op) { op[0] = i % 4 == 3; op[1] = (i * 7) % 64; op[2] = (i * 3) % 8; op[3] = 1 + i % 9; op[4] = 1 + i % 3; }

int main(void) {
    /* the case of a browser's content subsurface: an empty region, so the parent gets the pointer */
    WlRgn r = { 0 };
    has(&r, 0, 0, 0, "empty");
    has(&r, 553, 21, 0, "empty");

    /* edges: the right and bottom ones are outside, fractions count */
    wlrgn_push(&r, 0, 16, 13, 100, 50);
    has(&r, 16, 13, 1, "add");
    has(&r, 115.5, 62.5, 1, "add");
    has(&r, 116, 13, 0, "add");
    has(&r, 16, 63, 0, "add");
    has(&r, 15.9, 13, 0, "add");

    /* subtract, then add back: the order decides */
    wlrgn_push(&r, 1, 20, 20, 10, 10);
    has(&r, 25, 25, 0, "subtract");
    has(&r, 19, 25, 1, "subtract");
    wlrgn_push(&r, 0, 22, 22, 2, 2);
    has(&r, 23, 23, 1, "add over subtract");
    has(&r, 25, 25, 0, "add over subtract");

    /* a copy does not depend on the region: the app destroys it right after set_input_region */
    WlRgn c = { 0 };
    total++;
    if (wlrgn_copy(&c, &r)) { fails++; printf("FAIL copy\n"); }
    wlrgn_free(&r);
    has(&c, 23, 23, 1, "copy");
    has(&c, 25, 25, 0, "copy");

    /* copying an empty region over one with rectangles empties it */
    WlRgn e = { 0 };
    wlrgn_copy(&c, &e);
    has(&c, 23, 23, 0, "copy of empty");

    /* negative and huge rectangles; empty ones are nothing */
    wlrgn_push(&c, 0, 5, 5, 0, 10);
    wlrgn_push(&c, 0, 5, 5, -3, 10);
    has(&c, 5, 6, 0, "no size");
    wlrgn_push(&c, 0, INT_MIN, INT_MIN, INT_MAX, INT_MAX);
    wlrgn_push(&c, 0, INT_MAX - 1, INT_MAX - 1, INT_MAX, INT_MAX);
    has(&c, -5, -5, 1, "huge");
    has(&c, 2147483647.5, 2147483647.5, 1, "huge, no overflow");

    /* a row of pixels side by side is one rectangle, however many requests said it */
    wlrgn_free(&c);
    int rc = 0;
    for (int i = 0; i < WLRGN_MAX_OPS + 10 && !rc; i++) rc = wlrgn_push(&c, 0, i, 0, 1, 1);
    check(!rc && c.n <= 2 * WLRGN_COMPACT_MIN, "a row of pixels is compacted");
    has(&c, WLRGN_MAX_OPS + 9.5, 0.5, 1, "a row of pixels");
    has(&c, WLRGN_MAX_OPS + 10, 0.5, 0, "a row of pixels");
    wlrgn_free(&c);
    wlrgn_stat_steps = wlrgn_stat_runs = 0;

    test_refill();
    test_shapes();
    test_random();
    test_far();

    /* the limit */
    hostile("single pixels on a diagonal", gen_diagonal, 1);
    hostile("a staircase of tall columns", gen_stairs, 1);
    hostile("columns with rows taken out", gen_cross, 1);
    hostile("overlapping columns with holes", gen_churn, 1);
    hostile("pixels, then tall rectangles one over the other", gen_tall, 1);
    hostile("the ends of int", gen_far, 1);
    hostile("the same rows painted over", gen_same, 0);

    printf("wlregion: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
