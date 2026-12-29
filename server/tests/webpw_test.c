/* webpw_test.c — the pure parts of the browser connector (src/webpw): what a browser may write (its own cases and a fuzz pass),
 * how often it may ask, the six digits, and what is read of its process. ASan and UBSan in the build. */
#include "../src/webpw/wpwire.h"
#include "../src/webpw/wpgate.h"
#include "../src/webpw/wppeer.h"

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
    for (int i = 0; i < 1000; i++) asks += wg_ask(&g, 70000 + i * 0.01) > 0;
    OK("messages of a minute", asks == WG_ASKS && wg_ask(&g, 70061));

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

int main(void) {
    wire();
    gate();
    peer();
    printf("webpw-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
