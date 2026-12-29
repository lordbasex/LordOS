/* kdbxw.c — KDBX writer and its read-write document (see kdbxw.h). */
#include "kdbxw.h"
#include "kdfgate.h"
#include "smem.h"
#include "twofish.h"
#include "vcrypto.h"
#include "vjson.h"
#include "vstb.h"
#include "../pkg/crypto.h"

#include <monocypher.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

size_t kdbxw_max_plain = 256u << 20;

#define MAX_DEPTH 255                   /* the reader's (xmlmini.c) is 256, counting the innermost */
#define MAX_NODES (4l * 1024 * 1024)
#define MAX_ATTRS 64
#define MAX_BINS  100000
#define BLOCK     (1024u * 1024)
#define EPOCH     62135596800ll         /* seconds from 0001-01-01 to 1970-01-01 */

static const uint8_t SIG[8] = { 0x03, 0xd9, 0xa2, 0x9a, 0x67, 0xfb, 0x4b, 0xb5 };
static const uint8_t U_CIPHER[3][16] = {
    { 0x31,0xc1,0xf2,0xe6,0xbf,0x71,0x43,0x50,0xbe,0x58,0x05,0x21,0x6a,0xfc,0x5a,0xff },      /* KDBX_AES256 */
    { 0xd6,0x03,0x8a,0x2b,0x8b,0x6f,0x4c,0xb5,0xa5,0x24,0x33,0x9a,0x31,0xdb,0xb5,0x9a },      /* KDBX_CHACHA20 */
    { 0xad,0x68,0xf2,0x9f,0x57,0x6f,0x4b,0xb9,0xa3,0x6a,0xd4,0x7a,0xf9,0x65,0x34,0x6c } };    /* KDBX_TWOFISH */
static const uint8_t U_KDF[3][16] = {
    { 0xc9,0xd9,0xf3,0x9a,0x62,0x8a,0x44,0x60,0xbf,0x74,0x0d,0x08,0xc1,0x8a,0x4f,0xea },
    { 0xef,0x63,0x6d,0xdf,0x8c,0x29,0x44,0x4b,0x91,0xf7,0xa9,0xa4,0x03,0xe3,0x0a,0x0c },
    { 0x9e,0x29,0x8b,0x19,0x56,0xdb,0x47,0x73,0xb2,0x3d,0xfc,0x3e,0xc6,0xf0,0xa1,0xe6 } };

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void wr64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static int fail(char *err, size_t n, const char *code) { if (err && n) snprintf(err, n, "%s", code); return -1; }

/* ---- a buffer in the arena ---- */

typedef struct { uint8_t *p; size_t n, cap, max; const char *bad; } Buf;

static void put(Buf *b, const void *p, size_t n) {
    if (b->bad || !n) return;
    if (n > b->max - b->n) { b->bad = "too-big"; return; }
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + n) c *= 2;
        uint8_t *q = sm_realloc(b->p, c);
        if (!q) { b->bad = "memory"; return; }
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->n, p, n);
    b->n += n;
}
static void puts0(Buf *b, const char *s) { put(b, s, strlen(s)); }
static void put8(Buf *b, uint8_t v) { put(b, &v, 1); }
static void put32(Buf *b, uint32_t v) { uint8_t t[4]; wr32(t, v); put(b, t, 4); }
/* a field of either header: id, size, value */
static void put_field(Buf *b, uint8_t id, const void *v, size_t n) {
    if (n > 0x7fffffff) { b->bad = "too-big"; return; }
    put8(b, id);
    put32(b, (uint32_t)n);
    put(b, v, n);
}
static void put_item(Buf *b, uint8_t type, const char *name, const void *v, size_t n) {
    put8(b, type);
    put32(b, (uint32_t)strlen(name));
    puts0(b, name);
    put32(b, (uint32_t)n);
    put(b, v, n);
}

/* ---- what XML can carry ---- */

/* Valid UTF-8 made only of XML 1.0's characters */
static int text_ok(const char *s, size_t n) {
    const uint8_t *p = (const uint8_t *)s;
    for (size_t i = 0; i < n;) {
        uint32_t c = p[i], cp;
        size_t k;
        if (c < 0x80) { if (c < 0x20 && c != 9 && c != 10 && c != 13) return 0; i++; continue; }
        if (c >= 0xc2 && c < 0xe0) { k = 1; cp = c & 0x1f; }
        else if (c >= 0xe0 && c < 0xf0) { k = 2; cp = c & 0x0f; }
        else if (c >= 0xf0 && c < 0xf5) { k = 3; cp = c & 0x07; }
        else return 0;
        if (k >= n - i) return 0;
        for (size_t j = 1; j <= k; j++) { if ((p[i + j] & 0xc0) != 0x80) return 0; cp = cp << 6 | (p[i + j] & 0x3f); }
        if ((k == 2 && cp < 0x800) || (k == 3 && cp < 0x10000) || cp > 0x10ffff) return 0;
        if ((cp >= 0xd800 && cp < 0xe000) || cp == 0xfffe || cp == 0xffff) return 0;
        i += k + 1;
    }
    return 1;
}

static int name_ok(const char *s) {
    if (!s || !*s || !text_ok(s, strlen(s))) return 0;
    for (const uint8_t *p = (const uint8_t *)s; *p; p++) {
        int c = *p, alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':' || c >= 0x80;
        if (!alpha && (p == (const uint8_t *)s || !((c >= '0' && c <= '9') || c == '-' || c == '.'))) return 0;
    }
    return 1;
}

static int is_true(const char *s) { return s && (!strcasecmp(s, "true") || !strcmp(s, "1")); }
static int is_ws(const char *s, size_t n) { for (size_t i = 0; i < n; i++) if (s[i] != ' ' && s[i] != '\t' && s[i] != '\n' && s[i] != '\r') return 0; return 1; }
static int named(const XNode *n, const char *name) { return n && n->name && !strcmp(n->name, name); }
static int is_prot(const XNode *n) { return is_true(xml_attr(n, "Protected")); }
/* the value of a String: the only place where text may turn protected */
static int is_strval(const XNode *n) { return named(n, "Value") && named(n->parent, "String"); }

/* ---- building the tree (nodes that xml_free takes) ---- */

static XNode *node_new(const char *name) {
    XNode *n = sm_alloc(sizeof *n);
    if (n && !(n->name = sm_strdup(name))) { sm_free(n); return NULL; }
    return n;
}

static int set_text(XNode *n, const char *s, size_t len) {
    char *t = sm_strndup(s, len);
    if (!t) return -1;
    xml_set_text(n, t, len);
    return 0;
}

static XAttr *attr_find(const XNode *n, const char *name) {
    for (int i = 0; i < n->nattrs; i++) if (!strcmp(n->attrs[i].name, name)) return &n->attrs[i];
    return NULL;
}

static int attr_set(XNode *n, const char *name, const char *value) {
    char *v = sm_strdup(value);
    if (!v) return -1;
    XAttr *a = attr_find(n, name);
    if (a) { sm_free(a->value); a->value = v; return 0; }
    XAttr *at = n->nattrs < MAX_ATTRS ? sm_realloc(n->attrs, sizeof(XAttr) * (size_t)(n->nattrs + 1)) : NULL;
    if (at) n->attrs = at;
    char *nm = at ? sm_strdup(name) : NULL;
    if (!nm) { sm_free(v); return -1; }
    at[n->nattrs].name = nm;
    at[n->nattrs++].value = v;
    return 0;
}

static void attr_del(XNode *n, const char *name) {
    XAttr *a = attr_find(n, name);
    if (!a) return;
    sm_free(a->name);
    sm_free(a->value);
    size_t i = (size_t)(a - n->attrs);
    memmove(a, a + 1, sizeof(XAttr) * ((size_t)n->nattrs - i - 1));
    n->nattrs--;
}

static int insert_at(XNode *p, XNode *n, int at) {
    if (p->nkids == p->cap) {
        int c = p->cap ? p->cap * 2 : 4;
        XNode **k = sm_realloc(p->kids, sizeof(XNode *) * (size_t)c);
        if (!k) return -1;
        p->kids = k;
        p->cap = c;
    }
    memmove(p->kids + at + 1, p->kids + at, sizeof(XNode *) * (size_t)(p->nkids - at));
    p->kids[at] = n;
    p->nkids++;
    n->parent = p;
    return 0;
}

/* Where a new child goes: the schema gives a group and an entry an order. Readers don't mind, but it costs nothing. */
static int rank(const char *name) {
    static const char *const order[] = { "UUID", "Name", "Notes", "IconID", "CustomIconUUID", "ForegroundColor", "BackgroundColor",
        "OverrideURL", "QualityCheck", "Tags", "PreviousParentGroup", "Times", "String", "Binary", "AutoType", "CustomData",
        "History", "Entry", "Group", NULL };
    int i = 0;
    while (order[i] && strcmp(order[i], name)) i++;
    return order[i] ? i : -1;
}

static int insert(XNode *p, XNode *n) {
    int at = p->nkids, r = rank(n->name);
    if (r >= 0 && (named(p, "Group") || named(p, "Entry")))
        while (at > 0 && rank(p->kids[at - 1]->name) > r) at--;
    return insert_at(p, n, at);
}

static void unlink_node(XNode *n) {
    XNode *p = n->parent;
    if (!p) return;
    for (int i = 0; i < p->nkids; i++) if (p->kids[i] == n) {
        memmove(p->kids + i, p->kids + i + 1, sizeof(XNode *) * (size_t)(p->nkids - i - 1));
        p->nkids--;
        break;
    }
    n->parent = NULL;
}

static void drop(XNode *n) { if (n) { unlink_node(n); xml_free(n); } }

/* a new child with text (NULL: none) */
static XNode *add(XNode *p, const char *name, const char *text) {
    XNode *n = p ? node_new(name) : NULL;
    if (!n) return NULL;
    if ((text && set_text(n, text, strlen(text))) || insert(p, n)) { xml_free(n); return NULL; }
    return n;
}

static XNode *child(XNode *p, const char *name) { XNode *c = xml_child(p, name); return c ? c : add(p, name, NULL); }

/* a copy without the child elements named skip */
static XNode *copy(const XNode *n, const char *skip) {
    XNode *c = node_new(n->name);
    if (!c) return NULL;
    if (n->text && set_text(c, n->text, n->tlen)) goto bad;
    for (int i = 0; i < n->nattrs; i++) if (attr_set(c, n->attrs[i].name, n->attrs[i].value ? n->attrs[i].value : "")) goto bad;
    for (int i = 0; i < n->nkids; i++) {
        if (skip && named(n->kids[i], skip)) continue;
        XNode *k = copy(n->kids[i], NULL);
        if (!k) goto bad;
        if (insert_at(c, k, c->nkids)) { xml_free(k); goto bad; }
    }
    return c;
bad:
    xml_free(c);
    return NULL;
}

int kdbxw_child_set(XNode *n, const char *name, const char *text) {
    if (!n || !name_ok(name) || !text || !text_ok(text, strlen(text))) return -1;
    XNode *c = xml_child(n, name);
    return c ? set_text(c, text, strlen(text)) : add(n, name, text) ? 0 : -1;
}

/* ---- identifiers and times ---- */

static int uuid_text(const uint8_t u[16], char out[25]) {
    char *s = b64_encode(u, 16);
    if (!s) return -1;
    snprintf(out, 25, "%s", s);
    sm_free(s);
    return 0;
}

static int uuid_of(const XNode *n, uint8_t out[16]) {
    const char *t = xml_text(n);
    size_t k = 0;
    uint8_t *b = *t && strlen(t) < 64 ? b64_decode(t, strlen(t), &k) : NULL;
    int ok = b && k == 16;
    if (ok) memcpy(out, b, 16);
    sm_free(b);
    return ok ? 0 : -1;
}

int kdbxw_uuid(const XNode *n, uint8_t out[16]) { return uuid_of(xml_child(n, "UUID"), out); }

static int64_t time_of(const char *t) {
    if (strchr(t, '-')) return imp_parse_iso(t);
    size_t k = 0;
    uint8_t *b = *t ? b64_decode(t, strlen(t), &k) : NULL;
    uint64_t v = b && k == 8 ? rd64(b) : 0;
    sm_free(b);
    return v > (uint64_t)EPOCH && v < 1ull << 62 ? (int64_t)v - EPOCH : 0;
}

static int time_text(int64_t t, char out[16]) {
    uint8_t b[8];
    if (t < -EPOCH || t > (int64_t)1 << 60) return -1;
    wr64(b, (uint64_t)(t + EPOCH));
    char *s = b64_encode(b, 8);
    if (!s) return -1;
    snprintf(out, 16, "%s", s);
    sm_free(s);
    return 0;
}

static XNode *times_of(XNode *n) { return named(n, "Group") || named(n, "Entry") ? child(n, "Times") : n; }

int64_t kdbxw_time(const XNode *n, const char *name) {
    if (named(n, "Group") || named(n, "Entry")) n = xml_child(n, "Times");
    return time_of(xml_text(xml_child(n, name)));
}

int kdbxw_time_set(XNode *n, const char *name, int64_t t) {
    char s[16];
    return !n || time_text(t, s) ? -1 : kdbxw_child_set(times_of(n), name, s);
}

static int new_times(XNode *n, int64_t now) {
    return kdbxw_time_set(n, "CreationTime", now) || kdbxw_time_set(n, "LastModificationTime", now) ||
           kdbxw_time_set(n, "LastAccessTime", now) || kdbxw_time_set(n, "ExpiryTime", now) ||
           kdbxw_child_set(times_of(n), "Expires", "False") || kdbxw_child_set(times_of(n), "UsageCount", "0") ||
           kdbxw_time_set(n, "LocationChanged", now) ? -1 : 0;
}

/* ---- groups and entries ---- */

XNode *kdbxw_meta(const KdbxDoc *d) { return xml_child(d->root, "Meta"); }
XNode *kdbxw_top(const KdbxDoc *d) { return xml_child(xml_child(d->root, "Root"), "Group"); }

static XNode *find_in(XNode *g, const char *kind, const uint8_t uuid[16]) {
    uint8_t u[16];
    if (named(g, kind) && !kdbxw_uuid(g, u) && !memcmp(u, uuid, 16)) return g;
    if (!named(g, "Group")) return NULL;                    /* an entry's history is not looked into */
    for (int i = 0; i < g->nkids; i++) {
        XNode *k = g->kids[i], *f = named(k, "Group") || named(k, "Entry") ? find_in(k, kind, uuid) : NULL;
        if (f) return f;
    }
    return NULL;
}

XNode *kdbxw_find(const KdbxDoc *d, const char *kind, const uint8_t uuid[16]) {
    XNode *t = kdbxw_top(d);
    return t ? find_in(t, kind, uuid) : NULL;
}

/* Levels above n, itself included; and below it. Groups stop at MAX_GROUPS so that what hangs from an entry still fits. */
#define MAX_GROUPS 200
static int depth(const XNode *n) { int k = 0; for (; n; n = n->parent) k++; return k; }
static int height(const XNode *n) {
    int m = 0;
    for (int i = 0; i < n->nkids; i++) { int h = height(n->kids[i]); if (h > m) m = h; }
    return m + 1;
}

static XNode *item_new(XNode *parent, const char *kind, const uint8_t uuid[16], int64_t now) {
    if (!strcmp(kind, "Group") && depth(parent) > MAX_GROUPS) return NULL;
    uint8_t u[16];
    char s[25];
    if (uuid) memcpy(u, uuid, 16);
    else if (vc_random(u, 16)) return NULL;
    XNode *n = uuid_text(u, s) ? NULL : add(parent, kind, NULL);
    if (n && (!add(n, "UUID", s) || new_times(n, now))) { drop(n); return NULL; }
    return n;
}

XNode *kdbxw_group_add(XNode *parent, const char *name, const uint8_t uuid[16], int64_t now) {
    if (!named(parent, "Group") && !named(parent, "Root")) return NULL;
    XNode *g = item_new(parent, "Group", uuid, now);
    if (g && (kdbxw_child_set(g, "Name", name) || kdbxw_child_set(g, "IconID", "48"))) { drop(g); return NULL; }
    return g;
}

XNode *kdbxw_entry_add(XNode *group, const uint8_t uuid[16], int64_t now) {
    if (!named(group, "Group")) return NULL;
    XNode *e = item_new(group, "Entry", uuid, now);
    if (e && kdbxw_child_set(e, "IconID", "0")) { drop(e); return NULL; }
    return e;
}

/* the String or Binary (or custom data Item) called key */
static XNode *keyed(const XNode *n, const char *kind, const char *key) {
    for (int i = 0; n && i < n->nkids; i++)
        if (named(n->kids[i], kind) && !strcmp(xml_text(xml_child(n->kids[i], "Key")), key)) return n->kids[i];
    return NULL;
}

const char *kdbxw_str(const XNode *e, const char *key, int *prot) {
    XNode *s = keyed(e, "String", key);
    return s ? kdbxw_str_value(s, prot) : NULL;
}
const char *kdbxw_str_value(const XNode *s, int *prot) {
    const XNode *v = xml_child(s, "Value");
    if (prot) *prot = v && is_prot(v);
    return xml_text(v);
}

int kdbxw_str_set(XNode *e, const char *key, const char *value, int prot) {
    if (!named(e, "Entry") || !key || !*key || !value || !text_ok(key, strlen(key))) return -1;
    XNode *old = keyed(e, "String", key), *s = node_new("String"), *v = NULL;
    if (!text_ok(value, strlen(value))) prot = 1;
    if (!s || !add(s, "Key", key) || !(v = add(s, "Value", value)) || (prot && attr_set(v, "Protected", "True"))) goto bad;
    if (old) {                                              /* in its place: the order is the person's */
        int i = 0;
        while (e->kids[i] != old) i++;
        e->kids[i] = s;
        s->parent = e;
        old->parent = NULL;
        xml_free(old);
        return 0;
    }
    if (!insert(e, s)) return 0;
bad:
    xml_free(s);
    return -1;
}

int kdbxw_str_del(XNode *e, const char *key) { XNode *s = keyed(e, "String", key); drop(s); return s != NULL; }

int kdbxw_tags_set(XNode *n, const char *const *tags, int ntags) {
    Buf b = { .max = 1u << 20 };
    for (int i = 0; i < ntags; i++) {
        if (!tags[i] || strpbrk(tags[i], ";,")) { sm_free(b.p); return -1; }
        if (i) put8(&b, ';');
        puts0(&b, tags[i]);
    }
    put8(&b, 0);
    int r = b.bad ? -1 : kdbxw_child_set(n, "Tags", (const char *)b.p);
    sm_free(b.p);
    return r;
}

const char *kdbxw_custom(const XNode *n, const char *key) {
    XNode *it = keyed(xml_child(n, "CustomData"), "Item", key);
    return it ? xml_text(xml_child(it, "Value")) : NULL;
}

int kdbxw_custom_set(XNode *n, const char *key, const char *value) {
    if (!n || !key || !text_ok(key, strlen(key))) return -1;
    XNode *it = keyed(xml_child(n, "CustomData"), "Item", key);
    if (!value) { drop(it); return 0; }
    if (it) return kdbxw_child_set(it, "Value", value);
    XNode *cd = text_ok(value, strlen(value)) ? child(n, "CustomData") : NULL;
    if (!cd || !(it = add(cd, "Item", NULL))) return -1;
    if (!add(it, "Key", key) || !add(it, "Value", value)) { drop(it); return -1; }
    return 0;
}

/* ---- attachments ---- */

static int bin_ref(const XNode *v) {
    const char *r = xml_attr(v, "Ref");
    if (!r || *r < '0' || *r > '9') return -1;
    char *end;
    long n = strtol(r, &end, 10);
    return *end || n > MAX_BINS ? -1 : (int)n;
}
static int is_binval(const XNode *n) { return named(n, "Value") && named(n->parent, "Binary"); }

static int set_ref(XNode *v, int i) { char t[16]; snprintf(t, sizeof t, "%d", i); return attr_set(v, "Ref", t); }

/* takes data (in smem) or frees it; the index, or -1 */
static int bin_push(KdbxDoc *d, uint8_t *data, size_t len, uint8_t flags) {
    if (!data) return -1;
    size_t need = sizeof(KdbxBin) * (size_t)(d->nbins + 1);
    KdbxBin *b = d->nbins >= MAX_BINS ? NULL : need <= sm_size(d->bins) ? d->bins : sm_realloc(d->bins, 2 * need);
    if (!b) { sm_free(data); return -1; }
    d->bins = b;
    b[d->nbins] = (KdbxBin){ flags, data, len, 0 };
    return d->nbins++;
}
/* the same, but the contents we already have aren't stored twice */
static int bin_add(KdbxDoc *d, uint8_t *data, size_t len, uint8_t flags) {
    for (int i = 0; data && i < d->nbins; i++)
        if (d->bins[i].len == len && d->bins[i].flags == flags && !memcmp(d->bins[i].data, data, len)) { sm_free(data); return i; }
    return bin_push(d, data, len, flags);
}

static void refs(const XNode *n, uint8_t *used, int nbins) {
    int r = is_binval(n) ? bin_ref(n) : -1;
    if (r >= 0 && r < nbins) used[r] = 1;
    for (int i = 0; i < n->nkids; i++) refs(n->kids[i], used, nbins);
}
/* Contents that came in the file with no entry using them stay in it: another program left them there, and LordOS doesn't know why. */
static int find_loose(KdbxDoc *d) {
    uint8_t *used = d->nbins ? sm_alloc((size_t)d->nbins) : NULL;
    if (!d->nbins) return 0;
    if (!used) return -1;
    memset(used, 0, (size_t)d->nbins);
    refs(d->root, used, d->nbins);
    for (int i = 0; i < d->nbins; i++) d->bins[i].loose = !used[i];
    sm_free(used);
    return 0;
}
static int bin_cmp(const void *a, const void *b) {
    const KdbxBin *p = a, *q = b;
    return p->len != q->len ? (p->len < q->len ? -1 : 1) : p->flags != q->flags ? p->flags - q->flags : memcmp(p->data, q->data, p->len);
}
int kdbxw_loose_into(KdbxDoc *d, const KdbxDoc *src) {
    int n = d->nbins, any = 0, bad = 0;
    for (int i = 0; i < src->nbins; i++) any |= src->bins[i].loose;
    if (!any) return 0;
    KdbxBin *have = sm_alloc(sizeof *have * (size_t)(n + 1));      /* what d has, in order: a file can bring many thousands */
    if (!have) return -1;
    if (n) { memcpy(have, d->bins, sizeof *have * (size_t)n); qsort(have, (size_t)n, sizeof *have, bin_cmp); }
    for (int i = 0; i < src->nbins && !bad; i++) if (src->bins[i].loose) {
        const KdbxBin *b = &src->bins[i];
        if (n && bsearch(b, have, (size_t)n, sizeof *have, bin_cmp)) continue;      /* it is there, for an entry or for nobody */
        uint8_t *c = sm_alloc(b->len ? b->len : 1);
        if (c && b->len) memcpy(c, b->data, b->len);
        int k = bin_push(d, c, b->len, b->flags);
        if (k < 0) bad = 1; else d->bins[k].loose = 1;
    }
    sm_free(have);
    return bad ? -1 : 0;
}
/* the next one no entry uses, from i on; nbins if there is none */
static int next_loose(const KdbxDoc *d, const uint8_t *used, int i) {
    while (i < d->nbins && (!d->bins[i].loose || used[i])) i++;
    return i;
}
static int same_bin(const KdbxBin *p, const KdbxBin *q) { return p->len == q->len && p->flags == q->flags && !memcmp(p->data, q->data, p->len); }
static int same_loose(const KdbxDoc *a, const KdbxDoc *b) {
    size_t na = (size_t)a->nbins, nb = (size_t)b->nbins, any = 0;
    for (size_t i = 0; i < na; i++) any |= a->bins[i].loose;
    for (size_t i = 0; i < nb; i++) any |= b->bins[i].loose;
    if (!any) return 1;
    uint8_t *u = sm_alloc(na + nb);
    if (!u) return 0;
    memset(u, 0, na + nb);
    refs(a->root, u, a->nbins);
    refs(b->root, u + na, b->nbins);
    int i = next_loose(a, u, 0), j = next_loose(b, u + na, 0);
    while (i < a->nbins && j < b->nbins && same_bin(&a->bins[i], &b->bins[j])) { i = next_loose(a, u, i + 1); j = next_loose(b, u + na, j + 1); }
    int same = i >= a->nbins && j >= b->nbins;
    sm_free(u);
    return same;
}

int kdbxw_bin(KdbxDoc *d, const uint8_t *data, size_t len, int prot) {
    if (len > kdbxw_max_plain) return -1;
    uint8_t *c = sm_alloc(len + 1);
    if (c && len) memcpy(c, data, len);
    return bin_add(d, c, len, prot ? 1 : 0);
}

int kdbxw_attach_bin(KdbxDoc *d, XNode *e, const char *name, int i) {
    if (!named(e, "Entry") || !name || !*name || !text_ok(name, strlen(name)) || i < 0 || i >= d->nbins) return -1;
    XNode *old = keyed(e, "Binary", name), *b = node_new("Binary"), *v;
    if (!b || !add(b, "Key", name) || !(v = add(b, "Value", NULL)) || set_ref(v, i) || insert(e, b)) { xml_free(b); return -1; }
    drop(old);
    return 0;
}

int kdbxw_attach(KdbxDoc *d, XNode *e, const char *name, const uint8_t *data, size_t len, int prot) {
    if (!named(e, "Entry") || !name || !*name || !text_ok(name, strlen(name))) return -1;
    return kdbxw_attach_bin(d, e, name, kdbxw_bin(d, data, len, prot));
}

int kdbxw_bin_of(const KdbxDoc *d, const XNode *b) {
    XNode *v = xml_child(b, "Value");
    int i = v ? bin_ref(v) : -1;
    return i < d->nbins ? i : -1;
}

int kdbxw_detach(XNode *e, const char *name) { XNode *b = keyed(e, "Binary", name); drop(b); return b != NULL; }

const KdbxBin *kdbxw_attachment(const KdbxDoc *d, const XNode *e, const char *name) {
    XNode *b = keyed(e, "Binary", name);
    int i = b ? bin_ref(xml_child(b, "Value")) : -1;
    return i >= 0 && i < d->nbins ? &d->bins[i] : NULL;
}

/* ---- history, moving, deleting ---- */

int kdbxw_history_push(XNode *e, int max) {
    if (!named(e, "Entry") || named(e->parent, "History")) return -1;
    XNode *c = max ? copy(e, "History") : NULL, *h = child(e, "History");
    if (!h || (max && (!c || insert_at(h, c, h->nkids)))) { xml_free(c); return -1; }
    int n = 0;
    for (int i = 0; i < h->nkids; i++) n += named(h->kids[i], "Entry");
    for (int i = 0; max >= 0 && n > max && i < h->nkids;)
        if (named(h->kids[i], "Entry")) { drop(h->kids[i]); n--; } else i++;
    return 0;
}

XNode *kdbxw_history_add(XNode *e, int64_t t) {
    XNode *h = named(e, "Entry") ? child(e, "History") : NULL, *id = xml_child(e, "UUID");
    XNode *v = h && id ? node_new("Entry") : NULL;
    if (!v) return NULL;
    if (!add(v, "UUID", xml_text(id)) || new_times(v, t) || insert_at(h, v, h->nkids)) { xml_free(v); return NULL; }
    return v;
}

static int import_bins(KdbxDoc *d, const KdbxDoc *src, XNode *n) {
    if (is_binval(n) && attr_find(n, "Ref")) {
        int i = bin_ref(n);
        const KdbxBin *b = i >= 0 && i < src->nbins ? &src->bins[i] : NULL;
        if (d != src && (!b || (i = kdbxw_bin(d, b->data, b->len, b->flags & 1)) < 0 || set_ref(n, i))) return -1;
    }
    for (int i = 0; i < n->nkids; i++) if (import_bins(d, src, n->kids[i])) return -1;
    return 0;
}

XNode *kdbxw_copy_into(KdbxDoc *d, XNode *parent, const KdbxDoc *src, const XNode *n) {
    XNode *c = parent && depth(parent) + height(n) <= MAX_DEPTH ? copy(n, NULL) : NULL;
    if (!c) return NULL;
    if (import_bins(d, src, c) || insert(parent, c)) { xml_free(c); return NULL; }
    return c;
}

void kdbxw_drop(XNode *n) { drop(n); }

int kdbxw_move(XNode *n, XNode *g, int64_t now) {
    XNode *from = n ? n->parent : NULL;
    if (!named(from, "Group") || !named(g, "Group") || (!named(n, "Entry") && !named(n, "Group"))) return -1;
    for (const XNode *p = g; p; p = p->parent) if (p == n) return -1;
    if (depth(g) + height(n) > MAX_DEPTH) return -1;
    XNode *id = xml_child(from, "UUID");
    if (kdbxw_time_set(n, "LocationChanged", now) || (id && kdbxw_child_set(n, "PreviousParentGroup", xml_text(id)))) return -1;
    int at = 0;
    while (from->kids[at] != n) at++;
    unlink_node(n);
    if (!insert(g, n)) return 0;
    insert_at(from, n, at);                                 /* there is room: it was here */
    return -1;
}

int kdbxw_recycle(KdbxDoc *d, XNode *n, const char *bin_name, int64_t now) {
    XNode *m = kdbxw_meta(d), *top = kdbxw_top(d), *bin = NULL;
    uint8_t u[16];
    char s[25];
    if (!m || !top || n == top) return -1;
    if (!uuid_of(xml_child(m, "RecycleBinUUID"), u)) bin = kdbxw_find(d, "Group", u);
    if (!bin) {
        if (!(bin = kdbxw_group_add(top, bin_name, NULL, now))) return -1;
        if (kdbxw_child_set(bin, "IconID", "43") || kdbxw_child_set(bin, "EnableAutoType", "false") ||
            kdbxw_child_set(bin, "EnableSearching", "false") || kdbxw_uuid(bin, u) || uuid_text(u, s) ||
            kdbxw_child_set(m, "RecycleBinUUID", s) || kdbxw_time_set(m, "RecycleBinChanged", now)) { drop(bin); return -1; }
    }
    return kdbxw_move(n, bin, now);
}

/* the DeletedObject of n and, for a group, of all it holds */
static int bury(XNode *list, const XNode *n, const char *when) {
    XNode *id = xml_child(n, "UUID"), *o = id ? add(list, "DeletedObject", NULL) : NULL;
    if (id && (!o || !add(o, "UUID", xml_text(id)) || !add(o, "DeletionTime", when))) return -1;
    for (int i = 0; named(n, "Group") && i < n->nkids; i++)
        if ((named(n->kids[i], "Group") || named(n->kids[i], "Entry")) && bury(list, n->kids[i], when)) return -1;
    return 0;
}

int kdbxw_delete(KdbxDoc *d, XNode *n, int64_t now) {
    char when[16];
    if (!n || !named(n->parent, "Group") || (!named(n, "Entry") && !named(n, "Group")) || time_text(now, when)) return -1;
    XNode *list = child(xml_child(d->root, "Root"), "DeletedObjects");
    if (!list) return -1;
    int had = list->nkids;
    if (bury(list, n, when)) { while (list->nkids > had) drop(list->kids[list->nkids - 1]); return -1; }
    drop(n);
    return 0;
}

/* ---- variant dictionaries ---- */

typedef struct { const uint8_t *start, *name, *v; size_t nlen, len; uint8_t type; } VdItem;

/* *p at an item; 1 read (p past it), 0 at the end, -1 invalid. A dictionary starts at byte 2, after its version. */
static int vd_next(const uint8_t *d, size_t n, size_t *p, VdItem *it) {
    size_t q = *p;
    if (n < 3 || d[1] != 1 || q >= n) return -1;
    it->start = d + q;
    it->type = d[q++];
    if (!it->type) return 0;
    if (n - q < 4) return -1;
    it->nlen = rd32(d + q); q += 4;
    if (it->nlen > n - q) return -1;
    it->name = d + q; q += it->nlen;
    if (n - q < 4) return -1;
    it->len = rd32(d + q); q += 4;
    if (it->len > n - q) return -1;
    it->v = d + q;
    *p = q + it->len;
    return 1;
}
static int vd_is(const VdItem *it, const char *name) { return it->nlen == strlen(name) && !memcmp(it->name, name, it->nlen); }

static int split_kdf(KdbxDoc *d, const uint8_t *k, size_t n) {
    static const char *const ours[] = { "$UUID", "S", "R", "I", "M", "P", "V", NULL };
    Buf x = { .max = 1u << 20 };
    size_t p = 2;
    VdItem it;
    int r;
    d->kdf = (KdbxKdf){ KDBX_KDF_AES, 0, 0, 1 };
    while ((r = vd_next(k, n, &p, &it)) == 1) {
        int own = 0;
        for (int i = 0; ours[i]; i++) own |= vd_is(&it, ours[i]);
        if (!own) put(&x, it.start, (size_t)(it.v + it.len - it.start));
        else if (vd_is(&it, "$UUID") && it.len == 16) { for (int a = 1; a < 3; a++) if (!memcmp(it.v, U_KDF[a], 16)) d->kdf.alg = a; }
        else if ((vd_is(&it, "R") || vd_is(&it, "I")) && it.len == 8) d->kdf.iter = rd64(it.v);
        else if (vd_is(&it, "M") && it.len == 8) d->kdf.mem_kib = rd64(it.v) / 1024;
        else if (vd_is(&it, "P") && it.len == 4) d->kdf.lanes = rd32(it.v);
    }
    d->kdfx = x.p;
    d->kdfxlen = x.n;
    return r < 0 || x.bad ? -1 : 0;
}

static KdbxFld *public_field(const KdbxDoc *d) {
    for (int i = 0; i < d->nouter; i++) if (d->outer[i].id == 12) return &d->outer[i];
    return NULL;
}

const uint8_t *kdbxw_public(const KdbxDoc *d, const char *name, size_t *len) {
    KdbxFld *f = public_field(d);
    const uint8_t *v = NULL;
    size_t p = 2;
    VdItem it;
    int r = f ? 1 : 0;
    while (f && (r = vd_next(f->v, f->len, &p, &it)) == 1)
        if (vd_is(&it, name) && it.type == 0x42) { v = it.v; *len = it.len; }
    return r < 0 ? NULL : v;
}

int kdbxw_kdf_of(const uint8_t *f, size_t n, KdbxKdf *k) {
    if (n < 12 || memcmp(f, SIG, 8) || (f[10] != 4 && f[10] != 3) || f[11]) return -1;
    const size_t hd = f[10] == 4 ? 5 : 3;
    for (size_t p = 12; n - p >= hd;) {
        uint8_t id = f[p];
        size_t sz = hd == 5 ? rd32(f + p + 1) : (size_t)f[p + 1] | (size_t)f[p + 2] << 8;
        p += hd;
        if (!id || sz > n - p) return -1;
        if (hd == 3 && id == 6 && sz == 8) { *k = (KdbxKdf){ KDBX_KDF_AES, rd64(f + p), 0, 1 }; return 0; }
        if (hd == 5 && id == 11) {
            KdbxDoc d;
            memset(&d, 0, sizeof d);
            int r = sz < 2 ? -1 : split_kdf(&d, f + p, sz);
            sm_free(d.kdfx);
            *k = d.kdf;
            return r;
        }
        p += sz;
    }
    return -1;
}

const uint8_t *kdbxw_public_of(const uint8_t *f, size_t n, const char *name, size_t *len) {
    if (n < 12 || memcmp(f, SIG, 8) || f[10] != 4 || f[11]) return NULL;
    for (size_t p = 12; n - p >= 5;) {
        uint8_t id = f[p];
        size_t sz = rd32(f + p + 1);
        p += 5;
        if (!id || sz > n - p) return NULL;
        if (id == 12) {
            KdbxFld one = { 12, (uint8_t *)f + p, sz };
            KdbxDoc d;
            memset(&d, 0, sizeof d);
            d.outer = &one;
            d.nouter = 1;
            return kdbxw_public(&d, name, len);
        }
        p += sz;
    }
    return NULL;
}

size_t kdbxw_header_len(const uint8_t *f, size_t n) {
    if (n < 12 || memcmp(f, SIG, 8) || f[10] != 4 || f[11]) return 0;
    for (size_t p = 12; n - p >= 5;) {
        uint8_t id = f[p];
        size_t sz = rd32(f + p + 1);
        p += 5;
        if (sz > n - p) return 0;
        p += sz;
        if (!id) return p;
    }
    return 0;
}

int kdbxw_public_set(KdbxDoc *d, const char *name, const uint8_t *v, size_t len) {
    KdbxFld *f = public_field(d);
    Buf b = { .max = 1u << 20 };
    put(&b, "\0\1", 2);
    size_t p = 2;
    VdItem it;
    int r = 0, kept = 0;
    while (f && (r = vd_next(f->v, f->len, &p, &it)) == 1)
        if (!vd_is(&it, name)) { put(&b, it.start, (size_t)(it.v + it.len - it.start)); kept++; }
    if (r < 0) { sm_free(b.p); return -1; }                 /* another program's, and we can't read it: not touched */
    if (v) put_item(&b, 0x42, name, v, len);
    put8(&b, 0);
    if (b.bad) { sm_free(b.p); return -1; }
    if (!f) {
        KdbxFld *n = v ? sm_realloc(d->outer, sizeof(KdbxFld) * (size_t)(d->nouter + 1)) : NULL;
        if (n) { d->outer = n; n[d->nouter++] = (KdbxFld){ 12, b.p, b.n }; return 0; }
        sm_free(b.p);
        return v ? -1 : 0;
    }
    sm_free(f->v);
    *f = (KdbxFld){ 12, b.p, b.n };
    if (!v && !kept) {                                      /* nothing left: no field */
        sm_free(f->v);
        size_t i = (size_t)(f - d->outer);
        memmove(f, f + 1, sizeof(KdbxFld) * ((size_t)d->nouter - i - 1));
        d->nouter--;
    }
    return 0;
}

/* ---- opening ---- */

/* What the attachments of one file may still take once inflated, all together; big: one didn't fit. */
typedef struct { size_t left; int big; } Room;

/* An attachment's bytes, wherever a file has them in its XML: base64 (or, protected, already the bytes) and perhaps gzip.
 * NULL with *lost: they can't be read; NULL without it: no memory, or no room left (room->big). */
static uint8_t *xml_bytes(const XNode *n, size_t *len, int *lost, Room *room) {
    uint8_t *raw;
    *len = n->tlen;
    *lost = 0;
    if (is_prot(n)) { if ((raw = sm_alloc(n->tlen + 1)) && n->tlen) memcpy(raw, n->text, n->tlen); }
    else {
        for (size_t i = 0; i < n->tlen; i++) {
            char c = n->text[i];
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || strchr("+/=-_ \t\r\n", c)) || !c) { *lost = 1; return NULL; }
        }
        raw = b64_decode(xml_text(n), n->tlen, len);
    }
    if (raw && is_true(xml_attr(n, "Compressed"))) {
        size_t size = vstb_gunzip_size(raw, *len);
        room->big = size > room->left;
        uint8_t *u = room->big ? NULL : vstb_gunzip(raw, *len, room->left, len);
        sm_free(raw);
        *lost = !u && !room->big;
        raw = u;
    }
    if (raw && *len > room->left) { room->big = 1; sm_free(raw); raw = NULL; }
    if (raw) room->left -= *len;
    return raw;
}

/* A 3.1 file's attachments: Meta/Binaries/Binary ID="n". (*ids)[n]: where that one is in bins, or -1. */
static int v3_bins(KdbxDoc *d, int **ids, Room *room) {
    XNode *bs = xml_child(kdbxw_meta(d), "Binaries");
    if (!(*ids = sm_alloc(sizeof(int) * (MAX_BINS + 1)))) return -1;
    for (int i = 0; i <= MAX_BINS; i++) (*ids)[i] = -1;
    for (int i = 0; bs && i < bs->nkids; i++) {
        XNode *b = bs->kids[i];
        const char *id = xml_attr(b, "ID");
        long n = id && *id >= '0' && *id <= '9' ? strtol(id, NULL, 10) : -1;
        if (n < 0 || n > MAX_BINS || (*ids)[n] >= 0) continue;
        size_t len;
        int lost;
        uint8_t *raw = xml_bytes(b, &len, &lost, room);
        if (lost) continue;                                 /* fix_refs says so */
        if (((*ids)[n] = bin_push(d, raw, len, is_prot(b) ? 1 : 0)) < 0) return -1;
    }
    drop(bs);
    return 0;
}

/* Attachments: every one ends up as a valid Ref. ids: a 3.1 file's, NULL otherwise. */
static int fix_refs(KdbxDoc *d, XNode *n, const int *ids, Room *room) {
    if (is_binval(n)) {
        if (attr_find(n, "Ref")) {
            int r = bin_ref(n), i = r < 0 ? -1 : ids ? ids[r] : r < d->nbins ? r : -1;
            if (i < 0) { d->notes |= KDBXW_LOST_REF; i = bin_push(d, sm_alloc(1), 0, 0); }
            if (i < 0 || set_ref(n, i)) return -1;
        } else {                                            /* the contents right here */
            size_t len;
            int lost;
            uint8_t *raw = xml_bytes(n, &len, &lost, room);
            if (lost) { d->notes |= KDBXW_LOST_REF; raw = sm_alloc(1); len = 0; }
            int i = bin_push(d, raw, len, is_prot(n) ? 1 : 0);
            if (i < 0 || set_ref(n, i)) return -1;
            attr_del(n, "Protected");
            attr_del(n, "Compressed");
            xml_set_text(n, NULL, 0);
        }
    }
    for (int i = 0; i < n->nkids; i++) if (fix_refs(d, n->kids[i], ids, room)) return -1;
    return 0;
}

static int is_date(const XNode *n) {
    size_t l = strlen(n->name);
    return !n->nkids && n->text && ((l > 4 && !strcmp(n->name + l - 4, "Time")) || (l > 7 && !strcmp(n->name + l - 7, "Changed")));
}

/* a date as 3.1 has it, from what 4.x has (years 1 to 9999). -1: that text isn't one */
static int v3_date(const XNode *n, char out[24]) {
    char back[16];
    size_t k = 0;
    if (n->tlen != 12 || is_prot(n)) return -1;
    uint8_t *b = b64_decode(n->text, 12, &k);
    uint64_t v = b && k == 8 ? rd64(b) : ~0ull;
    sm_free(b);
    if (v >= 315537897600ull || time_text((int64_t)v - EPOCH, back) || strcmp(back, n->text)) return -1;
    int64_t days = (int64_t)(v / 86400), sec = (int64_t)(v % 86400);
    int64_t z = days + 306, era = z / 146097, doe = z % 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;      /* from 0000-03-01 */
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, day = doy - (153 * mp + 2) / 5 + 1, mon = mp < 10 ? mp + 3 : mp - 9;
    snprintf(out, 24, "%04d-%02d-%02dT%02d:%02d:%02dZ", (int)((yoe + era * 400 + (mon <= 2)) % 10000), (int)mon % 100, (int)day % 100, (int)(sec / 3600) % 100, (int)(sec / 60 % 60), (int)(sec % 60));
    return 0;
}

/* a 3.1 file's dates are text; 4.x wants them as a number */
static int v3_times(XNode *n) {
    if (is_date(n) && strchr(n->text, '-')) {
        int y, mo, d, h, mi, se, k = 0, whole = n->tlen == 20 && sscanf(n->text, "%4d-%2d-%2dT%2d:%2d:%2dZ%n", &y, &mo, &d, &h, &mi, &se, &k) == 6 && k == 20;
        int64_t t = whole ? 0 : imp_parse_iso(n->text);
        char s[16], again[24];
        if (whole && y >= 1 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31 && h >= 0 && h < 24 && mi >= 0 && mi < 60 && se >= 0 && se < 60) {      /* any year: some programs write the first */
            int64_t yy = y - (mo <= 2), era = yy / 400, yoe = yy % 400, doy = (153 * (mo > 2 ? mo - 3 : mo + 9) + 2) / 5 + d - 1;
            t = (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 306) * 86400 + h * 3600 + mi * 60 + se - EPOCH;
        } else whole = 0;
        if ((t || whole) && t >= -EPOCH) {
            char *was = sm_strndup(n->text, n->tlen);
            int bad = !was || time_text(t, s) || set_text(n, s, strlen(s)) || (whole && (v3_date(n, again) || strcmp(again, was)) && set_text(n, was, strlen(was)));      /* the 31st of a month without one: as it is */
            sm_free(was);
            if (bad) return -1;
        }
    }
    for (int i = 0; i < n->nkids; i++) if (v3_times(n->kids[i])) return -1;
    return 0;
}

/* ---- what LordOS notes in an entry, in a 3.1 file ----
 *
 * 3.1 has no custom data in groups and entries, nor the group an entry came from. KeePassXC keeps them there all the same, but it
 * writes the whole file as 4.x the next time it saves it, and whoever reads only 3.1 loses it. So there they go in the file's own custom
 * data, which 3.1 does have, one item for each: "LordOS_In:<uuid>:<when>:<which>:<name>" (when: "now", or the date of a version
 * of its past; which: the first with that uuid and date is 0). They are back in their place in memory when the file is opened, of
 * whatever version: KeePass turns a 3.1 file into 4.0 and keeps them where they were. */

#define IN "LordOS_In:"
#define PREV "PreviousParentGroup"
#define NOW_ INT64_MIN

typedef struct { XNode *n; uint8_t id[16]; int64_t t; int at, which; } Place;
typedef struct { Place *v; int n, cap; } Places;

static int places_add(Places *p, XNode *n) {
    char s[25];
    uint8_t u[16];
    XNode *id = named(n, "Entry") || named(n, "Group") ? xml_child(n, "UUID") : NULL;
    if (id && !uuid_of(id, u) && !uuid_text(u, s) && !strcmp(s, xml_text(id))) {
        if (p->n == p->cap) {
            Place *v = sm_realloc(p->v, sizeof *v * (size_t)(p->cap ? p->cap * 2 : 64));
            if (!v) return -1;
            p->v = v;
            p->cap = p->cap ? p->cap * 2 : 64;
        }
        Place *q = &p->v[p->n];
        *q = (Place){ .n = n, .t = named(n->parent, "History") ? kdbxw_time(n, "LastModificationTime") : NOW_, .at = p->n };
        memcpy(q->id, u, 16);
        p->n++;
    }
    for (int i = 0; i < n->nkids; i++) if (places_add(p, n->kids[i])) return -1;
    return 0;
}
static int place_same(const Place *a, const Place *b) { int c = memcmp(a->id, b->id, 16); return c ? c : a->t < b->t ? -1 : a->t > b->t; }
static int place_cmp(const void *a, const void *b) { int c = place_same(a, b); return c ? c : ((const Place *)a)->at - ((const Place *)b)->at; }
static int place_which(const void *a, const void *b) { int c = place_same(a, b); return c ? c : ((const Place *)a)->which - ((const Place *)b)->which; }
static int place_at(const void *a, const void *b) { return ((const Place *)a)->at - ((const Place *)b)->at; }

/* Every group, entry and version that can be named, sorted by what names it. Only what hangs from Root: an entry anywhere else isn't
 * one, and those inside the notes themselves would go with them while they are being put back. emit() keeps to the same. */
static XNode *tree_of(const KdbxDoc *d) { return xml_child(d->root, "Root"); }
static int places(const KdbxDoc *d, Places *p) {
    memset(p, 0, sizeof *p);
    if (tree_of(d) && places_add(p, tree_of(d))) { sm_free(p->v); memset(p, 0, sizeof *p); return -1; }
    if (p->n > 1) qsort(p->v, (size_t)p->n, sizeof *p->v, place_cmp);
    for (int i = 1; i < p->n; i++) if (!place_same(&p->v[i], &p->v[i - 1])) p->v[i].which = p->v[i - 1].which + 1;
    return 0;
}

static int is_plain(const XNode *n) { return !n->nattrs && !n->nkids; }
/* an item with nothing but a name that starts like this and a value */
static int is_note(const XNode *it, const char *start) {
    return named(it, "Item") && !it->nattrs && it->nkids == 2 && named(it->kids[0], "Key") && named(it->kids[1], "Value") && is_plain(it->kids[0]) && is_plain(it->kids[1]) &&
           !strncmp(xml_text(it->kids[0]), start, strlen(start)) && is_ws(it->text, it->text ? it->tlen : 0);
}
/* An item of ours in the custom data of an entry or a group. One of a kind: two with the same name can't be told apart later. We
 * keep two or three there; where there are more than a few nothing is moved, and nobody makes us compare them all. */
static int is_ours(const XNode *i) {
    const XNode *cd = i->parent;
    if (cd->nkids > 64) return 0;
    for (int k = 0; k < cd->nkids; k++) if (cd->kids[k] != i && !strcmp(xml_text(xml_child(cd->kids[k], "Key")), xml_text(xml_child(i, "Key")))) return 0;
    return is_note(i, "LordOS_");
}
static int count(const XNode *n, const char *name) { int c = 0; for (int i = 0; i < n->nkids; i++) c += named(n->kids[i], name); return c; }
/* its custom data, if all of it is ours: then not even the element is in the entry */
static XNode *all_ours(const XNode *n) {
    XNode *cd = xml_child(n, "CustomData");
    if (!cd || cd->nattrs || !cd->nkids || !is_ws(cd->text, cd->text ? cd->tlen : 0) || count(n, "CustomData") > 1) return NULL;
    for (int i = 0; i < cd->nkids; i++) if (!is_ours(cd->kids[i])) return NULL;
    return cd;
}
static XNode *prev_group(const XNode *n) { XNode *p = xml_child(n, PREV); return p && is_plain(p) && p->tlen && count(n, PREV) == 1 ? p : NULL; }

/* The tree as it will be when it is read back: what goes apart, in the places put_back gives it. */
static int lift_order(KdbxDoc *d, Places *p) {
    XNode *m = kdbxw_meta(d);
    int any = 0;
    if (!m && !(m = node_new("Meta"))) return -1;
    if (!m->parent && insert_at(d->root, m, 0)) { xml_free(m); return -1; }
    if (places(d, p)) return -1;
    if (p->n > 1) qsort(p->v, (size_t)p->n, sizeof *p->v, place_at);
    for (int i = 0; i < p->n; i++) {
        XNode *n = p->v[i].n, *cd = xml_child(n, "CustomData"), *whole = all_ours(n), *prev = prev_group(n);
        for (int k = 0, left = cd ? cd->nkids : 0; left > 0; left--) {
            XNode *it = cd->kids[k];
            if (is_ours(it)) { any = 1; unlink_node(it); insert_at(cd, it, cd->nkids); } else k++;
        }
        if (whole) unlink_node(whole);
        if (prev) { any = 1; unlink_node(prev); }
        if (whole) insert(n, whole);                        /* there is room: they were there */
        if (prev) insert(n, prev);
    }
    XNode *mc = xml_child(m, "CustomData");
    if (any && mc && !mc->nkids) drop(mc);
    for (int i = 0; i < d->nbins; i++) d->bins[i].flags &= 1;
    return 0;
}

/* "<uuid>:<when>:<which>:<name>": the name, or NULL */
static const char *in_key(const char *k, Place *p) {
    size_t n = 0;
    if (strlen(k) < 30 || k[24] != ':') return NULL;
    uint8_t *b = b64_decode(k, 24, &n);
    int ok = b && n == 16;
    if (ok) memcpy(p->id, b, 16);
    sm_free(b);
    k += 25;
    char *end = (char *)k;
    if (!strncmp(k, "now:", 4)) { p->t = NOW_; k += 4; }
    else { p->t = strtoll(k, &end, 10); if (end == k || *end != ':') return NULL; k = end + 1; }
    long w = strtol(k, &end, 10);
    if (!ok || end == k || *end != ':' || w < 0 || w > 1000000) return NULL;
    p->which = (int)w;
    return end + 1;
}

static int put_back(KdbxDoc *d) {
    XNode *m = kdbxw_meta(d);
    Places p = { 0 };
    int any = 0, r = 0;
    for (int c = 0; m && c < m->nkids; c++) for (int i = 0; named(m->kids[c], "CustomData") && i < m->kids[c]->nkids && !any; i++) any = is_note(m->kids[c]->kids[i], IN);
    if (!any) return 0;
    if (places(d, &p)) return -1;
    /* first they are all read, and nothing is freed while the places are in use; then they go. There should be one CustomData, and
     * nobody checks it */
    for (int c = 0; c < m->nkids; c++) for (int i = 0; named(m->kids[c], "CustomData") && i < m->kids[c]->nkids && !r; i++) {
        const XNode *it = m->kids[c]->kids[i];
        Place w, *at = NULL;
        if (!is_note(it, IN)) continue;
        const char *name = in_key(xml_text(it->kids[0]) + strlen(IN), &w), *v = xml_text(it->kids[1]);
        if (name && p.n) at = bsearch(&w, p.v, (size_t)p.n, sizeof *p.v, place_which);
        if (at && !strcmp(name, PREV)) { if (!xml_child(at->n, PREV)) r = !add(at->n, PREV, v); }
        else if (at && !strncmp(name, "LordOS_", 7) && !kdbxw_custom(at->n, name)) r = kdbxw_custom_set(at->n, name, v) != 0;
    }
    sm_free(p.v);
    for (int c = m->nkids - 1; c >= 0 && !r; c--) {
        XNode *cd = m->kids[c];
        int kept = 0, n = named(cd, "CustomData") ? cd->nkids : 0;
        for (int i = 0; i < n; i++) {
            XNode *it = cd->kids[i];
            if (!is_note(it, IN)) { cd->kids[kept++] = it; continue; }
            it->parent = NULL;
            xml_free(it);
        }
        if (kept == n) continue;
        cd->nkids = kept;
        if (!kept) drop(cd);
    }
    return r ? -1 : 0;
}

/* NULL if the tree can be written, otherwise why not. depth: of n, the root being 1. */
static const char *check(const XNode *n, int depth, long *nodes) {
    if (depth > MAX_DEPTH) return "too-deep";
    if (++*nodes > MAX_NODES) return "too-big";
    if (!name_ok(n->name) || n->nattrs > MAX_ATTRS) return "bad-text";
    for (int i = 0; i < n->nattrs; i++) {
        if (!name_ok(n->attrs[i].name) || (n->attrs[i].value && !text_ok(n->attrs[i].value, strlen(n->attrs[i].value)))) return "bad-text";
        for (int k = 0; k < i; k++) if (!strcmp(n->attrs[i].name, n->attrs[k].name)) return "bad-text";
    }
    if (n->tlen && !is_prot(n) && !is_strval(n) && !text_ok(n->text, n->tlen)) return "bad-text";
    for (int i = 0; i < n->nkids; i++) { const char *e = check(n->kids[i], depth + 1, nodes); if (e) return e; }
    return NULL;
}

static const char *header(const KdbxDoc *d, int minor, const uint8_t *salt, size_t saltlen, Buf *b, size_t *kdf, size_t *kdflen, const uint8_t **seed, const uint8_t **iv);

static void again_from(KdbxDoc *d, const uint8_t *k, size_t n, const uint8_t comp[32]);
static int open_known(KdbxDoc *d, const uint8_t *data, size_t len, const uint8_t comp[32], const uint8_t *known, char *err, size_t errn) {
    KdbxRaw r;
    memset(d, 0, sizeof *d);
    if (kdbx_read_raw(data, len, comp, known, &r, err, errn)) return -1;
    if ((d->tk = sm_alloc(32))) memcpy(d->tk, r.tk, 32);
    sm_wipe(r.tk, sizeof r.tk);
    d->root = r.root;
    d->bins = r.bins; d->nbins = r.nbins;
    d->outer = r.outer; d->nouter = r.nouter;
    d->inner = r.inner; d->ninner = r.ninner;
    d->cipher = r.cipher;
    d->gzip = r.gzip;
    d->major = r.major;
    d->minor = r.minor;
    int *ids = NULL, bad = 0;
    Room room = { kdbxw_max_plain, 0 };
    if (r.major == 4) {
        if (r.minor > 1) d->notes |= KDBXW_NEWER;
        bad = split_kdf(d, r.kdf, r.kdflen);
        if (!bad && d->tk) again_from(d, r.kdf, r.kdflen, comp);
    } else {
        d->notes |= KDBXW_WAS_V3;
        d->kdf = (KdbxKdf){ KDBX_KDF_AES, r.rounds, 0, 1 };
        drop(xml_child(kdbxw_meta(d), "HeaderHash"));
        bad = v3_bins(d, &ids, &room) || v3_times(d->root);
    }
    sm_free(r.kdf);
    if (!bad) bad = fix_refs(d, d->root, ids, &room);
    sm_free(ids);
    if (!d->tk || (!bad && (put_back(d) || find_loose(d)))) bad = 1;
    if (bad) { bad = room.big || d->nbins >= MAX_BINS; kdbxw_free(d); return fail(err, errn, bad ? "too-big" : "memory"); }
    if (!kdbxw_top(d)) { kdbxw_free(d); return fail(err, errn, "corrupt"); }
    if (!kdbxw_meta(d)) {                                   /* a program may leave it out. From here on there is always one */
        XNode *m = node_new("Meta");
        if (!m || insert_at(d->root, m, 0)) { xml_free(m); kdbxw_free(d); return fail(err, errn, "memory"); }
    }
    long nodes = 0;
    if (check(d->root, 1, &nodes)) d->notes |= KDBXW_CANT_WRITE;
    return 0;
}

/* ---- a derivation used again (kdbxw.h KdbxAgain) ---- */
/* which of them is this document's as it is now, for this key; -1: none. Its KDF counts too: more work with the same password is another */
static int again_at(const KdbxDoc *d, const uint8_t comp[32]) {
    uint8_t x[32];
    sha256(d->kdfx ? d->kdfx : (const uint8_t *)"", d->kdfxlen, x);
    for (int i = 0; d->again && i < KDBXW_AGAIN; i++) {
        const KdbxAgain *a = d->again + i;
        if (a->ok && vc_equal(a->comp, comp, 32) && a->kdf.alg == d->kdf.alg && a->kdf.iter == d->kdf.iter && a->kdf.mem_kib == d->kdf.mem_kib &&
            a->kdf.lanes == d->kdf.lanes && !memcmp(a->x, x, 32)) return i;
    }
    return -1;
}
static const KdbxAgain *again_for(const KdbxDoc *d, const uint8_t comp[32]) { int i = again_at(d, comp); return i < 0 ? NULL : d->again + i; }
static void again_put(KdbxDoc *d, const uint8_t comp[32], const uint8_t *salt, size_t saltlen, const uint8_t tk[32]) {
    if (d->major != 4 || d->kdf.alg == KDBX_KDF_AES || saltlen > sizeof d->again->salt) return;
    KdbxAgain n = { .ok = 1, .kdf = d->kdf, .saltlen = saltlen };
    if (!d->again && !(d->again = sm_alloc(sizeof(KdbxAgain) * KDBXW_AGAIN))) return;         /* then there is none to use, and that is all */
    memcpy(n.comp, comp, 32);
    sha256(d->kdfx ? d->kdfx : (const uint8_t *)"", d->kdfxlen, n.x);
    memcpy(n.salt, salt, saltlen);
    memcpy(n.tk, tk, 32);
    int i = again_at(d, comp);
    if (i < 0) i = KDBXW_AGAIN - 1;                      /* the one used longest ago goes */
    memmove(d->again + 1, d->again, sizeof *d->again * (size_t)i);
    d->again[0] = n;
    sm_wipe(&n, sizeof n);
}
static void again_from(KdbxDoc *d, const uint8_t *k, size_t n, const uint8_t comp[32]) {
    size_t p = 2;
    VdItem it;
    while (vd_next(k, n, &p, &it) == 1) if (vd_is(&it, "S")) { again_put(d, comp, it.v, it.len, d->tk); return; }
}

int kdbxw_open(KdbxDoc *d, const uint8_t *data, size_t len, const uint8_t comp[32], char *err, size_t errn) {
    return open_known(d, data, len, comp, NULL, err, errn);
}

int kdbxw_verify(const KdbxDoc *d, const uint8_t *file, size_t n, const uint8_t comp[32], char *err, size_t errn) {
    KdbxDoc b;
    char where[160] = "";
    if (!d->tk || open_known(&b, file, n, comp, d->tk, err, errn)) return -1;
    int same = kdbxw_equal(d, &b, where, sizeof where);
    kdbxw_free(&b);
    return same ? 0 : fail(err, errn, "corrupt");
}

int kdbxw_ready(KdbxReady *r, const KdbxKdf *kdf, const uint8_t comp[32]) {
    KdbxDoc d;
    Buf h = { .max = 1u << 20 };
    size_t at = 0, len = 0;
    const uint8_t *seed, *iv;
    r->ok = 0;
    memset(&d, 0, sizeof d);
    d.kdf = *kdf;
    if (vc_random(r->salt, 32) || kdf->alg < 0 || kdf->alg > 2) return -1;
    memcpy(r->comp, comp, 32);
    r->kdf = *kdf;
    int bad = header(&d, 1, r->salt, 32, &h, &at, &len, &seed, &iv) != NULL || kdbx_transform(h.p + at, len, comp, r->tk, NULL, 0);
    sm_free(h.p);
    r->ok = !bad;
    return bad ? -1 : 0;
}

void kdbxw_free(KdbxDoc *d) {
    KdbxRaw r;
    memset(&r, 0, sizeof r);
    r.root = d->root;
    r.bins = d->bins; r.nbins = d->nbins;
    r.outer = d->outer; r.nouter = d->nouter;
    r.inner = d->inner; r.ninner = d->ninner;
    kdbx_raw_free(&r);
    sm_free(d->kdfx);
    sm_free(d->tk);
    sm_free(d->again);
    memset(d, 0, sizeof *d);
}

void kdbxw_to4(KdbxDoc *d) { d->major = 4; d->minor = 1; }

int kdbxw_new(KdbxDoc *d, const char *name, int64_t now) {
    static const char *const prot[] = { "ProtectTitle", "False", "ProtectUserName", "False", "ProtectPassword", "True",
                                        "ProtectURL", "False", "ProtectNotes", "False", NULL };
    memset(d, 0, sizeof *d);
    d->cipher = KDBX_AES256;
    d->gzip = 1;
    d->major = 4;
    d->minor = 1;
    d->kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 3, 65536, 4 };
    XNode *m, *r, *p;
    if (!(d->tk = sm_alloc(32)) || !(d->root = node_new("KeePassFile")) || !(m = add(d->root, "Meta", NULL)) || !(r = add(d->root, "Root", NULL))) goto bad;
    if (!add(m, "Generator", "LordOS Passwords") || kdbxw_child_set(m, "DatabaseName", name) || !(p = add(m, "MemoryProtection", NULL))) goto bad;
    for (int i = 0; prot[i]; i += 2) if (!add(p, prot[i], prot[i + 1])) goto bad;
    if (!add(m, "RecycleBinEnabled", "True") || !add(m, "RecycleBinUUID", "AAAAAAAAAAAAAAAAAAAAAA==") ||
        !add(m, "HistoryMaxItems", "20") || !add(m, "HistoryMaxSize", "6291456") || kdbxw_time_set(m, "DatabaseNameChanged", now) ||
        kdbxw_time_set(m, "MasterKeyChanged", now) || kdbxw_time_set(m, "SettingsChanged", now) || !kdbxw_group_add(r, name, NULL, now)) goto bad;
    return 0;
bad:
    kdbxw_free(d);
    return -1;
}

/* ---- gzip: LZ77 over 32 KiB and the fixed Huffman codes, or the bytes as they are where that is shorter ---- */

typedef struct { Buf *b; uint32_t acc; int n; } Bits;

static void bits(Bits *w, uint32_t v, int n) {              /* least significant bit first */
    w->acc |= v << w->n;
    w->n += n;
    while (w->n >= 8) { put8(w->b, (uint8_t)w->acc); w->acc >>= 8; w->n -= 8; }
}
static void bits_align(Bits *w) { if (w->n) { put8(w->b, (uint8_t)w->acc); w->acc = 0; w->n = 0; } }
static uint32_t rev(uint32_t v, int n) { uint32_t r = 0; while (n--) { r = r << 1 | (v & 1); v >>= 1; } return r; }

static int lit_len(int s) { return s < 144 ? 8 : s < 256 ? 9 : s < 280 ? 7 : 8; }
static void lit(Bits *w, int s) {
    uint32_t c = s < 144 ? 0x30u + (uint32_t)s : s < 256 ? 0x190u + (uint32_t)(s - 144) : s < 280 ? (uint32_t)(s - 256) : 0xc0u + (uint32_t)(s - 280);
    bits(w, rev(c, lit_len(s)), lit_len(s));
}

static const uint16_t LBASE[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const uint8_t LEXTRA[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const uint16_t DBASE[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const uint8_t DEXTRA[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };

#define WIN 32768u
#define HSIZE 32768u
static uint32_t hash3(const uint8_t *p) { return ((uint32_t)p[0] << 10 ^ (uint32_t)p[1] << 5 ^ p[2]) * 2654435761u >> 17; }

typedef struct { uint16_t len, dist; } Tok;                 /* dist 0: a literal (len) */
typedef struct { int32_t head[HSIZE], prev[WIN]; Tok tok[65535]; } Lz;

static uint8_t *gz_pack(const uint8_t *in, size_t n, size_t max, size_t *outlen) {
    Buf b = { .max = max };
    Bits w = { &b, 0, 0 };
    Lz *z = n < 0x7fffffff ? sm_alloc(sizeof *z) : NULL;
    if (!z) return NULL;
    memset(z->head, 0xff, sizeof z->head);
    put(&b, "\x1f\x8b\x08\0\0\0\0\0\0\xff", 10);
    size_t p = 0;
    do {
        size_t start = p, end = n - p > 65535 ? p + 65535 : n;
        int nt = 0;
        size_t cost = 7;                                    /* bits: the end of block */
        while (p < end) {
            size_t best = 0, dist = 0, lim = end - p < 258 ? end - p : 258, step = 1;
            if (lim >= 3) {
                int32_t c = z->head[hash3(in + p)];
                for (int tries = 48; c >= 0 && p - (size_t)c <= WIN && tries; tries--) {
                    size_t l = 0;
                    while (l < lim && in[(size_t)c + l] == in[p + l]) l++;
                    if (l > best) { best = l; dist = p - (size_t)c; if (l == lim) break; }
                    int32_t nx = z->prev[(size_t)c % WIN];
                    if (nx >= c) break;                     /* overwritten: older than the window */
                    c = nx;
                }
            }
            if (best >= 3 && !(best == 3 && dist > 4096)) {
                int l = 28, k = 29;
                while (LBASE[l] > best) l--;
                while (DBASE[k] > dist) k--;
                z->tok[nt++] = (Tok){ (uint16_t)best, (uint16_t)dist };
                cost += (size_t)(lit_len(257 + l) + LEXTRA[l] + 5 + DEXTRA[k]);
                step = best;
            } else { z->tok[nt++] = (Tok){ in[p], 0 }; cost += (size_t)lit_len(in[p]); }
            for (size_t e = p + step; p < e; p++)
                if (n - p >= 3) { uint32_t h = hash3(in + p); z->prev[p % WIN] = z->head[h]; z->head[h] = (int32_t)p; }
        }
        bits(&w, p == n, 1);
        if (cost / 8 > end - start + 4) {
            uint8_t h[4] = { (uint8_t)(end - start), (uint8_t)((end - start) >> 8), 0, 0 };
            h[2] = (uint8_t)~h[0]; h[3] = (uint8_t)~h[1];
            bits(&w, 0, 2);
            bits_align(&w);
            put(&b, h, 4);
            put(&b, in + start, end - start);
            continue;
        }
        bits(&w, 1, 2);
        for (int i = 0; i < nt; i++) {
            Tok t = z->tok[i];
            if (!t.dist) { lit(&w, t.len); continue; }
            int l = 28, k = 29;
            while (LBASE[l] > t.len) l--;
            while (DBASE[k] > t.dist) k--;
            lit(&w, 257 + l);
            bits(&w, (uint32_t)(t.len - LBASE[l]), LEXTRA[l]);
            bits(&w, rev((uint32_t)k, 5), 5);
            bits(&w, (uint32_t)(t.dist - DBASE[k]), DEXTRA[k]);
        }
        lit(&w, 256);
    } while (p < n);
    bits_align(&w);
    sm_free(z);
    uint32_t tab[256], crc = 0xffffffffu;
    for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1; tab[i] = c; }
    for (size_t i = 0; i < n; i++) crc = tab[(crc ^ in[i]) & 255] ^ crc >> 8;
    put32(&b, ~crc);
    put32(&b, (uint32_t)n);
    if (b.bad) { sm_free(b.p); return NULL; }
    *outlen = b.n;
    return b.p;
}

/* ---- writing ---- */

/* v3: what a 3.1 file has elsewhere, or NULL */
typedef struct { const KdbxDoc *d; const XNode *meta; const Places *at; const int *order; int used; const char *hash; const XNode *tree; int inside; } V3;
typedef struct { Buf b; KdbxStream st; const int *map; int nmap; V3 *v3; } Out;

static void esc(Buf *b, const char *s, size_t n, int attr) {
    size_t a = 0;
    for (size_t i = 0; i < n; i++) {
        const char *e = s[i] == '&' ? "&amp;" : s[i] == '<' ? "&lt;" : s[i] == '>' ? "&gt;" : s[i] == '\r' ? "&#xD;"
                      : attr && s[i] == '"' ? "&quot;" : attr && s[i] == '\n' ? "&#xA;" : attr && s[i] == '\t' ? "&#x9;" : NULL;
        if (!e) continue;
        put(b, s + a, i - a);
        puts0(b, e);
        a = i + 1;
    }
    put(b, s + a, n - a);
}

static void emit_value(Out *o, const void *v, size_t n, int prot) {
    uint8_t *c = prot ? sm_alloc(n + 1) : NULL;
    if (c) { memcpy(c, v, n); kdbx_stream_xor(&o->st, c, n); }
    char *s = !prot ? b64_encode(v, n) : c ? b64_encode(c, n) : NULL;
    if (s) puts0(&o->b, s); else o->b.bad = "memory";
    sm_free(s);
    sm_free(c);
}

/* at the start of a 3.1 file's Meta: the hash that vouches for the header, and the attachments */
static void emit_v3_head(Out *o) {
    Buf *b = &o->b;
    char t[48];
    puts0(b, "<HeaderHash>"); puts0(b, o->v3->hash); puts0(b, "</HeaderHash><Binaries>");
    for (int i = 0; i < o->v3->used && !b->bad; i++) {
        const KdbxBin *k = &o->v3->d->bins[o->v3->order[i]];
        snprintf(t, sizeof t, "<Binary ID=\"%d\"%s>", i, k->flags & 1 ? " Protected=\"True\"" : "");
        puts0(b, t);
        if (k->len) emit_value(o, k->data, k->len, k->flags & 1);
        puts0(b, "</Binary>");
    }
    puts0(b, "</Binaries>");
}

static void emit_in(Out *o, const Place *p, const char *name, const char *value, size_t vlen) {
    Buf *b = &o->b;
    char u[25], t[64];
    if (uuid_text(p->id, u)) { b->bad = "memory"; return; }
    puts0(b, "<Item><Key>" IN); puts0(b, u);
    if (p->t == NOW_) snprintf(t, sizeof t, ":now:%d:", p->which); else snprintf(t, sizeof t, ":%lld:%d:", (long long)p->t, p->which);
    puts0(b, t);
    esc(b, name, strlen(name), 0);
    puts0(b, "</Key><Value>"); esc(b, value, vlen, 0); puts0(b, "</Value></Item>");
}
/* at the end of its custom data: what goes apart (lift_order) */
static int emit_v3_tail(Out *o, int count_only) {
    int c = 0;
    for (int i = 0; i < o->v3->at->n; i++) {
        const Place *p = &o->v3->at->v[i];
        const XNode *cd = xml_child(p->n, "CustomData"), *prev = prev_group(p->n);
        for (int k = 0; cd && k < cd->nkids; k++) if (is_ours(cd->kids[k])) { c++; if (!count_only) emit_in(o, p, xml_text(cd->kids[k]->kids[0]), xml_text(cd->kids[k]->kids[1]), cd->kids[k]->kids[1]->tlen); }
        if (prev) { c++; if (!count_only) emit_in(o, p, PREV, prev->text, prev->tlen); }
        if (count_only && c) break;
    }
    return c;
}

/* whether n goes apart in a 3.1 file: its entry or group has to be one that can be named */
static int apart(const XNode *n) {
    const XNode *p = n->parent, *owner = named(n, "Item") ? (named(p, "CustomData") ? p->parent : NULL) : named(n, "CustomData") || named(n, PREV) ? p : NULL;
    if (!owner || !(named(owner, "Entry") || named(owner, "Group"))) return 0;
    char s[25];
    uint8_t u[16];
    const XNode *id = xml_child(owner, "UUID");
    if (!id || uuid_of(id, u) || uuid_text(u, s) || strcmp(s, xml_text(id))) return 0;
    return named(n, "Item") ? p == xml_child(owner, "CustomData") && is_ours(n) : named(n, PREV) ? prev_group(owner) == n : all_ours(owner) == n;
}

/* n has passed check() and its attachments point into the map */
static void emit(Out *o, const XNode *n) {
    Buf *b = &o->b;
    int prot = is_prot(n), meta = o->v3 && n == o->v3->meta, data = o->v3 && n->parent == o->v3->meta && n == xml_child(o->v3->meta, "CustomData");
    char date[24];
    if (o->v3 && n == o->v3->tree) o->v3->inside = 1;       /* where places() looks */
    if (o->v3 && o->v3->inside && apart(n)) return;
    put8(b, '<');
    puts0(b, n->name);
    for (int i = 0; i < n->nattrs; i++) {
        const char *k = n->attrs[i].name, *v = n->attrs[i].value ? n->attrs[i].value : "";
        char t[16];
        if (!strcmp(k, "Protected") && prot) v = "True";
        if (!strcmp(k, "Ref") && is_binval(n)) { snprintf(t, sizeof t, "%d", o->map[bin_ref(n)]); v = t; }
        put8(b, ' ');
        puts0(b, k);
        puts0(b, "=\"");
        esc(b, v, strlen(v), 1);
        put8(b, '"');
    }
    size_t tl = n->nkids && !prot && is_ws(n->text, n->text ? n->tlen : 0) ? 0 : n->tlen;
    if (!tl && !n->nkids && !meta && !data) { puts0(b, "/>"); if (o->v3 && n == o->v3->tree) o->v3->inside = 0; return; }
    put8(b, '>');
    if (prot && tl) emit_value(o, n->text, tl, 1);
    else if (tl && o->v3 && is_date(n) && !v3_date(n, date)) puts0(b, date);
    else if (tl) esc(b, n->text, tl, 0);
    if (meta) emit_v3_head(o);
    for (int i = 0; i < n->nkids && !b->bad; i++) emit(o, n->kids[i]);
    if (data) emit_v3_tail(o, 0);
    if (meta && !xml_child(n, "CustomData") && emit_v3_tail(o, 1)) { puts0(b, "<CustomData>"); emit_v3_tail(o, 0); puts0(b, "</CustomData>"); }
    if (o->v3 && n == o->v3->tree) o->v3->inside = 0;
    puts0(b, "</");
    puts0(b, n->name);
    put8(b, '>');
}

/* Which attachments are used, in the order they appear; and values XML can't carry become protected. */
static int prepare(XNode *n, int *map, int nbins, int *used) {
    if (is_binval(n)) {
        int r = bin_ref(n);
        if (r < 0 || r >= nbins) return -1;
        if (map[r] < 0) map[r] = (*used)++;
    }
    if (is_strval(n) && n->tlen && !is_prot(n) && !text_ok(n->text, n->tlen) && attr_set(n, "Protected", "True")) return -1;
    for (int i = 0; i < n->nkids; i++) if (prepare(n->kids[i], map, nbins, used)) return -1;
    return 0;
}

/* The inner header and the XML, in the clear. A 3.1 file has only the XML: ik is its protected values' key and hash its header's. */
static const char *plaintext(KdbxDoc *d, const uint8_t v3key[32], const char *hash, Buf *out) {
    uint8_t *ik = sm_alloc(64);
    int *map = sm_alloc(sizeof(int) * (size_t)(d->nbins + 1)), *order = sm_alloc(sizeof(int) * (size_t)(d->nbins + 1)), used = 0;
    Out o = { .b = { .max = kdbxw_max_plain } };
    Places at = { 0 };
    const char *bad = !ik || !map || !order ? "memory" : vc_random(ik, 64) ? "random" : NULL;
    if (!bad && v3key && lift_order(d, &at)) bad = "memory";
    if (bad) goto out;
    for (int i = 0; i < d->nbins; i++) map[i] = -1;
    if (prepare(d->root, map, d->nbins, &used)) { bad = "corrupt"; goto out; }
    for (int i = 0; i < d->nbins; i++) if (map[i] < 0 && d->bins[i].loose) map[i] = used++;
    for (int i = 0; i < d->nbins; i++) if (map[i] >= 0) order[map[i]] = i;
    V3 v3 = { d, kdbxw_meta(d), &at, order, used, hash, tree_of(d), 0 };
    if (v3key) {
        puts0(&o.b, "<?xml version=\"1.0\" encoding=\"utf-8\" standalone=\"yes\"?>");
        kdbx_stream_init(&o.st, 2, v3key, 32);
        o.map = map;
        o.v3 = &v3;
        emit(&o, d->root);
        bad = o.b.bad;
        goto out;
    }
    uint8_t id[4];
    wr32(id, 3);
    put_field(&o.b, 1, id, 4);
    put_field(&o.b, 2, ik, 64);
    for (int i = 0; i < used; i++) {
        const KdbxBin *k = &d->bins[order[i]];
        if (k->len >= 0x7fffffff) { bad = "too-big"; goto out; }
        put8(&o.b, 3);
        put32(&o.b, (uint32_t)k->len + 1);
        put8(&o.b, k->flags);
        put(&o.b, k->data, k->len);
    }
    for (int i = 0; i < d->ninner; i++) if (d->inner[i].id > 3) put_field(&o.b, d->inner[i].id, d->inner[i].v, d->inner[i].len);
    put_field(&o.b, 0, NULL, 0);
    puts0(&o.b, "<?xml version=\"1.0\" encoding=\"utf-8\" standalone=\"yes\"?>");
    kdbx_stream_init(&o.st, 3, ik, 64);
    o.map = map;
    emit(&o, d->root);
    bad = o.b.bad;
out:
    sm_wipe(&o.st, sizeof o.st);
    sm_free(at.v);
    sm_free(ik);
    sm_free(map);
    sm_free(order);
    if (bad) sm_free(o.b.p); else *out = o.b;
    return bad;
}

/* The header with fresh seeds (and salt, unless one is given: kdbxw_ready's, used once). *kdf: where the KDF's dictionary is in it. */
static const char *header(const KdbxDoc *d, int minor, const uint8_t *salt, size_t saltlen, Buf *b, size_t *kdf, size_t *kdflen, const uint8_t **seed, const uint8_t **iv) {
    struct { uint8_t seed[32], iv[16], salt[32]; } rnd;
    if (vc_random(&rnd, sizeof rnd)) return "random";
    uint8_t v[8];
    Buf k = { .max = 2u << 20 };
    put(&k, "\0\1", 2);
    put_item(&k, 0x42, "$UUID", U_KDF[d->kdf.alg], 16);
    put_item(&k, 0x42, "S", salt ? salt : rnd.salt, salt ? saltlen : 32);
    wr64(v, d->kdf.iter);
    put_item(&k, 0x05, d->kdf.alg == KDBX_KDF_AES ? "R" : "I", v, 8);
    if (d->kdf.alg != KDBX_KDF_AES) {
        wr64(v, d->kdf.mem_kib * 1024);
        put_item(&k, 0x05, "M", v, 8);
        wr32(v, d->kdf.lanes);
        put_item(&k, 0x04, "P", v, 4);
        wr32(v, 0x13);
        put_item(&k, 0x04, "V", v, 4);
    }
    put(&k, d->kdfx, d->kdfxlen);
    put8(&k, 0);
    size_t ivlen = d->cipher == KDBX_CHACHA20 ? 12 : 16, at_seed, at_iv;
    put(b, SIG, 8);
    put32(b, 0x00040000 | (uint32_t)minor);
    put_field(b, 2, U_CIPHER[d->cipher], 16);
    wr32(v, d->gzip ? 1 : 0);
    put_field(b, 3, v, 4);
    at_seed = b->n + 5;
    put_field(b, 4, rnd.seed, 32);
    at_iv = b->n + 5;
    put_field(b, 7, rnd.iv, ivlen);
    *kdf = b->n + 5;
    *kdflen = k.n;
    put_field(b, 11, k.p, k.n);
    for (int i = 0; i < d->nouter; i++) if (d->outer[i].id >= 12) put_field(b, d->outer[i].id, d->outer[i].v, d->outer[i].len);
    put_field(b, 0, "\r\n\r\n", 4);
    const char *bad = k.bad ? k.bad : b->bad;
    sm_free(k.p);
    if (!bad) { *seed = b->p + at_seed; *iv = b->p + at_iv; }
    return bad;
}

/* Whether something in it needs 4.1 (https://keepass.info/help/kb/kdbx_4.1.html): a 4.0 file stays one without any */
static int needs_41(const XNode *n) {
    const XNode *p = n->parent;
    if (named(n, "Tags") && named(p, "Group") && n->tlen) return 1;
    if (named(n, PREV) && n->tlen && strcmp(xml_text(n), "AAAAAAAAAAAAAAAAAAAAAA==")) return 1;
    if (named(n, "QualityCheck") && named(p, "Entry") && n->tlen && !is_true(xml_text(n))) return 1;
    if ((named(n, "Name") || named(n, "LastModificationTime")) && named(p, "Icon")) return 1;
    if (named(n, "LastModificationTime") && named(p, "Item") && named(p->parent, "CustomData")) return 1;
    for (int i = 0; i < n->nkids; i++) if (needs_41(n->kids[i])) return 1;
    return 0;
}

/* in place */
static const char *encrypt(int cipher, const uint8_t key[32], const uint8_t *iv, Buf *plain) {
    if (cipher == KDBX_CHACHA20) { crypto_chacha20_ietf(plain->p, plain->p, plain->n, key, iv, 0); return NULL; }
    uint8_t pad[16], v[16];
    size_t m = 16 - plain->n % 16;
    memset(pad, (int)m, 16);
    put(plain, pad, m);
    memcpy(v, iv, 16);
    return plain->bad ? plain->bad : (cipher == KDBX_TWOFISH ? twofish256_cbc : aes256_cbc)(1, key, v, plain->p, plain->p, plain->n) ? "memory" : NULL;
}

/* A whole 3.1 file: https://keepass.info/help/kb/kdbx_4.html says what 4 changed of it. The header is made before the
 * contents, which carry its hash. */
static const char *write_v3(KdbxDoc *d, const uint8_t comp[32], Buf *out) {
    struct { uint8_t seed[32], salt[32], iv[16], stream[32], start[32], tk[32], mk[32], h[32], n[8]; Sha256 s; } *k = sm_alloc(sizeof *k);
    Buf h = { .max = 1024 }, xml = { 0 }, p = { 0 };
    char *hash = NULL;
    if (!k) return "memory";
    const char *bad = vc_random(k, 32 + 32 + 16 + 32 + 32) ? "random" : NULL;
    KdbxReady *rd = d->ready;
    int use = rd && rd->ok && rd->kdf.alg == KDBX_KDF_AES && rd->kdf.iter == d->kdf.iter && vc_equal(rd->comp, comp, 32);
    if (bad) goto out;
    if (use) { memcpy(k->salt, rd->salt, 32); memcpy(k->tk, rd->tk, 32); rd->ok = 0; }
    else if (d->kdf.iter > kdbx_max_aes_rounds) { bad = "too-big"; goto out; }
    else {
        kdf_enter(0, d->kdf.iter);                          /* it needs no memory, so it is never refused in this thread */
        int r = kdbx_aes_kdf(comp, k->salt, d->kdf.iter, k->tk);
        kdf_leave();
        if (r) { bad = "memory"; goto out; }
    }
    if (d->tk) memcpy(d->tk, k->tk, 32);
    put(&h, SIG, 8);
    put32(&h, 0x00030000 | (uint32_t)(d->minor > 0));
#define F(id, v, len) do { put8(&h, id); put8(&h, len); put8(&h, 0); put(&h, v, len); } while (0)
    F(2, U_CIPHER[d->cipher], 16);
    wr32(k->n, d->gzip ? 1 : 0);
    F(3, k->n, 4);
    F(4, k->seed, 32); F(5, k->salt, 32);
    wr64(k->n, d->kdf.iter);
    F(6, k->n, 8);
    F(7, k->iv, d->cipher == KDBX_CHACHA20 ? 12 : 16);
    F(8, k->stream, 32); F(9, k->start, 32);
    wr32(k->n, 2);                                           /* Salsa20 */
    F(10, k->n, 4);
    F(0, "\r\n\r\n", 4);
#undef F
    if ((bad = h.bad)) goto out;
    sha256(h.p, h.n, k->h);
    if (!(hash = b64_encode(k->h, 32))) { bad = "memory"; goto out; }
    if ((bad = plaintext(d, k->stream, hash, &xml))) goto out;
    if (d->gzip) {
        size_t n = 0;
        uint8_t *z = gz_pack(xml.p, xml.n, kdbxw_max_plain + (kdbxw_max_plain >> 8) + 1024, &n);
        sm_free(xml.p);
        xml = (Buf){ z, n, n, 0, NULL };
        if (!z) { bad = "memory"; goto out; }
    }
    p.max = xml.n + (xml.n / BLOCK + 2) * 40 + 48;
    put(&p, k->start, 32);
    uint32_t i = 0;
    for (size_t at = 0; at < xml.n; at += BLOCK) {
        size_t n = xml.n - at < BLOCK ? xml.n - at : BLOCK;
        put32(&p, i++);
        sha256(xml.p + at, n, k->h);
        put(&p, k->h, 32);
        put32(&p, (uint32_t)n);
        put(&p, xml.p + at, n);
    }
    memset(k->h, 0, 32);
    put32(&p, i); put(&p, k->h, 32); put32(&p, 0);           /* the empty block that ends the contents */
    sha256_init(&k->s); sha256_update(&k->s, k->seed, 32); sha256_update(&k->s, k->tk, 32); sha256_final(&k->s, k->mk);
    if ((bad = p.bad) || (bad = encrypt(d->cipher, k->mk, k->iv, &p))) goto out;
    out->max = h.n + p.n;
    put(out, h.p, h.n);
    put(out, p.p, p.n);
    bad = out->bad;
out:
    sm_free(k);
    sm_free(hash);
    sm_free(h.p);
    sm_free(xml.p);
    sm_free(p.p);
    if (bad) { sm_free(out->p); out->p = NULL; }
    return bad;
}

/* Encrypts plain (which it may change) into a whole file. */
static const char *seal(KdbxDoc *d, const uint8_t comp[32], Buf *plain, Buf *out) {
    Buf h = { .max = 64u << 20 };
    size_t kdf = 0, kdflen = 0;
    const uint8_t *seed = NULL, *iv = NULL;
    struct { uint8_t tk[32], mk[32], hk[64], bk[64], mac[32]; Sha512 s5; Sha256 s2; } *k = sm_alloc(sizeof *k);
    char err[32] = "";
    static const char *const known[] = { "memory", "too-big", "kdf-memory", "kdf-free", NULL };
    KdbxReady *rd = d->ready;
    int use = rd && rd->ok && !d->kdfxlen && rd->kdf.alg == d->kdf.alg && rd->kdf.iter == d->kdf.iter && rd->kdf.mem_kib == d->kdf.mem_kib &&
              rd->kdf.lanes == d->kdf.lanes && vc_equal(rd->comp, comp, 32);
    const KdbxAgain *ag = use || !kg_heavy(d->kdf.mem_kib, d->kdf.iter) ? NULL : again_for(d, comp);
    const int minor = d->minor > 0 || needs_41(d->root);
    const char *bad = k ? header(d, minor, use ? rd->salt : ag ? ag->salt : NULL, ag ? ag->saltlen : 32, &h, &kdf, &kdflen, &seed, &iv) : "memory";
    if (bad) goto out;
    if (use) { memcpy(k->tk, rd->tk, 32); rd->ok = 0; }
    else if (!ag && kdbx_transform(h.p + kdf, kdflen, comp, k->tk, err, sizeof err)) {
        bad = "bad-kdf";
        for (int i = 0; known[i]; i++) if (!strcmp(err, known[i])) bad = known[i];
        /* no room for it now: an open vault saves all the same */
        if ((strcmp(bad, "memory") && strcmp(bad, "kdf-free")) || !(ag = again_for(d, comp))) goto out;
        sm_free(h.p);
        h = (Buf){ .max = 64u << 20 };
        if ((bad = header(d, minor, ag->salt, ag->saltlen, &h, &kdf, &kdflen, &seed, &iv))) goto out;
    }
    if (ag) memcpy(k->tk, ag->tk, 32);
    if (d->tk) memcpy(d->tk, k->tk, 32);
    again_from(d, h.p + kdf, kdflen, comp);
    uint8_t one = 1, idx[8];
    sha256_init(&k->s2); sha256_update(&k->s2, seed, 32); sha256_update(&k->s2, k->tk, 32); sha256_final(&k->s2, k->mk);
    sha512_init(&k->s5); sha512_update(&k->s5, seed, 32); sha512_update(&k->s5, k->tk, 32); sha512_update(&k->s5, &one, 1); sha512_final(&k->s5, k->hk);
    if ((bad = encrypt(d->cipher, k->mk, iv, plain))) goto out;
    out->max = h.n + 64 + plain->n + (plain->n / BLOCK + 2) * 36;
    put(out, h.p, h.n);
    sha256(h.p, h.n, k->mac);
    put(out, k->mac, 32);
    wr64(idx, ~0ull);
    sha512_init(&k->s5); sha512_update(&k->s5, idx, 8); sha512_update(&k->s5, k->hk, 64); sha512_final(&k->s5, k->bk);
    hmac_sha256(k->bk, 64, h.p, h.n, k->mac);
    put(out, k->mac, 32);
    for (size_t p = 0, i = 0;; i++) {
        size_t n = plain->n - p < BLOCK ? plain->n - p : BLOCK;
        uint8_t sz[4];
        wr64(idx, i);
        wr32(sz, (uint32_t)n);
        sha512_init(&k->s5); sha512_update(&k->s5, idx, 8); sha512_update(&k->s5, k->hk, 64); sha512_final(&k->s5, k->bk);
        const uint8_t *parts[4] = { idx, sz, plain->p + p, NULL };
        size_t lens[4] = { 8, 4, n, 0 };
        hmac_sha256_v(k->bk, 64, parts, lens, k->mac);
        put(out, k->mac, 32);
        put(out, sz, 4);
        put(out, plain->p + p, n);
        if (!n) break;                                      /* the empty block that ends the stream */
        p += n;
    }
    bad = out->bad;
out:
    sm_free(k);
    sm_free(h.p);
    if (bad) { sm_free(out->p); out->p = NULL; }
    return bad;
}

int kdbxw_write(KdbxDoc *d, const uint8_t comp[32], uint8_t **out, size_t *outlen, char *err, size_t errn) {
    Buf plain = { 0 }, file = { 0 };
    long nodes = 0;
    *out = NULL;
    *outlen = 0;
    if (!d->root) return fail(err, errn, "corrupt");
    if (d->cipher < 0 || d->cipher > KDBX_TWOFISH || d->kdf.alg < 0 || d->kdf.alg > 2) return fail(err, errn, "bad-kdf");
    if (d->kdf.mem_kib > 0x7fffffffull || d->nouter > KDBX_MAX_FIELDS || d->ninner > KDBX_MAX_FIELDS) return fail(err, errn, "too-big");
    if (d->major == 3 && (d->kdf.alg != KDBX_KDF_AES || d->kdfxlen || d->nouter || d->ninner)) return fail(err, errn, "old-format");
    const char *bad = check(d->root, 1, &nodes);
    if (!bad && d->major == 3) {
        bad = write_v3(d, comp, &file);
        if (bad) return fail(err, errn, bad);
        *out = file.p;
        *outlen = file.n;
        return 0;
    }
    if (!bad) bad = plaintext(d, NULL, NULL, &plain);
    if (!bad && d->gzip) {
        size_t n = 0;
        uint8_t *z = gz_pack(plain.p, plain.n, kdbxw_max_plain + (kdbxw_max_plain >> 8) + 1024, &n);
        sm_free(plain.p);
        plain = (Buf){ z, n, n, 0, NULL };
        if (!z) bad = "memory";
    }
    plain.max = plain.n + 16;                               /* AES's padding */
    if (!bad) bad = seal(d, comp, &plain, &file);
    sm_free(plain.p);
    if (bad) return fail(err, errn, bad);
    *out = file.p;
    *outlen = file.n;
    return 0;
}

/* ---- comparing ---- */

typedef struct { const KdbxDoc *a, *b; char *where; size_t n; } Cmp;

static int differs(Cmp *c, const XNode *n) {
    if (!c->where || !c->n) return 0;
    c->where[0] = 0;
    for (; n; n = n->parent) {                              /* from the inside out */
        size_t l = strlen(n->name), w = strlen(c->where);
        if (l + w + 2 > c->n) break;
        memmove(c->where + l + 1, c->where, w + 1);
        c->where[0] = '/';
        memcpy(c->where + 1, n->name, l);
    }
    return 0;
}

static int same_node(Cmp *c, const XNode *x, const XNode *y) {
    if (strcmp(x->name, y->name) || x->nkids != y->nkids || x->nattrs != y->nattrs) return differs(c, x);
    if (is_binval(x)) {
        int i = bin_ref(x), j = bin_ref(y);
        if (i < 0 || j < 0 || i >= c->a->nbins || j >= c->b->nbins) return differs(c, x);
        const KdbxBin *p = &c->a->bins[i], *q = &c->b->bins[j];
        if (!same_bin(p, q)) return differs(c, x);
    }
    for (int i = 0; i < x->nattrs; i++) {
        const char *k = x->attrs[i].name, *v = x->attrs[i].value ? x->attrs[i].value : "", *w = xml_attr(y, k);
        if (!w) return differs(c, x);
        if (!strcmp(k, "Ref") && is_binval(x)) continue;
        if (strcmp(v, w) && !(!strcmp(k, "Protected") && is_true(v) && is_true(w))) return differs(c, x);
    }
    int blank = x->nkids && !is_prot(x) && is_ws(x->text, x->text ? x->tlen : 0) && is_ws(y->text, y->text ? y->tlen : 0);
    if (!blank && (x->tlen != y->tlen || (x->tlen && memcmp(x->text, y->text, x->tlen)))) return differs(c, x);
    for (int i = 0; i < x->nkids; i++) if (!same_node(c, x->kids[i], y->kids[i])) return 0;
    return 1;
}

static int same_fields(const KdbxFld *a, int na, const KdbxFld *b, int nb, uint8_t from) {
    int i = 0, j = 0;
    for (;; i++, j++) {
        while (i < na && a[i].id < from) i++;
        while (j < nb && b[j].id < from) j++;
        if (i >= na || j >= nb) return i >= na && j >= nb;
        if (a[i].id != b[j].id || a[i].len != b[j].len || memcmp(a[i].v, b[j].v, a[i].len)) return 0;
    }
}

int kdbxw_equal(const KdbxDoc *a, const KdbxDoc *b, char *where, size_t n) {
    Cmp c = { a, b, where, n };
    if (where && n) snprintf(where, n, "header");
    if (!a->root || !b->root || a->cipher != b->cipher || a->gzip != b->gzip || a->kdf.alg != b->kdf.alg || a->kdf.iter != b->kdf.iter ||
        a->kdf.mem_kib != b->kdf.mem_kib || (a->kdf.alg && a->kdf.lanes != b->kdf.lanes) || a->kdfxlen != b->kdfxlen ||
        (a->kdfxlen && memcmp(a->kdfx, b->kdfx, a->kdfxlen)) || !same_fields(a->outer, a->nouter, b->outer, b->nouter, 12) ||
        !same_fields(a->inner, a->ninner, b->inner, b->ninner, 4)) return 0;
    if (!same_node(&c, a->root, b->root)) return 0;
    if (where && n) snprintf(where, n, "attachments");
    if (!same_loose(a, b)) return 0;
    if (where && n) where[0] = 0;
    return 1;
}
