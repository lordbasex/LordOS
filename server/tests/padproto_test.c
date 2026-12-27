/* padproto_test.c — the messages about game controllers (src/droid/padproto.h): what is taken, every refusal, and random bytes. */
#include "../src/droid/padproto.h"
#include <stdio.h>
#include <stdlib.h>
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static PadAdd good(void) {
    PadAdd a;
    memset(&a, 0, sizeof a);
    a.type = PAD_ADD; a.slot = 1; a.rumble = 1; a.vendor = 0x54c; a.product = 0xce6;
    strcpy(a.name, "DualSense Wireless Controller");
    int s = pad_key_index(BTN_SOUTH);
    a.keys[s / 8] |= (uint8_t)(1u << (s % 8));
    a.axes = 1; a.axis[0] = (PadAxis){ 0, 255, 0, 0, 0 };
    return a;
}
int main(void) {
    /* only a gamepad's codes have a number */
    int seen = 0;
    for (int c = 0; c < KEY_CNT; c++) { int i = pad_key_index(c); if (i >= 0) { seen++; CHECK(pad_key_code(i) == c); } }
    CHECK(seen == PAD_KEYS);
    seen = 0;
    for (int c = 0; c < ABS_CNT; c++) { int i = pad_axis_index(c); if (i >= 0) { seen++; CHECK(pad_axis_code(i) == c); } }
    CHECK(seen == PAD_AXES);
    static const int never[] = { KEY_A, KEY_ENTER, KEY_POWER, KEY_VOLUMEUP, KEY_LEFTMETA, BTN_LEFT, BTN_RIGHT, BTN_TOUCH, BTN_TOOL_FINGER, BTN_STYLUS };
    for (size_t i = 0; i < sizeof never / sizeof never[0]; i++) CHECK(pad_key_index(never[i]) < 0);
    CHECK(pad_axis_index(ABS_MT_POSITION_X) < 0 && pad_axis_index(ABS_PRESSURE) < 0 && pad_axis_index(-1) < 0 && pad_key_index(-1) < 0);
    CHECK(pad_key_code(-1) < 0 && pad_key_code(PAD_KEYS) < 0 && pad_axis_code(PAD_AXES) < 0);

    PadHello h = { PAD_HELLO, PAD_VERSION, { 0, 0 } };
    CHECK(pad_hello_ok(&h, sizeof h) && !pad_hello_ok(&h, sizeof h - 1));
    h.version++; CHECK(!pad_hello_ok(&h, sizeof h));

    PadAdd a = good(), o;
    CHECK(pad_add_ok(&a, sizeof a, &o));
    CHECK(!pad_add_ok(&a, sizeof a - 1, &o));
#define BAD(change) do { a = good(); change; CHECK(!pad_add_ok(&a, sizeof a, &o)); } while (0)
    BAD(a.type = PAD_GONE); BAD(a.slot = PAD_MAX); BAD(a.rumble = 2); BAD(a.zero = 1); BAD(a.zero2[1] = 1);
    BAD(a.name[0] = 0); BAD(memset(a.name, 'x', sizeof a.name)); BAD(a.name[3] = '\n'); BAD(a.name[3] = (char)0xc3);
    BAD(memset(a.keys, 0, sizeof a.keys)); BAD(a.keys[PAD_KEY_BYTES - 1] = 0x80); BAD(a.axes |= 1u << PAD_AXES);
    BAD(a.axis[0].max = 0);

    int slot = -1;
    PadGone g = { PAD_GONE, 3, { 0, 0 } };
    CHECK(pad_gone_ok(&g, sizeof g, &slot) && slot == 3);
    g.slot = PAD_MAX; CHECK(!pad_gone_ok(&g, sizeof g, &slot));

    a = good();
    PadFrame f, fo;
#define NEWF() do { memset(&f, 0, sizeof f); f.type = PAD_FRAME; f.slot = 1; f.n = 2; \
    f.c[0] = (PadChange){ EV_KEY, (uint8_t)pad_key_index(BTN_SOUTH), 0, 1 }; f.c[1] = (PadChange){ EV_ABS, 0, 0, 255 }; } while (0)
    NEWF(); CHECK(pad_frame_ok(&f, PAD_FRAME_SIZE(2), &a, &fo));
    CHECK(!pad_frame_ok(&f, PAD_FRAME_SIZE(1), &a, &fo) && !pad_frame_ok(&f, PAD_FRAME_SIZE(3), &a, &fo) && !pad_frame_ok(&f, 3, &a, &fo));
    CHECK(!pad_frame_ok(&f, PAD_FRAME_SIZE(2), NULL, &fo));
#define BADF(change) do { NEWF(); change; CHECK(!pad_frame_ok(&f, PAD_FRAME_SIZE(2), &a, &fo)); } while (0)
    BADF(f.slot = 0); BADF(f.n = 0); BADF(f.zero = 1); BADF(f.c[0].zero = 1);
    BADF(f.c[0].index = (uint8_t)pad_key_index(BTN_EAST));      /* a button it doesn't have */
    BADF(f.c[0].index = 200); BADF(f.c[0].value = 2); BADF(f.c[0].kind = EV_REL); BADF(f.c[0].kind = EV_SYN);
    BADF(f.c[1].index = 1); BADF(f.c[1].index = 250); BADF(f.c[1].value = 256); BADF(f.c[1].value = -1);

    PadRumble r = { PAD_RUMBLE, 0, 65535, 0, PAD_RUMBLE_MS_MAX }, ro;
    CHECK(pad_rumble_ok(&r, sizeof r, &ro) && ro.strong == 65535);
    CHECK(!pad_rumble_ok(&r, sizeof r - 1, &ro) && !pad_rumble_ok(&r, sizeof r + 1, &ro));
    r.ms = PAD_RUMBLE_MS_MAX + 1; CHECK(!pad_rumble_ok(&r, sizeof r, &ro)); r.ms = 1;
    r.slot = PAD_MAX; CHECK(!pad_rumble_ok(&r, sizeof r, &ro)); r.slot = 0;
    r.type = PAD_FRAME; CHECK(!pad_rumble_ok(&r, sizeof r, &ro));

    /* random bytes, from a good message half of the time: whatever is taken keeps every rule */
    srand(7);
    static unsigned char b[sizeof(PadFrame) + 16];
    long taken = 0;
    for (long k = 0; k < 3000000; k++) {
        size_t n;
        if (k & 1) { NEWF(); memcpy(b, &f, sizeof f); n = PAD_FRAME_SIZE(2); for (int j = rand() % 4; j >= 0; j--) b[(size_t)rand() % n] = (unsigned char)rand(); }
        else { n = (size_t)rand() % sizeof b; for (size_t j = 0; j < 24 && j < n; j++) b[j] = (unsigned char)rand(); }
        unsigned char *x = malloc(n ? n : 1);           /* exact size: a read past it is seen */
        memcpy(x, b, n);
        if (pad_frame_ok(x, n, &a, &fo)) {
            taken++;
            for (int i = 0; i < fo.n; i++) CHECK(fo.c[i].kind == EV_KEY ? pad_key_code(fo.c[i].index) == BTN_SOUTH : pad_axis_code(fo.c[i].index) == ABS_X);
        }
        pad_add_ok(x, n, &o); pad_gone_ok(x, n, &slot); pad_hello_ok(x, n);
        if (pad_rumble_ok(x, n, &ro)) CHECK(ro.slot < PAD_MAX && ro.ms <= PAD_RUMBLE_MS_MAX);
        free(x);
    }
    CHECK(taken > 1000);
    printf("padproto-test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
