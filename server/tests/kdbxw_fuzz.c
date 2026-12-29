/* kdbxw_fuzz.c — fuzzing of the KDBX writer and the reader under it (src/vault/kdbxw.c, kdbx.c, xmlmini.c), with
 * ASan/UBSan. Changing bytes of a file only reaches the HMAC, so most cases are put inside a valid file: the first byte
 * picks what the rest is.
 *   0  a file as it comes
 *   1  the decrypted contents (inner header and XML) of a 4.1 file
 *   2  the XML of a 3.1 file, which is written back as 3.1 and then as 4.1
 *   3  public custom data and KDF items for the header, and then changes to them
 *   4  a series of calls to the tree's setters
 *   5  header fields of a 4.1 file, as id, size and value
 * What must hold: whatever opens and isn't marked KDBXW_CANT_WRITE can be written, and what is written opens again the same.
 *
 * kdbxw-fuzz [seconds [seed]] changes its own seeds and keeps the cases that reach code no other did (gcc's
 * -fsanitize-coverage=trace-pc). A failure leaves the case in build/kdbxw-fuzz.case; kdbxw-fuzz case FILE runs one again. */
#include "vault/kdbxw.c"
#include "kdbxw_v3.h"

#include <signal.h>
#include <time.h>
#include <unistd.h>

#define MAXN 65536
static const uint8_t COMP[32] = { 7 };
#define NEED(c) do { if (!(c)) { fprintf(stderr, "kdbxw-fuzz: line %d: %s\n", __LINE__, #c); abort(); } } while (0)

static unsigned long opened, written;

/* writes, reads back, compares */
static void again(KdbxDoc *d) {
    uint8_t *f;
    size_t n;
    char err[64] = "", where[256];
    KdbxDoc b;
    int r = kdbxw_write(d, COMP, &f, &n, err, sizeof err);
    if (d->notes & KDBXW_CANT_WRITE) { NEED(r); return; }
    if (r && (!strcmp(err, "too-big") || !strcmp(err, "kdf-memory") || !strcmp(err, "bad-kdf"))) return;
    if (r) fprintf(stderr, "write: %s\n", err);
    NEED(!r);
    aes_hw_off = !aes_hw_off;                                /* written one way, read the other */
    r = kdbxw_open(&b, f, n, COMP, err, sizeof err);
    aes_hw_off = !aes_hw_off;
    if (r) fprintf(stderr, "open: %s\n", err);
    NEED(!r);
    r = kdbxw_equal(d, &b, where, sizeof where);
    if (!r) fprintf(stderr, "differs at %s\n", where);
    NEED(r);
    NEED(!(b.notes & (KDBXW_CANT_WRITE | KDBXW_LOST_REF)) && b.major == d->major && !(b.notes & KDBXW_WAS_V3) == (d->major == 4) && b.minor >= (d->minor > 0));
    kdbxw_free(&b);
    sm_free(f);
    written++;
}

static void open_and_again(const uint8_t *f, size_t n) {
    KdbxDoc d;
    char err[64] = "";
    if (kdbxw_open(&d, f, n, COMP, err, sizeof err)) { NEED(*err); NEED(!d.root); return; }
    opened++;
    again(&d);
    if (d.major == 3) { kdbxw_to4(&d); again(&d); }
    kdbxw_free(&d);
}

static void small(KdbxDoc *d) {
    NEED(!kdbxw_new(d, "F", 1798000000));
    d->kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
}

typedef struct { const uint8_t *p; size_t n; } In;
static uint8_t take(In *i) { if (!i->n) return 0; i->n--; return *i->p++; }
/* a short text of the input: any bytes but NUL */
static char *word(In *i, char *buf) {
    static const char *const names[] = { "Title", "Password", "otp", "Notes", "a", "", "\x01", "caf\xc3\xa9" };
    uint8_t l = take(i);
    if (l & 0x80) return strcpy(buf, names[l & 7]);
    size_t n = 0;
    for (l &= 31; l && i->n; l--) { uint8_t c = take(i); if (c) buf[n++] = (char)c; }
    buf[n] = 0;
    return buf;
}

static XNode *pick(const KdbxDoc *d, uint8_t r, const char *kind) {
    XNode *g = kdbxw_top(d), *hit = NULL;
    for (int depth = 0; depth < 8 && g; depth++) {
        XNode *next = NULL;
        for (int k = 0; k < g->nkids; k++) {
            if (named(g->kids[k], kind) && (r & 3) != 3) hit = g->kids[k];
            if (named(g->kids[k], "Group") && (r >> depth & 1)) next = g->kids[k];
        }
        g = next;
    }
    return hit ? hit : named(kdbxw_top(d), kind) ? kdbxw_top(d) : NULL;
}

static void calls(In in) {
    KdbxDoc d;
    char a[64], b[64];
    small(&d);
    uint8_t cw = take(&in);
    d.cipher = cw & 1 ? KDBX_CHACHA20 : cw & 4 ? KDBX_TWOFISH : KDBX_AES256;
    twofish_plain = cw >> 1 & 1;
    aes_hw_off = cw >> 1 & 1;                                /* the processor's AES or the tables */
    d.gzip = take(&in) & 1;
    for (int steps = 0; in.n && steps < 400; steps++) {
        uint8_t op = take(&in), r = take(&in);
        XNode *g = pick(&d, r, "Group"), *e = pick(&d, r, "Entry");
        uint64_t hi = take(&in);
        int64_t t = (int64_t)(hi << (take(&in) & 63));
        switch (op % 18) {
        case 0: kdbxw_group_add(g, word(&in, a), NULL, t); break;
        case 1: case 2: kdbxw_entry_add(g, NULL, t); break;
        case 3: case 4: if (e) kdbxw_str_set(e, word(&in, a), word(&in, b), r & 1); break;
        case 5: if (e) kdbxw_str_del(e, word(&in, a)); break;
        case 6: { const char *tags[2]; tags[0] = word(&in, a); tags[1] = word(&in, b); kdbxw_tags_set(r & 1 && e ? e : g, tags, r & 3 ? 2 : 0); break; }
        case 7: kdbxw_time_set(e ? e : g, r & 1 ? "ExpiryTime" : "LastModificationTime", t); break;
        case 8: kdbxw_custom_set(r & 1 && e ? e : r & 2 ? g : kdbxw_meta(&d), word(&in, a), r & 4 ? NULL : word(&in, b)); break;
        case 9: case 10: if (e) { size_t l = in.n < r ? in.n : r; kdbxw_attach(&d, e, word(&in, a), in.p, in.n < l ? in.n : l, r & 1); } break;
        case 11: if (e) kdbxw_detach(e, word(&in, a)); break;
        case 12: if (e) kdbxw_history_push(e, (int)(r % 6) - 1); break;
        case 13: kdbxw_move(r & 1 && e ? e : g, pick(&d, take(&in), "Group"), t); break;
        case 14: kdbxw_recycle(&d, r & 1 && e ? e : g, word(&in, a), t); break;
        case 15: kdbxw_delete(&d, r & 1 && e ? e : g, t); break;
        case 16: kdbxw_public_set(&d, word(&in, a), r & 1 ? NULL : in.p, in.n < r ? in.n : r); break;
        case 17: kdbxw_child_set(r & 1 && e ? e : g, word(&in, a), word(&in, b)); break;
        }
        if (d.nbins > 64) break;
    }
    if (kdbxw_top(&d)) again(&d);
    kdbxw_free(&d);
}

static void one(const uint8_t *p, size_t n) {
    kdbxw_max_plain = 4u << 20;
    kdbx_max_aes_rounds = 1000;
    kdbx_max_argon_kib = 256;
    kdbx_max_argon_work = 256 * 64;
    kdbx_max_payload = 8u << 20;
    if (!n) return;
    In in = { p + 1, n - 1 };
    Buf plain = { .max = 4u << 20 }, out = { 0 };
    KdbxDoc d;
    switch (p[0] % 6) {
    case 0: {
        KdbxDoc e;
        char err[64];
        if (!kdbxw_open(&e, in.p, in.n, COMP, err, sizeof err)) { again(&e); kdbxw_free(&e); }
        break;
    }
    case 1:
        small(&d);
        d.gzip = 0;
        put(&plain, in.p, in.n);
        if (!plain.p) put8(&plain, 0);
        NEED(!seal(&d, COMP, &plain, &out));
        open_and_again(out.p, out.n);
        kdbxw_free(&d);
        break;
    case 2:
        out.max = 5u << 20;
        NEED(!seal_v3(COMP, in.p, in.n, &out));
        open_and_again(out.p, out.n);
        break;
    case 3: {
        small(&d);
        size_t k = in.n ? take(&in) : 0, len = 0;
        if (k > in.n) k = in.n;
        d.outer = sm_alloc(sizeof(KdbxFld) * 2);
        d.outer[0] = (KdbxFld){ 12, sm_alloc(k + 1), k };
        if (k) memcpy(d.outer[0].v, in.p, k);
        d.nouter = 1;
        kdbxw_public(&d, "LordOS_Slots", &len);
        int r = kdbxw_public_set(&d, "LordOS_Slots", (const uint8_t *)"abc", 3);
        const uint8_t *v = kdbxw_public(&d, "LordOS_Slots", &len);
        NEED(r || (v && len == 3 && !memcmp(v, "abc", 3)));
        again(&d);
        /* the rest: a KDF dictionary, taken apart as when opening */
        KdbxDoc x;
        memset(&x, 0, sizeof x);
        if (!split_kdf(&x, in.p + k, in.n - k)) {
            sm_free(d.kdfx);
            d.kdfx = x.kdfx; d.kdfxlen = x.kdfxlen;
            again(&d);
        } else sm_free(x.kdfx);
        if (!r) { NEED(!kdbxw_public_set(&d, "LordOS_Slots", NULL, 0) && !kdbxw_public(&d, "LordOS_Slots", &len)); again(&d); }
        kdbxw_free(&d);
        break;
    }
    case 4: calls(in); break;
    case 5: {                                               /* ids 12 and up: below, they are the format's own */
        small(&d);
        d.outer = sm_alloc(sizeof(KdbxFld) * 8192);
        while (in.n >= 5 && d.nouter < 8192) {
            uint8_t id = take(&in);
            size_t l = rd32(in.p);
            in.p += 4; in.n -= 4;
            if (l > in.n) l = in.n;
            d.outer[d.nouter] = (KdbxFld){ id < 12 ? 12 : id, sm_alloc(l + 1), l };
            if (l) memcpy(d.outer[d.nouter].v, in.p, l);
            d.nouter++;
            in.p += l; in.n -= l;
        }
        NEED(!plaintext(&d, NULL, NULL, &plain));
        d.gzip = 0;
        plain.max += 64;
        NEED(!seal(&d, COMP, &plain, &out));
        KdbxDoc e;
        char err[64] = "";
        int r = kdbxw_open(&e, out.p, out.n, COMP, err, sizeof err);
        NEED(d.nouter > KDBX_MAX_FIELDS ? r && !strcmp(err, "too-big") : !r);
        if (!r) { NEED(kdbxw_equal(&d, &e, NULL, 0)); again(&e); kdbxw_free(&e); }
        kdbxw_free(&d);
        break;
    }
    }
    sm_free(plain.p);
    sm_free(out.p);
}

#define COVFUZZ_CASE "build/kdbxw-fuzz.case"
#include "covfuzz.h"

/* ---- seeds and the mutator ---- */

typedef struct { uint8_t *p; size_t n; } Case;
#define MAXSEEDS 20000
static Case seeds[MAXSEEDS];
static int nseeds, of[6][MAXSEEDS], nof[6];                 /* of: which are of each kind */
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }

static void seed(uint8_t mode, const void *p, size_t n) {
    if (nseeds == MAXSEEDS || n + 1 > MAXN) return;
    Case c = { malloc(n + 1), n + 1 };
    c.p[0] = mode;
    if (n) memcpy(c.p + 1, p, n);
    of[mode][nof[mode]++] = nseeds;
    seeds[nseeds++] = c;
}

static void make_seeds(void) {
    static const char *const files[] = { "kx3-aeskdf.kdbx", "kx4-aes-argon2d.kdbx", "kx4-chacha-aeskdf.kdbx", NULL };
    static const char v3[] = "<?xml version=\"1.0\"?><KeePassFile><Meta><Generator>x</Generator><DatabaseNameChanged>2024-03-05T10:20:30Z</DatabaseNameChanged>"
        "<Binaries><Binary ID=\"0\" Compressed=\"True\">H4sIAAAAAAAAA8tIzcnJBwCGphA2BQAAAA==</Binary><Binary ID=\"7\">aGk=</Binary><Binary ID=\"3\" Protected=\"True\">AAAA</Binary></Binaries></Meta>"
        "<Root><Group><UUID>K5tRDT3gTLGAMDXlFiaKVg==</UUID><Name>g</Name><Entry><Times><CreationTime>2024-03-05T10:20:30Z</CreationTime></Times>"
        "<String><Key>Password</Key><Value Protected=\"True\">AAEC</Value></String><Binary><Key>a</Key><Value Ref=\"7\"/></Binary>"
        "<Binary><Key>b</Key><Value Ref=\"9\"/></Binary><Binary><Key>c</Key><Value Compressed=\"True\">H4sIAAAAAAAAA8tIzcnJBwCGphA2BQAAAA==</Value></Binary>"
        "<Binary><Key>d</Key><Value Protected=\"True\">AAEC</Value></Binary></Entry></Group><DeletedObjects/></Root></KeePassFile>";
    static const char odd[] = "\1\4\0\0\0\3\0\0\0\2\4\0\0\0abcd\3\3\0\0\0\1hi\x9\1\0\0\0z\0\0\0\0\0<KeePassFile><!-- c --><Meta a='1' b=\"&#65;&amp;\"><CustomData><Item><Key>k</Key><Value>v"
        "</Value></Item></CustomData></Meta><Root><Group><Name><![CDATA[<x>]]></Name><Entry><String><Key>k</Key><Value>\x01</Value></String><String><Key>p</Key>"
        "<Value Protected='1'>qqqq</Value></String><Binary><Key>f</Key><Value Ref='0'/></Binary><History><Entry/></History><X:y-z>text<b/>more</X:y-z></Entry></Group></Root></KeePassFile>";
    static const char dicts[] = "\x20\0\1\x42\3\0\0\0abc\2\0\0\0hi\x04\1\0\0\0x\4\0\0\0\1\2\3\4\0" "\0\1\x42\5\0\0\0$UUID\0\0\0\0\x42\1\0\0\0A\3\0\0\0xyz\x05\1\0\0\0I\x8\0\0\0\1\0\0\0\0\0\0\0\0";
    for (int i = 0; files[i]; i++) {
        char p[128];
        snprintf(p, sizeof p, "tests/import/%s", files[i]);
        FILE *f = fopen(p, "rb");
        static uint8_t b[MAXN];
        size_t n = f ? fread(b, 1, sizeof b, f) : 0;
        if (f) fclose(f);
        seed(0, b, n);
        /* the same contents, to be put inside a file of ours */
        KdbxDoc d;
        Buf pl = { 0 };
        uint8_t comp[32];
        char err[64];
        kdbx_composite("lordos-prueba", NULL, 0, comp, err, sizeof err);
        if (n && !kdbxw_open(&d, b, n, comp, err, sizeof err)) {
            if (!plaintext(&d, NULL, NULL, &pl)) seed(1, pl.p, pl.n);
            sm_free(pl.p);
            kdbxw_free(&d);
        }
    }
    seed(1, odd, sizeof odd - 1);
    seed(2, v3, sizeof v3 - 1);
    /* 3.1: what LordOS notes in entries, where it goes there and where 4.x has it, versions with the same date, odd dates */
    static const char notes[] = "<KeePassFile><Meta><SettingsChanged>0001-01-01T00:00:00Z</SettingsChanged><CustomData><Item><Key>LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:now:0:LordOS_Item</Key><Value>a</Value></Item>"
        "<Item><Key>LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:1709078400:1:LordOS_Item</Key><Value>b</Value></Item><Item><Key>LordOS_In:AAAAAAAAAAAAAAAAAAAAAg==:now:0:PreviousParentGroup</Key><Value>AAAAAAAAAAAAAAAAAAAAAQ==</Value></Item>"
        "<Item><Key>P</Key><Value>v</Value></Item></CustomData></Meta><Root><Group><UUID>AAAAAAAAAAAAAAAAAAAAAQ==</UUID><CustomData><Item><Key>LordOS_Category</Key><Value>c</Value></Item></CustomData><Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID>"
        "<CustomData><Item><Key>LordOS_X</Key><Value/></Item><Item><Key>Q</Key><Value>q</Value></Item></CustomData><CustomData/><Tags>t</Tags><Times><LastModificationTime>1970-01-01T00:00:00Z</LastModificationTime><ExpiryTime>2023-02-31T00:00:00Z</ExpiryTime>"
        "<CreationTime>AAAAAAAAAAA=</CreationTime></Times><History><Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID><Times><LastModificationTime>2024-02-28T00:00:00Z</LastModificationTime></Times></Entry><Entry><UUID>AAAAAAAAAAAAAAAAAAAAAg==</UUID>"
        "<Times><LastModificationTime>2024-02-28T00:00:00Z</LastModificationTime></Times><CustomData><Item><Key>LordOS_Item</Key><Value>c</Value></Item></CustomData></Entry></History></Entry></Group></Root></KeePassFile>";
    seed(2, notes, sizeof notes - 1);
    /* notes that lie (kdbxw_test.c, test_v3_lies): entries inside them, which others name; one inside what it names; two for one; and
     * entries beside Root */
#define N(u, name, more) "<Item><Key>LordOS_In:AAAAAAAAAAAAAAAAAAAAA" u "==:now:0:" name "</Key><Value>v</Value>" more "</Item>"
#define E(u, more) "<Entry><UUID>AAAAAAAAAAAAAAAAAAAAA" u "==</UUID>" more "</Entry>"
    static const char lies[] = "<KeePassFile><Meta><CustomData>" N("g", "LordOS_Item", E("w", "") E("w", "")) N("w", "LordOS_Item", "") N("w", "PreviousParentGroup", "") N("g", "LordOS_Item", "") N("g", "LordOS_Item", "")
        N("w", "LordOS_X", E("g", "<CustomData>" N("w", "LordOS_X", "") "</CustomData>")) "</CustomData><CustomData>" N("A", "LordOS_Category", "<Group><UUID>AAAAAAAAAAAAAAAAAAAAAA==</UUID></Group>") "</CustomData></Meta><Root><Group><UUID>AAAAAAAAAAAAAAAAAAAAAQ==</UUID>"
        E("g", "<CustomData><Item><Key>LordOS_Item</Key><Value>v</Value></Item></CustomData><History>" E("g", "") "</History>") "</Group></Root><Other>" E("g", "<CustomData><Item><Key>LordOS_Item</Key><Value>v</Value></Item></CustomData>") "</Other></KeePassFile>";
#undef N
#undef E
    seed(2, lies, sizeof lies - 1);
    seed(3, dicts, sizeof dicts - 1);
    /* contents that no entry uses: in Meta, and in the inner header, two of them the same */
    static const char alone3[] = "<KeePassFile><Meta><Binaries><Binary ID='7'>bG9vc2U=</Binary><Binary ID='1'>aGk=</Binary><Binary ID='4' Protected='True'></Binary></Binaries></Meta>"
        "<Root><Group><Entry><Binary><Key>f</Key><Value Ref='1'/></Binary></Entry></Group></Root></KeePassFile>";
    static const char alone4[] = "\1\4\0\0\0\3\0\0\0\2\4\0\0\0abcd\3\3\0\0\0\1hi\3\2\0\0\0\0z\3\2\0\0\0\0z\3\1\0\0\0\1\0\0\0\0\0<KeePassFile><Meta/><Root><Group><Entry><Binary><Key>f</Key><Value Ref='1'/></Binary></Entry></Group></Root></KeePassFile>";
    seed(2, alone3, sizeof alone3 - 1);
    seed(1, alone4, sizeof alone4 - 1);
    /* many attachments, each a small gzip of a lot; and one that says less than it holds */
    Buf z = { .max = MAXN };
    uint8_t *zero = sm_alloc(1u << 20);
    size_t zn = 0;
    uint8_t *gz = gz_pack(zero, 1u << 20, 1u << 20, &zn);
    char *b64 = b64_encode(gz, zn), t[64];
    puts0(&z, "<KeePassFile><Meta><Binaries>");
    for (int i = 0; i < 12; i++) { snprintf(t, sizeof t, "<Binary ID='%d' Compressed='True'>", i); puts0(&z, t); puts0(&z, b64); puts0(&z, "</Binary>"); }
    puts0(&z, "</Binaries></Meta><Root><Group><Entry>");
    for (int i = 0; i < 12; i++) { snprintf(t, sizeof t, "<Binary><Key>a</Key><Value Ref='%d'/></Binary>", i % 13); puts0(&z, t); }
    puts0(&z, "</Entry></Group></Root></KeePassFile>");
    seed(2, z.p, z.n);
    z.n = 0;
    gz[zn - 2] = 0;
    sm_free(b64);
    b64 = b64_encode(gz, zn);
    puts0(&z, "<KeePassFile><Meta/><Root><Group><Entry><Binary><Key>a</Key><Value Compressed='True'>");
    puts0(&z, b64);
    puts0(&z, "</Value></Binary></Entry></Group></Root></KeePassFile>");
    seed(2, z.p, z.n);
    sm_free(b64); sm_free(gz); sm_free(zero);
    /* a flood of header fields: inside (kind 1) and outside (kind 5) */
    for (int many = 0; many < 2; many++) {
        z.n = 0;
        for (int i = 0; i < (many ? 1100 : 1000); i++) put_field(&z, 9, "x", 1);
        seed(5, z.p, z.n);
        put_field(&z, 0, NULL, 0);
        puts0(&z, "<KeePassFile><Root><Group/></Root></KeePassFile>");
        seed(1, z.p, z.n);
    }
    sm_free(z.p);
    uint8_t c[600];
    for (int k = 0; k < 40; k++) {
        for (size_t i = 0; i < sizeof c; i++) c[i] = (uint8_t)rnd();
        seed(4, c, sizeof c);
    }
}

/* pieces that open doors in this format */
static const char *const dict[] = { "<Entry>", "</Entry>", "<Group>", "</Group>", "<String><Key>k</Key><Value>v</Value></String>", " Protected=\"True\"", " Ref=\"0\"",
    " Ref=\"1\"", " Ref=\"-1\"", " Ref=\"99999999999\"", " Compressed=\"True\"", " ID=\"0\"", "<Binary><Key>a</Key><Value Ref=\"0\"/></Binary>", "<History><Entry/></History>",
    "&#xD;", "&#1;", "&#0;", "&#x10FFFF;", "&lt;", "<![CDATA[", "]]>", "<!--", "-->", "<?x?>", "\xc3\xb1", "\xed\xa0\x80", "\x01", "<CustomData><Item><Key/><Value/></Item></CustomData>",
    "<CreationTime>2024-01-01T00:00:00Z</CreationTime>", "\0\0\0\0", "\xff\xff\xff\xff", "\xff\xff\xff\x7f", NULL };
#define NDICT 32

/* the element that starts at at, up to its first closing tag; 0 if there is none */
static size_t element(const uint8_t *b, size_t n, size_t at) {
    char end[40];
    size_t l = 0;
    if (at >= n || b[at] != '<') return 0;
    end[l++] = '<';
    end[l++] = '/';
    for (size_t i = at + 1; i < n && l < sizeof end - 1 && ((b[i] | 32) >= 'a' && (b[i] | 32) <= 'z'); i++) end[l++] = (char)b[i];
    end[l++] = '>';
    if (l < 4) return 0;
    const uint8_t *e = memmem(b + at, n - at, end, l);
    return e ? (size_t)(e - b) + l - at : 0;
}

static size_t mutate(uint8_t *b, size_t n) {
    int k = 1 + (int)(rnd() % 3);
    while (k--) {
        size_t at = n > 1 ? 1 + rnd() % (n - 1) : 1;
        if (at > n) at = n;
        if ((b[0] == 1 || b[0] == 2) && rnd() % 4) {        /* in XML, mostly between tags */
            const uint8_t *gt = at < n ? memchr(b + at, '>', n - at) : NULL;
            if (gt) at = (size_t)(gt - b) + 1;
        }
        size_t whole = element(b, n, at);
        switch (rnd() % 8) {
        case 0: case 1: if (at < n) b[at] ^= (uint8_t)(1u << (rnd() & 7)); break;
        case 2: if (at < n) b[at] = (uint8_t)rnd(); break;
        case 3: { size_t l = whole ? whole : rnd() % 64; if (at + l <= n) { memmove(b + at, b + at + l, n - at - l); n -= l; } break; }
        case 4: case 5: {
            uint32_t w = rnd() % NDICT;
            size_t l = w >= 29 ? 4 : strlen(dict[w]);
            if (n + l <= MAXN) { memmove(b + at + l, b + at, n - at); memcpy(b + at, dict[w], l); n += l; }
            break;
        }
        case 6: {                                           /* a piece of the same case again */
            size_t from = whole ? at : 1 + rnd() % n, l = whole && whole < 2048 ? whole : rnd() % 256;
            static uint8_t t[2048];
            if (from >= n) break;
            if (l > n - from) l = n - from;
            if (n + l > MAXN) break;
            memcpy(t, b + from, l);
            memmove(b + at + l, b + at, n - at);
            memcpy(b + at, t, l);
            n += l;
            break;
        }
        case 7: {                                           /* the tail of another of the same kind */
            const Case *o = &seeds[of[b[0]][rnd() % (uint32_t)nof[b[0]]]];
            size_t from = 1 + rnd() % o->n, l = o->n > from ? o->n - from : 0;
            if (at + l <= MAXN) { memcpy(b + at, o->p + from, l); n = at + l; }
            break;
        }
        }
    }
    return n;
}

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
    rs = argc > 2 ? strtoull(argv[2], NULL, 0) * 0x9e3779b97f4a7c15ull | 1 : 88172645463325252ull;
    make_seeds();
    signal(SIGABRT, on_abort);
    __sanitizer_set_death_callback(on_death);
    int secs = argc > 1 ? atoi(argv[1]) : 5, first = nseeds;
    unsigned long runs = 0, places = 0;
    for (int i = 0; i < nseeds; i++) { memcpy(cur, seeds[i].p, curn = seeds[i].n); runs_new(cur, curn); }
    for (time_t end = time(NULL) + secs; time(NULL) < end;) for (int k = 0; k < 64; k++, runs++) {
        static const uint8_t share[16] = { 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 4, 4, 5 };
        int m = share[rnd() & 15];
        const Case *c = &seeds[of[m][rnd() % (uint32_t)nof[m]]];
        memcpy(cur, c->p, c->n);
        curn = mutate(cur, c->n);
        if (runs_new(cur, curn)) seed(cur[0], cur + 1, curn - 1);
    }
    for (size_t i = 0; i < sizeof seen; i++) places += seen[i] != 0;
    printf("kdbxw-fuzz: %lu cases in %d s, %d kept for reaching new code (%lu places); %lu opened, %lu written and read back the same\n",
           runs, secs, nseeds - first, places, opened, written);
    for (int i = 0; i < nseeds; i++) free(seeds[i].p);
    return 0;
}
