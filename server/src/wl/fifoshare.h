/* fifoshare.h — which waiting job to give up for a new one, in a list kept oldest first with a bound for all and a
 * share for each app (wl.c: the selection reads and the clipboard writes that wait for their app).
 *
 * A job's owner is a key for the app behind the connection, not the connection (fifo_key): an app that opens many
 * connections still has one share. 0 is no app of its own (an X app's job through the X window manager): those have
 * no share, only the bound for all, together. A job keeps its key when its connection goes, so an app can't turn its
 * jobs into nobody's by reconnecting, and they never count as the X window manager's.
 *
 * keys[0..n-1]: the owner of each job, oldest first. For a new job of owner, the index to give up first, or -1 when
 * there is room:
 *   - owner has max_each jobs waiting already: its own oldest. An app that floods only ever ends its own jobs, so
 *     another app's paste that is still being written is not cut short by it;
 *   - else, every one of the max_all places is taken: the oldest job of the owner with the most, and of owners with
 *     as many, the one that came last (whose oldest job is the newest): a paste that has waited long is the last to
 *     go, not the first.
 * Pure (tests/fifoshare_test.c). */
#ifndef LORD_FIFOSHARE_H
#define LORD_FIFOSHARE_H

#include <stdint.h>

/* The owner key of a connection: its sandbox engine's app (wp_security_context_v1: engine and app id, when the
 * engine said one), else its process (pid from the socket's credentials), else the connection itself (conn, any
 * number unique to it). Never 0. */
static inline uint64_t fifo_key(const char *engine, const char *app_id, long pid, uintptr_t conn) {
    if (app_id && app_id[0]) {
        uint64_t h = 1469598103934665603ull;               /* FNV-1a over engine, a 0 byte, app id */
        for (const char *p = engine ? engine : ""; *p; p++) h = (h ^ (unsigned char)*p) * 1099511628211ull;
        h *= 1099511628211ull;
        for (const char *p = app_id; *p; p++) h = (h ^ (unsigned char)*p) * 1099511628211ull;
        return (1ull << 62) | (h & ((1ull << 62) - 1));
    }
    if (pid > 0) return (2ull << 62) | (uint64_t)(uint32_t)pid;
    return (3ull << 62) | ((uint64_t)conn & ((1ull << 62) - 1));
}

static inline int fifo_victim(const uint64_t *keys, int n, int max_all, uint64_t owner, int max_each) {
    if (owner) {
        int mine = 0, first = -1;
        for (int i = 0; i < n; i++)
            if (keys[i] == owner) { if (first < 0) first = i; mine++; }
        if (mine >= max_each && first >= 0) return first;     /* (a share of 0: the bound for all only) */
    }
    if (n < max_all) return -1;
    int best = -1, most = 0;
    for (int i = 0; i < n; i++) {
        int k = 0, earlier = 0;
        for (int j = 0; j < n; j++) {
            if (keys[j] != keys[i]) continue;
            if (j < i) { earlier = 1; break; }
            k++;
        }
        if (earlier) continue;                              /* i is the oldest job of its owner from here */
        if (k > most || (k == most && i > best)) { most = k; best = i; }
    }
    return best;
}

#endif
