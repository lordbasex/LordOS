/* oauthm.c — lord-maild's Microsoft sign-in (docs/MAIL.md "OAuth"): the code exchange and the refreshes against the
 * fixed token endpoint (oauth.h), over HTTPS through a connection lord-server makes (MR_CONNECT; lord-server allows
 * login.microsoftonline.com:443 only while an account uses it). The access token lives in memory only; the refresh
 * token too, and lord-server keeps it in its own sealed keyring item (MR_SECRET; mailoauth.c) and hands it back after
 * a restart (MR_NEED_TOKEN → MQ_TOKEN). Tokens only go to Microsoft's servers (oauth.h oauth_ms_server_ok). Neither
 * ever goes to JS; nothing here logs a token, a code or a verifier. */
#include "maild.h"
#include "oauth.h"
#include "oauthnet.h"
#include "proto.h"
#include "graph.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t omu = PTHREAD_MUTEX_INITIALIZER;     /* one token call at a time (IMAP and SMTP may both want one) */

static void wipe_free(char *s) { if (s) { explicit_bzero(s, strlen(s)); free(s); } }

static void send_private(uint32_t op, JBuf *b) {
    if (!b->oom && b->p) channel_send(op, b->p, b->n);
    if (b->p) explicit_bzero(b->p, b->n);
    jb_free(b);
}

static void ask_token(Account *a) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"acct\":"); jb_str(&b, a->id); jb_raw(&b, "}");
    send_private(MR_NEED_TOKEN, &b);
}

static void keep_refresh(Account *a, const char *rt) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"refresh\":"); jb_str(&b, rt);
    jb_raw(&b, "}");
    send_private(MR_SECRET, &b);
}

static void oauth_event(const char *acct, const char *phase, const char *error, const char *code) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"oauth\",\"acct\":"); jb_str(&b, acct);
    jb_raw(&b, ",\"phase\":"); jb_str(&b, phase);
    jb_raw(&b, ",\"error\":"); jb_str(&b, error ? error : "");
    jb_raw(&b, ",\"code\":"); jb_str(&b, code ? code : "");
    jb_raw(&b, "}");
    send_event(&b);
}

void oauth_forget(Account *a) {
    wipe_free(a->refresh);
    wipe_free(a->access);
    wipe_free(a->graph_access);
    a->refresh = a->access = a->graph_access = NULL;
    a->access_exp = a->graph_exp = 0;
}

/* POST body to the token endpoint: 0 tokens, 1 an error answer, -1 network */
static int token_call(const char *body, size_t blen, OauthTok *t, char *err, size_t ecap) {
    char why[64];
    int fd = net_connect(OAUTH_MS_HOST, 443, why, sizeof why);
    if (fd < 0) { snprintf(err, ecap, "%s", why); memset(t, 0, sizeof *t); return -1; }
    Conn *c = conn_new(fd, OAUTH_MS_HOST, 30000);
    if (!c) { close(fd); snprintf(err, ecap, "memory"); memset(t, 0, sizeof *t); return -1; }
    TlsInfo ti;
    if (conn_tls(c, NULL, &ti)) { snprintf(err, ecap, "%s", ti.code ? "cert" : "tls"); conn_close(c); memset(t, 0, sizeof *t); return -1; }
    int r = oauth_token_http(c, OAUTH_MS_HOST, OAUTH_MS_TOKEN_PATH, body, blen, t, err, ecap);
    conn_close(c);
    return r;
}

static int64_t now_s(void) { return (int64_t)time(NULL); }

/* the access token we hold, when it is still good and isn't the one that failed (G held) */
static char *usable(Account *a, const char *failed) {
    if (!a->access || a->access_exp <= now_s() + 60 || (failed && !strcmp(a->access, failed))) return NULL;
    return strdup(a->access);
}

int oauth_access(Account *a, const char *failed, char **tok, char *err, size_t ecap) {
    *tok = NULL;
    pthread_mutex_lock(&G);
    char *t = usable(a, failed);
    char *rt = a->refresh ? strdup(a->refresh) : NULL;
    int st = a->token_state;
    if (!t && !rt && st == OT_NONE) a->token_state = OT_ASKED;
    pthread_mutex_unlock(&G);
    if (t) { wipe_free(rt); *tok = t; return 0; }
    if (!rt) {
        if (st == OT_NONE) ask_token(a);
        snprintf(err, ecap, st == OT_MISSING ? "oauth-signin" : "oauth-wait");
        return st == OT_MISSING ? -2 : -4;
    }
    pthread_mutex_lock(&omu);
    /* another thread may have refreshed it while we waited */
    pthread_mutex_lock(&G);
    t = usable(a, failed);
    pthread_mutex_unlock(&G);
    if (t) { pthread_mutex_unlock(&omu); wipe_free(rt); *tok = t; return 0; }
    size_t bl;
    char *body = oauth_form_refresh(rt, &bl);
    OauthTok tk;
    int r = body ? token_call(body, bl, &tk, err, ecap) : -1;
    if (body) { explicit_bzero(body, bl); free(body); }
    int out = -1;
    if (r == 0) {
        pthread_mutex_lock(&G);
        wipe_free(a->access);
        a->access = tk.access;
        tk.access = NULL;
        a->access_exp = now_s() + tk.expires_in;
        int rotated = tk.refresh && strcmp(tk.refresh, rt);
        if (rotated) { wipe_free(a->refresh); a->refresh = strdup(tk.refresh); }
        *tok = strdup(a->access);
        pthread_mutex_unlock(&G);
        if (rotated) keep_refresh(a, tk.refresh);
        out = *tok ? 0 : -1;
    } else if (r == 1) {
        const char *kind = oauth_error_kind(tk.error, tk.aadsts);
        if (!strcmp(kind, "signin") || !strcmp(kind, "admin") || !strcmp(kind, "denied")) {
            /* the grant is gone (revoked, expired, password changed) or the organization withdrew its approval */
            pthread_mutex_lock(&G);
            oauth_forget(a);
            a->token_state = OT_MISSING;
            pthread_mutex_unlock(&G);
            snprintf(err, ecap, "oauth-%s", !strcmp(kind, "admin") ? "admin" : "signin");
            JBuf b;
            jb_init(&b);
            jb_raw(&b, "{\"ev\":\"auth-failed\",\"acct\":"); jb_str(&b, a->id);
            jb_raw(&b, ",\"oauth\":true,\"kind\":"); jb_str(&b, !strcmp(kind, "admin") ? "admin" : "signin");
            jb_raw(&b, ",\"code\":"); jb_str(&b, tk.aadsts);
            jb_raw(&b, "}");
            send_event(&b);
            out = -2;
        } else { snprintf(err, ecap, "oauth: %s", tk.error); out = -1; }
    }
    oauth_tok_free(&tk);
    pthread_mutex_unlock(&omu);
    wipe_free(rt);
    return out;
}

/* ---- Microsoft Graph (graph.c, Mail roadmap stage 5): the same refresh token, Graph's scopes ---- */

static void graph_event(Account *a, const char *state, const char *code) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"graph\",\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"state\":"); jb_str(&b, state);
    jb_raw(&b, ",\"code\":"); jb_str(&b, code ? code : "");
    jb_raw(&b, "}");
    send_event(&b);
}

static char *graph_usable(Account *a, const char *failed) {
    if (!a->graph_access || a->graph_exp <= now_s() + 60 || (failed && !strcmp(a->graph_access, failed))) return NULL;
    return strdup(a->graph_access);
}

int oauth_graph_access(Account *a, const char *failed, char **tok, char *err, size_t ecap) {
    *tok = NULL;
    pthread_mutex_lock(&G);
    char *t = graph_usable(a, failed);
    char *rt = a->refresh ? strdup(a->refresh) : NULL;
    int st = a->token_state, gs = a->graph_state;
    if (!t && !rt && st == OT_NONE) a->token_state = OT_ASKED;
    pthread_mutex_unlock(&G);
    if (t) { wipe_free(rt); *tok = t; return 0; }
    if (!rt) {
        if (st == OT_NONE) ask_token(a);
        snprintf(err, ecap, st == OT_MISSING ? "oauth-signin" : "oauth-wait");
        return st == OT_MISSING ? -2 : -4;
    }
    /* the person hasn't consented to Graph yet (or the organization didn't approve it): no request until a new sign-in,
     * which brings a new refresh token (oauth_on_code clears the state) */
    if (gs != GRAPH_OK) { wipe_free(rt); snprintf(err, ecap, gs == GRAPH_ADMIN ? "graph-admin" : "graph-consent"); return -2; }
    pthread_mutex_lock(&omu);
    pthread_mutex_lock(&G);
    t = graph_usable(a, failed);
    pthread_mutex_unlock(&G);
    if (t) { pthread_mutex_unlock(&omu); wipe_free(rt); *tok = t; return 0; }
    size_t bl;
    char *body = oauth_form_refresh_graph(rt, &bl);
    OauthTok tk;
    int r = body ? token_call(body, bl, &tk, err, ecap) : -1;
    if (!body) memset(&tk, 0, sizeof tk);
    if (body) { explicit_bzero(body, bl); free(body); }
    int out = -1;
    if (r == 0) {
        pthread_mutex_lock(&G);
        wipe_free(a->graph_access);
        a->graph_access = tk.access;
        tk.access = NULL;
        a->graph_exp = now_s() + tk.expires_in;
        int rotated = tk.refresh && a->refresh && strcmp(tk.refresh, a->refresh);
        if (rotated) { wipe_free(a->refresh); a->refresh = strdup(tk.refresh); }
        *tok = a->graph_access ? strdup(a->graph_access) : NULL;
        pthread_mutex_unlock(&G);
        if (rotated) keep_refresh(a, tk.refresh);
        out = *tok ? 0 : -1;
    } else if (r == 1) {
        const char *kind = oauth_error_kind(tk.error, tk.aadsts);
        if (!strcmp(kind, "signin") || !strcmp(kind, "admin") || !strcmp(kind, "denied")) {
            /* Graph only: the mailbox's own token is untouched (IMAP and SMTP say for themselves when the grant is gone) */
            int admin = !strcmp(kind, "admin") && strcmp(tk.error, "consent_required") && strcmp(tk.aadsts, "AADSTS65001");
            pthread_mutex_lock(&G);
            a->graph_state = admin ? GRAPH_ADMIN : GRAPH_CONSENT;
            pthread_mutex_unlock(&G);
            graph_event(a, admin ? "admin" : "consent", tk.aadsts);
            snprintf(err, ecap, admin ? "graph-admin" : "graph-consent");
            out = -2;
        } else snprintf(err, ecap, "oauth: %s", tk.error);
    }
    oauth_tok_free(&tk);
    pthread_mutex_unlock(&omu);
    wipe_free(rt);
    return out;
}

void oauth_mailbox_refused(Account *a, const char *what, const char *text) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"auth-failed\",\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"oauth\":true,\"kind\":\"mailbox\",\"what\":"); jb_str(&b, what);
    jb_raw(&b, ",\"detail\":"); jb_str(&b, text ? text : "");
    jb_raw(&b, "}");
    send_event(&b);
}

void oauth_on_token(const JVal *args) {
    Account *a = acct_get(json_str(args, "acct"));
    if (!a || strcmp(a->auth, "oauth2")) return;
    const char *rt = json_str(args, "refresh"), *kr = json_str(args, "keyring");
    if (rt && *rt && strlen(rt) <= OAUTH_TOKEN_MAX) {
        pthread_mutex_lock(&G);
        if (!a->refresh) a->refresh = strdup(rt);
        a->token_state = OT_NONE;
        pthread_mutex_unlock(&G);
        Job *j = job_new(J_SYNC_ALL, 0, 1);
        if (j) job_push(a, j);
        graph_wake();
        return;
    }
    const char *k = kr && (!strcmp(kr, "locked") || !strcmp(kr, "missing") || !strcmp(kr, "error")) ? kr : "none";
    pthread_mutex_lock(&G);
    if (a->refresh) { pthread_mutex_unlock(&G); return; }   /* a sign-in finished meanwhile: the keyring's answer is old */
    /* locked: a later MQ_TOKEN (the session asks again once the keyring opens) brings it */
    a->token_state = !strcmp(k, "none") ? OT_MISSING : OT_NONE;
    pthread_mutex_unlock(&G);
    acct_status(a, "auth", !strcmp(k, "none") ? "oauth-signin" : "oauth-keyring");
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"need-auth\",\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"oauth\":true,\"keyring\":"); jb_str(&b, k);
    jb_raw(&b, "}");
    send_event(&b);
}

typedef struct { char acct[40]; char *code, *verifier, *redirect; } Exch;

static void *exchange(void *arg) {
    Exch *x = arg;
    size_t bl;
    char *body = oauth_form_code(x->code, x->verifier, x->redirect, &bl);
    OauthTok tk;
    char err[96] = "";
    int r = body ? token_call(body, bl, &tk, err, sizeof err) : -1;
    if (!body) memset(&tk, 0, sizeof tk);
    if (body) { explicit_bzero(body, bl); free(body); }
    Account *a = acct_get(x->acct);
    if (r == 0 && (!tk.refresh || !a || strcmp(a->auth, "oauth2"))) r = -3;
    if (r == 0) {
        pthread_mutex_lock(&G);
        oauth_forget(a);
        a->access = tk.access;
        a->refresh = tk.refresh;
        tk.access = tk.refresh = NULL;
        a->access_exp = now_s() + tk.expires_in;
        a->token_state = OT_NONE;
        a->graph_state = GRAPH_OK;               /* a new sign-in: Graph is asked again (the person may have consented now) */
        char *keep = strdup(a->refresh);
        pthread_mutex_unlock(&G);
        if (keep) { keep_refresh(a, keep); wipe_free(keep); }
        oauth_event(x->acct, "done", NULL, NULL);
        Job *j = job_new(J_SYNC_ALL, 0, 1);
        if (j) job_push(a, j);
        graph_wake();                            /* Graph too, with the new consent */
    } else if (r == 1) oauth_event(x->acct, "error", oauth_error_kind(tk.error, tk.aadsts), tk.aadsts);
    else oauth_event(x->acct, "error", r == -3 ? "error" : "network", NULL);
    oauth_tok_free(&tk);
    wipe_free(x->code);
    wipe_free(x->verifier);
    free(x->redirect);
    free(x);
    return NULL;
}

void oauth_on_code(const JVal *args) {
    const char *acct = json_str(args, "acct"), *code = json_str(args, "code"), *ver = json_str(args, "verifier"), *red = json_str(args, "redirect");
    Account *a = acct_get(acct);
    if (!a || strcmp(a->auth, "oauth2") || !code || !ver || !red || strncmp(red, "http://localhost:", 17)) {
        if (acct) oauth_event(acct, "error", "error", NULL);
        return;
    }
    Exch *x = calloc(1, sizeof *x);
    if (!x) return;
    snprintf(x->acct, sizeof x->acct, "%s", a->id);
    x->code = strdup(code);
    x->verifier = strdup(ver);
    x->redirect = strdup(red);
    pthread_t t;
    if (!x->code || !x->verifier || !x->redirect || pthread_create(&t, NULL, exchange, x)) {
        wipe_free(x->code); wipe_free(x->verifier); free(x->redirect); free(x);
        oauth_event(acct, "error", "error", NULL);
        return;
    }
    pthread_detach(t);
}
