/* webreg.h — the web app registry (docs/WEBAPPS.md, "The registry"): one file per installed web app,
 * ~/.config/lordos/web/apps/<app>.json, written only by lord-server's lord.webapps calls (in fsops_protected)
 * and read, read-only, by lord-web, which refuses to start on anything it doesn't expect. One module for both
 * sides, so what lord-server writes is exactly what lord-web accepts.
 *
 * Pure: parsing, checking and writing the JSON text, the URL and name rules, the probe's answers and the icon
 * check. The file system only in webreg_load, webreg_read_file and webreg_write_file. Tests: tests/webreg_test.c.
 *
 *   - ids (app and profile): ^[a-z0-9][a-z0-9-]{0,39}$
 *   - names (the app's, each profile's): UTF-8 of 1..WEBREG_NAME_MAX bytes, no control, bidi override or
 *     zero-width character, no space at either end
 *   - startUrl and scope: https: URLs (http: only for localhost, 127.0.0.1 and [::1]) of the same origin, in
 *     lower case, printable ASCII only (a host in punycode), no user or password; origin is exactly
 *     "scheme://host[:port]" (no default port); scope has no query or fragment and is a prefix of startUrl
 *   - icon: "icons/<id>.png" or "icons/<id>.svg"; themeColor "#rrggbb"
 *   - a permission is allow, ask or deny; source is catalog or url; background a boolean; tray (optional, false when
 *     missing) a boolean: the app's tray icon (StatusNotifierItem, Open and Quit); background mode does not need it;
 *     notifySound (optional, "auto" when missing) auto|app|system|none: whose sound a notification makes;
 *     colorScheme (optional, "auto" when missing) auto|light|dark: the light or dark preference the page is told
 *     (auto: the desktop's mode; lord-server sends it, webscheme.h; light and dark are kept but read as auto until
 *     WPEPlatform, WEBSCHEME_PER_APP);
 *     a profile is { id, name } plus, optionally, color (red, orange, yellow, green, blue, purple, gray or none) and
 *     userAgent (chrome, edge, firefox or lordos; "chrome" when missing and never written; an old "experimental" is read as "chrome"): the browser the profile's pages
 *     are told it is ("Browser identity"; webpage_user_agent maps the word to the string, in C)
 *   - schema, id, name, startUrl, scope, origin, source and profiles (1..16, ids unique) are required;
 *     unknown keys (also in a profile or in permissions) and repeated keys are refused; at most 64 KB */
#ifndef LORD_WEB_WEBREG_H
#define LORD_WEB_WEBREG_H

#include <stddef.h>

#define WEBREG_ID_MAX         40
#define WEBREG_NAME_MAX       64             /* bytes of UTF-8 */
#define WEBREG_URL_MAX        2048
#define WEBREG_PROBE_ICONS    3               /* the icons --probe-icon tries, best first */
#define WEBREG_PROFILES_MAX   16
#define WEBREG_FILE_MAX       (64 * 1024)
#define WEBREG_ICON_PATH_MAX  (WEBREG_ID_MAX + 15)      /* "icons/<id>.png" */
#define WEBREG_ICON_BYTES     (1024 * 1024)             /* an icon file */
#define WEBREG_SCHEMA         1

/* what a page may ask for; the registry's "permissions" keys */
enum { WEBREG_PERM_NOTIFICATIONS, WEBREG_PERM_CAMERA, WEBREG_PERM_MICROPHONE, WEBREG_PERM_SCREEN, WEBREG_PERM_LOCATION, WEBREG_PERM_N };
/* a permission's value */
enum { WEBREG_ALLOW, WEBREG_ASK, WEBREG_DENY };
/* "notifySound": auto (LordOS's sound only when the page plays none of its own), app (the page's only), system
 * (LordOS's only), none */
enum { WEBREG_SOUND_AUTO, WEBREG_SOUND_APP, WEBREG_SOUND_SYSTEM, WEBREG_SOUND_NONE, WEBREG_SOUND_N };
/* "colorScheme": auto (the desktop's light or dark mode), light, dark: what the page's prefers-color-scheme says */
enum { WEBREG_SCHEME_AUTO, WEBREG_SCHEME_LIGHT, WEBREG_SCHEME_DARK, WEBREG_SCHEME_N };
/* a profile's "userAgent": which browser its pages are told it is (webpage_user_agent). chrome (the default: Chrome on
 * Linux with LordOS's token), edge (Edge on Linux, for its maker's own office and chat sites), firefox (Firefox on
 * Linux), lordos (LordOS's own WebKit string, for a site that misbehaves with the others). Linux identities only.
 * "experimental" (LordOS alone, no other browser's tokens) was removed after a messaging site refused it: the parser
 * still accepts the word in an old file and reads it as chrome (the file isn't rewritten), so an old entry still
 * loads; nothing else takes it (SetUserAgent, lord.webapps.setUserAgent). */
enum { WEBREG_UA_CHROME, WEBREG_UA_EDGE, WEBREG_UA_FIREFOX, WEBREG_UA_LORDOS, WEBREG_UA_N };
/* "source" */
enum { WEBREG_SRC_CATALOG, WEBREG_SRC_URL };

/* a profile's "color" (optional): one of LordOS's tag colors (Files' tags, Databases' favorites), or "none" */
#define WEBREG_COLOR_MAX 7
typedef struct {
    char id[WEBREG_ID_MAX + 1];
    char name[WEBREG_NAME_MAX + 1];
    char color[WEBREG_COLOR_MAX + 1];     /* red|orange|yellow|green|blue|purple|gray|none, or "" when not set */
    int  user_agent;                      /* WEBREG_UA_* (written only when not chrome) */
} WebProfile;

typedef struct {
    char id[WEBREG_ID_MAX + 1];
    char name[WEBREG_NAME_MAX + 1];
    char start_url[WEBREG_URL_MAX + 1], scope[WEBREG_URL_MAX + 1], origin[WEBREG_URL_MAX + 1];
    char icon[WEBREG_ICON_PATH_MAX + 1];  /* relative to ~/.config/lordos/web, or "" */
    char theme_color[8];                  /* "#rrggbb", or "" */
    int  source;                          /* WEBREG_SRC_* */
    int  background;
    int  tray;                            /* "tray": a tray icon with Open and Quit (written only when on) */
    int  discard_hidden;                  /* "discardHidden": the page's web process ends after 15 min out of sight
                                           * (webrest.h; written only when on, off by default) */
    int  notify_sound;                    /* WEBREG_SOUND_* (written only when not auto) */
    int  color_scheme;                    /* WEBREG_SCHEME_* (written only when not auto) */
    int  nprofiles;
    WebProfile profiles[WEBREG_PROFILES_MAX];
    int  perms[WEBREG_PERM_N];            /* WEBREG_ALLOW / WEBREG_ASK / WEBREG_DENY */
} WebApp;

/* ---- the rules ---- */
int  webreg_id_ok(const char *s);
int  webreg_name_ok(const char *s);
/* An https: URL (http: only for localhost, 127.0.0.1 and [::1]); origin (optional) gets its origin
 * ("https://host[:port]", without a default port). 0 ok, -1 not. */
int  webreg_url_origin(const char *url, char *origin, size_t n);
/* 1 when startUrl, scope and origin agree: both URLs valid, of that origin, scope a prefix of startUrl. */
int  webreg_urls_ok(const char *start_url, const char *scope, const char *origin);
/* The folder of url ("https://a.example/x/y?q" → "https://a.example/x/"): a scope when none was given. */
int  webreg_default_scope(const char *url, char *out, size_t n);

const char *webreg_perm_name(int kind);        /* "notifications" … ; NULL out of range */
int  webreg_perm_kind(const char *name);       /* -1 if unknown */
const char *webreg_perm_value_name(int v);     /* "allow" / "ask" / "deny" */
int  webreg_perm_value(const char *name);      /* -1 if unknown */
int  webreg_color_ok(const char *s);           /* one of the profile colors above (not "") */
/* The color a new profile gets: none for the first, then orange, purple, blue, green, red, yellow, gray, the first
 * one no other profile of a has (in that order, round again when all are taken). */
const char *webreg_profile_default_color(const WebApp *a);
const char *webreg_sound_name(int v);          /* "auto" / "app" / "system" / "none"; NULL out of range */
int  webreg_sound_value(const char *name);     /* -1 if unknown */
const char *webreg_scheme_name(int v);         /* "auto" / "light" / "dark"; NULL out of range */
int  webreg_scheme_value(const char *name);    /* -1 if unknown */
const char *webreg_ua_name(int v);             /* "chrome" / "edge" / "firefox" / "lordos"; NULL */
int  webreg_ua_value(const char *name);        /* -1 if unknown */

/* ---- the file ---- */
/* Parses and checks one registry file. 0 ok; -1 refused (a zeroed), with why (optional) saying what is wrong. */
int  webreg_parse(const char *json, size_t len, WebApp *a, char *why, size_t wn);
/* Checks a filled-in struct by the same rules (what webreg_write writes is always parseable). */
int  webreg_check(const WebApp *a, char *why, size_t wn);
/* The file's text (NUL-terminated) into out; its length, or 0 if a is not valid or does not fit. */
size_t webreg_write(const WebApp *a, char *out, size_t cap);
/* The defaults for a new app: no profiles, source url, notifications/camera/microphone/screen ask, location deny. */
void webreg_init(WebApp *a);

/* ---- profiles ---- */
int  webreg_profile_index(const WebApp *a, const char *profile);    /* -1 if not there */
const WebProfile *webreg_profile(const WebApp *a, const char *id);  /* NULL if not there */
/* A profile id from its name ("Work" → "work", "Mi trabajo" → "mi-trabajo"), unique in a ("work-2"); "profile"
 * when the name has no ASCII letters or digits. 0 ok, -1 when a is full or nothing fits. */
int  webreg_profile_new_id(const WebApp *a, const char *name, char *id, size_t n);
/* An app id from a name, the same way, unique against taken(id) (NULL: anything goes). */
int  webreg_slug(const char *name, char *id, size_t n, int (*taken)(const char *id, void *ctx), void *ctx);

/* ---- lord-web's side ---- */
/* Everything lord-web checks before it starts for (app, profile): both ids valid, the file's id is app, profile one of
 * its profiles. 0, or -1 with the reason in why. */
int  webreg_check_launch(const WebApp *a, const char *app, const char *profile, char *why, size_t wn);
/* Reads <home>/.config/lordos/web/apps/<app>.json (a regular file, opened without following a link, at most
 * WEBREG_FILE_MAX bytes) and parses it. 0, or -1 with the reason in why. */
int  webreg_load(const char *home, const char *app, WebApp *a, char *why, size_t wn);

/* The bus name a running lord-web serves org.lordos.WebApp1.Show at (/org/lordos/WebApp1):
 * "org.lordos.WebApp.app_<app>.profile_<profile>", '-' as '_' (ids never hold a '_'). lord-server calls it to bring a
 * running app forward; a second lord-web for the same profile would too. 0, or -1 for a bad id or a short buffer. */
#define WEBREG_SHOW_PATH  "/org/lordos/WebApp1"
#define WEBREG_SHOW_IFACE "org.lordos.WebApp1"
int  webreg_bus_name(const char *app, const char *profile, char *out, size_t n);

/* ---- lord-web --probe's answers (docs/WEBAPPS.md, "Adding an app from an address") ---- */
typedef struct {
    int  ok, manifest;
    char name[WEBREG_NAME_MAX + 1];
    char start_url[WEBREG_URL_MAX + 1], scope[WEBREG_URL_MAX + 1], origin[WEBREG_URL_MAX + 1];
    char theme_color[8];
    /* the icons --probe-icon tries, best first (the first that is really a PNG or an SVG is kept); icon_url[0] ""
     * when none */
    char icon_url[WEBREG_PROBE_ICONS][WEBREG_URL_MAX + 1];
    int  icons;
    char error[48];                     /* {"ok":false,"error":"web.probe.…"}: the runtime's code, or "" */
} WebProbe;
/* The --probe line: { ok, name, startUrl, scope, origin, themeColor, icons: [{ src, sizes, type, purpose }],
 * manifest }. The page wrote most of it, so it is made safe here: a name with control characters is cleaned and cut,
 * an unusable one becomes the host; a scope that does not fit startUrl becomes startUrl's folder; the origin is
 * startUrl's. The icons, https: only, ranked: PNGs (the largest up to 512 px, else the smallest above), then SVGs,
 * then the same two for icons that are only "maskable"; a "monochrome"-only icon is never taken. An icon is a PNG or
 * an SVG by its type ("image/png", "image/svg+xml" or "image/svg") or, without one, by its extension; an address that
 * ends in another image's extension (.webp, .ico, .jpg, …) is skipped whatever its type says (a site may label a WebP
 * "image/png"). At most WEBREG_PROBE_ICONS, for --probe-icon to try in that order.
 * 0 when it is a usable answer (ok true and a valid startUrl); -1 otherwise, with p->error set to the runtime's code
 * when it answered {"ok":false,"error":"web.probe.<code>"} with one of the codes it documents. */
int  webreg_probe_parse(const char *line, size_t len, WebProbe *p);
/* 1 when code is one of the probe's documented error codes (web.probe.request, .load, .tls, .notHttps, .page,
 * .timeout, .iconType, .iconTooBig). */
int  webreg_probe_code_ok(const char *code);
/* The --probe-icon header line: {"ok":true,"type":"image/png"|"image/svg+xml","size":N} (1 ≤ N ≤ 1 MB).
 * 1 an icon of *size bytes follows (*svg set for an SVG); 0 the runtime refused ({"ok":false,"error":…}, the code
 * into err when it is a documented one); -1 not that line. */
int  webreg_icon_header(const char *line, size_t len, size_t *size, int *svg, char *err, size_t en);
/* Is it a PNG (signature, IHDR, 1..4096 px) or an SVG (an <svg> element, no script), at most WEBREG_ICON_BYTES?
 * 1 PNG, 2 SVG, 0 neither. */
int  webreg_icon_kind(const unsigned char *b, size_t n);

/* ---- files ---- */
/* A regular file opened without following a link, at most max bytes (malloc'd, NUL-terminated). NULL if not. */
char *webreg_read_file(const char *path, size_t max, size_t *len);
/* Writes path atomically (a .tmp beside it, fsync, rename), mode 0600. 0 ok. */
int  webreg_write_file(const char *path, const void *data, size_t len);

#endif
