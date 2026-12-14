/* fifoshare_test.c — the share of each app in the selection reads and clipboard writes that wait for their app
 * (src/wl/fifoshare.h, wl.c READERS_MAX, WRITERS_MAX, *_EACH).
 *   make -C server build/fifoshare-test */
#include "../src/wl/fifoshare.h"
#include <stdio.h>

static int fails;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

/* the list as wl.c keeps it: a new job gives up the one fifo_victim names (if any), then goes at the end */
static int push(uint64_t *keys, int *n, int max_all, uint64_t owner, int max_each) {
    int v = fifo_victim(keys, *n, max_all, owner, max_each);
    if (v >= 0) {
        for (int i = v; i < *n - 1; i++) keys[i] = keys[i + 1];
        (*n)--;
    }
    keys[(*n)++] = owner;
    return v;
}
static int count(const uint64_t *keys, int n, uint64_t owner) {
    int k = 0;
    for (int i = 0; i < n; i++) k += keys[i] == owner;
    return k;
}

int main(void) {
    uint64_t o[16] = { 0 };
    int n = 0;

    /* ---- the keys: one per app, never 0 ---- */
    uint64_t A = fifo_key(NULL, NULL, 100, 1), B = fifo_key(NULL, NULL, 200, 2), C = fifo_key(NULL, NULL, 300, 3);
    CHECK(A && B && C && A != B && B != C && A != C);
    /* N connections of one process: one key (pid), whatever the connection */
    CHECK(fifo_key(NULL, NULL, 100, 7) == A && fifo_key(NULL, "", 100, 8) == A);
    /* a sandboxed app's connections (security context): one key for the app, whatever its processes */
    uint64_t F = fifo_key("org.flatpak", "org.example.App", 4000, 9);
    CHECK(F == fifo_key("org.flatpak", "org.example.App", 4001, 10) && F != fifo_key("org.flatpak", "org.example.Other", 4000, 9));
    CHECK(F != fifo_key("other.engine", "org.example.App", 4000, 9) && F != fifo_key(NULL, NULL, 4000, 9));
    /* no credentials: the connection itself, never a pid's key */
    CHECK(fifo_key(NULL, NULL, 0, 11) != fifo_key(NULL, NULL, 0, 12) && fifo_key(NULL, NULL, 0, 11) != 0);
    CHECK(fifo_key(NULL, NULL, 0, 100) != A);

    CHECK(fifo_victim(o, 0, 16, A, 4) == -1);                    /* room */
    /* B's paste is waiting; A floods: only A's own go, B's stays */
    push(o, &n, 16, B, 4);
    for (int i = 0; i < 100; i++) push(o, &n, 16, A, 4);
    CHECK(n == 5 && count(o, n, A) == 4 && count(o, n, B) == 1 && o[0] == B);
    CHECK(fifo_victim(o, n, 16, A, 4) == 1);                    /* A's oldest, not B's (older) */
    /* the same flood from 8 connections of A's process: still A's one share */
    for (int i = 0; i < 100; i++) push(o, &n, 16, fifo_key(NULL, NULL, 100, (uintptr_t)(50 + i % 8)), 4);
    CHECK(n == 5 && count(o, n, A) == 4 && o[0] == B);

    /* ---- ties: the owner that came last loses, a paste that waited long stays ---- */
    n = 0;
    push(o, &n, 16, B, 4);                                       /* the old paste */
    uint64_t k[20];
    for (int i = 0; i < 20; i++) k[i] = fifo_key(NULL, NULL, 1000 + i, 0);
    for (int i = 0; i < 15; i++) push(o, &n, 16, k[i], 4);       /* 15 more apps, one job each: a tie at one */
    CHECK(n == 16);
    CHECK(fifo_victim(o, n, 16, k[15], 4) == 15);                /* the newest, k[14]'s */
    for (int i = 15; i < 20; i++) push(o, &n, 16, k[i], 4);
    CHECK(n == 16 && o[0] == B && count(o, n, B) == 1);
    /* the owner with the most loses first, at its oldest; of two with as many, the one whose oldest is newest */
    const uint64_t mix[16] = { A, B, B, C, B, A, C, C, C, B, A, C, A, B, C, A };
    for (int i = 0; i < 16; i++) o[i] = mix[i];
    n = 16;
    CHECK(fifo_victim(o, n, 16, k[0], 4) == 3);                  /* C has 6, its oldest at 3 */
    const uint64_t tie[16] = { B, B, B, A, A, A, C, C, C, k[0], k[1], k[2], k[3], k[4], k[5], k[6] };
    for (int i = 0; i < 16; i++) o[i] = tie[i];
    CHECK(fifo_victim(o, n, 16, k[7], 4) == 6);                  /* B, A and C have 3: C came last */

    /* ---- the X window manager's jobs (0) and an app's jobs left after its connection went ---- */
    n = 0;
    for (int i = 0; i < 6; i++) push(o, &n, 16, 0, 4);           /* X apps' pastes: no share, only the bound */
    for (int i = 0; i < 4; i++) push(o, &n, 16, A, 4);           /* A's, A disconnected: they keep A's key */
    CHECK(n == 10 && count(o, n, 0) == 6 && fifo_victim(o, n, 16, 0, 4) == -1);
    /* A connects again (same process): its first new job takes the place of its own oldest, never an X app's */
    CHECK(push(o, &n, 16, fifo_key(NULL, NULL, 100, 99), 4) == 6 && count(o, n, 0) == 6 && count(o, n, A) == 4);
    /* the X window manager's jobs past the bound for all: they go only as the owner with the most */
    for (int i = 0; i < 20; i++) push(o, &n, 16, 0, 4);
    CHECK(n == 16 && count(o, n, A) == 4 && count(o, n, 0) == 12);
    /* a share of one */
    n = 0;
    push(o, &n, 16, A, 1);
    CHECK(fifo_victim(o, n, 16, A, 1) == 0 && fifo_victim(o, n, 16, B, 1) == -1);

    if (fails) return 1;
    printf("fifoshare-test: ok\n");
    return 0;
}
