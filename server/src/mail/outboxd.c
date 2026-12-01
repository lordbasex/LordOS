/* outboxd.c — lord-maild's outbox ("send later", Undo send), follow-ups, and the small requests the compose window
 * needs (replied, time zones, picked and signature images). See outbox.h for the files and docs/MAIL.md "Compose".
 *
 * The outbox and follow-up files are only touched with omu held. The entry being delivered right now (osending)
 * cannot be cancelled, sent now or rescheduled. Due times are kept in memory (read from the files once) so the
 * sender thread never rereads every message just to learn when to wake. */
#include "maild.h"
#include "compose.h"
#include "outbox.h"
#include "graph.h"
#include "ical.h"
#include "mime.h"
#include "../ui/tzif.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define IMGFILE_MAX ((size_t)8 << 20)      /* a picture picked for the compose window */
#define RETRY_AUTH_MS 30000.0              /* no password yet: try again (the password also wakes the sender) */
#define RETRY_NET_MS  60000.0              /* the server was unreachable */
#define NET_GIVEUP_MS (3.0 * 86400 * 1000) /* … for at most three days past its time */

static pthread_mutex_t omu = PTHREAD_MUTEX_INITIALIZER;
static double odue[OUTBOX_MAX];            /* send time (ms) of each entry, 0 = none */
static double oretry[OUTBOX_MAX];          /* not before (ms), in memory only */
static int oindexed;
static int osending = -1;
static double fdue[FOLLOWUP_MAX];
static double fretry[FOLLOWUP_MAX];
static int findexed;
static int fsending = -1;                  /* the follow-up being checked or sent again right now */

double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)(ts.tv_nsec / 1000000);
}

static void ev_simple(const char *name) {
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"ev\":\"%s\"}", name);
    send_event(&b);
}

static void ob_rel(int k, char *out, size_t cap) { snprintf(out, cap, "outbox/%d.json", k); }
static void fu_rel(int k, const char *ext, char *out, size_t cap) { snprintf(out, cap, "followup/%d.%s", k, ext); }

/* omu held */
static void ob_index(void) {
    if (oindexed) return;
    oindexed = 1;
    for (int k = 0; k < OUTBOX_MAX; k++) {
        char rel[64];
        ob_rel(k, rel, sizeof rel);
        odue[k] = 0;
        if (!fs_exists(rel)) continue;
        size_t n;
        char *t = fs_read(rel, &n, (size_t)64 << 20);
        OutboxEntry e;
        if (t && !outbox_entry_parse(t, n, &e)) { odue[k] = e.send_at > 0 ? e.send_at : 1; outbox_entry_free(&e); }
        else fs_unlink(rel);                 /* not an entry: it can never be sent */
        free(t);
    }
}

static void fu_index(void) {
    if (findexed) return;
    findexed = 1;
    for (int k = 0; k < FOLLOWUP_MAX; k++) {
        char rel[64];
        fu_rel(k, "json", rel, sizeof rel);
        fdue[k] = 0;
        if (!fs_exists(rel)) continue;
        size_t n;
        char *t = fs_read(rel, &n, 1 << 20);
        FollowEntry e;
        if (t && !followup_entry_parse(t, n, &e)) { fdue[k] = e.due > 0 ? e.due : 1; followup_entry_free(&e); }
        else { fs_unlink(rel); fu_rel(k, "eml", rel, sizeof rel); fs_unlink(rel); }
        free(t);
    }
}

int outbox_put(Account *a, const JVal *m, const char *raw, size_t rl, const char *msgid, double at, int hold, int atts, int *id) {
    JBuf b;
    jb_init(&b);
    int r = outbox_entry_write(&b, a->id, at, msgid, m, raw, rl, json_get(m, "src"), hold, atts);
    if (r) { jb_free(&b); return r; }
    pthread_mutex_lock(&omu);
    ob_index();
    fs_mkdirs("outbox");
    int k = 0;
    for (; k < OUTBOX_MAX; k++) { char rel[64]; ob_rel(k, rel, sizeof rel); if (!odue[k] && !fs_exists(rel)) break; }
    if (k == OUTBOX_MAX) { pthread_mutex_unlock(&omu); jb_free(&b); return -4; }
    char rel[64];
    ob_rel(k, rel, sizeof rel);
    int ok = fs_write(rel, b.p, b.n) == 0;
    if (ok) { odue[k] = at > 0 ? at : 1; oretry[k] = 0; *id = k; }
    pthread_mutex_unlock(&omu);
    jb_free(&b);
    if (!ok) return -1;
    ev_simple("outbox-changed");
    sender_wake();
    return 0;
}

/* transient: the connection never came (the next try may work) */
static int net_transient(const char *err) {
    return !strcmp(err, "dns") || !strcmp(err, "connect") || !strcmp(err, "timeout") || !strcmp(err, "busy");
}

static void send_failed(const char *acct, const char *subject, const char *err) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"send-failed\",\"acct\":"); jb_str(&b, acct);
    jb_raw(&b, ",\"subject\":"); jb_str(&b, subject ? subject : "");
    jb_raw(&b, ",\"error\":"); jb_str(&b, err);
    jb_raw(&b, "}");
    send_event(&b);
}

double outbox_run(void) {
    double next = 0;
    pthread_mutex_lock(&omu);
    ob_index();
    for (int k = 0; k < OUTBOX_MAX; k++) {
        if (!odue[k]) continue;
        double now = now_ms(), when = odue[k] > oretry[k] ? odue[k] : oretry[k];
        if (when > now) { if (!next || when < next) next = when; continue; }
        char rel[64];
        ob_rel(k, rel, sizeof rel);
        size_t n;
        char *t = fs_read(rel, &n, (size_t)64 << 20);
        OutboxEntry e;
        if (!t || outbox_entry_parse(t, n, &e)) { free(t); fs_unlink(rel); odue[k] = 0; continue; }
        if (json_str(e.doc.root, "server")) {
            /* handed to the account's Microsoft server, which sends it at its time (graph.c): only the local copy goes */
            fs_unlink(rel);
            odue[k] = 0;
            pthread_mutex_unlock(&omu);
            sent_event(e.acct, e.msgid ? e.msgid : "", json_str(e.env, "subject"), 1);
            ev_simple("outbox-changed");
            pthread_mutex_lock(&omu);
            outbox_entry_free(&e);
            free(t);
            continue;
        }
        Account *a = acct_get(e.acct);
        if (!a) {
            /* not running (paused, or the accounts are not loaded yet): kept; removing the account drops it */
            oretry[k] = now + RETRY_AUTH_MS;
            if (!next || oretry[k] < next) next = oretry[k];
            outbox_entry_free(&e);
            free(t);
            continue;
        }
        osending = k;
        pthread_mutex_unlock(&omu);
        char err[300] = "";
        int r = mail_deliver(a, e.env, e.raw, e.rawlen, err, sizeof err);
        if (!r) followup_record(a, e.msgid, e.env, e.raw, e.rawlen);
        pthread_mutex_lock(&omu);
        osending = -1;
        int changed = 1;
        if (!r) { fs_unlink(rel); odue[k] = 0; sent_event(a->id, e.msgid ? e.msgid : "", json_str(e.env, "subject"), 1); }
        else if (r == -2) { oretry[k] = now_ms() + RETRY_AUTH_MS; changed = 0; }           /* no password yet: keep it */
        else if (net_transient(err) && now_ms() - e.send_at < NET_GIVEUP_MS) { oretry[k] = now_ms() + RETRY_NET_MS; changed = 0; }
        else { send_failed(a->id, json_str(e.env, "subject"), err); fs_unlink(rel); odue[k] = 0; }
        if (odue[k]) { double w = odue[k] > oretry[k] ? odue[k] : oretry[k]; if (!next || w < next) next = w; }
        outbox_entry_free(&e);
        free(t);
        if (changed) { pthread_mutex_unlock(&omu); ev_simple("outbox-changed"); pthread_mutex_lock(&omu); }
    }
    pthread_mutex_unlock(&omu);
    return next;
}

void outbox_drop_account(const char *acct) {
    int changed = 0;
    pthread_mutex_lock(&omu);
    ob_index();
    fu_index();
    for (int k = 0; k < OUTBOX_MAX; k++) {
        if (!odue[k] || k == osending) continue;
        char rel[64];
        ob_rel(k, rel, sizeof rel);
        size_t n;
        char *t = fs_read(rel, &n, (size_t)64 << 20);
        OutboxEntry e;
        if (t && !outbox_entry_parse(t, n, &e)) {
            if (!strcmp(e.acct, acct)) { fs_unlink(rel); odue[k] = 0; changed = 1; }
            outbox_entry_free(&e);
        }
        free(t);
    }
    for (int k = 0; k < FOLLOWUP_MAX; k++) {
        if (!fdue[k]) continue;
        char rel[64];
        fu_rel(k, "json", rel, sizeof rel);
        size_t n;
        char *t = fs_read(rel, &n, 1 << 20);
        FollowEntry e;
        if (t && !followup_entry_parse(t, n, &e)) {
            if (!strcmp(e.acct, acct)) { fs_unlink(rel); fu_rel(k, "eml", rel, sizeof rel); fs_unlink(rel); fdue[k] = 0; }
            followup_entry_free(&e);
        }
        free(t);
    }
    pthread_mutex_unlock(&omu);
    if (changed) ev_simple("outbox-changed");
}

/* ---- replies (the `replied` op and follow-ups) ---- */

static uint64_t h64s(const char *s, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 1099511628211ull; }
    return h;
}

typedef struct { uint64_t h; int idx; } Want;
static int want_cmp(const void *a, const void *b) {
    uint64_t x = ((const Want *)a)->h, y = ((const Want *)b)->h;
    return x < y ? -1 : x > y;
}

static void match_list(const char *list, const Want *w, int nw, char **ids, int *hit) {
    if (!list || !*list) return;
    const char *p = list, *end = list + strlen(list), *t;
    size_t tl;
    for (int k = 0; k < 500 && mid_next(&p, end, &t, &tl); k++) {
        Want key = { h64s(t, tl), 0 };
        const Want *f = bsearch(&key, w, (size_t)nw, sizeof *w, want_cmp);
        if (!f) continue;
        /* equal hashes sit next to each other */
        while (f > w && f[-1].h == key.h) f--;
        for (; f < w + nw && f->h == key.h; f++) if (strlen(ids[f->idx]) == tl && !memcmp(ids[f->idx], t, tl)) hit[f->idx] = 1;
    }
}

/* For every id (all of the same account): is there a cached message not from the account's own address that answers
 * it (the id in its In-Reply-To or References)? G held. */
static void replied_scan(Account *a, char **ids, int n, int *hit) {
    Want *w = malloc((size_t)(n ? n : 1) * sizeof *w);
    if (!w) return;
    for (int i = 0; i < n; i++) { w[i].h = h64s(ids[i], strlen(ids[i])); w[i].idx = i; }
    qsort(w, (size_t)n, sizeof *w, want_cmp);
    FolderList *fl = store_folders(a);
    for (int k = 0; fl && k < fl->n; k++) {
        Folder *f = fl->f[k];
        for (int m = 0; m < f->n; m++) {
            const Msg *x = &f->msgs[m];
            if (x->from_email && !strcasecmp(x->from_email, a->email)) continue;
            match_list(x->inreplyto, w, n, ids, hit);
            match_list(x->refs, w, n, ids, hit);
        }
    }
    free(w);
}

static int has_reply(Account *a, const char *msgid) {
    char id[MID_MAX + 3];
    if (mid_norm(msgid, id, sizeof id)) return 0;
    char *ids[1] = { id };
    int hit = 0;
    pthread_mutex_lock(&G);
    replied_scan(a, ids, 1, &hit);
    pthread_mutex_unlock(&G);
    return hit;
}

static void op_replied(uint32_t rid, const JVal *args) {
    const JVal *items = json_get(args, "items");
    if (!items || items->type != J_ARR) { reply_err(rid, "bad-args", ""); return; }
    if (items->len > REPLIED_MAX) { reply_err(rid, "too-many", ""); return; }
    int n = (int)items->len;
    char **ids = calloc((size_t)(n ? n : 1), sizeof *ids);
    const char **accts = calloc((size_t)(n ? n : 1), sizeof *accts);
    int *hit = calloc((size_t)(n ? n : 1), sizeof *hit), *done = calloc((size_t)(n ? n : 1), sizeof *done);
    if (!ids || !accts || !hit || !done) { free(ids); free(accts); free(hit); free(done); reply_err(rid, "memory", ""); return; }
    int i = 0;
    for (const JVal *x = items->kid; x; x = x->next, i++) {
        accts[i] = json_str(x, "acct");
        char tmp[MID_MAX + 3];
        const char *mid = json_str(x, "msgid");
        if (accts[i] && mid && !mid_norm(mid, tmp, sizeof tmp)) ids[i] = strdup(tmp);
        if (!ids[i]) done[i] = 1;          /* unusable item: false */
    }
    pthread_mutex_lock(&G);
    for (int s = 0; s < n; s++) {
        if (done[s]) continue;
        /* every item of this account in one pass over its messages */
        Account *a = acct_get(accts[s]);
        char **grp = calloc((size_t)n, sizeof *grp);
        int *gidx = calloc((size_t)n, sizeof *gidx), *ghit = calloc((size_t)n, sizeof *ghit), g = 0;
        if (!grp || !gidx || !ghit) { free(grp); free(gidx); free(ghit); break; }
        for (int t = s; t < n; t++) if (!done[t] && !strcmp(accts[t], accts[s])) { grp[g] = ids[t]; gidx[g++] = t; done[t] = 1; }
        if (a && !strcmp(a->kind, "mail")) {
            replied_scan(a, grp, g, ghit);
            for (int q = 0; q < g; q++) hit[gidx[q]] = ghit[q];
        }
        free(grp); free(gidx); free(ghit);
    }
    pthread_mutex_unlock(&G);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"replied\":[");
    for (int k = 0; k < n; k++) jb_printf(&b, "%s%s", k ? "," : "", hit[k] ? "true" : "false");
    jb_raw(&b, "]}");
    for (int k = 0; k < n; k++) free(ids[k]);
    free(ids); free(accts); free(hit); free(done);
    reply_done(rid, &b);
}

/* ---- follow-ups ---- */

void followup_record(Account *a, const char *msgid, const JVal *env, const char *raw, size_t rl) {
    const JVal *fu = json_get(env, "followUp");
    if (!fu || fu->type != J_OBJ || !msgid) return;
    double due = json_num(fu, "due", 0);
    int resend = json_bool(fu, "resend", 0);
    if (!isfinite(due) || due <= 0) return;
    JBuf b;
    jb_init(&b);
    if (followup_entry_write(&b, a->id, msgid, env, due, resend)) { jb_free(&b); return; }
    pthread_mutex_lock(&omu);
    fu_index();
    fs_mkdirs("followup");
    int k = 0;
    char rel[64];
    for (; k < FOLLOWUP_MAX; k++) { fu_rel(k, "json", rel, sizeof rel); if (!fdue[k] && !fs_exists(rel)) break; }
    if (k < FOLLOWUP_MAX) {
        int ok = 1;
        if (resend) { char er[64]; fu_rel(k, "eml", er, sizeof er); ok = fs_write(er, raw, rl) == 0; }
        if (ok && fs_write(rel, b.p, b.n) == 0) { fdue[k] = due; fretry[k] = 0; }
    } else fprintf(stderr, "lord-maild: follow-ups full: not kept\n");
    pthread_mutex_unlock(&omu);
    jb_free(&b);
}

static void fu_event(const char *name, const FollowEntry *e, int with_to) {
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"ev\":\"%s\",\"acct\":", name); jb_str(&b, e->acct);
    jb_raw(&b, ",\"msgid\":"); jb_str(&b, e->msgid);
    jb_raw(&b, ",\"subject\":"); jb_str(&b, e->subject);
    if (with_to) {
        jb_raw(&b, ",\"to\":[");
        int f = 1;
        for (const JVal *x = e->to ? e->to->kid : NULL; x; x = x->next) if (x->type == J_STR && compose_email_ok(x->str)) { if (!f) jb_raw(&b, ","); jb_str(&b, x->str); f = 0; }
        jb_raw(&b, "]");
    }
    jb_raw(&b, "}");
    send_event(&b);
}

/* The copy sent again when nobody answered: a new Message-ID and Date, threaded under the original. */
static int followup_resend(Account *a, const FollowEntry *e, int k, char *err, size_t ecap) {
    char rel[64];
    fu_rel(k, "eml", rel, sizeof rel);
    size_t n;
    char *raw = fs_read(rel, &n, (size_t)40 << 20);
    if (!raw) { snprintf(err, ecap, "missing"); return -1; }
    const char *at = strchr(a->email, '@');
    if (!at) { free(raw); snprintf(err, ecap, "bad sender address"); return -1; }
    char rnd[40], newid[400], date[64];
    unsigned long long r1 = (unsigned long long)h64s(raw, n) ^ (unsigned long long)now_ms() * 2654435761ull;
    snprintf(rnd, sizeof rnd, "%016llx%08x", r1, (unsigned)rand());
    snprintf(newid, sizeof newid, "<%s@%.300s>", rnd, at + 1);
    mime_format_date(time(NULL), date, sizeof date);
    size_t ol;
    char *out = followup_rewrite(raw, n, newid, date, e->msgid, &ol);
    free(raw);
    if (!out) { snprintf(err, ecap, "rewrite"); return -1; }
    int r = mail_deliver(a, e->env, out, ol, err, ecap);
    free(out);
    return r;
}

void followup_run(void) {
    pthread_mutex_lock(&omu);
    fu_index();
    for (int k = 0; k < FOLLOWUP_MAX; k++) {
        if (!fdue[k]) continue;
        double now = now_ms(), when = fdue[k] > fretry[k] ? fdue[k] : fretry[k];
        if (when > now) continue;
        char rel[64];
        fu_rel(k, "json", rel, sizeof rel);
        size_t n;
        char *t = fs_read(rel, &n, 1 << 20);
        FollowEntry e;
        if (!t || followup_entry_parse(t, n, &e)) { free(t); fs_unlink(rel); fu_rel(k, "eml", rel, sizeof rel); fs_unlink(rel); fdue[k] = 0; continue; }
        Account *a = acct_get(e.acct);
        if (!a) { fretry[k] = now + RETRY_AUTH_MS; followup_entry_free(&e); free(t); continue; }
        fsending = k;
        pthread_mutex_unlock(&omu);
        int drop = 1;
        double retry = 0;
        if (has_reply(a, e.msgid)) fu_event("followup-replied", &e, 0);
        else if (e.resend) {
            char err[300] = "";
            int r = followup_resend(a, &e, k, err, sizeof err);
            if (!r) fu_event("followup-resent", &e, 1);
            else if (r == -2 || (net_transient(err) && now - e.due < NET_GIVEUP_MS)) { drop = 0; retry = now_ms() + (r == -2 ? RETRY_AUTH_MS : RETRY_NET_MS); }
            else send_failed(a->id, e.subject, err);
        } else fu_event("followup-due", &e, 1);
        pthread_mutex_lock(&omu);
        fsending = -1;
        if (!drop) fretry[k] = retry;
        else if (fdue[k]) { fs_unlink(rel); fu_rel(k, "eml", rel, sizeof rel); fs_unlink(rel); fdue[k] = 0; }
        followup_entry_free(&e);
        free(t);
    }
    pthread_mutex_unlock(&omu);
}

/* ---- requests ---- */

static void ok_reply(uint32_t id) { JBuf b; jb_init(&b); jb_raw(&b, "{\"ok\":true}"); reply_done(id, &b); }

typedef struct { int k; double at; const char *acct; OutboxEntry e; char *t; } Item;
static int item_cmp(const void *x, const void *y) {
    double a = ((const Item *)x)->at, b = ((const Item *)y)->at;
    return a < b ? -1 : a > b;
}

static void emails(JBuf *b, const char *key, const JVal *arr) {
    jb_printf(b, ",\"%s\":[", key);
    int f = 1;
    for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x; x = x->next) {
        const char *e = json_str(x, "email");
        if (!compose_email_ok(e)) continue;
        if (!f) jb_raw(b, ",");
        jb_str(b, e);
        f = 0;
    }
    jb_raw(b, "]");
}

static int raw_atts(const char *raw, size_t n) {
    MimeMsg *mm = malloc(sizeof *mm);
    if (!mm) return 0;
    mime_parse(raw, n, mm);
    int c = 0;
    for (int i = 0; i < mm->nparts; i++) if (outbox_file_part(&mm->parts[i]) && !mm->parts[i].cid[0]) c++;
    free(mm);
    return c;
}

static void op_outbox_list(uint32_t id) {
    Item *it = calloc(OUTBOX_MAX, sizeof *it);
    if (!it) { reply_err(id, "memory", ""); return; }
    int n = 0;
    pthread_mutex_lock(&omu);
    ob_index();
    for (int k = 0; k < OUTBOX_MAX; k++) {
        if (!odue[k]) continue;
        char rel[64];
        ob_rel(k, rel, sizeof rel);
        size_t l;
        char *t = fs_read(rel, &l, (size_t)64 << 20);
        if (!t || outbox_entry_parse(t, l, &it[n].e)) { free(t); continue; }
        it[n].k = k; it[n].at = it[n].e.send_at; it[n].t = t;
        n++;
    }
    int sending = osending;
    pthread_mutex_unlock(&omu);
    qsort(it, (size_t)n, sizeof *it, item_cmp);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"items\":[");
    for (int i = 0; i < n; i++) {
        OutboxEntry *e = &it[i].e;
        jb_printf(&b, "%s{\"id\":%d,\"acct\":", i ? "," : "", it[i].k); jb_str(&b, e->acct);
        jb_printf(&b, ",\"sendAt\":%.0f,\"subject\":", e->send_at);
        jb_str(&b, json_str(e->env, "subject") ? json_str(e->env, "subject") : "");
        emails(&b, "to", json_get(e->env, "to"));
        emails(&b, "cc", json_get(e->env, "cc"));
        jb_raw(&b, ",\"msgid\":"); jb_str(&b, e->msgid ? e->msgid : "");
        jb_printf(&b, ",\"size\":%zu,\"atts\":%d,\"editable\":%s,\"hold\":%s,\"sending\":%s,\"server\":%s}", e->rawlen,
                  e->atts >= 0 ? e->atts : raw_atts(e->raw, e->rawlen), e->src ? "true" : "false", e->hold ? "true" : "false",
                  it[i].k == sending ? "true" : "false", json_str(e->doc.root, "server") ? "true" : "false");
        outbox_entry_free(e);
        free(it[i].t);
    }
    jb_raw(&b, "]}");
    free(it);
    reply_done(id, &b);
}

/* ---- entries handed to a Microsoft server (graph.c) ---- */

int outbox_server_candidates(const char *acct, double after, int *ks, int max) {
    int n = 0;
    pthread_mutex_lock(&omu);
    ob_index();
    for (int k = 0; k < OUTBOX_MAX && n < max; k++) {
        if (!odue[k] || k == osending || odue[k] < after) continue;
        char rel[64];
        ob_rel(k, rel, sizeof rel);
        size_t l;
        char *t = fs_read(rel, &l, (size_t)64 << 20);
        OutboxEntry e;
        if (t && !outbox_entry_parse(t, l, &e)) {
            if (!strcmp(e.acct, acct) && !e.hold && !json_str(e.doc.root, "server") && !json_get(e.doc.root, "serverTried")) ks[n++] = k;
            outbox_entry_free(&e);
        }
        free(t);
    }
    pthread_mutex_unlock(&omu);
    return n;
}

int outbox_server_set(int k, double at, const char *gid, int tried) {
    if (k < 0 || k >= OUTBOX_MAX) return -1;
    pthread_mutex_lock(&omu);
    ob_index();
    char rel[64];
    ob_rel(k, rel, sizeof rel);
    int ok = 0;
    if (odue[k] && k != osending) {
        size_t n;
        char *t = fs_read(rel, &n, (size_t)64 << 20);
        OutboxEntry e;
        if (t && !outbox_entry_parse(t, n, &e)) {
            if (e.send_at == at) {
                JBuf b;
                jb_init(&b);
                jb_raw(&b, "{");
                int first = 1;
                for (const JVal *f = e.doc.root->kid; f; f = f->next) {
                    if (!strcmp(f->key, "server") || !strcmp(f->key, "serverTried")) continue;
                    if (!first) jb_raw(&b, ",");
                    first = 0;
                    jb_str(&b, f->key); jb_raw(&b, ":");
                    jv_write(&b, f, 1);
                }
                if (gid && *gid) { jb_raw(&b, ",\"server\":"); jb_str(&b, gid); }
                if (tried) jb_raw(&b, ",\"serverTried\":true");
                jb_raw(&b, "}");
                ok = !b.oom && fs_write(rel, b.p, b.n) == 0;
                jb_free(&b);
            }
            outbox_entry_free(&e);
        }
        free(t);
    }
    pthread_mutex_unlock(&omu);
    if (ok) ev_simple("outbox-changed");
    return ok ? 0 : -1;
}

int outbox_server_done(int k, double at) {
    if (k < 0 || k >= OUTBOX_MAX) return -1;
    char rel[64], acct[64] = "", msgid[MID_MAX + 1] = "", subject[1000] = "";
    ob_rel(k, rel, sizeof rel);
    int ok = 0;
    pthread_mutex_lock(&omu);
    ob_index();
    if (odue[k] && k != osending) {
        size_t n;
        char *t = fs_read(rel, &n, (size_t)64 << 20);
        OutboxEntry e;
        if (t && !outbox_entry_parse(t, n, &e)) {
            if (e.send_at == at) {
                snprintf(acct, sizeof acct, "%s", e.acct);
                snprintf(msgid, sizeof msgid, "%s", e.msgid ? e.msgid : "");
                snprintf(subject, sizeof subject, "%s", json_str(e.env, "subject") ? json_str(e.env, "subject") : "");
                ok = fs_unlink(rel) == 0 || errno == ENOENT;
                if (ok) odue[k] = 0;
            }
            outbox_entry_free(&e);
        }
        free(t);
    }
    pthread_mutex_unlock(&omu);
    if (!ok) return -1;
    sent_event(acct, msgid, subject, 1);
    ev_simple("outbox-changed");
    return 0;
}

/* cancel / send now / reschedule */
static void op_outbox_change(uint32_t id, const char *op, const JVal *args) {
    int k;
    if (outbox_id_get(args, "id", OUTBOX_MAX, &k)) { reply_err(id, "bad-id", ""); return; }
    {
        /* an entry its Microsoft server holds: the server's copy goes first (graph.c), then this runs again */
        char rel[64], acct[64] = "", gid[GRAPH_ID_MAX + 1] = "";
        double sat = 0;
        ob_rel(k, rel, sizeof rel);
        pthread_mutex_lock(&omu);
        ob_index();
        size_t n;
        char *t = odue[k] ? fs_read(rel, &n, (size_t)64 << 20) : NULL;
        OutboxEntry e;
        if (t && !outbox_entry_parse(t, n, &e)) {
            const char *g = json_str(e.doc.root, "server");
            if (g && graph_id_ok(g)) { snprintf(gid, sizeof gid, "%s", g); snprintf(acct, sizeof acct, "%s", e.acct); sat = e.send_at; }
            outbox_entry_free(&e);
        }
        free(t);
        pthread_mutex_unlock(&omu);
        if (gid[0]) { graph_outbox_change(id, op, args, k, sat, acct, gid); return; }
    }
    double at = 0;
    if (!strcmp(op, "outbox-reschedule")) {
        at = json_num(args, "sendAt", 0);
        if (!outbox_time_ok(at, now_ms(), OUTBOX_AHEAD_MS)) { reply_err(id, "bad-time", ""); return; }
        at = floor(at);
    }
    pthread_mutex_lock(&omu);
    ob_index();
    char rel[64];
    ob_rel(k, rel, sizeof rel);
    if (!odue[k]) { pthread_mutex_unlock(&omu); reply_err(id, "not-found", ""); return; }
    if (k == osending) { pthread_mutex_unlock(&omu); reply_err(id, "sending", ""); return; }
    int ok = 1;
    if (!strcmp(op, "outbox-cancel")) { ok = fs_unlink(rel) == 0 || errno == ENOENT; if (ok) odue[k] = 0; }
    else {
        if (!at) at = floor(now_ms());
        size_t n;
        char *t = fs_read(rel, &n, (size_t)64 << 20);
        OutboxEntry e;
        ok = 0;
        if (t && !outbox_entry_parse(t, n, &e)) {
            /* the same entry with another time: every other field written back as it was read */
            JBuf b;
            jb_init(&b);
            jb_raw(&b, "{");
            int first = 1;
            for (const JVal *f = e.doc.root->kid; f; f = f->next) {
                if (!strcmp(f->key, "sendAt")) continue;
                if (!first) jb_raw(&b, ",");
                first = 0;
                jb_str(&b, f->key); jb_raw(&b, ":");
                jv_write(&b, f, 1);
            }
            jb_printf(&b, ",\"sendAt\":%.0f}", at);
            ok = !b.oom && fs_write(rel, b.p, b.n) == 0;
            jb_free(&b);
            outbox_entry_free(&e);
        }
        free(t);
        if (ok) { odue[k] = at; oretry[k] = 0; }
    }
    pthread_mutex_unlock(&omu);
    if (!ok) { reply_err(id, "write", ""); return; }
    ev_simple("outbox-changed");
    sender_wake();
    ok_reply(id);
}

static void op_outbox_open(uint32_t id, const JVal *args) {
    int k;
    if (outbox_id_get(args, "id", OUTBOX_MAX, &k)) { reply_err(id, "bad-id", ""); return; }
    pthread_mutex_lock(&omu);
    ob_index();
    char rel[64];
    ob_rel(k, rel, sizeof rel);
    size_t n = 0;
    char *t = odue[k] ? fs_read(rel, &n, (size_t)64 << 20) : NULL;
    pthread_mutex_unlock(&omu);
    OutboxEntry e;
    if (!t || outbox_entry_parse(t, n, &e)) { free(t); reply_err(id, "not-found", ""); return; }
    MimeMsg *mm = malloc(sizeof *mm);
    if (!mm) { outbox_entry_free(&e); free(t); reply_err(id, "memory", ""); return; }
    mime_parse(e.raw, e.rawlen, mm);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"src\":");
    if (e.src) jv_write(&b, e.src, 1); else jb_raw(&b, "null");
    jb_raw(&b, ",\"env\":{\"subject\":"); jb_str(&b, json_str(e.env, "subject") ? json_str(e.env, "subject") : "");
    static const char *const lists[] = { "to", "cc", "bcc" };
    for (int l = 0; l < 3; l++) {
        jb_printf(&b, ",\"%s\":[", lists[l]);
        const JVal *arr = json_get(e.env, lists[l]);
        int f = 1;
        for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x; x = x->next) {
            const char *em = json_str(x, "email"), *nm = json_str(x, "name");
            if (!compose_email_ok(em)) continue;
            if (!f) jb_raw(&b, ",");
            f = 0;
            jb_raw(&b, "{\"email\":"); jb_str(&b, em);
            jb_raw(&b, ",\"name\":"); jb_str(&b, nm ? nm : "");
            jb_raw(&b, "}");
        }
        jb_raw(&b, "]");
    }
    jb_raw(&b, "},\"atts\":[");
    int first = 1, failed = 0;
    for (int i = 0; i < mm->nparts && !failed; i++) {
        const MimePart *p = &mm->parts[i];
        if (!outbox_file_part(p)) continue;
        size_t dl = 0;
        char *data = mime_decode_body(p, &dl);
        if (!data) { failed = 1; break; }
        char name[256], path[700], dir[400];
        mime_safe_filename(p->filename[0] ? p->filename : "attachment", name, sizeof name);
        snprintf(dir, sizeof dir, "att/%s/outbox-%d-%d", e.acct, k, i);
        snprintf(path, sizeof path, "%s/%s", dir, name);
        fs_mkdirs(dir);
        if (fs_write(path, data, dl)) { free(data); failed = 1; break; }
        free(data);
        char type[120];
        snprintf(type, sizeof type, "%s/%s", p->type, p->subtype);
        if (!first) jb_raw(&b, ",");
        first = 0;
        jb_raw(&b, "{\"name\":"); jb_str(&b, name);
        jb_printf(&b, ",\"size\":%zu,\"type\":", dl); jb_str(&b, type);
        if (p->cid[0] && strcmp(p->disposition, "attachment")) { jb_raw(&b, ",\"cid\":"); jb_str(&b, p->cid); }
        jb_raw(&b, ",\"path\":"); jb_str(&b, path);
        jb_raw(&b, "}");
    }
    jb_raw(&b, "]}");
    free(mm);
    outbox_entry_free(&e);
    free(t);
    if (failed) { jb_free(&b); reply_err(id, "write", ""); return; }
    reply_done(id, &b);
}

typedef struct { double at; int k; FollowEntry e; char *t; } FItem;
static int fitem_cmp(const void *x, const void *y) {
    double a = ((const FItem *)x)->at, b = ((const FItem *)y)->at;
    return a < b ? -1 : a > b;
}

static void op_followups(uint32_t id) {
    FItem *it = calloc(FOLLOWUP_MAX, sizeof *it);
    if (!it) { reply_err(id, "memory", ""); return; }
    int n = 0;
    pthread_mutex_lock(&omu);
    fu_index();
    for (int k = 0; k < FOLLOWUP_MAX; k++) {
        if (!fdue[k]) continue;
        char rel[64];
        fu_rel(k, "json", rel, sizeof rel);
        size_t l;
        char *t = fs_read(rel, &l, 1 << 20);
        if (!t || followup_entry_parse(t, l, &it[n].e)) { free(t); continue; }
        it[n].k = k; it[n].at = it[n].e.due; it[n].t = t;
        n++;
    }
    pthread_mutex_unlock(&omu);
    qsort(it, (size_t)n, sizeof *it, fitem_cmp);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"items\":[");
    for (int i = 0; i < n; i++) {
        FollowEntry *e = &it[i].e;
        jb_printf(&b, "%s{\"id\":%d,\"acct\":", i ? "," : "", it[i].k); jb_str(&b, e->acct);
        jb_raw(&b, ",\"msgid\":"); jb_str(&b, e->msgid);
        jb_raw(&b, ",\"subject\":"); jb_str(&b, e->subject);
        jb_raw(&b, ",\"to\":[");
        int f = 1;
        for (const JVal *x = e->to ? e->to->kid : NULL; x; x = x->next) if (x->type == J_STR && compose_email_ok(x->str)) { if (!f) jb_raw(&b, ","); jb_str(&b, x->str); f = 0; }
        jb_printf(&b, "],\"due\":%.0f,\"resend\":%s}", e->due, e->resend ? "true" : "false");
        followup_entry_free(e);
        free(it[i].t);
    }
    jb_raw(&b, "]}");
    free(it);
    reply_done(id, &b);
}

static void op_followup_cancel(uint32_t id, const JVal *args) {
    int k;
    if (outbox_id_get(args, "id", FOLLOWUP_MAX, &k)) { reply_err(id, "bad-id", ""); return; }
    pthread_mutex_lock(&omu);
    fu_index();
    int found = fdue[k] != 0;
    if (found && k == fsending) { pthread_mutex_unlock(&omu); reply_err(id, "sending", ""); return; }
    if (found) {
        char rel[64];
        fu_rel(k, "json", rel, sizeof rel); fs_unlink(rel);
        fu_rel(k, "eml", rel, sizeof rel); fs_unlink(rel);
        fdue[k] = 0;
    }
    pthread_mutex_unlock(&omu);
    if (!found) { reply_err(id, "not-found", ""); return; }
    ok_reply(id);
}

/* ---- time zones (the isolated app has no zone database of its own) ---- */

static int zone_exists(const char *z) {
    char path[160];
    snprintf(path, sizeof path, "/usr/share/zoneinfo/%s", z);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 44 && st.st_size <= (1 << 20);
    close(fd);
    return ok;
}

static void op_tz(uint32_t id, const JVal *args) {
    const JVal *zv = json_get(args, "zone");
    const char *zone = NULL;
    if (zv && zv->type != J_NULL) {
        if (zv->type != J_STR || !tz_zone_valid(zv->str)) { reply_err(id, "bad-zone", ""); return; }
        if (!zone_exists(zv->str)) { reply_err(id, "unknown-zone", zv->str); return; }
        zone = zv->str;
    }
    int64_t wall;
    if (tz_wall_parse(json_get(args, "wall"), &wall)) { reply_err(id, "bad-time", ""); return; }
    pthread_mutex_lock(&G);
    const char *name = zone ? zone : ic_local_zone();
    char zn[80];
    snprintf(zn, sizeof zn, "%s", name && *name ? name : "UTC");
    int64_t utc = ic_wall_to_utc(wall, zone);
    int32_t off = ic_zone_offset(zone, utc);
    pthread_mutex_unlock(&G);
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"utc\":%lld,\"offset\":%d,\"zone\":", (long long)utc * 1000, (int)off);
    jb_str(&b, zn);
    jb_raw(&b, "}");
    reply_done(id, &b);
}

static void op_tz_zones(uint32_t id) {
    int fd = open("/usr/share/zoneinfo/zone1970.tab", O_RDONLY | O_CLOEXEC);
    char *txt = NULL;
    size_t n = 0;
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (256 << 10) && (txt = malloc((size_t)st.st_size + 1))) {
        while (n < (size_t)st.st_size) {
            ssize_t r = read(fd, txt + n, (size_t)st.st_size - n);
            if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
            n += (size_t)r;
        }
    }
    if (fd >= 0) close(fd);
    char (*names)[64] = malloc(sizeof *names * TZ_ZONES_MAX);
    if (!names) { free(txt); reply_err(id, "memory", ""); return; }
    int cnt = txt ? tz_tab_parse(txt, n, names, TZ_ZONES_MAX) : 0;
    free(txt);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"zones\":[");
    for (int i = 0; i < cnt; i++) { if (i) jb_raw(&b, ","); jb_str(&b, names[i]); }
    free(names);
    jb_raw(&b, "],\"local\":");
    pthread_mutex_lock(&G);
    const char *lz = ic_local_zone();
    jb_str(&b, lz && *lz ? lz : "UTC");
    pthread_mutex_unlock(&G);
    jb_raw(&b, "}");
    reply_done(id, &b);
}

/* ---- images: a picture picked for the compose window, signature images ---- */

enum { IMG_FILE, IMG_SIG_PUT, IMG_SIG };
typedef struct { uint32_t id; int kind, fd, maxw; char sid[24]; } ImgJob;

static char *fd_bytes(int fd, size_t max, size_t *n) {
    struct stat st;
    *n = 0;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (size_t)st.st_size > max) return NULL;
    char *b = malloc((size_t)st.st_size);
    if (!b) return NULL;
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = pread(fd, b + got, (size_t)st.st_size - got, (off_t)got);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
        got += (size_t)r;
    }
    if (got != (size_t)st.st_size) { free(b); return NULL; }
    *n = got;
    return b;
}

static void *img_thread(void *arg) {
    ImgJob *j = arg;
    size_t n = 0;
    char *data = NULL;
    if (j->kind == IMG_FILE) {
        data = fd_bytes(j->fd, IMGFILE_MAX, &n);
        if (!data) { reply_err(j->id, "too-big", ""); goto out; }
        if (!img_sniff_ext((unsigned char *)data, n)) { reply_err(j->id, "not-image", ""); goto out; }
    } else if (j->kind == IMG_SIG_PUT) {
        data = fd_bytes(j->fd, SIGIMG_MAX_BYTES, &n);
        if (!data) { reply_err(j->id, "too-big", ""); goto out; }
        const char *ext = img_sniff_ext((unsigned char *)data, n);
        if (!ext || !strcmp(ext, "bmp")) { reply_err(j->id, "not-image", ""); goto out; }
        int w, h;
        /* decoded at most one pixel past the limit: a bigger picture comes back as 1025 on its long side */
        uint32_t *px = img_decode((unsigned char *)data, n, SIGIMG_MAX_SIDE + 1, SIGIMG_MAX_SIDE + 1, &w, &h);
        if (!px) { reply_err(j->id, "decode", ""); goto out; }
        free(px);
        if (w > SIGIMG_MAX_SIDE || h > SIGIMG_MAX_SIDE) { reply_err(j->id, "too-large", ""); goto out; }
        char sid[24], rel[64];
        sigimg_name((unsigned char *)data, n, ext, sid, sizeof sid);
        snprintf(rel, sizeof rel, "sigimg/%s", sid);
        fs_mkdirs("sigimg");
        if (!fs_exists(rel) && fs_write(rel, data, n)) { reply_err(j->id, "write", ""); goto out; }
        JBuf b;
        jb_init(&b);
        jb_raw(&b, "{\"id\":"); jb_str(&b, sid);
        jb_printf(&b, ",\"w\":%d,\"h\":%d}", w, h);
        reply_done(j->id, &b);
        goto out;
    } else {
        char rel[64];
        snprintf(rel, sizeof rel, "sigimg/%s", j->sid);
        data = fs_read(rel, &n, SIGIMG_MAX_BYTES);
        if (!data) { reply_err(j->id, "not-found", ""); goto out; }
    }
    {
        int w, h;
        uint32_t *px = img_decode((unsigned char *)data, n, j->maxw, 4096, &w, &h);
        if (!px) { reply_err(j->id, "decode", ""); goto out; }
        reply_image(j->id, px, w, h);
        free(px);
    }
out:
    free(data);
    if (j->fd >= 0) close(j->fd);
    free(j);
    return NULL;
}

static void img_start(uint32_t id, int kind, const JVal *args, int *fds, int nfds) {
    int fd = -1;
    if (kind != IMG_SIG) {
        if (nfds != 1 || fds[0] < 0) { reply_err(id, "bad-args", "one file"); return; }
    } else if (nfds) { reply_err(id, "bad-args", ""); return; }
    const char *sid = json_str(args, "id");
    if (kind == IMG_SIG && !sigimg_id_ok(sid)) { reply_err(id, "bad-id", ""); return; }
    ImgJob *j = calloc(1, sizeof *j);
    if (!j) { reply_err(id, "memory", ""); return; }
    if (kind != IMG_SIG) { fd = fds[0]; fds[0] = -1; }
    j->id = id; j->kind = kind; j->fd = fd;
    j->maxw = (int)json_num(args, "maxw", 1200);
    if (j->maxw < 16 || j->maxw > 4096) j->maxw = 1200;
    if (sid && kind == IMG_SIG) snprintf(j->sid, sizeof j->sid, "%s", sid);
    pthread_t th;
    if (!pthread_create(&th, NULL, img_thread, j)) pthread_detach(th);
    else { if (fd >= 0) close(fd); free(j); reply_err(id, "busy", ""); }
}

int outbox_handle(uint32_t id, const char *op, const JVal *args, int *fds, int nfds) {
    if (!strcmp(op, "outbox")) op_outbox_list(id);
    else if (!strcmp(op, "outbox-cancel") || !strcmp(op, "outbox-send-now") || !strcmp(op, "outbox-reschedule")) op_outbox_change(id, op, args);
    else if (!strcmp(op, "outbox-open")) op_outbox_open(id, args);
    else if (!strcmp(op, "followups")) op_followups(id);
    else if (!strcmp(op, "followup-cancel")) op_followup_cancel(id, args);
    else if (!strcmp(op, "replied")) op_replied(id, args);
    else if (!strcmp(op, "tz")) op_tz(id, args);
    else if (!strcmp(op, "tz-zones")) op_tz_zones(id);
    else if (!strcmp(op, "image-file")) img_start(id, IMG_FILE, args, fds, nfds);
    else if (!strcmp(op, "sig-image-put")) img_start(id, IMG_SIG_PUT, args, fds, nfds);
    else if (!strcmp(op, "sig-image")) img_start(id, IMG_SIG, args, fds, nfds);
    else if (!strcmp(op, "sig-image-del")) {
        const char *sid = json_str(args, "id");
        if (!sigimg_id_ok(sid)) { reply_err(id, "bad-id", ""); return 1; }
        char rel[64];
        snprintf(rel, sizeof rel, "sigimg/%s", sid);
        int had = fs_unlink(rel) == 0;
        JBuf b;
        jb_init(&b);
        jb_printf(&b, "{\"ok\":true,\"removed\":%s}", had ? "true" : "false");
        reply_done(id, &b);
    } else if (!strcmp(op, "recovery-put")) {
        /* a compose window's state, kept here until its draft is on the server (outbox.h "recovery copies") */
        int slot = recover_slot(args);
        if (slot < 0) { reply_err(id, "bad-slot", ""); return 1; }
        JBuf b;
        jb_init(&b);
        int r = recover_entry_write(&b, json_get(args, "data"));
        if (r) { jb_free(&b); reply_err(id, r == -2 ? "too-big" : r == -3 ? "bad-data" : "memory", ""); return 1; }
        char rel[32];
        snprintf(rel, sizeof rel, "recovery/%d", slot);
        /* the cache refuses to write while its key hasn't come (cachecrypt.c): Mail then says the copy is not kept */
        int w = fs_write(rel, b.p, b.n);
        if (b.p) explicit_bzero(b.p, b.n);
        jb_free(&b);
        if (w) reply_err(id, "store", "");
        else { JBuf o; jb_init(&o); jb_raw(&o, "{\"ok\":true}"); reply_done(id, &o); }
    } else if (!strcmp(op, "recovery-del")) {
        int slot = recover_slot(args);
        if (slot < 0) { reply_err(id, "bad-slot", ""); return 1; }
        char rel[32];
        snprintf(rel, sizeof rel, "recovery/%d", slot);
        fs_unlink(rel);
        JBuf o;
        jb_init(&o);
        jb_raw(&o, "{\"ok\":true}");
        reply_done(id, &o);
    } else if (!strcmp(op, "recovery-list")) {
        JBuf b;
        jb_init(&b);
        jb_raw(&b, "{\"items\":[");
        int first = 1;
        for (int slot = 0; slot < RECOVER_SLOTS; slot++) {
            char rel[32];
            snprintf(rel, sizeof rel, "recovery/%d", slot);
            size_t len;
            char *raw = fs_read(rel, &len, RECOVER_MAX);
            if (!raw) continue;
            recover_entry_list(&b, &first, slot, raw, len);
            explicit_bzero(raw, len);
            free(raw);
        }
        jb_raw(&b, "]}");
        reply_done(id, &b);
    } else return 0;
    return 1;
}
