/* rcplan.h — which app scopes have been out of sight long enough for a memory reclaim (docs/WEBAPPS.md "Out of sight:
 * memory", sec/cgroup.h "reclaim"). Pure, no I/O (tests/rcplan_test.c); wl/wlreclaim.c feeds it from the windows.
 *
 * Each pass (rcplan_begin, then rcplan_seen for every Wayland toplevel with its scope and whether it is in sight, then
 * rcplan_due): a scope with any window in sight, or held (playing audio, capturing: rcplan_hold), counts as seen now. A
 * scope with no window left (a web app closed into the background, a tray app) stays known, out of sight since it was
 * last seen. A scope is due once it has been out of sight for `hidden` seconds; it is due once per time out of sight
 * (rcplan_due marks it asked); coming back in sight starts it over. Scopes first met out of sight count from then. */
#ifndef LORD_WL_RCPLAN_H
#define LORD_WL_RCPLAN_H

#define RCPLAN_MAX 64
#define RCPLAN_NAME 96

typedef struct {
    char name[RCPLAN_NAME];
    double seen;            /* when it was last in sight (seconds) */
    int now_seen;           /* in sight in this pass */
    int asked;              /* reclaimed (asked) since it was last in sight */
} RcScope;

typedef struct { RcScope s[RCPLAN_MAX]; int n; } RcPlan;

void rcplan_begin(RcPlan *p);
/* a toplevel of scope `name` this pass; visible: in sight (not minimized, on the desktop shown, not wholly covered) */
void rcplan_seen(RcPlan *p, const char *name, int visible, double now);
/* the scope must not be reclaimed now (it plays audio or captures): as if in sight. Only a scope already known: a hold
 * never adds one */
void rcplan_hold(RcPlan *p, const char *name, double now);
/* the scope is gone (no folder any more): forgotten */
void rcplan_forget(RcPlan *p, const char *name);
/* the next scope due at now (marked asked), or NULL; call again for more */
const char *rcplan_due(RcPlan *p, double now, double hidden);
/* it was due but couldn't be asked now (lord-sessiond busy, too soon): due again on a later pass */
void rcplan_again(RcPlan *p, const char *name);

#endif
