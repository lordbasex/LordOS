/* webpw_test.c — the pure parts of the browser connector (src/webpw): what a browser may write (its own cases and a fuzz pass),
 * how often it may ask, the six digits, and what is read of its process. ASan and UBSan in the build. */
#include "../src/webpw/wpwire.h"
#include "../src/webpw/wpgate.h"
#include "../src/webpw/wppeer.h"
#include "../src/webpw/wplinks.h"
#include "../src/webpw/wpext.h"
#include "../src/webpw/wpone.h"
#include "../src/sec/json.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n, bad;
#define OK(what, c) do { n++; if (!(c)) { bad++; printf("✗ %s (line %d)\n", what, __LINE__); } } while (0)

#define K64 "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define I32 "0123456789abcdef0123456789abcdef"

static WpReq R;
static int P(const char *s) {
    /* exactly its bytes, so that reading one more is seen */
    size_t l = strlen(s);
    char *b = malloc(l ? l : 1);
    memcpy(b, s, l);
    int k = wp_parse(b, l, &R);
    free(b);
    return k;
}
static int blank(void) { static const WpReq z; return !memcmp(&R, &z, sizeof z); }

static void wire(void) {
    OK("hello alone", !P("{\"v\":2,\"op\":\"hello\"}") && R.op == WP_HELLO && !R.key[0] && !strcmp(R.vault, "main"));
    OK("hello with a key", !P(" { \"op\" : \"hello\" , \"key\":\"" K64 "\",\"v\":2 } ") && !strcmp(R.key, K64));
    OK("unlock: with the browser's key when it has one", !P("{\"v\":2,\"op\":\"unlock\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\"}") && !strcmp(R.key, K64) && !P("{\"v\":2,\"op\":\"unlock\"}") && !R.key[0]);
    OK("another vault's id is kept", !P("{\"v\":2,\"op\":\"hello\",\"vault\":\"" I32 "\"}") && !strcmp(R.vault, I32));
    OK("fill", !P("{\"v\":2,\"op\":\"fill\",\"key\":\"" K64 "\",\"origin\":\"https://www.example.com\",\"id\":\"" I32 "\",\"user\":\"ana\\u00f1\\ud83d\\ude00\",\"host\":\"www.example.com\",\"what\":\"login\"}") &&
        R.op == WP_FILL && !strcmp(R.user, "anañ😀") && !strcmp(R.what, "login"));
    OK("an empty user is one", !P("{\"v\":2,\"op\":\"copy\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"id\":\"" I32 "\",\"user\":\"\",\"host\":\"a.test\"}") && R.op == WP_COPY);
    OK("lock", !P("{\"v\":2,\"op\":\"lock\",\"key\":\"" K64 "\"}") && R.op == WP_LOCK);
    OK("never, off", !P("{\"v\":2,\"op\":\"never\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"on\":false}") && !R.on);
    OK("the old version is told apart", P("{\"v\":1,\"op\":\"hello\"}") == WP_OLD && blank());
    static const char *const no[] = {
        "", "{", "{}", "[]", "null", "{\"v\":2}", "{\"op\":\"hello\"}", "{\"v\":2,\"op\":\"hello\"} x", "{\"v\":2,\"op\":\"hello\",}", "{\"v\":2,\"op\":\"\"}",
        "{\"v\":2,\"op\":\"list\"}", "{\"v\":2,\"op\":\"reveal\"}", "{\"v\":2,\"op\":\"web-list\"}", "{\"v\":2,\"op\":\"fill\"}", "{\"v\":\"2\",\"op\":\"hello\"}", "{\"v\":2.0,\"op\":\"hello\"}",
        "{\"v\":2,\"v\":2,\"op\":\"hello\"}",                                           /* twice */
        "{\"v\":2,\"op\":\"hello\",\"id\":\"" I32 "\"}",                               /* not of this op */
        "{\"v\":2,\"op\":\"hello\",\"more\":1}", "{\"v\":2,\"op\":\"hello\",\"vault\":\"\"}", "{\"v\":2,\"op\":\"hello\",\"vault\":7}",
        "{\"v\":2,\"op\":\"hello\",\"key\":\"" I32 "\"}", "{\"v\":2,\"op\":\"hello\",\"key\":\"" K64 "0\"}",
        "{\"v\":2,\"op\":\"hello\",\"key\":\"A123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}",
        "{\"v\":2,\"op\":\"code\",\"pair\":\"" I32 "\",\"code\":\"12345\"}", "{\"v\":2,\"op\":\"code\",\"pair\":\"" I32 "\",\"code\":\"12345a\"}", "{\"v\":2,\"op\":\"code\",\"pair\":\"" I32 "\",\"code\":\"1234567\"}",
        "{\"v\":2,\"op\":\"pick\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"what\":\"all\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"a\",\"password\":\"\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"a\\u0000b\",\"password\":\"x\"}",    /* what comes after a NUL would be lost */
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"\\ud83d\",\"password\":\"x\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"\\ude00\",\"password\":\"x\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"\xc0\x80\",\"password\":\"x\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"\xed\xa0\x80\",\"password\":\"x\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"a\nb\",\"password\":\"x\"}",
        "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"\\x\",\"password\":\"x\"}",
    };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) { int k = P(no[i]); if (k != WP_BAD || !blank()) printf("  %s\n", no[i]); OK("refused, and nothing of it left", k == WP_BAD && blank()); }
    char *b = malloc(2 * WP_MAX);
    int h = sprintf(b, "{\"v\":2,\"op\":\"check\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"a\",\"password\":\"");
    memset(b + h, 'p', 4097);
    strcpy(b + h + 4096, "\"}");
    OK("the longest password", !P(b) && strlen(R.password) == 4096);
    strcpy(b + h + 4096, "p\"}");
    OK("a longer one isn't cut: it is refused", P(b) == WP_BAD && blank());
    memset(b, ' ', 2 * WP_MAX);
    memcpy(b, "{\"v\":2,\"op\":\"hello\"}", 20);
    b[WP_MAX + 1] = 0;
    OK("too long as a whole", P(b) == WP_BAD);

    /* a control letter, quotes and backslashes reach lord-vault as the same text and can't leave their string */
    P("{\"v\":2,\"op\":\"save\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"a\\\",\\\"op\\\":\\\"reveal\\\\\",\"password\":\"\\n\\u0001x\"}");
    size_t l = wp_vault(&R, "web-save", "koup", ",\"id\":\"1\"", b, WP_MAX);
    OK("lord-vault's question", l == strlen(b) && !strcmp(b, "{\"op\":\"web-save\",\"v\":\"main\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"user\":\"a\\\",\\\"op\\\":\\\"reveal\\\\\",\"password\":\"\\u000a\\u0001x\",\"id\":\"1\"}"));
    int cut = 0;
    for (size_t c = 1; c <= l; c++) { char *t = malloc(c); if (wp_vault(&R, "web-save", "koup", ",\"id\":\"1\"", t, c)) cut++; free(t); }
    OK("one that doesn't fit isn't sent", !cut && wp_vault(&R, "web-save", "koup", ",\"id\":\"1\"", b, l + 1) == l);
    wp_wipe(&R);
    OK("wiped", blank());

    char e[48], a1[] = "{\"ok\":true,\"state\":\"ready\"}", a2[] = "{\"ok\":true}", a3[] = "{\"error\":\"too-many\"}", a4[] = "{\"error\":\"a very long text that isn't one of the codes at all\"}", a5[] = "";
    OK("an answer", !strcmp(wp_answer(a1, strlen(a1), e, sizeof e), "{\"state\":\"ready\"}") && !strcmp(wp_answer(a2, strlen(a2), e, sizeof e), "{}"));
    OK("an error", !wp_answer(a3, strlen(a3), e, sizeof e) && !strcmp(e, "too-many") && !wp_answer(a4, strlen(a4), e, sizeof e) && !strcmp(e, "failed") && !wp_answer(a5, 0, e, sizeof e));
    char o[16];
    int secs;
    OK("a copy", wp_copy("{\"seconds\":30,\"password\":\"a\\\"b\"}", o, sizeof o, &secs) == 3 && secs == 30 && !strcmp(o, "a\"b"));
    OK("not a copy", wp_copy("{\"password\":\"a\"}", o, sizeof o, &secs) < 0 && wp_copy("{\"seconds\":0,\"password\":\"a\"}", o, sizeof o, &secs) < 0 && wp_copy("{\"seconds\":9999,\"password\":\"a\"}", o, sizeof o, &secs) < 0 &&
        wp_copy("{\"seconds\":30,\"password\":\"\"}", o, sizeof o, &secs) < 0 && wp_copy("{\"seconds\":30,\"password\":\"0123456789abcdef\"}", o, sizeof o, &secs) < 0 && !o[0]);

    /* anything at all: no crash, and what is accepted means the same once written again */
    static const char *const bits[] = { "{", "}", "\"v\":2", "\"op\":\"", "hello\"", "fill\"", "save\"", "\"key\":\"" K64 "\"", "\"origin\":\"https://a.test\"", "\"id\":\"" I32 "\"", "\"user\":\"", "\\u00", "\\ud83d", "\\ude00", "\"", ",", ":",
        "\"password\":\"x\"", "\"on\":true", "\"what\":\"code\"", "\"host\":\"a\"", "\\", "\xc3\xb1", "\xf0\x9f", " ", "\"code\":\"123456\"", "\"pair\":\"" I32 "\"", "\"vault\":\"main\"", "0", "\x01" };
    uint32_t s = 20261228;
#define RND() (s ^= s << 13, s ^= s >> 17, s ^= s << 5)
    int yes = 0;
    for (int i = 0; i < 600000; i++) {
        size_t at = 0;
        if (i % 3) at = (size_t)sprintf(b, "{\"v\":2,\"op\":\"%s\"", i % 2 ? "save\",\"key\":\"" K64 "\",\"origin\":\"https://a.test\",\"password\":\"x\",\"user\":\"u" : "hello");
        for (int k = (int)(RND() % 10); k > 0; k--) { const char *t = bits[RND() % (sizeof bits / sizeof *bits)]; memcpy(b + at, t, strlen(t)); at += strlen(t); }
        if (i % 3 && RND() % 2) b[at++] = '}';
        if (at && RND() % 3 == 0) { size_t w = RND() % at; b[w] = (char)RND(); }
        char *t = malloc(at ? at : 1);
        memcpy(t, b, at);
        if (!wp_parse(t, at, &R)) {
            WpReq q;
            yes++;
            char w[WP_MAX];
            size_t m = wp_vault(&R, "x", R.op == WP_SAVE ? "koup" : "k", "", w, sizeof w);
            OK("written again", m > 0);
            if (R.op == WP_SAVE) {
                char *c = malloc(m + 64);
                int z = sprintf(c, "{\"v\":2,\"op\":\"save\"%s", w + strlen("{\"op\":\"x\",\"v\":\"main\""));
                if (wp_parse(c, (size_t)z, &q) || strcmp(q.user, R.user) || strcmp(q.password, R.password)) OK("the same", 0);
                free(c);
            }
        } else if (!blank()) OK("nothing left of a refused one", 0);
        free(t);
    }
    OK("the fuzz pass had good ones too", yes > 1000);
    free(b);
}

static void gate(void) {
    WpGate g;
    uint8_t rnd[24];
    memset(&g, 0, sizeof g);
    for (int i = 0; i < 24; i++) rnd[i] = (uint8_t)(i * 37 + 1);
    static const int most[WG_KINDS] = { WG_PROMPTS, WG_PAIRS, WG_UNLOCKS, WG_OPENS, WG_COPIES, WG_LOCKS };
    for (int k = 0; k < WG_KINDS; k++) {
        int got = 0;
        for (int i = 0; i < 100; i++) got += wg_take(&g, k, 1000 + i);
        OK("so many in ten minutes and no more", got == most[k]);
        OK("one more when the first is ten minutes old", wg_take(&g, k, 1000 + WG_SPAN) && !wg_take(&g, k, 1000 + WG_SPAN));
    }
    /* in any stretch of ten minutes, whatever the times */
    memset(&g, 0, sizeof g);
    double t = 5000, when[4000];
    int c = 0, over = 0;
    for (int i = 0; i < 4000; i++) { t += (i * 7919) % 97; if (wg_take(&g, WG_PROMPT, t)) { when[c++] = t; if (c > WG_PROMPTS && t - when[c - 1 - WG_PROMPTS] < WG_SPAN) over++; } }
    OK("never more in any ten minutes", c > 100 && !over);
    int asks = 0;
    memset(&g, 0, sizeof g);
    for (int i = 0; i < 1000; i++) asks += wg_ask(&g, 70000 + i * 0.01, "Chromium") > 0;
    OK("messages of a minute, of one browser", asks == WG_BROWSER && wg_ask(&g, 70061, "Chromium"));
    memset(&g, 0, sizeof g);
    for (int i = asks = 0; i < 1000; i++) asks += wg_ask(&g, 70000 + i * 0.01, "Chromium") > 0;
    int fox = 0;
    for (int i = 0; i < 200; i++) fox += wg_ask(&g, 70010, "Firefox") > 0;
    OK("another browser still has its own", asks == WG_BROWSER && fox == 200);
    for (int i = 0; i < 4000; i++) asks += wg_ask(&g, 70011 + i * 0.001, i & 1 ? "A" : "B") > 0;
    OK("and all of them no more than so many", asks + fox == WG_ASKS);
    memset(&g, 0, sizeof g);
    int noisy = 0, quiet = 0;
    for (int i = 0; i < 1000; i++) noisy += wg_site(&g, 70000 + i * 0.01, "k1", "https://noisy.test") > 0;
    for (int i = 0; i < 20; i++) quiet += wg_site(&g, 70011, "k1", "https://www.example.com") > 0;
    OK("a page with a lot to say uses up its own", noisy == WG_SITE && quiet == 20);
    OK("in that browser only", wg_site(&g, 70011, "k2", "https://noisy.test") && !wg_site(&g, 70011, "k1", "https://noisy.test"));
    OK("for that minute", wg_site(&g, 70061, "k1", "https://noisy.test"));
    int all = 0;
    for (int i = 0; i < 500; i++) { char o[40]; snprintf(o, sizeof o, "https://s%d.test", i); all += wg_site(&g, 70062 + i * 0.01, "k1", o) > 0; }
    OK("more sites than are counted: each has its answer", all == 500);

    memset(&g, 0, sizeof g);
    OK("no digits, no code", wg_code(&g, 10, "", "") == -1 && wg_code(&g, 10, I32, "000000") == -1);
    OK("six digits", !wg_pair(&g, 10, rnd) && strlen(g.code) == 6 && strspn(g.code, "0123456789") == 6 && strlen(g.pair) == 32);
    OK("one at a time", wg_pair(&g, 11, rnd) == -1);
    char pair[33], code[7], wrong[7];
    memcpy(pair, g.pair, 33); memcpy(code, g.code, 7); memcpy(wrong, code, 7);
    wrong[5] = wrong[5] == '0' ? '1' : '0';
    OK("another pairing's number doesn't use a try", wg_code(&g, 12, I32, code) == -1 && g.tries == WG_TRIES);
    OK("a wrong one, and then the right one", !wg_code(&g, 12, pair, wrong) && wg_code(&g, 13, pair, code) == 1 && !g.code[0]);
    OK("used up", wg_code(&g, 13, pair, code) == -1);
    OK("another", !wg_pair(&g, 20, rnd));
    OK("three wrong ones end it", !wg_code(&g, 21, g.pair, wrong) && !wg_code(&g, 21, g.pair, wrong) && wg_code(&g, 21, pair, wrong) == -1 && wg_code(&g, 21, pair, code) == -1);
    OK("two minutes end it", !wg_pair(&g, 30, rnd) && wg_live(&g, 149.9) && !wg_live(&g, 150) && wg_code(&g, 150, pair, code) == -1 && !g.code[0]);
}

static void peer(void) {
#define A(s) s, (long)(sizeof s)            /* (with the last NUL: the array's own) */
    static const char ff[] = "/usr/lib/lordos/bin/lord-pwproxy\0/usr/lib/mozilla/native-messaging-hosts/org.lordos.passwords.json\0passwords@lordos.org";
    static const char ff2[] = "/usr/lib/lordos/bin/lord-pwproxy\0/x.json\0other@example.org";
    static const char cr[] = "/usr/lib/lordos/bin/lord-pwproxy\0chrome-extension://abcdefghijklmnopabcdefghijklmnop/";
    static const char cr2[] = "/usr/lib/lordos/bin/lord-pwproxy\0chrome-extension://abcdefghijklmnopabcdefghijklmnop.evil/";
    static const char id[] = "abcdefghijklmnopabcdefghijklmnop";
    OK("Firefox's", wppeer_args(A(ff), 'f', "passwords@lordos.org") && !wppeer_args(A(ff2), 'f', "passwords@lordos.org"));
    OK("Chromium's", wppeer_args(A(cr), 'c', id) && !wppeer_args(A(cr2), 'c', id));
    OK("one browser's way isn't the other's", !wppeer_args(A(ff), 'c', "passwords@lordos.org") && !wppeer_args(A(cr), 'f', id));
    OK("no id made yet: no Chromium", !wppeer_args(A(cr), 'c', "") && !wppeer_args(A(ff), 'f', ""));
    OK("cut, or empty", !wppeer_args(ff, (long)sizeof ff - 1, 'f', "passwords@lordos.org") && !wppeer_args("", 0, 'f', "x") && !wppeer_args(NULL, -1, 'f', "x"));
    OK("nobody's arguments", !wppeer_args(A("lord-pwproxy"), 'f', "passwords@lordos.org") && !wppeer_args(A("lord-pwproxy"), 'c', id));
    static const char st[] = "Name:\tPPid: 7\nUmask:\t0022\nPPid:\t4242\nTracerPid:\t0\n";
    OK("status", wppeer_status(st, "PPid") == 4242 && !wppeer_status(st, "TracerPid") && wppeer_status(st, "Pid") == -1 && wppeer_status("PPid:\tx\n", "PPid") == -1 && wppeer_status("", "PPid") == -1);
    uint32_t s = 7;
    for (int i = 0; i < 200000; i++) {
        long l = RND() % 60;
        char *t = malloc((size_t)l + 1);
        for (long k = 0; k < l; k++) t[k] = (char)(RND() % 4 ? "PPid:\t\n019-/ chrome-extension"[RND() % 27] : 0);
        t[l] = 0;
        if (l) t[l - 1] = RND() % 2 ? 0 : t[l - 1];
        wppeer_status(t, "PPid");
        if (wppeer_args(t, l, i % 2 ? 'c' : 'f', id)) OK("by chance", 0);
        free(t);
    }
}

/* ---- a vault's answer (wpone.h) ---- */
#define E1 "11111111111111111111111111111111"
#define E2 "22222222222222222222222222222222"
#define ROW(id, u, k) "{\"id\":\"" id "\",\"title\":\"T\",\"user\":\"" u "\",\"host\":\"a.test\",\"kind\":\"" k "\",\"code\":false}"
#define BR "0123456789abcdef"
#define AT "https://a.test"
static WvMem M;
static WvRep rep(const char *s) { return (WvRep){ s, s ? strlen(s) : 0 }; }
static int json_whole(const char *s, size_t l) { JDoc d; if (json_parse_depth(s, l, &d, NULL, 0, 6)) return 0; json_free(&d); return 1; }

static unsigned next(unsigned *s) { *s = *s * 1103515245u + 12345u; return (*s >> 16) & 0x7fff; }
static void one(void) {
    static char o[60000], q[60100];
    char eid[33], has[WV_HAS][17];
    int empty = 0;
    WvRep p;
    size_t l;
    memset(&M, 0, sizeof M);
    /* a yes is of a browser, a vault, an opening, an item and a site */
    wv_yes(&M, BR, 3, 5, E1, AT);
    OK("said", wv_said(&M, BR, 3, 5, E1, AT) && wv_said(&M, BR, 3, 5, NULL, AT));
    OK("and no more than that", !wv_said(&M, "fedcba9876543210", 3, 5, E1, AT) && !wv_said(&M, BR, 4, 5, E1, AT) && !wv_said(&M, BR, 3, 6, E1, AT) && !wv_said(&M, BR, 3, 5, E2, AT) && !wv_said(&M, BR, 3, 5, E1, "https://b.test"));
    const WvWho w = { &M, BR, AT, 3, 5 }, other = { &M, BR, AT, 0, 5 }, later = { &M, BR, AT, 3, 6 }, there = { &M, BR, "https://b.test", 3, 5 };
    p = rep("{\"ok\":true,\"state\":\"allowed\",\"logins\":[" ROW(E2, "malo", "exact") "," ROW(E1, "bien", "exact") "]}");
    l = wv_logins(&p, &w, o, sizeof o);
    OK("only what the person said yes to is told", l && json_whole(o, l) && strstr(o, "bien") && !strstr(o, "malo") && !strstr(o, "vault"));
    OK("not in another vault, another opening nor another site", wv_logins(&p, &other, o, sizeof o) && !strcmp(o, "{\"state\":\"ask\"}") && wv_logins(&p, &later, o, sizeof o) && !strcmp(o, "{\"state\":\"ask\"}") && wv_logins(&p, &there, o, sizeof o) && !strcmp(o, "{\"state\":\"ask\"}"));
    p = rep("{\"ok\":true,\"state\":\"ready\"}");
    OK("hello", wv_hello(&p) == 'r' && wv_ok(&p));
    static const char *const no_hello[] = { "", "{}", "[]", "{\"ok\":true}", "{\"state\":\"ready\"}", "{\"ok\":false,\"state\":\"ready\"}", "{\"ok\":\"true\",\"state\":\"ready\"}", "{\"ok\":true,\"state\":\"ready\"} x",
        "{\"ok\":true,\"state\":\"pair\",\"state\":\"ready\"}", "{\"ok\":true,\"x\":{\"state\":\"ready\"}}", "{\"ok\":true,\"x\":\"\\\"state\\\":\\\"ready\\\"\"}", "{\"ok\":true,\"state\":\"READY\"}", "{\"ok\":true,\"state\":[\"ready\"]}" };
    for (size_t i = 0; i < sizeof no_hello / sizeof *no_hello; i++) { p = rep(no_hello[i]); OK(no_hello[i], wv_hello(&p) != 'r'); }
    p = rep("{\"error\":\"your password is hunter2\"}"); OK("an error of its own making", !strcmp(wv_error(&p), "failed"));
    p = rep("{\"error\":\"ask\"}"); OK("a known one", !strcmp(wv_error(&p), "ask"));
    /* which browsers it has: said only by a list read whole */
    p = rep("{\"ok\":true,\"whole\":true,\"has\":[\"" BR "\",\"fedcba9876543210\"]}");
    OK("the browsers it has", wv_has(&p, has) == 2 && !strcmp(has[0], BR) && !strcmp(has[1], "fedcba9876543210"));
    p = rep("{\"ok\":true,\"whole\":true,\"has\":[]}"); OK("none", wv_has(&p, has) == 0);
    static const char *const no_has[] = { "", "{}", "{\"error\":\"locked\"}", "{\"ok\":true,\"has\":[]}", "{\"ok\":true,\"whole\":false,\"has\":[]}", "{\"ok\":true,\"whole\":\"true\",\"has\":[]}", "{\"ok\":true,\"whole\":true}", "{\"ok\":true,\"whole\":true,\"has\":{}}",
        "{\"ok\":true,\"whole\":true,\"has\":[1]}", "{\"ok\":true,\"whole\":true,\"has\":[\"" BR "\",\"X\"]}", "{\"ok\":true,\"whole\":true,\"has\":[\"" K64 "\"]}", "{\"whole\":true,\"has\":[]}", "{\"ok\":true,\"whole\":true,\"has\":[" };
    for (size_t i = 0; i < sizeof no_has / sizeof *no_has; i++) { p = rep(no_has[i]); OK(no_has[i], wv_has(&p, has) == -1); }
    l = (size_t)snprintf(q, sizeof q, "{\"ok\":true,\"whole\":true,\"has\":[");
    for (int i = 0; i <= WV_HAS; i++) l += (size_t)snprintf(q + l, sizeof q - l, "%s\"%016x\"", i ? "," : "", i);
    snprintf(q + l, sizeof q - l, "]}"); p = rep(q); OK("more than there can be", wv_has(&p, has) == -1);
    /* rows that aren't whole, or are too long */
    static const char *const bad_rows[] = { "{}", "1", "null", "\"x\"", ROW("x", "malo", "exact"), ROW(E2, "malo", "otro"), "{\"id\":\"" E2 "\",\"user\":\"malo\",\"kind\":\"exact\"}", "{\"id\":\"" E2 "\",\"user\":7,\"host\":\"a\",\"kind\":\"exact\"}" };
    for (size_t i = 0; i < sizeof bad_rows / sizeof *bad_rows; i++) {
        snprintf(q, sizeof q, "{\"ok\":true,\"logins\":[%s," ROW(E1, "bien", "site") "]}", bad_rows[i]);
        p = rep(q);
        l = wv_offer(&p, 0, o + 1, sizeof o - 2, &empty);
        o[0] = '{'; strcpy(o + 1 + l, "}");
        OK(bad_rows[i], l && json_whole(o, l + 2) && strstr(o, "bien") && !strstr(o, "malo") && !empty);
    }
    p = rep("{\"ok\":true,\"logins\":[{\"id\":\"" E1 "\",\"title\":\"a\\u202eb\\nc\\u200b\",\"user\":\"u\",\"host\":\"h\",\"kind\":\"exact\",\"vault\":0,\"x\":\"malo\"}],\"near\":{\"host\":\"z\"}}");
    l = wv_offer(&p, 0, o, sizeof o, &empty);
    OK("the text is plain, and nothing else comes with it", l && strstr(o, "\"title\":\"abc\"") && !strstr(o, "vault") && !strstr(o, "malo") && !strstr(o, "near"));
    p = rep("{\"ok\":true,\"status\":\"same\"}");
    l = wv_check(&p, &w, o, sizeof o); OK("the same, once there was a yes", l && !strcmp(o, "{\"status\":\"same\"}"));
    l = wv_check(&p, &there, o, sizeof o); OK("never without it", l && !strcmp(o, "{\"status\":\"ask\"}"));
    l = wv_look(&p, o, sizeof o, &empty); OK("same, with nothing to show, is a new one", l && !empty && strstr(o, "\"new\""));
    p = rep("{\"ok\":true,\"status\":\"never\"}");
    l = wv_check(&p, &there, o, sizeof o); OK("never here", l && !strcmp(o, "{\"status\":\"never\"}"));
    p = rep(NULL);
    OK("no answer: nothing", wv_logins(&p, &w, o, sizeof o) && !strcmp(o, "{\"state\":\"ask\"}") && !wv_hello(&p) && !wv_ok(&p) && wv_has(&p, has) == -1);
    OK("in a small place, nothing", !wv_site(&p, &w, o, 10));

    /* any bytes: what comes out is always whole JSON, or nothing */
    static const char seed[] = "{\"ok\":true,\"state\":\"allowed\",\"status\":\"same\",\"whole\":true,\"has\":[\"" BR "\"],\"never\":false,\"each\":true,\"id\":\"" E1 "\",\"login\":" ROW(E1, "ana\\u202e", "exact") ",\"logins\":[" ROW(E1, "a\\\"b", "exact") "," ROW(E2, "\\u00f1\xc3\xb1", "site") "],\"matches\":[" ROW(E1, "x", "exact") "],\"near\":{\"host\":\"z.test\"}}";
    unsigned s = 12345;
    for (int k = 0; k < 60000; k++) {
        size_t sl = sizeof seed - 1, cap = next(&s) % 4 ? sizeof o - 2 : next(&s) % 700 + 1;
        char *b = malloc(sl + 1);
        memcpy(b, seed, sl + 1);
        for (unsigned c = next(&s) % 5; c; c--) b[next(&s) % sl] = (char)(next(&s) % 3 ? (unsigned)"{}[]\",:\\0u"[next(&s) % 10] : next(&s));
        p = (WvRep){ b, next(&s) % 5 ? sl : next(&s) % sl };
        size_t r = wv_site(&p, &w, o, cap);
        int fine = !r || json_whole(o, r);
        r = wv_logins(&p, &w, o, cap); fine &= !r || json_whole(o, r);
        r = wv_check(&p, &w, o, cap);  fine &= !r || json_whole(o, r);
        r = wv_one(&p, E1, o, cap);    fine &= !r || json_whole(o, r);
        r = wv_offer(&p, k & 1, o + 1, cap, &empty); if (r) { o[0] = '{'; strcpy(o + 1 + r, "}"); fine &= json_whole(o, r + 2); }
        r = wv_look(&p, o + 1, cap, &empty); if (r) { o[0] = '{'; strcpy(o + 1 + r, "}"); fine &= json_whole(o, r + 2); }
        int h = wv_has(&p, has);
        for (int i = 0; i < h; i++) fine &= strlen(has[i]) == 16 && strspn(has[i], "0123456789abcdef") == 16;
        wv_hello(&p); wv_error(&p); wv_id(&p, eid);
        if (!fine) { OK("whole JSON", 0); printf("  %d\n", k); }
        free(b);
        if (bad > 20) return;
    }
    n++;
}

/* ---- which vault each browser uses (wplinks.h) ---- */
#define MK1 "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define MK2 "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
#define H1 K64
#define H2 "ffffffff89abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define TOP "lordos-browsers 2\nmain " MK1 " lvault\n"
#define L1 "link " H1 " " MK1 " 1700000000 google-chrome Chrome\n"
#define L2 "link " H2 " " MK2 " 1700000001 firefox-esr Firefox de casa\n"
/* as it was written before it had the program: read, and never written again */
#define TOP1 "lordos-browsers 1\nmain " MK1 " lvault\n"
#define OLD1 "link " H1 " " MK1 " 1700000000 chromium de casa\n"
static WLinks W;
static int lp(const char *s) { return wl_parse(&W, s, strlen(s)); }
static void same_text(const char *s) { char b[WL_TEXT]; int k = lp(s) ? -1 : wl_text(&W, b, sizeof b); OK("read and written the same", k == (int)strlen(s) && !strcmp(b, s)); }
static void links(void) {
    static const WLinks none;
    char nm[WL_NAME], h[65], mk[1][33] = { MK2 };
    same_text(TOP L1 L2 "end\n");
    OK("each with its vault", W.n == 2 && !strcmp(wl_find(&W, H1)->mark, MK1) && !strcmp(wl_find(&W, "ffffffff89abcdef")->name, "Firefox de casa") && wl_find(&W, H2)->at == 1700000001);
    OK("by all of its hash, or by its number alone", !wl_find(&W, "0123456789abcdef0") && !wl_find(&W, "0123") && !wl_find(&W, "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdee"));
    same_text(TOP "end\n");
    same_text("lordos-browsers 2\nmain - -\nend\n");
    same_text(TOP "link " H1 " gone 1 chromium A\nlink " H2 " removed 2 - B\nend\n");
    OK("no longer linked, and why", !wl_find(&W, H1) && !strcmp(wl_line(&W, H1)->end, "gone") && !strcmp(wl_line(&W, H2)->end, "removed"));
    static const char *const no[] = { "", "x", "lordos-browsers 1\n", "lordos-browsers 1\nend\n", "lordos-browsers 3\nmain - -\nend\n", TOP, TOP L1, TOP L1 "end", TOP L1 "end\nx", TOP L1 "end\n\n", "lordos-browsers 1\n" L1 "end\n", TOP TOP "end\n", TOP L1 L1 "end\n",
        TOP "link " H1 " " MK2 " 1 chromium A\n" L1 "end\n", TOP "link 0123456789abcdef " MK1 " 1 chromium A\nend\n", TOP "link " H1 " MK 1 chromium A\nend\n", TOP "link " H1 "  1 chromium A\nend\n", TOP "link " H1 " " MK1 " -1 chromium A\nend\n", TOP "link " H1 " " MK1 " x chromium A\nend\n", TOP "link " H1 " " MK1 " 99999999999999999999 chromium A\nend\n",
        TOP "link " H1 " " MK1 " 1 chromium \nend\n", TOP "link " H1 " " MK1 " 1\nend\n", TOP "link " H1 " " MK1 " 1 chromium a\tb\nend\n", TOP "link " H1 " " MK1 " 1 chromium \xe2\x80\xae" "a\nend\n", TOP "link " H1 " ours 1 chromium A\nend\n", TOP "with " H1 "\nend\n", "lordos-browsers 1\nmain " MK1 " -\nend\n", "lordos-browsers 1\nmain - lvault\nend\n", "lordos-browsers 1\nmain " MK1 " /home\nend\n",
        "{\"browsers\":[{\"id\":\"0123456789abcdef\",\"with\":[\"" MK1 "\"],\"apart\":true}]}" };        /* (the shape there was while this was made) */
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) { W.n = 1; OK(no[i], lp(no[i]) == -1 && !memcmp(&W, &none, sizeof W)); }
    OK("with a zero in it", wl_parse(&W, TOP "end\n\0", sizeof(TOP "end\n")) == -1);

    /* which program each one is: wpext.h's words, and nothing else. One of before says it doesn't know, whatever it is called */
    for (int i = 0; i < WPX_N; i++) OK("the same words as the extension's", !strcmp(wl_prog(wpext_name(i)), wpext_id(i)));
    OK("and no other", !wl_prog("Brave")[0] && !wl_prog("")[0]);
    lp(TOP L1 L2 "end\n");
    OK("each with its program", !strcmp(wl_line(&W, H1)->prog, "google-chrome") && !strcmp(wl_line(&W, H2)->prog, "firefox-esr"));
    OK("not another word", lp(TOP "link " H1 " " MK1 " 1 brave A\nend\n") == -1 && lp(TOP "link " H1 " " MK1 " 1 Chrome\nend\n") == -1);
    char now[WL_TEXT];
    OK("one from before is read", !lp(TOP1 OLD1 "end\n") && W.n == 1 && !W.l[0].prog[0] && !strcmp(W.l[0].name, "chromium de casa") && wl_find(&W, H1));
    OK("and written as they are now", wl_text(&W, now, sizeof now) > 0 && !strcmp(now, TOP "link " H1 " " MK1 " 1700000000 - chromium de casa\nend\n") && !lp(now) && !W.l[0].prog[0]);
    OK("the first line says which of the two it is", !lp(TOP OLD1 "end\n") && !strcmp(W.l[0].prog, "chromium") && !strcmp(W.l[0].name, "de casa"));

    /* the names */
    lp(TOP L1 L2 "end\n");
    wl_name(&W, "Chrome", nm); OK("the second one", !strcmp(nm, "Chrome 2"));
    wl_name(&W, "Firefox", nm); OK("the first one", !strcmp(nm, "Firefox"));
    wl_hash("abc", h); OK("sha256", !strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

    /* the vaults change under them */
    OK("nothing changed", !wl_settle(&W, "lvault", mk, 1) && wl_find(&W, H1) && wl_find(&W, H2));
    OK("not known yet: nothing changes", !wl_settle(&W, "", mk, 1) && wl_find(&W, H1) && wl_find(&W, H2) && !strcmp(W.main, MK1));
    OK("another vault taken out of the list", wl_settle(&W, "lvault", NULL, 0) == 1 && wl_find(&W, H1) && !wl_find(&W, H2) && !strcmp(wl_line(&W, H2)->end, "removed"));
    lp(TOP L1 L2 "end\n");
    OK("another first vault: its mark is new, and those of the one before end", wl_settle(&W, E1, mk, 1) == 1 && strcmp(W.main, MK1) && strlen(W.main) == 32 && !strcmp(W.whose, E1) && !strcmp(wl_line(&W, H1)->end, "other") && wl_find(&W, H2));
    OK("and it isn't changed again", !wl_settle(&W, E1, mk, 1));
    lp("lordos-browsers 2\nmain - -\n" L1 "end\n");
    OK("a line with nobody's mark", wl_settle(&W, "", NULL, 0) == 1 && !wl_find(&W, H1));
    lp(TOP L1 L2 "end\n");
    wl_gone(wl_find(&W, H2)); OK("gone", !wl_find(&W, H2) && wl_find(&W, H1));
    wl_drop(&W, wl_line(&W, H1)); OK("taken off", W.n == 1 && !wl_line(&W, H1) && wl_line(&W, H2));

    /* full, and any bytes */
    static char b[WL_TEXT + 512], t[WL_TEXT];
    int l = snprintf(b, sizeof b, TOP);
    for (int i = 0; i < WL_MAX; i++) l += snprintf(b + l, sizeof b - (size_t)l, "link %064x " MK1 " 9223372036854775807 google-chrome %.63s\n", i * 0x1000, K64);
    int at = l;
    for (int i = 0; i < 2; i++) {
        /* numbers that differ in their first 16 digits */
        char *q = b; int k = 0;
        while ((q = strstr(q, "\nlink "))) { char d[17]; snprintf(d, sizeof d, "%016x", k++); memcpy(q + 6, d, 16); q++; }
        snprintf(b + at, sizeof b - (size_t)at, "end\n");
    }
    OK("full", !lp(b) && W.n == WL_MAX && wl_text(&W, t, sizeof t) > 0 && !strcmp(t, b));
    snprintf(b + at, sizeof b - (size_t)at, L2 "end\n"); OK("and one more isn't", lp(b) == -1);
    static const char seed[] = TOP L1 L2 "link 00" "23456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef gone 5 chromium \xc3\xb1\nend\n";
    unsigned s = 777;
    int good = 0;
    for (int k = 0; k < 60000; k++) {
        size_t sl = sizeof seed - 1;
        char *m = malloc(sl);
        memcpy(m, seed, sl);
        for (unsigned c = next(&s) % 4; c; c--) m[next(&s) % sl] = (char)(next(&s) % 3 ? (unsigned)"\n -0afgone\xe2"[next(&s) % 11] : next(&s));
        if (!wl_parse(&W, m, next(&s) % 5 ? sl : next(&s) % sl)) {
            int z = wl_text(&W, t, sizeof t);
            WLinks was = W;
            good++;
            if (z <= 0 || lp(t) || memcmp(was.l, W.l, sizeof W.l)) { OK("what is read is what is written", 0); printf("  %.*s\n", (int)sl, m); }
        } else if (memcmp(&W, &none, sizeof W)) OK("nothing of one that isn't whole", 0);
        free(m);
        if (bad > 20) return;
    }
    OK("some were", good > 1000);
}

int main(void) {
    one();
    links();
    wire();
    gate();
    peer();
    printf("webpw-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
