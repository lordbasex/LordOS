/* graph.c — lord-maild's Microsoft Graph client (see graph.h; docs/MAIL.md "Microsoft accounts in full").
 *
 * One thread. Each turn it answers the queued requests ("ms-*", an invitation's answer, an outbox change), then syncs the
 * accounts that are due (every 15 minutes, or now after graph_wake) and hands their "send later" messages to the
 * server. Network I/O never holds G; pim.c's glue is called with G held. */
#include "graph.h"
#include "http.h"
#include "oauth.h"
#include "ical.h"
#include "vcard.h"
#include "outbox.h"
#include "davutil.h"
#include "mime.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

#define SYNC_EVERY   (15 * 60)              /* seconds */
#define WINDOW_BACK  (180LL * 86400)        /* calendarView delta: the window */
#define WINDOW_AHEAD (730LL * 86400)
#define DELTA_RENEW  (30LL * 86400)         /* a calendar's window moves every 30 days (a full download) */
#define MAX_PAGES    200
#define QUEUE_MAX    32
#define SEND_AHEAD_MS (120.0 * 1000)        /* "send later" goes to the server only when it is due 2 minutes from now or later */
#define PREFER "Prefer: outlook.timezone=\"UTC\", outlook.body-content-type=\"text\", odata.maxpagesize=100, IdType=\"ImmutableId\"\r\n"

static int wake_fd = -1;
static pthread_mutex_t qmu = PTHREAD_MUTEX_INITIALIZER;
typedef struct GReq { uint32_t id; char op[40]; char *json; size_t len; struct GReq *next; } GReq;
static GReq *qhead, *qtail;
static int qlen, wanted;                    /* wanted: a sync was asked for (graph_wake) */
static char synced[64][40];                 /* when each account last synced */
static int64_t synced_at[64];

static void scopy(char *d, size_t cap, const char *s) { if (!cap) return; size_t n = s ? strlen(s) : 0; if (n >= cap) n = cap - 1; if (n) memcpy(d, s, n); d[n] = 0; }
static void wipe_free(char *s) { if (s) { explicit_bzero(s, strlen(s)); free(s); } }

int graph_account(const Account *a) {
    return a && !a->stop && a->graph && !strcmp(a->kind, "mail") && !strcmp(a->auth, "oauth2") && !strcmp(a->oauth, "microsoft");
}

void graph_wake(void) {
    pthread_mutex_lock(&qmu);
    wanted = 1;
    pthread_mutex_unlock(&qmu);
    uint64_t one = 1;
    if (wake_fd >= 0 && write(wake_fd, &one, sizeof one) < 0) { /* signalled */ }
}

static int enqueue(uint32_t id, const char *op, const char *json, size_t len) {
    GReq *r = calloc(1, sizeof *r);
    if (!r) return -1;
    r->id = id;
    scopy(r->op, sizeof r->op, op);
    r->json = json ? malloc(len + 1) : NULL;
    if (json && !r->json) { free(r); return -1; }
    if (json) { memcpy(r->json, json, len); r->json[len] = 0; r->len = len; }
    pthread_mutex_lock(&qmu);
    if (qlen >= QUEUE_MAX) { pthread_mutex_unlock(&qmu); free(r->json); free(r); return -1; }
    if (qtail) qtail->next = r; else qhead = r;
    qtail = r;
    qlen++;
    pthread_mutex_unlock(&qmu);
    uint64_t one = 1;
    if (wake_fd >= 0 && write(wake_fd, &one, sizeof one) < 0) { /* signalled */ }
    return 0;
}

static int enqueue_args(uint32_t id, const char *op, const JVal *args) {
    JBuf b;
    jb_init(&b);
    if (jv_write(&b, args, 0) || b.oom) { jb_free(&b); return -1; }
    int r = enqueue(id, op, b.p, b.n);
    jb_free(&b);
    return r;
}

static const char *const OPS[] = { "ms-state", "ms-autoreply-get", "ms-autoreply-set", "ms-rules", "ms-rule-save", "ms-rule-delete", "ms-rule-enable",
                                   "ms-folders", "ms-sync" };

int graph_handle(uint32_t id, const char *op, const JVal *args) {
    int known = 0;
    for (size_t i = 0; i < sizeof OPS / sizeof OPS[0]; i++) if (!strcmp(op, OPS[i])) known = 1;
    if (!known) return 0;
    if (enqueue_args(id, op, args)) reply_err(id, "busy", "");
    return 1;
}

/* ---- one session with graph.microsoft.com ---- */

typedef struct {
    Account *a;
    Conn *c;
    char *tok;
    char err[160];
} Gs;

static void gs_close(Gs *g) {
    if (g->c) conn_close(g->c);
    g->c = NULL;
    wipe_free(g->tok);
    g->tok = NULL;
}

static int gs_token(Gs *g, const char *failed) {
    char *t = NULL;
    int r = oauth_graph_access(g->a, failed, &t, g->err, sizeof g->err);
    if (r) return r;
    wipe_free(g->tok);
    g->tok = t;
    return 0;
}

/* One request: 0 and r filled (any status), -2 no token (sign in / consent), -1 network. The token goes in one header,
 * on a connection to graph.microsoft.com:443 only. */
static int gs_req(Gs *g, const char *method, const char *path, const char *ctype, const char *body, size_t blen, HttpResp *r) {
    memset(r, 0, sizeof *r);
    if (!path || path[0] != '/' || strncmp(path, "/v1.0/", 6) || strlen(path) > GRAPH_PATH_MAX) { snprintf(g->err, sizeof g->err, "path"); return -1; }
    /* the request line: never a space, a control byte or anything past ASCII (a saved delta link is read back from the
     * cache, which other programs of the person could write) */
    for (const unsigned char *c = (const unsigned char *)path; *c; c++) if (*c <= 0x20 || *c >= 0x7f) { snprintf(g->err, sizeof g->err, "path"); return -1; }
    if (!g->tok) { int t = gs_token(g, NULL); if (t) return t == -1 ? -1 : -2; }
    int refreshed = 0;
    for (int attempt = 0; attempt < 4; attempt++) {
        if (!g->c) {
            TlsInfo ti;
            char why[64];
            g->c = open_conn(g->a->id, 0, OAUTH_MS_GRAPH_HOST, 443, 1, NULL, &ti, why, sizeof why);
            if (!g->c) { snprintf(g->err, sizeof g->err, "%s", why); return -1; }
        }
        size_t hl = strlen(g->tok) + 512;
        char *hdr = malloc(hl);
        if (!hdr) return -1;
        snprintf(hdr, hl, "Authorization: Bearer %s\r\nAccept: application/json\r\n%s%s%s" PREFER, g->tok, ctype ? "Content-Type: " : "",
                 ctype ? ctype : "", ctype ? "\r\n" : "");
        int rc = http_request(g->c, method, OAUTH_MS_GRAPH_HOST, path, hdr, body, body ? blen : 0, GRAPH_BODY_MAX, 90000, r);
        explicit_bzero(hdr, hl);
        free(hdr);
        if (rc == -2) { snprintf(g->err, sizeof g->err, "too-large"); conn_close(g->c); g->c = NULL; return -1; }
        if (rc) {
            /* a kept-alive connection the server closed: once more on a new one */
            conn_close(g->c);
            g->c = NULL;
            if (attempt) { snprintf(g->err, sizeof g->err, "network"); return -1; }
            continue;
        }
        if (!r->keep_alive) { conn_close(g->c); g->c = NULL; }
        if (r->status == 401 && !refreshed) {
            refreshed = 1;
            char *old = g->tok ? strdup(g->tok) : NULL;
            int t = gs_token(g, old);
            wipe_free(old);
            http_resp_free(r);
            if (t) return t == -1 ? -1 : -2;
            continue;
        }
        if ((r->status == 429 || r->status == 503 || r->status == 504) && attempt < 3) {
            http_resp_free(r);
            struct pollfd p = { wake_fd, 0, 0 };
            poll(&p, 0, 2000 * (attempt + 1));          /* a short pause; a later sync tries again anyway */
            continue;
        }
        return 0;
    }
    snprintf(g->err, sizeof g->err, "busy");
    return -1;
}

static int ok2xx(const HttpResp *r) { return r->status >= 200 && r->status < 300; }

/* the id and changeKey (or @odata.etag) of an answer */
static void created(const HttpResp *r, char *id, size_t icap, char *etag, size_t ecap, int task) {
    id[0] = etag[0] = 0;
    JDoc d;
    if (!r->body || json_parse(r->body, r->blen, &d, NULL, 0)) return;
    const char *i = json_str(d.root, "id"), *e = task ? json_str(d.root, "@odata.etag") : json_str(d.root, "changeKey");
    if (graph_id_ok(i)) scopy(id, icap, i);
    if (e && strlen(e) < ecap) scopy(etag, ecap, e);
    json_free(&d);
}

/* ---- collections ---- */

typedef struct { GraphColl *c; int n; } CollList;

static int list_colls(Gs *g, const char *first, int kind, CollList *out) {
    out->c = NULL;
    out->n = 0;
    char path[GRAPH_PATH_MAX + 1];
    scopy(path, sizeof path, first);
    for (int page = 0; page < 20 && path[0]; page++) {
        HttpResp r;
        int rc = gs_req(g, "GET", path, NULL, NULL, 0, &r);
        if (rc) return rc;
        if (!ok2xx(&r)) { snprintf(g->err, sizeof g->err, "HTTP %d", r.status); http_resp_free(&r); return -1; }
        GraphColl *c;
        char next[GRAPH_PATH_MAX + 1];
        int n = graph_parse_colls(r.body, r.blen, kind, &c, next, sizeof next);
        http_resp_free(&r);
        if (n < 0) { snprintf(g->err, sizeof g->err, "answer"); return -1; }
        GraphColl *m = realloc(out->c, (size_t)(out->n + n + 1) * sizeof *m);
        if (!m) { free(c); return -1; }
        out->c = m;
        memcpy(out->c + out->n, c, (size_t)n * sizeof *c);
        out->n += n;
        free(c);
        scopy(path, sizeof path, next);
    }
    return 0;
}

/* ---- uploads ---- */

static void coll_path(JBuf *p, const GraphCollRef *c, int item_url, const char *gid) {
    if (c->kind == 'b') {
        if (!strcmp(c->gid, "default") || item_url) jb_raw(p, "/v1.0/me/contacts");
        else { jb_raw(p, "/v1.0/me/contactFolders/"); graph_path_id(p, c->gid); jb_raw(p, "/contacts"); }
    } else if (c->todos) { jb_raw(p, "/v1.0/me/todo/lists/"); graph_path_id(p, c->gid); jb_raw(p, "/tasks"); }
    else if (item_url) jb_raw(p, "/v1.0/me/events");
    else { jb_raw(p, "/v1.0/me/calendars/"); graph_path_id(p, c->gid); jb_raw(p, "/events"); }
    if (gid) { jb_raw(p, "/"); graph_path_id(p, gid); }
}

/* the account's own address (an event it organizes keeps its attendees in a PATCH) */
static int me_organizer(Account *a, const IcEvent *e) {
    return !e->organizer[0] || !strcasecmp(e->organizer, a->email) || !strcasecmp(e->organizer, a->user);
}

static void push_one(Gs *g, const GraphCollRef *c, const GraphPush *p) {
    const char *gid = !strncmp(p->href, GRAPH_HREF_PREFIX, sizeof GRAPH_HREF_PREFIX - 1) ? p->href + sizeof GRAPH_HREF_PREFIX - 1 : NULL;
    if (gid && !graph_id_ok(gid)) gid = NULL;
    JBuf path, body;
    jb_init(&path);
    jb_init(&body);
    int drop = 0, ok = 0;
    HttpResp r;
    memset(&r, 0, sizeof r);
    int rc = -1;
    if (p->del) {
        if (!gid) { ok = 1; goto done; }
        coll_path(&path, c, 1, gid);
        rc = path.oom ? -1 : gs_req(g, "DELETE", path.p, NULL, NULL, 0, &r);
        if (!rc) ok = ok2xx(&r) || r.status == 404;
    } else if (c->kind == 'b') {
        JBuf j;
        jb_init(&j);
        JDoc d;
        int have = vcard_json(p->text, p->len, &j) > 0 && !j.oom && !json_parse(j.p, j.n, &d, NULL, 0);
        jb_free(&j);
        if (!have) { ok = 0; rc = 0; r.status = 400; goto done; }
        graph_contact_json(&body, d.root);
        json_free(&d);
        coll_path(&path, c, gid != NULL, gid);
        rc = body.oom || path.oom ? -1 : gs_req(g, gid ? "PATCH" : "POST", path.p, "application/json", body.p, body.n, &r);
        if (!rc) ok = ok2xx(&r);
    } else {
        IcEvent *ev;
        char method[24];
        int ne = ical_events(p->text, p->len, &ev, method, sizeof method);
        if (ne <= 0) { rc = 0; r.status = 400; goto done; }
        IcEvent *e = &ev[0];
        for (int i = 0; i < ne; i++) if (!ev[i].recurrence_id) { e = &ev[i]; break; }
        if (c->todos) graph_task_json(&body, e);
        else {
            /* a new recurring event goes up with its recurrence; its occurrences then come back one by one (delta), so
             * the local copy, which keeps the RRULE, goes; an existing one changes only its own occurrence */
            int rec = !gid && e->rrule[0];
            int att = e->natt > 0 && (!gid || me_organizer(g->a, e));
            if (graph_event_json(&body, e, att, rec) == 0 && rec) drop = 1;
        }
        ical_events_free(ev, ne);
        coll_path(&path, c, gid && !c->todos, gid);
        rc = body.oom || path.oom ? -1 : gs_req(g, gid ? "PATCH" : "POST", path.p, "application/json", body.p, body.n, &r);
        if (!rc) ok = ok2xx(&r);
    }
done:
    if (rc == 0) {
        char nid[GRAPH_ID_MAX + 1] = "", etag[256] = "";
        if (ok && !p->del) created(&r, nid, sizeof nid, etag, sizeof etag, c->todos);
        /* 4xx: refused (read-only calendar, a bad value): the server's version wins. 5xx: left for the next sync. */
        if (ok || (r.status >= 400 && r.status < 500 && r.status != 401 && r.status != 429)) {
            if (!ok) dbg("Graph %s %s: %d", p->del ? "DELETE" : gid ? "PATCH" : "POST", c->id, r.status);
            pthread_mutex_lock(&G);
            pim_g_pushed(c->id, p->uid, p->del, ok, nid[0] ? nid : NULL, etag[0] ? etag : NULL, drop);
            pthread_mutex_unlock(&G);
            if (!ok) {
                JBuf ev;
                jb_init(&ev);
                jb_printf(&ev, "{\"ev\":\"dav-rejected\",\"status\":%d,\"uid\":", r.status);
                jb_str(&ev, p->uid);
                jb_raw(&ev, "}");
                send_event(&ev);
            }
        }
    }
    http_resp_free(&r);
    jb_free(&path);
    jb_free(&body);
}

/* ---- delta ---- */

static void delta_rel(const char *id, char *out, size_t cap) { snprintf(out, cap, "pim/%s/delta", id); }

/* the saved delta link and when its window started (calendars), or "" */
static void delta_load(const char *id, char *path, size_t cap, int64_t *since) {
    path[0] = 0;
    *since = 0;
    char rel[200];
    delta_rel(id, rel, sizeof rel);
    size_t n;
    char *t = fs_read(rel, &n, GRAPH_PATH_MAX + 64);
    if (!t) return;
    char *nl = strchr(t, '\n');
    if (nl) {
        *nl = 0;
        *since = strtoll(t, NULL, 10);
        char *p = nl + 1;
        p[strcspn(p, "\n")] = 0;
        if (!strncmp(p, "/v1.0/", 6) && strlen(p) < cap) scopy(path, cap, p);
    }
    free(t);
}

static void delta_save(const char *id, const char *path, int64_t since) {
    char rel[200];
    delta_rel(id, rel, sizeof rel);
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "%lld\n%s\n", (long long)since, path);
    if (!b.oom) fs_write(rel, b.p, b.n);
    jb_free(&b);
}

static int sync_coll(Gs *g, const GraphCollRef *c) {
    char path[GRAPH_PATH_MAX + 1];
    int64_t since, now = (int64_t)time(NULL);
    delta_load(c->id, path, sizeof path, &since);
    int kind = c->kind == 'b' ? GRAPH_BOOK : c->todos ? GRAPH_TODO : GRAPH_CAL;
    int full = !path[0] || (kind == GRAPH_CAL && now - since > DELTA_RENEW);
    for (int round = 0; round < 2; round++) {
        if (full) {
            JBuf p;
            jb_init(&p);
            if (kind == GRAPH_CAL) {
                char s[40], e[40];
                graph_fmt_utc(now - WINDOW_BACK, s, sizeof s);
                graph_fmt_utc(now + WINDOW_AHEAD, e, sizeof e);
                jb_raw(&p, "/v1.0/me/calendars/"); graph_path_id(&p, c->gid);
                jb_printf(&p, "/calendarView/delta?startDateTime=%sZ&endDateTime=%sZ", s, e);
            } else if (kind == GRAPH_TODO) { jb_raw(&p, "/v1.0/me/todo/lists/"); graph_path_id(&p, c->gid); jb_raw(&p, "/tasks/delta"); }
            else if (!strcmp(c->gid, "default")) jb_raw(&p, "/v1.0/me/contacts/delta");
            else { jb_raw(&p, "/v1.0/me/contactFolders/"); graph_path_id(&p, c->gid); jb_raw(&p, "/contacts/delta"); }
            if (p.oom || p.n > GRAPH_PATH_MAX) { jb_free(&p); return -1; }
            scopy(path, sizeof path, p.p);
            jb_free(&p);
            since = now;
            pthread_mutex_lock(&G);
            pim_g_reset(c->id);
            pthread_mutex_unlock(&G);
        }
        int gone = 0;
        for (int page = 0; page < MAX_PAGES && path[0]; page++) {
            HttpResp r;
            int rc = gs_req(g, "GET", path, NULL, NULL, 0, &r);
            if (rc) return rc;
            if (r.status == 410 || (r.status == 400 && !full)) { http_resp_free(&r); gone = 1; break; }   /* the sync state expired */
            if (!ok2xx(&r)) { snprintf(g->err, sizeof g->err, "HTTP %d", r.status); http_resp_free(&r); return -1; }
            GraphItem *it;
            char next[GRAPH_PATH_MAX + 1], delta[GRAPH_PATH_MAX + 1];
            int n = graph_parse_delta(r.body, r.blen, kind, &it, next, sizeof next, delta, sizeof delta);
            http_resp_free(&r);
            if (n < 0) { snprintf(g->err, sizeof g->err, "answer"); return -1; }
            pthread_mutex_lock(&G);
            for (int i = 0; i < n; i++) pim_g_apply(c->id, &it[i]);
            pthread_mutex_unlock(&G);
            graph_items_free(it, n);
            if (delta[0]) { delta_save(c->id, delta, since); path[0] = 0; break; }
            if (!next[0]) { path[0] = 0; break; }
            scopy(path, sizeof path, next);
        }
        if (!gone) return 0;
        full = 1;
    }
    return -1;
}

/* ---- one account ---- */

static void graph_status(Account *a, const char *state, const char *err) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"graph\",\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"state\":"); jb_str(&b, state);
    jb_raw(&b, ",\"error\":"); jb_str(&b, err ? err : "");
    jb_raw(&b, "}");
    send_event(&b);
}

static void hand_outbox(Gs *g);

static void sync_account(Account *a) {
    Gs g = { .a = a };
    pthread_mutex_lock(&G);
    int cal = a->cal, card = a->card, tasks = a->tasks, pick = a->calpick, non = 0;
    char (*on)[17] = calloc(MAIL_CAL_PICK_MAX, 17);
    for (int i = 0; on && i < a->ncalon && i < MAIL_CAL_PICK_MAX; i++) memcpy(on[non++], a->calon[i], 17);
    char acct[40];
    scopy(acct, sizeof acct, a->id);
    pthread_mutex_unlock(&G);
    int rc = 0;
    CollList cl = { 0 }, tl = { 0 }, bl = { 0 };
    int listed_cal = 0, listed_todo = 0, listed_book = 0;
    if (cal && !(rc = list_colls(&g, "/v1.0/me/calendars?$select=id,name,hexColor,canEdit,isDefaultCalendar&$top=100", GRAPH_CAL, &cl))) listed_cal = 1;
    if (!rc && tasks && !(rc = list_colls(&g, "/v1.0/me/todo/lists?$top=100", GRAPH_TODO, &tl))) listed_todo = 1;
    if (!rc && card && !(rc = list_colls(&g, "/v1.0/me/contactFolders?$select=id,displayName&$top=100", GRAPH_BOOK, &bl))) listed_book = 1;
    if (!rc) {
        pthread_mutex_lock(&G);
        pim_g_seen_begin(acct);
        char id[80];
        for (int i = 0; i < cl.n; i++) {
            char key[GRAPH_ID_MAX + 16], h[17];
            snprintf(key, sizeof key, "graph:c:%s", cl.c[i].id);
            fs_hash(key, h);
            int want = dav_cal_wanted(pick, (const char (*)[17])on, on ? non : 0, h, 1, 0);
            pim_g_coll(acct, cl.c[i].id, 'c', 0, cl.c[i].name, cl.c[i].color, !want, id);
        }
        for (int i = 0; i < tl.n; i++) pim_g_coll(acct, tl.c[i].id, 'c', 1, tl.c[i].name, "", 0, id);
        if (listed_book) pim_g_coll(acct, "default", 'b', 0, "Contacts", "", 0, id);
        for (int i = 0; i < bl.n; i++) pim_g_coll(acct, bl.c[i].id, 'b', 0, bl.c[i].name, "", 0, id);
        /* a service turned off: its collections go (changes not uploaded yet wait, out of sight) */
        pim_g_seen_end(acct, listed_cal || !cal, listed_todo || !tasks, listed_book || !card);
        pthread_mutex_unlock(&G);
    }
    free(cl.c); free(tl.c); free(bl.c);
    free(on);
    if (!rc) {
        pthread_mutex_lock(&G);
        GraphCollRef *cs;
        int n = pim_g_colls(acct, &cs);
        pthread_mutex_unlock(&G);
        for (int i = 0; i < n && !rc && !a->stop; i++) {
            if (cs[i].off) continue;
            pthread_mutex_lock(&G);
            GraphPush *p;
            int np = pim_g_dirty(cs[i].id, &p);
            pthread_mutex_unlock(&G);
            for (int k = 0; k < np && !a->stop; k++) push_one(&g, &cs[i], &p[k]);
            pim_g_push_free(p, np);
            int r2 = sync_coll(&g, &cs[i]);
            if (r2 == -2) rc = -2;
            else if (r2) dbg("Graph %s: %s", cs[i].id, g.err);
        }
        free(cs);
        pthread_mutex_lock(&G);
        pim_g_saved();
        pthread_mutex_unlock(&G);
    }
    if (!rc) hand_outbox(&g);
    if (rc == -2) graph_status(a, !strcmp(g.err, "graph-admin") ? "admin" : !strcmp(g.err, "oauth-wait") ? "wait" : "consent", g.err);
    else if (rc) graph_status(a, "offline", g.err);
    else graph_status(a, "ok", "");
    gs_close(&g);
}

/* ---- scheduled send: the account's "send later" messages go to the server, which sends them at their time ---- */

static void hand_outbox(Gs *g) {
    int ks[64];
    int n = outbox_server_candidates(g->a->id, now_ms() + SEND_AHEAD_MS, ks, 64);
    for (int i = 0; i < n && !g->a->stop; i++) {
        char rel[64];
        snprintf(rel, sizeof rel, "outbox/%d.json", ks[i]);
        size_t tl;
        char *t = fs_read(rel, &tl, (size_t)64 << 20);
        OutboxEntry e;
        if (!t || outbox_entry_parse(t, tl, &e)) { free(t); continue; }
        if (!graph_mime_plain(e.raw, e.rawlen)) { outbox_entry_free(&e); free(t); outbox_server_set(ks[i], e.send_at, NULL, 1); continue; }
        double at = e.send_at;
        /* 1. a draft from the MIME (base64), 2. its send time and Bcc, 3. send: Exchange keeps it in the Outbox until then */
        size_t bl;
        char *b64 = b64_encode((const unsigned char *)e.raw, e.rawlen, 0, &bl);
        HttpResp r;
        char gid[GRAPH_ID_MAX + 1] = "", etag[8];
        int ok = 0, refused = 0;
        if (b64 && !gs_req(g, "POST", "/v1.0/me/messages", "text/plain", b64, bl, &r)) {
            if (ok2xx(&r)) created(&r, gid, sizeof gid, etag, sizeof etag, 0);
            else refused = r.status >= 400 && r.status < 500;
            http_resp_free(&r);
        }
        free(b64);
        if (gid[0]) {
            JBuf body, path;
            jb_init(&body);
            jb_init(&path);
            graph_defer_json(&body, (int64_t)(at / 1000), json_get(e.env, "bcc"));
            jb_raw(&path, "/v1.0/me/messages/"); graph_path_id(&path, gid);
            int patched = 0;
            if (!body.oom && !path.oom && !gs_req(g, "PATCH", path.p, "application/json", body.p, body.n, &r)) { patched = ok2xx(&r); refused = !patched && r.status >= 400 && r.status < 500; http_resp_free(&r); }
            if (patched) {
                jb_raw(&path, "/send");
                if (!path.oom && !gs_req(g, "POST", path.p, NULL, NULL, 0, &r)) { ok = ok2xx(&r); refused = !ok && r.status >= 400 && r.status < 500; http_resp_free(&r); }
            }
            if (!ok) {
                /* the draft goes: the local entry keeps the message */
                JBuf dp;
                jb_init(&dp);
                jb_raw(&dp, "/v1.0/me/messages/"); graph_path_id(&dp, gid);
                if (!dp.oom && !gs_req(g, "DELETE", dp.p, NULL, NULL, 0, &r)) http_resp_free(&r);
                jb_free(&dp);
            }
            jb_free(&body);
            jb_free(&path);
        }
        if (ok) {
            if (outbox_server_set(ks[i], at, gid, 0)) {
                /* the entry changed meanwhile (cancelled, rescheduled): the server's copy goes, the local one stays the truth */
                JBuf dp;
                jb_init(&dp);
                jb_raw(&dp, "/v1.0/me/messages/"); graph_path_id(&dp, gid);
                if (!dp.oom && !gs_req(g, "DELETE", dp.p, NULL, NULL, 0, &r)) http_resp_free(&r);
                jb_free(&dp);
            }
        } else if (refused) outbox_server_set(ks[i], at, NULL, 1);      /* refused: sent from here, never offered again */
        outbox_entry_free(&e);
        free(t);
    }
}

void graph_outbox_change(uint32_t id, const char *op, const JVal *args, int k, double at, const char *acct, const char *gid) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"op\":"); jb_str(&b, op);
    jb_raw(&b, ",\"args\":");
    if (jv_write(&b, args, 1)) { jb_free(&b); reply_err(id, "memory", ""); return; }
    jb_printf(&b, ",\"k\":%d,\"at\":%.0f,\"acct\":", k, at);
    jb_str(&b, acct);
    jb_raw(&b, ",\"gid\":"); jb_str(&b, gid);
    jb_raw(&b, "}");
    if (b.oom || enqueue(id, "outbox", b.p, b.n)) reply_err(id, "busy", "");
    jb_free(&b);
}

/* ---- invitations ---- */

int graph_invite_respond(uint32_t id, Account *a, const char *ics, size_t len, const char *partstat, const JVal *args) {
    if (!graph_account(a) || !graph_respond_verb(partstat)) return 0;
    IcEvent *ev;
    char method[24];
    int n = ical_events(ics, len, &ev, method, sizeof method);
    if (n <= 0) return 0;
    char gid[GRAPH_ID_MAX + 1], stored[256];
    pthread_mutex_lock(&G);
    int found = pim_g_find_event(a->id, ev[0].uid, gid, sizeof gid, stored, sizeof stored);
    pthread_mutex_unlock(&G);
    /* only a REQUEST from the stored event's own organizer answers it on the server (a forged invitation that reuses a
     * real event's UID goes the local way, as any other invitation) */
    int match = found && graph_invite_matches(method, ev[0].organizer, stored);
    ical_events_free(ev, n);
    if (!match) return 0;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"gid\":"); jb_str(&b, gid);
    jb_raw(&b, ",\"verb\":"); jb_str(&b, graph_respond_verb(partstat));
    jb_printf(&b, ",\"send\":%s", json_bool(args, "reply", 1) ? "true" : "false");
    jb_raw(&b, ",\"comment\":");
    const char *cm = json_str(args, "comment");
    jb_str(&b, cm && strlen(cm) < 4000 ? cm : "");
    jb_raw(&b, "}");
    if (b.oom || enqueue(id, "respond", b.p, b.n)) reply_err(id, "busy", "");
    jb_free(&b);
    return 1;
}

/* ---- requests ---- */

static Account *req_account(uint32_t id, const JVal *args) {
    pthread_mutex_lock(&G);
    Account *a = acct_get(json_str(args, "acct"));
    int ok = graph_account(a);
    pthread_mutex_unlock(&G);
    if (!ok) { reply_err(id, "no-graph", ""); return NULL; }
    return a;
}

static void reply_rc(uint32_t id, Gs *g, int rc, const HttpResp *r) {
    if (rc == -2) reply_err(id, !strcmp(g->err, "graph-admin") ? "graph-admin" : "graph-consent", g->err);
    else if (rc) reply_err(id, "offline", g->err);
    else reply_err(id, "server", r ? (r->status == 403 ? "forbidden" : r->status == 404 ? "not-found" : "refused") : "");
}

static void run_request(GReq *q) {
    JDoc d;
    if (!q->json || json_parse(q->json, q->len, &d, NULL, 0)) { reply_err(q->id, "bad-json", ""); return; }
    const JVal *args = d.root;
    if (!strcmp(q->op, "outbox")) {
        /* an outbox change on an entry the server holds: its copy goes first */
        Account *a;
        pthread_mutex_lock(&G);
        a = acct_get(json_str(args, "acct"));
        int ok = graph_account(a);
        pthread_mutex_unlock(&G);
        const char *gid = json_str(args, "gid"), *op = json_str(args, "op");
        int k = (int)json_num(args, "k", -1);
        double at = json_num(args, "at", 0);
        if (!ok || !graph_id_ok(gid) || !op) { reply_err(q->id, "no-graph", ""); json_free(&d); return; }
        Gs g = { .a = a };
        /* already sent? With immutable ids a sent message keeps its id in Sent Items: deleting it there would only
         * remove the person's copy. So: where is it now. */
        char sent_id[GRAPH_ID_MAX + 1] = "", where[GRAPH_ID_MAX + 1] = "";
        HttpResp r;
        memset(&r, 0, sizeof r);
        int rc = gs_req(&g, "GET", "/v1.0/me/mailFolders/sentitems?$select=id", NULL, NULL, 0, &r);
        if (!rc) { char et[8]; if (ok2xx(&r)) created(&r, sent_id, sizeof sent_id, et, sizeof et, 0); http_resp_free(&r); }
        JBuf p;
        jb_init(&p);
        jb_raw(&p, "/v1.0/me/messages/"); graph_path_id(&p, gid);
        size_t base = p.n;
        jb_raw(&p, "?$select=parentFolderId");
        int st = 0;
        if (!rc && sent_id[0] && !p.oom) {
            rc = gs_req(&g, "GET", p.p, NULL, NULL, 0, &r);
            if (!rc) {
                st = r.status;
                JDoc md;
                if (ok2xx(&r) && r.body && !json_parse(r.body, r.blen, &md, NULL, 0)) {
                    const char *pf = json_str(md.root, "parentFolderId");
                    if (graph_id_ok(pf)) scopy(where, sizeof where, pf);
                    json_free(&md);
                }
                http_resp_free(&r);
            }
        } else if (!rc) rc = -1;
        int sent = !rc && (st == 404 || (where[0] && !strcmp(where, sent_id)));
        int gone = 0;
        if (!rc && !sent && where[0]) {
            p.n = base;
            p.p[base] = 0;
            rc = gs_req(&g, "DELETE", p.p, NULL, NULL, 0, &r);
            if (!rc) { st = r.status; gone = ok2xx(&r); http_resp_free(&r); }
        }
        jb_free(&p);
        gs_close(&g);
        if (sent) {
            /* the server sent it already: nothing to cancel any more; the local copy goes */
            outbox_server_done(k, at);
            reply_err(q->id, "server", "sent");
            json_free(&d);
            return;
        }
        if (!gone) { reply_rc(q->id, &g, rc, rc ? NULL : &(HttpResp){ .status = st }); json_free(&d); return; }
        if (outbox_server_set(k, at, NULL, 1)) { reply_err(q->id, "not-found", ""); json_free(&d); return; }
        outbox_handle(q->id, op, json_get(args, "args"), NULL, 0);
        json_free(&d);
        return;
    }
    if (!strcmp(q->op, "respond")) {
        Account *a;
        pthread_mutex_lock(&G);
        a = acct_get(json_str(args, "acct"));
        int ok = graph_account(a);
        pthread_mutex_unlock(&G);
        const char *gid = json_str(args, "gid"), *verb = json_str(args, "verb");
        if (!ok || !graph_id_ok(gid) || !verb || (strcmp(verb, "accept") && strcmp(verb, "decline") && strcmp(verb, "tentativelyAccept"))) {
            reply_err(q->id, "no-graph", "");
            json_free(&d);
            return;
        }
        Gs g = { .a = a };
        JBuf p, body;
        jb_init(&p);
        jb_init(&body);
        jb_raw(&p, "/v1.0/me/events/"); graph_path_id(&p, gid); jb_raw(&p, "/"); jb_raw(&p, verb);
        jb_raw(&body, "{\"comment\":"); jb_str(&body, json_str(args, "comment") ? json_str(args, "comment") : "");
        jb_printf(&body, ",\"sendResponse\":%s}", json_bool(args, "send", 1) ? "true" : "false");
        HttpResp r;
        int rc = p.oom || body.oom ? -1 : gs_req(&g, "POST", p.p, "application/json", body.p, body.n, &r);
        jb_free(&p);
        jb_free(&body);
        if (!rc && ok2xx(&r)) {
            JBuf o;
            jb_init(&o);
            jb_printf(&o, "{\"ok\":true,\"replied\":%s,\"server\":true}", json_bool(args, "send", 1) ? "true" : "false");
            reply_done(q->id, &o);
            graph_wake();                     /* the calendar shows the answer after the next delta */
        } else reply_rc(q->id, &g, rc, rc ? NULL : &r);
        if (!rc) http_resp_free(&r);
        gs_close(&g);
        json_free(&d);
        return;
    }
    if (!strcmp(q->op, "ms-state")) {
        pthread_mutex_lock(&G);
        Account *a = acct_get(json_str(args, "acct"));
        JBuf o;
        jb_init(&o);
        jb_printf(&o, "{\"graph\":%s,\"state\":\"%s\"}", graph_account(a) ? "true" : "false",
                  !a ? "none" : a->graph_state == GRAPH_ADMIN ? "admin" : a->graph_state == GRAPH_CONSENT ? "consent" : "ok");
        pthread_mutex_unlock(&G);
        reply_done(q->id, &o);
        json_free(&d);
        return;
    }
    if (!strcmp(q->op, "ms-sync")) {
        Account *a = req_account(q->id, args);
        if (a) {
            for (int i = 0; i < 64; i++) if (!strcmp(synced[i], a->id)) synced_at[i] = 0;
            graph_wake();
            JBuf o;
            jb_init(&o);
            jb_raw(&o, "{\"ok\":true}");
            reply_done(q->id, &o);
        }
        json_free(&d);
        return;
    }
    Account *a = req_account(q->id, args);
    if (!a) { json_free(&d); return; }
    Gs g = { .a = a };
    HttpResp r;
    memset(&r, 0, sizeof r);
    int rc;
    JBuf o, body, p;
    jb_init(&o);
    jb_init(&body);
    jb_init(&p);
    if (!strcmp(q->op, "ms-autoreply-get")) {
        rc = gs_req(&g, "GET", "/v1.0/me/mailboxSettings?$select=automaticRepliesSetting", NULL, NULL, 0, &r);
        GraphAutoReply ar;
        if (!rc && ok2xx(&r) && !graph_parse_autoreply(r.body, r.blen, &ar)) { graph_autoreply_app_json(&o, &ar); graph_autoreply_free(&ar); reply_done(q->id, &o); }
        else if (!rc && ok2xx(&r)) reply_err(q->id, "answer", "");
        else reply_rc(q->id, &g, rc, rc ? NULL : &r);
    } else if (!strcmp(q->op, "ms-autoreply-set")) {
        GraphAutoReply ar;
        if (graph_autoreply_from_app(json_get(args, "reply"), &ar) || graph_autoreply_patch(&body, &ar)) { reply_err(q->id, "bad-args", ""); rc = 1; }
        else {
            rc = gs_req(&g, "PATCH", "/v1.0/me/mailboxSettings", "application/json", body.p, body.n, &r);
            if (!rc && ok2xx(&r)) { jb_raw(&o, "{\"ok\":true}"); reply_done(q->id, &o); }
            else reply_rc(q->id, &g, rc, rc ? NULL : &r);
        }
    } else if (!strcmp(q->op, "ms-folders")) {
        rc = gs_req(&g, "GET", "/v1.0/me/mailFolders?$select=id,displayName&$top=200", NULL, NULL, 0, &r);
        GraphFolder *f;
        char next[GRAPH_PATH_MAX + 1];
        int n = !rc && ok2xx(&r) ? graph_parse_folders(r.body, r.blen, &f, next, sizeof next) : -1;
        if (n >= 0) {
            jb_raw(&o, "{\"folders\":[");
            for (int i = 0; i < n; i++) { if (i) jb_raw(&o, ","); jb_raw(&o, "{\"id\":"); jb_str(&o, f[i].id); jb_raw(&o, ",\"name\":"); jb_str(&o, f[i].name); jb_raw(&o, "}"); }
            jb_raw(&o, "]}");
            free(f);
            reply_done(q->id, &o);
        } else if (!rc && ok2xx(&r)) reply_err(q->id, "answer", "");
        else reply_rc(q->id, &g, rc, rc ? NULL : &r);
    } else if (!strcmp(q->op, "ms-rules")) {
        rc = gs_req(&g, "GET", "/v1.0/me/mailFolders/inbox/messageRules", NULL, NULL, 0, &r);
        GraphRule *rs;
        int n = !rc && ok2xx(&r) ? graph_parse_rules(r.body, r.blen, &rs) : -1;
        if (n >= 0) { jb_raw(&o, "{\"rules\":"); graph_rules_app_json(&o, rs, n); jb_raw(&o, "}"); free(rs); reply_done(q->id, &o); }
        else if (!rc && ok2xx(&r)) reply_err(q->id, "answer", "");
        else reply_rc(q->id, &g, rc, rc ? NULL : &r);
    } else if (!strcmp(q->op, "ms-rule-save") || !strcmp(q->op, "ms-rule-enable") || !strcmp(q->op, "ms-rule-delete")) {
        const char *rid = json_str(args, "id");
        if (rid && *rid && !graph_id_ok(rid)) { reply_err(q->id, "bad-args", ""); rc = 1; goto out; }
        int locked = 0, exists = 0;
        if (rid && *rid && strcmp(q->op, "ms-rule-delete")) {
            /* a rule Mail can't show in full (forwarding, other conditions) is never rewritten: only switched or removed */
            rc = gs_req(&g, "GET", "/v1.0/me/mailFolders/inbox/messageRules", NULL, NULL, 0, &r);
            GraphRule *rs;
            int n = !rc && ok2xx(&r) ? graph_parse_rules(r.body, r.blen, &rs) : -1;
            if (!rc) http_resp_free(&r);
            if (n < 0) { reply_rc(q->id, &g, rc ? rc : 0, NULL); rc = 1; goto out; }
            for (int i = 0; i < n; i++) if (!strcmp(rs[i].id, rid)) { exists = 1; locked = rs[i].locked; }
            free(rs);
            if (!exists) { reply_err(q->id, "not-found", ""); rc = 1; goto out; }
        }
        jb_raw(&p, "/v1.0/me/mailFolders/inbox/messageRules");
        if (rid && *rid) { jb_raw(&p, "/"); graph_path_id(&p, rid); }
        const char *method;
        if (!strcmp(q->op, "ms-rule-delete")) { if (!rid || !*rid) { reply_err(q->id, "bad-args", ""); rc = 1; goto out; } method = "DELETE"; }
        else if (!strcmp(q->op, "ms-rule-enable")) {
            if (!rid || !*rid) { reply_err(q->id, "bad-args", ""); rc = 1; goto out; }
            jb_printf(&body, "{\"isEnabled\":%s}", json_bool(args, "enabled", 1) ? "true" : "false");
            method = "PATCH";
        } else {
            GraphRule rule;
            if (locked) { reply_err(q->id, "locked", ""); rc = 1; goto out; }
            if (graph_rule_from_app(json_get(args, "rule"), &rule) || graph_rule_json(&body, &rule)) { reply_err(q->id, "bad-args", ""); rc = 1; goto out; }
            method = rid && *rid ? "PATCH" : "POST";
        }
        rc = p.oom || body.oom ? -1 : gs_req(&g, method, p.p, body.n ? "application/json" : NULL, body.n ? body.p : NULL, body.n, &r);
        if (!rc && (ok2xx(&r) || (!strcmp(method, "DELETE") && r.status == 404))) {
            char nid[GRAPH_ID_MAX + 1], et[8];
            created(&r, nid, sizeof nid, et, sizeof et, 0);
            jb_raw(&o, "{\"ok\":true,\"id\":"); jb_str(&o, nid[0] ? nid : rid ? rid : ""); jb_raw(&o, "}");
            reply_done(q->id, &o);
        } else reply_rc(q->id, &g, rc, rc ? NULL : &r);
    } else { reply_err(q->id, "unknown-op", q->op); rc = 1; }
out:
    if (!rc) http_resp_free(&r);
    jb_free(&o);
    jb_free(&body);
    jb_free(&p);
    gs_close(&g);
    json_free(&d);
}

/* ---- the thread ---- */

static int64_t last_sync(const char *id) {
    for (int i = 0; i < 64; i++) if (!strcmp(synced[i], id)) return synced_at[i];
    return 0;
}

static void mark_synced(const char *id) {
    int slot = -1;
    for (int i = 0; i < 64; i++) { if (!strcmp(synced[i], id)) { slot = i; break; } if (slot < 0 && !synced[i][0]) slot = i; }
    if (slot < 0) slot = 0;
    scopy(synced[slot], sizeof synced[slot], id);
    synced_at[slot] = (int64_t)time(NULL);
}

static void *graph_main(void *arg) {
    (void)arg;
    for (;;) {
        /* requests first */
        for (;;) {
            pthread_mutex_lock(&qmu);
            GReq *q = qhead;
            if (q) { qhead = q->next; if (!qhead) qtail = NULL; qlen--; }
            pthread_mutex_unlock(&qmu);
            if (!q) break;
            run_request(q);
            free(q->json);
            free(q);
        }
        pthread_mutex_lock(&qmu);
        int now_wanted = wanted;
        wanted = 0;
        pthread_mutex_unlock(&qmu);
        /* the accounts that are due (copied ids: the list may change meanwhile) */
        char ids[64][40];
        int n = 0;
        pthread_mutex_lock(&G);
        for (int i = 0; i < naccounts && n < 64; i++) if (graph_account(accounts[i])) scopy(ids[n++], sizeof ids[0], accounts[i]->id);
        pthread_mutex_unlock(&G);
        int64_t now = (int64_t)time(NULL), next = SYNC_EVERY;
        for (int i = 0; i < n; i++) {
            int64_t last = last_sync(ids[i]);
            if (!now_wanted && last && now - last < SYNC_EVERY) { if (SYNC_EVERY - (now - last) < next) next = SYNC_EVERY - (now - last); continue; }
            pthread_mutex_lock(&G);
            Account *a = acct_get(ids[i]);
            int ok = graph_account(a);
            pthread_mutex_unlock(&G);
            if (!ok) continue;
            mark_synced(ids[i]);
            sync_account(a);
            /* a request that came meanwhile goes first */
            pthread_mutex_lock(&qmu);
            int more = qhead != NULL;
            pthread_mutex_unlock(&qmu);
            if (more) break;
        }
        struct pollfd p = { wake_fd, POLLIN, 0 };
        pthread_mutex_lock(&qmu);
        int busy = qhead != NULL || wanted;
        pthread_mutex_unlock(&qmu);
        if (!busy) poll(&p, 1, (int)(next > 0 ? next : 1) * 1000);
        uint64_t v;
        if (read(wake_fd, &v, sizeof v) < 0) { /* nothing signalled */ }
    }
    return NULL;
}

void graph_start(void) {
    if (wake_fd >= 0) return;
    wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (wake_fd < 0) return;
    pthread_t t;
    if (pthread_create(&t, NULL, graph_main, NULL) == 0) pthread_detach(t);
}
