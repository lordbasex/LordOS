/* kdbxmap.c — see kdbxmap.h. */
#include "kdbxmap.h"
#include "smem.h"
#include "totp.h"
#include "vcrypto.h"
#include "monocypher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define HIST_MAX 20                     /* versions kept of an entry when the file doesn't say */
#define HIST_SHOW 200                   /* and how many of them the interface is given */
#define FIELDS_SHOWN 4096               /* of an entry; one with more keeps the rest, untouched and not shown */
#define ANAME 1024
#define ITEM "LordOS_Item"
#define CATEGORY "LordOS_Category"
#define SETTINGS "LordOS_Settings"
#define TAGS "LordOS_Tags"
#define NAMES "LordOS_Names"
#define REVS "LordOS_Revs"              /* which saves of LordOS a version of the file has seen */
#define CONFLICTS "LordOS_Conflicts"    /* what the person has to decide */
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
    if (idx_walk(x, kdbxw_top(d))) { sm_free(x->v); memset(x, 0, sizeof *x); return -1; }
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
/* The two older ways of keeping a 2FA code, which take several attributes. Which one is told by these pointers. */
static const char OLD_SEED[] = "TOTP Seed", OLD_TIMEOTP[] = "TimeOtp-Secret-Base32";
static const char *const FAMILY[2][5] = {
    { OLD_SEED, "TOTP Settings", NULL },
    { OLD_TIMEOTP, "TimeOtp-Period", "TimeOtp-Length", "TimeOtp-Algorithm", NULL } };
static const char *const *family_of(const char *way) { return way == OLD_SEED ? FAMILY[0] : way == OLD_TIMEOTP ? FAMILY[1] : NULL; }

/* names that say what a value is: a field that only is called that gets another */
static int of_code(const char *a) { for (int i = 0; i < 2; i++) for (int k = 0; FAMILY[i][k]; k++) if (!strcmp(a, FAMILY[i][k])) return 1; return 0; }
static int reserved(const char *a) {
    for (int i = 0; STD[i]; i++) if (!strcmp(a, STD[i])) return 1;
    if (of_code(a)) return 1;
    return !strncmp(a, "KP2A_URL", 8) || !strncmp(a, "KPEX_", 5);
}

/* a name of the interface's language kept in the file: names.f.holder */
static void kept_name(const KdbxDoc *d, const char *group, const char *key, char *out, size_t n) {
    const char *s = kdbxw_custom(kdbxw_meta(d), NAMES);
    out[0] = 0;
    Vj j;
    if (s && !vj_parse(&j, s, strlen(s))) { vj_getsbuf(&j, vj_get(&j, 0, group), key, out, n); vj_free(&j); }
}

typedef struct { char (*a)[ANAME]; int n; } Attrs;            /* a[i]: the attribute of field i; "" when it has none */

static int taken(const Attrs *t, int upto, const char *name) { for (int i = 0; i < upto; i++) if (!strcmp(t->a[i], name)) return 1; return 0; }

/* what programs keep in "otp" and read there, also what we can't make a code of (Steam's) */
static int otp_form(const char *v) { return !strncasecmp(v, "otpauth://", 10) || !strncmp(v, "key=", 4); }

/* The attribute for each field. It depends on the fields alone, so the same item always gives the same names. */
static int name_fields(const KdbxDoc *d, const VField *f, int nf, Attrs *t) {
    int user = -1, mail = -1, pass = 0, url = 0, more = 0, otp = 0;
    t->n = nf;
    if (!(t->a = sm_alloc(sizeof *t->a * (size_t)(nf ? nf : 1)))) return -1;
    for (int i = nf - 1; i >= 0; i--) { if (!strcmp(f[i].k, "username")) user = i; if (!strcmp(f[i].k, "email")) mail = i; }
    if (user < 0) user = mail;                              /* an address is what a mail account signs in with */
    for (int i = 0; i < nf; i++) {
        char base[ANAME - 40] = "", *out = t->a[i];
        const char *k = f[i].k;
        Totp tp;
        if (i == user) strcpy(out, "UserName");
        else if (!strcmp(k, "password") && !pass++) strcpy(out, "Password");
        else if (!strcmp(k, "url") && !url++) strcpy(out, "URL");
        else if (!strcmp(k, "url")) { if (more) snprintf(out, ANAME, "KP2A_URL_%d", more); else strcpy(out, "KP2A_URL"); more++; }
        else if (!strcmp(f[i].t, "totp") && !otp && f[i].v[0]) {
            int code = !totp_parse(f[i].v, &tp);
            if (code) totp_wipe(&tp);
            if (code || otp_form(f[i].v)) { otp = 1; strcpy(out, "otp"); }
        }
        if (out[0]) continue;
        if (f[i].l && f[i].l[0]) snprintf(base, sizeof base, "%.970s", f[i].l);
        else kept_name(d, "f", k, base, sizeof base);
        if (!base[0]) {                                     /* our own key, made readable */
            snprintf(base, sizeof base, "%.150s", k[0] ? k : "field");
            for (char *p = base; *p; p++) if (*p == '_') *p = ' ';
            if (base[0] >= 'a' && base[0] <= 'z') base[0] = (char)(base[0] - 32);
        }
        for (char *p = base; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
        while (strlen(base) && (base[strlen(base) - 1] & 0xc0) == 0x80 && (strlen(base) == 150 || strlen(base) >= 970)) base[strlen(base) - 1] = 0;   /* cut inside a letter */
        if (reserved(base)) { size_t l = strlen(base); snprintf(base + l, sizeof base - l, " (2)"); }
        snprintf(out, ANAME, "%s", base);
        for (int q = 2; taken(t, i, out); q++) snprintf(out, ANAME, "%s %d", base, q);
    }
    return 0;
}

/* ---- an entry → an item ---- */

static VField *new_field(VEntry *e, const char *k, const char *t, const char *l, const char *v) {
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

typedef struct { XNode *s; const char *key; int used; } Seen;
/* the first String with that name that is no field yet; -1. The format has one of each name, but nothing stops a program */
static int next_of(const Seen *s, int ns, const char *name) { for (int q = 0; q < ns; q++) if (!s[q].used && !strcmp(s[q].key, name)) return q; return -1; }

/* Where each field of an item is in its entry: no two in the same place. a: the attribute's name, our own copy (the entry's goes
 * away with the attribute); "": only in our note, with nothing in it. way: one of the two above, or NULL. s: its String, only until
 * the entry changes. twice: the name it had, when it wasn't the only one with it (own_names). */
typedef struct { char *a, *twice; const char *way; XNode *s; } Src;
typedef struct { Src *v; int n; } Srcs;
static void srcs_free(Srcs *src) { for (int i = 0; i < src->n; i++) { sm_free(src->v[i].a); sm_free(src->v[i].twice); } sm_free(src->v); src->v = NULL; src->n = 0; }

/* the strings of an entry as fields: first the ones LordOS_Item names, in its order, then the rest. src (or NULL): where each is */
static int read_fields(const XNode *en, const Vj *it, VEntry *e, int *passkey, Srcs *src) {
    static const char *const std[3][3] = { { "UserName", "username", "text" }, { "Password", "password", "hidden" }, { "URL", "url", "url" } };
    int ns = 0, bad = 0, given[3] = { 0 };
    for (int i = 0; i < en->nkids; i++) ns += is(en->kids[i], "String");
    Seen *s = sm_alloc(sizeof *s * (size_t)(ns + 1));
    if (src) { src->n = 0; if (!(src->v = sm_alloc(sizeof *src->v * (size_t)(ns + FIELDS_SHOWN + 1)))) { sm_free(s); return -1; } }
    if (!s) return -1;
    ns = 0;
    for (int i = 0; i < en->nkids; i++) if (is(en->kids[i], "String")) { s[ns].s = en->kids[i]; s[ns++].key = xml_text(xml_child(en->kids[i], "Key")); }
#define ADD(k, t, l, val, name, w, node) do { \
        if (src) { Src *o_ = &src->v[src->n++]; o_->way = w; o_->s = node; bad |= !(o_->a = sm_strdup(name)); } \
        bad |= !new_field(e, k, t, l, val); } while (0)
#define MARK(name) do { int q_ = next_of(s, ns, name); if (q_ >= 0) s[q_].used = 1; } while (0)
    MARK("Title");
    MARK("Notes");
    int maxc = 0;
    int arr = it ? vj_get(it, 0, "f") : -1;
    char *ot = kdbxw_str(en, "otp", NULL) ? NULL : old_totp(en);
    const char *seed = kdbxw_str(en, OLD_SEED, NULL), *way = ot ? (seed && seed[0] ? OLD_SEED : OLD_TIMEOTP) : NULL;
    for (const char *const *w = family_of(way); w && *w; w++) MARK(*w);      /* the code's, whatever our note says of one of them */
    if (it && vj_type(it, arr) == VJ_ARR) for (int i = 0, k = arr + 1; i < it->t[arr].count && e->nf < FIELDS_SHOWN; i++, k = it->t[k].next) {
        char key[72], ty[16], at[ANAME], *lab = NULL;
        if (vj_type(it, k) != VJ_OBJ) continue;
        vj_getsbuf(it, k, "w", at, sizeof at);
        if (at[0]) {                                         /* a code kept one of the older ways: here only for its place among the rest */
            if (way && !strcmp(at, way)) { ADD("totp", "totp", NULL, ot, way, way, NULL); way = NULL; }
            continue;
        }
        vj_getsbuf(it, k, "k", key, sizeof key);
        vj_getsbuf(it, k, "t", ty, sizeof ty);
        vj_getsbuf(it, k, "a", at, sizeof at);
        lab = vj_gets(it, k, "l");
        int q = at[0] ? next_of(s, ns, at) : -1, blank = !at[0];
        for (int n = 0; n < 3 && q < 0; n++) if (!strcmp(at, std[n][0]) && !kdbxw_str(en, at, NULL) && !given[n]) blank = given[n] = 1;
        /* one that is gone was deleted by another program; one that is a field already is that one */
        if (key[0] && valid_type(ty) && (q >= 0 || blank)) {
            ADD(key, ty, lab, q >= 0 ? kdbxw_str_value(s[q].s, NULL) : "", at, NULL, q >= 0 ? s[q].s : NULL);
            if (q >= 0) s[q].used = 1;
        }
        if (key[0] == 'c') { int c = atoi(key + 1); if (c > maxc && c < 100000) maxc = c; }
        sm_free(lab);
    }
    for (int n = 0; n < 3; n++) for (int q = 0; q < ns; q++) if (!strcmp(s[q].key, std[n][0])) {      /* the first one, which is what every program shows */
        const char *v = kdbxw_str_value(s[q].s, NULL);
        if (!s[q].used && v[0]) ADD(std[n][1], std[n][2], NULL, v, s[q].key, NULL, s[q].s);
        s[q].used = 1;
        break;
    }
    if (way) ADD("totp", "totp", NULL, ot, way, way, NULL);
    sm_free(ot);
    for (int q = 0; q < ns && !bad && e->nf < FIELDS_SHOWN; q++) {
        if (s[q].used) continue;
        s[q].used = 1;
        const char *a = s[q].key;
        int prot = 0;
        const char *v = kdbxw_str_value(s[q].s, &prot);
        if (!a[0]) continue;
        if (!strncmp(a, "KPEX_", 5)) { *passkey = 1; continue; }     /* a passkey: not a field, and never shown */
        if (!strcmp(a, "otp")) { ADD("totp", "totp", NULL, v, a, NULL, s[q].s); continue; }
        if (!strncmp(a, "KP2A_URL", 8)) { ADD("url", "url", NULL, v, a, NULL, s[q].s); continue; }
        char key[24];
        snprintf(key, sizeof key, "c%d", ++maxc);
        ADD(key, prot ? "hidden" : strchr(v, '\n') ? "multiline" : "text", a, v, a, NULL, s[q].s);
    }
#undef MARK
#undef ADD
    sm_free(s);
    return bad ? -1 : 0;
}

/* Each field's attribute with a name that only it has, so that from here on a name says which one it is: "Key", "Key 2". What a
 * program does with a repeated one is its own business (some don't open the file); this way none of them is lost. */
static XNode *str_node(const XNode *en, const char *name) { for (int i = 0; i < en->nkids; i++) if (is(en->kids[i], "String") && !strcmp(xml_text(xml_child(en->kids[i], "Key")), name)) return en->kids[i]; return NULL; }
static int own_names(XNode *en, Srcs *src) {
    for (int i = 0; i < src->n; i++) {
        Src *o = &src->v[i];
        if (!o->s || str_node(en, o->a) == o->s) { o->s = NULL; continue; }
        size_t len = strlen(o->a) + 24;
        char *c = sm_alloc(len);
        if (!c) return -1;
        int url = !strncmp(o->a, "KP2A_URL", 8), n = url ? 1 : 2;
        do snprintf(c, len, url ? "KP2A_URL_%d" : reserved(o->a) ? "%2$s (%1$d)" : "%2$s %1$d", n++, o->a); while (kdbxw_str(en, c, NULL));
        o->twice = o->a;
        o->a = c;
        if (kdbxw_child_set(o->s, "Key", c)) return -1;
        o->s = NULL;
    }
    return 0;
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

/* an attachment that is shown: it has a name, and contents that are there */
static int att_bin(const KdbxDoc *d, const XNode *b) { return is(b, "Binary") && xml_text(xml_child(b, "Key"))[0] ? kdbxw_bin_of(d, b) : -1; }

static int read_atts(const KdbxDoc *d, const XNode *en, const Vj *it, VEntry *e) {
    for (int i = 0; i < en->nkids; i++) {
        XNode *b = en->kids[i];
        int bin = att_bin(d, b);
        const char *name = xml_text(xml_child(b, "Key"));
        if (bin < 0 || e->natt >= 256) continue;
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

static void put_fields(VjB *b, const VField *f, int nf, int reveal) {
    vb_key(b, "f");
    vb_open(b, '[');
    for (int i = 0; i < nf; i++) {
        vb_sep(b);
        vb_open(b, '{');
        vb_ks(b, "k", f[i].k);
        vb_ks(b, "t", f[i].t);
        if (f[i].l) vb_ks(b, "l", f[i].l);
        if (!reveal && hidden_type(f[i].t)) vb_kb(b, "has", f[i].v[0] != 0); else vb_ks(b, "v", f[i].v);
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

static int same_fields(const VEntry *a, const VEntry *b);
/* what a version shows: its title, its fields and its notes */
static void version_of(const XNode *v, VEntry *t) {
    Vj j, *it = item_of(v, &j);
    int pk = 0;
    memset(t, 0, sizeof *t);
    read_fields(v, it, t, &pk, NULL);
    if (it) vj_free(it);
    t->title = (char *)kdbxw_str(v, "Title", NULL);
    t->notes = (char *)kdbxw_str(v, "Notes", NULL);
}
/* as the vault has always kept them; reveal 0: without what is hidden. The notes only when they are what changed */
static void put_version(VjB *b, const XNode *v, const VEntry *t, int notes, int reveal) {
    vb_open(b, '{');
    vb_kn(b, "t", (double)kdbxw_time(v, "LastModificationTime"));
    vb_ks(b, "title", t->title ? t->title : "");
    put_fields(b, t->f, t->nf, reveal);
    if (notes) vb_ks(b, "notes", t->notes ? t->notes : "");
    vb_close(b, '}');
}

/* its past versions, the newest first. One that only differs in what isn't shown of it (a tag, an attachment) stays in the file */
static char *read_history(const XNode *en) {
    const XNode *h = xml_child(en, "History");
    VEntry a, t;
    VjB b;
    vb_init(&b);
    vb_open(&b, '[');
    int n = 0;
    if (h) version_of(en, &a);
    for (int i = h ? h->nkids - 1 : -1; i >= 0 && n < HIST_SHOW; i--) if (is(h->kids[i], "Entry")) {
        version_of(h->kids[i], &t);
        int notes = !seq(a.notes, t.notes);
        if (notes || !same_fields(&a, &t)) { vb_sep(&b); put_version(&b, h->kids[i], &t, notes, 1); n++; }
        free_fields(&a);
        a = t;
    }
    if (h) free_fields(&a);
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
    int pk = 0, bad = read_fields(en, it, e, &pk, NULL) || read_tags(en, it, e) || read_atts(d, en, it, e);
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
    Totp tp;
    if (strcmp(attr, "otp") || otp_form(f->v) || totp_parse(f->v, &tp)) return sm_strdup(f->v);      /* one emptied, or no code: as it is */
    totp_wipe(&tp);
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

static void item_field(VjB *item, const VField *f, const char *attr) {
    vb_sep(item);
    vb_open(item, '{');
    vb_ks(item, "k", f->k);
    vb_ks(item, "t", f->t);
    if (attr) vb_ks(item, "a", attr);
    if (f->l && f->l[0]) vb_ks(item, "l", f->l);
    vb_close(item, '}');
}

/* the title and fields of an item that is new in the file, and which is which in *item (the "f" of LordOS_Item) */
static int write_fields(KdbxDoc *d, XNode *en, const char *title, const VField *f, int nf, VjB *item) {
    Attrs t = { 0 };
    if (name_fields(d, f, nf, &t)) return -1;
    int bad = kdbxw_str_set(en, "Title", title ? title : "", 0);
    const char *user = NULL;
    for (int i = 0; i < nf; i++) if (!strcmp(t.a[i], "UserName")) user = f[i].v;
    vb_key(item, "f");
    vb_open(item, '[');
    for (int i = 0; i < nf && !bad; i++) {
        int std = !strcmp(t.a[i], "UserName") || !strcmp(t.a[i], "Password") || !strcmp(t.a[i], "URL");
        int put = f[i].v[0] || std;                          /* an empty field of a template is only in LordOS_Item */
        if (put) {
            char *v = file_value(&f[i], t.a[i], title, user);
            bad = !v || kdbxw_str_set(en, t.a[i], v, hidden_type(f[i].t) || !strcmp(t.a[i], "Password"));
            sm_free(v);
        }
        item_field(item, &f[i], put ? t.a[i] : NULL);
    }
    vb_close(item, ']');
    sm_free(t.a);
    return bad ? -1 : 0;
}

/* a value that changed; whether it is protected goes on being what it was (more: it has to be now) */
static int str_change(XNode *en, const char *key, const char *value, int more) {
    int prot = 0;
    const char *was = kdbxw_str(en, key, &prot);
    if (was && !strcmp(was, value) && (prot || !more)) return 0;
    return kdbxw_str_set(en, key, value, prot || more);
}

static int bare_secret(const char *v) { while (*v == ' ' || *v == '\t' || *v == '\n') v++; return strncasecmp(v, "otpauth://", 10) && !strchr(v, '='); }

/* q ("…name=old&…") with that parameter's value changed. NULL: it isn't there, or no memory */
static char *param_change(const char *q, const char *name, const char *value) {
    size_t n = strlen(name);
    for (const char *p = strchr(q, '?') ? strchr(q, '?') + 1 : q; p; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL)
        if (!strncasecmp(p, name, n) && p[n] == '=') {
            const char *end = strchr(p, '&');
            size_t head = (size_t)(p + n + 1 - q), v = strlen(value), tail = end ? strlen(end) : 0;
            char *o = sm_alloc(head + v + tail + 1);
            if (!o) return NULL;
            memcpy(o, q, head);
            memcpy(o + head, value, v);
            if (tail) memcpy(o + head + v, end, tail);
            return o;
        }
    return NULL;
}

/* A new code for an entry whose "otp" had was. Only the secret typed: the rest of what was there (Steam's own codes, how long each
 * lasts, how many digits) stays. The form "key=…&step=…&size=…" stays that form. NULL: nothing special to do, or no memory. */
static char *otp_change(const char *was, const char *value) {
    Totp t;
    char key[256], n[16];
    int kee = !strncmp(was, "key=", 4);
    if (totp_parse(value, &t)) return NULL;
    base32_encode(t.key, t.keylen, key, sizeof key);
    char *o = NULL;
    if (bare_secret(value)) o = param_change(was, kee ? "key" : "secret", key);
    else if (kee && !t.hotp && t.algo == TOTP_SHA1 && !strstr(was, "otpHashMode") && !strstr(was, "type=")) {
        VjB b;
        vb_init(&b);
        vb_raw(&b, "key="); vb_raw(&b, key);
        snprintf(n, sizeof n, "%d", t.period); vb_raw(&b, "&step="); vb_raw(&b, n);
        snprintf(n, sizeof n, "%d", t.digits); vb_raw(&b, "&size="); vb_raw(&b, n);
        o = b.oom ? NULL : sm_strdup(b.p);
        vb_free(&b);
    }
    totp_wipe(&t);
    sm_wipe(key, sizeof key);
    return o;
}

/* A 2FA code changed in an entry that keeps it one of the older ways: written the same way, so the program that made it goes on
 * reading it. was: the code it had. 1: that way has no place for what this code is; -1: no memory. */
static int old_totp_set(XNode *en, const char *way, const char *was, const char *value) {
    Totp t, o;
    char key[256], n[16], set[40];
    if (totp_parse(value, &t)) return 1;
    if (bare_secret(value) && !totp_parse(was, &o)) { t.period = o.period; t.digits = o.digits; t.algo = o.algo; totp_wipe(&o); }
    int seed = way == OLD_SEED, r = 0;
    base32_encode(t.key, t.keylen, key, sizeof key);
    if (t.hotp || (seed && t.algo != TOTP_SHA1)) r = 1;
    else if (seed) {
        snprintf(set, sizeof set, "%d;%d", t.period, t.digits);
        r = str_change(en, OLD_SEED, key, 1) || str_change(en, "TOTP Settings", set, 0) ? -1 : 0;
    } else {
        static const char *const alg[] = { "HMAC-SHA-1", "HMAC-SHA-256", "HMAC-SHA-512" };
        r = str_change(en, OLD_TIMEOTP, key, 1);
        snprintf(n, sizeof n, "%d", t.period);
        if (t.period != 30 || kdbxw_str(en, "TimeOtp-Period", NULL)) r |= str_change(en, "TimeOtp-Period", n, 0);
        snprintf(n, sizeof n, "%d", t.digits);
        if (t.digits != 6 || kdbxw_str(en, "TimeOtp-Length", NULL)) r |= str_change(en, "TimeOtp-Length", n, 0);
        if (t.algo != TOTP_SHA1 || kdbxw_str(en, "TimeOtp-Algorithm", NULL)) r |= str_change(en, "TimeOtp-Algorithm", alg[t.algo], 0);
        r = r ? -1 : 0;
    }
    totp_wipe(&t);
    sm_wipe(key, sizeof key);
    return r;
}

static void src_del(XNode *en, const Src *src) {
    const char *const *w = family_of(src->way);
    if (!w) kdbxw_str_del(en, src->a);
    for (; w && *w; w++) kdbxw_str_del(en, *w);
}

/* A name for a field that has none yet: base, or with a number. Not one that is there: of another field, or of something that isn't
 * shown. fam: what the entry's code takes. */
static char *free_name(const XNode *en, char *const *name, int nf, const char *const *fam, const char *base, int url) {
    char c[ANAME + 24];
    int n = url ? 0 : 2;
    if (url) base = "URL";
    snprintf(c, sizeof c, "%s", base);
    for (;;) {
        int busy = 0;
        const char *there = kdbxw_str(en, c, NULL);
        for (int q = 0; q < nf; q++) busy |= name[q] && !strcmp(name[q], c);
        for (const char *const *w = fam; w && *w; w++) busy |= !strcmp(*w, c);
        if (!busy && (!there || !there[0] || !strcmp(c, "UserName") || !strcmp(c, "Password"))) return sm_strdup(c);
        if (!url) snprintf(c, sizeof c, "%s %d", base, n);
        else if (n) snprintf(c, sizeof c, "KP2A_URL_%d", n);
        else snprintf(c, sizeof c, "KP2A_URL");
        n++;
    }
}

/* The title and fields of an item that was already in the file. Only what the person changed is written: every other attribute
 * keeps its name, its value and whether it is protected, whoever wrote it. */
static int change_fields(KdbxDoc *d, XNode *en, const VEntry *e, VjB *item) {
    VEntry was;
    Srcs src = { 0 };
    Attrs t = { 0 };
    Vj j, *it = item_of(en, &j);
    int pk = 0, nf = e->nf, *from = sm_alloc(sizeof(int) * (size_t)(nf + 1));
    memset(&was, 0, sizeof was);
    int bad = !from || read_fields(en, it, &was, &pk, &src) || own_names(en, &src) || name_fields(d, e->f, nf, &t);
    if (it) vj_free(it);
    char *used = sm_alloc((size_t)was.nf + 1), **name = sm_alloc(sizeof *name * (size_t)(nf + 1));
    bad = bad || !used || !name;
    const VField *f = e->f;
    const char *const *fam = NULL;                           /* what the entry's code takes, when it goes on being kept one of the older ways */
    /* which field of before each one is: the same in everything; else with its key and label; else with its key */
    for (int i = 0; i < nf && !bad; i++) from[i] = -1;
    for (int how = 0; how < 3 && !bad; how++) for (int i = 0; i < nf; i++) for (int q = 0; from[i] < 0 && q < was.nf; q++) {
        const VField *w = &was.f[q];
        if (used[q] || strcmp(w->k, f[i].k) || (how < 2 && !seq(w->l, f[i].l)) || (!how && (!seq(w->v, f[i].v) || !seq(w->t, f[i].t)))) continue;
        from[i] = q;
        used[q] = 1;
    }
    /* gone: the person took it away. One with nothing in it and no name of its own may only not have been sent back (Detail.jsx) */
    for (int q = 0; q < was.nf && !bad; q++) if (!used[q] && src.v[q].a[0] && (was.f[q].v[0] || was.f[q].l)) src_del(en, &src.v[q]);
    /* the names: the one it had, unless it was given another. The user's name and the password are always where every program looks */
    for (int i = 0; i < nf && !bad; i++) {
        Src *o = from[i] >= 0 ? &src.v[from[i]] : NULL;
        const char *s = o ? o->a : "", *std = !strcmp(t.a[i], "UserName") || !strcmp(t.a[i], "Password") ? t.a[i] : NULL;
        int keep = s[0] && seq(was.f[from[i]].l, f[i].l) && (o->way || !(std ? strcmp(s, std) : (!strcmp(s, "UserName") || !strcmp(s, "Password")) && taken(&t, nf, s)));
        if (keep && !(name[i] = sm_strdup(s))) bad = 1;
        if (!keep && s[0]) { src_del(en, o); o->way = NULL; }         /* a code given a name of its own: an attribute like any other */
        if (keep && o->way) fam = family_of(o->way);
    }
    /* one that had the name of another has it back, when that one is gone. (Not the code's: it would be taken for the code) */
    for (int i = 0; i < nf && !bad; i++) {
        const char *w = name[i] ? src.v[from[i]].twice : NULL;
        XNode *one = w && !of_code(w) && !kdbxw_str(en, w, NULL) && (!strcmp(f[i].k, "url") || !strcmp(t.a[i], w) || !taken(&t, nf, w)) ? str_node(en, name[i]) : NULL;
        if (!one) continue;
        sm_free(name[i]);
        bad = !(name[i] = sm_strdup(w)) || kdbxw_child_set(one, "Key", w);
    }
    for (int i = 0; i < nf && !bad; i++) {
        if (!name[i] && !(name[i] = free_name(en, name, nf, fam, t.a[i], !strcmp(f[i].k, "url")))) bad = 1;
    }
    bad = bad || str_change(en, "Title", e->title ? e->title : "", 0);
    const char *user = NULL;
    for (int i = 0; i < nf && !bad; i++) if (!strcmp(name[i], "UserName")) user = f[i].v;
    vb_key(item, "f");
    vb_open(item, '[');
    for (int i = 0; i < nf && !bad; i++) {
        const VField *w = from[i] >= 0 ? &was.f[from[i]] : NULL;
        const Src *o = w && src.v[from[i]].way ? &src.v[from[i]] : NULL;
        int std = !strcmp(name[i], "UserName") || !strcmp(name[i], "Password") || !strcmp(name[i], "URL"), same = w && !strcmp(w->v, f[i].v) && seq(w->t, f[i].t);
        if (o) {
            int r = same ? 0 : old_totp_set(en, o->way, w->v, f[i].v);
            if (r < 0) { bad = 1; break; }
            if (!r) {
                vb_sep(item);
                vb_open(item, '{');
                vb_ks(item, "k", "totp");
                vb_ks(item, "t", "totp");
                vb_ks(item, "w", o->way);
                vb_close(item, '}');
                continue;
            }
            src_del(en, o);
            sm_free(name[i]);
            name[i] = NULL;
            int other = kdbxw_str(en, "otp", NULL) != NULL;  /* a second code, given its name just now */
            for (int q = 0; q < nf; q++) other |= name[q] && !strcmp(name[q], "otp");
            if (!(name[i] = free_name(en, name, nf, NULL, !other || !strcmp(t.a[i], "otp") ? "otp" : t.a[i], 0))) { bad = 1; break; }
        }
        int prot = 0, there = kdbxw_str(en, name[i], &prot) != NULL, put = f[i].v[0] || std || there;
        if (put && !(same && there)) {
            char *v = w && there && w->v[0] && !strcmp(name[i], "otp") ? otp_change(w->v, f[i].v) : NULL;
            if (!v) v = file_value(&f[i], name[i], e->title, user);
            int hid = hidden_type(f[i].t) || !strcmp(name[i], "Password"), turned = w && hidden_type(w->t) && !hid;
            bad = !v || (turned ? kdbxw_str_set(en, name[i], v, 0) : str_change(en, name[i], v, hid));
            sm_free(v);
        }
        if (strlen(name[i]) < ANAME) item_field(item, &f[i], put ? name[i] : NULL);      /* longer than our note takes: it is shown by the name it has */
    }
    vb_close(item, ']');
    for (int i = 0; name && i < nf; i++) sm_free(name[i]);
    sm_free(name);
    sm_free(used);
    sm_free(from);
    srcs_free(&src);
    sm_free(t.a);
    free_fields(&was);
    return bad ? -1 : 0;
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
        bad = bad || !h || write_fields(d, h, title, t.f, t.nf, &it);
        vb_close(&it, '}');
        bad = bad || it.oom || kdbxw_custom_set(h, ITEM, it.p);
        vb_free(&it);
        sm_free(title);
        free_fields(&t);
    }
    vj_free(&j);
    return bad ? -1 : 0;
}

static int past_push(KdbxDoc *d, XNode *en);
static int write_entry(KdbxDoc *d, XNode *en, const VEntry *was, const VEntry *e) {
    int fresh = !was, bad = 0, fields = fresh || !same_fields(was, e);
    /* the version before goes to its past whatever changed in it, as every program does: it is how two versions of a file know
     * which one came from the other */
    if (!fresh && (fields || !seq(was->notes, e->notes) || !same_tags(was, e) || !same_atts(was, e) || was->arch != e->arch || was->rotate != e->rotate || !seq(was->x, e->x)))
        bad = past_push(d, en);
    VjB it;
    vb_init(&it);
    vb_open(&it, '{');
    vb_ki(&it, "v", 1);
    if (fields) bad = bad || (fresh ? write_fields(d, en, e->title, e->f, e->nf, &it) : change_fields(d, en, e, &it));
    else {                                                   /* what its attributes are goes on being what it was */
        Vj j, *was_it = item_of(en, &j);
        int f = was_it ? vj_get(was_it, 0, "f") : -1;
        if (f >= 0 && vj_type(was_it, f) == VJ_ARR) { vb_key(&it, "f"); vb_rawn(&it, j.s + j.t[f].start, j.t[f].end - j.t[f].start); }
        if (was_it) vj_free(was_it);
    }
    if (!bad && (fresh ? e->notes && e->notes[0] : !seq(was->notes, e->notes))) bad = str_change(en, "Notes", e->notes ? e->notes : "", 0);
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
        /* gone: that very one, not the first with its name, which another program may have used twice. i: which one of was's it is */
        for (int q = 0, i = 0; !fresh && q < en->nkids && i < was->natt; q++) {
            int left = 0;                                    /* of the same name and contents: as many as there are now */
            if (att_bin(d, en->kids[q]) < 0) continue;
            for (int k = 0; k < e->natt; k++) left += !memcmp(e->att[k].id, was->att[i].id, 16);
            for (int k = 0; k < i; k++) left -= !memcmp(was->att[k].id, was->att[i].id, 16);
            if (left <= 0) kdbxw_drop(en->kids[q--]);
            i++;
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

/* ---- what 0.8.10.5 did to 2FA codes, put back ----
 *
 * Editing an item with it, whatever was changed, wrote the code of an entry its own way, and the program that made the entry stopped
 * giving it. Put back when the vault is next saved, and only when what is there can be nothing but that:
 *   - "otp" holds, letter by letter, the address made from a version in its past that kept the code the older way (nobody else writes
 *     that address: it says no account nor who gave it). That version's attributes come back in its place.
 *   - the code is under a name that LordOS gave it (LordOS_Item says so, with no label of the person's), there is no "otp", and the
 *     value is one of the forms "otp" has. The name goes back to being "otp".
 * A code the person changed since is neither. The value never changes: it is the same code, so neither the entry's date nor its past
 * does (a version more could push out the oldest one). */

/* the note of en with the piece between the two places changed */
static int note_splice(XNode *en, const Vj *j, size_t from, size_t to, const char *with) {
    VjB b;
    vb_init(&b);
    char *head = sm_strndup(j->s, from);
    vb_raw(&b, head ? head : "");
    vb_raw(&b, with);
    vb_raw(&b, j->s + to);
    int r = !head || b.oom || kdbxw_custom_set(en, ITEM, b.p) ? -1 : 0;
    sm_free(head);
    vb_free(&b);
    return r;
}

static int repair_entry(XNode *en) {
    Vj j, *it = item_of(en, &j);
    const char *otp = kdbxw_str(en, "otp", NULL);
    int r = 0, arr = it ? vj_get(it, 0, "f") : -1;
    for (int i = 0, k = arr + 1; it && !r && vj_type(it, arr) == VJ_ARR && i < it->t[arr].count; i++, k = it->t[k].next) {
        char key[8], ty[8], at[ANAME];
        int a = vj_type(it, k) == VJ_OBJ ? vj_get(it, k, "a") : -1, prot = 0;
        if (a < 0 || it->t[a].type != VJ_STR || vj_get(it, k, "l") >= 0) continue;
        vj_getsbuf(it, k, "k", key, sizeof key);
        vj_getsbuf(it, k, "t", ty, sizeof ty);
        vj_getsbuf(it, k, "a", at, sizeof at);
        if (strcmp(key, "totp") || strcmp(ty, "totp")) continue;
        const char *v = kdbxw_str(en, at, &prot);
        if (!otp && v && otp_form(v)) {
            r = kdbxw_str_set(en, "otp", v, prot) || note_splice(en, it, it->t[a].start, it->t[a].end, "otp") ? -1 : 1;
            if (r > 0) kdbxw_str_del(en, at);
            break;
        }
        if (!otp || strcmp(at, "otp") || kdbxw_str(en, OLD_SEED, NULL) || kdbxw_str(en, OLD_TIMEOTP, NULL)) break;
        const XNode *h = xml_child(en, "History"), *from = NULL;
        for (int q = h ? h->nkids - 1 : -1; q >= 0 && !from; q--) {
            char *was = is(h->kids[q], "Entry") && !kdbxw_str(h->kids[q], "otp", NULL) ? old_totp(h->kids[q]) : NULL;
            if (was && !strcmp(was, otp)) from = h->kids[q];
            sm_free(was);
        }
        if (!from) break;
        const char *seed = kdbxw_str(from, OLD_SEED, NULL), *way = seed && seed[0] ? OLD_SEED : OLD_TIMEOTP;
        char with[64];
        for (const char *const *w = family_of(way); *w && !r; w++) {
            int p = 0;
            const char *o = kdbxw_str(from, *w, &p);
            if (o && kdbxw_str_set(en, *w, o, p)) r = -1;
        }
        snprintf(with, sizeof with, "w\":\"%s", way);
        if (!r) r = note_splice(en, it, it->t[a - 1].start, it->t[a].end, with) ? -1 : 1;
        if (r > 0) kdbxw_str_del(en, "otp");
        break;
    }
    if (it) vj_free(it);
    return r;
}

static int repair_totp(XNode *g) {
    for (int i = 0; i < g->nkids; i++)
        if ((is(g->kids[i], "Group") && repair_totp(g->kids[i])) || (is(g->kids[i], "Entry") && repair_entry(g->kids[i]) < 0)) return -1;
    return 0;
}

static int entry_ptr_cmp(const void *a, const void *b) { return strcmp((*(VEntry *const *)a)->id, (*(VEntry *const *)b)->id); }

static int kmap_store_all(KdbxDoc *d, const VModel *m, int64_t now) {
    VModel was;
    Idx x;
    GCats c;
    unsigned f = sm_failures();
    if (repair_totp(kdbxw_top(d)) || load_all(&was, d, &x, &c)) return -1;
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

/* the name of e's attachment i, when the file can't have it or one before it has it already. How many changes; -1: no memory */
int kmap_fit_att(VEntry *e, int i) {
    int n = clean_name(e->att[i].name) + (!e->att[i].name[0]);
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
    return n;
}
static int fit_atts(VEntry *e) {
    int n = 0;
    for (int i = 0, r; i < e->natt; i++, n += r) if ((r = kmap_fit_att(e, i)) < 0) return -1;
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
static void hstart(Hash *h, const char *tag) { crypto_blake2b_init(&h->c, 16); hs(h, tag); }

static int one_of(const char *s, const char *const *v) { for (int i = 0; v[i]; i++) if (!strcmp(s, v[i])) return 1; return 0; }

/* An element this code doesn't know, whole. What is empty in it says nothing, and other programs write it on every save. */
static int says(const XNode *n) {
    if (n->nattrs || (n->tlen && strcmp(n->text, "null") && strspn(n->text, " \t\r\n") != n->tlen)) return 1;
    for (int i = 0; i < n->nkids; i++) if (says(n->kids[i])) return 1;
    return 0;
}
static void hash_tree(Hash *h, const XNode *n) {
    hs(h, n->name);
    for (int i = 0; i < n->nattrs; i++) { hs(h, n->attrs[i].name); hs(h, n->attrs[i].value ? n->attrs[i].value : ""); }
    hb(h, n->text, n->nkids ? 0 : n->tlen);
    for (int i = 0; i < n->nkids; i++) if (says(n->kids[i])) hash_tree(h, n->kids[i]);
    hs(h, "/");
}

/* LordOS_Item, without what goes with the item's place or only says when it was written */
static void hash_item(Sum *s, const char *val) {
    static const char *const skip[] = { "v", "mt", "tr", "c", NULL };
    Hash h;
    Vj j;
    if (vj_parse(&j, val, strlen(val))) { hstart(&h, "C"); hs(&h, ITEM); hs(&h, val); sum_add(s, &h); return; }
    if (vj_type(&j, 0) == VJ_OBJ) for (int q = 0, m = 1; q < j.t[0].count; q++, m = j.t[m + 1].next) {
        char key[40];
        vj_strbuf(&j, m, key, sizeof key);
        if (one_of(key, skip)) continue;
        hstart(&h, "I"); hs(&h, key); hb(&h, j.s + j.t[m + 1].start, j.t[m + 1].end - j.t[m + 1].start); sum_add(s, &h);
    }
    vj_free(&j);
}

/* What n holds, wherever it is. Two hashes: h, everything, and it is what decides that a version can be let go; l, for an entry
 * the same without what a program may drop when it writes the file (elements nobody here knows, auto-type), and it only
 * decides that the person isn't asked; for a group, its name. */
static void node_hash(const KdbxDoc *d, const XNode *n, uint8_t out[16], uint8_t loose[16]) {
    static const char *const kept[] = { "Name", "Notes", "IconID", "CustomIconUUID", "ForegroundColor", "BackgroundColor", "OverrideURL", "QualityCheck", NULL };
    static const char *const never[] = { "UUID", "History", "PreviousParentGroup", "Entry", "Group", "IsExpanded", "LastTopVisibleEntry", NULL };
    Sum s = { { 0, 0 } }, more = { { 0, 0 } };
    Hash h;
    int group = is(n, "Group");
    for (int i = 0; i < n->nkids; i++) {
        const XNode *k = n->kids[i];
        if (one_of(k->name, never)) continue;
        if (is(k, "String")) {
            const XNode *v = xml_child(k, "Value");
            if (v && v->tlen) { hstart(&h, "S"); hs(&h, xml_text(xml_child(k, "Key"))); hb(&h, v->text, v->tlen); sum_add(&s, &h); }
        } else if (is(k, "Binary")) {
            int b = kdbxw_bin_of(d, k);
            hstart(&h, "B"); hs(&h, xml_text(xml_child(k, "Key")));
            if (b >= 0) hb(&h, d->bins[b].data, d->bins[b].len);
            sum_add(&s, &h);
        } else if (is(k, "CustomData")) for (int q = 0; q < k->nkids; q++) {
            const char *ck = xml_text(xml_child(k->kids[q], "Key")), *cv = xml_text(xml_child(k->kids[q], "Value"));
            if (!strcmp(ck, "_LAST_MODIFIED")) continue;     /* another program's date of the change */
            if (!strcmp(ck, ITEM)) { hash_item(&s, cv); continue; }
            hstart(&h, "C"); hs(&h, ck); hs(&h, cv); sum_add(&s, &h);
        }
        else if (is(k, "Tags")) {
            int nt;
            char **tv = split_tags(xml_text(k), &nt);
            for (int q = 0; q < nt; q++) {
                int again = 0;
                for (int w = 0; w < q; w++) again |= !strcmp(tv[w], tv[q]);
                if (!again) { hstart(&h, "T"); hs(&h, tv[q]); sum_add(&s, &h); }
            }
            free_strs(tv, nt);
        } else if (is(k, "Times")) {
            if (is_true(xml_text(xml_child(k, "Expires")))) { hstart(&h, "E"); hs(&h, xml_text(xml_child(k, "ExpiryTime"))); sum_add(&s, &h); }
        } else if (one_of(k->name, kept)) {
            static const char *const plain[] = { "0", "48", "49", "43", NULL };      /* no icon chosen: programs write their own default */
            if (!k->tlen || (is(k, "IconID") && one_of(k->text, plain)) || (is(k, "QualityCheck") && is_true(k->text)) || !strcmp(k->text, "AAAAAAAAAAAAAAAAAAAAAA==")) continue;
            hstart(&h, "N"); hs(&h, k->name); hs(&h, k->text); sum_add(&s, &h);
        } else if (is(k, "AutoType")) {
            for (int q = 0; q < k->nkids; q++) {
                const XNode *a = k->kids[q];
                if (!says(a) || (is(a, "Enabled") && is_true(xml_text(a))) || (is(a, "DataTransferObfuscation") && !strcmp(xml_text(a), "0"))) continue;
                hstart(&h, "A"); hash_tree(&h, a); sum_add(&more, &h);
            }
        } else if (says(k)) { hstart(&h, "U"); hash_tree(&h, k); sum_add(&more, &h); }
    }
    if (loose && group) { hstart(&h, "G"); hs(&h, xml_text(xml_child(n, "Name"))); crypto_blake2b_final(&h.c, loose); }
    else if (loose) memcpy(loose, s.v, 16);
    s.v[0] += more.v[0];
    s.v[1] += more.v[1];
    memcpy(out, s.v, 16);
}

/* Where n is: the root, the bin (at any depth), a category of LordOS's own (each computer may have made its group), or a group. */
static const uint8_t BIN_KEY[16] = "the bin";
static void group_key(const KdbxDoc *d, const XNode *bin, const XNode *g, uint8_t out[16]) {
    Hash h;
    Vj j;
    char id[72] = "";
    memset(out, 0, 16);
    for (const XNode *p = g; bin && p; p = p->parent) if (p == bin) { memcpy(out, BIN_KEY, 16); return; }
    if (!g || !is(g, "Group") || g == kdbxw_top(d)) return;
    const char *s = kdbxw_custom(g, CATEGORY);
    if (s && !vj_parse(&j, s, strlen(s))) { vj_getsbuf(&j, 0, "id", id, sizeof id); vj_free(&j); }
    if (id[0] && builtin(id)) { hstart(&h, "category"); hs(&h, id); crypto_blake2b_final(&h.c, out); }
    else if (kdbxw_uuid(g, out)) memset(out, 0xff, 16);
}
static int in_bin(const uint8_t p[16]) { return !memcmp(p, BIN_KEY, 16); }

/* how many past versions, and a sum of their dates: it says that something came to its past, or left it */
static void past_mark(const XNode *en, uint8_t q[8]) {
    const XNode *h = is(en, "Entry") ? xml_child(en, "History") : NULL;
    uint64_t sum = 0, n = 0;
    for (int i = 0; h && i < h->nkids; i++) if (is(h->kids[i], "Entry")) {
        uint64_t x = (uint64_t)kdbxw_time(h->kids[i], "LastModificationTime") + 0x9E3779B97F4A7C15u;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9u;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBu;
        sum += x ^ (x >> 31);
        n++;
    }
    if (n > 65535) n = 65535;
    q[0] = (uint8_t)(n >> 8); q[1] = (uint8_t)n;
    for (int i = 0; i < 6; i++) q[2 + i] = (uint8_t)(sum >> (8 * i));
}
/* by id, and an entry before a group with the same one */
static int snap_cmp(const void *a, const void *b) {
    const KSnapItem *x = a, *y = b;
    int r = memcmp(x->id, y->id, 16);
    return r ? r : x->group - y->group;
}

static const char *const META3[3] = { SETTINGS, TAGS, NAMES };

/* LordOS_Revs: "<hash of the contents> <mark> <mark>…", the newest first. Each save of a LordOS adds a mark at random, and a
 * program that writes the file keeps them: a file that has our last one was made from our last version, and one that doesn't
 * has not seen it. A merge has the marks of both. */
#define REVS_MAX 64
static int revs_of(const KdbxDoc *d, char v[REVS_MAX][17]) {
    const char *s = kdbxw_custom(kdbxw_meta(d), REVS);
    int n = 0;
    if (!s || strlen(s) < 32) return 0;
    for (s += 32; *s == ' ' && n < REVS_MAX && strspn(s + 1, "0123456789abcdef") == 16; s += 17) { memcpy(v[n], s + 1, 16); v[n++][16] = 0; }
    return n;
}
static int revs_set(KdbxDoc *d, const uint8_t digest[16], char v[REVS_MAX][17], int n) {
    char s[33 + 17 * REVS_MAX + 1];
    hex32(digest, s);
    for (int i = 0; i < n; i++) snprintf(s + 32 + 17 * i, 18, " %s", v[i]);
    return kdbxw_custom_set(kdbxw_meta(d), REVS, s);
}
static void snap_digest(const KSnap *s, uint8_t out[16]) {
    Hash h;
    hstart(&h, "file");
    for (int i = 0; i < s->n; i++) { hb(&h, s->v[i].id, 16); hb(&h, s->v[i].h, 16); hb(&h, s->v[i].p, 16); hb(&h, &s->v[i].group, sizeof s->v[i].group); }
    hb(&h, s->mh, sizeof s->mh);
    crypto_blake2b_final(&h.c, out);
}

static int ksnap_take_all(KSnap *s, const KdbxDoc *d) {
    Idx x;
    memset(s, 0, sizeof *s);
    if (idx_make(&x, d)) return -1;
    if (!(s->v = sm_alloc(sizeof *s->v * (size_t)(x.n + 1)))) { sm_free(x.v); return -1; }
    const XNode *bin = bin_group(d, &x);
    for (int i = 0; i < x.n; i++) {
        const char *kind = is(x.v[i].n, "Group") ? "Group" : "Entry";
        if (idx_get(&x, x.v[i].id, kind) != x.v[i].n) continue;     /* an id used twice: the first one, as everywhere here */
        KSnapItem *v = &s->v[s->n++];
        memset(v, 0, sizeof *v);
        memcpy(v->id, x.v[i].id, 16);
        v->group = kind[0] == 'G';
        node_hash(d, x.v[i].n, v->h, v->l);
        group_key(d, bin, x.v[i].n == bin ? NULL : x.v[i].n->parent, v->p);
        past_mark(x.v[i].n, v->q);
        for (int k = 0; k < 8; k++) v->w[k] = (uint8_t)((uint64_t)kdbxw_time(x.v[i].n, "LocationChanged") >> (8 * k));
    }
    sm_free(x.v);
    if (s->n > 1) qsort(s->v, (size_t)s->n, sizeof *s->v, snap_cmp);
    for (int i = 0; i < 3; i++) {
        const char *m = kdbxw_custom(kdbxw_meta(d), META3[i]);
        Hash h;
        if (m) { hstart(&h, "M"); hs(&h, m); crypto_blake2b_final(&h.c, s->mh[i]); }
    }
    char v[REVS_MAX][17], dg[33];
    uint8_t o[16];
    s->ext = 1;
    if (revs_of(d, v)) {
        memcpy(s->rev, v[0], 17);
        snap_digest(s, o);
        hex32(o, dg);
        s->ext = strncmp(kdbxw_custom(kdbxw_meta(d), REVS), dg, 32) != 0;
    }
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

int kmap_rev_new(KdbxDoc *d) {
    KSnap s;
    char v[REVS_MAX][17];
    uint8_t r[8], dg[16];
    if (ksnap_take(&s, d)) return -1;
    snap_digest(&s, dg);
    ksnap_free(&s);
    if (vc_random(r, 8)) return -1;
    int n = revs_of(d, v);
    if (n == REVS_MAX) n--;
    memmove(v[1], v[0], sizeof v[0] * (size_t)n);
    for (int i = 0; i < 8; i++) snprintf(v[0] + 2 * i, 3, "%02x", r[i]);
    return revs_set(d, dg, v, n + 1);
}
int kmap_rev(const KdbxDoc *d, char rev[17]) {
    char v[REVS_MAX][17];
    if (!revs_of(d, v)) return 0;
    memcpy(rev, v[0], 17);
    return 1;
}
int kmap_seen(const KdbxDoc *d, const char *rev) {
    char v[REVS_MAX][17];
    if (!rev[0]) return 1;                                   /* nothing of ours was ever saved in it */
    for (int i = 0, n = revs_of(d, v); i < n; i++) if (!strcmp(v[i], rev)) return 1;
    return 0;
}

/* "LB4", the mark, 1 if the version had changes after it, the hashes of the settings, and each item: 81 bytes */
#define SNAP_HEAD (3 + 17 + 1 + 48)
#define SNAP_ITEM 81
char *ksnap_text(const KSnap *s) {
    size_t n = SNAP_HEAD + (size_t)s->n * SNAP_ITEM;
    uint8_t *b = sm_alloc(n), *p = b;
    if (!b) return NULL;
    memcpy(p, "LB4", 3);
    memcpy(p + 3, s->rev, 17);
    p[20] = (uint8_t)s->ext;
    memcpy(p + 21, s->mh, 48);
    p += SNAP_HEAD;
    for (int i = 0; i < s->n; i++, p += SNAP_ITEM) { memcpy(p, s->v[i].id, 16); memcpy(p + 16, s->v[i].h, 16); memcpy(p + 32, s->v[i].l, 16); memcpy(p + 48, s->v[i].p, 16); p[64] = (uint8_t)s->v[i].group; memcpy(p + 65, s->v[i].q, 8); memcpy(p + 73, s->v[i].w, 8); }
    char *t = b64_encode(b, n);
    sm_free(b);
    return t;
}
int ksnap_parse(KSnap *s, const char *text) {
    size_t n = 0;
    memset(s, 0, sizeof *s);
    uint8_t *b = text ? b64_decode(text, strlen(text), &n) : NULL, *p = b;
    if (!b || n < SNAP_HEAD || (n - SNAP_HEAD) % SNAP_ITEM || memcmp(b, "LB4", 3) || b[19]) { sm_free(b); return -1; }
    int c = (int)((n - SNAP_HEAD) / SNAP_ITEM);
    if (!(s->v = sm_alloc(sizeof *s->v * ((size_t)c + 1)))) { sm_free(b); return -1; }
    memcpy(s->rev, p + 3, 17);
    s->ext = p[20] != 0;
    memcpy(s->mh, p + 21, 48);
    p += SNAP_HEAD;
    for (s->n = 0; s->n < c; s->n++, p += SNAP_ITEM) {
        KSnapItem *v = &s->v[s->n];
        memcpy(v->id, p, 16); memcpy(v->h, p + 16, 16); memcpy(v->l, p + 32, 16); memcpy(v->p, p + 48, 16);
        v->group = p[64] != 0;
        memcpy(v->q, p + 65, 8);
        memcpy(v->w, p + 73, 8);
    }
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

void kmerge_free(KMerge *m) { sm_free(m->v); memset(m, 0, sizeof *m); }

/* ---- what the person was told and hasn't decided: kept in the file, so that locking doesn't forget it ---- */

/* LordOS_Conflicts: "<entry> <kind> <hash of the other version>;" each */
#define CF_LEN 68
static int cf_read(const KdbxDoc *d, KConflict **out) {
    const char *s = kdbxw_custom(kdbxw_meta(d), CONFLICTS);
    size_t n = s ? strlen(s) / CF_LEN : 0;
    KConflict *v = n && n < 100000 ? sm_alloc(sizeof *v * n) : NULL;
    int c = 0;
    *out = v;
    for (size_t i = 0; v && i < n; i++, s += CF_LEN) {
        char a[33], b[33];
        memcpy(a, s, 32); memcpy(b, s + 35, 32);
        a[32] = b[32] = 0;
        KConflict *k = &v[c];
        memset(k, 0, sizeof *k);
        k->kind = s[33] - '0';
        k->mine = -1;
        if (s[32] != ' ' || s[34] != ' ' || s[67] != ';' || k->kind < KC_BOTH || k->kind > KC_DELETED_HERE || unhex(a, k->id) || unhex(b, k->other)) break;
        c++;
    }
    return c;
}
static int cf_write(KdbxDoc *d, const KConflict *v, int n) {
    if (!n) return kdbxw_custom(kdbxw_meta(d), CONFLICTS) ? kdbxw_custom_set(kdbxw_meta(d), CONFLICTS, NULL) : 0;
    char *s = sm_alloc((size_t)n * CF_LEN + 1);
    if (!s) return -1;
    for (int i = 0; i < n; i++) { char a[33], b[33]; hex32(v[i].id, a); hex32(v[i].other, b); snprintf(s + CF_LEN * i, CF_LEN + 1, "%s %d %s;", a, v[i].kind, b); }
    int r = kdbxw_custom_set(kdbxw_meta(d), CONFLICTS, s);
    sm_free(s);
    return r;
}
/* the version of en with this hash in its past; at: how many are newer */
static XNode *past_of(const KdbxDoc *d, const XNode *en, const uint8_t other[16]) {
    const XNode *h = en ? xml_child(en, "History") : NULL;
    uint8_t a[16];
    for (int i = h ? h->nkids - 1 : -1; i >= 0; i--) if (is(h->kids[i], "Entry")) { node_hash(d, h->kids[i], a, NULL); if (!memcmp(a, other, 16)) return h->kids[i]; }
    return NULL;
}
int kmap_conflicts(const KdbxDoc *d, KConflict **out) {
    KConflict *v;
    Idx x;
    int n = cf_read(d, &v), c = 0;
    if (!n || idx_make(&x, d)) { sm_free(v); *out = NULL; return 0; }
    const XNode *bin = bin_group(d, &x);
    for (int i = 0; i < n; i++) {
        const XNode *e = idx_get(&x, v[i].id, "Entry");
        uint8_t p[16];
        if (!e || (v[i].kind == KC_BOTH && !past_of(d, e, v[i].other))) continue;      /* decided elsewhere, or gone */
        group_key(d, bin, e->parent, p);
        if (!in_bin(p)) v[c++] = v[i];
    }
    sm_free(x.v);
    if (!c) { sm_free(v); v = NULL; }
    *out = v;
    return c;
}
int kmap_conflict_is(const KConflict *a, const KConflict *b) {
    return !memcmp(a->id, b->id, 16) && (a->kind == KC_BOTH) == (b->kind == KC_BOTH) && (a->kind != KC_BOTH || !memcmp(a->other, b->other, 16));
}
int kmap_conflict_done(KdbxDoc *d, const KConflict *q) {
    KConflict *v;
    int n = cf_read(d, &v), c = 0;
    for (int i = 0; i < n; i++) if (!kmap_conflict_is(&v[i], q)) v[c++] = v[i];
    int r = c == n ? 0 : cf_write(d, v, c);
    sm_free(v);
    return r;
}

/* ---- the past of an entry, as long as the file says ---- */

static size_t node_size(const KdbxDoc *d, const XNode *n) {
    size_t s = n->tlen + strlen(n->name);
    int b = is(n, "Binary") ? kdbxw_bin_of(d, n) : -1;
    if (b >= 0) s += d->bins[b].len;
    for (int i = 0; i < n->nkids; i++) s += node_size(d, n->kids[i]);
    return s;
}
static long long meta_num(const KdbxDoc *d, const char *name, long long def) {
    const char *s = xml_text(xml_child(kdbxw_meta(d), name));
    char *e;
    long long v = strtoll(s, &e, 10);
    return !s[0] || *e ? def : v < 0 ? -1 : v;
}
/* HistoryMaxItems and HistoryMaxSize of the file; -1: no limit. The oldest go first; the one the person is being asked about
 * stays until they answer. */
static void past_trim(KdbxDoc *d, XNode *en, const KConflict *cf, int ncf) {
    XNode *h = xml_child(en, "History");
    long long max = meta_num(d, "HistoryMaxItems", HIST_MAX), size = meta_num(d, "HistoryMaxSize", -1), have = 0;
    uint8_t id[16], a[16];
    int n = 0;
    if (!h || (max < 0 && size < 0) || kdbxw_uuid(en, id)) return;
    for (int i = 0; i < h->nkids; i++) if (is(h->kids[i], "Entry")) { n++; if (size >= 0) have += (long long)node_size(d, h->kids[i]); }
    for (int i = 0; i < h->nkids && ((max >= 0 && n > max) || (size >= 0 && have > size));) {
        XNode *v = h->kids[i];
        int keep = !is(v, "Entry");
        if (!keep && ncf) { node_hash(d, v, a, NULL); for (int q = 0; q < ncf; q++) keep |= cf[q].kind == KC_BOTH && !memcmp(cf[q].id, id, 16) && !memcmp(cf[q].other, a, 16); }
        if (keep) { i++; continue; }
        if (size >= 0) have -= (long long)node_size(d, v);
        n--;
        kdbxw_drop(v);
    }
}
static int past_push(KdbxDoc *d, XNode *en) {
    KConflict *cf;
    if (kdbxw_history_push(en, -1)) return -1;
    int n = cf_read(d, &cf);
    past_trim(d, en, cf, n);
    sm_free(cf);
    return 0;
}

/* n's own version (without its past) as one more in the past of en, in its place in time */
static XNode *past_box(XNode *en) {
    XNode *h = xml_child(en, "History");
    if (h) return h;
    XNode *blank = kdbxw_history_add(en, 0);
    if (!blank) return NULL;
    h = blank->parent;
    kdbxw_drop(blank);
    return h;
}
static int past_add(KdbxDoc *d, XNode *en, const KdbxDoc *src, const XNode *n) {
    XNode *h = past_box(en);
    int64_t t = kdbxw_time(n, "LastModificationTime");
    if (!h) return -1;
    int at = h->nkids;
    while (at > 0 && kdbxw_time(h->kids[at - 1], "LastModificationTime") > t) at--;
    XNode *c = kdbxw_copy_into(d, h, src, n);                /* it goes last, and from there to its place in time */
    if (!c) return -1;
    kdbxw_drop(xml_child(c, "History"));
    memmove(h->kids + at + 1, h->kids + at, sizeof *h->kids * (size_t)(h->nkids - 1 - at));
    h->kids[at] = c;
    return 0;
}

/* ---- the merge itself ---- */

typedef struct { uint8_t id[16]; int ours, theirs; } Alive;      /* it was changed, or made, by that side, and is not in that side's bin */
typedef struct {
    KdbxDoc *t; const KdbxDoc *o;
    Idx xt, xo;
    KSnap st, so;                                            /* both as they came */
    XNode *bt; const XNode *bo;                              /* their bins */
    const KSnap *base;
    const KSnap *under;                                      /* base has another program's changes: the save they were made on */
    int sure;                                                /* theirs was made from base, all of it: what isn't there was taken away */
    const KSnap *last;                                       /* a later one, with changes of another program, that theirs may have seen or not */
    int keep;                                                /* kmap_join_said: what ours deleted stays, and is asked */
    int flip;                                                /* kmap_join: ours is the copy, and who is who is told the other way round */
    int64_t now;
    KMerge *out;
    Alive *al; int nal;
} Mg;

static int conflict(Mg *g, const uint8_t id[16], int kind, int mine, const uint8_t *other) {
    KMerge *o = g->out;
    if (g->flip) { mine = !mine; kind = kind == KC_BOTH ? kind : kind == KC_DELETED_THERE ? KC_DELETED_HERE : KC_DELETED_THERE; }
    for (int i = 0; i < o->n; i++) if (!memcmp(o->v[i].id, id, 16)) return 0;
    KConflict *v = sm_realloc(o->v, sizeof *v * (size_t)(o->n + 1));
    if (!v) return -1;
    o->v = v;
    memset(&v[o->n], 0, sizeof *v);
    memcpy(v[o->n].id, id, 16);
    if (other) memcpy(v[o->n].other, other, 16);
    v[o->n].kind = kind;
    v[o->n++].mine = mine;
    return 0;
}
static int alive(Mg *g, const uint8_t id[16], int ours, int theirs) {
    if (!ours && !theirs) return 0;
    if (!(g->nal & (g->nal - 1))) {
        Alive *v = sm_realloc(g->al, sizeof *v * (size_t)(g->nal ? 2 * g->nal : 1));
        if (!v) return -1;
        g->al = v;
    }
    memcpy(g->al[g->nal].id, id, 16);
    g->al[g->nal].ours = ours;
    g->al[g->nal++].theirs = theirs;
    return 0;
}

static int idx_add(Idx *x, const uint8_t u[16], XNode *n) {
    if (x->n == x->cap) {
        int c = x->cap ? 2 * x->cap : 64;
        IdxItem *v = sm_realloc(x->v, sizeof *v * (size_t)c);
        if (!v) return -1;
        x->v = v; x->cap = c;
    }
    int at = x->n;
    while (at > 0 && memcmp(x->v[at - 1].id, u, 16) > 0) { x->v[at] = x->v[at - 1]; at--; }
    memcpy(x->v[at].id, u, 16);
    x->v[at].n = n;
    x->n++;
    return 0;
}

/* What a group has of its own (not what is in it) is what the one of ours has */
static int group_over(KdbxDoc *t, XNode *m, const KdbxDoc *o, const XNode *g) {
    static const char *const not_these[] = { "UUID", "Times", "Entry", "Group", "IsExpanded", "LastTopVisibleEntry", "PreviousParentGroup", NULL };
    static const char *const times[] = { "Expires", "ExpiryTime", "LastModificationTime", NULL };
    for (int i = m->nkids - 1; i >= 0; i--) if (!one_of(m->kids[i]->name, not_these)) kdbxw_drop(m->kids[i]);
    for (int i = 0; i < g->nkids; i++) {
        if (one_of(g->kids[i]->name, not_these)) continue;
        if (!kdbxw_copy_into(t, m, o, g->kids[i])) return -1;
    }
    XNode *a = xml_child(g, "Times"), *b = xml_child(m, "Times");
    for (int i = 0; a && b && times[i]; i++) { const char *v = xml_text(xml_child(a, times[i])); if (v[0] && kdbxw_child_set(b, times[i], v)) return -1; }
    return 0;
}

static XNode *cat_find(XNode *g, const XNode *bin, const char *id) {
    for (int i = 0; i < g->nkids; i++) {
        XNode *k = g->kids[i], *r;
        char have[72] = "";
        const char *s;
        Vj j;
        if (!is(k, "Group") || k == bin) continue;
        if ((s = kdbxw_custom(k, CATEGORY)) && !vj_parse(&j, s, strlen(s))) { vj_getsbuf(&j, 0, "id", have, sizeof have); vj_free(&j); }
        if (!strcmp(have, id) || (r = cat_find(k, bin, id))) return !strcmp(have, id) ? k : r;
    }
    return NULL;
}

/* their bin, or the one ours has, made there */
static XNode *their_bin(Mg *g) {
    uint8_t u[16];
    if (g->bt) return g->bt;
    if (!g->bo || kdbxw_uuid(g->bo, u)) return NULL;
    XNode *b = idx_get(&g->xt, u, "Group");
    if (!b) {
        const char *icon = xml_text(xml_child(g->bo, "IconID"));
        if (!(b = kdbxw_group_add(kdbxw_top(g->t), xml_text(xml_child(g->bo, "Name")), u, g->now)) || idx_add(&g->xt, u, b)) return NULL;
        if (icon[0] && kdbxw_child_set(b, "IconID", icon)) return NULL;
        kdbxw_child_set(b, "EnableAutoType", "False");
        kdbxw_child_set(b, "EnableSearching", "False");
    }
    if (kdbxw_child_set(kdbxw_meta(g->t), "RecycleBinUUID", xml_text(xml_child(g->bo, "UUID")))) return NULL;
    g->out->touched = 1;
    return g->bt = b;
}

/* the group in theirs that is g (one of ours), made with its parents if there is none */
static XNode *same_group(Mg *g, const XNode *a, int deep) {
    uint8_t u[16];
    if (a && a == g->bo) return their_bin(g);
    if (!a || !is(a, "Group") || deep > 220 || !is(a->parent, "Group") || kdbxw_uuid(a, u)) return kdbxw_top(g->t);      /* the root group, whatever its id */
    XNode *h = idx_get(&g->xt, u, "Group");
    if (h) return h;
    char id[72] = "";
    const char *cat = kdbxw_custom(a, CATEGORY);
    Vj j;
    if (cat && !vj_parse(&j, cat, strlen(cat))) { vj_getsbuf(&j, 0, "id", id, sizeof id); vj_free(&j); }
    if (id[0] && builtin(id) && (h = cat_find(kdbxw_top(g->t), g->bt, id))) return h;      /* each computer made its own for the same category */
    XNode *p = same_group(g, a->parent, deep + 1);
    if (!p || !(h = kdbxw_group_add(p, xml_text(xml_child(a, "Name")), u, g->now)) || idx_add(&g->xt, u, h) || group_over(g->t, h, g->o, a)) return NULL;
    g->out->touched = 1;
    return h;
}

static XNode *tomb(const KdbxDoc *d, const uint8_t id[16]) {
    const XNode *l = xml_child(xml_child(d->root, "Root"), "DeletedObjects");
    for (int i = 0; l && i < l->nkids; i++) { uint8_t u[16]; if (!kdbxw_uuid(l->kids[i], u) && !memcmp(u, id, 16)) return l->kids[i]; }
    return NULL;
}

/* is this version of n (from src) in the past of en? how: 0 the same, with its date; 1 the same contents; 2 also with its date, but
 * for what a program may have dropped */
static int in_past(const KdbxDoc *d, const XNode *en, const KdbxDoc *src, const XNode *n, int how) {
    const XNode *h = xml_child(en, "History");
    uint8_t a[16], al[16], b[16], bl[16];
    int64_t t = kdbxw_time(n, "LastModificationTime");
    if (!h) return 0;
    node_hash(src, n, a, al);
    for (int i = 0; i < h->nkids; i++) {
        if (!is(h->kids[i], "Entry") || (how != 1 && kdbxw_time(h->kids[i], "LastModificationTime") != t)) continue;
        node_hash(d, h->kids[i], b, bl);
        if (how == 2 ? !memcmp(al, bl, 16) && (!memcmp(a, al, 16) || !memcmp(b, bl, 16)) : !memcmp(a, b, 16)) return 1;
    }
    return 0;
}
/* Which of two versions came from the other, by what each remembers: 1, e (ours) is the later one; -1, m is; 0, neither knows
 * of the other. No clock has a say in it. */
static int later(const Mg *g, const XNode *e, const XNode *m) {
    static const int how[] = { 0, 1, 2 };
    for (int i = 0; i < 3; i++) {
        int in_t = in_past(g->t, m, g->o, e, how[i]), in_o = in_past(g->o, e, g->t, m, how[i]);
        if (in_t != in_o) return in_o ? 1 : -1;
        if (in_t) return 0;
    }
    return 0;
}

/* The past of en (in theirs) gets what only the past of n (of ours, or theirs) has, and n itself if self: nothing that was
 * typed is let go without this. */
static int past_join(Mg *g, XNode *en, const KdbxDoc *src, const XNode *n, int self) {
    const XNode *from = xml_child(n, "History");
    uint8_t a[16], b[16];
    int c = from ? from->nkids : 0;
    const XNode *mine = xml_child(en, "History");
    int alike = !self && mine && mine->nkids >= c;           /* the usual case, and nothing to hash: the same past, by its dates */
    for (int i = 0; alike && i < c; i++) alike = kdbxw_time(from->kids[i], "LastModificationTime") == kdbxw_time(mine->kids[i], "LastModificationTime") && node_size(src, from->kids[i]) == node_size(g->t, mine->kids[i]);
    if (alike) return 0;
    for (int i = 0; i <= c; i++) {
        const XNode *v = i < c ? from->kids[i] : self ? n : NULL;
        if (!v || !is(v, "Entry")) continue;
        node_hash(src, v, a, NULL);
        if (v == n) { node_hash(g->t, en, b, NULL); if (!memcmp(a, b, 16)) continue; }
        if (in_past(g->t, en, src, v, v == n ? 1 : 0)) continue;
        if (past_add(g->t, en, src, v)) return -1;
        g->out->touched = 1;
    }
    return 0;
}

static void bin_key_of_prev(const Mg *g, const KdbxDoc *d, const Idx *x, const XNode *bin, const XNode *n, uint8_t out[16]) {
    const char *s = xml_text(xml_child(n, "PreviousParentGroup"));
    size_t k = 0;
    uint8_t *b = *s && strlen(s) < 64 ? b64_decode(s, strlen(s), &k) : NULL;
    XNode *p = b && k == 16 ? idx_get(x, b, "Group") : NULL;
    (void)g;
    sm_free(b);
    if (p) group_key(d, p == bin ? bin : NULL, p, out); else memset(out, 0xfe, 16);
}

/* it is where it was, and wasn't somewhere else in between */
static int unmoved(const KSnapItem *b, const KSnapItem *s) { return !memcmp(b->p, s->p, 16) && !memcmp(b->w, s->w, 8); }

/* 1: the place ours has; 0: theirs. b: the one both had, or NULL */
static int place_ours(const Mg *g, const XNode *e, const XNode *m, const KSnapItem *so, const KSnapItem *st, const KSnapItem *b) {
    uint8_t a[16];
    if (b && g->sure) { if (unmoved(b, so)) return 0; if (unmoved(b, st)) return 1; }
    bin_key_of_prev(g, g->o, &g->xo, g->bo, e, a);           /* the one that says it came from where the other is */
    int from_t = !memcmp(a, st->p, 16);
    bin_key_of_prev(g, g->t, &g->xt, g->bt, m, a);
    int from_o = !memcmp(a, so->p, 16);
    if (from_t != from_o) return from_t;
    if (b && unmoved(b, so) != unmoved(b, st)) return unmoved(b, st);
    if (in_bin(so->p) != in_bin(st->p)) return in_bin(st->p);        /* nobody knows: out of the bin, which gets emptied */
    int64_t x = kdbxw_time(e, "LocationChanged"), y = kdbxw_time(m, "LocationChanged");
    return x != y ? x > y : memcmp(so->p, st->p, 16) > 0;
}

static int move_to(Mg *g, XNode *n, const XNode *from, int64_t at) {
    XNode *p = same_group(g, from, 0);
    if (!p) return -1;
    if (n->parent == p) return 0;
    if (kdbxw_move(n, p, at > 0 ? at : g->now)) return is(n, "Group") ? 0 : -1;     /* a group into itself: it stays where it is */
    g->out->touched = 1;
    return 0;
}

static int merge_groups(Mg *g) {
    for (int i = 0; i < g->xo.n; i++) {
        XNode *a = g->xo.v[i].n;
        const uint8_t *id = g->xo.v[i].id;
        if (!is(a, "Group") || !is(a->parent, "Group") || a == g->bo || idx_get(&g->xo, id, "Group") != a) continue;
        const KSnapItem *b = snap_get(g->base, id, 1), *so = snap_get(&g->so, id, 1), *st = snap_get(&g->st, id, 1);
        XNode *m = idx_get(&g->xt, id, "Group");
        if (!m) {
            int gone = tomb(g->t, id) != NULL, same = b && !memcmp(b->h, so->h, 16);
            if (in_bin(so->p) || (b ? same && (g->sure || gone) : gone)) continue;      /* one they deleted comes back with an item of ours, or if ours was changed */
            if (!same_group(g, a, 0)) return -1;
            continue;
        }
        if (!st) continue;                                   /* made a moment ago, for one inside it: it is ours already */
        if (memcmp(so->h, st->h, 16)) {
            int fo = b && !memcmp(b->h, so->h, 16), ft = b && !memcmp(b->h, st->h, 16);
            int64_t x = kdbxw_time(a, "LastModificationTime"), y = kdbxw_time(m, "LastModificationTime");
            int ours = fo && ft ? 0 : fo ? 0 : ft ? 1 : x != y ? x > y : memcmp(so->h, st->h, 16) > 0;
            char *name = NULL;
            if (b && !fo && !ft && strcmp(xml_text(xml_child(a, "Name")), xml_text(xml_child(m, "Name")))) {
                /* both changed it. The name isn't lost: one in brackets after the other, unless only one of them renamed it */
                const char *w = xml_text(xml_child(ours ? a : m, "Name")), *l = xml_text(xml_child(ours ? m : a, "Name"));
                int no = memcmp(b->l, so->l, 16) != 0, nt = memcmp(b->l, st->l, 16) != 0;
                size_t len = strlen(w) + strlen(l) + 4;
                if (!(name = sm_alloc(len))) return -1;
                if (no && nt) snprintf(name, len, "%s (%s)", w, l);
                else snprintf(name, len, "%s", xml_text(xml_child(no ? a : m, "Name")));
            }
            int bad = ours && group_over(g->t, m, g->o, a);
            if (!bad && name && strcmp(name, xml_text(xml_child(m, "Name")))) { bad = kdbxw_child_set(m, "Name", name); g->out->touched = 1; }
            sm_free(name);
            if (bad) return -1;
            if (ours) g->out->touched = 1;
        }
        if (g->keep && in_bin(so->p) && !in_bin(st->p)) continue;       /* and it isn't put there with everything in it */
        if (memcmp(so->p, st->p, 16) && place_ours(g, a, m, so, st, b) && m != g->bt && move_to(g, m, a->parent, kdbxw_time(a, "LocationChanged"))) return -1;
    }
    return 0;
}

/* s is as b was: the same, or the same without what a program that wrote the file may have dropped */
static int as_was(const KSnapItem *b, const KSnapItem *s) { return b && (!memcmp(b->h, s->h, 16) || (!memcmp(b->l, s->l, 16) && !memcmp(s->h, s->l, 16))); }

/* its past has something b's hadn't: maybe the version that lost, when two were joined. A shorter one is only a program that keeps fewer */
static int past_grew(const KSnapItem *b, const KSnapItem *s) { return b && memcmp(b->q, s->q, 8) && memcmp(b->q, s->q, 2) <= 0; }

/* somebody hasn't answered yet about one of its versions */
static int pending_on(const KdbxDoc *d, const uint8_t id[16]) {
    KConflict *v;
    int n = cf_read(d, &v), r = 0;
    for (int i = 0; i < n; i++) r |= v[i].kind == KC_BOTH && !memcmp(v[i].id, id, 16);
    sm_free(v);
    return r;
}

/* whether theirs saw this one as base has it: always, unless it is what another program changed after the save. (In a file LordOS never
 * saved there is no save to tell by: what it was when it was read is all there is.) */
static int surely(const Mg *g, const KSnapItem *b) {
    const KSnapItem *u = g->sure || !g->base->rev[0] ? b : snap_get(g->under, b->id, 0);
    return u && !memcmp(u->h, b->h, 16) && !memcmp(u->q, b->q, 8);
}
/* an entry of ours that theirs hasn't got */
static int only_ours(Mg *g, const uint8_t *id, const XNode *e, const KSnapItem *so, const KSnapItem *b) {
    int gone = tomb(g->t, id) != NULL, same = as_was(b, so) && !past_grew(b, so) && !pending_on(g->o, id), trash = 0;
    if (b && same && gone && !surely(g, b)) b = NULL;        /* changed by that program and then gone: nothing says the change was seen */
    if (b && same && (g->sure || gone)) { g->out->deleted++; return 0; }        /* they took it away, and it was as it was */
    if (gone && !same && as_was(snap_get(g->last, id, 0), so)) b = NULL;        /* nothing of ours in it since that one: the same doubt */
    if (!b && gone) {                                        /* they deleted a version of it, nobody knows which: ours goes to the Trash, and it is told */
        trash = !g->keep;
    }
    XNode *p = trash ? their_bin(g) : same_group(g, e->parent, 0), *c;
    if (!p && !trash) return -1;
    if (!p) p = kdbxw_top(g->t);
    if (!(c = kdbxw_copy_into(g->t, p, g->o, e)) || idx_add(&g->xt, id, c)) return -1;
    if (trash && p == kdbxw_top(g->t)) {
        char name[120];
        kept_name(g->t, "c", "trash", name, sizeof name);
        if (kdbxw_recycle(g->t, c, name[0] ? name : "Recycle Bin", g->now)) return -1;
        g->bt = bin_group(g->t, &g->xt);
        if (!g->bt) g->bt = c->parent;
    } else if (trash && kdbxw_time_set(c, "LocationChanged", g->now)) return -1;
    XNode *q;
    while ((q = tomb(g->t, id))) kdbxw_drop(q);
    g->out->touched = 1;
    if (trash) return in_bin(so->p) ? 0 : conflict(g, id, KC_DELETED_THERE, 1, NULL);
    if (same) g->out->back++;
    else if (gone && g->keep) return in_bin(so->p) ? 0 : conflict(g, id, KC_DELETED_THERE, 1, NULL);
    else if (b && !in_bin(so->p) && conflict(g, id, KC_DELETED_THERE, 1, NULL)) return -1;
    return alive(g, id, !in_bin(so->p) && !same, 0);
}

static int in_both(Mg *g, const uint8_t *id, const XNode *e, XNode *m, const KSnapItem *so, const KSnapItem *st, const KSnapItem *b) {
    int fo = as_was(b, so), ft = as_was(b, st);
    int theirs_only = b && g->sure && !memcmp(b->h, so->h, 16) && !memcmp(b->q, so->q, 8);      /* nothing of ours that they hadn't seen */
    int same = !memcmp(so->h, st->h, 16), who = 0, asked = 0;
    if (!same) {
        if (!(b && g->sure && (fo || ft))) who = later(g, e, m);
        if (!who && b && fo != ft && (ft || surely(g, b))) who = fo ? -1 : 1;
        if (!who) {
            int64_t x = kdbxw_time(e, "LastModificationTime"), y = kdbxw_time(m, "LastModificationTime");
            who = x != y ? (x > y ? 1 : -1) : memcmp(so->h, st->h, 16) > 0 ? 1 : -1;      /* another computer that merges the same two answers the same */
            asked = memcmp(so->l, st->l, 16) != 0;
            if (!asked) {                                    /* only what nobody here knows is different: the one that has it */
                int xo = memcmp(so->h, so->l, 16) != 0, xt = memcmp(st->h, st->l, 16) != 0;
                if (xo && xt) asked = 1; else who = xo ? 1 : -1;
            }
        }
    }
    if (who > 0) {
        XNode *c = kdbxw_copy_into(g->t, m->parent, g->o, e);
        static const char *const stays[] = { "LocationChanged", NULL };
        if (!c) return -1;
        /* where it is, is decided below */
        const char *pp = xml_text(xml_child(m, "PreviousParentGroup")), *lc = xml_text(xml_child(xml_child(m, "Times"), stays[0]));
        XNode *own = xml_child(c, "PreviousParentGroup");
        if (own) kdbxw_drop(own);
        if ((pp[0] && kdbxw_child_set(c, "PreviousParentGroup", pp)) || (lc[0] && xml_child(c, "Times") && kdbxw_child_set(xml_child(c, "Times"), stays[0], lc))) return -1;
        if (past_join(g, c, g->t, m, 1)) return -1;
        idx_replace(&g->xt, m, c);
        m = c;
        g->out->touched = 1;
        if (fo) g->out->back++;
    } else {
        if (who < 0 && !asked) g->out->changed++;
        if (!theirs_only && past_join(g, m, g->o, e, !same)) return -1;
    }
    if (asked && conflict(g, id, KC_BOTH, who > 0, who > 0 ? st->h : so->h)) return -1;
    if (g->keep && in_bin(so->p) && !in_bin(st->p)) {        /* it is in the Trash of ours: it stays where it is, and whether it goes there is asked */
        g->out->touched = 1;
        if (conflict(g, id, KC_DELETED_HERE, 0, NULL)) return -1;
    } else if (memcmp(so->p, st->p, 16)) {
        XNode *was = m->parent;
        uint8_t p[16];
        int ours = place_ours(g, e, m, so, st, b);
        group_key(g->t, g->bt, was, p);                      /* it may be there already, with its group */
        if (ours && memcmp(p, so->p, 16) && move_to(g, m, e->parent, kdbxw_time(e, "LocationChanged"))) return -1;
        group_key(g->t, g->bt, m->parent, p);
        if (in_bin(p) && !in_bin(ours ? so->p : st->p)) {    /* that group is in the bin now. Who put it there didn't put this one */
            group_key(g->t, g->bt, was, p);
            if (ours && !in_bin(st->p) && !in_bin(p)) { if (kdbxw_move(m, was, g->now)) return -1; g->out->touched = 1; }
            else if (alive(g, id, ours, !ours)) return -1;
        }
    }
    return alive(g, id, !in_bin(so->p) && !same && (b ? !fo : who > 0 || asked), !in_bin(st->p) && !same && (b ? !ft : who < 0 || asked));
}

/* an entry of theirs that ours hasn't got */
static int only_theirs(Mg *g, const KSnapItem *st, const KSnapItem *b) {
    XNode *m = idx_get(&g->xt, st->id, "Entry");
    int gone = tomb(g->o, st->id) != NULL;
    if (!m) return 0;
    if (b) {
        if (!memcmp(b->h, st->h, 16) && !past_grew(b, st) && !pending_on(g->t, st->id)) { g->out->touched = 1; return idx_delete(&g->xt, g->t, m, g->now); }
        return in_bin(st->p) ? 0 : conflict(g, st->id, KC_DELETED_HERE, 0, NULL) || alive(g, st->id, 0, 1) ? -1 : 0;
    }
    if (gone && g->keep && !in_bin(st->p)) {
        g->out->touched = 1;
        return conflict(g, st->id, KC_DELETED_HERE, 0, NULL) || alive(g, st->id, 0, 1) ? -1 : 0;
    }
    if (gone && !in_bin(st->p)) {                            /* a version of it was deleted here once, and another one comes: to the Trash, not lost */
        char name[120];
        XNode *p = their_bin(g);
        g->out->touched = 1;
        if (conflict(g, st->id, KC_DELETED_HERE, 0, NULL)) return -1;
        if (p) return kdbxw_move(m, p, g->now);
        kept_name(g->t, "c", "trash", name, sizeof name);
        if (kdbxw_recycle(g->t, m, name[0] ? name : "Recycle Bin", g->now)) return -1;
        g->bt = m->parent;
        return 0;
    }
    if (!gone) g->out->added++;
    return alive(g, st->id, 0, !gone && !in_bin(st->p));
}

/* the group of theirs, as it is now, with that place */
static XNode *group_at(const Mg *g, XNode *p, const uint8_t at[16]) {
    uint8_t k[16];
    XNode *r = NULL;
    group_key(g->t, g->bt, p, k);
    if (!memcmp(k, at, 16)) return p;
    for (int i = 0; i < p->nkids && !r; i++) if (is(p->kids[i], "Group") && p->kids[i] != g->bt) r = group_at(g, p->kids[i], at);
    return r;
}
/* What one side was working on isn't in the Trash because the other one put it, or its category, there: back where it was, or in the
 * general category. */
static int rescue(Mg *g) {
    for (int i = 0; i < g->nal; i++) {
        const Alive *a = &g->al[i];
        XNode *n = idx_get(&g->xt, a->id, "Entry"), *to;
        uint8_t p[16];
        if (!n) continue;
        group_key(g->t, g->bt, n->parent, p);
        if (!in_bin(p)) continue;
        const KSnapItem *was = snap_get(a->ours ? &g->so : &g->st, a->id, 0);
        to = was && !in_bin(was->p) ? group_at(g, kdbxw_top(g->t), was->p) : NULL;
        if (!to && !(to = cat_find(kdbxw_top(g->t), g->bt, "general"))) {
            char name[200];
            kept_name(g->t, "c", "general", name, sizeof name);
            if (!(to = kdbxw_group_add(kdbxw_top(g->t), name[0] ? name : "General", NULL, g->now)) || kdbxw_custom_set(to, CATEGORY, "{\"id\":\"general\"}") ||
                (kdbxw_uuid(to, p) || idx_add(&g->xt, p, to))) return -1;
        }
        g->out->touched = 1;
        if (kdbxw_move(n, to, g->now) || conflict(g, a->id, a->ours ? KC_DELETED_THERE : KC_DELETED_HERE, a->ours, NULL)) return -1;
    }
    return 0;
}

/* the categories we took away, once nothing is in them */
static int drop_groups(Mg *g) {
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; g->base && i < g->base->n; i++) {
            const KSnapItem *b = &g->base->v[i], *st = b->group ? snap_get(&g->st, b->id, 1) : NULL;
            if (!st || idx_get(&g->xo, b->id, "Group") || memcmp(st->h, b->h, 16)) continue;
            XNode *m = idx_get(&g->xt, b->id, "Group");
            int full = !m || m == kdbxw_top(g->t) || m == g->bt;
            for (int k = 0; !full && k < m->nkids; k++) full = is(m->kids[k], "Entry") || is(m->kids[k], "Group");
            if (full) continue;
            if (idx_delete(&g->xt, g->t, m, g->now)) return -1;
            g->out->touched = again = 1;
        }
    }
    return 0;
}

static int icon_used(const XNode *n, const char *icon) {
    if (is(n, "CustomIconUUID") && !strcmp(xml_text(n), icon)) return 1;
    for (int i = 0; i < n->nkids; i++) if (icon_used(n->kids[i], icon)) return 1;
    return 0;
}

void kmap_look(const char *meta, KLook *l) {
    Vj j;
    memset(l, 0, sizeof *l);
    if (!meta || vj_parse(&j, meta, strlen(meta))) return;
    vj_getsbuf(&j, 0, "color", l->color, sizeof l->color);
    vj_getsbuf(&j, 0, "icon", l->icon, sizeof l->icon);
    double t = vj_getn(&j, 0, "named", 0);
    l->times = t >= 0 && t < 1e9 ? (int)t : 0;
    vj_free(&j);
}
char *kmap_look_put(const char *meta, const KLook *l) {
    static const char *const mine[] = { "color", "icon", "named", NULL };
    Vj j;
    VjB b;
    if (vj_parse(&j, meta, strlen(meta))) return NULL;
    vb_init(&b);
    vb_open(&b, '{');
    for (int k = 1; vj_type(&j, 0) == VJ_OBJ && k < j.t[0].next; k = j.t[k + 1].next) {
        char *name = vj_str(&j, k);
        int s = j.t[k + 1].type == VJ_STR;
        if (name && !one_of(name, mine)) { vb_sep(&b); vb_rawn(&b, j.s + j.t[k].start - 1, j.t[k].end - j.t[k].start + 2); vb_raw(&b, ":"); vb_rawn(&b, j.s + j.t[k + 1].start - s, j.t[k + 1].end - j.t[k + 1].start + (size_t)(2 * s)); }
        sm_free(name);
    }
    if (l->color[0]) vb_ks(&b, "color", l->color);
    if (l->icon[0]) vb_ks(&b, "icon", l->icon);
    if (l->times) vb_ki(&b, "named", l->times);
    vb_close(&b, '}');
    vj_free(&j);
    if (b.oom) { vb_free(&b); return NULL; }
    return b.p;
}

/* tags ours has and theirs doesn't, after theirs */
static char *tags_both(const char *t, const char *o) {
    Vj a, b;
    VjB r;
    if (vj_parse(&a, t, strlen(t))) return NULL;
    if (vj_parse(&b, o, strlen(o))) { vj_free(&a); return NULL; }
    vb_init(&r);
    vb_open(&r, '[');
    int na = vj_type(&a, 0) == VJ_ARR ? a.t[0].count : 0, nb = vj_type(&b, 0) == VJ_ARR ? b.t[0].count : 0;
    for (int i = 0, k = 1; i < na; i++, k = a.t[k].next) { int s = a.t[k].type == VJ_STR; vb_sep(&r); vb_rawn(&r, a.s + a.t[k].start - s, a.t[k].end - a.t[k].start + (size_t)(2 * s)); }
    for (int i = 0, k = 1; i < nb; i++, k = b.t[k].next) {
        int have = 0, s = b.t[k].type == VJ_STR;
        char *n = s ? vj_str(&b, k) : vj_gets(&b, k, "name");
        for (int q = 0, m = 1; q < na && !have; q++, m = a.t[m].next) { char *w = a.t[m].type == VJ_STR ? vj_str(&a, m) : vj_gets(&a, m, "name"); have = seq(n, w); sm_free(w); }
        sm_free(n);
        if (!have) { vb_sep(&r); vb_rawn(&r, b.s + b.t[k].start - s, b.t[k].end - b.t[k].start + (size_t)(2 * s)); }
    }
    vb_close(&r, ']');
    vj_free(&a);
    vj_free(&b);
    if (r.oom) { vb_free(&r); return NULL; }
    return r.p;
}

static int merge_meta(Mg *g) {
    static const char *const not_these[] = { "CustomData", "CustomIcons", "Binaries", "RecycleBinUUID", "HeaderHash", NULL };
    XNode *mt = kdbxw_meta(g->t), *mo = kdbxw_meta(g->o);
    for (int i = 0; i < 3; i++) {
        const char *o = kdbxw_custom(mo, META3[i]), *t = kdbxw_custom(mt, META3[i]);
        if (!o || seq(o, t) || (g->flip && !g->base && t && i != 1) || (g->base && !memcmp(g->base->mh[i], g->so.mh[i], 16) && (g->sure || t))) continue;
        char *both = i == 1 && t && !(g->base && !memcmp(g->base->mh[i], g->st.mh[i], 16)) ? tags_both(t, o) : NULL;
        if (i == 0) {                                        /* how it looks: that of the one it was changed in more times */
            KLook lo, lt;
            const char *name = xml_text(xml_child(mo, "DatabaseName"));
            kmap_look(o, &lo);
            kmap_look(t, &lt);
            if (lt.times > lo.times && !(both = kmap_look_put(o, &lt))) return -1;
            if (lo.times > lt.times && !seq(name, xml_text(xml_child(mt, "DatabaseName"))) &&
                (kdbxw_child_set(mt, "DatabaseName", name) || kdbxw_time_set(mt, "DatabaseNameChanged", g->now))) return -1;
        }
        int bad = kdbxw_custom_set(mt, META3[i], both ? both : o);
        sm_free(both);
        if (bad) return -1;
        g->out->touched = 1;
    }
    /* the pictures of what came from ours */
    const XNode *io = xml_child(mo, "CustomIcons");
    for (int i = 0; io && i < io->nkids; i++) {
        const char *u = xml_text(xml_child(io->kids[i], "UUID"));
        XNode *it = xml_child(mt, "CustomIcons");
        int have = !u[0];
        for (int k = 0; it && k < it->nkids; k++) have |= !strcmp(xml_text(xml_child(it->kids[k], "UUID")), u);
        if (have || !icon_used(kdbxw_top(g->t), u)) continue;
        if (!it) { if (kdbxw_child_set(mt, "CustomIcons", "")) return -1; it = xml_child(mt, "CustomIcons"); }
        if (!it || !kdbxw_copy_into(g->t, it, g->o, io->kids[i])) return -1;
        g->out->touched = 1;
    }
    /* What another program put in the file and theirs hasn't seen. If they had, they took it away */
    if (!(g->base && g->sure)) {
        for (int i = 0; mo && i < mo->nkids; i++) {
            if (one_of(mo->kids[i]->name, not_these) || !says(mo->kids[i]) || xml_child(mt, mo->kids[i]->name)) continue;
            if (!kdbxw_copy_into(g->t, mt, g->o, mo->kids[i])) return -1;
            g->out->touched = 1;
        }
        const XNode *cd = xml_child(mo, "CustomData");
        for (int i = 0; cd && i < cd->nkids; i++) {
            const char *k = xml_text(xml_child(cd->kids[i], "Key"));
            if (!k[0] || !strncmp(k, "LordOS_", 7) || !strcmp(k, "_LAST_MODIFIED") || kdbxw_custom(mt, k)) continue;
            if (kdbxw_custom_set(mt, k, xml_text(xml_child(cd->kids[i], "Value")))) return -1;
            g->out->touched = 1;
        }
    }
    /* what was deleted here, so that a third computer doesn't bring it back */
    const XNode *l = xml_child(xml_child(g->o->root, "Root"), "DeletedObjects");
    XNode *r = xml_child(g->t->root, "Root"), *to = xml_child(r, "DeletedObjects");
    for (int i = 0; l && r && i < l->nkids; i++) {
        uint8_t u[16];
        if (kdbxw_uuid(l->kids[i], u) || idx_get(&g->xt, u, "Entry") || idx_get(&g->xt, u, "Group") || tomb(g->t, u)) continue;
        if (!to) { if (kdbxw_child_set(r, "DeletedObjects", "")) return -1; to = xml_child(r, "DeletedObjects"); }
        if (!to || !kdbxw_copy_into(g->t, to, g->o, l->kids[i])) return -1;
        g->out->touched = 1;
    }
    return 0;
}

/* what is asked, in the file; the pasts, as long as it says; and the marks of both */
static int merge_end(Mg *g) {
    KConflict *v = NULL, *w = NULL;
    char mark[REVS_MAX][17];
    int seen = revs_of(g->o, mark) && kmap_seen(g->t, mark[0]);      /* what isn't asked any more was decided there */
    int nv = cf_read(g->t, &v), nw = g->out->touched && !seen ? cf_read(g->o, &w) : 0, n = 0, bad = 0;
    KConflict *a = sm_alloc(sizeof *a * (size_t)(nv + nw + g->out->n + 1));
    if (!a) bad = 1;
    for (int s = 0; s < 3 && !bad; s++) {                    /* the ones of now first: they know who has which */
        const KConflict *c = s == 0 ? g->out->v : s == 1 ? v : w;
        for (int i = 0, m = s == 0 ? g->out->n : s == 1 ? nv : nw; i < m; i++) {
            int have = 0;
            for (int q = 0; q < n; q++) have |= kmap_conflict_is(&a[q], &c[i]);
            if (!have) a[n++] = c[i];
        }
    }
    if (!bad && (n != nv || g->out->n)) { bad = cf_write(g->t, a, n); g->out->touched = 1; }
    for (int i = 0; i < g->xt.n && !bad && g->out->touched; i++) if (g->xt.v[i].n && is(g->xt.v[i].n, "Entry")) {
        const KSnapItem *so = snap_get(&g->so, g->xt.v[i].id, 0);
        if (so) past_trim(g->t, g->xt.v[i].n, a, n);         /* the ones ours doesn't have weren't touched */
    }
    sm_free(v); sm_free(w); sm_free(a);
    if (bad || !g->out->touched) return bad ? -1 : 0;
    char rt[REVS_MAX][17], ro[REVS_MAX][17], r[REVS_MAX][17];
    int nt = revs_of(g->t, rt), no = revs_of(g->o, ro), c = 0;
    for (int i = 0; i < nt || i < no; i++) for (int s = 0; s < 2; s++) {
        const char *x = s ? (i < nt ? rt[i] : NULL) : i < no ? ro[i] : NULL;
        int have = !x || c == REVS_MAX;
        for (int q = 0; q < c && !have; q++) have = !strcmp(r[q], x);
        if (!have) memcpy(r[c++], x, 17);
    }
    uint8_t none[16] = { 0 };                                /* the contents are nobody's yet: the save that follows says */
    return c ? revs_set(g->t, none, r, c) : 0;
}

static int kmap_merge_all(Mg *g) {
    if (!kdbxw_meta(g->t) && kdbxw_child_set(g->t->root, "Meta", "")) return -1;       /* one that is missing is an empty one */
    if (idx_make(&g->xt, g->t) || idx_make(&g->xo, g->o) || ksnap_take(&g->st, g->t) || ksnap_take(&g->so, g->o)) return -1;
    g->bt = bin_group(g->t, &g->xt);
    g->bo = bin_group(g->o, &g->xo);
    if (merge_groups(g)) return -1;
    for (int i = 0; i < g->xo.n; i++) {
        XNode *e = g->xo.v[i].n;
        const uint8_t *id = g->xo.v[i].id;
        if (!is(e, "Entry") || idx_get(&g->xo, id, "Entry") != e) continue;
        const KSnapItem *b = snap_get(g->base, id, 0), *so = snap_get(&g->so, id, 0), *st = snap_get(&g->st, id, 0);
        XNode *m = idx_get(&g->xt, id, "Entry");
        if (m && st ? in_both(g, id, e, m, so, st, b) : only_ours(g, id, e, so, b)) return -1;
    }
    for (int i = 0; i < g->st.n; i++) {
        const KSnapItem *st = &g->st.v[i];
        if (!st->group && !idx_get(&g->xo, st->id, "Entry") && only_theirs(g, st, snap_get(g->base, st->id, 0))) return -1;
    }
    return drop_groups(g) || rescue(g) || merge_meta(g) || kdbxw_loose_into(g->t, g->o) || merge_end(g) ? -1 : 0;
}
/* Has t seen what another program did between the save r (NULL: it isn't known) and the version e? No mark says; only what is in t:
 * 1, something of it is there, and nothing is as it was before. */
static int seen_too(const KdbxDoc *t, const KSnap *st, const KSnap *e, const KSnap *r) {
    int yes = 0;
    for (int i = 0; i < e->n; i++) {
        const KSnapItem *x = &e->v[i], *was = snap_get(r, x->id, x->group), *now = snap_get(st, x->id, x->group);
        int inside = !was || memcmp(was->h, x->h, 16), place = !was || memcmp(was->p, x->p, 16);
        if (!inside && !place) continue;
        if (!now) { if (tomb(t, x->id)) continue; return 0; }
        if (inside) {
            if (!memcmp(now->h, x->h, 16) || (!x->group && past_of(t, kdbxw_find(t, "Entry", x->id), x->h))) yes++;
            else if (!x->group || (was && !memcmp(was->h, now->h, 16))) return 0;
        }
        if (place) {
            if (!memcmp(now->p, x->p, 16)) yes++;
            else if (!was || !memcmp(now->p, was->p, 16)) return 0;
        }
    }
    for (int i = 0; r && i < r->n; i++) if (!snap_get(e, r->v[i].id, r->v[i].group)) {
        if (snap_get(st, r->v[i].id, r->v[i].group)) return 0;
        yes++;
    }
    return yes > 0;
}
/* The last version both come from: the newest that t has seen. One with another program's changes counts if t shows them. */
static int base_of(Mg *g, const KSnap *last, const KSnap *before, int n) {
    KSnap st = { 0 };
    int have = 0;
    for (int i = last ? -1 : 0; i < n && !g->base; i++) {
        const KSnap *s = i < 0 ? last : &before[i], *r = NULL;
        if (!kmap_seen(g->t, s->rev)) continue;
        if (!s->ext || !s->rev[0]) { g->base = s; break; }
        for (int k = i + 1; k < n && !r; k++) if (!before[k].ext && !strcmp(before[k].rev, s->rev)) r = &before[k];
        if (!have && ksnap_take(&st, g->t)) return -1;
        have = 1;
        if (seen_too(g->t, &st, s, r)) { g->base = s; g->under = r; }
        else if (!r && i < 0) g->base = s;                   /* nothing better is known: only its marks, so nothing is taken away for it (sure) */
        else if (!g->last) g->last = s;
    }
    ksnap_free(&st);
    return 0;
}
static int merged(Mg *g, const KSnap *last, const KSnap *before, int nbefore) {
    unsigned f = sm_failures();
    memset(g->out, 0, sizeof *g->out);
    int r = base_of(g, last, before, nbefore);
    g->sure = g->base && !g->base->ext;
    r = r || kmap_merge_all(g);
    sm_free(g->xt.v); sm_free(g->xo.v); sm_free(g->al);
    ksnap_free(&g->st); ksnap_free(&g->so);
    if (!r && f == sm_failures()) return 0;
    kmerge_free(g->out);
    return -1;
}
int kmap_merge(KdbxDoc *t, const KdbxDoc *o, const KSnap *last, const KSnap *before, int nbefore, int64_t now, KMerge *out) {
    Mg g = { .t = t, .o = o, .now = now, .out = out };
    return merged(&g, last, before, nbefore);
}
int kmap_join_said(KdbxDoc *t, const KdbxDoc *o, int64_t now, KMerge *out) {
    Mg g = { .t = t, .o = o, .now = now, .out = out, .keep = 1 };
    return merged(&g, NULL, NULL, 0);
}
int kmap_join(KdbxDoc *file, const KdbxDoc *copy, const KSnap *seen, int nseen, int64_t now, KMerge *out) {
    Mg g = { .t = file, .o = copy, .now = now, .out = out, .flip = 1 };
    const KSnap *b = NULL;
    for (int i = 0; i < nseen && !b; i++) if (!seen[i].ext && seen[i].rev[0] && kmap_seen(copy, seen[i].rev)) b = &seen[i];
    return merged(&g, NULL, b, b != NULL);
}

int kmap_swap(KdbxDoc *d, const uint8_t id[16], const uint8_t *other, int64_t now, uint8_t was[16]) {
    XNode *e = kdbxw_find(d, "Entry", id), *h = xml_child(e, "History"), *v = e && other ? past_of(d, e, other) : NULL;
    for (int i = h && !other ? h->nkids - 1 : -1; i >= 0 && !v; i--) if (is(h->kids[i], "Entry")) v = h->kids[i];
    if (!v) return -1;
    int at = 0;
    if (was) node_hash(d, e, was, NULL);
    while (h->kids[at] != v) at++;
    XNode *c = kdbxw_copy_into(d, e->parent, d, v);          /* the version chosen, in the entry's place */
    if (!c) return -1;
    kdbxw_drop(xml_child(c, "History"));
    /* its past: the same, with the one that was current instead of itself */
    XNode *past = kdbxw_copy_into(d, c, d, h);
    if (!past) { kdbxw_drop(c); return -1; }
    kdbxw_drop(past->kids[at]);
    const char *pp = xml_text(xml_child(e, "PreviousParentGroup")), *lc = xml_text(xml_child(xml_child(e, "Times"), "LocationChanged"));
    if (past_add(d, c, d, e) || kdbxw_time_set(c, "LastModificationTime", now) || (pp[0] && kdbxw_child_set(c, "PreviousParentGroup", pp)) ||
        (lc[0] && xml_child(c, "Times") && kdbxw_child_set(xml_child(c, "Times"), "LocationChanged", lc))) { kdbxw_drop(c); return -1; }
    kdbxw_drop(e);
    return 0;
}

char *kmap_past(const KdbxDoc *d, const uint8_t id[16], const uint8_t other[16]) {
    const XNode *v = past_of(d, kdbxw_find(d, "Entry", id), other);
    VEntry t;
    VjB b;
    if (!v) return NULL;
    vb_init(&b);
    version_of(v, &t);
    put_version(&b, v, &t, 1, 0);
    free_fields(&t);
    if (b.oom) { vb_free(&b); return NULL; }
    return b.p;
}

static int uuid_set(XNode *en, const char *t) {
    if (kdbxw_child_set(en, "UUID", t)) return -1;
    XNode *h = xml_child(en, "History");
    for (int i = 0; h && i < h->nkids; i++) if (is(h->kids[i], "Entry") && kdbxw_child_set(h->kids[i], "UUID", t)) return -1;
    return 0;
}

/* ---- two entries with one UUID ----
 * Another program's mistake: all that is done here goes by the UUID, so only the first was seen, and moving or deleting that one left the other with
 * the UUID of one that was deleted, or took the other away. The first keeps it, as in KeePass, and each of the rest gets one of its own, made of what
 * it has: the same in every computer and each time that the file is read, until it is saved with them. 0, or -1 without memory */
typedef struct { uint8_t id[16]; int at; XNode *n; } Twin;
static int twin_cmp(const void *a, const void *b) { const Twin *x = a, *y = b; int c = memcmp(x->id, y->id, 16); return c ? c : x->at < y->at ? -1 : x->at > y->at; }
int kmap_ids_once(KdbxDoc *d) {
    int again = 1, bad = 0;
    for (int pass = 0; again && !bad && pass < 4; pass++) {
        Idx x;
        memset(&x, 0, sizeof x);
        bad = idx_walk(&x, kdbxw_top(d));
        Twin *t = bad ? NULL : sm_alloc(sizeof *t * (size_t)(x.n + 1));
        int n = 0;
        for (int i = 0; t && i < x.n; i++) if (is(x.v[i].n, "Entry")) { memcpy(t[n].id, x.v[i].id, 16); t[n].at = i; t[n++].n = x.v[i].n; }
        if (n) qsort(t, (size_t)n, sizeof *t, twin_cmp);
        again = 0;
        for (int i = 1, k = 0; i < n && !bad; i++) {
            if (memcmp(t[i].id, t[i - 1].id, 16)) { k = 0; continue; }
            Hash h;
            uint8_t has[16], own[16];
            k++;
            node_hash(d, t[i].n, has, NULL);
            hstart(&h, "an id that two had");
            hb(&h, t[i].id, 16); hb(&h, has, 16); hb(&h, &k, sizeof k); hb(&h, &pass, sizeof pass);
            crypto_blake2b_final(&h.c, own);
            char *u = b64_encode(own, 16);
            bad = !u || uuid_set(t[i].n, u);
            sm_free(u);
            again = 1;
        }
        bad = bad || !t;
        sm_free(t);
        sm_free(x.v);
    }
    return bad ? -1 : 0;
}
int kmap_buried(const KdbxDoc *d, const uint8_t id[16]) { return tomb(d, id) != NULL; }

/* a field that says {REF:x@I:<32 hex digits>} takes its text from the entry with that UUID, of the same file; {REF:…} also by other fields */
static int ref_in(const char *s, size_t n, const uint8_t (*id)[16], int nid) {      /* 2: to one of these; 1: to something; 0 */
    int r = 0;
    for (size_t i = 0; n >= 5 && i <= n - 5; i++) {
        if (s[i] != '{' || strncasecmp(s + i, "{REF:", 5)) continue;
        r = r ? r : 1;
        if (n - i < 42 || s[i + 6] != '@' || (s[i + 7] | 32) != 'i' || s[i + 8] != ':' || s[i + 41] != '}') continue;
        char h[33];
        uint8_t u[16];
        memcpy(h, s + i + 9, 32);
        h[32] = 0;
        if (strspn(h, "0123456789abcdefABCDEF") != 32 || unhex(h, u)) continue;
        for (int k = 0; k < nid; k++) if (!memcmp(id[k], u, 16)) return 2;
    }
    return r;
}
int kmap_refs(const KdbxDoc *d, const uint8_t (*id)[16], int n, uint8_t (*by)[16], int cap, int *has) {
    Idx x;
    int got = 0;
    *has = 0;
    if (idx_make(&x, d)) return -1;
    const XNode *bin = bin_group(d, &x);
    for (int i = 0; i < x.n; i++) {
        const XNode *e = x.v[i].n, *p = e;
        int own = 0, to = 0;
        if (!is(e, "Entry")) continue;
        while (p && p != bin) p = p->parent;
        if (p) continue;                                     /* in the Trash */
        for (int k = 0; k < n; k++) own |= !memcmp(id[k], x.v[i].id, 16);
        for (int k = 0; k < e->nkids; k++) {
            const XNode *v = is(e->kids[k], "String") ? xml_child(e->kids[k], "Value") : NULL;
            int r = v && v->tlen ? ref_in(v->text, v->tlen, id, n) : 0;
            if (r > to) to = r;
        }
        *has += own && to;
        if (own || to < 2) continue;
        if (got < cap) memcpy(by[got], x.v[i].id, 16);
        got++;
    }
    sm_free(x.v);
    return got;
}

/* ================= one item to another vault (docs/PASSWORDS-VAULTS.md 6) ================= */

static int icon_too(KdbxDoc *to, const KdbxDoc *from, const XNode *en) {
    const XNode *io = xml_child(kdbxw_meta(from), "CustomIcons");
    XNode *m = kdbxw_meta(to), *it = xml_child(m, "CustomIcons");
    for (int i = 0; io && i < io->nkids; i++) {
        const char *u = xml_text(xml_child(io->kids[i], "UUID"));
        int have = !u[0];
        for (int k = 0; it && k < it->nkids; k++) have |= !strcmp(xml_text(xml_child(it->kids[k], "UUID")), u);
        if (have || !icon_used(en, u)) continue;
        if (!it) { if (kdbxw_child_set(m, "CustomIcons", "")) return -1; it = xml_child(m, "CustomIcons"); }
        if (!it || !kdbxw_copy_into(to, it, from, io->kids[i])) return -1;
    }
    return 0;
}

static const char *cat_name(const XNode *g) { return xml_text(xml_child(g, "Name")); }

/* The group for what comes from group g of the other file: the same category, if it is one everybody has; the person's own one with
 * that name; or, asked to make it (the parcel), one like it. "general" when there is none. */
static XNode *cat_like(KdbxDoc *to, GCats *ct, const GCats *cf, const XNode *g, int make, int64_t now) {
    const char *id = cat_of_group(cf, g);
    if (!id || system_cat(id)) id = "general";
    if (builtin(id)) return cat_group(to, ct, id, now);
    if (!make) {
        for (int i = 0; i < ct->n; i++) if (!builtin(ct->v[i].id) && !strcmp(cat_name(ct->v[i].g), cat_name(g))) return ct->v[i].g;
        return cat_group(to, ct, "general", now);
    }
    XNode *n = group_of_cat(ct, id);
    if (n) return n;
    char j[96];
    snprintf(j, sizeof j, "{\"id\":\"%s\"}", id);
    if (!(n = kdbxw_group_add(kdbxw_top(to), cat_name(g)[0] ? cat_name(g) : id, NULL, now))) return NULL;
    return kdbxw_custom_set(n, CATEGORY, j) || gcat_add(ct, n, id) ? NULL : n;
}

static int bring(KdbxDoc *to, GCats *ct, const Idx *xt, const KdbxDoc *from, const GCats *cf, const XNode *en, const uint8_t as[16], int make, int64_t now) {
    XNode *n, *h, *p;
    if (idx_get(xt, as, "Entry") || idx_get(xt, as, "Group")) return -1;
    XNode *g = cat_like(to, ct, cf, en->parent, make, now);
    if (!g || icon_too(to, from, en) || !(n = kdbxw_copy_into(to, g, from, en))) return -1;
    char *t = b64_encode(as, 16);
    int bad = !t || uuid_set(n, t) || (!make && kdbxw_time_set(n, "LocationChanged", now));
    sm_free(t);
    if ((p = xml_child(n, "PreviousParentGroup"))) kdbxw_drop(p);          /* a group of the other file */
    h = xml_child(n, "History");
    for (int i = 0; h && i < h->nkids; i++) if ((p = xml_child(h->kids[i], "PreviousParentGroup"))) kdbxw_drop(p);
    if (bad) kdbxw_drop(n);
    return bad ? -1 : 0;
}

int kmap_bring(KdbxDoc *to, const KdbxDoc *from, const uint8_t (*id)[16], const uint8_t (*as)[16], int n, int make, int64_t now) {
    Idx xt, xf;
    GCats ct, cf;
    VModel mt, mf;
    unsigned f = sm_failures();
    if (load_all(&mt, to, &xt, &ct)) return -1;
    if (load_all(&mf, from, &xf, &cf)) { vm_free(&mt); sm_free(xt.v); sm_free(ct.v); return -1; }
    int done = 0, bad = f != sm_failures();
    for (; done < n && !bad; done++) {
        const XNode *en = idx_get(&xf, id[done], "Entry");
        if (!en || !en->parent || bring(to, &ct, &xt, from, &cf, en, as[done], make, now)) bad = 1;
    }
    if (bad) for (int i = 0; i < n; i++) if (!idx_get(&xt, as[i], "Entry")) { XNode *x = kdbxw_find(to, "Entry", as[i]); if (x) kdbxw_drop(x); }
    vm_free(&mt); vm_free(&mf);
    sm_free(xt.v); sm_free(xf.v); sm_free(ct.v); sm_free(cf.v);
    return bad ? -1 : 0;
}

/* ---- what the document has of an item and the model (vmodel.h) doesn't: another program's, and ours only to keep ----
 * Every child of the entry is looked at, and what isn't known to be in the model counts as left out. Not looked at: how many times it
 * was used and when last (Times), and in which order things are written. */
typedef struct { uint8_t h[16]; unsigned what; } Extra;
typedef struct { Extra *v; int n, cap, bad; } Extras;
static void extra(Extras *x, Hash *h, unsigned what) {
    uint8_t o[16];
    crypto_blake2b_final(&h->c, o);
    if (x->n == x->cap) {
        int cap = x->cap ? 2 * x->cap : 32;
        Extra *v = sm_realloc(x->v, sizeof *v * (size_t)cap);
        if (!v) { x->bad = 1; return; }
        x->v = v;
        x->cap = cap;
    }
    memcpy(x->v[x->n].h, o, 16);
    x->v[x->n++].what = what;
}
static int extra_in(const Extras *x, const Extra *e) { for (int i = 0; i < x->n; i++) if (!memcmp(x->v[i].h, e->h, 16)) return 1; return 0; }

static void hash_bin(Hash *h, const KdbxDoc *d, const XNode *k) {
    int b = kdbxw_bin_of(d, k);
    hstart(h, "B"); hs(h, xml_text(xml_child(k, "Key")));
    if (b >= 0) hb(h, d->bins[b].data, d->bins[b].len);
}
static int same_tag_set(const XNode *a, const XNode *b) {
    int na, nb;
    char **va = split_tags(xml_text(xml_child(a, "Tags")), &na), **vb = split_tags(xml_text(xml_child(b, "Tags")), &nb);
    char *x = join_sorted(va, na), *y = join_sorted(vb, nb);
    int r = x && y && !strcmp(x, y);
    sm_free(x); sm_free(y);
    free_strs(va, na); free_strs(vb, nb);
    return r;
}
/* en itself; now: the entry it is a past version of, or NULL */
static void extras_of(const KdbxDoc *d, const XNode *en, const XNode *now, Extras *x) {
    static const char *const in_model[] = { "UUID", "History", "PreviousParentGroup", NULL }, *const titles[] = { "Title", "Notes", NULL };
    static const char *const times[] = { "CreationTime", "LastModificationTime", "LastAccessTime", "LocationChanged", "UsageCount", "Expires", "ExpiryTime", NULL };
    static const char *const plain[] = { "0", "48", "49", "43", NULL };
    Hash h;
    Vj j, *it = item_of(en, &j);
    VEntry t;
    Srcs src = { 0 };
    int pk = 0, natt = 0;
    memset(&t, 0, sizeof t);
    if (read_fields(en, it, &t, &pk, &src)) x->bad = 1;
    for (int i = 0; i < en->nkids && !x->bad; i++) {
        const XNode *k = en->kids[i];
        if (one_of(k->name, in_model)) continue;
        if (is(k, "String")) {
            const char *key = xml_text(xml_child(k, "Key"));
            const XNode *v = xml_child(k, "Value");
            int shown = 0;
            for (int q = 0; q < src.n && !shown; q++) {
                shown = src.v[q].s == k;
                for (const char *const *w = family_of(src.v[q].way); w && *w && !shown; w++) shown = !strcmp(*w, key) && str_node(en, key) == k;
            }
            if (shown || (one_of(key, titles) && str_node(en, key) == k) || !v || !v->tlen) continue;
            hstart(&h, "S"); hs(&h, key); hb(&h, v->text, v->tlen);
            extra(x, &h, !strncmp(key, "KPEX_", 5) ? KMAP_PASSKEY : KMAP_FIELDS);
        } else if (is(k, "Binary")) {
            int in = kdbxw_bin_of(d, k) >= 0 && xml_text(xml_child(k, "Key"))[0] && natt++ < 256;
            hash_bin(&h, d, k);
            if (now && in) {                                 /* the model has the attachments of now: of a version, only the ones that are there too */
                uint8_t a[16], b[16];
                Hash g = h;
                crypto_blake2b_final(&g.c, a);
                in = 0;
                for (int q = 0; q < now->nkids && !in; q++) if (is(now->kids[q], "Binary")) { hash_bin(&g, d, now->kids[q]); crypto_blake2b_final(&g.c, b); in = !memcmp(a, b, 16); }
            }
            if (!in) extra(x, &h, KMAP_OTHER);
        } else if (is(k, "Tags")) {
            if (now && !same_tag_set(en, now)) { hstart(&h, "T"); hs(&h, xml_text(k)); extra(x, &h, KMAP_OTHER); }
        } else if (is(k, "Times")) {
            if (is_true(xml_text(xml_child(k, "Expires")))) { hstart(&h, "E"); hs(&h, xml_text(xml_child(k, "ExpiryTime"))); extra(x, &h, KMAP_EXPIRES); }
            for (int q = 0; q < k->nkids; q++) if (!one_of(k->kids[q]->name, times) && says(k->kids[q])) { hstart(&h, "U"); hash_tree(&h, k->kids[q]); extra(x, &h, KMAP_OTHER); }
        } else if (is(k, "CustomData")) for (int q = 0; q < k->nkids; q++) {
            const char *ck = xml_text(xml_child(k->kids[q], "Key")), *cv = xml_text(xml_child(k->kids[q], "Value"));
            if (!strcmp(ck, "_LAST_MODIFIED") || (it && !strcmp(ck, ITEM))) continue;
            hstart(&h, "C"); hs(&h, ck); hs(&h, cv); extra(x, &h, KMAP_OTHER);
        } else if (is(k, "IconID") || is(k, "CustomIconUUID") || is(k, "ForegroundColor") || is(k, "BackgroundColor")) {
            if (!k->tlen || (is(k, "IconID") && one_of(k->text, plain)) || !strcmp(k->text, "AAAAAAAAAAAAAAAAAAAAAA==")) continue;
            hstart(&h, "N"); hs(&h, k->name); hs(&h, k->text);
            const XNode *ci = is(k, "CustomIconUUID") ? xml_child(kdbxw_meta(d), "CustomIcons") : NULL;
            for (int q = 0; ci && q < ci->nkids; q++) if (!strcmp(xml_text(xml_child(ci->kids[q], "UUID")), k->text)) hs(&h, xml_text(xml_child(ci->kids[q], "Data")));      /* the picture */
            extra(x, &h, KMAP_ICON);
        } else if (is(k, "AutoType")) {
            for (int q = 0; q < k->nkids; q++) {
                const XNode *a = k->kids[q];
                if (!says(a) || (is(a, "Enabled") && is_true(xml_text(a))) || (is(a, "DataTransferObfuscation") && !strcmp(xml_text(a), "0"))) continue;
                hstart(&h, "A"); hash_tree(&h, a); extra(x, &h, KMAP_OTHER);
            }
        } else if (says(k) && !(is(k, "QualityCheck") && is_true(xml_text(k)))) { hstart(&h, "U"); hash_tree(&h, k); extra(x, &h, KMAP_OTHER); }
    }
    srcs_free(&src);
    free_fields(&t);
    if (it) vj_free(it);
}

int kmap_rest(const KdbxDoc *d, const uint8_t id[16], uint8_t out[16], unsigned *what) {
    const XNode *en = kdbxw_find(d, "Entry", id), *p = en ? xml_child(en, "History") : NULL;
    Extras x = { 0 };
    Sum s = { { 0, 0 } };
    Hash h;
    unsigned w = 0;
    if (!en) return -1;
    extras_of(d, en, NULL, &x);
    for (int i = 0; i < x.n; i++) { w |= x.v[i].what; hstart(&h, "now"); hb(&h, x.v[i].h, 16); sum_add(&s, &h); }
    int seen = 0;
    for (int i = p ? p->nkids - 1 : -1; i >= 0 && !x.bad; i--) if (is(p->kids[i], "Entry")) {
        const XNode *v = p->kids[i];
        Extras y = { 0 };
        extras_of(d, v, en, &y);
        for (int k = 0; k < y.n; k++) if (!extra_in(&x, &y.v[k])) {        /* what the one of now has too isn't lost with a version */
            w |= y.v[k].what == KMAP_PASSKEY ? KMAP_PASSKEY : KMAP_PAST;
            hstart(&h, "past"); hb(&h, &(int64_t){ kdbxw_time(v, "LastModificationTime") }, 8); hb(&h, y.v[k].h, 16); sum_add(&s, &h);
        }
        if (++seen > HIST_SHOW) {                            /* and older than the ones the model is given */
            uint8_t o[16];
            node_hash(d, v, o, NULL);
            w |= KMAP_PAST;
            hstart(&h, "older"); hb(&h, &(int64_t){ kdbxw_time(v, "LastModificationTime") }, 8); hb(&h, o, 16); sum_add(&s, &h);
        }
        x.bad |= y.bad;
        sm_free(y.v);
    }
    int bad = x.bad;
    sm_free(x.v);
    memcpy(out, s.v, 16);
    if (what) *what = w;
    return bad ? -1 : 0;
}

/* everything of an item that is the person's: not its id, nor the category it is in. rest: kmap_rest's, or NULL: nothing is left out */
int kmap_sum(const uint8_t key[32], const VEntry *e, const uint8_t rest[16], KmapGet get, void *ctx, uint8_t out[16]) {
    static const uint8_t none[16];
    Hash h;
    crypto_blake2b_keyed_init(&h.c, 16, key, 32);
    hb(&h, rest ? rest : none, 16);
    const char *t[] = { e->title, e->notes, e->hist, e->x };
    for (int i = 0; i < 4; i++) hs(&h, t[i] ? t[i] : "");
    int64_t v[] = { e->fav, e->arch, e->rotate, e->created, e->modified, e->pwch, e->nf, e->ntags, e->natt };
    hb(&h, v, sizeof v);
    for (int i = 0; i < e->nf; i++) { const char *f[] = { e->f[i].k, e->f[i].t, e->f[i].l, e->f[i].v }; for (int k = 0; k < 4; k++) hs(&h, f[k] ? f[k] : ""); }
    for (int i = 0; i < e->ntags; i++) hs(&h, e->tags[i]);
    int bad = 0;
    for (int i = 0; i < e->natt && !bad; i++) {
        size_t n = 0;
        void *drop = NULL;
        const uint8_t *p = get(ctx, &e->att[i], &n, &drop);
        bad = !p;
        hs(&h, e->att[i].name ? e->att[i].name : "");
        if (p) hb(&h, p, n);
        sm_free(drop);
    }
    crypto_blake2b_final(&h.c, out);
    return bad ? -1 : 0;
}
