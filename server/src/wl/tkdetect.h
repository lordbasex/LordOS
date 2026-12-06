/* tkdetect.h — which GTK a Wayland client draws its window with (0.8.10), from the libraries its process maps
 * (/proc/<pid>/maps, read by wl.c when a toplevel is mapped). Pure, header-only, tested by build/tkdetect-test.
 *
 * A style that draws its own traffic lights over a libadwaita window's (Flow: sdk/csdlights.js) needs to know the
 * window is libadwaita's, whose header bar puts the window controls where LordOS's GTK 4 sheet says
 * (assets/gtk/LordOS/gtk-4.0/windowcontrols.css). It is only a hint for drawing: a client can load any library it
 * likes, and all it can get from saying "libadwaita" is LordOS's own buttons over its own window, doing what the
 * person's click on them asks of that window. Nothing about rights or security is read from it.
 *
 *   tk_line(line)    the TK_* bits of one maps line (a library's path ends the line)
 *   tk_name(bits)    "adw" (libadwaita, which is GTK 4), "gtk4", "gtk3" or "" */
#ifndef LORD_WL_TKDETECT_H
#define LORD_WL_TKDETECT_H

#include <string.h>

enum { TK_GTK3 = 1, TK_GTK4 = 2, TK_ADW = 4 };

/* the file name of the path at the end of a maps line starts with lib<name>.so (so "libgtk-4.so.1" and not
 * "libgtk-4-media-gstreamer.so", a GTK module, or a folder that happens to be called so) */
static inline int tk_lib(const char *line, const char *lib) {
    const char *slash = strrchr(line, '/');
    if (!slash) return 0;
    size_t n = strlen(lib);
    return !strncmp(slash + 1, lib, n);
}

static inline int tk_line(const char *line) {
    if (!line) return 0;
    if (tk_lib(line, "libadwaita-1.so")) return TK_ADW;
    if (tk_lib(line, "libgtk-4.so")) return TK_GTK4;
    if (tk_lib(line, "libgtk-3.so")) return TK_GTK3;
    return 0;
}

static inline const char *tk_name(int bits) {
    if ((bits & TK_ADW) && (bits & TK_GTK4)) return "adw";
    if (bits & TK_GTK4) return "gtk4";
    if (bits & TK_GTK3) return "gtk3";
    return "";
}

#endif
