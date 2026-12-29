/* wpwire.c — see wpwire.h. */
#include "wpwire.h"

#include <stdio.h>
#include <string.h>

/* the members, and which each op takes: a small letter is needed, a capital may be left out */
enum { K_KEY, K_ORIGIN, K_ID, K_USER, K_HOST, K_WHAT, K_PASSWORD, K_ON, K_PAIR, K_CODE, K_VAULT, K_V, K_OP, K_N };
static const char *const names[K_N] = { "key", "origin", "id", "user", "host", "what", "password", "on", "pair", "code", "vault", "v", "op" };
static const char letters[] = "koiuhwpnrc";
static const struct { const char *name, *takes; } ops[] = {
    { "", "" }, { "hello", "K" }, { "unlock", "KO" }, { "pair", "" }, { "code", "rc" }, { "site", "ko" }, { "logins", "ko" }, { "pick", "kow" },
    { "fill", "koiuhw" }, { "check", "koup" }, { "save", "koup" }, { "never", "kon" }, { "generate", "k" }, { "open", "" }, { "copy", "koiuh" }, { "lock", "k" },
};
#define OPS ((int)(sizeof ops / sizeof *ops))

void wp_wipe(WpReq *r) { explicit_bzero(r, sizeof *r); }

typedef struct { const char *s, *e; } P;

static void ws(P *p) { while (p->s < p->e && (*p->s == ' ' || *p->s == '\t' || *p->s == '\n' || *p->s == '\r')) p->s++; }
static int ch(P *p, char c) { ws(p); if (p->s < p->e && *p->s == c) { p->s++; return 1; } return 0; }

static int hex4(P *p, unsigned *v) {
    if (p->e - p->s < 4) return -1;
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c = *p->s++;
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        *v = *v << 4 | (unsigned)d;
    }
    return 0;
}

/* the bytes of a well-formed UTF-8 letter at s, or 0 */
static int utf8(const unsigned char *s, size_t n) {
    int k = s[0] < 0x80 ? 1 : s[0] >= 0xc2 && s[0] < 0xe0 ? 2 : (s[0] & 0xf0) == 0xe0 ? 3 : s[0] >= 0xf0 && s[0] < 0xf5 ? 4 : 0;
    if (!k || (size_t)k > n) return 0;
    for (int i = 1; i < k; i++) if ((s[i] & 0xc0) != 0x80) return 0;
    if ((s[0] == 0xe0 && s[1] < 0xa0) || (s[0] == 0xed && s[1] > 0x9f) || (s[0] == 0xf0 && s[1] < 0x90) || (s[0] == 0xf4 && s[1] > 0x8f)) return 0;
    return k;
}

static int put_utf8(unsigned v, char b[4]) {
    if (v < 0x80) { b[0] = (char)v; return 1; }
    int k = v < 0x800 ? 2 : v < 0x10000 ? 3 : 4;
    static const unsigned char lead[5] = { 0, 0, 0xc0, 0xe0, 0xf0 };
    for (int i = k - 1; i > 0; i--, v >>= 6) b[i] = (char)(0x80 | (v & 63));
    b[0] = (char)(lead[k] | v);
    return k;
}

/* a string into out (cap bytes with its NUL). A NUL inside, a lone surrogate, bad UTF-8 or one that doesn't fit: -1, never cut */
static int str(P *p, char *out, size_t cap) {
    size_t o = 0;
    if (!ch(p, '"')) return -1;
    while (p->s < p->e) {
        unsigned char c = (unsigned char)*p->s;
        char b[4];
        int k;
        if (c == '"') { p->s++; out[o] = 0; return 0; }
        if (c < 0x20) return -1;
        if (c == '\\') {
            static const char from[] = "\"\\/bfnrt", to[] = "\"\\/\b\f\n\r\t";
            if (++p->s >= p->e) return -1;
            char x = *p->s++;
            const char *at = x ? strchr(from, x) : NULL;
            unsigned v, w;
            if (at) { b[0] = to[at - from]; k = 1; }
            else if (x == 'u') {
                if (hex4(p, &v) || !v || (v >= 0xdc00 && v < 0xe000)) return -1;
                if (v >= 0xd800 && v < 0xdc00) {
                    if (p->e - p->s < 6 || p->s[0] != '\\' || p->s[1] != 'u') return -1;
                    p->s += 2;
                    if (hex4(p, &w) || w < 0xdc00 || w > 0xdfff) return -1;
                    v = 0x10000 + ((v - 0xd800) << 10) + (w - 0xdc00);
                }
                k = put_utf8(v, b);
            } else return -1;
        } else {
            k = utf8((const unsigned char *)p->s, (size_t)(p->e - p->s));
            if (!k) return -1;
            memcpy(b, p->s, (size_t)k);
            p->s += k;
        }
        if (o + (size_t)k + 1 > cap) return -1;
        memcpy(out + o, b, (size_t)k);
        o += (size_t)k;
    }
    return -1;
}

static int word(P *p, const char *w) {
    size_t n = strlen(w);
    ws(p);
    if ((size_t)(p->e - p->s) < n || memcmp(p->s, w, n)) return 0;
    p->s += n;
    return 1;
}

static int only(const char *s, const char *set, size_t len) { return strlen(s) == len && strspn(s, set) == len; }

static int parse(const char *s, size_t n, WpReq *r) {
    P p = { s, s + n };
    unsigned got = 0;
    char op[16] = "", name[16];
    int v = 0;
    memset(r, 0, sizeof *r);
    r->on = 1;
    if (n > WP_MAX || !ch(&p, '{')) return WP_BAD;
    const struct { char *b; size_t n; } to[K_N] = { [K_KEY] = { r->key, sizeof r->key }, [K_ORIGIN] = { r->origin, sizeof r->origin }, [K_ID] = { r->id, sizeof r->id },
        [K_USER] = { r->user, sizeof r->user }, [K_HOST] = { r->host, sizeof r->host }, [K_WHAT] = { r->what, sizeof r->what },
        [K_PASSWORD] = { r->password, sizeof r->password }, [K_PAIR] = { r->pair, sizeof r->pair }, [K_CODE] = { r->code, sizeof r->code },
        [K_VAULT] = { r->vault, sizeof r->vault }, [K_OP] = { op, sizeof op } };
    do {
        int k = 0;
        if (str(&p, name, sizeof name) || !ch(&p, ':')) return WP_BAD;
        while (k < K_N && strcmp(names[k], name)) k++;
        if (k == K_N || got & 1u << k) return WP_BAD;
        got |= 1u << k;
        if (to[k].b) { if (str(&p, to[k].b, to[k].n)) return WP_BAD; }
        else if (k == K_ON) { if (word(&p, "true")) r->on = 1; else if (word(&p, "false")) r->on = 0; else return WP_BAD; }
        else {
            ws(&p);
            const char *d = p.s;
            while (p.s < p.e && *p.s >= '0' && *p.s <= '9' && p.s - d < 4) v = v * 10 + (*p.s++ - '0');
            if (p.s == d) return WP_BAD;
        }
    } while (ch(&p, ','));
    if (!ch(&p, '}')) return WP_BAD;
    ws(&p);
    if (p.s != p.e || !(got & 1u << K_V) || !(got & 1u << K_OP)) return WP_BAD;
    if (v != WP_VERSION) return WP_OLD;
    for (r->op = 1; r->op < OPS && strcmp(ops[r->op].name, op); r->op++) { }
    if (r->op == OPS) return WP_BAD;
    unsigned need = 0, may = 1u << K_V | 1u << K_OP | 1u << K_VAULT;
    for (const char *t = ops[r->op].takes; *t; t++) {
        unsigned bit = 1u << (strchr(letters, *t | 0x20) - letters);
        may |= bit;
        if (*t & 0x20) need |= bit;
    }
    if ((got & need) != need || (got & ~may)) return WP_BAD;
    /* the ones with a form of their own: the rest is lord-vault's to judge */
    static const char hx[] = "0123456789abcdef";
#define GOT(k) (got & 1u << (k))
    if ((GOT(K_KEY) && !only(r->key, hx, 64)) || (GOT(K_ID) && !only(r->id, hx, 32)) || (GOT(K_PAIR) && !only(r->pair, hx, 32)) ||
        (GOT(K_CODE) && !only(r->code, "0123456789", 6)) || (GOT(K_WHAT) && strcmp(r->what, "login") && strcmp(r->what, "code")) ||
        (GOT(K_PASSWORD) && !r->password[0]) || (GOT(K_VAULT) && !r->vault[0])) return WP_BAD;
    if (!r->vault[0]) memcpy(r->vault, "main", 5);
    return 0;
}

int wp_parse(const char *s, size_t n, WpReq *r) {
    int k = parse(s, n, r);
    if (k) wp_wipe(r);
    return k;
}

/* ,"k":"v" with the escapes JSON needs. 0, or -1 when it doesn't fit */
static int put(char *out, size_t cap, size_t *o, const char *k, const char *v) {
    size_t at = *o;
    int w = snprintf(out + at, cap - at, ",\"%s\":\"", k);
    if (w < 0 || (size_t)w >= cap - at) return -1;
    at += (size_t)w;
    for (; *v; v++) {
        unsigned char c = (unsigned char)*v;
        if (at + 8 > cap) return -1;
        if (c == '"' || c == '\\') { out[at++] = '\\'; out[at++] = (char)c; }
        else if (c < 0x20) at += (size_t)snprintf(out + at, cap - at, "\\u%04x", c);
        else out[at++] = (char)c;
    }
    if (at + 2 > cap) return -1;
    out[at++] = '"';
    out[at] = 0;
    *o = at;
    return 0;
}

size_t wp_vault(const WpReq *r, const char *verb, const char *with, const char *more, char *out, size_t cap) {
    int w = snprintf(out, cap, "{\"op\":\"%s\",\"v\":\"main\"", verb);
    if (w < 0 || (size_t)w >= cap) return 0;
    size_t o = (size_t)w;
    for (; *with; with++) {
        int bad = 0;
        switch (*with) {
        case 'k': if (r->key[0]) bad = put(out, cap, &o, "key", r->key); break;
        case 'o': bad = put(out, cap, &o, "origin", r->origin); break;
        case 'i': bad = put(out, cap, &o, "id", r->id); break;
        case 'u': bad = put(out, cap, &o, "user", r->user); break;
        case 'h': bad = put(out, cap, &o, "host", r->host); break;
        case 'w': bad = put(out, cap, &o, "what", r->what); break;
        case 'p': bad = put(out, cap, &o, "password", r->password); break;
        case 'n': bad = o + 14 > cap; if (!bad) o += (size_t)snprintf(out + o, cap - o, ",\"on\":%s", r->on ? "true" : "false"); break;
        default: bad = 1;
        }
        if (bad) return 0;
    }
    w = snprintf(out + o, cap - o, "%s}", more);
    return w < 0 || (size_t)w >= cap - o ? 0 : o + (size_t)w;
}

const char *wp_answer(char *rep, size_t n, char *err, size_t errn) {
    static const char ok[] = "{\"ok\":true", no[] = "{\"error\":\"";
    size_t ol = sizeof ok - 1, nl = sizeof no - 1;
    if (n > ol && !strncmp(rep, ok, ol)) {
        if (rep[ol] == '}') return "{}";
        rep[ol] = '{';                                  /* it was the comma */
        return rep + ol;
    }
    size_t l = n > nl && !strncmp(rep, no, nl) ? strcspn(rep + nl, "\"") : 0;
    if (l && l < 40) snprintf(err, errn, "%.*s", (int)l, rep + nl); else snprintf(err, errn, "failed");
    return NULL;
}

long wp_copy(const char *a, char *out, size_t cap, int *secs) {
    P p = { a, a + strlen(a) };
    *secs = 0;
    if (!word(&p, "{\"seconds\":")) return -1;
    while (p.s < p.e && *p.s >= '0' && *p.s <= '9' && *secs < 1000) *secs = *secs * 10 + (*p.s++ - '0');
    if (*secs < 1 || *secs > 600 || !word(&p, ",\"password\":") || str(&p, out, cap) || !ch(&p, '}') || !out[0]) { explicit_bzero(out, cap); return -1; }
    return (long)strlen(out);
}
