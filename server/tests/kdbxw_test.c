/* kdbxw_test.c — the KDBX 4.1 writer (src/vault/kdbxw.c) against our own reader (kdbx.c): round trips with every cipher,
 * KDF and compression, the real KeePass and KeePassXC files of tests/import/ rewritten, what other programs wrote and we
 * don't know, text XML can't carry, tampering, truncation, and every allocation failing once. With ASan/UBSan and smem
 * over malloc (import_smem_shim.c); KDBXW_ARENA builds the same without sanitizers over the real arena, and also checks
 * that nothing decrypted touched the libc heap. KeePassXC itself is asked by tests/kdbxw_cli.sh. */
#include "vault/kdbxw.c"
#include "kdbxw_v3.h"

#include <time.h>

#define DIR "tests/import/"
#define PW "lordos-prueba"
#define NOW 1798000000

static int fails, total;
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) check_(!!(c), w, __LINE__)
static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }

#ifdef KDBXW_ARENA
static long heap_calls;
void *__real_malloc(size_t n);
void *__real_calloc(size_t a, size_t b);
void *__real_realloc(void *p, size_t n);
void *__wrap_malloc(size_t n) { heap_calls++; return __real_malloc(n); }
void *__wrap_calloc(size_t a, size_t b) { heap_calls++; return __real_calloc(a, b); }
void *__wrap_realloc(void *p, size_t n) { heap_calls++; return __real_realloc(p, n); }
#else
extern long sm_test_fail;
extern size_t sm_test_peak;
#endif

static const uint8_t COMP[32] = { 1, 2, 3, 4, 5 };
static const KdbxKdf FAST = { KDBX_KDF_AES, 2, 0, 1 };

static uint8_t *slurp(const char *name, size_t *n) {
    char p[256];
    snprintf(p, sizeof p, DIR "%s", name);
    FILE *f = fopen(p, "rb");
    if (!f) { printf("missing %s\n", p); exit(2); }
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    rewind(f);
    uint8_t *b = malloc(*n + 1);
    if (fread(b, 1, *n, f) != *n) exit(2);
    fclose(f);
    return b;
}

/* writes d, opens it again and compares; the second document in *back if asked for */
static int round_trip(KdbxDoc *d, const uint8_t comp[32], KdbxDoc *back, const char *what) {
    uint8_t *f;
    size_t n;
    char err[64] = "", where[256] = "";
    KdbxDoc e;
    if (kdbxw_write(d, comp, &f, &n, err, sizeof err)) { printf("  %s: write: %s\n", what, err); return 0; }
    int r = kdbxw_open(&e, f, n, comp, err, sizeof err);
    sm_free(f);
    if (r) { printf("  %s: open: %s\n", what, err); return 0; }
    r = kdbxw_equal(d, &e, where, sizeof where);
    if (!r) printf("  %s: differs at %s\n", what, where);
    if (back) *back = e; else kdbxw_free(&e);
    return r;
}

/* the kinds of thing Passwords keeps, as docs/PASSWORDS-KDBX.md maps them */
static void fill(KdbxDoc *d) {
    static const uint8_t id[16] = { 0xaa, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    XNode *top = kdbxw_top(d);
    XNode *net = kdbxw_group_add(top, "Internet", NULL, NOW), *cards = kdbxw_group_add(top, "Tarjetas & más", NULL, NOW);
    XNode *e = kdbxw_entry_add(net, id, NOW);
    ok(e && !kdbxw_str_set(e, "Title", "Bank <\"&'>", 0) && !kdbxw_str_set(e, "UserName", "ana@example.com", 0) &&
       !kdbxw_str_set(e, "Password", "p@ss\xc3\xb1 \xf0\x9f\x94\x91", 1) && !kdbxw_str_set(e, "URL", "https://e.com/?a=1&b=2", 0) &&
       !kdbxw_str_set(e, "Notes", "  one\r\ntwo\tthree\n ", 0) && !kdbxw_str_set(e, "KP2A_URL", "https://www.e.com", 0) &&
       !kdbxw_str_set(e, "otp", "otpauth://totp/e.com:ana?secret=JBSWY3DPEHPK3PXP&period=30&digits=6&issuer=e.com", 1) &&
       !kdbxw_str_set(e, "Empty", "", 0) && !kdbxw_str_set(e, "Empty hidden", "", 1), "strings");
    const char *tags[] = { "work", "dos palabras" };
    ok(!kdbxw_tags_set(e, tags, 2) && !kdbxw_custom_set(e, "LordOS_Item", "{\"cat\":\"internet\"}"), "tags and custom data");
    ok(!kdbxw_attach(d, e, "a.txt", (const uint8_t *)"hello", 5, 0) && !kdbxw_attach(d, e, "b.txt", (const uint8_t *)"hello", 5, 0) &&
       !kdbxw_attach(d, e, "empty", NULL, 0, 1), "attachments");
    ok(d->nbins == 2, "the same contents are stored once");
    ok(!kdbxw_history_push(e, 20) && !kdbxw_str_set(e, "Password", "second", 1) && !kdbxw_time_set(e, "LastModificationTime", NOW + 5), "history");
    XNode *c = kdbxw_entry_add(cards, NULL, NOW);
    ok(c && !kdbxw_str_set(c, "Title", "Visa", 0) && !kdbxw_str_set(c, "Card number", "4111111111111111", 1) && !kdbxw_str_set(c, "CVV", "123", 1), "card");
    XNode *gone = kdbxw_entry_add(net, NULL, NOW), *binned = kdbxw_entry_add(net, NULL, NOW);
    ok(gone && binned && !kdbxw_str_set(binned, "Title", "binned", 0) && !kdbxw_recycle(d, binned, "Recycle Bin", NOW) && !kdbxw_delete(d, gone, NOW), "bin and delete");
    ok(!kdbxw_custom_set(kdbxw_meta(d), "LordOS_Settings", "{\"autolock\":300}") && !kdbxw_custom_set(net, "LordOS_Category", "internet"), "custom data");
    ok(!kdbxw_public_set(d, "LordOS_Slots", (const uint8_t *)"\0\1\2\xff", 4), "public custom data");
}

static void test_combinations(void) {
    static const KdbxKdf kdfs[] = { { KDBX_KDF_AES, 1000, 0, 1 }, { KDBX_KDF_ARGON2D, 2, 64, 2 }, { KDBX_KDF_ARGON2ID, 3, 1024, 4 } };
    for (int cipher = 0; cipher < 3; cipher++) for (int gz = 0; gz < 2; gz++) for (int k = 0; k < 3; k++) {
        KdbxDoc d, b;
        char w[64];
        snprintf(w, sizeof w, "cipher %d gzip %d kdf %d", cipher, gz, k);
        ok(!kdbxw_new(&d, "Test", NOW), "new");
        d.cipher = cipher; d.gzip = gz; d.kdf = kdfs[k];
        fill(&d);
        ok(round_trip(&d, COMP, &b, w), w);
        /* and once more from what was read: nothing drifts */
        ok(round_trip(&b, COMP, NULL, w), "second round trip");
        kdbxw_free(&b);
        kdbxw_free(&d);
    }
}

static void test_values(void) {
    KdbxDoc d, b;
    static const uint8_t id[16] = { 0xaa, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    kdbxw_new(&d, "Test", NOW);
    d.kdf = FAST;
    fill(&d);
    if (!round_trip(&d, COMP, &b, "values")) { ok(0, "values"); kdbxw_free(&d); return; }
    XNode *e = kdbxw_find(&b, "Entry", id);
    int prot = -1;
    size_t n = 0;
    ok(e && eq(kdbxw_str(e, "Title", &prot), "Bank <\"&'>") && !prot, "title");
    ok(eq(kdbxw_str(e, "Notes", NULL), "  one\r\ntwo\tthree\n "), "white space and CR kept");
    ok(eq(kdbxw_str(e, "Password", &prot), "second") && prot, "protected");
    ok(eq(kdbxw_str(e, "Empty hidden", &prot), "") && prot, "empty and protected");
    ok(!kdbxw_str(e, "Nothing", NULL), "a string that isn't there");
    ok(eq(xml_text(xml_child(e, "Tags")), "work;dos palabras"), "tags");
    ok(kdbxw_time(e, "CreationTime") == NOW && kdbxw_time(e, "LastModificationTime") == NOW + 5, "times");
    const KdbxBin *a = kdbxw_attachment(&b, e, "b.txt");
    ok(a && a->len == 5 && !memcmp(a->data, "hello", 5) && (a = kdbxw_attachment(&b, e, "empty")) && !a->len && a->flags == 1, "attachments");
    XNode *h = xml_child(xml_child(e, "History"), "Entry");
    ok(h && eq(kdbxw_str(h, "Password", NULL), "p@ss\xc3\xb1 \xf0\x9f\x94\x91") && !xml_child(h, "History"), "history has the version before");
    const uint8_t *p = kdbxw_public(&b, "LordOS_Slots", &n);
    ok(p && n == 4 && !memcmp(p, "\0\1\2\xff", 4) && !kdbxw_public(&b, "Other", &n), "public custom data");
    ok(eq(kdbxw_custom(e, "LordOS_Item"), "{\"cat\":\"internet\"}"), "custom data");
    XNode *del = xml_child(xml_child(b.root, "Root"), "DeletedObjects");
    ok(del && del->nkids == 1 && xml_child(del->kids[0], "DeletionTime"), "the deleted entry leaves its record");
    /* changes */
    ok(kdbxw_str_del(e, "Empty") == 1 && !kdbxw_str_del(e, "Empty") && kdbxw_detach(e, "a.txt") == 1 && !kdbxw_attachment(&b, e, "a.txt"), "delete");
    ok(!kdbxw_custom_set(e, "LordOS_Item", NULL) && !kdbxw_custom(e, "LordOS_Item"), "custom data removed");
    ok(!kdbxw_public_set(&b, "Second", (const uint8_t *)"x", 1) && !kdbxw_public_set(&b, "LordOS_Slots", NULL, 0) &&
       !kdbxw_public(&b, "LordOS_Slots", &n) && kdbxw_public(&b, "Second", &n) && !kdbxw_public_set(&b, "Second", NULL, 0) && !b.nouter, "public removed");
    for (int i = 0; i < 25; i++) kdbxw_history_push(e, 20);
    int hn = xml_child(e, "History")->nkids;
    ok(hn == 20 && !kdbxw_history_push(e, 3) && xml_child(e, "History")->nkids == 3 && !kdbxw_history_push(e, 0) && !xml_child(e, "History")->nkids, "history is bounded");
    kdbxw_detach(e, "b.txt");
    kdbxw_detach(e, "empty");
    KdbxDoc c;
    ok(round_trip(&b, COMP, &c, "after the changes") && c.nbins == 0, "attachments nobody has are gone from the file");
    kdbxw_free(&c);
    kdbxw_free(&b);
    kdbxw_free(&d);
}

static void test_text(void) {
    KdbxDoc d, b;
    kdbxw_new(&d, "Test", NOW);
    d.kdf = FAST;
    XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
    int prot = 0;
    ok(!kdbxw_str_set(e, "Bell", "a\x07" "b", 0) && !kdbxw_str_set(e, "Latin-1", "caf\xe9", 0), "values XML can't carry are taken");
    ok(kdbxw_str(e, "Bell", &prot) && prot && kdbxw_str(e, "Latin-1", &prot) && prot, "and stored protected");
    ok(kdbxw_str_set(e, "a\x01", "x", 0) == -1 && kdbxw_child_set(kdbxw_top(&d), "Name", "\xff") == -1 && kdbxw_child_set(e, "a b", "x") == -1 &&
       kdbxw_attach(&d, e, "\x02", NULL, 0, 0) == -1 && kdbxw_custom_set(e, "k", "\x03") == -1, "names XML can't carry are refused");
    const char *bad[] = { "a;b" }, *bad2[] = { "a,b" };
    ok(kdbxw_tags_set(e, bad, 1) == -1 && kdbxw_tags_set(e, bad2, 1) == -1, "a tag with a separator is refused");
    /* a NUL inside a protected value, as another program could write it */
    kdbxw_str_set(e, "Nul", "abc", 1);
    char *z = sm_strndup("a\0c", 3);
    xml_set_text(xml_child(keyed(e, "String", "Nul"), "Value"), z, 3);
    ok(round_trip(&d, COMP, &b, "odd text"), "odd text");
    XNode *v = xml_child(keyed(b.root->kids[1]->kids[0]->kids[b.root->kids[1]->kids[0]->nkids - 1], "String", "Nul"), "Value");
    ok(v && v->tlen == 3 && !memcmp(v->text, "a\0c", 3), "every byte of a protected value");
    kdbxw_free(&b);
    /* the same outside a String: refused when writing, and said when opening */
    XNode *n = child(kdbxw_meta(&d), "DatabaseDescription");
    set_text(n, "\x01", 1);
    uint8_t *f;
    size_t len;
    char err[64] = "";
    ok(kdbxw_write(&d, COMP, &f, &len, err, sizeof err) == -1 && eq(err, "bad-text") && !f, "bad-text");
    static const char *const good[] = { "\xc2\x80", "\xed\x9f\xbf", "\xee\x80\x80", "\xef\xbf\xbd", "\xf4\x8f\xbf\xbf", "\t\n\r" };
    static const char *const wrong[] = { "\xc0\x80", "\xc1\xbf", "\xe0\x9f\xbf", "\xed\xa0\x80", "\xef\xbf\xbe", "\xef\xbf\xbf", "\xf0\x8f\xbf\xbf", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\x80", "\xe2\x82", "\x0b" };
    int all = 1;
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) all &= text_ok(good[i], strlen(good[i]));
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) all &= !text_ok(wrong[i], strlen(wrong[i]));
    ok(all, "UTF-8 and XML's characters");
    kdbxw_free(&d);
}

/* What another program wrote and we don't know */
static void test_unknown(void) {
    KdbxDoc d, b;
    static const uint8_t id[16] = { 0xaa, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    kdbxw_new(&d, "Test", NOW);
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 1, 64, 1 };
    fill(&d);
    XNode *e = kdbxw_find(&d, "Entry", id), *x = add(e, "FutureThing", NULL), *y = add(x, "ns:Inner", "text"), *s = add(x, "Secret", "hidden value");
    ok(x && y && s && !attr_set(y, "a-b", "1 < 2 & \"3\"\n\t") && !attr_set(s, "Protected", "true"), "unknown elements");
    add(kdbxw_meta(&d), "Whatever", "\n  ");
    kdbxw_str_set(e, "KPEX_PASSKEY_CREDENTIAL_ID", "abc", 1);
    d.outer = sm_realloc(d.outer, sizeof(KdbxFld) * 2);
    d.outer[1] = (KdbxFld){ 77, (uint8_t *)sm_strdup("future"), 6 };
    d.nouter = 2;
    d.inner = sm_alloc(sizeof(KdbxFld));
    d.inner[0] = (KdbxFld){ 9, (uint8_t *)sm_strdup("inner"), 5 };
    d.ninner = 1;
    /* the KDF's associated data and secret: they take part in the derivation */
    Buf k = { .max = 4096 };
    put_item(&k, 0x42, "A", "assoc", 5);
    put_item(&k, 0x42, "K", "secretkey", 9);
    put_item(&k, 0x18, "Note", "kept", 4);
    d.kdfx = k.p; d.kdfxlen = k.n;
    ok(round_trip(&d, COMP, &b, "unknown"), "unknown things are kept");
    e = kdbxw_find(&b, "Entry", id);
    x = xml_child(e, "FutureThing");
    ok(x && eq(xml_attr(xml_child(x, "ns:Inner"), "a-b"), "1 < 2 & \"3\"\n\t") && eq(xml_text(xml_child(x, "Secret")), "hidden value"), "and their values");
    ok(b.nouter == 2 && b.outer[1].id == 77 && b.ninner == 1 && b.inner[0].id == 9 && b.kdfxlen == k.n, "header fields");
    /* kdbxw_equal does see a difference */
    char where[200];
    kdbxw_str_set(e, "Password", "other", 1);
    ok(!kdbxw_equal(&d, &b, where, sizeof where) && eq(where, "/KeePassFile/Root/Group/Group/Entry/String/Value"), "a changed value is seen");
    kdbxw_free(&b);
    kdbxw_free(&d);
}

static int same_list(const ImpList *a, const ImpList *b) {
    if (a->n != b->n || a->ngroups != b->ngroups) return 0;
#define S(f) ((!x->f && !y->f) || eq(x->f, y->f))
    for (int i = 0; i < a->n; i++) {
        const ImpEntry *x = &a->v[i], *y = &b->v[i];
        if (!S(title) || !S(username) || !S(password) || !S(url) || !S(notes) || !S(otp) || !S(group)) return 0;
        if (x->ntags != y->ntags || x->nfields != y->nfields || x->natts != y->natts || x->created != y->created || x->modified != y->modified) return 0;
        for (int k = 0; k < x->nfields; k++) if (!eq(x->fields[k].key, y->fields[k].key) || !eq(x->fields[k].value, y->fields[k].value) || x->fields[k].type != y->fields[k].type) return 0;
        for (int k = 0; k < x->natts; k++) if (!eq(x->atts[k].name, y->atts[k].name) || x->atts[k].len != y->atts[k].len || memcmp(x->atts[k].data, y->atts[k].data, x->atts[k].len)) return 0;
    }
#undef S
    return 1;
}

static void test_real_files(void) {
    static const struct { const char *f, *key; int v3; } t[] = {
        { "kx3-aeskdf.kdbx", NULL, 1 }, { "kx4-aes-argon2d.kdbx", NULL, 0 }, { "kx4-chacha-argon2id-key.kdbx", "kx-keyfile.key", 0 },
        { "kx4-aes-argon2id-keyx.kdbx", "kx-keyfile2.keyx", 0 }, { "kx4-chacha-aeskdf.kdbx", NULL, 0 } };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        size_t n, kn = 0, m;
        uint8_t *f = slurp(t[i].f, &n), *k = t[i].key ? slurp(t[i].key, &kn) : NULL, comp[32], *out = NULL;
        char err[64] = "";
        KdbxDoc d;
        ok(!kdbx_composite(PW, k, kn, comp, err, sizeof err) && !kdbxw_open(&d, f, n, comp, err, sizeof err), t[i].f);
        ok(!!(d.notes & KDBXW_WAS_V3) == t[i].v3 && !(d.notes & (KDBXW_CANT_WRITE | KDBXW_LOST_REF)), "notes");
        if (t[i].v3) d.kdf.iter = 1000;                     /* keepassxc-cli set millions of rounds */
        ok(!kdbxw_write(&d, comp, &out, &m, err, sizeof err), "rewrite");
        ImpList a, b;
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        ok(!kdbx_parse(f, n, PW, k, kn, &a) && !kdbx_parse(out, m, PW, k, kn, &b) && a.n > 0 && same_list(&a, &b), "the importer reads the same from both");
        ok(rd32(out + 8) == rd32(f + 8), "of the version it was");
        ok(round_trip(&d, comp, NULL, t[i].f), "round trip");
        imp_free(&a);
        imp_free(&b);
        sm_free(out);
        kdbxw_free(&d);
        free(f);
        free(k);
    }
}

/* A 3.1 file's own ways: attachments by ID in Meta/Binaries or inside the entry, dates as text */
static void test_v3(void) {
    static const char x[] = "<KeePassFile><Meta><MasterKeyChanged>2024-03-05T10:20:30Z</MasterKeyChanged><Binaries>"
        "<Binary ID='4' Compressed='True'>H4sIAAAAAAACA8tIzcnJBwCGphA2BQAAAA==</Binary><Binary ID='0'>aGk=</Binary><Binary ID='9'>*bad*</Binary></Binaries></Meta><Root><Group>"
        "<Entry><Times><CreationTime>2024-03-05T10:20:30Z</CreationTime></Times>"
        "<Binary><Key>a</Key><Value Ref='0'/></Binary><Binary><Key>b</Key><Value Ref='4'/></Binary><Binary><Key>c</Key><Value>aW4=</Value></Binary>"
        "<Binary><Key>d</Key><Value Ref='9'/></Binary><Binary><Key>e</Key><Value Ref='77'/></Binary></Entry></Group></Root></KeePassFile>";
    KdbxDoc d;
    int *ids = NULL;
    Room room = { 1000, 0 };
    memset(&d, 0, sizeof d);
    d.kdf = FAST;
    d.root = xml_parse(x, sizeof x - 1, NULL);
    ok(d.root && !v3_bins(&d, &ids, &room) && !v3_times(d.root) && !fix_refs(&d, d.root, ids, &room) && room.left == 1000 - 9, "v3");
    sm_free(ids);
    XNode *e = xml_child(kdbxw_top(&d), "Entry");
    static const char *const want[] = { "a", "hi", "b", "hello", "c", "in", "d", "", "e", "" };
    for (int i = 0; i < 10; i += 2) {
        const KdbxBin *b = kdbxw_attachment(&d, e, want[i]);
        ok(b && b->len == strlen(want[i + 1]) && !memcmp(b->data, want[i + 1], b->len), want[i]);
    }
    ok(d.notes == KDBXW_LOST_REF && !xml_child(kdbxw_meta(&d), "Binaries"), "two are lost, and it says so");
    ok(kdbxw_time(e, "CreationTime") == 1709634030 && kdbxw_time(kdbxw_meta(&d), "MasterKeyChanged") == 1709634030 &&
       !strchr(xml_text(xml_child(kdbxw_meta(&d), "MasterKeyChanged")), '-'), "dates");
    d.major = 4;
    ok(round_trip(&d, COMP, NULL, "v3"), "written as 4.1");
    d.major = 3; d.minor = 1;
    ok(round_trip(&d, COMP, NULL, "v3"), "and as 3.1");
    kdbxw_free(&d);
}

/* A 3.1 file goes on being one, and what LordOS notes in its entries goes where a 3.1 file has a place for it */
/* contents no entry uses, left there by another program: they stay, in 3.1 and in 4.1. Those LordOS lets go of don't. */
static void test_loose(void) {
    static const char x[] = "<KeePassFile><Meta><Binaries><Binary ID='7'>bG9vc2U=</Binary><Binary ID='1'>aGk=</Binary><Binary ID='4' Protected='True'></Binary></Binaries></Meta>"
        "<Root><Group><UUID>AAAAAAAAAAAAAAAAAAAAAQ==</UUID><Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID><Binary><Key>f</Key><Value Ref='1'/></Binary></Entry></Group></Root></KeePassFile>";
    for (int four = 0; four < 2; four++) {
        KdbxDoc d, b, c;
        Buf f = { .max = 1u << 20 };
        char err[64] = "", where[200] = "";
        uint8_t *o = NULL;
        size_t n = 0;
        ok(!seal_v3(COMP, (const uint8_t *)x, sizeof x - 1, &f) && !kdbxw_open(&d, f.p, f.n, COMP, err, sizeof err) && d.nbins == 3 && d.bins[0].loose && !d.bins[1].loose && d.bins[2].loose, "two are of nobody");
        if (four) kdbxw_to4(&d);
        XNode *e = xml_child(kdbxw_top(&d), "Entry");
        ok(!kdbxw_attach(&d, e, "mine", (const uint8_t *)"mine", 4, 0) && kdbxw_detach(e, "mine") && d.nbins == 4, "one that LordOS let go of");
        ok(!kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && !kdbxw_verify(&d, o, n, COMP, err, sizeof err) && !kdbxw_open(&b, o, n, COMP, err, sizeof err), "written");
        ok(b.major == 3 + four && b.nbins == 3 && !b.bins[0].loose && b.bins[1].loose && b.bins[1].len == 5 && !memcmp(b.bins[1].data, "loose", 5) && b.bins[2].loose && !b.bins[2].len && b.bins[2].flags == 1, "they are there, and that one isn't");
        ok(kdbxw_equal(&d, &b, where, sizeof where), "the same");
        /* one more, one less, one different */
        b.bins[1].data[0] ^= 1;
        ok(!kdbxw_equal(&d, &b, where, sizeof where) && eq(where, "attachments"), "a changed one is noticed");
        b.bins[1].data[0] ^= 1;
        b.nbins = 2;
        ok(!kdbxw_equal(&d, &b, where, sizeof where) && !kdbxw_equal(&b, &d, where, sizeof where), "and a missing one");
        b.nbins = 3;
        /* into a document that has one of them: once */
        ok(!kdbxw_new(&c, "c", 1) && kdbxw_bin(&c, (const uint8_t *)"loose", 5, 0) == 0 && !kdbxw_loose_into(&c, &b) && !kdbxw_loose_into(&c, &b) && c.nbins == 2 && !c.bins[0].loose && c.bins[1].loose, "joined once, and one of ours stays ours");
        kdbxw_free(&c);
        int full = !kdbxw_new(&c, "c", 1);          /* a file can bring as many as there can be, and they don't take minutes */
        clock_t t0 = clock();
        KdbxDoc m = { 0 };
        full = full && !kdbxw_new(&m, "m", 1);
        for (int i = 0; full && i < 200000; i++) {
            KdbxDoc *x = i & 1 ? &c : &m;
            int k = bin_push(x, sm_alloc(4), 4, 0);
            full = k >= 0;
            if (full) { memcpy(x->bins[k].data, &i, 4); x->bins[k].loose = 1; }
        }
        ok(full && c.nbins == MAX_BINS && kdbxw_loose_into(&c, &m), "as many as there can be, and no room for more");
        for (int i = 0; i < m.nbins; i++) memcpy(m.bins[i].data, c.bins[MAX_BINS - 1 - i].data, 4);
        ok(!kdbxw_loose_into(&c, &m) && c.nbins == MAX_BINS, "the same ones the other way round");
        ok((double)(clock() - t0) / CLOCKS_PER_SEC < 20, "soon");
        kdbxw_free(&m);
        /* an entry uses it, and later doesn't */
        e = xml_child(kdbxw_top(&b), "Entry");
        ok(!kdbxw_attach(&b, e, "x", (const uint8_t *)"loose", 5, 0) && b.nbins == 3 && kdbxw_detach(e, "x") && kdbxw_equal(&d, &b, NULL, 0), "used for a while");
        sm_free(o); sm_free(f.p);
        kdbxw_free(&d); kdbxw_free(&b); kdbxw_free(&c);
    }
}

static void test_v3_stays(void) {
    static const char x[] = "<KeePassFile><Meta><Generator>G</Generator><SettingsChanged>0001-01-01T00:00:00Z</SettingsChanged>"
        "<Binaries><Binary ID='3' Protected='True'></Binary><Binary ID='1'>aGk=</Binary></Binaries>%s</Meta><Root><Group><UUID>AAAAAAAAAAAAAAAAAAAAAQ==</UUID>"
        "<Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID><Times><CreationTime>1970-01-01T00:00:00Z</CreationTime><LastModificationTime>2024-02-29T23:59:59Z</LastModificationTime><ExpiryTime>2023-02-31T00:00:00Z</ExpiryTime>"
        "<LastAccessTime>9999-12-31T23:59:59Z</LastAccessTime><LocationChanged>1969-07-20T20:17:40Z</LocationChanged></Times><String><Key>Title</Key><Value>t</Value></String>"
        "<Binary><Key>f</Key><Value Ref='1'/></Binary>%s<History><Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID><Times><LastModificationTime>2024-02-28T00:00:00Z</LastModificationTime></Times></Entry>"
        "<Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID><Times><LastModificationTime>2024-02-28T00:00:00Z</LastModificationTime></Times></Entry></History></Entry></Group></Root></KeePassFile>";
    static const char *const meta[] = { "", "<CustomData/>", "<CustomData><Item><Key>Plugin</Key><Value>v</Value></Item></CustomData>" };
    static const char *const own[] = { "", "<CustomData><Item><Key>Other</Key><Value>o</Value></Item></CustomData>" };
    for (int i = 0; i < 12; i++) {
        char t[4096], err[64] = "", where[200] = "";
        KdbxDoc d, b;
        Buf f = { .max = 1u << 20 };
        uint8_t *o = NULL;
        size_t n = 0;
        snprintf(t, sizeof t, x, meta[i % 3], own[i / 3 % 2]);
        ok(!seal_v3(COMP, (const uint8_t *)t, strlen(t), &f) && !kdbxw_open(&d, f.p, f.n, COMP, err, sizeof err) && d.major == 3 && (d.notes & KDBXW_WAS_V3), "open");
        d.gzip = i / 6;
        XNode *g = kdbxw_top(&d), *e = xml_child(g, "Entry"), *h = xml_child(e, "History");
        ok(!kdbxw_custom_set(e, "LordOS_Item", "{\"a\":\"<&>\"}") && !kdbxw_custom_set(g, "LordOS_Category", "c") && !kdbxw_custom_set(h->kids[1], "LordOS_Item", "past") &&
           !kdbxw_child_set(e, "PreviousParentGroup", "AAAAAAAAAAAAAAAAAAAAAQ==") && !kdbxw_str_set(e, "Password", "s3cret", 1) && !kdbxw_attach(&d, e, "hidden", (const uint8_t *)"xyz", 3, 1), "changed");
        ok(!kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && rd32(o + 8) == 0x00030001, "written as 3.1");
        ok(!kdbxw_verify(&d, o, n, COMP, err, sizeof err), "and it is the same");
        char *in = v3_inside(o, n, COMP);
        ok(in && strstr(in, "<CreationTime>1970-01-01T00:00:00Z<") && strstr(in, "<LastModificationTime>2024-02-29T23:59:59Z<") && strstr(in, "<LocationChanged>1969-07-20T20:17:40Z<") &&
           strstr(in, "<LastAccessTime>9999-12-31T23:59:59Z<") && strstr(in, "<SettingsChanged>0001-01-01T00:00:00Z<") && strstr(in, "<ExpiryTime>2023-02-31T00:00:00Z<"), "dates as text, also the odd ones");
        const char *r = in ? strstr(in, "<Root>") : NULL;
        ok(r && !strstr(r, "LordOS_") && !strstr(r, "PreviousParentGroup") && !strstr(r, "<CustomData") == !(i / 3 % 2) && strstr(in, "LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:now:0:LordOS_Item<") &&
           strstr(in, "LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:1709078400:1:LordOS_Item<") && !strstr(in, "s3cret") && !strstr(in, "eHl6"), "nothing that 3.1 doesn't have in the entries");
        sm_free(in);
        ok(!kdbxw_open(&b, o, n, COMP, err, sizeof err) && kdbxw_equal(&d, &b, where, sizeof where), "read back");
        if (where[0]) printf("  %d differs at %s\n", i, where);
        XNode *e2 = xml_child(kdbxw_top(&b), "Entry");
        ok(eq(kdbxw_custom(e2, "LordOS_Item"), "{\"a\":\"<&>\"}") && !kdbxw_custom(xml_child(e2, "History")->kids[0], "LordOS_Item") && eq(kdbxw_custom(xml_child(e2, "History")->kids[1], "LordOS_Item"), "past"), "each note in its place");
        /* another program made it 4.0, with our notes where they were */
        XNode *mc = child(kdbxw_meta(&b), "CustomData"), *it = add(mc, "Item", NULL);
        kdbxw_custom_set(e2, "LordOS_Item", NULL);
        ok(add(it, "Key", "LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:now:0:LordOS_Item") && add(it, "Value", "back"), "as it leaves them");
        it = add(mc, "Item", NULL);
        ok(add(it, "Key", "LordOS_In:AAAAAAAAAAAAAAAAAAAACQ==:now:0:LordOS_Item") && add(it, "Value", "of nobody"), "one of an entry that is gone");
        it = add(mc, "Item", NULL);
        ok(add(it, "Key", "LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:now:0:Else") && add(it, "Value", "not ours"), "one that isn't ours");
        b.major = 4; b.minor = 0;
        sm_free(o);
        ok(!kdbxw_write(&b, COMP, &o, &n, err, sizeof err), "4.x");
        kdbxw_free(&b);
        ok(!kdbxw_open(&b, o, n, COMP, err, sizeof err) && eq(kdbxw_custom(xml_child(kdbxw_top(&b), "Entry"), "LordOS_Item"), "back") && !kdbxw_custom(xml_child(kdbxw_top(&b), "Entry"), "Else"), "they are put back");
        XNode *cd = xml_child(kdbxw_meta(&b), "CustomData");
        int left = 0;
        for (int k = 0; cd && k < cd->nkids; k++) left += !strncmp(xml_text(xml_child(cd->kids[k], "Key")), "LordOS_In:", 10);
        ok(!left, "and the lost ones gone");
        kdbxw_free(&b);
        sm_free(o);
        /* what 3.1 can't hold is refused, never written as something else */
        d.kdf.alg = KDBX_KDF_ARGON2ID;
        ok(kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && eq(err, "old-format") && !o, "Argon2 isn't for 3.1");
        d.kdf.alg = KDBX_KDF_AES;
        ok(!kdbxw_public_set(&d, "x", (const uint8_t *)"y", 1) && kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && eq(err, "old-format"), "nor public data");
        kdbxw_to4(&d);
        ok(!kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && rd32(o + 8) == 0x00040001 && !kdbxw_verify(&d, o, n, COMP, err, sizeof err), "unless the person asks for 4.1");
        sm_free(o);
        kdbxw_free(&d);
        sm_free(f.p);
    }
}

/* Notes that lie, in the custom data of a 3.1 file: entries inside a note, that another one names; one that names what it is in; the same
 * twice; and entries where there shouldn't be any. Only what hangs from Root is an entry: the rest is left as it is, and the file is
 * written as 3.1 and as 4.1 and reads the same */
static void test_v3_lies(void) {
#define U1 "AAAAAAAAAAAAAAAAAAAAAQ=="
#define U2 "AAAAAAAAAAAAAAAAAAAAAg=="
#define U3 "AAAAAAAAAAAAAAAAAAAAAw=="
#define NOTE(u, name, v, more) "<Item><Key>LordOS_In:" u ":now:0:" name "</Key><Value>" v "</Value>" more "</Item>"
#define ENT(u, more) "<Entry><UUID>" u "</UUID>" more "</Entry>"
    static const struct { const char *meta, *more, *want; int left; } c[] = {
        /* an entry inside a note, which a later one names; and an earlier one */
        { NOTE(U2, "LordOS_Item", "a", ENT(U3, "")) NOTE(U3, "LordOS_Item", "b", ""), "", NULL, 1 },
        { NOTE(U3, "LordOS_Item", "b", "") NOTE(U2, "LordOS_Item", "a", ENT(U3, "")), "", NULL, 1 },
        { NOTE(U2, "LordOS_Item", "a", ENT(U3, "")) NOTE(U3, "PreviousParentGroup", U1, "") NOTE(U2, "LordOS_Item", "c", ""), "", "c", 1 },
        /* with the id of one that is there, and again; it isn't the one that is meant */
        { NOTE(U3, "LordOS_Item", "a", ENT(U2, "") ENT(U2, "")) NOTE(U2, "LordOS_Item", "b", ""), "", "b", 1 },
        /* a note that names the entry it is inside of */
        { "<Item><Key>x</Key><Value>y</Value>" ENT(U3, "<CustomData>" NOTE(U3, "LordOS_Item", "a", "") "</CustomData>") "</Item>" NOTE(U3, "LordOS_Item", "b", ""), "", NULL, 1 },
        /* two for one: the first */
        { NOTE(U2, "LordOS_Item", "a", "") NOTE(U2, "LordOS_Item", "b", ""), "", "a", 0 },
        /* entries with notes of ours in Meta and beside Root */
        { "<Item><Key>x</Key><Value>y</Value>" ENT(U2, "<PreviousParentGroup>" U1 "</PreviousParentGroup><CustomData><Item><Key>LordOS_Item</Key><Value>n</Value></Item></CustomData>") "</Item>" NOTE(U2, "LordOS_Item", "b", ""),
          "<Other>" ENT(U2, "<CustomData><Item><Key>LordOS_Item</Key><Value>n</Value></Item></CustomData>") "</Other><Root>" ENT(U3, "<PreviousParentGroup>" U1 "</PreviousParentGroup>") "</Root>", "b", 1 },
    };
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) for (int own = 0; own < 2; own++) {
        char x[4096], err[64] = "", where[160] = "";
        KdbxDoc d;
        Buf f = { .max = 1u << 20 };
        const uint8_t u2[16] = { [15] = 2 };
        snprintf(x, sizeof x, "<KeePassFile><Meta>%s%s%s</Meta><Root><Group><UUID>" U1 "</UUID>" ENT(U2, "%s") "</Group></Root>%s</KeePassFile>", "<CustomData>", c[i].meta, "</CustomData>",
                 own ? "<CustomData><Item><Key>LordOS_X</Key><Value>own</Value></Item></CustomData>" : "", c[i].more);
        ok(!seal_v3(COMP, (const uint8_t *)x, strlen(x), &f) && !kdbxw_open(&d, f.p, f.n, COMP, err, sizeof err), "notes that lie: it opens");
        sm_free(f.p);
        XNode *e = kdbxw_find(&d, "Entry", u2);
        const char *v = kdbxw_custom(e, "LordOS_Item");
        ok(c[i].want ? eq(v, c[i].want) : !v, "what the notes of its own say");
        ok(!own || eq(kdbxw_custom(e, "LordOS_X"), "own"), "and what it had");
        ok(!!xml_child(kdbxw_meta(&d), "CustomData") == c[i].left, "what isn't a note of ours stays");
        for (int four = 0; four < 2; four++) {
            uint8_t *o = NULL;
            size_t n = 0;
            KdbxDoc b;
            if (four) kdbxw_to4(&d);
            int fine = !kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && !kdbxw_open(&b, o, n, COMP, err, sizeof err);
            ok(fine && b.major == 3 + four, "written");
            if (fine) { ok(kdbxw_equal(&d, &b, where, sizeof where), "and it reads the same"); if (where[0]) printf("  %zu %d %d: %s\n", i, own, four, where); kdbxw_free(&b); }
            sm_free(o);
        }
        kdbxw_free(&d);
    }
}

/* A key file alone, and the same key file with an empty password, are two keys. Nothing typed opens both; and with no key file it is
 * the empty password */
static void test_blank(void) {
    static const uint8_t kf[] = "a key file of any kind";
    for (int which = 0; which < 3; which++) for (int v = 3; v < 5; v++) {
        uint8_t c[32], other[32], *o;
        size_t n;
        char err[64];
        KdbxDoc d;
        ImpList l;
        ok(!kdbx_composite(which ? "" : NULL, which < 2 ? kf : NULL, which < 2 ? sizeof kf : 0, c, err, sizeof err) &&
           !kdbx_composite(which ? NULL : "", kf, sizeof kf, other, err, sizeof err) && memcmp(c, other, 32), "two keys");
        kdbxw_new(&d, "T", 1700000000);
        d.kdf = FAST;
        d.major = v;
        kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, 1700000000), "Title", "t", 0);
        ok(!kdbxw_write(&d, c, &o, &n, err, sizeof err), "a file");
        memset(&l, 0, sizeof l);
        ok(!kdbx_parse(o, n, "", which < 2 ? kf : NULL, which < 2 ? sizeof kf : 0, &l) && l.n == 1 && !l.err[0], "nothing typed opens it");
        imp_free(&l);
        memset(&l, 0, sizeof l);
        ok(kdbx_parse(o, n, "x", which < 2 ? kf : NULL, which < 2 ? sizeof kf : 0, &l) && eq(l.err, "bad-password"), "something typed doesn't");
        imp_free(&l);
        memset(&l, 0, sizeof l);
        ok(kdbx_parse(o, n, "", (const uint8_t *)"another", 7, &l) && eq(l.err, "bad-password"), "nor another key file");
        imp_free(&l);
        sm_free(o);
        kdbxw_free(&d);
    }
}

/* 4.0 stays 4.0, until an entry remembers the group it came from */
static void test_v40(void) {
    KdbxDoc d, b;
    uint8_t *o;
    size_t n;
    char err[64];
    kdbxw_new(&d, "T", 1700000000);
    d.kdf = FAST;
    d.minor = 0;
    XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, 1700000000), *g = kdbxw_group_add(kdbxw_top(&d), "G", NULL, 1700000000);
    kdbxw_str_set(e, "Title", "t", 0);
    kdbxw_custom_set(e, "LordOS_Item", "{}");
    ok(!kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && rd32(o + 8) == 0x00040000, "4.0");
    ok(!kdbxw_open(&b, o, n, COMP, err, sizeof err) && b.major == 4 && b.minor == 0 && kdbxw_equal(&d, &b, NULL, 0), "the same");
    kdbxw_free(&b);
    sm_free(o);
    ok(!kdbxw_move(e, g, 1700000001) && !kdbxw_write(&d, COMP, &o, &n, err, sizeof err) && rd32(o + 8) == 0x00040001, "4.1 when it has something of 4.1");
    sm_free(o);
    kdbxw_free(&d);
}

/* Small files that ask for a lot (security review of 2026-12-23) */
static void test_floods(void) {
    char err[64] = "", t[64];
    KdbxDoc d;
    uint8_t *zero = sm_alloc(1u << 20), *o;
    size_t zn = 0, m = 0, keep_w = kdbxw_max_plain, keep = kdbx_max_payload;
    uint8_t *gz = gz_pack(zero, 1u << 20, 1u << 20, &zn);
    ok(gz && zn < 8192, "1 MiB in a few KB");
    ok((o = vstb_gunzip(gz, zn, 1u << 20, &m)) && m == 1u << 20, "exactly the limit");
    sm_free(o);
#ifndef KDBXW_ARENA
    sm_test_peak = 0;
#endif
    ok(!vstb_gunzip(gz, zn, (1u << 20) - 1, &m), "one over the limit");
    uint8_t end[4];
    memcpy(end, gz + zn - 4, 4);
    wr32(gz + zn - 4, 1000);
    ok(!vstb_gunzip(gz, zn, 1u << 30, &m), "more inside than it says");
    wr32(gz + zn - 4, 1u << 29);
    ok(!vstb_gunzip(gz, zn, 1u << 30, &m), "it says more than it could hold");
#ifndef KDBXW_ARENA
    ok(sm_test_peak <= 1001, "and nothing was allocated for it");
#endif
    memcpy(gz + zn - 4, end, 4);
    /* 40 of them: each fits, all together don't; in Meta (3.1's way) or inside the entry */
    char *b64 = b64_encode(gz, zn);
    kdbxw_max_plain = kdbx_max_payload = 16u << 20;
    uint8_t comp[32];
    kdbx_composite("pw", NULL, 0, comp, err, sizeof err);
    for (int inl = 0; inl < 2; inl++) for (int n = 10; n <= 40; n += 30) {
        Buf x = { .max = 4u << 20 }, f = { .max = 5u << 20 };
        puts0(&x, "<KeePassFile><Meta><Binaries>");
        for (int i = 0; !inl && i < n; i++) { snprintf(t, sizeof t, "<Binary ID='%d' Compressed='True'>", i); puts0(&x, t); puts0(&x, b64); puts0(&x, "</Binary>"); }
        puts0(&x, "</Binaries></Meta><Root><Group><Entry>");
        for (int i = 0; inl && i < n; i++) { puts0(&x, "<Binary><Key>a</Key><Value Compressed='True'>"); puts0(&x, b64); puts0(&x, "</Value></Binary>"); }
        puts0(&x, "</Entry></Group></Root></KeePassFile>");
        ok(!x.bad && !seal_v3(comp, x.p, x.n, &f), "v3 file");
        int r = kdbxw_open(&d, f.p, f.n, comp, err, sizeof err);
        ok(n == 10 ? !r && d.nbins == n : r && eq(err, "too-big"), "attachments are counted together");
        if (!r) kdbxw_free(&d);
        ImpList l;
        memset(&l, 0, sizeof l);
        r = kdbx_parse(f.p, f.n, "pw", NULL, 0, &l);
        ok(inl || (n == 10 ? !r : r && eq(l.err, "too-big")), "and by the importer");
        imp_free(&l);
        sm_free(x.p);
        sm_free(f.p);
    }
    /* the importer copies: one attachment named 40 times, and a long group name above 40,000 groups */
    for (int k = 0; k < 2; k++) {
        Buf x = { .max = 8u << 20 }, f = { .max = 9u << 20 };
        puts0(&x, "<KeePassFile><Meta><Binaries><Binary ID='0' Compressed='True'>");
        puts0(&x, b64);
        puts0(&x, "</Binary></Binaries></Meta><Root><Group><Group><Name>");
        for (int i = 0; k && i < 1000; i++) put8(&x, 'n');
        puts0(&x, "</Name><Entry>");
        for (int i = 0; !k && i < 40; i++) puts0(&x, "<Binary><Key>a</Key><Value Ref='0'/></Binary>");
        puts0(&x, "</Entry>");
        for (int i = 0; k && i < 40000; i++) puts0(&x, "<Group/>");
        puts0(&x, "</Group></Group></Root></KeePassFile>");
        ImpList l;
        memset(&l, 0, sizeof l);
        ok(!x.bad && !seal_v3(comp, x.p, x.n, &f) && kdbx_parse(f.p, f.n, "pw", NULL, 0, &l) && eq(l.err, "too-big"), "the importer's copies are bounded");
        imp_free(&l);
        ok(!kdbxw_open(&d, f.p, f.n, comp, err, sizeof err) && d.nbins == 1, "the document doesn't copy");
        kdbxw_free(&d);
        sm_free(x.p);
        sm_free(f.p);
    }
    kdbxw_max_plain = keep_w;
    kdbx_max_payload = keep;
    sm_free(b64);
    sm_free(gz);
    sm_free(zero);
    /* header fields, in and out: 1024 are kept, one more is refused */
    for (int inner = 0; inner < 2; inner++) for (int n = KDBX_MAX_FIELDS; n <= KDBX_MAX_FIELDS + 1; n++) {
        KdbxDoc b;
        Buf p = { 0 }, f = { 0 };
        uint8_t *w;
        size_t wn;
        kdbxw_new(&d, "T", NOW);
        d.kdf = FAST;
        d.gzip = 0;
        KdbxFld *a = sm_alloc(sizeof(KdbxFld) * (size_t)n);
        for (int i = 0; i < n; i++) a[i] = (KdbxFld){ 200, (uint8_t *)sm_strdup("v"), 1 };
        if (inner) { d.inner = a; d.ninner = n; } else { d.outer = a; d.nouter = n; }
        ok(!plaintext(&d, NULL, NULL, &p) && !seal(&d, COMP, &p, &f), "a flood");
        int r = kdbxw_open(&b, f.p, f.n, COMP, err, sizeof err);
        ok(n > KDBX_MAX_FIELDS ? r && eq(err, "too-big") : !r && kdbxw_equal(&d, &b, NULL, 0), "header fields are bounded");
        if (!r) kdbxw_free(&b);
        r = kdbxw_write(&d, COMP, &w, &wn, err, sizeof err);
        ok(n > KDBX_MAX_FIELDS ? r && eq(err, "too-big") : !r, "and never written");
        sm_free(w);
        sm_free(p.p);
        sm_free(f.p);
        kdbxw_free(&d);
    }
}

static void test_tamper(void) {
    for (int cipher = 0; cipher < 3; cipher++) {
        KdbxDoc d, b;
        uint8_t *f;
        size_t n;
        char err[64];
        kdbxw_new(&d, "T", NOW);
        d.kdf = FAST;
        d.cipher = cipher;
        kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, NOW), "Password", "x", 1);
        ok(!kdbxw_write(&d, COMP, &f, &n, err, sizeof err), "write");
        size_t caught = 0, cut = 0;
        for (size_t i = 0; i < n; i++) {
            f[i] ^= 1u << (i % 8);
            if (kdbxw_open(&b, f, n, COMP, err, sizeof err)) caught++; else kdbxw_free(&b);
            f[i] ^= 1u << (i % 8);
        }
        ok(caught == n, "every byte changed is noticed");
        for (size_t i = 0; i < n; i++) {
            uint8_t *c = malloc(i ? i : 1);
            memcpy(c, f, i);
            if (kdbxw_open(&b, c, i, COMP, err, sizeof err)) cut++; else kdbxw_free(&b);
            free(c);
        }
        ok(cut == n, "every truncation is noticed");
        printf("  cipher %d: %zu/%zu changed bytes and %zu/%zu cuts noticed\n", cipher, caught, n, cut, n);
        uint8_t other[32] = { 9 };
        ok(kdbxw_open(&b, f, n, other, err, sizeof err) == -1 && eq(err, "bad-password"), "wrong key");
        sm_free(f);
        kdbxw_free(&d);
    }
}

/* A derivation made before it is needed serves one write; and checking what was written runs no KDF */
static void test_ready(void) {
    KdbxDoc d;
    KdbxReady *r = sm_alloc(sizeof *r);
    uint8_t *a, *b;
    size_t n, m;
    char err[64] = "";
    kdbxw_new(&d, "T", NOW);
    fill(&d);
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 1, 64, 1 };
    ok(!kdbxw_ready(r, &d.kdf, COMP) && r->ok, "ready");
    d.ready = r;
    ok(!kdbxw_write(&d, COMP, &a, &n, err, sizeof err) && !r->ok, "used once");
    ok(memmem(a, 400, r->salt, 32) != NULL, "with its salt");
    ok(!kdbxw_verify(&d, a, n, COMP, err, sizeof err), "what was written holds the same");
    KdbxDoc e;
    ok(!kdbxw_open(&e, a, n, COMP, err, sizeof err) && kdbxw_equal(&d, &e, NULL, 0), "and opens for anyone with the key");
    kdbxw_free(&e);
    ok(!kdbxw_write(&d, COMP, &b, &m, err, sizeof err) && !memmem(b, 400, r->salt, 32), "the next write takes another salt");
    ok(kdbxw_verify(&d, a, n, COMP, err, sizeof err) == -1, "another file's derivation doesn't open it");
    ok(!kdbxw_ready(r, &d.kdf, COMP), "ready again");
    uint8_t other[32] = { 8 };
    sm_free(b);
    ok(!kdbxw_write(&d, other, &b, &m, err, sizeof err) && r->ok && !kdbxw_open(&e, b, m, other, err, sizeof err), "not for another key");
    kdbxw_free(&e);
    kdbxw_child_set(kdbxw_top(&d), "Name", "changed");
    ok(kdbxw_verify(&d, b, m, other, err, sizeof err) == -1 && eq(err, "corrupt"), "a difference is seen");
    sm_free(a); sm_free(b); sm_free(r);
    d.ready = NULL;
    /* copying between documents carries the attachments */
    kdbxw_new(&e, "U", NOW);
    e.kdf = FAST;
    XNode *c = kdbxw_copy_into(&e, kdbxw_top(&e), &d, kdbxw_top(&d)->kids[kdbxw_top(&d)->nkids - 1]);
    ok(c && round_trip(&e, COMP, NULL, "copied"), "copied");
    c = kdbxw_copy_into(&e, kdbxw_top(&e), &d, xml_child(kdbxw_top(&d), "Group"));
    XNode *en = xml_child(c, "Entry");
    const KdbxBin *k = en ? kdbxw_attachment(&e, en, "a.txt") : NULL;
    ok(k && k->len == 5 && !memcmp(k->data, "hello", 5), "with its attachments");
    kdbxw_free(&e);
    kdbxw_free(&d);
}

static void test_fresh(void) {
    KdbxDoc d;
    uint8_t *a, *b;
    size_t n, m;
    char err[64];
    kdbxw_new(&d, "T", NOW);
    d.gzip = 0;
    d.kdf = FAST;
    ok(!kdbxw_write(&d, COMP, &a, &n, err, sizeof err) && !kdbxw_write(&d, COMP, &b, &m, err, sizeof err) && n == m, "twice");
    KdbxRaw x, y;
    ok(!kdbx_read_raw(a, n, COMP, NULL, &x, err, sizeof err) && !kdbx_read_raw(b, m, COMP, NULL, &y, err, sizeof err), "read raw");
    ok(memcmp(x.kdf, y.kdf, x.kdflen), "a new KDF salt every time");
    ok(memcmp(a + 12 + 21 + 9 + 5, b + 12 + 21 + 9 + 5, 32) && memcmp(a + 12 + 21 + 9 + 37 + 5, b + 12 + 21 + 9 + 37 + 5, 12), "a new seed and nonce");
    Buf p1 = { 0 }, p2 = { 0 };
    ok(!plaintext(&d, NULL, NULL, &p1) && !plaintext(&d, NULL, NULL, &p2) && p1.n == p2.n && memcmp(p1.p + 14, p2.p + 14, 64), "a new inner key");
    sm_free(p1.p);
    sm_free(p2.p);
    kdbx_raw_free(&x);
    kdbx_raw_free(&y);
    sm_free(a);
    sm_free(b);
    kdbxw_free(&d);
}

static void test_limits(void) {
    KdbxDoc d;
    uint8_t *f, *big = calloc(1, 3u << 20);
    size_t n, keep = kdbxw_max_plain;
    char err[64] = "";
    kdbxw_new(&d, "T", NOW);
    d.kdf = FAST;
    XNode *g = kdbxw_top(&d), *g1 = NULL, *last = g;
    int deep = 0;
    while ((g = kdbxw_group_add(g, "g", NULL, NOW))) { if (!g1) g1 = g; last = g; deep++; }
    ok(deep > 100 && deep < 250, "nesting is bounded");
    ok(kdbxw_move(g1, last, NOW) == -1 && kdbxw_move(kdbxw_top(&d), last, NOW) == -1 && kdbxw_delete(&d, kdbxw_top(&d), NOW) == -1, "no loops");
    XNode *e = kdbxw_entry_add(last, NULL, NOW);
    ok(e, "an entry at the bottom");
    ok(round_trip(&d, COMP, NULL, "deep"), "deep");
    for (size_t i = 0; i < 3u << 20; i++) big[i] = (uint8_t)(i * 2654435761u >> 13);
    e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
    ok(!kdbxw_attach(&d, e, "big", big, (2u << 20) + 7, 0) && round_trip(&d, COMP, NULL, "several blocks"), "several blocks");
    d.cipher = KDBX_AES256;
    d.gzip = 0;
    ok(round_trip(&d, COMP, NULL, "several blocks, AES"), "several blocks, AES");
    kdbxw_max_plain = 2u << 20;
    ok(kdbxw_write(&d, COMP, &f, &n, err, sizeof err) == -1 && eq(err, "too-big") && !f, "too-big");
    kdbxw_max_plain = keep;
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 1, 8, 4 };
    ok(kdbxw_write(&d, COMP, &f, &n, err, sizeof err) == -1 && eq(err, "bad-kdf"), "bad-kdf");
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 1, 0x7fffffff, 1 };
    ok(kdbxw_write(&d, COMP, &f, &n, err, sizeof err) == -1 && eq(err, "kdf-memory"), "too much memory");
    kdbxw_free(&d);
    free(big);
}

static void test_gzip(void) {
    static const size_t sizes[] = { 0, 1, 2, 3, 4, 257, 258, 259, 600, 32767, 32768, 32769, 65534, 65535, 65536, 131070, 131071, 300000 };
    int bad = 0;
    for (size_t s = 0; s < sizeof sizes / sizeof *sizes; s++) for (int kind = 0; kind < 5; kind++) {
        size_t n = sizes[s], zn = 0, m = 0;
        uint8_t *in = malloc(n + 1);
        uint32_t r = 12345;
        for (size_t i = 0; i < n; i++) {
            r = r * 1103515245u + 12345u;
            in[i] = kind == 0 ? 0 : kind == 1 ? (uint8_t)(r >> 16) : kind == 2 ? (uint8_t)"<Entry><String>"[i % 15] : kind == 3 ? (uint8_t)("ab"[r >> 30 & 1]) : (uint8_t)(i % 32768 < 300 ? i % 251 : r >> 24);
        }
        uint8_t *z = gz_pack(in, n, 1u << 20, &zn), *o = z ? vstb_gunzip(z, zn, 1u << 20, &m) : NULL;
        if (!z || !o || (n && ( memcmp(o, in, n))) || m != n || zn > n + 18 + 5 * (n / 65535 + 1) + 5) bad++;
        sm_free(z);
        sm_free(o);
        free(in);
    }
    ok(!bad, "gzip");
}

#ifndef KDBXW_ARENA
/* every allocation fails once: an error, never a crash, a leak or a half-made file */
static void test_oom(void) {
    long steps[2] = { 0, 0 };
    for (int what = 0; what < 2; what++) for (long at = 1;; at++) {
        KdbxDoc d, b;
        uint8_t *f = NULL;
        size_t n = 0;
        char err[64] = "";
        int r;
        kdbxw_new(&d, "T", NOW);
        d.kdf = FAST;
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Password", "x", 1);
        kdbxw_attach(&d, e, "a", (const uint8_t *)"hello", 5, 0);
        kdbxw_public_set(&d, "P", (const uint8_t *)"v", 1);
        if (what == 0) { sm_test_fail = at; r = kdbxw_write(&d, COMP, &f, &n, err, sizeof err); }
        else {
            kdbxw_write(&d, COMP, &f, &n, err, sizeof err);
            sm_test_fail = at;
            r = kdbxw_open(&b, f, n, COMP, err, sizeof err);
            if (!r) kdbxw_free(&b);
        }
        long left = sm_test_fail;
        sm_test_fail = 0;
        if (what == 0 && r && f) ok(0, "a file and an error");
        sm_free(f);
        kdbxw_free(&d);
        if (left) { ok(!r, "and with memory it works"); break; }
        steps[what]++;
        if (!r) ok(0, "an allocation failed and nobody noticed");
        if (at > 100000) { ok(0, "endless"); break; }
    }
    /* the setters leave the document as it was */
    int torn = 0;
    for (long at = 1; at < 200; at++) {
        KdbxDoc d, c;
        kdbxw_new(&d, "T", NOW);
        d.kdf = FAST;
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "old", 0);
        sm_test_fail = at;
        int r = kdbxw_str_set(e, "Title", "new", 1);
        int left = sm_test_fail != 0;
        sm_test_fail = 0;
        if (!eq(kdbxw_str(e, "Title", NULL), r ? "old" : "new")) torn++;
        sm_test_fail = at;
        XNode *g = kdbxw_group_add(kdbxw_top(&d), "g", NULL, NOW);
        int had = g ? 1 : 0;
        if (kdbxw_recycle(&d, e, "Bin", NOW) && kdbxw_top(&d)->nkids > 7 + had) torn++;
        kdbxw_history_push(e, 5);
        kdbxw_delete(&d, e, NOW);
        sm_test_fail = 0;
        if (!round_trip(&d, COMP, &c, "after a failure")) torn++; else kdbxw_free(&c);
        kdbxw_free(&d);
        if (left && at > 150) break;
    }
    ok(!torn, "a setter that fails changes nothing");
    printf("  out of memory: %ld points when writing, %ld when opening\n", steps[0], steps[1]);
}
#endif

/* A derivation used again: only by a save that has no room for one, or of a file that asks for a lot. The gate here counts and refuses */
static int gate_in, gate_out, gate_no;
static const char *gate_enter(uint64_t kib, uint64_t passes) { (void)kib; (void)passes; gate_in++; return gate_no ? "kdf-free" : NULL; }
static void gate_leave(void) { gate_out++; }
/* a file's parts by their number: 4 the seed, 7 the IV; 11 the KDF's, of which the salt */
static const uint8_t *part_of(const uint8_t *f, int id, size_t *n) { for (size_t p = 12;; p += 5 + rd32(f + p + 1)) { if (f[p] == id) { *n = rd32(f + p + 1); return f + p + 5; } if (!f[p]) return NULL; } }
static const uint8_t *salt_of(const uint8_t *f, size_t *n) {
    size_t kn, p = 2;
    const uint8_t *k = part_of(f, 11, &kn);
    VdItem it;
    while (vd_next(k, kn, &p, &it) == 1) if (vd_is(&it, "S")) { *n = it.len; return it.v; }
    return NULL;
}
static int same_salt(const uint8_t *a, const uint8_t *b) { size_t n = 0, m = 0; const uint8_t *x = salt_of(a, &n), *y = salt_of(b, &m); return n == m && !memcmp(x, y, n); }
static int same_part(const uint8_t *a, const uint8_t *b, int id) { size_t n = 0, m = 0; const uint8_t *x = part_of(a, id, &n), *y = part_of(b, id, &m); return n == m && !memcmp(x, y, n); }
static void test_again(void) {
    static const KdfGate g = { gate_enter, gate_leave };
    static const uint8_t OTHER[32] = { 9, 9 };
    const KdfGate *was = kdf_gate;
    KdbxDoc d, b;
    uint8_t *f[6] = { NULL };
    size_t n[6];
    char err[64] = "";
    kdf_gate = &g;
    kdbxw_new(&d, "T", NOW);
    fill(&d);
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 2, 64, 1 };
    gate_no = 1;
    ok(kdbxw_write(&d, COMP, &f[0], &n[0], err, sizeof err) == -1 && eq(err, "kdf-free") && !f[0], "with no key derived yet there is none to use");
    gate_no = 0;
    ok(!kdbxw_write(&d, COMP, &f[0], &n[0], err, sizeof err) && !kdbxw_write(&d, COMP, &f[1], &n[1], err, sizeof err), "written twice");
    ok(!same_salt(f[0], f[1]), "with room, each save has a salt of its own");
    kdbxw_free(&d);
    ok(!kdbxw_open(&d, f[1], n[1], COMP, err, sizeof err), "opened");
    gate_no = 1;
    ok(!kdbxw_write(&d, COMP, &f[2], &n[2], err, sizeof err) && !kdbxw_write(&d, COMP, &f[3], &n[3], err, sizeof err), "with no room it is written");
    ok(same_salt(f[1], f[2]) && same_salt(f[2], f[3]), "with the salt of the file that was opened");
    ok(!same_part(f[1], f[2], 4) && !same_part(f[2], f[3], 4) && !same_part(f[2], f[3], 7), "and a seed and an IV of its own each");
    ok(!kdbxw_verify(&d, f[3], n[3], COMP, err, sizeof err), "it holds the same");
    ok(kdbxw_write(&d, OTHER, &f[4], &n[4], err, sizeof err) == -1 && eq(err, "kdf-free"), "for another password it is refused");
    d.kdf.iter = 3;
    ok(kdbxw_write(&d, COMP, &f[4], &n[4], err, sizeof err) == -1 && eq(err, "kdf-free"), "for more work too");
    d.kdf.iter = 2;
    gate_no = 0;
    /* changes that are derived and then not made: the one of now is still there after two */
    d.kdf.iter = 3;
    ok(!kdbxw_write(&d, COMP, &f[4], &n[4], err, sizeof err), "more work");
    sm_free(f[4]);
    d.kdf.iter = 2;
    ok(!kdbxw_write(&d, OTHER, &f[4], &n[4], err, sizeof err), "another password");
    sm_free(f[4]);
    gate_no = 1;
    ok(!kdbxw_write(&d, COMP, &f[4], &n[4], err, sizeof err) && same_salt(f[3], f[4]), "neither was made: what is open saves");
    gate_no = 0;
    ok(!kdbxw_open(&b, f[4], n[4], COMP, err, sizeof err) && kdbxw_equal(&d, &b, NULL, 0), "anybody opens it, with the key derived anew");
    kdbxw_free(&b);
    ok(!kdbxw_write(&d, COMP, &f[5], &n[5], err, sizeof err) && !same_salt(f[4], f[5]), "with room again, a salt of its own");
    /* as if another program gave it a salt of 48 bytes, and items of the KDF that aren't ours */
    uint8_t salt[48], tk[32];
    size_t at = 0, len = 0;
    const uint8_t *seed, *iv;
    Buf h = { .max = 1u << 20 };
    vc_random(salt, sizeof salt);
    ok(!header(&d, 1, salt, 48, &h, &at, &len, &seed, &iv) && !kdbx_transform(h.p + at, len, COMP, tk, err, sizeof err), "a longer salt");
    again_put(&d, COMP, salt, 48, tk);
    sm_free(h.p);
    sm_free(f[5]);
    gate_no = 1;
    ok(!kdbxw_write(&d, COMP, &f[5], &n[5], err, sizeof err), "is used again too");
    size_t sn = 0;
    ok(salt_of(f[5], &sn) && sn == 48, "whole");
    gate_no = 0;
    ok(!kdbxw_open(&b, f[5], n[5], COMP, err, sizeof err) && kdbxw_equal(&d, &b, NULL, 0), "and it opens");
    kdbxw_free(&b);
    kdbxw_free(&d);
    for (int i = 0; i < 6; i++) sm_free(f[i]);
    ok(gate_in > gate_out && gate_out > 5, "each one that entered left");
    /* one that asks for a lot: derived once, for opening; its saves use it */
    kdbxw_new(&d, "T", NOW);
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2D, 1, KG_HEAVY_KIB + 1024, 1 };
    ok(!kdbxw_write(&d, COMP, &f[0], &n[0], err, sizeof err), "a heavy one");
    kdbxw_free(&d);
    gate_in = gate_out = 0;
    ok(!kdbxw_open(&d, f[0], n[0], COMP, err, sizeof err) && gate_in == 1 && gate_out == 1, "derived to open it");
    ok(!kdbxw_write(&d, COMP, &f[1], &n[1], err, sizeof err) && gate_in == 1 && same_salt(f[0], f[1]) && !same_part(f[0], f[1], 4), "and not again to save it");
    ok(!kdbxw_verify(&d, f[1], n[1], COMP, err, sizeof err), "it holds the same");
    kdbxw_free(&d);
    sm_free(f[0]); sm_free(f[1]);
    /* what its header says, before anybody has its key */
    KdbxKdf k;
    kdbxw_new(&d, "T", NOW);
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2D, 7, 1024, 3 };
    ok(!kdbxw_write(&d, COMP, &f[0], &n[0], err, sizeof err) && !kdbxw_kdf_of(f[0], n[0], &k) && k.alg == KDBX_KDF_ARGON2D && k.iter == 7 && k.mem_kib == 1024 && k.lanes == 3, "told from the header");
    for (size_t cut = 0; cut < 400 && cut < n[0]; cut++) { uint8_t *c = malloc(cut ? cut : 1); memcpy(c, f[0], cut); kdbxw_kdf_of(c, cut, &k); free(c); }
    ok(kdbxw_kdf_of(f[0], 40, &k) == -1 && kdbxw_kdf_of((const uint8_t *)"", 0, &k) == -1, "one cut short says nothing");
    sm_free(f[0]);
    kdbxw_free(&d);
    kdf_gate = was;
}

int main(void) {
#ifdef KDBXW_ARENA
    SmStats s0, s1;
    sm_stats(&s0);
    KdbxDoc d, b;
    uint8_t *f;
    size_t n;
    char err[64];
    ok(!kdbxw_new(&d, "Arena", NOW), "new");
    d.kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 1, 1024, 1 };
    long before = heap_calls;
    fill(&d);
    ok(!kdbxw_write(&d, COMP, &f, &n, err, sizeof err) && !kdbxw_open(&b, f, n, COMP, err, sizeof err) && kdbxw_equal(&d, &b, NULL, 0), "round trip");
    ok(heap_calls == before, "nothing in the libc heap");
    sm_free(f);
    kdbxw_free(&b);
    kdbxw_free(&d);
    sm_stats(&s1);
    ok(s1.in_use == s0.in_use, "the arena is empty again");
#endif
    test_gzip();
    test_combinations();
    test_values();
    test_text();
    test_unknown();
    test_real_files();
    test_v3();
    test_v3_stays();
    test_loose();
    test_v40();
    test_blank();
    test_v3_lies();
    test_floods();
    test_tamper();
    test_ready();
    test_fresh();
    test_limits();
    test_again();
#ifndef KDBXW_ARENA
    test_oom();
#endif
    printf("kdbxw-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
