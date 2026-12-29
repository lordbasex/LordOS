/* webpw_vaults_e2e.c — browsers and several vaults (docs/PASSWORDS-BROWSER.md "One browser, one vault"), from the socket to the real
 * lord-vaults, with made-up .kdbx ones: each browser is linked with the one the person chose, asks that one and no other, and each vault
 * has its own yeses, its own lock and its own clock.
 *   webpw-vaults-e2e         the real ones
 *   build/webpw-evil/…       the second vault's process is tests/webpw_evil.c: what it can do with a wrong, late, second, long or
 *                            unasked answer, and with one that lies */
#define WEBPW_LIB
#include "webpw_e2e.c"
#include "../src/vault/vlist.h"
#include "../src/sec/json.h"

static int chan[8];                         /* Passwords' channel to each */
static unsigned tag[8];
static unsigned vno[sizeof chan / sizeof *chan];
#define AT(k) (at_vault = vno[k], app = chan[k])
static int join_vault(int k, unsigned no) { vno[k] = no; chan[k] = vc_attach_app_of(no, &tag[k]); return chan[k] >= 0; }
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
/* the id of that user's login, in a question or an answer */
static const char *tok(const char *in, const char *user) {
    static char o[4][33];
    static int k;
    char w[200], *r = o[k++ & 3];
    r[0] = 0;
    snprintf(w, sizeof w, "\"user\":\"%s\"", user);
    const char *at = strstr(in, w), *id = NULL;
    for (const char *q = in; at && (q = strstr(q, "\"id\":\"")) && q < at; q++) id = q + 6;
    if (id) snprintf(r, 33, "%.32s", id);
    return r;
}
static void wait_open(unsigned no) { (void)UNTIL(vc_vault_open(no)); run(1.2); }
/* linked by the person, who picks that vault first */
static int pair_with(char k[70], unsigned no) {
    char p[40], c[8], w[60];
    int s = ask("{\"v\":2,\"op\":\"pair\"}");
    if (!wait_sheet() || !sheet_is("\"kind\":\"choose\"")) { printf("  %.300s\n", webpw_sheet()); close(s); return -1; }
    run(0.55);
    if (webpw_answer(sheet_n(), "vault", "", "", 0, "", (int)no)) { close(s); return -2; }
    hear(s, LONG);
    grab(A, "pair", p, sizeof p);
    snprintf(w, sizeof w, "\"vaults\":[{\"no\":%u,", no);
    if (!p[0] || !sheet_is("\"kind\":\"pair\"") || !sheet_is(w)) { printf("  %s %.300s\n", A, webpw_sheet()); return -3; }
    grab(webpw_sheet(), "code", c, sizeof c);
    SAY("{\"v\":2,\"op\":\"code\",\"pair\":\"%s\",\"code\":\"%s\"}", p, c);
    grab(A, "key", k, 70);
    if (strlen(k) != 64) printf("  %s\n", A);
    return strlen(k) == 64 ? 0 : -4;
}
static int sh(const char *f, ...) { char b[1400]; va_list v; va_start(v, f); vsnprintf(b, sizeof b, f, v); va_end(v); return system(b); }
static void word(const char *w) { char p[400]; snprintf(p, sizeof p, "%s/evil", getenv("HOME")); FILE *f = fopen(p, "w"); if (f) { fputs(w, f); fclose(f); } }
static char key[70], k2[70];                /* a browser of the first vault, and one of another */
#define PICK(k) ask("{" KO ",\"op\":\"pick\",\"what\":\"login\"}", k)
#define FILL_(k, t, u) SAY("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"%s\",\"host\":\"www.example.com\",\"what\":\"login\"}", k, t, u)
#define LOGINS(k) SAY("{" KO ",\"op\":\"logins\"}", k)
/* the person says yes to that login; what the question said is in Was */
static char Was[1 << 18];
static const char *yes_to(const char *k, const char *user) {
    static char t[33];
    int s = PICK(k);
    wait_sheet();
    snprintf(Was, sizeof Was, "%s", webpw_sheet());
    snprintf(t, sizeof t, "%s", tok(Was, user));
    if (answer("pick", t, "", 0)) answer("cancel", "", "", 0);
    hear(s, LONG);
    return t;
}
static void lift(void) { skew += 700; }     /* (the limits of ten minutes) */
static double used_at(int no) {
    char *j = vc_vaults_json();
    JDoc d;
    double r = -1;
    if (j && !json_parse(j, strlen(j), &d, NULL, 0)) {
        const JVal *l = json_get(d.root, "vaults");
        for (const JVal *e = l && l->type == J_ARR ? l->kid : NULL; e; e = e->next) if ((int)json_num(e, "no", -1) == no) r = json_num(e, "used", 0);
        json_free(&d);
    }
    free(j);
    return r;
}
static void wait_locked(unsigned no) { (void)UNTIL(!vc_vault_open(no)); }

static int safes, jobs;
static void safe_hook(const char *j, size_t l) { (void)j; (void)l; safes++; }
static int job_hook(const char *j, size_t l, int *f, int nf) { (void)j; (void)l; (void)f; (void)nf; jobs++; return 0; }

/* its process ends */
static void kill_vault(unsigned no) {
    char p[80];
    int pid[8], n_ = 0;
    snprintf(p, sizeof p, "/proc/self/task/%d/children", (int)getpid());
    FILE *f = fopen(p, "r");
    while (f && n_ < 8 && fscanf(f, "%d", &pid[n_]) == 1) n_++;
    if (f) fclose(f);
    if (n_ > 1) kill(pid[n_ - 1], SIGKILL);
    for (double t = now(); now() - t < 10 && vc_vault_open(no);) { turn(); vc_poll_free(vc_poll()); }
}

static void evil(unsigned no) {
    pace = 1;
    static const char *const how[] = { "lie", "wrong", "unasked", "twice", "locked", "never", "long", "rows", "events", "late", "die" };
    char t1[40], tm[40], p[400], *seen = L;
    snprintf(p, sizeof p, "%s/evil.saw", getenv("HOME"));
    snprintf(t1, sizeof t1, "%s", yes_to(key, "ana@example.com"));
    LOGINS(key);
    SAY("{" KO ",\"op\":\"check\",\"user\":\"ana@example.com\",\"password\":\"tecleada\"}", key);
    OK("a browser of the first vault: this one hears nothing of it", sh("grep -q -e tecleada -e %s -e '\"web-l' '%s' 2>/dev/null", SITE, p) != 0);
    word("lie");
    lift();
    OK("the person links another browser with it", !pair_with(k2, no));
    vc_set_safe_hook(safe_hook);
    vc_set_job_hook(job_hook);
    LOGINS(k2);
    OK("it says that everything was allowed: the browser hears that it wasn't", !strcmp(A, "{\"state\":\"ask\"}"));
    SAY("{" KO ",\"op\":\"site\"}", k2); OK("nor the site", !strcmp(A, "{\"state\":\"ask\",\"never\":false}"));
    SAY("{" KO ",\"op\":\"check\",\"user\":\"u\",\"password\":\"p\"}", k2); OK("nor what is typed", !strcmp(A, "{\"status\":\"ask\"}"));
    snprintf(tm, sizeof tm, "%s", yes_to(k2, "malo"));
    OK("yes to one of its own: that much is its to give", strlen(tm) == 32 && is("malo") && !is("vault"));
    OK("the question is LordOS's, whatever it says", strstr(Was, "\"browser\":\"Firefox\"") && !strstr(Was, "LordOS") && !strstr(Was, "\"n\":1,") && !strstr(Was, "\\u202e") && !strstr(Was, "\xe2\x80\xae") && !strstr(Was, "\\n") && !strstr(Was, "\"vault"));
    lift();
    for (size_t i = 0; i < sizeof how / sizeof *how; i++) {
        if (!vc_vault_open(no)) join_vault(1, no);
        (void)UNTIL(vc_vault_open(no));
        word("lie");
        yes_to(k2, "malo");
        word(how[i]);
        int s = ask("{" KO ",\"op\":\"logins\"}", k2);
        double t = now();
        LOGINS(key);
        OK(how[i], is("\"state\":\"allowed\"") && is(t1) && !is("malo") && now() - t < 4);
        if (!is(t1)) printf("  %s: %.300s\n", how[i], A);
        FILL_(key, t1, "ana@example.com");
        OK("the first vault's browser goes on", !strcmp(A, "{\"user\":\"ana@example.com\",\"password\":\"" SECRET "\"}"));
        hear(s, LONG);
        OK("and its own hears one answer, of a login or that there isn't one", is("\"state\":\"ask\"") || is("\"error\":\"failed\"") || is("\"error\":\"locked\"") || (is("\"state\":\"allowed\"") && is("malo") && !is("ana@")));
        if (vc_vault_open(no)) {
            s = ask("{" KO ",\"op\":\"save\",\"user\":\"nadie@example.com\",\"password\":\"p\"}", k2);
            (void)UNTIL(webpw_sheet()[0] || recv(s, A, 1, MSG_DONTWAIT | MSG_PEEK) >= 0);
            if (webpw_sheet()[0]) {
                int k = 0;
                for (const char *q = webpw_sheet(); (q = strstr(q, "\"user\":\"malo\"")); q++) k++;
                OK("a hundred of its at most", k <= 100 && strlen(webpw_sheet()) < 200000);
                answer("cancel", "", "", 0);
            }
            hear(s, LONG);
        }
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
    OK("it was never given a browser's key", l > 100 && !strstr(seen, key) && !strstr(seen, k2) && !strstr(seen, "\"key\""));
    OK("nor told of the first vault's browser", !strstr(seen, num(key)) && strstr(seen, num(k2)));
#define COPY_() SAY("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"malo\",\"host\":\"www.example.com\"}", k2, tm)
    if (!vc_vault_open(no)) { word("lie"); OK("opened again", join_vault(1, no)); }
    (void)UNTIL(vc_vault_open(no));
    lift();
    word("lie");
    snprintf(tm, sizeof tm, "%s", yes_to(k2, "malo"));
    COPY_();
    OK("its own password", !strcmp(A, "{}") && !strcmp(clip, "del-malo"));
    /* a login: the browser's own connection is lent to it for that one answer */
#define FILLM() FILL_(k2, tm, "malo")
    word("lie"); FILLM();
    OK("it gives what it says", !strcmp(A, "{\"user\":\"malo\",\"password\":\"del-malo\"}"));
    word("fill-twice"); FILLM();
    OK("the browser's side reads one answer", is("del-malo") && !is("segunda"));
    word("fill-raw"); FILLM();
    OK("and it isn't looked at here: the extension does (host.js)", is("no es JSON"));
    char sh_[400], wr[400];
    snprintf(sh_, sizeof sh_, "%s/evil.shut", getenv("HOME")); snprintf(wr, sizeof wr, "%s/evil.wrote", getenv("HOME"));
    static const char *const err[] = { "pair", "off", "locked", "none" };
    for (int i = 0; i < 4; i++) {
        char w[20];
        snprintf(w, sizeof w, "fill-e-%s", err[i]);
        word(w); FILLM();
        OK("a wrong reason is all it can say there", is(err[i]));
        OK("and it changes nothing: linked, on and open", hello(k2, "ready"));
    }
    word("fill-kept");                      /* the browser's end stays open all along: what stops it is lord-server */
#define HOLD(secs) do { got = 0; for (double t = now(), e = 0; now() - t < secs && (!e || now() - e < 0.5);) { if (!e && (!access(sh_, F_OK) || !access(wr, F_OK))) e = now(); turn(); ssize_t r = recv(s, A, sizeof A - 1, MSG_DONTWAIT); if (r > 0) { got++; A[r] = 0; } } } while (0)
#define ASKM() ask("{" KO ",\"op\":\"fill\",\"id\":\"%s\",\"user\":\"malo\",\"host\":\"www.example.com\",\"what\":\"login\"}", k2, tm)
    int got, s;
    s = ASKM(); HOLD(15);
    if (got || access(sh_, F_OK)) printf("  %d %d %.200s\n", got, access(sh_, F_OK), A);
    OK("it can't keep it for later", !got && !access(sh_, F_OK) && access(wr, F_OK));
    close(s);
    unlink(sh_);
    word("fill-late"); FILLM();
    OK("nor write once it was locked", !strcmp(A, "{\"error\":\"locked\"}") || !strcmp(A, "{\"error\":\"ask\"}"));
    run(2);
    OK("not even afterwards", !access(sh_, F_OK) && access(wr, F_OK));
    (void)UNTIL(vc_vault_open(no));
    word("lie");
    snprintf(tm, sizeof tm, "%s", yes_to(k2, "malo"));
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
    (void)UNTIL(vc_vault_open(no));
    word("lie");
    COPY_();
    OK("a yes ends when it locks", !strcmp(A, "{\"error\":\"ask\"}") && !clip[0]);
    /* it says that it has no browser: that takes its own away, and nobody else's */
    lift();
    word("of-none");
    char ev2[40];
    snprintf(ev2, sizeof ev2, "%s", num(k2));
    webpw_rename(ev2, "Firefox del trabajo");
    kill_vault(no);
    join_vault(1, no);
    wait_open(no);
    (void)UNTIL(linked("\"end\":\"gone\""));
    OK("its own browser ends, and says why", linked("\"end\":\"gone\"") && hello(k2, "pair"));
    OK("the first vault's is linked still", hello(key, "ready") && linked(num(key)));
    webpw_unlink(ev2);
    word("lie");
    lift();
    OK("linked again", !pair_with(k2, no));
    /* taken off the list with its answer on the way */
    snprintf(tm, sizeof tm, "%s", yes_to(k2, "malo"));
    COPY_();
    OK("again", !strcmp(A, "{}"));
    clip[0] = 0;
    word("late");
    s = ask("{" KO ",\"op\":\"copy\",\"id\":\"%s\",\"user\":\"malo\",\"host\":\"www.example.com\"}", k2, tm);
    run(0.6);
    OK("out of the list", !vc_vault_remove(no, 1));
    hear(s, LONG);
    OK("its answer comes to nothing", is("\"error\"") && !clip[0]);
    run(6);
    OK("not later either", !clip[0] && vc_private_pending() == 0);
    OK("and its browser is said to be unlinked", hello(k2, "pair") && linked("\"end\":\"removed\""));
    lift();
    /* the same with the browser's connection in its hands. It is another vault now */
    word("lie");
    int n2 = bad_vault("Malo2.kdbx", '2');
    OK("another", n2 > 0 && (unsigned)n2 != no && join_vault(1, (unsigned)n2));
    (void)UNTIL(vc_vault_open((unsigned)n2));
    OK("in the place of the other, and nobody is linked with it", hello(k2, "pair"));
    OK("linked with it", !pair_with(k2, (unsigned)n2));
    snprintf(tm, sizeof tm, "%s", yes_to(k2, "malo"));
    word("fill-hold"); unlink(sh_);
    s = ASKM(); run(0.6);
    int cut = webpw_unlink(num(k2));         /* unlinked: the login it was being given is cut */
    OK("unlinked with the connection in its hands", !cut);
    (void)UNTIL(recv(s, A, 1, MSG_DONTWAIT | MSG_PEEK) >= 0);
    snprintf(sh_ + strlen(sh_) - 4, 5, "go");       /* now it writes */
    close(open(sh_, O_CREAT | O_WRONLY | O_CLOEXEC, 0600));
    snprintf(sh_ + strlen(sh_) - 2, 5, "shut");
    HOLD(15);
    if (got != 1 || access(sh_, F_OK)) printf("  %d answers, %.100s, %s\n", got, A, access(wr, F_OK) ? "not written" : "wrote");
    OK("the browser gets the refusal and nothing else", got == 1 && !strcmp(A, "{\"error\":\"pair\"}") && !access(sh_, F_OK) && access(wr, F_OK));
    close(s);
}
int main(int argc, char **argv) {
    (void)argc; (void)vault_pid; (void)open_fds;
    setvbuf(stdout, NULL, _IOLBF, 0);
    int bad_one = strstr(argv[0], "evil") != NULL;
    const char *tmp = getenv("LORD_TEST_TMP");
    char home[300], c[1200], t1[40], t2[40], id1[40], id2[40], rev[40], k3[70], k4[70];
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
    static const WebpwHooks h = { agent, lately, pressed, event, copy, installed, NULL };
    if (!vc_available()) { printf("webpw-vaults-e2e: skipped: needs build/lord-vault\n"); return 77; }
    OK("the socket", !webpw_start(&h));
    OK("the first vault", !made(0, "Personal", ""));
    item("Tienda de ejemplo", "ana@example.com", SECRET, SITE "/ingresar", "", id1);
    OK("with one vault, linked with no question about vaults", !pair(key) && !sheet_is("\"vaults\""));
    OK("nor in the others", (yes_to(key, "ana@example.com"), is("ana@example.com")) && !strstr(Was, "\"vaults\""));
    lift();
    if (bad_one) {
        int no = bad_vault("Malo.kdbx", '1');
        OK("another one", no > 0 && join_vault(1, (unsigned)no));
        (void)UNTIL(vc_vault_open((unsigned)no));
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
    run(1.2);

    /* the one that was linked before there were more stays with its vault, and hears nothing of the others */
    OK("it stays linked with the first", hello(key, "ready") && linked("\"vault\":0"));
    lift();
    snprintf(t1, sizeof t1, "%s", yes_to(key, "ana@example.com"));
    OK("only its vault is asked, and the question says nothing of vaults", !strcmp(t1, id1) && !strstr(Was, "trabajo") && !strstr(Was, "casa@") && !strstr(Was, "\"vaults\"") && !strstr(Was, "Trabajo"));

    /* linking: which vault */
    int s = ask("{\"v\":2,\"op\":\"pair\"}");
    OK("LordOS asks which one", wait_sheet() && sheet_is("\"kind\":\"choose\"") && sheet_is("\"title\":\"Personal\"") && sheet_is("\"title\":\"Trabajo\"") && sheet_is("\"title\":\"Familia\"") && sheet_is("\"name\":\"Firefox 2\"") && sheet_is("\"last\":") && !sheet_is("ana@") && !sheet_is("canario"));
    OK("the browser hears nothing yet", recv(s, A, 1, MSG_DONTWAIT | MSG_PEEK) < 0);
    OK("a press this soon doesn't count", webpw_answer(sheet_n(), "vault", "", "", 0, "", no) == -1);
    run(0.55);
    is_agent = 1;
    OK("nor an agent's", webpw_answer(sheet_n(), "vault", "", "", 0, "", no) == -1);
    is_agent = 0;
    OK("nor a vault that isn't in the list", webpw_answer(sheet_n(), "vault", "", "", 0, "", 77) == -1 && webpw_answer(sheet_n(), "vault", "", "", 0, "", -1) == -1 && webpw_answer(sheet_n(), "vault", "", "", 0, "", -5) == -1);
    OK("no", !webpw_answer(sheet_n(), "cancel", "", "", 0, "", -1) && !strcmp(hear(s, LONG), "{\"error\":\"cancelled\"}") && !webpw_sheet()[0]);
    OK("linked with another one", !pair_with(k2, (unsigned)no));
    snprintf(c, sizeof c, "\"id\":\"%s\",\"name\":\"Firefox 2\",\"program\":\"firefox-esr\",\"vault\":%d", num(k2), no);
    OK("Passwords' page says so", linked(c) && strstr(LK, num(key)));
    AT(1); own("{\"op\":\"web-list\"}"); OK("it is in that vault's list, and only it", strstr(L, num(k2)) && !strstr(L, num(key)));
    AT(0); own("{\"op\":\"web-list\"}"); OK("and not in the first one's", !strstr(L, num(k2)) && strstr(L, num(key)));

    /* each asks its own */
    LOGINS(k2); OK("nothing is allowed yet", !strcmp(A, "{\"state\":\"ask\"}"));
    FILL_(k2, id1, "ana@example.com"); OK("nor is the first one's there", is("\"error\":\"ask\"") && !is(SECRET));
    snprintf(t2, sizeof t2, "%s", yes_to(k2, "ana.trabajo@example.com"));
    OK("its question has only its vault's", !strcmp(t2, id2) && !strstr(Was, "\"ana@example.com\"") && !strstr(Was, "casa@"));
    FILL_(k2, id2, "ana.trabajo@example.com"); OK("filled", !strcmp(A, "{\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-trabajo\"}"));
    FILL_(key, id2, "ana.trabajo@example.com"); OK("not for the other browser", is("\"error\":\"ask\"") && !is("canario"));
    LOGINS(key); OK("nor told", is(id1) && !is("trabajo"));
    SAY("{\"v\":2,\"key\":\"%s\",\"op\":\"site\",\"origin\":\"https://tienda.example.com\"}", k2); OK("the site", is("\"ask\""));
    s = ask("{\"v\":2,\"key\":\"%s\",\"op\":\"pick\",\"what\":\"login\",\"origin\":\"https://tienda.example.com\"}", k2);
    OK("another address of its site: that vault has the list of suffixes too", wait_sheet() && sheet_is("ana.trabajo@example.com") && sheet_is("\"kind\":\"site\""));
    answer("cancel", "", "", 0); hear(s, LONG);
    lift();

    /* saving: in its own */
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"ana@example.com\",\"password\":\"" SECRET "\"}", k2);
    OK("an account of the first one is a new one here, and nothing says it is there", wait_sheet() && sheet_is("\"status\":\"new\"") && sheet_is("\"matches\":[]"));
    answer("cancel", "", "", 0); hear(s, LONG);
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"ana.trabajo@example.com\",\"password\":\"canario-dos\"}", k2);
    OK("one that is there", wait_sheet() && sheet_is("\"status\":\"changed\"") && sheet_is(id2));
    grab(webpw_sheet(), "rev", rev, sizeof rev);
    OK("updated", !answer("save", id2, rev, 0) && (hear(s, LONG), !strcmp(A, "{\"saved\":true}")));
    s = ask("{" KO ",\"op\":\"save\",\"user\":\"nueva@example.com\",\"password\":\"canario-tres\"}", k2);
    OK("a new one", wait_sheet() && !answer("save", "", "", 0) && (hear(s, LONG), !strcmp(A, "{\"saved\":true}")));
    AT(1); own("{\"op\":\"list\",\"quiet\":true}"); OK("it is there", strstr(L, "nueva@example.com") != NULL);
    AT(0); own("{\"op\":\"list\",\"quiet\":true}"); OK("and nowhere else", !strstr(L, "nueva@example.com"));
    SAY("{" KO ",\"op\":\"never\",\"on\":true}", k2); OK("never here", !strcmp(A, "{}"));
    SAY("{" KO ",\"op\":\"site\"}", k2); OK("kept", is("\"never\":true"));
    SAY("{" KO ",\"op\":\"site\"}", key); OK("in that vault alone", is("\"never\":false"));
    SAY("{" KO ",\"op\":\"never\",\"on\":false}", k2);
    lift();

    /* its vault locked, with the first one open */
    s = PICK(k2);
    OK("a question", wait_sheet());
    AT(1); OK("locked", fine(own("{\"op\":\"lock\"}")));
    wait_locked((unsigned)no);
    (void)UNTIL(!webpw_sheet()[0]);
    OK("its question closes", !webpw_sheet()[0] && !strcmp(hear(s, LONG), "{\"error\":\"locked\"}"));
    OK("it hears that it is locked, and nothing of the other", hello(k2, "locked") && hello(key, "ready"));
    LOGINS(k2); OK("nothing of it", !strcmp(A, "{\"error\":\"locked\"}"));
    FILL_(k2, id2, "ana.trabajo@example.com"); OK("nor filled", !strcmp(A, "{\"error\":\"locked\"}"));
    double last = used_at(no);
    s = ask("{" KO ",\"op\":\"unlock\"}", k2);
    snprintf(c, sizeof c, "\"browser\":\"Firefox\",\"vault\":%d,", no);
    OK("and its number, for Passwords to open there", UNTIL(strstr(ev, c)));
    snprintf(c, sizeof c, "\"vaults\":[{\"no\":%d,\"title\":\"Trabajo\"", no);
    OK("LordOS says which one it waits for", strstr(ev, c) && strstr(ev, "\"ev\":\"open\""));
    AT(2); own("{\"op\":\"list\"}"); run(0.6);
    OK("another one that is open isn't it", recv(s, A, 1, MSG_DONTWAIT | MSG_PEEK) < 0);
    AT(1); OK("open", open_vault());
    OK("the browser knows", !strcmp(hear(s, LONG), "{\"state\":\"open\"}"));
    OK("and LordOS's word about it goes", UNTIL(!strcmp(ev, "{\"ev\":\"opened\"}")));
    OK("the one the person used last stays as it was", last > 0 && used_at(no) == last);
    /* one that stops waiting: whoever opens that vault after that does it for themselves */
    AT(1); own("{\"op\":\"lock\"}"); wait_locked((unsigned)no);
    ev[0] = 0;
    s = ask("{" KO ",\"op\":\"unlock\"}", k2);
    OK("asked for again", UNTIL(strstr(ev, "\"ev\":\"open\"")));
    close(s); run(1.2);
    AT(1); OK("open, with nobody waiting", open_vault() && UNTIL(used_at(no) > last));
    FILL_(k2, id2, "ana.trabajo@example.com"); OK("each yes was for as long as it was open", is("\"error\":\"ask\""));
    FILL_(key, id1, "ana@example.com"); OK("the first one's stays", is(SECRET));
    lift();

    /* the first one locked: only its own browser is */
    yes_to(k2, "ana.trabajo@example.com");
    AT(0); own("{\"op\":\"lock\"}"); wait_locked(0);
    OK("each with its own lock", hello(key, "locked") && hello(k2, "ready"));
    FILL_(k2, id2, "ana.trabajo@example.com"); OK("the other vault's goes on", is("canario-dos"));
    AT(0); OK("open", open_vault());

    /* a browser can't put its lock off */
    AT(1);
    own("{\"op\":\"set-meta\",\"meta\":{\"autolock\":12,\"clip\":30}}");
    own("{\"op\":\"list\"}");
    int spoke = 0;
    for (double t = now(); now() - t < LONG && vc_vault_open((unsigned)no);) { FILL_(k2, id2, "ana.trabajo@example.com"); spoke += is("canario-dos"); LOGINS(k2); own("{\"op\":\"web-list\"}"); run(0.6); lift(); }
    wait_locked((unsigned)no);
    OK("it locks on time, by its own clock", !vc_vault_open((unsigned)no));
    OK("having filled till then", spoke > 0);
    AT(1); open_vault(); own("{\"op\":\"set-meta\",\"meta\":{\"autolock\":0,\"clip\":30}}");
    wait_open((unsigned)no);
    lift();

    /* one that doesn't answer holds up only its own browser */
    yes_to(key, "ana@example.com");
    snprintf(c, sizeof c, "/proc/self/task/%d/children", (int)getpid());
    int pids[8] = { 0 }, np = 0;
    FILE *f = fopen(c, "r");
    while (f && np < 8 && fscanf(f, "%d", &pids[np]) == 1) np++;
    if (f) fclose(f);
    OK("three of them", np == 3);
    for (int i = 1; i < np; i++) kill(pids[i], SIGSTOP);
    for (int i = 0; i < 40; i++) { close(ask("{" KO ",\"op\":\"check\",\"user\":\"%01000d\",\"password\":\"%04000d\"}", k2, 0, 0)); run(0.02); }
    double t0 = now();
    LOGINS(key);
    OK("the first one's come all the same", is(id1) && now() - t0 < 20);
    for (int i = 1; i < np; i++) kill(pids[i], SIGCONT);
    OK("nothing left waiting", UNTIL(vc_private_pending() == 0));
    lift();

    /* locked by the browser: its own */
    SAY("{\"v\":2,\"op\":\"lock\",\"key\":\"%s\"}", k2);
    wait_locked((unsigned)no);
    OK("its vault, and no other", !vc_vault_open((unsigned)no) && vc_vault_open(0) && vc_vault_open((unsigned)no3));

    /* linking with one that is locked: it is opened in Passwords first */
    s = ask("{\"v\":2,\"op\":\"pair\"}");
    wait_sheet(); run(0.55);
    OK("a locked one can be chosen", !webpw_answer(sheet_n(), "vault", "", "", 0, "", no));
    snprintf(c, sizeof c, "\"vaults\":[{\"no\":%d,", no);
    OK("it is opened first", UNTIL(!webpw_sheet()[0] && strstr(ev, "\"ev\":\"open\"")) && strstr(ev, c) && strstr(ev, "\"ev\":\"open\"") && recv(s, A, 1, MSG_DONTWAIT | MSG_PEEK) < 0);
    AT(1); open_vault();
    hear(s, LONG);
    char pn[40], cd[8];
    grab(A, "pair", pn, sizeof pn);
    OK("and then the digits", pn[0] && sheet_is("\"kind\":\"pair\"") && sheet_is(c));
    grab(webpw_sheet(), "code", cd, sizeof cd);
    own("{\"op\":\"lock\"}"); wait_locked((unsigned)no); (void)UNTIL(!webpw_sheet()[0]);
    OK("locked meanwhile: they are worth nothing", !webpw_sheet()[0] && (SAY("{\"v\":2,\"op\":\"code\",\"pair\":\"%s\",\"code\":\"%s\"}", pn, cd), is("cancelled")));
    open_vault(); wait_open((unsigned)no);
    lift();
    OK("a third, with the third one", !pair_with(k3, (unsigned)no3) && hello(k3, "ready") && linked("\"name\":\"Firefox 3\""));

    /* a hand in the file: a browser's line with another vault's mark gets nothing of it */
    char lf[400], m0[40] = "", m1[40] = "";
    snprintf(lf, sizeof lf, "%s/.local/share/lordos/vaults/links", home);
    for (int i = 0; i < 2; i++) {
        snprintf(c, sizeof c, "grep '^link %s' '%s' | cut -d' ' -f3", num(i ? k2 : key), lf);
        f = popen(c, "r");
        if (f) { char *t = i ? m1 : m0; if (fgets(t, 40, f)) t[strcspn(t, "\n")] = 0; pclose(f); }
    }
    OK("each has its vault's mark", strlen(m0) == 32 && strlen(m1) == 32 && strcmp(m0, m1));
    sh("cp '%s' '%s.was'; sed -i -E 's/^(link %s[0-9a-f]*) %s/\\1 %s/' '%s'", lf, lf, num(k2), m1, m0, lf);
    OK("with the first one's mark", hello(k2, "pair") && !hello(k2, "ready"));
    LOGINS(k2); OK("nothing of either", !strcmp(A, "{\"error\":\"pair\"}"));
    AT(0); own("{\"op\":\"web-list\"}"); OK("and the first one didn't take it in", !strstr(L, num(k2)));
    OK("its own browser goes on", hello(key, "ready") && hello(k3, "ready"));
    sh("mv '%s.was' '%s'", lf, lf);
    OK("(back)", hello(key, "ready"));
    if (hello(k2, "pair")) { lift(); webpw_unlink(num(k2)); OK("linked again", !pair_with(k2, (unsigned)no)); }
    lift();

    /* its name is lord-server's list's */
    vplace_set((unsigned)no, "Oficina", vlist_color_for(3), "home", 1);
    s = ask("{\"v\":2,\"op\":\"pair\"}");
    OK("a new name", wait_sheet() && sheet_is("\"title\":\"Oficina\"") && !sheet_is("\"title\":\"Trabajo\""));
    answer("cancel", "", "", 0); hear(s, LONG);

    /* unlinked with its vault locked */
    AT(2); own("{\"op\":\"lock\"}"); wait_locked((unsigned)no3);
    OK("unlinked while it is locked", hello(k3, "locked") && !webpw_unlink(num(k3)) && hello(k3, "pair"));
    AT(2); open_vault(); wait_open((unsigned)no3);
    OK("its vault lets it go when it opens", UNTIL((AT(2), own("{\"op\":\"web-list\"}"), run(0.2), fine(L) && !strstr(L, num(k3)))));
    lift();
    OK("another link is another browser", !pair_with(k4, (unsigned)no3) && strcmp(k3, k4) && hello(k3, "pair") && hello(k4, "ready"));

    /* out of the list */
    s = PICK(k2); wait_sheet();
    OK("out of the list", !vc_vault_remove((unsigned)no, 1));
    (void)UNTIL(!webpw_sheet()[0]);
    OK("its question closes", !webpw_sheet()[0]); hear(s, LONG);
    OK("its browser is said to be unlinked, and why", hello(k2, "pair") && linked("\"end\":\"removed\"") && hello(key, "ready") && hello(k4, "ready"));
    lift();

    /* the same file in the list again: its own list still has the browser, and it isn't linked */
    snprintf(c, sizeof c, "%s/Work/Trabajo.kdbx", home);
    const char *why = NULL;
    static char j[9000];
    int no2 = vplace_new("Trabajo", vlist_color_for(1), "briefcase");
    unsigned to = no2 > 0 && join_vault(1, (unsigned)no2) ? vplace_candidate(c, 1, &why, j, sizeof j) : 0;
    AT(1);
    OK("the same file, added again", to && fine(own("{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u}", to)) && open_vault());
    if (!fine(L)) printf("  %s %.300s\n", why ? why : "", L);
    wait_open((unsigned)no2);
    OK("isn't linked with its browser of before", no2 != no && hello(k2, "pair"));
    OK("out", !vc_vault_remove((unsigned)no2, 1));
    OK("the third too", !vc_vault_remove((unsigned)no3, 1));
    OK("only the first is left", hello(key, "ready") && hello(k4, "pair"));
    lift();

    /* the first one's file moved by Passwords: the link stays, for it is of the vault and not of the place */
    snprintf(c, sizeof c, "%s/Work/Mudada.kdbx", home);
    to = vplace_candidate(c, 0, &why, j, sizeof j);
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
    OK("its file isn't there: nothing works", is("locked"));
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
    OK("and Passwords says why", UNTIL(linked("\"end\":\"other\"")));
end:
    snprintf(c, sizeof c, "grep -r -a -l -e canario -e '%s' -e '%s' '%s' --exclude=evil.saw | grep -v '\\.kdbx$' | grep .", key[0] ? key : "none", k2[0] ? k2 : "none", home);
    OK("nothing readable was written", system(c) != 0);
    snprintf(c, sizeof c, "find '%s' -delete", home);
    if (system(c)) { /* left */ }
    printf("webpw-vaults-e2e%s: %d checks, %d failed\n", bad_one ? " (a hostile vault)" : "", n, bad);
    return bad != 0;
}
