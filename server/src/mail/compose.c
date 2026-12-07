/* compose.c — the outgoing message in MIME (see compose.h). Headers are encoded (RFC 2047/2231), bodies go out as
 * quoted-printable, attachments and inline images as base64 read from the fds lord-server opened for the files the
 * person picked (or, for signature images, from lord-maild's own cache). Nothing typed is passed through as a
 * header: addresses, Content-IDs and types are validated here. */
#include "compose.h"
#include "mime.h"
#include "../doc/wire.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

int compose_email_ok(const char *e) {
    if (!e || !*e || strlen(e) > 254) return 0;
    const char *at = strchr(e, '@');
    if (!at || at == e || !at[1] || strchr(at + 1, '@')) return 0;
    for (const char *c = e; *c; c++) if ((unsigned char)*c <= 0x20 || *c == '<' || *c == '>' || *c == ',' || *c == ';' || *c == '"' || *c == '\\' || *c == 0x7f) return 0;
    return 1;
}

int compose_cid_ok(const char *cid) {
    size_t n = cid ? strlen(cid) : 0;
    if (!n || n > 64) return 0;
    for (const char *c = cid; *c; c++) if (!isalnum((unsigned char)*c) && *c != '.' && *c != '_' && *c != '-') return 0;
    return 1;
}

int sigimg_id_ok(const char *id) {
    if (!id || strlen(id) != 20) return 0;
    for (int i = 0; i < 16; i++) if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return 0;
    return id[16] == '.' && (!strcmp(id + 17, "png") || !strcmp(id + 17, "jpg") || !strcmp(id + 17, "gif"));
}

const char *img_sniff_ext(const unsigned char *d, size_t n) {
    if (!d) return NULL;
    if (n >= 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) return "png";
    if (n >= 3 && d[0] == 0xff && d[1] == 0xd8 && d[2] == 0xff) return "jpg";
    if (n >= 6 && (!memcmp(d, "GIF87a", 6) || !memcmp(d, "GIF89a", 6))) return "gif";
    if (n >= 14 && d[0] == 'B' && d[1] == 'M') return "bmp";
    return NULL;
}

void sigimg_name(const unsigned char *d, size_t n, const char *ext, char *out, size_t cap) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= d[i]; h *= 1099511628211ull; }
    snprintf(out, cap, "%016llx.%s", (unsigned long long)h, ext ? ext : "png");
}

static void rand_hex(char *out, size_t bytes) {
    unsigned char r[32];
    if (bytes > sizeof r) bytes = sizeof r;
    if (getrandom(r, bytes, 0) != (ssize_t)bytes) for (size_t i = 0; i < bytes; i++) r[i] = (unsigned char)(rand() ^ (int)time(NULL));
    for (size_t i = 0; i < bytes; i++) sprintf(out + i * 2, "%02x", r[i]);
}

static void hdr(JBuf *b, const char *name, const char *value) {
    if (!value || !*value) return;
    char *e = mime_encode_header(value);
    if (!e) return;
    jb_raw(b, name);
    jb_raw(b, ": ");
    jb_raw(b, e);
    jb_raw(b, "\r\n");
    free(e);
}

static void addr_hdr(JBuf *b, const char *name, const JVal *list) {
    if (!list || list->type != J_ARR || !list->kid) return;
    int first = 1;
    for (const JVal *x = list->kid; x; x = x->next) {
        const char *e = json_str(x, "email");
        if (!compose_email_ok(e)) continue;
        /* a name that looks like an address is not written: "a@b.example" <other@elsewhere.example> shows the wrong
         * address to whoever reads the header (the compose window drops it too: apps/mail/recipientmodel.js) */
        const char *nm = json_str(x, "name");
        if (nm && strpbrk(nm, "@<>")) nm = NULL;
        char *f = mime_format_addr(nm, e);
        if (!f) continue;
        if (first) { jb_raw(b, name); jb_raw(b, ": "); }
        else jb_raw(b, ",\r\n ");
        jb_raw(b, f);
        free(f);
        first = 0;
    }
    if (!first) jb_raw(b, "\r\n");
}

/* The compose ribbon's options (Mail: Importance, receipts, reactions, Reply-To): m.options =
 * { importance: "high" | "low", readReceipt: bool, deliveryReceipt: bool, noReactions: bool, replyTo: "a@b" }.
 * Every value is checked here and only fixed header text or an address that passed compose_email_ok is written: a
 * value of another type, an unknown importance or a bad address writes nothing, and unknown keys are ignored. The
 * read-receipt request names the sender's own address (the From line's), never one from the request. */
static const JVal *options_of(const JVal *m) {
    const JVal *o = json_get(m, "options");
    return o && o->type == J_OBJ ? o : NULL;
}

int compose_wants_dsn(const JVal *m) {
    const JVal *o = options_of(m);
    return json_bool(m, "dsn", 0) == 1 || (o && json_bool(o, "deliveryReceipt", 0) == 1);
}

/* EHLO's answer (its lines one after another, each ending in LF) offers kw: a line's whole first word, in any case */
int compose_smtp_cap(const char *caps, const char *kw) {
    size_t kl = strlen(kw);
    for (const char *l = caps; l && *l;) {
        if (!strncasecmp(l, kw, kl) && (l[kl] == '\r' || l[kl] == '\n' || l[kl] == ' ' || !l[kl])) return 1;
        l = strchr(l, '\n');
        if (l) l++;
    }
    return 0;
}

static void options_hdrs(JBuf *b, const char *email, const JVal *m) {
    const JVal *o = options_of(m);
    if (!o) return;
    const char *rt = json_str(o, "replyTo");
    if (rt && compose_email_ok(rt)) jb_printf(b, "Reply-To: <%s>\r\n", rt);
    const char *imp = json_str(o, "importance");
    if (imp && !strcmp(imp, "high")) jb_raw(b, "Importance: high\r\nX-Priority: 1 (Highest)\r\n");
    else if (imp && !strcmp(imp, "low")) jb_raw(b, "Importance: low\r\nX-Priority: 5 (Lowest)\r\n");
    if (json_bool(o, "readReceipt", 0) == 1) jb_printf(b, "Disposition-Notification-To: <%s>\r\n", email);
    if (json_bool(o, "noReactions", 0) == 1) jb_raw(b, "x-ms-reactions: disallow\r\n");
}

static void text_part(JBuf *b, const char *type, const char *text, const char *extra_params) {
    jb_printf(b, "Content-Type: %s; charset=utf-8%s\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n", type, extra_params ? extra_params : "");
    size_t ql;
    char *q = qp_encode(text ? text : "", text ? strlen(text) : 0, &ql);
    if (q) { jb_raw(b, q); free(q); }
    jb_raw(b, "\r\n");
}

static char *read_fd(int fd, size_t *n, size_t max) {
    struct stat st;
    *n = 0;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || (size_t)st.st_size > max) return NULL;
    char *buf = malloc((size_t)st.st_size + 1);
    if (!buf) return NULL;
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = pread(fd, buf + got, (size_t)st.st_size - got, (off_t)got);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
        got += (size_t)r;
    }
    *n = got;
    return buf;
}

static void pct(JBuf *b, const char *s) {
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || strchr("!#$&+-.^_`|~", c)) { char t[2] = { (char)c, 0 }; jb_raw(b, t); }
        else jb_printf(b, "%%%02X", c);
    }
}

typedef struct {
    char *data;
    size_t n;
    char name[256];
    char type[100];
    char cid[72];          /* "" = a real attachment */
} Part;

static void free_parts(Part *p, int n) { for (int i = 0; i < n; i++) free(p[i].data); free(p); }

static void file_part(JBuf *b, const char *bnd, const Part *p, int inl) {
    jb_printf(b, "--%s\r\nContent-Type: %s; name=\"", bnd, p->type);
    char *en = mime_encode_header(p->name);
    if (en) { jb_raw(b, en); free(en); }
    jb_printf(b, "\"\r\nContent-Disposition: %s; filename*=UTF-8''", inl ? "inline" : "attachment");
    pct(b, p->name);
    jb_raw(b, "\r\nContent-Transfer-Encoding: base64\r\n");
    if (inl) jb_printf(b, "Content-ID: <%s>\r\n", p->cid);
    jb_raw(b, "\r\n");
    size_t el;
    char *e64 = b64_encode((const unsigned char *)p->data, p->n, 1, &el);
    if (!e64) { b->oom = 1; return; }
    jb_raw(b, e64);
    free(e64);
}

static int cid_taken(const Part *p, int n, const char *cid) {
    for (int i = 0; i < n; i++) if (p[i].cid[0] && !strcmp(p[i].cid, cid)) return 1;
    return 0;
}

char *compose_build(const char *full_name, const char *email, const JVal *m, const int *fds, int nfds,
                    ComposeSigLoad sig, void *su, time_t now, size_t *olen, char *msgid, size_t mcap,
                    int *natt, char *err, size_t ecap) {
    if (natt) *natt = 0;
    if (!compose_email_ok(email)) { snprintf(err, ecap, "bad sender address"); return NULL; }
    if (nfds < 0) nfds = 0;
    const char *text = json_str(m, "text"), *html = json_str(m, "html");
    const char *ics = json_str(m, "calendar"), *icsm = json_str(m, "calendarMethod");
    const JVal *atts = json_get(m, "attachments"), *sigs = json_get(m, "sigImages");
    int has_html = html && *html;
    if (sigs && sigs->type != J_ARR && sigs->type != J_NULL) { snprintf(err, ecap, "bad sigImages"); return NULL; }
    int nsig = sigs && sigs->type == J_ARR ? (int)sigs->len : 0;
    if (nsig > COMPOSE_SIG_MAX) { snprintf(err, ecap, "too many signature images"); return NULL; }
    Part *parts = calloc((size_t)(nfds + nsig + 1), sizeof *parts);
    if (!parts) { snprintf(err, ecap, "memory"); return NULL; }
    int np = 0;
    size_t total = 0;
    /* the files, in the order of their fds */
    const JVal *x = atts && atts->type == J_ARR ? atts->kid : NULL;
    for (int i = 0; i < nfds; i++, x = x ? x->next : NULL) {
        Part *p = &parts[np];
        const JVal *cv = x ? json_get(x, "cid") : NULL;
        if (cv && cv->type != J_NULL) {
            if (cv->type != J_STR || !compose_cid_ok(cv->str) || cid_taken(parts, np, cv->str)) { free_parts(parts, np); snprintf(err, ecap, "bad cid"); return NULL; }
            snprintf(p->cid, sizeof p->cid, "%s", cv->str);
        }
        p->data = read_fd(fds[i], &p->n, COMPOSE_ATT_MAX);
        if (!p->data) { free_parts(parts, np); snprintf(err, ecap, "attachment %d is too big or unreadable", i + 1); return NULL; }
        np++;
        total += p->n * 4 / 3;
        if (total > COMPOSE_TOTAL_MAX) { free_parts(parts, np); snprintf(err, ecap, "the message is too big"); return NULL; }
        mime_safe_filename(x && json_str(x, "name") ? json_str(x, "name") : "attachment", p->name, sizeof p->name);
        const char *type = x && json_str(x, "type") ? json_str(x, "type") : "application/octet-stream";
        int type_ok = strlen(type) < 100 && strchr(type, '/') && !strpbrk(type, "\r\n;\"\\ \t");
        snprintf(p->type, sizeof p->type, "%s", type_ok ? type : "application/octet-stream");
        if (!has_html) p->cid[0] = 0;            /* no HTML to show it in: a plain attachment */
    }
    /* signature images from our cache: only where there is HTML to show them */
    int si = 0;
    for (const JVal *s = nsig ? sigs->kid : NULL; s; s = s->next, si++) {
        const char *cid = json_str(s, "cid"), *id = json_str(s, "id");
        if (!compose_cid_ok(cid) || cid_taken(parts, np, cid)) { free_parts(parts, np); snprintf(err, ecap, "bad cid"); return NULL; }
        if (!sigimg_id_ok(id)) { free_parts(parts, np); snprintf(err, ecap, "bad signature image"); return NULL; }
        if (!has_html) continue;
        Part *p = &parts[np];
        p->data = sig ? sig(id, &p->n, su) : NULL;
        if (!p->data || !p->n || p->n > SIGIMG_MAX_BYTES) { free(p->data); p->data = NULL; free_parts(parts, np); snprintf(err, ecap, "signature image missing"); return NULL; }
        np++;
        total += p->n * 4 / 3;
        if (total > COMPOSE_TOTAL_MAX) { free_parts(parts, np); snprintf(err, ecap, "the message is too big"); return NULL; }
        snprintf(p->cid, sizeof p->cid, "%s", cid);
        snprintf(p->name, sizeof p->name, "signature-%d.%s", si + 1, id + 17);
        snprintf(p->type, sizeof p->type, "image/%s", !strcmp(id + 17, "jpg") ? "jpeg" : id + 17);
    }
    int ninline = 0, nreal = 0;
    for (int i = 0; i < np; i++) { if (parts[i].cid[0]) ninline++; else nreal++; }
    if (natt) *natt = nreal;

    JBuf b;
    jb_init(&b);
    char date[64];
    mime_format_date(now, date, sizeof date);
    jb_printf(&b, "Date: %s\r\n", date);
    char *from = mime_format_addr(full_name, email);
    if (!from) { free_parts(parts, np); jb_free(&b); snprintf(err, ecap, "memory"); return NULL; }
    jb_printf(&b, "From: %s\r\n", from);
    free(from);
    addr_hdr(&b, "To", json_get(m, "to"));
    addr_hdr(&b, "Cc", json_get(m, "cc"));
    hdr(&b, "Subject", json_str(m, "subject"));
    const char *dom = strchr(email, '@') + 1;
    char rnd[40];
    rand_hex(rnd, 16);
    snprintf(msgid, mcap, "<%s@%s>", rnd, dom);
    jb_printf(&b, "Message-ID: %s\r\n", msgid);
    const char *irt = json_str(m, "inReplyTo"), *refs = json_str(m, "references");
    /* threading headers: ids only (no line breaks smuggled in) */
    if (irt && *irt && !strpbrk(irt, "\r\n")) jb_printf(&b, "In-Reply-To: %.*s\r\n", 998, irt);
    if (refs && *refs && !strpbrk(refs, "\r\n")) jb_printf(&b, "References: %.*s\r\n", 3000, refs);
    jb_raw(&b, "MIME-Version: 1.0\r\nX-Mailer: LordOS Mail\r\n");
    if (!json_bool(m, "autoReply", 0)) options_hdrs(&b, email, m);
    /* (stage 6) an automatic reply says so (RFC 3834), so the other side's software doesn't answer it */
    if (json_bool(m, "autoReply", 0)) jb_raw(&b, "Auto-Submitted: auto-replied\r\nX-Auto-Response-Suppress: All\r\n");
    char bm[64], br[64], ba[64];
    rand_hex(rnd, 12);
    snprintf(bm, sizeof bm, "=_lordos_m_%s", rnd);
    rand_hex(rnd, 12);
    snprintf(br, sizeof br, "=_lordos_r_%s", rnd);
    rand_hex(rnd, 12);
    snprintf(ba, sizeof ba, "=_lordos_a_%s", rnd);
    int mixed = nreal > 0;
    int related = ninline > 0 && has_html;
    int alt = has_html || (ics && *ics);
    if (mixed) jb_printf(&b, "Content-Type: multipart/mixed; boundary=\"%s\"\r\n\r\nThis is a multi-part message in MIME format.\r\n--%s\r\n", bm, bm);
    if (related) jb_printf(&b, "Content-Type: multipart/related; type=\"multipart/alternative\"; boundary=\"%s\"\r\n\r\n--%s\r\n", br, br);
    if (alt) {
        jb_printf(&b, "Content-Type: multipart/alternative; boundary=\"%s\"\r\n\r\n", ba);
        jb_printf(&b, "--%s\r\n", ba);
        text_part(&b, "text/plain", text, NULL);
        if (has_html) { jb_printf(&b, "--%s\r\n", ba); text_part(&b, "text/html", html, NULL); }
        if (ics && *ics) {
            char mp[48];
            snprintf(mp, sizeof mp, "; method=%s", icsm && !strcmp(icsm, "REPLY") ? "REPLY" : icsm && !strcmp(icsm, "CANCEL") ? "CANCEL" : "REQUEST");
            jb_printf(&b, "--%s\r\n", ba);
            text_part(&b, "text/calendar", ics, mp);
        }
        jb_printf(&b, "--%s--\r\n", ba);
    } else text_part(&b, "text/plain", text, NULL);
    if (related) {
        for (int i = 0; i < np; i++) if (parts[i].cid[0]) file_part(&b, br, &parts[i], 1);
        jb_printf(&b, "--%s--\r\n", br);
    }
    for (int i = 0; i < np; i++) if (!parts[i].cid[0]) file_part(&b, bm, &parts[i], 0);
    if (mixed) jb_printf(&b, "--%s--\r\n", bm);
    free_parts(parts, np);
    if (b.oom || b.n > COMPOSE_TOTAL_MAX + ((size_t)1 << 20)) { int oom = b.oom; jb_free(&b); snprintf(err, ecap, oom ? "memory" : "the message is too big"); return NULL; }
    *olen = b.n;
    return b.p;
}
