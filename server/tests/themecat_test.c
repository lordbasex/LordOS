/* themecat_test.c — the desktop styles catalog checked in C (ui/themecat.c), lord-fetch's FQ_THEMES address checks
 * (fetch/themesget.c) and lord-server's side (fetch/tcsvc.c) with a stand-in for lord-fetch: the signature, every
 * format refusal, the rollback guard (sequence), expiry, the revoked list, the cleaned copy for JavaScript (no URL),
 * the cache read back and checked again, the screenshot and zip downloads and their refusals (size, SHA-256, a
 * redirect elsewhere, revoked, official, newer), and a fuzz of the JSON parser on mutated catalogs. No network.
 *   build/themecat-test [tests/data/themes-catalog.json]   (from server/; a frozen fixture, so the published catalog can
 *   change; that one is checked too, with the real release key) */
#include "../src/ui/themecat.h"
#include "../src/fetch/tcsvc.h"
#include "../src/fetch/themesget.h"
#include "../src/fetch/fetchproto.h"
#include "../src/pkg/crypto.h"
#include "../src/doc/wire.h"
#include "../src/sec/json.h"
#include "../src/sec/netconn.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* never reached: the stand-in answers every fetch, so none gets as far as a socket */
int netconn_socket(NcComponent comp, int fam, int type, const struct sockaddr *to, socklen_t tolen) {
    (void)comp; (void)fam; (void)type; (void)to; (void)tolen;
    abort();
}

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t seed[32], pub[32], other_seed[32], other_pub[32];

static char *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)l + 1);
    if (fread(b, 1, (size_t)l, f) != (size_t)l) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[l] = 0;
    *n = (size_t)l;
    return b;
}

/* text with the first `from` replaced by `to` (a new string), or NULL when from isn't there */
static char *repl(const char *text, const char *from, const char *to) {
    const char *p = strstr(text, from);
    if (!p) return NULL;
    size_t a = (size_t)(p - text), fl = strlen(from), tl = strlen(to), n = strlen(text);
    char *o = malloc(n - fl + tl + 1);
    memcpy(o, text, a);
    memcpy(o + a, to, tl);
    memcpy(o + a + tl, p + fl, n - a - fl + 1);
    return o;
}

static void b64(const uint8_t *in, size_t n, char *out) {
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = A[v >> 18 & 63];
        out[o++] = A[v >> 12 & 63];
        out[o++] = i + 1 < n ? A[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? A[v & 63] : '=';
    }
    out[o] = 0;
}

static void sign(const char *text, const uint8_t *s, char out[100]) {
    uint8_t sig[64];
    ed25519_sign(s, (const uint8_t *)text, strlen(text), sig);
    b64(sig, 64, out);
    strcat(out, "\n");
}

static int parses(const char *text) {
    static TcCatalog c;
    char why[160];
    return !tc_parse(text, strlen(text), &c, why, sizeof why);
}

/* the mutation must exist in the fixture, and the result must be refused */
static void refused(const char *base, const char *from, const char *to, const char *what) {
    char *m = repl(base, from, to);
    CHECK(m, "%s: the fixture has no \"%.60s\"", what, from);
    if (!m) return;
    static TcCatalog c;
    char why[160] = "";
    int r = tc_parse(m, strlen(m), &c, why, sizeof why);
    CHECK(r == -1, "%s: accepted", what);
    if (r == -1 && getenv("VERBOSE")) printf("  refused %s: %s\n", what, why);
    free(m);
}

static void test_signature(const char *cat) {
    char sig[100];
    sign(cat, seed, sig);
    size_t n = strlen(cat);
    CHECK(!tc_sig_verify((const uint8_t *)cat, n, sig, strlen(sig), pub), "a good signature");
    CHECK(!tc_sig_verify((const uint8_t *)cat, n, sig, strlen(sig) - 1, pub), "without the newline");
    CHECK(tc_sig_verify((const uint8_t *)cat, n, sig, strlen(sig), other_pub), "another key refused");
    char *alt = strdup(cat);
    alt[n / 2] ^= 1;
    CHECK(tc_sig_verify((const uint8_t *)alt, n, sig, strlen(sig), pub), "one bit changed refused");
    free(alt);
    CHECK(tc_sig_verify((const uint8_t *)cat, n - 1, sig, strlen(sig), pub), "a byte less refused");
    char bad[100];
    memcpy(bad, sig, sizeof bad);
    bad[10] = bad[10] == 'A' ? 'B' : 'A';
    CHECK(tc_sig_verify((const uint8_t *)cat, n, bad, strlen(bad), pub), "a signature changed refused");
    CHECK(tc_sig_verify((const uint8_t *)cat, n, "", 0, pub), "empty refused");
    CHECK(tc_sig_verify((const uint8_t *)cat, n, "!!!!", 4, pub), "not base64 refused");
    memcpy(bad, sig, sizeof bad);
    bad[85] = 'B';                     /* padding bits not zero */
    CHECK(tc_sig_verify((const uint8_t *)cat, n, bad, 88, pub), "non-zero padding refused");
    char big[200];
    memset(big, 'A', sizeof big);
    CHECK(tc_sig_verify((const uint8_t *)cat, n, big, sizeof big, pub), "an oversized signature refused");
    /* a SHA256SUMS signed with the same key is not a catalog: the signature passes, the kind doesn't */
    const char *sums = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  lordos.iso\n";
    sign(sums, seed, sig);
    CHECK(!tc_sig_verify((const uint8_t *)sums, strlen(sums), sig, strlen(sig), pub) && !parses(sums), "a signed SHA256SUMS isn't a catalog");
}

/* forward compatibility (0.8.9.6.3): a field (or a language) this LordOS doesn't know, in any object of the catalog, is
 * ignored, so a catalog with a newer additive field (as `gallery` was) still verifies on an older LordOS; it is never
 * handed to JavaScript; the known fields stay checked as strictly; "format" is the hard break */
static void test_forward(const char *cat) {
    static const struct { const char *from, *to, *what, *marker; } cases[] = {
        { "\"format\": 1,", "\"format\": 1, \"tracking\": \"FWDX\",", "an unknown top field", "FWDX" },
        { "\"format\": 1,", "\"format\": 1, \"mirrors\": [ { \"url\": \"https://FWDX.example/\" } ],", "an unknown top field holding an object", "FWDX" },
        { "\"id\": \"default\",", "\"id\": \"default\", \"install\": \"FWDX hook\",", "an unknown style field", "FWDX" },
        { "\"id\": \"default\",", "\"id\": \"default\", \"badge\": { \"url\": \"https://FWDX.example/b.png\", \"n\": [1, 2] },", "an unknown style field holding an object", "FWDX" },
        { "\"id\": \"familiar\",", "\"id\": \"familiar\", \"icon\": \"FWDX\",", "an unknown category field", "FWDX" },
        { "\"en\": \"Familiar\",", "\"en\": \"Familiar\", \"xx\": \"FWDX\",", "a language this LordOS doesn't know", "FWDX" },
        { "\"Snap windows to the edges of the screen\"\n        ],", "\"Snap windows to the edges of the screen\"\n        ], \"xx\": [ \"FWDX\" ],",
          "points in a language this LordOS doesn't know (any count)", "FWDX" },
        { "\"size\": 1106278,", "\"size\": 1106278, \"width\": \"FWDX\",", "an unknown field in a screenshot", "FWDX" },
        { "\"dark\": {\n          \"url\": \"https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe",
          "\"dusk\": { \"url\": \"https://FWDX.example/\" }, \"dark\": {\n          \"url\": \"https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe",
          "a screenshot mode this LordOS doesn't know", "FWDX" },
        { "\"size\": 86037,", "\"size\": 86037, \"mirror\": \"https://FWDX.example/z.zip\",", "an unknown field in a zip", "FWDX" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char *m = repl(cat, cases[i].from, cases[i].to);
        CHECK(m, "%s: the fixture has no \"%.60s\"", cases[i].what, cases[i].from);
        if (!m) continue;
        static TcCatalog fc;
        char w[160] = "";
        int r = tc_parse(m, strlen(m), &fc, w, sizeof w);
        CHECK(r == 0 && fc.nthemes == 6 && fc.ncats == 5, "%s: ignored (%s)", cases[i].what, w);
        if (!r) {
            char *clean = tc_clean_json(m, strlen(m), &fc, tc_time("2026-12-01T00:00:00Z"), "0.8.9.6.3");
            JDoc d;
            CHECK(clean && !strstr(clean, cases[i].marker), "%s: not handed to JavaScript", cases[i].what);
            CHECK(clean && !json_parse(clean, strlen(clean), &d, NULL, 0), "%s: the cleaned copy is JSON", cases[i].what);
            if (clean) json_free(&d);
            CHECK(clean && strstr(clean, "\"name\":\"Flow\"") && strstr(clean, "\"en\":\"Familiar\""), "%s: the known fields still there", cases[i].what);
            free(clean);
        }
        free(m);
    }
    /* the known fields beside an unknown one are still checked as strictly */
    {
        char *m = repl(cat, "\"id\": \"default\",", "\"id\": \"default\", \"future\": 1,");
        char *m2 = m ? repl(m, "\"name\": \"Flow\"", "\"name\": \"Flo\\u202ew\"") : NULL;
        CHECK(m2 && !parses(m2), "an unknown field doesn't relax the known ones");
        free(m);
        free(m2);
        m = repl(cat, "\"en\": \"Familiar\",", "\"xx\": \"Familiar\",");
        CHECK(m && !parses(m), "a language it doesn't know never stands in for en");
        free(m);
    }
    /* a key twice is still refused by the reader (sec/json.c), so no second, unchecked value can be handed on */
    refused(cat, "\"name\": \"Flow\",", "\"name\": \"Flow\", \"name\": \"Flo\\u202ew\",", "a style field twice");
    refused(cat, "\"format\": 1,", "\"format\": 1, \"format\": 2,", "format twice");
    /* the hard break: another format is refused whole, with or without new fields */
    refused(cat, "\"format\": 1", "\"format\": 2", "format 2 (an incompatible change)");
    refused(cat, "\"format\": 1,", "\"format\": 2, \"newThing\": true,", "format 2 with a new field");
    refused(cat, "\"format\": 1", "\"format\": 1.5", "a fractional format");
    /* every limit still holds for what is ignored: the size of the whole catalog, the parser's depth */
    {
        size_t n = strlen(cat), pad = TC_CATALOG_MAX;
        char *big = malloc(n + pad + 64);
        char *at = strstr(cat, "\"format\": 1,");
        size_t head = (size_t)(at - cat) + strlen("\"format\": 1,");
        memcpy(big, cat, head);
        size_t o = head;
        o += (size_t)sprintf(big + o, " \"pad\": \"");
        memset(big + o, 'a', pad);
        o += pad;
        o += (size_t)sprintf(big + o, "\",");
        memcpy(big + o, cat + head, n - head + 1);
        static TcCatalog bc;
        char w[160];
        CHECK(tc_parse(big, strlen(big), &bc, w, sizeof w) == -1, "an unknown field that takes the catalog over 256 KB refused");
        free(big);
        char deep[600] = "\"format\": 1, \"deep\": ";
        for (int k = 0; k < 40; k++) strcat(deep, "[");
        for (int k = 0; k < 40; k++) strcat(deep, "]");
        strcat(deep, ",");
        char *m = repl(cat, "\"format\": 1,", deep);
        CHECK(m && !parses(m), "an unknown field nested too deeply refused");
        free(m);
    }
}

static void test_format(const char *cat) {
    static TcCatalog c;
    char why[160] = "";
    int r = tc_parse(cat, strlen(cat), &c, why, sizeof why);
    CHECK(!r, "the fixture parses (%s)", why);
    CHECK(c.nthemes == 6 && c.ncats == 5 && c.sequence == 1, "6 styles, 5 categories, sequence 1 (%d %d %u)", c.nthemes, c.ncats, c.sequence);
    const TcTheme *cel = tc_find(&c, "celeste"), *flow = tc_find(&c, "default");
    CHECK(cel && !cel->official && cel->zip.have && cel->zip.size == 86037, "celeste: community, its zip");
    CHECK(flow && flow->official && !flow->zip.have && flow->shot[0].have && !flow->shot[1].have, "flow: official, a dark shot");
    CHECK(c.expires > c.updated && c.updated == tc_time("2026-11-28T16:41:59Z"), "the times");

    refused(cat, "\"kind\": \"lordos-themes-catalog\"", "\"kind\": \"lordos-system-code\"", "another kind");
    refused(cat, "\"format\": 1", "\"format\": 2", "another format");
    refused(cat, "\"sequence\": 1", "\"sequence\": 0", "sequence 0");
    refused(cat, "\"sequence\": 1", "\"sequence\": 1.5", "a fractional sequence");
    refused(cat, "\"sequence\": 1", "\"sequence\": 4294967296", "a sequence over 32 bits");
    refused(cat, "\"sequence\": 1", "\"sequence\": \"1\"", "a sequence as text");
    refused(cat, "\"format\": 1", "\"format\": 0", "format 0");
    refused(cat, "\"format\": 1", "\"format\": \"1\"", "a format as text");
    refused(cat, "\"format\": 1,", "", "no format");
    test_forward(cat);
    refused(cat, "\"id\": \"default\"", "\"id\": \"Default\"", "an uppercase id");
    refused(cat, "\"id\": \"default\"", "\"id\": \"../x\"", "a path as id");
    refused(cat, "\"id\": \"classic\"", "\"id\": \"default\"", "an id twice");
    refused(cat, "\"official\": true", "\"official\": 1", "official not a boolean");
    refused(cat, "\"name\": \"Flow\"", "\"name\": \"Flo\\u202ew\"", "a bidi override in a name");
    refused(cat, "\"name\": \"Flow\"", "\"name\": \"Fl\\u0085ow\"", "a C1 control in a name");
    refused(cat, "\"name\": \"Flow\"", "\"name\": \"\"", "an empty name");
    refused(cat, "\"name\": \"Flow\"", "\"name\": \"FlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowFlowX\"", "a name over 80");
    refused(cat, "\"license\": \"MIT\"", "\"license\": \"MIT; rm -rf\"", "a license that isn't SPDX");
    refused(cat, "\"minLordOS\": \"0.8.9.6.2\"", "\"minLordOS\": \"latest\"", "a bad minLordOS");
    refused(cat, "\"version\": \"0.8.9.6.2\"", "\"version\": \"0.8 beta\"", "a bad version");
    refused(cat, "\"familiar\"\n      ],\n      \"description\"", "\"hentai\"\n      ],\n      \"description\"", "an unknown category");
    refused(cat, "\"wallpaper\": \"lumo-celestial\"", "\"wallpaper\": \"../../etc\"", "a bad wallpaper id");
    refused(cat, "\"menubar\",", "\"menubar\", \"menubar\",", "a sketch part twice");
    refused(cat, "\"menubar\",", "\"rootkit\",", "an unknown sketch part");
    refused(cat, "\"en\": \"Familiar\",", "\"xx\": \"Familiar\",", "a category without en (its text under a language this LordOS doesn't know)");
    refused(cat, "\"es\": \"Conocidos\",", "", "a category without es");
    refused(cat, "\"Snap windows to the edges of the screen\"", "\"Snap windows to the edges of the screen\", \"One more\"", "points not the same count");
    /* addresses */
    refused(cat, "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png",
            "https://example.org/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png", "a screenshot elsewhere");
    refused(cat, "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png",
            "https://raw.githubusercontent.com/lordbasex/LordOS-themes-community/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png", "an official screenshot from the community repository");
    refused(cat, "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png",
            "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/main/flow/screenshots/dark.png", "a screenshot not pinned to a commit");
    refused(cat, "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png",
            "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/light.png", "the light picture as the dark one");
    refused(cat, "\"size\": 1106278", "\"size\": 99999999", "a screenshot over 4 MB");
    refused(cat, "\"sha256\": \"0b8f2efd", "\"sha256\": \"0B8F2EFD", "an uppercase hash");
    refused(cat, "https://github.com/lordbasex/LordOS-themes-official/tree/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow",
            "https://github.com/lordbasex/LordOS-themes-community/tree/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow", "an official repo in the community repository");
    refused(cat, "https://github.com/lordbasex/LordOS-themes-official/tree/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow",
            "https://github.com/lordbasex/LordOS-themes-official/tree/26fe2/../../evil", "a repo with ..");
    refused(cat, "\"repo\": \"https://github.com/lordbasex/LordOS-themes-official/tree/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow\"",
            "\"repo\": \"https://github.com/lordbasex/LordOS-themes-official/tree/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow\", \"zip\": { \"url\": \"https://github.com/lordbasex/LordOS-themes-community/releases/download/default-0.8.9.6.2/default-0.8.9.6.2.zip\", \"size\": 100, \"sha256\": \"5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1\" }",
            "an official style with a zip");
    refused(cat, "https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip",
            "https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/meridian-1.0.0.zip", "a zip named for another style");
    refused(cat, "https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip",
            "https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-9.0.0/celeste-9.0.0.zip", "a zip of another version");
    refused(cat, "https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip",
            "https://evil.example/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip", "a zip elsewhere");
    refused(cat, "\"size\": 86037", "\"size\": 99999999", "a zip over 32 MB");
    refused(cat, "\"size\": 86037", "\"size\": 3", "a zip under 22 bytes");
    {
        /* a community style without its zip */
        char *m = repl(cat, "\"zip\": {\n        \"url\": \"https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip\",\n        \"size\": 86037,\n        \"sha256\": \"5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1\"\n      }",
                       "\"license\": \"MIT\"");
        CHECK(m && !parses(m), "a community style without a zip refused (or the fixture changed: %d)", !!m);
        free(m);
    }
    /* (0.8.9.6.3) the gallery, an additive field: accepted and left out of the cleaned copy; its pictures in order, in
     * the style's own repository, pinned, at most TC_GALLERY_MAX per mode */
    {
#define G_REPO "\"repo\": \"https://github.com/lordbasex/LordOS-themes-official/tree/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow\""
#define G_BASE "https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/"
#define G_PIC(f) "{ \"url\": \"" G_BASE f "\", \"size\": 1234, \"sha256\": \"0b8f2efd00000000000000000000000000000000000000000000000000000000\" }"
        static const struct { const char *gallery; int ok; const char *what; } cases[] = {
            { "{ \"dark\": [ " G_PIC("dark-1.png") ", " G_PIC("dark-2.png") " ], \"light\": [ " G_PIC("light-1.jpg") " ] }", 1, "a gallery of three" },
            { "{ \"dark\": [] }", 1, "an empty gallery" },
            { "{ \"dark\": [ " G_PIC("dark-2.png") " ] }", 0, "a gallery not counting from 1" },
            { "{ \"dark\": [ " G_PIC("light-1.png") " ] }", 0, "a light picture in the dark list" },
            { "{ \"dark\": [ " G_PIC("dark.png") " ] }", 0, "the cover in the gallery" },
            { "{ \"dark\": [ " G_PIC("dark-1.gif") " ] }", 0, "a gallery picture that isn't png or jpg" },
            { "{ \"dusk\": [ " G_PIC("dusk-1.png") " ] }", 1, "a mode this LordOS doesn't know (ignored)" },
            { "{ \"dark\": " G_PIC("dark-1.png") " }", 0, "a picture instead of a list" },
            { "[]", 0, "a gallery that isn't an object" },
            { "{ \"dark\": [ { \"url\": \"https://raw.githubusercontent.com/lordbasex/LordOS-themes-official/main/flow/screenshots/dark-1.png\", \"size\": 1, \"sha256\": \"0b8f2efd00000000000000000000000000000000000000000000000000000000\" } ] }", 0, "a gallery picture not pinned" },
            { "{ \"dark\": [ { \"url\": \"https://raw.githubusercontent.com/lordbasex/LordOS-themes-community/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark-1.png\", \"size\": 1, \"sha256\": \"0b8f2efd00000000000000000000000000000000000000000000000000000000\" } ] }", 0, "an official gallery picture from the community repository" },
            { "{ \"dark\": [ { \"url\": \"" G_BASE "dark-1.png\", \"size\": 99999999, \"sha256\": \"0b8f2efd00000000000000000000000000000000000000000000000000000000\" } ] }", 0, "a gallery picture over 4 MB" },
            { "{ \"dark\": [ " G_PIC("dark-1.png") ", " G_PIC("dark-2.png") ", " G_PIC("dark-3.png") ", " G_PIC("dark-4.png") ", " G_PIC("dark-5.png") ", "
              G_PIC("dark-6.png") ", " G_PIC("dark-7.png") ", " G_PIC("dark-8.png") ", " G_PIC("dark-9.png") " ] }", 0, "nine gallery pictures" },
        };
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            char to[8192];
            snprintf(to, sizeof to, "\"gallery\": %s, " G_REPO, cases[i].gallery);
            char *m = repl(cat, G_REPO, to);
            static TcCatalog gc;
            char w[160] = "";
            int r = m ? tc_parse(m, strlen(m), &gc, w, sizeof w) : -2;
            CHECK(m && (cases[i].ok ? r == 0 : r == -1), "%s: %s (%s)", cases[i].what, cases[i].ok ? "refused" : "accepted", w);
            if (m && cases[i].ok && r == 0) {
                char *clean = tc_clean_json(m, strlen(m), &gc, tc_time("2026-12-01T00:00:00Z"), "0.8.9.6.3");
                CHECK(clean && !strstr(clean, "gallery") && !strstr(clean, "raw.githubusercontent"), "%s: the cleaned copy leaves the gallery out", cases[i].what);
                free(clean);
            }
            free(m);
        }
#undef G_PIC
#undef G_BASE
#undef G_REPO
    }
    /* order: an official after a community one; community styles not by id */
    {
        char *m = repl(cat, "\"id\": \"celeste\"", "\"id\": \"zeta\"");
        char *m2 = m ? repl(m, "celeste-1.0.0/celeste-1.0.0.zip", "zeta-1.0.0/zeta-1.0.0.zip") : NULL;
        CHECK(m2 && !parses(m2), "community styles not in id order refused");
        free(m);
        free(m2);
    }
    /* expiry and times */
    refused(cat, "\"expires\": \"2027-02-26T16:41:59Z\"", "\"expires\": \"2026-11-28T16:41:59Z\"", "expires not after updated");
    refused(cat, "\"updated\": \"2026-11-28T16:41:59Z\"", "\"updated\": \"2026-02-31T16:41:59Z\"", "a day that doesn't exist");
    refused(cat, "\"updated\": \"2026-11-28T16:41:59Z\"", "\"updated\": \"2026-11-28 16:41:59\"", "not UTC form");
    /* revoked */
    {
        char *m = repl(cat, "\"format\": 1,", "\"format\": 1, \"revoked\": [ { \"id\": \"celeste\", \"sha256\": \"5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1\", \"reason\": \"security\" } ],");
        CHECK(m && !parses(m), "a revoked archive still listed refused");
        free(m);
        m = repl(cat, "\"format\": 1,", "\"format\": 1, \"revoked\": [ { \"id\": \"celeste\", \"sha256\": \"1111111111111111111111111111111111111111111111111111111111111111\", \"reason\": \"security\" } ],");
        static TcCatalog rc;
        char w[160];
        CHECK(m && !tc_parse(m, strlen(m), &rc, w, sizeof w) && rc.nrevoked == 1, "an older celeste revoked (%s)", w);
        CHECK(tc_revoked(&rc, "celeste", "1111111111111111111111111111111111111111111111111111111111111111"), "the revoked archive by its hash");
        CHECK(!tc_revoked(&rc, "celeste", "5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1"), "the listed archive isn't revoked");
        CHECK(tc_revoked(&rc, "celeste", ""), "an unknown hash matches by id");
        CHECK(!tc_revoked(&rc, "meridian", ""), "another id isn't revoked");
        free(m);
        m = repl(cat, "\"format\": 1,", "\"format\": 1, \"revoked\": [ { \"id\": \"celeste\", \"sha256\": \"1111111111111111111111111111111111111111111111111111111111111111\", \"reason\": \"because\" } ],");
        CHECK(m && !parses(m), "an unknown reason refused");
        free(m);
    }
    /* sizes */
    {
        size_t n = strlen(cat);
        char *big = malloc(TC_CATALOG_MAX + 2);
        memcpy(big, cat, n);
        memset(big + n, ' ', TC_CATALOG_MAX + 1 - n);
        big[TC_CATALOG_MAX + 1] = 0;
        CHECK(tc_parse(big, TC_CATALOG_MAX + 1, &c, why, sizeof why), "over 256 KB refused");
        free(big);
        char *nul = strdup(cat);
        nul[10] = 0;
        CHECK(tc_parse(nul, n, &c, why, sizeof why), "a NUL byte refused");
        free(nul);
        CHECK(tc_parse(cat, 0, &c, why, sizeof why), "empty refused");
        CHECK(tc_parse("[]", 2, &c, why, sizeof why), "an array refused");
    }
}

static void test_accept_clean(const char *cat) {
    static TcCatalog c;
    char why[160];
    tc_parse(cat, strlen(cat), &c, why, sizeof why);
    TcState prev = { 0 };
    CHECK(!tc_accept(&c, "aa", NULL) && !tc_accept(&c, "aa", &prev), "nothing accepted yet: accepted");
    prev.sequence = 1;
    memcpy(prev.sha256, "5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1", 65);
    CHECK(!tc_accept(&c, prev.sha256, &prev), "the same catalog again: accepted");
    CHECK(tc_accept(&c, "0000000000000000000000000000000000000000000000000000000000000000", &prev) == -2, "the same sequence, other bytes: refused");
    prev.sequence = 2;
    CHECK(tc_accept(&c, prev.sha256, &prev) == -1, "an older sequence: refused");
    prev.sequence = 0;
    char *clean = tc_clean_json(cat, strlen(cat), &c, tc_time("2026-12-01T00:00:00Z"), "0.8.9.6.3");
    CHECK(clean && !strstr(clean, "raw.githubusercontent") && !strstr(clean, "releases/download") && !strstr(clean, "\"url\""),
          "the cleaned copy has no screenshot or zip address");
    CHECK(clean && strstr(clean, "\"expired\":false") && strstr(clean, "\"compatible\":true") && strstr(clean, "\"shots\":{\"dark\":true,\"light\":false}"),
          "the cleaned copy: expired, compatible, shots as flags");
    CHECK(clean && strstr(clean, "\"zip\":{\"size\":86037,\"sha256\":\"5a15b7e6"), "the zip as its size and hash");
    JDoc d;
    CHECK(clean && !json_parse(clean, strlen(clean), &d, NULL, 0), "the cleaned copy is JSON");
    if (clean) json_free(&d);
    free(clean);
    clean = tc_clean_json(cat, strlen(cat), &c, tc_time("2027-03-01T00:00:00Z"), "0.8.9.6.1");
    CHECK(clean && strstr(clean, "\"expired\":true") && strstr(clean, "\"compatible\":false"), "past its date: expired; an older LordOS: not compatible");
    free(clean);
    /* state */
    TcState s = { .sequence = 7, .checked = 1764000000 };
    memcpy(s.sha256, "5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1", 65);
    char buf[256];
    size_t n = tc_state_format(&s, buf, sizeof buf);
    TcState back;
    CHECK(n && !tc_state_parse(buf, n, &back) && back.sequence == 7 && back.checked == 1764000000 && !strcmp(back.sha256, s.sha256), "state round trip");
    CHECK(tc_state_parse("{\"sequence\":7}", 14, &back), "state without a hash refused");
    CHECK(tc_state_parse("{\"sequence\":-1,\"sha256\":\"5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1\"}", 89, &back), "a negative sequence refused");
    CHECK(tc_version_cmp("0.8.9.6.3", "0.8.9.6.2") > 0 && tc_version_cmp("0.8.9.6.3+ws170", "0.8.9.6.3") == 0 && tc_version_cmp("0.8.10", "0.8.9") > 0 &&
          tc_version_cmp("1.0", "1.0.0") == 0, "versions");
}

static void test_addresses(void) {
    CHECK(tf_asset_ok("github.com", "/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip"), "a release asset");
    CHECK(!tf_asset_ok("github.com", "/lordbasex/LordOS-themes-official/releases/download/x-1/x-1.zip"), "the official repository has no zips");
    CHECK(!tf_asset_ok("github.com", "/lordbasex/LordOS-themes-community/releases/download/../x/celeste-1.0.0.zip"), "a .. in the tag");
    CHECK(!tf_asset_ok("github.com", "/lordbasex/LordOS-themes-community/releases/download/a/b/c.zip"), "an extra level");
    CHECK(!tf_asset_ok("github.com", "/lordbasex/LordOS-themes-community/releases/download/a/b.zip?x=1"), "a query");
    CHECK(!tf_asset_ok("github.com", "/evil/LordOS-themes-community/releases/download/a/b.zip"), "another owner");
    CHECK(tf_asset_ok("raw.githubusercontent.com", "/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png"), "a screenshot");
    CHECK(!tf_asset_ok("raw.githubusercontent.com", "/lordbasex/LordOS-themes-official/main/flow/screenshots/dark.png"), "a screenshot by branch");
    CHECK(!tf_asset_ok("raw.githubusercontent.com", "/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/theme.js"), "another file");
    CHECK(tf_asset_ok("release-assets.githubusercontent.com", "/github-production-release-asset/1/abc?sp=r&sig=x"), "GitHub's file host");
    CHECK(!tf_asset_ok("release-assets.githubusercontent.com", "/a b"), "a space");
    CHECK(!tf_asset_ok("lordos.org", "/themes/catalog.json"), "the catalog is never an asset");
    CHECK(!tf_asset_ok("example.org", "/x"), "another host");
    char h[256], p[4000];
    CHECK(tf_redirect_ok("https://objects.githubusercontent.com/github-production-release-asset-2e65be/1/2?X-Amz=1", h, sizeof h, p, sizeof p) &&
          !strcmp(h, "objects.githubusercontent.com") && p[0] == '/', "a redirect to GitHub's file host");
    CHECK(!tf_redirect_ok("http://objects.githubusercontent.com/x", h, sizeof h, p, sizeof p), "a plain-http redirect");
    CHECK(!tf_redirect_ok("https://evil.example/x", h, sizeof h, p, sizeof p), "a redirect elsewhere");
    CHECK(!tf_redirect_ok("https://objects.githubusercontent.com:8443/x", h, sizeof h, p, sizeof p), "a port");
    CHECK(!tf_redirect_ok("https://user@objects.githubusercontent.com/x", h, sizeof h, p, sizeof p), "a user");
    CHECK(!tf_redirect_ok("https://objects.githubusercontent.com.evil.example/x", h, sizeof h, p, sizeof p), "a host that only starts like it");
    CHECK(tf_split("https://github.com/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip", h, sizeof h, p, sizeof p), "split a zip");
    CHECK(!tf_split("https://release-assets.githubusercontent.com/x", h, sizeof h, p, sizeof p), "the file host is only reached by a redirect");
}

/* ---- the fuzz: mutated catalogs never crash the parser, and anything it accepts gives a clean copy ---- */
static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)rng; }

static void test_fuzz(const char *cat, int rounds) {
    size_t n = strlen(cat);
    char *buf = malloc(n + 64);
    static TcCatalog c;
    int accepted = 0;
    static const char *const toks[] = { "\"", "{", "}", "[", "]", ",", ":", "\\u0000", "\\ud800", "null", "1e999", "-0", "\xff", "\xc0\x80", "\xe2\x80\xae" };
    for (int i = 0; i < rounds; i++) {
        memcpy(buf, cat, n + 1);
        size_t len = n;
        int muts = 1 + (int)(rnd() % 4);
        for (int k = 0; k < muts; k++) {
            size_t at = rnd() % (len ? len : 1);
            switch (rnd() % 5) {
            case 0: buf[at] = (char)(rnd() & 0xff); break;                         /* a byte */
            case 1: if (len > 1) { memmove(buf + at, buf + at + 1, len - at); len--; } break;      /* one less */
            case 2: len = at; buf[len] = 0; break;                                  /* cut */
            case 3: {                                                               /* a token in */
                const char *t = toks[rnd() % (sizeof toks / sizeof toks[0])];
                size_t tl = strlen(t);
                if (len + tl < n + 60) { memmove(buf + at + tl, buf + at, len - at + 1); memcpy(buf + at, t, tl); len += tl; }
                break;
            }
            default: if (at + 1 < len) { char x = buf[at]; buf[at] = buf[at + 1]; buf[at + 1] = x; }   /* two swapped */
            }
        }
        char why[160];
        if (!tc_parse(buf, len, &c, why, sizeof why)) {
            accepted++;
            char *clean = tc_clean_json(buf, len, &c, 0, "0.8.9.6.3");
            CHECK(clean, "an accepted mutation gives a clean copy");
            free(clean);
        }
        TcState s;
        tc_state_parse(buf, len, &s);
    }
    printf("fuzz: %d mutated catalogs, %d still valid (text changed inside a string)\n", rounds, accepted);
    free(buf);
}

/* ---- lord-server's side with a stand-in for lord-fetch ---- */

static struct {
    const char *catalog, *sig;         /* what lordos.org answers */
    const char *zip;                    /* the release asset's bytes, after a redirect */
    size_t zip_n;
    const char *shot;
    size_t shot_n;
    const char *redirect;               /* where github.com sends the zip */
    int catalog_calls, asset_calls, fail_network;
    int asset_status;                   /* not 0: GitHub's file host answers this status (lord-fetch's FR_ERR "status") */
} srv;

/* stderr (where lord-server's log goes) into a memfd between log_begin and log_end */
static int log_fd = -1, log_saved = -1;
static void log_begin(void) {
    fflush(stderr);
    log_fd = memfd_create("log", MFD_CLOEXEC);
    log_saved = dup(2);
    if (log_fd >= 0) dup2(log_fd, 2);
}
static char *log_end(void) {
    fflush(stderr);
    if (log_saved >= 0) { dup2(log_saved, 2); close(log_saved); log_saved = -1; }
    if (log_fd < 0) return NULL;
    off_t n = lseek(log_fd, 0, SEEK_END);
    char *b = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (b && pread(log_fd, b, (size_t)n, 0) == (ssize_t)n) b[n] = 0;
    else { free(b); b = NULL; }
    close(log_fd);
    log_fd = -1;
    return b;
}

static int memfd_of(const void *data, size_t n) {
    int fd = memfd_create("t", MFD_CLOEXEC);
    if (fd < 0) return -1;
    if (n && write(fd, data, n) != (ssize_t)n) { close(fd); return -1; }
    return fd;
}

static int stand_in(int what, const char *host, const char *path, size_t max, int *fd, char *loc, size_t ln, char *step, size_t sn) {
    if (srv.fail_network) { snprintf(step, sn, "connect"); return -1; }
    if (what == TF_CATALOG) { srv.catalog_calls++; *fd = memfd_of(srv.catalog, strlen(srv.catalog)); return strlen(srv.catalog) <= max ? 1 : -1; }
    if (what == TF_SIG) { *fd = memfd_of(srv.sig, strlen(srv.sig)); return 1; }
    srv.asset_calls++;
    if (!tf_asset_ok(host, path)) return -1;
    if (!strcmp(host, "github.com")) { snprintf(loc, ln, "%s", srv.redirect); return 2; }
    if (!strcmp(host, "raw.githubusercontent.com")) { if (srv.shot_n > max) return -1; *fd = memfd_of(srv.shot, srv.shot_n); return 1; }
    if (srv.asset_status) { snprintf(step, sn, "status %d", srv.asset_status); return -1; }
    if (srv.zip_n > max) return -1;
    *fd = memfd_of(srv.zip, srv.zip_n);
    return 1;
}

static long long fake_now = 1795900000;     /* 2026-11-28, after the fixture was made */
static long long clock_now(void) { return fake_now; }

static char home[256];

static void put(const char *name, const char *text) {
    char p[512];
    snprintf(p, sizeof p, "%s/" TCS_DIR "/%s", home, name);
    FILE *f = fopen(p, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

static void sha_hex(const void *d, size_t n, char out[65]) {
    uint8_t h[32];
    sha256(d, n, h);
    hex_encode(h, 32, out);
}

static void test_service(const char *cat) {
    snprintf(home, sizeof home, "/tmp/themecat-test-XXXXXX");
    if (!mkdtemp(home)) { CHECK(0, "mkdtemp"); return; }
    tcs_set_fetch(stand_in);
    tcs_set_clock(clock_now);
    /* a zip and a screenshot whose hashes the catalog lists */
    static char zip[4096], shot[2048];
    for (size_t i = 0; i < sizeof zip; i++) zip[i] = (char)(i * 7);
    for (size_t i = 0; i < sizeof shot; i++) shot[i] = (char)(i * 13);
    char zsha[65], ssha[65], num[32];
    sha_hex(zip, sizeof zip, zsha);
    sha_hex(shot, sizeof shot, ssha);
    char *c1 = repl(cat, "5a15b7e608e370f8bc6a10591de4106c8fa9fd659484be4eb64abeb29184cff1", zsha);
    snprintf(num, sizeof num, "\"size\": %zu", sizeof zip);
    char *c2 = repl(c1, "\"size\": 86037", num);
    char *c3 = repl(c2, "4725561c6b84619e0608d74dc1719488089406a378ba0678f4e39884ded19e2c", ssha);
    snprintf(num, sizeof num, "\"size\": %zu", sizeof shot);
    char *good = repl(c3, "\"size\": 569156", num);
    free(c1); free(c2); free(c3);
    char sig[100], bad_sig[100], other_sig[100];
    sign(good, seed, sig);
    sign(good, other_seed, other_sig);
    memcpy(bad_sig, sig, sizeof sig);
    bad_sig[5] = bad_sig[5] == 'A' ? 'B' : 'A';
    srv.catalog = good;
    srv.sig = sig;
    srv.zip = zip;
    srv.zip_n = sizeof zip;
    srv.shot = shot;
    srv.shot_n = sizeof shot;
    srv.redirect = "https://release-assets.githubusercontent.com/github-production-release-asset/1/abc?sp=r&sig=x";

    CHECK(!tcs_init("/nonexistent", home, pub, "0.8.9.6.3"), "init");
    TcsStatus st;
    tcs_status(&st);
    CHECK(!st.have && !tcs_clean(), "nothing before a check");
    CHECK(tcs_refresh(0) == 1 && !tcs_wait(3000), "a first check");
    tcs_status(&st);
    CHECK(st.have && st.sequence == 1 && !st.error[0] && st.checked == fake_now, "verified and in use (%s)", st.error);
    char *clean = tcs_clean();
    CHECK(clean && strstr(clean, "\"celeste\"") && !strstr(clean, "githubusercontent"), "the clean copy");
    free(clean);
    CHECK(tcs_refresh(0) == 0 && srv.catalog_calls == 1, "not again within 6 hours");
    fake_now += TCS_MIN_INTERVAL + 1;
    CHECK(tcs_refresh(0) == 1 && !tcs_wait(3000) && srv.catalog_calls == 2, "again after 6 hours");

    /* a bad signature, another key: refused, the good one stays */
    srv.sig = bad_sig;
    CHECK(tcs_refresh(1) == 1 && !tcs_wait(3000), "forced check");
    tcs_status(&st);
    CHECK(st.have && st.sequence == 1 && !strcmp(st.error, "signature"), "a bad signature refused, the last good one stays (%s)", st.error);
    srv.sig = other_sig;
    tcs_refresh(1);
    tcs_wait(3000);
    tcs_status(&st);
    CHECK(!strcmp(st.error, "signature"), "another key refused");
    /* no retry storm: a failed check isn't retried by itself before 6 hours */
    int calls = srv.catalog_calls;
    CHECK(tcs_refresh(0) == 0 && srv.catalog_calls == calls, "a failure isn't retried at once");

    /* a newer catalog (sequence 2), then an older one replayed (sequence 1), then sequence 2 with other bytes */
    char *v2 = repl(good, "\"sequence\": 1", "\"sequence\": 2"), sig2[100];
    sign(v2, seed, sig2);
    srv.catalog = v2;
    srv.sig = sig2;
    tcs_refresh(1);
    tcs_wait(3000);
    tcs_status(&st);
    CHECK(st.have && st.sequence == 2 && !st.error[0], "sequence 2 in use");
    srv.catalog = good;
    srv.sig = sig;
    tcs_refresh(1);
    tcs_wait(3000);
    tcs_status(&st);
    CHECK(st.sequence == 2 && !strcmp(st.error, "older"), "the older catalog refused (rollback)");
    char *v2b = repl(v2, "\"Flow\"", "\"Flux\""), sig2b[100];
    sign(v2b, seed, sig2b);
    srv.catalog = v2b;
    srv.sig = sig2b;
    tcs_refresh(1);
    tcs_wait(3000);
    tcs_status(&st);
    CHECK(st.sequence == 2 && !strcmp(st.error, "replay"), "the same sequence with other bytes refused");
    /* a format failure, validly signed */
    char *badfmt0 = repl(v2, "\"sequence\": 2", "\"sequence\": 3"), sigf[100];
    char *badfmt = badfmt0 ? repl(badfmt0, "\"format\": 1", "\"format\": 2") : NULL;
    free(badfmt0);
    sign(badfmt, seed, sigf);
    srv.catalog = badfmt;
    srv.sig = sigf;
    tcs_refresh(1);
    tcs_wait(3000);
    tcs_status(&st);
    CHECK(st.sequence == 2 && !strcmp(st.error, "format"), "a signed catalog of another format refused");
    srv.fail_network = 1;
    tcs_refresh(1);
    tcs_wait(3000);
    tcs_status(&st);
    CHECK(st.have && !strcmp(st.error, "network"), "offline: the last good one stays");
    srv.fail_network = 0;
    srv.catalog = v2;
    srv.sig = sig2;
    tcs_refresh(1);
    tcs_wait(3000);

    /* the cache, read back in a new session and checked again */
    tcs_reset();
    CHECK(!tcs_init("/nonexistent", home, pub, "0.8.9.6.3"), "init again");
    tcs_status(&st);
    CHECK(st.have && st.sequence == 2, "the cached catalog verifies at start (%u)", st.sequence);
    tcs_reset();
    put("catalog.json", good);          /* an older signed pair put back in the folder */
    put("catalog.json.sig", sig);
    tcs_init("/nonexistent", home, pub, "0.8.9.6.3");
    tcs_status(&st);
    CHECK(!st.have, "an older pair put back in the cache isn't used (state.json says 2)");
    tcs_reset();
    put("catalog.json", v2);
    put("catalog.json.sig", bad_sig);
    tcs_init("/nonexistent", home, pub, "0.8.9.6.3");
    tcs_status(&st);
    CHECK(!st.have, "a cache whose signature doesn't verify isn't used");
    tcs_reset();
    put("catalog.json.sig", sig2);
    tcs_init("/nonexistent", home, pub, "0.8.9.6.3");
    tcs_status(&st);
    CHECK(st.have && st.sequence == 2, "the cache verifies again");
    tcs_reset();
    tcs_init("/nonexistent", home, other_pub, "0.8.9.6.3");
    tcs_status(&st);
    CHECK(!st.have, "a cache signed with another key than the one compiled in isn't used");
    tcs_reset();
    tcs_init("/nonexistent", home, pub, "0.8.9.6.3");

    /* a screenshot: fetched, checked, kept by its hash */
    char path[512];
    CHECK(tcs_shot("meridian", 0, path, sizeof path) == 0, "a screenshot is fetched on first ask");
    tcs_wait(3000);
    CHECK(tcs_shot("meridian", 0, path, sizeof path) == 1 && strstr(path, ssha), "then it's here, named by its hash");
    CHECK(tcs_shot("celeste", 0, path, sizeof path) == -1, "a style without screenshots");
    CHECK(tcs_shot("nope", 0, path, sizeof path) == -1, "an unknown style");
    srv.shot_n = sizeof shot - 1;       /* GitHub serves other bytes for the light picture's hash */
    tcs_shot("meridian", 1, path, sizeof path);
    tcs_wait(3000);
    CHECK(tcs_shot("meridian", 1, path, sizeof path) == 0, "a screenshot of the wrong size isn't kept");
    tcs_wait(3000);
    srv.shot_n = sizeof shot;

    /* a community style's zip: through the redirect, checked */
    char err[24] = "", zs[65];
    uint32_t seq = 0;
    int fd = -1;
    int job = tcs_zip_start("celeste", err, sizeof err);
    CHECK(job > 0, "a zip job (%s)", err);
    tcs_wait(3000);
    CHECK(tcs_zip_poll(job, &fd, zs, &seq, err, sizeof err) == 1 && fd >= 0 && !strcmp(zs, zsha) && seq == 2, "the zip came and matches");
    if (fd >= 0) {
        char b[8];
        CHECK(pread(fd, b, 8, 0) == 8 && !memcmp(b, zip, 8), "the bytes handed on are the zip's");
        close(fd);
    }
    zip[100] ^= 1;                      /* GitHub serves other bytes */
    job = tcs_zip_start("celeste", err, sizeof err);
    tcs_wait(3000);
    CHECK(tcs_zip_poll(job, &fd, zs, &seq, err, sizeof err) == -1 && !strcmp(err, "hash"), "other bytes refused (%s)", err);
    zip[100] ^= 1;
    srv.redirect = "https://evil.example/zip";
    log_begin();
    job = tcs_zip_start("celeste", err, sizeof err);
    tcs_wait(3000);
    char *log = log_end();
    CHECK(tcs_zip_poll(job, &fd, zs, &seq, err, sizeof err) == -1 && !strcmp(err, "network"), "a redirect elsewhere refused (%s)", err);
    CHECK(log && strstr(log, "celeste's archive was not used: it couldn't be downloaded: redirect refused (github.com)"), "the log says the redirect was refused (%s)", log ? log : "");
    free(log);
    /* 0.8.9.6.3 regression: GitHub's release-asset host answered 400 (lord-fetch sent User-Agent twice); the log named no
     * step. Now it says the step, the code and the host, and never the signed address. */
    srv.redirect = "https://release-assets.githubusercontent.com/github-production-release-asset/1/abc?sp=r&sv=2018-11-09&sig=SECRETSIG";
    srv.asset_status = 400;
    log_begin();
    job = tcs_zip_start("celeste", err, sizeof err);
    tcs_wait(3000);
    log = log_end();
    CHECK(tcs_zip_poll(job, &fd, zs, &seq, err, sizeof err) == -1 && !strcmp(err, "network"), "a 400 from the file host fails the zip (%s)", err);
    CHECK(log && strstr(log, "celeste's archive was not used: it couldn't be downloaded: status 400 (release-assets.githubusercontent.com)"),
          "the log says the step, the status and the host (%s)", log ? log : "");
    CHECK(log && !strstr(log, "SECRETSIG") && !strstr(log, "github-production-release-asset") && !strchr(log, '?'), "no signed address in the log");
    free(log);
    srv.asset_status = 0;
    srv.zip_n = sizeof zip - 10;
    log_begin();
    job = tcs_zip_start("celeste", err, sizeof err);
    tcs_wait(3000);
    log = log_end();
    CHECK(tcs_zip_poll(job, &fd, zs, &seq, err, sizeof err) == -1 && !strcmp(err, "size"), "another size refused (%s)", err);
    char sizes[64];
    snprintf(sizes, sizeof sizes, "%zu bytes, the catalog says %zu", sizeof zip - 10, sizeof zip);
    CHECK(log && strstr(log, sizes), "the log says both sizes (%s)", log ? log : "");
    free(log);
    srv.zip_n = sizeof zip;
    srv.redirect = "https://release-assets.githubusercontent.com/x";
    CHECK(!tcs_zip_start("default", err, sizeof err) && !strcmp(err, "official"), "an official style has no zip (%s)", err);
    CHECK(!tcs_zip_start("nope", err, sizeof err) && !strcmp(err, "unknown"), "an unknown id");
    CHECK(!tcs_zip_start("../x", err, sizeof err) && !strcmp(err, "unknown"), "a path as id");
    tcs_reset();
    tcs_init("/nonexistent", home, pub, "0.8.9.6.1");
    CHECK(!tcs_zip_start("celeste", err, sizeof err) && !strcmp(err, "newer"), "a style that needs a newer LordOS (%s)", err);
    /* a catalog that revokes an older celeste: that archive is revoked, the listed one isn't */
    tcs_reset();
    char *v3 = repl(v2, "\"sequence\": 2", "\"sequence\": 3, \"revoked\": [ { \"id\": \"meridian\", \"sha256\": \"1111111111111111111111111111111111111111111111111111111111111111\", \"reason\": \"security\" } ]"), sig3[100];
    sign(v3, seed, sig3);
    srv.catalog = v3;
    srv.sig = sig3;
    tcs_init("/nonexistent", home, pub, "0.8.9.6.3");
    tcs_refresh(1);
    tcs_wait(3000);
    CHECK(tcs_revoked("meridian", "1111111111111111111111111111111111111111111111111111111111111111") && !tcs_revoked("celeste", zsha), "revoked by hash");
    CHECK(tcs_revoked("meridian", ""), "an install with no recorded hash: by id");

    free(good); free(v2); free(v2b); free(badfmt); free(v3);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    tcs_reset();
}

/* the real catalog the site publishes (web/content/themes/catalog.json and .sig, signed by the maintainer): it verifies
 * with the LordOS release key (tools/release/lordos-release.pub.pem, the key compiled into lord-server) and passes
 * every check */
static void test_real(void) {
    size_t n = 0, sn = 0, pn = 0;
    char *cat = slurp("../web/content/themes/catalog.json", &n), *sig = slurp("../web/content/themes/catalog.json.sig", &sn);
    char *pem = slurp("../tools/release/lordos-release.pub.pem", &pn);
    if (!cat || !sig || !pem) { printf("the published catalog: skipped (not signed yet)\n"); free(cat); free(sig); free(pem); return; }
    /* the PEM's base64 line: an Ed25519 SubjectPublicKeyInfo of 44 bytes, the key its last 32 */
    char *b = strstr(pem, "\n");
    uint8_t der[64];
    long dl = -1;
    if (b) {
        char line[80] = "";
        sscanf(b + 1, "%79s", line);
        static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        size_t o = 0, bits = 0;
        uint32_t acc = 0;
        for (const char *p = line; *p && *p != '=' && o < sizeof der; p++) {
            const char *q = strchr(A, *p);
            if (!q) { o = 0; break; }
            acc = acc << 6 | (uint32_t)(q - A);
            bits += 6;
            if (bits >= 8) { bits -= 8; der[o++] = (uint8_t)(acc >> bits); }
        }
        dl = (long)o;
    }
    CHECK(dl == 44, "the release key's PEM (%ld bytes)", dl);
    static TcCatalog c;
    char why[160] = "";
    CHECK(dl == 44 && !tc_sig_verify((const uint8_t *)cat, n, sig, sn, der + 12), "the published catalog verifies with the release key");
    CHECK(!tc_parse(cat, n, &c, why, sizeof why), "the published catalog passes the C checks (%s)", why);
    printf("the published catalog: sequence %u, %d styles, signature ok\n", c.sequence, c.nthemes);
    free(cat); free(sig); free(pem);
}

int main(int argc, char **argv) {
    const char *fixture = argc > 1 ? argv[1] : "tests/data/themes-catalog.json";
    size_t n = 0;
    char *cat = slurp(fixture, &n);
    if (!cat) { printf("skipped: needs %s\n", fixture); return 77; }
    for (int i = 0; i < 32; i++) { seed[i] = (uint8_t)(i + 1); other_seed[i] = (uint8_t)(200 - i); }
    ed25519_public(seed, pub);
    ed25519_public(other_seed, other_pub);
    test_signature(cat);
    test_format(cat);
    test_accept_clean(cat);
    test_addresses();
    test_fuzz(cat, getenv("FUZZ_ROUNDS") ? atoi(getenv("FUZZ_ROUNDS")) : 20000);
    test_service(cat);
    test_real();
    free(cat);
    printf("themecat-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
