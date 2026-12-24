/* safesup_test.c — when lord-sessiond closes a person's safes (src/remote/safesup.c), against a clock and sessions of the test's own. */
#include "remote/safesup.h"
#include "remote/sessiond.h"
#include "disk/safe_end.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* what safesup.c needs of the rest, not called here */
void sd_log(const char *f, ...) { (void)f; }
int sd_session_running(uid_t u) { (void)u; return 0; }
/* a program of the person's that listens where their lord-server would, and answers */
static int connects;
int sd_session_connect(uid_t u) { (void)u; connects++; return dup(0); }
double rd_now(void) { return 0; }
int safe_users(unsigned *u, int m) { (void)u; (void)m; return 0; }
int safe_end_all(unsigned u, const char *n, int h) { (void)u; (void)n; (void)h; return 0; }
int safe_thaw(unsigned u, const char *n, const SafeId *i, int a) { (void)u; (void)n; (void)i; (void)a; return 0; }
void safe_frozen_left(void (*fn)(unsigned, const SafeId *)) { (void)fn; }

static double t;
static struct { int open[3], busy[3]; double back_at, frees_at; int ends, certains, locked, lock_fails, in_lock_back; } W;    /* 1000, 1001, 1002 */
static int users(unsigned *u, int max) { int n = 0; for (int i = 0; i < 3 && n < max; i++) if (W.open[i]) u[n++] = 1000 + (unsigned)i; return n; }
static int running(uid_t u) { if (u == 1001) return 1; return u == 1000 && ((W.back_at && t >= W.back_at) || (W.in_lock_back && W.locked)); }
static int lock_(uid_t u) { (void)u; if (W.lock_fails) { W.lock_fails--; return -1; } check(!W.locked, "locked twice"); W.locked = 1; return 7; }
static void unlock_(int fd) { check(fd == 7 && W.locked, "unlock"); W.locked = 0; }
static int end_(uid_t u, const char *name, int certain) {
    check(W.locked, "closed while a session of theirs could start");
    check(!running(u), "closed under a session that is there");
    check(!strcmp(name, "ana"), "%s", name);
    W.ends++; W.certains += certain;
    if (W.frees_at && t >= W.frees_at) W.busy[u - 1000] = 0;
    if (W.busy[u - 1000] && !certain) return 1;
    W.open[u - 1000] = 0;
    return 0;
}
static double now_(void) { return t; }
static void nap(double s) { t += s; if (t > 100000) { check(0, "it never ended"); _Exit(1); } }
static void look(void) {}
static const SdSafesSys fake = { users, running, lock_, unlock_, end_, now_, nap, look };
static void reset(void) { memset(&W, 0, sizeof W); t = 1000; W.open[0] = 1; }

int main(void) {
    /* the real rule of whether somebody has a session: root's own record, and nothing that the person can answer, hold or delay */
    const SdSafesSys *real = sd_safes_sys;
    uid_t me = 61234;
    check(!real->running(me) && !connects, "their program answers on the socket: that isn't a session, and nobody asks it (%d)", connects);
    int p[2], st;
    char b;
    if (pipe(p)) return 1;
    for (int two = 0; two < 2; two++) {
        pid_t c[2];
        for (int i = 0; i <= two; i++) {
            fflush(NULL);
            if (!(c[i] = fork())) { int f = sd_safes_session(me); if (write(p[1], f >= 0 ? "y" : "n", 1) < 0) _exit(1); for (;;) pause(); }
            check(read(p[0], &b, 1) == 1 && b == 'y', "a session's record");
        }
        check(real->running(me), "a session");
        check(!real->running(me + 1), "not another person's");
        kill(c[0], SIGKILL); waitpid(c[0], &st, 0);
        check(real->running(me) == two, "one of %d ended, killed", two + 1);
        if (two) { kill(c[1], SIGKILL); waitpid(c[1], &st, 0); check(!real->running(me), "and the other"); }
    }
    char rec[128];
    struct stat ms;
    snprintf(rec, sizeof rec, "%s/session-%u", SD_SAFES_DIR, (unsigned)me);
    check(!stat(rec, &ms) && (ms.st_mode & 0777) == 0600, "nobody else can open it, and so nobody else can lock it");
    /* many look at once, and nobody has a session: none takes another for one */
    fflush(NULL);
    pid_t look_[8];
    for (int i = 0; i < 8; i++) if (!(look_[i] = fork())) { int seen = 0; for (int k = 0; k < 20000; k++) seen += real->running(me); _exit(seen ? 1 : 0); }
    int taken = 0;
    for (int i = 0; i < 8; i++) { waitpid(look_[i], &st, 0); taken += !WIFEXITED(st) || WEXITSTATUS(st); }
    check(!taken, "%d of 8 lookers saw a session where there was only another looker", taken);
    /* and a look doesn't get in the way of a session that starts */
    pid_t busy_ = fork();
    if (!busy_) for (;;) real->running(me);
    for (int i = 0; i < 300; i++) { int f = sd_safes_session(me); if (f < 0) { check(0, "the record couldn't be had while somebody looked"); break; } sd_safes_session_over(f); }
    kill(busy_, SIGKILL); waitpid(busy_, &st, 0);
    /* the session's process is killed, and what it started goes on, with the descriptor and all: after a fork, and after an exec */
    for (int ex = 0; ex < 2; ex++) {
        pid_t c = fork(), child = 0;
        if (!c) {
            int f = sd_safes_session(me);
            fcntl(f, F_SETFD, 0);
            pid_t k = fork();
            if (!k) { if (ex) execl("/bin/sleep", "sleep", "30", (char *)NULL); for (;;) pause(); }
            if (write(p[1], &k, sizeof k) < 0) _exit(1);
            for (;;) pause();
        }
        check(read(p[0], &child, sizeof child) == sizeof child && real->running(me), "a session with a program");
        usleep(100000);
        kill(c, SIGKILL); waitpid(c, &st, 0);
        check(!kill(child, 0) && !real->running(me), "%s: it died, and what it started doesn't keep it alive", ex ? "exec" : "fork");
        kill(child, SIGKILL);
    }
    /* given up by itself, the session over: its process goes on, to close the safes */
    { int f = sd_safes_session(me); pid_t c = fork(); if (!c) _exit(real->running(me)); waitpid(c, &st, 0); check(WEXITSTATUS(st) == 1, "another process sees it");
      sd_safes_session_over(f); check(!real->running(me), "over"); }
    /* a record that isn't root's own (here: ours alone) says nothing */
    { int f = sd_safes_session(me); chmod(rec, 0666); pid_t c = fork(); if (!c) _exit(real->running(me)); waitpid(c, &st, 0); check(WEXITSTATUS(st) == 0, "one that others could open"); sd_safes_session_over(f); }
    unlink(rec);

    sd_safes_sys = &fake;
    /* a sign-out: at once, and also with a file open */
    reset(); W.busy[0] = 1; sd_safes_ended(1000, "ana", 1);
    check(!W.open[0] && W.certains == 1 && t == 1000 && !W.locked, "closed at once: %.0f s", t - 1000);
    /* nothing open: nothing is done, not even the lock */
    reset(); W.open[0] = 0; W.lock_fails = 1; sd_safes_ended(1000, "ana", 1);
    check(!W.ends && W.lock_fails == 1, "nothing to do");
    /* another person's are not touched */
    reset(); W.open[1] = W.open[2] = 1; sd_safes_ended(1000, "ana", 1);
    check(!W.open[0] && W.open[1] && W.open[2], "only theirs");
    /* they signed out of one session and have another already (the monitor's and the browser's are one; this one is new) */
    reset(); W.back_at = 1000; W.busy[0] = 1; sd_safes_ended(1000, "ana", 1);
    check(W.open[0] && !W.ends && !W.locked, "a new session has them");
    reset(); W.in_lock_back = 1; sd_safes_ended(1000, "ana", 1);
    check(W.open[0] && !W.ends && !W.locked, "it started while the lock was waited for");
    /* lord-server died: a while for them to come back, and never the certain way */
    reset(); W.back_at = 1008; sd_safes_ended(1000, "ana", 0);
    check(W.open[0] && !W.ends, "they were back in 8 s and took them");
    reset(); sd_safes_ended(1000, "ana", 0);
    check(!W.open[0] && !W.certains && t - 1000 >= 15 && t - 1000 < 20, "nobody came: closed after %.0f s", t - 1000);
    reset(); W.busy[0] = 1; W.frees_at = 1100; sd_safes_ended(1000, "ana", 0);
    check(!W.open[0] && !W.certains && W.ends > 3 && t - 1000 < 125, "in use: again until that program ends (%d times)", W.ends);
    reset(); W.busy[0] = 1; W.back_at = 1200; sd_safes_ended(1000, "ana", 0);
    check(W.open[0] && !W.certains && !W.locked, "or until they are back");
    reset(); W.lock_fails = 2; sd_safes_ended(1000, "ana", 1);
    check(!W.open[0] && t - 1000 == 20, "the lock couldn't be had: again");
    /* the look of lord-sessiond itself: a minute without a session, both looks seeing the same */
    unsigned u[8];
    reset(); W.open[1] = 1;                                     /* 1001 has a session all the time (the user switcher leaves it running) */
    check(!sd_safes_due(2000, u, 8) && !sd_safes_due(2059, u, 8), "not yet");
    check(sd_safes_due(2060, u, 8) == 1 && u[0] == 1000, "1000's, and not those of who has a session behind another one's");
    check(!sd_safes_due(2065, u, 8), "not again at once");
    check(sd_safes_due(2121, u, 8) == 1, "again a minute later");
    W.back_at = 1; t = 2122; check(!sd_safes_due(2125, u, 8), "back");
    W.back_at = 0; check(!sd_safes_due(2190, u, 8) && !sd_safes_due(2200, u, 8) && sd_safes_due(2250, u, 8) == 1, "and the minute starts again");
    printf("safesup-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
