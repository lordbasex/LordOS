/* backup_workers_test.c — backup/workers.c (docs/BACKUP-JOBS.md 17.6): bkw_next against the rules written the plain way, one by one
 * (law), over every mix of 6 destinations and over random days of work, where nobody may wait for ever. */
#include "../src/backup/workers.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long checks, failed;
static void ok(int c, const char *what) { checks++; if (!c && ++failed < 20) printf("  FAIL %s\n", what); }

static unsigned long long seed = 88172645463325252ULL;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)((seed >> 11) % n); }

/* ---- the rules ---- */

static int together(const BkwItem *a, const BkwItem *b) {               /* may they work at once? */
    if (a->dest == b->dest) return 0;
    const BkGroup *x = a->g, *y = b->g;
    int ux = !x || x->unknown, uy = !y || y->unknown;
    if (ux && uy) return 0;
    if (!x || !y) return 1;
    if (x->account[0] && !strcmp(x->account, y->account)) return 0;
    for (int i = 0; i < x->n; i++) for (int j = 0; j < y->n; j++) if (x->disk[i] == y->disk[j]) return 0;
    return 1;
}
static int wants(const BkwItem *a) { return !a->busy && (a->kind || a->asked || a->due); }
static long long rank(const BkwItem *a) {                               /* less is first */
    long long k = a->kind == BKW_RESTORE ? 0 : a->kind == BKW_DELETE ? 1 : a->asked ? 2 : 3;
    return k * 1000000000LL + (a->asked ? a->asked : (long long)a->due);
}

static int first(const BkwItem *v, int a, int b) { return rank(&v[a]) != rank(&v[b]) ? rank(&v[a]) < rank(&v[b]) : a < b; }

/* what must be true of any answer; NULL if it is */
static const char *law(const BkwItem *v, int n, int limit, int got, int aside) {
    int busy = 0;
    for (int i = 0; i < n; i++) if (v[i].busy) busy++;
    if (got < -1 || got >= n || aside < -1 || aside >= n) return "out of range";
    if (got < 0) {
        if (aside >= 0) return "nobody goes, and one steps aside";
        for (int i = 0; i < n; i++) {                                   /* a place is free, and somebody nobody is in the way of */
            if (!wants(&v[i]) || busy >= limit) continue;
            int free = 1;
            for (int j = 0; j < n; j++) if (j != i && (v[j].busy || (wants(&v[j]) && first(v, j, i))) && !together(&v[i], &v[j])) free = 0;
            if (free) return "one could go and nobody does";
        }
        for (int i = 0; i < n; i++) {                                   /* a restore doesn't wait for backups that answer */
            if (!wants(&v[i]) || v[i].kind != BKW_RESTORE) continue;
            int lead = 1, other = 0, told = 0;
            for (int j = 0; j < n; j++) {
                if (j != i && wants(&v[j]) && v[j].kind == BKW_RESTORE && first(v, j, i)) lead = 0;
                if (v[j].busy && (v[j].kind != BKW_BACKUP || (v[j].held & BKW_SILENT))) other = 1;
                if (v[j].busy && v[j].told) told = 1;
            }
            if (lead && !other && !told) return "a restore waits for a backup";
        }
        return NULL;
    }
    if (!wants(&v[got])) return "it doesn't want to, or it works already";
    if (aside < 0) {
        if (busy >= limit) return "too many at once";
        for (int j = 0; j < n; j++) if (v[j].busy && !together(&v[got], &v[j])) return "two on one disk, destination or account";
        for (int j = 0; j < n; j++) {                                   /* nobody before it could have gone */
            if (j == got || !wants(&v[j]) || !first(v, j, got)) continue;
            int way = 0;
            for (int k = 0; k < n; k++) if (k != j && (v[k].busy || (wants(&v[k]) && first(v, k, j))) && !together(&v[j], &v[k])) way = 1;
            if (!way) return "out of turn";
            /* and if it waits for a disk that will be free, its disks are kept for it */
            int busyway = 0, held = 0;
            for (int k = 0; k < n; k++) if (v[k].busy && !together(&v[j], &v[k])) { busyway = 1; if (v[k].held) held = 1; }
            if (busyway && !held && !together(&v[j], &v[got])) {
                int behind = 0;
                for (int k = 0; k < n; k++) if (k != j && wants(&v[k]) && first(v, k, j) && !together(&v[j], &v[k])) behind = 1;
                if (!behind) return "passed over one that waits for a disk";
            }
        }
        return NULL;
    }
    if (v[got].kind != BKW_RESTORE) return "one steps aside for something else than a restore";
    if (!v[aside].busy || v[aside].kind != BKW_BACKUP) return "one that steps aside isn't a backup that works";
    if (v[aside].told) return "told twice";
    if (!together(&v[got], &v[aside])) return NULL;
    if (busy < limit) return "one steps aside and there was a place";
    if (v[aside].held & BKW_SILENT) return "one that doesn't answer was told to make a place";
    for (int j = 0; j < n; j++) {
        if (v[j].busy && !together(&v[got], &v[j])) return "one steps aside, and its disk is still taken";
        if (v[j].busy > v[aside].busy && v[j].kind == BKW_BACKUP && !v[j].told && !(v[j].held & BKW_SILENT)) return "not the last that started";
    }
    return NULL;
}

static int ask(const BkwItem *v, int n, int limit, int *aside) {
    int r = bkw_next(v, n, limit, aside);
    const char *bad = law(v, n, limit > BKW_MAX ? BKW_MAX : limit, r, *aside);
    checks++;
    if (bad && ++failed < 20) {
        printf("  FAIL %s: gave %d, aside %d, of\n", bad, r, *aside);
        for (int i = 0; i < n; i++) printf("       %d: kind %d dest %d asked %d busy %d told %d held %d due %ld disks %d first %lu unknown %d\n", i, v[i].kind, v[i].dest, v[i].asked, v[i].busy, v[i].told, v[i].held,
                                           (long)v[i].due, v[i].g ? v[i].g->n : -1, v[i].g ? (unsigned long)v[i].g->disk[0] : 0, v[i].g ? v[i].g->unknown : 1);
    }
    return r;
}

/* ---- what the document says, case by case ---- */

static BkGroup A = { 0, 1, { 1 }, "" }, B = { 0, 1, { 2 }, "" }, C = { 0, 1, { 3 }, "" }, D = { 0, 1, { 4 }, "" }, AB = { 0, 2, { 1, 2 }, "" }, U = { 1, 0, { 0 }, "" }, X = { 0, 0, { 0 }, "onedrive:ana" }, Y = { 0, 0, { 0 }, "onedrive:luz" };
#define IT(...) { __VA_ARGS__ }
#define ASK(lim, want, waside, what, ...) do { const BkwItem v_[] = { __VA_ARGS__ }; int a_, r_ = ask(v_, (int)(sizeof v_ / sizeof *v_), lim, &a_); ok(r_ == (want) && a_ == (waside), what); } while (0)
#define BUSY(d, gr, t) IT(.dest = d, .busy = t, .due = 1, .g = gr)
#define DUE(d, gr, t) IT(.dest = d, .due = t, .g = gr)
#define ASKED(d, gr, t) IT(.dest = d, .asked = t, .g = gr)
#define REST(d, gr, t) IT(.kind = BKW_RESTORE, .dest = d, .asked = t, .g = gr)
static void test_cases(void) {
    int a;
    ok(bkw_next(NULL, 0, 3, &a) == -1 && a == -1, "nobody");
    static BkwItem many[BKW_ITEMS + 1];
    many[0] = (BkwItem)DUE(1, &A, 1);
    ok(bkw_next(many, BKW_ITEMS, 3, &a) == 0 && bkw_next(many, BKW_ITEMS + 1, 3, &a) == -1, "more than it can look at: nothing is started");
    ASK(3, -1, -1, "nothing to do", IT(.dest = 1, .g = &A));
    ASK(0, -1, -1, "no place at all", DUE(1, &A, 5));
    ASK(3, 1, -1, "what is due: the one that waits longest", DUE(1, &A, 9), DUE(2, &B, 5));
    ASK(3, 1, -1, "asked for before due", DUE(1, &A, 1), ASKED(2, &B, 7));
    ASK(3, 1, -1, "asked for in order", ASKED(1, &A, 8), ASKED(2, &B, 7));
    ASK(3, 2, -1, "a restore before a delete and the rest", ASKED(1, &A, 1), IT(.kind = BKW_DELETE, .dest = 2, .asked = 2, .g = &B), REST(3, &C, 9));
    ASK(3, 1, -1, "a delete before what was asked for", ASKED(1, &A, 1), IT(.kind = BKW_DELETE, .dest = 2, .asked = 2, .g = &B));
    ASK(3, 2, -1, "the group is busy: the next one", BUSY(1, &A, 1), DUE(2, &A, 3), DUE(3, &B, 4));
    ASK(3, -1, -1, "three at most", BUSY(1, &A, 1), BUSY(2, &B, 2), BUSY(3, &C, 3), DUE(4, &D, 1));
    ASK(99, -1, -1, "whatever is asked for", BUSY(1, &A, 1), BUSY(2, &B, 2), BUSY(3, &C, 3), DUE(4, &D, 1));
    ASK(3, -1, -1, "two accounts of one", BUSY(1, &X, 1), DUE(2, &X, 1));
    ASK(3, 1, -1, "two accounts", BUSY(1, &X, 1), DUE(2, &Y, 1));
    ASK(3, -1, -1, "two unknown", BUSY(1, &U, 1), DUE(2, &U, 1));
    ASK(3, -1, -1, "no group is unknown", BUSY(1, &U, 1), DUE(2, NULL, 1));
    ASK(3, 1, -1, "unknown, and one that is known", BUSY(1, &U, 1), DUE(2, &A, 1));
    ASK(3, -1, -1, "one destination, with other disks than before", BUSY(1, &A, 1), DUE(1, &B, 1));
    ASK(3, 1, 0, "a restore, and its disk is copying", BUSY(1, &A, 1), REST(2, &A, 1));
    ASK(3, 1, 0, "from the same destination", BUSY(1, &A, 1), REST(1, &A, 1));
    ASK(3, 3, 1, "a restore, and three that work: the last to start", BUSY(1, &A, 1), BUSY(2, &B, 3), BUSY(3, &C, 2), REST(4, &D, 1));
    ASK(3, 3, 0, "its disk, and not the last", BUSY(1, &A, 1), BUSY(2, &B, 3), BUSY(3, &C, 2), REST(4, &A, 1));
    ASK(3, 3, 2, "not one that doesn't answer", BUSY(1, &A, 1), IT(.dest = 2, .busy = 3, .held = BKW_SILENT, .g = &B), BUSY(3, &C, 2), REST(4, &D, 1));
    ASK(3, 3, 1, "one that is paused can", BUSY(1, &A, 1), IT(.dest = 2, .busy = 3, .held = BKW_PAUSED, .g = &B), BUSY(3, &C, 2), REST(4, &D, 1));
    ASK(3, -1, -1, "told once", IT(.dest = 1, .busy = 1, .told = 1, .g = &A), REST(2, &A, 1));
    ASK(3, 2, -1, "and meanwhile another disk goes", IT(.dest = 1, .busy = 1, .told = 1, .g = &A), REST(2, &A, 1), DUE(3, &B, 1));
    ASK(3, -1, -1, "a place that will be free is that restore's", BUSY(1, &A, 1), BUSY(2, &B, 2), IT(.dest = 3, .busy = 3, .told = 1, .g = &C), REST(4, &D, 1));
    ASK(3, 4, 1, "a second restore has its own", BUSY(1, &A, 1), BUSY(2, &B, 2), IT(.dest = 3, .busy = 3, .told = 1, .g = &C), REST(4, &D, 1), REST(5, NULL, 2));
    ASK(3, 4, 2, "and the place of the one with its disk isn't for the second", IT(.dest = 1, .busy = 1, .told = 1, .g = &A), BUSY(2, &B, 2), BUSY(3, &C, 3), REST(4, &A, 1), REST(5, &D, 2));
    ASK(3, -1, -1, "a restore waits for a restore", IT(.kind = BKW_RESTORE, .dest = 1, .busy = 1, .g = &A), REST(2, &A, 1));
    ASK(3, 2, 0, "two in the way: the first", BUSY(1, &A, 1), IT(.dest = 2, .busy = 2, .told = 1, .g = &B), REST(3, &AB, 1));
    ASK(3, -1, -1, "nobody is told in vain", BUSY(1, &A, 1), IT(.kind = BKW_DELETE, .dest = 2, .busy = 2, .g = &B), REST(3, &AB, 1));
    ASK(3, -1, -1, "one that waits for two disks isn't passed over", BUSY(1, &A, 1), DUE(2, &AB, 1), DUE(3, &B, 2));
    ASK(3, 2, -1, "but it is when what it waits for doesn't answer", IT(.dest = 1, .busy = 1, .held = BKW_SILENT, .g = &A), DUE(2, &AB, 1), DUE(3, &B, 2));
    ASK(3, 2, -1, "or is paused", IT(.dest = 1, .busy = 1, .held = BKW_PAUSED, .g = &A), DUE(2, &AB, 1), ASKED(3, &B, 2));
    ASK(3, -1, -1, "three that don't answer", IT(.dest = 1, .busy = 1, .held = 2, .g = &A), IT(.dest = 2, .busy = 2, .held = 2, .g = &B), IT(.dest = 3, .busy = 3, .held = 2, .g = &C), REST(4, &D, 1));
}

/* ---- every mix of 6 destinations: what each one is doing, over some layouts of disks ---- */

static void test_every(void) {
    static const BkGroup *const lay[][6] = { { &A, &B, &C, &D, &X, &Y }, { &A, &A, &B, &B, &AB, &C }, { &U, NULL, &A, &AB, &B, &X }, { &AB, &A, &B, &C, &C, &U } };
    enum { NONE, WDUE, WASKED, WRESTORE, WDELETE, RUNS, RUNS_TOLD, RUNS_SILENT, RUNS_RESTORE, STATES };
    long mixes = 0;
    for (size_t l = 0; l < sizeof lay / sizeof *lay; l++) for (long m = 0; m < 531441; m++) {          /* 9^6 */
        BkwItem v[6];
        long x = m;
        int busy = 0, legal = 1, a;
        memset(v, 0, sizeof v);
        for (int i = 0; i < 6; i++, x /= STATES) {
            int s = (int)(x % STATES);
            v[i].dest = i; v[i].g = lay[l][i];
            if (s == WDUE) v[i].due = 10 + (i * 5) % 6;
            if (s == WASKED || s == WRESTORE || s == WDELETE) v[i].asked = 1 + (i * 5) % 6;
            v[i].kind = s == WRESTORE || s == RUNS_RESTORE ? BKW_RESTORE : s == WDELETE ? BKW_DELETE : BKW_BACKUP;
            if (s >= RUNS) { v[i].busy = 1 + (i * 5) % 6; busy++; }
            v[i].told = s == RUNS_TOLD;
            v[i].held = s == RUNS_SILENT ? BKW_SILENT : 0;
            for (int j = 0; j < i && s >= RUNS; j++) if (v[j].busy && !together(&v[i], &v[j])) legal = 0;
        }
        if (busy > 3 || !legal) continue;
        mixes++;
        ask(v, 6, 3, &a);
    }
    printf("  every mix: %ld\n", mixes);
}

/* ---- days of work: things are asked for and fall due for ever, workers take their time, stop when they are told, are
 * paused or go silent for a while. law() at each step, never more than three nor two on one disk, and a limit to waiting ---- */

static long longest;
static void day(int stalls) {
    enum { N = 14 };                                /* 8 destinations with a backup each, and 6 more for restores and deletes */
    static BkGroup g[8];
    BkwItem v[N];
    long since[N], left[N], until[N], late = 0;
    int order = 0, started = 0;
    memset(v, 0, sizeof v);
    for (int i = 0; i < 8; i++) {
        memset(&g[i], 0, sizeof g[i]);
        unsigned k = rnd(10);
        if (k == 0) g[i].unknown = 1;
        else if (k == 1) snprintf(g[i].account, sizeof g[i].account, "a%u", rnd(2));
        else { g[i].n = 1 + (rnd(3) == 0) + (rnd(6) == 0); for (int j = 0; j < g[i].n; j++) g[i].disk[j] = 1 + rnd(5); }
        v[i].dest = i; v[i].g = &g[i];
    }
    for (int i = 0; i < N; i++) since[i] = left[i] = until[i] = 0;
    for (long now = 1; now < 6000; now++) {
        for (int i = 0; i < N; i++) {
            if (v[i].busy) {
                if (v[i].held && now >= until[i]) v[i].held = 0;
                if (stalls && !v[i].held && rnd(150) == 0) { v[i].held = 1 + (int)rnd(2); until[i] = now + 1 + rnd(60); }
                if (v[i].held & BKW_SILENT) continue;
                if (v[i].told ? rnd(3) == 0 : !v[i].held && --left[i] <= 0) {
                    int again = v[i].told;          /* it stepped aside: it goes on later, with its turn */
                    v[i].busy = v[i].told = v[i].held = 0;
                    if (!again) { v[i].asked = 0; v[i].due = 0; if (i >= 8) v[i].kind = 0; }
                    since[i] = now;
                }
            } else if (i < 8 ? !v[i].asked && !v[i].due : !v[i].kind) {
                if (i < 8 && rnd(20) == 0) { if (rnd(6)) v[i].due = now; else v[i].asked = ++order; since[i] = now; }
                if (i >= 8 && rnd(400) == 0) { v[i].kind = rnd(3) ? BKW_RESTORE : BKW_DELETE; v[i].dest = (int)rnd(8); v[i].g = &g[v[i].dest]; v[i].asked = ++order; since[i] = now; }
            }
        }
        for (int turn = 0;; turn++) {
            int a, r = ask(v, N, 3, &a);
            if (r < 0) break;
            if (turn > 2 * N) { ok(0, "it never says that it is all"); break; }
            if (a >= 0) { v[a].told = 1; continue; }
            v[r].busy = ++started;
            left[r] = 1 + rnd(30);
            if (now - since[r] > late) late = now - since[r];
        }
        int busy = 0;
        for (int i = 0; i < N; i++) for (int j = i; j < N; j++) if (v[i].busy && v[j].busy) { if (i == j) busy++; else ok(together(&v[i], &v[j]), "two on one disk"); }
        ok(busy <= 3, "more than three");
        for (int i = 0; i < N; i++) if (wants(&v[i]) && now - since[i] > late) late = now - since[i];
    }
    if (late > longest) longest = late;
}

/* one on two disks, and on each of them two that are always due: without turns kept it would never go */
static void test_starve(void) {
    BkwItem v[5] = { DUE(0, &AB, 1), DUE(1, &A, 1), DUE(2, &A, 1), DUE(3, &B, 1), DUE(4, &B, 1) };
    long left[5] = { 0 }, runs = 0;
    int started = 0;
    for (long now = 2; now < 3000; now++) {
        for (int i = 0; i < 5; i++) if (v[i].busy && --left[i] <= 0) { v[i].busy = 0; v[i].due = now; }
        for (int a, r; (r = ask(v, 5, 3, &a)) >= 0;) { v[r].busy = ++started; left[r] = 3 + rnd(7); runs += r == 0; }
    }
    ok(runs > 100, "the one on two disks gets its turns");
}

int main(int argc, char **argv) {
    int days = argc > 1 ? atoi(argv[1]) : 150;
    test_cases();
    test_every();
    test_starve();
    for (int i = 0; i < days; i++) day(0);
    printf("  days: %d, the longest wait %ld of 6000\n", days, longest);
    ok(longest < 900, "nobody waits for ever");         /* 14 things of up to 30 each, one at a time, twice */
    longest = 0;
    for (int i = 0; i < days; i++) day(1);
    printf("  with pauses and silent disks: the longest wait %ld\n", longest);
    ok(longest < 1800, "nor with disks that are silent for a while");
    printf("backup-workers-test: %ld checks, %ld failed\n", checks, failed);
    return failed != 0;
}
