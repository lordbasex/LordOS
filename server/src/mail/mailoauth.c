/* mailoauth.c — see mailoauth.h. */
#include "mailoauth.h"
#include "mailkeys.h"
#include "mailc.h"
#include "oauth.h"
#include "oauthpkce.h"
#include "proto.h"
#include "../apps.h"
#include "../pkg/crypto.h"
#include "../sec/json.h"
#include "../vault/vclient.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WAIT_MS   (5 * 60 * 1000 + 20000)     /* the helper's own 5 minutes, and a little more */
#define PORT_MS   2000
#define KR_WAIT_MS 10000
#define URL_MAX   (APPS_URI_WEB_MAX + 1)

typedef struct {
    int active;
    unsigned gen;
    char acct[40], email[256];
    char state[44], verifier[44], redirect[40];
    pid_t pid;
    int fd;
} Flow;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static Flow fl = { .fd = -1 };
static int inited;

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static void emit(const char *acct, const char *phase, const char *err, const char *code) {
    char qa[100], qe[100], qc[40], j[400];
    json_quote(qa, sizeof qa, acct);
    json_quote(qe, sizeof qe, err ? err : "");
    json_quote(qc, sizeof qc, code ? code : "");
    snprintf(j, sizeof j, "{\"ev\":\"oauth\",\"acct\":%s,\"phase\":\"%s\",\"error\":%s,\"code\":%s}", qa, phase, qe, qc);
    mail_emit_event(j);
}

/* <lord-server dir>/lord-oauthcb, owned by root or by us, not writable by anyone else */
static int helper_path(char *out, size_t cap) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return -1;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    if ((size_t)snprintf(out, cap, "%s/lord-oauthcb", self) >= cap) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) return -1;
    if ((st.st_uid != 0 && st.st_uid != getuid()) || (st.st_mode & 022)) return -1;
    return 0;
}

static void wipe_flow(void) {
    explicit_bzero(fl.state, sizeof fl.state);
    explicit_bzero(fl.verifier, sizeof fl.verifier);
}

/* the browser's last page: printable text only, at most 400 bytes, cut on a UTF-8 boundary */
static void page_text(const char *in, char *out, size_t cap) {
    size_t k = 0;
    if (!in || !*in) in = "You can close this tab and go back to Mail.";
    for (const unsigned char *p = (const unsigned char *)in; *p && k + 1 < cap && k < 400; p++) if (*p >= 0x20 && *p != 0x7f) out[k++] = (char)*p;
    while (k && ((unsigned char)out[k - 1] & 0xc0) == 0x80) k--;          /* a sequence cut short */
    if (k && ((unsigned char)out[k - 1] & 0xc0) == 0xc0) k--;
    out[k] = 0;
}

static int read_line(int fd, char *out, size_t cap, long deadline) {
    size_t k = 0;
    while (k + 1 < cap) {
        long left = deadline - now_ms();
        struct pollfd p = { fd, POLLIN, 0 };
        if (left <= 0) return -1;
        int r = poll(&p, 1, (int)left);
        if (r < 0 && errno == EINTR) continue;
        if (r != 1) return -1;
        char c;
        ssize_t n = read(fd, &c, 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        if (c == '\n') { out[k] = 0; return 0; }
        out[k++] = c;
    }
    return -1;
}

/* the default browser, through the launcher's own rules (apps.c): one argument, no shell */
static int open_browser(const char *url) {
    char def[192];
    if (!apps_default_for("x-scheme-handler/https", def, sizeof def) && !apps_default_for("x-scheme-handler/http", def, sizeof def)) return -1;
    size_t l = strlen(def);
    if (l > 8 && !strcmp(def + l - 8, ".desktop")) def[l - 8] = 0;
    return apps_launch_uri(def, url);
}

static void reap(pid_t pid) {
    if (pid <= 0) return;
    kill(pid, SIGKILL);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

typedef struct { unsigned gen; int fd; } WaitArg;

/* owns its fd: cancel only shuts it down (so this wakes up) and this closes it */
static void *waiter(void *arg) {
    WaitArg *wa = arg;
    unsigned gen = wa->gen;
    int fd = wa->fd;
    free(wa);
    char line[OAUTH_CODE_MAX + 300];
    int got = read_line(fd, line, sizeof line, now_ms() + WAIT_MS);
    pthread_mutex_lock(&mu);
    if (fl.gen != gen || !fl.active) {                 /* cancelled, or a newer sign-in: nothing of this one counts */
        pthread_mutex_unlock(&mu);
        explicit_bzero(line, sizeof line);
        close(fd);
        return NULL;
    }
    char acct[40];
    snprintf(acct, sizeof acct, "%s", fl.acct);
    pid_t pid = fl.pid;
    fl.active = 0;
    fl.fd = -1;
    fl.pid = 0;
    const char *phase = "error", *err = "timeout", *code = NULL;
    char *json = NULL;
    size_t jl = 0;
    if (!got && !strncmp(line, "CODE ", 5)) {
        char *st = line + 5, *sp = strchr(st, ' ');
        if (sp) *sp = 0;
        const char *c = sp ? sp + 1 : "";
        if (!sp || !oauth_ct_equal(st, fl.state)) err = "state";
        else if (!*c || strlen(c) > OAUTH_CODE_MAX || strchr(c, ' ')) err = "error";
        else {
            JBuf b;
            jb_init(&b);
            jb_raw(&b, "{\"acct\":"); jb_str(&b, acct);
            jb_raw(&b, ",\"code\":"); jb_str(&b, c);
            jb_raw(&b, ",\"verifier\":"); jb_str(&b, fl.verifier);
            jb_raw(&b, ",\"redirect\":"); jb_str(&b, fl.redirect);
            jb_raw(&b, "}");
            if (!b.oom && b.p) { json = b.p; jl = b.n; } else jb_free(&b);
            phase = "exchanging";
            err = NULL;
        }
    } else if (!got && !strncmp(line, "ERROR ", 6)) {
        char *st = line + 6, *e = strchr(st, ' ');
        if (e) *e++ = 0;
        char *aad = e ? strchr(e, ' ') : NULL;
        if (aad) *aad++ = 0;
        if (!e || !oauth_ct_equal(st, fl.state)) err = "state";
        else {
            err = oauth_error_kind(e, aad && strcmp(aad, "-") ? aad : NULL);
            code = aad && strcmp(aad, "-") && strlen(aad) < 16 ? aad : NULL;
        }
    }
    char codebuf[16] = "";
    if (code) snprintf(codebuf, sizeof codebuf, "%s", code);
    wipe_flow();
    pthread_mutex_unlock(&mu);
    explicit_bzero(line, sizeof line);
    close(fd);
    reap(pid);
    if (json) {
        if (mail_send_private(MQ_OAUTH, json, jl)) { phase = "error"; err = "maild"; }
        explicit_bzero(json, jl);
        free(json);
    }
    emit(acct, phase, err, codebuf[0] ? codebuf : NULL);
    return NULL;
}

void mail_oauth_cancel(const char *acct) {
    pthread_mutex_lock(&mu);
    if (!fl.active || (acct && strcmp(acct, fl.acct))) { pthread_mutex_unlock(&mu); return; }
    char a[40];
    snprintf(a, sizeof a, "%s", fl.acct);
    fl.gen++;
    fl.active = 0;
    if (fl.fd >= 0) shutdown(fl.fd, SHUT_RDWR);          /* the waiter wakes up, sees the new gen and closes it */
    fl.fd = -1;
    pid_t pid = fl.pid;
    fl.pid = 0;
    wipe_flow();
    pthread_mutex_unlock(&mu);
    reap(pid);
    emit(a, "cancelled", NULL, NULL);
}

int mail_oauth_start(const char *acct, const char *text, char *err, size_t ecap) {
    mail_oauth_init();
    MailAcctInfo ai;
    if (mail_account_info(acct, &ai) || strcmp(ai.kind, "mail") || strcmp(ai.auth, "oauth2") || strcmp(ai.oauth, "microsoft") || !ai.servers_ok ||
        !strchr(ai.email, '@')) {
        snprintf(err, ecap, "account");
        return -1;
    }
    /* at most one start every 3 s (each one opens a browser tab), and one sign-in at a time: a new one replaces the old */
    static long last_start;
    long now = now_ms();
    if (last_start && now - last_start < 3000) { snprintf(err, ecap, "helper"); return -1; }
    last_start = now;
    mail_oauth_cancel(NULL);
    char path[PATH_MAX];
    if (helper_path(path, sizeof path)) { snprintf(err, ecap, "helper"); return -1; }
    char state[44], verifier[44], challenge[44];
    if (oauth_random43(state) || oauth_random43(verifier) || oauth_pkce_challenge(verifier, challenge)) { snprintf(err, ecap, "random"); return -1; }
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) { snprintf(err, ecap, "helper"); return -1; }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, sv[1], 3);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char *argv[] = { "lord-oauthcb", NULL }, *envp[] = { "LANG=C.UTF-8", NULL };
    pid_t pid = 0;
    int e = posix_spawn(&pid, path, &fa, &at, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(sv[1]);
    if (e) { close(sv[0]); snprintf(err, ecap, "helper"); return -1; }
    char pt[420], line[32];
    page_text(text, pt, sizeof pt);
    size_t pl = strlen(pt);
    pt[pl] = '\n';
    int port = 0;
    int ok = write(sv[0], pt, pl + 1) == (ssize_t)(pl + 1) && !read_line(sv[0], line, sizeof line, now_ms() + PORT_MS) &&
             sscanf(line, "PORT %d", &port) == 1 && port >= 1024 && port <= 65535;
    char *url = ok ? malloc(URL_MAX) : NULL;
    char redirect[40];
    ok = ok && url && !oauth_redirect_uri(redirect, sizeof redirect, port) &&
         !oauth_authorize_url_graph(url, URL_MAX, port, state, challenge, ai.email, ai.graph);
    if (!ok) { free(url); close(sv[0]); reap(pid); explicit_bzero(verifier, sizeof verifier); snprintf(err, ecap, "helper"); return -1; }
    if (open_browser(url)) {
        free(url); close(sv[0]); reap(pid); explicit_bzero(verifier, sizeof verifier);
        snprintf(err, ecap, "browser");
        return -1;
    }
    free(url);
    pthread_mutex_lock(&mu);
    fl.gen++;
    unsigned gen = fl.gen;
    fl.active = 1;
    snprintf(fl.acct, sizeof fl.acct, "%s", ai.id);
    snprintf(fl.email, sizeof fl.email, "%s", ai.email);
    memcpy(fl.state, state, sizeof state);
    memcpy(fl.verifier, verifier, sizeof verifier);
    snprintf(fl.redirect, sizeof fl.redirect, "%s", redirect);
    fl.pid = pid;
    fl.fd = sv[0];
    pthread_mutex_unlock(&mu);
    explicit_bzero(verifier, sizeof verifier);
    explicit_bzero(state, sizeof state);
    WaitArg *wa = malloc(sizeof *wa);
    pthread_t t;
    pthread_attr_t pa;
    pthread_attr_init(&pa);
    pthread_attr_setdetachstate(&pa, PTHREAD_CREATE_DETACHED);
    if (wa) { wa->gen = gen; wa->fd = sv[0]; }
    if (!wa || pthread_create(&t, &pa, waiter, wa)) {
        pthread_attr_destroy(&pa);
        free(wa);
        mail_oauth_cancel(ai.id);
        close(sv[0]);
        snprintf(err, ecap, "helper");
        return -1;
    }
    pthread_attr_destroy(&pa);
    emit(ai.id, "browser", NULL, NULL);
    return 0;
}

/* ---- the refresh token in the keyring (docs/MAIL.md "OAuth", AGENTS.md lord-vault) ----
 * Its own item, owner "mail-oauth", service "mail-oauth:<id>", asked with vc_request_wait (wire kind VW_SREQ, which
 * no request JS writes can be). lord-vault keeps the "mail-oauth" owner sealed (vault/vmodel.h vm_owner_sealed): no
 * app's keyring request (Mail's included: its owner is "mail"), no request from JS, no admin or shared access, no
 * listing and no generic vault operation reaches it; lord-server's broker also refuses a "mail-oauth:" service from
 * any isolated app (sec/brokerkr.c). The item's account is a hash of what the token is bound to (the user and
 * the servers, oauth.h oauth_binding): after a change the old item no longer matches and the person signs in again. */
#define KR_OWNER  "mail-oauth"

/* "b1:" + SHA-256 hex of the binding */
static void bind_account(const MailAcctInfo *ai, char out[72]) {
    uint8_t h[32];
    sha256(ai->bind, strlen(ai->bind), h);
    static const char X[] = "0123456789abcdef";
    memcpy(out, "b1:", 3);
    for (int i = 0; i < 32; i++) { out[3 + 2 * i] = X[h[i] >> 4]; out[4 + 2 * i] = X[h[i] & 15]; }
    out[67] = 0;
}

/* 0 ok (the secret into *out when asked: malloc'd, wipe it), 1 not found, -2 locked, -3 no keyring, -1 anything else.
 * owner/service: KR_OWNER and "mail-oauth:<id>", or (only to delete it) Mail's password item, "mail" and "mail:<id>".
 * account NULL: any (kr-del). */
static int kr(const char *op, const char *owner, const char *service, const char *account, const char *label, const char *secret, char **out) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"op\":"); jb_str(&b, op);
    jb_raw(&b, ",\"owner\":"); jb_str(&b, owner);
    jb_raw(&b, ",\"service\":"); jb_str(&b, service);
    jb_raw(&b, ",\"account\":"); jb_str(&b, account ? account : "");
    if (secret) { jb_raw(&b, ",\"label\":"); jb_str(&b, label ? label : service); jb_raw(&b, ",\"secret\":"); jb_str(&b, secret); }
    jb_raw(&b, "}");
    char *rep = NULL;
    size_t rl = 0;
    int r = !b.oom && b.p ? vc_request_wait(b.p, b.n, &rep, &rl, KR_WAIT_MS) : -1;
    if (b.p) explicit_bzero(b.p, b.n);
    jb_free(&b);
    if (r || !rep) return -1;
    JDoc d;
    r = -1;
    if (!json_parse(rep, rl, &d, NULL, 0)) {
        const char *e = json_str(d.root, "error");
        if (json_bool(d.root, "ok", 0)) {
            r = 0;
            if (out) {
                const char *s = json_str(json_get(d.root, "item"), "secret");
                *out = s && *s && strlen(s) <= OAUTH_TOKEN_MAX ? strdup(s) : NULL;
                if (!*out) r = 1;
            }
        } else if (e) r = !strcmp(e, "locked") ? -2 : !strcmp(e, "no-keyring") ? -3 : !strcmp(e, "not-found") ? 1 : -1;
        json_free(&d);
    }
    explicit_bzero(rep, rl);
    free(rep);
    return r;
}

static void signin_service(const char *id, char out[64]) { snprintf(out, 64, KR_OWNER ":%s", id); }

/* every item of this service (one per binding at most, but an old one may be left): 0 none left, else kr's code */
static int kr_del_all(const char *owner, const char *service) {
    for (int i = 0; i < 16; i++) {
        int r = kr("kr-del", owner, service, NULL, NULL, NULL, NULL);
        if (r) return r == 1 ? 0 : r;
    }
    return -1;
}

/* a Microsoft sign-in account lord-server may keep or hand a token for (servers checked: oauth.h oauth_account_ok) */
static int signin_account(const char *id, MailAcctInfo *ai) {
    return !mail_account_info(id, ai) && !strcmp(ai->kind, "mail") && !strcmp(ai->auth, "oauth2") && !strcmp(ai->oauth, "microsoft") &&
           ai->servers_ok;
}

typedef struct { char acct[40]; char *secret; } KrJob;

static void *load_job(void *arg) {
    KrJob *k = arg;
    MailAcctInfo ai;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"acct\":"); jb_str(&b, k->acct);
    if (!signin_account(k->acct, &ai)) jb_raw(&b, ",\"keyring\":\"none\"}");
    else {
        char *tok = NULL, service[64], account[72];
        signin_service(ai.id, service);
        bind_account(&ai, account);
        int r = kr("kr-get", KR_OWNER, service, account, NULL, NULL, &tok);
        if (!r && tok) { jb_raw(&b, ",\"refresh\":"); jb_str(&b, tok); jb_raw(&b, "}"); explicit_bzero(tok, strlen(tok)); free(tok); }
        else jb_printf(&b, ",\"keyring\":\"%s\"}", r == 1 ? "none" : r == -2 ? "locked" : r == -3 ? "missing" : "error");
    }
    if (!b.oom && b.p) mail_send_private(MQ_TOKEN, b.p, b.n);
    if (b.p) explicit_bzero(b.p, b.n);
    jb_free(&b);
    free(k);
    return NULL;
}

static void *save_job(void *arg) {
    KrJob *k = arg;
    MailAcctInfo ai;
    int r = -1;
    if (signin_account(k->acct, &ai)) {
        char service[64], account[72], label[300];
        signin_service(ai.id, service);
        bind_account(&ai, account);
        snprintf(label, sizeof label, "Mail sign-in: %s", ai.email[0] ? ai.email : ai.id);
        /* one item per account: an older one (another binding) goes first */
        r = kr_del_all(KR_OWNER, service);
        if (!r) r = kr("kr-set", KR_OWNER, service, account, label, k->secret, NULL);
    }
    /* never the token itself in the log */
    if (r) fprintf(stderr, "lord-server: mail %s: the keyring did not keep the Microsoft sign-in (%d); it lasts this session only\n", k->acct, r);
    explicit_bzero(k->secret, strlen(k->secret));
    free(k->secret);
    free(k);
    return NULL;
}

/* mail_save_config made an item stale (mailc.h MAIL_FORGET_*): what = 1 the sign-in's item, 2 Mail's password item */
typedef struct { char acct[40]; int what; } ForgetJob;

static void *forget_job(void *arg) {
    ForgetJob *f = arg;
    char service[64];
    int r;
    if (f->what == MAIL_FORGET_SIGNIN) { signin_service(f->acct, service); r = kr_del_all(KR_OWNER, service); }
    else { snprintf(service, sizeof service, "mail:%s", f->acct); r = kr_del_all("mail", service); }
    /* locked or no keyring: the sign-in's item no longer matches the account (its binding), so it is never used */
    if (r && r != -2 && r != -3) fprintf(stderr, "lord-server: mail %s: could not remove a stale keyring item (%d)\n", f->acct, r);
    free(f);
    return NULL;
}

static void run_detached(void *(*fn)(void *), KrJob *k) {
    pthread_t t;
    pthread_attr_t pa;
    pthread_attr_init(&pa);
    pthread_attr_setdetachstate(&pa, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &pa, fn, k)) { if (k->secret) { explicit_bzero(k->secret, strlen(k->secret)); free(k->secret); } free(k); }
    pthread_attr_destroy(&pa);
}

static int valid_acct(const char *s) {
    if (!s || !*s || strlen(s) > 32) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) return 0;
    return 1;
}

void mail_oauth_reload(const char *acct) {
    if (!valid_acct(acct)) return;
    KrJob *k = calloc(1, sizeof *k);
    if (!k) return;
    snprintf(k->acct, sizeof k->acct, "%s", acct);
    run_detached(load_job, k);
}

static void on_need_token(const char *json, size_t len) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return;
    const char *a = json_str(d.root, "acct");
    if (valid_acct(a)) mail_oauth_reload(a);
    json_free(&d);
}

static void on_forget(const char *acct, int what) {
    if (!valid_acct(acct) || (what != MAIL_FORGET_SIGNIN && what != MAIL_FORGET_PASSWORD)) return;
    ForgetJob *f = calloc(1, sizeof *f);
    if (!f) return;
    snprintf(f->acct, sizeof f->acct, "%s", acct);
    f->what = what;
    pthread_t t;
    pthread_attr_t pa;
    pthread_attr_init(&pa);
    pthread_attr_setdetachstate(&pa, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &pa, forget_job, f)) free(f);
    pthread_attr_destroy(&pa);
}

static void on_secret(const char *json, size_t len) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return;
    const char *a = json_str(d.root, "acct"), *s = json_str(d.root, "refresh");
    if (valid_acct(a) && s && *s && strlen(s) <= OAUTH_TOKEN_MAX) {
        KrJob *k = calloc(1, sizeof *k);
        if (k) {
            snprintf(k->acct, sizeof k->acct, "%s", a);
            k->secret = strdup(s);
            if (k->secret) run_detached(save_job, k); else free(k);
        }
    }
    /* the parsed copy of the token */
    if (s) explicit_bzero((char *)s, strlen(s));
    json_free(&d);
}

void mail_oauth_init(void) {
    if (inited) return;
    inited = 1;
    mail_set_oauth_hooks(on_need_token, on_secret, on_forget);
    mailkeys_init();                    /* Mail's keys (mailkeys.c): their hooks too */
}
