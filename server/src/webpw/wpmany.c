/* wpmany.c — see wpmany.h. */
#include "wpmany.h"
#include "../sec/json.h"

#include <stdio.h>
#include <string.h>
#include <sys/random.h>

/* ---- what is remembered ---- */

static int hexed(const char *s, size_t n) { return s && strlen(s) == n && strspn(s, "0123456789abcdef") == n; }

const char *wv_tok(WvMem *m, unsigned no, unsigned gen, const char *eid) {
    for (int i = 0; i < m->nid; i++) if (m->id[i].no == no && m->id[i].gen == gen && !strcmp(m->id[i].eid, eid)) return m->id[i].tok;
    unsigned char r[16];
    if (!hexed(eid, 32) || getrandom(r, sizeof r, 0) != sizeof r) return NULL;
    int k = -1, own = 0, any = 0, mine = -1;
    for (int i = 0; i < m->nid; i++) {
        if (m->id[i].at < m->id[any].at) any = i;
        if (m->id[i].no != no) continue;
        own++;
        if (mine < 0 || m->id[i].at < m->id[mine].at) mine = i;
    }
    k = own >= WV_OF ? mine : m->nid < WV_IDS ? m->nid++ : any;
    m->id[k].at = ++m->given;
    for (int i = 0; i < 16; i++) snprintf(m->id[k].tok + 2 * i, 3, "%02x", r[i]);
    memcpy(m->id[k].eid, eid, 33);
    m->id[k].no = no;
    m->id[k].gen = gen;
    return m->id[k].tok;
}
int wv_item(const WvMem *m, const char *tok, unsigned *no, unsigned *gen, char eid[33]) {
    if (!hexed(tok, 32)) return -1;
    for (int i = 0; i < m->nid; i++) if (!strcmp(m->id[i].tok, tok)) {
        *no = m->id[i].no;
        *gen = m->id[i].gen;
        memcpy(eid, m->id[i].eid, 33);
        return 0;
    }
    return -1;
}

int wv_said(const WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin) {
    if (!no) return 1;                                              /* the first: it keeps them, and it is the one that links */
    for (int i = 0; i < m->nyes && i < WV_YES; i++)
        if (m->yes[i].no == no && m->yes[i].gen == gen && !strcmp(m->yes[i].br, br) && !strcmp(m->yes[i].origin, origin) && (!eid || !strcmp(m->yes[i].eid, eid))) return 1;
    return 0;
}
void wv_yes(WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin) {
    if (wv_said(m, br, no, gen, eid, origin)) return;
    int k = m->nyes++ % WV_YES;
    if (m->nyes >= 2 * WV_YES) m->nyes -= WV_YES;
    snprintf(m->yes[k].br, sizeof m->yes[k].br, "%s", br);
    snprintf(m->yes[k].eid, sizeof m->yes[k].eid, "%s", eid);
    snprintf(m->yes[k].origin, sizeof m->yes[k].origin, "%s", origin);
    m->yes[k].no = no;
    m->yes[k].gen = gen;
}

/* ---- text ---- */

/* hide: without the letters nobody sees */
static int text(const char *s, char *out, size_t cap, int hide) {
    size_t o = 0;
    int same = 1;
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p) {
        int k = p[0] < 0x80 ? 1 : p[0] >= 0xc2 && p[0] < 0xe0 ? 2 : (p[0] & 0xf0) == 0xe0 ? 3 : p[0] >= 0xf0 && p[0] < 0xf5 ? 4 : 0;
        for (int i = 1; i < k; i++) if ((p[i] & 0xc0) != 0x80) k = 0;
        if (k && ((p[0] == 0xe0 && p[1] < 0xa0) || (p[0] == 0xed && p[1] > 0x9f) || (p[0] == 0xf0 && p[1] < 0x90) || (p[0] == 0xf4 && p[1] > 0x8f))) k = 0;
        unsigned v = !k ? 0 : k == 1 ? p[0] : k == 2 ? (p[0] & 31u) << 6 | (p[1] & 63u) : k == 3 ? (p[0] & 15u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u) : 0x10000;
        int no = !k || (hide && (v < 0x20 || (v >= 0x7f && v < 0xa0) || v == 0xad || (v >= 0x200b && v <= 0x200f) || (v >= 0x2028 && v <= 0x202e) || (v >= 0x2060 && v <= 0x206f) || v == 0xfeff));
        if (no) { same = 0; p += k ? k : 1; continue; }
        if (o + (size_t)k + 1 > cap) { same = 0; break; }
        memcpy(out + o, p, (size_t)k);
        o += (size_t)k;
        p += k;
    }
    out[o] = 0;
    return same;
}

int wv_text(const char *s, char *out, size_t cap) { return text(s, out, cap, 1); }

typedef struct { char *b; size_t n, cap; int bad; } W;
static void put(W *w, const char *s) {
    size_t n = strlen(s);
    if (w->bad || w->n + n + 1 > w->cap) { w->bad = 1; return; }
    memcpy(w->b + w->n, s, n + 1);
    w->n += n;
}
static void quoted(W *w, const char *k, const char *v) {
    static char q[6 * 1024 + 8];
    json_quote(q, sizeof q, v);
    put(w, k);
    put(w, q);
}
static size_t done(const W *w) { return w->bad ? 0 : w->n; }

/* ---- the answers ---- */

typedef struct { JDoc d; const JVal *o; } A;            /* o NULL: none, or not {"ok":true,…} */
static void opened(const WvPart *p, A *a) {
    memset(a, 0, sizeof *a);
    if (!p->rep || p->len > WV_LONG || json_parse_depth(p->rep, p->len, &a->d, NULL, 0, 6)) { memset(a, 0, sizeof *a); return; }
    if (a->d.root && a->d.root->type == J_OBJ && json_bool(a->d.root, "ok", 0)) a->o = a->d.root;
}
static void shut(A *a) { if (a->d.mem) json_free(&a->d); }

int wv_ok(const WvPart *p) { A a; opened(p, &a); int r = a.o != NULL; shut(&a); return r; }

int wv_hello(const WvPart *p, char id[17], int *apart) {
    static const char *const st[] = { "ready", "locked", "none", "off", "pair" };
    A a;
    int r = 0;
    id[0] = 0;
    *apart = 0;
    opened(p, &a);
    const char *s = json_str(a.o, "state"), *b = json_str(a.o, "b");
    for (int i = 0; s && i < 5; i++) if (!strcmp(s, st[i])) r = "rlnfp"[i];
    if (hexed(b, 16)) memcpy(id, b, 17);
    *apart = json_bool(a.o, "apart", 0);
    shut(&a);
    return r;
}

int wv_with(const WvPart *p, unsigned no[WV_WITH]) {
    A a;
    int n = 0;
    opened(p, &a);
    const JVal *l = json_get(a.o, "with");
    for (const JVal *v = l && l->type == J_ARR ? l->kid : NULL; v && n < WV_WITH; v = v->next) if (v->type == J_NUM && v->num >= 1 && v->num < 1e9) no[n++] = (unsigned)v->num;
    shut(&a);
    return n;
}

const char *wv_error(const WvPart *p) {
    static const char *const known[] = { "locked", "off", "pair", "ask", "mismatch", "too-many", "bad-origin", "io" };
    const char *r = "failed";
    JDoc d;
    if (!p->rep || p->len > WV_LONG || json_parse_depth(p->rep, p->len, &d, NULL, 0, 6)) return r;
    const char *e = json_str(d.root, "error");
    for (size_t i = 0; e && i < sizeof known / sizeof *known; i++) if (!strcmp(e, known[i])) r = known[i];
    json_free(&d);
    return r;
}

/* a login of an answer, within its bounds */
typedef struct { const char *eid, *rev; char title[256], user[1025], host[272]; int exact, code; } Row;
static int row(const JVal *v, Row *r) {
    r->eid = json_str(v, "id");
    r->rev = json_str(v, "rev");
    const char *u = json_str(v, "user"), *h = json_str(v, "host"), *k = json_str(v, "kind");
    if (!v || v->type != J_OBJ || !hexed(r->eid, 32) || !u || !h || !k || (r->rev && !hexed(r->rev, 32))) return -1;
    wv_text(json_str(v, "title"), r->title, sizeof r->title);
    /* these two come back from the browser, to be compared with what is kept: as they are, or not at all */
    if (!text(u, r->user, sizeof r->user, 0) || !text(h, r->host, sizeof r->host, 0)) return -1;
    r->exact = !strcmp(k, "exact");
    if (!r->exact && strcmp(k, "site")) return -1;
    r->code = json_bool(v, "code", 0);
    return 0;
}
static void row_put(W *w, const Row *r, const char *tok) {
    quoted(w, "{\"id\":", tok);
    quoted(w, ",\"title\":", r->title);
    quoted(w, ",\"user\":", r->user);
    quoted(w, ",\"host\":", r->host);
    put(w, r->exact ? ",\"kind\":\"exact\"" : ",\"kind\":\"site\"");
    put(w, r->code ? ",\"code\":true" : ",\"code\":false");
}

/* the rows of every part: those of the very address first. sheet: for LordOS's question, with the vault of each; said: for the browser,
 * only what the person allowed. How many went in; what doesn't fit is left out whole */
static int rows(WvMem *m, const WvPart *p, const A *a, int n, const char *list, int sheet, const char *br, const char *origin, W *w, int *codes, unsigned *seen) {
    int had = 0;
    if (w->bad) return 0;
    for (int exact = 1; exact >= 0; exact--) for (int i = 0; i < n; i++) {
        const JVal *l = json_get(a[i].o, list);
        int each = json_bool(a[i].o, "each", 0), k = 0;
        if (!l || l->type != J_ARR) continue;
        for (const JVal *v = l->kid; v && k < WV_ROWS; v = v->next, k++) {
            Row r;
            char t[48];
            if (row(v, &r) || r.exact != exact || (!sheet && !wv_said(m, br, p[i].no, p[i].gen, r.eid, origin))) continue;
            const char *tok = wv_tok(m, p[i].no, p[i].gen, r.eid);
            if (!tok) continue;
            size_t at = w->n;
            if (had) put(w, ",");
            row_put(w, &r, tok);
            if (sheet) {
                snprintf(t, sizeof t, ",\"vault\":%u%s", p[i].no, each ? ",\"each\":true" : "");
                put(w, t);
                if (r.rev) quoted(w, ",\"rev\":", r.rev);
            }
            put(w, "}");
            if (w->bad || w->n + 256 > w->cap) { w->bad = 0; w->n = at; w->b[at] = 0; return had; }
            had++;
            if (codes) *codes += r.code;
            if (seen) *seen |= 1u << i;
        }
    }
    return had;
}

static void open_all(const WvPart *p, int n, A *a) { for (int i = 0; i < n; i++) opened(&p[i], &a[i]); }
static void shut_all(int n, A *a) { for (int i = 0; i < n; i++) shut(&a[i]); }
static int is(const A *a, const char *k, const char *v) { const char *s = json_str(a->o, k); return s && !strcmp(s, v); }

size_t wv_site(const WvMem *m, const WvPart *p, int n, const char *br, const char *origin, char *out, size_t cap) {
    A a[WV_MAX] = { { .o = NULL } };
    int allowed = 0, never = 0;
    open_all(p, n, a);
    for (int i = 0; i < n; i++) {
        allowed |= is(&a[i], "state", "allowed") && wv_said(m, br, p[i].no, p[i].gen, NULL, origin);
        never |= json_bool(a[i].o, "never", 0);
    }
    shut_all(n, a);
    W w = { out, 0, cap, 0 };
    put(&w, allowed ? "{\"state\":\"allowed\"" : "{\"state\":\"ask\"");
    put(&w, never ? ",\"never\":true}" : ",\"never\":false}");
    return done(&w);
}

size_t wv_logins(WvMem *m, const WvPart *p, int n, const char *br, const char *origin, char *out, size_t cap) {
    A a[WV_MAX] = { { .o = NULL } };
    W w = { out, 0, cap, 0 };
    open_all(p, n, a);
    put(&w, "{\"state\":\"allowed\",\"logins\":[");
    int had = rows(m, p, a, n, "logins", 0, br, origin, &w, NULL, NULL);
    shut_all(n, a);
    put(&w, "]}");
    if (had) return done(&w);
    w = (W){ out, 0, cap, 0 };
    put(&w, "{\"state\":\"ask\"}");
    return done(&w);
}

size_t wv_check(const WvMem *m, const WvPart *p, int n, const char *br, const char *origin, char *out, size_t cap) {
    static const char *const st[] = { "ask", "changed", "same", "never" };
    A a[WV_MAX] = { { .o = NULL } };
    int best = 0;
    open_all(p, n, a);
    for (int i = 0; i < n; i++) for (int k = 3; k > best; k--) if (is(&a[i], "status", st[k]) && (k == 3 || wv_said(m, br, p[i].no, p[i].gen, NULL, origin))) best = k;
    shut_all(n, a);
    W w = { out, 0, cap, 0 };
    quoted(&w, "{\"status\":", st[best]);
    put(&w, "}");
    return done(&w);
}

size_t wv_one(WvMem *m, const WvPart *p, const char *eid, char *out, size_t cap) {
    A a;
    Row r;
    W w = { out, 0, cap, 0 };
    opened(p, &a);
    const JVal *l = json_get(a.o, "login");
    const char *tok = l && !row(l, &r) && !strcmp(r.eid, eid) ? wv_tok(m, p->no, p->gen, eid) : NULL;
    if (tok) { put(&w, "{\"login\":"); row_put(&w, &r, tok); put(&w, "}}"); }
    shut(&a);
    return done(&w);
}

int wv_id(const WvPart *p, char eid[33]) {
    A a;
    opened(p, &a);
    const char *s = json_str(a.o, "id");
    int ok = hexed(s, 32);
    if (ok) memcpy(eid, s, 33);
    shut(&a);
    return ok ? 0 : -1;
}

size_t wv_offer(WvMem *m, const WvPart *p, int n, int code, char *out, size_t cap, int *empty, unsigned *seen) {
    A a[WV_MAX] = { { .o = NULL } };
    W w = { out, 0, cap, 0 };
    int codes = 0;
    *seen = 0;
    open_all(p, n, a);
    put(&w, "\"logins\":[");
    int had = rows(m, p, a, n, "logins", 1, NULL, NULL, &w, &codes, seen);
    put(&w, "]");
    for (int i = 0; i < n && !had; i++) {
        const JVal *v = json_get(a[i].o, "near");
        char h[272];
        if (!v || !json_str(v, "host") || !wv_text(json_str(v, "host"), h, sizeof h) || !h[0]) continue;
        quoted(&w, ",\"near\":{\"host\":", h);
        put(&w, "}");
        *seen |= 1u << i;
        break;
    }
    shut_all(n, a);
    *empty = !had || (code && !codes);
    return done(&w);
}

size_t wv_look(WvMem *m, const WvPart *p, int n, char *out, size_t cap, int *empty, unsigned *seen) {
    A a[WV_MAX] = { { .o = NULL } };
    W w = { out, 0, cap, 0 };
    int same = 0;
    *seen = 0;
    open_all(p, n, a);
    for (int i = 0; i < n; i++) same |= is(&a[i], "status", "same");
    put(&w, "\"matches\":[");
    int had = rows(m, p, a, n, "matches", 1, NULL, NULL, &w, NULL, seen);
    same = same && had;
    put(&w, same ? "],\"status\":\"same\"" : had ? "],\"status\":\"changed\"" : "],\"status\":\"new\"");
    shut_all(n, a);
    *empty = same;
    return done(&w);
}
