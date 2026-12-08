/* (LordOS copy of LordOS-bridge store/fdroid/json.c, d37c4d9; keep the two in step.) */
/* json.c — see json.h. */
#include "fdjson.h"

#include <stdio.h>
#include <string.h>

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); return -1; } while (0)

static const char *ws(const char *p, const char *e) {
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    return p;
}

static int hex4(const char *p, const char *e, unsigned *v) {
    if (e - p < 4) return -1;
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        unsigned d = c >= '0' && c <= '9' ? (unsigned)(c - '0') : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
                   : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10) : 16;
        if (d > 15) return -1;
        *v = *v << 4 | d;
    }
    return 0;
}

/* one UTF-8 sequence at p: its length, or -1 (overlong, surrogate, past U+10FFFF, truncated) */
static int utf8_len(const unsigned char *p, const unsigned char *e) {
    unsigned c = p[0];
    if (c < 0x80) return 1;
    int n;
    unsigned min, cp;
    if ((c & 0xe0) == 0xc0) { n = 2; cp = c & 0x1f; min = 0x80; }
    else if ((c & 0xf0) == 0xe0) { n = 3; cp = c & 0x0f; min = 0x800; }
    else if ((c & 0xf8) == 0xf0) { n = 4; cp = c & 0x07; min = 0x10000; }
    else return -1;
    if (e - p < n) return -1;
    for (int i = 1; i < n; i++) {
        if ((p[i] & 0xc0) != 0x80) return -1;
        cp = cp << 6 | (p[i] & 0x3f);
    }
    if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return -1;
    return n;
}

/* a string starting at p (the quote); → the byte after it, or NULL */
static const char *vstring(const char *p, const char *e) {
    p++;
    while (p < e) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') return p + 1;
        if (c < 0x20) return NULL;
        if (c == '\\') {
            if (e - p < 2) return NULL;
            char x = p[1];
            if (x == 'u') {
                unsigned v;
                if (hex4(p + 2, e, &v)) return NULL;
                p += 6;
            } else if (strchr("\"\\/bfnrt", x) && x) {
                p += 2;
            } else {
                return NULL;
            }
            continue;
        }
        int l = utf8_len((const unsigned char *)p, (const unsigned char *)e);
        if (l < 0) return NULL;
        p += l;
    }
    return NULL;
}

static const char *vnumber(const char *p, const char *e) {
    if (p < e && *p == '-') p++;
    if (p >= e) return NULL;
    if (*p == '0') p++;
    else if (*p >= '1' && *p <= '9') { while (p < e && *p >= '0' && *p <= '9') p++; }
    else return NULL;
    if (p < e && *p == '.') {
        p++;
        if (p >= e || *p < '0' || *p > '9') return NULL;
        while (p < e && *p >= '0' && *p <= '9') p++;
    }
    if (p < e && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < e && (*p == '+' || *p == '-')) p++;
        if (p >= e || *p < '0' || *p > '9') return NULL;
        while (p < e && *p >= '0' && *p <= '9') p++;
    }
    return p;
}

int json_validate(const char *s, size_t n, char *why, size_t why_n) {
    const char *p = s, *e = s + n;
    char stack[JSON_DEPTH_MAX];
    int depth = 0;
    /* states: expecting a value (after '[' or ',' in an array, ':' in an object, at the start) */
    p = ws(p, e);
    for (;;) {
        /* a value at p */
        if (p >= e) WHY("the text ends where a value should be (byte %zu)", (size_t)(p - s));
        char c = *p;
        if (c == '{' || c == '[') {
            if (depth >= JSON_DEPTH_MAX) WHY("nested deeper than %d", JSON_DEPTH_MAX);
            stack[depth++] = c;
            p = ws(p + 1, e);
            if (p < e && *p == (c == '{' ? '}' : ']')) { depth--; p++; goto after_value; }
            if (c == '{') goto member;
            continue;
        } else if (c == '"') {
            p = vstring(p, e);
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            p = vnumber(p, e);
        } else if (e - p >= 4 && !memcmp(p, "true", 4)) {
            p += 4;
        } else if (e - p >= 5 && !memcmp(p, "false", 5)) {
            p += 5;
        } else if (e - p >= 4 && !memcmp(p, "null", 4)) {
            p += 4;
        } else {
            WHY("an unexpected byte at %zu", (size_t)(p - s));
        }
        if (!p) WHY("a bad string or number");
after_value:
        p = ws(p, e);
        if (!depth) {
            if (p != e) WHY("trailing data at byte %zu", (size_t)(p - s));
            return 0;
        }
        if (p >= e) WHY("the text ends inside a container");
        if (*p == ',') {
            p = ws(p + 1, e);
            if (stack[depth - 1] == '{') goto member;
            continue;
        }
        if (*p == (stack[depth - 1] == '{' ? '}' : ']')) {
            depth--;
            p++;
            goto after_value;
        }
        WHY("a missing comma or bracket at byte %zu", (size_t)(p - s));
member:
        if (p >= e || *p != '"') WHY("an object key isn't a string (byte %zu)", (size_t)(p - s));
        p = vstring(p, e);
        if (!p) WHY("a bad object key");
        p = ws(p, e);
        if (p >= e || *p != ':') WHY("a missing colon at byte %zu", (size_t)(p - s));
        p = ws(p + 1, e);
    }
}

JVal json_root(const char *s, size_t n) {
    JVal v = { ws(s, s + n), s + n };
    return v;
}

char jtype(JVal v) {
    if (!v.p || v.p >= v.end) return 0;
    char c = *v.p;
    if (c == '{' || c == '[' || c == '"' || c == 't' || c == 'f') return c;
    if (c == 'n') return 'z';
    return 'n';
}

/* the byte after the value at p (validated text) */
static const char *skip(const char *p, const char *e) {
    if (p >= e) return e;
    char c = *p;
    if (c == '"') {
        p++;
        while (p < e && *p != '"') p += *p == '\\' ? 2 : 1;
        return p < e ? p + 1 : e;
    }
    if (c == '{' || c == '[') {
        int depth = 0;
        while (p < e) {
            c = *p;
            if (c == '"') { p = skip(p, e); continue; }
            if (c == '{' || c == '[') depth++;
            else if (c == '}' || c == ']') { if (--depth == 0) return p + 1; }
            p++;
        }
        return e;
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
    return p;
}

int jobj_begin(JVal v, JIter *it) {
    if (jtype(v) != '{') return -1;
    it->p = v.p + 1;
    it->end = v.end;
    it->n = 0;
    return 0;
}
int jarr_begin(JVal v, JIter *it) {
    if (jtype(v) != '[') return -1;
    it->p = v.p + 1;
    it->end = v.end;
    it->n = 0;
    return 0;
}

int jobj_next(JIter *it, JVal *key, JVal *val) {
    const char *p = ws(it->p, it->end);
    if (p >= it->end || *p == '}') return 0;
    if (it->n && *p == ',') p = ws(p + 1, it->end);
    if (p >= it->end || *p != '"') return 0;
    key->p = p;
    key->end = it->end;
    p = ws(skip(p, it->end), it->end);
    if (p >= it->end || *p != ':') return 0;
    p = ws(p + 1, it->end);
    val->p = p;
    val->end = it->end;
    it->p = skip(p, it->end);
    it->n++;
    return 1;
}

int jarr_next(JIter *it, JVal *val) {
    const char *p = ws(it->p, it->end);
    if (p >= it->end || *p == ']') return 0;
    if (it->n && *p == ',') p = ws(p + 1, it->end);
    if (p >= it->end || *p == ']') return 0;
    val->p = p;
    val->end = it->end;
    it->p = skip(p, it->end);
    it->n++;
    return 1;
}

long jstr(JVal v, char *out, size_t cap) {
    if (jtype(v) != '"' || !cap) return -1;
    const char *p = v.p + 1, *e = v.end;
    size_t o = 0;
    while (p < e && *p != '"') {
        unsigned cp;
        if (*p == '\\') {
            if (e - p < 2) return -1;
            char x = p[1];
            p += 2;
            if (x == 'u') {
                if (hex4(p, e, &cp)) return -1;
                p += 4;
                if (cp >= 0xd800 && cp <= 0xdbff) {
                    unsigned lo;
                    if (e - p < 6 || p[0] != '\\' || p[1] != 'u' || hex4(p + 2, e, &lo) || lo < 0xdc00 || lo > 0xdfff) return -1;
                    p += 6;
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                    return -1;
                }
                if (!cp) return -1;
            } else {
                cp = x == 'n' ? '\n' : x == 't' ? '\t' : x == 'r' ? '\r' : x == 'b' ? '\b' : x == 'f' ? '\f' : (unsigned char)x;
            }
            char b[4];
            int n;
            if (cp < 0x80) { b[0] = (char)cp; n = 1; }
            else if (cp < 0x800) { b[0] = (char)(0xc0 | cp >> 6); b[1] = (char)(0x80 | (cp & 0x3f)); n = 2; }
            else if (cp < 0x10000) { b[0] = (char)(0xe0 | cp >> 12); b[1] = (char)(0x80 | ((cp >> 6) & 0x3f)); b[2] = (char)(0x80 | (cp & 0x3f)); n = 3; }
            else { b[0] = (char)(0xf0 | cp >> 18); b[1] = (char)(0x80 | ((cp >> 12) & 0x3f)); b[2] = (char)(0x80 | ((cp >> 6) & 0x3f)); b[3] = (char)(0x80 | (cp & 0x3f)); n = 4; }
            if (o + (size_t)n >= cap) return -1;
            memcpy(out + o, b, (size_t)n);
            o += (size_t)n;
        } else {
            if (o + 1 >= cap) return -1;
            out[o++] = *p++;
        }
    }
    out[o] = 0;
    return (long)o;
}

int jkey_eq(JVal key, const char *lit) {
    char b[256];
    long n = jstr(key, b, sizeof b);
    return n >= 0 && !strcmp(b, lit);
}

int jobj_pick(JVal v, const char *const *keys, int nkeys, JVal *outs) {
    JIter it;
    JVal k, val;
    for (int i = 0; i < nkeys; i++) outs[i].p = NULL, outs[i].end = v.end;
    if (jobj_begin(v, &it)) return -1;
    while (jobj_next(&it, &k, &val)) {
        char b[256];
        if (jstr(k, b, sizeof b) < 0) continue;
        for (int i = 0; i < nkeys; i++) {
            if (!strcmp(b, keys[i])) {
                if (outs[i].p) return -1;
                outs[i] = val;
                break;
            }
        }
    }
    return 0;
}

int jint(JVal v, long long *x) {
    if (jtype(v) != 'n') return -1;
    const char *p = v.p, *e = v.end;
    int neg = 0;
    if (p < e && *p == '-') { neg = 1; p++; }
    long long r = 0;
    int digits = 0;
    while (p < e && *p >= '0' && *p <= '9') {
        if (++digits > 16) return -1;
        r = r * 10 + (*p - '0');
        p++;
    }
    if (!digits || (p < e && (*p == '.' || *p == 'e' || *p == 'E'))) return -1;
    if (r > (1LL << 53)) return -1;
    *x = neg ? -r : r;
    return 0;
}
