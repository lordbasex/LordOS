/* autoreplyd.c — lord-maild sends an IMAP account's automatic replies (autoreply.h, docs/MAIL.md "Automatic replies";
 * Mail roadmap stage 6). After each Inbox sync, the messages that came since the last look (a mark in
 * "autoreply/<acct>.mark"; the first look only sets it) are checked with autoreply_should; the senders already answered
 * are kept in "autoreply/<acct>" (at most AUTOREPLY_SEEN_MAX, the oldest dropped). The reply is the person's own subject
 * and text, with "Auto-Submitted: auto-replied", In-Reply-To and References, not kept in Sent. At most 20 per sync. */
#include "maild.h"
#include "autoreply.h"
#include "proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define AR_PER_SYNC 20

typedef struct { char acct[40]; AutoReplyCfg c; char subject[AUTOREPLY_SUBJECT_MAX + 1]; char *text; } ArAcct;
static ArAcct ar[MAIL_MAX_ACCOUNTS];
static int nar;
static pthread_mutex_t amu = PTHREAD_MUTEX_INITIALIZER;     /* ar[] */
static pthread_mutex_t smu = PTHREAD_MUTEX_INITIALIZER;     /* one account's run at a time */

/* the text: printable, line breaks allowed */
static int text_ok(const char *s, size_t max) {
    if (!s || !*s || strlen(s) > max) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) if ((*p < 0x20 && *p != '\n' && *p != '\r' && *p != '\t') || *p == 0x7f) return 0;
    return 1;
}

void autoreply_on_config(const JVal *cfg) {
    pthread_mutex_lock(&amu);
    for (int i = 0; i < nar; i++) free(ar[i].text);
    memset(ar, 0, sizeof ar);
    nar = 0;
    const JVal *acc = json_get(cfg, "accounts");
    for (const JVal *a = acc && acc->type == J_ARR ? acc->kid : NULL; a && nar < MAIL_MAX_ACCOUNTS; a = a->next) {
        const JVal *o = json_get(a, "autoReply");
        const char *id = json_str(a, "id"), *kind = json_str(a, "kind");
        if (!o || o->type != J_OBJ || !id || strlen(id) >= 40 || (kind && strcmp(kind, "mail")) || !json_bool(o, "on", 0)) continue;
        const char *text = json_str(o, "text"), *subj = json_str(o, "subject");
        if (!text_ok(text, AUTOREPLY_TEXT_MAX) || (subj && *subj && (strlen(subj) > AUTOREPLY_SUBJECT_MAX || strpbrk(subj, "\r\n")))) continue;
        ArAcct *x = &ar[nar];
        snprintf(x->acct, sizeof x->acct, "%s", id);
        x->c.on = 1;
        x->c.days = (int)json_num(o, "days", 4);
        x->c.known_only = json_bool(o, "knownOnly", 0);
        double f = json_num(o, "from", 0), u = json_num(o, "until", 0);
        x->c.from = f > 0 ? (int64_t)(f / 1000) : 0;
        x->c.until = u > 0 ? (int64_t)(u / 1000) : 0;
        snprintf(x->subject, sizeof x->subject, "%s", subj ? subj : "");
        x->text = strdup(text);
        if (x->text) nar++;
    }
    pthread_mutex_unlock(&amu);
}

/* a copy of the account's settings (text malloc'd), or 0 when it has no automatic replies on */
static int cfg_of(const char *acct, AutoReplyCfg *c, char *subject, size_t scap, char **text) {
    int ok = 0;
    pthread_mutex_lock(&amu);
    for (int i = 0; i < nar && !ok; i++)
        if (!strcmp(ar[i].acct, acct)) { *c = ar[i].c; snprintf(subject, scap, "%s", ar[i].subject); *text = strdup(ar[i].text); ok = *text != NULL; }
    pthread_mutex_unlock(&amu);
    return ok;
}

/* the senders answered: "email\tseconds" lines */
typedef struct { char e[256]; int64_t t; } Seen;

static Seen *seen_load(const char *acct, int *n) {
    char path[80];
    snprintf(path, sizeof path, "autoreply/%s", acct);
    size_t len = 0;
    char *t = fs_read(path, &len, (size_t)AUTOREPLY_SEEN_MAX * 300);
    Seen *s = calloc(AUTOREPLY_SEEN_MAX + 1, sizeof *s);
    *n = 0;
    for (char *l = t, *e; s && l && *l && *n < AUTOREPLY_SEEN_MAX; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        long long ts;
        char em[256];
        if (sscanf(l, "%255[^\t]\t%lld", em, &ts) == 2) { snprintf(s[*n].e, sizeof s[*n].e, "%s", em); s[*n].t = ts; (*n)++; }
    }
    free(t);
    return s;
}

static void seen_save(const char *acct, const Seen *s, int n) {
    JBuf b;
    jb_init(&b);
    for (int i = 0; i < n; i++) jb_printf(&b, "%s\t%lld\n", s[i].e, (long long)s[i].t);
    char path[80];
    snprintf(path, sizeof path, "autoreply/%s", acct);
    fs_mkdirs("autoreply");
    if (!b.oom) fs_write(path, b.p ? b.p : "", b.n);
    jb_free(&b);
}

static int64_t seen_last(const Seen *s, int n, const char *email) {
    for (int i = 0; i < n; i++) if (!strcasecmp(s[i].e, email)) return s[i].t;
    return 0;
}

static void seen_put(Seen *s, int *n, const char *email, int64_t t) {
    for (int i = 0; i < *n; i++) if (!strcasecmp(s[i].e, email)) { s[i].t = t; return; }
    if (*n >= AUTOREPLY_SEEN_MAX) {               /* full: the oldest goes */
        int o = 0;
        for (int i = 1; i < *n; i++) if (s[i].t < s[o].t) o = i;
        snprintf(s[o].e, sizeof s[o].e, "%s", email);
        s[o].t = t;
        return;
    }
    snprintf(s[*n].e, sizeof s[*n].e, "%s", email);
    s[*n].t = t;
    (*n)++;
}

typedef struct { char email[256], msgid[512], subject[400]; char *refs; } Cand;

static int send_one(Account *a, const Cand *c, const char *subject, const char *text) {
    JBuf m;
    jb_init(&m);
    jb_raw(&m, "{\"acct\":"); jb_str(&m, a->id);
    jb_raw(&m, ",\"to\":[{\"email\":"); jb_str(&m, c->email); jb_raw(&m, "}]");
    char subj[600];
    if (*subject) snprintf(subj, sizeof subj, "%s", subject);
    else snprintf(subj, sizeof subj, "Auto: %s", c->subject);
    jb_raw(&m, ",\"subject\":"); jb_str(&m, subj);
    jb_raw(&m, ",\"text\":"); jb_str(&m, text);
    if (c->msgid[0] && !strpbrk(c->msgid, "\r\n")) {
        jb_raw(&m, ",\"inReplyTo\":"); jb_str(&m, c->msgid);
        char refs[3600];
        snprintf(refs, sizeof refs, "%.3000s%s%s", c->refs ? c->refs : "", c->refs && *c->refs ? " " : "", c->msgid);
        if (!strpbrk(refs, "\r\n")) { jb_raw(&m, ",\"references\":"); jb_str(&m, refs); }
    }
    jb_raw(&m, ",\"autoReply\":true,\"noSent\":true}");
    if (m.oom) { jb_free(&m); return -1; }
    JDoc d;
    int r = -1;
    if (!json_parse(m.p, m.n, &d, NULL, 0)) {
        char err[200] = "", msgid[300];
        size_t rl = 0;
        char *raw = compose_message(a, d.root, NULL, 0, &rl, msgid, sizeof msgid, err, sizeof err);
        if (raw) { r = mail_deliver(a, d.root, raw, rl, err, sizeof err); free(raw); }
        if (r) dbg("autoreply %s: %s", a->id, err);
        json_free(&d);
    }
    jb_free(&m);
    return r;
}

void autoreply_after_sync(Account *a) {
    if (strcmp(a->kind, "mail")) return;
    AutoReplyCfg c;
    char subject[AUTOREPLY_SUBJECT_MAX + 1], *text = NULL;
    char mpath[96];
    snprintf(mpath, sizeof mpath, "autoreply/%s.mark", a->id);
    int on = cfg_of(a->id, &c, subject, sizeof subject, &text);
    pthread_mutex_lock(&smu);
    size_t sl = 0;
    char *st = fs_read(mpath, &sl, 128);
    unsigned long long uv = 0, mark = 0;
    int have = st && sscanf(st, "%llu %llu", &uv, &mark) == 2;
    free(st);
    Cand *cand = NULL;
    int nc = 0;
    uint32_t top = 0, cur_uv = 0;
    char own[256];
    int64_t now = time(NULL);
    pthread_mutex_lock(&G);
    snprintf(own, sizeof own, "%s", a->email);
    Folder *in = store_folder(a, "INBOX", 0);
    if (in) {
        cur_uv = in->uidvalidity;
        for (int i = 0; i < in->n; i++) if (in->msgs[i].uid > top) top = in->msgs[i].uid;
    }
    if (on && in && have && uv == cur_uv) {
        FocusSet known;
        focus_set_init(&known);
        if (c.known_only) store_known_senders(&known);
        int sn = 0;
        Seen *seen = seen_load(a->id, &sn);
        cand = calloc(AR_PER_SYNC, sizeof *cand);
        for (int i = 0; cand && seen && i < in->n && nc < AR_PER_SYNC; i++) {
            const Msg *m = &in->msgs[i];
            if (m->uid <= mark || (m->flags & F_DELETED) || away_has(m->uid, AWAY_DISCARD)) continue;
            AutoReplyMsg am = { m->from_email, m->to, m->cc, m->date, (m->flags & F_BULK) != 0, (m->flags & F_NOAUTO) != 0,
                                (m->flags & F_JUNK) != 0, c.known_only && m->from_email && focus_set_has(&known, m->from_email) };
            if (!autoreply_should(&c, &am, own, now, seen_last(seen, sn, m->from_email))) continue;
            /* one reply per sender in one run too */
            int dup = 0;
            for (int k = 0; k < nc && !dup; k++) dup = !strcasecmp(cand[k].email, m->from_email);
            if (dup) continue;
            Cand *x = &cand[nc++];
            snprintf(x->email, sizeof x->email, "%s", m->from_email);
            snprintf(x->msgid, sizeof x->msgid, "%s", m->msgid ? m->msgid : "");
            snprintf(x->subject, sizeof x->subject, "%s", m->subject ? m->subject : "");
            x->refs = m->refs ? strdup(m->refs) : NULL;
        }
        free(seen);
        focus_set_free(&known);
    }
    pthread_mutex_unlock(&G);
    if (nc) {
        int sn = 0;
        Seen *seen = seen_load(a->id, &sn);
        for (int i = 0; seen && i < nc; i++) {
            /* kept as answered even if sending fails: never two replies to one person in a burst */
            seen_put(seen, &sn, cand[i].email, now);
            seen_save(a->id, seen, sn);
            send_one(a, &cand[i], subject, text);
        }
        free(seen);
    }
    for (int i = 0; i < nc; i++) free(cand[i].refs);
    free(cand);
    free(text);
    if (in) {
        char line[64];
        int ll = snprintf(line, sizeof line, "%u %u\n", cur_uv, top > mark || !have || uv != cur_uv ? top : (uint32_t)mark);
        fs_mkdirs("autoreply");
        if (ll > 0) fs_write(mpath, line, (size_t)ll);
    }
    pthread_mutex_unlock(&smu);
}
