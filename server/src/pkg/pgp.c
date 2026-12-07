/* pgp.c — OpenPGP v4 keyrings and signatures to verify repositories (see pgp.h).
 *
 * A keyring loaded with pgp_keyring_add_mem/_file is taken as trusted (it's a root file installed by the
 * debian-archive-keyring package, just as gpgv does): from it we read the keys, their subkeys, what they're for
 * (key flags), when they expire and whether they're revoked, according to the signatures the key itself made over
 * itself, without checking them. Key material that comes from a person or a file (pgp_keyring_add_untrusted, Machines'
 * own systems) has every one of those self-signatures, subkey bindings and back-signatures verified first. What arrives from the network (InRelease) is verified: a v4
 * signature over the canonical text, the key has to exist, be able to sign, not be revoked or
 * expired, and the signature can't be expired or come from the future. */
#include "pgp.h"
#include "../errcode.h"
#include "crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- SHA-1 (only for v4 fingerprints) ---- */

static void sha1(const uint8_t *const parts[], const size_t lens[], int nparts, uint8_t out[20]) {
    uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    uint8_t blk[64];
    size_t bl = 0;
    uint64_t total = 0;
    for (int pass = 0; pass <= nparts; pass++) {
        const uint8_t *p;
        size_t n;
        uint8_t pad[72];
        if (pass < nparts) { p = parts[pass]; n = lens[pass]; total += n; }
        else {
            size_t padlen = (bl < 56 ? 56 : 120) - bl;
            memset(pad, 0, sizeof pad);
            pad[0] = 0x80;
            uint64_t bits = total * 8;
            for (int i = 0; i < 8; i++) pad[padlen + i] = (uint8_t)(bits >> (56 - 8 * i));
            p = pad;
            n = padlen + 8;
        }
        for (size_t i = 0; i < n; i++) {
            blk[bl++] = p[i];
            if (bl < 64) continue;
            bl = 0;
            uint32_t w[80];
            for (int t = 0; t < 16; t++) w[t] = (uint32_t)blk[4 * t] << 24 | (uint32_t)blk[4 * t + 1] << 16 | (uint32_t)blk[4 * t + 2] << 8 | blk[4 * t + 3];
            for (int t = 16; t < 80; t++) { uint32_t x = w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16]; w[t] = x << 1 | x >> 31; }
            uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
            for (int t = 0; t < 80; t++) {
                uint32_t f, k;
                if (t < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
                else if (t < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
                else if (t < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
                else { f = b ^ c ^ d; k = 0xCA62C1D6; }
                uint32_t tmp = (a << 5 | a >> 27) + f + e + k + w[t];
                e = d; d = c; c = b << 30 | b >> 2; b = a; a = tmp;
            }
            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
        }
    }
    for (int i = 0; i < 5; i++) for (int j = 0; j < 4; j++) out[4 * i + j] = (uint8_t)(h[i] >> (24 - 8 * j));
}

/* ---- packets ---- */

typedef struct { int tag; const uint8_t *body; size_t len; } Pkt;

static int next_packet(const uint8_t *d, size_t len, size_t *pos, Pkt *p) {
    size_t i = *pos;
    if (i >= len) return 0;
    uint8_t h = d[i++];
    if (!(h & 0x80)) return -1;
    size_t l;
    if (h & 0x40) {
        p->tag = h & 0x3f;
        if (i >= len) return -1;
        uint8_t a = d[i++];
        if (a < 192) l = a;
        else if (a < 224) { if (i >= len) return -1; l = ((size_t)(a - 192) << 8) + d[i++] + 192; }
        else if (a == 255) { if (i + 4 > len) return -1; l = (size_t)d[i] << 24 | (size_t)d[i + 1] << 16 | (size_t)d[i + 2] << 8 | d[i + 3]; i += 4; }
        else return -1;                 /* partial length: not used in keys or signatures */
    } else {
        p->tag = (h >> 2) & 0xf;
        int lt = h & 3;
        if (lt == 3) return -1;
        size_t nb = lt == 0 ? 1 : lt == 1 ? 2 : 4;
        if (i + nb > len) return -1;
        l = 0;
        for (size_t k = 0; k < nb; k++) l = l << 8 | d[i + k];
        i += nb;
    }
    if (l > len - i) return -1;
    p->body = d + i;
    p->len = l;
    *pos = i + l;
    return 1;
}

/* MPI: 2 bytes of bit count + the bytes. */
static int read_mpi(const uint8_t **p, const uint8_t *end, const uint8_t **v, size_t *vlen) {
    if (end - *p < 2) return -1;
    size_t bits = (size_t)(*p)[0] << 8 | (*p)[1];
    size_t n = (bits + 7) / 8;
    if ((size_t)(end - *p - 2) < n) return -1;
    *v = *p + 2;
    *vlen = n;
    *p += 2 + n;
    return 0;
}

typedef struct {
    int type, pubalg, hashalg;
    const uint8_t *head;                /* version … hashed subpackets */
    size_t headlen;
    uint8_t left16[2];
    const uint8_t *mpi, *end;
    int64_t created, sig_expires, key_expires;
    int key_flags, has_created;
    uint8_t issuer_fpr[20], issuer_id[8];
    int has_fpr, has_id;
    const uint8_t *emb;                 /* an embedded signature (subpacket 32: a subkey's 0x19 back-signature) */
    size_t emblen;
} Sig;

static void parse_subpackets(Sig *s, const uint8_t *p, const uint8_t *end, int hashed) {
    while (p < end) {
        size_t l;
        if (*p < 192) l = *p++;
        else if (*p < 255) { if (end - p < 2) return; l = ((size_t)(p[0] - 192) << 8) + p[1] + 192; p += 2; }
        else { if (end - p < 5) return; l = (size_t)p[1] << 24 | (size_t)p[2] << 16 | (size_t)p[3] << 8 | p[4]; p += 5; }
        if (!l || (size_t)(end - p) < l) return;
        int type = p[0] & 0x7f;
        const uint8_t *v = p + 1;
        size_t vl = l - 1;
        uint32_t u32 = vl >= 4 ? (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3] : 0;
        if (hashed) {                   /* what matters for security, only from the hashed area */
            if (type == 2 && vl >= 4) { s->created = u32; s->has_created = 1; }
            else if (type == 3 && vl >= 4) s->sig_expires = u32;
            else if (type == 9 && vl >= 4) s->key_expires = u32;
            else if (type == 27 && vl >= 1) s->key_flags = v[0];
        }
        if (type == 33 && vl == 21 && v[0] == 4) { memcpy(s->issuer_fpr, v + 1, 20); s->has_fpr = 1; }
        else if (type == 16 && vl == 8) { memcpy(s->issuer_id, v, 8); s->has_id = 1; }
        else if (type == 32 && !s->emb) { s->emb = v; s->emblen = vl; }   /* verified by whoever reads it */
        p += l;
    }
}

static int parse_sig(const uint8_t *b, size_t len, Sig *s) {
    memset(s, 0, sizeof *s);
    s->key_flags = -1;
    if (len < 6 || b[0] != 4) return -1;
    s->type = b[1];
    s->pubalg = b[2];
    s->hashalg = b[3];
    size_t hl = (size_t)b[4] << 8 | b[5];
    if (6 + hl + 2 > len) return -1;
    s->head = b;
    s->headlen = 6 + hl;
    parse_subpackets(s, b + 6, b + 6 + hl, 1);
    size_t ul = (size_t)b[6 + hl] << 8 | b[7 + hl];
    const uint8_t *u = b + 8 + hl;
    if ((size_t)(b + len - u) < ul + 2) return -1;
    parse_subpackets(s, u, u + ul, 0);
    s->left16[0] = u[ul];
    s->left16[1] = u[ul + 1];
    s->mpi = u + ul + 2;
    s->end = b + len;
    return 0;
}

static int issued_by(const Sig *s, const PgpKey *k) {
    if (s->has_fpr) return !memcmp(s->issuer_fpr, k->fpr, 20);
    if (s->has_id) return !memcmp(s->issuer_id, k->fpr + 12, 8);
    return 0;
}

/* ---- keyring ---- */

static int parse_key(const uint8_t *b, size_t len, PgpKey *k) {
    memset(k, 0, sizeof *k);
    if (len < 6 || b[0] != 4) return -1;
    k->created = (int64_t)((uint32_t)b[1] << 24 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 8 | b[4]);
    k->alg = b[5];
    const uint8_t *p = b + 6, *end = b + len;
    uint8_t hdr[3] = { 0x99, (uint8_t)(len >> 8), (uint8_t)len };
    const uint8_t *parts[2] = { hdr, b };
    size_t lens[2] = { 3, len };
    sha1(parts, lens, 2, k->fpr);
    if (k->alg == 1 || k->alg == 2 || k->alg == 3) {
        k->can_encrypt = k->alg != 3 ? 2 : 0;          /* 2: possible, until key flags say (keyring_add) */
        k->alg = PGP_RSA;
        if (read_mpi(&p, end, &k->n, &k->nlen) || read_mpi(&p, end, &k->e, &k->elen)) return -1;
        return 0;
    }
    if (k->alg == PGP_EDDSA) {
        static const uint8_t oid[] = { 0x2B, 0x06, 0x01, 0x04, 0x01, 0xDA, 0x47, 0x0F, 0x01 };
        if (end - p < 1 || p[0] != sizeof oid || end - p < 1 + (long)sizeof oid || memcmp(p + 1, oid, sizeof oid)) return -1;
        p += 1 + sizeof oid;
        const uint8_t *v;
        size_t vl;
        if (read_mpi(&p, end, &v, &vl) || vl != 33 || v[0] != 0x40) return -1;
        memcpy(k->ed, v + 1, 32);
        return 0;
    }
    if (k->alg == PGP_ECDH) {
        static const uint8_t cv25519[] = { 0x2B, 0x06, 0x01, 0x04, 0x01, 0x97, 0x55, 0x01, 0x05, 0x01 };
        if (end - p < 1 + (long)sizeof cv25519 || p[0] != sizeof cv25519 || memcmp(p + 1, cv25519, sizeof cv25519)) return 1;
        p += 1 + sizeof cv25519;
        const uint8_t *v;
        size_t vl;
        if (read_mpi(&p, end, &v, &vl) || vl != 33 || v[0] != 0x40) return -1;
        memcpy(k->cv, v + 1, 32);
        /* KDF parameters: 03 01 <hash> <cipher> */
        if (end - p < 4 || p[0] != 3 || p[1] != 1) return -1;
        k->kdf_hash = p[2];
        k->kdf_cipher = p[3];
        if ((k->kdf_hash != HASH_SHA256 && k->kdf_hash != 9 && k->kdf_hash != HASH_SHA512) || k->kdf_cipher < 7 || k->kdf_cipher > 9) return 1;
        k->can_encrypt = 2;
        return 0;
    }
    return 1;                           /* another algorithm: ignored */
}

static long dearmor(const char *in, size_t len, uint8_t **out);

long pgp_dearmor(const char *in, size_t len, uint8_t **out) {
    return len >= 5 && !memcmp(in, "-----", 5) ? dearmor(in, len, out) : -1;
}

static int verify_sig(const PgpKey *k, const Sig *s, const uint8_t *digest);

/* Untrusted key material: does signer's signature s really cover the primary key packet `key`, then the subkey packet
 * `sub` (bindings and their revocations) or the user ID / attribute `uid` (certifications)? RFC 4880 5.2.4 / RFC 9580
 * 5.2.4: each key packet hashed as 0x99 + 2-byte length + body, a user ID as 0xB4 (an attribute 0xD1) + 4-byte length +
 * body, then the signature's hashed part and the v4 trailer. SHA-256 and SHA-512 only: a SHA-1 binding can be forged
 * (chosen-prefix collisions) and isn't taken. */
static int self_sig_ok(const PgpKey *signer, const Sig *s, const uint8_t *key, size_t keylen, const uint8_t *sub, size_t sublen,
                       int uidtag, const uint8_t *uid, size_t uidlen) {
    if ((s->hashalg != HASH_SHA256 && s->hashalg != HASH_SHA512) || keylen > 0xffff || sublen > 0xffff || !s->has_created) return 0;
    uint8_t kh[3] = { 0x99, (uint8_t)(keylen >> 8), (uint8_t)keylen }, sh[3] = { 0x99, (uint8_t)(sublen >> 8), (uint8_t)sublen };
    uint8_t uh[5] = { uidtag == 17 ? 0xD1 : 0xB4, (uint8_t)(uidlen >> 24), (uint8_t)(uidlen >> 16), (uint8_t)(uidlen >> 8), (uint8_t)uidlen };
    uint8_t tr[6] = { 4, 0xff, (uint8_t)(s->headlen >> 24), (uint8_t)(s->headlen >> 16), (uint8_t)(s->headlen >> 8), (uint8_t)s->headlen };
    const uint8_t *parts[8];
    size_t lens[8];
    int n = 0;
    parts[n] = kh; lens[n++] = 3; parts[n] = key; lens[n++] = keylen;
    if (sub) { parts[n] = sh; lens[n++] = 3; parts[n] = sub; lens[n++] = sublen; }
    if (uid) { parts[n] = uh; lens[n++] = 5; parts[n] = uid; lens[n++] = uidlen; }
    parts[n] = s->head; lens[n++] = s->headlen; parts[n] = tr; lens[n++] = 6;
    uint8_t dig[64];
    if (s->hashalg == HASH_SHA256) {
        Sha256 h;
        sha256_init(&h);
        for (int i = 0; i < n; i++) sha256_update(&h, parts[i], lens[i]);
        sha256_final(&h, dig);
    } else {
        Sha512 h;
        sha512_init(&h);
        for (int i = 0; i < n; i++) sha512_update(&h, parts[i], lens[i]);
        sha512_final(&h, dig);
    }
    return dig[0] == s->left16[0] && dig[1] == s->left16[1] && verify_sig(signer, s, dig);
}

/* A revocation the primary key issued counts unless it can be checked and fails: one with a hash this code doesn't
 * verify (SHA-1, SHA-224, SHA-384, ...) or without a creation time revokes (fail closed); only a checkable one that
 * doesn't verify is ignored as forged. */
static int rev_checkable(const Sig *s) { return (s->hashalg == HASH_SHA256 || s->hashalg == HASH_SHA512) && s->has_created; }

/* A self-signature of untrusted key material that may count: made by the key, not before it, not from the future, not
 * expired. */
static int self_sig_time_ok(const Sig *s, const PgpKey *k, int64_t now) {
    return s->has_created && s->created >= k->created && s->created <= now + 86400 &&
           !(s->sig_expires && s->created + s->sig_expires <= now);
}

/* Trusted keyrings (strict 0, root's APT keyrings): the self-signatures' flags, expiry and revocations are read without
 * checking them, as gpgv does with a keyring it was told to trust. Untrusted key material (strict 1): only verified
 * self-signatures count, a primary key without one is dropped, a subkey without a verified binding (0x18) is dropped,
 * and a subkey may sign only when its newest binding says so (key flag 0x02) and carries a verified back-signature
 * (0x19) made by the subkey itself. */
/* the address of a user ID ("Ana <ana@example.org>" or "ana@example.org"), lower case, into out; 0 when it has none */
static int uid_email(const uint8_t *u, size_t n, char *out, size_t cap) {
    const uint8_t *lt = NULL, *gt = NULL;
    for (size_t i = 0; i < n; i++) { if (u[i] == '<') lt = u + i; else if (u[i] == '>' && lt) gt = u + i; }
    const uint8_t *s = u, *e = u + n;
    if (lt && gt && gt > lt) { s = lt + 1; e = gt; }
    size_t l = (size_t)(e - s);
    if (!l || l >= cap) return 0;
    int at = 0;
    for (size_t i = 0; i < l; i++) {
        uint8_t c = s[i];
        if (c == '@') at++;
        if (c <= 0x20 || c >= 0x7f || c == '"' || c == '\\' || c == '<' || c == '>' || c == ',') return 0;
        out[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    out[l] = 0;
    return at == 1 && out[0] != '@' && out[l - 1] != '@';
}

static void email_add(PgpKey *k, const char *e) {
    for (int i = 0; i < k->nemails; i++) if (!strcmp(k->emails[i], e)) return;
    if (k->nemails < 4) snprintf(k->emails[k->nemails++], sizeof k->emails[0], "%s", e);
}

static void email_drop(PgpKey *k, const char *e) {
    for (int i = 0; i < k->nemails; i++)
        if (!strcmp(k->emails[i], e)) { memmove(k->emails[i], k->emails[i + 1], sizeof k->emails[0] * (size_t)(k->nemails - i - 1)); k->nemails--; return; }
}

static int keyring_add(PgpKeyring *kr, const char *data, size_t len, int strict, int64_t now) {
    uint8_t *buf;
    long n;
    if (len >= 5 && !memcmp(data, "-----", 5)) {
        n = dearmor(data, len, &buf);
        if (n < 0) return -1;
    } else {
        buf = malloc(len ? len : 1);
        if (!buf) return -1;
        memcpy(buf, data, len);
        n = (long)len;
    }
    uint8_t **nb = realloc(kr->bufs, sizeof *nb * (size_t)(kr->nbufs + 1));
    if (!nb) { free(buf); return -1; }
    kr->bufs = nb;
    kr->bufs[kr->nbufs++] = buf;

    size_t pos = 0;
    Pkt p;
    int primary = -1, cur = -1, r, first = kr->n;
    int64_t best_self = -1, best_bind = -1;
    const uint8_t *pkb = NULL, *skb = NULL, *uid = NULL;    /* bodies of the primary key, the subkey, the user ID */
    size_t pkl = 0, skl = 0, uidl = 0;
    int uidtag = 0;
    char revoked[8][128];                               /* revoked user IDs' addresses of the current primary key */
    int nrevoked = 0;
    while ((r = next_packet(buf, (size_t)n, &pos, &p)) > 0) {
        if (p.tag == 6 || p.tag == 14) {
            PgpKey k;
            if (p.tag == 6) {
                if (primary >= 0) for (int i = 0; i < nrevoked; i++) email_drop(&kr->keys[primary], revoked[i]);
                nrevoked = 0;
                primary = -1;
            }
            cur = -1;
            uid = NULL;
            if (p.tag == 14 && primary < 0) continue;      /* subkey without a valid primary */
            if (parse_key(p.body, p.len, &k)) continue;
            k.primary = p.tag == 6;
            k.can_sign = !strict || k.primary;
            if (kr->n == kr->cap) {
                int cap = kr->cap ? kr->cap * 2 : 32;
                PgpKey *nk = realloc(kr->keys, sizeof *nk * (size_t)cap);
                if (!nk) return -1;
                kr->keys = nk;
                kr->cap = cap;
            }
            kr->keys[kr->n] = k;
            cur = kr->n++;
            if (p.tag == 6) { primary = cur; best_self = -1; pkb = p.body; pkl = p.len; }
            else { best_bind = -1; skb = p.body; skl = p.len; }
        } else if ((p.tag == 13 || p.tag == 17) && cur >= 0 && cur == primary) {
            uid = p.body; uidl = p.len; uidtag = p.tag;
        } else if (p.tag == 2 && cur >= 0 && primary >= 0) {
            Sig s;
            if (parse_sig(p.body, p.len, &s) || !issued_by(&s, &kr->keys[primary])) continue;
            PgpKey *k = &kr->keys[cur];
            const PgpKey *pk = &kr->keys[primary];
            if (cur == primary) {
                if (s.type == 0x20) {
                    if (!strict || !rev_checkable(&s) || (self_sig_ok(pk, &s, pkb, pkl, NULL, 0, 0, NULL, 0) && s.created >= k->created))
                        k->revoked = 1;
                } else if (s.type == 0x30 && strict && uid && uidtag == 13) {
                    /* a user ID revoked by its own key: its address no longer names the key */
                    char e[128];
                    if (nrevoked < 8 && self_sig_ok(pk, &s, pkb, pkl, NULL, 0, uidtag, uid, uidl) && uid_email(uid, uidl, e, sizeof e))
                        snprintf(revoked[nrevoked++], sizeof revoked[0], "%s", e);
                } else if ((s.type >= 0x10 && s.type <= 0x13) || s.type == 0x1f) {
                    if (strict && s.type != 0x1f && uid && uidtag == 13 && self_sig_time_ok(&s, k, now) &&
                        self_sig_ok(pk, &s, pkb, pkl, NULL, 0, uidtag, uid, uidl)) {
                        char e[128];
                        if (uid_email(uid, uidl, e, sizeof e)) email_add(k, e);
                    }
                    if (s.created >= best_self &&
                        (!strict || (self_sig_time_ok(&s, k, now) && (s.type == 0x1f || uid) &&
                                     self_sig_ok(pk, &s, pkb, pkl, NULL, 0, uidtag, s.type == 0x1f ? NULL : uid, uidl)))) {
                        best_self = s.created;
                        k->expires = s.key_expires ? k->created + s.key_expires : 0;
                        if (s.key_flags >= 0) k->can_sign = (s.key_flags & 0x02) != 0;
                        if (k->can_encrypt) k->can_encrypt = strict ? (s.key_flags >= 0 && (s.key_flags & 0x0C)) ? 1 : 0 : 1;
                        k->bound = 1;
                    }
                }
            } else {
                if (s.type == 0x28) {
                    if (!strict || !rev_checkable(&s) || (self_sig_ok(pk, &s, pkb, pkl, skb, skl, 0, NULL, 0) && s.created >= k->created))
                        k->revoked = 1;
                } else if (s.type == 0x18 && s.created >= best_bind &&
                           (!strict || (self_sig_time_ok(&s, k, now) && self_sig_ok(pk, &s, pkb, pkl, skb, skl, 0, NULL, 0)))) {
                    best_bind = s.created;
                    k->expires = s.key_expires ? k->created + s.key_expires : 0;
                    k->bound = 1;
                    if (k->can_encrypt) k->can_encrypt = strict ? (s.key_flags >= 0 && (s.key_flags & 0x0C)) ? 1 : 0 : 1;
                    if (!strict) k->can_sign = s.key_flags >= 0 ? (s.key_flags & 0x02) != 0 : 1;
                    else {
                        /* a signing subkey proves it agreed to be bound: the back-signature, by the subkey, over the same
                         * two keys (otherwise anyone could bind someone else's subkey to their key, RFC 9580 5.2.1.6) */
                        Sig b;
                        k->can_sign = s.key_flags >= 0 && (s.key_flags & 0x02) && s.emb && !parse_sig(s.emb, s.emblen, &b) &&
                                      b.type == 0x19 && self_sig_time_ok(&b, k, now) && self_sig_ok(k, &b, pkb, pkl, skb, skl, 0, NULL, 0);
                    }
                }
            }
        }
        /* subkeys inherit their primary's revocation */
        if (primary >= 0 && kr->keys[primary].revoked)
            for (int i = primary; i < kr->n; i++) kr->keys[i].revoked = 1;
    }
    if (primary >= 0) for (int i = 0; i < nrevoked; i++) email_drop(&kr->keys[primary], revoked[i]);
    if (strict) {
        /* drop what no verified signature vouches for; a subkey lives no longer than its primary key */
        int w = first, keep = 0;
        const PgpKey *pk = NULL;
        for (int i = first; i < kr->n; i++) {
            PgpKey k = kr->keys[i];
            if (k.primary) { keep = k.bound; if (keep) { kr->keys[w] = k; pk = &kr->keys[w++]; } continue; }
            if (!keep || !k.bound) continue;
            if (pk->expires && (!k.expires || k.expires > pk->expires)) k.expires = pk->expires;
            memcpy(k.emails, pk->emails, sizeof k.emails);
            k.nemails = pk->nemails;
            kr->keys[w++] = k;
        }
        kr->n = w;
    }
    return r < 0 ? -1 : 0;
}

int pgp_keyring_add_mem(PgpKeyring *kr, const char *data, size_t len) { return keyring_add(kr, data, len, 0, 0); }

const PgpKey *pgp_keyring_find(const PgpKeyring *kr, const char *fpr_hex) {
    if (!fpr_hex || strlen(fpr_hex) != 40) return NULL;
    for (int i = 0; i < kr->n; i++) {
        char h[41];
        hex_encode(kr->keys[i].fpr, 20, h);
        if (!strcasecmp(h, fpr_hex)) return &kr->keys[i];
    }
    return NULL;
}

int pgp_keyring_add_untrusted(PgpKeyring *kr, const char *data, size_t len, int64_t now) { return keyring_add(kr, data, len, 1, now); }

int pgp_keyring_add_file(PgpKeyring *kr, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    for (;;) {
        if (len == cap) {
            cap = cap ? cap * 2 : 65536;
            if (cap > (16u << 20)) { free(buf); fclose(f); return -1; }
            char *nb = realloc(buf, cap);
            if (!nb) { free(buf); fclose(f); return -1; }
            buf = nb;
        }
        size_t r = fread(buf + len, 1, cap - len, f);
        if (!r) break;
        len += r;
    }
    fclose(f);
    int r = pgp_keyring_add_mem(kr, buf, len);
    free(buf);
    return r;
}

void pgp_keyring_free(PgpKeyring *kr) {
    for (int i = 0; i < kr->nbufs; i++) free(kr->bufs[i]);
    free(kr->bufs);
    free(kr->keys);
    memset(kr, 0, sizeof *kr);
}

/* ---- armor ---- */

long pgp_base64_decode(const char *in, size_t len, uint8_t *out, size_t cap) {
    uint32_t acc = 0;
    int bits = 0;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        char c = in[i];
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') break;
        else if (c == '\n' || c == '\r' || c == ' ' || c == '\t') continue;
        else return -1;
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= cap) return -1;
            out[o++] = (uint8_t)(acc >> bits);
        }
    }
    return (long)o;
}

static uint32_t crc24(const uint8_t *p, size_t n) {
    uint32_t crc = 0xB704CE;
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint32_t)p[i] << 16;
        for (int j = 0; j < 8; j++) { crc <<= 1; if (crc & 0x1000000) crc ^= 0x1864CFB; }
    }
    return crc & 0xFFFFFF;
}

/* From "-----BEGIN ...-----" to "-----END": headers, empty line, base64 and "=CRC". */
static long dearmor(const char *in, size_t len, uint8_t **out) {
    const char *end = in + len, *p = memchr(in, '\n', len);
    if (!p) return -1;
    p++;
    /* "Key: value" headers up to an empty line (there may be none) */
    const char *q = p;
    int saw_header = 0;
    while (q < end) {
        const char *nl = memchr(q, '\n', (size_t)(end - q));
        if (!nl) return -1;
        size_t l = (size_t)(nl - q);
        if (l && q[l - 1] == '\r') l--;
        if (!l) { p = nl + 1; break; }
        if (!memchr(q, ':', l)) { if (!saw_header) break; return -1; }
        saw_header = 1;
        q = nl + 1;
    }
    const char *b64 = p, *b64end = p, *crc = NULL;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) nl = end;
        if (!strncmp(p, "-----END ", 9)) break;
        if (*p == '=') crc = p + 1;
        else b64end = nl;
        p = nl < end ? nl + 1 : end;
    }
    size_t cap = (size_t)(b64end - b64) * 3 / 4 + 4;
    *out = malloc(cap);
    if (!*out) return -1;
    long n = pgp_base64_decode(b64, (size_t)(b64end - b64), *out, cap);
    if (n >= 0 && crc) {
        uint8_t c[3];
        if (pgp_base64_decode(crc, 4, c, 3) != 3 || crc24(*out, (size_t)n) != ((uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2])) n = -1;
    }
    if (n < 0) { free(*out); *out = NULL; }
    return n;
}

/* ---- verification ---- */

static int verify_sig(const PgpKey *k, const Sig *s, const uint8_t *digest) {
    const uint8_t *p = s->mpi;
    if (k->alg == PGP_RSA && s->pubalg == 1) {
        const uint8_t *v;
        size_t vl;
        if (read_mpi(&p, s->end, &v, &vl)) return 0;
        return rsa_verify(k->n, k->nlen, k->e, k->elen, v, vl, s->hashalg, digest);
    }
    if (k->alg == PGP_EDDSA && s->pubalg == PGP_EDDSA) {
        const uint8_t *r, *sv;
        size_t rl, sl;
        if (read_mpi(&p, s->end, &r, &rl) || read_mpi(&p, s->end, &sv, &sl) || rl > 32 || sl > 32) return 0;
        uint8_t sig[64] = { 0 };
        memcpy(sig + 32 - rl, r, rl);
        memcpy(sig + 64 - sl, sv, sl);
        return ed25519_verify(k->ed, sig, digest, s->hashalg == HASH_SHA256 ? 32 : 64);
    }
    return 0;
}

static void hex_fpr(const uint8_t *f, char out[41]) { hex_encode(f, 20, out); }

/* The signature packets of raw over the data: `bin` for a binary signature (0x00), `canon` (lines ending in CRLF) for a
 * text one (0x01). Returns the number of good signatures from keyring keys; -1 when a packet is malformed or a known
 * key's signature doesn't verify; 0 when none is from a usable key (the reason in err). */
static int verify_packets(const PgpKeyring *kr, const uint8_t *raw, size_t rawlen, int64_t now, const char *bin, size_t binlen,
                          const char *canon, size_t canonlen, char *err, size_t errlen, char *who) {
    int good = 0, bad = 0, unknown = 0;
    size_t pos = 0;
    Pkt pk;
    int r;
    char why[160] = "";
    while ((r = next_packet(raw, rawlen, &pos, &pk)) > 0) {
        if (pk.tag != 2) continue;
        Sig s;
        if (parse_sig(pk.body, pk.len, &s) || (s.type != 0x01 && s.type != 0x00) ||
            (s.hashalg != HASH_SHA256 && s.hashalg != HASH_SHA512) || !s.has_created) { unknown++; continue; }
        const PgpKey *k = NULL;
        for (int i = 0; i < kr->n && !k; i++) if (issued_by(&s, &kr->keys[i])) k = &kr->keys[i];
        if (!k) { unknown++; continue; }
        char fpr[41];
        hex_fpr(k->fpr, fpr);
        if (k->revoked) { lerr_set(why, sizeof why, "pkg.pgp.keyRevoked", "key", fpr, NULL); continue; }
        if (k->expires && k->expires <= now) { lerr_set(why, sizeof why, "pkg.pgp.keyExpired", "key", fpr, NULL); continue; }
        if (!k->can_sign) { lerr_set(why, sizeof why, "pkg.pgp.keyNotSigning", "key", fpr, NULL); continue; }
        if (s.created > now + 86400) { lerr_set(why, sizeof why, "pkg.pgp.futureSignature", "key", fpr, NULL); continue; }
        if (s.sig_expires && s.created + s.sig_expires <= now) { lerr_set(why, sizeof why, "pkg.pgp.signatureExpired", "key", fpr, NULL); continue; }
        if (s.created < k->created) { bad++; continue; }
        /* hash: text (canonical if it's a text signature) + signature header + v4 trailer */
        uint8_t dig[64], trailer[6] = { 4, 0xff, (uint8_t)(s.headlen >> 24), (uint8_t)(s.headlen >> 16), (uint8_t)(s.headlen >> 8), (uint8_t)s.headlen };
        const char *data = s.type == 0x01 ? canon : bin;
        size_t dlen = s.type == 0x01 ? canonlen : binlen;
        if (s.hashalg == HASH_SHA256) {
            Sha256 h;
            sha256_init(&h);
            sha256_update(&h, data, dlen);
            sha256_update(&h, s.head, s.headlen);
            sha256_update(&h, trailer, 6);
            sha256_final(&h, dig);
        } else {
            Sha512 h;
            sha512_init(&h);
            sha512_update(&h, data, dlen);
            sha512_update(&h, s.head, s.headlen);
            sha512_update(&h, trailer, 6);
            sha512_final(&h, dig);
        }
        if (dig[0] != s.left16[0] || dig[1] != s.left16[1] || !verify_sig(k, &s, dig)) {
            bad++;
            lerr_set(why, sizeof why, "pkg.pgp.badSignature", "key", fpr, NULL);
            continue;
        }
        if (who && !good) memcpy(who, fpr, 41);
        good++;
    }
    if (r < 0) { lerr_set(err, errlen, "pkg.pgp.malformed", NULL); return -1; }
    if (bad) { snprintf(err, errlen, "%s", why[0] ? why : "pkg.pgp.badSignature"); return -1; }
    if (!good) {
        if (why[0]) snprintf(err, errlen, "%s", why);
        else lerr_set(err, errlen, "pkg.pgp.unknownKeys", "count", lerr_int(unknown), NULL);
        return 0;
    }
    return good;
}

int pgp_verify_clearsigned(const PgpKeyring *kr, const char *msg, size_t len, int64_t now,
                           char **body, size_t *body_len, char *err, size_t errlen) {
    return pgp_verify_clearsigned_who(kr, msg, len, now, body, body_len, err, errlen, NULL);
}

int pgp_verify_clearsigned_who(const PgpKeyring *kr, const char *msg, size_t len, int64_t now,
                               char **body, size_t *body_len, char *err, size_t errlen, char *clear_who) {
    if (clear_who) clear_who[0] = 0;
    static const char head[] = "-----BEGIN PGP SIGNED MESSAGE-----";
    static const char sighead[] = "-----BEGIN PGP SIGNATURE-----";
    *body = NULL;
    *body_len = 0;
    err[0] = 0;
    const char *end = msg + len, *p = msg;
    if (len < sizeof head || memcmp(msg, head, sizeof head - 1) || (msg[sizeof head - 1] != '\n' && msg[sizeof head - 1] != '\r')) {
        lerr_set(err, errlen, "pkg.pgp.notClearsigned", NULL);
        return -1;
    }
    p = memchr(msg, '\n', len) + 1;
    /* Hash: headers up to the empty line */
    for (;;) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) { lerr_set(err, errlen, "pkg.pgp.incomplete", NULL); return -1; }
        size_t l = (size_t)(nl - p);
        if (l && p[l - 1] == '\r') l--;
        p = nl + 1;
        if (!l) break;
    }
    /* text: up to the signature's armor */
    char *text = malloc((size_t)(end - p) + 2), *canon = malloc((size_t)(end - p) * 2 + 2);
    if (!text || !canon) { free(text); free(canon); lerr_set(err, errlen, "sys.outOfMemory", NULL); return -1; }
    size_t tl = 0, cl = 0;
    const char *sig = NULL;
    int first = 1;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *le = nl ? nl : end;
        size_t l = (size_t)(le - p);
        if (l >= sizeof sighead - 1 && !memcmp(p, sighead, sizeof sighead - 1)) { sig = p; break; }
        const char *s = p;
        if (l >= 2 && s[0] == '-' && s[1] == ' ') { s += 2; l -= 2; }
        else if (l && s[0] == '-') { free(text); free(canon); lerr_set(err, errlen, "pkg.pgp.unescapedDash", NULL); return -1; }
        while (l && (s[l - 1] == ' ' || s[l - 1] == '\t' || s[l - 1] == '\r')) l--;
        if (!first) { canon[cl++] = '\r'; canon[cl++] = '\n'; }
        first = 0;
        memcpy(canon + cl, s, l); cl += l;
        memcpy(text + tl, s, l); tl += l;
        text[tl++] = '\n';
        if (!nl) break;
        p = nl + 1;
    }
    if (!sig) { free(text); free(canon); lerr_set(err, errlen, "pkg.pgp.noSignature", NULL); return -1; }
    /* signature armor; after END there can only be whitespace */
    const char *endmark = NULL;
    for (const char *q = sig; q + 27 <= end; q++)
        if (!memcmp(q, "-----END PGP SIGNATURE-----", 27)) { endmark = q + 27; break; }
    if (!endmark) { free(text); free(canon); lerr_set(err, errlen, "pkg.pgp.signatureIncomplete", NULL); return -1; }
    for (const char *q = endmark; q < end; q++)
        if (*q != '\n' && *q != '\r' && *q != ' ' && *q != '\t') { free(text); free(canon); lerr_set(err, errlen, "pkg.pgp.trailingData", NULL); return -1; }
    uint8_t *raw;
    long rawlen = dearmor(sig, (size_t)(endmark - sig), &raw);
    if (rawlen < 0) { free(text); free(canon); lerr_set(err, errlen, "pkg.pgp.badEncoding", NULL); return -1; }

    int good = verify_packets(kr, raw, (size_t)rawlen, now, text, tl, canon, cl, err, errlen, clear_who);
    free(raw);
    free(canon);
    if (good <= 0) { free(text); return good; }
    *body = text;
    *body_len = tl;
    return good;
}

int pgp_sigs_only(const char *sig, size_t len) {
    uint8_t *raw = NULL;
    long rawlen;
    if (len >= 5 && !memcmp(sig, "-----", 5)) {
        static const char head[] = "-----BEGIN PGP SIGNATURE-----", tail[] = "-----END PGP SIGNATURE-----";
        if (len < sizeof head - 1 || memcmp(sig, head, sizeof head - 1)) return 0;
        const char *e = NULL;
        for (size_t i = 0; i + sizeof tail - 1 <= len; i++) if (!memcmp(sig + i, tail, sizeof tail - 1)) { e = sig + i + sizeof tail - 1; break; }
        if (!e) return 0;
        for (const char *q = e; q < sig + len; q++) if (*q != '\n' && *q != '\r' && *q != ' ' && *q != '\t') return 0;
        rawlen = dearmor(sig, (size_t)(e - sig), &raw);
    } else {
        raw = len ? malloc(len) : NULL;
        rawlen = raw ? (long)len : -1;
        if (raw) memcpy(raw, sig, len);
    }
    if (rawlen <= 0) { free(raw); return 0; }
    size_t pos = 0;
    Pkt pk;
    int r, n = 0, ok = 1;
    while ((r = next_packet(raw, (size_t)rawlen, &pos, &pk)) > 0) { if (pk.tag != 2) ok = 0; n++; }
    ok = ok && r == 0 && n > 0 && pos == (size_t)rawlen;
    free(raw);
    return ok;
}

int pgp_verify_detached(const PgpKeyring *kr, const char *data, size_t len, const char *sig, size_t siglen, int64_t now,
                        char *err, size_t errlen) {
    return pgp_verify_detached_who(kr, data, len, sig, siglen, now, err, errlen, NULL);
}

int pgp_verify_detached_who(const PgpKeyring *kr, const char *data, size_t len, const char *sig, size_t siglen, int64_t now,
                            char *err, size_t errlen, char *who) {
    err[0] = 0;
    if (who) who[0] = 0;
    uint8_t *raw = NULL;
    long rawlen;
    if (siglen >= 5 && !memcmp(sig, "-----", 5)) {
        static const char head[] = "-----BEGIN PGP SIGNATURE-----";
        if (siglen < sizeof head - 1 || memcmp(sig, head, sizeof head - 1)) { lerr_set(err, errlen, "pkg.pgp.badEncoding", NULL); return -1; }
        rawlen = dearmor(sig, siglen, &raw);
    } else {
        raw = siglen ? malloc(siglen) : NULL;
        rawlen = raw ? (long)siglen : -1;
        if (raw) memcpy(raw, sig, siglen);
    }
    if (rawlen <= 0) { free(raw); lerr_set(err, errlen, "pkg.pgp.badEncoding", NULL); return -1; }
    /* a text signature is over the lines with CRLF ends (RFC 4880 5.2.1), nothing else changed */
    size_t extra = 0;
    for (size_t i = 0; i < len; i++) if (data[i] == '\n' && (!i || data[i - 1] != '\r')) extra++;
    char *canon = malloc(len + extra + 1);
    if (!canon) { free(raw); lerr_set(err, errlen, "sys.outOfMemory", NULL); return -1; }
    size_t cl = 0;
    for (size_t i = 0; i < len; i++) {
        if (data[i] == '\n' && (!i || data[i - 1] != '\r')) canon[cl++] = '\r';
        canon[cl++] = data[i];
    }
    int good = verify_packets(kr, raw, (size_t)rawlen, now, data, len, canon, cl, err, errlen, who);
    free(raw);
    free(canon);
    return good;
}

int pgp_keyring_pin(PgpKeyring *kr, const char *const *fprs, int nfprs) {
    int keep = 0, kept = 0, w = 0;
    for (int i = 0; i < kr->n; i++) {
        PgpKey *k = &kr->keys[i];
        if (k->primary) {
            char hex[41];
            hex_fpr(k->fpr, hex);
            keep = 0;
            for (int j = 0; j < nfprs && !keep; j++) keep = fprs[j] && !strcasecmp(fprs[j], hex);
            kept += keep;
        }
        if (keep) kr->keys[w++] = *k;
    }
    kr->n = w;
    return kept;
}
