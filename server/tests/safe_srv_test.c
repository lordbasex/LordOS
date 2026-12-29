/* safe_srv_test.c — lord-server's side of a safe (src/safe/safe.c) with a pretend lord-vault, root helper and kernel: answers
 * that a hostile file could cause, and every change of the session (the lock, sleep, sign-out, another user) arriving in the
 * middle of a request. */
#include "safe/safewait.h"
#include "safe/safegrow.h"
#include "admin.h"
#include "bgsave.h"
#include "fsops.h"
#include "safe/safe.h"
#include "safe/safeconf.h"
#include "safe/safelist.h"
#include "sec/json.h"
#include "vault/fidodev.h"
#include "vault/vclient.h"

#include <sys/file.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

int safe_grows = 1;                             /* safe.h SAFE_GROWS: what follows is with it, but for the part that turns it off */
static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* ---- what is saved: on the disk only once it was waited for ---- */
static char saving[1 << 16];
static int to_disk;                             /* safes.json is really written (the marks' tests) */
static char marked[4096];                       /* what the disk had when lord-vault was asked */
int bgsave_put(const char *dst, const char *tmp, const char *data, size_t len, unsigned f) {
    (void)tmp; (void)f;
    snprintf(saving, sizeof saving, "%.*s", (int)len, data);
    FILE *o = to_disk ? fopen(dst, "w") : NULL;
    if (o) { fputs(saving, o); fclose(o); }
    return 0;
}
void bgsave_flush(const char *dst) { (void)dst; const char *u = strstr(saving, "\"unnoted\":"); snprintf(marked, sizeof marked, "%s", u ? u : "none"); }

/* ---- lord-vault ---- */
#define UUID "0123abcd-0000-4000-8000-0123456789ab"
#define OKREP(more) "{\"ok\":true,\"uuid\":\"" UUID "\",\"off\":16777216,\"len\":1056964608,\"kept\":-1" more ",\"slots\":[{\"slot\":0,\"kind\":\"password\"},{\"slot\":1,\"kind\":\"recovery\"}]}"
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char vault_rep[8192], vault_req[8192], ctl[1024];
static volatile int gate, in_vault, cancels, writing;      /* gate: lord-vault is at it until it is 0; writing: a cancel doesn't stop it any more */
static void (*hook)(const char *, size_t);
int vc_available(void) { return 1; }
static pthread_t main_thread;
static int started;
int vc_start(void) { started++; check(pthread_equal(pthread_self(), main_thread), "lord-vault is started by the main thread"); return 0; }
void vc_set_safe_hook(void (*fn)(const char *, size_t)) { hook = fn; }
static char file[256], home[128];
static int locked;                              /* the safe's file was locked when lord-vault was asked */
static int vault_r;                             /* what it returns: 0 answered, -1 not sent, VC_TIMEOUT */
int vc_request_wait_fds(const char *j, size_t n, int *fds, int nfds, char **rep, size_t *rn, int ms) {
    (void)ms;
    *rep = NULL;
    pthread_mutex_lock(&mu);
    snprintf(vault_req, sizeof vault_req, "%.*s", (int)n, j);
    pthread_mutex_unlock(&mu);
    if (nfds) { int o = open(file, O_RDONLY | O_CLOEXEC); locked = o >= 0 && flock(o, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK; if (o >= 0) close(o); }
    in_vault = 1;
    while (gate) usleep(1000);
    for (int i = 0; i < nfds; i++) close(fds[i]);
    in_vault = 0;
    if (vault_r) return vault_r;
    *rep = strdup(vault_rep);
    *rn = strlen(*rep);
    return 0;
}
int vc_ctl_fds(const char *j, int *fds, int nfds) { snprintf(ctl, sizeof ctl, "%s", j); if (strstr(j, "safe-cancel")) { cancels++; if (!writing) gate = 0; } for (int i = 0; i < nfds; i++) close(fds[i]); return 0; }
int fidodev_list(FidoDev *d, int m) { (void)d; (void)m; return 0; }
int fidodev_open(const char *p) { (void)p; return -1; }

/* ---- root and the kernel ---- */
static int apipe[2], next_admin = 1, last_admin, sent_open, sent_close, auto_reply;
static char sent[4096], sent_arg[4096];
static int freezes, thaws, freeze_id, thaw_id, gate_at_ask;
static SafeOpen opened[4];
static int nopen;
static int busy;
int admin_fd(void) { return apipe[0]; }
static int grows_asked, as_growing;
static struct { int id; char act[16], arg[1024]; } q[16];     /* what root_does hasn't done yet */
static int nq;
int admin_send(const char *a, const char *arg, size_t n) {
    if (!strcmp(a, "safe-grow")) { grows_asked++; return next_admin++; }           /* root doesn't answer it: there is never room ahead */
    snprintf(sent, sizeof sent, "%s", a);
    snprintf(sent_arg, sizeof sent_arg, "%.*s", (int)n, arg);
    if (!strcmp(a, "safe-freeze")) { freezes++; freeze_id = next_admin; gate_at_ask = safewait_is("/media/ana/50% @3@ off/x"); return next_admin++; }
    if (!strcmp(a, "safe-thaw")) { thaws++; thaw_id = next_admin; return next_admin++; }
    if (!strcmp(a, "safe-open")) sent_open++; else sent_close++;
    if (auto_reply && write(apipe[1], "x", 1) < 0) abort();
    if (nq < 16) { q[nq].id = next_admin; snprintf(q[nq].act, 16, "%s", a); snprintf(q[nq++].arg, sizeof q[0].arg, "%.*s", (int)n, arg); }
    return last_admin = next_admin++;
}
int admin_send_fd(const char *a, const char *arg, size_t n, int fd) { close(fd); return admin_send(a, arg, n); }
static void now_open(void) {
    struct stat st;
    if (stat(file, &st)) abort();
    SafeOpen *o = &opened[nopen++];
    memset(o, 0, sizeof *o);
    o->id = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino };
    snprintf(o->file, sizeof o->file, "%s", file);
    if (as_growing) { o->grows = 1; o->off = 16 << 20; o->max = 100ull << 30; }
    snprintf(o->mount, sizeof o->mount, "/media/ana/50%% @3@ off");
}
static void root_says(void) {                  /* the answer of the last thing asked */
    if (!strcmp(sent, "safe-open")) { now_open(); safe_admin_reply(last_admin, "OK", opened[nopen - 1].mount); }
    else if (busy) safe_admin_reply(last_admin, "ERR", "safe.busy");
    else { nopen = 0; safe_admin_reply(last_admin, "OK", "closed"); }
}
/* the last thing asked, done as root does it: to the file its argument names. busy: nothing closes */
static int pending(void) { return nq > 0; }
static void root_does(void) {
    char id[64], arg[1024], act[16];
    if (!nq) return;
    const int who = q[0].id;
    snprintf(arg, sizeof arg, "%s", q[0].arg); snprintf(act, sizeof act, "%s", q[0].act);
    memmove(q, q + 1, sizeof q[0] * (size_t)--nq);
    char *nl = strrchr(arg, '\n');
    if (!strcmp(act, "safe-open")) {
        struct stat st;
        SafeOpen *o = &opened[nopen];
        if (!nl || stat(nl + 1, &st)) { safe_admin_reply(who, "ERR", "safe.missing"); return; }
        memset(o, 0, sizeof *o);
        o->id = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino };
        o->readonly = !strncmp(arg, "ro", 2);
        snprintf(o->file, sizeof o->file, "%s", nl + 1);
        snprintf(o->mount, sizeof o->mount, "%s/mnt%d", home, o->readonly ? 0 : 1);
        nopen++;
        safe_admin_reply(who, "OK", o->mount);
        return;
    }
    if (busy) { safe_admin_reply(who, "ERR", "safe.busy"); return; }
    for (int i = 0; i < nopen; i++) {
        snprintf(id, sizeof id, "%u.%u.%llu", opened[i].id.maj, opened[i].id.min, (unsigned long long)opened[i].id.ino);
        if (!strncmp(arg, id, strlen(id))) { opened[i] = opened[--nopen]; safe_admin_reply(who, "OK", "closed"); return; }
    }
    safe_admin_reply(who, "ERR", "safe.missing");
}
void admin_dispatch(void (*fn)(int, const char *, const char *)) {
    char b;
    if (read(apipe[0], &b, 1) != 1) return;
    if (!strcmp(sent, "safe-open")) { now_open(); fn(last_admin, "OK", opened[nopen - 1].mount); }
    else if (busy) fn(last_admin, "ERR", "safe.busy");
    else { nopen = 0; fn(last_admin, "OK", "closed"); }
}
int safelist(SafeOpen *o, int max) { int n = nopen < max ? nopen : max; memcpy(o, opened, sizeof *o * (size_t)n); return n; }
int safelist_room(const char *mount, struct statvfs *v) { (void)mount; (void)v; return -1; }
int safelist_gone(const SafeId *id) { (void)id; return 0; }
int safelist_find(const SafeId *id, SafeOpen *o) { for (int i = 0; i < nopen; i++) if (opened[i].id.ino == id->ino) { if (o) *o = opened[i]; return 1; } return 0; }
static uint64_t io = 100;
static uint64_t room_left = 100ull << 30, room_limit = 512ull << 20;
static int looks;
static int room(const char *f, uint64_t *l, uint64_t *m) { (void)f; looks++; *l = room_left; *m = room_limit; return 0; }
int safelist_io(const SafeOpen *o, uint64_t *n) { (void)o; *n = io; return 0; }
void safelist_refresh(void) {}
int safelist_holds(const char *p) { (void)p; return 0; }
static int in_use_set;
int (*safelist_remote)(const char *);
int fsops_remote_path(const char *p) { (void)p; return 0; }
void fsops_set_in_use(int (*fn)(const char *)) { in_use_set = fn == safelist_holds; }
static int waiting_set;
int safelist_seen_clear(const char *m) { (void)m; return 0; }
void fsops_set_waiting(int (*fn)(const char *)) { waiting_set = fn == safewait_is; }
static int growing_set;
void fsops_set_broken(int (*fn)(const char *)) { (void)fn; }
void fsops_set_growing(double (*more)(const char *), void (*room_)(const char *, uint64_t, int (*)(const void *), const void *)) { growing_set = more == safegrow_more && room_ == safegrow_room; }
static int will;
void safelist_will_open(void) { will++; }
int safelist_inside(const char *p) { (void)p; return 0; }
static const char *user_app = "Wri\"ter", *user_file = "a@1@%.odt";
int safelist_users(const SafeOpen *o, SafeUser *u, int max) { (void)o; (void)max; snprintf(u[0].app, 64, "%s", user_app); snprintf(u[0].file, 256, "%s", user_file); return 1; }
const char *fsops_home(void) { return home; }
int fsops_resolve_target(const char *p, char *out, size_t n, char *d, size_t dn, int *down) { (void)d; (void)dn; (void)down; snprintf(out, n, "%s", p); return 0; }

/* ---- the desktop ---- */
static char log_[1 << 16], last_json[8192];
static int bad_json;
static void say(int id, const char *what, const char *json) {
    char t[9000];
    snprintf(t, sizeof t, "%d:%s ", id, what);
    strncat(log_, t, sizeof log_ - strlen(log_) - 1);
    if (!json) return;
    snprintf(last_json, sizeof last_json, "%s", json);
    JDoc d;
    if (json_parse(json, strlen(json), &d, NULL, 0)) { bad_json++; printf("not JSON: %s\n", json); } else json_free(&d);
}
static int saw(const char *s) { return strstr(log_, s) != NULL; }
static void pump(int ms) { for (double e = now_ms() + ms; now_ms() < e;) { safe_dispatch(); usleep(1000); } }
#define UNTIL(c) do { for (double e_ = now_ms() + 5000; !(c) && now_ms() < e_;) { safe_dispatch(); usleep(1000); } } while (0)
static void fresh(void) { log_[0] = last_json[0] = ctl[0] = sent[0] = 0; sent_open = sent_close = cancels = busy = nq = 0; gate = in_vault = 0; snprintf(vault_rep, sizeof vault_rep, "%s", OKREP("")); }
static int ask(int what) { SafeSecret s = { "password", "correct horse", 13 }; SafeReq r = { .what = what, .path = file, .way = what == SAFE_OPEN ? "password" : NULL, .secret = &s, .nsecret = 1 }; return safe_request(&r); }
static int times(const char *s) { int n = 0; for (const char *p = log_; (p = strstr(p, s)); p += strlen(s)) n++; return n; }
static void *let_go(void *ms) { usleep((useconds_t)(intptr_t)ms * 1000); gate = 0; return NULL; }
static int ended(int id) { char a[32], b[32]; snprintf(a, sizeof a, "%d:done ", id); snprintf(b, sizeof b, "%d:error ", id); return saw(a) || saw(b); }
static void close_all(void) { if (nopen) { fresh(); int i = ask(SAFE_CLOSE); UNTIL(sent_close); root_says(); UNTIL(ended(i)); } pump(10); }

static const char *ino_of(const char *p) { static char t[32]; struct stat st; snprintf(t, sizeof t, ".%llu", stat(p, &st) ? 0ull : (unsigned long long)st.st_ino); return t; }
#define REC ",\"recovery\":\"ABCDE-FGHJK-MNPQR-STVWX-YZ234-56789-ABCDE-FGHJK\""
#define OTHER "{\"ok\":true,\"uuid\":\"99999999-0000-4000-8000-0123456789ab\",\"off\":16777216,\"len\":1056964608,\"kept\":-1,\"slots\":[{\"slot\":0,\"kind\":\"password\"},{\"slot\":1,\"kind\":\"recovery\"}]}"

int main(void) {
    main_thread = pthread_self();
    safewait_room = room;
    snprintf(home, sizeof home, "/tmp/lordos-safesrv-XXXXXX");
    if (!mkdtemp(home) || pipe2(apipe, O_NONBLOCK)) return 1;
    snprintf(file, sizeof file, "%s/Papers.safe", home);
    int fd = open(file, O_RDWR | O_CREAT, 0600);
    if (fd < 0 || ftruncate(fd, 1 << 30)) return 1;
    close(fd);
    /* one that an earlier session left open, and what it closes for: a choice of its own, which lord-vault has to say which safe
     * it is to find. The screen locks before it has answered, and its answer is that it can't: it closes all the same */
    char dir[2][200], conf[256];
    snprintf(dir[0], sizeof dir[0], "%s/.config", home); snprintf(dir[1], sizeof dir[1], "%s/.config/lordos", home); snprintf(conf, sizeof conf, "%s/.config/lordos/safes.json", home);
    FILE *cf = mkdir(dir[0], 0700) || mkdir(dir[1], 0700) ? NULL : fopen(conf, "w");
    if (!cf) return 1;
    fputs("{\"" UUID "\":{\"sleep\":false,\"lock\":true,\"idle\":0}}", cf);
    fclose(cf);
    fresh();
    now_open();
    snprintf(vault_rep, sizeof vault_rep, "{\"error\":\"failed\"}");
    gate = 1;
    check(!safe_start(say) && in_use_set && growing_set, "start");
    UNTIL(in_vault);
    safe_moment("lock");
    check(!sent_close && safe_closing() > 0, "its choices aren't known yet: it counts as closing");
    gate = 0;
    UNTIL(sent_close);
    check(sent_close == 1, "they can't be known: closed");
    busy = 1;                                   /* something uses it: it stays, still with no choices known */
    if (sent_close) { root_says(); UNTIL(saw("0:left ")); }
    static const char *const both[] = { "lock", "sleep" };
    for (int m = 0; m < 2; m++) {
        fresh();
        busy = 1;
        check(safe_moment(both[m]) == 1, "%s, later: it is closed too", both[m]);
        UNTIL(sent_close);
        if (sent_close) { root_says(); UNTIL(saw("0:left ")); }
        check(saw("0:left ") && !safe_closing(), "%s: %s", both[m], last_json);
    }
    /* the file at its path is another one by now (it was moved, and one with an id of its own put there): what lord-vault says of
     * that one is not what is open */
    char aside[300];
    snprintf(aside, sizeof aside, "%s/aside", home);
    if (rename(file, aside)) return 1;
    int nf = open(file, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (nf < 0 || ftruncate(nf, 1 << 30)) return 1;
    close(nf);
    fresh();
    snprintf(vault_rep, sizeof vault_rep, "%s", OTHER);
    vault_req[0] = 0;
    double t1 = now_ms() + 20000;
    safe_tick(t1);
    pump(30);
    check(!vault_req[0], "lord-vault isn't asked about another file");
    int other = ask(SAFE_INFO);                 /* the person looks at the new one, and chooses for it */
    UNTIL(ended(other));
    check(saw("done"), "%s", log_);
    check(safe_set_closing(file, 0, 0, 0) == 1, "the new one's choices");
    fresh();
    busy = 1;
    check(safe_moment("sleep") == 1, "the one that is open closes all the same");
    UNTIL(sent_close);
    if (sent_close) { root_says(); UNTIL(saw("0:left ")); }
    /* the new one opens too: two are open, and each closes for its own choices */
    fresh();
    snprintf(vault_rep, sizeof vault_rep, "%s", OTHER);
    snprintf(opened[0].file, sizeof opened[0].file, "%s", aside);
    other = ask(SAFE_OPEN);
    UNTIL(sent_open);
    root_says();
    UNTIL(ended(other));
    check(nopen == 2, "%d open", nopen);
    char *two = safe_list_json(), aq[340];
    snprintf(aq, sizeof aq, "\"%s\"", file);
    char *first = two ? strstr(two, aq) : NULL;
    check(first && !strstr(first + 1, aq) && strstr(two, aside), "each with the path it has: %s", two);
    free(two);
    fresh();
    busy = 1;
    check(safe_moment("lock") == 1, "one of them on lock");
    UNTIL(sent_close);
    check(strstr(sent_arg, ino_of(aside)) != NULL, "the first: %s", sent_arg);
    if (sent_close) { root_says(); UNTIL(saw("0:left ")); }
    /* eject on the path: the one that is there; and once it is closed, the one the desktop still shows there */
    for (int e = 0; e < 2; e++) {
        fresh();
        busy = e;                               /* the second one stays, for what follows */
        int c = ask(SAFE_CLOSE);
        UNTIL(sent_close || ended(c));
        check(sent_close && strstr(sent_arg, ino_of(e ? aside : file)), "eject %d: %s %s", e, sent_arg, last_json);
        if (sent_close) root_says();
        nopen = 1;                              /* (root_says closes all) */
        UNTIL(ended(c));
    }
    if (rename(aside, file)) return 1;
    snprintf(opened[0].file, sizeof opened[0].file, "%s", file);

    /* it is asked again, not all the time, until it is known; and from then on the person's choices are the ones that count */
    fresh();
    snprintf(vault_rep, sizeof vault_rep, "{\"error\":\"failed\"}");
    double t0 = now_ms() + 60000, w0 = safe_timeout(t0);
    check(w0 >= 0 && w0 <= 300000, "the loop wakes up for it: %.0f ms", w0);
    int asks = 0;
    for (double x = 0; x < 600000; x += 1000) { vault_req[0] = 0; safe_tick(t0 + x); pump(3); asks += vault_req[0] != 0; }
    check(asks >= 1 && asks < 60, "asked again %d times in 10 minutes", asks);
    fresh();
    vault_req[0] = 0;
    for (double x = 600000; x < 1200000 && !vault_req[0]; x += 1000) { safe_tick(t0 + x); pump(3); }
    pump(20);
    check(vault_req[0] != 0, "and again");
    check(!safe_moment("sleep") && !safe_closing(), "it doesn't close on sleep: that is what was chosen");
    check(safe_moment("lock") == 1, "it closes on lock");
    UNTIL(sent_close);
    if (sent_close) { root_says(); UNTIL(saw("0:closed ")); }
    check(saw("0:closed ") && strstr(last_json, "\"why\":\"lock\"") && !nopen && !safe_closing(), "%s", last_json);
    fresh();
    nopen = 0;
    check(ask(SAFE_INFO) > 0, "info");
    UNTIL(last_json[0]);
    check(safe_set_closing(file, 1, 0, 0) == 1, "as they are at first");

    /* what a file can make lord-vault say: its id, above all, which is text of the file's */
    static const char *const ids[] = { "%", "%%", "%@9", "0123456789012345678901234567890123456%@", "012345678901234567890123456789012345%@9", "@999999999@", "\\\",\\\"x\\\":\\\"", "",
        "0123abcd-0000-4000-8000-0123456789a%", "0123abcd-0000-4000-8000-0123456789abc", "0123abcd_0000-4000-8000-0123456789ab" };
    for (size_t i = 0; i < sizeof ids / sizeof *ids; i++) for (int what = SAFE_INFO; what <= SAFE_OPEN; what += 2) {
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "{\"ok\":true,\"uuid\":\"%s\",\"off\":16777216,\"len\":1056964608,\"kept\":1,\"slots\":[{\"slot\":0,\"kind\":\"password\"}]}", ids[i]);
        int id = ask(what);
        UNTIL(ended(id) || sent_open);
        check(!sent_open && strstr(last_json, "\"not-safe\""), "id %zu, %d: %s", i, what, last_json);
        if (sent_open) { root_says(); UNTIL(ended(id)); close_all(); }
    }
    /* and the rest of an answer: numbers and words that are not the ones there are */
    static const char *const odd[] = {
        "{\"ok\":true,\"uuid\":\"" UUID "\",\"off\":1e300,\"len\":-1e300,\"kept\":1e300,\"made\":1e300,\"slots\":[{\"slot\":1e300,\"kind\":\"password\"},{\"slot\":-1,\"kind\":\"key\"},{\"slot\":32,\"kind\":\"key\"},{\"slot\":2,\"kind\":\"x\\\"y\"},{\"kind\":3},7]}",
        "{\"ok\":true,\"uuid\":\"" UUID "\"}", "[]", "7", "{\"ok\":true,\"uuid\":7,\"slots\":{}}", "{\"error\":\"\\\"},{\"}", "nothing", "" };
    for (size_t i = 0; i < sizeof odd / sizeof *odd; i++) for (int what = SAFE_INFO; what <= SAFE_OPEN; what += 2) {
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "%s", odd[i]);
        int id = ask(what);
        UNTIL(ended(id) || sent_open);
        check(!sent_open, "answer %zu reached root: %s", i, sent_arg);
        check(ended(id), "answer %zu, %d: no end", i, what);
        if (sent_open) { root_says(); UNTIL(ended(id)); close_all(); }
        check(!strstr(last_json, "x\\\"y") && !strstr(last_json, "\"32\"") && !strstr(last_json, "-1"), "%s", last_json);
    }
    {   /* a recovery key that isn't one goes nowhere */
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(",\"recovery\":\"\\\"},{\\\"x\\\":\\\"\""));
        SafeReq r = { .what = SAFE_NEWRECOVERY, .path = file, .proof = "password" };
        int id = safe_request(&r);
        UNTIL(ended(id));
        check(strstr(last_json, "\"unsure\"") && !strstr(last_json, "\"x\""), "%s", last_json);
    }
    {   /* a change that a failing disk left halfway: what lord-vault says of it arrives, and an answer that doesn't come isn't "nothing was done" */
        enum { A = 1, R = 2, N = 4, I = 8 };
        static const struct { const char *rep; int ops; const char *has, *hasnt; } says[] = {
            { OKREP(""), A | R, "\"ways\":[", "\"left\"" }, { OKREP(",\"left\":\"data\""), R, "\"left\":\"data\"", "\"code\"" },
            { OKREP(",\"left\":\"\\\",\\\"y\\\":\\\"\""), A | R, "\"left\":\"unsure\"", "\"y\"" }, { OKREP(",\"left\":\"data\""), I, "\"ways\":[", "\"left\"" },
            { OKREP(",\"left\":\"old\""), A | R, "\"left\":\"unsure\"", "\"old\"" }, { OKREP(",\"left\":\"data\""), A, "\"left\":\"unsure\"", "\"data\"" }, { OKREP(",\"left\":\"\""), A | R, "\"ways\":[", "\"left\"" },
            { OKREP(REC), N, "\"recovery\":\"ABCDE-", "\"left\"" }, { OKREP(REC ",\"left\":\"data\""), N, "\"left\":\"data\"", "\"code\"" },
            { OKREP(REC ",\"left\":\"old\""), N, "\"left\":\"old\"", "\"code\"" }, { OKREP(REC ",\"left\":\"unsure\""), N, "\"left\":\"unsure\"", "\"code\"" },
            { OKREP(REC ",\"left\":\"\\\",\\\"y\\\":\\\"\""), N, "\"left\":\"unsure\"", "\"y\"" }, { OKREP(REC ",\"left\":\"old\""), N, "\"recovery\":\"ABCDE-", "\"code\"" },
            { "{\"error\":\"unsure\"}", A | R | N, "\"code\":\"unsure\"", "\"ways\"" }, { "{\"error\":\"failed\"}", A | R | N | I, "\"code\":\"failed\"", "\"ways\"" },
            { "{\"error\":\"wrong\"}", A | R | N | I, "\"code\":\"wrong\"", "\"ways\"" },
            { "{\"error\":\"crash\"}", A | R | N, "\"code\":\"unsure\"", "\"ways\"" }, { "{\"error\":\"crash\"}", I, "\"code\":\"failed\"", "\"ways\"" },
            { "nothing", A | R | N, "\"code\":\"unsure\"", "\"ways\"" }, { "{\"ok\":true,\"uuid\":7}", A | R | N, "\"code\":\"unsure\"", "\"ways\"" } };
        static const int whats[] = { SAFE_ADD, SAFE_REMOVE, SAFE_NEWRECOVERY, SAFE_INFO };
        for (size_t i = 0; i < sizeof says / sizeof *says; i++) for (int w = 0; w < 4; w++) if (says[i].ops & 1 << w) {
            fresh();
            snprintf(vault_rep, sizeof vault_rep, "%s", says[i].rep);
            SafeReq r = { .what = whats[w], .path = file, .proof = "password", .way = whats[w] == SAFE_ADD ? "password" : NULL, .id = whats[w] == SAFE_REMOVE ? "0" : NULL };
            int id = safe_request(&r);
            UNTIL(ended(id));
            check(strstr(last_json, says[i].has) && !strstr(last_json, says[i].hasnt), "answer %zu, %d: %s", i, whats[w], last_json);
            /* a key stays until it is noted; whose a change was is said when the desktop may have to be told of it later */
            check(!safe_cancel(id) && safe_noted(id) == (whats[w] == SAFE_NEWRECOVERY && strstr(last_json, "\"recovery\"") != NULL) && !safe_noted(id), "noted, %zu, %d", i, whats[w]);
            check((strstr(last_json, "/Papers.safe\"") != NULL) == (whats[w] != SAFE_INFO && (strstr(last_json, "\"ways\"") || strstr(last_json, "\"recovery\"") || strstr(last_json, "unsure"))), "whose, %zu, %d: %s", i, whats[w], last_json);
        }
        /* Cancel, or the lock, when lord-vault is already writing: it goes on, and what it answers arrives, a new recovery key first of all.
         * No answer in all the time there is isn't "cancelled" nor "nothing was done"; one that never left is */
        for (int w = 0; w < 4; w++) for (int how = 0; how < 3; how++) for (int end = 0; end < 4; end++) {
            fresh();
            snprintf(vault_rep, sizeof vault_rep, "%s", end == 1 ? "{\"error\":\"crash\"}" : w == 2 ? OKREP(REC ",\"left\":\"old\"") : w == 1 ? OKREP(",\"left\":\"data\"") : OKREP(""));
            vault_r = end == 2 ? VC_TIMEOUT : end == 3 ? -1 : 0;
            gate = 1;
            SafeReq r = { .what = whats[w], .path = file, .proof = "password", .way = whats[w] == SAFE_ADD ? "password" : NULL, .id = whats[w] == SAFE_REMOVE ? "0" : NULL };
            int id = safe_request(&r);
            UNTIL(in_vault);
            if (how == 1) safe_cancel(id);
            if (how == 2) safe_moment("sleep");
            gate = 0;
            UNTIL(ended(id));
            const char *want = !end ? w == 2 ? "\"recovery\":\"ABCDE-" : "\"ways\":[" : w < 3 && end < 3 ? "\"code\":\"unsure\"" : how == 1 && end > 1 ? "\"code\":\"cancelled\"" : "\"code\":\"";
            check(strstr(last_json, want) && (end < 3 || !strstr(last_json, "unsure")), "%d, stopped %d, end %d: %s", whats[w], how, end, last_json);
            if (!end && (w == 1 || w == 2)) check(strstr(last_json, w == 1 ? "\"left\":\"data\"" : "\"left\":\"old\"") != NULL, "%s", last_json);
            vault_r = 0;
            safe_noted(id);
        }
        /* the disk took one of the header's two copies: said of what was done, never of a look at it */
        static const char *const one[] = { ",\"one\":true", ",\"one\":false", ",\"one\":\"true\"", "" };
        for (int v = 0; v < 4; v++) for (int w = 0; w < 4; w++) {
            fresh();
            snprintf(vault_rep, sizeof vault_rep, OKREP("%s%s"), one[v], w == 2 ? REC : "");
            SafeReq r = { .what = whats[w], .path = file, .proof = "password", .way = whats[w] == SAFE_ADD ? "password" : NULL, .id = whats[w] == SAFE_REMOVE ? "0" : NULL };
            int id = safe_request(&r);
            UNTIL(ended(id));
            check((strstr(last_json, "\"one\":true") != NULL) == (!v && w < 3) && !strstr(last_json, "\"code\""), "one copy %d, %d: %s", v, whats[w], last_json);
            safe_noted(id);
        }
        /* the desktop's style changes: its JavaScript is another one, which is told of the keys that nobody has written down, once each. One that is
         * being made then is told when it is, and only then */
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(REC ",\"left\":\"old\""));
        SafeReq r = { .what = SAFE_NEWRECOVERY, .path = file, .proof = "password" };
        int a = safe_request(&r);
        UNTIL(ended(a));
        gate = 1;
        int b = safe_request(&r);
        UNTIL(in_vault);
        char da[32], db[32];
        snprintf(da, sizeof da, "%d:done ", a); snprintf(db, sizeof db, "%d:done ", b);
        log_[0] = last_json[0] = 0;
        safe_desktop_started();
        pump(20);
        check(times(da) == 1 && !saw(db) && strstr(last_json, "\"recovery\":\"ABCDE-") && strstr(last_json, "\"left\":\"old\"") && strstr(last_json, "/Papers.safe\""), "told again: %s %s", log_, last_json);
        gate = 0;
        UNTIL(ended(b));
        pump(20);
        check(times(da) == 1 && times(db) == 1, "%s", log_);
        /* a lock stops what is on its way, and only that: these are answered, and nobody has written them down */
        safe_moment("lock");
        log_[0] = 0;
        safe_desktop_started();
        pump(20);
        check(times(da) == 1 && times(db) == 1, "after a lock too: %s", log_);
        check(!safe_cancel(a) && safe_noted(a) == 1, "the first is noted, which stopping isn't");
        fresh();
        safe_desktop_started();
        pump(20);
        check(!saw(da) && times(db) == 1, "the other is told again: %s", log_);
        check(safe_noted(b) == 1, "the second too");
        fresh();
        safe_desktop_started();
        pump(20);
        check(!log_[0], "and nothing more: %s", log_);

        /* M2: a new recovery key that nobody wrote down goes with the session, or with this process. The safe is marked before lord-vault is asked, and
         * whoever starts next says it, until another one is noted */
        to_disk = 1;
        static const struct { const char *rep; int r, crash, note, told, at; } M[] = {
            { OKREP(REC), 0, 0, 0, 1, 0 },                              /* made, and signed out with it on the screen */
            { OKREP(REC), 0, 1, 0, 1, 0 }, { OKREP(REC), 0, 1, 0, 1, 1 },   /* and a crash: then, or while lord-vault was at it */
            { OKREP(REC), 0, 0, 1, 0, 0 },                              /* noted */
            { "{\"error\":\"wrong\"}", 0, 1, 0, 0, 0 },     /* nothing was changed */
            { "", -1, 1, 0, 0, 0 },
            { "", VC_TIMEOUT, 1, 0, 1, 0 },                             /* it isn't known */
        };
        for (int had = 0; had < 2; had++) for (size_t i = 0; i < sizeof M / sizeof M[0]; i++) {
            fresh();
            SafeConf k = *safeconf_get(UUID);
            snprintf(k.unnoted, sizeof k.unnoted, "%s", had ? file : "");
            safeconf_set(&k);
            fflush(NULL);
            pid_t p = fork();
            if (!p) {
                fails = total = 0;
                main_thread = pthread_self();
                snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(""));
                int q = ask(SAFE_INFO);
                UNTIL(ended(q));
                snprintf(vault_rep, sizeof vault_rep, "%s", M[i].rep); vault_r = M[i].r; gate = M[i].at; marked[0] = 0;
                q = safe_request(&r);
                UNTIL(M[i].at ? in_vault : ended(q));
                check(strstr(marked, "/Papers.safe\""), "marked before lord-vault is asked, %d, %zu: %s", had, i, marked);
                if (M[i].note) check(safe_noted(q), "noted");
                if (!M[i].crash) safe_stop();
                fflush(NULL);
                _exit(fails != 0);
            }
            int s = 0;
            waitpid(p, &s, 0);
            check(WIFEXITED(s) && !WEXITSTATUS(s), "the session before, %d, %zu", had, i);
            safeconf_load(home);
            for (int again = 0; again < 2; again++) {
                fresh();
                safe_desktop_started();
                pump(20);
                /* one that was marked from before stays so, but for a key that is noted */
                const int told = M[i].told || (had && !M[i].note);
                check(times("0:unnoted ") == told && (!told || strstr(last_json, "/Papers.safe\"")) && !strstr(last_json, "ABCDE"), "told at the start, %d, %zu, %d: %s %s", had, i, again, log_, last_json);
            }
            check(!strstr(saving, "ABCDE"), "and the key is written nowhere");
        }
        /* when its file isn't there at the start, it is told when it opens */
        fresh();
        char away[300];
        snprintf(away, sizeof away, "%s.away", file);
        safeconf_unnoted(UUID, away);
        safe_desktop_started();
        pump(20);
        check(!saw("unnoted"), "not there: %s", log_);
        int o = ask(SAFE_OPEN);
        UNTIL(sent_open); root_says(); UNTIL(ended(o));
        check(times("0:unnoted ") == 1, "told when it opens: %s", log_);
        close_all();
        check(!strcmp(safeconf_get(UUID)->unnoted, file), "and it says where it is now: %s", safeconf_get(UUID)->unnoted);
        /* another safe is there now: nothing is said of it, and the first one is told when it is opened, wherever it is */
        for (int k = 0; k < 2; k++) {
            fresh();
            snprintf(vault_rep, sizeof vault_rep, "%s", k ? OKREP("") : OTHER);
            o = ask(SAFE_INFO);
            UNTIL(ended(o));
            safeconf_load(home);
            log_[0] = 0;
            safe_desktop_started();
            pump(20);
            check(!saw("unnoted") && !strcmp(safeconf_get(UUID)->unnoted, "?") && !safeconf_get("99999999-0000-4000-8000-0123456789ab")->unnoted[0], "another one there, %d: %s", k, log_);
        }
        fresh();
        o = ask(SAFE_OPEN);
        UNTIL(sent_open); root_says(); UNTIL(ended(o));
        check(times("0:unnoted ") == 1 && !strcmp(safeconf_get(UUID)->unnoted, file), "told when it opens, after another one was there: %s", log_);
        close_all();
        /* another key is made and noted: nothing more to say */
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(REC));
        o = safe_request(&r);
        UNTIL(ended(o));
        check(safe_noted(o) && !safeconf_get(UUID)->unnoted[0] && !strstr(saving, "unnoted"), "the mark goes: %s", saving);

        /* L2: a key that took the place of another one that nobody wrote down: only the last one is told again, unless the old one may still open it */
        for (int v = 0; v < 4; v++) {
            static const char *const left[] = { "", ",\"left\":\"data\"", ",\"left\":\"old\"", ",\"left\":\"unsure\"" };
            fresh();
            snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(REC));
            int x = safe_request(&r);
            UNTIL(ended(x));
            snprintf(vault_rep, sizeof vault_rep, OKREP(REC "%s"), left[v]);
            int y = safe_request(&r);
            UNTIL(ended(y));
            snprintf(da, sizeof da, "%d:done ", x); snprintf(db, sizeof db, "%d:done ", y);
            log_[0] = 0;
            safe_desktop_started();
            pump(20);
            check(times(da) == (v >= 2) && times(db) == 1 && !saw("unnoted"), "replaced, %d: %s", v, log_);
            check(safe_noted(x) == (v >= 2) && !!safeconf_get(UUID)->unnoted[0], "the mark stays with the other, %d", v);
            check(safe_noted(y) && !safeconf_get(UUID)->unnoted[0], "and goes with it, %d", v);
        }
        to_disk = 0;
        fresh();
    }

    check(started > 0, "started before a request needs it");
    /* the usual way, with a folder's name and a file's that have every sign in them */
    fresh();
    int id = ask(SAFE_OPEN);
    UNTIL(sent_open);
    check(will > 0, "the session is told before root is asked");
    check(strstr(vault_req, "\"password\":\"correct horse\"") && !strstr(sent_arg, "correct"), "%s", sent_arg);
    root_says();
    UNTIL(ended(id));
    check(strstr(last_json, "/media/ana/50% @3@ off"), "%s", last_json);
    char *l = safe_list_json();
    check(l && strstr(l, file) && strstr(l, "50% @3@ off"), "%s", l);
    free(l);
    fresh();
    id = ask(SAFE_INFO);
    UNTIL(ended(id));
    check(strstr(last_json, "\"id\":\"0\"") && strstr(last_json, "\"kind\":\"recovery\"") && strstr(last_json, "\"closing\":{\"sleep\":true,\"lock\":false,\"idle\":0}") &&
          strstr(last_json, "\"uuid\":\"" UUID "\"") && strstr(last_json, "\"kept\":false") && strstr(last_json, "\"size\":1056964608"), "%s", last_json);
    /* already open: said at once; there without a folder (a killed helper's, or held): root is asked, and tells */
    fresh();
    id = ask(SAFE_OPEN);
    UNTIL(ended(id));
    check(!sent_open && strstr(last_json, "\"mount\""), "%s", last_json);
    opened[0].mount[0] = 0;
    fresh();
    id = ask(SAFE_OPEN);
    UNTIL(sent_open);
    check(sent_open == 1, "root decides");
    nopen = 0;
    root_says();
    UNTIL(ended(id));
    /* in use */
    fresh();
    busy = 1;
    id = ask(SAFE_CLOSE);
    UNTIL(sent_close);
    root_says();
    UNTIL(ended(id));
    check(strstr(last_json, "\"busy\"") && strstr(last_json, "Wri\\\"ter") && strstr(last_json, "a@1@%.odt"), "%s", last_json);

    /* the lock: off at first; then on */
    fresh();
    check(!safe_moment("lock") && !safe_closing(), "off at first");
    check(safe_set_closing(file, 1, 1, 0) == 1 && !safe_set_closing(file, 1, 1, 7) && !safe_set_closing("/x.safe", 1, 1, 0), "setClosing");
    check(safe_moment("lock") == 1 && safe_closing() == 1, "one is being closed");
    UNTIL(sent_close);
    root_says();
    UNTIL(saw("0:closed "));
    check(strstr(last_json, "\"why\":\"lock\"") && !nopen && !safe_closing(), "%s", last_json);

    /* what uses it is called like the word for a safe that had closed already (the scan's F3): it is in use, it stays, and it is told */
    for (int k = 0; k < 2; k++) {
        fresh();
        id = ask(SAFE_OPEN); UNTIL(sent_open); root_says(); UNTIL(ended(id));
        safe_set_closing(file, 1, 1, 0);
        user_app = k ? "missing" : "Wri\"ter"; user_file = k ? "x" : "missing";
        fresh(); busy = 1;
        safe_moment("lock"); UNTIL(sent_close); root_says(); UNTIL(saw("0:left ")); pump(30);
        check(saw("0:left ") && strstr(last_json, "\"missing\""), "%s called missing: told: %s", k ? "a program" : "a file", log_);
        check(safe_moment("lock") == 1, "and the next lock tries again"); UNTIL(sent_close == 2); busy = 0; if (sent_close == 2) root_says(); else { nopen = 0; }
        pump(30);
        user_app = "Wri\"ter"; user_file = "a@1@%.odt";
        close_all();
    }

    static const char *const moments[] = { "lock", "sleep" };
    for (int m = 0; m < 2; m++) {
        /* a password is being tried when it happens: it stops, and root is never asked */
        fresh();
        gate = 1;
        id = ask(SAFE_OPEN);
        UNTIL(in_vault);
        safe_moment(moments[m]);
        check(cancels == 1, "%s: lord-vault was told", moments[m]);
        gate = 0;
        UNTIL(ended(id));
        pump(30);
        check(!sent_open && strstr(last_json, "\"cancelled\"") && !nopen, "%s: %s", moments[m], last_json);
        /* one that is being made too, and its file goes */
        fresh();
        gate = 1;
        char keep[256], made[256];
        snprintf(keep, sizeof keep, "%s", file);
        snprintf(made, sizeof made, "%s/New.safe", home);
        SafeReq r = { .what = SAFE_CREATE, .path = made, .password = 1, .size = 1024.0 * 1024 * 1024 };
        id = safe_request(&r);
        UNTIL(in_vault);
        safe_moment(moments[m]);
        gate = 0;
        UNTIL(ended(id));
        check(!sent_open && access(made, F_OK), "%s: %s", moments[m], last_json);
        /* root is at it: it can't be stopped, so it is closed as soon as it is open, and the sleep waits for both */
        fresh();
        id = ask(SAFE_OPEN);
        UNTIL(sent_open);
        safe_moment(moments[m]);
        check(safe_closing() > 0, "%s: an opening that must be closed counts", moments[m]);
        root_says();
        UNTIL(sent_close);
        check(sent_close == 1 && safe_closing() > 0, "%s: closed as soon as it opened", moments[m]);
        if (sent_close) { root_says(); UNTIL(saw("0:closed ")); }
        check(saw("0:closed ") && strstr(last_json, moments[m]) && !nopen && !safe_closing(), "%s: %s", moments[m], last_json);
        close_all();
        /* the same a moment later: root has opened one whose file grows, and it isn't said to be open yet because there is no room ahead in it (safegrow_opened). It
         * isn't waited for any more: closed at once, with its key, well before a sleep stops waiting */
        for (int make = 0; make < 2; make++) {
            char grown[256], was[256];
            snprintf(was, sizeof was, "%s", file);
            snprintf(grown, sizeof grown, "%s/Grown%d%d.safe", home, m, make);
            fresh();
            as_growing = 1;
            SafeSecret gs = { "password", "correct horse", 13 };
            SafeReq gr = { .what = SAFE_CREATE, .path = grown, .password = 1, .size = 2048.0 * 1024 * 1024, .secret = &gs, .nsecret = 1 };
            if (make) snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(",\"recovery\":\"7KQ2M-XW4TB-9HRF3-C8VNZ-P5D1J-G6YSE-2TKMA-R4BXQ\",\"max\":2130706432"));
            id = make ? safe_request(&gr) : ask(SAFE_OPEN);
            UNTIL(sent_open);
            if (make) snprintf(file, sizeof file, "%s", grown);
            root_says();
            pump(150);
            check(!ended(id) && nopen == 1, "%s, %s: root opened it, and there is no room ahead yet", moments[m], make ? "made" : "opened");
            double g0 = now_ms();
            safe_moment(moments[m]);
            check(safe_closing() > 0, "%s: it counts as closing", moments[m]);
            UNTIL(sent_close);
            check(sent_close == 1 && now_ms() - g0 < 300, "%s, %s: closed %.0f ms later", moments[m], make ? "made" : "opened", now_ms() - g0);
            if (sent_close) { root_says(); UNTIL(!safe_closing()); }
            check(!nopen && !safe_closing(), "%s: gone", moments[m]);
            as_growing = 0;
            if (make) check(safe_noted(id), "%s: its recovery key waited to be written down", moments[m]);
            close_all();
            if (make) unlink(grown);
            snprintf(file, sizeof file, "%s", was);
        }
    }
    /* what a safe's own choice says is respected when it was already with root */
    check(safe_set_closing(file, 1, 0, 0) == 1, "lock off again");
    fresh();
    id = ask(SAFE_OPEN);
    UNTIL(sent_open);
    safe_moment("lock");
    root_says();
    UNTIL(ended(id));
    pump(50);
    check(!sent_close && nopen == 1 && !safe_closing(), "it stays open on lock: it says so");

    /* ---- SAFE_GROWS, off and on: how a new one is made, Make It Smaller, and one that grows already ---- */
    close_all();
    for (safe_grows = 0; safe_grows < 2; safe_grows++) {
        char made[200], small[200], old[256];
        struct stat st = { 0 };
        const uint64_t whole = 2048ull << 20;
        snprintf(old, sizeof old, "%s", file);
        snprintf(made, sizeof made, "%s/Made%d.safe", home, safe_grows);
        snprintf(small, sizeof small, "%s/Gate%d.safe", home, safe_grows);
        const SafeSecret s = { "password", "correct horse", 13 };
        const SafeReq cr = { .what = SAFE_CREATE, .path = made, .password = 1, .size = (double)whole, .secret = &s, .nsecret = 1 };
        fresh();
        snprintf(vault_rep, sizeof vault_rep, safe_grows ? OKREP(REC ",\"max\":2130706432") : OKREP(REC));
        id = safe_request(&cr);
        UNTIL(sent_open || ended(id));
        check(!stat(made, &st) && (safe_grows ? (uint64_t)st.st_size < whole / 2 : (uint64_t)st.st_size == whole), "grows %d: made %lld long", safe_grows, (long long)st.st_size);
        check(!!strstr(vault_req, "\"max\"") == safe_grows, "grows %d: lord-vault was told: %s", safe_grows, strstr(vault_req, "\"max\"") ? "a maximum" : "nothing");
        check(!strncmp(sent_arg, "new\n16777216\n1056964608\n", 24) && !strncmp(sent_arg + 24, safe_grows ? "2130706432\n" : "0\n", safe_grows ? 11 : 2), "grows %d: root was asked: %s", safe_grows, sent_arg);
        snprintf(file, sizeof file, "%s", made);
        if (sent_open) { root_says(); UNTIL(ended(id)); }
        check(saw(":done ") && strstr(last_json, "\"recovery\"") && nopen == 1, "grows %d: %s", safe_grows, last_json);
        check(safe_noted(id), "its recovery key waited to be written down");
        close_all();
        unlink(made);
        snprintf(file, sizeof file, "%s", old);
        /* a smaller copy: refused before anybody is asked for anything */
        const SafeReq sm = { .what = SAFE_SHRINK, .path = file, .to = small, .way = "password", .secret = &s, .nsecret = 1 };
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "{\"error\":\"wrong\"}");
        vault_req[0] = 0;
        id = safe_request(&sm);
        UNTIL(ended(id));
        check(saw(":error ") && strstr(last_json, safe_grows ? "wrong" : "failed") && !!vault_req[0] == safe_grows && !sent_open && access(small, F_OK), "grows %d: Make It Smaller: %s", safe_grows, last_json);
        /* one that grows and was there already opens, is still one that grows, and closes, whatever this is */
        fresh();
        as_growing = 1;
        snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(",\"max\":107374182400"));
        id = ask(SAFE_OPEN);
        UNTIL(sent_open);
        check(strstr(sent_arg, "\n107374182400\n") != NULL, "grows %d: root is told how large it may get: %s", safe_grows, sent_arg);
        root_says();
        pump(150);
        check(nopen == 1 && !ended(id), "grows %d: one that grows opens, and waits for room ahead", safe_grows);
        safe_moment("sleep");
        UNTIL(sent_close);
        if (sent_close) { root_says(); UNTIL(!safe_closing()); }
        check(!nopen, "grows %d: and closes", safe_grows);
        as_growing = 0;
        close_all();
    }
    safe_grows = 1;

    /* ---- Make it smaller: two safes are open for it, and at whatever step it is, a moment that closes them finds them ---- */
    close_all();
    {
        char small[300], old[256], inside[400];
        snprintf(old, sizeof old, "%s", file);
        snprintf(small, sizeof small, "%s/Papers (smaller).safe", home);
        for (int i = 0; i < 2; i++) { snprintf(inside, sizeof inside, "%s/mnt%d", home, i); mkdir(inside, 0700); }
        snprintf(inside, sizeof inside, "%s/mnt0/letter", home);
        FILE *lf = fopen(inside, "w");
        if (!lf || fputs("the letter", lf) < 0 || fclose(lf)) return 1;
        const SafeSecret ss = { "password", "correct horse", 13 };
        const SafeReq sr = { .what = SAFE_SHRINK, .path = file, .to = small, .way = "password", .secret = &ss, .nsecret = 1 };
#define TWIN snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(",\"len2\":134217728,\"max2\":1056964608"))
#define NOPART(...) do { char p_[320]; snprintf(p_, sizeof p_, "%s/Papers (smaller).part.safe", home); check(access(p_, F_OK) && access(small, F_OK), __VA_ARGS__); } while (0)
        struct stat was_, now_;
        stat(old, &was_);
        /* the whole of it */
        fresh(); TWIN;
        id = safe_request(&sr);
        UNTIL(sent_open == 1);
        check(!strncmp(sent_arg, "ro\n", 3) && strstr(sent_arg, "Papers.safe") && strstr(vault_req, "safe-twin") && strstr(vault_req, "\"way\":\"password\""), "the old one, only to be read: %s", sent_arg);
        root_does();
        UNTIL(sent_open == 2);
        check(!strncmp(sent_arg, "new\n16777216\n134217728\n1056964608\n", 34) && strstr(sent_arg, "(smaller).part.safe"), "%s", sent_arg);
        char *lj = safe_list_json();
        check(!strcmp(lj, "[]"), "neither is listed: %s", lj);
        free(lj);
        root_does();
        UNTIL(sent_close == 1); root_does(); UNTIL(sent_close == 2); root_does();
        UNTIL(ended(id));
        check(strstr(last_json, "(smaller).safe") && !nopen && !access(small, F_OK), "%s", last_json);
        stat(old, &now_);
        check(now_.st_mtim.tv_sec == was_.st_mtim.tv_sec && now_.st_mtim.tv_nsec == was_.st_mtim.tv_nsec && now_.st_size == was_.st_size && now_.st_blocks == was_.st_blocks, "the old one is as it was");
        unlink(small);
        /* a lock, a sleep and Cancel, while: the password is being tried; root opens the first; root opens the second; both are open */
        for (int m = 0; m < 3; m++) for (int at = 0; at < 4; at++) {
            safe_set_closing(file, 1, 1, 0);
            snprintf(inside, sizeof inside, "%s/mnt1", home);
            fresh(); TWIN;
            gate = at == 0;
            id = safe_request(&sr);
            if (at == 0) UNTIL(in_vault); else UNTIL(sent_open == 1);
            if (at >= 2) { root_does(); UNTIL(sent_open == 2); }
            if (at == 3) { chmod(inside, 0); root_does(); }     /* (what is copied can't be: it is closing when it comes) */
            if (m < 2) safe_moment(moments[m]); else check(safe_cancel(id) == 1, "Cancel, at step %d", at);
            if (m < 2) check(safe_closing() > 0, "%s at step %d: it counts as closing", moments[m], at);
            gate = 0;
            double t0 = now_ms();
            const int opens = sent_open;
            int closed_old = 0;
            while (!ended(id) && now_ms() - t0 < 4000) {
                UNTIL(ended(id) || pending());
                if (ended(id)) break;
                if (!strcmp(sent, "safe-close") && !closed_old) { closed_old = 1; if (at < 3) check(strstr(sent_arg, ino_of(old)) != NULL, "step %d: the person's own first: %s", at, sent_arg); check(!strchr(sent_arg, '\n'), "and nothing is cut"); }
                root_does();
            }
            chmod(inside, 0700);
            check(ended(id) && sent_open == opens, "%s at step %d: nothing more is opened (%d, %d)", m < 2 ? moments[m] : "Cancel", at, opens, sent_open);
            check(!nopen && !safe_closing(), "and nothing is open: %d", nopen);
            NOPART("step %d: nothing half made", at);
            char rmf[420]; snprintf(rmf, sizeof rmf, "%s/letter", inside); unlink(rmf);
        }
        /* one that can't be closed is taken in: known, shown, and closed at the next moment */
        fresh(); TWIN;
        id = safe_request(&sr);
        UNTIL(sent_open == 1); root_does(); UNTIL(sent_open == 2); root_does();
        busy = 1;
        for (double e = now_ms() + 20000; !ended(id) && now_ms() < e;) { UNTIL(ended(id) || pending()); if (!ended(id)) root_does(); }
        check(strstr(log_, ":error ") && nopen == 2, "it says that it failed: %s, %d open", last_json, nopen);
        UNTIL(saw("0:opened "));
        lj = safe_list_json();
        check(saw("0:opened ") && strstr(lj, "Papers.safe") && strstr(lj, "part.safe"), "both are shown: %s", lj);
        free(lj);
        busy = 0;
        sent_close = 0;
        check(safe_moment("sleep") >= 1, "and the next sleep closes both");
        for (double e = now_ms() + 5000; nopen && now_ms() < e;) { UNTIL(pending() || !nopen); if (nopen) root_does(); }
        UNTIL(!safe_closing());
        check(!nopen && !safe_closing(), "closed: %d", nopen);
        { char p_[320]; snprintf(p_, sizeof p_, "%s/Papers (smaller).part.safe", home); unlink(p_); }
        /* the person has it open: it isn't made, and above all it isn't closed for them */
        fresh();
        id = ask(SAFE_OPEN); UNTIL(sent_open); root_says(); UNTIL(ended(id));
        fresh(); TWIN;
        id = safe_request(&sr); UNTIL(ended(id)); pump(50);
        check(strstr(last_json, "\"in-use\"") && nopen == 1 && !sent_close && !sent_open, "%s", last_json);
        close_all();
        /* root opened one and its answer was lost: it is taken in when the request ends */
        fresh();
        id = ask(SAFE_OPEN); UNTIL(sent_open); now_open();
        safe_admin_reply(last_admin, "ERR", "admin.actionFailed");
        UNTIL(ended(id)); UNTIL(saw("0:opened "));
        check(saw("0:opened ") && nopen == 1, "it is known: %s", last_json);
        fresh(); safe_moment("sleep"); UNTIL(sent_close); check(sent_close == 1, "and closes at the next sleep"); if (sent_close) root_says(); UNTIL(!safe_closing());
        close_all();
        safe_set_closing(file, 1, 0, 0);
        for (int i = 0; i < 2; i++) { char d_[420]; snprintf(d_, sizeof d_, "%s/mnt%d/letter", home, i); unlink(d_); snprintf(d_, sizeof d_, "%s/mnt%d", home, i); rmdir(d_); }
        fresh(); id = ask(SAFE_OPEN); UNTIL(sent_open); root_says(); UNTIL(ended(id)); pump(30);
    }

    /* not used for a while (the time is the test's) */
    check(safe_set_closing(file, 1, 0, 5) == 1, "after 5 minutes");
    double t = now_ms();
    fresh();
    safe_tick(t);
    io++;
    safe_tick(t + 200000);                      /* used here: the 5 minutes start again */
    safe_tick(t + 400000);
    pump(30);
    check(!sent_close, "used meanwhile");
    double w = safe_timeout(t + 400001);
    check(w > 1000 && w <= 30000, "the loop isn't kept awake: %.0f ms", w);
    safe_tick(t + 510000);
    busy = 1;
    UNTIL(sent_close);
    root_says();
    UNTIL(saw("0:left "));
    check(strstr(last_json, "\"why\":\"idle\"") && strstr(last_json, "\"by\":[") && nopen == 1, "%s", last_json);
    fresh();
    busy = 1;
    safe_tick(t + 900000);
    UNTIL(sent_close);
    root_says();
    pump(50);
    check(!saw("0:left "), "told once: %s", log_);
    close_all();

    /* ---- the disk below fills (safe/safewait.c) ---- */
    fresh();
    id = ask(SAFE_OPEN); UNTIL(sent_open); root_says(); UNTIL(ended(id));
    const char *in = "/media/ana/50% @3@ off/letter", *near = "/media/ana/50% @3@ off2/letter";
    double c = now_ms();
#define ROOM(l, m) (room_left = (uint64_t)(l) << 20, room_limit = (uint64_t)(m) << 20)
#define TICKS(ms) do { double e_ = c + (ms); while (c < e_) { double w_ = safe_timeout(c); check(w_ >= 0 && w_ <= 30000, "%.0f", w_); c += w_ > 20 ? w_ : 20; safe_tick(c); } pump(3); } while (0)
    ROOM(100000, 512); safewait_look(); safe_tick(c); looks = 0; TICKS(60000);
    check(looks >= 5 && looks <= 8 && !freezes && !saw("0:low"), "a lot of room: looked at every 10 s (%d)", looks);
    ROOM(4000, 512); TICKS(10000); looks = 0; TICKS(10000);
    check(looks >= 5 && looks <= 11 && !freezes, "less: every second or two (%d)", looks);
    ROOM(1900, 512); TICKS(3000);
    check(saw("0:low ") && strstr(last_json, "\"left\":1992294400") && !freezes, "%s", last_json);
    log_[0] = 0; TICKS(5000);
    check(!saw("0:low"), "told once");
    ROOM(3500, 512); TICKS(3000); ROOM(1900, 512); TICKS(3000);
    check(saw("0:low "), "and again after there was room");
    check(!safewait_is(in), "nothing waits yet");
    /* Dirty + Writeback count: 1.5 GB left and 1.2 to be written */
    ROOM(1500, 1712); TICKS(1500);
    check(freezes == 1 && gate_at_ask, "asked, and nothing of ours writes there from before that");
    check(!strcmp(sent, "safe-freeze") && strstr(sent_arg, ino_of(file)), "%s %s", sent, sent_arg);
    check(!saw("0:waiting"), "not said before it is so");
    TICKS(5000); check(freezes == 1, "asked once");
    safe_admin_reply(freeze_id, "LOG", "frozen");
    check(saw("0:waiting ") && safewait_is(in) && safewait_is("/media/ana/50% @3@ off") && !safewait_is(near) && !safewait_is(home), "%s", log_);
    ROOM(5000, 512); TICKS(3000);
    check(safewait_is(in) && !saw("0:goes"), "root says when it goes on");
    safe_admin_reply(freeze_id, "OK", "room");
    check(saw("0:goes ") && !safewait_is(in), "%s", log_);
    /* its keeper was killed: thawed at once, and until then nothing writes there */
    ROOM(300, 512); TICKS(3000); safe_admin_reply(freeze_id, "LOG", "frozen"); check(safewait_is(in), "again"); thaws = 0;
    safe_admin_reply(freeze_id, "ERR", "admin.actionFailed");
    check(thaws == 1 && safewait_is(in), "asked to thaw it");
    safe_admin_reply(thaw_id, "OK", "thawed");
    check(!safewait_is(in), "it goes on");
    freezes = 0; c = now_ms(); TICKS(4000); check(!freezes, "not again at once"); TICKS(3000); check(freezes == 1, "and again if it is still so");
    /* it was being made longer just then, which has the same lock: asked again at once, and not in five seconds */
    for (double e_ = now_ms() + 6200; now_ms() < e_;) usleep(20000);      /* (nothing is stopped for six seconds after the sleeps above) */
    safe_admin_reply(freeze_id, "ERR", "safe.in-use"); freezes = 0; c = now_ms(); TICKS(300); check(freezes == 1, "%d", freezes);
    safe_admin_reply(freeze_id, "ERR", "safe.in-use"); freezes = 0; c = now_ms(); TICKS(300); check(freezes == 1, "and again: %d", freezes);
    /* the desktop itself was stuck: nothing is said, and it is asked for again */
    safe_admin_reply(freeze_id, "LOG", "frozen"); log_[0] = 0; safe_admin_reply(freeze_id, "OK", "stuck");
    check(!saw("0:goes") && !safewait_is(in), "%s", log_);
    TICKS(1500); check(freezes == 2, "%d", freezes);
    safe_admin_reply(freeze_id, "LOG", "frozen");
    /* the computer is going to sleep: it goes on first, and the sleep waits for that; and it isn't stopped again on the way */
    check(safe_set_closing(file, 0, 0, 0) == 1, "it stays open on sleep"); thaws = freezes = 0; c = now_ms();
    safe_moment("sleep");
    check(thaws == 1 && safe_closing() == 1, "the sleep waits: %d", safe_closing());
    safe_admin_reply(thaw_id, "OK", "thawed"); safe_admin_reply(freeze_id, "OK", "asked");
    check(!safe_closing(), "it can sleep");
    TICKS(4500); check(!freezes, "not while it goes to sleep"); TICKS(3000); check(freezes == 1, "after it, yes");
    /* one that was on its way when all were let go */
    safe_admin_reply(freeze_id, "OK", "room"); TICKS(1500); thaws = 0; safe_moment("sleep"); check(thaws == 1, "asked"); safe_admin_reply(thaw_id, "OK", "thawed");
    safe_admin_reply(freeze_id, "LOG", "frozen");
    check(thaws == 2, "it was frozen after that: asked again");
    safe_admin_reply(thaw_id, "OK", "thawed"); safe_admin_reply(freeze_id, "OK", "asked");
    /* it is being closed: not frozen again meanwhile, which would keep the closing waiting; and if something uses it, afterwards yes */
    freezes = 0; c = now_ms() + 7000; TICKS(1500); check(freezes == 1, "%d", freezes); safe_admin_reply(freeze_id, "LOG", "frozen");
    sent_close = 0; busy = 1; log_[0] = 0; id = ask(SAFE_CLOSE); UNTIL(sent_close); safe_admin_reply(freeze_id, "OK", "asked"); freezes = 0;
    TICKS(5000); check(!freezes, "while it is closed");
    root_says(); UNTIL(ended(id)); busy = 0; TICKS(1500); check(freezes == 1, "in use: it waits again (%d)", freezes); safe_admin_reply(freeze_id, "OK", "room");
    /* a lock leaves it waiting; the user switcher locks too: the session goes on behind, and so does its look at the disk */
    freezes = 0; c = now_ms() + 7000; TICKS(1500); check(freezes == 1, "%d", freezes); safe_admin_reply(freeze_id, "LOG", "frozen"); thaws = 0; safe_moment("lock");
    check(!thaws && safewait_is(in), "a lock leaves it waiting");
    ROOM(100000, 512); safe_admin_reply(freeze_id, "OK", "room");
    close_all();
    safewait_look(); safe_tick(c + 60000);
    check(safewait_timeout(c + 60001) < 0, "without an open one nobody looks");

    /* sign-out with one that waits and is in use: let go before its programs are asked to end, asked for twice, and left to
     * lord-sessiond. In a process of its own: safe_stop is for once */
    fflush(NULL);
    pid_t kid = fork();
    if (!kid) {
        fails = total = 0;
        main_thread = pthread_self();
        fresh();
        now_open();
        safewait_look(); ROOM(300, 512); c += 200000; safe_tick(c); safe_admin_reply(freeze_id, "LOG", "frozen");
        check(safewait_is(in), "it waits"); thaws = 0;
        safe_ending();
        check(thaws == 1, "let go"); freezes = 0; safe_tick(c + 20000); check(!freezes, "and no more of it");
        busy = auto_reply = 1; sent_close = 0;
        double s0 = now_ms();
        safe_stop();
        check(sent_close == 2 && nopen == 1 && now_ms() - s0 < 3000, "asked %d times, %.0f ms", sent_close, now_ms() - s0);
        fflush(NULL);
        _exit(fails != 0);
    }
    int kst = 0;
    waitpid(kid, &kst, 0);
    check(WIFEXITED(kst) && !WEXITSTATUS(kst), "the sign-out with one that waits");

    /* sign-out while the ways to open one are being changed: what is being written is waited for, with one open or not, with root there or not;
     * a disk that doesn't answer isn't. A new key that comes then is wiped */
    for (int how = 0; how < 5; how++) {
        fflush(NULL);
        if (!(kid = fork())) {
            fails = total = 0;
            main_thread = pthread_self();
            fresh();
            if (how == 1) { now_open(); auto_reply = 1; }
            if (how == 2) apipe[0] = -1;
            snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(REC));
            gate = 1; writing = how < 4;
            SafeReq r = { .what = how == 3 ? SAFE_REMOVE : SAFE_NEWRECOVERY, .path = file, .proof = "password", .id = how == 3 ? "0" : NULL };
            check(safe_request(&r) > 0, "asked");
            UNTIL(in_vault);
            pthread_t t;
            if (how < 3) pthread_create(&t, NULL, let_go, (void *)(intptr_t)700);
            double s0 = now_ms();
            safe_stop();
            const double took = now_ms() - s0;
            check(how == 3 ? in_vault && took > 4900 && took < 5600 : !in_vault && (how == 4 ? took < 400 : took > 600 && took < 1600), "a change at the sign-out, %d: %.0f ms", how, took);
            check(how != 1 || !nopen, "and the open one is closed");
            check(cancels == 1, "asked to stop: %d", cancels);
            fflush(NULL);
            _exit(fails != 0);
        }
        kst = 0;
        waitpid(kid, &kst, 0);
        check(WIFEXITED(kst) && !WEXITSTATUS(kst), "the sign-out with a change under way, %d", how);
    }

    /* sign-out when root has opened one that has no room ahead yet: not waited for */
    fflush(NULL);
    if (!(kid = fork())) {
        fails = 0;
        fresh();
        as_growing = 1;
        id = ask(SAFE_OPEN);
        UNTIL(sent_open);
        root_says();
        pump(100);
        check(!ended(id) && nopen == 1, "opened");
        auto_reply = 1;
        double s0 = now_ms();
        safe_stop();
        check(!nopen && sent_close == 1 && now_ms() - s0 < 800, "%d open, asked %d times, %.0f ms", nopen, sent_close, now_ms() - s0);
        fflush(NULL);
        _exit(fails != 0);
    }
    waitpid(kid, &kst, 0);
    check(WIFEXITED(kst) && !WEXITSTATUS(kst), "the sign-out with one that has no room ahead yet");

    /* sign-out in the middle of a smaller copy on a stick so slow that nothing closes in time: lord-sessiond closes both, and the half made file has no name any more. The person's own has it */
    fflush(NULL);
    if (!(kid = fork())) {
        fails = 0;
        char small[300], half[320];
        snprintf(small, sizeof small, "%s/Papers (smaller).safe", home);
        snprintf(half, sizeof half, "%s/Papers (smaller).part.safe", home);
        const SafeSecret ss = { "password", "correct horse", 13 };
        const SafeReq sr = { .what = SAFE_SHRINK, .path = file, .to = small, .way = "password", .secret = &ss, .nsecret = 1 };
        fresh();
        snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(",\"len2\":134217728,\"max2\":1056964608"));
        id = safe_request(&sr);
        UNTIL(sent_open == 1); root_does(); UNTIL(sent_open == 2);
        check(!access(half, F_OK), "it is being made");
        double s0 = now_ms();
        safe_stop();                                /* root never answers */
        check(now_ms() - s0 > 10000 && now_ms() - s0 < 17000, "%.0f ms", now_ms() - s0);
        check(access(half, F_OK) && access(small, F_OK) && !access(file, F_OK), "nothing half made is left, and the person's own is there");
        fflush(NULL);
        _exit(fails != 0);
    }
    waitpid(kid, &kst, 0);
    check(WIFEXITED(kst) && !WEXITSTATUS(kst), "the sign-out in the middle of a smaller copy");

    {   /* one change at a time in a file: this one's lock is held while lord-vault is at it and gone after, and another program's is waited for */
        static const int whats[] = { SAFE_ADD, SAFE_REMOVE, SAFE_NEWRECOVERY, SAFE_INFO, SAFE_OPEN };
        close_all();
        for (int i = 0; i < 5; i++) for (int other = 0; other < 3; other++) {        /* other: 1 lets go of it in time, 2 doesn't */
            fresh();
            if (whats[i] == SAFE_NEWRECOVERY) snprintf(vault_rep, sizeof vault_rep, "%s", OKREP(REC));
            if (whats[i] == SAFE_OPEN) snprintf(vault_rep, sizeof vault_rep, "{\"error\":\"wrong\"}");       /* (what comes after lord-vault isn't tried here) */
            int o = open(file, O_RDONLY | O_CLOEXEC);
            check(o >= 0 && (!other || !flock(o, LOCK_EX | LOCK_NB)), "locked");
            locked = 0; vault_req[0] = 0;
            SafeSecret pw = { "password", "correct horse", 13 };
            SafeReq r = { .what = whats[i], .path = file, .proof = whats[i] == SAFE_OPEN ? NULL : "password", .way = whats[i] == SAFE_ADD || whats[i] == SAFE_OPEN ? "password" : NULL, .id = whats[i] == SAFE_REMOVE ? "0" : NULL,
                          .secret = whats[i] == SAFE_OPEN ? &pw : NULL, .nsecret = whats[i] == SAFE_OPEN };
            int id = safe_request(&r);
            if (other == 1) { pump(60); close(o); }
            UNTIL(ended(id));
            if (i < 3 && other == 2) check(strstr(last_json, "\"in-use\"") && !vault_req[0], "%d: %s", whats[i], last_json);
            else check(!strstr(last_json, "\"code\"") == (i != 4) && vault_req[0] && (i == 3 || locked), "%d, %d: %s", whats[i], other, last_json);     /* (reading and opening never wait for good) */
            if (other != 1) { check(!flock(o, LOCK_UN) && !flock(o, LOCK_EX | LOCK_NB), "nothing is left locked"); close(o); }
            safe_cancel(id); safe_noted(id);
        }
    }
    /* sign-out while root is opening one: waited for, and closed */
    fresh();
    id = ask(SAFE_OPEN);
    UNTIL(sent_open);
    auto_reply = 1;
    if (write(apipe[1], "x", 1) < 0) abort();   /* its answer is on the way */
    double stop0 = now_ms();
    safe_stop();
    check(now_ms() - stop0 < 1000, "a sign-out waits for nothing once they are closed: %.0f ms", now_ms() - stop0);
    check(!nopen && sent_close == 1, "closed at the end (%d open, %d asked)", nopen, sent_close);

    check(!bad_json, "%d answers were not JSON", bad_json);
    unlink(file);
    unlink(conf); rmdir(dir[1]); rmdir(dir[0]);
    rmdir(home);
    printf("safe-srv-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
