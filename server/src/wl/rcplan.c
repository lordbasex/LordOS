/* rcplan.c — the scopes out of sight long enough for a reclaim (rcplan.h). */
#include "rcplan.h"

#include <stdio.h>
#include <string.h>

static RcScope *find(RcPlan *p, const char *name) {
    for (int i = 0; i < p->n; i++) if (!strcmp(p->s[i].name, name)) return &p->s[i];
    return NULL;
}

static RcScope *add(RcPlan *p, const char *name, double now) {
    if (!name || !name[0] || strlen(name) >= RCPLAN_NAME) return NULL;
    RcScope *e = find(p, name);
    if (e) return e;
    if (p->n == RCPLAN_MAX) {
        /* full: the one seen longest ago makes room */
        int old = 0;
        for (int i = 1; i < p->n; i++) if (p->s[i].seen < p->s[old].seen) old = i;
        e = &p->s[old];
    } else e = &p->s[p->n++];
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->seen = now;                      /* first met: out of sight counts from now */
    return e;
}

void rcplan_begin(RcPlan *p) { for (int i = 0; i < p->n; i++) p->s[i].now_seen = 0; }

void rcplan_seen(RcPlan *p, const char *name, int visible, double now) {
    RcScope *e = add(p, name, now);
    if (e && visible) { e->now_seen = 1; e->seen = now; e->asked = 0; }
}

void rcplan_hold(RcPlan *p, const char *name, double now) {
    /* only a scope already known from a window: a sound stream alone (an X11 app, which wl_toplevels doesn't list)
     * never makes one a candidate */
    RcScope *e = find(p, name);
    if (e) { e->now_seen = 1; e->seen = now; e->asked = 0; }
}

void rcplan_forget(RcPlan *p, const char *name) {
    RcScope *e = find(p, name);
    if (!e) return;
    *e = p->s[--p->n];
}

const char *rcplan_due(RcPlan *p, double now, double hidden) {
    for (int i = 0; i < p->n; i++) {
        RcScope *e = &p->s[i];
        if (e->now_seen || e->asked || now - e->seen < hidden) continue;
        e->asked = 1;
        return e->name;
    }
    return NULL;
}

void rcplan_again(RcPlan *p, const char *name) {
    RcScope *e = find(p, name);
    if (e) e->asked = 0;
}
