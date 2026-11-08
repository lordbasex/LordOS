/* inputkind_test.c — an absolute device is a pointer only with a button or a touch (src/inputkind.h, issue #2). */
#include "../src/inputkind.h"
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#define L ((KEY_MAX + 1) / (sizeof(unsigned long) * CHAR_BIT) + 1)
static unsigned long ev[4], ab[8], keys[L], props[4];
static void set(unsigned long *b, int n) { b[n / (sizeof(unsigned long) * CHAR_BIT)] |= 1UL << (n % (sizeof(unsigned long) * CHAR_BIT)); }
static void reset(void) { memset(ev, 0, sizeof ev); memset(ab, 0, sizeof ab); memset(keys, 0, sizeof keys); memset(props, 0, sizeof props); set(ev, EV_ABS); set(ab, ABS_X); set(ab, ABS_Y); }
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
#define IS() input_is_abs_pointer(ev, ab, keys, props)
int main(void) {
    reset();                                   CHECK(!IS());   /* applesmc: X and Y, nothing else */
    reset(); set(ev, EV_KEY); set(keys, BTN_LEFT);  CHECK(IS());    /* a virtual machine's tablet */
    reset(); set(ev, EV_KEY); set(keys, BTN_TOUCH); CHECK(IS());    /* a touch panel with no multitouch */
    reset(); set(ev, EV_KEY); set(keys, BTN_TOOL_PEN); CHECK(IS()); /* a pen */
    reset(); set(ev, EV_KEY); set(keys, BTN_TRIGGER); CHECK(!IS()); /* a joystick */
    reset(); set(ev, EV_KEY); set(keys, BTN_LEFT); set(props, INPUT_PROP_ACCELEROMETER); CHECK(!IS());
    memset(ab, 0, sizeof ab); set(ev, EV_KEY); set(keys, BTN_LEFT); memset(props, 0, sizeof props); CHECK(!IS());

    /* a mouse's extra buttons, and which codes are keys */
    CHECK(input_aux_button(BTN_SIDE) == 3); CHECK(input_aux_button(BTN_BACK) == 3);
    CHECK(input_aux_button(BTN_EXTRA) == 4); CHECK(input_aux_button(BTN_FORWARD) == 4);
    CHECK(input_aux_button(BTN_TASK) == 5);
    CHECK(input_aux_code(3) == BTN_SIDE); CHECK(input_aux_code(input_aux_button(BTN_FORWARD)) == BTN_EXTRA); CHECK(input_aux_code(5) == BTN_TASK);
    CHECK(input_aux_code(0) == 0); CHECK(input_aux_code(6) == 0);
    CHECK(input_aux_button(BTN_LEFT) == -1); CHECK(input_aux_button(KEY_BACK) == -1); CHECK(input_aux_button(0x118) == -1);
    CHECK(input_key_code(KEY_A)); CHECK(input_key_code(KEY_MICMUTE)); CHECK(input_key_code(KEY_EMOJI_PICKER));
    CHECK(input_key_code(KEY_DICTATE)); CHECK(input_key_code(KEY_DO_NOT_DISTURB)); CHECK(input_key_code(KEY_SELECTIVE_SCREENSHOT));
    CHECK(!input_key_code(BTN_LEFT)); CHECK(!input_key_code(BTN_SIDE)); CHECK(!input_key_code(BTN_TOUCH));
    CHECK(!input_key_code(BTN_DPAD_UP)); CHECK(!input_key_code(BTN_TRIGGER_HAPPY5)); CHECK(!input_key_code(0));
    CHECK(!input_key_code(KEY_MAX + 1));

    /* a bitmap as /proc prints it: the MX Master 3's keys, back and forth (sdk/hiddevicemodel.js reads the same) */
    {
        static const unsigned long long words[] = { 0xfffffffffffffffeULL, 0xfebeffdfffefffffULL, 0xff9f207ac14057ffULL,
                                                    0x1000000000007ULL, 0xffff0000ULL };
        unsigned long bits[L] = {0};
        for (int w = 0; w < 5; w++) for (int b = 0; b < 64; b++) if (words[w] >> b & 1) set(bits, w * 64 + b);
        char out[256];
        input_bits_hex(bits, L, out, sizeof out);
        CHECK(!strcmp(out, "ffff0000 1000000000007 ff9f207ac14057ff febeffdfffefffff fffffffffffffffe"));
        CHECK(IK_BIT(bits, BTN_SIDE) && IK_BIT(bits, BTN_EXTRA) && IK_BIT(bits, BTN_TASK) && !IK_BIT(bits, KEY_EMOJI_PICKER));
        memset(bits, 0, sizeof bits);
        input_bits_hex(bits, L, out, sizeof out);
        CHECK(!strcmp(out, "0"));
        set(bits, REL_X); set(bits, REL_Y); set(bits, REL_HWHEEL); set(bits, REL_WHEEL); set(bits, REL_WHEEL_HI_RES); set(bits, REL_HWHEEL_HI_RES);
        input_bits_hex(bits, 1, out, sizeof out);
        CHECK(!strcmp(out, "1943"));                                  /* the MX Master 3's REL= line */
        set(bits, 64 * 3);
        input_bits_hex(bits, L, out, sizeof out);
        CHECK(!strcmp(out, "1 0 0 1943"));                            /* zero words between are kept */
        char tiny[6];
        input_bits_hex(bits, L, tiny, sizeof tiny);                   /* too small: cut at a whole word, terminated */
        CHECK(!strcmp(tiny, "1 0 0"));
    }
    puts(fails ? "inputkind: FAILED" : "inputkind: ok");
    return fails != 0;
}
