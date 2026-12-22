/* netcache.c — network state read on a worker, served to the interface's thread within a bounded wait (see
 * netcache.h, issue #369). */
#include "netcache.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void *worker(void *arg) {
    NetCache *s = arg;
    char *j = s->fn();
    pthread_mutex_lock(&s->mu);
    if (j) { free(s->last); s->last = j; }
    s->running = 0;
    s->done++;
    pthread_cond_broadcast(&s->cv);
    pthread_mutex_unlock(&s->mu);
    return NULL;
}

char *netcache_get(NetCache *s, int wait_ms) {
    pthread_mutex_lock(&s->mu);
    if (!s->running) {
        unsigned long want = s->done + 1;
        pthread_t th;
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 512 * 1024);
        sigset_t all, old;
        sigfillset(&all);
        pthread_sigmask(SIG_BLOCK, &all, &old);        /* signals stay with the main thread */
        int e = pthread_create(&th, &at, worker, s);
        pthread_sigmask(SIG_SETMASK, &old, NULL);
        pthread_attr_destroy(&at);
        /* no thread: the last answer, never a read here (that is the freeze this file exists to avoid); the next call
         * tries again */
        if (!e) {
            s->running = 1;
            struct timespec until;
            clock_gettime(CLOCK_MONOTONIC, &until);
            until.tv_sec += wait_ms / 1000;
            until.tv_nsec += (long)(wait_ms % 1000) * 1000000L;
            if (until.tv_nsec >= 1000000000L) { until.tv_sec++; until.tv_nsec -= 1000000000L; }
            /* the condition variable runs on the realtime clock (PTHREAD_COND_INITIALIZER): measure on the
             * monotonic one and wait in short steps, so a clock change can't stretch the wait */
            while (s->done < want) {
                struct timespec now, rt;
                clock_gettime(CLOCK_MONOTONIC, &now);
                long left = (until.tv_sec - now.tv_sec) * 1000L + (until.tv_nsec - now.tv_nsec) / 1000000L;
                if (left <= 0) break;
                if (left > 20) left = 20;
                clock_gettime(CLOCK_REALTIME, &rt);
                rt.tv_nsec += left * 1000000L;
                if (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
                int r = pthread_cond_timedwait(&s->cv, &s->mu, &rt);
                if (r && r != ETIMEDOUT) break;
            }
        }
    }
    char *out = strdup(s->last ? s->last : s->empty);
    pthread_mutex_unlock(&s->mu);
    return out;
}
