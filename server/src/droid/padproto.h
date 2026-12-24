/* padproto.h — the messages between lord-server and Android's input reader (EventHub) about game controllers
 * (docs/ANDROID-CONTROLLERS.md; AGENTS.md "Game controllers for Android"). The same file is in both: it is only
 * constants, fixed structures and pure checks, in C and C++, tested and fuzzed by tests/padproto_test.c.
 *
 * One SOCK_SEQPACKET packet is one message. Both ends are on the same computer: native byte order, CLOCK_MONOTONIC.
 *   to Android    PAD_HELLO  the version, first
 *                 PAD_ADD    a controller: a slot, its model, its buttons and axes
 *                 PAD_GONE   that slot is free
 *                 PAD_FRAME  what changed in one report: gamepad buttons and axes the description has, nothing else
 *   from Android  PAD_RUMBLE two strengths for at most PAD_RUMBLE_MS_MAX; 0 ms stops
 * Anything of another size, type, slot, code or range is refused by the checks here. */
#ifndef LORD_PADPROTO_H
#define LORD_PADPROTO_H
#include <linux/input-event-codes.h>
#include <stdint.h>
#include <string.h>

#define PAD_VERSION        1
#define PAD_MAX            4
#define PAD_NAME_MAX       64
#define PAD_KEYS           76       /* PAD_KEY_* below: joystick and gamepad 32, d-pad 4, trigger-happy 40 */
#define PAD_KEY_BYTES      10
#define PAD_AXES           19       /* ABS_X..ABS_RZ, THROTTLE, RUDDER, WHEEL, GAS, BRAKE, HAT0X..HAT3Y */
#define PAD_FRAME_MAX      (PAD_KEYS + PAD_AXES)
#define PAD_RUMBLE_MS_MAX  5000

enum { PAD_HELLO = 1, PAD_ADD = 2, PAD_GONE = 3, PAD_FRAME = 4, PAD_RUMBLE = 16 };

typedef struct { uint8_t type, version, zero[2]; } PadHello;
typedef struct { int32_t min, max, fuzz, flat, res; } PadAxis;
typedef struct {
    uint8_t type, slot, rumble, zero;
    uint16_t bus, vendor, product, version;
    char name[PAD_NAME_MAX];            /* one of LordOS's own names for models, NUL-terminated: never what the device says */
    uint8_t keys[PAD_KEY_BYTES];        /* bit i: pad_key_code(i) */
    uint8_t zero2[2];
    uint32_t axes;                      /* bit i: pad_axis_code(i) */
    PadAxis axis[PAD_AXES];
} PadAdd;
typedef struct { uint8_t type, slot, zero[2]; } PadGone;
typedef struct { uint8_t kind, index; uint16_t zero; int32_t value; } PadChange;   /* kind: EV_KEY or EV_ABS; index: of key or axis */
typedef struct { uint8_t type, slot; uint16_t n; uint32_t zero; uint64_t time_us; PadChange c[PAD_FRAME_MAX]; } PadFrame;
typedef struct { uint8_t type, slot; uint16_t strong, weak, ms; } PadRumble;
#define PAD_FRAME_SIZE(n)  (sizeof(PadFrame) - sizeof(PadChange) * (PAD_FRAME_MAX - (n)))

/* index ↔ the kernel's code; -1 for anything that isn't a gamepad's */
static inline int pad_key_code(int i) {
    if (i >= 0 && i < 32) return BTN_JOYSTICK + i;                       /* 0x120–0x13f */
    if (i >= 32 && i < 36) return BTN_DPAD_UP + (i - 32);
    return i >= 36 && i < PAD_KEYS ? BTN_TRIGGER_HAPPY1 + (i - 36) : -1;
}
static inline int pad_key_index(int code) {
    if (code >= BTN_JOYSTICK && code < BTN_JOYSTICK + 32) return code - BTN_JOYSTICK;
    if (code >= BTN_DPAD_UP && code <= BTN_DPAD_RIGHT) return 32 + code - BTN_DPAD_UP;
    return code >= BTN_TRIGGER_HAPPY1 && code <= BTN_TRIGGER_HAPPY40 ? 36 + code - BTN_TRIGGER_HAPPY1 : -1;
}
static inline int pad_axis_code(int i) {
    if (i >= 0 && i < 11) return ABS_X + i;                              /* ABS_X..ABS_BRAKE, 0–10 */
    return i >= 11 && i < PAD_AXES ? ABS_HAT0X + (i - 11) : -1;
}
static inline int pad_axis_index(int code) {
    if (code >= ABS_X && code <= ABS_BRAKE) return code - ABS_X;
    return code >= ABS_HAT0X && code <= ABS_HAT3Y ? 11 + code - ABS_HAT0X : -1;
}
static inline int pad_bit(const uint8_t *b, int i) { return b[i / 8] >> (i % 8) & 1; }
/* Where an axis rests, the value both ends start from. A stick rests in the middle and a trigger at its start. The kernel doesn't
 * say which is which: with a right stick on RX and RY, Z and RZ are the triggers (Xbox, PlayStation); without one they are the
 * right stick. */
static inline int pad_neutral(const PadAdd *a, int i) {
    if (i < 0 || i >= PAD_AXES) return 0;
    int c = pad_axis_code(i), lo = a->axis[i].min, hi = a->axis[i].max;
    int right = (a->axes >> ABS_RX & 1) && (a->axes >> ABS_RY & 1);
    if (c == ABS_THROTTLE || c == ABS_GAS || c == ABS_BRAKE || (right && (c == ABS_Z || c == ABS_RZ))) return lo;
    if (lo < 0 && hi > 0) return 0;
    return (int)(((long long)lo + hi + 1) / 2);
}

static inline int pad_hello_ok(const void *p, size_t n) {
    PadHello h;
    if (n != sizeof h) return 0;
    memcpy(&h, p, sizeof h);
    return h.type == PAD_HELLO && h.version == PAD_VERSION && !h.zero[0] && !h.zero[1];
}
static inline int pad_add_ok(const void *p, size_t n, PadAdd *a) {
    if (n != sizeof *a) return 0;
    memcpy(a, p, sizeof *a);
    if (a->type != PAD_ADD || a->slot >= PAD_MAX || a->rumble > 1 || a->zero || a->zero2[0] || a->zero2[1]) return 0;
    if (!a->name[0] || !memchr(a->name, 0, sizeof a->name)) return 0;
    for (const char *c = a->name; *c; c++) if (*c < 0x20 || *c > 0x7e) return 0;
    if (a->keys[PAD_KEY_BYTES - 1] >> (PAD_KEYS % 8) || a->axes >> PAD_AXES) return 0;
    int keys = 0;
    for (int i = 0; i < PAD_KEYS; i++) keys += pad_bit(a->keys, i);
    if (!keys) return 0;
    for (int i = 0; i < PAD_AXES; i++) if (a->axes >> i & 1 && a->axis[i].min >= a->axis[i].max) return 0;
    return 1;
}
static inline int pad_gone_ok(const void *p, size_t n, int *slot) {
    PadGone g;
    if (n != sizeof g) return 0;
    memcpy(&g, p, sizeof g);
    if (g.type != PAD_GONE || g.slot >= PAD_MAX || g.zero[0] || g.zero[1]) return 0;
    *slot = g.slot;
    return 1;
}
/* a frame for the controller described by a (the slot's): every change one it has, a button 0 or 1, an axis in its range */
static inline int pad_frame_ok(const void *p, size_t n, const PadAdd *a, PadFrame *f) {
    if (n < PAD_FRAME_SIZE(1) || n > sizeof *f) return 0;
    memcpy(f, p, n);
    if (f->type != PAD_FRAME || f->zero || !f->n || f->n > PAD_FRAME_MAX || n != PAD_FRAME_SIZE(f->n)) return 0;
    if (!a || a->type != PAD_ADD || f->slot != a->slot) return 0;
    for (int i = 0; i < f->n; i++) {
        const PadChange *c = &f->c[i];
        if (c->zero) return 0;
        if (c->kind == EV_KEY) {
            if (c->index >= PAD_KEYS || !pad_bit(a->keys, c->index) || (c->value != 0 && c->value != 1)) return 0;
        } else if (c->kind == EV_ABS) {
            if (c->index >= PAD_AXES || !(a->axes >> c->index & 1) || c->value < a->axis[c->index].min || c->value > a->axis[c->index].max) return 0;
        } else return 0;
    }
    return 1;
}
/* the only thing Android may ask */
static inline int pad_rumble_ok(const void *p, size_t n, PadRumble *r) {
    if (n != sizeof *r) return 0;
    memcpy(r, p, sizeof *r);
    return r->type == PAD_RUMBLE && r->slot < PAD_MAX && r->ms <= PAD_RUMBLE_MS_MAX;
}
#endif
