/* inputkind.h — what makes an absolute device a pointer. X and Y alone don't: a laptop's motion sensor (applesmc, on
 * Intel MacBooks) and a joystick report them too, and read as a tablet they pull the pointer to the middle of the screen
 * at every sample. A pointer has a button or a touch, and isn't marked as an accelerometer.
 *
 * Also which EV_KEY codes are keys and which are a mouse's extra buttons, and a capability bitmap as text
 * (docs/SHORTCUTS.md, "Special keys and buttons"). */
#ifndef LORD_INPUTKIND_H
#define LORD_INPUTKIND_H
#include <linux/input-event-codes.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>

#define IK_BIT(bits, n) (((bits)[(n) / (sizeof(unsigned long) * CHAR_BIT)] >> ((n) % (sizeof(unsigned long) * CHAR_BIT))) & 1UL)

static inline int input_is_abs_pointer(const unsigned long *ev, const unsigned long *abs, const unsigned long *keys, const unsigned long *props) {
    if (!IK_BIT(ev, EV_ABS) || !IK_BIT(abs, ABS_X) || !IK_BIT(abs, ABS_Y)) return 0;
    if (IK_BIT(props, INPUT_PROP_ACCELEROMETER)) return 0;
    return IK_BIT(ev, EV_KEY) && (IK_BIT(keys, BTN_LEFT) || IK_BIT(keys, BTN_TOUCH) || IK_BIT(keys, BTN_STYLUS) || IK_BIT(keys, BTN_TOOL_PEN) || IK_BIT(keys, BTN_TOOL_FINGER));
}

/* A mouse's extra buttons, numbered after the DOM's (0 left, 1 middle, 2 right): 3 back (BTN_SIDE, or BTN_BACK on the
 * mice that send that one), 4 forward (BTN_EXTRA, BTN_FORWARD), 5 BTN_TASK. -1 for any other code. Wayland apps get
 * BTN_SIDE, BTN_EXTRA and BTN_TASK for them (wl_pointer in wl/wl.c), whichever of each pair the mouse sent. */
static inline int input_aux_button(int code) {
    switch (code) {
    case BTN_SIDE: case BTN_BACK: return 3;
    case BTN_EXTRA: case BTN_FORWARD: return 4;
    case BTN_TASK: return 5;
    default: return -1;
    }
}

/* The code a button number stands for, whichever of its pair the mouse sent: BTN_SIDE, BTN_EXTRA, BTN_TASK. That
 * code is what a Wayland app gets, what Settings assigns and what lord.wayland.claimKeys names. 0 for others. */
static inline int input_aux_code(int button) {
    return button == 3 ? BTN_SIDE : button == 4 ? BTN_EXTRA : button == 5 ? BTN_TASK : 0;
}

/* Is this EV_KEY code a key (it goes to JavaScript and the apps as a key) rather than a button? Keys are below
 * BTN_MISC and from KEY_OK up (KEY_EMOJI_PICKER, KEY_DICTATE, KEY_DO_NOT_DISTURB…), except a game pad's
 * BTN_DPAD_* and BTN_TRIGGER_HAPPY*. */
static inline int input_key_code(int code) {
    if (code <= 0 || code > KEY_MAX) return 0;
    if (code < BTN_MISC) return 1;
    if (code < KEY_OK) return 0;
    if (code >= BTN_DPAD_UP && code <= BTN_DPAD_RIGHT) return 0;
    if (code >= BTN_TRIGGER_HAPPY && code <= BTN_TRIGGER_HAPPY40) return 0;
    return 1;
}

/* Bit `b` of 64-bit word `w` of a bitmap of `nbits` bits. */
static inline unsigned long long input_bits_word(const unsigned long *bits, size_t nbits, size_t w) {
    unsigned long long v = 0;
    for (size_t b = 0; b < 64 && w * 64 + b < nbits; b++) if (IK_BIT(bits, w * 64 + b)) v |= 1ULL << b;
    return v;
}

/* A capability bitmap as /proc/bus/input/devices prints it on a 64-bit machine: 64-bit words in hexadecimal, the most
 * significant first, the zero words above the highest set bit left out, and "0" when nothing is set.
 * sdk/hiddevicemodel.js reads it back (decodeBits). Returns the length written; out is always terminated. */
static inline int input_bits_hex(const unsigned long *bits, size_t nlongs, char *out, size_t n) {
    if (!n) return 0;
    out[0] = 0;
    size_t nbits = nlongs * sizeof(unsigned long) * CHAR_BIT, words = (nbits + 63) / 64;
    size_t top = 0;
    int any = 0;
    for (size_t w = 0; w < words; w++) if (input_bits_word(bits, nbits, w)) { top = w; any = 1; }
    if (!any) return snprintf(out, n, "0") == 1 && n > 1 ? 1 : 0;
    size_t o = 0;
    for (size_t w = top + 1; w-- > 0;) {
        int k = snprintf(out + o, n - o, "%s%llx", w == top ? "" : " ", input_bits_word(bits, nbits, w));
        if (k < 0 || (size_t)k >= n - o) { out[o] = 0; return (int)o; }
        o += (size_t)k;
    }
    return (int)o;
}
#endif
