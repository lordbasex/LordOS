/* gtktheme_test.c — the GTK theme the settings portal names (src/ui/gtktheme.h): the look of the running style's
 * window buttons ("round" or "flat", from its tokens), the mode, and the fallback chain when a theme is missing.
 *   make -C server build/gtktheme-test */
#include "../src/ui/gtktheme.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* which themes are "installed" in a case */
static const char *const *have;
static int installed(const char *name) {
    for (const char *const *p = have; p && *p; p++)
        if (!strcmp(*p, name)) return 1;
    return 0;
}

static const char *pick(int dark, const char *style, const char *const *themes) {
    have = themes;
    return gtk_theme_pick(dark, gtk_button_style(style), installed);
}

int main(void) {
    static const char *const all[] = { "LordOS", "LordOS-dark", "Flat", "Flat-dark", NULL };
    static const char *const round_only[] = { "LordOS", "LordOS-dark", NULL };
    static const char *const flat_only[] = { "Flat", "Flat-dark", NULL };
    static const char *const none[] = { NULL };

    /* the looks the styles declare (themes/<id>/tokens.js gtkButtonStyle) */
    CHECK(gtk_button_style("flat") == GTK_BTN_FLAT);
    CHECK(gtk_button_style("round") == GTK_BTN_ROUND);
    CHECK(gtk_button_style(NULL) == GTK_BTN_ROUND);            /* Flow and a community style that says nothing */
    CHECK(gtk_button_style("") == GTK_BTN_ROUND);
    CHECK(gtk_button_style("Flat") == GTK_BTN_ROUND);          /* exact names only */
    CHECK(gtk_button_style("flatx") == GTK_BTN_ROUND);
    CHECK(gtk_button_style("glass") == GTK_BTN_ROUND);         /* a community value this lord-server doesn't know */
    CHECK(gtk_button_style("../Flat") == GTK_BTN_ROUND);

    /* Classic and Workspaces (flat), light and dark */
    CHECK(!strcmp(pick(0, "flat", all), "Flat"));
    CHECK(!strcmp(pick(1, "flat", all), "Flat-dark"));
    /* Flow and Luna (round), whichever side the buttons are on */
    CHECK(!strcmp(pick(0, "round", all), "LordOS"));
    CHECK(!strcmp(pick(1, "round", all), "LordOS-dark"));
    CHECK(!strcmp(pick(1, NULL, all), "LordOS-dark"));
    CHECK(!strcmp(pick(0, "glass", all), "LordOS"));
    /* the flat theme missing (an older package): the round one, then GTK's own */
    CHECK(!strcmp(pick(0, "flat", round_only), "LordOS"));
    CHECK(!strcmp(pick(1, "flat", round_only), "LordOS-dark"));
    CHECK(!strcmp(pick(0, "flat", none), "Adwaita"));
    CHECK(!strcmp(pick(1, "flat", none), "Adwaita-dark"));
    CHECK(!strcmp(pick(1, "round", none), "Adwaita-dark"));
    /* a round style never gets the flat theme, even when it is the only one installed */
    CHECK(!strcmp(pick(0, "round", flat_only), "Adwaita"));
    CHECK(!strcmp(pick(1, "round", flat_only), "Adwaita-dark"));
    CHECK(!strcmp(pick(1, "flat", flat_only), "Flat-dark"));

    /* the lordos package's flat themes: their index.theme has the marker line for that very name */
    CHECK(gtk_theme_flat_name("Flat") && gtk_theme_flat_name("Flat-dark"));
    CHECK(!gtk_theme_flat_name("LordOS") && !gtk_theme_flat_name("flat") && !gtk_theme_flat_name("Flat-darker"));
    CHECK(gtk_theme_ours("[Desktop Entry]\nName=Flat\nX-LordOS-Theme=Flat\n", "Flat"));
    CHECK(gtk_theme_ours("X-LordOS-Theme=Flat-dark", "Flat-dark"));                 /* first line, no newline */
    CHECK(gtk_theme_ours("[Desktop Entry]\r\nX-LordOS-Theme=Flat\r\n", "Flat"));      /* CRLF */
    CHECK(!gtk_theme_ours("[Desktop Entry]\nName=Flat\nComment=Flat buttons\n", "Flat")); /* another package's */
    CHECK(!gtk_theme_ours("X-LordOS-Theme=Flat-dark\n", "Flat"));                  /* another theme's line */
    CHECK(!gtk_theme_ours("X-LordOS-Theme=Flat\n", "Flat-dark"));
    CHECK(!gtk_theme_ours("Comment=X-LordOS-Theme=Flat\n", "Flat"));               /* only at a line's start */
    CHECK(!gtk_theme_ours("", "Flat"));

    /* GTK 4's user style sheet (~/.config/gtk-4.0/gtk.css): the fixed sheet of each look, LordOS's file only while its
     * first line is the mark, a person's own never replaced, rewritten only when it differs */
    CHECK(!strcmp(gtk4_css_sheet(GTK_BTN_FLAT), "/usr/share/themes/Flat/gtk-4.0/windowcontrols.css"));
    CHECK(!strcmp(gtk4_css_sheet(GTK_BTN_ROUND), "/usr/share/themes/LordOS/gtk-4.0/windowcontrols.css"));
    CHECK(!strcmp(gtk4_css_sheet(gtk_button_style("../x")), GTK4_CSS_ROUND));
    char round[512], flat[512], bare[512];
    gtk4_css_text(round, sizeof round, GTK4_CSS_ROUND, 1);
    gtk4_css_text(flat, sizeof flat, GTK4_CSS_FLAT, 1);
    gtk4_css_text(bare, sizeof bare, GTK4_CSS_FLAT, 0);
    CHECK(!strncmp(round, GTK4_CSS_MARK, strlen(GTK4_CSS_MARK)) && !strncmp(bare, GTK4_CSS_MARK, strlen(GTK4_CSS_MARK)));
    CHECK(strstr(round, "@import url(\"file:///usr/share/themes/LordOS/gtk-4.0/windowcontrols.css\");\n") != NULL);
    CHECK(strstr(flat, "Flat/gtk-4.0/windowcontrols.css") && !strstr(bare, "@import"));
    CHECK(strlen(round) < 400);
    CHECK(gtk4_css_should_write("", 0, round, strlen(round)));                          /* no file, or an empty one */
    CHECK(gtk4_css_should_write(flat, strlen(flat), round, strlen(round)));             /* LordOS's, another look */
    CHECK(gtk4_css_should_write(bare, strlen(bare), round, strlen(round)));             /* LordOS's, the sheet installed since */
    CHECK(!gtk4_css_should_write(round, strlen(round), round, strlen(round)));          /* already so */
    static const char mine[] = "/* my own */\nwindow { background: red; }\n";
    CHECK(!gtk4_css_should_write(mine, strlen(mine), round, strlen(round)));
    CHECK(!gtk4_css_should_write("/* LordOS", 9, round, strlen(round)));                /* shorter than the mark: not ours */
    CHECK(!gtk4_css_should_write(" " GTK4_CSS_MARK, strlen(GTK4_CSS_MARK) + 1, round, strlen(round)));   /* not first */
    CHECK(!gtk4_css_should_write("\n", 1, round, strlen(round)));                       /* a blank line keeps LordOS out */
    {   /* want as bgsave hands it over: its exact bytes, no NUL after them (read past them before; ASan) */
        size_t wl = strlen(round);
        char *exact = malloc(wl);
        CHECK(exact != NULL);
        if (exact) {
            memcpy(exact, round, wl);
            CHECK(gtk4_css_should_write(flat, strlen(flat), exact, wl));
            CHECK(!gtk4_css_should_write(round, wl, exact, wl));
            free(exact);
        }
    }
    /* what is there just before the rename: nothing, or the regular file of the size read; never a link (bgsave reads
     * "" through it), a FIFO, a file too big or not readable ("" read, bytes there), or one changed since the read */
    CHECK(gtk4_css_may_replace(0, 0, 0, 0));                             /* none */
    CHECK(gtk4_css_may_replace(1, 1, 0, 0));                             /* empty */
    CHECK(gtk4_css_may_replace(1, 1, (long long)strlen(flat), strlen(flat)));
    CHECK(!gtk4_css_may_replace(1, 0, 40, 0));                           /* a link to the person's dotfiles */
    CHECK(!gtk4_css_may_replace(1, 0, 0, 0));                            /* a FIFO, a folder */
    CHECK(!gtk4_css_may_replace(1, 1, 2 << 20, 0));                      /* too big to read: read as "" */
    CHECK(!gtk4_css_may_replace(1, 1, 33, 0));                           /* not readable: read as "" */
    CHECK(!gtk4_css_may_replace(1, 1, (long long)strlen(flat) + 5, strlen(flat)));   /* edited since the read */
    CHECK(!gtk4_css_may_replace(1, 1, -1, 0));
    /* which sheet a file's text makes GTK 4 load: LordOS's file exactly */
    CHECK(gtk4_css_style_of(round, strlen(round)) == GTK_BTN_ROUND);
    CHECK(gtk4_css_style_of(flat, strlen(flat)) == GTK_BTN_FLAT);
    CHECK(gtk4_css_style_of(bare, strlen(bare)) == -1);                  /* the header alone: Adwaita's buttons */
    CHECK(gtk4_css_style_of(mine, strlen(mine)) == -1);
    CHECK(gtk4_css_style_of(round, strlen(round) - 1) == -1 && gtk4_css_style_of(NULL, 0) == -1 && gtk4_css_style_of("", 0) == -1);
    if (fails) { printf("gtktheme-test: %d failures\n", fails); return 1; }
    printf("gtktheme-test: ok\n");
    return 0;
}
