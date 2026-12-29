/* kways.c — see kways.h. */
#include "kways.h"
#include "smem.h"
#include "vcrypto.h"
#include "monocypher.h"

#include <string.h>

static void kek(const KWay *w, const uint8_t secret[32], uint8_t out[32]) {
    static const char *const label[] = { "", "LordOS way fido2", "LordOS way recovery", "LordOS way keyfile" };
    const char *l = label[w->type <= KW_KEYFILE ? w->type : 0];
    crypto_blake2b_ctx c;
    crypto_blake2b_keyed_init(&c, 32, secret, 32);
    crypto_blake2b_update(&c, (const uint8_t *)l, strlen(l) + 1);
    crypto_blake2b_update(&c, w->salt, 32);
    crypto_blake2b_final(&c, out);
    sm_wipe(&c, sizeof c);
}

/* what a way's wrap is bound to: the block it is in, and everything it says of itself */
static size_t way_ad(const KWays *k, const KWay *w, uint8_t ad[16 + 3 + 32 + 255 + 16]) {
    size_t n = 0;
    memcpy(ad, "LordOS ring key1", 16); n += 16;
    memcpy(ad + n, k->id, 16); n += 16;
    ad[n++] = w->type;
    ad[n++] = w->flags;
    memcpy(ad + n, w->salt, 32); n += 32;
    ad[n++] = w->ncred;
    memcpy(ad + n, w->cred, w->ncred);
    return n + w->ncred;
}

static int kways_wrap(KWays *k, const uint8_t ring[32], const uint8_t comp[32]) {
    uint8_t ad[32];
    memcpy(ad, "LordOS file key1", 16);
    memcpy(ad + 16, k->id, 16);
    if (vc_random(k->nonce, 24)) return -1;
    crypto_aead_lock(k->ct, k->mac, ring, k->nonce, ad, 32, comp, 32);
    return 0;
}

int kways_new(KWays *k, uint8_t ring[32], const uint8_t comp[32]) {
    memset(k, 0, sizeof *k);
    if (vc_random(k->id, 16) || vc_random(ring, 32)) return -1;
    return kways_wrap(k, ring, comp);
}

int kways_file_key(const KWays *k, const uint8_t ring[32], uint8_t comp[32]) {
    uint8_t ad[32];
    memcpy(ad, "LordOS file key1", 16);
    memcpy(ad + 16, k->id, 16);
    return crypto_aead_unlock(comp, k->mac, ring, k->nonce, ad, 32, k->ct, 32) ? -1 : 0;
}

int kways_add(KWays *k, const uint8_t ring[32], int type, int flags, const uint8_t *salt, const uint8_t *cred, size_t ncred, const uint8_t secret[32]) {
    uint8_t ad[16 + 3 + 32 + 255 + 16], key[32];
    if (k->n >= KWAYS_MAX || type < KW_FIDO2 || type > KW_KEYFILE || ncred > 255 || (type == KW_FIDO2) != (ncred > 0)) return -1;
    KWay *w = &k->w[k->n];
    memset(w, 0, sizeof *w);
    w->type = (uint8_t)type;
    w->flags = (uint8_t)(flags & 1);
    if (salt) memcpy(w->salt, salt, 32);
    else if (vc_random(w->salt, 32)) return -1;
    w->ncred = (uint8_t)ncred;
    if (ncred) memcpy(w->cred, cred, ncred);
    if (vc_random(w->nonce, 24)) return -1;
    kek(w, secret, key);
    crypto_aead_lock(w->ct, w->mac, key, w->nonce, ad, way_ad(k, w, ad), ring, 32);
    sm_wipe(key, sizeof key);
    return k->n++;
}

void kways_del(KWays *k, int i) {
    if (i < 0 || i >= k->n) return;
    memmove(&k->w[i], &k->w[i + 1], sizeof k->w[0] * (size_t)(k->n - i - 1));
    memset(&k->w[--k->n], 0, sizeof k->w[0]);
}

int kways_rotate(KWays *k, uint8_t ring[32], const uint8_t comp[32], const KWKeep *keep, int n) {
    KWays w;
    uint8_t r[32];
    int bad = kways_new(&w, r, comp);
    for (int i = 0; i < n && !bad; i++) bad = kways_add(&w, r, keep[i].type, keep[i].flags, keep[i].salt, keep[i].cred, keep[i].ncred, keep[i].secret) < 0;
    if (!bad) { *k = w; memcpy(ring, r, 32); }
    sm_wipe(r, sizeof r);
    return bad ? -1 : 0;
}

int kways_open(const KWays *k, int i, const uint8_t secret[32], uint8_t ring[32]) {
    uint8_t ad[16 + 3 + 32 + 255 + 16], key[32];
    if (i < 0 || i >= k->n) return -1;
    const KWay *w = &k->w[i];
    kek(w, secret, key);
    int r = crypto_aead_unlock(ring, w->mac, key, w->nonce, ad, way_ad(k, w, ad), w->ct, 32);
    sm_wipe(key, sizeof key);
    return r ? -1 : 0;
}

size_t kways_write(const KWays *k, uint8_t o[KWAYS_BYTES]) {
    size_t n = 0;
#define PUT(p, l) do { memcpy(o + n, p, l); n += l; } while (0)
    o[n++] = 1;
    PUT(k->id, 16); PUT(k->nonce, 24); PUT(k->ct, 32); PUT(k->mac, 16);
    o[n++] = (uint8_t)k->n;
    for (int i = 0; i < k->n; i++) {
        const KWay *w = &k->w[i];
        o[n++] = w->type;
        o[n++] = w->flags;
        PUT(w->salt, 32);
        o[n++] = w->ncred;
        PUT(w->cred, w->ncred);
        PUT(w->nonce, 24); PUT(w->ct, 32); PUT(w->mac, 16);
    }
#undef PUT
    return n;
}

int kways_parse(KWays *k, const uint8_t *p, size_t n) {
    size_t q = 0;
    memset(k, 0, sizeof *k);
#define GET(to, l) do { if (n - q < (size_t)(l)) goto bad; memcpy(to, p + q, l); q += (size_t)(l); } while (0)
    uint8_t b[3];
    if (!p) return -1;
    GET(b, 1);
    if (b[0] != 1) goto bad;
    GET(k->id, 16); GET(k->nonce, 24); GET(k->ct, 32); GET(k->mac, 16);
    GET(b, 1);
    if (b[0] > KWAYS_MAX) goto bad;
    for (int i = 0; i < b[0]; i++) {
        KWay *w = &k->w[i];
        uint8_t h[2];
        GET(h, 2);
        w->type = h[0];
        w->flags = h[1];
        if (w->type < KW_FIDO2 || w->type > KW_KEYFILE || w->flags > 1) goto bad;
        GET(w->salt, 32);
        GET(&w->ncred, 1);
        if ((w->type == KW_FIDO2) != (w->ncred > 0)) goto bad;
        GET(w->cred, w->ncred);
        GET(w->nonce, 24); GET(w->ct, 32); GET(w->mac, 16);
        k->n++;
    }
    if (q != n) goto bad;                                    /* something after it: a later version, or not ours */
#undef GET
    return 0;
bad:
    memset(k, 0, sizeof *k);
    return -1;
}
