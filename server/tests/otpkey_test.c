/* otpkey_test.c — src/vault/otpkey.c against a software YubiKey (otpsoft.h): what it answers, everything that goes wrong, and that nothing but the two
 * challenge commands and the report that gives up can be sent. No device is looked for or opened. */
#include "vault/otpkey.h"
#include "otpsoft.h"

#include <errno.h>
#include <linux/hidraw.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>

static int n, bad;
static void ok(int c, const char *what) { n++; if (!c) { bad++; printf("FAILED %s\n", what); } }

static int touches, stop_at;
static OtpSoft K;
static int stop(void *ud) { (void)ud; return stop_at && K.t > stop_at; }
static void touch(void *ud) { (void)ud; touches++; }

/* every report that goes out is looked at here */
static int out_bad, out_reports;
static uint8_t seen[70];
static int watch_set(void *ud, const uint8_t r[9]) {
    out_reports++;
    if (r[0]) out_bad++;
    if (r[8] == 0xff) { for (int i = 1; i < 8; i++) out_bad += r[i] != 0; }
    else {
        int q = r[8] & 0x7f;
        if (!(r[8] & 0x80) || q > 9) out_bad++;
        else {
            if (!q) memset(seen, 0, 70);
            memcpy(seen + 7 * q, r + 1, 7);
            if (q == 9) out_bad += (seen[64] != 0x30 && seen[64] != 0x38) || seen[67] || seen[68] || seen[69] || (seen[65] | seen[66] << 8) != otpsoft_crc(seen, 64);
        }
    }
    return otpsoft_set(ud, r);
}
static const OtpIo IO = { watch_set, otpsoft_get, otpsoft_now, otpsoft_nap, stop, touch, &K };

static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static void fresh(int a, int b) {
    memset(&K, 0, sizeof K);
    K.kind[0] = a; K.kind[1] = b;
    for (int i = 0; i < 20; i++) { K.secret[0][i] = (uint8_t)(i + 1); K.secret[1][i] = (uint8_t)(0xa0 + i); }
    touches = stop_at = 0;
}

/* the ioctls themselves: the only two there are, over this descriptor, of 9 bytes */
static int calls, other;
int ioctl(int fd, unsigned long req, ...) {
    va_list ap;
    va_start(ap, req);
    uint8_t *p = va_arg(ap, uint8_t *);
    va_end(ap);
    calls++;
    if (fd != 77 || (req != HIDIOCSFEATURE(9) && req != HIDIOCGFEATURE(9))) { other++; errno = EINVAL; return -1; }
    return (req == HIDIOCSFEATURE(9) ? watch_set(&K, p) : otpsoft_get(&K, p)) ? (errno = ENODEV, -1) : 9;
}

int main(int argc, char **argv) {
    uint8_t c[32], a[20], w[20];
    OtpStatus st;
    for (int i = 0; i < 32; i++) c[i] = (uint8_t)(i * 7);

    /* RFC 2202, test 2's key and message can't be asked (they aren't 32 bytes): the software key's own HMAC is what vault-test checks. Here, by hand:
     * the frame's payload is the 32 bytes and 32 times 0x20 */
    fresh(SOFT_HMAC_LT64, SOFT_HMAC);
    ok(!otpkey_status(&IO, &st) && st.slots == 3 && st.version[0] == 5 && st.version[1] == 7 && st.version[2] == 1, "status");
    ok(!K.nset, "the status is only read");
    for (int s = 1; s <= 2; s++) for (int kind = SOFT_HMAC; kind <= SOFT_HMAC_LT64; kind++) for (int t = 0; t < 2; t++) for (int e = 0; e < 3; e++) {
        fresh(kind, kind);
        K.touch[s - 1] = t; K.touch_ms = 4000; K.slow_ms = 120;
        uint8_t q[32];
        memcpy(q, c, 32);
        if (e == 1) memset(q + 28, 0x20, 4);                  /* a salt that ends as the padding does: a key of variable length takes them off */
        if (e == 2) memset(q, 0, 32);                         /* reports that are all zeros aren't sent */
        otpsoft_answer(kind, K.secret[s - 1], q, w);
        ok(otpkey_ask(&IO, (OtpSlot)s, q, a) == OTPKEY_OK && !memcmp(a, w, 20), "the answer");
        ok(touches == t, "the touch is told once, and only when it is needed");
        ok(K.asked[s - 1] == 1 && !K.asked[2 - s] && !K.extra && K.gave_up == 1, "one question, to that slot, and it is cleared");
        ok(!memcmp(seen, q, 32) && seen[32] == 0x20 && seen[63] == 0x20 && seen[64] == (s == 1 ? 0x30 : 0x38), "the frame");
    }
    fresh(SOFT_HMAC, SOFT_NONE);
    ok(otpkey_ask(&IO, OTPKEY_SLOT_2, c, a) == OTPKEY_EMPTY && !K.nset, "an empty slot isn't asked");
    fresh(SOFT_NONE, SOFT_OTHER);
    ok(otpkey_ask(&IO, OTPKEY_SLOT_2, c, a) == OTPKEY_REFUSED && !touches, "a slot with something else");
    fresh(SOFT_NONE, SOFT_HMAC); K.touch[1] = K.never = 1;
    ok(otpkey_ask(&IO, OTPKEY_SLOT_2, c, a) == OTPKEY_TIMEOUT && touches == 1 && K.gave_up, "nobody touches it");
    fresh(SOFT_NONE, SOFT_HMAC); K.touch[1] = K.never = 1; stop_at = 2000;
    ok(otpkey_ask(&IO, OTPKEY_SLOT_2, c, a) == OTPKEY_STOPPED && K.gave_up == 1 && K.t < 2500 && !K.busy, "given up half way: it stops blinking");
    int gone = 0;
    for (int i = 1; i < 60; i++) {
        fresh(SOFT_NONE, SOFT_HMAC); K.touch[1] = 1; K.touch_ms = 300; K.gone_after = i;
        int r = otpkey_ask(&IO, OTPKEY_SLOT_2, c, a);
        ok(r == OTPKEY_GONE || r == OTPKEY_OK, "unplugged at each step");
        gone += r == OTPKEY_GONE;
    }
    ok(gone > 20, "unplugged");
    for (int l = LIE_CRC; l <= LIE_NOISE; l++) {
        fresh(SOFT_NONE, SOFT_HMAC); K.lie = l;
        int r = otpkey_ask(&IO, OTPKEY_SLOT_2, c, a), z = 0;
        for (int i = 0; i < 20; i++) z |= a[i];
        ok(r == OTPKEY_BAD && !z, "one that lies gives nothing");
    }
    fresh(SOFT_NONE, SOFT_HMAC); K.stuck = 1;
    ok(otpkey_ask(&IO, OTPKEY_SLOT_2, c, a) == OTPKEY_BAD && K.t < 5000, "one that never takes anything");
    fresh(SOFT_NONE, SOFT_HMAC); K.slow_ms = 60000;
    ok(otpkey_ask(&IO, OTPKEY_SLOT_2, c, a) == OTPKEY_BAD && K.t < 10000, "one that never answers");
    fresh(SOFT_NONE, SOFT_HMAC); K.busy = 1; K.slot = 1; K.due = 1e9; K.touch[1] = 1; K.never = 1;
    ok(otpkey_status(&IO, &st) == OTPKEY_OK && st.slots == 2, "what another program left half way is cleared");
    fresh(SOFT_HMAC, SOFT_HMAC);
    for (int s = -300; s < 300; s++) if (s != 1 && s != 2) ok(otpkey_ask(&IO, (OtpSlot)s, c, a) == OTPKEY_BAD, "no such slot");
    ok(!K.nset && !K.nget, "and nothing was sent for them");

    /* over the ioctls */
    fresh(SOFT_NONE, SOFT_HMAC); K.touch[1] = 1; K.touch_ms = 20;
    int fd = 77;
    OtpIo io = { .stop = stop, .touch = touch };
    otpkey_fd_io(&io, &fd);
    ok(otpkey_ask(&io, OTPKEY_SLOT_2, c, a) == OTPKEY_OK && calls && !other, "HIDIOCSFEATURE(9) and HIDIOCGFEATURE(9), and no other");

    /* whatever a key says and whatever is asked: it ends, it stays within its time, and only those frames go out */
    int turns = argc > 1 ? atoi(argv[1]) : 60000, got = 0;
    for (int i = 0; i < turns; i++) {
        fresh((int)(rnd() % 4), (int)(rnd() % 4));
        for (int k = 0; k < 32; k++) c[k] = (uint8_t)(rnd() >> 9);
        K.touch[0] = rnd() & 1; K.touch[1] = rnd() & 1; K.touch_ms = (int)(rnd() % 20000); K.slow_ms = (int)(rnd() % 400);
        K.never = rnd() % 8 == 0; K.lie = rnd() % 3 ? 0 : (int)(rnd() % 5); K.gone_after = rnd() % 4 ? 0 : (int)(rnd() % 80); K.stuck = rnd() % 16 == 0;
        int s = 1 + (int)(rnd() & 1), r = otpkey_ask(&IO, (OtpSlot)s, c, a);
        if (r == OTPKEY_OK) { got++; otpsoft_answer(K.kind[s - 1], K.secret[s - 1], c, w); if (memcmp(a, w, 20)) { ok(0, "a wrong answer taken for one"); break; } }
        if (K.t > 60000 || K.asked[2 - s]) { ok(0, "its time, or the other slot"); break; }
    }
    ok(got > turns / 10, "some answered");
    ok(!out_bad && out_reports > 1000, "nothing else ever went out");
    printf("otpkey: %d checks, %d failed; %d reports sent, %d turns\n", n, bad, out_reports, turns);
    return bad != 0;
}
