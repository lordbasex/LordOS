/* (LordOS copy of LordOS-bridge store/fdroid/apk.c, e6132b9; keep the two in step.) */
/* apk.c — see apk.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "apk.h"
#include "../pkg/crypto.h"
#include "inflate.h"
#include "jar.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define WHY(...) do { if (why && why_n) snprintf(why, why_n, __VA_ARGS__); goto fail; } while (0)

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }

static int rd(const ApkSrc *s, uint64_t off, void *buf, size_t n) {
    if (off > s->size || n > s->size - off) return -1;
    return n ? s->read_at(s->ud, off, buf, n) : 0;
}

/* ---- sources ---- */

typedef struct { const uint8_t *b; size_t n; } MemSrc;
static int mem_read(void *ud, uint64_t off, void *buf, size_t n) {
    const MemSrc *m = ud;
    if (off > m->n || n > m->n - off) return -1;
    memcpy(buf, m->b + off, n);
    return 0;
}
int apk_identity_mem(const uint8_t *buf, size_t len, ApkId *id, char *why, size_t why_n) {
    MemSrc m = { buf, len };
    ApkSrc s = { mem_read, &m, len };
    return apk_identity(&s, id, why, why_n);
}

int apk_verify_mem(const uint8_t *buf, size_t len, ApkVerified *v, char *why, size_t why_n) {
    MemSrc m = { buf, len };
    ApkSrc s = { mem_read, &m, len };
    return apk_verify(&s, v, why, why_n);
}

static int fd_read(void *ud, uint64_t off, void *buf, size_t n) {
    int fd = *(int *)ud;
    if (lseek(fd, (off_t)off, SEEK_SET) != (off_t)off) return -1;
    size_t have = 0;
    while (have < n) {
        ssize_t r = read(fd, (uint8_t *)buf + have, n - have);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        have += (size_t)r;
    }
    return 0;
}
/* fd → its source, or -1 with why */
static int fd_src(int *fd, ApkSrc *s, char *why, size_t why_n) {
    struct stat st;
    if (fstat(*fd, &st) || !S_ISREG(st.st_mode)) { if (why && why_n) snprintf(why, why_n, "not a regular file"); return -1; }
    if (st.st_size < 22 || (uint64_t)st.st_size > APK_MAX) {
        if (why && why_n) snprintf(why, why_n, "%lld bytes (22 to %llu allowed)", (long long)st.st_size, APK_MAX);
        return -1;
    }
    s->read_at = fd_read;
    s->ud = fd;
    s->size = (uint64_t)st.st_size;
    return 0;
}
int apk_verify_fd(int fd, ApkVerified *v, char *why, size_t why_n) {
    ApkSrc s;
    if (fd_src(&fd, &s, why, why_n)) return -1;
    return apk_verify(&s, v, why, why_n);
}
int apk_identity_fd(int fd, ApkId *id, char *why, size_t why_n) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { if (why && why_n) snprintf(why, why_n, "not a regular file"); return -1; }
    if (st.st_size < 22 || (uint64_t)st.st_size > APK_MAX) {
        if (why && why_n) snprintf(why, why_n, "%lld bytes (22 to %llu allowed)", (long long)st.st_size, APK_MAX);
        return -1;
    }
    ApkSrc s = { fd_read, &fd, (uint64_t)st.st_size };
    return apk_identity(&s, id, why, why_n);
}

/* ---- DER (definite lengths only) ---- */

typedef struct { const uint8_t *p, *end; } Der;
typedef struct { unsigned tag; const uint8_t *hdr, *val; size_t len; } Tlv;

static int der_next(Der *d, Tlv *t) {
    const uint8_t *p = d->p;
    if (p >= d->end || d->end - p < 2) return -1;
    t->hdr = p;
    t->tag = *p++;
    if ((t->tag & 0x1f) == 0x1f) return -1;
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

/* one DER SEQUENCE spanning exactly [p, p+n): what a certificate must at least be */
static int der_whole_seq(const uint8_t *p, size_t n) {
    Der d = { p, p + n };
    Tlv t;
    return !der_next(&d, &t) && t.tag == 0x30 && d.p == d.end ? 0 : -1;
}

/* a certificate's issuer and serial TLVs */
static int cert_ids(const Tlv *ct, Tlv *issuer, Tlv *serial) {
    Der d = der_in(ct), td;
    Tlv tbs, t;
    if (ct->tag != 0x30 || der_next(&d, &tbs) || tbs.tag != 0x30) return -1;
    td = der_in(&tbs);
    if (der_next(&td, &t)) return -1;
    if (t.tag == 0xa0 && der_next(&td, &t)) return -1;         /* version */
    if (t.tag != 0x02) return -1;
    *serial = t;
    if (der_next(&td, &t) || t.tag != 0x30) return -1;          /* signature algorithm */
    if (der_next(&td, issuer) || issuer->tag != 0x30) return -1;
    return 0;
}
static int tlv_eq(const Tlv *a, const Tlv *b) { return tlv_size(a) == tlv_size(b) && !memcmp(a->hdr, b->hdr, tlv_size(a)); }

static const uint8_t OID_SIGNED_DATA[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02 };

/* v1: the PKCS#7 SignedData of META-INF/<X>.RSA|DSA|EC → the SHA-256 of the signer's certificate */
static int v1_signer(const uint8_t *p7, size_t n, uint8_t sha[32], char *why, size_t why_n) {
    Der d = { p7, p7 + n }, ci, w, sd;
    Tlv top, oid, wrap, sdata, t, certs, signers;
    if (der_next(&d, &top) || top.tag != 0x30 || d.p != d.end) WHY("the v1 signature isn't DER");
    ci = der_in(&top);
    if (der_next(&ci, &oid) || oid.tag != 0x06 || oid.len != sizeof OID_SIGNED_DATA ||
        memcmp(oid.val, OID_SIGNED_DATA, sizeof OID_SIGNED_DATA))
        WHY("the v1 signature isn't SignedData");
    if (der_next(&ci, &wrap) || wrap.tag != 0xa0 || ci.p != ci.end) WHY("a bad v1 SignedData wrapper");
    w = der_in(&wrap);
    if (der_next(&w, &sdata) || sdata.tag != 0x30 || w.p != w.end) WHY("a bad v1 SignedData");
    sd = der_in(&sdata);
    if (der_next(&sd, &t) || t.tag != 0x02) WHY("v1 SignedData without a version");
    if (der_next(&sd, &t) || t.tag != 0x31) WHY("v1 SignedData without digest algorithms");
    if (der_next(&sd, &t) || t.tag != 0x30) WHY("v1 SignedData without content info");
    if (der_next(&sd, &certs) || certs.tag != 0xa0) WHY("v1 SignedData without certificates");
    if (der_next(&sd, &signers)) WHY("v1 SignedData without signers");
    if (signers.tag == 0xa1 && der_next(&sd, &signers)) WHY("v1 SignedData without signers");   /* CRLs */
    if (signers.tag != 0x31 || sd.p != sd.end) WHY("a bad v1 signer set");
    Der sl = der_in(&signers), s;
    Tlv si, ver, ias, iss, ser;
    if (der_next(&sl, &si) || si.tag != 0x30) WHY("no v1 signer");
    if (sl.p != sl.end) WHY("more than one v1 signer");
    s = der_in(&si);
    if (der_next(&s, &ver) || ver.tag != 0x02 || ver.len != 1 || ver.val[0] != 1) WHY("a v1 signer that isn't named by issuer and serial");
    if (der_next(&s, &ias) || ias.tag != 0x30) WHY("a v1 signer without issuer and serial");
    Der id = der_in(&ias);
    if (der_next(&id, &iss) || iss.tag != 0x30 || der_next(&id, &ser) || ser.tag != 0x02 || id.p != id.end)
        WHY("a bad v1 issuer and serial");
    Der cl = der_in(&certs);
    int k = 0, found = 0;
    while (cl.p < cl.end) {
        Tlv ct, ci2, cs;
        if (++k > APK_CERTS_MAX) WHY("over %d certificates in the v1 signature", APK_CERTS_MAX);
        if (der_next(&cl, &ct) || cert_ids(&ct, &ci2, &cs)) WHY("a v1 certificate that isn't X.509");
        if (tlv_eq(&ci2, &iss) && tlv_eq(&cs, &ser)) {
            if (found++) WHY("the v1 signer's certificate twice");
            sha256(ct.hdr, tlv_size(&ct), sha);
        }
    }
    if (!found) WHY("the v1 signer's certificate isn't in the signature");
    return 0;
fail:
    return -1;
}

/* ---- the v2 / v3 / v3.1 signing block ---- */

typedef struct { const uint8_t *p; size_t n; } Sl;
/* a uint32-length-prefixed slice off the front of s */
static int lp(Sl *s, Sl *out) {
    if (s->n < 4) return -1;
    uint32_t l = le32(s->p);
    if (l > s->n - 4) return -1;
    out->p = s->p + 4;
    out->n = l;
    s->p += 4 + (size_t)l;
    s->n -= 4 + (size_t)l;
    return 0;
}
static int u32_get(Sl *s, uint32_t *v) {
    if (s->n < 4) return -1;
    *v = le32(s->p);
    s->p += 4;
    s->n -= 4;
    return 0;
}
static int sl_eq(Sl a, Sl b) { return a.n == b.n && !memcmp(a.p, b.p, a.n); }

typedef struct { uint32_t lo, hi; Sl cert, attrs, sd, digests, sigs, key; } Signer;

/* one signer of a v2 (v3 = 0) or v3 / v3.1 (v3 = 1) list → its first certificate, SDK range (v2: all) and the signed
 * data's attributes. Bytes after the fields are ignored, as Android's own verifier (ApkSignatureSchemeV2/V3Verifier)
 * ignores them: apksigner writes 4 zero bytes after a v2 signed data's additional attributes, and the identity read
 * here must be the one Android reads. */
static int signer_parse(Sl s, int v3, const char *sch, Signer *o, char *why, size_t why_n) {
    Sl sd, digests, certs, sigs, key;
    uint32_t lo = 0, hi = 0xffffffffu, slo, shi;
    if (lp(&s, &sd)) WHY("a %s signer without signed data", sch);
    o->sd = sd;
    if (v3 && (u32_get(&s, &lo) || u32_get(&s, &hi))) WHY("a %s signer without its SDK range", sch);
    if (lp(&s, &sigs) || lp(&s, &key)) WHY("a %s signer that isn't signed data, signatures and a key", sch);
    if (!sigs.n || !key.n) WHY("a %s signer without signatures or key", sch);
    o->sigs = sigs;
    o->key = key;
    if (lp(&sd, &digests) || lp(&sd, &certs)) WHY("%s signed data without digests or certificates", sch);
    if (v3) {
        if (u32_get(&sd, &slo) || u32_get(&sd, &shi)) WHY("%s signed data without its SDK range", sch);
        if (slo != lo || shi != hi) WHY("a %s signer whose signed and unsigned SDK ranges differ", sch);
        if (lo > hi) WHY("a %s signer whose SDK range is empty", sch);
    }
    if (lp(&sd, &o->attrs)) WHY("%s signed data without its attributes", sch);
    if (!digests.n) WHY("%s signed data without digests", sch);
    o->digests = digests;
    int k = 0;
    while (certs.n) {
        Sl c;
        if (++k > APK_CERTS_MAX) WHY("over %d %s certificates", APK_CERTS_MAX, sch);
        if (lp(&certs, &c) || !c.n || der_whole_seq(c.p, c.n)) WHY("a %s certificate that isn't DER", sch);
        if (k == 1) o->cert = c;
    }
    if (!k) WHY("a %s signer without certificates", sch);
    o->lo = lo;
    o->hi = hi;
    return 0;
fail:
    return -1;
}

/* every signer certificate the APK names (each v3.1 and v3 signer of any SDK range, the v2 signer, the v1 signer):
 * their SHA-256s, checked against the chosen signer and its lineage by signers_agree */
#define APK_SEEN_MAX (2 * APK_SIGNERS_MAX + 2)
typedef struct { int n; uint8_t h[APK_SEEN_MAX][32]; } Seen;
static int seen_add(Seen *seen, const uint8_t *cert, size_t n) {
    if (seen->n >= APK_SEEN_MAX) return -1;
    sha256(cert, n, seen->h[seen->n++]);
    return 0;
}

/* the value of a scheme's ID → 1 with *o the signer Android APK_SDK uses, 0 none of a v3 / v3.1 list covers APK_SDK,
 * -1 refused. v2: exactly one signer. v3 / v3.1: one signer per SDK range (Android picks the one covering its own
 * SDK); every signer is checked, at most APK_SIGNERS_MAX, and two covering APK_SDK are refused. Every signer's
 * certificate goes into *seen. */
#define APK_ATTR_ROTMIN 0x559f8b02u     /* v3's rotation-min-SDK attribute: a v3.1 block must be there too */
/* 1 if the signer's attributes carry id, 0 if not, -1 malformed */
static int attrs_have(Sl a, uint32_t id) {
    Sl at;
    int has = 0;
    while (a.n) {
        if (lp(&a, &at) || at.n < 4) return -1;
        if (le32(at.p) == id) has = 1;
    }
    return has;
}

static int signers_pick(const uint8_t *val, size_t n, int v3, const char *sch, Signer *o, Seen *seen, int *rotmin,
                        char *why, size_t why_n) {
    Sl v = { val, n }, signers, signer;
    if (lp(&v, &signers)) WHY("the %s block isn't a list of signers", sch);
    int count = 0, hits = 0;
    while (signers.n) {
        Signer s = { 0 };
        if (lp(&signers, &signer)) WHY("a %s signer runs past its list", sch);
        if (++count > (v3 ? APK_SIGNERS_MAX : 1)) break;
        if (signer_parse(signer, v3, sch, &s, why, why_n)) goto fail;
        if (seen_add(seen, s.cert.p, s.cert.n)) WHY("over %d signer certificates", APK_SEEN_MAX);
        if (rotmin && v3) {
            int r = attrs_have(s.attrs, APK_ATTR_ROTMIN);
            if (r < 0) WHY("a %s signer whose attributes aren't IDs and values", sch);
            if (r) *rotmin = 1;
        }
        if (s.lo <= APK_SDK && APK_SDK <= s.hi) {
            if (hits++) WHY("two %s signers for SDK %d", sch, APK_SDK);
            *o = s;
        }
    }
    if (!v3 && count != 1) WHY("%d %s signers (exactly one allowed)", count, sch);
    if (!count || count > APK_SIGNERS_MAX) WHY("%d %s signers (1 to %d allowed)", count, sch, APK_SIGNERS_MAX);
    return hits ? 1 : 0;
fail:
    return -1;
}

static const uint8_t OID_RSA[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01 };
static const uint8_t OID_EC[] = { 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01 };
static const uint8_t OID_DSA[] = { 0x2a, 0x86, 0x48, 0xce, 0x38, 0x04, 0x01 };
/* an X.509 certificate's subjectPublicKeyInfo → 0 with its algorithm OID and key bit string (and, when whole isn't NULL,
 * the whole subjectPublicKeyInfo TLV), or -1 */
static int cert_spki(Sl c, Tlv *oid, Tlv *bits, Tlv *whole) {
    Der d = { c.p, c.p + c.n }, td, sd, ad;
    Tlv ct, tbs, t, spki, alg;
    if (der_next(&d, &ct) || ct.tag != 0x30) return -1;
    d = der_in(&ct);
    if (der_next(&d, &tbs) || tbs.tag != 0x30) return -1;
    td = der_in(&tbs);
    if (der_next(&td, &t)) return -1;
    if (t.tag == 0xa0 && der_next(&td, &t)) return -1;          /* version */
    if (t.tag != 0x02) return -1;                               /* serial */
    for (int i = 0; i < 4; i++)                                 /* signature algorithm, issuer, validity, subject */
        if (der_next(&td, &t) || t.tag != 0x30) return -1;
    if (der_next(&td, &spki) || spki.tag != 0x30) return -1;
    if (whole) *whole = spki;
    sd = der_in(&spki);
    if (der_next(&sd, &alg) || alg.tag != 0x30) return -1;
    ad = der_in(&alg);
    if (der_next(&ad, oid) || oid->tag != 0x06) return -1;
    if (der_next(&sd, bits) || bits->tag != 0x03 || bits->len < 2 || bits->val[0] != 0) return -1;
    return 0;
}
static int oid_is(const Tlv *oid, const uint8_t *want, size_t n) { return oid->len == n && !memcmp(oid->val, want, n); }
/* 1 RSA, 2 EC, 3 DSA, 0 another or unreadable key */
static int cert_key_kind(Sl c) {
    Tlv oid, bits;
    if (cert_spki(c, &oid, &bits, NULL)) return 0;
    if (oid_is(&oid, OID_RSA, sizeof OID_RSA)) return 1;
    if (oid_is(&oid, OID_EC, sizeof OID_EC)) return 2;
    if (oid_is(&oid, OID_DSA, sizeof OID_DSA)) return 3;
    return 0;
}
/* the key kind an Android signature algorithm ID needs (ApkSigningBlockUtils): 1 RSA (PSS SHA-256/512, PKCS#1 v1.5
 * SHA-256/512, verity PKCS#1 SHA-256), 2 ECDSA (SHA-256/512, verity SHA-256), 3 DSA (SHA-256, verity SHA-256), 0 an ID
 * Android doesn't define */
static int alg_key_kind(uint32_t alg) {
    switch (alg) {
    case 0x0101: case 0x0102: case 0x0103: case 0x0104: case 0x0421: return 1;
    case 0x0201: case 0x0202: case 0x0423: return 2;
    case 0x0301: case 0x0425: return 3;
    default: return 0;
    }
}
/* an X.509 certificate's RSA public key (rsaEncryption, 1024 to 8192 bits) → 0, or -1 (another kind of key) */
static int cert_rsa(Sl c, const uint8_t **n, size_t *nlen, const uint8_t **e, size_t *elen) {
    Der kd, kk;
    Tlv oid, bits, key, tn, te;
    if (cert_spki(c, &oid, &bits, NULL) || !oid_is(&oid, OID_RSA, sizeof OID_RSA)) return -1;
    kd.p = bits.val + 1;
    kd.end = bits.val + bits.len;
    if (der_next(&kd, &key) || key.tag != 0x30 || kd.p != kd.end) return -1;
    kk = der_in(&key);
    if (der_next(&kk, &tn) || tn.tag != 0x02 || der_next(&kk, &te) || te.tag != 0x02 || kk.p != kk.end) return -1;
    *n = tn.val;
    *nlen = tn.len;
    while (*nlen > 1 && !**n) { (*n)++; (*nlen)--; }
    *e = te.val;
    *elen = te.len;
    while (*elen > 1 && !**e) { (*e)++; (*elen)--; }
    if (*nlen < 128 || *nlen > 1024 || *elen < 1 || *elen > 8) return -1;
    return 0;
}

/* one proof-of-rotation link: sig over msg by cert's key with Android's signature algorithm alg → 1 verified, 0 an
 * algorithm or key not checked here (DSA, ECDSA, RSA-PSS, an RSA key outside 1024-8192 bits: the link stays
 * unverified), -1 refused: the signature is wrong, alg isn't an ID Android defines, or cert's key isn't of the kind
 * alg needs (Android would refuse such a link at install) */
static int link_verify(Sl cert, uint32_t alg, Sl sig, Sl msg) {
    int h, kind = alg_key_kind(alg);
    if (!kind || cert_key_kind(cert) != kind) return -1;
    if (alg == 0x0103 || alg == 0x0421) h = HASH_SHA256;        /* RSA PKCS#1 v1.5 with SHA-256 (also its verity form) */
    else if (alg == 0x0104) h = HASH_SHA512;
    else return 0;
    const uint8_t *n, *e;
    size_t nlen, elen;
    if (cert_rsa(cert, &n, &nlen, &e, &elen)) return 0;
    uint8_t md[64];
    if (h == HASH_SHA256) {
        sha256(msg.p, msg.n, md);
    } else {
        Sha512 s;
        sha512_init(&s);
        sha512_update(&s, msg.p, msg.n);
        sha512_final(&s, md);
    }
    return rsa_verify(n, nlen, e, elen, sig.p, sig.n, h, md) == 1 ? 1 : -1;
}

/* --apk-verify's state: the chosen signer's verified algorithm and the content digest its signed data names */
typedef struct {
    uint32_t alg;                        /* 0x0103 or 0x0104 once the signer's signature verified */
    uint8_t digest[64];
    size_t dlen;
    int rotmin;                          /* a v3 signer carries the rotation-min-SDK attribute */
    unsigned abis;                       /* bits of APK_ABIS */
} Ver;

/* how Android ranks a signature algorithm it supports, by its content digest (ApkSigningBlockUtils
 * .compareSignatureAlgorithm): 1 chunked SHA-256, 2 verity SHA-256, 3 chunked SHA-512; 0 an ID it doesn't support */
static int alg_rank(uint32_t a) {
    switch (a) {
    case 0x0101: case 0x0103: case 0x0201: case 0x0301: return 1;
    case 0x0421: case 0x0423: case 0x0425: return 2;
    case 0x0102: case 0x0104: case 0x0202: return 3;
    default: return 0;
    }
}

#define APK_ALGS_MAX 8                   /* signature records of one signer */
/* the chosen signer, verified as Android's ApkSignatureSchemeV2/V3Verifier.verifySigner does: the best-ranked
 * supported signature algorithm (the first of the highest rank) is the one checked, and it must be RSA PKCS#1 v1.5
 * with SHA-256 (0x0103) or SHA-512 (0x0104) — anything else is refused as not verifiable here, never a weaker record
 * verified instead; the signed data's digest records name the same algorithms in the same order as the signature
 * records; the signer's public key is its first certificate's subjectPublicKeyInfo, byte for byte; the signature
 * verifies over the signed data. → 0 with v->alg and v->digest (the content digest to check), or -1 */
static int signer_verify(const Signer *s, Ver *v, const char *sch, char *why, size_t why_n) {
    Sl sigs = s->sigs, dg = s->digests, rec, sg, d, best_sig = { 0 };
    uint32_t ids[APK_ALGS_MAX], best = 0;
    int ns = 0, nd = 0, best_rank = 0, have_digest = 0;
    while (sigs.n) {
        uint32_t a;
        if (lp(&sigs, &rec) || u32_get(&rec, &a) || lp(&rec, &sg)) WHY("a %s signature record that isn't an algorithm and a signature", sch);
        if (ns >= APK_ALGS_MAX) WHY("over %d %s signature records", APK_ALGS_MAX, sch);
        for (int i = 0; i < ns; i++) if (ids[i] == a) WHY("%s signature algorithm 0x%04x twice", sch, a);
        ids[ns++] = a;
        int r = alg_rank(a);
        if (r > best_rank) { best_rank = r; best = a; best_sig = sg; }
    }
    if (!best_rank) WHY("no %s signature algorithm Android supports", sch);
    if (best != 0x0103 && best != 0x0104)
        WHY("the %s signer's signature algorithm 0x%04x isn't RSA PKCS#1 v1.5 SHA-256/512: not verifiable here", sch, best);
    while (dg.n) {
        uint32_t a;
        if (lp(&dg, &rec) || u32_get(&rec, &a) || lp(&rec, &d)) WHY("a %s digest record that isn't an algorithm and a digest", sch);
        if (nd >= ns || ids[nd] != a) WHY("the %s digest and signature records name different algorithms", sch);
        nd++;
        if (a == best) {
            size_t want = best == 0x0104 ? 64 : 32;
            if (d.n != want) WHY("a %s content digest of %zu bytes", sch, d.n);
            memcpy(v->digest, d.p, want);
            v->dlen = want;
            have_digest = 1;
        }
    }
    if (nd != ns || !have_digest) WHY("the %s digest and signature records name different algorithms", sch);
    Tlv oid, bits, spki;
    if (cert_spki(s->cert, &oid, &bits, &spki) || s->key.n != tlv_size(&spki) || memcmp(s->key.p, spki.hdr, s->key.n))
        WHY("the %s signer's public key isn't its certificate's", sch);
    const uint8_t *n, *e;
    size_t nlen, elen;
    if (cert_rsa(s->cert, &n, &nlen, &e, &elen)) WHY("the %s signer's key isn't RSA of 1024 to 8192 bits", sch);
    uint8_t md[64];
    if (best == 0x0103) {
        sha256(s->sd.p, s->sd.n, md);
    } else {
        Sha512 h;
        sha512_init(&h);
        sha512_update(&h, s->sd.p, s->sd.n);
        sha512_final(&h, md);
    }
    if (rsa_verify(n, nlen, e, elen, best_sig.p, best_sig.n, best == 0x0103 ? HASH_SHA256 : HASH_SHA512, md) != 1)
        WHY("the %s signer's signature doesn't verify", sch);
    v->alg = best;
    return 0;
fail:
    return -1;
}

/* the proof-of-rotation attribute's value (after its ID) of the chosen v3 / v3.1 signer, as Android's
 * SigningCertificateLineage reads it: version 1, then nodes oldest first, each
 *   lp(signed data = lp(certificate) u32 signed algorithm) u32 flags u32 algorithm lp(signature)
 * where node i's signature is node i-1's key over node i's signed data, with node i-1's algorithm (which node i's
 * signed algorithm must repeat). The last certificate must be the signer's. → 0 with id->lineage the certificates
 * older than the signer that every link from them to the signer verifies (oldest first), or -1 refused: a wrong
 * signature, a mismatched algorithm, a certificate twice, over APK_LINEAGE_MAX older certificates. */
int apk_lineage(const uint8_t *val, size_t n, const uint8_t *signer_cert, size_t cert_n, ApkId *id, char *why, size_t why_n) {
    Sl v = { val, n }, certs[APK_LINEAGE_MAX + 1], signer = { signer_cert, cert_n };
    int ok[APK_LINEAGE_MAX + 1] = { 0 }, k = 0;
    uint32_t ver, lastalg = 0;
    id->nlineage = 0;
    id->nchain = 0;
    if (u32_get(&v, &ver)) WHY("a lineage without a version");
    if (ver != 1) WHY("a lineage of version %u", ver);
    while (v.n) {
        Sl node, sd, sdc, sig, cert;
        uint32_t flags, alg, salg;
        if (k > APK_LINEAGE_MAX) WHY("over %d certificates before the signer's in the lineage", APK_LINEAGE_MAX);
        if (lp(&v, &node) || lp(&node, &sd) || u32_get(&node, &flags) || u32_get(&node, &alg) || lp(&node, &sig))
            WHY("a lineage node that isn't signed data, flags, algorithm and signature");
        sdc = sd;
        if (lp(&sdc, &cert) || !cert.n || der_whole_seq(cert.p, cert.n) || u32_get(&sdc, &salg))
            WHY("a lineage node whose signed data isn't a certificate and an algorithm");
        for (int j = 0; j < k; j++) if (sl_eq(certs[j], cert)) WHY("a certificate twice in the lineage");
        if (k) {
            if (salg != lastalg) WHY("lineage node %d's algorithm isn't the one its parent signed with", k + 1);
            if (!alg_key_kind(lastalg) || alg_key_kind(lastalg) != cert_key_kind(certs[k - 1]))
                WHY("lineage node %d's algorithm 0x%04x isn't one Android defines for its parent's key", k + 1, lastalg);
            int r = link_verify(certs[k - 1], lastalg, sig, sd);
            if (r < 0) WHY("lineage node %d's signature doesn't verify", k + 1);
            ok[k] = r;
        }
        certs[k++] = cert;
        lastalg = alg;
    }
    if (!k) WHY("an empty lineage");
    if (!sl_eq(certs[k - 1], signer)) WHY("the lineage's last certificate isn't the signer's");
    int first = k - 1;
    while (first > 0 && ok[first]) first--;
    for (int i = 0; i < k - 1; i++) {
        uint8_t h[32];
        sha256(certs[i].p, certs[i].n, h);
        hex_encode(h, 32, id->chain[id->nchain++]);
        if (i >= first) memcpy(id->lineage[id->nlineage++], id->chain[i], 65);
    }
    return 0;
fail:
    id->nlineage = 0;
    id->nchain = 0;
    return -1;
}

/* the chosen v3 / v3.1 signer's attributes: at most one proof-of-rotation, read by apk_lineage */
static int signer_lineage(const Signer *s, ApkId *id, char *why, size_t why_n) {
    Sl a = s->attrs, at;
    int seen = 0;
    while (a.n) {
        if (lp(&a, &at) || at.n < 4) WHY("a signer attribute that isn't an ID and a value");
        if (le32(at.p) != APK_ATTR_LINEAGE) continue;
        if (seen++) WHY("two proof-of-rotation attributes");
        if (apk_lineage(at.p + 4, at.n - 4, s->cert.p, s->cert.n, id, why, why_n)) goto fail;
    }
    return 0;
fail:
    return -1;
}

/* 1 if the n bytes at a and at b are the same, 0 if not, -1 unreadable */
static int same_bytes(const ApkSrc *src, uint64_t a, uint64_t b, uint64_t n) {
    uint8_t x[4096], y[4096];
    while (n) {
        size_t k = n < sizeof x ? (size_t)n : sizeof x;
        if (rd(src, a, x, k) || rd(src, b, y, k)) return -1;
        if (memcmp(x, y, k)) return 0;
        a += k;
        b += k;
        n -= k;
    }
    return 1;
}

#define SIG_V2  0x7109871au
#define SIG_V3  0xf05368c0u
#define SIG_V31 0x1b93ad61u
/* v3.2, the hybrid (classical + ML-DSA) scheme: Android 17 verifies it before v3.1 (apk_pqc_hybrid_signing, enabled
 * read-only in our 24.0 image's cp2a release) and would bind its signer, which this reader can't verify: refused */
#define SIG_V32 0x70e1c89fu
static const char SIG_MAGIC[16] = { 'A', 'P', 'K', ' ', 'S', 'i', 'g', ' ', 'B', 'l', 'o', 'c', 'k', ' ', '4', '2' };

/* → 1 signer found (id->signer, id->scheme, id->lineage), 0 no block or no usable v2/v3/v3.1 signer in it, -1
 * refused. *start: where the block begins (cdoff when there is none). The signer is the one Android APK_SDK verifies:
 * v3.1's covering APK_SDK, else v3's, else v2's. Every v3.1 / v3 / v2 entry present is read and checked, whichever
 * gives the signer, and all their signers' certificates go into *seen. */
static int sig_block(const ApkSrc *src, uint64_t cdoff, uint64_t *start, ApkId *id, Seen *seen, Ver *ver, char *why, size_t why_n) {
    uint8_t tail[24], *val = NULL;
    *start = cdoff;
    if (cdoff < 32) return 0;
    if (rd(src, cdoff - 24, tail, 24)) WHY("can't read before the central directory");
    if (memcmp(tail + 8, SIG_MAGIC, 16)) return 0;
    uint64_t size = le64(tail);
    if (size < 24 || size > cdoff - 8) WHY("the signing block's size runs past the file");
    uint64_t b = cdoff - size - 8;
    uint8_t h[8];
    if (rd(src, b, h, 8) || le64(h) != size) WHY("the signing block's two sizes differ");
    /* [0] v3.1, [1] v3, [2] v2: the order they are tried in */
    static const uint32_t IDS[3] = { SIG_V31, SIG_V3, SIG_V2 };
    static const char *const NAMES[3] = { "v3.1", "v3", "v2" };
    static const int SCHEME[3] = { 31, 3, 2 };
    uint64_t off[3] = { 0 }, vlen[3] = { 0 }, p = b + 8, end = cdoff - 24;
    int has[3] = { 0 }, pairs = 0;
    while (p < end) {
        uint8_t ph[12];
        if (++pairs > APK_SIGPAIRS_MAX) WHY("over %d entries in the signing block", APK_SIGPAIRS_MAX);
        if (end - p < 12 || rd(src, p, ph, 12)) WHY("a signing block entry runs past the block");
        uint64_t len = le64(ph);
        uint32_t idv = le32(ph + 8);
        if (len < 4 || len > end - p - 8) WHY("a signing block entry's length runs past the block");
        if (idv == SIG_V32) WHY("a v3.2 (hybrid ML-DSA) entry, which SDK %d verifies before v3.1: not read here", APK_SDK);
        for (int i = 0; i < 3; i++)
            if (idv == IDS[i]) {
                /* Android reads the first entry of an ID; a repeat is taken only when it is the same bytes (WhatsApp
                 * 2.26 ships its v3.1 entry twice), so the two readers can't disagree */
                if (has[i]++) {
                    if (len - 4 != vlen[i] || same_bytes(src, off[i], p + 12, vlen[i]) != 1)
                        WHY("two different %s entries", NAMES[i]);
                    if (has[i] > 2) WHY("a %s entry over twice", NAMES[i]);
                    continue;
                }
                off[i] = p + 12;
                vlen[i] = len - 4;
            }
        p += 8 + len;
    }
    *start = b;
    int found = 0;
    for (int i = 0; i < 3; i++) {
        if (!has[i]) continue;
        if (vlen[i] > APK_SIGVAL_MAX) WHY("a %s entry over %u bytes", NAMES[i], APK_SIGVAL_MAX);
        val = malloc(vlen[i] ? (size_t)vlen[i] : 1);
        if (!val) WHY("out of memory");
        if (rd(src, off[i], val, (size_t)vlen[i])) WHY("can't read the signing block");
        Signer s = { 0 };
        int r = signers_pick(val, (size_t)vlen[i], i < 2, NAMES[i], &s, seen, ver ? &ver->rotmin : NULL, why, why_n);
        if (r < 0) goto fail;
        if (r && !found) {
            if (i < 2 && signer_lineage(&s, id, why, why_n)) goto fail;
            if (ver && signer_verify(&s, ver, NAMES[i], why, why_n)) goto fail;
            uint8_t sha[32];
            sha256(s.cert.p, s.cert.n, sha);
            hex_encode(sha, 32, id->signer);
            id->scheme = SCHEME[i];
            found = 1;
        }
        free(val);
        val = NULL;
    }
    /* a v3 signer that announces a v3.1 block (rotation-min-SDK) without one: the v3.1 block was stripped */
    if (ver && ver->rotmin && !has[0]) WHY("a v3 signer names a v3.1 block that isn't there (stripped)");
    return found;
fail:
    free(val);
    return -1;
}

/* ---- ZIP ---- */

typedef struct { uint32_t flags, method, crc, csize, usize, loff; uint16_t nlen; size_t noff; } CEnt;

/* inflates (or copies) one entry, at most max bytes; its data must end at or before limit */
static uint8_t *read_entry(const ApkSrc *src, const CEnt *e, const char *name, uint64_t limit, size_t max, size_t *outn,
                           char *why, size_t why_n) {
    uint8_t lh[30], *c = NULL, *u = NULL;
    char ln[256];
    if (e->flags & 0x41) WHY("%s is encrypted", name);
    if (e->method != 0 && e->method != 8) WHY("%s uses compression method %u", name, e->method);
    if (e->usize > max) WHY("%s is over %zu bytes", name, max);
    if (e->method == 0 && e->csize != e->usize) WHY("%s is stored with two sizes", name);
    if (e->method == 8 && (uint64_t)e->csize > (uint64_t)max + max / 8 + 1024) WHY("%s is compressed too large", name);
    if ((uint64_t)e->loff + 30 > limit || rd(src, e->loff, lh, 30) || le32(lh) != 0x04034b50) WHY("a bad local header for %s", name);
    uint32_t lnlen = le16(lh + 26), lxlen = le16(lh + 28);
    if (le16(lh + 8) != e->method || lnlen != e->nlen || lnlen >= sizeof ln) WHY("local and central headers of %s disagree", name);
    if ((uint64_t)e->loff + 30 + lnlen > limit || rd(src, e->loff + 30, ln, lnlen) || memcmp(ln, name, lnlen))
        WHY("local and central names of %s disagree", name);
    if (!(e->flags & 8) && (le32(lh + 14) != e->crc || le32(lh + 18) != e->csize || le32(lh + 22) != e->usize))
        WHY("local and central sizes of %s disagree", name);
    uint64_t doff = (uint64_t)e->loff + 30 + lnlen + lxlen;
    if (doff > limit || e->csize > limit - doff) WHY("the data of %s runs past the archive", name);
    c = malloc(e->csize ? e->csize : 1);
    u = malloc(e->usize ? e->usize : 1);
    if (!c || !u) WHY("out of memory");
    if (rd(src, doff, c, e->csize)) WHY("can't read %s", name);
    if (e->method == 0) memcpy(u, c, e->usize);
    else if (lb_inflate(c, e->csize, u, e->usize) != (long)e->usize) WHY("%s doesn't inflate to its size", name);
    if (jar_crc32(u, e->usize) != e->crc) WHY("%s fails its CRC-32", name);
    free(c);
    *outn = e->usize;
    return u;
fail:
    free(c);
    free(u);
    return NULL;
}

static int is_v1_sig(const uint8_t *nm, size_t n) {
    if (n < 9 + 1 + 3 || memcmp(nm, "META-INF/", 9)) return 0;
    if (memchr(nm + 9, '/', n - 9)) return 0;
    size_t s = n - 9;
    const uint8_t *b = nm + 9;
    if (s > 4 && (!memcmp(b + s - 4, ".RSA", 4) || !memcmp(b + s - 4, ".DSA", 4))) return 1;
    if (s > 3 && !memcmp(b + s - 3, ".EC", 3)) return 1;
    return 0;
}

/* every certificate in *seen must be the chosen signer's (id->signer) or one of the older certificates its
 * proof-of-rotation names (id->chain: the verified lineage, id->lineage, and any certificate before a link not checked
 * here, which Android itself verifies at install): an APK whose schemes or SDK ranges name another key is refused,
 * whatever Android APK_SDK would verify → 0, or -1 */
static int signers_agree(const Seen *seen, const ApkId *id, char *why, size_t why_n) {
    for (int i = 0; i < seen->n; i++) {
        char h[65];
        hex_encode(seen->h[i], 32, h);
        int ok = !strcmp(h, id->signer);
        for (int j = 0; !ok && j < id->nchain; j++) ok = !strcmp(h, id->chain[j]);
        if (!ok) WHY("a signer certificate (%.16s...) that is neither the signer's nor in its lineage", h);
    }
    return 0;
fail:
    return -1;
}

/* ---- the content digest (APK Signature Scheme v2, "Integrity-protected contents") ---- */

typedef struct { int big; Sha256 a; Sha512 b; } Hash;
static void h_init(Hash *h, int big) { h->big = big; if (big) sha512_init(&h->b); else sha256_init(&h->a); }
static void h_update(Hash *h, const void *p, size_t n) { if (h->big) sha512_update(&h->b, p, n); else sha256_update(&h->a, p, n); }
static void h_final(Hash *h, uint8_t *out) { if (h->big) sha512_final(&h->b, out); else sha256_final(&h->a, out); }

#define APK_CHUNK (1u << 20)
int apk_content_digest(const ApkSrc *src, uint64_t sb_start, uint64_t cdoff, uint64_t eocd, int sha512, uint8_t out[64]) {
    if (sb_start > cdoff || cdoff > eocd || eocd > src->size || src->size - eocd < 22 || src->size - eocd > 22 + 65535 ||
        sb_start > 0xffffffffu)
        return -1;
    uint64_t off[3] = { 0, cdoff, eocd }, len[3] = { sb_start, eocd - cdoff, src->size - eocd };
    uint64_t chunks = 0;
    for (int i = 0; i < 3; i++) chunks += (len[i] + APK_CHUNK - 1) / APK_CHUNK;
    if (chunks > 0xffffffffu) return -1;
    uint8_t *buf = malloc(APK_CHUNK), pre[5], d[64];
    if (!buf) return -1;
    Hash top, ch;
    h_init(&top, sha512);
    pre[0] = 0x5a;
    pre[1] = (uint8_t)chunks; pre[2] = (uint8_t)(chunks >> 8); pre[3] = (uint8_t)(chunks >> 16); pre[4] = (uint8_t)(chunks >> 24);
    h_update(&top, pre, 5);
    for (int i = 0; i < 3; i++) {
        for (uint64_t at = 0; at < len[i];) {
            size_t k = len[i] - at < APK_CHUNK ? (size_t)(len[i] - at) : APK_CHUNK;
            if (rd(src, off[i] + at, buf, k)) { free(buf); return -1; }
            if (i == 2 && at == 0) {                /* the end record names where the signing block begins */
                buf[16] = (uint8_t)sb_start; buf[17] = (uint8_t)(sb_start >> 8);
                buf[18] = (uint8_t)(sb_start >> 16); buf[19] = (uint8_t)(sb_start >> 24);
            }
            pre[0] = 0xa5;
            pre[1] = (uint8_t)k; pre[2] = (uint8_t)(k >> 8); pre[3] = (uint8_t)(k >> 16); pre[4] = (uint8_t)(k >> 24);
            h_init(&ch, sha512);
            h_update(&ch, pre, 5);
            h_update(&ch, buf, k);
            h_final(&ch, d);
            h_update(&top, d, sha512 ? 64 : 32);
            at += k;
        }
    }
    free(buf);
    h_final(&top, out);
    return 0;
}

/* the native ABIs Android knows (lib/<abi>/<name>.so), in the order the A line lists them */
static const char *const APK_ABIS[APK_ABIS_N] = { "arm64-v8a", "armeabi-v7a", "armeabi", "x86_64", "x86", "riscv64", "mips", "mips64" };
/* a central directory name → the bit of its ABI when it is lib/<abi>/<name>.so with a known abi, else 0 */
static unsigned abi_bit(const uint8_t *nm, size_t n) {
    if (n < 4 + 1 + 1 + 4 || memcmp(nm, "lib/", 4) || memcmp(nm + n - 3, ".so", 3)) return 0;
    const uint8_t *a = nm + 4, *sl = memchr(a, '/', n - 4);
    if (!sl || sl == a || memchr(sl + 1, '/', (size_t)(nm + n - (sl + 1)))) return 0;
    size_t al = (size_t)(sl - a);
    if ((size_t)(nm + n - (sl + 1)) <= 3) return 0;         /* a name before ".so" */
    for (int i = 0; i < APK_ABIS_N; i++)
        if (strlen(APK_ABIS[i]) == al && !memcmp(APK_ABIS[i], a, al)) return 1u << i;
    return 0;
}

static int apk_read(const ApkSrc *src, ApkId *id, Ver *ver, char *why, size_t why_n);
int apk_identity(const ApkSrc *src, ApkId *id, char *why, size_t why_n) { return apk_read(src, id, NULL, why, why_n); }

int apk_verify(const ApkSrc *src, ApkVerified *v, char *why, size_t why_n) {
    Ver ver;
    memset(&ver, 0, sizeof ver);
    memset(v, 0, sizeof *v);
    if (apk_read(src, &v->id, &ver, why, why_n)) { memset(v, 0, sizeof *v); return -1; }
    v->alg = ver.alg;
    v->abis = ver.abis;
    return 0;
}

static int apk_read(const ApkSrc *src, ApkId *id, Ver *ver, char *why, size_t why_n) {
    uint8_t *tail = NULL, *cd = NULL, *mf = NULL, *p7 = NULL;
    memset(id, 0, sizeof *id);
    id->min_sdk = -1;
    uint64_t len = src->size;
    if (len < 22 || len > APK_MAX) WHY("%llu bytes (22 to %llu allowed)", (unsigned long long)len, APK_MAX);
    size_t tn = len > 22 + 65535 ? 22 + 65535 : (size_t)len;
    tail = malloc(tn);
    if (!tail) WHY("out of memory");
    if (rd(src, len - tn, tail, tn)) WHY("can't read the end of the file");
    size_t ei = (size_t)-1;
    for (size_t i = tn - 22 + 1; i-- > 0;)
        if (le32(tail + i) == 0x06054b50 && i + 22 + le16(tail + i + 20) == tn) { ei = i; break; }
    if (ei == (size_t)-1) WHY("no end of central directory");
    const uint8_t *e = tail + ei;
    uint64_t eocd = len - tn + ei;
    if (le16(e + 4) || le16(e + 6) || le16(e + 8) != le16(e + 10)) WHY("a multi-disk zip");
    unsigned cnt = le16(e + 10);
    uint32_t cdsize = le32(e + 12), cdoff = le32(e + 16);
    if (cnt == 0xffff || cdsize == 0xffffffffu || cdoff == 0xffffffffu) WHY("a Zip64 archive");
    if (ei >= 20 && le32(e - 20) == 0x07064b50) WHY("a Zip64 archive");
    if (!cnt) WHY("an empty archive");
    if ((uint64_t)cdoff + cdsize != eocd) WHY("the central directory isn't right before its end record");
    if (cdsize > APK_CD_MAX) WHY("a central directory over %u bytes", APK_CD_MAX);
    if (cdsize < 46) WHY("a central directory too small");
    cd = malloc(cdsize);
    if (!cd) WHY("out of memory");
    if (rd(src, cdoff, cd, cdsize)) WHY("can't read the central directory");
    free(tail);
    tail = NULL;

    /* the signing block first: it bounds where entries may lie */
    uint64_t data_end;
    Seen seen = { 0 };
    int sb = sig_block(src, cdoff, &data_end, id, &seen, ver, why, why_n);
    if (sb < 0) goto fail;
    if (ver && sb != 1) WHY("no v2/v3/v3.1 signer for SDK %d: nothing to verify", APK_SDK);

    CEnt man = { 0 }, v1 = { 0 };
    int nman = 0, nv1 = 0;
    size_t p = 0;
    for (unsigned k = 0; k < cnt; k++) {
        if (p + 46 > cdsize || le32(cd + p) != 0x02014b50) WHY("a bad central directory entry");
        const uint8_t *c = cd + p;
        CEnt ce = { le16(c + 8), le16(c + 10), le32(c + 16), le32(c + 20), le32(c + 24), le32(c + 42), (uint16_t)le16(c + 28), p + 46 };
        unsigned xlen = le16(c + 30), clen = le16(c + 32);
        if (p + 46 + (size_t)ce.nlen + xlen + clen > cdsize) WHY("a central entry runs past the directory");
        if (le16(c + 34)) WHY("a multi-disk entry");
        if (ce.csize == 0xffffffffu || ce.usize == 0xffffffffu || ce.loff == 0xffffffffu) WHY("a Zip64 entry");
        if (ce.loff >= data_end) WHY("an entry inside the signing block or the central directory");
        const uint8_t *nm = c + 46;
        if (ver) ver->abis |= abi_bit(nm, ce.nlen);
        if (ce.nlen == 19 && !memcmp(nm, "AndroidManifest.xml", 19)) {
            if (nman++) WHY("two AndroidManifest.xml entries");
            man = ce;
        } else if (is_v1_sig(nm, ce.nlen)) {
            if (!nv1++) v1 = ce;
        }
        p += 46 + (size_t)ce.nlen + xlen + clen;
    }
    if (p != cdsize) WHY("the central directory has %zu bytes past its entries", (size_t)cdsize - p);
    if (!nman) WHY("no AndroidManifest.xml");

    size_t mn = 0;
    mf = read_entry(src, &man, "AndroidManifest.xml", data_end, APK_MANIFEST_MAX, &mn, why, why_n);
    if (!mf) goto fail;
    if (apk_manifest(mf, mn, id, why, why_n)) goto fail;

    if (!sb && !nv1) WHY("not signed (no v2/v3 block, no v1 signature)");
    if (nv1) {
        /* also beside a v2 / v3 block: Android doesn't read v1 then, but its signer must still be the same key */
        if (nv1 > 1) WHY("%d v1 signature files (exactly one allowed)", nv1);
        char nm[256];
        if (v1.nlen >= sizeof nm) WHY("a v1 signature name over 255 bytes");
        memcpy(nm, cd + v1.noff, v1.nlen);
        nm[v1.nlen] = 0;
        size_t pn = 0;
        p7 = read_entry(src, &v1, nm, data_end, APK_V1SIG_MAX, &pn, why, why_n);
        if (!p7) goto fail;
        uint8_t sha[32];
        if (v1_signer(p7, pn, sha, why, why_n)) goto fail;
        if (sb) {
            if (seen.n >= APK_SEEN_MAX) WHY("over %d signer certificates", APK_SEEN_MAX);
            memcpy(seen.h[seen.n++], sha, 32);
        } else {
            hex_encode(sha, 32, id->signer);
            id->scheme = 1;
        }
    }
    if (signers_agree(&seen, id, why, why_n)) goto fail;
    if (ver) {
        uint8_t dg[64];
        if (!ver->alg || apk_content_digest(src, data_end, cdoff, eocd, ver->alg == 0x0104, dg))
            WHY("can't compute the content digest");
        if (memcmp(dg, ver->digest, ver->dlen)) WHY("the content digest doesn't match the signed one: the APK was changed");
    }
    free(cd);
    free(mf);
    free(p7);
    return 0;
fail:
    free(tail);
    free(cd);
    free(mf);
    free(p7);
    return -1;
}

/* ---- binary XML ---- */

#define AX_NONE 0xffffffffu
#define RES_XML 0x0003
#define RES_STRING_POOL 0x0001
#define RES_RESOURCE_MAP 0x0180
#define RES_START_ELEMENT 0x0102
#define RES_END_ELEMENT 0x0103
#define TYPE_STRING 0x03
#define TYPE_INT_DEC 0x10
#define TYPE_INT_HEX 0x11
static const char ANDROID_NS[] = "http://schemas.android.com/apk/res/android";

typedef struct {
    const uint8_t *x;
    size_t pool, count, strings, end;         /* offsets in x */
    int utf8, have_pool;
    size_t map, mapn;
} Ax;

/* string i as ASCII into out → 0, 1 (not ASCII, or longer than cap - 1: never equal to what is looked for), or -1
 * (malformed) */
static int ax_str(const Ax *a, uint32_t i, char *out, size_t cap) {
    out[0] = 0;
    if (i >= a->count) return -1;
    uint64_t pos = (uint64_t)a->strings + le32(a->x + a->pool + i * 4);
    if (pos >= a->end) return -1;
    size_t end = a->end, n, o = 0;
    const uint8_t *x = a->x;
    if (a->utf8) {
        for (int pass = 0; pass < 2; pass++) {            /* length in characters, then in bytes */
            if (pos >= end) return -1;
            n = x[pos++];
            if (n & 0x80) {
                if (pos >= end) return -1;
                n = (n & 0x7f) << 8 | x[pos++];
            }
        }
        if (n > end - pos) return -1;
        int bad = n >= cap;
        for (size_t k = 0; k < n && !bad; k++) {
            uint8_t ch = x[pos + k];
            if (ch < 0x20 || ch >= 0x7f) bad = 1;
            else out[o++] = (char)ch;
        }
        out[bad ? 0 : o] = 0;
        return bad;
    }
    if (end - pos < 2) return -1;
    n = le16(x + pos);
    pos += 2;
    if (n & 0x8000) {
        if (end - pos < 2) return -1;
        n = (n & 0x7fff) << 16 | le16(x + pos);
        pos += 2;
    }
    if (n > (end - pos) / 2) return -1;
    int bad = n >= cap;
    for (size_t k = 0; k < n && !bad; k++) {
        uint32_t ch = le16(x + pos + 2 * k);
        if (ch < 0x20 || ch >= 0x7f) bad = 1;
        else out[o++] = (char)ch;
    }
    out[bad ? 0 : o] = 0;
    return bad;
}
/* 1 if string i is s, 0 if not, -1 malformed; AX_NONE is no string */
static int ax_is(const Ax *a, uint32_t i, const char *s) {
    char b[64];
    if (i == AX_NONE) return 0;
    int r = ax_str(a, i, b, sizeof b);
    if (r < 0) return -1;
    return !r && !strcmp(b, s);
}

static const struct { uint32_t id; const char *name; } KNOWN[] = {
    { 0x0101021bu, "versionCode" }, { 0x01010576u, "versionCodeMajor" }, { 0x0101020cu, "minSdkVersion" },
};
enum { K_CODE, K_MAJOR, K_MINSDK, K_N };

/* which known attribute this is (K_*), -1 none, -2 malformed or contradictory: by resource id and by name in the
 * android namespace; an id and a name that point at different things, or an id whose non-empty name isn't its own,
 * are refused */
static int ax_known(const Ax *a, uint32_t ns, uint32_t name) {
    int byid = -1, byname = -1;
    if (name < a->mapn) {
        uint32_t rid = le32(a->x + a->map + name * 4);
        for (int k = 0; k < K_N; k++) if (KNOWN[k].id == rid) byid = k;
    }
    char nb[64];
    int r = ax_str(a, name, nb, sizeof nb);
    if (r < 0) return -2;
    if (ns != AX_NONE) {
        int an = ax_is(a, ns, ANDROID_NS);
        if (an < 0) return -2;
        if (an && !r) for (int k = 0; k < K_N; k++) if (!strcmp(nb, KNOWN[k].name)) byname = k;
    }
    if (byid >= 0) {
        if (byname >= 0 && byname != byid) return -2;
        if (r || (nb[0] && strcmp(nb, KNOWN[byid].name))) return -2;
        return byid;
    }
    return byname;
}

/* Android's package grammar: dot-separated segments starting with a letter, at least two */
static int pkg_ok(const char *p) {
    int segs = 0, start = 1;
    if (strlen(p) > APK_PKG_MAX) return 0;
    for (const char *q = p; *q; q++) {
        char ch = *q;
        int alpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        if (ch == '.') { if (start) return 0; start = 1; continue; }
        if (start) { if (!alpha) return 0; segs++; start = 0; continue; }
        if (!alpha && !(ch >= '0' && ch <= '9') && ch != '_') return 0;
    }
    return !start && segs >= 2;
}

int apk_manifest(const uint8_t *x, size_t n, ApkId *id, char *why, size_t why_n) {
    Ax a = { 0 };
    a.x = x;
    if (n < 8 || n > APK_MANIFEST_MAX) WHY("AndroidManifest.xml is %zu bytes", n);
    if (le16(x) != RES_XML || le16(x + 2) < 8 || le32(x + 4) > n || le16(x + 2) > le32(x + 4))
        WHY("AndroidManifest.xml isn't binary XML");
    size_t size = le32(x + 4), p = le16(x + 2);
    int depth = 0, roots = 0, in_manifest = 0, have_pkg = 0, have_sdk_el = 0;
    int seen[K_N] = { 0 };
    int64_t val[K_N] = { 0 };
    while (p < size) {
        if (size - p < 8) WHY("a chunk header runs past the XML");
        const uint8_t *c = x + p;
        uint32_t type = le16(c), hs = le16(c + 2), cs = le32(c + 4);
        if (hs < 8 || cs < hs || cs > size - p) WHY("a chunk runs past the XML");
        if (type == RES_STRING_POOL) {
            if (a.have_pool++) WHY("two string pools");
            if (hs < 28) WHY("a short string pool header");
            uint32_t sc = le32(c + 8), stc = le32(c + 12), fl = le32(c + 16), ss = le32(c + 20), sts = le32(c + 24);
            if ((uint64_t)hs + ((uint64_t)sc + stc) * 4 > cs) WHY("the string offsets run past the pool");
            if (sc && (ss < hs + ((uint64_t)sc + stc) * 4 || ss >= cs)) WHY("the strings lie outside the pool");
            a.pool = p + hs;
            a.count = sc;
            a.strings = p + ss;
            a.end = p + (sts > ss && sts <= cs ? sts : cs);
            a.utf8 = (fl & 0x100) != 0;
        } else if (type == RES_RESOURCE_MAP) {
            if (a.mapn || a.map) WHY("two resource maps");
            a.map = p + hs;
            a.mapn = (cs - hs) / 4;
        } else if (type == RES_START_ELEMENT) {
            if (!a.have_pool) WHY("an element before the string pool");
            if (hs < 16 || cs - hs < 20) WHY("a short element");
            const uint8_t *ext = c + hs;
            uint32_t ens = le32(ext), ename = le32(ext + 4);
            uint32_t ast = le16(ext + 8), asz = le16(ext + 10), acnt = le16(ext + 12);
            if (acnt && (asz < 20 || (uint64_t)hs + ast + (uint64_t)asz * acnt > cs)) WHY("attributes run past their element");
            if (depth == 0) {
                if (roots++) WHY("two root elements");
                if (ens != AX_NONE || ax_is(&a, ename, "manifest") != 1) WHY("the root element isn't <manifest>");
                in_manifest = 1;
            }
            int is_sdk = 0;
            if (depth == 1 && ens == AX_NONE) {
                int r = ax_is(&a, ename, "uses-sdk");
                if (r < 0) WHY("a bad element name");
                if (r) {
                    if (have_sdk_el++) WHY("two <uses-sdk> elements");
                    is_sdk = 1;
                }
            }
            for (uint32_t k = 0; k < acnt && (depth == 0 || is_sdk); k++) {
                const uint8_t *at = ext + ast + (size_t)k * asz;
                uint32_t ans = le32(at), aname = le32(at + 4), raw = le32(at + 8), dtype = at[15], data = le32(at + 16);
                if (depth == 0 && ans == AX_NONE) {
                    int r = ax_is(&a, aname, "package");
                    if (r < 0) WHY("a bad attribute name");
                    if (r) {
                        if (have_pkg++) WHY("two package attributes");
                        uint32_t si = raw != AX_NONE ? raw : dtype == TYPE_STRING ? data : AX_NONE;
                        if (si == AX_NONE) WHY("the package attribute isn't a string");
                        int s = ax_str(&a, si, id->package, sizeof id->package);
                        if (s < 0) WHY("a bad package string");
                        if (s) WHY("a package name that isn't ASCII or is too long");
                        continue;
                    }
                }
                int kn = ax_known(&a, ans, aname);
                if (kn == -2) WHY("an attribute whose name and resource id disagree");
                if (kn < 0) continue;
                if ((depth == 0) != (kn != K_MINSDK)) continue;   /* versionCode* on <manifest>, minSdk on <uses-sdk> */
                if (seen[kn]++) WHY("%s twice", KNOWN[kn].name);
                if (dtype == TYPE_INT_DEC || dtype == TYPE_INT_HEX) {
                    val[kn] = (int32_t)data;
                } else if (kn == K_MINSDK && dtype == TYPE_STRING) {
                    char sv[16];
                    if (ax_str(&a, raw != AX_NONE ? raw : data, sv, sizeof sv) || !sv[0]) WHY("a minSdkVersion that isn't a number");
                    long long v = 0;
                    for (char *q = sv; *q; q++) {
                        if (*q < '0' || *q > '9') WHY("a preview SDK as minSdkVersion (%s)", sv);
                        v = v * 10 + (*q - '0');
                        if (v > 100000) WHY("minSdkVersion out of range");
                    }
                    val[kn] = v;
                } else {
                    WHY("%s isn't an integer", KNOWN[kn].name);
                }
            }
            depth++;
        } else if (type == RES_END_ELEMENT) {
            if (!depth--) WHY("an element ends that never started");
        }
        p += cs;
    }
    if (depth) WHY("an element never ends");
    if (!in_manifest) WHY("no <manifest> element");
    if (!have_pkg || !id->package[0]) WHY("no package name");
    if (!pkg_ok(id->package)) WHY("a bad package name");
    if (!seen[K_CODE]) WHY("no versionCode");
    if (seen[K_MAJOR] && val[K_MAJOR] < 0) WHY("a negative versionCodeMajor");
    id->version_code = (long long)((uint64_t)val[K_MAJOR] << 32 | (uint32_t)val[K_CODE]);
    if (seen[K_MINSDK]) {
        if (val[K_MINSDK] < 1 || val[K_MINSDK] > 999) WHY("minSdkVersion %lld out of range", (long long)val[K_MINSDK]);
        id->min_sdk = (int)val[K_MINSDK];
    } else {
        id->min_sdk = -1;
    }
    return 0;
fail:
    return -1;
}

int apk_line(const ApkId *id, char *out, size_t cap) {
    char lin[APK_LINEAGE_MAX * 65 + 1];
    size_t o = 0;
    if (id->nlineage < 0 || id->nlineage > APK_LINEAGE_MAX) return -1;
    for (int i = 0; i < id->nlineage; i++) {
        if (i) lin[o++] = ',';
        memcpy(lin + o, id->lineage[i], 64);
        o += 64;
    }
    lin[o] = 0;
    int n = snprintf(out, cap, "P\t%s\t%lld\t%s\t%d\t%s\n", id->package, id->version_code, id->signer, id->min_sdk, lin);
    return n > 0 && (size_t)n < cap ? n : -1;
}

/* ---- --apk-verify's lines ---- */

const char *apk_abi_name(int i) { return i >= 0 && i < APK_ABIS_N ? APK_ABIS[i] : NULL; }

int apk_vlines(const ApkVerified *v, char *out, size_t cap) {
    const ApkId *id = &v->id;
    if (id->nchain < 0 || id->nchain > APK_LINEAGE_MAX || id->nlineage < 0 || id->nlineage > id->nchain) return -1;
    if ((v->alg != 0x0103 && v->alg != 0x0104) || (id->scheme != 31 && id->scheme != 3 && id->scheme != 2)) return -1;
    int o = apk_line(id, out, cap);
    if (o < 0) return -1;
    for (int i = 0; i < id->nchain; i++) {
        int k = snprintf(out + o, cap - (size_t)o, "L\t%d\t%s\t%d\n", i, id->chain[i], i >= id->nchain - id->nlineage);
        if (k < 0 || (size_t)k >= cap - (size_t)o) return -1;
        o += k;
    }
    if ((size_t)o + 3 > cap) return -1;
    out[o++] = 'A';
    out[o++] = '\t';
    int first = 1;
    for (int i = 0; i < APK_ABIS_N; i++) {
        if (!(v->abis & (1u << i))) continue;
        size_t l = strlen(APK_ABIS[i]);
        if ((size_t)o + l + 2 > cap) return -1;
        if (!first) out[o++] = ',';
        memcpy(out + o, APK_ABIS[i], l);
        o += (int)l;
        first = 0;
    }
    out[o++] = '\n';
    int k = snprintf(out + o, cap - (size_t)o, "E\tverified\t%d\t%04x\n", id->scheme, (unsigned)v->alg);
    if (k < 0 || (size_t)k >= cap - (size_t)o) return -1;
    return o + k;
}

static int hex64_ok(const char *s, size_t n) {
    if (n != 64) return 0;
    for (size_t i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}
/* a decimal of 1 to max digits without a leading zero (or "0") → its value, or -1 */
static long long dec_val(const char *s, size_t n, size_t max) {
    if (!n || n > max || (n > 1 && s[0] == '0')) return -1;
    long long v = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        if (v > (0x7fffffffffffffffLL - (s[i] - '0')) / 10) return -1;
        v = v * 10 + (s[i] - '0');
    }
    return v;
}
/* splits one line [p, e) at tabs into at most max fields → the count, or -1 (a field over its room) */
typedef struct { const char *p; size_t n; } Fld;
static int split(const char *p, const char *e, Fld *f, int max) {
    int k = 0;
    for (;;) {
        const char *t = memchr(p, '\t', (size_t)(e - p));
        if (k >= max) return -1;
        f[k].p = p;
        f[k].n = (size_t)((t ? t : e) - p);
        k++;
        if (!t) return k;
        p = t + 1;
    }
}
static int fld_is(Fld f, const char *s) { return f.n == strlen(s) && !memcmp(f.p, s, f.n); }

int apk_vparse(const char *out, size_t n, ApkVerified *v) {
    memset(v, 0, sizeof *v);
    ApkId *id = &v->id;
    if (!n || n > APK_VOUT_MAX || out[n - 1] != '\n' || memchr(out, 0, n)) goto fail;
    const char *p = out, *end = out + n;
    int stage = 0, nl = 0, nones = 0;            /* stage: 0 want P, 1 L or A, 2 want E, 3 done */
    while (p < end) {
        const char *e = memchr(p, '\n', (size_t)(end - p));
        Fld f[8];
        if (stage == 3 || !e || e - p < 2 || p[1] != '\t') goto fail;
        int k = split(p + 2, e, f, 8);
        char t = p[0];
        if (stage == 0) {
            long long vc, ms;
            if (t != 'P' || k != 5 || !f[0].n || f[0].n > APK_PKG_MAX || !hex64_ok(f[2].p, f[2].n)) goto fail;
            memcpy(id->package, f[0].p, f[0].n);
            id->package[f[0].n] = 0;
            if (!pkg_ok(id->package) || (vc = dec_val(f[1].p, f[1].n, 19)) < 0) goto fail;
            id->version_code = vc;
            memcpy(id->signer, f[2].p, 64);
            if (fld_is(f[3], "-1")) id->min_sdk = -1;
            else if ((ms = dec_val(f[3].p, f[3].n, 3)) < 1) goto fail;
            else id->min_sdk = (int)ms;
            /* the lineage: empty or 64-hex certificates, comma-separated; checked against the L lines below */
            const char *q = f[4].p, *qe = f[4].p + f[4].n;
            while (q < qe) {
                if (id->nlineage >= APK_LINEAGE_MAX || qe - q < 64 || !hex64_ok(q, 64)) goto fail;
                memcpy(id->lineage[id->nlineage], q, 64);
                id->lineage[id->nlineage++][64] = 0;
                q += 64;
                if (q < qe && (*q++ != ',' || q == qe)) goto fail;
            }
            stage = 1;
        } else if (stage == 1 && t == 'L') {
            long long i, fl;
            if (k != 3 || (i = dec_val(f[0].p, f[0].n, 1)) != nl || nl >= APK_LINEAGE_MAX || !hex64_ok(f[1].p, f[1].n) ||
                (fl = dec_val(f[2].p, f[2].n, 1)) < 0 || fl > 1)
                goto fail;
            memcpy(id->chain[nl], f[1].p, 64);
            id->chain[nl][64] = 0;
            if (!strcmp(id->chain[nl], id->signer)) goto fail;
            for (int j = 0; j < nl; j++) if (!strcmp(id->chain[j], id->chain[nl])) goto fail;
            if (fl) {                            /* a flag-1 certificate: the next of P's lineage, in order */
                if (nones >= id->nlineage || strcmp(id->lineage[nones], id->chain[nl])) goto fail;
                nones++;
            } else if (nones) {
                goto fail;                       /* once verified up to the signer, every later one is too */
            }
            nl++;
        } else if (stage == 1 && t == 'A') {
            unsigned ab = 0;
            int last = -1;
            if (k != 1) goto fail;
            const char *q = f[0].p, *qe = f[0].p + f[0].n;
            while (q < qe) {
                const char *c = memchr(q, ',', (size_t)(qe - q));
                size_t l = (size_t)((c ? c : qe) - q);
                int hit = -1;
                for (int j = 0; j < APK_ABIS_N; j++) if (strlen(APK_ABIS[j]) == l && !memcmp(APK_ABIS[j], q, l)) hit = j;
                if (hit <= last) goto fail;      /* unknown, repeated or out of order */
                ab |= 1u << hit;
                last = hit;
                if (!c) break;
                q = c + 1;
                if (q == qe) goto fail;
            }
            if (nones != id->nlineage) goto fail;
            v->abis = ab;
            id->nchain = nl;
            stage = 2;
        } else if (stage == 2 && t == 'E') {
            if (k != 3 || !fld_is(f[0], "verified")) goto fail;
            if (fld_is(f[1], "31")) id->scheme = 31;
            else if (fld_is(f[1], "3")) id->scheme = 3;
            else if (fld_is(f[1], "2")) id->scheme = 2;
            else goto fail;
            if (fld_is(f[2], "0103")) v->alg = 0x0103;
            else if (fld_is(f[2], "0104")) v->alg = 0x0104;
            else goto fail;
            stage = 3;
        } else {
            goto fail;
        }
        p = e + 1;
    }
    if (stage != 3) goto fail;
    return 0;
fail:
    memset(v, 0, sizeof *v);
    return -1;
}
