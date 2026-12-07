/* outbox.c — the outbox and follow-up entries, Message-ID tokens, wall times and the zone list (see outbox.h).
 * Everything here reads files lord-maild wrote itself, but they sit in a folder a broken or malicious process of
 * the same user might reach first, so every field is checked again when it is read. */
#include "outbox.h"
#include "compose.h"
#include "ical.h"
#include "../ui/tzif.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int jv_write(JBuf *b, const JVal *v, int depth) {
    if (!v || depth > 40) return -1;
    switch (v->type) {
    case J_NULL: jb_raw(b, "null"); return 0;
    case J_BOOL: jb_raw(b, v->num ? "true" : "false"); return 0;
    case J_NUM:
        if (!isfinite(v->num)) jb_raw(b, "0");
        else if (v->num == (double)(long long)v->num && fabs(v->num) < 9e15) jb_printf(b, "%lld", (long long)v->num);
        else jb_printf(b, "%.17g", v->num);
        return 0;
    case J_STR: jb_strn(b, v->str, v->len); return 0;
    case J_ARR: case J_OBJ: {
        jb_raw(b, v->type == J_ARR ? "[" : "{");
        int first = 1;
        for (const JVal *k = v->kid; k; k = k->next) {
            if (!first) jb_raw(b, ",");
            first = 0;
            if (v->type == J_OBJ) { jb_str(b, k->key ? k->key : ""); jb_raw(b, ":"); }
            if (jv_write(b, k, depth + 1)) return -1;
        }
        jb_raw(b, v->type == J_ARR ? "]" : "}");
        return 0;
    }
    }
    return -1;
}

int mail_acct_id_ok(const char *s) {
    if (!s || !*s || strlen(s) > 32) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) return 0;
    return 1;
}

int outbox_id_get(const JVal *args, const char *key, int max, int *id) {
    const JVal *v = json_get(args, key);
    if (!v || v->type != J_NUM || !isfinite(v->num) || v->num < 0 || v->num >= max || v->num != floor(v->num)) return -1;
    *id = (int)v->num;
    return 0;
}

int outbox_time_ok(double ms, double now_ms, double ahead_ms) {
    return isfinite(ms) && ms > now_ms && ms <= now_ms + ahead_ms;
}

/* a time in ms as a file may hold it: 0 .. year 9999 */
static int ms_ok(const JVal *v) { return v && v->type == J_NUM && isfinite(v->num) && v->num >= 0 && v->num <= 253402300799000.0; }

int outbox_entry_parse(const char *text, size_t n, OutboxEntry *e) {
    memset(e, 0, sizeof *e);
    if (!text || !n || json_parse(text, n, &e->doc, NULL, 0)) return -1;
    const JVal *r = e->doc.root;
    const JVal *raw = json_get(r, "raw"), *at = json_get(r, "sendAt"), *env = json_get(r, "env"), *src = json_get(r, "src");
    e->acct = json_str(r, "acct");
    if (!r || r->type != J_OBJ || !mail_acct_id_ok(e->acct) || !raw || raw->type != J_STR || !raw->len || !ms_ok(at) || !env || env->type != J_OBJ) {
        json_free(&e->doc);
        memset(e, 0, sizeof *e);
        return -1;
    }
    e->raw = raw->str;
    e->rawlen = raw->len;
    e->send_at = at->num;
    e->env = env;
    e->src = src && src->type == J_OBJ ? src : NULL;
    e->msgid = json_str(r, "msgid");
    if (e->msgid && strlen(e->msgid) > MID_MAX) e->msgid = NULL;
    e->hold = json_bool(r, "hold", 0);
    double a = json_num(r, "atts", -1);
    e->atts = isfinite(a) && a >= 0 && a <= 1000 ? (int)a : -1;
    return 0;
}

void outbox_entry_free(OutboxEntry *e) {
    if (e && e->doc.mem) json_free(&e->doc);
    if (e) memset(e, 0, sizeof *e);
}

static void addr_list(JBuf *b, const char *key, const JVal *arr, int names) {
    jb_printf(b, ",\"%s\":[", key);
    int f = 1, n = 0;
    for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x && n < 300; x = x->next) {
        const char *e = json_str(x, "email");
        if (!compose_email_ok(e)) continue;
        if (!f) jb_raw(b, ",");
        jb_raw(b, "{\"email\":"); jb_str(b, e);
        const char *nm = names ? json_str(x, "name") : NULL;
        if (nm && *nm && strlen(nm) <= 200) { jb_raw(b, ",\"name\":"); jb_str(b, nm); }
        jb_raw(b, "}");
        f = 0;
        n++;
    }
    jb_raw(b, "]");
}

/* what deliver() needs after SMTP: the message answered or forwarded, the draft to delete, the Sent copy */
static void env_extras(JBuf *b, const JVal *m) {
    const JVal *o = json_get(m, "original");
    const char *of = json_str(o, "folder");
    double ou = json_num(o, "uid", 0);
    if (o && o->type == J_OBJ && of && strlen(of) < 512 && isfinite(ou) && ou >= 1 && ou <= 4294967295.0) {
        jb_raw(b, ",\"original\":{\"folder\":"); jb_str(b, of);
        const char *oa = json_str(o, "acct");
        if (mail_acct_id_ok(oa)) { jb_raw(b, ",\"acct\":"); jb_str(b, oa); }
        jb_printf(b, ",\"uid\":%.0f,\"forward\":%s}", floor(ou), json_bool(o, "forward", 0) ? "true" : "false");
    }
    double du = json_num(m, "draftUid", 0);
    const char *df = json_str(m, "draftFolder");
    if (isfinite(du) && du >= 1 && du <= 4294967295.0 && df && strlen(df) < 512) {
        jb_printf(b, ",\"draftUid\":%.0f,\"draftFolder\":", floor(du));
        jb_str(b, df);
    }
    if (json_bool(m, "noSent", 0)) jb_raw(b, ",\"noSent\":true");
    if (compose_wants_dsn(m)) jb_raw(b, ",\"dsn\":true");        /* the ribbon's delivery receipt, asked at the SMTP step */
    const JVal *fu = json_get(m, "followUp");
    double due = json_num(fu, "due", 0);
    if (fu && fu->type == J_OBJ && ms_ok(json_get(fu, "due"))) jb_printf(b, ",\"followUp\":{\"due\":%.0f,\"resend\":%s}", floor(due), json_bool(fu, "resend", 0) ? "true" : "false");
}

int outbox_entry_write(JBuf *b, const char *acct, double send_at, const char *msgid, const JVal *m, const char *raw,
                       size_t rl, const JVal *src, int hold, int atts) {
    if (src && src->type == J_NULL) src = NULL;
    if (src && src->type != J_OBJ) return -3;
    jb_raw(b, "{\"acct\":"); jb_str(b, acct);
    jb_printf(b, ",\"sendAt\":%.0f,\"msgid\":", isfinite(send_at) && send_at > 0 ? floor(send_at) : 0.0);
    jb_str(b, msgid ? msgid : "");
    jb_printf(b, ",\"hold\":%s,\"atts\":%d", hold ? "true" : "false", atts < 0 ? 0 : atts);
    jb_raw(b, ",\"env\":{\"subject\":"); jb_str(b, json_str(m, "subject") ? json_str(m, "subject") : "");
    addr_list(b, "to", json_get(m, "to"), 1);
    addr_list(b, "cc", json_get(m, "cc"), 1);
    addr_list(b, "bcc", json_get(m, "bcc"), 1);
    env_extras(b, m);
    jb_raw(b, "}");
    if (src) {
        size_t before = b->n;
        jb_raw(b, ",\"src\":");
        if (jv_write(b, src, 1)) return -3;
        if (b->n - before > OUTBOX_SRC_MAX) return -2;
    }
    jb_raw(b, ",\"raw\":");
    jb_strn(b, raw, rl);
    jb_raw(b, "}");
    return b->oom ? -1 : 0;
}

/* ---- Message-ID tokens ---- */

int mid_next(const char **p, const char *end, const char **tok, size_t *tl) {
    const char *s = *p;
    while (s && s < end) {
        const char *lt = memchr(s, '<', (size_t)(end - s));
        if (!lt) break;
        const char *q = lt + 1;
        while (q < end && *q != '>' && *q != '<' && (unsigned char)*q > 0x20 && *q != 0x7f && q - lt < MID_MAX - 1) q++;
        if (q < end && *q == '>' && q > lt + 1) { *tok = lt; *tl = (size_t)(q - lt + 1); *p = q + 1; return 1; }
        s = q < end && *q == '<' ? q : q + 1;
    }
    *p = end;
    return 0;
}

int mid_norm(const char *in, char *out, size_t cap) {
    if (!in || !cap) return -1;
    while (*in == ' ' || *in == '\t') in++;
    size_t n = strlen(in);
    while (n && (in[n - 1] == ' ' || in[n - 1] == '\t')) n--;
    if (!n || n > MID_MAX) return -1;
    char tmp[MID_MAX + 3];
    if (in[0] == '<') { memcpy(tmp, in, n); tmp[n] = 0; }
    else { tmp[0] = '<'; memcpy(tmp + 1, in, n); tmp[n + 1] = '>'; tmp[n + 2] = 0; n += 2; }
    const char *p = tmp, *t;
    size_t tl;
    if (!mid_next(&p, tmp + n, &t, &tl) || t != tmp || tl != n || tl + 1 > cap) return -1;
    memcpy(out, tmp, n + 1);
    return 0;
}

int mid_list_has(const char *list, const char *id) {
    if (!list || !id) return 0;
    size_t il = strlen(id);
    const char *p = list, *end = list + strlen(list), *t;
    size_t tl;
    for (int k = 0; k < 500 && mid_next(&p, end, &t, &tl); k++) if (tl == il && !memcmp(t, id, il)) return 1;
    return 0;
}

/* ---- wall times and zones ---- */

static int int_field(const JVal *o, const char *k, int lo, int hi, int *out) {
    const JVal *v = json_get(o, k);
    if (!v || v->type != J_NUM || !isfinite(v->num) || v->num != floor(v->num) || v->num < lo || v->num > hi) return -1;
    *out = (int)v->num;
    return 0;
}

int tz_wall_parse(const JVal *w, int64_t *out) {
    int y, mo, d, h, mi;
    if (!w || w->type != J_OBJ || int_field(w, "y", 1970, 2200, &y) || int_field(w, "mo", 1, 12, &mo) || int_field(w, "d", 1, 31, &d) ||
        int_field(w, "h", 0, 23, &h) || int_field(w, "mi", 0, 59, &mi)) return -1;
    static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int leap = (y % 4 == 0 && y % 100) || y % 400 == 0;
    if (d > mdays[mo - 1] + (mo == 2 && leap)) return -1;
    *out = ic_days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60;
    return 0;
}

static int cmp_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

int tz_tab_parse(const char *txt, size_t n, char (*names)[64], int max) {
    int cnt = 0;
    const char *p = txt, *end = txt ? txt + n : NULL;
    while (p && p < end && cnt < max) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *le = nl ? nl : end;
        if (*p != '#' && le > p) {
            /* country codes <TAB> coordinates <TAB> zone [<TAB> comments] */
            const char *t1 = memchr(p, '\t', (size_t)(le - p));
            const char *t2 = t1 ? memchr(t1 + 1, '\t', (size_t)(le - t1 - 1)) : NULL;
            if (t2) {
                const char *z = t2 + 1, *ze = memchr(z, '\t', (size_t)(le - z));
                if (!ze) ze = le;
                while (ze > z && (ze[-1] == '\r' || ze[-1] == ' ')) ze--;
                size_t zl = (size_t)(ze - z);
                if (zl && zl < 64) {
                    memcpy(names[cnt], z, zl);
                    names[cnt][zl] = 0;
                    if (tz_zone_valid(names[cnt])) cnt++;
                }
            }
        }
        p = nl ? nl + 1 : end;
    }
    qsort(names, (size_t)cnt, sizeof names[0], cmp_name);
    /* the file lists each zone once; drop repeats anyway */
    int w = 0;
    for (int i = 0; i < cnt; i++) if (!w || strcmp(names[w - 1], names[i])) { if (w != i) memcpy(names[w], names[i], 64); w++; }
    return w;
}

int outbox_file_part(const MimePart *p) {
    if (!strcmp(p->type, "multipart")) return 0;
    if (!strcmp(p->type, "message") && !strcmp(p->subtype, "rfc822")) return 1;
    if (!strcmp(p->disposition, "attachment")) return 1;
    if (!strcmp(p->type, "text") && !p->filename[0] && !p->cid[0]) return 0;    /* the bodies (and the invitation) */
    return 1;
}

/* ---- follow-ups ---- */

static int mid_one_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s);
    const char *p = s, *t;
    size_t tl;
    return n && n <= MID_MAX && mid_next(&p, s + n, &t, &tl) && t == s && tl == n;
}

int followup_entry_parse(const char *text, size_t n, FollowEntry *e) {
    memset(e, 0, sizeof *e);
    if (!text || !n || json_parse(text, n, &e->doc, NULL, 0)) return -1;
    const JVal *r = e->doc.root, *due = json_get(r, "due"), *to = json_get(r, "to"), *rs = json_get(r, "resend"), *env = json_get(r, "env");
    e->acct = json_str(r, "acct");
    e->msgid = json_str(r, "msgid");
    e->subject = json_str(r, "subject");
    if (!r || r->type != J_OBJ || !mail_acct_id_ok(e->acct) || !mid_one_ok(e->msgid) || !ms_ok(due) || (to && to->type != J_ARR) ||
        (rs && rs->type != J_BOOL) || (env && env->type != J_OBJ && env->type != J_NULL)) {
        json_free(&e->doc);
        memset(e, 0, sizeof *e);
        return -1;
    }
    if (!e->subject) e->subject = "";
    e->to = to;
    e->due = due->num;
    e->resend = rs ? (int)rs->num : 0;
    e->env = env && env->type == J_OBJ ? env : NULL;
    if (e->resend && !e->env) e->resend = 0;      /* nothing to send it to: a reminder only */
    return 0;
}

void followup_entry_free(FollowEntry *e) {
    if (e && e->doc.mem) json_free(&e->doc);
    if (e) memset(e, 0, sizeof *e);
}

int followup_req_ok(const JVal *fu, double now_ms, double *due, int *resend) {
    if (!fu || fu->type != J_OBJ) return -1;
    const JVal *d = json_get(fu, "due"), *r = json_get(fu, "resend");
    if (!d || d->type != J_NUM || !outbox_time_ok(d->num, now_ms, FOLLOWUP_AHEAD_MS)) return -1;
    if (r && r->type != J_BOOL) return -1;
    *due = floor(d->num);
    *resend = r ? (int)r->num : 0;
    return 0;
}

int followup_entry_write(JBuf *b, const char *acct, const char *msgid, const JVal *env, double due, int resend) {
    if (!mid_one_ok(msgid) || !mail_acct_id_ok(acct)) return -1;
    jb_raw(b, "{\"acct\":"); jb_str(b, acct);
    jb_raw(b, ",\"msgid\":"); jb_str(b, msgid);
    jb_raw(b, ",\"subject\":"); jb_str(b, json_str(env, "subject") ? json_str(env, "subject") : "");
    jb_raw(b, ",\"to\":[");
    const JVal *to = json_get(env, "to");
    int f = 1, n = 0;
    for (const JVal *x = to && to->type == J_ARR ? to->kid : NULL; x && n < 300; x = x->next) {
        const char *e = json_str(x, "email");
        if (!compose_email_ok(e)) continue;
        if (!f) jb_raw(b, ",");
        jb_str(b, e);
        f = 0;
        n++;
    }
    jb_printf(b, "],\"due\":%.0f,\"resend\":%s", floor(due), resend ? "true" : "false");
    if (resend) {
        jb_raw(b, ",\"env\":{\"subject\":"); jb_str(b, json_str(env, "subject") ? json_str(env, "subject") : "");
        addr_list(b, "to", json_get(env, "to"), 0);
        addr_list(b, "cc", json_get(env, "cc"), 0);
        addr_list(b, "bcc", json_get(env, "bcc"), 0);
        jb_raw(b, "}");
    }
    jb_raw(b, "}");
    return b->oom ? -1 : 0;
}

static int drop_field(const char *l, size_t n) {
    static const char *const names[] = { "Date", "Message-ID", "In-Reply-To", "References" };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        size_t k = strlen(names[i]);
        if (n > k && !strncasecmp(l, names[i], k) && (l[k] == ':' || l[k] == ' ' || l[k] == '\t')) {
            const char *c = l + k;
            while (c < l + n && (*c == ' ' || *c == '\t')) c++;
            if (c < l + n && *c == ':') return 1;
        }
    }
    return 0;
}

char *followup_rewrite(const char *raw, size_t n, const char *newid, const char *date, const char *orig, size_t *olen) {
    if (!raw || !n || !mid_one_ok(newid) || !mid_one_ok(orig) || !date || !*date || strpbrk(date, "\r\n") || strlen(date) > 100) return NULL;
    /* the header ends at the first empty line */
    size_t he = 0;
    int found = 0;
    for (size_t i = 0; i < n; i++) {
        if (raw[i] == '\n' && i + 1 < n && raw[i + 1] == '\n') { he = i + 1; found = 1; break; }
        if (raw[i] == '\n' && i + 2 < n && raw[i + 1] == '\r' && raw[i + 2] == '\n') { he = i + 1; found = 1; break; }
    }
    if (!found || memchr(raw, 0, n)) return NULL;
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "Date: %s\r\nMessage-ID: %s\r\nIn-Reply-To: %s\r\nReferences: %s\r\n", date, newid, orig, orig);
    int dropping = 0;
    for (size_t i = 0; i < he;) {
        const char *nl = memchr(raw + i, '\n', he - i);
        size_t le = nl ? (size_t)(nl - raw) + 1 : he;
        const char *l = raw + i;
        size_t ll = le - i;
        int cont = *l == ' ' || *l == '\t';
        if (!cont) dropping = drop_field(l, ll);
        if (!dropping) jb_rawn(&b, l, ll);
        i = le;
    }
    jb_rawn(&b, raw + he, n - he);
    if (b.oom) { jb_free(&b); return NULL; }
    *olen = b.n;
    return b.p;
}

/* ---- recovery copies ---- */

int recover_slot(const JVal *args) {
    const JVal *v = json_get(args, "slot");
    if (!v || v->type != J_NUM || v->num != (double)(int)v->num) return -1;
    int s = (int)v->num;
    return s >= 0 && s < RECOVER_SLOTS ? s : -1;
}

int recover_entry_write(JBuf *b, const JVal *data) {
    if (!data || data->type != J_OBJ) return -3;
    size_t before = b->n;
    if (jv_write(b, data, 1)) return -3;
    if (b->oom) return -1;
    if (b->n - before > RECOVER_MAX) return -2;
    return 0;
}

int recover_entry_list(JBuf *out, int *first, int slot, const char *raw, size_t len) {
    if (!raw || !len || len > RECOVER_MAX || slot < 0 || slot >= RECOVER_SLOTS) return -1;
    JDoc d;
    if (json_parse(raw, len, &d, NULL, 0)) return -1;
    int r = -1;
    if (d.root && d.root->type == J_OBJ) {
        size_t mark = out->n;
        if (!*first) jb_raw(out, ",");
        jb_printf(out, "{\"slot\":%d,\"data\":", slot);
        if (!jv_write(out, d.root, 1)) { jb_raw(out, "}"); *first = 0; r = 0; }
        else { out->n = mark; if (out->p) out->p[mark] = 0; }
    }
    json_free(&d);
    return r;
}
