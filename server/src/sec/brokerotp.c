/* brokerotp.c — one YubiKey, for one opening of a vault (see brokerotp.h). */
#include "brokerotp.h"
#include "broker.h"
#include "broker_int.h"
#include "brokervaults.h"
#include "restrict.h"
#include "../fw/rules.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

#define APP "passwords"
#define ANSWER_MS 5000                                   /* lord-sessiond opens it at once, or says why not */
#define WHOLE_MS 90000                                   /* as lord-vault's own wait */

static const BrokerOtpHost *host;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct { unsigned no, n; int done; } in[16];
static int nin, efd = -1;

enum { FREE = 0, ASKING, WAITING, LENT };                /* the permission; lord-sessiond; lord-vault has it */
static struct { int st; unsigned no, n, seq; double until; } cur;
static unsigned seqs;

void brokerotp_init(const BrokerOtpHost *h) { host = h; if (efd < 0) efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK); }
int brokerotp_pollfd(void) { return efd; }
void brokerotp_event(unsigned no, const char *json) {
    unsigned n = 0;
    int done = sscanf(json, "{\"ev\":\"otp-done\",\"n\":%u}", &n) == 1;
    if (!done && sscanf(json, "{\"ev\":\"otp-want\",\"n\":%u}", &n) != 1) return;
    pthread_mutex_lock(&mu);
    if (nin < 16) { in[nin].no = no; in[nin].n = n; in[nin++].done = done; }        /* full: lord-vault gives up by itself */
    pthread_mutex_unlock(&mu);
    uint64_t one = 1;
    if (efd >= 0 && write(efd, &one, sizeof one) < 0) { /* it is woken already */ }
}

static void over(const char *why) {                      /* lord-vault is told why it gets none, unless it has had it */
    int st = cur.st;
    unsigned no = cur.no, n = cur.n;
    cur.st = FREE;
    if (st == WAITING || st == LENT) host->lend(cur.seq, 0);
    if (st == ASKING || st == WAITING) host->give(no, n, -1, why);
}
static void ask(void) {
    cur.st = WAITING;
    cur.seq = ++seqs ? seqs : ++seqs;
    cur.until = host->now() + ANSWER_MS;
    if (host->lend(cur.seq, 1)) over("none");
}
static void allowed(int yes) {                           /* the prompt's answer. The person has just been here; an agent never answers it */
    if (cur.st != ASKING) return;
    if (!yes) over("denied");
    else if (!host->person()) over("away");
    else ask();
}
static void want(unsigned no, unsigned n) {
    int conn = -1;
    for (int i = 0; i < BROKERSRV_CONNS && conn < 0; i++) {
        const char *a = brokersrv_conn_app(i);
        if (a && !strcmp(a, APP) && brokersrv_conn_system(i) && (no ? brokervaults_has(i, no, NULL) : brokersrv_conn_vault(i))) conn = i;
    }
    const char *why = cur.st != FREE ? "busy" : conn < 0 || !host->person() || !host->front(brokersrv_conn_pid(conn)) ? "away" : restrict_blocks_pkg(APP, FW_R_NO_USB) ? "restricted" : !host->present() ? "none" : NULL;
    int perm = why ? PERM_DENY : perm_get(APP, PERM_USB);
    if (!why && perm == PERM_DENY) why = "denied";
    if (why) { host->give(no, n, -1, why); return; }
    cur.no = no;
    cur.n = n;
    cur.until = host->now() + WHOLE_MS;
    if (perm == PERM_ALLOW) { ask(); return; }
    cur.st = ASKING;
    if (brokersrv_ask_perm(conn, PERM_USB, allowed)) over("denied");
}
void brokerotp_lent(unsigned seq, int fd, int why) {
    if (cur.st != WAITING || seq != cur.seq) { if (fd >= 0) close(fd); return; }
    if (fd < 0) { over(why == 2 ? "busy" : "none"); return; }
    if (!host->person()) { close(fd); over("away"); return; }
    cur.st = LENT;
    cur.until = host->now() + WHOLE_MS;
    host->give(cur.no, cur.n, fd, "");
}
void brokerotp_away(void) { if (cur.st != FREE) over("away"); }
void brokerotp_tick(void) {
    uint64_t v;
    if (!host) return;
    if (efd >= 0 && read(efd, &v, sizeof v) < 0) { /* nothing new */ }
    for (;;) {
        pthread_mutex_lock(&mu);
        int some = nin > 0, done = in[0].done;
        unsigned no = in[0].no, n = in[0].n;
        if (some) memmove(in, in + 1, sizeof in[0] * (size_t)--nin);
        pthread_mutex_unlock(&mu);
        if (!some) break;
        if (!done) want(no, n);
        else if (cur.st != FREE && cur.no == no && cur.n == n) { int st = cur.st; cur.st = FREE; if (st != ASKING) host->lend(cur.seq, 0); }
    }
    if (cur.st != FREE && host->now() > cur.until) over("none");
}
