/* webpw_test.c — the pure parts of the browser connector (src/webpw): what a browser may write (its own cases and a fuzz pass),
 * how often it may ask, the six digits, and what is read of its process. ASan and UBSan in the build. */
#include "../src/webpw/wpwire.h"
#include "../src/webpw/wpgate.h"
#include "../src/webpw/wppeer.h"
#include "../src/webpw/wpmany.h"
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

/* ---- the answers of several vaults (wpmany.h) ---- */
#define E1 "11111111111111111111111111111111"
#define E2 "22222222222222222222222222222222"
#define ROW(id, u, k) "{\"id\":\"" id "\",\"title\":\"T\",\"user\":\"" u "\",\"host\":\"a.test\",\"kind\":\"" k "\",\"code\":false}"
#define BR "0123456789abcdef"
#define AT "https://a.test"
static WvMem M;
static WvPart part(unsigned no, unsigned gen, const char *s) {
    WvPart p = { no, gen, NULL, s ? strlen(s) : 0 };
    if (s) { p.rep = malloc(p.len + 1); memcpy(p.rep, s, p.len + 1); }
    return p;
}
static void parts_free(WvPart *p, int k) { for (int i = 0; i < k; i++) { free(p[i].rep); p[i].rep = NULL; } }
static int json_whole(const char *s, size_t l) { JDoc d; if (json_parse_depth(s, l, &d, NULL, 0, 6)) return 0; json_free(&d); return 1; }

static unsigned next(unsigned *s) { *s = *s * 1103515245u + 12345u; return (*s >> 16) & 0x7fff; }
static void many(void) {
    static char o[60000], q[60100];
    char eid[33], id[17];
    unsigned no = 9, gen = 9, seen = 0;
    int apart = 0, empty = 0;
    memset(&M, 0, sizeof M);
    /* the numbers given out */
    char t1[33], t2[33];
    snprintf(t1, sizeof t1, "%s", wv_tok(&M, 0, 0, E1));
    snprintf(t2, sizeof t2, "%s", wv_tok(&M, 3, 5, E1));
    OK("the same item in two vaults is two numbers", strcmp(t1, t2) && strcmp(t1, E1) && !strcmp(t1, wv_tok(&M, 0, 0, E1)));
    OK("found", !wv_item(&M, t2, &no, &gen, eid) && no == 3 && gen == 5 && !strcmp(eid, E1));
    OK("not the item's own", wv_item(&M, E1, &no, &gen, eid) == -1 && wv_item(&M, "", &no, &gen, eid) == -1);
    OK("another opening is another number", strcmp(t2, wv_tok(&M, 3, 6, E1)) != 0);
    OK("only an item's number", !wv_tok(&M, 1, 1, "../x") && !wv_tok(&M, 1, 1, ""));
    for (int i = 0; i < 5000; i++) { char e[33]; snprintf(e, sizeof e, "%032x", i); if (!wv_tok(&M, 2, 1, e)) OK("given", 0); }
    OK("one that asks for thousands loses its own, not another's", !wv_item(&M, t1, &no, &gen, eid) && !wv_item(&M, t2, &no, &gen, eid) && !strcmp(eid, E1) && M.nid == WV_OF + 3);
    for (unsigned v = 10; v < 20; v++) for (int i = 0; i < 300; i++) { char e[33]; snprintf(e, sizeof e, "%032x", i); if (!wv_tok(&M, v, 1, e)) OK("given", 0); }
    OK("and with all of it taken, the oldest", M.nid == WV_IDS && wv_item(&M, t1, &no, &gen, eid) == -1);
    /* a yes is of a browser, a vault, an opening, an item and a site */
    wv_yes(&M, BR, 3, 5, E1, AT);
    OK("said", wv_said(&M, BR, 3, 5, E1, AT) && wv_said(&M, BR, 3, 5, NULL, AT));
    OK("and no more than that", !wv_said(&M, "fedcba9876543210", 3, 5, E1, AT) && !wv_said(&M, BR, 4, 5, E1, AT) && !wv_said(&M, BR, 3, 6, E1, AT) && !wv_said(&M, BR, 3, 5, E2, AT) && !wv_said(&M, BR, 3, 5, E1, "https://b.test"));
    /* answers */
    WvPart p[3] = { part(0, 0, "{\"ok\":true,\"state\":\"allowed\",\"logins\":[" ROW(E1, "ana", "exact") "]}"), part(3, 5, "{\"ok\":true,\"state\":\"allowed\",\"logins\":[" ROW(E2, "malo", "exact") "," ROW(E1, "bien", "exact") "]}"), part(4, 7, NULL) };
    size_t l = wv_logins(&M, p, 3, BR, AT, o, sizeof o);
    OK("another vault's is told only when the person said yes to it", l && json_whole(o, l) && strstr(o, "ana") && strstr(o, "bien") && !strstr(o, "malo") && !strstr(o, "vault") && !strstr(o, E1));
    parts_free(p, 3);
    p[0] = part(3, 5, "{\"ok\":true,\"b\":\"" BR "\",\"state\":\"ready\",\"apart\":true}");
    OK("hello", wv_hello(p, id, &apart) == 'r' && !strcmp(id, BR) && apart == 1 && wv_ok(p));
    parts_free(p, 1);
    static const char *const no_hello[] = { "", "{}", "[]", "{\"ok\":true}", "{\"state\":\"ready\"}", "{\"ok\":false,\"state\":\"ready\"}", "{\"ok\":\"true\",\"state\":\"ready\"}", "{\"ok\":true,\"state\":\"ready\"} x",
        "{\"ok\":true,\"state\":\"pair\",\"state\":\"ready\"}", "{\"ok\":true,\"x\":{\"state\":\"ready\"}}", "{\"ok\":true,\"x\":\"\\\"state\\\":\\\"ready\\\"\"}", "{\"ok\":true,\"state\":\"READY\"}", "{\"ok\":true,\"state\":[\"ready\"]}" };
    for (size_t i = 0; i < sizeof no_hello / sizeof *no_hello; i++) { p[0] = part(3, 5, no_hello[i]); int k = wv_hello(p, id, &apart); OK(no_hello[i], k != 'r' && !id[0]); parts_free(p, 1); }
    p[0] = part(3, 5, "{\"error\":\"your password is hunter2\"}");
    OK("an error of its own making", !strcmp(wv_error(p), "failed")); parts_free(p, 1);
    p[0] = part(3, 5, "{\"error\":\"ask\"}"); OK("a known one", !strcmp(wv_error(p), "ask")); parts_free(p, 1);
    /* rows that aren't whole, or are too long */
    static const char *const bad_rows[] = { "{}", "1", "null", "\"x\"", ROW("x", "malo", "exact"), ROW(E2, "malo", "otro"), "{\"id\":\"" E2 "\",\"user\":\"malo\",\"kind\":\"exact\"}", "{\"id\":\"" E2 "\",\"user\":7,\"host\":\"a\",\"kind\":\"exact\"}" };
    for (size_t i = 0; i < sizeof bad_rows / sizeof *bad_rows; i++) {
        snprintf(q, sizeof q, "{\"ok\":true,\"logins\":[%s," ROW(E1, "bien", "site") "]}", bad_rows[i]);
        p[0] = part(3, 5, q);
        l = wv_offer(&M, p, 1, 0, o + 1, sizeof o - 2, &empty, &seen);
        o[0] = '{'; strcpy(o + 1 + l, "}");
        OK(bad_rows[i], l && json_whole(o, l + 2) && strstr(o, "bien") && !strstr(o, "malo") && !empty && seen == 1);
        parts_free(p, 1);
    }
    /* what it is called, and what it calls itself */
    p[0] = part(3, 5, "{\"ok\":true,\"logins\":[{\"id\":\"" E1 "\",\"title\":\"a\\u202eb\\nc\\u200b\",\"user\":\"u\",\"host\":\"h\",\"kind\":\"exact\",\"vault\":0,\"x\":\"malo\"}],\"near\":{\"host\":\"z\"}}");
    l = wv_offer(&M, p, 1, 0, o, sizeof o, &empty, &seen);
    OK("the vault is the one it came from, and the text is plain", l && strstr(o, "\"title\":\"abc\"") && strstr(o, "\"vault\":3") && !strstr(o, "\"vault\":0") && !strstr(o, "malo") && !strstr(o, "near"));
    parts_free(p, 1);
    p[0] = part(3, 5, "{\"ok\":true,\"status\":\"same\"}"); p[1] = part(4, 7, "{\"ok\":true,\"status\":\"never\"}");
    l = wv_check(&M, p, 1, BR, AT, o, sizeof o); OK("the same, once there was a yes", l && !strcmp(o, "{\"status\":\"same\"}"));
    l = wv_check(&M, p, 1, BR, "https://b.test", o, sizeof o); OK("never without it", l && !strcmp(o, "{\"status\":\"ask\"}"));
    l = wv_check(&M, p, 2, BR, "https://b.test", o, sizeof o); OK("never here, from any", l && !strcmp(o, "{\"status\":\"never\"}"));
    l = wv_look(&M, p, 1, o, sizeof o, &empty, &seen); OK("same, with nothing to show, is a new one", l && !empty && strstr(o, "\"new\""));
    parts_free(p, 2);
    OK("no vault: nothing", (l = wv_logins(&M, p, 0, BR, AT, o, sizeof o)) && !strcmp(o, "{\"state\":\"ask\"}"));
    OK("in a small place, nothing", !wv_site(&M, p, 0, BR, AT, o, 10));

    /* any bytes: what comes out is always whole JSON, or nothing */
    static const char seed[] = "{\"ok\":true,\"state\":\"allowed\",\"status\":\"same\",\"b\":\"" BR "\",\"never\":false,\"each\":true,\"id\":\"" E1 "\",\"login\":" ROW(E1, "ana\\u202e", "exact") ",\"logins\":[" ROW(E1, "a\\\"b", "exact") "," ROW(E2, "\\u00f1\xc3\xb1", "site") "],\"matches\":[" ROW(E1, "x", "exact") "],\"near\":{\"host\":\"z.test\"}}";
    unsigned s = 12345;
    for (int k = 0; k < 60000; k++) {
        size_t sl = sizeof seed - 1, cap = next(&s) % 4 ? sizeof o - 2 : next(&s) % 700 + 1;
        for (int i = 0; i < 2; i++) {
            char *b = malloc(sl + 1);
            memcpy(b, seed, sl + 1);
            for (unsigned c = next(&s) % 5; c; c--) b[next(&s) % sl] = (char)(next(&s) % 3 ? (unsigned)"{}[]\",:\\0u"[next(&s) % 10] : next(&s));
            p[i] = (WvPart){ i * 3u, i * 5u, b, next(&s) % 5 ? sl : next(&s) % sl };
        }
        size_t r[6] = { wv_site(&M, p, 2, BR, AT, o, cap), 0 };
        int fine = !r[0] || json_whole(o, r[0]);
        r[1] = wv_logins(&M, p, 2, BR, AT, o, cap); fine &= !r[1] || json_whole(o, r[1]);
        r[2] = wv_check(&M, p, 2, BR, AT, o, cap);  fine &= !r[2] || json_whole(o, r[2]);
        r[3] = wv_one(&M, p, E1, o, cap);           fine &= !r[3] || json_whole(o, r[3]);
        r[4] = wv_offer(&M, p, 2, k & 1, o + 1, cap, &empty, &seen); if (r[4]) { o[0] = '{'; strcpy(o + 1 + r[4], "}"); fine &= json_whole(o, r[4] + 2); }
        r[5] = wv_look(&M, p, 2, o + 1, cap, &empty, &seen); if (r[5]) { o[0] = '{'; strcpy(o + 1 + r[5], "}"); fine &= json_whole(o, r[5] + 2); }
        wv_hello(&p[1], id, &apart); wv_error(&p[1]); wv_id(&p[1], eid);
        if (!fine) { OK("whole JSON", 0); printf("  %d\n", k); }
        parts_free(p, 2);
        if (bad > 20) return;
    }
    n++;
}

int main(void) {
    many();
    wire();
    gate();
    peer();
    printf("webpw-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
