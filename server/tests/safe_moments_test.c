/* safe_moments_test.c — the whole table of src/safe/safe.c's one rule: whatever root has open for the person is known, and closes at the moments its choices say,
 * whatever a request was doing when they came and however it ended.
 *
 *   request   opening one, making one, a smaller copy of one (two are open for it), ⏏ of an open one, one that an earlier session left open (its choices are being read)
 *   step      V lord-vault is at it     R root was asked     A root answered, and nobody has looked yet     E it has ended
 *   ending    done     an error     an error, and it is open all the same (root's answer was lost)     in use the first time     in use until the request ends
 *   moment    none, a lock, a sleep, both in either order, Cancel, ⏏, a time without use, a sign-out, lord-server killed (and the next session's lock or sleep)
 *   choices   nothing, sleep, lock, both
 *
 * Each case runs in a process of its own, with a pretend lord-vault and root; what is open is in memory they share, so that a session that died leaves it as a kernel
 * would. After it, whatever the case: what had to close is closed, what is still open is known (it closes at the next moment), and nothing waits for ever. */
#include "admin.h"
#include "bgsave.h"
#include "fsops.h"
#include "safe/safe.h"
#include "safe/safeconf.h"
#include "safe/safelist.h"
#include "safe/safewait.h"
#include "sec/json.h"
#include "vault/fidodev.h"
#include "vault/vclient.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define UUID "0123abcd-0000-4000-8000-0123456789ab"
int safe_grows = 1;                             /* safe.h SAFE_GROWS */
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

/* what outlives a session: the kernel's */
typedef struct { SafeOpen open[8]; int n, gone, closes; } Kernel;
static Kernel *K;
static char home[200], file[256];

/* ---- lord-vault ---- */
static volatile int gate, in_vault;
static void (*hook)(const char *, size_t);
int vc_available(void) { return 1; }
int vc_start(void) { return 0; }
void vc_set_safe_hook(void (*fn)(const char *, size_t)) { hook = fn; }
int vc_request_wait_fds(const char *j, size_t n, int *fds, int nfds, char **rep, size_t *rn, int ms) {
    (void)ms;
    char q[4096];
    snprintf(q, sizeof q, "%.*s", (int)n, j);
    __atomic_add_fetch(&in_vault, 1, __ATOMIC_ACQ_REL);
    while (gate) usleep(200);
    for (int i = 0; i < nfds; i++) close(fds[i]);
    if (asprintf(rep, "{\"ok\":true,\"uuid\":\"" UUID "\",\"off\":16777216,\"len\":1056964608,\"kept\":-1%s,\"slots\":[{\"slot\":0,\"kind\":\"password\"},{\"slot\":1,\"kind\":\"recovery\"}]}",
                 strstr(q, "safe-twin") ? ",\"len2\":134217728,\"max2\":1056964608" : strstr(q, "safe-create") ? ",\"recovery\":\"7KQ2M-XW4TB-9HRF3-C8VNZ-P5D1J-G6YSE-2TKMA-R4BXQ\"" : "") < 0) abort();
    *rn = strlen(*rep);
    return 0;
}
int vc_ctl_fds(const char *j, int *fds, int nfds) { if (strstr(j, "safe-cancel")) gate = 0; for (int i = 0; i < nfds; i++) close(fds[i]); return 0; }
int fidodev_list(FidoDev *d, int m) { (void)d; (void)m; return 0; }
int fidodev_open(const char *p) { (void)p; return -1; }

/* ---- root ---- */
enum { E_OK, E_ERR, E_LOST, E_BUSY, E_HELD, ENDINGS };
static int grow;
static int apipe[2], next_admin = 1, ending, spoiled;
static int nopened, lost_at;                                 /* which opening goes wrong */
static struct { int id; char act[16], arg[1024]; } q[32];
static int nq;
int admin_fd(void) { return apipe[0]; }
int admin_send(const char *a, const char *arg, size_t n) {
    if (nq == 32) return -1;
    q[nq].id = next_admin;
    snprintf(q[nq].act, sizeof q[0].act, "%s", a);
    snprintf(q[nq++].arg, sizeof q[0].arg, "%.*s", (int)n, arg);
    if (write(apipe[1], "x", 1) < 0 && errno != EAGAIN) abort();
    return next_admin++;
}
int admin_send_fd(const char *a, const char *arg, size_t n, int fd) { close(fd); return admin_send(a, arg, n); }
static int open_it(const char *path) {
    struct stat st;
    if (stat(path, &st)) return -1;
    SafeOpen *o = &K->open[K->n++];
    memset(o, 0, sizeof *o);
    o->id = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino };
    o->maj = 254; o->min = (unsigned)K->n;
    snprintf(o->file, sizeof o->file, "%s", path);
    /* (one that grows is waited for until there is room in it: never, here, but for a moment) */
    snprintf(o->mount, sizeof o->mount, "%s/mnt%d", home, K->n);
    mkdir(o->mount, 0700);
    if (grow) { o->grows = 1; o->off = 16 << 20; o->max = 100ull << 30; }
    return 0;
}
/* the first thing asked, done. The ending is for the first one of its kind */
static void root_does(void (*say_it)(int, const char *, const char *)) {
    char act[16], arg[1024], id[64], m[300];
    if (!nq) return;
    const int who = q[0].id;
    snprintf(act, sizeof act, "%s", q[0].act); snprintf(arg, sizeof arg, "%s", q[0].arg);
    memmove(q, q + 1, sizeof q[0] * (size_t)--nq);
    const int bad = (!spoiled && ((!strcmp(act, "safe-open") && (ending == E_ERR || ending == E_LOST) && nopened == lost_at) || (!strcmp(act, "safe-close") && ending == E_BUSY))) || (!strcmp(act, "safe-close") && ending == E_HELD);
    if (!strcmp(act, "safe-open")) nopened++;
    if (bad) spoiled = 1;
    if (!strcmp(act, "safe-open")) {
        const char *p = strrchr(arg, '\n') + 1;
        if (bad && ending == E_ERR) { say_it(who, "ERR", "safe.failed"); return; }
        if (open_it(p)) { say_it(who, "ERR", "safe.missing"); return; }
        snprintf(m, sizeof m, "%.299s", K->open[K->n - 1].mount);
        if (bad) say_it(who, "ERR", "admin.actionFailed"); else say_it(who, "OK", m);
        return;
    }
    if (!strcmp(act, "safe-grow")) { say_it(who, "ERR", "safe.in-use"); return; }
    if (strcmp(act, "safe-close")) { say_it(who, "OK", "thawed"); return; }
    if (!strcmp(act, "safe-close")) K->closes++;
    if (!strcmp(act, "safe-close") && bad) { say_it(who, "ERR", "safe.busy"); return; }
    for (int i = 0; i < K->n; i++) {
        snprintf(id, sizeof id, "%u.%u.%llu", K->open[i].id.maj, K->open[i].id.min, (unsigned long long)K->open[i].id.ino);
        if (!strcmp(arg, id)) { K->open[i] = K->open[--K->n]; say_it(who, "OK", "closed"); return; }
    }
    say_it(who, "ERR", "safe.missing");
}
static void reply(int id, const char *kind, const char *text) { safe_admin_reply(id, kind, text); }
void admin_dispatch(void (*fn)(int, const char *, const char *)) { char b; while (read(apipe[0], &b, 1) == 1) {} while (nq) root_does(fn); }

int safelist(SafeOpen *o, int max) { int n = K->n < max ? K->n : max; memcpy(o, K->open, sizeof *o * (size_t)n); return n; }
int safelist_find(const SafeId *id, SafeOpen *o) { for (int i = 0; i < K->n; i++) if (safedm_same(&K->open[i].id, id)) { if (o) *o = K->open[i]; return 1; } return 0; }
int safelist_io(const SafeOpen *o, uint64_t *n) { (void)o; *n = 100; return 0; }
void safelist_refresh(void) {}
int safelist_room(const char *mount, struct statvfs *v) { (void)mount; (void)v; return -1; }
int safelist_gone(const SafeId *id) { return K->gone && id->ino; }
int safelist_holds(const char *p) { (void)p; return 0; }
int (*safelist_remote)(const char *);
int safelist_seen_clear(const char *m) { (void)m; return 0; }
void safelist_will_open(void) {}
int safelist_inside(const char *p) { (void)p; return 0; }
int safelist_users(const SafeOpen *o, SafeUser *u, int max) { (void)o; (void)max; snprintf(u[0].app, 64, "Writer"); snprintf(u[0].file, 256, "a.odt"); return 1; }
int fsops_remote_path(const char *p) { (void)p; return 0; }
void fsops_set_in_use(int (*fn)(const char *)) { (void)fn; }
void fsops_set_waiting(int (*fn)(const char *)) { (void)fn; }
void fsops_set_broken(int (*fn)(const char *)) { (void)fn; }
void fsops_set_growing(double (*more)(const char *), void (*room_)(const char *, uint64_t, int (*)(const void *), const void *)) { (void)more; (void)room_; }
const char *fsops_home(void) { return home; }
int fsops_resolve_target(const char *p, char *out, size_t n, char *d, size_t dn, int *down) { (void)d; (void)dn; (void)down; snprintf(out, n, "%s", p); return 0; }
int bgsave_put(const char *dst, const char *tmp, const char *data, size_t len, unsigned f) { (void)dst; (void)tmp; (void)data; (void)len; (void)f; return 0; }
void bgsave_flush(const char *dst) { (void)dst; }
static int room(const char *f, uint64_t *l, uint64_t *m) { (void)f; *l = 100ull << 30; *m = 512ull << 20; return 0; }

/* ---- one case ---- */
enum { R_OPEN, R_MAKE, R_SMALLER, R_EJECT, R_EARLIER, REQS };
enum { S_V, S_R, S_A, S_R2, S_A2, S_E, STEPS };         /* R2, A2: the second one of a smaller copy */
enum { M_NONE, M_LOCK, M_SLEEP, M_LOCK_SLEEP, M_SLEEP_LOCK, M_CANCEL, M_EJECT, M_IDLE, M_OUT, M_KILLED_LOCK, M_KILLED_SLEEP, MOMENTS };
static const char *const RN[] = { "opening", "making", "smaller copy", "eject", "earlier session" }, *const SN[] = { "V", "R", "A", "R2", "A2", "E" }, *const EN[] = { "done", "error", "error but open", "in use", "in use until it ends" },
    *const MN[] = { "nothing", "lock", "sleep", "lock+sleep", "sleep+lock", "Cancel", "eject", "idle", "sign-out", "killed, then lock", "killed, then sleep" };
static char log_[1 << 15];
static void say(int id, const char *what, const char *json) { char t[600]; snprintf(t, sizeof t, "%d:%s %.500s\n", id, what, json ? json : ""); strncat(log_, t, sizeof log_ - strlen(log_) - 1); }
static int ended(int id) { char a[32], b[32]; snprintf(a, sizeof a, "%d:done ", id); snprintf(b, sizeof b, "%d:error ", id); return !id || strstr(log_, a) || strstr(log_, b); }
static void loop(int root) { safe_dispatch(); if (root && nq) root_does(reply); usleep(300); }
#define UNTIL(c, root) do { for (double e_ = now_ms() + 4000; !(c) && now_ms() < e_;) loop(root); } while (0)
/* everything there is to do is done; the time is the real one, so whatever is asked again later is waited for */
static void quiet(void) { int still = 0; for (double e = now_ms() + 4000; still < 12 && now_ms() < e;) { safe_tick(now_ms()); loop(1); still = nq || safe_closing() ? 0 : still + 1; } }
static int is_open(void) { return K->n; }
static int ask_smaller(const char *to) { SafeSecret s = { "password", "correct horse", 13 }; SafeReq r = { .what = SAFE_SHRINK, .path = file, .to = to, .way = "password", .secret = &s, .nsecret = 1 }; return safe_request(&r); }
/* its choices can be set: it is known. The thread that reads them (an earlier session's safe) may not have had a CPU yet, and quiet() doesn't see it: waited for */
static int known(const char *path, int sl, int lk, int idle) { int k = 0; for (double e = now_ms() + 4000; !(k = safe_set_closing(path, sl, lk, idle)) && now_ms() < e;) { safe_tick(now_ms()); loop(1); } return k; }
static int ask(int what, const char *path) { SafeSecret s = { "password", "correct horse", 13 }; SafeReq r = { .what = what, .path = path, .password = what == SAFE_CREATE, .size = 1024.0 * 1024 * 1024, .way = what == SAFE_OPEN ? "password" : NULL, .secret = &s, .nsecret = what != SAFE_CLOSE }; return safe_request(&r); }

/* ⏏ of one that is in use until later is asked of it once: it stays */
#define BAD(...) do { printf("FAIL %s, step %s, %s, %s, choices %s%s%s: ", RN[req], SN[step], EN[end], MN[mom], sl ? "sleep " : "", lk ? "lock" : "", sl || lk ? "" : "none"); printf(__VA_ARGS__); puts(""); printf("%s", log_); return 1; } while (0)
static int one(int req, int step, int end, int mom, int sl, int lk) {
    char made[256];
    snprintf(made, sizeof made, "%s/New.safe", home);
    char small[300];
    snprintf(small, sizeof small, "%s/Papers (smaller).safe", home);
    const char *path = req == R_MAKE ? made : file;
    int id = 0;
    ending = end;
    if (req == R_EARLIER) { ending = E_OK; if (open_it(file)) return 2; ending = end; if (step == S_V) gate = 1; }
    if (safe_start(say)) return 2;
    /* where the request is */
    if (req == R_EARLIER) { if (step == S_V) UNTIL(in_vault, 0); else { quiet(); known(file, sl, lk, mom == M_IDLE ? 5 : 0); } }
    else {
        if (req == R_EJECT) { const int e = ending; ending = E_OK; const int o = ask(SAFE_OPEN, file); UNTIL(ended(o), 1); ending = e; spoiled = 0; }
        else gate = step == S_V;
        const int before = in_vault;
        id = req == R_SMALLER ? ask_smaller(small) : ask(req == R_OPEN ? SAFE_OPEN : req == R_MAKE ? SAFE_CREATE : SAFE_CLOSE, path);
        if (!id) BAD("not begun");
        if (step == S_V) UNTIL(in_vault > before, 0);
        else {
            UNTIL(nq, 0);
            if (step >= S_A) { root_does(reply); usleep(15000); }                     /* its thread has ended; nobody has looked */
            if (step == S_R2 || step == S_A2) UNTIL(nq || ended(id), 0);
            if (step == S_A2) { root_does(reply); usleep(15000); }
            if (step == S_E) UNTIL(ended(id), 1);
        }
    }
    /* the moment */
    int closes = 0;
    if (mom == M_LOCK || mom == M_LOCK_SLEEP) { safe_moment("lock"); closes |= lk; }
    if (mom == M_SLEEP || mom == M_LOCK_SLEEP || mom == M_SLEEP_LOCK) { safe_moment("sleep"); closes |= sl; }
    if (mom == M_SLEEP_LOCK) { safe_moment("lock"); closes |= lk; }
    if (mom == M_CANCEL && id) safe_cancel(id);
    if (mom == M_EJECT) { gate = 0; UNTIL(ended(id), 1); if (ending == E_HELD) ending = E_OK; ask(SAFE_CLOSE, path); closes = req != R_SMALLER; }
    gate = 0;
    /* what a smaller copy opens after it was told to stop */
    const int opened_then = nopened, stops = req == R_SMALLER && (mom == M_CANCEL || closes);
    if (mom == M_OUT) {
        const double t0 = now_ms();
        safe_stop();
        /* in use: lord-sessiond closes it for certain once this process has ended. It asks twice, so what was in use for a moment closes */
        if (is_open() && end != E_HELD) BAD("open after the sign-out");
        if (now_ms() - t0 > 3000) BAD("a sign-out of %.0f ms", now_ms() - t0);
        return 0;
    }
    if (mom >= M_KILLED_LOCK) _exit(77);                                              /* the next session goes on (main) */
    /* what was asked before the moment is root's, and counts; nothing more is asked */
    int asked_before = 0;
    for (int i = 0; i < nq; i++) asked_before += !strcmp(q[i].act, "safe-open");
    UNTIL(ended(id), 1);
    if (!ended(id)) BAD("it never ended");
    if (stops && nopened > opened_then + asked_before) BAD("%d more opened after it was told to stop", nopened - opened_then - asked_before);
    if (ending == E_HELD) ending = E_OK;
    quiet();
    if (mom == M_IDLE) { if (req == R_EARLIER) known(file, sl, lk, 5); for (double t = now_ms(), x = 0; x <= 420000; x += 60000) { safe_tick(t + x); for (int i = 0; i < 8; i++) loop(1); } quiet(); closes = 1; }
    if (safe_closing()) BAD("something waits for ever: %d", safe_closing());
    /* in use when it was asked to close: it stays, and that is said */
    const int busy = (end == E_BUSY && spoiled) || end == E_HELD;
    /* a smaller copy leaves none open, whatever happened: the old one and the new one closed when it ended, or at the moment that is theirs */
    if (req == R_SMALLER && end < E_BUSY && is_open()) BAD("%d open after a smaller copy", is_open());
    if (closes && !busy && is_open()) BAD("still open");
    if (closes && busy && is_open() && !strstr(log_, "0:left ") && !strstr(log_, "\"busy\"")) BAD("in use, and nobody was told");
    if (closes && busy) for (int i = 0; i < K->n; i++) { /* each one that stayed */ char w[300]; snprintf(w, sizeof w, "0:left {\"path\":\"%s\"", K->open[i].file); if (mom != M_EJECT && req != R_EJECT && !strstr(log_, w)) BAD("in use, and nobody was told of %s", K->open[i].file); }
    /* and what is open is known: with its choices, and the next sleep closes it. (A program has ended by now) */
    if (is_open()) {
        ending = E_OK;
        for (int i = 0; i < K->n; i++) if (!known(K->open[i].file, 1, 1, 0)) BAD("open, and not known: %s", K->open[i].file);
        char *j = safe_list_json();
        if (!strstr(j, path) && !strstr(j, "part.safe")) BAD("open, and not listed: %s", j);
        free(j);
        safe_moment(mom == M_LOCK ? "lock" : "sleep");
        quiet();
        if (is_open()) BAD("open, and the next moment doesn't close it");
    }
    if (req == R_MAKE && end == E_ERR && !access(made, F_OK)) BAD("a file half made was left");
    char part[320];
    snprintf(part, sizeof part, "%s/Papers (smaller).part.safe", home);
    if (req == R_SMALLER && end != E_BUSY && end != E_HELD && !access(part, F_OK)) BAD("a smaller copy half made was left");
    if (req == R_SMALLER && !access(small, F_OK) && !strstr(log_, ":done ")) BAD("a smaller copy that nobody was told of");
    return 0;
}

/* its disk is pulled out: it closes by itself whatever its choices are, once; in use it stays, that is said once, and it is asked again, less and less often */
static int gone_case(int earlier, int held) {
#define SAY(...) do { printf("FAIL its disk is gone (%s, %s): ", earlier ? "an earlier session's" : "opened now", held ? "in use" : "closes"); printf(__VA_ARGS__); printf("\n%s", log_); return 1; } while (0)
    if (earlier && open_it(file)) return 2;
    if (safe_start(say)) return 2;
    if (!earlier) { const int o = ask(SAFE_OPEN, file); UNTIL(ended(o), 1); }
    quiet();
    const double t0 = now_ms();
    for (double x = 0; x < 20000; x += 1000) { safe_tick(t0 + x); for (int i = 0; i < 8; i++) loop(1); }
    if (K->closes || !is_open()) SAY("closed with its disk there");
    double t = safe_timeout(t0 + 20000);
    if (t < 0 || t > 3000) SAY("nobody looks: %.0f ms", t);
    K->gone = 1; ending = held ? E_HELD : E_OK;
    for (double x = 20000; x < 24000; x += 1000) { safe_tick(t0 + x); for (int i = 0; i < 8; i++) loop(1); usleep(5000); loop(1); }
    if (K->closes != 1 || is_open() != held) SAY("%d asked, %d open", K->closes, is_open());
    UNTIL(strstr(log_, held ? "0:left " : "0:closed "), 1);                          /* (its thread's end is read a turn later) */
    if (!strstr(log_, held ? "0:left " : "0:closed ") || !strstr(log_, "\"why\":\"gone\"")) SAY("nobody was told");
    for (double x = 24000; held && x < 20 * 60000; x += 1000) { safe_tick(t0 + x); for (int i = 0; i < 4; i++) loop(1); }
    if (held && (K->closes < 6 || K->closes > 14)) SAY("asked %d times in 20 minutes", K->closes);
    const char *one_ = strstr(log_, "0:left ");
    if (one_ && strstr(one_ + 1, "0:left ")) SAY("told more than once");
    if (held) { ending = E_OK; for (double x = 20 * 60000; is_open() && x < 26 * 60000; x += 1000) { safe_tick(t0 + x); for (int i = 0; i < 8; i++) loop(1); } if (is_open()) SAY("still open once nobody uses it"); }
    return 0;
#undef SAY
}

/* the session after one that was killed */
static int now_[3];
static int next_session(int mom, int sl, int lk) {
    const int had = is_open();
    ending = E_OK; spoiled = nq = gate = 0;
    if (safe_start(say)) return 2;
    if (mom == M_KILLED_LOCK) safe_moment("lock"); else safe_moment("sleep");          /* before lord-vault has said which one it is */
    quiet();
    const int closes = mom == M_KILLED_LOCK ? lk : sl;
    if (had && closes && is_open()) { printf("FAIL the next session: %s, step %s, %s, %s: still open\n%s", RN[now_[0]], SN[now_[1]], EN[now_[2]], MN[mom], log_); return 1; }
    if (is_open()) { char at[PATH_MAX]; snprintf(at, sizeof at, "%s", K->open[0].file); known(at, 1, 1, 0); safe_moment("sleep"); quiet(); if (is_open()) { printf("FAIL the next session: %s, step %s, %s, %s: not known, %d open, %s there %d\n%s", RN[now_[0]], SN[now_[1]], EN[now_[2]], MN[mom], K->n, at, !access(at, F_OK), log_); return 1; } }
    return 0;
}

static int prepare(int sl, int lk, int idle) {
    char d[300];
    snprintf(home, sizeof home, "/tmp/lordos-moments-XXXXXX");
    if (!mkdtemp(home) || pipe2(apipe, O_NONBLOCK)) return -1;
    snprintf(d, sizeof d, "%s/.config", home); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/.config/lordos", home); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/.config/lordos/safes.json", home);
    FILE *f = fopen(d, "w");
    if (!f) return -1;
    fprintf(f, "{\"" UUID "\":{\"sleep\":%s,\"lock\":%s,\"idle\":%d}}", sl ? "true" : "false", lk ? "true" : "false", idle);
    fclose(f);
    snprintf(file, sizeof file, "%s/Papers.safe", home);
    int fd = open(file, O_RDWR | O_CREAT, 0600);
    return fd < 0 || ftruncate(fd, 1 << 30) || close(fd) ? -1 : 0;
}
static void clean(void) {
    static const char *const l[] = { "Papers.safe", "New.safe", "Papers (smaller).safe", "Papers (smaller).part.safe", "mnt1", "mnt2", "mnt3", ".config/lordos/safes.json", ".config/lordos", ".config", "" };
    char p[400];
    for (size_t i = 0; i < sizeof l / sizeof *l; i++) { snprintf(p, sizeof p, "%s/%s", home, l[i]); if (unlink(p)) rmdir(p); }
}

/* SAFE_MOMENTS="req.step.end.moment": that one alone, a hundred times over (their numbers in the enums) */
static const char *now_text(int r, int s, int e, int m) { static char t[40]; snprintf(t, sizeof t, "%d.%d.%d.%d", r, s, e, m); return t; }

int main(void) {
    const char *only = getenv("SAFE_MOMENTS");
    safewait_room = room;
    int cases = 0, bad = 0, running = 0;
    const long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    const int most = cpus > 8 ? 8 : cpus > 1 ? (int)cpus : 1;
    for (int again = 0; again < (only ? 100 : 1); again++) for (int req = 0; req < REQS; req++) for (int step = 0; step < STEPS; step++) for (int end = 0; end < ENDINGS; end++) for (int mom = 0; mom < MOMENTS; mom++) for (int c = 0; c < 4; c++) {
        if ((step == S_R2 || step == S_A2) != 0 && req != R_SMALLER) continue;
        for (int g = 0; g < (req == R_OPEN || req == R_MAKE || req == R_SMALLER ? 2 : 1); g++) {
        if (req == R_EJECT && (step == S_V || end == E_ERR || end == E_LOST)) continue;            /* ⏏ asks nothing of lord-vault, and opens nothing */
        if (req == R_EARLIER && ((step != S_V && step != S_E) || end == E_ERR || end == E_LOST)) continue;
        if (only && !strstr(only, now_text(req, step, end, mom))) continue;
        cases++;
        if (running == most) { int st; if (wait(&st) > 0) { bad += !WIFEXITED(st) || WEXITSTATUS(st); running--; } }
        fflush(NULL);
        pid_t p = fork();
        if (p < 0) return 1;
        running++;
        if (p) continue;
        alarm(40);
        now_[0] = req; now_[1] = step; now_[2] = end;
        safe_grows = req != R_MAKE || g;                                          /* making one: of a fixed size too, as LordOS does without it */
        grow = req != R_SMALLER && g; lost_at = req == R_SMALLER ? g : 0;         /* a smaller copy: which of its two goes wrong */
        signal(SIGPIPE, SIG_IGN);
        K = mmap(NULL, sizeof *K, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (K == MAP_FAILED || prepare(c & 1, c >> 1, mom == M_IDLE ? 5 : 0)) _exit(3);
        /* what lord-server says to its log isn't this test's */
        int null = open("/dev/null", O_WRONLY);
        dup2(null, 2);
        pid_t s = fork();
        if (!s) { int r = one(req, step, end, mom, c & 1, c >> 1); fflush(stdout); _exit(r); }
        int st = 0, r;
        waitpid(s, &st, 0);
        r = WIFEXITED(st) ? WEXITSTATUS(st) : 9;
        if (r == 77) {
            s = fork();
            if (!s) { int e = next_session(mom, c & 1, c >> 1); fflush(stdout); _exit(e); }
            waitpid(s, &st, 0);
            r = WIFEXITED(st) ? WEXITSTATUS(st) : 9;
        }
        if (r > 1) printf("FAIL %s, step %s, %s, %s, choices %d: ended with %d\n", RN[req], SN[step], EN[end], MN[mom], c, r);
        clean();
        fflush(stdout);
        _exit(r != 0);
        }
    }
    for (int st; running > 0 && wait(&st) > 0; running--) bad += !WIFEXITED(st) || WEXITSTATUS(st);
    for (int c = 0; !only && c < 4; c++) {
        cases++;
        fflush(NULL);
        pid_t p = fork();
        if (!p) {
            alarm(60);
            K = mmap(NULL, sizeof *K, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
            if (K == MAP_FAILED || prepare(0, 0, 0)) _exit(3);
            dup2(open("/dev/null", O_WRONLY), 2);
            int r = gone_case(c & 1, c >> 1);
            clean(); fflush(stdout); _exit(r);
        }
        int st = 0;
        waitpid(p, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st)) { bad++; printf("FAIL its disk is gone, case %d: %d\n", c, st); }
    }
    printf("safe-moments-test: %d cases, %d failed\n", cases, bad);
    return bad != 0;
}
