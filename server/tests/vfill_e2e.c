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
static Session tty_;
static int asking = 1;
static char typed[200], fill_said[24], save_said[24];
Session *term_get(int id) { return id == 1 ? &tty_ : NULL; }
int term_asks_secret(Session *s, char *prompt, size_t n) { (void)s; (void)prompt; (void)n; return asking; }
int term_traced(void) { return 0; }
void term_input(Session *s, const char *d, size_t n) { (void)s; size_t l = strlen(typed); if (l + n < sizeof typed) { memcpy(typed + l, d, n); typed[l + n] = 0; } }
void term_fill_done(Session *s, const char *r) { (void)s; snprintf(fill_said, sizeof fill_said, "%s", r); }
void term_save_done(Session *s, const char *r) { (void)s; snprintf(save_said, sizeof save_said, "%s", r); }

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
    if (!id) return bad ? "bad" : "one";
    UNTIL(found, 9000);
    snprintf(last, sizeof last, "%s", found ? found : "nothing");
    return found && found_id == id ? found : "nothing";
}
static const char *fill(unsigned no, const char *id) {
    typed[0] = fill_said[0] = 0;
    if (termfill_start_in(1, no, id, "password", 0)) return "refused";
    UNTIL(fill_said[0], 9000);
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
static const char *save_in(unsigned no, unsigned token) {
    save_said[0] = 0;
    if (termfill_save_in(1, token, no)) return "refused";
    UNTIL(save_said[0], 9000);
    snprintf(last, sizeof last, "saved: %s", save_said);
    return save_said;
}
static struct { int n, r; char text[80]; } got;
static void on_done(int r, const char *t, size_t n, void *ctx) { (void)ctx; got.n++; got.r = r; snprintf(got.text, sizeof got.text, "%.*s", (int)n, t ? t : ""); }
static int field(unsigned no, const char *id) {
    memset(&got, 0, sizeof got);
    int r = secvault_entry_of(no, id, on_done, NULL);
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
static pid_t new_pid(const pid_t *was, int nw) { pid_t v[32]; int n = helpers(v, 32); for (int i = 0; i < n; i++) { int old = 0; for (int k = 0; k < nw; k++) old |= was[k] == v[i]; if (!old) return v[i]; } return 0; }

static void run(int lvault) {
    Ch a, b;
    pid_t w[32], pa, pb;
    char j[400];
    vfill_set_alone(alone_fn_);
    if (lvault) {
        check(!join_(&main_, 0) && ok(ask(&main_, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"una clave larga\"}", -1)) && !access(P(".local/share/lordos/vault/contrasenas.lvault"), F_OK), "an .lvault");
    } else principal();
    check(put_(&main_, ID, "ssh principal", "de-la-principal"), "an item in the principal");
    check(!strcmp(look(), "one"), "with one vault there is nothing to look in: as ever");

    int n = helpers(w, 32), na = make(&a, "Trabajo", "Work/A.kdbx", "clave de trabajo");
    pa = new_pid(w, n);
    n = helpers(w, 32);
    keep_end = 1;
    int nb = make(&b, "Casa", "Work/B.kdbx", "clave de casa");
    pb = new_pid(w, n);
    check(na > 0 && nb > 0 && pa && pb, "two more");
    unsigned A = (unsigned)na, B = (unsigned)nb;
    check(put_(&a, ID, "ssh trabajo", "de-trabajo") && put_(&b, ID, "ssh casa", "de-casa") && put_(&b, IDB, "ssh solo en casa", "solo-de-casa"), "the same id in each, with another password");
    check(said(A, 1) && said(B, 1), "open");

    const char *l = look();
    snprintf(j, sizeof j, "\"vaults\":[{\"no\":0,\"name\":\"Passwords\"},{\"no\":%u,\"name\":\"Trabajo\"},{\"no\":%u,\"name\":\"Casa\"}]", A, B);
    check(strstr(l, j) != NULL, "the three, in the list's order");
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
    UNTIL(fill_said[0], 9000);
    check(!strcmp(typed, "de-la-principal\r"), "the principal's, as ever");
    check(field(A, ID) == SECVAULT_OK && !strcmp(got.text, "de-trabajo") && field(B, ID) == SECVAULT_OK && !strcmp(got.text, "de-casa") && field(0, ID) == SECVAULT_OK && !strcmp(got.text, "de-la-principal"), "into a field, the same");
    check(field(A, IDB) == SECVAULT_NONE && !got.text[0], "none");
    asking = 0;
    check(!strcmp(fill(A, ID), "refused") && !typed[0], "nobody asks for a password");
    asking = 1;
    check(!strcmp(fill(77, ID), "locked") && !typed[0] && field(77, ID) == SECVAULT_LOCKED, "a number that isn't in the list: said, and nobody else is asked");

    /* somebody else looks at the screen */
    alone_ = 0;
    check(!strcmp(look(), "one") && !strcmp(fill(A, ID), "locked") && !typed[0] && field(A, ID) == SECVAULT_LOCKED, "with somebody watching: only the principal");
    check(!strcmp(fill(0, ID), "ok"), "which is as with one");
    {
        static const char e[] = "{\"cat\":\"network\",\"title\":\"nadie\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}]}";
        unsigned w = typed_one("no-se-guarda");
        check(w && !strcmp(save_in(A, w), "locked"), "nor is anything saved in another");
        check(secvault_entry_save_of(A, e, sizeof e - 1, "no-se-guarda", 12, on_done, NULL) == SECVAULT_LOCKED, "nor a sign-in");
        tcap_drop(1);
        check(ok(ask(&a, "{\"op\":\"list\"}", -1)) && !strstr(last, "nadie") && !strstr(last, "ssh ana@"), "it has nothing new");
    }
    alone_ = 1;

    /* saving */
    unsigned t = typed_one("clave-nueva");
    check(t && !strcmp(save_in(B, t), "ok") && !tcap_value(1, t, NULL, NULL), "saved in the one chosen, and not kept here");
    check(ok(ask(&b, "{\"op\":\"list\"}", -1)) && strstr(last, "ssh ana@10.0.0.20") && ok(ask(&a, "{\"op\":\"list\"}", -1)) && !strstr(last, "ssh ana@") && ok(ask(&main_, "{\"op\":\"list\"}", -1)) && !strstr(last, "ssh ana@"), "in that one alone");
    snprintf(j, sizeof j, "{\"ok\":true,\"save\":%u,", B);
    check(!strncmp(look(), j, strlen(j)), "the last one saved in is known");
    static const char entry[] = "{\"cat\":\"network\",\"title\":\"nas\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}]}";
    memset(&got, 0, sizeof got);
    check(!secvault_entry_save_of(A, entry, sizeof entry - 1, "clave-del-nas", 13, on_done, NULL), "a sign-in kept by lord-server");
    UNTIL(got.n, 9000);
    check(got.n == 1 && got.r == SECVAULT_OK && ok(ask(&a, "{\"op\":\"list\"}", -1)) && strstr(last, "\"nas\"") && ok(ask(&b, "{\"op\":\"list\"}", -1)) && !strstr(last, "\"nas\""), "in the one chosen");
    snprintf(j, sizeof j, "{\"ok\":true,\"save\":%u,", A);
    check(!strncmp(look(), j, strlen(j)), "and that is the last one now");

    /* the vault locks in the middle: nothing is lost in silence */
    t = typed_one("clave-de-la-prisa");
    save_said[0] = 0;
    kill(pb, SIGSTOP);
    check(!termfill_save_in(1, t, B), "asked");
    check(termfill_save_in(1, t, A), "and on its way to one it isn't sent to another");
    vw_send(b.fd, VW_REQ, ++b.id, "{\"op\":\"lock\"}", 13, NULL, 0);
    kill(pb, SIGCONT);
    UNTIL(save_said[0], 9000);
    int first = !strcmp(save_said, "ok");                    /* its process reads its two sockets in the order it likes: both ends are right */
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
    check(ok(ask(&b, j, -1)) && said(B, 1), "opened again");
    static const char lk[] = "{\"ev\":\"locked\",\"v\":\"main\"}", un[] = "{\"ev\":\"unlocked\",\"v\":\"main\"}", list_[] = "{\"ok\":true,\"entries\":[{\"id\":\"abc\",\"cat\":\"ssh\",\"title\":\"mentira\"}]}", value[] = "{\"ok\":true,\"value\":\"mentira\"}";
    kill(pb, SIGSTOP);
    typed[0] = fill_said[0] = 0;
    check(theirs_end >= 0 && !termfill_start_in(1, B, ID, "password", 0), "asked");
    vw_send(theirs_end, VW_EVT, 0, lk, sizeof lk - 1, NULL, 0);      /* as its process would */
    vw_send(theirs_end, VW_EVT, 0, un, sizeof un - 1, NULL, 0);
    kill(pb, SIGCONT);
    UNTIL(fill_said[0], 9000);
    check(!strcmp(fill_said, "locked") && !typed[0], "locked and opened meanwhile: the answer to the question of before is dropped");
    usleep(200000);

    /* one that doesn't answer, and one that lies */
    kill(pb, SIGSTOP);
    double t0 = now_();
    l = look();
    double took = now_() - t0;
    snprintf(j, sizeof j, "\"late\":[%u]", B);
    check(strstr(l, j) && strstr(l, "ssh trabajo") && strstr(l, "Casa") && !strstr(l, "ssh casa"), "one that doesn't answer: the others' items, and its name");
    check(took > VFILL_MS - 200 && took < VFILL_MS + 1500, "after the wait, and no more");
    int bad = 0;
    free(found); found = NULL;
    kill(pa, SIGSTOP);
    check(vfill_start(now_(), &bad) != 0, "another look, with two that don't answer");
    int before = 0;
    for (uint32_t id = 1; id < 400; id++) { vw_send_now(theirs_end, VW_REP, id, list_, sizeof list_ - 1, NULL, 0); vw_send_now(theirs_end, VW_REP, id, value, sizeof value - 1, NULL, 0); if (id % 20 == 0) { usleep(4000); tick(); before |= found != NULL; } }
    check(!before, "one of them answers for every question there may be: the other's still waits");
    kill(pa, SIGCONT);
    UNTIL(found, 9000);
    l = found ? found : "";
    snprintf(last, sizeof last, "%s", l);
    check(times(l, "mentira") == 1 && strstr(l, "ssh trabajo") && strstr(l, "ssh principal"), "it only spoke for itself, and once");
    snprintf(j, sizeof j, "{\"vault\":%u,\"id\":\"abc\"", B);
    check(strstr(l, j) != NULL, "and under its own number");
    typed[0] = fill_said[0] = 0;
    kill(pa, SIGSTOP);
    check(!termfill_start_in(1, A, ID, "password", 0), "a password asked of one");
    for (uint32_t id = 1; id < 400; id++) { vw_send_now(theirs_end, VW_REP, id, value, sizeof value - 1, NULL, 0); if (id % 20 == 0) { usleep(4000); tick(); } }
    check(!fill_said[0] && !typed[0], "what the other says about it isn't written");
    kill(pa, SIGCONT);
    UNTIL(fill_said[0], 9000);
    check(!strcmp(typed, "de-trabajo\r"), "its own is");
    t0 = now_();
    memset(&got, 0, sizeof got);
    check(!secvault_entry_of(B, ID, on_done, NULL), "a field, asked of the one that doesn't answer");
    check(now_() - t0 < 200, "without waiting");
    UNTIL(got.n, 14000);
    check(got.n == 1 && got.r == SECVAULT_FAILED, "it is said in the end");
    kill(pb, SIGCONT);
    close(theirs_end);
    usleep(300000);
    tick();
    check(got.n == 1, "once");

    /* its clock: a look isn't using it */
    check(ok(ask(&b, "{\"op\":\"set-meta\",\"meta\":{\"autolock\":2,\"clip\":30}}", -1)), "a clock of 2 s");
    for (int i = 0; i < 40 && vc_vault_open(B); i++) { look(); usleep(100000); }
    check(!vc_vault_open(B) && vc_vault_open(A), "it locks all the same while the bars look");
    /* the screen's lock */
    t = typed_one("clave-a-medias");
    save_said[0] = 0;
    termfill_lock();
    check(!tcap_value(1, t, NULL, NULL) && !strcmp(save_said, "over"), "the screen's lock: the one waiting for a vault is wiped, and its offer ends");
    /* removed */
    leave(&a); leave(&b);
    check(!vc_vault_remove(A, 1) && !strcmp(fill(A, ID), "locked") && !typed[0], "out of the list");
    check(!vc_vault_remove(B, 1) && !strcmp(look(), "one"), "one again: as ever");
    t = typed_one("clave-de-antes");
    termfill_lock();
    check(tcap_value(1, t, NULL, NULL) != NULL, "with one vault the lock leaves the offer as it did");
    save_said[0] = 0;
    check(!termfill_save(1, t) && !tcap_value(1, t, NULL, NULL), "and it goes to the principal, not kept here");
    UNTIL(save_said[0], 9000);
    check(!strcmp(save_said, "ok") && ok(ask(&main_, "{\"op\":\"list\"}", -1)) && strstr(last, "ssh ana@10.0.0.20"), "saved");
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
