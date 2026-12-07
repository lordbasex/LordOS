/* smtp.c — composing (MIME) and sending (SMTP submission) for lord-maild (see maild.h).
 *
 * Messages are built by compose.c, never by JS (headers encoded, bodies quoted-printable, attachments and
 * inline images base64 from the fds lord-server opened for the files the user picked). Submission is on 465 (implicit TLS) or 587 (STARTTLS, required), with AUTH PLAIN
 * or LOGIN, or AUTH XOAUTH2 for a Microsoft sign-in account (oauth.h, oauthm.c). One sender thread serves every account, plus the "send later" outbox and the follow-ups
 * (outboxd.c). */
#include "maild.h"
#include "mime.h"
#include "oauth.h"
#include "compose.h"
#include "outbox.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* a signature image from our own cache (compose.h; the id is validated there) */
static char *sig_load(const char *id, size_t *n, void *u) {
    (void)u;
    char rel[64];
    if (!sigimg_id_ok(id)) return NULL;
    snprintf(rel, sizeof rel, "sigimg/%s", id);
    return fs_read(rel, n, SIGIMG_MAX_BYTES);
}

char *compose_message_n(Account *a, const JVal *m, int *fds, int nfds, size_t *olen, char *msgid, size_t mcap, int *natt, char *err, size_t ecap) {
    pthread_mutex_lock(&G);
    char name[160], email[256];
    snprintf(name, sizeof name, "%s", a->full_name);
    snprintf(email, sizeof email, "%s", a->email);
    /* an identity (Mail stage 7): only one of the account's own aliases from the accounts file */
    const char *want = json_str(m, "fromEmail");
    for (const char *l = a->aliases; want && *want && *l;) {
        const char *tab = strchr(l, '\t'), *nl = tab ? strchr(tab, '\n') : NULL;
        if (!tab || !nl) break;
        if ((size_t)(nl - tab - 1) == strlen(want) && !strncasecmp(tab + 1, want, strlen(want))) {
            snprintf(name, sizeof name, "%.*s", (int)(tab - l), l);
            snprintf(email, sizeof email, "%.*s", (int)(nl - tab - 1), tab + 1);
            break;
        }
        l = nl + 1;
    }
    pthread_mutex_unlock(&G);
    return compose_build(name, email, m, fds, nfds, sig_load, NULL, time(NULL), olen, msgid, mcap, natt, err, ecap);
}

char *compose_message(Account *a, const JVal *m, int *fds, int nfds, size_t *olen, char *msgid, size_t mcap, char *err, size_t ecap) {
    return compose_message_n(a, m, fds, nfds, olen, msgid, mcap, NULL, err, ecap);
}

/* ---- SMTP ---- */

static int smtp_reply(Conn *c, char *text, size_t tcap, char *caps, size_t ccap) {
    int code = -1;
    if (caps && ccap) caps[0] = 0;
    for (int n = 0; n < 100; n++) {
        size_t l;
        char *line = conn_line(c, &l, 4096);
        if (!line) return -1;
        if (l < 4) { free(line); return -1; }
        code = atoi(line);
        if (caps && ccap && strlen(caps) + l + 1 < ccap) strcat(caps, line + 4);
        int more = line[3] == '-';
        if (!more && text) { snprintf(text, tcap, "%s", line + 4); for (char *p = text; *p; p++) if (*p == '\r' || *p == '\n') *p = 0; }
        free(line);
        if (!more) break;
    }
    return code;
}

static int smtp_cmd(Conn *c, char *text, size_t tcap, const char *fmt, const char *arg) {
    if (conn_printf(c, fmt, arg ? arg : "") || conn_write(c, "\r\n", 2)) return -1;
    return smtp_reply(c, text, tcap, NULL, 0);
}

/* XOAUTH2 over this connection (oauth.h xo_smtp) */
static int xs_send(void *u, const char *s, size_t n) { return conn_write((Conn *)u, s, n); }
static char *xs_line(void *u, size_t *n) { return conn_line((Conn *)u, n, 4096); }
static int smtp_xoauth2(Conn *c, const char *user, const char *token, char *text, size_t tcap) {
    size_t bl;
    char *blob = xoauth2_blob(user, token, &bl);
    if (!blob) { snprintf(text, tcap, "bad token"); return 1; }
    char ej[256];
    XoIo io = { c, xs_send, xs_line };
    int r = xo_smtp(&io, blob, text, tcap, ej, sizeof ej);
    explicit_bzero(blob, bl);
    free(blob);
    return r;
}

/* Microsoft sign-in: the bearer token only goes to Microsoft's SMTP servers over STARTTLS (required) with the system's
 * certificate check (oauth.h oauth_ms_server_ok; no certificate trusted by hand). Checked before the token is fetched
 * and again right before AUTH XOAUTH2. */
static int oauth_server_ok(const Server *s, const char *pin) {
    return s->sec == SEC_STARTTLS && !pin[0] && oauth_ms_server_ok(1, s->host, s->port, OAUTH_TLS_STARTTLS);
}

static int smtp_send_dsn(Account *a, const char *from, const char **rcpt, int nrcpt, const char *msg, size_t len, int dsn, char *err, size_t ecap);

int smtp_send(Account *a, const char *from, const char **rcpt, int nrcpt, const char *msg, size_t len, char *err, size_t ecap) {
    return smtp_send_dsn(a, from, rcpt, nrcpt, msg, len, 0, err, ecap);
}

/* dsn: the person asked for a delivery receipt. Where the server offers DSN (RFC 3461) every recipient gets
 * NOTIFY=SUCCESS,FAILURE,DELAY and the report returns the headers only; where it doesn't, the message goes as usual. */
static int smtp_send_dsn(Account *a, const char *from, const char **rcpt, int nrcpt, const char *msg, size_t len, int dsn, char *err, size_t ecap) {
    int oauth = !strcmp(a->auth, "oauth2");
    pthread_mutex_lock(&G);
    char *pw = !oauth && a->password ? strdup(a->password) : NULL;
    Server s = a->smtp;
    char pin[96];
    snprintf(pin, sizeof pin, "%s", a->pin_smtp);
    pthread_mutex_unlock(&G);
    if (oauth) {
        if (!oauth_server_ok(&s, pin)) { snprintf(err, ecap, "oauth-server"); return -2; }
        int t = oauth_access(a, NULL, &pw, err, ecap);
        if (t) return t == -1 ? -1 : -2;
    }
    if (!pw) { snprintf(err, ecap, "no-password"); return -2; }
    if (s.sec == SEC_NONE || !s.host[0]) { free(pw); snprintf(err, ecap, s.host[0] ? "insecure" : "no SMTP server"); return -1; }
    TlsInfo ti;
    char why[64], text[512], caps[4096];
    Conn *c = open_conn(a->id, 1, s.host, s.port, s.sec == SEC_SSL, pin, &ti, why, sizeof why);
    if (!c) { free(pw); snprintf(err, ecap, "%s", why); return -1; }
    int r = -1;
    if (smtp_reply(c, text, sizeof text, NULL, 0) != 220) { snprintf(err, ecap, "greeting: %s", text); goto out; }
    if (smtp_cmd(c, text, sizeof text, "EHLO %s", "lordos") != 250) { snprintf(err, ecap, "EHLO: %s", text); goto out; }
    /* EHLO again to read the capabilities (the first reply already went by) */
    conn_printf(c, "EHLO lordos\r\n");
    if (smtp_reply(c, text, sizeof text, caps, sizeof caps) != 250) { snprintf(err, ecap, "EHLO: %s", text); goto out; }
    if (s.sec == SEC_STARTTLS) {
        if (!strcasestr(caps, "STARTTLS")) { snprintf(err, ecap, "no-starttls"); goto out; }
        if (smtp_cmd(c, text, sizeof text, "STARTTLS%s", "") != 220) { snprintf(err, ecap, "STARTTLS: %s", text); goto out; }
        if (conn_tls(c, pin, &ti)) {
            snprintf(err, ecap, "%s", ti.code ? "cert" : "tls");
            if (ti.code) {
                JBuf b;
                jb_init(&b);
                jb_raw(&b, "{\"ev\":\"cert\",\"acct\":"); jb_str(&b, a->id);
                jb_raw(&b, ",\"host\":"); jb_str(&b, s.host);
                jb_printf(&b, ",\"port\":%d,\"smtp\":true,\"reason\":", s.port); jb_str(&b, ti.reason);
                jb_raw(&b, ",\"subject\":"); jb_str(&b, ti.subject);
                jb_raw(&b, ",\"issuer\":"); jb_str(&b, ti.issuer);
                jb_raw(&b, ",\"sha256\":"); jb_str(&b, ti.sha256);
                jb_raw(&b, "}");
                send_event(&b);
            }
            goto out;
        }
        conn_printf(c, "EHLO lordos\r\n");
        if (smtp_reply(c, text, sizeof text, caps, sizeof caps) != 250) { snprintf(err, ecap, "EHLO: %s", text); goto out; }
    }
    if (oauth) {
        /* the connection went through STARTTLS above (SEC_STARTTLS is required here) */
        if (!oauth_server_ok(&s, pin)) { snprintf(err, ecap, "oauth-server"); r = -2; goto out; }
        int x = smtp_xoauth2(c, a->user, pw, text, sizeof text);
        if (x == 1) {
            /* refused: once more with a fresh token, on the same connection */
            char *t2 = NULL;
            int t = oauth_access(a, pw, &t2, err, ecap);
            if (t) { r = t == -1 ? -1 : -2; goto out; }
            explicit_bzero(pw, strlen(pw));
            free(pw);
            pw = t2;
            x = smtp_xoauth2(c, a->user, pw, text, sizeof text);
        }
        if (x) {
            if (x > 0) { snprintf(err, ecap, "oauth-mailbox: %s", text); oauth_mailbox_refused(a, "smtp", text); r = -2; }
            else snprintf(err, ecap, "auth: %s", text);
            goto out;
        }
    } else
    /* AUTH PLAIN (or LOGIN) */
    {
        size_t ul = strlen(a->user), pl = strlen(pw);
        int code;
        if (strcasestr(caps, "PLAIN") || !strcasestr(caps, "LOGIN")) {
            unsigned char *raw = malloc(ul + pl + 3);
            if (!raw) goto out;
            raw[0] = 0; memcpy(raw + 1, a->user, ul); raw[1 + ul] = 0; memcpy(raw + 2 + ul, pw, pl);
            size_t el;
            char *e = b64_encode(raw, ul + pl + 2, 0, &el);
            explicit_bzero(raw, ul + pl + 2);
            free(raw);
            if (!e) goto out;
            code = smtp_cmd(c, text, sizeof text, "AUTH PLAIN %s", e);
            explicit_bzero(e, el);
            free(e);
        } else {
            size_t el;
            code = smtp_cmd(c, text, sizeof text, "AUTH LOGIN%s", "");
            if (code == 334) { char *e = b64_encode((const unsigned char *)a->user, ul, 0, &el); code = e ? smtp_cmd(c, text, sizeof text, "%s", e) : -1; free(e); }
            if (code == 334) { char *e = b64_encode((const unsigned char *)pw, pl, 0, &el); code = e ? smtp_cmd(c, text, sizeof text, "%s", e) : -1; if (e) { explicit_bzero(e, el); free(e); } }
        }
        if (code != 235) { snprintf(err, ecap, "auth: %s", text); r = -2; goto out; }
    }
    if (!msg) { r = 0; goto out; }          /* a login test */
    {
        char line[600];
        int use_dsn = dsn && compose_smtp_cap(caps, "DSN");
        snprintf(line, sizeof line, "MAIL FROM:<%s>%s", from, use_dsn ? " RET=HDRS" : "");
        if (smtp_cmd(c, text, sizeof text, "%s", line) != 250) { snprintf(err, ecap, "MAIL FROM: %s", text); goto out; }
        int okr = 0;
        for (int i = 0; i < nrcpt; i++) {
            snprintf(line, sizeof line, "RCPT TO:<%s>%s", rcpt[i], use_dsn ? " NOTIFY=SUCCESS,FAILURE,DELAY" : "");
            int code = smtp_cmd(c, text, sizeof text, "%s", line);
            if (code == 250 || code == 251) okr++;
            else { snprintf(err, ecap, "%s: %s", rcpt[i], text); goto out; }
        }
        if (!okr) { snprintf(err, ecap, "no recipients"); goto out; }
        if (smtp_cmd(c, text, sizeof text, "DATA%s", "") != 354) { snprintf(err, ecap, "DATA: %s", text); goto out; }
        /* dot-stuffing, CRLF line ends */
        JBuf d;
        jb_init(&d);
        int bol = 1;
        for (size_t i = 0; i < len; i++) {
            char ch = msg[i];
            if (bol && ch == '.') jb_raw(&d, ".");
            if (ch == '\n' && (i == 0 || msg[i - 1] != '\r')) jb_raw(&d, "\r");
            char t[2] = { ch, 0 };
            if (ch) jb_raw(&d, t);
            bol = ch == '\n';
        }
        if (!bol) jb_raw(&d, "\r\n");
        jb_raw(&d, ".\r\n");
        int w = d.oom ? -1 : conn_write(c, d.p, d.n);
        jb_free(&d);
        if (w || smtp_reply(c, text, sizeof text, NULL, 0) != 250) { snprintf(err, ecap, "send: %s", text); goto out; }
        r = 0;
    }
out:
    if (pw) { explicit_bzero(pw, strlen(pw)); free(pw); }
    conn_printf(c, "QUIT\r\n");
    conn_close(c);
    return r;
}

/* ---- the sender ---- */

static pthread_mutex_t smu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t scv = PTHREAD_COND_INITIALIZER;
static Job *squeue;
static int swake;

void sender_queue(Job *j) {
    pthread_mutex_lock(&smu);
    Job **p = &squeue;
    while (*p) p = &(*p)->next;
    j->next = NULL;
    *p = j;
    pthread_cond_signal(&scv);
    pthread_mutex_unlock(&smu);
}

/* the outbox or a password changed: look at the outbox again now */
void sender_wake(void) {
    pthread_mutex_lock(&smu);
    swake = 1;
    pthread_cond_signal(&scv);
    pthread_mutex_unlock(&smu);
}

void sent_event(const char *acct, const char *msgid, const char *subject, int later) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"sent\",\"acct\":"); jb_str(&b, acct);
    jb_raw(&b, ",\"msgid\":"); jb_str(&b, msgid);
    jb_raw(&b, ",\"subject\":"); jb_str(&b, subject ? subject : "");
    jb_printf(&b, ",\"later\":%s}", later ? "true" : "false");
    send_event(&b);
}

/* Envelope + raw message → SMTP, then the copy in Sent, the \Answered / $Forwarded flag and the draft removed. m is the
 * send request or an outbox entry's env (outbox.c keeps the same fields). */
int mail_deliver(Account *a, const JVal *m, const char *raw, size_t rl, char *err, size_t ecap) {
    const char *rcpt[300];
    int nr = 0;
    const char *lists[] = { "to", "cc", "bcc" };
    for (int l = 0; l < 3; l++) {
        const JVal *arr = json_get(m, lists[l]);
        for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x && nr < 300; x = x->next) {
            const char *e = json_str(x, "email");
            if (compose_email_ok(e)) rcpt[nr++] = e;
        }
    }
    if (!nr) { snprintf(err, ecap, "no recipients"); return -1; }
    char from[256];
    pthread_mutex_lock(&G);
    snprintf(from, sizeof from, "%s", a->email);
    pthread_mutex_unlock(&G);
    int r = smtp_send_dsn(a, from, rcpt, nr, raw, rl, compose_wants_dsn(m), err, ecap);
    if (r) return r;
    if (!a->sent_saved && !json_bool(m, "noSent", 0)) imap_append_sent(a, raw, rl);
    /* the message we answered or forwarded */
    const JVal *orig = json_get(m, "original");
    double ou = json_num(orig, "uid", 0);
    if (orig && json_str(orig, "folder") && ou >= 1 && ou <= 4294967295.0) {
        JBuf fj;
        jb_init(&fj);
        jb_printf(&fj, "{\"add\":[\"%s\"]}", json_bool(orig, "forward", 0) ? "forwarded" : "answered");
        Job *j = job_new(J_FLAGS, 0, 6);
        if (j && !fj.oom) {
            snprintf(j->folder, sizeof j->folder, "%s", json_str(orig, "folder"));
            j->uids = malloc(sizeof *j->uids);
            if (j->uids) { j->uids[0] = (uint32_t)ou; j->nuids = 1; }
            j->arg = fj.p; j->arglen = fj.n;
            Account *oa = acct_get(json_str(orig, "acct"));
            job_push(oa ? oa : a, j);
        } else { jb_free(&fj); job_free(j); }
    }
    /* the draft it came from */
    double du = json_num(m, "draftUid", 0);
    if (du >= 1 && du <= 4294967295.0 && json_str(m, "draftFolder")) {
        Job *j = job_new(J_DELETE, 0, 6);
        if (j) {
            snprintf(j->folder, sizeof j->folder, "%s", json_str(m, "draftFolder"));
            j->uids = malloc(sizeof *j->uids);
            if (j->uids) { j->uids[0] = (uint32_t)du; j->nuids = 1; }
            j->arg = strdup("{\"permanent\":true}");
            j->arglen = j->arg ? strlen(j->arg) : 0;
            job_push(a, j);
        }
    }
    return 0;
}

/* One send request: refused, delivered now, or kept in the outbox (send later; Undo send with hold). */
static void send_job(Job *j, Account *a, const JVal *m) {
    char err[300] = "", msgid[300] = "";
    double now = now_ms();
    const JVal *atv = json_get(m, "sendAt");
    if (atv && atv->type == J_NULL) atv = NULL;
    double at = atv && atv->type == J_NUM ? atv->num : 0;
    int hold = json_bool(m, "hold", 0);
    if (atv && (atv->type != J_NUM || !isfinite(at) || at < 0 || at > now + OUTBOX_AHEAD_MS)) { reply_err(j->req, "bad-time", ""); return; }
    const JVal *src = json_get(m, "src");
    if (src && src->type != J_OBJ && src->type != J_NULL) { reply_err(j->req, "bad-src", ""); return; }
    const JVal *fu = json_get(m, "followUp");
    double due;
    int resend;
    if (fu && fu->type != J_NULL && followup_req_ok(fu, now, &due, &resend)) { reply_err(j->req, "bad-followup", ""); return; }
    size_t rl;
    int natt = 0;
    char *raw = compose_message_n(a, m, j->fds, j->nfds, &rl, msgid, sizeof msgid, &natt, err, sizeof err);
    if (!raw) { reply_err(j->req, "compose", err); return; }
    /* signed and/or encrypted now, at Send (cryptod.c): what is kept for later is already the final message */
    if (crypto_transform(a, m, &raw, &rl, err, sizeof err)) { free(raw); reply_err(j->req, "crypto", err); return; }
    if (hold || at > now + 20000) {
        if (at < 1) at = now;
        int id = -1;
        int r = outbox_put(a, m, raw, rl, msgid, floor(at), hold, natt, &id);
        if (r == -2) reply_err(j->req, "src-too-big", "");
        else if (r == -3) reply_err(j->req, "bad-src", "");
        else if (r == -4) reply_err(j->req, "outbox-full", "");
        else if (r) reply_err(j->req, "outbox", "");
        else { JBuf b; jb_init(&b); jb_raw(&b, "{\"ok\":true,\"scheduled\":true,\"msgid\":"); jb_str(&b, msgid); jb_printf(&b, ",\"id\":%d}", id); reply_done(j->req, &b); }
    } else {
        int r = mail_deliver(a, m, raw, rl, err, sizeof err);
        if (r) reply_err(j->req, r == -2 ? "auth" : "smtp", err);
        else { JBuf b; jb_init(&b); jb_raw(&b, "{\"ok\":true,\"msgid\":"); jb_str(&b, msgid); jb_raw(&b, "}"); reply_done(j->req, &b); }
        if (!r) {
            sent_event(a->id, msgid, json_str(m, "subject"), 0);
            followup_record(a, msgid, m, raw, rl);
        }
    }
    free(raw);
}

static void *sender(void *arg) {
    (void)arg;
    /* right at the start: mail scheduled while the computer was off goes out now */
    double next = outbox_run();
    followup_run();
    time_t last_fu = time(NULL);
    for (;;) {
        pthread_mutex_lock(&smu);
        if (!squeue && !swake) {
            /* until the earliest entry is due: at least 1 s, at most 30 s */
            double wait = 30000;
            if (next > 0) { wait = next - now_ms(); if (wait < 1000) wait = 1000; if (wait > 30000) wait = 30000; }
            struct timespec dl;
            clock_gettime(CLOCK_REALTIME, &dl);
            long long ns = (long long)dl.tv_nsec + (long long)(wait * 1e6);
            dl.tv_sec += (time_t)(ns / 1000000000LL);
            dl.tv_nsec = (long)(ns % 1000000000LL);
            while (!squeue && !swake) if (pthread_cond_timedwait(&scv, &smu, &dl) == ETIMEDOUT) break;
        }
        Job *j = squeue;
        if (j) squeue = j->next;
        else swake = 0;
        pthread_mutex_unlock(&smu);
        if (!j) {
            next = outbox_run();
            if (time(NULL) - last_fu >= 60 || time(NULL) < last_fu) { followup_run(); last_fu = time(NULL); }
            continue;
        }
        JDoc d;
        Account *a = acct_get(j->folder);
        if (!a || !j->arg || json_parse(j->arg, j->arglen, &d, NULL, 0)) { if (j->req) reply_err(j->req, "bad-args", ""); job_free(j); continue; }
        const JVal *m = d.root;
        if (json_bool(m, "test", 0)) {
            char err[300] = "";
            int r = smtp_send(a, NULL, NULL, 0, NULL, 0, err, sizeof err);
            if (r) reply_err(j->req, r == -2 ? "auth" : "smtp", err);
            else { JBuf b; jb_init(&b); jb_raw(&b, "{\"ok\":true}"); reply_done(j->req, &b); }
        } else send_job(j, a, m);
        json_free(&d);
        job_free(j);
    }
    return NULL;
}

void sender_start(void) {
    pthread_t t;
    if (!pthread_create(&t, NULL, sender, NULL)) pthread_detach(t);
}
