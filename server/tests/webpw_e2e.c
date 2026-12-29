/* webpw_e2e.c — the browser connector from its socket to a real lord-vault, with a made-up vault: lord-server's side
 * (src/webpw/webpw.c) runs here in one loop with the "browser", which is this same test writing in the socket. Who is calling is
 * told by the test (its own wppeer_browser): the real check is in tests/webpw_who.c and in the VM's run.
 *   webpw-e2e [kdbx]     over an .lvault, or over a .kdbx (needs a folder that isn't in memory: LORD_TEST_TMP or /var/tmp) */
#include "../src/webpw/webpw.h"
#include "../src/webpw/wpgate.h"
#include "../src/webpw/wppeer.h"
#include "../src/webpw/wpwire.h"
#include "../src/vault/vclient.h"
#include "../src/vault/vplace.h"
#include "../src/vault/vwire.h"
#include "../src/fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static int n, bad;
#define OK(what, c) do { n++; if (!(c)) { bad++; printf("✗ %s (line %d)\n", what, __LINE__); } } while (0)

static const char *who = "Firefox";         /* what the check of the process says */
const char *wppeer_browser(int sock, const char **why) { (void)sock; *why = "the test said so"; return who; }

static int is_agent;
static int agent(void) { return is_agent; }
static int was_agent;
static int lately(void) { return is_agent || was_agent; }
static int has_pressed, nagent;
static int pressed(void) { return has_pressed; }
static char ev[1024], clip[256];
static int nsheet, nopen, clip_s;
static void event(const char *j) { if (strstr(j, "\"ev\":\"sheet\"")) nsheet++; else if (strstr(j, "\"ev\":\"agent\",\"browser\":\"Firefox\"}")) nagent++; else { nopen++; snprintf(ev, sizeof ev, "%s", j); } }
static void copy(const char *t, size_t l, int s) { snprintf(clip, sizeof clip, "%.*s", (int)l, t); clip_s = s; }

static double skew;                         /* the test's own hurry */
static double now(void) { struct timespec t; __extension__ extern int __real_clock_gettime(clockid_t, struct timespec *); __real_clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int __real_clock_gettime(clockid_t c, struct timespec *t);
int __wrap_clock_gettime(clockid_t c, struct timespec *t) { int r = __real_clock_gettime(c, t); if (c == CLOCK_MONOTONIC) t->tv_sec += (time_t)skew; return r; }

/* a public suffix list, invented but for its first lines: whether this machine has it or not */
static int list_fd = -1;
int __real_open(const char *p, int fl, ...);
int __wrap_open(const char *p, int fl, ...) {
    va_list v;
    va_start(v, fl);
    int mode = fl & (O_CREAT | O_TMPFILE) ? va_arg(v, int) : 0;
    va_end(v);
    if (strcmp(p, "/usr/share/publicsuffix/public_suffix_list.dat")) return __real_open(p, fl, mode);
    list_fd = memfd_create("list", MFD_CLOEXEC);
    FILE *f = list_fd >= 0 ? fdopen(dup(list_fd), "w") : NULL;
    if (!f) return -1;
    fputs("// ===BEGIN ICANN DOMAINS===\ncom\nnet\norg\ntest\n", f);
    for (int i = 0; i < 1200; i++) fprintf(f, "x%d.test\n", i);
    fputs("// ===END ICANN DOMAINS===\n", f);
    fclose(f);
    return list_fd;
}
int __real_fstat(int fd, struct stat *st);
int __wrap_fstat(int fd, struct stat *st) { int r = __real_fstat(fd, st); if (!r && fd == list_fd) { st->st_uid = 0; st->st_mode &= (mode_t)~S_IWOTH; list_fd = -1; } return r; }

/* one turn of lord-server's loop */
static void turn(void) {
    struct pollfd p[WEBPW_FDS];
    int k = webpw_pollfds(p, WEBPW_FDS), ms = webpw_timeout_ms();
    poll(p, (nfds_t)k, ms < 0 || ms > 5 ? 5 : ms);
    webpw_dispatch(p, k);
    uint32_t id;
    size_t len;
    char *r;
    while ((r = vc_take_private(&id, &len))) { webpw_reply(id, r, len); explicit_bzero(r, len); free(r); }
}
static void run(double s) { for (double t = now(); now() - t < s;) turn(); }

/* ---- the browser ---- */
static char A[WP_ANSWER + 1];
static int dial(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/" WP_SOCK, getenv("XDG_RUNTIME_DIR"));
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); return -1; }
    return s;
}
/* sends; the connection, for hear() */
static int ask(const char *f, ...) {
    char b[8192];
    va_list v;
    va_start(v, f);
    int l = vsnprintf(b, sizeof b, f, v);
    va_end(v);
    int s = dial();
    for (int i = 0; i < 400; i++) { turn(); ssize_t r = recv(s, A, sizeof A - 1, MSG_DONTWAIT); if (r == 0) { close(s); return -1; } if (r > 0) break; }
    if (send(s, b, (size_t)l, MSG_NOSIGNAL) < 0) { close(s); return -1; }
    return s;
}
/* the answer, in A; "" when none came in that time or it was closed without one */
static const char *hear(int s, double secs) {
    A[0] = 0;
    if (s < 0) return A;
    for (double t = now(); now() - t < secs;) {
        turn();
        ssize_t r = recv(s, A, sizeof A - 1, MSG_DONTWAIT);
        if (r < 0) continue;
        A[r] = 0;
        break;
    }
    close(s);
    return A;
}
#define SAY(...) hear(ask(__VA_ARGS__), 20)
static int is(const char *what) { return strstr(A, what) != NULL; }
static int sheet_is(const char *what) { return strstr(webpw_sheet(), what) != NULL; }
static unsigned sheet_n(void) { const char *p = strstr(webpw_sheet(), "\"n\":"); return p ? (unsigned)atoi(p + 4) : 0; }
static void grab(const char *j, const char *key, char *out, size_t cap) {
    char k[40];
    snprintf(k, sizeof k, "\"%s\":\"", key);
    const char *p = strstr(j, k);
    out[0] = 0;
    if (p) { p += strlen(k); snprintf(out, cap, "%.*s", (int)strcspn(p, "\""), p); }
}
static int wait_sheet(void) { for (double t = now(); now() - t < 20 && !webpw_sheet()[0];) turn(); return webpw_sheet()[0] != 0; }
static const char *Cat = "";                 /* the category the next answer says */
static int answer(const char *what, const char *id, const char *rev, int always) { run(0.55); return webpw_answer(sheet_n(), what, id, rev, always, Cat); }

/* ---- the person, in Passwords ---- */
static int app = -1;
static char L[1 << 20];
static const char *own(const char *f, ...) {
    static uint32_t id;
    static const VwAlloc al = { malloc, realloc, free };
    static char b[1 << 17];
    VMsg m;
    va_list v;
    va_start(v, f);
    vsnprintf(b, sizeof b, f, v);
    va_end(v);
    snprintf(L, sizeof L, "no answer");
    if (vw_send(app, VW_REQ, ++id, b, strlen(b), NULL, 0)) return L;
    while (!vw_recv(app, &m, &al)) {
        int mine = m.kind == VW_REP && m.id == id;
        if (mine) snprintf(L, sizeof L, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    return L;
}
static int fine(const char *r) { return strstr(r, "\"ok\":true") != NULL; }
#define PW "una clave inventada larga"
static int open_vault(void) { return fine(own("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}")); }
static void item(const char *title, const char *user, const char *pw, const char *url, const char *more, char id[40]) {
    own("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%s\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"%s\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"%s\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"%s\"}%s]}}", title, user, pw, url, more);
    if (id) grab(L, "id", id, 40);
    if (!fine(L)) { printf("  %.300s\n", L); OK("an item", 0); }
}

static int open_fds(void) { int k = 0; for (int i = 0; i < 1024; i++) k += fcntl(i, F_GETFD) >= 0; return k; }
static int vault_pid(void) {
    char p[80], t[32] = "";
    snprintf(p, sizeof p, "/proc/self/task/%d/children", (int)getpid());
    int f = __real_open(p, O_RDONLY | O_CLOEXEC);
    ssize_t r = f >= 0 ? read(f, t, sizeof t - 1) : -1;
    if (f >= 0) close(f);
    return r > 0 ? atoi(t) : -1;
}

/* the browser is allowed: its key */
static int pair(char key[70]) {
    char p[40], c[8];
    SAY("{\"v\":2,\"op\":\"pair\"}");
    grab(A, "pair", p, sizeof p);
    if (!p[0] || !sheet_is("\"kind\":\"pair\"")) { printf("  %s\n", A); return -1; }
    grab(webpw_sheet(), "code", c, sizeof c);
    if (is(c)) return -2;
    SAY("{\"v\":2,\"op\":\"code\",\"pair\":\"%s\",\"code\":\"%s\"}", p, c);
    grab(A, "key", key, 70);
    return strlen(key) == 64 && !webpw_sheet()[0] ? 0 : -3;
}

#define SITE "https://www.example.com"
#define KO "\"v\":2,\"key\":\"%s\",\"origin\":\"" SITE "\""
#define SECRET "canario-uno"

/* ---- the category of a new account (docs/PASSWORDS-BROWSER.md "The category") ---- */

/* saved from the page with that category: where it is, as Passwords lists it. All the browser hears is that it was saved */
static const char *saved_in(const char *key, const char *user, const char *cat, const char *meanwhile) {
    static char got[80];
    skew += 700;                                                    /* (the questions of ten minutes) */
    int s = ask("{" KO ",\"op\":\"save\",\"user\":\"%s\",\"password\":\"canario-cat\"}", key, user);
    if (!wait_sheet()) return "no question";
    if (meanwhile) own("%s", meanwhile);
    Cat = cat;
    int r = answer("save", "", "", 0);
    Cat = "";
    if (r) return "not taken";
    hear(s, 30);
    if (strcmp(A, "{\"saved\":true}")) return "another answer";
    own("{\"op\":\"list\"}");
    char u[80];
    snprintf(u, sizeof u, "\"sub\":\"%s\"", user);
    char *at = strstr(L, u), *c = NULL;
    if (!at) return "not there";
    *at = 0;
    for (char *q = L; (q = strstr(q, "\"cat\":\"")); q++) c = q;
    snprintf(got, sizeof got, "%.*s", c ? (int)strcspn(c + 7, "\"") : 0, c ? c + 7 : "");
    return got;
}

#define CATS(more) "{\"op\":\"set-cats\",\"cats\":[" more "]}"
#define TIENDAS "{\"id\":\"utiendas\",\"name\":\"Tiendas\",\"icon\":\"card\",\"color\":\"#ff375f\",\"parent\":\"internet\",\"template\":\"internet\"}"
#define CASA "{\"id\":\"ucasa\",\"name\":\"Casa\",\"icon\":\"folder\",\"color\":\"#30d158\"}"

static void categories(const char *key) {
    char ref[4200], line[4200];
    own(CATS(TIENDAS "," CASA));
    skew += 700;
    int s = ask("{" KO ",\"op\":\"save\",\"user\":\"cat0@example.com\",\"password\":\"canario-cat\"}", key);
    OK("LordOS's question has the person's own categories, and how each one looks", wait_sheet() && sheet_is("\"cats\":[{\"id\":\"utiendas\",\"name\":\"Tiendas\",\"icon\":\"card\",\"color\":\"#ff375f\",\"parent\":\"internet\"}")
        && sheet_is("{\"id\":\"ucasa\",\"name\":\"Casa\""));
    OK("(no)", !answer("cancel", "", "", 0) && !strcmp(hear(s, 20), "{\"error\":\"cancelled\"}"));
    OK("without choosing: internet", !strcmp(saved_in(key, "cat1@example.com", "", NULL), "internet"));
    OK("a built-in one", !strcmp(saved_in(key, "cat2@example.com", "finance", NULL), "finance"));
    OK("one of the person's", !strcmp(saved_in(key, "cat3@example.com", "utiendas", NULL), "utiendas"));
    OK("one the vault doesn't have: internet", !strcmp(saved_in(key, "cat4@example.com", "uotra", NULL), "internet"));
    OK("deleted while the question was there: internet", !strcmp(saved_in(key, "cat5@example.com", "ucasa", CATS(TIENDAS)), "internet"));
    /* what the browser sees of each: the same, wherever they went */
    ref[0] = 0;
    int ok = 1;
    for (int i = 1; i <= 5; i++) {
        char id[40], want[80];
        SAY("{" KO ",\"op\":\"logins\"}", key);
        if (is("cat\"") || is("utiendas") || is("finance") || is("Tiendas")) ok = 0;
        snprintf(want, sizeof want, "\"user\":\"cat%d@example.com\"", i);
        char *u = strstr(A, want), *from = u;
        if (!u) { ok = 0; continue; }
        while (from > A && *from != '{') from--;
        grab(from, "id", id, sizeof id);
        snprintf(line, sizeof line, "%.*s", (int)strcspn(from, "}"), from);
        char *q = strstr(line, id);
        if (q) memset(q, '-', strlen(id));
        if ((q = strstr(line, "cat")) && q[3]) q[3] = 'N';
        if (!ref[0]) snprintf(ref, sizeof ref, "%s", line);
        if (strcmp(ref, line)) { ok = 0; printf("  %s\n  %s\n", ref, line); }
        if (strcmp(SAY("{" KO ",\"op\":\"check\",\"user\":\"cat%d@example.com\",\"password\":\"canario-cat\"}", key, i), "{\"status\":\"same\"}")) { ok = 0; printf("  %s\n", A); }
    }
    OK("the browser hears the same of all of them, and never of a category", ok);
    skew += 700;
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"cat3@example.com\",\"password\":\"canario-otra\",\"cat\":\"finance\"}", key);
    int asked = 0;
    for (double t = now(); now() - t < 3 && !asked; ) { turn(); asked = webpw_sheet()[0] != 0; }
    if (asked) answer("cancel", "", "", 0);
    hear(s, 5);
    OK("a browser that names one: not a question of the list", !asked && is("bad-request"));
    char rev[40], id[40];
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"cat3@example.com\",\"password\":\"canario-otra\"}", key);
    OK("one that is there: its category is in LordOS's question", wait_sheet() && sheet_is("\"cat\":\"utiendas\"") && sheet_is("\"status\":\"changed\""));
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    const char *m = strstr(webpw_sheet(), "\"matches\"");
    grab(m ? m : "", "id", id, sizeof id);
    Cat = "finance";
    OK("updated", !answer("save", id, rev, 0) && !strcmp(hear(s, 30), "{\"saved\":true}"));
    Cat = "";
    own("{\"op\":\"get\",\"id\":\"%s\"}", id);
    OK("and it stays where it was, whatever the answer says", strstr(L, "\"cat\":\"utiendas\"") != NULL);
    /* a vault from somebody else: too many, and names made to look like something else */
    static char many[1 << 16];
    size_t n = (size_t)snprintf(many, sizeof many, "{\"op\":\"set-cats\",\"cats\":[{\"id\":\"a b\",\"name\":\"canario-id\"},7,{\"name\":\"canario-sin\"},{\"id\":\"mailkeys\",\"name\":\"canario-sys\"},{\"id\":\"internet\",\"name\":\"canario-int\"}"
        ",{\"id\":\"uraro\",\"name\":\"Uno\\nDos\\u202e\\u200bTres\\u0085\\\"},{\",\"icon\":\"card\",\"color\":\"#111111\"},{\"id\":\"ularga\",\"name\":\"");
    for (int i = 0; i < 3000; i++) many[n++] = 'x';
    n += (size_t)snprintf(many + n, sizeof many - n, "\"}");
    for (int i = 0; i < 300; i++) n += (size_t)snprintf(many + n, sizeof many - n, ",{\"id\":\"um%d\",\"name\":\"M%d\"}", i, i);
    snprintf(many + n, sizeof many - n, "]}");
    int set = fine(own("%s", many));
    skew += 700;
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"cat6@example.com\",\"password\":\"canario-cat\"}", key);
    int k = 0;
    if (wait_sheet()) for (const char *q = strstr(webpw_sheet(), "\"cats\""); q && (q = strstr(q, "{\"id\"")); q++) k++;
    OK("too many: 200, and the question comes all the same", set && k == 200);
    OK("only what is an id of the person's own", !sheet_is("canario-id") && !sheet_is("canario-sin") && !sheet_is("canario-sys") && !sheet_is("canario-int"));
    OK("a name on one line, that turns nothing round and isn't long", !sheet_is("\\n") && !sheet_is("\xe2\x80\xae") && !sheet_is("\xe2\x80\x8b") && !sheet_is("\xc2\x85") && !sheet_is("\\u") && sheet_is("Uno Dos") && sheet_is("Tres")
        && sheet_is("xxxxxxxxxx") && strlen(strstr(webpw_sheet(), "xxxxxxxxxx")) && strcspn(strstr(webpw_sheet(), "xxxxxxxxxx"), "\"") < 200);
    OK("(no)", !answer("cancel", "", "", 0) && !strcmp(hear(s, 20), "{\"error\":\"cancelled\"}"));
    OK("one past the ones that were shown is one of the vault's too", !strcmp(saved_in(key, "cat7@example.com", "um299", NULL), "um299"));
    own(CATS(TIENDAS));
    static const char *const odd[] = { "mailkeys", "safe", "UTIENDAS", "../ucasa", "ucasa\",\"id\":\"0", "utiendas ",
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" };
    ok = 1;
    for (int i = 0; i < (int)(sizeof odd / sizeof *odd); i++) {
        char u[40];
        snprintf(u, sizeof u, "odd%d@example.com", i);
        const char *in = saved_in(key, u, odd[i], NULL);
        if (strcmp(in, "internet")) { ok = 0; printf("  %s: %s\n", odd[i], in); }
    }
    OK("the system's, or what isn't an id at all: internet", ok);
    own(CATS(""));
    char bid[24];
    own("{\"op\":\"web-list\"}");
    grab(L, "id", bid, sizeof bid);
    own("{\"op\":\"web-set\",\"id\":\"%s\",\"off\":false}", bid);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    int kdbx = argc > 1 && !strcmp(argv[1], "kdbx");
    /* seed DIR: a home folder with this vault, its password PW, and a browser linked to it, for tests/webpw_hands_e2e.py */
    int seed = argc > 2 && !strcmp(argv[1], "seed");
    const char *tmp = getenv("LORD_TEST_TMP");
    char home[300], c[1200], key[70], k2[70], id1[40], id2[40], id3[40], got[40], rev[40];
    snprintf(home, sizeof home, "%s/webpw-e2e-XXXXXX", tmp ? tmp : "/var/tmp");
    if (seed) snprintf(home, sizeof home, "%s", argv[2]);
    else if (!mkdtemp(home)) return 1;
    snprintf(c, sizeof c, "%s/run", home);
    mkdir(c, 0700);
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", c, 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    fsops_init(home, "ana");
    static const WebpwHooks h = { agent, lately, pressed, event, copy };
    if (!vc_available()) { printf("webpw-e2e: skipped: needs build/lord-vault\n"); return 77; }
    OK("the socket", !webpw_start(&h));
    snprintf(c, sizeof c, "%s/" WP_SOCK, getenv("XDG_RUNTIME_DIR"));
    struct stat st;
    OK("only for its owner", !stat(c, &st) && S_ISSOCK(st.st_mode) && (st.st_mode & 0777) == 0600);

    /* no vault */
    SAY("{\"v\":2,\"op\":\"hello\"}");
    OK("no vault yet", is("{\"state\":\"none\"}"));
    SAY("{\"v\":2,\"op\":\"pair\"}");
    OK("nothing to pair with", is("\"error\":\"none\"") && !webpw_sheet()[0]);
    app = vc_attach_app(NULL);
    if (kdbx) {
        const char *why = NULL;
        unsigned to = vplace_suggested("Boveda", "v.kdbx", &why, c, sizeof c);
        OK("a place", to && fine(own("{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"T\"}", to)));
    }
    OK("a vault", fine(own("{\"op\":\"create\",\"method\":\"password\",\"password\":\"" PW "\",\"targetMs\":60}")));
    if (!fine(L)) printf("  %s\n", L);
    item("Tienda de ejemplo", "ana@example.com", SECRET, SITE "/ingresar", ",{\"k\":\"c1\",\"t\":\"totp\",\"v\":\"GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ\"}", id1);
    item("Tienda, trabajo", "ana.trabajo@example.com", "canario-dos", SITE, "", id2);
    item("Banco", "ana", "canario-tres", "https://banco.example.net", "", id3);

    /* pairing */
    SAY("{\"v\":2,\"op\":\"hello\"}");
    OK("open, and this browser isn't allowed", is("{\"state\":\"pair\"}"));
    SAY("{\"v\":2,\"op\":\"logins\",\"key\":\"%064d\",\"origin\":\"" SITE "\"}", 0);
    OK("a made-up key", is("\"error\":\"pair\""));
    int ns = nsheet;
    int r = pair(key);
    if (r) printf("  pair: %d %s\n", r, A);
    OK("paired with the six digits, which only LordOS shows", !r && nsheet == ns + 2);
    if (seed) {
        printf("{\"key\":\"%s\",\"id\":\"%s\",\"password\":\"" PW "\",\"user\":\"ana@example.com\",\"secret\":\"" SECRET "\"}\n", key, id1);
        return bad != 0;
    }
    OK("a second one", !pair(k2) && strcmp(key, k2));
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("ready", is("{\"state\":\"ready\"}"));
    SAY("{\"v\":2,\"op\":\"pair\"}");
    grab(A, "pair", got, sizeof got);
    for (int i = 0; i < 3; i++) { SAY("{\"v\":2,\"op\":\"code\",\"pair\":\"%s\",\"code\":\"%s\"}", got, sheet_is("000000") ? "000001" : "000000"); OK("a wrong code", is(i < 2 ? "wrong-code" : "cancelled")); }
    OK("three wrong codes close it", !webpw_sheet()[0]);

    /* the first time on a site */
    SAY("{" KO ",\"op\":\"site\"}", key);
    OK("it isn't told if there is a login", is("\"state\":\"ask\"") && !is("login") && !is("ana"));
    SAY("{" KO ",\"op\":\"logins\"}", key);
    OK("nor which", is("{\"state\":\"ask\"}"));
    SAY("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"ana@example.com\",\"host\":\"www.example.com\",\"what\":\"login\"}", key, id1);
    OK("nothing is filled before the yes, even knowing its number", is("\"error\":\"ask\""));
    SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana@example.com\",\"host\":\"www.example.com\"}", key, id1);
    OK("nor copied", is("\"error\":\"ask\"") && !clip[0]);
    int s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key);
    OK("LordOS's question", wait_sheet() && sheet_is("\"kind\":\"pick\"") && sheet_is("ana@example.com") && sheet_is("ana.trabajo@example.com") && sheet_is("\"origin\":\"" SITE "\"") && sheet_is("\"browser\":\"Firefox\""));
    char own1[40], own2[40];                /* the items' own numbers, that only Passwords has */
    OK("their own numbers aren't given", !sheet_is(id1) && !sheet_is(id2));
    memcpy(own1, id1, 40); memcpy(own2, id2, 40);
    snprintf(id1, sizeof id1, "%s", tok(webpw_sheet(), "ana@example.com"));
    snprintf(id2, sizeof id2, "%s", tok(webpw_sheet(), "ana.trabajo@example.com"));
    OK("not another site's login, nor a password", !sheet_is("Banco") && !sheet_is("canario"));
    OK("a press this soon doesn't count", webpw_answer(sheet_n(), "pick", id1, "", 0, "") == -1);
    is_agent = 1;
    OK("nor an agent's", answer("pick", id1, "", 0) == -1 && answer("cancel", "", "", 0) == -1);
    is_agent = 0;
    OK("nor one for another question", webpw_answer(sheet_n() + 1, "pick", id1, "", 0, "") == -1 && webpw_answer(sheet_n(), "pick", "x", "", 0, "") == -1 && webpw_answer(sheet_n(), "save", "", "", 0, "") == -1);
    SAY("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k2);
    OK("one question at a time", is("\"error\":\"busy\""));
    OK("yes", !answer("pick", id1, "", 0) && !webpw_sheet()[0]);
    hear(s, 20);
    OK("that login and no other", is("ana@example.com") && !is("trabajo") && !is("canario"));
    SAY("{" KO ",\"op\":\"logins\"}", key);
    OK("now it is told that one", is("\"state\":\"allowed\"") && is(id1) && !is(id2));
    SAY("{" KO ",\"op\":\"logins\"}", k2);
    OK("the other browser isn't", is("{\"state\":\"ask\"}"));
    SAY("{\"v\":2,\"op\":\"logins\",\"key\":\"%s\",\"origin\":\"https://banco.example.net\"}", key);
    OK("nor this one on another site", is("{\"state\":\"ask\"}"));
#define CRED(op, u, p) "{" KO ",\"op\":\"" op "\",\"user\":\"" u "\",\"password\":\"" p "\"}", key
#define FILL(k, i, u, h, w) SAY("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"%s\",\"host\":\"%s\",\"what\":\"%s\"}", k, i, u, h, w)
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("filled", !strcmp(A, "{\"user\":\"ana@example.com\",\"password\":\"" SECRET "\"}"));
    FILL(key, id1, "ana@example.com", "www.example.com", "code");
    OK("its code", strspn(strstr(A, "code") ? A + 9 : "", "0123456789") == 6 && is("\",\"left\":"));
    FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login");
    OK("the other login needs its own yes", is("\"error\":\"ask\""));
    FILL(key, id1, "otra@example.com", "www.example.com", "login");
    OK("not what the browser showed", is("\"error\":\"mismatch\""));
    FILL(k2, id1, "ana@example.com", "www.example.com", "login");
    OK("not the other browser", is("\"error\":\"ask\""));
    is_agent = 1;
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("an agent's click fills nothing, allowed or not", is("\"error\":\"refused\"") && !is(SECRET));
    static const char *const ag[] = { "pair", "unlock", "open", "lock\",\"key\":\"%s", "generate\",\"key\":\"%s" };
    for (int i = 0; i < 5; i++) { snprintf(c, sizeof c, "{\"v\":2,\"op\":\"%s\"}", ag[i]); SAY(c, key); OK("nor asks, opens or locks", is("\"error\":\"refused\"")); }
    SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana@example.com\",\"host\":\"www.example.com\"}", key, id1);
    OK("nor copies", is("\"error\":\"refused\"") && !clip[0]);
    is_agent = 0;
    was_agent = 1;                          /* the person pressed something, and the agent's click arrives after it */
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("an agent's click that arrives after a person's fills nothing", is("\"error\":\"refused\"") && !is(SECRET));
    SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana@example.com\",\"host\":\"www.example.com\"}", key, id1);
    OK("nor copies", is("\"error\":\"refused\"") && !clip[0]);
    OK("nobody pressed anything: nothing is said", !nagent);
    has_pressed = 1;
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("the person did: LordOS tells them why nothing came, each time", nagent == 2 && !strcmp(A, "{\"error\":\"refused\"}"));
    SAY(CRED("check", "ana@example.com", "x"));
    OK("not for what the browser asks by itself", nagent == 2 && is("refused"));
    was_agent = has_pressed = 0;
    SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana@example.com\",\"host\":\"www.example.com\"}", key, id1);
    OK("copied by LordOS, and the browser gets nothing", !strcmp(A, "{}") && !strcmp(clip, SECRET) && clip_s == 30);
    own("{\"op\":\"web-list\"}");
    OK("Passwords' page has it all", fine(L) && strstr(L, "\"origin\":\"" SITE "\"") && strstr(L, "\"what\":\"copy\"") && strstr(L, "\"what\":\"code\"") && !strstr(L, SECRET) && !strstr(L, key));

    /* nothing there, a site made to look alike, and plain http */
    s = ask("{\"v\":2,\"key\":\"%s\",\"op\":\"pick\",\"what\":\"login\",\"origin\":\"https://otro.example.org\"}", key);
    OK("the question comes up too with nothing there", wait_sheet() && sheet_is("\"logins\":[]") && !sheet_is("\"near\""));
    OK("closed", !answer("cancel", "", "", 0));
    OK("the browser isn't told it was empty", !strcmp(hear(s, 20), "{\"error\":\"cancelled\"}"));
    s = ask("{\"v\":2,\"key\":\"%s\",\"op\":\"pick\",\"what\":\"login\",\"origin\":\"https://www.example.com.entrar.test\"}", key);
    OK("one made to look alike is said", wait_sheet() && sheet_is("\"logins\":[]") && sheet_is("\"near\":{") && sheet_is("\"host\":\"www.example.com\""));
    OK("and has nothing to pick", answer("pick", id1, "", 0) == 0 && is("") && (hear(s, 20), is("\"error\":\"mismatch\"")));
    static const char *const badpage[] = { "http://www.example.com", "https://www.example.com/", "https://WWW.example.com", "https://ana@www.example.com", "https://www.example.com.", "https://www.example.com:443", "null", "file:///etc", "" };
    for (size_t i = 0; i < sizeof badpage / sizeof *badpage; i++) {
        SAY("{\"v\":2,\"key\":\"%s\",\"op\":\"pick\",\"what\":\"login\",\"origin\":\"%s\"}", key, badpage[i]);
        OK("not a page's address", is("\"error\":\"bad-origin\"") && !webpw_sheet()[0]);
    }

    /* what the person typed for an account not allowed yet: the browser is told the same whether it is there or not; LordOS tells them */
    static const char *const typed[] = { "ana.trabajo@example.com\",\"password\":\"canario-dos", "ana.trabajo@example.com\",\"password\":\"otra", "nadie@example.com\",\"password\":\"otra" };
    static const char *const status[] = { "\"status\":\"same\"", "\"status\":\"changed\"", "\"status\":\"new\"" };
    for (int i = 0; i < 3; i++) {
        SAY("{" KO ",\"op\":\"check\",\"user\":\"%s\"}", key, typed[i]);
        OK("the browser doesn't learn if it is there", !strcmp(A, "{\"status\":\"ask\"}"));
        s = ask("{" KO ",\"op\":\"save\",\"user\":\"%s\"}", key, typed[i]);
        OK("LordOS's question says it", wait_sheet() && sheet_is(status[i]));
        OK("nor by the answer", !answer("cancel", "", "", 0) && !strcmp(hear(s, 20), "{\"error\":\"cancelled\"}"));
        own("{\"op\":\"web-list\"}");
        char bid[24];
        grab(L, "id", bid, sizeof bid);
        own("{\"op\":\"web-set\",\"id\":\"%s\",\"off\":false}", bid);        /* (three times no would turn it off) */
    }

    skew += 700;                            /* (the questions of ten minutes) */

    /* saving */
    SAY(CRED("check", "ana@example.com", SECRET)); OK("the same", is("\"same\""));
    SAY(CRED("check", "ana@example.com", "otra")); OK("changed", is("\"changed\""));
    SAY(CRED("check", "nueva@example.com", "x")); OK("no word on one not allowed", is("\"ask\""));
    s = ask(CRED("save", "ana@example.com", "canario-nuevo"));
    OK("LordOS asks what to do with it", wait_sheet() && sheet_is("\"kind\":\"save\"") && sheet_is("\"status\":\"changed\"") && !sheet_is("canario"));
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    OK("updated", !answer("save", id1, rev, 0) && (hear(s, 30), !strcmp(A, "{\"saved\":true}")));
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("the new one is filled", is("canario-nuevo"));
    s = ask(CRED("save", "nueva@example.com", "canario-cuatro"));
    OK("a new one", wait_sheet() && sheet_is("\"status\":\"new\"") && !answer("save", "", "", 0) && (hear(s, 30), is("\"saved\":true")));
    s = ask(CRED("save", "nueva@example.com", "canario-cuatro"));
    OK("already there: nothing to save", wait_sheet() && sheet_is("\"status\":\"same\"") && answer("save", "", "", 0) == -1 && !answer("cancel", "", "", 0) && (hear(s, 20), is("cancelled")));
    s = ask(CRED("save", "ana@example.com", "canario-cinco"));
    wait_sheet();
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    own("{\"op\":\"get\",\"id\":\"%s\"}", own1);
    s = s;
    /* it changes meanwhile, in Passwords: the browser's old copy doesn't step on it */
    own("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"Tienda de ejemplo\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana@example.com\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"canario-a-mano\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"" SITE "\"}]}}", own1);
    OK("changed meanwhile: not stepped on", fine(L) && !answer("save", id1, rev, 0) && (hear(s, 30), is("\"error\":\"mismatch\"")));
    s = ask(CRED("save", "ana@example.com", "canario-seis"));
    OK("never here", wait_sheet() && !answer("never", "", "", 0) && (hear(s, 20), is("cancelled")));
    SAY("{" KO ",\"op\":\"site\"}", key);
    OK("kept", is("\"never\":true"));
    SAY(CRED("check", "ana@example.com", "canario-seis")); OK("and not offered", is("\"never\""));
    OK("and taken back in Passwords", fine(own("{\"op\":\"web-forget\",\"origin\":\"" SITE "\"}")) && (SAY("{" KO ",\"op\":\"site\"}", key), is("\"never\":false") && is("\"ask\"")));
    categories(key);
    SAY("{\"v\":2,\"op\":\"generate\",\"key\":\"%s\"}", key);
    grab(A, "password", got, sizeof got);
    OK("a new password", strlen(got) == 20);

    /* questions have a limit, whatever the browser does */
    skew += 700;
    int asked = 0, over = 0;
    for (int i = 0; i < 14; i++) {
        s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k2);
        for (int t = 0; t < 400 && !webpw_sheet()[0] && recv(s, A, sizeof A - 1, MSG_DONTWAIT | MSG_PEEK) < 0; t++) turn();
        if (webpw_sheet()[0]) asked++; else if ((hear(s, 5), is("too-many"))) { over++; continue; }
        close(s);                           /* the browser gives up: the question goes */
        run(0.05);
        OK("gone with its browser", !webpw_sheet()[0]);
    }
    OK("ten questions in ten minutes", asked == WG_PROMPTS && over == 4);
    skew += 700;

    /* three times no */
    for (int i = 0; i < 3; i++) { s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k2); wait_sheet(); OK("no", !answer("cancel", "", "", 0) && (hear(s, 20), is("cancelled"))); }
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", k2);
    OK("three in a row turn it off", is("{\"state\":\"off\"}"));
    SAY("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k2);
    OK("it can't ask", is("\"error\":\"off\"") && !webpw_sheet()[0]);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("the other one can", is("ready"));

    /* on every fill */
    own("{\"op\":\"web-list\"}");
    char b1[24], b2[24];
    grab(L, "id", b1, sizeof b1);
    const char *p2 = strstr(L, "},{\"id\":\"");
    snprintf(b2, sizeof b2, "%.16s", p2 ? p2 + 9 : "");
    skew += 700;
    OK("asked every time, by choice", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"each\":true}", b1)));
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key);
    OK("yes", wait_sheet() && sheet_is("\"each\":true") && !answer("pick", id2, "", 0) && (hear(s, 20), is(id2)));
    FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login");
    OK("once", is("canario-dos"));
    FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login");
    OK("and asked again", is("\"error\":\"ask\""));
    SAY(CRED("check", "ana.trabajo@example.com", "canario-dos"));
    OK("a yes already used up doesn't say if a password is right either", is("\"ask\"") && !is("\"same\""));
    SAY(CRED("check", "ana.trabajo@example.com", "otra"));
    OK("nor wrong", is("\"ask\"") && !is("\"changed\""));
    own("{\"op\":\"web-set\",\"id\":\"%s\",\"each\":false}", b1);

    /* another address of the same site */
#define SHOP "\"v\":2,\"key\":\"%s\",\"origin\":\"https://tienda.example.com\""
#define SFILL(w) SAY("{" SHOP ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"ana.trabajo@example.com\",\"host\":\"www.example.com\",\"what\":\"login\"}", key, id2); OK(w, is("canario-dos"))
#define SNO(w) SAY("{" SHOP ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"ana.trabajo@example.com\",\"host\":\"www.example.com\",\"what\":\"login\"}", key, id2); OK(w, is("\"error\":\"ask\"") && !is("canario"))
    s = ask("{" SHOP ",\"op\":\"pick\",\"what\":\"login\"}", key);
    OK("its other address is said", wait_sheet() && sheet_is("\"kind\":\"site\"") && !answer("pick", id2, "", 0) && (hear(s, 20), is(id2)));
    s = ask("{" SHOP ",\"op\":\"save\",\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-dos-bis\"}", key);
    wait_sheet();
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    OK("its password is changed from there", !answer("save", id2, rev, 0) && (hear(s, 30), is("\"saved\":true")));
    SFILL("used once");
    SNO("and only once: changing the password didn't make the yes a lasting one");
    s = ask("{" SHOP ",\"op\":\"save\",\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-dos\"}", key);
    wait_sheet();
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    OK("changed back", !answer("save", id2, rev, 0) && (hear(s, 30), is("\"saved\":true")));
    SNO("nor gave a new one");
    s = ask("{" SHOP ",\"op\":\"pick\",\"what\":\"login\"}", key);
    wait_sheet(); answer("pick", id2, "", 1); hear(s, 20);
    OK("always here: it is of that address too", is("\"kind\":\"exact\""));
    SAY("{" SHOP ",\"op\":\"logins\"}", key);
    grab(A, "host", got, sizeof got);
    for (int i = 0; i < 2; i++) { SAY("{" SHOP ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"ana.trabajo@example.com\",\"host\":\"%s\",\"what\":\"login\"}", key, id2, got); OK("as often as needed", is("canario-dos")); }
    own("{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"Tienda, trabajo\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana.trabajo@example.com\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"canario-dos\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"" SITE "\"}]}}", own2);
    SNO("until that address is taken off it in Passwords");
    skew += 700;

    /* refusals in a row are the person's: what a browser was allowed before doesn't wipe them */
    for (int i = 0; i < 2; i++) { s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key); wait_sheet(); answer("pick", id2, "", 0); hear(s, 20); }
    for (int i = 0; i < 3; i++) {
        s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key); wait_sheet(); answer("cancel", "", "", 0); hear(s, 20);
        FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login");
    }
    OK("turned off all the same", is("\"error\":\"off\""));
    own("{\"op\":\"web-set\",\"id\":\"%s\",\"off\":false}", b1);
    skew += 700;

    /* Remove, by a site in Passwords' page: that browser's there, and nobody else's */
    own("{\"op\":\"web-set\",\"id\":\"%s\",\"off\":false}", b2);
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key); wait_sheet(); answer("pick", id2, "", 0); hear(s, 20);
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k2); wait_sheet(); answer("pick", id2, "", 0); hear(s, 20);
    FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login"); OK("one browser has it", is("canario-dos"));
    OK("an unknown browser has nothing to remove", !fine(own("{\"op\":\"web-forget\",\"id\":\"0000000000000000\",\"origin\":\"" SITE "\"}")));
    OK("removed", fine(own("{\"op\":\"web-forget\",\"id\":\"%s\",\"origin\":\"" SITE "\"}", b1)));
    FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login"); OK("it asks again", is("\"error\":\"ask\"") && !is("canario"));
    FILL(k2, id2, "ana.trabajo@example.com", "www.example.com", "login"); OK("the other browser's stays", is("canario-dos"));
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key); wait_sheet(); answer("pick", id2, "", 0); hear(s, 20);
    skew += 700;

    /* a browser can't put the lock off */
    own("{\"op\":\"set-meta\",\"meta\":{\"autolock\":12,\"clip\":30}}");
    own("{\"op\":\"list\"}");        /* the twelve seconds start here: on a busy disk saving that took nine of them */
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key);
    wait_sheet();
    run(5);
    answer("pick", id2, "", 0); hear(s, 20);
    double t0 = now();
    run(8);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("the person's yes counts as use", is("ready"));
    for (int i = 0; now() - t0 < 17; i++) {
        switch (i % 6) {
        case 0: FILL(key, id2, "ana.trabajo@example.com", "www.example.com", "login"); break;
        case 1: SAY(CRED("check", "ana.trabajo@example.com", "canario-dos")); break;
        case 2: SAY("{" KO ",\"op\":\"logins\"}", key); break;
        case 3: SAY("{\"v\":2,\"op\":\"generate\",\"key\":\"%s\"}", key); break;
        case 4: SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana.trabajo@example.com\",\"host\":\"www.example.com\"}", key, id2); break;
        default: own("{\"op\":\"web-list\"}"); own("{\"op\":\"list\",\"quiet\":true}"); OK("a quiet list", fine(L) || strstr(L, "locked")); own("{\"op\":\"report\",\"quiet\":true}");
        }
        run(0.2);
    }
    SAY("{\"v\":2,\"op\":\"hello\"}");
    OK("asking all the time doesn't: it locks on time", is("locked"));
    open_vault();
    own("{\"op\":\"set-meta\",\"meta\":{\"autolock\":300,\"clip\":30}}");
    skew += 700;

    /* a lord-vault that doesn't answer: what is asked of it has an end, and the connections named to it are closed */
    int vp = vault_pid(), fds0 = open_fds();
    OK("stopped", vp > 1 && !kill(vp, SIGSTOP));
    for (int i = 0; i < 40; i++) { close(ask("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"x\",\"host\":\"x\",\"what\":\"login\"}", key, id2)); run(0.02); }
    OK("sixteen at most, of those that left too", vc_private_pending() == 16);
    int more = 0;
    for (int i = 0; i < 70; i++) { int d = dup(0); if (vc_request_own("{\"op\":\"web-hello\"}", 18, &d, 1) > 0) more++; }
    OK("the rest of lord-server has its own room", more == 48);
    OK("and no connection is left open", open_fds() == fds0);
    kill(vp, SIGCONT);
    run(2);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("and all is well when it answers", is("ready") && vc_private_pending() == 0);

    /* locking */
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key);
    wait_sheet(); answer("pick", id1, "", 0); hear(s, 20);
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("allowed", is("canario-a-mano"));
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key);
    OK("a question on the screen", wait_sheet());
    SAY("{\"v\":2,\"op\":\"lock\",\"key\":\"%s\"}", key);
    OK("locked by the browser", !strcmp(A, "{}"));
    hear(s, 5);
    OK("and the question closed with it", !webpw_sheet()[0] && is("\"error\":\"locked\""));
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("nothing while locked", is("\"error\":\"locked\""));
    SAY("{\"v\":2,\"op\":\"unlock\",\"password\":\"" PW "\"}");
    OK("a browser can't give the vault's password", is("\"error\":\"bad-request\""));
    s = ask("{\"v\":2,\"op\":\"unlock\",\"origin\":\"" SITE "\"}");
    run(0.5);
    OK("LordOS's own window is asked for", nopen > 0 && strstr(ev, "\"ev\":\"open\"") && strstr(ev, "\"browser\":\"Firefox\"") && strstr(ev, SITE));
    OK("open again", open_vault());
    OK("the browser knows", !strcmp(hear(s, 5), "{\"state\":\"open\"}"));
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("it asks again after a lock", is("\"error\":\"ask\""));

    /* a new password for the vault, and removing a browser */
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key);
    wait_sheet(); answer("pick", id1, "", 0); hear(s, 20);
    OK("removed", fine(own("{\"op\":\"web-remove\",\"id\":\"%s\"}", b1)));
    FILL(key, id1, "ana@example.com", "www.example.com", "login");
    OK("its key is worth nothing", is("\"error\":\"pair\""));
    OK("turned on again", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"off\":false}", b2)) && (SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", k2), is("ready")));

    /* what only lord-server may ask isn't for the app's channel nor for JavaScript */
    static const char *const priv[] = { "web-pair", "web-logins", "web-offer", "web-allow", "web-fill", "web-copy", "web-lock", "web-check", "web-look", "web-save", "web-never", "web-refused", "web-make", "web-hello", "web-site" };
    for (size_t i = 0; i < sizeof priv / sizeof *priv; i++) { own("{\"op\":\"%s\",\"key\":\"%s\",\"origin\":\"" SITE "\",\"id\":\"%s\",\"user\":\"ana@example.com\",\"host\":\"www.example.com\"}", priv[i], k2, own1); OK("not from an app", strstr(L, "\"error\":\"unknown-op\"")); }

    /* a hostile peer */
    who = NULL;
    s = dial();
    run(0.05);
    OK("not a browser: closed with no word", recv(s, A, sizeof A, MSG_DONTWAIT) == 0);
    close(s);
    who = "Firefox";
    SAY("not json"); OK("nonsense", is("bad-request"));
    SAY("{\"v\":3,\"op\":\"hello\"}"); OK("another version", is("\"error\":\"version\""));
    SAY("{\"v\":2,\"op\":\"hello\",\"vault\":\"otra\"}"); OK("another vault, some day", is("\"error\":\"no-vault\""));
    int many[20], open = 0;
    for (int i = 0; i < 20; i++) { many[i] = dial(); run(0.01); }        /* (its queue is short: a turn for each) */
    run(0.2);
    for (int i = 0; i < 20; i++) if (recv(many[i], A, sizeof A, MSG_DONTWAIT) > 0) open++;
    OK("so many at once", open == WEBPW_PEERS);
    skew += 11;
    run(0.05);
    SAY("{\"v\":2,\"op\":\"hello\"}");
    OK("the silent ones are put out", is("state"));
    for (int i = 0; i < 20; i++) close(many[i]);
    s = ask("{\"v\":2,\"op\":\"hello\"}");
    send(s, "{\"v\":2,\"op\":\"open\"}", 18, MSG_NOSIGNAL);
    int no = nopen;
    hear(s, 5);
    OK("one question a connection", nopen == no);
    skew += 700;
    int locks = 0;
    for (int i = 0; i < 8; i++) { SAY("{\"v\":2,\"op\":\"lock\",\"key\":\"%s\"}", k2); if (is("too-many")) break; locks++; open_vault(); }
    OK("so many locks", locks == WG_LOCKS);
    int opens = 0;
    for (int i = 0; i < 20; i++) { SAY("{\"v\":2,\"op\":\"open\"}"); opens += !strcmp(A, "{}"); }
    OK("so many windows", opens == WG_OPENS);
    int copies = 0;
    s = ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k2);
    wait_sheet(); answer("pick", id2, "", 0); hear(s, 20);
    for (int i = 0; i < 20; i++) { SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana.trabajo@example.com\",\"host\":\"www.example.com\"}", k2, id2); copies += !strcmp(A, "{}"); }
    OK("so many copies", copies == WG_COPIES);
    int fills = 0;
    for (int i = 0; i < 40; i++) { FILL(k2, id2, "ana.trabajo@example.com", "www.example.com", "login"); fills += is("canario-dos"); }
    OK("so many fills and copies in a minute", fills + copies == 30 && is("too-many"));

    /* a new password for the vault leaves every browser out of a .kdbx; its file has nothing readable */
    if (kdbx) {
        OK("another password", fine(own("{\"op\":\"prepare\",\"what\":\"prove\"}")) && fine(own("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}")) && fine(own("{\"op\":\"password-change\",\"old\":\"" PW "\",\"password\":\"otra clave inventada\"}")));
        if (!fine(L)) printf("  %s\n", L);
        SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", k2);
        OK("every browser asks to be allowed again", is("{\"state\":\"pair\"}"));
    }
    snprintf(c, sizeof c, "grep -r -a -l -e canario -e %s -e %s '%s' | grep -v '\\.kdbx$' | grep .", key, k2, home);
    OK("nothing readable was written", system(c) != 0);
    snprintf(c, sizeof c, "find '%s' -delete", home);
    if (system(c)) { /* left */ }
    printf("webpw-e2e (%s): %d checks, %d failed\n", kdbx ? ".kdbx" : ".lvault", n, bad);
    return bad != 0;
}
#endif
