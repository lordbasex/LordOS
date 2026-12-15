/* acomm_test.c — the Store's "Comerciales" origin (official vendor APKs; approved 2026-12-08, C1–C8;
 * src/droidstore/acomm.c, acrule.c, src/fetch/acget.c, the commercial jobs in asjobs.c). No network: lord-fetch is a
 * stand-in (asj_set_acomm), lord-fdroid --apk-verify a script printing a prepared answer, the list signed with a test key.
 *   - the list: the signature (bad, other key, a byte changed), kind, format, arch, sdk, sequence, expires, every field's
 *     grammar, github rules, microG's packages, unknown values refused and unknown keys ignored; a fuzz of cut and flipped
 *     lists (no crash; ASan + UBSan)
 *   - the rule dialect and matcher: every rule shape of the draft on synthetic pages, refusals, the step budget against
 *     catastrophic patterns, NUL bytes, {{1}} as a literal (a '+' or '(' in the capture), the capture's charset and ".."
 *   - paths built from captures, hosts, the github redirect policy, header values
 *   - --apk-verify's answer and the install decision: pinned, a verified rotation extending the list's lineage from its
 *     current certificate, a fork from the retired original refused, an unverified (DSA) link, an unrelated signer, floor, downgrade, minSdk, ABI, size, revoked
 *   - the jobs: refresh (good, bad signature, replay, wrong arch, expired), install by the rule (one and two steps, the
 *     github hop allowed and refused), a refused APK, update checks (rule and fixed headers), the icon. Run from server/. */
#include "../src/droidstore/asjobs.h"
#include "../src/droidstore/acomm.h"
#include "../src/droidstore/acrule.h"
#include "../src/fetch/acget.h"
#include "../src/pkg/crypto.h"
#include "../src/sec/netconn.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int bad, good;
#define CHECK(c, ...) do { if (c) good++; else { bad++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define T "build/acomm-t"

int netconn_socket(NcComponent comp, int fam, int type, const struct sockaddr *to, socklen_t tolen) {
    (void)comp; (void)fam; (void)type; (void)to; (void)tolen;
    errno = EPERM;
    return -1;
}

static void sh(const char *cmd) { if (system(cmd)) printf("(%s failed)\n", cmd); }

/* ---- the test key and lists ---- */

static uint8_t seed[32], pub[32], other_pub[32];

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
static void sign(const char *text, char sig[100]) {
    uint8_t s[64];
    ed25519_sign(seed, (const uint8_t *)text, strlen(text), s);
    b64(s, 64, sig);
    strcat(sig, "\n");
}

#define H(c) c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c c
#define SA H("a")
#define SB H("b")
#define SC H("c")
#define SD H("d")
#define SX H("e")
#define PNG "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg=="
#define SUM "{\"en\":\"A messenger\",\"es\":\"Un mensajero\",\"pt\":\"Um mensageiro\",\"xx\":\"ignored\"}"

/* an entry: id, package, signer block, download block, latest block, extra */
#define ENTRY(id, pkg, signer, dl, latest, extra) \
    "{\"id\":\"" id "\",\"name\":\"" id " app\",\"vendor\":\"Vendor, Inc.\",\"trademark_owner\":\"Vendor Foundation\"," \
    "\"summary\":" SUM ",\"package\":\"" pkg "\",\"signer\":" signer ",\"download\":" dl ",\"latest\":" latest "," \
    "\"version_code_floor\":100,\"max_size\":1048576,\"gms\":\"none\",\"gms_reason\":\"own push\",\"icon\":\"" PNG "\"," \
    "\"observed\":{\"size\":1},\"notes\":\"review only\"" extra "}"

#define PINNED "{\"current\":[\"" SA "\"],\"original\":\"" SA "\",\"lineage\":null}"
#define ROTATED "{\"current\":[\"" SB "\"],\"original\":\"" SA "\",\"lineage\":[\"" SA "\",\"" SB "\"]}"

#define E_SIGNAL ENTRY("signal", "org.example.signal", ROTATED, \
    "{\"redirect\":null,\"host\":\"updates.example.org\",\"path\":\"/android/Signal-{{1}}.apk\"}", \
    "{\"kind\":\"rule\",\"steps\":[{\"host\":\"updates.example.org\",\"path\":\"/android/latest.json\",\"source\":\"body\",\"max\":4096," \
    "\"regex\":\"\\\"url\\\": \\\"https://updates\\\\.example\\\\.org/android/Signal-([0-9]{1,3}\\\\.[0-9]{1,3}\\\\.[0-9]{1,4})\\\\.apk\\\"\"}]}", "")
#define E_FIXED ENTRY("fixedapp", "org.example.fixed", PINNED, \
    "{\"redirect\":null,\"host\":\"www.example.com\",\"path\":\"/android/current/App.apk\"}", "{\"kind\":\"fixed\"}", "")
#define E_GH ENTRY("mail", "org.example.mail", PINNED, \
    "{\"redirect\":\"github\",\"host\":\"github.com\",\"path\":\"/Example/android-mail/releases/download/{{1}}/{{2}}\"}", \
    "{\"kind\":\"rule\",\"steps\":[{\"host\":\"github.com\",\"path\":\"/Example/android-mail/releases/latest\",\"source\":\"location\",\"max\":65536," \
    "\"regex\":\"^https://github\\\\.com/Example/android-mail/releases/tag/([0-9]{1,3}\\\\.[0-9]{1,3}\\\\.[0-9]{1,4}\\\\([0-9]{1,8}\\\\))$\"}," \
    "{\"host\":\"github.com\",\"path\":\"/Example/android-mail/releases/expanded_assets/{{1}}\",\"source\":\"body\",\"max\":262144," \
    "\"regex\":\"href=\\\"/Example/android-mail/releases/download/{{1}}/(Mail-[0-9.]{1,12}_[0-9]{1,8}\\\\.apk)\\\"\"}]}", "")

static char list_text[65536], list_sig[100];
static void make_list(char *out, size_t n, const char *arch, unsigned seq, const char *expires, const char *entries, const char *extra) {
    snprintf(out, n, "{\"format\":1,\"kind\":\"lordos-android-commercial\",\"arch\":\"%s\",\"sdk\":37,\"sequence\":%u,"
                     "\"updated\":\"2026-12-08T00:00:00Z\",\"expires\":\"%s\",\"status\":\"x\",\"entries\":[%s]%s}",
             arch, seq, expires, entries, extra);
}
#define ALL E_SIGNAL "," E_FIXED "," E_GH

/* ---- pure ---- */

static int parses(const char *text, char *why, size_t wn) {
    AcList l;
    int r = ac_parse(text, strlen(text), "amd64", &l, why, wn);
    if (!r) ac_free(&l);
    return r == 0;
}

/* one entry with one field swapped: base entry text with `from` replaced by `to` */
static int entry_variant_ok(const char *from, const char *to) {
    static char e[16384], t[32768];
    snprintf(e, sizeof e, "%s", E_SIGNAL);
    char *at = strstr(e, from);
    if (!at) { printf("(variant: '%s' not found)\n", from); return -1; }
    char tail[16384];
    snprintf(tail, sizeof tail, "%s", at + strlen(from));
    snprintf(at, sizeof e - (size_t)(at - e), "%s%s", to, tail);
    make_list(t, sizeof t, "amd64", 1, "2027-03-08T00:00:00Z", e, "");
    char why[160];
    return parses(t, why, sizeof why);
}

static void test_list(void) {
    char why[200], t[65536];
    make_list(list_text, sizeof list_text, "amd64", 3, "2027-03-08T00:00:00Z", ALL, ",\"revoked\":[{\"package\":\"org.example.fixed\",\"sha256\":\"" SX "\"}]");
    sign(list_text, list_sig);
    size_t n = strlen(list_text);
    CHECK(!ac_sig_verify((const uint8_t *)list_text, n, list_sig, strlen(list_sig), pub), "a good signature");
    CHECK(ac_sig_verify((const uint8_t *)list_text, n, list_sig, strlen(list_sig), other_pub), "another key refused");
    list_text[10] ^= 1;
    CHECK(ac_sig_verify((const uint8_t *)list_text, n, list_sig, strlen(list_sig), pub), "a byte changed refused");
    list_text[10] ^= 1;
    CHECK(ac_sig_verify((const uint8_t *)list_text, n - 1, list_sig, strlen(list_sig), pub), "a byte less refused");
    CHECK(ac_sig_verify((const uint8_t *)list_text, n, "", 0, pub), "no signature refused");
    AcList l;
    CHECK(!ac_parse(list_text, n, "amd64", &l, why, sizeof why), "the list parses: %s", why);
    CHECK(l.nentries == 3 && l.sequence == 3 && l.nrevoked == 1, "entries %d seq %u", l.nentries, l.sequence);
    const AcEntry *s = ac_find(&l, "org.example.signal"), *f = ac_find(&l, "org.example.fixed"), *g = ac_find(&l, "org.example.mail");
    CHECK(s && s->nsteps == 1 && !s->fixed && s->nlin == 2 && !strcmp(s->orig, SA) && s->ncur == 1, "signal entry");
    CHECK(f && f->fixed && f->nlin == 0, "fixed entry");
    CHECK(g && g->github && g->nsteps == 2 && g->steps[0].source == AC_SRC_LOCATION, "github entry");
    CHECK(s && !strcmp(ac_summary(s, "es"), "Un mensajero") && !strcmp(ac_summary(s, "pt-BR"), "Um mensageiro") && !strcmp(ac_summary(s, "ja"), "A messenger"), "summaries");
    /* only keys the format check read (security review L3): "xx" is in the list but unknown, so never read; a "zh" key
     * (unknown: the languages are zh-Hans and zh-Hant) never answers for zh-Hans, even with a bidi override in it */
    CHECK(s && !strcmp(ac_summary(s, "xx"), "A messenger") && !strcmp(ac_summary(s, "xx-YY"), "A messenger"), "an unchecked key never read");
    {
        char e[16384], k[32768];
        snprintf(e, sizeof e, "%s", E_SIGNAL);
        char *at = strstr(e, "\"xx\":\"ignored\"");
        char tail[16384];
        snprintf(tail, sizeof tail, "%s", at + strlen("\"xx\":\"ignored\""));
        snprintf(at, sizeof e - (size_t)(at - e), "\"zh\":\"evil\xe2\x80\xaetxt\",\"zh-Hant\":\"\xe5\x82\xb3\"%s", tail);
        make_list(k, sizeof k, "amd64", 1, "2027-03-08T00:00:00Z", e, "");
        AcList zl;
        CHECK(!ac_parse(k, strlen(k), "amd64", &zl, why, sizeof why), "a list with an unknown zh key: %s", why);
        const AcEntry *z = ac_find(&zl, "org.example.signal");
        CHECK(z && !strcmp(ac_summary(z, "zh-Hans"), "A messenger") && !strcmp(ac_summary(z, "zh"), "A messenger") &&
              !strcmp(ac_summary(z, "zh-Hant"), "\xe5\x82\xb3"), "zh-Hans falls back to en, never to an unchecked zh");
        ac_free(&zl);
    }
    uint8_t png[AC_ICON_MAX];
    CHECK(s && ac_icon(s, png, sizeof png) == 70 && png[1] == 'P', "the icon decodes");
    CHECK(ac_revoked(&l, "org.example.fixed", SX) && !ac_revoked(&l, "org.example.signal", SX), "revoked");
    CHECK(!ac_expired(&l, 1804464000LL - 10) && ac_expired(&l, 1804464000LL + 10), "expiry 2027-03-08");
    ac_free(&l);
    CHECK(ac_parse(list_text, n, "arm64", &l, why, sizeof why) && strstr(why, "arch"), "wrong arch: %s", why);
    CHECK(ac_parse(list_text, n, "riscv", &l, why, sizeof why), "no list for this machine");
    make_list(t, sizeof t, "amd64", 0, "2027-03-08T00:00:00Z", E_FIXED, "");
    CHECK(!parses(t, why, sizeof why) && strstr(why, "sequence"), "sequence 0 refused: %s", why);
    make_list(t, sizeof t, "amd64", 1, "2026-12-01T00:00:00Z", E_FIXED, "");
    CHECK(!parses(t, why, sizeof why), "expires before updated refused");
    make_list(t, sizeof t, "amd64", 1, "2027-03-08T00:00:00Z", E_FIXED "," E_FIXED, "");
    CHECK(!parses(t, why, sizeof why) && strstr(why, "twice"), "an entry twice: %s", why);
    make_list(t, sizeof t, "amd64", 1, "2027-03-08T00:00:00Z", "", "");
    CHECK(!parses(t, why, sizeof why), "no entries refused");
    {
        char k[65536];
        make_list(k, sizeof k, "amd64", 1, "2027-03-08T00:00:00Z", E_FIXED, "");
        char *at = strstr(k, "lordos-android-commercial");
        memcpy(at, "lordos-themes-catalog-xxx", 25);
        CHECK(!parses(k, why, sizeof why) && strstr(why, "kind"), "another kind (a catalog signed for something else): %s", why);
        make_list(k, sizeof k, "amd64", 1, "2027-03-08T00:00:00Z", E_FIXED, "");
        at = strstr(k, "\"format\":1");
        at[9] = '2';
        CHECK(!parses(k, why, sizeof why), "format 2 refused");
        make_list(k, sizeof k, "amd64", 1, "2027-03-08T00:00:00Z", E_FIXED, "");
        at = strstr(k, "\"sdk\":37");
        at[7] = '6';
        CHECK(!parses(k, why, sizeof why) && strstr(why, "sdk"), "sdk 36 refused (Android 16 is frozen; its signer may differ): %s", why);
        at[7] = '8';
        CHECK(!parses(k, why, sizeof why) && strstr(why, "sdk"), "sdk 38 refused: %s", why);
        at[7] = '7';
        CHECK(parses(k, why, sizeof why), "sdk 37 (Android 17) taken: %s", why);
    }
    /* field variants */
    CHECK(entry_variant_ok("\"gms\":\"none\"", "\"gms\":\"push\"") == 1, "gms push");
    CHECK(entry_variant_ok("\"gms\":\"none\"", "\"gms\":\"maybe\"") == 0, "unknown gms refused");
    CHECK(entry_variant_ok("\"redirect\":null", "\"redirect\":\"any\"") == 0, "unknown redirect refused");
    CHECK(entry_variant_ok("\"source\":\"body\"", "\"source\":\"html\"") == 0, "unknown source refused");
    CHECK(entry_variant_ok("\"kind\":\"rule\"", "\"kind\":\"script\"") == 0, "unknown latest kind refused");
    CHECK(entry_variant_ok("org.example.signal", "com.google.android.gms") == 0, "microG's package refused (M2)");
    CHECK(entry_variant_ok("org.example.signal", "../etc") == 0, "a bad package refused");
    CHECK(entry_variant_ok("updates.example.org\",\"path\":\"/android/Signal", "10.0.0.1\",\"path\":\"/android/Signal") == 0, "an address refused");
    CHECK(entry_variant_ok("updates.example.org\",\"path\":\"/android/Signal", "evil.org:8443\",\"path\":\"/android/Signal") == 0, "a port refused");
    CHECK(entry_variant_ok("updates.example.org\",\"path\":\"/android/Signal", "github.com\",\"path\":\"/android/Signal") == 0, "github.com without redirect github refused");
    CHECK(entry_variant_ok("/android/Signal-{{1}}.apk", "/android/../Signal-{{1}}.apk") == 0, "a .. path refused");
    CHECK(entry_variant_ok("/android/Signal-{{1}}.apk", "/android/Signal-{{2}}.apk") == 0, "{{2}} with one step refused");
    CHECK(entry_variant_ok("/android/Signal-{{1}}.apk", "/android/Signal-{{3}}.apk") == 0, "{{3}} refused");
    CHECK(entry_variant_ok("/android/Signal-{{1}}.apk", "/android/Signal-%2e%2e.apk") == 0, "an encoded dot refused");
    CHECK(entry_variant_ok("[0-9]{1,3}\\\\.[0-9]{1,3}", "[0-9]+\\\\.[0-9]{1,3}") == 0, "a '+' in the regex refused");
    CHECK(entry_variant_ok("\"max\":4096", "\"max\":2097152") == 0, "a page over 1 MiB refused");
    CHECK(entry_variant_ok("\"max_size\":1048576", "\"max_size\":4294967296") == 0, "an APK cap over 2 GiB refused");
    CHECK(entry_variant_ok("\"trademark_owner\":\"Vendor Foundation\"", "\"trademark_owner\":null") == 1, "no trademark line");
    CHECK(entry_variant_ok("\"name\":\"signal app\"", "\"name\":\"evil\\u202eapp\"") == 0, "a bidi override in a name refused");
    /* invisible and line-breaking characters (security review L4), raw UTF-8: U+2028, U+2029, U+200B..200D, U+2060..2064,
     * U+FEFF, U+FFF9..FFFB, U+E0000..E007F, U+115F, U+3164; in a name, a vendor and a summary */
    {
        static const char *const inv[] = { "\xe2\x80\xa8", "\xe2\x80\xa9", "\xe2\x80\x8b", "\xe2\x80\x8c", "\xe2\x80\x8d",
            "\xe2\x81\xa0", "\xe2\x81\xa2", "\xe2\x81\xa4", "\xef\xbb\xbf", "\xef\xbf\xb9", "\xef\xbf\xbb", "\xf3\xa0\x80\x80",
            "\xf3\xa0\x80\x81", "\xf3\xa0\x81\xbf", "\xe1\x85\x9f", "\xe3\x85\xa4", NULL };
        for (int i = 0; inv[i]; i++) {
            char to[64];
            snprintf(to, sizeof to, "\"name\":\"sig%snal\"", inv[i]);
            CHECK(entry_variant_ok("\"name\":\"signal app\"", to) == 0, "invisible character %d in a name refused", i);
            snprintf(to, sizeof to, "\"vendor\":\"Vendor%s, Inc.\"", inv[i]);
            CHECK(entry_variant_ok("\"vendor\":\"Vendor, Inc.\"", to) == 0, "invisible character %d in a vendor refused", i);
            snprintf(to, sizeof to, "\"pt\":\"Um%smensageiro\"", inv[i]);
            CHECK(entry_variant_ok("\"pt\":\"Um mensageiro\"", to) == 0, "invisible character %d in a summary refused", i);
        }
        /* their neighbours stay usable: U+2027, U+202F, U+200A, U+2065 is unassigned so U+2070, U+FFFC, U+E0080, U+3165 */
        static const char *const fine[] = { "\xe2\x80\xa7", "\xe2\x80\xaf", "\xe2\x80\x8a", "\xe2\x81\xb0", "\xef\xbf\xbc",
            "\xf3\xa0\x82\x80", "\xe3\x85\xa5", "\xc3\xb1", NULL };
        for (int i = 0; fine[i]; i++) {
            char to[64];
            snprintf(to, sizeof to, "\"name\":\"sig%snal\"", fine[i]);
            CHECK(entry_variant_ok("\"name\":\"signal app\"", to) == 1, "neighbour character %d in a name accepted", i);
        }
    }
    CHECK(entry_variant_ok("\"es\":\"Un mensajero\",", "") == 0, "a summary without es refused");
    CHECK(entry_variant_ok("\"icon\":\"" PNG "\"", "\"icon\":\"AAAA\"") == 0, "an icon that isn't a PNG refused");
    CHECK(entry_variant_ok("\"icon\":\"" PNG "\"", "\"icon\":null") == 1, "no icon");
    CHECK(entry_variant_ok("\"lineage\":[\"" SA "\",\"" SB "\"]", "\"lineage\":[\"" SC "\",\"" SB "\"]") == 0, "a lineage not from the original refused");
    CHECK(entry_variant_ok("\"lineage\":[\"" SA "\",\"" SB "\"]", "\"lineage\":null") == 0, "an original not current needs a lineage");
    CHECK(entry_variant_ok("\"notes\":\"review only\"", "\"notes\":{\"deep\":[1,2,{\"x\":null}]}") == 1, "an unknown key ignored");
    /* github: only the entry's repository */
    {
        char e[16384], k[32768];
        snprintf(e, sizeof e, "%s", E_GH);
        char *at = strstr(e, "/Example/android-mail/releases/latest");
        memcpy(at, "/Elsewhr/android-mail", 21);
        make_list(k, sizeof k, "amd64", 1, "2027-03-08T00:00:00Z", e, "");
        CHECK(!parses(k, why, sizeof why) && strstr(why, "github"), "a github step of another repository refused: %s", why);
        snprintf(e, sizeof e, "%s", E_GH);
        at = strstr(e, "releases/expanded_assets/{{1}}");
        memcpy(at, "releases/download/assets/{{1}}", 30);
        make_list(k, sizeof k, "amd64", 1, "2027-03-08T00:00:00Z", e, "");
        CHECK(!parses(k, why, sizeof why), "a github step page outside latest/expanded_assets/atom refused");
    }
    /* fuzz: every cut and a deterministic run of flipped bytes; no crash, and a cut list never parses */
    make_list(t, sizeof t, "amd64", 1, "2027-03-08T00:00:00Z", ALL, "");
    size_t tn = strlen(t);
    int cut_ok = 0;
    for (size_t k = 0; k < tn; k += 7) { AcList x; if (!ac_parse(t, k, "amd64", &x, NULL, 0)) { cut_ok++; ac_free(&x); } }
    CHECK(cut_ok == 0, "a cut list parsed %d times", cut_ok);
    uint32_t rnd = 12345;
    for (int k = 0; k < 3000; k++) {
        char *m = malloc(tn + 1);
        memcpy(m, t, tn + 1);
        for (int f = 0; f < 3; f++) { rnd = rnd * 1103515245u + 12345u; m[(rnd >> 8) % tn] = (char)(rnd >> 3); }
        AcList x;
        if (!ac_parse(m, tn, "amd64", &x, NULL, 0)) ac_free(&x);
        free(m);
    }
    CHECK(1, "fuzz ran");
    /* the rollback guard */
    CHECK(ac_accept(3, SA, 0, NULL) == 0, "first list");
    CHECK(ac_accept(4, SA, 3, SB) == 0, "newer");
    CHECK(ac_accept(2, SA, 3, SB) == -1, "older (a replay) refused");
    CHECK(ac_accept(3, SA, 3, SB) == -2, "same sequence, other bytes refused");
    CHECK(ac_accept(3, SA, 3, SA) == 0, "same bytes again");
    CHECK(ac_accept(0, SA, 0, NULL) == -1 && ac_accept(AC_SEQUENCE_MIN, SA, 0, NULL) == 0, "the compiled floor (AC_SEQUENCE_MIN)");
    uint32_t sq;
    char sh64[65];
    long long ck;
    CHECK(!ac_state_parse("3 " SA " 100\n", strlen("3 " SA " 100\n"), &sq, sh64, &ck) && sq == 3 && ck == 100, "state");
    CHECK(ac_state_parse("0 " SA " 100", strlen("0 " SA " 100"), &sq, sh64, &ck), "state seq 0 refused");
    char p[64];
    CHECK(!ac_list_path("amd64", 0, p, sizeof p) && !strcmp(p, "/android/commercial-amd64.json"), "list path");
    CHECK(!ac_list_path("arm64", 1, p, sizeof p) && !strcmp(p, "/android/commercial-arm64.json.sig"), "sig path");
    CHECK(ac_list_path("x86", 0, p, sizeof p), "no list for x86");
}

static int cap_of(const char *re_s, int ph, const char *text, size_t n, const char *cap1, char out[100]) {
    AcRe re;
    char why[80];
    out[0] = 0;
    if (ac_re_compile(re_s, ph, &re, why, sizeof why)) { snprintf(out, 100, "!%s", why); return -1; }
    size_t o, l;
    if (!ac_re_match(&re, text, n, cap1, &o, &l)) return 0;
    snprintf(out, 100, "%.*s", (int)l, text + o);
    return 1;
}

static void test_rule(void) {
    char c[100];
    const char *page = "x \"url\": \"https://updates.example.org/android/Signal-8.37.3.apk\" y \"url\": \"https://updates.example.org/android/Signal-1.0.0.apk\"";
    CHECK(cap_of("\"url\": \"https://updates\\.example\\.org/android/Signal-([0-9]{1,3}\\.[0-9]{1,3}\\.[0-9]{1,4})\\.apk\"", 0, page, strlen(page), NULL, c) == 1 && !strcmp(c, "8.37.3"), "the first match wins: %s", c);
    const char *tor = "href=\"https://dist.example.org/tb/15.0.3/tb-x86_64-15.0.3.apk\"";
    CHECK(cap_of("href=\"https://dist\\.example\\.org/tb/([0-9]{1,3}\\.[0-9]{1,3}(?:\\.[0-9]{1,3})?)/tb-x86_64-\\1\\.apk\"", 0, tor, strlen(tor), NULL, c) == 1 && !strcmp(c, "15.0.3"), "\\1 and an optional group: %s", c);
    const char *tor2 = "href=\"https://dist.example.org/tb/15.0/tb-x86_64-15.0.apk\"";
    CHECK(cap_of("href=\"https://dist\\.example\\.org/tb/([0-9]{1,3}\\.[0-9]{1,3}(?:\\.[0-9]{1,3})?)/tb-x86_64-\\1\\.apk\"", 0, tor2, strlen(tor2), NULL, c) == 1 && !strcmp(c, "15.0"), "the optional group left out: %s", c);
    const char *bad_ref = "href=\"https://dist.example.org/tb/15.0.3/tb-x86_64-15.0.4.apk\"";
    CHECK(cap_of("href=\"https://dist\\.example\\.org/tb/([0-9]{1,3}\\.[0-9]{1,3}(?:\\.[0-9]{1,3})?)/tb-x86_64-\\1\\.apk\"", 0, bad_ref, strlen(bad_ref), NULL, c) == 0, "\\1 must repeat the capture");
    const char *loc = "https://github.com/Example/android-mail/releases/tag/7.12.4(19338)";
    CHECK(cap_of("^https://github\\.com/Example/android-mail/releases/tag/([0-9]{1,3}\\.[0-9]{1,3}\\.[0-9]{1,4}\\([0-9]{1,8}\\))$", 0, loc, strlen(loc), NULL, c) == 1 && !strcmp(c, "7.12.4(19338)"), "anchors: %s", c);
    CHECK(cap_of("^https://github\\.com/Example/android-mail/releases/tag/([0-9]{1,3})$", 0, loc, strlen(loc), NULL, c) == 0, "$ is the end");
    char loc2[200];
    snprintf(loc2, sizeof loc2, "x%s", loc);
    CHECK(cap_of("^https://github\\.com/Example/android-mail/releases/tag/([0-9]{1,3}\\.[0-9]{1,3}\\.[0-9]{1,4}\\([0-9]{1,8}\\))$", 0, loc2, strlen(loc2), NULL, c) == 0, "^ is the start");
    const char *assets = "<a href=\"/Example/android-mail/releases/download/7.12.4(19338)/Mail-7.12.4_19338.apk\">";
    CHECK(cap_of("href=\"/Example/android-mail/releases/download/{{1}}/(Mail-[0-9.]{1,12}_[0-9]{1,8}\\.apk)\"", 1, assets, strlen(assets), "7.12.4(19338)", c) == 1 && !strcmp(c, "Mail-7.12.4_19338.apk"), "{{1}} literal with parentheses: %s", c);
    const char *plus = "v/1.0+rc1/f-1.apk";
    CHECK(cap_of("v/{{1}}/(f-[0-9]\\.apk)", 1, plus, strlen(plus), "1.0+rc1", c) == 1 && !strcmp(c, "f-1.apk"), "{{1}} with a '+': %s", c);
    CHECK(cap_of("v/{{1}}/(f-[0-9]\\.apk)", 1, "v/1.0Xrc1/f-1.apk", 17, "1.0+rc1", c) == 0, "{{1}}'s '+' is no repeat");
    CHECK(cap_of("v/{{1}}/(f)", 1, plus, strlen(plus), NULL, c) == 0, "{{1}} without a capture never matches");
    CHECK(cap_of("v/{{1}}/(f)", 0, plus, strlen(plus), NULL, c) < 0, "{{1}} in a first step refused");
    char nul[32] = "abc\0xyz href=\"7\"";
    CHECK(cap_of("href=\"([0-9])\"", 0, nul, 17, NULL, c) == 1 && !strcmp(c, "7"), "a NUL byte in the page");
    /* refusals */
    static const char *const refused[] = { "a.b(c)", "a*(b)", "a+(b)", "a|b(c)", "(a)(b)", "abc", "(?=a)(b)", "(?<n>a)", "\\d(a)",
        "\\w(a)", "\\\\(a)", "[^a](b)", "[](b)", "(a){2}", "(a)?", "a{65}(b)", "a{3,2}(b)", "a{1,2}?(b)", "a?" "?(b)", "(b)\\2", "\\1(b)",
        "((b)\\1)", "(b", "b)", "{2}(b)", "a}(b)", "(?:)(b)", "()", "\x01(a)", "(?:(?:(?:(?:(?:a))))(b))", NULL };
    for (int i = 0; refused[i]; i++) {
        AcRe re;
        CHECK(ac_re_compile(refused[i], 1, &re, NULL, 0) != 0, "refused: %s", refused[i]);
    }
    char long_re[500];
    memset(long_re, 'a', 401);
    memcpy(long_re, "(a)", 3);
    long_re[401] = 0;
    AcRe re;
    CHECK(ac_re_compile(long_re, 0, &re, NULL, 0) != 0, "over 400 bytes refused");
    long_re[400] = 0;
    CHECK(ac_re_compile(long_re, 0, &re, NULL, 0) == 0, "400 bytes accepted");
    CHECK(ac_re_compile("[a-c\\-\\]](x)", 0, &re, NULL, 0) == 0 && cap_of("[a-c\\-\\]](x)", 0, "]x", 2, NULL, c) == 1, "escapes in a class");
    /* catastrophic backtracking stays inside the budget: no match, and quickly */
    char *big = malloc(1 << 20);
    memset(big, 'a', 1 << 20);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int r = cap_of("(?:(?:(?:a{0,64}){0,64}){0,64})(b)", 0, big, 1 << 20, NULL, c);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double secs = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
    CHECK(r == 0 && secs < 20, "a catastrophic pattern on 1 MiB ends without a match (%.1f s)", secs);
    r = cap_of("x(a{1,64}a{1,64}a{1,64}a{1,64})y", 0, big, 1 << 20, NULL, c);
    CHECK(r == 0, "nested repeats without a match end");
    memcpy(big + (1 << 20) - 10, "href=\"9\"", 8);
    r = cap_of("href=\"([0-9])\"", 0, big, 1 << 20, NULL, c);
    CHECK(r == 1 && !strcmp(c, "9"), "a match at the end of 1 MiB");
    free(big);
    /* the capture */
    CHECK(ac_capture_ok("8.37.3", 6) && ac_capture_ok("7.12.4(19338)", 13) && ac_capture_ok("THUNDERBIRD_26_0", 16) && ac_capture_ok("a+b", 3), "captures ok");
    CHECK(!ac_capture_ok("..", 2) && !ac_capture_ok("a..b", 4) && !ac_capture_ok(".", 1) && !ac_capture_ok("a/b", 3) && !ac_capture_ok("a%2f", 4) &&
          !ac_capture_ok("a b", 3) && !ac_capture_ok("", 0) && !ac_capture_ok("a?b", 3) && !ac_capture_ok("a#b", 3), "bad captures refused");
    char e81[82];
    memset(e81, '1', 81);
    e81[81] = 0;
    CHECK(!ac_capture_ok(e81, 81) && ac_capture_ok(e81, 80), "80 at most");
}

static void test_paths(void) {
    char out[AC_PATH_MAX + 1];
    const char *caps[2] = { "7.12.4(19338)", "Mail-7.12.4_19338.apk" };
    CHECK(!ac_build_path("/O/r/releases/download/{{1}}/{{2}}", caps, 2, out, sizeof out) && !strcmp(out, "/O/r/releases/download/7.12.4(19338)/Mail-7.12.4_19338.apk"), "two captures: %s", out);
    CHECK(ac_build_path("/O/{{2}}", caps, 1, out, sizeof out), "a capture that isn't there");
    const char *dots[1] = { ".." };
    CHECK(ac_build_path("/a/{{1}}/b", dots, 1, out, sizeof out), "a .. capture refused");
    const char *one[1] = { "x" };
    CHECK(!ac_build_path("/mobile/stable/?C=M;O=D", one, 1, out, sizeof out), "a pinned query");
    CHECK(ac_path_ok("/a/b.apk") && !ac_path_ok("a/b") && !ac_path_ok("/a/../b") && !ac_path_ok("/a/./b") && !ac_path_ok("/a b") && !ac_path_ok("/a#b") &&
          !ac_path_ok("/a\\b") && !ac_path_ok("/a%2Fb") && !ac_path_ok("/a%2e%2e/b") && !ac_path_ok("/a%5Cb") && !ac_path_ok("/a%2") && ac_path_ok("/a/?x=..") , "paths");
    CHECK(ac_host_ok("updates.signal.org") && ac_host_ok("dl.teamviewer.com") && !ac_host_ok("localhost") && !ac_host_ok("10.0.0.1") && !ac_host_ok("a..b") &&
          !ac_host_ok("-a.org") && !ac_host_ok("A.org") && !ac_host_ok("a.org:443") && !ac_host_ok("user@a.org") && !ac_host_ok("a_b.org"), "hosts");
    /* numeric-looking names the resolver would read as an address (security review L5) */
    CHECK(!ac_host_ok("0x7f.1") && !ac_host_ok("0x7f.0x1") && !ac_host_ok("1.0xa") && !ac_host_ok("0x7f.0.0.1") && !ac_host_ok("017.1") &&
          !ac_host_ok("a.b1") && !ac_host_ok("a.b") && !ac_host_ok("example.org.") && !ac_host_ok("example.xn--p1ai"), "numeric-looking hosts refused");
    CHECK(ac_host_ok("a1.b2.example.io") && ac_host_ok("0x7f.example.com") && ac_host_ok("download-cdn.example.org"), "hosts with digits in a label accepted");
    /* the redirect policy */
    char h[256], p[4000];
    CHECK(acg_redirect_ok(1, "github.com", "https://release-assets.githubusercontent.com/github-production-release-asset/1/2?sp=r&sig=x", h, sizeof h, p, sizeof p) &&
          !strcmp(h, "release-assets.githubusercontent.com"), "github → release-assets");
    CHECK(acg_redirect_ok(1, "github.com", "https://objects.githubusercontent.com/x", h, sizeof h, p, sizeof p), "github → objects");
    CHECK(!acg_redirect_ok(0, "github.com", "https://objects.githubusercontent.com/x", h, sizeof h, p, sizeof p), "not a github entry");
    CHECK(!acg_redirect_ok(1, "updates.example.org", "https://objects.githubusercontent.com/x", h, sizeof h, p, sizeof p), "not from github.com");
    CHECK(!acg_redirect_ok(1, "github.com", "https://evil.example/x", h, sizeof h, p, sizeof p), "another host refused");
    CHECK(!acg_redirect_ok(1, "github.com", "http://objects.githubusercontent.com/x", h, sizeof h, p, sizeof p), "http refused");
    CHECK(!acg_redirect_ok(1, "github.com", "https://objects.githubusercontent.com:8443/x", h, sizeof h, p, sizeof p), "a port refused");
    CHECK(!acg_redirect_ok(1, "github.com", "https://objects.githubusercontent.com.evil.org/x", h, sizeof h, p, sizeof p), "a longer host refused");
    CHECK(!acg_redirect_ok(1, "github.com", "https://objects.githubusercontent.com/a b", h, sizeof h, p, sizeof p), "a space refused");
    /* the request shapes lord-fetch takes */
    AcgReq r = { .what = ACG_PAGE, .source = 0, .max = 4096 };
    snprintf(r.host, sizeof r.host, "updates.example.org");
    snprintf(r.path, sizeof r.path, "/android/latest.json");
    snprintf(r.regex, sizeof r.regex, "\"url\": \"(x)\"");
    CHECK(acg_request_ok(&r), "a page request");
    char json[16384];
    int jn = acg_request_json(&r, json, sizeof json);
    AcgReq back;
    CHECK(jn > 0 && !acg_request_parse(json, (size_t)jn, &back) && back.what == ACG_PAGE && !strcmp(back.regex, r.regex), "the request round trip: %s", json);
    r.max = (1 << 20) + 1;
    CHECK(!acg_request_ok(&r), "a page over 1 MiB refused");
    r.max = 4096;
    snprintf(r.regex, sizeof r.regex, "a+(x)");
    CHECK(!acg_request_ok(&r), "a regex outside the dialect refused");
    snprintf(r.regex, sizeof r.regex, "v/{{1}}/(x)");
    CHECK(!acg_request_ok(&r), "{{1}} without cap1 refused");
    snprintf(r.cap1, sizeof r.cap1, "1.0");
    CHECK(acg_request_ok(&r), "{{1}} with cap1");
    snprintf(r.cap1, sizeof r.cap1, "..");
    CHECK(!acg_request_ok(&r), "a .. cap1 refused");
    AcgReq a = { .what = ACG_APK, .max = 1024 };
    snprintf(a.host, sizeof a.host, "objects.githubusercontent.com");
    snprintf(a.path, sizeof a.path, "/x/y?sig=%%2Fabc&e=1");
    CHECK(acg_request_ok(&a), "an asset host's signed path");
    snprintf(a.host, sizeof a.host, "www.example.com");
    CHECK(!acg_request_ok(&a), "that path elsewhere refused");
    a.max = (2ULL << 30) + 1;
    snprintf(a.path, sizeof a.path, "/a.apk");
    CHECK(!acg_request_ok(&a), "an APK over 2 GiB refused");
    AcgReq ls = { .what = ACG_LIST };
    snprintf(ls.arch, sizeof ls.arch, "amd64");
    CHECK(acg_request_ok(&ls) && !strcmp(ls.host, "lordos.org") && !strcmp(ls.path, "/android/commercial-amd64.json"), "the list's fixed address");
    snprintf(ls.arch, sizeof ls.arch, "x86");
    CHECK(!acg_request_ok(&ls), "another arch refused");
    CHECK(acg_request_parse("{\"what\":\"head\",\"host\":\"a.org\",\"path\":\"/x\",\"extra\":1}", 52, &back), "an extra key refused");
    char hv[64];
    acg_clean_header("Wed, 08 Dec 2026 10:00:00 GMT", hv, sizeof hv);
    CHECK(!strcmp(hv, "Wed, 08 Dec 2026 10:00:00 GMT"), "a header kept");
    acg_clean_header("a\x01" "b", hv, sizeof hv);
    CHECK(!hv[0], "a control character drops the header");
}

static const char *verify_of(const char *out, AcVerify *v) { return ac_parse_verify(out, strlen(out), v) ? "refused" : NULL; }

static void test_decide(void) {
    AcList l;
    char why[200];
    CHECK(!ac_parse(list_text, strlen(list_text), "amd64", &l, why, sizeof why), "list: %s", why);
    const AcEntry *s = ac_find(&l, "org.example.signal"), *f = ac_find(&l, "org.example.fixed");
    AcVerify v;
    /* the bridge's apk_vlines shape */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SB "\t23\t" SA "\nL\t0\t" SA "\t1\nA\tarm64-v8a,x86_64\nE\tverified\t31\t0103\n", &v), "a rotated signer's answer");
    CHECK(v.nlin == 1 && v.linked[0] && v.code == 200 && v.scheme == 31 && v.alg == 0x0103, "parsed");
    CHECK(ac_decide(&l, s, &v, 1000, SC, 0) == NULL, "pinned current signer accepted");
    /* a rotation newer than the list: signer D, its lineage A, B (the list's) and verified from B, the current one */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SD "\t23\t" SA "," SB "\nL\t0\t" SA "\t1\nL\t1\t" SB "\t1\nA\tx86_64\nE\tverified\t31\t0104\n", &v), "a newer rotation");
    CHECK(ac_decide(&l, s, &v, 1000, SC, 0) == NULL, "a verified rotation extending the list's lineage from its current certificate accepted");
    /* the same with the original's link unverified (WhatsApp's DSA original): the prefix is compared by identity, only the
     * links from the current certificate on must verify */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SD "\t23\t" SB "\nL\t0\t" SA "\t0\nL\t1\t" SB "\t1\nA\tx86_64\nE\tverified\t31\t0104\n", &v), "a newer rotation behind a DSA original");
    CHECK(ac_decide(&l, s, &v, 1000, SC, 0) == NULL, "a rotation from the current certificate behind an unverified original accepted");
    /* a fork from the retired original: list current B, original A, lineage A, B; the APK signed by X with a verified
     * link A -> X (the security review's M1) */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SX "\t23\t" SA "\nL\t0\t" SA "\t1\nA\tx86_64\nE\tverified\t31\t0103\n", &v), "a fork from the original");
    CHECK(!strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "a rotation forking from the retired original refused");
    /* a fork through B's position by another certificate (A, D -> X) and a lineage that skips the original (B -> X) */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SX "\t23\t" SA "," SD "\nL\t0\t" SA "\t1\nL\t1\t" SD "\t1\nA\tx86_64\nE\tverified\t31\t0103\n", &v) &&
          !strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "a lineage that leaves the list's refused");
    CHECK(!verify_of("P\torg.example.signal\t200\t" SX "\t23\t" SB "\nL\t0\t" SB "\t1\nA\tx86_64\nE\tverified\t31\t0103\n", &v) &&
          !strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "a lineage without the list's original refused");
    /* the list's lineage present but the link from the current certificate unverified */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SX "\t23\t\nL\t0\t" SA "\t0\nL\t1\t" SB "\t0\nA\tx86_64\nE\tverified\t31\t0103\n", &v) &&
          !strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "an unverified link from the current certificate refused");
    /* a never-rotated app (lineage null, original = current A): its first rotation A -> D accepted; the signer unchanged too */
    const AcEntry *fx = ac_find(&l, "org.example.fixed");
    CHECK(!verify_of("P\torg.example.fixed\t200\t" SD "\t-1\t" SA "\nL\t0\t" SA "\t1\nA\t\nE\tverified\t31\t0103\n", &v) &&
          ac_decide(&l, fx, &v, 1000, SC, 0) == NULL, "the first rotation of a never-rotated app accepted");
    CHECK(!verify_of("P\torg.example.fixed\t200\t" SA "\t-1\t\nA\t\nE\tverified\t2\t0103\n", &v) &&
          ac_decide(&l, fx, &v, 1000, SC, 0) == NULL, "an unchanged signer accepted");
    /* the link from A isn't verified (DSA): refused, as the list doesn't pin D */
    CHECK(!verify_of("P\torg.example.signal\t200\t" SD "\t23\t\nL\t0\t" SA "\t0\nA\tx86_64\nE\tverified\t31\t0103\n", &v), "an unverified link");
    CHECK(!strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "an unverified link never hands over");
    CHECK(!verify_of("P\torg.example.signal\t200\t" SD "\t23\t\nA\tx86_64\nE\tverified\t3\t0103\n", &v), "an unrelated signer");
    CHECK(!strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "an unrelated certificate refused");
    CHECK(!verify_of("P\torg.example.other\t200\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103\n", &v), "another package");
    CHECK(!strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.apkMismatch"), "another package refused");
    CHECK(!verify_of("P\torg.example.signal\t99\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103\n", &v) && !strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.tooOld"), "below the floor");
    CHECK(!verify_of("P\torg.example.signal\t150\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103\n", &v) && !strcmp(ac_decide(&l, s, &v, 1000, SC, 200), "android.tooOld"), "a downgrade refused");
    CHECK(ac_decide(&l, s, &v, 1000, SC, 150) == NULL, "the same version again");
    CHECK(!verify_of("P\torg.example.signal\t200\t" SB "\t38\t\nA\t\nE\tverified\t3\t0103\n", &v) && !strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.incompatible"), "minSdk 38");
    CHECK(!verify_of("P\torg.example.signal\t200\t" SB "\t37\t\nA\t\nE\tverified\t3\t0103\n", &v) && ac_decide(&l, s, &v, 1000, SC, 0) == NULL, "minSdk 37 (Android 17) accepted");
    CHECK(!verify_of("P\torg.example.signal\t200\t" SB "\t-1\t\nA\tarm64-v8a\nE\tverified\t3\t0103\n", &v) && !strcmp(ac_decide(&l, s, &v, 1000, SC, 0), "android.incompatible"), "ARM only");
    CHECK(!verify_of("P\torg.example.signal\t200\t" SB "\t-1\t\nA\t\nE\tverified\t2\t0103\n", &v) && ac_decide(&l, s, &v, 1000, SC, 0) == NULL, "no native code");
    CHECK(!strcmp(ac_decide(&l, s, &v, 1048577, SC, 0), "android.tooBig"), "over max_size");
    CHECK(!verify_of("P\torg.example.fixed\t200\t" SA "\t-1\t\nA\t\nE\tverified\t2\t0103\n", &v), "fixed");
    CHECK(!strcmp(ac_decide(&l, f, &v, 1000, SX, 0), "android.revoked") && ac_decide(&l, f, &v, 1000, SC, 0) == NULL, "revoked");
    /* malformed answers */
    static const char *const bad_out[] = {
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\t\n",                                       /* no E */
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103\nP\tx.y\t1\t" SA "\t1\t\n", /* after E */
        "P\torg.example.signal\t200\t" SB "\t23\t\nE\tverified\t3\t0103\n",                       /* no A */
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\t\nE\tverified\t1\t0103\n",                  /* v1 */
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\t\nE\tverified\t3\t0301\n",                  /* DSA */
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\tx86_64,arm64-v8a\nE\tverified\t3\t0103\n",  /* out of order */
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\tmips128\nE\tverified\t3\t0103\n",           /* unknown ABI */
        "P\torg.example.signal\t200\t" SB "\t23\t" SA "\nA\t\nE\tverified\t3\t0103\n",            /* lineage without L */
        "P\torg.example.signal\t200\t" SB "\t23\t\nL\t0\t" SA "\t1\nA\t\nE\tverified\t3\t0103\n", /* flag 1 not in P */
        "P\torg.example.signal\t200\t" SB "\t23\t\nL\t0\t" SB "\t0\nA\t\nE\tverified\t3\t0103\n", /* the signer as L */
        "P\torg.example.signal\t200\t" SB "\t23\t\nL\t1\t" SA "\t0\nA\t\nE\tverified\t3\t0103\n", /* index */
        "P\torg.example.signal\t0200\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103\n",                 /* leading zero */
        "P\torg.example.signal\t200\t" SB "\t23\nA\t\nE\tverified\t3\t0103\n",                    /* 4 fields */
        "P\t../x\t200\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103\n",
        "P\torg.example.signal\t200\t" SB "\t23\t\nA\t\nE\tverified\t3\t0103",                    /* no last newline */
        NULL };
    for (int i = 0; bad_out[i]; i++) CHECK(ac_parse_verify(bad_out[i], strlen(bad_out[i]), &v) != 0, "bad answer %d refused", i);
    ac_free(&l);
}

static void test_meta(void) {
    AsMeta a = { .length = 10 }, b = { .length = 10 };
    snprintf(a.caps, sizeof a.caps, "1.0");
    snprintf(b.caps, sizeof b.caps, "1.0");
    CHECK(!as_meta_update(0, &a, &b), "same capture");
    snprintf(b.caps, sizeof b.caps, "1.1");
    CHECK(as_meta_update(0, &a, &b), "a new capture");
    b.caps[0] = 0;
    CHECK(!as_meta_update(0, &a, &b), "no update information says nothing");
    AsMeta fi = { .length = 100 }, fl = { .length = 100 };
    snprintf(fi.modified, sizeof fi.modified, "Mon");
    snprintf(fl.modified, sizeof fl.modified, "Mon");
    CHECK(!as_meta_update(1, &fi, &fl), "fixed: same headers");
    fl.length = 101;
    CHECK(as_meta_update(1, &fi, &fl), "fixed: another length");
    fl.length = 100;
    snprintf(fl.modified, sizeof fl.modified, "Tue");
    CHECK(as_meta_update(1, &fi, &fl), "fixed: another date");
    AsMeta none = { .length = -1 };
    CHECK(!as_meta_update(1, &fi, &none), "fixed: a failed check says nothing");
    const char *txt = "org.a.b\t1.0|x.apk\t-1\t\t\t" SA "\thost.org\nbad line\norg.c.d\t\t5\tMon\tW/\"e\"\t\t\n";
    AsMeta m[4];
    int k = as_meta_parse(txt, strlen(txt), m, 4);
    CHECK(k == 2 && !strcmp(m[0].caps, "1.0|x.apk") && m[1].length == 5 && !strcmp(m[1].etag, "W/\"e\""), "meta.tsv: %d", k);
}

/* ---- the real lord-fdroid --apk-verify on LordOS-bridge's synthetic fixtures (tests/fixtures/fdroid/vapks, test keys
 * only, no vendor APK): its answer matches expected.txt, ac_parse_verify takes every "ok" answer, and the decision accepts
 * a rotation verified from a current certificate, refuses one behind an unverified link and a fork from a retired
 * original ---- */
static void test_vapks(void) {
    FILE *ex = fopen("tests/fixtures/fdroid/vapks/expected.txt", "r");
    if (access("build/lord-fdroid", X_OK) || !ex) { printf("acomm-test: --apk-verify fixtures skipped: needs build/lord-fdroid\n"); if (ex) fclose(ex); return; }
    char line[4096];
    int n = 0;
    static AcList l;
    char why[200];
    CHECK(!ac_parse(list_text, strlen(list_text), "amd64", &l, why, sizeof why), "list: %s", why);
    /* a never-rotated app whose current certificate is the fixtures' 9f02… (the list doesn't know the rotated certificate
     * yet), and the same app in a list that already rotated it away to C (9f02… retired: the fixtures' rotation forks) */
    AcEntry e = *ac_find(&l, "org.example.signal"), fork;
    e.pkg = "org.example.verified";
    snprintf(e.orig, sizeof e.orig, "9f02f89c088547b11aa28b82793930d42b6b6891572f8b143fab922251b43f75");
    snprintf(e.cur[0], sizeof e.cur[0], "%s", e.orig);
    e.ncur = 1;
    e.nlin = 0;
    e.floor = 1;
    fork = e;
    snprintf(fork.cur[0], sizeof fork.cur[0], "%s", SC);
    fork.nlin = 2;
    snprintf(fork.lin[0], sizeof fork.lin[0], "%s", e.orig);
    snprintf(fork.lin[1], sizeof fork.lin[1], "%s", SC);
    int nrot = 0;
    while (fgets(line, sizeof line, ex)) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *name = line, *t = strchr(line, '\t');
        if (!t) continue;
        *t++ = 0;
        int ok = !strncmp(t, "ok\t", 3);
        char cmd[4800];
        snprintf(cmd, sizeof cmd, "build/lord-fdroid --apk-verify < tests/fixtures/fdroid/vapks/%s > " T "/v.out 2>/dev/null", name);
        sh("mkdir -p " T);
        int rc = system(cmd);
        FILE *o = fopen(T "/v.out", "rb");
        char out[4096] = "";
        size_t k = o ? fread(out, 1, sizeof out - 1, o) : 0;
        if (o) fclose(o);
        out[k] = 0;
        if (ok) {
            char want[4096];
            snprintf(want, sizeof want, "%s", t + 3);
            for (char *c = want; *c; c++) if (*c == '|') *c = '\n';
            CHECK(rc == 0 && !strcmp(out, want), "%s: lord-fdroid's answer\n%s\nwanted\n%s", name, out, want);
            AcVerify v;
            CHECK(!ac_parse_verify(out, k, &v), "%s: ac_parse_verify takes it", name);
            if (!strcmp(name, "v31-rotated.apk") || !strcmp(name, "v31-three.apk") || !strcmp(name, "v3-rotated.apk"))
            {
                CHECK(ac_decide(&l, &e, &v, 1000, SX, 0) == NULL, "%s: a rotation verified from the current certificate accepted", name);
                CHECK(ac_decide(&l, &fork, &v, 1000, SX, 0) != NULL, "%s: a rotation forking from a retired original refused", name);
                nrot++;
            }
            if (!strcmp(name, "v31-unverified-link.apk"))
                CHECK(ac_decide(&l, &e, &v, 1000, SX, 0) != NULL, "%s: an unverified link refused", name);
        } else CHECK(rc != 0 && k == 0, "%s: refused with nothing on stdout", name);
        n++;
    }
    fclose(ex);
    CHECK(n >= 30 && nrot == 3, "fixtures read: %d, rotations %d", n, nrot);
    ac_free(&l);
}

/* ---- the jobs ---- */

static char home[600];
static char page_signal[200] = "\"url\": \"https://updates.example.org/android/Signal-8.37.3.apk\"";
static char gh_tag[200] = "https://github.com/Example/android-mail/releases/tag/7.12.4(19338)";
static char gh_assets[300] = "<a href=\"/Example/android-mail/releases/download/7.12.4(19338)/Mail-7.12.4_19338.apk\">";
static char gh_location[400] = "https://release-assets.githubusercontent.com/github-production-release-asset/1/2?sp=r&sig=abc";
static long long head_len = 4242;
static char last_apk_host[256], last_apk_path[4000];
static int requests[5], fail_list;
static int fake_acomm(const AcgReq *r, int wfd, AcgResult *res, char err[ASJ_ERR_MAX]) {
    requests[r->what]++;
    const char *body = NULL;
    if (r->what == ACG_LIST) {
        if (fail_list == 1) { snprintf(err, ASJ_ERR_MAX, "android.noList"); return -1; }    /* a 404: nothing published */
        if (fail_list == 2) { snprintf(err, ASJ_ERR_MAX, "android.net"); return -1; }
        body = list_text;
    }
    else if (r->what == ACG_SIG) body = list_sig;
    else if (r->what == ACG_HEAD) { res->length = head_len; snprintf(res->modified, sizeof res->modified, "Mon, 07 Dec 2026"); return 0; }
    else if (r->what == ACG_PAGE) {
        const char *src = !strcmp(r->host, "updates.example.org") ? page_signal : r->source ? gh_tag : gh_assets;
        AcRe re;
        size_t o, l;
        if (ac_re_compile(r->regex, r->cap1[0] != 0, &re, NULL, 0) || !ac_re_match(&re, src, strlen(src), r->cap1[0] ? r->cap1 : NULL, &o, &l)) {
            snprintf(err, ASJ_ERR_MAX, "android.noUpdateInfo");
            return -1;
        }
        snprintf(res->capture, sizeof res->capture, "%.*s", (int)l, src + o);
        return 0;
    } else {
        snprintf(last_apk_host, sizeof last_apk_host, "%s", r->host);
        snprintf(last_apk_path, sizeof last_apk_path, "%s", r->path);
        if (!strcmp(r->host, "github.com")) { snprintf(res->location, sizeof res->location, "%s", gh_location); return 1; }
        body = "PK\x03\x04 an APK's bytes";
        res->length = (long long)strlen(body);
        snprintf(res->modified, sizeof res->modified, "Mon, 07 Dec 2026");
    }
    size_t n = strlen(body);
    if (write(wfd, body, n) != (ssize_t)n) return -1;
    res->bytes = n;
    return 0;
}

static int ready = 1;
static int android_ready(void) { return ready; }
static int android_running(void) { return 1; }
static char sent_arg[400];
static int sent;
static int admin_send(const char *action, const char *arg, size_t len) {
    (void)action;
    snprintf(sent_arg, sizeof sent_arg, "%.*s", (int)len, arg);
    sent++;
    return 91;
}
static const char *lang(void) { return "en"; }

/* How long a job or the queue may take to end. Generous on purpose: every job fsyncs the files it writes (the list, its
 * signature, the anti-rollback state, the APK), and under a parallel test run on a busy spinning disk one fsync can
 * take seconds. A fixed 12 s wait once timed out there, the next jobs then raced the one still running, and up to 16
 * checks failed at random. A wait returns as soon as the job ends, so a fast machine pays nothing for this. */
#define JOB_WAIT_S 180
static double mono_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }

static AsjEvent ends[64];
static int nends;
static const AsjEvent *end_of(int job) {
    for (double end = mono_s() + JOB_WAIT_S; mono_s() < end;) {
        AsjEvent e[64];
        for (int k; (k = asj_take(e, 64)) > 0;)
            for (int i = 0; i < k; i++) if (e[i].state && nends < 64) ends[nends++] = e[i];
        for (int i = nends - 1; i >= 0; i--) if (ends[i].job == job) return &ends[i];
        asj_poll();
        if (sent) { sent = 0; asj_admin_reply(91, "OK", "android.installed"); }
        usleep(20000);
    }
    printf("acomm-test: job %d didn't end within %d s\n", job, JOB_WAIT_S);
    return NULL;
}
static void wait_idle(void) { CHECK(asj_wait_idle(JOB_WAIT_S * 1000) == 0, "the job queue went idle within %d s", JOB_WAIT_S); }
static const char *err_of(int job) { const AsjEvent *e = end_of(job); return !e ? "(no end)" : e->state > 0 ? "" : e->error; }

static void set_verify(const char *out) {
    FILE *f = fopen(T "/verify.out", "w");
    if (f) { fputs(out, f); fclose(f); }
}

static void test_jobs(void) {
    sh("rm -rf " T " && mkdir -p " T "/home");
    char cwd[400];
    if (!getcwd(cwd, sizeof cwd)) return;
    snprintf(home, sizeof home, "%s/" T "/home", cwd);
    char fake[700], script[1600];
    snprintf(fake, sizeof fake, "%s/" T "/lord-fdroid", cwd);
    snprintf(script, sizeof script, "#!/bin/sh\n/bin/cat >/dev/null\n/bin/cat '%s/" T "/verify.out'\n", cwd);
    FILE *f = fopen(fake, "w");
    if (!f) return;
    fputs(script, f);
    fclose(f);
    chmod(fake, 0755);
    asj_set_acomm(fake_acomm);
    AsjCfg cfg = { .home = home, .fetch_bin = "", .fdroid_bin = fake, .lang = lang, .android_ready = android_ready,
                   .android_running = android_running, .admin_send = admin_send, .release_key = pub };
    CHECK(asj_init(&cfg) == 0, "init");
    /* F-Droid and IzzyOnDroid off: their refresh would need the real helpers */
    CHECK(!asj_set_repo(0, 0) && !asj_set_repo(1, 0), "the two repositories off");
    wait_idle();
    char err[ASJ_ERR_MAX];
    /* nothing fetched yet */
    asj_lock();
    CHECK(asj_comm_list() == NULL, "no list before a refresh");
    asj_unlock();
    CHECK(asj_install(AS_REPO_COMM, "org.example.signal", 0, err) == 0 && !strcmp(err, "android.unknownApp"), "unknown before the list: %s", err);
    /* the refresh */
    int job = asj_refresh();
    CHECK(job > 0 && !err_of(job)[0], "refresh: %s", err_of(job));
    asj_lock();
    const AcList *l = asj_comm_list();
    CHECK(l && l->nentries == 3 && l->sequence == 3, "the list is in use");
    asj_unlock();
    CHECK(requests[ACG_LIST] == 1 && requests[ACG_SIG] == 1 && requests[ACG_PAGE] == 0 && requests[ACG_HEAD] == 0, "the daily refresh asks no vendor");
    AsjRepo rp;
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(rp.on && rp.apps == 3 && !rp.error[0] && rp.updated == 1796688000000LL, "repo row: on %d apps %d err %s updated %lld", rp.on, rp.apps, rp.error, rp.updated);
    /* a replay: an older sequence, properly signed */
    char keep[65536], keepsig[100];
    memcpy(keep, list_text, sizeof keep);
    memcpy(keepsig, list_sig, sizeof keepsig);
    make_list(list_text, sizeof list_text, "amd64", 2, "2027-03-08T00:00:00Z", E_FIXED, "");
    sign(list_text, list_sig);
    job = asj_refresh();
    err_of(job);
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(!strcmp(rp.error, "android.replay"), "replay refused (on its own row): %s", rp.error);
    asj_lock();
    CHECK(asj_comm_list() && asj_comm_list()->sequence == 3, "the accepted list stays");
    asj_unlock();
    /* a bad signature */
    memcpy(list_text, keep, sizeof keep);
    memcpy(list_sig, keepsig, sizeof keepsig);
    list_sig[5] = list_sig[5] == 'A' ? 'B' : 'A';
    job = asj_refresh();
    err_of(job);
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(!strcmp(rp.error, "android.signature"), "a bad signature refused (on its own row): %s", rp.error);
    /* another arch */
    make_list(list_text, sizeof list_text, "arm64", 9, "2027-03-08T00:00:00Z", E_FIXED, "");
    sign(list_text, list_sig);
    job = asj_refresh();
    err_of(job);
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(!strcmp(rp.error, "android.signature"), "another arch's list refused (on its own row): %s", rp.error);
    /* expired: still used, marked */
    make_list(list_text, sizeof list_text, "amd64", 4, "2026-12-09T00:00:00Z", ALL, "");
    sign(list_text, list_sig);
    job = asj_refresh();
    CHECK(!err_of(job)[0], "an expired list is accepted: %s", err_of(job));
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(rp.expired && rp.apps == 3, "marked out of date");
    memcpy(list_text, keep, sizeof keep);
    make_list(list_text, sizeof list_text, "amd64", 5, "2027-03-08T00:00:00Z", ALL, ",\"revoked\":[{\"package\":\"org.example.fixed\",\"sha256\":\"" SX "\"}]");
    sign(list_text, list_sig);
    job = asj_refresh();
    CHECK(!err_of(job)[0], "seq 5: %s", err_of(job));
    /* the state file gone or corrupt (security review L2): the floor is the cached list's own sequence, never 0 */
    {
        char s5[65536], s5sig[100], sp[800];
        memcpy(s5, list_text, sizeof s5);
        memcpy(s5sig, list_sig, sizeof s5sig);
        snprintf(sp, sizeof sp, "%s/.local/share/lordos/android/store/commercial/state", home);
        for (int round = 0; round < 2; round++) {
            if (round == 0) unlink(sp);
            else { FILE *x = fopen(sp, "w"); if (x) { fputs("garbage\n", x); fclose(x); } }
            make_list(list_text, sizeof list_text, "amd64", round ? 4 : 3, "2027-03-08T00:00:00Z", ALL, "");
            sign(list_text, list_sig);
            job = asj_refresh();
            err_of(job);
            asj_repo(AS_REPO_COMM, &rp);
            CHECK(!strcmp(rp.error, "android.replay"), "state %s: an older signed list refused: %s", round ? "corrupt" : "deleted", rp.error);
            memcpy(list_text, s5, sizeof s5);
            memcpy(list_sig, s5sig, sizeof s5sig);
            job = asj_refresh();
            CHECK(!err_of(job)[0], "state %s: the same list again accepted: %s", round ? "corrupt" : "deleted", err_of(job));
            FILE *x = fopen(sp, "r");
            char line[200] = "";
            if (x) { if (!fgets(line, sizeof line, x)) line[0] = 0; fclose(x); }
            CHECK(!strncmp(line, "5 ", 2), "state %s: written again: %s", round ? "corrupt" : "deleted", line);
        }
        /* the state gone and the cached list tampered with too: nothing verifies, the compiled floor still holds */
        unlink(sp);
        snprintf(sp, sizeof sp, "%s/.local/share/lordos/android/store/commercial/list.json.sig", home);
        unlink(sp);
        char s6[65536], s6sig[100];
        make_list(s6, sizeof s6, "amd64", 6, "2027-03-08T00:00:00Z", ALL, ",\"revoked\":[{\"package\":\"org.example.fixed\",\"sha256\":\"" SX "\"}]");
        sign(s6, s6sig);
        memcpy(list_text, s6, sizeof s6);
        memcpy(list_sig, s6sig, sizeof s6sig);
        job = asj_refresh();
        CHECK(!err_of(job)[0], "no state, no verifiable cache: a newer list accepted: %s", err_of(job));
        memcpy(list_text, s5, sizeof s5);
        memcpy(list_sig, s5sig, sizeof s5sig);
        job = asj_refresh();
        err_of(job);
        asj_repo(AS_REPO_COMM, &rp);
        CHECK(!strcmp(rp.error, "android.replay"), "then seq 5 is older: %s", rp.error);
        memcpy(list_text, s6, sizeof s6);                /* what the rest serves */
        memcpy(list_sig, s6sig, sizeof s6sig);
        job = asj_refresh();
        CHECK(!err_of(job)[0], "seq 6 again: %s", err_of(job));
    }
    /* the cache read again after a reset (checked in full) */
    asj_reset();
    CHECK(asj_init(&cfg) == 0, "init again");
    job = asj_ensure_loaded();
    CHECK(job > 0 && !err_of(job)[0], "load");
    asj_lock();
    CHECK(asj_comm_list() && asj_comm_list()->sequence == 6, "the cached list, checked again");
    asj_unlock();
    /* the cache tampered with: not used */
    {
        char p[800];
        snprintf(p, sizeof p, "%s/.local/share/lordos/android/store/commercial/list.json", home);
        FILE *x = fopen(p, "r+");
        if (x) { fseek(x, 20, SEEK_SET); fputc('Z', x); fclose(x); }
        asj_reset();
        asj_init(&cfg);
        job = asj_ensure_loaded();
        err_of(job);
        asj_lock();
        CHECK(asj_comm_list() == NULL, "a changed cached list isn't used");
        asj_unlock();
        job = asj_refresh();
        CHECK(!err_of(job)[0], "fetched again: %s", err_of(job));
    }
    /* no list published (a 404) or the network down: the refresh still ends done, the cached list stays in use */
    fail_list = 1;
    job = asj_refresh();
    CHECK(!err_of(job)[0], "no list published: the refresh is done: %s", err_of(job));
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(!rp.error[0] && rp.apps == 3, "no list published: quiet, the cache stays (%s)", rp.error);
    fail_list = 2;
    job = asj_refresh();
    CHECK(!err_of(job)[0], "the list unreachable: the repositories' refresh isn't failed: %s", err_of(job));
    asj_repo(AS_REPO_COMM, &rp);
    CHECK(!strcmp(rp.error, "android.net") && rp.apps == 3, "unreachable: said on its own row, the cache stays (%s)", rp.error);
    fail_list = 0;
    job = asj_refresh();
    err_of(job);
    /* installs */
    CHECK(asj_install(AS_REPO_COMM, "org.example.signal", 5, err) == 0, "a code other than 0 refused");
    CHECK(asj_install(AS_REPO_COMM, "org.example.nothere", 0, err) == 0 && !strcmp(err, "android.unknownApp"), "not in the list");
    CHECK(asj_install(0, "org.example.signal", 0, err) == 0, "code 0 only for commercial");
    set_verify("P\torg.example.signal\t178601\t" SB "\t23\t" SA "\nL\t0\t" SA "\t1\nA\tx86_64\nE\tverified\t31\t0103\n");
    job = asj_install(AS_REPO_COMM, "org.example.signal", 0, err);
    CHECK(job > 0, "install queued: %s", err);
    CHECK(!err_of(job)[0], "installed: %s", err_of(job));
    CHECK(!strcmp(last_apk_host, "updates.example.org") && !strcmp(last_apk_path, "/android/Signal-8.37.3.apk"), "the URL built from the rule: %s%s", last_apk_host, last_apk_path);
    CHECK(!strncmp(sent_arg, "org.example.signal 178601 ", 26), "the admin request: %s", sent_arg);
    AsInst in[8];
    int k = asj_installed(in, 8);
    CHECK(k == 1 && !strcmp(in[0].repo, "commercial") && in[0].code == 178601, "installed.tsv: %d %s", k, k ? in[0].repo : "");
    int up = 0;
    char latest[AC_CAPTURE_MAX + 1], sha[65], host[254];
    asj_lock();
    asj_comm_info("org.example.signal", &up, latest, sha, host);
    asj_unlock();
    CHECK(!up && !strcmp(latest, "8.37.3") && !strcmp(host, "updates.example.org") && strlen(sha) == 64, "info after install: %d %s %s", up, latest, host);
    /* a newer version appears: found only by the person's check */
    snprintf(page_signal, sizeof page_signal, "\"url\": \"https://updates.example.org/android/Signal-8.38.0.apk\"");
    job = asj_refresh();
    err_of(job);
    asj_lock();
    asj_comm_info("org.example.signal", &up, latest, sha, host);
    asj_unlock();
    CHECK(!up, "the daily refresh doesn't ask the vendor");
    job = asj_refresh_ex(1);
    CHECK(!err_of(job)[0], "refresh with updates: %s", err_of(job));
    asj_lock();
    asj_comm_info("org.example.signal", &up, latest, sha, host);
    asj_unlock();
    CHECK(up && !strcmp(latest, "8.38.0"), "the update is seen: %d %s", up, latest);
    /* a downgrade: the APK served is older than the installed one */
    set_verify("P\torg.example.signal\t170000\t" SB "\t23\t" SA "\nL\t0\t" SA "\t1\nA\tx86_64\nE\tverified\t31\t0103\n");
    job = asj_install(AS_REPO_COMM, "org.example.signal", 0, err);
    CHECK(!strcmp(err_of(job), "android.tooOld"), "a downgrade refused: %s", err_of(job));
    /* an unrelated signer */
    set_verify("P\torg.example.signal\t180000\t" SD "\t23\t\nA\tx86_64\nE\tverified\t3\t0103\n");
    job = asj_install(AS_REPO_COMM, "org.example.signal", 0, err);
    CHECK(!strcmp(err_of(job), "android.apkMismatch"), "an unrelated signer refused: %s", err_of(job));
    /* lord-fdroid's answer malformed */
    set_verify("P\torg.example.signal\t180000\t" SB "\t23\t\n");
    job = asj_install(AS_REPO_COMM, "org.example.signal", 0, err);
    CHECK(!strcmp(err_of(job), "android.apkMismatch"), "a malformed answer refused: %s", err_of(job));
    /* the rule finds nothing */
    snprintf(page_signal, sizeof page_signal, "nothing here");
    job = asj_install(AS_REPO_COMM, "org.example.signal", 0, err);
    CHECK(!strcmp(err_of(job), "android.noUpdateInfo"), "no update information: %s", err_of(job));
    /* updates only from the origin it was installed from (security review L1): the app recorded as F-Droid's is refused
     * by the commercial job before any vendor is asked, and its stale commercial records go */
    {
        int st = as_open_dir(home);
        CHECK(st >= 0 && !as_installed_set(st, "org.example.signal", 178601, "fdroid", 1), "the record says F-Droid");
        int pages = requests[ACG_PAGE], apks = requests[ACG_APK];
        job = asj_install(AS_REPO_COMM, "org.example.signal", 0, err);
        CHECK(job > 0 && !strcmp(err_of(job), "android.otherOrigin"), "installed from F-Droid: refused here: %s", err_of(job));
        CHECK(requests[ACG_PAGE] == pages && requests[ACG_APK] == apks, "nothing asked of the vendor");
        asj_lock();
        asj_comm_info("org.example.signal", &up, latest, sha, host);
        asj_unlock();
        CHECK(!sha[0] && !host[0], "its stale commercial records dropped: %s %s", sha, host);
        CHECK(!as_installed_set(st, "org.example.signal", 178601, "commercial", 1), "the record says commercial again");
        if (st >= 0) close(st);
    }
    /* github: two steps and the asset hop */
    set_verify("P\torg.example.mail\t5000\t" SA "\t23\t\nA\t\nE\tverified\t3\t0104\n");
    job = asj_install(AS_REPO_COMM, "org.example.mail", 0, err);
    CHECK(!err_of(job)[0], "github install: %s", err_of(job));
    CHECK(!strcmp(last_apk_host, "release-assets.githubusercontent.com"), "the asset host after the hop: %s", last_apk_host);
    asj_lock();
    asj_comm_info("org.example.mail", &up, latest, sha, host);
    asj_unlock();
    CHECK(!strcmp(latest, "7.12.4(19338)") && !strcmp(host, "release-assets.githubusercontent.com"), "github info: %s %s", latest, host);
    snprintf(gh_location, sizeof gh_location, "https://evil.example.org/x.apk");
    job = asj_install(AS_REPO_COMM, "org.example.mail", 0, err);
    CHECK(!strcmp(err_of(job), "android.net") && strcmp(last_apk_host, "evil.example.org"), "a hop to another host refused: %s", err_of(job));
    /* fixed: headers decide */
    set_verify("P\torg.example.fixed\t300\t" SA "\t23\t\nA\t\nE\tverified\t3\t0103\n");
    job = asj_install(AS_REPO_COMM, "org.example.fixed", 0, err);
    CHECK(!err_of(job)[0], "fixed install: %s", err_of(job));
    int heads = requests[ACG_HEAD];
    job = asj_refresh_ex(1);
    err_of(job);
    asj_lock();
    asj_comm_info("org.example.fixed", &up, latest, sha, host);
    asj_unlock();
    CHECK(requests[ACG_HEAD] == heads + 1, "one header request for the fixed entry");
    CHECK(up, "fixed: another Content-Length is an update (%lld vs the APK's)", head_len);
    /* the icon, from the list */
    job = asj_asset(AS_REPO_COMM, "org.example.signal", 0, 0, err);
    CHECK(job > 0, "icon job: %s", err);
    const AsjEvent *e = end_of(job);
    CHECK(e && e->state > 0 && strstr(e->file, "/assets/") && strstr(e->file, ".png"), "icon file: %s", e ? e->file : "");
    CHECK(asj_asset(AS_REPO_COMM, "org.example.signal", 1, 0, err) == 0, "no screenshots");
    /* the switch: off forgets the list */
    CHECK(!asj_set_repo(AS_REPO_COMM, 0), "off");
    wait_idle();
    asj_lock();
    CHECK(asj_comm_list() == NULL, "off: no list in use");
    asj_unlock();
    int before = requests[ACG_LIST];
    job = asj_refresh();
    err_of(job);
    CHECK(requests[ACG_LIST] == before, "off: the refresh doesn't fetch it");
    CHECK(!asj_set_repo(AS_REPO_COMM, 1), "on again");
    wait_idle();
    wait_idle();
    asj_reset();
}

int main(void) {
    for (int i = 0; i < 32; i++) seed[i] = (uint8_t)(i * 7 + 1);
    ed25519_public(seed, pub);
    uint8_t s2[32];
    for (int i = 0; i < 32; i++) s2[i] = (uint8_t)(i + 99);
    ed25519_public(s2, other_pub);
    test_list();
    test_rule();
    test_paths();
    test_decide();
    test_meta();
    test_vapks();
    test_jobs();
    printf("acomm-test: %d passed, %d failed\n", good, bad);
    return bad ? 1 : 0;
}
