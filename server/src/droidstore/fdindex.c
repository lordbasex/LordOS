/* (LordOS copy of LordOS-bridge store/fdroid/fdindex.c, d37c4d9; keep the two in step.) */
/* fdindex.c — see fdindex.h. */
#include "fdindex.h"
#include "fdjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); return -1; } while (0)

/* (LordOS) the shape checks live in fdline.c, shared with the trusted side */
#define url_ok fd_url_ok
#define dec_ok fd_dec_ok
#define abi_known fd_abi_known
#define category_ok fd_category_ok

/* A field of plain text: control characters and bidirectional overrides become spaces, white space collapsed and
 * trimmed, at most max bytes cut at a character with "…". */
static void clean(const char *in, char *out, size_t max) {
    size_t o = 0;
    int space = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (*p) {
        unsigned c = *p;
        int len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : 4;
        int blank = c <= 0x20 || c == 0x7f;
        if (len == 2 && c == 0xc2 && p[1] < 0xa0) blank = 1;                         /* C1 controls, NBSP */
        if (len == 3 && c == 0xe2 && p[1] == 0x80 && p[2] >= 0xaa && p[2] <= 0xae) blank = 1;
        if (len == 3 && c == 0xe2 && p[1] == 0x81 && p[2] >= 0xa6 && p[2] <= 0xa9) blank = 1;
        if (blank) { space = o > 0; p += len; continue; }
        size_t need = (size_t)len + (space ? 1 : 0);
        if (o + need > max) {
            if (max >= 3) {
                while (o > max - 3) { o--; while (o > 0 && ((unsigned char)out[o] & 0xc0) == 0x80) o--; }
                memcpy(out + o, "\xe2\x80\xa6", 3);
                o += 3;
            }
            break;
        }
        if (space) out[o++] = ' ';
        space = 0;
        memcpy(out + o, p, (size_t)len);
        o += (size_t)len;
        p += len;
    }
    out[o] = 0;
}

typedef struct { char *s; size_t n, cap; } Str;
static void sput(Str *b, const char *p, size_t n) {
    if (b->n + n >= b->cap) n = b->cap - 1 - b->n;
    memcpy(b->s + b->n, p, n);
    b->n += n;
    b->s[b->n] = 0;
}
static void sputs(Str *b, const char *p) { sput(b, p, strlen(p)); }

/* F-Droid's description (HTML-ish or plain text) to plain text: paragraphs apart by an empty line, list items after
 * "• ", tags dropped, the five named entities, &nbsp; and numeric ones decoded. */
static void flatten(const char *in, char *out, size_t max) {
    size_t n = strlen(in);
    int html = strstr(in, "<p") || strstr(in, "<br") || strstr(in, "<li") || strstr(in, "<P") || strstr(in, "<BR");
    char *tmp = malloc(n * 2 + 16);
    if (!tmp) { out[0] = 0; return; }
    Str b = { tmp, 0, n * 2 + 16 };
    tmp[0] = 0;
    for (size_t i = 0; i < n;) {
        char c = in[i];
        if (c == '<') {
            size_t j = i + 1;
            while (j < n && j < i + 512 && in[j] != '>' && in[j] != '<') j++;
            if (j < n && in[j] == '>') {
                char name[12];
                size_t k = i + 1, m = 0;
                int close = 0;
                if (k < j && in[k] == '/') { close = 1; k++; }
                while (k < j && m < sizeof name - 1 && ((in[k] >= 'a' && in[k] <= 'z') || (in[k] >= 'A' && in[k] <= 'Z') || (in[k] >= '0' && in[k] <= '9')))
                    name[m++] = (char)(in[k++] | 0x20);
                name[m] = 0;
                if (!strcmp(name, "br")) sputs(&b, "\n");
                else if (!strcmp(name, "li") && !close) sputs(&b, "\n• ");
                else if (!strcmp(name, "p") || !strcmp(name, "div") || !strcmp(name, "ul") || !strcmp(name, "ol") ||
                         !strcmp(name, "dl") || !strcmp(name, "blockquote") || !strcmp(name, "hr") ||
                         (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && !name[2]))
                    sputs(&b, "\n\n");
                else if ((!strcmp(name, "dt") || !strcmp(name, "dd")) && !close) sputs(&b, "\n");
                i = j + 1;
                continue;
            }
        }
        if (c == '&') {
            static const struct { const char *e, *s; } ent[] = {
                { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&apos;", "'" }, { "&nbsp;", " " },
            };
            int done = 0;
            for (size_t k = 0; k < sizeof ent / sizeof *ent; k++) {
                size_t l = strlen(ent[k].e);
                if (!strncmp(in + i, ent[k].e, l)) { sputs(&b, ent[k].s); i += l; done = 1; break; }
            }
            if (!done && i + 2 < n && in[i + 1] == '#') {
                size_t k = i + 2;
                int hex = k < n && (in[k] == 'x' || in[k] == 'X');
                if (hex) k++;
                unsigned long cp = 0;
                size_t digits = 0;
                while (k < n && digits < 7) {
                    char d = in[k];
                    int v = d >= '0' && d <= '9' ? d - '0' : hex && d >= 'a' && d <= 'f' ? d - 'a' + 10 : hex && d >= 'A' && d <= 'F' ? d - 'A' + 10 : -1;
                    if (v < 0) break;
                    cp = cp * (hex ? 16 : 10) + (unsigned long)v;
                    k++;
                    digits++;
                }
                if (digits && k < n && in[k] == ';') {
                    char u[4];
                    int l;
                    if (cp < 0x20 || cp == 0x7f || (cp >= 0x80 && cp < 0xa0) || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff ||
                        (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069)) cp = ' ';
                    if (cp < 0x80) { u[0] = (char)cp; l = 1; }
                    else if (cp < 0x800) { u[0] = (char)(0xc0 | cp >> 6); u[1] = (char)(0x80 | (cp & 0x3f)); l = 2; }
                    else if (cp < 0x10000) { u[0] = (char)(0xe0 | cp >> 12); u[1] = (char)(0x80 | ((cp >> 6) & 0x3f)); u[2] = (char)(0x80 | (cp & 0x3f)); l = 3; }
                    else { u[0] = (char)(0xf0 | cp >> 18); u[1] = (char)(0x80 | ((cp >> 12) & 0x3f)); u[2] = (char)(0x80 | ((cp >> 6) & 0x3f)); u[3] = (char)(0x80 | (cp & 0x3f)); l = 4; }
                    sput(&b, u, (size_t)l);
                    i = k + 1;
                    done = 1;
                }
            }
            if (done) continue;
        }
        if (c == '\n' && html) c = ' ';
        sput(&b, &c, 1);
        i++;
    }
    /* normalise: lines trimmed, spaces collapsed, at most one empty line in a row, control characters and
     * bidirectional overrides dropped; then cut at max bytes on a word with "…" */
    size_t o = 0, lines_blank = 2;
    int space = 0;
    const unsigned char *p = (const unsigned char *)tmp;
    while (*p) {
        unsigned c = *p;
        int len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : 4;
        if (c == '\n') {
            space = 0;
            if (lines_blank < 2) { if (o + 1 < max) out[o++] = '\n'; lines_blank++; }
            p++;
            continue;
        }
        int blank = c < 0x20 || c == ' ' || c == 0x7f || (len == 2 && c == 0xc2 && p[1] < 0xa0);
        if (len == 3 && c == 0xe2 && ((p[1] == 0x80 && p[2] >= 0xaa && p[2] <= 0xae) || (p[1] == 0x81 && p[2] >= 0xa6 && p[2] <= 0xa9))) { p += len; continue; }
        if (blank) { space = lines_blank == 0; p += len; continue; }
        size_t need = (size_t)len + (space ? 1 : 0);
        if (o + need + 1 > max) {
            /* cut back to the last space, then "…" */
            size_t cut = o;
            while (cut > 0 && out[cut - 1] != ' ' && out[cut - 1] != '\n' && o - cut < 64) cut--;
            if (cut == 0 || o - cut >= 64) cut = o;
            while (cut > 0 && (out[cut - 1] == ' ' || out[cut - 1] == '\n')) cut--;
            while (cut + 3 + 1 > max && cut > 0) { cut--; while (cut > 0 && ((unsigned char)out[cut] & 0xc0) == 0x80) cut--; }
            memcpy(out + cut, "\xe2\x80\xa6", 3);
            o = cut + 3;
            break;
        }
        if (space) out[o++] = ' ';
        space = 0;
        lines_blank = 0;
        memcpy(out + o, p, (size_t)len);
        o += (size_t)len;
        p += len;
    }
    while (o > 0 && out[o - 1] == '\n') o--;
    out[o] = 0;
    free(tmp);
}

/* ---- locale ---- */

static int loc_eq(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = *a == '_' ? '-' : *a, y = *b == '_' ? '-' : *b;
        if ((x | 0x20) != (y | 0x20)) return 0;
    }
    return !*a && !*b;
}
static int loc_base_is(const char *loc, const char *base, size_t bn) {
    return !strncasecmp(loc, base, bn) && (loc[bn] == '-' || loc[bn] == '_');
}

/* the value of a localized object for lang; 0 and *out, or -1 when it has none */
static int pick_locale(JVal obj, const char *lang, JVal *out) {
    JIter it;
    JVal k, v, best[6];
    char key[64];
    char base[16];
    size_t bn = strcspn(lang, "-_");
    if (bn >= sizeof base) bn = sizeof base - 1;
    memcpy(base, lang, bn);
    base[bn] = 0;
    for (int i = 0; i < 6; i++) best[i].p = NULL;
    if (jobj_begin(obj, &it)) return -1;
    while (jobj_next(&it, &k, &v)) {
        if (jstr(k, key, sizeof key) < 0) continue;
        int r = loc_eq(key, lang) ? 0 : loc_eq(key, base) ? 1 : loc_base_is(key, base, bn) ? 2
              : loc_eq(key, "en-US") ? 3 : loc_eq(key, "en") ? 4 : 5;
        if (!best[r].p) best[r] = v;
    }
    for (int i = 0; i < 6; i++) if (best[i].p) { *out = best[i]; return 0; }
    return -1;
}

/* a localized string field cleaned to max bytes; "" when absent */
static void loc_text(JVal obj, const char *lang, char *out, size_t max, int desc) {
    JVal v;
    out[0] = 0;
    if (!obj.p || pick_locale(obj, lang, &v) || jtype(v) != '"') return;
    size_t cap = desc ? 64 * 1024 : 4 * max + 64;
    char *tmp = malloc(cap);
    if (!tmp) return;
    if (jstr(v, tmp, cap) >= 0) {
        if (desc) flatten(tmp, out, max + 1);
        else clean(tmp, out, max);
    }
    free(tmp);
}

/* {"name","sha256","size"} → 0 or -1 */
static int file_of(JVal v, char path[FD_PATH_MAX + 1], char sha[65], long long *size) {
    static const char *const K[] = { "name", "sha256", "size" };
    JVal o[3];
    if (jobj_pick(v, K, 3, o) || !o[0].p || !o[1].p || !o[2].p) return -1;
    if (jstr(o[0], path, FD_PATH_MAX + 1) < 0 || !fd_path_ok(path)) return -1;
    if (jstr(o[1], sha, 65) != 64 || !fd_hex64_ok(sha)) return -1;
    if (jint(o[2], size) || *size <= 0 || *size > (4LL << 30)) return -1;
    return 0;
}

static void opt_str(JVal v, char *out, size_t cap) {
    out[0] = 0;
    if (v.p && jstr(v, out, cap) < 0) out[0] = 0;
}

/* ---- the line writer ---- */

typedef struct {
    char buf[FD_LINE_MAX + 2];
    size_t n;
    int bad;
} Line;
static void lstart(Line *l, char type) { l->buf[0] = type; l->n = 1; l->bad = 0; }
static void lfield(Line *l, const char *s) {
    size_t n = strlen(s);
    if (l->n + 1 + n + 1 > FD_LINE_MAX) { l->bad = 1; return; }
    l->buf[l->n++] = '\t';
    for (size_t i = 0; i < n; i++) l->buf[l->n++] = (s[i] == '\t' || s[i] == '\n' || s[i] == '\r') ? ' ' : s[i];
}
static void lfield_esc(Line *l, const char *s) {
    if (l->n + 1 > FD_LINE_MAX) { l->bad = 1; return; }
    l->buf[l->n++] = '\t';
    for (; *s; s++) {
        if (l->n + 3 > FD_LINE_MAX) { l->bad = 1; return; }
        if (*s == '\n') { l->buf[l->n++] = '\\'; l->buf[l->n++] = 'n'; }
        else if (*s == '\\') { l->buf[l->n++] = '\\'; l->buf[l->n++] = '\\'; }
        else if (*s == '\t' || *s == '\r') l->buf[l->n++] = ' ';
        else l->buf[l->n++] = *s;
    }
}
/* a number field: 0 to 15 digits (a time in ms until the year 33658); anything else is written 0 */
static void lnum(Line *l, long long v) { char b[24]; snprintf(b, sizeof b, "%lld", v < 0 || v > 999999999999999LL ? 0 : v); lfield(l, b); }

/* ---- entry.json ---- */

int fdentry_parse(const char *json, size_t len, FdEntry *e, char *why, size_t why_n) {
    memset(e, 0, sizeof *e);
    if (len > FD_ENTRY_MAX) WHY("entry.json is over %u bytes", FD_ENTRY_MAX);
    if (json_validate(json, len, why, why_n)) return -1;
    static const char *const K[] = { "timestamp", "version", "index" };
    JVal o[3], ix[4];
    if (jobj_pick(json_root(json, len), K, 3, o) || !o[0].p || !o[2].p) WHY("entry.json lacks timestamp or index");
    if (jint(o[0], &e->timestamp) || e->timestamp <= 0) WHY("a bad timestamp");
    if (o[1].p && jint(o[1], &e->version)) WHY("a bad version");
    static const char *const KI[] = { "name", "sha256", "size", "numPackages" };
    if (jobj_pick(o[2], KI, 4, ix) || !ix[0].p || !ix[1].p || !ix[2].p) WHY("a bad index entry");
    if (jstr(ix[0], e->name, sizeof e->name) < 0 || strcmp(e->name, "/index-v2.json")) WHY("the index isn't /index-v2.json");
    if (jstr(ix[1], e->sha256, sizeof e->sha256) != 64 || !fd_hex64_ok(e->sha256)) WHY("a bad index digest");
    if (jint(ix[2], &e->size) || e->size <= 0 || e->size > FD_INDEX_MAX) WHY("an index size out of range");
    if (ix[3].p && (jint(ix[3], &e->packages) || e->packages < 0 || e->packages > FD_PACKAGES_MAX)) WHY("a bad package count");
    return 0;
}

/* ---- index-v2.json ---- */

typedef struct {
    long long code, minsdk, target, size, added;
    char name[FD_TEXT_MAX + 1], abis[FD_TEXT_MAX + 1], path[FD_PATH_MAX + 1], sha[65], anti[FD_TEXT_MAX + 1];
    char signer[65], perms[FD_LIST_MAX + 1];
    int beta;
} Ver;

static void list_add(char *list, size_t cap, const char *item) {
    size_t n = strlen(list), m = strlen(item);
    if (n + m + 2 > cap) return;
    if (n) list[n++] = ',';
    memcpy(list + n, item, m + 1);
}

static int version_of(JVal v, Ver *r) {
    static const char *const K[] = { "file", "manifest", "added", "antiFeatures", "releaseChannels" };
    static const char *const KM[] = { "versionName", "versionCode", "usesSdk", "nativecode", "signer", "usesPermission" };
    JVal o[5], m[6];
    memset(r, 0, sizeof *r);
    if (jobj_pick(v, K, 5, o) || !o[0].p || !o[1].p) return -1;
    if (file_of(o[0], r->path, r->sha, &r->size)) return -1;
    if (o[2].p && jint(o[2], &r->added)) r->added = 0;
    if (jobj_pick(o[1], KM, 6, m) || !m[1].p) return -1;
    if (jint(m[1], &r->code) || r->code < 0 || r->code > 0x7fffffffLL) return -1;
    if (m[0].p) {
        char tmp[4 * FD_TEXT_MAX];
        if (jstr(m[0], tmp, sizeof tmp) >= 0) clean(tmp, r->name, 64);
    }
    if (m[2].p) {
        static const char *const KS[] = { "minSdkVersion", "targetSdkVersion" };
        JVal s[2];
        if (!jobj_pick(m[2], KS, 2, s)) {
            if (s[0].p && jint(s[0], &r->minsdk)) r->minsdk = 0;
            if (s[1].p && jint(s[1], &r->target)) r->target = 0;
        }
        if (r->minsdk < 0 || r->minsdk > 999) r->minsdk = 0;
        if (r->target < 0 || r->target > 999) r->target = 0;
    }
    JIter it;
    JVal x, k;
    if (m[3].p && !jarr_begin(m[3], &it)) {
        int other = 0;
        while (jarr_next(&it, &x)) {
            char a[32];
            if (jstr(x, a, sizeof a) < 0 || !abi_known(a, strlen(a)) || !strcmp(a, "other")) { other = 1; continue; }
            char probe[FD_TEXT_MAX + 3], item[40];
            snprintf(probe, sizeof probe, ",%s,", r->abis);
            snprintf(item, sizeof item, ",%s,", a);
            if (!strstr(probe, item)) list_add(r->abis, sizeof r->abis, a);
        }
        if (other) list_add(r->abis, sizeof r->abis, "other");
    }
    if (m[4].p) {
        static const char *const KG[] = { "sha256" };
        JVal g[1];
        if (!jobj_pick(m[4], KG, 1, g) && g[0].p && !jarr_begin(g[0], &it) && jarr_next(&it, &x)) {
            if (jstr(x, r->signer, sizeof r->signer) != 64 || !fd_hex64_ok(r->signer)) r->signer[0] = 0;
        }
    }
    if (m[5].p && !jarr_begin(m[5], &it)) {
        int count = 0;
        while (jarr_next(&it, &x) && count < 64) {
            static const char *const KP[] = { "name" };
            JVal pn[1];
            char nm[129];
            if (jobj_pick(x, KP, 1, pn) || !pn[0].p || jstr(pn[0], nm, sizeof nm) < 0) continue;
            int ok = nm[0] != 0;
            for (char *c = nm; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_')) ok = 0;
            if (ok) { list_add(r->perms, sizeof r->perms, nm); count++; }
        }
    }
    if (o[3].p && !jobj_begin(o[3], &it)) {
        while (jobj_next(&it, &k, &x)) {
            char a[33];
            if (jstr(k, a, sizeof a) < 0 || !a[0]) continue;
            int ok = 1;
            for (char *c = a; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z'))) ok = 0;
            if (ok) list_add(r->anti, sizeof r->anti, a);
        }
    }
    if (o[4].p && !jarr_begin(o[4], &it)) {
        while (jarr_next(&it, &x)) {
            char c[32];
            if (jstr(x, c, sizeof c) >= 0 && strcasecmp(c, "Stable")) r->beta = 1;
        }
    }
    return 0;
}

typedef struct {
    int (*out)(void *, const char *, size_t);
    void *ud;
    int stop;
} Out;
static void emit(Out *o, Line *l) {
    if (o->stop || l->bad) return;
    l->buf[l->n++] = '\n';
    if (o->out(o->ud, l->buf, l->n)) o->stop = 1;
}


/* one package → 0 written, 1 left out */
static int package(Out *o, const char *pkg, JVal p, const char *lang, Line *l, char *desc) {
    static const char *const K[] = { "metadata", "versions" };
    static const char *const KM[] = { "name", "summary", "description", "icon", "categories", "license", "authorName",
                                      "added", "lastUpdated", "sourceCode", "webSite", "screenshots" };
    JVal top[2], m[12];
    if (!fd_package_ok(pkg)) return 1;
    if (jobj_pick(p, K, 2, top) || !top[0].p || !top[1].p) return 1;
    if (jobj_pick(top[0], KM, 12, m)) return 1;
    /* versions first: a package without one we can read is left out */
    Ver *keep = calloc(FD_VERSIONS_MAX + 1, sizeof *keep);
    if (!keep) return 1;
    int nk = 0, scanned = 0;
    JIter it;
    JVal k, v;
    if (!jobj_begin(top[1], &it)) {
        while (jobj_next(&it, &k, &v) && scanned++ < FD_VERSIONS_SCAN) {
            Ver *r = &keep[nk < FD_VERSIONS_MAX ? nk : FD_VERSIONS_MAX];
            if (version_of(v, r)) continue;
            int dup = 0;
            for (int i = 0; i < nk; i++) if (keep[i].code == r->code && !strcmp(keep[i].sha, r->sha)) dup = 1;
            if (dup) continue;
            /* insertion by versionCode, newest first; the slot past the end is scratch */
            Ver t = *r;
            int pos = nk < FD_VERSIONS_MAX ? nk : FD_VERSIONS_MAX;
            while (pos > 0 && keep[pos - 1].code < t.code) { keep[pos] = keep[pos - 1]; pos--; }
            keep[pos] = t;
            if (nk < FD_VERSIONS_MAX) nk++;
        }
    }
    if (!nk) { free(keep); return 1; }
    char name[FD_NAME_MAX + 1], summary[FD_SUMMARY_MAX + 1], icon[FD_PATH_MAX + 1] = "", isha[65] = "";
    char cats[FD_LIST_MAX + 1] = "", lic[FD_TEXT_MAX + 1], author[FD_TEXT_MAX + 1], src[FD_URL_MAX + 1], web[FD_URL_MAX + 1];
    long long isize = 0, added = 0, updated = 0;
    loc_text(m[0], lang, name, FD_NAME_MAX, 0);
    if (!name[0]) snprintf(name, sizeof name, "%.128s", pkg);
    loc_text(m[1], lang, summary, FD_SUMMARY_MAX, 0);
    if (m[3].p && pick_locale(m[3], lang, &v) == 0 && file_of(v, icon, isha, &isize)) icon[0] = isha[0] = 0, isize = 0;
    if (m[4].p && !jarr_begin(m[4], &it)) {
        while (jarr_next(&it, &v)) {
            char c[65];
            if (jstr(v, c, sizeof c) >= 0 && category_ok(c)) list_add(cats, sizeof cats, c);
        }
    }
    {
        char tmp[4 * FD_TEXT_MAX];
        opt_str(m[5], tmp, sizeof tmp);
        clean(tmp, lic, 64);
        opt_str(m[6], tmp, sizeof tmp);
        clean(tmp, author, FD_TEXT_MAX);
    }
    if (m[7].p && jint(m[7], &added)) added = 0;
    if (m[8].p && jint(m[8], &updated)) updated = 0;
    opt_str(m[9], src, sizeof src);
    if (!url_ok(src)) src[0] = 0;
    opt_str(m[10], web, sizeof web);
    if (!url_ok(web)) web[0] = 0;

    lstart(l, 'A');
    lfield(l, pkg); lfield(l, name); lfield(l, summary); lfield(l, icon); lfield(l, isha); lnum(l, isize);
    lfield(l, cats); lfield(l, lic); lfield(l, author); lnum(l, added); lnum(l, updated); lfield(l, src); lfield(l, web);
    emit(o, l);
    loc_text(m[2], lang, desc, FD_DESC_MAX, 1);
    if (desc[0]) { lstart(l, 'D'); lfield(l, pkg); lfield_esc(l, desc); emit(o, l); }
    if (m[11].p) {
        static const char *const KS[] = { "phone" };
        JVal ph[1], arr;
        if (!jobj_pick(m[11], KS, 1, ph) && ph[0].p && !pick_locale(ph[0], lang, &arr) && !jarr_begin(arr, &it)) {
            int i = 0;
            while (i < FD_SHOTS_MAX && jarr_next(&it, &v)) {
                char sp[FD_PATH_MAX + 1], ss[65];
                long long sz;
                if (file_of(v, sp, ss, &sz)) continue;
                lstart(l, 'S'); lfield(l, pkg); lnum(l, i); lfield(l, sp); lfield(l, ss); lnum(l, sz);
                emit(o, l);
                i++;
            }
        }
    }
    for (int i = 0; i < nk; i++) {
        Ver *r = &keep[i];
        lstart(l, 'V');
        lfield(l, pkg); lnum(l, r->code); lfield(l, r->name); lnum(l, r->minsdk); lnum(l, r->target); lfield(l, r->abis);
        lfield(l, r->path); lfield(l, r->sha); lnum(l, r->size); lnum(l, r->added); lfield(l, r->anti);
        lnum(l, r->beta); lfield(l, r->signer); lfield(l, r->perms);
        emit(o, l);
    }
    free(keep);
    return 0;
}

long fdindex_lines(const char *json, size_t len, const char *lang,
                   int (*out)(void *ud, const char *line, size_t n), void *ud, long *bad, char *why, size_t why_n) {
    if (bad) *bad = 0;
    if (len > (size_t)FD_INDEX_MAX) WHY("the index is over %ld bytes", FD_INDEX_MAX);
    if (json_validate(json, len, why, why_n)) return -1;
    static const char *const K[] = { "repo", "packages" };
    JVal top[2];
    if (jobj_pick(json_root(json, len), K, 2, top) || !top[0].p || !top[1].p) WHY("the index lacks repo or packages");
    Out o = { out, ud, 0 };
    Line *l = malloc(sizeof *l);
    char *desc = malloc(FD_DESC_MAX + 8);
    if (!l || !desc) { free(l); free(desc); WHY("out of memory"); }
    /* repo */
    static const char *const KR[] = { "name", "timestamp", "icon", "categories" };
    JVal r[4], v, k;
    if (jobj_pick(top[0], KR, 4, r)) { free(l); free(desc); WHY("a bad repo object"); }
    char name[FD_NAME_MAX + 1], ip[FD_PATH_MAX + 1] = "", is[65] = "";
    long long ts = 0, isz = 0;
    loc_text(r[0], lang, name, FD_NAME_MAX, 0);
    if (r[1].p && jint(r[1], &ts)) ts = 0;
    if (r[2].p && pick_locale(r[2], lang, &v) == 0 && file_of(v, ip, is, &isz)) ip[0] = is[0] = 0, isz = 0;
    long count = 0;
    JIter it;
    if (jobj_begin(top[1], &it)) { free(l); free(desc); WHY("packages isn't an object"); }
    while (jobj_next(&it, &k, &v)) count++;
    if (count > FD_PACKAGES_MAX) { free(l); free(desc); WHY("more than %d packages", FD_PACKAGES_MAX); }
    lstart(l, 'R'); lfield(l, name); lnum(l, ts); lnum(l, count); lfield(l, ip); lfield(l, is); lnum(l, isz);
    emit(&o, l);
    if (r[3].p && !jobj_begin(r[3], &it)) {
        while (jobj_next(&it, &k, &v)) {
            char id[65], cn[FD_NAME_MAX + 1];
            static const char *const KC[] = { "name" };
            JVal c[1];
            if (jstr(k, id, sizeof id) < 0 || !category_ok(id)) continue;
            cn[0] = 0;
            if (!jobj_pick(v, KC, 1, c)) loc_text(c[0], lang, cn, FD_NAME_MAX, 0);
            if (!cn[0]) snprintf(cn, sizeof cn, "%s", id);
            lstart(l, 'C'); lfield(l, id); lfield(l, cn); emit(&o, l);
        }
    }
    long written = 0;
    jobj_begin(top[1], &it);
    while (!o.stop && jobj_next(&it, &k, &v)) {
        char pkg[256];
        if (jstr(k, pkg, sizeof pkg) < 0) { if (bad) (*bad)++; continue; }
        if (package(&o, pkg, v, lang, l, desc)) { if (bad) (*bad)++; continue; }
        written++;
    }
    int stopped = o.stop;
    free(l);
    free(desc);
    if (stopped) WHY("the output was refused");
    return written;
}
