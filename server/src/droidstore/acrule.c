/* acrule.c — the latest-version rule's closed regex dialect (see acrule.h). */
#include "acrule.h"

#include <stdio.h>
#include <string.h>

enum { K_LIT = 1, K_CLS, K_GRP, K_REF, K_BOL, K_EOL, K_PH };

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); } while (0)

static const char ESC[] = ".()[]{}?^$/-";

static int printable(unsigned char c) { return c >= 0x20 && c < 0x7f; }

/* one class member at *p (a literal or an allowed escape) → its byte, p moved past it; -1 refused */
static int class_item(const char **p) {
    const char *s = *p;
    if (*s == '\\') {
        if (!s[1] || !strchr(ESC, s[1])) return -1;
        *p = s + 2;
        return (unsigned char)s[1];
    }
    if (!*s || !printable((unsigned char)*s)) return -1;
    *p = s + 1;
    return (unsigned char)*s;
}

static void set_bit(uint8_t *b, int c) { b[c >> 3] |= (uint8_t)(1u << (c & 7)); }

int ac_re_compile(const char *pat, int allow_ph, AcRe *re, char *why, size_t why_n) {
    memset(re, 0, sizeof *re);
    if (!pat) { WHY("no pattern"); return -1; }
    size_t plen = strlen(pat);
    if (!plen || plen > AC_RE_MAX) { WHY("length %zu", plen); return -1; }
    int stack[AC_RE_DEPTH], depth = 0, last = -1, caps = 0, cap_state = 0;   /* cap_state 0 none, 1 open, 2 closed */
    const char *p = pat;
    while (*p) {
        unsigned char c = (unsigned char)*p;
        if (!printable(c)) { WHY("byte 0x%02x", c); return -1; }
        if (re->nn >= AC_RE_NODES) { WHY("too many nodes"); return -1; }
        AcNode *x = &re->n[re->nn];
        if (c == '{' && !strncmp(p, "{{1}}", 5)) {
            if (!allow_ph) { WHY("{{1}} outside a second step"); return -1; }
            *x = (AcNode){ .kind = K_PH, .lo = 1, .hi = 1 };
            re->has_ph = 1;
            re->nn++;
            last = -1;
            p += 5;
            continue;
        }
        if (c == '{' || c == '?') {
            int lo, hi;
            if (c == '?') { lo = 0; hi = 1; p++; }
            else {
                const char *q = p + 1;
                int a = 0, na = 0, b = -1;
                while (*q >= '0' && *q <= '9' && na < 3) { a = a * 10 + (*q - '0'); q++; na++; }
                if (na < 1 || na > 2) { WHY("bad repeat"); return -1; }
                if (*q == ',') {
                    q++;
                    int nb = 0;
                    b = 0;
                    while (*q >= '0' && *q <= '9' && nb < 3) { b = b * 10 + (*q - '0'); q++; nb++; }
                    if (nb < 1 || nb > 2) { WHY("bad repeat"); return -1; }
                }
                if (*q != '}') { WHY("bad repeat"); return -1; }
                lo = a;
                hi = b < 0 ? a : b;
                p = q + 1;
            }
            if (hi > AC_RE_REP_MAX || lo > hi || hi < 1) { WHY("repeat {%d,%d}", lo, hi); return -1; }
            if (last < 0) { WHY("a repeat with nothing to repeat"); return -1; }
            AcNode *t = &re->n[last];
            if (t->kind != K_LIT && t->kind != K_CLS && !(t->kind == K_GRP && !t->cap)) { WHY("a repeat after that can't repeat"); return -1; }
            t->lo = (uint8_t)lo;
            t->hi = (uint8_t)hi;
            last = -1;
            continue;
        }
        if (c == '}') { WHY("stray }"); return -1; }
        if (c == '.' || c == '*' || c == '+' || c == '|') { WHY("unescaped %c", c); return -1; }
        if (c == '\\') {
            unsigned char e = (unsigned char)p[1];
            if (e == '1') {
                if (cap_state != 2) { WHY("\\1 before the capture closed"); return -1; }
                *x = (AcNode){ .kind = K_REF, .lo = 1, .hi = 1 };
                re->nn++;
                last = -1;
            } else if (e && strchr(ESC, e)) {
                *x = (AcNode){ .kind = K_LIT, .lo = 1, .hi = 1, .a = e };
                last = re->nn++;
            } else { WHY("escape \\%c", e ? e : '?'); return -1; }
            p += 2;
            continue;
        }
        if (c == '[') {
            if (re->ncls >= AC_RE_CLASSES) { WHY("too many classes"); return -1; }
            const char *q = p + 1;
            if (*q == '^') { WHY("a negated class"); return -1; }
            if (*q == ']') { WHY("an empty class"); return -1; }
            uint8_t *bits = re->cls[re->ncls];
            while (*q && *q != ']') {
                int a = class_item(&q);
                if (a < 0) { WHY("bad class"); return -1; }
                if (*q == '-' && q[1] && q[1] != ']') {
                    q++;
                    int b = class_item(&q);
                    if (b < 0 || b < a) { WHY("bad range"); return -1; }
                    for (int k = a; k <= b; k++) set_bit(bits, k);
                } else set_bit(bits, a);
            }
            if (*q != ']') { WHY("unclosed class"); return -1; }
            *x = (AcNode){ .kind = K_CLS, .lo = 1, .hi = 1, .a = (uint16_t)re->ncls++ };
            last = re->nn++;
            p = q + 1;
            continue;
        }
        if (c == '(') {
            int cap = 1;
            if (!strncmp(p, "(?:", 3)) { cap = 0; p += 3; }
            else if (p[1] == '?') { WHY("group (?"); return -1; }
            else p++;
            if (cap && ++caps > 1) { WHY("more than one capture"); return -1; }
            if (depth >= AC_RE_DEPTH) { WHY("groups nested too deep"); return -1; }
            if (cap) cap_state = 1;
            *x = (AcNode){ .kind = K_GRP, .lo = 1, .hi = 1, .cap = (uint8_t)cap };
            stack[depth++] = re->nn++;
            last = -1;
            continue;
        }
        if (c == ')') {
            if (!depth) { WHY("stray )"); return -1; }
            int g = stack[--depth];
            int len = re->nn - g - 1;
            if (len < 1) { WHY("an empty group"); return -1; }
            re->n[g].len = (uint16_t)len;
            if (re->n[g].cap) cap_state = 2;
            last = g;
            p++;
            continue;
        }
        if (c == '^' || c == '$') {
            *x = (AcNode){ .kind = c == '^' ? K_BOL : K_EOL, .lo = 1, .hi = 1 };
            re->nn++;
            last = -1;
            p++;
            continue;
        }
        *x = (AcNode){ .kind = K_LIT, .lo = 1, .hi = 1, .a = c };
        last = re->nn++;
        p++;
    }
    if (depth) { WHY("unclosed group"); return -1; }
    if (caps != 1) { WHY("%d capture groups (exactly one)", caps); return -1; }
    return 0;
}

/* ---- matching ---- */

enum { C_SEQ = 1, C_CAP, C_REP };
typedef struct Cont { int type, ni, end, g, count; size_t start; const struct Cont *up; } Cont;
typedef struct {
    const AcRe *re;
    const unsigned char *t;
    size_t n;
    const char *ph;
    size_t phn;
    long steps;
    int depth, blown;
    long cs, ce;
} St;

static int seq(St *S, int ni, int end, size_t pos, const Cont *k);

static int one(const St *S, const AcNode *x, unsigned char c) {
    return x->kind == K_LIT ? c == x->a : (S->re->cls[x->a][c >> 3] >> (c & 7)) & 1;
}

static int rep(St *S, int g, int count, size_t pos, const Cont *after);

static int resume(St *S, size_t pos, const Cont *k) {
    if (!k) return 1;
    if (k->type == C_SEQ) return seq(S, k->ni, k->end, pos, k->up);
    if (k->type == C_CAP) {
        long oce = S->ce;
        S->ce = (long)pos;
        if (resume(S, pos, k->up)) return 1;
        S->ce = oce;
        return 0;
    }
    return rep(S, k->g, k->count + 1, pos, k->up);
}

static int rep(St *S, int g, int count, size_t pos, const Cont *after) {
    const AcNode *x = &S->re->n[g];
    if (count < x->hi) {
        Cont rk = { C_REP, 0, 0, g, count, pos, after };
        if (seq(S, g + 1, g + 1 + x->len, pos, &rk)) return 1;
        if (S->blown) return 0;
    }
    return count >= x->lo ? resume(S, pos, after) : 0;
}

static int seq_body(St *S, int ni, int end, size_t pos, const Cont *k) {
    for (;;) {
        if (S->blown) return 0;
        if (++S->steps > AC_RE_STEPS) { S->blown = 1; return 0; }
        if (ni == end) return resume(S, pos, k);
        const AcNode *x = &S->re->n[ni];
        switch (x->kind) {
        case K_BOL:
            if (pos != 0) return 0;
            ni++;
            continue;
        case K_EOL:
            if (pos != S->n) return 0;
            ni++;
            continue;
        case K_REF: {
            if (S->cs < 0 || S->ce < S->cs) return 0;
            size_t L = (size_t)(S->ce - S->cs);
            if (L > S->n - pos || memcmp(S->t + pos, S->t + S->cs, L)) return 0;
            pos += L;
            ni++;
            continue;
        }
        case K_PH:
            if (!S->ph || S->phn > S->n - pos || memcmp(S->t + pos, S->ph, S->phn)) return 0;
            pos += S->phn;
            ni++;
            continue;
        case K_LIT:
        case K_CLS: {
            size_t r = 0;
            while (r < x->hi && pos + r < S->n && one(S, x, S->t[pos + r])) r++;
            if (r < x->lo) return 0;
            if (x->lo == x->hi) { pos += x->lo; ni++; continue; }
            for (size_t c = r + 1; c-- > x->lo;) {
                if (seq(S, ni + 1, end, pos + c, k)) return 1;
                if (S->blown) return 0;
            }
            return 0;
        }
        case K_GRP: {
            int body = ni + 1, bend = ni + 1 + x->len;
            Cont after = { C_SEQ, bend, end, 0, 0, 0, k };
            if (x->cap) {
                long ocs = S->cs, oce = S->ce;
                S->cs = (long)pos;
                S->ce = -1;
                Cont ck = { C_CAP, 0, 0, 0, 0, 0, &after };
                if (seq(S, body, bend, pos, &ck)) return 1;
                S->cs = ocs;
                S->ce = oce;
                return 0;
            }
            return rep(S, ni, 0, pos, &after);
        }
        default:
            return 0;
        }
    }
}

static int seq(St *S, int ni, int end, size_t pos, const Cont *k) {
    if (++S->depth > AC_RE_RECURSION) { S->blown = 1; S->depth--; return 0; }
    int r = seq_body(S, ni, end, pos, k);
    S->depth--;
    return r;
}

int ac_re_match(const AcRe *re, const char *text, size_t n, const char *cap1, size_t *cap_off, size_t *cap_len) {
    if (!re || !re->nn || !text) return 0;
    if (re->has_ph && !cap1) return 0;
    St S = { .re = re, .t = (const unsigned char *)text, .n = n, .ph = cap1, .phn = cap1 ? strlen(cap1) : 0 };
    const AcNode *first = &re->n[0];
    int anchored = first->kind == K_BOL;
    /* a first literal that must be there: jump to its next occurrence instead of trying every position */
    int lead = first->kind == K_LIT && first->lo >= 1 ? first->a : -1;
    for (size_t s = 0; s <= n; s++) {
        if (lead >= 0) {
            const void *hit = s < n ? memchr(S.t + s, lead, n - s) : NULL;
            if (!hit) return 0;
            s = (size_t)((const unsigned char *)hit - S.t);
        }
        S.cs = S.ce = -1;
        S.depth = 0;
        if (seq(&S, 0, re->nn, s, NULL)) {
            if (S.cs < 0 || S.ce < S.cs) return 0;
            *cap_off = (size_t)S.cs;
            *cap_len = (size_t)(S.ce - S.cs);
            return 1;
        }
        if (S.blown || anchored) return 0;
    }
    return 0;
}

int ac_capture_ok(const char *s, size_t n) {
    if (!s || n < 1 || n > AC_CAPTURE_MAX) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '(' ||
              c == ')' || c == '+' || c == '-')) return 0;
        if (c == '.' && i + 1 < n && s[i + 1] == '.') return 0;
    }
    return !(n == 1 && s[0] == '.');
}

/* ---- hosts and paths (acomm.h, acget.h) ---- */

static int lower(char c) { return c >= 'a' && c <= 'z'; }
static int digit(char c) { return c >= '0' && c <= '9'; }

int ac_host_ok(const char *h) {
    size_t n = h ? strlen(h) : 0;
    if (n < 3 || n > AC_HOST_MAX) return 0;
    int labels = 0;
    size_t start = 0;
    for (size_t i = 0; i <= n; i++) {
        char c = h[i];
        if (i == n || c == '.') {
            size_t L = i - start;
            if (L < 1 || L > 63 || h[start] == '-' || h[i - 1] == '-') return 0;
            labels++;
            if (i < n) start = i + 1;
            continue;
        }
        if (!lower(c) && !digit(c) && c != '-') return 0;
    }
    /* the last label is a top-level domain of letters only, 2..63 (the list tool's HOST_RE): never a number the
     * resolver reads as an address ("0x7f.1", "0x7f.0x1", "1.0xa", "10.0.0.1") */
    if (labels < 2 || n - start < 2) return 0;
    for (size_t i = start; i < n; i++) if (!lower(h[i])) return 0;
    return 1;
}

/* a segment of p[0..n) is "." or ".." */
static int dot_segment(const char *s, size_t n) { return (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.'); }

int ac_path_ok(const char *p) {
    size_t n = p ? strlen(p) : 0;
    if (n < 1 || n > AC_PATH_MAX || p[0] != '/') return 0;
    size_t qs = strcspn(p, "?");
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c <= 0x20 || c >= 0x7f || c == '#' || c == '\\') return 0;
        if (c == '%') {
            if (i + 2 >= n) return 0;
            char a = p[i + 1], b = (char)(p[i + 2] | 0x20);
            if (a == '2' && (b == 'e' || b == 'f')) return 0;
            if (a == '5' && b == 'c') return 0;
        }
    }
    /* no "." or ".." segment before the query */
    for (size_t i = 1, s = 1; i <= qs; i++) {
        if (i == qs || p[i] == '/') {
            if (dot_segment(p + s, i - s)) return 0;
            s = i + 1;
        }
    }
    return 1;
}

