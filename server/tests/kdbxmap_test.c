/* kdbxmap_test.c — Passwords' items in a .kdbx and back (src/vault/kdbxmap.c): every template, odd items, changes one at a
 * time, what other programs write, and merging two versions of a file. ASan/UBSan, smem over malloc. */
#include "vault/kdbxmap.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"
#include "vault/vjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NOW 1798000000
static int fails, total;
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) check_(!!(c), w, __LINE__)
static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static const uint8_t COMP[32] = { 5 };

static const uint8_t *get(void *ctx, const VAtt *a, size_t *len, void **drop) {
    const KdbxDoc *d = ctx;
    int i = kmap_bin(a);
    (void)drop;
    if (i < 0 || i >= d->nbins) return NULL;
    *len = d->bins[i].len;
    return d->bins[i].data;
}

static void att(KdbxDoc *d, VEntry *e, const char *name, const char *mime, const char *data) {
    e->att = sm_realloc(e->att, sizeof(VAtt) * (size_t)(e->natt + 1));
    VAtt *a = &e->att[e->natt++];
    memset(a, 0, sizeof *a);
    a->name = sm_strdup(name);
    a->mime = sm_strdup(mime);
    kmap_set_bin(a, e->id, (const uint8_t *)data, strlen(data), kdbxw_bin(d, (const uint8_t *)data, strlen(data), 0));
}

/* through a real file */
static int file_trip(KdbxDoc *d, KdbxDoc *back) {
    uint8_t *f;
    size_t n;
    char err[64] = "";
    d->kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    if (kdbxw_write(d, COMP, &f, &n, err, sizeof err)) { printf("write: %s\n", err); return -1; }
    int r = kdbxw_open(back, f, n, COMP, err, sizeof err);
    sm_free(f);
    return r;
}

static const char VAULT[] = "{\"v\":1,\"meta\":{\"autolock\":60,\"clip\":15},\"tags\":[{\"name\":\"work\",\"color\":\"#ff0000\"}],"
 "\"cats\":[{\"id\":\"u1\",\"name\":\"Trabajo\",\"icon\":\"folder\",\"color\":\"#0a84ff\",\"template\":\"internet\"},"
   "{\"id\":\"u2\",\"name\":\"Clientes ñ\",\"icon\":\"\xf0\x9f\x93\x81\",\"color\":\"#0a84ff\",\"template\":\"general\",\"parent\":\"u1\",\"fields\":[{\"k\":\"c1\",\"t\":\"text\",\"l\":\"Nro\"}]},"
   "{\"id\":\"u3\",\"name\":\"Bancos\",\"icon\":\"bank\",\"color\":\"#0a84ff\",\"template\":\"finance\",\"parent\":\"finance\"}],\"entries\":["
 "{\"id\":\"00000000000000000000000000000001\",\"cat\":\"internet\",\"title\":\"Bank\",\"notes\":\"a\\r\\nb\\u0007\",\"fav\":true,\"arch\":false,\"trash\":0,\"created\":1700000000,\"modified\":1700000500,\"pwch\":1700000400,\"rotate\":90,"
   "\"tags\":[\"work\",\"a;b\",\"Favorite\",\" x\"],\"f\":[{\"k\":\"url\",\"t\":\"url\",\"v\":\"https://b.example\"},{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"s3cret<&>\"},"
   "{\"k\":\"totp\",\"t\":\"totp\",\"v\":\"jbsw y3dp ehpk 3pxp\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"https://two\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"https://three\"},{\"k\":\"c1\",\"t\":\"hidden\",\"l\":\"Password\",\"v\":\"another\"},"
   "{\"k\":\"c2\",\"t\":\"text\",\"l\":\"Same\",\"v\":\"1\"},{\"k\":\"c3\",\"t\":\"text\",\"l\":\"Same\",\"v\":\"2\"},{\"k\":\"c4\",\"t\":\"totp\",\"l\":\"Other code\",\"v\":\"otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&digits=8&period=60&algorithm=SHA256\"}],"
   "\"att\":[],\"hist\":[{\"t\":1700000300,\"title\":\"Bank\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"second\"},{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"}]},{\"t\":1700000100,\"title\":\"Bnak\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"first\"}]}]},"
 "{\"id\":\"00000000000000000000000000000002\",\"cat\":\"cards\",\"title\":\"Visa\",\"fav\":false,\"arch\":true,\"trash\":0,\"created\":1700000000,\"modified\":1700000000,\"pwch\":0,\"rotate\":0,\"tags\":[],"
   "\"f\":[{\"k\":\"holder\",\"t\":\"text\",\"v\":\"Ana\"},{\"k\":\"number\",\"t\":\"hidden\",\"v\":\"4111\"},{\"k\":\"expiry\",\"t\":\"text\",\"v\":\"12/29\"},{\"k\":\"cvv\",\"t\":\"pin\",\"v\":\"123\"},{\"k\":\"pin\",\"t\":\"pin\",\"v\":\"\"},{\"k\":\"phone\",\"t\":\"text\",\"v\":\"\"}],\"att\":[],\"hist\":[]},"
 "{\"id\":\"00000000000000000000000000000003\",\"cat\":\"email\",\"title\":\"\",\"fav\":false,\"arch\":false,\"trash\":1700009999,\"created\":0,\"modified\":1700000000,\"pwch\":5,\"rotate\":0,\"tags\":[\"t\"],"
   "\"f\":[{\"k\":\"email\",\"t\":\"email\",\"v\":\"a@b.c\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"},{\"k\":\"imap_port\",\"t\":\"number\",\"v\":\"993\"},{\"k\":\"app_password\",\"t\":\"hidden\",\"v\":\"q\"}],\"att\":[],\"hist\":[]},"
 "{\"id\":\"00000000000000000000000000000004\",\"cat\":\"u2\",\"title\":\"Nested\",\"notes\":\"only notes\",\"fav\":false,\"arch\":false,\"trash\":0,\"created\":1,\"modified\":2,\"pwch\":0,\"rotate\":0,\"tags\":[],\"f\":[],\"att\":[],\"hist\":[],\"x\":{\"any\":[1,\"two\"]}},"
 "{\"id\":\"00000000000000000000000000000005\",\"cat\":\"wifi\",\"title\":\"Home\",\"fav\":false,\"arch\":false,\"trash\":0,\"created\":1,\"modified\":2,\"pwch\":0,\"rotate\":0,\"tags\":[],"
   "\"f\":[{\"k\":\"ssid\",\"t\":\"text\",\"v\":\"Casa\"},{\"k\":\"security\",\"t\":\"text\",\"v\":\"WPA3\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"w\"},{\"k\":\"hidden\",\"t\":\"bool\",\"v\":\"true\"},{\"k\":\"totp\",\"t\":\"totp\",\"v\":\"not a secret!\"}],\"att\":[],\"hist\":[]}]}";
#define ID(n) "0000000000000000000000000000000" #n

static void uid(const char *hex, uint8_t u[16]) { for (int i = 0; i < 16; i++) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); u[i] = (uint8_t)v; } }

/* a document with the vault above in it, and its view */
static void make(KdbxDoc *d, VModel *m) {
    char where[200] = "";
    VModel v;
    ok(!vm_load(m, VAULT, sizeof VAULT - 1) && !kdbxw_new(d, "Passwords", NOW), "vault");
    ok(!kmap_names(d, "{\"f\":{\"holder\":\"Titular\",\"number\":\"N\xc3\xbamero\",\"cvv\":\"C\xc3\xb3" "digo\"},\"c\":{\"cards\":\"Tarjetas\",\"trash\":\"Papelera\"}}"), "names");
    ok(kmap_fit(m) == 0, "nothing to fit");
    att(d, vm_find(m, ID(1)), "scan.png", "image/png", "picture");
    att(d, vm_find(m, ID(1)), "odd.bin", "application/x-odd", "");
    ok(!kmap_store(d, m, NOW), "store");
    ok(!kmap_load(&v, d) && kmap_same(m, get, d, &v, get, d, where, sizeof where), "the view is the vault");
    if (where[0]) printf("  differs: %s\n", where);
    vm_free(&v);
}

static void test_round(void) {
    KdbxDoc d, b, c;
    VModel m, v;
    char where[200] = "";
    make(&d, &m);
    uint8_t u[16];
    uid(ID(2), u);
    XNode *e = kdbxw_find(&d, "Entry", u);
    int p = 0;
    ok(e && eq(kdbxw_str(e, "Número", &p), "4111") && p && eq(kdbxw_str(e, "Titular", &p), "Ana") && !p && eq(kdbxw_str(e, "Código", &p), "123") && p, "attributes in the person's language");
    ok(eq(xml_text(xml_child(e->parent, "Name")), "Tarjetas") && !kdbxw_str(e, "Pin", NULL), "group; an empty field isn't written");
    uid(ID(1), u);
    e = kdbxw_find(&d, "Entry", u);
    ok(eq(kdbxw_str(e, "otp", NULL), "otpauth://totp/Bank:ana?secret=JBSWY3DPEHPK3PXP&period=30&digits=6") && eq(kdbxw_str(e, "KP2A_URL", NULL), "https://two") &&
       eq(kdbxw_str(e, "KP2A_URL_1", NULL), "https://three") && eq(kdbxw_str(e, "Password (2)", NULL), "another") && eq(kdbxw_str(e, "Same 2", NULL), "2"), "what other programs know");
    ok(!strstr(kdbxw_custom(e, "LordOS_Item"), "s3cret") && !strstr(kdbxw_custom(e, "LordOS_Item"), "JBSW"), "no value in custom data");
    uid(ID(3), u);
    e = kdbxw_find(&d, "Entry", u);
    ok(eq(kdbxw_str(e, "UserName", NULL), "a@b.c") && eq(xml_text(xml_child(e->parent, "Name")), "Papelera"), "an address is the user name; the bin");
    ok(!file_trip(&d, &b) && kdbxw_equal(&d, &b, where, sizeof where), "file");
    ok(!kmap_load(&v, &b) && kmap_same(&m, get, &d, &v, get, &b, where, sizeof where), "the same from the file");
    if (where[0]) printf("  differs: %s\n", where);
    /* storing what was read changes nothing at all */
    ok(!file_trip(&b, &c) && !kmap_store(&b, &v, NOW + 100) && kdbxw_equal(&b, &c, where, sizeof where), "storing the view changes nothing");
    if (where[0]) printf("  changed: %s\n", where);
    kdbxw_free(&c);
    vm_free(&v);
    vm_free(&m);
    kdbxw_free(&b);
    kdbxw_free(&d);
}

static int save(VModel *m, const char *json) {
    Vj j;
    char err[64] = "";
    VEntry *e;
    if (vj_parse(&j, json, strlen(json))) return -1;
    int r = vm_upsert(m, &j, 0, &e, err, sizeof err);
    vj_free(&j);
    return r;
}

/* what the interface does, one thing at a time; what we don't know stays */
static void test_changes(void) {
    KdbxDoc d;
    VModel m, v;
    char where[200] = "";
    make(&d, &m);
    vm_free(&m);
    uint8_t u[16];
    uid(ID(2), u);
    XNode *e = kdbxw_find(&d, "Entry", u);
    kdbxw_str_set(e, "KPEX_PASSKEY_PRIVATE_KEY_PEM", "pem", 1);
    kdbxw_custom_set(e, "Other_Plugin", "keep me");
    kdbxw_child_set(e, "OverrideURL", "cmd://x");
#define STEP(what, code) do { ok(!kmap_load(&m, &d), what); code; ok(!kmap_store(&d, &m, NOW + 9), what); \
    ok(!kmap_load(&v, &d) && kmap_same(&m, get, &d, &v, get, &d, where, sizeof where), what); if (where[0]) printf("  differs: %s\n", where); vm_free(&v); vm_free(&m); } while (0)
    STEP("a field", ok(!save(&m, "{\"id\":\"" ID(2) "\",\"cat\":\"cards\",\"title\":\"Visa\",\"arch\":true,\"f\":[{\"k\":\"holder\",\"t\":\"text\",\"v\":\"Eva\"},{\"k\":\"number\",\"t\":\"hidden\",\"keep\":true}]}"), "save"));
    e = kdbxw_find(&d, "Entry", u);
    XNode *h = xml_child(e, "History");
    ok(eq(kdbxw_str(e, "Titular", NULL), "Eva") && eq(kdbxw_str(e, "Número", NULL), "4111") && !kdbxw_str(e, "Código", NULL) && h && h->nkids == 1 &&
       eq(kdbxw_str(h->kids[0], "Código", NULL), "123"), "changed, taken away, and kept in the history");
    ok(eq(kdbxw_str(e, "KPEX_PASSKEY_PRIVATE_KEY_PEM", NULL), "pem") && eq(kdbxw_custom(e, "Other_Plugin"), "keep me") && eq(xml_text(xml_child(e, "OverrideURL")), "cmd://x"), "what we don't know stays");
    size_t dl;
    ok(!kmap_load(&m, &d) && eq(vm_find(&m, ID(2))->x, "{\"passkey\":true}"), "a passkey is said");
    char *dump = vm_dump(&m, &dl);
    ok(dump && !strstr(dump, "pem"), "not shown");
    sm_free(dump);
    vm_free(&m);
    STEP("category", ok(!save(&m, "{\"id\":\"" ID(2) "\",\"cat\":\"u2\",\"title\":\"Visa\",\"tags\":[\"new\"],\"f\":[{\"k\":\"holder\",\"t\":\"text\",\"v\":\"Eva\"},{\"k\":\"number\",\"t\":\"hidden\",\"keep\":true}]}"), "save"));
    ok(eq(xml_text(xml_child(kdbxw_find(&d, "Entry", u)->parent, "Name")), "Clientes ñ"), "moved to its group");
    STEP("trash", vm_find(&m, ID(2))->trash = NOW);
    ok(eq(xml_text(xml_child(kdbxw_find(&d, "Entry", u)->parent, "Name")), "Papelera"), "in the bin");
    STEP("favorite", vm_find(&m, ID(5))->fav = 1);
    STEP("restore", vm_find(&m, ID(2))->trash = 0);
    ok(eq(xml_text(xml_child(kdbxw_find(&d, "Entry", u)->parent, "Name")), "Clientes ñ"), "back where it was");
    STEP("purge", vm_remove(&m, ID(2)));
    ok(!kdbxw_find(&d, "Entry", u) && xml_child(xml_child(d.root, "Root"), "DeletedObjects"), "gone, with its record");
    STEP("new", ok(!save(&m, "{\"cat\":\"ssh\",\"title\":\"srv\",\"f\":[{\"k\":\"host\",\"t\":\"text\",\"v\":\"h\"}]}"), "save"));
    STEP("attachments", { VEntry *x = vm_find(&m, ID(1)); sm_free(x->att[0].name); sm_free(x->att[0].mime); x->att[0] = x->att[1]; x->natt = 1; att(&d, x, "new.txt", "text/plain", "text"); });
    STEP("categories", { sm_free(m.cats); m.cats = sm_strdup("[{\"id\":\"u1\",\"name\":\"Work\",\"icon\":\"key\",\"color\":\"#000000\",\"template\":\"api\",\"parent\":\"u2\"},{\"id\":\"u2\",\"name\":\"Top\",\"icon\":\"bank\",\"color\":\"#ffffff\",\"template\":\"general\"}]"); });
    STEP("settings", { sm_free(m.meta); m.meta = sm_strdup("{\"autolock\":0}"); sm_free(m.tags); m.tags = sm_strdup("[]"); });
#undef STEP
    kdbxw_free(&d);
}

/* a file another program made */
static void test_foreign(void) {
    KdbxDoc d;
    VModel m, v;
    char where[200] = "";
    kdbxw_new(&d, "Root", NOW);
    XNode *top = kdbxw_top(&d), *g = kdbxw_group_add(top, "Banks", NULL, NOW), *s = kdbxw_group_add(g, "Old", NULL, NOW);
    XNode *a = kdbxw_entry_add(g, NULL, NOW), *b = kdbxw_entry_add(top, NULL, NOW), *c = kdbxw_entry_add(s, NULL, NOW);
    kdbxw_str_set(a, "Title", "one", 0); kdbxw_str_set(a, "UserName", "u", 0); kdbxw_str_set(a, "Password", "p", 1); kdbxw_str_set(a, "URL", "", 0);
    kdbxw_str_set(a, "Secret question", "q", 1); kdbxw_str_set(a, "Lines", "1\n2", 0); kdbxw_str_set(a, "TimeOtp-Secret-Base32", "JBSWY3DPEHPK3PXP", 1);
    kdbxw_child_set(a, "Tags", "x,y;Favorite");
    kdbxw_str_set(b, "Title", "loose", 0);
    kdbxw_str_set(c, "Title", "deep", 0);
    kdbxw_custom_set(c, "LordOS_Item", "{\"v\":1,\"c\":\"mailkeys\",\"x\":{\"mk\":{\"kind\":\"pgp\"}},\"f\":[]}");
    kdbxw_custom_set(s, "LordOS_Category", "{\"id\":\"mailkeys\"}");
    ok(!kmap_load(&m, &d) && m.n == 3, "three items");
    VEntry *e = NULL, *k = NULL;
    for (int i = 0; i < m.n; i++) { if (eq(m.e[i]->title, "one")) e = m.e[i]; if (eq(m.e[i]->title, "deep")) k = m.e[i]; }
    ok(e && eq(vm_field(e, "username"), "u") && eq(vm_field(e, "password"), "p") && !vm_field(e, "url") && e->fav && e->ntags == 2 && e->cat[0] == 'g' && e->nf == 5, "fields");
    ok(e && eq(e->f[3].l, "Secret question") && eq(e->f[3].t, "hidden") && eq(e->f[4].t, "multiline"), "attributes");
    ok(k && !k->mailkey && !eq(k->cat, "mailkeys") && !k->x, "a file can't call its items Mail's keys");
    ok(strstr(m.cats, "\"Banks\"") && strstr(m.cats, "\"parent\""), "groups are categories");
    ok(!kmap_store(&d, &m, NOW) && !kdbxw_custom(a, "LordOS_Item") && !kdbxw_custom(g, "LordOS_Category"), "nothing written for looking");
    VEntry *x = e;
    sm_free(x->notes);
    x->notes = sm_strdup("note");
    ok(!kmap_store(&d, &m, NOW + 1) && eq(kdbxw_str(a, "TimeOtp-Secret-Base32", NULL), "JBSWY3DPEHPK3PXP") && eq(kdbxw_str(a, "Notes", NULL), "note"), "a change keeps the rest");
    ok(vm_field_type(x, "totp") && eq(x->f[2].v, "otpauth://totp/?secret=JBSWY3DPEHPK3PXP&period=30&digits=6"), "a 2FA secret kept the older way");
    sm_free(x->hist);
    x->hist = NULL;
    ok(!kmap_load(&v, &d), "read");
    for (int i = 0; i < v.n; i++) if (!strcmp(v.e[i]->id, x->id)) { ok(strstr(v.e[i]->hist, "\"notes\":\"\""), "the notes before are in its past"); x->hist = sm_strdup(v.e[i]->hist); }
    ok(kmap_same(&m, get, &d, &v, get, &d, where, sizeof where), "and reads back");
    if (where[0]) printf("  differs: %s\n", where);
    /* changed there: the password (with its version before), and an attribute renamed */
    vm_free(&v);
    kdbxw_history_push(a, 10);
    kdbxw_str_set(a, "Password", "p2", 1);
    kdbxw_str_del(a, "Lines");
    kdbxw_str_set(a, "Rows", "1\n2", 0);
    kdbxw_time_set(a, "LastModificationTime", NOW + 50);
    ok(!kmap_load(&v, &d), "load");
    for (int i = 0; i < v.n; i++) if (eq(v.e[i]->title, "one")) e = v.e[i];
    int rows = 0, lines = 0;
    for (int i = 0; i < e->nf; i++) { rows |= eq(e->f[i].l, "Rows"); lines |= eq(e->f[i].l, "Lines"); }
    ok(e->pwch == NOW + 50 && rows && !lines, "the password's date; the attribute's new name");
    vm_free(&v);
    vm_free(&m);
    kdbxw_free(&d);
}

/* the item called title, saved as its page does with one field changed (apps/passwords/Detail.jsx): what is hidden and wasn't shown is
 * only "keep", and an empty field without a name of its own isn't sent. value NULL: that field is taken away */
static void set_field(VModel *m, const char *title, const char *field, const char *value) {
    VEntry *e = NULL;
    for (int i = 0; i < m->n; i++) if (eq(m->e[i]->title, title)) e = m->e[i];
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ks(&b, "id", e->id); vb_ks(&b, "cat", e->cat); vb_ks(&b, "title", e->title); vb_ks(&b, "notes", e->notes ? e->notes : "");
    vb_key(&b, "f");
    vb_open(&b, '[');
    int hit = 0;
    for (int i = 0; i < e->nf; i++) {
        const VField *f = &e->f[i];
        int mine = !hit && (eq(f->k, field) || eq(f->l, field)), hid = eq(f->t, "hidden") || eq(f->t, "totp");
        hit |= mine;
        if ((mine && !value) || (!mine && !f->v[0] && !f->l)) continue;
        vb_sep(&b);
        vb_open(&b, '{');
        vb_ks(&b, "k", f->k); vb_ks(&b, "t", f->t);
        if (f->l) vb_ks(&b, "l", f->l);
        if (mine) vb_ks(&b, "v", value); else if (hid && f->v[0]) vb_kb(&b, "keep", 1); else vb_ks(&b, "v", f->v);
        vb_close(&b, '}');
    }
    vb_close(&b, ']');
    vb_close(&b, '}');
    Vj j;
    char err[64];
    ok(hit && !vj_parse(&j, b.p, strlen(b.p)), "a field to change");
    ok(!vm_upsert(m, &j, 0, NULL, err, sizeof err), "saved");
    vj_free(&j);
    vb_free(&b);
}

/* one field of one item changed, through the view; what is in the entry then */
static void edit_one(KdbxDoc *d, const char *title, const char *field, const char *value) {
    VModel m, v;
    ok(!kmap_load(&m, d), "load");
    set_field(&m, title, field, value);
    ok(!kmap_store(d, &m, NOW + 5) && !kmap_load(&v, d), "store");
    ok(m.n == v.n, "the same items");
    vm_free(&m);
    vm_free(&v);
}

/* An entry of another program, one field changed: everything else keeps its name, its value and whether it is protected. All of
 * it was rewritten in 0.8.10.5, and the program that made it stopped finding its 2FA code. */
static void test_kept(void) {
    static const char *const forms[][9] = {
        { "TimeOtp-Secret-Base32", "GEZDGNBVGY3TQOJQ", "TimeOtp-Period", "60", "TimeOtp-Length", "8", "TimeOtp-Algorithm", "HMAC-SHA-256" },
        { "TOTP Seed", "GEZD GNBV GY3T QOJQ", "TOTP Settings", "60;8" }, { "TOTP Seed", "GEZDGNBVGY3TQOJQ", "TOTP Settings", "30;S" },
        { "TimeOtp-Secret-Hex", "3132333435" }, { "HmacOtp-Secret-Base32", "GEZDGNBVGY3TQOJQ", "HmacOtp-Counter", "3" },
        { "otp", "otpauth://totp/A:b?secret=GEZDGNBVGY3TQOJQ&period=30&digits=5&issuer=Steam&encoder=steam" },
        { "otp", "key=GEZDGNBVGY3TQOJQ&step=60&size=8" }, { "otp", "otpauth://totp/A:b?secret=GEZDGNBVGY3TQOJQ&digits=6" }, { "otp", "what is this" } };
    for (size_t i = 0; i < sizeof forms / sizeof *forms; i++) for (int twice = 0; twice < 2; twice++) {
        KdbxDoc d;
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 1); kdbxw_str_set(e, "UserName", "u", 1); kdbxw_str_set(e, "Password", "p", 1); kdbxw_str_set(e, "URL", "", 0); kdbxw_str_set(e, "Notes", "n", 1);
        for (int k = 0; forms[i][k]; k += 2) kdbxw_str_set(e, forms[i][k], forms[i][k + 1], !k);
        kdbxw_str_set(e, "Empty", "", 0); kdbxw_str_set(e, "Empty and hidden", "", 1); kdbxw_str_set(e, "KP2A_URL_3", "https://three", 0); kdbxw_str_set(e, "KP2A_URL_7", "https://seven", 1);
        int n = 0, p, now = 0;
        for (int k = 0; k < e->nkids; k++) n += eq(e->kids[k]->name, "String");
        edit_one(&d, "one", "password", "new");
        if (twice) edit_one(&d, "one", "password", "newer");
        for (int k = 0; k < e->nkids; k++) now += eq(e->kids[k]->name, "String");
        ok(now == n, "no attribute more, none less");
        for (int k = 0; forms[i][k]; k += 2) ok(eq(kdbxw_str(e, forms[i][k], &p), forms[i][k + 1]) && p == !k, forms[i][k]);
        ok(eq(kdbxw_str(e, "Password", &p), twice ? "newer" : "new") && p, "the change");
        ok(eq(kdbxw_str(e, "Title", &p), "one") && p && eq(kdbxw_str(e, "UserName", &p), "u") && p && eq(kdbxw_str(e, "Notes", &p), "n") && p, "protected ones stay so");
        ok(eq(kdbxw_str(e, "Empty", &p), "") && !p && eq(kdbxw_str(e, "Empty and hidden", &p), "") && p && kdbxw_str(e, "URL", NULL), "empty ones stay");
        ok(eq(kdbxw_str(e, "KP2A_URL_3", &p), "https://three") && !p && eq(kdbxw_str(e, "KP2A_URL_7", &p), "https://seven") && p, "addresses keep their number");
        kdbxw_free(&d);
    }
    /* the code itself changed: in the form it had */
    static const struct { const char *was[8]; const char *value; const char *now[8]; } to[] = {
        { { "TimeOtp-Secret-Base32", "GEZDGNBVGY3TQOJQ", "TimeOtp-Period", "60", "TimeOtp-Length", "8" }, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&digits=7&algorithm=SHA512",
          { "TimeOtp-Secret-Base32", "JBSWY3DPEHPK3PXP", "TimeOtp-Period", "30", "TimeOtp-Length", "7", "TimeOtp-Algorithm", "HMAC-SHA-512" } },
        { { "TimeOtp-Secret-Base32", "GEZDGNBVGY3TQOJQ", "TimeOtp-Period", "60", "TimeOtp-Length", "8" }, "jbsw y3dp ehpk 3pxp", { "TimeOtp-Secret-Base32", "JBSWY3DPEHPK3PXP", "TimeOtp-Period", "60", "TimeOtp-Length", "8" } },
        { { "TOTP Seed", "GEZDGNBVGY3TQOJQ", "TOTP Settings", "60;8" }, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP", { "TOTP Seed", "JBSWY3DPEHPK3PXP", "TOTP Settings", "30;6" } },
        { { "TOTP Seed", "GEZDGNBVGY3TQOJQ" }, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&algorithm=SHA256", { "otp", "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&algorithm=SHA256" } },
        { { "otp", "otpauth://totp/A:b?secret=GEZDGNBVGY3TQOJQ&digits=5&encoder=steam" }, "JBSWY3DPEHPK3PXP", { "otp", "otpauth://totp/A:b?secret=JBSWY3DPEHPK3PXP&digits=5&encoder=steam" } },
        { { "otp", "key=GEZDGNBVGY3TQOJQ&step=60&size=8" }, "JBSWY3DPEHPK3PXP", { "otp", "key=JBSWY3DPEHPK3PXP&step=60&size=8" } },
        { { "otp", "key=GEZDGNBVGY3TQOJQ&step=60&size=8" }, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP", { "otp", "key=JBSWY3DPEHPK3PXP&step=30&size=6" } },
        { { "TimeOtp-Secret-Base32", "GEZDGNBVGY3TQOJQ", "TimeOtp-Period", "60" }, NULL, { NULL } } };
    for (size_t i = 0; i < sizeof to / sizeof *to; i++) {
        KdbxDoc d;
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 0); kdbxw_str_set(e, "Password", "p", 1);
        for (int k = 0; k < 8 && to[i].was[k]; k += 2) kdbxw_str_set(e, to[i].was[k], to[i].was[k + 1], !k);
        edit_one(&d, "one", "totp", to[i].value);
        int n = 0, want = 0;
        for (int k = 0; k < 8 && to[i].now[k]; k += 2, want++) if (!eq(kdbxw_str(e, to[i].now[k], NULL), to[i].now[k + 1])) printf("  %zu: %s is %s\n", i, to[i].now[k], kdbxw_str(e, to[i].now[k], NULL)), ok(0, "a new code, in the form it had");
        for (int k = 0; k < e->nkids; k++) n += eq(e->kids[k]->name, "String");
        ok(n == want + 2, "nothing left of the code before");
        XNode *h = xml_child(e, "History");
        ok(h && eq(kdbxw_str(h->kids[h->nkids - 1], to[i].was[0], NULL), to[i].was[1]), "which is in its past");
        kdbxw_free(&d);
    }
}

/* one more attribute with this name, after the ones there are: the format has one of each, but nothing stops a program */
static XNode *str_more(XNode *e, const char *name, const char *value, int prot) {
    kdbxw_str_set(e, "(more)", value, prot);
    for (int i = 0; i < e->nkids; i++) if (eq(e->kids[i]->name, "String") && eq(xml_text(xml_child(e->kids[i], "Key")), "(more)")) { kdbxw_child_set(e->kids[i], "Key", name); return e->kids[i]; }
    return NULL;
}
static int values(const XNode *e, const char *kind, const char *value) {
    int n = 0;
    for (int i = 0; i < e->nkids; i++) n += eq(e->kids[i]->name, kind) && eq(xml_text(xml_child(e->kids[i], "Value")), value);
    return n;
}
static int no_repeats(const XNode *e, const char *kind) {
    for (int i = 0; i < e->nkids; i++) for (int k = 0; k < i; k++)
        if (eq(e->kids[i]->name, kind) && eq(e->kids[k]->name, kind) && eq(xml_text(xml_child(e->kids[i], "Key")), xml_text(xml_child(e->kids[k], "Key")))) return 0;
    return 1;
}
static VField *with_value(VEntry *e, const char *v) { for (int i = 0; i < e->nf; i++) if (eq(e->f[i].v, v)) return &e->f[i]; return NULL; }
static void field_out(VEntry *e, VField *f) {
    sm_free(f->k); sm_free(f->t); sm_free(f->l); sm_free(f->v);
    memmove(f, f + 1, sizeof *f * (size_t)(e->f + --e->nf - f));
}
static void put_in(char **s, const char *v) { sm_free(*s); *s = sm_strdup(v); }

/* Fields that say they are the same attribute of the entry: two of our note, or an entry with the same name more than once. Each
 * one is itself: what is done to one is done to that one, and the others stay. */
static void test_shared(void) {
    enum { OTHER, GONE, LABEL, VALUE, TITLE, ALL_GONE, HOWS };
    static const char *const names[] = { "Key", "Password", "UserName", "URL", "otp", "KP2A_URL", "TOTP Seed", "TOTP Settings", "TimeOtp-Period", "Title", "Name 2", "" };
    static const char *const vals[] = { "GEZDGNBVGY3TQOJQ", "JBSWY3DPEHPK3PXP", "MFRGGZDFMZTWQ2LK" };
    /* the same name three times */
    for (int n = 0; names[n][0]; n++) for (int how = 0; how < HOWS; how++) for (int which = 0; which < 3; which++) {
        KdbxDoc d, b;
        VModel m, v;
        char where[200] = "";
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        if (strcmp(names[n], "Title")) kdbxw_str_set(e, "Title", "one", 0);
        kdbxw_str_set(e, "Name", "aside", 0);
        for (int i = 0; i < 3; i++) str_more(e, names[n], vals[i], i & 1);
        kdbxw_str_set(e, "Last", "last", 0);
        ok(!kmap_load(&m, &d) && m.n == 1, "load");
        VEntry *x = m.e[0];
        int seen = 0, title = eq(names[n], "Title"), seed = eq(names[n], "TOTP Seed");
        for (int i = 0; i < 3; i++) seen += with_value(x, vals[i]) != NULL;
        /* the first one is the title; or the code, whose value is an address */
        ok(seen == (title || seed ? 2 : 3), "each one with its own value");
        VField *f = with_value(x, vals[which]);
        if (!f && seed && !which) for (int i = 0; i < x->nf; i++) if (eq(x->f[i].t, "totp")) f = &x->f[i];
        ok(f || (title && !which), "there it is");
        int gone = 0;
        if (how == OTHER) put_in(&with_value(x, "last")->v, "new");
        else if (how == TITLE) put_in(&x->title, "two");
        else if (how == ALL_GONE) while (x->nf) field_out(x, x->f);
        else if (f && how == GONE) { field_out(x, f); gone = 1; }
        else if (f && how == LABEL) put_in(&f->l, "Aside");
        else if (f && how == VALUE) { put_in(&f->v, "KRSXG5CTMVRXEZLU"); gone = 1; }
        x->modified = NOW + 5;
        ok(!kmap_store(&d, &m, NOW + 5), "store");
        for (int i = 0; i < 3; i++) {
            int stays = how == ALL_GONE ? title && !i : how == TITLE && title && !i ? 0 : !(gone && i == which);
            /* a code given a name of its own is still the same code: an address, or the attribute it was */
            if (values(e, "String", vals[i]) != stays && !(how == LABEL && i == which && (seed || eq(names[n], "otp")))) { ok(0, "what was done to one was done to that one"); printf("  %s %d %d: %s is there %d\n", names[n], how, which, vals[i], values(e, "String", vals[i])); }
        }
        ok(values(e, "String", "aside") == (how != ALL_GONE) && values(e, "String", "last") == (how != ALL_GONE && how != OTHER), "the rest");
        ok(how == GONE || how == ALL_GONE || (title && !which && how != OTHER) || no_repeats(e, "String"), "each its own name");
        ok(xml_child(e, "History") || (title && !which && (how == GONE || how == LABEL || how == VALUE)), "as it was, in its past");
        if (xml_child(e, "History")) for (int i = 0; i < 3; i++) ok(values(xml_child(e, "History")->kids[0], "String", vals[i]) == 1, "all of it");
        if (how == GONE && !which && !title && strncmp(names[n], "T", 1)) ok(values(e, "String", vals[1]) == 1 && eq(kdbxw_str(e, names[n], NULL), vals[1]), "the next one has the name");
        ok(!kmap_load(&v, &d), "load again");
        ok(v.n == 1 && v.e[0]->nf == x->nf, "as many fields");
        for (int i = 0; i < x->nf && i < v.e[0]->nf; i++) ok(eq(v.e[0]->f[i].v, x->f[i].v) || eq(x->f[i].t, "totp"), "and the same");
        /* once more, now with our note */
        ok(!file_trip(&d, &b) && !kmap_store(&b, &v, NOW + 9) && kdbxw_equal(&d, &b, where, sizeof where), "storing the view changes nothing");
        if (where[0]) printf("  changed: %s\n", where);
        vm_free(&m); vm_free(&v);
        kdbxw_free(&d); kdbxw_free(&b);
    }
    /* our note gives two fields the same attribute */
#define F(k, t, a) "{\"k\":\"" k "\",\"t\":\"" t "\",\"a\":\"" a "\"}"
    static const struct { const char *note; const char *attr; int fields; } t[] = {
        { F("c1", "text", "X") "," F("c2", "text", "X"), "X", 1 }, { F("c1", "hidden", "Password") "," F("password", "hidden", "Password"), "Password", 1 },
        { F("totp", "totp", "otp") "," F("totp", "totp", "otp"), "otp", 1 }, { F("url", "url", "URL") "," F("url", "url", "URL"), "URL", 1 },
        { F("c1", "text", "UserName") "," F("username", "text", "UserName"), NULL, 1 },
        { F("c1", "text", "TOTP Seed") ",{\"k\":\"totp\",\"t\":\"totp\",\"w\":\"TOTP Seed\"}", "TOTP Seed", 1 },
        { "{\"k\":\"totp\",\"t\":\"totp\",\"w\":\"TOTP Seed\"}," F("c1", "text", "TOTP Seed"), "TOTP Seed", 1 },
        { F("c1", "text", "X") "," F("c2", "text", "X") "," F("c3", "text", "X"), "X", 1 } };
#undef F
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) for (int how = 0; how < HOWS; how++) for (int which = 0; which < 2; which++) {
        KdbxDoc d;
        VModel m, v;
        char note[400];
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 0);
        if (t[i].attr) kdbxw_str_set(e, t[i].attr, vals[0], 1);
        kdbxw_str_set(e, "Last", "last", 0);
        snprintf(note, sizeof note, "{\"v\":1,\"f\":[%s]}", t[i].note);
        kdbxw_custom_set(e, "LordOS_Item", note);
        ok(!kmap_load(&m, &d) && m.n == 1, "load");
        VEntry *x = m.e[0];
        ok(x->nf == t[i].fields + 1, "one field for each attribute");
        VField *f = which < x->nf ? &x->f[which] : NULL;
        int own = f && !eq(f->v, "last");
        if (how == OTHER) put_in(&x->f[x->nf - 1].v, "new");
        else if (how == TITLE) put_in(&x->title, "two");
        else if (how == ALL_GONE) while (x->nf) field_out(x, x->f);
        else if (how == GONE) field_out(x, f);
        else if (how == LABEL) put_in(&f->l, "Aside");
        else put_in(&f->v, "KRSXG5CTMVRXEZLU");
        x->modified = NOW + 5;
        ok(!kmap_store(&d, &m, NOW + 5) && !kmap_load(&v, &d), "store");
        int gone = how == ALL_GONE || (own && (how == GONE || how == VALUE));
        if (t[i].attr && !(how == LABEL && own)) ok(values(e, "String", vals[0]) == !gone, "the value is there once, unless it was taken away");
        ok(v.e[0]->nf == x->nf && no_repeats(e, "String"), "as many fields");
        for (int k = 0; k < e->nkids; k++) if (eq(e->kids[k]->name, "String")) {
            const char *a = xml_text(xml_child(e->kids[k], "Key"));
            ok(eq(a, "Title") || eq(a, "Last") || eq(a, "Aside") || eq(a, "otp") || eq(a, "TOTP Settings") || eq(a, "KP2A_URL") || eq(a, "UserName") || eq(a, "Password") || (t[i].attr && eq(a, t[i].attr)), "no other name");
        }
        vm_free(&m); vm_free(&v);
        kdbxw_free(&d);
    }
}

/* the same with attachments; and a 2FA code that stops being kept the older way beside another code */
static void test_shared_more(void) {
    static const char *const data[] = { "a", "b", "b" };
    for (int which = 0; which < 4; which++) {
        KdbxDoc d;
        VModel m, v;
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 0);
        for (int i = 0; i < 3; i++) {
            ok(!kdbxw_attach(&d, e, "(more)", (const uint8_t *)data[i], 1, 0), "attached");
            for (int k = 0; k < e->nkids; k++) if (eq(e->kids[k]->name, "Binary") && eq(xml_text(xml_child(e->kids[k], "Key")), "(more)")) kdbxw_child_set(e->kids[k], "Key", "scan.png");
        }
        ok(!kmap_load(&m, &d) && m.e[0]->natt == 3, "three with one name");
        VEntry *x = m.e[0];
        if (which < 3) { sm_free(x->att[which].name); sm_free(x->att[which].mime); memmove(x->att + which, x->att + which + 1, sizeof *x->att * (size_t)(2 - which)); x->natt--; }
        else {                                               /* and one more */
            att(&d, x, "scan.png", "image/png", "c");
            ok(kmap_fit_att(x, 3) == 1 && eq(x->att[3].name, "scan (2).png"), "beside the ones there");
            kmap_set_bin(&x->att[3], x->id, (const uint8_t *)"c", 1, kmap_bin(&x->att[3]));
        }
        ok(!kmap_store(&d, &m, NOW + 5) && !kmap_load(&v, &d) && v.e[0]->natt == x->natt, "store");
        XNode *h = xml_child(e, "History");
        int had = 0;
        for (int k = 0; h && k < h->kids[0]->nkids; k++) had += eq(h->kids[0]->kids[k]->name, "Binary");
        ok(had == 3, "and the ones there were, in its past");
        for (int i = 0; i < x->natt && i < v.e[0]->natt; i++) { size_t l = 0; void *dr; const uint8_t *p = get(&d, &v.e[0]->att[i], &l, &dr); ok(p && l == 1 && *p == (which == 3 ? "abbc" : which ? "ab" : "bb")[i], "the ones that stay"); }
        vm_free(&m); vm_free(&v);
        kdbxw_free(&d);
    }
    for (int how = 0; how < 3; how++) {
        KdbxDoc d;
        VModel m, v;
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 0); kdbxw_str_set(e, "TOTP Seed", "GEZDGNBVGY3TQOJQ", 1);
        ok(!kmap_load(&m, &d) && m.e[0]->nf == 1, "a code");
        VEntry *x = m.e[0];
        char *was = sm_strdup(x->f[0].v);
        if (how) x->f = sm_realloc(x->f, sizeof *x->f * 2), x->f[x->nf++] = (VField){ .k = sm_strdup("c1"), .t = sm_strdup(how == 1 ? "totp" : "text"), .l = sm_strdup("TOTP Settings"), .v = sm_strdup("KRSXG5CTMVRXEZLU") };
        if (how == 1) { VField f = x->f[0]; x->f[0] = x->f[1]; x->f[1] = f; }
        VField *c = &x->f[how == 1];
        if (!how) put_in(&c->l, "My code");                  /* given a name: the code is the same */
        if (how == 1) put_in(&c->v, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&algorithm=SHA256");       /* which the older way has no place for */
        ok(!kmap_store(&d, &m, NOW + 5) && !kmap_load(&v, &d) && v.e[0]->nf == x->nf && no_repeats(e, "String"), "store");
        VEntry *y = v.e[0];
        if (!how) ok(eq(y->f[0].v, was) && eq(y->f[0].l, "My code"), "not lost");
        if (how == 1) ok(strstr(y->f[0].v, "KRSXG5CTMVRXEZLU") && strstr(y->f[1].v, "JBSWY3DPEHPK3PXP"), "both codes");
        if (how == 2) ok(eq(kdbxw_str(e, "TOTP Seed", NULL), "GEZDGNBVGY3TQOJQ") && !kdbxw_str(e, "TOTP Settings", NULL) && eq(y->f[0].v, was) && eq(y->f[1].v, "KRSXG5CTMVRXEZLU"), "another field isn't its settings");
        sm_free(was);
        vm_free(&m); vm_free(&v);
        kdbxw_free(&d);
    }
    static const char *const odd[] = { "", "not a secret!" };
    for (int i = 0; i < 2; i++) {
        KdbxDoc d;
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 0); kdbxw_str_set(e, "otp", "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP", 1);
        edit_one(&d, "one", "totp", odd[i]);
        ok(eq(kdbxw_str(e, "otp", NULL), odd[i]), "what isn't a code isn't made one");
        kdbxw_free(&d);
    }
    /* and with no memory at each step: it says so, and what is in the document isn't saved */
    int refused = 0;
    for (long k = 1; k < 100000; k++) {
        KdbxDoc d;
        VModel m;
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(e, "Title", "one", 0);
        for (int i = 0; i < 3; i++) { str_more(e, "Key", i ? i == 1 ? "b" : "c" : "a", 0); str_more(e, "Password", i ? "q" : "p", 1); }
        ok(!kmap_load(&m, &d), "load");
        put_in(&with_value(m.e[0], "b")->l, "Renamed");
        field_out(m.e[0], with_value(m.e[0], "a"));
        extern long sm_test_fail;
        sm_test_fail = k;
        int r = kmap_store(&d, &m, NOW + 5), spent = !sm_test_fail;
        sm_test_fail = 0;
        refused += r != 0;
        if (spent != (r != 0)) ok(0, "said");
        vm_free(&m);
        kdbxw_free(&d);
        if (!spent) break;
    }
    ok(refused > 50, "without memory it isn't saved");
}

/* what 0.8.10.5 left of a 2FA code goes back to how it was, once, when the vault is next saved; and nothing the person did does */
static void test_repair(void) {
#define NOTE(a) "{\"v\":1,\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"a\":\"Password\"},{\"k\":\"totp\",\"t\":\"totp\",\"a\":\"" a "\"}]}"
#define URI "otpauth://totp/?secret=GEZDGNBVGY3TQOJQ&period=60&digits=8"
#define STEAM "otpauth://totp/A:b?secret=GEZDGNBVGY3TQOJQ&digits=5&encoder=steam"
    static const struct { const char *past[4], *name, *value, *note; int back; } t[] = {
        { { "TimeOtp-Secret-Base32", "GEZDGNBVGY3TQOJQ", "TimeOtp-Period", "60" }, "otp", URI, NOTE("otp"), 0 },      /* 8 digits: it wasn't that */
        { { "TOTP Seed", "GEZD GNBV GY3T QOJQ", "TOTP Settings", "60;8" }, "otp", URI, NOTE("otp"), 1 },
        { { "TOTP Seed", "GEZD GNBV GY3T QOJQ", "TOTP Settings", "60;8" }, "otp", URI "&issuer=x", NOTE("otp"), 0 },  /* put there by the person */
        { { "TOTP Seed", "GEZD GNBV GY3T QOJQ", "TOTP Settings", "60;8" }, "otp", URI, NULL, 0 },                     /* not ours */
        { { "TOTP Seed", "JBSWY3DPEHPK3PXP", "TOTP Settings", "60;8" }, "otp", URI, NOTE("otp"), 0 },                 /* another code */
        { { NULL }, "Totp", STEAM, NOTE("Totp"), 2 }, { { NULL }, "Totp", "key=GEZDGNBVGY3TQOJQ&size=8", NOTE("Totp"), 2 },
        { { NULL }, "Totp", "what is this", NOTE("Totp"), 0 }, { { NULL }, "Totp", STEAM, NULL, 0 },
        { { NULL }, "Totp", STEAM, "{\"v\":1,\"f\":[{\"k\":\"c1\",\"t\":\"totp\",\"l\":\"Totp\",\"a\":\"Totp\"}]}", 0 } };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        KdbxDoc d;
        VModel m, v;
        char where[200] = "";
        kdbxw_new(&d, "Root", NOW);
        XNode *e = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW), *o = kdbxw_entry_add(kdbxw_top(&d), NULL, NOW);
        kdbxw_str_set(o, "Title", "other", 0); kdbxw_str_set(o, "Password", "o", 1);
        kdbxw_str_set(e, "Title", "one", 0); kdbxw_str_set(e, "Password", "p", 1);
        for (int k = 0; k < 4 && t[i].past[k]; k += 2) kdbxw_str_set(e, t[i].past[k], t[i].past[k + 1], !k);
        kdbxw_history_push(e, 20);
        for (int k = 0; k < 4 && t[i].past[k]; k += 2) kdbxw_str_del(e, t[i].past[k]);
        kdbxw_str_set(e, t[i].name, t[i].value, 1);
        if (t[i].note) kdbxw_custom_set(e, "LordOS_Item", t[i].note);
        kdbxw_time_set(e, "LastModificationTime", NOW + 1);
        ok(!kmap_load(&m, &d), "load");
        ok(eq(kdbxw_str(e, t[i].name, NULL), t[i].value), "looking changes nothing");
        set_field(&m, "other", "password", "x");
        ok(!kmap_store(&d, &m, NOW + 9), "another item changed");
        if (t[i].back == 1) {
            int p;
            ok(!kdbxw_str(e, "otp", NULL) && eq(kdbxw_str(e, "TOTP Seed", &p), "GEZD GNBV GY3T QOJQ") && p && eq(kdbxw_str(e, "TOTP Settings", &p), "60;8") && !p, "as it was");
        } else if (t[i].back == 2) ok(!kdbxw_str(e, "Totp", NULL) && eq(kdbxw_str(e, "otp", NULL), t[i].value), "its name again");
        else ok(eq(kdbxw_str(e, t[i].name, NULL), t[i].value) && !kdbxw_str(e, "TOTP Seed", NULL), "the person's stays");
        ok(xml_child(e, "History")->nkids == 1 && kdbxw_time(e, "LastModificationTime") == NOW + 1, "its past and its date");
        ok(!kmap_load(&v, &d) && kmap_same(&m, get, &d, &v, get, &d, where, sizeof where), "the item is the same");
        if (where[0]) printf("  %zu differs: %s\n", i, where);
        /* and an edit after it leaves the code alone */
        vm_free(&v);
        char *was = sm_strdup(t[i].back == 1 ? "GEZD GNBV GY3T QOJQ" : t[i].value);
        edit_one(&d, "one", "password", "new");
        ok(eq(kdbxw_str(e, t[i].back == 1 ? "TOTP Seed" : t[i].back ? "otp" : t[i].name, NULL), was), "after an edit too");
        sm_free(was);
        vm_free(&m);
        kdbxw_free(&d);
    }
#undef NOTE
#undef URI
#undef STEAM
}

static void test_fit(void) {
    static const char bad[] = "{\"v\":1,\"meta\":{},\"tags\":[],\"cats\":[{\"id\":\"a\",\"name\":\"A\\u0001\",\"icon\":\"x\",\"parent\":\"b\"},{\"id\":\"b\",\"name\":\"B\",\"icon\":\"x\",\"parent\":\"a\"},{\"id\":\"a\",\"name\":\"dup\"},{\"id\":\"internet\",\"name\":\"no\"},{\"id\":\"c\",\"name\":\"C\",\"icon\":\"x\",\"parent\":\"gone\"}],"
        "\"entries\":[{\"id\":\"" ID(1) "\",\"cat\":\"deleted\",\"title\":\"t\",\"f\":[],\"att\":[]}]}";
    KdbxDoc d;
    VModel m, v;
    char where[200] = "";
    ok(!vm_load(&m, bad, sizeof bad - 1) && !kdbxw_new(&d, "x", NOW), "load");
    for (int i = 0; i < 3; i++) att(&d, m.e[0], "scan.png", "image/png", i == 0 ? "a" : i == 1 ? "b" : "c");
    att(&d, m.e[0], "n\x01", "text/plain", "");
    ok(kmap_fit(&m) > 0 && kmap_fit(&m) == 0, "fits, once");
    ok(eq(m.e[0]->att[1].name, "scan (2).png") && eq(m.e[0]->att[2].name, "scan (3).png") && eq(m.e[0]->att[3].name, "n_") && eq(m.e[0]->cat, "general"), "names and category");
    for (int i = 0; i < 4; i++) { size_t l; void *dr; const uint8_t *p = get(&d, &m.e[0]->att[i], &l, &dr); kmap_set_bin(&m.e[0]->att[i], m.e[0]->id, p, l, kmap_bin(&m.e[0]->att[i])); }
    ok(!kmap_store(&d, &m, NOW) && !kmap_load(&v, &d) && kmap_same(&m, get, &d, &v, get, &d, where, sizeof where), "then it is the same");
    if (where[0]) printf("  differs: %s\n", where);
    vm_free(&v); vm_free(&m); kdbxw_free(&d);
}

/* ---- merging ---- */

static void two(KdbxDoc *ours, KdbxDoc *theirs, KSnap *base) {
    VModel m;
    make(ours, &m);
    vm_free(&m);
    ok(!file_trip(ours, theirs) && !ksnap_take(base, ours), "two copies");
}
static XNode *ent(KdbxDoc *d, const char *id) { uint8_t u[16]; uid(id, u); return kdbxw_find(d, "Entry", u); }
static void change(KdbxDoc *d, const char *id, const char *title, int64_t t) { XNode *e = ent(d, id); kdbxw_history_push(e, 20); kdbxw_str_set(e, "Title", title, 0); kdbxw_time_set(e, "LastModificationTime", t); }

static void test_merge(void) {
    KdbxDoc o, t;
    KSnap b;
    KMerge r;
    uint8_t u[16];
    /* apart: both changes stay */
    two(&o, &t, &b);
    change(&o, ID(1), "ours", NOW + 1);
    change(&t, ID(2), "theirs", NOW + 2);
    XNode *n = kdbxw_entry_add(kdbxw_top(&t), NULL, NOW), *n2 = kdbxw_entry_add(ent(&o, ID(4))->parent, NULL, NOW);
    kdbxw_str_set(n, "Title", "new there", 0);
    kdbxw_str_set(n2, "Title", "new here", 0);
    kdbxw_attach(&o, n2, "f", (const uint8_t *)"zz", 2, 0);
    kdbxw_delete(&t, ent(&t, ID(5)), NOW);
    kdbxw_delete(&o, ent(&o, ID(4)), NOW);
    uint8_t nid[16], nid2[16];
    kdbxw_uuid(n, nid);
    kdbxw_uuid(n2, nid2);
    ok(!kmap_merge(&t, &o, &b, NULL, 0, NOW + 9, &r) && r.n == 0 && r.added == 1 && r.changed == 1 && r.deleted == 1, "no conflict");
    n2 = kdbxw_find(&t, "Entry", nid2);
    ok(eq(kdbxw_str(ent(&t, ID(1)), "Title", NULL), "ours") && eq(kdbxw_str(ent(&t, ID(2)), "Title", NULL), "theirs") && kdbxw_find(&t, "Entry", nid) && n2 &&
       eq(xml_text(xml_child(n2->parent, "Name")), "Clientes ñ") && kdbxw_attachment(&t, n2, "f") && !ent(&t, ID(5)) && !ent(&t, ID(4)), "both sides' changes");
    kmerge_free(&r); ksnap_free(&b); kdbxw_free(&o); kdbxw_free(&t);
    /* the same item on both sides: the newest stays, the other is in its past; and choosing the other */
    for (int newer = 0; newer < 2; newer++) {
        two(&o, &t, &b);
        change(&o, ID(1), "ours", NOW + (newer ? 10 : 1));
        change(&t, ID(1), "theirs", NOW + 5);
        ok(!kmap_merge(&t, &o, &b, NULL, 0, NOW + 20, &r) && r.n == 1 && r.v[0].kind == KC_BOTH && r.v[0].mine == newer, "a conflict");
        XNode *e = ent(&t, ID(1)), *h = xml_child(e, "History");
        ok(eq(kdbxw_str(e, "Title", NULL), newer ? "ours" : "theirs") && eq(kdbxw_str(h->kids[h->nkids - 1], "Title", NULL), newer ? "theirs" : "ours"), "nothing is lost");
        int hn = h->nkids;
        uid(ID(1), u);
        ok(!kmap_swap(&t, u, r.v[0].other, NOW + 30, NULL), "swap");
        e = ent(&t, ID(1));
        h = xml_child(e, "History");
        ok(eq(kdbxw_str(e, "Title", NULL), newer ? "theirs" : "ours") && h->nkids == hn && eq(kdbxw_str(h->kids[hn - 1], "Title", NULL), newer ? "ours" : "theirs") && kdbxw_attachment(&t, e, "scan.png"), "the other one, and this one in its past");
        kmerge_free(&r); ksnap_free(&b); kdbxw_free(&o); kdbxw_free(&t);
    }
    /* deleted on one side, changed on the other: it stays, and is asked */
    two(&o, &t, &b);
    change(&o, ID(1), "ours", NOW + 1);
    kdbxw_delete(&t, ent(&t, ID(1)), NOW + 2);
    change(&t, ID(2), "theirs", NOW + 1);
    kdbxw_delete(&o, ent(&o, ID(2)), NOW + 2);
    ok(!kmap_merge(&t, &o, &b, NULL, 0, NOW + 9, &r) && r.n == 2 && ent(&t, ID(1)) && ent(&t, ID(2)), "a deleted item that changed stays");
    XNode *del = xml_child(xml_child(t.root, "Root"), "DeletedObjects");
    int buried = 0;
    uid(ID(1), u);
    for (int i = 0; del && i < del->nkids; i++) { uint8_t x[16]; buried |= !kdbxw_uuid(del->kids[i], x) && !memcmp(x, u, 16); }
    ok(!buried, "without a record that would delete it again");
    kmerge_free(&r); ksnap_free(&b); kdbxw_free(&o); kdbxw_free(&t);
    /* joined only because the person says that they are of one vault: nothing is taken away and nothing goes to the Trash, all is asked */
    two(&o, &t, &b);
    ksnap_free(&b);
    for (int i = 0; i < 2; i++) { uid(ID(6), u); kdbxw_entry_add(ent(i ? &t : &o, ID(1))->parent, u, NOW); }
    uid("0123456789abcdef0123456789abcdef", u);
    for (int i = 0; i < 2; i++) { KdbxDoc *d = i ? &t : &o; kdbxw_move(ent(d, ID(5)), kdbxw_group_add(kdbxw_top(d), "Theirs too", u, NOW), NOW); }
    kdbxw_delete(&o, ent(&o, ID(1)), NOW + 2);
    kdbxw_recycle(&o, ent(&o, ID(2)), "Bin", NOW + 2);
    change(&o, ID(6), "ours", NOW + 1);
    change(&t, ID(6), "theirs", NOW + 3);
    kdbxw_delete(&t, ent(&t, ID(4)), NOW + 2);
    kdbxw_recycle(&o, kdbxw_find(&o, "Group", u), "Bin", NOW + 2);
    int binned = 0;
    for (const XNode *n = ent(&o, ID(5)); n; n = n->parent) binned |= !strcmp(n->name, "Group") && eq(xml_text(xml_child(n, "Name")), "Papelera");
    ok(binned, "one is in the Trash of ours, with its category");
    ok(!kmap_join_said(&t, &o, NOW + 9, &r) && r.deleted == 0, "joined without what both had before");
    static const char *const five[] = { NULL, ID(1), ID(2), ID(6), ID(4), ID(5) };
    KConflict *cv;
    int nc = kmap_conflicts(&t, &cv), kinds = 0;
    for (int i = 0; i < nc; i++) for (int k = 1; k <= 5; k++) { uid(five[k], u); if (!memcmp(u, cv[i].id, 16)) kinds |= cv[i].kind << 2 * k; }
    ok(nc == 5 && kinds == (KC_DELETED_HERE << 2 | KC_DELETED_HERE << 4 | KC_BOTH << 6 | KC_DELETED_THERE << 8 | KC_DELETED_HERE << 10), "each of the five is asked, by what it is");
    for (int k = 1, in = 0; k <= 5; k++) {
        in = 0;
        for (const XNode *n = ent(&t, five[k]); n; n = n->parent) in |= !strcmp(n->name, "Group") && eq(xml_text(xml_child(n, "Name")), "Papelera");
        ok(ent(&t, five[k]) && !in, "and it is there, not in the Trash");
    }
    sm_free(cv); kmerge_free(&r); kdbxw_free(&o); kdbxw_free(&t);
    /* what a program changes just by saving is not a change; the snapshot through text */
    two(&o, &t, &b);
    char *txt = ksnap_text(&b);
    ksnap_free(&b);
    ok(txt && !ksnap_parse(&b, txt), "the snapshot as text");
    sm_free(txt);
    XNode *e = ent(&t, ID(1));
    kdbxw_child_set(e, "Tags", " x, work;Favorite,a b");
    kdbxw_child_set(e, "AutoType", "");
    kdbxw_str_set(e, "Nothing", "", 0);
    kdbxw_custom_set(e, "_LAST_MODIFIED", "today");
    kdbxw_time_set(e, "LastAccessTime", NOW + 77);
    change(&o, ID(1), "ours", NOW + 1);
    ok(!kmap_merge(&t, &o, &b, NULL, 0, NOW + 9, &r) && r.n == 0 && eq(kdbxw_str(ent(&t, ID(1)), "Title", NULL), "ours"), "saving alone is not a change");
    kmerge_free(&r);
    /* merging twice changes nothing more */
    KSnap s1, s2;
    ksnap_take(&s1, &t);
    ok(!kmap_merge(&t, &o, NULL, NULL, 0, NOW + 10, &r) && !ksnap_take(&s2, &t) && s1.n == s2.n && !memcmp(s1.v, s2.v, sizeof *s1.v * (size_t)s1.n), "again: the same");
    kmerge_free(&r); ksnap_free(&s1); ksnap_free(&s2); ksnap_free(&b); kdbxw_free(&o); kdbxw_free(&t);
}

/* another program read the file, we saved, and it saved over us: what it hadn't seen comes back, what it did stays, and
 * what it really deleted stays deleted */
static void test_lost_write(void) {
    KdbxDoc o, t;
    KSnap b;
    KMerge r;
    uint8_t nid[16], tid[16];
    two(&o, &t, &b);                                         /* t: what the other program has read */
    ksnap_free(&b);
    ok(!ksnap_take(&b, &o) && !kmap_merge(&t, &o, &b, NULL, 0, NOW, &r) && !r.touched, "the same: nothing lost, nothing to save");
    ksnap_free(&b);
    XNode *n = kdbxw_entry_add(ent(&o, ID(4))->parent, NULL, NOW + 1), *x = kdbxw_entry_add(kdbxw_top(&t), NULL, NOW + 3);
    kdbxw_str_set(n, "Title", "saved here", 0); kdbxw_uuid(n, nid);
    kdbxw_str_set(x, "Title", "made there", 0); kdbxw_uuid(x, tid);
    change(&o, ID(1), "ours", NOW + 2);
    ok(!ksnap_take(&b, &o), "saved");                        /* and that is what the file had last */
    change(&t, ID(2), "theirs", NOW + 3);
    kdbxw_delete(&t, ent(&t, ID(5)), NOW + 3);
    int past = xml_child(ent(&t, ID(1)), "History") ? xml_child(ent(&t, ID(1)), "History")->nkids : 0;
    ok(!kmap_merge(&t, &o, &b, NULL, 0, NOW + 9, &r) && r.n == 0 && r.back == 2 && r.deleted == 1 && r.added == 1, "two come back, nobody is asked");
    ok(kdbxw_find(&t, "Entry", nid) && kdbxw_find(&t, "Entry", tid) && !ent(&t, ID(5)) && eq(kdbxw_str(ent(&t, ID(1)), "Title", NULL), "ours") && eq(kdbxw_str(ent(&t, ID(2)), "Title", NULL), "theirs"), "both sides'");
    ok(xml_child(ent(&t, ID(1)), "History")->nkids == past + 1, "the one before is in its past once");
    ok(r.touched, "it has to be saved");
    KMerge r2;
    ok(!kmap_merge(&t, &o, &b, NULL, 0, NOW + 10, &r2) && !r2.back && !r2.n, "and that is the end of it");
    kmerge_free(&r); ksnap_free(&b); kdbxw_free(&o); kdbxw_free(&t);
}

/* a file with UUIDs used twice, and by a group and an entry at once: another program's mistake, or on purpose (review of
 * 2026-12-23). One case at a time: each read freed memory before it was fixed. */
static void set_id(XNode *n, const uint8_t u[16]) { char *t = b64_encode(u, 16); kdbxw_child_set(n, "UUID", t); sm_free(t); }

static void test_ids(int which) {
    KdbxDoc o, t;
    KSnap b;
    KMerge r;
    VModel m;
    uint8_t u[16];
    if (which == 0) {                                        /* the same (id, kind) twice in what both had, deleted here */
        two(&o, &t, &b);
        uid(ID(5), u);
        KSnap twice = { .v = sm_alloc(sizeof *b.v * (size_t)(b.n + 1)) };
        for (int i = 0; i < b.n; i++) { twice.v[twice.n++] = b.v[i]; if (!memcmp(b.v[i].id, u, 16)) twice.v[twice.n++] = b.v[i]; }
        kdbxw_delete(&o, ent(&o, ID(5)), NOW);
        ok(!kmap_merge(&t, &o, &twice, NULL, 0, NOW + 9, &r) && !ent(&t, ID(5)), "an id twice in the snapshot");
        kmerge_free(&r);
        char *txt = ksnap_text(&twice);
        KSnap p;
        ok(ksnap_parse(&p, txt) == -1 && !p.v, "and such a snapshot isn't read");
        sm_free(txt);
        ksnap_free(&twice);
        /* two entries with one id in the file itself */
        set_id(kdbxw_entry_add(kdbxw_top(&o), NULL, NOW), (uid(ID(1), u), u));
        ksnap_free(&b);
        ok(!ksnap_take(&b, &o), "snapshot");
        int same = 0;
        for (int i = 1; i < b.n; i++) same += !memcmp(b.v[i].id, b.v[i - 1].id, 16) && b.v[i].group == b.v[i - 1].group;
        ok(!same, "each id once");
        ksnap_free(&b); kdbxw_free(&o); kdbxw_free(&t);
    } else if (which == 1) {                                 /* a category taken away whose group has the id of an entry */
        make(&o, &m);
        vm_free(&m);
        uid(ID(5), u);
        XNode *g = kdbxw_group_add(kdbxw_top(&o), "Shared", u, NOW);
        kdbxw_custom_set(g, "LordOS_Category", "{\"id\":\"u9\",\"icon\":\"key\"}");
        kdbxw_move(ent(&o, ID(5)), kdbxw_group_add(kdbxw_top(&o), "Later", NULL, NOW), NOW);     /* after it in the file, so the group is met first */
        ok(!kmap_load(&m, &o), "load");
        sm_free(m.cats);
        m.cats = sm_strdup("[]");
        for (int i = 0; i < m.n; i++) if (!strcmp(m.e[i]->cat, "u2")) { sm_free(m.e[i]->cat); m.e[i]->cat = sm_strdup("general"); }
        vm_find(&m, ID(5))->fav = 1;
        ok(!kmap_store(&o, &m, NOW + 1), "a group and an entry with one id");
        VModel v;
        ok(!kmap_load(&v, &o) && vm_find(&v, ID(5)) && vm_find(&v, ID(5))->fav && !strstr(v.cats, "u9"), "the entry is changed, the group is gone");
        vm_free(&v); vm_free(&m); kdbxw_free(&o);
    } else {                                                 /* in the bin, saying it is in a category of the system's */
        static const char *const cats[] = { "mailkeys", "keyring", "secrets", "../x", "a b" };
        for (int i = 0; i < 5; i++) {
            char j[100];
            kdbxw_new(&o, "R", NOW);
            XNode *e = kdbxw_entry_add(kdbxw_top(&o), NULL, NOW);
            snprintf(j, sizeof j, "{\"v\":1,\"c\":\"%s\",\"f\":[]}", cats[i]);
            kdbxw_custom_set(e, "LordOS_Item", j);
            ok(!kmap_load(&m, &o) && m.n == 1 && eq(m.e[0]->cat, "general"), "not a category a file can name");
            vm_free(&m);
            kdbxw_recycle(&o, e, "Bin", NOW);
            kdbxw_child_set(e, "PreviousParentGroup", "");
            ok(!kmap_load(&m, &o) && m.n == 1 && m.e[0]->trash && eq(m.e[0]->cat, "general") && !m.e[0]->mailkey, "nor in the bin");
            vm_free(&m);
            kdbxw_free(&o);
        }
    }
}

/* random changes on both sides: nothing that either had is lost, and the result is a good file */
static uint32_t rs = 7;
static uint32_t rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static void random_changes(KdbxDoc *d, const char *tag) {
    VModel m;
    if (kmap_load(&m, d)) return;
    for (int k = 0; k < 6; k++) {
        VEntry *e = m.n ? m.e[rnd() % (unsigned)m.n] : NULL;
        char js[400];
        static const char *const cats[] = { "internet", "u1", "u2", "cards", "general" };
        switch (rnd() % 6) {
        case 0: snprintf(js, sizeof js, "{\"cat\":\"%s\",\"title\":\"%s%u\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"%u\"}]}", cats[rnd() % 5], tag, rnd(), rnd()); save(&m, js); break;
        case 1: case 2: if (e) { snprintf(js, sizeof js, "{\"id\":\"%s\",\"cat\":\"%s\",\"title\":\"%s%u\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"%u\"}]}", e->id, rnd() % 2 ? e->cat : cats[rnd() % 5], tag, rnd(), rnd()); save(&m, js); } break;
        case 3: if (e) vm_remove(&m, e->id); break;
        case 4: if (e) e->trash = e->trash ? 0 : NOW; break;
        case 5: if (e) e->fav = !e->fav; break;
        }
    }
    ok(!kmap_store(d, &m, NOW), "random store");
    vm_free(&m);
}
static void test_random(void) {
    for (int round = 0; round < 150; round++) {
        KdbxDoc o, t, f;
        KSnap b, so, st;
        KMerge r;
        VModel m, v;
        char where[200];
        vm_load(&m, VAULT, sizeof VAULT - 1);
        kdbxw_new(&o, "P", NOW);
        kmap_store(&o, &m, NOW);
        vm_free(&m);
        file_trip(&o, &t);
        ksnap_take(&b, &o);
        random_changes(&o, "o");
        random_changes(&t, "t");
        ksnap_take(&so, &o);
        ksnap_take(&st, &t);
        int bad = kmap_merge(&t, &o, &b, NULL, 0, NOW + 9, &r);
        if (bad) { ok(0, "merge"); continue; }
        for (int side = 0; side < 2 && !bad; side++) {
            const KSnap *s = side ? &st : &so, *other = side ? &so : &st;
            for (int i = 0; i < s->n && !bad; i++) {
                int base_same = 0, in_other = 0;
                for (int k = 0; k < b.n; k++) if (!memcmp(b.v[k].id, s->v[i].id, 16)) base_same = !memcmp(b.v[k].h, s->v[i].h, 16);
                for (int k = 0; k < other->n; k++) in_other |= !memcmp(other->v[k].id, s->v[i].id, 16);
                if (s->v[i].group || (base_same && !in_other)) continue;     /* unchanged here and deleted there: it goes */
                if (!kdbxw_find(&t, "Entry", s->v[i].id)) bad = 1;
            }
        }
        ok(!bad, "nothing changed is lost");
        ok(!file_trip(&t, &f) && !kmap_load(&m, &t) && !kmap_load(&v, &f) && kmap_same(&m, get, &t, &v, get, &f, where, sizeof where), "a good file");
        vm_free(&m); vm_free(&v);
        kmerge_free(&r); ksnap_free(&b); ksnap_free(&so); ksnap_free(&st);
        kdbxw_free(&o); kdbxw_free(&t); kdbxw_free(&f);
    }
}

static void test_big(void) {
    KdbxDoc d;
    VModel m, v;
    char js[300];
    vm_init(&m);
    m.meta = sm_strdup("{}"); m.cats = sm_strdup("[]"); m.tags = sm_strdup("[]");
    for (int i = 0; i < 10000; i++) { snprintf(js, sizeof js, "{\"cat\":\"internet\",\"title\":\"Site %d\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"u%d\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p%d\"}]}", i, i, i); save(&m, js); }
    kdbxw_new(&d, "big", NOW);
    clock_t t0 = clock();
    int r = kmap_store(&d, &m, NOW);
    clock_t t1 = clock();
    r |= kmap_load(&v, &d);
    clock_t t2 = clock();
    r |= kmap_store(&d, &v, NOW);
    clock_t t3 = clock();
    KSnap s;
    r |= ksnap_take(&s, &d);
    clock_t t4 = clock();
    ok(!r && kmap_same(&m, get, &d, &v, get, &d, NULL, 0), "10,000 items");
    printf("  10,000 items: put in %.0f ms, read %.0f ms, saving no change %.0f ms, snapshot %.0f ms (with the sanitizers)\n",
           (double)(t1 - t0) * 1e3 / CLOCKS_PER_SEC, (double)(t2 - t1) * 1e3 / CLOCKS_PER_SEC, (double)(t3 - t2) * 1e3 / CLOCKS_PER_SEC, (double)(t4 - t3) * 1e3 / CLOCKS_PER_SEC);
    ksnap_free(&s); vm_free(&m); vm_free(&v); kdbxw_free(&d);
}

/* Memory that ends at any point (every allocation failing once): what is copied, loaded, changed or read from a file is
 * whole, or isn't there. An item with a mark (a sealed token, one of Mail's keys) never comes out as an ordinary one. */
extern long sm_test_fail;
static const char MARKED[] =
    "{\"v\":1,\"meta\":{\"autolock\":60},\"cats\":[{\"id\":\"g1\",\"name\":\"Uno\"}],\"tags\":[\"a\"],\"entries\":["
    "{\"id\":\"00000000000000000000000000000001\",\"cat\":\"keyring\",\"title\":\"tok\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"s1\"}],\"x\":{\"kr\":{\"owner\":\"mail-oauth\"}}},"
    "{\"id\":\"00000000000000000000000000000002\",\"cat\":\"mailkeys\",\"title\":\"key\",\"f\":[{\"k\":\"private_key\",\"t\":\"hidden\",\"v\":\"s2\"}],\"x\":{\"mk\":{\"kind\":\"pgp\"}}},"
    "{\"id\":\"00000000000000000000000000000003\",\"cat\":\"g1\",\"title\":\"it\",\"notes\":\"n\",\"tags\":[\"a\",\"b\"],\"created\":5,\"modified\":6,\"f\":[{\"k\":\"username\",\"t\":\"text\",\"l\":\"U\",\"v\":\"me\"}],"
    "\"att\":[{\"id\":\"0000000000000000000000000000000a\",\"name\":\"f\",\"mime\":\"m\",\"size\":1,\"nonce\":\"000000000000000000000000000000000000000000000001\",\"mac\":\"00000000000000000000000000000001\"}],"
    "\"hist\":[{\"t\":4,\"title\":\"it\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"old\"}]}],\"x\":{\"z\":1}}]}";
static char *entry_text(const VEntry *e) {
    VModel one = { .e = (VEntry **)&e, .n = 1, .meta = (char *)"{}", .cats = (char *)"[]", .tags = (char *)"[]" };
    size_t n;
    return vm_dump(&one, &n);
}
static int marks_ok(const VModel *m) {
    const VEntry *a = vm_find(m, "00000000000000000000000000000001"), *b = vm_find(m, "00000000000000000000000000000002"), *c = vm_find(m, "00000000000000000000000000000003");
    return a && b && c && a->sealed && !a->mailkey && b->mailkey && !b->sealed && !c->sealed && !c->mailkey;
}
/* a save tried twice may leave the version before twice in the past: more, never less */
static void once(char *s) {
    static const char v[] = "{\"t\":6,\"title\":\"it\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"l\":\"U\",\"v\":\"me\"}]},";
    char *p = s ? strstr(s, v) : NULL, *q = p ? strstr(p + 1, v) : NULL;
    if (q) memmove(q, q + sizeof v - 1, strlen(q + sizeof v - 1) + 1);
}
static void test_memory_ends(void) {
    VModel m, t;
    size_t n;
    ok(!vm_load(&m, MARKED, strlen(MARKED)) && marks_ok(&m), "marked items");
    int lost = 0, refused = 0, whole = 0;
    for (int i = 0; i < m.n; i++) {
        char *want = entry_text(m.e[i]);
        for (long k = 1; k < 400; k++) {
            sm_test_fail = k;
            VEntry *c = vm_copy(m.e[i]);
            int spent = !sm_test_fail;
            sm_test_fail = 0;
            if (c) { char *got = entry_text(c); if (!eq(got, want) || c->sealed != m.e[i]->sealed || c->mailkey != m.e[i]->mailkey || !c->fold) lost++; else whole++; sm_free(got); vm_entry_free(c); } else refused++;
            if (!spent) break;
        }
        sm_free(want);
    }
    ok(!lost && refused && whole, "a copy is whole or isn't");
    if (lost) printf("  %d copies came out with something missing\n", lost);
    char *all = vm_dump(&m, &n);
    lost = refused = 0;
    for (long k = 1; k < 4000; k++) {
        sm_test_fail = k;
        int r = vm_load(&t, MARKED, strlen(MARKED)), spent = !sm_test_fail;
        sm_test_fail = 0;
        if (r) refused++; else { char *got = vm_dump(&t, &n); if (!eq(got, all) || !marks_ok(&t)) { if (!lost) printf("  k %ld\n   %s\n   %s\n", k, got ? got : "-", all); lost++; } sm_free(got); vm_free(&t); }
        if (!spent) break;
    }
    ok(!lost && refused, "a vault opens whole or doesn't");
    if (lost) printf("  %d loads came out with something missing\n", lost);
    /* a change to each: it is made, or everything stays as it was */
    lost = refused = 0;
    for (int i = 0; i < 4; i++) for (long k = 1; k < 4000; k++) {
        static const char *const ed[4] = { "{\"id\":\"00000000000000000000000000000001\",\"cat\":\"keyring\",\"title\":\"tok\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"new\"}]}",
            "{\"id\":\"00000000000000000000000000000002\",\"cat\":\"mailkeys\",\"title\":\"key\",\"f\":[{\"k\":\"private_key\",\"t\":\"hidden\",\"keep\":true}],\"x\":{\"mk\":{\"kind\":\"pgp\"}}}",
            "{\"id\":\"00000000000000000000000000000003\",\"cat\":\"g1\",\"title\":\"it2\",\"notes\":\"n2\",\"tags\":[\"c\"],\"f\":[{\"k\":\"username\",\"t\":\"text\",\"l\":\"U\",\"keep\":true}]}",
            "{\"cat\":\"keyring\",\"title\":\"tok2\",\"created\":1,\"modified\":1,\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"x\"}],\"x\":{\"kr\":{\"owner\":\"mail-oauth\"}}}" };
        Vj j;
        VEntry *e = NULL;
        char err[64];
        if (vm_load(&t, MARKED, strlen(MARKED)) || vj_parse(&j, ed[i], strlen(ed[i]))) { ok(0, "setup"); return; }
        sm_test_fail = k;
        int r = vm_upsert(&t, &j, 0, &e, err, sizeof err), spent = !sm_test_fail;
        sm_test_fail = 0;
        if (r) { refused++; char *got = vm_dump(&t, &n); if (!eq(got, all)) lost++; sm_free(got); }
        else if (!marks_ok(&t) || !e->hist || !e->title || !e->cat || (i == 3 ? !e->sealed : i == 1 ? !eq(vm_field(e, "private_key"), "s2") : 0) ||
                 (i == 2 && (e->natt != 1 || !eq(vm_field(e, "username"), "me") || strcmp(e->notes ? e->notes : "", "n2") || e->ntags != 1 || !strstr(e->hist, "\"old\"") || !e->x || strcmp(e->f[0].l ? e->f[0].l : "", "U")))) lost++;
        vj_free(&j);
        vm_free(&t);
        if (!spent) break;
    }
    ok(!lost && refused, "a change is made whole or isn't made");
    if (lost) printf("  %d changes came out with something missing\n", lost);
    /* the same items out of a .kdbx */
    KdbxDoc d;
    lost = refused = 0;
    kdbxw_new(&d, "t", 1);
    for (int a = 0; a < m.e[2]->natt; a++) { sm_free(m.e[2]->att[a].name); sm_free(m.e[2]->att[a].mime); }
    m.e[2]->natt = 0;
    att(&d, m.e[2], "f.txt", "text/plain", "contents");
    ok(!kmap_store(&d, &m, 9), "in a file");
    vm_free(&t);
    ok(!kmap_load(&t, &d), "and out");
    char *file = vm_dump(&t, &n);
    vm_free(&t);
    for (long k = 1; k < 20000; k++) {
        sm_test_fail = k;
        int r = kmap_load(&t, &d), spent = !sm_test_fail;
        sm_test_fail = 0;
        if (r) refused++; else { char *got = vm_dump(&t, &n); if (!eq(got, file)) lost++; sm_free(got); vm_free(&t); }
        if (!spent) break;
    }
    ok(!lost && refused, "a file is read whole or isn't");
    if (lost) printf("  %d reads came out with something missing\n", lost);
    /* saving a change, and merging: done, or refused and done the next time, with nothing of the person's lost */
    lost = refused = 0;
    uint8_t *f;
    char err[64];
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    ok(!kdbxw_write(&d, COMP, &f, &n, err, sizeof err), "written");
    char *want = NULL;                                       /* what it comes to with memory: the first turn */
    for (long k = 0; k < 20000; k++) {
        KdbxDoc a, b;
        KSnap base;
        KMerge g;
        VModel w, u;
        if (kdbxw_open(&a, f, n, COMP, err, sizeof err) || kdbxw_open(&b, f, n, COMP, err, sizeof err) || kmap_load(&w, &a) || ksnap_take(&base, &a)) { ok(0, "setup"); break; }
        VEntry *e = w.e[0];
        sm_free(e->title); e->title = sm_strdup("changed"); e->modified = NOW;
        sm_test_fail = k;
        int r = kmap_store(&a, &w, NOW), spent = !sm_test_fail;
        sm_test_fail = 0;
        if (r) { refused++; r = kmap_store(&a, &w, NOW); }
        if (r || kmap_load(&u, &a)) lost++;
        else { size_t l; char *got = vm_dump(&u, &l); once(got); if (!want) { want = got; got = NULL; } else if (!eq(got, want)) { lost++; } sm_free(got); vm_free(&u); }
        sm_test_fail = k;
        r = kmap_merge(&b, &a, &base, NULL, 0, NOW, &g);
        int spent2 = !sm_test_fail;
        sm_test_fail = 0;
        if (r) refused++;
        else { if (kmap_load(&u, &b)) lost++; else { size_t l; char *got = vm_dump(&u, &l); once(got); if (!eq(got, want)) lost++; sm_free(got); vm_free(&u); } kmerge_free(&g); }
        vm_free(&w); ksnap_free(&base); kdbxw_free(&a); kdbxw_free(&b);
        if (k && !spent && !spent2) break;
    }
    ok(!lost && refused, "a change is saved or merged whole, or refused");
    if (lost) printf("  %d saves or merges lost something\n", lost);
    sm_free(want);
    sm_free(f);
    sm_free(file);
    kdbxw_free(&d);
    sm_free(all);
    vm_free(&m);
}

/* both sides changed an item more than once: every version of either side is in the past of the one that stays */
static void test_both_pasts(void) {
    static const char *const base[] = { "a" }, *const left[] = { "b1", "b2", "b3" }, *const right[] = { "c1", "c2" };
    for (int newer = 0; newer < 2; newer++) {
        KdbxDoc d, o, t;
        VModel m;
        KSnap s;
        KMerge g;
        char err[64];
        static const char v[] = "{\"v\":1,\"entries\":[{\"id\":\"00000000000000000000000000000001\",\"cat\":\"internet\",\"title\":\"x\",\"modified\":100,\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"a\"}]}]}";
        ok(!vm_load(&m, v, strlen(v)) && !kdbxw_new(&d, "t", 1) && !kmap_store(&d, &m, 100) && !file_trip(&d, &o) && !file_trip(&d, &t) && !ksnap_take(&s, &d), "one file, twice");
        for (int side = 0; side < 2; side++) for (int i = 0; i < (side ? 2 : 3); i++) {
            sm_free(m.e[0]->f[0].v);
            m.e[0]->f[0].v = sm_strdup(side ? right[i] : left[i]);
            m.e[0]->modified = 200 + 10 * i + ((side == newer) ? 500 : 0);
            ok(!kmap_store(side ? &t : &o, &m, m.e[0]->modified), "changed");
        }
        ok(!kmap_merge(&t, &o, &s, NULL, 0, 2000, &g) && g.n == 1 && g.v[0].kind == KC_BOTH, "merged, and asked about");
        VModel r;
        ok(!kmap_load(&r, &t), "read");
        size_t l;
        char *all = vm_dump(&r, &l);
        for (int i = 0; i < 6; i++) { char q[16]; snprintf(q, sizeof q, "\"%s\"", i < 3 ? left[i] : i < 5 ? right[i - 3] : base[0]); ok(strstr(all, q), q); }
        ok(eq(vm_field(r.e[0], "username"), newer ? "c2" : "b3"), "the newest stays");
        uint8_t u[16] = { 0 };
        u[15] = 1;
        ok(!kmap_swap(&t, u, g.v[0].other, 3000, NULL), "the other one");
        vm_free(&r);
        ok(!kmap_load(&r, &t) && eq(vm_field(r.e[0], "username"), newer ? "b3" : "c2"), "is the last of the other side");
        sm_free(all);
        all = vm_dump(&r, &l);
        for (int i = 0; i < 6; i++) { char q[16]; snprintf(q, sizeof q, "\"%s\"", i < 3 ? left[i] : i < 5 ? right[i - 3] : base[0]); ok(strstr(all, q), q); }
        sm_free(all);
        (void)err;
        vm_free(&r); vm_free(&m); ksnap_free(&s); kmerge_free(&g); kdbxw_free(&d); kdbxw_free(&o); kdbxw_free(&t);
    }
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "shared")) { test_shared(); test_shared_more(); printf("shared: %d/%d\n", total - fails, total); return fails ? 1 : 0; }
    if (argc > 1) { test_ids(atoi(argv[1])); printf("case %s: %d/%d\n", argv[1], total - fails, total); return fails ? 1 : 0; }
    for (int i = 0; i < 3; i++) test_ids(i);
    test_round();
    test_changes();
    test_memory_ends();
    test_foreign();
    test_kept();
    test_shared();
    test_shared_more();
    test_repair();
    test_fit();
    test_merge();
    test_lost_write();
    test_both_pasts();
    test_random();
    test_big();
    printf("kdbxmap-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
