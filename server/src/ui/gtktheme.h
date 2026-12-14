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

#include <stdio.h>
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

/* GTK 4's user style sheet, ~/.config/gtk-4.0/gtk.css (0.8.10). libadwaita apps (GNOME Web, Calculator, Files…)
 * ignore gtk-theme and draw Adwaita's grey round window buttons; the user style sheet is the one style every GTK 4 app,
 * libadwaita or not, loads over its own (GTK_STYLE_PROVIDER_PRIORITY_USER). LordOS keeps a file there that only imports
 * the window-controls style of the running look from the lordos package's themes (assets/gtk/<theme>/gtk-4.0/
 * windowcontrols.css): LordOS's traffic lights (round) or the flat buttons (flat). CSS is data: no code runs in the app.
 *
 * The file is LordOS's only while its first line is GTK4_CSS_MARK. A file that doesn't start with it (the person's own
 * style, or a comment they put there to keep LordOS out) is never changed; a missing or empty one is created. The
 * import names one of the fixed paths below, never a string from JS. */
#define GTK4_CSS_MARK "/* LordOS: this file is written by LordOS while this line is first."
#define GTK4_CSS_HEAD GTK4_CSS_MARK " To keep a GTK 4 style of your own, replace it:\n" \
    " * a file that doesn't start with this line is left alone. It gives GTK 4 and libadwaita apps LordOS's window buttons. */\n"
#define GTK4_CSS_ROUND "/usr/share/themes/LordOS/gtk-4.0/windowcontrols.css"
#define GTK4_CSS_FLAT "/usr/share/themes/Flat/gtk-4.0/windowcontrols.css"

/* the window-controls sheet for a look (GTK_BTN_*) */
static inline const char *gtk4_css_sheet(int style) { return style == GTK_BTN_FLAT ? GTK4_CSS_FLAT : GTK4_CSS_ROUND; }

/* the file's text: the import of sheet, or the header alone when the sheet isn't installed (have 0), so the next
 * session can still fill it in */
static inline void gtk4_css_text(char *out, size_t n, const char *sheet, int have) {
    if (have) snprintf(out, n, "%s@import url(\"file://%s\");\n", GTK4_CSS_HEAD, sheet);
    else snprintf(out, n, "%s", GTK4_CSS_HEAD);
}

/* 1 when the file whose text is old (oldlen bytes; "" when there is none) may be replaced by want (wl bytes, not
 * NUL-terminated: bgsave hands over its own copy of the text): missing, empty or LordOS's, and different */
static inline int gtk4_css_should_write(const char *old, size_t oldlen, const char *want, size_t wl) {
    size_t ml = sizeof GTK4_CSS_MARK - 1;
    if (oldlen && (oldlen < ml || memcmp(old, GTK4_CSS_MARK, ml))) return 0;     /* the person's own */
    return !(oldlen == wl && !memcmp(old, want, wl));
}

/* 1 when the file as lstat sees it just before the write may be replaced: none there (exists 0), or a regular file
 * (not a link, a FIFO or a folder) of exactly the oldlen bytes read. A link (a person's dotfiles), a file too big or
 * not readable (read as "" though it isn't empty) and one the person changed since the read are left alone. */
static inline int gtk4_css_may_replace(int exists, int regular, long long size, size_t oldlen) {
    if (!exists) return 1;
    return regular && size >= 0 && (unsigned long long)size == (unsigned long long)oldlen;
}

/* the look (GTK_BTN_*) whose window-controls sheet a gtk.css text imports, LordOS's file exactly; -1 for any other
 * text (the person's own, LordOS's header without the import, nothing). Tells the shell whether GTK 4 apps that read
 * this file draw LordOS's buttons (a style's lights over a libadwaita window's sit on them, sdk/csdlights.js). */
static inline int gtk4_css_style_of(const char *text, size_t len) {
    char want[512];
    for (int st = GTK_BTN_ROUND; st <= GTK_BTN_FLAT; st++) {
        gtk4_css_text(want, sizeof want, gtk4_css_sheet(st), 1);
        size_t wl = strlen(want);
        if (text && len == wl && !memcmp(text, want, wl)) return st;
    }
    return -1;
}

#endif
