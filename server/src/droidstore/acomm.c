/* acomm.c — the "Comerciales" list, checked, and the install decision (see acomm.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "acomm.h"
#include "apk.h"
#include "fdindex.h"
#include "../pkg/crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* the list's SDK is the one whose signer lord-fdroid --apk-verify reads: they move together */
_Static_assert(AC_SDK == APK_SDK, "acomm.h AC_SDK and apk.h APK_SDK differ");

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); } while (0)

const char *ac_arch(void) {
#if defined(__x86_64__)
    return "amd64";
#elif defined(__aarch64__)
    return "arm64";
#else
    return NULL;
#endif
}

static int arch_ok(const char *a) { return a && (!strcmp(a, "amd64") || !strcmp(a, "arm64")); }

int ac_list_path(const char *arch, int sig, char *out, size_t n) {
    if (!arch_ok(arch)) return -1;
    int k = snprintf(out, n, "/android/commercial-%s.json%s", arch, sig ? ".sig" : "");
    return k > 0 && (size_t)k < n ? 0 : -1;
}

/* ---- the signature (the same form as the styles catalog's, themecat.c tc_sig_verify; its own size cap) ---- */

static int b64v(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int ac_sig_verify(const uint8_t *text, size_t n, const char *sig, size_t sn, const uint8_t pub[32]) {
    if (!text || !sig || !pub || n == 0 || n > AC_LIST_MAX || sn > AC_SIG_MAX) return -1;
    while (sn && (sig[sn - 1] == '\n' || sig[sn - 1] == '\r')) sn--;
    if (sn != 88 || sig[86] != '=' || sig[87] != '=') return -1;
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
    if (raw[64] || raw[65]) return -1;
    return ed25519_verify(pub, raw, text, n) == 1 ? 0 : -1;
}

/* ---- field grammars ---- */

static int lower(char c) { return c >= 'a' && c <= 'z'; }
static int digit(char c) { return c >= '0' && c <= '9'; }

static int hex64_ok(const char *s) {
    if (!s || strlen(s) != 64) return 0;
    for (int i = 0; i < 64; i++) if (!digit(s[i]) && !(s[i] >= 'a' && s[i] <= 'f')) return 0;
    return 1;
}

static int id_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 24 || !lower(s[0])) return 0;
    for (size_t i = 1; i < n; i++) if (!lower(s[i]) && !digit(s[i])) return 0;
    return 1;
}

/* an invisible or line-breaking character a one-line text never needs: line and paragraph separators, zero-width space /
 * joiners, word joiner and invisible operators, BOM, interlinear annotation, tag characters, the Hangul fillers */
static int invisible(uint32_t cp) {
    return cp == 0x2028 || cp == 0x2029 || (cp >= 0x200b && cp <= 0x200d) || (cp >= 0x2060 && cp <= 0x2064) || cp == 0xfeff ||
           (cp >= 0xfff9 && cp <= 0xfffb) || (cp >= 0xe0000 && cp <= 0xe007f) || cp == 0x115f || cp == 0x3164;
}

/* UTF-8 of 1..max code points, no control (C0, DEL, C1), bidi-override / isolate / mark or invisible character */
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
        if ((cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0x200e || cp == 0x200f || cp == 0x061c) return 0;
        if (invisible(cp)) return 0;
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

/* a segment of n bytes is "." or ".." */
static int dot_segment(const char *s, size_t n) { return (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.'); }

static int is_pchar(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-._~!$&'()*+,;=:@", c) != NULL;
}

int ac_build_path(const char *tmpl, const char *const *caps, int ncaps, char *out, size_t n) {
    if (!tmpl || !out || n < 2) return -1;
    size_t o = 0;
    for (const char *p = tmpl; *p;) {
        if (p[0] == '{' && p[1] == '{' && (p[2] == '1' || p[2] == '2') && p[3] == '}' && p[4] == '}') {
            int k = p[2] - '1';
            if (k >= ncaps || !caps || !caps[k] || !ac_capture_ok(caps[k], strlen(caps[k]))) return -1;
            for (const unsigned char *c = (const unsigned char *)caps[k]; *c; c++) {
                int w = is_pchar(*c) ? snprintf(out + o, n - o, "%c", *c) : snprintf(out + o, n - o, "%%%02X", *c);
                if (w <= 0 || (size_t)w >= n - o) return -1;
                o += (size_t)w;
            }
            p += 5;
            continue;
        }
        if (o + 1 >= n) return -1;
        out[o++] = *p++;
    }
    out[o] = 0;
    return ac_path_ok(out) ? 0 : -1;
}

/* the number of placeholders {{1}}/{{2}} a text uses: the highest k, or -1 for a {{k}} that isn't 1 or 2 */
static int placeholders(const char *s) {
    int hi = 0;
    for (const char *p = s; (p = strstr(p, "{{"));) {
        if ((p[2] == '1' || p[2] == '2') && p[3] == '}' && p[4] == '}') { if (p[2] - '0' > hi) hi = p[2] - '0'; p += 5; }
        else return -1;
    }
    return hi;
}

/* "YYYY-MM-DDThh:mm:ssZ" → unix time, or -1 */
static long long iso_time(const char *s) {
    int y, mo, d, h, mi, se;
    char z;
    if (!s || strlen(s) != 20 || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%c", &y, &mo, &d, &h, &mi, &se, &z) != 7 || z != 'Z') return -1;
    if (y < 2000 || y > 2200 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return -1;
    struct tm t = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = se };
    return (long long)timegm(&t);
}

static int int_ok(const JVal *v, double lo, double hi) {
    return v && v->type == J_NUM && v->num >= lo && v->num <= hi && v->num == (double)(long long)v->num;
}

static const char *str_of(const JVal *o, const char *k) {
    const JVal *v = json_get(o, k);
    return v && v->type == J_STR ? v->str : NULL;
}

/* "/<org>/<repo>/" of a github.com download path "/<org>/<repo>/releases/download/…" (org and repo literal) into out */
static int gh_repo(const char *path, char *out, size_t n) {
    if (!path || path[0] != '/') return 0;
    const char *a = path + 1, *s1 = strchr(a, '/');
    if (!s1 || s1 == a) return 0;
    const char *b = s1 + 1, *s2 = strchr(b, '/');
    if (!s2 || s2 == b || strncmp(s2, "/releases/download/", 19) || !s2[19]) return 0;
    for (const char *c = a; c < s2; c++)
        if (!(lower(*c) || digit(*c) || (*c >= 'A' && *c <= 'Z') || *c == '-' || *c == '_' || *c == '.' || (*c == '/' && c == s1))) return 0;
    if (dot_segment(a, (size_t)(s1 - a)) || dot_segment(b, (size_t)(s2 - b))) return 0;
    size_t L = (size_t)(s2 - path) + 1;
    if (L >= n) return 0;
    memcpy(out, path, L);
    out[L] = 0;
    return 1;
}

static int gh_step_ok(const char *path, const char *repo, int step) {
    size_t L = strlen(repo);
    if (strncmp(path, repo, L)) return 0;
    const char *t = path + L;
    if (!strcmp(t, "releases/latest") || !strcmp(t, "releases.atom")) return 1;
    return step == 1 && !strcmp(t, "releases/expanded_assets/{{1}}");
}

static int sha_list(const JVal *a, char out[][65], int max, int *n) {
    if (!a || a->type != J_ARR || a->len < 1 || (int)a->len > max) return 0;
    int k = 0;
    for (const JVal *x = a->kid; x; x = x->next) {
        if (x->type != J_STR || !hex64_ok(x->str)) return 0;
        for (int i = 0; i < k; i++) if (!strcmp(out[i], x->str)) return 0;
        memcpy(out[k++], x->str, 65);
    }
    *n = k;
    return 1;
}

static int entry_parse(const JVal *o, AcEntry *e, char *why, size_t why_n, int idx) {
    char w[24];
    snprintf(w, sizeof w, "entries[%d]", idx);
    if (!o || o->type != J_OBJ) { WHY("%s: not an object", w); return -1; }
    memset(e, 0, sizeof *e);
    e->id = str_of(o, "id");
    if (!id_ok(e->id)) { WHY("%s.id: bad", w); return -1; }
    e->name = str_of(o, "name");
    e->vendor = str_of(o, "vendor");
    if (!text_ok(e->name, 80) || !text_ok(e->vendor, 80)) { WHY("%s: name or vendor bad", w); return -1; }
    const JVal *tm = json_get(o, "trademark_owner");
    if (!tm || (tm->type != J_NULL && (tm->type != J_STR || !text_ok(tm->str, 80)))) { WHY("%s.trademark_owner: bad", w); return -1; }
    e->tm_owner = tm->type == J_STR ? tm->str : NULL;
    const JVal *sum = json_get(o, "summary");
    if (!sum || sum->type != J_OBJ) { WHY("%s.summary: not an object", w); return -1; }
    for (const JVal *k = sum->kid; k; k = k->next) {
        if (!lang_ok(k->key)) continue;
        if (k->type != J_STR || !text_ok(k->str, 160)) { WHY("%s.summary.%s: bad", w, k->key); return -1; }
    }
    if (!str_of(sum, "en") || !str_of(sum, "es") || !str_of(sum, "pt")) { WHY("%s.summary: needs en, es and pt", w); return -1; }
    e->summary = sum;
    e->pkg = str_of(o, "package");
    if (!e->pkg || strlen(e->pkg) > 200 || !fd_package_ok(e->pkg)) { WHY("%s.package: bad", w); return -1; }
    if (!strcmp(e->pkg, "com.google.android.gms") || !strcmp(e->pkg, "com.android.vending")) { WHY("%s.package: microG's", w); return -1; }
    const JVal *sg = json_get(o, "signer");
    if (!sg || sg->type != J_OBJ || !sha_list(json_get(sg, "current"), e->cur, AC_CURRENT_MAX, &e->ncur)) { WHY("%s.signer.current: bad", w); return -1; }
    const char *orig = str_of(sg, "original");
    if (!hex64_ok(orig)) { WHY("%s.signer.original: bad", w); return -1; }
    memcpy(e->orig, orig, 65);
    const JVal *lin = json_get(sg, "lineage");
    if (!lin) { WHY("%s.signer.lineage: missing", w); return -1; }
    if (lin->type != J_NULL) {
        if (!sha_list(lin, e->lin, AC_LINEAGE_MAX, &e->nlin) || e->nlin < 2 || strcmp(e->lin[0], e->orig)) { WHY("%s.signer.lineage: bad", w); return -1; }
        int last_cur = 0;
        for (int i = 0; i < e->ncur; i++) if (!strcmp(e->lin[e->nlin - 1], e->cur[i])) last_cur = 1;
        if (!last_cur) { WHY("%s.signer.lineage: doesn't end at a current certificate", w); return -1; }
    } else {
        int found = 0;
        for (int i = 0; i < e->ncur; i++) if (!strcmp(e->cur[i], e->orig)) found = 1;
        if (!found) { WHY("%s.signer: original not current and no lineage", w); return -1; }
    }
    const JVal *dl = json_get(o, "download");
    if (!dl || dl->type != J_OBJ) { WHY("%s.download: bad", w); return -1; }
    e->host = str_of(dl, "host");
    e->path = str_of(dl, "path");
    const JVal *rd = json_get(dl, "redirect");
    if (!ac_host_ok(e->host) || !e->path || strlen(e->path) > AC_PATH_MAX || !rd) { WHY("%s.download: bad host or path", w); return -1; }
    if (rd->type == J_STR && !strcmp(rd->str, "github")) e->github = 1;
    else if (rd->type != J_NULL) { WHY("%s.download.redirect: unknown", w); return -1; }
    char repo[300] = "";
    if (e->github ? strcmp(e->host, "github.com") || !gh_repo(e->path, repo, sizeof repo) : !strcmp(e->host, "github.com")) {
        WHY("%s.download: a github.com download needs redirect \"github\" and a release path", w);
        return -1;
    }
    int dph = placeholders(e->path);
    const JVal *lt = json_get(o, "latest");
    const char *kind = lt && lt->type == J_OBJ ? str_of(lt, "kind") : NULL;
    if (!kind) { WHY("%s.latest: bad", w); return -1; }
    if (!strcmp(kind, "fixed")) e->fixed = 1;
    else if (!strcmp(kind, "rule")) {
        const JVal *st = json_get(lt, "steps");
        if (!st || st->type != J_ARR || st->len < 1 || st->len > 2) { WHY("%s.latest.steps: 1 or 2", w); return -1; }
        int i = 0;
        for (const JVal *s = st->kid; s; s = s->next, i++) {
            AcStep *x = &e->steps[i];
            if (s->type != J_OBJ) { WHY("%s.latest.steps[%d]: bad", w, i); return -1; }
            x->host = str_of(s, "host");
            x->path = str_of(s, "path");
            x->regex = str_of(s, "regex");
            const char *src = str_of(s, "source");
            const JVal *mx = json_get(s, "max");
            if (!ac_host_ok(x->host) || !x->path || !x->regex || !src || !int_ok(mx, 1, AC_PAGE_MAX)) { WHY("%s.latest.steps[%d]: bad field", w, i); return -1; }
            x->max = (uint32_t)mx->num;
            if (!strcmp(src, "body")) x->source = AC_SRC_BODY;
            else if (!strcmp(src, "location")) x->source = AC_SRC_LOCATION;
            else { WHY("%s.latest.steps[%d].source: unknown", w, i); return -1; }
            int pph = placeholders(x->path);
            if (pph < 0 || pph > i) { WHY("%s.latest.steps[%d].path: placeholder", w, i); return -1; }
            const char *one = "x";
            char probe[AC_PATH_MAX + 1];
            if (ac_build_path(x->path, &one, 1, probe, sizeof probe)) { WHY("%s.latest.steps[%d].path: bad", w, i); return -1; }
            AcRe re;
            char rw[64];
            if (ac_re_compile(x->regex, i == 1, &re, rw, sizeof rw)) { WHY("%s.latest.steps[%d].regex: %s", w, i, rw); return -1; }
            if (!strcmp(x->host, "github.com") && (!e->github || !gh_step_ok(x->path, repo, i))) { WHY("%s.latest.steps[%d]: github.com only for the entry's repository", w, i); return -1; }
        }
        e->nsteps = i;
    } else { WHY("%s.latest.kind: unknown", w); return -1; }
    if (dph < 0 || dph > e->nsteps) { WHY("%s.download.path: placeholder", w); return -1; }
    {
        const char *caps[2] = { "x", "y" };
        char probe[AC_PATH_MAX + 1];
        if (ac_build_path(e->path, caps, 2, probe, sizeof probe)) { WHY("%s.download.path: bad", w); return -1; }
    }
    const JVal *fl = json_get(o, "version_code_floor"), *ms = json_get(o, "max_size");
    if (!int_ok(fl, 1, 9007199254740992.0) || !int_ok(ms, 1, (double)AC_APK_MAX)) { WHY("%s: floor or max_size bad", w); return -1; }
    e->floor = (long long)fl->num;
    e->max_size = (long long)ms->num;
    const char *g = str_of(o, "gms");
    if (!g) { WHY("%s.gms: missing", w); return -1; }
    e->gms = !strcmp(g, "none") ? AC_GMS_NONE : !strcmp(g, "push") ? AC_GMS_PUSH : !strcmp(g, "required") ? AC_GMS_REQUIRED : -1;
    if (e->gms < 0) { WHY("%s.gms: unknown", w); return -1; }
    e->gms_reason = str_of(o, "gms_reason");
    if (e->gms_reason && !text_ok(e->gms_reason, 300)) { WHY("%s.gms_reason: bad", w); return -1; }
    const JVal *ic = json_get(o, "icon");
    if (ic && ic->type == J_STR) {
        e->icon_b64 = ic->str;
        static uint8_t probe[AC_ICON_MAX];
        if (ac_icon(e, probe, sizeof probe) < 0) { WHY("%s.icon: not a small PNG", w); return -1; }
    } else if (ic && ic->type != J_NULL) { WHY("%s.icon: bad", w); return -1; }
    return 0;
}

int ac_parse(const char *text, size_t n, const char *arch, AcList *out, char *why, size_t why_n) {
    memset(out, 0, sizeof *out);
    if (!text || !n || n > AC_LIST_MAX) { WHY("size"); return -1; }
    if (!arch_ok(arch)) { WHY("arch: this machine has no list"); return -1; }
    out->text = malloc(n + 1);
    if (!out->text) { WHY("memory"); return -1; }
    memcpy(out->text, text, n);
    out->text[n] = 0;
    out->n = n;
    uint8_t d[32];
    sha256(text, n, d);
    hex_encode(d, 32, out->sha256);
    char err[96];
    if (json_parse_depth(out->text, n, &out->doc, err, sizeof err, 8)) { WHY("json: %s", err); free(out->text); out->text = NULL; return -1; }
    out->have_doc = 1;
    const JVal *r = out->doc.root;
    const char *kind = str_of(r, "kind"), *a = str_of(r, "arch");
    const JVal *fmt = json_get(r, "format"), *sdk = json_get(r, "sdk"), *seq = json_get(r, "sequence");
    if (!r || r->type != J_OBJ) { WHY("not an object"); goto bad; }
    if (!int_ok(fmt, 1, 1)) { WHY("format: not 1"); goto bad; }
    if (!kind || strcmp(kind, "lordos-android-commercial")) { WHY("kind: not lordos-android-commercial"); goto bad; }
    if (!a || strcmp(a, arch)) { WHY("arch: %s, not %s", a ? a : "missing", arch); goto bad; }
    if (!int_ok(sdk, AC_SDK, AC_SDK)) { WHY("sdk: not %d", AC_SDK); goto bad; }
    if (!int_ok(seq, 1, 4294967295.0)) { WHY("sequence: 1..2^32-1"); goto bad; }
    out->sequence = (uint32_t)seq->num;
    out->updated = iso_time(str_of(r, "updated"));
    out->expires = iso_time(str_of(r, "expires"));
    if (out->updated < 0 || out->expires <= out->updated) { WHY("updated/expires: bad"); goto bad; }
    const JVal *es = json_get(r, "entries");
    if (!es || es->type != J_ARR || es->len < 1 || es->len > AC_ENTRIES_MAX) { WHY("entries: 1..%d", AC_ENTRIES_MAX); goto bad; }
    int i = 0;
    for (const JVal *x = es->kid; x; x = x->next, i++) {
        if (entry_parse(x, &out->e[i], why, why_n, i)) goto bad;
        for (int k = 0; k < i; k++)
            if (!strcmp(out->e[k].id, out->e[i].id) || !strcmp(out->e[k].pkg, out->e[i].pkg)) { WHY("entries[%d]: id or package twice", i); goto bad; }
    }
    out->nentries = i;
    const JVal *rv = json_get(r, "revoked");
    if (rv && rv->type != J_NULL) {
        if (rv->type != J_ARR || rv->len > AC_REVOKED_MAX) { WHY("revoked: bad"); goto bad; }
        int k = 0;
        for (const JVal *x = rv->kid; x; x = x->next, k++) {
            const char *p = x->type == J_OBJ ? str_of(x, "package") : NULL, *s = x->type == J_OBJ ? str_of(x, "sha256") : NULL;
            if (!p || strlen(p) > 200 || !fd_package_ok(p) || !hex64_ok(s)) { WHY("revoked[%d]: bad", k); goto bad; }
            snprintf(out->revoked[k].pkg, sizeof out->revoked[k].pkg, "%s", p);
            memcpy(out->revoked[k].sha, s, 65);
        }
        out->nrevoked = k;
    }
    return 0;
bad:
    ac_free(out);
    return -1;
}

void ac_free(AcList *l) {
    if (!l) return;
    if (l->have_doc) json_free(&l->doc);
    free(l->text);
    memset(l, 0, sizeof *l);
}

int ac_accept(uint32_t seq, const char *sha, uint32_t prev_seq, const char *prev_sha) {
    if (seq < AC_SEQUENCE_MIN) return -1;
    if (!prev_seq) return 0;
    if (seq < prev_seq) return -1;
    if (seq == prev_seq && (!sha || !prev_sha || strcmp(sha, prev_sha))) return -2;
    return 0;
}

int ac_state_parse(const char *s, size_t n, uint32_t *seq, char sha[65], long long *checked) {
    char tmp[200], h[80];
    unsigned long sq = 0;
    long long ck = 0;
    if (!s || n >= sizeof tmp) return -1;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    if (sscanf(tmp, "%lu %79s %lld", &sq, h, &ck) != 3 || !sq || sq > 0xffffffffUL || !hex64_ok(h) || ck < 0) return -1;
    *seq = (uint32_t)sq;
    memcpy(sha, h, 65);
    *checked = ck;
    return 0;
}

int ac_expired(const AcList *l, long long now) { return l && now > l->expires; }

const AcEntry *ac_find(const AcList *l, const char *pkg) {
    for (int i = 0; l && pkg && i < l->nentries; i++) if (!strcmp(l->e[i].pkg, pkg)) return &l->e[i];
    return NULL;
}

int ac_revoked(const AcList *l, const char *pkg, const char *sha) {
    for (int i = 0; l && pkg && sha && i < l->nrevoked; i++) if (!strcmp(l->revoked[i].pkg, pkg) && !strcmp(l->revoked[i].sha, sha)) return 1;
    return 0;
}

/* only a key entry_parse checked (a language LordOS knows) is ever read: the others were skipped unchecked */
const char *ac_summary(const AcEntry *e, const char *lang) {
    if (!e || !e->summary) return "";
    const char *s = lang && lang_ok(lang) ? str_of(e->summary, lang) : NULL;
    if (!s && lang) {
        char base[16];
        snprintf(base, sizeof base, "%s", lang);
        char *dash = strchr(base, '-');
        if (dash) { *dash = 0; if (lang_ok(base)) s = str_of(e->summary, base); }
    }
    if (!s) s = str_of(e->summary, "en");
    return s ? s : "";
}

long ac_icon(const AcEntry *e, uint8_t *out, size_t cap) {
    if (!e || !e->icon_b64 || !out) return -1;
    const char *s = e->icon_b64;
    size_t n = strlen(s);
    if (!n || n % 4 || n / 4 * 3 > AC_ICON_MAX + 3) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 4) {
        int v[4], pad = 0;
        for (int k = 0; k < 4; k++) {
            unsigned char c = (unsigned char)s[i + (size_t)k];
            if (c == '=' && i + 4 == n && k >= 2) { v[k] = 0; pad++; continue; }
            if (pad) return -1;
            v[k] = b64v(c);
            if (v[k] < 0) return -1;
        }
        uint32_t t = (uint32_t)v[0] << 18 | (uint32_t)v[1] << 12 | (uint32_t)v[2] << 6 | (uint32_t)v[3];
        uint8_t b[3] = { (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t };
        for (int k = 0; k < 3 - pad; k++) {
            if (o >= cap || o >= AC_ICON_MAX) return -1;
            out[o++] = b[k];
        }
    }
    static const uint8_t png[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    if (o < 33 || memcmp(out, png, 8)) return -1;
    return (long)o;
}

/* ---- lord-fdroid --apk-verify ---- */

/* the next tab-separated fields of the line [p, eol) (after its "X\t") into f (at most max) → how many */
typedef struct { const char *p; size_t n; } Fld;
static int split(const char *p, const char *eol, Fld *f, int max) {
    int k = 0;
    for (;;) {
        const char *t = p;
        while (t < eol && *t != '\t') t++;
        if (k == max) return -1;
        f[k].p = p;
        f[k].n = (size_t)(t - p);
        k++;
        if (t == eol) return k;
        p = t + 1;
    }
}
static int fld_is(Fld f, const char *s) { return f.n == strlen(s) && !memcmp(f.p, s, f.n); }
static int fld_hex64(Fld f) {
    if (f.n != 64) return 0;
    for (size_t i = 0; i < 64; i++) if (!digit(f.p[i]) && !(f.p[i] >= 'a' && f.p[i] <= 'f')) return 0;
    return 1;
}
/* a decimal of 1..digits digits, no leading zero (except "0") → its value, or -1 */
static long long fld_dec(Fld f, size_t digits) {
    if (!f.n || f.n > digits || (f.p[0] == '0' && f.n > 1)) return -1;
    long long v = 0;
    for (size_t i = 0; i < f.n; i++) {
        if (!digit(f.p[i])) return -1;
        if (v > (9223372036854775807LL - (f.p[i] - '0')) / 10) return -1;
        v = v * 10 + (f.p[i] - '0');
    }
    return v;
}

static const char *const ABIS[] = { "arm64-v8a", "armeabi-v7a", "armeabi", "x86_64", "x86", "riscv64", "mips", "mips64" };

int ac_parse_verify(const char *s, size_t n, AcVerify *v) {
    memset(v, 0, sizeof *v);
    if (!s || !n || n > AC_VERIFY_OUT_MAX || s[n - 1] != '\n' || memchr(s, 0, n)) return -1;
    const char *p = s, *end = s + n;
    char plin[AC_VERIFY_LINEAGE_MAX][65];
    int nplin = 0, stage = 0, ones = 0;            /* stage 0 want P, 1 L or A, 2 want E, 3 done */
    while (p < end) {
        const char *e = memchr(p, '\n', (size_t)(end - p));
        Fld f[8];
        if (stage == 3 || !e || e - p < 2 || p[1] != '\t') return -1;
        int k = split(p + 2, e, f, 8);
        char t = p[0];
        if (stage == 0) {
            long long code, ms = -1;
            if (t != 'P' || k != 5 || !f[0].n || f[0].n > 200 || !fld_hex64(f[2])) return -1;
            memcpy(v->pkg, f[0].p, f[0].n);
            v->pkg[f[0].n] = 0;
            if (!fd_package_ok(v->pkg) || (code = fld_dec(f[1], 19)) < 1) return -1;
            if (!fld_is(f[3], "-1") && ((ms = fld_dec(f[3], 3)) < 1)) return -1;
            v->code = code;
            v->minsdk = (int)ms;
            memcpy(v->signer, f[2].p, 64);
            v->signer[64] = 0;
            const char *q = f[4].p, *qe = f[4].p + f[4].n;
            while (q < qe) {
                Fld h = { q, 64 };
                if (nplin >= AC_VERIFY_LINEAGE_MAX || qe - q < 64 || !fld_hex64(h)) return -1;
                memcpy(plin[nplin], q, 64);
                plin[nplin++][64] = 0;
                q += 64;
                if (q < qe && (*q++ != ',' || q == qe)) return -1;
            }
            stage = 1;
        } else if (stage == 1 && t == 'L') {
            long long i, fl;
            if (k != 3 || (i = fld_dec(f[0], 1)) != v->nlin || v->nlin >= AC_VERIFY_LINEAGE_MAX || !fld_hex64(f[1]) ||
                (fl = fld_dec(f[2], 1)) < 0 || fl > 1) return -1;
            char *c = v->lin[v->nlin];
            memcpy(c, f[1].p, 64);
            c[64] = 0;
            if (!strcmp(c, v->signer)) return -1;
            for (int j = 0; j < v->nlin; j++) if (!strcmp(v->lin[j], c)) return -1;
            if (fl) {                                  /* the next of P's lineage, in order */
                if (ones >= nplin || strcmp(plin[ones], c)) return -1;
                ones++;
            } else if (ones) return -1;                /* once verified up to the signer, every later one is too */
            v->linked[v->nlin++] = (int)fl;
        } else if (stage == 1 && t == 'A') {
            if (k != 1 || f[0].n >= sizeof v->abis) return -1;
            int last = -1;
            const char *q = f[0].p, *qe = f[0].p + f[0].n;
            while (q < qe) {
                const char *c = memchr(q, ',', (size_t)(qe - q));
                size_t l = (size_t)((c ? c : qe) - q);
                int hit = -1;
                for (int j = 0; j < 8; j++) if (strlen(ABIS[j]) == l && !memcmp(ABIS[j], q, l)) hit = j;
                if (hit <= last) return -1;            /* unknown, repeated or out of order */
                last = hit;
                q += l;
                if (c && (++q == qe)) return -1;
            }
            memcpy(v->abis, f[0].p, f[0].n);
            v->abis[f[0].n] = 0;
            stage = 2;
        } else if (stage == 2 && t == 'E') {
            if (k != 3 || !fld_is(f[0], "verified")) return -1;
            v->scheme = fld_is(f[1], "31") ? 31 : fld_is(f[1], "3") ? 3 : fld_is(f[1], "2") ? 2 : 0;
            v->alg = fld_is(f[2], "0103") ? 0x0103 : fld_is(f[2], "0104") ? 0x0104 : 0;
            if (!v->scheme || !v->alg) return -1;
            stage = 3;
        } else return -1;
        p = e + 1;
    }
    return stage == 3 && ones == nplin ? 0 : -1;
}

static int abis_ok(const char *abis) {
    if (!abis || !*abis) return 1;
    char probe[300];
    snprintf(probe, sizeof probe, ",%s,", abis);
    return strstr(probe, ac_arch() && !strcmp(ac_arch(), "arm64") ? ",arm64-v8a," : ",x86_64,") != NULL;
}

const char *ac_decide(const AcList *l, const AcEntry *e, const AcVerify *v, long long size, const char *sha, long long installed) {
    if (!e || !v || strcmp(v->pkg, e->pkg)) return "android.apkMismatch";
    int ok = 0;
    for (int i = 0; i < e->ncur; i++) if (!strcmp(v->signer, e->cur[i])) ok = 1;
    /* a rotation newer than the list: the APK's proof-of-rotation starts with the list's whole lineage and every link from
     * its last certificate (a current one) up to the signer verified; with lineage null, every link from a current
     * certificate (the original is one) up to the signer verified. A rotation never forks from an older certificate of
     * the lineage (the retired original): its holder can't hand the app over. An unverified link (WhatsApp's DSA
     * original) before the lineage's last certificate is compared by identity only; after it, it never hands over. */
    if (!ok && e->nlin) {
        if (v->nlin >= e->nlin && v->linked[e->nlin - 1]) {
            ok = 1;
            for (int i = 0; ok && i < e->nlin; i++) if (strcmp(v->lin[i], e->lin[i])) ok = 0;
        }
    } else if (!ok) {
        for (int i = 0; !ok && i < v->nlin; i++)
            for (int c = 0; v->linked[i] && c < e->ncur; c++) if (!strcmp(v->lin[i], e->cur[c])) ok = 1;
    }
    if (!ok) return "android.apkMismatch";
    if (size <= 0 || size > e->max_size) return "android.tooBig";
    if (l && sha && ac_revoked(l, e->pkg, sha)) return "android.revoked";
    if (v->code < e->floor || (installed > 0 && v->code < installed)) return "android.tooOld";
    if (v->minsdk > AC_SDK || !abis_ok(v->abis)) return "android.incompatible";
    return NULL;
}
