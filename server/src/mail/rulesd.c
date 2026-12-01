/* rulesd.c — lord-maild runs Mail's rules (rules.h, docs/MAIL.md "Rules"; Mail roadmap stage 6).
 *
 *   on new mail     after each Inbox sync (imap.c), the rules marked "new" for the Inbox's messages that came since the
 *                   last time (a per-account mark in "rules/<acct>"; the first time only sets the mark: old mail is left
 *                   alone)
 *   rules-run       {"id"?}: one rule (any "when"), or every rule marked "manual", over the whole Inbox (the person's
 *                   Run Now)
 *   rules-test      {"rule":{…},"days":30}: what a rule would catch in the last days, without doing anything
 *
 * A rule only does what the person could do with the mouse: move, Trash (only where the account has a Trash folder:
 * never deleted for good), Junk, mark read, flag, label. */
#include "maild.h"
#include "rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RULES_SCAN_MAX 20000            /* messages looked at by one run */
#define RULES_TEST_LIST 50

static Rule rules[RULES_MAX];
static int nrules;
static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;

void rules_on_config(const JVal *cfg) {
    pthread_mutex_lock(&rmu);
    nrules = rules_parse(json_get(cfg, "rules"), rules, RULES_MAX);
    pthread_mutex_unlock(&rmu);
}

/* the folder with this special role (G held) */
static Folder *special(Account *a, const char *sp) {
    FolderList *fl = store_folders(a);
    for (int i = 0; fl && i < fl->n; i++) if (!strcmp(fl->f[i]->special, sp) && !fl->f[i]->noselect) return fl->f[i];
    return NULL;
}

static void rmsg(const Msg *m, RuleMsg *r) {
    *r = (RuleMsg){ m->from_name, m->from_email, m->to, m->cc, m->subject, m->preview, m->att != 0, (m->flags & F_BULK) != 0 };
}

/* What the rules decided for one account's Inbox: uids per action */
typedef struct { uint32_t *u; int n, cap; } UList;
typedef struct {
    UList seen, flag, label[MAIL_LABELS], trash, junk;
    struct { char to[512]; UList l; } mv[16];
    int nmv;
} Plan;

/* at most cap uids: decide() adds a message to a list once, so cap (the Inbox's size) is never passed */
static void ul_add(UList *l, uint32_t uid, int cap) {
    if (!l->u) { l->cap = cap > 0 ? cap : 1; l->u = malloc(sizeof *l->u * (size_t)l->cap); }
    if (l->u && l->n < l->cap) l->u[l->n++] = uid;
}

static void plan_free(Plan *p) {
    free(p->seen.u); free(p->flag.u); free(p->trash.u); free(p->junk.u);
    for (int i = 0; i < MAIL_LABELS; i++) free(p->label[i].u);
    for (int i = 0; i < p->nmv; i++) free(p->mv[i].l.u);
}

/* the rules in rs (in order) for one message: its actions into the plan, each list at most once (rules.c
 * rules_decide); 1 if one matched */
static int decide(const Rule *rs, int n, const Msg *m, Plan *p, int cap, const char *trash, const char *junk, const char *inbox, const char *arch) {
    RuleMsg rm;
    rmsg(m, &rm);
    RuleDecision d;
    if (!rules_decide(rs, n, &rm, &d)) return 0;
    if (d.read && !(m->flags & F_SEEN)) ul_add(&p->seen, m->uid, cap);
    if (d.flag && !(m->flags & F_FLAGGED)) ul_add(&p->flag, m->uid, cap);
    for (int k = 0; k < MAIL_LABELS; k++) if ((d.labels & label_bit(k + 1)) && !(m->flags & label_bit(k + 1))) ul_add(&p->label[k], m->uid, cap);
    if (d.place == RA_TRASH && trash) { ul_add(&p->trash, m->uid, cap); away_add(m->uid, AWAY_MOVED | AWAY_DISCARD); }
    else if (d.place == RA_JUNK && junk) { ul_add(&p->junk, m->uid, cap); away_add(m->uid, AWAY_MOVED | AWAY_DISCARD); }
    else if (d.place == RA_MOVE && d.folder && strcmp(d.folder, inbox)) {
        /* "Archive" (a rule written in words) is the account's own archive folder when it has one */
        const char *to = arch && !strcmp(d.folder, "Archive") ? arch : d.folder;
        int k = 0;
        while (k < p->nmv && strcmp(p->mv[k].to, to)) k++;
        if (k == p->nmv && p->nmv < 16) { snprintf(p->mv[k].to, sizeof p->mv[k].to, "%s", to); p->nmv++; }
        if (k < p->nmv) { ul_add(&p->mv[k].l, m->uid, cap); away_add(m->uid, AWAY_MOVED); }
    }
    return 1;
}

static void push_flags(Account *a, UList *l, const char *flag) {
    if (!l->n) return;
    Job *j = job_new(J_FLAGS, 0, 3);
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"add\":[\"%s\"]}", flag);
    if (!j || b.oom) { jb_free(&b); if (j) job_free(j); return; }
    snprintf(j->folder, sizeof j->folder, "INBOX");
    j->uids = l->u; j->nuids = l->n; l->u = NULL; l->n = 0;
    j->arg = b.p; j->arglen = b.n;
    /* the list shows it at once, as the person's own clicks do */
    pthread_mutex_lock(&G);
    Folder *f = store_folder(a, "INBOX", 0);
    uint64_t bit = !strcmp(flag, "seen") ? F_SEEN : !strcmp(flag, "flagged") ? F_FLAGGED : label_bit(label_slot(flag, strlen(flag)));
    for (int i = 0; f && bit && i < j->nuids; i++) {
        Msg *m = store_msg(f, j->uids[i]);
        if (!m || (m->flags & bit)) continue;
        m->flags |= bit;
        if (bit == F_SEEN) f->unread--;
        f->dirty = 1; f->version++;
    }
    if (f) store_save(a, f);
    pthread_mutex_unlock(&G);
    job_push(a, j);
}

static void push_move(Account *a, UList *l, const char *to, int trash) {
    if (!l->n) return;
    Job *j = job_new(trash ? J_DELETE : J_MOVE, 0, 2);
    JBuf b;
    jb_init(&b);
    if (trash) jb_raw(&b, "{}");
    else { jb_raw(&b, "{\"to\":"); jb_str(&b, to); jb_raw(&b, "}"); }
    if (!j || b.oom) { jb_free(&b); if (j) job_free(j); return; }
    snprintf(j->folder, sizeof j->folder, "INBOX");
    j->uids = l->u; j->nuids = l->n; l->u = NULL; l->n = 0;
    j->arg = b.p; j->arglen = b.n;
    job_push(a, j);
}

static void plan_push(Account *a, Plan *p, const char *junk) {
    /* flags first: a move gives the messages new numbers */
    push_flags(a, &p->seen, "seen");
    push_flags(a, &p->flag, "flagged");
    for (int i = 0; i < MAIL_LABELS; i++) { char f[12]; snprintf(f, sizeof f, "label%d", i + 1); push_flags(a, &p->label[i], f); }
    push_move(a, &p->trash, NULL, 1);
    if (junk && *junk) push_move(a, &p->junk, junk, 0);
    for (int i = 0; i < p->nmv; i++) push_move(a, &p->mv[i].l, p->mv[i].to, 0);
}

/* runs rules (n of them, already chosen) over a's Inbox: from_uid and up (0: all); the number of messages they caught */
static int run_on(Account *a, const Rule *rs, int n, uint32_t from_uid, uint32_t *max_uid) {
    Plan p;
    memset(&p, 0, sizeof p);
    char junk[512] = "";
    int hits = 0;
    pthread_mutex_lock(&G);
    Folder *in = store_folder(a, "INBOX", 0), *tr = special(a, "trash"), *jk = special(a, "junk"), *ar = special(a, "archive");
    if (jk && jk != in) snprintf(junk, sizeof junk, "%s", jk->name);
    int cap = in ? in->n : 0, looked = 0;
    for (int i = in ? in->n - 1 : -1; i >= 0 && looked < RULES_SCAN_MAX; i--) {
        const Msg *m = &in->msgs[i];
        if (max_uid && m->uid > *max_uid) *max_uid = m->uid;
        if (m->uid < from_uid || (m->flags & F_DELETED)) continue;
        looked++;
        hits += decide(rs, n, m, &p, cap, tr && tr != in ? tr->name : NULL, junk[0] ? junk : NULL, in->name, ar ? ar->name : NULL);
    }
    pthread_mutex_unlock(&G);
    plan_push(a, &p, junk);
    plan_free(&p);
    return hits;
}

/* the rules that apply to this account and when (G not held) */
static int chosen(Account *a, int when, const char *id, Rule *out) {
    int n = 0;
    pthread_mutex_lock(&rmu);
    for (int i = 0; i < nrules; i++) {
        const Rule *r = &rules[i];
        if (!r->on || (r->acct[0] && strcmp(r->acct, a->id))) continue;
        if (id ? strcmp(r->id, id) : !(r->when & when)) continue;
        out[n++] = *r;
    }
    pthread_mutex_unlock(&rmu);
    return n;
}

void rules_after_sync(Account *a) {
    if (strcmp(a->kind, "mail")) return;
    static Rule rs[RULES_MAX];          /* one worker at a time runs this (rmu2) */
    static pthread_mutex_t rmu2 = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&rmu2);
    char path[80];
    snprintf(path, sizeof path, "rules/%s", a->id);
    size_t sl = 0;
    char *st = fs_read(path, &sl, 128);
    unsigned long long uv = 0, mark = 0;
    int have = st && sscanf(st, "%llu %llu", &uv, &mark) == 2;
    free(st);
    pthread_mutex_lock(&G);
    Folder *in = store_folder(a, "INBOX", 0);
    uint32_t cur_uv = in ? in->uidvalidity : 0;
    pthread_mutex_unlock(&G);
    if (!in) { pthread_mutex_unlock(&rmu2); return; }
    uint32_t top = 0;
    int n = chosen(a, RW_NEW, NULL, rs);
    if (have && uv == cur_uv && n) run_on(a, rs, n, (uint32_t)mark + 1, &top);
    else {
        /* the first time (or the server renumbered the Inbox): only the mark, old mail is left alone */
        pthread_mutex_lock(&G);
        in = store_folder(a, "INBOX", 0);
        for (int i = 0; in && i < in->n; i++) if (in->msgs[i].uid > top) top = in->msgs[i].uid;
        pthread_mutex_unlock(&G);
    }
    if (top < mark && have && uv == cur_uv) top = (uint32_t)mark;
    char line[64];
    int ll = snprintf(line, sizeof line, "%u %u\n", cur_uv, top);
    fs_mkdirs("rules");
    if (ll > 0) fs_write(path, line, (size_t)ll);
    pthread_mutex_unlock(&rmu2);
}

/* {"op":"rules-run","id"?:"r1"} */
void rules_run_request(uint32_t id, const JVal *args) {
    const char *rid = json_str(args, "id");
    static Rule rs[RULES_MAX];
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    int total = 0;
    for (int i = 0; i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop || strcmp(a->kind, "mail")) continue;
        int n = chosen(a, RW_MANUAL, rid, rs);
        if (n) total += run_on(a, rs, n, 0, NULL);
    }
    pthread_mutex_unlock(&mu);
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"ok\":true,\"caught\":%d}", total);
    reply_done(id, &b);
}

/* {"op":"rules-test","rule":{…},"days":30} */
void rules_test_request(uint32_t id, const JVal *args) {
    Rule r;
    if (rule_parse(json_get(args, "rule"), &r)) { reply_err(id, "bad-rule", ""); return; }
    r.on = 1;
    double days = json_num(args, "days", 30);
    if (days < 1 || days > 365) days = 30;
    int64_t since = (int64_t)time(NULL) - (int64_t)days * 86400;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"items\":[");
    int count = 0, listed = 0;
    pthread_mutex_lock(&G);
    for (int i = 0; i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop || strcmp(a->kind, "mail") || (r.acct[0] && strcmp(r.acct, a->id))) continue;
        Folder *in = store_folder(a, "INBOX", 0);
        for (int k = in ? in->n - 1 : -1; k >= 0; k--) {
            const Msg *m = &in->msgs[k];
            if (m->date < since || (m->flags & F_DELETED)) continue;
            RuleMsg rm;
            rmsg(m, &rm);
            if (!rule_match(&r, &rm)) continue;
            count++;
            if (listed >= RULES_TEST_LIST) continue;
            if (listed++) jb_raw(&b, ",");
            jb_raw(&b, "{\"acct\":"); jb_str(&b, a->id);
            jb_printf(&b, ",\"uid\":%u,\"date\":%lld", m->uid, (long long)m->date * 1000);
            jb_raw(&b, ",\"from\":"); jb_str(&b, m->from_name && *m->from_name ? m->from_name : m->from_email ? m->from_email : "");
            jb_raw(&b, ",\"subject\":"); jb_str(&b, m->subject ? m->subject : "");
            jb_raw(&b, "}");
        }
    }
    pthread_mutex_unlock(&G);
    jb_printf(&b, "],\"count\":%d,\"days\":%d}", count, (int)days);
    reply_done(id, &b);
}
