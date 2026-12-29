/* otpsoft.h — a YubiKey's OTP application in software, for the tests: what it answers, and its feature reports with everything that can go wrong. Written
 * from the same public documentation as src/vault/otpkey.c, but apart from it: nothing of one is used by the other. */
#ifndef OTPSOFT_H
#define OTPSOFT_H

#include "vault/vcrypto.h"

#include <stdint.h>
#include <string.h>

enum { SOFT_NONE = 0, SOFT_HMAC, SOFT_HMAC_LT64, SOFT_OTHER };      /* a slot: empty; challenge of 64 bytes always; of any length; a password or a code */

/* As the key does it: with a variable length the bytes at the end that are the same as the last one aren't part of the challenge */
static inline void otpsoft_hmac(int kind, const uint8_t secret[20], const uint8_t frame64[64], uint8_t out[20]) {
    size_t n = 64;
    if (kind == SOFT_HMAC_LT64) while (n > 0 && frame64[n - 1] == frame64[63]) n--;
    hmac_sha1(secret, 20, frame64, n, out);
}
static inline void otpsoft_answer(int kind, const uint8_t secret[20], const uint8_t challenge[32], uint8_t out[20]) {
    uint8_t f[64];
    memcpy(f, challenge, 32);
    memset(f + 32, 0x20, 32);
    otpsoft_hmac(kind, secret, f, out);
}

static inline uint16_t otpsoft_crc(const uint8_t *p, size_t n) {
    uint16_t c = 0xffff;
    for (size_t i = 0; i < n; i++) for (int b = 0; b < 8; b++) { int x = (c ^ (p[i] >> b)) & 1; c = (uint16_t)(c >> 1); if (x) c ^= 0x8408; }
    return c;
}

typedef struct {
    int kind[2], touch[2]; uint8_t secret[2][20];
    /* what goes wrong */
    int slow_ms, never, gone_after, lie, stuck;             /* never: nobody touches; gone_after: n reports later it isn't there; lie: OTPSOFT_LIE_…; stuck: it never takes a report */
    int touch_ms;                                           /* how long until it is touched */
    /* what was seen */
    int asked[2], cmds[256], nset, nget, gave_up, extra;    /* extra: a byte of the frame that should be zero wasn't */
    /* state */
    double t, wait0; uint8_t f[70]; int have, busy, part; uint8_t out[28]; double due; int slot;
} OtpSoft;
enum { LIE_CRC = 1, LIE_ORDER, LIE_SHORT, LIE_NOISE };

static inline int otpsoft_gone(OtpSoft *k) { return k->gone_after && k->nset + k->nget > k->gone_after; }
static inline int otpsoft_set(void *ud, const uint8_t r[9]) {
    OtpSoft *k = ud;
    k->nset++;
    if (otpsoft_gone(k)) return -1;
    if (r[0]) k->extra++;
    if (r[8] == 0xff) { for (int i = 1; i < 8; i++) if (r[i]) k->extra++; k->gave_up++; k->busy = 0; k->have = 0; memset(k->f, 0, 70); return 0; }
    int q = r[8] & 0x1f;
    if (!(r[8] & 0x80) || q > 9) { k->extra++; return 0; }
    if (!q) memset(k->f, 0, 70);
    memcpy(k->f + 7 * q, r + 1, 7);
    if (q != 9) return 0;
    int cmd = k->f[64];
    k->cmds[cmd]++;
    if (k->f[67] || k->f[68] || k->f[69]) k->extra++;
    if ((k->f[65] | k->f[66] << 8) != otpsoft_crc(k->f, 64)) return 0;     /* it takes no notice */
    int s = cmd == 0x30 ? 0 : cmd == 0x38 ? 1 : -1;
    if (s < 0) return 0;
    k->asked[s]++;
    if (k->kind[s] != SOFT_HMAC && k->kind[s] != SOFT_HMAC_LT64) return 0;
    memset(k->out, 0, sizeof k->out);
    otpsoft_hmac(k->kind[s], k->secret[s], k->f, k->out);
    uint16_t c = (uint16_t)~otpsoft_crc(k->out, 20);
    k->out[20] = (uint8_t)c;
    k->out[21] = (uint8_t)(c >> 8);
    if (k->lie == LIE_CRC) k->out[3] ^= 1;
    k->busy = 1; k->part = 0; k->slot = s; k->wait0 = k->t;
    k->due = k->t + k->slow_ms + (k->touch[s] ? k->touch_ms : 0);
    return 0;
}
static inline int otpsoft_get(void *ud, uint8_t r[9]) {
    OtpSoft *k = ud;
    memset(r, 0, 9);
    k->nget++;
    k->t += 1;
    if (otpsoft_gone(k)) return -1;
    if (k->stuck) { r[8] = 0x80; return 0; }
    if (k->lie == LIE_NOISE && k->busy) { for (int i = 1; i < 9; i++) r[i] = (uint8_t)(k->nget * 37 + i * 101); return 0; }
    if (k->busy && k->touch[k->slot] && (k->never || k->t < k->due)) {
        if (k->t - k->wait0 > 15000) k->busy = 0;           /* it gives up by itself */
        else { r[8] = 0x20; return 0; }
    }
    if (k->busy && k->t < k->due) { r[8] = 0x80; return 0; }
    if (k->busy) {
        int q = k->part++;
        if (k->lie == LIE_ORDER && q == 1) q = 2;
        if (q < 4 && !(k->lie == LIE_SHORT && q == 2)) { memcpy(r + 1, k->out + 7 * q, 7); r[8] = (uint8_t)(0x40 | q); return 0; }
        r[8] = 0x40;                                        /* its end: the first one again */
        memcpy(r + 1, k->out, 7);
        k->busy = 0;
        return 0;
    }
    r[2] = 5; r[3] = 7; r[4] = 1; r[5] = 9;
    r[6] = (uint8_t)((k->kind[0] ? 1 : 0) | (k->kind[1] ? 2 : 0));
    return 0;
}
static inline double otpsoft_now(void *ud) { return ((OtpSoft *)ud)->t; }
static inline void otpsoft_nap(void *ud, int ms) { ((OtpSoft *)ud)->t += ms; }

#endif
