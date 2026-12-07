/* webreg_test.c — web apps without WebKit (docs/WEBAPPS.md): the registry's rules (ids, names, URLs and their
 * origin, unknown keys, permissions, profiles, the file's size), writing and reading back, profile ids, the probe's
 * answers made safe, the icon check; and lord-server's side (src/web/webmgr.c) in a throwaway home against a
 * stand-in lord-web (a shell script): the probe protocol on fd 3, installing from a probe and from the catalog,
 * profiles, permissions, uninstalling with the data, and starting it (argv, environment, one process per app and
 * profile, whose process it is); and LordOS's own catalog (assets/webapps/catalog.json): every entry installs, with
 * its icon.
 *
 *   make -C server build/webreg-test        (also in `make test`) */
#include "../src/web/webreg.h"
#include "../src/web/webinspect.h"
#include "../src/web/webmgr.h"
#include "../src/web/webscheme.h"
#include "../src/sec/json.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char SAMPLE[] =
    "{\n"
    "  \"schema\": 1,\n"
    "  \"id\": \"chat\",\n"
    "  \"name\": \"Chat\",\n"
    "  \"startUrl\": \"https://web.chat.example/\",\n"
    "  \"scope\": \"https://web.chat.example/\",\n"
    "  \"origin\": \"https://web.chat.example\",\n"
    "  \"icon\": \"icons/chat.png\",\n"
    "  \"themeColor\": \"#25d366\",\n"
    "  \"source\": \"catalog\",\n"
    "  \"background\": true,\n"
    "  \"profiles\": [ { \"id\": \"personal\", \"name\": \"Personal\" }, { \"id\": \"work\", \"name\": \"Work\" } ],\n"
    "  \"permissions\": { \"notifications\": \"ask\", \"camera\": \"ask\", \"microphone\": \"ask\", \"screen\": \"ask\", \"location\": \"deny\" }\n"
    "}\n";

/* SAMPLE with `from` replaced by `to` (once), then parsed */
static int parses_with(const char *from, const char *to) {
    char buf[8192];
    const char *at = strstr(SAMPLE, from);
    if (!at) { printf("FAIL: %s not in the sample\n", from); fails++; return -1; }
    snprintf(buf, sizeof buf, "%.*s%s%s", (int)(at - SAMPLE), SAMPLE, to, at + strlen(from));
    WebApp a;
    return webreg_parse(buf, strlen(buf), &a, NULL, 0);
}

static int origin_is(const char *url, const char *want) {
    char o[WEBREG_URL_MAX + 1];
    if (webreg_url_origin(url, o, sizeof o)) return want == NULL;
    return want && !strcmp(o, want);
}

static void test_rules(void) {
    CHECK(webreg_id_ok("chat") && webreg_id_ok("0chat") && webreg_id_ok("a-b-c"), "ids");
    CHECK(!webreg_id_ok("") && !webreg_id_ok("-a") && !webreg_id_ok("Chat") && !webreg_id_ok("a_b") && !webreg_id_ok("a.b") && !webreg_id_ok("../x"), "bad ids");
    CHECK(webreg_id_ok("a234567890123456789012345678901234567890") && !webreg_id_ok("a2345678901234567890123456789012345678901"), "40 characters at most");

    CHECK(webreg_name_ok("Chat") && webreg_name_ok("Mi trabajo") && webreg_name_ok("Caf\xc3\xa9") && webreg_name_ok("\xe6\x97\xa5\xe6\x9c\xac"), "names");
    CHECK(!webreg_name_ok("") && !webreg_name_ok(" Chat") && !webreg_name_ok("Chat ") && !webreg_name_ok("Ch\tat"), "empty, padded or a control character");
    CHECK(!webreg_name_ok("Chat\xe2\x80\xae" "gpj.exe"), "a bidi override");
    CHECK(!webreg_name_ok("Ch\xe2\x80\x8b" "at"), "a zero-width space");
    CHECK(!webreg_name_ok("\xc0\xaf") && !webreg_name_ok("\xed\xa0\x80") && !webreg_name_ok("ab\xc3"), "overlong, surrogate and cut UTF-8");
    CHECK(!webreg_name_ok("12345678901234567890123456789012345678901234567890123456789012345"), "65 bytes");

    CHECK(origin_is("https://web.chat.example/", "https://web.chat.example"), "an origin");
    CHECK(origin_is("https://a.example:8443/x?y#z", "https://a.example:8443"), "with its port");
    CHECK(origin_is("https://a.example:443/", "https://a.example"), "the default port is not part of it");
    CHECK(origin_is("https://a.example", "https://a.example") && origin_is("https://a.example?q", "https://a.example"), "no path");
    CHECK(origin_is("http://localhost:3000/", "http://localhost:3000") && origin_is("http://127.0.0.1/", "http://127.0.0.1") &&
          origin_is("http://[::1]:8080/", "http://[::1]:8080"), "http: on this computer");
    CHECK(origin_is("http://a.example/", NULL) && origin_is("http://localhost.a.example/", NULL), "http: anywhere else");
    CHECK(origin_is("https://user@a.example/", NULL) && origin_is("https://u:p@a.example/", NULL), "a user or password");
    CHECK(origin_is("ftp://a.example/", NULL) && origin_is("javascript:alert(1)", NULL) && origin_is("file:///etc/passwd", NULL), "other schemes");
    CHECK(origin_is("https://A.example/", NULL) && origin_is("https://a.example/a b", NULL) && origin_is("https://a.ex\xc3\xa1mple/", NULL), "capitals, spaces, not punycode");
    CHECK(origin_is("https:///x", NULL) && origin_is("https://a..b/", NULL) && origin_is("https://-a.b/", NULL) && origin_is("https://a.b:0/", NULL) &&
          origin_is("https://a.b:99999/", NULL) && origin_is("https://a.b:/", NULL) && origin_is("https://a\\b/", NULL), "broken hosts and ports");

    CHECK(webreg_urls_ok("https://a.example/app/start", "https://a.example/app/", "https://a.example"), "scope over start");
    CHECK(!webreg_urls_ok("https://a.example/other", "https://a.example/app/", "https://a.example"), "start outside its scope");
    CHECK(!webreg_urls_ok("https://a.example/", "https://a.example/", "https://b.example"), "another origin");
    CHECK(!webreg_urls_ok("https://a.example.evil/", "https://a.example", "https://a.example"), "a scope with no path is no prefix");
    CHECK(!webreg_urls_ok("https://a.example:443/", "https://a.example:443/", "https://a.example"), "a scope with the default port written");
    char sc[WEBREG_URL_MAX + 1];
    CHECK(!webreg_default_scope("https://a.example/x/y?q=/z", sc, sizeof sc) && !strcmp(sc, "https://a.example/x/"), "default scope: %s", sc);
    CHECK(!webreg_default_scope("https://a.example", sc, sizeof sc) && !strcmp(sc, "https://a.example/"), "default scope of an origin: %s", sc);

    char bn[160];
    CHECK(!webreg_bus_name("my-chat", "work-2", bn, sizeof bn) && !strcmp(bn, "org.lordos.WebApp.app_my_chat.profile_work_2"), "the Show bus name: %s", bn);
    CHECK(!webreg_bus_name("0chat", "p", bn, sizeof bn) && !strcmp(bn, "org.lordos.WebApp.app_0chat.profile_p"), "an id that starts with a digit: %s", bn);
    CHECK(webreg_bus_name("a.b", "p", bn, sizeof bn) && webreg_bus_name("a", "P", bn, sizeof bn) && webreg_bus_name("a", "p", bn, 10), "bad ids, a short buffer");
    CHECK(webreg_perm_kind("camera") == WEBREG_PERM_CAMERA && webreg_perm_kind("contacts") < 0, "permission kinds");
    CHECK(webreg_perm_value("ask") == WEBREG_ASK && webreg_perm_value("once") < 0 && webreg_perm_value("Allow") < 0, "permission values");
}

static void test_file(void) {
    WebApp a;
    char why[96] = "";
    CHECK(!webreg_parse(SAMPLE, strlen(SAMPLE), &a, why, sizeof why), "the sample: %s", why);
    CHECK(!strcmp(a.id, "chat") && a.nprofiles == 2 && !strcmp(a.profiles[1].id, "work") && a.background && a.source == WEBREG_SRC_CATALOG &&
          a.perms[WEBREG_PERM_LOCATION] == WEBREG_DENY && a.perms[WEBREG_PERM_CAMERA] == WEBREG_ASK, "its fields");
    char out[WEBREG_FILE_MAX + 1];
    size_t n = webreg_write(&a, out, sizeof out);
    CHECK(n > 0 && !strcmp(out, SAMPLE), "written back the same:\n%s", out);
    WebApp b;
    CHECK(!webreg_parse(out, n, &b, NULL, 0) && !memcmp(&a, &b, sizeof a), "and read again");

    CHECK(parses_with("\"background\": true,", "\"background\": true, \"exec\": \"/bin/sh\",") < 0, "an unknown key");
    CHECK(parses_with("\"schema\": 1", "\"schema\": 2") < 0, "another schema");
    CHECK(parses_with("  \"origin\": \"https://web.chat.example\",\n", "") < 0, "a missing key");
    CHECK(parses_with("\"origin\": \"https://web.chat.example\"", "\"origin\": \"https://evil.example\"") < 0, "an origin that is not the URLs'");
    CHECK(parses_with("\"scope\": \"https://web.chat.example/\"", "\"scope\": \"https://web.chat.example/inbox/\"") < 0, "start outside the scope");
    CHECK(parses_with("\"startUrl\": \"https://web.chat.example/\"", "\"startUrl\": \"http://web.chat.example/\"") < 0, "http:");
    CHECK(parses_with("\"location\": \"deny\"", "\"location\": \"maybe\"") < 0, "a permission value");
    CHECK(parses_with("\"location\": \"deny\"", "\"location\": \"deny\", \"contacts\": \"allow\"") < 0, "an unknown permission");
    CHECK(parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"personal\", \"name\": \"Work\" }") < 0, "a profile id twice");
    CHECK(parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"dir\": \"/\" }") < 0, "a profile's unknown key");
    CHECK(parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"../x\", \"name\": \"Work\" }") < 0, "a profile id with a path");
    CHECK(parses_with("\"icon\": \"icons/chat.png\"", "\"icon\": \"../../.bashrc\"") < 0, "an icon elsewhere");
    CHECK(parses_with("\"icon\": \"icons/chat.png\"", "\"icon\": \"icons/other.png\"") < 0, "another app's icon");
    CHECK(parses_with("\"icon\": \"icons/chat.png\"", "\"icon\": \"icons/chat.svg\"") == 0, "an SVG icon");
    CHECK(parses_with("\"themeColor\": \"#25d366\"", "\"themeColor\": \"red\"") < 0, "a color");
    CHECK(parses_with("\"source\": \"catalog\"", "\"source\": \"store\"") < 0, "a source");
    CHECK(parses_with("\"background\": true", "\"background\": 1") < 0, "background is a boolean");
    /* "tray" and "notifySound": optional, off and auto when missing (the sample has neither) */
    CHECK(!a.tray && a.notify_sound == WEBREG_SOUND_AUTO, "tray off and notifySound auto by default");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"tray\": true,") == 0, "tray true");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"tray\": false,") == 0, "tray false");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"tray\": 1,") < 0, "tray is a boolean");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"tray\": \"yes\",") < 0, "tray is not text");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"tray\": true, \"tray\": true,") < 0, "tray twice");
    /* "discardHidden" (docs/WEBAPPS.md, "Out of sight: memory"): optional, off when missing, a boolean */
    CHECK(!a.discard_hidden, "discardHidden off by default");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"discardHidden\": true,") == 0, "discardHidden true");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"discardHidden\": 1,") < 0, "discardHidden is a boolean");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"discardHidden\": \"yes\",") < 0, "discardHidden is not text");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"notifySound\": \"app\",") == 0 &&
          parses_with("\"background\": true,", "\"background\": true, \"notifySound\": \"system\",") == 0 &&
          parses_with("\"background\": true,", "\"background\": true, \"notifySound\": \"none\",") == 0 &&
          parses_with("\"background\": true,", "\"background\": true, \"notifySound\": \"auto\",") == 0, "notifySound's four values");
    CHECK(parses_with("\"background\": true,", "\"background\": true, \"notifySound\": \"loud\",") < 0 &&
          parses_with("\"background\": true,", "\"background\": true, \"notifySound\": \"App\",") < 0 &&
          parses_with("\"background\": true,", "\"background\": true, \"notifySound\": 1,") < 0, "notifySound: another word or type");
    /* a profile's optional color */
    CHECK(parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"color\": \"orange\" }") == 0, "a profile color");
    CHECK(parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"color\": \"none\" }") == 0, "no color, said");
    CHECK(parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"color\": \"#ff0000\" }") < 0 &&
          parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"color\": \"pink\" }") < 0 &&
          parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"color\": 3 }") < 0 &&
          parses_with("{ \"id\": \"work\", \"name\": \"Work\" }", "{ \"id\": \"work\", \"name\": \"Work\", \"colour\": \"red\" }") < 0, "a bad color or key");
    {
        WebApp t = a;
        CHECK(!strcmp(webreg_profile_default_color(&t), "orange"), "the second profile's color: orange");
        snprintf(t.profiles[1].color, sizeof t.profiles[1].color, "orange");
        CHECK(!strcmp(webreg_profile_default_color(&t), "purple"), "then purple");
        snprintf(t.profiles[0].color, sizeof t.profiles[0].color, "purple");
        CHECK(!strcmp(webreg_profile_default_color(&t), "blue"), "then blue");
        char o3[WEBREG_FILE_MAX + 1];
        size_t n3 = webreg_write(&t, o3, sizeof o3);
        WebApp u;
        CHECK(n3 && strstr(o3, "\"name\": \"Work\", \"color\": \"orange\" }") && !webreg_parse(o3, n3, &u, NULL, 0) && !strcmp(u.profiles[1].color, "orange"),
              "a color written and read back:\n%s", o3);
        snprintf(t.profiles[1].color, sizeof t.profiles[1].color, "pink");
        CHECK(!webreg_write(&t, o3, sizeof o3), "a bad color is never written");
    }
    CHECK(webreg_sound_value("system") == WEBREG_SOUND_SYSTEM && webreg_sound_value("") < 0 && !strcmp(webreg_sound_name(WEBREG_SOUND_NONE), "none") &&
          !webreg_sound_name(WEBREG_SOUND_N), "sound names");
    {
        WebApp t = a;
        t.tray = 1;
        t.notify_sound = WEBREG_SOUND_NONE;
        char o2[WEBREG_FILE_MAX + 1];
        size_t n2 = webreg_write(&t, o2, sizeof o2);
        WebApp u;
        CHECK(n2 > 0 && strstr(o2, "\"tray\": true") && strstr(o2, "\"notifySound\": \"none\"") && !webreg_parse(o2, n2, &u, NULL, 0) && u.tray &&
              u.notify_sound == WEBREG_SOUND_NONE, "tray and notifySound written and read back:\n%s", o2);
        t.notify_sound = 7;
        CHECK(!webreg_write(&t, o2, sizeof o2), "a bad notifySound is never written");
        CHECK(!strstr(out, "tray") && !strstr(out, "notifySound"), "neither is written when off and auto");
        t.notify_sound = WEBREG_SOUND_NONE;
        t.discard_hidden = 1;
        n2 = webreg_write(&t, o2, sizeof o2);
        CHECK(n2 > 0 && strstr(o2, "\"discardHidden\": true") && !webreg_parse(o2, n2, &u, NULL, 0) && u.discard_hidden,
              "discardHidden written and read back:\n%s", o2);
        CHECK(!strstr(out, "discardHidden"), "discardHidden is not written when off");
        t.discard_hidden = 2;
        CHECK(!webreg_write(&t, o2, sizeof o2), "a discardHidden that isn't a boolean is never written");
    }
    CHECK(parses_with("\"name\": \"Chat\"", "\"name\": \"\"") < 0, "an empty name");
    CHECK(parses_with("\"profiles\": [ { \"id\": \"personal\", \"name\": \"Personal\" }, { \"id\": \"work\", \"name\": \"Work\" } ]", "\"profiles\": []") < 0, "no profiles");
    CHECK(parses_with("\"id\": \"chat\"", "\"id\": \"chat\", \"id\": \"chat\"") < 0, "a key twice");
    char many[4096] = "\"profiles\": [";
    for (int i = 0; i < 17; i++) snprintf(many + strlen(many), sizeof many - strlen(many), "%s{ \"id\": \"p%d\", \"name\": \"P%d\" }", i ? ", " : " ", i, i);
    strcat(many, " ]");
    CHECK(parses_with("\"profiles\": [ { \"id\": \"personal\", \"name\": \"Personal\" }, { \"id\": \"work\", \"name\": \"Work\" } ]", many) < 0, "17 profiles");
    char *big = malloc(WEBREG_FILE_MAX + 2);
    memset(big, ' ', WEBREG_FILE_MAX + 1);
    memcpy(big, SAMPLE, strlen(SAMPLE));
    CHECK(webreg_parse(big, WEBREG_FILE_MAX + 1, &a, NULL, 0) < 0, "more than 64 KB");
    free(big);

    /* a struct that breaks a rule is never written */
    webreg_parse(SAMPLE, strlen(SAMPLE), &a, NULL, 0);
    snprintf(a.start_url, sizeof a.start_url, "https://evil.example/");
    CHECK(webreg_write(&a, out, sizeof out) == 0, "a bad struct is not written");
}

static void test_profiles(void) {
    WebApp a;
    webreg_parse(SAMPLE, strlen(SAMPLE), &a, NULL, 0);
    char id[WEBREG_ID_MAX + 1];
    CHECK(!webreg_profile_new_id(&a, "Work", id, sizeof id) && !strcmp(id, "work-2"), "a name taken: %s", id);
    CHECK(!webreg_profile_new_id(&a, "  Mi  Trabajo! ", id, sizeof id) && !strcmp(id, "mi-trabajo"), "spaces and signs: %s", id);
    CHECK(!webreg_profile_new_id(&a, "\xe6\x97\xa5\xe6\x9c\xac", id, sizeof id) && !strcmp(id, "profile"), "no ASCII letters: %s", id);
    CHECK(!webreg_profile_new_id(&a, "A very long profile name that goes on and on and on", id, sizeof id) && webreg_id_ok(id), "long: %s", id);
    a.nprofiles = WEBREG_PROFILES_MAX;
    CHECK(webreg_profile_new_id(&a, "More", id, sizeof id) < 0, "full");
    CHECK(!webreg_slug("Notes Online", id, sizeof id, NULL, NULL) && !strcmp(id, "notes-online"), "an app id: %s", id);
}

static void test_probe(void) {
    WebProbe p;
    const char *l1 = "{\"ok\":true,\"name\":\"Chat\",\"startUrl\":\"https://web.chat.example/\",\"scope\":\"https://web.chat.example/\","
                     "\"origin\":\"https://web.chat.example\",\"themeColor\":\"#25d366\",\"icons\":[{\"src\":\"/i.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"}],\"manifest\":true}";
    CHECK(!webreg_probe_parse(l1, strlen(l1), &p) && p.ok && p.manifest && !strcmp(p.name, "Chat") && !strcmp(p.origin, "https://web.chat.example") &&
          !strcmp(p.theme_color, "#25d366"), "a probe's answer");
    const char *l2 = "{\"ok\":true,\"name\":\"\\u202eChat\\n\\tWeb  \",\"startUrl\":\"https://b.example/app/x\",\"scope\":\"https://evil.example/\",\"origin\":\"https://evil.example\"}";
    CHECK(!webreg_probe_parse(l2, strlen(l2), &p) && !strcmp(p.name, "Chat Web") && !strcmp(p.origin, "https://b.example") && !strcmp(p.scope, "https://b.example/app/"),
          "made safe: '%s' %s %s", p.name, p.origin, p.scope);
    const char *l3 = "{\"ok\":true,\"name\":\"\\u200b\",\"startUrl\":\"https://b.example/\"}";
    CHECK(!webreg_probe_parse(l3, strlen(l3), &p) && !strcmp(p.name, "b.example") && !p.manifest, "no name: the host (%s)", p.name);
    CHECK(webreg_probe_parse("{\"ok\":false}", 12, &p) < 0 && !p.error[0], "not ok");
    const char *codes[] = { "web.probe.request", "web.probe.load", "web.probe.tls", "web.probe.notHttps", "web.probe.page", "web.probe.timeout",
                            "web.probe.iconType", "web.probe.iconTooBig" };
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        char l[96];
        snprintf(l, sizeof l, "{\"ok\":false,\"error\":\"%s\"}", codes[i]);
        CHECK(webreg_probe_parse(l, strlen(l), &p) < 0 && !strcmp(p.error, codes[i]) && webreg_probe_code_ok(codes[i]), "the runtime's code %s", codes[i]);
    }
    CHECK(webreg_probe_parse("{\"ok\":false,\"error\":\"web.probe.other\"}", 39, &p) < 0 && !p.error[0] && !webreg_probe_code_ok("webapps.x"), "an unknown code");
    const char *li = "{\"ok\":true,\"name\":\"C\",\"startUrl\":\"https://c.example/\",\"icons\":[{\"src\":\"https://c.example/a.svg\",\"type\":\"image/svg+xml\"},"
                     "{\"src\":\"https://c.example/48.png\",\"sizes\":\"48x48\",\"type\":\"image/png\"},{\"src\":\"https://cdn.example/512.png\",\"sizes\":\"512x512\",\"type\":\"image/png\"},"
                     "{\"src\":\"https://c.example/1024.png\",\"sizes\":\"1024x1024\",\"type\":\"image/png\"},{\"src\":\"http://c.example/256.png\",\"sizes\":\"256x256\",\"type\":\"image/png\"}]}";
    CHECK(!webreg_probe_parse(li, strlen(li), &p) && !strcmp(p.icon_url[0], "https://cdn.example/512.png"), "the icon: the largest PNG up to 512, https only (%s)", p.icon_url[0]);
    const char *lb = "{\"ok\":true,\"startUrl\":\"https://c.example/\",\"icons\":[{\"src\":\"https://c.example/2048.png\",\"sizes\":\"2048x2048\"},"
                     "{\"src\":\"https://c.example/1024.png\",\"sizes\":\"1024x1024\"},{\"src\":\"https://c.example/f.ico\"}]}";
    CHECK(!webreg_probe_parse(lb, strlen(lb), &p) && !strcmp(p.icon_url[0], "https://c.example/1024.png"), "only big ones: the smallest (%s)", p.icon_url[0]);
    const char *ls = "{\"ok\":true,\"startUrl\":\"https://c.example/\",\"icons\":[{\"src\":\"https://c.example/f.ico\"},{\"src\":\"https://c.example/i.svg\"}]}";
    CHECK(!webreg_probe_parse(ls, strlen(ls), &p) && !strcmp(p.icon_url[0], "https://c.example/i.svg"), "no PNG: the SVG (%s)", p.icon_url[0]);
    const char *lp = "{\"ok\":true,\"startUrl\":\"https://c.example/\",\"icons\":[{\"src\":\"https://127.0.0.1/a.png\",\"sizes\":\"512x512\"},"
                     "{\"src\":\"https://192.168.1.1/b.png\",\"sizes\":\"256x256\"},{\"src\":\"https://c.example/48.png\",\"sizes\":\"48x48\"}]}";
    CHECK(!webreg_probe_parse(lp, strlen(lp), &p) && !strcmp(p.icon_url[0], "https://c.example/48.png"), "a public page's icon is never local (%s)", p.icon_url[0]);
    const char *ll = "{\"ok\":true,\"startUrl\":\"http://localhost:8000/\",\"icons\":[{\"src\":\"https://localhost:8443/a.png\"}]}";
    CHECK(!webreg_probe_parse(ll, strlen(ll), &p) && !strcmp(p.icon_url[0], "https://localhost:8443/a.png"), "a local page's local icon (%s)", p.icon_url[0]);
    const char *ln = "{\"ok\":true,\"startUrl\":\"https://c.example/\",\"icons\":[{\"src\":\"https://c.example/f.ico\"}]}";
    CHECK(!webreg_probe_parse(ln, strlen(ln), &p) && !p.icons, "no usable icon");
    /* WhatsApp's pattern (2026-11-26): its manifest labels WebP files "image/png", its SVG "image/svg" and only
     * "maskable", and the page links a .webp shortcut icon: the WebPs are never tried, the SVG is */
    const char *lw = "{\"ok\":true,\"startUrl\":\"https://web.chat.example/\",\"icons\":["
                     "{\"src\":\"https://static.chat.example/rsrc.php/a/192.webp\",\"sizes\":\"192x192\",\"type\":\"image/png\"},"
                     "{\"src\":\"https://static.chat.example/rsrc.php/b/512.webp?x=1\",\"sizes\":\"512x512\",\"type\":\"image/png\"},"
                     "{\"src\":\"https://static.chat.example/rsrc.php/c/logo.svg\",\"sizes\":\"512x512\",\"type\":\"image/svg\",\"purpose\":\"maskable\"},"
                     "{\"src\":\"https://static.chat.example/rsrc.php/d/fav.webp\",\"sizes\":\"\",\"type\":\"\"}]}";
    CHECK(!webreg_probe_parse(lw, strlen(lw), &p) && p.icons == 1 && !strcmp(p.icon_url[0], "https://static.chat.example/rsrc.php/c/logo.svg"),
          "WebPs labelled PNG skipped, the maskable SVG taken (%d: %s)", p.icons, p.icon_url[0]);
    /* the order --probe-icon tries: PNGs, SVGs, then maskable-only ones; never a monochrome-only one; at most three */
    const char *lr = "{\"ok\":true,\"startUrl\":\"https://c.example/\",\"icons\":["
                     "{\"src\":\"https://c.example/mono.png\",\"sizes\":\"512x512\",\"purpose\":\"monochrome\"},"
                     "{\"src\":\"https://c.example/mask.png\",\"sizes\":\"512x512\",\"type\":\"image/png\",\"purpose\":\"maskable\"},"
                     "{\"src\":\"https://c.example/any.svg\",\"type\":\"image/svg+xml\",\"purpose\":\"any maskable\"},"
                     "{\"src\":\"https://c.example/fav/\",\"sizes\":\"32x32\",\"type\":\"image/png\"},"
                     "{\"src\":\"https://c.example/192.png\",\"sizes\":\"192x192\"},"
                     "{\"src\":\"https://c.example/x.png\",\"type\":\"image/webp\"}]}";
    CHECK(!webreg_probe_parse(lr, strlen(lr), &p) && p.icons == 3 && !strcmp(p.icon_url[0], "https://c.example/192.png") &&
          !strcmp(p.icon_url[1], "https://c.example/fav/") && !strcmp(p.icon_url[2], "https://c.example/any.svg"),
          "ranked: %d %s %s %s", p.icons, p.icon_url[0], p.icon_url[1], p.icon_url[2]);
    const char *l4 = "{\"ok\":true,\"startUrl\":\"http://b.example/\"}";
    CHECK(webreg_probe_parse(l4, strlen(l4), &p) < 0, "an http: page");
    CHECK(webreg_probe_parse("not json", 8, &p) < 0, "not JSON");

    size_t size = 0;
    int svg = -1;
    char code[48];
    const char *h1 = "{\"ok\":true,\"type\":\"image/png\",\"size\":33}";
    CHECK(webreg_icon_header(h1, strlen(h1), &size, &svg, code, sizeof code) == 1 && size == 33 && svg == 0, "an icon header (lord-web --probe-icon)");
    const char *h0 = "{\"ok\":true,\"type\":\"image/svg+xml\",\"size\":90}";
    CHECK(webreg_icon_header(h0, strlen(h0), &size, &svg, code, sizeof code) == 1 && size == 90 && svg == 1, "an SVG header");
    const char *he = "{\"ok\":false,\"error\":\"web.probe.iconTooBig\"}";
    CHECK(webreg_icon_header(he, strlen(he), &size, &svg, code, sizeof code) == 0 && !strcmp(code, "web.probe.iconTooBig"), "the runtime refused: %s", code);
    const char *hx = "{\"ok\":false,\"error\":\"<b>x</b>\"}";
    CHECK(webreg_icon_header(hx, strlen(hx), &size, &svg, code, sizeof code) == 0 && !code[0], "an unknown code is not passed on");
    const char *h2 = "{\"ok\":true,\"type\":\"image/png\",\"size\":2000000}";
    CHECK(webreg_icon_header(h2, strlen(h2), &size, &svg, code, sizeof code) < 0, "an icon too big");
    const char *h3 = "{\"ok\":true,\"type\":\"text/html\",\"size\":10}";
    CHECK(webreg_icon_header(h3, strlen(h3), &size, &svg, code, sizeof code) < 0, "not an image");
    CHECK(webreg_icon_header("{\"icon\":null}", 13, &size, &svg, code, sizeof code) < 0, "not the runtime's header");

    static const unsigned char png[33] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 16, 0, 0, 0, 16, 8, 6, 0, 0, 0, 0x1f, 0xf3, 0xff, 0x61 };
    CHECK(webreg_icon_kind(png, sizeof png) == 1, "a PNG");
    unsigned char bad[33];
    memcpy(bad, png, 33);
    bad[19] = 0; bad[18] = 0; bad[17] = 0; bad[16] = 0;
    CHECK(webreg_icon_kind(bad, sizeof bad) == 0, "a PNG of width 0");
    const char *s1 = "<?xml version=\"1.0\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 1 1\"/>";
    CHECK(webreg_icon_kind((const unsigned char *)s1, strlen(s1)) == 2, "an SVG");
    const char *s2 = "<svg><script>alert(1)</script></svg>";
    CHECK(webreg_icon_kind((const unsigned char *)s2, strlen(s2)) == 0, "an SVG with a script");
    const char *s3 = "<html><body>hi</body></html>";
    CHECK(webreg_icon_kind((const unsigned char *)s3, strlen(s3)) == 0, "a page");
    const char *s4 = "\xef\xbb\xbf<?xml version=\"1.0\"?>\n<!-- a > b -->\n<!DOCTYPE svg>\n<svg xmlns=\"http://www.w3.org/2000/svg\"/>";
    CHECK(webreg_icon_kind((const unsigned char *)s4, strlen(s4)) == 2, "an SVG after a BOM, a declaration, a comment and a doctype");
    const char *s5 = "<!doctype html><html><svg></svg></html>";
    CHECK(webreg_icon_kind((const unsigned char *)s5, strlen(s5)) == 0, "a page with an svg inside");
    const char *s6 = "<svg onload=\"x\"><foreignObject/></svg>";
    CHECK(webreg_icon_kind((const unsigned char *)s6, strlen(s6)) == 0, "an SVG with a foreignObject");
    memcpy(bad, png, 33);
    bad[12] = 'X';
    CHECK(webreg_icon_kind(bad, sizeof bad) == 0, "a PNG without IHDR");
    CHECK(webreg_icon_kind((const unsigned char *)"GIF89a", 6) == 0 && webreg_icon_kind(png, 0) == 0, "others");
}

/* ---- the cases lord-web's side brought (the same module: what lord-web reads at start) ---- */

static const char GOOD[] =
    "{\n  \"schema\": 1,\n  \"id\": \"chat\",\n  \"name\": \"Chat\",\n"
    "  \"startUrl\": \"https://web.example.com/\",\n  \"scope\": \"https://web.example.com/\",\n"
    "  \"origin\": \"https://web.example.com\",\n  \"icon\": \"icons/chat.png\",\n  \"themeColor\": \"#25d366\",\n"
    "  \"source\": \"catalog\",\n  \"background\": true,\n"
    "  \"profiles\": [ { \"id\": \"personal\", \"name\": \"Personal\" }, { \"id\": \"work\", \"name\": \"Trabajo \xc3\xa9\" } ],\n"
    "  \"permissions\": { \"notifications\": \"ask\", \"camera\": \"allow\", \"microphone\": \"ask\", \"screen\": \"ask\", \"location\": \"deny\" }\n}\n";

/* GOOD with the first occurrence of from replaced by to */
static int parse_with(const char *from, const char *to, char *err, size_t n) {
    char buf[8192];
    const char *at = strstr(GOOD, from);
    if (!at) { printf("FAIL: %s not in the sample\n", from); fails++; return 0; }
    snprintf(buf, sizeof buf, "%.*s%s%s", (int)(at - GOOD), GOOD, to, at + strlen(from));
    WebApp a;
    return webreg_parse(buf, strlen(buf), &a, err, n);
}

static void test_launch_file(void) {
    CHECK(webreg_id_ok("0a-b") && !webreg_id_ok("a/b"), "ids");
    CHECK(webreg_name_ok("Caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80"), "utf-8");
    CHECK(!webreg_name_ok("a\nb") && !webreg_name_ok("\xc3") && !webreg_name_ok("\xc2\x85"), "a line end, a cut sequence, a C1 control");

    WebApp a;
    char err[160];
    CHECK(!webreg_parse(GOOD, strlen(GOOD), &a, err, sizeof err), "good: %s", err);
    CHECK(!strcmp(a.id, "chat") && !strcmp(a.name, "Chat") && a.source == WEBREG_SRC_CATALOG && a.background && a.nprofiles == 2, "fields");
    CHECK(!strcmp(a.icon, "icons/chat.png") && !strcmp(a.theme_color, "#25d366"), "icon and color");
    CHECK(a.perms[WEBREG_PERM_NOTIFICATIONS] == WEBREG_ASK && a.perms[WEBREG_PERM_CAMERA] == WEBREG_ALLOW && a.perms[WEBREG_PERM_LOCATION] == WEBREG_DENY, "permissions");
    CHECK(webreg_profile(&a, "work") && !strcmp(webreg_profile(&a, "work")->name, "Trabajo \xc3\xa9") && !webreg_profile(&a, "other"), "profiles");
    CHECK(!webreg_check_launch(&a, "chat", "work", err, sizeof err), "launch: %s", err);
    CHECK(webreg_check_launch(&a, "mail", "work", err, sizeof err), "another app's file");
    CHECK(webreg_check_launch(&a, "chat", "home", err, sizeof err), "a profile it doesn't have");
    CHECK(webreg_check_launch(&a, "chat", "../x", err, sizeof err), "a bad profile id");

    /* the argv/registry mismatches and every malformed field */
    struct { const char *from, *to, *why; } cases[] = {
        { "\"schema\": 1,\n", "", "no schema" },
        { "  \"source\": \"catalog\",\n", "", "no source" },
        { "\"id\": \"chat\"", "\"id\": \"Chat\"", "id" },
        { "\"name\": \"Chat\"", "\"name\": \"\"", "empty name" },
        { "\"name\": \"Chat\"", "\"name\": 5", "name type" },
        { "\"startUrl\": \"https://web.example.com/\"", "\"startUrl\": \"https://other.example.com/\"", "startUrl on another origin" },
        { "\"scope\": \"https://web.example.com/\"", "\"scope\": \"https://web.example.com/?a\"", "scope with a query" },
        { "\"origin\": \"https://web.example.com\"", "\"origin\": \"https://web.example.com/\"", "origin with a path" },
        { "\"origin\": \"https://web.example.com\"", "\"origin\": \"https://Web.example.com\"", "origin not lower case" },
        { "\"icon\": \"icons/chat.png\"", "\"icon\": \"icons/a/chat.png\"", "icon in a subfolder" },
        { "\"icon\": \"icons/chat.png\"", "\"icon\": \"icons/chat.exe\"", "icon type" },
        { "\"icon\": \"icons/chat.png\"", "\"icon\": \"/etc/passwd.png\"", "absolute icon" },
        { "\"profiles\": [ { \"id\": \"personal\", \"name\": \"Personal\" }, ", "\"profiles\": [ ", "still good (one profile)" },
        { "{ \"id\": \"personal\", \"name\": \"Personal\" }", "{ \"id\": \"personal\" }", "profile without a name" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int r = parse_with(cases[i].from, cases[i].to, err, sizeof err);
        if (!strncmp(cases[i].why, "still good", 10)) CHECK(!r, "%s: %s", cases[i].why, err);
        else CHECK(r && err[0], "refused: %s", cases[i].why);
    }
    char none[] = "{\"schema\":1,\"id\":\"a\",\"name\":\"A\",\"startUrl\":\"https://a.example/\",\"scope\":\"https://a.example/\",\"origin\":\"https://a.example\",\"profiles\":[]}";
    CHECK(webreg_parse(none, strlen(none), &a, err, sizeof err), "no profiles");
    char loc[] = "{\"schema\":1,\"id\":\"a\",\"name\":\"A\",\"startUrl\":\"http://localhost:8000/x\",\"scope\":\"http://localhost:8000/\",\"origin\":\"http://localhost:8000\",\"source\":\"url\",\"profiles\":[{\"id\":\"p\",\"name\":\"P\"}]}";
    CHECK(!webreg_parse(loc, strlen(loc), &a, err, sizeof err) && a.perms[WEBREG_PERM_CAMERA] == WEBREG_ASK && a.perms[WEBREG_PERM_LOCATION] == WEBREG_DENY, "local http, permissions default to ask (location to deny): %s", err);
    CHECK(webreg_parse("[]", 2, &a, err, sizeof err) && webreg_parse("{", 1, &a, err, sizeof err), "not an object");

    /* the file: a throwaway home */
    char home[] = "/tmp/webreg-launch.XXXXXX";
    if (!mkdtemp(home)) { CHECK(0, "mkdtemp"); return; }
    char p[512], q[512];
    snprintf(p, sizeof p, "%s/.config/lordos/web/apps", home);
    char mk[600];
    snprintf(mk, sizeof mk, "mkdir -p '%s'", p);
    CHECK(!system(mk), "mkdir");
    snprintf(p, sizeof p, "%s/.config/lordos/web/apps/chat.json", home);
    FILE *f = fopen(p, "w");
    if (f) { fputs(GOOD, f); fclose(f); }
    CHECK(!webreg_load(home, "chat", &a, err, sizeof err) && !strcmp(a.id, "chat"), "load: %s", err);
    CHECK(webreg_load(home, "mail", &a, err, sizeof err), "a missing file");
    CHECK(webreg_load(home, "../chat", &a, err, sizeof err), "a bad id never reaches the folder");
    /* the file of another app, under this app's name: refused at launch */
    snprintf(q, sizeof q, "%s/.config/lordos/web/apps/mail.json", home);
    CHECK(!symlink(p, q), "symlink");
    CHECK(webreg_load(home, "mail", &a, err, sizeof err), "a link is not followed");
    unlink(q);
    f = fopen(q, "w");
    if (f) { fputs(GOOD, f); fclose(f); }
    CHECK(!webreg_load(home, "mail", &a, err, sizeof err) && webreg_check_launch(&a, "mail", "work", err, sizeof err), "the file's id must be the app");
    /* over 64 KB */
    f = fopen(p, "w");
    if (f) { fputs("{\"schema\":1,\"name\":\"", f); for (int i = 0; i < WEBREG_FILE_MAX; i++) fputc('a', f); fputs("\"}", f); fclose(f); }
    CHECK(webreg_load(home, "chat", &a, err, sizeof err) && strstr(err, "over"), "too big: %s", err);
    snprintf(mk, sizeof mk, "rm -rf '%s'", home);
    CHECK(!system(mk), "cleanup");
}

/* ---- lord-server's side, against a stand-in lord-web ---- */

static char root[512];

static void write_text(const char *path, const char *text, mode_t mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text)) printf("FAIL: could not write %s\n", path);
    if (fd >= 0) close(fd);
    chmod(path, mode);
}

/* how long (10 ms ticks) a check waits for a file the stand-in writes: up to 10 s on a busy computer; each wait ends as
 * soon as the file is there, and its content is still checked */
#define WAIT_TICKS 1000

static char *read_text(const char *path) {
    size_t n;
    return webreg_read_file(path, 1 << 20, &n);
}

static const char FAKE[] =
    "#!/bin/sh\n"
    "# a stand-in lord-web: the runtime's two probe steps (docs/WEBAPPS.md), or a process that stays\n"
    "if [ \"$1\" = --probe ]; then\n"
    "  read -r url <&3\n"
    "  echo \"$url\" > \"$HOME/probed\"\n"
    "  printf '{\"ok\":true,\"name\":\"Notes Online\",\"startUrl\":\"https://notes.example/app/\",\"scope\":\"https://notes.example/app/\","
    "\"origin\":\"https://notes.example\",\"themeColor\":null,\"icons\":[{\"src\":\"https://notes.example/i/64.png\",\"sizes\":\"64x64\",\"type\":\"image/png\"},"
    "{\"src\":\"https://cdn.example/i/192.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"}],\"manifest\":true}\\n' >&3\n"
    "  exit 0\n"
    "fi\n"
    "if [ \"$1\" = --probe-icon ]; then\n"
    "  read -r url <&3\n"
    "  echo \"$url\" > \"$HOME/probed-icon\"\n"
    "  printf '{\"ok\":true,\"type\":\"image/png\",\"size\":33}\\n' >&3\n"
    "  printf '\\211PNG\\r\\n\\032\\n\\000\\000\\000\\rIHDR\\000\\000\\000\\020\\000\\000\\000\\020\\010\\006\\000\\000\\000\\037\\363\\377a' >&3\n"
    "  exit 0\n"
    "fi\n"
    /* written whole, then renamed: the test reads each as soon as its name is there (a busy computer once let it read
     * the environment's file while env was still writing it, empty) */
    "echo \"$@\" > \"$HOME/.args-$2-$4\" && mv \"$HOME/.args-$2-$4\" \"$HOME/args-$2-$4\"\n"
    "/usr/bin/env > \"$HOME/.env-$2-$4\" && mv \"$HOME/.env-$2-$4\" \"$HOME/env-$2-$4\"\n"
    "exec /bin/sleep 30\n";

/* a stand-in whose page step fails the way the runtime says it does */
static const char FAKE_TLS[] =
    "#!/bin/sh\n"
    "read -r url <&3\n"
    "printf '{\"ok\":false,\"error\":\"web.probe.tls\"}\\n' >&3\n";

/* a stand-in shaped like WhatsApp (2026-11-26): the page step lists a WebP labelled PNG (skipped), a PNG that
 * turns out not to be one and an SVG; --probe-icon refuses the first it gets and gives the second. With "$HOME/no-svg"
 * every icon is refused: the answer then says why (iconError) */
static const char FAKE_WA[] =
    "#!/bin/sh\n"
    "if [ \"$1\" = --probe ]; then\n"
    "  read -r url <&3\n"
    "  printf '{\"ok\":true,\"name\":\"Chat\",\"startUrl\":\"https://web.chat.example/\",\"scope\":\"https://web.chat.example/\","
    "\"origin\":\"https://web.chat.example\",\"themeColor\":null,\"icons\":[{\"src\":\"https://static.chat.example/a.webp\",\"sizes\":\"512x512\",\"type\":\"image/png\"},"
    "{\"src\":\"https://web.chat.example/icon_512.png\",\"sizes\":\"512x512\",\"type\":\"image/png\"},"
    "{\"src\":\"https://web.chat.example/icon_512.svg\",\"sizes\":\"512x512\",\"type\":\"image/svg\",\"purpose\":\"maskable\"}],\"manifest\":true}\\n' >&3\n"
    "  exit 0\n"
    "fi\n"
    "read -r url <&3\n"
    "echo \"$url\" >> \"$HOME/wa-icons\"\n"
    "case \"$url\" in\n"
    "  *.svg) if [ ! -e \"$HOME/no-svg\" ]; then printf '{\"ok\":true,\"type\":\"image/svg+xml\",\"size\":11}\\n<svg></svg>' >&3; exit 0; fi ;;\n"
    "esac\n"
    "printf '{\"ok\":false,\"error\":\"web.probe.iconType\"}\\n' >&3\n";

static char *wait_probe(int id) {
    for (int i = 0; i < 500; i++) {
        int gone = 0;
        char *j = webmgr_probe_result(id, &gone);
        if (j || gone) return j;
        struct timespec ts = { 0, 20 * 1000000 };
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void test_manager(void) {
    /* the real lord-web, next to this program (build/, as next to lord-server) when WPE was there to build it */
    struct stat rs;
    char self[PATH_MAX], real[PATH_MAX + 16];
    ssize_t sn = readlink("/proc/self/exe", self, sizeof self - 1);
    if (sn > 0) {
        self[sn] = 0;
        *strrchr(self, '/') = 0;
        snprintf(real, sizeof real, "%s/lord-web", self);
        if (!stat(real, &rs)) CHECK(webmgr_available(), "the lord-web built next to lord-server is found (%s)", real);
        else printf("webreg-test: no %s (WEB=0 or no WPE): its lookup not checked\n", real);
    }
    char tmpl[] = "/tmp/webreg-test.XXXXXX";
    if (!mkdtemp(tmpl)) { printf("FAIL: mkdtemp\n"); fails++; return; }
    snprintf(root, sizeof root, "%s", tmpl);
    char p[1024], q[4096];
    setenv("HOME", root, 1);
    snprintf(p, sizeof p, "%s/run", root);
    mkdir(p, 0700);
    setenv("XDG_RUNTIME_DIR", p, 1);
    setenv("WAYLAND_DISPLAY", "wayland-test", 1);
    setenv("LANG", "C.UTF-8", 1);
    setenv("SECRET_TOKEN", "must-not-pass", 1);
    snprintf(p, sizeof p, "%s/lord-web", root);
    write_text(p, FAKE, 0755);
    webmgr_set_helper(p);
    /* the catalog, as LordOS installs it */
    snprintf(p, sizeof p, "%s/assets/webapps/icons", root);
    snprintf(q, sizeof q, "mkdir -p '%s'", p);
    CHECK(system(q) == 0, "assets folder");
    snprintf(p, sizeof p, "%s/assets/webapps/catalog.json", root);
    write_text(p, "{\"schema\":1,\"apps\":[{\"id\":\"chat\",\"name\":\"Chat\",\"startUrl\":\"https://web.chat.example/\",\"scope\":\"https://web.chat.example/\","
                  "\"origin\":\"https://web.chat.example\",\"icon\":\"chat.png\",\"themeColor\":\"#25d366\",\"background\":true}]}", 0644);
    snprintf(p, sizeof p, "%s/assets/webapps/icons/chat.png", root);
    write_text(p, "not a png", 0644);
    snprintf(p, sizeof p, "%s/assets", root);
    webmgr_init(p);
    CHECK(webmgr_available(), "the stand-in is usable");

    /* the probe */
    const char *err = NULL;
    CHECK(webmgr_probe("http://notes.example/", &err) == 0 && err && !strcmp(err, "webapps.badAddress"), "a probe of an http: address");
    CHECK(webmgr_probe("https://user@notes.example/", &err) == 0, "a probe of an address with a user");
    int id = webmgr_probe("https://notes.example/", &err);
    CHECK(id > 0, "a probe: %s", err ? err : "");
    char *j = wait_probe(id);
    CHECK(j && strstr(j, "\"ok\":true") && strstr(j, "\"name\":\"Notes Online\"") && strstr(j, "\"origin\":\"https://notes.example\"") &&
          strstr(j, "\"iconKind\":\"png\"") && strstr(j, "\"iconPath\":\"/"), "its answer: %s", j ? j : "(none)");
    free(j);
    snprintf(p, sizeof p, "%s/probed", root);
    char *probed = read_text(p);
    CHECK(probed && !strcmp(probed, "https://notes.example/\n"), "the address went on fd 3: %s", probed ? probed : "");
    free(probed);
    snprintf(p, sizeof p, "%s/probed-icon", root);
    probed = read_text(p);
    CHECK(probed && !strcmp(probed, "https://cdn.example/i/192.png\n"), "the chosen icon went to --probe-icon on fd 3: %s", probed ? probed : "");
    free(probed);

    /* the runtime's own error code reaches JS (errors.json has its text) */
    snprintf(p, sizeof p, "%s/lord-web-tls", root);
    write_text(p, FAKE_TLS, 0755);
    webmgr_set_helper(p);
    int tid = webmgr_probe("https://tls.example/", &err);
    char *tj = tid > 0 ? wait_probe(tid) : NULL;
    CHECK(tj && strstr(tj, "\"ok\":false") && strstr(tj, "\"error\":\"web.probe.tls\""), "a TLS failure: %s", tj ? tj : "(none)");
    free(tj);
    /* WhatsApp's pattern: the first icon refused, the next one tried and kept; the log line names no address */
    snprintf(p, sizeof p, "%s/lord-web-wa", root);
    write_text(p, FAKE_WA, 0755);
    webmgr_set_helper(p);
    int wid = webmgr_probe("https://web.chat.example/", &err);
    char *wj = wid > 0 ? wait_probe(wid) : NULL;
    CHECK(wj && strstr(wj, "\"ok\":true") && strstr(wj, "\"iconKind\":\"svg\"") && strstr(wj, "\"iconPath\":\"/") && !strstr(wj, "iconError"),
          "the second icon kept after the first was refused: %s", wj ? wj : "(none)");
    free(wj);
    snprintf(p, sizeof p, "%s/wa-icons", root);
    probed = read_text(p);
    CHECK(probed && !strcmp(probed, "https://web.chat.example/icon_512.png\nhttps://web.chat.example/icon_512.svg\n"),
          "the PNG, then the SVG; the WebP never: %s", probed ? probed : "");
    free(probed);
    unlink(p);
    snprintf(q, sizeof q, "%s/no-svg", root);
    write_text(q, "", 0644);
    wid = webmgr_probe("https://web.chat.example/", &err);
    wj = wid > 0 ? wait_probe(wid) : NULL;
    CHECK(wj && strstr(wj, "\"ok\":true") && strstr(wj, "\"iconError\":\"web.probe.iconType\"") && strstr(wj, "\"iconPath\":\"\""),
          "no icon usable: the answer says why: %s", wj ? wj : "(none)");
    free(wj);
    unlink(q);
    snprintf(p, sizeof p, "%s/lord-web", root);
    webmgr_set_helper(p);

    /* installing from it */
    char app[WEBREG_ID_MAX + 1] = "";
    CHECK(webmgr_install("{\"source\":\"url\",\"probe\":999,\"profile\":\"Personal\"}", 49, app, sizeof app) != NULL, "an unknown probe");
    char entry[256];
    snprintf(entry, sizeof entry, "{\"source\":\"url\",\"probe\":%d,\"profile\":\"Personal\",\"startUrl\":\"https://evil.example/\"}", id);
    CHECK(webmgr_install(entry, strlen(entry), app, sizeof app) != NULL, "an entry that names a URL");
    snprintf(entry, sizeof entry, "{\"source\":\"url\",\"probe\":%d,\"profile\":\"Personal\"}", id);
    err = webmgr_install(entry, strlen(entry), app, sizeof app);
    CHECK(!err && !strcmp(app, "notes-online"), "installed from the probe: %s %s", err ? err : "", app);
    WebApp a;
    CHECK(!webmgr_load("notes-online", &a) && !strcmp(a.start_url, "https://notes.example/app/") && a.source == WEBREG_SRC_URL &&
          !strcmp(a.icon, "icons/notes-online.png") && a.nprofiles == 1 && !strcmp(a.profiles[0].id, "personal"), "its registry file");
    snprintf(p, sizeof p, "%s/.config/lordos/web/apps/notes-online.json", root);
    struct stat st;
    CHECK(!stat(p, &st) && (st.st_mode & 0777) == 0600, "written 0600");
    CHECK(webmgr_install(entry, strlen(entry), app, sizeof app) != NULL, "a probe is used once");

    /* QA 0.8.9.6.2 (BUG-E): the Store's background icon probes never starve the person's own, and a read one frees
     * its slot at once instead of after 15 minutes */
    for (int k = 1; k <= wid; k++) webmgr_probe_release(k);
    int bg[WEB_PROBE_SLOTS], nbg = 0;
    for (int k = 0; k < WEB_PROBE_SLOTS; k++) {
        int b = webmgr_probe_ex("https://notes.example/", 1, &err);
        if (!b) break;
        bg[nbg++] = b;
    }
    CHECK(nbg == WEB_PROBE_SLOTS - WEB_PROBE_RESERVED && err && !strcmp(err, "webapps.tooMany"),
          "background probes leave %d slots: %d taken (%s)", WEB_PROBE_RESERVED, nbg, err ? err : "");
    for (int k = 0; k < nbg; k++) free(wait_probe(bg[k]));
    CHECK(nbg > 0 && webmgr_probe_age(bg[0]) >= 1 && webmgr_probe_age(999999) == -1, "a finished probe's age; an unknown one's");
    int m1 = webmgr_probe("https://notes.example/", &err), m2 = webmgr_probe("https://notes.example/", &err);
    CHECK(m1 > 0 && m2 > 0, "the person's probes get the reserved slots");
    free(wait_probe(m1));
    free(wait_probe(m2));
    int m3 = webmgr_probe("https://notes.example/", &err);
    int gone = 0;
    char *gj = webmgr_probe_result(bg[0], &gone);
    CHECK(m3 > 0 && gone && !gj, "with every slot taken, a finished background probe gives way to the person's (%d)", m3);
    free(gj);
    free(wait_probe(m3));
    CHECK(!webmgr_probe_ex("https://notes.example/", 1, &err), "still no slot for the background");
    webmgr_probe_release(bg[1]);
    CHECK(webmgr_probe_age(bg[1]) == -1, "a released probe is gone");
    webmgr_probe_release(m2);
    webmgr_probe_release(m3);
    int b2 = webmgr_probe_ex("https://notes.example/", 1, &err);
    CHECK(b2 > 0, "its slot is free for the next background probe: %s", err ? err : "");
    CHECK(webmgr_probe_age(m1) >= 0, "the person's finished probe is kept for its Install");
    free(wait_probe(b2));
    int all[] = { b2, m1, m2, m3 };
    for (int k = 0; k < nbg; k++) webmgr_probe_release(bg[k]);
    for (size_t k = 0; k < sizeof all / sizeof *all; k++) webmgr_probe_release(all[k]);
    int left = 0;
    for (int k = 0; k < nbg; k++) left += webmgr_probe_age(bg[k]) != -1;
    for (size_t k = 0; k < sizeof all / sizeof *all; k++) left += webmgr_probe_age(all[k]) != -1;
    CHECK(!left, "every slot free again (%d left)", left);

    /* the catalog: its data, never JS's; a broken icon only means no icon */
    CHECK(webmgr_install("{\"source\":\"catalog\",\"id\":\"nope\",\"profile\":\"Personal\"}", 51, app, sizeof app) != NULL, "not in the catalog");
    const char *cat = "{\"source\":\"catalog\",\"id\":\"chat\",\"name\":\"Other\",\"profile\":\"Personal\"}";
    CHECK(webmgr_install(cat, strlen(cat), app, sizeof app) != NULL, "a catalog entry with a name from JS");
    cat = "{\"source\":\"catalog\",\"id\":\"chat\",\"profile\":\"Personal\"}";
    err = webmgr_install(cat, strlen(cat), app, sizeof app);
    CHECK(!err && !strcmp(app, "chat"), "installed from the catalog: %s", err ? err : "");
    CHECK(!webmgr_load("chat", &a) && a.background && a.source == WEBREG_SRC_CATALOG && !a.icon[0], "its file, without the broken icon");
    CHECK(webmgr_install(cat, strlen(cat), app, sizeof app) != NULL, "already installed");

    /* profiles and permissions */
    char prof[WEBREG_ID_MAX + 1];
    CHECK(!webmgr_add_profile("chat", "Work", prof, sizeof prof) && !strcmp(prof, "work"), "a profile added");
    CHECK(webmgr_add_profile("chat", "Bad\xe2\x80\xae", prof, sizeof prof) != NULL, "a profile name with a bidi override");
    CHECK(!webmgr_rename_profile("chat", "work", "Office"), "renamed");
    CHECK(webmgr_rename_profile("chat", "nope", "X") != NULL, "renaming a missing profile");
    CHECK(!webmgr_set_permission("chat", "camera", "allow") && webmgr_set_permission("chat", "camera", "once") && webmgr_set_permission("chat", "files", "allow"),
          "permissions");
    CHECK(!webmgr_set_background("chat", 0), "background off");
    CHECK(!webmgr_load("chat", &a) && a.nprofiles == 2 && !strcmp(a.profiles[1].name, "Office") && a.perms[WEBREG_PERM_CAMERA] == WEBREG_ALLOW && !a.background, "all kept");

    /* starting it: argv and environment exactly, one process per app and profile */
    int raised = -1;
    CHECK(webmgr_launch("chat", "nope", &raised) != NULL, "a profile that is not in the registry");
    CHECK(webmgr_launch("chat", "../x", &raised) != NULL, "a profile id with a path");
    CHECK(!webmgr_launch("chat", "work", &raised) && raised == 0, "started");
    CHECK(!webmgr_launch("chat", "work", &raised) && raised == 1, "the second launch only raises it");
    WebRunning r[WEB_MAX_RUNNING];
    int n = webmgr_running(r, WEB_MAX_RUNNING);
    CHECK(n == 1 && !strcmp(r[0].app, "chat") && !strcmp(r[0].profile, "work"), "running: %d", n);
    char oa[WEBREG_ID_MAX + 1], op[WEBREG_ID_MAX + 1];
    CHECK(n == 1 && !webmgr_owner(r[0].pid, oa, op) && !strcmp(oa, "chat") && !strcmp(op, "work"), "its process");
    CHECK(webmgr_owner(getpid(), oa, op) < 0, "not one of ours");
    snprintf(p, sizeof p, "%s/args-chat-work", root);
    char *args = NULL;
    for (int i = 0; i < WAIT_TICKS && !(args = read_text(p)); i++) { struct timespec ts = { 0, 10 * 1000000 }; nanosleep(&ts, NULL); }
    CHECK(args && !strcmp(args, "--app chat --profile work\n"), "argv: %s", args ? args : "(none)");
    free(args);
    snprintf(p, sizeof p, "%s/env-chat-work", root);
    char *env = NULL;
    for (int i = 0; i < WAIT_TICKS && !(env = read_text(p)); i++) { struct timespec ts = { 0, 10 * 1000000 }; nanosleep(&ts, NULL); }
    CHECK(env && strstr(env, "LORDOS_WEB=1") && strstr(env, "WAYLAND_DISPLAY=wayland-test") && strstr(env, "LANG=C.UTF-8") && !strstr(env, "SECRET_TOKEN"),
          "environment: %s", env ? env : "(none)");
    /* the theme has not told the desktop's mode yet: no scheme in the environment */
    CHECK(webmgr_scheme() == -1 && env && !strstr(env, WEBSCHEME_ENV "="), "no %s before the theme tells it: %s", WEBSCHEME_ENV, env ? env : "(none)");
    free(env);
    /* under lord-sessiond the marker goes too (lord-web is strict then), whatever its value was; and the theme said dark */
    webmgr_set_scheme(WEBSCHEME_DARK);
    CHECK(webmgr_scheme() == WEBSCHEME_DARK, "the scheme kept: dark");
    setenv("LORDOS_SESSIOND", "/some/value", 1);
    CHECK(!webmgr_launch("chat", "personal", &raised) && raised == 0, "started under lord-sessiond");
    unsetenv("LORDOS_SESSIOND");
    snprintf(p, sizeof p, "%s/env-chat-personal", root);
    env = NULL;
    for (int i = 0; i < WAIT_TICKS && !(env = read_text(p)); i++) { struct timespec ts = { 0, 10 * 1000000 }; nanosleep(&ts, NULL); }
    CHECK(env && strstr(env, "LORDOS_SESSIOND=1\n") && !strstr(env, "/some/value"), "LORDOS_SESSIOND=1: %s", env ? env : "(none)");
    CHECK(env && strstr(env, "\n" WEBSCHEME_ENV "=dark\n"), "%s=dark after the theme said dark: %s", WEBSCHEME_ENV, env ? env : "(none)");
    free(env);
    /* light, then a value that is neither: the scheme is unknown again and leaves the environment */
    const char *const sch[][3] = { { "Bright", "bright", WEBSCHEME_ENV "=light\n" }, { "Spare", "spare", NULL } };
    for (int k = 0; k < 2; k++) {
        webmgr_set_scheme(k ? 7 : WEBSCHEME_LIGHT);
        CHECK(webmgr_scheme() == (k ? -1 : WEBSCHEME_LIGHT), "the scheme kept: %d", webmgr_scheme());
        CHECK(!webmgr_add_profile("chat", sch[k][0], prof, sizeof prof) && !strcmp(prof, sch[k][1]), "profile %s added", sch[k][1]);
        CHECK(!webmgr_launch("chat", sch[k][1], &raised) && raised == 0, "%s started", sch[k][1]);
        snprintf(q, sizeof q, "%s/env-chat-%s", root, sch[k][1]);
        env = NULL;
        for (int i = 0; i < WAIT_TICKS && !(env = read_text(q)); i++) { struct timespec ts = { 0, 10 * 1000000 }; nanosleep(&ts, NULL); }
        if (sch[k][2]) CHECK(env && strstr(env, sch[k][2]) && !strstr(env, WEBSCHEME_ENV "=dark"), "%s: %s", sch[k][2], env ? env : "(none)");
        else CHECK(env && !strstr(env, WEBSCHEME_ENV "="), "no %s after an unknown value: %s", WEBSCHEME_ENV, env ? env : "(none)");
        free(env);
        CHECK(webmgr_remove_profile("chat", sch[k][1], 1) == NULL, "profile %s removed", sch[k][1]);
    }
    /* the app's own Appearance (colorScheme) wins over the desktop's mode, at start and in webmgr_scheme_of; until
     * WPEPlatform (WEBSCHEME_PER_APP 0) a stored light or dark is read as auto, and the file keeps it */
    {
        char rp[PATH_MAX], text[WEBREG_FILE_MAX];
        snprintf(rp, sizeof rp, "%s/apps/chat.json", webmgr_config_dir());
        const struct { int pref, desk; const char *want; } cs[] = {
#if WEBSCHEME_PER_APP
            { WEBREG_SCHEME_DARK, WEBSCHEME_LIGHT, WEBSCHEME_ENV "=dark\n" }, { WEBREG_SCHEME_LIGHT, WEBSCHEME_DARK, WEBSCHEME_ENV "=light\n" },
            { WEBREG_SCHEME_DARK, 7, WEBSCHEME_ENV "=dark\n" }, { WEBREG_SCHEME_AUTO, WEBSCHEME_DARK, WEBSCHEME_ENV "=dark\n" } };
#else
            { WEBREG_SCHEME_DARK, WEBSCHEME_LIGHT, WEBSCHEME_ENV "=light\n" }, { WEBREG_SCHEME_LIGHT, WEBSCHEME_DARK, WEBSCHEME_ENV "=dark\n" },
            { WEBREG_SCHEME_DARK, 7, NULL }, { WEBREG_SCHEME_AUTO, WEBSCHEME_DARK, WEBSCHEME_ENV "=dark\n" } };
#endif
        for (int k = 0; k < 4; k++) {
            WebApp c;
            CHECK(!webmgr_load("chat", &c), "loaded");
            c.color_scheme = cs[k].pref;
            size_t tl = webreg_write(&c, text, sizeof text);
            CHECK(tl && !webreg_write_file(rp, text, tl), "colorScheme %d written", cs[k].pref);
            webmgr_set_scheme(cs[k].desk);
            int desk = webmgr_scheme();
            int want = !WEBSCHEME_PER_APP || cs[k].pref == WEBREG_SCHEME_AUTO ? desk : cs[k].pref == WEBREG_SCHEME_DARK ? WEBSCHEME_DARK : WEBSCHEME_LIGHT;
            CHECK(webmgr_scheme_of("chat") == want, "scheme of the app %d: %d", k, webmgr_scheme_of("chat"));
            CHECK(webmgr_scheme_of("nothere") == webmgr_scheme() && webmgr_scheme_of("../x") == webmgr_scheme(), "an unknown app: the desktop's");
            CHECK(!webmgr_add_profile("chat", "Look", prof, sizeof prof) && !strcmp(prof, "look"), "profile look added");
            CHECK(!webmgr_launch("chat", "look", &raised) && raised == 0, "look started");
            snprintf(q, sizeof q, "%s/env-chat-look", root);
            env = NULL;
            for (int i = 0; i < WAIT_TICKS && !(env = read_text(q)); i++) { struct timespec ts = { 0, 10 * 1000000 }; nanosleep(&ts, NULL); }
            if (cs[k].want)
                CHECK(env && strstr(env, cs[k].want) && !strstr(env, strstr(cs[k].want, "=dark") ? WEBSCHEME_ENV "=light" : WEBSCHEME_ENV "=dark"),
                      "appearance %d: %s", k, env ? env : "(none)");
            else CHECK(env && !strstr(env, WEBSCHEME_ENV "="), "appearance %d, desktop not known: %s", k, env ? env : "(none)");
            free(env);
            WebApp kept;
            CHECK(!webmgr_load("chat", &kept) && kept.color_scheme == cs[k].pref, "appearance %d: the stored value is kept", k);
            unlink(q);
            CHECK(webmgr_remove_profile("chat", "look", 1) == NULL, "profile look removed");
        }
        WebApp c;
        CHECK(!webmgr_load("chat", &c) && c.color_scheme == WEBREG_SCHEME_AUTO, "back to automatic");
    }
    /* a profile's Browser identity (userAgent): read back per profile; a profile added in a removed one's place
     * starts as Chrome on Linux again */
    {
        char rp[PATH_MAX], text[WEBREG_FILE_MAX];
        snprintf(rp, sizeof rp, "%s/apps/chat.json", webmgr_config_dir());
        CHECK(!webmgr_add_profile("chat", "Agent", prof, sizeof prof) && !strcmp(prof, "agent"), "profile agent added");
        CHECK(webmgr_user_agent_of("chat", "agent") == WEBREG_UA_CHROME, "chrome by default");
        WebApp c;
        CHECK(!webmgr_load("chat", &c), "loaded");
        int i = webreg_profile_index(&c, "agent");
        CHECK(i >= 0, "agent there");
        c.profiles[i].user_agent = WEBREG_UA_LORDOS;
        size_t tl = webreg_write(&c, text, sizeof text);
        CHECK(tl && strstr(text, "\"userAgent\": \"lordos\"") && !webreg_write_file(rp, text, tl), "userAgent written");
        CHECK(webmgr_user_agent_of("chat", "agent") == WEBREG_UA_LORDOS, "lordos read back");
        /* an older LordOS's "experimental" (removed): the file still loads, the profile is Chrome on Linux, and
         * reading it doesn't rewrite it */
        char *lp = strstr(text, "\"userAgent\": \"lordos\"");
        CHECK(lp != NULL, "the lordos word in the text");
        char old[WEBREG_FILE_MAX + 16];
        if (lp) {
            snprintf(old, sizeof old, "%.*s\"userAgent\": \"experimental\"%s", (int)(lp - text), text, lp + strlen("\"userAgent\": \"lordos\""));
            CHECK(!webreg_write_file(rp, old, strlen(old)), "an old file with experimental written");
        }
        WebApp o;
        CHECK(!webmgr_load("chat", &o) && webreg_profile_index(&o, "agent") >= 0, "an old file with experimental still loads");
        CHECK(webmgr_user_agent_of("chat", "agent") == WEBREG_UA_CHROME, "experimental read as chrome");
        char *again = read_text(rp);
        CHECK(again && strstr(again, "\"userAgent\": \"experimental\""), "the old file isn't rewritten");
        free(again);
        CHECK(webmgr_user_agent_of("chat", "work") == WEBREG_UA_CHROME, "another profile keeps its own");
        CHECK(webmgr_user_agent_of("chat", "nothere") < 0 && webmgr_user_agent_of("nothere", "agent") < 0 && webmgr_user_agent_of("../x", "agent") < 0 &&
              webmgr_user_agent_of(NULL, NULL) < 0, "unknown: -1");
        CHECK(webmgr_remove_profile("chat", "agent", 1) == NULL, "profile agent removed");
        CHECK(!webmgr_add_profile("chat", "Agent", prof, sizeof prof) && webmgr_user_agent_of("chat", "agent") == WEBREG_UA_CHROME, "a new profile: chrome again");
        CHECK(webmgr_remove_profile("chat", "agent", 1) == NULL, "profile agent removed again");
    }
    /* developer tools (webinspect.h): only while developer mode is on, the window started again with --inspect; off
     * ends it */
    {
        n = webmgr_running(r, WEB_MAX_RUNNING);
        pid_t before = 0;
        for (int i = 0; i < n; i++) if (!strcmp(r[i].profile, "work")) before = r[i].pid;
        CHECK(before > 0, "work runs");
        int already = -1;
        const char *e = webmgr_inspect("chat", "work", &already);
        CHECK(!webmgr_developer() && e && !strcmp(e, "webapps.developerOff"), "developer mode off: %s", e ? e : "(started)");
        snprintf(q, sizeof q, "%s/" WEBINSPECT_FILE, webmgr_config_dir());
        write_text(q, "{\"developerMode\":\"yes\"}", 0600);
        CHECK(!webmgr_developer() && webmgr_inspect("chat", "work", &already) != NULL, "a file that isn't valid is off");
        CHECK(!webmgr_set_developer(1) && webmgr_developer(), "developer mode on");
        CHECK(!stat(q, &st) && (st.st_mode & 0777) == 0600, "its file, 0600");
        CHECK(webmgr_inspect("chat", "nope", &already) != NULL && webmgr_inspect("../x", "work", &already) != NULL && webmgr_inspect("chat", "../x", &already) != NULL,
              "only an app and profile of the registry");
        n = webmgr_running(r, WEB_MAX_RUNNING);
        int same = 0;
        for (int i = 0; i < n; i++) if (!strcmp(r[i].profile, "work") && r[i].pid == before && !r[i].inspect) same = 1;
        CHECK(same, "nothing ended for a refused call");
        snprintf(p, sizeof p, "%s/args-chat-work", root);
        unlink(p);
        CHECK(!webmgr_inspect("chat", "work", &already) && already == 0, "started again with the inspector");
        n = webmgr_running(r, WEB_MAX_RUNNING);
        pid_t now = 0;
        for (int i = 0; i < n; i++) if (!strcmp(r[i].profile, "work") && r[i].inspect) now = r[i].pid;
        CHECK(now > 0 && now != before && kill(before, 0) != 0, "a new process, the old one ended");
        char *ia = NULL;
        for (int i = 0; i < WAIT_TICKS && !(ia = read_text(p)); i++) { struct timespec ts = { 0, 10 * 1000000 }; nanosleep(&ts, NULL); }
        CHECK(ia && !strcmp(ia, "--app chat --profile work --inspect\n"), "argv: %s", ia ? ia : "(none)");
        free(ia);
        CHECK(!webmgr_inspect("chat", "work", &already) && already == 1, "a second Inspect only shows it");
        CHECK(!webmgr_launch("chat", "work", &raised) && raised == 1, "a launch only raises it");
        CHECK(!webmgr_set_developer(0) && !webmgr_developer(), "developer mode off again");
        n = webmgr_running(r, WEB_MAX_RUNNING);
        int left = 0;
        for (int i = 0; i < n; i++) if (!strcmp(r[i].profile, "work") || r[i].inspect) left = 1;
        CHECK(!left && n == 1 && !strcmp(r[0].profile, "personal") && kill(now, 0) != 0, "turning it off ended the window with the inspector, not the others");
    }
    snprintf(p, sizeof p, "%s/.local/share/lordos/web/chat/work", root);
    CHECK(!stat(p, &st) && S_ISDIR(st.st_mode) && (st.st_mode & 0777) == 0700, "its data folder, 0700");
    snprintf(q, sizeof q, "%s/cookies.sqlite", p);
    write_text(q, "x", 0600);

    /* removing a profile ends its process and, when asked, its data */
    CHECK(webmgr_remove_profile("chat", "work", 1) == NULL, "the profile removed");
    n = webmgr_running(r, WEB_MAX_RUNNING);
    CHECK(n == 1 && !strcmp(r[0].profile, "personal"), "its process ended, the other profile's runs: %d", n);
    CHECK(stat(p, &st) != 0, "its data gone");
    CHECK(webmgr_remove_profile("chat", "personal", 0) != NULL, "the last profile stays");

    /* uninstalling */
    snprintf(p, sizeof p, "%s/.local/share/lordos/web/notes-online/personal", root);
    snprintf(q, sizeof q, "mkdir -p '%s' && touch '%s/data.db' && ln -s /etc '%s/link'", p, p, p);
    CHECK(system(q) == 0, "a profile with data");
    CHECK(!webmgr_uninstall("notes-online", 1), "uninstalled with its data");
    CHECK(webmgr_load("notes-online", &a) != NULL, "no registry file");
    snprintf(p, sizeof p, "%s/.local/share/lordos/web/notes-online", root);
    CHECK(stat(p, &st) != 0 && !stat("/etc/hostname", &st), "its data gone, nothing through the link");
    snprintf(p, sizeof p, "%s/.config/lordos/web/icons/notes-online.png", root);
    CHECK(stat(p, &st) != 0, "its icon gone");
    CHECK(!webmgr_uninstall("chat", 0) && webmgr_uninstall("chat", 0) != NULL, "uninstalled once");

    snprintf(q, sizeof q, "rm -rf '%s'", root);
    if (system(q)) printf("could not remove %s\n", root);
}

/* LordOS's catalog as shipped (../assets from server/): every entry passes the registry's rules and installs with its
 * icon (a real PNG of at most 1 MB), so the Store never offers an app lord-server would refuse. */
static void test_repo_catalog(void) {
    char tmpl[] = "/tmp/webreg-catalog.XXXXXX", q[4096];
    if (!mkdtemp(tmpl)) { printf("FAIL: mkdtemp\n"); fails++; return; }
    setenv("HOME", tmpl, 1);
    webmgr_init("../assets");
    char *t = read_text("../assets/webapps/catalog.json");
    JDoc d;
    int parsed = t && !json_parse(t, strlen(t), &d, NULL, 0);
    CHECK(parsed, "the catalog is JSON");
    int n = 0;
    const JVal *apps = parsed && d.root->type == J_OBJ ? json_get(d.root, "apps") : NULL;
    for (const JVal *e = apps && apps->type == J_ARR ? apps->kid : NULL; e; e = e->next, n++) {
        const char *id = json_str(e, "id");
        char entry[256], app[WEBREG_ID_MAX + 1] = "";
        snprintf(entry, sizeof entry, "{\"source\":\"catalog\",\"id\":\"%s\",\"profile\":\"Personal\"}", id ? id : "");
        const char *err = webmgr_install(entry, strlen(entry), app, sizeof app);
        WebApp a;
        CHECK(id && !err && !strcmp(app, id), "catalog entry %s installs: %s", id ? id : "(no id)", err ? err : "");
        CHECK(id && !webmgr_load(id, &a) && a.source == WEBREG_SRC_CATALOG && strstr(a.icon, ".png"), "catalog entry %s has its icon", id ? id : "");
    }
    CHECK(n >= 30, "the catalog has its apps: %d", n);
    if (parsed) json_free(&d);
    free(t);
    snprintf(q, sizeof q, "rm -rf '%s'", tmpl);
    if (system(q)) printf("could not remove %s\n", tmpl);
}

int main(void) {
    test_rules();
    test_file();
    test_launch_file();
    test_profiles();
    test_probe();
    test_manager();
    test_repo_catalog();
    printf("webreg-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
