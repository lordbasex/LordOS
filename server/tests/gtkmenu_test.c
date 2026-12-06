/* gtkmenu_test.c — the closed tables behind a GTK app's menus in LordOS's menu bar (src/hw/gtkmenu.h):
 * GApplication's object path for an app id, the action table per app, the shortcut table. */
#include "../src/hw/gtkmenu.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int path_is(const char *app, const char *want) {
    char p[256];
    if (gtkmenu_object_path(app, p, sizeof p)) return want == NULL;
    return want && !strcmp(p, want);
}

int main(void) {
    /* g_application_id_to_object_path's rule */
    CHECK(path_is("org.gnome.Epiphany", "/org/gnome/Epiphany"));
    CHECK(path_is("org.gnome.Text-Editor", "/org/gnome/Text_Editor"));
    CHECK(path_is("io.github.a_b.C9", "/io/github/a_b/C9"));
    CHECK(path_is("Epiphany", NULL));                     /* one element */
    CHECK(path_is("", NULL));
    CHECK(path_is(NULL, NULL));
    CHECK(path_is(".org.gnome", NULL));
    CHECK(path_is("org.gnome.", NULL));
    CHECK(path_is("org..gnome", NULL));
    CHECK(path_is("org.gnome/../x", NULL));
    CHECK(path_is("org.gnome.Ep iphany", NULL));
    CHECK(path_is("org.gnome.Épiphany", NULL));
    char longid[260];
    memset(longid, 'a', sizeof longid - 1);
    longid[3] = '.';
    longid[sizeof longid - 1] = 0;
    CHECK(path_is(longid, NULL));
    char small[8];
    CHECK(gtkmenu_object_path("org.gnome.Epiphany", small, sizeof small) == -1);

    /* actions: only the table's, only for their app, never prefixed or with a parameter */
    CHECK(gtkmenu_action_ok("org.gnome.Epiphany", "new-window"));
    CHECK(gtkmenu_action_ok("org.gnome.Epiphany", "history"));
    CHECK(!gtkmenu_action_ok("org.gnome.Epiphany", "show-downloads"));   /* a notification's: crashed GNOME Web (QA ws231) */
    CHECK(!gtkmenu_action_ok("org.gnome.Epiphany", "quit"));
    CHECK(!gtkmenu_action_ok("org.gnome.Epiphany", "launch-app"));
    CHECK(!gtkmenu_action_ok("org.gnome.Epiphany", "app.new-window"));
    CHECK(!gtkmenu_action_ok("org.gnome.Epiphany", "new-window "));
    CHECK(!gtkmenu_action_ok("org.gnome.Nautilus", "new-window"));
    CHECK(!gtkmenu_action_ok(NULL, "new-window"));
    CHECK(!gtkmenu_action_ok("org.gnome.Epiphany", NULL));
    {   /* the string sent is the table's, never the caller's */
        char mine[] = "new-window";
        const char *a = gtkmenu_action("org.gnome.Epiphany", mine);
        CHECK(a && a != mine && !strcmp(a, "new-window"));
        CHECK(gtkmenu_action("org.gnome.Epiphany", "quit") == NULL);
    }
    for (size_t i = 0; i < GTKMENU_NACTIONS; i++) {
        char p[256];
        CHECK(gtkmenu_object_path(GTKMENU_ACTIONS[i].app, p, sizeof p) == 0);
        CHECK(strncmp(GTKMENU_ACTIONS[i].action, "app.", 4) != 0);
    }

    /* shortcuts: unique names, a real key, only Shift, Control and Alt */
    for (size_t i = 0; i < GTKMENU_NKEYS; i++) {
        const GtkMenuKey *k = &GTKMENU_KEYS[i];
        CHECK(gtkmenu_key(k->name) == k);
        CHECK(k->code > 0 && k->code < 256);
        CHECK((k->mods & ~(GTKMENU_SHIFT | GTKMENU_CTRL | GTKMENU_ALT)) == 0);
        for (size_t j = i + 1; j < GTKMENU_NKEYS; j++) CHECK(strcmp(k->name, GTKMENU_KEYS[j].name) != 0);
    }
    CHECK(gtkmenu_key("reload")->code == KEY_R && gtkmenu_key("reload")->mods == GTKMENU_CTRL);
    CHECK(gtkmenu_key("back")->mods == GTKMENU_ALT && gtkmenu_key("back")->letter == 0);
    CHECK(gtkmenu_key("zoomIn")->code == KEY_KPPLUS && gtkmenu_key("zoomOut")->code == KEY_KPMINUS);   /* every layout */
    CHECK(gtkmenu_key("zoomIn")->letter == 0 && gtkmenu_key("zoomOut")->letter == 0);
    CHECK(gtkmenu_key("showDownloads")->code == KEY_Y && gtkmenu_key("showDownloads")->mods == (GTKMENU_CTRL | GTKMENU_SHIFT));
    CHECK(gtkmenu_key("quit") == NULL);                   /* not in the table: Ctrl+Q is the app menu's Quit */
    CHECK(gtkmenu_key("") == NULL && gtkmenu_key(NULL) == NULL);

    if (fails) { fprintf(stderr, "gtkmenu-test: %d failed\n", fails); return 1; }
    printf("gtkmenu-test: ok\n");
    return 0;
}
