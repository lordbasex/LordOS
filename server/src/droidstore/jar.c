/* (LordOS copy of LordOS-bridge store/fdroid/jar.c, d37c4d9; keep the two in step.) */
/* jar.c — see jar.h. */
#include "jar.h"
#include "../pkg/crypto.h"
#include "inflate.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); goto fail; } while (0)

/* ---- small helpers ---- */

uint32_t jar_crc32(const uint8_t *p, size_t n) {
    static uint32_t tab[256];
    static int ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            tab[i] = c;
        }
        ready = 1;
    }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) c = tab[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

long jar_b64(const char *in, size_t n, uint8_t *out, size_t cap) {
    if (n % 4) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 4) {
        uint32_t v = 0;
        int pad = 0;
        for (int k = 0; k < 4; k++) {
            char c = in[i + k];
            int d;
            if (c >= 'A' && c <= 'Z') d = c - 'A';
            else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
            else if (c >= '0' && c <= '9') d = c - '0' + 52;
            else if (c == '+') d = 62;
            else if (c == '/') d = 63;
            else if (c == '=' && i + 4 == n && k >= 2) { d = 0; pad++; }
            else return -1;
            if (pad && c != '=') return -1;
            v = v << 6 | (uint32_t)d;
        }
        uint8_t b[3] = { (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
        for (int k = 0; k < 3 - pad; k++) {
            if (o >= cap) return -1;
            out[o++] = b[k];
        }
    }
    return (long)o;
}

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ---- ZIP ---- */

typedef struct { char name[201]; uint8_t *data; size_t size; } Ent;

static int name_ok(const char *s, size_t n) {
    if (!n || n > 200 || s[0] == '/') return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7f || c == '\\' || c == ':') return 0;
    }
    if (strstr(s, "..") || strstr(s, "//")) return 0;
    return 1;
}

static void free_ents(Ent *e, int n) { for (int i = 0; i < n; i++) free(e[i].data); }

static int zip_read(const uint8_t *buf, size_t len, Ent *ents, int *nents, char *why, size_t why_n) {
    int n = 0;
    *nents = 0;
    if (len < 22 || len > JAR_MAX) WHY("the jar is empty or over %u bytes", JAR_MAX);
    size_t eocd = (size_t)-1;
    size_t lo = len > 22 + 65535 ? len - 22 - 65535 : 0;
    for (size_t i = len - 22 + 1; i-- > lo;) {
        if (le32(buf + i) == 0x06054b50 && i + 22 + le16(buf + i + 20) == len) { eocd = i; break; }
    }
    if (eocd == (size_t)-1) WHY("no end of central directory");
    const uint8_t *e = buf + eocd;
    if (le16(e + 4) || le16(e + 6) || le16(e + 8) != le16(e + 10)) WHY("a multi-disk zip");
    unsigned cnt = le16(e + 10);
    uint32_t cdsize = le32(e + 12), cdoff = le32(e + 16);
    if (!cnt || cnt > JAR_ENTRIES_MAX) WHY("%u entries (1 to %d allowed)", cnt, JAR_ENTRIES_MAX);
    if (cdoff == 0xffffffffu || (uint64_t)cdoff + cdsize > eocd) WHY("the central directory is outside the file");
    size_t p = cdoff, cdend = cdoff + cdsize;
    for (unsigned k = 0; k < cnt; k++) {
        if (p + 46 > cdend || le32(buf + p) != 0x02014b50) WHY("a bad central directory entry");
        const uint8_t *c = buf + p;
        unsigned flags = le16(c + 8), method = le16(c + 10);
        uint32_t crc = le32(c + 16), csize = le32(c + 20), usize = le32(c + 24);
        unsigned nlen = le16(c + 28), xlen = le16(c + 30), clen = le16(c + 32), disk = le16(c + 34);
        uint32_t loff = le32(c + 42);
        if (p + 46 + (size_t)nlen + xlen + clen > cdend) WHY("a central entry runs past the directory");
        if (flags & 0x41) WHY("an encrypted entry");
        if (method != 0 && method != 8) WHY("compression method %u", method);
        if (disk) WHY("a multi-disk entry");
        if (csize == 0xffffffffu || usize == 0xffffffffu || loff == 0xffffffffu) WHY("a Zip64 entry");
        if (usize > JAR_ENTRY_MAX) WHY("an entry over %u bytes", JAR_ENTRY_MAX);
        if (method == 0 && csize != usize) WHY("a stored entry whose sizes differ");
        char name[201];
        if (nlen > 200) WHY("a name over 200 bytes");
        memcpy(name, c + 46, nlen);
        name[nlen] = 0;
        if (strlen(name) != nlen || !name_ok(name, nlen)) WHY("an unsafe entry name");
        for (int j = 0; j < n; j++) if (!strcmp(ents[j].name, name)) WHY("two entries named %s", name);
        /* the local header */
        if ((uint64_t)loff + 30 > cdoff || le32(buf + loff) != 0x04034b50) WHY("a bad local header for %s", name);
        const uint8_t *l = buf + loff;
        unsigned lnlen = le16(l + 26), lxlen = le16(l + 28);
        if (le16(l + 8) != method || lnlen != nlen || memcmp(l + 30, name, nlen)) WHY("local and central headers of %s disagree", name);
        if (!(flags & 8) && (le32(l + 14) != crc || le32(l + 18) != csize || le32(l + 22) != usize))
            WHY("local and central sizes of %s disagree", name);
        size_t doff = (size_t)loff + 30 + lnlen + lxlen;
        if (doff > cdoff || csize > cdoff - doff) WHY("the data of %s runs past the archive", name);
        uint8_t *out = malloc(usize ? usize : 1);
        if (!out) WHY("out of memory");
        ents[n].data = out;
        ents[n].size = usize;
        snprintf(ents[n].name, sizeof ents[n].name, "%s", name);
        n++;
        if (method == 0) memcpy(out, buf + doff, usize);
        else if (lb_inflate(buf + doff, csize, out, usize) != (long)usize) WHY("%s doesn't inflate to its size", name);
        if (jar_crc32(out, usize) != crc) WHY("%s fails its CRC-32", name);
        p += 46 + (size_t)nlen + xlen + clen;
    }
    *nents = n;
    return 0;
fail:
    free_ents(ents, n);
    return -1;
}

/* ---- DER ---- */

typedef struct { const uint8_t *p, *end; } Der;
typedef struct { unsigned tag; const uint8_t *hdr, *val; size_t len; } Tlv;

/* next TLV of d (definite lengths only, at most 4 length bytes) → 0, or -1 */
static int der_next(Der *d, Tlv *t) {
    const uint8_t *p = d->p;
    if (p >= d->end || d->end - p < 2) return -1;
    t->hdr = p;
    t->tag = *p++;
    if ((t->tag & 0x1f) == 0x1f) return -1;            /* high tag numbers never appear here */
    size_t len = *p++;
    if (len & 0x80) {
        int k = (int)(len & 0x7f);
        if (k == 0 || k > 4 || d->end - p < k) return -1;
        len = 0;
        for (int i = 0; i < k; i++) len = len << 8 | *p++;
        if (len < 0x80) return -1;
    }
    if ((size_t)(d->end - p) < len) return -1;
    t->val = p;
    t->len = len;
    d->p = p + len;
    return 0;
}
static Der der_in(const Tlv *t) { Der d = { t->val, t->val + t->len }; return d; }
static size_t tlv_size(const Tlv *t) { return (size_t)(t->val - t->hdr) + t->len; }
static int oid_is(const Tlv *t, const uint8_t *oid, size_t n) { return t->tag == 0x06 && t->len == n && !memcmp(t->val, oid, n); }

static const uint8_t OID_SIGNED_DATA[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02 };
static const uint8_t OID_DATA[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x01 };
static const uint8_t OID_SHA256[] = { 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01 };
static const uint8_t OID_SHA512[] = { 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x03 };
static const uint8_t OID_RSA[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01 };
static const uint8_t OID_RSA_SHA256[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x0b };
static const uint8_t OID_RSA_SHA512[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x0d };
static const uint8_t OID_CONTENT_TYPE[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x09, 0x03 };
static const uint8_t OID_MESSAGE_DIGEST[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x09, 0x04 };

/* the algorithm OID of an AlgorithmIdentifier (parameters absent or NULL) */
static int alg_oid(const Tlv *alg, Tlv *oid) {
    if (alg->tag != 0x30) return -1;
    Der d = der_in(alg);
    if (der_next(&d, oid) || oid->tag != 0x06) return -1;
    if (d.p < d.end) {
        Tlv par;
        if (der_next(&d, &par) || par.tag != 0x05 || par.len || d.p != d.end) return -1;
    }
    return 0;
}

/* strip one leading zero of a positive INTEGER */
static void int_val(const Tlv *t, const uint8_t **p, size_t *n) {
    *p = t->val;
    *n = t->len;
    if (*n > 1 && (*p)[0] == 0) { (*p)++; (*n)--; }
}

typedef struct {
    const uint8_t *cert; size_t certlen;                   /* the whole certificate TLV */
    const uint8_t *issuer; size_t issuerlen;               /* TLV */
    const uint8_t *serial; size_t seriallen;               /* TLV */
    const uint8_t *n; size_t nlen;
    const uint8_t *e; size_t elen;
} Cert;

static int parse_cert(const Tlv *ct, Cert *c) {
    Der d = der_in(ct), tbs_d;
    Tlv tbs, t, spki;
    c->cert = ct->hdr;
    c->certlen = tlv_size(ct);
    if (ct->tag != 0x30 || der_next(&d, &tbs) || tbs.tag != 0x30) return -1;
    tbs_d = der_in(&tbs);
    if (der_next(&tbs_d, &t)) return -1;
    if (t.tag == 0xa0 && der_next(&tbs_d, &t)) return -1;   /* version */
    if (t.tag != 0x02) return -1;
    c->serial = t.hdr;
    c->seriallen = tlv_size(&t);
    if (der_next(&tbs_d, &t) || t.tag != 0x30) return -1;   /* signature algorithm */
    if (der_next(&tbs_d, &t) || t.tag != 0x30) return -1;   /* issuer */
    c->issuer = t.hdr;
    c->issuerlen = tlv_size(&t);
    if (der_next(&tbs_d, &t) || t.tag != 0x30) return -1;   /* validity */
    if (der_next(&tbs_d, &t) || t.tag != 0x30) return -1;   /* subject */
    if (der_next(&tbs_d, &spki) || spki.tag != 0x30) return -1;
    Der sd = der_in(&spki);
    Tlv alg, oid, bits;
    if (der_next(&sd, &alg) || alg_oid(&alg, &oid) || !oid_is(&oid, OID_RSA, sizeof OID_RSA)) return -1;
    if (der_next(&sd, &bits) || bits.tag != 0x03 || bits.len < 2 || bits.val[0] != 0) return -1;
    Der kd = { bits.val + 1, bits.val + bits.len };
    Tlv key, n, e;
    if (der_next(&kd, &key) || key.tag != 0x30 || kd.p != kd.end) return -1;
    Der kk = der_in(&key);
    if (der_next(&kk, &n) || n.tag != 0x02 || der_next(&kk, &e) || e.tag != 0x02 || kk.p != kk.end) return -1;
    int_val(&n, &c->n, &c->nlen);
    int_val(&e, &c->e, &c->elen);
    if (c->nlen < 256 || c->nlen > 1024 || c->elen < 1 || c->elen > 8) return -1;   /* RSA 2048 to 8192 bits */
    return 0;
}

static int hash_of(const Tlv *oid) {
    if (oid_is(oid, OID_SHA256, sizeof OID_SHA256)) return HASH_SHA256;
    if (oid_is(oid, OID_SHA512, sizeof OID_SHA512)) return HASH_SHA512;
    return 0;
}
static void digest(int h, const uint8_t *p, size_t n, uint8_t *out) {
    if (h == HASH_SHA256) { sha256(p, n, out); return; }
    Sha512 s;
    sha512_init(&s);
    sha512_update(&s, p, n);
    sha512_final(&s, out);
}

/* authenticated attributes: contentType = data and messageDigest = md (mdlen bytes); each exactly once */
static int check_attrs(const Tlv *attrs, const uint8_t *md, size_t mdlen) {
    Der d = der_in(attrs);
    int ct = 0, mdok = 0;
    while (d.p < d.end) {
        Tlv a, oid, set, v;
        if (der_next(&d, &a) || a.tag != 0x30) return -1;
        Der ad = der_in(&a);
        if (der_next(&ad, &oid) || oid.tag != 0x06 || der_next(&ad, &set) || set.tag != 0x31 || ad.p != ad.end) return -1;
        Der sd = der_in(&set);
        if (der_next(&sd, &v) || sd.p != sd.end) return -1;
        if (oid_is(&oid, OID_CONTENT_TYPE, sizeof OID_CONTENT_TYPE)) {
            if (ct++ || !oid_is(&v, OID_DATA, sizeof OID_DATA)) return -1;
        } else if (oid_is(&oid, OID_MESSAGE_DIGEST, sizeof OID_MESSAGE_DIGEST)) {
            if (mdok++ || v.tag != 0x04 || v.len != mdlen || memcmp(v.val, md, mdlen)) return -1;
        }
    }
    return ct == 1 && mdok == 1 ? 0 : -1;
}

/* verifies sf with the PKCS#7 in p7; the certificate's SHA-256 into certsha */
static int verify_p7(const uint8_t *p7, size_t p7len, const uint8_t *sf, size_t sflen, uint8_t certsha[32],
                     char *why, size_t why_n) {
    Der d = { p7, p7 + p7len }, ci, sd;
    Tlv top, oid, wrap, sdata, t, certs, signers, si;
    if (der_next(&d, &top) || top.tag != 0x30 || d.p != d.end) WHY("the signature block isn't DER");
    ci = der_in(&top);
    if (der_next(&ci, &oid) || !oid_is(&oid, OID_SIGNED_DATA, sizeof OID_SIGNED_DATA)) WHY("the signature block isn't SignedData");
    if (der_next(&ci, &wrap) || wrap.tag != 0xa0 || ci.p != ci.end) WHY("a bad SignedData wrapper");
    Der w = der_in(&wrap);
    if (der_next(&w, &sdata) || sdata.tag != 0x30 || w.p != w.end) WHY("a bad SignedData");
    sd = der_in(&sdata);
    if (der_next(&sd, &t) || t.tag != 0x02) WHY("SignedData without a version");
    if (der_next(&sd, &t) || t.tag != 0x31) WHY("SignedData without digest algorithms");
    if (der_next(&sd, &t) || t.tag != 0x30) WHY("SignedData without content info");
    {
        Der cd = der_in(&t);
        Tlv coid;
        if (der_next(&cd, &coid) || !oid_is(&coid, OID_DATA, sizeof OID_DATA) || cd.p != cd.end) WHY("the signature isn't detached over data");
    }
    if (der_next(&sd, &certs) || certs.tag != 0xa0) WHY("SignedData without certificates");
    if (der_next(&sd, &signers)) WHY("SignedData without signers");
    if (signers.tag == 0xa1 && der_next(&sd, &signers)) WHY("SignedData without signers");   /* CRLs, ignored */
    if (signers.tag != 0x31 || sd.p != sd.end) WHY("a bad signer set");
    Der cl = der_in(&certs);
    Tlv ct;
    Cert c;
    if (der_next(&cl, &ct) || cl.p != cl.end) WHY("not exactly one certificate");
    if (parse_cert(&ct, &c)) WHY("a certificate that isn't an RSA X.509 certificate of 2048 to 8192 bits");
    sha256(c.cert, c.certlen, certsha);
    Der sl = der_in(&signers);
    if (der_next(&sl, &si) || si.tag != 0x30 || sl.p != sl.end) WHY("not exactly one signer");
    Der s = der_in(&si);
    Tlv ver, ias, dalg, dalgoid, attrs = { 0 }, ealg, ealgoid, sig;
    if (der_next(&s, &ver) || ver.tag != 0x02 || ver.len != 1 || ver.val[0] != 1) WHY("a signer of an unknown version");
    if (der_next(&s, &ias) || ias.tag != 0x30) WHY("a signer without issuer and serial");
    {
        Der id = der_in(&ias);
        Tlv iss, ser;
        if (der_next(&id, &iss) || der_next(&id, &ser) || id.p != id.end) WHY("a bad issuer and serial");
        if (tlv_size(&iss) != c.issuerlen || memcmp(iss.hdr, c.issuer, c.issuerlen) ||
            tlv_size(&ser) != c.seriallen || memcmp(ser.hdr, c.serial, c.seriallen))
            WHY("the signer isn't the certificate in the block");
    }
    if (der_next(&s, &dalg) || alg_oid(&dalg, &dalgoid)) WHY("a bad digest algorithm");
    int h = hash_of(&dalgoid);
    if (!h) WHY("a digest other than SHA-256 or SHA-512");
    if (der_next(&s, &ealg)) WHY("a signer without its signature algorithm");
    if (ealg.tag == 0xa0) {
        attrs = ealg;
        if (der_next(&s, &ealg)) WHY("a signer without its signature algorithm");
    }
    if (alg_oid(&ealg, &ealgoid)) WHY("a bad signature algorithm");
    if (!oid_is(&ealgoid, OID_RSA, sizeof OID_RSA) &&
        !(h == HASH_SHA256 && oid_is(&ealgoid, OID_RSA_SHA256, sizeof OID_RSA_SHA256)) &&
        !(h == HASH_SHA512 && oid_is(&ealgoid, OID_RSA_SHA512, sizeof OID_RSA_SHA512)))
        WHY("a signature algorithm other than RSA with the signer's digest");
    if (der_next(&s, &sig) || sig.tag != 0x04) WHY("a signer without a signature");
    if (s.p < s.end) {
        Tlv un;
        if (der_next(&s, &un) || un.tag != 0xa1 || s.p != s.end) WHY("trailing data in the signer");
    }
    size_t dl = h == HASH_SHA256 ? 32 : 64;
    uint8_t md[64], signed_md[64];
    digest(h, sf, sflen, md);
    if (attrs.hdr) {
        if (check_attrs(&attrs, md, dl)) WHY("the authenticated attributes don't match the .SF");
        size_t n = tlv_size(&attrs);
        uint8_t *re = malloc(n);
        if (!re) WHY("out of memory");
        memcpy(re, attrs.hdr, n);
        re[0] = 0x31;                   /* signed as a SET OF, not as the [0] it is stored with */
        digest(h, re, n, signed_md);
        free(re);
    } else {
        memcpy(signed_md, md, dl);
    }
    if (rsa_verify(c.n, c.nlen, c.e, c.elen, sig.val, sig.len, h, signed_md) != 1) WHY("the RSA signature doesn't verify");
    return 0;
fail:
    return -1;
}

/* ---- manifest and .SF ---- */

/* The value of attribute key (case-insensitive) in the section that starts at sec (a main section when name is NULL,
 * otherwise the section whose Name is name). Continuation lines (a leading space) are joined. → 1 found, 0 not,
 * -1 malformed or the attribute twice. */
static int mf_attr(const char *t, size_t n, const char *name, const char *key, char *out, size_t cap) {
    size_t i = 0;
    int in_section = name == NULL, found = 0, section_start = 1, sections_named = 0;
    char line[1024];
    while (i < n) {
        size_t j = i;
        while (j < n && t[j] != '\n' && t[j] != '\r') j++;
        size_t ll = j - i;
        if (ll >= sizeof line) return -1;
        memcpy(line, t + i, ll);
        line[ll] = 0;
        i = j;
        if (i < n && t[i] == '\r') i++;
        if (i < n && t[i] == '\n') i++;
        while (i < n && t[i] == ' ') {              /* continuation */
            size_t k = i + 1;
            while (k < n && t[k] != '\n' && t[k] != '\r') k++;
            if (ll + (k - i - 1) >= sizeof line) return -1;
            memcpy(line + ll, t + i + 1, k - i - 1);
            ll += k - i - 1;
            line[ll] = 0;
            i = k;
            if (i < n && t[i] == '\r') i++;
            if (i < n && t[i] == '\n') i++;
        }
        if (!ll) {                                  /* end of a section */
            if (name == NULL && in_section) in_section = 0, name = "\x01";   /* main section done */
            else if (name && in_section) in_section = 0;
            section_start = 1;
            continue;
        }
        for (size_t k = 0; k < ll; k++) if ((unsigned char)line[k] < 0x20) return -1;
        char *colon = strstr(line, ": ");
        if (!colon) return -1;
        *colon = 0;
        const char *val = colon + 2;
        if (section_start && name && name[0] != 1 && !strcasecmp(line, "Name")) {
            if (!strcmp(val, name)) {
                if (sections_named++) return -1;
                in_section = 1;
            }
        }
        section_start = 0;
        if (in_section && !strcasecmp(line, key)) {
            if (found++) return -1;
            if (strlen(val) >= cap) return -1;
            strcpy(out, val);
        }
    }
    return found ? 1 : 0;
}

static int digest_matches(const char *b64, int h, const uint8_t *data, size_t n) {
    uint8_t want[64], got[64];
    size_t dl = h == HASH_SHA256 ? 32 : 64;
    if (jar_b64(b64, strlen(b64), want, sizeof want) != (long)dl) return 0;
    digest(h, data, n, got);
    return !memcmp(want, got, dl);
}

int jar_verify_entry(const uint8_t *buf, size_t len, const uint8_t fp[32], uint8_t **json, size_t *jsonlen,
                     char certfp[65], char *why, size_t why_n) {
    Ent ents[JAR_ENTRIES_MAX];
    int n = 0;
    *json = NULL;
    *jsonlen = 0;
    if (zip_read(buf, len, ents, &n, why, why_n)) return -1;
    Ent *mf = NULL, *sf = NULL, *rsa = NULL, *ej = NULL;
    for (int i = 0; i < n; i++) {
        const char *nm = ents[i].name;
        size_t l = strlen(nm);
        if (!strcmp(nm, "META-INF/MANIFEST.MF")) mf = &ents[i];
        else if (!strcmp(nm, "entry.json")) ej = &ents[i];
        else if (!strncmp(nm, "META-INF/", 9) && l > 12 && !strchr(nm + 9, '/') && !strcmp(nm + l - 3, ".SF")) {
            if (sf) WHY("more than one .SF");
            sf = &ents[i];
        } else if (!strncmp(nm, "META-INF/", 9) && l > 13 && !strchr(nm + 9, '/') && !strcmp(nm + l - 4, ".RSA")) {
            if (rsa) WHY("more than one .RSA");
            rsa = &ents[i];
        } else {
            WHY("an unexpected entry %s", nm);
        }
    }
    if (!mf || !sf || !rsa || !ej) WHY("the jar lacks MANIFEST.MF, a .SF, a .RSA or entry.json");
    if (strlen(sf->name) - 3 != strlen(rsa->name) - 4 || strncmp(sf->name, rsa->name, strlen(sf->name) - 3))
        WHY("the .SF and the .RSA have different names");
    uint8_t got[32];
    if (verify_p7(rsa->data, rsa->size, sf->data, sf->size, got, why, why_n)) goto fail;
    hex_encode(got, 32, certfp);
    if (memcmp(got, fp, 32)) WHY("signed by %s, not by the pinned key", certfp);
    /* the .SF names the manifest's digest */
    char v[256];
    int h = HASH_SHA256;
    int r = mf_attr((const char *)sf->data, sf->size, NULL, "SHA-256-Digest-Manifest", v, sizeof v);
    if (r == 0) {
        h = HASH_SHA512;
        r = mf_attr((const char *)sf->data, sf->size, NULL, "SHA-512-Digest-Manifest", v, sizeof v);
    }
    if (r != 1) WHY("the .SF has no single manifest digest");
    if (!digest_matches(v, h, mf->data, mf->size)) WHY("the manifest doesn't match the .SF");
    h = HASH_SHA256;
    r = mf_attr((const char *)mf->data, mf->size, "entry.json", "SHA-256-Digest", v, sizeof v);
    if (r == 0) {
        h = HASH_SHA512;
        r = mf_attr((const char *)mf->data, mf->size, "entry.json", "SHA-512-Digest", v, sizeof v);
    }
    if (r != 1) WHY("the manifest has no single digest for entry.json");
    if (!digest_matches(v, h, ej->data, ej->size)) WHY("entry.json doesn't match the manifest");
    *json = ej->data;
    *jsonlen = ej->size;
    ej->data = NULL;
    free_ents(ents, n);
    return 0;
fail:
    free_ents(ents, n);
    return -1;
}
