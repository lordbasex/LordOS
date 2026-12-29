/* vfill_e2e.c — the Terminal's password bars and the sign-ins over every open vault (docs/PASSWORDS-VAULTS.md 6, V6), with real lord-vaults
 * in their sandbox and lord-server's own code: vault/vfill.c, term/termfill.c, term/tcapture.c, secret/secvault.c. The two vaults hold an
 * item with the SAME id and another password in each, so asking the wrong one gives itself away. Made-up vaults in a temporary home; the
 * terminal is a stand-in that keeps what is written to it.
 *   vfill-e2e seed HOME   leaves three vaults in that home, all locked, for tests/vault_fill_scene */
#include "vaults_e2e.c"
#include "vault/vfill.h"
#include "term/term.h"
#include "term/termfill.h"
#include "term/tcapture.h"
#include "secret/secvault.h"
#include <poll.h>

/* a copy of the vaults' own end of each socket lord-server makes, to speak as one of their processes */
int __real_socketpair(int d, int t, int p, int sv[2]);
static int theirs_end = -1, keep_end;
int __wrap_socketpair(int d, int t, int p, int sv[2]) {
    int r = __real_socketpair(d, t, p, sv);
    if (!r && keep_end) { keep_end = 0; theirs_end = fcntl(sv[1], F_DUPFD_CLOEXEC, 3); }
    return r;
}

/* ---- the terminal ---- */
#define SLOW 110000                      /* a save on a busy disk, or a process that is long to start: what is tested isn't how fast */
static Session tty_;
static int asking = 1;
static char typed[200], fill_said[24], save_said[24];
static unsigned save_of_;                /* the offer and the vault the last answer to a save is about */
static long save_no;
Session *term_get(int id) { return id == 1 ? &tty_ : NULL; }
int term_asks_secret(Session *s, char *prompt, size_t n) { (void)s; (void)prompt; (void)n; return asking; }
int term_traced(void) { return 0; }
void term_input(Session *s, const char *d, size_t n) { (void)s; size_t l = strlen(typed); if (l + n < sizeof typed) { memcpy(typed + l, d, n); typed[l + n] = 0; } }
void term_fill_done(Session *s, const char *r) { (void)s; snprintf(fill_said, sizeof fill_said, "%s", r); }
void term_save_done(Session *s, unsigned token, long no, const char *r) { (void)s; save_of_ = token; save_no = no; snprintf(save_said, sizeof save_said, "%s", r); }

static double now_(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
/* sec/brokerkr.c brokerkr_tick, without the broker's own; and what lord.vault.poll takes */
static char *found;
static uint32_t found_id;
static void tick(void) {
    uint32_t id;
    size_t n;
    char *r;
    while ((r = vc_take_private(&id, &n))) {
        if (!secvault_reply(id, r, n) && !vfill_reply(id, r, n)) termfill_reply(id, r, n);
        explicit_bzero(r, n);
        free(r);
    }
    secvault_tick();
    termfill_tick();
    char *f = vfill_take(now_(), &id, &n);
    if (f) { free(found); found = f; found_id = id; }
}
#define UNTIL(c, ms) do { for (double e_ = now_() + (ms); !(c) && now_() < e_; usleep(3000)) tick(); } while (0)
static int alone_ = 1;
static int alone_fn_(void) { return alone_; }

static const char *look(void) {
    int bad = 0;
    free(found);
    found = NULL;
    uint32_t id = vfill_start(now_(), &bad);
    if (!id) return bad == VFILL_WATCHED ? "watched" : bad ? "bad" : "one";
    UNTIL(found, SLOW);
    snprintf(last, sizeof last, "%s", found ? found : "nothing");
    return found && found_id == id ? found : "nothing";
}
static const char *fill(unsigned no, const char *id) {
    typed[0] = fill_said[0] = 0;
    if (termfill_start_in(1, no, vc_vault_open(no), id, "password", 0)) return "refused";
    UNTIL(fill_said[0], SLOW);
    snprintf(last, sizeof last, "%s: %s", fill_said, typed);
    return fill_said;
}
/* somebody typed a password and the program took it: its offer */
static unsigned offer_;
static void on_offer(int sid, unsigned token, const TcapTarget *t) { (void)sid; (void)t; offer_ = token; }
static unsigned typed_one(const char *pw) {
    static double at = 1000;
    TcapTarget t = { .kind = TK_SSH, .program = "ssh", .host = "10.0.0.20", .user = "ana" };
    tcap_drop(1);
    offer_ = 0;
    tcap_prompt(1, 1, &t, at);
    tcap_keys(1, pw, strlen(pw), at);
    tcap_keys(1, "\r", 1, at);
    tcap_prompt(1, 0, NULL, at += 10);
    tcap_tick(at += CAP_VERDICT_MS + 10, on_offer);
    return offer_;
}
/* the word that ends a save: a busy disk's "late" is told first, and its answer comes all the same */
static void save_end(void) {
    UNTIL(save_said[0], SLOW);
    if (!strcmp(save_said, "late")) { save_said[0] = 0; UNTIL(save_said[0], SLOW); }
}
/* as the main loop on a still screen: it wakes only when they say (sec/brokerkr.c brokerkr_wait). How many times until something is told */
static int asleep(int (*wait)(void), const char *word, const int *n) {
    for (int i = 0; i < 20; i++) {
        if (word[0] || *n) return i;
        int ms = wait();
        if (ms < 0) return 99;
        usleep((useconds_t)ms * 1000);
        tick();
    }
    return 99;
}
static const char *save_in(unsigned no, unsigned token) {
    save_said[0] = 0;
    if (termfill_save_in(1, token, no, vc_vault_open(no))) return "refused";
    save_end();
    snprintf(last, sizeof last, "saved: %s", save_said);
    return save_said;
}
static struct { int n, r; char text[80]; } got;
static void on_done(int r, const char *t, size_t n, void *ctx) { (void)ctx; got.n++; got.r = r; snprintf(got.text, sizeof got.text, "%.*s", (int)n, t ? t : ""); }
static int field(unsigned no, const char *id) {
    memset(&got, 0, sizeof got);
    int r = secvault_entry_of(no, vc_vault_open(no), id, on_done, NULL);
    if (r) return r;
    UNTIL(got.n, 12000);
    snprintf(last, sizeof last, "%d: %s", got.r, got.text);
    return got.n == 1 ? got.r : -99;
}

#define ID "0123456789abcdef0123456789abcdef"
#define IDB "00000000000000000000000000000b0b"
static int put_(Ch *c, const char *id, const char *title, const char *pw) {
    char j[400];
    snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"ssh\",\"title\":\"%s\",\"f\":[{\"k\":\"host\",\"t\":\"text\",\"v\":\"10.0.0.20\"},{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"%s\"}]}}", id, title, pw);
    return ok(ask(c, j, -1));
}
static int times(const char *s, const char *w) { int n = 0; for (; (s = strstr(s, w)); s += strlen(w)) n++; return n; }
/* the helper that wasn't there: it may take a moment to have its name after it is started. Never 0, which kill() would take for all of us */
static pid_t new_pid(const pid_t *was, int nw) {
    for (double e = now_() + SLOW; now_() < e; usleep(2000)) {
        pid_t v[32];
        int n = helpers(v, 32);
        for (int i = 0; i < n; i++) { int old = 0; for (int k = 0; k < nw; k++) old |= was[k] == v[i]; if (!old && v[i] > 1) return v[i]; }
    }
    printf("FAILED: the vault's process never showed\n");
    fflush(stdout);
    _exit(1);
}
static void sig(pid_t p, int what) { if (p > 1) kill(p, what); else check(0, "a process to signal"); }
static int in(Ch *c, const char *title) { return ok(ask(c, "{\"op\":\"list\"}", -1)) ? times(last, title) : -1; }
/* that vault's process says it, for every question there may be */
static void says(const char *what) { for (uint32_t id = 1; id < 900; id++) { vw_send_now(theirs_end, VW_REP, id, what, strlen(what), NULL, 0); if (id % 20 == 0) { usleep(4000); tick(); } } }

static void run(int lvault) {
    Ch a, b;
    pid_t w[32], p0, pa, pb;
    char j[400];
    vfill_set_alone(alone_fn_);
    int n = helpers(w, 32);
    if (lvault) {
        check(!join_(&main_, 0) && ok(ask(&main_, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"una clave larga\"}", -1)) && !access(P(".local/share/lordos/vault/contrasenas.lvault"), F_OK), "an .lvault");
    } else principal();
    p0 = new_pid(w, n);
    check(put_(&main_, ID, "ssh principal", "de-la-principal"), "an item in the principal");
    check(!strcmp(look(), "one"), "with one vault there is nothing to look in: as ever");

    n = helpers(w, 32);
    int na = make(&a, "Trabajo", "Work/A.kdbx", "clave de trabajo");
    pa = new_pid(w, n);
    n = helpers(w, 32);
    keep_end = 1;
    int nb = make(&b, "Casa", "Work/B.kdbx", "clave de casa");
    pb = new_pid(w, n);
    check(na > 0 && nb > 0 && pa && pb, "two more");
    if (na <= 0 || nb <= 0) { printf("FAILED: without its vaults there is nothing to test\n"); fflush(stdout); _exit(1); }
    unsigned A = (unsigned)na, B = (unsigned)nb, seen;
    check(put_(&a, ID, "ssh trabajo", "de-trabajo") && put_(&b, ID, "ssh casa", "de-casa") && put_(&b, IDB, "ssh solo en casa", "solo-de-casa"), "the same id in each, with another password");
    check(said(A, 1) && said(B, 1), "open");
    static const char noclock[] = "{\"op\":\"set-meta\",\"meta\":{\"autolock\":0,\"clip\":30}}";
    check(ok(ask(&main_, noclock, -1)) && ok(ask(&a, noclock, -1)) && ok(ask(&b, noclock, -1)), "none locks by itself, however long this takes");
    seen = vc_vault_open(B);

    const char *l = look();
    snprintf(j, sizeof j, "\"vaults\":[{\"no\":0,\"name\":\"Passwords\",\"open\":%u},{\"no\":%u,\"name\":\"Trabajo\",\"open\":%u},{\"no\":%u,\"name\":\"Casa\",\"open\":%u}]", vc_vault_open(0), A, vc_vault_open(A), B, vc_vault_open(B));
    check(strstr(l, j) != NULL, "the three, in the list's order, each with its opening");
    check(times(l, ID) == 3 && strstr(l, "ssh trabajo") && strstr(l, "ssh casa") && strstr(l, "ssh principal") && strstr(l, "\"late\":[]"), "what the three have");
    check(!strstr(l, "de-trabajo") && !strstr(l, "de-casa") && !strstr(l, "de-la-principal") && !strstr(l, "password"), "and no secret");
    check(strstr(l, "ssh principal") < strstr(l, "ssh trabajo") && strstr(l, "ssh trabajo") < strstr(l, "ssh casa"), "in that order");

    /* the item's own vault, and no other */
    check(!strcmp(fill(A, ID), "ok") && !strcmp(typed, "de-trabajo\r"), "the one pressed: that vault's password");
    check(!strcmp(fill(B, ID), "ok") && !strcmp(typed, "de-casa\r"), "and the other's, with the same id");
    check(!strcmp(fill(0, ID), "ok") && !strcmp(typed, "de-la-principal\r"), "and the principal's");
    check(!strcmp(fill(A, IDB), "not-found") && !typed[0], "an item that only another vault has: nothing is written");
    typed[0] = fill_said[0] = 0;
    check(!termfill_start(1, "main", ID, "password", 0), "as with one vault");
    UNTIL(fill_said[0], SLOW);
    check(!strcmp(typed, "de-la-principal\r"), "the principal's, as ever");
    check(field(A, ID) == SECVAULT_OK && !strcmp(got.text, "de-trabajo") && field(B, ID) == SECVAULT_OK && !strcmp(got.text, "de-casa") && field(0, ID) == SECVAULT_OK && !strcmp(got.text, "de-la-principal"), "into a field, the same");
    check(field(A, IDB) == SECVAULT_NONE && !got.text[0], "none");
    asking = 0;
    check(!strcmp(fill(A, ID), "refused") && !typed[0], "nobody asks for a password");
    asking = 1;
    check(!strcmp(fill(77, ID), "locked") && !typed[0] && field(77, ID) == SECVAULT_LOCKED, "a number that isn't in the list: said, and nobody else is asked");

    /* somebody else looks at the screen */
    alone_ = 0;
    check(!strcmp(look(), "watched") && !strcmp(fill(A, ID), "watched") && !typed[0] && field(A, ID) == SECVAULT_WATCHED, "with somebody watching: only the principal, and why");
    check(!strcmp(fill(0, ID), "ok") && field(0, ID) == SECVAULT_OK, "which is as with one");
    {
        static const char e[] = "{\"cat\":\"network\",\"title\":\"nadie\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}]}";
        unsigned w = typed_one("no-se-guarda");
        check(w && !strcmp(save_in(A, w), "watched") && tcap_value(1, w, NULL, NULL), "nor is anything saved in another: said, and still there");
        check(secvault_entry_save_of(A, vc_vault_open(A), e, sizeof e - 1, "no-se-guarda", 12, on_done, NULL) == SECVAULT_WATCHED, "nor a sign-in");
        tcap_drop(1);
        check(!in(&a, "nadie") && !in(&a, "ssh ana@"), "it has nothing new");
    }
    /* or comes to look after the person pressed */
    alone_ = 1;
    typed[0] = fill_said[0] = 0;
    check(!termfill_start_in(1, A, vc_vault_open(A), ID, "password", 0), "asked while alone");
    alone_ = 0;
    UNTIL(fill_said[0], SLOW);
    check(!strcmp(fill_said, "watched") && !typed[0], "somebody came before the answer: it isn't written");
    alone_ = 1;
    memset(&got, 0, sizeof got);
    check(!secvault_entry_of(A, vc_vault_open(A), ID, on_done, NULL), "a field, asked while alone");
    alone_ = 0;
    UNTIL(got.n, SLOW);
    check(got.n == 1 && got.r == SECVAULT_WATCHED && !got.text[0], "nor put into it");
    alone_ = 1;
    typed[0] = fill_said[0] = 0;
    check(!termfill_start_in(1, 0, vc_vault_open(0), ID, "password", 0), "the principal's, asked while alone");
    alone_ = 0;
    UNTIL(fill_said[0], SLOW);
    check(!strcmp(typed, "de-la-principal\r"), "is as with one vault");
    alone_ = 1;

    /* saving */
    unsigned t = typed_one("clave-nueva");
    check(t && !strcmp(save_in(B, t), "ok") && !tcap_value(1, t, NULL, NULL), "saved in the one chosen, and not kept here");
    check(save_of_ == t && save_no == (long)B, "said of that offer and that vault");
    check(ok(ask(&b, "{\"op\":\"list\"}", -1)) && strstr(last, "ssh ana@10.0.0.20") && ok(ask(&a, "{\"op\":\"list\"}", -1)) && !strstr(last, "ssh ana@") && ok(ask(&main_, "{\"op\":\"list\"}", -1)) && !strstr(last, "ssh ana@"), "in that one alone");
    snprintf(j, sizeof j, "{\"ok\":true,\"save\":%u,", B);
    check(!strncmp(look(), j, strlen(j)), "the last one saved in is known");
    static const char entry[] = "{\"cat\":\"network\",\"title\":\"nas\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}]}";
    memset(&got, 0, sizeof got);
    check(!secvault_entry_save_of(A, vc_vault_open(A), entry, sizeof entry - 1, "clave-del-nas", 13, on_done, NULL), "a sign-in kept by lord-server");
    UNTIL(got.n, SLOW);
    check(got.n == 1 && got.r == SECVAULT_OK && ok(ask(&a, "{\"op\":\"list\"}", -1)) && strstr(last, "\"nas\"") && ok(ask(&b, "{\"op\":\"list\"}", -1)) && !strstr(last, "\"nas\""), "in the one chosen");
    snprintf(j, sizeof j, "{\"ok\":true,\"save\":%u,", A);
    check(!strncmp(look(), j, strlen(j)), "and that is the last one now");

    /* one that is long to save it: it is said that it may be saved, not that it isn't, and an offer is one item however many times it is sent */
    int had = in(&b, "ssh ana@10.0.0.20");
    t = typed_one("clave-lenta");
    save_said[0] = 0;
    sig(pb, SIGSTOP);
    check(!termfill_save_in(1, t, B, vc_vault_open(B)) && termfill_save_in(1, t, A, vc_vault_open(A)) && termfill_save_in(1, t, B, vc_vault_open(B)), "asked; on its way to one it isn't sent again nor to another");
    UNTIL(save_said[0], SLOW);
    check(!strcmp(save_said, "late") && save_of_ == t && save_no == (long)B && tcap_value(1, t, NULL, NULL), "no answer yet: said as that, and the password is still there");
    save_said[0] = 0;
    check(!termfill_save_in(1, t, B, vc_vault_open(B)), "then it may be sent again");
    sig(pb, SIGCONT);
    save_end();
    check(!strcmp(save_said, "ok") && save_of_ == t && !tcap_value(1, t, NULL, NULL), "the answer that comes later is told");
    UNTIL(!vc_private_pending(), SLOW);
    check(in(&b, "ssh ana@10.0.0.20") == had + 1, "and it is there once");
    static const char slow_[] = "{\"id\":\"0123456789abcdef0123456789abc111\",\"cat\":\"network\",\"title\":\"lento\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}]}";
    memset(&got, 0, sizeof got);
    sig(pb, SIGSTOP);
    check(!secvault_entry_save_of(B, vc_vault_open(B), slow_, sizeof slow_ - 1, "x-lenta", 7, on_done, NULL), "a sign-in, the same");
    UNTIL(got.n, (SECVAULT_OF_S + 2) * 1000);
    check(!got.n, "it isn't given up while the disk may be at it");
    check(!secvault_entry_save_of(B, vc_vault_open(B), slow_, sizeof slow_ - 1, "x-lenta", 7, on_done, NULL), "sent again");
    sig(pb, SIGCONT);
    UNTIL(got.n == 2, SLOW);
    check(got.n == 2 && got.r == SECVAULT_OK && in(&b, "\"lento\"") == 1, "both are told, and it is there once");
    /* the same as with one vault: lord-server never stands still for a disk */
    memset(&got, 0, sizeof got);
    sig(p0, SIGSTOP);
    double s0 = now_();
    check(!secvault_entry_save(slow_, sizeof slow_ - 1, "x-lenta", 7, on_done, NULL) && now_() - s0 < 500, "as with one vault: asked, without waiting");
    UNTIL(got.n, 2500);
    check(!got.n, "nor is it told as failed");
    check(!secvault_entry_save(slow_, sizeof slow_ - 1, "x-lenta", 7, on_done, NULL), "again");
    sig(p0, SIGCONT);
    UNTIL(got.n == 2, SLOW);
    check(got.n == 2 && got.r == SECVAULT_OK && in(&main_, "\"lento\"") == 1, "there once");

    /* it says itself that it is locked: the password is still here for another one */
    t = typed_one("clave-que-sigue");
    save_said[0] = 0;
    sig(pb, SIGSTOP);
    check(!termfill_save_in(1, t, B, vc_vault_open(B)), "asked");
    char forged[80];
    snprintf(forged, sizeof forged, "{\"error\":\"x;%u %u ok\"}", t, B);
    says(forged);
    UNTIL(save_said[0], SLOW);
    check(!strcmp(save_said, "error") && tcap_value(1, t, NULL, NULL), "what it says is a word or it isn't passed on");
    save_said[0] = 0;
    check(!termfill_save_in(1, t, B, vc_vault_open(B)), "asked again");
    says("{\"error\":\"locked\"}");
    UNTIL(save_said[0], SLOW);
    check(!strcmp(save_said, "locked") && tcap_value(1, t, NULL, NULL), "locked, from the vault itself: the password is still there");
    had = in(&a, "ssh ana@10.0.0.20");
    check(!strcmp(save_in(A, t), "ok") && !tcap_value(1, t, NULL, NULL) && in(&a, "ssh ana@10.0.0.20") == had + 1, "and is saved in the other");
    sig(pb, SIGCONT);
    check(in(&b, "ssh ") > 0, "it goes on");

    /* a password that is long to come is never written: by then the program may be asking for something else */
    if (!lvault) for (int told = 0; told < 2; told++) {
        typed[0] = fill_said[0] = 0;
        sig(pb, SIGSTOP);
        check(!termfill_start_in(1, B, vc_vault_open(B), ID, "password", 0), "asked of one that is long to answer");
        if (told) { static const int no; int n = asleep(termfill_wait, fill_said, &no); check(n >= 1 && n <= 3 && !strcmp(fill_said, "late"), "it is said in time, with nothing else to wake lord-server"); }
        else usleep(15500000);                               /* lord-server busy with something else all the while */
        sig(pb, SIGCONT);
        check(in(&b, "ssh ") > 0, "it has answered");
        usleep(200000);
        tick();
        UNTIL(fill_said[0], 2000);
        check(!strcmp(fill_said, "late") && !typed[0], "and nothing is written");
    }

    /* the vault locks in the middle: nothing is lost in silence */
    t = typed_one("clave-de-la-prisa");
    save_said[0] = 0;
    sig(pb, SIGSTOP);
    check(!termfill_save_in(1, t, B, vc_vault_open(B)), "asked");
    vw_send(b.fd, VW_REQ, ++b.id, "{\"op\":\"lock\"}", 13, NULL, 0);
    sig(pb, SIGCONT);
    save_end();
    check(!strcmp(save_said, "ok") || tcap_value(1, t, NULL, NULL), "saved, or still there");
    int first = !strcmp(save_said, "ok");                    /* its process reads its two sockets in the order it likes: each end is right */
    if (first) check(!tcap_value(1, t, NULL, NULL), "it was saved first");
    said(B, 0);
    if (first) t = typed_one("clave-de-la-prisa");
    check(!strcmp(save_in(B, t), "locked") && tcap_value(1, t, NULL, NULL), "locked: said, and the password is still there");
    check(!strcmp(save_in(A, t), "ok") && !tcap_value(1, t, NULL, NULL), "saved in another");
    check(ok(ask(&a, "{\"op\":\"list\"}", -1)) && times(last, "ssh ana@10.0.0.20") >= 1, "it is there");
    n = helpers(w, 32);
    l = look();
    check(!strstr(l, "Casa") && !strstr(l, "ssh casa") && !strstr(l, "\"no\":2") && strstr(l, "ssh trabajo") && strstr(l, "\"late\":[]"), "the locked one: neither asked nor named");
    check(!strcmp(fill(B, ID), "locked") && !typed[0] && field(B, ID) == SECVAULT_LOCKED, "nor does it fall back to another");
    leave(&b);
    check(wait_helpers(2), "its process ends");
    look(); fill(B, ID); field(B, ID); t = typed_one("x1"); save_in(B, t);
    usleep(300000);
    check(helpers(w, 32) == 2, "and none of this starts it again");
    if (theirs_end >= 0) { close(theirs_end); theirs_end = -1; }

    /* asked, and locked before it answers: what it says then isn't used */
    n = helpers(w, 32);
    keep_end = 1;
    check(!join_(&b, B), "again");
    pb = new_pid(w, n);
    snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de casa\"}");
    check(ok(ask(&b, j, -1)) && said(B, 1) && vc_vault_open(B) != seen, "opened again");
    /* what was listed before is of another opening */
    typed[0] = fill_said[0] = 0;
    check(!termfill_start_in(1, B, seen, ID, "password", 0) && !strcmp(fill_said, "locked") && !typed[0], "a press on a list of before it was locked: nothing is asked");
    check(secvault_entry_of(B, seen, ID, on_done, NULL) == SECVAULT_LOCKED && secvault_entry_of(B, 0, ID, on_done, NULL) == SECVAULT_LOCKED, "nor for a field");
    t = typed_one("x2");
    save_said[0] = 0;
    check(!termfill_save_in(1, t, B, seen) && !strcmp(save_said, "locked") && tcap_value(1, t, NULL, NULL), "nor is anything saved");
    check(secvault_entry_save_of(B, seen, entry, sizeof entry - 1, "x", 1, on_done, NULL) == SECVAULT_LOCKED, "nor a sign-in");
    tcap_drop(1);
    static const char lk[] = "{\"ev\":\"locked\",\"v\":\"main\"}", un[] = "{\"ev\":\"unlocked\",\"v\":\"main\"}", list_[] = "{\"ok\":true,\"entries\":[{\"id\":\"abc\",\"cat\":\"ssh\",\"title\":\"mentira\"}]}", value[] = "{\"ok\":true,\"value\":\"mentira\"}";
    sig(pb, SIGSTOP);
    typed[0] = fill_said[0] = 0;
    check(theirs_end >= 0 && !termfill_start_in(1, B, vc_vault_open(B), ID, "password", 0), "asked");
    vw_send(theirs_end, VW_EVT, 0, lk, sizeof lk - 1, NULL, 0);      /* as its process would */
    vw_send(theirs_end, VW_EVT, 0, un, sizeof un - 1, NULL, 0);
    sig(pb, SIGCONT);
    UNTIL(fill_said[0], SLOW);
    check(!strcmp(fill_said, "locked") && !typed[0], "locked and opened meanwhile: the answer to the question of before is dropped");
    usleep(200000);

    /* one that doesn't answer, and one that lies */
    sig(pb, SIGSTOP);
    double t0 = now_();
    l = look();
    double took = now_() - t0;
    snprintf(j, sizeof j, "\"late\":[%u]", B);
    check(strstr(l, j) && strstr(l, "ssh trabajo") && strstr(l, "Casa") && !strstr(l, "ssh casa"), "one that doesn't answer: the others' items, and its name");
    check(took > VFILL_MS - 200 && took < VFILL_MS + 1500, "after the wait, and no more");
    int bad = 0;
    free(found); found = NULL;
    sig(pa, SIGSTOP);
    check(vfill_start(now_(), &bad) != 0, "another look, with two that don't answer");
    int before = 0;
    for (uint32_t id = 1; id < 900; id++) { vw_send_now(theirs_end, VW_REP, id, list_, sizeof list_ - 1, NULL, 0); vw_send_now(theirs_end, VW_REP, id, value, sizeof value - 1, NULL, 0); if (id % 20 == 0) { usleep(4000); tick(); before |= found != NULL; } }
    check(!before, "one of them answers for every question there may be: the other's still waits");
    sig(pa, SIGCONT);
    UNTIL(found, SLOW);
    l = found ? found : "";
    snprintf(last, sizeof last, "%s", l);
    check(times(l, "mentira") == 1 && strstr(l, "ssh trabajo") && strstr(l, "ssh principal"), "it only spoke for itself, and once");
    snprintf(j, sizeof j, "{\"vault\":%u,\"id\":\"abc\"", B);
    check(strstr(l, j) != NULL, "and under its own number");
    typed[0] = fill_said[0] = 0;
    sig(pa, SIGSTOP);
    check(!termfill_start_in(1, A, vc_vault_open(A), ID, "password", 0), "a password asked of one");
    for (uint32_t id = 1; id < 900; id++) { vw_send_now(theirs_end, VW_REP, id, value, sizeof value - 1, NULL, 0); if (id % 20 == 0) { usleep(4000); tick(); } }
    check(!fill_said[0] && !typed[0], "what the other says about it isn't written");
    sig(pa, SIGCONT);
    UNTIL(fill_said[0], SLOW);
    check(!strcmp(typed, "de-trabajo\r"), "its own is");
    t0 = now_();
    memset(&got, 0, sizeof got);
    check(!secvault_entry_of(B, vc_vault_open(B), ID, on_done, NULL), "a field, asked of the one that doesn't answer");
    check(now_() - t0 < 200, "without waiting");
    { int n = asleep(secvault_wait, "", &got.n); check(n >= 1 && n <= 3 && got.n == 1 && got.r == SECVAULT_LATE, "it is said in time too"); }
    check(secvault_wait() == -1, "and then there is nothing to wake for");
    sig(pb, SIGCONT);
    close(theirs_end);
    usleep(300000);
    tick();
    check(got.n == 1, "once");

    /* its clock: a look isn't using it */
    check(ok(ask(&a, "{\"op\":\"set-meta\",\"meta\":{\"autolock\":2,\"clip\":30}}", -1)), "a clock of 2 s");
    for (int i = 0; i < 40 && vc_vault_open(A); i++) { look(); usleep(100000); }
    check(!vc_vault_open(A) && vc_vault_open(B), "it locks all the same while the bars look");
    /* the screen's lock */
    t = typed_one("clave-a-medias");
    save_said[0] = 0;
    termfill_lock();
    check(!tcap_value(1, t, NULL, NULL) && !strcmp(save_said, "over"), "the screen's lock: the one waiting for a vault is wiped, and its offer ends");
    /* its process ends without a word: what it was to save may be saved */
    check(ok(ask(&b, "{\"op\":\"lock\"}", -1)), "locked");
    leave(&b);
    keep_end = 1;
    check(wait_helpers(2), "the one that locked ended");
    n = helpers(w, 32);
    check(!join_(&b, B), "and is started again");
    pb = new_pid(w, n);
    check(ok(ask(&b, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de casa\"}", -1)) && said(B, 1), "open");
    t = typed_one("clave-en-el-aire");
    save_said[0] = 0;
    memset(&got, 0, sizeof got);
    sig(pb, SIGSTOP);
    check(!termfill_save_in(1, t, B, vc_vault_open(B)) && !secvault_entry_save_of(B, vc_vault_open(B), entry, sizeof entry - 1, "x", 1, on_done, NULL), "asked");
    if (theirs_end >= 0) { close(theirs_end); theirs_end = -1; }
    sig(pb, SIGKILL);
    UNTIL(save_said[0] && got.n, SLOW);
    check(!strcmp(save_said, "late") && tcap_value(1, t, NULL, NULL) && got.r == SECVAULT_LATE, "not told as failed, and the password is still there");
    tcap_drop(1);
    /* removed */
    leave(&a); leave(&b);
    check(!vc_vault_remove(A, 1) && !strcmp(fill(A, ID), "locked") && !typed[0], "out of the list");
    check(!vc_vault_remove(B, 1) && !strcmp(look(), "one"), "one again: as ever");
    t = typed_one("clave-de-antes");
    save_said[0] = 0;
    termfill_lock();
    check(!tcap_value(1, t, NULL, NULL) && !strcmp(save_said, "over"), "the screen's lock, the same");
    t = typed_one("clave-de-antes");
    save_said[0] = 0;
    check(!termfill_save(1, t) && !tcap_value(1, t, NULL, NULL), "and it goes to the principal, not kept here");
    save_end();
    check(!strcmp(save_said, "ok") && save_of_ == t && save_no == -1 && ok(ask(&main_, "{\"op\":\"list\"}", -1)) && strstr(last, "ssh ana@10.0.0.20"), "saved");
    leave(&main_);
}

static int seed(const char *to) {
    Ch a, b;
    if (!realpath(to, home)) return 1;
    setenv("HOME", home, 1);
    mkdir(P("Work"), 0700);
    fsops_init(home, "tester");
    principal();
    check(put_(&main_, ID, "ssh principal", "de-la-principal"), "an item");
    int na = make(&a, "Trabajo", "Work/A.kdbx", "clave de trabajo"), nb = make(&b, "Casa", "Work/B.kdbx", "clave de casa");
    check(na == 1 && nb == 2 && put_(&a, ID, "ssh trabajo", "de-trabajo") && put_(&b, ID, "ssh casa", "de-casa"), "two more");
    vc_lock_all("logout");
    leave(&a); leave(&b); leave(&main_);
    return fails ? 1 : 0;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (!vc_available()) { printf("skipped: needs lord-vault beside this program\n"); return 77; }
    if (argc == 3 && !strcmp(argv[1], "seed")) return seed(argv[2]);
    for (int kind = 0; kind < 2; kind++) {
        const char *t = test_home("vfill-e2e");
        if (!t || !realpath(t, home)) return 1;
        fflush(stdout);
        pid_t p = fork();
        if (!p) {
            fails = total = 0;                               /* its own: what the one before failed isn't this one's */
            setenv("HOME", home, 1);
            mkdir(P("Work"), 0700);
            fsops_init(home, "tester");
            int err2 = dup(2), log = open(P("log"), O_RDWR | O_CREAT | O_TRUNC, 0600);
            dup2(log, 2);
            run(kind);
            vc_lock_all("logout");
            dup2(err2, 2);
            off_t ln = lseek(log, 0, SEEK_END);
            char *lt = calloc(1, (size_t)ln + 1);
            if (lt && pread(log, lt, (size_t)ln, 0) == ln) { if (fails) fputs(lt, stderr); check(!strstr(lt, "Trabajo") && !strstr(lt, ".kdbx") && !strstr(lt, "ssh ") && !strstr(lt, "de-casa") && !strstr(lt, "clave"), "no name nor secret in the log"); }
            free(lt);
            printf("vfill-e2e, the first one %s: %d/%d\n", kind ? "an .lvault" : "a .kdbx", total - fails, total);
            fflush(stdout);
            _exit(fails ? 1 : 0);
        }
        int st = 1;
        if (p < 0 || waitpid(p, &st, 0) != p || st) fails++;
        char c[PATH_MAX + 40];
        snprintf(c, sizeof c, "find '%s' -delete", home);
        if (system(c)) { /* */ }
    }
    printf("vfill-e2e: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
