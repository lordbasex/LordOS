/* pgpw.c — OpenPGP signing, encryption and decryption for lord-mailpriv (pgpw.h, docs/MAIL-SIGN-ENCRYPT.md). Every
 * primitive is OpenSSL's; the packets are ours. Nothing here touches a file or the network: buffers in, buffers out. */
#include "pgpw.h"
#include "../pkg/crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/core_names.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>

/* stb_image's zlib decoder (mail/pgpzlib.c) for compressed messages */
char *stbi_zlib_decode_malloc_guesssize_headerflag(const char *buffer, int len, int initial_size, int *outlen, int parse_header);

static const uint8_t OID_ED25519[] = { 0x2B, 0x06, 0x01, 0x04, 0x01, 0xDA, 0x47, 0x0F, 0x01 };
static const uint8_t OID_CV25519[] = { 0x2B, 0x06, 0x01, 0x04, 0x01, 0x97, 0x55, 0x01, 0x05, 0x01 };

/* ---- buffers ---- */

void pwb_add(PwBuf *b, const void *p, size_t n) {
    if (b->oom || !n) return;
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + n) cap *= 2;
        uint8_t *np = malloc(cap);
        if (!np) { b->oom = 1; return; }
        if (b->p) { memcpy(np, b->p, b->n); OPENSSL_cleanse(b->p, b->cap); free(b->p); }
        b->p = np;
        b->cap = cap;
    }
    memcpy(b->p + b->n, p, n);
    b->n += n;
}
static void pwb_u8(PwBuf *b, uint8_t v) { pwb_add(b, &v, 1); }
static void pwb_u16(PwBuf *b, unsigned v) { uint8_t x[2] = { (uint8_t)(v >> 8), (uint8_t)v }; pwb_add(b, x, 2); }
static void pwb_u32(PwBuf *b, uint32_t v) { uint8_t x[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; pwb_add(b, x, 4); }
void pwb_free(PwBuf *b) {
    if (b->p) { OPENSSL_cleanse(b->p, b->cap); free(b->p); }
    memset(b, 0, sizeof *b);
}

/* a new-format packet header */
static void pkt_head(PwBuf *b, int tag, size_t len) {
    pwb_u8(b, (uint8_t)(0xC0 | tag));
    if (len < 192) pwb_u8(b, (uint8_t)len);
    else if (len < 8384) { pwb_u8(b, (uint8_t)(((len - 192) >> 8) + 192)); pwb_u8(b, (uint8_t)((len - 192) & 0xff)); }
    else { pwb_u8(b, 255); pwb_u32(b, (uint32_t)len); }
}
static void pkt(PwBuf *b, int tag, const uint8_t *body, size_t len) { pkt_head(b, tag, len); pwb_add(b, body, len); }

/* an MPI from big-endian bytes */
static void mpi(PwBuf *b, const uint8_t *v, size_t n) {
    while (n && !*v) { v++; n--; }
    unsigned bits = n ? (unsigned)(n - 1) * 8 : 0;
    if (n) for (uint8_t t = v[0]; t; t >>= 1) bits++;
    pwb_u16(b, bits);
    pwb_add(b, v, n);
}

static int rd_mpi(const uint8_t **p, const uint8_t *end, const uint8_t **v, size_t *vlen) {
    if (end - *p < 2) return -1;
    size_t bits = (size_t)(*p)[0] << 8 | (*p)[1];
    size_t n = (bits + 7) / 8;
    if ((size_t)(end - *p - 2) < n) return -1;
    *v = *p + 2;
    *vlen = n;
    *p += 2 + n;
    return 0;
}

/* an MPI into exactly 32 bytes (left-padded) */
static int mpi32(const uint8_t *v, size_t n, uint8_t out[32]) {
    while (n && !*v) { v++; n--; }
    if (n > 32) return -1;
    memset(out, 0, 32);
    memcpy(out + 32 - n, v, n);
    return 0;
}

void pw_fpr_hex(const uint8_t fpr[20], char out[41]) {
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 20; i++) { out[2 * i] = hx[fpr[i] >> 4]; out[2 * i + 1] = hx[fpr[i] & 15]; }
    out[40] = 0;
}

/* ---- hashes ---- */

static const EVP_MD *md_of(int alg) {
    switch (alg) {
    case 2: return EVP_sha1();
    case 8: return EVP_sha256();
    case 9: return EVP_sha384();
    case 10: return EVP_sha512();
    case 11: return EVP_sha224();
    default: return NULL;
    }
}

static void sha1_of(const uint8_t *const *parts, const size_t *lens, int n, uint8_t out[20]) {
    EVP_MD_CTX *c = EVP_MD_CTX_new();
    unsigned ol = 0;
    EVP_DigestInit_ex(c, EVP_sha1(), NULL);
    for (int i = 0; i < n; i++) EVP_DigestUpdate(c, parts[i], lens[i]);
    EVP_DigestFinal_ex(c, out, &ol);
    EVP_MD_CTX_free(c);
}

static void fpr_of(const uint8_t *body, size_t len, uint8_t out[20]) {
    uint8_t hdr[3] = { 0x99, (uint8_t)(len >> 8), (uint8_t)len };
    const uint8_t *parts[2] = { hdr, body };
    size_t lens[2] = { 3, len };
    sha1_of(parts, lens, 2, out);
}

static int cipher_keylen(int alg) { return alg == 7 ? 16 : alg == 8 ? 24 : alg == 9 ? 32 : 0; }
static const EVP_CIPHER *cfb_of(int alg) { return alg == 7 ? EVP_aes_128_cfb128() : alg == 8 ? EVP_aes_192_cfb128() : alg == 9 ? EVP_aes_256_cfb128() : NULL; }

/* AES-CFB over buf in place, from iv (16 bytes; NULL = zero) */
static int cfb(int alg, const uint8_t *key, const uint8_t *iv, uint8_t *buf, size_t n, int enc) {
    const EVP_CIPHER *c = cfb_of(alg);
    if (!c) return -1;
    uint8_t zero[16] = { 0 };
    EVP_CIPHER_CTX *x = EVP_CIPHER_CTX_new();
    int ok = x && EVP_CipherInit_ex(x, c, NULL, key, iv ? iv : zero, enc);
    for (size_t o = 0; ok && o < n;) {
        int chunk = n - o > (1u << 30) ? (1 << 30) : (int)(n - o), ol = 0;
        ok = EVP_CipherUpdate(x, buf + o, &ol, buf + o, chunk);
        o += (size_t)chunk;
    }
    EVP_CIPHER_CTX_free(x);
    return ok ? 0 : -1;
}

/* ---- keys ---- */

static void key_clear(PwKey *k) {
    if (k->rsa) EVP_PKEY_free(k->rsa);
    if (k->secmpi) { OPENSSL_cleanse(k->secmpi, k->secmpilen); free(k->secmpi); }
    free(k->pubpkt);
    OPENSSL_cleanse(k, sizeof *k);
}

void pw_secret_free(PwSecret *k) {
    key_clear(&k->primary);
    for (int i = 0; i < k->nsub; i++) key_clear(&k->sub[i]);
    pwb_free(&k->bare);
    pwb_free(&k->pub);
    OPENSSL_cleanse(k, sizeof *k);
}

static void pub_body_25519(PwBuf *b, int alg, int64_t created, const uint8_t pub[32], int kh, int kc) {
    pwb_u8(b, 4);
    pwb_u32(b, (uint32_t)created);
    pwb_u8(b, (uint8_t)alg);
    const uint8_t *oid = alg == PGP_EDDSA ? OID_ED25519 : OID_CV25519;
    size_t ol = alg == PGP_EDDSA ? sizeof OID_ED25519 : sizeof OID_CV25519;
    pwb_u8(b, (uint8_t)ol);
    pwb_add(b, oid, ol);
    uint8_t v[33];
    v[0] = 0x40;
    memcpy(v + 1, pub, 32);
    mpi(b, v, 33);
    if (alg == PGP_ECDH) { pwb_u8(b, 3); pwb_u8(b, 1); pwb_u8(b, (uint8_t)kh); pwb_u8(b, (uint8_t)kc); }
}

static uint16_t cksum(const uint8_t *p, size_t n) { unsigned s = 0; for (size_t i = 0; i < n; i++) s += p[i]; return (uint16_t)s; }

/* the bare secret packet body: public part + 0 + MPIs + checksum */
static void secret_body(PwBuf *b, const PwKey *k) {
    pwb_add(b, k->pubpkt, k->pubpktlen);
    pwb_u8(b, 0);
    pwb_add(b, k->secmpi, k->secmpilen);
    pwb_u16(b, cksum(k->secmpi, k->secmpilen));
}

static EVP_PKEY *ed_priv(const uint8_t seed[32]) { return EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, 32); }

/* sign digest with key k: the signature MPIs into b; 0 ok */
static int sign_digest(const PwKey *k, int hashalg, const uint8_t *dig, size_t dl, PwBuf *b) {
    if (k->alg == PGP_EDDSA) {
        EVP_PKEY *p = ed_priv(k->sec);
        EVP_MD_CTX *c = EVP_MD_CTX_new();
        uint8_t sig[64];
        size_t sl = sizeof sig;
        int ok = p && c && EVP_DigestSignInit(c, NULL, NULL, NULL, p) == 1 && EVP_DigestSign(c, sig, &sl, dig, dl) == 1 && sl == 64;
        EVP_MD_CTX_free(c);
        EVP_PKEY_free(p);
        if (!ok) return -1;
        mpi(b, sig, 32);
        mpi(b, sig + 32, 32);
        return 0;
    }
    if (k->alg == PGP_RSA && k->rsa) {
        EVP_PKEY_CTX *c = EVP_PKEY_CTX_new(k->rsa, NULL);
        size_t sl = 0;
        int ok = c && EVP_PKEY_sign_init(c) == 1 && EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_PADDING) == 1 &&
                 EVP_PKEY_CTX_set_signature_md(c, md_of(hashalg)) == 1 && EVP_PKEY_sign(c, NULL, &sl, dig, dl) == 1;
        uint8_t *sig = ok ? malloc(sl) : NULL;
        ok = ok && sig && EVP_PKEY_sign(c, sig, &sl, dig, dl) == 1;
        if (ok) mpi(b, sig, sl);
        free(sig);
        EVP_PKEY_CTX_free(c);
        return ok ? 0 : -1;
    }
    return -1;
}

/* A v4 signature packet (body) by signer over pre (the data or key material), hashed subpackets hs. 0 ok. */
static int make_sig(const PwKey *signer, int type, const uint8_t *const *pre, const size_t *prel, int npre,
                    const PwBuf *hs, PwBuf *out) {
    const int hashalg = 8;
    PwBuf head = { 0 };
    pwb_u8(&head, 4); pwb_u8(&head, (uint8_t)type); pwb_u8(&head, (uint8_t)signer->pkt_alg); pwb_u8(&head, (uint8_t)hashalg);
    pwb_u16(&head, (unsigned)hs->n);
    pwb_add(&head, hs->p, hs->n);
    if (head.oom) { pwb_free(&head); return -1; }
    uint8_t trailer[6] = { 4, 0xFF, (uint8_t)(head.n >> 24), (uint8_t)(head.n >> 16), (uint8_t)(head.n >> 8), (uint8_t)head.n };
    uint8_t dig[64];
    unsigned dl = 0;
    EVP_MD_CTX *c = EVP_MD_CTX_new();
    EVP_DigestInit_ex(c, md_of(hashalg), NULL);
    for (int i = 0; i < npre; i++) EVP_DigestUpdate(c, pre[i], prel[i]);
    EVP_DigestUpdate(c, head.p, head.n);
    EVP_DigestUpdate(c, trailer, 6);
    EVP_DigestFinal_ex(c, dig, &dl);
    EVP_MD_CTX_free(c);
    pwb_add(out, head.p, head.n);
    pwb_free(&head);
    /* unhashed: the issuer's key ID */
    pwb_u16(out, 10);
    pwb_u8(out, 9); pwb_u8(out, 16);
    pwb_add(out, signer->fpr + 12, 8);
    pwb_add(out, dig, 2);
    return sign_digest(signer, hashalg, dig, dl, out) || out->oom ? -1 : 0;
}

static void sub_u32(PwBuf *b, int type, uint32_t v) { pwb_u8(b, 5); pwb_u8(b, (uint8_t)type); pwb_u32(b, v); }
static void sub_issuer(PwBuf *b, const PwKey *k) { pwb_u8(b, 22); pwb_u8(b, 33); pwb_u8(b, 4); pwb_add(b, k->fpr, 20); }

static void key_prefix(const PwKey *k, uint8_t hdr[3]) { hdr[0] = 0x99; hdr[1] = (uint8_t)(k->pubpktlen >> 8); hdr[2] = (uint8_t)k->pubpktlen; }

/* ---- making a key ---- */

static int keygen(int type, uint8_t priv[32], uint8_t pub[32]) {
    EVP_PKEY_CTX *c = EVP_PKEY_CTX_new_id(type, NULL);
    EVP_PKEY *k = NULL;
    size_t a = 32, b = 32;
    int ok = c && EVP_PKEY_keygen_init(c) == 1 && EVP_PKEY_keygen(c, &k) == 1 &&
             EVP_PKEY_get_raw_private_key(k, priv, &a) == 1 && EVP_PKEY_get_raw_public_key(k, pub, &b) == 1 && a == 32 && b == 32;
    EVP_PKEY_free(k);
    EVP_PKEY_CTX_free(c);
    return ok ? 0 : -1;
}

static int set_pubpkt(PwKey *k, const PwBuf *b) {
    k->pubpkt = malloc(b->n);
    if (!k->pubpkt) return -1;
    memcpy(k->pubpkt, b->p, b->n);
    k->pubpktlen = b->n;
    fpr_of(k->pubpkt, k->pubpktlen, k->fpr);
    return 0;
}

static int set_secmpi_25519(PwKey *k) {
    uint8_t v[32];
    if (k->alg == PGP_EDDSA) memcpy(v, k->sec, 32);
    else for (int i = 0; i < 32; i++) v[i] = k->sec[31 - i];       /* Curve25519 legacy: the scalar stored big-endian */
    PwBuf b = { 0 };
    mpi(&b, v, 32);
    OPENSSL_cleanse(v, sizeof v);
    if (b.oom) { pwb_free(&b); return -1; }
    k->secmpi = malloc(b.n);
    if (!k->secmpi) { pwb_free(&b); return -1; }
    memcpy(k->secmpi, b.p, b.n);
    k->secmpilen = b.n;
    pwb_free(&b);
    return 0;
}

/* the whole key again, bare (secret) and public, from its parts and the given uid / signatures */
static int assemble(PwSecret *k, const uint8_t *uid, size_t uidl, const PwBuf *uidsig, const PwBuf *subsig) {
    PwBuf sb = { 0 };
    secret_body(&sb, &k->primary);
    pkt(&k->bare, 5, sb.p, sb.n);
    pwb_free(&sb);
    pkt(&k->pub, 6, k->primary.pubpkt, k->primary.pubpktlen);
    pkt(&k->bare, 13, uid, uidl); pkt(&k->pub, 13, uid, uidl);
    pkt(&k->bare, 2, uidsig->p, uidsig->n); pkt(&k->pub, 2, uidsig->p, uidsig->n);
    secret_body(&sb, &k->sub[0]);
    pkt(&k->bare, 7, sb.p, sb.n);
    pwb_free(&sb);
    pkt(&k->pub, 14, k->sub[0].pubpkt, k->sub[0].pubpktlen);
    pkt(&k->bare, 2, subsig->p, subsig->n); pkt(&k->pub, 2, subsig->p, subsig->n);
    return k->bare.oom || k->pub.oom ? -1 : 0;
}

int pw_generate(const char *name, const char *email, int64_t now, int64_t expires_s, PwSecret *k) {
    memset(k, 0, sizeof *k);
    char uid[300];
    if (!email || !*email || strlen(email) >= sizeof k->email) return -1;
    if (name && *name) snprintf(uid, sizeof uid, "%s <%s>", name, email); else snprintf(uid, sizeof uid, "<%s>", email);
    snprintf(k->email, sizeof k->email, "%s", email);
    PwKey *p = &k->primary, *s = &k->sub[0];
    k->nsub = 1;
    p->alg = p->pkt_alg = PGP_EDDSA; p->created = now; p->has_secret = 1; p->flags = 0x03;
    s->alg = s->pkt_alg = PGP_ECDH; s->created = now; s->has_secret = 1; s->flags = 0x0C; s->kdf_hash = 8; s->kdf_cipher = 7;
    if (keygen(EVP_PKEY_ED25519, p->sec, p->pub) || keygen(EVP_PKEY_X25519, s->sec, s->pub)) goto fail;
    s->sec[0] &= 248; s->sec[31] &= 127; s->sec[31] |= 64;          /* clamped, as GnuPG keeps it (the same public key) */
    PwBuf b = { 0 };
    pub_body_25519(&b, PGP_EDDSA, now, p->pub, 0, 0);
    if (b.oom || set_pubpkt(p, &b)) { pwb_free(&b); goto fail; }
    pwb_free(&b);
    pub_body_25519(&b, PGP_ECDH, now, s->pub, s->kdf_hash, s->kdf_cipher);
    if (b.oom || set_pubpkt(s, &b)) { pwb_free(&b); goto fail; }
    pwb_free(&b);
    if (set_secmpi_25519(p) || set_secmpi_25519(s)) goto fail;
    k->expires = expires_s > 0 ? now + expires_s : 0;
    /* the user ID's certification (0x13) */
    size_t ul = strlen(uid);
    PwBuf hs = { 0 }, us = { 0 }, ss = { 0 };
    sub_u32(&hs, 2, (uint32_t)now);
    pwb_u8(&hs, 2); pwb_u8(&hs, 27); pwb_u8(&hs, 0x03);
    if (expires_s > 0) sub_u32(&hs, 9, (uint32_t)expires_s);
    pwb_u8(&hs, 4); pwb_u8(&hs, 11); pwb_u8(&hs, 9); pwb_u8(&hs, 8); pwb_u8(&hs, 7);       /* AES-256, 192, 128 */
    pwb_u8(&hs, 4); pwb_u8(&hs, 21); pwb_u8(&hs, 10); pwb_u8(&hs, 8); pwb_u8(&hs, 9);      /* SHA-512, 256, 384 */
    pwb_u8(&hs, 2); pwb_u8(&hs, 30); pwb_u8(&hs, 0x01);                                    /* features: MDC */
    pwb_u8(&hs, 2); pwb_u8(&hs, 25); pwb_u8(&hs, 1);                                       /* primary user ID */
    sub_issuer(&hs, p);
    uint8_t kh[3], uh[5] = { 0xB4, (uint8_t)(ul >> 24), (uint8_t)(ul >> 16), (uint8_t)(ul >> 8), (uint8_t)ul };
    key_prefix(p, kh);
    const uint8_t *pre[4] = { kh, p->pubpkt, uh, (const uint8_t *)uid };
    size_t prel[4] = { 3, p->pubpktlen, 5, ul };
    int bad = make_sig(p, 0x13, pre, prel, 4, &hs, &us);
    pwb_free(&hs);
    /* the subkey's binding (0x18) */
    sub_u32(&hs, 2, (uint32_t)now);
    pwb_u8(&hs, 2); pwb_u8(&hs, 27); pwb_u8(&hs, 0x0C);
    if (expires_s > 0) sub_u32(&hs, 9, (uint32_t)expires_s);
    sub_issuer(&hs, p);
    uint8_t sh[3];
    key_prefix(s, sh);
    const uint8_t *pre2[4] = { kh, p->pubpkt, sh, s->pubpkt };
    size_t pre2l[4] = { 3, p->pubpktlen, 3, s->pubpktlen };
    bad = bad || make_sig(p, 0x18, pre2, pre2l, 4, &hs, &ss);
    pwb_free(&hs);
    bad = bad || assemble(k, (const uint8_t *)uid, ul, &us, &ss);
    pwb_free(&us);
    pwb_free(&ss);
    if (bad) goto fail;
    return 0;
fail:
    pw_secret_free(k);
    return -1;
}

/* ---- reading packets (partial lengths, old and new formats) ---- */

typedef struct { int tag; const uint8_t *body; size_t len; uint8_t *own; const uint8_t *raw; size_t rawlen; } RPkt;

static void rp_free(RPkt *p) { if (p->own) { OPENSSL_cleanse(p->own, p->len); free(p->own); } p->own = NULL; }

/* 1 a packet, 0 end, -1 malformed; partial bodies are joined into p->own (at most max bytes) */
static int rd_pkt(const uint8_t *d, size_t len, size_t *pos, RPkt *p, size_t max) {
    memset(p, 0, sizeof *p);
    size_t i = *pos, start = *pos;
    if (i >= len) return 0;
    uint8_t h = d[i++];
    if (!(h & 0x80)) return -1;
    if (!(h & 0x40)) {
        p->tag = (h >> 2) & 0xf;
        int lt = h & 3;
        size_t l = 0;
        if (lt == 3) l = len - i;
        else {
            size_t nb = lt == 0 ? 1 : lt == 1 ? 2 : 4;
            if (i + nb > len) return -1;
            for (size_t k = 0; k < nb; k++) l = l << 8 | d[i + k];
            i += nb;
        }
        if (l > len - i) return -1;
        p->body = d + i; p->len = l;
        *pos = i + l;
        p->raw = d + start; p->rawlen = *pos - start;
        return 1;
    }
    p->tag = h & 0x3f;
    PwBuf acc = { 0 };
    int partial = 0;
    for (;;) {
        if (i >= len) { pwb_free(&acc); return -1; }
        uint8_t a = d[i++];
        size_t l;
        int more = 0;
        if (a < 192) l = a;
        else if (a < 224) { if (i >= len) { pwb_free(&acc); return -1; } l = ((size_t)(a - 192) << 8) + d[i++] + 192; }
        else if (a == 255) { if (i + 4 > len) { pwb_free(&acc); return -1; } l = (size_t)d[i] << 24 | (size_t)d[i + 1] << 16 | (size_t)d[i + 2] << 8 | d[i + 3]; i += 4; }
        else { l = (size_t)1 << (a & 0x1f); more = 1; }
        if (l > len - i) { pwb_free(&acc); return -1; }
        if (!partial && !more) { p->body = d + i; p->len = l; i += l; break; }
        partial = 1;
        if (acc.n + l > max) { pwb_free(&acc); return -1; }
        pwb_add(&acc, d + i, l);
        if (acc.oom) { pwb_free(&acc); return -1; }
        i += l;
        if (!more) break;
    }
    if (partial) { p->own = acc.p; p->body = acc.p ? acc.p : (const uint8_t *)""; p->len = acc.n; }
    *pos = i;
    p->raw = d + start; p->rawlen = i - start;
    return 1;
}

/* ---- reading a secret key ---- */

static void sig_info(const uint8_t *b, size_t len, int *type, int *flags, int64_t *kexp, int64_t *created) {
    *type = -1;
    if (len < 6 || b[0] != 4) return;
    *type = b[1];
    size_t hl = (size_t)b[4] << 8 | b[5];
    if (6 + hl > len) return;
    const uint8_t *p = b + 6, *end = b + 6 + hl;
    while (p < end) {
        size_t l;
        if (*p < 192) l = *p++;
        else if (*p < 255) { if (end - p < 2) return; l = ((size_t)(p[0] - 192) << 8) + p[1] + 192; p += 2; }
        else { if (end - p < 5) return; l = (size_t)p[1] << 24 | (size_t)p[2] << 16 | (size_t)p[3] << 8 | p[4]; p += 5; }
        if (!l || (size_t)(end - p) < l) return;
        int t = p[0] & 0x7f;
        const uint8_t *v = p + 1;
        size_t vl = l - 1;
        uint32_t u = vl >= 4 ? (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3] : 0;
        if (t == 27 && vl >= 1) *flags = v[0];
        else if (t == 9 && vl >= 4) *kexp = u;
        else if (t == 2 && vl >= 4) *created = u;
        p += l;
    }
}

/* the public part of a key packet; *rest = where the secret part starts. 0 ok, 1 unsupported algorithm, -1 malformed */
static int parse_pub(const uint8_t *b, size_t len, PwKey *k, const uint8_t **rest) {
    if (len < 6 || b[0] != 4) return b[0] == 4 ? -1 : 1;
    k->created = (int64_t)((uint32_t)b[1] << 24 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 8 | b[4]);
    k->pkt_alg = b[5];
    const uint8_t *p = b + 6, *end = b + len, *v;
    size_t vl;
    if (k->pkt_alg == 1 || k->pkt_alg == 2 || k->pkt_alg == 3) {
        const uint8_t *n, *e;
        size_t nl, el;
        if (rd_mpi(&p, end, &n, &nl) || rd_mpi(&p, end, &e, &el)) return -1;
        k->alg = PGP_RSA;
    } else if (k->pkt_alg == PGP_EDDSA || k->pkt_alg == PGP_ECDH) {
        const uint8_t *oid = k->pkt_alg == PGP_EDDSA ? OID_ED25519 : OID_CV25519;
        size_t ol = k->pkt_alg == PGP_EDDSA ? sizeof OID_ED25519 : sizeof OID_CV25519;
        if (end - p < 1 || p[0] != ol || end - p < 1 + (long)ol || memcmp(p + 1, oid, ol)) return 1;
        p += 1 + ol;
        if (rd_mpi(&p, end, &v, &vl) || vl != 33 || v[0] != 0x40) return -1;
        memcpy(k->pub, v + 1, 32);
        k->alg = k->pkt_alg;
        if (k->alg == PGP_ECDH) {
            if (end - p < 4 || p[0] != 3 || p[1] != 1) return -1;
            k->kdf_hash = p[2]; k->kdf_cipher = p[3];
            if (!md_of(k->kdf_hash) || !cipher_keylen(k->kdf_cipher)) return 1;
            p += 4;
        }
    } else return 1;
    k->pubpktlen = (size_t)(p - b);
    k->pubpkt = malloc(k->pubpktlen);
    if (!k->pubpkt) return -1;
    memcpy(k->pubpkt, b, k->pubpktlen);
    fpr_of(k->pubpkt, k->pubpktlen, k->fpr);
    *rest = p;
    return 0;
}

/* S2K: the key for cipher alg from pass */
static int s2k(int type, int hash, const uint8_t *salt, uint32_t count, const char *pass, size_t pl, int alg, uint8_t *key) {
    const EVP_MD *md = md_of(hash);
    int kl = cipher_keylen(alg), hl = md ? EVP_MD_get_size(md) : 0;
    if (!md || !kl || hl <= 0) return -1;
    size_t total = type == 3 ? count : 0;
    size_t unit = (type ? 8 : 0) + pl;
    if (total < unit) total = unit;
    for (int done = 0, pre = 0; done < kl; pre++) {
        EVP_MD_CTX *c = EVP_MD_CTX_new();
        EVP_DigestInit_ex(c, md, NULL);
        uint8_t z = 0;
        for (int i = 0; i < pre; i++) EVP_DigestUpdate(c, &z, 1);
        if (!unit) { /* empty */ }
        else for (size_t left = total; left;) {
            if (type && left) { size_t n = left < 8 ? left : 8; EVP_DigestUpdate(c, salt, n); left -= n; }
            if (left) { size_t n = left < pl ? left : pl; EVP_DigestUpdate(c, pass, n); left -= n; }
        }
        uint8_t d[64];
        unsigned dl = 0;
        EVP_DigestFinal_ex(c, d, &dl);
        EVP_MD_CTX_free(c);
        int n = kl - done < (int)dl ? kl - done : (int)dl;
        memcpy(key + done, d, (size_t)n);
        OPENSSL_cleanse(d, sizeof d);
        done += n;
    }
    return 0;
}

static uint32_t s2k_count(uint8_t c) { return (uint32_t)(16 + (c & 15)) << ((c >> 4) + 6); }

/* the secret MPIs of a key packet (after the public part): into k (secmpi, sec / rsa). 0 ok, 1 no secret (a stub),
 * -1 with err */
static int parse_secret(PwKey *k, const uint8_t *p, const uint8_t *end, const char *pass, size_t pl, char *err, size_t ecap) {
    if (end - p < 1) { snprintf(err, ecap, "malformed"); return -1; }
    int usage = *p++;
    uint8_t *plain = NULL;
    size_t plen = 0;
    if (usage == 0) {
        if (end - p < 2) { snprintf(err, ecap, "malformed"); return -1; }
        plen = (size_t)(end - p) - 2;
        if (cksum(p, plen) != ((unsigned)end[-2] << 8 | end[-1])) { snprintf(err, ecap, "malformed"); return -1; }
        plain = malloc(plen ? plen : 1);
        if (!plain) { snprintf(err, ecap, "malformed"); return -1; }
        memcpy(plain, p, plen);
    } else if (usage == 254 || usage == 255) {
        if (end - p < 2) { snprintf(err, ecap, "malformed"); return -1; }
        int alg = *p++, type = *p++;
        if (type == 101) return 1;                      /* GnuPG's stub: the secret is elsewhere */
        if (end - p < 1) { snprintf(err, ecap, "malformed"); return -1; }
        int hash = *p++;
        const uint8_t *salt = NULL;
        uint32_t count = 0;
        if (type == 1 || type == 3) { if (end - p < 8) { snprintf(err, ecap, "malformed"); return -1; } salt = p; p += 8; }
        if (type == 3) { if (end - p < 1) { snprintf(err, ecap, "malformed"); return -1; } count = s2k_count(*p++); }
        if ((type != 0 && type != 1 && type != 3) || !cfb_of(alg) || !md_of(hash)) { snprintf(err, ecap, "unsupported"); return -1; }
        if (end - p < 16) { snprintf(err, ecap, "malformed"); return -1; }
        const uint8_t *iv = p;
        p += 16;
        if (!pass || !pl) { snprintf(err, ecap, "need-pass"); return -1; }
        uint8_t key[32];
        if (s2k(type, hash, salt, count, pass, pl, alg, key)) { snprintf(err, ecap, "unsupported"); return -1; }
        size_t el = (size_t)(end - p);
        uint8_t *dec = malloc(el ? el : 1);
        if (!dec) { OPENSSL_cleanse(key, sizeof key); snprintf(err, ecap, "malformed"); return -1; }
        memcpy(dec, p, el);
        int r = cfb(alg, key, iv, dec, el, 0);
        OPENSSL_cleanse(key, sizeof key);
        int ok = 0;
        if (!r && usage == 254 && el >= 20) {
            uint8_t h[20];
            const uint8_t *parts[1] = { dec };
            size_t lens[1] = { el - 20 };
            sha1_of(parts, lens, 1, h);
            ok = !CRYPTO_memcmp(h, dec + el - 20, 20);
            plen = el - 20;
        } else if (!r && usage == 255 && el >= 2) {
            ok = cksum(dec, el - 2) == ((unsigned)dec[el - 2] << 8 | dec[el - 1]);
            plen = el - 2;
        }
        if (!ok) { OPENSSL_cleanse(dec, el); free(dec); snprintf(err, ecap, "bad-pass"); return -1; }
        plain = dec;
    } else { snprintf(err, ecap, "unsupported"); return -1; }
    k->secmpi = plain;
    k->secmpilen = plen;
    const uint8_t *q = plain, *qe = plain + plen, *v;
    size_t vl;
    if (k->alg == PGP_EDDSA || k->alg == PGP_ECDH) {
        uint8_t raw[32], pub[32];
        size_t pl2 = 32;
        if (rd_mpi(&q, qe, &v, &vl) || mpi32(v, vl, raw)) { snprintf(err, ecap, "malformed"); return -1; }
        if (k->alg == PGP_EDDSA) memcpy(k->sec, raw, 32); else for (int i = 0; i < 32; i++) k->sec[i] = raw[31 - i];
        OPENSSL_cleanse(raw, sizeof raw);
        EVP_PKEY *e = EVP_PKEY_new_raw_private_key(k->alg == PGP_EDDSA ? EVP_PKEY_ED25519 : EVP_PKEY_X25519, NULL, k->sec, 32);
        int ok = e && EVP_PKEY_get_raw_public_key(e, pub, &pl2) == 1 && pl2 == 32 && !memcmp(pub, k->pub, 32);
        EVP_PKEY_free(e);
        if (!ok) { snprintf(err, ecap, "malformed"); return -1; }
    } else {
        /* RSA: n, e from the public part; d, p, q, u here (OpenPGP's p < q, u = p⁻¹ mod q) */
        const uint8_t *pp = k->pubpkt + 6, *pe = k->pubpkt + k->pubpktlen, *n, *e, *d, *P, *Q, *u;
        size_t nl, el2, dl, Pl, Ql, ul;
        if (rd_mpi(&pp, pe, &n, &nl) || rd_mpi(&pp, pe, &e, &el2) || rd_mpi(&q, qe, &d, &dl) || rd_mpi(&q, qe, &P, &Pl) ||
            rd_mpi(&q, qe, &Q, &Ql) || rd_mpi(&q, qe, &u, &ul)) { snprintf(err, ecap, "malformed"); return -1; }
        BN_CTX *bc = BN_CTX_new();
        BIGNUM *bn = BN_bin2bn(n, (int)nl, NULL), *be = BN_bin2bn(e, (int)el2, NULL), *bd = BN_secure_new(),
               *bp = BN_secure_new(), *bq = BN_secure_new(), *bu = BN_secure_new(), *dp = BN_secure_new(), *dq = BN_secure_new(),
               *t = BN_secure_new();
        int ok = bc && bn && be && bd && bp && bq && bu && dp && dq && t && BN_bin2bn(d, (int)dl, bd) && BN_bin2bn(Q, (int)Ql, bp) &&
                 BN_bin2bn(P, (int)Pl, bq) && BN_bin2bn(u, (int)ul, bu) &&
                 BN_sub(t, bp, BN_value_one()) && BN_mod(dp, bd, t, bc) && BN_sub(t, bq, BN_value_one()) && BN_mod(dq, bd, t, bc);
        OSSL_PARAM_BLD *pb = ok ? OSSL_PARAM_BLD_new() : NULL;
        OSSL_PARAM *prm = NULL;
        if (pb && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_N, bn) && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_E, be) &&
            OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_D, bd) && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_FACTOR1, bp) &&
            OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_FACTOR2, bq) && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_EXPONENT1, dp) &&
            OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_EXPONENT2, dq) && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_COEFFICIENT1, bu))
            prm = OSSL_PARAM_BLD_to_param(pb);
        EVP_PKEY_CTX *fc = prm ? EVP_PKEY_CTX_new_from_name(NULL, "RSA", NULL) : NULL;
        EVP_PKEY *pk = NULL;
        if (fc && EVP_PKEY_fromdata_init(fc) == 1) EVP_PKEY_fromdata(fc, &pk, EVP_PKEY_KEYPAIR, prm);
        EVP_PKEY_CTX *cc = pk ? EVP_PKEY_CTX_new(pk, NULL) : NULL;
        if (!cc || EVP_PKEY_pairwise_check(cc) != 1) { EVP_PKEY_free(pk); pk = NULL; }
        EVP_PKEY_CTX_free(cc);
        EVP_PKEY_CTX_free(fc);
        OSSL_PARAM_free(prm);
        OSSL_PARAM_BLD_free(pb);
        BN_free(bn); BN_free(be); BN_clear_free(bd); BN_clear_free(bp); BN_clear_free(bq); BN_clear_free(bu);
        BN_clear_free(dp); BN_clear_free(dq); BN_clear_free(t);
        BN_CTX_free(bc);
        if (!pk) { snprintf(err, ecap, "malformed"); return -1; }
        k->rsa = pk;
    }
    k->has_secret = 1;
    return 0;
}

static int uid_email(const uint8_t *u, size_t n, char *out, size_t cap) {
    const uint8_t *lt = memchr(u, '<', n);
    const uint8_t *s = lt ? lt + 1 : u, *e = lt ? memchr(lt, '>', n - (size_t)(lt - u)) : u + n;
    if (!e || e <= s || (size_t)(e - s) >= cap || !memchr(s, '@', (size_t)(e - s))) return 0;
    for (size_t i = 0; i < (size_t)(e - s); i++) {
        char c = (char)s[i];
        if (c <= ' ' || c == '<' || c == '>' || c == '"' || (unsigned char)c >= 0x7f) return 0;
        out[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    out[e - s] = 0;
    return 1;
}

int pw_secret_read(const uint8_t *in, size_t n, const char *pass, size_t passlen, PwSecret *k, char *err, size_t ecap) {
    memset(k, 0, sizeof *k);
    uint8_t *bin = NULL;
    long bl;
    if (n >= 5 && !memcmp(in, "-----", 5)) {
        bl = pgp_dearmor((const char *)in, n, &bin);
        if (bl < 0) { snprintf(err, ecap, "malformed"); return -1; }
    } else {
        bin = malloc(n ? n : 1);
        if (!bin) { snprintf(err, ecap, "malformed"); return -1; }
        memcpy(bin, in, n);
        bl = (long)n;
    }
    size_t pos = 0;
    RPkt p;
    int r, seen_primary = 0, cur = -2;                  /* -2 none, -1 primary, i subkey */
    int64_t best_self = -1, best_bind = -1;
    int64_t pexp_rel = 0;
    snprintf(err, ecap, "malformed");
    int bad = 0;
    while (!bad && (r = rd_pkt(bin, (size_t)bl, &pos, &p, 1u << 20)) > 0) {
        if (p.tag == 5) {
            if (seen_primary) { rp_free(&p); break; }   /* the next key in the file */
            seen_primary = 1;
            const uint8_t *rest;
            int pr = parse_pub(p.body, p.len, &k->primary, &rest);
            if (pr) { snprintf(err, ecap, pr > 0 ? "unsupported" : "malformed"); bad = 1; rp_free(&p); break; }
            int sr = parse_secret(&k->primary, rest, p.body + p.len, pass, passlen, err, ecap);
            if (sr < 0) { bad = 1; rp_free(&p); break; }
            cur = -1;
            PwBuf sb = { 0 };
            if (sr == 0) { secret_body(&sb, &k->primary); pkt(&k->bare, 5, sb.p, sb.n); pwb_free(&sb); }
            else pkt(&k->bare, 5, p.body, p.len);
            pkt(&k->pub, 6, k->primary.pubpkt, k->primary.pubpktlen);
        } else if (p.tag == 7 && seen_primary) {
            PwKey sk = { 0 };
            const uint8_t *rest;
            int pr = parse_pub(p.body, p.len, &sk, &rest);
            if (pr || k->nsub >= 4) { key_clear(&sk); cur = -3; rp_free(&p); continue; }   /* a subkey we can't use: skipped */
            int sr = parse_secret(&sk, rest, p.body + p.len, pass, passlen, err, ecap);
            if (sr < 0) { key_clear(&sk); bad = 1; rp_free(&p); break; }
            PwBuf sb = { 0 };
            if (sr == 0) { secret_body(&sb, &sk); pkt(&k->bare, 7, sb.p, sb.n); pwb_free(&sb); }
            else pkt(&k->bare, 7, p.body, p.len);
            pkt(&k->pub, 14, sk.pubpkt, sk.pubpktlen);
            cur = k->nsub;
            k->sub[k->nsub++] = sk;
            best_bind = -1;
        } else if (p.tag == 13 && cur == -1) {
            if (!k->email[0]) uid_email(p.body, p.len, k->email, sizeof k->email);
            pkt(&k->bare, 13, p.body, p.len); pkt(&k->pub, 13, p.body, p.len);
        } else if (p.tag == 2 && cur >= -1) {
            int type, flags = -1;
            int64_t kexp = 0, created = 0;
            sig_info(p.body, p.len, &type, &flags, &kexp, &created);
            if (cur == -1 && ((type >= 0x10 && type <= 0x13) || type == 0x1f) && created >= best_self) {
                best_self = created;
                if (flags >= 0) k->primary.flags = flags;
                pexp_rel = kexp;
            } else if (cur >= 0 && type == 0x18 && created >= best_bind) {
                best_bind = created;
                if (flags >= 0) k->sub[cur].flags = flags;
            }
            pkt(&k->bare, 2, p.body, p.len); pkt(&k->pub, 2, p.body, p.len);
        }
        rp_free(&p);
    }
    OPENSSL_cleanse(bin, (size_t)bl);
    free(bin);
    if (!bad && (!seen_primary || k->bare.oom || k->pub.oom)) bad = 1;
    if (bad) { char e[32]; snprintf(e, sizeof e, "%s", err); pw_secret_free(k); snprintf(err, ecap, "%s", e); return -1; }
    k->expires = pexp_rel ? k->primary.created + pexp_rel : 0;
    if (!k->primary.flags) k->primary.flags = k->primary.alg == PGP_EDDSA || k->primary.pkt_alg != 2 ? 0x03 : 0x0C;
    for (int i = 0; i < k->nsub; i++)
        if (!k->sub[i].flags) k->sub[i].flags = k->sub[i].alg == PGP_ECDH || k->sub[i].pkt_alg == 2 ? 0x0C : 0x02;
    err[0] = 0;
    return 0;
}

static const PwKey *signing_key(const PwSecret *k) {
    if (k->primary.has_secret && (k->primary.flags & 0x02) && k->primary.alg != PGP_ECDH && k->primary.pkt_alg != 2) return &k->primary;
    for (int i = 0; i < k->nsub; i++)
        if (k->sub[i].has_secret && (k->sub[i].flags & 0x02) && (k->sub[i].alg == PGP_EDDSA || (k->sub[i].alg == PGP_RSA && k->sub[i].pkt_alg != 2)))
            return &k->sub[i];
    return NULL;
}

static const PwKey *enc_key(const PwSecret *k) {
    for (int i = 0; i < k->nsub; i++) if ((k->sub[i].flags & 0x0C) && (k->sub[i].alg == PGP_ECDH || k->sub[i].alg == PGP_RSA)) return &k->sub[i];
    if ((k->primary.flags & 0x0C) && k->primary.alg == PGP_RSA) return &k->primary;
    return NULL;
}

/* ---- protecting and revoking ---- */

int pw_secret_protect(const PwSecret *k, const char *pass, size_t passlen, PwBuf *out) {
    const PwKey *keys[5] = { &k->primary };
    int nk = 1;
    for (int i = 0; i < k->nsub; i++) keys[nk++] = &k->sub[i];
    /* rebuild from the bare form: every key packet protected, everything else as it is */
    size_t pos = 0;
    RPkt p;
    int ki = 0, r;
    while ((r = rd_pkt(k->bare.p, k->bare.n, &pos, &p, 1u << 20)) > 0) {
        if ((p.tag == 5 || p.tag == 7) && ki < nk && keys[ki]->has_secret) {
            const PwKey *key = keys[ki++];
            uint8_t salt[8], iv[16], ck[32];
            uint8_t count = 0xF0;                           /* 2^20 · 16 bytes hashed: about a quarter of a second */
            if (RAND_bytes(salt, 8) != 1 || RAND_bytes(iv, 16) != 1 || s2k(3, 8, salt, s2k_count(count), pass, passlen, 9, ck)) {
                rp_free(&p);
                return -1;
            }
            PwBuf sb = { 0 }, enc = { 0 };
            pwb_add(&sb, key->pubpkt, key->pubpktlen);
            pwb_u8(&sb, 254); pwb_u8(&sb, 9); pwb_u8(&sb, 3); pwb_u8(&sb, 8);
            pwb_add(&sb, salt, 8); pwb_u8(&sb, count);
            pwb_add(&sb, iv, 16);
            pwb_add(&enc, key->secmpi, key->secmpilen);
            uint8_t h[20];
            const uint8_t *parts[1] = { key->secmpi };
            size_t lens[1] = { key->secmpilen };
            sha1_of(parts, lens, 1, h);
            pwb_add(&enc, h, 20);
            int bad = enc.oom || cfb(9, ck, iv, enc.p, enc.n, 1);
            OPENSSL_cleanse(ck, sizeof ck);
            pwb_add(&sb, enc.p, enc.n);
            pwb_free(&enc);
            if (!bad) pkt(out, p.tag, sb.p, sb.n);
            pwb_free(&sb);
            if (bad) { rp_free(&p); return -1; }
        } else {
            if (p.tag == 5 || p.tag == 7) ki++;
            pkt(out, p.tag, p.body, p.len);
        }
        rp_free(&p);
    }
    return r < 0 || out->oom ? -1 : 0;
}

int pw_revoke(const PwSecret *k, int64_t now, PwBuf *out) {
    const PwKey *p = &k->primary;
    if (!p->has_secret || (p->alg != PGP_EDDSA && p->alg != PGP_RSA)) return -1;
    PwBuf hs = { 0 }, sig = { 0 };
    sub_u32(&hs, 2, (uint32_t)now);
    pwb_u8(&hs, 2); pwb_u8(&hs, 29); pwb_u8(&hs, 0);               /* reason: no reason specified */
    sub_issuer(&hs, p);
    uint8_t kh[3];
    key_prefix(p, kh);
    const uint8_t *pre[2] = { kh, p->pubpkt };
    size_t prel[2] = { 3, p->pubpktlen };
    int bad = make_sig(p, 0x20, pre, prel, 2, &hs, &sig);
    pwb_free(&hs);
    if (!bad) {
        /* the public key with the revocation right after the primary key packet */
        size_t pos = 0;
        RPkt q;
        int r, first = 1;
        while ((r = rd_pkt(k->pub.p, k->pub.n, &pos, &q, 1u << 20)) > 0) {
            pkt(out, q.tag, q.body, q.len);
            if (first && q.tag == 6) { pkt(out, 2, sig.p, sig.n); first = 0; }
            rp_free(&q);
        }
        bad = r < 0 || out->oom;
    }
    pwb_free(&sig);
    return bad ? -1 : 0;
}

/* ---- signing ---- */

int pw_sign_detached(const PwSecret *k, const uint8_t *data, size_t n, int64_t now, PwBuf *out) {
    const PwKey *s = signing_key(k);
    if (!s) return -1;
    PwBuf hs = { 0 }, sig = { 0 };
    sub_u32(&hs, 2, (uint32_t)now);
    sub_issuer(&hs, s);
    const uint8_t *pre[1] = { data };
    size_t prel[1] = { n };
    int bad = make_sig(s, 0x00, pre, prel, 1, &hs, &sig);
    pwb_free(&hs);
    if (!bad) pkt(out, 2, sig.p, sig.n);
    pwb_free(&sig);
    return bad || out->oom ? -1 : 0;
}

/* ---- encryption ---- */

/* the KEK of ECDH on Curve25519 (RFC 6637 §7, §8): hash(00000001 ‖ Z ‖ param)[0..keylen) */
static int ecdh_kek(const uint8_t z[32], int kh, int kc, const uint8_t fpr[20], uint8_t *kek) {
    uint8_t param[64];
    size_t n = 0;
    param[n++] = sizeof OID_CV25519;
    memcpy(param + n, OID_CV25519, sizeof OID_CV25519); n += sizeof OID_CV25519;
    param[n++] = PGP_ECDH;
    param[n++] = 3; param[n++] = 1; param[n++] = (uint8_t)kh; param[n++] = (uint8_t)kc;
    memcpy(param + n, "Anonymous Sender    ", 20); n += 20;
    memcpy(param + n, fpr, 20); n += 20;
    const EVP_MD *md = md_of(kh);
    int kl = cipher_keylen(kc);
    if (!md || !kl || EVP_MD_get_size(md) < kl) return -1;
    uint8_t ctr[4] = { 0, 0, 0, 1 }, d[64];
    unsigned dl = 0;
    EVP_MD_CTX *c = EVP_MD_CTX_new();
    EVP_DigestInit_ex(c, md, NULL);
    EVP_DigestUpdate(c, ctr, 4);
    EVP_DigestUpdate(c, z, 32);
    EVP_DigestUpdate(c, param, n);
    EVP_DigestFinal_ex(c, d, &dl);
    EVP_MD_CTX_free(c);
    memcpy(kek, d, (size_t)kl);
    OPENSSL_cleanse(d, sizeof d);
    return kl;
}

static int x25519(const uint8_t priv[32], const uint8_t pub[32], uint8_t z[32]) {
    EVP_PKEY *a = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, priv, 32), *b = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, pub, 32);
    EVP_PKEY_CTX *c = a ? EVP_PKEY_CTX_new(a, NULL) : NULL;
    size_t zl = 32;
    int ok = c && b && EVP_PKEY_derive_init(c) == 1 && EVP_PKEY_derive_set_peer(c, b) == 1 && EVP_PKEY_derive(c, z, &zl) == 1 && zl == 32;
    EVP_PKEY_CTX_free(c);
    EVP_PKEY_free(a);
    EVP_PKEY_free(b);
    return ok ? 0 : -1;
}

static int aeswrap(int kl, const uint8_t *kek, const uint8_t *in, int inl, uint8_t *out, int enc) {
    const EVP_CIPHER *c = kl == 16 ? EVP_aes_128_wrap() : kl == 24 ? EVP_aes_192_wrap() : EVP_aes_256_wrap();
    EVP_CIPHER_CTX *x = EVP_CIPHER_CTX_new();
    int ol = 0, fl = 0;
    EVP_CIPHER_CTX_set_flags(x, EVP_CIPHER_CTX_FLAG_WRAP_ALLOW);
    int ok = EVP_CipherInit_ex(x, c, NULL, kek, NULL, enc) == 1 && EVP_CipherUpdate(x, out, &ol, in, inl) == 1 && EVP_CipherFinal_ex(x, out + ol, &fl) == 1;
    EVP_CIPHER_CTX_free(x);
    return ok ? ol + fl : -1;
}

/* the session key block: algorithm, key, checksum */
static size_t sk_block(const uint8_t key[32], uint8_t *m) {
    m[0] = 9;
    memcpy(m + 1, key, 32);
    uint16_t s = cksum(key, 32);
    m[33] = (uint8_t)(s >> 8);
    m[34] = (uint8_t)s;
    return 35;
}

static int pkesk_ecdh(PwBuf *out, const uint8_t fpr[20], const uint8_t pub[32], int kh, int kc, const uint8_t key[32], int hidden) {
    uint8_t eph[32], ephpub[32], z[32], kek[32], m[40], w[48];
    if (keygen(EVP_PKEY_X25519, eph, ephpub) || x25519(eph, pub, z)) return -1;
    int kl = ecdh_kek(z, kh, kc, fpr, kek);
    size_t ml = sk_block(key, m);
    uint8_t pad = (uint8_t)(8 - ml % 8);
    for (int i = 0; i < pad; i++) m[ml++] = pad;
    int wl = kl > 0 ? aeswrap(kl, kek, m, (int)ml, w, 1) : -1;
    OPENSSL_cleanse(eph, 32); OPENSSL_cleanse(z, 32); OPENSSL_cleanse(kek, 32); OPENSSL_cleanse(m, sizeof m);
    if (wl <= 0) return -1;
    static const uint8_t wildcard[8] = { 0 };
    PwBuf b = { 0 };
    pwb_u8(&b, 3);
    pwb_add(&b, hidden ? wildcard : fpr + 12, 8);
    pwb_u8(&b, PGP_ECDH);
    uint8_t v[33];
    v[0] = 0x40;
    memcpy(v + 1, ephpub, 32);
    mpi(&b, v, 33);
    pwb_u8(&b, (uint8_t)wl);
    pwb_add(&b, w, (size_t)wl);
    pkt(out, 1, b.p, b.n);
    int bad = b.oom;
    pwb_free(&b);
    return bad ? -1 : 0;
}

static int pkesk_rsa(PwBuf *out, const uint8_t fpr[20], EVP_PKEY *pk, const uint8_t key[32], int hidden) {
    uint8_t m[40];
    size_t ml = sk_block(key, m), cl = 0;
    EVP_PKEY_CTX *c = EVP_PKEY_CTX_new(pk, NULL);
    int ok = c && EVP_PKEY_encrypt_init(c) == 1 && EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_PADDING) == 1 && EVP_PKEY_encrypt(c, NULL, &cl, m, ml) == 1;
    uint8_t *ct = ok ? malloc(cl) : NULL;
    ok = ok && ct && EVP_PKEY_encrypt(c, ct, &cl, m, ml) == 1;
    EVP_PKEY_CTX_free(c);
    OPENSSL_cleanse(m, sizeof m);
    if (!ok) { free(ct); return -1; }
    static const uint8_t wildcard[8] = { 0 };
    PwBuf b = { 0 };
    pwb_u8(&b, 3);
    pwb_add(&b, hidden ? wildcard : fpr + 12, 8);
    pwb_u8(&b, 1);
    mpi(&b, ct, cl);
    free(ct);
    pkt(out, 1, b.p, b.n);
    int bad = b.oom;
    pwb_free(&b);
    return bad ? -1 : 0;
}

static EVP_PKEY *rsa_pub(const uint8_t *n, size_t nl, const uint8_t *e, size_t el) {
    BIGNUM *bn = BN_bin2bn(n, (int)nl, NULL), *be = BN_bin2bn(e, (int)el, NULL);
    OSSL_PARAM_BLD *pb = OSSL_PARAM_BLD_new();
    OSSL_PARAM *prm = NULL;
    EVP_PKEY *pk = NULL;
    if (bn && be && pb && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_N, bn) && OSSL_PARAM_BLD_push_BN(pb, OSSL_PKEY_PARAM_RSA_E, be))
        prm = OSSL_PARAM_BLD_to_param(pb);
    EVP_PKEY_CTX *fc = prm ? EVP_PKEY_CTX_new_from_name(NULL, "RSA", NULL) : NULL;
    if (fc && EVP_PKEY_fromdata_init(fc) == 1) EVP_PKEY_fromdata(fc, &pk, EVP_PKEY_PUBLIC_KEY, prm);
    EVP_PKEY_CTX_free(fc);
    OSSL_PARAM_free(prm);
    OSSL_PARAM_BLD_free(pb);
    BN_free(bn);
    BN_free(be);
    return pk;
}

int pw_encrypt(const PgpKey *const *rcpt, const int *hidden, int nr, const PwSecret *self, const uint8_t *data, size_t n, int64_t now,
               PwBuf *out, char *err, size_t ecap) {
    (void)now;
    uint8_t key[32];
    if (RAND_bytes(key, 32) != 1) { snprintf(err, ecap, "random"); return -1; }
    int bad = 0;
    for (int i = 0; i < nr && !bad; i++) {
        const PgpKey *k = rcpt[i];
        int hid = hidden && hidden[i];
        if (k->alg == PGP_ECDH) bad = pkesk_ecdh(out, k->fpr, k->cv, k->kdf_hash, k->kdf_cipher, key, hid);
        else if (k->alg == PGP_RSA) {
            EVP_PKEY *pk = rsa_pub(k->n, k->nlen, k->e, k->elen);
            bad = !pk || pkesk_rsa(out, k->fpr, pk, key, hid);
            EVP_PKEY_free(pk);
        } else bad = 1;
    }
    const PwKey *me = self ? enc_key(self) : NULL;
    if (!bad && me) {
        if (me->alg == PGP_ECDH) bad = pkesk_ecdh(out, me->fpr, me->pub, me->kdf_hash, me->kdf_cipher, key, 0);
        else if (me->rsa) bad = pkesk_rsa(out, me->fpr, me->rsa, key, 0);
    }
    if (bad) { OPENSSL_cleanse(key, 32); snprintf(err, ecap, "recipient-key"); return -1; }
    /* SEIPD v1: CFB(prefix ‖ literal ‖ MDC) */
    PwBuf lit = { 0 }, plain = { 0 };
    pkt_head(&lit, 11, n + 6);
    pwb_u8(&lit, 'b'); pwb_u8(&lit, 0); pwb_u32(&lit, 0);
    uint8_t prefix[18];
    if (RAND_bytes(prefix, 16) != 1) { OPENSSL_cleanse(key, 32); pwb_free(&lit); snprintf(err, ecap, "random"); return -1; }
    prefix[16] = prefix[14];
    prefix[17] = prefix[15];
    pwb_u8(&plain, 1);                                   /* SEIPD version, not encrypted */
    pwb_add(&plain, prefix, 18);
    pwb_add(&plain, lit.p, lit.n);
    pwb_add(&plain, data, n);
    pwb_free(&lit);
    pwb_u8(&plain, 0xD3); pwb_u8(&plain, 0x14);
    if (plain.oom) { OPENSSL_cleanse(key, 32); pwb_free(&plain); snprintf(err, ecap, "too-large"); return -1; }
    uint8_t h[20];
    const uint8_t *parts[1] = { plain.p + 1 };
    size_t lens[1] = { plain.n - 1 };
    sha1_of(parts, lens, 1, h);
    pwb_add(&plain, h, 20);
    bad = plain.oom || cfb(9, key, NULL, plain.p + 1, plain.n - 1, 1);
    OPENSSL_cleanse(key, 32);
    if (!bad) pkt(out, 18, plain.p, plain.n);
    pwb_free(&plain);
    if (bad || out->oom) { snprintf(err, ecap, "too-large"); return -1; }
    return 0;
}

/* ---- decryption ---- */

/* the session key from one PKESK body with key k; 0 ok (alg, key, kl) */
static int open_pkesk(const PwKey *k, const uint8_t *b, size_t len, int *alg, uint8_t key[32], int *kl) {
    if (len < 10 || b[0] != 3) return -1;
    const uint8_t *p = b + 10, *end = b + len, *v;
    size_t vl;
    uint8_t m[1024];                    /* RSA wants room for a whole modulus (up to 8192 bits) */
    size_t ml = 0;
    if (b[9] == PGP_ECDH && k->alg == PGP_ECDH) {
        if (rd_mpi(&p, end, &v, &vl) || vl != 33 || v[0] != 0x40 || end - p < 1) return -1;
        size_t wl = *p++;
        if (wl < 24 || wl > 48 || (size_t)(end - p) < wl || wl % 8) return -1;
        uint8_t z[32], kek[32];
        if (x25519(k->sec, v + 1, z)) return -1;
        int kkl = ecdh_kek(z, k->kdf_hash, k->kdf_cipher, k->fpr, kek);
        OPENSSL_cleanse(z, 32);
        int r = kkl > 0 ? aeswrap(kkl, kek, p, (int)wl, m, 0) : -1;
        OPENSSL_cleanse(kek, 32);
        if (r <= 0) return -1;
        ml = (size_t)r;
        uint8_t pad = m[ml - 1];
        if (!pad || pad > 8 || pad > ml) { OPENSSL_cleanse(m, sizeof m); return -1; }
        for (size_t i = ml - pad; i < ml; i++) if (m[i] != pad) { OPENSSL_cleanse(m, sizeof m); return -1; }
        ml -= pad;
    } else if ((b[9] == 1 || b[9] == 2) && k->alg == PGP_RSA && k->rsa) {
        if (rd_mpi(&p, end, &v, &vl) || EVP_PKEY_get_size(k->rsa) > (int)sizeof m) return -1;
        EVP_PKEY_CTX *c = EVP_PKEY_CTX_new(k->rsa, NULL);
        size_t ol = sizeof m;
        int ok = c && EVP_PKEY_decrypt_init(c) == 1 && EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_PADDING) == 1 && EVP_PKEY_decrypt(c, m, &ol, v, vl) == 1;
        EVP_PKEY_CTX_free(c);
        if (!ok) return -1;
        ml = ol;
    } else return -1;
    int a = m[0], l = cipher_keylen(a);
    int ok = l && ml == (size_t)l + 3 && cksum(m + 1, (size_t)l) == ((unsigned)m[1 + l] << 8 | m[2 + l]);
    if (ok) { *alg = a; *kl = l; memcpy(key, m + 1, (size_t)l); }
    OPENSSL_cleanse(m, sizeof m);
    return ok ? 0 : -1;
}

/* inside the decrypted data: literal data (possibly compressed, possibly with an inline signature) */
static int inner(const uint8_t *d, size_t len, int depth, const PgpKeyring *kr, int64_t now, size_t max, uint8_t **out, size_t *olen,
                 int *sigst, char who[41], char *err, size_t ecap) {
    size_t pos = 0;
    RPkt p;
    int r;
    const uint8_t *lit = NULL;
    size_t litl = 0;
    PwBuf litbuf = { 0 }, sig = { 0 };
    while ((r = rd_pkt(d, len, &pos, &p, max)) > 0) {
        if (p.tag == 8) {
            if (depth > 1 || p.len < 1) { rp_free(&p); snprintf(err, ecap, "malformed"); goto fail; }
            int alg = p.body[0], ol = 0;
            char *dec = NULL;
            if (alg == 0) {
                int rr = inner(p.body + 1, p.len - 1, depth + 1, kr, now, max, out, olen, sigst, who, err, ecap);
                rp_free(&p);
                pwb_free(&litbuf); pwb_free(&sig);
                return rr;
            }
            if ((alg == 1 || alg == 2) && p.len - 1 < (1u << 30))
                dec = stbi_zlib_decode_malloc_guesssize_headerflag((const char *)p.body + 1, (int)(p.len - 1), 1 << 16, &ol, alg == 2);
            rp_free(&p);
            if (!dec) { snprintf(err, ecap, alg == 1 || alg == 2 ? "malformed" : "unsupported"); goto fail; }
            if ((size_t)ol > max) { free(dec); snprintf(err, ecap, "too-large"); goto fail; }
            int rr = inner((const uint8_t *)dec, (size_t)ol, depth + 1, kr, now, max, out, olen, sigst, who, err, ecap);
            OPENSSL_cleanse(dec, (size_t)ol);
            free(dec);
            pwb_free(&litbuf); pwb_free(&sig);
            return rr;
        } else if (p.tag == 11 && !lit && !litbuf.n) {
            if (p.len < 2 || (size_t)p.body[1] + 6 > p.len) { rp_free(&p); snprintf(err, ecap, "malformed"); goto fail; }
            size_t off = 2 + (size_t)p.body[1] + 4;
            if (p.len - off > max) { rp_free(&p); snprintf(err, ecap, "too-large"); goto fail; }
            pwb_add(&litbuf, p.body + off, p.len - off);
            if (litbuf.oom) { rp_free(&p); snprintf(err, ecap, "too-large"); goto fail; }
            lit = litbuf.p ? litbuf.p : (const uint8_t *)"";
            litl = litbuf.n;
        } else if (p.tag == 2 && lit && !sig.n) {
            pkt(&sig, 2, p.body, p.len);
        }
        rp_free(&p);
    }
    if (r < 0 || !lit) { snprintf(err, ecap, "malformed"); goto fail; }
    *sigst = 0;
    who[0] = 0;
    if (sig.n) {
        char e2[160];
        int v = pgp_verify_detached_who(kr, (const char *)lit, litl, (const char *)sig.p, sig.n, now, e2, sizeof e2, who);
        *sigst = v > 0 ? 1 : v == 0 ? 2 : 3;
    }
    pwb_free(&sig);
    *out = malloc(litl ? litl : 1);
    if (!*out) { pwb_free(&litbuf); snprintf(err, ecap, "too-large"); return -1; }
    memcpy(*out, lit, litl);
    *olen = litl;
    pwb_free(&litbuf);
    return 0;
fail:
    pwb_free(&litbuf);
    pwb_free(&sig);
    return -1;
}

int pw_decrypt(const PwSecret *k, const uint8_t *in, size_t n, const PgpKeyring *kr, int64_t now, size_t max,
               uint8_t **out, size_t *olen, int *sigst, char who[41], char *err, size_t ecap) {
    *out = NULL;
    *olen = 0;
    *sigst = 0;
    who[0] = 0;
    uint8_t *bin = NULL;
    long bl;
    if (n >= 5 && !memcmp(in, "-----", 5)) {
        bl = pgp_dearmor((const char *)in, n, &bin);
        if (bl < 0) { snprintf(err, ecap, "malformed"); return -1; }
    } else {
        bin = malloc(n ? n : 1);
        if (!bin) { snprintf(err, ecap, "too-large"); return -1; }
        memcpy(bin, in, n);
        bl = (long)n;
    }
    const PwKey *keys[5] = { &k->primary };
    int nk = 1;
    for (int i = 0; i < k->nsub; i++) keys[nk++] = &k->sub[i];
    size_t pos = 0;
    RPkt p;
    int r, have = 0, alg = 0, kl = 0, rc = -1;
    uint8_t key[32];
    snprintf(err, ecap, "malformed");
    while ((r = rd_pkt(bin, (size_t)bl, &pos, &p, (size_t)bl)) > 0) {
        if (p.tag == 1 && !have && p.len >= 10) {
            for (int i = 0; i < nk && !have; i++) {
                const PwKey *c = keys[i];
                if (!c->has_secret) continue;
                static const uint8_t any[8] = { 0 };
                if (memcmp(p.body + 1, c->fpr + 12, 8) && memcmp(p.body + 1, any, 8)) continue;
                if (!open_pkesk(c, p.body, p.len, &alg, key, &kl)) have = 1;
            }
        } else if (p.tag == 9) { snprintf(err, ecap, "no-mdc"); rp_free(&p); break; }
        else if (p.tag == 20) { snprintf(err, ecap, "unsupported"); rp_free(&p); break; }
        else if (p.tag == 18) {
            if (!have) { snprintf(err, ecap, "not-for-me"); rp_free(&p); break; }
            if (p.len < 1 + 18 + 22 || p.body[0] != 1) { snprintf(err, ecap, p.len && p.body[0] != 1 ? "unsupported" : "malformed"); rp_free(&p); break; }
            size_t dl = p.len - 1;
            uint8_t *dec = malloc(dl);
            if (!dec) { snprintf(err, ecap, "too-large"); rp_free(&p); break; }
            memcpy(dec, p.body + 1, dl);
            rp_free(&p);
            int bad = cfb(alg, key, NULL, dec, dl, 0);
            if (!bad && (dec[14] != dec[16] || dec[15] != dec[17])) { snprintf(err, ecap, "bad-mdc"); bad = 1; }
            if (!bad) {
                uint8_t h[20];
                const uint8_t *parts[1] = { dec };
                size_t lens[1] = { dl - 20 };
                sha1_of(parts, lens, 1, h);
                if (dec[dl - 22] != 0xD3 || dec[dl - 21] != 0x14 || CRYPTO_memcmp(h, dec + dl - 20, 20)) { snprintf(err, ecap, "bad-mdc"); bad = 1; }
            }
            if (!bad) rc = inner(dec + 18, dl - 18 - 22, 0, kr, now, max, out, olen, sigst, who, err, ecap);
            OPENSSL_cleanse(dec, dl);
            free(dec);
            break;
        }
        rp_free(&p);
    }
    if (r < 0) snprintf(err, ecap, "malformed");
    else if (r == 0 && rc && !strcmp(err, "malformed") && !have) snprintf(err, ecap, "not-for-me");
    OPENSSL_cleanse(key, sizeof key);
    free(bin);
    if (rc) return -1;
    err[0] = 0;
    return 0;
}

/* ---- armor ---- */

static uint32_t crc24(uint32_t c, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        c ^= (uint32_t)p[i] << 16;
        for (int j = 0; j < 8; j++) { c <<= 1; if (c & 0x1000000) c ^= 0x1864CFB; }
    }
    return c & 0xFFFFFF;
}

int pw_armor(const char *type, const uint8_t *const *parts, const size_t *lens, int nparts, PwBuf *out) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[96];
    int ll = snprintf(line, sizeof line, "-----BEGIN PGP %s-----\r\n\r\n", type);
    pwb_add(out, line, (size_t)ll);
    uint32_t crc = 0xB704CE;
    uint8_t q[3];
    int qn = 0, col = 0;
    char o[4];
    for (int i = 0; i < nparts; i++) {
        crc = crc24(crc, parts[i], lens[i]);
        for (size_t j = 0; j < lens[i]; j++) {
            q[qn++] = parts[i][j];
            if (qn < 3) continue;
            o[0] = b64[q[0] >> 2]; o[1] = b64[(q[0] & 3) << 4 | q[1] >> 4]; o[2] = b64[(q[1] & 15) << 2 | q[2] >> 6]; o[3] = b64[q[2] & 63];
            pwb_add(out, o, 4);
            qn = 0;
            if ((col += 4) == 64) { pwb_add(out, "\r\n", 2); col = 0; }
        }
    }
    if (qn) {
        if (qn == 1) q[1] = 0;
        o[0] = b64[q[0] >> 2]; o[1] = b64[(q[0] & 3) << 4 | q[1] >> 4];
        o[2] = qn == 2 ? b64[(q[1] & 15) << 2] : '='; o[3] = '=';
        pwb_add(out, o, 4);
        col += 4;
    }
    if (col) pwb_add(out, "\r\n", 2);
    uint8_t c[3] = { (uint8_t)(crc >> 16), (uint8_t)(crc >> 8), (uint8_t)crc };
    o[0] = '='; pwb_add(out, o, 1);
    o[0] = b64[c[0] >> 2]; o[1] = b64[(c[0] & 3) << 4 | c[1] >> 4]; o[2] = b64[(c[1] & 15) << 2 | c[2] >> 6]; o[3] = b64[c[2] & 63];
    pwb_add(out, o, 4);
    ll = snprintf(line, sizeof line, "\r\n-----END PGP %s-----\r\n", type);
    pwb_add(out, line, (size_t)ll);
    return out->oom ? -1 : 0;
}
