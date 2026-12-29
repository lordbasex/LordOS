/* keygrab.c — the keys the desktop keeps from a focused Wayland app.
 *
 * A focused app gets every key before the theme (wl_key in wl.c). The few combinations a theme needs
 * over an app live here, in fixed tables written at build time: keyboard keys only (no pointer, no
 * text), each one a modifier set plus a letter or an evdev code. The shell chooses a table by name
 * with lord.wayland.grabKeys; nothing can add an entry. lord.wayland does not exist in an isolated
 * app's process (js_broker_register), and that process has no compositor to change anyway.
 *
 * Letters are compared by what the layout produces, as sdk/shortcuts.js does, so ❖Z is the key
 * printed Z on any Latin layout; everything else by its position. */
#include "keygrab.h"
#include "../inputkind.h"
#include <linux/input-event-codes.h>
#include <string.h>

typedef struct { unsigned char mods; char letter; unsigned short code; unsigned char how; } Grab;

/* The grave key is ❖`; ❖Tab and ❖Esc, like ❖`, are already kept from isolated apps by
 * system_meta_key in wl.c: they are listed only when they need more than that. */
static const Grab flow[] = {
    { KG_META, 0, KEY_TAB, KG_HOLD },
    { KG_META | KG_SHIFT, 0, KEY_TAB, KG_HOLD },
    { KG_META, 'm', 0, KG_TAKE },
    { KG_META, 'h', 0, KG_TAKE },
    { KG_META | KG_ALT, 'h', 0, KG_TAKE },
    { KG_META | KG_ALT, 'd', 0, KG_TAKE },
    { KG_META, 0, KEY_COMMA, KG_TAKE },
    { KG_META | KG_CTRL, 0, KEY_LEFT, KG_TAKE }, { KG_META | KG_CTRL, 0, KEY_RIGHT, KG_TAKE },
};

/* Flow with Settings → Desktop & Dock's Desktops arrows on (off by default since 0.8.9.1, #201): ⌃ arrows are
 * word movement in a Linux app, so the person chooses. Kept together with `flow` by being a second table. */
static const Grab flow_desktops[] = {
    { KG_META, 0, KEY_TAB, KG_HOLD },
    { KG_META | KG_SHIFT, 0, KEY_TAB, KG_HOLD },
    { KG_META, 'm', 0, KG_TAKE },
    { KG_META, 'h', 0, KG_TAKE },
    { KG_META | KG_ALT, 'h', 0, KG_TAKE },
    { KG_META | KG_ALT, 'd', 0, KG_TAKE },
    { KG_META, 0, KEY_COMMA, KG_TAKE },
    { KG_META | KG_CTRL, 0, KEY_LEFT, KG_TAKE }, { KG_META | KG_CTRL, 0, KEY_RIGHT, KG_TAKE },
    { KG_CTRL, 0, KEY_LEFT, KG_TAKE }, { KG_CTRL, 0, KEY_RIGHT, KG_TAKE },
    { KG_CTRL, 0, KEY_UP, KG_TAKE }, { KG_CTRL, 0, KEY_DOWN, KG_TAKE },
};

/* Workspaces: Flow's table (`workspaces` = flow, `workspaces-desktops` = flow-desktops), ⌃F2, which moves
 * the keyboard to the Context Spine and the activity strip (the bars' own focus, themes/workspaces/barfocus.js), and
 * ❖1…❖9, the activity at that position, ❖/, the list of shortcuts, and ❖⌥Esc, Force Quit. With the app switcher on ⌥Tab only (Settings → Keyboard, "+tab-alt"), ❖Tab
 * and ❖⇧Tab are the theme's too: the next and the previous activity (keygrab_match). */
static const Grab workspaces_extra[] = {
    { KG_CTRL, 0, KEY_F2, KG_TAKE },
    { KG_META, 0, KEY_SLASH, KG_TAKE },                              /* the theme's list of shortcuts */
    { KG_META | KG_ALT, 0, KEY_ESC, KG_TAKE },                       /* Force Quit, over the app that doesn't answer */
    { KG_META, 0, KEY_1, KG_TAKE }, { KG_META, 0, KEY_2, KG_TAKE }, { KG_META, 0, KEY_3, KG_TAKE },
    { KG_META, 0, KEY_4, KG_TAKE }, { KG_META, 0, KEY_5, KG_TAKE }, { KG_META, 0, KEY_6, KG_TAKE },
    { KG_META, 0, KEY_7, KG_TAKE }, { KG_META, 0, KEY_8, KG_TAKE }, { KG_META, 0, KEY_9, KG_TAKE },
};
static const Grab classic[] = {
    { KG_ALT, 0, KEY_TAB, KG_HOLD },
    { KG_ALT | KG_SHIFT, 0, KEY_TAB, KG_HOLD },
    { KG_CTRL | KG_SHIFT, 0, KEY_ESC, KG_TAKE },      /* (⌥F4 is every table's: keygrab_match) */
    { KG_META, 'a', 0, KG_TAKE },
    { KG_META, 'n', 0, KG_TAKE },
    { KG_META, 'd', 0, KG_TAKE },
    { KG_META, 'e', 0, KG_TAKE },
    { KG_META, 'i', 0, KG_TAKE },
    { KG_META, 'r', 0, KG_TAKE },
    { KG_META | KG_SHIFT, 's', 0, KG_TAKE },
    { KG_META, 0, KEY_LEFT, KG_TAKE }, { KG_META, 0, KEY_RIGHT, KG_TAKE },
    { KG_META, 0, KEY_UP, KG_TAKE }, { KG_META, 0, KEY_DOWN, KG_TAKE },
    { KG_META, 0, KEY_1, KG_TAKE }, { KG_META, 0, KEY_2, KG_TAKE }, { KG_META, 0, KEY_3, KG_TAKE },
    { KG_META, 0, KEY_4, KG_TAKE }, { KG_META, 0, KEY_5, KG_TAKE }, { KG_META, 0, KEY_6, KG_TAKE },
    { KG_META, 0, KEY_7, KG_TAKE }, { KG_META, 0, KEY_8, KG_TAKE }, { KG_META, 0, KEY_9, KG_TAKE },
    { KG_META | KG_CTRL, 'd', 0, KG_TAKE }, { KG_META | KG_CTRL, 0, KEY_F4, KG_TAKE },
    { KG_META | KG_CTRL, 0, KEY_LEFT, KG_TAKE }, { KG_META | KG_CTRL, 0, KEY_RIGHT, KG_TAKE },
};

static const Grab *table, *extra;
static size_t count, extra_count;
static int remaps;
/* Which modifier holds the app switcher, from Settings → Keyboard: a profile's "+tab-meta", "+tab-alt" or
 * "+tab-both". No suffix: what the table says. */
static int tab_set, tab_meta, tab_alt;
/* (#529) The person has two or more input sources (sdk/keyboard.js configured()): ⌃⌥Space and ❖⌥Space, the next one
 * (sdk/shortcuts.js nextKeyboard), are the desktop's over a focused app, as ⌥Space is. With one source they stay the
 * app's, since the shell does nothing with them then. The shell says which with a last "+kbd" on the name. */
static int kbd_next;

int keygrab_set(const char *name_in) {
    if (!name_in) return 0;
    char name[48];
    size_t whole = strlen(name_in);
    if (whole >= sizeof name) return 0;
    memcpy(name, name_in, whole + 1);
    int kbd = 0;
    if (whole >= 4 && !strcmp(name + whole - 4, "+kbd")) { kbd = 1; name[whole - 4] = 0; }
    char profile[32];
    const char *plus = strchr(name, '+');
    size_t len = plus ? (size_t)(plus - name) : strlen(name);
    if (len >= sizeof profile) return 0;
    memcpy(profile, name, len);
    profile[len] = 0;
    int set = 0, meta = 0, alt = 0;
    if (plus) {
        set = 1;
        if (!strcmp(plus, "+tab-meta")) meta = 1;
        else if (!strcmp(plus, "+tab-alt")) alt = 1;
        else if (!strcmp(plus, "+tab-both")) meta = alt = 1;
        else return 0;
    }
    int ws = !strcmp(profile, "workspaces") || !strcmp(profile, "workspaces-desktops");
    if (strcmp(profile, "flow") && strcmp(profile, "flow-desktops") && strcmp(profile, "classic") && !ws && profile[0]) return 0;
    tab_set = set; tab_meta = meta; tab_alt = alt;
    kbd_next = kbd;
    extra = NULL; extra_count = 0;
    if (!profile[0]) { table = NULL; count = 0; remaps = 0; tab_set = 0; return 1; }
    if (ws) {
        extra = workspaces_extra; extra_count = sizeof workspaces_extra / sizeof workspaces_extra[0];
        memmove(profile, profile + 10, strlen(profile + 10) + 1);           /* "workspaces" → "", "-desktops" */
        memmove(profile + 4, profile, strlen(profile) + 1);
        memcpy(profile, "flow", 4);
    }
    if (!strcmp(profile, "flow")) { table = flow; count = sizeof flow / sizeof flow[0]; remaps = 1; return 1; }
    if (!strcmp(profile, "flow-desktops")) { table = flow_desktops; count = sizeof flow_desktops / sizeof flow_desktops[0]; remaps = 1; return 1; }
    if (!strcmp(profile, "classic")) { table = classic; count = sizeof classic / sizeof classic[0]; remaps = 0; return 1; }
    return 0;
}

char keygrab_letter(int code, const char *base) {
    static const struct { unsigned short code; char letter; } us[] = {
        { KEY_Q, 'q' }, { KEY_W, 'w' }, { KEY_E, 'e' }, { KEY_R, 'r' }, { KEY_T, 't' }, { KEY_Y, 'y' }, { KEY_U, 'u' },
        { KEY_I, 'i' }, { KEY_O, 'o' }, { KEY_P, 'p' }, { KEY_A, 'a' }, { KEY_S, 's' }, { KEY_D, 'd' }, { KEY_F, 'f' },
        { KEY_G, 'g' }, { KEY_H, 'h' }, { KEY_J, 'j' }, { KEY_K, 'k' }, { KEY_L, 'l' }, { KEY_Z, 'z' }, { KEY_X, 'x' },
        { KEY_C, 'c' }, { KEY_V, 'v' }, { KEY_B, 'b' }, { KEY_N, 'n' }, { KEY_M, 'm' },
    };
    unsigned char b = base ? (unsigned char)base[0] : 0;
    if (b && !base[1] && b < 0x80) {
        if (b >= 'A' && b <= 'Z') return (char)(b - 'A' + 'a');
        return b >= 'a' && b <= 'z' ? (char)b : 0;      /* a Latin layout's digit or symbol */
    }
    for (size_t i = 0; i < sizeof us / sizeof us[0]; i++) if (us[i].code == code) return us[i].letter;
    return 0;
}

int keygrab_match(int code, char letter, unsigned mods) {
    if (tab_set && code == KEY_TAB) {
        unsigned m = mods & (unsigned)~KG_SHIFT;
        if (m == KG_META) return tab_meta ? KG_HOLD : extra ? KG_TAKE : KG_PASS;   /* Workspaces: the activities */
        if (m == KG_ALT) return tab_alt ? KG_HOLD : KG_PASS;
    }
    if (tab_set && tab_meta && table == classic && letter == 'w' && mods == KG_META) return KG_TAKE;   /* the Overview moves here */
    /* ⌥Space, the window menu (0.8.9.6.3, sdk/windowmenu.js): in every table and with none, so it opens in every theme,
     * as it does on other desktops; an app holding the shortcuts (a machine, kbinhibit.c) still gets it */
    if (mods == KG_ALT && !letter && code == KEY_SPACE) return KG_TAKE;
    /* ⌥F4, Close Window (QA 2026-12-14, K-1): the window menu shows it in every theme (sdk/windowmenu.js) but only the
     * `classic` table kept it, so in Flow, the Cube and Workspaces it went to the Linux, Android or isolated LordOS app in
     * front and closed nothing. Kept in every table and with none, as ⌥Space is (sdk/shortcuts.js BASE closes the window);
     * an app holding the shortcuts (a machine, a remote desktop: kbinhibit.c) still gets it. */
    if (mods == KG_ALT && !letter && code == KEY_F4) return KG_TAKE;
    /* ⌃⌥Space and ❖⌥Space, the next input source (#529), with two or more of them: in every table and with none. A Linux
     * app in front got ⌃⌥Space (foot rang its bell) and the source never changed. An app holding the shortcuts (a machine,
     * a remote desktop: kbinhibit.c, asked before this) still gets them. */
    if (kbd_next && !letter && code == KEY_SPACE && (mods == (KG_CTRL | KG_ALT) || mods == (KG_META | KG_ALT))) return KG_TAKE;
    /* 半角/全角 on a Japanese keyboard, the key that switches the input source there (#675): under the same rule */
    if (kbd_next && !letter && code == KEY_ZENKAKUHANKAKU && !mods) return KG_TAKE;
    for (size_t i = 0; i < count + extra_count; i++) {
        const Grab *g = i < count ? &table[i] : &extra[i - count];
        if (g->mods != mods) continue;
        if (g->letter ? g->letter == letter : !letter && g->code == code) return g->how;
    }
    return KG_PASS;
}

/* Over an Android app's window (wl.c: a client of the security context whose engine is "lordos.android", never an app id),
 * F4 alone opens the launcher in the themes whose launcher it is (Flow and the Cube: `flow`, `flow-desktops`; ws239 e2e: it
 * went to Android, while the Dock's icon worked). An Android app is driven by touch and its own keys; F4 there is no app's
 * shortcut. Every other Linux app keeps F4 (a file manager's terminal, an editor's), and so does Android with a modifier. */
static const Grab android_flow[] = {
    { 0, 0, KEY_F4, KG_TAKE },
};
int keygrab_match_android(int code, char letter, unsigned mods) {
    if (extra || (table != flow && table != flow_desktops)) return KG_PASS;     /* Workspaces, Classic, none: no F4 */
    for (size_t i = 0; i < sizeof android_flow / sizeof android_flow[0]; i++) {
        const Grab *g = &android_flow[i];
        if (g->mods == mods && !letter && g->code == code) return g->how;
    }
    return KG_PASS;
}

int keygrab_match_ours(int code, char letter, unsigned mods, int android, int lord_app) {
    return android || lord_app ? keygrab_match_android(code, letter, mods) : KG_PASS;
}

int keygrab_is_remap(char letter, unsigned mods) {
    return remaps && mods == KG_META && letter && strchr("cvxazftwnlrps", letter) != NULL;
}

/* Player, sound, screen and keyboard light, and Print Screen (Screenshots). A laptop sends these from its
 * top row with no modifier, so an app in front must not swallow them. The list is shared with input.c, which
 * passes on only these from a tablet's volume buttons (inputkind.h, issue #131). */
int keygrab_system_key(int code) { return input_system_key(code); }
