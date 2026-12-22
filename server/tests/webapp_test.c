/* webapp_test.c — lord-web's pure parts (src/web, docs/WEBAPPS.md) without WebKit: the addresses (weburl.c: what is
 * an app address, origins, the scope prefix), argv and the probe's request line (webargs.c), the probe's
 * answer and the icon check (webmanifest.c), the download names (webdl.c), the wheel and touchpad (webaxis.c), the
 * title's unread count, the user agent and the notification sound (webpage.c), the files of a drop (webdrop.c), what a
 * paste takes from the session's clipboard (webclip.c: the text type, its charset, the file list) and
 * the registry's optional tray and notifySound, and the Edit commands and context menu items lord-server and lord-web
 * pass each other (webedit.c), and the color scheme lord-server tells lord-web and the script that carries it to the
 * page (webscheme.c), and the catalog folder for its own words (weblangid.h), and an app that is offline (weboffline.h:
 * which load errors mean no network, the retry's delay, lord-web's own page; #144), and the developer tools (webinspect.c:
 * the developer mode file, the inspector's address, who listens on its port; webguard.c: the gate in front of it). The
 * rest of the registry file (webreg.c,
 * shared with lord-server) is tests/webreg_test.c's.
 *
 *   make -C server build/webapp-test        (also in `make test`; needs no WPE) */
#include "../src/web/webargs.h"
#include "../src/web/webaxis.h"
#include "../src/web/webclip.h"
#include "../src/web/webdrop.h"
#include "../src/web/webedit.h"
#include "../src/web/webframe.h"
#include "../src/web/webguard.h"
#include "../src/web/webinspect.h"
#include "../src/web/webpage.h"
#include "../src/web/webdl.h"
#include "../src/web/weblangid.h"
#include "../src/web/webmanifest.h"
#include "../src/web/weboffline.h"
#include "../src/web/webreg.h"
#include "../src/web/webscheme.h"
#include "../src/web/websearch.h"
#include "../src/spellang.h"
#include "../src/web/weburl.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the language of lord-web's own words: two or three letters (fil_PH → fil, not fi), Chinese by script, English otherwise */
static void test_lang_id(void) {
    static const char *const cases[][2] = {
        { "pt_BR.UTF-8", "pt" }, { "fil_PH.UTF-8", "fil" }, { "fil_PH", "fil" }, { "fi_FI.UTF-8", "fi" },
        { "ca_ES.UTF-8@valencia", "ca" }, { "sw", "sw" }, { "lt.UTF-8", "lt" }, { "zh_TW.UTF-8", "zh-Hant" },
        { "zh_HK", "zh-Hant" }, { "zh_MO.UTF-8", "zh-Hant" }, { "zh_CN.UTF-8", "zh-Hans" }, { "zh_SG", "zh-Hans" },
        { "zh", "zh-Hans" }, { "C.UTF-8", "en" }, { "C", "en" }, { "POSIX", "en" }, { "", "en" }, { "e", "en" },
        { "filx_PH", "en" }, { "Fil_PH", "en" }, { "pt-BR", "en" }, { "../x", "en" }, { "en_US.UTF-8", "en" },
        { "es_ES.UTF-8", "es-ES" }, { "es_ES", "es-ES" }, { "es_ES@euro", "es-ES" }, { "es_AR.UTF-8", "es" }, { "es_MX", "es" },
        { "es_ESX", "es" }, { "es", "es" },
    };
    char out[WEBLANG_ID_MAX];
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        weblang_id(cases[i][0], out);
        CHECK(!strcmp(out, cases[i][1]), "weblang_id(%s) = %s, want %s", cases[i][0], out, cases[i][1]);
    }
    weblang_id(NULL, out);
    CHECK(!strcmp(out, "en"), "weblang_id(NULL)");
}

static void test_url(void) {
    WebUrl u;
    CHECK(!weburl_parse("https://Web.Example.COM/a?b#c", &u) && u.https && !strcmp(u.host, "web.example.com") && u.port == 0, "parse");
    CHECK(u.path_len == 4 && !strncmp(u.path, "/a?b", 4), "path without the fragment");
    CHECK(!weburl_parse("https://example.com:443/", &u) && u.port == 0, "default port");
    CHECK(!weburl_parse("https://example.com:8443", &u) && u.port == 8443 && u.path_len == 0, "port");
    CHECK(!weburl_parse("http://[::1]:8080/x", &u) && !strcmp(u.host, "[::1]") && weburl_is_local(&u), "ipv6");
    const char *bad[] = { "ftp://example.com/", "https:/example.com", "https://", "https://user@example.com/",
                          "https://exa mple.com/", "https://example.com/a b", "https://example.com:0/", "https://example.com:65536/",
                          "https://example.com:/", "https://exa_mple.com/", "https://.example.com/", "https://a..b/",
                          "https://example.com\\@evil/", "https://ex\xc3\xa1mple.com/", "https://[::1/", "https://[zz]/",
                          "javascript:alert(1)", "https://example.com:12a/", NULL };
    for (int i = 0; bad[i]; i++) CHECK(weburl_parse(bad[i], &u), "refused: %s", bad[i]);
    char longurl[WEBURL_MAX + 32] = "https://example.com/";
    memset(longurl + 20, 'a', WEBURL_MAX);
    longurl[WEBURL_MAX + 1] = 0;
    CHECK(weburl_parse(longurl, &u), "too long");

    CHECK(weburl_app_ok("https://example.com/"), "https");
    CHECK(!weburl_app_ok("http://example.com/"), "plain http elsewhere");
    CHECK(weburl_app_ok("http://localhost:8000/") && weburl_app_ok("http://127.0.0.1/"), "http on this computer");

    char o[WEBURL_ORIGIN_MAX + 1];
    CHECK(!weburl_origin("HTTPS://Example.com:443/x", o, sizeof o) && !strcmp(o, "https://example.com"), "origin %s", o);
    CHECK(!weburl_origin("http://localhost:8000/x", o, sizeof o) && !strcmp(o, "http://localhost:8000"), "origin port %s", o);
    CHECK(weburl_same_origin("https://a.example/x", "https://A.example:443/y"), "same origin");
    CHECK(!weburl_same_origin("https://a.example/", "http://a.example/"), "scheme differs");
    CHECK(!weburl_same_origin("https://a.example/", "https://a.example:8443/"), "port differs");

    {
        char pat[WEBURL_MAX + 16];
        CHECK(!weburl_scope_pattern("https://web.example.com/", pat, sizeof pat) && !strcmp(pat, "https://web.example.com/*"), "pattern: %s", pat);
        CHECK(!weburl_scope_pattern("https://Web.Example.com", pat, sizeof pat) && !strcmp(pat, "https://web.example.com/*"), "pattern, no path: %s", pat);
        CHECK(!weburl_scope_pattern("https://example.com/app/#x", pat, sizeof pat) && !strcmp(pat, "https://example.com/app/*"), "pattern, a path: %s", pat);
        CHECK(!weburl_scope_pattern("https://example.com:8443/a*b", pat, sizeof pat) && !strcmp(pat, "https://example.com/a*"), "pattern, port and star: %s", pat);
        CHECK(!weburl_scope_pattern("http://localhost:8080/x", pat, sizeof pat) && !strcmp(pat, "http://localhost/x*"), "pattern, http on this computer: %s", pat);
        CHECK(weburl_scope_pattern("ftp://example.com/", pat, sizeof pat) && weburl_scope_pattern("https://example.com/", pat, 10), "pattern refused");
    }
    CHECK(weburl_in_scope("https://web.example.com/chat?x#y", "https://web.example.com/"), "in scope");
    CHECK(weburl_in_scope("https://web.example.com", "https://web.example.com/"), "no path is /");
    CHECK(!weburl_in_scope("https://web.example.com.evil.net/", "https://web.example.com"), "a longer host is not in scope");
    CHECK(!weburl_in_scope("https://evil.net/https://web.example.com/", "https://web.example.com/"), "another origin");
    CHECK(weburl_in_scope("https://a.example/app/x", "https://a.example/app/"), "folder scope");
    CHECK(!weburl_in_scope("https://a.example/other", "https://a.example/app/"), "outside the folder");
    CHECK(!weburl_in_scope("https://a.example/app#/x", "https://a.example/app/"), "a fragment is not path");
    CHECK(!weburl_in_scope("not a url", "https://a.example/"), "garbage");

    CHECK(!weburl_dir("https://a.example/b/c?d/e", o, sizeof o) && !strcmp(o, "https://a.example/b/"), "dir %s", o);
    CHECK(!weburl_dir("https://a.example", o, sizeof o) && !strcmp(o, "https://a.example/"), "dir of root %s", o);
}

static int cls(const char *url) {
    WebUrl u;
    return weburl_parse(url, &u) ? -1 : weburl_host_class(&u);
}

/* the probe never goes from a public address to this computer or a local network, nor from https to http */
static void test_probe_hops(void) {
    const char *priv[] = { "http://localhost/", "https://LOCALHOST./", "https://a.localhost/", "https://printer.local/", "https://127.0.0.1/",
                           "https://127.8.9.1/", "https://127.1/", "https://0x7f.1/", "https://017700000001/", "https://2130706433/", "https://0.0.0.0/",
                           "https://10.1.2.3/", "https://172.16.0.1/", "https://172.31.255.255/", "https://192.168.1.1/", "https://169.254.169.254/",
                           "https://100.64.0.1/", "https://[::1]/", "https://[::]/", "https://[fc00::1]/", "https://[fd12:3456::1]/", "https://[fe80::1]/",
                           "https://[::ffff:127.0.0.1]/", "https://[::ffff:192.168.0.1]/", "https://[::ffff:7f00:1]/", "https://1.2.3.999/" };
    for (size_t i = 0; i < sizeof priv / sizeof priv[0]; i++) CHECK(cls(priv[i]) == WEBURL_PRIVATE, "private: %s", priv[i]);
    const char *pub[] = { "https://example.com/", "https://8.8.8.8/", "https://172.32.0.1/", "https://172.15.0.1/", "https://192.169.0.1/",
                          "https://100.128.0.1/", "https://[2001:db8::1]/", "https://[::ffff:8.8.8.8]/", "https://local.example/", "https://localhost.example/",
                          "https://10.example/" };
    for (size_t i = 0; i < sizeof pub / sizeof pub[0]; i++) CHECK(cls(pub[i]) == WEBURL_PUBLIC, "public: %s", pub[i]);

    /* names of a local network, and single labels */
    const char *lan[] = { "https://router/", "https://nas./", "https://printer.lan/", "https://box.home/", "https://x.home.arpa/", "https://db.internal/",
                          "https://wiki.intranet/", "https://h.localdomain/", "https://mail.corp/", "https://lan/", "https://internal/" };
    for (size_t i = 0; i < sizeof lan / sizeof lan[0]; i++) CHECK(cls(lan[i]) == WEBURL_PRIVATE, "a local network's name: %s", lan[i]);
    const char *names[] = { "https://lan.example.com/", "https://home.example/", "https://corporate.example/", "https://intranet.example.org/" };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) CHECK(cls(names[i]) == WEBURL_PUBLIC, "a public name: %s", names[i]);
    WebUrl lu;
    CHECK(!weburl_parse("https://127.1./", &lu) && weburl_host_is_literal(&lu) && !weburl_parse("https://[::1]/", &lu) && weburl_host_is_literal(&lu) &&
          !weburl_parse("https://a.example/", &lu) && !weburl_host_is_literal(&lu), "addresses and names");

    /* every address a name resolved to (the probe feeds what getaddrinfo said) */
    WebAddr pub4 = { 4, { 93, 184, 216, 34 } }, lo4 = { 4, { 127, 0, 0, 1 } }, ten = { 4, { 10, 0, 0, 7 } }, cgnat = { 4, { 100, 100, 1, 1 } },
            link4 = { 4, { 169, 254, 169, 254 } }, pub6 = { 6, { 0x20, 0x01, 0x0d, 0xb8, [15] = 1 } }, lo6 = { 6, { [15] = 1 } },
            ula = { 6, { 0xfd, 0x00, [15] = 1 } }, ll6 = { 6, { 0xfe, 0x80, [15] = 1 } }, map = { 6, { [10] = 0xff, [11] = 0xff, [12] = 192, [13] = 168, [14] = 0, [15] = 1 } },
            odd = { 9, { 0 } };
    WebAddr all_pub[] = { pub4, pub6 };
    CHECK(weburl_addrs_class(all_pub, 2) == WEBURL_PUBLIC, "only public addresses");
    WebAddr one[2];
    const WebAddr bad[] = { lo4, ten, cgnat, link4, lo6, ula, ll6, map, odd };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        one[0] = pub4;
        one[1] = bad[i];
        CHECK(weburl_addrs_class(one, 2) == WEBURL_PRIVATE, "one private address among public ones (%zu)", i);
    }
    CHECK(weburl_addrs_class(NULL, 0) == WEBURL_PRIVATE && weburl_addrs_class(all_pub, 0) == WEBURL_PRIVATE, "nothing resolved: refused");

    /* every hop, by what it resolved to: once a hop was public, every next one must be public */
    struct { int start; int hops[4]; int n, want; const char *what; } seq[] = {
        { 1, { WEBURL_PUBLIC, WEBURL_PUBLIC }, 2, 1, "public, public" },
        { 1, { WEBURL_PUBLIC, WEBURL_PRIVATE }, 2, 0, "public, then private" },
        { 1, { -1 }, 1, 0, "public, then a name that doesn't resolve" },
        { 0, { WEBURL_PRIVATE, WEBURL_PRIVATE }, 2, 1, "local, local" },
        { 0, { WEBURL_PRIVATE, WEBURL_PUBLIC, WEBURL_PRIVATE }, 3, 0, "local, public, then private" },
        { 0, { WEBURL_PUBLIC, WEBURL_PUBLIC }, 2, 1, "local, then public ones" },
        { 0, { -1, WEBURL_PRIVATE }, 2, 0, "local, an unknown name, then private" },
    };
    for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
        int seen = seq[i].start, ok = 1;
        for (int k = 0; k < seq[i].n && ok; k++) ok = weburl_probe_step(&seen, seq[i].hops[k]);
        CHECK(ok == seq[i].want, "hops: %s", seq[i].what);
    }

    CHECK(weburl_probe_hop_ok("https://a.example/", "https://b.example/x"), "public to public");
    CHECK(!weburl_probe_hop_ok("https://a.example/", "http://a.example/"), "https to http");
    CHECK(!weburl_probe_hop_ok("https://a.example/", "http://localhost:8080/"), "https to http on this computer");
    CHECK(!weburl_probe_hop_ok("https://a.example/", "https://127.0.0.1:8443/"), "public to this computer");
    CHECK(!weburl_probe_hop_ok("https://a.example/", "https://192.168.1.1/admin"), "public to the local network");
    CHECK(!weburl_probe_hop_ok("https://a.example/", "https://[::1]/"), "public to ::1");
    CHECK(weburl_probe_hop_ok("http://localhost:8000/", "http://127.0.0.1:8000/x"), "this computer to itself (tests)");
    CHECK(weburl_probe_hop_ok("https://10.0.0.5/", "https://example.com/"), "private to public");
    CHECK(!weburl_probe_hop_ok("https://a.example/", "ftp://a.example/") && !weburl_probe_hop_ok("bad", "https://a.example/"), "not addresses");

    CHECK(weburl_probe_final_ok("https://a.example/", "https://b.example/"), "ended public");
    CHECK(!weburl_probe_final_ok("https://a.example/", "http://localhost/"), "ended on http://localhost from a public request");
    CHECK(!weburl_probe_final_ok("https://a.example/", "https://localhost/"), "ended on this computer from a public request");
    CHECK(!weburl_probe_final_ok("https://a.example/", "http://b.example/"), "ended on plain http");
    CHECK(weburl_probe_final_ok("http://localhost:8000/", "http://localhost:8000/app/"), "asked for this computer, ended there");
    CHECK(!weburl_probe_final_ok("https://localhost:8000/", "http://localhost:8000/"), "even here, not from https to http");
}

/* who may use the app's permissions (webengine.c on_permission and on_query) */
static void test_perm_context(void) {
    const char *sc = "https://web.example.com/app/", *or = "https://web.example.com";
    CHECK(weburl_perm_allowed("https://web.example.com/app/inbox", NULL, sc, or), "the app's page, a request (no origin given)");
    CHECK(weburl_perm_allowed("https://web.example.com/app/", "https://web.example.com", sc, or), "the app's page, a query from its origin");
    CHECK(weburl_perm_allowed("https://Web.Example.com:443/app/x", "https://web.example.com:443", sc, or), "case and the default port");
    CHECK(!weburl_perm_allowed("https://evil.example/app/", NULL, sc, or), "another site in the window");
    CHECK(!weburl_perm_allowed("https://accounts.example.org/signin", NULL, sc, or), "a sign-in page after a redirect");
    CHECK(!weburl_perm_allowed("https://web.example.com/other/", NULL, sc, or), "the app's origin, outside its scope");
    CHECK(!weburl_perm_allowed("https://web.example.com/app/", "https://ads.example.net", sc, or), "a frame of another origin");
    CHECK(!weburl_perm_allowed("https://web.example.com/app/", "null", sc, or) && !weburl_perm_allowed("https://web.example.com/app/", "", sc, or), "an opaque origin");
    CHECK(!weburl_perm_allowed("https://web.example.com/app/", "http://web.example.com", sc, or), "the same host over http");
    CHECK(!weburl_perm_allowed("https://web.example.com/app/", "https://web.example.com:8443", sc, or), "another port");
    CHECK(!weburl_perm_allowed(NULL, NULL, sc, or) && !weburl_perm_allowed("about:blank", NULL, sc, or) && !weburl_perm_allowed("data:text/html,x", NULL, sc, or),
          "no page yet, about:, data:");
    CHECK(!weburl_perm_allowed("http://web.example.com/app/", NULL, "http://web.example.com/app/", "http://web.example.com"), "plain http is never an app's");
    CHECK(weburl_perm_allowed("http://localhost:8000/x", "http://localhost:8000", "http://localhost:8000/", "http://localhost:8000"), "http on this computer");
}

/* developer tools: the switch's file, the inspector's address and the check that its port listens from lord-web itself */
static void test_inspect(void) {
    const char *on = "{\"developerMode\":true}";
    CHECK(webinspect_parse(on, strlen(on)) == 1, "on");
    const char *more = "{\"developerMode\":true,\"later\":1}";
    CHECK(webinspect_parse(more, strlen(more)) == 1, "other keys ignored");
    const char *off[] = { "{\"developerMode\":false}", "{\"developerMode\":1}", "{\"developerMode\":\"true\"}", "{}", "[true]", "true", "{\"developerMode\":true", "" };
    for (size_t i = 0; i < sizeof off / sizeof off[0]; i++) CHECK(webinspect_parse(off[i], strlen(off[i])) == 0, "off: %s", off[i]);
    CHECK(webinspect_parse(NULL, 0) == 0, "no file");
    char big[WEBINSPECT_FILE_MAX + 40];
    memset(big, ' ', sizeof big);
    memcpy(big, on, strlen(on));
    CHECK(webinspect_parse(big, sizeof big) == 0, "too big");
    char f[64];
    size_t n = webinspect_write(1, f, sizeof f);
    CHECK(n && webinspect_parse(f, n) == 1, "write on: %s", f);
    n = webinspect_write(0, f, sizeof f);
    CHECK(n && webinspect_parse(f, n) == 0, "write off");
    CHECK(webinspect_write(1, f, 8) == 0, "write: too small");

    char s[64];
    CHECK(!webinspect_address(41234, s, sizeof s) && !strcmp(s, "127.0.0.1:41234"), "address: %s", s);
    CHECK(webinspect_address(0, s, sizeof s) && !s[0] && webinspect_address(80, s, sizeof s) && webinspect_address(65536, s, sizeof s) && !s[0], "ports below 1024, 0 and past 65535");
    CHECK(webinspect_address(41234, s, 10) && !s[0], "address: buffer too small");

    /* /proc/net/tcp: 127.0.0.1 is 0100007F on a little-endian machine; port 41234 is A112 */
    const char *lo = htonl(1) != 1 ? "0100007F" : "7F000001";
    char tcp[1024];
    const char *head = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n";
    unsigned long mine[] = { 555, 777 };
    snprintf(tcp, sizeof tcp, "%s   0: %s:A112 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 777 1 0000000000000000 100 0 0 10 0\n"
             "   1: %s:0050 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 999 1 0000000000000000 100 0 0 10 0\n", head, lo, lo);
    CHECK(webinspect_listening(tcp, strlen(tcp), 41234, mine, 2) == 1, "ours listens");
    CHECK(webinspect_listening(tcp, strlen(tcp), 41235, mine, 2) == 0, "nobody yet");
    CHECK(webinspect_listening(tcp, strlen(tcp), 80, mine, 2) == -1, "a port lord-web may not use");
    CHECK(webinspect_listening(tcp, strlen(tcp), 41234, mine, 1) == -1, "another process's socket");
    snprintf(tcp, sizeof tcp, "%s   0: %s:A112 0100007F:9C40 01 00000000:00000000 00:00000000 00000000  1000        0 999 1 0000000000000000 100 0 0 10 0\n", head, lo);
    CHECK(webinspect_listening(tcp, strlen(tcp), 41234, mine, 2) == 0, "a connection from that port isn't a listener");
    snprintf(tcp, sizeof tcp, "%s   0: 00000000:A112 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 777 1 0000000000000000 100 0 0 10 0\n", head);
    CHECK(webinspect_listening(tcp, strlen(tcp), 41234, mine, 2) == -1, "ours, but on every address");
    snprintf(tcp, sizeof tcp, "%s   0: %s:A112 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 777 1 0000000000000000 100 0 0 10 0\n"
             "   1: 00000000:A112 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1001        0 4242 1 0000000000000000 100 0 0 10 0", head, lo);
    CHECK(webinspect_listening(tcp, strlen(tcp), 41234, mine, 2) == -1, "another listener on the same port, last line without a newline");
    CHECK(webinspect_listening(head, strlen(head), 41234, mine, 2) == 0 && webinspect_listening(NULL, 0, 41234, mine, 2) == -1, "empty table, none");
}

static void test_args(void) {
    WebArgs a;
    char *ok[] = { "lord-web", "--app", "chat", "--profile", "work", NULL };
    CHECK(webargs_parse(5, ok, &a) == WEBARGS_APP && !strcmp(a.app, "chat") && !strcmp(a.profile, "work") && !a.inspect, "app");
    char *insp[] = { "lord-web", "--app", "chat", "--profile", "work", "--inspect", NULL };
    CHECK(webargs_parse(6, insp, &a) == WEBARGS_APP && !strcmp(a.app, "chat") && !strcmp(a.profile, "work") && a.inspect, "app with --inspect");
    char *insp_first[] = { "lord-web", "--inspect", "--app", "chat", "--profile", "work", NULL };
    char *insp_twice[] = { "lord-web", "--app", "chat", "--profile", "work", "--inspect", "--inspect", NULL };
    char *probe_insp[] = { "lord-web", "--probe", "--inspect", NULL };
    CHECK(webargs_parse(6, insp_first, &a) == WEBARGS_BAD && webargs_parse(7, insp_twice, &a) == WEBARGS_BAD && webargs_parse(3, probe_insp, &a) == WEBARGS_BAD,
          "--inspect only last, once, with an app");
    char *probe[] = { "lord-web", "--probe", NULL };
    CHECK(webargs_parse(2, probe, &a) == WEBARGS_PROBE, "probe");
    char *icon[] = { "lord-web", "--probe-icon", NULL };
    CHECK(webargs_parse(2, icon, &a) == WEBARGS_PROBE_ICON, "probe-icon");
    char *swapped[] = { "lord-web", "--profile", "work", "--app", "chat", NULL };
    char *extra[] = { "lord-web", "--app", "chat", "--profile", "work", "--url", NULL };
    char *badid[] = { "lord-web", "--app", "../chat", "--profile", "work", NULL };
    char *url[] = { "lord-web", "https://evil.example/", NULL };
    char *none[] = { "lord-web", NULL };
    CHECK(webargs_parse(5, swapped, &a) == WEBARGS_BAD && webargs_parse(6, extra, &a) == WEBARGS_BAD && webargs_parse(5, badid, &a) == WEBARGS_BAD
          && webargs_parse(2, url, &a) == WEBARGS_BAD && webargs_parse(1, none, &a) == WEBARGS_BAD, "anything else");

    char u[WEBARGS_LINE_MAX + 1];
    CHECK(!webargs_probe_line("https://a.example/\n", 19, u, sizeof u) && !strcmp(u, "https://a.example/"), "line");
    CHECK(webargs_probe_line("https://a.example/", 18, u, sizeof u), "no newline");
    CHECK(webargs_probe_line("https://a.example/\nx\n", 21, u, sizeof u), "two lines");
    CHECK(webargs_probe_line("http://a.example/\n", 18, u, sizeof u), "http");
    CHECK(webargs_probe_line("file:///etc/passwd\n", 19, u, sizeof u), "file:");
    CHECK(!webargs_probe_line("http://127.0.0.1:8000/\n", 23, u, sizeof u), "http on this computer");
}

static void test_manifest(void) {
    char out[WEBMANIFEST_LINE_MAX], c[8];
    CHECK(!webmanifest_color("#ABC", c) && !strcmp(c, "#aabbcc") && !webmanifest_color(" #25D366 ", c) && !strcmp(c, "#25d366"), "colors");
    CHECK(webmanifest_color("red", c) && webmanifest_color("#12345", c) && webmanifest_color("#25d366 x", c), "bad colors");

    const char *page =
        "{\"title\":\"Page\",\"metaThemeColor\":\"#111\",\"manifest\":{\"name\":\"  Chat\\n App \",\"short_name\":\"C\","
        "\"start_url\":\"https://web.example.com/app/?src=pwa\",\"scope\":\"https://web.example.com/app/\",\"theme_color\":\"#25D366\","
        "\"icons\":[{\"src\":\"https://web.example.com/i/192.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"},"
        "{\"src\":\"data:image/png;base64,AAAA\",\"sizes\":\"1x1\"},{\"src\":\"https://cdn.example.net/512.png\",\"sizes\":\"512x512\",\"type\":\"image/png\"}]},"
        "\"linkIcons\":[{\"src\":\"https://web.example.com/favicon.ico\"}]}";
    CHECK(!webmanifest_answer("https://web.example.com/app/#main", page, strlen(page), out, sizeof out), "answer");
    CHECK(strstr(out, "\"ok\":true") && strstr(out, "\"name\":\"Chat App\"") && strstr(out, "\"startUrl\":\"https://web.example.com/app/?src=pwa\"")
          && strstr(out, "\"scope\":\"https://web.example.com/app/\"") && strstr(out, "\"origin\":\"https://web.example.com\"")
          && strstr(out, "\"themeColor\":\"#25d366\"") && strstr(out, "\"manifest\":true"), "fields: %s", out);
    /* the manifest's icons, then the page's own after them (lord-server ranks them all) */
    const char *i192 = strstr(out, "192.png"), *fav = strstr(out, "favicon.ico");
    CHECK(i192 && strstr(out, "cdn.example.net/512.png") && !strstr(out, "data:") && fav && fav > i192, "icons: %s", out);
    /* an icon's purpose goes along (cleaned like sizes and type) */
    const char *purp = "{\"title\":\"P\",\"manifest\":{\"icons\":[{\"src\":\"https://p.example/m.svg\",\"type\":\"image/svg\",\"purpose\":\"maskable\"},"
                       "{\"src\":\"https://p.example/x.png\",\"purpose\":\"any\\u0001\"}]}}";
    CHECK(!webmanifest_answer("https://p.example/", purp, strlen(purp), out, sizeof out) && strstr(out, "\"type\":\"image/svg\",\"purpose\":\"maskable\"}")
          && strstr(out, "x.png\",\"sizes\":\"\",\"type\":\"\"}"), "purpose: %s", out);

    /* a manifest pointing elsewhere: the page's own address and folder instead */
    const char *evil =
        "{\"title\":\"T\",\"manifest\":{\"name\":\"X\",\"start_url\":\"https://evil.example/\",\"scope\":\"https://evil.example/\",\"icons\":[]},"
        "\"linkIcons\":[{\"src\":\"https://web.example.com/apple.png\",\"sizes\":\"180x180\",\"type\":\"image/png\"}]}";
    CHECK(!webmanifest_answer("https://web.example.com/a/b", evil, strlen(evil), out, sizeof out), "evil answer");
    CHECK(strstr(out, "\"startUrl\":\"https://web.example.com/a/b\"") && strstr(out, "\"scope\":\"https://web.example.com/a/\"")
          && strstr(out, "\"origin\":\"https://web.example.com\"") && strstr(out, "apple.png") && strstr(out, "\"themeColor\":null"), "evil: %s", out);
    /* a scope that doesn't hold the start address */
    const char *narrow = "{\"title\":\"T\",\"manifest\":{\"start_url\":\"https://w.example/x\",\"scope\":\"https://w.example/y/\"}}";
    CHECK(!webmanifest_answer("https://w.example/", narrow, strlen(narrow), out, sizeof out) && strstr(out, "\"scope\":\"https://w.example/\"") && strstr(out, "\"name\":\"T\""), "narrow: %s", out);
    /* no manifest, no title: the host's name */
    const char *bare = "{\"title\":\"\",\"manifest\":null,\"linkIcons\":[]}";
    CHECK(!webmanifest_answer("https://plain.example/", bare, strlen(bare), out, sizeof out) && strstr(out, "\"name\":\"plain.example\"") && strstr(out, "\"manifest\":false") && strstr(out, "\"icons\":[]"), "bare: %s", out);
    CHECK(webmanifest_answer("http://plain.example/", bare, strlen(bare), out, sizeof out), "a plain-http page");
    CHECK(webmanifest_answer("https://plain.example/", "[1]", 3, out, sizeof out), "not an object");
    CHECK(!webmanifest_error("web.probe.load", out, sizeof out) && !strcmp(out, "{\"ok\":false,\"error\":\"web.probe.load\"}"), "error: %s", out);

    unsigned char png[33] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 16, 0, 0, 0, 16, 8, 6 };
    CHECK(webicon_kind(png, sizeof png) == WEBICON_PNG && !strcmp(webicon_type(WEBICON_PNG), "image/png"), "png");
    png[12] = 'X';
    CHECK(webicon_kind(png, sizeof png) == WEBICON_NONE, "png without IHDR");
    const char *svg = "\xef\xbb\xbf<?xml version=\"1.0\"?>\n<!-- a > b -->\n<!DOCTYPE svg>\n<svg xmlns=\"http://www.w3.org/2000/svg\"/>";
    CHECK(webicon_kind((const unsigned char *)svg, strlen(svg)) == WEBICON_SVG, "svg");
    const char *html = "<!doctype html><html><svg></svg></html>";
    CHECK(webicon_kind((const unsigned char *)html, strlen(html)) == WEBICON_NONE, "html with an svg inside");
    CHECK(webicon_kind((const unsigned char *)"GIF89a", 6) == WEBICON_NONE && webicon_kind(png, 0) == WEBICON_NONE, "others");
    CHECK(webicon_kind(png, WEBICON_MAX + 1) == WEBICON_NONE, "too big");
}

static void test_downloads(void) {
    char n[256];
    struct { const char *in, *want; } cases[] = {
        { "report.pdf", "report.pdf" }, { "../../.bashrc", "bashrc" }, { "a/b\\c.txt", "c.txt" }, { "...", "download" },
        { "", "download" }, { NULL, "download" }, { "inv\x01oice\x7f.pdf", "invoice.pdf" }, { "a:b*c?.txt", "a_b_c_.txt" },
        { " name . ", "name" }, { "x\xc2\x85y", "xy" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        CHECK(!webdl_name(cases[i].in, n, sizeof n) && !strcmp(n, cases[i].want), "%s -> %s (want %s)", cases[i].in ? cases[i].in : "(null)", n, cases[i].want);
    char longname[600];
    memset(longname, 'a', 300);
    strcpy(longname + 300, "\xc3\xa9\xc3\xa9.tar.gz");
    CHECK(!webdl_name(longname, n, sizeof n) && strlen(n) <= WEBDL_NAME_MAX && !strcmp(n + strlen(n) - 3, ".gz"), "long: %zu", strlen(n));
    memset(longname, 'a', 199);
    strcpy(longname + 199, "\xc3\xa9zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz");
    CHECK(!webdl_name(longname, n, sizeof n) && strlen(n) == 199, "cut on a character boundary: %zu", strlen(n));

    char dir[] = "/tmp/webdl-test.XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0, "mkdtemp"); return; }
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    CHECK(!webdl_unique(fd, "a.pdf", n, sizeof n) && !strcmp(n, "a.pdf"), "free");
    close(openat(fd, "a.pdf", O_CREAT | O_WRONLY, 0600));
    CHECK(!webdl_unique(fd, "a.pdf", n, sizeof n) && !strcmp(n, "a (2).pdf"), "taken: %s", n);
    close(openat(fd, "a (2).pdf", O_CREAT | O_WRONLY, 0600));
    CHECK(!webdl_unique(fd, "a.pdf", n, sizeof n) && !strcmp(n, "a (3).pdf"), "taken twice: %s", n);
    CHECK(!symlinkat("/nonexistent", fd, "b"), "symlink");
    CHECK(!webdl_unique(fd, "b", n, sizeof n) && !strcmp(n, "b (2)"), "a dangling link counts as taken: %s", n);
    unlinkat(fd, "a.pdf", 0);
    unlinkat(fd, "a (2).pdf", 0);
    unlinkat(fd, "b", 0);
    close(fd);
    rmdir(dir);
}

static int axis_frame(WebAxis *a, double scale, WebAxisOut *out) { return webaxis_frame(a, scale, out); }

static void test_axis(void) {
    WebAxis a;
    WebAxisOut o[2];
    webaxis_reset(&a);
    /* a mouse notch down (wl_seat 8: value120), as LordOS's compositor sends it: source, value120, axis, frame */
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value120(&a, WEBAXIS_V, 120);
    webaxis_value(&a, WEBAXIS_V, 10);
    int n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].kind == WEBAXIS_OUT_LINES && o[0].y == -1 && o[0].x == 0 && !signbit(o[0].x), "a notch down is one line, libwpe's sign, nothing sideways");
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value120(&a, WEBAXIS_V, -240);
    n = axis_frame(&a, 2, o);
    CHECK(n == 1 && o[0].y == 2 && o[0].x == 0, "two notches up: two lines, whatever the scale");
    /* a high-resolution wheel: quarter notches add up */
    int lines = 0;
    for (int i = 0; i < 4; i++) {
        webaxis_source(&a, WEBAXIS_SRC_WHEEL);
        webaxis_value120(&a, WEBAXIS_V, 30);
        n = axis_frame(&a, 1, o);
        if (n) lines += (int)o[0].y;
    }
    CHECK(lines == -1, "four quarter notches are one line (%d)", lines);
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value120(&a, WEBAXIS_V, 60);
    axis_frame(&a, 1, o);
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value120(&a, WEBAXIS_V, -60);
    CHECK(axis_frame(&a, 1, o) == 0, "half a notch back the other way doesn't make a line");
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value120(&a, WEBAXIS_V, -60);
    CHECK(axis_frame(&a, 1, o) == 1 && o[0].y == 1, "two halves up are a line up: the half down before them was dropped");
    /* sideways (a tilt wheel) */
    webaxis_source(&a, WEBAXIS_SRC_TILT);
    webaxis_value120(&a, WEBAXIS_H, 120);
    n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].x == -1 && o[0].y == 0, "a tilt right is a line on x only");
    /* before wl_seat 8: axis_discrete */
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_discrete(&a, WEBAXIS_V, 3);
    webaxis_value(&a, WEBAXIS_V, 30);
    n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].y == -3, "axis_discrete counts notches");
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_discrete(&a, WEBAXIS_V, 1);
    webaxis_value120(&a, WEBAXIS_V, 120);
    CHECK(axis_frame(&a, 1, o) == 1 && o[0].y == -1, "value120 replaces discrete, never both");
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value120(&a, WEBAXIS_V, 120 * 50);
    CHECK(axis_frame(&a, 1, o) == 1 && o[0].y == -WEBAXIS_LINES_MAX, "a burst is cut to %d lines", WEBAXIS_LINES_MAX);
    /* a wheel that doesn't count (wl_pointer before 5 has no source either: then pixels) */
    webaxis_source(&a, WEBAXIS_SRC_WHEEL);
    webaxis_value(&a, WEBAXIS_V, -15);
    n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].kind == WEBAXIS_OUT_LINES && o[0].y == 1 && o[0].x == 0, "a wheel without notches: one line");
    webaxis_value(&a, WEBAXIS_V, 12.5);
    n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].kind == WEBAXIS_OUT_PIXELS && o[0].y == -12.5, "no source at all: pixels");
    /* a touchpad: pixels times the scale, then the end of the gesture */
    webaxis_source(&a, WEBAXIS_SRC_FINGER);
    webaxis_value(&a, WEBAXIS_V, 4.5);
    webaxis_value(&a, WEBAXIS_V, 1.5);
    n = axis_frame(&a, 1.5, o);
    CHECK(n == 1 && o[0].kind == WEBAXIS_OUT_PIXELS && o[0].y == -9 && o[0].x == 0 && !signbit(o[0].x), "finger: pixels times the scale (%g), an exact 0 sideways", o[0].y);
    webaxis_source(&a, WEBAXIS_SRC_FINGER);
    webaxis_value(&a, WEBAXIS_H, -2);
    n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].x == 2 && o[0].y == 0, "finger left");
    webaxis_source(&a, WEBAXIS_SRC_FINGER);
    webaxis_stop(&a, WEBAXIS_V);
    n = axis_frame(&a, 1, o);
    CHECK(n == 1 && o[0].kind == WEBAXIS_OUT_END, "axis_stop ends the gesture");
    webaxis_source(&a, WEBAXIS_SRC_CONTINUOUS);
    webaxis_value120(&a, WEBAXIS_V, 120);
    webaxis_value(&a, WEBAXIS_V, 3);
    webaxis_stop(&a, WEBAXIS_H);
    n = axis_frame(&a, 1, o);
    CHECK(n == 2 && o[0].kind == WEBAXIS_OUT_PIXELS && o[0].y == -3 && o[1].kind == WEBAXIS_OUT_END, "continuous: pixels, then the end");
    CHECK(axis_frame(&a, 1, o) == 0, "an empty frame sends nothing");
    webaxis_value(&a, 7, 3);
    webaxis_value120(&a, 2, 120);
    webaxis_source(&a, 99);
    CHECK(axis_frame(&a, 1, o) == 0, "unknown axes and sources are ignored");
}

static void test_badge(void) {
    struct { const char *t; int want; } c[] = {
        { "(3) Chat", 3 }, { "(1)", 1 }, { "(9999) Chat", 9999 }, { "(99+) Chat", 99 }, { "(12) ", 12 },
        { "Chat", 0 }, { "(0) Chat", 0 }, { "(03) Chat", 0 }, { "(10000) Chat", 0 }, { "(3)Chat", 0 }, { " (3) Chat", 0 },
        { "(3 Chat", 0 }, { "(-3) Chat", 0 }, { "(a) Chat", 0 }, { "Chat (3)", 0 }, { "", 0 }, { NULL, 0 }, { "(3++) x", 0 },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
        CHECK(webpage_title_badge(c[i].t) == c[i].want, "badge of %s: %d (want %d)", c[i].t ? c[i].t : "(null)", webpage_title_badge(c[i].t), c[i].want);
}

/* WebKit sees the window as visible only while it is mapped, configured and not suspended (minimized, a hidden
 * desktop: lord-server's xdg_toplevel "suspended", 9) */
static void test_visibility(void) {
    CHECK(webpage_view_visible(1, 1, 0), "a shown, configured window is visible");
    CHECK(!webpage_view_visible(1, 1, 1), "a suspended window is not");
    CHECK(!webpage_view_visible(1, 0, 0), "not before its first configure");
    CHECK(!webpage_view_visible(0, 1, 0), "nor hidden in the background");
    unsigned st[] = { 4, 9, 1 }, act[] = { 4, 1 };
    CHECK(webpage_toplevel_suspended(st, 3), "suspended among the states");
    CHECK(!webpage_toplevel_suspended(act, 2), "activated and maximized are not suspended");
    CHECK(!webpage_toplevel_suspended(NULL, 0) && !webpage_toplevel_suspended(st, 1), "no states, or only the first");
}

/* an app's scope: three quarters of the memory (1..16 GB), high an eighth below, half the cores (at least two) */
static void test_scope_limits(void) {
    WebScopeLimits l = webpage_scope_limits(32768, 20);
    CHECK(l.mem_max_mb == 16384 && l.mem_high_mb == 14336 && l.cpu_percent == 1000, "32 GB, 20 cores: %ld %ld %d", l.mem_max_mb, l.mem_high_mb, l.cpu_percent);
    l = webpage_scope_limits(8192, 4);
    CHECK(l.mem_max_mb == 6144 && l.mem_high_mb == 5376 && l.cpu_percent == 200, "8 GB, 4 cores: %ld %ld %d", l.mem_max_mb, l.mem_high_mb, l.cpu_percent);
    l = webpage_scope_limits(1024, 1);
    CHECK(l.mem_max_mb == 1024 && l.mem_high_mb == 896 && l.cpu_percent == 200, "1 GB: at least 1 GB, two cores");
    l = webpage_scope_limits(0, 0);
    CHECK(l.mem_max_mb == 3072 && l.cpu_percent == 200, "unknown memory: as with 4 GB");
    l = webpage_scope_limits(1L << 20, 256);
    CHECK(l.mem_max_mb == 16384 && l.cpu_percent == 6400, "capped");
}

static void test_user_agent(void) {
    char ua[256];
    /* LordOS (WebKit): the string before 0.8.8.9's Browser identity */
    CHECK(!webpage_user_agent(WEBREG_UA_LORDOS, "x86_64", "0.8.8.8", ua, sizeof ua) &&
          !strcmp(ua, "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Safari/605.1.15 LordOS/0.8.8.8"), "%s", ua);
    CHECK(!webpage_user_agent(WEBREG_UA_LORDOS, "aarch64", "0.9.0~rc1", ua, sizeof ua) && strstr(ua, "(X11; Linux aarch64)") && strstr(ua, " LordOS/0.9.0~rc1"), "%s", ua);
    CHECK(!strstr(ua, "Macintosh") && strstr(ua, "AppleWebKit/605.1.15") && strstr(ua, "Safari/605.1.15"), "WebKit's tokens, no Mac");
    CHECK(!webpage_user_agent(WEBREG_UA_LORDOS, "x86 64; evil)", "1.0", ua, sizeof ua) && strstr(ua, "(X11; Linux) "), "a strange machine is left out: %s", ua);
    CHECK(!webpage_user_agent(WEBREG_UA_LORDOS, "x86_64", "1.0 (evil)", ua, sizeof ua) && !strstr(ua, "LordOS"), "a strange version drops the token: %s", ua);
    CHECK(!webpage_user_agent(WEBREG_UA_LORDOS, NULL, NULL, ua, sizeof ua) && strstr(ua, "(X11; Linux) ") && !strstr(ua, "LordOS"), "nothing known: %s", ua);
    CHECK(webpage_user_agent(WEBREG_UA_LORDOS, "x86_64", "1.0", ua, 20) < 0, "too short");

    /* Chrome on Linux (the default): exactly desktop Chrome's reduced string, x86_64 on every machine, nothing added
     * (no LordOS token: a messaging site reads the last token and refused Chrome's string with it) */
    char want[256];
    snprintf(want, sizeof want, "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/%d.0.0.0 Safari/537.36", WEBPAGE_CHROME_MAJOR);
    CHECK(!strcmp(want, "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36") || WEBPAGE_CHROME_MAJOR != 159,
          "chrome: Chrome's own string");
    const char *machines[] = { "x86_64", "aarch64", "armv7l", "x86 64; evil)", NULL };
    const char *versions[] = { "0.8.8.9", "0.9.0~rc1", "1.0 (evil)", NULL };
    for (int i = 0; i < 5; i++)
        for (int v = 0; v < 4; v++)
            CHECK(!webpage_user_agent(WEBREG_UA_CHROME, machines[i], versions[v], ua, sizeof ua) && !strcmp(ua, want) && !strstr(ua, "LordOS"),
                  "chrome on %s, %s: %s", machines[i] ? machines[i] : "(null)", versions[v] ? versions[v] : "(null)", ua);
    CHECK(!strcmp(ua + strlen(ua) - strlen(" Safari/537.36"), " Safari/537.36"), "chrome: Safari/537.36 last");
    CHECK(WEBPAGE_CHROME_MAJOR >= 157 && WEBPAGE_CHROME_MAJOR < 1000, "a plausible Chrome major");
    CHECK(webpage_user_agent(WEBREG_UA_CHROME, "x86_64", "1.0", ua, 40) < 0, "chrome: too short");

    /* Edge on Linux: Chrome's reduced string with Edge's token, x86_64 on every machine, no LordOS token */
    snprintf(want, sizeof want, "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/%d.0.0.0 Safari/537.36 Edg/%d.0.0.0",
             WEBPAGE_EDGE_MAJOR, WEBPAGE_EDGE_MAJOR);
    for (int i = 0; i < 5; i++)
        CHECK(!webpage_user_agent(WEBREG_UA_EDGE, machines[i], "0.8.8.9", ua, sizeof ua) && !strcmp(ua, want), "edge on %s: %s", machines[i] ? machines[i] : "(null)", ua);
    CHECK(WEBPAGE_EDGE_MAJOR >= 157 && WEBPAGE_EDGE_MAJOR < 1000, "a plausible Edge major");
    CHECK(webpage_user_agent(WEBREG_UA_EDGE, "x86_64", "1.0", ua, 60) < 0, "edge: too short");

    /* Firefox on Linux: names the processor */
    snprintf(want, sizeof want, "Mozilla/5.0 (X11; Linux x86_64; rv:%d.0) Gecko/20100101 Firefox/%d.0", WEBPAGE_FIREFOX_MAJOR, WEBPAGE_FIREFOX_MAJOR);
    CHECK(!webpage_user_agent(WEBREG_UA_FIREFOX, "x86_64", "0.8.8.9", ua, sizeof ua) && !strcmp(ua, want), "firefox: %s", ua);
    CHECK(!webpage_user_agent(WEBREG_UA_FIREFOX, "x86 64; evil)", "0.8.8.9", ua, sizeof ua) && !strcmp(ua, want), "firefox, a strange machine is x86_64: %s", ua);
    CHECK(!webpage_user_agent(WEBREG_UA_FIREFOX, NULL, NULL, ua, sizeof ua) && !strcmp(ua, want), "firefox, nothing known: %s", ua);
    CHECK(!webpage_user_agent(WEBREG_UA_FIREFOX, "aarch64", "0.8.8.9", ua, sizeof ua) && strstr(ua, "(X11; Linux aarch64; rv:") && !strstr(ua, "LordOS"), "firefox on arm: %s", ua);
    CHECK(WEBPAGE_FIREFOX_MAJOR >= 160 && WEBPAGE_FIREFOX_MAJOR < 1000, "a plausible Firefox major");

    /* only the four: anything else makes nothing */
    CHECK(webpage_user_agent(-1, "x86_64", "1.0", ua, sizeof ua) < 0 && webpage_user_agent(WEBREG_UA_N, "x86_64", "1.0", ua, sizeof ua) < 0, "unknown kinds");
    CHECK(webreg_ua_value("chrome") == WEBREG_UA_CHROME && webreg_ua_value("firefox") == WEBREG_UA_FIREFOX && webreg_ua_value("lordos") == WEBREG_UA_LORDOS &&
          webreg_ua_value("experimental") < 0 && webreg_ua_value("edge") == WEBREG_UA_EDGE && webreg_ua_value("Edge") < 0 &&
          webreg_ua_value("edge-windows") < 0 && webreg_ua_value("Experimental") < 0 && webreg_ua_value("lordos-only") < 0 &&
          webreg_ua_value("Chrome") < 0 && webreg_ua_value("safari") < 0 && webreg_ua_value("") < 0 && webreg_ua_value(NULL) < 0 &&
          webreg_ua_value("Mozilla/5.0 (X11; Linux x86_64)") < 0, "the words");
    CHECK(!strcmp(webreg_ua_name(WEBREG_UA_LORDOS), "lordos") && !webreg_ua_name(-1) && !webreg_ua_name(WEBREG_UA_N), "the names");
    CHECK(WEBREG_UA_N == 4, "four identities (experimental removed)");
}

static void test_sound(void) {
    double now = 100000;
    /* auto: LordOS's sound unless the page plays its own */
    CHECK(!webpage_sound_suppress(WEBREG_SOUND_AUTO, 0, 0, -1, now), "auto, never any audio: LordOS plays");
    CHECK(webpage_sound_suppress(WEBREG_SOUND_AUTO, 0, 0, now - 400, now), "auto, the page started audio 0.4 s before: quiet");
    CHECK(webpage_sound_suppress(WEBREG_SOUND_AUTO, 0, 0, now - 1500, now), "1.5 s before still counts");
    CHECK(!webpage_sound_suppress(WEBREG_SOUND_AUTO, 0, 0, now - 1501, now), "longer before doesn't");
    CHECK(!webpage_sound_suppress(WEBREG_SOUND_AUTO, 0, 0, now - 60000, now), "a minute before doesn't");
    CHECK(webpage_sound_suppress(WEBREG_SOUND_AUTO, 1, 0, -1, now), "auto, learned: quiet at once");
    CHECK(webpage_sound_suppress(WEBREG_SOUND_AUTO, 0, 1, -1, now), "a silent notification: quiet");
    /* learning: audio within 1.5 s either side of a notification */
    CHECK(webpage_sound_learns(WEBREG_SOUND_AUTO, now, now + 300), "audio 0.3 s after teaches it");
    CHECK(webpage_sound_learns(WEBREG_SOUND_AUTO, now, now - 1000), "audio 1 s before teaches it");
    CHECK(!webpage_sound_learns(WEBREG_SOUND_AUTO, now, now + 2000), "2 s after doesn't");
    CHECK(!webpage_sound_learns(WEBREG_SOUND_AUTO, -1, now), "no notification yet");
    CHECK(!webpage_sound_learns(WEBREG_SOUND_AUTO, now, -1), "no audio yet");
    /* the registry's override */
    CHECK(webpage_sound_suppress(WEBREG_SOUND_APP, 0, 0, -1, now), "app: always quiet");
    CHECK(webpage_sound_suppress(WEBREG_SOUND_NONE, 0, 0, -1, now), "none: quiet");
    CHECK(!webpage_sound_suppress(WEBREG_SOUND_SYSTEM, 1, 1, now, now), "system: LordOS's sound, learned or not, silent or not");
    for (int m = WEBREG_SOUND_APP; m < WEBREG_SOUND_N; m++) CHECK(!webpage_sound_learns(m, now, now), "only auto learns (%d)", m);
    /* the state file */
    WebPageState s;
    char text[64];
    const char *st = "{ \"ownSound\": true, \"later\": 1 }";
    webpage_state_parse(st, strlen(st), &s);
    CHECK(s.own_sound == 1, "ownSound read, unknown keys ignored");
    webpage_state_parse("not json", 8, &s);
    CHECK(s.own_sound == 0, "unreadable: the defaults");
    webpage_state_parse(NULL, 0, &s);
    CHECK(s.own_sound == 0, "no file: the defaults");
    s.own_sound = 1;
    size_t n = webpage_state_write(&s, text, sizeof text);
    WebPageState back;
    webpage_state_parse(text, n, &back);
    CHECK(n && back.own_sound == 1, "written and read back: %s", text);
    CHECK(!webpage_state_write(&s, text, 4), "too short");
}

static void put_file(const char *path, size_t size) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    if (size && ftruncate(fd, (off_t)size)) { }
    close(fd);
}

static void test_drop(void) {
    char p[PATH_MAX];
    CHECK(!webdrop_uri_path("file:///home/a/b%20c.txt", 24, p, sizeof p) && !strcmp(p, "/home/a/b c.txt"), "percent-decoded: %s", p);
    CHECK(!webdrop_uri_path("file://localhost/tmp/x", 22, p, sizeof p) && !strcmp(p, "/tmp/x"), "localhost");
    CHECK(!webdrop_uri_path("file:///tmp/%C3%A9", 18, p, sizeof p) && !strcmp(p, "/tmp/\xc3\xa9"), "UTF-8");
    const char *bad[] = { "file://otherhost/tmp/x", "https://example.com/x", "file:/tmp/x", "file://", "file:///tmp/a%00b",
                          "file:///tmp/a%0Ab", "file:///tmp/a%zz", "file:///tmp/a%4", "file:///tmp/a?x=1", "file:///tmp/a#b",
                          "file://localhostevil/tmp/x", "FILE:///tmp/x", NULL };
    for (int i = 0; bad[i]; i++) CHECK(webdrop_uri_path(bad[i], strlen(bad[i]), p, sizeof p), "refused: %s", bad[i]);

    /* only the person's places, never a hidden folder: an app's drag may list any path */
    CHECK(webdrop_place_ok("/home/u/Downloads/a.png", "/home/u") && webdrop_place_ok("/home/u/a b/c.txt", "/home/u/"), "home");
    CHECK(webdrop_place_ok("/media/u/USB/a.png", "/home/u") && webdrop_place_ok("/mnt/x/a", "/home/u") &&
          webdrop_place_ok("/run/media/u/d/a", "/home/u") && webdrop_place_ok("/tmp/a.png", "/home/u"), "mounts and /tmp");
    const char *out_of_place[] = { "/etc/passwd", "/home/u/.ssh/id_ed25519", "/home/u/.config/lordos/settings.json",
                                   "/home/u/Docs/.secret", "/home/uu/a.png", "/home/u", "/proc/self/environ",
                                   "/run/user/1000/a", "/home/u/a/", "/tmp/.X11-unix/x", "relative/a", NULL };
    for (int i = 0; out_of_place[i]; i++) CHECK(!webdrop_place_ok(out_of_place[i], "/home/u"), "refused place: %s", out_of_place[i]);
    CHECK(!webdrop_place_ok("/home/u/a.png", NULL) && !webdrop_place_ok("/home/u/a.png", "") && !webdrop_place_ok("/a", "/"), "no home");

    char dir[] = "/tmp/webdrop-test.XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0, "mkdtemp"); return; }
    char a[PATH_MAX], big[PATH_MAX], sub[PATH_MAX], link[PATH_MAX], sp[PATH_MAX];
    snprintf(a, sizeof a, "%s/a.png", dir);
    snprintf(big, sizeof big, "%s/big.bin", dir);
    snprintf(sub, sizeof sub, "%s/folder", dir);
    snprintf(link, sizeof link, "%s/link.png", dir);
    snprintf(sp, sizeof sp, "%s/two words.txt", dir);
    put_file(a, 10);
    put_file(big, (size_t)WEBDROP_FILE_MAX + 1);
    put_file(sp, 0);
    mkdir(sub, 0755);
    CHECK(!symlink(a, link), "symlink");
    static char list[8 * PATH_MAX + 512];
    snprintf(list, sizeof list,
             "# a comment\r\nfile://%s\r\nhttps://example.com/x.png\r\nfile://%s\r\nfile://%s\r\nfile://%s\r\nfile://%s/two%%20words.txt\nfile://%s/missing\r\nfile://otherhost%s\r\n",
             a, big, sub, link, dir, dir, a);
    WebDropFile f[WEBDROP_FILES_MAX];
    int n = webdrop_files(list, strlen(list), "/home/u", f, WEBDROP_FILES_MAX);
    CHECK(n == 3, "the regular files only: %d", n);
    if (n == 3) {
        CHECK(!strcmp(f[0].name, "a.png") && f[0].size == 10 && f[0].fd >= 0, "a.png");
        CHECK(!strcmp(f[1].name, "a.png") && f[1].size == 10, "a link to a file is that file, under that file's name: %s", f[1].name);
        CHECK(!strcmp(f[2].name, "two words.txt") && f[2].size == 0, "an empty file, LF line end");
    }
    webdrop_close(f, n);
    /* a link to a hidden file is that hidden file: refused */
    char hid[PATH_MAX], tohid[PATH_MAX], hl[2 * PATH_MAX + 32];
    snprintf(hid, sizeof hid, "%s/.hidden", dir);
    snprintf(tohid, sizeof tohid, "%s/tohidden.png", dir);
    put_file(hid, 4);
    CHECK(!symlink(hid, tohid), "symlink to a hidden file");
    snprintf(hl, sizeof hl, "file://%s\r\nfile://%s\r\n", hid, tohid);
    n = webdrop_files(hl, strlen(hl), "/home/u", f, WEBDROP_FILES_MAX);
    CHECK(n == 0, "a hidden file and a link to it refused: %d", n);
    webdrop_close(f, n);
    unlink(tohid);
    unlink(hid);
    /* opened without following a link anywhere on the way: one put in place of a folder after realpath is refused */
    {
        char rd[PATH_MAX], rf[PATH_MAX], via[PATH_MAX], vf[PATH_MAX];
        snprintf(rd, sizeof rd, "%s/realdir", dir);
        snprintf(rf, sizeof rf, "%s/realdir/f.txt", dir);
        snprintf(via, sizeof via, "%s/via", dir);
        snprintf(vf, sizeof vf, "%s/via/f.txt", dir);
        mkdir(rd, 0755);
        put_file(rf, 3);
        CHECK(!symlink(rd, via), "symlink to a folder");
        int (*const opens[2])(const char *) = { webdrop_open, webdrop_open_walk };
        for (int k = 0; k < 2; k++) {
            int fd = opens[k](rf);
            CHECK(fd >= 0, "%d: a path without links opens", k);
            if (fd >= 0) close(fd);
            fd = opens[k](vf);
            CHECK(fd < 0, "%d: a link to a folder on the way is refused", k);
            if (fd >= 0) close(fd);
            fd = opens[k](link);
            CHECK(fd < 0, "%d: a link as the file itself is refused", k);
            if (fd >= 0) close(fd);
            CHECK(opens[k]("relative/f.txt") < 0 && opens[k]("/") < 0 && opens[k](NULL) < 0, "%d: not an absolute file path", k);
        }
        /* the list may name the file through the link (realpath resolves it): the file it leads to, under its name */
        char vl[PATH_MAX + 16];
        snprintf(vl, sizeof vl, "file://%s\n", vf);
        n = webdrop_files(vl, strlen(vl), "/home/u", f, WEBDROP_FILES_MAX);
        CHECK(n == 1 && !strcmp(f[0].name, "f.txt") && f[0].size == 3, "through a folder link: %d", n);
        webdrop_close(f, n);
        unlink(via);
        unlink(rf);
        rmdir(rd);
    }
    /* at most 20 */
    static char many[32 * (PATH_MAX + 16)];
    many[0] = 0;
    for (int i = 0; i < 30; i++) { size_t l = strlen(many); snprintf(many + l, sizeof many - l, "file://%s\r\n", a); }
    n = webdrop_files(many, strlen(many), "/home/u", f, WEBDROP_FILES_MAX);
    CHECK(n == WEBDROP_FILES_MAX, "at most %d: %d", WEBDROP_FILES_MAX, n);
    webdrop_close(f, n);
    CHECK(webdrop_files(many, strlen(many), "/home/u", f, 2) == 2, "a smaller limit");
    webdrop_close(f, 2);
    CHECK(webdrop_files("", 0, "/home/u", f, WEBDROP_FILES_MAX) == 0 && webdrop_files(NULL, 0, "/home/u", f, WEBDROP_FILES_MAX) == 0, "nothing");
    unlink(a);
    unlink(big);
    unlink(sp);
    unlink(link);
    rmdir(sub);
    rmdir(dir);
}

/* a paste: which text type, its bytes as UTF-8 (the "Imágenes" pasted as "ImÃ¡genes" case), the file lists */
static void test_clip(void) {
    CHECK(webclip_text_rank("text/plain;charset=utf-8") > webclip_text_rank("UTF8_STRING") &&
          webclip_text_rank("UTF8_STRING") > webclip_text_rank("text/plain") && webclip_text_rank("text/plain") > webclip_text_rank("STRING") &&
          webclip_text_rank("STRING") > 0, "text type order");
    CHECK(!webclip_text_rank("TEXT") && !webclip_text_rank("COMPOUND_TEXT") && !webclip_text_rank("text/html") && !webclip_text_rank(NULL) &&
          !webclip_text_rank("text/uri-list"), "never read as text");

    static const char utf8[] = "/home/u/Im\xc3\xa1genes/hacker.jpg", latin1[] = "/home/u/Im\xe1genes/hacker.jpg";
    static const char mojibake[] = "/home/u/Im\xc3\x83\xc2\xa1genes/hacker.jpg";     /* UTF-8 read as Latin-1, once more as UTF-8 */
    size_t n = 0;
    char *t = webclip_text_utf8("text/plain;charset=utf-8", utf8, strlen(utf8), &n);
    CHECK(t && n == strlen(utf8) && !strcmp(t, utf8), "UTF-8 as it is");
    free(t);
    t = webclip_text_utf8("UTF8_STRING", utf8, strlen(utf8), &n);
    CHECK(t && !strcmp(t, utf8), "UTF8_STRING as it is");
    free(t);
    t = webclip_text_utf8("text/plain", utf8, strlen(utf8), &n);
    CHECK(t && !strcmp(t, utf8) && strcmp(t, mojibake), "text/plain that is UTF-8: not converted again");
    free(t);
    t = webclip_text_utf8("text/plain", latin1, strlen(latin1), &n);
    CHECK(t && !strcmp(t, utf8) && n == strlen(utf8), "text/plain that isn't UTF-8: from Latin-1");
    free(t);
    t = webclip_text_utf8("STRING", latin1, strlen(latin1), &n);
    CHECK(t && !strcmp(t, utf8), "STRING: from Latin-1");
    free(t);
    t = webclip_text_utf8("STRING", utf8, strlen(utf8), &n);
    CHECK(t && !strcmp(t, mojibake), "STRING is Latin-1 even when its bytes look like UTF-8");
    free(t);
    CHECK(!webclip_text_utf8("text/plain;charset=utf-8", latin1, strlen(latin1), &n) && !webclip_text_utf8("UTF8_STRING", latin1, strlen(latin1), &n),
          "a UTF-8 type that isn't UTF-8 refused");
    CHECK(!webclip_text_utf8("TEXT", "abc", 3, &n) && !webclip_text_utf8("text/html", "abc", 3, &n), "other types refused");
    t = webclip_text_utf8("text/plain", "", 0, &n);
    CHECK(t && n == 0 && !t[0], "empty");
    free(t);
    t = webclip_text_utf8("STRING", "\xff\x80", 2, &n);
    CHECK(t && n == 4 && !memcmp(t, "\xc3\xbf\xc2\x80", 4), "Latin-1 high bytes");
    free(t);

    CHECK(webclip_utf8_valid("", 0) && webclip_utf8_valid("a\xe2\x82\xac\xf0\x9f\x98\x80", 8), "valid UTF-8 (euro, emoji)");
    static const char *const bad[] = { "\xc0\xaf", "\xe0\x80\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xc3", "\xe2\x82", "\x80", "\xfe" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) CHECK(!webclip_utf8_valid(bad[i], strlen(bad[i])), "invalid UTF-8 %zu", i);

    /* WebKit's own paste garbles anything past ASCII: lord-web pastes it */
    CHECK(webclip_webkit_reads("/home/u/a.txt", 13) && !webclip_webkit_reads(utf8, strlen(utf8)) && webclip_webkit_reads(NULL, 0), "WebKit reads ASCII only");

    CHECK(webclip_list_rank(WEBCLIP_URIS) == 2 && webclip_list_rank(WEBCLIP_GNOME) == 1 && !webclip_list_rank("text/plain") &&
          !webclip_list_rank("application/x-kde-cutselection") && !webclip_list_rank(NULL), "file list types");
    static const char gnome[] = "copy\nfile:///home/u/a.png\nfile:///home/u/b.png", gcut[] = "cut\r\nfile:///home/u/a.png";
    CHECK(webclip_list_body(WEBCLIP_GNOME, gnome, strlen(gnome)) == 5, "gnome: after copy");
    CHECK(webclip_list_body(WEBCLIP_GNOME, gcut, strlen(gcut)) == 5, "gnome: after cut, CRLF");
    CHECK(webclip_list_body(WEBCLIP_GNOME, "copy", 4) == 4, "gnome: only the action");
    CHECK(webclip_list_body(WEBCLIP_GNOME, "file:///a", 9) == 0, "gnome without an action line");
    CHECK(webclip_list_body(WEBCLIP_URIS, gnome, strlen(gnome)) == 0, "a uri-list starts at once");
    static const char uris[] = "# from Files\r\nfile:///home/u/Im%C3%A1genes/hacker.jpg\r\n\r\nfile:///home/u/b.txt";
    CHECK(webclip_list_count(uris, strlen(uris)) == 2 && webclip_list_count(gnome + 5, strlen(gnome) - 5) == 2 && webclip_list_count(NULL, 0) == 0,
          "URI lines counted");

    /* the files of a pasted list go through the drop's checks: a Files copy of a file whose folder isn't ASCII */
    char dir[] = "/tmp/webclip-test.XXXXXX";
    if (!mkdtemp(dir)) { CHECK(0, "mkdtemp"); return; }
    char sub[64], f1[96], hid[64];
    snprintf(sub, sizeof sub, "%s/Im\xc3\xa1genes", dir);
    snprintf(f1, sizeof f1, "%s/hacker.jpg", sub);
    snprintf(hid, sizeof hid, "%s/.secret", dir);
    mkdir(sub, 0755);
    put_file(f1, 6753);
    put_file(hid, 3);
    char list[512];
    snprintf(list, sizeof list, "copy\nfile://%s/Im%%C3%%A1genes/hacker.jpg\nfile://%s\nfile://%s/Im%%C3%%A1genes\n", dir, hid, dir);
    size_t at = webclip_list_body(WEBCLIP_GNOME, list, strlen(list));
    WebDropFile f[WEBDROP_FILES_MAX];
    int k = webdrop_files(list + at, strlen(list) - at, "/home/u", f, WEBDROP_FILES_MAX);
    CHECK(k == 1 && !strcmp(f[0].name, "hacker.jpg") && f[0].size == 6753, "a pasted list: the file, not the hidden one nor the folder: %d", k);
    CHECK(webclip_list_count(list + at, strlen(list) - at) == 3, "three on the list");
    webdrop_close(f, k);
    unlink(f1);
    unlink(hid);
    rmdir(sub);
    rmdir(dir);
}

static void test_registry_options(void) {
    static const char base[] =
        "{ \"schema\": 1, \"id\": \"chat\", \"name\": \"Chat\", \"startUrl\": \"https://web.chat.example/\", \"scope\": \"https://web.chat.example/\","
        " \"origin\": \"https://web.chat.example\", \"source\": \"catalog\", \"background\": true, %s \"profiles\": [ { \"id\": \"default\", \"name\": \"Default\" } ] }";
    char j[1024], out[WEBREG_FILE_MAX];
    WebApp a;
    snprintf(j, sizeof j, base, "");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && !a.tray && a.notify_sound == WEBREG_SOUND_AUTO, "tray off and notifySound auto when missing");
    size_t n = webreg_write(&a, out, sizeof out);
    CHECK(n && !strstr(out, "tray") && !strstr(out, "notifySound"), "the defaults aren't written (an older lord-web reads the file)");
    snprintf(j, sizeof j, base, "\"tray\": true, \"notifySound\": \"app\",");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.tray && a.notify_sound == WEBREG_SOUND_APP, "tray and notifySound read");
    n = webreg_write(&a, out, sizeof out);
    WebApp b;
    CHECK(n && !webreg_parse(out, n, &b, NULL, 0) && b.tray && b.notify_sound == WEBREG_SOUND_APP, "written and read back");
    const char *sounds[] = { "auto", "app", "system", "none" };
    for (int i = 0; i < 4; i++) {
        char v[64];
        snprintf(v, sizeof v, "\"notifySound\": \"%s\",", sounds[i]);
        snprintf(j, sizeof j, base, v);
        CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.notify_sound == i && !strcmp(webreg_sound_name(i), sounds[i]), "notifySound %s", sounds[i]);
    }
    const char *bad[] = { "\"tray\": 1,", "\"tray\": \"yes\",", "\"notifySound\": \"loud\",", "\"notifySound\": true,", "\"notifySound\": \"\",",
                          "\"trayIcon\": true,", "\"tray\": true, \"tray\": false,", NULL };
    for (int i = 0; bad[i]; i++) {
        snprintf(j, sizeof j, base, bad[i]);
        CHECK(webreg_parse(j, strlen(j), &a, NULL, 0) < 0, "refused: %s", bad[i]);
    }
    CHECK(webreg_sound_value("none") == WEBREG_SOUND_NONE && webreg_sound_value("x") < 0 && !webreg_sound_name(9), "names");

    /* colorScheme: the app's Appearance, auto when missing and never written as auto */
    snprintf(j, sizeof j, base, "");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.color_scheme == WEBREG_SCHEME_AUTO, "colorScheme auto when missing");
    n = webreg_write(&a, out, sizeof out);
    CHECK(n && !strstr(out, "colorScheme"), "colorScheme auto isn't written");
    const char *schemes[] = { "auto", "light", "dark" };
    for (int i = 0; i < 3; i++) {
        char v[64];
        snprintf(v, sizeof v, "\"colorScheme\": \"%s\",", schemes[i]);
        snprintf(j, sizeof j, base, v);
        CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.color_scheme == i && !strcmp(webreg_scheme_name(i), schemes[i]), "colorScheme %s", schemes[i]);
        n = webreg_write(&a, out, sizeof out);
        CHECK(n && !webreg_parse(out, n, &b, NULL, 0) && b.color_scheme == i && (i == 0) == !strstr(out, "colorScheme"), "colorScheme %s written and read back", schemes[i]);
    }
    const char *bad_scheme[] = { "\"colorScheme\": \"Dark\",", "\"colorScheme\": \"system\",", "\"colorScheme\": \"\",", "\"colorScheme\": 1,",
                                 "\"colorScheme\": true,", "\"colorScheme\": \"dark\", \"colorScheme\": \"light\",", "\"appearance\": \"dark\",", NULL };
    for (int i = 0; bad_scheme[i]; i++) {
        snprintf(j, sizeof j, base, bad_scheme[i]);
        CHECK(webreg_parse(j, strlen(j), &a, NULL, 0) < 0, "refused: %s", bad_scheme[i]);
    }
    snprintf(j, sizeof j, base, "");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0), "base");
    a.color_scheme = 3;
    CHECK(!webreg_write(&a, out, sizeof out), "a bad colorScheme is never written");

    /* a profile's userAgent (its Browser identity): chrome when missing and never written as chrome */
    static const char pbase[] =
        "{ \"schema\": 1, \"id\": \"chat\", \"name\": \"Chat\", \"startUrl\": \"https://web.chat.example/\", \"scope\": \"https://web.chat.example/\","
        " \"origin\": \"https://web.chat.example\", \"source\": \"catalog\", \"background\": true, \"profiles\": [ { \"id\": \"default\", \"name\": \"Default\" },"
        " { \"id\": \"work\", \"name\": \"Work\"%s } ] }";
    snprintf(j, sizeof j, pbase, "");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.profiles[0].user_agent == WEBREG_UA_CHROME && a.profiles[1].user_agent == WEBREG_UA_CHROME, "userAgent chrome when missing");
    n = webreg_write(&a, out, sizeof out);
    CHECK(n && !strstr(out, "userAgent"), "userAgent chrome isn't written");
    const char *uas[] = { "chrome", "edge", "firefox", "lordos" };
    for (int i = 0; i < 4; i++) {
        char v[64];
        snprintf(v, sizeof v, ", \"userAgent\": \"%s\"", uas[i]);
        snprintf(j, sizeof j, pbase, v);
        CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.profiles[1].user_agent == i && a.profiles[0].user_agent == WEBREG_UA_CHROME, "userAgent %s", uas[i]);
        n = webreg_write(&a, out, sizeof out);
        CHECK(n && !webreg_parse(out, n, &b, NULL, 0) && b.profiles[1].user_agent == i && b.profiles[0].user_agent == WEBREG_UA_CHROME &&
              (i == 0) == !strstr(out, "userAgent"), "userAgent %s written and read back", uas[i]);
    }
    snprintf(j, sizeof j, pbase, ", \"color\": \"blue\", \"userAgent\": \"firefox\"");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.profiles[1].user_agent == WEBREG_UA_FIREFOX && !strcmp(a.profiles[1].color, "blue"), "with a color");
    const char *bad_ua[] = { ", \"userAgent\": \"Chrome\"", ", \"userAgent\": \"safari\"", ", \"userAgent\": \"\"", ", \"userAgent\": 1",
                             ", \"userAgent\": null", ", \"userAgent\": \"Mozilla/5.0 (X11; Linux x86_64) Chrome/157.0.0.0\"",
                             ", \"userAgent\": \"lordos\", \"userAgent\": \"firefox\"", ", \"userAgent\": \"lordos\", \"color\": \"pink\"",
                             ", \"browser\": \"firefox\"", ", \"color\": \"blue\", \"userAgent\": \"firefox\", \"x\": 1",
                             ", \"userAgent\": \"Experimental\"", ", \"userAgent\": \"experimental \"", NULL };
    /* "experimental" (removed): an old file still loads, the profile is the default, and the word isn't written back */
    snprintf(j, sizeof j, pbase, ", \"color\": \"blue\", \"userAgent\": \"experimental\"");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0) && a.profiles[1].user_agent == WEBREG_UA_CHROME && !strcmp(a.profiles[1].color, "blue"), "experimental is read as chrome");
    n = webreg_write(&a, out, sizeof out);
    CHECK(n && !strstr(out, "userAgent") && !strstr(out, "experimental"), "experimental isn't written back");
    for (int i = 0; bad_ua[i]; i++) {
        snprintf(j, sizeof j, pbase, bad_ua[i]);
        CHECK(webreg_parse(j, strlen(j), &a, NULL, 0) < 0, "refused: %s", bad_ua[i]);
    }
    snprintf(j, sizeof j, base, "\"userAgent\": \"firefox\",");
    CHECK(webreg_parse(j, strlen(j), &a, NULL, 0) < 0, "userAgent belongs to a profile, not the app");
    snprintf(j, sizeof j, pbase, "");
    CHECK(!webreg_parse(j, strlen(j), &a, NULL, 0), "base");
    a.profiles[1].user_agent = WEBREG_UA_N;
    CHECK(!webreg_write(&a, out, sizeof out), "a bad userAgent is never written");
    a.profiles[1].user_agent = -1;
    CHECK(!webreg_write(&a, out, sizeof out) && webreg_check(&a, NULL, 0) < 0, "nor a negative one");
    CHECK(webreg_scheme_value("light") == WEBREG_SCHEME_LIGHT && webreg_scheme_value("x") < 0 && webreg_scheme_value(NULL) < 0 && !webreg_scheme_name(3) &&
          !webreg_scheme_name(-1), "scheme names");
}

static int same(const int *a, int n, const int *b, int m) {
    if (n != m) return 0;
    for (int i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static void test_edit(void) {
    static const char *const names[] = { "undo", "redo", "cut", "copy", "paste", "selectAll" };
    static const char *const wk[] = { "Undo", "Redo", "Cut", "Copy", "Paste", "SelectAll" };
    for (int i = 0; i < 6; i++) {
        int k = webedit_command(names[i]);
        CHECK(k >= 0 && !strcmp(webedit_name(k), names[i]) && !strcmp(webedit_webkit(k), wk[i]), "edit %s", names[i]);
    }
    static const char *const bad[] = { "", "Copy", "selectall", "delete", "InsertHTML", "copy ", "paste\n", "copyLink" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) CHECK(webedit_command(bad[i]) < 0, "edit refuses '%s'", bad[i]);
    CHECK(webedit_command(NULL) < 0 && !webedit_name(-1) && !webedit_webkit(WEBEDIT_N), "edit: nothing");

    int it[WEBMENU_N];
    int n;
#define IS(...) same(it, n, (const int[]){ __VA_ARGS__ }, (int)(sizeof((const int[]){ __VA_ARGS__ }) / sizeof(int)))
    n = webmenu_items(0, it);
    CHECK(IS(WEBMENU_RELOAD, WEBMENU_SELECT_ALL, WEBMENU_INSPECT), "the page itself: Reload, Select All, Inspect (%d)", n);
    n = webmenu_items(WEBMENU_AT_BACK | WEBMENU_AT_FORWARD, it);
    CHECK(IS(WEBMENU_BACK, WEBMENU_FORWARD, WEBMENU_RELOAD, WEBMENU_SELECT_ALL, WEBMENU_INSPECT), "with history: Back, Forward first");
    n = webmenu_items(WEBMENU_AT_SELECTION, it);
    CHECK(IS(WEBMENU_COPY, WEBMENU_SPEECH, WEBMENU_INSPECT), "a selection without words: Copy, Speech, Inspect");
    n = webmenu_items(WEBMENU_AT_SELECTION | WEBMENU_AT_SEARCH | WEBMENU_AT_HIGHLIGHT | WEBMENU_AT_BACK, it);
    CHECK(IS(WEBMENU_COPY, WEBMENU_COPY_HIGHLIGHT, WEBMENU_SEARCH, WEBMENU_SPEECH, WEBMENU_INSPECT), "selected text: Copy, Copy Link to Highlight, Search, Speech, Inspect (no Back)");
    n = webmenu_items(WEBMENU_AT_EDITABLE, it);
    CHECK(IS(WEBMENU_UNDO, WEBMENU_REDO, WEBMENU_PASTE, WEBMENU_PASTE_PLAIN, WEBMENU_SELECT_ALL, WEBMENU_EMOJI, WEBMENU_INSPECT), "an empty field");
    n = webmenu_items(WEBMENU_AT_EDITABLE | WEBMENU_AT_SELECTION | WEBMENU_AT_SEARCH | WEBMENU_AT_HIGHLIGHT, it);
    CHECK(IS(WEBMENU_UNDO, WEBMENU_REDO, WEBMENU_CUT, WEBMENU_COPY, WEBMENU_PASTE, WEBMENU_PASTE_PLAIN, WEBMENU_SELECT_ALL, WEBMENU_EMOJI,
             WEBMENU_SEARCH, WEBMENU_SPEECH, WEBMENU_INSPECT), "a field with a selection: Cut and Copy, Search, no link to a highlight in a field");
    n = webmenu_items(WEBMENU_AT_EDITABLE | WEBMENU_AT_GUESSES(3) | WEBMENU_AT_IGNORE | WEBMENU_AT_LEARN, it);
    CHECK(n > 5 && it[0] == WEBMENU_SPELL_1 && it[2] == WEBMENU_SPELL_3 && it[3] == WEBMENU_IGNORE_SPELLING && it[4] == WEBMENU_LEARN_SPELLING && it[5] == WEBMENU_UNDO,
          "a misspelled word: WebKit's suggestions, Ignore, Add to Dictionary, then Undo");
    n = webmenu_items(WEBMENU_AT_GUESSES(7), it);
    CHECK(IS(WEBMENU_RELOAD, WEBMENU_SELECT_ALL, WEBMENU_INSPECT), "suggestions only in a field");
    n = webmenu_items(WEBMENU_AT_EDITABLE | WEBMENU_AT_GUESSES(7), it);
    CHECK(n > 5 && it[4] == WEBMENU_SPELL_5 && it[5] == WEBMENU_UNDO, "at most five suggestions");
    n = webmenu_items(WEBMENU_AT_LINK, it);
    CHECK(IS(WEBMENU_OPEN_LINK, WEBMENU_COPY_LINK, WEBMENU_INSPECT), "a link");
    n = webmenu_items(WEBMENU_AT_IMAGE | WEBMENU_AT_IMAGE_WEB | WEBMENU_AT_IMAGE_SAVE, it);
    CHECK(IS(WEBMENU_OPEN_IMAGE, WEBMENU_SAVE_IMAGE, WEBMENU_COPY_IMAGE, WEBMENU_COPY_IMAGE_ADDRESS, WEBMENU_INSPECT), "a web image");
    n = webmenu_items(WEBMENU_AT_IMAGE | WEBMENU_AT_IMAGE_SAVE, it);
    CHECK(IS(WEBMENU_SAVE_IMAGE, WEBMENU_COPY_IMAGE, WEBMENU_INSPECT), "an image the page made: no address to open or copy");
    n = webmenu_items(WEBMENU_AT_MEDIA | WEBMENU_AT_PAUSED | WEBMENU_AT_LOOP | WEBMENU_AT_VIDEO | WEBMENU_AT_MEDIA_SAVE, it);
    CHECK(IS(WEBMENU_PLAY, WEBMENU_MUTE, WEBMENU_LOOP, WEBMENU_CONTROLS, WEBMENU_SAVE_VIDEO, WEBMENU_INSPECT), "a paused video with sound");
    unsigned ck = webmenu_checked(WEBMENU_AT_MEDIA | WEBMENU_AT_PAUSED | WEBMENU_AT_LOOP | WEBMENU_AT_VIDEO | WEBMENU_AT_MEDIA_SAVE, it, n);
    CHECK(ck == 1u << 2, "only Loop checked (%#x)", ck);
    n = webmenu_items(WEBMENU_AT_MEDIA | WEBMENU_AT_MUTED | WEBMENU_AT_CONTROLS, it);
    CHECK(IS(WEBMENU_PAUSE, WEBMENU_UNMUTE, WEBMENU_LOOP, WEBMENU_CONTROLS, WEBMENU_INSPECT), "a muted, playing audio fed by the page: nothing to save");
    CHECK(webmenu_checked(WEBMENU_AT_MEDIA | WEBMENU_AT_MUTED | WEBMENU_AT_CONTROLS, it, n) == 1u << 3, "Show Controls checked");
    n = webmenu_items(~0u, it);
    CHECK(n <= 32 && n > 20, "everything: %d items, within the check mask", n);
    CHECK(webmenu_shell_only(WEBMENU_EMOJI) && webmenu_shell_only(WEBMENU_SPEECH) && webmenu_shell_only(WEBMENU_INSPECT) && !webmenu_shell_only(WEBMENU_COPY), "the shell's own items");
#undef IS

    const char *ok[] = { "copy", "selectAll", "openLink" };
    n = webmenu_parse(ok, 3, it);
    CHECK(n == 3 && it[0] == WEBMENU_COPY && it[2] == WEBMENU_OPEN_LINK, "parse");
    const char *old[] = { "cut", "copy", "paste", "selectAll", "copyLink", "openLink", "copyImage" };
    CHECK(webmenu_parse(old, 7, it) == 7, "the older lord-web's seven still parse");
    const char *all_names[WEBMENU_N];
    for (int i = 0; i < WEBMENU_N; i++) all_names[i] = webmenu_name(i);
    CHECK(webmenu_parse(all_names, WEBMENU_N, it) == WEBMENU_N, "every item once");
    const char *twice[] = { "copy", "copy" };
    CHECK(webmenu_parse(twice, 2, it) < 0, "an item twice is refused");
    const char *unknown[] = { "copy", "Delete everything" };
    CHECK(webmenu_parse(unknown, 2, it) < 0, "an unknown item (text) is refused");
    const char *nul[] = { "copy", NULL };
    CHECK(webmenu_parse(nul, 2, it) < 0, "a missing item is refused");
    CHECK(webmenu_parse(ok, 0, it) < 0 && webmenu_parse(names, WEBMENU_N + 1, it) < 0 && webmenu_parse(NULL, 1, it) < 0, "none, or too many");
    for (int i = 0; i < WEBMENU_N; i++) CHECK(webmenu_item(webmenu_name(i)) == i, "menu name %d", i);
    CHECK(!webmenu_name(WEBMENU_N) && webmenu_item("") < 0, "menu: nothing");
}

/* which word lord-server tells an app: its Appearance, or the desktop's for auto; until WPEPlatform
 * (WEBSCHEME_PER_APP 0) a stored light or dark is auto too */
static void test_scheme_for_app(void) {
    const int desk[] = { -1, WEBSCHEME_LIGHT, WEBSCHEME_DARK };
    for (int d = 0; d < 3; d++) {
        CHECK(webscheme_for_app(WEBREG_SCHEME_AUTO, desk[d]) == desk[d], "auto follows the desktop (%d)", desk[d]);
#if WEBSCHEME_PER_APP
        CHECK(webscheme_for_app(WEBREG_SCHEME_LIGHT, desk[d]) == WEBSCHEME_LIGHT, "light whatever the desktop (%d)", desk[d]);
        CHECK(webscheme_for_app(WEBREG_SCHEME_DARK, desk[d]) == WEBSCHEME_DARK, "dark whatever the desktop (%d)", desk[d]);
#else
        CHECK(webscheme_for_app(WEBREG_SCHEME_LIGHT, desk[d]) == desk[d], "a stored light follows the desktop (%d)", desk[d]);
        CHECK(webscheme_for_app(WEBREG_SCHEME_DARK, desk[d]) == desk[d], "a stored dark follows the desktop (%d)", desk[d]);
#endif
    }
    CHECK(webscheme_for_app(7, WEBSCHEME_DARK) == WEBSCHEME_DARK && webscheme_for_app(-3, WEBSCHEME_LIGHT) == WEBSCHEME_LIGHT, "a bad value is auto");
    CHECK(webscheme_for_app(WEBREG_SCHEME_AUTO, 5) == -1 && webscheme_for_app(WEBREG_SCHEME_AUTO, -2) == -1, "a bad desktop value is not known");
}

static void test_scheme(void) {
    test_scheme_for_app();
    CHECK(webscheme_parse("light") == WEBSCHEME_LIGHT && webscheme_parse("dark") == WEBSCHEME_DARK, "scheme: the two words");
    static const char *const bad[] = { "", "Dark", "DARK", "dark ", " dark", "dark\n", "prefer-dark", "default", "1", "true", "no-preference", "darkk", "lig" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) CHECK(webscheme_parse(bad[i]) < 0, "scheme refuses '%s'", bad[i]);
    CHECK(webscheme_parse(NULL) < 0, "scheme: NULL");
    CHECK(!strcmp(webscheme_name(WEBSCHEME_LIGHT), "light") && !strcmp(webscheme_name(WEBSCHEME_DARK), "dark") && !webscheme_name(2) && !webscheme_name(-1),
          "scheme names");
    for (int k = 0; k < 2; k++) CHECK(webscheme_parse(webscheme_name(k)) == k, "scheme round trip %d", k);
    CHECK(webscheme_from_env("dark") == WEBSCHEME_DARK && webscheme_from_env("light") == WEBSCHEME_LIGHT, "env");
    CHECK(webscheme_from_env(NULL) == WEBSCHEME_LIGHT && webscheme_from_env("Dark") == WEBSCHEME_LIGHT && webscheme_from_env("") == WEBSCHEME_LIGHT,
          "env: anything else is light");

    const char *key = "0123456789abcdef0123456789abcdef";
    char *s = webscheme_script("(function (k, d) {})", key, WEBSCHEME_DARK);
    CHECK(s && !strcmp(s, "(function (k, d) {})(\"__lordosScheme0123456789abcdef0123456789abcdef\", true);\n"), "script dark: %s", s ? s : "NULL");
    free(s);
    s = webscheme_script("(function (k, d) {})", key, WEBSCHEME_LIGHT);
    CHECK(s && strstr(s, "\", false);\n"), "script light");
    free(s);
    s = webscheme_call(key, WEBSCHEME_DARK);
    CHECK(s && !strcmp(s, "(function () { var f = window.__lordosScheme0123456789abcdef0123456789abcdef; if (typeof f === 'function') f(true); })();"),
          "call dark: %s", s ? s : "NULL");
    free(s);
    s = webscheme_call(key, WEBSCHEME_LIGHT);
    CHECK(s && strstr(s, "f(false);"), "call light");
    free(s);
    static const char *const badkey[] = { "", "0123456789abcdef0123456789abcde", "0123456789abcdef0123456789abcdef0", "0123456789ABCDEF0123456789abcdef",
                                          "0123456789abcdef0123456789abcde\"", "0123456789abcdef'); alert(1); ('ab", "0123456789abcdef 123456789abcdef" };
    for (size_t i = 0; i < sizeof badkey / sizeof badkey[0]; i++)
        CHECK(!webscheme_script("x", badkey[i], WEBSCHEME_DARK) && !webscheme_call(badkey[i], WEBSCHEME_DARK), "bad key %zu refused", i);
    CHECK(!webscheme_script(NULL, key, 0) && !webscheme_script("x", NULL, 0) && !webscheme_script("x", key, 2) && !webscheme_call(key, -1), "script: nothing");
}

/* #144: a load that failed for lack of network is retried (and shown as lord-web's page), any other failure isn't */
static void test_offline(void) {
    static const struct { const char *domain; int code, net; } cases[] = {
        { WEBOFFLINE_DOMAIN_RESOLVER, 0, 1 },               /* G_RESOLVER_ERROR_NOT_FOUND: "Name or service not known" */
        { WEBOFFLINE_DOMAIN_RESOLVER, 1, 1 },               /* TEMPORARY_FAILURE */
        { WEBOFFLINE_DOMAIN_RESOLVER, 2, 1 },               /* INTERNAL */
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_TIMED_OUT, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_HOST_NOT_FOUND, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_HOST_UNREACHABLE, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_NETWORK_UNREACHABLE, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_CONNECTION_REFUSED, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_PROXY_FAILED, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_CONNECTION_CLOSED, 1 },
        { WEBOFFLINE_DOMAIN_IO, WEBOFFLINE_IO_NOT_CONNECTED, 1 },
        { WEBOFFLINE_DOMAIN_IO, 19, 0 },                    /* G_IO_ERROR_CANCELLED: a newer load */
        { WEBOFFLINE_DOMAIN_IO, 1, 0 },                     /* NOT_FOUND (a file) */
        { WEBOFFLINE_DOMAIN_IO, 0, 0 },
        { WEBOFFLINE_DOMAIN_WEBKIT, WEBOFFLINE_WEBKIT_TRANSPORT, 1 },
        { WEBOFFLINE_DOMAIN_WEBKIT, 302, 0 },               /* WEBKIT_NETWORK_ERROR_CANCELLED */
        { WEBOFFLINE_DOMAIN_WEBKIT, 399, 0 },               /* FAILED: not known to be the network */
        { WEBOFFLINE_DOMAIN_WEBKIT, 301, 0 },               /* UNKNOWN_PROTOCOL */
        { "WebKitPolicyError", 102, 0 },                    /* a download interrupts the load */
        { "g-tls-error-quark", 0, 0 },
        { "g-tls-error-quark", 24, 0 },
        { "WebKitNetworkErrorX", 300, 0 },
        { "g-resolver-error-quark-", 0, 0 },
        { "", 0, 0 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        CHECK(weboffline_is_network_error(cases[i].domain, cases[i].code) == cases[i].net, "network error %s %d", cases[i].domain, cases[i].code);
    CHECK(!weboffline_is_network_error(NULL, 0), "no domain");

    static const unsigned delays[] = { 2, 2, 4, 8, 16, 32, 60, 60, 60 };
    for (unsigned f = 0; f < sizeof delays / sizeof *delays; f++) CHECK(weboffline_delay_s(f) == delays[f], "delay after %u = %u", f, weboffline_delay_s(f));
    CHECK(weboffline_delay_s(33) == 60 && weboffline_delay_s(1000) == 60 && weboffline_delay_s(~0u) == 60, "the delay stays at 60 s");

    char out[4096];
    size_t n = weboffline_html("A<b>&\"'", "No connection", "It will try again.", "Press Ctrl+R.", "web.example.com", 0, out, sizeof out);
    CHECK(n > 0 && n == strlen(out), "page length");
    CHECK(strstr(out, "<title dir=\"auto\">A&lt;b&gt;&amp;&quot;&#39;</title>") != NULL, "title escaped: %s", out);
    CHECK(!strstr(out, "<b>") && !strstr(out, "<script"), "no markup from the words, no script");
    CHECK(strstr(out, "default-src 'none'") != NULL, "a policy without scripts");
    CHECK(strstr(out, ">web.example.com<") && strstr(out, ">No connection<") && strstr(out, ">Press Ctrl+R.<"), "the words");
    CHECK(strstr(out, "background:#ffffff") != NULL, "light");
    n = weboffline_html("App", "\xd9\x84\xd8\xa7", "b", "c", "", 1, out, sizeof out);
    CHECK(n > 0 && strstr(out, "background:#1f1f23") && !strstr(out, "dir=\"ltr\""), "dark, no host line");
    CHECK(strstr(out, "<h1 dir=\"auto\">\xd9\x84\xd8\xa7</h1>") != NULL, "each line takes its own direction");
    CHECK(weboffline_html("App", "a", "b", "c", "h", 0, out, 64) == 0 && out[0] == 0, "too small: nothing");
    CHECK(weboffline_html("App", "a", "b", "c", NULL, 0, out, sizeof out) > 0, "no host");
    CHECK(weboffline_html("App", "a", "b", "c", "h", 0, NULL, 0) == 0, "no buffer");
}

/* the gate in front of WebKit's inspector (webguard.c): the request head, Host, Origin, the one-time secret, the cookie */
#define GSECRET "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
#define GCOOKIE "abcdefghijklmnopqrstuvwxyz0123456789-_ABCDE"
static int gv(const WebGuardKeys *k, const char *head) { return webguard_check(head, strlen(head), k); }

static void test_guard(void) {
    /* the backend ports: on the browsers' bad port list, none below 1024, not X11's or NFS's */
    CHECK(WEBGUARD_BACKEND_NPORTS >= 10, "backend ports: %zu", WEBGUARD_BACKEND_NPORTS);
    for (size_t i = 0; i < WEBGUARD_BACKEND_NPORTS; i++)
        CHECK(WEBGUARD_BACKEND_PORTS[i] >= 1024 && WEBGUARD_BACKEND_PORTS[i] != 6000 && WEBGUARD_BACKEND_PORTS[i] != 2049, "backend port %u", WEBGUARD_BACKEND_PORTS[i]);
    CHECK(webguard_backend_port_ok(6665) && webguard_backend_port_ok(10080) && !webguard_backend_port_ok(41234) && !webguard_backend_port_ok(4190)
          && !webguard_backend_port_ok(6679), "bad ports only (4190 and 6679 reach Chromium 156)");

    /* base64url */
    unsigned char raw[32];
    for (int i = 0; i < 32; i++) raw[i] = (unsigned char)(i * 37 + 250);
    char t[64];
    CHECK(webguard_b64url(raw, 32, t, sizeof t) == WEBGUARD_TOKEN_LEN && strspn(t, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == WEBGUARD_TOKEN_LEN, "b64url: %s", t);
    CHECK(webguard_b64url((const unsigned char *)"\xfb\xff", 2, t, sizeof t) == 3 && !strcmp(t, "-_8"), "b64url: url-safe letters: %s", t);
    CHECK(webguard_b64url(raw, 32, t, 43) == 0, "b64url: too small");

    WebGuardKeys k;
    CHECK(webguard_set_keys(&k, 40001, "short", GCOOKIE) == -1 && webguard_set_keys(&k, 40001, GSECRET, GSECRET "A") == -1
          && webguard_set_keys(&k, 40001, GSECRET, "abcdefghijklmnopqrstuvwxyz0123456789+/ABCDE") == -1 && webguard_set_keys(&k, 80, GSECRET, GCOOKIE) == -1,
          "keys: 43 base64url characters and a port of 1024 and up");
    CHECK(webguard_set_keys(&k, 40001, GSECRET, GCOOKIE) == 0, "keys");

    /* where the head ends; the size bound */
    CHECK(webguard_head_end("GET / HTTP/1.1\r\nHost: x\r\n\r\nrest", 31) == 27, "head end");
    CHECK(webguard_head_end("GET / HTTP/1.1\r\nHost: x\r\n", 25) == 0, "head: not yet");
    static char big[WEBGUARD_HEAD_MAX + 8];
    memset(big, 'a', sizeof big);
    CHECK(webguard_head_end(big, WEBGUARD_HEAD_MAX) == -1 && webguard_head_end(big, sizeof big) == -1, "head: too big");
    memcpy(big + WEBGUARD_HEAD_MAX - 4, "\r\n\r\n", 4);
    CHECK(webguard_head_end(big, sizeof big) == WEBGUARD_HEAD_MAX, "head: the end at the limit");
    memcpy(big + WEBGUARD_HEAD_MAX - 3, "\r\n\r\n", 4);
    CHECK(webguard_head_end(big, sizeof big) == -1, "head: the end past the limit");

    const char *ck = "Cookie: lordos-inspect-40001=" GCOOKIE "\r\n";
    char h[2048];
    /* the one-time address: Host checked, the cookie not needed */
    CHECK(gv(&k, "GET /" GSECRET "/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_OPEN, "open");
    CHECK(gv(&k, "GET /" GSECRET " HTTP/1.1\r\nHost: localhost:40001\r\n\r\n") == WEBGUARD_OPEN, "open without the slash, localhost");
    CHECK(gv(&k, "GET /" GSECRET "/x HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "open: exactly the secret");
    CHECK(gv(&k, "GET /" GSECRET "?a HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "open: no query");
    CHECK(gv(&k, "GET /AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAB/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "open: last letter differs");
    CHECK(gv(&k, "GET /BAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "open: first letter differs");
    CHECK(gv(&k, "GET /" GSECRET "/ HTTP/1.1\r\nHost: evil.example:40001\r\n\r\n") == WEBGUARD_DENY, "open: rebinding host");
    CHECK(gv(&k, "GET /" GSECRET "/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: http://evil.example\r\n\r\n") == WEBGUARD_DENY, "open: other origin");
    WebGuardKeys used = k;
    memset(used.secret, 0, sizeof used.secret);
    CHECK(gv(&used, "GET /" GSECRET "/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "open: once");
    CHECK(gv(&used, "GET // HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "open: no secret is no address");

    /* with the cookie */
    snprintf(h, sizeof h, "GET /Main.html?ws=127.0.0.1:40001/socket/1/1/WebPage HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_FORWARD, "cookie: forward");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nhost:localhost:40001 \r\nCOOKIE: a=b; lordos-inspect-40002=x;lordos-inspect-40001=" GCOOKIE "; c=d\r\n\r\n");
    CHECK(gv(&k, h) == WEBGUARD_FORWARD, "cookie among others, names in any case");
    CHECK(gv(&k, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY, "no cookie");
    CHECK(gv(&k, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nCookie: lordos-inspect-40001=" GCOOKIE "x\r\n\r\n") == WEBGUARD_DENY, "cookie: longer");
    CHECK(gv(&k, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nCookie: lordos-inspect-40001=bbcdefghijklmnopqrstuvwxyz0123456789-_ABCDE\r\n\r\n") == WEBGUARD_DENY, "cookie: other value");
    CHECK(gv(&k, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nCookie: lordos-inspect-40002=" GCOOKIE "\r\n\r\n") == WEBGUARD_DENY, "cookie: another window's name");
    CHECK(gv(&k, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nCookie: xlordos-inspect-40001=" GCOOKIE "\r\n\r\n") == WEBGUARD_DENY, "cookie: name with a prefix");
    /* Host */
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40002\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "host: other port");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "host: no port");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: rebind.example:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "host: DNS rebinding");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:400011\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "host: a longer port");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "host: missing");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nHost: evil.example:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "host: twice");
    snprintf(h, sizeof h, "GET http://127.0.0.1:40001/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "absolute-form target");
    /* Origin */
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: http://127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_FORWARD, "origin: its own");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: http://evil.example\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "origin: another site");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: null\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "origin: null");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: http://127.0.0.1:8080\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "origin: another port of this computer");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: https://127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "origin: https");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nOrigin: http://127.0.0.1:40001\r\nOrigin: http://evil.example\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "origin: twice");
    /* Sec-Fetch-Site: a page on another port of this computer is the same site for the cookie */
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nSec-Fetch-Site: same-origin\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_FORWARD, "fetch site: same-origin");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nSec-Fetch-Site: none\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_FORWARD, "fetch site: none (typed, or opened by another program)");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nSec-Fetch-Site: same-site\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "fetch site: same-site (a frame or no-cors request from another port)");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nSec-Fetch-Site: cross-site\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "fetch site: cross-site");
    CHECK(gv(&k, "GET /" GSECRET "/ HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nSec-Fetch-Site: cross-site\r\n\r\n") == WEBGUARD_DENY, "open: cross-site");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nSec-Fetch-Site: none\r\nSec-Fetch-Site: same-site\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "fetch site: twice");
    /* the WebSocket */
    snprintf(h, sizeof h, "GET /socket/1/1/WebPage HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nOrigin: http://127.0.0.1:40001\r\n"
             "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_UPGRADE, "websocket");
    snprintf(h, sizeof h, "GET /socket/1/1/WebPage HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nConnection: keep-alive, Upgrade\r\nUpgrade: WebSocket\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_UPGRADE, "websocket: Connection list, any case");
    CHECK(gv(&k, "GET /socket/1/1/WebPage HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nOrigin: http://127.0.0.1:40001\r\n\r\n") == WEBGUARD_DENY,
          "websocket: no cookie");
    snprintf(h, sizeof h, "GET /socket/1/1/WebPage HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nOrigin: http://attacker.example\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "websocket: another site's");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nConnection: Upgrade\r\nUpgrade: h2c\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "upgrade: not a websocket");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nUpgrade: websocket\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "upgrade without Connection: upgrade");
    /* malformed */
    snprintf(h, sizeof h, "POST / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "POST");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nContent-Length: 5\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a body");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nTransfer-Encoding: chunked\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "chunked");
    snprintf(h, sizeof h, "GET / HTTP/1.0\r\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "HTTP/1.0");
    snprintf(h, sizeof h, "GET / HTTP/1.1\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a bare LF");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n folded\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a folded line");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost : 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a space before the colon");
    snprintf(h, sizeof h, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nNoColon\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a line without a colon");
    snprintf(h, sizeof h, "GET /a\x01 HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a control byte");
    snprintf(h, sizeof h, "GET /a b HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n%s\r\n", ck);
    CHECK(gv(&k, h) == WEBGUARD_DENY, "a space in the target");
    char nul[] = "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\0\r\n\r\n";
    CHECK(webguard_check(nul, sizeof nul - 1, &k) == WEBGUARD_DENY, "a NUL byte");
    CHECK(gv(&k, "GET / HTTP/1.1\r\nHost: 127.0.0.1:40001\r\n") == WEBGUARD_DENY, "not complete");
    CHECK(gv(&k, "\r\n\r\n") == WEBGUARD_DENY && gv(&k, "") == WEBGUARD_DENY && webguard_check(NULL, 0, &k) == WEBGUARD_DENY, "empty");
    CHECK(gv(&k, "GET / HTTP/1.1\r\n\r\n") == WEBGUARD_DENY, "no headers");

    /* the forwarded head: one request per connection */
    const char *in = "GET /x HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nConnection: keep-alive\r\nKeep-Alive: 300\r\nAccept: */*\r\nUpgrade: x\r\n\r\n";
    char out[512];
    size_t n = webguard_rewrite(in, strlen(in), out, sizeof out);
    out[n] = 0;
    CHECK(n && !strcmp(out, "GET /x HTTP/1.1\r\nHost: 127.0.0.1:40001\r\nAccept: */*\r\nConnection: close\r\n\r\n"), "rewrite: %s", out);
    CHECK(webguard_rewrite(in, strlen(in), out, 30) == 0, "rewrite: too small");

    /* the replies and the address */
    n = webguard_open_reply(&k, out, sizeof out);
    out[n] = 0;
    CHECK(n && strstr(out, "HTTP/1.1 302 ") == out && strstr(out, "\r\nLocation: /\r\n")
          && strstr(out, "\r\nSet-Cookie: lordos-inspect-40001=" GCOOKIE "; HttpOnly; SameSite=Strict; Path=/\r\n") && strstr(out, "\r\n\r\n") == out + n - 4,
          "open reply: %s", out);
    CHECK(!strstr(out, GSECRET), "open reply: no secret");
    n = webguard_deny_reply(out, sizeof out);
    out[n] = 0;
    CHECK(n && strstr(out, "HTTP/1.1 403 ") == out, "deny reply");
    CHECK(!webguard_open_url(&k, out, sizeof out) && !strcmp(out, "http://127.0.0.1:40001/" GSECRET "/"), "open url: %s", out);
    CHECK(webguard_open_url(&used, out, sizeof out) == -1 && !out[0], "open url: no secret");
    CHECK(webguard_open_url(&k, out, 20) == -1 && !out[0], "open url: too small");

    /* did WebKit switch protocols? */
    CHECK(webguard_switched("HTTP/1.1 101 Switching Protocols\r\n", 34) == 1, "101");
    CHECK(webguard_switched("HTTP/1.1 10", 11) == -1, "101: too few bytes yet");
    CHECK(webguard_switched("HTTP/1.1 404 Not Found\r\n", 24) == 0 && webguard_switched("HTTP/1.1 1010", 13) == 0 && webguard_switched("X", 1) == 0, "not 101");
}

/* a shared-memory frame from the (untrusted) web process: hostile sides and strides never size or overrun a copy */
static void test_frame(void) {
    CHECK(webframe_shm_ok(1920, 1080, 1920 * 4, SIZE_MAX), "frame: plain");
    CHECK(webframe_shm_ok(1920, 1080, 1920 * 4 + 64, (size_t)(1920 * 4 + 64) * 1080), "frame: padded, exact size");
    CHECK(!webframe_shm_ok(1920, 1080, 1920 * 4, (size_t)1920 * 4 * 1080 - 1), "frame: one byte short");
    CHECK(!webframe_shm_ok(0, 10, 0, SIZE_MAX) && !webframe_shm_ok(10, 0, 40, SIZE_MAX) && !webframe_shm_ok(-4, 10, 40, SIZE_MAX), "frame: empty or negative");
    CHECK(!webframe_shm_ok(10, 10, 39, SIZE_MAX) && !webframe_shm_ok(10, 10, -40, SIZE_MAX), "frame: stride under the width");
    /* the report's case: w just above 2^30, so an int w * 4 wraps to 4096 */
    CHECK(!webframe_shm_ok(0x40000400, 1, 0x40000400, SIZE_MAX), "frame: wrapping width");
    CHECK(!webframe_shm_ok(INT_MAX, 1, INT_MAX, SIZE_MAX) && !webframe_shm_ok(1, INT_MAX, 4, SIZE_MAX), "frame: huge sides");
    CHECK(!webframe_shm_ok(WEBFRAME_MAX_SIDE + 1, 1, (WEBFRAME_MAX_SIDE + 1) * 4, SIZE_MAX), "frame: over the cap");
    CHECK(webframe_shm_ok(WEBFRAME_MAX_SIDE, WEBFRAME_MAX_SIDE, WEBFRAME_MAX_SIDE * 4, SIZE_MAX), "frame: at the cap");

    /* the copy: a guard byte after the destination must never change, whatever the source claims */
    enum { DW = 8, DH = 4, DS = DW * 4, GUARD = 64 };
    static unsigned char dst[DS * DH + GUARD], src[4096];
    memset(src, 0xAB, sizeof src);
    int hostile[][3] = { { DW, DH, DS }, { 0x40000400, 1, 0x40000400 }, { DW * 100, DH, DS }, { DW, DH * 100, DS },
                         { DW * 2, DH, DS * 2 }, { 1, DH, 4 }, { INT_MAX, INT_MAX, INT_MAX } };
    for (size_t i = 0; i < sizeof hostile / sizeof hostile[0]; i++) {
        memset(dst, 0, sizeof dst);
        /* the source buffer is only 4096 bytes: clamp its stride the way a checked source would be (stride * rows) */
        int sw = hostile[i][0], sh = hostile[i][1], ss = hostile[i][2];
        int rows = webframe_copy(dst, (size_t)DS * DH, DW, DH, DS, src, sw, sh, ss > 512 ? 512 : ss);
        int ok = rows >= 0 && rows <= DH;
        for (int g = 0; g < GUARD; g++) ok &= dst[DS * DH + g] == 0;
        CHECK(ok, "frame copy %zu: stays in the destination (rows %d)", i, rows);
    }
    memset(dst, 0, sizeof dst);
    CHECK(webframe_copy(dst, (size_t)DS * DH, DW, DH, DS, src, DW, DH, DS) == DH && dst[DS * DH - 1] == 0xAB, "frame copy: whole frame");
    memset(dst, 0, sizeof dst);
    CHECK(webframe_copy(dst, (size_t)DS * DH, DW, DH, DS, src, 2, 2, 8) == 2 && dst[7] == 0xAB && dst[8] == 0 && dst[DS * 2] == 0, "frame copy: smaller source");
    /* a destination smaller than its own numbers say: the size wins */
    memset(dst, 0, sizeof dst);
    CHECK(webframe_copy(dst, DS, DW, DH, DS, src, DW, DH, DS) == 1 && dst[DS] == 0, "frame copy: size caps the rows");
    CHECK(webframe_copy(dst, 0, DW, DH, DS, src, DW, DH, DS) == 0 && webframe_copy(dst, DS, DW, DH, 0, src, DW, DH, DS) == 0, "frame copy: nonsense");
}

/* Search the web, the menu's few words of the page, a link to a highlight (websearch.h) */
static void test_search(void) {
    char u[WEBSEARCH_URL_MAX];
    CHECK(!websearch_url(WEBSEARCH_GOOGLE, "hola mundo", u, sizeof u) && !strcmp(u, "https://www.google.com/search?q=hola%20mundo"), "google: %s", u);
    CHECK(!websearch_url(WEBSEARCH_DUCKDUCKGO, "a&b=c#d?e/f+g", u, sizeof u) && !strcmp(u, "https://duckduckgo.com/?q=a%26b%3Dc%23d%3Fe%2Ff%2Bg"), "every reserved character encoded: %s", u);
    CHECK(!websearch_url(WEBSEARCH_BING, "  cañón\n\t日本 ", u, sizeof u) && !strcmp(u, "https://www.bing.com/search?q=ca%C3%B1%C3%B3n%20%E6%97%A5%E6%9C%AC"), "UTF-8, whitespace made one space and trimmed: %s", u);
    CHECK(!websearch_url(WEBSEARCH_STARTPAGE, "x\xE2\x80\xAEy\x01z", u, sizeof u) && !strcmp(u, "https://www.startpage.com/do/search?q=xyz"), "bidi override and control left out: %s", u);
    CHECK(!websearch_url(WEBSEARCH_GOOGLE, "a\xC3(b", u, sizeof u) && !strcmp(u, "https://www.google.com/search?q=a%28b"), "invalid UTF-8 left out: %s", u);
    CHECK(websearch_url(WEBSEARCH_GOOGLE, " \n\xE2\x80\x8F ", u, sizeof u) < 0 && websearch_url(WEBSEARCH_GOOGLE, NULL, u, sizeof u) < 0, "nothing to search");
    CHECK(websearch_url(WEBSEARCH_N, "x", u, sizeof u) < 0 && websearch_url(-1, "x", u, sizeof u) < 0, "an engine off the list");
    char big[3000];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = 0;
    big[WEBSEARCH_QUERY_MAX - 1] = (char)0xC3;      /* a two-byte character across the limit: left out whole */
    big[WEBSEARCH_QUERY_MAX] = (char)0xB1;
    CHECK(!websearch_url(WEBSEARCH_GOOGLE, big, u, sizeof u) && strlen(u) == strlen("https://www.google.com/search?q=") + WEBSEARCH_QUERY_MAX - 1, "cut at %d bytes on a character: %zu", WEBSEARCH_QUERY_MAX, strlen(u));
    CHECK(websearch_url(WEBSEARCH_GOOGLE, "hola", u, 20) < 0, "a small buffer");

    char sn[WEBSEARCH_SNIPPET_MAX];
    CHECK(websearch_snippet("hola", WEBSEARCH_SNIPPET_CHARS, sn, sizeof sn) == 4 && !strcmp(sn, "hola"), "short: as it is");
    websearch_snippet("Lorem ipsum dolor sit amet, consectetur adipiscing", WEBSEARCH_SNIPPET_CHARS, sn, sizeof sn);
    CHECK(!strcmp(sn, "Lorem ipsum dolor sit amet, co\xE2\x80\xA6"), "30 characters and an ellipsis: %s", sn);
    websearch_snippet("abcdefghijklmnopqrstuvwxyzABC  DEF", WEBSEARCH_SNIPPET_CHARS, sn, sizeof sn);
    CHECK(!strcmp(sn, "abcdefghijklmnopqrstuvwxyzABC\xE2\x80\xA6"), "no space before the ellipsis: %s", sn);
    websearch_snippet("\xE2\x80\xAE" "evil\xE2\x81\xA6" "x\r\n\x1b[31m\xC2\x85y\xEF\xBB\xBF", WEBSEARCH_SNIPPET_CHARS, sn, sizeof sn);
    CHECK(!strcmp(sn, "evilx [31m y"), "RLO, isolates, ESC, NEL and BOM gone: '%s'", sn);
    websearch_snippet("ñandú日本語😀", 4, sn, sizeof sn);
    CHECK(!strcmp(sn, "ñand\xE2\x80\xA6"), "characters, not bytes: %s", sn);
    CHECK(websearch_snippet("\x01\x02 ", 30, sn, sizeof sn) == 0 && !sn[0], "nothing left");

    char hl[256];
    CHECK(!websearch_highlight("https://ex.ample/a/b?x=1#old", "hello, world-wide", hl, sizeof hl) && !strcmp(hl, "https://ex.ample/a/b?x=1#:~:text=hello%2C%20world%2Dwide"),
          "a short text whole, its fragment replaced, comma and dash encoded: %s", hl);
    CHECK(!websearch_highlight("https://ex.ample/", "one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen", hl, sizeof hl)
          && !strcmp(hl, "https://ex.ample/#:~:text=one%20two%20three%20four,thirteen%20fourteen%20fifteen%20sixteen"), "a long text: its first and last words: %s", hl);
    CHECK(websearch_highlight("file:///etc/passwd", "x", hl, sizeof hl) < 0 && websearch_highlight("javascript:alert(1)", "x", hl, sizeof hl) < 0, "only an http(s) page");
    CHECK(websearch_highlight("https://ex.ample/", " \n", hl, sizeof hl) < 0, "nothing selected");
    CHECK(websearch_highlight("https://ex.ample/", "x", hl, 10) < 0, "a small buffer");

    char f[64];
    for (int e = 0; e < WEBSEARCH_N; e++) {
        size_t len = websearch_write(e, f, sizeof f);
        CHECK(len && websearch_parse(f, len) == e && websearch_engine(websearch_engine_name(e)) == e, "engine %d round trip", e);
    }
    CHECK(websearch_parse("{\"engine\":\"https://evil.example/?q=\"}", 36) == WEBSEARCH_GOOGLE && websearch_parse("garbage", 7) == WEBSEARCH_GOOGLE && websearch_parse(NULL, 0) == WEBSEARCH_GOOGLE,
          "anything else is Google");
    CHECK(!websearch_write(WEBSEARCH_N, f, sizeof f) && !websearch_write(0, f, 4), "nothing written off the list or too small");
}

/* where Save Image As… may write (webdl_target_ok) */
static void test_save_target(void) {
    CHECK(webdl_target_ok("/home/ana", "/home/ana/Pictures/cat.png"), "a picture in the home folder");
    CHECK(webdl_target_ok("/home/ana/", "/home/ana/cat.png"), "home with a slash");
    CHECK(!webdl_target_ok("/home/ana", "/home/ana"), "not home itself");
    CHECK(!webdl_target_ok("/home/ana", "/home/anabel/cat.png") && !webdl_target_ok("/home/ana", "/etc/cat.png"), "not outside");
    CHECK(!webdl_target_ok("/home/ana", "/home/ana/.config/autostart/x.png"), "not a hidden folder");
    CHECK(!webdl_target_ok("/home/ana", "/home/ana/a/../.bashrc") && !webdl_target_ok("/home/ana", "/home/ana/./x"), "no . or ..");
    CHECK(!webdl_target_ok("/home/ana", "/home/ana/Desktop/run.desktop") && !webdl_target_ok("/home/ana", "/home/ana/x.DESKTOP"), "not a launcher");
    CHECK(!webdl_target_ok("/home/ana", "/home/ana/a\nb.png") && !webdl_target_ok("/home/ana", "/home/ana/dir/"), "no control character, not a folder");
    CHECK(!webdl_target_ok("/home/ana", "relative.png") && !webdl_target_ok(NULL, "/x") && !webdl_target_ok("/home/ana", NULL), "nothing else");
}

/* which spelling dictionaries (spellang.h) */
static void test_spellang(void) {
    const char *inst[] = { "en_GB", "en_US", "es_AR", "es_ES", "es_MX", "pt_BR", "pt_PT" };
    char out[SPELLANG_MAX][SPELLANG_TAG_MAX];
    int n = spellang_choose("es_AR.UTF-8", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 2 && !strcmp(out[0], "es_AR") && !strcmp(out[1], "en_US"), "es_AR and English (US)");
    n = spellang_choose("es_CL.UTF-8", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 2 && !strcmp(out[0], "es_ES"), "a region not installed: the usual one (%s)", out[0]);
    n = spellang_choose("pt", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 2 && !strcmp(out[0], "pt_BR"), "pt: Brazil's (%s)", out[0]);
    n = spellang_choose("en_GB.UTF-8", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 1 && !strcmp(out[0], "en_GB"), "English once (%d)", n);
    n = spellang_choose("de_DE.UTF-8", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 1 && !strcmp(out[0], "en_US"), "no German dictionary: English only");
    const char *one[] = { "es_MX" };
    n = spellang_choose("es_ES.UTF-8", one, 1, out, SPELLANG_MAX);
    CHECK(n == 1 && !strcmp(out[0], "es_MX"), "any installed region of the language");
    n = spellang_choose("fil_PH.UTF-8", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 1 && !strcmp(out[0], "en_US"), "fil is not fi");
    n = spellang_choose(NULL, inst, 7, out, SPELLANG_MAX);
    CHECK(n == 1 && !strcmp(out[0], "en_US"), "no locale: English");
    n = spellang_choose("C", inst, 7, out, SPELLANG_MAX);
    CHECK(n == 1 && !strcmp(out[0], "en_US"), "C: English");
    CHECK(spellang_choose("es_ES", NULL, 0, out, SPELLANG_MAX) == 0, "nothing installed");
    CHECK(spellang_choose("es_ES", inst, 7, out, 1) == 1, "max");
    char dir[] = "/tmp/spellang-test-XXXXXX";
    if (mkdtemp(dir)) {
        const char *files[] = { "es_AR.dic", "es_AR.aff", "en_US.dic", "en_US.aff", "pt_BR.dic", "hyph_es.dic.txt", ".x.dic", ".x.aff" };
        char p[256];
        for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) { snprintf(p, sizeof p, "%s/%s", dir, files[i]); FILE *fp = fopen(p, "w"); if (fp) fclose(fp); }
        char tags[8][SPELLANG_TAG_MAX];
        n = spellang_installed(dir, tags, 8);
        CHECK(n == 2 && !strcmp(tags[0], "en_US") && !strcmp(tags[1], "es_AR"), "installed: a .dic with its .aff, sorted (%d)", n);
        for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) { snprintf(p, sizeof p, "%s/%s", dir, files[i]); unlink(p); }
        rmdir(dir);
    }
    CHECK(spellang_installed("/nonexistent-dir", NULL, 0) == 0, "no folder");
}

/* the notify: log line (webpage_notify_line): no text of the notification, and nothing computed from the tag, only its
 * place in this run's order (security scan 0.8.9.6.2, F6: a keyed hash could be inverted from a few known pairs) */
static void test_notify_line(void) {
    char out[128];
    static WebTagIds ids;
    memset(&ids, 0, sizeof ids);
    int a = webpage_tag_id(&ids, "5491100000000@c.us"), b = webpage_tag_id(&ids, "5491100000001@c.us"), a2 = webpage_tag_id(&ids, "5491100000000@c.us");
    CHECK(a == 1 && b == 2 && a2 == 1, "tags numbered in the order they came: %d %d %d", a, b, a2);
    CHECK(webpage_notify_line(a, -1, -1, 0, out, sizeof out) > 0 && !strcmp(out, "page tag 1 silent unknown renotify unknown shown"), "line: %s", out);
    CHECK(!strstr(out, "549") && !strstr(out, "c.us"), "the tag itself never: %s", out);
    CHECK(webpage_notify_line(b, 0, 0, 1, out, sizeof out) && !strcmp(out, "page tag 2 silent no renotify no replaced"), "second tag: %s", out);
    /* the same tags in another order give other numbers: the number says nothing about the tag */
    static WebTagIds ids2;
    memset(&ids2, 0, sizeof ids2);
    CHECK(webpage_tag_id(&ids2, "5491100000001@c.us") == 1 && webpage_tag_id(&ids2, "5491100000000@c.us") == 2, "another run: another order");
    CHECK(webpage_tag_id(&ids, "") == -1 && webpage_tag_id(&ids, NULL) == -1 && webpage_tag_id(NULL, "x") == -1, "no tag: -1");
    for (int i = 0; ids.n < WEBPAGE_TAG_IDS; i++) { char t[32]; snprintf(t, sizeof t, "chat-%d", i); webpage_tag_id(&ids, t); }
    CHECK(webpage_tag_id(&ids, "one more") == 0 && webpage_tag_id(&ids, "5491100000000@c.us") == 1, "a full table: other (0), known tags keep their number");
    CHECK(webpage_notify_line(0, 1, 1, 0, out, sizeof out) && !strcmp(out, "page tag other silent yes renotify yes shown"), "full: %s", out);
    CHECK(webpage_notify_line(-1, 1, 0, 1, out, sizeof out) && !strcmp(out, "page tag none silent yes renotify no replaced"), "no tag: %s", out);
    CHECK(webpage_tag_key("chat-1") == webpage_tag_key("chat-1") && webpage_tag_key("chat-1") != webpage_tag_key("chat-2"), "the in-memory key tells tags apart");
    CHECK(!webpage_notify_line(1, 0, 0, 0, out, 20) && !out[0], "too small: nothing");
    CHECK(!webpage_notify_line(1, 0, 0, 0, NULL, 0), "no buffer");
}

/* ✨ AI on a page's selection (docs/AI.md "Writing"): what lord-web and lord-server let reach the shell */
static void test_ai_clean(void) {
    static char out[WEBAI_MAX + 1];
    CHECK(!webai_clean("Hello\nworld\tok", out) && !strcmp(out, "Hello\nworld\tok"), "line breaks and tabs kept");
    CHECK(!webai_clean("a\x1b[2Jb\x07" "c\x7f", out) && !strcmp(out, "a[2Jbc"), "C0 controls and DEL out: %s", out);
    CHECK(!webai_clean("x\xe2\x80\xaey\xe2\x81\xa6z\xe2\x80\x8e", out) && !strcmp(out, "xyz"), "bidi controls out");
    CHECK(!webai_clean("x\xc2\x85y", out) && !strcmp(out, "xy"), "C1 out");
    CHECK(!webai_clean("cañón 😀", out) && !strcmp(out, "cañón 😀"), "UTF-8 kept");
    CHECK(webai_clean("", out) && webai_clean("\x1b\x07", out) && webai_clean(NULL, out), "nothing left: refused");
    CHECK(webai_clean("caf\xe9", out) && webai_clean("\xc0\xaf", out) && webai_clean("\xed\xa0\x80", out) && webai_clean("ab\xe2\x80", out), "bad UTF-8 refused");
    static char big[WEBAI_CHARS + 2];
    memset(big, 'a', WEBAI_CHARS);
    big[WEBAI_CHARS] = 0;
    CHECK(!webai_clean(big, out), "16,384 characters taken");
    big[WEBAI_CHARS] = 'a';
    big[WEBAI_CHARS + 1] = 0;
    CHECK(webai_clean(big, out), "16,385 refused");
    unsigned seed = 3;
    for (int it = 0; it < 50000; it++) {
        char r[64];
        int n = 1 + (int)(seed % 63);
        for (int k = 0; k < n; k++) { seed = seed * 1103515245u + 12345u; r[k] = (char)(seed >> 16); if (!r[k]) r[k] = 'x'; }
        r[n] = 0;
        if (!webai_clean(r, out)) for (const unsigned char *p = (const unsigned char *)out; *p; p++) CHECK(*p >= 0x20 || *p == '\n' || *p == '\t', "no control left");
    }
}

int main(void) {
    test_ai_clean();
    test_frame();
    test_guard();
    test_offline();
    test_scheme();
    test_edit();
    test_search();
    test_save_target();
    test_spellang();
    test_axis();
    test_badge();
    test_visibility();
    test_scope_limits();
    test_user_agent();
    test_sound();
    test_notify_line();
    test_drop();
    test_clip();
    test_registry_options();
    test_url();
    test_perm_context();
    test_probe_hops();
    test_args();
    test_inspect();
    test_manifest();
    test_downloads();
    test_lang_id();
    printf("webapp-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
