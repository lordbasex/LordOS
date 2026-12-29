/* webfill.c — see webfill.h. */
#include "webfill.h"
#include "vkdbx.h"
#include "kdbxmap.h"
#include "webmatch.h"
#include "smem.h"
#include "vcrypto.h"
#include "vgen.h"
#include "totp.h"
#include "monocypher.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define V (&vaults[V_MAIN])
#define MAGIC "LORDWEB1"

typedef struct {
    char id[17], name[64];
    uint8_t hash[32];
    int64_t created, used;
    int off, each;                      /* turned off; ask on every fill */
    int apart;                          /* linked here, and nothing of this vault is for it */
    char with[WF_WITH][33];             /* the first vault's: the marks of the others it may use too */
    int nw;
    int refused, at;                    /* not kept: refusals in a row; place in when[] */
    double when[WF_PER_MIN];
} Browser;

typedef struct { char br[17], entry[33], origin[WEB_ORIGIN]; int64_t at; int left; } Allowed;       /* left: fills left, -1 until it locks */

typedef struct { char br[17], entry[33], origin[WEB_ORIGIN]; int64_t at; const char *what; } Done;

static struct {
    int loaded;
    unsigned gen;
    uint8_t key[32];                    /* what the file is sealed with */
    Browser b[WF_BROWSERS]; int nb;
    char (*never)[WEB_ORIGIN]; int nn;
    Allowed a[WF_ALLOWED]; int na, turn;
    Done d[WF_LOG]; int nd;             /* what was done, a ring: nd in all */
} S;

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void hex(const uint8_t *b, size_t n, char *o) { for (size_t i = 0; i < n; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }

void webfill_forget(void) {
    free(S.never);
    crypto_wipe(&S, sizeof S);
}

void webfill_suffixes(int fd) {
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 1 || st.st_size > (off_t)WEB_PSL_MAX) return;
    size_t n = (size_t)st.st_size, at = 0;
    char *t = malloc(n + 1);
    while (t && at < n) {
        ssize_t r = pread(fd, t + at, n - at, (off_t)at);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { free(t); return; }
        at += (size_t)r;
    }
    if (t) { t[n] = 0; web_psl_load(t, n); }
}

/* ---- the browsers' file ---- */

static int file_key(uint8_t out[32]) {
    static const char what[] = "LordOS Passwords: browsers 1";
    uint8_t *k = sm_alloc(32);
    int r = !k || vp_secret(V, k) ? -1 : 0;
    if (!r) crypto_blake2b_keyed(out, 32, k, 32, (const uint8_t *)what, sizeof what);
    sm_free(k);
    return r;
}

/* the other vaults a browser may use: from the file, or from Passwords' page */
static void with_get(const Vj *j, int o, Browser *b) {
    int a = vault_other ? -1 : vj_get(j, o, "with");
    if (vj_type(j, a) != VJ_ARR) return;
    b->nw = 0;
    for (int i = 0; i < j->t[a].count && b->nw < WF_WITH; i++) {
        char t[40] = "";
        vj_strbuf(j, vj_at(j, a, i), t, sizeof t);
        if (strlen(t) == 32 && strspn(t, "0123456789abcdef") == 32) memcpy(b->with[b->nw++], t, 33);
    }
}
static void with_put(VjB *o, const Browser *b) {
    vb_key(o, "with");
    vb_open(o, '[');
    for (int i = 0; i < b->nw; i++) { vb_sep(o); vb_str(o, b->with[i]); }
    vb_close(o, ']');
}

static int add_never(const char *o) {
    if (!S.never && !(S.never = calloc(WF_NEVER, sizeof *S.never))) return -1;
    for (int i = 0; i < S.nn; i++) if (!strcmp(S.never[i], o)) return 0;
    if (S.nn == WF_NEVER) return -1;
    snprintf(S.never[S.nn++], WEB_ORIGIN, "%s", o);
    return 0;
}
static int is_never(const char *o) { for (int i = 0; i < S.nn; i++) if (!strcmp(S.never[i], o)) return i + 1; return 0; }

static void parse(const char *t, size_t n) {
    Vj j;
    if (vj_parse(&j, t, n) || vj_type(&j, 0) != VJ_OBJ) { vj_free(&j); return; }
    int arr = vj_get(&j, 0, "b");
    for (int i = 0, k = arr + 1; vj_type(&j, arr) == VJ_ARR && i < j.t[arr].count && S.nb < WF_BROWSERS; i++, k = j.t[k].next) {
        Browser *b = &S.b[S.nb];
        char h[80] = "";
        memset(b, 0, sizeof *b);
        vj_getsbuf(&j, k, "id", b->id, sizeof b->id);
        vj_getsbuf(&j, k, "n", b->name, sizeof b->name);
        vj_getsbuf(&j, k, "h", h, sizeof h);
        b->created = (int64_t)vj_getn(&j, k, "c", 0);
        b->used = (int64_t)vj_getn(&j, k, "u", 0);
        b->off = vj_getb(&j, k, "off", 0);
        b->each = vj_getb(&j, k, "each", 0);
        b->apart = !vault_other && vj_getb(&j, k, "apart", 0);
        with_get(&j, k, b);
        if (strlen(b->id) == 16 && (vault_other || (strlen(h) == 64 && !vault_hex(h, b->hash, 32)))) S.nb++;
    }
    arr = vj_get(&j, 0, "never");
    for (int i = 0, k = arr + 1; vj_type(&j, arr) == VJ_ARR && i < j.t[arr].count; i++, k = j.t[k].next) {
        char o[WEB_ORIGIN] = "";
        WebAddr w;
        vj_strbuf(&j, k, o, sizeof o);
        if (!web_origin(o, &w)) add_never(o);
    }
    vj_free(&j);
}

/* what is kept for the vault that is open now. A file that doesn't open with its key is of before its password changed (or
 * somebody's): no browser is allowed */
static void load(void) {
    uint8_t k[32];
    if (file_key(k)) { webfill_forget(); return; }
    if (S.loaded && S.gen == V->gen && !crypto_verify32(k, S.key)) { crypto_wipe(k, 32); return; }
    webfill_forget();
    S.loaded = 1;
    S.gen = V->gen;
    memcpy(S.key, k, 32);
    crypto_wipe(k, 32);
    size_t n = 0;
    uint8_t *f = vp_own_get(V, "browsers", &n);
    if (f && n > 48 && n < (1u << 20) && !memcmp(f, MAGIC, 8)) {
        size_t m = n - 48;
        char *p = sm_alloc(m + 1);
        if (p && !crypto_aead_unlock((uint8_t *)p, f + 32, S.key, f + 8, f, 8, f + 48, m)) { p[m] = 0; parse(p, m); }
        sm_free(p);
    }
    free(f);
}

static int store(void) {
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_key(&b, "b");
    vb_open(&b, '[');
    for (int i = 0; i < S.nb; i++) {
        char h[65];
        hex(S.b[i].hash, 32, h);
        vb_sep(&b);
        vb_open(&b, '{');
        vb_ks(&b, "id", S.b[i].id);
        vb_ks(&b, "n", S.b[i].name);
        if (!vault_other) vb_ks(&b, "h", h);            /* another vault never has anything of the browser's key */
        vb_kn(&b, "c", (double)S.b[i].created);
        vb_kn(&b, "u", (double)S.b[i].used);
        vb_kb(&b, "off", S.b[i].off);
        vb_kb(&b, "each", S.b[i].each);
        if (S.b[i].apart) vb_kb(&b, "apart", 1);
        if (S.b[i].nw) with_put(&b, &S.b[i]);
        vb_close(&b, '}');
    }
    vb_close(&b, ']');
    vb_key(&b, "never");
    vb_open(&b, '[');
    for (int i = 0; i < S.nn; i++) { vb_sep(&b); vb_str(&b, S.never[i]); }
    vb_close(&b, ']');
    vb_close(&b, '}');
    uint8_t *f = b.oom ? NULL : malloc(b.n + 48);
    int r = -1;
    if (f) {
        memcpy(f, MAGIC, 8);
        vc_random(f + 8, 24);
        crypto_aead_lock(f + 48, f + 32, S.key, f + 8, f, 8, (const uint8_t *)b.p, b.n);
        r = vp_own_put(V, "browsers", f, b.n + 48);
        free(f);
    }
    vb_free(&b);
    return r;
}

/* ---- who, where, which ---- */

static Browser *numbered(const Vj *j, const char *k) {
    char t[24] = "";
    vj_getsbuf(j, 0, k, t, sizeof t);
    for (int i = 0; i < S.nb; i++) if (!strcmp(S.b[i].id, t)) return &S.b[i];
    return NULL;
}

static Browser *who(const Vj *j) {
    if (vault_other) return numbered(j, "b");
    char t[80] = "";
    uint8_t k[32], h[32];
    if (vj_getsbuf(j, 0, "key", t, sizeof t) != 64 || vault_hex(t, k, 32)) return NULL;
    crypto_blake2b(h, 32, k, 32);
    crypto_wipe(k, 32);
    crypto_wipe(t, sizeof t);
    Browser *b = NULL;
    for (int i = 0; i < S.nb; i++) if (!crypto_verify32(S.b[i].hash, h)) b = &S.b[i];
    return b;
}

static Browser *by_id(const Vj *j) { return numbered(j, "id"); }

/* an item the browser may hear of at all: a login of the person's, in use */
static int plain(const VEntry *e) { return !e->sealed && !e->mailkey && !e->trash && !e->arch; }
static const char *text(const char *s) { return s ? s : ""; }

static int kind_of(const VEntry *e, const WebAddr *page, WebAddr *which) {
    int best = WM_NONE;
    for (int i = 0; i < e->nf; i++) {
        WebAddr s;
        if (strcmp(e->f[i].t, "url") || web_saved(e->f[i].v, &s)) continue;
        int k = web_compare(&s, page);
        if (k > best) { best = k; *which = s; }
    }
    return best;
}

/* the item, when it belongs to this page; host: its own address, as the person reads it */
static VEntry *match(const char *eid, const WebAddr *page, int *kind, char *host) {
    VEntry *e = vm_find(&V->m, eid);
    WebAddr w;
    if (!e || !plain(e) || (*kind = kind_of(e, page, &w)) < WM_SITE) return NULL;
    char t[WEB_ORIGIN];
    web_text(&w, t);
    snprintf(host, WEB_ORIGIN, "%s", w.https ? t + 8 : t);
    return e;
}

static int code_of(const VEntry *e, char *out, int *secs) {
    const char *s = vm_field_type(e, "totp");
    Totp t;
    if (!s || !s[0] || totp_parse(s, &t)) return 0;
    int left = 0, ok = !t.hotp;
    if (ok && out) totp_format(&t, totp_code(&t, (uint64_t)time(NULL), &left), out);
    totp_wipe(&t);
    if (secs) *secs = left;
    return ok;
}

/* changes when the login does; only good while this lord-vault runs */
static void rev_of(const VEntry *e, char out[33]) {
    static uint8_t k[32];
    static int made;
    uint8_t h[16];
    if (!made) { vc_random(k, 32); made = 1; }
    crypto_blake2b_ctx c;
    crypto_blake2b_keyed_init(&c, 16, k, 32);
    const char *p[2] = { text(vm_field(e, "username")), text(vm_field(e, "password")) };
    for (int i = 0; i < 2; i++) crypto_blake2b_update(&c, (const uint8_t *)p[i], strlen(p[i]) + 1);
    crypto_blake2b_final(&c, h);
    hex(h, 16, out);
}

/* own: for LordOS's own question about saving, never for the browser: what tells if it has changed, and its category */
static void login_json(VjB *b, const VEntry *e, int kind, const char *host, int own) {
    vb_open(b, '{');
    vb_ks(b, "id", e->id);
    vb_ks(b, "title", e->title);
    vb_ks(b, "user", text(vm_field(e, "username")));
    vb_ks(b, "host", host);
    vb_ks(b, "kind", web_kind(kind));
    vb_kb(b, "code", code_of(e, NULL, NULL));
    if (own) { char r[33]; rev_of(e, r); vb_ks(b, "rev", r); vb_ks(b, "cat", e->cat && kmap_cat(e->cat) ? e->cat : ""); }
    vb_close(b, '}');
}

/* ---- categories: only for LordOS's own question about saving ---- */

/* a name on one line and not long: no control character, line break, or mark that hides or turns the text round it */
static void vb_name(VjB *b, const char *k, const char *s) {
    char o[200];
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        size_t l = *p < 0x80 ? 1 : *p < 0xe0 ? 2 : *p < 0xf0 ? 3 : 4;
        for (size_t i = 1; i < l; i++) if ((p[i] & 0xc0) != 0x80) l = 1;
        unsigned c = l == 2 ? (p[0] & 0x1fu) << 6 | (p[1] & 0x3fu) : l == 3 ? (p[0] & 0xfu) << 12 | (p[1] & 0x3fu) << 6 | (p[2] & 0x3fu) : l == 4 ? 0x10000 : *p;
        int odd = c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0x61c || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x2069) || c == 0xfeff || (l == 1 && *p >= 0x80);
        if (n + l >= sizeof o) break;
        if (odd) o[n++] = ' '; else { memcpy(o + n, p, l); n += l; }
        p += l;
    }
    o[n] = 0;
    vb_ks(b, k, o);
}

/* the next of the person's own categories in the vault's list: its id, which is one; 0 at the end. at, i: where it goes on */
static int next_cat(const Vj *j, int *i, int *at, char id[72]) {
    if (vj_type(j, 0) != VJ_ARR) return 0;
    for (; *i < j->t[0].count; ) {
        int k = *i ? j->t[*at].next : 1;
        *at = k;
        ++*i;
        if (vj_type(j, k) == VJ_OBJ && vj_getsbuf(j, k, "id", id, 72) && kmap_cat(id) == 1) return k;
    }
    return 0;
}
static int cats_of(Vj *j) { return V->m.cats && !vj_parse(j, V->m.cats, strlen(V->m.cats)); }

static void cats_json(VjB *b) {
    Vj j;
    char id[72], s[72];
    vb_key(b, "cats");
    vb_open(b, '[');
    if (cats_of(&j)) {
        for (int i = 0, at = 0, n = 0, k; n < WF_CATS && (k = next_cat(&j, &i, &at, id)); n++) {
            char *name = vj_gets(&j, k, "name");
            vb_sep(b);
            vb_open(b, '{');
            vb_ks(b, "id", id);
            vb_name(b, "name", name ? name : "");
            sm_free(name);
            vj_getsbuf(&j, k, "icon", s, sizeof s); vb_name(b, "icon", s);
            vj_getsbuf(&j, k, "color", s, sizeof s); vb_name(b, "color", s);
            vj_getsbuf(&j, k, "parent", s, sizeof s); if (kmap_cat(s)) vb_ks(b, "parent", s);
            vb_close(b, '}');
        }
        vj_free(&j);
    }
    vb_close(b, ']');
}

/* the category a new login goes to: the one the question said, if it is still one of them */
static const char *cat_for(const Vj *req, char id[72]) {
    char want[72] = "";
    int k = kmap_cat(vj_getsbuf(req, 0, "cat", want, sizeof want) ? want : ""), ok = k == 2;
    Vj j;
    if (k == 1 && cats_of(&j)) {
        for (int i = 0, at = 0; !ok && next_cat(&j, &i, &at, id); ) ok = !strcmp(id, want);
        vj_free(&j);
    }
    snprintf(id, 72, "%s", ok ? want : "internet");
    return id;
}

/* the place of a yes, given or already used up: only granted() says if it is worth something */
static Allowed *slot(const Browser *b, const char *origin, const char *eid) {
    for (int i = 0; i < S.na; i++) if (!strcmp(S.a[i].br, b->id) && !strcmp(S.a[i].origin, origin) && !strcmp(S.a[i].entry, eid)) return &S.a[i];
    return NULL;
}

static void allow(const Browser *b, const char *origin, const char *eid, int once) {
    Allowed *a = slot(b, origin, eid);
    if (!a) a = S.na < WF_ALLOWED ? &S.a[S.na++] : &S.a[S.turn++ % WF_ALLOWED];
    snprintf(a->br, sizeof a->br, "%s", b->id);
    snprintf(a->entry, sizeof a->entry, "%s", eid);
    snprintf(a->origin, sizeof a->origin, "%s", origin);
    a->left = once || b->each ? 1 : -1;
    a->at = (int64_t)time(NULL);
}

/* the item, when this browser may have it on this page now, and the yes it has for that: one that lasts, while the page is one
 * of the item's own addresses; one for a single time (another address of its site, or a browser that asks every time), until it
 * is used. Every question about what is allowed comes here */
static VEntry *granted(const Browser *b, const WebAddr *page, const char *origin, const char *eid, int *kind, char *host, Allowed **al) {
    Allowed *a = slot(b, origin, eid);
    VEntry *e = a && a->left ? match(eid, page, kind, host) : NULL;
    if (!e || (a->left < 0 && *kind != WM_EXACT)) return NULL;
    if (al) *al = a;
    return e;
}

static void drop_allowed(const char *br, const char *origin) {
    int n = 0;
    for (int i = 0; i < S.na; i++) if ((br && strcmp(S.a[i].br, br)) || (origin && strcmp(S.a[i].origin, origin))) { if (n != i) S.a[n] = S.a[i]; n++; }
    crypto_wipe(&S.a[n], sizeof S.a[0] * (size_t)(S.na - n));
    S.na = n;
    S.turn = 0;
}

static int too_many(Browser *b) {
    double now = mono();
    if (b->when[b->at] && now - b->when[b->at] < 60) return 1;
    b->when[b->at] = now;
    b->at = (b->at + 1) % WF_PER_MIN;
    return 0;
}

/* the person answered yes in LordOS's own window: the vault's auto-lock counts from now, and the browser isn't one that is only
 * refused. Nothing a browser does by itself comes here, a fill of what was allowed included: it could keep the vault open */
static void person(Browser *b) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    V->last_use = (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
    b->refused = 0;
}

/* for Passwords' page: what was given (NULL: only that the browser is in use) */
static void used(Browser *b, const char *what, const char *origin, const char *eid) {
    if (what) {
        Done *d = &S.d[S.nd++ % WF_LOG];
        d->what = what;
        d->at = (int64_t)time(NULL);
        snprintf(d->br, sizeof d->br, "%s", b->id);
        snprintf(d->entry, sizeof d->entry, "%s", eid);
        snprintf(d->origin, sizeof d->origin, "%s", origin);
        vault_event("browsers", V_MAIN);
    }
    int64_t now = (int64_t)time(NULL);
    if (now - b->used > 3600 || now < b->used) { b->used = now; store(); }      /* (once an hour is enough to know if it is used) */
}

/* ---- saving ---- */

/* e with another password and one address more (either NULL: as it is), with its past kept. The item afterwards, or NULL */
static VEntry *change(const VEntry *e, const char *password, const char *url, char *err, size_t errn) {
    VEntry *n = vm_copy(e), *out = NULL;
    char id[33];
    snprintf(id, sizeof id, "%s", e->id);
    snprintf(err, errn, "memory");
    int bad = !n, had = 0;
    for (int i = 0; !bad && password && i < n->nf && !had; i++) if (!strcmp(n->f[i].k, "password")) {
        had = 1;
        sm_free(n->f[i].v);
        bad = !(n->f[i].v = sm_strdup(password));
    }
    for (int more = 0; !bad && more < 2; more++) {
        const char *v = more ? url : had ? NULL : password;
        if (!v) continue;
        VField *f = sm_realloc(n->f, sizeof *f * (size_t)(n->nf + 1));
        if (!f) { bad = 1; break; }
        n->f = f;
        f += n->nf;
        memset(f, 0, sizeof *f);
        f->k = sm_strdup(more ? "url" : "password");
        f->t = sm_strdup(more ? "url" : "hidden");
        f->v = sm_strdup(v);
        n->nf++;
        bad = !f->k || !f->t || !f->v;
    }
    VjB b;
    vb_init(&b);
    if (!bad) vm_entry_json(&b, n, 1, 0);
    Vj j;
    if (!bad && !b.oom && b.p && !vj_parse(&j, b.p, b.n)) {
        if (vm_upsert(&V->m, &j, 0, &out, err, errn)) out = NULL;
        vj_free(&j);
    }
    vb_free(&b);
    if (n) vm_entry_free(n);
    if (!out) return NULL;
    int r = vault_save(V);
    if (r != VF_OK) { snprintf(err, errn, "%s", vf_strerror(r)); return NULL; }
    vault_event("changed", V_MAIN);
    return vm_find(&V->m, id);          /* saving may bring in what another program changed: read again */
}

static VEntry *make(const char *title, const char *cat, const char *user, const char *password, const char *origin, char *err, size_t errn) {
    const char *f[3][3] = { { "username", "text", user }, { "password", "hidden", password }, { "url", "url", origin } };
    VjB b;
    VEntry *e = NULL;
    Vj j;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ks(&b, "cat", cat);
    vb_ks(&b, "title", title);
    vb_key(&b, "f");
    vb_open(&b, '[');
    for (int i = 0; i < 3; i++) {
        vb_sep(&b);
        vb_open(&b, '{');
        vb_ks(&b, "k", f[i][0]); vb_ks(&b, "t", f[i][1]); vb_ks(&b, "v", f[i][2]);
        vb_close(&b, '}');
    }
    vb_close(&b, ']');
    vb_close(&b, '}');
    snprintf(err, errn, "memory");
    if (!b.oom && !vj_parse(&j, b.p, b.n)) {
        if (vm_upsert(&V->m, &j, 0, &e, err, errn)) e = NULL;
        vj_free(&j);
    }
    vb_free(&b);
    if (!e) return NULL;
    char id[33];
    snprintf(id, sizeof id, "%s", e->id);
    int r = vault_save(V);
    if (r != VF_OK) { snprintf(err, errn, "%s", vf_strerror(r)); return NULL; }
    vault_event("changed", V_MAIN);
    return vm_find(&V->m, id);
}

/* ---- the verbs ---- */

static void begin(VjB *b) { vb_init(b); vb_open(b, '{'); vb_kb(b, "ok", 1); }
static void end(Chan *c, uint32_t id, VjB *b) { vb_close(b, '}'); reply(c, id, b); }
static void say(Chan *c, uint32_t id, const char *k, const char *v) { VjB b; begin(&b); vb_ks(&b, k, v); end(c, id, &b); }

static void op_hello(Chan *c, uint32_t id, const Vj *j) {
    if (!V->unlocked) {
        vault_probe(V);
        say(c, id, "state", V->exists ? "locked" : "none");
        return;
    }
    Browser *b = who(j);
    VjB o;
    begin(&o);
    vb_ks(&o, "state", !b ? "pair" : b->off ? "off" : "ready");
    if (b && !vault_other) { vb_ks(&o, "b", b->id); vb_kb(&o, "apart", b->apart); with_put(&o, b); }
    end(c, id, &o);
}

static void op_pair(Chan *c, uint32_t id, const Vj *j) {
    if (S.nb == WF_BROWSERS) { reply_err(c, id, "too-many"); return; }
    Browser *b = &S.b[S.nb];
    uint8_t k[32], r[8];
    char kh[65];
    memset(b, 0, sizeof *b);
    vj_getsbuf(j, 0, "name", b->name, sizeof b->name);
    vc_random(k, 32);
    vc_random(r, 8);
    crypto_blake2b(b->hash, 32, k, 32);
    hex(k, 32, kh);
    hex(r, 8, b->id);
    b->created = b->used = (int64_t)time(NULL);
    S.nb++;
    if (store()) { S.nb--; reply_err(c, id, "io"); }
    else {
        VjB o;
        begin(&o);
        vb_ks(&o, "key", kh);
        vb_ks(&o, "id", b->id);
        end(c, id, &o);
        vault_event("browsers", V_MAIN);
    }
    crypto_wipe(k, 32);
    crypto_wipe(kh, sizeof kh);
}

/* the logins of a page: every one (prompt), or those already allowed there */
static int logins(VjB *o, const Browser *b, const WebAddr *page, const char *origin, int all) {
    int had = 0;
    vb_key(o, "logins");
    vb_open(o, '[');
    for (int k = WM_EXACT; k >= WM_SITE; k--)
        for (int i = 0, n = 0; i < V->m.n && n < 100; i++) {
            const VEntry *e = V->m.e[i];
            int kind;
            char host[WEB_ORIGIN];
            if (!(all ? match(e->id, page, &kind, host) : granted(b, page, origin, e->id, &kind, host, NULL)) || kind != k) continue;
            vb_sep(o);
            login_json(o, e, kind, host, 0);
            n++;
            had = 1;
        }
    vb_close(o, ']');
    return had;
}

/* no login is of this page, but its address was made to look like one's: said in LordOS's prompt, and nothing is offered */
static void near(VjB *o, const WebAddr *page) {
    for (int i = 0; i < V->m.n; i++) {
        const VEntry *e = V->m.e[i];
        for (int k = 0; plain(e) && k < e->nf; k++) {
            WebAddr s;
            if (strcmp(e->f[k].t, "url") || web_saved(e->f[k].v, &s) || !web_alike(&s, page)) continue;
            vb_key(o, "near");
            vb_open(o, '{');
            vb_ks(o, "title", e->title);
            vb_ks(o, "host", s.host);
            vb_close(o, '}');
            return;
        }
    }
}

static int any_allowed(const Browser *b, const WebAddr *page, const char *origin) {
    int kind;
    char host[WEB_ORIGIN];
    for (int i = 0; i < S.na; i++)
        if (!strcmp(S.a[i].br, b->id) && !strcmp(S.a[i].origin, origin) && granted(b, page, origin, S.a[i].entry, &kind, host, NULL)) return 1;
    return 0;
}

/* the login the browser named, when it is allowed there now and is still what the browser showed; else NULL, answered */
static VEntry *asked(Chan *c, uint32_t id, const Vj *j, Browser *b, const WebAddr *page, const char *origin, Allowed **al) {
    char eid[40] = "", shost[WEB_ORIGIN] = "", host[WEB_ORIGIN];
    int kind;
    vj_getsbuf(j, 0, "id", eid, sizeof eid);
    vj_getsbuf(j, 0, "host", shost, sizeof shost);
    VEntry *e = granted(b, page, origin, eid, &kind, host, al);
    if (!e) { reply_err(c, id, "ask"); return NULL; }
    char *suser = vj_gets(j, 0, "user");
    int same = suser && !strcmp(suser, text(vm_field(e, "username"))) && !strcmp(shost, host);
    sm_free(suser);
    if (!same) { reply_err(c, id, "mismatch"); return NULL; }
    if (too_many(b)) { reply_err(c, id, "too-many"); return NULL; }
    return e;
}

static void op_fill(Chan *c, uint32_t id, const Vj *j, VMsg *m, Browser *b, const WebAddr *page, const char *origin) {
    char what[8] = "", num[12] = "";
    Allowed *a;
    VEntry *e = asked(c, id, j, b, page, origin, &a);
    if (!e) return;
    vj_getsbuf(j, 0, "what", what, sizeof what);
    int code = !strcmp(what, "code"), left = 0;
    if ((!code && strcmp(what, "login")) || (code && !code_of(e, num, &left))) { reply_err(c, id, "mismatch"); return; }
    if (m->nfds < 1 || m->fds[0] < 0) { crypto_wipe(num, sizeof num); reply_err(c, id, "bad-json"); return; }
    VjB o;
    vb_init(&o);
    vb_open(&o, '{');
    if (code) { vb_ks(&o, "code", num); vb_ki(&o, "left", left); }
    else {
        vb_ks(&o, "user", text(vm_field(e, "username")));
        vb_ks(&o, "password", text(vm_field(e, "password")));
    }
    vb_close(&o, '}');
    crypto_wipe(num, sizeof num);
    struct iovec iv = { o.p, o.n };
    struct msghdr mh = { .msg_iov = &iv, .msg_iovlen = 1 };
    ssize_t w = o.oom ? -1 : sendmsg(m->fds[0], &mh, MSG_NOSIGNAL | MSG_DONTWAIT);
    int ok = w == (ssize_t)o.n && o.n > 0;
    vb_free(&o);
    if (!ok) { reply_err(c, id, "io"); return; }
    if (a->left > 0) a->left--;
    used(b, code ? "code" : "fill", origin, e->id);
    reply_ok(c, id);
}

/* for lord-server, which puts it in the session's clipboard and takes it out on time (webpw/webpw.c) */
static void op_copy(Chan *c, uint32_t id, const Vj *j, Browser *b, const WebAddr *page, const char *origin) {
    Allowed *a;
    VEntry *e = asked(c, id, j, b, page, origin, &a);
    if (!e) return;
    Vj mj;
    double secs = 30;
    if (V->m.meta && !vj_parse(&mj, V->m.meta, strlen(V->m.meta))) { secs = vj_getn(&mj, 0, "clip", 30); vj_free(&mj); }
    if (!(secs >= 5 && secs <= 600)) secs = 30;             /* it always goes */
    if (a->left > 0) a->left--;
    used(b, "copy", origin, e->id);
    VjB o;
    begin(&o);
    vb_kn(&o, "seconds", (double)(int)secs);
    vb_ks(&o, "password", text(vm_field(e, "password")));
    end(c, id, &o);
}

/* what the person typed, against what is kept. all: every login of the page (LordOS's prompt); else only those allowed there */
static void op_look(Chan *c, uint32_t id, const Vj *j, Browser *b, const WebAddr *page, const char *origin, int all) {
    char *user = vj_gets(j, 0, "user"), *pw = vj_gets(j, 0, "password");
    if (!user || !pw || !pw[0]) { sm_free(user); sm_free(pw); reply_err(c, id, "bad-json"); return; }
    int same = 0, n = 0;
    VjB o;
    /* it says if a password is the right one: as few times a minute as the password itself is given */
    if (!all && too_many(b)) { sm_free(user); sm_free(pw); reply_err(c, id, "too-many"); return; }
    begin(&o);
    if (all) { vb_ks(&o, "browser", b->name); vb_kb(&o, "never", is_never(origin) > 0); cats_json(&o); vb_key(&o, "matches"); vb_open(&o, '['); }
    for (int k = WM_EXACT; k >= WM_SITE; k--)
        for (int i = 0; i < V->m.n && n < 20; i++) {
            const VEntry *e = V->m.e[i];
            int kind;
            char host[WEB_ORIGIN];
            if (!(all ? match(e->id, page, &kind, host) : granted(b, page, origin, e->id, &kind, host, NULL)) || kind != k) continue;
            const char *u = text(vm_field(e, "username"));
            /* no user in the form (the second page of a sign-in): any of the page's */
            if (user[0] && strcmp(u, user)) continue;
            n++;
            if (!strcmp(text(vm_field(e, "password")), pw)) same = 1;
            if (all) { vb_sep(&o); login_json(&o, e, kind, host, 1); }
        }
    if (all) vb_close(&o, ']');
    vb_ks(&o, "status", !all && is_never(origin) ? "never" : same ? "same" : n ? "changed" : all ? "new" : "ask");
    sm_free(user);
    sm_free(pw);
    end(c, id, &o);
}

static void op_save(Chan *c, uint32_t id, const Vj *j, Browser *b, const WebAddr *page, const char *origin) {
    char eid[40] = "", rev[40] = "", now[33], err[64] = "", host[WEB_ORIGIN], cat[72];
    char *user = vj_gets(j, 0, "user"), *pw = vj_gets(j, 0, "password");
    vj_getsbuf(j, 0, "id", eid, sizeof eid);
    vj_getsbuf(j, 0, "rev", rev, sizeof rev);
    VEntry *e = NULL;
    int kind;
    if (!user || !pw || !pw[0]) snprintf(err, sizeof err, "bad-json");
    else if (too_many(b)) snprintf(err, sizeof err, "too-many");
    else if (eid[0]) {
        e = match(eid, page, &kind, host);
        if (e) rev_of(e, now);
        if (!e || strcmp(rev, now) || (user[0] && strcmp(user, text(vm_field(e, "username"))))) { e = NULL; snprintf(err, sizeof err, "mismatch"); }
        else e = change(e, pw, NULL, err, sizeof err);
    } else e = make(page->host, cat_for(j, cat), user, pw, origin, err, sizeof err);
    sm_free(user);
    sm_free(pw);
    if (!e) { reply_err(c, id, err); return; }
    person(b);
    /* a new one is of this very address, and they typed it here a moment ago. Changing the password of one that was there says
     * nothing about who may have it: what was allowed stays as it was, one time or none included */
    if (!eid[0] && !b->each) allow(b, origin, e->id, 0);
    used(b, "save", origin, e->id);
    say(c, id, "id", e->id);
}

void webfill_ticks(const Vj *j) {
    int a = vj_get(j, 0, "of"), was = 0, now = 0;
    if (!V->unlocked || vault_other || vj_type(j, a) != VJ_ARR) return;
    load();
    for (int i = 0; i < S.nb; i++) {
        Browser *b = &S.b[i];
        int n = 0;
        was += b->nw;
        for (int k = 0; k < b->nw; k++) {
            int in = 0;
            for (int m = 0; m < j->t[a].count && !in; m++) { char t[40] = ""; vj_strbuf(j, vj_at(j, a, m), t, sizeof t); in = !strcmp(t, b->with[k]); }
            if (in) memmove(b->with[n++], b->with[k], 33);
        }
        now += b->nw = n;
    }
    if (now != was) { store(); vault_event("browsers", V_MAIN); }
}

/* Passwords' own page */
static void op_list(Chan *c, uint32_t id) {
    VjB o;
    begin(&o);
    vb_kb(&o, "suffixes", web_psl_ready());
    vb_key(&o, "browsers");
    vb_open(&o, '[');
    for (int i = 0; i < S.nb; i++) {
        const Browser *b = &S.b[i];
        vb_sep(&o);
        vb_open(&o, '{');
        vb_ks(&o, "id", b->id);
        vb_ks(&o, "name", b->name);
        vb_kn(&o, "created", (double)b->created);
        vb_kn(&o, "used", (double)b->used);
        vb_kb(&o, "off", b->off);
        vb_kb(&o, "each", b->each);
        vb_kb(&o, "apart", b->apart);
        with_put(&o, b);
        vb_key(&o, "sites");
        vb_open(&o, '[');
        for (int k = 0; k < S.na; k++) {
            if (strcmp(S.a[k].br, b->id) || !S.a[k].left) continue;
            const VEntry *e = vm_find(&V->m, S.a[k].entry);
            vb_sep(&o);
            vb_open(&o, '{');
            vb_ks(&o, "origin", S.a[k].origin);
            vb_ks(&o, "title", e ? e->title : "");
            vb_ks(&o, "user", e ? text(vm_field(e, "username")) : "");
            vb_kn(&o, "at", (double)S.a[k].at);
            vb_close(&o, '}');
        }
        vb_close(&o, ']');
        vb_close(&o, '}');
    }
    vb_close(&o, ']');
    vb_key(&o, "never");
    vb_open(&o, '[');
    for (int i = 0; i < S.nn; i++) { vb_sep(&o); vb_str(&o, S.never[i]); }
    vb_close(&o, ']');
    vb_key(&o, "done");
    vb_open(&o, '[');
    for (int i = S.nd - 1; i >= 0 && i >= S.nd - WF_LOG; i--) {
        const Done *d = &S.d[i % WF_LOG];
        const VEntry *e = vm_find(&V->m, d->entry);
        const char *name = "";
        for (int k = 0; k < S.nb; k++) if (!strcmp(S.b[k].id, d->br)) name = S.b[k].name;
        vb_sep(&o);
        vb_open(&o, '{');
        vb_ks(&o, "what", d->what);
        vb_ks(&o, "browser", name);
        vb_ks(&o, "origin", d->origin);
        vb_ks(&o, "title", e ? e->title : "");
        vb_ks(&o, "user", e ? text(vm_field(e, "username")) : "");
        vb_kn(&o, "at", (double)d->at);
        vb_close(&o, '}');
    }
    vb_close(&o, ']');
    end(c, id, &o);
}

static void kept(Chan *c, uint32_t id) {
    if (store()) reply_err(c, id, "io");
    else { reply_ok(c, id); vault_event("browsers", V_MAIN); }
}

static int page_verb(Chan *c, uint32_t id, const char *op, const Vj *j) {
    char o[WEB_ORIGIN] = "";
    Browser *b;
    if (!strcmp(op, "web-list")) { op_list(c, id); return 1; }
    if (!strcmp(op, "web-close")) { drop_allowed(NULL, NULL); reply_ok(c, id); return 1; }
    if (!strcmp(op, "web-remove") || !strcmp(op, "web-set")) {
        if (!(b = by_id(j))) { reply_err(c, id, "not-found"); return 1; }
        int each = b->each, apart = b->apart;
        if (op[4] == 's') {
            b->off = vj_getb(j, 0, "off", b->off);
            b->each = vj_getb(j, 0, "each", b->each);
            b->apart = !vault_other && vj_getb(j, 0, "apart", b->apart);
            with_get(j, 0, b);
            b->refused = 0;
        }
        if (op[4] == 'r' || b->off || each != b->each || apart != b->apart) drop_allowed(b->id, NULL);
        if (op[4] == 'r') { *b = S.b[--S.nb]; crypto_wipe(&S.b[S.nb], sizeof S.b[0]); }
        kept(c, id);
        return 1;
    }
    /* the browser's number says nothing by itself: lord-server gives it only after the first vault knew the browser's key */
    if (!strcmp(op, "web-link")) {
        char t[24] = "";
        if (!vault_other || vj_getsbuf(j, 0, "id", t, sizeof t) != 16 || strspn(t, "0123456789abcdef") != 16) { reply_err(c, id, "denied"); return 1; }
        if (by_id(j)) { reply_ok(c, id); return 1; }
        if (S.nb == WF_BROWSERS) { reply_err(c, id, "too-many"); return 1; }
        b = &S.b[S.nb++];
        memset(b, 0, sizeof *b);
        memcpy(b->id, t, 17);
        vj_getsbuf(j, 0, "name", b->name, sizeof b->name);
        b->created = b->used = (int64_t)time(NULL);
        kept(c, id);
        return 1;
    }
    if (!strcmp(op, "web-forget")) {
        vj_getsbuf(j, 0, "origin", o, sizeof o);
        /* id: what one browser may have there; without it, the address is forgotten altogether */
        if (vj_get(j, 0, "id") >= 0) {
            if (!(b = by_id(j))) { reply_err(c, id, "not-found"); return 1; }
            drop_allowed(b->id, o);
            reply_ok(c, id);
            vault_event("browsers", V_MAIN);
            return 1;
        }
        int i = is_never(o);
        drop_allowed(NULL, o);
        if (i) memmove(S.never[i - 1], S.never[--S.nn], WEB_ORIGIN);
        kept(c, id);
        return 1;
    }
    return 0;
}

int webfill_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own) {
    if (strncmp(op, "web-", 4)) return 0;
    if (V->unlocked) load();
    if (own && !strcmp(op, "web-hello")) { op_hello(c, id, j); return 1; }
    if (!V->unlocked) { reply_err(c, id, "locked"); return 1; }
    if (!S.loaded) { reply_err(c, id, "memory"); return 1; }
    if (page_verb(c, id, op, j)) return 1;
    if (!own) { reply_err(c, id, "unknown-op"); return 1; }
    if (vault_other && (!strcmp(op, "web-pair") || !strcmp(op, "web-refused") || !strcmp(op, "web-make"))) { reply_err(c, id, "denied"); return 1; }
    if (!strcmp(op, "web-pair")) { op_pair(c, id, j); return 1; }
    Browser *b = who(j);
    if (!b || b->off) { reply_err(c, id, b ? "off" : "pair"); return 1; }
    if (!strcmp(op, "web-refused")) {
        if (++b->refused >= WF_REFUSED) { b->off = 1; drop_allowed(b->id, NULL); store(); vault_event("browsers", V_MAIN); }
        VjB o;
        begin(&o);
        vb_kb(&o, "off", b->off);
        end(c, id, &o);
        return 1;
    }
    if (!strcmp(op, "web-make")) {
        VGenOpts g = { .length = 20, .upper = 1, .lower = 1, .digits = 1, .symbols = 1, .no_ambiguous = 1 };
        char *p = sm_alloc(128);
        double bits;
        if (too_many(b)) reply_err(c, id, "too-many");
        else if (!p || vg_generate(&g, p, 128, &bits)) reply_err(c, id, "memory");
        else say(c, id, "password", p);
        sm_free(p);
        return 1;
    }
    if (b->apart) { reply_err(c, id, "ask"); return 1; }
    if (!strcmp(op, "web-lock")) { vault_lock(V); reply_ok(c, id); return 1; }
    char origin[WEB_ORIGIN] = "", eid[40] = "", host[WEB_ORIGIN], err[64] = "";
    WebAddr page;
    /* a longer one is cut, and then it isn't an origin of that length: refused by its own length */
    int ot = vj_get(j, 0, "origin");
    if (vj_type(j, ot) != VJ_STR || j->t[ot].end - j->t[ot].start >= sizeof origin) { reply_err(c, id, "bad-origin"); return 1; }
    vj_strbuf(j, ot, origin, sizeof origin);
    if (web_origin(origin, &page)) { reply_err(c, id, "bad-origin"); return 1; }
    int kind;
    VjB o;
    if (!strcmp(op, "web-site")) {
        begin(&o);
        vb_ks(&o, "state", any_allowed(b, &page, origin) ? "allowed" : "ask");
        vb_kb(&o, "never", is_never(origin) > 0);
        end(c, id, &o);
    } else if (!strcmp(op, "web-logins")) {
        if (!any_allowed(b, &page, origin)) say(c, id, "state", "ask");
        else { begin(&o); vb_ks(&o, "state", "allowed"); logins(&o, b, &page, origin, 0); end(c, id, &o); }
    } else if (!strcmp(op, "web-offer")) {
        begin(&o);
        vb_ks(&o, "browser", b->name);
        vb_kb(&o, "each", b->each);
        if (!logins(&o, b, &page, origin, 1)) near(&o, &page);
        end(c, id, &o);
    } else if (!strcmp(op, "web-allow")) {
        vj_getsbuf(j, 0, "id", eid, sizeof eid);
        VEntry *e = match(eid, &page, &kind, host);
        if (!e) { reply_err(c, id, "mismatch"); return 1; }
        if (vj_getb(j, 0, "always", 0) && kind == WM_SITE) {
            e = change(e, NULL, origin, err, sizeof err);
            if (!e || !(e = match(eid, &page, &kind, host))) { reply_err(c, id, err[0] ? err : "mismatch"); return 1; }
        }
        person(b);
        allow(b, origin, eid, kind == WM_SITE);         /* another address of the site: this time only, unless it was added above */
        used(b, NULL, NULL, NULL);
        vault_event("browsers", V_MAIN);
        begin(&o);
        vb_key(&o, "login");
        login_json(&o, e, kind, host, 0);
        end(c, id, &o);
    } else if (!strcmp(op, "web-fill")) op_fill(c, id, j, m, b, &page, origin);
    else if (!strcmp(op, "web-copy")) op_copy(c, id, j, b, &page, origin);
    else if (!strcmp(op, "web-check")) op_look(c, id, j, b, &page, origin, 0);
    else if (!strcmp(op, "web-look")) op_look(c, id, j, b, &page, origin, 1);
    else if (!strcmp(op, "web-save")) op_save(c, id, j, b, &page, origin);
    else if (!strcmp(op, "web-never")) {
        int i = is_never(origin), on = vj_getb(j, 0, "on", 1);
        if (on && add_never(origin)) { reply_err(c, id, "too-many"); return 1; }
        if (!on && i) memmove(S.never[i - 1], S.never[--S.nn], WEB_ORIGIN);
        kept(c, id);
    } else reply_err(c, id, "unknown-op");
    return 1;
}
