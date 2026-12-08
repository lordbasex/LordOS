/* (LordOS copy of LordOS-bridge store/fdroid/inflate.c, d37c4d9; keep the two in step.) */
/* inflate.c — see inflate.h. Canonical Huffman decoding by counts and symbols (the method of zlib's puff.c), written
 * for this project. */
#include "inflate.h"

#include <string.h>

typedef struct {
    const uint8_t *in;
    size_t inlen, inpos;
    uint32_t bitbuf;
    int bitcnt;
    uint8_t *out;
    size_t outcap, outpos;
} St;

typedef struct { short count[16]; short symbol[320]; } Huff;

static int bits(St *s, int need) {
    uint32_t v = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->inpos >= s->inlen) return -1;
        v |= (uint32_t)s->in[s->inpos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = v >> need;
    s->bitcnt -= need;
    return (int)(v & ((1u << need) - 1));
}

/* → 0 complete, >0 incomplete (allowed only for a single-code distance tree), <0 over-subscribed */
static int build(Huff *h, const short *len, int n) {
    short offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    if (h->count[0] == n) return 0;
    int left = 1;
    for (int l = 1; l < 16; l++) {
        left <<= 1;
        left -= h->count[l];
        if (left < 0) return left;
    }
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++) if (len[i]) h->symbol[offs[len[i]]++] = (short)i;
    return left;
}

static int decode(St *s, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        int b = bits(s, 1);
        if (b < 0) return -1;
        code |= b;
        int count = h->count[l];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static const short LBASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short LEXT[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short DBASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short DEXT[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(St *s, const Huff *lc, const Huff *dc) {
    for (;;) {
        int sym = decode(s, lc);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (s->outpos >= s->outcap) return -1;
            s->out[s->outpos++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return -1;
            int e = bits(s, LEXT[sym]);
            if (e < 0) return -1;
            size_t len = (size_t)(LBASE[sym] + e);
            int ds = decode(s, dc);
            if (ds < 0 || ds >= 30) return -1;
            e = bits(s, DEXT[ds]);
            if (e < 0) return -1;
            size_t dist = (size_t)(DBASE[ds] + e);
            if (dist > s->outpos || len > s->outcap - s->outpos) return -1;
            for (size_t i = 0; i < len; i++, s->outpos++) s->out[s->outpos] = s->out[s->outpos - dist];
        }
    }
}

static int stored(St *s) {
    s->bitbuf = 0;
    s->bitcnt = 0;
    if (s->inlen - s->inpos < 4) return -1;
    unsigned len = s->in[s->inpos] | (unsigned)s->in[s->inpos + 1] << 8;
    unsigned nlen = s->in[s->inpos + 2] | (unsigned)s->in[s->inpos + 3] << 8;
    s->inpos += 4;
    if (len != (~nlen & 0xffffu)) return -1;
    if (len > s->inlen - s->inpos || len > s->outcap - s->outpos) return -1;
    memcpy(s->out + s->outpos, s->in + s->inpos, len);
    s->inpos += len;
    s->outpos += len;
    return 0;
}

static int fixed(St *s) {
    static Huff lc, dc;
    static int ready;
    if (!ready) {
        short l[288];
        int i = 0;
        for (; i < 144; i++) l[i] = 8;
        for (; i < 256; i++) l[i] = 9;
        for (; i < 280; i++) l[i] = 7;
        for (; i < 288; i++) l[i] = 8;
        build(&lc, l, 288);
        for (i = 0; i < 30; i++) l[i] = 5;
        build(&dc, l, 30);
        ready = 1;
    }
    return codes(s, &lc, &dc);
}

static int dynamic(St *s) {
    static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    short len[320];
    Huff lc, dc;
    int nlen = bits(s, 5), ndist = bits(s, 5), ncode = bits(s, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0) return -1;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30) return -1;
    int i = 0;
    for (; i < ncode; i++) {
        int b = bits(s, 3);
        if (b < 0) return -1;
        len[order[i]] = (short)b;
    }
    for (; i < 19; i++) len[order[i]] = 0;
    if (build(&lc, len, 19) != 0) return -1;
    int idx = 0;
    while (idx < nlen + ndist) {
        int sym = decode(s, &lc);
        if (sym < 0) return -1;
        if (sym < 16) { len[idx++] = (short)sym; continue; }
        short v = 0;
        int rep;
        if (sym == 16) {
            if (!idx) return -1;
            v = len[idx - 1];
            rep = bits(s, 2);
            if (rep < 0) return -1;
            rep += 3;
        } else if (sym == 17) {
            rep = bits(s, 3);
            if (rep < 0) return -1;
            rep += 3;
        } else {
            rep = bits(s, 7);
            if (rep < 0) return -1;
            rep += 11;
        }
        if (idx + rep > nlen + ndist) return -1;
        while (rep--) len[idx++] = v;
    }
    if (len[256] == 0) return -1;
    int err = build(&lc, len, nlen);
    if (err < 0 || (err > 0 && nlen - lc.count[0] != 1)) return -1;
    err = build(&dc, len + nlen, ndist);
    if (err < 0 || (err > 0 && ndist - dc.count[0] != 1)) return -1;
    return codes(s, &lc, &dc);
}

long lb_inflate(const uint8_t *in, size_t inlen, uint8_t *out, size_t outcap) {
    St s = { in, inlen, 0, 0, 0, out, outcap, 0 };
    int last;
    do {
        last = bits(&s, 1);
        int type = bits(&s, 2);
        if (last < 0 || type < 0) return -1;
        int r = type == 0 ? stored(&s) : type == 1 ? fixed(&s) : type == 2 ? dynamic(&s) : -1;
        if (r) return -1;
    } while (!last);
    return (long)s.outpos;
}
