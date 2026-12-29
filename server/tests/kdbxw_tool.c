/* kdbxw_tool.c — makes, rewrites and lists KDBX files with src/vault/kdbxw.c, for tests/kdbxw_cli.sh (which asks
 * keepassxc-cli about them). Test files only: the password goes on the command line.
 *   make OUT PW aes|chacha gzip|plain aes|argon2d|argon2id [KEYFILE]    one item of each kind, as Passwords would map it
 *   copy IN OUT PW [KEYFILE]       opened and written back
 *   edit IN OUT PW [KEYFILE]       the same with a change to every entry (a string, and its history)
 *   dump IN PW [KEYFILE]           everything in it, one line each, without times and what a save changes by itself
 *   totp SECRET                    the code of now
 *   app IN OUT PW KEYFILE|- WHAT TITLE [FIELD VALUE]    a change as the Passwords app makes it, through the items (kdbxmap.c and
 *                                  vmodel.c): set (FIELD: a field's key, its label, or notes), fav, trash, restore, purge, none
 *   salt IN                        what a security key is asked for that file, in hexadecimal (kdbx_challenge)
 *   again IN OUT PW|- KEYFILE|- SECRET|-    a change to every entry, saved with the salt it has. SECRET: 40 hexadecimal digits, the one of a software YubiKey
 *   items IN PW KEYFILE|-          the items as the app sees them, with what is hidden */
#include "vault/kdbxw.h"
#include "vault/kdbxmap.h"
#include "vault/smem.h"
#include "vault/totp.h"
#include "pkg/crypto.h"
#include "otpsoft.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int die(const char *what, const char *why) { fprintf(stderr, "kdbxw-tool: %s: %s\n", what, why); exit(1); }

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) die(p, "can't open");
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    rewind(f);
    uint8_t *b = malloc(*n + 1);
    if (!b || fread(b, 1, *n, f) != *n) die(p, "can't read");
    fclose(f);
    return b;
}

static void key(const char *pw, const char *kf, uint8_t comp[32]) {
    size_t n = 0;
    uint8_t *k = kf ? slurp(kf, &n) : NULL;
    char err[64];
    if (kdbx_composite(pw, k, n, comp, err, sizeof err)) die("key", err);
    free(k);
}

static void load(KdbxDoc *d, const char *p, const uint8_t comp[32]) {
    size_t n;
    uint8_t *f = slurp(p, &n);
    char err[64];
    if (kdbxw_open(d, f, n, comp, err, sizeof err)) die(p, err);
    free(f);
}

static void save(KdbxDoc *d, const char *p, const uint8_t comp[32]) {
    uint8_t *f;
    size_t n;
    char err[64], where[256];
    if (kdbxw_write(d, comp, &f, &n, err, sizeof err)) die(p, err);
    KdbxDoc b;
    if (kdbxw_open(&b, f, n, comp, err, sizeof err)) die("reading it back", err);
    if (!kdbxw_equal(d, &b, where, sizeof where)) die("reading it back: differs at", where);
    kdbxw_free(&b);
    FILE *o = fopen(p, "wb");
    if (!o || fwrite(f, 1, n, o) != n || fclose(o)) die(p, "can't write");
    sm_free(f);
}

static void must(int r) { if (r) die("make", "a setter failed"); }

static void make(KdbxDoc *d) {
    int64_t now = 1798000000;
    must(kdbxw_new(d, "LordOS test", now));
    XNode *top = kdbxw_top(d), *net = kdbxw_group_add(top, "Internet", NULL, now), *cards = kdbxw_group_add(top, "Cards", NULL, now),
          *wifi = kdbxw_group_add(top, "Wi-Fi", NULL, now), *ssh = kdbxw_group_add(top, "Servers", NULL, now), *sub = kdbxw_group_add(net, "Clientes ñ", NULL, now);
    must(kdbxw_custom_set(net, "LordOS_Category", "internet"));
    XNode *e = kdbxw_entry_add(net, NULL, now);
    must(kdbxw_str_set(e, "Title", "Bank", 0) || kdbxw_str_set(e, "UserName", "ana@example.com", 0) || kdbxw_str_set(e, "Password", "old one", 1) ||
         kdbxw_str_set(e, "URL", "https://bank.example/?a=1&b=2", 0) || kdbxw_str_set(e, "Notes", "first line\nsecond <line> & \"more\"", 0));
    must(kdbxw_history_push(e, 20) || kdbxw_str_set(e, "Password", "p<&>\"' ñ 🔑", 1) || kdbxw_time_set(e, "LastModificationTime", now + 60));
    must(kdbxw_str_set(e, "otp", "otpauth://totp/bank:ana?secret=JBSWY3DPEHPK3PXP&period=30&digits=6&issuer=bank", 1) ||
         kdbxw_str_set(e, "KP2A_URL", "https://login.bank.example", 0));
    const char *tags[] = { "work", "two words" };
    must(kdbxw_tags_set(e, tags, 2) || kdbxw_attach(d, e, "scan.txt", (const uint8_t *)"attached text\n", 14, 0) ||
         kdbxw_custom_set(e, "LordOS_Item", "{\"v\":1,\"cat\":\"internet\",\"rotate\":90}"));
    e = kdbxw_entry_add(cards, NULL, now);
    must(kdbxw_str_set(e, "Title", "Visa", 0) || kdbxw_str_set(e, "Cardholder", "Ana Pérez", 0) || kdbxw_str_set(e, "Card number", "4111111111111111", 1) ||
         kdbxw_str_set(e, "Expiry", "12/29", 0) || kdbxw_str_set(e, "CVV", "123", 1) || kdbxw_custom_set(e, "LordOS_Item", "{\"v\":1,\"cat\":\"cards\"}"));
    e = kdbxw_entry_add(wifi, NULL, now);
    must(kdbxw_str_set(e, "Title", "Home", 0) || kdbxw_str_set(e, "Network name", "Casa", 0) || kdbxw_str_set(e, "Password", "wifi pass", 1) || kdbxw_str_set(e, "Security", "WPA3", 0));
    e = kdbxw_entry_add(ssh, NULL, now);
    must(kdbxw_str_set(e, "Title", "Server", 0) || kdbxw_str_set(e, "UserName", "root", 0) ||
         kdbxw_str_set(e, "Private key", "-----BEGIN TEST KEY-----\nabc\n-----END TEST KEY-----\n", 1) || kdbxw_attach(d, e, "id_test", (const uint8_t *)"\0\1\2\377", 4, 1));
    e = kdbxw_entry_add(sub, NULL, now);
    must(kdbxw_str_set(e, "Title", "Passkey", 0) || kdbxw_str_set(e, "KPEX_PASSKEY_USERNAME", "ana", 0) || kdbxw_str_set(e, "Control", "a\x07" "b", 0));
    e = kdbxw_entry_add(net, NULL, now);
    must(kdbxw_str_set(e, "Title", "Thrown away", 0) || kdbxw_recycle(d, e, "Recycle Bin", now));
    must(kdbxw_custom_set(kdbxw_meta(d), "LordOS_Settings", "{\"autolock\":300}") || kdbxw_public_set(d, "LordOS_Slots", (const uint8_t *)"\1slots\0\377", 8));
}

static void edit(XNode *n) {
    for (int i = 0; i < n->nkids; i++) {
        XNode *k = n->kids[i];
        if (!strcmp(k->name, "Group")) edit(k);
        else if (!strcmp(k->name, "Entry")) must(kdbxw_history_push(k, 20) || kdbxw_str_set(k, "Edited", "by LordOS", 0) || kdbxw_time_set(k, "LastModificationTime", time(NULL)));
    }
}

/* ---- dump ---- */

static void quoted(const char *s, size_t n) {
    putchar('"');
    for (size_t i = 0; i < n; i++) { unsigned char c = (unsigned char)s[i]; if (c < 32 || c == '"' || c == '\\') printf("\\%02x", c); else putchar(c); }
    putchar('"');
}

static void dump(const KdbxDoc *d, const XNode *n, const char *path) {
    static const char *const moving[] = { "Times", "LastModificationTime", "Generator", "IconID", "KPXC_RANDOM_SLUG", "_LAST_MODIFIED", NULL };
    char p[4096];
    const char *name = xml_text(xml_child(n, "Name")), *k = xml_text(xml_child(n, "Key"));
    for (int i = 0; moving[i]; i++) if (!strcmp(n->name, moving[i]) || !strcmp(k, moving[i])) return;
    size_t l = strlen(n->name);
    if (l > 7 && !strcmp(n->name + l - 7, "Changed")) return;
    const char *id = !strcmp(n->name, "Entry") && kdbxw_str(n, "Title", NULL) ? kdbxw_str(n, "Title", NULL) : *name ? name : k;
    snprintf(p, sizeof p, "%s/%s%s%s%s", path, n->name, *id ? "[" : "", id, *id ? "]" : "");
    if (!strcmp(n->name, "Value") && xml_attr(n, "Ref")) {
        uint8_t h[32];
        char hex[65];
        const KdbxBin *b = &d->bins[atoi(xml_attr(n, "Ref"))];
        sha256(b->data, b->len, h);
        hex_encode(h, 32, hex);
        printf("%s = %zu bytes, sha256 %.16s\n", p, b->len, hex);
    } else if (!n->nkids && n->tlen) {
        printf("%s%s = ", p, xml_attr(n, "Protected") ? " (protected)" : "");
        quoted(n->text, n->tlen);
        putchar('\n');
    }
    for (int i = 0; i < n->nkids; i++) dump(d, n->kids[i], p);
}

/* ---- as the app does it ---- */

static VEntry *titled(VModel *m, const char *t) {
    for (int i = 0; i < m->n; i++) if (!strcmp(m->e[i]->title, t)) return m->e[i];
    die("no item called", t);
    return NULL;
}

/* what the item's page sends when it is saved (apps/passwords/Detail.jsx): hidden values it hasn't shown are only "keep" */
static void set_item(VModel *m, VEntry *e, const char *field, const char *value) {
    VjB b;
    vb_init(&b);
    vb_open(&b, '{');
    vb_ks(&b, "id", e->id);
    vb_ks(&b, "cat", e->cat);
    vb_ks(&b, "title", e->title);
    vb_ks(&b, "notes", !strcmp(field, "notes") ? value : e->notes ? e->notes : "");
    vb_key(&b, "tags");
    vb_open(&b, '[');
    for (int i = 0; i < e->ntags; i++) { vb_sep(&b); vb_str(&b, e->tags[i]); }
    vb_close(&b, ']');
    vb_key(&b, "f");
    vb_open(&b, '[');
    int hit = !strcmp(field, "notes");
    for (int i = 0; i < e->nf; i++) {
        const VField *f = &e->f[i];
        int mine = !hit && (!strcmp(f->k, field) || (f->l && !strcmp(f->l, field))), hid = !strcmp(f->t, "hidden") || !strcmp(f->t, "totp") || !strcmp(f->t, "pin");
        if (!mine && !f->v[0] && !f->l) continue;
        vb_sep(&b);
        vb_open(&b, '{');
        vb_ks(&b, "k", f->k);
        vb_ks(&b, "t", f->t);
        if (f->l) vb_ks(&b, "l", f->l);
        if (mine) { vb_ks(&b, "v", value); hit = 1; }
        else if (hid && f->v[0]) vb_kb(&b, "keep", 1);
        else vb_ks(&b, "v", f->v);
        vb_close(&b, '}');
    }
    vb_close(&b, ']');
    vb_close(&b, '}');
    if (!hit) die("no such field", field);
    Vj j;
    char err[64] = "";
    if (vj_parse(&j, b.p, strlen(b.p)) || vm_upsert(m, &j, 0, NULL, err, sizeof err)) die("save", err);
    vj_free(&j);
    vb_free(&b);
}

static void app(KdbxDoc *d, int argc, char **a) {
    VModel m;
    if (kmap_load(&m, d)) die("items", "memory");
    const char *what = a[0];
    VEntry *e = strcmp(what, "none") ? titled(&m, argc > 1 ? a[1] : "") : NULL;
    if (!strcmp(what, "set") && argc > 3) set_item(&m, e, a[2], a[3]);
    else if (!strcmp(what, "fav")) e->fav = !e->fav;
    else if (!strcmp(what, "trash")) e->trash = e->modified = time(NULL);
    else if (!strcmp(what, "restore")) { e->trash = 0; e->modified = time(NULL); }
    else if (!strcmp(what, "purge")) vm_remove(&m, e->id);
    else if (e) die("app", "what?");
    if (kmap_store(d, &m, time(NULL))) die("store", "failed");
    vm_free(&m);
}

static void items(const KdbxDoc *d) {
    VModel m;
    if (kmap_load(&m, d)) die("items", "memory");
    for (int i = 0; i < m.n; i++) {
        VjB b;
        vb_init(&b);
        vm_entry_json(&b, m.e[i], 1, 1);
        puts(b.p);
        vb_free(&b);
    }
    vm_free(&m);
}

int main(int argc, char **argv) {
    KdbxDoc d;
    uint8_t comp[32];
    const char *op = argc > 1 ? argv[1] : "";
    if (!strcmp(op, "make") && argc >= 7) {
        key(argv[3], argc > 7 ? argv[7] : NULL, comp);
        make(&d);
        d.cipher = !strcmp(argv[4], "aes") ? KDBX_AES256 : !strcmp(argv[4], "twofish") ? KDBX_TWOFISH : KDBX_CHACHA20;
        d.gzip = !strcmp(argv[5], "gzip");
        d.kdf = !strcmp(argv[6], "aes") ? (KdbxKdf){ KDBX_KDF_AES, 5000, 0, 1 }
              : (KdbxKdf){ !strcmp(argv[6], "argon2d") ? KDBX_KDF_ARGON2D : KDBX_KDF_ARGON2ID, 2, 8192, 2 };
        save(&d, argv[2], comp);
    } else if ((!strcmp(op, "copy") || !strcmp(op, "edit")) && argc >= 5) {
        key(argv[4], argc > 5 ? argv[5] : NULL, comp);
        load(&d, argv[2], comp);
        if (op[0] == 'e') edit(kdbxw_top(&d));
        save(&d, argv[3], comp);
    } else if (!strcmp(op, "dump") && argc >= 4) {
        key(argv[3], argc > 4 ? argv[4] : NULL, comp);
        load(&d, argv[2], comp);
        for (int i = 0; i < d.nouter; i++) {
            char *h = malloc(2 * d.outer[i].len + 1);
            hex_encode(d.outer[i].v, d.outer[i].len, h);
            printf("header %d = %s\n", d.outer[i].id, h);
            free(h);
        }
        printf("cipher %d gzip %d kdf %d minor %d notes %u\n", d.cipher, d.gzip, d.kdf.alg, d.minor, d.notes);
        dump(&d, d.root, "");
    } else if (!strcmp(op, "app") && argc >= 7) {
        key(argv[4], strcmp(argv[5], "-") ? argv[5] : NULL, comp);
        load(&d, argv[2], comp);
        app(&d, argc - 6, argv + 6);
        save(&d, argv[3], comp);
    } else if (!strcmp(op, "items") && argc >= 5) {
        key(argv[3], strcmp(argv[4], "-") ? argv[4] : NULL, comp);
        load(&d, argv[2], comp);
        items(&d);
    } else if (!strcmp(op, "salt") && argc == 3) {
        size_t n;
        uint8_t *f = slurp(argv[2], &n);
        const uint8_t *c = kdbx_challenge(f, n);
        char h[65];
        if (!c) die(argv[2], "no challenge");
        hex_encode(c, 32, h);
        puts(h);
        free(f);
        return 0;
    } else if (!strcmp(op, "again") && argc == 7) {
        size_t n, kn = 0;
        uint8_t *f = slurp(argv[2], &n), *kf = strcmp(argv[5], "-") ? slurp(argv[5], &kn) : NULL, *b, secret[20], ans[20], mix[32], tk[32];
        const uint8_t *c = kdbx_challenge(f, n);
        const char *pw = strcmp(argv[4], "-") ? argv[4] : NULL;
        int has = strcmp(argv[6], "-") != 0, v3 = f[10] == 3;
        char err[64];
        if (!c) die(argv[2], "no challenge");
        if (has) {
            if (hex_decode(argv[6], secret, 20) < 0) die("secret", "40 hexadecimal digits");
            otpsoft_answer(SOFT_HMAC_LT64, secret, c, ans);
            kdbx_answer_part(ans, mix);
        }
        if (kdbx_composite_key(pw, kf, kn, has && !v3 ? ans : NULL, comp, err, sizeof err)) die("key", err);
        if (kdbx_key_fits(f, n, comp, has ? mix : NULL, tk, err, sizeof err)) die(argv[2], err);
        if (kdbxw_open_key(&d, f, n, comp, tk, has && v3 ? mix : NULL, err, sizeof err)) die(argv[2], err);
        edit(kdbxw_top(&d));
        if (kdbxw_write(&d, comp, &b, &n, err, sizeof err)) die("write", err);
        if (kdbxw_verify(&d, b, n, comp, err, sizeof err)) die("verify", err);
        FILE *o = fopen(argv[3], "wb");
        if (!o || fwrite(b, 1, n, o) != n || fclose(o)) die(argv[3], "can't write");
        sm_free(b); free(f); free(kf);
    } else if (!strcmp(op, "totp") && argc == 3) {
        Totp t;
        char c[16];
        if (totp_parse(argv[2], &t)) die("totp", "bad secret");
        totp_format(&t, totp_code(&t, (uint64_t)time(NULL), NULL), c);
        puts(c);
        return 0;
    } else {
        fprintf(stderr, "usage: see tests/kdbxw_tool.c\n");
        return 2;
    }
    kdbxw_free(&d);
    return 0;
}
