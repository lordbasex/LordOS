/* kdbxw_v3.h — makes a KDBX 3.1 file for kdbxw_test.c and kdbxw_fuzz.c, which include kdbxw.c before this. */
static void put16(Buf *b, uint32_t v) { put8(b, (uint8_t)v); put8(b, (uint8_t)(v >> 8)); }

/* a 3.1 file around this XML: AES-256, one KDF round, no compression, Salsa20 inside */
static int seal_v3(const uint8_t comp[32], const uint8_t *xml, size_t n, Buf *out) {
    uint8_t t[32], v[8] = { 1 };
    memset(t, 0x5a, 32);
#define F(id, p, l) do { put8(out, id); put16(out, l); put(out, p, l); } while (0)
    put(out, SIG, 8);
    put32(out, 0x00030001);
    F(2, U_CIPHER[0], 16);
    F(3, "\0\0\0\0", 4);
    F(4, t, 32); F(5, t, 32); F(6, v, 8); F(7, t, 16); F(8, t, 32); F(9, t, 32);
    F(10, "\2\0\0\0", 4);
    F(0, "\r\n\r\n", 4);
#undef F
    Buf p = { .max = out->max };
    uint8_t h[32], tk[32], mk[32], iv[16], pad[16];
    put(&p, t, 32);
    if (n) { put32(&p, 0); sha256(xml, n, h); put(&p, h, 32); put32(&p, (uint32_t)n); put(&p, xml, n); }
    put32(&p, n ? 1 : 0);
    memset(h, 0, 32);
    put(&p, h, 32);
    put32(&p, 0);
    size_t m = 16 - p.n % 16;
    memset(pad, (int)m, 16);
    put(&p, pad, m);
    if (p.bad || kdbx_aes_kdf(comp, t, 1, tk)) { sm_free(p.p); return -1; }
    Sha256 s;
    sha256_init(&s); sha256_update(&s, t, 32); sha256_update(&s, tk, 32); sha256_final(&s, mk);
    Aes a;
    aes_init(&a, mk, 256);
    memcpy(iv, t, 16);
    aes_cbc_encrypt(&a, iv, p.p, p.p, p.n);
    put(out, p.p, p.n);
    sm_free(p.p);
    return out->bad ? -1 : 0;
}

/* the XML of a 3.1 file made with AES-256, in the clear except what is protected in it. NULL if it isn't right by the format */
__attribute__((unused)) static char *v3_inside(const uint8_t *f, size_t n, const uint8_t comp[32]) {
    const uint8_t *h[11] = { 0 };
    size_t p = 12, m = 0, got = 0;
    for (int id = 1; id && p + 3 <= n;) { id = f[p]; size_t l = f[p + 1] | (size_t)f[p + 2] << 8; if (id < 11) h[id] = f + p + 3; p += 3 + l; }
    uint8_t tk[32], mk[32], iv[16], hash[32], *c = sm_alloc(n), *x = sm_alloc(n + 1), *z = NULL;
    if (!h[4] || !h[5] || !h[6] || !h[7] || !h[9] || !h[10] || h[10][0] != 2 || p > n || (n - p) % 16 || !c || !x || kdbx_aes_kdf(comp, h[5], rd64(h[6]), tk)) goto bad;
    Sha256 s;
    sha256_init(&s); sha256_update(&s, h[4], 32); sha256_update(&s, tk, 32); sha256_final(&s, mk);
    memcpy(iv, h[7], 16);
    if (aes256_cbc(0, mk, iv, f + p, c, n - p) || memcmp(c, h[9], 32)) goto bad;
    for (uint32_t i = 0, at = 32;; i++) {
        uint32_t l = rd32(c + at + 36);
        if (rd32(c + at) != i || at + 40 + (size_t)l > n - p) goto bad;
        if (!l) break;
        sha256(c + at + 40, l, hash);
        if (memcmp(hash, c + at + 4, 32)) goto bad;
        memcpy(x + got, c + at + 40, l);
        got += l;
        at += 40 + l;
    }
    if (h[3][0]) { z = vstb_gunzip(x, got, 1u << 24, &m); if (!z) goto bad; } else { z = x; x = NULL; m = got; }
    char *t = sm_strndup((char *)z, m), *b64;
    /* the header's hash, in the file */
    sha256(f, p, hash);
    b64 = b64_encode(hash, 32);
    const char *hh = t ? strstr(t, "<HeaderHash>") : NULL;
    if (!hh || !b64 || strncmp(hh + 12, b64, strlen(b64))) { sm_free(t); t = NULL; }
    sm_free(b64); sm_free(z); sm_free(x); sm_free(c);
    return t;
bad:
    sm_free(c); sm_free(x); sm_free(z);
    return NULL;
}
