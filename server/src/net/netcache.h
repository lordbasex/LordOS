/* netcache.h — network state read off lord-server's interface thread (issue #369).
 *
 * lord.net.interfaces() reads /proc/net/wireless and asks nl80211 and rtnetlink. A Wi-Fi driver that hangs (brcmfmac
 * after a wake on a MacBook) leaves that read in D state, holding the RTNL lock, and on the interface's thread it froze
 * every click and key, the login screen's included. Here each source runs on a worker thread of its own:
 *
 *   char *j = netcache_get(&slot, NETCACHE_WAIT_MS);   // malloc'd JSON, never NULL unless out of memory
 *
 * starts a refresh when none is running and waits at most wait_ms for it; a refresh that takes longer (or one still
 * stuck from an earlier call, which is then not waited for at all) leaves the last answer in place, or slot->empty
 * before the first one. A stuck source holds one thread, never more: no second refresh starts while one runs. */
#ifndef LORD_NETCACHE_H
#define LORD_NETCACHE_H

#include <pthread.h>

#define NETCACHE_WAIT_MS 200     /* a healthy dump takes a few ms; past this the interface's thread moves on */

typedef struct {
    char *(*fn)(void);           /* the reader: malloc'd JSON, or NULL on failure (the last answer stays) */
    const char *empty;           /* the answer before the first one ("[]") */
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int running;                 /* a refresh is on its worker */
    unsigned long done;          /* refreshes finished */
    char *last;
} NetCache;

#define NETCACHE_INIT(f, e) { .fn = (f), .empty = (e), .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER }

char *netcache_get(NetCache *s, int wait_ms);

#endif
