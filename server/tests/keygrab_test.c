/* keygrab_test.c — the fixed tables of keys the desktop keeps from Wayland apps (src/wl/keygrab.c). */
#include "../src/wl/keygrab.h"
#include <linux/input-event-codes.h>
#include <stdio.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

int main(void) {
    /* the media row stays with LordOS; the F keys and Esc are the app's */
    static const int kept[] = { KEY_MUTE, KEY_VOLUMEDOWN, KEY_VOLUMEUP, KEY_BRIGHTNESSDOWN, KEY_BRIGHTNESSUP, KEY_KBDILLUMDOWN,
                                KEY_KBDILLUMUP, KEY_PLAYPAUSE, KEY_NEXTSONG, KEY_PREVIOUSSONG, KEY_SYSRQ };
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++) CHECK(keygrab_system_key(kept[i]));
    CHECK(!keygrab_system_key(KEY_ESC));
    CHECK(!keygrab_system_key(KEY_F11));
    CHECK(!keygrab_system_key(KEY_A));

    /* no table: nothing is taken */
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_PASS);
    CHECK(!keygrab_is_remap('c', KG_META));

    /* only the fixed names, and a refused name keeps the table */
    /* Desktops: ⌃ arrows are kept only with the option on, and never with another modifier */
    CHECK(keygrab_set("flow"));
    CHECK(keygrab_match(KEY_LEFT, 0, KG_CTRL) == KG_PASS);
    CHECK(keygrab_match(KEY_UP, 0, KG_CTRL) == KG_PASS);
    CHECK(keygrab_match(KEY_LEFT, 0, KG_META | KG_CTRL) == KG_TAKE);
    CHECK(keygrab_set("flow-desktops"));
    CHECK(keygrab_match(KEY_LEFT, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_RIGHT, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_UP, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_DOWN, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_LEFT, 0, KG_CTRL | KG_SHIFT) == KG_PASS);      /* selecting by word */
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_HOLD);
    CHECK(keygrab_is_remap('c', KG_META));
    CHECK(keygrab_set("classic"));
    CHECK(keygrab_match(KEY_LEFT, 0, KG_META | KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_F4, 0, KG_META | KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_D, 'd', KG_META | KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_LEFT, 0, KG_CTRL) == KG_PASS);
    /* the switcher's keys, from Settings → Keyboard */
    CHECK(keygrab_set("flow+tab-alt"));
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_HOLD);
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT | KG_SHIFT) == KG_HOLD);
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_PASS);
    CHECK(keygrab_set("classic+tab-both"));
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_HOLD);
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_HOLD);
    CHECK(keygrab_set("classic+tab-meta"));
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_PASS);
    CHECK(keygrab_match(0, 'w', KG_META) == KG_TAKE);
    CHECK(!keygrab_set("flow+tab-x"));
    CHECK(!keygrab_set("flow+x"));
    CHECK(keygrab_set("classic"));
    CHECK(!keygrab_set("flow "));
    CHECK(!keygrab_set("alt+x"));
    CHECK(!keygrab_set(NULL));
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_HOLD);

    /* Lord Classic */
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT | KG_SHIFT) == KG_HOLD);
    CHECK(keygrab_match(KEY_TAB, 0, KG_CTRL) == KG_PASS);                  /* Ctrl+Tab stays with the apps */
    CHECK(keygrab_match(KEY_F4, 0, KG_ALT) == KG_TAKE);
    CHECK(keygrab_match(KEY_F4, 0, 0) == KG_PASS);
    CHECK(keygrab_match(KEY_ESC, 0, KG_CTRL | KG_SHIFT) == KG_TAKE);
    CHECK(keygrab_match(KEY_ESC, 0, KG_CTRL) == KG_PASS);
    CHECK(keygrab_match(KEY_A, 'a', KG_META) == KG_TAKE);
    CHECK(keygrab_match(KEY_A, 'a', KG_CTRL) == KG_PASS);
    CHECK(keygrab_match(KEY_S, 's', KG_META | KG_SHIFT) == KG_TAKE);
    CHECK(keygrab_match(KEY_S, 's', KG_META) == KG_PASS);
    CHECK(keygrab_match(KEY_5, 0, KG_META) == KG_TAKE);
    CHECK(keygrab_match(KEY_0, 0, KG_META) == KG_PASS);
    CHECK(keygrab_match(KEY_Q, 'q', KG_CTRL) == KG_PASS);                  /* Ctrl+Q is never global */
    CHECK(!keygrab_is_remap('c', KG_META));                                /* no ❖ → Ctrl here */

    /* Lord Flow */
    CHECK(keygrab_set("flow"));
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_PASS);
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_HOLD);
    CHECK(keygrab_match(KEY_M, 'm', KG_META) == KG_TAKE);
    CHECK(keygrab_match(KEY_H, 'h', KG_META | KG_ALT) == KG_TAKE);
    CHECK(keygrab_match(KEY_COMMA, 0, KG_META) == KG_TAKE);
    for (const char *p = "cvxazftwnlrps"; *p; p++) CHECK(keygrab_is_remap(*p, KG_META));
    CHECK(!keygrab_is_remap('q', KG_META));
    CHECK(!keygrab_is_remap('m', KG_META));
    CHECK(!keygrab_is_remap('v', KG_META | KG_SHIFT));
    CHECK(!keygrab_is_remap('c', KG_CTRL));
    CHECK(!keygrab_is_remap(0, KG_META));

    /* the letter follows the layout, and the position only where the layout has no Latin letters */
    CHECK(keygrab_letter(KEY_A, "a") == 'a');
    CHECK(keygrab_letter(KEY_Q, "a") == 'a');                              /* the A of an AZERTY keyboard */
    CHECK(keygrab_letter(KEY_A, "A") == 'a');
    CHECK(keygrab_letter(KEY_C, "\xd1\x81") == 'c');                       /* Cyrillic */
    CHECK(keygrab_letter(KEY_1, "1") == 0);
    CHECK(keygrab_letter(KEY_1, "&") == 0);
    CHECK(keygrab_letter(KEY_TAB, "") == 0);
    CHECK(keygrab_letter(KEY_A, "") == 'a');
    CHECK(keygrab_letter(KEY_A, NULL) == 'a');

    /* a letter key never matches through its code: on Dvorak the V position is K */
    CHECK(keygrab_set("classic"));
    CHECK(keygrab_match(KEY_COMMA, 'w', KG_META) == KG_PASS);

    CHECK(keygrab_set(""));
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_PASS);

    /* the keys that name a desktop function are LordOS's too; Back, Forward, Home and F13-F24 are the app's */
    static const int desk[] = { KEY_MICMUTE, KEY_KBDILLUMTOGGLE, KEY_PRINT, KEY_SCREENLOCK, KEY_ALL_APPLICATIONS, KEY_SCALE,
                                KEY_SEARCH, KEY_CALC, KEY_FILE, KEY_COMPUTER, KEY_MAIL, KEY_WWW };
    for (size_t i = 0; i < sizeof desk / sizeof desk[0]; i++) CHECK(keygrab_system_key(desk[i]));
    CHECK(!keygrab_system_key(KEY_BACK));
    CHECK(!keygrab_system_key(KEY_FORWARD));
    CHECK(!keygrab_system_key(KEY_HOMEPAGE));
    CHECK(!keygrab_system_key(KEY_F20));

    /* what can be given an action: never a key that types, a modifier, Esc, the arrows or F1-F12 */
    static const int yes[] = { KEY_SYSRQ, KEY_MUTE, KEY_CALC, KEY_BACK, KEY_FORWARD, KEY_F13, KEY_F20, KEY_F24, KEY_MICMUTE, KEY_PAUSE,
                               BTN_SIDE, BTN_EXTRA, BTN_FORWARD, BTN_BACK, BTN_TASK, KEY_EMOJI_PICKER, KEY_DICTATE,
                               KEY_DO_NOT_DISTURB, KEY_SELECTIVE_SCREENSHOT, KEY_VOICECOMMAND };
    static const int no[] = { KEY_A, KEY_Z, KEY_1, KEY_SPACE, KEY_ENTER, KEY_BACKSPACE, KEY_TAB, KEY_ESC, KEY_LEFTSHIFT,
                              KEY_LEFTCTRL, KEY_LEFTALT, KEY_RIGHTALT, KEY_LEFTMETA, KEY_RIGHTMETA, KEY_COMPOSE, KEY_F1,
                              KEY_F12, KEY_LEFT, KEY_UP, KEY_DELETE, KEY_HOME, KEY_KPEQUAL, KEY_KPCOMMA, KEY_HANGEUL,
                              KEY_KPLEFTPAREN, BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_TOUCH, BTN_DPAD_UP, BTN_TRIGGER_HAPPY1,
                              BTN_MISC, 0, -1, KEY_MAX + 1, 100000 };
    for (size_t i = 0; i < sizeof yes / sizeof yes[0]; i++) CHECK(keygrab_assignable(yes[i]));
    for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) CHECK(!keygrab_assignable(no[i]));

    /* claims: per device, only assignable codes, a bounded list replaced whole */
    keygrab_claim_clear();
    CHECK(keygrab_claim_add(0x046d, 0x408a, KEY_F20));
    CHECK(keygrab_claim_add(0x046d, 0x4082, BTN_SIDE));
    CHECK(keygrab_claim_add(0x046d, 0x4082, BTN_SIDE));            /* again: still one */
    CHECK(!keygrab_claim_add(0x046d, 0x408a, KEY_A));
    CHECK(!keygrab_claim_add(0x046d, 0x408a, KEY_ESC));
    CHECK(!keygrab_claim_add(-1, 0x408a, KEY_F20));
    CHECK(!keygrab_claim_add(0x10000, 0x408a, KEY_F20));
    CHECK(keygrab_claimed_by(0x046d, 0x408a, KEY_F20));
    CHECK(!keygrab_claimed_by(0x046d, 0x4082, KEY_F20));            /* the same key on another device is the app's */
    keygrab_set_source(0x046d, 0x408a);
    CHECK(keygrab_claimed(KEY_F20));
    CHECK(!keygrab_claimed(KEY_F19));
    keygrab_set_source(0x1234, 0x5678);
    CHECK(!keygrab_claimed(KEY_F20));
    keygrab_set_source(-1, -1);                                     /* the on-screen keyboard, the remote desktop */
    CHECK(!keygrab_claimed(KEY_F20));
    int took = 0;
    for (int i = 0; i < KEYGRAB_CLAIMS_MAX + 10; i++) took += keygrab_claim_add(0x1111, i, KEY_F13);
    CHECK(took == KEYGRAB_CLAIMS_MAX - 2);                          /* two were already there */
    keygrab_claim_clear();
    CHECK(!keygrab_claimed_by(0x046d, 0x408a, KEY_F20));
    printf(fails ? "keygrab: %d failed\n" : "keygrab: ok\n", fails);
    return fails != 0;
}
