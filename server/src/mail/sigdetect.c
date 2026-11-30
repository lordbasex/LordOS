/* sigdetect.c — which part of a message a signature covers (sigdetect.h). */
#include "sigdetect.h"
#include "mailsigp.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char HEAD[] = "-----BEGIN PGP SIGNED MESSAGE-----";
static const char TAIL[] = "-----END PGP SIGNATURE-----";

static const char *find(const char *h, size_t n, const char *needle) {
    size_t nl = strlen(needle);
    for (size_t i = 0; i + nl <= n; i++) if (h[i] == needle[0] && !memcmp(h + i, needle, nl)) return h + i;
    return NULL;
}

int mime_clearsigned_alone(const char *t, size_t n) {
    if (!t) return 0;
    size_t i = 0;
    while (i < n && isspace((unsigned char)t[i])) i++;
    if (n - i < sizeof HEAD - 1 || memcmp(t + i, HEAD, sizeof HEAD - 1)) return 0;
    if (find(t + i + 1, n - i - 1, HEAD)) return 0;                 /* a second signed block */
    const char *end = NULL;
    for (const char *p = t + i; (p = find(p, (size_t)(t + n - p), TAIL)); p++) end = p;
    if (!end) return 0;
    for (const char *p = end + sizeof TAIL - 1; p < t + n; p++) if (!isspace((unsigned char)*p)) return 0;
    return 1;
}

static int protocol_kind(const MimePart *p) {
    char ct[600], proto[80] = "";
    if (mime_header(p->hdr, p->hlen, "Content-Type", ct, sizeof ct)) mime_param(ct, "protocol", proto, sizeof proto);
    for (char *c = proto; *c; c++) *c = (char)tolower((unsigned char)*c);
    if (!strcmp(proto, "application/pgp-signature")) return MAILSIG_PGP;
    if (!strcmp(proto, "application/pkcs7-signature") || !strcmp(proto, "application/x-pkcs7-signature")) return MAILSIG_SMIME;
    return 0;
}

/* the signature part's own type agrees with the protocol parameter */
static int sig_type_ok(const MimePart *b, int k) {
    if (strcmp(b->type, "application")) return 0;
    if (k == MAILSIG_PGP) return !strcmp(b->subtype, "pgp-signature");
    return !strcmp(b->subtype, "pkcs7-signature") || !strcmp(b->subtype, "x-pkcs7-signature");
}

static int opaque_signed(const MimePart *p) {
    if (strcmp(p->type, "application") || (strcmp(p->subtype, "pkcs7-mime") && strcmp(p->subtype, "x-pkcs7-mime"))) return 0;
    char ct[600], st[40] = "";
    if (mime_header(p->hdr, p->hlen, "Content-Type", ct, sizeof ct)) mime_param(ct, "smime-type", st, sizeof st);
    for (char *c = st; *c; c++) *c = (char)tolower((unsigned char)*c);
    return !strcmp(st, "signed-data");
}

static int clearsigned_part(const MimePart *p) {
    if (strcmp(p->type, "text") || strcmp(p->subtype, "plain") || !strcmp(p->disposition, "attachment") || p->blen < 34 || p->blen > (4u << 20)) return 0;
    size_t n;
    char *t = mime_decode_body(p, &n);
    int r = t && mime_clearsigned_alone(t, n);
    free(t);
    return r;
}

int mime_sig_detect(const MimeMsg *mm, int *kind, int *mode, int *pa, int *pb) {
    if (!mm || mm->nparts < 1) return 0;
    for (int i = 0; i < mm->nparts; i++) {
        const MimePart *p = &mm->parts[i];
        int scope = i == 0 ? SIGD_WHOLE : SIGD_PART;
        if (!strcmp(p->type, "multipart") && !strcmp(p->subtype, "signed")) {
            /* RFC 1847: exactly two parts, the signed one (with whatever it holds) and the signature, a single part of the
             * type the protocol parameter names; anything else is not a signature at all */
            int k = protocol_kind(p), a = -1, b = -1, kids = 0, leaf = 1;
            for (int j = i + 1; j < mm->nparts; j++) if (mm->parts[j].parent == i) { kids++; if (a < 0) a = j; else if (b < 0) b = j; }
            for (int j = 0; b >= 0 && j < mm->nparts; j++) if (mm->parts[j].parent == b) leaf = 0;
            if (k && kids == 2 && leaf && sig_type_ok(&mm->parts[b], k) && !mm->truncated) {
                *kind = k; *mode = MAILSIG_DETACHED; *pa = a; *pb = b;
                return scope;
            }
            continue;
        }
        if (opaque_signed(p)) { *kind = MAILSIG_SMIME; *mode = MAILSIG_OPAQUE; *pa = i; *pb = -1; return scope; }
        if (clearsigned_part(p)) {
            *kind = MAILSIG_PGP; *mode = MAILSIG_CLEAR; *pa = i; *pb = -1;
            return i == 0 && mm->nparts == 1 ? SIGD_WHOLE : SIGD_PART;
        }
    }
    return 0;
}
