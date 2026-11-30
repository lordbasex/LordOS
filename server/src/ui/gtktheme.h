/* gtktheme.h — which GTK theme the settings portal names (gtk-theme, ui/portal.c), from the mode and the look of the
 * running style's window buttons. Pure, header-only, tested by build/gtktheme-test.
 *
 * Each desktop style declares the look of its title-bar buttons in its tokens (gtkButtonStyle, sdk/windowbuttons.js
 * gtkButtonStyle): "round" (Flow's traffic lights, Luna's rounded squares: the LordOS / LordOS-dark theme) or "flat"
 * (Classic's and Workspaces' plain glyphs on a transparent bar: Flat / Flat-dark, assets/gtk). The value
 * that comes from JS is only compared against this list: what reaches a path (theme_installed) and GSettings is always
 * one of the static names below, never the string JS sent. Anything else is "round".
 *
 * The side of the buttons is not chosen here: it is the button-layout (gtkButtonLayout), and both looks work on
 * either side. When the chosen theme isn't installed: LordOS(-dark), then GTK's own Adwaita(-dark).
 *
 * "Flat" is a name another package could ship too, so the flat themes count only as the copies the lordos package puts in
 * /usr/share/themes: their index.theme carries the line "X-LordOS-Theme=<name>" (gtk_theme_ours; portal.c reads at most
 * GTK_THEME_INDEX_MAX bytes of it). A Flat theme without that line, or one only in a home folder, is not picked. */
#ifndef LORD_UI_GTKTHEME_H
#define LORD_UI_GTKTHEME_H

#include <string.h>

enum { GTK_BTN_ROUND = 0, GTK_BTN_FLAT = 1 };

/* the look named by s (NULL, empty or unknown: round) */
static inline int gtk_button_style(const char *s) {
    if (s && !strcmp(s, "flat")) return GTK_BTN_FLAT;
    return GTK_BTN_ROUND;
}

#define GTK_THEME_INDEX_MAX 2048

static inline int gtk_theme_flat_name(const char *name) {
    return !strcmp(name, "Flat") || !strcmp(name, "Flat-dark");
}

/* 1 when index.theme's text (NUL-terminated) has the lordos package's line for that theme, on a line of its own */
static inline int gtk_theme_ours(const char *text, const char *name) {
    static const char key[] = "X-LordOS-Theme=";
    size_t kn = sizeof key - 1, nn = strlen(name);
    for (const char *p = text; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) {
        if (strncmp(p, key, kn) || strncmp(p + kn, name, nn)) continue;
        char e = p[kn + nn];
        if (e == '\n' || e == '\r' || e == 0) return 1;
    }
    return 0;
}

/* the theme to name: installed(name) says whether /usr/share/themes/<name> (or the user's) has a gtk-3.0/gtk.css, and
 * for the flat ones whether it is the lordos package's (gtk_theme_ours) */
static inline const char *gtk_theme_pick(int dark, int style, int (*installed)(const char *)) {
    const char *base = dark ? "LordOS-dark" : "LordOS";
    if (style == GTK_BTN_FLAT) {
        const char *flat = dark ? "Flat-dark" : "Flat";
        if (installed(flat)) return flat;
    }
    if (installed(base)) return base;
    return dark ? "Adwaita-dark" : "Adwaita";
}

#endif
