/* age.c — see age.h. */
#include "age.h"
#include "../pkg/crypto.h"
#include "monocypher.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/types.h>

#define TAG 16u
#define LINE 64                         /* the longest line of a recipient's body */
static const char V1[] = "age-encryption.org/v1\n", X25519_INFO[] = "age-encryption.org/v1/X25519";
static const uint8_t zeros[32];

static int sys_random(void *p, size_t n) {
    for (size_t o = 0; o < n;) {
        ssize_t k = getrandom((uint8_t *)p + o, n - o, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -1;
        o += (size_t)k;
    }
    return 0;
}
int (*age_random)(void *p, size_t n) = sys_random;

/* ---- HMAC-SHA256 (RFC 2104) and HKDF (RFC 5869), of one block ---- */
typedef struct { Sha256 in, out; } Hmac;
static void hmac_init(Hmac *h, const uint8_t *key, size_t n) {
    uint8_t k[64] = { 0 }, p[64];
    if (n > 64) sha256(key, n, k); else if (n) memcpy(k, key, n);
    for (int i = 0; i < 64; i++) p[i] = k[i] ^ 0x36;
    sha256_init(&h->in); sha256_update(&h->in, p, 64);
    for (int i = 0; i < 64; i++) p[i] = k[i] ^ 0x5c;
    sha256_init(&h->out); sha256_update(&h->out, p, 64);
    crypto_wipe(k, sizeof k); crypto_wipe(p, sizeof p);
}
static void hmac_final(Hmac *h, uint8_t mac[32]) {
    uint8_t d[32];
    sha256_final(&h->in, d);
    sha256_update(&h->out, d, 32);
    sha256_final(&h->out, mac);
    crypto_wipe(d, sizeof d); crypto_wipe(h, sizeof *h);
}
static void hkdf(const uint8_t *salt, size_t ns, const uint8_t *key, size_t nk, const char *info, uint8_t out[32]) {
    Hmac h;
    uint8_t prk[32], one = 1;
    hmac_init(&h, salt, ns); sha256_update(&h.in, key, nk); hmac_final(&h, prk);
    hmac_init(&h, prk, 32); sha256_update(&h.in, info, strlen(info)); sha256_update(&h.in, &one, 1); hmac_final(&h, out);
    crypto_wipe(prk, sizeof prk);
}

/* ---- ChaCha20-Poly1305 of RFC 8439, without associated data ---- */
static void lock(uint8_t *out, uint8_t tag[TAG], const uint8_t key[32], const uint8_t nonce[12], const uint8_t *in, size_t n) {
    crypto_aead_ctx c;
    crypto_aead_init_ietf(&c, key, nonce);
    crypto_aead_write(&c, out, tag, NULL, 0, in, n);
    crypto_wipe(&c, sizeof c);
}
static int unlock(uint8_t *out, const uint8_t tag[TAG], const uint8_t key[32], const uint8_t nonce[12], const uint8_t *in, size_t n) {
    crypto_aead_ctx c;
    crypto_aead_init_ietf(&c, key, nonce);
    int r = crypto_aead_read(&c, out, tag, NULL, 0, in, n);
    crypto_wipe(&c, sizeof c);
    return r;
}

/* ---- base64 without its final "=", and only as it is written ---- */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static size_t b64(const uint8_t *p, size_t n, char *o) {
    size_t w = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; i++) for (acc = acc << 8 | p[i], bits += 8; bits >= 6;) { bits -= 6; o[w++] = B64[acc >> bits & 63]; }
    if (bits) o[w++] = B64[acc << (6 - bits) & 63];
    return w;
}
/* n letters into exactly want bytes */
static int un64(const char *s, size_t n, uint8_t *out, size_t want) {
    uint32_t acc = 0;
    int bits = 0;
    size_t w = 0;
    if (n != (want * 8 + 5) / 6) return -1;
    for (size_t i = 0; i < n; i++) {
        const char *p = s[i] ? strchr(B64, s[i]) : NULL;
        if (!p) return -1;
        acc = acc << 6 | (uint32_t)(p - B64);
        bits += 6;
        if (bits >= 8) { bits -= 8; out[w++] = (uint8_t)(acc >> bits); }
    }
    return acc & ((1u << bits) - 1) ? -1 : 0;       /* bits that say nothing have to be zero: there is one way to write it */
}

/* ---- keys ---- */
void age_public(const uint8_t key[32], uint8_t pub[32]) { crypto_x25519_public_key(pub, key); }

void age_key_text(const uint8_t key[32], char out[AGE_KEY_TEXT]) {
    static const char set[] = "QPZRY9X8GF2TVDW0S3JN54KHCE6MUA7L", hrp[] = "age-secret-key-";
    static const uint32_t gen[5] = { 0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3 };
    uint8_t v[32 + 52 + 6];
    size_t n = 0, h = sizeof hrp - 1;
    for (size_t i = 0; i < h; i++) v[n++] = (uint8_t)(hrp[i] >> 5);
    v[n++] = 0;
    for (size_t i = 0; i < h; i++) v[n++] = hrp[i] & 31;
    const size_t data = n;
    uint32_t acc = 0;
    int bits = 0;
    for (int i = 0; i < 32; i++) for (acc = acc << 8 | key[i], bits += 8; bits >= 5;) { bits -= 5; v[n++] = acc >> bits & 31; }
    v[n++] = (uint8_t)(acc << (5 - bits) & 31);
    memset(v + n, 0, 6);
    uint32_t c = 1;
    for (size_t i = 0; i < n + 6; i++) { uint32_t top = c >> 25; c = (c & 0x1ffffff) << 5 ^ v[i]; for (int k = 0; k < 5; k++) if (top >> k & 1) c ^= gen[k]; }
    c ^= 1;
    for (int i = 0; i < 6; i++) v[n + (size_t)i] = c >> 5 * (5 - i) & 31;
    size_t w = 0;
    memcpy(out, "AGE-SECRET-KEY-1", 16); w = 16;
    for (size_t i = data; i < n + 6; i++) out[w++] = set[v[i]];
    out[w] = 0;
    crypto_wipe(v, sizeof v); crypto_wipe(&acc, sizeof acc);
}

/* the key that wraps a file's: from what both halves give, E and the public one. -1: they give nothing (nobody honest made that E) */
static int wrap_key(const uint8_t mine[32], const uint8_t theirs[32], const uint8_t eph[32], const uint8_t pub[32], uint8_t out[32]) {
    uint8_t s[32], salt[64];
    crypto_x25519(s, mine, theirs);
    int bad = !crypto_verify32(s, zeros);
    memcpy(salt, eph, 32); memcpy(salt + 32, pub, 32);
    hkdf(salt, 64, s, 32, X25519_INFO, out);
    crypto_wipe(s, sizeof s);
    return bad ? -1 : 0;
}

static void head_mac(const uint8_t file_key[16], const uint8_t *head, size_t n, uint8_t mac[32]) {
    uint8_t k[32];
    Hmac h;
    hkdf(NULL, 0, file_key, 16, "header", k);
    hmac_init(&h, k, 32); sha256_update(&h.in, head, n); hmac_final(&h, mac);
    crypto_wipe(k, sizeof k);
}

uint64_t age_size(uint64_t plain) { return AGE_HEAD + 16 + plain + TAG * (plain ? (plain + AGE_CHUNK - 1) / AGE_CHUNK : 1); }
int age_plain_size(uint64_t size, uint64_t *plain) {
    if (size < AGE_HEAD + 16 + TAG) return -1;
    const uint64_t body = size - AGE_HEAD - 16, rest = body % (AGE_CHUNK + TAG), p = body / (AGE_CHUNK + TAG) * AGE_CHUNK + (rest > TAG ? rest - TAG : 0);
    if (age_size(p) != size) return -1;
    *plain = p;
    return 0;
}

static void chunk_nonce(uint64_t i, int last, uint8_t n[12]) {
    memset(n, 0, 12);
    for (int k = 0; k < 8; k++) n[10 - k] = (uint8_t)(i >> 8 * k);
    n[11] = last != 0;
}

/* ---- writing ---- */
int age_seal(const uint8_t pub[32], AgeSource from, void *fud, AgeSink to, void *tud) {
    uint8_t fk[16], e[32], eph[32], k[32], body[32], mac[32], nonce[16], head[AGE_HEAD + 8], cn[12];
    int r = AGE_EIO;
    size_t n = sizeof V1 - 1;
    uint8_t *a = NULL, *b = NULL, *c = NULL;
    if (age_random(fk, 16) || age_random(e, 32) || age_random(nonce, 16)) goto out;
    crypto_x25519_public_key(eph, e);
    if (wrap_key(e, pub, eph, pub, k)) { r = AGE_EBAD; goto out; }
    memset(cn, 0, 12);
    lock(body, body + 16, k, cn, fk, 16);
    memcpy(head, V1, n);
    memcpy(head + n, "-> X25519 ", 10); n += 10;
    n += b64(eph, 32, (char *)head + n); head[n++] = '\n';
    n += b64(body, 32, (char *)head + n); head[n++] = '\n';
    memcpy(head + n, "---", 3); n += 3;
    head_mac(fk, head, n, mac);
    head[n++] = ' ';
    n += b64(mac, 32, (char *)head + n); head[n++] = '\n';
    hkdf(nonce, 16, fk, 16, "payload", k);
    a = malloc(AGE_CHUNK); b = malloc(AGE_CHUNK); c = malloc(AGE_CHUNK + TAG);
    if (n != AGE_HEAD || !a || !b || !c || to(tud, head, n) || to(tud, nonce, 16)) goto out;
    long have = from(fud, a, AGE_CHUNK);
    for (uint64_t i = 0; have >= 0; i++) {
        long next = have == (long)AGE_CHUNK ? from(fud, b, AGE_CHUNK) : 0;      /* one ahead, to know which is the last */
        if (next < 0) break;
        chunk_nonce(i, !next, cn);
        lock(c, c + have, k, cn, a, (size_t)have);
        if (to(tud, c, (size_t)have + TAG)) break;
        if (!next) { r = AGE_OK; break; }
        uint8_t *t = a; a = b; b = t;
        have = next;
    }
out:
    if (a) crypto_wipe(a, AGE_CHUNK);
    if (b) crypto_wipe(b, AGE_CHUNK);
    free(a); free(b); free(c);
    crypto_wipe(fk, sizeof fk); crypto_wipe(e, sizeof e); crypto_wipe(k, sizeof k); crypto_wipe(body, sizeof body);
    return r;
}

/* ---- reading ---- */

/* the header, a byte at a time so that nothing of what follows is taken: its lines, up to the mac's */
typedef struct { AgeSource from; void *ud; uint8_t *p; size_t n; uint8_t *more; size_t nmore, at; int bad; } Head;

static int head_byte(Head *h) {
    if (h->at == h->nmore) {
        long k = h->from(h->ud, h->more, 4096);
        if (k < 0) { h->bad = AGE_EIO; return -1; }
        h->nmore = (size_t)k; h->at = 0;
        if (!k) { h->bad = AGE_EBAD; return -1; }
    }
    return h->more[h->at++];
}
/* a line, without its end, that begins at h->p[*at]: its length, or -1 */
static long head_line(Head *h, size_t *at) {
    *at = h->n;
    for (;;) {
        int c = head_byte(h);
        if (c < 0) return -1;
        if (h->n == AGE_HEAD_MAX) { h->bad = AGE_EBAD; return -1; }
        h->p[h->n++] = (uint8_t)c;
        if (c == '\n') return (long)(h->n - 1 - *at);
        if (c < 0x20 || c > 0x7e) { h->bad = AGE_EBAD; return -1; }
    }
}

/* one recipient, whose first line is l: 1 its body is in `body` (32 bytes) and E in eph, and it is of ours; 0 another kind; -1 not well made */
static int recipient(Head *h, const char *l, size_t n, uint8_t eph[32], uint8_t body[32]) {
    int args = 0, ours = 0;
    const char *arg = NULL;
    size_t narg = 0;
    if (n < 4 || memcmp(l, "-> ", 3)) return -1;
    for (size_t i = 3; i <= n; args++) {
        size_t e = i;
        while (e < n && l[e] != ' ') e++;
        if (e == i) return -1;                      /* an empty one, or two spaces */
        if (!args) ours = e - i == 6 && !memcmp(l + i, "X25519", 6);
        if (args == 1) { arg = l + i; narg = e - i; }
        i = e + 1;
    }
    if (ours && (args != 2 || un64(arg, narg, eph, 32))) return -1;
    size_t got = 0;
    for (;;) {
        size_t at;
        long k = head_line(h, &at);
        if (k < 0 || k > LINE) return -1;
        uint8_t part[48];
        if (k % 4 == 1 || un64((const char *)h->p + at, (size_t)k, part, (size_t)k * 6 / 8)) return -1;
        const size_t bytes = (size_t)k * 6 / 8;
        if (ours) { if (got + bytes > 32) return -1; memcpy(body + got, part, bytes); }
        got += bytes;
        if (k < LINE) break;
    }
    return ours && got != 32 ? -1 : ours;
}

/* the file's key. AGE_ENOKEY goes on to the end first: a header that isn't well made is AGE_EBAD whatever the keys */
static int read_head_(Head *h, const uint8_t (*keys)[32], int nk, uint8_t fk[16], uint8_t body[32]) {
    size_t at;
    int found = 0;
    long n = head_line(h, &at);
    if (n != (long)sizeof V1 - 2 || memcmp(h->p, V1, sizeof V1 - 2)) return h->bad ? h->bad : AGE_EBAD;
    for (int count = 0;; count++) {
        uint8_t eph[32], pub[32], k[32], nonce[12] = { 0 }, mac[32], want[32];
        const size_t start = h->n;
        if ((n = head_line(h, &at)) < 0) return h->bad;
        const char *l = (const char *)h->p + at;
        if (n >= 3 && !memcmp(l, "---", 3)) {
            if (!count || n != 4 + 43 || l[3] != ' ' || un64(l + 4, 43, mac, 32)) return AGE_EBAD;
            if (!found) return AGE_ENOKEY;
            head_mac(fk, h->p, start + 3, want);
            return crypto_verify32(mac, want) ? AGE_EBAD : AGE_OK;
        }
        /* (its first line is copied: reading the next ones doesn't move it, h->p has all its room from the start) */
        int o = recipient(h, l, (size_t)n, eph, body);
        if (o < 0) return h->bad ? h->bad : AGE_EBAD;
        for (int i = 0; i < nk && o && !found; i++) {
            crypto_x25519_public_key(pub, keys[i]);
            if (wrap_key(keys[i], eph, eph, pub, k)) { crypto_wipe(k, sizeof k); return AGE_EBAD; }
            found = !unlock(fk, body + 16, k, nonce, body, 16);
            crypto_wipe(k, sizeof k);
        }
    }
}

/* whatever it ends in, no file key is left anywhere but in fk, and there only when it is the right one */
static int read_head(Head *h, const uint8_t (*keys)[32], int nk, uint8_t fk[16]) {
    uint8_t body[32];
    memset(fk, 0, 16);
    int r = read_head_(h, keys, nk, fk, body);
    crypto_wipe(body, sizeof body);
    if (r) crypto_wipe(fk, 16);
    return r;
}

/* what follows the header: first what was read with it */
static long body_read(Head *h, uint8_t *p, size_t n) {
    size_t o = 0;
    if (h->at < h->nmore) { o = h->nmore - h->at < n ? h->nmore - h->at : n; memcpy(p, h->more + h->at, o); h->at += o; }
    if (o == n) return (long)o;
    long k = h->from(h->ud, p + o, n - o);
    return k < 0 ? k : (long)o + k;
}

int age_open(const uint8_t (*keys)[32], int nk, AgeSource from, void *fud, AgeSink to, void *tud) {
    uint8_t fk[16], k[32], nonce[16], cn[12];
    Head h = { .from = from, .ud = fud, .p = malloc(AGE_HEAD_MAX), .more = malloc(4096) };
    uint8_t *a = malloc(AGE_CHUNK + TAG), *b = malloc(AGE_CHUNK + TAG), *c = malloc(AGE_CHUNK);
    int r = h.p && h.more && a && b && c ? read_head(&h, keys, nk, fk) : AGE_EIO;
    if (!r) {
        long n = body_read(&h, nonce, 16);
        r = n < 0 ? AGE_EIO : n < 16 ? AGE_EBAD : AGE_OK;
    }
    if (!r) {
        hkdf(nonce, 16, fk, 16, "payload", k);
        long have = body_read(&h, a, AGE_CHUNK + TAG);
        for (uint64_t i = 0;; i++) {
            long next = have == (long)(AGE_CHUNK + TAG) ? body_read(&h, b, AGE_CHUNK + TAG) : 0;
            if (have < 0 || next < 0) { r = AGE_EIO; break; }
            /* the last one may only be empty when there is nothing else */
            if (have < (long)TAG || (have == (long)TAG && i)) { r = AGE_EBAD; break; }
            const size_t text = (size_t)have - TAG;
            chunk_nonce(i, !next, cn);
            if (unlock(c, a + text, k, cn, a, text)) { r = AGE_EBAD; break; }
            if (text && to(tud, c, text)) { r = AGE_EIO; break; }
            if (!next) break;
            uint8_t *t = a; a = b; b = t;
            have = next;
        }
        crypto_wipe(k, sizeof k);
    }
    if (c) crypto_wipe(c, AGE_CHUNK);
    crypto_wipe(fk, sizeof fk);
    free(a); free(b); free(c); free(h.p); free(h.more);
    return r;
}
