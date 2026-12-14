/* fifoshare.h — which waiting job to give up for a new one, in a list kept oldest first with a bound for all and a
 * share for each client (wl.c: the selection reads and the clipboard writes that wait for their app).
 *
 * owners[0..n-1]: the client of each job, oldest first (NULL: no client of its own, such as an X app's through the
 * X window manager; those count only against the bound for all). For a new job of owner, the index to give up first,
 * or -1 when there is room:
 *   - owner has max_each jobs waiting already: its own oldest. A client that floods only ever ends its own jobs, so
 *     another app's paste that is still being written is not cut short by it;
 *   - else, every one of the max_all places is taken: the oldest of all.
 * The owners are only compared, never dereferenced. Pure (tests/fifoshare_test.c). */
#ifndef LORD_FIFOSHARE_H
#define LORD_FIFOSHARE_H

static inline int fifo_victim(const void *const *owners, int n, int max_all, const void *owner, int max_each) {
    if (owner) {
        int mine = 0, first = -1;
        for (int i = 0; i < n; i++)
            if (owners[i] == owner) { if (first < 0) first = i; mine++; }
        if (mine >= max_each) return first;
    }
    return n >= max_all ? 0 : -1;
}

#endif
