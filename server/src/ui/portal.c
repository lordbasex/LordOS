/* portal.c — our own org.freedesktop.portal.Settings, FileChooser, OpenURI, Inhibit, GlobalShortcuts and
 * ScreenCast (without xdg-desktop-portal), and org.freedesktop.ScreenSaver: GTK, GNOME (libadwaita) and Qt apps
 * read from here the dark/light mode, the accent color, the order of the title bar buttons, the GTK 3 theme and the
 * fonts and their antialiasing,
 * and follow LordOS's changes live (SettingChanged); they open links and files the way LordOS does, keep the
 * screen on while a video plays, get the shortcuts the person gave them (push-to-talk) and share a screen or a
 * window the person picks. Uses Passwords' own D-Bus client (vault/dbus.c). See
 * docs/WAYLAND.md, "GTK and GNOME apps", and docs/FLATPAK.md, "Portals".
 *
 * GTK 3 outside Flatpak doesn't read the portal: it reads GSettings. lord-server gives the apps
 * GSETTINGS_BACKEND=keyfile and writes those same keys to ~/.config/glib-2.0/settings/keyfile, which
 * GLib watches: GTK 3 also changes live (without dconf or running gsettings). */
#include "portal.h"
#include "portalcheck.h"
#include "gtktheme.h"
#include "gshort.h"
#include "webask.h"
#include "writebus.h"
#include "handsbus.h"
#include "../llm/alma.h"
#include "webalive.h"
#include "../hw/hw.h"
#include "../hw/jbuf.h"
#include "../fsops.h"
#include "../bgsave.h"
#include "../fplend.h"
#include "../sec/appid.h"
#include "../sec/castperm.h"
#include "../sec/pathcanon.h"
#include "../sec/restrict.h"
#include "../fw/rules.h"
#include "../vault/dbus.h"
#include "../wl/keygrab.h"
#include "../wl/wl.h"
#include "../cast/cast.h"
#include "../cast/castsm.h"
#include "../cast/castproto.h"

#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BUS_NAME "org.freedesktop.portal.Desktop"
#define OBJ_PATH "/org/freedesktop/portal/desktop"
#define IFACE    "org.freedesktop.portal.Settings"

static DConn conn;
static int up;
static int only_web;                        /* another program serves the portal: only org.lordos.WebApps1 here */
static int fm_up;                           /* org.freedesktop.FileManager1 is ours ("Show in folder", fm_call) */

/* valores actuales */
static int dark = 1;
static double acc[3] = { 0.04, 0.52, 1.0 };
static char acc_name[16] = "blue", buttons[64] = "close,minimize,maximize:", gtk_theme[64] = "Adwaita-dark";
static char font_ui[64] = "Sans 10", font_mono[64] = "Monospace 10";   /* fonts_pick() */

/* How LordOS draws its own text (ui/text.c: Inter at 12-13 px, stb_truetype's grayscale coverage, no subpixel
 * colors), told to GTK so its apps look the same. Inter 10 is 13.3 px at 96 dpi. Slight hinting is what fontconfig
 * does by default on Debian and inside the Flatpak runtimes; the rgba order matters only with "rgba" antialiasing. */
#define FONT_SIZE  "10"
#define FONT_AA    "grayscale"
#define FONT_HINT  "slight"
#define FONT_RGBA  "rgb"
#define ICON_THEME "Adwaita"          /* LordOS's own icons come from it (iconfind.c); GTK's default, "gnome", is gone */

/* LordOS's fonts where fontconfig, and so a Flatpak app's sandbox (/run/host/fonts), can see them: the lordos package
 * installs Inter and JetBrains Mono there as well as in /usr/lib/lordos/assets/fonts (tools/iso/mkdeb.sh). */
#define LORDOS_FONT_DIR "/usr/share/fonts/truetype/lordos"

enum { V_U, V_S, V_RGB, V_D };
typedef struct { const char *ns, *key; int type; } Key;
static const Key keys[] = {
    { "org.freedesktop.appearance", "color-scheme", V_U },
    { "org.freedesktop.appearance", "accent-color", V_RGB },
    { "org.freedesktop.appearance", "contrast", V_U },
    { "org.gnome.desktop.interface", "color-scheme", V_S },
    { "org.gnome.desktop.interface", "accent-color", V_S },
    { "org.gnome.desktop.interface", "gtk-theme", V_S },
    { "org.gnome.desktop.wm.preferences", "button-layout", V_S },
    /* GTK 4 on Wayland takes its input-method module from this setting before it looks for one itself, and when the
     * portal leaves it out GTK uses its own default, "simple": LordOS's input methods then never reach a GTK 4 field.
     * Served here instead of GTK_IM_MODULE in the environment, so only GTK on Wayland reads it: the variable also
     * reached GTK 3 running on X11 (Electron, Chromium), which loaded the Wayland module on an X11 display and
     * crashed (GitHub #150). An IBus or Fcitx user's own GTK_IM_MODULE still wins. A fixed value, never written to
     * the GSettings keyfile: GTK 3 on Wayland picks text-input-v3 by itself. */
    { "org.gnome.desktop.interface", "gtk-im-module", V_S },
    /* Text (docs/FLATPAK.md, "Fonts"). Without these keys GTK falls back to its built-in "Adwaita Sans 11", which no
     * LordOS system has: a Flatpak app drew DejaVu Sans 11, bigger and wider than the text around it. The display's
     * scale reaches GTK through the Wayland output, so text-scaling-factor stays 1 (more would scale text twice). */
    { "org.gnome.desktop.interface", "font-name", V_S },
    { "org.gnome.desktop.interface", "document-font-name", V_S },
    { "org.gnome.desktop.interface", "monospace-font-name", V_S },
    { "org.gnome.desktop.interface", "font-antialiasing", V_S },
    { "org.gnome.desktop.interface", "font-hinting", V_S },
    { "org.gnome.desktop.interface", "font-rgba-order", V_S },
    { "org.gnome.desktop.interface", "text-scaling-factor", V_D },
    { "org.gnome.desktop.interface", "icon-theme", V_S },
    /* where older GTK 3 and GTK 4 releases (older Flatpak runtimes) read the same three */
    { "org.gnome.settings-daemon.plugins.xsettings", "antialiasing", V_S },
    { "org.gnome.settings-daemon.plugins.xsettings", "hinting", V_S },
    { "org.gnome.settings-daemon.plugins.xsettings", "rgba-order", V_S },
};
#define NKEYS (sizeof keys / sizeof keys[0])
enum { K_FONT = 8, K_DOCFONT = 9, K_MONOFONT = 10 };     /* their indexes, for SettingChanged */
_Static_assert(NKEYS == 19, "str_of() names keys[] by index");
static int fonts_pick(void);

static const char *str_of(int i) {
    switch (i) {
    case 3: return dark ? "prefer-dark" : "default";
    case 4: return acc_name;
    case 5: return gtk_theme;
    case 6: return buttons;
    case 7: return "wayland";
    case K_FONT: case K_DOCFONT: return font_ui;
    case K_MONOFONT: return font_mono;
    case 11: case 16: return FONT_AA;
    case 12: case 17: return FONT_HINT;
    case 13: case 18: return FONT_RGBA;
    case 15: return ICON_THEME;
    }
    return "";
}

static const char *sig_of(int type) { return type == V_U ? "u" : type == V_S ? "s" : type == V_D ? "d" : "(ddd)"; }

static void put_double(DBuf *w, double d) {
    uint64_t u;
    memcpy(&u, &d, 8);
    dw_u64(w, u);
}

/* the value (already inside a variant) */
static void put_value(DBuf *w, int i) {
    switch (keys[i].type) {
    case V_U: dw_u32(w, i == 0 ? (dark ? 1 : 2) : 0); break;
    case V_S: dw_str(w, str_of(i)); break;
    case V_D: put_double(w, 1.0); break;   /* text-scaling-factor, the only double */
    default: dw_struct(w); put_double(w, acc[0]); put_double(w, acc[1]); put_double(w, acc[2]); break;
    }
}

static void put_variant(DBuf *w, int i) {
    dw_variant(w, sig_of(keys[i].type));
    put_value(w, i);
}

static int find_key(const char *ns, const char *key) {
    for (size_t i = 0; i < NKEYS; i++) if (!strcmp(keys[i].ns, ns) && !strcmp(keys[i].key, key)) return (int)i;
    return -1;
}

/* ReadAll(as namespaces) → a{sa{sv}}: each pattern may end in * (empty = all) */
static void read_all(const DMsg *m) {
    DRd r;
    dr_init(&r, m);
    const char *pat[16];
    int np = 0;
    size_t end = dr_arr(&r, 4);
    while (dr_more(&r, end) && np < 16) pat[np++] = dr_str(&r, NULL);
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "namespaces"); return; }
    DBuf b;
    dw_init(&b);
    size_t outer = dw_arr_begin(&b, 8);
    const char *seen[8];
    int ns = 0;
    for (size_t i = 0; i < NKEYS; i++) {
        int dup = 0;
        for (int k = 0; k < ns; k++) if (!strcmp(seen[k], keys[i].ns)) dup = 1;
        if (dup) continue;
        int want = np == 0;
        for (int k = 0; k < np && !want; k++) want = !pat[k][0] || fnmatch(pat[k], keys[i].ns, 0) == 0;
        if (!want) continue;
        seen[ns++] = keys[i].ns;
        dw_struct(&b);
        dw_str(&b, keys[i].ns);
        size_t inner = dw_arr_begin(&b, 8);
        for (size_t j = i; j < NKEYS; j++) {
            if (strcmp(keys[j].ns, keys[i].ns)) continue;
            dw_struct(&b);
            dw_str(&b, keys[j].key);
            put_variant(&b, (int)j);
        }
        dw_arr_end(&b, inner);
    }
    dw_arr_end(&b, outer);
    dbus_reply(&conn, m, "a{sa{sv}}", &b);
    dw_free(&b);
}

/* Read (the old one: v with another v inside) and ReadOne (v) */
static void read_one(const DMsg *m, int nested) {
    DRd r;
    dr_init(&r, m);
    const char *ns = dr_str(&r, NULL), *key = dr_str(&r, NULL);
    int i = r.err ? -1 : find_key(ns, key);
    if (i < 0) { dbus_error(&conn, m, "org.freedesktop.portal.Error.NotFound", "no such key"); return; }
    DBuf b;
    dw_init(&b);
    if (nested) dw_variant(&b, "v");
    put_variant(&b, i);
    dbus_reply(&conn, m, "v", &b);
    dw_free(&b);
}

static const char introspect_xml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"org.freedesktop.portal.Settings\">\n"
    "  <method name=\"ReadAll\"><arg type=\"as\" name=\"namespaces\" direction=\"in\"/><arg type=\"a{sa{sv}}\" name=\"value\" direction=\"out\"/></method>\n"
    "  <method name=\"Read\"><arg type=\"s\" name=\"namespace\" direction=\"in\"/><arg type=\"s\" name=\"key\" direction=\"in\"/><arg type=\"v\" name=\"value\" direction=\"out\"/></method>\n"
    "  <method name=\"ReadOne\"><arg type=\"s\" name=\"namespace\" direction=\"in\"/><arg type=\"s\" name=\"key\" direction=\"in\"/><arg type=\"v\" name=\"value\" direction=\"out\"/></method>\n"
    "  <signal name=\"SettingChanged\"><arg type=\"s\" name=\"namespace\"/><arg type=\"s\" name=\"key\"/><arg type=\"v\" name=\"value\"/></signal>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.FileChooser\">\n"
    "  <method name=\"OpenFile\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"SaveFile\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.OpenURI\">\n"
    "  <method name=\"OpenURI\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"OpenFile\"><arg type=\"s\" direction=\"in\"/><arg type=\"h\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"OpenDirectory\"><arg type=\"s\" direction=\"in\"/><arg type=\"h\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.Inhibit\">\n"
    "  <method name=\"Inhibit\"><arg type=\"s\" direction=\"in\"/><arg type=\"u\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.GlobalShortcuts\">\n"
    "  <method name=\"CreateSession\"><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"BindShortcuts\"><arg type=\"o\" direction=\"in\"/><arg type=\"a(sa{sv})\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"ListShortcuts\"><arg type=\"o\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <signal name=\"Activated\"><arg type=\"o\"/><arg type=\"s\"/><arg type=\"t\"/><arg type=\"a{sv}\"/></signal>\n"
    "  <signal name=\"Deactivated\"><arg type=\"o\"/><arg type=\"s\"/><arg type=\"t\"/><arg type=\"a{sv}\"/></signal>\n"
    "  <signal name=\"ShortcutsChanged\"><arg type=\"o\"/><arg type=\"a(sa{sv})\"/></signal>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.ScreenCast\">\n"
    "  <method name=\"CreateSession\"><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"SelectSources\"><arg type=\"o\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"Start\"><arg type=\"o\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"OpenPipeWireRemote\"><arg type=\"o\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"h\" direction=\"out\"/></method>\n"
    "  <property name=\"AvailableSourceTypes\" type=\"u\" access=\"read\"/>\n"
    "  <property name=\"AvailableCursorModes\" type=\"u\" access=\"read\"/>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.Screenshot\">\n"
    "  <method name=\"Screenshot\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <method name=\"PickColor\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/><arg type=\"o\" direction=\"out\"/></method>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.portal.Notification\">\n"
    "  <method name=\"AddNotification\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"in\"/></method>\n"
    "  <method name=\"RemoveNotification\"><arg type=\"s\" direction=\"in\"/></method>\n"
    "  <signal name=\"ActionInvoked\"><arg type=\"s\"/><arg type=\"s\"/><arg type=\"s\"/><arg type=\"av\"/></signal>\n"
    "  <property name=\"version\" type=\"u\" access=\"read\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Properties\">\n"
    "  <method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"out\"/></method>\n"
    "  <method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Introspectable\"><method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method></interface>\n"
    " <interface name=\"org.freedesktop.DBus.Peer\"><method name=\"Ping\"/></interface>\n"
    "</node>\n";

/* ---- org.freedesktop.portal.FileChooser ----
 * For apps that have no file dialog of their own and ask the desktop for one. The shell draws it
 * (hw event "portal-file", sdk/filepicker.jsx) and answers with lord.portal.chosen. The answer goes
 * only to the app that asked, on the Request object it was given. It says version 3 (OpenFile's "directory", which
 * the dialog's folder mode serves): Chromium and Google Chrome want 3 before they leave their own GTK dialog
 * (select_file_dialog_linux_portal.cc kXdgPortalRequiredVersion), so their Open and Save as dialogs are this one,
 * over the window that asked (its xdg-foreign handle) or on the display in front. Until 0.8.9.5 it said 2 so the
 * browsers kept theirs; the maintainer asked for the system dialog in Chrome (2026-11-24). Nothing new is reachable:
 * any app could already call it, and the answer still goes only to the caller. */
#define FC_IFACE  "org.freedesktop.portal.FileChooser"
#define REQ_IFACE "org.freedesktop.portal.Request"
#define MAX_PICKS 8
#define MAX_PATTERNS 64

/* kind: FPLEND_FILE, FPLEND_DIR or FPLEND_SAVE; pid: the caller (the bus's answer to serial), 0 until it comes */
typedef struct { int id, kind; uint32_t serial; unsigned pid; char sender[256], handle[400]; char *json; } Pick;
static Pick picks[MAX_PICKS];
static int npicks, pick_seq;

/* The Request object a call gets: OBJ_PATH/request/SENDER/TOKEN, the form the spec gives, so an app
 * can listen for its Response before it calls (a session's is OBJ_PATH/session/SENDER/TOKEN). A token
 * with other characters is cut to the allowed ones; with none left it is ours. */
static void object_path(const char *kind, const char *sender, const char *token, int id, char *out, size_t n) {
    char who[256] = "", tok[65] = "";
    size_t w = 0;
    for (const char *s = sender + (sender[0] == ':'); *s && w + 1 < sizeof who; s++) who[w++] = *s == '.' ? '_' : *s;
    size_t t = 0;
    for (const char *s = token; *s && t + 1 < sizeof tok; s++)
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_') tok[t++] = *s;
    if (!t) snprintf(tok, sizeof tok, "lordos%d", id);
    snprintf(out, n, "%s/%s/%s/%s", OBJ_PATH, kind, who, tok);
}

static void request_path(const char *sender, const char *token, int id, char *out, size_t n) {
    object_path("request", sender, token, id, out, n);
}

/* Response(u code, a{sv} results) with no results: 0 done, 1 cancelled, 2 refused */
static void respond(const char *sender, const char *handle, uint32_t code) {
    if (!up) return;
    DBuf b;
    dw_init(&b);
    dw_u32(&b, code);
    size_t a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_SIGNAL, .path = handle, .iface = REQ_IFACE, .member = "Response", .dest = sender, .sig = "ua{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
}

static void pick_show(void) { hw_emit("portal-file", npicks ? picks[0].json : "null"); }

static void pick_drop(int i) {
    free(picks[i].json);
    memmove(&picks[i], &picks[i + 1], sizeof picks[0] * (size_t)(npicks - i - 1));
    npicks--;
    if (i == 0) pick_show();
}

static void file_chooser(const DMsg *m, const char *mode) {
    if (!m->sig || strcmp(m->sig, "ssa{sv}") || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    if (npicks >= MAX_PICKS) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "too many requests"); return; }
    DRd r;
    dr_init(&r, m);
    /* the parent window: the dialog is the system's, over everything, and goes over that window when it
     * is a Wayland one the app exported (xdg-foreign-v2, "wayland:<handle>") */
    const char *parent = dr_str(&r, NULL);
    int over = parent && !strncmp(parent, "wayland:", 8) ? wl_foreign_surface(parent + 8) : 0;
    const char *title = dr_str(&r, NULL), *name = "", *token = "", *accept = "";
    char folder[1024] = "";
    int multiple = 0, directory = 0, every = 0, npat = 0;
    const char *pat[MAX_PATTERNS];
    size_t end = dr_arr(&r, 8);
    while (!r.err && dr_more(&r, end)) {
        dr_struct(&r);
        const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
        if (r.err) break;
        if (!strcmp(k, "handle_token") && !strcmp(sig, "s")) token = dr_str(&r, NULL);
        else if (!strcmp(k, "current_name") && !strcmp(sig, "s")) name = dr_str(&r, NULL);
        else if (!strcmp(k, "accept_label") && !strcmp(sig, "s")) accept = dr_str(&r, NULL);
        else if (!strcmp(k, "multiple") && !strcmp(sig, "b")) multiple = dr_bool(&r);
        else if (!strcmp(k, "directory") && !strcmp(sig, "b")) directory = dr_bool(&r);
        else if (!strcmp(k, "current_folder") && !strcmp(sig, "ay")) {
            uint32_t n = 0;
            const uint8_t *p = dr_bytes(&r, &n);
            if (p && n < sizeof folder) { memcpy(folder, p, n); folder[n] = 0; }
        } else if (!strcmp(k, "filters") && !strcmp(sig, "a(sa(us))")) {
            size_t fe = dr_arr(&r, 8);
            while (!r.err && dr_more(&r, fe)) {
                dr_struct(&r);
                dr_str(&r, NULL);
                size_t pe = dr_arr(&r, 8);
                while (!r.err && dr_more(&r, pe)) {
                    dr_struct(&r);
                    uint32_t kind = dr_u32(&r);
                    const char *g = dr_str(&r, NULL);
                    if (kind != 0) every = 1;       /* a type name: the dialog doesn't know types, it shows all */
                    else if (npat < MAX_PATTERNS) pat[npat++] = g;
                }
            }
        } else dr_skip(&r, sig);
    }
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "options"); return; }
    Pick *p = &picks[npicks];
    memset(p, 0, sizeof *p);
    p->id = ++pick_seq;
    snprintf(p->sender, sizeof p->sender, "%s", m->sender);
    request_path(m->sender, token, p->id, p->handle, sizeof p->handle);
    HBuf j = { 0 };
    hb_printf(&j, "{\"id\":%d,\"mode\":\"%s\",\"multiple\":%s,\"parent\":%d,\"title\":", p->id,
              directory ? "folder" : mode, multiple ? "true" : "false", over);
    hb_str(&j, title ? title : "");
    hb_printf(&j, ",\"name\":");   hb_str(&j, name);
    hb_printf(&j, ",\"accept\":"); hb_str(&j, accept);
    hb_printf(&j, ",\"folder\":"); hb_str(&j, folder);
    hb_printf(&j, ",\"patterns\":[");
    if (!every) for (int i = 0; i < npat; i++) { if (i) hb_printf(&j, ","); hb_str(&j, pat[i]); }
    hb_printf(&j, "]}");
    p->json = hb_take(&j);
    if (!p->json) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "memory"); return; }
    p->kind = directory ? FPLEND_DIR : !strcmp(mode, "save") ? FPLEND_SAVE : FPLEND_FILE;
    npicks++;
    DBuf b;
    dw_init(&b);
    dw_str(&b, p->handle);
    dbus_reply(&conn, m, "o", &b);
    dw_free(&b);
    /* who asked (the bus answers from the socket's credentials): a Flatpak app gets the chosen file lent into its view
     * (fplend.h) instead of a path it can't reach */
    dw_init(&b);
    dw_str(&b, m->sender);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionUnixProcessID", .dest = "org.freedesktop.DBus", .sig = "s" };
    p->serial = dbus_send(&conn, &h, &b);
    dw_free(&b);
    if (npicks == 1) pick_show();
}

static void uri_of(DBuf *b, const char *path) {
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(path), o = 7;
    char *u = malloc(n * 3 + 8);
    if (!u) return;
    memcpy(u, "file://", 7);
    for (const unsigned char *s = (const unsigned char *)path; *s; s++) {
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || strchr("/-._~", *s)) u[o++] = (char)*s;
        else { u[o++] = '%'; u[o++] = hex[*s >> 4]; u[o++] = hex[*s & 15]; }
    }
    u[o] = 0;
    dw_str(b, u);
    free(u);
}

void portal_file_chosen(int id, const char *const *paths, int n) {
    int i = 0;
    while (i < npicks && picks[i].id != id) i++;
    if (i == npicks) return;
    /* only paths written the canonical way (no "/./", "//", ".." or '/' at the end): the lending policy compares strings
     * (Claude Security F1/F2, 2026-11-22); any other is dropped, and with none left the dialog counts as cancelled */
    const char *ok[256];
    int m = 0;
    for (int k = 0; k < n && m < (int)(sizeof ok / sizeof ok[0]); k++)
        if (path_canonical(paths[k])) ok[m++] = paths[k];
        else fprintf(stderr, "portal: a chosen path not written the plain way is dropped\n");
    paths = ok;
    n = m;
    if (up) {
        DBuf b;
        dw_init(&b);
        dw_u32(&b, n > 0 ? 0 : 1);          /* 0 success, 1 cancelled */
        size_t a = dw_arr_begin(&b, 8);
        if (n > 0) {
            dw_struct(&b);
            dw_str(&b, "uris");
            dw_variant(&b, "as");
            size_t u = dw_arr_begin(&b, 4);
            for (int k = 0; k < n; k++) {
                /* a Flatpak app LordOS started gets exactly that file (or folder, or the save's name) lent into its
                 * running view, never the rest of the home; anyone else, and a lend that failed, the real path */
                char lent[PATH_MAX + 128];
                int r = picks[i].pid ? fplend_lend(picks[i].pid, paths[k], picks[i].kind, lent, sizeof lent) : 1;
                uri_of(&b, r == 0 ? lent : paths[k]);
            }
            dw_arr_end(&b, u);
        }
        dw_arr_end(&b, a);
        DHdr h = { .type = DBUS_SIGNAL, .path = picks[i].handle, .iface = REQ_IFACE, .member = "Response",
                   .dest = picks[i].sender, .sig = "ua{sv}" };
        dbus_send(&conn, &h, &b);
        dw_free(&b);
        dbus_flush(&conn);
    }
    pick_drop(i);
}

/* ---- org.freedesktop.portal.OpenURI ----
 * An app asks the desktop to open a web address or a file, or to show a file in Files. The shell opens
 * it the way LordOS opens everything else (hw event "portal-open", sdk/portalopenmodel.js: the default
 * browser, our own apps, the default app for the type) and answers with lord.portal.opened. When the
 * app that asks is not the one with the keyboard, the person is asked first, as other desktops do: an
 * app in the background can't open things on its own. OpenFile and OpenDirectory get the file as an
 * fd: only its name is used (nothing is read or written through it, and it is closed with the
 * message), and that name must still lead to the same file. The file is opened by its name later, after
 * the person answers, so the shell asks lord.portal.still(id) right before: the same device, inode and
 * type, the same real path, still allowed; a file swapped in the meantime is refused. A web address is
 * handed on only when every URL parser reads its host the same way (portalcheck.c, portal_web_host), so
 * the question names the host the browser goes to. */
#define OU_IFACE  "org.freedesktop.portal.OpenURI"
#define MAX_OPENS 8
#define URI_MAX   4096

enum { O_URI = PORTAL_URI, O_FILE = PORTAL_FILE, O_FOLDER = PORTAL_FOLDER, O_REVEAL = PORTAL_REVEAL };
static const char *const open_kinds[] = { "uri", "file", "folder", "reveal" };
/* seen: the local file as it was when the app asked, checked again before the shell opens it (portal_open_still) */
/* fm: asked through org.freedesktop.FileManager1, which has no Request object: nothing is answered when it is done.
 * Every caller is asked of the bus with GetConnectionCredentials (ProcessID and ProcessFD) */
typedef struct { int id, kind, shown, fm; uint32_t serial; char sender[256], handle[400]; char *target; PortalSeen seen; } Open;
static Open opens[MAX_OPENS];
static int nopens, open_seq;

static void open_drop(int i, int tell) {
    if (tell && opens[i].shown) {
        char j[32];
        snprintf(j, sizeof j, "{\"id\":%d}", opens[i].id);
        hw_emit("portal-open-gone", j);
    }
    free(opens[i].target);
    memmove(&opens[i], &opens[i + 1], sizeof opens[0] * (size_t)(nopens - i - 1));
    nopens--;
}

static int hexval(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* file:///path or file://localhost/path, %XX decoded (a NUL is refused); kind O_FILE (a file or a folder to open)
 * or O_REVEAL (anything lord.fs may show, to select in Files) */
static int file_uri_kind(const char *uri, int kind, char *real, PortalSeen *seen) {
    const char *p = uri + 7;
    if (!strncasecmp(p, "localhost/", 10)) p += 9;
    if (*p != '/') return -1;
    char name[PATH_MAX];
    size_t o = 0;
    for (; *p && *p != '?' && *p != '#'; p++) {
        if (o + 1 >= sizeof name) return -1;
        if (*p != '%') { name[o++] = *p; continue; }
        int hi = hexval(p[1]), lo = hi < 0 ? -1 : hexval(p[2]);
        if (lo < 0 || (hi | lo) == 0) return -1;
        name[o++] = (char)(hi * 16 + lo);
        p += 2;
    }
    name[o] = 0;
    return portal_file_kind(name, kind, real, seen);
}

/* a{sv} options: only handle_token is read (writable, ask and activation_token are not needed here) */
static const char *opt_token(DRd *r) {
    const char *token = "";
    size_t end = dr_arr(r, 8);
    while (!r->err && dr_more(r, end)) {
        dr_struct(r);
        const char *k = dr_str(r, NULL), *sig = dr_variant(r);
        if (r->err) break;
        if (!strcmp(k, "handle_token") && !strcmp(sig, "s")) token = dr_str(r, NULL);
        else dr_skip(r, sig);
    }
    return r->err ? "" : token;
}

/* The bus said which process asked (GetConnectionUnixProcessID): it is in front when it is the process
 * with the keyboard or in the same app scope. Only now does the shell hear of it. */
/* The process's name, only to show the person (the kernel's, which the process can set) */
static void comm_of(unsigned pid, char *comm, size_t n) {
    comm[0] = 0;
    if (!pid) return;
    char path[48];
    snprintf(path, sizeof path, "/proc/%u/comm", pid);
    FILE *f = fopen(path, "re");
    if (f) { if (!fgets(comm, (int)n, f)) comm[0] = 0; fclose(f); }
    comm[strcspn(comm, "\n")] = 0;
}

static int fm_sandboxed(unsigned pid, const char *who);

int portal_pidfd_is(int pidfd, unsigned pid) {
    if (pidfd < 0 || !pid) return 0;
    char p[64], line[128];
    snprintf(p, sizeof p, "/proc/self/fdinfo/%d", pidfd);
    FILE *f = fopen(p, "re");
    long got = 0;
    int seen = 0;
    while (f && fgets(line, sizeof line, f)) if (!strncmp(line, "Pid:", 4)) { got = strtol(line + 4, NULL, 10); seen = 1; }
    if (f) fclose(f);
    return seen && got > 0 && (unsigned long)got == pid;
}

/* GetConnectionCredentials' a{sv}: ProcessID (u) and ProcessFD (h, the message's own fd, not dup'd); anything else
 * skipped. An error or a malformed answer gives neither. */
static void open_creds(const DMsg *m, uint32_t *pid, int *pidfd) {
    *pid = 0;
    *pidfd = -1;
    if (m->type != DBUS_RETURN || !m->sig || strcmp(m->sig, "a{sv}")) return;
    DRd r;
    dr_init(&r, m);
    size_t end = dr_arr(&r, 8);
    while (!r.err && dr_more(&r, end)) {
        dr_struct(&r);
        const char *key = dr_str(&r, NULL), *vs = dr_variant(&r);
        if (r.err || !key || !vs) break;
        if (!strcmp(key, "ProcessID") && !strcmp(vs, "u")) *pid = dr_u32(&r);
        else if (!strcmp(key, "ProcessFD") && !strcmp(vs, "h")) {
            uint32_t i = dr_u32(&r);
            if (!r.err && i < (uint32_t)m->n_fds && m->fds[i] >= 0) *pidfd = m->fds[i];
        } else dr_skip(&r, vs);
    }
    if (r.err) { *pid = 0; *pidfd = -1; }
}

/* A process's parent and owner from /proc/<pid>/status: 0 ok */
static int proc_parent(unsigned pid, unsigned *ppid, unsigned *uid) {
    char path[48], line[256];
    snprintf(path, sizeof path, "/proc/%u/status", pid);
    FILE *f = fopen(path, "re");
    if (!f) return -1;
    int got = 0;
    while (got != 3 && fgets(line, sizeof line, f)) {
        if (!strncmp(line, "PPid:", 5)) { *ppid = (unsigned)strtoul(line + 5, NULL, 10); got |= 1; }
        else if (!strncmp(line, "Uid:", 4)) { *uid = (unsigned)strtoul(line + 4, NULL, 10); got |= 2; }
    }
    fclose(f);
    return got == 3 ? 0 : -1;
}

/* Whether anc is pid's parent, grandparent… (at most max steps), every step a process of this user. */
static int proc_descends(unsigned pid, unsigned anc, int max) {
    for (int depth = 0; depth < max && pid > 1; depth++) {
        unsigned pp = 0, uid = 0;
        if (proc_parent(pid, &pp, &uid) || uid != (unsigned)getuid()) return 0;
        if (pp == anc) return 1;
        if (pp <= 1 || pp == pid || pp == (unsigned)getpid()) return 0;
        pid = pp;
    }
    return 0;
}

/* The one program the descent rule trusts (tests point it at their own build). */
const char *portal_lord_open_path = "/usr/lib/lordos/bin/lord-open";

/* pid runs lord-open: the kernel's /proc/<pid>/exe is the same file (device and inode) as the installed one, read
 * while the bus's pidfd of the caller (ProcessFD) still names that pid before and after (portal_pidfd_is), so a pid
 * reused meanwhile is caught; no pidfd, no match. A copy elsewhere, another program or a comm set to "lord-open"
 * never matches. */
static int runs_lord_open(unsigned pid, int pidfd) {
    if (!portal_pidfd_is(pidfd, pid)) return 0;
    char exe[48];
    struct stat a, b;
    snprintf(exe, sizeof exe, "/proc/%u/exe", pid);
    int same = !stat(exe, &a) && !stat(portal_lord_open_path, &b) && S_ISREG(a.st_mode) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
    return same && portal_pidfd_is(pidfd, pid);
}

/* lord-open started by the app with the keyboard (ws231 QA): Chromium opens a download with xdg-open, which runs
 * lord-open, and Chromium's browser process has moved out of its launcher scope into the user's own service manager
 * (sec/appid.h), so neither the pid nor the scope matches. A process is created as its parent's child and no other app
 * can put one under the app in front. Only for lord-open itself (runs_lord_open), with no app scope of its own (an app
 * with a scope is judged by it: a different app is never the front one by descent), outside any sandbox
 * (/.flatpak-info), at most 4 steps up (lord-open ← xdg-open's shell ← the app), and never when the focused pid is
 * lord-server or one of its ancestors: every app is lord-server's child. who: the caller's app (appid_of_pid), "" none; pidfd: the bus's of pid (ProcessFD). */
int portal_started_by_front(unsigned pid, int pidfd, int fp, const char *who) {
    if (!pid || fp <= 1 || (unsigned)fp == pid || fp == (int)getpid() || (who && who[0])) return 0;
    char f[64];
    snprintf(f, sizeof f, "/proc/%u/root/.flatpak-info", pid);
    if (access(f, F_OK) == 0) return 0;
    for (unsigned me = (unsigned)getpid(), depth = 0; me > 1 && depth < 64; depth++) {
        unsigned pp = 0, uid = 0;
        if (proc_parent(me, &pp, &uid)) break;
        if (pp == (unsigned)fp) return 0;
        if (pp == me) break;
        me = pp;
    }
    return runs_lord_open(pid, pidfd) && proc_descends(pid, (unsigned)fp, 4) && portal_pidfd_is(pidfd, pid);
}

/* pidfd: the caller's, from the bus (GetConnectionCredentials' ProcessFD), -1 when it gave none. Every check made through
 * the pid (its scope, its root, lord-open's file and parents) is held to it: the process must still be the one the bus
 * named afterwards (portal_pidfd_is), so a caller that exited and whose pid was taken meanwhile is never trusted. A
 * FileManager1 caller without that is refused (as an unknown caller); an OpenURI one is not in front (the person is
 * asked). */
static void open_show(Open *o, unsigned pid, int pidfd) {
    if (o->fm && !portal_pidfd_is(pidfd, pid)) pid = 0;
    int fp = wl_focus_pid();
    char who[128] = "", front_app[128] = "", comm[32] = "";
    int front = pid && fp > 0 && (int)pid == fp;
    if (pid && appid_of_pid(pid, who, sizeof who) != 0) who[0] = 0;
    if (!front && who[0] && fp > 0 && appid_of_pid((unsigned)fp, front_app, sizeof front_app) == 0) front = !strcmp(who, front_app);
    if (!front) front = portal_started_by_front(pid, pidfd, fp, who);
    if (o->fm && fm_sandboxed(pid, who)) {        /* nothing reaches the shell; the call was answered already */
        fprintf(stderr, "portal: FileManager1 from a sandboxed or unknown caller (%s): not shown\n", who[0] ? who : "?");
        open_drop((int)(o - opens), 0);
        return;
    }
    comm_of(pid, comm, sizeof comm);
    if (!portal_pidfd_is(pidfd, pid)) {            /* gone while being checked, or no pidfd: its pid may be another's */
        if (o->fm) {
            fprintf(stderr, "portal: FileManager1 caller left while being checked: not shown\n");
            open_drop((int)(o - opens), 0);
            return;
        }
        front = 0;
        who[0] = 0;
        comm[0] = 0;
    }
    HBuf j = { 0 };
    hb_printf(&j, "{\"id\":%d,\"kind\":\"%s\",\"front\":%s,\"target\":", o->id, open_kinds[o->kind], front ? "true" : "false");
    hb_str(&j, o->target);
    hb_printf(&j, ",\"who\":");  hb_str(&j, who);
    hb_printf(&j, ",\"comm\":"); hb_str(&j, comm);
    hb_printf(&j, "}");
    char *json = hb_take(&j);
    o->shown = 1;
    if (json) hw_emit("portal-open", json);
    else { if (!o->fm) respond(o->sender, o->handle, 2); open_drop((int)(o - opens), 0); }
    free(json);
}

static void open_add(const DMsg *m, int kind, const char *target, const PortalSeen *seen, const char *token);

static void open_call(const DMsg *m, int by_fd, int reveal) {
    if (!m->sig || strcmp(m->sig, by_fd ? "sha{sv}" : "ssa{sv}") || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    if (nopens >= MAX_OPENS) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "too many requests"); return; }
    DRd r;
    dr_init(&r, m);
    dr_str(&r, NULL);                       /* the parent window: the question is the system's, over everything */
    char real[PATH_MAX] = "", host[256];
    const char *target = real;
    int kind = O_URI;
    PortalSeen seen = { 0 };
    if (by_fd) {
        uint32_t i = dr_u32(&r);
        if (r.err || i >= (uint32_t)m->n_fds) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "fd"); return; }
        kind = portal_fd_kind(m->fds[i], reveal ? O_REVEAL : O_FILE, real, &seen);
    } else {
        uint32_t n = 0;
        const char *uri = dr_str(&r, &n);
        int ok = !r.err && n > 0 && n <= URI_MAX;
        for (uint32_t i = 0; ok && i < n; i++) ok = (unsigned char)uri[i] > 0x20 && uri[i] != 0x7f;
        if (!ok) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "uri"); return; }
        if (!strncasecmp(uri, "file://", 7)) kind = file_uri_kind(uri, O_FILE, real, &seen);
        else if (portal_web_host(uri, host, sizeof host)) { dbus_error(&conn, m, "org.freedesktop.portal.Error.NotAllowed", "not a web address apps may open"); return; }
        else target = uri;
    }
    const char *token = opt_token(&r);
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "options"); return; }
    if (kind < 0) { dbus_error(&conn, m, "org.freedesktop.portal.Error.NotAllowed", "not a file apps may open"); return; }
    open_add(m, kind, target, &seen, token);
}

/* A checked request becomes one the shell hears of once the bus says who asked. token NULL: asked through
 * FileManager1, answered now with nothing (no Request object, no Response later). */
static void open_add(const DMsg *m, int kind, const char *target, const PortalSeen *seen, const char *token) {
    Open *o = &opens[nopens];
    memset(o, 0, sizeof *o);
    o->id = ++open_seq;
    o->kind = kind;
    o->seen = *seen;
    o->fm = !token;
    snprintf(o->sender, sizeof o->sender, "%s", m->sender);
    if (token) request_path(m->sender, token, o->id, o->handle, sizeof o->handle);
    if (!(o->target = strdup(target))) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "memory"); return; }
    nopens++;
    DBuf b;
    dw_init(&b);
    if (token) dw_str(&b, o->handle);
    dbus_reply(&conn, m, token ? "o" : NULL, token ? &b : NULL);
    dw_free(&b);
    /* who asked: the bus answers from the socket's credentials (its pid and a pidfd of it), never the app */
    dw_init(&b);
    dw_str(&b, m->sender);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionCredentials", .dest = "org.freedesktop.DBus", .sig = "s" };
    o->serial = dbus_send(&conn, &h, &b);
    dw_free(&b);
    if (!o->serial) open_show(o, 0, -1);    /* unknown: treated as an app in the background (FileManager1: refused) */
}

int portal_open_still(int id) {
    for (int i = 0; i < nopens; i++)
        if (opens[i].id == id && opens[i].shown)
            return opens[i].kind == O_URI || portal_file_still(opens[i].target, opens[i].kind, &opens[i].seen);
    return 0;
}

void portal_open_done(int id, int code) {
    for (int i = 0; i < nopens; i++)
        if (opens[i].id == id && opens[i].shown) {
            if (!opens[i].fm) respond(opens[i].sender, opens[i].handle, code == 0 ? 0 : code == 1 ? 1 : 2);
            open_drop(i, 0);
            return;
        }
}

/* ---- org.freedesktop.FileManager1 ----
 * "Show in folder" from Linux apps that are not in a sandbox: Chromium, Firefox, Electron apps and GTK 4's
 * GtkFileLauncher call ShowItems on the session bus (GNOME's Files serves it there), and without an owner they
 * fall back to nothing or to an app LordOS doesn't have. Here it is OpenURI's OpenDirectory under another name:
 * the same checks (portal_file_kind: inside the home folder or the user's disks, not a protected folder), the same
 * shell code (hw event "portal-open": Files on the folder with the item selected, or Files in the folder), and the
 * same rule that an app in the background makes the person confirm it (open_show). Only the first URI is used
 * (a request is one Files window), only file:// URIs; ShowFolders on a file shows the file instead of opening it,
 * so nothing here ever opens a file with an app. ShowItemProperties shows the item, as LordOS has no other
 * properties window to open from here. The method answers at once with nothing, and the same for a path that is
 * missing or not allowed (no existence oracle: such a request just never reaches the shell); an app that leaves the
 * bus takes its request with it, as an OpenURI one. Only for apps outside a sandbox: a Flatpak caller (or any whose
 * pid the bus can't give) is never shown anything (fm_sandboxed); it has OpenURI.OpenDirectory with an fd. */
#define FM_NAME  "org.freedesktop.FileManager1"
#define FM_PATH  "/org/freedesktop/FileManager1"
#define FM_IFACE "org.freedesktop.FileManager1"
#define FM_URIS  64                         /* more URIs than this in one call is no person's selection */

static const char fm_xml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"org.freedesktop.FileManager1\">\n"
    "  <method name=\"ShowFolders\"><arg type=\"as\" name=\"URIs\" direction=\"in\"/><arg type=\"s\" name=\"StartupId\" direction=\"in\"/></method>\n"
    "  <method name=\"ShowItems\"><arg type=\"as\" name=\"URIs\" direction=\"in\"/><arg type=\"s\" name=\"StartupId\" direction=\"in\"/></method>\n"
    "  <method name=\"ShowItemProperties\"><arg type=\"as\" name=\"URIs\" direction=\"in\"/><arg type=\"s\" name=\"StartupId\" direction=\"in\"/></method>\n"
    " </interface>\n"
    "</node>\n";

/* folders: ShowFolders (a folder opens in Files, a file is shown in its folder); else the item is shown */
static void fm_call(const DMsg *m, int folders) {
    if (!m->sig || strcmp(m->sig, "ass") || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    if (nopens >= MAX_OPENS) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.LimitsExceeded", "too many requests"); return; }
    DRd r;
    dr_init(&r, m);
    size_t end = dr_arr(&r, 4);
    const char *first = NULL;
    uint32_t n = 0, count = 0;
    while (!r.err && dr_more(&r, end)) {
        uint32_t l = 0;
        const char *u = dr_str(&r, &l);
        if (!first && !r.err) { first = u; n = l; }
        count++;
    }
    dr_str(&r, NULL);                       /* the startup id: the window that opens is the shell's */
    int ok = !r.err && first && count <= FM_URIS && n > 7 && n <= URI_MAX && !strncasecmp(first, "file://", 7);
    for (uint32_t i = 0; ok && i < n; i++) ok = (unsigned char)first[i] > 0x20 && first[i] != 0x7f;
    /* the URI's form alone (never what is on disk) decides InvalidArgs: no host but localhost, every %XX two hex
     * digits and never %00 */
    const char *p = ok ? first + 7 : "";
    if (!strncasecmp(p, "localhost/", 10)) p += 9;
    ok = ok && *p == '/';
    for (const char *q = p; ok && *q; q++)
        if (*q == '%') { ok = hexval(q[1]) >= 0 && hexval(q[2]) >= 0 && (q[1] != '0' || q[2] != '0'); q += ok ? 2 : 0; }
    if (!ok) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "one or more file:// URIs"); return; }
    char real[PATH_MAX] = "";
    PortalSeen seen = { 0 };
    int kind = folders ? file_uri_kind(first, O_FILE, real, &seen) : -1;
    if (kind != O_FOLDER) kind = file_uri_kind(first, O_REVEAL, real, &seen);
    /* No existence oracle: a well-formed request is answered the same whether the path is there, allowed or not;
     * one that isn't simply never reaches the shell. */
    if (kind < 0) { dbus_reply(&conn, m, NULL, NULL); return; }
    open_add(m, kind, real, &seen, NULL);
}

/* A FileManager1 caller in a sandbox (a Flatpak app with the name allowed through its bus proxy): its paths are not
 * the host's, and showing host files on its word would let it point the person at, or probe, folders outside its
 * sandbox. It has OpenURI.OpenDirectory with an fd instead. Its root-owned app-lordos-fp-<id>.scope says so, and so
 * does a /.flatpak-info in its root (an app started some other way). An unknown caller is refused as well. */
static int fm_sandboxed(unsigned pid, const char *who) {
    if (!pid) return 1;
    if (!strncmp(who, "flatpak:", 8)) return 1;
    char f[64];
    snprintf(f, sizeof f, "/proc/%u/root/.flatpak-info", pid);
    return access(f, F_OK) == 0;
}

/* ---- org.freedesktop.portal.Inhibit and org.freedesktop.ScreenSaver ----
 * A video player, a presentation or a long copy asks for the screen to stay on and the computer not to
 * sleep: while one of these holds is on, it counts as the compositor's own idle inhibition
 * (zwp_idle_inhibit_v1, main.c), which keeps the screen-off, lock and sleep timers from running. The
 * portal's hold ends with Request.Close on its handle, the ScreenSaver one with UnInhibit(cookie),
 * and both when the app's connection leaves the bus (NameOwnerChanged). Logout and user-switch holds
 * are accepted and do nothing. */
#define INH_IFACE     "org.freedesktop.portal.Inhibit"
#define SS_NAME       "org.freedesktop.ScreenSaver"
#define SS_IFACE      "org.freedesktop.ScreenSaver"
#define MAX_HOLDS     64
#define HOLDS_PER_APP 8
enum { INH_SUSPEND = 4, INH_IDLE = 8 };

typedef struct { char sender[256], handle[400]; uint32_t cookie, flags; } Hold;
static Hold holds[MAX_HOLDS];
static int nholds;
static uint32_t cookie_seq;

static void hold_drop(int i) {
    memmove(&holds[i], &holds[i + 1], sizeof holds[0] * (size_t)(nholds - i - 1));
    nholds--;
}

static Hold *hold_add(const char *sender, uint32_t flags) {
    int mine = 0;
    for (int i = 0; i < nholds; i++) mine += !strcmp(holds[i].sender, sender);
    if (nholds >= MAX_HOLDS || mine >= HOLDS_PER_APP) return NULL;
    Hold *h = &holds[nholds++];
    memset(h, 0, sizeof *h);
    snprintf(h->sender, sizeof h->sender, "%s", sender);
    h->flags = flags;
    return h;
}

int portal_inhibited(void) {
    for (int i = 0; i < nholds; i++) if (holds[i].flags & (INH_SUSPEND | INH_IDLE)) return 1;
    return 0;
}

static void inhibit(const DMsg *m) {
    if (!m->sig || strcmp(m->sig, "sua{sv}") || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    DRd r;
    dr_init(&r, m);
    dr_str(&r, NULL);                       /* the window: the hold is the app's, shown or not */
    uint32_t flags = dr_u32(&r);
    const char *token = opt_token(&r);
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "options"); return; }
    char handle[400];
    request_path(m->sender, token, (int)++cookie_seq, handle, sizeof handle);
    Hold *h = NULL;
    for (int i = 0; i < nholds && !h; i++)  /* the same token twice: one hold */
        if (!strcmp(holds[i].handle, handle) && !strcmp(holds[i].sender, m->sender)) { h = &holds[i]; h->flags = flags; }
    if (!h && (h = hold_add(m->sender, flags))) snprintf(h->handle, sizeof h->handle, "%s", handle);
    if (!h) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "too many requests"); return; }
    DBuf b;
    dw_init(&b);
    dw_str(&b, h->handle);
    dbus_reply(&conn, m, "o", &b);
    dw_free(&b);
    respond(h->sender, h->handle, 0);
}

static const char ss_xml[] =
    "<node><interface name=\"org.freedesktop.ScreenSaver\">"
    "<method name=\"Inhibit\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"u\" direction=\"out\"/></method>"
    "<method name=\"UnInhibit\"><arg type=\"u\" direction=\"in\"/></method>"
    "<method name=\"GetActive\"><arg type=\"b\" direction=\"out\"/></method>"
    "</interface></node>";

static void screensaver(const DMsg *m) {
    const char *iface = m->iface ? m->iface : SS_IFACE, *sig = m->sig ? m->sig : "";
    if (strcmp(iface, SS_IFACE) || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method"); return; }
    DBuf b;
    dw_init(&b);
    if (!strcmp(m->member, "Inhibit") && !strcmp(sig, "ss")) {
        Hold *h = hold_add(m->sender, INH_IDLE);
        if (h) {
            if (!++cookie_seq) ++cookie_seq;
            h->cookie = cookie_seq;
            dw_u32(&b, h->cookie);
            dbus_reply(&conn, m, "u", &b);
        } else dbus_error(&conn, m, "org.freedesktop.DBus.Error.LimitsExceeded", "too many holds");
    } else if (!strcmp(m->member, "UnInhibit") && !strcmp(sig, "u")) {
        DRd r;
        dr_init(&r, m);
        uint32_t cookie = dr_u32(&r);
        for (int i = 0; i < nholds; i++)    /* only the app that took it can let it go */
            if (cookie && holds[i].cookie == cookie && !strcmp(holds[i].sender, m->sender)) { hold_drop(i); break; }
        dbus_reply(&conn, m, NULL, NULL);
    } else if (!strcmp(m->member, "GetActive") && !sig[0]) {
        dw_bool(&b, 0);
        dbus_reply(&conn, m, "b", &b);
    } else dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
    dw_free(&b);
}

/* ---- org.freedesktop.portal.GlobalShortcuts (version 1) ----
 * Push-to-talk in a call app, a recorder's hotkeys: an app opens a session, proposes its shortcuts
 * (an id, a description, a preferred trigger) and LordOS's own sheet asks the person (hw event
 * "portal-shortcuts", sdk/globalshortcuts.jsx): each one takes the proposed key, another pressed there,
 * or none, and nothing is bound until the person answers (lord.portal.shortcutsChosen). The rules
 * (triggers, the keys LordOS keeps, a session's states, the store) are in gshort.c. The decisions are
 * kept per app, by the app's scope (sec/appid.h), in ~/.config/lordos/global-shortcuts.json, which
 * lord.fs can't write (fsops_protected); a later session of the same app gets them without asking, and
 * Settings → Keyboard changes or forgets them. An app in no scope of its own is asked every time and
 * nothing of it is kept.
 *
 * A bound key goes to the app, pressed and released (Activated and Deactivated with the session's
 * handle, the shortcut's id and a time in ms), and to nothing else: not the focused app, not the shell,
 * as GNOME and KDE do. Only to the connection that opened the session and only while it is BOUND: a
 * closed session or a connection that left the bus gets nothing more. A key LordOS keeps (gs_kept,
 * checked again at each press, since the theme's table can change) is never delivered. */
#define GS_IFACE      "org.freedesktop.portal.GlobalShortcuts"
#define SES_IFACE     "org.freedesktop.portal.Session"
#define GS_FILE       "global-shortcuts.json"
#define MAX_GSESS     32
#define GSESS_PER_APP 4
#define GS_MAX_SC     32
#define GS_MAX_HELD   16

typedef struct { char id[GS_ID_MAX], desc[GS_DESC_MAX]; GsKey want, key; int has_want, bound; } GsShortcut;
/* app: "desktop:<id>" from the scope, "" with none (nothing kept); known: the bus said which pid */
typedef struct {
    int id, state, known, over;
    uint32_t serial;
    char sender[256], path[400], req[400], app[GS_APP_MAX], comm[32];
    int n;
    GsShortcut sc[GS_MAX_SC];
} GSess;
static GSess gsess[MAX_GSESS];
static int sc_has_path(const char *path);   /* a screen cast's session has that object path (below) */
static int gs_has_path(const char *path);
static int ngsess, gsess_seq, gs_paused;
static GsStore gstore;
/* the keys whose press went to an app: their repeats are taken and their release is Deactivated */
static struct { int code, sess; char id[GS_ID_MAX]; } held[GS_MAX_HELD];
static int nheld;

static uint64_t ms_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

static int gs_file(char *path, size_t n, int make_dir) {
    const char *home = getenv("HOME");
    if (!home || home[0] != '/') return -1;
    char dir[512];
    if (make_dir) {
        snprintf(dir, sizeof dir, "%s/.config", home);
        mkdir(dir, 0700);
        snprintf(dir, sizeof dir, "%s/.config/lordos", home);
        mkdir(dir, 0700);
    }
    return snprintf(path, n, "%s/.config/lordos/" GS_FILE, home) >= (int)n ? -1 : 0;
}

static void gs_load(void) {
    char path[600];
    gstore.n = 0;
    if (gs_file(path, sizeof path, 0)) return;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    char *buf = malloc(256 * 1024);
    ssize_t got = buf ? read(fd, buf, 256 * 1024 - 1) : -1;
    close(fd);
    if (got > 0 && gs_store_load(&gstore, buf, (size_t)got)) fprintf(stderr, "portal: %s is not valid JSON; no global shortcuts kept\n", path);
    free(buf);
}

static void gs_save(void) {
    char path[600], tmp[620];
    if (gs_file(path, sizeof path, 1)) return;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    char *json = gs_store_json(&gstore);
    if (!json) return;
    unlink(tmp);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    size_t len = strlen(json);
    int ok = fd >= 0 && write(fd, json, len) == (ssize_t)len;
    if (fd >= 0) ok = close(fd) == 0 && ok;
    if (ok && rename(tmp, path) == 0) { free(json); return; }
    fprintf(stderr, "portal: can't write %s: %s\n", path, strerror(errno));
    unlink(tmp);
    free(json);
}

static GSess *gsess_by_id(int id) {
    for (int i = 0; i < ngsess; i++) if (gsess[i].id == id) return &gsess[i];
    return NULL;
}

/* the session at path, if the connection asking is the one that opened it */
static GSess *gsess_of(const char *path, const char *sender) {
    for (int i = 0; sender && path && i < ngsess; i++)
        if (!strcmp(gsess[i].path, path) && !strcmp(gsess[i].sender, sender)) return &gsess[i];
    return NULL;
}

/* Who else has k: a kept decision of another app or of another shortcut of this one, or a live session
 * (an app in no scope keeps its bindings only there). The app or process name, or NULL. */
static const char *gs_owner(const GsKey *k, const GSess *me, const char *id) {
    const GsEntry *e = gs_store_owner(&gstore, k, me->app, id);
    if (e) return e->app;
    for (int i = 0; i < ngsess; i++) {
        const GSess *o = &gsess[i];
        for (int j = 0; j < o->n; j++) {
            if (!o->sc[j].bound || !gs_same(&o->sc[j].key, k)) continue;
            int same_app = o == me || (me->app[0] && !strcmp(o->app, me->app));
            if (same_app && !strcmp(o->sc[j].id, id)) continue;
            return o->app[0] ? o->app : o->comm;
        }
    }
    return NULL;
}

/* a(sa{sv}) of the bound shortcuts: description and trigger_description (the form sdk/shortcuts.js writes) */
static void gs_put_list(DBuf *b, const GSess *s) {
    size_t a = dw_arr_begin(b, 8);
    for (int i = 0; i < s->n; i++) {
        if (!s->sc[i].bound) continue;
        char trig[64];
        gs_format(&s->sc[i].key, trig, sizeof trig);
        dw_struct(b);
        dw_str(b, s->sc[i].id);
        size_t d = dw_arr_begin(b, 8);
        dw_struct(b); dw_str(b, "description"); dw_variant(b, "s"); dw_str(b, s->sc[i].desc);
        dw_struct(b); dw_str(b, "trigger_description"); dw_variant(b, "s"); dw_str(b, trig);
        dw_arr_end(b, d);
    }
    dw_arr_end(b, a);
}

static void gs_respond(const GSess *s, const char *handle) {
    if (!up) return;
    DBuf b;
    dw_init(&b);
    dw_u32(&b, 0);
    size_t a = dw_arr_begin(&b, 8);
    dw_struct(&b);
    dw_str(&b, "shortcuts");
    dw_variant(&b, "a(sa{sv})");
    gs_put_list(&b, s);
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_SIGNAL, .path = handle, .iface = REQ_IFACE, .member = "Response", .dest = s->sender, .sig = "ua{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
}

/* Activated or Deactivated, to the session's connection only */
static void gs_signal(const GSess *s, const char *member, const char *id) {
    if (!up) return;
    DBuf b;
    dw_init(&b);
    dw_str(&b, s->path);
    dw_str(&b, id);
    dw_u64(&b, ms_now());
    size_t a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_SIGNAL, .path = OBJ_PATH, .iface = GS_IFACE, .member = member, .dest = s->sender, .sig = "osta{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
}

static void gs_changed_signal(const GSess *s) {
    if (!up) return;
    DBuf b;
    dw_init(&b);
    dw_str(&b, s->path);
    gs_put_list(&b, s);
    DHdr h = { .type = DBUS_SIGNAL, .path = OBJ_PATH, .iface = GS_IFACE, .member = "ShortcutsChanged", .dest = s->sender, .sig = "oa(sa{sv})" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
}

/* A shortcut's binding from what is kept: still free and nobody else's, otherwise unassigned. 1 when
 * the app has decided about it. */
static int gs_from_store(GSess *s, GsShortcut *sc) {
    GsEntry *e = s->app[0] ? gs_store_find(&gstore, s->app, sc->id) : NULL;
    sc->bound = 0;
    if (!e) return 0;
    if (e->bound && gs_kept(&e->key) == GS_FREE && !gs_owner(&e->key, s, sc->id)) { sc->key = e->key; sc->bound = 1; }
    return 1;
}

/* The kept decisions for app changed (another of its sessions' sheet, Settings): its bound sessions
 * follow them and are told with ShortcutsChanged, and the shell redraws Settings. */
static void gs_app_changed(const char *app, const GSess *except) {
    for (int i = 0; app[0] && i < ngsess; i++) {
        GSess *o = &gsess[i];
        if (o == except || o->state != GSS_BOUND || strcmp(o->app, app)) continue;
        for (int j = 0; j < o->n; j++) gs_from_store(o, &o->sc[j]);
        gs_changed_signal(o);
    }
    hw_emit("portal-shortcuts-changed", "null");
}

static void gs_sheet(const GSess *s) {
    HBuf j = { 0 };
    hb_printf(&j, "{\"id\":%d,\"parent\":%d,\"app\":", s->id, s->over);
    hb_str(&j, s->app);
    hb_printf(&j, ",\"comm\":");
    hb_str(&j, s->comm);
    hb_printf(&j, ",\"shortcuts\":[");
    for (int i = 0; i < s->n; i++) {
        const GsShortcut *sc = &s->sc[i];
        char want[64] = "", now[64] = "";
        if (sc->has_want) gs_format(&sc->want, want, sizeof want);
        if (sc->bound) gs_format(&sc->key, now, sizeof now);
        const char *owner = sc->has_want ? gs_owner(&sc->want, s, sc->id) : NULL;
        hb_printf(&j, "%s{\"id\":", i ? "," : "");
        hb_str(&j, sc->id);
        hb_printf(&j, ",\"description\":");
        hb_str(&j, sc->desc);
        hb_printf(&j, ",\"proposed\":");
        hb_str(&j, want);
        hb_printf(&j, ",\"kept\":%d,\"owner\":", sc->has_want ? gs_kept(&sc->want) : GS_FREE);
        hb_str(&j, owner ? owner : "");
        hb_printf(&j, ",\"current\":");
        hb_str(&j, now);
        hb_printf(&j, "}");
    }
    hb_printf(&j, "]}");
    char *json = hb_take(&j);
    if (json) hw_emit("portal-shortcuts", json);
    free(json);
}

static void gs_sheet_gone(const GSess *s) {
    char j[32];
    snprintf(j, sizeof j, "{\"id\":%d}", s->id);
    hw_emit("portal-shortcuts-gone", j);
}

static void gsess_drop(int i) {
    if (gsess[i].state == GSS_ASKING) gs_sheet_gone(&gsess[i]);
    memmove(&gsess[i], &gsess[i + 1], sizeof gsess[0] * (size_t)(ngsess - i - 1));
    ngsess--;
}

/* CreateSession(a{sv}) → the Request; its Response names the session. The bus is asked for the
 * caller's pid first, so its answer is here before the app can call BindShortcuts. */
static void gs_create(const DMsg *m) {
    if (!m->sig || strcmp(m->sig, "a{sv}") || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    int mine = 0;
    for (int i = 0; i < ngsess; i++) mine += !strcmp(gsess[i].sender, m->sender);
    if (ngsess >= MAX_GSESS || mine >= GSESS_PER_APP) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "too many sessions"); return; }
    DRd r;
    dr_init(&r, m);
    const char *token = "", *stoken = "";
    size_t end = dr_arr(&r, 8);
    while (!r.err && dr_more(&r, end)) {
        dr_struct(&r);
        const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
        if (r.err) break;
        if (!strcmp(k, "handle_token") && !strcmp(sig, "s")) token = dr_str(&r, NULL);
        else if (!strcmp(k, "session_handle_token") && !strcmp(sig, "s")) stoken = dr_str(&r, NULL);
        else dr_skip(&r, sig);
    }
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "options"); return; }
    GSess *s = &gsess[ngsess];
    memset(s, 0, sizeof *s);
    s->id = ++gsess_seq;
    snprintf(s->sender, sizeof s->sender, "%s", m->sender);
    object_path("session", m->sender, stoken, s->id, s->path, sizeof s->path);
    /* one object can't be two sessions: neither another shortcuts session nor a screen cast's (the same form) */
    if (gs_has_path(s->path) || sc_has_path(s->path)) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "session exists"); return; }
    s->state = gs_step(GSS_NONE, GSO_CREATE);
    ngsess++;
    char handle[400];
    request_path(m->sender, token, s->id, handle, sizeof handle);
    DBuf b;
    dw_init(&b);
    dw_str(&b, handle);
    dbus_reply(&conn, m, "o", &b);
    dw_free(&b);
    dw_init(&b);
    dw_str(&b, m->sender);
    DHdr q = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionUnixProcessID", .dest = "org.freedesktop.DBus", .sig = "s" };
    s->serial = dbus_send(&conn, &q, &b);
    dw_free(&b);
    if (!s->serial) s->known = 1;           /* unknown: an app in no scope */
    /* session_handle as a string, the way xdg-desktop-portal sends it */
    dw_init(&b);
    dw_u32(&b, 0);
    size_t a = dw_arr_begin(&b, 8);
    dw_struct(&b);
    dw_str(&b, "session_handle");
    dw_variant(&b, "s");
    dw_str(&b, s->path);
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_SIGNAL, .path = handle, .iface = REQ_IFACE, .member = "Response", .dest = s->sender, .sig = "ua{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
}

static void gs_pid(GSess *s, unsigned pid) {
    s->known = 1;
    if (!pid || appid_of_pid(pid, s->app, sizeof s->app) != 0) s->app[0] = 0;
    comm_of(pid, s->comm, sizeof s->comm);
}

/* BindShortcuts(o session, a(sa{sv}) shortcuts, s parent_window, a{sv} options) → the Request */
static void gs_bind(const DMsg *m) {
    if (!m->sig || strcmp(m->sig, "oa(sa{sv})sa{sv}")) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    DRd r;
    dr_init(&r, m);
    GSess *s = gsess_of(dr_str(&r, NULL), m->sender);
    if (!s) { dbus_error(&conn, m, "org.freedesktop.portal.Error.NotFound", "no such session"); return; }
    if (gs_step(s->state, GSO_BIND) < 0) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "the session is already bound or asking"); return; }
    static GsShortcut sc[GS_MAX_SC];
    int n = 0, bad = 0;
    size_t end = dr_arr(&r, 8);
    while (!r.err && !bad && dr_more(&r, end)) {
        dr_struct(&r);
        const char *id = dr_str(&r, NULL);
        if (n >= GS_MAX_SC || !gs_id_valid(id)) { bad = 1; break; }
        for (int i = 0; i < n && !bad; i++) bad = !strcmp(sc[i].id, id);
        GsShortcut *c = &sc[n];
        memset(c, 0, sizeof *c);
        snprintf(c->id, sizeof c->id, "%s", id);
        size_t oe = dr_arr(&r, 8);
        while (!r.err && dr_more(&r, oe)) {
            dr_struct(&r);
            const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
            if (r.err) break;
            if (!strcmp(k, "description") && !strcmp(sig, "s")) gs_text(c->desc, sizeof c->desc, dr_str(&r, NULL));
            else if (!strcmp(k, "preferred_trigger") && !strcmp(sig, "s")) c->has_want = !gs_parse(dr_str(&r, NULL), &c->want);
            else dr_skip(&r, sig);
        }
        n++;
    }
    const char *parent = bad ? "" : dr_str(&r, NULL);
    const char *token = bad ? "" : opt_token(&r);
    if (r.err || bad || !n) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "shortcuts"); return; }
    s->over = !strncmp(parent, "wayland:", 8) ? wl_foreign_surface(parent + 8) : 0;
    memcpy(s->sc, sc, sizeof sc[0] * (size_t)n);
    s->n = n;
    request_path(m->sender, token, s->id, s->req, sizeof s->req);
    DBuf b;
    dw_init(&b);
    dw_str(&b, s->req);
    dbus_reply(&conn, m, "o", &b);
    dw_free(&b);
    /* the person decided about every one of them before: no sheet */
    int decided = 0;
    for (int i = 0; i < n; i++) decided += gs_from_store(s, &s->sc[i]);
    s->state = gs_step(s->state, GSO_BIND);
    if (s->app[0] && decided == n) {
        s->state = gs_step(s->state, GSO_ANSWER);
        gs_respond(s, s->req);
        return;
    }
    gs_sheet(s);
}

void portal_shortcuts_chosen(int id, const char *const *ids, const char *const *triggers, int n) {
    GSess *s = gsess_by_id(id);
    if (!s || gs_step(s->state, GSO_ANSWER) < 0) return;
    if (n < 0) {                            /* cancelled: the app may ask again */
        s->state = gs_step(s->state, GSO_CANCEL);
        respond(s->sender, s->req, 1);
        return;
    }
    /* in order, so of two shortcuts given the same keys only the first gets them */
    for (int i = 0; i < s->n; i++) s->sc[i].bound = 0;
    for (int i = 0; i < s->n; i++) {
        GsShortcut *sc = &s->sc[i];
        const char *trig = NULL;
        for (int k = 0; k < n && !trig; k++) if (ids[k] && !strcmp(ids[k], sc->id)) trig = triggers[k] ? triggers[k] : "";
        GsKey key;
        int ok = trig && trig[0] && !gs_parse(trig, &key) && gs_kept(&key) == GS_FREE && !gs_owner(&key, s, sc->id);
        if (ok) { sc->key = key; sc->bound = 1; }
        if (s->app[0] && trig) gs_store_set(&gstore, s->app, sc->id, sc->desc, ok ? &key : NULL);
    }
    if (s->app[0]) gs_save();
    s->state = gs_step(s->state, GSO_ANSWER);
    gs_respond(s, s->req);
    if (s->app[0]) gs_app_changed(s->app, s);
    else hw_emit("portal-shortcuts-changed", "null");
}

/* ListShortcuts(o session, a{sv}) → the Request, answered at once with the bound ones */
static void gs_list(const DMsg *m) {
    if (!m->sig || strcmp(m->sig, "oa{sv}")) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    DRd r;
    dr_init(&r, m);
    GSess *s = gsess_of(dr_str(&r, NULL), m->sender);
    const char *token = opt_token(&r);
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "options"); return; }
    if (!s || gs_step(s->state, GSO_LIST) < 0) { dbus_error(&conn, m, "org.freedesktop.portal.Error.NotFound", "no such session"); return; }
    char handle[400];
    request_path(m->sender, token, s->id, handle, sizeof handle);
    DBuf b;
    dw_init(&b);
    dw_str(&b, handle);
    dbus_reply(&conn, m, "o", &b);
    dw_free(&b);
    gs_respond(s, handle);
}

/* Session.Close on the session's own object, only from the connection that opened it */
/* Session.Close of a shortcuts session: 1 if it was the sender's and is gone; 0 when it isn't one (a screen cast's
 * session shares the path form: sc_session_call answers it) */
static int gs_close(const DMsg *m) {
    for (int i = 0; m->sender && i < ngsess; i++)
        if (!strcmp(gsess[i].path, m->path) && !strcmp(gsess[i].sender, m->sender)) {
            gsess_drop(i);
            dbus_reply(&conn, m, NULL, NULL);
            return 1;
        }
    return 0;
}
/* 1 if a shortcuts session has that object path (a screen cast's may not take it) */
static int gs_has_path(const char *path) {
    for (int i = 0; path && i < ngsess; i++) if (!strcmp(gsess[i].path, path)) return 1;
    return 0;
}

static int gs_session_path(const char *p) {
    static const char pre[] = OBJ_PATH "/session/";
    return p && !strncmp(p, pre, sizeof pre - 1);
}

int portal_shortcut_key(int code, int value, char letter, unsigned mods) {
    if (value == 0 || value == 2) {
        int hit = 0;
        for (int i = nheld; i-- > 0;) {
            if (held[i].code != code) continue;
            hit = 1;
            if (value == 2) continue;
            GSess *s = gsess_by_id(held[i].sess);
            if (s && gs_step(s->state, GSO_KEY) >= 0) gs_signal(s, "Deactivated", held[i].id);
            memmove(&held[i], &held[i + 1], sizeof held[0] * (size_t)(nheld - i - 1));
            nheld--;
        }
        return hit;
    }
    if (value != 1 || !up || gs_paused) return 0;
    int hit = 0;
    for (int i = 0; i < ngsess; i++) {
        GSess *s = &gsess[i];
        if (gs_step(s->state, GSO_KEY) < 0) continue;
        for (int j = 0; j < s->n; j++) {
            const GsShortcut *sc = &s->sc[j];
            if (!sc->bound || !gs_match(&sc->key, code, letter, mods) || gs_kept(&sc->key) != GS_FREE) continue;
            int again = 0;                  /* pressed again with its release lost (the keyboard unplugged) */
            for (int k = 0; k < nheld; k++) again |= held[k].code == code && held[k].sess == s->id && !strcmp(held[k].id, sc->id);
            if (!again && nheld < GS_MAX_HELD) {
                held[nheld].code = code;
                held[nheld].sess = s->id;
                snprintf(held[nheld].id, sizeof held[nheld].id, "%s", sc->id);
                nheld++;
            }
            gs_signal(s, "Activated", sc->id);
            hit = 1;
        }
    }
    return hit;
}

void portal_shortcuts_pause(int on) { gs_paused = !!on; }

/* For Settings: [{app, id, description, trigger}] of every kept decision */
char *portal_shortcuts_list(void) {
    HBuf j = { 0 };
    hb_printf(&j, "[");
    for (int i = 0; i < gstore.n; i++) {
        const GsEntry *e = &gstore.e[i];
        char trig[64] = "";
        if (e->bound) gs_format(&e->key, trig, sizeof trig);
        hb_printf(&j, "%s{\"app\":", i ? "," : "");
        hb_str(&j, e->app);
        hb_printf(&j, ",\"id\":");
        hb_str(&j, e->id);
        hb_printf(&j, ",\"description\":");
        hb_str(&j, e->desc);
        hb_printf(&j, ",\"trigger\":");
        hb_str(&j, trig);
        hb_printf(&j, "}");
    }
    hb_printf(&j, "]");
    return hb_take(&j);
}

int portal_shortcut_check(const char *trigger, int session, const char *app, const char *id, char *out, size_t n,
                          int *kept, char *owner, size_t on) {
    GsKey k;
    if (!trigger || gs_parse(trigger, &k)) return -1;
    gs_format(&k, out, n);
    *kept = gs_kept(&k);
    static GSess none;
    const GSess *s = session ? gsess_by_id(session) : NULL;
    if (!s) { memset(&none, 0, sizeof none); snprintf(none.app, sizeof none.app, "%s", app ? app : ""); s = &none; }
    const char *o = gs_owner(&k, s, id ? id : "");
    snprintf(owner, on, "%s", o ? o : "");
    return 0;
}

int portal_shortcut_set(const char *app, const char *id, const char *trigger) {
    if (!app || !app[0] || !id || !gs_store_find(&gstore, app, id)) return -1;
    GsKey k;
    int bind = trigger && trigger[0];
    if (bind) {
        static GSess me;
        memset(&me, 0, sizeof me);
        snprintf(me.app, sizeof me.app, "%s", app);
        if (gs_parse(trigger, &k) || gs_kept(&k) != GS_FREE || gs_owner(&k, &me, id)) return -1;
    }
    gs_store_set(&gstore, app, id, NULL, bind ? &k : NULL);
    gs_save();
    gs_app_changed(app, NULL);
    return 0;
}

int portal_shortcuts_forget(const char *app) {
    if (!app || !app[0]) return 0;
    int gone = gs_store_forget(&gstore, app);
    if (gone) gs_save();
    for (int i = 0; i < ngsess; i++) {
        GSess *o = &gsess[i];
        if (o->state != GSS_BOUND || strcmp(o->app, app)) continue;
        for (int j = 0; j < o->n; j++) o->sc[j].bound = 0;
        gs_changed_signal(o);
    }
    hw_emit("portal-shortcuts-changed", "null");
    return gone;
}

/* ---- org.freedesktop.portal.ScreenCast ----
 * A browser's video call, a recorder or a chat app asks to share "a window or the entire screen". The sessions follow
 * cast/castsm.c: CreateSession, SelectSources (monitor and window, one or several, the pointer hidden or drawn in),
 * Start and OpenPipeWireRemote. Start shows LordOS's own chooser (hw event "portal-cast", sdk/screencast.jsx): the
 * displays and the open windows, with pictures, and the name of the app asking; nothing is shared until the person
 * picks, and Cancel answers 1. Then lord-screencast (cast/cast.c) makes one PipeWire stream per source and the app gets
 * their nodes; OpenPipeWireRemote gives it a PipeWire connection that sees only those. While a session runs the shell
 * shows the sharing indicator with its Stop (hw event "portal-casts"); no frame goes before it is on screen
 * (lord.portal.castShown). Stop, a lock, the app's Close or the app leaving the bus end it, and the app hears
 * Session.Closed when it wasn't the one closing. persist_mode: the app gets a restore token for what the person picked,
 * in memory only, for seconds and once, so a second request right after (Chromium asks twice, OBS restarts its capture)
 * doesn't ask again; nothing is kept beyond that but the program's own yes or no (sec/castperm.h). It is a verified app's (approved by the maintainer 2026-11-22) or, for a
 * program LordOS can't tell, only of the bus connection the person answered (2026-12-29); castsm.h has the times. The
 * cursor as metadata isn't offered. */
#define SC_IFACE   "org.freedesktop.portal.ScreenCast"
#define SESS_IFACE "org.freedesktop.portal.Session"
#define SC_VERSION 4
#define MAX_RCALLS 8
#define THUMB_W    320
_Static_assert((int)CSM_TYPE_MONITOR == (int)CAST_SRC_MONITOR && (int)CSM_TYPE_WINDOW == (int)CAST_SRC_WINDOW, "the portal's types are the helper's");
_Static_assert((int)CSM_MAX_SOURCES == CAST_MAX_STREAMS, "one stream per source");

static CastSm csm;
static int cast_away;                       /* the session is locked, switched away or not on the display */
/* per session (the same index as csm.s): who asked (the app LordOS verified, "" when it can't tell: never the name a
 * process gives itself in /proc/<pid>/comm, which any process sets), who its restore token is for (the same app, or
 * csm_conn_key when it can't tell), and the bus's answer we wait for */
static struct { char who[128], grant[CSM_WHO_MAX]; uint32_t serial; CastSource src[CSM_MAX_SOURCES]; int nsrc; char seen[128], exe[32]; int first, asked, sure, pidfd1; unsigned pid; uint64_t wait, turn; } cast_app[CSM_MAX];     /* pidfd1: a pidfd of pid, plus one; wait, turn: portal_tick */

/* When who is "": only to name it in the indicator (sec/appid.h, "only to show it"), the app a process that left its
 * scope comes from (Chrome's browser process moves into the user's service manager), else its executable. Never for the
 * gate, a restore token or the chooser. */
static void who_seen(unsigned pid, char *seen, size_t sn, char *exe, size_t en) {
    seen[0] = exe[0] = 0;
    if (!pid) return;
    if (appid_of_lineage(pid, seen, sn)) seen[0] = 0;
    if (!seen[0] && appid_exe_name(pid, exe, en)) exe[0] = 0;
}
/* OpenPipeWireRemote calls answered when the helper hands the connection back */
typedef struct { int sess; uint32_t req, serial; char sender[256]; } RCall;
static RCall rcalls[MAX_RCALLS];
static int nrcalls;
static uint32_t rcall_seq;

static int cast_idx(const CsSess *s) { return (int)(s - csm.s); }
/* on screen: the bus said who asks, the lists were in hand, and no other was (csm_up) */
static int chooser_up(const CsSess *s) { return s->st == CS_CHOOSING && !s->line; }
static void cast_app_clear(int i) {
    if (cast_app[i].pidfd1 > 0) close(cast_app[i].pidfd1 - 1);
    memset(&cast_app[i], 0, sizeof cast_app[0]);
}

/* Who asks for the screen, the same for a share and a screenshot, from the pid and pidfd the bus gave: the app of the
 * launcher's scope or, for one that left it (Chrome), the very process the launcher started (sec/castperm.h). sure: told
 * apart well enough to keep a yes. The scope is read by the pid's number, so the pidfd must name that pid before and after;
 * if not, nobody (pid 0). 1 known, 0 who is "". */
static int screen_who(unsigned *pid, int pidfd, char *who, size_t n, int *scoped, int *sure) {
    char told[128];
    *scoped = *sure = 0;
    who[0] = 0;
    if (!portal_pidfd_is(pidfd, *pid)) { *pid = 0; return 0; }     /* ended: its number may be another program's by now */
    *scoped = appid_of_pid(*pid, who, n) == 0 && who[0];
    if (!*scoped) who[0] = 0;
    *sure = castperm_tell((int)*pid, pidfd, who, told, sizeof told);
    if (*sure && !*scoped) snprintf(who, n, "%s", told);
    if (!portal_pidfd_is(pidfd, *pid)) { *pid = 0; *scoped = *sure = 0; who[0] = 0; return 0; }
    return *scoped || *sure;
}
/* What the chooser names: a program told apart, or a web app of LordOS's own (its scope's name is kept for them,
 * app_scope_reserved). Any other gets "an unknown program" and the warning, though the restrictions still go by its scope. */
static const char *screen_named(const char *who, int sure) { return sure || !strncmp(who, "desktop:lordos-web-", 19) ? who : ""; }

/* One that insists (castsm.h): 1 not now; the shell says so the first time */
static CsInsist insist, closes;             /* closes: one that takes its own chooser away, by its process (closes_key) */
static void cast_refused(const char *app, int many);
static const char *closes_key(unsigned pid) {
    static char key[24];
    if (pid) snprintf(key, sizeof key, "pid:%u", pid); else key[0] = 0;
    return key;
}
static int insist_wait(const char *who, const char *named, unsigned pid) {
    int tell = 0, too = 0, r = csm_insist_wait(&insist, who, ms_now(), &tell);
    if (!r) r = csm_insist_wait(&closes, closes_key(pid), ms_now(), &too);
    if (tell || too) cast_refused(named, 1);
    return r;
}
/* The person pressed something in that process's own window just now, and after the last chooser went: this one they asked
 * for. One press is good for one chooser. Only for a program told apart for sure. */
#define PRESS_MS 3000
static double chooser_over;             /* when the last one went from the screen, by the same clock as a press and as finely */
static double ms_exact(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static int press_of(unsigned pid, int sure) {
    double at = sure ? wl_press_ms(pid) : 0;
    return at > 0 && at > chooser_over && ms_exact() - at < PRESS_MS;
}
/* the program ends its own request, or goes from the bus with it: counted when the person had the chooser in front */
static void took_away(const CsSess *s) { if (chooser_up(s)) csm_insist_closed(&closes, closes_key(cast_app[cast_idx(s)].pid), ms_now()); }
static void insist_picked(const char *who, unsigned pid) { csm_insist_picked(&insist, who); csm_insist_picked(&closes, closes_key(pid)); }

/* The answer to who asks may need the packages' lists (castperm_ready). While a thread reads them the request waits, and
 * portal_tick looks again. This thread never reads them itself: past LISTS_WAIT_MS it goes on without them, and what only they
 * could say is taken for the worst (castperm.h). Whoever asks meanwhile waits in line, first come first served. */
#define LISTS_WAIT_MS 15000
#define LISTS_LOOK_MS 20
#define LINE_LOOK_MS 100               /* in line for the screen */
static int lists_wait(uint64_t *wait) {
    if (*wait ? ms_now() >= *wait : castperm_ready()) { *wait = 0; return 0; }
    if (!*wait) *wait = ms_now() + LISTS_WAIT_MS;
    return !castperm_ready() || (*wait = 0);
}
/* the Screenshot portal's one request (below) */
enum { SH_FREE, SH_ASKING, SH_CHOOSING, SH_SAVING };
static struct { int id, color, st, asked, sure, pidfd1; uint32_t serial; unsigned pid; uint64_t wait, turn; char who[128], sender[256], handle[400]; } shot;
#define SHOT_LINE 4
static struct { int id, color; uint32_t serial; unsigned pid; char sender[256], handle[400]; } shot_line[SHOT_LINE];     /* asked for while that one was only in line: the next */
static int nshot_line;
static void shot_line_drop(int i) { memmove(&shot_line[i], &shot_line[i + 1], sizeof shot_line[0] * (size_t)(--nshot_line - i)); }
static uint64_t turns;                  /* who came first (cast_app.turn, shot.turn: set while in line for the screen) */
static int shot_seq;
static int shot_busy(void);             /* a Screenshot request's chooser is on screen, or its picture being saved */
static void shot_gone(int tell);

static int sc_has_path(const char *path) {
    for (int i = 0; path && i < CSM_MAX; i++) if (csm.s[i].st != CS_FREE && !strcmp(csm.s[i].path, path)) return 1;
    return 0;
}

static void cast_error(const DMsg *m, int e) {
    const char *name = e == CSM_E_ARGS ? "org.freedesktop.DBus.Error.InvalidArgs" : e == CSM_E_NOTFOUND ? "org.freedesktop.portal.Error.NotFound"
                     : "org.freedesktop.portal.Error.Failed";
    const char *text = e == CSM_E_STATE ? "not now in this session" : e == CSM_E_FULL ? "too many sessions" : e == CSM_E_BUSY ? "another app is asking"
                     : e == CSM_E_NOTFOUND ? "no such session" : "arguments";
    dbus_error(&conn, m, name, text);
}

/* the options the ScreenCast calls take */
typedef struct { const char *token, *session_token, *restore; uint32_t types, cursor, persist; int multiple; } CastOpts;

static int cast_opts(DRd *r, CastOpts *o) {
    memset(o, 0, sizeof *o);
    o->token = o->session_token = o->restore = "";
    size_t end = dr_arr(r, 8);
    while (!r->err && dr_more(r, end)) {
        dr_struct(r);
        const char *k = dr_str(r, NULL), *sig = dr_variant(r);
        if (r->err) break;
        int is_s = !strcmp(sig, "s"), is_u = !strcmp(sig, "u"), is_b = !strcmp(sig, "b");
        if (!strcmp(k, "handle_token") && is_s) o->token = dr_str(r, NULL);
        else if (!strcmp(k, "session_handle_token") && is_s) o->session_token = dr_str(r, NULL);
        else if (!strcmp(k, "types") && is_u) o->types = dr_u32(r);
        else if (!strcmp(k, "cursor_mode") && is_u) o->cursor = dr_u32(r);
        else if (!strcmp(k, "persist_mode") && is_u) o->persist = dr_u32(r);
        else if (!strcmp(k, "multiple") && is_b) o->multiple = dr_bool(r);
        else if (!strcmp(k, "restore_token") && is_s) o->restore = dr_str(r, NULL);
        else if (!strcmp(k, "types") || !strcmp(k, "cursor_mode") || !strcmp(k, "persist_mode") || !strcmp(k, "multiple")) return -1;
        else dr_skip(r, sig);
    }
    return r->err ? -1 : 0;
}

static void reply_handle(const DMsg *m, const char *handle) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, handle);
    dbus_reply(&conn, m, "o", &b);
    dw_free(&b);
}

/* The shell's indicator: the sessions sharing now and who they are for */
static void casts_changed(void) {
    HBuf j = { 0 };
    hb_printf(&j, "[");
    int first = 1;
    for (int i = 0; i < CSM_MAX; i++) {
        if (csm.s[i].st != CS_STARTED) continue;
        /* what it shows (the capture indicator's row): screens, windows or both */
        int screens = 0, wins = 0;
        for (int k = 0; k < cast_app[i].nsrc; k++) {
            if (cast_app[i].src[k].kind == CAST_SRC_WINDOW) wins++;
            else screens++;
        }
        hb_printf(&j, "%s{\"id\":%d,\"screens\":%d,\"windows\":%d,\"who\":", first ? "" : ",", csm.s[i].id, screens, wins);
        hb_str(&j, cast_app[i].who);
        hb_printf(&j, ",\"seen\":");
        hb_str(&j, cast_app[i].seen);
        hb_printf(&j, ",\"exe\":");
        hb_str(&j, cast_app[i].exe);
        hb_printf(&j, "}");
        first = 0;
    }
    hb_printf(&j, "]");
    char *json = hb_take(&j);
    if (json) hw_emit("portal-casts", json);
    free(json);
}

static void chooser_gone(int id) {
    chooser_over = ms_exact();
    char j[32];
    snprintf(j, sizeof j, "{\"id\":%d}", id);
    hw_emit("portal-cast-gone", j);
}

static void rcall_drop(int i, int fd) {
    RCall *c = &rcalls[i];
    if (up) {
        if (fd >= 0) {
            DBuf b;
            dw_init(&b);
            dw_u32(&b, 0);              /* the fd's index */
            DHdr h = { .type = DBUS_RETURN, .reply_serial = c->serial, .dest = c->sender, .sig = "h" };
            if (!dbus_send_fd(&conn, &h, &b, fd)) fd = -1;
            dw_free(&b);
        }
        if (fd < 0) {
            DBuf b;
            dw_init(&b);
            dw_str(&b, "no connection to share through");
            DHdr h = { .type = DBUS_ERROR, .reply_serial = c->serial, .dest = c->sender, .error = "org.freedesktop.portal.Error.Failed", .sig = "s" };
            dbus_send(&conn, &h, &b);
            dw_free(&b);
        }
        dbus_flush(&conn);
    }
    memmove(&rcalls[i], &rcalls[i + 1], sizeof rcalls[0] * (size_t)(nrcalls - i - 1));
    nrcalls--;
}

/* A session ends here. closed: the app didn't close it itself, so it hears Session.Closed (and a Start it waits for
 * hears response 2). */
static void cast_close(CsSess *s, int closed) {
    int id = s->id;
    if (s->st == CS_CHOOSING) chooser_gone(id);
    if (closed && (s->st == CS_CHOOSING || s->st == CS_STARTING)) respond(s->sender, s->req, 2);
    int was = s->st == CS_STARTED;
    cast_end(id);
    for (int i = nrcalls; i-- > 0;) if (rcalls[i].sess == id) rcall_drop(i, -1);
    if (closed && up) {
        DBuf b;
        dw_init(&b);
        size_t a = dw_arr_begin(&b, 8);
        dw_arr_end(&b, a);
        DHdr h = { .type = DBUS_SIGNAL, .path = s->path, .iface = SESS_IFACE, .member = "Closed", .dest = s->sender, .sig = "a{sv}" };
        dbus_send(&conn, &h, &b);
        dw_free(&b);
        dbus_flush(&conn);
    }
    /* the person's Stop, or a lock, a user switch or the helper's end: the app's restore tokens are revoked with it, so
     * no share starts again without the chooser after the person ended one (a program's own Close keeps them for
     * a few seconds: Chrome, OBS) */
    if (closed && cast_app[cast_idx(s)].grant[0]) csm_token_drop(&csm, cast_app[cast_idx(s)].grant);
    else if (!closed) csm_token_closed(&csm, id, ms_now());
    cast_app_clear(cast_idx(s));
    csm_end(s);
    if (was) casts_changed();
}

static void sc_create(const DMsg *m) {
    if (!m->sig || strcmp(m->sig, "a{sv}") || !m->sender) { cast_error(m, CSM_E_ARGS); return; }
    DRd r;
    dr_init(&r, m);
    CastOpts o;
    if (cast_opts(&r, &o)) { cast_error(m, CSM_E_ARGS); return; }
    CsSess *s = NULL;
    int e = csm_create(&csm, m->sender, o.session_token, &s);
    if (e) { cast_error(m, e); return; }
    if (gs_has_path(s->path)) { csm_end(s); cast_error(m, CSM_E_ARGS); return; }    /* a shortcuts session's object */
    castperm_ready();                       /* for its Start (cast_ask) */
    cast_app_clear(cast_idx(s));
    char handle[400];
    request_path(m->sender, o.token, s->id, handle, sizeof handle);
    reply_handle(m, handle);
    DBuf b;
    dw_init(&b);
    dw_u32(&b, 0);
    size_t a = dw_arr_begin(&b, 8);
    dw_struct(&b);
    dw_str(&b, "session_handle");
    dw_variant(&b, "s");
    dw_str(&b, s->path);
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_SIGNAL, .path = handle, .iface = REQ_IFACE, .member = "Response", .dest = m->sender, .sig = "ua{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
}

/* SelectSources(o, a{sv}), Start(o, s, a{sv}) and OpenPipeWireRemote(o, a{sv}): the session, the sender's, and the
 * options */
static CsSess *sc_session(const DMsg *m, const char *sig, DRd *r, CastOpts *o) {
    if (!m->sig || strcmp(m->sig, sig) || !m->sender) { cast_error(m, CSM_E_ARGS); return NULL; }
    dr_init(r, m);
    const char *path = dr_str(r, NULL);
    if (sig[1] == 's') dr_str(r, NULL);     /* Start's parent window: the chooser is the system's, over everything */
    if (r->err || cast_opts(r, o)) { cast_error(m, CSM_E_ARGS); return NULL; }
    CsSess *s = csm_find(&csm, m->sender, path);
    if (!s) cast_error(m, CSM_E_NOTFOUND);
    return s;
}

static void sc_select(const DMsg *m) {
    DRd r;
    CastOpts o;
    CsSess *s = sc_session(m, "oa{sv}", &r, &o);
    if (!s) return;
    int e = csm_select(&csm, s, o.types, o.multiple, o.cursor, o.persist);
    if (e) { cast_error(m, e); return; }
    if (csm_token_ok(o.restore)) snprintf(s->restore, sizeof s->restore, "%s", o.restore);   /* tried at Start */
    char handle[400];
    request_path(m->sender, o.token, s->id, handle, sizeof handle);
    reply_handle(m, handle);
    respond(m->sender, handle, 0);
}

static void sc_start(const DMsg *m) {
    DRd r;
    CastOpts o;
    CsSess *s = sc_session(m, "osa{sv}", &r, &o);
    if (!s) return;
    char handle[400];
    request_path(m->sender, o.token, s->id, handle, sizeof handle);
    int e = shot_busy() ? CSM_E_BUSY : csm_start(&csm, s, handle);     /* one chooser at a time (a screenshot's too) */
    if (e) { cast_error(m, e); return; }
    reply_handle(m, handle);
    if (!cast_available() || cast_away) {   /* no helper, or nobody at the session (locked, another user's turn): refused, never kept for later */
        respond(m->sender, handle, 2);
        csm_chosen(&csm, s, NULL, 0);
        return;
    }
    /* who asked: the bus answers from the socket's credentials, never the app; the chooser waits for it */
    DBuf b;
    dw_init(&b);
    dw_str(&b, m->sender);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionCredentials", .dest = "org.freedesktop.DBus", .sig = "s" };
    cast_app[cast_idx(s)].wait = cast_app[cast_idx(s)].turn = 0;        /* nothing of a request it closed before */
    cast_app[cast_idx(s)].serial = dbus_send(&conn, &h, &b);
    dw_free(&b);
    if (!cast_app[cast_idx(s)].serial) { respond(m->sender, handle, 2); csm_chosen(&csm, s, NULL, 0); }
}

static int screen_restricted(const char *app, void *u) { (void)u; return restrict_blocks(app, FW_R_NO_SCREEN); }

/* The person chose "Don't Allow" for this app: the shell says so, once in a while, with the way to change it. many: it
 * asked too often instead (insist_wait; app "" one that can't be told apart). */
static void cast_refused(const char *app, int many) {
    HBuf j = { 0 };
    hb_printf(&j, "{\"who\":");
    hb_str(&j, app);
    hb_printf(&j, "%s}", many ? ",\"many\":true" : "");
    char *json = hb_take(&j);
    if (json) hw_emit("portal-cast-refused", json);
    free(json);
}

/* The bus said which process asked, with a pidfd of it: the chooser goes up, unless the firewall or the person keeps
 * this app from the screen. The chooser names only an app LordOS verified: by its launcher's scope, or because it is the
 * very process the launcher started (sec/castperm.h: Chrome, which leaves its scope). One it can't tell is "an unknown
 * program", never the name it gives itself, and is refused while an app with "no screen capture" runs (csm_gate). The
 * first time, a program told apart is a yes or a no ("first": no list and no picture until portal_cast_allow). */
static void cast_ask(CsSess *s, unsigned pid, int pidfd) {
    int i = cast_idx(s);
    cast_app[i].serial = 0;
    if (lists_wait(&cast_app[i].wait)) {    /* again from portal_tick, with the pidfd kept meanwhile */
        cast_app[i].pid = pid;
        if (cast_app[i].pidfd1 > 0) close(cast_app[i].pidfd1 - 1);
        cast_app[i].pidfd1 = pidfd >= 0 ? fcntl(pidfd, F_DUPFD_CLOEXEC, 3) + 1 : 0;
        if (!cast_app[i].turn) cast_app[i].turn = ++turns;
        return;
    }
    char *who = cast_app[i].who;
    who[0] = 0;
    char refused[sizeof cast_app[i].who];
    int scoped, sure, known = screen_who(&pid, pidfd, who, sizeof cast_app[i].who, &scoped, &sure);
    cast_app[i].sure = sure;
    cast_app[i].pid = pid;                  /* held, so that a later "Don't Allow" reaches it (portal_cast_perm) */
    if (cast_app[i].pidfd1 > 0) close(cast_app[i].pidfd1 - 1);
    cast_app[i].pidfd1 = pidfd >= 0 ? fcntl(pidfd, F_DUPFD_CLOEXEC, 3) + 1 : 0;
    cast_app[i].first = 0;
    if (!known) who_seen(pid, cast_app[i].seen, sizeof cast_app[i].seen, cast_app[i].exe, sizeof cast_app[i].exe);
    else cast_app[i].seen[0] = cast_app[i].exe[0] = 0;
    int gate = csm_gate(known, known && restrict_blocks(who, FW_R_NO_SCREEN), !known && appid_running(screen_restricted, NULL));
    if (gate == CSM_GATE_REFUSE) {
        if (known) fprintf(stderr, "portal: %s may not share the screen (its restrictions)\n", who);
        else fprintf(stderr, "portal: an unknown program (pid %u) may not share the screen while an app with no screen capture runs\n", pid);
        respond(s->sender, s->req, 2);
        csm_chosen(&csm, s, NULL, 0);
        return;
    }
    int no = castperm_denied(who, sure, (int)pid, refused, sizeof refused);
    if (no) {
        if (no > 0) { fprintf(stderr, "portal: %s may not share the screen (the person's choice)\n", refused); cast_refused(refused, 0); }
        else fprintf(stderr, "portal: an unknown program may not share the screen: it can't be said now that it isn't one the person refused\n");
        respond(s->sender, s->req, 2);
        csm_chosen(&csm, s, NULL, 0);
        return;
    }
    cast_app[i].first = sure && castperm_get(who) == CASTPERM_ASK;
    if (cast_app[i].first) s->restore[0] = 0;       /* a permission taken back: no choice of before counts */
    char *grant = cast_app[i].grant;
    if (scoped) { memcpy(grant, who, sizeof cast_app[i].who); grant[sizeof cast_app[i].who - 1] = 0; }
    else csm_conn_key(s->sender, pid, grant, sizeof cast_app[i].grant);
    /* a restore token this same app, or this same connection of an unknown program, got for its last pick, still valid
     * (csm_token_take: seconds, once): the same sources again without the chooser; the indicator shows the share as
     * always */
    if (grant[0] && s->restore[0]) {
        CastSource src[CSM_MAX_SOURCES];
        int len = csm_token_take(&csm, grant, s->restore, ms_now(), src, (int)sizeof src);
        s->restore[0] = 0;
        int n = len > 0 && len % (int)sizeof src[0] == 0 ? len / (int)sizeof src[0] : 0;
        uint32_t kinds[CSM_MAX_SOURCES];
        for (int k = 0; k < n; k++) kinds[k] = (uint32_t)src[k].kind;
        if (n > 0 && csm_chosen(&csm, s, kinds, n) == CSM_OK) {
            s->restored = 1;
            memcpy(cast_app[i].src, src, sizeof src[0] * (size_t)n);
            cast_app[i].nsrc = n;
            fprintf(stderr, "portal: %s shares what it was given a moment ago (a restore token, no chooser)\n", known ? who : "an unknown program");
            if (cast_begin(s->id, src, n, s->cursor == CSM_CURSOR_EMBEDDED)) { respond(s->sender, s->req, 2); csm_failed(s); }
            return;
        }
    }
    CastSource only = { .kind = CAST_SRC_MONITOR };
    if (csm_whole(s, sure, castperm_whole(who), portal_cast_alone(&only.display))) {     /* the person turned the chooser off for it, in Privacy */
        uint32_t kind = (uint32_t)only.kind;
        if (csm_chosen(&csm, s, &kind, 1) == CSM_OK) {
            s->restored = s->whole = 1;
            cast_app[i].src[0] = only;
            cast_app[i].nsrc = 1;
            fprintf(stderr, "portal: %s sees the whole screen without asking (the person's choice)\n", who);
            if (cast_begin(s->id, &only, 1, s->cursor == CSM_CURSOR_EMBEDDED)) { respond(s->sender, s->req, 2); csm_failed(s); }
            return;
        }
    }
    if (shot_busy() || !csm_up(&csm, s)) {  /* another's chooser is on screen: in line, and asked who it is again then */
        if (!cast_app[i].turn) cast_app[i].turn = ++turns;
        return;
    }
    cast_app[i].turn = 0;
    const char *named = screen_named(who, sure);
    if (insist_wait(who, named, pid)) {
        fprintf(stderr, "portal: %s asked for the screen too often: cancelled\n", known ? who : "an unknown program");
        respond(s->sender, s->req, 1);
        csm_chosen(&csm, s, NULL, 0);
        return;
    }
    HBuf j = { 0 };
    hb_printf(&j, "{\"id\":%d,\"monitor\":%s,\"window\":%s,\"multiple\":%s,\"who\":", s->id, s->types & CSM_TYPE_MONITOR ? "true" : "false",
              s->types & CSM_TYPE_WINDOW ? "true" : "false", s->multiple ? "true" : "false");
    hb_str(&j, named);
    hb_printf(&j, "%s}", cast_app[i].first ? ",\"first\":true" : "");
    char *json = hb_take(&j);
    cast_app[i].asked = press_of(pid, sure);
    if (json) hw_emit("portal-cast", json);
    else { respond(s->sender, s->req, 2); csm_chosen(&csm, s, NULL, 0); }
    free(json);
}

static void sc_remote(const DMsg *m) {
    DRd r;
    CastOpts o;
    CsSess *s = sc_session(m, "oa{sv}", &r, &o);
    if (!s) return;
    if (!csm_may_remote(s)) { cast_error(m, CSM_E_STATE); return; }
    if (nrcalls >= MAX_RCALLS || !conn.unix_fds) { cast_error(m, CSM_E_FULL); return; }
    if (!++rcall_seq) ++rcall_seq;
    if (cast_remote(s->id, rcall_seq)) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "no connection to share through"); return; }
    RCall *c = &rcalls[nrcalls++];
    c->sess = s->id;
    c->req = rcall_seq;
    c->serial = m->serial;
    snprintf(c->sender, sizeof c->sender, "%s", m->sender);
}

/* Session.Close, and its version, on the session's own object */
static void sc_session_call(const DMsg *m) {
    const char *iface = m->iface ? m->iface : "", *mem = m->member;
    CsSess *s = csm_find(&csm, m->sender, m->path);
    if (!s) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such session"); return; }
    if ((!strcmp(iface, SESS_IFACE) || !iface[0]) && !strcmp(mem, "Close")) {
        took_away(s);
        cast_close(s, 0);
        dbus_reply(&conn, m, NULL, NULL);
        return;
    }
    if (!strcmp(iface, "org.freedesktop.DBus.Properties") && (!strcmp(mem, "Get") || !strcmp(mem, "GetAll"))) {
        DBuf b;
        dw_init(&b);
        if (!strcmp(mem, "Get")) {
            dw_variant(&b, "u");
            dw_u32(&b, 1);
            dbus_reply(&conn, m, "v", &b);
        } else {
            size_t a = dw_arr_begin(&b, 8);
            dw_struct(&b);
            dw_str(&b, "version");
            dw_variant(&b, "u");
            dw_u32(&b, 1);
            dw_arr_end(&b, a);
            dbus_reply(&conn, m, "a{sv}", &b);
        }
        dw_free(&b);
        return;
    }
    dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
}

static int is_session_path(const char *p) { return p && !strncmp(p, OBJ_PATH "/session/", sizeof OBJ_PATH "/session/" - 1); }

/* ScreenCast's properties: the source types only when the helper is there */
static void sc_prop(DBuf *b, const char *name) {
    uint32_t v = !strcmp(name, "AvailableSourceTypes") ? (cast_available() && conn.unix_fds ? CSM_TYPES : 0)
               : !strcmp(name, "AvailableCursorModes") ? CSM_CURSORS : SC_VERSION;
    dw_variant(b, "u");
    dw_u32(b, v);
}

void portal_cast_chosen(int id, const CastSource *src, int n) {
    CsSess *s = csm_by_id(&csm, id);
    if (!s || !chooser_up(s)) return;
    chooser_over = ms_exact();
    char req[CSM_PATH_MAX];
    snprintf(req, sizeof req, "%s", s->req);
    uint32_t kinds[CSM_MAX_SOURCES];
    if (n < 0 || cast_app[cast_idx(s)].first) n = 0;     /* nothing is chosen before the first question is answered */
    for (int i = 0; i < n && i < CSM_MAX_SOURCES; i++) kinds[i] = (uint32_t)src[i].kind;
    int e = csm_chosen(&csm, s, kinds, n);
    if (e) { respond(s->sender, req, 2); csm_chosen(&csm, s, NULL, 0); return; }
    if (n == 0) { csm_insist_cancel(&insist, cast_app[cast_idx(s)].who, cast_app[cast_idx(s)].asked, ms_now()); respond(s->sender, req, 1); return; }        /* Cancel */
    insist_picked(cast_app[cast_idx(s)].who, cast_app[cast_idx(s)].pid);
    memcpy(cast_app[cast_idx(s)].src, src, sizeof src[0] * (size_t)n);   /* for a restore token (portal_cast_streams) */
    cast_app[cast_idx(s)].nsrc = n;
    if (cast_begin(id, src, n, s->cursor == CSM_CURSOR_EMBEDDED)) { respond(s->sender, req, 2); csm_failed(s); }
}

static void cast_perm(const char *app, int no);

int portal_cast_allow(int id, int allow) {
    CsSess *s = csm_by_id(&csm, id);
    if (!s || !chooser_up(s) || !cast_app[cast_idx(s)].first) return 1;
    int i = cast_idx(s);
    int saved = !castperm_set(cast_app[i].who, allow ? CASTPERM_ALLOW : CASTPERM_DENY);
    if (!saved) fprintf(stderr, "portal: the choice about %s can't be saved: it holds until the session ends\n", cast_app[i].who);
    cast_app[i].first = 0;
    if (allow) return saved;                /* the chooser goes on in the same request */
    char req[CSM_PATH_MAX];
    snprintf(req, sizeof req, "%s", s->req);
    char app[sizeof cast_app[0].who];
    snprintf(app, sizeof app, "%s", cast_app[i].who);
    csm_chosen(&csm, s, NULL, 0);
    respond(s->sender, req, 1);
    cast_perm(app, 1);                      /* and what it shares already, under any name, ends */
    return saved;
}

/* the held process's pid, while it is still that process; 0 none */
static unsigned held_pid(int pidfd1, unsigned pid) { return pidfd1 > 0 && portal_pidfd_is(pidfd1 - 1, pid) ? pid : 0; }

void portal_cast_perm(const char *app) { if (app) cast_perm(app, castperm_get(app) == CASTPERM_DENY); }

/* Is what w shares, or asks for, the refused app's? A name says enough alone; under another name, castperm_denied. rest: that
 * couldn't be said without the packages' lists. */
static int its_no(const char *app, const char *w, int sure, int pidfd1, unsigned pid, int *rest) {
    char refused[sizeof cast_app[0].who];
    if (app && !strcmp(w, app)) return 1;
    /* the pid only while it is still the process the bus named */
    int r = castperm_denied(w, sure, (int)held_pid(pidfd1, pid), refused, sizeof refused);
    if (r < 0) *rest = 1;
    return r;
}
static uint64_t no_wait;                /* some of a "no" is left until the lists are there (portal_tick): the time to stop waiting */

/* app NULL: what was left of a "no"; the time is up: what still can't be told ends too. */
static void cast_perm(const char *app, int no) {
    int rest = 0, late = !app && ms_now() >= no_wait;
    for (int i = 0; i < CSM_MAX; i++) {
        CsSess *s = &csm.s[i];
        if (s->st == CS_FREE) continue;
        int its = no ? its_no(app, cast_app[i].who, cast_app[i].sure, cast_app[i].pidfd1, cast_app[i].pid, &rest) : !strcmp(cast_app[i].who, app);
        if (!its || (its < 0 && !late)) continue;
        if (cast_app[i].grant[0]) csm_token_drop(&csm, cast_app[i].grant);
        if (no && (s->st == CS_CHOOSING || s->st == CS_STARTING || s->st == CS_STARTED)) cast_close(s, 1);
    }
    if (no && shot.st == SH_CHOOSING) {
        int its = its_no(app, shot.who, shot.sure, shot.pidfd1, shot.pid, &rest);
        if (its > 0 || (its < 0 && late)) { respond(shot.sender, shot.handle, 2); shot_gone(1); }
    }
    if (!no) return;
    if (!rest || late) no_wait = 0;
    else if (!no_wait) { no_wait = ms_now() + LISTS_WAIT_MS; castperm_ready(); }
}

void portal_cast_streams(int id, const CastStreamInfo *info, int n) {
    CsSess *s = csm_by_id(&csm, id);
    if (!s || s->st != CS_STARTING || !up) { cast_end(id); return; }
    char req[CSM_PATH_MAX];
    snprintf(req, sizeof req, "%s", s->req);
    csm_started(s);
    DBuf b;
    dw_init(&b);
    dw_u32(&b, 0);
    size_t a = dw_arr_begin(&b, 8);
    dw_struct(&b);
    dw_str(&b, "streams");
    dw_variant(&b, "a(ua{sv})");
    size_t sa = dw_arr_begin(&b, 8);
    for (int i = 0; i < n; i++) {
        dw_struct(&b);
        dw_u32(&b, info[i].node);
        size_t pa = dw_arr_begin(&b, 8);
        if (info[i].kind == CAST_SRC_MONITOR) {     /* where a display sits; a window's place isn't the app's business */
            dw_struct(&b);
            dw_str(&b, "position");
            dw_variant(&b, "(ii)");
            dw_struct(&b);
            dw_i32(&b, info[i].x);
            dw_i32(&b, info[i].y);
        }
        dw_struct(&b);
        dw_str(&b, "size");
        dw_variant(&b, "(ii)");
        dw_struct(&b);
        dw_i32(&b, info[i].w);
        dw_i32(&b, info[i].h);
        dw_struct(&b);
        dw_str(&b, "source_type");
        dw_variant(&b, "u");
        dw_u32(&b, (uint32_t)info[i].kind);
        dw_arr_end(&b, pa);
    }
    dw_arr_end(&b, sa);
    /* a restore token when the app asked to persist: for the app LordOS verified or, when it can't tell, this very bus
     * connection; only in memory, for these very sources, seconds and once (castsm.h); never after a start that was
     * itself restored */
    int ci = cast_idx(s);
    unsigned char rnd[16];
    char tok[33];
    if (s->persist && !s->restored && cast_app[ci].grant[0] && cast_app[ci].nsrc > 0 &&
        getrandom(rnd, sizeof rnd, 0) == (ssize_t)sizeof rnd &&
        csm_token_issue(&csm, cast_app[ci].grant, id, cast_app[ci].src, (int)sizeof cast_app[ci].src[0] * cast_app[ci].nsrc, ms_now(), rnd, tok) == CSM_OK) {
        dw_struct(&b);
        dw_str(&b, "persist_mode");
        dw_variant(&b, "u");
        dw_u32(&b, 1);
        dw_struct(&b);
        dw_str(&b, "restore_token");
        dw_variant(&b, "s");
        dw_str(&b, tok);
    }
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_SIGNAL, .path = req, .iface = REQ_IFACE, .member = "Response", .dest = s->sender, .sig = "ua{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    dbus_flush(&conn);
    int i = cast_idx(s);
    if (cast_app[i].who[0]) fprintf(stderr, "portal: %s is sharing %d source%s\n", cast_app[i].who, n, n == 1 ? "" : "s");
    else fprintf(stderr, "portal: an unknown program is sharing %d source%s\n", n, n == 1 ? "" : "s");
    casts_changed();
    if (s->whole) {                         /* no chooser said it: a notice does, each time */
        HBuf j = { 0 };
        hb_printf(&j, "{\"id\":%d,\"who\":", id);
        hb_str(&j, screen_named(cast_app[i].who, cast_app[i].sure));
        hb_printf(&j, "}");
        char *json = hb_take(&j);
        if (json) hw_emit("portal-cast-whole", json);
        free(json);
    }
}

void portal_cast_failed(int id) {
    CsSess *s = csm_by_id(&csm, id);
    if (!s || s->st != CS_STARTING) return;
    respond(s->sender, s->req, 2);
    csm_failed(s);
}

void portal_cast_lost(int id) {
    CsSess *s = csm_by_id(&csm, id);
    if (s) cast_close(s, 1);
}

void portal_cast_remote(int id, uint32_t req, int fd) {
    for (int i = 0; i < nrcalls; i++)
        if (rcalls[i].sess == id && rcalls[i].req == req) { rcall_drop(i, fd); break; }
    if (fd >= 0) close(fd);
}

void portal_cast_away(int away) {
    cast_away = !!away;
    if (!away) return;
    csm_token_drop(&csm, NULL);
    /* a question or a chooser that was up isn't kept for whoever comes back */
    for (int i = 0; i < CSM_MAX; i++) if (csm.s[i].st == CS_CHOOSING || csm.s[i].st == CS_STARTING) cast_close(&csm.s[i], 1);
    if (shot.st == SH_ASKING || shot.st == SH_CHOOSING) { respond(shot.sender, shot.handle, 2); shot_gone(1); }
    while (nshot_line) { respond(shot_line[0].sender, shot_line[0].handle, 2); shot_line_drop(0); }
}

int portal_session_away(void) { return cast_away; }

void portal_cast_tokens_drop(void) { csm_token_drop(&csm, NULL); }

void portal_cast_stop(int id) {
    CsSess *s = csm_by_id(&csm, id);
    if (s && s->st == CS_STARTED) cast_close(s, 1);
}

void portal_cast_shown(int id) {
    CsSess *s = csm_by_id(&csm, id);
    if (s && s->st == CS_STARTED) cast_shown(id);
}

int portal_cast_thumb(int id, const CastSource *src) {
    /* a Screenshot request's chooser (only one chooser is ever up: shot_busy, csm_choosing) */
    if (shot.st == SH_CHOOSING && shot.id == id && !csm_choosing(&csm)) return cast_thumb(src, THUMB_W);
    CsSess *s = csm_by_id(&csm, id);
    return s && chooser_up(s) && !cast_app[cast_idx(s)].first ? cast_thumb(src, THUMB_W) : 0;
}

/* ---- org.freedesktop.portal.Screenshot (approved by the maintainer 2026-11-22) ----
 * For apps that take screenshots (Flameshot, ksnip): the same chooser as ScreenCast, always interactive whatever the app
 * asks (hw event "portal-shot", sdk/screencast.jsx): a screen, a window or an area the person drags, or Cancel; the
 * picture is painted as a share is (protected windows as the fill), written as a new PNG in the person's Screenshots folder
 * (the shell names it) and, for a Flatpak app, lent into its running view (fplend.h) so it gets exactly that file. The
 * indicator says the app took a screenshot (hw event "portal-shot-taken"). PickColor: the person clicks a point; the app
 * gets that pixel's color. The same gate as ScreenCast: an app with "no screen capture" is refused, an unknown program
 * while such an app runs. One request on screen at a time; another gets "busy", unless that one is only in line. */
#define SHOT_IFACE "org.freedesktop.portal.Screenshot"
#define SHOT_VERSION 2

static int shot_busy(void) { return shot.st == SH_CHOOSING || shot.st == SH_SAVING; }

static void shot_took_away(void) { if (shot.st == SH_CHOOSING) csm_insist_closed(&closes, closes_key(shot.pid), ms_now()); }

static void shot_gone(int tell) {
    if (tell && shot.st == SH_CHOOSING) {
        char j[32];
        snprintf(j, sizeof j, "{\"id\":%d}", shot.id);
        hw_emit("portal-shot-gone", j);
    }
    if (shot.st == SH_CHOOSING) chooser_over = ms_exact();
    if (shot.pidfd1 > 0) close(shot.pidfd1 - 1);
    memset(&shot, 0, sizeof shot);
}

static void shot_next(void);
static void shot_request(const DMsg *m, int color) {
    if (!m->sig || strcmp(m->sig, "sa{sv}") || !m->sender) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "arguments"); return; }
    DRd r;
    dr_init(&r, m);
    dr_str(&r, NULL);                       /* the parent window: the chooser is the system's, over everything */
    const char *token = opt_token(&r);      /* modal and interactive: always interactive, the person picks */
    if (r.err) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "options"); return; }
    if (shot_busy() || csm_choosing(&csm) || nshot_line == SHOT_LINE) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "another app is asking"); return; }
    /* one waiting for each program: the line's few places are for several (another connection of it: shot_line_pid) */
    int mine = shot.st == SH_ASKING && !strcmp(shot.sender, m->sender);
    for (int i = 0; i < nshot_line; i++) mine |= !strcmp(shot_line[i].sender, m->sender);
    if (mine) { dbus_error(&conn, m, "org.freedesktop.portal.Error.Failed", "one of yours is waiting"); return; }
    int k = nshot_line++;
    shot_line[k].id = ++shot_seq;
    shot_line[k].color = color;
    shot_line[k].pid = 0;
    snprintf(shot_line[k].sender, sizeof shot_line[k].sender, "%s", m->sender);
    request_path(m->sender, token, shot_seq, shot_line[k].handle, sizeof shot_line[k].handle);
    reply_handle(m, shot_line[k].handle);
    if (cast_away) { respond(m->sender, shot_line[k].handle, 2); shot_line_drop(k); return; }      /* as a share (sc_start) */
    DBuf b;
    dw_init(&b);
    dw_str(&b, m->sender);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionUnixProcessID", .dest = "org.freedesktop.DBus", .sig = "s" };
    shot_line[k].serial = shot.st == SH_FREE ? 0 : dbus_send(&conn, &h, &b);      /* next already: shot_next asks by itself */
    dw_free(&b);
    shot_next();
}
/* whose one in line is: a process has one waiting, by however many connections it asks */
static void shot_line_pid(int k, unsigned pid) {
    shot_line[k].serial = 0;
    shot_line[k].pid = pid;
    int mine = shot.st == SH_ASKING && shot.pid == pid;
    for (int i = 0; i < nshot_line; i++) mine |= i != k && shot_line[i].pid == pid;
    if (!pid || !mine) return;
    respond(shot_line[k].sender, shot_line[k].handle, 2);
    shot_line_drop(k);
}

/* The first of the line becomes the one request being answered, when there is none. */
static void shot_next(void) {
    if (shot.st != SH_FREE || !nshot_line) return;
    memset(&shot, 0, sizeof shot);
    shot.id = shot_line[0].id;
    shot.color = shot_line[0].color;
    shot.pid = shot_line[0].pid;
    shot.st = SH_ASKING;
    memcpy(shot.sender, shot_line[0].sender, sizeof shot.sender);
    memcpy(shot.handle, shot_line[0].handle, sizeof shot.handle);
    shot_line_drop(0);
    castperm_ready();                       /* for shot_ask */
    DBuf b;
    dw_init(&b);
    dw_str(&b, shot.sender);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionCredentials", .dest = "org.freedesktop.DBus", .sig = "s" };
    shot.serial = dbus_send(&conn, &h, &b);
    dw_free(&b);
    if (!shot.serial) { respond(shot.sender, shot.handle, 2); shot_gone(0); }
}

/* the bus said who asked: the chooser, unless the gate refuses (as cast_ask) */
static void shot_ask(unsigned pid, int pidfd) {
    shot.serial = 0;
    if (lists_wait(&shot.wait)) {
        shot.pid = pid;
        shot.pidfd1 = pidfd >= 0 ? fcntl(pidfd, F_DUPFD_CLOEXEC, 3) + 1 : 0;
        if (!shot.turn) shot.turn = ++turns;
        return;
    }
    int scoped, sure, known = screen_who(&pid, pidfd, shot.who, sizeof shot.who, &scoped, &sure);
    shot.pid = pid;
    shot.sure = sure;
    if (shot.pidfd1 > 0) close(shot.pidfd1 - 1);
    shot.pidfd1 = pidfd >= 0 ? fcntl(pidfd, F_DUPFD_CLOEXEC, 3) + 1 : 0;
    int gate = csm_gate(known, known && restrict_blocks(shot.who, FW_R_NO_SCREEN), !known && appid_running(screen_restricted, NULL));
    if (gate == CSM_GATE_REFUSE) {
        fprintf(stderr, "portal: %s may not take a screenshot (restrictions)\n", known ? shot.who : "an unknown program");
        respond(shot.sender, shot.handle, 2);
        shot_gone(0);
        return;
    }
    char refused[sizeof shot.who];
    int no = castperm_denied(shot.who, sure, (int)pid, refused, sizeof refused);
    if (no) {                               /* a picture of the screen is the screen */
        if (no > 0) { fprintf(stderr, "portal: %s may not take a screenshot (the person's choice)\n", refused); cast_refused(refused, 0); }
        else fprintf(stderr, "portal: an unknown program may not take a screenshot: it can't be said now that it isn't one the person refused\n");
        respond(shot.sender, shot.handle, 2);
        shot_gone(0);
        return;
    }
    if (csm_choosing(&csm)) { if (!shot.turn) shot.turn = ++turns; return; }     /* in line (as cast_ask) */
    shot.turn = 0;
    const char *named = screen_named(shot.who, sure);
    if (insist_wait(shot.who, named, pid)) {
        fprintf(stderr, "portal: %s asked for the screen too often: cancelled\n", known ? shot.who : "an unknown program");
        respond(shot.sender, shot.handle, 1);
        shot_gone(0);
        return;
    }
    HBuf j = { 0 };
    hb_printf(&j, "{\"id\":%d,\"shot\":true,\"color\":%s,\"monitor\":true,\"window\":%s,\"multiple\":false,\"who\":", shot.id,
              shot.color ? "true" : "false", shot.color ? "false" : "true");
    hb_str(&j, named);
    hb_printf(&j, "}");
    char *json = hb_take(&j);
    if (!json) { respond(shot.sender, shot.handle, 2); shot_gone(0); return; }
    shot.st = SH_CHOOSING;
    shot.asked = press_of(pid, sure);
    hw_emit("portal-shot", json);
    free(json);
}

static void shot_taken(void) {
    char seen[128] = "", exe[32] = "";
    if (!shot.who[0]) who_seen(shot.pid, seen, sizeof seen, exe, sizeof exe);
    HBuf j = { 0 };
    hb_printf(&j, "{\"who\":");
    hb_str(&j, shot.who);
    hb_printf(&j, ",\"seen\":");
    hb_str(&j, seen);
    hb_printf(&j, ",\"exe\":");
    hb_str(&j, exe);
    hb_printf(&j, ",\"color\":%s}", shot.color ? "true" : "false");
    char *json = hb_take(&j);
    if (json) hw_emit("portal-shot-taken", json);
    free(json);
}

void portal_shot_chosen(int id, const CastSource *src, const int *area, const char *path) {
    if (shot.st != SH_CHOOSING || shot.id != id || shot.color) return;
    if (!src) { csm_insist_cancel(&insist, shot.who, shot.asked, ms_now()); respond(shot.sender, shot.handle, 1); shot_gone(0); return; }
    insist_picked(shot.who, shot.pid);
    if (src->kind != CAST_SRC_MONITOR && (area || src->kind != CAST_SRC_WINDOW)) { respond(shot.sender, shot.handle, 2); shot_gone(0); return; }
    shot.st = SH_SAVING;
    if (!path || portal_shot_capture(id, src, area, path)) {
        if (shot.st == SH_SAVING && shot.id == id) { respond(shot.sender, shot.handle, 2); shot_gone(0); }
    }
}

static void uri_result(DBuf *b, const char *path) {
    dw_struct(b);
    dw_str(b, "uri");
    dw_variant(b, "s");
    uri_of(b, path);
}

void portal_shot_saved(int tag, int ok, const char *path) {
    if (shot.st != SH_SAVING || shot.id != tag) return;
    /* a Flatpak app gets exactly that file lent into its view; anyone else its real path */
    char lent[PATH_MAX + 128];
    int r = ok && path ? (held_pid(shot.pidfd1, shot.pid) ? fplend_lend(shot.pid, path, FPLEND_FILE, lent, sizeof lent) : 1) : -1;
    if (!ok || !path || r < 0) {
        if (ok) fprintf(stderr, "portal: the screenshot couldn't be given to %s\n", shot.who[0] ? shot.who : "an unknown program");
        respond(shot.sender, shot.handle, 2);
        shot_gone(0);
        return;
    }
    if (up) {
        DBuf b;
        dw_init(&b);
        dw_u32(&b, 0);
        size_t a = dw_arr_begin(&b, 8);
        uri_result(&b, r == 0 ? lent : path);
        dw_arr_end(&b, a);
        DHdr h = { .type = DBUS_SIGNAL, .path = shot.handle, .iface = REQ_IFACE, .member = "Response", .dest = shot.sender, .sig = "ua{sv}" };
        dbus_send(&conn, &h, &b);
        dw_free(&b);
        dbus_flush(&conn);
    }
    fprintf(stderr, "portal: %s took a screenshot\n", shot.who[0] ? shot.who : "an unknown program");
    shot_taken();
    shot_gone(0);
}

void portal_color_chosen(int id, const CastSource *src, int x, int y) {
    if (shot.st != SH_CHOOSING || shot.id != id || !shot.color) return;
    double rgb[3];
    if (!src) { csm_insist_cancel(&insist, shot.who, shot.asked, ms_now()); respond(shot.sender, shot.handle, 1); shot_gone(0); return; }
    insist_picked(shot.who, shot.pid);
    if (src->kind != CAST_SRC_MONITOR || portal_shot_pixel(src, x, y, rgb)) { respond(shot.sender, shot.handle, 2); shot_gone(0); return; }
    if (up) {
        DBuf b;
        dw_init(&b);
        dw_u32(&b, 0);
        size_t a = dw_arr_begin(&b, 8);
        dw_struct(&b);
        dw_str(&b, "color");
        dw_variant(&b, "(ddd)");
        dw_struct(&b);
        for (int k = 0; k < 3; k++) put_double(&b, rgb[k]);
        dw_arr_end(&b, a);
        DHdr h = { .type = DBUS_SIGNAL, .path = shot.handle, .iface = REQ_IFACE, .member = "Response", .dest = shot.sender, .sig = "ua{sv}" };
        dbus_send(&conn, &h, &b);
        dw_free(&b);
        dbus_flush(&conn);
    }
    shot_taken();
    shot_gone(0);
}

/* ---- org.freedesktop.portal.Notification (approved by the maintainer 2026-11-27, with limits; AGENTS.md) ----
 * Flatpak apps notify through this portal (they can't reach org.freedesktop.Notifications). Exactly this and nothing
 * more: AddNotification and RemoveNotification. The caller is identified only by its root-owned app-lordos-fp-<id>.scope
 * (the bus's GetConnectionUnixProcessID, appid_of_pid: "flatpak:<id>"); anyone else is refused, and so is an app with
 * the firewall's "no notifications". The notification is the same "notify" event the Notifications server sends
 * (hw/notifyd.c, sdk/hardware.jsx linuxNotify) with the verified Flatpak id, so the shell names it and draws the icon
 * of that app's own installed export: the "icon" the app sends is read past, as are every sound, category and the
 * default action's target. Title and body are plain text, cut; at most three buttons, plain labels whose action names
 * are kept here and come back only through ActionInvoked to that app's connection (the shell answers with an index,
 * never a name). Each button may carry one string target (approved by the maintainer 2026-11-28: GNOME Clocks' "Stop"):
 * at most NOTE_TARGET_MAX bytes of valid UTF-8 without control characters, else the button is dropped; it stays here,
 * is never shown or put in the shell's event, and goes back only as ActionInvoked's parameter to that same connection.
 * Ids above PNOTE_BASE in lord.notifyd are this portal's (js_hw.c). Tests: build/portal-cast-test. */
#define NOTE_IFACE "org.freedesktop.portal.Notification"
#define NOTE_VERSION 1
#define NOTE_MAX 64                 /* notifications shown at once (the oldest is forgotten past it) */
#define NOTE_PENDING 16             /* AddNotification calls waiting for the bus to say who sent them */
#define NOTE_ID_MAX 64
#define NOTE_TITLE_MAX 256
#define NOTE_BODY_MAX 2048
#define NOTE_LABEL_MAX 96
#define NOTE_BUTTONS 3
#define NOTE_TARGET_MAX 256         /* a button's target, in bytes (approved 2026-11-28) */

typedef struct {
    char id[NOTE_ID_MAX + 1], title[NOTE_TITLE_MAX + 1], body[NOTE_BODY_MAX + 1], def[NOTE_ID_MAX + 1];
    char label[NOTE_BUTTONS][NOTE_LABEL_MAX + 1], act[NOTE_BUTTONS][NOTE_ID_MAX + 1];
    char tgt[NOTE_BUTTONS][NOTE_TARGET_MAX + 1]; int has_tgt[NOTE_BUTTONS];
    int nbtn, urgency;
} PNote;
typedef struct { int used; uint32_t nid; char app[FW_APP_MAX], sender[96], id[NOTE_ID_MAX + 1], def[NOTE_ID_MAX + 1];
                 char act[NOTE_BUTTONS][NOTE_ID_MAX + 1], tgt[NOTE_BUTTONS][NOTE_TARGET_MAX + 1];
                 int has_tgt[NOTE_BUTTONS], nbtn; double at; } NoteLive;
static NoteLive notes[NOTE_MAX];
static struct { uint32_t serial; char sender[96]; PNote n; } npend[NOTE_PENDING];
static uint32_t note_seq;

/* an app's id or action name: 1..64 of [A-Za-z0-9._:-] */
static int note_word(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > NOTE_ID_MAX) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '_' || *s == ':' || *s == '-')) return 0;
    return 1;
}
/* a button's target: 0..NOTE_TARGET_MAX bytes of well-formed UTF-8 (shortest forms, no surrogates, at most
 * U+10FFFF) with no control character (C0, DEL, C1); 1 when it is one */
int portal_note_target_ok(const char *s, size_t n) {
    if (!s || n > NOTE_TARGET_MAX || strlen(s) != n) return 0;
    const unsigned char *p = (const unsigned char *)s, *e = p + n;
    while (p < e) {
        unsigned c = *p, len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
        if (!len || (size_t)(e - p) < len) return 0;
        uint32_t cp = len == 1 ? c : len == 2 ? c & 0x1f : len == 3 ? c & 0x0f : c & 0x07;
        for (unsigned i = 1; i < len; i++) { if ((p[i] & 0xc0) != 0x80) return 0; cp = cp << 6 | (p[i] & 0x3f); }
        if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return 0;
        p += len;
    }
    return 1;
}
/* plain text: control characters (but new lines in a body) become spaces, cut at max bytes on a character boundary */
static void note_text(const char *in, char *out, size_t max, int lines) {
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)(in ? in : ""); *p && o < max; p++)
        out[o++] = (*p < 0x20 && !(lines && *p == '\n')) || *p == 0x7f ? ' ' : (char)*p;
    while (o > 0 && o == max && ((unsigned char)out[o - 1] & 0xc0) == 0x80) o--;
    if (o > 0 && o == max && ((unsigned char)out[o - 1] & 0xc0) == 0xc0) o--;
    out[o] = 0;
}

/* AddNotification's arguments, strictly: id, then a{sv} with title, body, priority, default-action and buttons (each
 * a{sv} with label, action and an optional string target: a button whose target isn't a string portal_note_target_ok takes is
 * dropped); anything else is skipped by its signature. 0, or -1 (not the shape the spec gives). */
static int portal_note_parse(const DMsg *m, PNote *n) {
    memset(n, 0, sizeof *n);
    n->urgency = 1;
    if (!m->sig || strcmp(m->sig, "sa{sv}")) return -1;
    DRd r;
    dr_init(&r, m);
    const char *id = dr_str(&r, NULL);
    if (r.err || !note_word(id)) return -1;
    snprintf(n->id, sizeof n->id, "%s", id);
    size_t end = dr_arr(&r, 8);
    while (!r.err && dr_more(&r, end)) {
        dr_struct(&r);
        const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
        if (r.err || !k || !sig) return -1;
        if (!strcmp(k, "title") && !strcmp(sig, "s")) note_text(dr_str(&r, NULL), n->title, NOTE_TITLE_MAX, 0);
        else if (!strcmp(k, "body") && !strcmp(sig, "s")) note_text(dr_str(&r, NULL), n->body, NOTE_BODY_MAX, 1);
        else if (!strcmp(k, "priority") && !strcmp(sig, "s")) {
            const char *v = dr_str(&r, NULL);
            n->urgency = v && !strcmp(v, "urgent") ? 2 : v && !strcmp(v, "low") ? 0 : 1;
        } else if (!strcmp(k, "default-action") && !strcmp(sig, "s")) {
            const char *v = dr_str(&r, NULL);
            if (note_word(v)) snprintf(n->def, sizeof n->def, "%s", v);
        } else if (!strcmp(k, "buttons") && !strcmp(sig, "aa{sv}")) {
            size_t be = dr_arr(&r, 4);
            while (!r.err && dr_more(&r, be)) {
                char label[NOTE_LABEL_MAX + 1] = "", act[NOTE_ID_MAX + 1] = "", tgt[NOTE_TARGET_MAX + 1] = "";
                int has_tgt = 0, bad_tgt = 0;
                size_t de = dr_arr(&r, 8);
                while (!r.err && dr_more(&r, de)) {
                    dr_struct(&r);
                    const char *bk = dr_str(&r, NULL), *bs = dr_variant(&r);
                    if (r.err || !bk || !bs) return -1;
                    if (!strcmp(bk, "label") && !strcmp(bs, "s")) note_text(dr_str(&r, NULL), label, NOTE_LABEL_MAX, 0);
                    else if (!strcmp(bk, "action") && !strcmp(bs, "s")) { const char *v = dr_str(&r, NULL); if (note_word(v)) snprintf(act, sizeof act, "%s", v); }
                    else if (!strcmp(bk, "target")) {
                        if (strcmp(bs, "s")) { dr_skip(&r, bs); bad_tgt = 1; continue; }
                        uint32_t tn = 0;
                        const char *v = dr_str(&r, &tn);
                        if (r.err) return -1;
                        if (has_tgt || !portal_note_target_ok(v, tn)) bad_tgt = 1;
                        else { memcpy(tgt, v, tn); tgt[tn] = 0; has_tgt = 1; }
                    } else dr_skip(&r, bs);
                }
                if (label[0] && act[0] && !bad_tgt && n->nbtn < NOTE_BUTTONS) {
                    memcpy(n->label[n->nbtn], label, sizeof label);
                    memcpy(n->act[n->nbtn], act, sizeof act);
                    memcpy(n->tgt[n->nbtn], tgt, sizeof tgt);
                    n->has_tgt[n->nbtn] = has_tgt;
                    n->nbtn++;
                }
            }
        } else dr_skip(&r, sig);
    }
    return r.err ? -1 : 0;
}

static NoteLive *note_find(const char *app, const char *id) {
    for (int i = 0; i < NOTE_MAX; i++) if (notes[i].used && !strcmp(notes[i].app, app) && !strcmp(notes[i].id, id)) return &notes[i];
    return NULL;
}
static NoteLive *note_by_nid(uint32_t nid) {
    for (int i = 0; i < NOTE_MAX; i++) if (notes[i].used && notes[i].nid == nid) return &notes[i];
    return NULL;
}

/* the bus said who sent it: shown only for a Flatpak app's scope without "no notifications" */
static void note_show(const char *sender, const PNote *n, unsigned pid) {
    char app[FW_APP_MAX];
    if (!pid || appid_of_pid(pid, app, sizeof app) != 0 || strncmp(app, "flatpak:", 8) || !app[8]) {
        fprintf(stderr, "portal: a notification from a program that is no Flatpak app: not shown\n");
        return;
    }
    if (restrict_blocks(app, FW_R_NO_NOTIFICATIONS)) return;
    NoteLive *l = note_find(app, n->id);
    int replaces = l != NULL;
    if (!l) {
        int k = 0;
        for (int i = 0; i < NOTE_MAX; i++) { if (!notes[i].used) { k = i; break; } if (notes[i].at < notes[k].at) k = i; }
        l = &notes[k];
        memset(l, 0, sizeof *l);
        l->used = 1;
        l->nid = PNOTE_BASE + (++note_seq % (0x7fffffffu - PNOTE_BASE));
        snprintf(l->app, sizeof l->app, "%s", app);
        snprintf(l->id, sizeof l->id, "%s", n->id);
    }
    snprintf(l->sender, sizeof l->sender, "%s", sender);
    snprintf(l->def, sizeof l->def, "%s", n->def);
    l->nbtn = n->nbtn;
    for (int i = 0; i < NOTE_BUTTONS; i++) {
        int on = i < n->nbtn;
        snprintf(l->act[i], sizeof l->act[i], "%s", on ? n->act[i] : "");
        snprintf(l->tgt[i], sizeof l->tgt[i], "%s", on ? n->tgt[i] : "");
        l->has_tgt[i] = on && n->has_tgt[i];
    }
    l->at = (double)time(NULL);
    HBuf j = { 0 };
    hb_printf(&j, "{\"actions\":[");
    int na = 0;
    if (n->def[0]) { hb_printf(&j, "[\"default\",\"\"]"); na++; }
    for (int i = 0; i < n->nbtn; i++) {
        hb_printf(&j, "%s[\"%d\",", na++ ? "," : "", i);
        hb_str(&j, n->label[i]);
        hb_printf(&j, "]");
    }
    hb_printf(&j, "],\"id\":%u,\"replaces\":%s,\"urgency\":%d,\"timeout\":0,\"desktop\":\"\",\"portal\":true,\"app\":",
              l->nid, replaces ? "true" : "false", n->urgency);
    hb_str(&j, app + 8);                    /* its name until the shell finds the app's export */
    hb_printf(&j, ",\"flatpak\":");
    hb_str(&j, app + 8);
    hb_printf(&j, ",\"title\":");
    hb_str(&j, n->title);
    hb_printf(&j, ",\"body\":");
    hb_str(&j, n->body);
    hb_printf(&j, "}");
    char *json = hb_take(&j);
    if (json) hw_emit("notify", json);
    free(json);
}

static void note_add(const DMsg *m) {
    PNote *n = malloc(sizeof *n);
    if (!n) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.NoMemory", "memory"); return; }
    if (!m->sender || portal_note_parse(m, n)) { free(n); dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "AddNotification(sa{sv})"); return; }
    int k = -1;
    for (int i = 0; i < NOTE_PENDING && k < 0; i++) if (!npend[i].serial) k = i;
    if (k < 0) { free(n); dbus_error(&conn, m, "org.freedesktop.DBus.Error.LimitsExceeded", "too many notifications at once"); return; }
    DBuf b;
    dw_init(&b);
    dw_str(&b, m->sender);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus",
               .member = "GetConnectionUnixProcessID", .dest = "org.freedesktop.DBus", .sig = "s" };
    uint32_t s = dbus_send(&conn, &h, &b);
    dw_free(&b);
    if (s) {
        npend[k].serial = s;
        snprintf(npend[k].sender, sizeof npend[k].sender, "%s", m->sender);
        npend[k].n = *n;
    }
    free(n);
    dbus_reply(&conn, m, NULL, NULL);       /* the app goes on; it is shown, or not, once the bus says who it is */
}
/* 1 when the reply was a pending AddNotification's */
static int note_reply(const DMsg *m) {
    for (int i = 0; i < NOTE_PENDING; i++) {
        if (!npend[i].serial || npend[i].serial != m->reply_serial) continue;
        uint32_t pid = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u")) { DRd r; dr_init(&r, m); pid = dr_u32(&r); if (r.err) pid = 0; }
        npend[i].serial = 0;
        note_show(npend[i].sender, &npend[i].n, pid);
        return 1;
    }
    return 0;
}
/* RemoveNotification(id): only the connection that added it */
static void note_remove(const DMsg *m) {
    DRd r;
    dr_init(&r, m);
    const char *id = m->sig && !strcmp(m->sig, "s") ? dr_str(&r, NULL) : NULL;
    if (r.err || !m->sender || !note_word(id)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "RemoveNotification(s)"); return; }
    for (int i = 0; i < NOTE_MAX; i++) {
        if (!notes[i].used || strcmp(notes[i].sender, m->sender) || strcmp(notes[i].id, id)) continue;
        char j[48];
        snprintf(j, sizeof j, "{\"id\":%u}", notes[i].nid);
        hw_emit("notify-close", j);
        notes[i].used = 0;
    }
    dbus_reply(&conn, m, NULL, NULL);
}

void portal_note_closed(uint32_t nid) {
    NoteLive *l = note_by_nid(nid);
    if (l) l->used = 0;
}
/* the person clicked: "default" or a button's index ("0".."2"); ActionInvoked(app_id, id, action, [target]) to that
 * app's connection only (the parameter holds the button's own target, if it has one; else it is empty) */
void portal_note_action(uint32_t nid, const char *key) {
    NoteLive *l = note_by_nid(nid);
    if (!l || !key || !up) return;
    const char *act = NULL, *tgt = NULL;
    if (!strcmp(key, "default")) act = l->def[0] ? l->def : NULL;
    else if (key[0] >= '0' && key[0] < '0' + l->nbtn && !key[1]) {
        act = l->act[key[0] - '0'];
        if (l->has_tgt[key[0] - '0']) tgt = l->tgt[key[0] - '0'];
    }
    if (act) {
        DBuf b;
        dw_init(&b);
        dw_str(&b, l->app + 8);
        dw_str(&b, l->id);
        dw_str(&b, act);
        size_t a = dw_arr_begin(&b, 1);
        if (tgt) { dw_variant(&b, "s"); dw_str(&b, tgt); }
        dw_arr_end(&b, a);
        DHdr h = { .type = DBUS_SIGNAL, .path = OBJ_PATH, .iface = NOTE_IFACE, .member = "ActionInvoked", .dest = l->sender, .sig = "sssav" };
        dbus_send(&conn, &h, &b);
        dw_free(&b);
        dbus_flush(&conn);
    }
    l->used = 0;
}

/* ---- the bus: who asked, and who left ---- */
static void on_reply(const DMsg *m) {
    if (webalive_reply(m)) return;          /* a lord-web's answer to lord-server's Ping (webalive.h) */
    if (!m->sender || strcmp(m->sender, "org.freedesktop.DBus")) return;
    if (webask_reply(&conn, m)) return;
    if (writebus_reply(&conn, m)) return;      /* the uid of a `alma` command's caller (writebus.h) */
    if (handsbus_reply(&conn, m)) return;      /* the uid of an agent's caller (lordos-mcp, handsbus.h) */
    for (int i = 0; i < ngsess; i++) {
        if (gsess[i].known || gsess[i].serial != m->reply_serial) continue;
        uint32_t pid = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u")) { DRd r; dr_init(&r, m); pid = dr_u32(&r); if (r.err) pid = 0; }
        gs_pid(&gsess[i], pid);
        return;
    }
    for (int i = 0; i < CSM_MAX; i++) {
        if (csm.s[i].st != CS_CHOOSING || !cast_app[i].serial || cast_app[i].serial != m->reply_serial) continue;
        uint32_t pid = 0;
        int pidfd = -1;
        open_creds(m, &pid, &pidfd);
        cast_ask(&csm.s[i], pid, pidfd);    /* pidfd is the message's: closed with it */
        return;
    }
    if (note_reply(m)) return;
    if (shot.st == SH_ASKING && shot.serial && shot.serial == m->reply_serial) {
        uint32_t pid = 0;
        int pidfd = -1;
        open_creds(m, &pid, &pidfd);
        shot_ask(pid, pidfd);
        return;
    }
    for (int i = 0; i < nshot_line; i++) {
        if (!shot_line[i].serial || shot_line[i].serial != m->reply_serial) continue;
        uint32_t pid = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u")) { DRd r; dr_init(&r, m); pid = dr_u32(&r); if (r.err) pid = 0; }
        shot_line_pid(i, pid);
        return;
    }
    for (int i = 0; i < npicks; i++) {
        if (picks[i].pid || !picks[i].serial || picks[i].serial != m->reply_serial) continue;
        uint32_t pid = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u")) { DRd r; dr_init(&r, m); pid = dr_u32(&r); if (r.err) pid = 0; }
        picks[i].pid = pid;
        picks[i].serial = 0;
        return;
    }
    for (int i = 0; i < nopens; i++) {
        if (opens[i].shown || opens[i].serial != m->reply_serial) continue;
        uint32_t pid = 0;
        int pidfd = -1;
        open_creds(m, &pid, &pidfd);
        open_show(&opens[i], pid, pidfd);   /* pidfd is the message's: closed with it */
        return;
    }
}

/* NameOwnerChanged(name, old, new) with no new owner: that connection is gone, and so are its holds,
 * its open requests, its file dialogs, its shortcut sessions and its screen casts. A well-known name with a new
 * owner may be a lord-web that just took its name: it gets the desktop's mode (webask_appeared) */
static void on_signal(const DMsg *m) {
    if (!m->sender || strcmp(m->sender, "org.freedesktop.DBus") || !m->member || strcmp(m->member, "NameOwnerChanged")
        || !m->sig || strcmp(m->sig, "sss")) return;
    DRd r;
    dr_init(&r, m);
    const char *name = dr_str(&r, NULL);
    dr_str(&r, NULL);
    const char *now = dr_str(&r, NULL);
    if (r.err) return;
    if (name[0] != ':') { if (now[0]) webask_appeared(name); return; }
    if (now[0]) return;
    for (int i = nholds; i-- > 0;) if (!strcmp(holds[i].sender, name)) hold_drop(i);
    for (int i = nopens; i-- > 0;) if (!strcmp(opens[i].sender, name)) open_drop(i, 1);
    for (int i = npicks; i-- > 0;) if (!strcmp(picks[i].sender, name)) pick_drop(i);
    for (int i = ngsess; i-- > 0;) if (!strcmp(gsess[i].sender, name)) gsess_drop(i);
    if (shot.st != SH_FREE && !strcmp(shot.sender, name)) { shot_took_away(); shot_gone(1); }
    for (int i = nshot_line; i-- > 0;) if (!strcmp(shot_line[i].sender, name)) shot_line_drop(i);
    for (int i = 0; i < NOTE_PENDING; i++) if (npend[i].serial && !strcmp(npend[i].sender, name)) npend[i].serial = 0;
    for (int i = 0; i < NOTE_MAX; i++) if (notes[i].used && !strcmp(notes[i].sender, name)) notes[i].used = 0;   /* banners stay; no app to tell */
    int ids[CSM_MAX], n = csm_gone(&csm, name, ids, CSM_MAX);
    for (int i = 0; i < n; i++) { CsSess *s = csm_by_id(&csm, ids[i]); if (s) { took_away(s); cast_close(s, 0); } }
    csm_token_gone(&csm, name);             /* an unknown program's restore tokens were that connection's */
    webask_gone(name);
    writebus_gone(name);
    handsbus_gone(name);
}

/* Request.Close: the app no longer wants it (a dialog, an open, a hold, a shortcuts sheet or a screen cast's
 * Start); only the app that asked */
static void request_close(const DMsg *m) {
    int found = 0;
    for (int i = 0; m->sender && !found && i < npicks; i++)
        if (!strcmp(picks[i].handle, m->path) && !strcmp(picks[i].sender, m->sender)) { pick_drop(i); found = 1; }
    for (int i = 0; m->sender && !found && i < nopens; i++)
        if (!strcmp(opens[i].handle, m->path) && !strcmp(opens[i].sender, m->sender)) { open_drop(i, 1); found = 1; }
    if (m->sender && !found && shot.st != SH_FREE && !strcmp(shot.handle, m->path) && !strcmp(shot.sender, m->sender)) {
        shot_took_away();
        shot_gone(1);
        found = 1;
    }
    for (int i = nshot_line; m->sender && !found && i-- > 0;)
        if (!strcmp(shot_line[i].handle, m->path) && !strcmp(shot_line[i].sender, m->sender)) { shot_line_drop(i); found = 1; }
    for (int i = 0; m->sender && !found && i < nholds; i++)
        if (!strcmp(holds[i].handle, m->path) && !strcmp(holds[i].sender, m->sender)) { hold_drop(i); found = 1; }
    for (int i = 0; m->sender && !found && i < ngsess; i++)
        if (gsess[i].state == GSS_ASKING && !strcmp(gsess[i].req, m->path) && !strcmp(gsess[i].sender, m->sender)) {
            gs_sheet_gone(&gsess[i]);
            gsess[i].state = gs_step(gsess[i].state, GSO_CANCEL);
            found = 1;
        }
    /* a screen cast's Start: no Response, and the session stays as it was before Start */
    int was_choosing = 0;
    for (int i = 0; m->sender && i < CSM_MAX; i++)
        if (csm.s[i].st == CS_CHOOSING && !strcmp(csm.s[i].req, m->path) && !strcmp(csm.s[i].sender, m->sender)) {
            was_choosing = 1;
            took_away(&csm.s[i]);
            cast_app[i].serial = 0;
        }
    CsSess *cs = NULL;
    if (!found && csm_request_close(&csm, m->sender, m->path, &cs) == CSM_OK) {
        if (was_choosing) chooser_gone(cs->id);
        cast_end(cs->id);
        found = 1;
    }
    if (found) { dbus_reply(&conn, m, NULL, NULL); return; }
    dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such request");
}

/* the version property of each interface served here */
static int version_of(const char *iface) {
    return !strcmp(iface, IFACE) ? 2 : !strcmp(iface, FC_IFACE) || !strcmp(iface, OU_IFACE) ? 3
         : !strcmp(iface, INH_IFACE) || !strcmp(iface, GS_IFACE) ? 1 : !strcmp(iface, SC_IFACE) ? SC_VERSION
         : !strcmp(iface, SHOT_IFACE) ? SHOT_VERSION : !strcmp(iface, NOTE_IFACE) ? NOTE_VERSION : -1;
}

static int screensaver_path(const char *p) { return p && (!strcmp(p, "/ScreenSaver") || !strcmp(p, "/org/freedesktop/ScreenSaver")); }

static void handle(const DMsg *m) {
    if ((m->type == DBUS_RETURN || m->type == DBUS_ERROR) && m->reply_serial) { on_reply(m); return; }
    if (m->type == DBUS_SIGNAL) { on_signal(m); return; }
    if (m->type != DBUS_CALL || !m->member) return;
    const char *iface = m->iface ? m->iface : "", *mem = m->member;
    if (!strcmp(iface, "org.freedesktop.DBus.Peer") || (!iface[0] && !strcmp(mem, "Ping"))) {
        if (!strcmp(mem, "Ping")) dbus_reply(&conn, m, NULL, NULL);
        else {
            DBuf b;
            dw_init(&b);
            char id[64] = "";
            FILE *f = fopen("/etc/machine-id", "r");
            if (f) { if (!fgets(id, sizeof id, f)) id[0] = 0; fclose(f); }
            id[strcspn(id, "\n")] = 0;
            dw_str(&b, id);
            dbus_reply(&conn, m, "s", &b);
            dw_free(&b);
        }
        return;
    }
    /* web apps' permission questions (webask.c) */
    /* the services that share this connection answer only calls addressed to their own name: a call routed to another
     * name the connection owns (org.freedesktop.portal.Desktop, which a Flatpak's proxy lets through) never reaches them */
    if (m->path && !strcmp(m->path, WEBASK_PATH)) {
        if (!m->dest || strcmp(m->dest, WEBASK_NAME)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
        webask_call(&conn, m);
        return;
    }
    /* ✨ AI Writing for the `alma` command (writebus.h) */
    if (m->path && !strcmp(m->path, ALMA_BUS_PATH)) {
        if (!m->dest || strcmp(m->dest, ALMA_BUS_NAME)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
        writebus_call(&conn, m);
        return;
    }
    /* Hands: an AI agent using the desktop through lordos-mcp (handsbus.h, docs/HANDS.md) */
    if (m->path && !strcmp(m->path, HANDS_BUS_PATH)) {
        if (!m->dest || strcmp(m->dest, HANDS_BUS_NAME)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
        handsbus_call(&conn, m);
        return;
    }
    if (only_web) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
    /* FileManager1: only on its own path and name */
    if (m->path && !strcmp(m->path, FM_PATH)) {
        if (!fm_up || !m->dest || strcmp(m->dest, FM_NAME)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
        if (!strcmp(mem, "Introspect")) {
            DBuf b;
            dw_init(&b);
            dw_str(&b, fm_xml);
            dbus_reply(&conn, m, "s", &b);
            dw_free(&b);
        } else if (!strcmp(iface, FM_IFACE) && !strcmp(mem, "ShowFolders")) fm_call(m, 1);
        else if (!strcmp(iface, FM_IFACE) && (!strcmp(mem, "ShowItems") || !strcmp(mem, "ShowItemProperties"))) fm_call(m, 0);
        else dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
        return;
    }
    if (!strcmp(mem, "Introspect")) {
        DBuf b;
        dw_init(&b);
        dw_str(&b, m->path && !strcmp(m->path, OBJ_PATH) ? introspect_xml : screensaver_path(m->path) ? ss_xml
                   : "<node><node name=\"org\"/></node>");
        dbus_reply(&conn, m, "s", &b);
        dw_free(&b);
        return;
    }
    if (!strcmp(iface, REQ_IFACE) && !strcmp(mem, "Close") && m->path) { request_close(m); return; }
    if (!strcmp(iface, SES_IFACE) && !strcmp(mem, "Close") && gs_session_path(m->path) && gs_close(m)) return;
    if (screensaver_path(m->path)) { screensaver(m); return; }
    if (is_session_path(m->path)) { sc_session_call(m); return; }
    if (!m->path || strcmp(m->path, OBJ_PATH)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no existe"); return; }
    if (!strcmp(iface, "org.freedesktop.DBus.Properties")) {
        DRd r;
        dr_init(&r, m);
        const char *pi = dr_str(&r, NULL);
        int version = r.err ? -1 : version_of(pi);
        if (version < 0) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownInterface", "interfaz"); return; }
        DBuf b;
        dw_init(&b);
        int sc = !strcmp(pi, SC_IFACE);
        if (!strcmp(mem, "Get")) {
            const char *prop = dr_str(&r, NULL);
            int known = !r.err && (!strcmp(prop, "version") || (sc && (!strcmp(prop, "AvailableSourceTypes") || !strcmp(prop, "AvailableCursorModes"))));
            if (!known) { dw_free(&b); dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownProperty", "propiedad"); return; }
            if (sc) sc_prop(&b, prop);
            else { dw_variant(&b, "u"); dw_u32(&b, (uint32_t)version); }
            dbus_reply(&conn, m, "v", &b);
        } else if (!strcmp(mem, "GetAll")) {
            static const char *const sc_props[] = { "version", "AvailableSourceTypes", "AvailableCursorModes" };
            size_t a = dw_arr_begin(&b, 8);
            for (int k = 0; k < (sc ? 3 : 1); k++) {
                dw_struct(&b);
                dw_str(&b, sc_props[k]);
                if (sc) sc_prop(&b, sc_props[k]);
                else { dw_variant(&b, "u"); dw_u32(&b, (uint32_t)version); }
            }
            dw_arr_end(&b, a);
            dbus_reply(&conn, m, "a{sv}", &b);
        } else dbus_error(&conn, m, "org.freedesktop.DBus.Error.PropertyReadOnly", "read-only");
        dw_free(&b);
        return;
    }
    if (!strcmp(iface, FC_IFACE) && !strcmp(mem, "OpenFile")) { file_chooser(m, "open"); return; }
    if (!strcmp(iface, FC_IFACE) && !strcmp(mem, "SaveFile")) { file_chooser(m, "save"); return; }
    if (!strcmp(iface, OU_IFACE) && !strcmp(mem, "OpenURI")) { open_call(m, 0, 0); return; }
    if (!strcmp(iface, OU_IFACE) && !strcmp(mem, "OpenFile")) { open_call(m, 1, 0); return; }
    if (!strcmp(iface, OU_IFACE) && !strcmp(mem, "OpenDirectory")) { open_call(m, 1, 1); return; }
    if (!strcmp(iface, INH_IFACE) && !strcmp(mem, "Inhibit")) { inhibit(m); return; }
    if (!strcmp(iface, GS_IFACE) && !strcmp(mem, "CreateSession")) { gs_create(m); return; }
    if (!strcmp(iface, GS_IFACE) && !strcmp(mem, "BindShortcuts")) { gs_bind(m); return; }
    if (!strcmp(iface, GS_IFACE) && !strcmp(mem, "ListShortcuts")) { gs_list(m); return; }
    if (!strcmp(iface, SC_IFACE) && !strcmp(mem, "CreateSession")) { sc_create(m); return; }
    if (!strcmp(iface, SC_IFACE) && !strcmp(mem, "SelectSources")) { sc_select(m); return; }
    if (!strcmp(iface, SC_IFACE) && !strcmp(mem, "Start")) { sc_start(m); return; }
    if (!strcmp(iface, SC_IFACE) && !strcmp(mem, "OpenPipeWireRemote")) { sc_remote(m); return; }
    if (!strcmp(iface, SHOT_IFACE) && !strcmp(mem, "Screenshot")) { shot_request(m, 0); return; }
    if (!strcmp(iface, SHOT_IFACE) && !strcmp(mem, "PickColor")) { shot_request(m, 1); return; }
    if (!strcmp(iface, NOTE_IFACE) && !strcmp(mem, "AddNotification")) { note_add(m); return; }
    if (!strcmp(iface, NOTE_IFACE) && !strcmp(mem, "RemoveNotification")) { note_remove(m); return; }
    if (!strcmp(iface, IFACE) || !iface[0]) {
        if (!strcmp(mem, "ReadAll") && m->sig && !strcmp(m->sig, "as")) { read_all(m); return; }
        if (!strcmp(mem, "Read") && m->sig && !strcmp(m->sig, "ss")) { read_one(m, 1); return; }
        if (!strcmp(mem, "ReadOne") && m->sig && !strcmp(m->sig, "ss")) { read_one(m, 0); return; }
    }
    dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
}

/* RequestName at startup: 1 if the name is ours (1 new owner, 4 it was already ours) */
static int own_name(const char *name) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, name);
    dw_u32(&b, 4);                          /* DBUS_NAME_FLAG_DO_NOT_QUEUE */
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "RequestName",
               .dest = "org.freedesktop.DBus", .sig = "su" };
    uint32_t s = dbus_send(&conn, &h, &b);
    dw_free(&b);
    DMsg m;
    int ok = s && dbus_wait_reply(&conn, s, &m, 2000) == 1;
    uint32_t res = 0;
    if (ok) { DRd r; dr_init(&r, &m); res = dr_u32(&r); }
    if (s) dbus_msg_free(&m);
    return ok && (res == 1 || res == 4);
}

int portal_start(void) {
    /* apps launched by this session (GTK 3) read GSettings from the keyfile that portal_set writes */
    if (!getenv("GSETTINGS_BACKEND")) setenv("GSETTINGS_BACKEND", "keyfile", 1);
    fonts_pick();                           /* right from the first ReadAll, before the theme's portal_set */
    int fd = dbus_connect_session();
    /* with fds: OpenFile and OpenDirectory hand the file over as one */
    if (fd < 0 || dbus_open_fds(&conn, fd, 2000)) { if (fd >= 0) dbus_close(&conn); return -1; }
    int web = own_name(WEBASK_NAME);
    int writing = own_name(ALMA_BUS_NAME);
    int hands = own_name(HANDS_BUS_NAME);
    if (!own_name(BUS_NAME)) {
        fprintf(stderr, "portal: %s is already served by another program (xdg-desktop-portal); not serving Settings\n", BUS_NAME);
        if (!web) { dbus_close(&conn); return -1; }
        only_web = 1;                       /* web apps still ask their questions here */
    }
    int ss = !only_web && own_name(SS_NAME);
    fm_up = !only_web && own_name(FM_NAME);
    gs_load();
    /* the connections that leave the bus: their holds and requests go with them */
    DBuf b;
    dw_init(&b);
    dw_str(&b, "type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged'");
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "AddMatch",
               .dest = "org.freedesktop.DBus", .sig = "s" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
    up = 1;
    csm_init(&csm);
    webask_attach(&conn);                   /* lord-server's own calls to web apps (Show) */
    webalive_attach(&conn);                 /* and their Ping: a lord-web that stopped answering is started again */
    if (!only_web)
        fprintf(stderr, "portal: Settings, FileChooser, OpenURI, Inhibit, GlobalShortcuts, ScreenCast, Screenshot and Notification on the session bus%s%s\n",
                ss ? ", and " SS_NAME : " (" SS_NAME " is another program's)", fm_up ? ", and " FM_NAME : "");
    if (!only_web && !fm_up) fprintf(stderr, "portal: %s is another program's: Show in folder goes there\n", FM_NAME);
    if (!web) fprintf(stderr, "portal: %s is another program's: web apps can't ask for permissions\n", WEBASK_NAME);
    if (!writing) fprintf(stderr, "portal: %s is another program's: the alma command can't write here\n", ALMA_BUS_NAME);
    if (!hands) fprintf(stderr, "portal: %s is another program's: no agent can use this desktop (Hands)\n", HANDS_BUS_NAME);
    return 0;
}

int portal_fd(void) { return up ? conn.fd : -1; }
int portal_wants_write(void) { return up && dbus_pending_out(&conn); }

void portal_dispatch(void) {
    if (!up) return;
    DMsg m;
    int r;
    while ((r = dbus_next(&conn, &m)) == 1) { handle(&m); dbus_msg_free(&m); }
    if (r < 0 || dbus_flush(&conn) < 0) {
        fprintf(stderr, "portal: the session bus went away\n");
        dbus_close(&conn);
        up = 0;
        nholds = 0;                         /* nobody can let them go any more */
        webask_lost();
        webalive_lost();
        writebus_lost();
        handsbus_lost();
        while (nopens) open_drop(nopens - 1, 1);
        while (ngsess) gsess_drop(ngsess - 1);  /* no app can get a shortcut any more */
        nheld = 0;
        for (int i = 0; i < CSM_MAX; i++) if (csm.s[i].st != CS_FREE) cast_close(&csm.s[i], 0);
        csm_token_drop(&csm, NULL);         /* another bus gives the same unique names again */
        nrcalls = nshot_line = 0;
        no_wait = 0;
        if (shot.st == SH_ASKING || shot.st == SH_CHOOSING) shot_gone(1);
    }
}

/* What waited for the packages' lists (lists_wait), once they are there, or for another's chooser to go: first come, first. */
static int sweeping;                    /* a program with the whole screen went, maybe: looked at once the lists are there */
static int in_line(int i) { return csm.s[i].st == CS_CHOOSING && cast_app[i].turn; }
static int shot_waits(void) { return shot.st == SH_ASKING && shot.turn; }
static int chooser_free(void) { return !shot_busy() && !csm_choosing(&csm); }
void portal_tick(void) {
    sweeping = castperm_sweep();
    if (!up) return;
    if (no_wait && (castperm_ready() || ms_now() >= no_wait)) cast_perm(NULL, 1);
    for (uint64_t last = 0;;) {
        uint64_t t = shot_waits() && shot.turn > last ? shot.turn : UINT64_MAX;
        int at = -1;
        for (int i = 0; i < CSM_MAX; i++) if (in_line(i) && cast_app[i].turn > last && cast_app[i].turn < t) { t = cast_app[i].turn; at = i; }
        if (t == UINT64_MAX) break;
        last = t;
        if (at < 0) {
            if (!shot.wait && !chooser_free()) continue;
            int fd = shot.pidfd1 > 0 ? shot.pidfd1 - 1 : -1;
            shot.pidfd1 = 0;
            shot_ask(shot.pid, fd);
            if (fd >= 0) close(fd);
        } else {
            if (!cast_app[at].wait && !chooser_free()) continue;
            int fd = cast_app[at].pidfd1 > 0 ? fcntl(cast_app[at].pidfd1 - 1, F_DUPFD_CLOEXEC, 3) : -1;
            cast_ask(&csm.s[at], cast_app[at].pid, fd);
            if (fd >= 0) close(fd);
        }
    }
    shot_next();
}
static double line_timeout(void);
double portal_timeout(void) {
    double sw = sweeping == 1 ? LISTS_LOOK_MS : sweeping ? 1000 : -1, t = up ? line_timeout() : -1;
    return sw < 0 ? t : t < 0 || sw < t ? sw : t;
}
static double line_timeout(void) {
    int line = nshot_line > 0 || shot_waits();
    if (no_wait || (shot_waits() && shot.wait)) return LISTS_LOOK_MS;
    for (int i = 0; i < CSM_MAX; i++) if (in_line(i)) { if (cast_app[i].wait) return LISTS_LOOK_MS; line = 1; }
    return line ? LINE_LOOK_MS : -1;
}

static void changed(int i) {
    if (!up) return;
    DBuf b;
    dw_init(&b);
    dw_str(&b, keys[i].ns);
    dw_str(&b, keys[i].key);
    put_variant(&b, i);
    dbus_signal(&conn, OBJ_PATH, IFACE, "SettingChanged", "ssv", &b);
    dw_free(&b);
}

/* ---- ~/.config/glib-2.0/settings/keyfile: [group] key=value (GVariant text) ----
 * Only our keys are replaced and whatever the apps saved is kept. */
static void keyfile_set(char **buf, const char *group, const char *key, const char *val) {
    char head[96], line[256];
    snprintf(head, sizeof head, "[%s]", group);
    snprintf(line, sizeof line, "%s=%s\n", key, val);
    char *b = *buf;
    size_t n = strlen(b);
    char *g = NULL;
    for (char *p = b; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
        if (!strncmp(p, head, strlen(head)) && (p[strlen(head)] == '\n' || !p[strlen(head)])) { g = p; break; }
    char *out = malloc(n + strlen(head) + strlen(line) + 4);
    if (!out) return;
    if (!g) {                                   /* new group at the end */
        sprintf(out, "%s%s%s\n%s", b, n && b[n - 1] != '\n' ? "\n" : "", head, line);
    } else {
        char *body = strchr(g, '\n');
        body = body ? body + 1 : g + strlen(g);
        char *end = body;                       /* up to the next group */
        while (*end && *end != '[') { char *nl = strchr(end, '\n'); end = nl ? nl + 1 : end + strlen(end); }
        size_t kl = strlen(key);
        char *k = NULL;
        for (char *p = body; p < end; ) {
            char *nl = strchr(p, '\n');
            if (!strncmp(p, key, kl) && p[kl] == '=') { k = p; break; }
            p = nl ? nl + 1 : end;
        }
        if (k) {
            char *nl = strchr(k, '\n');
            char *after = nl ? nl + 1 : k + strlen(k);
            sprintf(out, "%.*s%s%s", (int)(k - b), b, line, after);
        } else sprintf(out, "%.*s%s%s", (int)(body - b), b, line, body);
    }
    free(b);
    *buf = out;
}

/* the edit, on bgsave's worker (portal_set runs on the interface's thread, and under disk IO the read, the write and
 * the rename held it 120–480 ms, QA ws174): data is "group\tkey\tvalue\n" lines, applied over the file's text */
static void keyfile_dirs(const char *dst) {
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", dst);
    const char *home = getenv("HOME");
    size_t hl = home ? strlen(home) : 0;
    if (!hl || strncmp(dir, home, hl) || dir[hl] != '/') return;
    for (char *p = dir + hl + 1; (p = strchr(p, '/')); p++) { *p = 0; mkdir(dir, 0700); *p = '/'; }
}

static char *keyfile_edit(const char *dst, const char *old, size_t oldlen, const char *data, size_t len, size_t *outlen) {
    keyfile_dirs(dst);
    char *buf = malloc(oldlen + 1), *in = malloc(len + 1);
    if (!buf || !in) { free(buf); free(in); return NULL; }
    memcpy(buf, old, oldlen);
    buf[oldlen] = 0;
    memcpy(in, data, len);
    in[len] = 0;
    for (char *line = in, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *key = strchr(line, '\t'), *val = key ? strchr(key + 1, '\t') : NULL;
        if (!val) continue;
        *key++ = 0;
        *val++ = 0;
        keyfile_set(&buf, line, key, val);
    }
    free(in);
    *outlen = strlen(buf);
    return buf;
}

static void kf_add(char *out, size_t n, const char *group, const char *key, const char *val) {
    size_t l = strlen(out);
    if (strpbrk(val, "\t\n") || l >= n) return;            /* the names are ours; a tab or a newline is never one */
    snprintf(out + l, n - l, "%s\t%s\t%s\n", group, key, val);
}

static void keyfile_write(void) {
    const char *home = getenv("HOME");
    if (!home) return;
    char path[600], tmp[620];
    snprintf(path, sizeof path, "%s/.config/glib-2.0/settings/keyfile", home);
    snprintf(tmp, sizeof tmp, "%s/.config/glib-2.0/settings/.keyfile-lordos", home);
    static const char I[] = "org/gnome/desktop/interface";
    char kf[2048] = "", v[96];
    snprintf(v, sizeof v, "'%s'", gtk_theme);
    kf_add(kf, sizeof kf, I, "gtk-theme", v);
    kf_add(kf, sizeof kf, I, "color-scheme", dark ? "'prefer-dark'" : "'default'");
    snprintf(v, sizeof v, "'%s'", acc_name);
    kf_add(kf, sizeof kf, I, "accent-color", v);
    snprintf(v, sizeof v, "'%s'", buttons);
    kf_add(kf, sizeof kf, "org/gnome/desktop/wm/preferences", "button-layout", v);
    /* the text keys too: Debian's schema default, 'Adwaita Sans 11', isn't installed either */
    snprintf(v, sizeof v, "'%s'", font_ui);
    kf_add(kf, sizeof kf, I, "font-name", v);
    kf_add(kf, sizeof kf, I, "document-font-name", v);
    snprintf(v, sizeof v, "'%s'", font_mono);
    kf_add(kf, sizeof kf, I, "monospace-font-name", v);
    kf_add(kf, sizeof kf, I, "font-antialiasing", "'" FONT_AA "'");
    kf_add(kf, sizeof kf, I, "font-hinting", "'" FONT_HINT "'");
    kf_add(kf, sizeof kf, I, "font-rgba-order", "'" FONT_RGBA "'");
    kf_add(kf, sizeof kf, I, "text-scaling-factor", "1.0");
    kf_add(kf, sizeof kf, I, "icon-theme", "'" ICON_THEME "'");
    /* every key each time: a newer edit queued over an older one replaces it whole (bgsave.h) */
    if (bgsave_edit(path, tmp, keyfile_edit, kf, strlen(kf), 0))
        fprintf(stderr, "lord-server: %s not saved: %s\n", path, strerror(errno));
}

/* GTK 4's user style sheet with LordOS's window buttons (gtktheme.h, GTK4_CSS_MARK): on bgsave's worker, the file's
 * current text decides (no link followed); NULL leaves it as it is. bgsave hands over "" both for no file and for one
 * it didn't read (a link, a FIFO, one too big or not readable): what is there now must be nothing, or the regular file
 * of the size read (gtk4_css_may_replace), or a person's file would be replaced by the rename. */
static char *gtk4css_edit(const char *dst, const char *old, size_t oldlen, const char *data, size_t len, size_t *outlen) {
    if (!gtk4_css_should_write(old, oldlen, data, len)) return NULL;
    struct stat st;
    int exists = !lstat(dst, &st);
    if (!exists && errno != ENOENT) return NULL;        /* can't tell (the folder is a file, no access): left alone */
    if (!gtk4_css_may_replace(exists, exists && S_ISREG(st.st_mode), exists ? (long long)st.st_size : 0, oldlen)) return NULL;
    keyfile_dirs(dst);
    char *buf = malloc(len + 1);
    if (!buf) return NULL;
    memcpy(buf, data, len);
    buf[len] = 0;
    *outlen = len;
    return buf;
}

static void gtk4css_write(int style) {
    const char *home = getenv("HOME");
    if (!home) return;
    char path[600], tmp[620], text[512];
    snprintf(path, sizeof path, "%s/.config/gtk-4.0/gtk.css", home);
    /* a new name each time (mkstemp, 0600) next to it: nothing of someone else's is opened if the folder is a link */
    snprintf(tmp, sizeof tmp, "%s/.config/gtk-4.0/.gtk.css-lordos.XXXXXX", home);
    const char *sheet = gtk4_css_sheet(style);
    struct stat st;
    gtk4_css_text(text, sizeof text, sheet, !stat(sheet, &st) && S_ISREG(st.st_mode));
    if (bgsave_edit(path, tmp, gtk4css_edit, text, strlen(text), BGS_UNIQUE))
        fprintf(stderr, "lord-server: %s not saved: %s\n", path, strerror(errno));
}

static int theme_installed(const char *name) {
    char p[256];
    struct stat st;
    if (gtk_theme_flat_name(name)) {        /* only the copy the lordos package installs (gtktheme.h) */
        snprintf(p, sizeof p, "/usr/share/themes/%s/gtk-3.0/gtk.css", name);
        if (stat(p, &st)) return 0;
        snprintf(p, sizeof p, "/usr/share/themes/%s/index.theme", name);
        int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) return 0;
        char text[GTK_THEME_INDEX_MAX + 1];
        ssize_t n = read(fd, text, GTK_THEME_INDEX_MAX);
        close(fd);
        if (n <= 0) return 0;
        text[n] = 0;
        return gtk_theme_ours(text, name);
    }
    snprintf(p, sizeof p, "/usr/share/themes/%s/gtk-3.0/gtk.css", name);
    if (!stat(p, &st)) return 1;
    const char *home = getenv("HOME");
    if (!home) return 0;
    snprintf(p, sizeof p, "%s/.local/share/themes/%s/gtk-3.0/gtk.css", home, name);
    return !stat(p, &st);
}

/* Inter and JetBrains Mono when fontconfig can see them (LORDOS_FONT_DIR), otherwise fontconfig's own sans and
 * monospace at the same size. 1 when that changed (the package was installed or removed during the session). */
static int fonts_pick(void) {
    struct stat st;
    char ui[64], mono[64];
    snprintf(ui, sizeof ui, "%s " FONT_SIZE, stat(LORDOS_FONT_DIR "/Inter-Regular.ttf", &st) ? "Sans" : "Inter");
    snprintf(mono, sizeof mono, "%s " FONT_SIZE,
             stat(LORDOS_FONT_DIR "/JetBrainsMono-Regular.ttf", &st) ? "Monospace" : "JetBrains Mono");
    int diff = strcmp(ui, font_ui) || strcmp(mono, font_mono);
    snprintf(font_ui, sizeof font_ui, "%s", ui);
    snprintf(font_mono, sizeof font_mono, "%s", mono);
    return diff;
}

void portal_gtk_values(const char **theme, const char **button_layout, const char **font, const char **icons) {
    *theme = gtk_theme;
    *button_layout = buttons;
    *font = font_ui;
    *icons = ICON_THEME;
}

void portal_set(int is_dark, const double rgb[3], const char *accent_name, const char *button_layout, const char *button_style) {
    int old_dark = dark;
    double old[3] = { acc[0], acc[1], acc[2] };
    char old_name[16], old_buttons[64], old_theme[64];
    snprintf(old_name, sizeof old_name, "%s", acc_name);
    snprintf(old_buttons, sizeof old_buttons, "%s", buttons);
    snprintf(old_theme, sizeof old_theme, "%s", gtk_theme);
    dark = !!is_dark;
    for (int i = 0; i < 3; i++) acc[i] = rgb[i] < 0 ? 0 : rgb[i] > 1 ? 1 : rgb[i];
    if (accent_name) snprintf(acc_name, sizeof acc_name, "%s", accent_name);
    if (button_layout) snprintf(buttons, sizeof buttons, "%s", button_layout);
    /* GTK 3: our own theme for the style's button look if installed (assets/gtk), else LordOS(-dark), else Adwaita;
     * button_style only selects one of gtktheme.h's fixed names */
    snprintf(gtk_theme, sizeof gtk_theme, "%s", gtk_theme_pick(dark, gtk_button_style(button_style), theme_installed));
    if (old_dark != dark) { changed(0); changed(3); }
    if (memcmp(old, acc, sizeof old)) changed(1);
    if (strcmp(old_name, acc_name)) changed(4);
    if (strcmp(old_theme, gtk_theme)) changed(5);
    if (strcmp(old_buttons, buttons)) changed(6);
    int fonts = fonts_pick();
    if (fonts) { changed(K_FONT); changed(K_DOCFONT); changed(K_MONOFONT); }
    if (up) dbus_flush(&conn);
    static int written;
    if (!written || fonts || old_dark != dark || strcmp(old_name, acc_name) || strcmp(old_theme, gtk_theme) || strcmp(old_buttons, buttons)) {
        written = 1;
        keyfile_write();
    }
    /* GTK 4's user style sheet follows the look of the style's buttons (round or flat), not the mode: the sheet's
     * colors follow the app's own */
    static int css_style = -1;
    int style = gtk_button_style(button_style);
    if (style != css_style) { css_style = style; gtk4css_write(style); }
}
