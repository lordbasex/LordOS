/* bkopen_test.c — the key sets in lord-server (src/backup/bkopen.c) with the real lord-vault and the software security key: made, opened, changed, taken to another
 * computer and changed there; what a disk keeps; Lock with somebody reading; the time that it stays open. The keys that are plugged in are this test's: the list
 * of the real ones (vault/fidodev.c) isn't linked. */
#include "backup/age.h"
#include "backup/bkopen.h"
#include "vault/bkset.h"
#include "sec/json.h"
#include "vault/fidodev.h"
#include "vault/smem.h"
#include "vault/vclient.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int softfido_pair(const char *pin, const char *seed, pid_t pid[2]);
extern int softfido_pull;
static int fails, total;
#define CHECK(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); fflush(stdout); } } while (0)
#define PW "correct horse 1"
#define PW2 "otra cosa ñandú 2"
#define PIN "yz-PIN-one"

/* ---- the keys that are plugged in: a bit for each ---- */
static volatile int plugged;
static const char *const seeds[] = { "1111111111111111111111111111111111111111111111111111111111111111", "2222222222222222222222222222222222222222222222222222222222222222" };
int fidodev_list(FidoDev *d, int max) {
    int n = 0;
    for (int i = 0; i < 2 && n < max; i++) {
        if (!(plugged & 1 << i)) continue;
        memset(&d[n], 0, sizeof d[n]);
        snprintf(d[n].path, sizeof d[n].path, "/dev/hidraw9%d", i);
        snprintf(d[n++].name, sizeof d[0].name, "Test key %d", i + 1);
    }
    return n;
}
/* the software key ends with the thread that made it, and the one that looks for keys is short: one that stays makes them */
static sem_t want_key, have_key;
static volatile int key_no, key_fd;
static void *plugger(void *arg) { for (;;) { pid_t q[2]; sem_wait(&want_key); key_fd = softfido_pair(key_no ? NULL : PIN, seeds[key_no], q); sem_post(&have_key); } return arg; }
int fidodev_open(const char *p) { key_no = p[12] - '0'; sem_post(&want_key); sem_wait(&have_key); return key_fd; }

static volatile int told;
static void news(void) { told++; }
static char *J;
static JDoc doc;
static const char *op_st(void) {
    free(J);
    json_free(&doc);
    memset(&doc, 0, sizeof doc);
    J = bko_op_json();
    if (!J || json_parse(J, strlen(J), &doc, NULL, 0) || !doc.root || doc.root->type != J_OBJ) return "none";
    return json_str(doc.root, "st");
}
static int op_id(void) { op_st(); return (int)json_num(doc.root, "id", 0); }
static char rec[64], setid[40], seen[256];
/* until it ends or shows a recovery key: "done", "recovery", or the code */
static const char *wait_op(void) {
    seen[0] = 0;
    for (int i = 0; i < 6000; i++) {
        const char *s = op_st();
        if (!strcmp(s, "error")) return json_str(doc.root, "code");
        if (!strcmp(s, "done") || !strcmp(s, "recovery")) {
            if (json_str(doc.root, "set")[0]) snprintf(setid, sizeof setid, "%s", json_str(doc.root, "set"));
            if (*s == 'r') snprintf(rec, sizeof rec, "%s", json_str(doc.root, "recovery"));
            return s;
        }
        if (!strstr(seen, s) && strlen(seen) < 200) { strcat(seen, s); strcat(seen, " "); }
        usleep(10000);
    }
    return "never";
}
#define ASK(want, ...) do { int id_ = bko_ask(&(BkoAsk){ __VA_ARGS__ }); const char *s_ = id_ > 0 ? wait_op() : strerror(errno); CHECK(!strcmp(s_, want), "wanted %s, got %s (%s)", want, s_, seen); } while (0)
static char *sets_(void) { static char *s; free(s); return s = bko_sets_json(); }
/* (malloc) which file it is, up to "open": that one is the seconds left */
static char *file_seen(void) {
    char *all = bko_sets_json(), *a = all ? strstr(all, "\"sha\"") : NULL, *z = a ? strstr(a, "\"open\"") : NULL;
    char *r = z ? strndup(a, (size_t)(z - a)) : strdup("");
    free(all);
    return r;
}
static int count(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int count(const char *fmt, ...) {
    char c[800], a[700];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a, sizeof a, fmt, ap);
    va_end(ap);
    snprintf(c, sizeof c, "%s | wc -l", a);
    FILE *f = popen(c, "r");
    int n = -1;
    if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); }
    return n;
}
/* what is open opens what is sealed to it now: how many it has */
static int opens(void) {
    BkoUse *u = bko_use(setid, "j", NULL, 1);
    int r = 0;
    uint8_t p[32];
    for (int i = 0; u && i < u->k.nkeys && !r; i++) { age_public(u->k.keys[i], p); r = !memcmp(p, u->k.pub, 32) ? u->k.nkeys : 0; }
    bko_done(u);
    return r;
}
static void home(char *h, size_t n, const char *t, const char *name) {
    snprintf(h, n, "%s/%s", t, name);
    mkdir(h, 0700);
    setenv("HOME", h, 1);
    setenv("XDG_RUNTIME_DIR", h, 1);        /* never the session's own bus */
    unsetenv("XDG_DATA_HOME");
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
}
static void to_disk(const char *disk, int want, int want_others) {
    int d = open(disk, O_RDONLY | O_DIRECTORY), o = -1, r = bko_put(setid, d, &o);
    CHECK(r == want && o == want_others, "on the disk: %d, %d others", r, o);
    close(d);
}
static void say(const char *T) { char p[200]; snprintf(p, sizeof p, "%s/say", T); FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%s %s", setid, rec); fclose(f); } }
static int said(const char *T) { char p[200]; snprintf(p, sizeof p, "%s/say", T); FILE *f = fopen(p, "r"); int r = f && fscanf(f, "%39s %63s", setid, rec) == 2; if (f) fclose(f); return r; }

static void first(const char *T, const char *disk) {
    char h[200], s1[48];
    home(h, sizeof h, T, "one");
    bko_start(h, "pc-uno", news);
    CHECK(!strcmp(sets_(), "[]") && !strcmp(op_st(), "none"), "nothing yet: %s", sets_());
    CHECK(count("find '%s/.local/share/lordos/backup' -maxdepth 0 -perm 700", h) == 1, "its folder");

    /* made: nothing is written until the recovery key is noted */
    ASK("recovery", .what = BKO_MAKE, .mode = "password", .password = PW);
    CHECK(strlen(rec) == 47 && count("find '%s/.local/share/lordos/backup' -mindepth 1", h) == 0 && !strcmp(sets_(), "[]"), "nothing is written yet");
    bko_cancel(op_id());
    CHECK(!strcmp(wait_op(), "cancelled") && !strstr(J, rec), "given up");
    ASK("recovery", .what = BKO_MAKE, .mode = "password", .password = PW);
    bko_lock();                             /* the screen locks before it is noted */
    CHECK(!strcmp(wait_op(), "cancelled") && bko_noted(op_id()) && count("find '%s/.local/share/lordos/backup' -mindepth 1", h) == 0, "locked before it was noted");
    ASK("recovery", .what = BKO_MAKE, .mode = "password", .password = PW);
    CHECK(!bko_noted(op_id()) && !strcmp(wait_op(), "done") && !strstr(J, rec), "noted");
    CHECK(!strstr(sets_(), rec), "the recovery key was only in the question");
    snprintf(s1, sizeof s1, "%s", setid);
    CHECK(bko_is(s1) && !bko_is_open(s1) && strstr(sets_(), "\"mode\":\"password\"") && strstr(sets_(), "\"this\":true") && strstr(sets_(), "pc-uno"), "it is there, shut: %s", sets_());
    CHECK(count("find '%s/.local/share/lordos/backup/%s' -type f ! -perm 600", h, s1) == 0 && count("find '%s/.local/share/lordos/backup/%s' -type f", h, s1) == 3, "three files, nobody else's");
    /* to write it is enough as it is; to read no */
    BkoUse *u = bko_use(s1, "job", "/state", 0);
    CHECK(u && u->k.nsigners == 1 && !u->k.nkeys && u->k.seed && !strcmp(u->k.job, "job"), "to write");
    bko_done(u);
    CHECK(!(u = bko_use(s1, "job", NULL, 1)) && errno == EACCES, "to read, shut");
    to_disk(disk, 0, 0);

    ASK("wrong", .what = BKO_OPEN, .set = s1, .proof = "password", .proof_password = PW2);
    CHECK(!bko_is_open(s1), "with another password");
    ASK("done", .what = BKO_OPEN, .set = s1, .proof = "password", .proof_password = PW);
    CHECK(bko_is_open(s1) && opens() == 1, "open");
    /* Lock while somebody reads: the keys go under it, and it is told */
    u = bko_use(s1, "job", NULL, 1);
    const uint8_t (*k)[32] = u->k.keys;
    static const uint8_t zero[32];
    CHECK(memcmp(k[0], zero, 32) && !*u->stop, "in use");
    told = 0;
    bko_lock();
    CHECK(!memcmp(k[0], zero, 32) && *u->stop && !bko_is_open(s1) && told, "wiped where they are");
    CHECK(!bko_use(s1, "job", NULL, 1), "nobody else gets them");
    ASK("done", .what = BKO_OPEN, .set = s1, .proof = "recovery", .proof_recovery = rec);
    CHECK(opens() == 1 && *u->stop, "open again, and the one before stays stopped");
    bko_done(u);
    CHECK(opens() == 1, "its end doesn't shut this one");
    /* its time: 3 s here. Not while it is used */
    u = bko_use(s1, "job", NULL, 1);
    sleep(5);
    CHECK(bko_is_open(s1), "in use, it stays");
    bko_done(u);
    CHECK(bko_is_open(s1), "and its time begins then");
    sleep(5);
    CHECK(!bko_is_open(s1), "its time is over");
    /* looks: they are no use. One that goes on past the deadline doesn't keep the keys, which are wiped under it; nor do many, one after the other, some at every moment */
    ASK("done", .what = BKO_OPEN, .set = s1, .proof = "recovery", .proof_recovery = rec);
    double t0 = secs(), over = 0;
    BkoUse *l = bko_use(s1, "job", NULL, BKO_TO_LOOK), *more[2] = { NULL, NULL };
    CHECK(l && memcmp(k_of(l), zero, 32) && !*l->stop && opens() == 1, "looked at");
    for (int i = 0; secs() - t0 < 8 && (!over || !*l->stop); i ^= 1) {
        bko_done(more[i]);
        more[i] = bko_use(s1, "job", NULL, BKO_TO_LOOK);
        if (!more[i] && !over) over = secs() - t0;
        CHECK(!over || (!more[i] && !bko_is_open(s1) && !bko_use(s1, "job", NULL, BKO_OPENED)), "once it is over, it is for everybody");
        usleep(20000);
    }
    CHECK(over > 2 && over < 3.5, "a look doesn't move the deadline: %.2f s of 3", over);
    CHECK(*l->stop && !memcmp(k_of(l), zero, 32) && secs() - t0 < 6, "wiped under the look, that goes on: %.2f s", secs() - t0);
    CHECK(l->k.nsigners > 0 && !opens(), "what isn't secret it has still, and they are told as shut");
    bko_done(more[0]);
    bko_done(more[1]);
    bko_done(l);
    CHECK(!bko_is_open(s1), "its end opens nothing");
    /* a use and a look at once: the use counts, whichever ends first */
    ASK("done", .what = BKO_OPEN, .set = s1, .proof = "recovery", .proof_recovery = rec);
    u = bko_use(s1, "job", NULL, BKO_OPENED);
    l = bko_use(s1, "job", NULL, BKO_TO_LOOK);
    sleep(4);
    CHECK(bko_is_open(s1) && !*l->stop, "in use, it stays");
    bko_done(u);
    sleep(2);
    CHECK(bko_is_open(s1) && !*l->stop, "3 s from the use");
    sleep(3);
    CHECK(!bko_is_open(s1) && *l->stop && !memcmp(k_of(l), zero, 32), "and not from the look");
    bko_done(l);
    /* Lock, and with it the screen's, sleep and the end of the session (backup_away): at once, also with a look going on */
    ASK("done", .what = BKO_OPEN, .set = s1, .proof = "recovery", .proof_recovery = rec);
    l = bko_use(s1, "job", NULL, BKO_TO_LOOK);
    CHECK(l && memcmp(k_of(l), zero, 32), "looked at");
    bko_lock();
    CHECK(*l->stop && !memcmp(k_of(l), zero, 32) && !bko_is_open(s1) && !bko_use(s1, "job", NULL, BKO_TO_LOOK), "wiped under it, at once");
    bko_done(l);
    /* locked while the question goes on: it opens nothing */
    int id = bko_ask(&(BkoAsk){ .what = BKO_OPEN, .set = s1, .proof = "password", .proof_password = PW });
    CHECK(bko_ask(&(BkoAsk){ .what = BKO_OPEN, .set = s1, .proof = "password", .proof_password = PW }) == -1 && errno == EBUSY, "one at a time");
    usleep(100000);
    bko_lock();
    CHECK(id > 0 && !strcmp(wait_op(), "cancelled") && !bko_is_open(s1), "locked meanwhile");

    /* both: with a key that isn't there yet */
    id = bko_ask(&(BkoAsk){ .what = BKO_CHANGE, .set = s1, .change = "mode", .mode = "both", .with_key = 1, .proof = "password", .proof_password = PW, .pin = PIN });
    for (int i = 0; i < 1000 && strcmp(op_st(), "insert"); i++) usleep(10000);
    CHECK(!strcmp(op_st(), "insert"), "it waits for one: %s", J);
    plugged = 1;
    const char *how = wait_op();
    CHECK(!strcmp(how, "recovery") && strstr(seen, "touch"), "with the key: %s (%s)", how, seen);
    CHECK(strstr(sets_(), "\"n\":1,") != NULL, "not saved yet");
    CHECK(!bko_noted(id) && !strcmp(wait_op(), "done") && strstr(sets_(), "\"mode\":\"both\"") && strstr(sets_(), "\"name\":\"Test key 1\"") && strstr(sets_(), "\"n\":2,"), "saved: %s", sets_());
    to_disk(disk, 0, 0);
    CHECK(count("ls '%s'", disk) == 1 && count("ls '%s'/keys-2.json", disk) == 1, "the one before isn't on the disk any more");
    ASK("done", .what = BKO_OPEN, .set = s1, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    CHECK(opens() == 2, "the earlier one too");
    ASK("pin-needed", .what = BKO_OPEN, .set = s1, .proof = "both", .proof_password = PW);
    CHECK(bko_is_open(s1), "a mistake doesn't shut it");
    /* a second key, with the first there to confirm. No new recovery key: it is saved at once */
    plugged = 3;
    ASK("done", .what = BKO_CHANGE, .set = s1, .change = "add", .proof = "both", .proof_password = PW, .proof_pin = PIN, .key_name = "Verde ñ");
    CHECK(strstr(sets_(), "Verde ñ") != NULL, "%s", sets_());
    to_disk(disk, 0, 0);
    /* the key is pulled out after each report that goes or comes: nothing opens or changes, it is said, and with the key back it goes on */
    {
        bko_lock();
        char *was = strdup(sets_()), said_[300] = "";
        int cut[2] = { 0, 0 }, wrong = 0;
        plugged = 1;
        for (int what = 0; what < 2; what++) for (int n = 1; n < 400; n++) {
            bko_lock();
            softfido_pull = n;
            int k_ = bko_ask(what ? &(BkoAsk){ .what = BKO_CHANGE, .set = s1, .change = "password", .password = "another one, long", .proof = "both", .proof_password = PW, .proof_pin = PIN }
                                  : &(BkoAsk){ .what = BKO_OPEN, .set = s1, .proof = "both", .proof_password = PW, .proof_pin = PIN });
            const char *r_ = k_ > 0 ? wait_op() : strerror(errno);
            softfido_pull = 0;
            if (!strcmp(r_, "done")) {
                CHECK(what || bko_is_open(s1), "it was there long enough");
                break;
            }
            cut[what]++;
            wrong += strcmp(r_, "no-key") != 0;
            CHECK(strcmp(r_, "never") && strcmp(r_, "none"), "%d, pulled out after %d: it ends: %s (%s)", what, n, r_, seen);
            if (getenv("SAY")) printf("    %d, after %d: %s\n", what, n, r_);
            if (!strstr(said_, r_) && strlen(said_) < 200) { strcat(said_, r_); strcat(said_, " "); }
            CHECK(!bko_is_open(s1) || what, "%d, pulled out after %d: and nothing is open", what, n);
            CHECK(!strcmp(sets_(), was) || what, "%d, pulled out after %d: nor changed: %s", what, n, sets_());
        }
        printf("  the key pulled out: at %d places of an opening and %d of a change; what is said: %s\n", cut[0], cut[1], said_);
        CHECK(cut[0] > 5 && cut[1] > 5 && !wrong, "it was pulled out in the middle, and that is what is said: %s", said_);
        free(was);
        bko_lock();
        ASK("done", .what = BKO_CHANGE, .set = s1, .change = "password", .password = PW, .proof = "both", .proof_password = "another one, long", .proof_pin = PIN);
        to_disk(disk, 0, 0);
        plugged = 3;
    }
    bko_lock();
    say(T);
}

/* another computer, which only has the disk */
static void second(const char *T, const char *disk) {
    char h[200], sid[40];
    CHECK(said(T), "what the first one said");
    snprintf(sid, sizeof sid, "%s", setid);
    home(h, sizeof h, T, "two");
    bko_start(h, "pc-dos", news);
    /* only looking: it is open, it isn't this computer's, and when it is shut nothing is left */
    ASK("done", .what = BKO_OPEN, .folder = disk, .proof = "recovery", .proof_recovery = rec);
    CHECK(!strcmp(setid, sid) && bko_is_open(sid) && !bko_is(sid) && opens() == 4 && strstr(sets_(), "\"mine\":false"), "with the recovery key alone: %s", sets_());
    CHECK(!bko_use(sid, "job", NULL, 0) && errno == ENOENT, "it can't make backups with it");
    bko_lock();
    CHECK(!strcmp(sets_(), "[]") && count("find '%s/.local/share/lordos/backup' -mindepth 1", h) == 0, "nothing is left");
    /* it goes on with the job */
    ASK("password-needed", .what = BKO_JOIN, .folder = disk, .proof = "recovery", .proof_recovery = rec);
    plugged = 2;
    ASK("done", .what = BKO_JOIN, .folder = disk, .proof = "both", .proof_password = PW);
    CHECK(bko_is(sid) && opens() == 4 && strstr(sets_(), "pc-uno") && strstr(sets_(), "pc-dos"), "joined: %s", sets_());
    ASK("joined", .what = BKO_JOIN, .folder = disk, .proof = "both", .proof_password = PW);
    to_disk(disk, 0, 0);
    CHECK(count("ls '%s'", disk) == 1, "one file on the disk");
    /* it changes the password there */
    ASK("done", .what = BKO_CHANGE, .set = sid, .change = "password", .password = PW2, .proof = "both", .proof_password = PW);
    to_disk(disk, 0, 0);
    CHECK(count("ls '%s'/keys-7.json", disk) == 1 && count("ls '%s'", disk) == 1, "its change is on the disk");
}

/* a whole set of somebody who can write on the disk and knows the password, and has none of the keys: ours by its name and a later number, and it asks for the password alone */
static void planted(const char *disk, const char *sid, uint32_t n, const char *pw) {
    BksPlan p = { .n = n, .mode = BKW_PASSWORD, .pw = pw, .npw = strlen(pw), .kdf = { .m_kib = BKS_KIB_MIN, .t_cost = 1, .lanes = 1 }, .nw = 1, .fresh = 1, .now = 5 };
    uint8_t theirs[32] = { 9 };
    BksNewWay w = { .kind = BKW_RECOVERY, .name = "", .added = 5, .hs = theirs };
    BksInside *in = bks_inside_new();
    BkSet s;
    VjB b;
    char f[300];
    for (int i = 0; i < 16; i++) { unsigned v = 0; sscanf(sid + i * 2, "%2x", &v); p.id[i] = (uint8_t)v; }
    p.w = &w;
    CHECK(in && !bks_halves(theirs, w.half) && !bks_make(&p, &s, in) && !bks_write(&s, &b), "a set of theirs");
    snprintf(f, sizeof f, "%s/keys-%u.json", disk, n);
    FILE *o = fopen(f, "w");
    CHECK(o && fwrite(b.p, 1, b.n, o) == b.n, "on the disk");
    if (o) fclose(o);
    vb_free(&b); bks_free(&s); sm_free(in);
}
/* the first one again */
static void third(const char *T, const char *disk) {
    char h[200], sid[40], c[600];
    CHECK(said(T), "what the first one said");
    snprintf(sid, sizeof sid, "%s", setid);
    home(h, sizeof h, T, "one");
    bko_start(h, "pc-uno", news);
    CHECK(bko_is(sid) && strstr(sets_(), "\"n\":5,"), "it is there after starting again: %s", sets_());
    /* a later one that it doesn't know: told, ours beside it, and nothing is taken up nor deleted for being there */
    to_disk(disk, BKF_LATER, 1);
    CHECK(count("ls '%s'", disk) == 2 && strstr(sets_(), "\"n\":5,"), "both are there");
    /* (what was typed is tried on it with the key: it opens this computer's own and not that one, so it was changed there) */
    plugged = 2;
    ASK("changed", .what = BKO_CHANGE, .set = sid, .folder = disk, .change = "password", .password = "x", .proof = "both", .proof_password = PW);
    ASK("done", .what = BKO_OPEN, .set = sid, .folder = disk, .proof = "both", .proof_password = PW);
    CHECK(strstr(sets_(), "\"n\":5,") != NULL, "with what it had: its own still opens, and the later one isn't taken up");
    to_disk(disk, BKF_LATER, 1);
    bko_lock();
    /* one that somebody made up, over the other's number: it opens with nothing, and changes nothing */
    snprintf(c, sizeof c, "sed 's/\"n\":7/\"n\":8/' '%s/keys-7.json' > '%s/keys-8.json'", disk, disk);
    CHECK(!system(c), "made up");
    int was = count("ls '%s'", disk);
    ASK("wrong", .what = BKO_OPEN, .set = sid, .folder = disk, .proof = "both", .proof_password = "nobody's");
    CHECK(strstr(sets_(), "\"n\":5,") && !bko_is_open(sid) && count("ls '%s'", disk) == was, "nothing changed: %s", sets_());
    to_disk(disk, BKF_LATER, 2);
    /* the later one, opened with what it has now, though the made up one goes before: only then it is this computer's too, and what was before goes */
    ASK("done", .what = BKO_OPEN, .set = sid, .folder = disk, .proof = "both", .proof_password = PW2);
    CHECK(strstr(sets_(), "\"n\":7,") && strstr(sets_(), "pc-dos") && opens() == 5, "the later one is its own now: %s", sets_());
    to_disk(disk, BKF_LATER, 1);
    CHECK(count("ls '%s'", disk) == 2, "ours, and the made up one, which isn't ours to delete");
    snprintf(c, sizeof c, "%s/keys-8.json", disk);
    unlink(c);
    to_disk(disk, 0, 0);
    /* the disk's set changed for one that asks for the password alone, before what the person was shown was used or after: it isn't taken up, whatever they give, and ours goes on */
    planted(disk, sid, 9, PW2);
    bko_lock();
    was = count("ls '%s'", disk);
    ASK("other-way", .what = BKO_OPEN, .set = sid, .folder = disk, .proof = "password", .proof_password = PW2);
    CHECK(!bko_is_open(sid) && strstr(sets_(), "\"n\":7,") && strstr(sets_(), "\"both\"") && count("ls '%s'", disk) == was, "theirs opened with the password, and nothing of it is taken: %s", sets_());
    ASK("done", .what = BKO_OPEN, .set = sid, .folder = disk, .proof = "both", .proof_password = PW2);
    CHECK(strstr(sets_(), "\"n\":7,") && opens() == 5, "with both, ours: %s", sets_());
    to_disk(disk, BKF_LATER, 1);
    bko_lock();
    snprintf(c, sizeof c, "%s/keys-9.json", disk);
    unlink(c);
    to_disk(disk, 0, 0);
    ASK("not-set", .what = BKO_OPEN, .folder = "/nowhere", .proof = "password", .proof_password = PW);
}

/* another person's computer, with another set and the same password */
static void fourth(const char *T, const char *disk) {
    char h[200], other[48];
    home(h, sizeof h, T, "three");
    bko_start(h, "pc-tres", news);
    ASK("recovery", .what = BKO_MAKE, .mode = "password", .password = PW);
    CHECK(!bko_noted(op_id()) && !strcmp(wait_op(), "done"), "theirs");
    snprintf(other, sizeof other, "%s", setid);
    int d = open(disk, O_RDONLY | O_DIRECTORY), o;
    CHECK(bko_put(other, d, &o) == -2 && count("ls '%s'", disk) == 1, "a folder of another set isn't written in");
    close(d);
    ASK("wrong", .what = BKO_OPEN, .set = other, .folder = disk, .proof = "password", .proof_password = PW2);
    ASK("done", .what = BKO_OPEN, .set = other, .folder = disk, .proof = "password", .proof_password = PW);
    CHECK(opens() == 1, "its own, whatever that folder has");
    /* a computer that has nothing to compare with was shown that both are needed, and the disk was changed then: what opens is one that asks for both, or none */
    char sid[40], c[300];
    CHECK(said(T), "what the first one said");
    snprintf(sid, sizeof sid, "%s", setid);
    bko_lock();
    planted(disk, sid, 9, PW2);
    plugged = 2;
    ASK("done", .what = BKO_OPEN, .folder = disk, .proof = "both", .proof_password = PW2);
    CHECK(opens() == 5, "the real one, which goes after theirs: %s", sets_());
    bko_lock();
    snprintf(c, sizeof c, "%s/keys-7.json", disk);
    unlink(c);
    ASK("other-way", .what = BKO_OPEN, .folder = disk, .proof = "both", .proof_password = PW2);
    CHECK(!opens(), "theirs alone, asked for both: nothing is open");
}

/* what the window knows of the first set: the file it sees, and what the way in a place is called */
static const char *sees(const char *k, int at) {
    static char out[4][80];
    static int n;
    char *o = out[n++ & 3], *j = bko_sets_json();
    JDoc d;
    o[0] = 0;
    if (j && !json_parse(j, strlen(j), &d, NULL, 0)) {
        const JVal *s = d.root->kid, *w = at < 0 ? s : json_get(s, "ways")->kid;
        for (; w && at > 0; at--) w = w->next;
        const char *v = w ? json_str(w, k) : NULL;
        snprintf(o, 80, "%s", v ? v : "");
        json_free(&d);
    }
    free(j);
    return o;
}
/* two keys: the one that isn't here goes on, and the one that is left out is out and confirms nothing */
static void fifth(const char *T, const char *disk) {
    char h[200], own[200];
    home(h, sizeof h, T, "five");
    snprintf(own, sizeof own, "%s-5", disk);
    mkdir(own, 0700);
    bko_start(h, "pc-cinco", news);
    plugged = 1;
    ASK("recovery", .what = BKO_MAKE, .mode = "both", .password = PW, .pin = PIN);
    CHECK(!bko_noted(op_id()) && !strcmp(wait_op(), "done"), "with the first key");
    char s[40];
    snprintf(s, sizeof s, "%s", setid);
    plugged = 3;
    ASK("done", .what = BKO_CHANGE, .set = s, .change = "add", .proof = "both", .proof_password = PW, .proof_pin = PIN, .key_name = "Verde ñ");
    /* the spare one is put away: nothing is asked of it, and it opens with the new password and what was there before */
    plugged = 1;
    ASK("done", .what = BKO_CHANGE, .set = s, .change = "password", .password = PW2, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    CHECK(!strstr(seen, "insert") && strstr(sets_(), "Verde ñ"), "it goes on: %s (%s)", sets_(), seen);
    bko_lock();
    plugged = 2;
    ASK("done", .what = BKO_OPEN, .set = s, .proof = "both", .proof_password = PW2);
    CHECK(opens() == 2, "those of before too: %d", opens());
    /* the first one was stolen. It is the only one there: refused by its name, nothing changes */
    plugged = 1;
    char *was = strdup(sets_());
    for (int i = 0; i < 2; i++) {
        ASK("key-out", .what = BKO_CHANGE, .set = s, .change = "password", .password = PW, .proof = "both", .proof_password = PW2, .proof_pin = i ? "not-its-PIN" : PIN, .out = sees("id", 0), .seen = sees("sha", -1));
        CHECK(!strcmp(json_str(doc.root, "way"), sees("id", 0)) && sees("id", 0)[0] && !strstr(seen, "touch"), "which one: %s (%s)", J, seen);
    }
    char *is = strdup(sets_());
    char *a = strstr(was, "\"ways\""), *b = strstr(is, "\"ways\"");
    CHECK(a && b && !strcmp(a, b), "nothing changed: %s", is);
    free(was); free(is);
    char id0[33], sha[65];
    snprintf(id0, sizeof id0, "%s", sees("id", 0));
    snprintf(sha, sizeof sha, "%s", sees("sha", -1));
    CHECK(strlen(sha) == 64 && !sees("id", 1)[0] && strlen(sees("id", 2)) == 32 && strcmp(sees("id", 2), id0), "each key has its own, and the recovery key none: %s", sets_());
#define NO(what_, ...) CHECK(bko_ask(&(BkoAsk){ .what = what_, .set = s, .proof = "both", __VA_ARGS__ }) == -1 && errno == EINVAL, "refused: %s", #__VA_ARGS__)
    NO(BKO_CHANGE, .change = "recovery", .out = "0", .seen = sha);
    NO(BKO_CHANGE, .change = "recovery", .out = id0);                       /* of which file? */
    NO(BKO_CHANGE, .change = "remove", .way = id0);
    NO(BKO_CHANGE, .change = "remove", .seen = sha);
    NO(BKO_CHANGE, .change = "password", .way = id0, .seen = sha);
    NO(BKO_CHANGE, .change = "recovery", .out = id0, .seen = "0");
    NO(BKO_OPEN, .out = id0, .seen = sha);
    NO(BKO_JOIN, .folder = own, .out = id0, .seen = sha);
    /* the window was looking at another file: nothing is made, whoever is named */
    plugged = 3;
    char *before = file_seen();
    char other[65];
    snprintf(other, sizeof other, "%s", sha);
    other[0] = other[0] == '0' ? '1' : '0';
    ASK("changed", .what = BKO_CHANGE, .set = s, .change = "password", .password = PW, .proof = "both", .proof_password = PW2, .proof_pin = PIN, .out = id0, .seen = other);
    ASK("changed", .what = BKO_CHANGE, .set = s, .change = "remove", .way = id0, .proof = "both", .proof_password = PW2, .proof_pin = PIN, .seen = other);
    ASK("changed", .what = BKO_CHANGE, .set = s, .change = "password", .password = PW, .proof = "both", .proof_password = PW2, .proof_pin = PIN, .seen = other);
    ASK("changed", .what = BKO_CHANGE, .set = s, .change = "remove", .way = "0123456789abcdef0123456789abcdef", .proof = "both", .proof_password = PW2, .proof_pin = PIN, .seen = sha);
    char *now = file_seen();
    CHECK(!strstr(seen, "touch") && strlen(before) > 64 && !strcmp(before, now), "nothing changed: %s (%s)", sets_(), seen);
    free(before); free(now);
    /* both are there, and that one answers first */
    plugged = 3;
    ASK("done", .what = BKO_CHANGE, .set = s, .change = "password", .password = PW, .proof = "both", .proof_password = PW2, .proof_pin = PIN, .out = id0, .seen = sha);
    CHECK(strcmp(sha, sees("sha", -1)) && !strstr(sets_(), "Test key 1") && strstr(sets_(), "Verde ñ"), "who is in it now: %s", sets_());
    bko_lock();
    plugged = 1;
    ASK("other-key", .what = BKO_OPEN, .set = s, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    CHECK(!bko_is_open(s), "it opens nothing");
    to_disk(own, 0, 0);
    say(T);
}
/* somebody changed that key's way on the disk, and a new computer has only the disk: which one it was is told, and it isn't one of the set's any more */
static void sixth(const char *T, const char *disk) {
    char h[200], c[400], own[200];
    CHECK(said(T), "what was said");
    home(h, sizeof h, T, "six");
    snprintf(own, sizeof own, "%s-5", disk);
    snprintf(c, sizeof c, "sed -i 's/\"pin\":false/\"pin\":true/' '%s'/keys-*.json", own);
    CHECK(!system(c), "changed");
    bko_start(h, "pc-seis", news);
    plugged = 0;
    ASK("done", .what = BKO_OPEN, .folder = own, .proof = "recovery", .proof_recovery = rec);
    CHECK(strstr(sets_(), "\"name\":\"Verde ñ\",\"added\":0,\"odd\":true}") != NULL, "which one it was: %s", sets_());
    ASK("key-needed", .what = BKO_JOIN, .folder = own, .proof = "recovery", .proof_recovery = rec);
    snprintf(c, sizeof c, "find '%s' -delete", own);
    if (system(c)) {}
}

/* what this computer knew is damaged, and the disk has a file that it had replaced: that one opens with the password that was changed */
static void seventh(const char *T, const char *disk) {
    char h[200], own[200], sid[40], c[1600], dir[400];
    home(h, sizeof h, T, "seven");
    snprintf(own, sizeof own, "%s-7", disk);
    mkdir(own, 0700);
    bko_start(h, "pc-siete", news);
    ASK("recovery", .what = BKO_MAKE, .mode = "password", .password = PW);
    CHECK(!bko_noted(op_id()) && !strcmp(wait_op(), "done"), "a set of its own");
    snprintf(sid, sizeof sid, "%s", setid);
    snprintf(dir, sizeof dir, "%s/.local/share/lordos/backup/%s", h, sid);
    to_disk(own, 0, 0);
    snprintf(c, sizeof c, "cp '%s'/keys-1.json '%s/old'", own, T);
    CHECK(!system(c), "a disk that was away has it");
    ASK("done", .what = BKO_CHANGE, .set = sid, .change = "password", .password = PW2, .proof = "password", .proof_password = PW);
    to_disk(own, 0, 0);
    CHECK(count("ls '%s'/keys-2.json", own) == 1 && count("ls '%s'", own) == 1, "the password was changed there");
    snprintf(c, sizeof c, "cp -a '%s' '%s/good' && cp '%s'/keys-2.json '%s/new'", dir, T, own, T);
    CHECK(!system(c), "kept");
    pid_t p = 0;
    int st = 0;
    /* each of the two files damaged, with the one that was replaced alone on the disk, and with both; each in a process that starts again */
    for (int k = 0; k < 6; k++) {
        fflush(stdout);
        if (!(p = fork())) {
            fails = total = 0;
            int both = k & 1, known = k / 2;                   /* known.json: whole, cut short after `had`, and cut before it */
            static const char *const damage[] = { "true", "sed -i 's/\"of\":\"../\"of\":\"zz/' \"$D/known.json\"", "truncate -s 30 \"$D/known.json\"" };
            setenv("D", dir, 1); setenv("K", T, 1); setenv("O", own, 1);
            snprintf(c, sizeof c, "rm -f \"$D\"/* \"$O\"/*; cp -a \"$K\"/good/. \"$D\"/ && truncate -s 60 \"$D\"/keys-2.json && %s && cp \"$K\"/old \"$O\"/keys-1.json && %s",
                     damage[known], both ? "cp \"$K\"/new \"$O\"/keys-2.json" : "true");
            CHECK(!system(c), "as it would be");
            snprintf(h, sizeof h, "%s/seven", T);
            execl("/proc/self/exe", "bkopen-test", both ? "9" : "8", T, own, known == 2 ? "blind" : "", (char *)NULL);
            _exit(3);
        }
        CHECK(p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && !WEXITSTATUS(st), "case %d", k);
    }
    snprintf(c, sizeof c, "find '%s' '%s/good' '%s/old' '%s/new' -delete", own, T, T, T);
    if (system(c)) {}
}
static int blind;                       /* nothing is left that says what it replaced */
static void only_old(const char *T, const char *own) {
    char h[200];
    BkfSet v[BKF_FILES];
    int old = -1, d = open(own, O_RDONLY | O_DIRECTORY), n = bkf_list(d, v, BKF_FILES);
    home(h, sizeof h, T, "seven");
    bko_start(h, "pc-siete", news);
    CHECK(n == 1, "one on the disk: %d", n);
    char hex[33];
    bkf_hex(v[0].set, hex);
    CHECK(!bko_is(hex) && !bko_pick(hex, v, n, &old) && old == !blind, "the window is told before anything is typed: %d", old);
    if (!blind) {
        ASK("replaced", .what = BKO_JOIN, .folder = own, .proof = "password", .proof_password = PW);
        CHECK(!bko_is(hex) && count("ls '%s'/keys-1.json", own) == 1, "nothing was made");
        ASK("wrong", .what = BKO_JOIN, .folder = own, .proof = "password", .proof_password = PW2, .replaced = 1);
    }
    ASK("done", .what = BKO_JOIN, .folder = own, .proof = "password", .proof_password = PW, .replaced = !blind);
    CHECK(bko_is(hex) && strstr(sets_(), "\"n\":2,"), "with a yes: %s", sets_());
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    close(d);
}
/* the one that it had last is there too: that is the one to go on with, whatever number the replaced one has */
static void old_and_new(const char *T, const char *own) {
    char h[200], hex[33];
    BkfSet v[BKF_FILES], w[2];
    int old = -1, d = open(own, O_RDONLY | O_DIRECTORY), n = bkf_list(d, v, BKF_FILES);
    home(h, sizeof h, T, "seven");
    bko_start(h, "pc-siete", news);
    CHECK(n == 2, "two on the disk: %d", n);
    if (n != 2) return;
    bkf_hex(v[0].set, hex);
    CHECK(!strcmp(v[0].name, "keys-2.json") && !bko_pick(hex, v, n, &old) && !old, "the one that wasn't replaced");
    w[0] = v[1]; w[1] = v[0];
    CHECK(bko_pick(hex, w, n, &old) == !blind && !old, "also when the replaced one goes before");
    ASK("wrong", .what = BKO_JOIN, .folder = own, .proof = "password", .proof_password = PW);
    CHECK(!bko_is(hex), "the password that was changed opens nothing");
    ASK("done", .what = BKO_JOIN, .folder = own, .proof = "password", .proof_password = PW2);
    CHECK(bko_is(hex) && strstr(sets_(), "\"n\":3,"), "and it goes on: %s", sets_());
    /* (what is known of before goes from the disk; with no record, the earlier one may be another computer's) */
    to_disk(own, 0, blind);
    CHECK(count("ls '%s'", own) == 1 + blind, "on the disk");
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    close(d);
}

static double secs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static const uint8_t *k_of(const BkoUse *u) { return u->k.keys[0]; }

int main(int argc, char **argv) {
    blind = argc == 5 && *argv[4];
    if (argc == 4 || argc == 5) {
        static void (*const parts[])(const char *, const char *) = { first, second, third, fourth, fifth, sixth, seventh, only_old, old_and_new };
        signal(SIGPIPE, SIG_IGN);
        pthread_t t;
        sem_init(&want_key, 0, 0);
        sem_init(&have_key, 0, 0);
        if (pthread_create(&t, NULL, plugger, NULL)) return 2;
        parts[argv[1][0] - '1'](argv[2], argv[3]);
        printf("  part %s: %d checks, %d failed\n", argv[1], total, fails);
        return fails != 0;
    }
    char T[] = "/tmp/lordos-bkopen-XXXXXX", disk[64], c[400];
    if (!mkdtemp(T)) return 2;
    snprintf(disk, sizeof disk, "%s/disk", T);
    mkdir(disk, 0700);
    int bad = 0;
    for (int i = 1; i < 8 && !bad; i++) { snprintf(c, sizeof c, "'%s' %d '%s' '%s'", argv[0], i, T, disk); fflush(stdout); bad = system(c); }
    snprintf(c, sizeof c, "find '%s' -delete", T);
    if (!bad && system(c)) {}
    puts(bad ? "bkopen-test: failed" : "bkopen-test: right");
    return bad != 0;
}
