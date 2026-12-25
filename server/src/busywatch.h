/* busywatch.h — (0.8.10.5) a line in the session's log when the main thread stays busy (docs/MAIN-THREAD.md, "Busy for long").
 *
 * The stall detector only sees single pauses over 50 ms; 60 repaints a second of 10 ms each are two thirds of a core and
 * leave no trace. Every BUSY_WINDOW_MS the main loop hands the thread's CPU time and what it counted meanwhile to
 * busy_due; over BUSY_PCT of a core a line says how it was split and what asked for the repaints, at most once every
 * BUSY_EVERY_MS. Pure (no clock, no output): main.c busy_watch, tests/busywatch_test.c. */
#ifndef LORD_BUSYWATCH_H
#define LORD_BUSYWATCH_H

#include <stdio.h>

#define BUSY_WINDOW_MS 10000
#define BUSY_EVERY_MS  300000
#define BUSY_PCT       40

/* totals since the session started: milliseconds of CPU, JavaScript, layout and paint; frames built, those with something
 * of the desktop to repaint and their megapixels; JS animation frames; terminals' and apps' changes that repainted */
typedef struct {
    double cpu, js, layout, paint, mpx;
    long frames, painted, rafs, terms, apps;
} BusyTotals;
typedef struct { double at, said; BusyTotals t; int on, told; } BusyWatch;

/* Is a line due at time now (ms)? 1 with *d the window's part of each total and *ms its length. */
static inline int busy_due(BusyWatch *w, double now, const BusyTotals *t, BusyTotals *d, double *ms) {
    if (!w->on || now < w->at) { w->on = 1; w->at = now; w->t = *t; return 0; }
    *ms = now - w->at;
    if (*ms < BUSY_WINDOW_MS) return 0;
    *d = (BusyTotals){ t->cpu - w->t.cpu, t->js - w->t.js, t->layout - w->t.layout, t->paint - w->t.paint, t->mpx - w->t.mpx,
                       t->frames - w->t.frames, t->painted - w->t.painted, t->rafs - w->t.rafs, t->terms - w->t.terms, t->apps - w->t.apps };
    w->at = now;
    w->t = *t;
    if (*ms > 3 * BUSY_WINDOW_MS) return 0;         /* asleep meanwhile: no average means anything */
    if (d->cpu * 100 < BUSY_PCT * *ms || (w->told && now - w->said < BUSY_EVERY_MS)) return 0;
    w->told = 1;
    w->said = now;
    return 1;
}

/* The line, without its newline. who: the apps whose frames repainted the desktop ("" for none). */
static inline int busy_line(char *out, size_t n, const BusyTotals *d, double ms, const char *who) {
    double k = 100 / ms, s = 1000 / ms;
    return snprintf(out, n, "busy: the main thread took %.0f %% of a core for %.0f s: JavaScript %.0f, layout %.0f, paint %.0f; a second: %.0f frames, "
                    "%.0f repainting the desktop (%.1f Mpx), %.0f animation frames, %.0f terminal changes, %.0f app changes that repaint%s%s",
                    d->cpu * k, ms / 1000, d->js * k, d->layout * k, d->paint * k, d->frames * s, d->painted * s, d->mpx * s, d->rafs * s, d->terms * s, d->apps * s,
                    who && *who ? ": " : "", who ? who : "");
}

#endif
