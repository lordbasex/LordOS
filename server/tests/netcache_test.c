/* netcache_test.c — lord.net.interfaces() never blocks the interface's thread (issue #369): a source stuck like a
 * hung brcmfmac read of /proc/net/wireless leaves the caller waiting at most the bound, then answering at once with
 * the last list, with one worker held and no more. */
#include "../src/net/netcache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static pthread_mutex_t gate_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gate_cv = PTHREAD_COND_INITIALIZER;
static int blocked, calls, version;

static char *source(void) {
    pthread_mutex_lock(&gate_mu);
    calls++;
    while (blocked) pthread_cond_wait(&gate_cv, &gate_mu);    /* the driver in D state */
    char *j = malloc(32);
    snprintf(j, 32, "[{\"v\":%d}]", ++version);
    pthread_mutex_unlock(&gate_mu);
    return j;
}

static char *failing(void) { return NULL; }

static long ms_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void set_blocked(int b) {
    pthread_mutex_lock(&gate_mu);
    blocked = b;
    pthread_cond_broadcast(&gate_cv);
    pthread_mutex_unlock(&gate_mu);
}

int main(void) {
    static NetCache s = NETCACHE_INIT(source, "[]");

    /* healthy: every call answers with a fresh read */
    char *j = netcache_get(&s, NETCACHE_WAIT_MS);
    CHECK(j && !strcmp(j, "[{\"v\":1}]"));
    free(j);
    j = netcache_get(&s, NETCACHE_WAIT_MS);
    CHECK(j && !strcmp(j, "[{\"v\":2}]"));
    free(j);

    /* the source hangs: the first call waits the bound and gives the last answer */
    set_blocked(1);
    long t0 = ms_now();
    j = netcache_get(&s, NETCACHE_WAIT_MS);
    long took = ms_now() - t0;
    CHECK(j && !strcmp(j, "[{\"v\":2}]"));
    CHECK(took < NETCACHE_WAIT_MS + 300);
    free(j);
    /* the next ones don't wait at all, and start no second reader */
    t0 = ms_now();
    for (int i = 0; i < 50; i++) { j = netcache_get(&s, NETCACHE_WAIT_MS); CHECK(j && !strcmp(j, "[{\"v\":2}]")); free(j); }
    took = ms_now() - t0;
    CHECK(took < 100);
    pthread_mutex_lock(&gate_mu);
    CHECK(calls == 3);
    pthread_mutex_unlock(&gate_mu);

    /* the driver wakes: the stuck read lands, and the next call reads again */
    set_blocked(0);
    for (int i = 0; i < 200; i++) {
        pthread_mutex_lock(&s.mu);
        int r = s.running;
        pthread_mutex_unlock(&s.mu);
        if (!r) break;
        usleep(5000);
    }
    j = netcache_get(&s, NETCACHE_WAIT_MS);
    CHECK(j && !strcmp(j, "[{\"v\":4}]"));
    free(j);

    /* stuck before the first answer: the empty list, never NULL (the greeter iterates it) */
    static NetCache e = NETCACHE_INIT(source, "[]");
    set_blocked(1);
    j = netcache_get(&e, 50);
    CHECK(j && !strcmp(j, "[]"));
    free(j);
    set_blocked(0);

    /* a failed read keeps the last answer */
    static NetCache f = NETCACHE_INIT(failing, "[]");
    j = netcache_get(&f, NETCACHE_WAIT_MS);
    CHECK(j && !strcmp(j, "[]"));
    free(j);

    if (fails) { fprintf(stderr, "netcache-test: %d failed\n", fails); return 1; }
    printf("netcache-test: ok\n");
    return 0;
}
