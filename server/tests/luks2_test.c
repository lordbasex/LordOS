/* luks2_test.c — LordOS's LUKS2 headers (src/vault/luks2.c). Everything runs in memory:
 *   - known vectors: AES-XTS (IEEE 1619), PBKDF2 (RFC 7914 and hashlib), the AF merge (an independent
 *     implementation of the specification);
 *   - making, opening, adding and removing slots; the systemd tokens; what isn't ours is kept;
 *   - a header made by cryptsetup;
 *   - damaged, unsupported and hostile headers, each with the error it must give;
 *   - cuts: every change is cut at every write, with only some of the pending sectors on the disk.
 *
 * With arguments it is the tool that tests/luks2_cryptsetup.sh uses to cross it with cryptsetup:
 *   luks2-test create FILE SECTOR KIND SECRET KIB PASSES LANES     (the file exists, with its size)
 *   luks2-test open FILE KIND SECRET [SLOT]          → "slot N offset N length N sector N key HEX"
 *   luks2-test add FILE KIND SECRET NEWKIND NEWSECRET KIB PASSES LANES
 *   luks2-test remove FILE SLOT | list FILE | repair FILE
 * KIND: password, recovery, or fido2 (SECRET in hexadecimal). */
#include "vault/luks2.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"
#include "pkg/crypto.h"

#include <limits.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, total;
static void check(int ok, const char *what) { total++; if (!ok) { fails++; printf("FAIL: %s\n", what); } }
#define CHECK(c) check((c), #c)

static size_t unhex(const char *h, uint8_t *out) { size_t n = strlen(h) / 2; return hex_decode(h, out, n) ? 0 : n; }
static int eqhex(const uint8_t *b, size_t n, const char *h) { uint8_t x[512]; return strlen(h) == 2 * n && unhex(h, x) == n && !memcmp(b, x, n); }

/* ================= a disk in memory that can be cut ================= */

#define DISK ((16u << 20) + 65536)
typedef struct { uint64_t off; size_t len; uint8_t *data; } Op;           /* data NULL: a sync */
typedef struct { uint8_t *b; Op *ops; int nops, cap, record, fail_at, writes; int syncs, sync_fail; uint64_t bad_off;
    int full;                                                                /* a hole can't be filled */
    uint8_t *med, *dirty, *used; } Disk;     /* bad_off: a sector that can't be read. b is what the computer remembers (its page cache). med, with disk_apart: what
                                              * the disk has. A sync that fails leaves the pages clean and the disk as it was, and the next one says that all is
                                              * well, as Linux does. used: the blocks that aren't a hole, for m_data */
#define PG 4096u

static int m_read(void *c, uint64_t off, void *buf, size_t len) {
    Disk *d = c;
    if (off + len > DISK || (d->bad_off && off <= d->bad_off && d->bad_off < off + len)) return -1;
    memcpy(buf, d->b + off, len);
    return 0;
}
static void m_op(Disk *d, uint64_t off, const void *p, size_t len) {
    if (!d->record) return;
    if (d->nops == d->cap) d->ops = realloc(d->ops, sizeof(Op) * (size_t)(d->cap = d->cap ? 2 * d->cap : 32));
    Op *o = &d->ops[d->nops++];
    *o = (Op){ off, len, NULL };
    if (p) memcpy(o->data = malloc(len), p, len);
}
static int m_write(void *c, uint64_t off, const void *buf, size_t len) {
    Disk *d = c;
    if (off + len > DISK || ++d->writes == d->fail_at) return -1;
    if (d->full) for (uint64_t p = off / PG; p <= (off + len - 1) / PG; p++) if (!d->used[p]) return -1;
    m_op(d, off, buf, len);
    memcpy(d->b + off, buf, len);
    for (uint64_t p = off / PG; len && p <= (off + len - 1) / PG; p++) d->used[p] = d->dirty[p] = 1;
    return 0;
}
static int m_sync(void *c) {
    Disk *d = c;
    int bad = ++d->syncs == d->sync_fail || d->sync_fail < 0;
    for (uint64_t p = 0; p < DISK / PG; p++) if (d->dirty[p]) { d->dirty[p] = 0; if (!bad && d->med) memcpy(d->med + p * PG, d->b + p * PG, PG); }
    if (bad) return -1;
    m_op(d, 0, NULL, 0);
    return 0;
}
static uint64_t m_data(void *c, uint64_t off, uint64_t *to) {
    const Disk *d = c;
    uint64_t p = off / PG, e;
    while (p < DISK / PG && !d->used[p]) p++;
    for (e = p; e < DISK / PG && d->used[e];) e++;
    *to = e * PG;
    return p * PG > off ? p * PG : off;
}
static void disk_new(Disk *d) { memset(d, 0, sizeof *d); d->b = calloc(1, DISK); d->dirty = calloc(1, DISK / PG); d->used = calloc(1, DISK / PG); }
static void disk_apart(Disk *d) { d->med = malloc(DISK); memcpy(d->med, d->b, DISK); memset(d->dirty, 0, DISK / PG); }
static void disk_forget(Disk *d) { for (int i = 0; i < d->nops; i++) free(d->ops[i].data); free(d->ops); d->ops = NULL; d->nops = d->cap = d->record = 0; }
static void disk_free(Disk *d) { disk_forget(d); free(d->b); free(d->med); free(d->dirty); free(d->used); }
static L2Io disk_io(Disk *d) { return (L2Io){ .ctx = d, .read = m_read, .write = m_write, .sync = m_sync, .size = DISK }; }
/* the same, where a hole is told from the rest: the blocks that have nothing yet are holes */
static L2Io disk_holes(Disk *d) {
    L2Io io = disk_io(d);
    memset(d->used, 0, DISK / PG);
    for (uint64_t i = 0; i < DISK; i++) d->used[i / PG] |= d->b[i] != 0;
    io.data = m_data;
    return io;
}

static uint32_t rnd(void) { static uint32_t x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }

/* the least the library accepts, for speed */
static const L2Kdf KDF = { L2_NEW_KIB_MIN, L2_NEW_PASSES_MIN, 1 };
static const uint8_t HMAC1[32] = { 1, 2, 3, 0xff, 5 }, HMAC2[32] = { 9 };
static L2Fido fido(void) {
    L2Fido f = { .cred_len = 48, .salt_len = 32, .rp = L2_FIDO_RP, .pin = 1, .up = 1, .uv = 0 };
    for (int i = 0; i < 48; i++) f.cred[i] = (uint8_t)(200 + i);
    for (int i = 0; i < 32; i++) f.salt[i] = (uint8_t)(3 * i);
    return f;
}
static L2Key pw(const char *s) { return (L2Key){ L2K_PASSWORD, s, strlen(s), NULL }; }
static L2Key rec(const char *s) { return (L2Key){ L2K_RECOVERY, s, strlen(s), NULL }; }
static L2Key fk(const uint8_t *s, const L2Fido *f) { return (L2Key){ L2K_FIDO2, s, 32, f }; }

/* ================= vectors ================= */

static void vectors(void) {
    static const struct { const char *key; uint64_t sector; const char *head, *tail, *sum; } x[] = {
        /* IEEE 1619-2007 vectors 4, 10 and 14 (512-byte units) */
        { "2718281828459045235360287471352631415926535897932384626433832795", 0,
          "27a7479befa1d476489f308cd4cfa6e2a96e4bbe3208ff25287dd3819616e89c", "0a282df920147beabe421ee5319d0568", "ebee4d64dd2395bb2d6a2d37a0a48ecb2bf4913cfc99d27c2214f2f4144715ea" },
        { "27182818284590452353602874713526624977572470936999595749669676273141592653589793238462643383279502884197169399375105820974944592", 0xff,
          "1c3b3a102f770386e4836c99e370cf9bea00803f5e482357a4ae12d414a3e63b", "c4f36ffda9fcea70b9c6e693e148c151", "e97e974fa393af794f7a4684395814cf820de60a01eaec677d87b452e316b364" },
        { "27182818284590452353602874713526624977572470936999595749669676273141592653589793238462643383279502884197169399375105820974944592", 0xffffffffffull,
          "64497e5a831e4a932c09be3e5393376daa599548b816031d224bbf50a818ed23", "d609d273ad5b0d59631c531f6a0a57b9", "afba71abc4e95b186d89a63a5437c1bafcfd1a18ca273970c534aba4f8d05282" },
    };
    for (int i = 0; i < 3; i++) {
        uint8_t k[64], b[512], s[32];
        size_t kl = unhex(x[i].key, k);
        for (int n = 0; n < 512; n++) b[n] = (uint8_t)n;
        CHECK(!luks2_xts(1, k, kl, x[i].sector, b, 512));
        sha256(b, 512, s);
        CHECK(eqhex(b, 32, x[i].head) && eqhex(b + 496, 16, x[i].tail) && eqhex(s, 32, x[i].sum));
        CHECK(!luks2_xts(0, k, kl, x[i].sector, b, 512));
        int ok = 1;
        for (int n = 0; n < 512; n++) ok &= b[n] == (uint8_t)n;
        CHECK(ok);
    }
    uint8_t two[1024] = { 7 }, one[512], k[64] = { 1 };          /* the second sector is numbered by itself */
    CHECK(!luks2_xts(1, k, 64, 5, two, 1024));
    memset(one, 0, 512);
    CHECK(!luks2_xts(1, k, 64, 6, one, 512) && !memcmp(one, two + 512, 512));
    CHECK(luks2_xts(1, k, 64, 0, two, 500) && luks2_xts(1, k, 48, 0, two, 512));

    uint8_t o[128];
    luks2_pbkdf2(L2_SHA256, (const uint8_t *)"passwd", 6, (const uint8_t *)"salt", 4, 1, o, 64);
    CHECK(eqhex(o, 64, "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783"));
    luks2_pbkdf2(L2_SHA256, (const uint8_t *)"Password", 8, (const uint8_t *)"NaCl", 4, 80000, o, 64);
    CHECK(eqhex(o, 64, "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d"));
    uint8_t p[200];
    memset(p, 'p', 200);                                         /* longer than a block */
    luks2_pbkdf2(L2_SHA512, p, 200, (const uint8_t *)"salt", 4, 1000, o, 100);
    CHECK(eqhex(o, 100, "07ab3cae71286f2b700502bf411c26f2e5cac72f29adb308ddccbeeeea1bdf6d1384fd64e1529d58691d80671fefe1825dc7b0a320493b075589530caabf57e8efe69b1b123a30de552445c7f4c5aaab90e3a61dab5ecfbec78da44246add0763f516652"));

    static const struct { int h; size_t kl; unsigned n; const char *key; } af[] = {
        { L2_SHA256, 64, 4000, "9e3f098582b5db8ee9f983a23ff5eee4ab6317579e003181480e5cf72f80c698629b66d77034bd37dfbc64f93ec25174763f3ef137eddf17c301377294fefbd6" },
        { L2_SHA512, 64, 4000, "4a68b90e7a8d0b2d00c3f09d7c2dbcd59ad82ad3f51afafd33ebd338e6d984380764b2545934e1e6d3e05ab9625b223faa1adbafdc9e4ff359ebc85f47525e53" },
        { L2_SHA256, 40, 7, "5d045d2066e796bec5a15e2912f5d3ef9b5e073ae02b84f71e2478fb7a1a3c4e4480468a07d784fb" },
        { L2_SHA512, 100, 7, "4a958ece4cbdbd23cd65777ad719abf358a894a1372eac247fc3e96f0410dbccc01a71a674ae7730b7f34d75dc7fcb872cd44a0868ea346f62272e057279f19c12881dafd9f04b9dd49d6349da653ac6b46e01943ae3d2a0849bdb3e96a663ef4eeb4aef" },
    };
    uint8_t *s = malloc(256032), *r = malloc(256000);
    for (uint32_t i = 0; i * 32 < 256000; i++) { uint8_t m[6] = { 'a', 'f', (uint8_t)(i >> 24), (uint8_t)(i >> 16), (uint8_t)(i >> 8), (uint8_t)i }; sha256(m, 6, s + 32 * i); }
    for (int i = 0; i < 4; i++) {
        uint8_t key[128], key2[128];
        luks2_af_merge(af[i].h, s, af[i].kl, af[i].n, key);
        CHECK(eqhex(key, af[i].kl, af[i].key));
        CHECK(!luks2_af_split(af[i].h, key, af[i].kl, af[i].n, r));
        luks2_af_merge(af[i].h, r, af[i].kl, af[i].n, key2);
        CHECK(!memcmp(key, key2, af[i].kl));
        r[3] ^= 1;                                               /* one bit of one stripe changes it all */
        luks2_af_merge(af[i].h, r, af[i].kl, af[i].n, key2);
        CHECK(memcmp(key, key2, af[i].kl));
    }
    free(s); free(r);
}

/* ================= editing the text of a header ================= */

#define HS 16384
/* Writes a JSON text in both copies with good checksums (which: 1 first, 2 second, 3 both). */
static void put_json(Disk *d, const char *js, int which, uint64_t seq) {
    for (int c = 0; c < 2; c++) {
        if (!(which >> c & 1)) continue;
        uint8_t *b = d->b + c * HS;
        memset(b + 4096, 0, HS - 4096);
        memcpy(b + 4096, js, strlen(js));
        for (int i = 0; i < 8; i++) b[16 + i] = (uint8_t)(seq >> (56 - 8 * i));
        memset(b + 448, 0, 64);
        sha256(b, HS, b + 448);
    }
}
static char *json_of(Disk *d) { return strdup((char *)d->b + 4096); }
static char *replace(const char *s, const char *a, const char *b) {
    const char *p = strstr(s, a);
    if (!p) { printf("replace: no %s\n", a); exit(1); }
    char *o = malloc(strlen(s) + strlen(b) + 1);
    sprintf(o, "%.*s%s%s", (int)(p - s), s, b, p + strlen(a));
    return o;
}

static int load_err(Disk *d, const char **why) {
    L2 *l;
    L2Io io = disk_io(d);
    int r = luks2_load(&io, 0, &l, why);
    luks2_free(l);
    return r;
}

/* ================= the ordinary life of a safe ================= */

static void life(void) {
    Disk d;
    disk_new(&d);
    L2Io io = disk_io(&d);
    L2 *l;
    uint8_t vk[64], got[64];
    char rk[48];
    L2Opened op;
    L2Info inf;
    L2SlotInfo si[L2_MAX_SLOTS];
    L2Fido f = fido(), g;
    L2Key k = pw("correct horse");
    CHECK(load_err(&d, NULL) == LUKS2_ENOTLUKS);
    CHECK(luks2_create(&io, 4096, &k, NULL, vk, &l) == LUKS2_EINVAL);
    CHECK(luks2_create(&io, 4096, &k, &(L2Kdf){ 8, 1, 1 }, vk, &l) == LUKS2_EINVAL);           /* too weak */
    CHECK(luks2_create(&io, 700, &k, &KDF, vk, &l) == LUKS2_EINVAL);
    memset(d.b + 5000, 0xaa, 100000);                                                          /* leftovers */
    CHECK(luks2_create(&io, 4096, &k, &KDF, vk, &l) == LUKS2_OK);
    luks2_info(l, &inf);
    CHECK(inf.data_off == 16u << 20 && inf.data_len == 65536 && inf.sector_size == 4096 && inf.nslots == 1 && inf.seq == 1 && !inf.one_copy);
    CHECK(strlen(inf.uuid) == 36 && inf.uuid[14] == '4');
    luks2_free(l);

    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
    CHECK(luks2_open(l, &k, -1, got, &op) == LUKS2_OK && !memcmp(vk, got, 64) && op.slot == 0 && op.tried == 1);
    L2Key bad = pw("correct horsf"), empty = pw("");
    static const uint8_t zero[64];
    CHECK(luks2_open(l, &bad, -1, got, &op) == LUKS2_EBADKEY && !memcmp(got, zero, 64) && op.slot == -1);
    CHECK(luks2_open(l, &empty, -1, got, NULL) == LUKS2_EINVAL);
    CHECK(luks2_open(l, &k, 1, got, NULL) == LUKS2_ENOSLOT && luks2_open(l, &k, 99, got, NULL) == LUKS2_ENOSLOT);
    CHECK(luks2_remove(l, 0) == LUKS2_ELAST);

    /* the recovery key */
    int s;
    CHECK(!luks2_recovery_new(rk) && strlen(rk) == 47);
    L2Key r = rec(rk);
    CHECK(luks2_open(l, &r, -1, got, NULL) == LUKS2_ENOSLOT);
    CHECK(luks2_add(l, zero, &r, NULL, &s) == LUKS2_EBADKEY);                                  /* not the volume key */
    CHECK(luks2_add(l, vk, &r, NULL, &s) == LUKS2_OK && s == 1);
    CHECK(luks2_open(l, &r, -1, got, &op) == LUKS2_OK && !memcmp(vk, got, 64) && op.slot == 1 && op.tried == 1);
    char sloppy[100];                                      /* lower case, spaces, O and l */
    size_t n = 0;
    for (char *c = rk; *c; c++) sloppy[n++] = *c == '-' ? ' ' : *c == '0' ? 'o' : *c == '1' ? 'l' : (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    sloppy[n] = 0;
    L2Key rs = rec(sloppy), rp = pw(sloppy), rl = pw(rk);
    CHECK(luks2_open(l, &rs, -1, got, NULL) == LUKS2_OK);
    CHECK(luks2_open(l, &rp, -1, got, &op) == LUKS2_OK && op.slot == 1);                       /* typed where the password goes */
    CHECK(luks2_open(l, &rl, -1, got, NULL) == LUKS2_OK);
    sloppy[0] = sloppy[0] == '7' ? '8' : '7';
    CHECK(luks2_open(l, &rs, -1, got, NULL) == LUKS2_EBADKEY);
    L2Key junk = rec("hello");
    CHECK(luks2_open(l, &junk, -1, got, NULL) == LUKS2_EBADKEY && luks2_add(l, vk, &junk, NULL, &s) == LUKS2_EINVAL);

    /* a security key */
    L2Key fi = fk(HMAC1, &f), fo = fk(HMAC1, NULL), f2 = fk(HMAC2, NULL);
    CHECK(luks2_open(l, &fo, -1, got, NULL) == LUKS2_ENOSLOT && luks2_add(l, vk, &fo, NULL, &s) == LUKS2_EINVAL);
    CHECK(luks2_add(l, vk, &fi, NULL, &s) == LUKS2_OK && s == 2);
    luks2_free(l);
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
    CHECK(luks2_open(l, &fo, -1, got, &op) == LUKS2_OK && !memcmp(vk, got, 64) && op.slot == 2 && op.tried == 1);
    CHECK(luks2_open(l, &f2, -1, got, &op) == LUKS2_EBADKEY && op.tried == 1);
    L2Key asb64 = pw("AQID/wUAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=");                        /* what systemd uses as the password */
    CHECK(luks2_open(l, &asb64, 2, got, NULL) == LUKS2_OK);
    CHECK(luks2_slot_fido(l, 2, &g) == LUKS2_OK && g.cred_len == 48 && !memcmp(g.cred, f.cred, 48) && g.salt_len == 32 && !memcmp(g.salt, f.salt, 32));
    CHECK(!strcmp(g.rp, L2_FIDO_RP) && g.pin == 1 && g.up == 1 && g.uv == 0);
    CHECK(luks2_slot_fido(l, 0, &g) == LUKS2_ENOSLOT && luks2_slot_fido(l, 1, &g) == LUKS2_ENOSLOT);
    CHECK(luks2_slots(l, si) == 3 && si[0].type == L2S_PASSWORD && si[1].type == L2S_RECOVERY && si[2].type == L2S_FIDO2);
    CHECK(si[0].argon2 && si[0].kib == L2_NEW_KIB_MIN && si[0].passes == 2 && si[0].lanes == 1 && si[0].usable && !si[1].argon2 && si[1].passes == 1000);
    char *js = json_of(&d);
    check(strstr(js, "{\"type\":\"systemd-fido2\",\"keyslots\":[\"2\"],\"fido2-credential\":\"yMnKy8zNzs/Q0dLT1NXW19jZ2tvc3d7f4OHi4+Tl5ufo6err7O3u7/Dx8vP09fb3\","
                     "\"fido2-salt\":\"AAMGCQwPEhUYGx4hJCcqLTAzNjk8P0JFSEtOUVRXWl0=\",\"fido2-rp\":\"io.systemd.cryptsetup\","
                     "\"fido2-clientPin-required\":true,\"fido2-up-required\":true,\"fido2-uv-required\":false}") != NULL, "systemd-fido2 token text");
    check(strstr(js, "{\"type\":\"systemd-recovery\",\"keyslots\":[\"1\"]}") != NULL, "systemd-recovery token text");
    free(js);

    /* two people with the same file: the second one must read it again */
    L2 *other;
    CHECK(luks2_load(&io, 0, &other, NULL) == LUKS2_OK);
    L2Key k2 = pw("battery staple");
    CHECK(luks2_add(l, vk, &k2, &KDF, &s) == LUKS2_OK && s == 3);
    CHECK(luks2_remove(other, 0) == LUKS2_ECONFLICT);
    luks2_free(other);

    /* remove: the area is cleared, the token goes, the others stay */
    uint64_t a2 = 2 * HS + 2 * 258048;
    CHECK(memcmp(d.b + a2, zero, 64));
    CHECK(luks2_remove(l, 2) == LUKS2_OK && luks2_remove(l, 2) == LUKS2_ENOSLOT);
    int clear = 1;
    for (int i = 0; i < 258048; i++) clear &= !d.b[a2 + (unsigned)i];
    CHECK(clear);
    js = json_of(&d);
    CHECK(!strstr(js, "fido2") && strstr(js, "systemd-recovery"));
    free(js);
    CHECK(luks2_open(l, &fo, -1, got, NULL) == LUKS2_ENOSLOT);
    CHECK(luks2_remove(l, 0) == LUKS2_OK);
    CHECK(luks2_open(l, &k, -1, got, NULL) == LUKS2_EBADKEY && luks2_open(l, &k2, -1, got, NULL) == LUKS2_OK && !memcmp(vk, got, 64));
    CHECK(luks2_add(l, vk, &fi, NULL, &s) == LUKS2_OK && s == 0);                              /* the freed number and area */
    CHECK(luks2_remove(l, 3) == LUKS2_OK && luks2_remove(l, 0) == LUKS2_OK && luks2_remove(l, 1) == LUKS2_ELAST);
    CHECK(luks2_open(l, &r, -1, got, NULL) == LUKS2_OK && !memcmp(vk, got, 64));

    /* until it is full */
    int c = 1;
    while ((s = luks2_add(l, vk, &fi, NULL, NULL)) == LUKS2_OK) c++;
    CHECK(s == LUKS2_EFULL && c > 8);
    printf("  slots that fit in the header: %d\n", c);
    CHECK(luks2_open(l, &r, -1, got, NULL) == LUKS2_OK);
    luks2_free(l);
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_slots(l, si) == c);
    luks2_free(l);
    disk_free(&d);
}

/* ================= damaged and strange headers ================= */

static const char TPM[] = "\"5\":{\"type\":\"systemd-tpm2\",\"keyslots\":[\"1\"],\"tpm2-pcrs\":[7,{\"a\":null}],\"x\":\"\\u00e9 \\\"q\\\"\"}";

static void strange(void) {
    Disk d;
    disk_new(&d);
    L2Io io = disk_io(&d);
    L2 *l;
    uint8_t vk[64], got[64];
    const char *why;
    L2Fido f = fido(), g;
    L2Key k = pw("pass"), fi = fk(HMAC1, &f), fo = fk(HMAC1, NULL), r = rec("ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH");
    CHECK(luks2_create(&io, 512, &k, &KDF, vk, &l) == LUKS2_OK && luks2_add(l, vk, &fi, NULL, NULL) == LUKS2_OK);
    luks2_free(l);
    char *js = json_of(&d);
    uint8_t *good = malloc(DISK);
    memcpy(good, d.b, DISK);

    /* the safe's id is text of the file's, and it is shown, compared and kept outside: only the form every tool writes */
    static const char *const ids[] = { "", "%", "0123456789012345678901234567890123456%@", "11111111-2222-4333-8444-55555555555", "11111111-2222-4333-8444-5555555555555",
        "11111111-2222-4333-8444-55555555555g", "11111111_2222-4333-8444-555555555555", "111111112222-4333-8444-5555555555555", "11111111-2222-4333-8444-5555555555\"}", "11111111-2222-4333-8444-555555555555", "ABCDEFAB-2222-4333-8444-55555555ABCD" };
    for (size_t i = 0; i < sizeof ids / sizeof *ids; i++) {
        for (int c = 0; c < 2; c++) { memset(d.b + c * HS + 168, 0, 40); memcpy(d.b + c * HS + 168, ids[i], strlen(ids[i])); }
        put_json(&d, js, 3, 9);
        int e = load_err(&d, &why), good_id = i >= sizeof ids / sizeof *ids - 2;
        check(good_id ? e == LUKS2_OK : e == LUKS2_EUNSUP && why && !strcmp(why, "uuid"), ids[i]);
        memcpy(d.b, good, DISK);
    }
    /* 40 characters without an end */
    for (int c = 0; c < 2; c++) memset(d.b + c * HS + 168, 'a', 40);
    put_json(&d, js, 3, 9);
    check(load_err(&d, &why) == LUKS2_EUNSUP && why && !strcmp(why, "uuid"), "an id without an end");
    memcpy(d.b, good, DISK);

    static const struct { const char *a, *b; int err; const char *why; } t[] = {
        { "\"type\":\"crypt\"", "\"type\":\"linear\"", LUKS2_EUNSUP, "segment-type" },
        { "\"iv_tweak\":\"0\",\"encryption\":\"aes-xts-plain64\"", "\"iv_tweak\":\"0\",\"encryption\":\"serpent-xts-plain64\"", LUKS2_EUNSUP, "cipher" },
        { "\"iv_tweak\":\"0\"", "\"iv_tweak\":\"8\"", LUKS2_EUNSUP, "iv-tweak" },
        { "\"sector_size\":512", "\"sector_size\":512,\"integrity\":{\"type\":\"hmac(sha256)\"}", LUKS2_EUNSUP, "integrity" },
        { "\"sector_size\":512", "\"sector_size\":512,\"flags\":[\"backup-final\"]", LUKS2_EUNSUP, "segment-flags" },
        { "\"sector_size\":512", "\"sector_size\":8192", LUKS2_EUNSUP, "sector-size" },
        { "\"sector_size\":512", "\"sector_size\":-512", LUKS2_EDAMAGED, "segment" },
        { "\"sector_size\":512}", "\"sector_size\":512},\"1\":{\"type\":\"crypt\"}", LUKS2_EUNSUP, "segments" },
        { "\"offset\":\"16777216\"", "\"offset\":\"0\"", LUKS2_EUNSUP, "detached" },
        { "\"offset\":\"16777216\"", "\"offset\":\"4096\"", LUKS2_EDAMAGED, "segment" },
        { "\"offset\":\"16777216\"", "\"offset\":\"18446744073709551104\"", LUKS2_EDAMAGED, "truncated" },
        { "\"offset\":\"16777216\"", "\"offset\":\"18446744073709551616\"", LUKS2_EDAMAGED, "segment" },
        { "\"size\":\"dynamic\"", "\"size\":\"65536\"", LUKS2_OK, NULL },
        { "\"size\":\"dynamic\"", "\"size\":\"66048\"", LUKS2_EDAMAGED, "truncated" },
        { "\"size\":\"dynamic\"", "\"size\":\"100\"", LUKS2_EDAMAGED, "segment" },
        { "{\"type\":\"luks2\",\"key_size\":64", "{\"type\":\"reencrypt\",\"key_size\":64", LUKS2_EUNSUP, "reencrypt" },
        { "{\"type\":\"luks2\",\"key_size\":64", "{\"type\":\"luks2\",\"key_size\":32", LUKS2_EUNSUP, "key-size" },
        { "{\"type\":\"luks2\",\"key_size\":64", "{\"type\":\"luks2\",\"key_size\":64.0", LUKS2_EDAMAGED, "slot" },
        { "{\"type\":\"luks2\",\"key_size\":64", "{\"type\":\"luks2\",\"key_size\":64,\"priority\":3", LUKS2_EDAMAGED, "slot" },
        { "\"offset\":\"32768\"", "\"offset\":\"16384\"", LUKS2_EDAMAGED, "slot-area" },           /* over the second copy */
        { "\"offset\":\"32768\"", "\"offset\":\"290816\"", LUKS2_EDAMAGED, "slot-area" },          /* over the other slot */
        { "\"offset\":\"32768\"", "\"offset\":\"16773120\"", LUKS2_EDAMAGED, "slot-area" },        /* over the data */
        { "\"offset\":\"32768\"", "\"offset\":\"18446744073709547520\"", LUKS2_EDAMAGED, "slot-area" },
        { "\"offset\":\"32768\"", "\"offset\":\"32769\"", LUKS2_EDAMAGED, "slot-area" },
        { "\"offset\":\"32768\",\"size\":\"258048\"", "\"offset\":\"32768\",\"size\":\"4096\"", LUKS2_EDAMAGED, "slot-area" },
        { "\"stripes\":4000", "\"stripes\":4", LUKS2_EDAMAGED, "slot-af" },
        { "\"cpus\":1", "\"cpus\":0", LUKS2_EDAMAGED, "slot-kdf" },
        { "\"cpus\":1", "\"cpus\":100000", LUKS2_EDAMAGED, "slot-kdf" },
        { "\"time\":2", "\"time\":0", LUKS2_EDAMAGED, "slot-kdf" },
        { "\"time\":2", "\"time\":99999999999", LUKS2_EDAMAGED, "slot-kdf" },
        { "\"iterations\":1000,\"salt\"", "\"iterations\":0,\"salt\"", LUKS2_EDAMAGED, "slot-kdf" },
        { "\"0\":{\"type\":\"luks2\"", "\"32\":{\"type\":\"luks2\"", LUKS2_EDAMAGED, "slot" },
        { "\"0\":{\"type\":\"luks2\"", "\"00\":{\"type\":\"luks2\"", LUKS2_EDAMAGED, "slot" },
        { "\"0\":{\"type\":\"luks2\"", "\"1\":{\"type\":\"luks2\"", LUKS2_EDAMAGED, "json" },      /* twice the same key */
        { "\"0\":{\"type\":\"luks2\"", "\"\\u0030\":{\"type\":\"luks2\"", LUKS2_EDAMAGED, "json" },
        { "\"0\":{\"type\":\"luks2\"", "\"7\":{\"type\":\"luks2\"", LUKS2_EDAMAGED, "digest" },    /* the digest names slot 0 */
        { "\"keyslots\":[\"0\",\"1\"]", "\"keyslots\":[\"0\"]", LUKS2_EUNSUP, "unbound-slot" },
        { "\"keyslots\":[\"0\",\"1\"]", "\"keyslots\":[\"0\",\"1\",\"1\"]", LUKS2_EDAMAGED, "digest" },
        { "\"keyslots\":[\"1\"]", "\"keyslots\":[\"9\"]", LUKS2_EDAMAGED, "token" },
        { "\"keyslots\":[\"1\"]", "\"keyslots\":[1]", LUKS2_EDAMAGED, "token" },
        { "\"segments\":[\"0\"]", "\"segments\":[]", LUKS2_EDAMAGED, "digest" },
        { "\"segments\":[\"0\"]", "\"segments\":[\"1\"]", LUKS2_EDAMAGED, "digest" },
        { "\"0\":{\"type\":\"pbkdf2\",\"keyslots\"", "\"1\":{\"type\":\"pbkdf2\"},\"0\":{\"type\":\"pbkdf2\",\"keyslots\"", LUKS2_EUNSUP, "digests" },
        { "\"0\":{\"type\":\"pbkdf2\",\"keyslots\"", "\"0\":{\"type\":\"scrypt\",\"keyslots\"", LUKS2_EUNSUP, "digest" },
        { "\"hash\":\"sha256\",\"iterations\":1000", "\"hash\":\"whirlpool\",\"iterations\":1000", LUKS2_EUNSUP, "hash" },
        { "\"hash\":\"sha256\",\"iterations\":1000", "\"hash\":\"sha256\",\"iterations\":4000000000", LUKS2_EUNSUP, "kdf-time" },
        { "\"json_size\":\"12288\"", "\"json_size\":\"28672\"", LUKS2_EDAMAGED, "config" },
        { "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16748544\"", LUKS2_EDAMAGED, "segment" },
        { "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"99999999999\"", LUKS2_EDAMAGED, "config" },
        { "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16744448\",\"requirements\":{\"mandatory\":[\"online-reencrypt-v2\"]}", LUKS2_EUNSUP, "requirements" },
        { "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16744448\",\"requirements\":{\"mandatory\":[]}", LUKS2_OK, NULL },
        { "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16744448\",\"flags\":[\"allow-discards\"]", LUKS2_OK, NULL },
        { "\"tokens\":{", "\"tokens\":[],\"x\":{", LUKS2_EDAMAGED, "json" },
        { "{\"keyslots\"", " {\"keyslots\"", LUKS2_EDAMAGED, "json" },
        { "{\"keyslots\"", "{\"a\":[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]],\"keyslots\"", LUKS2_EDAMAGED, "json" },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        char *e = replace(js, t[i].a, t[i].b), msg[300];
        put_json(&d, e, 3, 9);
        int x = load_err(&d, &why);
        snprintf(msg, sizeof msg, "%s -> %s: %s (%s), expected %s (%s)", t[i].a, t[i].b, luks2_strerror(x), why ? why : "-", luks2_strerror(t[i].err), t[i].why ? t[i].why : "-");
        check(x == t[i].err && (x == LUKS2_OK || (why && !strcmp(why, t[i].why))), msg);
        free(e);
    }

    /* one slot we can't use: the others work, and it says so */
    static const struct { const char *a, *b, *why; } u[] = {
        { "\"argon2id\"", "\"argon2i\"", "kdf" }, { "\"argon2id\"", "\"argon2zz\"", "kdf" }, { "\"memory\":19456", "\"memory\":1048577", "kdf-memory" },
        { "\"time\":2,\"memory\":19456", "\"time\":2000,\"memory\":1048576", "kdf-time" }, { "\"hash\":\"sha256\"}", "\"hash\":\"sha1\"}", "hash" },
        { "\"encryption\":\"aes-xts-plain64\",\"key_size\":64", "\"encryption\":\"aes-cbc-essiv\",\"key_size\":64", "slot-cipher" },
        { "\"encryption\":\"aes-xts-plain64\",\"key_size\":64", "\"encryption\":\"aes-xts-plain64\",\"key_size\":32", "slot-cipher" },
    };
    for (size_t i = 0; i < sizeof u / sizeof *u; i++) {
        char *e = replace(js, u[i].a, u[i].b);
        L2SlotInfo si[L2_MAX_SLOTS];
        L2Opened op;
        put_json(&d, e, 3, 9);
        free(e);
        check(luks2_load(&io, 0, &l, NULL) == LUKS2_OK, u[i].b);
        if (!l) continue;
        check(luks2_slots(l, si) == 2 && !si[0].usable && !strcmp(si[0].why, u[i].why) && si[1].usable, u[i].b);
        CHECK(luks2_open(l, &k, -1, got, &op) == LUKS2_EUNSUP && op.skipped == 1 && op.tried == 0);
        CHECK(luks2_open(l, &fo, -1, got, &op) == LUKS2_OK && !memcmp(got, vk, 64));
        CHECK(luks2_remove(l, 1) == LUKS2_ELAST);                /* what stays must be able to open it */
        luks2_free(l);
    }
    /* a process with less memory */
    memcpy(d.b, good, DISK);
    CHECK(luks2_load(&io, 16384, &l, NULL) == LUKS2_OK && luks2_open(l, &k, -1, got, NULL) == LUKS2_EUNSUP);
    luks2_free(l);
    /* many expensive slots: the total is bounded too */
    {
        L2Opened op;
        char *e = replace(js, "\"time\":2,\"memory\":19456", "\"time\":12,\"memory\":1048576");
        for (int i = 2; i < 5; i++) {
            char s[700], from[64], to[64], *m;
            snprintf(s, sizeof s, "{\"keyslots\":{\"%d\":{\"type\":\"luks2\",\"key_size\":64,\"af\":{\"type\":\"luks1\",\"stripes\":4000,\"hash\":\"sha256\"},\"area\":{\"type\":\"raw\",\"offset\":\"%d\","
                     "\"size\":\"258048\",\"encryption\":\"aes-xts-plain64\",\"key_size\":64},\"kdf\":{\"type\":\"argon2id\",\"time\":12,\"memory\":1048576,\"cpus\":1,\"salt\":\"%.43s=\"}},", i, 32768 + i * 258048,
                     "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
            m = replace(e, "{\"keyslots\":{", s);
            free(e);
            snprintf(from, sizeof from, "\"keyslots\":[\"%d\"", i == 2 ? 0 : i - 1);        /* the digest's list */
            snprintf(to, sizeof to, "\"keyslots\":[\"%d\",\"%d\"", i, i == 2 ? 0 : i - 1);
            e = replace(m, from, to);
            free(m);
        }
        memset(d.b + 32768, 0, 5 * 258048);                      /* erased areas: found out before the work starts */
        put_json(&d, e, 3, 9);
        free(e);
        CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
        int x = l ? luks2_open(l, &k, -1, got, &op) : -99;
        CHECK(x == LUKS2_EUNSUP && op.tried == 3 && op.skipped == 1);
        luks2_free(l);
        memcpy(d.b, good, DISK);
    }

    /* what isn't ours stays as it was */
    char *e, *e2 = replace(js, "\"tokens\":{", "\"new-in-luks\":[1, 2],\"tokens\":{"), tp[200];
    snprintf(tp, sizeof tp, "\"tokens\":{%s,", TPM);
    e = replace(e2, "\"tokens\":{", tp); free(e2);
    e2 = replace(e, "\"type\":\"luks2\",\"key_size\":64", "\"type\":\"luks2\",\"key_size\":64,\"priority\":2"); free(e);
    e = replace(e2, "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16744448\",\"flags\":[\"allow-discards\"]"); free(e2);
    put_json(&d, e, 3, 9);
    free(e);
    strcpy((char *)d.b + 24, "My label"); put_json(&d, e = json_of(&d), 1, 9); free(e);
    int s;
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_add(l, vk, &r, NULL, &s) == LUKS2_OK && s == 2);
    e = json_of(&d);
    CHECK(strstr(e, TPM) && strstr(e, "\"new-in-luks\":[1, 2]") && strstr(e, "\"priority\":2") && strstr(e, "allow-discards") && !strcmp((char *)d.b + 24, "My label") && !strcmp((char *)d.b + HS + 24, "My label"));
    free(e);
    CHECK(luks2_slot_fido(l, 1, &g) == LUKS2_OK);                /* two tokens for the slot: ours is found */
    CHECK(luks2_remove(l, 1) == LUKS2_OK);
    e = json_of(&d);
    CHECK(!strstr(e, "tpm2") && !strstr(e, "fido2") && strstr(e, "systemd-recovery"));
    free(e);
    luks2_free(l);

    /* tokens of systemd 248 (no flags, no rp), and broken ones */
    memcpy(d.b, good, DISK);
    e = replace(js, ",\"fido2-rp\":\"io.systemd.cryptsetup\",\"fido2-clientPin-required\":true,\"fido2-up-required\":true,\"fido2-uv-required\":false", "");
    put_json(&d, e, 3, 9); free(e);
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_slot_fido(l, 1, &g) == LUKS2_OK && g.pin == -1 && g.up == -1 && g.uv == -1 && !strcmp(g.rp, L2_FIDO_RP));
    luks2_free(l);
    static const char *const bt[][2] = { { "\"fido2-salt\":\"AAMG", "\"fido2-salt\":\"A*MG" }, { "\"fido2-credential\":", "\"fido2-credentia\":" },
        { "\"fido2-up-required\":true", "\"fido2-up-required\":1" }, { "io.systemd.cryptsetup", "a b" }, { "\"io.systemd.cryptsetup\"", "7" } };
    for (size_t i = 0; i < sizeof bt / sizeof *bt; i++) {
        e = replace(js, bt[i][0], bt[i][1]);
        put_json(&d, e, 3, 9); free(e);
        check(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_slot_fido(l, 1, &g) == LUKS2_EDAMAGED && luks2_open(l, &fo, -1, got, NULL) == LUKS2_OK, bt[i][1]);
        luks2_free(l);
    }

    /* base64 longer than what it is for */
    char *lg = malloc(8000);
    static const char *const at[] = { "\"cpus\":1,\"salt\":\"", "\"iterations\":1000,\"salt\":\"", "\"digest\":\"", "\"fido2-credential\":\"", "\"fido2-salt\":\"" };
    for (size_t i = 0; i < sizeof at / sizeof *at; i++)
        for (int n = 4; n < 2000; n = n * 5 / 4 / 4 * 4 + 4) {
            size_t o = strlen(at[i]);
            memcpy(lg, at[i], o);
            memset(lg + o, 'Q', (size_t)n); lg[o + (size_t)n] = 0;
            e = replace(js, at[i], lg);
            put_json(&d, e, 3, 9); free(e);
            int x = luks2_load(&io, 0, &l, NULL);
            check(i < 3 ? x == LUKS2_EDAMAGED : x == LUKS2_OK && luks2_slot_fido(l, 1, &g) == (i == 3 && n + 64 <= 1366 ? LUKS2_OK : i == 4 && n <= 40 ? LUKS2_OK : LUKS2_EDAMAGED), at[i]);
            luks2_free(l);
        }
    free(lg);

    /* the binary part */
    memcpy(d.b, good, DISK);
    d.b[5000] ^= 1;
    L2Info inf;
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
    luks2_info(l, &inf);
    CHECK(inf.one_copy && luks2_open(l, &fo, -1, got, NULL) == LUKS2_OK && luks2_repair(l) == LUKS2_OK);
    luks2_info(l, &inf);
    CHECK(!inf.one_copy);
    luks2_free(l);
    CHECK(d.b[5000] == good[5000]);
    d.b[HS + 5000] ^= 1;
    CHECK(load_err(&d, NULL) == LUKS2_OK);
    d.b[5000] ^= 1;
    CHECK(load_err(&d, &why) == LUKS2_EDAMAGED && !strcmp(why, "checksum"));
    memcpy(d.b, good, DISK);
    memset(d.b, 0, 4096);                                        /* the start of the disk was overwritten */
    CHECK(load_err(&d, NULL) == LUKS2_OK);
    memset(d.b + HS, 0, 4096);
    CHECK(load_err(&d, NULL) == LUKS2_ENOTLUKS);
    memcpy(d.b, good, DISK);
    d.b[7] = 1;
    CHECK(load_err(&d, &why) == LUKS2_EUNSUP && !strcmp(why, "luks1"));
    for (int o = 8; o < 16; o++) {                               /* a size from another world, in both */
        memcpy(d.b, good, DISK);
        d.b[o] = 0xff; d.b[HS + o] = 0xff;
        put_json(&d, js, 3, 9);
        CHECK(load_err(&d, NULL) == LUKS2_EDAMAGED);
    }
    memcpy(d.b, good, DISK);
    strcpy((char *)d.b + 72, "sha512"); strcpy((char *)d.b + HS + 72, "sha512");
    CHECK(load_err(&d, &why) == LUKS2_EUNSUP && !strcmp(why, "checksum"));
    /* something after the JSON */
    memcpy(d.b, good, DISK);
    d.b[HS - 1] = d.b[2 * HS - 1] = 1;
    for (int c = 0; c < 2; c++) { memset(d.b + c * HS + 448, 0, 64); sha256(d.b + c * HS, HS, d.b + c * HS + 448); }
    CHECK(load_err(&d, &why) == LUKS2_EDAMAGED && !strcmp(why, "json"));

    /* which copy wins */
    memcpy(d.b, good, DISK);
    e = replace(js, "\"cpus\":1", "\"cpus\":0");                 /* newer, but broken inside: the older one */
    put_json(&d, e, 1, 50); free(e);
    CHECK(load_err(&d, NULL) == LUKS2_OK);
    e = replace(js, "\"keyslots_size\":\"16744448\"", "\"keyslots_size\":\"16744448\",\"requirements\":{\"mandatory\":[\"x\"]}");
    put_json(&d, e, 1, 50);                                      /* newer and not for us: never the older one */
    CHECK(load_err(&d, NULL) == LUKS2_EUNSUP);
    put_json(&d, js, 1, 50); put_json(&d, e, 2, 51);
    CHECK(load_err(&d, NULL) == LUKS2_EUNSUP);
    put_json(&d, js, 1, 52);
    CHECK(load_err(&d, NULL) == LUKS2_OK);
    free(e);

    /* a cut file, a damaged slot, a disk that fails */
    memcpy(d.b, good, DISK);
    static const uint64_t cut[] = { 0, 100, 4096, 16384, 20000, 32768, 300000, 16u << 20 };
    for (size_t i = 0; i < sizeof cut / sizeof *cut; i++) {
        L2Io c = io;
        c.size = cut[i];
        int x = luks2_load(&c, 0, &l, NULL);
        CHECK(x == (cut[i] < 4096 ? LUKS2_ENOTLUKS : LUKS2_EDAMAGED) && !l);
    }
    memset(d.b + 32768, 0, 258048);
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_open(l, &k, -1, got, NULL) == LUKS2_EDAMAGED && luks2_open(l, &fo, -1, got, NULL) == LUKS2_OK);
    luks2_free(l);
    /* one write of an add fails: the safe still opens. 1: the first copy, the same bytes again: nothing more is touched. 2: the other one's, and 4 and 5, the
     * new header's: they are tried again. 3: the new slot's area */
    /* the copy that is good gets the very bytes it has: whatever a cut leaves of them, they are those */
    for (int c = 0; c < 2; c++) {
        memcpy(d.b, good, DISK);
        d.b[!c * HS + 4100] ^= 1;
        CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_repair(l) == LUKS2_OK);
        luks2_free(l);
        CHECK(!memcmp(d.b + c * HS, good + c * HS, HS) && memcmp(d.b + !c * HS, good + !c * HS, HS));
    }
    for (int at = 1; at < 6; at++) {
        memcpy(d.b, good, DISK);
        CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
        d.writes = 0; d.fail_at = at;
        int x = luks2_add(l, vk, &r, NULL, NULL);
        d.fail_at = 0;
        CHECK(x == (at == 1 || at == 3 ? LUKS2_EIO : LUKS2_OK) && (at > 1 || !memcmp(d.b, good, DISK)));
        luks2_free(l);
        CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_open(l, &fo, -1, got, NULL) == LUKS2_OK);
        luks2_free(l);
    }
    free(js); free(good);
    disk_free(&d);
}

/* ================= cuts ================= */

/* What the disk holds if the power goes after `upto` operations: all that was written before the last
 * sync, and any part of what came after it. */
static void after_cut(uint8_t *out, const uint8_t *before, const Disk *d, int upto, int mode) {
    int last = 0;
    for (int i = 0; i < upto; i++) if (!d->ops[i].data) last = i;
    memcpy(out, before, DISK);
    for (int i = 0; i < upto; i++) {
        const Op *o = &d->ops[i];
        if (!o->data) continue;
        for (size_t s = 0; s < o->len; s += 512) {
            int keep = i < last || mode == 1 || (mode == 2 && s < o->len / 2) || (mode == 3 && s >= o->len / 2) || (mode > 3 && rnd() % 2);
            size_t n = o->len - s < 512 ? o->len - s : 512;
            if (keep) memcpy(out + o->off + s, o->data + s, n);
        }
    }
}

static int area_is(const uint8_t *disk, const uint8_t *ref, int n) { return !memcmp(disk + 2 * HS + n * 258048, ref + 2 * HS + n * 258048, 258048); }

static void cuts(void) {
    Disk d, c;
    disk_new(&d); disk_new(&c);
    L2Io io = disk_holes(&d), cio = disk_io(&c);
    L2 *l, *m;
    uint8_t vk[64], got[64], *before = malloc(DISK);
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f), b = fk(HMAC2, &f), r = rec("ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH");
    int points = 0, news = 0;
    /* start: a (slot 0) and b (slot 1). The steps: add the recovery key, take b away; from a good file, and from
     * one whose first or second copy is broken */
    CHECK(luks2_create(&io, 4096, &a, NULL, vk, &l) == LUKS2_OK && luks2_add(l, vk, &b, NULL, NULL) == LUKS2_OK);
    luks2_free(l);
    uint8_t *start = malloc(DISK);
    memcpy(start, d.b, DISK);
    for (int broken = 0; broken < 3; broken++)
        for (int step = 0; step < 2; step++) {
            memcpy(d.b, start, DISK);
            if (broken) d.b[(broken - 1) * HS + 4100] ^= 1;
            memcpy(before, d.b, DISK);
            CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
            d.record = 1;
            CHECK((step ? luks2_remove(l, 1) : luks2_add(l, vk, &r, NULL, NULL)) == LUKS2_OK);
            luks2_free(l);
            for (int at = 0; at <= d.nops; at++)
                for (int mode = 0; mode < 7; mode++) {
                    after_cut(c.b, before, &d, at, mode);
                    points++;
                    if (luks2_load(&cio, 0, &m, NULL)) { check(0, "after a cut the header can't be read"); continue; }
                    L2SlotInfo si[L2_MAX_SLOTS];
                    int n = luks2_slots(m, si), old = n == 2, neu = n == (step ? 1 : 3);
                    news += neu;
                    check(old || neu, "after a cut: neither the old header nor the new one");
                    /* the areas, against files where they are known to open; and opened for real once per point */
                    check(area_is(c.b, start, 0), "after a cut: the slot that stays");
                    if (step ? old : 1) check(area_is(c.b, start, 1), "after a cut: the second slot, while it is listed");
                    if (!step && neu) check(area_is(c.b, d.b, 2), "after a cut: the new slot, once it is listed");
                    if (mode == 6) check(!luks2_open(m, &a, 0, got, NULL) && !memcmp(got, vk, 64) && (step || !neu || !luks2_open(m, &r, -1, got, NULL)), "after a cut: it opens");
                    if (mode == 6) {                             /* and it can be changed again; nothing is left behind */
                        check(!(neu && step ? luks2_add(m, vk, &r, NULL, NULL) : luks2_remove(m, 1)), "after a cut: another change");
                        L2Info inf;
                        luks2_info(m, &inf);
                        check(!inf.one_copy, "after a cut: both copies again");
                        if (!(neu && step)) {
                            int z = 1;
                            uint64_t used = neu ? 3 : 1;          /* slot 0, and 2 if it was added */
                            for (uint64_t x = 2 * HS; x < 16u << 20; x++) { uint64_t i = (x - 2 * HS) / 258048; if (i != 0 && !(used == 3 && i == 2)) z &= !c.b[x]; }
                            check(z, "after a cut: no old key material");
                        }
                    }
                    luks2_free(m);
                }
            disk_forget(&d);
        }
    printf("  cuts tried: %d (%d gave the new header, the rest the old one)\n", points, news);
    CHECK(news > 0 && news < points);

    /* a cut while it is being made: a safe that opens, or no safe */
    memset(d.b, 0, DISK); memset(before, 0, DISK);
    io = disk_holes(&d);
    d.record = 1;
    CHECK(luks2_create(&io, 4096, &a, NULL, vk, &l) == LUKS2_OK);
    luks2_free(l);
    for (int at = 0; at <= d.nops; at++)
        for (int mode = 0; mode < 7; mode++) {
            after_cut(c.b, before, &d, at, mode);
            int x = luks2_load(&cio, 0, &m, NULL);
            check(x == LUKS2_ENOTLUKS || x == LUKS2_EDAMAGED || (!x && !luks2_open(m, &a, -1, got, NULL) && !memcmp(got, vk, 64)), "a cut while making it");
            luks2_free(m);
        }
    free(before); free(start);
    disk_free(&d); disk_free(&c);
}

/* a key that is removed while the disk fails: what the computer remembers as zeros, the disk may still have as keys. The next one that
 * is removed clears both, so nothing is skipped because it reads as zero already */
static void leftover(void) {
    Disk d;
    disk_new(&d);
    L2Io io = disk_io(&d);
    uint8_t *good = malloc(DISK), vk[64];
    int z = 1;
    L2 *l = NULL;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f), b = fk(HMAC2, &f), r = rec("AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA");
    CHECK(luks2_create(&io, 4096, &a, NULL, vk, &l) == LUKS2_OK && luks2_add(l, vk, &b, NULL, NULL) == LUKS2_OK && luks2_add(l, vk, &r, NULL, NULL) == LUKS2_OK);
    luks2_free(l);
    memcpy(good, d.b, DISK);
    disk_apart(&d);
    d.syncs = 0;
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_remove(l, 0) == LUKS2_OK);
    luks2_free(l);
    const int last = d.syncs;                                                 /* the area's */
    for (uint64_t x = 2 * HS; x < 2 * HS + 258048; x++) z &= !d.med[x];
    check(z, "a removed key goes from the disk");
    memcpy(d.b, good, DISK); memcpy(d.med, good, DISK);
    d.syncs = 0; d.sync_fail = last;
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_remove(l, 0) != LUKS2_OK);
    luks2_free(l);
    check(area_is(d.med, good, 0) && !area_is(d.b, good, 0), "zeros in memory, the removed key on the disk");
    d.sync_fail = 0;
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_remove(l, 1) == LUKS2_OK);
    luks2_free(l);
    z = 1;
    for (uint64_t x = 2 * HS; x < 2 * HS + 2 * 258048; x++) z &= !d.med[x];
    check(z, "the next one that is removed clears both");
    free(good);
    disk_free(&d);
}

/* ---- a disk that fails in the middle of a change: the way the person was told works opens the safe that is on the disk ---- */
typedef struct { Disk *d; int n, from, to, took, kind, hits; } Bad; /* writes and syncs are counted together; from..to fail: all (kind 0),
                                                                 * the syncs (1) or the writes (2). took: what of a sync that
                                                                 * fails the disk has: 0 nothing, 1 all of it, 2 every other block, 3 the first half */
static int b_read(void *c, uint64_t off, void *buf, size_t len) { return m_read(((Bad *)c)->d, off, buf, len); }
static int b_fails(Bad *b, int not) { int y = ++b->n >= b->from && b->n <= b->to && b->kind != not; b->hits += y; return y; }
static int b_write(void *c, uint64_t off, const void *buf, size_t len) { Bad *b = c; return b_fails(b, 1) ? -1 : m_write(b->d, off, buf, len); }
static int b_sync(void *c) {
    Bad *b = c;
    Disk *d = b->d;
    int all = 0, k = 0;
    if (!b_fails(b, 2)) return m_sync(d);
    for (uint64_t p = 0; p < DISK / PG; p++) all += d->dirty[p];
    for (uint64_t p = 0; p < DISK / PG; p++) if (d->dirty[p]) {
        if (b->took == 1 || (b->took == 2 && k % 2) || (b->took == 3 && k < all / 2)) memcpy(d->med + p * PG, d->b + p * PG, PG);
        d->dirty[p] = 0;
        k++;
    }
    return -1;
}
static uint64_t b_data(void *c, uint64_t off, uint64_t *to) { return m_data(((Bad *)c)->d, off, to); }

static int way_in(const L2 *l, const uint8_t *disk, const uint8_t *ref, int slot) {
    L2SlotInfo s[L2_MAX_SLOTS];
    int y = 0;
    for (int i = luks2_slots(l, s); i-- > 0;) y |= s[i].slot == slot && s[i].usable;
    return y && area_is(disk, ref, slot);
}
static int opens(const L2 *l, const L2Key *k, const uint8_t *vk) {           /* a recovery key, in any slot but the old one's */
    L2SlotInfo s[L2_MAX_SLOTS];
    uint8_t got[64];
    for (int i = luks2_slots(l, s); i-- > 0;) if (s[i].type == L2S_RECOVERY && s[i].slot != 1 && !luks2_open(l, k, s[i].slot, got, NULL)) return !memcmp(got, vk, 64);
    return 0;
}

static void failing(void) {
    Disk d, m = { 0 };
    disk_new(&d);
    L2Io io = disk_holes(&d), mio = disk_io(&m);
    uint8_t *good = malloc(DISK), *start = malloc(DISK), *used = malloc(DISK / PG), vk[64];
    L2 *l = NULL;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f), old = rec("AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA"), neu = rec("ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH");
    CHECK(luks2_create(&io, 4096, &a, NULL, vk, &l) == LUKS2_OK && luks2_add(l, vk, &old, NULL, NULL) == LUKS2_OK);
    luks2_free(l);
    memcpy(good, d.b, DISK);
    disk_apart(&d);
    enum { ADD, REMOVE, RENEW, WHERE = 2 * HS + 4 * 258048 };      /* WHERE: nothing is written after it */
    int runs = 0, seen[3][4] = { { 0 } };                        /* by step: done, done and something left, nothing changed, not known */
    static const int lens[] = { 1, 2, 3, 1 << 20 };        /* one that fails, some in a row, and all from there on */
    for (int broken = 0; broken < 3; broken++) {
        memcpy(start, good, DISK);
        if (broken) start[(broken - 1) * HS + 4100] ^= 1;
        memcpy(d.b, start, DISK);
        io = disk_holes(&d);
        memcpy(used, d.used, DISK / PG);
        for (int step = ADD; step <= RENEW; step++) {
            int steps = 0;
            for (int at = 0; at <= steps; at++)
                for (size_t len = 0; len < (at ? sizeof lens / sizeof *lens : 1); len++)
                    for (int kind = 0; kind < (at ? 3 : 1); kind++)
                    for (int took = 0; took < (at && kind == 1 ? 4 : 1); took++) {
                        if (broken && lens[len] != 1 && lens[len] != 3) continue;
                        Bad b = { &d, 0, at ? at : INT_MAX, at ? at + lens[len] - 1 : INT_MAX, took, kind, 0 };
                        L2Io bio = { .ctx = &b, .read = b_read, .write = b_write, .sync = b_sync, .data = b_data, .size = DISK };
                        memcpy(d.b, start, WHERE); memcpy(d.med, start, WHERE); memcpy(d.used, used, DISK / PG);
                        memset(d.dirty, 0, DISK / PG);
                        if (luks2_load(&bio, 0, &l, NULL)) { check(0, "it loads before"); continue; }
                        int left = LUKS2_OK, r = step == ADD ? luks2_add(l, vk, &neu, NULL, NULL) : step == REMOVE ? luks2_remove(l, 1) : luks2_renew_recovery(l, vk, &neu, &left);
                        L2SlotInfo si[L2_MAX_SLOTS];
                        const int says = luks2_slots(l, si);
                        luks2_free(l);
                        if (!at) { steps = b.n; check(r == LUKS2_OK && !left, "nothing fails"); }
                        else if (!b.hits) { continue; }                          /* (the same as with no failure) */
                        runs++;
                        /* the computer starts again: only what is on the disk */
                        char what[160];
                        snprintf(what, sizeof what, "copy %d broken, step %d, from %d, %d in a row, kind %d, took %d: r %d left %d", broken, step, at, lens[len], kind, took, r, left);
                        m.b = d.med;
                        L2 *x = NULL, *c = NULL;
                        if (luks2_load(&mio, 0, &x, NULL) || luks2_load(&bio, 0, &c, NULL)) { check(0, what); luks2_free(x); luks2_free(c); continue; }
                        L2Info xi, ci;
                        luks2_info(x, &xi); luks2_info(c, &ci);
                        /* the ways that were there: listed, with the area they were seen to open with (cuts() does the same). The new one: opened for real */
                        const int o = way_in(x, d.med, start, 1), n = opens(x, &neu, vk);
                        int ok = way_in(x, d.med, start, 0), done = r == LUKS2_OK || r == LUKS2_ELEFT;
                        const int clean = area_is(d.med, start, 1);                            /* the old key's area as it was */
                        if (step == ADD) ok &= o && (done ? n : r == LUKS2_EUNSURE || !n);
                        if (step == REMOVE) ok &= done ? !o : r == LUKS2_EUNSURE || o;
                        if (step == RENEW) ok &= done ? n && (left == LUKS2_EUNSURE || !o) : o && (r == LUKS2_EUNSURE || !n);
                        if (step != ADD && r == LUKS2_OK && !left) ok &= !clean;
                        /* what the sheet reads next, with the computer's memory: the same ways; and what the call left in l */
                        const int sure = r != LUKS2_EUNSURE && left != LUKS2_EUNSURE;
                        ok &= !sure || (says == ci.nslots && ci.nslots == xi.nslots);
                        check(ok, what);
                        seen[step][r == LUKS2_EUNSURE ? 3 : !done ? 2 : r == LUKS2_ELEFT || left ? 1 : 0]++;
                        luks2_free(x);
                        /* the disk is well again, and so is the safe after one more change */
                        b.from = b.to = INT_MAX;
                        ok = !luks2_repair(c);
                        luks2_info(c, &ci);
                        luks2_free(c);
                        x = NULL;
                        ok &= !luks2_load(&mio, 0, &x, NULL) && way_in(x, d.med, start, 0) && (!done || step == REMOVE || opens(x, &neu, vk)) && !ci.one_copy;
                        if (x) { luks2_info(x, &xi); ok &= !xi.one_copy; }        /* both, on the disk: whatever the computer remembered of them */
                        check(ok, what);
                        luks2_free(x);
                    }
        }
    }
    printf("  failing disks tried: %d\n", runs);
    for (int i = 0; i < 3; i++) printf("    %s: done %d, something left %d, nothing changed %d, not known %d\n", i == ADD ? "add" : i == REMOVE ? "remove" : "renew", seen[i][0], seen[i][1], seen[i][2], seen[i][3]);
    for (int i = 0; i < 3; i++) check(seen[i][0] && (i == ADD || seen[i][1]) && seen[i][2] && seen[i][3], "every answer was seen");
    free(good); free(start); free(used);
    disk_free(&d);
}

/* ================= lord-vault ends in the middle, the computer goes on; and then the power goes ================= */

/* What is written stays in the computer's memory (b) when the program that wrote it ends, and the next one reads it from there, though the disk
 * (med) may have none of it yet, or any part. So each run of the library here ends where it is told to, and at every write and sync of
 * the next one every disk that a cut could leave is looked at: any part of what wasn't waited for. */
enum { T_ADD, T_REMOVE, T_RENEW, T_REPAIR, T_OPEN, T_N, AREA = 258048, SLOTS = 8, HAS = 2 * HS + SLOTS * AREA };
static const char *const TN[] = { "add", "remove", "renew", "repair", "open" };
typedef struct { uint8_t b[HAS], med[HAS], dirty[HAS / PG]; } World;
typedef struct {
    World w;
    int n, reads;                              /* writes and syncs so far; reads */
    int last[2];                               /* the last write of each header copy */
    unsigned mask;                             /* took 5: which of the blocks waited for, in their order, a sync that fails has put on the disk */
    int die, part, dead;                       /* the program ends at that one: a write that had put nothing in memory yet (0), half (1) or all of it (2), but never a sync, unless it is one that fails */
    int bad, bad_to, took, only;               /* the writes and syncs from bad to bad_to fail (only: just the syncs); took: as in Bad */
    int drop;                                  /* before that read, the clean pages are dropped from memory: they are read from the disk again */
    void (*cut)(void);                         /* looks at what a cut would leave now */
    int mute;                                  /* the header copies (1, 2) that the disk doesn't give until they are written again */
} Mach;
static Mach *mc;
static long images;
/* The disk can be asked what it has, past the computer's memory (L2Io.disk): then a sector that is being written when the power goes may be left with
 * neither its old bytes nor the new ones, or be one that can't be read, and nothing may be lost with it. Without that, only old and new sectors */
static int asks = 1;
/* a block that was left so: it isn't read, until it is written again */
static void ruin(uint8_t *page, int hard) { if (hard) memset(page, 0xee, PG); else for (int i = 0, s = (int)(rnd() % 8); i < 512; i++) page[s * 512 + i] = (uint8_t)rnd(); }
static int ruined(const uint8_t *page) { for (int i = 0; i < 64; i++) if (page[i] != 0xee) return 0; return 1; }

static int c_read(void *c, uint64_t off, void *buf, size_t len) {
    (void)c;
    if (++mc->reads == mc->drop) for (int p = 0; p < HAS / (int)PG; p++) if (!mc->w.dirty[p]) memcpy(mc->w.b + p * PG, mc->w.med + p * PG, PG);
    size_t k = off >= HAS ? 0 : len < HAS - off ? len : (size_t)(HAS - off);
    for (uint64_t p = off / PG; k && p <= (off + k - 1) / PG; p++) if (ruined(mc->w.b + p * PG)) return -1;
    memcpy(buf, mc->w.b + off, k);
    memset((uint8_t *)buf + k, 0, len - k);
    return 0;
}
static int c_step(int sync) { if (!mc->dead) { mc->n++; if (mc->cut) mc->cut(); } return mc->bad && mc->n >= mc->bad && mc->n <= mc->bad_to && (sync || !mc->only); }
static int c_write(void *c, uint64_t off, const void *buf, size_t len) {
    (void)c;
    int fails = c_step(0);
    if (mc->dead) return -1;
    if (off < 2 * HS) mc->last[off / HS] = mc->n;
    size_t k = len;
    if (mc->n == mc->die) mc->dead = 1;
    if (fails) return -1;
    if (mc->dead) { k = mc->part == 0 ? 0 : mc->part == 1 ? len / 2 / PG * PG : len; }
    if (off >= HAS) return mc->dead ? -1 : 0;                /* (nothing of this test's is there) */
    if (k > HAS - off) k = HAS - off;
    memcpy(mc->w.b + off, buf, k);
    for (uint64_t p = off / PG; k && p <= (off + k - 1) / PG; p++) mc->w.dirty[p] = 1;
    return mc->dead ? -1 : 0;
}
static int c_sync(void *c) {
    (void)c;
    int fails = c_step(1), all = 0, k = 0;
    if (mc->dead) return -1;
    if (mc->n == mc->die) mc->dead = 1;
    if (mc->dead && !fails) return -1;
    for (int p = 0; p < HAS / (int)PG; p++) all += mc->w.dirty[p];
    for (int p = 0; p < HAS / (int)PG; p++) if (mc->w.dirty[p]) {
        if (!fails || mc->took == 1 || (mc->took == 2 && k % 2) || (mc->took == 3 && k < all / 2) || (mc->took == 4 && rnd() % 2) || (mc->took == 5 && mc->mask >> k & 1)) memcpy(mc->w.med + p * PG, mc->w.b + p * PG, PG);
        if (fails && mc->took == 6) ruin(mc->w.med + p * PG, (int)(rnd() % 2));
        mc->w.dirty[p] = 0;
        k++;
    }
    return fails ? -1 : 0;
}
/* what is still only in memory there is written first, as Linux does */
static int c_disk(void *c, uint64_t off, void *buf, size_t len) {
    (void)c;
    if (!asks) return 1;
    if (off + len > HAS || (off < 2 * HS && mc->mute >> (off / HS) & 1)) return -1;
    for (uint64_t p = off / PG; p < (off + len) / PG; p++) {
        if (mc->w.dirty[p] && !mc->dead) { memcpy(mc->w.med + p * PG, mc->w.b + p * PG, PG); mc->w.dirty[p] = 0; }
        if (ruined(mc->w.med + p * PG)) return -1;
    }
    memcpy(buf, mc->w.med + off, len);
    return 0;
}
/* a hole: a block that never had anything, in memory or on the disk */
static int c_hole(uint64_t p) { static const uint8_t none[PG]; return !memcmp(mc->w.b + p * PG, none, PG) && !memcmp(mc->w.med + p * PG, none, PG); }
static uint64_t c_data(void *c, uint64_t off, uint64_t *to) {
    (void)c;
    uint64_t p = off / PG, e;
    while (p < HAS / PG && c_hole(p)) p++;
    for (e = p; e < HAS / PG && !c_hole(e);) e++;
    *to = e * PG;
    return p >= HAS / PG ? DISK : p * PG > off ? p * PG : off;
}
static const L2Io CIO = { .read = c_read, .write = c_write, .sync = c_sync, .disk = c_disk, .data = c_data, .size = DISK };
static int i_read(void *c, uint64_t off, void *buf, size_t len) { if (off + len > 2 * HS) return -1; memcpy(buf, (uint8_t *)c + off, len); return 0; }

/* the ways of a safe, as this test knows them: the slot, the bytes of its area, and what the person was told of it */
enum { W_GONE, W_IN, W_MAYBE };
typedef struct { int slot, st, aim, whole; uint8_t *area; } Kept; /* aim: the change under way is about it */
static Kept ways[64];
static int nways;
static char ctx_text[200];

/* its area is as it was, in memory and on the disk (then any part of the one over the other is it too). Asked once for each cut */
static void areas_now(void) {
    for (int i = 0; i < nways; i++) {
        const size_t at = 2 * HS + (size_t)ways[i].slot * AREA;
        ways[i].whole = ways[i].st != W_MAYBE && !memcmp(mc->w.b + at, ways[i].area, AREA) && !memcmp(mc->w.med + at, ways[i].area, AREA);
    }
}
static int kept_in(const L2SlotInfo *s, int n, const Kept *k) { int y = 0; for (int i = 0; i < n; i++) y |= s[i].slot == k->slot; return y && k->whole; }
static int look_at(uint8_t *img, int during) {
    L2Io io = { .ctx = img, .read = i_read, .size = DISK };
    L2 *l = NULL;
    images++;
    if (luks2_load(&io, 0, &l, NULL)) return 1;
    L2SlotInfo s[L2_MAX_SLOTS];
    int n = luks2_slots(l, s), bad = 0;
    luks2_free(l);
    for (int i = 0; i < nways; i++) {
        if (ways[i].st == W_MAYBE || (during && ways[i].aim)) continue;
        if (kept_in(s, n, &ways[i]) != (ways[i].st == W_IN)) bad = 2;
    }
    return bad;
}
/* Every header a cut could leave now. The 512-byte sectors that are dirty and differ get to the disk or not, each by itself, so each copy is what the disk
 * has, what memory has, or a mix of the two, which its checksum doesn't let through (cuts() looks at many): these three, with the three of the other copy.
 * In the place of the mix, a sector with anything in it, also in a copy that gets the bytes it has (asks) */
static int look_all(int during) {
    static uint8_t img[2 * HS];
    int sec[2][32], n[2] = { 0, 0 }, wet[2] = { 0, 0 }, bad = 0;
    areas_now();
    for (int c = 0; c < 2; c++) for (int s = c * 32; s < c * 32 + 32; s++) if (mc->w.dirty[s / 8] && memcmp(mc->w.b + s * 512, mc->w.med + s * 512, 512)) sec[c][n[c]++] = s;
    for (int p = 0; p < 8; p++) if (mc->w.dirty[p]) wet[p / 4] |= 1 << p;
    for (int x = 0; x < 9 && !bad; x++) {
        const int how[2] = { x % 3, x / 3 };
        if ((how[0] && (asks && how[0] == 2 ? !wet[0] : n[0] < how[0])) || (how[1] && (asks && how[1] == 2 ? !wet[1] : n[1] < how[1]))) continue;       /* nothing differs; or one sector, which can't be a mix */
        memcpy(img, mc->w.med, sizeof img);
        for (int c = 0; c < 2; c++) {
            uint32_t m = how[c] == 1 ? ~0u : 0;
            if (asks && how[c] == 2) { int p; do p = c * 4 + (int)(rnd() % 4); while (!(wet[c] >> p & 1)); ruin(img + p * PG, 0); continue; }
            while (how[c] == 2 && (!(m & ((1u << n[c]) - 1)) || (m & ((1u << n[c]) - 1)) == (1u << n[c]) - 1)) m = rnd();
            for (int i = 0; i < n[c]; i++) if (m >> i & 1) memcpy(img + sec[c][i] * 512, mc->w.b + sec[c][i] * 512, 512);
        }
        bad = look_at(img, during);
    }
    return bad;
}
static int cut_bad, seen_n;
static void at_cut(void) { if (!cut_bad && (cut_bad = look_all(1))) seen_n = mc->n; }

static uint8_t WVK[64];
static int run_change(int what, int slot, int *left, int *made) {
    static char code[48];
    L2 *l = NULL;
    int r = luks2_load(&CIO, 0, &l, NULL);
    *left = 0; *made = -1;
    if (r) return r;
    luks2_recovery_new(code);
    L2Key k = rec(code);
    L2Info i;
    luks2_info(l, &i);
    if (what == T_ADD) r = luks2_add(l, WVK, &k, NULL, made);
    else if (what == T_REMOVE) r = luks2_remove(l, slot);
    else if (what == T_RENEW) {
        int before[L2_MAX_SLOTS] = { 0 };
        L2SlotInfo s[L2_MAX_SLOTS];
        for (int j = luks2_slots(l, s); j-- > 0;) before[s[j].slot] = 1;
        r = luks2_renew_recovery(l, WVK, &k, left);
        for (int j = luks2_slots(l, s); j-- > 0;) if (!before[s[j].slot]) *made = s[j].slot;
    }
    else if (what == T_REPAIR || i.one_copy) r = luks2_repair(l);
    luks2_free(l);
    return r;
}
static void way_new(int slot, int st) {
    ways[nways] = (Kept){ slot, st, 0, 0, malloc(AREA) };
    memcpy(ways[nways++].area, mc->w.b + 2 * HS + (size_t)slot * AREA, AREA);
}
static void ways_free(int from) { while (nways > from) free(ways[--nways].area); }
/* slot -1: none; -2: every one but slot 0's (a new recovery key takes the place of the others) */
static void aim_at(int slot) { for (int i = 0; i < nways; i++) ways[i].aim = slot == -2 ? ways[i].slot != 0 : ways[i].slot == slot; }
/* what the person knows of them after an answer; told 0: none came */
static void told(int what, int answered, int r, int left, int made) {
    for (int i = 0; i < nways; i++) {
        if (!ways[i].aim || ways[i].st == W_GONE) continue;
        if (!answered || (what == T_REMOVE && r == LUKS2_EUNSURE) || (what == T_RENEW && !r && left == LUKS2_EUNSURE)) ways[i].st = W_MAYBE;
        else if (!r || r == LUKS2_ELEFT) ways[i].st = W_GONE;
    }
    if (answered && !r && made >= 0 && nways < 60) way_new(made, W_IN);
    for (int i = 0; i < nways; i++) ways[i].aim = 0;
}
static int both_good(void) {                   /* on the disk */
    L2Io io = { .ctx = mc->w.med, .read = i_read, .size = DISK };
    L2 *l = NULL;
    L2Info i = { .one_copy = 1 };
    if (!luks2_load(&io, 0, &l, NULL)) luks2_info(l, &i);
    luks2_free(l);
    return !i.one_copy;
}

/* Every header that the blocks not waited for can leave, in any order: all of them, not some */
static int orders_n, orders_gone;
static void every_order(void) {
    static uint8_t img[2 * HS];
    int p[8], n = 0;
    for (int i = 0; i < 2 * HS / (int)PG; i++) if (mc->w.dirty[i]) p[n++] = i;
    for (unsigned m = 0; m < 1u << n; m++) {
        memcpy(img, mc->w.med, sizeof img);
        for (int i = 0; i < n; i++) if (m >> i & 1) memcpy(img + p[i] * PG, mc->w.b + p[i] * PG, PG);
        L2Io io = { .ctx = img, .read = i_read, .size = DISK };
        L2 *l = NULL;
        orders_n++;
        if (luks2_load(&io, 0, &l, NULL)) orders_gone++;
        luks2_free(l);
    }
}
/* The cases a review of 564b3ef43 found, one by one, where both copies were lost (the third, sequences of changes on a disk that fails, is sequences()) */
static void reviewed(void) {
    static Mach m;
    static World start, mid;
    mc = &m;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f);
    L2 *l = NULL;
    int left, made;
    memset(&m, 0, sizeof m);
    CHECK(!luks2_create(&CIO, 4096, &a, NULL, WVK, &l));
    luks2_free(l);
    CHECK(!run_change(T_ADD, 0, &left, &made));
    memcpy(m.w.med, m.w.b, HAS); memset(m.w.dirty, 0, sizeof m.w.dirty);
    start = m.w;
    m = (Mach){ .w = start };
    CHECK(!run_change(T_ADD, 0, &left, &made));
    const int last[2] = { m.last[0], m.last[1] };
    /* 1. lord-vault ended after writing a copy, before it was waited for; then another change, or the safe is opened, and the power goes in it */
    for (int c = 0; c < 2; c++) for (int then = T_REMOVE; then <= T_OPEN; then++) {
        m = (Mach){ .w = start, .die = last[c], .part = 2 };
        run_change(T_ADD, 0, &left, &made);
        check(m.dead, "it ended there");
        mid = m.w;
        m = (Mach){ .w = mid, .cut = every_order };
        orders_n = orders_gone = 0;
        int r = run_change(then, 1, &left, &made);
        every_order();
        snprintf(ctx_text, sizeof ctx_text, "review 1: ended after writing copy %d, then %s: %d of %d leave no header", c + 1, TN[then], orders_gone, orders_n);
        check(!r && orders_n && !orders_gone, ctx_text);
    }
    /* 2. no cut: the first copy's sync failed and lord-vault ended there; the safe is opened and what it writes isn't taken well either; the computer restarts */
    int gone = 0, opens = 0;
    for (unsigned x = 0; x < 256; x++) {
        m = (Mach){ .w = start, .die = last[0] + 1, .bad = last[0] + 1, .bad_to = last[0] + 1, .took = 5, .mask = x & 15 };
        run_change(T_ADD, 0, &left, &made);
        mid = m.w;
        m = (Mach){ .w = mid, .bad = 1, .bad_to = INT_MAX, .only = 1, .took = 5, .mask = x >> 4 };
        l = NULL;
        opens += !luks2_load(&CIO, 0, &l, NULL);
        luks2_free(l);
        run_change(T_REPAIR, 0, &left, &made);
        L2Io io = { .ctx = m.w.med, .read = i_read, .size = DISK };
        l = NULL;
        gone += luks2_load(&io, 0, &l, NULL) != 0;
        luks2_free(l);
    }
    snprintf(ctx_text, sizeof ctx_text, "review 2: opened before the restart %d of 256, and after it no header in %d", opens, gone);
    check(opens == 256 && !gone, ctx_text);
}

/* The second review's (storm.c with garbage): one copy is bad, the other is the only good one, and the power goes while the safe is opened or changed. Each
 * sector that is being written, alone, is left with something that is neither old nor new. chain.c is dies() with a third change (chained()), and conc.c is two_programs() */
static void one_ruined(void) {
    static uint8_t img[2 * HS];
    for (int p = 0; p < 8; p++) for (int s = 0; mc->w.dirty[p] && s < 8; s++) for (int rest = 0; rest < 2; rest++) {
        memcpy(img, mc->w.med, sizeof img);
        for (int q = 0; q < 8 && rest; q++) if (mc->w.dirty[q]) memcpy(img + q * PG, mc->w.b + q * PG, PG);
        memset(img + p * PG + s * 512, 0x55, 512);
        L2Io io = { .ctx = img, .read = i_read, .size = DISK };
        L2 *l = NULL;
        orders_n++;
        if (luks2_load(&io, 0, &l, NULL)) orders_gone++;
        luks2_free(l);
    }
}
static void only_good_one(void) {
    static Mach m;
    static World start;
    mc = &m;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f);
    L2 *l = NULL;
    int left, made;
    memset(&m, 0, sizeof m);
    CHECK(!luks2_create(&CIO, 4096, &a, NULL, WVK, &l));
    luks2_free(l);
    CHECK(!run_change(T_ADD, 0, &left, &made));
    memcpy(m.w.med, m.w.b, HAS); memset(m.w.dirty, 0, sizeof m.w.dirty);
    start = m.w;
    for (int c = 0; c < 2; c++) for (int hard = 0; hard < 2; hard++) for (int then = T_ADD; then <= T_OPEN; then++) {
        m = (Mach){ .w = start, .cut = one_ruined };
        ruin(m.w.b + (c * 4 + 1) * PG, hard);
        memcpy(m.w.med + (c * 4 + 1) * PG, m.w.b + (c * 4 + 1) * PG, PG);
        orders_n = orders_gone = 0;
        int r = run_change(then, 1, &left, &made);
        one_ruined();
        snprintf(ctx_text, sizeof ctx_text, "review 3: only copy %d is good, then %s: %d of %d leave no header (r %d)", 2 - c, TN[then], orders_gone, orders_n, r);
        check(!r && orders_n && !orders_gone && both_good(), ctx_text);
    }
    /* what each place of the disk has, while memory has the same good header in both: that one, an older one, none, or the disk doesn't say (it is that one all
     * the same). Nothing is lost, and if neither can be written without risk, nothing is */
    enum { SAME, OLDER, NONE, MUTE };
    static World newer;
    m = (Mach){ .w = start };
    CHECK(!run_change(T_ADD, 0, &left, &made));
    memcpy(m.w.med, m.w.b, HAS); memset(m.w.dirty, 0, sizeof m.w.dirty);
    newer = m.w;
    for (int x = 0; x < 16; x++) for (int then = T_ADD; then <= T_REPAIR; then++) {
        const int has[2] = { x / 4, x % 4 };
        m = (Mach){ .w = newer, .cut = one_ruined };
        int good = 0, no = 0;
        for (int c = 0; c < 2; c++) {
            if (has[c] == OLDER) memcpy(m.w.med + c * HS, start.med + c * HS, HS);
            if (has[c] == NONE) memset(m.w.med + c * HS, 0x55, HS);
            if (has[c] == MUTE) m.mute |= 1 << c;
            good += has[c] != NONE;
            no |= has[c] == MUTE && (has[!c] == MUTE || has[!c] == NONE);
        }
        /* a mute one beside a place with none: that place is the one to write, and then the mute one */
        if (has[0] + has[1] == NONE + MUTE) no = 0;
        orders_n = orders_gone = 0;
        int r = run_change(then, 1, &left, &made);
        snprintf(ctx_text, sizeof ctx_text, "the disk has %d and %d, then %s: %d of %d leave no header (r %d, %d writes and syncs)", has[0], has[1], TN[then], orders_gone, orders_n, r, m.n);
        check((!good || !orders_gone) && (no ? r == LUKS2_EIO && m.n == 1 && !memcmp(m.w.med, newer.med, HS) : !r && both_good()), ctx_text);
    }
}

/* two in a row: the first ends, or its disk fails, at each of its steps; and at each step of the second the power goes */
static void dies(void) {
    static Mach m;
    static World start, mid;
    mc = &m;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f);
    L2 *l = NULL;
    memset(&m, 0, sizeof m);
    CHECK(!luks2_create(&CIO, 4096, &a, NULL, WVK, &l));
    luks2_free(l);
    way_new(0, W_IN);
    for (int i = 0; i < 2; i++) { int left, made; CHECK(!run_change(T_ADD, 0, &left, &made) && made == i + 1); way_new(made, W_IN); }
    memset(m.w.dirty, 0, sizeof m.w.dirty);
    CHECK(!memcmp(m.w.b, m.w.med, HAS));
    start = m.w;
    int runs = 0, lost[T_N][T_N] = { { 0 } }, other = 0, unsure = 0, dropped = 0;
    for (int one = 0; one < T_N; one++) {
        int steps = 0, left, made;
        m = (Mach){ .w = start };
        CHECK(!run_change(one, 1, &left, &made));
        steps = m.n;
        /* how the first goes: it ends at step `at`, or its disk fails there, or there and it ends, or from there on */
        static const struct { int part, fails, ends, on, took, only; } HOW[] = { { 0, 0, 1, 0, 0, 0 }, { 1, 0, 1, 0, 0, 0 }, { 2, 0, 1, 0, 0, 0 }, { 0, 1, 0, 0, 0, 0 }, { 0, 1, 0, 0, 1, 0 }, { 0, 1, 0, 0, 2, 0 },
            { 0, 1, 0, 0, 3, 0 }, { 0, 1, 1, 0, 2, 0 }, { 0, 1, 1, 0, 3, 0 }, { 0, 1, 0, 1, 0, 0 }, { 0, 1, 0, 1, 3, 1 }, { 0, 1, 0, 0, 6, 0 }, { 0, 1, 1, 0, 6, 0 } };
        /* and how the disk of the one after it does: well; or it fails too: all of it, its syncs, or its first sync */
        static const struct { int bad, bad_to, took, only; } THEN[] = { { 0, 0, 0, 0 }, { 1, INT_MAX, 0, 0 }, { 1, INT_MAX, 2, 1 }, { 1, INT_MAX, 3, 1 }, { 2, 2, 2, 1 }, { 2, INT_MAX, 6, 1 } };
        for (int at = 1; at <= steps; at++) for (int how = 0; how < (int)(sizeof HOW / sizeof *HOW) - (asks ? 0 : 2); how++) {
            const int fails = HOW[how].fails, took = HOW[how].took;
            m = (Mach){ .w = start };
            if (HOW[how].ends) { m.die = at; m.part = HOW[how].part; }
            if (fails) { m.bad = at; m.bad_to = HOW[how].on ? INT_MAX : at; m.took = took; m.only = HOW[how].only; }
            ways_free(3);
            for (int i = 0; i < 3; i++) ways[i].st = W_IN;
            aim_at(one == T_REMOVE ? 1 : one == T_RENEW ? -2 : -1);
            cut_bad = 0; m.cut = at_cut;
            int r = run_change(one, 1, &left, &made);
            check(!cut_bad, "a cut in the first change");
            m.cut = NULL;
            told(one, !m.dead, r, left, made);
            unsure += r == LUKS2_EUNSURE;
            mid = m.w;
            areas_now();
            if (fails && look_at(m.w.med, 0)) check(0, "the first change's answer isn't what the disk has");
            /* (what is dropped matters where the disk has a part of what memory has) */
            for (int two = 0; two < T_N; two++) for (int drop = 0; drop < (fails && !HOW[how].on && took >= 2 && two == T_REPAIR ? 9 : 1); drop++) for (int worse = 0; worse < (two == T_REPAIR && !drop ? 5 + asks : 1); worse++) {
                m = (Mach){ .w = mid, .drop = drop, .bad = THEN[worse].bad, .bad_to = THEN[worse].bad_to, .took = THEN[worse].took, .only = THEN[worse].only };
                aim_at(two == T_REMOVE ? 2 : two == T_RENEW ? -2 : -1);
                cut_bad = 0; m.cut = at_cut;
                r = run_change(two, 2, &left, &made);
                runs++; dropped += !!drop;
                if (!cut_bad && look_all(1)) { cut_bad = 1; seen_n = m.n; }
                if (cut_bad == 1) lost[one][two]++; else other += cut_bad;
                snprintf(ctx_text, sizeof ctx_text, "%s at %d (%d), then %s, drop %d, worse %d: a cut at %d leaves %s", TN[one], at, how, TN[two], drop, worse, seen_n, cut_bad == 1 ? "no header" : "other ways");
                check(!cut_bad, ctx_text);
                /* and with nothing else in its way, it is made, in both copies */
                snprintf(ctx_text, sizeof ctx_text, "%s at %d (%d), then %s, drop %d: r %d", TN[one], at, how, TN[two], drop, r);
                if (!drop && !worse) check(two == T_OPEN || r == LUKS2_ENOSLOT || (!r && both_good()), ctx_text);
                else { areas_now(); check(!look_at(m.w.med, 1), ctx_text); }
            }
        }
    }
    printf("  ended or failing, and then a cut: %d pairs (%d with pages dropped), %ld disks looked at; first change not known %d\n", runs, dropped, images, unsure);
    for (int i = 0; i < T_N; i++) for (int j = 0; j < T_N; j++) if (lost[i][j]) printf("    %s, then %s: %d leave no header\n", TN[i], TN[j], lost[i][j]);
    CHECK(runs > 1000 && unsure);
    ways_free(0);
}

/* a safe with a security key's way, 0, and a recovery key, 1: on the disk, and nothing on its way */
static void two_ways(World *w) {
    int left, made;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f);
    L2 *l = NULL;
    memset(mc, 0, sizeof *mc);
    CHECK(!luks2_create(&CIO, 4096, &a, NULL, WVK, &l));
    luks2_free(l);
    CHECK(!run_change(T_ADD, 0, &left, &made));
    memcpy(mc->w.med, mc->w.b, HAS); memset(mc->w.dirty, 0, sizeof mc->w.dirty);
    *w = mc->w;
}
static int gone_cut;
static void at_cut_header(void) { gone_cut += look_all(1) == 1; }

/* chain.c: a third change after two that ended, or whose disk failed, each at each of its steps. One header at least is left at every one of the third's steps */
static void chained(void) {
    static Mach m;
    static World start, one, two;
    mc = &m;
    two_ways(&start);
    ways_free(0);
    /* it ends before a write, in the middle or after it; the disk fails, with none or some of it taken, or ruined; and that and it ends */
    static const struct { int part, fails, ends, took; } H[] = { { 0, 0, 1, 0 }, { 1, 0, 1, 0 }, { 2, 0, 1, 0 }, { 0, 1, 0, 0 }, { 0, 1, 0, 2 }, { 0, 1, 1, 2 }, { 0, 1, 1, 6 } };
    const int kinds = 6 + asks, what[] = { T_ADD, T_REMOVE, T_REPAIR };
    int left, made, runs = 0, skip = 0;
    for (int x = 0; x < 3; x++) for (int h1 = 0; h1 < kinds; h1++) for (int at1 = 1, more1 = 1; more1; at1++) {
        m = (Mach){ .w = start, .part = H[h1].part, .took = H[h1].took };
        if (H[h1].ends) m.die = at1;
        if (H[h1].fails) m.bad = m.bad_to = at1;
        run_change(what[x], 1, &left, &made);
        more1 = m.n >= at1;
        one = m.w;
        for (int y = 0; y < 3; y++) for (int h2 = 0; h2 < kinds; h2++) for (int at2 = 1, more2 = 1; more2 && at2 < 20; at2++) {
            if (skip++ % 3) continue;
            m = (Mach){ .w = one, .part = H[h2].part, .took = H[h2].took, .cut = at_cut_header };
            if (H[h2].ends) m.die = at2;
            if (H[h2].fails) m.bad = m.bad_to = at2;
            gone_cut = 0;
            run_change(what[y], 1, &left, &made);
            more2 = m.n >= at2;
            two = m.w;
            for (int z = 0; z < 3; z++) {
                m = (Mach){ .w = two, .cut = at_cut_header };
                run_change(what[z], 1, &left, &made);
                at_cut_header();
                runs++;
            }
            snprintf(ctx_text, sizeof ctx_text, "three in a row: %s at %d (%d), %s at %d (%d), and another: %d cuts leave no header", TN[what[x]], at1, h1, TN[what[y]], at2, h2, gone_cut);
            check(!gone_cut, ctx_text);
        }
    }
    printf("  three in a row: %d\n", runs);
    CHECK(runs > 1000);
}

/* conc.c: another program changes the same file in the middle of a change. Which of the two changes stays isn't said here: no cut leaves the safe without a header */
static int other_at, other_what, in_other;
static void at_other(void) {
    at_cut_header();
    if (in_other || mc->n != other_at) return;
    int left, made;
    in_other = 1;
    run_change(other_what, 1, &left, &made);
    in_other = 0;
    other_at = -1;
}
static void two_programs(void) {
    static Mach m;
    static World start;
    mc = &m;
    two_ways(&start);
    int left, made, runs = 0;
    gone_cut = 0;
    for (int x = T_ADD; x <= T_REPAIR; x++) for (other_what = T_ADD; other_what <= T_REPAIR; other_what++) for (int at = 1;; at++, runs++) {
        m = (Mach){ .w = start, .cut = at_other };
        other_at = at;
        run_change(x, 1, &left, &made);
        if (other_at >= 0) break;
        at_cut_header();
    }
    snprintf(ctx_text, sizeof ctx_text, "two programs on one file: %d cuts leave no header", gone_cut);
    check(runs > 50 && !gone_cut, ctx_text);
}

/* Another program that changes the same file while this one is at a change: whatever its step, what is answered as made is there and opens, and so is what the
 * other one made. Only from the last look at the header to the end of what is written after it (milliseconds) is that the lock's to keep (safe.c hold_file):
 * there it isn't tried. */
typedef struct { Disk *d; int n, at, what, r, busy; char code[48]; } Meet;
static char meet_log[4096];                    /* of a run alone, each step: h the first read of a header, r another one, w a write or a sync */
static uint8_t meet_vk[64];
static void meet_other(Meet *m) {
    L2Io io = disk_io(m->d);
    L2 *l = NULL;
    m->busy = 1;
    luks2_recovery_new(m->code);
    L2Key k = rec(m->code), p = pw("of the other one");
    if (m->what == 2) {                        /* it is making a slot, and has written only its area */
        const uint8_t junk[4096] = { 7 };
        int left;
        uint64_t to = 2 * HS + 3 * AREA;
        CHECK(!luks2_load(&io, 0, &l, NULL));
        L2SlotInfo s[L2_MAX_SLOTS];
        left = luks2_slots(l, s);
        if (left == 4) to = 0;                 /* ours is in the header: this other one wouldn't take that place any more */
        m->r = -1;
        if (to) for (uint64_t i = 0; i < AREA; i += 4096) m_write(m->d, to + i, junk, 4096);
    } else if (!(m->r = luks2_load(&io, 0, &l, NULL))) m->r = m->what ? luks2_add(l, meet_vk, &p, &KDF, NULL) : luks2_add(l, meet_vk, &k, NULL, NULL);
    luks2_free(l);
    m->busy = 0;
}
static void meet_step(Meet *m, char what) {
    if (m->busy) return;
    m->n++;
    if (!m->at && m->n < (int)sizeof meet_log) { meet_log[m->n] = what; meet_log[m->n + 1] = 0; }
    if (m->n == m->at) meet_other(m);
}
static int x_read(void *c, uint64_t off, void *b, size_t n) { Meet *m = c; meet_step(m, n == 4096 && (!off || off == HS) ? 'h' : 'r'); return m_read(m->d, off, b, n); }
static int x_write(void *c, uint64_t off, const void *b, size_t n) { Meet *m = c; meet_step(m, 'w'); return m_write(m->d, off, b, n); }
static int x_sync(void *c) { Meet *m = c; meet_step(m, 'w'); return m_sync(m->d); }
/* is there a look at the header between that step and the next write? or no write any more */
static int looked(int at) {
    int h = 0;
    for (int i = at; meet_log[i]; i++) if (meet_log[i] == 'h') h = 1; else if (meet_log[i] == 'w') return h;
    return 1;
}
static int opens_it(Disk *d, const L2Key *k) {
    L2Io io = disk_io(d);
    L2 *l = NULL;
    uint8_t got[64];
    int ok = !luks2_load(&io, 0, &l, NULL) && !luks2_open(l, k, -1, got, NULL) && !memcmp(got, meet_vk, 64);
    if (!ok && l) ok = !luks2_open(l, k, 2, got, NULL) && !memcmp(got, meet_vk, 64);
    luks2_free(l);
    return ok;
}
static void at_once(void) {
    Disk d;
    disk_new(&d);
    L2Io io = disk_io(&d);
    L2 *l = NULL;
    L2Fido f = fido();
    char code[48], mine[48];
    luks2_recovery_new(code);
    L2Key a = pw("one"), r = rec(code), b = fk(HMAC1, &f), n = rec(mine), np = pw("mine");
    CHECK(!luks2_create(&io, 512, &a, &KDF, meet_vk, &l) && !luks2_add(l, meet_vk, &r, NULL, NULL) && !luks2_add(l, meet_vk, &b, NULL, NULL));
    luks2_free(l);
    uint8_t *start = malloc(DISK);
    memcpy(start, d.b, DISK);
    int tried = 0, both = 0, refused = 0, lost = 0;
    for (int what = 0; what < 3; what++) for (int mine_is = 0; mine_is < 3; mine_is++) for (int at = 0;; at++) {
        if (at && meet_log[at] && !looked(at)) continue;
        Meet m = { .d = &d, .at = at, .what = what, .r = -1 };
        L2Io x = { .ctx = &m, .read = x_read, .write = x_write, .sync = x_sync, .size = DISK };
        memcpy(d.b, start, DISK);
        int left = LUKS2_OK;
        luks2_recovery_new(mine);
        int q = luks2_load(&x, 0, &l, NULL);
        if (!q) q = mine_is == 0 ? luks2_add(l, meet_vk, &np, &KDF, NULL) : mine_is == 1 ? luks2_remove(l, 0) : luks2_renew_recovery(l, meet_vk, &n, &left);
        luks2_free(l); l = NULL;
        if (!at) continue;
        if (m.n < m.at) break;
        tried++;
        const L2Key theirs = what ? pw("of the other one") : rec(m.code);
        int ok = opens_it(&d, &b);
        if (mine_is == 0) ok &= opens_it(&d, &a) && opens_it(&d, &r) && (q || opens_it(&d, &np));
        if (mine_is == 1) ok &= opens_it(&d, &r) && (!q || q == LUKS2_ELEFT || opens_it(&d, &a));
        if (mine_is == 2) ok &= opens_it(&d, &a) && (q ? opens_it(&d, &r) || opens_it(&d, &n) : opens_it(&d, &n));
        if (!m.r) ok &= opens_it(&d, &theirs) || (mine_is == 2 && !what && !q);        /* (a new recovery key takes the place of all there are) */
        if (!ok) { lost++; printf("  at once: the other %d, this one %d, step %d: %s, %s\n", what, mine_is, at, luks2_strerror(q), luks2_strerror(m.r)); }
        both += !q && !m.r; refused += q == LUKS2_ECONFLICT;
    }
    printf("  two programs at once: %d tried, %d both made, %d refused\n", tried, both, refused);
    CHECK(tried > 40 && !lost && both && refused);
    free(start);
    disk_free(&d);
}

/* and many in a row, at random: any of it may happen at any step, also a cut that the computer starts again after */
static World gone_to;
static int power_at;
static void at_power(void) {
    at_cut();
    if (mc->n != power_at) return;
    gone_to = mc->w;                           /* what this cut leaves: each dirty page whole, not at all, or some of its sectors */
    for (int p = 0; p < HAS / (int)PG; p++) if (mc->w.dirty[p]) for (int s = 0, how = (int)(rnd() % 3); s < 8; s++)
        if (how == 1 || (how == 2 && rnd() % 2)) memcpy(gone_to.med + p * PG + s * 512, mc->w.b + p * PG + s * 512, 512);
    if (asks) for (int p = 0; p < HAS / (int)PG; p++) if (mc->w.dirty[p] && rnd() % 6 == 0) ruin(gone_to.med + p * PG, (int)(rnd() % 2));
    memcpy(gone_to.b, gone_to.med, HAS);
    memset(gone_to.dirty, 0, sizeof gone_to.dirty);
    mc->dead = 1;
}
static void sequences(int seeds) {
    static Mach m;
    static World start, now;
    mc = &m;
    L2Fido f = fido();
    L2Key a = fk(HMAC1, &f);
    L2 *l = NULL;
    int left, made, cutn = 0, ended = 0, failed = 0, bad = 0, changes = 0;
    memset(&m, 0, sizeof m);
    ways_free(0);
    CHECK(!luks2_create(&CIO, 4096, &a, NULL, WVK, &l));
    luks2_free(l);
    way_new(0, W_IN);
    for (int i = 0; i < 2; i++) { CHECK(!run_change(T_ADD, 0, &left, &made)); way_new(made, W_IN); }
    start = m.w;
    images = 0;
    for (int seed = 0; seed < seeds; seed++) {
        now = start;
        ways_free(3);
        for (int i = 0; i < 3; i++) ways[i].st = W_IN;
        for (int step = 0; step < 12; step++) {
            m = (Mach){ .w = now };
            int what = (int)(rnd() % T_N), slot = -1;
            L2SlotInfo s[L2_MAX_SLOTS];
            if (luks2_load(&CIO, 0, &l, NULL)) { check(0, "in a sequence: the computer's own copy doesn't load"); break; }
            int n = luks2_slots(l, s);
            luks2_free(l);
            if (n > SLOTS - 3) what = T_REMOVE;                /* (the areas this test keeps) */
            if (what == T_REMOVE) { if (n < 2) continue; slot = s[1 + rnd() % (uint32_t)(n - 1)].slot; }
            aim_at(what == T_REMOVE ? slot : what == T_RENEW ? -2 : -1);
            m.reads = 0; m.n = 0;
            const int x = (int)(rnd() % 4), at = 1 + (int)(rnd() % 14);
            power_at = x == 1 ? at : 0;
            if (x == 2) { m.die = at; m.part = (int)(rnd() % 3); }
            if (rnd() % 2) { m.bad = 1 + (int)(rnd() % 14); m.bad_to = m.bad + (int)(rnd() % 6); m.took = (int)(rnd() % (asks ? 6 : 5)); if (m.took == 5) m.took = 6; m.only = (int)(rnd() % 2); }
            if (rnd() % 3 == 0) m.drop = 1 + (int)(rnd() % 12);
            cut_bad = 0; m.cut = at_power;
            int r = run_change(what, slot, &left, &made);
            m.cut = NULL;
            changes++;
            const int dead = m.dead;
            cutn += dead && x == 1; ended += dead && x == 2; failed += m.bad && m.n >= m.bad;
            snprintf(ctx_text, sizeof ctx_text, "sequence %d, change %d (%s, slot %d): a cut at %d leaves %s", seed, step, TN[what], slot, seen_n, cut_bad == 1 ? "no header" : "other ways");
            check(!cut_bad, ctx_text);
            if (dead && x == 1) now = gone_to; else now = m.w;
            m.w = now;
            told(what, !dead, r, left, made);
            if ((bad = look_all(0))) { snprintf(ctx_text, sizeof ctx_text, "sequence %d, change %d (%s, slot %d): r %d left %d, and the disk has %s", seed, step, TN[what], slot, r, left, bad == 1 ? "no header" : "other ways"); check(0, ctx_text); break; }
            if (cut_bad) break;
            if (rnd() % 4 == 0) { memcpy(now.b, now.med, HAS); memset(now.dirty, 0, sizeof now.dirty); }       /* it starts again, as it was */
            else for (int p = 0; p < HAS / (int)PG; p++) if (now.dirty[p] && rnd() % 3 == 0) { memcpy(now.med + p * PG, now.b + p * PG, PG); now.dirty[p] = 0; }      /* the computer writes some by itself */
            for (int i = nways; i-- > 3;) if (ways[i].st != W_IN) { free(ways[i].area); ways[i] = ways[--nways]; }
        }
    }
    printf("  sequences: %d changes; %d cut, %d ended, %d with a failing disk; %ld disks looked at\n", changes, cutn, ended, failed, images);
    CHECK(cutn > seeds && ended > seeds && failed > seeds);
    ways_free(0);
}

/* ================= a safe whose file grows ================= */

/* the header again with its maximum written as `max` (the same length: the copies' checksums are made again by a change of ours) */
static uint64_t edited(Disk *d, const char *from, const char *to) {
    L2Io io = disk_io(d);
    L2 *l = NULL;
    L2Info i = { 0 };
    for (int c = 0; c < 2; c++) {
        uint8_t *b = d->b + c * 16384, sum[32], zero[64] = { 0 };
        char *at = memmem(b + 4096, 12288, from, strlen(from));
        CHECK(at && strlen(from) == strlen(to));
        if (!at) return 1;
        memcpy(at, to, strlen(to));
        Sha256 h;
        memcpy(b + 0x1c0, zero, 64);
        sha256_init(&h); sha256_update(&h, b, 16384); sha256_final(&h, sum);
        memcpy(b + 0x1c0, sum, 32);
    }
    int r = luks2_load(&io, 0, &l, NULL);
    CHECK(r == LUKS2_OK);
    if (l) luks2_info(l, &i);
    luks2_free(l);
    return i.max;
}

static void growing(void) {
    Disk d;
    disk_new(&d);
    L2Io io = disk_io(&d);
    L2 *l;
    L2Info i;
    uint8_t vk[64], got[64];
    int s;
    L2Key a = pw("one"), b = pw("two");
    const uint64_t max = 100ull << 30;
    CHECK(luks2_create_growing(&io, 4096, 4096, &a, &KDF, vk, &l) == LUKS2_EINVAL);             /* less than what there is */
    CHECK(luks2_create_growing(&io, 4096, max + 512, &a, &KDF, vk, &l) == LUKS2_EINVAL);
    CHECK(luks2_create_growing(&io, 4096, L2_GROW_MAX + 4096, &a, &KDF, vk, &l) == LUKS2_EINVAL);
    CHECK(luks2_create_growing(&io, 4096, max, &a, &KDF, vk, &l) == LUKS2_OK);
    luks2_info(l, &i);
    CHECK(i.max == max && i.data_len == 65536);
    /* every change keeps it, and the last slot's going too */
    CHECK(luks2_add(l, vk, &b, &KDF, &s) == LUKS2_OK && luks2_remove(l, 0) == LUKS2_OK);
    luks2_free(l);
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_open(l, &b, -1, got, NULL) == LUKS2_OK && !memcmp(got, vk, 64));
    luks2_info(l, &i);
    CHECK(i.max == max);
    luks2_free(l);
    /* the same ways for another new file, larger or smaller: every one opens both with one key; the first isn't written, not a byte, and each goes on by itself */
    {
        Disk t;
        disk_new(&t);
        memset(t.b, 0xaa, 60000);
        L2Io tio = disk_io(&t);
        L2 *n = NULL;
        uint8_t *was = malloc(DISK);
        char rk[48];
        L2Fido f = fido();
        static const uint8_t hm[32] = { 1, 2, 3 };
        CHECK(!luks2_recovery_new(rk));
        L2Key r = rec(rk), fk = { L2K_FIDO2, hm, 32, &f };
        CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_add(l, vk, &r, NULL, NULL) == LUKS2_OK && luks2_add(l, vk, &fk, NULL, NULL) == LUKS2_OK);
        memcpy(was, d.b, DISK);
        d.record = 1; d.nops = 0;
        CHECK(luks2_twin(l, &tio, 65536 - 4096, &n) == LUKS2_EINVAL && luks2_twin(l, &tio, 0, &n) == LUKS2_EINVAL);
        CHECK(luks2_twin(l, &tio, 50ull << 30, &n) == LUKS2_OK && n);
        CHECK(!memcmp(was, d.b, DISK) && d.nops == 0);
        luks2_info(n, &i);
        L2Info o;
        luks2_info(l, &o);
        CHECK(i.max == 50ull << 30 && o.max == max && !strcmp(i.uuid, o.uuid) && i.nslots == 3 && i.nslots == o.nslots && !i.one_copy);
        const L2Key *each[] = { &b, &r, &fk };
        for (int k = 0; k < 3; k++) CHECK(luks2_open(n, each[k], -1, got, NULL) == LUKS2_OK && !memcmp(got, vk, 64));
        CHECK(luks2_remove(n, 1) == LUKS2_OK && luks2_open(l, &b, -1, got, NULL) == LUKS2_OK);         /* a way taken from one stays in the other */
        luks2_free(n); luks2_free(l);
        free(was);
        disk_free(&t);
    }
    /* what somebody writes there never keeps it from being read, and is never taken for a maximum when it can't be one */
    CHECK(edited(&d, "\"max\":\"107374182400\"", "\"max\":\"107374182401\"") == 0);
    CHECK(edited(&d, "\"max\":\"107374182401\"", "\"max\":\"-07374182400\"") == 0);
    CHECK(edited(&d, "\"max\":\"-07374182400\"", "\"max\":\"999999999999\"") == 0);
    CHECK(edited(&d, "\"max\":\"999999999999\"", "\"max\":10737418240000") == 0);             /* a number, not a text */
    CHECK(edited(&d, "\"max\":10737418240000", "\"max\":\"000000004096\"") <= 4096);
    CHECK(edited(&d, "\"max\":\"000000004096\"", "\"mxx\":\"107374182400\"") == 0);
    CHECK(edited(&d, "\"mxx\":\"107374182400\"", "\"max\":\"107374182400\"") == max);
    disk_free(&d);
}

/* ================= a real file ================= */

static void real_file(const char *dir) {
    char path[64];
    snprintf(path, sizeof path, "%s/luks2-test-XXXXXX", dir);
    int fd = mkstemp(path), p[2];
    L2Io io;
    L2 *l;
    uint8_t vk[64], got[64];
    L2Key k = pw("p");
    CHECK(fd >= 0 && !unlink(path) && !ftruncate(fd, 1ll << 34));            /* 16 GiB that take no space */
    CHECK(luks2_io_fd(&io, fd) == LUKS2_OK && io.size == 1ull << 34);
    CHECK(luks2_create(&io, 4096, &k, &KDF, vk, &l) == LUKS2_OK);
    luks2_free(l);
    struct stat st;
    CHECK(!fstat(fd, &st) && st.st_blocks * 512 < 1 << 20);
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK && luks2_open(l, &k, -1, got, NULL) == LUKS2_OK && !memcmp(vk, got, 64));
    /* past the page cache: the same, and the descriptor, which others have too, is left as it was */
    static uint8_t mem[2 * HS], disk[2 * HS];
    const int fl = fcntl(fd, F_GETFL);
    CHECK(!io.sync(io.ctx) && !io.read(io.ctx, 0, mem, sizeof mem));
    const int way = io.disk(io.ctx, 0, disk, sizeof disk);
    printf("  a real file in %s: what the disk has %s\n", dir, way ? "can't be asked" : "was read");
    CHECK(way == 1 || (!way && !memcmp(mem, disk, sizeof mem)));
    CHECK(fcntl(fd, F_GETFL) == fl && io.disk(io.ctx, 1ull << 34, disk, 4096) != 0 && fcntl(fd, F_GETFL) == fl);
    /* a copy that is bad: put back, and a change with both good writes neither before its own */
    CHECK(!io.write(io.ctx, HS + 5000, "x", 1) && !io.sync(io.ctx) && !luks2_repair(l));
    luks2_free(l);
    L2Info i;
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
    luks2_info(l, &i);
    CHECK(!i.one_copy);
    luks2_free(l);
    close(fd);
    CHECK(!pipe(p) && luks2_io_fd(&io, p[0]) == LUKS2_EINVAL);
    close(p[0]); close(p[1]);
    fd = open("/dev/zero", O_RDONLY);
    CHECK(luks2_io_fd(&io, fd) == LUKS2_EINVAL && luks2_io_fd(&io, -1) == LUKS2_EINVAL);
    close(fd);
}

/* ================= a header made by cryptsetup ================= */

/* The first 290816 bytes of a file made on Debian 13 with cryptsetup 2.7.5: luksFormat --type luks2
 * --pbkdf-memory 32768 --pbkdf-force-iterations 4 --pbkdf-parallel 4 --sector-size 4096; the key is what its
 * luksDump --dump-volume-key prints. tests/luks2_cryptsetup.sh does much more where cryptsetup is installed. */
static void fixture(void) {
    Disk d;
    disk_new(&d);
    FILE *f = fopen("tests/luks2_fixture/cryptsetup-2.7.5-head.bin", "rb");
    CHECK(f && fread(d.b, 1, 290816, f) == 290816);
    if (f) fclose(f);
    L2Io io = disk_io(&d);
    L2 *l;
    L2Info i;
    L2SlotInfo si[L2_MAX_SLOTS];
    uint8_t vk[64];
    L2Key k = pw("fixture password"), n = pw("another");
    CHECK(luks2_load(&io, 0, &l, NULL) == LUKS2_OK);
    luks2_info(l, &i);
    CHECK(!strcmp(i.uuid, "11111111-2222-4333-8444-555555555555") && i.sector_size == 4096 && i.data_off == 16u << 20 && !i.one_copy);
    CHECK(luks2_slots(l, si) == 1 && si[0].argon2 && si[0].lanes == 4 && si[0].kib == 32768 && si[0].passes == 4);
    CHECK(luks2_open(l, &n, -1, vk, NULL) == LUKS2_EBADKEY && luks2_open(l, &k, -1, vk, NULL) == LUKS2_OK);
    CHECK(eqhex(vk, 64, "8e4d67743da6f8c2462a04f9f57cbc951b4da3ab9817b8c8dce18cf6815b7f393f53e968f8fefa34fa55a33c21e6ec1f2287c9b3671b607dfc5769e49cb0aa58"));
    CHECK(luks2_add(l, vk, &n, &KDF, NULL) == LUKS2_OK && luks2_remove(l, 0) == LUKS2_OK && luks2_open(l, &n, -1, vk, NULL) == LUKS2_OK);
    luks2_free(l);
    disk_free(&d);
}

/* ================= the tool ================= */

static int parse_key(L2Key *k, const char *kind, const char *secret, uint8_t bytes[32]) {
    if (!strcmp(kind, "fido2")) { if (unhex(secret, bytes) != 32) return -1; *k = (L2Key){ L2K_FIDO2, bytes, 32, NULL }; return 0; }
    *k = strcmp(kind, "recovery") ? pw(secret) : rec(secret);
    return 0;
}

static int tool(int argc, char **argv) {
    const char *cmd = argv[1], *why = NULL;
    int fd = open(argv[2], strcmp(cmd, "open") && strcmp(cmd, "list") ? O_RDWR : O_RDONLY), r;
    L2Io io;
    L2 *l = NULL;
    L2Key k, n;
    L2Fido f = fido();
    L2Info inf;
    L2Opened op = { 0 };
    uint8_t vk[64], b1[32], b2[32];
    char hex[129];
    if (fd < 0 || luks2_io_fd(&io, fd)) { perror(argv[2]); return 2; }
    if (!strcmp(cmd, "create") && argc == 9) {
        L2Kdf kdf = { (uint32_t)atoi(argv[6]), (uint32_t)atoi(argv[7]), (uint32_t)atoi(argv[8]) };
        if (parse_key(&k, argv[4], argv[5], b1)) return 2;
        k.fido = &f;
        r = luks2_create(&io, (uint32_t)atoi(argv[3]), &k, &kdf, vk, &l);
    } else if (!strcmp(cmd, "create-growing") && argc == 6) {
        k = pw(argv[4]);
        r = luks2_create_growing(&io, (uint32_t)atoi(argv[3]), strtoull(argv[5], NULL, 10), &k, &KDF, vk, &l);
    } else if (!(r = luks2_load(&io, 0, &l, &why))) {
        if (!strcmp(cmd, "open") && argc >= 5) {
            if (parse_key(&k, argv[3], argv[4], b1)) return 2;
            r = luks2_open(l, &k, argc > 5 ? atoi(argv[5]) : -1, vk, &op);
            if (!r) {
                luks2_info(l, &inf);
                hex_encode(vk, 64, hex);
                printf("slot %d offset %llu length %llu sector %u key %s\n", op.slot, (unsigned long long)inf.data_off, (unsigned long long)inf.data_len, inf.sector_size, hex);
            }
        } else if (!strcmp(cmd, "add") && argc == 10) {
            L2Kdf kdf = { (uint32_t)atoi(argv[7]), (uint32_t)atoi(argv[8]), (uint32_t)atoi(argv[9]) };
            if (parse_key(&k, argv[3], argv[4], b1) || parse_key(&n, argv[5], argv[6], b2)) return 2;
            n.fido = &f;
            int s = -1;
            if (!(r = luks2_open(l, &k, -1, vk, NULL))) r = luks2_add(l, vk, &n, &kdf, &s);
            if (!r) printf("slot %d\n", s);
        } else if (!strcmp(cmd, "twin") && argc == 5) {
            L2Io to;
            L2 *t = NULL;
            int f2 = open(argv[3], O_RDWR);
            if (f2 < 0 || luks2_io_fd(&to, f2)) { perror(argv[3]); return 2; }
            r = luks2_twin(l, &to, strtoull(argv[4], NULL, 10), &t);
            luks2_free(t);
        } else if (!strcmp(cmd, "max")) {
            luks2_info(l, &inf);
            printf("max %llu length %llu\n", (unsigned long long)inf.max, (unsigned long long)inf.data_len);
        } else if (!strcmp(cmd, "remove") && argc == 4) r = luks2_remove(l, atoi(argv[3]));
        else if (!strcmp(cmd, "repair")) r = luks2_repair(l);
        else if (!strcmp(cmd, "list")) {
            L2SlotInfo si[L2_MAX_SLOTS];
            int c = luks2_slots(l, si);
            static const char *const ty[] = { "?", "password", "fido2", "recovery", "other" };
            for (int i = 0; i < c; i++) {
                printf("%d %s %s\n", si[i].slot, ty[si[i].type], si[i].usable ? "ok" : si[i].why);
                if (!luks2_slot_fido(l, si[i].slot, &f)) {
                    char c1[2049], c2[129];
                    hex_encode(f.cred, f.cred_len, c1); hex_encode(f.salt, f.salt_len, c2);
                    printf("  cred %s salt %s rp %s pin %d up %d uv %d\n", c1, c2, f.rp, f.pin, f.up, f.uv);
                }
            }
        } else { fprintf(stderr, "luks2-test: arguments\n"); return 2; }
    }
    luks2_free(l);
    close(fd);
    if (r) printf("error %s%s%s\n", luks2_strerror(r), why ? " " : "", why ? why : "");
    return r ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc > 2) return tool(argc, argv);
    if (argc == 2 && !strcmp(argv[1], "at-once")) { at_once(); printf("%d checks, %d failures\n", total, fails); return fails != 0; }
    /* a cut and a failing disk, where the disk can be asked and where it can't: in two processes, as each takes a while (made here, before there is any
     * secret memory, which doesn't pass to another process) */
    int p[2], got[2] = { 0, 1 };
    CHECK(!pipe(p));
    pid_t kid = fork();
    if (!kid) {
        asks = total = fails = 0;
        reviewed(); dies(); chained(); sequences(150);
        got[0] = total; got[1] = fails;
        puts("  (these where the disk can't be asked)");
        fflush(stdout);
        _exit(write(p[1], got, sizeof got) != sizeof got);
    }
    close(p[1]);
    vectors();
    life();
    strange();
    cuts();
    growing();
    leftover();
    failing();
    only_good_one();
    reviewed();
    dies();
    chained();
    two_programs();
    at_once();
    sequences(150);
    fflush(stdout);
    CHECK(kid > 0 && read(p[0], got, sizeof got) == sizeof got && waitpid(kid, NULL, 0) == kid);
    close(p[0]);
    total += got[0]; fails += got[1];
    real_file("/tmp");
    real_file("build");
    fixture();
    SmStats st;
    sm_stats(&st);
    check(st.in_use == 0, "every secret block was given back (and so wiped)");
    printf("luks2-test: %d checks, %d failures\n", total, fails);
    return fails != 0;
}
