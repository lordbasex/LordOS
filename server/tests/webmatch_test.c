/* webmatch_test.c — which saved login belongs to which page (src/vault/webmatch.c).
 *   webmatch-test                 its own cases and a fuzz pass (ASan and UBSan in the build)
 *   webmatch-test --pairs [list]  lines "saved<TAB>page" → "exact|site|-" (tests/webmatch_test.mjs runs match.js
 *                                 over the same); list: a public suffix list instead of the tests' own */
#include "../src/vault/webmatch.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n, bad;
#define OK(what, c) do { n++; if (!(c)) { bad++; printf("✗ %s (line %d)\n", what, __LINE__); } } while (0)

/* the suffixes the tests use, and enough of others for it to be taken as a list */
static char *list(size_t *len) {
    char *t = malloc(1 << 16);
    size_t o = (size_t)sprintf(t, "// ===BEGIN ICANN DOMAINS===\ncom\norg\nnet\ntest\nuk\nco.uk\nar\ncom.ar\nio\ndev\nbr\ncom.br\nco\n"
        "*.ck\n!www.ck\n\xe5\x85\xac\xe5\x8f\xb8.cn\ncn\n// ===END ICANN DOMAINS===\n// ===BEGIN PRIVATE DOMAINS===\ngithub.io\npages.dev\n");
    for (int i = 0; i < 1200; i++) o += (size_t)sprintf(t + o, "filler%d.zz\n", i);
    *len = o;
    return t;
}

static int cmp(const char *saved, const char *page) {
    WebAddr s, p;
    return web_saved(saved, &s) || web_origin(page, &p) ? 0 : web_compare(&s, &p);
}

static int pairs(const char *file) {
    size_t len;
    char *t;
    if (file) {
        FILE *f = fopen(file, "r");
        if (!f) return 2;
        t = malloc(WEB_PSL_MAX + 1);
        len = fread(t, 1, WEB_PSL_MAX, f);
        t[len] = 0;
        fclose(f);
    } else t = list(&len);
    if (web_psl_load(t, len)) { fprintf(stderr, "that list isn't taken\n"); return 2; }
    static char line[8192];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *tab = strchr(line, '\t');
        if (!tab) return 2;
        *tab = 0;
        const char *k = web_kind(cmp(line, tab + 1));
        puts(k[0] ? k : "-");
    }
    web_psl_drop();
    return 0;
}

static uint32_t rnd(void) { static uint32_t x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }

static int alike(const char *saved, const char *page) {
    WebAddr s, p;
    return web_saved(saved, &s) || web_origin(page, &p) ? -1 : web_alike(&s, &p);
}

/* the warning of LordOS's prompt; list: whether there is a suffix list */
static void near(int list) {
    static const struct { const char *saved, *page; int is; } t[] = {
        { "www.example.com", "https://www.example.com.entrar.test", 1 }, { "www.example.com", "https://example-com.test", 1 }, { "example.com", "https://login-example.com.evil.test", 1 },
        { "example.com", "https://examp1e.com", 1 }, { "example.com", "https://exmaple.com", 1 }, { "example.com", "https://examplee.com", 1 }, { "example.com", "https://xn--exmple-4nf.com", 1 },
        { "accounts.example.com", "https://example.com.test", 1 },
        /* the same site, or simply another */
        { "example.com", "https://example.com", 0 }, { "example.com", "https://mail.example.com", 0 }, { "login1.example.com", "https://login2.example.com", 0 }, { "example.com", "https://example.org", 0 },
        { "example.com", "https://other.com", 0 }, { "a.co.uk", "https://b.co.uk", 0 }, { "foo.com.ar", "https://bar.com.ar", 0 }, { "abc.com", "https://abd.com", 0 }, { "example.com", "https://myexample.company", 0 },
        { "192.168.1.1", "https://192.168.1.2", 0 }, { "localhost", "https://localhosts.test", 0 }, { "example.com", "https://xn--fiq228c.com", 0 },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) { int k = alike(t[i].saved, t[i].page); if (k != t[i].is) printf("  %s %s, list %d: %d\n", t[i].saved, t[i].page, list, k); OK("made to look alike", k == t[i].is); }
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--pairs")) return pairs(argc > 2 ? argv[2] : NULL);
    size_t len;
    char *t, out[300];

    /* without the list: the exact host, and nothing else */
    OK("no list: exact", cmp("example.com", "https://example.com") == WM_EXACT);
    OK("no list: no neighbours", cmp("https://a.example.com", "https://b.example.com") == WM_NONE);
    OK("no list: no site", !web_site("www.example.com") && !web_psl_ready());
    OK("an empty list isn't one", web_psl_load(calloc(1, 1), 0) == -1);
    t = strdup("// ===BEGIN ICANN DOMAINS===\ncom\n");
    OK("nor a short one", web_psl_load(t, strlen(t)) == -1);
    t = list(&len);
    memcpy(t + 3, "XXX", 3);
    OK("nor one without its header", web_psl_load(t, len) == -1);
    t = list(&len);
    t[len / 2] = 0;
    OK("nor one with a NUL inside", web_psl_load(t, len) == -1 && !web_psl_ready());
    t = list(&len);
    near(0);
    OK("the list", !web_psl_load(t, len) && web_psl_ready());
    near(1);

    /* what is registered */
#define SITE(h, w) do { const char *s = web_site(h); OK(h, w[0] ? s && !strcmp(s, w) : !s); } while (0)
    SITE("www.example.com", "example.com");
    SITE("example.com", "example.com");
    SITE("com", "");
    SITE("a.b.example.co.uk", "example.co.uk");
    SITE("co.uk", "");
    SITE("ana.github.io", "ana.github.io");
    SITE("github.io", "");
    SITE("x.y.ck", "x.y.ck");
    SITE("y.ck", "");
    SITE("www.ck", "www.ck");
    SITE("a.www.ck", "www.ck");
    SITE("shop.xn--55qx5d.cn", "shop.xn--55qx5d.cn");
    SITE("xn--55qx5d.cn", "");
    SITE("intranet", "");
    SITE("pc.unknown", "");

    /* xn-- : RFC 3492's own samples, and the letters of the look-alikes */
#define PUNY(u, a) OK(a, web_puny(u, strlen(u), out, sizeof out) == (int)strlen(a) && !strcmp(out, a))
    PUNY("\xe4\xbb\x96\xe4\xbb\xac\xe4\xb8\xba\xe4\xbb\x80\xe4\xb9\x88\xe4\xb8\x8d\xe8\xaf\xb4\xe4\xb8\xad\xe6\x96\x87", "xn--ihqwcrb4cv8a8dqg056pqjye");
    PUNY("3\xe5\xb9\xb4" "b\xe7\xb5\x84\xe9\x87\x91\xe5\x85\xab\xe5\x85\x88\xe7\x94\x9f", "xn--3b-ww4c5e180e575a65lsy2b");
    PUNY("b\xc3\xbc" "cher", "xn--bcher-kva");
    PUNY("plain", "plain");
    OK("not UTF-8", web_puny("a\xff", 2, out, sizeof out) == -1);
    OK("overlong", web_puny("\xc0\xae", 2, out, sizeof out) == -1);
    OK("no room", web_puny("b\xc3\xbc" "cher", 7, out, 8) == -1);

    /* the origin: only as a browser writes it */
    WebAddr a;
    static const char *const good[] = { "https://example.com", "https://example.com:8443", "https://localhost:3000", "https://127.0.0.1", "https://[::1]:8080",
        "https://app.localhost", "https://[2001:db8::1]", "https://xn--exmple-cua.com", "https://192.168.1.1", "https://a_b.example.com" };
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) { OK(good[i], !web_origin(good[i], &a)); web_text(&a, out); OK("and back", !strcmp(out, good[i])); }
    static const char *const no[] = { "", "null", "example.com", "http://example.com", "http://192.168.1.1", "http://router.lan", "https://", "https://example.com/", "https://Example.com", "https://example.com.",
        "https://.example.com", "https://a..b", "https://user@example.com", "https://example.com:", "https://example.com:0", "https://example.com:443", "https://example.com:99999",
        "https://example.com:080", "https://example.com ", " https://example.com", "https://1", "https://0x7f.1", "https://127.1", "https://1.2.3.256", "https://01.2.3.4", "https://ex\xc3\xa4mple.com",
        "http://localhost", "http://localhost:3000", "http://127.0.0.1", "http://[::1]:8080", "http://app.localhost", "http://127.0.0.1.evil.test", "http://localhost.evil.test", "http://notlocalhost", "https://[::1", "https://[zz]", "https://[1]", "https://example.com\n", "https://a%2eb", "file:///x", "ftp://example.com", "moz-extension://abc" };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) OK(no[i], web_origin(no[i], &a) == -1);
    char big[600];
    memset(big, 'a', sizeof big);
    memcpy(big, "https://", 8);
    big[599] = 0;
    OK("long", web_origin(big, &a) == -1 && web_saved(big, &a) == -1);

    /* fuzz: no crash, and what is taken is a plain name that reads back the same */
    static const char bits[] = "abc.-_:/@%[]?#\\ 019xn--\xc3\xa4\xff\xe5httpslocalhost";
    long taken = 0;
    for (int i = 0; i < 400000; i++) {
        char s[80];
        int k = 0, m = (int)(rnd() % 60);
        if (rnd() % 2) k = sprintf(s, "%s", rnd() % 3 ? "https://" : "http://");
        for (; k < m; k++) s[k] = bits[rnd() % (sizeof bits - 1)];
        s[k] = 0;
        if (!web_origin(s, &a)) {
            taken++;
            web_text(&a, out);
            if (strcmp(out, s)) { OK("an origin reads back the same", 0); break; }
            if (web_compare(&a, &a) != WM_EXACT) { OK("it is itself", 0); break; }
        }
        if (!web_saved(s, &a)) {
            web_text(&a, out);
            WebAddr b;
            if (a.https && web_origin(out, &b)) { printf("%s → %s\n", s, out); OK("a saved address is an origin", 0); break; }
            web_site(a.host);
        }
    }
    OK("the fuzz took some", taken > 100);
    for (int i = 0; i < 300; i++) {                 /* a damaged list: taken or not, never read outside */
        t = list(&len);
        for (int k = 0; k < 40; k++) t[rnd() % len] = (char)rnd();
        size_t cut = rnd() % 2 ? len : rnd() % len;
        t[cut] = 0;
        web_psl_load(t, cut);
        web_site("a.b.example.co.uk");
    }
    web_psl_drop();
    printf("%s webmatch: %d checks, %d failed\n", bad ? "✗" : "✓", n, bad);
    return bad != 0;
}
