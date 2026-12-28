/* workers.c — which backup, restore or delete goes next (workers.h). */
#include "workers.h"

#include <string.h>

int bkg_clash(const BkGroup *a, const BkGroup *b) {
    if ((!a || a->unknown) && (!b || b->unknown)) return 1;
    if (!a || !b) return 0;
    if (a->account[0] && !strcmp(a->account, b->account)) return 1;
    for (int i = 0; i < a->n && i < BKG_DISKS; i++)
        for (int j = 0; j < b->n && j < BKG_DISKS; j++) if (a->disk[i] == b->disk[j]) return 1;
    return 0;
}

static int clash(const BkwItem *a, const BkwItem *b) { return a->dest == b->dest || bkg_clash(a->g, b->g); }

static int waits(const BkwItem *a) { return !a->busy && (a->kind != BKW_BACKUP || a->asked || a->due); }

static int step(const BkwItem *a) { return a->kind == BKW_RESTORE ? 0 : a->kind == BKW_DELETE ? 1 : a->asked ? 2 : 3; }

/* a goes before b */
static int before(const BkwItem *v, int a, int b) {
    const BkwItem *x = &v[a], *y = &v[b];
    if (step(x) != step(y)) return step(x) < step(y);
    if (x->asked != y->asked) return x->asked < y->asked;
    if (!x->asked && x->due != y->due) return x->due < y->due;
    return a < b;
}

int bkw_next(const BkwItem *v, int n, int limit, int *aside) {
    unsigned char keeps[BKW_ITEMS] = { 0 };     /* those that wait for a disk, and keep theirs from the next ones */
    int busy = 0, freeing = 0;                  /* freeing: places that will be free soon and nobody has yet */
    *aside = -1;
    if (n > BKW_ITEMS) return -1;               /* one that works could be among those not looked at */
    if (limit > BKW_MAX) limit = BKW_MAX;
    if (limit < 1) return -1;
    for (int i = 0; i < n; i++) if (v[i].busy) { busy++; freeing += v[i].told && !(v[i].held & BKW_SILENT); }
    for (int last = -1;;) {
        int i = -1;
        for (int j = 0; j < n; j++) if (waits(&v[j]) && (last < 0 || before(v, last, j)) && (i < 0 || before(v, j, i))) i = j;
        if (i < 0) return -1;
        last = i;
        int restore = v[i].kind == BKW_RESTORE, blocked = 0, stuck = 0, soon = 0, silent = 0, wait = 0, tell = -1, kept = 0;
        for (int j = 0; j < n; j++) {
            if (keeps[j] && clash(&v[i], &v[j])) kept = 1;
            if (!v[j].busy || !clash(&v[i], &v[j])) continue;
            blocked = 1;
            if (v[j].held & (restore ? BKW_SILENT : BKW_SILENT | BKW_PAUSED)) stuck = 1;
            else if (v[j].told) soon = 1;
            if (v[j].kind != BKW_BACKUP) wait = 1;              /* it has to end by itself: telling another one now gains nothing */
            else if (v[j].held & BKW_SILENT) { if (!silent) tell = -1; silent = 1; if (!v[j].told) tell = j; }
            else if (!silent && !v[j].told) tell = j;
        }
        if (kept) continue;                                     /* one before it waits for the same disk: when that one goes, this is the first */
        if (restore && tell >= 0 && !wait) { *aside = tell; return i; }
        if (blocked) {
            keeps[i] = !stuck;
            if (restore && soon && freeing) freeing--;          /* that place is this one's */
            continue;
        }
        tell = -1;
        if (busy < limit) return i;
        if (!restore) continue;
        if (freeing) { freeing--; continue; }
        for (int j = 0; j < n; j++)
            if (v[j].busy && v[j].kind == BKW_BACKUP && !v[j].told && !(v[j].held & BKW_SILENT) && (tell < 0 || v[j].busy > v[tell].busy)) tell = j;
        if (tell >= 0) { *aside = tell; return i; }
    }
}
