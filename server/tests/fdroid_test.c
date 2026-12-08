/* (LordOS port of LordOS-bridge store/tests/fdroid_test.c, cb80a14: the same cases on the same fixtures, copied to
 * tests/fixtures/fdroid; run from server/.) */
/* fdroid_test.c — the F-Droid reader on recorded fixtures, no network (store/tests/fixtures; built with
 * -fsanitize=address,undefined): the real F-Droid and IzzyOnDroid entry.jar files against their pinned keys, the
 * generated test repository and the jars that must be refused, every byte of a good jar flipped and every length of
 * it truncated, JSON edge cases, the index to lines in two languages with hostile fields, the trusted side's line
 * check, and a deterministic mutation run over the index and the jar. Run from the repository root. */
#include "../src/droidstore/apk.h"
#include "../src/pkg/crypto.h"
#include "../src/droidstore/fdindex.h"
#include "../src/droidstore/inflate.h"
#include "../src/droidstore/jar.h"
#include "../src/droidstore/fdjson.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails = 0, oks = 0;
#define CHECK(name, cond) do { if (cond) oks++; else { fails++; fprintf(stderr, "FAIL %s (line %d)\n", name, __LINE__); } } while (0)

#define FX "tests/fixtures/fdroid/"
static const char *FDROID_FP = "43238d512c1e5eb2d6569f4a3afbf5523418b82e0a3ed1552770abb9a9c9ccab";
static const char *IZZY_FP = "3bf0d6abfeae2f401707b6d966be743bf0eee49c2561b9ba39073711f628937a";

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "missing fixture %s\n", p); exit(2); }
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l + 1);
    if (fread(b, 1, (size_t)l, f) != (size_t)l) exit(2);
    fclose(f);
    b[l] = 0;
    *n = (size_t)l;
    return b;
}
static void read_fp(const char *p, uint8_t fp[32], char hex[65]) {
    size_t n;
    char *s = (char *)slurp(p, &n);
    memcpy(hex, s, 64);
    hex[64] = 0;
    hex_decode(hex, fp, 32);
    free(s);
}

static int verify(const uint8_t *b, size_t n, const uint8_t fp[32], uint8_t **json, size_t *jl) {
    char cf[65], why[256];
    uint8_t *j = NULL;
    size_t l = 0;
    int r = jar_verify_entry(b, n, fp, &j, &l, cf, why, sizeof why);
    if (json) { *json = j; *jl = l; } else free(j);
    return r;
}
static int verify_file(const char *p, const uint8_t fp[32]) {
    size_t n;
    uint8_t *b = slurp(p, &n);
    int r = verify(b, n, fp, NULL, NULL);
    free(b);
    return r;
}

/* ---- lines collected ---- */
typedef struct { char *buf; size_t n, cap; } Coll;
static int collect(void *ud, const char *line, size_t n) {
    Coll *c = ud;
    if (c->n + n + 1 > c->cap) { c->cap = (c->n + n + 1) * 2; c->buf = realloc(c->buf, c->cap); }
    memcpy(c->buf + c->n, line, n);
    c->n += n;
    c->buf[c->n] = 0;
    return 0;
}
static int all_lines_ok(const Coll *c, int *count) {
    FdLine *l = malloc(sizeof *l);
    size_t i = 0;
    int ok = 1;
    *count = 0;
    while (i < c->n) {
        const char *e = memchr(c->buf + i, '\n', c->n - i);
        if (!e) { ok = 0; break; }
        if (fdline_parse(c->buf + i, (size_t)(e - (c->buf + i)), l)) { ok = 0; fprintf(stderr, "bad line: %.*s\n", (int)(e - (c->buf + i)), c->buf + i); }
        (*count)++;
        i = (size_t)(e - c->buf) + 1;
    }
    free(l);
    return ok;
}
static const char *find_line(const Coll *c, const char *prefix) {
    size_t pl = strlen(prefix);
    for (const char *p = c->buf; p && *p;) {
        if (!strncmp(p, prefix, pl)) return p;
        p = strchr(p, '\n');
        if (p) p++;
    }
    return NULL;
}
/* field k (0 = type) of the line at p, into out */
static void field(const char *p, int k, char *out, size_t cap) {
    for (int i = 0; i < k; i++) { p = strpbrk(p, "\t\n"); if (!p || *p == '\n') { out[0] = 0; return; } p++; }
    size_t n = strcspn(p, "\t\n");
    if (n >= cap) n = cap - 1;
    memcpy(out, p, n);
    out[n] = 0;
}

static uint32_t rng = 12345;
static uint32_t next(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void test_inflate(void) {
    /* a stored block, a fixed block ("abcabcabc" with a back reference), and broken ones */
    uint8_t st[] = { 0x01, 0x03, 0x00, 0xfc, 0xff, 'a', 'b', 'c' }, out[64];
    CHECK("inflate stored", lb_inflate(st, sizeof st, out, sizeof out) == 3 && !memcmp(out, "abc", 3));
    CHECK("inflate stored, output cap", lb_inflate(st, sizeof st, out, 2) == -1);
    uint8_t bad_len[] = { 0x01, 0x03, 0x00, 0x00, 0x00, 'a', 'b', 'c' };
    CHECK("inflate stored, bad nlen", lb_inflate(bad_len, sizeof bad_len, out, sizeof out) == -1);
    uint8_t reserved[] = { 0x07 };
    CHECK("inflate reserved block type", lb_inflate(reserved, 1, out, sizeof out) == -1);
    CHECK("inflate empty input", lb_inflate(st, 0, out, sizeof out) == -1);
    /* a distance before the start: fixed block, length 3 distance 1 with no output yet */
    uint8_t far[] = { 0x03, 0x02, 0x00 };
    CHECK("inflate distance too far", lb_inflate(far, sizeof far, out, sizeof out) == -1);
    for (int i = 0; i < 20000; i++) {
        uint8_t junk[64];
        for (size_t k = 0; k < sizeof junk; k++) junk[k] = (uint8_t)next();
        lb_inflate(junk, (size_t)(next() % sizeof junk), out, sizeof out);   /* must not crash */
    }
    oks++;
}

static void test_real_jars(void) {
    uint8_t fp[32], izzy[32];
    hex_decode(FDROID_FP, fp, 32);
    hex_decode(IZZY_FP, izzy, 32);
    CHECK("real F-Droid entry.jar verifies against F-Droid's pinned key", verify_file(FX "real/fdroid-entry.jar", fp) == 0);
    CHECK("real IzzyOnDroid entry.jar verifies against its key", verify_file(FX "real/izzyondroid-entry.jar", izzy) == 0);
    CHECK("F-Droid's jar refused under IzzyOnDroid's key", verify_file(FX "real/fdroid-entry.jar", izzy) == -1);
    size_t n;
    uint8_t *b = slurp(FX "real/fdroid-entry.jar", &n), *j;
    size_t jl;
    CHECK("real entry.json out", verify(b, n, fp, &j, &jl) == 0);
    FdEntry e;
    char why[256];
    CHECK("real entry.json parses", fdentry_parse((char *)j, jl, &e, why, sizeof why) == 0 && e.size > 1000000 && fd_hex64_ok(e.sha256));
    free(j);
    free(b);
}

static void test_test_jars(uint8_t fp[32], uint8_t other[32]) {
    CHECK("good.jar", verify_file(FX "jars/good.jar", fp) == 0);
    CHECK("attrs.jar (authenticated attributes)", verify_file(FX "jars/attrs.jar", fp) == 0);
    CHECK("older.jar is validly signed (the replay check is the store's)", verify_file(FX "jars/older.jar", fp) == 0);
    CHECK("otherkey.jar refused", verify_file(FX "jars/otherkey.jar", fp) == -1);
    CHECK("otherkey.jar verifies under its own key", verify_file(FX "jars/otherkey.jar", other) == 0);
    CHECK("sha1.jar refused", verify_file(FX "jars/sha1.jar", fp) == -1);
    CHECK("badmf.jar refused (entry.json vs manifest)", verify_file(FX "jars/badmf.jar", fp) == -1);
    CHECK("badsf.jar refused (manifest vs .SF)", verify_file(FX "jars/badsf.jar", fp) == -1);
    CHECK("extra.jar refused (an unexpected entry)", verify_file(FX "jars/extra.jar", fp) == -1);

    size_t n, gl;
    uint8_t *b = slurp(FX "jars/good.jar", &n), *good;
    verify(b, n, fp, &good, &gl);
    /* every byte flipped: refused, or (a byte nothing signs, like a time stamp) the very same entry.json */
    int bad = 0;
    for (size_t i = 0; i < n; i++) {
        for (int bit = 0; bit < 8; bit += 3) {
            b[i] ^= (uint8_t)(1 << bit);
            uint8_t *j;
            size_t jl;
            if (verify(b, n, fp, &j, &jl) == 0 && (jl != gl || memcmp(j, good, gl))) bad++;
            free(j);
            b[i] ^= (uint8_t)(1 << bit);
        }
    }
    CHECK("no flipped byte changes the verified entry.json", bad == 0);
    int truncated_ok = 0;
    for (size_t l = 0; l < n; l++) if (verify(b, l, fp, NULL, NULL) == 0) truncated_ok++;
    CHECK("every truncation refused", truncated_ok == 0);
    free(good);
    free(b);
}

static void test_json(void) {
    static const char *good[] = { "{}", "[]", "0", "-0.5e+3", "\"a\\u00e9\\ud83d\\ude00\"", " {\"a\":[1,2,{\"b\":null}]} ", "true" };
    static const char *bad[] = { "", "{", "[1,]", "{\"a\":1,}", "01", "1.", "\"\\x\"", "\"\x01\"", "{\"a\" 1}", "[1] 2",
                                 "\"\xc0\xaf\"", "\"\xed\xa0\x80\"", "nul", "{1:2}", "\"abc", "[\"\\u12\"]" };
    char why[128];
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) CHECK(good[i], json_validate(good[i], strlen(good[i]), why, sizeof why) == 0);
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(bad[i], json_validate(bad[i], strlen(bad[i]), why, sizeof why) == -1);
    char deep[200];
    memset(deep, '[', 100); memset(deep + 100, ']', 100);
    CHECK("depth 100 refused", json_validate(deep, 200, why, sizeof why) == -1);
    const char *s = "{\"k\":\"x\\ud83d\\ude00y\",\"n\":9007199254740993,\"m\":42,\"z\":\"\\u0000\",\"lone\":\"\\udc00\"}";
    CHECK("json ok", json_validate(s, strlen(s), why, sizeof why) == 0);
    static const char *const K[] = { "k", "n", "m", "z", "lone" };
    JVal o[5];
    char out[32];
    long long x;
    CHECK("pick", jobj_pick(json_root(s, strlen(s)), K, 5, o) == 0);
    CHECK("surrogate pair decoded", jstr(o[0], out, sizeof out) == 6 && !strcmp(out, "x\xf0\x9f\x98\x80y"));
    CHECK("too big an integer", jint(o[1], &x) == -1);
    CHECK("integer", jint(o[2], &x) == 0 && x == 42);
    CHECK("\\u0000 refused", jstr(o[3], out, sizeof out) == -1);
    CHECK("lone surrogate refused", jstr(o[4], out, sizeof out) == -1);
    CHECK("string over cap refused", jstr(o[0], out, 4) == -1);
    const char *d = "{\"a\":1,\"a\":2}";
    static const char *const KA[] = { "a" };
    CHECK("duplicate key refused", jobj_pick(json_root(d, strlen(d)), KA, 1, o) == -1);
}

static void test_index(void) {
    size_t n;
    char *idx = (char *)slurp(FX "testrepo/index-v2.json", &n);
    char why[256];
    Coll c = { 0 };
    long bad = 0;
    long w = fdindex_lines(idx, n, "es-AR", collect, &c, &bad, why, sizeof why);
    CHECK("test index read", w == 7);
    CHECK("two packages left out (bad name, no versions)", bad == 2);
    int count;
    CHECK("every line passes the trusted check", all_lines_ok(&c, &count) && count > 10);
    char f[512];
    const char *l = find_line(&c, "A\torg.example.hello\t");
    field(l, 2, f, sizeof f); CHECK("name in es", !strcmp(f, "Hola"));
    field(l, 3, f, sizeof f); CHECK("summary in es-AR", !strcmp(f, "Saluda, che"));
    field(l, 7, f, sizeof f); CHECK("categories without the comma one", !strcmp(f, "Internet,System"));
    field(l, 9, f, sizeof f); CHECK("tab in author cleaned", !strcmp(f, "Example Author"));
    field(l, 13, f, sizeof f); CHECK("javascript: web site dropped", f[0] == 0);
    l = find_line(&c, "D\torg.example.hello\t");
    field(l, 2, f, sizeof f); CHECK("description flattened", !strcmp(f, "Hola mundo & amigos.\\n\\n• Uno\\n• Dos"));
    CHECK("two es screenshots", find_line(&c, "S\torg.example.hello\t1\t/org.example.hello/es/phoneScreenshots/2.png") != NULL);
    CHECK("versions newest first", find_line(&c, "V\torg.example.hello\t3\t1.1-beta") != NULL);
    l = find_line(&c, "V\torg.example.hello\t3\t");
    field(l, 12, f, sizeof f); CHECK("beta flagged", !strcmp(f, "1"));
    l = find_line(&c, "A\torg.example.spoof\t");
    field(l, 2, f, sizeof f); CHECK("bidi override removed", !strcmp(f, "Safe gnp.exe App"));
    field(l, 3, f, sizeof f); CHECK("controls removed", !strcmp(f, "line break bell"));
    field(l, 4, f, sizeof f); CHECK("traversal icon dropped", f[0] == 0);
    CHECK("only the clean screenshot", find_line(&c, "S\torg.example.spoof\t0\t/ok/shot.png") && !find_line(&c, "S\torg.example.spoof\t1"));
    l = find_line(&c, "V\torg.example.spoof\t");
    field(l, 6, f, sizeof f); CHECK("unknown ABI as other", !strcmp(f, "arm64-v8a,other"));
    l = find_line(&c, "V\torg.example.huge\t");
    field(l, 9, f, sizeof f); CHECK("a 3 GiB APK size is carried to the store, which refuses it", !strcmp(f, "3221225472"));
    CHECK("category in es", find_line(&c, "C\tGames\tJuegos") != NULL);
    CHECK("category es-ES for es-AR", find_line(&c, "C\tInternet\tInternet (es-ES)") != NULL);
    CHECK("no comma category", find_line(&c, "C\tBad,Category") == NULL);
    free(c.buf);
    c = (Coll){ 0 };
    w = fdindex_lines(idx, n, "de", collect, &c, &bad, why, sizeof why);
    l = find_line(&c, "A\torg.example.hello\t");
    field(l, 2, f, sizeof f); CHECK("fallback to en-US", w == 7 && !strcmp(f, "Hello"));
    free(c.buf);
    free(idx);

    idx = (char *)slurp(FX "real/fdroid-excerpt-index-v2.json", &n);
    c = (Coll){ 0 };
    w = fdindex_lines(idx, n, "es", collect, &c, &bad, why, sizeof why);
    CHECK("real excerpt read", w == 4 && bad == 0);
    CHECK("real excerpt lines pass", all_lines_ok(&c, &count));
    CHECK("F-Droid in the excerpt", find_line(&c, "A\torg.fdroid.fdroid\tF-Droid\t") != NULL);
    free(c.buf);
    free(idx);
}

static void test_lines(void) {
    FdLine *l = malloc(sizeof *l);
    const char *h = "dac55a0d17b1edf7e7286b48cfbd70c7c52fbb32a00af062c68830a437c47959";
    char b[1024];
    snprintf(b, sizeof b, "V\torg.a.b\t1\t1.0\t21\t33\tx86_64\t/a.apk\t%s\t10\t0\t\t0\t\tandroid.permission.INTERNET", h);
    CHECK("good V", fdline_parse(b, strlen(b), l) == 0);
    snprintf(b, sizeof b, "V\torg.a.b\t1\t1.0\t21\t33\tx86_64\t/../a.apk\t%s\t10\t0\t\t0\t\t", h);
    CHECK("V traversal", fdline_parse(b, strlen(b), l) == -1);
    snprintf(b, sizeof b, "V\torg.a.b\t1\t1.0\t21\t33\tsparc\t/a.apk\t%s\t10\t0\t\t0\t\t", h);
    CHECK("V unknown ABI", fdline_parse(b, strlen(b), l) == -1);
    snprintf(b, sizeof b, "V\torg.a.b\t01\t1.0\t21\t33\t\t/a.apk\t%s\t10\t0\t\t0\t\t", h);
    CHECK("V leading zero", fdline_parse(b, strlen(b), l) == -1);
    snprintf(b, sizeof b, "V\torg.a.b\t1\t1.0\t21\t33\t\t/a.apk\t%s\t10\t0\t\t0\t\tperm;rm", h);
    CHECK("V bad permission", fdline_parse(b, strlen(b), l) == -1);
    const char *a = "A\torg.a.b\tName\tSum\t\t\t0\t\tMIT\t\t0\t0\thttps://x.org\t";
    CHECK("good A", fdline_parse(a, strlen(a), l) == 0);
    const char *a2 = "A\torg.a.b\tNa\xe2\x80\xaeme\tSum\t\t\t0\t\tMIT\t\t0\t0\t\t";
    CHECK("A with bidi override", fdline_parse(a2, strlen(a2), l) == -1);
    const char *a3 = "A\t.org\tName\tSum\t\t\t0\t\tMIT\t\t0\t0\t\t";
    CHECK("A bad package", fdline_parse(a3, strlen(a3), l) == -1);
    const char *d = "D\torg.a.b\tline\\nnext \\\\ end";
    CHECK("D decoded", fdline_parse(d, strlen(d), l) == 0 && !strcmp(l->f[1], "line\nnext \\ end"));
    const char *d2 = "D\torg.a.b\tbad \\x escape";
    CHECK("D bad escape", fdline_parse(d2, strlen(d2), l) == -1);
    const char *z = "Z\tx";
    CHECK("unknown type", fdline_parse(z, strlen(z), l) == -1);
    free(l);
}

static int sink(void *ud, const char *line, size_t n) { (void)ud; (void)line; (void)n; return 0; }

static void test_mutations(uint8_t fp[32]) {
    size_t n, jn;
    char *idx = (char *)slurp(FX "testrepo/index-v2.json", &n);
    uint8_t *jar = slurp(FX "jars/attrs.jar", &jn);
    char *m = malloc(n + 64);
    uint8_t *mj = malloc(jn);
    char why[256];
    long bad;
    for (int it = 0; it < 4000; it++) {
        memcpy(m, idx, n);
        size_t len = n;
        int edits = 1 + (int)(next() % 8);
        for (int e = 0; e < edits; e++) {
            size_t pos = next() % len;
            switch (next() % 4) {
            case 0: m[pos] = (char)next(); break;
            case 1: m[pos] = "{}[]\",:\\0-e"[next() % 11]; break;
            case 2: len = pos ? pos : 1; break;
            case 3: memmove(m + pos + 1, m + pos, len - pos); m[pos] = '"'; len++; break;
            }
        }
        fdindex_lines(m, len, "es", sink, NULL, &bad, why, sizeof why);
        memcpy(mj, jar, jn);
        for (int e = 0; e < 3; e++) mj[next() % jn] = (uint8_t)next();
        verify(mj, jn, fp, NULL, NULL);
    }
    oks++;
    free(m);
    free(mj);
    free(idx);
    free(jar);
}

/* ---- the --apk reader (apk.c) on store/tests/fixtures/apks (gen/make-apks.sh) ---- */

static int apk_case(const char *file, const char *expect) {
    char p[256], why[256], ln[1024];
    snprintf(p, sizeof p, FX "apks/%s", file);
    size_t n;
    uint8_t *b = slurp(p, &n);
    ApkId id, id2;
    int r = apk_identity_mem(b, n, &id, why, sizeof why);
    int ok;
    if (!strcmp(expect, "refuse") || !strcmp(expect, "refuse-signers")) {
        ok = r == -1 && why[0];
        if (!ok) fprintf(stderr, "  %s: accepted, should be refused\n", file);
        /* refused by the every-signer check, not by something else on the way */
        if (ok && expect[6] && !strstr(why, "a signer certificate (")) {
            fprintf(stderr, "  %s: refused for another reason: %s\n", file, why);
            ok = 0;
        }
    } else {
        char want[1024];
        snprintf(want, sizeof want, "%s", expect + 3);          /* "ok <pkg> <vc> <sha> <minSdk> <lineage or ->" */
        size_t wl = strlen(want);
        if (wl >= 2 && !strcmp(want + wl - 2, " -")) want[wl - 1] = 0;   /* no lineage: an empty last field */
        for (char *q = want; *q; q++) if (*q == ' ') *q = '\t';
        int ln_n = r ? -1 : apk_line(&id, ln, sizeof ln);
        ok = !r && ln_n > 0 && !strncmp(ln, "P\t", 2) && !strncmp(ln + 2, want, strlen(want)) && ln[2 + strlen(want)] == '\n';
        static FdLine l;
        if (ok) ok = !fdline_parse(ln, (size_t)ln_n - 1, &l) && l.type == 'P' && l.n == 5;
        if (!ok) fprintf(stderr, "  %s: %s\n", file, r ? why : ln);
        /* the same through a file descriptor (lseek + read, as the helper reads it) */
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        ok = ok && fd >= 0 && !apk_identity_fd(fd, &id2, why, sizeof why) && !memcmp(&id, &id2, sizeof id);
        if (fd >= 0) close(fd);
    }
    free(b);
    return ok;
}

static void test_apk(void) {
    size_t n;
    char *ex = (char *)slurp(FX "apks/expected.txt", &n);
    int cases = 0, goods = 0;
    for (char *line = strtok(ex, "\n"); line; line = strtok(NULL, "\n")) {
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = 0;
        cases++;
        if (!strncmp(sp + 1, "ok ", 3)) goods++;
        CHECK(line, apk_case(line, sp + 1));
    }
    free(ex);
    CHECK("apk: every fixture named", cases >= 69 && goods >= 25);

    /* the trusted side's P line */
    static FdLine l;
    const char *sig = "8adf385261d9c83ca0182e17135d1e0e6df103d11e102cffd70b25835b73205c";
    char b[1024];
    snprintf(b, sizeof b, "P\torg.a.b\t9223372036854775807\t%s\t-1\t", sig);
    CHECK("P max versionCode", !fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t9223372036854775808\t%s\t21\t", sig);
    CHECK("P versionCode past 2^63-1", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t-3\t%s\t21\t", sig);
    CHECK("P negative versionCode", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t-2\t", sig);
    CHECK("P minSdk -2", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t1000\t", sig);
    CHECK("P minSdk 1000", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t03\t%s\t21\t", sig);
    CHECK("P leading zero", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t3\t%.63s\t21\t", sig);
    CHECK("P short signer", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\t1org.a\t3\t%s\t21\t", sig);
    CHECK("P bad package", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t\textra", sig);
    CHECK("P extra field", fdline_parse(b, strlen(b), &l));
    snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21", sig);
    CHECK("P without the lineage field", fdline_parse(b, strlen(b), &l));
    /* the lineage: empty or 1 to 8 distinct 64-hex certificates, comma-separated, never the signer */
    {
        static const char *const hx[9] = {
            "0000000000000000000000000000000000000000000000000000000000000001", "0000000000000000000000000000000000000000000000000000000000000002",
            "0000000000000000000000000000000000000000000000000000000000000003", "0000000000000000000000000000000000000000000000000000000000000004",
            "0000000000000000000000000000000000000000000000000000000000000005", "0000000000000000000000000000000000000000000000000000000000000006",
            "0000000000000000000000000000000000000000000000000000000000000007", "0000000000000000000000000000000000000000000000000000000000000008",
            "0000000000000000000000000000000000000000000000000000000000000009" };
        char lin[700];
        size_t o = 0;
        for (int i = 0; i < 9; i++) {
            if (i == 8) {
                snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s", sig, lin);
                CHECK("P lineage of 8", !fdline_parse(b, strlen(b), &l) && strlen(l.f[4]) == 8 * 65 - 1);
            }
            o += (size_t)snprintf(lin + o, sizeof lin - o, "%s%s", i ? "," : "", hx[i]);
        }
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s", sig, lin);
        CHECK("P lineage of 9", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s,%s", sig, hx[0], hx[1]);
        CHECK("P lineage of 2", !fdline_parse(b, strlen(b), &l) && !strcmp(l.f[4] + 65, hx[1]));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s,", sig, hx[0]);
        CHECK("P lineage trailing comma", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t,%s", sig, hx[0]);
        CHECK("P lineage leading comma", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s;%s", sig, hx[0], hx[1]);
        CHECK("P lineage other separator", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s,%s", sig, hx[1], hx[1]);
        CHECK("P lineage twice", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%s", sig, sig);
        CHECK("P lineage is the signer", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%.63sA", sig, hx[0]);
        CHECK("P lineage uppercase", fdline_parse(b, strlen(b), &l));
        snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t21\t%.63s", sig, hx[0]);
        CHECK("P lineage short", fdline_parse(b, strlen(b), &l));
    }
    snprintf(b, sizeof b, "P\torg.a.b\t3\t%s\t36\t", sig);
    CHECK("P ok", !fdline_parse(b, strlen(b), &l) && !strcmp(l.f[1], "3") && !strcmp(l.f[3], "36"));

    /* every truncation, every single byte flipped and random damage of the good APKs: no crash, and whatever is
     * accepted still makes a line the trusted side takes */
    static const char *const goodf[] = { "good-v2.apk", "good-v3.apk", "v1-only.apk", "utf16.apk", "major.apk", "v31-three.apk",
                                         "v31-ec-link.apk", "v31-rotated-v1.apk" };
    int accepted_bad = 0;
    for (size_t f = 0; f < sizeof goodf / sizeof *goodf; f++) {
        char p[256], why[256], ln[1024];
        snprintf(p, sizeof p, FX "apks/%s", goodf[f]);
        uint8_t *g = slurp(p, &n);
        uint8_t *m = malloc(n);
        ApkId id;
        for (size_t k = 0; k < n; k++)
            if (!apk_identity_mem(g, k, &id, why, sizeof why)) accepted_bad++;      /* a truncated APK never passes */
        for (size_t k = 0; k < n; k++) {
            memcpy(m, g, n);
            m[k] ^= (uint8_t)(1u << (k % 8));
            if (!apk_identity_mem(m, n, &id, why, sizeof why)) {
                int ln_n = apk_line(&id, ln, sizeof ln);
                if (ln_n < 2 || fdline_parse(ln, (size_t)ln_n - 1, &l)) accepted_bad++;
            }
        }
        for (int it = 0; it < 3000; it++) {
            memcpy(m, g, n);
            for (int e = 0; e < 4; e++) m[next() % n] = (uint8_t)next();
            if (!apk_identity_mem(m, n, &id, why, sizeof why)) {
                int ln_n = apk_line(&id, ln, sizeof ln);
                if (ln_n < 2 || fdline_parse(ln, (size_t)ln_n - 1, &l)) accepted_bad++;
            }
        }
        free(m);
        free(g);
    }
    CHECK("apk: truncations refused, mutations never make a bad line", accepted_bad == 0);

    /* apk_lineage alone: stand-in certificates (an EC key, no signature) linked with ECDSA SHA-256 (0x0201), a link
     * that isn't verified here: listed in chain, never in lineage */
    {
        uint8_t v[1024];
        ApkId li;
        char lw[256];
        enum { CERT = 32, NODE = 4 + 4 + 4 + CERT + 4 + 4 + 4 + 4 };
        for (int nodes = 1; nodes <= 10; nodes++) {
            size_t o = 0;
            v[o++] = 1; v[o++] = 0; v[o++] = 0; v[o++] = 0;
            for (int i = 0; i < nodes; i++) {
                static const uint8_t node_t[NODE] = {
                    NODE - 4, 0, 0, 0,                                         /* node */
                    4 + CERT + 4, 0, 0, 0,                                     /* signed data */
                    CERT, 0, 0, 0,                                             /* certificate: */
                    0x30, 0x1e, 0x30, 0x1c, 0x02, 0x01, 0,                     /*  tbs, serial (i) */
                    0x30, 0, 0x30, 0, 0x30, 0, 0x30, 0,                        /*  algorithm, issuer, validity, subject */
                    0x30, 0x0f, 0x30, 0x09, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01, 0x03, 0x02, 0, 0,
                    0x01, 0x02, 0, 0,                                          /* signed algorithm (the parent's) */
                    0x17, 0, 0, 0, 0x01, 0x02, 0, 0,                           /* flags, algorithm */
                    0, 0, 0, 0 };                                              /* signature */
                memcpy(v + o, node_t, sizeof node_t);
                v[o + 18] = (uint8_t)i;
                o += sizeof node_t;
            }
            const uint8_t *last = v + o - NODE + 12;                                /* the last certificate */
            int r = apk_lineage(v, o, last, CERT, &li, lw, sizeof lw);
            if (nodes <= 9) CHECK("lineage: up to 8 older certificates, unverified links: in chain, not in lineage",
                                  !r && li.nlineage == 0 && li.nchain == nodes - 1);
            else CHECK("lineage: over 8 older certificates refused", r == -1 && lw[0] && li.nchain == 0);
            if (nodes == 3) {
                uint8_t other[CERT];
                memcpy(other, last, CERT);
                other[6] = 7;
                CHECK("lineage: last certificate isn't the signer", apk_lineage(v, o, other, CERT, &li, lw, sizeof lw) == -1);
                v[4 + 2 * NODE + 18] = 9;                                           /* the last one gets a new serial */
                /* node 2's link algorithm (offset 52) and node 3's signed copy of it (offset 44), little-endian */
#define LINK_ALG(lo, hi) (v[4 + NODE + 52] = (lo), v[4 + NODE + 53] = (hi), v[4 + 2 * NODE + 44] = (lo), v[4 + 2 * NODE + 45] = (hi))
                LINK_ALG(0x99, 0x02);
                CHECK("lineage: an algorithm ID Android doesn't define",
                      apk_lineage(v, o, last, CERT, &li, lw, sizeof lw) == -1 && strstr(lw, "Android defines"));
                LINK_ALG(0x03, 0x01);                                               /* RSA PKCS#1 with an EC key */
                CHECK("lineage: an algorithm the parent's key can't make",
                      apk_lineage(v, o, last, CERT, &li, lw, sizeof lw) == -1 && strstr(lw, "Android defines"));
                LINK_ALG(0x01, 0x03);                                               /* DSA with an EC key */
                CHECK("lineage: DSA with an EC key", apk_lineage(v, o, last, CERT, &li, lw, sizeof lw) == -1);
                LINK_ALG(0x02, 0x02);                                               /* ECDSA SHA-512: fine */
                CHECK("lineage: back to ECDSA", !apk_lineage(v, o, last, CERT, &li, lw, sizeof lw) && li.nchain == 2 && !li.nlineage);
#undef LINK_ALG
                v[4 + 2 * NODE + 18] = 0;                                           /* the last one equals the first */
                CHECK("lineage: a certificate twice", apk_lineage(v, o, last, CERT, &li, lw, sizeof lw) == -1);
                CHECK("lineage: a truncated value", apk_lineage(v, o - 1, last, CERT, &li, lw, sizeof lw) == -1);
            }
        }
        CHECK("lineage: empty", apk_lineage(v, 4, v, 0, &li, lw, sizeof lw) == -1);
        CHECK("lineage: no version", apk_lineage(v, 3, v, 0, &li, lw, sizeof lw) == -1);
    }

    /* the manifest reader alone, on hostile buffers */
    ApkId id;
    char why[256];
    uint8_t tiny[8] = { 3, 0, 8, 0, 8, 0, 0, 0 };
    CHECK("axml: an empty document", apk_manifest(tiny, sizeof tiny, &id, why, sizeof why));
    uint8_t lie[16] = { 3, 0, 8, 0, 16, 0, 0, 0, 1, 0, 28, 0, 0xff, 0xff, 0xff, 0x7f };
    CHECK("axml: a chunk size past the end", apk_manifest(lie, sizeof lie, &id, why, sizeof why));
}

int main(void) {
    uint8_t fp[32], other[32];
    char hex[65];
    read_fp(FX "fingerprint.txt", fp, hex);
    read_fp(FX "other-fingerprint.txt", other, hex);
    test_inflate();
    test_real_jars();
    test_test_jars(fp, other);
    test_json();
    test_index();
    test_lines();
    test_mutations(fp);
    test_apk();
    printf("fdroid-test: %d ok, %d failed\n", oks, fails);
    return fails ? 1 : 0;
}
