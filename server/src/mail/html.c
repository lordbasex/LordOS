/* html.c — see html.h. Lenient tokenizer + tree building in a single pass. */
#include "html.h"
#include "urlclean.h"
#include "html_entities.h"
#include "../doc/wire.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- text: entities and UTF-8 ---- */

static int put_cp(char *o, uint32_t cp) {
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xc0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3f)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xe0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3f)); o[2] = (char)(0x80 | (cp & 0x3f)); return 3; }
    o[0] = (char)(0xf0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3f)); o[2] = (char)(0x80 | ((cp >> 6) & 0x3f)); o[3] = (char)(0x80 | (cp & 0x3f));
    return 4;
}

/* windows-1252 for numeric references 128-159 (as browsers do) */
static const uint16_t c1fix[32] = { 0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd, 0x017d, 0xfffd,
                                    0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0xfffd, 0x017e, 0x0178 };

static uint32_t ent_lookup(const char *name, size_t n) {
    char key[40];
    if (n == 0 || n >= sizeof key) return 0;
    memcpy(key, name, n);
    key[n] = 0;
    size_t lo = 0, hi = sizeof html_ents / sizeof html_ents[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = strcmp(html_ents[mid].name, key);
        if (!c) return html_ents[mid].cp;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return 0;
}

/* Decodes an entity at s[i] == '&'. Returns the code point (0 if not an entity) and stores in *used
 * the bytes consumed. */
static uint32_t entity(const char *s, size_t len, size_t i, size_t *used) {
    *used = 0;
    if (i + 1 >= len) return 0;
    if (s[i + 1] == '#') {
        size_t k = i + 2;
        int hex = 0;
        if (k < len && (s[k] == 'x' || s[k] == 'X')) { hex = 1; k++; }
        uint32_t cp = 0;
        size_t d0 = k;
        while (k < len && k - d0 < 8) {
            char c = s[k];
            int v = (c >= '0' && c <= '9') ? c - '0' : (hex && c >= 'a' && c <= 'f') ? c - 'a' + 10 : (hex && c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
            if (v < 0) break;
            cp = cp * (hex ? 16u : 10u) + (uint32_t)v;
            k++;
        }
        if (k == d0) return 0;
        if (k < len && s[k] == ';') k++;
        *used = k - i;
        if (cp >= 0x80 && cp <= 0x9f) cp = c1fix[cp - 0x80];
        if (!cp || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
        return cp;
    }
    size_t k = i + 1;
    while (k < len && k - i <= 32 && isalnum((unsigned char)s[k])) k++;
    size_t n = k - i - 1;
    /* longest matching name (legacy ones without ";", like &nbsp without a semicolon) */
    for (size_t m = n; m >= 2; m--) {
        uint32_t cp = ent_lookup(s + i + 1, m);
        if (cp) {
            size_t u = 1 + m;
            if (m == n && k < len && s[k] == ';') u++;
            else if (m != n) { if (m < 4) return 0; }     /* &notit → ¬it only for long names */
            *used = u;
            return cp;
        }
    }
    return 0;
}

/* Characters that are never shown (preheader padding, BOM, soft hyphens). */
static int invisible(uint32_t cp) {
    return cp == 0x034f || cp == 0x200b || cp == 0x200c || cp == 0x200d || cp == 0x2060 || cp == 0xfeff || cp == 0x00ad ||
           cp == 0x200e || cp == 0x200f || (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069);
}

static uint32_t next_cp(const char *s, size_t len, size_t *i) {
    unsigned char c = (unsigned char)s[*i];
    if (c < 0x80) { (*i)++; return c; }
    int k = 0;
    uint32_t cp = 0;
    if (c >= 0xc2 && c <= 0xdf) { k = 2; cp = c & 0x1f; }
    else if (c >= 0xe0 && c <= 0xef) { k = 3; cp = c & 0x0f; }
    else if (c >= 0xf0 && c <= 0xf4) { k = 4; cp = c & 0x07; }
    if (!k || *i + (size_t)k > len) { (*i)++; return 0xfffd; }
    for (int j = 1; j < k; j++) {
        unsigned char d = (unsigned char)s[*i + (size_t)j];
        if ((d & 0xc0) != 0x80) { (*i)++; return 0xfffd; }
        cp = (cp << 6) | (d & 0x3f);
    }
    if ((k == 3 && cp < 0x800) || (k == 4 && (cp < 0x10000 || cp > 0x10ffff)) || (cp >= 0xd800 && cp <= 0xdfff)) { (*i)++; return 0xfffd; }
    *i += (size_t)k;
    return cp;
}

/* Bounded integer from an attribute (never atoi: it overflows on hostile input). */
static int hnum(const char *v, long lo, long hi, long dflt) {
    if (!v) return (int)dflt;
    while (*v == ' ') v++;
    char *e;
    errno = 0;
    long x = strtol(v, &e, 10);
    if (e == v || errno == ERANGE) return (int)dflt;
    return (int)(x < lo ? lo : x > hi ? hi : x);
}

/* ---- buffers ---- */

typedef struct { char *p; size_t n, cap; } Buf;
static void bput(Buf *b, const char *d, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 128;
        while (nc < b->n + n + 1) nc *= 2;
        char *np = realloc(b->p, nc);
        if (!np) return;
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    b->p[b->n] = 0;
}

/* ---- colors and lengths ---- */

typedef struct { const char *n; uint32_t rgb; } Named;
static const Named named[] = {
    { "aqua", 0x00ffff }, { "black", 0x000000 }, { "blue", 0x0000ff }, { "brown", 0xa52a2a }, { "crimson", 0xdc143c }, { "cyan", 0x00ffff },
    { "darkblue", 0x00008b }, { "darkgray", 0xa9a9a9 }, { "darkgreen", 0x006400 }, { "darkgrey", 0xa9a9a9 }, { "darkred", 0x8b0000 },
    { "dimgray", 0x696969 }, { "fuchsia", 0xff00ff }, { "gainsboro", 0xdcdcdc }, { "gold", 0xffd700 }, { "gray", 0x808080 }, { "green", 0x008000 },
    { "grey", 0x808080 }, { "indigo", 0x4b0082 }, { "lightblue", 0xadd8e6 }, { "lightgray", 0xd3d3d3 }, { "lightgrey", 0xd3d3d3 },
    { "lime", 0x00ff00 }, { "magenta", 0xff00ff }, { "maroon", 0x800000 }, { "navy", 0x000080 }, { "olive", 0x808000 }, { "orange", 0xffa500 },
    { "pink", 0xffc0cb }, { "purple", 0x800080 }, { "red", 0xff0000 }, { "silver", 0xc0c0c0 }, { "skyblue", 0x87ceeb }, { "steelblue", 0x4682b4 },
    { "teal", 0x008080 }, { "tomato", 0xff6347 }, { "violet", 0xee82ee }, { "white", 0xffffff }, { "whitesmoke", 0xf5f5f5 }, { "yellow", 0xffff00 },
};

/* "#abc", "#aabbcc", "rgb(1,2,3)", "rgba(...)", names. Returns 1 and stores 0xRRGGBBAA. */
static int parse_color(const char *v, uint32_t *out) {
    while (*v == ' ') v++;
    if (*v == '#') {
        v++;
        size_t n = 0;
        while (isxdigit((unsigned char)v[n])) n++;
        unsigned long x = strtoul(v, NULL, 16);
        if (n == 3) { unsigned r = (unsigned)(x >> 8) & 15, g = (unsigned)(x >> 4) & 15, b = (unsigned)x & 15; *out = ((r * 17u) << 24) | ((g * 17u) << 16) | ((b * 17u) << 8) | 0xff; return 1; }
        if (n == 6) { *out = ((uint32_t)x << 8) | 0xff; return 1; }
        if (n == 8) { *out = (uint32_t)x; return 1; }
        return 0;
    }
    if (!strncasecmp(v, "rgb", 3)) {
        const char *p = strchr(v, '(');
        if (!p) return 0;
        double c[4] = { 0, 0, 0, 1 };
        int k = 0;
        p++;
        while (k < 4 && *p) {
            while (*p == ' ' || *p == ',' || *p == '/') p++;
            char *e;
            double x = strtod(p, &e);
            if (e == p) break;
            if (*e == '%') { x = k < 3 ? x * 2.55 : x / 100.0; e++; }
            c[k++] = x;
            p = e;
        }
        if (k < 3) return 0;
        for (int i = 0; i < 3; i++) c[i] = c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i];
        double a = c[3] < 0 ? 0 : c[3] > 1 ? 1 : c[3];
        *out = ((uint32_t)c[0] << 24) | ((uint32_t)c[1] << 16) | ((uint32_t)c[2] << 8) | (uint32_t)(a * 255);
        return 1;
    }
    char low[24];
    size_t n = 0;
    while (v[n] && v[n] != ' ' && v[n] != ';' && n + 1 < sizeof low) { low[n] = (char)tolower((unsigned char)v[n]); n++; }
    low[n] = 0;
    if (!strcmp(low, "transparent")) { *out = 0; return 1; }
    for (size_t i = 0; i < sizeof named / sizeof named[0]; i++) if (!strcmp(named[i].n, low)) { *out = (named[i].rgb << 8) | 0xff; return 1; }
    return 0;
}

/* CSS length → px (em/rem relative to base). Returns 1 if there is a number; *pct if a percentage. */
static int parse_len(const char *v, double base, double *px, int *pct) {
    while (*v == ' ') v++;
    char *e;
    double x = strtod(v, &e);
    if (e == v) return 0;
    *pct = 0;
    if (*e == '%') *pct = 1;
    else if (!strncasecmp(e, "pt", 2)) x *= 4.0 / 3.0;
    else if (!strncasecmp(e, "em", 2) || !strncasecmp(e, "rem", 3)) x *= base;
    else if (!strncasecmp(e, "ex", 2) || !strncasecmp(e, "ch", 2)) x *= base * 0.5;      /* Gmail's quotes: margin 0 0 0 .8ex, padding-left 1ex */
    else if (!strncasecmp(e, "pc", 2)) x *= 16;
    else if (!strncasecmp(e, "in", 2)) x *= 96;
    else if (!strncasecmp(e, "cm", 2)) x *= 37.8;
    else if (!strncasecmp(e, "mm", 2)) x *= 3.78;
    if (x != x || x > 1e5 || x < -1e5) return 0;
    *px = x;
    return 1;
}

/* background-color's value, or the color among a background shorthand's words ("no-repeat #fff center") */
static int bg_color(const char *prop, const char *val, uint32_t *c) {
    if (parse_color(val, c)) return 1;
    if (strcmp(prop, "background")) return 0;
    for (const char *p = val; *p;) {
        while (*p == ' ') p++;
        if (*p && parse_color(p, c)) return 1;
        while (*p && *p != ' ') { if (*p == '(') { while (*p && *p != ')') p++; } if (*p) p++; }
    }
    return 0;
}

/* ---- styles ---- */

typedef struct {
    unsigned b : 1, i : 1, u : 1, st : 1, mono : 1, pre : 1;
    uint32_t color, bg;
    unsigned has_color : 1, has_bg : 1;
    double fs;          /* 0 = the app's default */
    int link;           /* -1 = no link */
    unsigned zero : 1;  /* font-size 0: its own text is invisible, but a child that sets a size shows (MJML's columns) */
    unsigned nowrap : 1;    /* white-space: nowrap */
    unsigned nounder : 1;   /* text-decoration: none given (a link drawn without its underline) */
    double lh, lhm;         /* line-height: px, or a multiple of the font size (0 = normal) */
    char tt;                /* text-transform: 0, 'u' uppercase, 'l' lowercase, 'c' capitalize (the layout applies it) */
    char lst;               /* list-style-type of the list items inside: 0 the list's own, 'n' none, '1', 'a', 'A', 'i', 'I', 'd' disc */
} IStyle;

typedef struct {
    /* block */
    int align;                  /* 0, 's', 'c', 'e', 'j' */
    int self_center;
    uint32_t bg; int has_bg;
    double pad[4]; int has_pad;
    double mt, mb;
    double w; int wpct, has_w;
    double mw; int has_mw;
    double bw; uint32_t bc; int has_border;
    int b_style, b_width;       /* border-style seen (1; -1 none) and border-width given: the longhands make a border together */
    double bl; uint32_t blc; int has_bl;
    double radius;
    int valign;                 /* 't','m','b' */
    int hidden;
    /* 0.8.9.6.4: the table model mail clients use (docs/MAIL.md, "HTML without executing anything") */
    int display;                /* 0 = the tag's own, 'b' block, 'i' inline-block */
    double nw; int has_nw;      /* min-width (px) */
    int mwpct;                  /* max-width is a percentage */
    double h; int has_h;        /* height (px): a minimum, never a clip */
    double bt, bb; uint32_t btc, bbc; int has_bt, has_bb;   /* border-top / border-bottom */
    int has_mt, has_mb;         /* a margin given, even 0 (an h1 with margin:0 keeps no default gap) */
    int calign;                 /* align="center"/"right" or <center>: also places tables and fixed-width blocks inside */
    int float_e;                /* <table align="right"> */
    int border_attr;            /* <table border="1">: every cell has a border too (CSS border on a table does not) */
    double sp; int has_sp;      /* cellspacing / border-spacing */
    /* 0.8.9.6.4, the conformance pass (tests/mail_html/): what the corpus of mail builders needed */
    double br; uint32_t brc; int has_br;    /* border-right */
    int s_style[4], s_width[4];             /* border-<side>-style seen (1; -1 none) / -width given: top, right, bottom, left */
    int no_bl;                              /* border / border-left: none given: a blockquote keeps no default bar */
    int side_none[4];                       /* border-<side>: none after a border: that side is taken off it (border_norm) */
    double ml, mr; int ml_auto, mr_auto;    /* margin-left / -right (px, or auto) */
    int fl;                                 /* float:left, <table align="left">: beside the next one when they fit (ghost columns) */
    int set_fs, set_fw;                     /* the element's own CSS gave a font size / weight: no tag default over it */
    int h_auto;                             /* height:auto: an image keeps its shape whatever its height attribute says */
} BStyle;

static int sw(const char *a, const char *b) { return !strncasecmp(a, b, strlen(b)); }

/* Applies a style="" attribute to both styles. */
static void apply_css(const char *css, size_t n, IStyle *is, BStyle *bs) {
    char decl[512];
    size_t i = 0;
    int overflow_hidden = 0, zero_height = 0;
    while (i < n) {
        size_t a = i;
        int par = 0;
        while (i < n && (par || css[i] != ';')) { if (css[i] == '(') par++; else if (css[i] == ')' && par) par--; i++; }
        size_t dl = i - a;
        i++;
        if (dl >= sizeof decl) continue;
        memcpy(decl, css + a, dl);
        decl[dl] = 0;
        char *colon = strchr(decl, ':');
        if (!colon) continue;
        *colon = 0;
        char *prop = decl, *val = colon + 1;
        while (*prop == ' ' || *prop == '\t' || *prop == '\n' || *prop == '\r') prop++;
        for (char *p = prop + strlen(prop); p > prop && (p[-1] == ' ' || p[-1] == '\t'); ) *--p = 0;
        for (char *p = prop; *p; p++) *p = (char)tolower((unsigned char)*p);
        while (*val == ' ' || *val == '\t' || *val == '\n' || *val == '\r') val++;
        char *imp = strcasestr(val, "!important");
        if (imp) *imp = 0;
        for (char *p = val + strlen(val); p > val && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\r' || p[-1] == '\n'); ) *--p = 0;
        /* no expression() or javascript: the whole declaration is ignored; url() too, except that a background
         * shorthand keeps its color ("#fff url(x) no-repeat" → #fff, the picture never fetched) */
        if (strcasestr(val, "expression") || strcasestr(val, "javascript")) continue;
        if (strcasestr(val, "url(")) {
            if (strcmp(prop, "background")) continue;
            char *u;
            while ((u = strcasestr(val, "url("))) {             /* blank out every url(...) */
                char *e = strchr(u, ')');
                size_t k = e ? (size_t)(e - u) + 1 : strlen(u);
                memset(u, ' ', k);
            }
        }
        double px; int pct; uint32_t c;
        double base = is->fs > 0 ? is->fs : 14;
        if (!strcmp(prop, "display") && !strcasecmp(val, "none")) bs->hidden = 1;
        else if (!strcmp(prop, "display")) bs->display = !strcasecmp(val, "inline-block") ? 'i' : (!strcasecmp(val, "block") || !strcasecmp(val, "table")) ? 'b' : 0;
        else if (!strcmp(prop, "line-height")) {
            if (!strcasecmp(val, "normal")) { is->lh = 0; is->lhm = 0; }
            else if (parse_len(val, base, &px, &pct) && px > 0) {
                char *e2;
                (void)strtod(val, &e2);
                while (*e2 == ' ') e2++;
                if (pct) { is->lhm = px / 100; is->lh = 0; }
                else if (!*e2) { is->lhm = px; is->lh = 0; }       /* unitless: a multiple, inherited as such */
                else { is->lh = px; is->lhm = 0; }
                if (is->lhm > 4) is->lhm = 4;
                if (is->lh > 200) is->lh = 200;
            }
        }
        else if (!strcmp(prop, "min-width") && parse_len(val, base, &px, &pct) && !pct && px > 0) { bs->nw = px; bs->has_nw = 1; }
        else if (!strcmp(prop, "height") && !strcasecmp(val, "auto")) { bs->h_auto = 1; bs->has_h = 0; }
        else if ((!strcmp(prop, "height") || !strcmp(prop, "min-height")) && parse_len(val, base, &px, &pct) && !pct && px > 0) { bs->h = px; bs->has_h = 1; bs->h_auto = 0; }
        else if (!strcmp(prop, "border-collapse") && !strcasecmp(val, "collapse") && !bs->has_sp) { bs->sp = 0; bs->has_sp = 1; }
        else if (!strcmp(prop, "border-spacing") && parse_len(val, base, &px, &pct) && !pct && px >= 0) { bs->sp = px; bs->has_sp = 1; }
        else if (!strcmp(prop, "visibility") && !strcasecmp(val, "hidden")) bs->hidden = 1;
        else if (!strcmp(prop, "mso-hide") && !strcasecmp(val, "all")) bs->hidden = 1;
        else if (!strcmp(prop, "opacity") && strtod(val, NULL) <= 0.01 && isdigit((unsigned char)val[0])) bs->hidden = 1;
        else if (!strcmp(prop, "overflow") && !strcasecmp(val, "hidden")) overflow_hidden = 1;
        else if ((!strcmp(prop, "max-height") || !strcmp(prop, "height")) && parse_len(val, base, &px, &pct) && px <= 0) zero_height = 1;
        else if (!strcmp(prop, "color") && parse_color(val, &c)) { is->color = c; is->has_color = 1; }
        else if ((!strcmp(prop, "background-color") || !strcmp(prop, "background")) && bg_color(prop, val, &c)) { bs->bg = c; bs->has_bg = 1; is->bg = c; is->has_bg = 0; }
        else if (!strcmp(prop, "font-weight")) { bs->set_fw = 1; is->b = (sw(val, "bold") || sw(val, "bolder") || hnum(val, 0, 1000, 400) >= 600) ? 1 : 0; }
        else if (!strcmp(prop, "font-style")) is->i = sw(val, "italic") || sw(val, "oblique");
        else if (!strcmp(prop, "text-decoration") || !strcmp(prop, "text-decoration-line")) {
            if (strcasestr(val, "none")) { is->u = 0; is->st = 0; is->nounder = 1; }
            if (strcasestr(val, "underline")) { is->u = 1; is->nounder = 0; }
            if (strcasestr(val, "line-through")) is->st = 1;
        } else if (!strcmp(prop, "text-transform")) is->tt = sw(val, "upper") ? 'u' : sw(val, "lower") ? 'l' : sw(val, "capital") ? 'c' : 0;
        else if (!strcmp(prop, "list-style") || !strcmp(prop, "list-style-type")) {
            is->lst = strcasestr(val, "none") ? 'n' : strcasestr(val, "decimal") ? '1' : strcasestr(val, "lower-alpha") || strcasestr(val, "lower-latin") ? 'a' :
                      strcasestr(val, "upper-alpha") || strcasestr(val, "upper-latin") ? 'A' : strcasestr(val, "lower-roman") ? 'i' : strcasestr(val, "upper-roman") ? 'I' :
                      (strcasestr(val, "disc") || strcasestr(val, "circle") || strcasestr(val, "square")) ? 'd' : is->lst;
        } else if (!strcmp(prop, "float")) { if (sw(val, "left")) bs->fl = 1; else if (sw(val, "right")) bs->float_e = 1; else if (sw(val, "none")) { bs->fl = 0; bs->float_e = 0; } }
        else if (!strcmp(prop, "font-family")) is->mono = strcasestr(val, "mono") || strcasestr(val, "courier") || strcasestr(val, "consolas");
        else if (!strcmp(prop, "font-size")) {
            bs->set_fs = 1;
            /* font-size 0 hides only the element's own text, as in a browser: e-mail builders (MJML, Mercado Pago's)
             * set it on every layout cell to drop the gaps between inline blocks, and the text inside sets its own
             * size again. It used to hide the whole element: the message showed nothing (0.8.9.6.3~ws187 QA) */
            if (parse_len(val, base, &px, &pct)) {
                double v = pct ? (is->zero ? 0 : base) * px / 100 : px;
                if (v <= 0.5) is->zero = 1; else { is->zero = 0; is->fs = v < 8 ? 8 : v > 48 ? 48 : v; }
            }
            else if (!strcasecmp(val, "small")) { is->fs = 12; is->zero = 0; } else if (!strcasecmp(val, "x-small")) { is->fs = 10; is->zero = 0; }
            else if (!strcasecmp(val, "large")) { is->fs = 18; is->zero = 0; } else if (!strcasecmp(val, "x-large")) { is->fs = 24; is->zero = 0; }
            else if (!strcasecmp(val, "xx-large")) { is->fs = 32; is->zero = 0; }
            else if (!strcasecmp(val, "medium")) { is->fs = 15; is->zero = 0; }
            else if (!strcasecmp(val, "xx-small")) { is->fs = 9; is->zero = 0; }
            else if (!strcasecmp(val, "smaller")) { is->fs = base * 0.85 < 8 ? 8 : base * 0.85; is->zero = 0; }
            else if (!strcasecmp(val, "larger")) { is->fs = base * 1.2 > 48 ? 48 : base * 1.2; is->zero = 0; }
        } else if (!strcmp(prop, "font")) {
            bs->set_fs = 1;
            /* shorthand: only weight and size */
            if (strcasestr(val, "bold")) is->b = 1;
            if (strcasestr(val, "italic")) is->i = 1;
            const char *p = val;
            while (*p) { if (isdigit((unsigned char)*p) && parse_len(p, base, &px, &pct) && !pct && px >= 6) { is->fs = px > 48 ? 48 : px; is->zero = 0; break; } while (*p && *p != ' ') p++; while (*p == ' ') p++; }
        } else if (!strcmp(prop, "text-align")) {
            /* -webkit-center / -moz-center: what <center> and align="center" mean (blocks and tables centered too) */
            if (strcasestr(val, "-center")) { bs->align = 'c'; bs->calign = 'c'; }
            else bs->align = sw(val, "center") ? 'c' : (sw(val, "right") || sw(val, "end")) ? 'e' : sw(val, "justify") ? 'j' : 's';
        } else if (!strcmp(prop, "white-space")) { is->pre = sw(val, "pre"); is->nowrap = sw(val, "nowrap"); }
        else if (!strncmp(prop, "padding", 7)) {
            double v[4];
            int k = 0;
            const char *p = val;
            while (k < 4 && *p) { if (!parse_len(p, base, &v[k], &pct)) break; if (pct) v[k] = 0; k++; while (*p && *p != ' ') p++; while (*p == ' ') p++; }
            if (!k) continue;
            if (!strcmp(prop, "padding")) {
                double t = v[0], r = k > 1 ? v[1] : t, b = k > 2 ? v[2] : t, l = k > 3 ? v[3] : r;
                bs->pad[0] = t; bs->pad[1] = r; bs->pad[2] = b; bs->pad[3] = l;
            } else if (!strcmp(prop, "padding-top")) bs->pad[0] = v[0];
            else if (!strcmp(prop, "padding-right")) bs->pad[1] = v[0];
            else if (!strcmp(prop, "padding-bottom")) bs->pad[2] = v[0];
            else if (!strcmp(prop, "padding-left")) bs->pad[3] = v[0];
            bs->has_pad = 1;
        } else if (!strncmp(prop, "margin", 6)) {
            if (!strcmp(prop, "margin")) {
                char tmp[128];
                snprintf(tmp, sizeof tmp, "%s", val);
                char *tok[4]; int k = 0;
                for (char *t = strtok(tmp, " "); t && k < 4; t = strtok(NULL, " ")) tok[k++] = t;
                if (!k) continue;
                const char *top = tok[0], *right = k > 1 ? tok[1] : top, *bot = k > 2 ? tok[2] : top, *left = k > 3 ? tok[3] : right;
                bs->ml_auto = !strcasecmp(left, "auto"); bs->mr_auto = !strcasecmp(right, "auto");
                bs->ml = parse_len(left, base, &px, &pct) && !pct && px > 0 ? px : 0;
                bs->mr = parse_len(right, base, &px, &pct) && !pct && px > 0 ? px : 0;
                if (parse_len(top, base, &px, &pct) && !pct) { bs->mt = px > 0 ? px : 0; bs->has_mt = 1; }
                if (parse_len(bot, base, &px, &pct) && !pct) { bs->mb = px > 0 ? px : 0; bs->has_mb = 1; }
            } else if (!strcmp(prop, "margin-left") || !strcmp(prop, "margin-right")) {
                int left = prop[7] == 'l', au = !strcasecmp(val, "auto");
                double v = !au && parse_len(val, base, &px, &pct) && !pct && px > 0 ? px : 0;
                if (left) { bs->ml_auto = au; bs->ml = v; } else { bs->mr_auto = au; bs->mr = v; }
            } else if (!strcmp(prop, "margin-top") && parse_len(val, base, &px, &pct) && !pct) { bs->mt = px > 0 ? px : 0; bs->has_mt = 1; }
            else if (!strcmp(prop, "margin-bottom") && parse_len(val, base, &px, &pct) && !pct) { bs->mb = px > 0 ? px : 0; bs->has_mb = 1; }
        } else if (!strcmp(prop, "width") && parse_len(val, base, &px, &pct) && px > 0) { bs->w = px; bs->wpct = pct; bs->has_w = 1; }
        else if (!strcmp(prop, "max-width") && parse_len(val, base, &px, &pct) && px > 0) { bs->mw = pct && px > 100 ? 100 : px; bs->mwpct = pct; bs->has_mw = 1; }
        else if (!strcmp(prop, "border") || !strcmp(prop, "border-left") || !strcmp(prop, "border-top") || !strcmp(prop, "border-bottom") || !strcmp(prop, "border-right")) {
            double w = 0; uint32_t col = 0x999999ff; int none = strcasestr(val, "none") != NULL || strcasestr(val, "hidden") != NULL;
            int given = 0;
            const char *p = val;
            while (*p) {
                if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) { parse_len(p, base, &w, &pct); given = 1; }
                else if (!strncasecmp(p, "thin", 4)) { w = 1; given = 1; }      /* the width keywords (Google's mail: "thin solid #dadce0") */
                else if (!strncasecmp(p, "medium", 6)) { w = 3; given = 1; }
                else if (!strncasecmp(p, "thick", 5)) { w = 5; given = 1; }
                else if (!strncasecmp(p, "solid", 5) || !strncasecmp(p, "dashed", 6) || !strncasecmp(p, "dotted", 6) || !strncasecmp(p, "double", 6)) { if (!given) w = 3; }
                else if (*p == '#' || !strncasecmp(p, "rgb", 3) || isalpha((unsigned char)*p)) parse_color(p, &col);
                while (*p && *p != ' ') { if (*p == '(') { while (*p && *p != ')') p++; } if (*p) p++; }
                while (*p == ' ') p++;
            }
            if (none || w <= 0) {
                /* border:none / border:0 takes away what an attribute or an earlier rule gave (<table border="1" style="border:0">) */
                if (!strcmp(prop, "border")) { bs->has_border = bs->has_bt = bs->has_bb = bs->has_bl = bs->has_br = 0; bs->border_attr = 0; bs->no_bl = 1; }
                else if (prop[7] == 'l') { bs->has_bl = 0; bs->no_bl = 1; bs->side_none[3] = 1; }
                else if (prop[7] == 't') { bs->has_bt = 0; bs->side_none[0] = 1; }
                else if (prop[7] == 'b') { bs->has_bb = 0; bs->side_none[2] = 1; }
                else { bs->has_br = 0; bs->side_none[1] = 1; }
                continue;
            }
            if (w < 1) w = 1;
            if (w > 8) w = 8;
            if (!strcmp(prop, "border-left")) { bs->bl = w; bs->blc = col; bs->has_bl = 1; bs->side_none[3] = 0; }
            else if (!strcmp(prop, "border")) { bs->bw = w; bs->bc = col; bs->has_border = 1; memset(bs->side_none, 0, sizeof bs->side_none); }
            else if (!strcmp(prop, "border-top")) { bs->bt = w; bs->btc = col; bs->has_bt = 1; bs->side_none[0] = 0; }
            else if (!strcmp(prop, "border-bottom")) { bs->bb = w; bs->bbc = col; bs->has_bb = 1; bs->side_none[2] = 0; }
            else { bs->br = w; bs->brc = col; bs->has_br = 1; bs->side_none[1] = 0; }
        } else if (!strncmp(prop, "border-top-", 11) || !strncmp(prop, "border-right-", 13) || !strncmp(prop, "border-bottom-", 14) || !strncmp(prop, "border-left-", 12)) {
            /* one side's longhands (border-bottom-width:1px; border-bottom-style:solid; border-bottom-color:#eee), any order */
            int side = prop[7] == 't' ? 0 : prop[7] == 'r' ? 1 : prop[7] == 'b' ? 2 : 3;
            const char *part = strrchr(prop, '-') + 1;
            double *bw[4] = { &bs->bt, &bs->br, &bs->bb, &bs->bl };
            uint32_t *bc[4] = { &bs->btc, &bs->brc, &bs->bbc, &bs->blc };
            int *has[4] = { &bs->has_bt, &bs->has_br, &bs->has_bb, &bs->has_bl };
            if (!strcmp(part, "style")) bs->s_style[side] = (sw(val, "none") || sw(val, "hidden")) ? -1 : 1;
            else if (!strcmp(part, "width")) {
                double w = sw(val, "thin") ? 1 : sw(val, "medium") ? 3 : sw(val, "thick") ? 5 : 0;
                if (w <= 0 && !(parse_len(val, base, &w, &pct) && !pct)) w = 0;
                if (w > 0) { *bw[side] = w > 8 ? 8 : w < 1 ? 1 : w; bs->s_width[side] = 1; }
                else if (isdigit((unsigned char)val[0])) { *has[side] = 0; bs->s_style[side] = -1; if (side == 3) bs->no_bl = 1; }     /* 0 */
            } else if (!strcmp(part, "color")) { uint32_t col; if (parse_color(val, &col)) *bc[side] = col; else continue; }
            else continue;                              /* border-top-left-radius and the like */
            if (bs->s_style[side] == 1) {
                if (!bs->s_width[side] && !*has[side]) *bw[side] = 3;
                if (!*has[side] && !*bc[side]) *bc[side] = 0x999999ff;
                *has[side] = 1;
                bs->side_none[side] = 0;
            } else if (bs->s_style[side] == -1) { *has[side] = 0; bs->side_none[side] = 1; if (side == 3) bs->no_bl = 1; }
        } else if (!strcmp(prop, "border-style") || !strcmp(prop, "border-width") || !strcmp(prop, "border-color")) {
            /* the longhands, in any order (Google's cards: border-style:solid;border-width:thin;border-color:#dadce0):
             * a style other than none makes the border, medium wide unless a width is given; one value for the four sides */
            if (prop[7] == 's') bs->b_style = (sw(val, "none") || sw(val, "hidden")) ? -1 : 1;
            else if (prop[7] == 'w') {
                double w = sw(val, "thin") ? 1 : sw(val, "medium") ? 3 : sw(val, "thick") ? 5 : 0;
                if (w <= 0 && !(parse_len(val, base, &w, &pct) && !pct)) w = 0;
                if (w > 0) { bs->bw = w > 8 ? 8 : w; bs->b_width = 1; }
            } else { uint32_t col; if (parse_color(val, &col)) bs->bc = col; else continue; }
            if (bs->b_style == 1) { if (!bs->b_width && !bs->has_border) bs->bw = 3; if (!bs->has_border && prop[7] != 'c' && !bs->bc) bs->bc = 0x999999ff; bs->has_border = 1; }
            else if (bs->b_style == -1) { bs->has_border = 0; bs->border_attr = 0; bs->no_bl = 1; }
        } else if (!strcmp(prop, "border-radius") && parse_len(val, base, &px, &pct) && !pct) bs->radius = px > 40 ? 40 : px;
        else if (!strcmp(prop, "vertical-align")) bs->valign = sw(val, "middle") ? 'm' : sw(val, "bottom") ? 'b' : 't';
    }
    if (overflow_hidden && zero_height) bs->hidden = 1;
    /* margin-left:auto with margin-right:auto centers; auto on the left alone pushes to the end edge */
    if (bs->ml_auto && bs->mr_auto) bs->self_center = 1;
    else if (bs->ml_auto) bs->float_e = 1;
}

/* a border with one side taken off (Word's cells: "border:solid 1pt; border-left:none") becomes its other sides */
static void border_norm(BStyle *bs) {
    if (!bs->has_border || !(bs->side_none[0] || bs->side_none[1] || bs->side_none[2] || bs->side_none[3])) return;
    double *bw[4] = { &bs->bt, &bs->br, &bs->bb, &bs->bl };
    uint32_t *bc[4] = { &bs->btc, &bs->brc, &bs->bbc, &bs->blc };
    int *has[4] = { &bs->has_bt, &bs->has_br, &bs->has_bb, &bs->has_bl };
    for (int i = 0; i < 4; i++) if (!bs->side_none[i] && !*has[i]) { *bw[i] = bs->bw; *bc[i] = bs->bc; *has[i] = 1; }
    bs->has_border = 0;
}

/* ---- tags ---- */

enum { K_INLINE, K_BLOCK, K_DROP, K_RAW, K_IGNORE };

static int tag_is(const char *t, const char *const *list) { for (; *list; list++) if (!strcmp(t, *list)) return 1; return 0; }
static const char *const T_VOID[] = { "br", "hr", "img", "meta", "link", "input", "wbr", "col", "area", "base", "source", "track", "param", "embed", "keygen", "basefont", "image", NULL };
static const char *const T_RAW[] = { "script", "style", "textarea", "title", "xmp", "noembed", "noframes", "plaintext", "iframe", NULL };
static const char *const T_DROP[] = { "head", "object", "applet", "frame", "frameset", "noscript", "template", "svg", "math", "audio", "video", "canvas", "map",
                                      "select", "button", "option", "optgroup", "datalist", "dialog", "portal", "picture", NULL };
static const char *const T_BLOCK[] = { "div", "p", "h1", "h2", "h3", "h4", "h5", "h6", "blockquote", "pre", "center", "ul", "ol", "li", "dl", "dt", "dd",
                                       "address", "article", "section", "header", "footer", "nav", "main", "aside", "figure", "figcaption", "table",
                                       "tr", "td", "th", "caption", "body", "html", "form", "fieldset", "legend", "details", "summary", "hgroup", "menu", "listing", NULL };
static const char *const T_IGNORE[] = { "thead", "tbody", "tfoot", "colgroup", NULL };

static int kind_of(const char *t) {
    if (tag_is(t, T_RAW)) return K_RAW;
    if (tag_is(t, T_DROP)) return K_DROP;
    if (tag_is(t, T_IGNORE)) return K_IGNORE;
    if (tag_is(t, T_BLOCK)) return K_BLOCK;
    return K_INLINE;
}

/* ---- attributes ---- */

#define MAX_ATTRS 32
#define CSS_MAX_BYTES (256u << 10)      /* of <style> text read in one message */
#define CSS_MAX_RULES 512               /* selectors kept (a comma list counts each) */
#define CSS_MAX_DECL 1024               /* bytes of one rule's declarations kept */
#define CSS_MAX_COMPOUNDS 4
#define CSS_MAX_CLASSES 3
#define CSS_NAME_CAP 40
#define CSS_CLS_CAP 120
#define CSS_MAX_MATCH 48                /* rules applied to one element */
#define CSS_MAX_WORK 24000000ul         /* selector tests in one message: past it the sheets stop applying (a hostile
                                         * message can't buy seconds of matching with millions of tiny elements) */
typedef struct { char name[24]; const char *v; size_t vn; char *dec; } Attr;

static const char *attr(Attr *a, int n, const char *name) {
    for (int i = 0; i < n; i++) if (!strcmp(a[i].name, name)) return a[i].dec ? a[i].dec : "";
    return NULL;
}

/* attribute value with entities decoded (malloc) */
static char *decode_attr(const char *v, size_t n) {
    Buf b = { 0 };
    for (size_t i = 0; i < n;) {
        if (v[i] == '&') {
            size_t used;
            uint32_t cp = entity(v, n, i, &used);
            if (cp && used) { char t[4]; bput(&b, t, (size_t)put_cp(t, cp)); i += used; continue; }
        }
        bput(&b, v + i, 1);
        i++;
    }
    if (!b.p) { b.p = calloc(1, 1); }
    return b.p;
}

/* ---- the builder ---- */

typedef struct { char tag[16]; IStyle is; int frame; int list_n, ordered; char cls[CSS_CLS_CAP]; char id[CSS_NAME_CAP]; } Open;

/* ---- the message's own style sheets (<style>), a closed subset ----
 * Newsletters and Word's mail keep part of their look in <style>: p.MsoNormal{margin:0}, .btn{...}, .mobile-only
 * {display:none}. The sanitizer reads them with hard limits and applies the declarations through apply_css, the same
 * closed list of properties as a style="" attribute (no url() fetched, no expression). Selectors: a tag, .class, #id,
 * their compounds (td.a.b, p#x), the descendant and child combinators and comma lists; :link and :visited count as the
 * plain element. A selector with anything else (attribute tests, +, ~, any other pseudo-class or element) is dropped
 * whole: its rule simply doesn't apply. At-rules: @media blocks are read only when they hold for a wide screen (no
 * max-width, max-device-width, print or dark preference): Mail's pane is laid out as a desktop one; every other
 * at-rule (@import, @font-face, @page, @supports…) is skipped. A sheet applies to the elements after it. */
typedef struct { char tag[16]; char id[CSS_NAME_CAP]; char cls[CSS_MAX_CLASSES][CSS_NAME_CAP]; int ncls; char comb; } CssComp;   /* comb: ' ' or '>' to the one before */
typedef struct { CssComp c[CSS_MAX_COMPOUNDS]; int n, spec, decl; } CssRule;
typedef struct { char *norm, *imp; } CssDecl;
typedef struct { int kids; char kind; } Frame;
typedef struct { char *href; char *orig; Buf text; int warn; } Link;  /* orig: the link before url_clean() */

typedef struct {
    JBuf out;
    Open open[HTML_MAX_DEPTH * 2];
    int nopen;
    Frame fr[HTML_MAX_DEPTH + 2];
    int nfr;
    IStyle cur;
    Buf run;
    IStyle run_st;
    int space, line_start;
    Link links[HTML_MAX_LINKS];
    int nlinks, cur_link;
    char *remote[HTML_MAX_REMOTE];
    int nremote;
    HtmlStats st;
    uint32_t root_bg; int has_root_bg;
    HtmlData *data; int ndata;
    int colors;
    CssRule *css; int ncss;
    CssDecl *cdecl; int ncdecl;
    size_t css_bytes;
    unsigned long css_work;
} H;

/* ---- style sheets: parsing ---- */

static int css_name_char(unsigned char c) { return isalnum(c) || c == '-' || c == '_' || c >= 0x80; }

/* one selector (no comma) → r; 0 when it uses anything outside the subset (the rule is then not kept for it) */
static int css_selector(const char *p, const char *end, CssRule *r) {
    memset(r, 0, sizeof *r);
    char comb = 0;
    int ids = 0, classes = 0, tags = 0;
    while (p < end) {
        while (p < end && isspace((unsigned char)*p)) { p++; if (r->n && !comb) comb = ' '; }
        if (p >= end) break;
        if (*p == '>') { if (!r->n) return 0; comb = '>'; p++; continue; }
        if (r->n >= CSS_MAX_COMPOUNDS) return 0;
        CssComp *c = &r->c[r->n];
        c->comb = r->n ? (comb ? comb : ' ') : 0;
        comb = 0;
        int any = 0;
        if (*p == '*') { p++; any = 1; }
        else if (isalpha((unsigned char)*p)) {
            size_t k = 0;
            while (p < end && css_name_char((unsigned char)*p)) { if (k + 1 >= sizeof c->tag) return 0; c->tag[k++] = (char)tolower((unsigned char)*p); p++; }
            c->tag[k] = 0;
            tags++; any = 1;
        }
        while (p < end && (*p == '.' || *p == '#' || *p == ':')) {
            char kind = *p++;
            if (kind == ':') {                  /* :link and :visited are the element itself; any other pseudo: not ours */
                size_t l = (size_t)(end - p) >= 7 && !strncasecmp(p, "visited", 7) ? 7 : (size_t)(end - p) >= 4 && !strncasecmp(p, "link", 4) ? 4 : 0;
                if (!l || (p + l < end && (css_name_char((unsigned char)p[l]) || p[l] == '('))) return 0;
                p += l; any = 1;
                continue;
            }
            char name[CSS_NAME_CAP];
            size_t k = 0;
            while (p < end && css_name_char((unsigned char)*p)) { if (k + 1 >= sizeof name) return 0; name[k++] = (char)tolower((unsigned char)*p); p++; }
            if (!k) return 0;
            name[k] = 0;
            if (kind == '#') { if (c->id[0]) return 0; memcpy(c->id, name, k + 1); ids++; }
            else { if (c->ncls >= CSS_MAX_CLASSES) return 0; memcpy(c->cls[c->ncls++], name, k + 1); classes++; }
            any = 1;
        }
        if (!any) return 0;                     /* [attr], +, ~, a stray character */
        if (p < end && !isspace((unsigned char)*p) && *p != '>') return 0;
        r->n++;
    }
    if (!r->n || comb == '>') return 0;
    r->spec = ids * 100 + classes * 10 + tags;
    return 1;
}

/* a block's declarations, the !important ones apart (they are applied after the element's own style="") */
static void css_split(const char *d, const char *end, char *norm, char *imp, size_t cap) {
    size_t nn = 0, ni = 0;
    while (d < end) {
        const char *a = d;
        int par = 0;
        while (d < end && (par || *d != ';')) { if (*d == '(') par++; else if (*d == ')' && par) par--; d++; }
        const char *e = d;
        if (d < end) d++;
        while (a < e && isspace((unsigned char)*a)) a++;
        while (e > a && isspace((unsigned char)e[-1])) e--;
        size_t l = (size_t)(e - a);
        if (!l || !memchr(a, ':', l)) continue;
        int important = 0;
        for (const char *q = a; q + 10 <= e; q++) if (*q == '!' && !strncasecmp(q, "!important", 10)) { important = 1; break; }
        char *to = important ? imp : norm;
        size_t *n = important ? &ni : &nn;
        if (*n + l + 2 > cap) continue;
        memcpy(to + *n, a, l);
        to[*n + l] = ';';
        *n += l + 1;
    }
    norm[nn] = 0;
    imp[ni] = 0;
}

/* does an @media query hold for Mail's pane? It is laid out as a wide screen: anything for a narrow one, for print or
 * for a dark preference doesn't (the same answer every time, whatever the window's width) */
static int css_media_ok(const char *q, const char *end) {
    char t[200];
    size_t n = 0;
    if ((size_t)(end - q) >= sizeof t) return 0;
    for (; q < end; q++) t[n++] = (char)tolower((unsigned char)*q);
    t[n] = 0;
    static const char *const no[] = { "max-width", "max-device-width", "max-height", "max-device-height", "print", "prefers-color-scheme", "prefers-reduced",
                                      "speech", "orientation", "hover", "pointer", "not ", "aural", "tty", "handheld", NULL };
    for (int i = 0; no[i]; i++) if (strstr(t, no[i])) return 0;
    return 1;
}

static void css_rules(H *h, const char *p, const char *end, int depth) {
    while (p < end && h->ncss < CSS_MAX_RULES) {
        while (p < end && (isspace((unsigned char)*p) || *p == ';' || *p == '}')) p++;
        if (p >= end) break;
        const char *sel = p;
        while (p < end && *p != '{' && *p != ';' && *p != '}') p++;
        if (p >= end) break;
        if (*p != '{') { p++; continue; }               /* "@import …;" or a stray piece */
        const char *sel_end = p++;
        const char *b = p;
        int d = 1;
        while (p < end && d) { if (*p == '{') d++; else if (*p == '}') d--; if (d) p++; }
        const char *b_end = p;
        if (p < end) p++;
        if (*sel == '@') {
            if (depth < 2 && sel_end - sel > 6 && !strncasecmp(sel, "@media", 6) && css_media_ok(sel + 6, sel_end)) css_rules(h, b, b_end, depth + 1);
            continue;
        }
        char norm[CSS_MAX_DECL], imp[CSS_MAX_DECL];
        css_split(b, b_end, norm, imp, sizeof norm);
        if (!norm[0] && !imp[0]) continue;
        int di = -1;
        for (const char *q = sel; q <= sel_end && h->ncss < CSS_MAX_RULES;) {
            const char *e = q;
            while (e < sel_end && *e != ',') e++;
            CssRule r;
            if (css_selector(q, e, &r)) {
                if (di < 0) {
                    CssDecl *nd = realloc(h->cdecl, (size_t)(h->ncdecl + 1) * sizeof *nd);
                    if (!nd) return;
                    h->cdecl = nd;
                    nd[h->ncdecl].norm = norm[0] ? strdup(norm) : NULL;
                    nd[h->ncdecl].imp = imp[0] ? strdup(imp) : NULL;
                    di = h->ncdecl++;
                }
                CssRule *nr = realloc(h->css, (size_t)(h->ncss + 1) * sizeof *nr);
                if (!nr) return;
                h->css = nr;
                r.decl = di;
                nr[h->ncss++] = r;
            }
            q = e + 1;
        }
    }
}

/* the text of one <style>: comments and the "<!--" "-->" wrappers out, then its rules (within the message's budget) */
static void css_parse(H *h, const char *s, size_t n) {
    if (h->css_bytes >= CSS_MAX_BYTES || h->ncss >= CSS_MAX_RULES) return;
    if (n > CSS_MAX_BYTES - h->css_bytes) n = CSS_MAX_BYTES - h->css_bytes;
    h->css_bytes += n;
    char *t = malloc(n + 1);
    if (!t) return;
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++;
            i = i + 1 < n ? i + 2 : n;
            t[o++] = ' ';
            continue;
        }
        if (i + 3 < n && !memcmp(s + i, "<!--", 4)) { i += 4; continue; }
        if (i + 2 < n && !memcmp(s + i, "-->", 3)) { i += 3; continue; }
        unsigned char c = (unsigned char)s[i++];
        t[o++] = c < 0x20 ? ' ' : (char)c;
    }
    t[o] = 0;
    css_rules(h, t, t + o, 0);
    free(t);
}

/* ---- style sheets: matching ---- */

/* an element's classes as " a b c " (lowercase) and its id, for the selectors */
static void css_ident(Attr *a, int na, char *cls, size_t ccap, char *id, size_t icap) {
    size_t o = 0;
    cls[o++] = ' ';
    const char *v = attr(a, na, "class");
    for (; v && *v && o + 2 < ccap; v++) {
        if (isspace((unsigned char)*v)) { if (cls[o - 1] != ' ') cls[o++] = ' '; }
        else cls[o++] = (char)tolower((unsigned char)*v);
    }
    if (cls[o - 1] != ' ') cls[o++] = ' ';
    cls[o] = 0;
    size_t k = 0;
    v = attr(a, na, "id");
    for (; v && *v && k + 1 < icap; v++) if (!isspace((unsigned char)*v)) id[k++] = (char)tolower((unsigned char)*v);
    id[k] = 0;
}

static int css_comp_match(const CssComp *c, const char *tag, const char *cls, const char *id) {
    if (c->tag[0] && strcmp(c->tag, tag)) return 0;
    if (c->id[0] && strcmp(c->id, id)) return 0;
    for (int i = 0; i < c->ncls; i++) {
        char nd[CSS_NAME_CAP + 3];
        snprintf(nd, sizeof nd, " %s ", c->cls[i]);
        if (!strstr(cls, nd)) return 0;
    }
    return 1;
}

static int css_rule_match(H *h, const CssRule *r, const char *tag, const char *cls, const char *id) {
    if (!css_comp_match(&r->c[r->n - 1], tag, cls, id)) return 0;
    int at = h->nopen;                              /* the ancestors are open[0 .. at-1] */
    for (int k = r->n - 2; k >= 0; k--) {
        char comb = r->c[k + 1].comb;
        int found = -1;
        for (int j = at - 1; j >= 0; j--) {
            const Open *o = &h->open[j];
            h->css_work++;
            if (css_comp_match(&r->c[k], o->tag, o->cls, o->id)) { found = j; break; }
            if (comb == '>') break;
        }
        if (found < 0) return 0;
        at = found;
    }
    return 1;
}

/* the rules that hold for an element, least specific first and in the sheet's order among equals (the cascade) */
static int css_collect(H *h, const char *tag, const char *cls, const char *id, int *m) {
    int n = 0;
    if (h->css_work > CSS_MAX_WORK) return 0;
    h->css_work += (unsigned long)h->ncss;
    for (int i = 0; i < h->ncss && n < CSS_MAX_MATCH; i++) {
        if (!css_rule_match(h, &h->css[i], tag, cls, id)) continue;
        int k = n++;
        while (k > 0 && h->css[m[k - 1]].spec > h->css[i].spec) { m[k] = m[k - 1]; k--; }
        m[k] = i;
    }
    return n;
}

static void frame_sep(H *h) {
    Frame *f = &h->fr[h->nfr - 1];
    if (f->kids++) jb_raw(&h->out, ",");
}

static int istyle_eq(const IStyle *a, const IStyle *b) {
    return a->b == b->b && a->i == b->i && a->u == b->u && a->st == b->st && a->mono == b->mono && a->has_color == b->has_color &&
           (!a->has_color || a->color == b->color) && a->fs == b->fs && a->link == b->link && a->has_bg == b->has_bg && (!a->has_bg || a->bg == b->bg) &&
           a->nowrap == b->nowrap && a->lh == b->lh && a->lhm == b->lhm && a->nounder == b->nounder && a->tt == b->tt;
}

static void color_json(JBuf *o, const char *k, uint32_t c) {
    if ((c & 0xff) == 0xff) jb_printf(o, ",\"%s\":\"#%06x\"", k, c >> 8);
    else jb_printf(o, ",\"%s\":\"#%08x\"", k, c);
}

static void flush_run(H *h) {
    if (!h->run.n) return;
    if (h->st.nodes++ >= HTML_MAX_NODES) { h->st.truncated = 1; h->run.n = 0; return; }
    frame_sep(h);
    jb_raw(&h->out, "{\"t\":\"x\",\"x\":");
    jb_strn(&h->out, h->run.p, h->run.n);
    IStyle *s = &h->run_st;
    if (s->b || s->i || s->u || s->st || s->mono || s->has_color || s->fs > 0 || s->has_bg || s->nowrap || s->lh > 0 || s->lhm > 0 || (s->nounder && s->link >= 0) || s->tt) {
        jb_raw(&h->out, ",\"s\":{\"_\":0");
        if (s->b) jb_raw(&h->out, ",\"b\":1");
        if (s->i) jb_raw(&h->out, ",\"i\":1");
        if (s->u) jb_raw(&h->out, ",\"u\":1");
        if (s->st) jb_raw(&h->out, ",\"st\":1");
        if (s->mono) jb_raw(&h->out, ",\"mono\":1");
        if (s->has_color) { color_json(&h->out, "c", s->color); h->colors = 1; }
        if (s->has_bg) color_json(&h->out, "bg", s->bg);
        if (s->fs > 0) jb_printf(&h->out, ",\"fs\":%d", (int)(s->fs + 0.5));
        if (s->nowrap) jb_raw(&h->out, ",\"nr\":1");
        if (s->tt) jb_printf(&h->out, ",\"tt\":\"%c\"", s->tt);
        if (s->nounder && s->link >= 0) jb_raw(&h->out, ",\"nu\":1");
        if (s->lh > 0) jb_printf(&h->out, ",\"lh\":%d", (int)(s->lh + 0.5));
        else if (s->lhm > 0) jb_printf(&h->out, ",\"lm\":%d", (int)(s->lhm * 100 + 0.5));
        jb_raw(&h->out, "}");
    }
    if (s->link >= 0) jb_printf(&h->out, ",\"l\":%d", s->link);
    jb_raw(&h->out, "}");
    h->run.n = 0;
}

static void block_break(H *h) {
    flush_run(h);
    h->space = 0;
    h->line_start = 1;
}

static void add_text(H *h, const char *s, size_t n) {
    /* s: UTF-8, already decoded */
    for (size_t i = 0; i < n;) {
        uint32_t cp = next_cp(s, n, &i);
        if (invisible(cp)) continue;
        if (h->cur.zero) continue;          /* font-size 0: not shown (and no space either) */
        if (!h->cur.pre && (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\f')) { if (!h->line_start) h->space = 1; continue; }
        if (h->cur.pre && cp == '\r') continue;
        if (h->cur.pre && cp == '\n') {
            flush_run(h);
            if (h->st.nodes++ < HTML_MAX_NODES) { frame_sep(h); jb_raw(&h->out, "{\"t\":\"br\"}"); }
            h->line_start = 1;
            continue;
        }
        if (cp < 0x20 && cp != '\t') continue;
        if (h->run.n && !istyle_eq(&h->run_st, &h->cur)) flush_run(h);
        if (!h->run.n) h->run_st = h->cur;
        if (h->space) {
            bput(&h->run, " ", 1);
            if (h->cur_link >= 0) bput(&h->links[h->cur_link].text, " ", 1);
        }
        h->space = 0;
        h->line_start = 0;
        char t[4];
        int k = put_cp(t, cp);
        bput(&h->run, t, (size_t)k);
        if (h->cur_link >= 0 && h->links[h->cur_link].text.n < 600) bput(&h->links[h->cur_link].text, t, (size_t)k);
    }
}

static void bstyle_json(H *h, const BStyle *b, const IStyle *is) {
    JBuf *o = &h->out;
    jb_raw(o, ",\"s\":{\"_\":0");
    if (b->align) jb_printf(o, ",\"a\":\"%c\"", b->align);
    if (b->self_center) jb_raw(o, ",\"ac\":1");
    if (b->has_bg) { color_json(o, "bg", b->bg); h->colors = 1; }
    if (b->has_pad) jb_printf(o, ",\"p\":[%d,%d,%d,%d]", (int)b->pad[0], (int)b->pad[1], (int)b->pad[2], (int)b->pad[3]);
    if (b->mt >= 1) jb_printf(o, ",\"mt\":%d", (int)(b->mt > 60 ? 60 : b->mt));
    if (b->mb >= 1) jb_printf(o, ",\"mb\":%d", (int)(b->mb > 60 ? 60 : b->mb));
    if (b->has_w) jb_printf(o, b->wpct ? ",\"wp\":%d" : ",\"w\":%d", (int)(b->w > 4000 ? 4000 : b->w));
    if (b->has_mw) jb_printf(o, b->mwpct ? ",\"mwp\":%d" : ",\"mw\":%d", (int)(b->mw > 4000 ? 4000 : b->mw));
    if (b->has_nw) jb_printf(o, ",\"nw\":%d", (int)(b->nw > 4000 ? 4000 : b->nw));
    if (b->has_h) jb_printf(o, ",\"h\":%d", (int)(b->h > 2000 ? 2000 : b->h));
    if (b->has_bt) { jb_printf(o, ",\"bt\":%d", (int)(b->bt + 0.5) ? (int)(b->bt + 0.5) : 1); color_json(o, "btc", b->btc); }
    if (b->has_bb) { jb_printf(o, ",\"bb\":%d", (int)(b->bb + 0.5) ? (int)(b->bb + 0.5) : 1); color_json(o, "bbc", b->bbc); }
    if (b->display == 'i') jb_raw(o, ",\"ib\":1");
    if (b->calign) jb_printf(o, ",\"ca\":\"%c\"", b->calign);
    if (b->float_e) jb_raw(o, ",\"fe\":1");
    if (b->border_attr && b->has_border) jb_raw(o, ",\"ba\":1");
    if (b->has_sp && b->sp > 0) jb_printf(o, ",\"sp\":%d", (int)(b->sp > 30 ? 30 : b->sp));
    if (b->has_border) { jb_printf(o, ",\"bw\":%d", (int)(b->bw + 0.5) ? (int)(b->bw + 0.5) : 1); color_json(o, "bc", b->bc); }
    if (b->has_bl) { jb_printf(o, ",\"bl\":%d", (int)(b->bl + 0.5) ? (int)(b->bl + 0.5) : 1); color_json(o, "blc", b->blc); }
    if (b->has_br) { jb_printf(o, ",\"br\":%d", (int)(b->br + 0.5) ? (int)(b->br + 0.5) : 1); color_json(o, "brc", b->brc); }
    if (b->ml >= 1) jb_printf(o, ",\"ml\":%d", (int)(b->ml > 200 ? 200 : b->ml));
    if (b->mr >= 1) jb_printf(o, ",\"mr\":%d", (int)(b->mr > 200 ? 200 : b->mr));
    if (b->fl && !b->float_e && !b->self_center) jb_raw(o, ",\"fl\":1");
    if (b->radius > 0) jb_printf(o, ",\"r\":%d", (int)b->radius);
    if (b->valign) jb_printf(o, ",\"va\":\"%c\"", b->valign);
    if (is && is->pre) jb_raw(o, ",\"pre\":1");
    jb_raw(o, "}");
}

static int open_frame(H *h, const char *t, const BStyle *b, const char *extra) {
    if (h->nfr >= HTML_MAX_DEPTH) { block_break(h); return 0; }
    block_break(h);
    if (h->st.nodes++ >= HTML_MAX_NODES) { h->st.truncated = 1; return 0; }
    frame_sep(h);
    jb_printf(&h->out, "{\"t\":\"%s\"", t);
    bstyle_json(h, b, &h->cur);
    if (extra) jb_raw(&h->out, extra);
    jb_raw(&h->out, ",\"c\":[");
    h->fr[h->nfr].kids = 0;
    h->fr[h->nfr].kind = !strcmp(t, "tbl") ? 'T' : !strcmp(t, "tr") ? 'R' : !strcmp(t, "td") ? 'D' : 'B';
    h->nfr++;
    return 1;
}

static void close_frame(H *h) {
    block_break(h);
    if (h->nfr <= 1) return;
    jb_raw(&h->out, "]}");
    h->nfr--;
}

static void end_link(H *h) {
    if (h->cur_link < 0) return;
    Link *l = &h->links[h->cur_link];
    const char *why = html_link_warning(l->text.p ? l->text.p : "", l->href);
    if (why) { l->warn = 1; h->st.warn++; }
    h->cur_link = -1;
    h->cur.link = -1;
}

/* Closes open elements from the top down to index idx (inclusive). */
static void pop_to(H *h, int idx) {
    while (h->nopen > idx) {
        Open *o = &h->open[--h->nopen];
        if (!strcmp(o->tag, "a")) end_link(h);
        if (o->frame) close_frame(h);
        else if (kind_of(o->tag) == K_BLOCK) block_break(h);
        flush_run(h);
        h->cur = o->is;          /* the style from before it was opened */
        if (h->cur_link >= 0 && h->cur.link != h->cur_link) h->cur_link = h->cur.link;
    }
}

static int find_open(H *h, const char *tag, const char *const *stop) {
    for (int i = h->nopen - 1; i >= 0; i--) {
        if (!strcmp(h->open[i].tag, tag)) return i;
        if (stop && tag_is(h->open[i].tag, stop)) return -1;
    }
    return -1;
}

static const char *const STOP_CELL[] = { "td", "th", "table", NULL };
static const char *const STOP_TABLE[] = { "table", NULL };
static const char *const STOP_LIST[] = { "ul", "ol", "table", "td", "th", NULL };

static int is_ip_host(const char *h) {
    if (h[0] == '[') return 1;
    int dots = 0, digits = 1;
    for (const char *c = h; *c; c++) { if (*c == '.') dots++; else if (!isdigit((unsigned char)*c)) digits = 0; }
    return digits && dots == 3;
}

void html_url_host(const char *url, char *out, size_t cap) {
    if (!cap) return;
    out[0] = 0;
    if (!url) return;
    const char *p = url;
    while (*p == ' ') p++;
    const char *sch = strstr(p, "://");
    if (sch && sch - p < 10) p = sch + 3;
    else if (!strncasecmp(p, "www.", 4)) { /* no scheme */ }
    else return;
    const char *end = p;
    while (*end && *end != '/' && *end != '?' && *end != '#') end++;
    /* user@host */
    const char *at = NULL;
    for (const char *c = p; c < end; c++) if (*c == '@') at = c;
    if (at) p = at + 1;
    const char *colon = NULL;
    for (const char *c = p; c < end; c++) if (*c == ':' && p[0] != '[') colon = c;
    if (colon) end = colon;
    size_t n = (size_t)(end - p);
    if (n >= cap) n = cap - 1;
    for (size_t i = 0; i < n; i++) out[i] = (char)tolower((unsigned char)p[i]);
    out[n] = 0;
    while (n && out[n - 1] == '.') out[--n] = 0;
    if (n >= 4 && !strncmp(out, "www.", 4)) memmove(out, out + 4, n - 3);
}

static int host_match(const char *a, const char *b) {
    if (!strcmp(a, b)) return 1;
    size_t la = strlen(a), lb = strlen(b);
    if (la > lb && a[la - lb - 1] == '.' && !strcmp(a + la - lb, b)) return 1;
    if (lb > la && b[lb - la - 1] == '.' && !strcmp(b + lb - la, a)) return 1;
    return 0;
}

/* Does the text look like a web address? Stores the host in out. */
static int text_as_url(const char *t, char *out, size_t cap) {
    char buf[600];
    size_t n = 0;
    while (*t == ' ') t++;
    for (; *t && n + 1 < sizeof buf; t++) buf[n++] = *t;
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '.' || buf[n - 1] == '/')) n--;
    buf[n] = 0;
    if (!n || strchr(buf, ' ')) return 0;
    if (!strncasecmp(buf, "http://", 7) || !strncasecmp(buf, "https://", 8) || !strncasecmp(buf, "www.", 4)) {
        html_url_host(buf, out, cap);
        return out[0] != 0;
    }
    /* domain.tld[/...] */
    const char *slash = strchr(buf, '/');
    size_t hl = slash ? (size_t)(slash - buf) : n;
    if (hl >= cap || hl < 4) return 0;
    int dot = 0;
    for (size_t i = 0; i < hl; i++) {
        char c = buf[i];
        if (c == '.') dot = 1;
        else if (!isalnum((unsigned char)c) && c != '-' && (unsigned char)c < 0x80) return 0;
        if (c == '@') return 0;
    }
    if (!dot) return 0;
    /* the last label must be letters (a TLD), not "3.5" */
    const char *ld = strrchr(buf, '.');
    if (!ld || (size_t)(ld - buf) >= hl || !isalpha((unsigned char)ld[1])) return 0;
    for (size_t i = 0; i < hl; i++) out[i] = (char)tolower((unsigned char)buf[i]);
    out[hl] = 0;
    if (!strncmp(out, "www.", 4)) memmove(out, out + 4, strlen(out + 4) + 1);
    return 1;
}

const char *html_link_warning(const char *text, const char *href) {
    if (!href) return NULL;
    if (!strncasecmp(href, "mailto:", 7)) {
        /* text shaped like an email address different from the mailto one */
        char tt[300];
        snprintf(tt, sizeof tt, "%s", text ? text : "");
        char *a = tt; while (*a == ' ') a++;
        size_t l = strlen(a); while (l && a[l - 1] == ' ') a[--l] = 0;
        if (strchr(a, '@') && !strchr(a, ' ')) {
            const char *m = href + 7;
            size_t ml = strcspn(m, "?");
            if (strlen(a) != ml || strncasecmp(a, m, ml)) return "deceptive";
        }
        return NULL;
    }
    char hh[256];
    html_url_host(href, hh, sizeof hh);
    if (!hh[0]) return NULL;
    /* user@ in the authority: "https://bank.com@other.net" */
    const char *p = strstr(href, "://");
    if (p) {
        p += 3;
        const char *e = p + strcspn(p, "/?#");
        if (memchr(p, '@', (size_t)(e - p))) return "userinfo";
    }
    char th[256];
    int looks = text_as_url(text ? text : "", th, sizeof th);
    if (is_ip_host(hh) && looks) return "ip";
    if (looks && !host_match(th, hh)) return "deceptive";
    if (looks && strstr(hh, "xn--") && !strstr(th, "xn--")) return "punycode";
    return NULL;
}

static int href_ok(const char *v) {
    /* no whitespace or control characters inside the scheme ("java\tscript:") */
    char sch[16];
    size_t n = 0;
    for (const char *c = v; *c && n + 1 < sizeof sch; c++) {
        if ((unsigned char)*c <= 0x20) continue;
        if (*c == ':') break;
        sch[n++] = (char)tolower((unsigned char)*c);
    }
    sch[n] = 0;
    if (!strchr(v, ':')) return 0;
    return !strcmp(sch, "http") || !strcmp(sch, "https") || !strcmp(sch, "mailto");
}

static int add_remote(H *h, const char *url) {
    for (int i = 0; i < h->nremote; i++) if (!strcmp(h->remote[i], url)) return i;
    if (h->nremote >= HTML_MAX_REMOTE) return -1;
    h->remote[h->nremote] = strdup(url);
    if (!h->remote[h->nremote]) return -1;
    return h->nremote++;
}

static void do_img(H *h, Attr *a, int na, const BStyle *bs) {
    const char *src = attr(a, na, "src");
    if (!src || !*src) return;
    while (*src == ' ' || *src == '\n' || *src == '\t') src++;
    double w = 0, hh = 0, px; int pct = 0, wpct = 0;
    const char *ws = attr(a, na, "width"), *hs = attr(a, na, "height");
    if (ws && parse_len(ws, 14, &px, &pct)) { w = px; wpct = pct; }
    if (hs && parse_len(hs, 14, &px, &pct) && !pct) hh = px;
    double aw = !wpct ? w : 0;                  /* the width attribute in px: what the height attribute goes with */
    if (bs->has_w) { w = bs->w; wpct = bs->wpct; }
    if (bs->has_h) hh = bs->h;                  /* CSS over the attribute */
    if (!wpct && ((ws && w <= 2 && hs && hh <= 2) || (ws && w == 0) || (hs && hh == 0) || (bs->has_w && bs->has_h && w <= 2 && hh <= 2))) { h->st.trackers++; return; }
    /* height:auto (every newsletter's "img{max-width:100%;height:auto}"): the picture keeps its shape. With both
     * attributes the shape is known: the height follows a width CSS changed, and "rw" lets the layout do the same
     * for a percentage; with no such pair the height is the picture's own */
    double rw = 0;
    if (bs->h_auto) {
        if (aw > 0 && hh > 0) { if (wpct) rw = aw; else if (bs->has_w && w > 0) hh = hh * w / aw; }
        else if (bs->has_w || wpct) hh = 0;
    }
    char ref[32];
    if (!strncasecmp(src, "cid:", 4)) { h->st.cid++; ref[0] = 0; }
    else if (!strncasecmp(src, "http://", 7) || !strncasecmp(src, "https://", 8)) {
        int k = add_remote(h, src);
        if (k < 0) return;
        snprintf(ref, sizeof ref, "r:%d", k);
        h->st.remote++;
    } else if (!strncasecmp(src, "data:image/", 11)) {
        const char *semi = strstr(src, ";base64,");
        if (!semi || !h->data || h->ndata >= HTML_MAX_DATA) return;
        HtmlData *d = &h->data[h->ndata];
        size_t tl = (size_t)(semi - (src + 11));
        if (tl >= sizeof d->type) return;
        memcpy(d->type, src + 11, tl);
        d->type[tl] = 0;
        if (strcmp(d->type, "png") && strcmp(d->type, "jpeg") && strcmp(d->type, "jpg") && strcmp(d->type, "gif") && strcmp(d->type, "bmp")) return;
        d->p = semi + 8;     /* points to the decoded copy (attributes live until the end) */
        d->n = strlen(d->p);
        snprintf(ref, sizeof ref, "d:%d", h->ndata);
        h->ndata++;
        h->st.data++;
    } else return;            /* relative paths, file:, javascript: … */
    flush_run(h);
    if (h->st.nodes++ >= HTML_MAX_NODES) { h->st.truncated = 1; return; }
    frame_sep(h);
    jb_raw(&h->out, "{\"t\":\"img\",\"src\":");
    if (ref[0]) jb_str(&h->out, ref);
    else {
        char cid[200];
        snprintf(cid, sizeof cid, "cid:%s", src + 4);
        jb_str(&h->out, cid);
    }
    if (w > 0) jb_printf(&h->out, wpct ? ",\"wp\":%d" : ",\"w\":%d", (int)(w > 4000 ? 4000 : w));
    if (hh > 0) jb_printf(&h->out, ",\"h\":%d", (int)(hh > 4000 ? 4000 : hh));
    if (rw > 0) jb_printf(&h->out, ",\"rw\":%d", (int)(rw > 4000 ? 4000 : rw));
    if (bs->has_mw && !bs->mwpct && bs->mw >= 1) jb_printf(&h->out, ",\"mw\":%d", (int)(bs->mw > 4000 ? 4000 : bs->mw));
    const char *alt = attr(a, na, "alt");
    if (alt && *alt) { char t[200]; snprintf(t, sizeof t, "%s", alt); jb_raw(&h->out, ",\"alt\":"); jb_str(&h->out, t); }
    if (h->cur.link >= 0) jb_printf(&h->out, ",\"l\":%d", h->cur.link);
    if (bs->align) jb_printf(&h->out, ",\"a\":\"%c\"", bs->align);
    if (bs->display == 'b') jb_raw(&h->out, ",\"d\":1");          /* display:block: on a line of its own */
    jb_raw(&h->out, "}");
    h->line_start = 0;
}

/* a list item's marker: 3. / c. / C. / iii. / III. */
static void list_marker(char kind, int n, char *out, size_t cap) {
    if ((kind == 'a' || kind == 'A') && n >= 1 && n <= 18278) {
        char t[8]; int k = 0;
        for (int v = n; v > 0; v = (v - 1) / 26) t[k++] = (char)((kind == 'a' ? 'a' : 'A') + (v - 1) % 26);
        size_t o = 0;
        while (k > 0 && o + 2 < cap) out[o++] = t[--k];
        out[o++] = '.'; out[o] = 0;
        return;
    }
    if ((kind == 'i' || kind == 'I') && n >= 1 && n <= 3999) {
        static const int val[] = { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
        static const char *const lo[] = { "m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i" };
        size_t o = 0;
        int v = n;
        for (int i = 0; i < 13; i++) while (v >= val[i]) { for (const char *c = lo[i]; *c && o + 2 < cap; c++) out[o++] = (char)(kind == 'I' ? toupper((unsigned char)*c) : *c); v -= val[i]; }
        out[o++] = '.'; out[o] = 0;
        return;
    }
    snprintf(out, cap, "%d.", n);
}

/* Legacy presentational attributes (bgcolor, align, width…) */
static void legacy_attrs(Attr *a, int na, IStyle *is, BStyle *bs, const char *tag) {
    const char *v;
    if (!strcmp(tag, "th")) bs->align = 'c';           /* a header cell is centered unless told otherwise */
    uint32_t c;
    double px; int pct;
    if ((v = attr(a, na, "bgcolor")) && parse_color(v, &c)) { bs->bg = c; bs->has_bg = 1; }
    if ((v = attr(a, na, "align"))) {
        if (!strcmp(tag, "table") || !strcmp(tag, "img")) {
            if (!strcasecmp(v, "center")) bs->self_center = 1;
            else if (!strcasecmp(v, "right") && !strcmp(tag, "table")) bs->float_e = 1;
            else if (!strcasecmp(v, "left") && !strcmp(tag, "table")) bs->fl = 1;        /* a float: Mailchimp's columns, "ghost tables" */
        }
        else {
            bs->align = !strcasecmp(v, "center") ? 'c' : !strcasecmp(v, "right") ? 'e' : !strcasecmp(v, "justify") ? 'j' : 's';
            /* the attribute (not CSS text-align) also centers the tables inside, as every mail client does */
            if (bs->align == 'c' || bs->align == 'e') bs->calign = bs->align;
        }
    }
    if ((v = attr(a, na, "height")) && strcmp(tag, "img") && parse_len(v, 14, &px, &pct) && !pct && px > 0) { bs->h = px; bs->has_h = 1; }
    if (!strcmp(tag, "table") && (v = attr(a, na, "cellspacing"))) { bs->sp = hnum(v, 0, 30, 0); bs->has_sp = 1; }
    if ((v = attr(a, na, "valign"))) bs->valign = !strcasecmp(v, "middle") ? 'm' : !strcasecmp(v, "bottom") ? 'b' : 't';
    if (strcmp(tag, "img") && (v = attr(a, na, "width")) && parse_len(v, 14, &px, &pct) && px > 0) { bs->w = px; bs->wpct = pct; bs->has_w = 1; }
    if (!strcmp(tag, "table") && (v = attr(a, na, "border")) && hnum(v, 0, 4, 0) > 0) { bs->bw = hnum(v, 0, 4, 0); bs->bc = 0x999999ff; bs->has_border = 1; bs->border_attr = 1; }
    if (!strcmp(tag, "font")) {
        if ((v = attr(a, na, "color")) && parse_color(v, &c)) { is->color = c; is->has_color = 1; }
        if ((v = attr(a, na, "size"))) {
            static const int fsz[] = { 10, 10, 13, 15, 18, 24, 32, 44 };
            int k = hnum(v, -10, 10, 3);
            if (v[0] == '+') k = 3 + hnum(v + 1, 0, 10, 0); else if (v[0] == '-') k = 3 - hnum(v + 1, 0, 10, 0);
            if (k < 1) k = 1;
            if (k > 7) k = 7;
            is->fs = fsz[k];
            is->zero = 0;
        }
        if ((v = attr(a, na, "face"))) is->mono = strcasestr(v, "mono") || strcasestr(v, "courier");
    }
    if (!strcmp(tag, "body") && (v = attr(a, na, "text")) && parse_color(v, &c)) { is->color = c; is->has_color = 1; }
    if ((v = attr(a, na, "hidden"))) bs->hidden = 1;
    if ((!strcmp(tag, "td") || !strcmp(tag, "th")) && attr(a, na, "nowrap")) is->nowrap = 1;
    if (!strcmp(tag, "hr")) {
        if ((v = attr(a, na, "size")) && hnum(v, 0, 40, 0) > 0) { bs->h = hnum(v, 0, 40, 0); bs->has_h = 1; }
        if ((v = attr(a, na, "color")) && parse_color(v, &c)) { bs->bg = c; bs->has_bg = 1; }
    }
    if ((!strcmp(tag, "ol") || !strcmp(tag, "ul") || !strcmp(tag, "li")) && (v = attr(a, na, "type")) && *v) {
        if (!strcasecmp(v, "none")) is->lst = 'n';
        else if (!strcasecmp(v, "disc") || !strcasecmp(v, "circle") || !strcasecmp(v, "square")) is->lst = 'd';
        else if (!v[1] && (*v == '1' || *v == 'a' || *v == 'A' || *v == 'i' || *v == 'I')) is->lst = *v;
    }
}

static void open_tag(H *h, const char *tag, Attr *a, int na, int selfclose) {
    int kind = kind_of(tag);
    if (kind == K_IGNORE) return;
    int is_void = tag_is(tag, T_VOID);
    /* implicit closes */
    if (kind == K_BLOCK) {
        int p = find_open(h, "p", STOP_CELL);
        if (p >= 0 && strcmp(tag, "td") && strcmp(tag, "th") && strcmp(tag, "tr")) pop_to(h, p);
    }
    if (!strcmp(tag, "li")) { int k = find_open(h, "li", STOP_LIST); if (k >= 0) pop_to(h, k); }
    if (!strcmp(tag, "dt") || !strcmp(tag, "dd")) { int k = find_open(h, "dt", STOP_LIST); if (k < 0) k = find_open(h, "dd", STOP_LIST); if (k >= 0) pop_to(h, k); }
    if (!strcmp(tag, "td") || !strcmp(tag, "th")) {
        int k = find_open(h, "td", STOP_TABLE); if (k < 0) k = find_open(h, "th", STOP_TABLE);
        if (k >= 0) pop_to(h, k);
    }
    if (!strcmp(tag, "tr")) {
        int k = find_open(h, "tr", STOP_TABLE);
        if (k >= 0) pop_to(h, k);
    }
    if (!strcmp(tag, "a")) { int k = find_open(h, "a", STOP_CELL); if (k >= 0) pop_to(h, k); }
    /* stray td inside a table without tr: open a tr */
    if ((!strcmp(tag, "td") || !strcmp(tag, "th")) && h->nfr > 0 && h->fr[h->nfr - 1].kind == 'T' && h->nopen < (int)(sizeof h->open / sizeof h->open[0])) {
        Attr none[1];
        open_tag(h, "tr", none, 0, 0);
    }

    IStyle saved = h->cur;
    BStyle bs;
    memset(&bs, 0, sizeof bs);
    /* a link is underlined unless it says otherwise itself: a cell's text-decoration:none doesn't reach it (CSS) */
    if (!strcmp(tag, "a")) h->cur.nounder = 0;
    /* every list starts with its own kind of marker (the browser's sheet: ol decimal, ul disc), then what it says */
    if (!strcmp(tag, "ol") || !strcmp(tag, "ul") || !strcmp(tag, "menu")) h->cur.lst = 0;
    legacy_attrs(a, na, &h->cur, &bs, tag);
    /* the cascade: presentational attributes, the sheets' rules by specificity, style="", then the sheets' !important */
    char cls[CSS_CLS_CAP], eid[CSS_NAME_CAP];
    css_ident(a, na, cls, sizeof cls, eid, sizeof eid);
    int cm[CSS_MAX_MATCH], ncm = h->ncss ? css_collect(h, tag, cls, eid, cm) : 0;
    for (int k = 0; k < ncm; k++) { const char *d = h->cdecl[h->css[cm[k]].decl].norm; if (d) apply_css(d, strlen(d), &h->cur, &bs); }
    const char *style = attr(a, na, "style");
    if (style) apply_css(style, strlen(style), &h->cur, &bs);
    for (int k = 0; k < ncm; k++) { const char *d = h->cdecl[h->css[cm[k]].decl].imp; if (d) apply_css(d, strlen(d), &h->cur, &bs); }
    border_norm(&bs);

    if (bs.hidden || kind == K_DROP) {
        h->cur = saved;
        /* skipped up to its close: the main loop does it with skip */
        if (!is_void && !selfclose) {
            if (h->nopen < (int)(sizeof h->open / sizeof h->open[0])) {
                Open *o = &h->open[h->nopen++];
                snprintf(o->tag, sizeof o->tag, "%s", tag);
                o->is = saved;
                o->frame = -1;          /* marker: skip */
            }
        }
        return;
    }

    /* per-tag styles */
    if (((!strcmp(tag, "b") || !strcmp(tag, "strong") || !strcmp(tag, "th")) && !bs.set_fw)) h->cur.b = 1;
    else if (!strcmp(tag, "i") || !strcmp(tag, "em") || !strcmp(tag, "cite") || !strcmp(tag, "var") || !strcmp(tag, "dfn")) h->cur.i = 1;
    else if (!strcmp(tag, "u") || !strcmp(tag, "ins")) h->cur.u = 1;
    else if (!strcmp(tag, "s") || !strcmp(tag, "strike") || !strcmp(tag, "del")) h->cur.st = 1;
    else if (!strcmp(tag, "code") || !strcmp(tag, "tt") || !strcmp(tag, "kbd") || !strcmp(tag, "samp")) h->cur.mono = 1;
    else if (!strcmp(tag, "pre") || !strcmp(tag, "listing")) { h->cur.mono = 1; h->cur.pre = 1; }
    else if (!strcmp(tag, "small") || !strcmp(tag, "sub") || !strcmp(tag, "sup")) h->cur.fs = (saved.fs > 0 ? saved.fs : 14) * 0.85;
    else if (!strcmp(tag, "big")) h->cur.fs = (saved.fs > 0 ? saved.fs : 14) * 1.2;
    else if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && !tag[2]) {
        static const int hs[] = { 24, 20, 17, 15, 14, 13 };
        if (!bs.set_fw) h->cur.b = 1;
        if (!bs.set_fs) h->cur.fs = hs[tag[1] - '1'];
        if (!bs.has_mt) bs.mt = 10;
        if (!bs.has_mb) bs.mb = 6;
    } else if (!strcmp(tag, "p")) { if (!bs.has_mt) bs.mt = 6; if (!bs.has_mb) bs.mb = 6; }
    else if (!strcmp(tag, "blockquote")) { if (!bs.has_bl && !bs.no_bl) { bs.bl = 3; bs.blc = 0x88888888; bs.has_bl = 1; } if (!bs.has_pad) { bs.pad[3] = 10; bs.has_pad = 1; } bs.mt = bs.mt > 0 ? bs.mt : 4; bs.mb = bs.mb > 0 ? bs.mb : 4; }
    else if (!strcmp(tag, "center")) { bs.align = 'c'; bs.calign = 'c'; }
    else if (!strcmp(tag, "ul") || !strcmp(tag, "ol") || !strcmp(tag, "menu") || !strcmp(tag, "dd")) { if (!bs.has_pad) { bs.pad[3] = 22; bs.has_pad = 1; } }

    if (!strcmp(tag, "body") || !strcmp(tag, "html")) {
        if (bs.has_bg && !h->has_root_bg) { h->root_bg = bs.bg; h->has_root_bg = 1; }
        bs.has_bg = 0;
    }

    if (!strcmp(tag, "br")) {
        flush_run(h);
        if (h->st.nodes++ < HTML_MAX_NODES) { frame_sep(h); jb_raw(&h->out, "{\"t\":\"br\"}"); }
        h->space = 0;
        h->line_start = 1;
        h->cur = saved;
        return;
    }
    if (!strcmp(tag, "hr")) {
        block_break(h);
        if (h->st.nodes++ < HTML_MAX_NODES) {
            frame_sep(h);
            jb_raw(&h->out, "{\"t\":\"hr\"");
            /* <hr size color width align>, or drawn with CSS (border:0; border-top:1px solid #eee; height; background) */
            if (bs.has_w || bs.has_h || bs.has_bg || bs.has_bt || bs.has_bb || bs.has_border || bs.align || bs.self_center || bs.has_mt || bs.has_mb) bstyle_json(h, &bs, NULL);
            jb_raw(&h->out, "}");
        }
        h->cur = saved;
        return;
    }
    if (!strcmp(tag, "img") || !strcmp(tag, "image")) { do_img(h, a, na, &bs); h->cur = saved; return; }
    if (is_void) { h->cur = saved; return; }

    if (!strcmp(tag, "a")) {
        const char *href = attr(a, na, "href");
        h->cur.link = -1;
        if (href && href_ok(href) && h->nlinks < HTML_MAX_LINKS) {
            Link *l = &h->links[h->nlinks];
            memset(l, 0, sizeof *l);
            l->href = strdup(href);
            if (l->href) {
                /* canonical form: no blanks or control characters anywhere (as browsers do) */
                size_t o2 = 0;
                for (char *c = l->href; *c; c++) if ((unsigned char)*c > 0x20 && *c != 0x7f) l->href[o2++] = *c;
                l->href[o2] = 0;
                /* the real address: redirectors unwrapped and tracking parameters removed (urlclean.h); never fetched */
                if (strncasecmp(l->href, "mailto:", 7)) {
                    char *c = url_clean(l->href, &h->st.tparams, &h->st.redirects);
                    if (c && strcmp(c, l->href) && href_ok(c)) { l->orig = l->href; l->href = c; }
                    else free(c);
                }
                h->cur.link = h->nlinks;
                h->cur_link = h->nlinks;
                h->nlinks++;
            }
        }
    }

    if (h->nopen >= (int)(sizeof h->open / sizeof h->open[0])) { h->cur = saved; return; }
    Open *o = &h->open[h->nopen++];
    snprintf(o->tag, sizeof o->tag, "%s", tag);
    o->is = saved;
    o->frame = 0;
    { const char *st = !strcmp(tag, "ol") ? attr(a, na, "start") : NULL; o->list_n = st ? hnum(st, -9999, 99999, 1) - 1 : 0; }
    o->ordered = !strcmp(tag, "ol");
    snprintf(o->cls, sizeof o->cls, "%s", cls);
    snprintf(o->id, sizeof o->id, "%s", eid);
    if (kind == K_BLOCK && (!strcmp(tag, "table") || !strcmp(tag, "tr") || !strcmp(tag, "td") || !strcmp(tag, "th"))) bs.display = 0;
    /* a link or a span drawn as a box (display:inline-block or block with a padding, a background, a border or a
     * size): the buttons of newsletters ("<a style="display:inline-block;padding:14px 32px;background:#3483fa">").
     * It becomes a block frame ("ib" when it stays on the line) that keeps its link ("l"). */
    if (kind == K_INLINE && (bs.display == 'i' || bs.display == 'b') && (bs.has_pad || bs.has_bg || bs.has_border || bs.has_w || bs.has_h)) {
        char extra[32] = "";
        if (h->cur.link >= 0) snprintf(extra, sizeof extra, ",\"l\":%d", h->cur.link);
        o->frame = open_frame(h, "blk", &bs, extra[0] ? extra : NULL);
        return;
    }
    if (kind == K_BLOCK) {
        const char *t = "blk";
        char extra[96] = "";
        if (!strcmp(tag, "table")) {
            t = "tbl";
            const char *cp = attr(a, na, "cellpadding");
            if (cp && hnum(cp, 0, 30, 0) > 0) snprintf(extra, sizeof extra, ",\"cp\":%d", hnum(cp, 0, 30, 0));
        } else if (!strcmp(tag, "tr")) t = "tr";
        else if (!strcmp(tag, "td") || !strcmp(tag, "th")) {
            t = "td";
            const char *cs = attr(a, na, "colspan"), *rs = attr(a, na, "rowspan");
            int k = 0;
            if (cs && hnum(cs, 1, 50, 1) > 1) k = snprintf(extra, sizeof extra, ",\"cs\":%d", hnum(cs, 1, 50, 1));
            if (rs && hnum(rs, 1, 50, 1) > 1) snprintf(extra + k, sizeof extra - (size_t)k, ",\"rs\":%d", hnum(rs, 1, 50, 1));
        } else if (!strcmp(tag, "li")) {
            int lst = find_open(h, "ol", STOP_LIST);
            int ul = find_open(h, "ul", STOP_LIST);
            int in = lst > ul ? lst : ul;
            char kind = h->cur.lst;                 /* the list's (inherited) or the item's own */
            int ordered = in >= 0 && (kind ? kind != 'd' && kind != 'n' : lst > ul);
            if (kind == 'n') { /* list-style:none: a menu or a layout list, no marker */ }
            else if (ordered) {
                const char *val = attr(a, na, "value");
                if (val && *val) h->open[in].list_n = hnum(val, -9999, 99999, 1) - 1;
                h->open[in].list_n++;
                char mk[24];
                list_marker(kind ? kind : '1', h->open[in].list_n, mk, sizeof mk);
                snprintf(extra, sizeof extra, ",\"mk\":\"%s\"", mk);
            } else snprintf(extra, sizeof extra, ",\"mk\":\"•\"");
        }
        o->frame = open_frame(h, t, &bs, extra[0] ? extra : NULL);
    }
}

static void close_tag(H *h, const char *tag) {
    if (kind_of(tag) == K_IGNORE) return;
    const char *const *stop = (!strcmp(tag, "td") || !strcmp(tag, "th") || !strcmp(tag, "tr")) ? STOP_TABLE :
                              !strcmp(tag, "table") ? NULL : STOP_CELL;
    if (!strcmp(tag, "td") || !strcmp(tag, "th") || !strcmp(tag, "tr")) {
        int k = find_open(h, tag, stop);
        if (k >= 0) pop_to(h, k);
        return;
    }
    if (!strcmp(tag, "br")) { Attr none[1]; open_tag(h, "br", none, 0, 1); return; }    /* </br> = <br> */
    int k = find_open(h, tag, stop);
    if (k >= 0) pop_to(h, k);
}

/* ---- tokenizer ---- */

static int name_char(unsigned char c) { return isalnum(c) || c == '-' || c == '_' || c == ':'; }

/* the end of a raw element that starts at i (just after its open tag): returns where to go on (after </tag>) and
 * *content_end, where its text ends */
static size_t raw_end(const char *s, size_t len, size_t i, const char *tag, size_t tn, size_t *content_end) {
    size_t e = i;
    for (;;) {
        const char *lt = memchr(s + e, '<', len - e);
        if (!lt) { *content_end = len; return len; }
        e = (size_t)(lt - s);
        if (e + 2 + tn <= len && s[e + 1] == '/' && !strncasecmp(s + e + 2, tag, tn) && (e + 2 + tn == len || !name_char((unsigned char)s[e + 2 + tn]))) {
            *content_end = e;
            const char *gt = memchr(s + e, '>', len - e);
            return gt ? (size_t)(gt - s) + 1 : len;
        }
        e++;
    }
}

/* <style media="…">: only a sheet for every screen (css_media_ok's rule) */
static int style_media_ok(const char *media) {
    if (!media || !*media) return 1;
    return css_media_ok(media, media + strlen(media));
}
static int head_style_ok(const char *tagtext, size_t n) {
    char t[240];
    if (n >= sizeof t) return 0;
    for (size_t i = 0; i < n; i++) t[i] = (char)tolower((unsigned char)tagtext[i]);
    t[n] = 0;
    const char *m = strstr(t, "media");
    if (!m) return 1;
    return css_media_ok(m + 5, t + n);
}

char *html_sanitize(const char *s, size_t len, size_t *olen, HtmlStats *stats, HtmlData *data, int *ndata) {
    H *h = calloc(1, sizeof *h);
    if (!h) return NULL;
    if (len > HTML_MAX_INPUT) { len = HTML_MAX_INPUT; h->st.truncated = 1; }
    jb_init(&h->out);
    h->cur.link = -1;
    h->cur_link = -1;
    h->line_start = 1;
    h->data = data;
    jb_raw(&h->out, "{\"v\":1,\"blocks\":[");
    h->nfr = 1;
    h->fr[0].kids = 0;
    h->fr[0].kind = 'r';
    /* decoded attribute values live until the end (data: references them) */
    char **keep = NULL;
    size_t nkeep = 0, capkeep = 0;
    Attr at[MAX_ATTRS];
    size_t i = 0;
    while (i < len) {
        /* inside something being skipped? */
        int skipping = h->nopen && h->open[h->nopen - 1].frame == -1;
        if (s[i] != '<') {
            size_t a = i;
            while (i < len && s[i] != '<') i++;
            if (skipping) continue;
            /* text: entities → UTF-8 */
            Buf t = { 0 };
            for (size_t k = a; k < i;) {
                if (s[k] == '&') {
                    size_t used;
                    uint32_t cp = entity(s, i, k, &used);
                    if (cp && used) { char u[4]; bput(&t, u, (size_t)put_cp(u, cp)); k += used; continue; }
                    bput(&t, "&", 1);
                    k++;
                    continue;
                }
                size_t k0 = k;
                while (k < i && s[k] != '&') k++;
                bput(&t, s + k0, k - k0);
            }
            if (t.n) add_text(h, t.p, t.n);
            free(t.p);
            continue;
        }
        /* comments, doctype, CDATA, instructions */
        if (i + 3 < len && !memcmp(s + i, "<!--", 4)) {
            /* "<!-->" and "<!--->" are whole (empty) comments: Outlook's "<!--[if !mso]><!-->" ends with one */
            if (i + 4 < len && s[i + 4] == '>') { i += 5; continue; }
            if (i + 5 < len && s[i + 4] == '-' && s[i + 5] == '>') { i += 6; continue; }
            const char *e = NULL;
            for (size_t k = i + 4; k + 2 < len + 0 && k + 3 <= len; k++) if (s[k] == '-' && s[k + 1] == '-' && s[k + 2] == '>') { e = s + k; break; }
            i = e ? (size_t)(e - s) + 3 : len;
            continue;
        }
        if (i + 1 < len && (s[i + 1] == '!' || s[i + 1] == '?')) {
            const char *e = memchr(s + i, '>', len - i);
            i = e ? (size_t)(e - s) + 1 : len;
            continue;
        }
        int closing = i + 1 < len && s[i + 1] == '/';
        size_t k0tag = i;
        size_t k = i + 1 + (size_t)closing;
        if (k >= len || !isalpha((unsigned char)s[k])) {
            /* stray "<": it is text */
            if (!skipping) add_text(h, "<", 1);
            i++;
            continue;
        }
        char tag[16];
        size_t tn = 0;
        while (k < len && name_char((unsigned char)s[k])) { if (tn + 1 < sizeof tag) tag[tn++] = (char)tolower((unsigned char)s[k]); k++; }
        tag[tn] = 0;
        /* attributes */
        int na = 0, selfclose = 0;
        while (k < len && s[k] != '>') {
            while (k < len && (isspace((unsigned char)s[k]) || s[k] == '/')) { if (s[k] == '/' && k + 1 < len && s[k + 1] == '>') selfclose = 1; k++; }
            if (k >= len || s[k] == '>') break;
            size_t an = k;
            while (k < len && !isspace((unsigned char)s[k]) && s[k] != '=' && s[k] != '>' && s[k] != '/') k++;
            size_t anl = k - an;
            while (k < len && isspace((unsigned char)s[k])) k++;
            const char *v = NULL;
            size_t vn = 0;
            if (k < len && s[k] == '=') {
                k++;
                while (k < len && isspace((unsigned char)s[k])) k++;
                if (k < len && (s[k] == '"' || s[k] == '\'')) {
                    char q = s[k++];
                    v = s + k;
                    while (k < len && s[k] != q) k++;
                    vn = (size_t)(s + k - v);
                    if (k < len) k++;
                } else {
                    v = s + k;
                    while (k < len && !isspace((unsigned char)s[k]) && s[k] != '>') k++;
                    vn = (size_t)(s + k - v);
                }
            }
            if (!anl) { if (k < len && s[k] != '>') k++; continue; }
            if (na < MAX_ATTRS && anl < sizeof at[0].name && !closing && !skipping) {
                Attr *x = &at[na];
                for (size_t c = 0; c < anl; c++) x->name[c] = (char)tolower((unsigned char)s[an + c]);
                x->name[anl] = 0;
                /* no events (on*) or anything unused */
                if (!strncmp(x->name, "on", 2)) continue;
                x->v = v; x->vn = vn;
                x->dec = v ? decode_attr(v, vn) : calloc(1, 1);
                if (!x->dec) continue;
                if (nkeep == capkeep) { capkeep = capkeep ? capkeep * 2 : 64; char **nk = realloc(keep, capkeep * sizeof *nk); if (!nk) { free(x->dec); continue; } keep = nk; }
                keep[nkeep++] = x->dec;
                na++;
            }
        }
        i = k < len ? k + 1 : len;
        if (skipping) {
            /* only the close of what is being skipped matters (with same-name nesting) */
            Open *top = &h->open[h->nopen - 1];
            if (!strcmp(tag, top->tag)) {
                if (closing) { if (top->list_n > 0) top->list_n--; else { h->nopen--; h->cur = top->is; } }
                else if (!selfclose && !tag_is(tag, T_VOID)) top->list_n++;
            } else if (!closing && !strcmp(top->tag, "head") && !strcmp(tag, "body")) {
                h->nopen--;                         /* unclosed <head> */
                open_tag(h, tag, at, na, selfclose);
            } else if (!closing && !strcmp(top->tag, "head") && tag_is(tag, T_RAW)) {
                /* <head>'s raw elements: <title> and <script> skipped whole, <style> read as a sheet. Its attributes
                 * were not kept while skipping: a media="…" one is looked for in the tag's own text */
                size_t ce;
                size_t e = raw_end(s, len, i, tag, tn, &ce);
                if (!strcmp(tag, "style") && head_style_ok(s + k0tag, i - k0tag)) css_parse(h, s + i, ce - i);
                i = e;
            }
            continue;
        }
        if (closing) { close_tag(h, tag); continue; }
        if (tag_is(tag, T_RAW)) {
            /* skip up to </tag> without interpreting anything; a <style>'s text is read as a sheet (css_parse) */
            size_t ce;
            size_t e = raw_end(s, len, i, tag, tn, &ce);
            if (!strcmp(tag, "style") && style_media_ok(attr(at, na, "media"))) css_parse(h, s + i, ce - i);
            i = e;
            continue;
        }
        open_tag(h, tag, at, na, selfclose);
    }
    pop_to(h, 0);
    flush_run(h);
    while (h->nfr > 1) close_frame(h);
    jb_raw(&h->out, "]");
    if (h->has_root_bg) color_json(&h->out, "bg", h->root_bg);
    if (h->colors || h->has_root_bg) jb_raw(&h->out, ",\"colors\":1");
    jb_raw(&h->out, ",\"remote\":[");
    for (int r = 0; r < h->nremote; r++) { if (r) jb_raw(&h->out, ","); jb_str(&h->out, h->remote[r]); free(h->remote[r]); }
    jb_raw(&h->out, "],\"links\":[");
    for (int l = 0; l < h->nlinks; l++) {
        if (l) jb_raw(&h->out, ",");
        jb_raw(&h->out, "{\"h\":");
        jb_str(&h->out, h->links[l].href);
        if (h->links[l].orig) { jb_raw(&h->out, ",\"o\":"); jb_str(&h->out, h->links[l].orig); }
        if (h->links[l].warn) {
            jb_raw(&h->out, ",\"w\":");
            jb_str(&h->out, html_link_warning(h->links[l].text.p ? h->links[l].text.p : "", h->links[l].href));
            jb_raw(&h->out, ",\"txt\":");
            jb_str(&h->out, h->links[l].text.p ? h->links[l].text.p : "");
        }
        jb_raw(&h->out, "}");
        free(h->links[l].href);
        free(h->links[l].orig);
        free(h->links[l].text.p);
    }
    jb_printf(&h->out, "],\"stats\":{\"remote\":%d,\"trackers\":%d,\"warn\":%d,\"cid\":%d,\"data\":%d,\"nodes\":%d,\"truncated\":%d,\"tparams\":%d,\"redirects\":%d}}",
              h->st.remote, h->st.trackers, h->st.warn, h->st.cid, h->st.data, h->st.nodes, h->st.truncated, h->st.tparams, h->st.redirects);
    free(h->run.p);
    if (stats) *stats = h->st;
    /* data: points into the decoded copies: copy them before freeing */
    if (data && ndata) {
        for (int d = 0; d < h->ndata; d++) {
            char *cp = malloc(data[d].n + 1);
            if (cp) { memcpy(cp, data[d].p, data[d].n); cp[data[d].n] = 0; }
            data[d].p = cp;
            if (!cp) data[d].n = 0;
        }
        *ndata = h->ndata;
    }
    for (size_t k2 = 0; k2 < nkeep; k2++) free(keep[k2]);
    free(keep);
    for (int c2 = 0; c2 < h->ncdecl; c2++) { free(h->cdecl[c2].norm); free(h->cdecl[c2].imp); }
    free(h->cdecl);
    free(h->css);
    char *r = h->out.oom ? NULL : h->out.p;
    if (olen) *olen = r ? h->out.n : 0;
    if (!r) jb_free(&h->out);
    free(h);
    return r;
}

char *html_to_text(const char *s, size_t len, size_t *olen) {
    Buf b = { 0 };
    int space = 0;
    int skip = 0;
    char skiptag[16] = "";
    for (size_t i = 0; i < len;) {
        if (s[i] == '<') {
            size_t k = i + 1;
            int closing = k < len && s[k] == '/';
            if (closing) k++;
            char tag[16];
            size_t tn = 0;
            while (k < len && name_char((unsigned char)s[k])) { if (tn + 1 < sizeof tag) tag[tn++] = (char)tolower((unsigned char)s[k]); k++; }
            tag[tn] = 0;
            int comment = i + 3 < len && !memcmp(s + i, "<!--", 4);
            if (comment) {
                size_t e = i + 4;
                while (e + 2 < len && !(s[e] == '-' && s[e + 1] == '-' && s[e + 2] == '>')) e++;
                i = e + 3 < len ? e + 3 : len;
                continue;
            }
            const char *gt = memchr(s + k, '>', len - k);
            i = gt ? (size_t)(gt - s) + 1 : len;
            if (skip) { if (closing && !strcmp(tag, skiptag)) skip = 0; continue; }
            if (!closing && (tag_is(tag, T_RAW) || !strcmp(tag, "head"))) { skip = 1; snprintf(skiptag, sizeof skiptag, "%s", tag); continue; }
            if (!strcmp(tag, "br") || !strcmp(tag, "p") || !strcmp(tag, "div") || !strcmp(tag, "tr") || !strcmp(tag, "li") || (tag[0] == 'h' && isdigit((unsigned char)tag[1])) || !strcmp(tag, "table")) {
                if (b.n && b.p[b.n - 1] != '\n') bput(&b, "\n", 1);
                space = 0;
            } else if (!strcmp(tag, "td") || !strcmp(tag, "th")) space = 1;
            continue;
        }
        if (skip) { i++; continue; }
        uint32_t cp;
        if (s[i] == '&') {
            size_t used;
            cp = entity(s, len, i, &used);
            if (cp && used) i += used; else { cp = '&'; i++; }
        } else cp = next_cp(s, len, &i);
        if (invisible(cp)) continue;
        if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0xa0) { space = 1; continue; }
        if (cp < 0x20) continue;
        if (space && b.n && b.p[b.n - 1] != '\n') bput(&b, " ", 1);
        space = 0;
        char t[4];
        bput(&b, t, (size_t)put_cp(t, cp));
    }
    while (b.n && (b.p[b.n - 1] == '\n' || b.p[b.n - 1] == ' ')) b.p[--b.n] = 0;
    if (!b.p) b.p = calloc(1, 1);
    if (olen) *olen = b.p ? b.n : 0;
    return b.p;
}
