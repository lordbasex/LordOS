/* luks2.c — LUKS2 headers (see luks2.h). Written from the LUKS2 On-Disk Format Specification 1.1
 * and checked both ways against Debian's cryptsetup (tests/luks2_cryptsetup.sh). */
#include "luks2.h"
#include "kdfgate.h"
#include "smem.h"
#include "vcrypto.h"
#include "vjson.h"
#include "monocypher.h"
#include "../pkg/crypto.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define BIN      4096u                         /* binary part of a header copy */
#define SECTOR   512u
#define ALIGN    4096u
#define STRIPES  L2_STRIPES
#define AF_LEN   (L2_VK_LEN * STRIPES)         /* 256000: a whole number of sectors */
#define AREA_LEN ((AF_LEN + ALIGN - 1) / ALIGN * ALIGN)       /* 258048 */
#define HSIZE    16384u                        /* header copies we create */
#define KSIZE_MAX (128u << 20)
#define SALT     32
#define JSON_TOKENS 8192                       /* a header with 32 full slots and tokens uses under 2000 */
#define JSON_DEPTH  16
#define JSON_KEYS   64                         /* members of one object */
#define CIPHER   "aes-xts-plain64"

/* offsets in the binary part */
enum { O_MAGIC = 0, O_VERSION = 6, O_HSIZE = 8, O_SEQ = 16, O_LABEL = 24, O_ALG = 72, O_SALT = 104, O_UUID = 168, O_SUBSYS = 208, O_OFF = 256, O_CSUM = 448 };
static const uint8_t MAGIC[2][6] = { { 'L', 'U', 'K', 'S', 0xba, 0xbe }, { 'S', 'K', 'U', 'L', 0xba, 0xbe } };

typedef struct {
    int used, usable, type, prio, argon2, hash, af_hash;
    int token;                                 /* its systemd-fido2 token (JSON token), or -1 */
    const char *why;
    uint32_t kib, passes, lanes, iters;
    uint8_t salt[SALT];
    uint64_t off, len;                         /* its area */
} Slot;

struct L2 {
    L2Io io;
    uint32_t argon_kib;
    uint8_t bin[BIN];
    uint64_t max;                              /* what its lordos-safe token says, when it can be used */
    char *json; size_t jlen;
    Vj j;                                      /* tokens over json */
    size_t hsize;
    uint64_t seq, ksize;                       /* ksize: the key slot areas together */
    Slot s[L2_MAX_SLOTS];
    uint64_t data_off, data_len;
    uint32_t sector_size;
    int d_hash; uint32_t d_iters; uint8_t d_salt[SALT], d_val[64]; size_t d_len;
    int chosen, synced;                        /* which copy was read; whether the other one says the same */
    int fresh;                                 /* a new file: it has no header yet */
};

const char *luks2_strerror(int e) {
    switch (e) {
    case LUKS2_OK: return "ok";
    case LUKS2_EIO: return "io";
    case LUKS2_ENOTLUKS: return "not-a-safe";
    case LUKS2_EDAMAGED: return "damaged";
    case LUKS2_EUNSUP: return "unsupported";
    case LUKS2_EBADKEY: return "bad-key";
    case LUKS2_ELAST: return "last-slot";
    case LUKS2_ENOSLOT: return "no-slot";
    case LUKS2_EFULL: return "full";
    case LUKS2_ECONFLICT: return "changed";
    case LUKS2_EINVAL: return "invalid";
    case LUKS2_ENOMEM: return "memory";
    }
    return "error";
}

static int fail(const char **why, const char *w, int e) { if (why) *why = w; return e; }

static uint64_t be(const uint8_t *p, int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v = v << 8 | p[i]; return v; }
static void put_be(uint8_t *p, int n, uint64_t v) { for (int i = n - 1; i >= 0; i--) { p[i] = (uint8_t)v; v >>= 8; } }

/* ================= reading and writing ================= */

static int fd_read(void *ctx, uint64_t off, void *buf, size_t len) {
    uint8_t *p = buf;
    while (len) {
        ssize_t r = pread((int)(intptr_t)ctx, p, len, (off_t)off);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        p += r; off += (uint64_t)r; len -= (size_t)r;
    }
    return 0;
}

static int fd_write(void *ctx, uint64_t off, const void *buf, size_t len) {
    const uint8_t *p = buf;
    while (len) {
        ssize_t r = pwrite((int)(intptr_t)ctx, p, len, (off_t)off);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        p += r; off += (uint64_t)r; len -= (size_t)r;
    }
    return 0;
}

static int fd_sync(void *ctx) {
    int r;
    do r = fsync((int)(intptr_t)ctx); while (r < 0 && errno == EINTR);
    return r;
}

/* Past the page cache (O_DIRECT). The descriptor's flags are the open file's, which lord-server has too and may give to root next: they are put
 * back at once. A file system may take O_DIRECT and answer from memory all the same: one that says it has none isn't asked, and what is
 * remembered is dropped first, as fsync has just left it clean */
static int fd_disk(void *ctx, uint64_t off, void *buf, size_t len) {
    const int fd = (int)(intptr_t)ctx, fl = fcntl(fd, F_GETFL);
    uint8_t *b = NULL;
    int r = 0;
#ifdef STATX_DIOALIGN
    struct statx sx;
    if (!statx(fd, "", AT_EMPTY_PATH, STATX_DIOALIGN, &sx) && (sx.stx_mask & STATX_DIOALIGN) && !sx.stx_dio_offset_align) return 1;
#endif
    if (fl < 0 || posix_memalign((void **)&b, 65536, len)) return 1;
    posix_fadvise(fd, (off_t)off, (off_t)len, POSIX_FADV_DONTNEED);
    if (fcntl(fd, F_SETFL, fl | O_DIRECT)) r = 1;
    else {
        for (size_t n = 0; n < len && !r;) {
            ssize_t k = pread(fd, b + n, len - n, (off_t)(off + n));
            if (k > 0) n += (size_t)k;
            else if (!k || errno != EINTR) r = k < 0 && (errno == EINVAL || errno == EOPNOTSUPP) ? 1 : -1;
        }
        if (fcntl(fd, F_SETFL, fl)) r = -1;
    }
    if (!r) memcpy(buf, b, len);
    free(b);
    return r;
}

/* what isn't a hole, for the file system. One that can't tell says that nothing is */
static uint64_t fd_data(void *ctx, uint64_t off, uint64_t *to) {
    const int fd = (int)(intptr_t)ctx;
    *to = UINT64_MAX;
    off_t r = lseek(fd, (off_t)off, SEEK_DATA);
    if (r < 0) return errno == ENXIO ? UINT64_MAX : off;
    off_t h = lseek(fd, r, SEEK_HOLE);
    if (h > r) *to = (uint64_t)h;
    return (uint64_t)r;
}

int luks2_io_fd(L2Io *io, int fd) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0) return LUKS2_EINVAL;
    *io = (L2Io){ .ctx = (void *)(intptr_t)fd, .read = fd_read, .write = fd_write, .sync = fd_sync, .disk = fd_disk, .data = fd_data, .size = (uint64_t)st.st_size };
    return LUKS2_OK;
}

static int in_file(const L2Io *io, uint64_t off, uint64_t len) { return off <= io->size && len <= io->size - off; }

/* Overwrites with zeros. What reads as zero is written too: a write that the disk didn't take leaves its zeros in memory, clean, the keys on
 * the disk, and the next sync says that all is well. Only a hole is left alone: nothing of the disk is there, and on a full one it couldn't be
 * filled. all: one that fails doesn't keep the rest from being erased */
static int zero_range(const L2Io *io, uint64_t off, uint64_t len, int all) {
    static const uint8_t zero[65536];
    const uint64_t end = off + len;
    int r = LUKS2_OK;
    while (off < end && (all || !r)) {
        uint64_t to = UINT64_MAX, at = io->data ? io->data(io->ctx, off, &to) : off;
        if (at >= end) break;
        if (at > off) off = at;
        if (to > end || to <= off) to = end;
        size_t n = to - off < sizeof zero ? (size_t)(to - off) : sizeof zero;
        if (io->write(io->ctx, off, zero, n)) r = LUKS2_EIO;
        off += n;
    }
    return r;
}

/* ================= the primitives ================= */

typedef union { Sha256 a; Sha512 b; } Hash;
static size_t h_len(int h) { return h == L2_SHA512 ? 64 : 32; }
static void h_init(int h, Hash *c) { if (h == L2_SHA512) sha512_init(&c->b); else sha256_init(&c->a); }
static void h_add(int h, Hash *c, const void *p, size_t n) { if (h == L2_SHA512) sha512_update(&c->b, p, n); else sha256_update(&c->a, p, n); }
static void h_end(int h, Hash *c, uint8_t *out) { if (h == L2_SHA512) sha512_final(&c->b, out); else sha256_final(&c->a, out); }

/* RFC 8018. The two HMAC states are kept, so an iteration costs two blocks. */
void luks2_pbkdf2(int h, const uint8_t *pass, size_t plen, const uint8_t *salt, size_t slen, uint32_t iters, uint8_t *out, size_t olen) {
    size_t hl = h_len(h), bl = 2 * hl;
    uint8_t k[128] = { 0 }, pad[128], u[64], t[64], n[4];
    Hash in, ou, c;
    if (plen > bl) { h_init(h, &c); h_add(h, &c, pass, plen); h_end(h, &c, k); }
    else if (plen) memcpy(k, pass, plen);
    for (size_t i = 0; i < bl; i++) pad[i] = k[i] ^ 0x36;
    h_init(h, &in); h_add(h, &in, pad, bl);
    for (size_t i = 0; i < bl; i++) pad[i] = k[i] ^ 0x5c;
    h_init(h, &ou); h_add(h, &ou, pad, bl);
    for (uint32_t b = 1; olen; b++) {
        put_be(n, 4, b);
        c = in; h_add(h, &c, salt, slen); h_add(h, &c, n, 4); h_end(h, &c, u);
        c = ou; h_add(h, &c, u, hl); h_end(h, &c, u);
        memcpy(t, u, hl);
        for (uint32_t i = 1; i < iters; i++) {
            c = in; h_add(h, &c, u, hl); h_end(h, &c, u);
            c = ou; h_add(h, &c, u, hl); h_end(h, &c, u);
            for (size_t x = 0; x < hl; x++) t[x] ^= u[x];
        }
        size_t m = olen < hl ? olen : hl;
        memcpy(out, t, m);
        out += m; olen -= m;
    }
    sm_wipe(k, sizeof k); sm_wipe(pad, sizeof pad); sm_wipe(u, sizeof u); sm_wipe(t, sizeof t);
    sm_wipe(&in, sizeof in); sm_wipe(&ou, sizeof ou); sm_wipe(&c, sizeof c);
}

/* IEEE 1619 with a data unit of 512 bytes, tweak = sector number (dm-crypt's plain64) */
int luks2_xts(int enc, const uint8_t *key, size_t klen, uint64_t sector, uint8_t *buf, size_t len) {
    Aes a, tw;
    if (len % SECTOR || (klen != 32 && klen != 64)) return -1;
    if (aes_init(&a, key, (int)klen * 4) || aes_init(&tw, key + klen / 2, (int)klen * 4)) return -1;
    uint8_t t[16];
    for (; len; len -= SECTOR, sector++) {
        for (int i = 0; i < 16; i++) t[i] = i < 8 ? (uint8_t)(sector >> (8 * i)) : 0;
        aes_encrypt(&tw, t, t);
        for (unsigned b = 0; b < SECTOR / 16; b++, buf += 16) {
            for (int i = 0; i < 16; i++) buf[i] ^= t[i];
            if (enc) aes_encrypt(&a, buf, buf); else aes_decrypt(&a, buf, buf);
            for (int i = 0; i < 16; i++) buf[i] ^= t[i];
            uint8_t carry = 0;                       /* t *= x in GF(2^128) */
            for (int i = 0; i < 16; i++) { uint8_t c = t[i] >> 7; t[i] = (uint8_t)(t[i] << 1 | carry); carry = c; }
            t[0] ^= (uint8_t)(0x87 & -carry);
        }
    }
    aes_wipe(&a); aes_wipe(&tw);
    sm_wipe(t, sizeof t);
    return 0;
}

/* LUKS1's anti-forensic splitter: each stripe is mixed into a block that is hashed in pieces */
static void diffuse(int h, uint8_t *b, size_t klen) {
    size_t hl = h_len(h);
    uint8_t d[64], n[4];
    Hash c;
    for (size_t o = 0, i = 0; o < klen; o += hl, i++) {
        size_t m = klen - o < hl ? klen - o : hl;
        put_be(n, 4, i);
        h_init(h, &c); h_add(h, &c, n, 4); h_add(h, &c, b + o, m); h_end(h, &c, d);
        memcpy(b + o, d, m);
    }
    sm_wipe(d, sizeof d); sm_wipe(&c, sizeof c);
}

void luks2_af_merge(int h, const uint8_t *in, size_t klen, unsigned stripes, uint8_t *key) {
    memset(key, 0, klen);
    for (unsigned i = 0; i < stripes; i++, in += klen) {
        for (size_t k = 0; k < klen; k++) key[k] ^= in[k];
        if (i + 1 < stripes) diffuse(h, key, klen);
    }
}

int luks2_af_split(int h, const uint8_t *key, size_t klen, unsigned stripes, uint8_t *out) {
    uint8_t *d = sm_alloc(klen);
    if (!d || !stripes || vc_random(out, klen * (stripes - 1))) { sm_free(d); return -1; }
    for (unsigned i = 0; i + 1 < stripes; i++, out += klen) {
        for (size_t k = 0; k < klen; k++) d[k] ^= out[k];
        diffuse(h, d, klen);
    }
    for (size_t k = 0; k < klen; k++) out[k] = d[k] ^ key[k];
    sm_free(d);
    return 0;
}

static int argon2id(const uint8_t *pass, size_t plen, const Slot *s, uint8_t out[L2_VK_LEN]) {
    if (kdf_enter(s->kib, s->passes)) return LUKS2_ENOMEM;      /* no room for it now (kdfgate.h) */
    void *work = sm_alloc((size_t)s->kib * 1024);
    if (!work) { kdf_leave(); return LUKS2_ENOMEM; }
    crypto_argon2_config cfg = { .algorithm = CRYPTO_ARGON2_ID, .nb_blocks = s->kib, .nb_passes = s->passes, .nb_lanes = s->lanes };
    crypto_argon2_inputs in = { .pass = pass, .salt = s->salt, .pass_size = (uint32_t)plen, .salt_size = SALT };
    crypto_argon2(out, L2_VK_LEN, work, cfg, in, crypto_argon2_no_extras);
    sm_free(work);                             /* wiped */
    kdf_leave();
    return LUKS2_OK;
}

/* the key that encrypts a slot's area */
static int slot_key(const Slot *s, const uint8_t *pass, size_t plen, uint8_t out[L2_VK_LEN]) {
    if (s->argon2) return argon2id(pass, plen, s, out);
    luks2_pbkdf2(s->hash, pass, plen, s->salt, SALT, s->iters, out, L2_VK_LEN);
    return LUKS2_OK;
}

/* ================= JSON ================= */

/* Bounds the text before vjson allocates anything for it: tokens and depth. */
static int json_bounded(const char *s, size_t n) {
    int str = 0, depth = 0;
    size_t toks = 1;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (str) { if (c == '\\') i++; else if (c == '"') str = 0; continue; }
        if (c == '"') str = 1;
        else if (c == '{' || c == '[') { toks++; if (++depth > JSON_DEPTH) return 0; }
        else if (c == '}' || c == ']') depth--;
        else if (c == ',' || c == ':') toks++;
        if (toks > JSON_TOKENS) return 0;
    }
    return 1;
}

/* No object repeats a key, or writes one with escapes: two readers could take different ones. */
static int keys_ok(const Vj *j) {
    for (int o = 0; o < j->n; o++) {
        if (j->t[o].type != VJ_OBJ) continue;
        if (j->t[o].count > JSON_KEYS) return 0;
        for (int k = o + 1; k < j->t[o].next; k = j->t[k + 1].next) {
            size_t n = j->t[k].end - j->t[k].start;
            if (memchr(j->s + j->t[k].start, '\\', n)) return 0;
            for (int q = o + 1; q < k; q = j->t[q + 1].next)
                if (j->t[q].end - j->t[q].start == n && !memcmp(j->s + j->t[q].start, j->s + j->t[k].start, n)) return 0;
        }
    }
    return 1;
}

static int is(const Vj *j, int tok, const char *s) {        /* the string token is exactly s */
    size_t n = strlen(s);
    return vj_type(j, tok) == VJ_STR && j->t[tok].end - j->t[tok].start == n && !memcmp(j->s + j->t[tok].start, s, n);
}

static int get(const Vj *j, int obj, const char *key, int type) {    /* member of that type (0: any), or -1 */
    if (vj_type(j, obj) != VJ_OBJ) return -1;
    for (int k = obj + 1; k < j->t[obj].next; k = j->t[k + 1].next)
        if (is(j, k, key)) return !type || j->t[k + 1].type == type ? k + 1 : -1;
    return -1;
}

static int has(const Vj *j, int obj, const char *key) { return get(j, obj, key, 0) >= 0; }

/* A decimal number, nothing else in it. 0 on success */
static int num(const Vj *j, int tok, uint64_t max, uint64_t *v) {
    if (tok < 0) return -1;
    const char *p = j->s + j->t[tok].start, *e = j->s + j->t[tok].end;
    if (p == e || (*p == '0' && e - p > 1)) return -1;
    for (*v = 0; p < e; p++) {
        if (*p < '0' || *p > '9' || *v > (UINT64_MAX - 9) / 10) return -1;
        *v = *v * 10 + (uint64_t)(*p - '0');
    }
    return *v > max ? -1 : 0;
}

static int hash_of(const Vj *j, int tok) { return is(j, tok, "sha256") ? L2_SHA256 : is(j, tok, "sha512") ? L2_SHA512 : 0; }

/* Base64 (standard alphabet, padded) into a buffer of fixed size: the length, or -1 */
static long b64(const Vj *j, int tok, uint8_t *out, size_t cap) {
    if (vj_type(j, tok) != VJ_STR) return -1;
    size_t n = j->t[tok].end - j->t[tok].start, k = 0;
    if (!n || n > 2 * (cap / 3 + 2) * 4) return -1;          /* what is decoded stays small; twice, for "\\/" */
    char *d = vj_str(j, tok);                                /* "\/" is legal in JSON */
    if (!d) return -1;
    const char *s = d;
    n = strlen(d);
    while (n && k < 2 && s[n - 1] == '=') { n--; k++; }
    int ok = n && (n + k) % 4 == 0;
    for (size_t i = 0; ok && i < n; i++)
        ok = (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '+' || s[i] == '/';
    size_t len = 0;
    uint8_t *b = ok ? b64_decode(s, n, &len) : NULL;
    long r = b && len <= cap ? (long)len : -1;
    if (r > 0) memcpy(out, b, len);
    sm_free(b); sm_free(d);
    return r;
}

/* ================= the header's content ================= */

#define BAD(w)   return fail(why, (w), LUKS2_EDAMAGED)
#define UNSUP(w) return fail(why, (w), LUKS2_EUNSUP)

static int slot_no(const L2 *l, int tok) {                    /* a string that names an existing slot */
    uint64_t v;
    if (vj_type(&l->j, tok) != VJ_STR || num(&l->j, tok, L2_MAX_SLOTS - 1, &v) || !l->s[v].used) return -1;
    return (int)v;
}

static int parse_slot(L2 *l, int o, const char **why) {
    const Vj *j = &l->j;
    uint64_t v, key, area_key, stripes;
    if (vj_type(j, o) != VJ_OBJ || num(j, o - 1, L2_MAX_SLOTS - 1, &v)) BAD("slot");
    Slot *s = &l->s[v];
    int kdf = get(j, o, "kdf", VJ_OBJ), af = get(j, o, "af", VJ_OBJ), area = get(j, o, "area", VJ_OBJ), t;
    s->used = s->usable = 1;
    s->token = -1;
    s->type = L2S_PASSWORD;
    s->prio = 1;
    if ((t = get(j, o, "type", VJ_STR)) < 0) BAD("slot");
    if (!is(j, t, "luks2")) UNSUP(is(j, t, "reencrypt") ? "reencrypt" : "slot-type");
    if (num(j, get(j, o, "key_size", VJ_NUM), 1u << 20, &key) || kdf < 0 || af < 0 || area < 0) BAD("slot");
    if (key != L2_VK_LEN) UNSUP("key-size");
    if (has(j, o, "priority")) { if (num(j, get(j, o, "priority", VJ_NUM), 2, &v)) BAD("slot"); s->prio = (int)v; }

    /* where it is: checked against the others in parse_json */
    if (get(j, area, "type", VJ_STR) < 0 || get(j, area, "encryption", VJ_STR) < 0 ||
        num(j, get(j, area, "offset", VJ_STR), UINT64_MAX, &s->off) || num(j, get(j, area, "size", VJ_STR), KSIZE_MAX, &s->len) ||
        num(j, get(j, area, "key_size", VJ_NUM), 1u << 20, &area_key)) BAD("slot-area");
    if (!is(j, get(j, area, "type", VJ_STR), "raw")) UNSUP("slot-area");
    if (!is(j, get(j, area, "encryption", VJ_STR), CIPHER) || area_key != L2_VK_LEN) { s->usable = 0; s->why = "slot-cipher"; }
    if (s->len < AF_LEN || s->len % ALIGN || s->off % ALIGN) BAD("slot-area");

    if (!is(j, get(j, af, "type", VJ_STR), "luks1") || get(j, af, "hash", VJ_STR) < 0 ||
        num(j, get(j, af, "stripes", VJ_NUM), STRIPES, &stripes) || stripes != STRIPES) BAD("slot-af");
    if (!(s->af_hash = hash_of(j, get(j, af, "hash", VJ_STR)))) { s->usable = 0; s->why = "hash"; }

    t = get(j, kdf, "type", VJ_STR);
    if (t < 0 || b64(j, get(j, kdf, "salt", VJ_STR), s->salt, SALT) != SALT) BAD("slot-kdf");
    if (is(j, t, "pbkdf2")) {
        if (get(j, kdf, "hash", VJ_STR) < 0 || num(j, get(j, kdf, "iterations", VJ_NUM), UINT32_MAX, &v) || !v) BAD("slot-kdf");
        s->iters = (uint32_t)v;
        if (!(s->hash = hash_of(j, get(j, kdf, "hash", VJ_STR)))) { s->usable = 0; s->why = "hash"; }
        if (v > L2_PBKDF2_MAX) { s->usable = 0; s->why = "kdf-time"; }
    } else if (is(j, t, "argon2id") || is(j, t, "argon2i")) {
        uint64_t kib, passes, lanes;
        if (num(j, get(j, kdf, "memory", VJ_NUM), UINT32_MAX, &kib) || num(j, get(j, kdf, "time", VJ_NUM), UINT32_MAX, &passes) ||
            num(j, get(j, kdf, "cpus", VJ_NUM), UINT32_MAX, &lanes) || !passes || !lanes || kib / 8 < lanes) BAD("slot-kdf");
        s->argon2 = 1;
        s->kib = (uint32_t)kib; s->passes = (uint32_t)passes; s->lanes = (uint32_t)lanes;
        if (is(j, t, "argon2i") || lanes > 16) { s->usable = 0; s->why = "kdf"; }
        else if (kib > l->argon_kib) { s->usable = 0; s->why = "kdf-memory"; }
        else if (kib * passes > L2_ARGON_WORK_MAX) { s->usable = 0; s->why = "kdf-time"; }
    } else { s->usable = 0; s->why = "kdf"; }
    return LUKS2_OK;
}

static int parse_token(L2 *l, int o, const char **why) {
    const Vj *j = &l->j;
    uint64_t v;
    int t = get(j, o, "type", VJ_STR), ks = get(j, o, "keyslots", VJ_ARR);
    if (vj_type(j, o) != VJ_OBJ || num(j, o - 1, UINT32_MAX, &v) || t < 0 || ks < 0) BAD("token");
    if (is(j, t, "lordos-safe") && !l->max && !num(j, get(j, o, "max", VJ_STR), L2_GROW_MAX, &v) && !(v % 4096)) l->max = v;
    int type = is(j, t, "systemd-fido2") ? L2S_FIDO2 : is(j, t, "systemd-recovery") ? L2S_RECOVERY : L2S_OTHER;
    for (int k = ks + 1; k < j->t[ks].next; k = j->t[k].next) {
        int n = slot_no(l, k);
        if (n < 0) BAD("token");
        Slot *s = &l->s[n];
        if (type == L2S_FIDO2 && s->token < 0) s->token = o;
        if (s->type == L2S_PASSWORD || s->type == L2S_OTHER) s->type = type;     /* one we know wins */
    }
    return LUKS2_OK;
}

static int parse_segment(L2 *l, int segs, const char **why) {
    const Vj *j = &l->j;
    uint64_t v, len;
    if (j->t[segs].count < 1) BAD("segment");
    if (j->t[segs].count > 1) UNSUP("segments");
    int o = segs + 2, size = get(j, o, "size", VJ_STR), t = get(j, o, "type", VJ_STR);
    if (vj_type(j, o) != VJ_OBJ || num(j, o - 1, UINT32_MAX, &v) || t < 0 || size < 0 ||
        num(j, get(j, o, "offset", VJ_STR), UINT64_MAX, &l->data_off)) BAD("segment");
    if (!is(j, t, "crypt")) UNSUP("segment-type");
    if (has(j, o, "integrity")) UNSUP("integrity");
    if (has(j, o, "flags")) UNSUP("segment-flags");
    if (get(j, o, "encryption", VJ_STR) < 0 || num(j, get(j, o, "iv_tweak", VJ_STR), UINT64_MAX, &v) ||
        num(j, get(j, o, "sector_size", VJ_NUM), UINT32_MAX, &len)) BAD("segment");
    if (!is(j, get(j, o, "encryption", VJ_STR), CIPHER)) UNSUP("cipher");
    if (v) UNSUP("iv-tweak");
    if (len != 512 && len != 1024 && len != 2048 && len != 4096) UNSUP("sector-size");
    l->sector_size = (uint32_t)len;
    if (!l->data_off) UNSUP("detached");
    if (l->data_off % SECTOR || l->data_off < 2 * l->hsize + l->ksize) BAD("segment");
    if (l->data_off >= l->io.size) BAD("truncated");
    len = l->io.size - l->data_off;
    if (!is(j, size, "dynamic")) {
        if (num(j, size, UINT64_MAX, &v) || !v || v % l->sector_size) BAD("segment");
        if (v > len) BAD("truncated");
        len = v;
    }
    l->data_len = len - len % l->sector_size;
    if (!l->data_len) BAD("truncated");
    return LUKS2_OK;
}

static int parse_digest(L2 *l, int digs, int seg, const char **why) {
    const Vj *j = &l->j;
    uint64_t v;
    if (j->t[digs].count < 1) BAD("digest");
    if (j->t[digs].count > 1) UNSUP("digests");               /* slots of another key, or a change under way */
    int o = digs + 2, t = get(j, o, "type", VJ_STR), ks = get(j, o, "keyslots", VJ_ARR), ss = get(j, o, "segments", VJ_ARR);
    if (vj_type(j, o) != VJ_OBJ || num(j, o - 1, UINT32_MAX, &v) || t < 0 || ks < 0 || ss < 0) BAD("digest");
    if (!is(j, t, "pbkdf2")) UNSUP("digest");
    if (get(j, o, "hash", VJ_STR) < 0 || num(j, get(j, o, "iterations", VJ_NUM), UINT32_MAX, &v) || !v ||
        b64(j, get(j, o, "salt", VJ_STR), l->d_salt, SALT) != SALT) BAD("digest");
    if (!(l->d_hash = hash_of(j, get(j, o, "hash", VJ_STR)))) UNSUP("hash");
    if (v > L2_PBKDF2_MAX) UNSUP("kdf-time");
    l->d_iters = (uint32_t)v;
    long n = b64(j, get(j, o, "digest", VJ_STR), l->d_val, sizeof l->d_val);
    if (n != 20 && n != (long)h_len(l->d_hash)) BAD("digest");
    l->d_len = (size_t)n;
    if (j->t[ss].count != 1 || vj_type(j, ss + 1) != VJ_STR || j->t[ss + 1].end - j->t[ss + 1].start != j->t[seg].end - j->t[seg].start ||
        memcmp(j->s + j->t[ss + 1].start, j->s + j->t[seg].start, j->t[seg].end - j->t[seg].start)) BAD("digest");
    int in[L2_MAX_SLOTS] = { 0 };
    for (int k = ks + 1; k < j->t[ks].next; k = j->t[k].next) {
        int sl = slot_no(l, k);
        if (sl < 0 || in[sl]) BAD("digest");
        in[sl] = 1;
    }
    for (int i = 0; i < L2_MAX_SLOTS; i++) if (l->s[i].used && !in[i]) UNSUP("unbound-slot");
    return LUKS2_OK;
}

/* Reads l->json (l->jlen bytes) into l. */
static int parse_json(L2 *l, const char **why) {
    Vj *j = &l->j;
    uint64_t v;
    int r;
    memset(l->s, 0, sizeof l->s);
    l->max = 0;
    if (l->jlen < 2 || l->json[0] != '{' || l->json[l->jlen - 1] != '}' || !json_bounded(l->json, l->jlen) ||
        vj_parse(j, l->json, l->jlen) || !keys_ok(j)) BAD("json");
    int slots = get(j, 0, "keyslots", VJ_OBJ), toks = get(j, 0, "tokens", VJ_OBJ), segs = get(j, 0, "segments", VJ_OBJ);
    int digs = get(j, 0, "digests", VJ_OBJ), cfg = get(j, 0, "config", VJ_OBJ);
    if (slots < 0 || toks < 0 || segs < 0 || digs < 0 || cfg < 0) BAD("json");

    /* what must be understood to use this at all */
    if (has(j, cfg, "requirements")) {
        int q = get(j, cfg, "requirements", VJ_OBJ);
        if (q < 0) BAD("config");
        if (has(j, q, "mandatory")) {
            int m = get(j, q, "mandatory", VJ_ARR);
            if (m < 0) BAD("config");
            if (j->t[m].count) UNSUP("requirements");
        }
    }
    if (num(j, get(j, cfg, "json_size", VJ_STR), UINT32_MAX, &v) || v != l->hsize - BIN) BAD("config");
    if (num(j, get(j, cfg, "keyslots_size", VJ_STR), KSIZE_MAX, &l->ksize) || l->ksize % ALIGN) BAD("config");

    if (j->t[slots].count > L2_MAX_SLOTS || j->t[toks].count > L2_MAX_TOKENS) BAD("json");
    for (int k = slots + 1; k < j->t[slots].next; k = j->t[k + 1].next) if ((r = parse_slot(l, k + 1, why))) return r;
    for (int k = toks + 1; k < j->t[toks].next; k = j->t[k + 1].next) if ((r = parse_token(l, k + 1, why))) return r;
    if ((r = parse_segment(l, segs, why)) || (r = parse_digest(l, digs, segs + 1, why))) return r;

    uint64_t lo = 2 * l->hsize, hi = lo + l->ksize;
    for (int a = 0; a < L2_MAX_SLOTS; a++) {
        const Slot *s = &l->s[a];
        if (!s->used) continue;
        if (s->off < lo || s->off > hi || s->len > hi - s->off) BAD("slot-area");
        for (int b = 0; b < a; b++)
            if (l->s[b].used && s->off < l->s[b].off + l->s[b].len && l->s[b].off < s->off + s->len) BAD("slot-area");
    }
    return LUKS2_OK;
}

/* ================= the two copies ================= */

enum { C_NONE, C_IO, C_BAD, C_OK };            /* no magic, can't be read, broken, checksum fine */
typedef struct { int st, luks1, alg; uint8_t *b; size_t hsize; uint64_t seq; } Copy;

static int hsize_ok(uint64_t n) { return n >= HSIZE && n <= (4u << 20) && !(n & (n - 1)); }

static void copy_checksum(const uint8_t *b, size_t hsize, uint8_t out[32]) {
    static const uint8_t zero[64];
    Sha256 c;
    sha256_init(&c);
    sha256_update(&c, b, O_CSUM);
    sha256_update(&c, zero, 64);
    sha256_update(&c, b + O_CSUM + 64, hsize - O_CSUM - 64);
    sha256_final(&c, out);
}

static void read_copy(const L2Io *io, uint64_t off, int second, Copy *c) {
    uint8_t h[BIN], sum[32];
    memset(c, 0, sizeof *c);
    if (!in_file(io, off, BIN)) return;
    if (io->read(io->ctx, off, h, BIN)) { c->st = C_IO; return; }
    if (memcmp(h, MAGIC[second], 6)) return;
    c->st = C_BAD;
    if (be(h + O_VERSION, 2) == 1) { c->luks1 = 1; return; }
    uint64_t n = be(h + O_HSIZE, 8);
    if (be(h + O_VERSION, 2) != 2 || be(h + O_OFF, 8) != off || !hsize_ok(n) || (second && off != n) || !in_file(io, off, n)) return;
    if (strncmp((char *)h + O_ALG, "sha256", 32)) { c->alg = 1; return; }
    if (!(c->b = malloc((size_t)n))) { c->st = C_IO; return; }
    if (io->read(io->ctx, off, c->b, (size_t)n)) c->st = C_IO;
    else {
        copy_checksum(c->b, (size_t)n, sum);
        if (vc_equal(sum, c->b + O_CSUM, 32) && !memcmp(c->b, h, BIN)) { c->st = C_OK; c->hsize = (size_t)n; c->seq = be(h + O_SEQ, 8); }
    }
    if (c->st != C_OK) { free(c->b); c->b = NULL; }
}

static L2 *from_copy(const L2Io *io, uint32_t kib, const Copy *c, int which) {
    L2 *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->io = *io;
    l->argon_kib = kib;
    l->hsize = c->hsize;
    l->seq = c->seq;
    l->chosen = which;
    memcpy(l->bin, c->b, BIN);
    l->jlen = strnlen((char *)c->b + BIN, c->hsize - BIN);
    if (!(l->json = malloc(l->jlen + 1))) { free(l); return NULL; }
    memcpy(l->json, c->b + BIN, l->jlen);
    l->json[l->jlen] = 0;
    return l;
}

/* after the text, the area is all zeros */
static int tail_ok(const Copy *c, size_t jlen) {
    size_t i = BIN + jlen;
    if (i >= c->hsize) return 0;
    while (i < c->hsize) if (c->b[i++]) return 0;
    return 1;
}

/* The id is the file's own text, and it leaves this library (shown, compared, kept by lord-server): only the form that every
 * tool writes, 8-4-4-4-12 hexadecimal digits and the end */
static int uuid_ok(const uint8_t *u) {
    for (int i = 0; i < 36; i++) {
        int dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? u[i] != '-' : !((u[i] >= '0' && u[i] <= '9') || (u[i] >= 'a' && u[i] <= 'f') || (u[i] >= 'A' && u[i] <= 'F'))) return 0;
    }
    return !u[36];
}

int luks2_load(const L2Io *io, uint32_t argon_kib, L2 **out, const char **why) {
    Copy c[2];
    const char *w = NULL;
    int r = LUKS2_EDAMAGED;
    *out = NULL;
    if (why) *why = NULL;
    if (!argon_kib || argon_kib > L2_ARGON_KIB_MAX) argon_kib = L2_ARGON_KIB_MAX;
    read_copy(io, 0, 0, &c[0]);
    if (c[0].luks1) return fail(why, "luks1", LUKS2_EUNSUP);
    if (c[0].st == C_OK) read_copy(io, c[0].hsize, 1, &c[1]);
    else                                       /* its size isn't known: the second copy can only be at these places */
        for (uint64_t off = HSIZE; off <= (4u << 20); off <<= 1) {
            Copy t;
            read_copy(io, off, 1, &t);
            if (off == HSIZE || t.st > c[1].st) c[1] = t;      /* only a good one (the last to be taken) has memory */
            if (c[1].st == C_OK) break;
        }
    if (c[0].st == C_NONE && c[1].st == C_NONE) return LUKS2_ENOTLUKS;
    if (c[0].st != C_OK && c[1].st != C_OK) {
        if (c[0].alg || c[1].alg) return fail(why, "checksum", LUKS2_EUNSUP);
        return c[0].st == C_IO || c[1].st == C_IO ? LUKS2_EIO : fail(why, "checksum", LUKS2_EDAMAGED);
    }
    /* the newest good one. If it is newer and outside the profile, the older one is not used instead */
    int first = c[0].st == C_OK && (c[1].st != C_OK || c[0].seq >= c[1].seq) ? 0 : 1;
    for (int i = 0; i < 2 && !*out && r == LUKS2_EDAMAGED; i++) {
        int k = i ? !first : first;
        if (c[k].st != C_OK) continue;
        L2 *l = from_copy(io, argon_kib, &c[k], k);
        if (!l) { r = LUKS2_ENOMEM; break; }
        const char *lw = NULL;
        r = tail_ok(&c[k], l->jlen) ? parse_json(l, &lw) : fail(&lw, "json", LUKS2_EDAMAGED);
        if (!r && !uuid_ok(l->bin + O_UUID)) r = fail(&lw, "uuid", LUKS2_EUNSUP);
        if (r) { if (!w || r != LUKS2_EDAMAGED) w = lw; luks2_free(l); continue; }
        l->synced = c[!k].st == C_OK && c[!k].hsize == c[k].hsize && c[!k].seq == c[k].seq &&
                    !memcmp(c[!k].b + BIN, c[k].b + BIN, c[k].hsize - BIN);
        *out = l;
    }
    free(c[0].b); free(c[1].b);
    if (r && why) *why = w;
    return r;
}

void luks2_free(L2 *l) {
    if (!l) return;
    vj_free(&l->j);
    free(l->json);
    free(l);
}

/* Writes one copy and waits for it. A cut in the middle leaves a copy whose checksum fails. */
static int write_copy(const L2 *l, int second) {
    uint8_t *b = calloc(1, l->hsize);
    if (!b) return LUKS2_ENOMEM;
    uint64_t off = second ? l->hsize : 0;
    memcpy(b, l->bin, BIN);
    memcpy(b, MAGIC[second], 6);
    put_be(b + O_VERSION, 2, 2);
    put_be(b + O_HSIZE, 8, l->hsize);
    put_be(b + O_SEQ, 8, l->seq);
    put_be(b + O_OFF, 8, off);
    memset(b + O_CSUM, 0, 64);
    int r = vc_random(b + O_SALT, 64) ? LUKS2_EIO : LUKS2_OK;    /* a new salt each time: same content, other checksum */
    memcpy(b + BIN, l->json, l->jlen);
    copy_checksum(b, l->hsize, b + O_CSUM);
    if (!r && (l->io.write(l->io.ctx, off, b, l->hsize) || l->io.sync(l->io.ctx))) r = LUKS2_EIO;
    free(b);
    return r;
}

/* ---- which copies the disk has ---- */

/* What is read may be only in the computer's memory: a write that was never waited for (this program ended first), or one whose sync failed,
 * which Linux remembers as written. So the disk itself is asked, after a sync */
enum { D_NOWAY, D_SAME, D_GOOD, D_BAD, D_LOST };       /* it can't be asked here; it has l; another good header; none that is good; it doesn't give what it has */
typedef struct { const uint8_t *b; size_t n; uint64_t at; } Mem;
static int mem_read(void *ctx, uint64_t off, void *buf, size_t len) {
    const Mem *m = ctx;
    if (off < m->at || off - m->at > m->n || len > m->n - (size_t)(off - m->at)) return -1;
    memcpy(buf, m->b + (off - m->at), len);
    return 0;
}
static int is_l(const L2 *l, const Copy *c) {
    return c->st == C_OK && c->seq == l->seq && c->hsize == l->hsize && !memcmp(c->b + BIN, l->json, l->jlen + 1) && !memcmp(c->b + O_UUID, l->bin + O_UUID, 40);
}
static int disk_has(const L2 *l, int second) {
    uint64_t off = second ? l->hsize : 0;
    uint8_t *b = l->io.disk ? malloc(l->hsize) : NULL;
    if (!b) return D_NOWAY;
    int r = l->io.disk(l->io.ctx, off, b, l->hsize);
    if (!r) {
        Mem m = { b, l->hsize, off };
        L2Io io = { .ctx = &m, .read = mem_read, .size = l->io.size };
        Copy c;
        read_copy(&io, off, second, &c);
        /* (a good one of another size isn't all here: it counts as one that is) */
        r = is_l(l, &c) ? D_SAME : c.st == C_OK || c.st == C_IO ? D_GOOD : D_BAD;
        free(c.b);
    } else r = r < 0 ? D_LOST : D_NOWAY;
    free(b);
    return r;
}

/* The bytes a copy has now, given again and waited for: only where the disk can't be asked. It must still be the one that was read as l: a page
 * of it may have been dropped, and read again from a disk that has something else */
static int rewrite(const L2 *l, int second) {
    Copy c;
    uint64_t off = second ? l->hsize : 0;
    read_copy(&l->io, off, second, &c);
    int r = !is_l(l, &c) || l->io.write(l->io.ctx, off, c.b, c.hsize) || l->io.sync(l->io.ctx) ? LUKS2_EIO : LUKS2_OK;
    free(c.b);
    return r;
}

/* A disk that doesn't take it keeps what it had there, which may be the header before this one: it is never cleared. */
static int write_twice(const L2 *l, int second) {
    int r = write_copy(l, second);
    return r == LUKS2_EIO ? write_copy(l, second) : r;    /* what a failed sync left behind is only written if it is given again */
}

/* ================= changes ================= */

/* The header that is in the file now, which must be the one that was read into l */
static int as_read(const L2 *l, L2 **now) {
    int r = luks2_load(&l->io, l->argon_kib, now, NULL);
    if (r) return r == LUKS2_EIO || r == LUKS2_ENOMEM ? r : LUKS2_ECONFLICT;
    if ((*now)->seq == l->seq && (*now)->hsize == l->hsize && (*now)->jlen == l->jlen && !memcmp((*now)->json, l->json, l->jlen) && !memcmp((*now)->bin + O_UUID, l->bin + O_UUID, 40)) return LUKS2_OK;
    luks2_free(*now);
    *now = NULL;
    return LUKS2_ECONFLICT;
}

/* Is it still? Asked right before each thing that is written after the work of a key: a second of it or more, in which another program may have changed the
 * file. A new file has no header yet. (Between this look and the write there is nothing but the lock, which who opened the file has: safe.c hold_file.) */
static int look(const L2 *l) {
    L2 *now = NULL;
    int r = l->fresh ? LUKS2_OK : as_read(l, &now);
    luks2_free(now);
    return r;
}

/* THE RULE, for everything that writes a header: while one of the two copies is being written, the other is good and on the disk. What a power cut
 * leaves of the sectors being written isn't known: the old bytes, the new ones, or nothing that can be read. So a copy that may be the only
 * good one is never written, not even with the bytes it has.
 *
 * Before a change both copies are made good on the disk, so that one can be lost. After a sync the disk is asked what it has at each place. A
 * place is written only if the other one has a good header there, or if this one is known to have none: nothing is lost with it. If neither can
 * be said, because the disk doesn't give what it has, nothing is written.
 *
 * Where the disk can't be asked (some file systems), the copy that was read is written again with its own bytes, waited for, and then the other
 * one. That covers a copy that was only in memory, whatever a cut leaves half done of old and new sectors. It doesn't cover one more thing: the other
 * copy is bad, the power goes during that write, and the disk leaves a sector with neither. The other choice, to trust the sync, would lose the header
 * after any sync that failed before: a disk that does that is less rare than one that breaks sectors, and doesn't need a cut at that instant. */
static int begin(L2 *l) {
    L2 *now;
    int r = as_read(l, &now);
    if (r) return r;
    const int a = now->chosen, b = !a;
    {
        int has[2] = { D_NOWAY, D_NOWAY };
        if (l->io.disk && l->io.sync(l->io.ctx)) r = LUKS2_EIO;
        else if (l->io.disk) for (int i = 0; i < 2; i++) has[i] = disk_has(now, i);
        if (r) { /* nothing was written */ }
        else if (has[0] == D_NOWAY || has[1] == D_NOWAY) {
            if (!(r = rewrite(now, a))) r = !now->synced ? write_twice(now, b) : rewrite(now, b) ? write_copy(now, b) : LUKS2_OK;
        } else for (int n = 0; n < 2 && !r && (has[a] != D_SAME || has[b] != D_SAME); n++) {
            int i = -1;
            for (int k = 0; k < 2 && i < 0; k++) {
                const int p = k ? b : a, o = !p;
                if (has[p] != D_SAME && (has[p] == D_BAD || has[o] == D_SAME || has[o] == D_GOOD)) i = p;
            }
            r = i < 0 ? LUKS2_EIO : write_twice(now, i);
            if (!r) has[i] = D_SAME;
        }
        l->synced = !r;
    }
    luks2_free(now);
    return r;
}

int luks2_repair(L2 *l) { return begin(l); }

/* Makes `text` the header, after begin() (or in a new file): checked with the same reader first, then one copy after the other. Once the
 * first is on the disk the change is made, with the second or without it (l->synced says so, and the next begin() writes it). Until then the
 * second is the old header, on the disk, and nothing here writes it: if the first can't be written it is put back as it was, so that what is
 * read next is what the disk has. A header that another program changed meanwhile is left as it is (look). */
static int commit(L2 *l, VjB *text) {
    if (text->oom) return LUKS2_ENOMEM;
    if (text->n >= l->hsize - BIN) return LUKS2_EFULL;
    if (l->seq == UINT64_MAX) return LUKS2_EINVAL;
    L2 *n = calloc(1, sizeof *n);
    if (!n) return LUKS2_ENOMEM;
    *n = *l;
    n->j = (Vj){ 0 };
    n->jlen = text->n;
    n->seq = l->seq + 1;
    int r = (n->json = malloc(text->n + 1)) ? LUKS2_OK : LUKS2_ENOMEM;
    if (!r) { memcpy(n->json, text->p, text->n + 1); r = parse_json(n, NULL); }
    if (!r) r = look(l);
    n->fresh = 0;
    if (r) { luks2_free(n); return r; }                      /* nothing was written */
    r = write_copy(n, 0);
    if (r == LUKS2_EIO && (r = write_copy(n, 0))) r = l->synced && !write_copy(l, 0) ? LUKS2_EIO : LUKS2_EUNSURE;
    if (!r) { L2 t = *l; *l = *n; *n = t; l->chosen = 0; l->synced = !write_twice(l, 1); }
    luks2_free(n);
    return r;
}

static void raw(VjB *b, const Vj *j, int tok) {              /* a value as it was written */
    int q = j->t[tok].type == VJ_STR;
    vb_rawn(b, j->s + j->t[tok].start - q, j->t[tok].end - j->t[tok].start + (size_t)(2 * q));
}
static void raw_key(VjB *b, const Vj *j, int k) { vb_sep(b); raw(b, j, k); vb_raw(b, ":"); }

static void vb_slot(VjB *b, int slot) { char n[12]; snprintf(n, sizeof n, "%d", slot); vb_sep(b); vb_str(b, n); }

/* An object with a `keyslots` list, without slot `drop` and with slot `add` (-1: none). */
static void with_slots(VjB *b, const Vj *j, int o, int drop, int add) {
    uint64_t v;
    vb_open(b, '{');
    for (int k = o + 1; k < j->t[o].next; k = j->t[k + 1].next) {
        raw_key(b, j, k);
        if (!is(j, k, "keyslots")) { raw(b, j, k + 1); continue; }
        vb_open(b, '[');
        for (int e = k + 2; e < j->t[k + 1].next; e = j->t[e].next)
            if (num(j, e, L2_MAX_SLOTS, &v) || (int)v != drop) { vb_sep(b); raw(b, j, e); }
        if (add >= 0) vb_slot(b, add);
        vb_close(b, ']');
    }
    vb_close(b, '}');
}

/* The header's text with a slot less or a slot more (and its token). What we don't know is copied as it was. */
static void rebuild(VjB *b, const L2 *l, int drop, int add, const char *slot, const char *token) {
    const Vj *j = &l->j;
    uint64_t v;
    vb_open(b, '{');
    for (int k = 1; k < j->t[0].next; k = j->t[k + 1].next) {
        int o = k + 1, slots = is(j, k, "keyslots"), toks = is(j, k, "tokens"), digs = is(j, k, "digests");
        raw_key(b, j, k);
        if (!slots && !toks && !digs) { raw(b, j, o); continue; }
        uint32_t used = 0;
        vb_open(b, '{');
        for (int m = o + 1; m < j->t[o].next; m = j->t[m + 1].next) {
            if (slots && !num(j, m, L2_MAX_SLOTS, &v) && (int)v == drop) continue;
            if (toks) {
                int ks = get(j, m + 1, "keyslots", VJ_ARR), named = 0;
                if (!num(j, m, L2_MAX_TOKENS - 1, &v)) used |= 1u << v;
                for (int e = ks + 1; e < j->t[ks].next; e = j->t[e].next) if (!num(j, e, L2_MAX_SLOTS, &v) && (int)v == drop) named++;
                if (named && named == j->t[ks].count) continue;          /* it was only for that slot */
            }
            raw_key(b, j, m);
            if (slots) raw(b, j, m + 1); else with_slots(b, j, m + 1, drop, digs ? add : -1);
        }
        if (slots && slot) { vb_slot(b, add); vb_raw(b, ":"); vb_raw(b, slot); }
        if (toks && token) {
            int t = 0;
            while (t < L2_MAX_TOKENS - 1 && used >> t & 1) t++;          /* there is a free one: see luks2_add */
            vb_slot(b, t); vb_raw(b, ":"); vb_raw(b, token);
        }
        vb_close(b, '}');
    }
    vb_close(b, '}');
}

/* The first hole where an area fits, or 0. */
static uint64_t find_area(const L2 *l) {
    uint64_t at = 2 * l->hsize, end = at + l->ksize;
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < L2_MAX_SLOTS; i++) {
            const Slot *s = &l->s[i];
            if (s->used && at < s->off + s->len && s->off < at + AREA_LEN) { at = s->off + s->len; again = 1; }
        }
    }
    return at + AREA_LEN <= end ? at : 0;
}

/* Clears every byte of the slot areas that no slot uses: the slot just removed, and what a cut in an
 * earlier change left there. */
static int scrub(const L2 *l) {
    uint64_t at = 2 * l->hsize, end = at + l->ksize;
    int r = look(l);                                         /* one that was added meanwhile isn't erased for not being ours */
    while (!r && at < end) {
        uint64_t next = end, skip = end;
        for (int i = 0; i < L2_MAX_SLOTS; i++)
            if (l->s[i].used && l->s[i].off >= at && l->s[i].off < next) { next = l->s[i].off; skip = next + l->s[i].len; }
        r = zero_range(&l->io, at, next - at, 0);
        at = skip;
    }
    if (!r && l->io.sync(l->io.ctx)) r = LUKS2_EIO;
    return r;
}

static void b64_ks(VjB *b, const char *k, const uint8_t *p, size_t n) {
    char *t = b64_encode(p, n);
    if (!t) b->oom = 1; else vb_ks(b, k, t);
    sm_free(t);
}

static void slot_json(VjB *b, const Slot *s) {
    char t[24];
    vb_open(b, '{');
    vb_ks(b, "type", "luks2");
    vb_ki(b, "key_size", L2_VK_LEN);
    vb_key(b, "af"); vb_open(b, '{');
    vb_ks(b, "type", "luks1"); vb_ki(b, "stripes", STRIPES); vb_ks(b, "hash", s->af_hash == L2_SHA512 ? "sha512" : "sha256");
    vb_close(b, '}');
    vb_key(b, "area"); vb_open(b, '{');
    vb_ks(b, "type", "raw");
    snprintf(t, sizeof t, "%llu", (unsigned long long)s->off); vb_ks(b, "offset", t);
    snprintf(t, sizeof t, "%llu", (unsigned long long)s->len); vb_ks(b, "size", t);
    vb_ks(b, "encryption", CIPHER); vb_ki(b, "key_size", L2_VK_LEN);
    vb_close(b, '}');
    vb_key(b, "kdf"); vb_open(b, '{');
    if (s->argon2) { vb_ks(b, "type", "argon2id"); vb_ki(b, "time", s->passes); vb_ki(b, "memory", s->kib); vb_ki(b, "cpus", s->lanes); }
    else { vb_ks(b, "type", "pbkdf2"); vb_ks(b, "hash", s->hash == L2_SHA512 ? "sha512" : "sha256"); vb_ki(b, "iterations", s->iters); }
    b64_ks(b, "salt", s->salt, SALT);
    vb_close(b, '}');
    vb_close(b, '}');
}

static void token_json(VjB *b, const L2Key *k, int slot) {
    vb_open(b, '{');
    vb_ks(b, "type", k->kind == L2K_FIDO2 ? "systemd-fido2" : "systemd-recovery");
    vb_key(b, "keyslots"); vb_open(b, '['); vb_slot(b, slot); vb_close(b, ']');
    if (k->kind == L2K_FIDO2) {
        const L2Fido *f = k->fido;
        b64_ks(b, "fido2-credential", f->cred, f->cred_len);
        b64_ks(b, "fido2-salt", f->salt, f->salt_len);
        vb_ks(b, "fido2-rp", f->rp);
        vb_kb(b, "fido2-clientPin-required", f->pin > 0);
        vb_kb(b, "fido2-up-required", f->up > 0);
        vb_kb(b, "fido2-uv-required", f->uv > 0);
    }
    vb_close(b, '}');
}

/* ---- the recovery key ---- */

static const char CROCK[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ", MODHEX[] = "cbdefghijklnrtuv";

int luks2_recovery_new(char out[48]) {
    uint8_t r[40];
    int o = 0, e = vc_random(r, sizeof r);
    for (int i = 0; i < 40 && !e; i++) { if (i && i % 5 == 0) out[o++] = '-'; out[o++] = CROCK[r[i] & 31]; }
    out[o] = 0;
    sm_wipe(r, sizeof r);
    return e ? LUKS2_EIO : LUKS2_OK;
}

/* What was typed, as it was shown: our format, or systemd's (64 modhex letters in groups of 8), or
 * NULL if it is neither. In smem. */
static char *recovery_text(const char *s, size_t n) {
    char *t = sm_alloc(80), *o = sm_alloc(80);
    size_t k = 0;
    for (size_t i = 0; t && i < n; i++) {
        if (s[i] == '-' || s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r') continue;
        if (k == 64) { k = 0; break; }
        t[k++] = s[i];
    }
    int crock = k == 40, group = crock ? 5 : 8, ok = t && o && (crock || k == 64);
    size_t w = 0;
    for (size_t i = 0; ok && i < k; i++) {
        char c = t[i];
        if (crock) {
            if (c >= 'a' && c <= 'z') c = (char)(c - 32);
            c = c == 'O' ? '0' : c == 'I' || c == 'L' ? '1' : c;
        } else if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        ok = c && strchr(crock ? CROCK : MODHEX, c) != NULL;
        if (i && i % (size_t)group == 0) o[w++] = '-';
        o[w++] = c;
    }
    sm_free(t);
    if (ok) return o;
    sm_free(o);
    return NULL;
}

/* ================= opening ================= */

int luks2_check_vk(const L2 *l, const uint8_t vk[L2_VK_LEN]) {
    uint8_t d[64];
    luks2_pbkdf2(l->d_hash, vk, L2_VK_LEN, l->d_salt, SALT, l->d_iters, d, l->d_len);
    int ok = vc_equal(d, l->d_val, l->d_len);
    sm_wipe(d, sizeof d);
    return ok ? LUKS2_OK : LUKS2_EBADKEY;
}

static int try_slot(const L2 *l, const Slot *s, const uint8_t *pass, size_t plen, uint8_t vk[L2_VK_LEN]) {
    uint8_t *af = sm_alloc(AF_LEN), *key = sm_alloc(L2_VK_LEN), any = 0;
    int r = af && key ? LUKS2_OK : LUKS2_ENOMEM;
    if (!r && (!in_file(&l->io, s->off, AF_LEN) || l->io.read(l->io.ctx, s->off, af, AF_LEN))) r = LUKS2_EIO;
    if (!r) {
        for (size_t i = 0; i < AF_LEN; i++) any |= af[i];
        if (!any) r = LUKS2_EDAMAGED;          /* erased: no password could ever open it */
    }
    if (!r && !(r = slot_key(s, pass, plen, key))) {
        luks2_xts(0, key, L2_VK_LEN, 0, af, AF_LEN);
        luks2_af_merge(s->af_hash, af, L2_VK_LEN, STRIPES, vk);
        r = luks2_check_vk(l, vk);
    }
    if (r) sm_wipe(vk, L2_VK_LEN);
    sm_free(af); sm_free(key);
    return r;
}

/* May this kind of key be for this slot, when no slot was named? */
static int fits(const Slot *s, int kind) {
    if (kind == L2K_FIDO2) return s->type == L2S_FIDO2;
    if (kind == L2K_RECOVERY) return s->type == L2S_RECOVERY;
    return s->type != L2S_FIDO2 && s->prio != 0;              /* priority 0: only when it is named */
}

int luks2_open(const L2 *l, const L2Key *k, int slot, uint8_t vk[L2_VK_LEN], L2Opened *res) {
    L2Opened o = { -1, 0, 0 };
    sm_wipe(vk, L2_VK_LEN);
    if (res) *res = o;
    if (!k || !k->data || !k->len || k->len > L2_PASS_MAX || k->kind < L2K_PASSWORD || k->kind > L2K_RECOVERY) return LUKS2_EINVAL;
    if (k->kind == L2K_FIDO2 && k->len != 32) return LUKS2_EINVAL;
    if (slot < -1 || slot >= L2_MAX_SLOTS || (slot >= 0 && !l->s[slot].used)) return LUKS2_ENOSLOT;
    char *text = k->kind == L2K_FIDO2 ? b64_encode(k->data, k->len) : recovery_text(k->data, k->len);
    if (!text && k->kind != L2K_PASSWORD) return k->kind == L2K_FIDO2 ? LUKS2_ENOMEM : LUKS2_EBADKEY;

    uint64_t argon = 0, pb = 0;
    int r = LUKS2_ENOSLOT, bad = 0, io = 0, unsup = 0, broken = 0;
    for (int pass = 2; pass >= 0 && r; pass--)
        for (int i = 0; i < L2_MAX_SLOTS && r; i++) {
            const Slot *s = &l->s[i];
            if (!s->used || s->prio != pass || (slot >= 0 ? i != slot : !fits(s, k->kind))) continue;
            /* the work of all the slots together is bounded too */
            uint64_t a = s->argon2 ? (uint64_t)s->kib * s->passes : 0, p = (uint64_t)s->iters + l->d_iters;
            if (!s->usable || argon + a > L2_ARGON_WORK_OPEN || pb + p > L2_PBKDF2_OPEN) { o.skipped++; unsup = 1; continue; }
            argon += a; pb += p;
            o.tried++;
            const uint8_t *in = k->data;
            size_t n = k->len;
            if (text && (k->kind != L2K_PASSWORD || s->type == L2S_RECOVERY)) { in = (uint8_t *)text; n = strlen(text); }
            r = try_slot(l, s, in, n, vk);
            if (!r) o.slot = i;
            else if (r == LUKS2_EBADKEY) bad = 1;
            else if (r == LUKS2_EDAMAGED) broken = 1;
            else if (r == LUKS2_EIO) io = 1;
            else goto out;                     /* memory */
        }
    if (r) r = bad ? LUKS2_EBADKEY : io ? LUKS2_EIO : unsup ? LUKS2_EUNSUP : broken ? LUKS2_EDAMAGED : LUKS2_ENOSLOT;
out:
    sm_free(text);
    if (res) *res = o;
    return r;
}

/* ================= adding and removing ================= */

static int new_slot_ok(const L2Key *k, const L2Kdf *kdf) {
    if (!k || !k->data || !k->len || k->len > L2_PASS_MAX) return 0;
    if (k->kind == L2K_PASSWORD)
        return kdf && kdf->kib >= L2_NEW_KIB_MIN && kdf->kib <= L2_ARGON_KIB_MAX && kdf->passes >= L2_NEW_PASSES_MIN &&
               kdf->lanes >= 1 && kdf->lanes <= 4 && (uint64_t)kdf->kib * kdf->passes <= L2_ARGON_WORK_MAX;
    if (k->kind == L2K_RECOVERY) return 1;
    const L2Fido *f = k->fido;
    if (k->kind != L2K_FIDO2 || k->len != 32 || !f || !f->cred_len || f->cred_len > sizeof f->cred || f->salt_len != 32) return 0;
    size_t n = strnlen(f->rp, sizeof f->rp);
    if (!n || n == sizeof f->rp) return 0;
    for (size_t i = 0; i < n; i++) if (f->rp[i] <= 0x20 || f->rp[i] >= 0x7f) return 0;
    return 1;
}

/* Writes the slot's area and reads it back. */
static int write_area(const L2 *l, Slot *s, const uint8_t *pass, size_t plen, const uint8_t vk[L2_VK_LEN], uint8_t sum[32]) {
    uint8_t *af = sm_alloc(AREA_LEN), *back = sm_alloc(AREA_LEN), *key = sm_alloc(L2_VK_LEN);
    int r = af && back && key ? LUKS2_OK : LUKS2_ENOMEM;
    if (!r && vc_random(s->salt, SALT)) r = LUKS2_EIO;
    if (!r) r = slot_key(s, pass, plen, key);
    if (!r && luks2_af_split(s->af_hash, vk, L2_VK_LEN, STRIPES, af)) r = LUKS2_EIO;
    if (!r) r = look(l);                                     /* the place is still free */
    if (!r) {
        luks2_xts(1, key, L2_VK_LEN, 0, af, AF_LEN);
        if (l->io.write(l->io.ctx, s->off, af, AREA_LEN) || l->io.sync(l->io.ctx) ||
            l->io.read(l->io.ctx, s->off, back, AREA_LEN) || memcmp(af, back, AREA_LEN)) r = LUKS2_EIO;
        sha256(af, AREA_LEN, sum);
    }
    sm_free(af); sm_free(back); sm_free(key);
    return r;
}

/* Is a slot's area what was written there? Another program that was making a slot too may have taken the same place */
static int area_is(const L2 *l, uint64_t off, const uint8_t sum[32]) {
    uint8_t *b = sm_alloc(AREA_LEN), d[32];
    int ok = b && !l->io.read(l->io.ctx, off, b, AREA_LEN);
    if (ok) { sha256(b, AREA_LEN, d); ok = !memcmp(d, sum, 32); }
    sm_free(b);
    return ok;
}

static int drop_slot(L2 *l, int slot) {
    VjB b;
    vb_init(&b);
    rebuild(&b, l, slot, -1, NULL, NULL);
    int r = commit(l, &b);
    vb_free(&b);
    return r;
}

/* sum: what its area must go on being (area_is), for who takes another slot off because of this one */
static int add_slot(L2 *l, const uint8_t vk[L2_VK_LEN], const L2Key *k, const L2Kdf *kdf, int *slot, uint8_t sum[32]) {
    int n = 0;
    while (n < L2_MAX_SLOTS && l->s[n].used) n++;
    Slot s = { .af_hash = L2_SHA256, .off = find_area(l), .len = AREA_LEN };
    int full_tokens = l->j.t[get(&l->j, 0, "tokens", VJ_OBJ)].count >= L2_MAX_TOKENS;
    if (n == L2_MAX_SLOTS || !s.off || (full_tokens && k->kind != L2K_PASSWORD)) return LUKS2_EFULL;
    if (k->kind == L2K_PASSWORD) { s.argon2 = 1; s.kib = kdf->kib; s.passes = kdf->passes; s.lanes = kdf->lanes; }
    else { s.hash = s.af_hash = L2_SHA512; s.iters = L2_STRONG_ITERS; }
    char *text = k->kind == L2K_FIDO2 ? b64_encode(k->data, k->len) : k->kind == L2K_RECOVERY ? recovery_text(k->data, k->len) : NULL;
    if (!text && k->kind != L2K_PASSWORD) return k->kind == L2K_RECOVERY ? LUKS2_EINVAL : LUKS2_ENOMEM;
    int r = write_area(l, &s, text ? (uint8_t *)text : k->data, text ? strlen(text) : k->len, vk, sum);
    sm_free(text);
    VjB b, js, jt;
    vb_init(&b); vb_init(&js); vb_init(&jt);
    if (!r) {
        slot_json(&js, &s);
        if (k->kind != L2K_PASSWORD) token_json(&jt, k, n);
        if (js.oom || jt.oom) r = LUKS2_ENOMEM;
        else { rebuild(&b, l, -1, n, js.p, jt.p); r = commit(l, &b); }
    }
    vb_free(&b); vb_free(&js); vb_free(&jt);
    /* the header names it: it must still be there. One that isn't is taken off again, and nothing else was touched */
    if (!r && !area_is(l, s.off, sum)) r = drop_slot(l, n) ? LUKS2_EUNSURE : LUKS2_ECONFLICT;
    if (!r && slot) *slot = n;
    return r;
}

int luks2_add(L2 *l, const uint8_t vk[L2_VK_LEN], const L2Key *k, const L2Kdf *kdf, int *slot) {
    if (!new_slot_ok(k, kdf)) return LUKS2_EINVAL;
    int r = luks2_check_vk(l, vk);
    uint8_t sum[32];
    if (!r) r = begin(l);
    return r ? r : add_slot(l, vk, k, kdf, slot, sum);
}

int luks2_remove(L2 *l, int slot) {
    if (slot < 0 || slot >= L2_MAX_SLOTS || !l->s[slot].used) return LUKS2_ENOSLOT;
    int left = 0;
    for (int i = 0; i < L2_MAX_SLOTS; i++) left += i != slot && l->s[i].used && l->s[i].usable && l->s[i].prio;
    if (!left) return LUKS2_ELAST;
    int r = begin(l);
    if (!r) r = drop_slot(l, slot);
    if (r) return r;
    return scrub(l) ? LUKS2_ELEFT : LUKS2_OK; /* cleared only once the copy that is read has stopped naming it, on the disk */
}

int luks2_renew_recovery(L2 *l, const uint8_t vk[L2_VK_LEN], const L2Key *k, int *left) {
    int old[L2_MAX_SLOTS], n = 0, slot = -1;
    uint8_t sum[32];
    for (int i = 0; i < L2_MAX_SLOTS; i++) if (l->s[i].used && l->s[i].type == L2S_RECOVERY) old[n++] = i;
    *left = LUKS2_OK;
    int r = k->kind == L2K_RECOVERY && new_slot_ok(k, NULL) ? luks2_check_vk(l, vk) : LUKS2_EINVAL;
    if (!r) r = begin(l);
    if (!r) r = add_slot(l, vk, k, NULL, &slot, sum);
    for (int i = 0; i < n && !r; i++) {                      /* the new one first: at no moment is the file without one */
        if (!area_is(l, l->s[slot].off, sum)) { *left = LUKS2_EUNSURE; return LUKS2_EUNSURE; }
        int x = luks2_remove(l, old[i]);
        if (x && *left != LUKS2_EUNSURE) *left = x == LUKS2_ELEFT ? x : LUKS2_EUNSURE;
    }
    return r;
}

int luks2_create(const L2Io *io, uint32_t sector_size, const L2Key *k, const L2Kdf *kdf, uint8_t vk[L2_VK_LEN], L2 **out) {
    return luks2_create_growing(io, sector_size, 0, k, kdf, vk, out);
}

int luks2_create_growing(const L2Io *io, uint32_t sector_size, uint64_t max, const L2Key *k, const L2Kdf *kdf, uint8_t vk[L2_VK_LEN], L2 **out) {
    uint8_t salt[SALT], d[32], u[16];
    *out = NULL;
    sm_wipe(vk, L2_VK_LEN);
    if (!new_slot_ok(k, kdf) || (sector_size != 512 && sector_size != 4096) || io->size < L2_DATA_OFF + (uint64_t)sector_size ||
        io->size % sector_size || (max && (max % 4096 || max > L2_GROW_MAX || max < io->size - L2_DATA_OFF))) return LUKS2_EINVAL;
    L2 *l = calloc(1, sizeof *l);
    if (!l) return LUKS2_ENOMEM;
    if (vc_random(vk, L2_VK_LEN) || vc_random(salt, SALT) || vc_random(u, 16)) { luks2_free(l); sm_wipe(vk, L2_VK_LEN); return LUKS2_EIO; }
    l->io = *io;
    l->fresh = 1;
    l->argon_kib = L2_ARGON_KIB_MAX;
    l->hsize = HSIZE;
    strcpy((char *)l->bin + O_ALG, "sha256");
    u[6] = (uint8_t)((u[6] & 15) | 0x40); u[8] = (uint8_t)((u[8] & 63) | 0x80);
    char *q = (char *)l->bin + O_UUID;
    for (int i = 0; i < 16; i++) q += sprintf(q, i == 4 || i == 6 || i == 8 || i == 10 ? "-%02x" : "%02x", u[i]);
    /* the volume key is random: its digest needs no more work than that */
    luks2_pbkdf2(L2_SHA256, vk, L2_VK_LEN, salt, SALT, L2_STRONG_ITERS, d, 32);

    VjB b;
    char t[24];
    vb_init(&b);
    vb_raw(&b, "{\"keyslots\":{},\"tokens\":{");
    if (max) {
        snprintf(t, sizeof t, "%llu", (unsigned long long)max);
        vb_raw(&b, "\"0\":{\"type\":\"lordos-safe\",\"keyslots\":[],\"max\":\""); vb_raw(&b, t); vb_raw(&b, "\"}");
    }
    vb_raw(&b, "},\"segments\":{\"0\":{\"type\":\"crypt\",\"offset\":\"");
    snprintf(t, sizeof t, "%u", L2_DATA_OFF); vb_raw(&b, t);
    vb_raw(&b, "\",\"size\":\"dynamic\",\"iv_tweak\":\"0\",\"encryption\":\"" CIPHER "\",\"sector_size\":");
    vb_int(&b, sector_size);
    vb_raw(&b, "}},\"digests\":{\"0\":{\"type\":\"pbkdf2\",\"keyslots\":[],\"segments\":[\"0\"],\"hash\":\"sha256\",\"iterations\":");
    vb_int(&b, L2_STRONG_ITERS);
    b.depth = 1; b.first[1] = 0;
    b64_ks(&b, "salt", salt, SALT); b64_ks(&b, "digest", d, 32);
    vb_raw(&b, "}},\"config\":{\"json_size\":\"");
    snprintf(t, sizeof t, "%u", HSIZE - BIN); vb_raw(&b, t);
    vb_raw(&b, "\",\"keyslots_size\":\"");
    snprintf(t, sizeof t, "%u", L2_DATA_OFF - 2 * HSIZE); vb_raw(&b, t);
    vb_raw(&b, "\"}}");
    uint8_t sum[32];
    int r = b.oom || !(l->json = malloc(b.n + 1)) ? LUKS2_ENOMEM : LUKS2_OK;
    if (!r) { memcpy(l->json, b.p, b.n + 1); l->jlen = b.n; r = parse_json(l, NULL); }
    vb_free(&b);
    if (!r) r = zero_range(io, 0, L2_DATA_OFF, 0);
    if (!r) r = add_slot(l, vk, k, kdf, NULL, sum);
    if (r == LUKS2_EUNSURE || (!r && !l->synced)) r = LUKS2_EIO;    /* a new file is made whole or not at all */
    if (r) { luks2_free(l); sm_wipe(vk, L2_VK_LEN); return r; }
    *out = l;
    return LUKS2_OK;
}

int luks2_twin(const L2 *l, const L2Io *to, uint64_t max, L2 **out) {
    *out = NULL;
    if (l->data_off != L2_DATA_OFF || 2 * l->hsize + l->ksize > L2_DATA_OFF) return LUKS2_EUNSUP;
    if (to->size < L2_DATA_OFF + 4096 || to->size % 4096 || !max || max % 4096 || max > L2_GROW_MAX || max < to->size - L2_DATA_OFF) return LUKS2_EINVAL;
    const Vj *j = &l->j;
    /* its text, with our token for the new size: a number no token of it has */
    VjB b;
    char m[24], no[12];
    uint64_t v;
    uint32_t used = 0;
    vb_init(&b);
    vb_open(&b, '{');
    for (int k = 1; k < j->t[0].next; k = j->t[k + 1].next) {
        raw_key(&b, j, k);
        if (!is(j, k, "tokens")) { raw(&b, j, k + 1); continue; }
        vb_open(&b, '{');
        for (int t = k + 2; t < j->t[k + 1].next; t = j->t[t + 1].next) {
            if (is(j, get(j, t + 1, "type", VJ_STR), "lordos-safe")) continue;
            if (!num(j, t, L2_MAX_TOKENS - 1, &v)) used |= 1u << v;
            raw_key(&b, j, t); raw(&b, j, t + 1);
        }
        int n = 0;
        while (n < L2_MAX_TOKENS - 1 && used >> n & 1) n++;
        if (used >> n & 1) { vb_free(&b); return LUKS2_EFULL; }
        snprintf(no, sizeof no, "%d", n);
        vb_sep(&b); vb_str(&b, no); vb_raw(&b, ":{\"type\":\"lordos-safe\",\"keyslots\":[],\"max\":\"");
        snprintf(m, sizeof m, "%llu", (unsigned long long)max); vb_raw(&b, m); vb_raw(&b, "\"}");
        vb_close(&b, '}');
    }
    vb_close(&b, '}');
    int r = b.oom ? LUKS2_ENOMEM : b.n >= l->hsize - BIN ? LUKS2_EFULL : zero_range(to, 0, L2_DATA_OFF, 0);
    /* the slots, and only then the header that names them */
    uint8_t *p = r ? NULL : malloc(1 << 20);
    if (!r && !p) r = LUKS2_ENOMEM;
    for (uint64_t at = 2 * l->hsize, end = at + l->ksize; !r && at < end;) {
        size_t n = end - at < (1 << 20) ? (size_t)(end - at) : 1 << 20;
        if (l->io.read(l->io.ctx, at, p, n) || to->write(to->ctx, at, p, n)) r = LUKS2_EIO;
        at += n;
    }
    free(p);
    if (!r && to->sync(to->ctx)) r = LUKS2_EIO;
    L2 *n = r ? NULL : calloc(1, sizeof *n);
    if (!r && !n) r = LUKS2_ENOMEM;
    if (!r) {
        *n = *l;
        n->j = (Vj){ 0 };
        n->io = *to;
        n->jlen = b.n;
        n->seq = 1;
        n->json = malloc(b.n + 1);
        if (!n->json) r = LUKS2_ENOMEM;
        else {
            memcpy(n->json, b.p, b.n + 1);
            if (!(r = parse_json(n, NULL)) && !(r = write_copy(n, 0))) r = write_copy(n, 1);
        }
        luks2_free(n);
    }
    vb_free(&b);
    return r ? r : luks2_load(to, l->argon_kib, out, NULL);       /* read back from the file: what is given is what is there */
}

/* ================= what it says ================= */

void luks2_info(const L2 *l, L2Info *i) {
    memset(i, 0, sizeof *i);
    i->data_off = l->data_off; i->data_len = l->data_len; i->sector_size = l->sector_size; i->seq = l->seq; i->max = l->max;
    memcpy(i->uuid, l->bin + O_UUID, 36);                   /* its form was checked when it was read (uuid_ok) */
    for (int k = 0; k < L2_MAX_SLOTS; k++) i->nslots += l->s[k].used;
    i->one_copy = !l->synced;
}

int luks2_slots(const L2 *l, L2SlotInfo out[L2_MAX_SLOTS]) {
    int n = 0;
    for (int i = 0; i < L2_MAX_SLOTS; i++) {
        const Slot *s = &l->s[i];
        if (!s->used) continue;
        out[n++] = (L2SlotInfo){ i, s->type, s->usable, s->usable ? NULL : s->why, s->argon2, s->kib, s->argon2 ? s->passes : s->iters, s->lanes };
    }
    return n;
}

static int flag(const Vj *j, int o, const char *k) { int t = get(j, o, k, 0); return t < 0 ? -1 : vj_bool(j, t, -2); }

int luks2_slot_fido(const L2 *l, int slot, L2Fido *f) {
    memset(f, 0, sizeof *f);
    if (slot < 0 || slot >= L2_MAX_SLOTS || !l->s[slot].used || l->s[slot].token < 0) return LUKS2_ENOSLOT;
    const Vj *j = &l->j;
    int o = l->s[slot].token, rp = get(j, o, "fido2-rp", 0);
    long c = b64(j, get(j, o, "fido2-credential", VJ_STR), f->cred, sizeof f->cred), s = b64(j, get(j, o, "fido2-salt", VJ_STR), f->salt, sizeof f->salt);
    size_t n = rp < 0 ? 0 : vj_strbuf(j, rp, f->rp, sizeof f->rp);
    f->pin = flag(j, o, "fido2-clientPin-required"); f->up = flag(j, o, "fido2-up-required"); f->uv = flag(j, o, "fido2-uv-required");
    if (rp < 0) strcpy(f->rp, L2_FIDO_RP);
    int bad = c < 1 || s < 1 || f->pin == -2 || f->up == -2 || f->uv == -2 || (rp >= 0 && (!n || n >= sizeof f->rp - 1));
    for (size_t i = 0; i < n; i++) bad |= f->rp[i] <= 0x20 || f->rp[i] >= 0x7f;
    if (bad) { memset(f, 0, sizeof *f); return LUKS2_EDAMAGED; }
    f->cred_len = (size_t)c; f->salt_len = (size_t)s;
    return LUKS2_OK;
}
