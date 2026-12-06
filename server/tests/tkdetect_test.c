/* tkdetect_test.c — which GTK a client draws with, from its maps lines (src/wl/tkdetect.h).
 *   make -C server build/tkdetect-test */
#include "../src/wl/tkdetect.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int scan(const char *const *lines) {
    int bits = 0;
    for (const char *const *l = lines; *l; l++) bits |= tk_line(*l);
    return bits;
}

int main(void) {
    /* GNOME Web 48 (libadwaita 1.7 on GTK 4.18), Debian's paths */
    static const char *const epiphany[] = {
        "55d1c0a00000-55d1c0a2a000 r--p 00000000 08:02 1234 /usr/bin/epiphany",
        "7f00a0000000-7f00a0100000 r-xp 00000000 08:02 2222 /usr/lib/x86_64-linux-gnu/libgtk-4.so.1.1800.6",
        "7f00b0000000-7f00b0100000 r-xp 00000000 08:02 3333 /usr/lib/x86_64-linux-gnu/libadwaita-1.so.0",
        "7f00c0000000-7f00c0001000 rw-p 00000000 00:00 0 ",
        "7ffc00000000-7ffc00021000 rw-p 00000000 00:00 0                          [stack]", NULL };
    CHECK(!strcmp(tk_name(scan(epiphany)), "adw"));
    /* a plain GTK 4 app (gtk4-demo), a GTK 3 one (Mousepad), a Flatpak runtime's paths */
    static const char *const gtk4[] = { "7f00 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libgtk-4.so.1", NULL };
    CHECK(!strcmp(tk_name(scan(gtk4)), "gtk4"));
    static const char *const gtk3[] = { "7f00 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libgtk-3.so.0.2409.32", NULL };
    CHECK(!strcmp(tk_name(scan(gtk3)), "gtk3"));
    static const char *const flatpak[] = { "7f00 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libgtk-4.so.1",
        "7f01 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libadwaita-1.so.0", NULL };
    CHECK(!strcmp(tk_name(scan(flatpak)), "adw"));
    /* libadwaita without GTK 4 can't be: not called libadwaita's */
    static const char *const odd[] = { "7f00 r-xp 0 0:0 1 /tmp/libadwaita-1.so.0", NULL };
    CHECK(!strcmp(tk_name(scan(odd)), ""));
    /* Chromium loads GTK 3 for its theme and draws its own bar: it is GTK 3 here; nothing draws over it (only "adw") */
    static const char *const chromium[] = { "7f00 r-xp 0 0:0 1 /usr/lib/chromium/chromium",
        "7f01 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libgtk-3.so.0", NULL };
    CHECK(!strcmp(tk_name(scan(chromium)), "gtk3"));
    /* not the library: a GTK module, a folder of that name, a line with no path, a Qt app */
    CHECK(tk_line("7f00 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/gtk-4.0/4.0.0/media/libmedia-gstreamer.so") == 0);
    CHECK(tk_line("7f00 r-xp 0 0:0 1 /usr/lib/libgtk-4.so.1/evil.so") == 0);
    CHECK(tk_line("7f00 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libgtk-4-media.so") == 0);
    CHECK(tk_line("7ffc00000000-7ffc00021000 rw-p 00000000 00:00 0   [stack]") == 0);
    CHECK(tk_line("") == 0 && tk_line(NULL) == 0);
    static const char *const qt[] = { "7f00 r-xp 0 0:0 1 /usr/lib/x86_64-linux-gnu/libQt6Widgets.so.6", NULL };
    CHECK(!strcmp(tk_name(scan(qt)), ""));
    if (fails) { printf("tkdetect-test: %d failures\n", fails); return 1; }
    printf("tkdetect-test: ok\n");
    return 0;
}
