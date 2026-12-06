/* toolsd.c — Mail stage 7's screener, blocked senders, receipts box and Snooze while Mail is closed (docs/MAIL.md "Beyond
 * the classic client"). Mail sends its tools.json lists with "tools-set" whenever they change; lord-maild keeps them in
 * its own sealed cache file (fs_write, cachecrypt.c) and:
 *
 *   - after an Inbox sync, moves the new mail (uids above a per-account mark; old mail is left alone) by the same rules as
 *     apps/mail/toolsmodel.js (toolsp.c): a blocked sender's to Junk, an unknown sender's to the screener's folder, a
 *     receipt to the receipts folder (only folders Mail already made);
 *   - once a minute, brings each due snoozed message back to the Inbox, unread, and tells Mail ("tools-woke").
 *
 * Sorting only: no security meaning (the same moves Mail makes with its usual requests). Bounded like normalizeTools. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "maild.h"
#include "toolsp.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define T_ADDRS 5000
#define T_SNOOZED 2000
#define T_ACCTS 64

typedef struct { char acct[41], screen[201], receipts[201], snoozed[201]; } TFolders;
typedef struct { char acct[41], folder[501], subject[301]; long long date, until; } TSnooze;
typedef struct { char acct[41]; ToolsMark m; } TMark;

static pthread_mutex_t tm = PTHREAD_MUTEX_INITIALIZER;
static int have;
static ToolsRules rules;
static TFolders tf[T_ACCTS];
static int ntf;
static TSnooze *sn;
static int nsn;
static TMark marks[T_ACCTS];
static int nmarks;

static void cpy(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }

static void set_from(FocusSet *s, const JVal *arr) {
    focus_set_free(s);
    focus_set_init(s);
    int k = 0;
    for (const JVal *e = arr && arr->type == J_ARR ? arr->kid : NULL; e && k < T_ADDRS; e = e->next)
        if (e->type == J_STR && e->len && e->len <= 254) { focus_set_add(s, e->str); k++; }
}

/* tm held: the lists from a tools object (Mail's normalizeTools, or the saved file); marks only from the saved file */
static void apply(const JVal *o, int with_marks) {
    rules.screener = json_bool(o, "screener", 0);
    rules.receipts = json_bool(o, "receipts", 0);
    set_from(&rules.approved, json_get(o, "approved"));
    set_from(&rules.blocked, json_get(o, "blocked"));
    set_from(&rules.vip, json_get(o, "vip"));
    ntf = 0;
    const JVal *f = json_get(o, "folders");
    for (const JVal *e = f && f->type == J_OBJ ? f->kid : NULL; e && ntf < T_ACCTS; e = e->next) {
        if (!e->key || strlen(e->key) > 40 || e->type != J_OBJ) continue;
        TFolders *t = &tf[ntf++];
        memset(t, 0, sizeof *t);
        cpy(t->acct, sizeof t->acct, e->key);
        const char *a = json_str(e, "screen"), *b = json_str(e, "receipts"), *c = json_str(e, "snoozed");
        if (a && strlen(a) <= 200) cpy(t->screen, sizeof t->screen, a);
        if (b && strlen(b) <= 200) cpy(t->receipts, sizeof t->receipts, b);
        if (c && strlen(c) <= 200) cpy(t->snoozed, sizeof t->snoozed, c);
    }
    const JVal *s = json_get(o, "snoozed");
    TSnooze *ns = calloc(T_SNOOZED, sizeof *ns);
    int n = 0;
    for (const JVal *e = s && s->type == J_ARR ? s->kid : NULL; ns && e && n < T_SNOOZED; e = e->next) {
        const char *acct = json_str(e, "acct"), *folder = json_str(e, "folder"), *subj = json_str(e, "subject");
        double until = json_num(e, "until", 0), date = json_num(e, "date", 0);
        if (!acct || !folder || strlen(acct) > 40 || strlen(folder) > 500 || until <= 0) continue;
        TSnooze *x = &ns[n++];
        cpy(x->acct, sizeof x->acct, acct);
        cpy(x->folder, sizeof x->folder, folder);
        snprintf(x->subject, sizeof x->subject, "%.300s", subj ? subj : "");
        x->until = (long long)until;
        x->date = date > 0 ? (long long)date : 0;
    }
    free(sn);
    sn = ns;
    nsn = ns ? n : 0;
    if (with_marks) {
        nmarks = 0;
        const JVal *m = json_get(o, "marks");
        for (const JVal *e = m && m->type == J_OBJ ? m->kid : NULL; e && nmarks < T_ACCTS; e = e->next) {
            if (!e->key || strlen(e->key) > 40 || e->type != J_ARR || e->len != 2) continue;
            TMark *k = &marks[nmarks++];
            cpy(k->acct, sizeof k->acct, e->key);
            k->m.validity = (uint32_t)e->kid->num;
            k->m.uid = (uint32_t)e->kid->next->num;
        }
    }
    have = 1;
}

static void put_set(JBuf *b, const char *key, const FocusSet *s) {
    jb_printf(b, ",\"%s\":[", key);
    int first = 1;
    for (size_t i = 0; i < s->cap; i++) if (s->slot[i]) { if (!first) jb_raw(b, ","); first = 0; jb_str(b, s->slot[i]); }
    jb_raw(b, "]");
}

/* tm held */
static void save(void) {
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"v\":1,\"screener\":%s,\"receipts\":%s", rules.screener ? "true" : "false", rules.receipts ? "true" : "false");
    put_set(&b, "approved", &rules.approved);
    put_set(&b, "blocked", &rules.blocked);
    put_set(&b, "vip", &rules.vip);
    jb_raw(&b, ",\"folders\":{");
    for (int i = 0; i < ntf; i++) {
        if (i) jb_raw(&b, ",");
        jb_str(&b, tf[i].acct);
        jb_raw(&b, ":{\"screen\":"); jb_str(&b, tf[i].screen);
        jb_raw(&b, ",\"receipts\":"); jb_str(&b, tf[i].receipts);
        jb_raw(&b, ",\"snoozed\":"); jb_str(&b, tf[i].snoozed);
        jb_raw(&b, "}");
    }
    jb_raw(&b, "},\"snoozed\":[");
    for (int i = 0; i < nsn; i++) {
        if (i) jb_raw(&b, ",");
        jb_raw(&b, "{\"acct\":"); jb_str(&b, sn[i].acct);
        jb_raw(&b, ",\"folder\":"); jb_str(&b, sn[i].folder);
        jb_raw(&b, ",\"subject\":"); jb_str(&b, sn[i].subject);
        jb_printf(&b, ",\"date\":%lld,\"until\":%lld}", sn[i].date, sn[i].until);
    }
    jb_raw(&b, "],\"marks\":{");
    for (int i = 0; i < nmarks; i++) {
        if (i) jb_raw(&b, ",");
        jb_str(&b, marks[i].acct);
        jb_printf(&b, ":[%u,%u]", marks[i].m.validity, marks[i].m.uid);
    }
    jb_raw(&b, "}}");
    if (!b.oom && fs_write("tools.json", b.p, b.n)) fprintf(stderr, "lord-maild: tools.json not saved\n");
    jb_free(&b);
}

void tools_load(void) {
    size_t len = 0;
    char *t = fs_read("tools.json", &len, 8u << 20);
    JDoc d;
    pthread_mutex_lock(&tm);
    focus_set_init(&rules.approved); focus_set_init(&rules.blocked); focus_set_init(&rules.vip);
    if (t && !json_parse(t, len, &d, NULL, 0)) { if (d.root && d.root->type == J_OBJ) apply(d.root, 1); json_free(&d); }
    pthread_mutex_unlock(&tm);
    free(t);
}

static TMark *mark_of(const char *acct);

/* "tools-set": Mail's lists (its tools.json, normalizeTools); the marks stay lord-maild's own. When the lists turn the
 * arrival rules on (none was before), every account's mark goes to its Inbox's top as it is now: the first mail that
 * arrives after is sorted even with Mail closed, and nothing that was already there is (QA ws226: the mark was only set
 * by the first sync after, which was the one that brought that mail). */
void tools_set(uint32_t id, const JVal *args) {
    const JVal *o = args ? json_get(args, "tools") : NULL;
    if (!o || o->type != J_OBJ) { reply_err(id, "bad-tools", ""); return; }
    pthread_mutex_lock(&G);
    pthread_mutex_lock(&tm);
    int was = have && tools_rules_on(&rules);
    apply(o, 0);
    if (!was && tools_rules_on(&rules)) {
        for (int i = 0; i < naccounts; i++) {
            Account *a = accounts[i];
            if (!a || a->stop || strcmp(a->kind, "mail")) continue;
            Folder *in = store_folder(a, "INBOX", 0);
            TMark *mk = mark_of(a->id);
            if (!mk) continue;
            uint32_t top = 0;
            for (int k = 0; in && k < in->n; k++) if (in->msgs[k].uid > top) top = in->msgs[k].uid;
            if (in && in->uidnext && in->uidnext - 1 > top) top = in->uidnext - 1;
            tools_mark_start(&mk->m, in ? in->uidvalidity : 0, top);
        }
    }
    save();
    pthread_mutex_unlock(&tm);
    pthread_mutex_unlock(&G);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"server\":true}");
    reply_done(id, &b);
}

static Folder *special(Account *a, const char *sp) {
    FolderList *fl = store_folders(a);
    for (int i = 0; fl && i < fl->n; i++) if (!strcmp(fl->f[i]->special, sp)) return fl->f[i];
    return NULL;
}
static const TFolders *folders_of(const char *acct) { for (int i = 0; i < ntf; i++) if (!strcmp(tf[i].acct, acct)) return &tf[i]; return NULL; }
static TMark *mark_of(const char *acct) {
    for (int i = 0; i < nmarks; i++) if (!strcmp(marks[i].acct, acct)) return &marks[i];
    if (nmarks >= T_ACCTS) return NULL;
    TMark *k = &marks[nmarks++];
    memset(k, 0, sizeof *k);
    cpy(k->acct, sizeof k->acct, acct);
    return k;
}

static void queue_move(Account *a, const char *from, const uint32_t *uids, int n, const char *to) {
    if (!n) return;
    Job *j = job_new(J_MOVE, 0, 2);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"to\":");
    jb_str(&b, to);
    jb_raw(&b, "}");
    uint32_t *u = malloc(sizeof *u * (size_t)n);
    if (!j || !u || b.oom) { if (j) job_free(j); free(u); jb_free(&b); return; }
    memcpy(u, uids, sizeof *u * (size_t)n);
    snprintf(j->folder, sizeof j->folder, "%s", from);
    j->uids = u;
    j->nuids = n;
    j->arg = b.p;
    j->arglen = b.n;
    job_push(a, j);
}

/* after an Inbox sync: the new mail (uids above the account's mark) by the arrival rules */
void tools_on_inbox(Account *a) {
    pthread_mutex_lock(&tm);
    int on = have && tools_rules_on(&rules);
    pthread_mutex_unlock(&tm);
    if (!on) return;
    char to[3][512] = { "", "", "" };
    uint32_t *lists[3] = { NULL, NULL, NULL };
    int counts[3] = { 0, 0, 0 }, changed = 0;
    pthread_mutex_lock(&G);
    pthread_mutex_lock(&tm);
    Folder *in = store_folder(a, "INBOX", 0), *junk = special(a, "junk");
    TMark *mk = mark_of(a->id);
    const TFolders *f = folders_of(a->id);
    if (in && mk && in->n) {
        uint32_t maxuid = 0, from = 0;
        for (int i = 0; i < in->n; i++) if (in->msgs[i].uid > maxuid) maxuid = in->msgs[i].uid;
        if (tools_mark_sync(&mk->m, in->uidvalidity, maxuid, &from, &changed)) {
            if (junk && junk != in) snprintf(to[0], sizeof to[0], "%s", junk->name);
            if (f && f->screen[0] && store_folder(a, f->screen, 0)) snprintf(to[1], sizeof to[1], "%s", f->screen);
            if (f && f->receipts[0] && store_folder(a, f->receipts, 0)) snprintf(to[2], sizeof to[2], "%s", f->receipts);
            for (int k = 0; k < 3; k++) lists[k] = malloc(sizeof *lists[k] * (size_t)in->n);
            for (int i = 0; i < in->n; i++) {
                const Msg *m = &in->msgs[i];
                if (m->uid <= from || away_has(m->uid, AWAY_MOVED)) continue;     /* a rule already moved it */
                int act = tools_arrival(&rules, m->from_email, m->subject);
                int k = act == TA_BLOCK ? 0 : act == TA_SCREEN ? 1 : act == TA_RECEIPT ? 2 : -1;
                if (k >= 0 && to[k][0] && lists[k]) {
                    lists[k][counts[k]++] = m->uid;
                    if (k < 2) away_add(m->uid, AWAY_MOVED | AWAY_DISCARD);          /* Junk or the screener: no automatic reply */
                }
            }
        }
    }
    if (changed) save();
    pthread_mutex_unlock(&tm);
    pthread_mutex_unlock(&G);
    for (int k = 0; k < 3; k++) { queue_move(a, "INBOX", lists[k], counts[k], to[k]); free(lists[k]); }
}

/* once a minute: the due snoozed messages back to the Inbox, unread. Jobs and events go out after the locks */
typedef struct { Account *a; char folder[512]; uint32_t uid; JBuf ev; } Woke;

static void tick(void) {
    long long now = (long long)time(NULL) * 1000;
    Woke w[16];
    int nw = 0;
    pthread_mutex_lock(&G);
    pthread_mutex_lock(&tm);
    int changed = 0;
    for (int i = 0; i < nsn && nw < 16;) {
        TSnooze *s = &sn[i];
        Account *a = s->until <= now ? acct_get(s->acct) : NULL;
        Folder *f = a ? store_folder(a, s->folder, 0) : NULL;
        if (!a || !f || !f->synced) { i++; continue; }              /* not due, or its folder isn't known yet */
        uint32_t uid = 0;
        for (int k = f->n - 1; k >= 0 && !uid; k--) {
            const Msg *m = &f->msgs[k];
            if (!strcmp(m->subject ? m->subject : "", s->subject) && (!s->date || m->date * 1000 == s->date)) uid = m->uid;
        }
        Woke *x = &w[nw++];
        x->a = a;
        x->uid = uid;
        snprintf(x->folder, sizeof x->folder, "%s", f->name);
        jb_init(&x->ev);                                           /* Mail drops it from its own list */
        jb_raw(&x->ev, "{\"ev\":\"tools-woke\",\"acct\":");
        jb_str(&x->ev, s->acct);
        jb_raw(&x->ev, ",\"subject\":");
        jb_str(&x->ev, s->subject);
        jb_printf(&x->ev, ",\"until\":%lld,\"moved\":%s}", s->until, uid ? "true" : "false");
        memmove(&sn[i], &sn[i + 1], sizeof *sn * (size_t)(nsn - i - 1));
        nsn--;
        changed = 1;
    }
    if (changed) save();
    pthread_mutex_unlock(&tm);
    pthread_mutex_unlock(&G);
    for (int i = 0; i < nw; i++) {
        if (w[i].uid) {
            Job *j = job_new(J_FLAGS, 0, 2);
            JBuf b;
            jb_init(&b);
            jb_raw(&b, "{\"remove\":[\"seen\"]}");
            uint32_t *u = malloc(sizeof *u);
            if (j && u && !b.oom) {
                u[0] = w[i].uid;
                snprintf(j->folder, sizeof j->folder, "%s", w[i].folder);
                j->uids = u; j->nuids = 1; j->arg = b.p; j->arglen = b.n;
                job_push(w[i].a, j);
            } else { if (j) job_free(j); free(u); jb_free(&b); }
            queue_move(w[i].a, w[i].folder, &w[i].uid, 1, "INBOX");
        }
        send_event(&w[i].ev);
    }
}

static void *ticker(void *u) {
    (void)u;
    sleep(10);
    for (;;) { tick(); sleep(60); }
    return NULL;
}

void tools_start(void) {
    tools_load();
    pthread_t th;
    if (!pthread_create(&th, NULL, ticker, NULL)) pthread_detach(th);
}
