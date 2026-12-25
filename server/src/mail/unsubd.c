/* unsubd.c — lord-maild's side of unsubscribing (unsub.h, docs/MAIL.md "Unsubscribe"; Mail roadmap stage 6, approved
 * by the maintainer on 2026-11-30).
 *
 *   unsubscribe {"acct","folder","uid","mode":"info"}   what the message offers: {"https","host","oneClick","mailto":
 *                                                       {"to","subject","body"}} (no network)
 *   unsubscribe {…,"mode":"post","host"}                the RFC 8058 one-click POST. Only to the host the message's own
 *                                                       List-Unsubscribe names, which must be the one in the request
 *                                                       (lord-server granted exactly that host, once, because the person
 *                                                       pressed Unsubscribe: unsubgate.c, and connects only to a public
 *                                                       address). Fixed body, no cookies, no redirect followed, at most
 *                                                       16 KB read back, 15 s.
 *   unsub-suggest {}                                    lists the person never opens: senders of bulk mail with at least
 *                                                       4 messages in 90 days and none read, each account apart (the
 *                                                       same sender in two accounts is two entries), at most 30 each */
#include "maild.h"
#include "unsub.h"
#include "http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define UNSUB_BODY "List-Unsubscribe=One-Click"
#define UNSUB_DEADLINE_MS 15000
#define UNSUB_READ_MAX (16 * 1024)
#define SUGGEST_MAX 30                  /* entries of one account */

static void info_json(JBuf *b, const UnsubInfo *u) {
    char host[UNSUB_HOST_MAX + 2] = "", path[UNSUB_URL_MAX + 2];
    if (u->https[0]) unsub_url_ok(u->https, host, sizeof host, path, sizeof path);
    jb_raw(b, "{\"https\":"); jb_str(b, u->https);
    jb_raw(b, ",\"host\":"); jb_str(b, host);
    jb_printf(b, ",\"oneClick\":%s", u->one_click ? "true" : "false");
    if (u->mailto[0]) {
        char to[256], subj[300], body[600];
        if (!unsub_mailto(u->mailto, to, sizeof to, subj, sizeof subj, body, sizeof body)) {
            jb_raw(b, ",\"mailto\":{\"to\":"); jb_str(b, to);
            jb_raw(b, ",\"subject\":"); jb_str(b, subj);
            jb_raw(b, ",\"body\":"); jb_str(b, body);
            jb_raw(b, "}");
        }
    }
    jb_raw(b, "}");
}

void unsub_request(uint32_t id, const JVal *args) {
    const char *mode = json_str(args, "mode");
    if (!mode || (strcmp(mode, "info") && strcmp(mode, "post"))) { reply_err(id, "bad-args", ""); return; }
    char *lu = NULL, *post = NULL;
    if (msg_unsub_headers(id, args, &lu, &post)) return;          /* answered: not cached, not found */
    if (lu && strlen(lu) > 8000) lu[8000] = 0;
    if (post && strlen(post) > 200) post[200] = 0;
    UnsubInfo u;
    int ok = !unsub_parse(lu, post, &u);
    free(lu);
    free(post);
    if (!ok) { reply_err(id, "none", ""); return; }
    JBuf b;
    jb_init(&b);
    if (!strcmp(mode, "info")) { info_json(&b, &u); reply_done(id, &b); return; }
    /* the POST: only one-click, only to the host the person's request named */
    const char *want = json_str(args, "host");
    char host[UNSUB_HOST_MAX + 2], path[UNSUB_URL_MAX + 2];
    if (!u.one_click || unsub_url_ok(u.https, host, sizeof host, path, sizeof path)) { jb_free(&b); reply_err(id, "not-one-click", ""); return; }
    if (!want || strcasecmp(want, host)) { jb_free(&b); reply_err(id, "host-mismatch", ""); return; }
    char why[32];
    int fd = net_connect(host, 443, why, sizeof why);            /* lord-server: this host, once, a public address */
    if (fd < 0) { jb_free(&b); reply_err(id, "connect", why); return; }
    Conn *c = conn_new(fd, host, UNSUB_DEADLINE_MS);
    if (!c) { jb_free(&b); reply_err(id, "memory", ""); return; }
    TlsInfo ti;
    if (conn_tls(c, NULL, &ti)) { conn_close(c); jb_free(&b); reply_err(id, ti.code ? "cert" : "tls", ""); return; }
    HttpResp r;
    int rc = http_request(c, "POST", host, path, "Content-Type: application/x-www-form-urlencoded\r\nConnection: close\r\n",
                          UNSUB_BODY, sizeof UNSUB_BODY - 1, UNSUB_READ_MAX, UNSUB_DEADLINE_MS, &r);
    conn_close(c);
    /* -2: an answer bigger than we read back; its status line came first */
    int status = rc == 0 || rc == -2 ? r.status : 0;
    http_resp_free(&r);
    if (!status) { jb_free(&b); reply_err(id, "http", ""); return; }
    if (status >= 200 && status < 300) { jb_printf(&b, "{\"ok\":true,\"status\":%d}", status); reply_done(id, &b); return; }
    jb_free(&b);
    char st[16];
    snprintf(st, sizeof st, "%d", status);
    /* a redirect is not followed: the list's server should answer the POST itself (RFC 8058) */
    reply_err(id, status >= 300 && status < 400 ? "redirect" : "status", st);
}

/* ---- the lists the person never opens ---- */

typedef struct { const char *email, *name, *acct; const char *folder; uint32_t uid; int64_t date; int seen; } Row;

/* an account at a time, a sender at a time (#449: by sender alone, a list two accounts get was one entry, counted
 * together and shown as one account's) */
static int by_email(const void *x, const void *y) {
    const Row *a = x, *b = y;
    int c = strcmp(a->acct, b->acct);
    if (!c) c = strcasecmp(a->email, b->email);
    return c ? c : (a->date < b->date) - (a->date > b->date);   /* newest first within a sender */
}

typedef struct { const Row *r; int n, seen; } Sug;
static int by_count(const void *x, const void *y) {
    const Sug *a = x, *b = y;
    int c = strcmp(a->r->acct, b->r->acct);
    return c ? c : b->n - a->n;
}

void unsub_suggest_request(uint32_t id, const JVal *args) {
    (void)args;
    int64_t since = (int64_t)time(NULL) - 90 * 86400;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"items\":[");
    pthread_mutex_lock(&G);
    int cap = 0;
    for (int i = 0; i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop || strcmp(a->kind, "mail")) continue;
        Folder *in = store_folder(a, "INBOX", 0);
        if (in) cap += in->n;
    }
    Row *rows = malloc(sizeof *rows * (size_t)(cap ? cap : 1));
    int n = 0;
    for (int i = 0; rows && i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop || strcmp(a->kind, "mail")) continue;
        Folder *in = store_folder(a, "INBOX", 0);
        for (int k = 0; in && k < in->n; k++) {
            const Msg *m = &in->msgs[k];
            if (!(m->flags & F_BULK) || m->date < since || !m->from_email || !*m->from_email || (m->flags & F_GONE)) continue;
            rows[n++] = (Row){ m->from_email, m->from_name ? m->from_name : "", a->id, in->name, m->uid, m->date, (m->flags & F_SEEN) != 0 };
        }
    }
    int listed = 0;
    if (rows && n) {
        qsort(rows, (size_t)n, sizeof *rows, by_email);
        Sug *sg = malloc(sizeof *sg * (size_t)n);
        int ns = 0;
        for (int i = 0; sg && i < n;) {
            int j = i, seen = 0;
            while (j < n && !strcmp(rows[j].acct, rows[i].acct) && !strcasecmp(rows[j].email, rows[i].email)) { seen += rows[j].seen; j++; }
            if (j - i >= 4 && !seen) sg[ns++] = (Sug){ &rows[i], j - i, 0 };
            i = j;
        }
        if (sg) qsort(sg, (size_t)ns, sizeof *sg, by_count);
        for (int i = 0, of = 0; sg && i < ns; i++) {
            const Row *r = sg[i].r;          /* the newest message of that sender */
            of = i && !strcmp(sg[i - 1].r->acct, r->acct) ? of + 1 : 0;
            if (of >= SUGGEST_MAX) continue;
            if (listed++) jb_raw(&b, ",");
            jb_raw(&b, "{\"email\":"); jb_str(&b, r->email);
            jb_raw(&b, ",\"name\":"); jb_str(&b, r->name);
            jb_raw(&b, ",\"acct\":"); jb_str(&b, r->acct);
            jb_raw(&b, ",\"folder\":"); jb_str(&b, r->folder);
            jb_printf(&b, ",\"uid\":%u,\"count\":%d}", r->uid, sg[i].n);
        }
        free(sg);
    }
    pthread_mutex_unlock(&G);
    free(rows);
    jb_raw(&b, "]}");
    reply_done(id, &b);
}
