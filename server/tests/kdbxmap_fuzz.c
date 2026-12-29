/* kdbxmap_fuzz.c — items in a hostile .kdbx, and merging two of them (src/vault/kdbxmap.c), under ASan/UBSan and guided by
 * coverage. A case is a list of changes to two copies of one file, made on the tree, so nearly every case is a file that
 * opens: nodes copied, moved and taken away, UUIDs set from a small pool (the same one for several entries, groups, and
 * for a group and an entry at once), custom data that lies, times, tags, attachments; then what a person does in the
 * interface; then the merge, with the right snapshot, a wrong one or none.
 *   kdbxmap-fuzz [seconds [seed]]      kdbxmap-fuzz case FILE
 * What must hold: reading a file and storing what was read changes nothing; a merge that says it went well gives a file
 * that can be written, opens again and reads the same. */
#include "vault/kdbxmap.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"
#include "vault/vjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAXN 2048
#define NOW 1798000000
#define NEED(c) do { if (!(c)) { fprintf(stderr, "kdbxmap-fuzz: line %d: %s\n", __LINE__, #c); abort(); } } while (0)
static const uint8_t COMP[32] = { 3 };
static unsigned long merges, conflicts;

static const uint8_t *get(void *ctx, const VAtt *a, size_t *len, void **drop) {
    const KdbxDoc *d = ctx;
    int i = kmap_bin(a);
    (void)drop;
    if (i < 0 || i >= d->nbins) return NULL;
    *len = d->bins[i].len;
    return d->bins[i].data;
}

typedef struct { const uint8_t *p; size_t n; } In;
static unsigned take(In *i) { if (!i->n) return 0; i->n--; return *i->p++; }

static void base_file(KdbxDoc *d) {
    static const char v[] = "{\"v\":1,\"meta\":{\"autolock\":60},\"tags\":[],\"cats\":[{\"id\":\"u1\",\"name\":\"A\",\"icon\":\"key\"},{\"id\":\"u2\",\"name\":\"B\",\"icon\":\"key\",\"parent\":\"u1\"}],\"entries\":["
        "{\"id\":\"01010101010101010101010101010101\",\"cat\":\"internet\",\"title\":\"one\",\"created\":5,\"modified\":9,\"pwch\":7,\"tags\":[\"t\"],\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"u\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p\"},"
          "{\"k\":\"totp\",\"t\":\"totp\",\"v\":\"JBSWY3DPEHPK3PXP\"}],\"att\":[],\"hist\":[{\"t\":3,\"title\":\"o\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"q\"}]}]},"
        "{\"id\":\"02020202020202020202020202020202\",\"cat\":\"u2\",\"title\":\"two\",\"created\":5,\"modified\":9,\"trash\":0,\"f\":[{\"k\":\"c1\",\"t\":\"text\",\"l\":\"L\",\"v\":\"x\"}],\"att\":[]},"
        "{\"id\":\"03030303030303030303030303030303\",\"cat\":\"u1\",\"title\":\"three\",\"created\":5,\"modified\":9,\"trash\":8,\"f\":[],\"att\":[]}]}";
    VModel m;
    NEED(!vm_load(&m, v, sizeof v - 1) && !kdbxw_new(d, "F", NOW));
    d->kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    d->gzip = 0;
    NEED(!kmap_store(d, &m, NOW));
    vm_free(&m);
    uint8_t u[16];
    memset(u, 1, 16);
    NEED(!kdbxw_attach(d, kdbxw_find(d, "Entry", u), "f.txt", (const uint8_t *)"data", 4, 0));
}

/* the n-th group or entry of the tree (0 the root group) */
static XNode *nth(XNode *g, int *n, const char *kind) {
    if (!strcmp(g->name, kind) && !(*n)--) return g;
    for (int i = 0; i < g->nkids; i++) if (!strcmp(g->kids[i]->name, "Group") || !strcmp(g->kids[i]->name, "Entry")) { XNode *h = nth(g->kids[i], n, kind); if (h) return h; }
    return NULL;
}
static int count(const XNode *g, const char *kind) {
    int n = !strcmp(g->name, kind);
    for (int i = 0; i < g->nkids; i++) if (!strcmp(g->kids[i]->name, "Group") || !strcmp(g->kids[i]->name, "Entry")) n += count(g->kids[i], kind);
    return n;
}
static XNode *pick(KdbxDoc *d, unsigned r, const char *kind) { int c = count(kdbxw_top(d), kind), n = c ? (int)(r % (unsigned)c) : 0; return c ? nth(kdbxw_top(d), &n, kind) : NULL; }

static const char *const texts[] = { "", "x", "Title", "Password", "UserName", "otp", "KP2A_URL", "KPEX_PASSKEY_X", "TOTP Seed", "TimeOtp-Secret-Base32", "JBSWY3DPEHPK3PXP", "30;6",
    "otpauth://totp/?secret=JBSWY3DPEHPK3PXP", "Favorite", "a;b,Favorite; ;a", "\xc3\xb1", "f.txt" };
static const char *const jsons[] = { "{}", "[]", "{", "{\"v\":1}", "{\"v\":1,\"f\":[]}", "{\"v\":1,\"c\":\"mailkeys\"}", "{\"v\":1,\"c\":\"../\",\"x\":{\"mk\":{}},\"tr\":-5}",
    "{\"v\":1,\"f\":[{\"k\":\"username\",\"t\":\"text\",\"a\":\"UserName\"},{\"k\":\"username\",\"t\":\"text\",\"a\":\"UserName\"},{\"k\":\"\",\"t\":\"nope\",\"a\":\"Password\"},7]}",
    "{\"v\":1,\"f\":[{\"k\":\"totp\",\"t\":\"totp\",\"a\":\"otp\"},{\"k\":\"c9\",\"t\":\"hidden\",\"l\":\"Title\",\"a\":\"x\"}],\"tw\":\"\",\"tg\":[\"z\",\"Favorite\",\"a;b\"],\"fav\":true,\"r\":9e9,\"pw\":1e300,\"mt\":1,\"m\":{\"f.txt\":\"q/q\"}}",
    "{\"v\":1,\"f\":[{\"k\":\"c1\",\"t\":\"text\",\"a\":\"x\"},{\"k\":\"c2\",\"t\":\"text\",\"a\":\"x\"},{\"k\":\"c3\",\"t\":\"text\",\"a\":\"TOTP Seed\"},{\"k\":\"totp\",\"t\":\"totp\",\"w\":\"TOTP Seed\"},{\"k\":\"c4\",\"t\":\"text\",\"a\":\"Password\"},{\"k\":\"password\",\"t\":\"hidden\",\"a\":\"Password\"}]}",
    "{\"id\":\"u1\"}", "{\"id\":\"u2\",\"parent\":\"u1\",\"icon\":\"k\"}", "{\"id\":\"internet\"}", "{\"id\":\"keyring\"}", "{\"id\":\"trash\",\"x\":[1,{\"y\":null}]}", "{\"id\":\"a b\"}", "[{\"id\":\"u1\"}]" };
static const char *const customs[] = { "LordOS_Item", "LordOS_Category", "LordOS_Settings", "LordOS_Tags", "LordOS_Names", "Other", "_LAST_MODIFIED" };
#define PICK(a, r) a[(r) % (sizeof a / sizeof *a)]

/* ids of the pool: the file's own first */
static void pool_id(unsigned r, uint8_t u[16]) { memset(u, (int)(r % 7), 16); }

/* one more with a name that may be there already, which the writer never makes */
static void again_named(XNode *e, const char *kind, const char *name) {
    for (int i = 0; i < e->nkids; i++) if (!strcmp(e->kids[i]->name, kind) && !strcmp(xml_text(xml_child(e->kids[i], "Key")), "(more)")) kdbxw_child_set(e->kids[i], "Key", name);
}
static void more(XNode *e, const char *kind, const char *name, const char *value) { kdbxw_str_set(e, "(more)", value, 0); again_named(e, kind, name); }

static void hostile(KdbxDoc *d, In *in, int steps) {
    while (steps-- && in->n) {
        unsigned op = take(in), a = take(in), b = take(in), c = take(in);
        XNode *g = pick(d, a, "Group"), *e = pick(d, a, "Entry"), *n = c & 1 && e ? e : g;
        uint8_t u[16];
        if (!g || count(kdbxw_top(d), "Entry") + count(kdbxw_top(d), "Group") > 60) return;
        switch (op % 19) {
        case 0: case 1: { pool_id(b, u); char *t = b64_encode(u, 16); kdbxw_child_set(n, "UUID", t); sm_free(t); break; }
        case 2: { XNode *to = pick(d, b, "Group"); XNode *up = to; while (up && up != n) up = up->parent; if (!up) kdbxw_copy_into(d, to, d, n); break; }
        case 3: kdbxw_move(n, pick(d, b, "Group"), NOW + (int)c); break;
        case 4: if (n != kdbxw_top(d)) kdbxw_drop(n); break;
        case 5: case 6: kdbxw_custom_set(c & 2 ? kdbxw_meta(d) : n, PICK(customs, b), PICK(jsons, c >> 2)); break;
        case 7: if (e) kdbxw_str_set(e, PICK(texts, b), PICK(texts, c), c & 1); break;
        case 8: if (e) kdbxw_str_del(e, PICK(texts, b)); break;
        case 9: kdbxw_child_set(n, "Tags", PICK(texts, b)); break;
        case 10: kdbxw_time_set(n, b & 1 ? "LastModificationTime" : "LocationChanged", b & 2 ? (int64_t)c : NOW + (int64_t)c - 100); break;
        case 11: if (e) kdbxw_history_push(e, (int)(b % 5) - 1); break;
        case 12: if (e) kdbxw_attach(d, e, PICK(texts, b), &in->p[0], in->n < 8 ? in->n : 8, 0); break;
        case 13: { pool_id(b, u); char *t = b64_encode(u, 16); kdbxw_child_set(kdbxw_meta(d), "RecycleBinUUID", t); sm_free(t); break; }
        case 14: kdbxw_delete(d, n, NOW); break;
        case 17: if (e) more(e, "String", PICK(texts, b), PICK(texts, c)); break;
        case 18: if (e && !kdbxw_attach(d, e, "(more)", (const uint8_t *)"abc", c % 3, 0)) again_named(e, "Binary", PICK(texts, b)); break;
        case 16: {                                           /* something a program may leave out of the file's own part */
            XNode *m = c & 1 ? xml_child(d->root, "Root") : kdbxw_meta(d), *k = m && m->nkids ? m->kids[b % (unsigned)m->nkids] : NULL;
            if (k && k != kdbxw_top(d)) kdbxw_drop(k);
            break;
        }
        case 15: { XNode *k = n->nkids ? n->kids[b % (unsigned)n->nkids] : NULL; if (k && strcmp(k->name, "Group") && strcmp(k->name, "Entry")) kdbxw_drop(k); break; }
        }
    }
}

static int with_id(const XNode *g, const char *id) {
    int n = 0;
    char h[33];
    uint8_t u[16];
    for (int i = 0; i < g->nkids; i++) {
        if (!strcmp(g->kids[i]->name, "Group")) n += with_id(g->kids[i], id);
        if (strcmp(g->kids[i]->name, "Entry") || kdbxw_uuid(g->kids[i], u)) continue;
        for (int k = 0; k < 16; k++) snprintf(h + 2 * k, 3, "%02x", u[k]);
        n += !strcmp(h, id);
    }
    return n;
}

/* the fields that hold something or have a name. An empty one that isn't sent back stays in the file */
static int full(const VEntry *e) { int n = 0; for (int i = 0; i < e->nf; i++) n += e->f[i].v[0] || (e->f[i].l && e->f[i].l[0]); return n; }

/* what the interface does */
static void person(KdbxDoc *d, In *in, int steps) {
    VModel m;
    NEED(!kmap_load(&m, d));
    while (steps-- && in->n) {
        unsigned op = take(in), a = take(in), b = take(in);
        VEntry *e = m.n ? m.e[a % (unsigned)m.n] : NULL;
        static const char *const cats[] = { "internet", "general", "u1", "u2", "nowhere", "mailkeys", "cards" };
        static const char *const lists[] = { "[]", "[{\"id\":\"u1\",\"name\":\"A2\",\"icon\":\"key\"}]", "[{\"id\":\"u1\",\"name\":\"A\",\"parent\":\"u2\"},{\"id\":\"u2\",\"name\":\"B\",\"parent\":\"u1\"}]", "[{\"id\":\"u5\",\"name\":\"\",\"parent\":\"finance\"},3]" };
        VField *f = e && e->nf ? &e->f[b % (unsigned)e->nf] : NULL;
        switch (op % 12) {
        case 0: if (e) { sm_free(e->cat); e->cat = sm_strdup(PICK(cats, b)); } break;
        case 1: if (e) e->trash = e->trash ? 0 : NOW; break;
        case 2: if (e) e->fav = !e->fav; break;
        case 3: if (e) vm_remove(&m, e->id); break;
        case 4: sm_free(m.cats); m.cats = sm_strdup(PICK(lists, b)); break;
        case 5: if (e && e->nf) { sm_free(e->f[0].v); e->f[0].v = sm_strdup(PICK(texts, b)); e->modified++; } break;
        case 6: { Vj j; VEntry *o; char err[64], s[120]; snprintf(s, sizeof s, "{\"cat\":\"%s\",\"title\":\"n%u\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"%u\"}]}", PICK(cats, b), a, b); if (m.n < 60 && !vj_parse(&j, s, strlen(s))) { vm_upsert(&m, &j, 0, &o, err, sizeof err); vj_free(&j); } break; }
        case 7: if (e && e->natt) { VAtt *t = &e->att[b % (unsigned)e->natt]; sm_free(t->name); sm_free(t->mime); memmove(t, t + 1, sizeof *t * (size_t)(e->att + --e->natt - t)); } break;
        case 9: if (f) { sm_free(f->k); sm_free(f->t); sm_free(f->l); sm_free(f->v); memmove(f, f + 1, sizeof *f * (size_t)(e->f + --e->nf - f)); } break;
        case 10: if (f) { sm_free(f->l); f->l = sm_strdup(PICK(texts, b / (unsigned)e->nf)); } break;
        case 11: if (f) { sm_free(f->v); f->v = sm_strdup(PICK(texts, b / (unsigned)e->nf)); } break;
        case 8: if (e) { sm_free(e->notes); e->notes = sm_strdup(PICK(texts, b)); } break;
        }
    }
    NEED(!kmap_store(d, &m, NOW + 1));
    /* no field took another's place. (Of two entries with one id, which is shown can change) */
    VModel v;
    NEED(!kmap_load(&v, d));
    for (int i = 0; i < m.n; i++) {
        const VEntry *x = m.e[i], *y = vm_find(&v, x->id);
        if (x->mailkey || x->sealed || !y || with_id(kdbxw_top(d), x->id) != 1) continue;
        if (full(y) != full(x) || y->natt != x->natt) { size_t z; char *s = vm_dump(&m, &z), *t = vm_dump(&v, &z); fprintf(stderr, "%s\n%s\n", s ? s : "", t ? t : ""); }
        NEED(full(y) == full(x) && y->natt == x->natt);
    }
    vm_free(&v);
    vm_free(&m);
}

/* reads, and storing what was read changes nothing; then through a file */
static void sound(KdbxDoc *d) {
    VModel m, v;
    KdbxDoc c, f;
    uint8_t *b;
    size_t n;
    char err[64] = "", where[256];
    NEED(!kmap_load(&m, d));
    NEED(!kdbxw_write(d, COMP, &b, &n, err, sizeof err));
    NEED(!kdbxw_open(&c, b, n, COMP, err, sizeof err) && !kdbxw_open(&f, b, n, COMP, err, sizeof err));
    sm_free(b);
    NEED(!kmap_store(&c, &m, NOW + 2));
    if (!kdbxw_equal(&f, &c, where, sizeof where)) { fprintf(stderr, "changed: %s\n", where); NEED(!"storing what was read changed something"); }
    NEED(!kmap_load(&v, &f));
    if (!kmap_same(&m, get, d, &v, get, &f, where, sizeof where)) { fprintf(stderr, "differs: %s\n", where); NEED(!"the file reads otherwise"); }
    vm_free(&m);
    vm_free(&v);
    kdbxw_free(&c);
    kdbxw_free(&f);
}

/* the file read again, perhaps from a program that doesn't write Meta */
static void again(KdbxDoc *d, int bare) {
    uint8_t *b;
    size_t n;
    char err[64];
    if (bare) kdbxw_drop(kdbxw_meta(d));
    NEED(!kdbxw_write(d, COMP, &b, &n, err, sizeof err));
    kdbxw_free(d);
    NEED(!kdbxw_open(d, b, n, COMP, err, sizeof err) && kdbxw_meta(d));
    sm_free(b);
}

/* contents that no entry uses; they are one of a few, so that both sides have some of the same */
static void of_nobody(KdbxDoc *d, unsigned what) {
    for (unsigned i = 0; i < 4; i++) if (what >> i & 1) {
        int k = kdbxw_bin(d, (const uint8_t *)"xyz", i, i & 1);
        NEED(k >= 0);
        d->bins[k].loose = 1;
    }
}
static int has_bin(const KdbxDoc *d, const KdbxBin *b) {
    for (int i = 0; i < d->nbins; i++) if (d->bins[i].len == b->len && d->bins[i].flags == b->flags && !memcmp(d->bins[i].data, b->data, b->len)) return 1;
    return 0;
}

static void one(const uint8_t *p, size_t n) {
    In in = { p, n };
    unsigned how = take(&in), k = take(&in), bare = take(&in);
    KdbxDoc o, t;
    KSnap s = { 0 };
    KMerge r;
    base_file(&o);
    hostile(&o, &in, (int)(k & 15));                         /* what both have in common */
    base_file(&t);
    kdbxw_free(&t);
    {   /* theirs starts as a copy of ours */
        uint8_t *b;
        size_t bn;
        char err[64];
        NEED(!kdbxw_write(&o, COMP, &b, &bn, err, sizeof err) && !kdbxw_open(&t, b, bn, COMP, err, sizeof err));
        sm_free(b);
    }
    if (how & 1) NEED(!ksnap_take(&s, &o));
    if (how & 2 && s.n) {                                    /* a snapshot that isn't what it says */
        for (int i = 0; i < 4; i++) { KSnapItem *x = &s.v[take(&in) % (unsigned)s.n]; *x = s.v[take(&in) % (unsigned)s.n]; if (take(&in) & 1) x->group = !x->group; }
        char *txt = ksnap_text(&s);
        KSnap q;
        if (!ksnap_parse(&q, txt)) { if (how & 4) { ksnap_free(&s); s = q; } else ksnap_free(&q); }
        sm_free(txt);
    }
    hostile(&t, &in, (int)(k >> 4));
    unsigned alone = bare >> 2;
    of_nobody(&o, alone & 15);
    if (alone >> 4) of_nobody(&t, alone >> 4 | (alone & 1) << 3);
    if (bare & 1) again(&o, 1);
    if (bare & 2) again(&t, 1);
    person(&o, &in, (int)(how >> 3 & 7));
    if (how & 64) hostile(&o, &in, 6);
    NEED(!kmap_merge(&t, &o, s.v ? &s : NULL, NULL, 0, NOW + 3, &r));
    merges++;
    for (int i = 0; i < o.nbins; i++) NEED(!o.bins[i].loose || has_bin(&t, &o.bins[i]));
    conflicts += (unsigned)r.n;
    sound(&t);
    for (int i = 0; i < r.n && i < 4; i++) kmap_swap(&t, r.v[i].id, i & 1 ? r.v[i].other : NULL, NOW + 4, NULL);
    if (r.n) sound(&t);
    person(&t, &in, 4);
    sound(&t);
    kmerge_free(&r);
    ksnap_free(&s);
    kdbxw_free(&o);
    kdbxw_free(&t);
}

#define COVFUZZ_CASE "build/kdbxmap-fuzz.case"
#include "covfuzz.h"

#define MAXSEEDS 20000
static struct { uint8_t *p; size_t n; } seeds[MAXSEEDS];
static int nseeds;
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static void add_seed(const uint8_t *p, size_t n) { if (nseeds < MAXSEEDS && (seeds[nseeds].p = malloc(n + 1))) { memcpy(seeds[nseeds].p, p, n); seeds[nseeds++].n = n; } }

int main(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "case")) {
        FILE *f = fopen(argv[2], "rb");
        if (!f) return 2;
        curn = fread(cur, 1, sizeof cur, f);
        fclose(f);
        one(cur, curn);
        puts("no failure");
        return 0;
    }
    int secs = argc > 1 ? atoi(argv[1]) : 5;
    rs = argc > 2 ? strtoull(argv[2], NULL, 0) * 0x9e3779b97f4a7c15ull | 1 : 88172645463325252ull;
    signal(SIGABRT, on_abort);
    __sanitizer_set_death_callback(on_death);
    unsigned long runs = 0, places = 0;
    for (int i = 0; i < 40; i++) { uint8_t b[160]; for (size_t k = 0; k < sizeof b; k++) b[k] = (uint8_t)rnd(); b[2] = (uint8_t)(i * 7); add_seed(b, sizeof b); }
    /* an entry with the same name twice, and one whose note gives two fields one attribute; then each thing a person does to a field.
     * how: that many of their steps; k: that many of ours; one step: what, which entry, with what */
    static const uint8_t twice[][16] = { { 17, 0, 1, 10, 17, 0, 1, 12, 7, 0, 1, 5 }, { 17, 0, 3, 1, 17, 0, 5, 12, 17, 0, 5, 10 }, { 17, 0, 8, 10, 17, 0, 8, 15, 17, 0, 9, 10 }, { 7, 0, 1, 1, 7, 0, 8, 10, 5, 0, 0, 9 << 2 | 1 }, { 18, 0, 16, 1, 18, 0, 16, 2, 18, 0, 16, 1 } };
    for (size_t i = 0; i < sizeof twice / sizeof *twice; i++) for (unsigned op = 7; op < 12; op++) for (unsigned f = 0; f < 6; f++) {
        uint8_t b[64] = { 2 << 3, 3, 0 };
        memcpy(b + 3, twice[i], 12);
        b[15] = (uint8_t)op; b[17] = (uint8_t)f;
        b[18] = 10; b[20] = (uint8_t)(f + 1);
        add_seed(b, sizeof b);
    }
    int first = nseeds;
    for (int i = 0; i < nseeds; i++) { memcpy(cur, seeds[i].p, curn = seeds[i].n); runs_new(cur, curn); }
    for (time_t end = time(NULL) + secs; time(NULL) < end;) for (int q = 0; q < 16; q++, runs++) {
        int s = (int)(rnd() % (uint32_t)nseeds);
        memcpy(cur, seeds[s].p, curn = seeds[s].n);
        for (int k = 1 + (int)(rnd() % 4); k--;) {
            size_t at = rnd() % (uint32_t)(curn ? curn : 1), l = 4 * (1 + rnd() % 8);
            switch (rnd() % 5) {
            case 0: case 1: cur[at] = (uint8_t)rnd(); break;
            case 2: if (curn + l < MAXN) { memmove(cur + at + l, cur + at, curn - at); for (size_t z = 0; z < l; z++) cur[at + z] = (uint8_t)rnd(); curn += l; } break;
            case 3: if (at + l < curn) { memmove(cur + at, cur + at + l, curn - at - l); curn -= l; } break;
            case 4: { int o = (int)(rnd() % (uint32_t)nseeds); size_t from = rnd() % (uint32_t)(seeds[o].n ? seeds[o].n : 1), m = seeds[o].n - from; if (at + m < MAXN) { memcpy(cur + at, seeds[o].p + from, m); if (at + m > curn) curn = at + m; } break; }
            }
        }
        if (runs_new(cur, curn)) add_seed(cur, curn);
    }
    for (size_t i = 0; i < sizeof seen; i++) places += seen[i] != 0;
    printf("kdbxmap-fuzz: %lu cases in %d s, %d kept for reaching new code (%lu places); %lu merges, %lu conflicts\n", runs, secs, nseeds - first, places, merges, conflicts);
    for (int i = 0; i < nseeds; i++) free(seeds[i].p);
    return 0;
}
