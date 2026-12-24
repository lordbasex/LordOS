/* adminwait.h — the requests lord-server sent its privileged helper and that have no answer yet (admin.c).
 * When the helper is gone each one is answered "ERR admin.unavailable": until 0.8.10.3 nobody answered them, so the
 * Store said it was working, with its buttons off, until the person signed out. What the helper had started (dpkg)
 * goes on to its end by itself. */
#ifndef LORD_ADMINWAIT_H
#define LORD_ADMINWAIT_H

#include <string.h>

typedef struct { int id[256], n; } AdminWait;

static inline void adminwait_sent(AdminWait *w, int id) {
    if (w->n < (int)(sizeof w->id / sizeof *w->id)) w->id[w->n++] = id;
}

/* a line of the helper's: OK and ERR end a request, LOG and PROGRESS don't */
static inline void adminwait_line(AdminWait *w, int id, const char *kind) {
    if (strncmp(kind, "OK", 2) && strncmp(kind, "ERR", 3)) return;
    for (int i = 0; i < w->n; i++) if (w->id[i] == id) { w->id[i] = w->id[--w->n]; return; }
}

/* the helper is gone; an answer may send another request (which fails at once: the socket is closed) */
static inline int adminwait_fail(AdminWait *w, void (*fn)(int id, const char *kind, const char *text)) {
    int k = w->n;
    while (w->n) fn(w->id[--w->n], "ERR", "admin.unavailable");
    return k;
}

#endif
