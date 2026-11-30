/* themecat.c — the desktop styles catalog, checked (see themecat.h). */
#include "themecat.h"
#include "../doc/wire.h"
#include "../pkg/crypto.h"
#include "../sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); } while (0)

/* ---- the signature ---- */

static int b64v(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int tc_sig_verify(const uint8_t *cat, size_t n, const char *sig, size_t sn, const uint8_t pub[32]) {
    if (!cat || !sig || !pub || n == 0 || n > TC_CATALOG_MAX || sn > TC_SIG_MAX) return -1;
    while (sn && (sig[sn - 1] == '\n' || sig[sn - 1] == '\r')) sn--;
    if (sn != 88 || sig[86] != '=' || sig[87] != '=') return -1;      /* 64 bytes = 86 characters and "==" */
    uint8_t raw[66];
    size_t o = 0;
    for (size_t i = 0; i < 88; i += 4) {
        int v[4];
        for (int k = 0; k < 4; k++) {
            unsigned char c = (unsigned char)sig[i + (size_t)k];
            v[k] = c == '=' && i == 84 && k >= 2 ? 0 : b64v(c);
            if (v[k] < 0) return -1;
        }
        uint32_t t = (uint32_t)v[0] << 18 | (uint32_t)v[1] << 12 | (uint32_t)v[2] << 6 | (uint32_t)v[3];
        raw[o++] = (uint8_t)(t >> 16);
        raw[o++] = (uint8_t)(t >> 8);
        raw[o++] = (uint8_t)t;
    }
    if (raw[64] || raw[65]) return -1;                 /* the padding's bits must be zero */
    return ed25519_verify(pub, raw, cat, n) == 1 ? 0 : -1;
}

/* ---- small pattern checks (the schema's regular expressions, written out) ---- */

static int lower(char c) { return c >= 'a' && c <= 'z'; }
static int digit(char c) { return c >= '0' && c <= '9'; }
static int alnum(char c) { return lower(c) || digit(c) || (c >= 'A' && c <= 'Z'); }

int tc_id_ok(const char *id) {
    size_t n = id ? strlen(id) : 0;
    if (n < 1 || n > TC_ID_MAX || !lower(id[0])) return 0;
    for (size_t i = 1; i < n; i++) if (!lower(id[i]) && !digit(id[i]) && id[i] != '_' && id[i] != '-') return 0;
    return 1;
}

/* [a-z][a-z0-9-]{0,max-1} */
static int slug_ok(const char *s, size_t max) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > max || !lower(s[0])) return 0;
    for (size_t i = 1; i < n; i++) if (!lower(s[i]) && !digit(s[i]) && s[i] != '-') return 0;
    return 1;
}

static int hex64_ok(const char *s) {
    if (!s || strlen(s) != 64) return 0;
    for (int i = 0; i < 64; i++) if (!digit(s[i]) && !(s[i] >= 'a' && s[i] <= 'f')) return 0;
    return 1;
}

/* digits; returns the pointer after them or NULL when there are none */
static const char *digits(const char *p) {
    if (!digit(*p)) return NULL;
    while (digit(*p)) p++;
    return p;
}

/* ^[0-9]+(\.[0-9]+){min_dots,max_dots} then the end or a stop character */
static const char *dotted(const char *p, int min_dots, int max_dots) {
    if (!(p = digits(p))) return NULL;
    int dots = 0;
    while (*p == '.' && dots < max_dots) {
        const char *q = digits(p + 1);
        if (!q) return NULL;
        p = q;
        dots++;
    }
    return dots >= min_dots ? p : NULL;
}

/* -x or +x: [0-9A-Za-z.]{1,20} */
static const char *suffix(const char *p, char lead) {
    if (*p != lead) return p;
    p++;
    size_t n = 0;
    while (alnum(*p) || *p == '.') { p++; n++; }
    return n >= 1 && n <= 20 ? p : NULL;
}

static int version_ok(const char *v) {
    if (!v || strlen(v) > 40) return 0;
    const char *p = dotted(v, 0, 5);
    if (p) p = suffix(p, '-');
    if (p) p = suffix(p, '+');
    return p && !*p;
}

static int lordos_version_ok(const char *v) {
    const char *p = v && strlen(v) < 48 ? dotted(v, 1, 5) : NULL;
    return p && !*p;
}

/* ^[A-Za-z0-9.+-]+( (OR|AND|WITH) [A-Za-z0-9.+-]+){0,3}$ */
static int license_ok(const char *s) {
    if (!s || strlen(s) > 120) return 0;
    const char *p = s;
    for (int part = 0; part < 4; part++) {
        size_t n = 0;
        while (alnum(*p) || *p == '.' || *p == '+' || *p == '-') { p++; n++; }
        if (!n) return 0;
        if (!*p) return 1;
        if (part == 3) return 0;
        if (!strncmp(p, " OR ", 4)) p += 4;
        else if (!strncmp(p, " AND ", 5)) p += 5;
        else if (!strncmp(p, " WITH ", 6)) p += 6;
        else return 0;
    }
    return 0;
}

/* UTF-8 text of 1..max code points with no control (C0, DEL, C1) or bidi-override character (U+202A–U+202E,
 * U+2066–U+2069). The JSON reader already refused invalid UTF-8 escapes; this checks the bytes again. */
static int text_ok(const char *s, size_t max) {
    if (!s || !*s) return 0;
    size_t cps = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t cp;
        int len;
        if (p[0] < 0x80) { cp = p[0]; len = 1; }
        else if ((p[0] & 0xe0) == 0xc0) { cp = p[0] & 0x1f; len = 2; }
        else if ((p[0] & 0xf0) == 0xe0) { cp = p[0] & 0x0f; len = 3; }
        else if ((p[0] & 0xf8) == 0xf0) { cp = p[0] & 0x07; len = 4; }
        else return 0;
        for (int k = 1; k < len; k++) {
            if ((p[k] & 0xc0) != 0x80) return 0;
            cp = cp << 6 | (p[k] & 0x3f);
        }
        if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10ffff))) return 0;
        if (cp >= 0xd800 && cp <= 0xdfff) return 0;
        if (cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return 0;
        if ((cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069)) return 0;
        p += len;
        if (++cps > max) return 0;
    }
    return 1;
}

static const char *const LANGS[] = { "en", "es", "pt", "fr", "it", "lt", "id", "ja", "de", "hi", "ms", "bn", "zh-Hans",
    "zh-Hant", "uk", "pl", "ar", "vi", "sv", "el", "nl", "tr", "hu", "fa", "ru", "ro", "fi", "ur", "bg", "ko", "th", "az",
    "ca", "fil", "sw", NULL };

static int lang_ok(const char *k) {
    for (int i = 0; LANGS[i]; i++) if (!strcmp(k, LANGS[i])) return 1;
    return 0;
}

/* an integer in [lo, hi] */
static int int_ok(const JVal *v, double lo, double hi) {
    return v && v->type == J_NUM && v->num >= lo && v->num <= hi && v->num == (double)(long long)v->num;
}

/* key is one of keys (NULL-terminated). Forward compatibility (0.8.9.6.3): a reader ignores a field it doesn't know
 * in any object of the catalog (and a language it doesn't know in a text), so a catalog published with a newer
 * additive field still verifies on an older LordOS; an incompatible change bumps "format", which stays a hard break.
 * Ignored means neither checked nor kept: tc_clean_json hands JavaScript known fields and languages only. The catalog
 * is Ed25519-signed with the release key and its sequence and expiry are checked, and every limit (its size, the
 * parser's depth and counts) still holds for what is ignored. */
static int known_key(const char *k, const char *const *keys) {
    for (int i = 0; keys[i]; i++) if (!strcmp(k, keys[i])) return 1;
    return 0;
}

/* {lang: text} with en, es and pt; a language this LordOS doesn't know is ignored */
static int texts_ok(const JVal *v, size_t max, char *why, size_t why_n, const char *where) {
    if (!v || v->type != J_OBJ) { WHY("%s: must be an object", where); return 0; }
    for (const JVal *k = v->kid; k; k = k->next) {
        if (!lang_ok(k->key)) continue;
        if (k->type != J_STR || !text_ok(k->str, max)) { WHY("%s.%s: bad text", where, k->key); return 0; }
    }
    if (!json_get(v, "en") || !json_get(v, "es") || !json_get(v, "pt")) { WHY("%s: needs en, es and pt", where); return 0; }
    return 1;
}

/* {lang: [1..5 texts of ≤90]} with en, es and pt, the same count in every language it knows */
static int points_ok(const JVal *v, char *why, size_t why_n, const char *where) {
    if (!v || v->type != J_OBJ) { WHY("%s: must be an object", where); return 0; }
    long count = -1;
    for (const JVal *k = v->kid; k; k = k->next) {
        if (!lang_ok(k->key)) continue;
        if (k->type != J_ARR || k->len < 1 || k->len > 5) { WHY("%s.%s: 1 to 5 lines", where, k->key); return 0; }
        for (const JVal *x = k->kid; x; x = x->next)
            if (x->type != J_STR || !text_ok(x->str, 90)) { WHY("%s.%s: bad line", where, k->key); return 0; }
        if (count >= 0 && (long)k->len != count) { WHY("%s: not the same number of lines in every language", where); return 0; }
        count = (long)k->len;
    }
    if (!json_get(v, "en") || !json_get(v, "es") || !json_get(v, "pt")) { WHY("%s: needs en, es and pt", where); return 0; }
    return 1;
}

long long tc_time(const char *s) {
    if (!s || strlen(s) != 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':' || s[19] != 'Z') return -1;
    static const int pos[] = { 0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 17, 18 };
    for (size_t i = 0; i < sizeof pos / sizeof pos[0]; i++) if (!digit(s[pos[i]])) return -1;
    int y = atoi(s), mo = (s[5] - '0') * 10 + s[6] - '0', d = (s[8] - '0') * 10 + s[9] - '0';
    int h = (s[11] - '0') * 10 + s[12] - '0', mi = (s[14] - '0') * 10 + s[15] - '0', se = (s[17] - '0') * 10 + s[18] - '0';
    if (y < 2000 || y > 2099 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 59) return -1;
    struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = se };
    time_t t = timegm(&tm);
    struct tm back;
    if (t == (time_t)-1 || !gmtime_r(&t, &back) || back.tm_mday != d) return -1;     /* 2026-02-31 */
    return (long long)t;
}

/* "https://github.com/lordbasex/LordOS-themes-<repo>/" + [A-Za-z0-9._/@+-]+, ≤ 300 */
static int repo_url_ok(const char *u, int official) {
    char head[80];
    snprintf(head, sizeof head, "https://github.com/lordbasex/LordOS-themes-%s/", official ? "official" : "community");
    size_t h = strlen(head), n = u ? strlen(u) : 0;
    if (n <= h || n > TC_URL_MAX || strncmp(u, head, h)) return 0;
    for (size_t i = h; i < n; i++) {
        char c = u[i];
        if (!alnum(c) && c != '.' && c != '_' && c != '/' && c != '@' && c != '+' && c != '-') return 0;
    }
    return !strstr(u + h, "..");
}

/* raw.githubusercontent.com/lordbasex/LordOS-themes-<repo>/<40 hex>/<folder>/screenshots/<which>.(png|jpg) */
static int shot_url_ok(const char *u, int official, const char *which) {
    char head[96];
    snprintf(head, sizeof head, "https://raw.githubusercontent.com/lordbasex/LordOS-themes-%s/", official ? "official" : "community");
    size_t h = strlen(head), n = u ? strlen(u) : 0;
    if (n <= h || n > TC_URL_MAX || strncmp(u, head, h)) return 0;
    const char *p = u + h;
    for (int i = 0; i < 40; i++) if (!digit(p[i]) && !(p[i] >= 'a' && p[i] <= 'f')) return 0;
    p += 40;
    if (*p++ != '/') return 0;
    size_t f = 0;
    while (lower(p[f]) || digit(p[f]) || p[f] == '_' || p[f] == '-') f++;
    if (!f) return 0;
    p += f;
    char tail[48];
    snprintf(tail, sizeof tail, "/screenshots/%s.", which);
    if (strncmp(p, tail, strlen(tail))) return 0;
    p += strlen(tail);
    return !strcmp(p, "png") || !strcmp(p, "jpg");
}

/* exactly https://github.com/lordbasex/LordOS-themes-community/releases/download/<id>-<version>/<id>-<version>.zip (the
 * community repository's release tags have no "v") */
static int zip_url_ok(const char *u, const char *id, const char *version) {
    char want[TC_URL_MAX + 64];
    int w = snprintf(want, sizeof want, "https://github.com/lordbasex/LordOS-themes-community/releases/download/%s-%s/%s-%s.zip",
                     id, version, id, version);
    if (w < 0 || (size_t)w >= sizeof want || (size_t)w > TC_URL_MAX) return 0;
    /* the version's characters in a URL: [0-9A-Za-z.+-] only (the schema's pattern) */
    for (const char *p = version; *p; p++) if (!alnum(*p) && *p != '.' && *p != '+' && *p != '-') return 0;
    return u && !strcmp(u, want);
}

/* {url, size, sha256} */
static int file_ok(const JVal *v, TcFile *f, uint32_t min, uint32_t max, char *why, size_t why_n, const char *where) {
    if (!v || v->type != J_OBJ) { WHY("%s: must be an object", where); return 0; }
    const char *url = json_str(v, "url"), *sha = json_str(v, "sha256");
    const JVal *size = json_get(v, "size");
    if (!url || strlen(url) > TC_URL_MAX) { WHY("%s.url: missing or too long", where); return 0; }
    if (!int_ok(size, min, max)) { WHY("%s.size: out of range", where); return 0; }
    if (!hex64_ok(sha)) { WHY("%s.sha256: not a SHA-256", where); return 0; }
    f->have = 1;
    snprintf(f->url, sizeof f->url, "%s", url);
    f->size = (uint32_t)size->num;
    memcpy(f->sha256, sha, 65);
    return 1;
}

static const char *const SKETCH[] = { "menubar", "dock", "taskbar", "rail", "pills", "frame", NULL };

/* a style's fields JavaScript gets as they are (all checked by theme_ok); shots and zip are reduced, gallery left out,
 * any other field ignored */
static const char *const THEME_PLAIN[] = { "id", "name", "official", "author", "organization", "license", "version",
    "minLordOS", "categories", "description", "points", "wallpaper", "sketch", "repo", NULL };

static int theme_ok(const JVal *t, const JVal *cats, TcTheme *out, char *why, size_t why_n, int idx) {
    char where[48];
    snprintf(where, sizeof where, "themes[%d]", idx);
    if (!t || t->type != J_OBJ) { WHY("%s: must be an object", where); return 0; }
    const char *id = json_str(t, "id");
    if (!tc_id_ok(id)) { WHY("%s.id: bad id", where); return 0; }
    snprintf(where, sizeof where, "theme %s", id);
    const JVal *off = json_get(t, "official");
    if (!off || off->type != J_BOOL) { WHY("%s.official: must be true or false", where); return 0; }
    int official = off->num != 0;
    const char *name = json_str(t, "name"), *author = json_str(t, "author"), *org = json_str(t, "organization");
    if (!text_ok(name, 80)) { WHY("%s.name: bad text", where); return 0; }
    if (!text_ok(author, 80)) { WHY("%s.author: bad text", where); return 0; }
    if (json_get(t, "organization") && !text_ok(org, 60)) { WHY("%s.organization: bad text", where); return 0; }
    if (!license_ok(json_str(t, "license"))) { WHY("%s.license: not an SPDX expression", where); return 0; }
    const char *ver = json_str(t, "version"), *minl = json_str(t, "minLordOS");
    if (!version_ok(ver)) { WHY("%s.version: bad version", where); return 0; }
    if (!lordos_version_ok(minl)) { WHY("%s.minLordOS: bad version", where); return 0; }
    const JVal *tc = json_get(t, "categories");
    if (!tc || tc->type != J_ARR || tc->len < 1 || tc->len > 6) { WHY("%s.categories: 1 to 6", where); return 0; }
    for (const JVal *c = tc->kid; c; c = c->next) {
        if (c->type != J_STR || !slug_ok(c->str, 32)) { WHY("%s.categories: bad id", where); return 0; }
        for (const JVal *d = tc->kid; d != c; d = d->next) if (!strcmp(d->str, c->str)) { WHY("%s.categories: twice", where); return 0; }
        int known = 0;
        for (const JVal *k = cats->kid; k && !known; k = k->next) known = !strcmp(json_str(k, "id"), c->str);
        if (!known) { WHY("%s.categories: unknown \"%.32s\"", where, c->str); return 0; }
    }
    if (!texts_ok(json_get(t, "description"), 280, why, why_n, where)) return 0;
    if (!points_ok(json_get(t, "points"), why, why_n, where)) return 0;
    const JVal *wp = json_get(t, "wallpaper");
    if (wp && (wp->type != J_STR || !slug_ok(wp->str, 48))) { WHY("%s.wallpaper: bad id", where); return 0; }
    const JVal *sk = json_get(t, "sketch");
    if (sk) {
        if (sk->type != J_ARR || sk->len > 6) { WHY("%s.sketch: at most 6", where); return 0; }
        for (const JVal *x = sk->kid; x; x = x->next) {
            int known = 0;
            for (int i = 0; x->type == J_STR && SKETCH[i] && !known; i++) known = !strcmp(x->str, SKETCH[i]);
            if (!known) { WHY("%s.sketch: unknown part", where); return 0; }
            for (const JVal *d = sk->kid; d != x; d = d->next) if (!strcmp(d->str, x->str)) { WHY("%s.sketch: twice", where); return 0; }
        }
    }
    const char *repo = json_str(t, "repo");
    if (!repo_url_ok(repo, official)) { WHY("%s.repo: not in %s", where, official ? "LordOS-themes-official" : "LordOS-themes-community"); return 0; }
    memset(out, 0, sizeof *out);
    snprintf(out->id, sizeof out->id, "%s", id);
    snprintf(out->version, sizeof out->version, "%s", ver);
    snprintf(out->min_lordos, sizeof out->min_lordos, "%s", minl);
    out->official = official;
    const JVal *shots = json_get(t, "shots");
    static const char *const shot_keys[] = { "dark", "light", NULL };
    if (!shots || shots->type != J_OBJ) { WHY("%s.shots: must be an object", where); return 0; }
    for (int k = 0; k < 2; k++) {
        const JVal *s = json_get(shots, shot_keys[k]);
        if (!s) continue;
        char w2[64];
        snprintf(w2, sizeof w2, "%s.shots.%s", where, shot_keys[k]);
        if (!file_ok(s, &out->shot[k], 1, TC_SHOT_MAX, why, why_n, w2)) return 0;
        if (!shot_url_ok(out->shot[k].url, official, shot_keys[k])) { WHY("%s.url: not a pinned screenshot in its repository", w2); return 0; }
    }
    /* (0.8.9.6.3, additive) the gallery: up to TC_GALLERY_MAX more pictures per mode for lordos.org/themes/, each
     * screenshots/<mode>-<n>.(png|jpg) with n counting from 1 in order, checked like a shot. Not kept: Appearance shows
     * the two shots, and the cleaned copy for JavaScript leaves the gallery out. */
    const JVal *gal = json_get(t, "gallery");
    if (gal) {
        if (gal->type != J_OBJ) { WHY("%s.gallery: must be an object", where); return 0; }
        for (int k = 0; k < 2; k++) {
            const JVal *list = json_get(gal, shot_keys[k]);
            if (!list) continue;
            if (list->type != J_ARR || list->len > TC_GALLERY_MAX) { WHY("%s.gallery.%s: must be a list of at most %d", where, shot_keys[k], TC_GALLERY_MAX); return 0; }
            int i = 0;
            for (const JVal *s = list->kid; s; s = s->next, i++) {
                TcFile f;
                char w2[96], which[24];
                snprintf(w2, sizeof w2, "%s.gallery.%s[%d]", where, shot_keys[k], i);
                snprintf(which, sizeof which, "%s-%d", shot_keys[k], i + 1);
                if (!file_ok(s, &f, 1, TC_SHOT_MAX, why, why_n, w2)) return 0;
                if (!shot_url_ok(f.url, official, which)) { WHY("%s.url: not its pinned screenshots/%s picture", w2, which); return 0; }
            }
        }
    }
    const JVal *zip = json_get(t, "zip");
    if (official && zip) { WHY("%s.zip: an official style comes with LordOS", where); return 0; }
    if (!official) {
        if (!zip) { WHY("%s.zip: a community style needs one", where); return 0; }
        char w2[64];
        snprintf(w2, sizeof w2, "%s.zip", where);
        if (!file_ok(zip, &out->zip, TC_ZIP_MIN, TC_ZIP_MAX, why, why_n, w2)) return 0;
        if (!zip_url_ok(out->zip.url, id, ver)) { WHY("%s.url: not its release asset", w2); return 0; }
    }
    return 1;
}

int tc_parse(const char *text, size_t n, TcCatalog *out, char *why, size_t why_n) {
    memset(out, 0, sizeof *out);
    if (!text || !n || n > TC_CATALOG_MAX) { WHY("size: empty or over %u bytes", TC_CATALOG_MAX); return -1; }
    if (memchr(text, 0, n)) { WHY("a NUL byte"); return -1; }
    JDoc d;
    char err[96];
    if (json_parse(text, n, &d, err, sizeof err)) { WHY("not JSON: %s", err); return -1; }
    int ok = 0;
    const JVal *r = d.root;
    const JVal *cats, *themes, *rev, *seq;
    long long up, ex;
    if (!r || r->type != J_OBJ) { WHY("not an object"); goto done; }
    /* the hard break: a catalog of another format (an incompatible change) is refused whole */
    if (!int_ok(json_get(r, "format"), 1, 1)) { WHY("format: must be 1"); goto done; }
    if (!json_str(r, "kind") || strcmp(json_str(r, "kind"), "lordos-themes-catalog")) { WHY("kind: not a desktop styles catalog"); goto done; }
    seq = json_get(r, "sequence");
    if (!int_ok(seq, 1, 4294967295.0)) { WHY("sequence: out of range"); goto done; }
    up = tc_time(json_str(r, "updated"));
    ex = tc_time(json_str(r, "expires"));
    if (up < 0 || ex < 0) { WHY("updated/expires: not a UTC time"); goto done; }
    if (ex <= up) { WHY("expires: not after updated"); goto done; }
    cats = json_get(r, "categories");
    if (!cats || cats->type != J_ARR || cats->len < 1 || cats->len > TC_CATS_MAX) { WHY("categories: 1 to %d", TC_CATS_MAX); goto done; }
    for (const JVal *c = cats->kid; c; c = c->next) {
        if (c->type != J_OBJ) { WHY("categories: must be objects"); goto done; }
        const char *id = json_str(c, "id");
        if (!slug_ok(id, 32)) { WHY("categories: bad id"); goto done; }
        for (const JVal *e = cats->kid; e != c; e = e->next) if (!strcmp(json_str(e, "id"), id)) { WHY("categories: %s twice", id); goto done; }
        if (!texts_ok(json_get(c, "name"), 40, why, why_n, "categories.name")) goto done;
    }
    themes = json_get(r, "themes");
    if (!themes || themes->type != J_ARR || themes->len < 1 || themes->len > TC_THEMES_MAX) { WHY("themes: 1 to %d", TC_THEMES_MAX); goto done; }
    {
        int i = 0, seen_community = 0;
        for (const JVal *t = themes->kid; t; t = t->next, i++) {
            if (!theme_ok(t, cats, &out->themes[i], why, why_n, i)) goto done;
            for (int k = 0; k < i; k++) if (!strcmp(out->themes[k].id, out->themes[i].id)) { WHY("themes: %s twice", out->themes[i].id); goto done; }
            /* the order: the official styles first, then the community ones by id */
            if (out->themes[i].official && seen_community) { WHY("themes: an official style after a community one"); goto done; }
            if (!out->themes[i].official) {
                if (seen_community && strcmp(out->themes[i - 1].id, out->themes[i].id) > 0) { WHY("themes: the community styles not in id order"); goto done; }
                seen_community = 1;
            }
        }
        out->nthemes = i;
    }
    rev = json_get(r, "revoked");
    if (rev) {
        if (rev->type != J_ARR || rev->len > TC_REVOKED_MAX) { WHY("revoked: at most %d", TC_REVOKED_MAX); goto done; }
        int i = 0;
        for (const JVal *v = rev->kid; v; v = v->next, i++) {
            static const char *const reasons[] = { "security", "broken", "license", "author-request", NULL };
            if (v->type != J_OBJ) { WHY("revoked: must be objects"); goto done; }
            const char *id = json_str(v, "id"), *sha = json_str(v, "sha256"), *why_r = json_str(v, "reason");
            int known = 0;
            for (int k = 0; why_r && reasons[k] && !known; k++) known = !strcmp(why_r, reasons[k]);
            if (!tc_id_ok(id) || !hex64_ok(sha) || !known) { WHY("revoked[%d]: bad entry", i); goto done; }
            snprintf(out->revoked[i].id, sizeof out->revoked[i].id, "%s", id);
            memcpy(out->revoked[i].sha256, sha, 65);
            snprintf(out->revoked[i].reason, sizeof out->revoked[i].reason, "%s", why_r);
            for (int k = 0; k < out->nthemes; k++)
                if (out->themes[k].zip.have && !strcmp(out->themes[k].zip.sha256, sha)) { WHY("revoked: %s is still listed", id); goto done; }
        }
        out->nrevoked = i;
    }
    out->sequence = (uint32_t)seq->num;
    out->updated = up;
    out->expires = ex;
    out->ncats = (int)cats->len;
    ok = 1;
done:
    json_free(&d);
    if (!ok) memset(out, 0, sizeof *out);
    return ok ? 0 : -1;
}

int tc_accept(const TcCatalog *c, const char *sha, const TcState *prev) {
    if (!prev || !prev->sequence) return 0;
    if (c->sequence > prev->sequence) return 0;
    if (c->sequence < prev->sequence) return -1;
    return sha && !strcmp(sha, prev->sha256) ? 0 : -2;
}

const TcTheme *tc_find(const TcCatalog *c, const char *id) {
    for (int i = 0; c && id && i < c->nthemes; i++) if (!strcmp(c->themes[i].id, id)) return &c->themes[i];
    return NULL;
}

int tc_revoked(const TcCatalog *c, const char *id, const char *sha) {
    for (int i = 0; c && id && i < c->nrevoked; i++)
        if (!strcmp(c->revoked[i].id, id) && (!sha || !*sha || !strcmp(c->revoked[i].sha256, sha))) return 1;
    return 0;
}

int tc_version_cmp(const char *a, const char *b) {
    const char *p = a ? a : "", *q = b ? b : "";
    for (;;) {
        int ea = !digit(*p), eb = !digit(*q);
        if (ea && eb) return 0;
        unsigned long long x = 0, y = 0;
        while (digit(*p)) { if (x < 100000000ull) x = x * 10 + (unsigned)(*p - '0'); p++; }
        while (digit(*q)) { if (y < 100000000ull) y = y * 10 + (unsigned)(*q - '0'); q++; }
        if (x != y) return x < y ? -1 : 1;
        if (*p == '.') p++;
        if (*q == '.') q++;
    }
}

/* ---- the copy for JavaScript ---- */

/* a validated value: strings, booleans, numbers, arrays and objects of them */
static void emit(JBuf *b, const JVal *v) {
    switch (v->type) {
    case J_STR: jb_str(b, v->str); break;
    case J_NUM: jb_num(b, v->num); break;
    case J_BOOL: jb_raw(b, v->num ? "true" : "false"); break;
    case J_ARR:
        jb_raw(b, "[");
        for (const JVal *x = v->kid; x; x = x->next) { if (x != v->kid) jb_raw(b, ","); emit(b, x); }
        jb_raw(b, "]");
        break;
    case J_OBJ:
        jb_raw(b, "{");
        for (const JVal *x = v->kid; x; x = x->next) { if (x != v->kid) jb_raw(b, ","); jb_str(b, x->key); jb_raw(b, ":"); emit(b, x); }
        jb_raw(b, "}");
        break;
    default: jb_raw(b, "null");
    }
}

/* {lang: ...} with the languages this LordOS knows only (texts_ok/points_ok checked those; the reader refuses a key
 * twice, so each is the value checked) */
static void emit_langs(JBuf *b, const JVal *v) {
    jb_raw(b, "{");
    int first = 1;
    for (const JVal *x = v->kid; x; x = x->next) {
        if (!lang_ok(x->key)) continue;
        if (!first) jb_raw(b, ",");
        first = 0;
        jb_str(b, x->key);
        jb_raw(b, ":");
        emit(b, x);
    }
    jb_raw(b, "}");
}

char *tc_clean_json(const char *text, size_t n, const TcCatalog *c, long long now, const char *lordos) {
    JDoc d;
    if (!text || !c || json_parse(text, n, &d, NULL, 0)) return NULL;
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"sequence\":%u,\"updated\":", c->sequence);
    jb_str(&b, json_str(d.root, "updated"));
    jb_raw(&b, ",\"expires\":");
    jb_str(&b, json_str(d.root, "expires"));
    jb_printf(&b, ",\"expired\":%s,\"categories\":[", now > c->expires ? "true" : "false");
    for (const JVal *k = json_get(d.root, "categories")->kid; k; k = k->next) {
        if (k != json_get(d.root, "categories")->kid) jb_raw(&b, ",");
        jb_raw(&b, "{\"id\":");
        jb_str(&b, json_str(k, "id"));
        jb_raw(&b, ",\"name\":");
        emit_langs(&b, json_get(k, "name"));
        jb_raw(&b, "}");
    }
    jb_raw(&b, "]");
    jb_raw(&b, ",\"themes\":[");
    int i = 0;
    for (const JVal *t = json_get(d.root, "themes")->kid; t; t = t->next, i++) {
        const TcTheme *th = &c->themes[i];
        if (i) jb_raw(&b, ",");
        jb_raw(&b, "{");
        int first = 1;
        for (const JVal *x = t->kid; x; x = x->next) {
            if (!known_key(x->key, THEME_PLAIN)) continue;     /* shots, zip and gallery below; unknown ones never */
            if (!first) jb_raw(&b, ",");
            first = 0;
            jb_str(&b, x->key);
            jb_raw(&b, ":");
            if (!strcmp(x->key, "description") || !strcmp(x->key, "points")) emit_langs(&b, x);
            else emit(&b, x);
        }
        jb_printf(&b, ",\"shots\":{\"dark\":%s,\"light\":%s}", th->shot[0].have ? "true" : "false", th->shot[1].have ? "true" : "false");
        if (th->zip.have) jb_printf(&b, ",\"zip\":{\"size\":%u,\"sha256\":\"%s\"}", th->zip.size, th->zip.sha256);
        jb_printf(&b, ",\"compatible\":%s}", !lordos || !*lordos || tc_version_cmp(th->min_lordos, lordos) <= 0 ? "true" : "false");
    }
    jb_raw(&b, "],\"revoked\":[");
    for (int k = 0; k < c->nrevoked; k++)
        jb_printf(&b, "%s{\"id\":\"%s\",\"sha256\":\"%s\",\"reason\":\"%s\"}", k ? "," : "", c->revoked[k].id, c->revoked[k].sha256, c->revoked[k].reason);
    jb_raw(&b, "]}");
    json_free(&d);
    if (b.oom || !b.p) { jb_free(&b); return NULL; }
    return b.p;
}

/* ---- state.json ---- */

int tc_state_parse(const char *text, size_t n, TcState *s) {
    memset(s, 0, sizeof *s);
    JDoc d;
    if (!text || json_parse(text, n, &d, NULL, 0)) return -1;
    const JVal *seq = json_get(d.root, "sequence");
    const char *sha = json_str(d.root, "sha256");
    const JVal *ck = json_get(d.root, "checked");
    int ok = d.root && d.root->type == J_OBJ && d.root->len == (ck ? 3u : 2u) && int_ok(seq, 1, 4294967295.0) && hex64_ok(sha) &&
             (!ck || int_ok(ck, 0, 1e11));
    if (ok) { s->sequence = (uint32_t)seq->num; memcpy(s->sha256, sha, 65); s->checked = ck ? (long long)ck->num : 0; }
    json_free(&d);
    return ok ? 0 : -1;
}

size_t tc_state_format(const TcState *s, char *out, size_t n) {
    if (!s->sequence || !hex64_ok(s->sha256)) return 0;
    int w = snprintf(out, n, "{\"sequence\":%u,\"sha256\":\"%s\",\"checked\":%lld}\n", s->sequence, s->sha256,
                     s->checked > 0 && s->checked < 100000000000LL ? s->checked : 0);
    return w > 0 && (size_t)w < n ? (size_t)w : 0;
}
