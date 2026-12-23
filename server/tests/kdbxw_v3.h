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
