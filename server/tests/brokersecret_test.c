/* brokersecret_test.c — secret fields for the isolated system apps (src/sec/brokersecret.c, BOP_SECRET) with the real
 * fields (src/secret/secfield.c) and the real table (src/secret/secuse_app.c): who may use them, that a handle is its
 * owner's alone, that an app's field has the keys only while its window has the keyboard, that a closed connection
 * wipes its fields, what an AI agent's input may not do, and what a "use" becomes. The broker's replies and events, the
 * compositor's focus, lord-vault's control channel, the keyring and lord-maild are stand-ins that keep what they were
 * given. Synthetic passwords only. */
#include "../src/sec/broker_int.h"
#include "../src/secret/secfield.h"
#include "../src/secret/secuse_app.h"
#include "../src/secret/secstrength.h"
#include "../src/hw/pkfield.h"
#include "../src/keyboard.h"

#include <fcntl.h>
#include <stdarg.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int run, bad;
#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- stand-ins ---- */
void kb_key(int code, int value, KeyInfo *k) {
    memset(k, 0, sizeof *k);
    if (!value) return;
    const char *c = code == KEY_A ? "a" : code == KEY_B ? "b" : code == KEY_C ? "c" : code == KEY_SPACE ? " " : code == KEY_1 ? "1" : code == KEY_APOSTROPHE ? "\"" : "";
    snprintf(k->chr, sizeof k->chr, "%s", c);
}
static int agent, wl_pid;
int hands_delivering(void) { return 0; }
int hands_agent_owns_input(void) { return agent; }
int wl_focus_pid(void) { return wl_pid; }
int brokersrv_conn_system(int conn) { return conn != 9; }              /* connection 9: a package that is not the system's */
static char rep[4096];
static int rep_status = -1, replies;
static uint32_t rep_id;
int brokersrv_reply(int fd, uint32_t reqid, int status, const void *data, uint32_t len, int passfd) {
    (void)fd; (void)passfd;
    replies++; rep_status = status; rep_id = reqid;
    snprintf(rep, sizeof rep, "%.*s", (int)len, (const char *)data);
    return 0;
}
static char evs[2048];
static int ev_conn = -1, nevs;
int brokersrv_conn_event(int conn, const char *kind, const char *data, size_t len) {
    ev_conn = conn; nevs++;
    size_t l = strlen(evs);
    snprintf(evs + l, sizeof evs - l, "%d %s %.*s|", conn, kind, (int)len, data);
    return 0;
}
static char ctl[20000];
static int ctl_n, ctl_fds, ctl_fd0 = -1;
int vc_app_request(const char *json, int *fds, int nfds) {
    ctl_n++; ctl_fds = nfds;
    snprintf(ctl, sizeof ctl, "%s", json);
    if (ctl_fd0 >= 0) close(ctl_fd0);
    ctl_fd0 = nfds > 0 ? fds[0] : -1;                                    /* the files are lord-vault's now */
    for (int i = 1; i < nfds; i++) close(fds[i]);
    return 0;
}
/* several vaults: which one it went to; the app of connection 1 has a channel to number 2 only */
static unsigned ctl_of;
int vc_app_request_of(unsigned no, const char *json, int *fds, int nfds) { ctl_of = no; return vc_app_request(json, fds, nfds); }
int brokervaults_has(int conn, unsigned no, unsigned *tag) { if (conn != 1 || no != 2) return 0; *tag = 88; return 1; }
static struct { int conn; uint32_t reqid; char acct[72], user[128], label[128], secret[128]; int answer; } put[4];
static int nput, put_fail;
int brokerkr_put(int conn, int fd, uint32_t reqid, const char *acct, const char *user, const char *label, const char *secret, int answer) {
    (void)fd;
    if (nput < 4) {
        put[nput].conn = conn; put[nput].reqid = reqid; put[nput].answer = answer;
        snprintf(put[nput].acct, 72, "%s", acct); snprintf(put[nput].user, 128, "%s", user); snprintf(put[nput].label, 128, "%s", label); snprintf(put[nput].secret, 128, "%s", secret);
        nput++;
    }
    return put_fail ? -1 : 0;                                            /* (the keyring answers later: nothing replied here) */
}
static char re_acct[72], re_user[128], re_to[72], re_to_user[128];
static int nre;
int brokerkr_reauth(int conn, int fd, uint32_t reqid, const char *acct, const char *user, const char *to, const char *to_user, const char *to_label) {
    (void)conn; (void)fd; (void)reqid; (void)to_label;
    nre++;
    snprintf(re_acct, sizeof re_acct, "%s", acct); snprintf(re_user, sizeof re_user, "%s", user);
    snprintf(re_to, sizeof re_to, "%s", to ? to : ""); snprintf(re_to_user, sizeof re_to_user, "%s", to_user ? to_user : "");
    return 0;
}
static char auth[4][200];
static int nauth;
int brokermail_auth(int conn, int fd, const char *acct, const char *pass, size_t pass_n) {
    (void)conn; (void)fd;
    if (nauth < 4) snprintf(auth[nauth++], sizeof auth[0], "%s=%.*s", acct, (int)pass_n, pass);
    return 0;
}
int secstrength_as(int owner, int handle, int *score, int *bits, int *common) {
    if (!secfield_is(owner, handle) || secfield_chars_as(owner, handle) <= 0) return -1;
    *score = 3; *bits = 61; *common = 0;
    return 0;
}

/* the one paste the person gave an app (brokersrv_paste_take): granted here by name, used up when taken */
static char paste_for[48];
static int paste_takes;
int brokersrv_paste_take(const char *app) { paste_takes++; if (!app || strcmp(app, paste_for)) return 0; paste_for[0] = 0; return 1; }
static void person_pastes(const char *app) { snprintf(paste_for, sizeof paste_for, "%s", app); }

static double clock_ms = 1000;
static double now(void) { return clock_ms; }
static const char *clip = "pegado";
static const char *paste(void) { return clip; }
static int shell_evs;
static void shell_event(int handle, const char *what, size_t chars) { (void)handle; (void)what; (void)chars; shell_evs++; }
static const SecFieldHost host = { shell_event, now, paste, brokersecret_event };
static int usable_now = 1;
static int usable(void) { return usable_now; }

/* a request of the app on connection `conn` (process pid), as its broker message: parts joined by NULs */
enum { PW = 5001, MAIL = 5002, OTHER = 5003 };
static uint32_t next_req = 1;
static int call_fds(int conn, const char *app, int pid, unsigned tag, int *fds, int nfds, int n, ...) {
    char p[8192];
    size_t o = 0;
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) { const char *s = va_arg(ap, const char *); size_t l = strlen(s); memcpy(p + o, s, l); o += l; if (i + 1 < n) p[o++] = 0; }
    va_end(ap);
    p[o] = 0;
    rep[0] = 0; rep_status = -1;
    brokersecret_handle(conn, 3, next_req++, app, pid, tag, p, (uint32_t)o, fds, nfds);
    return rep_status;
}
#define PWC(n, ...) call_fds(1, "passwords", PW, 77, NULL, 0, n, __VA_ARGS__)
#define MLC(n, ...) call_fds(2, "mail", MAIL, 0, NULL, 0, n, __VA_ARGS__)
static int num(void) { int v = -1; sscanf(rep, "%d", &v); return v; }
static void tap(int code) { secfield_key(code, 1); secfield_key(code, 0); }
static char hs[4][16];
static const char *H(int i, int h) { snprintf(hs[i], sizeof hs[i], "%d", h); return hs[i]; }
static char sp[160];
static const char *SPEC(const char *fmt, int a, int b, int c) { snprintf(sp, sizeof sp, fmt, a, b, c); return sp; }
/* a field of Passwords' with the keys, and what is typed into it */
static int field(const int *keys, int n) {
    PWC(1, "add");
    int h = num();
    PWC(2, "focus", H(0, h));
    for (int i = 0; i < n; i++) tap(keys[i]);
    return h;
}
static const int ABC[] = { KEY_A, KEY_B, KEY_C }, AB1[] = { KEY_A, KEY_B, KEY_1 }, QUOTE[] = { KEY_A, KEY_APOSTROPHE, KEY_B }, SPACED[] = { KEY_A, KEY_B, KEY_SPACE, KEY_C, KEY_SPACE, KEY_1 };

int main(void) {
    secfield_init(&host);
    brokersecret_set_usable(usable);

    /* ---- who: a system app, never another package ---- */
    wl_pid = PW;
    CHECK(call_fds(9, "game", OTHER, 0, NULL, 0, 1, "add") == BST_DENIED && secfield_count() == 0);
    CHECK(call_fds(9, "passwords", OTHER, 77, NULL, 0, 5, "use", "vault.unlock", "", "5", "{}") == BST_DENIED);
    CHECK(call_fds(1, "passwords", 0, 77, NULL, 0, 1, "add") == BST_DENIED && call_fds(-1, "passwords", PW, 77, NULL, 0, 1, "add") == BST_DENIED);
    CHECK(PWC(1, "open") == BST_ERROR && PWC(1, "take") == BST_ERROR && PWC(1, "") == BST_ERROR && secfield_count() == 0);     /* no prompt's field, nothing that reads */
    CHECK(PWC(1, "usable") == BST_OK && num() == 1);
    usable_now = 0;
    CHECK(PWC(1, "usable") == BST_OK && num() == 0);
    usable_now = 1;

    /* ---- its own fields: a handle, the keys, a count ---- */
    CHECK(PWC(1, "add") == BST_OK && num() > 0);
    int a = num();
    CHECK(secfield_owner(a) == PW && secfield_active() == 0);
    CHECK(PWC(2, "focus", H(0, a)) == BST_OK && num() == 1 && secfield_active() == a);
    evs[0] = 0; nevs = 0; shell_evs = 0;
    tap(KEY_A); tap(KEY_B);
    CHECK(nevs == 2 && ev_conn == 1 && shell_evs == 0 && strstr(evs, "1 secret {\"h\":") && strstr(evs, "\"what\":\"change\",\"chars\":2,\"caps\":0}"));
    CHECK(!strstr(evs, "ab"));                                          /* a word and a count: never the text */
    CHECK(PWC(2, "chars", H(0, a)) == BST_OK && num() == 2);
    /* paste: only the one paste the person just gave this app, and only once */
    CHECK(PWC(2, "paste", H(0, a)) == BST_OK && num() == 0 && secfield_chars_as(PW, a) == 2);      /* no gesture: the app can't pull the clipboard in by itself */
    person_pastes("mail");
    CHECK(PWC(2, "paste", H(0, a)) == BST_OK && num() == 0 && secfield_chars_as(PW, a) == 2);      /* another app's paste is not this one's */
    CHECK(!strcmp(paste_for, "mail"));                                                           /* …and is still that app's */
    person_pastes("passwords");
    CHECK(PWC(2, "paste", H(0, a)) == BST_OK && num() == 1 && secfield_chars_as(PW, a) == 8);      /* the person pasted into its window: added */
    CHECK(PWC(2, "paste", H(0, a)) == BST_OK && num() == 0 && secfield_chars_as(PW, a) == 8);      /* used up: a second paste is refused */
    person_pastes("passwords");
    CHECK(PWC(2, "paste", "424242") == BST_OK && num() == 0 && !paste_for[0]);                   /* spent on a handle that is no field */
    CHECK(PWC(2, "paste", H(0, a)) == BST_OK && num() == 0 && secfield_chars_as(PW, a) == 8);
    person_pastes("passwords");
    clip = NULL;                                        /* nothing to paste, or not now (an agent connected and a secret on the clipboard) */
    CHECK(PWC(2, "paste", H(0, a)) == BST_OK && num() == 0 && secfield_chars_as(PW, a) == 8 && !paste_for[0]);
    clip = "pegado";
    CHECK(PWC(3, "check", H(0, a), "hex64") == BST_OK && num() == 0 && PWC(3, "check", H(0, a), "nope") == BST_OK && num() == 0);
    CHECK(PWC(3, "check", H(0, a), "strength") == BST_OK && !strcmp(rep, "3 61 0") && secfield_chars_as(PW, a) == 8);        /* numbers; nothing consumed */
    CHECK(PWC(1, "caps") == BST_OK && num() == 0);
    /* a second app's field, and the shell's: nobody's but their owner's */
    MLC(1, "add");
    int m = num();
    int s = secfield_add();
    CHECK(m > 0 && s > 0 && secfield_owner(m) == MAIL);
    CHECK(PWC(2, "focus", H(0, m)) == BST_OK && num() == 0 && secfield_active() == a);
    CHECK(PWC(2, "focus", H(0, s)) == BST_OK && num() == 0 && PWC(2, "close", H(0, m)) == BST_OK && num() == 0 && secfield_is(MAIL, m));
    CHECK(PWC(2, "chars", H(0, m)) == BST_OK && num() == 0 && PWC(3, "same", H(0, a), H(1, m)) == BST_OK && num() == 0);
    person_pastes("passwords");
    CHECK(PWC(2, "paste", H(0, s)) == BST_OK && num() == 0 && secfield_chars(s) == 0);
    CHECK(PWC(2, "focus", "x") == BST_ERROR && PWC(2, "focus", "-1") == BST_ERROR && PWC(2, "focus", "99999999999") == BST_ERROR);
    /* at most SECFIELD_APP_MAX for one app */
    { int last = 1; for (int i = 0; i < SECFIELD_APP_MAX + 2; i++) { PWC(1, "add"); last = num(); } CHECK(last == 0 && secfield_count_of(PW) == SECFIELD_APP_MAX); }

    /* ---- the keys follow the app's window ---- */
    CHECK(secfield_active() == a);
    wl_pid = MAIL; brokersecret_wl_focus(MAIL);                        /* another app's window has the keyboard now */
    CHECK(secfield_active() == 0 && secfield_chars_as(PW, a) == 8);     /* the keys are taken back; the field keeps what it holds */
    CHECK(secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0);  /* and typing is that window's */
    CHECK(MLC(2, "focus", H(0, m)) == BST_OK && secfield_active() == m);
    wl_pid = 0; brokersecret_wl_focus(0);                               /* the shell has the keyboard (a search, a sheet) */
    CHECK(secfield_active() == 0);
    CHECK(PWC(2, "focus", H(0, a)) == BST_OK && num() == 1 && secfield_active() == 0);     /* asked for while it has no window in front: not yet */
    wl_pid = PW; brokersecret_wl_focus(PW);
    CHECK(secfield_active() == a);                                     /* its window is back: the field it asked for has the keys */
    secfield_focus(s);                                                  /* the shell's own field: the app's hook leaves it alone */
    wl_pid = MAIL; brokersecret_wl_focus(MAIL);
    CHECK(secfield_active() == m);
    secfield_focus(s);
    brokersecret_wl_focus(0);
    CHECK(secfield_active() == s);
    secfield_focus(0);
    CHECK(PWC(2, "focus", "0") == BST_OK && num() == 1);
    wl_pid = PW; brokersecret_wl_focus(PW);
    CHECK(secfield_active() == 0);                                     /* it gave the keys back itself: nothing to restore */
    /* Escape closes the field: nothing is restored to a handle that is gone */
    PWC(2, "focus", H(0, a));
    evs[0] = 0;
    tap(KEY_ESC);
    CHECK(strstr(evs, "\"what\":\"cancel\"") && !secfield_is(PW, a));
    brokersecret_wl_focus(PW);
    CHECK(secfield_active() == 0);

    /* ---- an AI agent's input ---- */
    for (int i = 0; i < SECFIELD_APP_MAX; i++) PWC(1, "add");
    brokersecret_conn_closed(1, PW);                                    /* (start clean) */
    CHECK(secfield_count_of(PW) == 0 && secfield_is(MAIL, m));
    int f1 = field(ABC, 3);
    agent = 1;
    CHECK(PWC(1, "add") == BST_ERROR && !strcmp(rep, "hands.refused") && secfield_count_of(PW) == 1);
    CHECK(PWC(2, "focus", "0") == BST_OK && secfield_active() == 0);    /* giving the keyboard back is never refused */
    CHECK(PWC(2, "focus", H(0, f1)) == BST_ERROR && !strcmp(rep, "hands.refused") && secfield_active() == 0);
    person_pastes("passwords");
    { int takes = paste_takes; CHECK(PWC(2, "paste", H(0, f1)) == BST_ERROR && !strcmp(rep, "hands.refused") && secfield_chars_as(PW, f1) == 3 && paste_takes == takes); }
    paste_for[0] = 0;
    brokersecret_wl_focus(PW);                                          /* nor does a window an agent raised get the keys */
    CHECK(secfield_active() == 0);
    ctl_n = 0;
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "5", "{\"method\":\"password\"}") == BST_ERROR && !strcmp(rep, "hands.refused"));
    CHECK(ctl_n == 0 && !secfield_is(PW, f1) && secfield_test_bytes() == 0);        /* refused, and the field named is spent */
    CHECK(PWC(2, "close", "1") == BST_OK);                              /* closing is never refused */
    agent = 0;

    /* ---- use: the closed table ---- */
    /* Passwords: unlock with the password */
    f1 = field(QUOTE, 3);                                               /* a"b */
    ctl_n = 0;
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "41", "{\"method\":\"password\"}") == BST_OK && !strcmp(rep, "1"));
    CHECK(ctl_n == 1 && !strcmp(ctl, "{\"op\":\"app-req\",\"tag\":77,\"rid\":41,\"req\":\"{\\\"op\\\":\\\"unlock\\\",\\\"method\\\":\\\"password\\\",\\\"password\\\":\\\"a\\\\\\\"b\\\"}\"}"));
    CHECK(!secfield_is(PW, f1) && secfield_count_of(PW) == 0 && secfield_test_bytes() == 0 && secfield_active() == 0);
    /* a new vault: the password, its repeat (compared here, not sent) and the plain members */
    f1 = field(ABC, 3);
    int f2 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.create", SPEC("password=%d,repeat=%d", f1, f2, 0), "42", "{\"method\":\"passkey\",\"newkey\":true}") == BST_OK && !strcmp(rep, "1"));
    CHECK(ctl_n == 2 && strstr(ctl, "\\\"op\\\":\\\"create\\\",\\\"method\\\":\\\"passkey\\\",\\\"newkey\\\":true,\\\"password\\\":\\\"abc\\\"}") && !strstr(ctl, "repeat") && secfield_count_of(PW) == 0);
    f1 = field(ABC, 3);
    f2 = field(AB1, 3);
    CHECK(PWC(5, "use", "vault.create", SPEC("password=%d,repeat=%d", f1, f2, 0), "43", "{\"method\":\"password\"}") == BST_OK && !strcmp(rep, "mismatch"));
    CHECK(ctl_n == 2 && secfield_count_of(PW) == 0);                    /* the repeat differs: nothing sent, both spent */
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.create", SPEC("password=%d", f1, 0, 0), "44", "{\"method\":\"password\"}") == BST_OK && !strcmp(rep, "mismatch") && ctl_n == 2);    /* a password that is typed twice needs its repeat */
    /* changing it: the old one, the new one, the repeat */
    f1 = field(AB1, 3);
    f2 = field(ABC, 3);
    int f3 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.password-change", SPEC("old=%d,password=%d,repeat=%d", f1, f2, f3), "45", "{}") == BST_OK && !strcmp(rep, "1"));
    CHECK(ctl_n == 3 && strstr(ctl, "\\\"op\\\":\\\"password-change\\\",\\\"old\\\":\\\"ab1\\\",\\\"password\\\":\\\"abc\\\"}") && secfield_count_of(PW) == 0);
    /* import: the fixed member, and the files go to lord-vault */
    f1 = field(ABC, 3);
    { int fds[2] = { open("/dev/null", O_RDONLY | O_CLOEXEC), open("/dev/null", O_RDONLY | O_CLOEXEC) };
      CHECK(call_fds(1, "passwords", PW, 77, fds, 2, 5, "use", "vault.import-vault", SPEC("password=%d", f1, 0, 0), "46", "{}") == BST_OK);
      CHECK(ctl_n == 4 && ctl_fds == 2 && strstr(ctl, "\\\"password\\\":\\\"abc\\\",\\\"recovery\\\":\\\"\\\"}") && fds[0] == -1 && fds[1] == -1); }
    /* a verb takes no more files than it names: the rest are closed here */
    f1 = field(ABC, 3);
    { int fds[2] = { open("/dev/null", O_RDONLY | O_CLOEXEC), open("/dev/null", O_RDONLY | O_CLOEXEC) };
      int second = fds[1];
      CHECK(call_fds(1, "passwords", PW, 77, fds, 2, 5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "47", "{\"method\":\"passkey\"}") == BST_OK && ctl_fds == 1);
      CHECK(fds[0] == -1 && fds[1] == -1 && fcntl(second, F_GETFD) == -1); }

    /* ---- use: what is refused ---- */
    int before = ctl_n;
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.nothing", SPEC("password=%d", f1, 0, 0), "50", "{}") == BST_DENIED && secfield_is(PW, f1));           /* not in the table */
    CHECK(PWC(5, "use", "mail.auth", SPEC("password=%d", f1, 0, 0), "0", "{\"acct\":\"a\",\"user\":\"u\"}") == BST_DENIED && secfield_is(PW, f1) && nput == 0);   /* another app's verb */
    CHECK(MLC(5, "use", "vault.unlock", SPEC("password=%d", m, 0, 0), "50", "{\"method\":\"password\"}") == BST_DENIED && secfield_is(MAIL, m));
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50", "{\"method\":\"password\",\"extra\":\"x\"}") == BST_ERROR && !secfield_is(PW, f1));    /* a member the verb does not have: refused, the field spent */
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50", "{\"method\":\"password\",\"password\":\"mine\"}") == BST_ERROR);       /* a field's member is never a plain one */
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50", "{\"method\":\"Pass Word\"}") == BST_ERROR);                     /* not a word */
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50", "{\"method\":true}") == BST_ERROR && secfield_count_of(PW) == 0);
    /* another owner's handle: refused; its own field named beside it is spent, the other owner's is untouched */
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.create", SPEC("password=%d,repeat=%d", f1, m, 0), "50", "{\"method\":\"password\"}") == BST_ERROR && !secfield_is(PW, f1) && secfield_is(MAIL, m));
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", s, 0, 0), "50", "{\"method\":\"password\"}") == BST_ERROR && secfield_is(0, s));    /* nor the shell's */
    CHECK(PWC(5, "use", "vault.unlock", "password=424242", "50", "{\"method\":\"password\"}") == BST_ERROR);                                  /* nor a number that is no field */
    /* a handle given twice, a name twice, a name that is not the verb's, a handle that is not one */
    f1 = field(ABC, 3);
    CHECK(PWC(5, "use", "vault.create", SPEC("password=%d,repeat=%d", f1, f1, 0), "50", "{\"method\":\"password\"}") == BST_ERROR);
    CHECK(PWC(5, "use", "vault.create", SPEC("password=%d,password=%d", f1, f1, 0), "50", "{\"method\":\"password\"}") == BST_ERROR);
    CHECK(PWC(5, "use", "vault.unlock", SPEC("old=%d", f1, 0, 0), "50", "{\"method\":\"password\"}") == BST_ERROR);
    CHECK(PWC(5, "use", "vault.unlock", "password=0", "50", "{\"method\":\"password\"}") == BST_ERROR && PWC(5, "use", "vault.unlock", "password=1x", "50", "{}") == BST_ERROR);
    CHECK(secfield_is(PW, f1));                                          /* (a field list that names nothing right spends nothing) */
    /* nothing typed; no request id; no vault channel; a missing part; plain members too long */
    CHECK(PWC(5, "use", "vault.unlock", "", "50", "{\"method\":\"password\"}") == BST_ERROR);
    PWC(1, "add");
    int e = num();
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", e, 0, 0), "50", "{\"method\":\"password\"}") == BST_ERROR && !secfield_is(PW, e));
    CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "0", "{\"method\":\"password\"}") == BST_DENIED && !secfield_is(PW, f1));
    f1 = field(ABC, 3);
    CHECK(call_fds(1, "passwords", PW, 0, NULL, 0, 5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50", "{\"method\":\"password\"}") == BST_DENIED);
    f1 = field(ABC, 3);
    CHECK(PWC(4, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50") == BST_ERROR && PWC(2, "use", "vault.unlock") == BST_ERROR);
    { static char big[SUA_ARGS_MAX + 64]; int o = snprintf(big, sizeof big, "{\"method\":\"password\",\"v\":\""); memset(big + o, 'a', SUA_ARGS_MAX); snprintf(big + o + SUA_ARGS_MAX, 8, "\"}");
      f1 = field(ABC, 3);
      CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", f1, 0, 0), "50", big) == BST_ERROR); }
    { char lab[400]; int o = snprintf(lab, sizeof lab, "{\"method\":\"password\",\"label\":\""); memset(lab + o, 'x', 129); snprintf(lab + o + 129, 8, "\"}");
      f1 = field(ABC, 3); f2 = field(ABC, 3);
      CHECK(PWC(5, "use", "vault.slot-add", SPEC("password=%d,repeat=%d", f1, f2, 0), "50", lab) == BST_ERROR); }
    CHECK(ctl_n == before);                                             /* nothing of all that reached lord-vault */
    /* another vault of the person's: the request says which, and it goes there with that channel's number; one it wasn't given, no */
    { static const char *const no[] = { "51@3", "51@", "51@x", "51@0", "51@-2", "51@2x", NULL };
      for (int i = 0; no[i]; i++) {
          int h = field(ABC, 3);
          CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", h, 0, 0), no[i], "{\"method\":\"password\"}") == BST_DENIED && ctl_n == before && !secfield_is(PW, h));
      }
      int h = field(ABC, 3);
      CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", h, 0, 0), "51@2", "{\"method\":\"password\"}") == BST_OK && ctl_n == before + 1 && ctl_of == 2 && strstr(ctl, "\"tag\":88,\"rid\":51,") && !secfield_is(PW, h));
      h = field(ABC, 3);
      CHECK(PWC(5, "use", "vault.unlock", SPEC("password=%d", h, 0, 0), "52", "{\"method\":\"password\"}") == BST_OK && ctl_n == before + 2 && !ctl_of && strstr(ctl, "\"tag\":77,\"rid\":52,")); }
    /* (a request too broken to name a field spends none: those are still the app's, until it closes them or goes) */
    CHECK(secfield_count_of(PW) > 0);
    brokersecret_conn_closed(1, PW);
    CHECK(secfield_count_of(PW) == 0 && secfield_test_bytes() == 0);

    /* ---- Mail: the account's password ---- */
    wl_pid = MAIL; brokersecret_wl_focus(MAIL);
    MLC(2, "focus", H(0, m));
    for (size_t i = 0; i < sizeof SPACED / sizeof SPACED[0]; i++) tap(SPACED[i]);        /* "ab c 1": an app password shown in groups */
    nput = nauth = 0;
    CHECK(MLC(5, "use", "mail.auth", SPEC("password=%d", m, 0, 0), "0",
              "{\"acct\":\"ana-example\",\"user\":\"ana@example.org\",\"label\":\"Mail — ana\",\"strip\":\"spaces\",\"alsoAcct\":\"ana-dav\",\"alsoUser\":\"ana\"}") == -1);     /* the keyring's answer is the reply: later */
    CHECK(nput == 2 && put[0].answer == 1 && !strcmp(put[0].acct, "ana-example") && !strcmp(put[0].user, "ana@example.org") && !strcmp(put[0].label, "Mail — ana") && !strcmp(put[0].secret, "abc1"));
    CHECK(put[1].answer == 0 && put[1].reqid == 0 && !strcmp(put[1].acct, "ana-dav") && !strcmp(put[1].user, "ana") && !strcmp(put[1].secret, "abc1"));
    CHECK(nauth == 2 && !strcmp(auth[0], "ana-example=abc1") && !strcmp(auth[1], "ana-dav=abc1") && !secfield_is(MAIL, m) && secfield_test_bytes() == 0);
    MLC(1, "add"); m = num(); MLC(2, "focus", H(0, m));
    for (size_t i = 0; i < sizeof SPACED / sizeof SPACED[0]; i++) tap(SPACED[i]);
    nput = nauth = 0;
    MLC(5, "use", "mail.auth", SPEC("password=%d", m, 0, 0), "0", "{\"acct\":\"otra\",\"user\":\"u\"}");
    CHECK(nput == 1 && !strcmp(put[0].secret, "ab c 1") && nauth == 1 && !strcmp(auth[0], "otra=ab c 1"));           /* every other password as typed */
    /* the keyring can't be asked: said at once, and lord-maild has the password all the same */
    MLC(1, "add"); m = num(); MLC(2, "focus", H(0, m)); tap(KEY_A);
    nput = nauth = 0; put_fail = 1;
    CHECK(MLC(5, "use", "mail.auth", SPEC("password=%d", m, 0, 0), "0", "{\"acct\":\"otra\",\"user\":\"u\"}") == BST_ERROR && !strcmp(rep, "keyring.failed") && nauth == 1 && !secfield_is(MAIL, m));
    put_fail = 0;
    MLC(1, "add"); m = num(); MLC(2, "focus", H(0, m)); tap(KEY_A);
    nput = nauth = 0;
    CHECK(MLC(5, "use", "mail.auth", SPEC("password=%d", m, 0, 0), "0", "{\"acct\":\"Bad Id\",\"user\":\"u\"}") == BST_ERROR && nput == 0 && nauth == 0);
    MLC(1, "add"); m = num(); MLC(2, "focus", H(0, m)); tap(KEY_A);
    CHECK(MLC(5, "use", "mail.auth", SPEC("password=%d", m, 0, 0), "0", "{\"acct\":\"a\",\"user\":\"u\",\"strip\":\"all\"}") == BST_ERROR && nput == 0);
    MLC(1, "add"); m = num(); MLC(2, "focus", H(0, m)); tap(KEY_A);
    CHECK(MLC(5, "use", "mail.auth", SPEC("password=%d", m, 0, 0), "0", "{\"user\":\"u\"}") == BST_ERROR && nput == 0 && secfield_count_of(MAIL) == 0);
    /* the kept password, to lord-maild: no field at all */
    CHECK(MLC(5, "use", "mail.reauth", "", "0", "{\"acct\":\"ana-example\",\"user\":\"ana@example.org\"}") == -1 && nre == 1 && !strcmp(re_acct, "ana-example") && !re_to[0]);
    CHECK(MLC(5, "use", "mail.reauth", "", "0", "{\"acct\":\"ana-example\",\"user\":\"ana\",\"toAcct\":\"ana-mail\"}") == -1 && nre == 2 && !strcmp(re_to, "ana-mail") && !strcmp(re_to_user, "ana"));
    agent = 1;              /* an agent's input: the kept password still goes to its own account, but none is kept for another */
    CHECK(MLC(5, "use", "mail.reauth", "", "0", "{\"acct\":\"ana-example\",\"user\":\"ana\"}") == -1 && nre == 3);
    CHECK(MLC(5, "use", "mail.reauth", "", "0", "{\"acct\":\"ana-example\",\"user\":\"ana\",\"toAcct\":\"otra\"}") == BST_ERROR && !strcmp(rep, "hands.refused") && nre == 3);
    agent = 0;
    CHECK(PWC(5, "use", "mail.reauth", "", "0", "{\"acct\":\"ana-example\",\"user\":\"ana\"}") == BST_DENIED && nre == 3);

    /* ---- the app goes away with fields open: all of them wiped ---- */
    wl_pid = PW; brokersecret_wl_focus(PW);
    f1 = field(ABC, 3);
    f2 = field(AB1, 3);
    CHECK(secfield_count_of(PW) == 2 && secfield_active() == f2 && secfield_test_bytes() == 6);
    nevs = 0;
    brokersecret_conn_closed(1, PW);
    CHECK(secfield_count_of(PW) == 0 && secfield_active() == 0 && secfield_test_bytes() == 0 && nevs == 0 && secfield_is(0, s));
    CHECK(secfield_key(KEY_A, 1) == 0 && secfield_key(KEY_A, 0) == 0);  /* the keyboard is everyone's again */
    brokersecret_wl_focus(PW);                                          /* and nothing is restored for a connection that is gone */
    CHECK(secfield_active() == 0);
    /* the lock: an app's fields too, and it is told */
    MLC(1, "add"); m = num();
    evs[0] = 0;
    secfield_wipe_all();
    CHECK(secfield_count() == 0 && strstr(evs, "2 secret {\"h\":") && strstr(evs, "\"what\":\"closed\"") && secfield_test_clean());

    if (ctl_fd0 >= 0) close(ctl_fd0);
    printf("brokersecret-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
