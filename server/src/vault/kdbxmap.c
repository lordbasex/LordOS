/* kdbxmap.c — see kdbxmap.h. */
#include "kdbxmap.h"
#include "smem.h"
#include "totp.h"
#include "vcrypto.h"
#include "monocypher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HIST_MAX 20
#define ITEM "LordOS_Item"
#define CATEGORY "LordOS_Category"
#define SETTINGS "LordOS_Settings"
#define TAGS "LordOS_Tags"
#define NAMES "LordOS_Names"
#define FAVORITE "Favorite"             /* KeePass's own example of a tag: https://keepass.info/help/v2/entry.html#tags */
#define DEFAULT_META "{\"autolock\":300,\"clip\":30}"

static const char *const BUILTIN[] = { "general", "internet", "email", "finance", "cards", "network", "wifi", "ssh", "database", "apps",
                                       "licenses", "api", "identity", "crypto", "vpn", "notes", "safe", NULL };
/* the names when the file was made without the interface's (kmap_names) */
static const char *const NAME_EN[][2] = {
    { "general", "General" }, { "internet", "Internet" }, { "email", "Email" }, { "finance", "Finance" }, { "cards", "Cards" }, { "network", "Network" },
    { "wifi", "Wi-Fi" }, { "ssh", "Servers/SSH" }, { "database", "Databases" }, { "apps", "Apps" }, { "licenses", "Licenses" }, { "api", "API and tokens" },
    { "identity", "Identity and documents" }, { "crypto", "Crypto" }, { "vpn", "VPN" }, { "notes", "Secure notes" }, { "safe", "Safe" }, { NULL, NULL } };

static int seq(const char *a, const char *b) { return !strcmp(a ? a : "", b ? b : ""); }
static int is(const XNode *n, const char *name) { return !strcmp(n->name, name); }
static int builtin(const char *id) { for (int i = 0; BUILTIN[i]; i++) if (!strcmp(id, BUILTIN[i])) return 1; return 0; }
static int system_cat(const char *id) { return !strcmp(id, "mailkeys") || !strcmp(id, "keyring") || !strcmp(id, "secrets"); }
static int cat_id_ok(const char *id) {
    size_t n = strlen(id);
    if (!n || n > 64) return 0;
    for (; *id; id++) if (!((*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z') || (*id >= '0' && *id <= '9') || *id == '-' || *id == '_')) return 0;
    return 1;
}
static int hidden_type(const char *t) { return t && (!strcmp(t, "hidden") || !strcmp(t, "totp") || !strcmp(t, "pin")); }
static int is_true(const char *s) { return !strcmp(s, "True") || !strcmp(s, "true") || !strcmp(s, "1"); }

static void hex32(const uint8_t u[16], char out[33]) { for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", u[i]); }
static int unhex(const char *s, uint8_t u[16]) {
    if (strlen(s) != 32) return -1;
    for (int i = 0; i < 16; i++) { unsigned v; if (sscanf(s + 2 * i, "%2x", &v) != 1) return -1; u[i] = (uint8_t)v; }
    return 0;
}

/* ---- finding by UUID, without walking the tree each time ---- */

typedef struct { uint8_t id[16]; XNode *n; } IdxItem;
typedef struct { IdxItem *v; int n, cap; } Idx;
static int idx_cmp(const void *a, const void *b) { return memcmp(a, b, 16); }

static int idx_walk(Idx *x, XNode *g) {
    for (int i = -1; i < g->nkids; i++) {
        XNode *k = i < 0 ? g : g->kids[i];
        uint8_t u[16];
        if (i >= 0 && is(k, "Group")) { if (idx_walk(x, k)) return -1; continue; }
        if (i >= 0 && !is(k, "Entry")) continue;
        if (kdbxw_uuid(k, u)) continue;
        if (x->n == x->cap) {
            int c = x->cap ? 2 * x->cap : 64;
            IdxItem *v = sm_realloc(x->v, sizeof *v * (size_t)c);
            if (!v) return -1;
            x->v = v; x->cap = c;
        }
        memcpy(x->v[x->n].id, u, 16);
        x->v[x->n++].n = k;
    }
    return 0;
}
static int idx_make(Idx *x, const KdbxDoc *d) {
    memset(x, 0, sizeof *x);
    if (idx_walk(x, kdbxw_top(d))) { sm_free(x->v); return -1; }
    if (x->n) qsort(x->v, (size_t)x->n, sizeof *x->v, idx_cmp);
    return 0;
}
static XNode *idx_get(const Idx *x, const uint8_t id[16], const char *kind) {
    IdxItem *i = x->n ? bsearch(id, x->v, (size_t)x->n, sizeof *x->v, idx_cmp) : NULL;
    if (!i) return NULL;
    while (i > x->v && !memcmp(i[-1].id, id, 16)) i--;      /* two with one UUID: a damaged file; the first of its kind */
    for (; i < x->v + x->n && !memcmp(i->id, id, 16); i++) if (i->n && is(i->n, kind)) return i->n;
    return NULL;
}
/* Whatever takes a node out of the tree says so here first: an index never points at one that is gone. A node is freed
 * with all it holds, so its children leave the index too. (Moving one doesn't free it.) */
static void idx_forget(Idx *x, const XNode *n) {
    int leaf = is(n, "Entry");
    for (int i = 0; i < x->n; i++) for (const XNode *p = x->v[i].n; p; p = leaf ? NULL : p->parent) if (p == n) { x->v[i].n = NULL; break; }
}
/* n's place in the index is c's from now on, and n is freed */
static void idx_replace(Idx *x, XNode *n, XNode *c) {
    for (int i = 0; i < x->n; i++) if (x->v[i].n == n) x->v[i].n = c;
    idx_forget(x, n);
    kdbxw_drop(n);
}
static int idx_delete(Idx *x, KdbxDoc *d, XNode *n, int64_t now) {
    if (n == kdbxw_top(d) || !n->parent) return -1;
    idx_forget(x, n);
    return kdbxw_delete(d, n, now);
}

/* ---- attachments ---- */

int kmap_bin(const VAtt *a) { return (int)((uint32_t)a->nonce[0] | (uint32_t)a->nonce[1] << 8 | (uint32_t)a->nonce[2] << 16 | (uint32_t)a->nonce[3] << 24); }

void kmap_set_bin(VAtt *a, const char *eid, const uint8_t *data, size_t len, int bin) {
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, 16);
    crypto_blake2b_update(&c, (const uint8_t *)eid, strlen(eid) + 1);
    crypto_blake2b_update(&c, (const uint8_t *)a->name, strlen(a->name) + 1);
    if (len) crypto_blake2b_update(&c, data, len);
    crypto_blake2b_final(&c, a->id);
    memset(a->nonce, 0, sizeof a->nonce);
    memset(a->mac, 0, sizeof a->mac);
    for (int i = 0; i < 4; i++) a->nonce[i] = (uint8_t)((uint32_t)bin >> (8 * i));
    a->size = len;
}

/* ---- which attribute each field is ---- */

static const char *const STD[] = { "Title", "UserName", "Password", "URL", "Notes", "otp", NULL };
static int reserved(const char *a) {
    for (int i = 0; STD[i]; i++) if (!strcmp(a, STD[i])) return 1;
    return !strncmp(a, "KP2A_URL", 8) || !strncmp(a, "KPEX_", 5);
}

/* a name of the interface's language kept in the file: names.f.holder */
static void kept_name(const KdbxDoc *d, const char *group, const char *key, char *out, size_t n) {
    const char *s = kdbxw_custom(kdbxw_meta(d), NAMES);
    out[0] = 0;
    Vj j;
    if (s && !vj_parse(&j, s, strlen(s))) { vj_getsbuf(&j, vj_get(&j, 0, group), key, out, n); vj_free(&j); }
}

typedef struct { char (*a)[200]; int n; } Attrs;            /* a[i]: the attribute of field i; "" when it has none */

static int taken(const Attrs *t, int upto, const char *name) { for (int i = 0; i < upto; i++) if (!strcmp(t->a[i], name)) return 1; return 0; }

/* The attribute for each field. It depends on the fields alone, so the same item always gives the same names. */
static int name_fields(const KdbxDoc *d, const VField *f, int nf, Attrs *t) {
    int user = -1, mail = -1, pass = 0, url = 0, more = 0, otp = 0;
    t->n = nf;
    if (!(t->a = sm_alloc(sizeof *t->a * (size_t)(nf ? nf : 1)))) return -1;
    for (int i = nf - 1; i >= 0; i--) { if (!strcmp(f[i].k, "username")) user = i; if (!strcmp(f[i].k, "email")) mail = i; }
    if (user < 0) user = mail;                              /* an address is what a mail account signs in with */
    for (int i = 0; i < nf; i++) {
        char base[160] = "", *out = t->a[i];
        const char *k = f[i].k;
        Totp tp;
        if (i == user) strcpy(out, "UserName");
        else if (!strcmp(k, "password") && !pass++) strcpy(out, "Password");
        else if (!strcmp(k, "url") && !url++) strcpy(out, "URL");
        else if (!strcmp(k, "url")) { if (more) snprintf(out, 200, "KP2A_URL_%d", more); else strcpy(out, "KP2A_URL"); more++; }
        else if (!strcmp(f[i].t, "totp") && !otp && f[i].v[0] && !totp_parse(f[i].v, &tp)) { totp_wipe(&tp); otp = 1; strcpy(out, "otp"); }
        if (out[0]) continue;
        if (f[i].l && f[i].l[0]) snprintf(base, sizeof base, "%.150s", f[i].l);
        else kept_name(d, "f", k, base, sizeof base);
        if (!base[0]) {                                     /* our own key, made readable */
            snprintf(base, sizeof base, "%.150s", k[0] ? k : "field");
            for (char *p = base; *p; p++) if (*p == '_') *p = ' ';
            if (base[0] >= 'a' && base[0] <= 'z') base[0] = (char)(base[0] - 32);
        }
        for (char *p = base; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
        while (strlen(base) && (base[strlen(base) - 1] & 0xc0) == 0x80 && strlen(base) >= 148) base[strlen(base) - 1] = 0;   /* cut inside a letter */
        if (reserved(base)) { size_t l = strlen(base); snprintf(base + l, sizeof base - l, " (2)"); }
        snprintf(out, 200, "%s", base);
        for (int q = 2; taken(t, i, out); q++) snprintf(out, 200, "%s %d", base, q);
    }
    return 0;
}

/* ---- an entry → an item ---- */

static VField *new_field(VEntry *e, const char *k, const char *t, const char *l, const char *v) {
    if (e->nf >= 512) return NULL;
    if (!(e->nf & (e->nf - 1))) {                            /* room doubles at 0, 1, 2, 4… */
        VField *nf = sm_realloc(e->f, sizeof(VField) * (size_t)(e->nf ? 2 * e->nf : 1));
        if (!nf) return NULL;
        e->f = nf;
    }
    VField *f = &e->f[e->nf];
    f->k = sm_strdup(k); f->t = sm_strdup(t); f->l = l && l[0] ? sm_strdup(l) : NULL; f->v = sm_strdup(v ? v : "");
    e->nf++;
    return f->k && f->t && f->v ? f : NULL;
}

static int valid_type(const char *t) {
    static const char *const ok[] = { "text", "hidden", "url", "date", "number", "file", "totp", "email", "multiline", "pin", "bool", NULL };
    for (int i = 0; ok[i]; i++) if (!strcmp(t, ok[i])) return 1;
    return 0;
}

/* A 2FA secret kept the older ways (the ones the importer reads too, kdbx.c) as the address of now; NULL if it has none,
 * or one of another kind, which stays as an attribute. */
static char *old_totp(const XNode *en) {
    const char *seed = kdbxw_str(en, "TOTP Seed", NULL), *set = kdbxw_str(en, "TOTP Settings", NULL), *sec = kdbxw_str(en, "TimeOtp-Secret-Base32", NULL);
    int period = 30, digits = 6;
    const char *alg = "", *s = seed && seed[0] ? seed : sec;
    if (!s || !s[0] || strlen(s) > 512) return NULL;
    if (s == seed && set) {
        const char *semi = strchr(set, ';');
        sscanf(set, "%d", &period);
        if (semi && (semi[1] < '0' || semi[1] > '9')) return NULL;      /* Steam's own codes */
        if (semi) sscanf(semi + 1, "%d", &digits);
    } else if (s == sec) {
        const char *v;
        if ((v = kdbxw_str(en, "TimeOtp-Period", NULL))) sscanf(v, "%d", &period);
        if ((v = kdbxw_str(en, "TimeOtp-Length", NULL))) sscanf(v, "%d", &digits);
        if ((v = kdbxw_str(en, "TimeOtp-Algorithm", NULL))) alg = strstr(v, "256") ? "&algorithm=SHA256" : strstr(v, "512") ? "&algorithm=SHA512" : "";
    }
    if (period < 1 || period > 86400 || digits < 6 || digits > 10) return NULL;
    size_t n = strlen(s) + 120;
    char *u = sm_alloc(n), *o = u;
    if (!u) return NULL;
    o += sprintf(o, "otpauth://totp/?secret=");
    for (; *s; s++) if (*s != ' ' && *s != '=' && *s != '-') *o++ = *s;
    snprintf(o, n - (size_t)(o - u), "&period=%d&digits=%d%s", period, digits, alg);
    Totp t;
    if (totp_parse(u, &t)) { sm_free(u); return NULL; }
    totp_wipe(&t);
    return u;
}

typedef struct { const char *key; int used; } Seen;

/* the strings of an entry as fields: first the ones LordOS_Item names, in its order, then the rest */
static int read_fields(const XNode *en, const Vj *it, VEntry *e, int *passkey) {
    int ns = 0, bad = 0;
    for (int i = 0; i < en->nkids; i++) ns += is(en->kids[i], "String");
    Seen *s = sm_alloc(sizeof *s * (size_t)(ns + 1));
    if (!s) return -1;
    ns = 0;
    for (int i = 0; i < en->nkids; i++) if (is(en->kids[i], "String")) s[ns++].key = xml_text(xml_child(en->kids[i], "Key"));
#define MARK(name) for (int q_ = 0; q_ < ns; q_++) if (!strcmp(s[q_].key, name)) s[q_].used = 1
    MARK("Title");
    MARK("Notes");
    int maxc = 0;
    int arr = it ? vj_get(it, 0, "f") : -1;
    if (it && vj_type(it, arr) == VJ_ARR) for (int i = 0, k = arr + 1; i < it->t[arr].count && i < 512; i++, k = it->t[k].next) {
        char key[72], ty[16], at[200], *lab = NULL;
        if (vj_type(it, k) != VJ_OBJ) continue;
        vj_getsbuf(it, k, "k", key, sizeof key);
        vj_getsbuf(it, k, "t", ty, sizeof ty);
        vj_getsbuf(it, k, "a", at, sizeof at);
        lab = vj_gets(it, k, "l");
        const char *v = at[0] ? kdbxw_str(en, at, NULL) : "";
        int std = !strcmp(at, "UserName") || !strcmp(at, "Password") || !strcmp(at, "URL");
        if (key[0] && valid_type(ty) && (v || std)) {        /* one that is gone was deleted by another program */
            if (!new_field(e, key, ty, lab, v)) bad = 1;
            if (at[0]) MARK(at);
        }
        if (key[0] == 'c') { int c = atoi(key + 1); if (c > maxc && c < 100000) maxc = c; }
        sm_free(lab);
    }
    const char *v;
    if ((v = kdbxw_str(en, "UserName", NULL)) && v[0]) for (int q = 0; q < ns; q++) if (!strcmp(s[q].key, "UserName") && !s[q].used) bad |= !new_field(e, "username", "text", NULL, v);
    if ((v = kdbxw_str(en, "Password", NULL)) && v[0]) for (int q = 0; q < ns; q++) if (!strcmp(s[q].key, "Password") && !s[q].used) bad |= !new_field(e, "password", "hidden", NULL, v);
    if ((v = kdbxw_str(en, "URL", NULL)) && v[0]) for (int q = 0; q < ns; q++) if (!strcmp(s[q].key, "URL") && !s[q].used) bad |= !new_field(e, "url", "url", NULL, v);
    MARK("UserName"); MARK("Password"); MARK("URL");
    char *ot = kdbxw_str(en, "otp", NULL) ? NULL : old_totp(en);
    if (ot) {
        bad |= !new_field(e, "totp", "totp", NULL, ot);
        MARK("TOTP Seed"); MARK("TOTP Settings"); MARK("TimeOtp-Secret-Base32"); MARK("TimeOtp-Period"); MARK("TimeOtp-Length"); MARK("TimeOtp-Algorithm");
        sm_free(ot);
    }
    for (int q = 0; q < ns && !bad; q++) {
        if (s[q].used) continue;
        s[q].used = 1;
        const char *a = s[q].key;
        int prot = 0;
        v = kdbxw_str(en, a, &prot);
        if (!v || !a[0]) continue;
        if (!strncmp(a, "KPEX_", 5)) { *passkey = 1; continue; }     /* a passkey: not a field, and never shown */
        if (!strcmp(a, "otp")) { bad |= !new_field(e, "totp", "totp", NULL, v); continue; }
        if (!strncmp(a, "KP2A_URL", 8)) { bad |= !new_field(e, "url", "url", NULL, v); continue; }
        char key[24];
        snprintf(key, sizeof key, "c%d", ++maxc);
        bad |= !new_field(e, key, prot ? "hidden" : strchr(v, '\n') ? "multiline" : "text", a, v);
    }
#undef MARK
    sm_free(s);
    return bad ? -1 : 0;
}

/* Tags apart from "Favorite", sorted and joined, to know whether another program changed them */
static int str_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static char **split_tags(const char *t, int *n) {
    char **v = NULL;
    *n = 0;
    while (*t) {
        while (*t == ' ' || *t == ';' || *t == ',') t++;
        const char *a = t;
        while (*t && *t != ';' && *t != ',') t++;
        const char *b = t;
        while (b > a && b[-1] == ' ') b--;
        if (b == a || *n >= 128) continue;
        char **nv = sm_realloc(v, sizeof *v * (size_t)(*n + 1)), *s = nv ? sm_strndup(a, (size_t)(b - a)) : NULL;
        if (nv) v = nv;
        if (!s) continue;
        v[(*n)++] = s;
    }
    return v;
}
static void free_strs(char **v, int n) { for (int i = 0; i < n; i++) sm_free(v[i]); sm_free(v); }

static char *join_sorted(char **v, int n) {
    char **c = sm_alloc(sizeof *c * (size_t)(n + 1));
    VjB b;
    vb_init(&b);
    if (c) {
        if (n) memcpy(c, v, sizeof *c * (size_t)n);
        if (n > 1) qsort(c, (size_t)n, sizeof *c, str_cmp);
        for (int i = 0; i < n; i++) { if (i) vb_raw(&b, ";"); vb_raw(&b, c[i]); }
    }
    sm_free(c);
    char *r = sm_strdup(b.p ? b.p : "");
    vb_free(&b);
    return r;
}

static int read_tags(const XNode *en, const Vj *it, VEntry *e) {
    int n;
    char **v = split_tags(xml_text(xml_child(en, "Tags")), &n);
    char *now = join_sorted(v, n), *was = it ? vj_gets(it, 0, "tw") : NULL;
    int arr = was && now && !strcmp(was, now) ? vj_get(it, 0, "tg") : -1;
    if (arr >= 0 && vj_type(it, arr) == VJ_ARR) {           /* as we wrote them: the real ones are kept apart */
        free_strs(v, n);
        v = NULL;
        n = 0;
        int cnt = it->t[arr].count > 128 ? 128 : it->t[arr].count;
        v = sm_alloc(sizeof *v * (size_t)(cnt + 1));
        for (int i = 0, k = arr + 1; v && i < cnt; i++, k = it->t[k].next) { char *s = vj_str(it, k); if (s) v[n++] = s; }
        e->fav = vj_getb(it, 0, "fav", 0);
    } else {
        int o = 0;
        for (int i = 0; i < n; i++) if (!strcmp(v[i], FAVORITE)) { e->fav = 1; sm_free(v[i]); } else v[o++] = v[i];
        n = o;
    }
    sm_free(now);
    sm_free(was);
    e->tags = v;
    e->ntags = n;
    return 0;
}

static const char *mime_of(const char *name) {
    static const char *const m[][2] = { { ".png", "image/png" }, { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" }, { ".txt", "text/plain" }, { ".pdf", "application/pdf" }, { NULL, NULL } };
    const char *dot = strrchr(name, '.');
    for (int i = 0; dot && m[i][0]; i++) if (!strcasecmp(dot, m[i][0])) return m[i][1];
    return "application/octet-stream";
}

static int read_atts(const KdbxDoc *d, const XNode *en, const Vj *it, VEntry *e) {
    for (int i = 0; i < en->nkids; i++) {
        XNode *b = en->kids[i];
        int bin = is(b, "Binary") ? kdbxw_bin_of(d, b) : -1;
        const char *name = xml_text(xml_child(b, "Key"));
        if (bin < 0 || !name[0] || e->natt >= 256) continue;
        VAtt *na = sm_realloc(e->att, sizeof(VAtt) * (size_t)(e->natt + 1));
        if (!na) return -1;
        e->att = na;
        VAtt *a = &e->att[e->natt];
        memset(a, 0, sizeof *a);
        a->name = sm_strdup(name);
        char *mm = it ? vj_gets(it, vj_get(it, 0, "m"), name) : NULL;
        a->mime = mm && mm[0] ? mm : sm_strdup(mime_of(name));
        if (mm && !mm[0]) sm_free(mm);
        e->natt++;                                           /* counted first: what frees the item frees these */
        if (!a->name || !a->mime) return -1;
        kmap_set_bin(a, e->id, d->bins[bin].data, d->bins[bin].len, bin);
    }
    return 0;
}

static void put_fields(VjB *b, const VField *f, int nf) {
    vb_key(b, "f");
    vb_open(b, '[');
    for (int i = 0; i < nf; i++) {
        vb_sep(b);
        vb_open(b, '{');
        vb_ks(b, "k", f[i].k);
        vb_ks(b, "t", f[i].t);
        if (f[i].l) vb_ks(b, "l", f[i].l);
        vb_ks(b, "v", f[i].v);
        vb_close(b, '}');
    }
    vb_close(b, ']');
}

static void free_fields(VEntry *e) {
    for (int i = 0; i < e->nf; i++) { sm_free(e->f[i].k); sm_free(e->f[i].t); sm_free(e->f[i].l); sm_free(e->f[i].v); }
    sm_free(e->f);
    e->f = NULL;
    e->nf = 0;
}

/* LordOS_Item of an entry, parsed; NULL if it has none or it isn't ours to understand */
static Vj *item_of(const XNode *en, Vj *j) {
    const char *s = kdbxw_custom(en, ITEM);
    if (!s || vj_parse(j, s, strlen(s))) return NULL;
    if (vj_type(j, 0) == VJ_OBJ && (int)vj_getn(j, 0, "v", 0) == 1) return j;
    vj_free(j);
    return NULL;
}

/* its past versions, the newest first, as the vault has always kept them */
static char *read_history(const XNode *en) {
    const XNode *h = xml_child(en, "History");
    VjB b;
    vb_init(&b);
    vb_open(&b, '[');
    int n = 0;
    for (int i = h ? h->nkids - 1 : -1; i >= 0 && n < HIST_MAX; i--) {
        const XNode *v = h->kids[i];
        if (!is(v, "Entry")) continue;
        VEntry t;
        Vj j, *it = item_of(v, &j);
        int pk = 0;
        memset(&t, 0, sizeof t);
        read_fields(v, it, &t, &pk);
        if (it) vj_free(it);
        vb_sep(&b);
        vb_open(&b, '{');
        vb_kn(&b, "t", (double)kdbxw_time(v, "LastModificationTime"));
        const char *ti = kdbxw_str(v, "Title", NULL);
        vb_ks(&b, "title", ti ? ti : "");
        put_fields(&b, t.f, t.nf);
        vb_close(&b, '}');
        free_fields(&t);
        n++;
    }
    vb_close(&b, ']');
    if (b.oom) { vb_free(&b); return NULL; }
    return b.p;
}

typedef struct { XNode *g; char id[72]; } GCat;              /* a group and the category it is */
typedef struct { GCat *v; int n, cap; } GCats;

static const char *cat_of_group(const GCats *c, const XNode *g) { for (int i = 0; i < c->n; i++) if (c->v[i].g == g) return c->v[i].id; return NULL; }
static XNode *group_of_cat(const GCats *c, const char *id) { for (int i = 0; i < c->n; i++) if (!strcmp(c->v[i].id, id)) return c->v[i].g; return NULL; }

static VEntry *read_entry(const KdbxDoc *d, const XNode *en, const char *cat, int binned, const GCats *cats, const Idx *x) {
    VEntry *e = sm_alloc(sizeof *e);
    uint8_t u[16];
    if (!e || kdbxw_uuid(en, u)) { sm_free(e); return NULL; }
    hex32(u, e->id);
    Vj j, *it = item_of(en, &j);
    const char *s = kdbxw_str(en, "Title", NULL);
    e->title = sm_strdup(s ? s : "");
    s = kdbxw_str(en, "Notes", NULL);
    e->notes = s && s[0] ? sm_strdup(s) : NULL;
    e->created = kdbxw_time(en, "CreationTime");
    e->modified = kdbxw_time(en, "LastModificationTime");
    int pk = 0, bad = read_fields(en, it, e, &pk) || read_tags(en, it, e) || read_atts(d, en, it, e);
    char ic[72] = "";
    if (it) {
        e->arch = vj_getb(it, 0, "arch", 0);
        e->rotate = (int)vj_getn(it, 0, "r", 0);
        if (e->rotate < 0 || e->rotate > 3650) e->rotate = 0;
        e->pwch = (int64_t)vj_getn(it, 0, "pw", 0);
        vj_getsbuf(it, 0, "c", ic, sizeof ic);
        if (!cat_id_ok(ic) || system_cat(ic)) ic[0] = 0;     /* a file can't put its items in the system's categories */
    }
    if (binned) {
        uint8_t p[16];
        XNode *pp = xml_child(en, "PreviousParentGroup");
        const char *pt = xml_text(pp);
        size_t k = 0;
        uint8_t *pb = *pt && strlen(pt) < 64 ? b64_decode(pt, strlen(pt), &k) : NULL;
        XNode *from = pb && k == 16 ? (memcpy(p, pb, 16), idx_get(x, p, "Group")) : NULL;
        sm_free(pb);
        const char *fc = from ? cat_of_group(cats, from) : NULL;
        cat = fc ? fc : ic[0] ? ic : "general";
        e->trash = kdbxw_time(en, "LocationChanged");
        if (it && (int64_t)vj_getn(it, 0, "tr", 0)) e->trash = (int64_t)vj_getn(it, 0, "tr", 0);
        if (e->trash <= 0) e->trash = e->modified > 0 ? e->modified : 1;
    }
    e->cat = sm_strdup(cat ? cat : ic[0] ? ic : "general");
    /* the password changed after we last wrote the item: another program did it, then */
    const char *pw = vm_field(e, "password");
    if (pw && pw[0]) {
        int64_t mt = it ? (int64_t)vj_getn(it, 0, "mt", 0) : 0;
        if (!e->pwch) e->pwch = it ? 0 : e->modified;
        if (it && mt && e->modified > mt) {
            const XNode *h = xml_child(en, "History"), *last = h && h->nkids ? h->kids[h->nkids - 1] : NULL;
            const char *was = last ? kdbxw_str(last, "Password", NULL) : NULL;
            if (was && strcmp(was, pw)) e->pwch = e->modified;
        }
    }
    if (pk) e->x = sm_strdup("{\"passkey\":true}");          /* for the interface only */
    else if (it) {
        /* "mk" would make it one of Mail's keys and "kr" a keyring item: a file can't say that of its own items */
        int xo = vj_get(it, 0, "x");
        if (vj_type(it, xo) == VJ_OBJ && vj_get(it, xo, "mk") < 0 && vj_get(it, xo, "kr") < 0 && vj_get(it, xo, "ss") < 0)
            e->x = sm_strndup(it->s + it->t[xo].start, it->t[xo].end - it->t[xo].start);
    }
    e->hist = read_history(en);
    if (it) vj_free(it);
    if (bad || !e->title || !e->cat || !e->hist) { vm_entry_free(e); return NULL; }
    vm_refresh(e);
    return e;
}

/* ---- groups → categories ---- */

static XNode *bin_group(const KdbxDoc *d, const Idx *x) {
    const char *t = xml_text(xml_child(kdbxw_meta(d), "RecycleBinUUID"));
    size_t k = 0;
    uint8_t *b = *t && strlen(t) < 64 ? b64_decode(t, strlen(t), &k) : NULL;
    XNode *g = b && k == 16 ? idx_get(x, b, "Group") : NULL;
    sm_free(b);
    return g == kdbxw_top(d) ? NULL : g;
}

static int gcat_add(GCats *c, XNode *g, const char *id) {
    if (c->n == c->cap) {
        int n = c->cap ? 2 * c->cap : 32;
        GCat *v = sm_realloc(c->v, sizeof *v * (size_t)n);
        if (!v) return -1;
        c->v = v; c->cap = n;
    }
    c->v[c->n].g = g;
    snprintf(c->v[c->n++].id, sizeof c->v->id, "%s", id);
    return 0;
}


/* The category of each group (not of the bin nor of what is in it), and the person's own ones as JSON */
static int read_cats(const KdbxDoc *d, XNode *g, const XNode *bin, const char *parent, GCats *c, VjB *b) {
    for (int i = 0; i < g->nkids; i++) {
        XNode *k = g->kids[i];
        if (!is(k, "Group") || k == bin) continue;
        char id[72] = "", ph[33];
        uint8_t u[16];
        const char *s = kdbxw_custom(k, CATEGORY);
        Vj j;
        int have = s && !vj_parse(&j, s, strlen(s));
        if (have) vj_getsbuf(&j, 0, "id", id, sizeof id);
        if (!cat_id_ok(id) || system_cat(id) || group_of_cat(c, id)) {      /* made by another program, or a copy of one of ours */
            if (kdbxw_uuid(k, u)) memset(u, 0, 16);
            hex32(u, ph);
            snprintf(id, sizeof id, "g%s", ph);
            if (group_of_cat(c, id)) { if (have) vj_free(&j); continue; }
        }
        int r = gcat_add(c, k, id);
        if (!r && !builtin(id)) {
            const char *name = xml_text(xml_child(k, "Name"));
            vb_sep(b);
            vb_open(b, '{');
            vb_ks(b, "id", id);
            vb_ks(b, "name", name[0] ? name : id);
            int more = 0;
            if (have && vj_type(&j, 0) == VJ_OBJ) for (int q = 0, m = 1; q < j.t[0].count; q++, m = j.t[m + 1].next) {
                char key[40];
                vj_strbuf(&j, m, key, sizeof key);
                if (!strcmp(key, "id") || !strcmp(key, "name") || !strcmp(key, "parent")) continue;
                int val = m + 1, str = j.t[val].type == VJ_STR;
                vb_key(b, key);
                vb_rawn(b, j.s + j.t[val].start - str, j.t[val].end - j.t[val].start + (size_t)(2 * str));
                more = 1;
            }
            if (!more) { vb_ks(b, "icon", "folder"); vb_ks(b, "color", "#8e8e93"); vb_ks(b, "template", "general"); }
            if (parent) vb_ks(b, "parent", parent);
            vb_close(b, '}');
        }
        if (have) vj_free(&j);
        if (r || read_cats(d, k, bin, id, c, b)) return -1;
    }
    return 0;
}

static int push(VModel *m, VEntry *e) {
    if (m->n == m->cap) {
        int nc = m->cap ? m->cap * 2 : 64;
        VEntry **ne = sm_realloc(m->e, sizeof(VEntry *) * (size_t)nc);
        if (!ne) return -1;
        m->e = ne;
        m->cap = nc;
    }
    m->e[m->n++] = e;
    return 0;
}

static int read_group(const KdbxDoc *d, const XNode *g, const XNode *bin, int binned, const GCats *c, const Idx *x, VModel *m) {
    if (g == bin) binned = 1;
    const char *cat = cat_of_group(c, g);
    for (int i = 0; i < g->nkids; i++) {
        const XNode *k = g->kids[i];
        uint8_t u[16];
        if (is(k, "Group")) { if (read_group(d, k, bin, binned, c, x, m)) return -1; continue; }
        if (!is(k, "Entry") || kdbxw_uuid(k, u) || idx_get(x, u, "Entry") != k) continue;    /* without a UUID, or a repeated one: left alone */
        VEntry *e = read_entry(d, k, cat, binned, c, x);
        if (!e || push(m, e)) { vm_entry_free(e); return -1; }
    }
    return 0;
}

static char *json_or(const char *s, int type, const char *def) {
    Vj j;
    int ok = s && !vj_parse(&j, s, strlen(s));
    if (ok) { ok = vj_type(&j, 0) == type; vj_free(&j); }
    return sm_strdup(ok ? s : def);
}

static int load_all(VModel *m, const KdbxDoc *d, Idx *x, GCats *c) {
    vm_init(m);
    memset(c, 0, sizeof *c);
    if (idx_make(x, d)) return -1;
    XNode *bin = bin_group(d, x), *top = kdbxw_top(d);
    VjB b;
    vb_init(&b);
    vb_open(&b, '[');
    int bad = read_cats(d, top, bin, NULL, c, &b);
    vb_close(&b, ']');
    if (b.oom) { vb_free(&b); bad = 1; } else m->cats = b.p;
    m->meta = json_or(kdbxw_custom(kdbxw_meta(d), SETTINGS), VJ_OBJ, DEFAULT_META);
    m->tags = json_or(kdbxw_custom(kdbxw_meta(d), TAGS), VJ_ARR, "[]");
    if (!bad) bad = read_group(d, top, bin, 0, c, x, m);
    if (bad || !m->meta || !m->tags) { vm_free(m); sm_free(x->v); sm_free(c->v); return -1; }
    return 0;
}

int kmap_load(VModel *m, const KdbxDoc *d) {
    Idx x;
    GCats c;
    unsigned f = sm_failures();
    if (load_all(m, d, &x, &c)) return -1;
    sm_free(x.v);
    sm_free(c.v);
    if (f == sm_failures()) return 0;
    vm_free(m);                                              /* a piece is missing: saving it would take it out of the file */
    return -1;
}

/* ---- items → the document ---- */

int kmap_names(KdbxDoc *d, const char *json) {
    XNode *m = kdbxw_meta(d);
    Vj j;
    if (kdbxw_custom(m, NAMES)) return 0;
    if (!json || strlen(json) > 65536 || vj_parse(&j, json, strlen(json))) return -1;
    int ok = vj_type(&j, 0) == VJ_OBJ;
    vj_free(&j);
    return ok ? kdbxw_custom_set(m, NAMES, json) : -1;
}

/* what the value is in the file: a bare 2FA secret becomes the address other programs read */
static char *file_value(const VField *f, const char *attr, const char *title, const char *user) {
    if (strcmp(attr, "otp") || !strncmp(f->v, "otpauth://", 10)) return sm_strdup(f->v);
    VjB b;
    vb_init(&b);
    vb_raw(&b, "otpauth://totp/");
    for (int part = 0; part < 2; part++) {
        const char *s = part ? user : title;
        if (part) { if (!s || !s[0]) break; vb_raw(&b, ":"); }
        for (; s && *s; s++) {
            char e[4];
            unsigned char ch = (unsigned char)*s;
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' || ch == '_') { e[0] = (char)ch; e[1] = 0; }
            else snprintf(e, sizeof e, "%%%02X", ch);
            vb_raw(&b, e);
        }
    }
    vb_raw(&b, "?secret=");
    for (const char *s = f->v; *s; s++) if (*s != ' ' && *s != '-' && *s != '=') { char ch[2] = { *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s, 0 }; vb_raw(&b, ch); }
    vb_raw(&b, "&period=30&digits=6");
    char *r = b.oom ? NULL : sm_strdup(b.p);
    vb_free(&b);
    return r;
}

/* the title and fields of an item in an entry, and which is which in *item (the "f" of LordOS_Item). old: the attributes
 * the entry's fields were read from, to take away the ones that are gone; NULL when it is new. */
static int write_fields(KdbxDoc *d, XNode *en, const char *title, const VField *f, int nf, const Attrs *old, VjB *item) {
    Attrs t = { 0 };
    if (name_fields(d, f, nf, &t)) return -1;
    int bad = kdbxw_str_set(en, "Title", title ? title : "", 0);
    const char *user = NULL;
    for (int i = 0; i < nf; i++) if (!strcmp(t.a[i], "UserName")) user = f[i].v;
    for (int i = 0; old && i < old->n; i++) if (old->a[i][0] && !taken(&t, nf, old->a[i])) kdbxw_str_del(en, old->a[i]);
    vb_key(item, "f");
    vb_open(item, '[');
    for (int i = 0; i < nf && !bad; i++) {
        int std = !strcmp(t.a[i], "UserName") || !strcmp(t.a[i], "Password") || !strcmp(t.a[i], "URL");
        int put = f[i].v[0] || std;                          /* an empty field of a template is only in LordOS_Item */
        if (put) {
            char *v = file_value(&f[i], t.a[i], title, user);
            bad = !v || kdbxw_str_set(en, t.a[i], v, hidden_type(f[i].t) || !strcmp(t.a[i], "Password"));
            sm_free(v);
        } else kdbxw_str_del(en, t.a[i]);
        vb_sep(item);
        vb_open(item, '{');
        vb_ks(item, "k", f[i].k);
        vb_ks(item, "t", f[i].t);
        if (put) vb_ks(item, "a", t.a[i]);
        if (f[i].l && f[i].l[0]) vb_ks(item, "l", f[i].l);
        vb_close(item, '}');
    }
    vb_close(item, ']');
    sm_free(t.a);
    return bad ? -1 : 0;
}

/* the attributes the view's fields came from, by asking the entry again */
static int attrs_now(const XNode *en, Attrs *t) {
    int n = 0;
    for (int i = 0; i < en->nkids; i++) n += is(en->kids[i], "String");
    if (!(t->a = sm_alloc(sizeof *t->a * (size_t)(n + 1)))) return -1;
    t->n = 0;
    for (int i = 0; i < en->nkids; i++) if (is(en->kids[i], "String")) {
        const char *k = xml_text(xml_child(en->kids[i], "Key"));
        if (!strcmp(k, "Title") || !strcmp(k, "Notes") || !strncmp(k, "KPEX_", 5) || strlen(k) >= 200) continue;
        strcpy(t->a[t->n++], k);
    }
    return 0;
}

static int same_fields(const VEntry *a, const VEntry *b) {
    if (a->nf != b->nf || !seq(a->title, b->title)) return 0;
    for (int i = 0; i < a->nf; i++)
        if (!seq(a->f[i].k, b->f[i].k) || !seq(a->f[i].v, b->f[i].v) || !seq(a->f[i].l, b->f[i].l) || !seq(a->f[i].t, b->f[i].t)) return 0;
    return 1;
}
static int same_tags(const VEntry *a, const VEntry *b) {
    if (a->fav != b->fav || a->ntags != b->ntags) return 0;
    for (int i = 0; i < a->ntags; i++) if (strcmp(a->tags[i], b->tags[i])) return 0;
    return 1;
}
static int same_atts(const VEntry *a, const VEntry *b) {
    if (a->natt != b->natt) return 0;
    for (int i = 0; i < a->natt; i++) if (memcmp(a->att[i].id, b->att[i].id, 16) || !seq(a->att[i].name, b->att[i].name) || !seq(a->att[i].mime, b->att[i].mime)) return 0;
    return 1;
}

static void item_end(VjB *b, const VEntry *e, const char *tw) {
    if (e->rotate) vb_ki(b, "r", e->rotate);
    if (e->pwch) vb_ki(b, "pw", e->pwch);
    if (e->arch) vb_kb(b, "arch", 1);
    vb_ks(b, "c", e->cat);
    if (e->trash) vb_ki(b, "tr", e->trash);
    vb_ki(b, "mt", e->modified);
    if (tw) {
        vb_ks(b, "tw", tw);
        vb_kb(b, "fav", e->fav);
        vb_key(b, "tg");
        vb_open(b, '[');
        for (int i = 0; i < e->ntags; i++) { vb_sep(b); vb_str(b, e->tags[i]); }
        vb_close(b, ']');
    }
    int any = 0;
    for (int i = 0; i < e->natt; i++) if (strcmp(e->att[i].mime, mime_of(e->att[i].name))) {
        if (!any++) { vb_key(b, "m"); vb_open(b, '{'); }
        vb_ks(b, e->att[i].name, e->att[i].mime);
    }
    if (any) vb_close(b, '}');
    if (e->x && !strstr(e->x, "\"passkey\"")) { vb_key(b, "x"); vb_raw(b, e->x); }
}

/* past versions of an item that is new in the file (a vault being converted) */
static int write_history(KdbxDoc *d, XNode *en, const VEntry *e) {
    Vj j;
    if (!e->hist || vj_parse(&j, e->hist, strlen(e->hist))) return 0;
    int bad = 0, n = vj_type(&j, 0) == VJ_ARR ? j.t[0].count : 0;
    for (int i = n - 1; i >= 0 && !bad; i--) {               /* ours is newest first; the file's, oldest first */
        int v = vj_at(&j, 0, i), arr = vj_get(&j, v, "f");
        if (vj_type(&j, v) != VJ_OBJ) continue;
        VEntry t;
        memset(&t, 0, sizeof t);
        for (int q = 0, k = arr + 1; vj_type(&j, arr) == VJ_ARR && q < j.t[arr].count && !bad; q++, k = j.t[k].next) {
            char *fk = vj_gets(&j, k, "k"), *ft = vj_gets(&j, k, "t"), *fl = vj_gets(&j, k, "l"), *fv = vj_gets(&j, k, "v");
            bad = !new_field(&t, fk ? fk : "", ft && valid_type(ft) ? ft : "text", fl, fv);
            sm_free(fk); sm_free(ft); sm_free(fl); sm_free(fv);
        }
        char *title = vj_gets(&j, v, "title");
        XNode *h = kdbxw_history_add(en, (int64_t)vj_getn(&j, v, "t", 0));
        VjB it;
        vb_init(&it);
        vb_open(&it, '{');
        vb_ki(&it, "v", 1);
        bad = bad || !h || write_fields(d, h, title, t.f, t.nf, NULL, &it);
        vb_close(&it, '}');
        bad = bad || it.oom || kdbxw_custom_set(h, ITEM, it.p);
        vb_free(&it);
        sm_free(title);
        free_fields(&t);
    }
    vj_free(&j);
    return bad ? -1 : 0;
}

static int write_entry(KdbxDoc *d, XNode *en, const VEntry *was, const VEntry *e) {
    int fresh = !was, bad = 0, fields = fresh || !same_fields(was, e);
    Attrs old = { 0 };
    if (!fresh && attrs_now(en, &old)) return -1;
    if (!fresh && fields) {
        long max = strtol(xml_text(xml_child(kdbxw_meta(d), "HistoryMaxItems")), NULL, 10);
        bad = kdbxw_history_push(en, max > 0 && max < 1000 ? (int)max : HIST_MAX);
    }
    VjB it;
    vb_init(&it);
    vb_open(&it, '{');
    vb_ki(&it, "v", 1);
    if (fields) bad = bad || write_fields(d, en, e->title, e->f, e->nf, fresh ? NULL : &old, &it);
    else {                                                   /* what its attributes are goes on being what it was */
        Vj j, *was_it = item_of(en, &j);
        int f = was_it ? vj_get(was_it, 0, "f") : -1;
        if (f >= 0 && vj_type(was_it, f) == VJ_ARR) { vb_key(&it, "f"); vb_rawn(&it, j.s + j.t[f].start, j.t[f].end - j.t[f].start); }
        if (was_it) vj_free(was_it);
    }
    sm_free(old.a);
    if (!bad && (fresh ? e->notes && e->notes[0] : !seq(was->notes, e->notes))) bad = kdbxw_str_set(en, "Notes", e->notes ? e->notes : "", 0);
    /* tags: the ones other programs would split or take for something else keep their real name with us */
    int odd = 0, nt = 0;
    char **tv = sm_alloc(sizeof *tv * (size_t)(e->ntags + 2)), *tw = NULL;
    if (!tv) bad = 1;
    for (int i = 0; tv && i < e->ntags; i++) {
        char *s = sm_strdup(e->tags[i]);
        if (!s) { bad = 1; break; }
        if (strpbrk(s, ";,") || !strcmp(s, FAVORITE) || s[0] == ' ' || !s[0] || s[strlen(s) - 1] == ' ') odd = 1;
        for (char *p = s; *p; p++) if (*p == ';' || *p == ',' || (unsigned char)*p < 0x20) { *p = ' '; odd = 1; }
        tv[nt++] = s;
    }
    if (tv && e->fav) { if (!(tv[nt] = sm_strdup(FAVORITE))) bad = 1; else nt++; }
    if (!bad && (fresh ? nt : !same_tags(was, e))) bad = kdbxw_tags_set(en, (const char *const *)tv, nt);
    if (!bad && odd) {
        int n;
        char **back = split_tags(xml_text(xml_child(en, "Tags")), &n);
        tw = join_sorted(back, n);
        free_strs(back, n);
    }
    if (tv) free_strs(tv, nt);
    /* attachments */
    if (!bad && (fresh || !same_atts(was, e))) {
        for (int i = 0; !fresh && i < was->natt; i++) {
            int keep = 0;
            for (int k = 0; k < e->natt; k++) keep |= !strcmp(e->att[k].name, was->att[i].name);
            if (!keep) kdbxw_detach(en, was->att[i].name);
        }
        for (int i = 0; i < e->natt && !bad; i++) {
            int have = 0;
            for (int k = 0; !fresh && k < was->natt; k++) have |= !memcmp(e->att[i].id, was->att[k].id, 16);
            if (!have) bad = kdbxw_attach_bin(d, en, e->att[i].name, kmap_bin(&e->att[i]));
        }
    }
    item_end(&it, e, tw);
    sm_free(tw);
    vb_close(&it, '}');
    bad = bad || it.oom || kdbxw_custom_set(en, ITEM, it.p) || kdbxw_time_set(en, "LastModificationTime", e->modified);
    if (fresh) bad = bad || kdbxw_time_set(en, "CreationTime", e->created) || write_history(d, en, e);
    vb_free(&it);
    return bad ? -1 : 0;
}

/* the group of a category, made if there is none */
static XNode *cat_group(KdbxDoc *d, GCats *c, const char *id, int64_t now) {
    XNode *g = group_of_cat(c, id);
    if (g) return g;
    char name[200] = "", j[96];
    kept_name(d, "c", id, name, sizeof name);
    for (int i = 0; !name[0] && NAME_EN[i][0]; i++) if (!strcmp(NAME_EN[i][0], id)) snprintf(name, sizeof name, "%s", NAME_EN[i][1]);
    snprintf(j, sizeof j, "{\"id\":\"%s\"}", cat_id_ok(id) ? id : "general");
    if (!(g = kdbxw_group_add(kdbxw_top(d), name[0] ? name : id, NULL, now))) return NULL;
    return kdbxw_custom_set(g, CATEGORY, j) || gcat_add(c, g, id) ? NULL : g;
}

/* the person's categories: names, parents, icons */
static int write_cats(KdbxDoc *d, Idx *x, GCats *c, const char *was, const char *cats, int64_t now) {
    Vj j, o;
    if (seq(was, cats)) return 0;
    if (!cats || vj_parse(&j, cats, strlen(cats))) return -1;
    int have_o = was && !vj_parse(&o, was, strlen(was));
    int n = vj_type(&j, 0) == VJ_ARR ? j.t[0].count : 0, bad = 0;
    /* one pass to make them; then the ones that change parents go to the root, and from there to their place, so that two
     * can trade places */
    for (int pass = 0; pass < 3 && !bad; pass++) for (int i = 0, k = 1; i < n && !bad; i++, k = j.t[k].next) {
        char id[72], parent[72];
        if (vj_type(&j, k) != VJ_OBJ) continue;
        vj_getsbuf(&j, k, "id", id, sizeof id);
        vj_getsbuf(&j, k, "parent", parent, sizeof parent);
        if (!cat_id_ok(id) || builtin(id) || system_cat(id)) continue;
        XNode *g = group_of_cat(c, id);
        if (!pass) {
            char *name = vj_gets(&j, k, "name");
            const char *nm = name && name[0] ? name : id;
            if (!g) { g = kdbxw_group_add(kdbxw_top(d), nm, NULL, now); bad = !g || gcat_add(c, g, id); }
            else if (strcmp(xml_text(xml_child(g, "Name")), nm)) bad = kdbxw_child_set(g, "Name", nm) || kdbxw_time_set(g, "LastModificationTime", now);
            VjB b;
            vb_init(&b);
            vb_open(&b, '{');
            vb_ks(&b, "id", id);
            for (int q = 0, m = k + 1; q < j.t[k].count; q++, m = j.t[m + 1].next) {
                char key[40];
                vj_strbuf(&j, m, key, sizeof key);
                if (!strcmp(key, "id") || !strcmp(key, "name") || !strcmp(key, "parent")) continue;
                int val = m + 1, str = j.t[val].type == VJ_STR;
                vb_key(&b, key);
                vb_rawn(&b, j.s + j.t[val].start - str, j.t[val].end - j.t[val].start + (size_t)(2 * str));
            }
            vb_close(&b, '}');
            bad = bad || b.oom || (!seq(kdbxw_custom(g, CATEGORY), b.p) && kdbxw_custom_set(g, CATEGORY, b.p));
            vb_free(&b);
            sm_free(name);
        } else {
            XNode *p = parent[0] && strcmp(parent, id) ? (group_of_cat(c, parent) ? group_of_cat(c, parent) : builtin(parent) ? cat_group(d, c, parent, now) : NULL) : NULL;
            if (!p) p = kdbxw_top(d);
            if (g && g->parent != p) kdbxw_move(g, pass == 1 ? kdbxw_top(d) : p, now);     /* into itself (a loop in the list): stays where it is */
        }
    }
    /* the ones taken away: only when nothing is left in them */
    for (int i = 0, k = 1; have_o && vj_type(&o, 0) == VJ_ARR && i < o.t[0].count && !bad; i++, k = o.t[k].next) {
        char id[72], other[72];
        int still = 0;
        vj_getsbuf(&o, k, "id", id, sizeof id);
        for (int q = 0, m = 1; q < n; q++, m = j.t[m].next) { vj_getsbuf(&j, m, "id", other, sizeof other); still |= !strcmp(other, id); }
        XNode *g = still ? NULL : group_of_cat(c, id);
        int full = 0;
        for (int q = 0; g && q < g->nkids; q++) full |= is(g->kids[q], "Entry") || is(g->kids[q], "Group");
        if (g && !full) {
            for (int q = 0; q < c->n; q++) if (c->v[q].g == g) { c->v[q] = c->v[--c->n]; break; }
            bad = idx_delete(x, d, g, now);
        }
    }
    if (have_o) vj_free(&o);
    vj_free(&j);
    return bad ? -1 : 0;
}

static int entry_ptr_cmp(const void *a, const void *b) { return strcmp((*(VEntry *const *)a)->id, (*(VEntry *const *)b)->id); }

static int kmap_store_all(KdbxDoc *d, const VModel *m, int64_t now) {
    VModel was;
    Idx x;
    GCats c;
    unsigned f = sm_failures();
    if (load_all(&was, d, &x, &c)) return -1;
    int bad = f != sm_failures() || write_cats(d, &x, &c, was.cats, m->cats, now);
    if (!bad && !seq(was.meta, m->meta)) bad = kdbxw_custom_set(kdbxw_meta(d), SETTINGS, m->meta);
    if (!bad && !seq(was.tags, m->tags)) bad = kdbxw_custom_set(kdbxw_meta(d), TAGS, m->tags);
    VEntry **sorted = sm_alloc(sizeof *sorted * (size_t)(was.n + 1)), **now_s = sm_alloc(sizeof *now_s * (size_t)(m->n + 1));
    if (!sorted || !now_s) bad = 1;
    int nn = 0;
    if (!bad) {
        if (was.n) memcpy(sorted, was.e, sizeof *sorted * (size_t)was.n);
        if (was.n > 1) qsort(sorted, (size_t)was.n, sizeof *sorted, entry_ptr_cmp);
        for (int i = 0; i < m->n; i++) if (!m->e[i]->mailkey && !m->e[i]->sealed) now_s[nn++] = m->e[i];
        if (nn > 1) qsort(now_s, (size_t)nn, sizeof *now_s, entry_ptr_cmp);
    }
    char bin_name[120];
    kept_name(d, "c", "trash", bin_name, sizeof bin_name);
    for (int i = 0; i < m->n && !bad; i++) {
        const VEntry *e = m->e[i];
        uint8_t u[16];
        if (e->mailkey || e->sealed) continue;
        if (unhex(e->id, u)) { bad = 1; break; }
        VEntry *key = (VEntry *)e, **wp = was.n ? bsearch(&key, sorted, (size_t)was.n, sizeof *sorted, entry_ptr_cmp) : NULL;
        const VEntry *w = wp ? *wp : NULL;
        XNode *en = w ? idx_get(&x, u, "Entry") : NULL;
        const char *cat = system_cat(e->cat) ? "general" : e->cat;
        if (w && same_fields(w, e) && same_tags(w, e) && same_atts(w, e) && seq(w->notes, e->notes) && !strcmp(w->cat, cat) && w->arch == e->arch &&
            w->rotate == e->rotate && w->trash == e->trash && seq(w->x, e->x) && w->modified == e->modified && w->pwch == e->pwch) continue;
        if (!en) {
            XNode *g = cat_group(d, &c, cat, now);
            bad = !g || !(en = kdbxw_entry_add(g, u, e->created));
            w = NULL;
        }
        bad = bad || write_entry(d, en, w, e);
        /* its place: the bin, or its category's group */
        int in_bin = w && w->trash;
        if (!bad && w && strcmp(w->cat, cat) && !e->trash) { XNode *g = cat_group(d, &c, cat, now); bad = !g || kdbxw_move(en, g, now); in_bin = 0; }
        else if (!bad && in_bin && !e->trash) { XNode *g = cat_group(d, &c, cat, now); bad = !g || kdbxw_move(en, g, now); }
        if (!bad && e->trash && !in_bin) bad = kdbxw_recycle(d, en, bin_name[0] ? bin_name : "Recycle Bin", e->trash);
    }
    /* deleted for good */
    for (int i = 0; i < was.n && !bad; i++) {
        uint8_t u[16];
        if (nn && bsearch(&was.e[i], now_s, (size_t)nn, sizeof *now_s, entry_ptr_cmp)) continue;
        XNode *en = unhex(was.e[i]->id, u) ? NULL : idx_get(&x, u, "Entry");
        if (en) bad = idx_delete(&x, d, en, now);
    }
    sm_free(sorted);
    sm_free(now_s);
    sm_free(x.v);
    sm_free(c.v);
    vm_free(&was);
    return bad ? -1 : 0;
}
int kmap_store(KdbxDoc *d, const VModel *m, int64_t now) { unsigned f = sm_failures(); return kmap_store_all(d, m, now) || f != sm_failures() ? -1 : 0; }

/* ---- what the file couldn't hold as it is ---- */

static int clean_name(char *s) {                            /* control characters and broken UTF-8 → '_' */
    int n = 0;
    for (unsigned char *p = (unsigned char *)s; *p;) {
        int l = *p < 0x80 ? 1 : *p >= 0xc2 && *p < 0xe0 ? 2 : *p >= 0xe0 && *p < 0xf0 ? 3 : *p >= 0xf0 && *p < 0xf5 ? 4 : 0, bad = !l || *p < 0x20 || *p == 0x7f;
        for (int i = 1; i < l && !bad; i++) bad = (p[i] & 0xc0) != 0x80;
        if (!bad && l == 3) { unsigned cp = (unsigned)(p[0] & 15) << 12 | (unsigned)(p[1] & 63) << 6 | (p[2] & 63u); bad = cp < 0x800 || (cp >= 0xd800 && cp < 0xe000) || cp >= 0xfffe; }
        if (!bad && l == 4) { unsigned cp = (unsigned)(p[0] & 7) << 18 | (unsigned)(p[1] & 63) << 12; bad = cp < 0x10000 || cp > 0x10ffff; }
        if (bad) { *p++ = '_'; n++; } else p += l;
    }
    return n;
}

static int fit_atts(VEntry *e) {
    int n = 0;
    for (int i = 0; i < e->natt; i++) {
        n += clean_name(e->att[i].name) + (!e->att[i].name[0]);
        if (!e->att[i].name[0]) { sm_free(e->att[i].name); if (!(e->att[i].name = sm_strdup("file"))) return -1; }
        for (int k = 0, q = 2; k < i; k++) if (!strcmp(e->att[k].name, e->att[i].name)) {
            char *old = e->att[i].name, *dot = strrchr(old, '.');
            size_t l = strlen(old) + 16, stem = dot && dot != old ? (size_t)(dot - old) : strlen(old);
            char *nn = sm_alloc(l);
            if (!nn) return -1;
            /* "scan.png", "scan (2).png": cut the number of the try before */
            if (q > 2) while (stem && old[stem - 1] != '(') stem--;
            if (q > 2) stem -= 2;
            snprintf(nn, l, "%.*s (%d)%s", (int)stem, old, q++, dot && dot != old ? dot : "");
            sm_free(old);
            e->att[i].name = nn;
            n++;
            k = -1;
        }
    }
    return n;
}

static int kmap_fit_all(VModel *m) {
    int n = 0;
    Vj j;
    VjB b;
    char (*ids)[72] = NULL;
    int nid = 0, cnt = 0;
    if (m->cats && !vj_parse(&j, m->cats, strlen(m->cats))) {
        cnt = vj_type(&j, 0) == VJ_ARR ? j.t[0].count : 0;
        if (!(ids = sm_alloc(sizeof *ids * (size_t)(cnt + 1)))) { vj_free(&j); return -1; }
        for (int i = 0, k = 1; i < cnt; i++, k = j.t[k].next) {
            char id[72] = "";
            int dup = vj_type(&j, k) != VJ_OBJ;
            if (!dup) vj_getsbuf(&j, k, "id", id, sizeof id);
            for (int q = 0; q < nid; q++) dup |= !strcmp(ids[q], id);
            if (!dup && cat_id_ok(id) && !builtin(id) && !system_cat(id)) strcpy(ids[nid++], id);
        }
        vb_init(&b);
        vb_open(&b, '[');
        int done = 0, changed = nid != cnt;
        for (int i = 0, k = 1; i < cnt; i++, k = j.t[k].next) {
            char id[72] = "", parent[72] = "";
            if (vj_type(&j, k) != VJ_OBJ) continue;
            vj_getsbuf(&j, k, "id", id, sizeof id);
            if (done >= nid || strcmp(ids[done], id)) continue;
            done++;
            vj_getsbuf(&j, k, "parent", parent, sizeof parent);
            int pok = parent[0] && builtin(parent);
            for (int q = 0; q < nid; q++) pok |= !strcmp(ids[q], parent);
            if (pok) {                                       /* and it isn't its own ancestor */
                char up[72];
                strcpy(up, parent);
                for (int step = 0; up[0] && pok; step++) {
                    if (!strcmp(up, id) || step > 100) pok = 0;
                    char nx[72] = "";
                    for (int q = 0, u = 1; q < cnt; q++, u = j.t[u].next) { char o[72]; if (vj_type(&j, u) != VJ_OBJ) continue; vj_getsbuf(&j, u, "id", o, sizeof o); if (!strcmp(o, up)) { vj_getsbuf(&j, u, "parent", nx, sizeof nx); break; } }
                    strcpy(up, nx);
                }
            }
            char *name = vj_gets(&j, k, "name");
            if (name && clean_name(name)) changed = 1;
            vb_sep(&b);
            vb_open(&b, '{');
            vb_ks(&b, "id", id);
            vb_ks(&b, "name", name && name[0] ? name : id);
            if (!name || !name[0]) changed = 1;
            sm_free(name);
            int more = 0;
            for (int q = 0, u = k + 1; q < j.t[k].count; q++, u = j.t[u + 1].next) {
                char key[40];
                vj_strbuf(&j, u, key, sizeof key);
                if (!strcmp(key, "id") || !strcmp(key, "name") || !strcmp(key, "parent")) continue;
                int val = u + 1, str = j.t[val].type == VJ_STR;
                vb_key(&b, key);
                vb_rawn(&b, j.s + j.t[val].start - str, j.t[val].end - j.t[val].start + (size_t)(2 * str));
                more = 1;
            }
            if (!more) { vb_ks(&b, "icon", "folder"); vb_ks(&b, "color", "#8e8e93"); vb_ks(&b, "template", "general"); changed = 1; }
            if (pok) vb_ks(&b, "parent", parent); else if (vj_get(&j, k, "parent") >= 0) changed = 1;
            vb_close(&b, '}');
        }
        vb_close(&b, ']');
        vj_free(&j);
        if (b.oom) { vb_free(&b); sm_free(ids); return -1; }
        if (changed) { sm_free(m->cats); m->cats = b.p; n++; } else vb_free(&b);
    }
    for (int i = 0; i < m->n; i++) {
        VEntry *e = m->e[i];
        if (e->mailkey || e->sealed) continue;
        int known = builtin(e->cat), a = fit_atts(e);
        for (int q = 0; q < nid && !known; q++) known = !strcmp(ids[q], e->cat);
        if (a < 0) { sm_free(ids); return -1; }
        n += a;
        if (!known) { sm_free(e->cat); if (!(e->cat = sm_strdup("general"))) { sm_free(ids); return -1; } n++; }
        if (e->created < 0) { e->created = 0; n++; }
        if (e->modified < 0) { e->modified = 0; n++; }
        if (e->ntags > 128) e->ntags = 128;
    }
    sm_free(ids);
    return n;
}
int kmap_fit(VModel *m) { unsigned f = sm_failures(); int n = kmap_fit_all(m); return f != sm_failures() ? -1 : n; }

/* ---- the same, whatever it is kept in ---- */

static int say(char *w, size_t n, const char *s) { if (w && n) snprintf(w, n, "%s", s && s[0] ? s : "?"); return 0; }

static int same_value(const VField *a, const VField *b) {
    if (seq(a->v, b->v)) return 1;
    if (!a->t || strcmp(a->t, "totp")) return 0;
    Totp x, y;
    if (totp_parse(a->v, &x) || totp_parse(b->v, &y)) return 0;
    int r = x.keylen == y.keylen && !memcmp(x.key, y.key, x.keylen) && x.algo == y.algo && x.digits == y.digits && x.period == y.period &&
            x.hotp == y.hotp && x.counter == y.counter;
    totp_wipe(&x);
    totp_wipe(&y);
    return r;
}

/* two JSON values, whatever the order of the members */
static int same_json(const Vj *a, int i, const Vj *b, int k) {
    if (vj_type(a, i) != vj_type(b, k)) return 0;
    if (vj_type(a, i) == VJ_OBJ || vj_type(a, i) == VJ_ARR) {
        if (a->t[i].count != b->t[k].count) return 0;
        for (int q = 0, m = i + 1, o = k + 1; q < a->t[i].count; q++) {
            if (vj_type(a, i) == VJ_ARR) { if (!same_json(a, m, b, o)) return 0; m = a->t[m].next; o = b->t[o].next; continue; }
            char *key = vj_str(a, m);
            int v = key ? vj_get(b, k, key) : -1;
            sm_free(key);
            if (v < 0 || !same_json(a, m + 1, b, v)) return 0;
            m = a->t[m + 1].next;
        }
        return 1;
    }
    if (vj_type(a, i) == VJ_STR) { char *x = vj_str(a, i), *y = vj_str(b, k); int r = x && y && !strcmp(x, y); sm_free(x); sm_free(y); return r; }
    size_t la = a->t[i].end - a->t[i].start, lb = b->t[k].end - b->t[k].start;
    return (la == lb && !memcmp(a->s + a->t[i].start, b->s + b->t[k].start, la)) || (vj_num(a, i, 1e300) == vj_num(b, k, -1e300));
}

static int same_text(const char *a, const char *b, const char *def, int set_by_id) {
    Vj x, y;
    a = a ? a : def;
    b = b ? b : def;
    if (vj_parse(&x, a, strlen(a))) return seq(a, b);
    if (vj_parse(&y, b, strlen(b))) { vj_free(&x); return 0; }
    int r;
    if (!set_by_id) r = same_json(&x, 0, &y, 0);
    else {                                                   /* the categories: each by its id, in any order */
        r = x.t[0].count == y.t[0].count;
        for (int i = 0, k = 1; r && i < x.t[0].count; i++, k = x.t[k].next) {
            char id[72], o[72];
            int hit = 0;
            vj_getsbuf(&x, k, "id", id, sizeof id);
            for (int q = 0, m = 1; q < y.t[0].count && !hit; q++, m = y.t[m].next) { vj_getsbuf(&y, m, "id", o, sizeof o); if (!strcmp(id, o)) hit = same_json(&x, k, &y, m); }
            r = hit;
        }
    }
    vj_free(&x);
    vj_free(&y);
    return r;
}

static int same_history(const char *a, const char *b) {
    Vj x, y;
    if (!a) a = "[]";
    if (!b) b = "[]";
    if (!strcmp(a, b)) return 1;
    if (vj_parse(&x, a, strlen(a))) return 0;
    if (vj_parse(&y, b, strlen(b))) { vj_free(&x); return 0; }
    int r = vj_type(&x, 0) == VJ_ARR && vj_type(&y, 0) == VJ_ARR && x.t[0].count == y.t[0].count;
    for (int i = 0, k = 1, m = 1; r && i < x.t[0].count; i++, k = x.t[k].next, m = y.t[m].next) {
        int fa = vj_get(&x, k, "f"), fb = vj_get(&y, m, "f");
        r = vj_getn(&x, k, "t", 0) == vj_getn(&y, m, "t", 0) && same_json(&x, vj_get(&x, k, "title"), &y, vj_get(&y, m, "title")) &&
            vj_type(&x, fa) == VJ_ARR && vj_type(&y, fb) == VJ_ARR && x.t[fa].count == y.t[fb].count;
        for (int q = 0, u = fa + 1, w = fb + 1; r && q < x.t[fa].count; q++, u = x.t[u].next, w = y.t[w].next) {
            VField p = { vj_gets(&x, u, "k"), vj_gets(&x, u, "t"), vj_gets(&x, u, "l"), vj_gets(&x, u, "v") };
            VField s = { vj_gets(&y, w, "k"), vj_gets(&y, w, "t"), vj_gets(&y, w, "l"), vj_gets(&y, w, "v") };
            if (!p.v) p.v = sm_strdup("");
            if (!s.v) s.v = sm_strdup("");
            r = seq(p.k, s.k) && seq(p.t, s.t) && seq(p.l, s.l) && same_value(&p, &s);
            sm_free(p.k); sm_free(p.t); sm_free(p.l); sm_free(p.v);
            sm_free(s.k); sm_free(s.t); sm_free(s.l); sm_free(s.v);
        }
    }
    vj_free(&x);
    vj_free(&y);
    return r;
}

int kmap_same(const VModel *a, KmapGet ga, void *ca, const VModel *b, KmapGet gb, void *cb, char *where, size_t n) {
    int na = 0, nb = 0;
    if (where && n) where[0] = 0;
    for (int i = 0; i < a->n; i++) na += !a->e[i]->mailkey && !a->e[i]->sealed;
    for (int i = 0; i < b->n; i++) nb += !b->e[i]->mailkey && !b->e[i]->sealed;
    if (na != nb) return say(where, n, "count");
    if (!same_text(a->cats, b->cats, "[]", 1)) return say(where, n, "categories");
    if (!same_text(a->tags, b->tags, "[]", 0)) return say(where, n, "tags");
    if (!same_text(a->meta, b->meta, "{}", 0)) return say(where, n, "settings");
    VEntry **s = sm_alloc(sizeof *s * (size_t)(b->n + 1));
    if (!s) return say(where, n, "memory");
    if (b->n) memcpy(s, b->e, sizeof *s * (size_t)b->n);
    if (b->n > 1) qsort(s, (size_t)b->n, sizeof *s, entry_ptr_cmp);
    int r = 1;
    for (int i = 0; i < a->n && r; i++) {
        VEntry *p = a->e[i], **hit = b->n ? bsearch(&p, s, (size_t)b->n, sizeof *s, entry_ptr_cmp) : NULL, *q = hit ? *hit : NULL;
        if (p->mailkey || p->sealed) continue;
        r = q && seq(p->title, q->title) && seq(p->notes, q->notes) && seq(p->cat, q->cat) && p->fav == q->fav && p->arch == q->arch && p->rotate == q->rotate &&
            p->trash == q->trash && p->created == q->created && p->modified == q->modified && p->pwch == q->pwch && p->nf == q->nf && p->ntags == q->ntags &&
            p->natt == q->natt && same_text(p->x, q->x, "{}", 0) && same_history(p->hist, q->hist);
        for (int k = 0; r && k < p->nf; k++) r = seq(p->f[k].k, q->f[k].k) && seq(p->f[k].t, q->f[k].t) && seq(p->f[k].l, q->f[k].l) && same_value(&p->f[k], &q->f[k]);
        for (int k = 0; r && k < p->ntags; k++) r = !strcmp(p->tags[k], q->tags[k]);
        for (int k = 0; r && k < p->natt; k++) {
            size_t la = 0, lb = 0;
            void *da = NULL, *db = NULL;
            const uint8_t *x = ga(ca, &p->att[k], &la, &da), *y = gb(cb, &q->att[k], &lb, &db);
            r = x && y && la == lb && !memcmp(x, y, la) && seq(p->att[k].name, q->att[k].name) && seq(p->att[k].mime, q->att[k].mime);
            sm_free(da);
            sm_free(db);
        }
        if (!r) say(where, n, p->title);
    }
    sm_free(s);
    return r;
}

/* ---- merging ---- */

typedef struct { crypto_blake2b_ctx c; } Hash;
static void hs(Hash *h, const char *s) { crypto_blake2b_update(&h->c, (const uint8_t *)s, strlen(s) + 1); }
static void hb(Hash *h, const void *p, size_t n) { uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = (uint8_t)((uint64_t)n >> (8 * i)); crypto_blake2b_update(&h->c, l, 8); if (n) crypto_blake2b_update(&h->c, p, n); }
/* parts that may come in any order are hashed one by one and added up */
typedef struct { uint64_t v[2]; } Sum;
static void sum_add(Sum *s, Hash *h) {
    uint8_t o[16];
    uint64_t v[2];
    crypto_blake2b_final(&h->c, o);
    memcpy(v, o, 16);
    s->v[0] += v[0];
    s->v[1] += v[1];
}

static void node_hash_at(const KdbxDoc *d, const XNode *n, int where, uint8_t out[16]) {
    static const char *const kept[] = { "Name", "Notes", "IconID", "CustomIconUUID", "ForegroundColor", "BackgroundColor", "OverrideURL", "QualityCheck", NULL };
    Sum s = { { 0, 0 } };
    Hash h;
    uint8_t p[16];
    int group = is(n, "Group");
#define START(tag) do { crypto_blake2b_init(&h.c, 16); hs(&h, tag); } while (0)
    for (int i = 0; i < n->nkids; i++) {
        const XNode *k = n->kids[i];
        const char *key = xml_text(xml_child(k, "Key"));
        const XNode *v = xml_child(k, "Value");
        if (is(k, "String")) { if (v && v->tlen) { START("S"); hs(&h, key); hb(&h, v->text, v->tlen); sum_add(&s, &h); } }
        else if (is(k, "Binary")) { int b = kdbxw_bin_of(d, k); START("B"); hs(&h, key); if (b >= 0) hb(&h, d->bins[b].data, d->bins[b].len); sum_add(&s, &h); }
        else if (is(k, "CustomData")) for (int q = 0; q < k->nkids; q++) {
            const char *ck = xml_text(xml_child(k->kids[q], "Key"));
            if (!strcmp(ck, "_LAST_MODIFIED")) continue;     /* another program's date of the change */
            START("C"); hs(&h, ck); hs(&h, xml_text(xml_child(k->kids[q], "Value"))); sum_add(&s, &h);
        }
        else if (is(k, "Tags")) {
            int nt;
            char **tv = split_tags(xml_text(k), &nt);
            for (int q = 0; q < nt; q++) {
                int again = 0;
                for (int w = 0; w < q; w++) again |= !strcmp(tv[w], tv[q]);
                if (!again) { START("T"); hs(&h, tv[q]); sum_add(&s, &h); }
            }
            free_strs(tv, nt);
        }
        else if (is(k, "Times")) {
            if (is_true(xml_text(xml_child(k, "Expires")))) { START("E"); hs(&h, xml_text(xml_child(k, "ExpiryTime"))); sum_add(&s, &h); }
        } else for (int q = 0; kept[q]; q++) if (is(k, kept[q]) && k->tlen && !(is(k, "IconID") && group) && !(is(k, "QualityCheck") && is_true(k->text)) &&
                                                 strcmp(k->text, "AAAAAAAAAAAAAAAAAAAAAA==")) { START("N"); hs(&h, k->name); hs(&h, k->text); sum_add(&s, &h); }
    }
    START("P");
    if (where && n->parent && !kdbxw_uuid(n->parent, p)) hb(&h, p, 16);
    sum_add(&s, &h);
#undef START
    memcpy(out, s.v, 16);
}
static void node_hash(const KdbxDoc *d, const XNode *n, uint8_t out[16]) { node_hash_at(d, n, 1, out); }

/* by id, and an entry before a group with the same one */
static int snap_cmp(const void *a, const void *b) {
    const KSnapItem *x = a, *y = b;
    int r = memcmp(x->id, y->id, 16);
    return r ? r : x->group - y->group;
}

static int ksnap_take_all(KSnap *s, const KdbxDoc *d) {
    Idx x;
    memset(s, 0, sizeof *s);
    if (idx_make(&x, d)) return -1;
    if (!(s->v = sm_alloc(sizeof *s->v * (size_t)(x.n + 1)))) { sm_free(x.v); return -1; }
    for (int i = 0; i < x.n; i++) {
        const char *kind = is(x.v[i].n, "Group") ? "Group" : "Entry";
        if (idx_get(&x, x.v[i].id, kind) != x.v[i].n) continue;     /* an id used twice: the first one, as everywhere here */
        KSnapItem *v = &s->v[s->n++];
        memcpy(v->id, x.v[i].id, 16);
        v->group = kind[0] == 'G';
        node_hash(d, x.v[i].n, v->h);
    }
    sm_free(x.v);
    if (s->n > 1) qsort(s->v, (size_t)s->n, sizeof *s->v, snap_cmp);
    return 0;
}
int ksnap_take(KSnap *s, const KdbxDoc *d) {
    unsigned f = sm_failures();
    if (ksnap_take_all(s, d)) return -1;
    if (f == sm_failures()) return 0;
    ksnap_free(s);
    return -1;
}
void ksnap_free(KSnap *s) { sm_free(s->v); memset(s, 0, sizeof *s); }

char *ksnap_text(const KSnap *s) {
    uint8_t *b = sm_alloc((size_t)s->n * 33 + 1);
    if (!b) return NULL;
    for (int i = 0; i < s->n; i++) { memcpy(b + 33 * i, s->v[i].id, 16); memcpy(b + 33 * i + 16, s->v[i].h, 16); b[33 * i + 32] = (uint8_t)s->v[i].group; }
    char *t = b64_encode(b, (size_t)s->n * 33);
    sm_free(b);
    return t;
}
int ksnap_parse(KSnap *s, const char *text) {
    size_t n = 0;
    memset(s, 0, sizeof *s);
    uint8_t *b = text ? b64_decode(text, strlen(text), &n) : NULL;
    if (!b || n % 33) { sm_free(b); return -1; }
    if (!(s->v = sm_alloc(sizeof *s->v * (n / 33 + 1)))) { sm_free(b); return -1; }
    s->n = (int)(n / 33);
    for (int i = 0; i < s->n; i++) { memcpy(s->v[i].id, b + 33 * i, 16); memcpy(s->v[i].h, b + 33 * i + 16, 16); s->v[i].group = b[33 * i + 32] != 0; }
    sm_free(b);
    if (s->n > 1) qsort(s->v, (size_t)s->n, sizeof *s->v, snap_cmp);
    for (int i = 1; i < s->n; i++) if (!snap_cmp(&s->v[i - 1], &s->v[i])) { ksnap_free(s); return -1; }     /* not one of ours */
    return 0;
}

static const KSnapItem *snap_get(const KSnap *s, const uint8_t id[16], int group) {
    KSnapItem k = { .group = group };
    memcpy(k.id, id, 16);
    return s && s->n ? bsearch(&k, s->v, (size_t)s->n, sizeof *s->v, snap_cmp) : NULL;
}

static int conflict(KMerge *o, const uint8_t id[16], int kind, int mine) {
    KConflict *v = sm_realloc(o->v, sizeof *v * (size_t)(o->n + 1));
    if (!v) return -1;
    o->v = v;
    memcpy(v[o->n].id, id, 16);
    v[o->n].kind = kind;
    v[o->n++].mine = mine;
    return 0;
}
void kmerge_free(KMerge *m) { sm_free(m->v); memset(m, 0, sizeof *m); }

/* the group in t with the id of g (one of ours), made with its parents if theirs hasn't got it */
static XNode *same_group(KdbxDoc *t, Idx *x, const XNode *g, int64_t now, int deep) {
    uint8_t u[16];
    if (!g || !is(g, "Group") || deep > 220) return kdbxw_top(t);
    if (!is(g->parent, "Group")) return kdbxw_top(t);        /* the root group, whatever its id */
    if (kdbxw_uuid(g, u)) return kdbxw_top(t);
    XNode *h = idx_get(x, u, "Group");
    if (h) return h;
    XNode *p = same_group(t, x, g->parent, now, deep + 1);
    if (!p || !(h = kdbxw_group_add(p, xml_text(xml_child(g, "Name")), u, now))) return NULL;
    const char *cat = kdbxw_custom(g, CATEGORY);
    if (cat && kdbxw_custom_set(h, CATEGORY, cat)) return NULL;
    const char *icon = xml_text(xml_child(g, "IconID"));
    if (icon[0] && kdbxw_child_set(h, "IconID", icon)) return NULL;
    IdxItem *v = x->n == x->cap ? sm_realloc(x->v, sizeof *v * (size_t)(x->cap ? 2 * x->cap : 64)) : x->v;
    if (!v) return NULL;
    if (x->n == x->cap) x->cap = x->cap ? 2 * x->cap : 64;
    x->v = v;
    int at = x->n;
    while (at > 0 && memcmp(v[at - 1].id, u, 16) > 0) { v[at] = v[at - 1]; at--; }
    memcpy(v[at].id, u, 16);
    v[at].n = h;
    x->n++;
    return h;
}

static void forget_deleted(KdbxDoc *d, const uint8_t id[16]) {
    XNode *l = xml_child(xml_child(d->root, "Root"), "DeletedObjects");
    for (int i = l ? l->nkids - 1 : -1; i >= 0; i--) { uint8_t u[16]; if (!kdbxw_uuid(l->kids[i], u) && !memcmp(u, id, 16)) kdbxw_drop(l->kids[i]); }
}

/* n's own version (without its past) as one more in the history of en */
static int into_history(KdbxDoc *d, XNode *en, const KdbxDoc *src, const XNode *n) {
    XNode *h = xml_child(en, "History");
    if (!h && !(h = kdbxw_history_add(en, 0))) return -1;
    if (h->name && is(h, "Entry")) { XNode *blank = h; h = blank->parent; kdbxw_drop(blank); }
    XNode *c = kdbxw_copy_into(d, h, src, n);
    if (!c) return -1;
    kdbxw_drop(xml_child(c, "History"));
    return 0;
}

/* The past of en (in d) gets every version that is only in the past of n (in src), oldest first. */
static int join_history(KdbxDoc *d, XNode *en, const KdbxDoc *src, const XNode *n) {
    const XNode *from = xml_child(n, "History");
    XNode *h = xml_child(en, "History");
    uint8_t a[16], b[16];
    if (!from || !from->nkids) return 0;
    if (!h) {
        XNode *blank = kdbxw_history_add(en, 0);
        if (!blank) return -1;
        h = blank->parent;
        kdbxw_drop(blank);
    }
    for (int i = 0; i < from->nkids; i++) {
        const XNode *v = from->kids[i];
        if (!is(v, "Entry")) continue;
        int64_t t = kdbxw_time(v, "LastModificationTime");
        int have = 0, at = 0;
        node_hash(src, v, a);
        for (int k = 0; k < h->nkids && !have; k++) {
            node_hash(d, h->kids[k], b);
            have = !memcmp(a, b, 16);
            if (kdbxw_time(h->kids[k], "LastModificationTime") <= t) at = k + 1;
        }
        if (have) continue;
        XNode *c = kdbxw_copy_into(d, h, src, v);            /* it goes last, and from there to its place in time */
        if (!c) return -1;
        memmove(h->kids + at + 1, h->kids + at, sizeof *h->kids * (size_t)(h->nkids - 1 - at));
        h->kids[at] = c;
    }
    return 0;
}

static int in_deleted(const KdbxDoc *d, const uint8_t id[16]) {
    const XNode *l = xml_child(xml_child(d->root, "Root"), "DeletedObjects");
    for (int i = 0; l && i < l->nkids; i++) { uint8_t u[16]; if (!kdbxw_uuid(l->kids[i], u) && !memcmp(u, id, 16)) return 1; }
    return 0;
}

/* Another program read the file before our last save and wrote it after: its version has none of what we saved, and nobody
 * decided that. It shows: an entry that is gone and isn't among the deleted ones (every program that deletes for good
 * writes that down), or one that is older than the version both had. lost: one of those, for an entry of ours that is as the
 * file had it. */
static int lost_write(const KdbxDoc *t, const XNode *m, const uint8_t ht[16], const XNode *e, const uint8_t h[16], const uint8_t id[16]) {
    if (!m) return !in_deleted(t, id);
    return memcmp(h, ht, 16) && kdbxw_time(m, "LastModificationTime") < kdbxw_time(e, "LastModificationTime");
}

int kmap_stale(const KdbxDoc *t, const KdbxDoc *o, const KSnap *base) {
    Idx xt, xo;
    if (idx_make(&xt, t)) return -1;
    if (idx_make(&xo, o)) { sm_free(xt.v); return -1; }
    int stale = kdbxw_custom(kdbxw_meta(o), "LordOS_MailKeys") && !kdbxw_custom(kdbxw_meta(t), "LordOS_MailKeys");     /* what opens Mail's keys */
    for (int i = 0; base && i < base->n && !stale; i++) {
        if (base->v[i].group) continue;
        XNode *e = idx_get(&xo, base->v[i].id, "Entry"), *m = idx_get(&xt, base->v[i].id, "Entry");
        uint8_t h[16], ht[16] = { 0 };
        if (!e) continue;
        node_hash(o, e, h);
        if (m) node_hash(t, m, ht);
        stale = lost_write(t, m, ht, e, h, base->v[i].id);
    }
    sm_free(xt.v);
    sm_free(xo.v);
    return stale;
}

/* is this version of n (from src) in the past of en already? */
static int in_history(const KdbxDoc *d, const XNode *en, const KdbxDoc *src, const XNode *n) {
    const XNode *h = xml_child(en, "History");
    uint8_t a[16], b[16];
    node_hash_at(src, n, 0, a);                              /* a past version is in no group */
    for (int i = 0; h && i < h->nkids; i++) { node_hash(d, h->kids[i], b); if (!memcmp(a, b, 16)) return 1; }
    return 0;
}

static int kmap_merge_all(KdbxDoc *t, const KdbxDoc *o, const KSnap *base, int64_t now, KMerge *out) {
    Idx xt, xo;
    memset(out, 0, sizeof *out);
    if (idx_make(&xt, t)) return -1;
    if (idx_make(&xo, o)) { sm_free(xt.v); return -1; }
    int bad = 0;
    /* what came from theirs, to tell */
    for (int i = 0; i < xt.n; i++) {
        uint8_t h[16];
        if (!is(xt.v[i].n, "Entry") || idx_get(&xt, xt.v[i].id, "Entry") != xt.v[i].n) continue;
        const KSnapItem *b = snap_get(base, xt.v[i].id, 0);
        node_hash(t, xt.v[i].n, h);
        if (!idx_get(&xo, xt.v[i].id, "Entry")) { if (!b) out->added++; }
        else if (b && memcmp(b->h, h, 16)) out->changed++;
    }
    /* groups of ours that are new, renamed or moved */
    for (int i = 0; i < xo.n && !bad; i++) {
        XNode *g = xo.v[i].n;
        uint8_t h[16], ht[16];
        if (!is(g, "Group") || !is(g->parent, "Group") || idx_get(&xo, xo.v[i].id, "Group") != g) continue;
        const KSnapItem *b = snap_get(base, xo.v[i].id, 1);
        node_hash(o, g, h);
        if (b && !memcmp(b->h, h, 16)) continue;
        XNode *m = idx_get(&xt, xo.v[i].id, "Group");
        if (!m) { if (!b) bad = !same_group(t, &xt, g, now, 0); continue; }    /* one they deleted comes back only with an entry of ours */
        node_hash(t, m, ht);
        if (!memcmp(h, ht, 16)) continue;
        if (base && b && memcmp(b->h, ht, 16) && kdbxw_time(m, "LastModificationTime") > kdbxw_time(g, "LastModificationTime")) continue;
        const char *cat = kdbxw_custom(g, CATEGORY);
        bad = kdbxw_child_set(m, "Name", xml_text(xml_child(g, "Name"))) || (cat && kdbxw_custom_set(m, CATEGORY, cat));
        XNode *p = bad ? NULL : same_group(t, &xt, g->parent, now, 0);
        if (p && m->parent != p) kdbxw_move(m, p, now);
    }
    /* entries of ours that are new or changed */
    for (int i = 0; i < xo.n && !bad; i++) {
        XNode *e = xo.v[i].n;
        uint8_t h[16], ht[16];
        if (!is(e, "Entry") || idx_get(&xo, xo.v[i].id, "Entry") != e) continue;
        const uint8_t *id = xo.v[i].id;
        const KSnapItem *b = snap_get(base, id, 0);
        node_hash(o, e, h);
        XNode *m = idx_get(&xt, id, "Entry"), *g;
        if (m) node_hash(t, m, ht);
        int same = b && !memcmp(b->h, h, 16), lost = b && lost_write(t, m, ht, e, h, id);
        if (same && !lost) continue;
        if (!m) {
            if (!(g = same_group(t, &xt, e->parent, now, 0)) || !kdbxw_copy_into(t, g, o, e)) { bad = 1; break; }
            forget_deleted(t, id);
            if (lost) out->back++;
            else if (b) bad = conflict(out, id, KC_DELETED_THERE, 1);
            continue;
        }
        if (same) {                                          /* ours again, and theirs in its past if it wasn't there */
            if (!(g = same_group(t, &xt, e->parent, now, 0))) { bad = 1; break; }
            XNode *c = kdbxw_copy_into(t, g, o, e);
            if (!c) { bad = 1; break; }
            bad = join_history(t, c, t, m) || (!in_history(t, c, t, m) && into_history(t, c, t, m));
            idx_replace(&xt, m, c);
            out->back++;
            continue;
        }
        if (!memcmp(h, ht, 16)) continue;
        int both = !b || memcmp(b->h, ht, 16);
        int ours = !both || kdbxw_time(e, "LastModificationTime") >= kdbxw_time(m, "LastModificationTime");
        if (ours) {
            if (!(g = same_group(t, &xt, e->parent, now, 0))) { bad = 1; break; }
            XNode *c = kdbxw_copy_into(t, g, o, e);
            if (!c) { bad = 1; break; }
            if (both) bad = join_history(t, c, t, m) || into_history(t, c, t, m);      /* theirs last: it is the other one to choose */
            idx_replace(&xt, m, c);
        } else bad = join_history(t, m, o, e) || into_history(t, m, o, e);
        if (both && !bad) bad = conflict(out, id, KC_BOTH, ours);
    }
    /* what we deleted */
    for (int i = 0; base && i < base->n && !bad; i++) {
        const KSnapItem *b = &base->v[i];
        uint8_t ht[16];
        if (idx_get(&xo, b->id, b->group ? "Group" : "Entry")) {
            if (!b->group && !idx_get(&xt, b->id, "Entry")) {
                uint8_t h[16];
                node_hash(o, idx_get(&xo, b->id, "Entry"), h);
                if (!memcmp(h, b->h, 16) && in_deleted(t, b->id)) out->deleted++;    /* they did */
            }
            continue;
        }
        XNode *m = idx_get(&xt, b->id, b->group ? "Group" : "Entry");
        if (!m) continue;
        if (b->group) {
            int full = 0;
            for (int k = 0; k < m->nkids; k++) full |= is(m->kids[k], "Entry") || is(m->kids[k], "Group");
            if (!full && m != kdbxw_top(t)) bad = idx_delete(&xt, t, m, now);
            continue;
        }
        node_hash(t, m, ht);
        if (memcmp(ht, b->h, 16)) bad = conflict(out, b->id, KC_DELETED_HERE, 0);
        else bad = idx_delete(&xt, t, m, now);
    }
    /* our settings and names of tags: ours when we have them (they have no other owner) */
    static const char *const mine[] = { SETTINGS, TAGS, NAMES, "LordOS_MailKeys", NULL };
    for (int i = 0; mine[i] && !bad; i++) {
        const char *v = kdbxw_custom(kdbxw_meta(o), mine[i]), *w = kdbxw_custom(kdbxw_meta(t), mine[i]);
        if (v && !seq(v, w)) bad = kdbxw_custom_set(kdbxw_meta(t), mine[i], v);
    }
    sm_free(xt.v);
    sm_free(xo.v);
    if (bad) kmerge_free(out);
    return bad ? -1 : 0;
}
int kmap_merge(KdbxDoc *t, const KdbxDoc *o, const KSnap *base, int64_t now, KMerge *out) {
    unsigned f = sm_failures();
    if (kmap_merge_all(t, o, base, now, out)) return -1;
    if (f == sm_failures()) return 0;
    kmerge_free(out);
    return -1;
}

int kmap_swap(KdbxDoc *d, const uint8_t id[16], int64_t now) {
    XNode *e = kdbxw_find(d, "Entry", id), *h = xml_child(e, "History"), *v = NULL;
    for (int i = h ? h->nkids - 1 : -1; i >= 0 && !v; i--) if (is(h->kids[i], "Entry")) v = h->kids[i];
    if (!v) return -1;
    XNode *c = kdbxw_copy_into(d, e->parent, d, v);          /* the version chosen, in the entry's place */
    if (!c) return -1;
    kdbxw_drop(xml_child(c, "History"));
    /* its past: the same, with the one that was current instead of itself */
    XNode *past = kdbxw_copy_into(d, c, d, h);
    if (!past) { kdbxw_drop(c); return -1; }
    kdbxw_drop(past->kids[past->nkids - 1]);
    if (into_history(d, c, d, e) || kdbxw_time_set(c, "LastModificationTime", now)) { kdbxw_drop(c); return -1; }
    kdbxw_drop(e);
    return 0;
}
