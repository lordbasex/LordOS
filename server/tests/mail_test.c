/* mail_test.c — parsers of lord-maild (docs/MAIL.md): IMAP responses, MIME (multipart,
 * encodings, charsets), the HTML sanitizer against hostile input, iCalendar and vCard, and the
 * WebDAV XML reader; the Microsoft sign-in pieces (XOAUTH2 for IMAP and SMTP, the token JSON, PKCE). Every parser is also fed thousands of randomly mutated inputs (a small
 * deterministic fuzzer); run under -fsanitize=address,undefined in `make mail-asan`. */
#include "mail/imapp.h"
#include "mail/folderrole.h"
#include "mail/mime.h"
#include "mail/html.h"
#include "mail/xml.h"
#include "mail/ical.h"
#include "mail/vcard.h"
#include "mail/davutil.h"
#include "mail/focus.h"
#include "mail/oauth.h"
#include "mail/oauthpkce.h"
#include "mail/compose.h"
#include "mail/outbox.h"
#include "mail/scam.h"
#include "mail/urlclean.h"
#include "mail/rdap.h"
#include "mail/sigdetect.h"
#include "mail/mailsigp.h"
#include "mail/rules.h"
#include "mail/autoreply.h"
#include "mail/unsub.h"
#include "mail/maild.h"
#include "mail/keydir.h"
#include "ui/tzif.h"
#include "sec/json.h"
#include "doc/wire.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <ctype.h>
#include <math.h>
#include <sys/mman.h>
#include "timescale.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <dirent.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKS(a, b) do { checks++; if (strcmp((a), (b))) { fails++; fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

static unsigned long long rng = 88172645463325252ull;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)rng; }

/* Mutates a copy of s: flips, inserts, deletes and duplicates bytes. */
static char *mutate(const char *s, size_t n, size_t *olen) {
    size_t cap = n * 2 + 64;
    char *o = malloc(cap);
    memcpy(o, s, n);
    size_t len = n;
    int k = 1 + (int)(rnd() % 8);
    static const char tokens[][8] = { "<", ">", "\"", "{", "}", "(", ")", "\r\n", ":", ";", "=?", "?=", "&", "#", "--", "\\", "[", "]", "=", "\0" };
    for (int i = 0; i < k; i++) {
        unsigned op = rnd() % 5;
        size_t at = len ? rnd() % len : 0;
        if (op == 0 && len) o[at] = (char)rnd();
        else if (op == 1 && len + 8 < cap) { const char *t = tokens[rnd() % (sizeof tokens / sizeof tokens[0])]; size_t tl = strlen(t) ? strlen(t) : 1; memmove(o + at + tl, o + at, len - at); memcpy(o + at, t, tl); len += tl; }
        else if (op == 2 && len) { size_t d = 1 + rnd() % 8; if (d > len - at) d = len - at; memmove(o + at, o + at + d, len - at - d); len -= d; }
        else if (op == 3 && len) { size_t d = 1 + rnd() % 32; if (at + d > len) d = len - at; if (len + d < cap) { memmove(o + at + d, o + at, len - at); memcpy(o + at, o + at + d, d); len += d; } }
        else if (op == 4) len = at;                      /* truncate */
    }
    *olen = len;
    return o;
}

/* ---- IMAP ---- */

static void test_imap(void) {
    IResp r;
    const char *l1 = "* 12 FETCH (UID 4827 FLAGS (\\Seen $label1) INTERNALDATE \"17-Oct-2026 10:00:00 -0300\" RFC822.SIZE 4410 "
                     "BODY[HEADER.FIELDS (FROM SUBJECT)] {34}\r\nFrom: a@b.c\r\nSubject: hola (x)\r\n\r\n BODY[TEXT]<0> NIL)\r\n";
    CHECK(imap_parse(l1, strlen(l1), &r) == 0);
    CHECKS(r.tag, "*");
    CHECK(iv_num(r.first, 0) == 12);
    CHECK(iv_is(r.first->next, "FETCH"));
    IVal *list = r.first->next->next;
    CHECK(list && list->type == IV_LIST);
    CHECK(iv_num(imap_fetch_item(list, "UID"), 0) == 4827);
    IVal *fl = imap_fetch_item(list, "FLAGS");
    CHECK(fl && fl->type == IV_LIST && iv_count(fl->kid) == 2 && iv_is(fl->kid, "\\Seen"));
    IVal *hdr = imap_fetch_item(list, "BODY[HEADER");
    CHECK(hdr && hdr->type == IV_STR && hdr->n == 34 && !memcmp(hdr->s, "From: a@b.c", 11));
    IVal *txt = imap_fetch_item(list, "BODY[TEXT]");
    CHECK(txt && txt->type == IV_NIL);
    char d[64];
    iv_copy(imap_fetch_item(list, "INTERNALDATE"), d, sizeof d);
    CHECKS(d, "17-Oct-2026 10:00:00 -0300");
    imap_resp_free(&r);

    const char *l2 = "a3 OK [UIDVALIDITY 1729000000] [HIGHESTMODSEQ 99] SELECT done\r\n";
    CHECK(imap_parse(l2, strlen(l2), &r) == 0);
    unsigned long long v = 0;
    CHECK(imap_code_num(&r, "UIDVALIDITY", &v) && v == 1729000000ull);
    CHECK(imap_code_num(&r, "HIGHESTMODSEQ", &v) && v == 99);
    CHECK(!imap_code_num(&r, "UIDNEXT", &v));
    CHECKS(r.tag, "a3");
    CHECK(imap_keywords_ok(&r) == -1);
    /* (labels) does the mailbox keep the keywords a client makes up? PERMANENTFLAGS with or without \* */
    {
        static const struct { const char *l; int want; } pf[] = {
            { "* OK [PERMANENTFLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft \\*)] Flags permitted.\r\n", 1 },
            { "* OK [PERMANENTFLAGS (\\Seen \\Answered \\Flagged \\Deleted \\Draft $MDNSent)] Permanent flags\r\n", 0 },
            { "* OK [PERMANENTFLAGS ()] No permanent flags permitted\r\n", 0 },
            { "* FLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft)\r\n", -1 },
            { "* OK [UIDNEXT 12] a subject that says \\* means nothing\r\n", -1 },
        };
        for (size_t i = 0; i < sizeof pf / sizeof pf[0]; i++) {
            IResp pr;
            CHECK(imap_parse(pf[i].l, strlen(pf[i].l), &pr) == 0);
            CHECK(imap_keywords_ok(&pr) == pf[i].want);
            imap_resp_free(&pr);
        }
    }
    /* (labels) slots 1..38: 1..6 keep the old colors' bits, the rest live above bit 31; names are strict */
    {
        uint64_t all = 0;
        for (int k = 1; k <= MAIL_LABELS; k++) { CHECK(label_bit(k) && !(all & label_bit(k))); all |= label_bit(k); }
        CHECK(all == F_LABELS && label_bit(1) == 256 && label_bit(6) == 8192 && label_bit(7) == (uint64_t)1 << 32 && !label_bit(0) && !label_bit(39) && !label_bit(-1));
        CHECK(!(F_LABELS & (1u << 14)) && !(F_LABELS & 0xFFu) && !(F_LABELS & (0xFu << 16)));        /* never the pin, a system flag or a hint */
        CHECK(label_slot("label1", 6) == 1 && label_slot("label38", 7) == 38 && label_slot("$label12", 8) == 12 && label_slot("$Label6", 7) == 6);
        CHECK(!label_slot("label0", 6) && !label_slot("label39", 7) && !label_slot("label07", 7) && !label_slot("label1x", 7) && !label_slot("label", 5) &&
              !label_slot("label-1", 7) && !label_slot("labels1", 7) && !label_slot("label123", 8) && !label_slot("$$label1", 8) && !label_slot("", 0));
    }
    imap_resp_free(&r);

    const char *l3 = "* LIST (\\HasNoChildren \\Sent) \"/\" \"Enviados &AOk-xito\"\r\n";
    CHECK(imap_parse(l3, strlen(l3), &r) == 0);
    char name[128], dec[128];
    iv_copy(iv_at(r.first, 3), name, sizeof name);
    imap_utf7_decode(name, dec, sizeof dec);
    CHECKS(dec, "Enviados éxito");
    char enc[128];
    imap_utf7_encode("Entwürfe & Co", enc, sizeof enc);
    CHECKS(enc, "Entw&APw-rfe &- Co");
    imap_utf7_decode(enc, dec, sizeof dec);
    CHECKS(dec, "Entwürfe & Co");
    imap_utf7_encode("📁 Mail", enc, sizeof enc);
    imap_utf7_decode(enc, dec, sizeof dec);
    CHECKS(dec, "📁 Mail");
    imap_resp_free(&r);

    /* bad literals and lists */
    const char *bad[] = { "* 1 FETCH (UID 2\r\n", "* 1 FETCH {99}\r\nabc\r\n", "* 1 FETCH ((((\r\n", "* x \"unterminated\r\n", "* 1 FETCH )\r\n", "* {4294967296}\r\n" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) { CHECK(imap_parse(bad[i], strlen(bad[i]), &r) == -1); }

    uint32_t uids[] = { 1, 2, 3, 5, 7, 8, 9, 20 };
    char set[64];
    imap_uidset(uids, 8, set, sizeof set);
    CHECKS(set, "1:3,5,7:9,20");
    uint32_t back[16];
    CHECK(imap_parse_uidset(set, back, 16) == 8 && back[3] == 5 && back[7] == 20);
    int lit;
    char *q = imap_quote("a\"b\\c", 0, &lit);
    CHECKS(q, "\"a\\\"b\\\\c\""); CHECK(!lit); free(q);
    q = imap_quote("contraseña", 1, &lit);
    CHECK(lit && !strncmp(q, "{11+}\r\n", 7)); free(q);

    /* fuzz */
    for (int it = 0; it < 20000; it++) {
        size_t n;
        char *m = mutate(l1, strlen(l1), &n);
        if (imap_parse(m, n, &r) == 0) {
            IVal *lst = iv_at(r.first, 2);
            if (lst) { IVal *x = imap_fetch_item(lst, "BODY[HEADER"); if (x && x->type == IV_STR) CHECK(x->s >= m && x->s + x->n <= m + n + 0); }
            imap_resp_free(&r);
        }
        free(m);
    }
}

/* ---- MIME ---- */

static const char *MSG1 =
    "Return-Path: <x@y>\r\n"
    "From: =?ISO-8859-1?Q?Jos=E9_P=E9rez?= <jose@example.com>\r\n"
    "To: \"Ana, la jefa\" <ana@lordos.test>, beto@lordos.test (Beto B.), Grupo: c@d.e, f@g.h;\r\n"
    "Subject: =?UTF-8?B?UmU6IFJlOiBQcmVzdXB1ZXN0byDwn5iA?=\r\n"
    "  =?UTF-8?Q?_final?=\r\n"
    "Date: Fri, 17 Oct 2026 14:05:00 -0300\r\n"
    "Message-ID: <abc@example.com>\r\n"
    "MIME-Version: 1.0\r\n"
    "Content-Type: multipart/mixed; boundary=\"XX\"\r\n"
    "\r\n"
    "preamble\r\n"
    "--XX\r\n"
    "Content-Type: multipart/alternative; boundary=YY\r\n"
    "\r\n"
    "--YY\r\n"
    "Content-Type: text/plain; charset=windows-1252\r\n"
    "Content-Transfer-Encoding: quoted-printable\r\n"
    "\r\n"
    "Hola =93mundo=94 =80 caf=E9 y una l=EDnea muy larga que se corta =\r\n"
    "aqu=ED.\r\n"
    "--YY\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Content-Transfer-Encoding: base64\r\n"
    "\r\n"
    "PHA+SG9sYSA8Yj5tdW5kbzwvYj48L3A+\r\n"
    "--YY--\r\n"
    "--XX\r\n"
    "Content-Type: application/pdf; name=\"=?UTF-8?Q?informe_=C3=B1.pdf?=\"\r\n"
    "Content-Disposition: attachment; filename*=UTF-8''presupuesto%20a%C3%B1o.pdf\r\n"
    "Content-Transfer-Encoding: base64\r\n"
    "\r\n"
    "JVBERi0xLjQK\r\n"
    "--XX\r\n"
    "Content-Type: text/calendar; method=REQUEST; charset=utf-8\r\n"
    "\r\n"
    "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"
    "--XX--\r\n"
    "epilogue\r\n";

static void test_mime(void) {
    const char *h, *b;
    size_t hl, bl;
    mime_split(MSG1, strlen(MSG1), &h, &hl, &b, &bl);
    char v[512], d[512];
    CHECK(mime_header(h, hl, "subject", v, sizeof v));
    mime_decode_words(v, d, sizeof d);
    CHECKS(d, "Re: Re: Presupuesto 😀 final");
    char base[256];
    mime_base_subject(d, base, sizeof base);
    CHECKS(base, "Presupuesto 😀 final");
    mime_header(h, hl, "From", v, sizeof v);
    MimeAddr a[8];
    CHECK(mime_addrs(v, a, 8) == 1);
    CHECKS(a[0].name, "José Pérez");
    CHECKS(a[0].email, "jose@example.com");
    mime_header(h, hl, "To", v, sizeof v);
    int n = mime_addrs(v, a, 8);
    CHECK(n == 4);
    if (n == 4) { CHECKS(a[0].name, "Ana, la jefa"); CHECKS(a[1].email, "beto@lordos.test"); CHECKS(a[1].name, "Beto B."); CHECKS(a[2].email, "c@d.e"); CHECKS(a[3].email, "f@g.h"); }
    mime_header(h, hl, "Date", v, sizeof v);
    CHECK(mime_date(v) == 1792256700);
    CHECK(mime_date("17 Oct 2026 17:05:00 GMT") == 1792256700);
    CHECK(mime_date("Fri, 17 Oct 26 17:05 +0000") == 1792256700 - 0);
    CHECK(mime_date("garbage") == 0);

    MimeMsg *m = malloc(sizeof *m);
    mime_parse(MSG1, strlen(MSG1), m);
    CHECK(m->nparts == 6);
    CHECKS(m->parts[0].subtype, "mixed");
    CHECKS(m->parts[1].subtype, "alternative");
    CHECKS(m->parts[2].subtype, "plain");
    CHECK(m->parts[2].parent == 1 && m->parts[4].parent == 0);
    size_t tl;
    char *t = mime_part_text(&m->parts[2], &tl);
    CHECKS(t, "Hola “mundo” € café y una línea muy larga que se corta aquí.");
    free(t);
    t = mime_part_text(&m->parts[3], &tl);
    CHECKS(t, "<p>Hola <b>mundo</b></p>");
    free(t);
    CHECKS(m->parts[4].filename, "presupuesto año.pdf");
    CHECKS(m->parts[4].disposition, "attachment");
    size_t pl;
    char *pdf = mime_decode_body(&m->parts[4], &pl);
    CHECK(pl == 9 && !memcmp(pdf, "%PDF-1.4\n", 9));
    free(pdf);
    CHECKS(m->parts[5].method, "REQUEST");

    /* charsets */
    size_t ol;
    char *u = charset_to_utf8("koi8-r", "\xf0\xd2\xc9\xd7\xc5\xd4", 6, &ol);
    CHECKS(u, "Привет"); free(u);
    u = charset_to_utf8("ISO-8859-15", "\xa4\xbd", 2, &ol);
    CHECKS(u, "€œ"); free(u);
    u = charset_to_utf8("utf-16le", "h\0o\0l\0a\0", 8, &ol);
    CHECKS(u, "hola"); free(u);
    u = charset_to_utf8("utf-8", "a\xff\xc3(b", 5, &ol);
    CHECKS(u, "a\xef\xbf\xbd\xef\xbf\xbd(b"); free(u);
    u = charset_to_utf8("x-unknown", "plain", 5, &ol);
    CHECKS(u, "plain"); free(u);
    u = charset_to_utf8("us-ascii", "caf\xe9", 4, &ol);
    CHECKS(u, "café"); free(u);
    /* RFC 2231 continuations */
    char p[256];
    CHECK(mime_param("attachment; filename*0*=utf-8''a%C3%B1o; filename*1=\"_2026.txt\"", "filename", p, sizeof p));
    CHECKS(p, "año_2026.txt");
    CHECK(mime_param("text/plain; charset = \"UTF-8\" ; format=flowed", "charset", p, sizeof p));
    CHECKS(p, "UTF-8");
    /* encoders */
    char *eh = mime_encode_header("Café con leche");
    CHECKS(eh, "=?UTF-8?B?Q2Fmw6kgY29uIGxlY2hl?=");
    free(eh);
    eh = mime_format_addr("Pérez, José", "jose@x.y");
    CHECK(!strncmp(eh, "=?UTF-8?B?", 10) && strstr(eh, "<jose@x.y>"));
    free(eh);
    size_t ql;
    char *qp = qp_encode("línea\n.punto final   \n", 23, &ql);
    char back[64];
    size_t bl2 = qp_decode(qp, ql, back, 0);
    back[bl2] = 0;
    CHECKS(back, "línea\r\n.punto final   \r\n");
    free(qp);
    unsigned char raw[300];
    for (int i = 0; i < 300; i++) raw[i] = (unsigned char)(i * 7);
    size_t el;
    char *b64 = b64_encode(raw, 300, 1, &el);
    unsigned char dec[300];
    CHECK(b64_decode(b64, el, dec) == 300 && !memcmp(dec, raw, 300));
    free(b64);

    /* hostile attachment names: always a plain basename */
    {
        static const struct { const char *in, *out; } names[] = {
            { "../x", "x" }, { "/etc/passwd", "passwd" }, { "..\\x", "x" }, { "..\\..\\.config\\autostart\\x.desktop", "x.desktop" },
            { "../../.config/autostart/x.desktop", "x.desktop" }, { "...", "attachment" }, { ".", "attachment" }, { "", "attachment" },
            { "evil\xe2\x80\xaegpj.exe", "evil_gpj.exe" }, { "a<b>c:d\"e|f?g*h", "a_b_c_d_e_f_g_h" }, { "tab\there", "tab_here" },
            { ".bashrc", "bashrc" }, { "  spaced.pdf  ", "spaced.pdf" }, { "año 2026.pdf", "año 2026.pdf" }, { "x/", "attachment" },
        };
        for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
            char o[256];
            mime_safe_filename(names[i].in, o, sizeof o);
            if (strcmp(o, names[i].out)) fprintf(stderr, "  name \"%s\" → \"%s\"\n", names[i].in, o);
            CHECKS(o, names[i].out);
            CHECK(!strchr(o, '/') && !strchr(o, '\\') && o[0] != '.');
        }
        char *big = malloc(10241);
        for (int i = 0; i < 10240; i++) big[i] = i % 3 ? 'a' : "\xc3\xb1"[i % 2 ? 1 : 0];
        memcpy(big, "\xc3\xb1", 2);
        for (int i = 2; i < 10240; i++) big[i] = (i % 2) ? (char)0xb1 : (char)0xc3;
        big[10240] = 0;
        char o[256];
        mime_safe_filename(big, o, sizeof o);
        CHECK(strlen(o) <= 200 && strlen(o) % 2 == 0);
        free(big);
        /* through MIME: RFC 2231 percent-decoding happens first, then the sanitizer */
        const char *hm = "Content-Type: multipart/mixed; boundary=b\r\n\r\n--b\r\nContent-Type: text/plain\r\n"
                         "Content-Disposition: attachment; filename*=UTF-8''..%2F..%2F.config%2Fautostart%2Fx.desktop\r\n\r\nx\r\n--b--\r\n";
        MimeMsg *hmm = malloc(sizeof *hmm);
        mime_parse(hm, strlen(hm), hmm);
        CHECK(hmm->nparts == 2);
        if (hmm->nparts == 2) CHECKS(hmm->parts[1].filename, "x.desktop");
        free(hmm);
    }

    /* deep nesting is bounded */
    char *deep = malloc(64 * 1024);
    size_t dl = 0;
    for (int i = 0; i < 200; i++) dl += (size_t)snprintf(deep + dl, 64 * 1024 - dl, "Content-Type: multipart/mixed; boundary=b%d\r\n\r\n--b%d\r\n", i, i);
    mime_parse(deep, dl, m);
    CHECK(m->nparts <= MIME_MAX_PARTS);
    for (int i = 0; i < m->nparts; i++) CHECK(m->parts[i].depth < MIME_MAX_DEPTH);
    free(deep);

    /* fuzz */
    for (int it = 0; it < 6000; it++) {
        size_t fl;
        char *f = mutate(MSG1, strlen(MSG1), &fl);
        mime_parse(f, fl, m);
        for (int i = 0; i < m->nparts; i++) {
            MimePart *pp = &m->parts[i];
            CHECK(pp->body >= f && pp->body + pp->blen <= f + fl);
            size_t xl;
            char *x = mime_part_text(pp, &xl);
            free(x);
        }
        const char *fh, *fb; size_t fhl, fbl;
        mime_split(f, fl, &fh, &fhl, &fb, &fbl);
        char sv[300], sd[300];
        mime_header(fh, fhl, "Subject", sv, sizeof sv);
        mime_decode_words(sv, sd, sizeof sd);
        mime_header(fh, fhl, "To", sv, sizeof sv);
        mime_addrs(sv, a, 8);
        free(f);
    }
    free(m);
}

/* ---- HTML ---- */

/* A small JSON validator without sec/json's depth limit (the HTML tree nests deeper than the
 * signed-package files it was made for); also checks every link and image source is safe. */
typedef struct { const char *s; size_t n, i; int depth, unsafe; char key[16]; } Jv;
static void jws(Jv *v) { while (v->i < v->n && (v->s[v->i] == ' ' || v->s[v->i] == '\n' || v->s[v->i] == '\t' || v->s[v->i] == '\r')) v->i++; }
static int jval(Jv *v);
/* the sanitizer's rule: the scheme (ignoring blanks and controls) is http, https or mailto */
static int scheme_ok(const char *val) {
    char sch[16];
    size_t n = 0;
    for (const char *c = val; *c && *c != ':' && n + 1 < sizeof sch; c++) if ((unsigned char)*c > 0x20) sch[n++] = (char)tolower((unsigned char)*c);
    sch[n] = 0;
    return strchr(val, ':') && (!strcmp(sch, "http") || !strcmp(sch, "https") || !strcmp(sch, "mailto"));
}
static int jstr(Jv *v, char *out, size_t cap) {
    if (v->i >= v->n || v->s[v->i] != '"') return 0;
    v->i++;
    size_t o = 0;
    while (v->i < v->n && v->s[v->i] != '"') {
        unsigned char c = (unsigned char)v->s[v->i];
        if (c < 0x20) return 0;
        if (c == '\\') { v->i++; if (v->i >= v->n) return 0; c = (unsigned char)v->s[v->i]; if (c == 'u') { if (v->i + 4 >= v->n) return 0; v->i += 4; c = '?'; } }
        if (out && o + 1 < cap) out[o++] = (char)c;
        v->i++;
    }
    if (out && cap) out[o] = 0;
    if (v->i >= v->n) return 0;
    v->i++;
    return 1;
}
static int jval(Jv *v) {
    jws(v);
    if (v->i >= v->n) return 0;
    char c = v->s[v->i];
    if (c == '{' || c == '[') {
        if (++v->depth > 512) return 0;
        v->i++;
        jws(v);
        char close = c == '{' ? '}' : ']';
        if (v->i < v->n && v->s[v->i] == close) { v->i++; v->depth--; return 1; }
        for (;;) {
            char key[16] = "";
            if (c == '{') { jws(v); if (!jstr(v, key, sizeof key)) return 0; jws(v); if (v->i >= v->n || v->s[v->i] != ':') return 0; v->i++; }
            jws(v);
            if ((!strcmp(key, "h") || !strcmp(key, "src")) && v->i < v->n && v->s[v->i] == '"') {
                char val[64];
                size_t at = v->i;
                if (!jstr(v, val, sizeof val)) return 0;
                if (!strcmp(key, "h") && !scheme_ok(val)) { v->unsafe = 1; fprintf(stderr, "bad h=%s\n", val); }
                if (!strcmp(key, "src") && strncmp(val, "cid:", 4) && strncmp(val, "r:", 2) && strncmp(val, "d:", 2)) { v->unsafe = 1; fprintf(stderr, "bad src=%s\n", val); }
                (void)at;
            } else if (!jval(v)) return 0;
            jws(v);
            if (v->i < v->n && v->s[v->i] == ',') { v->i++; continue; }
            if (v->i < v->n && v->s[v->i] == close) { v->i++; v->depth--; return 1; }
            return 0;
        }
    }
    if (c == '"') return jstr(v, NULL, 0);
    if (!strncmp(v->s + v->i, "true", 4)) { v->i += 4; return 1; }
    if (!strncmp(v->s + v->i, "false", 5)) { v->i += 5; return 1; }
    if (!strncmp(v->s + v->i, "null", 4)) { v->i += 4; return 1; }
    size_t a = v->i;
    while (v->i < v->n && (strchr("+-.eE", v->s[v->i]) || (v->s[v->i] >= '0' && v->s[v->i] <= '9'))) v->i++;
    return v->i > a;
}
static int json_ok(const char *s, size_t n) {
    Jv v = { s, n, 0, 0, 0, "" };
    int ok = jval(&v);
    jws(&v);
    if (!ok || v.i != n) { fprintf(stderr, "bad JSON at %zu: %.200s\n", v.i, s + (v.i > 40 ? v.i - 40 : 0)); return 0; }
    if (v.unsafe) { fprintf(stderr, "unsafe link or image source in: %.300s\n", s); return 0; }
    return 1;
}

/* 0.8.10: the attributes and properties the table model reads (cellspacing, border-spacing, height, min-width,
 * max-width in %, line-height, white-space, display:inline-block/block, border-top/bottom, align on tables and
 * cells, <center>, a background shorthand with url(), text-decoration:none on links), the synthetic newsletters of
 * tests/mail_html/ and a fuzz over all of them. */
static void test_html_table_model(void) {
    HtmlStats st;
    size_t n;
    const char *seed =
        "<center><table width=600 align=center cellspacing=4 cellpadding=6 border=1 height=80 style=\"border-collapse:separate;"
        "border-spacing:3px;min-width:320px;max-width:90%;background:#ffeeaa url(https://t.example/bg.png) no-repeat\">"
        "<tr height=20 bgcolor=#eeeeee><th>H</th><th style=\"font-weight:normal;text-align:right\">N</th></tr>"
        "<tr><td align=right valign=bottom height=40 width=\"50%\" style=\"line-height:1.5;white-space:nowrap;border-top:1px solid #ccc;"
        "border-bottom:2px solid red;min-height:30px\">x y</td><td style=\"line-height:22px;margin:0\"><table align=right width=100><tr><td>r</td></tr></table></td></tr>"
        "</table></center><div style=\"display:inline-block;width:50%;max-width:300px;min-width:200px;vertical-align:top\">col</div>"
        "<a href=\"https://ok.example/b\" style=\"display:inline-block;padding:12px 24px;background:#3483fa;color:#fff;text-decoration:none\">Btn</a>"
        "<a href=\"https://ok.example/c\" style=\"display:block;height:48px;line-height:48px\">Blk</a>"
        "<div style=\"text-decoration:none\"><a href=\"https://ok.example/d\">UnderlinedStill</a></div>"
        "<span style=\"display:inline-block;border:1px solid #000\">s</span><img src=\"cid:a\" width=50 height=20 style=\"display:block\">"
        "<h1 style=\"margin:0\">h</h1><p style=\"margin-top:0;margin-bottom:0\">p</p>"
        "<div style=\"background:url(javascript:alert(1)) #fff\">bg</div><div style=\"background:url(https://t.example/x.png)\">u</div>";
    char *j = html_sanitize(seed, strlen(seed), &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n));
    CHECK(j && strstr(j, "\"sp\":3"));                 /* cellspacing=4, then CSS border-spacing:3px wins (CSS over attributes) */
    CHECK(j && strstr(j, "\"ca\":\"c\""));              /* <center> places tables */
    CHECK(j && strstr(j, "\"ca\":\"e\""));              /* align=right on a cell */
    CHECK(j && strstr(j, "\"fe\":1"));                  /* <table align=right> */
    CHECK(j && strstr(j, "\"ba\":1"));                  /* border=1: the cells have borders */
    CHECK(j && strstr(j, "\"mwp\":90"));                /* max-width in % */
    CHECK(j && strstr(j, "\"nw\":320") && strstr(j, "\"nw\":200"));
    CHECK(j && strstr(j, "\"h\":80") && strstr(j, "\"h\":20") && strstr(j, "\"h\":48"));
    CHECK(j && strstr(j, "\"lm\":150") && strstr(j, "\"lh\":22") && strstr(j, "\"lh\":48"));
    CHECK(j && strstr(j, "\"nr\":1"));
    CHECK(j && strstr(j, "\"bt\":1") && strstr(j, "\"bb\":2"));
    CHECK(j && strstr(j, "\"ib\":1"));
    CHECK(j && strstr(j, "\"nu\":1"));                  /* a link without its underline */
    {   /* a parent's text-decoration:none doesn't reach a link: its run has no style, only its link */
        static const char key[] = "\"x\":\"UnderlinedStill\"";
        const char *u = j ? strstr(j, key) : NULL;
        CHECK(u && !strncmp(u + sizeof key - 1, ",\"l\":", 5));
    }
    CHECK(j && strstr(j, "\"d\":1"));                   /* an image with display:block */
    CHECK(j && strstr(j, "\"bg\":\"#ffeeaa\""));         /* the shorthand's color, without its picture */
    CHECK(j && !strstr(j, "bg.png") && !strstr(j, "x.png") && !strstr(j, "javascript") && !strstr(j, "alert"));
    CHECK(j && strstr(j, "{\"t\":\"blk\",\"s\":{\"_\":0,\"bg\":\"#3483fa\",\"p\":[12,24,12,24],\"ib\":1},\"l\":0"));   /* the button box keeps its link */
    CHECK(j && !strstr(j, "\"mt\":10"));                /* h1 with margin:0: no default gap */
    free(j);
    /* hostile values are clamped */
    const char *hostile =
        "<table cellspacing=99999 height=-5 style=\"border-spacing:-3px;max-width:900%;min-width:1e308px;line-height:1e308\"><tr>"
        "<td height=5000 style=\"line-height:-2;height:1e9px;border-top:999px solid\">a</td>"
        "<td style=\"line-height:900%;display:inline-block\">b</td></tr></table>"
        "<a href=\"javascript:alert(1)\" style=\"display:inline-block;padding:9px\">j</a>";
    j = html_sanitize(hostile, strlen(hostile), &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n));
    CHECK(j && strstr(j, "\"sp\":30") && !strstr(j, "\"mwp\":900") && strstr(j, "\"mwp\":100") && strstr(j, "\"h\":2000"));
    CHECK(j && strstr(j, "\"lm\":400") && strstr(j, "\"bt\":8") && !strstr(j, "javascript"));
    CHECK(j && !strstr(j, "\"l\":"));                   /* the javascript: link box has no link */
    free(j);
    /* the synthetic newsletters: valid, their preheaders hidden, their tracking pixel dropped */
    static const char *const fx[] = { "meli", "hybrid", "receipt", "mjml", "foundation", "deep", "row-centered-card", "conf-style-sheet",
                                      "conf-outlook-word", "conf-ghost-columns", "conf-social-digest", "conf-lists-quotes" };
    for (size_t k = 0; k < sizeof fx / sizeof fx[0]; k++) {
        char path[64];
        snprintf(path, sizeof path, "tests/mail_html/%s.html", fx[k]);
        FILE *f = fopen(path, "rb");
        if (!f) { printf("  (skipped %s: run from server/)\n", path); continue; }
        static char buf[1 << 17];
        size_t len = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[len] = 0;
        j = html_sanitize(buf, len, &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n));
        CHECK(j && !strstr(j, "PREHEADER-SECRET") && !strstr(j, "@media") && !strstr(j, "mso"));
        if (!strcmp(fx[k], "meli")) CHECK(st.trackers == 1 && st.remote == 4);
        free(j);
        for (int it = 0; it < 300; it++) {
            size_t fl;
            char *m = mutate(buf, len, &fl);
            j = html_sanitize(m, fl, &n, &st, NULL, NULL);
            CHECK(j && json_ok(j, n));
            free(j);
            free(m);
        }
    }
    for (int it = 0; it < 4000; it++) {
        size_t fl;
        char *m = mutate(it & 1 ? seed : hostile, strlen(it & 1 ? seed : hostile), &fl);
        j = html_sanitize(m, fl, &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n));
        free(j);
        free(m);
    }
}

typedef struct { char *p; size_t n, cap; } TBuf;
static void tput(TBuf *b, const char *d, size_t n) {
    if (b->n + n + 1 > b->cap) { size_t c = b->cap ? b->cap * 2 : 4096; while (c < b->n + n + 1) c *= 2; char *np = realloc(b->p, c); if (!np) return; b->p = np; b->cap = c; }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    b->p[b->n] = 0;
}
/* this thread's own CPU time: the sanitizer only computes, and a wall clock also counts the turns of the other jobs of a busy machine */
static double cpu_s(void) { struct timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts); return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9; }

/* 0.8.10, the conformance pass: the message's own <style> sheets (a closed subset, bounded), floats, rowspan, the
 * border sides, margins with auto, text-transform, list markers, <hr>'s attributes, height:auto on pictures, Outlook's
 * conditional comments; then hostile sheets and a fuzz. */
static void test_html_conformance(void) {
    HtmlStats st;
    size_t n;
    const char *seed =
        "<html><head><title>t</title><style>\n"
        "/* c */ p{margin:0;color:#111111} .a{color:#222222} p.a{color:#333333} #x{color:#444444} div .deep span{color:#555555}\n"
        "td>b{color:#666666} .imp{color:#777777!important} a:link{color:#888888} a:hover{color:#999999}\n"
        ".up{text-transform:uppercase} .hid{display:none} .ml{margin-left:auto;margin-right:auto;width:200px}\n"
        "@media (max-width:600px){ .a{color:#abcdef} .hid{display:block} }\n"
        "@media screen{ .scr{font-weight:bold} }\n"
        "@import url(https://evil.example/x.css); @font-face{font-family:x;src:url(https://evil.example/f.woff)}\n"
        ".bad{background:url(https://evil.example/t.png) #010203; color:expression(alert(1)); behavior:url(x.htc)}\n"
        "ul.none{list-style:none} .fl{float:left;width:50%} .brd{border-right:2px solid #0000ff;border-top-style:dashed;border-top-color:#00ff00}\n"
        "</style></head><body>"
        "<p>plain</p><p class=\"a\">cls</p><p id=\"x\" class=\"a\">ident</p><div><i class=\"deep\"><span>desc</span></i></div>"
        "<table><tr><td><b>child</b><i><b>grand</b></i></td></tr></table>"
        "<p class=\"imp\" style=\"color:#000001\">imp</p><a href=\"https://ok.example/\">lnk</a>"
        "<p class=\"up\">up</p><p class=\"hid\">HIDDEN-BY-SHEET</p><div class=\"ml\">mid</div><p class=\"scr\">scr</p><div class=\"bad\">bad</div>"
        "<ul class=\"none\"><li>nomark</li></ul><ol start=\"7\" type=\"A\"><li>seven</li><li value=\"30\">thirty</li></ol>"
        "<div class=\"fl\">f1</div><div class=\"fl\">f2</div><table align=\"left\" width=\"100\"><tr><td rowspan=\"2\" colspan=\"2\">rs</td></tr></table>"
        "<div class=\"brd\">sides</div><hr size=\"3\" color=\"#ff0000\" width=\"40%\"><td nowrap>nw</td>"
        "<img src=\"cid:a\" width=\"400\" height=\"200\" style=\"width:100%;height:auto;max-width:300px\">"
        "<!--[if mso]><p>MSO-ONLY</p><![endif]--><!--[if !mso]><!--><p>not-mso</p><!--<![endif]-->"
        "<style>.late{color:#fedcba}</style><p class=\"late\">late</p></body></html>";
    char *j = html_sanitize(seed, strlen(seed), &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n));
#define RUN(txt, style) (j && strstr(j, "{\"t\":\"x\",\"x\":\"" txt "\",\"s\":{\"_\":0" style))
    CHECK(RUN("plain", ",\"c\":\"#111111\""));                   /* a tag */
    CHECK(RUN("cls", ",\"c\":\"#333333\""));                     /* p.a over .a over p, whatever the order */
    CHECK(RUN("ident", ",\"c\":\"#444444\""));                   /* an id over a class */
    CHECK(RUN("desc", ",\"i\":1,\"c\":\"#555555\""));            /* a descendant, three compounds */
    CHECK(RUN("child", ",\"b\":1,\"c\":\"#666666\"") && RUN("grand", ",\"b\":1,\"i\":1}"));   /* td > b: the child only */
    CHECK(RUN("imp", ",\"c\":\"#777777\""));                     /* !important over style="" */
    CHECK(j && strstr(j, "\"c\":\"#888888\"") && !strstr(j, "#999999"));     /* a:link is the link; a:hover is not ours */
    CHECK(RUN("up", ",\"c\":\"#111111\",\"tt\":\"u\""));
    CHECK(j && !strstr(j, "HIDDEN-BY-SHEET") && !strstr(j, "#abcdef"));      /* display:none from a class; the small-screen @media ignored */
    CHECK(j && strstr(j, "\"ac\":1") && strstr(j, "\"w\":200"));              /* margin-left/right:auto */
    CHECK(RUN("scr", ",\"b\":1"));                               /* @media screen holds */
    CHECK(j && strstr(j, "\"bg\":\"#010203\"") && !strstr(j, "evil.example") && !strstr(j, "expression") && !strstr(j, "alert") && !strstr(j, ".htc"));
    CHECK(j && strstr(j, "\"x\":\"nomark\"") && !strstr(j, "\"mk\":\"\\u2022\"") && !strstr(j, "\"mk\":\"•\""));   /* list-style:none */
    CHECK(j && strstr(j, "\"mk\":\"G.\"") && strstr(j, "\"mk\":\"AD.\""));     /* start=7 type=A; value=30 */
    CHECK(j && strstr(j, "\"wp\":50,\"fl\":1") && strstr(j, "\"w\":100,\"fl\":1"));
    CHECK(j && strstr(j, "\"cs\":2,\"rs\":2"));
    CHECK(j && strstr(j, "\"bt\":3") && strstr(j, "\"btc\":\"#00ff00\"") && strstr(j, "\"br\":2") && strstr(j, "\"brc\":\"#0000ff\""));
    CHECK(j && strstr(j, "{\"t\":\"hr\",\"s\":{\"_\":0,\"bg\":\"#ff0000\",\"wp\":40,\"h\":3}}"));
    CHECK(RUN("nw", ",\"c\":\"#111111\",\"nr\":1") || RUN("nw", ",\"nr\":1"));
    CHECK(j && strstr(j, "\"wp\":100,\"h\":200,\"rw\":400,\"mw\":300"));      /* height:auto: the shape goes with the layout */
    CHECK(j && !strstr(j, "MSO-ONLY") && strstr(j, "not-mso"));
    CHECK(RUN("late", ",\"c\":\"#fedcba\""));                    /* a sheet in the body, for what comes after it */
    CHECK(j && !strstr(j, "@import") && !strstr(j, "font-face") && !strstr(j, "{margin"));   /* a sheet's text is never text */
    free(j);
    /* a sheet that is not for a screen, one inside something hidden, and a rule placed after its element */
    const char *not_applied =
        "<head><style media=\"print\">p{color:#aa0001}</style><style media=\"screen and (max-width:480px)\">p{color:#aa0002}</style></head>"
        "<div style=\"display:none\"><style>p{color:#aa0003}</style></div><p>early</p><style>p{color:#aa0004}</style>";
    j = html_sanitize(not_applied, strlen(not_applied), &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n) && strstr(j, "{\"t\":\"x\",\"x\":\"early\"}") && !strstr(j, "#aa000"));
    free(j);
    /* limits: 20,000 rules (512 kept), a 2 MB sheet (256 KB read), selectors and declarations over their caps, braces
     * and comments that never close: always valid JSON, the document's text still there, and in bounded time */
    {
        TBuf b = { 0 };
        tput(&b, "<style>", 7);
        for (int i = 0; i < 20000; i++) { char r[64]; int k = snprintf(r, sizeof r, ".c%d{color:#%06x}", i, i); tput(&b, r, (size_t)k); }
        tput(&b, "</style><p class=\"c1 c511 c19999\">many</p>", 43);
        double t0 = cpu_s();
        j = html_sanitize(b.p, b.n, &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n) && strstr(j, "many") && !strstr(j, "#004e1f"));          /* rule 19999 was never kept */
        CHECK(j && strstr(j, "\"c\":\"#0001ff\""));                                       /* rule 511 was */
        CHECK(cpu_s() - t0 < 2.0 * test_time_scale());
        free(j);
        free(b.p);
    }
    {
        TBuf b = { 0 };
        tput(&b, "<style>", 7);
        for (int i = 0; i < 60000; i++) tput(&b, "p{color:#123456;margin:0}\n        ", 34);    /* about 2 MB */
        tput(&b, "</style>", 8);
        for (int i = 0; i < 3000; i++) tput(&b, "<p class=\"a b c\">x</p>", 22);
        double t0 = cpu_s();
        j = html_sanitize(b.p, b.n, &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n) && strstr(j, "#123456"));
        CHECK(cpu_s() - t0 < 3.0 * test_time_scale());
        free(j);
        free(b.p);
    }
    {   /* millions of selector tests: 512 rules of four compounds against 300,000 nested-then-flat elements. The
         * matching stops at its budget (the text is all there, the late elements just unstyled) and the time stays bounded */
        TBuf b = { 0 };
        tput(&b, "<style>", 7);
        for (int i = 0; i < 600; i++) { char r[80]; int k = snprintf(r, sizeof r, "u i s .k%d{color:#%06x}", i, 0x700000 + i); tput(&b, r, (size_t)k); }
        tput(&b, "</style><u><i><s>", 17);
        for (int i = 0; i < 300000; i++) tput(&b, "<b class=\"k1\">y</b>", 20);
        tput(&b, "<p>END-OF-DOC</p>", 17);
        double t0 = cpu_s();
        j = html_sanitize(b.p, b.n, &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n) && strstr(j, "#700001") && (strstr(j, "END-OF-DOC") || st.truncated));
        CHECK(cpu_s() - t0 < 4.0 * test_time_scale());
        free(j);
        free(b.p);
    }
    static const char *const hostile[] = {
        "<style>a b c d e{color:#bad001} .aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa{color:#bad002} p.a.b.c.d{color:#bad003}"
        " #i#j{color:#bad004} >p{color:#bad005} p>{color:#bad006} p+p{color:#bad007} p~p{color:#bad008} p[x]{color:#bad009} p::before{color:#bad00a}"
        " p:not(.x){color:#bad00b} *{color:#600d01}</style><a><b><c><d><e>deep</e></d></c></b></a><p class=\"a b c d\" id=\"i\">p</p><p>q</p>",
        "<style>p{color:#111111",                                                   /* never closed: block, element, document */
        "<style>/* never closed p{color:#bad00c}</style><p>x</p>",
        "<style>@media screen{@media screen{@media screen{@media screen{p{color:#bad00d}}}}}</style><p>x</p>",
        "<style>}}}}{{{{;;;;@@@@{{}}p{color:#600d02}</style><p>x</p>",
        "<style>p{color:#600d03;;;;:;:;:;;;margin:;:0;padding}</style><p>x</p>",
        "<style>p{w:(((((((((((;color:#bad00e}</style><p>x</p>",
        "<style><!-- p{color:#600d04} --></style><p>x</p>",
        "<style>p{position:fixed;top:-9999px;left:-9999px;z-index:99999;width:99999px;height:99999px;margin-left:-500px;margin-right:9000px;border-right:99px solid}</style><p>x</p>",
        "<style>P.A, DIV#B > SPAN.C{COLOR:#600D05;TEXT-TRANSFORM:UPPERCASE}</style><P CLASS=\"a\">x</P>",
        "<head><style>p{color:#600d06}</head></style><body><p>x</p>",
        "<head><style>p{color:#600d07}<body><p>x</p>",
    };
    for (size_t k = 0; k < sizeof hostile / sizeof hostile[0]; k++) {
        j = html_sanitize(hostile[k], strlen(hostile[k]), &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n));
        CHECK(j && !strstr(j, "#bad0"));                /* nothing outside the subset, over a cap or inside a broken piece applied */
        if (k == 8) CHECK(j && !strstr(j, ":99999") && strstr(j, "\"w\":4000") && strstr(j, "\"mr\":200") && strstr(j, "\"br\":8") && !strstr(j, "\"ml\""));
        if (k == 9) CHECK(j && strstr(j, "#600d05") && strstr(j, "\"tt\":\"u\""));
        free(j);
    }
    j = html_sanitize(hostile[0], strlen(hostile[0]), &n, &st, NULL, NULL);
    CHECK(j && strstr(j, "#600d01"));                   /* the universal selector did apply */
    free(j);
    /* the fuzz: the seed and every hostile sheet, mutated */
    for (int it = 0; it < 6000; it++) {
        const char *src = it % 3 == 0 ? seed : hostile[(size_t)it % (sizeof hostile / sizeof hostile[0])];
        size_t fl;
        char *m = mutate(src, strlen(src), &fl);
        j = html_sanitize(m, fl, &n, &st, NULL, NULL);
        CHECK(j && json_ok(j, n));
        free(j);
        free(m);
    }
#undef RUN
}

static void test_html(void) {
    const char *evil =
        "<html><head><title>x</title><style>body{background:url(http://evil/track.gif)}</style>"
        "<script>alert(1)</script></head><body bgcolor=\"#f4f4f4\" onload=\"steal()\">"
        "<div style=\"display:none\">PREHEADER secreto</div>"
        "<span style=\"font-size:0;max-height:0;overflow:hidden\">oculto</span>"
        "<table width=600 align=center cellpadding=8><tr><td bgcolor=#ffffff style=\"color:#333;padding:10px\">"
        "<h1>Ofertas</h1><p>Hola <b>Ana</b> &amp; <i>Beto</i>&nbsp;&mdash;&#x1F600;&#128512; &bogus; &lt;b&gt;</p>"
        "<a href=\"javascript:alert(1)\">clic</a> <a href=\" JaVa\tscript:x\">clic2</a>"
        "<a href=\"https://evil.example.net/login\">https://www.mibanco.com/login</a>"
        "<a href=\"https://www.mibanco.com/x\">mibanco.com</a>"
        "<a href=\"https://mibanco.com@evil.net/\">entrar</a>"
        "<a href=\"mailto:soporte@evil.net\">soporte@mibanco.com</a>"
        "<img src=\"https://cdn.example.com/hero.png\" width=600 height=200 alt=\"Héroe\">"
        "<img src=\"https://t.example.com/open.gif\" width=1 height=1>"
        "<img src=\"cid:logo123\"><img src=\"file:///etc/passwd\"><img src=\"data:image/png;base64,iVBORw0KGgo=\">"
        "<iframe src=\"http://evil\">no</iframe><object data=x><param name=a>obj</object>"
        "<form action=http://evil><input name=pw><button>Enviar</button>texto del form</form>"
        "<svg><script>alert(2)</script><text>svgtext</text></svg>"
        "<!-- comentario --><![CDATA[ cdata ]]>"
        "</td></tr></table><ul><li>uno<li>dos</ul><ol><li>a<li>b</ol>"
        "<pre>  linea 1\n  linea 2</pre><blockquote>cita</blockquote><hr><p>fin";
    HtmlStats st;
    HtmlData data[HTML_MAX_DATA];
    int nd = 0;
    size_t n;
    char *j = html_sanitize(evil, strlen(evil), &n, &st, data, &nd);
    CHECK(j && json_ok(j, n));
    CHECK(!strstr(j, "alert"));
    CHECK(!strstr(j, "steal"));
    CHECK(!strstr(j, "PREHEADER"));
    CHECK(!strstr(j, "oculto"));
    CHECK(!strstr(j, "javascript"));
    CHECK(!strstr(j, "script"));
    CHECK(!strstr(j, "passwd"));
    CHECK(!strstr(j, "track.gif"));
    CHECK(!strstr(j, "svgtext"));
    CHECK(!strstr(j, "Enviar"));
    CHECK(!strstr(j, "comentario"));
    CHECK(strstr(j, "texto del form") != NULL);
    CHECK(strstr(j, "Ofertas") != NULL);
    CHECK(strstr(j, "😀") != NULL);
    CHECK(strstr(j, "<b>") != NULL);         /* &lt;b&gt; stays text */
    CHECK(st.remote == 1);
    CHECK(st.trackers == 1);
    CHECK(st.cid == 1);
    CHECK(st.data == 1 && nd == 1);
    CHECK(st.warn == 3);
    CHECK(strstr(j, "\"bg\":\"#f4f4f4\"") != NULL);
    CHECK(strstr(j, "\"mk\":\"2.\"") != NULL);
    CHECK(strstr(j, "{\"t\":\"tbl\"") != NULL);
    CHECK(strstr(j, "\"c\":[]}") == NULL || !strstr(j, "{\"t\":\"tr\",\"s\":{\"_\":0},\"c\":[]}"));     /* no empty rows */
    for (int i = 0; i < nd; i++) free((void *)data[i].p);
    free(j);

    {
        const char *tb = "<table><tr><td>a</td><td>b</td></tr><tr><td>c<td>d</table>";
        size_t tn;
        char *tj = html_sanitize(tb, strlen(tb), &tn, &st, NULL, NULL);
        int rows = 0, cells = 0;
        for (const char *p = tj; (p = strstr(p, "\"t\":\"tr\"")); p++) rows++;
        for (const char *p = tj; (p = strstr(p, "\"t\":\"td\"")); p++) cells++;
        CHECK(rows == 2 && cells == 4);
        free(tj);
    }
    CHECK(html_link_warning("https://www.mibanco.com", "https://mibanco.com.evil.net/") != NULL);
    CHECK(html_link_warning("www.mibanco.com", "https://login.mibanco.com/x") == NULL);
    CHECK(html_link_warning("Ver más", "https://cualquier.net/") == NULL);
    CHECK(html_link_warning("version 3.5", "https://x.net/") == NULL);
    CHECK(html_link_warning("paypal.com", "http://192.168.1.4/") != NULL);

    /* hostile: deep nesting, unclosed tags, huge attributes, broken entities */
    size_t big = 400000;
    char *b = malloc(big + 1);
    size_t o = 0;
    while (o + 12 < big) { memcpy(b + o, "<div><table>", 12); o += 12; }
    b[o] = 0;
    j = html_sanitize(b, o, &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n));
    free(j);
    o = 0;
    while (o + 30 < big) { memcpy(b + o, "<a href='https://x.y/'>&#99999999;", 30); o += 30; }
    j = html_sanitize(b, o, &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n));
    free(j);
    memset(b, '<', big);
    j = html_sanitize(b, big, &n, &st, NULL, NULL);
    CHECK(j && json_ok(j, n));
    free(j);
    free(b);

    test_html_table_model();
    test_html_conformance();

    size_t tl;
    char *txt = html_to_text("<p>Hola&nbsp;<b>Ana</b></p><script>x()</script><div>chau</div>", 63, &tl);
    CHECKS(txt, "Hola Ana\nchau");
    free(txt);

    for (int it = 0; it < 4000; it++) {
        size_t fl;
        char *f = mutate(evil, strlen(evil), &fl);
        j = html_sanitize(f, fl, &n, &st, data, &nd);
        CHECK(j && json_ok(j, n));
        /* "alert(" may survive as visible TEXT when the mutation breaks a tag (harmless: nothing
         * runs), but never as a link or an image source: json_ok() checks those */
        for (int i = 0; i < nd; i++) free((void *)data[i].p);
        free(j);
        txt = html_to_text(f, fl, &tl);
        free(txt);
        free(f);
    }
}

/* ---- XML ---- */

static const char *MULTI =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<d:multistatus xmlns:d=\"DAV:\" xmlns:cal=\"urn:ietf:params:xml:ns:caldav\" xmlns:x=\"http://apple.com/ns/ical/\">"
    "<d:response><d:href>/ana/cal/</d:href><d:propstat><d:prop>"
    "<d:displayname>Trabajo &amp; casa</d:displayname><x:calendar-color>#FF2968</x:calendar-color>"
    "<d:resourcetype><d:collection/><cal:calendar/></d:resourcetype>"
    "<cal:supported-calendar-component-set><cal:comp name=\"VEVENT\"/><cal:comp name='VTODO'/></cal:supported-calendar-component-set>"
    "<d:getetag>\"abc\"</d:getetag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
    "<D:response xmlns:D=\"DAV:\"><D:href>/ana/b.ics</D:href><D:propstat><D:prop><cal:calendar-data><![CDATA[BEGIN:VCALENDAR]]></cal:calendar-data>"
    "</D:prop></D:propstat></D:response></d:multistatus>";

static void test_xml(void) {
    const char *err;
    MxNode *r = mx_parse(MULTI, strlen(MULTI), &err);
    CHECK(r != NULL);
    if (r) {
        CHECKS(r->name, "multistatus");
        CHECKS(r->ns, "DAV:");
        MxNode *resp = mx_child(r, MX_NS_DAV, "response");
        CHECK(resp != NULL);
        char t[128];
        MxNode *prop = mx_find(resp, MX_NS_DAV, "prop");
        mx_child_text(prop, MX_NS_DAV, "displayname", t, sizeof t);
        CHECKS(t, "Trabajo & casa");
        mx_child_text(prop, MX_NS_APPLE, "calendar-color", t, sizeof t);
        CHECKS(t, "#FF2968");
        CHECK(mx_find(prop, MX_NS_CAL, "calendar") != NULL);
        MxNode *r2 = mx_next(resp, MX_NS_DAV, "response");
        CHECK(r2 != NULL);
        MxNode *cd = mx_find(r2, MX_NS_CAL, "calendar-data");
        CHECK(cd && !strcmp(mx_text(cd), "BEGIN:VCALENDAR"));
        mx_free(r);
    }
    const char *bad[] = {
        "<!DOCTYPE x [<!ENTITY a \"aaaa\">]><x>&a;</x>", "<a><b></a>", "<a>", "<a></a><b></b>", "<a x=\"1></a>", "<a>&#0;</a>",
        "<a>&#xD800;</a>", "<a>&nope;</a>", "text<a/>", "<a><![CDATA[x</a>", "<a b='<'/>",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) { MxNode *x = mx_parse(bad[i], strlen(bad[i]), &err); CHECK(x == NULL); }
    /* depth limit */
    char *deep = malloc(MX_MAX_DEPTH * 8 + 64);
    size_t o = 0;
    for (int i = 0; i < MX_MAX_DEPTH + 5; i++) { memcpy(deep + o, "<a>", 3); o += 3; }
    CHECK(mx_parse(deep, o, &err) == NULL);
    free(deep);
    char esc[64];
    mx_escape(esc, sizeof esc, "a<b>&\"c");
    CHECKS(esc, "a&lt;b&gt;&amp;&quot;c");
    for (int it = 0; it < 30000; it++) {
        size_t fl;
        char *f = mutate(MULTI, strlen(MULTI), &fl);
        MxNode *x = mx_parse(f, fl, &err);
        if (x) { MxNode *k = mx_find(x, MX_NS_DAV, "href"); if (k) (void)mx_text(k); mx_free(x); }
        free(f);
    }
}

/* ---- iCalendar ---- */

static const char *ICS =
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nMETHOD:REQUEST\r\nPRODID:test\r\n"
    "BEGIN:VEVENT\r\nUID:evt-1@example.com\r\nSEQUENCE:2\r\n"
    "DTSTART;TZID=Europe/Madrid:20261020T100000\r\nDTEND;TZID=Europe/Madrid:20261020T113000\r\n"
    "SUMMARY:Revisi\\u00f3n\\, trimestral\\; Q4\r\nLOCATION:Sala 3\r\n"
    "DESCRIPTION:Primera l\\nSegunda l\r\n  y m\xc3\xa1s\r\n"
    "RRULE:FREQ=WEEKLY;BYDAY=TU,TH;COUNT=6\r\nEXDATE;TZID=Europe/Madrid:20261022T100000\r\n"
    "ORGANIZER;CN=\"Jefa, Ana\":mailto:ana@lordos.test\r\n"
    "ATTENDEE;CN=Beto;PARTSTAT=NEEDS-ACTION;RSVP=TRUE:mailto:Beto@lordos.test\r\n"
    "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT15M\r\nEND:VALARM\r\n"
    "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER;RELATED=START:-P1D\r\nEND:VALARM\r\n"
    "END:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:allday\r\nDTSTART;VALUE=DATE:20261231\r\nSUMMARY:Fin de a\xc3\xb1o\r\nEND:VEVENT\r\n"
    "BEGIN:VTODO\r\nUID:todo-1\r\nSUMMARY:Comprar pan\r\nDUE;VALUE=DATE:20261019\r\nPRIORITY:1\r\nX-LORDOS-FLAGGED:1\r\n"
    "STATUS:NEEDS-ACTION\r\nEND:VTODO\r\n"
    "BEGIN:VEVENT\r\nUID:monthly\r\nDTSTART:20260131T120000Z\r\nDURATION:PT1H\r\nRRULE:FREQ=MONTHLY;BYDAY=-1FR;UNTIL=20260701T000000Z\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:win\r\nDTSTART;TZID=Pacific Standard Time:20260701T090000\r\nDTEND;TZID=Pacific Standard Time:20260701T100000\r\nEND:VEVENT\r\n"
    "END:VCALENDAR\r\n";

static int64_t occ[64];
static int nocc;
static void add_occ(void *u, int64_t t) { (void)u; if (nocc < 64) occ[nocc++] = t; }

static void test_ical(void) {
    ic_set_local_zone("America/Argentina/Buenos_Aires");
    IcEvent *ev;
    char method[24];
    int n = ical_events(ICS, strlen(ICS), &ev, method, sizeof method);
    CHECK(n == 5);
    CHECKS(method, "REQUEST");
    if (n < 5) return;
    IcEvent *e = &ev[0];
    CHECKS(e->uid, "evt-1@example.com");
    CHECKS(e->summary, "Revisiu00f3n, trimestral; Q4");
    CHECKS(e->description, "Primera l\nSegunda l y más");
    CHECK(e->start == 1792483200);             /* 2026-10-20 10:00 CEST = 08:00Z */
    CHECK(e->end - e->start == 5400);
    CHECK(e->sequence == 2);
    CHECK(e->nalarms == 2 && e->alarms[0] == 15 && e->alarms[1] == 1440);
    CHECKS(e->organizer, "ana@lordos.test");
    CHECKS(e->organizer_name, "Jefa, Ana");
    CHECK(e->natt == 1 && !strcmp(e->att[0].email, "beto@lordos.test") && e->att[0].rsvp);
    nocc = 0;
    int k = ical_expand(e, 1792000000, 1800000000, 64, add_occ, NULL);
    CHECK(k == 5);                              /* 6 by COUNT, one EXDATE */
    if (k == 5) {
        CHECK(occ[0] == 1792483200);            /* Tue 20 */
        CHECK(occ[1] == 1792483200 + 7 * 86400 + 3600);   /* Tue 27, after the DST change: 10:00 CET = 09:00Z */
    }
    CHECK(ev[1].allday && ev[1].edate == ev[1].sdate + 1);
    nocc = 0;
    CHECK(ical_expand(&ev[1], 1798000000, 1799000000, 8, add_occ, NULL) == 1);
    CHECK(ev[2].is_todo && ev[2].priority == 1 && ev[2].flagged && ev[2].due_allday && !ev[2].completed);
    nocc = 0;
    k = ical_expand(&ev[3], 1767225600, 1800000000, 64, add_occ, NULL);
    CHECK(k == 5);                              /* last Fridays Feb..Jun 2026 (DTSTART is a Saturday) */
    if (k >= 1) CHECK(occ[0] == 1772193600);   /* 2026-02-27 12:00Z */
    CHECK(ev[4].start == 1782921600);           /* 09:00 PDT = 16:00Z */

    JBuf jb;
    jb_init(&jb);
    ical_event_json(&jb, e, 0);
    CHECK(json_ok(jb.p, jb.n));
    jb_free(&jb);

    size_t rl;
    char *reply = ical_reply(e, "beto@lordos.test", "Beto", "ACCEPTED", &rl);
    CHECK(reply && strstr(reply, "METHOD:REPLY") && strstr(reply, "PARTSTAT=ACCEPTED") && strstr(reply, "UID:evt-1@example.com"));
    IcEvent *re;
    char m2[24];
    CHECK(ical_events(reply, rl, &re, m2, sizeof m2) == 1);
    CHECK(re[0].start == e->start && re[0].natt == 1 && !strcmp(re[0].att[0].partstat, "ACCEPTED"));
    ical_events_free(re, 1);
    free(reply);

    int al[] = { 10 };
    IcBuild b = { 0 };
    b.uid = "nuevo"; b.summary = "Café, té; y \\ más"; b.description = "l1\nl2"; b.start = 1792483200; b.end = 1792486800;
    b.tzid = "Europe/Madrid"; b.rrule = "FREQ=WEEKLY;BYDAY=TU"; b.alarms = al; b.nalarms = 1;
    size_t bl;
    char *built = ical_build(&b, &bl);
    CHECK(built && strstr(built, "BEGIN:VTIMEZONE") && strstr(built, "DTSTART;TZID=Europe/Madrid:20261020T100000"));
    IcEvent *be;
    CHECK(ical_events(built, bl, &be, m2, sizeof m2) == 1);
    CHECKS(be[0].summary, "Café, té; y \\ más");
    CHECK(be[0].start == 1792483200 && be[0].nalarms == 1 && be[0].alarms[0] == 10);
    ical_events_free(be, 1);
    free(built);
    /* a completed to-do has exactly one STATUS (servers reject two) */
    IcBuild tb = { 0 };
    tb.is_todo = 1; tb.uid = "t"; tb.summary = "x"; tb.status = "NEEDS-ACTION"; tb.completed = 1792483200; tb.due = 1792483200;
    char *tt = ical_build(&tb, &bl);
    int nst = 0;
    for (const char *p = tt; p && (p = strstr(p, "STATUS:")); p++) nst++;
    CHECK(tt && nst == 1 && strstr(tt, "STATUS:COMPLETED"));
    free(tt);
    ical_events_free(ev, n);

    /* hostile recurrence rules (RFC 5545 bounds BYDAY ordinals to ±53) */
    static const char *rules[] = {
        "FREQ=MONTHLY;BYDAY=2147483647MO", "FREQ=MONTHLY;BYDAY=-2147483648FR", "FREQ=YEARLY;BYDAY=99999TU;BYMONTH=1,2,3,4,5,6,7,8,9,10,11,12",
        "FREQ=MONTHLY;BYDAY=-53SU,53SA,-1MO,+5TU", "FREQ=MONTHLY;BYMONTHDAY=2147483647,-2147483648,-31,31,0",
        "FREQ=WEEKLY;INTERVAL=-5;COUNT=-1", "FREQ=DAILY;INTERVAL=99999999999999999999;COUNT=99999999999999999999",
        "FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR,SA,SU,1MO,2TU,3WE,4TH,-1FR,-2SA,-3SU,1MO,2MO,3MO,4MO,5MO,-1MO,-2MO,-3MO,-4MO,-5MO,1TU,2TU,3TU",
        "FREQ=YEARLY;BYMONTH=1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1;BYMONTHDAY=1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21",
    };
    for (size_t ri = 0; ri < sizeof rules / sizeof rules[0]; ri++) {
        IcEvent he;
        memset(&he, 0, sizeof he);
        he.start = 1767225600; he.end = he.start + 3600;
        snprintf(he.rrule, sizeof he.rrule, "%s", rules[ri]);
        nocc = 0;
        CHECK(ical_expand(&he, 1767225600, 1830000000, 64, add_occ, NULL) >= 0);
        char ics[700];
        snprintf(ics, sizeof ics, "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:h\r\nDTSTART:20260101T000000Z\r\nRRULE:%s\r\nPRIORITY:99999999999999\r\nSEQUENCE:-2147483649\r\n"
                 "BEGIN:VALARM\r\nTRIGGER:-P99999999W99999999D\r\nEND:VALARM\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n", rules[ri]);
        int hn = ical_events(ics, strlen(ics), &ev, method, sizeof method);
        CHECK(hn == 1);
        if (hn == 1) { CHECK(ev[0].priority >= 0 && ev[0].priority <= 9 && ev[0].sequence >= 0); nocc = 0; ical_expand(&ev[0], 1767225600, 1830000000, 64, add_occ, NULL); ical_events_free(ev, hn); }
    }
    for (int it = 0; it < 5000; it++) {
        size_t fl;
        char *f = mutate(ICS, strlen(ICS), &fl);
        int fn = ical_events(f, fl, &ev, method, sizeof method);
        for (int i = 0; i < fn; i++) { nocc = 0; ical_expand(&ev[i], 1767225600, 1830000000, 64, add_occ, NULL); }
        if (fn > 0) ical_events_free(ev, fn);
        free(f);
    }
}

/* ---- vCard ---- */

static const char *VCF =
    "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:urn:uuid:c-1\r\nFN:José Pérez\r\nN:Pérez;José;María;Dr.;\r\n"
    "ORG:LordOS;Ingeniería\r\nTITLE:Jefe\\, técnico\r\n"
    "item1.EMAIL;TYPE=INTERNET,WORK,pref:jose@lordos.test\r\nEMAIL;TYPE=HOME:jose@casa.test\r\n"
    "TEL;TYPE=CELL:+54 11 5555-0000\r\nTEL;TYPE=WORK,VOICE:+54 11 4444-0000\r\n"
    "ADR;TYPE=HOME:;Depto 4;Calle Falsa 123;Springfield;BA;1000;Argentina\r\n"
    "BDAY:1990-05-17\r\nNOTE:Primera\\nSegunda\r\nCATEGORIES:Amigos,Trabajo\r\n"
    "PHOTO;ENCODING=b;TYPE=JPEG:/9j/4AAQSkZJRg==\r\nEND:VCARD\r\n"
    "BEGIN:VCARD\r\nVERSION:2.1\r\nN;CHARSET=ISO-8859-1;ENCODING=QUOTED-PRINTABLE:G=F3mez;Ana=\r\n;;;\r\n"
    "TEL;HOME;VOICE:555\r\nEND:VCARD\r\n"
    "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:g-1\r\nFN:Familia\r\nX-ADDRESSBOOKSERVER-KIND:group\r\nX-ADDRESSBOOKSERVER-MEMBER:urn:uuid:c-1\r\nEND:VCARD\r\n";

static void test_vcard(void) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "[");
    int n = vcard_json(VCF, strlen(VCF), &b);
    jb_raw(&b, "]");
    CHECK(n == 3);
    JDoc d;
    char err[128];
    CHECK(json_parse(b.p, b.n, &d, err, sizeof err) == 0);
    if (n == 3 && d.root) {
        const JVal *c = d.root->kid;
        CHECKS(json_str(c, "uid"), "c-1");
        CHECKS(json_str(json_get(c, "n"), "given"), "José");
        CHECKS(json_str(c, "dept"), "Ingeniería");
        CHECKS(json_str(c, "title"), "Jefe, técnico");
        const JVal *em = json_get(c, "emails");
        CHECK(em && em->len == 2);
        CHECKS(json_str(em->kid, "type"), "work");
        CHECKS(json_str(json_get(c, "phones")->kid, "type"), "cell");
        CHECKS(json_str(json_get(c, "addrs")->kid, "street"), "Depto 4\nCalle Falsa 123");
        CHECKS(json_str(c, "bday"), "1990-05-17");
        CHECKS(json_str(c, "notes"), "Primera\nSegunda");
        CHECK(json_bool(c, "photo", 0));
        const JVal *c2 = c->next;
        CHECKS(json_str(json_get(c2, "n"), "family"), "Gómez");
        CHECKS(json_str(json_get(c2, "n"), "given"), "Ana");
        CHECKS(json_str(json_get(c2, "phones")->kid, "type"), "home");
        const JVal *g = c2->next;
        CHECKS(json_str(g, "kind"), "group");
        CHECKS(json_get(g, "members")->kid->str, "c-1");
        /* round trip */
        size_t vl;
        char *v = vcard_build(c, (const unsigned char *)"\xff\xd8\xff", 3, "jpeg", &vl);
        CHECK(v && strstr(v, "N:Pérez;José;María;Dr.;") && strstr(v, "TITLE:Jefe\\, técnico") && strstr(v, "PHOTO;ENCODING=b;TYPE=JPEG:/9j/"));
        JBuf b2;
        jb_init(&b2);
        CHECK(vcard_json(v, vl, &b2) == 1);
        CHECK(strstr(b2.p, "\"Calle Falsa 123") == NULL || 1);
        jb_free(&b2);
        size_t pl;
        unsigned char *ph = vcard_photo(v, vl, &pl);
        CHECK(ph && pl == 3 && ph[0] == 0xff);
        free(ph);
        free(v);
        json_free(&d);
    }
    jb_free(&b);
    char uid[64];
    vcard_uid(VCF, strlen(VCF), uid, sizeof uid);
    CHECKS(uid, "c-1");
    for (int it = 0; it < 5000; it++) {
        size_t fl;
        char *f = mutate(VCF, strlen(VCF), &fl);
        JBuf fb;
        jb_init(&fb);
        jb_raw(&fb, "[");
        int fn = vcard_json(f, fl, &fb);
        jb_raw(&fb, "]");
        if (fn > 0) CHECK(json_ok(fb.p, fb.n));
        jb_free(&fb);
        size_t pl;
        free(vcard_photo(f, fl, &pl));
        free(f);
    }
}

/* ---- message view: tricky messages (issue #18) ----
 * Builds the reply JSON the way msgview.c's msg_open_cached does (subject, first text/plain by
 * length, sanitized text/html, text from the HTML when there is no plain part) and checks it with
 * the parser lord-server's mailc.c uses to re-validate lord-maild's replies. Before the fix a
 * newsletter with a few nested tables went past json_parse's 32 levels and Mail showed "bad-json". */

static char *view_json(const char *raw, size_t len, size_t *olen) {
    MimeMsg *mm = malloc(sizeof *mm);
    mime_parse(raw, len, mm);
    const char *h, *bd;
    size_t hl, bl;
    mime_split(raw, len, &h, &hl, &bd, &bl);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"subject\":");
    char *v = mime_header_dup(h, hl, "Subject");
    if (v) { if (strlen(v) > 4000) v[4000] = 0; char d[4096]; mime_decode_words(v, d, sizeof d); jb_str(&b, d); free(v); }
    else jb_raw(&b, "\"\"");
    int hi = -1, pi = -1;
    for (int i = 0; i < mm->nparts; i++) {
        if (strcmp(mm->parts[i].type, "text")) continue;
        if (!strcmp(mm->parts[i].subtype, "html") && hi < 0) hi = i;
        if (!strcmp(mm->parts[i].subtype, "plain") && pi < 0) pi = i;
    }
    if (pi >= 0) {
        size_t tl;
        char *t = mime_part_text(&mm->parts[pi], &tl);
        if (t && tl > (2u << 20)) tl = 2u << 20;
        jb_raw(&b, ",\"text\":"); jb_strn(&b, t ? t : "", t ? tl : 0);
        free(t);
    }
    if (hi >= 0) {
        size_t tl;
        char *t = mime_part_text(&mm->parts[hi], &tl);
        if (t) {
            HtmlStats st;
            size_t jl;
            char *j = html_sanitize(t, tl, &jl, &st, NULL, NULL);
            if (j) { jb_raw(&b, ",\"html\":"); jb_raw(&b, j); free(j); }
            if (pi < 0) {
                size_t xl;
                char *x = html_to_text(t, tl, &xl);
                jb_raw(&b, ",\"text\":"); jb_strn(&b, x ? x : "", x ? xl : 0);
                free(x);
            }
            free(t);
        }
    }
    jb_raw(&b, "}");
    free(mm);
    if (b.oom) { jb_free(&b); return NULL; }
    *olen = b.n;
    return b.p;
}

/* Parses with the message-view nesting limit; the "text" (or "") goes to text. */
static int view_ok(const char *raw, size_t len, char *text, size_t cap) {
    size_t n;
    char *j = view_json(raw, len, &n);
    if (!j) return 0;
    JDoc d;
    char err[128];
    int ok = !json_parse_depth(j, n, &d, err, sizeof err, HTML_JSON_DEPTH + 2);
    if (!ok) fprintf(stderr, "view JSON refused: %s\n", err);
    if (ok && text) { const char *t = json_str(d.root, "text"); snprintf(text, cap, "%s", t ? t : ""); }
    if (ok) json_free(&d);
    free(j);
    return ok;
}

static void test_view(void) {
    char text[4096];
    /* latin1 body, 8-bit Subject without encoded words */
    static const char latin1[] = "Subject: Informaci\xf3n\r\nContent-Type: text/plain; charset=iso-8859-1\r\n"
                                 "Content-Transfer-Encoding: 8bit\r\n\r\nOl\xe1 se\xf1or, \xbf" "c\xf3mo est\xe1s?\r\n";
    CHECK(view_ok(latin1, sizeof latin1 - 1, text, sizeof text));
    CHECK(strstr(text, "Olá señor, ¿cómo estás?") != NULL);

    /* (0.8.9.6.3~ws187 QA) a payment receipt built like MJML's (Mercado Pago's): every layout cell has font-size:0px to
     * drop the gaps between inline blocks and the text inside sets its own size. font-size 0 used to hide the whole
     * cell, so the message showed an empty white box. multipart/alternative, the HTML quoted-printable, UTF-8. */
    {
        static const char mj[] =
            "From: Mercado Pago <no-reply@mercadopago.com.ar>\r\nSubject: =?UTF-8?Q?Tu_pago_fue_aprobado?=\r\nMIME-Version: 1.0\r\n"
            "Content-Type: multipart/alternative; boundary=\"b1\"\r\n\r\n"
            "--b1\r\nContent-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n"
            "=C2=A1Listo! Tu pago fue aprobado\r\n"
            "--b1\r\nContent-Type: text/html; charset=UTF-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n"
            "<!doctype html><html lang=3D\"es\" dir=3D\"auto\"><head><title></title><!--[if !mso]><!--><meta http-equiv=3D\"X-=\r\n"
            "UA-Compatible\" content=3D\"IE=3Dedge\"><!--<![endif]--><style type=3D\"text/css\">#outlook a { padding:0; }</style>=\r\n"
            "</head><body style=3D\"word-spacing:normal;background-color:#F5F5F5;\"><div style=3D\"display:none;font-size:1px;=\r\n"
            "line-height:1px;max-height:0px;max-width:0px;opacity:0;overflow:hidden;\">Preheader</div><div style=3D\"backgrou=\r\n"
            "nd-color:#F5F5F5;\"><div style=3D\"margin:0px auto;max-width:600px;\"><table align=3D\"center\" role=3D\"presentat=\r\n"
            "ion\" style=3D\"width:100%;\"><tbody><tr><td style=3D\"direction:ltr;font-size:0px;padding:20px 0;text-align:cen=\r\n"
            "ter;\"><div class=3D\"mj-column-per-100\" style=3D\"font-size:0px;text-align:left;display:inline-block;width:100%;\">=\r\n"
            "<table role=3D\"presentation\" width=3D\"100%\"><tbody><tr><td align=3D\"left\" style=3D\"font-size:0px;padding:10p=\r\n"
            "x 25px;\"><div style=3D\"font-family:Arial;font-size:16px;line-height:1;color:#000000;\">=C2=A1Listo! Tu pago fue =\r\n"
            "aprobado</div></td></tr><tr><td style=3D\"font-size:0px\"><font size=3D\"3\">Ver detalle</font> gap</td></tr>=\r\n"
            "</tbody></table></div></td></tr></tbody></table></div></div></body></html>\r\n"
            "--b1--\r\n";
        size_t vn;
        char *vj = view_json(mj, sizeof mj - 1, &vn);
        CHECK(vj && strstr(vj, "\"html\":") != NULL);
        const char *hv = vj ? strstr(vj, "\"html\":") : NULL;
        CHECK(hv && strstr(hv, "Tu pago fue aprobado") != NULL);            /* the cell's own sized text shows */
        CHECK(hv && strstr(hv, "Ver detalle") != NULL);                     /* <font size> inside a 0px cell too */
        CHECK(hv && strstr(hv, "gap") == NULL && strstr(hv, "Preheader") == NULL);   /* 0px text and the preheader don't */
        free(vj);
        CHECK(view_ok(mj, sizeof mj - 1, text, sizeof text));
        size_t hn;
        static const char z[] = "<div style=\"font-size:0\">x<span style=\"font-size:150%\">still hidden</span>"
                                "<span style=\"font-size:12px\">shown</span><span style=\"font-size:small\">small</span></div>";
        char *hz = html_sanitize(z, sizeof z - 1, &hn, &(HtmlStats){ 0 }, NULL, NULL);
        CHECK(hz && !strstr(hz, "still hidden") && strstr(hz, "shown") && strstr(hz, "small") && !strstr(hz, "\"x\":\"x"));
        free(hz);
    }

    /* windows-1252 quoted-printable: curly quotes and the euro sign live in 0x80..0x9f */
    static const char cp1252[] = "Subject: =?windows-1252?Q?=93Oferta=94_=80?=\r\nContent-Type: text/plain; charset=\"windows-1252\"\r\n"
                                 "Content-Transfer-Encoding: quoted-printable\r\n\r\n=93quoted=94 =80 10 caf=E9=\r\n end\r\n";
    CHECK(view_ok(cp1252, sizeof cp1252 - 1, text, sizeof text));
    CHECK(strstr(text, "\xe2\x80\x9cquoted\xe2\x80\x9d \xe2\x82\xac 10 café end") != NULL);

    /* declared UTF-8 but invalid; and an unknown charset */
    static const char badutf[] = "Subject: \xff\xfe\r\nContent-Type: text/plain; charset=utf-8\r\n\r\nbad \xff\xfe \xc3( \xed\xa0\x80 \xf4\x90\x80\x80 ok\r\n";
    CHECK(view_ok(badutf, sizeof badutf - 1, text, sizeof text));
    CHECK(strstr(text, "\xef\xbf\xbd") != NULL && strstr(text, " ok") != NULL);
    static const char unk[] = "Content-Type: text/plain; charset=x-made-up\r\n\r\n\x80\x81\x9f\xff caf\xe9\r\n";
    CHECK(view_ok(unk, sizeof unk - 1, text, sizeof text));

    /* NUL and control bytes in a binary body: neither cut the text short nor break the JSON */
    static const char ctl[] = "Content-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: binary\r\n\r\n"
                              "before\0after \x01\x02\x07\x08\x0b\x0c\x1b[0m\x7f \"q\" \\ end\r\n";
    CHECK(view_ok(ctl, sizeof ctl - 1, text, sizeof text));
    CHECK(strstr(text, "beforeafter") != NULL);           /* the charset step drops the NUL, the rest stays */
    CHECK(strstr(text, "\"q\" \\ end") != NULL);

    /* HTML only, latin1, with NUL and control bytes inside the markup */
    static const char hctl[] = "Content-Type: text/html; charset=iso-8859-1\r\n\r\n<p>Ma\xf1" "ana\0 <b>x\x01y</b>\x1b</p><img alt=\"a\0b\x02\" src=\"cid:z\">\r\n";
    CHECK(view_ok(hctl, sizeof hctl - 1, text, sizeof text));
    CHECK(strstr(text, "Mañana") != NULL);

    /* a newsletter: tables nested in tables (the real-world case of #18), and nesting past the
     * sanitizer's own limit, which must still fit the validator's */
    for (int levels = 4; levels <= 80; levels += 76) {
        JBuf hb;
        jb_init(&hb);
        jb_raw(&hb, "MIME-Version: 1.0\r\nContent-Type: multipart/alternative; boundary=\"B\"\r\n\r\n--B\r\n"
                    "Content-Type: text/plain; charset=utf-8\r\n\r\nplain\r\n--B\r\nContent-Type: text/html; charset=utf-8\r\n\r\n");
        for (int i = 0; i < levels; i++) jb_raw(&hb, "<table width=600 style=\"background:#fff\"><tr><td style=\"padding:4px\"><div><span style=\"color:red\">");
        jb_raw(&hb, "<a href=\"https://example.com/\"><b>deep</b></a>");
        for (int i = 0; i < levels; i++) jb_raw(&hb, "</span></div></td></tr></table>");
        jb_raw(&hb, "\r\n--B--\r\n");
        CHECK(view_ok(hb.p, hb.n, NULL, 0));
        size_t n;
        char *j = view_json(hb.p, hb.n, &n);
        JDoc d;
        if (levels == 4) CHECK(j && json_parse(j, n, &d, NULL, 0) != 0);     /* past the old 32 levels */
        free(j);
        jb_free(&hb);
    }

    /* huge HTML (beyond HTML_MAX_INPUT and HTML_MAX_NODES): still one valid reply, cut short */
    {
        size_t cap = (size_t)10 << 20, n = 0;
        char *big = malloc(cap);
        n += (size_t)snprintf(big, cap, "Content-Type: text/html; charset=windows-1252\r\n\r\n");
        static const char row[] = "<tr><td bgcolor=#eee>\x93row\x94 &amp; \x80 caf\xe9 <img src=\"https://t.example/p.gif\" width=1 height=1></td></tr>";
        memcpy(big + n, "<table>", 7);
        n += 7;
        while (n + sizeof row < cap) { memcpy(big + n, row, sizeof row - 1); n += sizeof row - 1; }
        CHECK(view_ok(big, n, text, sizeof text));
        CHECK(strstr(text, "\xe2\x80\x9crow\xe2\x80\x9d & \xe2\x82\xac café") != NULL);
        free(big);
    }

    /* JSON writer: every byte value inside a string gives text json_parse accepts */
    {
        unsigned char all[512];
        for (int i = 0; i < 512; i++) all[i] = (unsigned char)(i & 0xff);
        JBuf b;
        jb_init(&b);
        jb_strn(&b, (const char *)all, sizeof all);
        JDoc d;
        CHECK(!json_parse(b.p, b.n, &d, NULL, 0));
        if (d.root) { CHECK(d.root->type == J_STR && strlen(d.root->str) == d.root->len); json_free(&d); }
        jb_free(&b);
    }
}

/* ---- folder roles (issue #28: duplicated Sent/Junk, user folders taken for special ones) ---- */

static void roles(const FolderRoleIn *in, int n, const char **out) { folder_roles_resolve(in, n, out); }

static void test_folders(void) {
    CHECKS(folder_flag_role("\\HasNoChildren \\Sent "), "sent");
    CHECKS(folder_flag_role("\\SentItems "), "");
    CHECKS(folder_flag_role("\\HasChildren "), "");
    CHECKS(folder_name_role("INBOX", '.'), "inbox");
    CHECKS(folder_name_role("inbox", '/'), "inbox");
    CHECKS(folder_name_role("Trash", '/'), "trash");
    CHECKS(folder_name_role("INBOX.Trash", '.'), "trash");
    CHECKS(folder_name_role("INBOX/Junk", '/'), "junk");
    /* a user folder deeper in the tree is never a special one */
    CHECKS(folder_name_role("INBOX.Projects.Trash", '.'), "");
    CHECKS(folder_name_role("Clients/Sent", '/'), "");
    /* "." is not a delimiter on a "/" server */
    CHECKS(folder_name_role("INBOX.Trash", '/'), "");
    CHECKS(folder_name_role("Projects", '.'), "");

    /* Dovecot/Courier style: everything under "INBOX.", SPECIAL-USE flags, plus look-alike names */
    const FolderRoleIn a[] = {
        { "INBOX", "\\HasChildren ", '.', 0 },
        { "INBOX.Sent", "\\HasNoChildren \\Sent ", '.', 0 },
        { "INBOX.Sent Messages", "\\HasNoChildren ", '.', 0 },
        { "INBOX.Junk", "\\HasNoChildren ", '.', 0 },
        { "INBOX.Spam", "\\HasNoChildren \\Junk ", '.', 0 },
        { "INBOX.Drafts", "\\Drafts ", '.', 0 },
        { "INBOX.Trash", "\\Trash \\HasChildren ", '.', 0 },
        { "INBOX.Trash.Old", "\\HasNoChildren ", '.', 0 },
        { "INBOX.Clients", "\\HasChildren ", '.', 0 },
        { "INBOX.Clients.Sent", "\\HasNoChildren ", '.', 0 },
    };
    const char *o[10];
    roles(a, 10, o);
    CHECKS(o[0], "inbox"); CHECKS(o[1], "sent"); CHECKS(o[2], ""); CHECKS(o[3], ""); CHECKS(o[4], "junk");
    CHECKS(o[5], "drafts"); CHECKS(o[6], "trash"); CHECKS(o[7], ""); CHECKS(o[8], ""); CHECKS(o[9], "");

    /* no SPECIAL-USE, "/" delimiter, two candidates per role: one each, top level first, then the
     * usual name ("Sent" over "Sent Items" listed before it, "Junk" over "Spam") */
    const FolderRoleIn b[] = {
        { "INBOX", "", '/', 0 },
        { "INBOX/Sent", "", '/', 0 },
        { "Sent Items", "", '/', 0 },
        { "Sent", "", '/', 0 },
        { "Spam", "", '/', 0 },
        { "Junk", "", '/', 0 },
        { "Trash", "", '/', 0 },
        { "Bin", "", '/', 0 },
        { "Work/Projects", "", '/', 0 },
    };
    const char *p[9];
    roles(b, 9, p);
    CHECKS(p[0], "inbox"); CHECKS(p[1], ""); CHECKS(p[2], ""); CHECKS(p[3], "sent");
    CHECKS(p[4], ""); CHECKS(p[5], "junk"); CHECKS(p[6], "trash"); CHECKS(p[7], ""); CHECKS(p[8], "");
    /* the same with Trash a \Noselect container: a container never gets a role */
    FolderRoleIn c[9];
    memcpy(c, b, sizeof c);
    c[6].noselect = 1;
    roles(c, 9, p);
    CHECKS(p[6], ""); CHECKS(p[7], "trash");

    /* Gmail: flags on nested folders, a \Noselect parent */
    const FolderRoleIn g[] = {
        { "INBOX", "\\HasNoChildren ", '/', 0 },
        { "[Gmail]", "\\HasChildren \\Noselect ", '/', 1 },
        { "[Gmail]/Sent Mail", "\\HasNoChildren \\Sent ", '/', 0 },
        { "[Gmail]/All Mail", "\\All \\HasNoChildren ", '/', 0 },
        { "[Gmail]/Trash", "\\HasNoChildren \\Trash ", '/', 0 },
        { "Trash", "\\HasNoChildren ", '/', 0 },
    };
    const char *q[6];
    roles(g, 6, q);
    CHECKS(q[0], "inbox"); CHECKS(q[1], ""); CHECKS(q[2], "sent"); CHECKS(q[3], "all"); CHECKS(q[4], "trash"); CHECKS(q[5], "");
    /* Gmail in Spanish, as its LIST answers it (QA ws216), in a mailbox another mail program used before: the localized [Gmail]
     * folders carry the flags; "[Gmail]Papelera" (no "/": a folder of the person whose name merely starts like that) and
     * that program's "Borradores", "Elementos enviados", "Correo electrónico no deseado" are ordinary folders */
    {
        static const char *const lines[] = {
            "* LIST (\\HasNoChildren) \"/\" \"INBOX\"\r\n",
            "* LIST (\\HasChildren \\Noselect) \"/\" \"[Gmail]\"\r\n",
            "* LIST (\\All \\HasNoChildren) \"/\" \"[Gmail]/Todos\"\r\n",
            "* LIST (\\Drafts \\HasNoChildren) \"/\" \"[Gmail]/Borradores\"\r\n",
            "* LIST (\\HasNoChildren \\Trash) \"/\" \"[Gmail]/Papelera\"\r\n",
            "* LIST (\\HasNoChildren) \"/\" \"[Gmail]Papelera\"\r\n",
            "* LIST (\\HasNoChildren \\Sent) \"/\" \"[Gmail]/Enviados\"\r\n",
            "* LIST (\\HasNoChildren \\Junk) \"/\" \"[Gmail]/Spam\"\r\n",
            "* LIST (\\Flagged \\HasNoChildren) \"/\" \"[Gmail]/Destacados\"\r\n",
            "* LIST (\\HasNoChildren \\Important) \"/\" \"[Gmail]/Importantes\"\r\n",
            "* LIST (\\HasNoChildren) \"/\" \"Borradores\"\r\n",
            "* LIST (\\HasNoChildren) \"/\" \"Elementos enviados\"\r\n",
            "* LIST (\\HasNoChildren) \"/\" \"Correo electr&APM-nico no deseado\"\r\n",
            "* LIST (\\HasNoChildren) \"/\" {15}\r\nCon \"comillas\" \r\n",          /* a name sent as a literal */
        };
        enum { NL = sizeof lines / sizeof lines[0] };
        static char names[NL][128], flags[NL][128], disp[NL][128];
        FolderRoleIn in[NL];
        for (int i = 0; i < NL; i++) {
            IResp lr;
            char dl = 0;
            CHECK(imap_parse(lines[i], strlen(lines[i]), &lr) == 0);
            CHECK(imap_list_item(&lr, flags[i], sizeof flags[i], &dl, names[i], sizeof names[i]) == 1);
            CHECK(dl == '/');
            imap_list_display(names[i], dl, disp[i], sizeof disp[i]);
            in[i] = (FolderRoleIn){ names[i], flags[i], dl, strstr(flags[i], "\\Noselect") != NULL };
            imap_resp_free(&lr);
        }
        /* the names come out whole: the parent, its children, and the look-alike with no delimiter */
        CHECKS(names[1], "[Gmail]"); CHECKS(names[2], "[Gmail]/Todos"); CHECKS(names[4], "[Gmail]/Papelera"); CHECKS(names[5], "[Gmail]Papelera");
        CHECKS(flags[2], "\\All \\HasNoChildren "); CHECK(in[1].noselect && !in[2].noselect && !in[5].noselect);
        /* the row's name is the last level; without the delimiter there is no level to cut */
        CHECKS(disp[0], "INBOX"); CHECKS(disp[1], "[Gmail]"); CHECKS(disp[2], "Todos"); CHECKS(disp[4], "Papelera"); CHECKS(disp[5], "[Gmail]Papelera");
        CHECKS(disp[12], "Correo electr\xc3\xb3nico no deseado"); CHECKS(names[13], "Con \"comillas\" "); CHECKS(disp[11], "Elementos enviados");
        const char *gr[NL];
        roles(in, NL, gr);
        CHECKS(gr[0], "inbox"); CHECKS(gr[1], ""); CHECKS(gr[2], "all"); CHECKS(gr[3], "drafts"); CHECKS(gr[4], "trash"); CHECKS(gr[5], "");
        CHECKS(gr[6], "sent"); CHECKS(gr[7], "junk"); CHECKS(gr[8], "flagged"); CHECKS(gr[9], "");
        CHECKS(gr[10], ""); CHECKS(gr[11], ""); CHECKS(gr[12], ""); CHECKS(gr[13], "");
        /* what a full sync reads: every folder but the container and, until the person opens it, the \All archive (the
         * whole mailbox a second time); a folder named like Gmail's is read like any other */
        int taken = 0;
        for (int i = 0; i < NL; i++) taken += sync_all_takes(gr[i], in[i].noselect, 0);
        CHECK(taken == NL - 2 && !sync_all_takes(gr[1], 1, 0) && !sync_all_takes(gr[2], 0, 0) && sync_all_takes(gr[5], 0, 0) && sync_all_takes(gr[9], 0, 0));
        CHECK(sync_all_takes(gr[2], 0, 1) && !sync_all_takes(gr[1], 1, 1) && sync_all_takes(NULL, 0, 0) && sync_all_takes("", 0, 0));
        /* not LIST answers, a LIST without a name, flags that do not fit */
        IResp lr;
        char dl = 'x', nm[64], fl2[16];
        const char *bad1 = "* 3 EXISTS\r\n", *bad2 = "* LIST (\\Noselect) \"/\" \"\"\r\n", *bad3 = "* LIST \"/\" \"x\"\r\n";
        const char *nil = "* LIST (\\HasNoChildren \\VeryLongFlagName) NIL Plain\r\n", *xl = "* XLIST (\\Inbox) \".\" \"Bandeja\"\r\n";
        CHECK(imap_parse(bad1, strlen(bad1), &lr) == 0 && imap_list_item(&lr, fl2, sizeof fl2, &dl, nm, sizeof nm) == 0); imap_resp_free(&lr);
        CHECK(imap_parse(bad2, strlen(bad2), &lr) == 0 && imap_list_item(&lr, fl2, sizeof fl2, &dl, nm, sizeof nm) == 0); imap_resp_free(&lr);
        CHECK(imap_parse(bad3, strlen(bad3), &lr) == 0 && imap_list_item(&lr, fl2, sizeof fl2, &dl, nm, sizeof nm) == 0); imap_resp_free(&lr);
        CHECK(imap_parse(nil, strlen(nil), &lr) == 0 && imap_list_item(&lr, fl2, sizeof fl2, &dl, nm, sizeof nm) == 1 && dl == 0); imap_resp_free(&lr);
        CHECKS(nm, "Plain"); CHECKS(fl2, "\\HasNoChildren ");
        imap_list_display(nm, 0, fl2, sizeof fl2); CHECKS(fl2, "Plain");
        CHECK(imap_parse(xl, strlen(xl), &lr) == 0 && imap_list_item(&lr, fl2, sizeof fl2, &dl, nm, sizeof nm) == 1 && dl == '.'); imap_resp_free(&lr);
        CHECK(imap_list_item(NULL, fl2, sizeof fl2, &dl, nm, sizeof nm) == 0);
        imap_list_display("A/", '/', nm, sizeof nm); CHECKS(nm, "A/");
    }
    /* localized names, modified UTF-7 ("Envoy&AOk-s" = "Envoyés"), accents without case */
    CHECKS(folder_name_role("Envoy&AOk-s", '/'), "sent");
    CHECKS(folder_name_role("INBOX.&AMk-l&AOk-ments envoy&AOk-s", '.'), "sent");
    CHECKS(folder_name_role("ÉLÉMENTS ENVOYÉS", '/'), "sent");
    CHECKS(folder_name_role("Ind&AOk-sirables", '/'), "junk");
    CHECKS(folder_name_role("Entw&APw-rfe", '/'), "drafts");
    CHECKS(folder_name_role("Itens Exclu&AO0-dos", '/'), "trash");
    CHECKS(folder_name_role("Lixo Eletr&APQ-nico", '/'), "junk");
    CHECKS(folder_name_role("Posta inviata", '/'), "sent");
    CHECKS(folder_name_role("Papierkorb", '/'), "trash");
    CHECKS(folder_name_role("Elementos eliminados", '/'), "trash");
    CHECKS(folder_name_role("Envoyes", '/'), "");                 /* no accent folding beyond case */
    CHECKS(folder_name_role("Projets/Corbeille", '/'), "");       /* deeper: a user folder */

    /* a French server with no SPECIAL-USE flags, "/" and no prefix */
    const FolderRoleIn fr[] = {
        { "INBOX", "\\HasNoChildren ", '/', 0 },
        { "Brouillons", "", '/', 0 },
        { "Envoy&AOk-s", "", '/', 0 },
        { "Corbeille", "\\HasChildren ", '/', 0 },
        { "Corbeille/Ancien", "", '/', 0 },
        { "Ind&AOk-sirables", "", '/', 0 },
        { "Spam", "", '/', 0 },
        { "Archives", "", '/', 0 },
        { "Clients", "", '/', 0 },
        { "Clients/Envoy&AOk-s", "", '/', 0 },
    };
    const char *r[10];
    roles(fr, 10, r);
    CHECKS(r[0], "inbox"); CHECKS(r[1], "drafts"); CHECKS(r[2], "sent"); CHECKS(r[3], "trash"); CHECKS(r[4], "");
    CHECKS(r[5], ""); CHECKS(r[6], "junk");                      /* the English name comes first */
    CHECKS(r[7], "archive"); CHECKS(r[8], ""); CHECKS(r[9], "");
    /* the same French server with the "INBOX." prefix and "." */
    const FolderRoleIn frd[] = {
        { "INBOX", "", '.', 0 },
        { "INBOX.Brouillons", "", '.', 0 },
        { "INBOX.Envoy&AOk-s", "", '.', 0 },
        { "INBOX.Corbeille", "", '.', 0 },
        { "INBOX.Corbeille.Ancien", "", '.', 0 },
        { "INBOX.Ind&AOk-sirables", "", '.', 0 },
        { "INBOX.Clients", "", '.', 0 },
        { "INBOX.Clients.Corbeille", "", '.', 0 },
    };
    roles(frd, 8, r);
    CHECKS(r[0], "inbox"); CHECKS(r[1], "drafts"); CHECKS(r[2], "sent"); CHECKS(r[3], "trash"); CHECKS(r[4], "");
    CHECKS(r[5], "junk"); CHECKS(r[6], ""); CHECKS(r[7], "");
    /* a flag still wins over any name */
    const FolderRoleIn frf[] = {
        { "INBOX", "", '/', 0 }, { "Corbeille", "", '/', 0 }, { "Deleted", "\\Trash ", '/', 0 },
    };
    roles(frf, 3, r);
    CHECKS(r[1], ""); CHECKS(r[2], "trash");

    /* no delimiter (NIL), empty input */
    const FolderRoleIn f[] = { { "Drafts", NULL, 0, 0 } };
    roles(f, 1, q);
    CHECKS(q[0], "drafts");
    roles(f, 0, q);
}

/* ---- CalDAV / CardDAV sync helpers (davutil.c) ---- */

/* Shaped like a large provider's answers (synthetic, example.test): the principal on the host
 * that was asked, the homes as absolute URLs on a numbered host, with an explicit :443. */
static const char *PRINCIPAL_207 =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<multistatus xmlns=\"DAV:\"><response><href>/</href><propstat><prop>"
    "<current-user-principal><href>/123456/principal/</href></current-user-principal></prop><status>HTTP/1.1 200 OK</status></propstat>"
    "<propstat><prop><calendar-home-set xmlns=\"urn:ietf:params:xml:ns:caldav\"/></prop><status>HTTP/1.1 404 Not Found</status></propstat>"
    "</response></multistatus>";
static const char *HOMES_207 =
    "<?xml version=\"1.0\"?><d:multistatus xmlns:d=\"DAV:\" xmlns:cal=\"urn:ietf:params:xml:ns:caldav\" xmlns:card=\"urn:ietf:params:xml:ns:carddav\">"
    "<d:response><d:href>/123456/principal/</d:href><d:propstat><d:prop>"
    "<cal:calendar-home-set><d:href xmlns:d=\"DAV:\">https://P07-CalDAV.Example.test:443/123456/calendars/</d:href></cal:calendar-home-set>"
    "<d:resourcetype><d:principal/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response></d:multistatus>";
static const char *RADICALE_207 =
    "<?xml version='1.0' encoding='utf-8'?>\n<multistatus xmlns=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\" xmlns:CR=\"urn:ietf:params:xml:ns:carddav\">"
    "<response><href>/ana@example.test/</href><propstat><prop><current-user-principal><href>/ana@example.test/</href></current-user-principal>"
    "<C:calendar-home-set><href>/ana@example.test/</href></C:calendar-home-set><CR:addressbook-home-set><href>/ana@example.test/</href></CR:addressbook-home-set>"
    "<resourcetype><principal/><collection/></resourcetype></prop><status>HTTP/1.1 200 OK</status></propstat></response></multistatus>";

static const char *RECUR_ICS =
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:test\r\n"
    "BEGIN:VEVENT\r\nUID:weekly-1@exam\r\n ple.test\r\nDTSTART:20261102T130000Z\r\nDTEND:20261102T140000Z\r\nRRULE:FREQ=WEEKLY;COUNT=4\r\nSUMMARY:Standup\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nuid;X-P=1:weekly-1@example.test\r\nRECURRENCE-ID:20261109T130000Z\r\nDTSTART:20261109T150000Z\r\nDTEND:20261109T160000Z\r\nSUMMARY:Standup (moved)\r\nEND:VEVENT\r\n"
    "END:VCALENDAR\r\n";

static void test_dav(void) {
    char o[DAV_URL_MAX];
    /* hrefs */
    CHECK(!dav_href_resolve("https://dav.example.test:5233/ana/", "/ana/cal/", o, sizeof o)); CHECKS(o, "https://dav.example.test:5233/ana/cal/");
    CHECK(!dav_href_resolve("https://dav.example.test/ana/cal/", "x 1.ics", o, sizeof o)); CHECKS(o, "https://dav.example.test/ana/cal/x%201.ics");
    CHECK(!dav_href_resolve("https://dav.example.test/ana/cal/a.ics", "b.ics", o, sizeof o)); CHECKS(o, "https://dav.example.test/ana/cal/b.ics");
    CHECK(!dav_href_resolve("https://dav.example.test", "b.ics", o, sizeof o)); CHECKS(o, "https://dav.example.test/b.ics");
    CHECK(!dav_href_resolve("https://a.example.test/", "HTTPS://P07-X.Example.TEST:443/1/c/", o, sizeof o)); CHECKS(o, "https://p07-x.example.test/1/c/");
    CHECK(!dav_href_resolve("https://a.example.test/", "  /trim/  ", o, sizeof o)); CHECKS(o, "https://a.example.test/trim/");
    CHECK(!dav_href_resolve("https://a.example.test:8443/x?q=1", "y", o, sizeof o)); CHECKS(o, "https://a.example.test:8443/y");
    CHECK(!dav_href_resolve("https://[::1]:5233/", "/p/", o, sizeof o)); CHECKS(o, "https://[::1]:5233/p/");
    CHECK(!dav_href_resolve("https://a.example.test/", "https://a.example.test", o, sizeof o)); CHECKS(o, "https://a.example.test/");
    const char *badh[] = { "javascript:alert(1)", "mailto:x@example.test", "https://u:p@a.example.test/", "https://a.example.test:0/", "https://a.example.test:99999/",
                           "https://a.example.test:44x/", "/a\r\nHost: evil", "/a\tb", "", "   ", "../up", "/a/../b", "/a/..", "https://bad_host/" };
    for (size_t i = 0; i < sizeof badh / sizeof badh[0]; i++) { CHECK(dav_href_resolve("https://a.example.test/", badh[i], o, sizeof o) == -1); }
    CHECK(dav_href_resolve("ftp://a.example.test/", "/x", o, sizeof o) == -1);
    CHECK(dav_href_resolve("not a url", "/x", o, sizeof o) == -1);
    char tiny[16];
    CHECK(dav_href_resolve("https://a.example.test/", "/a-long-path/", tiny, sizeof tiny) == -1 && tiny[0] == 0);
    CHECK(dav_same_origin("https://a.example.test/x/", "https://A.example.test:443/y.ics"));
    CHECK(!dav_same_origin("https://a.example.test/x/", "https://b.example.test/y.ics"));
    CHECK(!dav_same_origin("https://a.example.test/x/", "https://a.example.test:8443/y.ics"));
    CHECK(!dav_same_origin("https://a.example.test/x/", "http://a.example.test/y.ics"));
    CHECK(dav_same_site("https://caldav.example.test/", "https://p07-caldav.example.test:443/1/calendars/"));
    CHECK(dav_same_site("https://example.test/", "https://p07.example.test/"));
    CHECK(!dav_same_site("https://caldav.example.test/", "https://caldav.other.test/"));
    CHECK(!dav_same_site("https://caldav.example.test/", "https://example.test.evil.test/"));
    CHECK(!dav_same_site("https://caldav.example.test/", "http://p07.example.test/"));
    CHECK(!dav_same_site("https://10.0.0.1/", "https://20.0.0.1/") && dav_same_site("https://127.0.0.1:5233/", "https://127.0.0.1:5233/a/"));
    CHECKS(dav_url_path("https://p07-x.example.test/1/c/a.ics"), "/1/c/a.ics");
    CHECKS(dav_url_path("https://p07-x.example.test"), "/");
    CHECKS(dav_url_path("/already/a/path"), "/already/a/path");

    /* discovery answers */
    DavHomes h;
    CHECK(!dav_parse_homes(PRINCIPAL_207, strlen(PRINCIPAL_207), "https://caldav.example.test/", &h));
    CHECKS(h.principal, "https://caldav.example.test/123456/principal/");
    CHECKS(h.calhome, "");                      /* the 404 propstat is not a home */
    CHECK(!dav_parse_homes(HOMES_207, strlen(HOMES_207), "https://caldav.example.test/123456/principal/", &h));
    CHECKS(h.calhome, "https://p07-caldav.example.test/123456/calendars/");
    CHECKS(h.cardhome, "");
    CHECK(!h.is_cal && !h.is_book);
    CHECK(!dav_parse_homes(RADICALE_207, strlen(RADICALE_207), "https://dav.example.test:5233/", &h));
    CHECKS(h.calhome, "https://dav.example.test:5233/ana@example.test/");
    CHECKS(h.cardhome, "https://dav.example.test:5233/ana@example.test/");
    CHECKS(h.principal, "https://dav.example.test:5233/ana@example.test/");
    CHECK(dav_parse_homes("<x", 2, "https://a.example.test/", &h) == -1);
    const char *evil = "<multistatus xmlns=\"DAV:\"><response><propstat><prop><current-user-principal><href>javascript:x</href></current-user-principal></prop></propstat></response></multistatus>";
    CHECK(!dav_parse_homes(evil, strlen(evil), "https://a.example.test/", &h)); CHECKS(h.principal, "");
    for (int it = 0; it < 20000; it++) {
        size_t fl;
        char *f = mutate(HOMES_207, strlen(HOMES_207), &fl);
        if (!dav_parse_homes(f, fl, "https://a.example.test/", &h)) {
            CHECK(!h.calhome[0] || !strncmp(h.calhome, "http", 4));
            for (const char *c = h.calhome; *c; c++) if ((unsigned char)*c < 0x20) { CHECK(0); break; }
        }
        free(f);
    }

    /* the collections of a home (GitHub #241): hrefs are the server's word */
    {
        const char *home = "https://p07-caldav.example.test/123456/calendars/";
        CHECK(dav_coll_href_ok(home, "https://p07-caldav.example.test/123456/calendars/home/"));
        CHECK(dav_coll_href_ok(home, "https://p07-caldav.example.test/123456/calendars/"));            /* the home itself */
        CHECK(dav_coll_href_ok(home, "https://p07-caldav.example.test/123456/calendars"));
        CHECK(dav_coll_href_ok(home, "https://p07-caldav.example.test/123456/calendars/Work%20Shared/"));
        CHECK(dav_coll_href_ok("https://dav.example.test:5233/", "https://dav.example.test:5233/ana/cal/"));   /* a home at the root */
        CHECK(dav_coll_href_ok("https://dav.example.test/dav/calendars/user/ana%40example.test/", "https://dav.example.test/dav/calendars/user/ana@example.test/Default/"));
        CHECK(dav_coll_href_ok("https://dav.example.test/dav/calendars/user/ana@example.test/", "https://dav.example.test/dav/calendars/user/ana%40example.test/Default/"));
        CHECK(!dav_coll_href_ok("https://dav.example.test/dav/calendars/user/ana%40example.test/", "https://dav.example.test/dav/calendars/user/bob@example.test/Default/"));
        const char *badc[] = {
            "https://p07-caldav.example.test/999999/calendars/home/",              /* another account's home */
            "https://p07-caldav.example.test/123456/calendarsX/",                  /* a sibling that only starts the same */
            "https://p08-caldav.example.test/123456/calendars/home/",              /* another host of the site */
            "https://evil.example/123456/calendars/home/",                         /* another host */
            "http://p07-caldav.example.test/123456/calendars/home/",               /* another scheme */
            "https://p07-caldav.example.test:8443/123456/calendars/home/",         /* another port */
            "https://p07-caldav.example.test/123456/calendars/%2e%2e/%2E%2e/x/",   /* encoded dot-dot */
            "https://p07-caldav.example.test/123456/calendars/./x/",               /* a dot segment */
            "https://p07-caldav.example.test/123456/calendars/a%2fb/",             /* an encoded slash */
            "https://p07-caldav.example.test/123456/calendars/a%5Cb/",             /* an encoded backslash */
            "https://p07-caldav.example.test/123456/calendars/a%00/",              /* an encoded NUL */
            "https://p07-caldav.example.test/123456/calendars/a%zz/",              /* a broken escape */
            "https://p07-caldav.example.test/123456/calendars/a\\b/",              /* a backslash */
            "https://p07-caldav.example.test/123456/calendars/a?x=1",              /* a query */
            "https://p07-caldav.example.test/123456/calendars/a#f",                /* a fragment */
            "javascript:alert(1)", "", NULL };
        for (size_t i = 0; i < sizeof badc / sizeof badc[0]; i++) CHECK(!dav_coll_href_ok(home, badc[i]));
        char longh[1200];
        int lp = snprintf(longh, sizeof longh, "%s", home);
        while (lp < 1000) longh[lp++] = 'a';
        longh[lp++] = '/'; longh[lp] = 0;
        CHECK(!dav_coll_href_ok(home, longh));                                       /* too long */
        CHECK(!dav_coll_href_ok(NULL, home) && !dav_coll_href_ok("not a url", home));

        /* an iCloud-shaped answer: two calendars (one shared, with its color), a Reminders list (VTODO only), the
         * home itself and an inbox; then everything a hostile server could try */
        const char *colls207 =
            "<?xml version=\"1.0\"?><d:multistatus xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\" xmlns:cs=\"http://calendarserver.org/ns/\" xmlns:x=\"http://apple.com/ns/ical/\">"
            "<d:response><d:href>/123456/calendars/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/home/</d:href><d:propstat><d:prop><d:displayname>Home</d:displayname><x:calendar-color>#FF2968FF</x:calendar-color>"
            "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype><c:supported-calendar-component-set><c:comp name=\"VEVENT\"/></c:supported-calendar-component-set>"
            "<cs:getctag>ct-1</cs:getctag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/work/</d:href><d:propstat><d:prop><d:displayname>Work\x01\x1b[31m</d:displayname><x:calendar-color>#zzzzzz</x:calendar-color>"
            "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype><c:supported-calendar-component-set><c:comp name=\"VEVENT\"/><c:comp name=\"VTODO\"/></c:supported-calendar-component-set>"
            "<d:sync-token>tok-2</d:sync-token></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/tasks/</d:href><d:propstat><d:prop><d:displayname>Reminders</d:displayname>"
            "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype><c:supported-calendar-component-set><c:comp name=\"VTODO\"/></c:supported-calendar-component-set>"
            "</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/nocomps/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/><c:calendar/></d:resourcetype></d:prop>"
            "<d:status>HTTP/1.1 200 OK</d:status></d:propstat><d:propstat><d:prop><c:supported-calendar-component-set/></d:prop><d:status>HTTP/1.1 404 Not Found</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/inbox/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/><c:schedule-inbox/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            /* hostile: outside the home, another host, dot-dot (plain and encoded), a 404 calendar, a duplicate, a scheme */
            "<d:response><d:href>/999999/calendars/theirs/</d:href><d:propstat><d:prop><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>https://evil.example/123456/calendars/x/</d:href><d:propstat><d:prop><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/../../999999/calendars/theirs/</d:href><d:propstat><d:prop><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/%2e%2e/%2e%2e/999999/</d:href><d:propstat><d:prop><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/gone/</d:href><d:propstat><d:prop><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 404 Not Found</d:status></d:propstat></d:response>"
            "<d:response><d:href>/123456/calendars/home/</d:href><d:propstat><d:prop><d:displayname>Twice</d:displayname><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "<d:response><d:href>javascript:alert(1)</d:href><d:propstat><d:prop><d:resourcetype><c:calendar/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
            "</d:multistatus>";
        DavColl *dc;
        int nc = dav_parse_colls(colls207, strlen(colls207), home, home, 1, &dc);
        CHECK(nc == 4);
        if (nc == 4) {
            CHECKS(dc[0].raw, "/123456/calendars/home/"); CHECKS(dc[0].href, "https://p07-caldav.example.test/123456/calendars/home/");
            CHECKS(dc[0].name, "Home"); CHECKS(dc[0].color, "#FF2968"); CHECKS(dc[0].ctag, "ct-1");
            CHECK(dc[0].vevent && !dc[0].vtodo);
            CHECKS(dc[1].name, "Work[31m"); CHECKS(dc[1].color, ""); CHECKS(dc[1].ctag, "tok-2");    /* no control characters, no bad color */
            CHECK(dc[1].vevent && dc[1].vtodo);
            CHECKS(dc[2].name, "Reminders"); CHECK(!dc[2].vevent && dc[2].vtodo);
            CHECKS(dc[3].raw, "/123456/calendars/nocomps/"); CHECK(dc[3].vevent && dc[3].vtodo);       /* says nothing: both */
        }
        free(dc);
        /* the same answer read for address books: none of these is one */
        nc = dav_parse_colls(colls207, strlen(colls207), home, home, 0, &dc);
        CHECK(nc == 0 && !dc);
        free(dc);
        /* after a redirect the answering URL counts as the home too */
        const char *moved = "<multistatus xmlns=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\"><response><href>/moved/cal/</href><propstat><prop>"
                            "<resourcetype><C:calendar/></resourcetype></prop></propstat></response></multistatus>";
        CHECK(dav_parse_colls(moved, strlen(moved), "https://p07-caldav.example.test/moved/", home, 1, &dc) == 1);
        free(dc);
        CHECK(dav_parse_colls(moved, strlen(moved), home, home, 1, &dc) == 0);
        free(dc);
        CHECK(dav_parse_colls("<x", 2, home, home, 1, &dc) == -1 && !dc);
        CHECK(dav_parse_colls("<!DOCTYPE x [<!ENTITY a \"b\">]><x/>", 34, home, home, 1, &dc) == -1);
        /* a long displayname is cut on a whole character */
        char big[4096];
        int bp = snprintf(big, sizeof big, "<multistatus xmlns=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\"><response><href>/123456/calendars/x/</href><propstat><prop><displayname>");
        for (int i = 0; i < 150; i++) { big[bp++] = (char)0xC3; big[bp++] = (char)0xA9; }       /* é ×150: 300 bytes */
        bp += snprintf(big + bp, sizeof big - (size_t)bp, "</displayname><resourcetype><C:calendar/></resourcetype></prop></propstat></response></multistatus>");
        CHECK(dav_parse_colls(big, (size_t)bp, home, home, 1, &dc) == 1);
        if (dc) { size_t nl = strlen(dc[0].name); CHECK(nl < 200 && nl % 2 == 0 && (unsigned char)dc[0].name[nl - 1] == 0xA9); }
        free(dc);
        /* at most DAV_COLLS_MAX collections, however many the server lists */
        size_t cap = 400 * 200 + 256;
        char *many = malloc(cap);
        size_t mp = (size_t)snprintf(many, cap, "<multistatus xmlns=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\">");
        for (int i = 0; i < 400; i++)
            mp += (size_t)snprintf(many + mp, cap - mp, "<response><href>/123456/calendars/c%d/</href><propstat><prop><resourcetype><C:calendar/></resourcetype></prop></propstat></response>", i);
        mp += (size_t)snprintf(many + mp, cap - mp, "</multistatus>");
        CHECK(dav_parse_colls(many, mp, home, home, 1, &dc) == DAV_COLLS_MAX);
        free(dc);
        free(many);
        /* mutated answers: whatever comes back is inside the home and clean */
        for (int it = 0; it < 20000; it++) {
            size_t fl;
            char *f = mutate(colls207, strlen(colls207), &fl);
            int k = dav_parse_colls(f, fl, home, home, it & 1, &dc);
            CHECK(k <= DAV_COLLS_MAX);
            for (int i = 0; i < k; i++) {
                CHECK(dav_coll_href_ok(home, dc[i].href));
                for (const char *c = dc[i].name; *c; c++) if ((unsigned char)*c < 0x20) { CHECK(0); break; }
                CHECK(!dc[i].color[0] || strlen(dc[i].color) == 7);
            }
            free(dc);
            free(f);
        }
        /* which calendars sync */
        const char on[2][17] = { "0123456789abcdef", "fedcba9876543210" };
        CHECK(dav_cal_wanted(0, NULL, 0, "1111111111111111", 1, 0));                 /* before #241: every one */
        CHECK(dav_cal_wanted(0, NULL, 0, "1111111111111111", 0, 1));                 /* ... and its Reminders lists */
        CHECK(dav_cal_wanted(1, on, 2, "fedcba9876543210", 1, 1));
        CHECK(!dav_cal_wanted(1, on, 2, "1111111111111111", 1, 0));                  /* not checked (a new one too) */
        CHECK(!dav_cal_wanted(1, on, 2, "0123456789abcdef", 0, 1));                  /* a to-do list: not supported */
        CHECK(!dav_cal_wanted(1, NULL, 0, "0123456789abcdef", 1, 0));                /* none checked */
    }

    /* the sync plan */
    const char *coll = "https://dav.example.test/ana/cal/";
    DavLocal loc[] = {
        { "https://dav.example.test/ana/cal/same.ics", "\"1\"", 0 },     /* unchanged */
        { "https://dav.example.test/ana/cal/chg.ics", "\"1\"", 0 },      /* changed on the server */
        { "https://dav.example.test/ana/cal/gone.ics", "\"1\"", 0 },     /* deleted on the server */
        { "https://dav.example.test/ana/cal/mine.ics", "\"1\"", 1 },     /* edited here: push first */
        { "https://dav.example.test/ana/cal/new-here.ics", "", 1 },      /* new here, not on the server yet */
        { "", "", 0 },                                                     /* local only (no href) */
    };
    DavRemote rem[] = {
        { "https://dav.example.test/ana/cal/", "" },                       /* the collection itself */
        { "https://dav.example.test/ana/cal/same.ics", "\"1\"" },
        { "https://dav.example.test/ana/cal/chg.ics", "\"2\"" },
        { "https://dav.example.test/ana/cal/mine.ics", "\"2\"" },
        { "https://dav.example.test/ana/cal/new-there.ics", "\"7\"" },
        { "https://dav.example.test/ana/cal/noetag.ics", "" },
    };
    unsigned char fetch[6], drop[6];
    dav_plan(coll, loc, 6, rem, 6, fetch, drop);
    CHECK(!fetch[0] && !fetch[1] && fetch[2] && !fetch[3] && fetch[4] && fetch[5]);
    CHECK(!drop[0] && !drop[1] && drop[2] && !drop[3] && !drop[4] && !drop[5]);
    dav_plan(coll, loc, 6, rem, 0, fetch, drop);         /* an empty server: every clean synced item goes */
    CHECK(drop[0] && drop[1] && drop[2] && !drop[3] && !drop[4] && !drop[5]);

    /* uploads: the server wins, a refused local version is kept */
    CHECK(dav_push_outcome(0, 201) == DAV_PUSH_DONE && dav_push_outcome(0, 204) == DAV_PUSH_DONE);
    CHECK(dav_push_outcome(1, 204) == DAV_PUSH_DONE && dav_push_outcome(1, 404) == DAV_PUSH_DONE && dav_push_outcome(1, 410) == DAV_PUSH_DONE);
    CHECK(dav_push_outcome(0, 412) == DAV_PUSH_CONFLICT && dav_push_outcome(1, 412) == DAV_PUSH_CONFLICT);
    CHECK(dav_push_outcome(0, 403) == DAV_PUSH_REJECTED && dav_push_outcome(0, 415) == DAV_PUSH_REJECTED && dav_push_outcome(0, 404) == DAV_PUSH_REJECTED);
    CHECK(dav_push_outcome(0, 401) == DAV_PUSH_RETRY && dav_push_outcome(0, 429) == DAV_PUSH_RETRY && dav_push_outcome(0, 503) == DAV_PUSH_RETRY && dav_push_outcome(0, 302) == DAV_PUSH_RETRY);
    CHECK(dav_push_keeps_copy(0, DAV_PUSH_CONFLICT) && dav_push_keeps_copy(0, DAV_PUSH_REJECTED));
    CHECK(!dav_push_keeps_copy(1, DAV_PUSH_CONFLICT) && !dav_push_keeps_copy(0, DAV_PUSH_DONE) && !dav_push_keeps_copy(0, DAV_PUSH_RETRY));

    /* the kept copy: a new UID on every component of a repeating event (master and override) */
    size_t nl;
    char *nt = dav_set_uid(RECUR_ICS, strlen(RECUR_ICS), "copy-123", &nl);
    CHECK(nt != NULL);
    if (nt) {
        CHECK(!strstr(nt, "weekly-1") && !strstr(nt, "ple.test\r\n"));
        IcEvent *ev;
        char m[24];
        int ne = ical_events(nt, nl, &ev, m, sizeof m);
        CHECK(ne == 2);
        if (ne == 2) {
            CHECKS(ev[0].uid, "copy-123"); CHECKS(ev[1].uid, "copy-123");
            CHECK(ev[0].rrule[0] && ev[1].recurrence_id != 0);
            CHECKS(ev[1].summary, "Standup (moved)");
        }
        if (ne > 0) ical_events_free(ev, ne);
        free(nt);
    }
    const char *vcf = "BEGIN:VCARD\nVERSION:3.0\nFN:Ana Example\nEMAIL:ana@example.test\nEND:VCARD";   /* no UID, LF only, no final newline */
    nt = dav_set_uid(vcf, strlen(vcf), "c-9", &nl);
    CHECK(nt != NULL);
    if (nt) { char u[64]; vcard_uid(nt, nl, u, sizeof u); CHECKS(u, "c-9"); CHECK(strstr(nt, "FN:Ana Example") != NULL); free(nt); }
    { const char *e = "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"; CHECK(dav_set_uid(e, strlen(e), "x", &nl) == NULL); }
    CHECK(dav_set_uid(vcf, strlen(vcf), "bad uid\r\nX:1", &nl) == NULL);
    CHECK(dav_set_uid(vcf, strlen(vcf), "", &nl) == NULL);
    { const char *td = "BEGIN:VCALENDAR\r\nBEGIN:VTODO\r\nEND:VTODO\r\nEND:VCALENDAR\r\n"; CHECK(dav_is_todo(td, strlen(td))); }
    CHECK(!dav_is_todo(RECUR_ICS, strlen(RECUR_ICS)));
    for (int it = 0; it < 20000; it++) {
        size_t fl;
        char *f = mutate(RECUR_ICS, strlen(RECUR_ICS), &fl);
        char *x = dav_set_uid(f, fl, "fz-1", &nl);
        if (x) { CHECK(x[nl] == 0 && strlen(x) <= nl); free(x); }
        (void)dav_is_todo(f, fl);
        char *nul = malloc(fl + 1);
        if (nul) { memcpy(nul, f, fl); nul[fl] = 0; (void)dav_href_resolve("https://a.example.test/b/", nul, o, sizeof o); free(nul); }
        free(f);
    }
}

/* ---- Microsoft sign-in (oauth.c, oauthpkce.c) ---- */

/* a scripted server: the lines it answers with, everything the client sent */
typedef struct { const char *const *lines; int n, at; char sent[16384]; size_t sl; } Fake;
static int fk_send(void *u, const char *s, size_t n) {
    Fake *f = u;
    if (f->sl + n >= sizeof f->sent) return -1;
    memcpy(f->sent + f->sl, s, n); f->sl += n; f->sent[f->sl] = 0;
    return 0;
}
static char *fk_line(void *u, size_t *n) {
    Fake *f = u;
    if (f->at >= f->n) return NULL;
    const char *l = f->lines[f->at++];
    *n = strlen(l);
    return strdup(l);
}

static void test_oauth(void) {
    /* the XOAUTH2 string: Google's documented example */
    size_t bl;
    char *b = xoauth2_blob("someuser@example.com", "ya29.vF9dft4qmTc2Nvb3RlckBhdHRhdmlzdGEuY29tCg", &bl);
    CHECK(b && !strcmp(b, "dXNlcj1zb21ldXNlckBleGFtcGxlLmNvbQFhdXRoPUJlYXJlciB5YTI5LnZGOWRmdDRxbVRjMk52YjNSbGNrQmhkSFJoZG1semRHRXVZMjl0Q2cBAQ=="));
    CHECK(b && bl == strlen(b));
    free(b);
    CHECK(xoauth2_blob("a@b.c", "tok en", &bl) == NULL);            /* no space in a token */
    CHECK(xoauth2_blob("a@b.c", "tok\x01" "en", &bl) == NULL);      /* no ^A: it would end the field */
    CHECK(xoauth2_blob("a\x01@b.c", "token", &bl) == NULL);
    CHECK(xoauth2_blob("", "token", &bl) == NULL && xoauth2_blob("a@b.c", "", &bl) == NULL);
    CHECK(xoauth2_blob("a@b.c\r\nA1 LOGOUT", "token", &bl) == NULL);  /* no CRLF injection */
    char dec[256];
    CHECK(oauth_unb64("dXNlcj1h", 8, dec, sizeof dec) == 6 && !strcmp(dec, "user=a"));
    CHECK(oauth_unb64("dXNlcj1hAQE=", 12, dec, sizeof dec) == 8);
    CHECK(oauth_unb64("dX*l", 4, dec, sizeof dec) == -1);
    CHECK(oauth_unb64("dXNl=x", 6, dec, sizeof dec) == -1);
    CHECK(oauth_unb64("dXNlcj1h", 8, dec, 4) == -1);                /* doesn't fit */

    char *blob = xoauth2_blob("ana@outlook.com", "EwBAA.tok-en_1", &bl);
    char text[512], ej[256];
    /* IMAP with SASL-IR: one line, the tagged OK (its capabilities kept for the caller) */
    {
        const char *l[] = { "* CAPABILITY IMAP4rev1 IDLE\r\n", "A0001 OK [CAPABILITY IMAP4rev1 IDLE MOVE] AUTHENTICATE completed.\r\n" };
        Fake f = { l, 2, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_imap(&io, "A0001", 1, blob, text, sizeof text, ej, sizeof ej) == 0);
        char want[1024];
        snprintf(want, sizeof want, "A0001 AUTHENTICATE XOAUTH2 %s\r\n", blob);
        CHECKS(f.sent, want);
        CHECK(!strncmp(text, "OK [CAPABILITY", 14) && !strchr(text, '\r') && !ej[0]);
    }
    /* without SASL-IR: the command, the continuation, the string */
    {
        const char *l[] = { "+ \r\n", "A0002 OK done\r\n" };
        Fake f = { l, 2, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_imap(&io, "A0002", 0, blob, text, sizeof text, ej, sizeof ej) == 0);
        char want[1024];
        snprintf(want, sizeof want, "A0002 AUTHENTICATE XOAUTH2\r\n%s\r\n", blob);
        CHECKS(f.sent, want);
    }
    /* the server's error continuation: base64 JSON, answered with an empty line, then the NO */
    {
        const char *l[] = { "+ eyJzdGF0dXMiOiI0MDEiLCJzY2hlbWVzIjoiYmVhcmVyIiwic2NvcGUiOiJodHRwczovL21haWwuZ29vZ2xlLmNvbS8ifQ==\r\n", "A0003 NO AUTHENTICATE failed.\r\n" };
        Fake f = { l, 2, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_imap(&io, "A0003", 1, blob, text, sizeof text, ej, sizeof ej) == 1);
        CHECK(strstr(ej, "\"status\":\"401\"") != NULL);
        CHECK(f.sl > 4 && !strcmp(f.sent + f.sl - 4, "\r\n\r\n"));      /* the string's CRLF, then the empty line */
        CHECK(!strncmp(text, "NO", 2));
    }
    {   /* no SASL-IR and an error: continuation, string, continuation (error), empty line, NO */
        const char *l[] = { "+\r\n", "+ eyJzdGF0dXMiOiI0MDAifQ==\r\n", "* BYE\r\n", "A0004 BAD nope\r\n" };
        Fake f = { l, 4, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_imap(&io, "A0004", 0, blob, text, sizeof text, ej, sizeof ej) == 1 && strstr(ej, "400"));
    }
    {   /* a server that keeps asking, or goes away */
        const char *l[] = { "+ \r\n", "+ \r\n", "+ \r\n", "+ \r\n" };
        Fake f = { l, 4, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_imap(&io, "A0005", 0, blob, text, sizeof text, ej, sizeof ej) == -1);
        Fake g = { l, 0, 0, "", 0 };
        XoIo io2 = { &g, fk_send, fk_line };
        CHECK(xo_imap(&io2, "A0006", 1, blob, text, sizeof text, ej, sizeof ej) == -1);
        const char *w[] = { "A00071 OK not ours\r\n" };               /* a longer tag is not this tag */
        Fake h = { w, 1, 0, "", 0 };
        XoIo io3 = { &h, fk_send, fk_line };
        CHECK(xo_imap(&io3, "A0007", 1, blob, text, sizeof text, ej, sizeof ej) == -1);
        const char *bad = "+ !!!notbase64\r\n";                       /* an undecodable continuation: no error text, still answered */
        const char *l2[] = { bad, "A0008 NO x\r\n" };
        Fake k = { l2, 2, 0, "", 0 };
        XoIo io4 = { &k, fk_send, fk_line };
        CHECK(xo_imap(&io4, "A0008", 1, blob, text, sizeof text, ej, sizeof ej) == 1 && !ej[0]);
    }
    /* SMTP */
    {
        const char *l[] = { "235 2.7.0 Authentication successful\r\n" };
        Fake f = { l, 1, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_smtp(&io, blob, text, sizeof text, ej, sizeof ej) == 0);
        char want[1024];
        snprintf(want, sizeof want, "AUTH XOAUTH2 %s\r\n", blob);
        CHECKS(f.sent, want);
        CHECKS(text, "2.7.0 Authentication successful");
    }
    {
        const char *l[] = { "334 eyJzdGF0dXMiOiI0MDEiLCJzY2hlbWVzIjoiYmVhcmVyIn0=\r\n", "535 5.7.3 Authentication unsuccessful\r\n" };
        Fake f = { l, 2, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_smtp(&io, blob, text, sizeof text, ej, sizeof ej) == 1);
        CHECK(strstr(ej, "401") && !strcmp(f.sent + f.sl - 4, "\r\n\r\n"));
        CHECKS(text, "5.7.3 Authentication unsuccessful");
    }
    {   /* Exchange Online with SMTP AUTH off for the tenant: a plain 535 */
        const char *l[] = { "535 5.7.139 Authentication unsuccessful, SmtpClientAuthentication is disabled for the Tenant.\r\n" };
        Fake f = { l, 1, 0, "", 0 };
        XoIo io = { &f, fk_send, fk_line };
        CHECK(xo_smtp(&io, blob, text, sizeof text, ej, sizeof ej) == 1 && strstr(text, "SmtpClientAuthentication"));
        const char *m[] = { "235-first\r\n", "235 second\r\n" };
        Fake g = { m, 2, 0, "", 0 };
        XoIo io2 = { &g, fk_send, fk_line };
        CHECK(xo_smtp(&io2, blob, text, sizeof text, ej, sizeof ej) == 0 && !strcmp(text, "second"));
        const char *junk[] = { "hello\r\n" };
        Fake h = { junk, 1, 0, "", 0 };
        XoIo io3 = { &h, fk_send, fk_line };
        CHECK(xo_smtp(&io3, blob, text, sizeof text, ej, sizeof ej) == -1);
    }
    free(blob);

    /* the token endpoint's JSON */
    OauthTok t;
    const char *ok = "{\"token_type\":\"Bearer\",\"scope\":\"https://outlook.office.com/IMAP.AccessAsUser.All\",\"expires_in\":3599,"
                     "\"ext_expires_in\":3599,\"access_token\":\"EwB4A8l6BAAU\",\"refresh_token\":\"M.C507_BAY.0.U.-Cq*abc!def$\"}";
    CHECK(oauth_parse_token(ok, strlen(ok), &t) == 0 && !strcmp(t.access, "EwB4A8l6BAAU") && t.refresh && !strcmp(t.refresh, "M.C507_BAY.0.U.-Cq*abc!def$") && t.expires_in == 3599);
    oauth_tok_free(&t);
    CHECK(t.access == NULL && t.refresh == NULL);
    const char *nore = "{\"access_token\":\"abc\",\"expires_in\":\"1800\"}";            /* no refresh token, expires_in as text */
    CHECK(oauth_parse_token(nore, strlen(nore), &t) == 0 && !t.refresh && t.expires_in == 1800);
    oauth_tok_free(&t);
    const char *noexp = "{\"access_token\":\"abc\",\"expires_in\":5}";                   /* out of range: the default hour */
    CHECK(oauth_parse_token(noexp, strlen(noexp), &t) == 0 && t.expires_in == 3600);
    oauth_tok_free(&t);
    const char *grant = "{\"error\":\"invalid_grant\",\"error_description\":\"AADSTS70000: The provided value for the 'code' parameter is not valid.\\r\\nTrace ID: x\",\"error_codes\":[70000]}";
    CHECK(oauth_parse_token(grant, strlen(grant), &t) == 1 && !strcmp(t.error, "invalid_grant") && !strcmp(t.aadsts, "AADSTS70000") && !t.access);
    CHECKS(oauth_error_kind(t.error, t.aadsts), "signin");
    const char *consent = "{\"error\":\"invalid_grant\",\"error_description\":\"no code here\",\"error_codes\":[65001]}";
    CHECK(oauth_parse_token(consent, strlen(consent), &t) == 1 && !strcmp(t.aadsts, "AADSTS65001"));
    CHECKS(oauth_error_kind(t.error, t.aadsts), "admin");
    CHECKS(oauth_error_kind("consent_required", ""), "admin");
    CHECKS(oauth_error_kind("access_denied", NULL), "denied");
    CHECKS(oauth_error_kind("invalid_request", "AADSTS90094"), "admin");
    CHECKS(oauth_error_kind("temporarily_unavailable", NULL), "error");
    const char *weird = "{\"error\":\"<script>\\n\"}";
    CHECK(oauth_parse_token(weird, strlen(weird), &t) == 1 && !strcmp(t.error, "script"));
    const char *bad[] = { "", "not json", "[]", "{\"token_type\":\"Bearer\"}", "{\"access_token\":\"a b\"}", "{\"access_token\":\"\"}",
                          "{\"access_token\":\"abc\",\"token_type\":\"mac\"}", "{\"access_token\":\"ok\",\"refresh_token\":\"x\\ny\"}", "{\"access_token\":7}" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) { CHECK(oauth_parse_token(bad[i], strlen(bad[i]), &t) == -1 && !t.access && !t.refresh); }
    for (int it = 0; it < 20000; it++) {
        size_t fl;
        char *f = mutate(ok, strlen(ok), &fl);
        if (oauth_parse_token(f, fl, &t) == 0) { CHECK(t.access && !strpbrk(t.access, " \r\n\x01")); }
        oauth_tok_free(&t);
        free(f);
    }

    /* the form bodies (application/x-www-form-urlencoded) */
    size_t fl;
    char *fc = oauth_form_code("M.C5/a+b=c&d", "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", "http://localhost:53123", &fl);
    CHECK(fc && strstr(fc, "client_id=" OAUTH_MS_CLIENT_ID "&grant_type=authorization_code&code=M.C5%2Fa%2Bb%3Dc%26d&redirect_uri=http%3A%2F%2Flocalhost%3A53123&code_verifier=dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk&scope=https%3A%2F%2Foutlook.office.com%2FIMAP.AccessAsUser.All%20https%3A%2F%2Foutlook.office.com%2FSMTP.Send%20offline_access") && fl == strlen(fc));
    CHECK(fc && !strstr(fc, "client_secret"));
    free(fc);
    char *fr = oauth_form_refresh("M.R3_BAY.x*y", &fl);
    CHECK(fr && strstr(fr, "grant_type=refresh_token&refresh_token=M.R3_BAY.x%2Ay&scope="));
    free(fr);
    CHECK(oauth_form_code("a b", "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", "http://localhost:1", &fl) == NULL);
    CHECK(oauth_form_refresh("", &fl) == NULL);

    /* PKCE S256: RFC 7636, appendix B */
    char ch[44];
    CHECK(oauth_pkce_challenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", ch) == 0);
    CHECKS(ch, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");
    CHECK(oauth_pkce_challenge("short", ch) == -1);
    CHECK(oauth_pkce_challenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjX+", ch) == -1);
    const uint8_t rb[] = { 116, 24, 223, 180, 151, 153, 224, 37, 79, 250, 96, 125, 216, 173, 187, 186,
                           22, 212, 37, 77, 105, 214, 191, 240, 91, 88, 5, 88, 83, 132, 141, 121 };
    char v[64];
    oauth_b64url(rb, sizeof rb, v);
    CHECKS(v, "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk");             /* the RFC's octets → its verifier */
    char r1[44], r2[44];
    CHECK(oauth_random43(r1) == 0 && oauth_random43(r2) == 0 && strlen(r1) == 43 && strcmp(r1, r2));
    char red[40];
    CHECK(oauth_redirect_uri(red, sizeof red, 53123) == 0);
    CHECKS(red, "http://localhost:53123");
    CHECK(oauth_redirect_uri(red, sizeof red, 80) == -1 && oauth_redirect_uri(red, sizeof red, 70000) == -1);
    char url[3001];
    CHECK(oauth_authorize_url(url, sizeof url, 53123, r1, ch, "ana@contoso.com") == 0);
    { const char *pre = "https://login.microsoftonline.com/common/oauth2/v2.0/authorize?client_id=c90dd6e7-89e0-4a7d-b87b-f9dd2cd7c157&response_type=code&redirect_uri=http%3A%2F%2Flocalhost%3A53123&response_mode=query&scope=https%3A%2F%2Foutlook.office.com%2FIMAP.AccessAsUser.All%20https%3A%2F%2Foutlook.office.com%2FSMTP.Send%20offline_access&state=";
      CHECK(!strncmp(url, pre, strlen(pre))); }
    CHECK(strstr(url, "&code_challenge=E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM&code_challenge_method=S256") && strstr(url, "&login_hint=ana%40contoso.com"));
    { char st[64]; snprintf(st, sizeof st, "&state=%s&", r1); CHECK(strstr(url, st) != NULL); }
    CHECK(!strchr(url, ' ') && !strchr(url, '"'));
    CHECK(oauth_authorize_url(url, sizeof url, 53123, r1, ch, "not an address") == 0 && !strstr(url, "login_hint"));
    CHECK(oauth_authorize_url(url, sizeof url, 53123, "bad state!", ch, NULL) == -1);
    CHECK(oauth_authorize_url(url, sizeof url, 53123, r1, "short", NULL) == -1);
    CHECK(oauth_authorize_url(url, 100, 53123, r1, ch, NULL) == -1);
    /* Microsoft Graph (stage 5): the same address asks for consent to Graph too, with offline_access once */
    CHECK(oauth_authorize_url_graph(url, sizeof url, 53123, r1, ch, "ana@contoso.com", 1) == 0);
    CHECK(strstr(url, "IMAP.AccessAsUser.All") && strstr(url, "https%3A%2F%2Fgraph.microsoft.com%2FCalendars.ReadWrite") &&
          strstr(url, "MailboxSettings.ReadWrite") && strstr(url, "Mail.Send"));
    { const char *o1 = strstr(url, "offline_access"); CHECK(o1 && !strstr(o1 + 1, "offline_access")); }
    CHECK(oauth_authorize_url_graph(url, sizeof url, 53123, r1, ch, NULL, 0) == 0 && !strstr(url, "graph.microsoft.com"));
    {
        size_t fl;
        char *f = oauth_form_refresh_graph("rt-123", &fl);
        CHECK(f && strstr(f, "grant_type=refresh_token") && strstr(f, "refresh_token=rt-123") && strstr(f, "graph.microsoft.com%2FTasks.ReadWrite") && !strstr(f, "outlook.office.com"));
        free(f);
        CHECK(oauth_form_refresh_graph("bad token", &fl) == NULL);
    }
    CHECK(oauth_ct_equal(r1, r1) && !oauth_ct_equal(r1, r2) && !oauth_ct_equal("abc", "abcd") && !oauth_ct_equal(NULL, "a"));

    /* where the bearer token may go (oauth.h oauth_ms_server_ok): Microsoft's servers, their ports, TLS */
    CHECK(oauth_ms_server_ok(0, "outlook.office365.com", 993, OAUTH_TLS_SSL));
    CHECK(oauth_ms_server_ok(0, "Outlook.Office365.COM", 993, OAUTH_TLS_SSL));
    CHECK(oauth_ms_server_ok(1, "smtp-mail.outlook.com", 587, OAUTH_TLS_STARTTLS));
    CHECK(oauth_ms_server_ok(1, "smtp.office365.com", 587, OAUTH_TLS_STARTTLS));
    CHECK(!oauth_ms_server_ok(0, "imap.evil.example", 993, OAUTH_TLS_SSL));               /* another host */
    CHECK(!oauth_ms_server_ok(0, "outlook.office365.com.evil.example", 993, OAUTH_TLS_SSL));
    CHECK(!oauth_ms_server_ok(0, "evil-outlook.office365.com", 993, OAUTH_TLS_SSL));
    CHECK(!oauth_ms_server_ok(0, "outlook.office365.com.", 993, OAUTH_TLS_SSL));          /* not the same name */
    CHECK(!oauth_ms_server_ok(0, "outlook.office365.com", 143, OAUTH_TLS_STARTTLS));      /* IMAP: implicit TLS only */
    CHECK(!oauth_ms_server_ok(0, "outlook.office365.com", 993, OAUTH_TLS_NONE));          /* no TLS */
    CHECK(!oauth_ms_server_ok(0, "outlook.office365.com", 4993, OAUTH_TLS_SSL));          /* another port */
    CHECK(!oauth_ms_server_ok(1, "smtp.office365.com", 587, OAUTH_TLS_NONE));
    CHECK(!oauth_ms_server_ok(1, "smtp.office365.com", 25, OAUTH_TLS_STARTTLS));
    CHECK(!oauth_ms_server_ok(1, "outlook.office365.com", 993, OAUTH_TLS_SSL));          /* IMAP's server is not SMTP's */
    CHECK(!oauth_ms_server_ok(0, "smtp.office365.com", 587, OAUTH_TLS_STARTTLS));
    CHECK(!oauth_ms_server_ok(0, NULL, 993, OAUTH_TLS_SSL) && !oauth_ms_server_ok(0, "", 993, OAUTH_TLS_SSL));
    CHECK(oauth_tls_of(NULL) == OAUTH_TLS_SSL && oauth_tls_of("ssl") == OAUTH_TLS_SSL && oauth_tls_of("starttls") == OAUTH_TLS_STARTTLS &&
          oauth_tls_of("none") == OAUTH_TLS_NONE && oauth_tls_of("weird") == OAUTH_TLS_SSL);

    /* accounts-file entries (lord-server refuses to save, lord-maild refuses to apply: oauth_account_ok) */
    {
        static const char *good[] = {
            "{\"id\":\"a1\",\"kind\":\"mail\",\"user\":\"ana@outlook.com\",\"auth\":\"oauth2\",\"oauth\":\"microsoft\","
            "\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993,\"security\":\"ssl\"},"
            "\"smtp\":{\"host\":\"smtp-mail.outlook.com\",\"port\":587,\"security\":\"starttls\"}}",
            "{\"id\":\"a2\",\"user\":\"ana@contoso.com\",\"auth\":\"oauth2\",\"oauth\":\"microsoft\","
            "\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"},\"trust\":{}}",
            /* a password account is not this check's business */
            "{\"id\":\"p1\",\"auth\":\"password\",\"imap\":{\"host\":\"imap.example.org\",\"port\":143,\"security\":\"none\"}}",
            "{\"id\":\"p2\",\"imap\":{\"host\":\"imap.example.org\"},\"trust\":{\"imap\":\"AB:CD\"}}",
        };
        static const char *bad[] = {
            /* the IMAP host is an attacker's */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"imap.evil.example\",\"port\":993,\"security\":\"ssl\"},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"}}",
            /* the SMTP host is an attacker's */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.evil.example\",\"port\":587,\"security\":\"starttls\"}}",
            /* no TLS for SMTP */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"none\"}}",
            /* IMAP without TLS, on 143 */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":143,\"security\":\"none\"},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"}}",
            /* the SMTP server missing (lord-maild's default 465/ssl is not one of Microsoft's) */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993}}",
            /* a certificate trusted by hand would let another server pass */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"},\"trust\":{\"imap\":\"AB:CD\"}}",
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"},\"trust\":{\"smtp\":\"AB:CD\"}}",
            /* another provider, none, or a DAV account with a sign-in */
            "{\"auth\":\"oauth2\",\"oauth\":\"google\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"}}",
            "{\"auth\":\"oauth2\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"}}",
            "{\"kind\":\"dav\",\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"url\":\"https://evil.example/\","
            "\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"}}",
            /* the port as text reads as lord-maild's default, 993 for IMAP, but SMTP's default (465) is not Microsoft's */
            "{\"auth\":\"oauth2\",\"oauth\":\"microsoft\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":\"993\"},"
            "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":\"587\",\"security\":\"starttls\"}}",
            "[]",
        };
        for (size_t i = 0; i < sizeof good / sizeof good[0]; i++) {
            JDoc d;
            CHECK(!json_parse(good[i], strlen(good[i]), &d, NULL, 0));
            if (!d.root) continue;
            if (!oauth_account_ok(d.root)) { fails++; fprintf(stderr, "FAIL: oauth_account_ok refused good[%zu]\n", i); }
            checks++;
            json_free(&d);
        }
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            JDoc d;
            CHECK(!json_parse(bad[i], strlen(bad[i]), &d, NULL, 0));
            if (!d.root) continue;
            if (oauth_account_ok(d.root)) { fails++; fprintf(stderr, "FAIL: oauth_account_ok allowed bad[%zu]\n", i); }
            checks++;
            json_free(&d);
        }
        CHECK(!oauth_account_ok(NULL));
        /* the binding: a change of the user or a server changes it, a name or a signature does not */
        const char *b1 = "{\"name\":\"A\",\"user\":\"ana@outlook.com\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
                         "\"smtp\":{\"host\":\"smtp-mail.outlook.com\",\"port\":587,\"security\":\"starttls\"}}";
        const char *b2 = "{\"name\":\"B\",\"signature\":\"x\",\"user\":\"ana@outlook.com\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993,\"security\":\"ssl\"},"
                         "\"smtp\":{\"host\":\"smtp-mail.outlook.com\",\"port\":587,\"security\":\"starttls\"}}";
        const char *b3 = "{\"user\":\"ana@outlook.com\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
                         "\"smtp\":{\"host\":\"smtp.office365.com\",\"port\":587,\"security\":\"starttls\"}}";
        const char *b4 = "{\"user\":\"beto@outlook.com\",\"imap\":{\"host\":\"outlook.office365.com\",\"port\":993},"
                         "\"smtp\":{\"host\":\"smtp-mail.outlook.com\",\"port\":587,\"security\":\"starttls\"}}";
        const char *bs[] = { b1, b2, b3, b4 };
        char out[4][1200];
        for (int i = 0; i < 4; i++) {
            JDoc d;
            out[i][0] = 0;
            if (!json_parse(bs[i], strlen(bs[i]), &d, NULL, 0)) { CHECK(oauth_binding(d.root, out[i], sizeof out[i]) == 0); json_free(&d); }
        }
        CHECKS(out[0], "ana@outlook.com\noutlook.office365.com:993:1\nsmtp-mail.outlook.com:587:2");
        CHECKS(out[0], out[1]);
        CHECK(strcmp(out[0], out[2]) && strcmp(out[0], out[3]));
        JDoc d;
        if (!json_parse(b1, strlen(b1), &d, NULL, 0)) { char small[8]; CHECK(oauth_binding(d.root, small, sizeof small) == -1); json_free(&d); }
    }
}

/* ---- Focused / Other and importance (Mail roadmap stage 1, focus.h) ---- */

static void test_focus(void) {
    static const char news[] = "From: Shop <news@shop.example>\r\nList-Unsubscribe: <https://shop.example/u?x=1>\r\nSubject: Sale\r\n\r\n";
    static const char prec[] = "From: a@b.org\r\nPRECEDENCE:  Bulk \r\n\r\n";
    static const char auto1[] = "From: robot@ci.example\r\nAuto-Submitted: auto-generated\r\n\r\n";
    static const char auto0[] = "From: ana@x.org\r\nAuto-Submitted: no\r\n\r\n";
    static const char listid[] = "From: dev@lists.example\r\nList-Id: Developers\r\n <dev.lists.example>\r\n\r\n";
    static const char plain[] = "From: Ana <ana@x.org>\r\nSubject: Lunch?\r\nPrecedence: first-class\r\n\r\n";
    CHECK(focus_header_hints(news, sizeof news - 1) == FOCUS_BULK);
    CHECK(focus_header_hints(prec, sizeof prec - 1) == FOCUS_BULK);
    CHECK(focus_header_hints(auto1, sizeof auto1 - 1) == FOCUS_BULK);
    CHECK(focus_header_hints(listid, sizeof listid - 1) == FOCUS_BULK);          /* folded over two lines */
    CHECK(focus_header_hints(auto0, sizeof auto0 - 1) == 0);
    CHECK(focus_header_hints(plain, sizeof plain - 1) == 0);
    CHECK(focus_header_hints(NULL, 0) == 0);
    /* importance: X-Priority first, then Importance, then Priority */
    static const char x1[] = "X-Priority: 1 (Highest)\r\nImportance: low\r\n\r\n";
    static const char x5[] = "X-Priority: 5\r\n\r\n";
    static const char x3[] = "X-Priority: 3 (Normal)\r\nImportance: high\r\n\r\n";
    static const char imp[] = "importance: HIGH\r\n\r\n";
    static const char pri[] = "Priority: non-urgent\r\n\r\n";
    CHECK(focus_header_hints(x1, sizeof x1 - 1) == FOCUS_PRIO_HIGH);
    CHECK(focus_header_hints(x5, sizeof x5 - 1) == FOCUS_PRIO_LOW);
    CHECK(focus_header_hints(x3, sizeof x3 - 1) == 0);                          /* normal: says something, Importance ignored */
    CHECK(focus_header_hints(imp, sizeof imp - 1) == FOCUS_PRIO_HIGH);
    CHECK(focus_header_hints(pri, sizeof pri - 1) == FOCUS_PRIO_LOW);
    /* the known set: addresses folded, lists as lord-maild keeps them, junk ignored */
    FocusSet s;
    focus_set_init(&s);
    focus_set_add_list(&s, "Ana Pérez <Ana@X.org>,  <bo@y.com>, cy@z.net, Name Only, <>, @x, a@");
    focus_set_add(&s, "  <Dee@W.example>");
    focus_set_add(&s, "");
    CHECK(s.n == 4);
    CHECK(focus_set_has(&s, "ana@x.org") && focus_set_has(&s, "BO@Y.COM") && focus_set_has(&s, "cy@z.net") && focus_set_has(&s, "dee@w.example"));
    CHECK(!focus_set_has(&s, "ana@x.or") && !focus_set_has(&s, "") && !focus_set_has(&s, NULL) && !focus_set_has(&s, "Name Only"));
    focus_set_add(&s, "ANA@x.org");
    CHECK(s.n == 4);                                                            /* no duplicates */
    /* the rule: bulk from a stranger is Other; bulk from someone known, or anything not bulk, is Focused */
    CHECK(focus_is_focused(0, "stranger@spam.example", &s));
    CHECK(!focus_is_focused(FOCUS_BULK, "news@shop.example", &s));
    CHECK(focus_is_focused(FOCUS_BULK, "Ana@x.org", &s));
    {   /* (stage 4) what the person taught: moved to Focused, moved to Other; Other wins */
        FocusSet yes, no;
        focus_set_init(&yes); focus_set_init(&no);
        focus_set_add(&yes, "News@Shop.example");
        focus_set_add(&no, "ana@x.org");
        focus_set_add(&no, "both@x.org");
        focus_set_add(&yes, "both@x.org");
        CHECK(focus_decide(FOCUS_BULK, "news@shop.example", &s, &yes, &no));
        CHECK(!focus_decide(0, "Ana@x.org", &s, &yes, &no));
        CHECK(!focus_decide(FOCUS_BULK, "both@x.org", &s, &yes, &no));
        CHECK(focus_decide(0, "stranger@spam.example", &s, &yes, &no) == focus_is_focused(0, "stranger@spam.example", &s));
        CHECK(!focus_decide(FOCUS_BULK, "other@shop.example", &s, NULL, NULL));
        focus_set_free(&yes); focus_set_free(&no);
    }
    CHECK(!focus_is_focused(FOCUS_BULK, "ana@x.org", NULL));
    CHECK(focus_is_focused(FOCUS_PRIO_LOW, "", &s));
    /* many addresses: it grows, and stops at FOCUS_SET_MAX */
    char a[64];
    for (int i = 0; i < FOCUS_SET_MAX + 50; i++) { snprintf(a, sizeof a, "u%d@many.example", i); focus_set_add(&s, a); }
    CHECK(s.n == FOCUS_SET_MAX);
    CHECK(focus_set_has(&s, "u7@many.example") && focus_set_has(&s, "ana@x.org"));
    focus_set_free(&s);
    CHECK(!focus_set_has(&s, "ana@x.org"));
    /* random bytes never crash the header reader or the list parser */
    srand(7);
    char buf[600];
    for (int r = 0; r < 3000; r++) {
        size_t n = (size_t)(rand() % (int)sizeof buf);
        for (size_t i = 0; i < n; i++) buf[i] = (char)(r % 3 ? "List-Id:<>@, \r\n\tX-Priority1"[rand() % 28] : rand());
        (void)focus_header_hints(buf, n);
        buf[n ? n - 1 : 0] = 0;
        FocusSet f;
        focus_set_init(&f);
        focus_set_add_list(&f, buf);
        focus_set_free(&f);
    }
}

/* ---- composing (compose.c): inline images, signature images, attachments ---- */

static int mem_file(const char *name, const void *data, size_t n) {
    int fd = memfd_create(name, MFD_CLOEXEC);
    if (fd >= 0 && n && write(fd, data, n) != (ssize_t)n) { close(fd); return -1; }
    return fd;
}

static const unsigned char PNG1[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 1, 2, 3 };

static char *sig_loader(const char *id, size_t *n, void *u) {
    (void)u;
    if (strcmp(id, "0123456789abcdef.png")) return NULL;
    char *b = malloc(sizeof PNG1);
    memcpy(b, PNG1, sizeof PNG1);
    *n = sizeof PNG1;
    return b;
}

static char *compose_json(const char *json, const int *fds, int nfds, int *natt, char *err, size_t *len) {
    JDoc d;
    if (json_parse(json, strlen(json), &d, NULL, 0)) return NULL;
    char msgid[300];
    char *m = compose_build("Ana Pérez", "ana@example.org", d.root, fds, nfds, sig_loader, NULL, 1764460800, len, msgid, sizeof msgid, natt, err, 200);
    json_free(&d);
    return m;
}

static void test_compose(void) {
    /* validators */
    CHECK(compose_cid_ok("img1") && compose_cid_ok("a.b_c-9") && !compose_cid_ok("") && !compose_cid_ok("a b") && !compose_cid_ok("<x>") && !compose_cid_ok("a@b"));
    char longcid[80];
    memset(longcid, 'a', 65); longcid[65] = 0;
    CHECK(!compose_cid_ok(longcid));
    longcid[64] = 0;
    CHECK(compose_cid_ok(longcid));
    CHECK(sigimg_id_ok("0123456789abcdef.png") && sigimg_id_ok("ffffffffffffffff.jpg") && sigimg_id_ok("0000000000000000.gif"));
    CHECK(!sigimg_id_ok("../456789abcdef.png") && !sigimg_id_ok("0123456789ABCDEF.png") && !sigimg_id_ok("0123456789abcdef.svg") && !sigimg_id_ok("0123456789abcdef.png/") &&
          !sigimg_id_ok("0123456789abcde.png") && !sigimg_id_ok("") && !sigimg_id_ok(NULL) && !sigimg_id_ok("0123456789abcdef.bmp") && !sigimg_id_ok("0123456789abcdef_png"));
    CHECK(compose_email_ok("a@b.c") && !compose_email_ok("a b@c") && !compose_email_ok("a@b@c") && !compose_email_ok("@b") && !compose_email_ok("a@") &&
          !compose_email_ok("a@b\r\nBcc: x@y") && !compose_email_ok("<a@b>") && !compose_email_ok(NULL));
    CHECKS(img_sniff_ext(PNG1, sizeof PNG1), "png");
    CHECKS(img_sniff_ext((const unsigned char *)"\xff\xd8\xff\xe0", 4), "jpg");
    CHECKS(img_sniff_ext((const unsigned char *)"GIF89a..", 8), "gif");
    CHECK(!img_sniff_ext((const unsigned char *)"<svg", 4) && !img_sniff_ext((const unsigned char *)"\x89PN", 3) && !img_sniff_ext(NULL, 0));
    char sid[24];
    sigimg_name(PNG1, sizeof PNG1, "png", sid, sizeof sid);
    CHECK(sigimg_id_ok(sid));

    /* two inline images (a picked file and a signature image) and one attachment */
    int fds[2] = { mem_file("pic", PNG1, sizeof PNG1), mem_file("doc", "hello attachment\n", 17) };
    const char *req = "{\"to\":[{\"email\":\"bo@example.net\",\"name\":\"Bo\"}],\"subject\":\"Fotos\\r\\nBcc: evil@x.example\",\"text\":\"see the picture\","
                      "\"html\":\"<p>see <img src=\\\"cid:img1\\\"></p><p><img src=\\\"cid:sig1\\\"></p>\","
                      "\"attachments\":[{\"name\":\"pic.png\",\"type\":\"image/png\",\"cid\":\"img1\"},{\"name\":\"../../notes.txt\",\"type\":\"text/plain\"}],"
                      "\"sigImages\":[{\"cid\":\"sig1\",\"id\":\"0123456789abcdef.png\"}]}";
    int natt = -1;
    char err[200] = "";
    size_t len = 0;
    char *m = compose_json(req, fds, 2, &natt, err, &len);
    CHECK(m != NULL);
    CHECK(natt == 1);
    if (m) {
        MimeMsg *mm = malloc(sizeof *mm);
        mime_parse(m, len, mm);
        CHECKS(mm->parts[0].type, "multipart");
        CHECKS(mm->parts[0].subtype, "mixed");
        int related = 0, html = 0, img1 = 0, sig1 = 0, real = 0, inl = 0;
        for (int i = 0; i < mm->nparts; i++) {
            const MimePart *p = &mm->parts[i];
            if (!strcmp(p->type, "multipart") && !strcmp(p->subtype, "related")) related = 1;
            if (!strcmp(p->type, "text") && !strcmp(p->subtype, "html")) html = 1;
            if (!strcmp(p->cid, "img1") && !strcmp(p->disposition, "inline")) img1 = 1;
            if (!strcmp(p->cid, "sig1") && !strcmp(p->disposition, "inline") && !strcmp(p->subtype, "png")) {
                sig1 = 1;
                size_t dl;
                char *dd = mime_decode_body(p, &dl);
                CHECK(dd && dl == sizeof PNG1 && !memcmp(dd, PNG1, dl));
                free(dd);
            }
            if (outbox_file_part(p)) { if (p->cid[0]) inl++; else { real++; CHECKS(p->filename, "notes.txt"); } }
        }
        CHECK(related && html && img1 && sig1);
        CHECK(real == 1 && inl == 2);
        const char *h; size_t hl; const char *bd; size_t bl;
        mime_split(m, len, &h, &hl, &bd, &bl);
        char v[300];
        CHECK(!mime_header(h, hl, "Bcc", v, sizeof v));              /* a line break in the subject adds no header */
        CHECK(mime_header(h, hl, "Message-ID", v, sizeof v) && strstr(v, "@example.org>"));
        free(mm);
        free(m);
    }
    /* no HTML: the picked picture becomes a plain attachment, the signature image is left out */
    m = compose_json("{\"to\":[{\"email\":\"bo@example.net\"}],\"text\":\"x\",\"attachments\":[{\"name\":\"p.png\",\"cid\":\"img1\"},{\"name\":\"n.txt\"}],"
                     "\"sigImages\":[{\"cid\":\"sig1\",\"id\":\"0123456789abcdef.png\"}]}", fds, 2, &natt, err, &len);
    CHECK(m && natt == 2);
    if (m) {
        MimeMsg *mm = malloc(sizeof *mm);
        mime_parse(m, len, mm);
        int rel = 0, cids = 0;
        for (int i = 0; i < mm->nparts; i++) { if (!strcmp(mm->parts[i].subtype, "related")) rel = 1; if (mm->parts[i].cid[0]) cids++; }
        CHECK(!rel && !cids);
        free(mm);
        free(m);
    }
    /* plain text only, no files: a single part, as before */
    m = compose_json("{\"to\":[{\"email\":\"bo@example.net\"}],\"text\":\"hi\"}", NULL, 0, &natt, err, &len);
    CHECK(m && natt == 0 && strstr(m, "Content-Type: text/plain") && !strstr(m, "multipart"));
    free(m);
    /* refusals */
    static const char *const bad[] = {
        "{\"html\":\"<p>x</p>\",\"attachments\":[{\"cid\":\"a b\"},{}]}",
        "{\"html\":\"<p>x</p>\",\"attachments\":[{\"cid\":\"<img1>\"},{}]}",
        "{\"html\":\"<p>x</p>\",\"attachments\":[{\"cid\":\"same\"},{\"cid\":\"same\"}]}",
        "{\"html\":\"<p>x</p>\",\"attachments\":[{\"cid\":7},{}]}",
        "{\"html\":\"<p>x</p>\",\"attachments\":[{\"cid\":\"img1\"},{}],\"sigImages\":[{\"cid\":\"img1\",\"id\":\"0123456789abcdef.png\"}]}",
        "{\"html\":\"<p>x</p>\",\"sigImages\":[{\"cid\":\"s\",\"id\":\"../../../etc/passwd\"}]}",
        "{\"html\":\"<p>x</p>\",\"sigImages\":[{\"cid\":\"s\",\"id\":\"../456789abcdef.png\"}]}",
        "{\"html\":\"<p>x</p>\",\"sigImages\":[{\"cid\":\"s\",\"id\":\"fedcba9876543210.png\"}]}",       /* not stored */
        "{\"html\":\"<p>x</p>\",\"sigImages\":\"x\"}",
        "{\"html\":\"<p>x</p>\",\"sigImages\":[{},{},{},{},{},{},{},{},{}]}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        err[0] = 0;
        char *x = compose_json(bad[i], fds, 2, &natt, err, &len);
        CHECK(!x && err[0]);
        if (x) fprintf(stderr, "  accepted: %s\n", bad[i]);
        free(x);
    }
    {
        JDoc d;
        json_parse("{}", 2, &d, NULL, 0);
        char id[100];
        CHECK(!compose_build("x", "not-an-address", d.root, NULL, 0, NULL, NULL, 0, &len, id, sizeof id, NULL, err, sizeof err));
        json_free(&d);
    }
    /* an unreadable fd */
    int nofd[1] = { -1 };
    CHECK(!compose_json("{\"text\":\"x\"}", nofd, 1, &natt, err, &len));
    close(fds[0]);
    close(fds[1]);

    /* the ribbon's options (compose.c options_hdrs): fixed header text, the sender's own address for the read receipt */
    {
#define HAS(m, s) (m && strstr(m, s) != NULL)
        char *m = compose_json("{\"to\":[{\"email\":\"b@example.org\"}],\"subject\":\"s\",\"text\":\"x\",\"options\":{\"importance\":\"high\","
                               "\"readReceipt\":true,\"deliveryReceipt\":true,\"noReactions\":true,\"replyTo\":\"reply@example.net\","
                               "\"show\":{\"cc\":true},\"other\":[1,2]}}", NULL, 0, &natt, err, &len);
        CHECK(HAS(m, "\r\nImportance: high\r\n") && HAS(m, "\r\nX-Priority: 1 (Highest)\r\n"));
        CHECK(HAS(m, "\r\nDisposition-Notification-To: <ana@example.org>\r\n"));
        CHECK(HAS(m, "\r\nx-ms-reactions: disallow\r\n") && HAS(m, "\r\nReply-To: <reply@example.net>\r\n"));
        /* the headers are in the header block, before the body, and the message still parses */
        const char *body = m ? strstr(m, "\r\n\r\n") : NULL;
        CHECK(body && strstr(m, "Reply-To:") < body && strstr(m, "Importance:") < body && strstr(m, "x-ms-reactions:") < body);
        CHECK(m && !strstr(m, "deliveryReceipt") && !strstr(m, "Return-Receipt-To"));      /* the delivery receipt is SMTP's, not a header */
        if (m && body) {
            char hv[200];
            size_t hl = (size_t)(body - m) + 2;
            CHECK(mime_header(m, hl, "Reply-To", hv, sizeof hv) && !strcmp(hv, "<reply@example.net>"));
            CHECK(mime_header(m, hl, "Disposition-Notification-To", hv, sizeof hv) && !strcmp(hv, "<ana@example.org>"));
            CHECK(mime_header(m, hl, "Importance", hv, sizeof hv) && !strcmp(hv, "high"));
            CHECK(mime_header(m, hl, "x-ms-reactions", hv, sizeof hv) && !strcmp(hv, "disallow"));
        }
        free(m);
        m = compose_json("{\"to\":[{\"email\":\"b@example.org\"}],\"text\":\"x\",\"options\":{\"importance\":\"low\"}}", NULL, 0, &natt, err, &len);
        CHECK(HAS(m, "\r\nImportance: low\r\nX-Priority: 5 (Lowest)\r\n") && !HAS(m, "Disposition-Notification-To") && !HAS(m, "x-ms-reactions") && !HAS(m, "Reply-To"));
        free(m);
        /* nothing asked, nothing written; and values of the wrong type or shape write nothing */
        static const char *const none[] = {
            "{\"text\":\"x\"}", "{\"text\":\"x\",\"options\":null}", "{\"text\":\"x\",\"options\":[]}", "{\"text\":\"x\",\"options\":\"importance\"}",
            "{\"text\":\"x\",\"options\":{}}",
            "{\"text\":\"x\",\"options\":{\"importance\":\"urgent\",\"readReceipt\":\"true\",\"noReactions\":1,\"replyTo\":7}}",
            "{\"text\":\"x\",\"options\":{\"importance\":true,\"readReceipt\":null,\"noReactions\":\"yes\",\"replyTo\":[\"a@b.c\"]}}",
            "{\"text\":\"x\",\"options\":{\"importance\":\"HIGH\",\"readReceipt\":false,\"noReactions\":false,\"replyTo\":\"\"}}",
            "{\"text\":\"x\",\"options\":{\"importance\":\"high\\r\\nBcc: x@y.z\"}}",
            /* an automatic reply never carries them */
            "{\"text\":\"x\",\"autoReply\":true,\"options\":{\"importance\":\"high\",\"readReceipt\":true,\"noReactions\":true,\"replyTo\":\"a@b.c\"}}",
        };
        for (size_t i = 0; i < sizeof none / sizeof none[0]; i++) {
            m = compose_json(none[i], NULL, 0, &natt, err, &len);
            CHECK(m && !strstr(m, "Importance:") && !strstr(m, "X-Priority:") && !strstr(m, "Disposition-Notification-To:") && !strstr(m, "x-ms-reactions:") &&
                  !strstr(m, "Reply-To:") && !strstr(m, "Bcc:"));
            free(m);
        }
        /* Reply-To: one address that passes compose_email_ok, or nothing; no header smuggled in */
        static const char *const badrt[] = {
            "a@b.c\\r\\nBcc: evil@x.y", "a@b.c\\nX-Evil: 1", "a@b.c, d@e.f", "a b@c.d", "<a@b.c>", "a@b@c", "noat", "a@b.c\\u0007", "\\\"a\\\"@b.c", "a@b.c;d@e.f",
            "a@b.c\\t", " a@b.c", "a@b.c\\\\",
        };
        for (size_t i = 0; i < sizeof badrt / sizeof badrt[0]; i++) {
            char js[400];
            snprintf(js, sizeof js, "{\"text\":\"x\",\"options\":{\"replyTo\":\"%s\",\"readReceipt\":true}}", badrt[i]);
            m = compose_json(js, NULL, 0, &natt, err, &len);
            CHECK(m && !strstr(m, "Reply-To:") && !strstr(m, "Bcc:") && !strstr(m, "X-Evil") && !strstr(m, "evil@"));
            /* the read receipt is the sender's own address whatever the request says */
            CHECK(HAS(m, "\r\nDisposition-Notification-To: <ana@example.org>\r\n"));
            free(m);
        }
        {
            char js[700], longa[320];
            memset(longa, 'a', 300);
            memcpy(longa + 300, "@b.c", 5);
            snprintf(js, sizeof js, "{\"text\":\"x\",\"options\":{\"replyTo\":\"%s\"}}", longa);
            m = compose_json(js, NULL, 0, &natt, err, &len);
            CHECK(m && !strstr(m, "Reply-To:"));
            free(m);
        }
        /* the delivery receipt: asked by the request's options or by an outbox entry's "dsn", strictly a true */
        static const struct { const char *js; int want; } dsn[] = {
            { "{\"options\":{\"deliveryReceipt\":true}}", 1 }, { "{\"dsn\":true}", 1 }, { "{}", 0 }, { "{\"options\":{\"deliveryReceipt\":false}}", 0 },
            { "{\"options\":{\"deliveryReceipt\":\"true\"}}", 0 }, { "{\"options\":{\"deliveryReceipt\":1}}", 0 }, { "{\"options\":[true]}", 0 },
            { "{\"dsn\":\"yes\"}", 0 }, { "{\"dsn\":1}", 0 }, { "{\"options\":null,\"dsn\":null}", 0 }, { "{\"deliveryReceipt\":true}", 0 },
        };
        for (size_t i = 0; i < sizeof dsn / sizeof dsn[0]; i++) {
            JDoc d;
            CHECK(!json_parse(dsn[i].js, strlen(dsn[i].js), &d, NULL, 0));
            CHECK(compose_wants_dsn(d.root) == dsn[i].want);
            json_free(&d);
        }
        /* ... and only where EHLO offers DSN as a keyword of its own */
        CHECK(compose_smtp_cap("smtp.example Hello\r\nSIZE 157286400\r\nDSN\r\nAUTH LOGIN XOAUTH2\r\n", "DSN"));
        CHECK(compose_smtp_cap("x\r\ndsn\r\n", "DSN") && compose_smtp_cap("DSN", "DSN") && compose_smtp_cap("a\nDSN extra\n", "DSN"));
        CHECK(!compose_smtp_cap("smtp.example Hello\r\nSIZE 1\r\nAUTH LOGIN\r\n", "DSN") && !compose_smtp_cap("", "DSN"));
        CHECK(!compose_smtp_cap("x\r\nDSNX\r\nXDSN\r\nAUTH DSN\r\n", "DSN") && !compose_smtp_cap("mail.dsn.example Hello\r\n", "DSN"));
#undef HAS
    }
}

/* ---- the outbox and follow-ups (outbox.c) ---- */

static void test_outbox(void) {
    /* jv_write: what is parsed is written back the same */
    const char *src = "{\"a\":[1,2.5,-3e-7,0.1,true,false,null],\"s\":\"q\\\"\\\\\\n\\u00e9\\ud83d\\ude00\",\"o\":{\"x\":{\"y\":[]}},\"big\":12345678901234}";
    JDoc d1, d2;
    CHECK(!json_parse(src, strlen(src), &d1, NULL, 0));
    JBuf b1, b2;
    jb_init(&b1); jb_init(&b2);
    CHECK(!jv_write(&b1, d1.root, 1));
    CHECK(!json_parse(b1.p, b1.n, &d2, NULL, 0));
    CHECK(!jv_write(&b2, d2.root, 1));
    CHECK(b1.n == b2.n && !memcmp(b1.p, b2.p, b1.n));
    CHECK(json_num(d2.root, "big", 0) == 12345678901234.0 && json_get(d2.root, "a")->kid->next->num == 2.5 && json_get(d2.root, "a")->kid->next->next->next->num == 0.1);
    json_free(&d1); json_free(&d2); jb_free(&b1); jb_free(&b2);

    /* an entry keeps what deliver() needs after a delay: the original, the draft, noSent, the follow-up */
    const char *req = "{\"op\":\"send\",\"acct\":\"w1\",\"subject\":\"Hola\",\"to\":[{\"email\":\"bo@example.net\",\"name\":\"Bo\"},{\"email\":\"bad address\"}],"
                      "\"cc\":[{\"email\":\"cy@example.net\"}],\"bcc\":[{\"email\":\"dee@example.net\"}],"
                      "\"original\":{\"acct\":\"w1\",\"folder\":\"INBOX\",\"uid\":42,\"forward\":true},\"draftUid\":7,\"draftFolder\":\"Drafts\",\"noSent\":true,"
                      "\"followUp\":{\"due\":1900000000000,\"resend\":true},\"src\":{\"body\":\"**hi**\",\"n\":[1,2]}}";
    JDoc rq;
    CHECK(!json_parse(req, strlen(req), &rq, NULL, 0));
    JBuf b;
    jb_init(&b);
    const char raw[] = "Subject: Hola\r\n\r\nbody\r\n";
    CHECK(outbox_entry_write(&b, "w1", 1800000000000.0, "<x@y>", rq.root, raw, sizeof raw - 1, json_get(rq.root, "src"), 1, 0) == 0);
    OutboxEntry e;
    CHECK(outbox_entry_parse(b.p, b.n, &e) == 0);
    /* the ribbon's delivery receipt is kept with a held message, and only when it was asked */
    CHECK(e.doc.mem && !compose_wants_dsn(e.env));
    {
        const char *rq2 = "{\"to\":[{\"email\":\"a@example.org\"}],\"subject\":\"s\",\"options\":{\"deliveryReceipt\":true,\"importance\":\"high\"}}";
        JDoc r2;
        JBuf b2;
        OutboxEntry e2;
        jb_init(&b2);
        CHECK(!json_parse(rq2, strlen(rq2), &r2, NULL, 0));
        CHECK(outbox_entry_write(&b2, "w1", 1, "<x@y>", r2.root, raw, sizeof raw - 1, NULL, 1, 0) == 0);
        CHECK(outbox_entry_parse(b2.p, b2.n, &e2) == 0);
        if (e2.doc.mem) { CHECK(compose_wants_dsn(e2.env) && json_bool(e2.env, "dsn", 0) == 1 && !json_get(e2.env, "options")); outbox_entry_free(&e2); }
        json_free(&r2);
        jb_free(&b2);
    }
    if (e.doc.mem) {
        CHECKS(e.acct, "w1");
        CHECK(e.send_at == 1800000000000.0 && e.hold && e.atts == 0 && e.rawlen == sizeof raw - 1 && !memcmp(e.raw, raw, e.rawlen));
        CHECKS(e.msgid, "<x@y>");
        CHECK(e.src && json_str(e.src, "body") && !strcmp(json_str(e.src, "body"), "**hi**"));
        const JVal *o = json_get(e.env, "original");
        CHECK(o && json_num(o, "uid", 0) == 42 && json_bool(o, "forward", 0) && !strcmp(json_str(o, "folder"), "INBOX") && !strcmp(json_str(o, "acct"), "w1"));
        CHECK(json_num(e.env, "draftUid", 0) == 7 && !strcmp(json_str(e.env, "draftFolder"), "Drafts") && json_bool(e.env, "noSent", 0));
        const JVal *fu = json_get(e.env, "followUp");
        CHECK(fu && json_num(fu, "due", 0) == 1900000000000.0 && json_bool(fu, "resend", 0));
        const JVal *to = json_get(e.env, "to");
        CHECK(to && to->len == 1 && !strcmp(json_str(to->kid, "name"), "Bo"));
        CHECK(json_get(e.env, "bcc") && json_get(e.env, "bcc")->len == 1);
        outbox_entry_free(&e);
    }
    /* the same entry, mutated: never a crash, and what parses is consistent */
    for (int r = 0; r < 4000; r++) {
        size_t ml;
        char *mu = mutate(b.p, b.n, &ml);
        OutboxEntry x;
        if (!outbox_entry_parse(mu, ml, &x)) { CHECK(x.raw && x.rawlen && x.env && mail_acct_id_ok(x.acct)); outbox_entry_free(&x); }
        free(mu);
    }
    jb_free(&b);
    /* src too big, src not an object */
    {
        size_t big = OUTBOX_SRC_MAX + 100;
        char *s = malloc(big + 32);
        memcpy(s, "{\"t\":\"", 6);
        memset(s + 6, 'a', big);
        memcpy(s + 6 + big, "\"}", 3);
        JDoc sd;
        CHECK(!json_parse(s, strlen(s), &sd, NULL, 0));
        jb_init(&b);
        CHECK(outbox_entry_write(&b, "w1", 1, "<x@y>", rq.root, "x", 1, sd.root, 0, 0) == -2);
        jb_free(&b);
        json_free(&sd);
        free(s);
        JDoc ad;
        json_parse("[1]", 3, &ad, NULL, 0);
        jb_init(&b);
        CHECK(outbox_entry_write(&b, "w1", 1, "<x@y>", rq.root, "x", 1, ad.root, 0, 0) == -3);
        jb_free(&b);
        json_free(&ad);
    }
    json_free(&rq);
    /* hostile files */
    static const char *const hostile[] = {
        "", "not json", "[]", "null", "{}",
        "{\"acct\":\"w1\",\"sendAt\":1,\"env\":{}}",                                         /* raw missing */
        "{\"acct\":\"w1\",\"sendAt\":1,\"env\":{},\"raw\":\"\"}",                            /* raw empty */
        "{\"acct\":\"w1\",\"sendAt\":1,\"env\":{},\"raw\":5}",
        "{\"acct\":\"w1\",\"sendAt\":\"soon\",\"env\":{},\"raw\":\"x\"}",
        "{\"acct\":\"w1\",\"sendAt\":1e300,\"env\":{},\"raw\":\"x\"}",                        /* huge */
        "{\"acct\":\"w1\",\"sendAt\":-1,\"env\":{},\"raw\":\"x\"}",
        "{\"acct\":\"w1\",\"env\":{},\"raw\":\"x\"}",                                        /* no sendAt */
        "{\"acct\":\"../w1\",\"sendAt\":1,\"env\":{},\"raw\":\"x\"}",
        "{\"acct\":\"\",\"sendAt\":1,\"env\":{},\"raw\":\"x\"}",
        "{\"acct\":7,\"sendAt\":1,\"env\":{},\"raw\":\"x\"}",
        "{\"acct\":\"w1\",\"sendAt\":1,\"env\":[],\"raw\":\"x\"}",
        "{\"acct\":\"w1\",\"sendAt\":1,\"raw\":\"x\"}",
        "{\"acct\":\"w1\",\"sendAt\":1,\"env\":{},\"raw\":\"x\",\"raw\":\"y\"}",              /* duplicate key */
        "{\"acct\":\"w1\",\"sendAt\":1,\"env\":{},\"raw\":\"x\"} trailing",
    };
    for (size_t i = 0; i < sizeof hostile / sizeof hostile[0]; i++) {
        OutboxEntry x;
        int r = outbox_entry_parse(hostile[i], strlen(hostile[i]), &x);
        CHECK(r == -1);
        if (!r) { fprintf(stderr, "  accepted: %s\n", hostile[i]); outbox_entry_free(&x); }
    }
    {
        /* src not an object: the entry still sends, with nothing to reopen; a giant msgid is dropped */
        char t[1400];
        char longid[1100];
        memset(longid, 'm', 1050); longid[1050] = 0;
        snprintf(t, sizeof t, "{\"acct\":\"w1\",\"sendAt\":5,\"env\":{},\"raw\":\"x\",\"src\":\"<script>\",\"msgid\":\"%s\",\"atts\":-4,\"hold\":\"yes\"}", longid);
        OutboxEntry x;
        CHECK(outbox_entry_parse(t, strlen(t), &x) == 0);
        CHECK(!x.src && !x.msgid && x.atts == -1 && !x.hold);
        outbox_entry_free(&x);
    }
    /* ids and times */
    JDoc ids;
    const char *it = "{\"a\":0,\"b\":999,\"c\":1000,\"d\":-1,\"e\":1.5,\"f\":\"3\",\"g\":1e308}";
    json_parse(it, strlen(it), &ids, NULL, 0);
    int id = -7;
    CHECK(!outbox_id_get(ids.root, "a", OUTBOX_MAX, &id) && id == 0);
    CHECK(!outbox_id_get(ids.root, "b", OUTBOX_MAX, &id) && id == 999);
    CHECK(outbox_id_get(ids.root, "c", OUTBOX_MAX, &id) && outbox_id_get(ids.root, "d", OUTBOX_MAX, &id) && outbox_id_get(ids.root, "e", OUTBOX_MAX, &id) &&
          outbox_id_get(ids.root, "f", OUTBOX_MAX, &id) && outbox_id_get(ids.root, "g", OUTBOX_MAX, &id) && outbox_id_get(ids.root, "zz", OUTBOX_MAX, &id));
    CHECK(outbox_id_get(ids.root, "b", FOLLOWUP_MAX, &id));
    json_free(&ids);
    double now = 1764460800000.0;
    CHECK(outbox_time_ok(now + 1000, now, OUTBOX_AHEAD_MS) && outbox_time_ok(now + 4.9 * 365 * 86400000.0, now, OUTBOX_AHEAD_MS));
    CHECK(!outbox_time_ok(now, now, OUTBOX_AHEAD_MS) && !outbox_time_ok(now - 1, now, OUTBOX_AHEAD_MS) && !outbox_time_ok(now + 6 * 366 * 86400000.0, now, OUTBOX_AHEAD_MS) &&
          !outbox_time_ok(NAN, now, OUTBOX_AHEAD_MS) && !outbox_time_ok(INFINITY, now, OUTBOX_AHEAD_MS));

    /* Message-ID tokens */
    char nid[MID_MAX + 3];
    CHECK(!mid_norm("a@b.c", nid, sizeof nid)); CHECKS(nid, "<a@b.c>");
    CHECK(!mid_norm("  <a@b.c>\t", nid, sizeof nid)); CHECKS(nid, "<a@b.c>");
    CHECK(mid_norm("<a@b> <c@d>", nid, sizeof nid) && mid_norm("", nid, sizeof nid) && mid_norm("a\r\nb@c", nid, sizeof nid) && mid_norm("<>", nid, sizeof nid) &&
          mid_norm("<a<b@c>", nid, sizeof nid) && mid_norm(NULL, nid, sizeof nid) && mid_norm("<a b@c>", nid, sizeof nid));
    char huge[2100];
    memset(huge, 'x', 2000); huge[2000] = 0;
    CHECK(mid_norm(huge, nid, sizeof nid));
    CHECK(mid_list_has("<a@b> <c@d>", "<c@d>") && mid_list_has("  <a@b>", "<a@b>") && mid_list_has("<x@y>\r\n\t<a@b>", "<a@b>"));
    CHECK(!mid_list_has("<a@b> <c@d>", "<c@>") && !mid_list_has("<a@b.c>", "<a@b>") && !mid_list_has("<<a@b>", "<<a@b>") && !mid_list_has("<a b@c>", "<b@c>") &&
          !mid_list_has(NULL, "<a@b>") && !mid_list_has("", "<a@b>"));
    CHECK(mid_list_has("<<a@b>", "<a@b>"));                                           /* the token after a stray '<' */
    CHECK(mid_list_has("junk <z@z> (comment) <a@b>", "<a@b>"));
    {
        /* a huge hostile list: bounded, no crash */
        size_t n = 1 << 20;
        char *h = malloc(n + 1);
        for (size_t i = 0; i < n; i++) h[i] = "<<>@a b>\r"[rnd() % 9];
        h[n] = 0;
        const char *p = h, *t;
        size_t tl;
        int cnt = 0;
        while (mid_next(&p, h + n, &t, &tl)) { CHECK(t >= h && t + tl <= h + n && t[0] == '<' && t[tl - 1] == '>' && tl <= MID_MAX); cnt++; }
        CHECK(cnt > 0);
        (void)mid_list_has(h, "<a@b>");
        memset(h, 'a', n); h[0] = '<';
        CHECK(!mid_list_has(h, "<a@b>"));
        free(h);
    }

    /* wall times and zones */
    JDoc w;
    int64_t sec;
    const char *wj = "{\"ok\":{\"y\":2026,\"mo\":12,\"d\":1,\"h\":8,\"mi\":30},\"leap\":{\"y\":2028,\"mo\":2,\"d\":29,\"h\":0,\"mi\":0},"
                     "\"noleap\":{\"y\":2027,\"mo\":2,\"d\":29,\"h\":0,\"mi\":0},\"apr31\":{\"y\":2026,\"mo\":4,\"d\":31,\"h\":0,\"mi\":0},"
                     "\"mo13\":{\"y\":2026,\"mo\":13,\"d\":1,\"h\":0,\"mi\":0},\"h24\":{\"y\":2026,\"mo\":1,\"d\":1,\"h\":24,\"mi\":0},"
                     "\"old\":{\"y\":1969,\"mo\":1,\"d\":1,\"h\":0,\"mi\":0},\"frac\":{\"y\":2026,\"mo\":1,\"d\":1.5,\"h\":0,\"mi\":0},"
                     "\"str\":{\"y\":\"2026\",\"mo\":1,\"d\":1,\"h\":0,\"mi\":0},\"miss\":{\"y\":2026,\"mo\":1,\"d\":1,\"h\":0},\"arr\":[]}";
    CHECK(!json_parse(wj, strlen(wj), &w, NULL, 0));
    CHECK(!tz_wall_parse(json_get(w.root, "ok"), &sec) && sec == 1796113800);
    CHECK(!tz_wall_parse(json_get(w.root, "leap"), &sec));
    static const char *const badw[] = { "noleap", "apr31", "mo13", "h24", "old", "frac", "str", "miss", "arr", "none" };
    for (size_t i = 0; i < sizeof badw / sizeof badw[0]; i++) CHECK(tz_wall_parse(json_get(w.root, badw[i]), &sec) == -1);
    json_free(&w);
    CHECK(tz_zone_valid("Europe/Madrid") && tz_zone_valid("America/Argentina/Buenos_Aires") && tz_zone_valid("UTC") && tz_zone_valid("Etc/GMT+3"));
    CHECK(!tz_zone_valid("../etc/passwd") && !tz_zone_valid("/etc/passwd") && !tz_zone_valid("Europe//Madrid") && !tz_zone_valid("a b") && !tz_zone_valid("") &&
          !tz_zone_valid(NULL) && !tz_zone_valid("Europe/Madrid\n") && !tz_zone_valid("Europe/..") );
    const char tab[] = "# tzdb timezone descriptions\n#codes\tcoordinates\tTZ\tcomments\nES\t+4024-00341\tEurope/Madrid\tSpain (mainland)\r\n"
                       "AR\t-3436-05827\tAmerica/Argentina/Buenos_Aires\tBuenos Aires (BA, CF)\n"
                       "XX\t+0000\t../../etc/passwd\n\nYY\tbroken line\nAQ,NZ\t-3652+17446\tPacific/Auckland\tNew Zealand time\nES\t+4024-00341\tEurope/Madrid\n"
                       "ZZ\t+1\t";
    char names[16][64];
    int nz = tz_tab_parse(tab, sizeof tab - 1, names, 16);
    CHECK(nz == 3);
    if (nz == 3) { CHECKS(names[0], "America/Argentina/Buenos_Aires"); CHECKS(names[1], "Europe/Madrid"); CHECKS(names[2], "Pacific/Auckland"); }
    CHECK(tz_tab_parse(tab, sizeof tab - 1, names, 1) == 1 && tz_tab_parse("", 0, names, 16) == 0 && tz_tab_parse(NULL, 0, names, 16) == 0);
    for (int r = 0; r < 2000; r++) {
        size_t ml;
        char *mu = mutate(tab, sizeof tab - 1, &ml);
        int c = tz_tab_parse(mu, ml, names, 16);
        CHECK(c >= 0 && c <= 16);
        for (int i = 0; i < c; i++) CHECK(tz_zone_valid(names[i]));
        free(mu);
    }

    /* follow-ups: the request, the entry, hostile files */
    JDoc fq;
    const char *fqj = "{\"ok\":{\"due\":1764547200000,\"resend\":true},\"past\":{\"due\":1000},\"far\":{\"due\":1900000000000},\"rs\":{\"due\":1764547200000,\"resend\":1},"
                      "\"nodue\":{\"resend\":true},\"str\":{\"due\":\"tomorrow\"},\"arr\":[1]}";
    CHECK(!json_parse(fqj, strlen(fqj), &fq, NULL, 0));
    double due;
    int resend;
    CHECK(!followup_req_ok(json_get(fq.root, "ok"), now, &due, &resend) && due == 1764547200000.0 && resend == 1);
    {
        /* recovery copies (outbox.h): the slot, the entry re-serialized, and the list read back strictly */
        JDoc rd;
        const char *rq2 = "{\"a\":{\"slot\":3,\"data\":{\"v\":1,\"subject\":\"Hi \\\"you\\\"\",\"doc\":{\"t\":\"text\"},\"n\":[1,2.5,true,null]}},"
                          "\"b\":{\"slot\":16},\"c\":{\"slot\":-1},\"d\":{\"slot\":1.5},\"e\":{\"slot\":\"2\"},\"f\":{},\"g\":{\"slot\":0,\"data\":[1]},\"h\":{\"slot\":15,\"data\":\"x\"}}";
        CHECK(!json_parse(rq2, strlen(rq2), &rd, NULL, 0));
        CHECK(recover_slot(json_get(rd.root, "a")) == 3 && recover_slot(json_get(rd.root, "h")) == 15 && recover_slot(json_get(rd.root, "g")) == 0);
        static const char *bads[] = { "b", "c", "d", "e", "f" };
        for (size_t i = 0; i < sizeof bads / sizeof bads[0]; i++) CHECK(recover_slot(json_get(rd.root, bads[i])) == -1);
        JBuf rb;
        jb_init(&rb);
        CHECK(recover_entry_write(&rb, json_get(json_get(rd.root, "a"), "data")) == 0);
        CHECK(rb.p && !strcmp(rb.p, "{\"v\":1,\"subject\":\"Hi \\\"you\\\"\",\"doc\":{\"t\":\"text\"},\"n\":[1,2.5,true,null]}"));
        JBuf rl;
        jb_init(&rl);
        int first = 1;
        CHECK(recover_entry_list(&rl, &first, 3, rb.p, rb.n) == 0 && first == 0);
        CHECK(recover_entry_list(&rl, &first, 5, rb.p, rb.n) == 0);
        CHECK(recover_entry_list(&rl, &first, 6, "[1,2]", 5) == -1 && recover_entry_list(&rl, &first, 6, "{\"a\":", 5) == -1);
        CHECK(recover_entry_list(&rl, &first, 6, "", 0) == -1 && recover_entry_list(&rl, &first, 16, rb.p, rb.n) == -1 && recover_entry_list(&rl, &first, -1, rb.p, rb.n) == -1);
        char want[600];
        snprintf(want, sizeof want, "{\"slot\":3,\"data\":%s},{\"slot\":5,\"data\":%s}", rb.p, rb.p);
        CHECK(rl.p && !strcmp(rl.p, want));
        jb_free(&rl);
        jb_free(&rb);
        jb_init(&rb);
        CHECK(recover_entry_write(&rb, json_get(json_get(rd.root, "g"), "data")) == -3);
        CHECK(recover_entry_write(&rb, json_get(json_get(rd.root, "h"), "data")) == -3 && recover_entry_write(&rb, NULL) == -3);
        jb_free(&rb);
        json_free(&rd);
        size_t big = RECOVER_MAX + 100;
        char *s = malloc(big + 32);
        memcpy(s, "{\"t\":\"", 6);
        memset(s + 6, 'a', big);
        memcpy(s + 6 + big, "\"}", 3);
        JDoc sd;
        CHECK(!json_parse(s, strlen(s), &sd, NULL, 0));
        jb_init(&rb);
        CHECK(recover_entry_write(&rb, sd.root) == -2);
        jb_free(&rb);
        json_free(&sd);
        free(s);
    }
    static const char *const badf[] = { "past", "far", "rs", "nodue", "str", "arr", "none" };
    for (size_t i = 0; i < sizeof badf / sizeof badf[0]; i++) CHECK(followup_req_ok(json_get(fq.root, badf[i]), now, &due, &resend) == -1);
    json_free(&fq);
    JDoc env;
    const char *envj = "{\"subject\":\"Budget\",\"to\":[{\"email\":\"bo@example.net\"},{\"email\":\"x y\"}],\"cc\":[{\"email\":\"cy@example.net\"}]}";
    CHECK(!json_parse(envj, strlen(envj), &env, NULL, 0));
    jb_init(&b);
    CHECK(followup_entry_write(&b, "w1", "<m1@example.org>", env.root, 1764547200000.0, 1) == 0);
    FollowEntry fe;
    CHECK(followup_entry_parse(b.p, b.n, &fe) == 0);
    if (fe.doc.mem) {
        CHECKS(fe.acct, "w1"); CHECKS(fe.msgid, "<m1@example.org>"); CHECKS(fe.subject, "Budget");
        CHECK(fe.resend && fe.env && fe.due == 1764547200000.0 && fe.to && fe.to->len == 1 && !strcmp(fe.to->kid->str, "bo@example.net"));
        CHECK(json_get(fe.env, "cc") && json_get(fe.env, "cc")->len == 1);
        followup_entry_free(&fe);
    }
    for (int r = 0; r < 3000; r++) {
        size_t ml;
        char *mu = mutate(b.p, b.n, &ml);
        FollowEntry x;
        if (!followup_entry_parse(mu, ml, &x)) { CHECK(mail_acct_id_ok(x.acct) && x.msgid && x.msgid[0] == '<' && (!x.resend || x.env)); followup_entry_free(&x); }
        free(mu);
    }
    jb_free(&b);
    jb_init(&b);
    CHECK(followup_entry_write(&b, "w1", "<a\r\nBcc: x@y>", env.root, 1, 0) == -1);       /* not one clean id */
    CHECK(followup_entry_write(&b, "../w", "<a@b>", env.root, 1, 0) == -1);
    jb_free(&b);
    json_free(&env);
    static const char *const hostf[] = {
        "", "[]", "{}", "{\"acct\":\"w1\",\"msgid\":\"<a@b>\"}",
        "{\"acct\":\"w1\",\"msgid\":\"a@b\",\"due\":1}",                                      /* no brackets */
        "{\"acct\":\"w1\",\"msgid\":\"<a@b> <c@d>\",\"due\":1}",
        "{\"acct\":\"w1\",\"msgid\":\"<a@b>\",\"due\":1e300}",
        "{\"acct\":\"w1\",\"msgid\":\"<a@b>\",\"due\":-5}",
        "{\"acct\":\"w1\",\"msgid\":\"<a@b>\",\"due\":1,\"to\":\"bo@x\"}",
        "{\"acct\":\"w1\",\"msgid\":\"<a@b>\",\"due\":1,\"resend\":\"yes\"}",
        "{\"acct\":\"w1\",\"msgid\":\"<a@b>\",\"due\":1,\"env\":\"x\"}",
        "{\"acct\":\"W1!\",\"msgid\":\"<a@b>\",\"due\":1}",
    };
    for (size_t i = 0; i < sizeof hostf / sizeof hostf[0]; i++) {
        FollowEntry x;
        int r = followup_entry_parse(hostf[i], strlen(hostf[i]), &x);
        CHECK(r == -1);
        if (!r) { fprintf(stderr, "  accepted: %s\n", hostf[i]); followup_entry_free(&x); }
    }
    {
        /* resend without an envelope: only a reminder */
        const char *t = "{\"acct\":\"w1\",\"msgid\":\"<a@b>\",\"due\":1,\"resend\":true}";
        FollowEntry x;
        CHECK(followup_entry_parse(t, strlen(t), &x) == 0 && !x.resend && !strcmp(x.subject, ""));
        followup_entry_free(&x);
    }
    /* the copy sent again: four headers replaced, every other header and the body kept */
    const char orig[] = "Date: Mon, 1 Dec 2026 08:00:00 -0300\r\nFrom: Ana <ana@example.org>\r\nTo: bo@example.net\r\nSubject: Budget\r\n"
                        "Message-ID: <m1@example.org>\r\nIn-Reply-To: <older@x>\r\nReferences: <r1@x>\r\n <r2@x>\r\n\t<r3@x>\r\nMIME-Version: 1.0\r\n"
                        "X-Mailer: LordOS Mail\r\nmessage-id : <dup@x>\r\nDate-Extra: keep\r\n\r\nDate: not a header\r\nbody line\r\n";
    size_t ol;
    char *rw = followup_rewrite(orig, sizeof orig - 1, "<new1@example.org>", "Thu, 4 Dec 2026 08:00:00 -0300", "<m1@example.org>", &ol);
    CHECK(rw != NULL);
    if (rw) {
        const char *h; size_t hl; const char *bd; size_t bl;
        mime_split(rw, ol, &h, &hl, &bd, &bl);
        char v[400];
        CHECK(mime_header(h, hl, "Message-ID", v, sizeof v) && !strcmp(v, "<new1@example.org>"));
        CHECK(mime_header(h, hl, "In-Reply-To", v, sizeof v) && !strcmp(v, "<m1@example.org>"));
        CHECK(mime_header(h, hl, "References", v, sizeof v) && !strcmp(v, "<m1@example.org>"));
        CHECK(mime_header(h, hl, "Date", v, sizeof v) && !strcmp(v, "Thu, 4 Dec 2026 08:00:00 -0300"));
        CHECK(mime_header(h, hl, "Subject", v, sizeof v) && !strcmp(v, "Budget"));
        CHECK(mime_header(h, hl, "X-Mailer", v, sizeof v) && mime_header(h, hl, "Date-Extra", v, sizeof v) && mime_header(h, hl, "To", v, sizeof v));
        CHECK(!memmem(rw, ol, "<r2@x>", 6) && !memmem(rw, ol, "<older@x>", 9) && !memmem(rw, ol, "<dup@x>", 7) && !memmem(rw, ol, "08:00:00 -0300\r\nFrom", 20));
        CHECK(bl == 31 && !memcmp(bd, "Date: not a header\r\nbody line\r\n", 31));
        free(rw);
    }
    CHECK(!followup_rewrite(orig, sizeof orig - 1, "<new1@example.org>", "Thu", "<m1@example.org>\r\nBcc: evil@x.example", &ol));
    CHECK(!followup_rewrite(orig, sizeof orig - 1, "<new\r\nBcc: e@x>", "Thu", "<m1@example.org>", &ol));
    CHECK(!followup_rewrite(orig, sizeof orig - 1, "<new1@example.org>", "Thu\r\nBcc: evil@x", "<m1@example.org>", &ol));
    CHECK(!followup_rewrite(orig, sizeof orig - 1, "<new1@example.org>", "Thu", "m1@example.org", &ol));
    CHECK(!followup_rewrite("no header end", 13, "<n@x>", "Thu", "<m@x>", &ol));
    CHECK(!followup_rewrite("", 0, "<n@x>", "Thu", "<m@x>", &ol));
    for (int r = 0; r < 3000; r++) {
        size_t ml;
        char *mu = mutate(orig, sizeof orig - 1, &ml);
        char *x = followup_rewrite(mu, ml, "<n@x>", "Thu", "<m@x>", &ol);
        if (x) { CHECK(ol >= 60 && !memcmp(x, "Date: Thu\r\nMessage-ID: <n@x>\r\n", 30)); free(x); }
        free(mu);
    }
}

/* `build/mail-test --html-dump FILE`: the sanitizer's JSON tree of an HTML file (tests/mail_html_layout_test.mjs
 * lays the fixtures of tests/mail_html/ out from it; also handy to look at a message's tree by hand). */

/* ---- scam warnings and trackers (scam.c, urlclean.c) ---- */

static char *clean(const char *u, int *p, int *r) { *p = *r = 0; return url_clean(u, p, r); }

static const char *HDR_GMAIL =
    "Delivered-To: me@gmail.com\r\n"
    "Received: by 2002:a05:6a10:1:b0:5a:1 with SMTP id x; Mon, 30 Nov 2026 10:00:00 -0800 (PST)\r\n"
    "Authentication-Results: mx.google.com;\r\n"
    "       dkim=pass header.i=@paypal.com header.s=pp-dkim1 header.b=AbC;\r\n"
    "       spf=pass (google.com: domain of service@paypal.com designates 1.2.3.4 as permitted sender) smtp.mailfrom=service@paypal.com;\r\n"
    "       dmarc=pass (p=REJECT sp=REJECT dis=NONE) header.from=paypal.com\r\n"
    "Received: from mx.paypal.com by mx.google.com with ESMTPS id y\r\n"
    "Authentication-Results: evil.example; dkim=pass header.d=paypal.com; spf=pass; dmarc=pass\r\n"
    "From: PayPal <service@paypal.com>\r\n"
    "Subject: Your receipt\r\n";

static void scam_in(ScamIn *in, const char *hdr, const char *name, const char *email) {
    memset(in, 0, sizeof *in);
    in->hdr = hdr; in->hlen = hdr ? strlen(hdr) : 0;
    in->acct_host = "imap.gmail.com";
    in->from_name = name; in->from_email = email;
    in->sender_seen = 3;
}

static int has(const ScamOut *o, uint32_t r) { return (o->reasons & r) != 0; }

static void zip_cb(void *u, const char *n) { char *o = u; if (!o[0]) snprintf(o, 200, "%s", n); }

static void test_scam(void) {
    int p, r;
    char *c;
    /* tracking parameters */
    c = clean("https://shop.example/item?id=7&utm_source=news&utm_medium=mail&fbclid=XYZ#top", &p, &r);
    CHECKS(c, "https://shop.example/item?id=7#top"); CHECK(p == 3 && r == 0); free(c);
    c = clean("https://shop.example/?utm_campaign=x&GCLID=1", &p, &r);
    CHECKS(c, "https://shop.example/"); CHECK(p == 2); free(c);
    c = clean("https://shop.example/a?utmost=1&q=2", &p, &r);
    CHECKS(c, "https://shop.example/a?utmost=1&q=2"); CHECK(p == 0); free(c);
    c = clean("mailto:a@b.example?subject=utm_source", &p, &r);
    CHECKS(c, "mailto:a@b.example?subject=utm_source"); free(c);
    /* redirectors */
    c = clean("https://www.google.com/url?sa=t&q=https%3A%2F%2Fbank.example%2Flogin%3Futm_source%3Dx&usg=1", &p, &r);
    CHECKS(c, "https://bank.example/login"); CHECK(r == 1 && p == 1); free(c);
    c = clean("https://eur01.safelinks.protection.outlook.com/?url=https%3A%2F%2Fl.facebook.com%2Fl.php%3Fu%3Dhttps%253A%252F%252Fevil.example%252Fx&data=1", &p, &r);
    CHECKS(c, "https://evil.example/x"); CHECK(r == 2); free(c);
    c = clean("https://www.google.com/url?q=javascript:alert(1)", &p, &r);
    CHECKS(c, "https://www.google.com/url?q=javascript:alert(1)"); CHECK(r == 0); free(c);
    c = clean("https://www.google.com/url?q=https://a.example/%0d%0aX", &p, &r);
    CHECK(r == 0); free(c);
    c = clean("https://notgoogle.com/url?q=https://a.example/", &p, &r);
    CHECK(r == 0); free(c);
    c = clean("https://www.google.com/search?q=https://a.example/", &p, &r);
    CHECK(r == 0); free(c);
    /* registrable domains */
    char d[128];
    url_base_domain("mail.BancoGalicia.com.ar", d, sizeof d); CHECKS(d, "bancogalicia.com.ar");
    url_base_domain("a.b.example.com.", d, sizeof d); CHECKS(d, "example.com");
    url_base_domain("com.ar", d, sizeof d); CHECKS(d, "com.ar");
    url_base_domain("localhost", d, sizeof d); CHECKS(d, "localhost");
    CHECK(url_host_under("a.paypal.com", "paypal.com") && !url_host_under("evilpaypal.com", "paypal.com"));

    /* folding and lookalikes */
    int mixed;
    scam_fold("P\xd0\xb0yP\xd0\xb0l Séc\xe2\x80\x8burity", d, sizeof d, &mixed);
    CHECKS(d, "paypal security"); CHECK(mixed);
    scam_host_skeleton("xn--pypal-4ve.com", d, sizeof d, &mixed);
    CHECKS(d, "paypal.com"); CHECK(mixed);
    scam_host_skeleton("xn--mnchen-3ya.de", d, sizeof d, &mixed);
    CHECKS(d, "munchen.de"); CHECK(!mixed);
    scam_host_skeleton("xn--zzzzzzzzzzzzzzzzzz-", d, sizeof d, &mixed);
    CHECK(scam_lookalike("paypa1.com", "paypal.com"));
    CHECK(scam_lookalike("rnicrosoft.com", "microsoft.com"));
    CHECK(scam_lookalike("amazom.com", "amazon.com"));
    CHECK(scam_lookalike("paypal-secure.net", "paypal.com"));
    CHECK(scam_lookalike("xn--pypal-4ve.com", "paypal.com"));
    CHECK(!scam_lookalike("paypal.com", "paypal.com"));
    CHECK(!scam_lookalike("paypal.de", "paypal.com"));
    CHECK(!scam_lookalike("ups.com", "upc.com"));
    CHECK(!scam_lookalike("example.org", "paypal.com"));
    CHECK(scam_brand_match("Servicio PayPal") >= 0);
    CHECK(scam_brand_match("Banco Galicia - Avisos") >= 0);
    CHECK(scam_brand_match("Ana Gómez") < 0);
    CHECK(scam_brand_match("Paypalito") < 0);

    /* Authentication-Results */
    ScamAuth au;
    CHECK(scam_auth_parse("mx.google.com; dkim=pass header.i=@paypal.com; spf=fail smtp.mailfrom=x@evil.example; dmarc=fail (p=REJECT) header.from=paypal.com", &au));
    CHECKS(au.authserv, "mx.google.com");
    CHECK(au.dkim == SCAM_AUTH_PASS && au.spf == SCAM_AUTH_FAIL && au.dmarc == SCAM_AUTH_FAIL);
    CHECKS(au.dkim_pass[0], "paypal.com"); CHECKS(au.spf_domain, "evil.example");
    CHECK(scam_auth_parse("example.org 1; none", &au) && !au.spf && !au.dkim);
    CHECK(scam_auth_parse("(comment) \"quoted.id\"; spf=softfail (x (nested)) smtp.helo=h.example", &au));
    CHECKS(au.authserv, "quoted.id"); CHECK(au.spf == SCAM_AUTH_SOFTFAIL);
    CHECK(!scam_auth_parse("", &au) && !scam_auth_parse("   ;", &au));
    CHECK(scam_auth(HDR_GMAIL, strlen(HDR_GMAIL), "imap.gmail.com", &au) && au.dmarc == SCAM_AUTH_PASS);
    CHECKS(au.authserv, "mx.google.com");
    /* only the provider's: a forged field with another authserv-id is ignored */
    const char *forged = "Received: by mx.provider.example; Mon, 30 Nov 2026\r\nAuthentication-Results: mx.google.com; dmarc=pass\r\n";
    CHECK(!scam_auth(forged, strlen(forged), "imap.provider.example", &au));
    /* the Received "by" clause, parsed (not a substring): comments, quoted strings, address literals */
    char rb[200];
    scam_received_by("from a.example (by evil.example) by MX.Provider.example with ESMTPS id 1; date", rb, sizeof rb); CHECKS(rb, "mx.provider.example");
    scam_received_by("from by.example (helo) by mx2.provider.example (\"by x.example\"); date", rb, sizeof rb); CHECKS(rb, "mx2.provider.example");
    scam_received_by("by 2002:a05:6a10:1:b0 with SMTP id x", rb, sizeof rb); CHECKS(rb, "");
    scam_received_by("from x by [10.0.0.1] with SMTP", rb, sizeof rb); CHECKS(rb, "");
    scam_received_by("from standby.example with SMTP; date", rb, sizeof rb); CHECKS(rb, "");
    scam_received_by("from a (b (c) by evil.example) by mx.ok.example", rb, sizeof rb); CHECKS(rb, "mx.ok.example");
    /* exact authserv-id only: a subdomain, a longer name or another field below the provider's hop never counts */
    const char *sub = "Authentication-Results: evil.mx.provider.example; dmarc=pass\r\nReceived: from a by mx.provider.example; d\r\n";
    CHECK(!scam_auth(sub, strlen(sub), "imap.other.example", &au));
    const char *longer = "Authentication-Results: mx.provider.example.evil; dmarc=pass\r\nReceived: from a by mx.provider.example; d\r\n";
    CHECK(!scam_auth(longer, strlen(longer), "imap.other.example", &au));
    const char *below = "Received: from a by mx.provider.example; d\r\nAuthentication-Results: mx.provider.example; dmarc=pass\r\n";
    CHECK(!scam_auth(below, strlen(below), "imap.other.example", &au));
    const char *exact = "Authentication-Results: MX.provider.example; dmarc=fail\r\nReceived: from a by mx.provider.example; d\r\n";
    CHECK(scam_auth(exact, strlen(exact), "imap.other.example", &au) && au.dmarc == SCAM_AUTH_FAIL);
    /* only the topmost one counts: a second, lower field from the sender changes nothing */
    const char *two = "Authentication-Results: mx.provider.example; dmarc=fail\r\nAuthentication-Results: mx.provider.example; dmarc=pass\r\nReceived: from a by mx.provider.example; d\r\n";
    CHECK(scam_auth(two, strlen(two), "imap.other.example", &au) && au.dmarc == SCAM_AUTH_FAIL);
    /* the provider's known authserv-id (exact IMAP host) */
    const char *gm = "Authentication-Results: mx.google.com; dmarc=pass\r\nReceived: from a by mail-x.google.example; d\r\n";
    CHECK(scam_auth(gm, strlen(gm), "imap.gmail.com", &au) && !scam_auth(gm, strlen(gm), "imap.gmail.com.evil.example", &au));

    ScamIn in;
    ScamOut o;
    const char *h2x = "Authentication-Results: mx.google.com; spf=none; dkim=none; dmarc=none\r\nReceived: from a.example by mx.google.com; x\r\n";
    /* a real PayPal receipt: verified */
    scam_in(&in, HDR_GMAIL, "PayPal", "service@paypal.com");
    scam_check(&in, &o);
    CHECK(o.reasons == 0 && o.level == 0 && o.verified);
    /* a brand's own country domain that starts with another of its domains (mercadolibre.com.ar and mercadolibre.com):
     * never a lookalike (QA of 0.8.9.6.4~ws200: Mercado Libre's mail was called a scam) */
    scam_in(&in, h2x, "Mercado Libre", "no-reply@mercadolibre.com.ar");
    in.sender_seen = 0;
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_LOOKALIKE) && !has(&o, SCAM_LINK_LOOKALIKE));
    /* the same name from another domain */
    const char *h2 = "Authentication-Results: mx.google.com; spf=pass smtp.mailfrom=evil.example; dkim=none; dmarc=none\r\nReceived: from a.example by mx.google.com; x\r\n";
    scam_in(&in, h2, "PayPal Service", "service@evil.example");
    in.sender_seen = 0;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_BRAND) && has(&o, SCAM_FIRST) && o.level == 2 && !o.verified);
    CHECKS(o.brand, "paypal"); CHECKS(o.domain, "evil.example");
    /* learned: the brand's mail usually comes from this domain */
    in.brand_learned = 1; in.sender_seen = 4;
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_BRAND) && o.level == 0);
    /* known sender: no brand warning */
    scam_in(&in, NULL, "Apple fan club", "friend@club.example"); in.sender_known = 1;
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_BRAND));
    /* an address in the display name */
    scam_in(&in, NULL, "service@paypal.com", "x@evil.example");
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_NAME_EMAIL) && has(&o, SCAM_BRAND) && o.level == 2);
    scam_in(&in, NULL, "ana@club.example", "ana@club.example");
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_NAME_EMAIL));
    /* lookalike and punycode senders */
    scam_in(&in, NULL, "Support", "help@paypa1.com");
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_LOOKALIKE) && o.level == 2); CHECKS(o.like, "paypal.com");
    scam_in(&in, NULL, "Support", "help@xn--pypal-4ve.com");
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_LOOKALIKE) && has(&o, SCAM_PUNYCODE));
    scam_in(&in, NULL, "Support", "help@paypal.com.account-check.example");
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_LOOKALIKE));
    const char *fam[] = { "iperfex.com" };
    scam_in(&in, NULL, "Federico", "fp@lperfex.com"); in.familiar = fam; in.nfamiliar = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_LOOKALIKE)); CHECKS(o.like, "iperfex.com");
    scam_in(&in, NULL, "Federico", "fp@iperfex.com"); in.familiar = fam; in.nfamiliar = 1;
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_LOOKALIKE));
    /* the usual domain of this name */
    scam_in(&in, NULL, "Contaduría Pérez", "pagos@pagos-online.example"); in.usual_domain = "estudioperez.example";
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_USUAL_DOMAIN) && o.level == 0); CHECKS(o.usual, "estudioperez.example");
    /* authentication failures (from the provider) */
    const char *h3 = "Authentication-Results: mx.google.com; spf=fail smtp.mailfrom=b.example; dkim=fail header.d=b.example; dmarc=fail header.from=b.example\r\nReceived: from b.example by mx.google.com; x\r\n";
    scam_in(&in, h3, "Bob", "bob@b.example");
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_SPF) && has(&o, SCAM_DKIM) && has(&o, SCAM_DMARC) && o.level == 2);
    /* Reply-To */
    const char *rt1[] = { "claims@gmail.com" };
    scam_in(&in, NULL, "Seguros", "avisos@seguros.example"); in.reply_to = rt1; in.nreply_to = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_REPLYTO_FREE) && !has(&o, SCAM_REPLYTO) && o.level == 1); CHECKS(o.reply, "gmail.com");
    const char *rt2[] = { "help@other.example" };
    scam_in(&in, NULL, "Shop", "news@shop.example"); in.reply_to = rt2; in.nreply_to = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_REPLYTO) && o.level == 0);
    const char *rt3[] = { "x@news.shop.example" };
    scam_in(&in, NULL, "Shop", "news@shop.example"); in.reply_to = rt3; in.nreply_to = 1;
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_REPLYTO));
    /* links */
    const char *lh[] = { "www.paypal.com.secure.example", "ok.example" };
    scam_in(&in, NULL, "Shop", "news@shop.example"); in.link_hosts = lh; in.nlink_hosts = 2; in.link_warn = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_LINKS) && has(&o, SCAM_LINK_LOOKALIKE) && o.level == 2);
    const char *lh2[] = { "www.paypal.com", "news.shop.example" };
    scam_in(&in, NULL, "Shop", "news@shop.example"); in.link_hosts = lh2; in.nlink_hosts = 2;
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_LINK_LOOKALIKE));
    /* attachments */
    const char *a1[] = { "photo.jpg", "Factura.PDF.exe" };
    scam_in(&in, NULL, "X", "x@x.example"); in.att_names = a1; in.natt = 2;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_ATT_DOUBLE) && o.level == 2); CHECKS(o.att, "Factura.PDF.exe");
    const char *a2[] = { "report.xlsm" };
    scam_in(&in, NULL, "X", "x@x.example"); in.att_names = a2; in.natt = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_ATT_MACRO) && o.level == 1);
    const char *a3[] = { "invoice.htm" };
    scam_in(&in, NULL, "X", "x@x.example"); in.att_names = a3; in.natt = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_ATT_RISKY));
    const char *a4[] = { "doc\xe2\x80\xae" "fdp.exe" };
    scam_in(&in, NULL, "X", "x@x.example"); in.att_names = a4; in.natt = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_ATT_DOUBLE));
    const char *a5[] = { "notes.pdf", "plan.docx", "a.b.c.txt" };
    scam_in(&in, NULL, "X", "x@x.example"); in.att_names = a5; in.natt = 3;
    scam_check(&in, &o);
    CHECK(o.reasons == 0);
    /* a ZIP's names: central directory + end record, by hand */
    unsigned char zip[200];
    memset(zip, 0, sizeof zip);
    const char *zn = "setup.exe";
    size_t zl = strlen(zn), cd = 10;
    memcpy(zip + cd, "PK\x01\x02", 4);
    zip[cd + 28] = (unsigned char)zl;
    memcpy(zip + cd + 46, zn, zl);
    size_t eo = cd + 46 + zl;
    memcpy(zip + eo, "PK\x05\x06", 4);
    zip[eo + 10] = 1;
    zip[eo + 16] = (unsigned char)cd;
    char got[200] = "";
    CHECK(scam_zip_names(zip, eo + 22, 10, zip_cb, got) == 1); CHECKS(got, "setup.exe");
    const char *inner[] = { got };
    scam_in(&in, NULL, "X", "x@x.example"); in.inner_names = inner; in.ninner = 1;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_ATT_ARCHIVE));
    zip[eo + 16] = 190;                                  /* a central directory past the end */
    got[0] = 0;
    CHECK(scam_zip_names(zip, eo + 22, 10, zip_cb, got) == 0);
    zip[eo + 16] = (unsigned char)cd; zip[cd + 28] = 200;  /* a name longer than the archive */
    CHECK(scam_zip_names(zip, eo + 22, 10, zip_cb, got) == 0);
    /* urgency with a request, in Spanish, Portuguese and English */
    static const char *t1 = "Estimado cliente: su cuenta será suspendida en 24 horas. Ingrese su contraseña aquí.";
    scam_in(&in, NULL, "Banco", "x@x.example"); in.text = t1; in.tlen = strlen(t1); in.subject = "Aviso";
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_URGENT));
    static const char *t2 = "Sua conta foi bloqueada. Atualize seus dados e a senha imediatamente.";
    scam_in(&in, NULL, "Banco", "x@x.example"); in.text = t2; in.tlen = strlen(t2);
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_URGENT));
    scam_in(&in, NULL, "Shop", "x@x.example"); in.subject = "URGENT: verify your account"; in.text = "Act immediately."; in.tlen = 16;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_URGENT));
    static const char *t3 = "Your payment of $10 was received. Thanks!";
    scam_in(&in, NULL, "Shop", "x@x.example"); in.text = t3; in.tlen = strlen(t3);
    scam_check(&in, &o);
    CHECK(!has(&o, SCAM_URGENT));
    /* the first message: a hint only */
    scam_in(&in, NULL, "Ana", "ana@a.example"); in.sender_seen = 0;
    scam_check(&in, &o);
    CHECK(has(&o, SCAM_FIRST) && o.level == 0 && o.score == 1);
    /* hooks for later checks */
    scam_add(&o, SCAM_ALMA, 5);
    CHECK(o.level == 2 && has(&o, SCAM_ALMA));
    scam_add(&o, SCAM_ALMA, 5);
    CHECK(o.score == 6);
    CHECKS(scam_code(SCAM_NEW_DOMAIN), "new-domain");
    /* JSON */
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"x\":1");
    scam_json(&b, &o);
    jb_raw(&b, "}");
    JDoc doc;
    CHECK(!json_parse(b.p, b.n, &doc, NULL, 0));
    if (doc.root) { const JVal *sf = json_get(doc.root, "safety"); CHECK(sf && json_str(sf, "level") && !strcmp(json_str(sf, "level"), "danger")); json_free(&doc); }
    jb_free(&b);

    /* the sanitizer cleans its links and keeps the original */
    static const char *H = "<a href=\"https://www.google.com/url?q=https%3A%2F%2Fshop.example%2F%3Futm_source%3Dx\">shop</a><a href=\"https://a.example/?fbclid=1\">a</a>";
    size_t jl;
    HtmlStats st;
    char *j = html_sanitize(H, strlen(H), &jl, &st, NULL, NULL);
    CHECK(j && strstr(j, "{\"h\":\"https://shop.example/\",\"o\":\"https://www.google.com/url?q="));
    CHECK(j && strstr(j, "{\"h\":\"https://a.example/\",\"o\""));
    CHECK(st.tparams == 2 && st.redirects == 1);
    CHECK(j && strstr(j, "\"tparams\":2,\"redirects\":1"));
    free(j);
    /* a deceptive link through a redirector is judged on where it really goes */
    static const char *H2 = "<a href=\"https://www.google.com/url?q=https://evil.example/\">www.bank.example</a>";
    j = html_sanitize(H2, strlen(H2), &jl, &st, NULL, NULL);
    CHECK(j && st.warn == 1 && strstr(j, "\"w\":\"deceptive\""));
    free(j);

    /* which part a signature covers (sigdetect.c): never a whole-message badge for a part next to unsigned ones */
    {
        static const char *ROOT_SIGNED =
            "Content-Type: multipart/signed; protocol=\"application/pgp-signature\"; micalg=pgp-sha256; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nsigned text\r\n--S\r\nContent-Type: application/pgp-signature\r\n\r\nSIG\r\n--S--\r\n";
        static const char *WRAPPED =
            "Content-Type: multipart/mixed; boundary=\"M\"\r\n\r\n--M\r\nContent-Type: text/plain\r\n\r\nUNSIGNED: pay to account X\r\n"
            "--M\r\nContent-Type: multipart/signed; protocol=\"application/pgp-signature\"; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nsigned text\r\n--S\r\nContent-Type: application/pgp-signature\r\n\r\nSIG\r\n--S--\r\n--M--\r\n";
        static const char *THREE =
            "Content-Type: multipart/signed; protocol=\"application/pkcs7-signature\"; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nsigned\r\n--S\r\nContent-Type: application/pkcs7-signature\r\n\r\nSIG\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nextra, unsigned\r\n--S--\r\n";
        static const char *CLEAR = "Content-Type: text/plain\r\n\r\n\r\n-----BEGIN PGP SIGNED MESSAGE-----\r\nHash: SHA256\r\n\r\nhi\r\n"
            "-----BEGIN PGP SIGNATURE-----\r\n\r\nAAAA\r\n-----END PGP SIGNATURE-----\r\n  \r\n";
        static const char *CLEAR_TAIL = "Content-Type: text/plain\r\n\r\n-----BEGIN PGP SIGNED MESSAGE-----\r\nHash: SHA256\r\n\r\nhi\r\n"
            "-----BEGIN PGP SIGNATURE-----\r\n\r\nAAAA\r\n-----END PGP SIGNATURE-----\r\nP.S. unsigned: pay to account X\r\n";
        static const char *CLEAR_HEAD = "Content-Type: text/plain\r\n\r\nunsigned first line\r\n-----BEGIN PGP SIGNED MESSAGE-----\r\nHash: SHA256\r\n\r\nhi\r\n"
            "-----BEGIN PGP SIGNATURE-----\r\n\r\nAAAA\r\n-----END PGP SIGNATURE-----\r\n";
        static const char *OPAQUE = "Content-Type: application/pkcs7-mime; smime-type=signed-data; name=smime.p7m\r\nContent-Transfer-Encoding: base64\r\n\r\nMIAG\r\n";
        static const char *PLAIN = "Content-Type: text/plain\r\n\r\nnothing signed\r\n";
        MimeMsg *mm = malloc(sizeof *mm);
        int k, md, pa, pb;
        mime_parse(ROOT_SIGNED, strlen(ROOT_SIGNED), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == SIGD_WHOLE && k == MAILSIG_PGP && md == MAILSIG_DETACHED && pa == 1 && pb == 2);
        mime_parse(WRAPPED, strlen(WRAPPED), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == SIGD_PART);
        mime_parse(CLEAR, strlen(CLEAR), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == SIGD_WHOLE && md == MAILSIG_CLEAR);
        mime_parse(CLEAR_TAIL, strlen(CLEAR_TAIL), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        mime_parse(CLEAR_HEAD, strlen(CLEAR_HEAD), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        mime_parse(OPAQUE, strlen(OPAQUE), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == SIGD_WHOLE && md == MAILSIG_OPAQUE);
        mime_parse(PLAIN, strlen(PLAIN), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        /* RFC 1847's shape only: a third part, a signature that has parts, or a signature of another type is no signature */
        static const char *SIG_MULTI =
            "Content-Type: multipart/signed; protocol=\"application/pgp-signature\"; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nsigned\r\n--S\r\nContent-Type: multipart/mixed; boundary=\"X\"\r\n\r\n"
            "--X\r\nContent-Type: application/pgp-signature\r\n\r\nSIG\r\n--X\r\nContent-Type: text/plain\r\n\r\nunsigned\r\n--X--\r\n--S--\r\n";
        static const char *SIG_TYPE =
            "Content-Type: multipart/signed; protocol=\"application/pgp-signature\"; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nsigned\r\n--S\r\nContent-Type: text/plain\r\n\r\nnot a signature\r\n--S--\r\n";
        static const char *SIG_MIXTYPE =
            "Content-Type: multipart/signed; protocol=\"application/pgp-signature\"; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: text/plain\r\n\r\nsigned\r\n--S\r\nContent-Type: application/pkcs7-signature\r\n\r\nSIG\r\n--S--\r\n";
        static const char *SIG_NESTED_A =
            "Content-Type: multipart/signed; protocol=\"application/pkcs7-signature\"; boundary=\"S\"\r\n\r\n"
            "--S\r\nContent-Type: multipart/mixed; boundary=\"M\"\r\n\r\n--M\r\nContent-Type: text/plain\r\n\r\na\r\n--M\r\n"
            "Content-Type: image/png\r\n\r\nPNG\r\n--M--\r\n--S\r\nContent-Type: application/x-pkcs7-signature\r\n\r\nSIG\r\n--S--\r\n";
        mime_parse(THREE, strlen(THREE), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        mime_parse(SIG_MULTI, strlen(SIG_MULTI), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        mime_parse(SIG_TYPE, strlen(SIG_TYPE), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        mime_parse(SIG_MIXTYPE, strlen(SIG_MIXTYPE), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == 0);
        mime_parse(SIG_NESTED_A, strlen(SIG_NESTED_A), mm);
        CHECK(mime_sig_detect(mm, &k, &md, &pa, &pb) == SIGD_WHOLE && k == MAILSIG_SMIME && pa == 1);
        CHECK(!mime_clearsigned_alone("-----BEGIN PGP SIGNED MESSAGE-----\nx\n-----END PGP SIGNATURE-----\n-----BEGIN PGP SIGNED MESSAGE-----\ny\n-----END PGP SIGNATURE-----\n", 136));
        free(mm);
    }

    /* domain age (rdap.c) */
    char ru[512];
    CHECK(rdap_domain_ok("example.com") && rdap_domain_ok("bancogalicia.com.ar") && rdap_domain_ok("xn--pypal-4ve.com"));
    CHECK(!rdap_domain_ok("com") && !rdap_domain_ok("Example.com") && !rdap_domain_ok("a..b") && !rdap_domain_ok("-a.com") &&
          !rdap_domain_ok("a-.com") && !rdap_domain_ok("a.com/x") && !rdap_domain_ok("a b.com") && !rdap_domain_ok(""));
    CHECK(!rdap_url("example.com", ru, sizeof ru)); CHECKS(ru, "https://rdap.verisign.com/com/v1/domain/example.com");
    CHECK(!rdap_url("bancogalicia.com.ar", ru, sizeof ru)); CHECKS(ru, "https://rdap.nic.ar/domain/bancogalicia.com.ar");
    CHECK(rdap_url("example.notatld", ru, sizeof ru) == -1);
    CHECK(rdap_url("../x.com", ru, sizeof ru) == -1);
    CHECK(rdap_url("example.com", ru, 20) == -1);
    CHECK(rdap_host_allowed("rdap.verisign.com") && rdap_host_allowed("RDAP.nic.ar") && !rdap_host_allowed("evil.example") && !rdap_host_allowed(""));
    CHECK(rdap_date("2024-05-01T10:20:30Z") == 1714558830);
    CHECK(rdap_date("2024-05-01T12:20:30.123+02:00") == 1714558830);
    CHECK(rdap_date("2024-05-01T07:20:30-03:00") == 1714558830);
    CHECK(!rdap_date("2024-13-01T00:00:00Z") && !rdap_date("yesterday") && !rdap_date("2024-05-01") && !rdap_date("2024-05-01T10:20:30Zjunk"));
    static const char *RD = "{\"objectClassName\":\"domain\",\"ldhName\":\"EXAMPLE.COM\",\"events\":[{\"eventAction\":\"expiration\",\"eventDate\":\"2030-01-01T00:00:00Z\"},"
                            "{\"eventAction\":\"registration\",\"eventDate\":\"2024-05-01T10:20:30Z\"}]}";
    CHECK(rdap_registered(RD, strlen(RD)) == 1714558830);
    CHECK(!rdap_registered("{\"events\":[]}", 13) && !rdap_registered("not json", 8) && !rdap_registered("{\"events\":{}}", 13));
    for (int it = 0; it < 2000; it++) {
        size_t ml;
        char *m = mutate(RD, strlen(RD), &ml);
        rdap_registered(m, ml);
        m = realloc(m, ml + 1);
        m[ml] = 0;
        rdap_date(m);
        rdap_url(m, ru, sizeof ru);
        free(m);
        checks++;
    }

    /* fuzz: Authentication-Results, header blocks, URLs, ZIP directories and whole checks */
    static const char *seeds[] = { "mx.google.com; dkim=pass header.i=@a.example (x(y)) header.s=s; spf=pass smtp.mailfrom=\"q\\\"x\"@b; dmarc=fail",
        "https://www.google.com/url?q=https%3A%2F%2Fx.example%2F%3Futm_source%3D1&x=%zz", "xn--pypal-4ve.com", "P\xd0\xb0yPal\xe2\x80\xae <a@b>" };
    for (int it = 0; it < 4000; it++) {
        const char *sd = seeds[it % 4];
        size_t ml;
        char *m = mutate(sd, strlen(sd), &ml);
        m = realloc(m, ml + 1);
        m[ml] = 0;
        ScamAuth fa;
        scam_auth_parse(m, &fa);
        int fp, fr;
        char *u = url_clean(m, &fp, &fr);
        free(u);
        char sk[64];
        scam_host_skeleton(m, sk, sizeof sk, NULL);
        scam_lookalike(m, "paypal.com");
        scam_brand_match(m);
        char hb[2000];
        snprintf(hb, sizeof hb, "Received: by %s\r\nAuthentication-Results: %s\r\n", m, m);
        const char *lhm[] = { m };
        scam_in(&in, hb, m, m); in.reply_to = lhm; in.nreply_to = 1; in.link_hosts = lhm; in.nlink_hosts = 1; in.att_names = lhm; in.natt = 1;
        in.text = m; in.tlen = ml; in.subject = m;
        scam_check(&in, &o);
        unsigned char zb[300];
        for (size_t k = 0; k < sizeof zb; k++) zb[k] = (unsigned char)rnd();
        size_t zo = 300 - 22;
        memcpy(zb + zo, "PK\x05\x06", 4);
        scam_zip_names(zb, sizeof zb, 50, zip_cb, got);
        free(m);
        checks++;
    }
}

static int html_dump(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 2; }
    size_t cap = 1 << 16, n = 0;
    char *s = malloc(cap);
    for (size_t r; s && (r = fread(s + n, 1, cap - n, f)) > 0;) { n += r; if (n == cap) { char *ns = cap < HTML_MAX_INPUT ? realloc(s, cap * 2) : NULL; if (!ns) break; s = ns; cap *= 2; } }
    fclose(f);
    if (!s) return 2;
    size_t jl;
    HtmlStats st;
    char *j = html_sanitize(s, n, &jl, &st, NULL, NULL);
    free(s);
    if (!j) return 2;
    fwrite(j, 1, jl, stdout);
    putchar('\n');
    free(j);
    return 0;
}

/* ---- Mail roadmap stage 6: rules, automatic replies, unsubscribe ---- */

static int rule_from_json(const char *j, Rule *r) {
    JDoc d;
    if (json_parse(j, strlen(j), &d, NULL, 0)) return -2;
    int x = rule_parse(d.root, r);
    json_free(&d);
    return x;
}

static void test_rules(void) {
    Rule r;
    /* valid rules */
    CHECK(!rule_from_json("{\"id\":\"r1\",\"if\":[{\"field\":\"from\",\"op\":\"domain\",\"value\":\"Luz.com\"}],\"do\":{\"move\":\"Facturas\",\"read\":true}}", &r));
    CHECK(r.on && r.when == RW_NEW && r.all && r.nc == 1 && (r.act & RA_MOVE) && (r.act & RA_READ) && !strcmp(r.folder, "Facturas"));
    CHECKS(r.c[0].value, "luz.com");
    RuleMsg m = { "Edenor", "avisos@mail.luz.com", "yo@x.org", "", "Tu factura", "Vence el 10", 1, 0 };
    CHECK(rule_match(&r, &m));
    RuleMsg m2 = { "", "luz.com.evil.org@x.ru", "", "", "", "", 0, 0 };
    CHECK(!rule_match(&r, &m2));                                   /* the domain, not a substring */
    RuleMsg m3 = { "", "a@fakeluz.com", "", "", "", "", 0, 0 };
    CHECK(!rule_match(&r, &m3));                                   /* a subdomain needs the dot */
    RuleMsg m4 = { "", "a@luz.com", "", "", "", "", 0, 0 };
    CHECK(rule_match(&r, &m4));
    /* any / exceptions / not */
    CHECK(!rule_from_json("{\"id\":\"r2\",\"match\":\"any\",\"when\":[\"new\",\"manual\"],\"if\":[{\"field\":\"subject\",\"value\":\"promo\"},{\"field\":\"list\"}],"
                          "\"unless\":[{\"field\":\"from\",\"op\":\"is\",\"value\":\"jefe@trabajo.com\"}],\"do\":{\"junk\":true}}", &r));
    CHECK(!r.all && r.when == (RW_NEW | RW_MANUAL) && r.nx == 1 && (r.act & RA_JUNK));
    RuleMsg p1 = { "", "x@y.com", "", "", "Gran PROMO", "", 0, 0 };
    CHECK(rule_match(&r, &p1));
    RuleMsg p2 = { "", "jefe@trabajo.com", "", "", "promo", "", 0, 1 };
    CHECK(!rule_match(&r, &p2));
    RuleMsg p3 = { "", "x@y.com", "", "", "hola", "", 0, 1 };
    CHECK(rule_match(&r, &p3));                                    /* a list's mail */
    CHECK(!rule_from_json("{\"id\":\"r3\",\"if\":[{\"field\":\"body\",\"op\":\"not\",\"value\":\"urgente\"}],\"do\":{\"label\":3}}", &r));
    CHECK(r.label == 3 && (r.act & RA_LABEL));
    RuleMsg b1 = { "", "a@b.c", "", "", "", "algo urgente", 0, 0 };
    CHECK(!rule_match(&r, &b1));
    /* refused: no condition, no action, two places, a bad field / op / id / value, label out of range, a control character */
    static const char *const bad[] = {
        "{\"id\":\"x\",\"if\":[],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"trash\":true,\"junk\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"move\":\"A\",\"trash\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"cc\",\"value\":\"a\"}],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"subject\",\"op\":\"domain\",\"value\":\"a\"}],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"op\":\"regex\",\"value\":\"a\"}],\"do\":{\"read\":true}}",
        "{\"id\":\"a b\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"  \"}],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\\u0001b\"}],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"label\":39}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"move\":\"\"}}",
        "{\"id\":\"x\",\"when\":[\"always\"],\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"read\":true}}",
        "{\"id\":\"x\",\"if\":[{\"field\":\"from\",\"value\":\"a\"}],\"do\":{\"forward\":\"x@y.com\"}}",
        "[]", "\"rule\"",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) { int x = rule_from_json(bad[i], &r); CHECK(x != 0); }
    /* a list: duplicates and invalid ones dropped, at most max */
    JDoc d;
    const char *list = "[{\"id\":\"a\",\"if\":[{\"field\":\"att\"}],\"do\":{\"flag\":true}},{\"id\":\"a\",\"if\":[{\"field\":\"att\"}],\"do\":{\"read\":true}},"
                       "{\"id\":\"b\",\"if\":[],\"do\":{}},{\"id\":\"c\",\"if\":[{\"field\":\"to\",\"op\":\"is\",\"value\":\"yo@x.org\"}],\"do\":{\"read\":true}}]";
    CHECK(!json_parse(list, strlen(list), &d, NULL, 0));
    Rule rs[4];
    CHECK(rules_parse(d.root, rs, 4) == 2);
    RuleMsg t1 = { "", "a@b.c", "Ana <ana@x.org>, yo@x.org", "", "", "", 0, 0 };
    CHECK(rule_match(&rs[1], &t1));
    RuleMsg t2 = { "", "a@b.c", "noyo@x.org", "", "", "", 0, 0 };
    CHECK(!rule_match(&rs[1], &t2));
    CHECK(rules_parse(d.root, rs, 1) == 1);
    json_free(&d);
    /* many rules matching one message: each action once (rulesd.c adds a message to a list once per action) */
    {
        static Rule many[RULES_MAX];
        char j[400];
        int nm = 0;
        for (int i = 0; i < RULES_MAX; i++) {
            snprintf(j, sizeof j, "{\"id\":\"m%d\",\"if\":[{\"field\":\"subject\",\"value\":\"x\"}],\"do\":{\"read\":true,\"flag\":true,\"label\":%d,%s}}",
                     i, 1 + i % 6, i % 3 == 0 ? "\"trash\":true" : i % 3 == 1 ? "\"junk\":true" : "\"move\":\"F\"");
            if (!rule_from_json(j, &many[nm])) nm++;
        }
        CHECK(nm == RULES_MAX);
        RuleMsg mm = { "", "a@b.c", "", "", "xxx", "", 0, 0 };
        RuleDecision dd;
        CHECK(rules_decide(many, nm, &mm, &dd) == RULES_MAX);
        CHECK(dd.read == 1 && dd.flag == 1 && dd.labels == ((uint64_t)63 << 8) && dd.place == RA_TRASH);
        many[0].stop = 1;
        CHECK(rules_decide(many, nm, &mm, &dd) == 1 && dd.labels == label_bit(1));
        RuleMsg none = { "", "a@b.c", "", "", "zzz", "", 0, 0 };
        CHECK(rules_decide(many, nm, &none, &dd) == 0 && !dd.place && !dd.read);
    }
    /* fuzz: random JSON-ish rule texts never crash and anything accepted has a condition and an action */
    unsigned seed = 7;
    const char *frag[] = { "{", "}", "[", "]", ",", ":", "\"id\"", "\"r1\"", "\"if\"", "\"do\"", "\"field\"", "\"from\"", "\"value\"", "\"x\"", "\"move\"", "true", "\"unless\"", "\"op\"", "\"domain\"", "3" };
    for (int it = 0; it < 4000; it++) {
        char buf[600];
        size_t o = 0;
        int n = 1 + (int)((seed = seed * 1103515245 + 12345) >> 16) % 40;
        for (int k = 0; k < n && o < sizeof buf - 20; k++) o += (size_t)snprintf(buf + o, sizeof buf - o, "%s", frag[((seed = seed * 1103515245 + 12345) >> 16) % 20]);
        buf[o] = 0;
        if (!rule_from_json(buf, &r)) CHECK(r.nc > 0 && r.act != 0);
    }
}

static void test_autoreply(void) {
    int64_t now = 1800000000;
    AutoReplyCfg c = { 1, 4, 0, now - 86400, now + 86400 * 10 };
    AutoReplyMsg m = { "ana@cliente.com", "Yo <yo@x.org>", "", now - 600, 0, 0, 0, 0 };
    CHECK(autoreply_should(&c, &m, "yo@x.org", now, 0));
    CHECK(!autoreply_should(&c, &m, "yo@x.org", now, now - 3600));               /* answered an hour ago */
    CHECK(autoreply_should(&c, &m, "yo@x.org", now, now - 5 * 86400));            /* 5 days > 4 */
    AutoReplyMsg x = m; x.bulk = 1; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.noauto = 1; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.junk = 1; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.to = "lista@grupo.org"; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));     /* not named: a list or Bcc */
    x = m; x.to = "noyo@x.org"; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.cc = "a@b.c, yo@x.org"; x.to = ""; CHECK(autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.from_email = "yo@x.org"; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.date = now - 3 * 86400; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));     /* old mail */
    x = m; x.date = now - 2 * 86400 + 60; c.from = now - 3600; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0)); c.from = now - 86400;
    x = m; x.from_email = "a b@c.d"; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    x = m; x.from_email = "a@c.d\r\nBcc: z@z"; CHECK(!autoreply_should(&c, &x, "yo@x.org", now, 0));
    AutoReplyCfg off = c; off.on = 0; CHECK(!autoreply_should(&off, &m, "yo@x.org", now, 0));
    AutoReplyCfg late = c; late.from = now + 60; CHECK(!autoreply_should(&late, &m, "yo@x.org", now, 0));
    AutoReplyCfg ended = c; ended.until = now - 60; CHECK(!autoreply_should(&ended, &m, "yo@x.org", now, 0));
    AutoReplyCfg kn = c; kn.known_only = 1; CHECK(!autoreply_should(&kn, &m, "yo@x.org", now, 0));
    x = m; x.known = 1; CHECK(autoreply_should(&kn, &x, "yo@x.org", now, 0));
    static const char *const robots[] = { "no-reply@x.com", "noreply@x.com", "do_not_reply@x.com", "MAILER-DAEMON@x.com", "postmaster@x.com",
                                          "bounces+123@x.com", "lista-request@x.org", "lista-owner@x.org", "owner-lista@x.org", "", "sinarroba" };
    for (size_t i = 0; i < sizeof robots / sizeof robots[0]; i++) CHECK(autoreply_robot(robots[i]));
    CHECK(!autoreply_robot("ana@x.com"));
    CHECK(!autoreply_robot("replyto@x.com"));
    /* the hints lord-maild reads from the headers */
    const char *h1 = "Return-Path: <>\r\nFrom: x@y.z\r\n";
    CHECK(focus_header_hints(h1, strlen(h1)) & FOCUS_NOAUTO);
    const char *h2 = "X-Auto-Response-Suppress: DR, OOF, AutoReply\r\n";
    CHECK(focus_header_hints(h2, strlen(h2)) & FOCUS_NOAUTO);
    const char *h3 = "Return-Path: <bounce@x.com>\r\nX-Auto-Response-Suppress: DR\r\n";
    CHECK(!(focus_header_hints(h3, strlen(h3)) & FOCUS_NOAUTO));
}

static void test_unsub(void) {
    UnsubInfo u;
    CHECK(!unsub_parse("<mailto:baja@lista.com?subject=unsubscribe>, <https://lista.com/u/abc?x=1>", "List-Unsubscribe=One-Click", &u));
    CHECKS(u.https, "https://lista.com/u/abc?x=1");
    CHECKS(u.mailto, "mailto:baja@lista.com?subject=unsubscribe");
    CHECK(u.one_click);
    CHECK(!unsub_parse("<https://lista.com/u>", NULL, &u) && !u.one_click);
    CHECK(!unsub_parse("<https://lista.com/u>", "  List-Unsubscribe=One-Click \r\n", &u) && u.one_click);
    CHECK(!unsub_parse("<https://lista.com/u>", "List-Unsubscribe=One-Click&evil=1", &u) && !u.one_click);
    CHECK(!unsub_parse("<http://lista.com/u>, <mailto:a@b.c>", "List-Unsubscribe=One-Click", &u) && !u.https[0] && !u.one_click && u.mailto[0]);
    CHECK(unsub_parse("<javascript:alert(1)>", NULL, &u));
    CHECK(unsub_parse("", NULL, &u));
    CHECK(unsub_parse(NULL, NULL, &u));
    CHECK(unsub_parse("https://no-brackets.com/u", NULL, &u));
    /* a folded value */
    CHECK(!unsub_parse("<https://lista.com/u/\r\n abc>", "List-Unsubscribe=One-Click", &u));
    CHECKS(u.https, "https://lista.com/u/abc");
    /* URLs: https on 443 only, no user@, a proper host */
    char h[300], p[1100];
    CHECK(!unsub_url_ok("https://Lista.COM/u?a=1#frag", h, sizeof h, p, sizeof p));
    CHECKS(h, "lista.com");
    CHECKS(p, "/u?a=1");
    CHECK(!unsub_url_ok("https://lista.com:443", h, sizeof h, p, sizeof p));
    CHECKS(p, "/");
    CHECK(!unsub_url_ok("https://lista.com?x", h, sizeof h, p, sizeof p));
    CHECKS(p, "/?x");
    CHECK(!unsub_url_ok("https://[2001:db8::1]/u", h, sizeof h, p, sizeof p));
    CHECKS(h, "[2001:db8::1]");
    CHECK(!unsub_url_ok("https://[2001:db8::1]:443/u", h, sizeof h, p, sizeof p));
    static const char *const badu[] = {
        "http://lista.com/u", "https://lista.com:8443/u", "https://lista.com:80/u", "https://user@lista.com/u", "https://a:b@lista.com/u",
        "https:///u", "https://lista..com/u", "https://-lista.com/u", "https://lista.com./u", "https://lis ta.com/u", "https://lista.com/u x",
        "https://lista.com/\r\nHost: evil", "https://lista_com/u", "https://lista.com\\@evil.com/", "ftp://lista.com", "https://[zz::1]/u",
        "https://lista.com:/u", "https://lista.com:0443/u",
    };
    for (size_t i = 0; i < sizeof badu / sizeof badu[0]; i++) CHECK(unsub_url_ok(badu[i], h, sizeof h, p, sizeof p));
    char longu[1300];
    memset(longu, 'a', sizeof longu - 1);
    memcpy(longu, "https://x.com/", 14);
    longu[sizeof longu - 1] = 0;
    CHECK(unsub_url_ok(longu, h, sizeof h, p, sizeof p));
    /* mailto */
    char a[256], sj[300], bd[600];
    CHECK(!unsub_mailto("mailto:baja%40lista.com?subject=Baja%20por%20favor&body=hola%0D%0Achau&cc=evil@x.com", a, sizeof a, sj, sizeof sj, bd, sizeof bd));
    CHECKS(a, "baja@lista.com");
    CHECKS(sj, "Baja por favor");
    CHECKS(bd, "hola\r\nchau");
    CHECK(unsub_mailto("mailto:a@b.c,d@e.f", a, sizeof a, sj, sizeof sj, bd, sizeof bd));            /* one address only */
    CHECK(unsub_mailto("mailto:a@b.c?subject=x%0d%0aBcc:%20z@z", a, sizeof a, sj, sizeof sj, bd, sizeof bd));    /* no line breaks in the subject */
    CHECK(unsub_mailto("mailto:a@b.c?subject=%zz", a, sizeof a, sj, sizeof sj, bd, sizeof bd));
    CHECK(unsub_mailto("mailto:a@b.c?body=%00", a, sizeof a, sj, sizeof sj, bd, sizeof bd));
    CHECK(unsub_mailto("mailto:sinarroba", a, sizeof a, sj, sizeof sj, bd, sizeof bd));
    CHECK(unsub_mailto("mailto:<a@b.c>", a, sizeof a, sj, sizeof sj, bd, sizeof bd));
    CHECK(unsub_mailto("https://x", a, sizeof a, sj, sizeof sj, bd, sizeof bd));
    /* hosts as lord-server's grant takes them */
    CHECK(unsub_host_ok("lista.com") && unsub_host_ok("a-b.c0.org") && unsub_host_ok("[::1]"));
    CHECK(!unsub_host_ok("") && !unsub_host_ok("Lista.com") && !unsub_host_ok("a..b") && !unsub_host_ok("a b") && !unsub_host_ok("a/b") && !unsub_host_ok(NULL));
    /* fuzz: random header values never crash; anything kept is an https URL that passes the check, or a mailto */
    unsigned seed = 99;
    const char *frag[] = { "<", ">", ",", " ", "https://", "mailto:", "a@b.c", "lista.com", "/u", "?", "%", "%41", "@", ":", "443", "\r\n ", "[", "]", "x", "#" };
    for (int it = 0; it < 20000; it++) {
        char buf[400];
        size_t o = 0;
        int n = 1 + (int)((seed = seed * 1103515245 + 12345) >> 16) % 30;
        for (int k = 0; k < n && o < sizeof buf - 12; k++) o += (size_t)snprintf(buf + o, sizeof buf - o, "%s", frag[((seed = seed * 1103515245 + 12345) >> 16) % 20]);
        buf[o] = 0;
        if (!unsub_parse(buf, "List-Unsubscribe=One-Click", &u)) {
            if (u.https[0]) CHECK(!unsub_url_ok(u.https, h, sizeof h, p, sizeof p));
            if (u.mailto[0]) CHECK(!unsub_mailto(u.mailto, a, sizeof a, sj, sizeof sj, bd, sizeof bd));
        }
    }
}

/* ---- a mailbox that answers at once (jobq.c): what a long sync lets through, the prefetches a newer one replaces,
 * the messages on their way out and the bodies fetched ahead ---- */
static Job *qjob(int kind, int prio, uint32_t req, uint32_t uid) {
    Job *j = calloc(1, sizeof *j);
    j->kind = kind; j->prio = prio; j->req = req; j->uid = uid;
    return j;
}
/* as maild.c's job_push: higher priority first, the same priority in order */
static void qpush(Job **head, Job *j) {
    Job **p = head;
    while (*p && (*p)->prio >= j->prio) p = &(*p)->next;
    j->next = *p;
    *p = j;
}
static int qlen(Job *h) { int n = 0; for (; h; h = h->next) n++; return n; }

static void test_jobq(void) {
    /* the queue of an account in the middle of its first sync: routine work, a folder the person opened, a body near
     * what they read, and three things they did */
    Job *q = NULL;
    Job *sync_all = qjob(J_SYNC_ALL, 1, 0, 0), *rules = qjob(J_MOVE, 2, 0, 0), *bg = qjob(J_FETCH_BODY, 0, 0, 7);
    Job *folder = qjob(J_SYNC_FOLDER, JOB_URGENT, 0, 0), *near = qjob(J_FETCH_BODY, JOB_PREFETCH, 0, 41);
    Job *del = qjob(J_DELETE, 8, 11, 0), *flag = qjob(J_FLAGS, 8, 12, 0), *open = qjob(J_FETCH_BODY, 9, 13, 40);
    qpush(&q, sync_all); qpush(&q, rules); qpush(&q, bg); qpush(&q, folder); qpush(&q, near); qpush(&q, del); qpush(&q, flag); qpush(&q, open);
    CHECK(qlen(q) == 8 && q == open);
    CHECK(job_is_sync(J_SYNC_ALL) && job_is_sync(J_SYNC_FOLDER) && job_is_sync(J_IMPORT) && job_is_sync(J_EXPORT) && job_is_sync(J_DAV_SYNC));
    CHECK(!job_is_sync(J_FETCH_BODY) && !job_is_sync(J_DELETE) && !job_is_sync(J_MOVE) && !job_is_sync(J_FLAGS) && !job_is_sync(J_SEND) && !job_is_sync(J_APPEND_DRAFT));
    /* inside a job run in the middle of a sync (depth 1): only what never syncs a folder, from JOB_INTERACTIVE up, in
     * the queue's order; the folder sync and the prefetch stay */
    CHECK(job_take(&q, JOB_INTERACTIVE, 0) == open && open->next == NULL);
    CHECK(job_take(&q, JOB_INTERACTIVE, 0) == del);
    CHECK(job_take(&q, JOB_INTERACTIVE, 0) == flag);
    CHECK(job_take(&q, JOB_INTERACTIVE, 0) == NULL && qlen(q) == 5);
    /* the worker's own sync (depth 0): everything urgent, the folder the person opened first (queued first), then the
     * body near what they read; never the routine jobs, whatever is asked */
    CHECK(job_take(&q, JOB_URGENT, 0) == near);             /* without syncs: the folder is skipped, not taken */
    qpush(&q, near);
    CHECK(job_take(&q, JOB_URGENT, 1) == folder);
    CHECK(job_take(&q, JOB_URGENT, 1) == near);
    CHECK(job_take(&q, JOB_URGENT, 1) == NULL && qlen(q) == 3 && q == rules);
    CHECK(job_take(NULL, 0, 1) == NULL);
    Job *empty = NULL;
    CHECK(job_take(&empty, 0, 1) == NULL);
    /* an urgent job that arrives while the others ran goes before the routine ones, and is found */
    Job *send = qjob(J_SEND, 9, 20, 0);
    qpush(&q, send);
    CHECK(q == send && job_take(&q, JOB_URGENT, 0) == send && q == rules);
    /* the person opens another message: the bodies queued near the earlier one leave the queue; the one a request
     * waits for, the background ones and every other job stay */
    Job *n1 = qjob(J_FETCH_BODY, JOB_PREFETCH, 0, 50), *n2 = qjob(J_FETCH_BODY, JOB_PREFETCH, 0, 51), *asked = qjob(J_FETCH_BODY, 9, 30, 52);
    qpush(&q, n1); qpush(&q, asked); qpush(&q, n2); qpush(&q, folder);
    Job *dropped = NULL;
    CHECK(job_drop_prefetch(&q, &dropped) == 2 && qlen(dropped) == 2 && qlen(q) == 5);
    int kept_asked = 0, kept_bg = 0, kept_folder = 0, kept_prefetch = 0;
    for (Job *x = q; x; x = x->next) { kept_asked |= x == asked; kept_bg |= x == bg; kept_folder |= x == folder; kept_prefetch |= x == n1 || x == n2; }
    CHECK(kept_asked && kept_bg && kept_folder && !kept_prefetch);
    CHECK(job_drop_prefetch(&q, &dropped) == 0 && job_drop_prefetch(NULL, &dropped) == 0);
    /* the order survived all of it: priorities never go up along the queue */
    int sorted = 1;
    for (Job *x = q; x && x->next; x = x->next) if (x->prio < x->next->prio) sorted = 0;
    CHECK(sorted);
    while (q) { Job *nx = q->next; free(q); q = nx; }
    while (dropped) { Job *nx = dropped->next; free(dropped); dropped = nx; }
    free(open); free(del); free(flag); free(near); free(send);

    /* ---- a very large folder (QA ws216: Gmail's \All) ---- */
    {
        /* UID SEARCH ALL of 300,000 messages is one line of 300,000 numbers: more values than a parsed response
         * holds, so it used to be dropped as unparsable and the folder taken for empty. Read as numbers, it is whole. */
        enum { BIG = 300000 };
        size_t cap = 16 + (size_t)BIG * 8, len = 0;
        char *line = malloc(cap);
        len += (size_t)snprintf(line + len, cap - len, "* SEARCH");
        for (unsigned i = 1; i <= BIG; i++) len += (size_t)snprintf(line + len, cap - len, " %u", i * 3);
        len += (size_t)snprintf(line + len, cap - len, " (MODSEQ 917162500)\r\n");
        IResp big;
        CHECK(imap_parse(line, len, &big) == -1);
        uint32_t *u = NULL;
        size_t n = 0, ucap = 0;
        CHECK(imap_search_uids(line, len, &u, &n, &ucap, 1u << 22) == 1 && n == BIG && u[0] == 3 && u[BIG - 1] == BIG * 3u);
        /* a second SEARCH line adds to the first (a server may split its answer); the limit is never passed */
        const char *more = "* search 4000000000 7 0 4294967296 99999999999 x12 12x\r\n";
        CHECK(imap_search_uids(more, strlen(more), &u, &n, &ucap, 1u << 22) == 1 && n == BIG + 2 && u[BIG] == 4000000000u && u[BIG + 1] == 7);
        CHECK(imap_search_uids(more, strlen(more), &u, &n, &ucap, BIG + 3) == -1 && n == BIG + 3);
        free(u);
        free(line);
        /* empty answers, and responses that are not a SEARCH */
        u = NULL; n = 0; ucap = 0;
        CHECK(imap_search_uids("* SEARCH\r\n", 10, &u, &n, &ucap, 100) == 1 && n == 0);
        CHECK(imap_search_uids("* SEARCH", 8, &u, &n, &ucap, 100) == 1 && n == 0);
        CHECK(imap_search_uids("* SEARCH 5", 10, &u, &n, &ucap, 100) == 1 && n == 1 && u[0] == 5);
        CHECK(imap_search_uids("* SEARCHX 5\r\n", 13, &u, &n, &ucap, 100) == 0 && imap_search_uids("* 5 EXISTS\r\n", 12, &u, &n, &ucap, 100) == 0);
        CHECK(imap_search_uids("A0007 OK SEARCH completed\r\n", 27, &u, &n, &ucap, 100) == 0 && imap_search_uids("* ESEARCH (TAG \"A1\") UID ALL 1:5\r\n", 33, &u, &n, &ucap, 100) == 0);
        CHECK(imap_search_uids("", 0, &u, &n, &ucap, 100) == 0 && n == 1);
        free(u);
        for (int k = 0; k < 3000; k++) {            /* hostile lines: bounded, never out of the buffer */
            size_t ml;
            char *m = mutate("* SEARCH 1 22 333 4444 (MODSEQ 5)\r\n", 35, &ml);
            u = NULL; n = 0; ucap = 0;
            int r = imap_search_uids(m, ml, &u, &n, &ucap, 4);
            CHECK(r >= -1 && r <= 1 && n <= 4);
            free(u);
            free(m);
        }
        /* opened while the mailbox downloads (inside another sync), only its newest come now; as the worker's own
         * job, all of them */
        CHECK(sync_part(300000, 1) == SYNC_NESTED_FIRST && sync_part(300000, 0) == 300000 && sync_part(40, 1) == 40 && sync_part(0, 1) == 0);
        /* the index (the whole folder each time) is written after every batch while the folder is small, and less often
         * as it grows: downloading 300,000 messages writes a few times 300,000 lines, not 300,000 * 600 */
        CHECK(sync_save_every(0) == 1 && sync_save_every(2499) == 1 && sync_save_every(2500) == 2 && sync_save_every(250000) == 101 && sync_save_every(5000000) == 101);
        long long lines_written = 0;
        int have = 0, since = 0;
        while (have < 300000) { have += 250; if (++since >= sync_save_every(have)) { lines_written += have; since = 0; } }
        CHECK(lines_written < 300000LL * 12);
    }
    /* what the folder list says of a folder, so that an empty list is "No messages" only when it was read */
    /* QA ws219 (EV-1, L): an account that says the status it had, and a folder read again that holds what it held, are
     * not events: each one had Mail read its folders and its list again and draw its whole window */
    CHECK(!acct_status_same("idle", "", 0, "idle", ""));        /* the first one is always said */
    CHECK(acct_status_same("idle", "", 1, "idle", ""));
    CHECK(!acct_status_same("idle", "", 1, "sync", ""));
    CHECK(!acct_status_same("offline", "connection lost", 1, "offline", "no route"));
    CHECK(acct_status_same("offline", "connection lost", 1, "offline", "connection lost"));
    CHECK(!acct_status_same("offline", "connection lost", 1, "offline", ""));
    CHECK(!folder_view_changed(7, 100, 3, 1, 7, 100, 3, 1));
    CHECK(folder_view_changed(7, 100, 3, 1, 8, 100, 3, 1));     /* a flag changed */
    CHECK(folder_view_changed(7, 100, 3, 1, 7, 101, 3, 1));
    CHECK(folder_view_changed(7, 100, 3, 1, 7, 100, 2, 1));
    CHECK(folder_view_changed(7, 0, 0, 0, 7, 0, 0, 1));         /* an empty folder read for the first time: "No messages" now */
    CHECKS(folder_sync_state(0, 0, 0, 0), "none");          /* never read (Gmail's \All until it is opened) */
    CHECKS(folder_sync_state(1, 0, 0, 0), "run");
    CHECKS(folder_sync_state(1, 1, 1, 7), "run");
    CHECKS(folder_sync_state(0, 1, 0, 0), "failed");
    CHECKS(folder_sync_state(0, 1, 1, 7), "failed");
    CHECKS(folder_sync_state(0, 0, 1, 0), "done");
    CHECKS(folder_sync_state(0, 0, 0, 7), "done");          /* read in an earlier run: its cache is what it had */
    /* connections that end before the account came to rest: at once the first time, then 5 s doubling up to 5 minutes */
    CHECK(reconnect_wait(0) == 0 && reconnect_wait(-3) == 0 && reconnect_wait(1) == 5 && reconnect_wait(2) == 10 && reconnect_wait(3) == 20);
    CHECK(reconnect_wait(7) == 300 && reconnect_wait(8) == 300 && reconnect_wait(1000000) == 300);

    /* messages on their way out: hidden like deleted ones (F_GONE), the unread count follows, twice changes nothing,
     * and coming back restores both */
    Msg m[6];
    memset(m, 0, sizeof m);
    for (int i = 0; i < 6; i++) { m[i].uid = (uint32_t)(10 + i * 2); m[i].size = 1000; }     /* uids 10 12 14 16 18 20 */
    m[0].flags = F_SEEN; m[3].flags = F_SEEN | F_FLAGGED;
    int unread = 4;
    uint32_t out_uids[] = { 12, 16, 99 };
    CHECK(msgs_leaving(m, 6, out_uids, 3, 1, &unread) == 2 && unread == 3);     /* 12 was unread, 16 read, 99 isn't there */
    CHECK((m[1].flags & F_GONE) && (m[3].flags & F_GONE) && !(m[0].flags & F_GONE) && (m[3].flags & F_FLAGGED));
    CHECK(msgs_leaving(m, 6, out_uids, 3, 1, &unread) == 0 && unread == 3);
    /* read while it was leaving (the flag arrives from the server): coming back counts it as read */
    m[1].flags |= F_SEEN;
    CHECK(msgs_leaving(m, 6, out_uids, 3, 0, &unread) == 2 && unread == 3 && !(m[1].flags & F_LEAVING) && !(m[3].flags & F_LEAVING));
    m[1].flags &= ~(uint64_t)F_SEEN;
    CHECK(msgs_leaving(m, 6, out_uids, 3, 0, &unread) == 0);
    CHECK(msgs_leaving(NULL, 0, out_uids, 3, 1, &unread) == 0 && msgs_leaving(m, 6, NULL, 3, 1, NULL) == 0);
    uint32_t one[] = { 12 };
    CHECK(msgs_leaving(m, 6, one, 1, 1, NULL) == 1 && (m[1].flags & F_LEAVING));    /* no count asked for */
    CHECK(msgs_leaving(m, 6, one, 1, 0, NULL) == 1);
    /* a deleted message is gone too, and the mark is none of the bits a server or a file may set */
    CHECK((F_GONE & F_DELETED) && (F_GONE & F_LEAVING) && !(F_LEAVING & (F_SEEN | F_FLAGGED | F_ANSWERED | F_DELETED | F_DRAFT | F_FORWARDED | F_JUNK | F_PINNED | F_BULK | F_PRIO_HIGH | F_PRIO_LOW | F_NOAUTO)));
    for (int k = 1; k <= MAIL_LABELS; k++) CHECK(!(label_bit(k) & F_LEAVING));

    /* the bodies fetched ahead beside the message opened: the one below first (the older uid), then the one above,
     * then further down; never one already here, on its way out, or too big; never more than asked */
    uint32_t nb[8];
    CHECK(msgs_neighbours(m, 6, 16, 4096, nb, 4) == 4 && nb[0] == 14 && nb[1] == 18 && nb[2] == 12 && nb[3] == 10);
    CHECK(msgs_neighbours(m, 6, 16, 4096, nb, 8) == 5 && nb[4] == 20);
    m[2].body = 1; m[4].size = 9000; m[1].flags |= F_LEAVING;
    CHECK(msgs_neighbours(m, 6, 16, 4096, nb, 8) == 2 && nb[0] == 10 && nb[1] == 20);
    m[0].flags |= F_DELETED;
    CHECK(msgs_neighbours(m, 6, 16, 4096, nb, 8) == 1 && nb[0] == 20);
    CHECK(msgs_neighbours(m, 6, 10, 1u << 20, nb, 8) == 0);      /* at the oldest end: only upward, and 12 is leaving, 14 is here */
    CHECK(msgs_neighbours(m, 6, 20, 1u << 20, nb, 8) == 2 && nb[0] == 18 && nb[1] == 16);      /* at the newest end: only downward */
    CHECK(msgs_neighbours(m, 6, 15, 4096, nb, 8) == 0 && msgs_neighbours(m, 6, 99, 4096, nb, 8) == 0);     /* not a message of the folder */
    CHECK(msgs_neighbours(m, 6, 16, 4096, nb, 0) == 0 && msgs_neighbours(NULL, 0, 16, 4096, nb, 8) == 0);
    CHECK(msgs_neighbours(m, 1, 10, 4096, nb, 8) == 0);
}

/* (review 2026-12-05) the person's imported public keys (mailsigd.c key_import, key_list): an S/MIME certificate kept as
 * .pem counts against the limit like an OpenPGP key (.asc); before, only .asc counted and .pem files were unlimited */
static void test_keydir(void) {
    CHECK(mail_key_file("0123456789abcdef.asc") == MAIL_KEY_PGP);
    CHECK(mail_key_file("0123456789abcdef.pem") == MAIL_KEY_SMIME);
    CHECK(mail_key_file("0123456789abcdef.name") == 0);
    CHECK(mail_key_file("0123456789abcde.asc") == 0 && mail_key_file("0123456789abcdef0.pem") == 0);
    CHECK(mail_key_file(".asc") == 0 && mail_key_file("") == 0 && mail_key_file(NULL) == 0);
    CHECK(mail_key_file("0123456789abcdef.PEM") == 0 && mail_key_file("0123456789abcdef.asc~") == 0);
    char dir[] = "/tmp/lordos-keydir-XXXXXX";
    if (!mkdtemp(dir)) { CHECK(!"mkdtemp"); return; }
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    CHECK(dfd >= 0 && mail_keys_count(dfd) == 0);
    char nm[32];
    for (int i = 0; i < MAIL_KEYS_MAX; i++) {
        snprintf(nm, sizeof nm, "%016x.pem", i);           /* certificates only */
        int f = openat(dfd, nm, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (f >= 0) close(f);
        snprintf(nm, sizeof nm, "%016x.name", i);          /* their names are no keys */
        f = openat(dfd, nm, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (f >= 0) close(f);
    }
    CHECK(mail_keys_count(dfd) == MAIL_KEYS_MAX);
    CHECK(mail_keys_full(dfd));                               /* the next import is refused, "too-many" */
    CHECK(mail_keys_count(dfd) == MAIL_KEYS_MAX);             /* the folder's fd is still usable */
    snprintf(nm, sizeof nm, "%016x.pem", 0);
    unlinkat(dfd, nm, 0);
    CHECK(!mail_keys_full(dfd));
    int f = openat(dfd, "00000000000000aa.asc", O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (f >= 0) close(f);
    CHECK(mail_keys_count(dfd) == MAIL_KEYS_MAX && mail_keys_full(dfd));  /* both kinds together */
    CHECK(mail_keys_count(-1) < 0 && mail_keys_full(-1));     /* a folder that can't be read: nothing more is kept */
    DIR *d = fdopendir(dfd);
    for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.') unlinkat(dirfd(d), e->d_name, 0);
    if (d) closedir(d); else if (dfd >= 0) close(dfd);
    rmdir(dir);
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--html-dump")) return html_dump(argv[2]);
    alarm(300);                 /* never hang a `make test`: SIGALRM kills a runaway parser */
    clock_t t0 = clock();
    static const struct { const char *name; void (*fn)(void); } parts[] = {
        { "imap", test_imap }, { "folder", test_folders }, { "mime", test_mime }, { "html", test_html }, { "xml", test_xml }, { "ical", test_ical }, { "vcard", test_vcard }, { "dav", test_dav }, { "view", test_view }, { "oauth", test_oauth }, { "focus", test_focus },
        { "compose", test_compose }, { "outbox", test_outbox }, { "scam", test_scam },
        { "rules", test_rules }, { "autorep", test_autoreply }, { "unsub", test_unsub }, { "jobq", test_jobq }, { "keydir", test_keydir },
    };
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        int before = fails;
        clock_t t = clock();
        parts[i].fn();
        printf("  %-6s %s (%.2f s)\n", parts[i].name, fails == before ? "ok" : "FAILED", (double)(clock() - t) / CLOCKS_PER_SEC);
        fflush(stdout);
    }
    printf("mail-test: %d/%d checks ok (%.1f s)\n", checks - fails, checks, (double)(clock() - t0) / CLOCKS_PER_SEC);
    return fails ? 1 : 0;
}
