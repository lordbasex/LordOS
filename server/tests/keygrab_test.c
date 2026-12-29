/* keygrab_test.c — the fixed tables of keys the desktop keeps from Wayland apps (src/wl/keygrab.c). */
#include "../src/wl/keygrab.h"
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>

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

    /* no table: nothing is taken but ⌥Space, the window menu of every theme (0.8.9.6.3) */
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_PASS);
    CHECK(!keygrab_is_remap('c', KG_META));
    CHECK(keygrab_match(KEY_SPACE, 0, KG_ALT) == KG_TAKE);
    CHECK(keygrab_match(KEY_SPACE, 0, KG_ALT | KG_SHIFT) == KG_PASS);
    CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL) == KG_PASS);
    CHECK(keygrab_match(KEY_SPACE, 0, 0) == KG_PASS);
    CHECK(keygrab_set("flow") && keygrab_match(KEY_SPACE, 0, KG_ALT) == KG_TAKE);
    CHECK(keygrab_set("classic") && keygrab_match(KEY_SPACE, 0, KG_ALT) == KG_TAKE);
    CHECK(keygrab_set("workspaces") && keygrab_match(KEY_SPACE, 0, KG_ALT) == KG_TAKE);
    /* ⌥F4, Close Window (QA K-1): the window menu shows it in every theme, so every table and none keeps it from the app
     * in front (it was `classic` only: in Flow, the Cube and Workspaces it reached the app and closed nothing); exact
     * modifiers, F4 only, and never through the Android/isolated-app table, which is plain F4's */
    {
        static const char *const all[] = { "", "flow", "flow-desktops", "flow+tab-alt", "classic", "classic+tab-meta", "workspaces", "workspaces-desktops" };
        for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
            CHECK(keygrab_set(all[i]));
            CHECK(keygrab_match(KEY_F4, 0, KG_ALT) == KG_TAKE);
            CHECK(keygrab_match(KEY_F4, 0, KG_ALT | KG_SHIFT) == KG_PASS);
            CHECK(keygrab_match(KEY_F4, 0, KG_ALT | KG_CTRL) == KG_PASS);
            CHECK(keygrab_match(KEY_F4, 0, KG_ALT | KG_META) == KG_PASS);
            CHECK(keygrab_match(KEY_F4, 0, KG_CTRL) == KG_PASS);
            CHECK(keygrab_match(KEY_F4, 0, 0) == KG_PASS);                  /* plain F4 stays a Linux app's */
            CHECK(keygrab_match(KEY_F3, 0, KG_ALT) == KG_PASS);
            CHECK(keygrab_match(KEY_F5, 0, KG_ALT) == KG_PASS);
            CHECK(keygrab_match(KEY_F, 'f', KG_ALT) == KG_PASS);
            CHECK(keygrab_match_ours(KEY_F4, 0, KG_ALT, 1, 0) == KG_PASS);  /* (wl.c asks keygrab_match first) */
        }
        CHECK(keygrab_set(""));
    }
    CHECK(keygrab_set(""));

    /* (#529) ⌃⌥Space and ❖⌥Space, the next input source: the shell's over a Linux app only with two or more sources
     * ("+kbd" last), in every table and with none; exact modifiers, Space only. With one source they are the app's. */
    {
        static const char *const one[] = { "", "flow", "flow-desktops", "flow+tab-alt", "classic", "classic+tab-meta", "workspaces", "workspaces-desktops+tab-both" };
        for (size_t i = 0; i < sizeof one / sizeof one[0]; i++) {
            char name[48];
            snprintf(name, sizeof name, "%s", one[i]);
            CHECK(keygrab_set(name));
            CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_PASS);
            CHECK(keygrab_match(KEY_SPACE, 0, KG_META | KG_ALT) == KG_PASS);
            snprintf(name, sizeof name, "%s+kbd", one[i]);
            CHECK(keygrab_set(name));
            CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_TAKE);
            CHECK(keygrab_match(KEY_SPACE, 0, KG_META | KG_ALT) == KG_TAKE);
            CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT | KG_SHIFT) == KG_PASS);
            CHECK(keygrab_match(KEY_SPACE, 0, KG_META | KG_ALT | KG_CTRL) == KG_PASS);
            CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL) == KG_PASS);          /* ⌃Space: the app's (an input method's) */
            CHECK(keygrab_match(KEY_SPACE, 0, KG_ALT) == KG_TAKE);           /* ⌥Space: the window menu, as before */
            CHECK(keygrab_match(KEY_ENTER, 0, KG_CTRL | KG_ALT) == KG_PASS);
            CHECK(keygrab_match(KEY_ZENKAKUHANKAKU, 0, 0) == KG_TAKE);       /* 半角/全角 (#675), alone */
            CHECK(keygrab_match(KEY_ZENKAKUHANKAKU, 0, KG_SHIFT) == KG_PASS);
            CHECK(keygrab_match(KEY_S, 's', KG_CTRL | KG_ALT) == KG_PASS);
            CHECK(keygrab_match_ours(KEY_SPACE, 0, KG_CTRL | KG_ALT, 1, 1) == KG_PASS);
            /* the name without "+kbd" again: the app gets them back (a source was removed in Settings) */
            CHECK(keygrab_set(one[i]));
            CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_PASS);
            CHECK(keygrab_match(KEY_ZENKAKUHANKAKU, 0, 0) == KG_PASS);
        }
        /* "+kbd" only last, once; a refused name keeps the state it had */
        CHECK(keygrab_set("flow+kbd"));
        CHECK(!keygrab_set("flow+kbd+kbd"));
        CHECK(!keygrab_set("flow+kbd+tab-alt"));
        CHECK(!keygrab_set("flow+kbdx"));
        CHECK(!keygrab_set("kbd"));
        CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_TAKE);
        CHECK(keygrab_set("classic+tab-alt+kbd") && keygrab_match(KEY_TAB, 0, KG_ALT) == KG_HOLD);
        CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_TAKE);
        CHECK(!keygrab_set("flow+tab-alt+kbd+tab-meta+aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
        CHECK(keygrab_set("+kbd") && keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_TAKE);
        CHECK(keygrab_set(""));
        CHECK(keygrab_match(KEY_SPACE, 0, KG_CTRL | KG_ALT) == KG_PASS);
    }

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

    /* Classic */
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

    /* Flow */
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

    /* Workspaces: Flow's keys plus ⌃F2 (the bars' focus); Flow itself leaves ⌃F2 to the app */
    CHECK(keygrab_set("workspaces"));
    CHECK(keygrab_match(KEY_F2, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_HOLD);
    CHECK(keygrab_match(KEY_LEFT, 0, KG_CTRL) == KG_PASS);
    CHECK(keygrab_match(KEY_3, 0, KG_META) == KG_TAKE);
    CHECK(keygrab_match(KEY_SLASH, 0, KG_META) == KG_TAKE);
    CHECK(keygrab_match(KEY_ESC, 0, KG_META | KG_ALT) == KG_TAKE);
    CHECK(keygrab_set("workspaces-desktops+tab-meta"));
    CHECK(keygrab_match(KEY_F2, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_HOLD);
    CHECK(keygrab_match(KEY_LEFT, 0, KG_CTRL) == KG_TAKE);
    CHECK(keygrab_set("workspaces+tab-alt"));                       /* the switcher on ⌥Tab: ❖Tab is the activities' */
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_TAKE);
    CHECK(keygrab_match(KEY_TAB, 0, KG_META | KG_SHIFT) == KG_TAKE);
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_HOLD);
    CHECK(keygrab_set("flow+tab-alt"));
    CHECK(keygrab_match(KEY_TAB, 0, KG_META) == KG_PASS);
    CHECK(keygrab_match(KEY_3, 0, KG_META) == KG_PASS);
    CHECK(keygrab_set("flow"));
    CHECK(keygrab_match(KEY_F2, 0, KG_CTRL) == KG_PASS);
    CHECK(!keygrab_set("workspacesx"));

    /* ws239 e2e: F4 alone, Flow's and the Cube's launcher, over an Android app's window (wl.c asks only for one); every
     * other app keeps F4, and Android keeps it with a modifier and in the themes where F4 is nothing */
    CHECK(keygrab_set("flow"));
    CHECK(keygrab_match(KEY_F4, 0, 0) == KG_PASS);                       /* an ordinary Linux app still gets F4 */
    CHECK(keygrab_match_android(KEY_F4, 0, 0) == KG_TAKE);
    CHECK(keygrab_match_android(KEY_F4, 0, KG_ALT) == KG_PASS);
    CHECK(keygrab_match_android(KEY_F4, 0, KG_CTRL) == KG_PASS);
    CHECK(keygrab_match_android(KEY_F4, 0, KG_SHIFT) == KG_PASS);
    CHECK(keygrab_match_android(KEY_F3, 0, 0) == KG_PASS);
    CHECK(keygrab_match_android(KEY_A, 'a', 0) == KG_PASS);
    CHECK(keygrab_match_android(KEY_ENTER, 0, 0) == KG_PASS);
    CHECK(keygrab_set("flow-desktops+tab-meta") && keygrab_match_android(KEY_F4, 0, 0) == KG_TAKE);
    CHECK(keygrab_set("workspaces") && keygrab_match_android(KEY_F4, 0, 0) == KG_PASS);
    CHECK(keygrab_set("workspaces-desktops") && keygrab_match_android(KEY_F4, 0, 0) == KG_PASS);
    CHECK(keygrab_set("classic") && keygrab_match_android(KEY_F4, 0, 0) == KG_PASS);
    /* ws240 e2e: the same over one of LordOS's own isolated apps (Reminders, Calendar); never over another Linux app */
    CHECK(keygrab_set("flow"));
    CHECK(keygrab_match_ours(KEY_F4, 0, 0, 0, 1) == KG_TAKE);
    CHECK(keygrab_match_ours(KEY_F4, 0, 0, 1, 0) == KG_TAKE);
    CHECK(keygrab_match_ours(KEY_F4, 0, 0, 0, 0) == KG_PASS);
    CHECK(keygrab_match_ours(KEY_F4, 0, KG_ALT, 0, 1) == KG_PASS);
    CHECK(keygrab_match_ours(KEY_F3, 0, 0, 0, 1) == KG_PASS);
    CHECK(keygrab_set("classic") && keygrab_match_ours(KEY_F4, 0, 0, 0, 1) == KG_PASS);
    CHECK(keygrab_set("") && keygrab_match_android(KEY_F4, 0, 0) == KG_PASS);

    CHECK(keygrab_set(""));
    CHECK(keygrab_match(KEY_TAB, 0, KG_ALT) == KG_PASS);
    printf(fails ? "keygrab: %d failed\n" : "keygrab: ok\n", fails);
    return fails != 0;
}
