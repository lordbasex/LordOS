/* (LordOS copy of LordOS-bridge store/fdroid/apk.c, f2a943e; keep the two in step.) */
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

/* ---- the v2 / v3 signing block ---- */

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
static int u32_take(Sl *s) {
    if (s->n < 4) return -1;
    s->p += 4;
    s->n -= 4;
    return 0;
}

/* the value of the v2 (v3 = 0) or v3 (v3 = 1) scheme's ID → the first certificate's SHA-256. Bytes after the
 * fields are ignored, as Android's own verifier (ApkSignatureSchemeV2/V3Verifier) ignores them: apksigner writes 4
 * zero bytes after a v2 signed data's additional attributes, and the identity read here must be the one Android
 * reads. Every signer in the list is counted, as Android walks them all. */
static int v23_signer(const uint8_t *val, size_t n, int v3, uint8_t sha[32], char *why, size_t why_n) {
    const char *sch = v3 ? "v3" : "v2";
    Sl v = { val, n }, signers, signer, sd, digests, certs, attrs, sigs, key, first;
    if (lp(&v, &signers)) WHY("the %s block isn't a list of signers", sch);
    int count = 0;
    Sl it = signers;
    while (it.n) {
        if (lp(&it, &signer)) WHY("a %s signer runs past its list", sch);
        if (!count++) first = signer;
    }
    if (count != 1) WHY("%d %s signers (exactly one allowed)", count, sch);
    Sl s = first;
    if (lp(&s, &sd)) WHY("a %s signer without signed data", sch);
    if (v3 && (u32_take(&s) || u32_take(&s))) WHY("a v3 signer without its SDK range");
    if (lp(&s, &sigs) || lp(&s, &key)) WHY("a %s signer that isn't signed data, signatures and a key", sch);
    if (!sigs.n || !key.n) WHY("a %s signer without signatures or key", sch);
    if (lp(&sd, &digests) || lp(&sd, &certs)) WHY("%s signed data without digests or certificates", sch);
    if (v3 && (u32_take(&sd) || u32_take(&sd))) WHY("v3 signed data without its SDK range");
    if (lp(&sd, &attrs)) WHY("%s signed data without its attributes", sch);
    if (!digests.n) WHY("%s signed data without digests", sch);
    int k = 0;
    while (certs.n) {
        Sl c;
        if (++k > APK_CERTS_MAX) WHY("over %d %s certificates", APK_CERTS_MAX, sch);
        if (lp(&certs, &c) || !c.n || der_whole_seq(c.p, c.n)) WHY("a %s certificate that isn't DER", sch);
        if (k == 1) sha256(c.p, c.n, sha);
    }
    if (!k) WHY("a %s signer without certificates", sch);
    return 0;
fail:
    return -1;
}

#define SIG_V2 0x7109871au
#define SIG_V3 0xf05368c0u
static const char SIG_MAGIC[16] = { 'A', 'P', 'K', ' ', 'S', 'i', 'g', ' ', 'B', 'l', 'o', 'c', 'k', ' ', '4', '2' };

/* → 1 signer found (sha, *scheme), 0 no block or no v2/v3 in it, -1 refused. *start: where the block begins (cdoff
 * when there is none). */
static int sig_block(const ApkSrc *src, uint64_t cdoff, uint64_t *start, uint8_t sha[32], int *scheme,
                     char *why, size_t why_n) {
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
    uint64_t p = b + 8, end = cdoff - 24, v2off = 0, v3off = 0, v2len = 0, v3len = 0;
    int pairs = 0, has2 = 0, has3 = 0;
    while (p < end) {
        uint8_t ph[12];
        if (++pairs > APK_SIGPAIRS_MAX) WHY("over %d entries in the signing block", APK_SIGPAIRS_MAX);
        if (end - p < 12 || rd(src, p, ph, 12)) WHY("a signing block entry runs past the block");
        uint64_t len = le64(ph);
        uint32_t idv = le32(ph + 8);
        if (len < 4 || len > end - p - 8) WHY("a signing block entry's length runs past the block");
        if (idv == SIG_V2) { if (has2++) WHY("two v2 entries"); v2off = p + 12; v2len = len - 4; }
        if (idv == SIG_V3) { if (has3++) WHY("two v3 entries"); v3off = p + 12; v3len = len - 4; }
        p += 8 + len;
    }
    *start = b;
    if (!has2 && !has3) return 0;
    int v3 = has3;
    uint64_t off = v3 ? v3off : v2off, len = v3 ? v3len : v2len;
    if (len > APK_SIGVAL_MAX) WHY("a %s entry over %u bytes", v3 ? "v3" : "v2", APK_SIGVAL_MAX);
    val = malloc(len ? (size_t)len : 1);
    if (!val) WHY("out of memory");
    if (rd(src, off, val, (size_t)len)) WHY("can't read the signing block");
    if (v23_signer(val, (size_t)len, v3, sha, why, why_n)) goto fail;
    free(val);
    *scheme = v3 ? 3 : 2;
    return 1;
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

int apk_identity(const ApkSrc *src, ApkId *id, char *why, size_t why_n) {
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
    uint8_t sha[32];
    int scheme = 0;
    uint64_t data_end;
    int sb = sig_block(src, cdoff, &data_end, sha, &scheme, why, why_n);
    if (sb < 0) goto fail;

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

    if (!sb) {
        if (!nv1) WHY("not signed (no v2/v3 block, no v1 signature)");
        if (nv1 > 1) WHY("%d v1 signature files (exactly one allowed)", nv1);
        char nm[256];
        if (v1.nlen >= sizeof nm) WHY("a v1 signature name over 255 bytes");
        memcpy(nm, cd + v1.noff, v1.nlen);
        nm[v1.nlen] = 0;
        size_t pn = 0;
        p7 = read_entry(src, &v1, nm, data_end, APK_V1SIG_MAX, &pn, why, why_n);
        if (!p7) goto fail;
        if (v1_signer(p7, pn, sha, why, why_n)) goto fail;
        scheme = 1;
    }
    hex_encode(sha, 32, id->signer);
    id->scheme = scheme;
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
    /* Android's package grammar: dot-separated segments starting with a letter, at least two */
    {
        int segs = 0, start = 1;
        for (const char *q = id->package; *q; q++) {
            char ch = *q;
            int alpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            if (ch == '.') { if (start) WHY("a bad package name"); start = 1; continue; }
            if (start) { if (!alpha) WHY("a bad package name"); segs++; start = 0; continue; }
            if (!alpha && !(ch >= '0' && ch <= '9') && ch != '_') WHY("a bad package name");
        }
        if (start || segs < 2) WHY("a bad package name");
    }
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
    int n = snprintf(out, cap, "P\t%s\t%lld\t%s\t%d\n", id->package, id->version_code, id->signer, id->min_sdk);
    return n > 0 && (size_t)n < cap ? n : -1;
}
