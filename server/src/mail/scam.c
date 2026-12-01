/* scam.c — Mail's scam warnings, the fixed rules (scam.h, docs/MAIL.md "Scam warnings"). */
#include "scam.h"
#include "urlclean.h"
#include "safety_data.h"

#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const struct { uint32_t bit; const char *code; int weight; } REASONS[SCAM_NREASONS] = {
    { SCAM_BRAND, "brand", 4 },
    { SCAM_NAME_EMAIL, "name-email", 4 },
    { SCAM_USUAL_DOMAIN, "usual-domain", 2 },
    { SCAM_SPF, "spf", 1 },
    { SCAM_DKIM, "dkim", 1 },
    { SCAM_DMARC, "dmarc", 3 },
    { SCAM_LOOKALIKE, "lookalike", 4 },
    { SCAM_PUNYCODE, "punycode", 3 },
    { SCAM_REPLYTO, "replyto", 1 },
    { SCAM_REPLYTO_FREE, "replyto-free", 3 },
    { SCAM_LINKS, "links", 3 },
    { SCAM_LINK_LOOKALIKE, "link-lookalike", 3 },
    { SCAM_ATT_RISKY, "att-risky", 3 },
    { SCAM_ATT_MACRO, "att-macro", 3 },
    { SCAM_ATT_DOUBLE, "att-double", 4 },
    { SCAM_ATT_ARCHIVE, "att-archive", 3 },
    { SCAM_URGENT, "urgent", 2 },
    { SCAM_FIRST, "first", 1 },
    { SCAM_NEW_DOMAIN, "new-domain", 2 },
    { SCAM_SIG_BAD, "sig-bad", 3 },
    { SCAM_LUMO, "lumo", 2 },
};

const char *scam_code(uint32_t r) {
    for (int i = 0; i < SCAM_NREASONS; i++) if (REASONS[i].bit == r) return REASONS[i].code;
    return NULL;
}

static void level(ScamOut *o) { o->level = o->score >= 4 ? 2 : o->score >= 3 ? 1 : 0; }

void scam_add(ScamOut *o, uint32_t r, int w) {
    if (o->reasons & r) return;
    int i = 0;
    while (i < SCAM_NREASONS && REASONS[i].bit != r) i++;
    if (i == SCAM_NREASONS) return;
    o->reasons |= r;
    o->score += w >= 0 ? w : REASONS[i].weight;
    if (o->score > 99) o->score = 99;
    level(o);
    if (o->reasons) o->verified = 0;
}

static void cpy(char *d, size_t cap, const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n >= cap) n = cap - 1;
    if (n) memcpy(d, s, n);
    d[n] = 0;
}

/* ---- folding ---- */

static uint32_t utf8_next(const unsigned char **p) {
    const unsigned char *s = *p;
    uint32_t c = s[0];
    int n = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : -1;
    if (n < 0) { *p = s + 1; return 0xfffd; }
    if (n) c &= 0x3f >> n;
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xc0) != 0x80) { *p = s + i; return 0xfffd; }
        c = (c << 6) | (s[i] & 0x3f);
    }
    *p = s + n + 1;
    return c;
}

/* script: 1 Latin, 2 Cyrillic, 3 Greek, 0 other */
static char fold_cp(uint32_t c, int *script) {
    *script = 0;
    if (c < 0x80) {
        if (isalpha((int)c)) { *script = 1; return (char)tolower((int)c); }
        if (isdigit((int)c)) return (char)c;
        return c == '.' || c == '-' || c == '@' || c == '_' ? (char)c : ' ';
    }
    if (c == 0xad || (c >= 0x200b && c <= 0x200f) || c == 0x2060 || c == 0xfeff || (c >= 0x202a && c <= 0x202e)) return 0;   /* invisible */
    if (c >= 0xff21 && c <= 0xff3a) { *script = 1; return (char)('a' + c - 0xff21); }
    if (c >= 0xff41 && c <= 0xff5a) { *script = 1; return (char)('a' + c - 0xff41); }
    if (c >= 0xff10 && c <= 0xff19) return (char)('0' + c - 0xff10);
    if (c >= 0xc0 && c <= 0x17f) {
        static const char L1[] = "aaaaaaaceeeeiiiidnooooo ouuuuyts" "aaaaaaaceeeeiiiidnooooo ouuuuyty";
        *script = 1;
        if (c < 0x100) { char r = L1[c - 0xc0]; if (r == ' ') *script = 0; return r; }
        /* Latin Extended-A: by pairs, base letters in order */
        static const char EA[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiijjjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
        size_t k = c - 0x100;
        return k < sizeof EA - 1 ? EA[k] : 'x';
    }
    if (c >= 0x400 && c <= 0x4ff) {
        *script = 2;
        switch (c) {
        case 0x430: case 0x410: return 'a';
        case 0x412: case 0x432: return 'b';
        case 0x441: case 0x421: return 'c';
        case 0x435: case 0x415: case 0x450: case 0x451: return 'e';
        case 0x43d: case 0x41d: return 'h';
        case 0x456: case 0x406: return 'i';
        case 0x458: case 0x408: return 'j';
        case 0x43a: case 0x41a: return 'k';
        case 0x43c: case 0x41c: return 'm';
        case 0x43e: case 0x41e: return 'o';
        case 0x440: case 0x420: return 'p';
        case 0x455: case 0x405: return 's';
        case 0x442: case 0x422: return 't';
        case 0x443: case 0x423: case 0x4af: return 'y';
        case 0x445: case 0x425: return 'x';
        case 0x4bb: return 'h';
        case 0x501: return 'd';
        default: return '~';            /* a Cyrillic letter with no Latin twin */
        }
    }
    if (c == 0x501) { *script = 2; return 'd'; }
    if (c >= 0x370 && c <= 0x3ff) {
        *script = 3;
        switch (c) {
        case 0x3b1: case 0x391: return 'a';
        case 0x392: case 0x3b2: return 'b';
        case 0x395: case 0x3b5: return 'e';
        case 0x397: return 'h';
        case 0x399: case 0x3b9: return 'i';
        case 0x39a: case 0x3ba: return 'k';
        case 0x39c: return 'm';
        case 0x39d: case 0x3bd: return 'v';
        case 0x39f: case 0x3bf: return 'o';
        case 0x3a1: case 0x3c1: return 'p';
        case 0x3a4: case 0x3c4: return 't';
        case 0x3a5: case 0x3c5: return 'u';
        case 0x3a7: case 0x3c7: return 'x';
        case 0x396: return 'z';
        default: return '~';
        }
    }
    if (c == 0x261) { *script = 1; return 'g'; }
    if (c == 0x131) { *script = 1; return 'i'; }
    return ' ';
}

static void fold_cps(const uint32_t *cp, size_t n, char *out, size_t cap, int *mixed) {
    size_t o = 0;
    int seen[4] = { 0 };
    for (size_t i = 0; i < n && o + 1 < cap; i++) {
        int sc;
        char ch = fold_cp(cp[i], &sc);
        seen[sc] = 1;
        if (!ch) continue;
        if (ch == ' ' && (!o || out[o - 1] == ' ')) continue;
        out[o++] = ch;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    if (mixed) *mixed = seen[1] && (seen[2] || seen[3]);
}

void scam_fold(const char *in, char *out, size_t cap, int *mixed) {
    if (!cap) return;
    out[0] = 0;
    if (mixed) *mixed = 0;
    if (!in) return;
    size_t n = strlen(in);
    if (n > 4096) n = 4096;
    uint32_t *cp = malloc((n + 1) * sizeof *cp);
    if (!cp) return;
    size_t k = 0;
    const unsigned char *p = (const unsigned char *)in, *e = p + n;
    while (p < e && *p) cp[k++] = utf8_next(&p);
    fold_cps(cp, k, out, cap, mixed);
    free(cp);
}

/* ---- punycode (RFC 3492), for one label without its "xn--" ---- */

static int puny_decode(const char *in, size_t n, uint32_t *out, size_t *on, size_t cap) {
    const uint32_t base = 36, tmin = 1, tmax = 26, skew = 38, damp = 700;
    uint32_t nn = 128, i = 0, bias = 72;
    size_t b = 0, o = 0;
    for (size_t j = 0; j < n; j++) if (in[j] == '-') b = j;
    if (b > 0) {
        if (b > cap) return 0;
        for (size_t j = 0; j < b; j++) { if ((unsigned char)in[j] >= 0x80) return 0; out[o++] = (unsigned char)in[j]; }
        b++;
    }
    for (size_t in_i = b; in_i < n;) {
        uint32_t oldi = i, w = 1;
        for (uint32_t k = base;; k += base) {
            if (in_i >= n) return 0;
            int c = tolower((unsigned char)in[in_i++]);
            uint32_t d = c >= 'a' && c <= 'z' ? (uint32_t)(c - 'a') : c >= '0' && c <= '9' ? (uint32_t)(c - '0' + 26) : base;
            if (d >= base) return 0;
            if (d > (0x7fffffffu - i) / w) return 0;
            i += d * w;
            uint32_t t = k <= bias ? tmin : k >= bias + tmax ? tmax : k - bias;
            if (d < t) break;
            if (w > 0x7fffffffu / (base - t)) return 0;
            w *= base - t;
        }
        /* adapt */
        uint32_t delta = oldi == 0 ? (i - oldi) / damp : (i - oldi) / 2, kk = 0;
        delta += delta / (uint32_t)(o + 1);
        while (delta > ((base - tmin) * tmax) / 2) { delta /= base - tmin; kk += base; }
        bias = kk + (base - tmin + 1) * delta / (delta + skew);
        if (i / (uint32_t)(o + 1) > 0x10ffff - nn) return 0;
        nn += i / (uint32_t)(o + 1);
        i %= (uint32_t)(o + 1);
        if (o >= cap) return 0;
        memmove(out + i + 1, out + i, (o - i) * sizeof *out);
        out[i++] = nn;
        o++;
    }
    *on = o;
    return 1;
}

void scam_host_skeleton(const char *host, char *out, size_t cap, int *mixed) {
    if (!cap) return;
    out[0] = 0;
    if (mixed) *mixed = 0;
    if (!host) return;
    uint32_t cp[300];
    size_t k = 0;
    const char *p = host;
    while (*p && k < 290) {
        size_t ll = strcspn(p, ".");
        if (ll > 4 && !strncasecmp(p, "xn--", 4)) {
            size_t on = 0;
            if (puny_decode(p + 4, ll - 4, cp + k, &on, 290 - k)) k += on;
            else for (size_t j = 0; j < ll && k < 290; j++) cp[k++] = (unsigned char)p[j];
        } else {
            const unsigned char *u = (const unsigned char *)p, *ue = u + ll;
            while (u < ue && k < 290) cp[k++] = utf8_next(&u);
        }
        p += ll;
        if (*p == '.') { if (k < 290) cp[k++] = '.'; p++; }
    }
    fold_cps(cp, k, out, cap, mixed);
}

/* ---- lookalike domains ---- */

/* the skeleton of a label: letters that look alike made one (0→o, 1/i→l, 3→e, 5→s, rn→m, vv→w, cl→d) */
static void skel(const char *in, char *out, size_t cap) {
    size_t o = 0;
    for (const char *c = in; *c && o + 1 < cap; c++) {
        char ch = *c;
        if (ch == 'r' && c[1] == 'n') { out[o++] = 'm'; c++; continue; }
        if (ch == 'v' && c[1] == 'v') { out[o++] = 'w'; c++; continue; }
        if (ch == 'c' && c[1] == 'l') { out[o++] = 'd'; c++; continue; }
        if (ch == '0') ch = 'o';
        else if (ch == '1' || ch == 'i' || ch == '!' || ch == '|') ch = 'l';
        else if (ch == '3') ch = 'e';
        else if (ch == '5') ch = 's';
        else if (ch == '-' || ch == '_') continue;
        out[o++] = ch;
    }
    out[o] = 0;
}

/* exactly one edit apart: a letter changed, added, removed, or two neighbours swapped (O(n)) */
static int one_edit(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    if (la > lb) { const char *t = a; a = b; b = t; size_t tl = la; la = lb; lb = tl; }
    if (lb - la > 1) return 0;
    size_t i = 0;
    while (i < la && a[i] == b[i]) i++;
    if (i == la) return lb == la + 1;                            /* one letter added at the end (equal strings are not) */
    if (la == lb) {
        if (!strcmp(a + i + 1, b + i + 1)) return 1;             /* changed */
        return i + 1 < la && a[i] == b[i + 1] && a[i + 1] == b[i] && !strcmp(a + i + 2, b + i + 2);   /* swapped */
    }
    return !strcmp(a + i, b + i + 1);                            /* added */
}

/* the first label of a registrable domain ("bancogalicia" of "bancogalicia.com.ar") */
static void first_label(const char *dom, char *out, size_t cap) {
    size_t n = strcspn(dom, ".");
    if (n >= cap) n = cap - 1;
    memcpy(out, dom, n);
    out[n] = 0;
}

/* a domain prepared for comparing: its folded skeleton, its first label and that label's letter skeleton */
typedef struct { char sk[160], label[80], kskel[80]; size_t len; } Look;

static void look_prep(const char *dom, Look *l) {
    scam_host_skeleton(dom, l->sk, sizeof l->sk, NULL);
    first_label(l->sk, l->label, sizeof l->label);
    skel(l->label, l->kskel, sizeof l->kskel);
    l->len = strlen(l->label);
}

static int look_like(const Look *d, const Look *r) {
    if (!d->sk[0] || !r->sk[0]) return 0;
    if (!strcmp(d->sk, r->sk)) return 1;                         /* the same once decoded and folded: xn--pypal-4ve.com */
    size_t lrn = r->len;
    if (lrn < 4) return 0;
    if (!strcmp(d->label, r->label)) return 0;                   /* the same name under another ending (paypal.de): not a lookalike */
    if (!strcmp(d->kskel, r->kskel)) return 1;                   /* paypa1, rnicrosoft */
    if (lrn >= 6 && one_edit(d->label, r->label)) return 1;     /* paypall, amazom */
    /* the brand inside another name: paypal-secure, secure-paypal, paypalsupport (not a longer word: only at a hyphen,
     * or the label starts with it and is at most 8 letters longer) */
    if (lrn >= 5) {
        const char *f = strstr(d->label, r->label);
        if (f) {
            size_t pre = (size_t)(f - d->label), post = strlen(f + lrn);
            if ((pre && d->label[pre - 1] == '-') || (post && f[lrn] == '-')) return 1;
            if (!pre && post && post <= 8) return 1;
        }
    }
    return 0;
}

int scam_lookalike(const char *dom, const char *real) {
    if (!dom || !real || !*dom || !*real || !strcmp(dom, real)) return 0;
    Look d, r;
    look_prep(dom, &d);
    look_prep(real, &r);
    return look_like(&d, &r);
}

/* the brands' domains, prepared once (the list is fixed) */
#define BRAND_DOMS_MAX 256
static Look brand_look[BRAND_DOMS_MAX];
static const char *brand_dom[BRAND_DOMS_MAX];
static int nbrand_look;
static pthread_once_t brand_once = PTHREAD_ONCE_INIT;
static void brand_prep(void) {
    for (size_t b = 0; b < sizeof SAFETY_BRANDS / sizeof SAFETY_BRANDS[0]; b++)
        for (const char *d = SAFETY_BRANDS[b].domains; *d && nbrand_look < BRAND_DOMS_MAX; d += strlen(d) + 1) {
            brand_dom[nbrand_look] = d;
            look_prep(d, &brand_look[nbrand_look++]);
        }
}

/* a lookalike of a brand's domain or of one the person knows; the domain it imitates into like */
typedef struct { Look *l; int n, ready; } FamLooks;     /* the person's domains, prepared once per check */

static int lookalike_any(const char *base, const ScamIn *in, FamLooks *fl, char *like, size_t cap) {
    if (!base[0]) return 0;
    pthread_once(&brand_once, brand_prep);
    for (int i = 0; i < nbrand_look; i++) if (url_host_under(base, brand_dom[i])) return 0;   /* the brand's own */
    for (int i = 0; i < in->nfamiliar; i++) if (in->familiar[i] && !strcmp(in->familiar[i], base)) return 0;
    Look d;
    look_prep(base, &d);
    for (int i = 0; i < nbrand_look; i++) if (look_like(&d, &brand_look[i])) { cpy(like, cap, brand_dom[i]); return 1; }
    if (!fl->ready) {
        fl->ready = 1;
        fl->l = in->nfamiliar > 0 ? malloc(sizeof *fl->l * (size_t)in->nfamiliar) : NULL;
        for (int i = 0; fl->l && i < in->nfamiliar; i++) {
            const char *f = in->familiar[i];
            if (f && strlen(f) >= 8) look_prep(f, &fl->l[i]);   /* short known names would match too much */
            else fl->l[i].sk[0] = 0;
        }
    }
    size_t bl = strlen(d.sk);
    for (int i = 0; fl->l && i < in->nfamiliar; i++) {
        const Look *f = &fl->l[i];
        if (!f->sk[0]) continue;
        size_t ll = strlen(f->sk);
        if (ll > bl + 2 || bl > ll + 2) continue;               /* only near names: one letter, a skeleton */
        if (strcmp(base, in->familiar[i]) && look_like(&d, f)) { cpy(like, cap, in->familiar[i]); return 1; }
    }
    return 0;
}

/* a brand's domain as the start of a longer host: paypal.com.secure-login.net */
static int brand_in_host(const char *host, const char *base, char *like, size_t cap) {
    if (!host || !base[0]) return 0;
    /* a brand's own domain first, whatever its place in the list: mercadolibre.com.ar starts with mercadolibre.com and
     * is Mercado Libre's own (QA of 0.8.9.6.4~ws200: its mail was called a scam) */
    for (size_t b = 0; b < sizeof SAFETY_BRANDS / sizeof SAFETY_BRANDS[0]; b++)
        for (const char *d = SAFETY_BRANDS[b].domains; *d; d += strlen(d) + 1)
            if (url_host_under(base, d)) return 0;
    for (size_t b = 0; b < sizeof SAFETY_BRANDS / sizeof SAFETY_BRANDS[0]; b++)
        for (const char *d = SAFETY_BRANDS[b].domains; *d; d += strlen(d) + 1) {
            size_t dl = strlen(d);
            for (const char *f = strstr(host, d); f; f = strstr(f + 1, d))
                if ((f == host || f[-1] == '.') && f[dl] == '.') { cpy(like, cap, d); return 1; }
        }
    return 0;
}

/* ---- brands ---- */

/* is `w` a whole word (or phrase) of the folded text t? */
static int has_word(const char *t, const char *w) {
    size_t wl = strlen(w);
    if (!wl) return 0;
    for (const char *f = strstr(t, w); f; f = strstr(f + 1, w)) {
        int before = f == t || !isalnum((unsigned char)f[-1]);
        int after = !isalnum((unsigned char)f[wl]);
        if (before && after) return 1;
    }
    return 0;
}

int scam_brand_match(const char *name) {
    char f[512];
    scam_fold(name, f, sizeof f, NULL);
    if (!f[0]) return -1;
    for (size_t b = 0; b < sizeof SAFETY_BRANDS / sizeof SAFETY_BRANDS[0]; b++)
        for (const char *n = SAFETY_BRANDS[b].names; *n; n += strlen(n) + 1)
            if (has_word(f, n)) return (int)b;
    return -1;
}

int scam_brand_domain(int brand, const char *base) {
    if (brand < 0 || brand >= (int)(sizeof SAFETY_BRANDS / sizeof SAFETY_BRANDS[0]) || !base) return 0;
    for (const char *d = SAFETY_BRANDS[brand].domains; *d; d += strlen(d) + 1) if (url_host_under(base, d)) return 1;
    return 0;
}

static int free_mail(const char *base) {
    for (int i = 0; SAFETY_FREE_MAIL[i]; i++) if (!strcmp(base, SAFETY_FREE_MAIL[i])) return 1;
    return 0;
}

static void email_host(const char *email, char *out, size_t cap) {
    out[0] = 0;
    const char *at = email ? strrchr(email, '@') : NULL;
    if (!at) return;
    size_t n = 0;
    for (const char *c = at + 1; *c && *c != '>' && *c != ' ' && n + 1 < cap; c++) out[n++] = (char)tolower((unsigned char)*c);
    out[n] = 0;
}

static void email_base(const char *email, char *out, size_t cap) {
    out[0] = 0;
    const char *at = email ? strrchr(email, '@') : NULL;
    if (!at) return;
    char h[256];
    size_t n = 0;
    for (const char *c = at + 1; *c && *c != '>' && *c != ' ' && n + 1 < sizeof h; c++) h[n++] = (char)tolower((unsigned char)*c);
    h[n] = 0;
    url_base_domain(h, out, cap);
}

/* ---- Authentication-Results ---- */

/* skips blanks and (nested) comments */
static const char *cfws(const char *p) {
    for (;;) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p != '(') return p;
        int depth = 0;
        do {
            if (*p == '\\' && p[1]) { p += 2; continue; }
            if (*p == '(') depth++;
            else if (*p == ')') depth--;
            p++;
        } while (*p && depth > 0);
    }
}

/* a token (or a quoted string) into out; what follows */
static const char *token(const char *p, char *out, size_t cap, const char *stops) {
    size_t n = 0;
    p = cfws(p);
    if (*p == '"') {
        p++;
        while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; if (n + 1 < cap) out[n++] = *p; p++; }
        if (*p == '"') p++;
    } else {
        while (*p && !strchr(stops, *p) && *p != ' ' && *p != '\t' && *p != '(' && *p != '\r' && *p != '\n') {
            if (n + 1 < cap) out[n++] = (char)tolower((unsigned char)*p);
            p++;
        }
    }
    out[n] = 0;
    return p;
}

static int result_of(const char *r) {
    if (!strcmp(r, "pass")) return SCAM_AUTH_PASS;
    if (!strcmp(r, "fail") || !strcmp(r, "hardfail")) return SCAM_AUTH_FAIL;
    if (!strcmp(r, "softfail")) return SCAM_AUTH_SOFTFAIL;
    return SCAM_AUTH_OTHER;
}

int scam_auth_parse(const char *v, ScamAuth *a) {
    memset(a, 0, sizeof *a);
    if (!v) return 0;
    const char *p = token(v, a->authserv, sizeof a->authserv, ";");
    if (!a->authserv[0]) return 0;
    /* an optional version number */
    p = cfws(p);
    if (isdigit((unsigned char)*p)) while (isdigit((unsigned char)*p)) p++;
    int dkim_any = 0, dkim_fail = 0;
    for (int guard = 0; guard < 64; guard++) {
        p = cfws(p);
        if (*p != ';') break;
        p++;
        char method[32], res[32];
        p = token(p, method, sizeof method, "=;/");
        if (*p == '/') { char ver[8]; p = token(p + 1, ver, sizeof ver, "=;"); }
        p = cfws(p);
        if (*p != '=') { if (!strcmp(method, "none")) break; continue; }
        p = token(p + 1, res, sizeof res, ";");
        int r = result_of(res);
        char dom[128] = "";
        /* the properties: ptype.property=value */
        for (int g2 = 0; g2 < 32; g2++) {
            const char *q = cfws(p);
            if (!*q || *q == ';') { p = q; break; }
            char prop[48], val[160];
            q = token(q, prop, sizeof prop, "=;");
            q = cfws(q);
            if (*q != '=') { p = q; if (!prop[0]) { if (*p) p++; } continue; }
            q = token(q + 1, val, sizeof val, ";");
            p = q;
            const char *at = strrchr(val, '@');
            const char *d = at ? at + 1 : val;
            if ((!strcmp(method, "dkim") && (!strcmp(prop, "header.d") || (!strcmp(prop, "header.i") && !dom[0]))) ||
                (!strcmp(method, "spf") && (!strcmp(prop, "smtp.mailfrom") || (!strcmp(prop, "smtp.helo") && !dom[0]))))
                cpy(dom, sizeof dom, d);
        }
        for (char *c = dom; *c; c++) *c = (char)tolower((unsigned char)*c);
        if (!strcmp(method, "spf")) { if (!a->spf) { a->spf = r; cpy(a->spf_domain, sizeof a->spf_domain, dom); } }
        else if (!strcmp(method, "dmarc")) { if (!a->dmarc) a->dmarc = r; }
        else if (!strcmp(method, "dkim")) {
            dkim_any = 1;
            if (r == SCAM_AUTH_PASS) { if (a->ndkim_pass < SCAM_DKIM_MAX && dom[0]) cpy(a->dkim_pass[a->ndkim_pass++], 128, dom); }
            else if (r == SCAM_AUTH_FAIL) dkim_fail = 1;
        }
    }
    a->dkim = a->ndkim_pass ? SCAM_AUTH_PASS : dkim_fail ? SCAM_AUTH_FAIL : dkim_any ? SCAM_AUTH_OTHER : SCAM_AUTH_NONE;
    a->found = 1;
    return 1;
}

/* the header fields in order: name and unfolded value (malloc) of the next one, or 0 at the end */
static int next_field(const char *h, size_t hl, size_t *pos, char *name, size_t ncap, char **val) {
    *val = NULL;
    while (*pos < hl) {
        size_t s = *pos;
        /* the field ends at a line break not followed by a blank */
        size_t e = s;
        for (;;) {
            while (e < hl && h[e] != '\n') e++;
            if (e + 1 < hl && (h[e + 1] == ' ' || h[e + 1] == '\t')) { e++; continue; }
            break;
        }
        *pos = e < hl ? e + 1 : hl;
        const char *colon = memchr(h + s, ':', e - s);
        if (!colon || h[s] == ' ' || h[s] == '\t') continue;
        size_t nl = (size_t)(colon - (h + s));
        if (nl >= ncap) continue;
        memcpy(name, h + s, nl);
        name[nl] = 0;
        size_t vs = (size_t)(colon + 1 - h), vl = e - vs;
        if (vl > 16384) vl = 16384;
        char *v = malloc(vl + 1);
        if (!v) return 0;
        size_t k = 0;
        for (size_t i = 0; i < vl; i++) { char c = h[vs + i]; if (c == '\r' || c == '\n') c = ' '; v[k++] = c ? c : ' '; }
        v[k] = 0;
        *val = v;
        return 1;
    }
    return 0;
}

/* The host a Received field's "by" clause names (RFC 5322 3.6.7, RFC 5321 4.4): the word after the word "by", outside
 * comments and quoted strings, lower case; "" when there is none or it is an address literal. */
void scam_received_by(const char *v, char *out, size_t cap) {
    out[0] = 0;
    const char *p = v;
    int next_is_host = 0;
    for (int guard = 0; guard < 64 && *p; guard++) {
        p = cfws(p);
        if (!*p || *p == ';') break;
        char w[256];
        const char *q = token(p, w, sizeof w, ";");
        if (q == p) { p++; continue; }                /* a stray character */
        p = q;
        if (next_is_host) {
            if (w[0] == '[' || strchr(w, ':')) return;  /* [1.2.3.4], 2002:a05:… */
            const char *ld = strrchr(w, '.');
            if (!ld || !isalpha((unsigned char)ld[1])) return;
            for (const char *c = w; *c; c++) if (!isalnum((unsigned char)*c) && *c != '.' && *c != '-') return;
            cpy(out, cap, w);
            return;
        }
        if (!strcmp(w, "by")) next_is_host = 1;
    }
}

/* authserv-ids a provider writes that are not its inbound host's name, by the account's IMAP server (exact names) */
static const struct { const char *imap; const char *authserv; } PROVIDER_AUTHSERV[] = {
    { "imap.gmail.com", "mx.google.com" },
    { "imap.googlemail.com", "mx.google.com" },
};

int scam_auth(const char *hdr, size_t hl, const char *acct_host, ScamAuth *out) {
    memset(out, 0, sizeof *out);
    if (!hdr) return 0;
    char provider[128] = "";
    if (acct_host) {
        char lo[256];
        cpy(lo, sizeof lo, acct_host);
        for (char *c = lo; *c; c++) *c = (char)tolower((unsigned char)*c);
        for (size_t i = 0; i < sizeof PROVIDER_AUTHSERV / sizeof PROVIDER_AUTHSERV[0]; i++)
            if (!strcmp(lo, PROVIDER_AUTHSERV[i].imap)) cpy(provider, sizeof provider, PROVIDER_AUTHSERV[i].authserv);
    }
    /* Top down, the fields above (and with) the first Received that names its host were written by the person's
     * provider: nothing can be added above them once the message arrived. The topmost Authentication-Results among them
     * counts, and only when its authserv-id is exactly that host or the provider's known one; everything below came with
     * the message and is ignored. */
    size_t pos = 0;
    char name[64], by[200] = "";
    char *v;
    ScamAuth first;
    int have = 0, nrec = 0;
    while (next_field(hdr, hl, &pos, name, sizeof name, &v)) {
        if (!strcasecmp(name, "Authentication-Results") && !have) {
            if (scam_auth_parse(v, &first)) have = 1;
        } else if (!strcasecmp(name, "Received")) {
            scam_received_by(v, by, sizeof by);
            if (by[0] || ++nrec >= 10) { free(v); break; }
        }
        free(v);
    }
    if (!have) return 0;
    for (char *c = first.authserv; *c; c++) *c = (char)tolower((unsigned char)*c);
    if ((by[0] && !strcmp(first.authserv, by)) || (provider[0] && !strcmp(first.authserv, provider))) { *out = first; return 1; }
    return 0;
}

/* ---- attachments ---- */

static const char *const RISKY[] = { "html", "htm", "shtml", "xhtml", "mht", "mhtml", "svg", "js", "jse", "vbs", "vbe", "wsf", "wsh",
    "hta", "exe", "scr", "com", "pif", "bat", "cmd", "msi", "msix", "msp", "lnk", "url", "iso", "img", "vhd", "vhdx", "jar", "ps1",
    "psm1", "reg", "cpl", "appx", "appxbundle", "dll", "chm", "application", "gadget", "inf", "scf", "sh", "apk", "dmg", "pkg",
    "desktop", "one", "xll", "iqy", "slk", NULL };
static const char *const PROGRAM[] = { "exe", "scr", "com", "pif", "bat", "cmd", "msi", "js", "jse", "vbs", "vbe", "wsf", "hta",
    "lnk", "ps1", "jar", "cpl", "dll", "reg", "apk", "sh", "desktop", NULL };
static const char *const MACRO[] = { "docm", "dotm", "xlsm", "xltm", "xlsb", "xlam", "pptm", "potm", "ppsm", "sldm", "ppam", NULL };
static const char *const DOCLIKE[] = { "pdf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "odt", "ods", "txt", "rtf", "jpg",
    "jpeg", "png", "gif", "csv", "zip", "mp3", "mp4", NULL };

static int in_list(const char *ext, const char *const *l) {
    for (int i = 0; l[i]; i++) if (!strcmp(ext, l[i])) return 1;
    return 0;
}

/* the last (and the one before) extension of a file name, folded; trailing dots and blanks ignored */
static void exts(const char *name, char *last, char *prev, size_t cap) {
    last[0] = prev[0] = 0;
    char f[400];
    scam_fold(name, f, sizeof f, NULL);
    size_t n = strlen(f);
    while (n && (f[n - 1] == '.' || f[n - 1] == ' ')) f[--n] = 0;
    char *d = strrchr(f, '.');
    if (!d) return;
    cpy(last, cap, d + 1);
    *d = 0;
    char *d2 = strrchr(f, '.');
    if (d2 && strlen(d2 + 1) <= 5) cpy(prev, cap, d2 + 1);
}

static int has_rlo(const char *s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if (p[0] == 0xe2 && p[1] == 0x80 && (p[2] == 0xae || p[2] == 0xab || p[2] == 0x8f)) return 1;   /* U+202E/202B/200F */
        else if (p[0] == 0xe2 && p[1] == 0x81 && (p[2] == 0xa7 || p[2] == 0xa8)) return 1;              /* U+2067/2068 */
    return 0;
}

int scam_zip_names(const unsigned char *d, size_t n, int max, void (*cb)(void *u, const char *name), void *u) {
    if (!d || n < 22) return 0;
    /* the end of central directory record: within the last 64 KiB + 22 bytes */
    size_t lo = n > 65557 ? n - 65557 : 0, e = (size_t)-1;
    for (size_t i = n - 22 + 1; i-- > lo;) if (d[i] == 'P' && d[i + 1] == 'K' && d[i + 2] == 5 && d[i + 3] == 6) { e = i; break; }
    if (e == (size_t)-1) return 0;
    uint32_t cnt = (uint32_t)d[e + 10] | (uint32_t)d[e + 11] << 8;
    uint32_t off = (uint32_t)d[e + 16] | (uint32_t)d[e + 17] << 8 | (uint32_t)d[e + 18] << 16 | (uint32_t)d[e + 19] << 24;
    size_t p = off;
    int k = 0;
    for (uint32_t i = 0; i < cnt && k < max; i++) {
        if (p > n || n - p < 46 || d[p] != 'P' || d[p + 1] != 'K' || d[p + 2] != 1 || d[p + 3] != 2) break;
        size_t nl = (size_t)d[p + 28] | (size_t)d[p + 29] << 8;
        size_t xl = (size_t)d[p + 30] | (size_t)d[p + 31] << 8;
        size_t cl = (size_t)d[p + 32] | (size_t)d[p + 33] << 8;
        if (n - p - 46 < nl) break;
        char nm[512];
        size_t c = nl < sizeof nm - 1 ? nl : sizeof nm - 1;
        for (size_t j = 0; j < c; j++) nm[j] = d[p + 46 + j] ? (char)d[p + 46 + j] : '_';
        nm[c] = 0;
        cb(u, nm);
        k++;
        size_t step = 46 + nl + xl + cl;
        if (n - p < step) break;
        p += step;
    }
    return k;
}

/* ---- urgency with a request ---- */

static int phrases(const char *t, const char *const *list) {
    for (int i = 0; list[i]; i++) if (has_word(t, list[i])) return 1;
    return 0;
}

/* ---- the check ---- */

void scam_check(const ScamIn *in, ScamOut *o) {
    memset(o, 0, sizeof *o);
    FamLooks fam = { NULL, 0, 0 };
    email_base(in->from_email, o->domain, sizeof o->domain);
    scam_auth(in->hdr, in->hlen, in->acct_host, &o->auth);
    const ScamAuth *au = &o->auth;
    int dmarc_pass = au->found && au->dmarc == SCAM_AUTH_PASS;

    /* the display name */
    int brand = scam_brand_match(in->from_name);
    if (brand >= 0 && o->domain[0] && !scam_brand_domain(brand, o->domain) && !in->brand_learned && !in->sender_known) {
        cpy(o->brand, sizeof o->brand, SAFETY_BRANDS[brand].names);
        scam_add(o, SCAM_BRAND, dmarc_pass ? 3 : 4);
    }
    if (in->from_name) {
        /* an address inside the display name, of another domain */
        const char *at = strchr(in->from_name, '@');
        if (at) {
            const char *s = at;
            while (s > in->from_name && !strchr(" <(\"'", s[-1])) s--;
            char addr[256];
            size_t n = strcspn(s, " >)\"'");
            if (n >= sizeof addr) n = sizeof addr - 1;
            memcpy(addr, s, n);
            addr[n] = 0;
            char nb[128];
            email_base(addr, nb, sizeof nb);
            if (nb[0] && strchr(nb, '.') && o->domain[0] && strcmp(nb, o->domain)) scam_add(o, SCAM_NAME_EMAIL, -1);
        }
    }
    if (in->usual_domain && in->usual_domain[0] && o->domain[0] && strcmp(in->usual_domain, o->domain) && !in->sender_known) {
        cpy(o->usual, sizeof o->usual, in->usual_domain);
        scam_add(o, SCAM_USUAL_DOMAIN, -1);
    }

    /* authentication (only from the person's provider) */
    if (au->found) {
        if (au->spf == SCAM_AUTH_FAIL) scam_add(o, SCAM_SPF, -1);
        if (au->dkim == SCAM_AUTH_FAIL) scam_add(o, SCAM_DKIM, -1);
        if (au->dmarc == SCAM_AUTH_FAIL) scam_add(o, SCAM_DMARC, -1);
    }

    /* the sender's domain */
    if (o->domain[0]) {
        int mixed = 0;
        char sk[200];
        scam_host_skeleton(o->domain, sk, sizeof sk, &mixed);
        if (mixed) scam_add(o, SCAM_PUNYCODE, -1);
        char host[256];
        email_host(in->from_email, host, sizeof host);
        if (!in->sender_known && (lookalike_any(o->domain, in, &fam, o->like, sizeof o->like) || brand_in_host(host, o->domain, o->like, sizeof o->like)))
            scam_add(o, SCAM_LOOKALIKE, -1);
    }

    /* Reply-To */
    for (int i = 0; i < in->nreply_to; i++) {
        char rb[128];
        email_base(in->reply_to[i], rb, sizeof rb);
        if (!rb[0] || !o->domain[0] || !strcmp(rb, o->domain)) continue;
        cpy(o->reply, sizeof o->reply, rb);
        if (free_mail(rb) && !free_mail(o->domain)) scam_add(o, SCAM_REPLYTO_FREE, -1);
        else scam_add(o, SCAM_REPLYTO, -1);
        break;
    }

    /* links */
    if (in->link_warn > 0) scam_add(o, SCAM_LINKS, -1);
    for (int i = 0; i < in->nlink_hosts && !(o->reasons & SCAM_LINK_LOOKALIKE); i++) {
        if (!in->link_hosts[i]) continue;
        char lb[128], like[128] = "", sk[200];
        url_base_domain(in->link_hosts[i], lb, sizeof lb);
        int mixed = 0;
        scam_host_skeleton(lb, sk, sizeof sk, &mixed);
        char lh[256];
        scam_fold(in->link_hosts[i], lh, sizeof lh, NULL);
        if (mixed || lookalike_any(lb, in, &fam, like, sizeof like) || brand_in_host(lh, lb, like, sizeof like)) {
            if (!o->like[0]) cpy(o->like, sizeof o->like, like[0] ? like : lb);
            scam_add(o, SCAM_LINK_LOOKALIKE, -1);
        }
    }

    /* attachments */
    for (int i = 0; i < in->natt; i++) {
        const char *nm = in->att_names[i];
        if (!nm) continue;
        char last[16], prev[16];
        exts(nm, last, prev, sizeof last);
        uint32_t r = 0;
        if (has_rlo(nm) || (prev[0] && in_list(prev, DOCLIKE) && in_list(last, RISKY))) r = SCAM_ATT_DOUBLE;
        else if (in_list(last, MACRO)) r = SCAM_ATT_MACRO;
        else if (in_list(last, RISKY)) r = SCAM_ATT_RISKY;
        if (r) { if (!o->att[0]) cpy(o->att, sizeof o->att, nm); scam_add(o, r, -1); }
    }
    for (int i = 0; i < in->ninner; i++) {
        const char *nm = in->inner_names[i];
        if (!nm) continue;
        char last[16], prev[16];
        exts(nm, last, prev, sizeof last);
        if (in_list(last, PROGRAM) || has_rlo(nm)) { if (!o->att[0]) cpy(o->att, sizeof o->att, nm); scam_add(o, SCAM_ATT_ARCHIVE, -1); break; }
    }

    /* urgency or a threat, with a request for data or money */
    {
        size_t tl = in->text ? in->tlen : 0;
        if (tl > 65536) tl = 65536;
        size_t sl = in->subject ? strlen(in->subject) : 0;
        if (sl > 1000) sl = 1000;
        char *raw = malloc(sl + tl + 2);
        if (raw) {
            memcpy(raw, in->subject ? in->subject : "", sl);
            raw[sl] = ' ';
            for (size_t i = 0; i < tl; i++) raw[sl + 1 + i] = in->text[i] ? in->text[i] : ' ';
            raw[sl + 1 + tl] = 0;
            /* scam_fold stops at 4 KiB: fold the text in pieces */
            size_t total = sl + 1 + tl;
            char *f = malloc(total + 16);
            if (f) {
                size_t k = 0;
                for (size_t at = 0; at < total;) {
                    size_t n = total - at > 4000 ? 4000 : total - at;
                    /* do not cut a UTF-8 sequence */
                    while (n < total - at && n && ((unsigned char)raw[at + n] & 0xc0) == 0x80) n--;
                    if (!n) n = 1;
                    char save = raw[at + n];
                    raw[at + n] = 0;
                    char piece[4100];
                    scam_fold(raw + at, piece, sizeof piece, NULL);
                    raw[at + n] = save;
                    size_t pl = strlen(piece);
                    if (k + pl + 2 > total + 16) break;
                    if (k) f[k++] = ' ';
                    memcpy(f + k, piece, pl);
                    k += pl;
                    at += n;
                }
                f[k] = 0;
                if (phrases(f, SAFETY_URGENT) && phrases(f, SAFETY_ASK)) scam_add(o, SCAM_URGENT, -1);
                free(f);
            }
            free(raw);
        }
    }

    /* the first message from this address: a hint, never alone a warning */
    if (!in->sender_known && in->sender_seen == 0 && in->from_email && in->from_email[0]) scam_add(o, SCAM_FIRST, -1);

    /* verified: SPF, DKIM (for its own domain) and DMARC pass, no reason against it, and a domain the person knows */
    int aligned = 0;
    for (int i = 0; i < au->ndkim_pass; i++) { char b[128]; url_base_domain(au->dkim_pass[i], b, sizeof b); if (b[0] && !strcmp(b, o->domain)) aligned = 1; }
    int known_dom = (brand >= 0 && (scam_brand_domain(brand, o->domain) || in->brand_learned)) || in->sender_known || in->sender_seen >= 2;
    for (int i = 0; i < in->nfamiliar && !known_dom; i++) if (in->familiar[i] && !strcmp(in->familiar[i], o->domain)) known_dom = 1;
    o->verified = au->found && au->spf == SCAM_AUTH_PASS && au->dmarc == SCAM_AUTH_PASS && aligned && !o->reasons && known_dom;
    free(fam.l);
}

static const char *auth_name(int r) {
    return r == SCAM_AUTH_PASS ? "pass" : r == SCAM_AUTH_FAIL ? "fail" : r == SCAM_AUTH_SOFTFAIL ? "softfail" : r == SCAM_AUTH_OTHER ? "other" : "none";
}

void scam_json(JBuf *b, const ScamOut *o) {
    jb_printf(b, ",\"safety\":{\"level\":\"%s\",\"score\":%d,\"reasons\":[", o->level == 2 ? "danger" : o->level == 1 ? "caution" : "none", o->score);
    int first = 1;
    for (int i = 0; i < SCAM_NREASONS; i++)
        if (o->reasons & REASONS[i].bit) { if (!first) jb_raw(b, ","); first = 0; jb_str(b, REASONS[i].code); }
    jb_printf(b, "],\"verified\":%s", o->verified ? "true" : "false");
    if (o->auth.found) jb_printf(b, ",\"auth\":{\"spf\":\"%s\",\"dkim\":\"%s\",\"dmarc\":\"%s\"}", auth_name(o->auth.spf), auth_name(o->auth.dkim), auth_name(o->auth.dmarc));
    static const struct { const char *k; size_t off; } S[] = {
        { "brand", offsetof(ScamOut, brand) }, { "domain", offsetof(ScamOut, domain) }, { "like", offsetof(ScamOut, like) },
        { "usual", offsetof(ScamOut, usual) }, { "replyTo", offsetof(ScamOut, reply) }, { "att", offsetof(ScamOut, att) },
        { "young", offsetof(ScamOut, young) },
    };
    for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) {
        const char *v = (const char *)o + S[i].off;
        if (v[0]) { jb_printf(b, ",\"%s\":", S[i].k); jb_str(b, v); }
    }
    jb_raw(b, "}");
}
