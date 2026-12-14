/* fifoshare_test.c — the share of each client in the selection reads and clipboard writes that wait for their app
 * (src/wl/fifoshare.h, wl.c READERS_MAX, WRITERS_MAX, *_EACH).
 *   make -C server build/fifoshare-test */
#include "../src/wl/fifoshare.h"
#include <stdio.h>

static int fails;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

/* the list as wl.c keeps it: a new job gives up the one fifo_victim names (if any), then goes at the end */
static int push(const void **owners, int *n, int max_all, const void *owner, int max_each) {
    int v = fifo_victim(owners, *n, max_all, owner, max_each);
    if (v >= 0) {
        for (int i = v; i < *n - 1; i++) owners[i] = owners[i + 1];
        (*n)--;
    }
    owners[(*n)++] = owner;
    return v;
}
static int count(const void **owners, int n, const void *owner) {
    int k = 0;
    for (int i = 0; i < n; i++) k += owners[i] == owner;
    return k;
}

int main(void) {
    int a, b, c;
    const void *A = &a, *B = &b, *C = &c;
    const void *o[16] = { 0 };
    int n = 0;

    CHECK(fifo_victim(o, 0, 16, A, 4) == -1);                    /* room */
    /* B's paste is waiting; A floods: only A's own go, B's stays */
    push(o, &n, 16, B, 4);
    for (int i = 0; i < 100; i++) push(o, &n, 16, A, 4);
    CHECK(n == 5 && count(o, n, A) == 4 && count(o, n, B) == 1 && o[0] == B);
    /* A's oldest is the one given up, not B's (B is older) */
    CHECK(fifo_victim(o, n, 16, A, 4) == 1);
    /* many clients, each within its share, as many each: the bound for all gives up the oldest of all */
    n = 0;
    int k[8];
    for (int i = 0; i < 8; i++) { push(o, &n, 16, &k[i], 4); push(o, &n, 16, &k[i], 4); }
    CHECK(n == 16);
    CHECK(push(o, &n, 16, C, 4) == 0 && n == 16 && o[15] == C && count(o, n, &k[0]) == 1);
    /* one app's four connections fill the places after B's paste: a fifth connection of it takes the place of one of
     * its own, never B's */
    n = 0;
    push(o, &n, 16, B, 4);
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) push(o, &n, 16, &k[i], 4);
    CHECK(n == 16 && count(o, n, B) == 1);
    for (int i = 0; i < 50; i++) push(o, &n, 16, &k[4 + i % 4], 4);
    CHECK(n == 16 && count(o, n, B) == 1 && o[0] == B);
    /* the owner with the most loses first, at its oldest */
    n = 0;
    const void *mix[16] = { A, B, B, C, B, A, C, C, C, B, A, C, A, B, C, A };
    for (int i = 0; i < 16; i++) o[i] = mix[i];
    n = 16;
    CHECK(fifo_victim(o, n, 16, &k[0], 4) == 3);     /* C has 6, its oldest at 3 */
    /* jobs of no client count only against the bound for all */
    n = 0;
    for (int i = 0; i < 10; i++) push(o, &n, 16, NULL, 4);
    CHECK(n == 10 && fifo_victim(o, n, 16, NULL, 4) == -1);
    for (int i = 0; i < 10; i++) push(o, &n, 16, NULL, 4);
    CHECK(n == 16 && count(o, n, NULL) == 16);
    /* and a client with nothing waiting still gets in, at the oldest of all */
    CHECK(push(o, &n, 16, A, 4) == 0 && count(o, n, A) == 1);
    /* a share of one */
    n = 0;
    push(o, &n, 16, A, 1);
    CHECK(fifo_victim(o, n, 16, A, 1) == 0 && fifo_victim(o, n, 16, B, 1) == -1);

    if (fails) return 1;
    printf("fifoshare-test: ok\n");
    return 0;
}
