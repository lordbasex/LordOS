/* wlregion.h — a wl_region as the list of add/subtract requests that made it. A point is inside if
 * the last rectangle holding it was an add. Used for wl_surface.set_input_region: an app can give
 * a surface no input at all, and the pointer then goes to what is below it.
 *
 * The list stays short for an app that keeps one wl_region for its whole life and rebuilds it on
 * every frame (subtract everything, add the new rectangles: Android's composer does), without
 * changing which points are inside:
 *   - a subtract that holds every rectangle added so far empties the list; one that touches none of
 *     them is not stored; an add that holds them all replaces the list (O(1), from the adds'
 *     bounding box);
 *   - when the list reaches a length where it is worth it (WLRGN_COMPACT_MIN, then twice what the
 *     last attempt left, at the latest WLRGN_MAX_OPS), wlrgn_compact() drops the entries that lie
 *     inside a later one (they decide no point), works out the rectangles the region really is
 *     and, if they are at most half as many, they become the list, as adds; if that cannot be done
 *     but the entries left are at most half, those are the list.
 * Only a region that is still at WLRGN_MAX_OPS after that is refused.
 *
 * The cost, for a client that tries to make it expensive. The list never has more than
 * WLRGN_MAX_OPS entries. One compaction of n entries is one pass over them, a sort (O(n log n)) and
 * a sweep that stops after WLRGN_COMPACT_STEPS * n counted steps (a step is one loop turn, one moved array element or
 * one binary search of at most 15 probes) or as soon as the result has more than n / 2 rectangles
 * (the exact result can have n² / 4), with seven allocations of O(n) in all. So one request costs at
 * most O(n log n) with n <= 16384, never n². Attempts come in runs: a run starts from a list of at
 * most half the first attempt's length (a result was taken, which is at most half of what it came
 * from, or the list was emptied), every failed attempt at least doubles the length of the next one
 * (only the last, at WLRGN_MAX_OPS, may come sooner), and a failure at WLRGN_MAX_OPS is final:
 * "full", every later request is refused in O(1) until one empties the list. So a run that ends
 * with an attempt at length n took at least n / 2 requests and cost, all its attempts together, at
 * most 3 * WLRGN_COMPACT_STEPS * n steps plus the sorts: O(WLRGN_COMPACT_STEPS + log n) per request
 * on average, whatever the client sends. A region the sweep cannot finish within its steps is
 * treated as one that cannot be made smaller.
 *
 * Coordinates are the client's: any int, and a rectangle's far edge (x + w) goes up to 2 * INT_MAX.
 * All edge arithmetic is 64-bit. */
#ifndef LORD_WLREGION_H
#define LORD_WLREGION_H

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WLRGN_MAX_OPS 16384         /* a shaped window has hundreds; a client can't make it grow forever */
#define WLRGN_COMPACT_MIN 256       /* the shortest list worth compacting */
#define WLRGN_COMPACT_STEPS 128     /* steps a compaction may take, per entry of the list: about 10 ms at WLRGN_MAX_OPS */

typedef struct { int sub, x, y, w, h; } WlRgnOp;
typedef struct {
    WlRgnOp *op;
    int n, cap;
    int next;                       /* the length at which a compaction is tried (0: WLRGN_COMPACT_MIN) */
    int full;                       /* at WLRGN_MAX_OPS and it cannot be made smaller */
    int64_t bx0, by0, bx1, by1;     /* with n > 0: a box that holds every add of the list (it may be larger) */
} WlRgn;

#ifdef WLRGN_STATS                  /* for tests/wlregion_test.c: the steps every compaction counted, how many ran, how many kept entries as they were */
static unsigned long long wlrgn_stat_steps, wlrgn_stat_runs, wlrgn_stat_kept;
#endif

static inline void wlrgn_free(WlRgn *r) {
    free(r->op);
    *r = (WlRgn){ 0 };
}

/* ---- compaction ---- */

typedef struct { int64_t y; int op, end; } WlRgnEv;         /* a rectangle's top (end 0) or bottom edge */
typedef struct { int64_t a, b; } WlRgnSpan;                 /* [a, b) on x */
typedef struct { int64_t x0, y0, x1, y1; } WlRgnBox;

/* By y. At the same y the bottoms first, the latest entry first, then the tops, the earliest first: rectangles of one
 * row leave the sorted list of crossing entries from its end and join it at its end, with nothing to move. */
static inline int wlrgn_ev_cmp(const void *pa, const void *pb) {
    const WlRgnEv *a = pa, *b = pb;
    if (a->y != b->y) return a->y < b->y ? -1 : 1;
    if (a->end != b->end) return b->end - a->end;
    return a->end ? (a->op < b->op) - (a->op > b->op) : (a->op > b->op) - (a->op < b->op);
}

/* The spans s[0, n) (sorted, apart from each other) with [a, b) added or taken away. Returns the new count: at most
 * n + 1, which the caller has room for. */
static inline int wlrgn_span_apply(WlRgnSpan *s, int n, int sub, int64_t a, int64_t b, long *steps) {
    /* i: the first span that ends after a (for an add: at or after it, so spans that touch join);
     * j: the first span that starts at or after b (for an add: after it). The spans before i start before a too. */
    int lo = 0, hi = n;
    while (lo < hi) {
        int m = lo + (hi - lo) / 2;
        if (sub ? s[m].b <= a : s[m].b < a) lo = m + 1; else hi = m;
    }
    const int i = lo;
    hi = n;
    while (lo < hi) {
        int m = lo + (hi - lo) / 2;
        if (sub ? s[m].a < b : s[m].a <= b) lo = m + 1; else hi = m;
    }
    const int j = lo;
    WlRgnSpan rep[2];
    int nrep = 0;
    if (sub) {
        if (i == j) { (*steps)++; return n; }
        if (s[i].a < a) rep[nrep++] = (WlRgnSpan){ s[i].a, a };
        if (s[j - 1].b > b) rep[nrep++] = (WlRgnSpan){ b, s[j - 1].b };
    } else {
        if (i < j) {
            if (s[i].a < a) a = s[i].a;
            if (s[j - 1].b > b) b = s[j - 1].b;
        }
        rep[nrep++] = (WlRgnSpan){ a, b };
    }
    /* s[i, j) becomes rep[0, nrep) */
    if (j - i != nrep) memmove(s + i + nrep, s + j, (size_t)(n - j) * sizeof *s);
    for (int k = 0; k < nrep; k++) s[i + k] = rep[k];
    *steps += 1 + (n - j);
    return n - (j - i) + nrep;
}

/* [a, b) as pieces an add can say: a start that is an int and a length of at most INT_MAX. Up to 4 (b - a is below
 * 3 * INT_MAX + 2). 0: it has none, a span that starts beyond INT_MAX (what a subtract left of an add out there). */
static inline int wlrgn_cut(int64_t a, int64_t b, int (*out)[2]) {
    int k = 0;
    while (b - a > INT_MAX) {               /* so a < b - INT_MAX <= INT_MAX */
        out[k][0] = (int)a;
        out[k][1] = INT_MAX;
        k++;
        a += INT_MAX;
    }
    if (a > INT_MAX) {
        if (!k) return 0;
        a = INT_MAX;                        /* over the piece before, which reaches back to b - INT_MAX <= INT_MAX at least */
    }
    out[k][0] = (int)a;
    out[k][1] = (int)(b - a);
    return k + 1;
}

/* The rectangles the entries in[0, k) are, as adds: at most lim of them, in *out (malloc; NULL for none) and *nout,
 * their bounding box in bb. 0: more than lim, more steps than the budget, no memory, or a piece no add can say. */
static inline int wlrgn_sweep(const WlRgnOp *in, int k, int lim, long budget, long *steps, WlRgnOp **out, int *nout, int64_t *bb) {
    int ok = 0;
    WlRgnEv *ev = malloc((size_t)k * 2 * sizeof *ev);
    int *act = malloc((size_t)k * sizeof *act);                         /* the entries that cross the band, in list order */
    WlRgnSpan *cur = malloc(((size_t)k + 1) * sizeof *cur), *prev = malloc(((size_t)k + 1) * sizeof *prev);
    WlRgnBox *box = malloc(((size_t)lim + 1) * sizeof *box);
    WlRgnOp *op = NULL;
    if (!ev || !act || !cur || !prev || !box) goto out;
    for (int i = 0; i < k; i++) {
        ev[2 * i] = (WlRgnEv){ in[i].y, i, 0 };
        ev[2 * i + 1] = (WlRgnEv){ (int64_t)in[i].y + in[i].h, i, 1 };
    }
    qsort(ev, (size_t)k * 2, sizeof *ev, wlrgn_ev_cmp);

    int na = 0, np = 0, nbox = 0, first = 0, banded = 0;    /* first: where the band above's boxes start */
    int64_t above = 0;                                      /* the band above's bottom edge */
    for (int e = 0; e < 2 * k;) {
        const int64_t y = ev[e].y;
        for (; e < 2 * k && ev[e].y == y; e++) {            /* the entries that start or end here */
            int id = ev[e].op, lo = 0, hi = na;
            while (lo < hi) {
                int m = lo + (hi - lo) / 2;
                if (act[m] < id) lo = m + 1; else hi = m;
            }
            if (ev[e].end) {                                /* its top came before (h > 0), so it is there */
                if (lo >= na || act[lo] != id) goto out;
                memmove(act + lo, act + lo + 1, (size_t)(na - lo - 1) * sizeof *act);
                na--;
            } else {
                memmove(act + lo + 1, act + lo, (size_t)(na - lo) * sizeof *act);
                act[lo] = id;
                na++;
            }
            *steps += 1 + (na - lo);
            if (*steps > budget) goto out;
        }
        if (!na || e >= 2 * k) continue;                    /* nothing crosses the band below this edge */
        const int64_t y2 = ev[e].y;
        int nc = 0;                                         /* the band's spans: the entries in order, the last one wins */
        for (int i = 0; i < na; i++) {
            const WlRgnOp *o = &in[act[i]];
            nc = wlrgn_span_apply(cur, nc, o->sub, o->x, (int64_t)o->x + o->w, steps);
            if (*steps > budget) goto out;
        }
        *steps += nc;
        if (banded && above == y && nc == np && !memcmp(cur, prev, (size_t)nc * sizeof *cur)) {
            for (int i = 0; i < nc; i++) box[first + i].y1 = y2;    /* the same spans as right above: those grow down */
        } else {
            if (nc > lim - nbox) goto out;
            first = nbox;
            for (int i = 0; i < nc; i++) box[nbox++] = (WlRgnBox){ cur[i].a, y, cur[i].b, y2 };
            WlRgnSpan *t = cur;
            cur = prev;
            prev = t;
            np = nc;
        }
        banded = 1;
        above = y2;
    }

    /* as adds: a box no int says in one piece is cut */
    int total = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {
            if (total > lim) goto out;
            if (total && !(op = malloc((size_t)total * sizeof *op))) goto out;
            total = 0;
        }
        for (int i = 0; i < nbox; i++) {
            int xs[4][2], ys[4][2];
            const int nx = wlrgn_cut(box[i].x0, box[i].x1, xs), ny = wlrgn_cut(box[i].y0, box[i].y1, ys);
            if (!nx || !ny) goto out;
            if (pass) for (int a = 0; a < nx; a++) for (int b = 0; b < ny; b++)
                op[total + a * ny + b] = (WlRgnOp){ 0, xs[a][0], ys[b][0], xs[a][1], ys[b][1] };
            total += nx * ny;
        }
    }
    for (int i = 0; i < nbox; i++) {
        if (!i || box[i].x0 < bb[0]) bb[0] = box[i].x0;
        if (!i || box[i].y0 < bb[1]) bb[1] = box[i].y0;
        if (!i || box[i].x1 > bb[2]) bb[2] = box[i].x1;
        if (!i || box[i].y1 > bb[3]) bb[3] = box[i].y1;
    }
    *out = op;
    *nout = total;
    ok = 1;
out:
    free(ev);
    free(act);
    free(cur);
    free(prev);
    free(box);
    return ok;
}

/* The list becomes shorter, if it can be at most half as long. First the entries that count: one that lies wholly
 * inside a later one never decides a point (the later one does), so going from the last entry back, each entry inside
 * the largest seen so far is dropped, and so are the subtracts left with no add before them. For a region that is
 * rebuilt on every frame behind a rectangle its subtract does not reach, that leaves the rectangles that stay, the
 * last subtract and the last frame. Then the sweep, over those: the rectangles the region is, as adds. If the sweep
 * gives up but the entries that count are few enough, they are the list. 1: done; 0: the list is as it was. The cost is
 * in the note at the top. */
static inline int wlrgn_compact(WlRgn *r) {
    const int n = r->n, lim = n / 2;
    if (n < 2 || n > WLRGN_MAX_OPS) return 0;
    long steps = n;
    int ok = 0;
    WlRgnOp *in = malloc((size_t)n * sizeof *in);
    if (!in) goto out;
    int p = n;                                              /* in[p, n): the entries that count, in order */
    int64_t lx0 = 0, ly0 = 0, lx1 = 0, ly1 = 0, larea = 0;  /* the largest of the entries after this one */
    for (int i = n - 1; i >= 0; i--) {
        const WlRgnOp *o = &r->op[i];
        const int64_t x0 = o->x, y0 = o->y, x1 = x0 + o->w, y1 = y0 + o->h, area = (int64_t)o->w * o->h;
        if (larea && x0 >= lx0 && y0 >= ly0 && x1 <= lx1 && y1 <= ly1) continue;
        in[--p] = *o;
        if (area > larea) { lx0 = x0; ly0 = y0; lx1 = x1; ly1 = y1; larea = area; }
    }
    while (p < n && in[p].sub) p++;
    const int k = n - p;
    WlRgnOp *op = NULL;
    int nop = 0;
    int64_t bb[4] = { r->bx0, r->by0, r->bx1, r->by1 };
    if (!k || wlrgn_sweep(in + p, k, lim, (long)n * WLRGN_COMPACT_STEPS, &steps, &op, &nop, bb)) {
        free(in);
        in = NULL;
    } else if (k <= lim) {                                  /* the entries that count, as they are; the box still holds their adds */
        memmove(in, in + p, (size_t)k * sizeof *in);
        op = in;
        in = NULL;
        nop = k;
#ifdef WLRGN_STATS
        wlrgn_stat_kept++;
#endif
    } else goto out;
    free(r->op);
    r->op = op;
    r->n = nop;
    r->cap = nop;                                           /* a longer allocation is only not used */
    r->bx0 = bb[0]; r->by0 = bb[1]; r->bx1 = bb[2]; r->by1 = bb[3];
    ok = 1;
out:
#ifdef WLRGN_STATS
    wlrgn_stat_steps += (unsigned long long)steps;
    wlrgn_stat_runs++;
#endif
    free(in);
    return ok;
}

/* -1: too many rectangles or no memory (the region is as it was) */
static inline int wlrgn_push(WlRgn *r, int sub, int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    const int64_t x0 = x, y0 = y, x1 = x0 + w, y1 = y0 + h;
    if (r->n) {
        if (x0 <= r->bx0 && y0 <= r->by0 && x1 >= r->bx1 && y1 >= r->by1) r->n = r->next = r->full = 0;    /* it holds all that was added */
        else if (sub && (x0 >= r->bx1 || x1 <= r->bx0 || y0 >= r->by1 || y1 <= r->by0)) return 0;
    }
    if (r->n >= (r->next ? r->next : WLRGN_COMPACT_MIN)) {
        if (r->full) return -1;
        if (wlrgn_compact(r)) r->next = 2 * r->n + WLRGN_COMPACT_MIN;           /* n is at most WLRGN_MAX_OPS / 2 now */
        else if (r->n >= WLRGN_MAX_OPS) { r->full = 1; return -1; }
        else r->next = 2 * r->n;
        if (r->next > WLRGN_MAX_OPS) r->next = WLRGN_MAX_OPS;
    }
    if (!r->n && sub) return 0;                                                 /* nothing to take from */
    if (r->n == r->cap) {
        int cap = r->cap ? r->cap * 2 : 8;
        if (cap > WLRGN_MAX_OPS) cap = WLRGN_MAX_OPS;
        WlRgnOp *op = realloc(r->op, (size_t)cap * sizeof *op);
        if (!op) return -1;
        r->op = op;
        r->cap = cap;
    }
    if (!sub) {
        if (!r->n || x0 < r->bx0) r->bx0 = x0;
        if (!r->n || y0 < r->by0) r->by0 = y0;
        if (!r->n || x1 > r->bx1) r->bx1 = x1;
        if (!r->n || y1 > r->by1) r->by1 = y1;
    }
    r->op[r->n++] = (WlRgnOp){ sub, x, y, w, h };
    return 0;
}

/* dst becomes a copy of src. -1: no memory, dst is left as it was. */
static inline int wlrgn_copy(WlRgn *dst, const WlRgn *src) {
    WlRgnOp *op = NULL;
    if (src->n) {
        op = malloc((size_t)src->n * sizeof *op);
        if (!op) return -1;
        memcpy(op, src->op, (size_t)src->n * sizeof *op);
    }
    free(dst->op);
    *dst = *src;
    dst->op = op;
    dst->cap = src->n;
    return 0;
}

static inline int wlrgn_has(const WlRgn *r, double x, double y) {
    for (int i = r->n - 1; i >= 0; i--) {
        const WlRgnOp *o = &r->op[i];
        if (x >= o->x && y >= o->y && x < (double)o->x + o->w && y < (double)o->y + o->h) return !o->sub;
    }
    return 0;
}

#endif
