/* webpw_vaults_e2e.c — a browser and several vaults (docs/PASSWORDS-BROWSER.md "Several vaults"), from its socket to the real lord-vaults,
 * with made-up .kdbx ones: only what the person ticked is asked, only while it is open, its name is never told to the browser, and each has
 * its own yeses, its own lock and its own clock.
 *   webpw-vaults-e2e         the real ones
 *   build/webpw-evil/…       the second vault's process is tests/webpw_evil.c: what it can do with a wrong, late, second, long or
 *                            unasked answer, and with one that lies */
#define WEBPW_LIB
#include "webpw_e2e.c"
#include "../src/vault/vlist.h"

static int chan[8];                         /* Passwords' channel to each */
static unsigned tag[8];
#define AT(k) (app = chan[k])
static int join_vault(int k, unsigned no) { chan[k] = vc_attach_app_of(no, &tag[k]); return chan[k] >= 0; }
static int made(int k, const char *title, const char *rel) {
    const char *why = NULL;
    char j[9000], path[400];
    int no = k ? vplace_new(title, vlist_color_for(k), "briefcase") : 0;
    if (no < 0 || !join_vault(k, (unsigned)no)) return -1;
    snprintf(path, sizeof path, "%s/%s", getenv("HOME"), rel);
    unsigned to = k ? vplace_candidate(path, 0, &why, j, sizeof j) : vplace_suggested("Boveda", "v.kdbx", &why, j, sizeof j);
    AT(k);
    int ok = to && fine(own("{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"%s\"}", to, title)) && fine(own("{\"op\":\"create\",\"method\":\"password\",\"password\":\"" PW "\",\"targetMs\":60}"));
    if (!ok) printf("  %s: %s %.200s\n", title, why ? why : "", L);
    if (ok && !k) vplace_set(0, title, vlist_color_for(0), "person", 1);
    return ok ? no : -1;
}
/* one of the list whose lord-vault does harm: it comes in by the requests of a real one, made here. Its number */
static int bad_vault(const char *file, char who) {
    char path[400], j[9000], q[3][200], id[33];
    const char *why = NULL;
    int sv[2], no = vplace_new("Trabajo", vlist_color_for(1), "briefcase"), ok = no > 0;
    snprintf(path, sizeof path, "%s/Work/%s", getenv("HOME"), file);
    FILE *f = fopen(path, "w");
    if (f) { fprintf(f, "\x03\xd9\xa2\x9a\x67\xfb\x4b\xb5%180s", ""); fclose(f); }
    memset(id, who, 32);
    id[32] = 0;
    unsigned to = vplace_candidate(path, 1, &why, j, sizeof j);
    if (!to || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) || vplace_serve_of((unsigned)no, sv[0])) return -1;
    snprintf(q[0], sizeof q[0], "{\"op\":\"who\",\"vault\":\"%s\",\"in\":true,\"root\":\"%s\"}", id, id);
    snprintf(q[1], sizeof q[1], "{\"op\":\"check\",\"to\":%u}", to);
    snprintf(q[2], sizeof q[2], "{\"op\":\"use\",\"to\":%u,\"kind\":\"kdbx\",\"before\":\"old\",\"vault\":\"%s\"}", to, id);
    for (int i = 0; ok && i < 3; i++) {
        VMsg m;
        if (vw_send(sv[1], VW_REQ, (uint32_t)i + 1, q[i], strlen(q[i]), NULL, 0) || vw_recv(sv[1], &m, &vw_malloc)) { ok = 0; break; }
        ok = m.json && !strncmp(m.json, "{\"ok\":true", 10);
        if (!ok) printf("  %s: %.200s\n", q[i], m.json ? m.json : "");
        vw_msg_free(&m, &vw_malloc);
    }
    close(sv[1]);
    run(0.3);
    return ok && !vplace_is_fresh((unsigned)no) ? no : -1;
}
/* what a vault is ticked by (vault/vlist.h) */
static const char *mark_of(unsigned no) {
    static char m[VLIST_MAX][33];
    unsigned n[VLIST_MAX];
    int all = vplace_marks(n, m, VLIST_MAX);
    for (int i = 0; i < all; i++) if (n[i] == no) return m[i];
    return "";
}
/* the person's tick, as Passwords does it: in the first vault's list, and in that vault */
static int tick(int k, unsigned no, const char *br) {
    AT(0);
    int ok = fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"with\":[\"%s\"]}", br, mark_of(no)));
    AT(k);
    return ok && fine(own("{\"op\":\"web-link\",\"id\":\"%s\",\"name\":\"Firefox\"}", br));
}
static void word(const char *w) { char p[400]; snprintf(p, sizeof p, "%s/evil", getenv("HOME")); FILE *f = fopen(p, "w"); if (f) { fputs(w, f); fclose(f); } }
static char key[70], b1[24];
#define PICK() ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", key)
#define FILL_(t, u) SAY("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"%s\",\"host\":\"www.example.com\",\"what\":\"login\"}", key, t, u)
#define LOGINS() SAY("{" KO ",\"op\":\"logins\"}", key)
static void lift(void) { skew += 700; }     /* (the limits of ten minutes) */
static void wait_locked(unsigned no) { for (double t = now(); now() - t < 10 && vc_vault_open(no);) turn(); }

static int safes, jobs;
static void safe_hook(const char *j, size_t l) { (void)j; (void)l; safes++; }
static int job_hook(const char *j, size_t l, int *f, int nf) { (void)j; (void)l; (void)f; (void)nf; jobs++; return 0; }

static void evil(unsigned no) {
    static const char *const how[] = { "lie", "wrong", "unasked", "twice", "locked", "never", "long", "rows", "events", "late", "die" };
    char t1[40] = "";
    char p[400], *seen = L;
    int s = PICK();
    /* open, and nobody ticked it. It would say that it is */
    snprintf(p, sizeof p, "%s/evil.saw", getenv("HOME"));
    OK("only the first is asked", wait_sheet() && !sheet_is("malo") && access(p, F_OK));
    answer("cancel", "", "", 0); hear(s, 20);
    SAY("{" KO ",\"op\":\"check\",\"user\":\"ana@example.com\",\"password\":\"tecleada\"}", key);
    OK("what is typed doesn't get to it", access(p, F_OK));
    AT(0);
    OK("a number isn't a tick", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"with\":[%u,\"%u\"]}", b1, no, no)) && strstr(own("{\"op\":\"web-list\"}"), "\"with\":[]"));
    OK("the person ticks it", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"with\":[\"%s\"]}", b1, mark_of(no))));
    s = PICK();
    vc_set_safe_hook(safe_hook);
    vc_set_job_hook(job_hook);
    OK("evil: open", vc_vault_open(no) != 0);
    word("lie");
    /* the first vault's own login is allowed */
    if (wait_sheet()) snprintf(t1, sizeof t1, "%s", tok(webpw_sheet(), "ana@example.com"));
    OK("the question names each vault as lord-server's list has it, whatever that one says",
       sheet_is("\"vault\":0,") || sheet_is("\"vault\":0}"));
    OK("not another browser's name, number or vaults", sheet_is("\"browser\":\"Firefox\"") && !sheet_is("LordOS") && !sheet_is("\"n\":1,"));
    const char *m = strstr(webpw_sheet(), "\"user\":\"malo\"");
    char want[24];
    snprintf(want, sizeof want, "\"vault\":%u", no);
    OK("what it offers is said to be its own", m && strstr(m, want) && !sheet_is("\\u202e") && !sheet_is("\xe2\x80\xae") && !sheet_is("\\n"));
    OK("allowed", !answer("pick", t1, "", 0) && (hear(s, 20), is("ana@example.com")));
    lift();
    for (size_t i = 0; i < sizeof how / sizeof *how; i++) {
        for (double t = now(); now() - t < 10 && !vc_vault_open(no);) turn();
        word(how[i]);
        double t = now();
        LOGINS();
        if (now() - t > 8) printf("  %s: %.1f s\n", how[i], now() - t);
        OK(how[i], is("\"state\":\"allowed\"") && is(t1) && !is("malo") && now() - t < 8);
        if (!is(t1)) printf("  %s: %.300s\n", how[i], A);
        if (!vc_vault_open(no)) { /* (it ended) */
            FILL_(t1, "ana@example.com");
            OK("and the first goes on", is(SECRET));
            continue;
        }
        SAY("{\"v\":2,\"key\":\"%s\",\"op\":\"site\",\"origin\":\"https://nuevo.example.org\"}", key);
        OK("a site nobody said yes to isn't allowed", is("\"ask\""));
        SAY("{\"v\":2,\"key\":\"%s\",\"op\":\"check\",\"origin\":\"https://nuevo.example.org\",\"user\":\"u\",\"password\":\"p\"}", key);
        OK("nor known", is("\"ask\""));
        s = ask("{" KO ",\"op\":\"save\",\"user\":\"nadie@example.com\",\"password\":\"p\"}", key);
        OK("the question comes up all the same", wait_sheet() && strlen(webpw_sheet()) < 200000);
        if (!strcmp(how[i], "rows")) { int k = 0; for (const char *p = webpw_sheet(); (p = strstr(p, "\"user\":\"malo\"")); p++) k++; OK("a hundred of its at most", k == 100); }
        OK("closed", !answer("cancel", "", "", 0) || !webpw_sheet()[0]);
        hear(s, 10);
        own("{\"op\":\"web-set\",\"id\":\"%s\",\"off\":false}", b1);
        lift();
    }
    run(6);                                 /* the late ones come now */
    OK("nothing is left waiting", vc_private_pending() == 0);
    OK("nor got to the safes or to Mail", !safes && !jobs);
    char *q = vc_poll();
    OK("nor to the interface", !q || !strstr(q, "crash"));
    vc_poll_free(q);
    FILE *f = fopen(p, "r");
    size_t l = f ? fread(seen, 1, sizeof L - 1, f) : 0;
    if (f) fclose(f);
    seen[l] = 0;
    OK("it was never given the browser's key", l > 100 && !strstr(seen, key) && !strstr(seen, "\"key\""));
    /* the person says yes to one of its own: that much is its to give, and only while it is open */
    char tm[40];
#define COPY_() SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"malo\",\"host\":\"www.example.com\"}", key, tm)
    if (!vc_vault_open(no)) { word("lie"); OK("opened again", join_vault(1, no)); }
    for (double t = now(); now() - t < 10 && !vc_vault_open(no);) turn();
    lift();
    s = PICK();
    OK("its row", wait_sheet() && sheet_is("\"user\":\"malo\""));
    snprintf(tm, sizeof tm, "%s", tok(webpw_sheet(), "malo"));
    OK("yes to it", !answer("pick", tm, "", 0) && (hear(s, 20), is("malo") && !is("vault")));
    COPY_();
    OK("its own password", !strcmp(A, "{}") && !strcmp(clip, "del-malo"));
    /* a login: the browser's own connection is lent to it for that one answer */
#define FILLM() FILL_(tm, "malo")
    word("lie"); FILLM();
    OK("it gives what it says", !strcmp(A, "{\"user\":\"malo\",\"password\":\"del-malo\"}"));
    word("fill-twice"); FILLM();
    OK("the browser's side reads one answer", is("del-malo") && !is("segunda"));
    word("fill-raw"); FILLM();
    OK("and it isn't looked at here: the extension does (host.js)", is("no es JSON"));
    char sh[400], wr[400];
    snprintf(sh, sizeof sh, "%s/evil.shut", getenv("HOME")); snprintf(wr, sizeof wr, "%s/evil.wrote", getenv("HOME"));
    static const char *const err[] = { "pair", "off", "locked", "none" };
    for (int i = 0; i < 4; i++) {
        char w[20];
        snprintf(w, sizeof w, "fill-e-%s", err[i]);
        word(w); FILLM();
        OK("a wrong reason is all it can say there", is(err[i]));
        SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
        OK("and it changes nothing: linked, on and open", !strcmp(A, "{\"state\":\"ready\"}"));
    }
    word("fill-kept");                      /* the browser's end stays open all along: what stops it is lord-server */
#define HOLD(secs) do { got = 0; for (double t = now(), e = 0; now() - t < secs && (!e || now() - e < 0.5);) { if (!e && (!access(sh, F_OK) || !access(wr, F_OK))) e = now(); turn(); ssize_t r = recv(s, A, sizeof A - 1, MSG_DONTWAIT); if (r > 0) { got++; A[r] = 0; } } } while (0)
#define ASKM() ask("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"malo\",\"host\":\"www.example.com\",\"what\":\"login\"}", key, tm)
    int got;
    s = ASKM(); HOLD(15);
    if (got || access(sh, F_OK)) printf("  %d %d %.200s\n", got, access(sh, F_OK), A);
    OK("it can't keep it for later", !got && !access(sh, F_OK) && access(wr, F_OK));
    close(s);
    unlink(sh);
    word("fill-late"); FILLM();
    OK("nor write once it was locked", !strcmp(A, "{\"error\":\"ask\"}"));
    run(2);
    OK("not even afterwards", !access(sh, F_OK) && access(wr, F_OK));
    for (double t = now(); now() - t < 10 && !vc_vault_open(no);) turn();
    word("lie");
    s = PICK(); wait_sheet(); snprintf(tm, sizeof tm, "%s", tok(webpw_sheet(), "malo")); answer("pick", tm, "", 0); hear(s, 20);
    COPY_();
    OK("asked again, it goes on", !strcmp(A, "{}"));
    static const char *const after[] = { "wrong", "unasked", "locked" };
    for (int i = 0; i < 3; i++) {
        clip[0] = 0;
        word(after[i]);
        COPY_();
        OK(after[i], is("\"error\"") && !clip[0]);
    }
    /* it was locked: the yes isn't for this opening of it, and nothing is even asked */
    for (double t = now(); now() - t < 10 && !vc_vault_open(no);) turn();
    word("lie");
    COPY_();
    OK("a yes ends when it locks", !strcmp(A, "{\"error\":\"ask\"}") && !clip[0]);
    /* taken off the list with its answer on the way */
    s = PICK();
    wait_sheet(); snprintf(tm, sizeof tm, "%s", tok(webpw_sheet(), "malo")); answer("pick", tm, "", 0); hear(s, 20);
    COPY_();
    OK("again", !strcmp(A, "{}"));
    clip[0] = 0;
    word("late");
    s = ask("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"malo\",\"host\":\"www.example.com\"}", key, tm);
    run(0.6);
    OK("out of the list", !vc_vault_remove(no, 1));
    hear(s, 20);
    OK("its answer comes to nothing", is("\"error\"") && !clip[0]);
    run(6);
    OK("not later either", !clip[0] && vc_private_pending() == 0);
    lift();
    /* the same with the browser's connection in its hands. It is another vault now, that the person ticks */
    word("lie");
    int n2 = bad_vault("Malo2.kdbx", '2');
    OK("another", n2 > 0 && (unsigned)n2 != no && join_vault(1, (unsigned)n2));
    for (double t = now(); now() - t < 10 && !vc_vault_open((unsigned)n2);) turn();
    AT(0);
    OK("ticked", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"with\":[\"%s\"]}", b1, mark_of((unsigned)n2))));
    s = PICK(); wait_sheet(); snprintf(tm, sizeof tm, "%s", tok(webpw_sheet(), "malo")); answer("pick", tm, "", 0); hear(s, 20);
    word("fill-hold"); unlink(sh);
    s = ASKM(); run(0.6);
    OK("taken off the list with the connection", !vc_vault_remove((unsigned)n2, 1));
    for (double t = now(); now() - t < 10 && recv(s, A, 1, MSG_DONTWAIT | MSG_PEEK) < 0;) turn();
    snprintf(sh + strlen(sh) - 4, 5, "go");         /* now it writes */
    close(open(sh, O_CREAT | O_WRONLY | O_CLOEXEC, 0600));
    snprintf(sh + strlen(sh) - 2, 5, "shut");
    HOLD(15);
    if (got != 1 || access(sh, F_OK)) printf("  %d answers, %.100s, %s\n", got, A, access(wr, F_OK) ? "not written" : "wrote");
    OK("the browser gets the refusal and nothing else", got == 1 && !strcmp(A, "{\"error\":\"ask\"}") && !access(sh, F_OK) && access(wr, F_OK));
    close(s);
}
int main(int argc, char **argv) {
    (void)argc; (void)vault_pid; (void)open_fds;
    setvbuf(stdout, NULL, _IOLBF, 0);
    int bad_one = strstr(argv[0], "evil") != NULL;
    const char *tmp = getenv("LORD_TEST_TMP");
    char home[300], c[1200], t1[40], t2[40], t3[40], id2[40], rev[40];
    snprintf(home, sizeof home, "%s/webpw-vaults-XXXXXX", tmp ? tmp : "/var/tmp");
    if (!mkdtemp(home)) return 1;
    snprintf(c, sizeof c, "%s/run", home);
    mkdir(c, 0700);
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", c, 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    fsops_init(home, "ana");
    snprintf(c, sizeof c, "%s/Work", home);
    mkdir(c, 0700);
    static const WebpwHooks h = { agent, lately, pressed, event, copy };
    if (!vc_available()) { printf("webpw-vaults-e2e: skipped: needs build/lord-vault\n"); return 77; }
    OK("the socket", !webpw_start(&h));
    OK("the first vault", !made(0, "Personal", ""));
    item("Tienda de ejemplo", "ana@example.com", SECRET, SITE "/ingresar", "", NULL);
    OK("linked", !pair(key));
    own("{\"op\":\"web-list\"}");
    grab(L, "id", b1, sizeof b1);
    OK("with one vault, the question says nothing of vaults", ({ int s = PICK(); int ok = wait_sheet() && !sheet_is("\"vaults\""); answer("cancel", "", "", 0); hear(s, 20); ok; }));
    OK("it can't be linked by its number in the first one", !fine(own("{\"op\":\"web-link\",\"id\":\"0123456789abcdef\",\"name\":\"X\"}")));
    if (bad_one) {
        int no = bad_vault("Malo.kdbx", '1');
        OK("another one", no > 0 && join_vault(1, (unsigned)no));
        for (double t = now(); now() - t < 5 && !vc_vault_open((unsigned)no);) turn();
        if (no > 0) evil((unsigned)no);
        goto end;
    }
    int no = made(1, "Trabajo", "Work/Trabajo.kdbx"), no3 = made(2, "Familia", "Work/Familia.kdbx");
    OK("two more", no > 0 && no3 > 0);
    if (no <= 0 || no3 <= 0) goto end;
    AT(1);
    item("Tienda del trabajo", "ana.trabajo@example.com", "canario-trabajo", SITE, "", id2);
    AT(2);
    item("Tienda de casa", "casa@example.com", "canario-casa", SITE, "", NULL);

    /* only the first is ticked */
    int s = PICK();
    OK("only the first vault is asked at first", wait_sheet() && sheet_is("ana@example.com") && !sheet_is("trabajo") && !sheet_is("casa@") && sheet_is("\"vaults\":[{\"no\":0"));
    if (sheet_is("trabajo")) printf("  %.600s\n", webpw_sheet());
    snprintf(t1, sizeof t1, "%s", tok(webpw_sheet(), "ana@example.com"));
    OK("yes", !answer("pick", t1, "", 0) && (hear(s, 20), is("ana@example.com") && !is("vault") && !is("Personal")));
    AT(1);
    OK("nor may that vault be asked", !fine(own("{\"op\":\"web-hello\",\"b\":\"%s\"}", b1)) && strstr(own("{\"op\":\"web-list\"}"), "\"browsers\":[]"));

    /* ticked */
    OK("its own word isn't a tick", fine(own("{\"op\":\"web-link\",\"id\":\"%s\",\"name\":\"Firefox\"}", b1)));
    s = PICK();
    OK("the first vault's is", wait_sheet() && !sheet_is("trabajo"));
    answer("pick", t1, "", 0); hear(s, 20);
    OK("the person ticks another one", tick(1, (unsigned)no, b1));
    LOGINS();
    OK("a tick isn't a yes", is(t1) && !is("trabajo"));
    s = PICK();
    OK("the question has both, each with its vault", wait_sheet() && sheet_is("ana.trabajo@example.com") && sheet_is("\"title\":\"Trabajo\"") && sheet_is("\"title\":\"Personal\"") && !sheet_is("casa@") && !sheet_is("Familia") && !sheet_is("canario"));
    snprintf(t2, sizeof t2, "%s", tok(webpw_sheet(), "ana.trabajo@example.com"));
        OK("its number isn't the vault's own", strlen(t2) == 32 && strcmp(t2, id2) && !sheet_is(id2));
    FILL_(t2, "ana.trabajo@example.com");
    OK("nothing before the yes", is("\"error\":\"ask\""));
    OK("yes to the one of the other vault", !answer("pick", t2, "", 0));
    hear(s, 20);
    OK("the browser gets that login, and not where it is", is(t2) && is("ana.trabajo@example.com") && !is("Trabajo\"") && !is("vault") && !is(id2));
    LOGINS();
    OK("both are allowed now, with no word of a vault", is(t1) && is(t2) && !is("vault") && !is("Personal"));
    FILL_(t2, "ana.trabajo@example.com");
    OK("filled from the other vault", !strcmp(A, "{\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-trabajo\"}"));
    FILL_(id2, "ana.trabajo@example.com");
    OK("not by its own number", is("\"error\":\"ask\""));
    SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"ana.trabajo@example.com\",\"host\":\"www.example.com\"}", key, t2);
    OK("copied by LordOS", !strcmp(A, "{}") && !strcmp(clip, "canario-trabajo"));
    SAY("{" KO ",\"op\":\"site\"}", key);
    OK("the site", !strcmp(A, "{\"state\":\"allowed\",\"never\":false}"));
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("hello says nothing more either", !strcmp(A, "{\"state\":\"ready\"}"));
    lift();

    /* another address of the same site: that vault has the list of suffixes too */
    s = ask("{\"v\":2,\"key\":\"%s\",\"op\":\"pick\",\"what\":\"login\",\"origin\":\"https://tienda.example.com\"}", key);
    OK("another address of its site", wait_sheet() && sheet_is("ana.trabajo@example.com") && sheet_is("\"kind\":\"site\"") && !sheet_is("\"kind\":\"exact\""));
    answer("cancel", "", "", 0); hear(s, 20);

    /* saving: known in one of them, new in the one that is chosen */
    SAY("{" KO ",\"op\":\"check\",\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-trabajo\"}", key);
    OK("the same, in the other vault", !strcmp(A, "{\"status\":\"same\"}"));
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-dos\"}", key);
    OK("the question says which vault has it", wait_sheet() && sheet_is("\"status\":\"changed\"") && sheet_is(t2) && sheet_is("\"title\":\"Trabajo\""));
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    OK("updated there", !answer("save", t2, rev, 0) && (hear(s, 30), !strcmp(A, "{\"saved\":true}")));
    FILL_(t2, "ana.trabajo@example.com");
    OK("with the new one", is("canario-dos"));
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"nueva@example.com\",\"password\":\"canario-tres\"}", key);
    OK("a new one, with the vaults it can go to", wait_sheet() && sheet_is("\"status\":\"new\"") && sheet_is("\"title\":\"Personal\"") && sheet_is("\"title\":\"Trabajo\"") && !sheet_is("Familia"));
    run(0.55);
    OK("not one that wasn't offered", webpw_answer(sheet_n(), "save", "", "", 0, no3) == -1 && webpw_answer(sheet_n(), "save", "", "", 0, 77) == -1 && webpw_answer(sheet_n(), "save", "", "", 0, -1) == -1);
    OK("saved in the chosen one", !webpw_answer(sheet_n(), "save", "", "", 0, no) && (hear(s, 30), !strcmp(A, "{\"saved\":true}")));
    AT(1); own("{\"op\":\"list\",\"quiet\":true}"); OK("it is there", strstr(L, "nueva@example.com") != NULL);
    AT(0); own("{\"op\":\"list\",\"quiet\":true}"); OK("and nowhere else", !strstr(L, "nueva@example.com"));
    LOGINS();
    OK("and the browser may use it", is("nueva@example.com"));
    snprintf(t3, sizeof t3, "%s", tok(A, "nueva@example.com"));
    FILL_(t3, "nueva@example.com");
    OK("filled", is("canario-tres"));
    lift();

    /* each vault has its own page */
    AT(0); own("{\"op\":\"web-list\"}"); OK("the first knows nothing of the other's", !strstr(L, "trabajo"));
    AT(1); own("{\"op\":\"web-list\"}"); OK("the other has its own", strstr(L, "ana.trabajo@example.com") && !strstr(L, "\"user\":\"ana@example.com\""));
    OK("asked every time, in that one", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"each\":true}", b1)));
    s = PICK();
    OK("said of its rows", wait_sheet() && strstr(strstr(webpw_sheet(), "ana.trabajo@"), "\"each\":true") && !strstr(strstr(webpw_sheet(), "\"ana@"), "\"each\":true,\"") );
    OK("yes", !answer("pick", t2, "", 0) && (hear(s, 20), is(t2)));
    FILL_(t2, "ana.trabajo@example.com"); OK("once", is("canario-dos"));
    FILL_(t2, "ana.trabajo@example.com"); OK("and no more", is("\"error\":\"ask\""));
    FILL_(t1, "ana@example.com"); OK("the first one's stays", is(SECRET));
    AT(1); own("{\"op\":\"web-set\",\"id\":\"%s\",\"each\":false}", b1);
    SAY("{" KO ",\"op\":\"never\",\"on\":true}", key); OK("never here", !strcmp(A, "{}"));
    SAY("{" KO ",\"op\":\"site\"}", key); OK("kept", is("\"never\":true"));
    SAY("{" KO ",\"op\":\"never\",\"on\":false}", key);
    SAY("{" KO ",\"op\":\"site\"}", key); OK("and taken back in all of them", is("\"never\":false"));
    lift();

    /* the first one, not for this browser: it stays linked through it */
    AT(0);
    OK("the first unticked", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"apart\":true}", b1)));
    s = PICK();
    OK("only the other", wait_sheet() && !sheet_is("\"ana@example.com\"") && sheet_is("ana.trabajo@example.com") && !sheet_is("Personal"));
    OK("yes", !answer("pick", t2, "", 0) && (hear(s, 20), is(t2)));
    FILL_(t1, "ana@example.com"); OK("nothing of the first", is("\"error\":\"ask\""));
    AT(0);
    OK("ticked again", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"apart\":false}", b1)));
    FILL_(t1, "ana@example.com"); OK("asks again there", is("\"error\":\"ask\""));
    s = PICK(); wait_sheet(); answer("pick", t1, "", 0); hear(s, 20);
    lift();

    /* its name is lord-server's list's, now */
    vplace_set((unsigned)no, "Oficina", vlist_color_for(3), "home", 1);
    s = PICK();
    OK("a new name", wait_sheet() && sheet_is("\"title\":\"Oficina\"") && !sheet_is("\"title\":\"Trabajo\""));

    /* a vault that is locked is as if it weren't there, and its rows go from the screen */
    AT(1);
    OK("locked", fine(own("{\"op\":\"lock\"}")));
    wait_locked((unsigned)no);
    for (double t = now(); now() - t < 5 && webpw_sheet()[0];) turn();
    OK("the question with something of it closes", !webpw_sheet()[0] && (hear(s, 5), is("\"error\":\"cancelled\"")));
    LOGINS();
    OK("the browser sees only the other's", is(t1) && !is(t2) && !is("trabajo"));
    FILL_(t2, "ana.trabajo@example.com");
    OK("nothing of it is filled, and it isn't told why", !strcmp(A, "{\"error\":\"ask\"}"));
    s = PICK();
    OK("nor is it said in the question", wait_sheet() && !sheet_is("trabajo") && !sheet_is("Oficina"));
    answer("pick", t1, "", 0); hear(s, 20);
    AT(1);
    OK("open again", open_vault());
    for (double t = now(); now() - t < 5 && !vc_vault_open((unsigned)no);) turn();
    LOGINS();
    OK("each yes was for as long as it was open", is(t1) && !is("trabajo"));
    s = PICK();
    OK("and it asks again", wait_sheet() && sheet_is("ana.trabajo@example.com"));
    snprintf(t2, sizeof t2, "%s", tok(webpw_sheet(), "ana.trabajo@example.com"));
    OK("yes", !answer("pick", t2, "", 0) && (hear(s, 20), is(t2)));
    lift();

    /* a browser can't put its lock off */
    AT(1);
    own("{\"op\":\"set-meta\",\"meta\":{\"autolock\":12,\"clip\":30}}");
    own("{\"op\":\"list\"}");
    int spoke = 0;
    for (double t = now(); now() - t < 17 && vc_vault_open((unsigned)no);) { FILL_(t2, "ana.trabajo@example.com"); spoke += is("canario-dos"); LOGINS(); own("{\"op\":\"web-list\"}"); run(0.6); lift(); }
    OK("it locks on time, by its own clock", !vc_vault_open((unsigned)no) || (wait_locked((unsigned)no), !vc_vault_open((unsigned)no)));
    OK("having filled till then", spoke > 0);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("and the first stays open", is("ready"));
    AT(1); open_vault(); own("{\"op\":\"set-meta\",\"meta\":{\"autolock\":0,\"clip\":30}}");
    for (double t = now(); now() - t < 5 && !vc_vault_open((unsigned)no);) turn();
    lift();

    /* the first one locked: nothing works, and the card says which to open; the browser doesn't learn that another is open */
    AT(0); own("{\"op\":\"lock\"}");
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key); OK("locked, though another is open", !strcmp(A, "{\"state\":\"locked\"}") && vc_vault_open((unsigned)no));
    LOGINS(); OK("nor the other's logins", !strcmp(A, "{\"error\":\"locked\"}"));
    s = ask("{\"v\":2,\"op\":\"unlock\"}");
    run(0.5);
    OK("LordOS says which one", strstr(ev, "\"vaults\":[{\"no\":0,\"title\":\"Personal\"") != NULL);
    AT(0); OK("open", open_vault());
    OK("the browser knows", (hear(s, 5), !strcmp(A, "{\"state\":\"open\"}")));

    /* a vault that doesn't answer holds nobody up for long */
    s = PICK(); wait_sheet(); answer("pick", tok(webpw_sheet(), "ana@example.com"), "", 0); hear(s, 20);
    snprintf(c, sizeof c, "/proc/self/task/%d/children", (int)getpid());
    int pids[8] = { 0 }, np = 0;
    FILE *f = fopen(c, "r");
    while (f && np < 8 && fscanf(f, "%d", &pids[np]) == 1) np++;
    if (f) fclose(f);
    OK("three of them", np == 3);
    for (int i = 1; i < np; i++) kill(pids[i], SIGSTOP);
    double t0 = now();
    LOGINS();
    OK("the first one's come all the same", is(t1) && now() - t0 < 8);
    for (int i = 0; i < 60; i++) { close(ask("{" KO ",\"op\":\"check\",\"user\":\"%01000d\",\"password\":\"%04000d\"}", key, 0, 0)); run(0.02); }
    t0 = now();
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("and lord-server isn't held up by it", is("ready") && now() - t0 < 5);
    for (int i = 1; i < np; i++) kill(pids[i], SIGCONT);
    run(3);
    OK("nothing left waiting", vc_private_pending() == 0);
    lift();

    /* locked by the browser: the ones it may use, and no other */
    s = PICK(); wait_sheet(); answer("pick", tok(webpw_sheet(), "ana@example.com"), "", 0); hear(s, 20);
    SAY("{\"v\":2,\"op\":\"lock\",\"key\":\"%s\"}", key);
    OK("locked", !strcmp(A, "{}"));
    wait_locked((unsigned)no);
    OK("both of its vaults, and not one that isn't", !vc_vault_open((unsigned)no) && vc_vault_open((unsigned)no3));
    AT(0); open_vault();

    /* taken off the first one's list with the other locked: it is off for it too */
    OK("removed", fine(own("{\"op\":\"web-remove\",\"id\":\"%s\"}", b1)));
    AT(1); open_vault();
    for (double t = now(); now() - t < 5 && !vc_vault_open((unsigned)no);) turn();
    own("{\"op\":\"web-list\"}");
    OK("the other vault still has its tick", strstr(L, b1) != NULL);
    LOGINS(); OK("which is worth nothing", !strcmp(A, "{\"error\":\"pair\"}"));
    OK("linked again", !pair(key));
    s = PICK();
    OK("only the first again: another link is another browser", wait_sheet() && !sheet_is("trabajo"));
    answer("cancel", "", "", 0); hear(s, 20);
    AT(0); own("{\"op\":\"web-list\"}"); grab(L, "id", b1, sizeof b1);
    tick(1, (unsigned)no, b1);
    s = PICK(); wait_sheet(); snprintf(t2, sizeof t2, "%s", tok(webpw_sheet(), "ana.trabajo@example.com")); answer("pick", t2, "", 0); hear(s, 20);
    FILL_(t2, "ana.trabajo@example.com"); OK("ticked again", is("canario-dos"));

    /* out of the list */
    s = PICK(); wait_sheet();
    OK("out of the list", !vc_vault_remove((unsigned)no, 1));
    for (double t = now(); now() - t < 5 && webpw_sheet()[0];) turn();
    OK("the question closes", !webpw_sheet()[0]); hear(s, 5);
    FILL_(t2, "ana.trabajo@example.com"); OK("nothing of it", !strcmp(A, "{\"error\":\"ask\"}"));
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key); OK("the browser stays linked", is("ready"));
    lift();

    /* another one in its place: a tick was for the one that went, and its number isn't given again */
    int no2 = made(1, "Trabajo", "Work/Otro.kdbx");
    OK("another vault is another number", no2 > 0 && no2 != no);
    item("Otra", "ana.otra@example.com", "canario-otra", SITE, "", NULL);
    s = PICK();
    OK("and isn't ticked", wait_sheet() && !sheet_is("ana.otra"));
    answer("cancel", "", "", 0); hear(s, 20);
    OK("out", !vc_vault_remove((unsigned)no2, 1));
    OK("the third too", !vc_vault_remove((unsigned)no3, 1));
    AT(0);
    OK("the tick of the one that went is gone, with no question asked", ({ run(0.5); strstr(own("{\"op\":\"web-list\"}"), "\"with\":[]") != NULL; }));
    /* a tick for one that went while the first was locked, or that nobody knows: dropped at the first question */
    OK("one nobody knows", fine(own("{\"op\":\"web-set\",\"id\":\"%s\",\"with\":[\"0123456789abcdef0123456789abcdef\"]}", b1)));
    s = PICK();
    OK("nobody else is asked", wait_sheet() && !sheet_is("casa@") && !sheet_is("trabajo"));
    answer("cancel", "", "", 0); hear(s, 20);
    run(0.5);
    OK("and it is forgotten", strstr(own("{\"op\":\"web-list\"}"), "\"with\":[]") != NULL);
    lift();

    /* the first one's file moved by Passwords: the link stays, for it is of the vault and not of the place */
    const char *why = NULL;
    snprintf(c, sizeof c, "%s/Work/Mudada.kdbx", home);
    static char j[9000];
    unsigned to = vplace_candidate(c, 0, &why, j, sizeof j);
    AT(0);
    int moved = to && fine(own("{\"op\":\"place-move\",\"to\":%u}", to)) && !access(c, F_OK);
    if (!moved) printf("  move: %s %.200s\n", why ? why : "", L);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key); OK("moved, and linked", moved && is("ready"));
    /* renamed behind Passwords' back, or gone: nothing to ask of, and what is said doesn't tell which */
    char c2[400];
    snprintf(c2, sizeof c2, "%s/Work/Otra.kdbx", home);
    own("{\"op\":\"lock\"}");
    if (rename(c, c2)) OK("renamed", 0);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("its file isn't there: nothing works", is("locked") || is("none"));
    if (rename(c2, c)) OK("back", 0);
    OK("back where it was, and linked still", open_vault() && (SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key), is("ready")));
    /* another file as the first vault (Open Another, only with no other in the list): another list of browsers */
    snprintf(c2, sizeof c2, "%s/Work/Trabajo.kdbx", home);
    own("{\"op\":\"lock\"}");
    to = vplace_candidate(c2, 1, &why, j, sizeof j);
    OK("another file is the first vault now", to && fine(own("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to)) && open_vault());
    if (!fine(L)) printf("  %s %.300s\n", why ? why : "", L);
    SAY("{\"v\":2,\"op\":\"hello\",\"key\":\"%s\"}", key);
    OK("the link ended: it asks to be linked again", is("pair"));
end:
    snprintf(c, sizeof c, "grep -r -a -l -e canario -e '%s' '%s' --exclude=evil.saw | grep -v '\\.kdbx$' | grep .", key[0] ? key : "none", home);
    OK("nothing readable was written", system(c) != 0);
    snprintf(c, sizeof c, "find '%s' -delete", home);
    if (system(c)) { /* left */ }
    printf("webpw-vaults-e2e%s: %d checks, %d failed\n", bad_one ? " (a hostile vault)" : "", n, bad);
    return bad != 0;
}
