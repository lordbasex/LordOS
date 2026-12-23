/* cryptod.c — lord-maild's side of signing and encrypting (docs/MAIL-SIGN-ENCRYPT.md): it builds the MIME (RFC 3156
 * PGP/MIME, RFC 8551 S/MIME, RFC 9788 header protection) and asks lord-server for each lord-mailpriv job (MR_CRYPTO),
 * waiting for its answer (MQ_CRYPTORES). lord-maild never holds a private key and links no cryptography: it sees the MIME
 * it built, what comes back signed or encrypted, and a decrypted message while it is shown (memory only, never the
 * cache). The private-key jobs run only on a grant the person's own action in Mail gave lord-server (mail/mailkeys.c). */
#include "maild.h"
#include "proto.h"
#include "mime.h"
#include "compose.h"
#include "../doc/wire.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define OUT_MAX (64u << 20)

/* ---- waiting for lord-server ---- */

typedef struct { uint32_t id; int done, fd; char *json; } CPend;
static CPend cp[8];
static pthread_mutex_t cmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ccv = PTHREAD_COND_INITIALIZER;
static uint32_t next_id = 1;

void crypto_on_result(uint32_t id, const char *json, size_t len, int *fds, int nfds) {
    pthread_mutex_lock(&cmu);
    for (int i = 0; i < 8; i++) {
        if (cp[i].id != id || cp[i].done) continue;
        cp[i].done = 1;
        cp[i].json = json ? strndup(json, len) : NULL;
        if (nfds >= 1) { cp[i].fd = fds[0]; fds[0] = -1; }
    }
    pthread_cond_broadcast(&ccv);
    pthread_mutex_unlock(&cmu);
}

/* One job: 0 with *res (malloc'd JSON) and, if out, the output (malloc'd, ≤ OUT_MAX, may be NULL); -1 no answer. The fds
 * are closed here. */
static int call(const char *json, int *fds, int nfds, char **res, char **out, size_t *ol) {
    *res = NULL;
    if (out) { *out = NULL; *ol = 0; }
    pthread_mutex_lock(&cmu);
    int slot = -1;
    for (int i = 0; i < 8; i++) if (!cp[i].id) { slot = i; break; }
    uint32_t id = 0;
    if (slot >= 0) { id = next_id++; if (!id) id = next_id++; cp[slot] = (CPend){ id, 0, -1, NULL }; }
    pthread_mutex_unlock(&cmu);
    int ok = 1;
    for (int i = 0; i < nfds; i++) if (fds[i] < 0) ok = 0;
    if (!id || !ok) {
        for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]);
        if (id) { pthread_mutex_lock(&cmu); cp[slot].id = 0; pthread_mutex_unlock(&cmu); }
        return -1;
    }
    channel_send_fds(MR_CRYPTO, id, json, strlen(json), fds, nfds);
    for (int i = 0; i < nfds; i++) close(fds[i]);
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 90;
    pthread_mutex_lock(&cmu);
    while (!cp[slot].done) if (pthread_cond_timedwait(&ccv, &cmu, &dl) == ETIMEDOUT) break;
    int done = cp[slot].done;
    char *j = cp[slot].json;
    int fd = cp[slot].fd;
    cp[slot] = (CPend){ 0, 0, -1, NULL };
    pthread_mutex_unlock(&cmu);
    if (!done) return -1;
    *res = j ? j : strdup("{\"error\":\"answer\"}");
    if (fd >= 0) {
        struct stat st;
        if (out && !fstat(fd, &st) && st.st_size >= 0 && (size_t)st.st_size <= OUT_MAX && (*out = malloc((size_t)st.st_size + 1))) {
            ssize_t r = pread(fd, *out, (size_t)st.st_size, 0);
            if (r != st.st_size) { free(*out); *out = NULL; }
            else { (*out)[r] = 0; *ol = (size_t)r; }
        }
        close(fd);
    }
    return 0;
}

/* the error code of a JSON answer ({"error"} or {"ans":{"error"}}), or NULL when it is not an error */
static const char *err_of(const char *res, char *buf, size_t cap) {
    const char *e = res ? strstr(res, "\"error\":\"") : NULL;
    if (!res) { snprintf(buf, cap, "helper"); return buf; }
    if (!e) return NULL;
    e += 9;
    size_t n = strcspn(e, "\"");
    snprintf(buf, cap, "%.*s", (int)(n < 31 ? n : 31), e);
    return buf;
}

static int addrs_fd_h(const char *const *a, const int *hid, int n) {
    JBuf b;
    jb_init(&b);
    for (int i = 0; i < n; i++) { if (hid && hid[i]) jb_raw(&b, "bcc:"); jb_raw(&b, a[i]); jb_raw(&b, "\n"); }
    int fd = b.oom ? -1 : doc_memfd("lord-maild-rcpt", b.p ? b.p : "", b.n);
    jb_free(&b);
    return fd;
}
static int addrs_fd(const char *const *a, int n) { return addrs_fd_h(a, NULL, n); }

/* ---- building the MIME ---- */

/* the header block of raw as lines (each with its folded continuations), and where the body starts */
typedef struct { const char *p; size_t n; } Line;

static int header_lines(const char *raw, size_t rl, Line *out, int max, const char **body, size_t *bl) {
    const char *h, *b;
    size_t hl, bll;
    mime_split(raw, rl, &h, &hl, &b, &bll);
    *body = b;
    *bl = bll;
    int n = 0;
    for (size_t i = 0; i < hl && n < max;) {
        size_t s = i;
        for (;;) {
            const char *nl = memchr(h + i, '\n', hl - i);
            i = nl ? (size_t)(nl - h) + 1 : hl;
            if (i >= hl || (h[i] != ' ' && h[i] != '\t')) break;
        }
        if (i > s) out[n++] = (Line){ h + s, i - s };
    }
    return n;
}

static int is_hdr(const Line *l, const char *name) {
    size_t n = strlen(name);
    return l->n > n && !strncasecmp(l->p, name, n) && l->p[n] == ':';
}

static int is_entity(const Line *l) { return is_hdr(l, "Content-Type") || is_hdr(l, "Content-Transfer-Encoding") || is_hdr(l, "Content-Disposition"); }

static const char *const PROTECTED[] = { "Subject", "From", "To", "Cc", "Reply-To", "Date", "Message-ID", "In-Reply-To", "References", NULL };
static int is_protected(const Line *l) { for (int i = 0; PROTECTED[i]; i++) if (is_hdr(l, PROTECTED[i])) return 1; return 0; }

static void add_line(JBuf *b, const Line *l) {
    jb_rawn(b, l->p, l->n);
    if (!l->n || l->p[l->n - 1] != '\n') jb_raw(b, "\r\n");
}

/* a Content-Type line with ; hp="…" added (RFC 9788) */
static void add_ct_hp(JBuf *b, const Line *l, const char *hp) {
    size_t n = l->n;
    while (n && (l->p[n - 1] == '\n' || l->p[n - 1] == '\r')) n--;
    jb_rawn(b, l->p, n);
    jb_printf(b, ";\r\n hp=\"%s\"\r\n", hp);
}

static void boundary(char *out, size_t cap, const char *tag) {
    unsigned char r[12];
    if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) memset(r, 0x5a, sizeof r);
    int o = snprintf(out, cap, "lordos-%s-", tag);
    for (size_t i = 0; i < sizeof r && (size_t)o + 2 < cap; i++) o += snprintf(out + o, cap - (size_t)o, "%02x", r[i]);
}

/* the legend in the multipart/encrypted preamble: plain lines, nothing that could be a boundary */
static void add_legend(JBuf *b, const char *legend) {
    if (!legend) return;
    size_t n = strnlen(legend, 1501);
    if (n > 1500) return;
    const char *p = legend;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        while (l && p[l - 1] == '\r') l--;
        if (l < 2 || p[0] != '-' || p[1] != '-') {
            for (size_t i = 0; i < l; i++) if ((unsigned char)p[i] < 0x20 && p[i] != '\t') goto next;
            jb_rawn(b, p, l > 990 ? 990 : l);
            jb_raw(b, "\r\n");
        }
    next:
        p = e ? e + 1 : p + strlen(p);
    }
}

static char *b64_lines(const char *d, size_t n, size_t *ol) { return b64_encode((const unsigned char *)d, n, 1, ol); }

/* the recipients; hid[i] = 1 for one that is only in Bcc (encrypted to as a hidden recipient, so To and Cc can't see it) */
static int recipients(const JVal *m, const char **out, int *hid, int max) {
    int n = 0;
    const char *lists[] = { "to", "cc", "bcc" };
    for (int l = 0; l < 3; l++) {
        const JVal *arr = json_get(m, lists[l]);
        for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x; x = x->next) {
            const char *e = json_str(x, "email");
            if (!compose_email_ok(e)) continue;
            int dup = 0;
            for (int k = 0; k < n && !dup; k++) dup = !strcasecmp(out[k], e);
            if (dup) continue;
            if (n >= max) return -1;
            hid[n] = l == 2;
            out[n++] = e;
        }
    }
    return n;
}

/* the person's own OpenPGP public key for this address (vault list via lord-server; never one whose private part was lost:
 * nobody could read what is encrypted for it), as Autocrypt keydata (the armor's
 * base64, folded); malloc'd or NULL */
static char *autocrypt_keydata(const char *email) {
    char *res = NULL;
    if (call("{\"job\":\"list\"}", NULL, 0, &res, NULL, NULL) || !res) { free(res); return NULL; }
    JDoc d;
    char *kd = NULL;
    if (!json_parse(res, strlen(res), &d, NULL, 0)) {
        const JVal *keys = json_get(d.root, "keys");
        double best = -1;
        const char *pub = NULL;
        for (const JVal *k = keys && keys->type == J_ARR ? keys->kid : NULL; k; k = k->next) {
            const char *e = json_str(k, "email"), *kind = json_str(k, "kind");
            if (!e || strcasecmp(e, email) || !kind || strcmp(kind, "pgp") || json_bool(k, "revoked", 0) || json_bool(k, "trash", 0) || json_bool(k, "lost", 0)) continue;
            if (json_num(k, "created", 0) > best) { best = json_num(k, "created", 0); pub = json_str(k, "pub"); }
        }
        if (pub) {
            /* the armor's base64 lines: after the blank line, before the "=XXXX" checksum */
            const char *s = strstr(pub, "\n\n"), *s2 = strstr(pub, "\r\n\r\n");
            if (s2 && (!s || s2 < s)) s = s2 + 4; else if (s) s += 2;
            JBuf b;
            jb_init(&b);
            for (const char *p = s; p && *p && *p != '=' && *p != '-';) {
                const char *e = strchr(p, '\n');
                size_t l = e ? (size_t)(e - p) : strlen(p);
                while (l && (p[l - 1] == '\r')) l--;
                if (l) { if (b.n) jb_raw(&b, "\r\n "); jb_rawn(&b, p, l); }
                p = e ? e + 1 : NULL;
            }
            if (!b.oom && b.n) kd = strndup(b.p, b.n);
            jb_free(&b);
        }
        json_free(&d);
    }
    free(res);
    return kd;
}

int crypto_transform(Account *a, const JVal *m, char **raw, size_t *rl, char *err, size_t ecap) {
    const JVal *c = json_get(m, "crypto");
    if (!c || c->type != J_OBJ) return 0;
    const char *sg = json_str(c, "sign");
    int sign = sg && !strcmp(sg, "pgp") ? 1 : sg && !strcmp(sg, "smime") ? 2 : 0;
    int enc = json_bool(c, "encrypt", 0);
    const char *ek = json_str(c, "kind");
    int smime = sign ? sign == 2 : ek && !strcmp(ek, "smime");
    if (sign && enc && smime != (sign == 2)) { snprintf(err, ecap, "kinds"); return -1; }
    int attach = json_bool(c, "attachKey", 0) && !smime;
    if (!sign && !enc && !attach) return 0;
    Line L[200];
    const char *body;
    size_t bl;
    int nl = header_lines(*raw, *rl, L, 200, &body, &bl);
    int ct = -1;
    for (int i = 0; i < nl; i++) if (is_hdr(&L[i], "Content-Type")) { ct = i; break; }
    if (ct < 0) { snprintf(err, ecap, "compose"); return -1; }
    pthread_mutex_lock(&G);
    char email[256];
    snprintf(email, sizeof email, "%s", a->email);
    pthread_mutex_unlock(&G);
    char acct[48];
    snprintf(acct, sizeof acct, "%s", a->id);
    char *kd = attach ? autocrypt_keydata(email) : NULL;
    if (!sign && !enc) {
        /* only the Autocrypt header */
        if (!kd) return 0;
        JBuf o;
        jb_init(&o);
        for (int i = 0; i < nl; i++) add_line(&o, &L[i]);
        jb_printf(&o, "Autocrypt: addr=%s; keydata=\r\n %s\r\n\r\n", email, kd);
        jb_rawn(&o, body, bl);
        free(kd);
        if (o.oom) { jb_free(&o); snprintf(err, ecap, "memory"); return -1; }
        free(*raw);
        *raw = o.p; *rl = o.n;
        return 0;
    }
    const char *hp = enc ? "cipher" : "clear";
    /* 1. the entity: its Content-* lines (with hp), the protected header fields, the body */
    JBuf ent;
    jb_init(&ent);
    for (int i = 0; i < nl; i++) if (is_entity(&L[i])) { if (i == ct && !sign) add_ct_hp(&ent, &L[i], hp); else add_line(&ent, &L[i]); }
    if (!sign) for (int i = 0; i < nl; i++) if (is_protected(&L[i])) add_line(&ent, &L[i]);
    jb_raw(&ent, "\r\n");
    jb_rawn(&ent, body, bl);
    char *res = NULL, *out = NULL;
    size_t ol = 0;
    char e2[40], j[400];
    JBuf inner;
    jb_init(&inner);
    char ctline[400] = "";
    if (sign) {
        snprintf(j, sizeof j, "{\"job\":\"sign-%s\",\"acct\":\"%s\"}", smime ? "smime" : "pgp", acct);
        int fds[1] = { ent.oom ? -1 : doc_memfd("lord-maild-entity", ent.p, ent.n) };
        if (call(j, fds, 1, &res, &out, &ol) || err_of(res, e2, sizeof e2) || !out) {
            snprintf(err, ecap, "%s", res && err_of(res, e2, sizeof e2) ? e2 : "helper");
            free(res); free(out); jb_free(&ent); free(kd);
            return -1;
        }
        free(res);
        char bd[64];
        boundary(bd, sizeof bd, "signed");
        snprintf(ctline, sizeof ctline, smime ? "Content-Type: multipart/signed; protocol=\"application/pkcs7-signature\"; micalg=sha-256;\r\n boundary=\"%s\"\r\n"
                                              : "Content-Type: multipart/signed; micalg=pgp-sha256; protocol=\"application/pgp-signature\";\r\n boundary=\"%s\"\r\n", bd);
        /* the root of what is encrypted carries the protected header fields (RFC 9788) */
        if (enc) {
            size_t cl = strlen(ctline);
            if (cl >= 2) ctline[cl - 2] = 0;
            snprintf(ctline + strlen(ctline), sizeof ctline - strlen(ctline), ";\r\n hp=\"cipher\"\r\n");
            jb_raw(&inner, ctline);
            for (int i = 0; i < nl; i++) if (is_protected(&L[i])) add_line(&inner, &L[i]);
        } else jb_raw(&inner, ctline);
        jb_raw(&inner, "\r\n");
        jb_raw(&inner, smime ? "This is an S/MIME signed message\r\n" : "This is an OpenPGP/MIME signed message (RFC 4880 and 3156)\r\n");
        jb_printf(&inner, "--%s\r\n", bd);
        jb_rawn(&inner, ent.p, ent.n);
        jb_printf(&inner, "\r\n--%s\r\n", bd);
        if (smime) {
            size_t b64l;
            char *b64 = b64_lines(out, ol, &b64l);
            jb_raw(&inner, "Content-Type: application/pkcs7-signature; name=\"smime.p7s\"\r\nContent-Transfer-Encoding: base64\r\n"
                           "Content-Disposition: attachment; filename=\"smime.p7s\"\r\n\r\n");
            if (b64) jb_rawn(&inner, b64, b64l);
            free(b64);
        } else {
            jb_raw(&inner, "Content-Type: application/pgp-signature; name=\"signature.asc\"\r\nContent-Description: OpenPGP digital signature\r\n"
                           "Content-Disposition: attachment; filename=\"signature.asc\"\r\n\r\n");
            jb_rawn(&inner, out, ol);
        }
        jb_printf(&inner, "\r\n--%s--\r\n", bd);
        free(out);
        out = NULL;
    } else jb_rawn(&inner, ent.p, ent.n);
    jb_free(&ent);
    if (inner.oom) { jb_free(&inner); free(kd); snprintf(err, ecap, "memory"); return -1; }
    JBuf o;
    jb_init(&o);
    if (!enc) {
        /* signed only: the outer header fields, then the multipart/signed (its Content-Type is the first line of inner) */
        for (int i = 0; i < nl; i++) if (!is_entity(&L[i])) add_line(&o, &L[i]);
        if (kd) jb_printf(&o, "Autocrypt: addr=%s; keydata=\r\n %s\r\n", email, kd);
        jb_rawn(&o, inner.p, inner.n);
    } else {
        const char *rc[300];
        int hid[300] = { 0 };
        int nr = recipients(m, rc, hid, 300), nbcc = 0;
        for (int i = 0; i < nr; i++) nbcc += hid[i];
        if (nr < 1 || nr > 64) { jb_free(&inner); jb_free(&o); free(kd); snprintf(err, ecap, nr > 64 ? "too-many-recipients" : "no-recipients"); return -1; }
        /* S/MIME names every recipient in the message (CMS RecipientInfo): with Bcc it is refused, never sent revealing them */
        if (smime && nbcc) { jb_free(&inner); jb_free(&o); free(kd); snprintf(err, ecap, "bcc-smime"); return -1; }
        snprintf(j, sizeof j, "{\"job\":\"encrypt-%s\",\"acct\":\"%s\"}", smime ? "smime" : "pgp", acct);
        int fds[3] = { doc_memfd("lord-maild-inner", inner.p, inner.n), smime ? mail_pubkeys_fd(1) : mail_pubkeys_fd(0), addrs_fd_h(rc, hid, nr) };
        jb_free(&inner);
        if (call(j, fds, 3, &res, &out, &ol) || err_of(res, e2, sizeof e2) || !out) {
            snprintf(err, ecap, "%s", res && err_of(res, e2, sizeof e2) ? e2 : "helper");
            free(res); free(out); jb_free(&o); free(kd);
            return -1;
        }
        free(res);
        /* the outer header fields; the Subject is "[...]" outside (RFC 9788), the real one only inside */
        for (int i = 0; i < nl; i++) {
            if (is_entity(&L[i])) continue;
            if (is_hdr(&L[i], "Subject")) { jb_raw(&o, "Subject: [...]\r\n"); continue; }
            add_line(&o, &L[i]);
        }
        if (kd) jb_printf(&o, "Autocrypt: addr=%s; keydata=\r\n %s\r\n", email, kd);
        if (smime) {
            size_t b64l;
            char *b64 = b64_lines(out, ol, &b64l);
            jb_raw(&o, "Content-Type: application/pkcs7-mime; smime-type=enveloped-data; name=\"smime.p7m\"\r\nContent-Transfer-Encoding: base64\r\n"
                       "Content-Disposition: attachment; filename=\"smime.p7m\"\r\n\r\n");
            if (b64) jb_rawn(&o, b64, b64l);
            free(b64);
        } else {
            char bd[64];
            boundary(bd, sizeof bd, "encrypted");
            jb_printf(&o, "Content-Type: multipart/encrypted; protocol=\"application/pgp-encrypted\";\r\n boundary=\"%s\"\r\n\r\n", bd);
            add_legend(&o, json_str(c, "legend"));
            jb_printf(&o, "\r\n--%s\r\nContent-Type: application/pgp-encrypted\r\nContent-Description: PGP/MIME version identification\r\n\r\nVersion: 1\r\n\r\n", bd);
            jb_printf(&o, "--%s\r\nContent-Type: application/octet-stream; name=\"encrypted.asc\"\r\nContent-Description: OpenPGP encrypted message\r\n"
                          "Content-Disposition: inline; filename=\"encrypted.asc\"\r\n\r\n", bd);
            jb_rawn(&o, out, ol);
            jb_printf(&o, "\r\n--%s--\r\n", bd);
        }
        free(out);
    }
    jb_free(&inner);
    free(kd);
    if (o.oom) { jb_free(&o); snprintf(err, ecap, "memory"); return -1; }
    free(*raw);
    *raw = o.p;
    *rl = o.n;
    return 0;
}

/* ---- Mail's requests ---- */

/* {"op":"crypto-keys"} → the public parts of the person's keys; {"op":"crypto-create","acct","name","days"} → a new
 * OpenPGP key into the vault; {"op":"crypto-lookup","acct","kind","emails":[…]} → which have a public key (its own
 * thread: they wait for lord-server) */
void crypto_request(uint32_t id, const char *op, const JVal *args) {
    char *res = NULL, j[600], e2[40];
    if (!strcmp(op, "crypto-keys")) {
        if (call("{\"job\":\"list\"}", NULL, 0, &res, NULL, NULL) || !res) { free(res); reply_err(id, "helper", ""); return; }
        if (err_of(res, e2, sizeof e2)) { reply_err(id, e2, ""); free(res); return; }
        JBuf b; jb_init(&b); jb_raw(&b, res); free(res); reply_done(id, &b);
        return;
    }
    const char *acct = json_str(args, "acct");
    Account *a = acct_get(acct);
    if (!a) { reply_err(id, "bad-args", ""); return; }
    if (!strcmp(op, "crypto-create")) {
        JBuf q;
        jb_init(&q);
        jb_raw(&q, "{\"job\":\"gen-pgp\",\"acct\":"); jb_str(&q, a->id);
        jb_raw(&q, ",\"name\":"); jb_str(&q, json_str(args, "name") ? json_str(args, "name") : "");
        double days = json_num(args, "days", 730);
        jb_printf(&q, ",\"days\":%d}", days >= 0 && days <= 3650 ? (int)days : 730);
        int bad = q.oom || call(q.p, NULL, 0, &res, NULL, NULL) || !res;
        jb_free(&q);
        if (bad) { free(res); reply_err(id, "helper", ""); return; }
        if (err_of(res, e2, sizeof e2)) { reply_err(id, e2, ""); free(res); return; }
        JBuf b; jb_init(&b); jb_raw(&b, res); free(res); reply_done(id, &b);
        return;
    }
    if (!strcmp(op, "crypto-lookup")) {
        const char *kind = json_str(args, "kind");
        int smime = kind && !strcmp(kind, "smime");
        const char *em[64];
        int n = 0;
        const JVal *arr = json_get(args, "emails");
        for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x && n < 64; x = x->next) if (x->type == J_STR && compose_email_ok(x->str)) em[n++] = x->str;
        if (!n) { JBuf b; jb_init(&b); jb_raw(&b, "{\"has\":\"\"}"); reply_done(id, &b); return; }
        snprintf(j, sizeof j, "{\"job\":\"lookup-%s\",\"acct\":\"%s\"}", smime ? "smime" : "pgp", a->id);
        int fds[2] = { mail_pubkeys_fd(smime), addrs_fd(em, n) };
        if (call(j, fds, 2, &res, NULL, NULL) || !res) { free(res); reply_err(id, "helper", ""); return; }
        if (err_of(res, e2, sizeof e2)) { reply_err(id, e2, ""); free(res); return; }
        JBuf b; jb_init(&b); jb_raw(&b, res); free(res); reply_done(id, &b);
        return;
    }
    reply_err(id, "unknown-op", op);
}

/* a decryption for msgview.c: the plaintext (malloc'd) and the answer's JSON, or -1 with err */
int crypto_decrypt(Account *a, int smime, const char *from, const char *cipher, size_t cl, char **plain, size_t *pl, char **ans, char *err, size_t ecap) {
    char j[200], e2[40], fl[300];
    snprintf(j, sizeof j, "{\"job\":\"decrypt-%s\",\"acct\":\"%s\"}", smime ? "smime" : "pgp", a->id);
    snprintf(fl, sizeof fl, "%s\n", from && compose_email_ok(from) ? from : "");
    /* OpenPGP: the person's public keys and the From address, for the signature inside (bound to From like any other) */
    int fds[3] = { doc_memfd("lord-maild-cipher", cipher, cl), smime ? -1 : mail_pubkeys_fd(0), smime ? -1 : doc_memfd("lord-maild-from", fl, strlen(fl)) };
    char *res = NULL;
    *plain = NULL;
    *ans = NULL;
    if (call(j, fds, smime ? 1 : 3, &res, plain, pl) || !res) { free(res); free(*plain); *plain = NULL; snprintf(err, ecap, "helper"); return -1; }
    if (err_of(res, e2, sizeof e2) || !*plain) { snprintf(err, ecap, "%s", err_of(res, e2, sizeof e2) ? e2 : "helper"); free(res); free(*plain); *plain = NULL; return -1; }
    *ans = res;
    return 0;
}
