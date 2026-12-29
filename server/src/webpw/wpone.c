/* wpone.c — see wpone.h. */
#include "wpone.h"
#include "../sec/json.h"

#include <stdio.h>
#include <string.h>

static int hexed(const char *s, size_t n) { return s && strlen(s) == n && strspn(s, "0123456789abcdef") == n; }

int wv_said(const WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin) {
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
static void opened(const WvRep *p, A *a) {
    memset(a, 0, sizeof *a);
    if (!p->rep || p->len > WV_LONG || json_parse_depth(p->rep, p->len, &a->d, NULL, 0, 6)) { memset(a, 0, sizeof *a); return; }
    if (a->d.root && a->d.root->type == J_OBJ && json_bool(a->d.root, "ok", 0)) a->o = a->d.root;
}
static void shut(A *a) { if (a->d.mem) json_free(&a->d); }
static const JVal *list_of(const A *a, const char *k) { const JVal *l = json_get(a->o, k); return l && l->type == J_ARR ? l->kid : NULL; }

int wv_ok(const WvRep *p) { A a; opened(p, &a); int r = a.o != NULL; shut(&a); return r; }

int wv_hello(const WvRep *p) {
    static const char *const st[] = { "ready", "locked", "none", "off", "pair" };
    A a;
    int r = 0;
    opened(p, &a);
    const char *s = json_str(a.o, "state");
    for (int i = 0; s && i < 5; i++) if (!strcmp(s, st[i])) r = "rlnfp"[i];
    shut(&a);
    return r;
}

int wv_has(const WvRep *p, char id[WV_HAS][17]) {
    A a;
    int n = 0;
    opened(p, &a);
    const JVal *l = json_get(a.o, "has");
    if (!l || l->type != J_ARR || !json_bool(a.o, "whole", 0)) n = -1;
    for (const JVal *v = n < 0 ? NULL : l->kid; v && n >= 0; v = v->next) {
        if (n == WV_HAS || v->type != J_STR || !hexed(v->str, 16)) n = -1; else memcpy(id[n++], v->str, 17);
    }
    shut(&a);
    return n;
}

const char *wv_error(const WvRep *p) {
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
typedef struct { const char *eid, *rev, *cat; char title[256], user[1025], host[272]; int exact, code; } Row;
static int is_cat(const char *s) {
    static const char ok[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_";
    size_t n = s ? strlen(s) : 0;
    return n && n <= 64 && strspn(s, ok) == n;
}
static int row(const JVal *v, Row *r) {
    r->eid = json_str(v, "id");
    r->rev = json_str(v, "rev");
    r->cat = json_str(v, "cat");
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
static void row_put(W *w, const Row *r) {
    quoted(w, "{\"id\":", r->eid);
    quoted(w, ",\"title\":", r->title);
    quoted(w, ",\"user\":", r->user);
    quoted(w, ",\"host\":", r->host);
    put(w, r->exact ? ",\"kind\":\"exact\"" : ",\"kind\":\"site\"");
    put(w, r->code ? ",\"code\":true" : ",\"code\":false");
}

/* the rows of a list: those of the very address first. who: for the browser, only what the person allowed; NULL: for LordOS's question.
 * How many went in; what doesn't fit is left out whole */
static int rows(const A *a, const char *list, const WvWho *who, W *w, int *codes) {
    int had = 0;
    if (w->bad) return 0;
    for (int exact = 1; exact >= 0; exact--) {
        int k = 0;
        for (const JVal *v = list_of(a, list); v && k < WV_ROWS; v = v->next, k++) {
            Row r;
            if (row(v, &r) || r.exact != exact || (who && !wv_said(who->m, who->br, who->no, who->gen, r.eid, who->origin))) continue;
            size_t at = w->n;
            if (had) put(w, ",");
            row_put(w, &r);
            if (!who && r.rev) quoted(w, ",\"rev\":", r.rev);
            if (!who && is_cat(r.cat)) quoted(w, ",\"cat\":", r.cat);
            put(w, "}");
            if (w->bad || w->n + 256 > w->cap) { w->bad = 0; w->n = at; w->b[at] = 0; return had; }
            had++;
            if (codes) *codes += r.code;
        }
    }
    return had;
}
static int is(const A *a, const char *k, const char *v) { const char *s = json_str(a->o, k); return s && !strcmp(s, v); }
static int any(const WvWho *w) { return wv_said(w->m, w->br, w->no, w->gen, NULL, w->origin); }

size_t wv_site(const WvRep *p, const WvWho *who, char *out, size_t cap) {
    A a;
    W w = { out, 0, cap, 0 };
    opened(p, &a);
    put(&w, is(&a, "state", "allowed") && any(who) ? "{\"state\":\"allowed\"" : "{\"state\":\"ask\"");
    put(&w, json_bool(a.o, "never", 0) ? ",\"never\":true}" : ",\"never\":false}");
    shut(&a);
    return done(&w);
}

size_t wv_logins(const WvRep *p, const WvWho *who, char *out, size_t cap) {
    A a;
    W w = { out, 0, cap, 0 };
    opened(p, &a);
    put(&w, "{\"state\":\"allowed\",\"logins\":[");
    int had = rows(&a, "logins", who, &w, NULL);
    shut(&a);
    put(&w, "]}");
    if (had) return done(&w);
    w = (W){ out, 0, cap, 0 };
    put(&w, "{\"state\":\"ask\"}");
    return done(&w);
}

size_t wv_check(const WvRep *p, const WvWho *who, char *out, size_t cap) {
    static const char *const st[] = { "never", "same", "changed" };
    A a;
    W w = { out, 0, cap, 0 };
    const char *s = "ask";
    opened(p, &a);
    for (int k = 0; k < 3; k++) if (is(&a, "status", st[k]) && (!k || any(who))) s = st[k];
    shut(&a);
    quoted(&w, "{\"status\":", s);
    put(&w, "}");
    return done(&w);
}

size_t wv_one(const WvRep *p, const char *eid, char *out, size_t cap) {
    A a;
    Row r;
    W w = { out, 0, cap, 0 };
    opened(p, &a);
    const JVal *l = json_get(a.o, "login");
    if (l && !row(l, &r) && !strcmp(r.eid, eid)) { put(&w, "{\"login\":"); row_put(&w, &r); put(&w, "}}"); }
    shut(&a);
    return done(&w);
}

int wv_id(const WvRep *p, char eid[33]) {
    A a;
    opened(p, &a);
    const char *s = json_str(a.o, "id");
    int ok = hexed(s, 32);
    if (ok) memcpy(eid, s, 33);
    shut(&a);
    return ok ? 0 : -1;
}

size_t wv_offer(const WvRep *p, int code, char *out, size_t cap, int *empty) {
    A a;
    W w = { out, 0, cap, 0 };
    int codes = 0;
    char h[272];
    opened(p, &a);
    put(&w, json_bool(a.o, "each", 0) ? "\"each\":true,\"logins\":[" : "\"each\":false,\"logins\":[");
    int had = rows(&a, "logins", NULL, &w, &codes);
    put(&w, "]");
    const char *near = had ? NULL : json_str(json_get(a.o, "near"), "host");
    if (near && wv_text(near, h, sizeof h) && h[0]) { quoted(&w, ",\"near\":{\"host\":", h); put(&w, "}"); }
    shut(&a);
    *empty = !had || (code && !codes);
    return done(&w);
}

/* the person's own categories. One that doesn't fit: neither it nor the rest */
static void cats(const A *a, W *w) {
    static const char *const k[] = { "name", "icon", "color" };
    int n = 0;
    put(w, "],\"cats\":[");
    for (const JVal *v = list_of(a, "cats"); v && n < WV_CATS && !w->bad; v = v->next) {
        const char *id = json_str(v, "id"), *up = json_str(v, "parent");
        char t[200];
        if (!is_cat(id)) continue;
        size_t at = w->n;
        quoted(w, n ? ",{\"id\":" : "{\"id\":", id);
        for (int i = 0; i < 3; i++) {
            wv_text(json_str(v, k[i]), t, i ? 72 : sizeof t);
            quoted(w, i ? i > 1 ? ",\"color\":" : ",\"icon\":" : ",\"name\":", t);
        }
        if (is_cat(up)) quoted(w, ",\"parent\":", up);
        put(w, "}");
        if (w->bad || w->n + 64 > w->cap) { w->bad = 0; w->n = at; w->b[at] = 0; return; }
        n++;
    }
}

size_t wv_look(const WvRep *p, char *out, size_t cap, int *empty) {
    A a;
    W w = { out, 0, cap, 0 };
    opened(p, &a);
    put(&w, "\"matches\":[");
    int had = rows(&a, "matches", NULL, &w, NULL), same = had && is(&a, "status", "same");
    cats(&a, &w);
    put(&w, same ? "],\"status\":\"same\"" : had ? "],\"status\":\"changed\"" : "],\"status\":\"new\"");
    shut(&a);
    *empty = same;
    return done(&w);
}
