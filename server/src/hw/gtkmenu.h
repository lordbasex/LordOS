/* gtkmenu.h — (0.8.10, approved by the maintainer on 2026-12-06: AGENTS.md "GTK apps' menus in the menu bar"; while
 * settings.gtkAppMenus is on, the default in Flow) the
 * closed tables behind a Linux GTK app's menus in LordOS's menu bar (sdk/gtkmenusmodel.js draws them; docs/WAYLAND.md
 * "Menus of GTK apps"). Pure, header-only, tested by build/gtkmenu-test.
 *
 * GNOME apps have no menu bar to export (GTK 4 has no org.gtk.Menus menubar in a header-bar app, and GNOME Web's
 * window actions live in widget action groups that GApplication never exports). LordOS fills its own menu bar from a
 * curated map per app, and a row does one of two things, both named only from these tables:
 *
 *   - an application action: org.gtk.Actions.Activate(<name>, [], {}) on the app's own well-known bus name, at its
 *     GApplication object path (gtkmenu_object_path), only when the name's owner is the very process of the window's
 *     Wayland client (GetConnectionUnixProcessID, hw/gtkact.c) and its Describe says enabled with no parameter type,
 *     sent to that owner's unique name. The action must be in
 *     GTKMENU_ACTIONS for that app id: never a parameter, never an action of another app, never a name from JS (the
 *     table's own string is sent). Never for an Xwayland, sandboxed (Flatpak), isolated LordOS or protected window.
 *   - a keyboard shortcut: one of GTKMENU_KEYS, sent only to the window that has the keyboard and never to an Android
 *     window (wl.c wl_send_shortcut), the way Ctrl+V of the emoji panel (wl_send_paste) and Flow's ❖ → Ctrl already reach a Linux
 *     app. The letter is looked up in the active layout first (keyboard.c kb_code_for), so Ctrl+R stays "R" on AZERTY;
 *     zoom uses the keypad's + and − (KP_Add, KP_Subtract), which every layout has and NumLock doesn't change. When an
 *     AI agent's input set the row off (Hands), the keys go only where its own keys could (js_sys.c: no password field,
 *     no protected window, no system prompt). Nothing while the session is locked or away. */
#ifndef LORD_HW_GTKMENU_H
#define LORD_HW_GTKMENU_H

#include <string.h>
#include <linux/input-event-codes.h>

/* modifiers as wl_keyboard's core masks: bit 0 Shift, bit 2 Control, bit 3 Mod1 (Alt) */
#define GTKMENU_SHIFT (1u << 0)
#define GTKMENU_CTRL  (1u << 2)
#define GTKMENU_ALT   (1u << 3)

typedef struct { const char *name; unsigned mods; int code; char letter; } GtkMenuKey;

/* every shortcut a menu row may send; letter: the character to find in the active layout (0: the code as it is) */
static const GtkMenuKey GTKMENU_KEYS[] = {
    { "undo", GTKMENU_CTRL, KEY_Z, 'z' },             { "redo", GTKMENU_CTRL | GTKMENU_SHIFT, KEY_Z, 'z' },
    { "cut", GTKMENU_CTRL, KEY_X, 'x' },              { "copy", GTKMENU_CTRL, KEY_C, 'c' },
    { "paste", GTKMENU_CTRL, KEY_V, 'v' },            { "selectAll", GTKMENU_CTRL, KEY_A, 'a' },
    { "find", GTKMENU_CTRL, KEY_F, 'f' },             { "newTab", GTKMENU_CTRL, KEY_T, 't' },
    { "closeTab", GTKMENU_CTRL, KEY_W, 'w' },         { "openLocation", GTKMENU_CTRL, KEY_L, 'l' },
    { "print", GTKMENU_CTRL, KEY_P, 'p' },            { "savePage", GTKMENU_CTRL, KEY_S, 's' },
    { "reload", GTKMENU_CTRL, KEY_R, 'r' },           { "stop", 0, KEY_ESC, 0 },
    { "zoomIn", GTKMENU_CTRL, KEY_KPPLUS, 0 },        { "zoomOut", GTKMENU_CTRL, KEY_KPMINUS, 0 },
    { "actualSize", GTKMENU_CTRL, KEY_0, '0' },       { "readerMode", GTKMENU_CTRL | GTKMENU_ALT, KEY_R, 'r' },
    { "viewSource", GTKMENU_CTRL, KEY_U, 'u' },       { "fullScreen", 0, KEY_F11, 0 },
    { "back", GTKMENU_ALT, KEY_LEFT, 0 },             { "forward", GTKMENU_ALT, KEY_RIGHT, 0 },
    { "home", GTKMENU_ALT, KEY_HOME, 0 },             { "bookmarkPage", GTKMENU_CTRL, KEY_D, 'd' },
    { "showBookmarks", GTKMENU_CTRL | GTKMENU_SHIFT, KEY_O, 'o' },
    { "showDownloads", GTKMENU_CTRL | GTKMENU_SHIFT, KEY_Y, 'y' },
};
#define GTKMENU_NKEYS (sizeof GTKMENU_KEYS / sizeof GTKMENU_KEYS[0])

static inline const GtkMenuKey *gtkmenu_key(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < GTKMENU_NKEYS; i++) if (!strcmp(GTKMENU_KEYS[i].name, name)) return &GTKMENU_KEYS[i];
    return NULL;
}

/* app id → the application actions its menus may activate (GApplication's "app." prefix left out). Each one is checked
 * against the app's own description (org.gtk.Actions.DescribeAll; tests/data/gtkmenu/) and must take no parameter;
 * lord-server asks Describe again before every Activate (hw/gtkact.c). Never an action that only a notification's
 * button may run: GNOME Web's "show-downloads" withdraws a notification that isn't there (a NULL id, GLib's
 * assertion, and GNOME Web makes criticals fatal), so Downloads is its own Ctrl+Shift+Y (showDownloads) instead. */
typedef struct { const char *app; const char *action; } GtkMenuAction;
static const GtkMenuAction GTKMENU_ACTIONS[] = {
    { "org.gnome.Epiphany", "new-window" },       { "org.gnome.Epiphany", "new-incognito" },
    { "org.gnome.Epiphany", "reopen-closed-tab" }, { "org.gnome.Epiphany", "history" },
    { "org.gnome.Epiphany", "preferences" },      { "org.gnome.Epiphany", "clear-data-view" },
    { "org.gnome.Epiphany", "import-bookmarks" }, { "org.gnome.Epiphany", "export-bookmarks" },
};
#define GTKMENU_NACTIONS (sizeof GTKMENU_ACTIONS / sizeof GTKMENU_ACTIONS[0])

/* the table's own name of action for app, or NULL: what is sent is always the table's string, never the caller's */
static inline const char *gtkmenu_action(const char *app, const char *action) {
    if (!app || !action) return NULL;
    for (size_t i = 0; i < GTKMENU_NACTIONS; i++)
        if (!strcmp(GTKMENU_ACTIONS[i].app, app) && !strcmp(GTKMENU_ACTIONS[i].action, action)) return GTKMENU_ACTIONS[i].action;
    return NULL;
}
static inline int gtkmenu_action_ok(const char *app, const char *action) { return gtkmenu_action(app, action) != NULL; }

/* The object path GApplication exports for an app id: "/" + the id with '.' → '/' and '-' → '_'
 * (g_application_id_to_object_path). Only ids made of [A-Za-z0-9._-], at least two elements, none empty; 0 on success. */
static inline int gtkmenu_object_path(const char *app, char *out, size_t n) {
    size_t len = app ? strlen(app) : 0;
    if (!len || len > 200 || len + 2 > n || app[0] == '.' || app[len - 1] == '.' || !strchr(app, '.')) return -1;
    out[0] = '/';
    for (size_t i = 0; i < len; i++) {
        char ch = app[i];
        if (ch == '.') { if (app[i + 1] == '.') return -1; ch = '/'; }
        else if (ch == '-') ch = '_';
        else if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_')) return -1;
        out[i + 1] = ch;
    }
    out[len + 1] = 0;
    return 0;
}

#endif
