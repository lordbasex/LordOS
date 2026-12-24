/* apps_actions_test.c — desktop actions of the Linux app launcher (src/apps.c): which
 * "[Desktop Action …]" groups are listed, their translated names, and that apps_launch_action only
 * runs an action the .desktop lists (with its own Exec line, through the normal launcher).
 *
 * Uses a temporary HOME with one .desktop in ~/.local/share/applications whose actions touch
 * marker files. Outside a session the launched process stays in the caller's cgroup. */
#include "apps.h"
#include "fsops.h"
#include "fw/rules.h"
#include "hw/defaults.h"
#include "sec/broker.h"
#include "sec/perms.h"
#include "sec/restrict.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void brokersrv_revoke(const char *app, const char *perm) { (void)app; (void)perm; }
PermState perm_get(const char *app_id, Perm p) { (void)app_id; (void)p; return PERM_ASK; }

static int n, bad;
#define CHECK(name, cond) do { n++; if (!(cond)) { bad++; printf("✗ %s\n", name); } } while (0)

static int appeared(const char *path) {
    for (int i = 0; i < 100; i++) {
        if (!access(path, F_OK)) return 1;
        struct timespec ts = { 0, 20 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    return 0;
}

int main(void) {
    char home[] = "/tmp/lord-actions-XXXXXX";
    if (!mkdtemp(home)) { perror("mkdtemp"); return 1; }
    setenv("HOME", home, 1);
    unsetenv("LORDOS_SESSIOND");
    char path[512];
    const char *dirs[] = { "%s/.local", "%s/.local/share", "%s/.local/share/applications", NULL };
    for (int i = 0; dirs[i]; i++) { snprintf(path, sizeof path, dirs[i], home); mkdir(path, 0700); }
    snprintf(path, sizeof path, "%s/.local/share/applications/lord-demo.desktop", home);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return 1; }
    fprintf(f,
            "[Desktop Entry]\nType=Application\nName=Demo\nName[en@shaw]=Shavian\nName[es@x]=Modificada\nName[es_AR]=Demo AR\n"
            "Exec=/usr/bin/touch %s/main\n"
            "Actions=new-window;private;bad_name;noexec;nolabel;new-window;\n\n"
            "[Desktop Action new-window]\nName=New Window\nName[es]=Nueva ventana\nExec=/usr/bin/touch %s/act-new\n\n"
            "[Desktop Action private]\nName=Private\\sWindow\nExec=/usr/bin/touch %s/act-private\n\n"
            "[Desktop Action bad_name]\nName=Bad\nExec=/usr/bin/touch %s/act-bad\n\n"
            "[Desktop Action noexec]\nName=No exec\n\n"
            "[Desktop Action nolabel]\nExec=/usr/bin/touch %s/act-nolabel\n\n"
            "[Desktop Action unlisted]\nName=Unlisted\nExec=/usr/bin/touch %s/act-unlisted\n",
            home, home, home, home, home, home);
    fclose(f);
    restrict_set_store(fw_store_new());

    AppAction acts[APPS_MAX_ACTIONS];
    int k = apps_actions("lord-demo", "en", acts, APPS_MAX_ACTIONS);
    CHECK("two valid listed actions", k == 2);
    CHECK("first is new-window", k > 0 && !strcmp(acts[0].name, "new-window") && !strcmp(acts[0].label, "New Window"));
    CHECK("second is private, unescaped", k > 1 && !strcmp(acts[1].name, "private") && !strcmp(acts[1].label, "Private Window"));
    k = apps_actions("lord-demo", "es-AR", acts, APPS_MAX_ACTIONS);
    CHECK("translated label", k > 0 && !strcmp(acts[0].label, "Nueva ventana"));
    CHECK("max is honoured", apps_actions("lord-demo", "en", acts, 1) == 1);
    CHECK("unknown app: none", apps_actions("lord-nope", "en", acts, APPS_MAX_ACTIONS) == 0);
    CHECK("invalid id: none", apps_actions("../lord-demo", "en", acts, APPS_MAX_ACTIONS) == 0);

    CHECK("unlisted action refused", apps_launch_action("lord-demo", "unlisted") != 0);
    CHECK("invalid action name refused", apps_launch_action("lord-demo", "bad_name") != 0);
    CHECK("action without Exec refused", apps_launch_action("lord-demo", "noexec") != 0);
    CHECK("action without Name refused", apps_launch_action("lord-demo", "nolabel") != 0);
    CHECK("path-like action refused", apps_launch_action("lord-demo", "../new-window") != 0);
    CHECK("empty action refused", apps_launch_action("lord-demo", "") != 0);
    CHECK("NULL action refused", apps_launch_action("lord-demo", NULL) != 0);
    CHECK("unknown app refused", apps_launch_action("lord-nope", "private") != 0);
    CHECK("action on a path id refused", apps_launch_action("../x", "private") != 0);

    CHECK("listed action launches", apps_launch_action("lord-demo", "private") == 0);
    snprintf(path, sizeof path, "%s/act-private", home);
    CHECK("it ran that action's Exec", appeared(path));
    snprintf(path, sizeof path, "%s/main", home);
    CHECK("not the main Exec", access(path, F_OK) != 0);
    snprintf(path, sizeof path, "%s/act-unlisted", home);
    CHECK("the unlisted action never ran", access(path, F_OK) != 0);
    snprintf(path, sizeof path, "%s/act-bad", home);
    CHECK("the badly named action never ran", access(path, F_OK) != 0);
    CHECK("plain launch still works", apps_launch("lord-demo") == 0);
    snprintf(path, sizeof path, "%s/main", home);
    CHECK("main Exec ran", appeared(path));

    /* a language modifier ("en@shaw") is never the plain language: GNOME apps showed in the Shavian alphabet */
    {
        const DesktopApp *l2;
        int m = apps_list("en", &l2);
        const char *nm = "";
        for (int i = 0; i < m; i++) if (!strcmp(l2[i].id, "lord-demo")) nm = l2[i].name;
        CHECK("Name[en@shaw] is not English", !strcmp(nm, "Demo"));
        m = apps_list("es-AR", &l2);
        for (int i = 0; i < m; i++) if (!strcmp(l2[i].id, "lord-demo")) nm = l2[i].name;
        CHECK("es_AR wins, es@x never", !strcmp(nm, "Demo AR"));
        m = apps_list("es", &l2);
        for (int i = 0; i < m; i++) if (!strcmp(l2[i].id, "lord-demo")) nm = l2[i].name;
        CHECK("es: not the modified one", !strcmp(nm, "Demo"));
        /* (ws170 QA BUG-23) every Name[xx] the file has, for Hands' open_app: not a modifier's */
        const char *names = "";
        for (int i = 0; i < m; i++) if (!strcmp(l2[i].id, "lord-demo")) names = l2[i].names;
        CHECK("names: Name[es_AR], not Name[en@shaw] or Name[es@x]", !strcmp(names, "Demo AR"));
        char list[16] = "";
        apps_add_name(list, sizeof list, "Uno");
        apps_add_name(list, sizeof list, "Dos");
        apps_add_name(list, sizeof list, "Uno");
        apps_add_name(list, sizeof list, "Demasiado largo");
        apps_add_name(list, sizeof list, "a\nb");
        CHECK("names: each once, one per line, never cut", !strcmp(list, "Uno\nDos"));
    }

    /* a package that names its file freely ("Lord Spaced App.desktop"): listed as Lord-Spaced-App,
     * launched from its real file (0.8.5) */
    snprintf(path, sizeof path, "%s/.local/share/applications/Lord Spaced App.desktop", home);
    f = fopen(path, "w");
    if (f) { fprintf(f, "[Desktop Entry]\nType=Application\nName=Spaced\nExec=/usr/bin/touch %s/spaced\n", home); fclose(f); }
    const DesktopApp *list;
    int na = apps_list("en", &list), found = 0;
    for (int i = 0; i < na; i++) if (!strcmp(list[i].id, "Lord-Spaced-App")) found = 1;
    CHECK("a file name with spaces is listed, its id sanitized", found);
    CHECK("it launches", apps_launch("Lord-Spaced-App") == 0);
    snprintf(path, sizeof path, "%s/spaced", home);
    CHECK("its Exec ran", appeared(path));
    CHECK("the raw name with spaces is not an id", apps_launch("Lord Spaced App") != 0);

    /* an entry written in the same step of the kernel's clock as our last read (the folder's time doesn't change): seen at
     * the next read; a folder that settled is not read again */
    {
        char dir[512], late[600];
        struct stat st;
        const DesktopApp *l3;
        snprintf(dir, sizeof dir, "%s/.local/share/applications", home);
        snprintf(late, sizeof late, "%s/lord-touch.desktop", dir);
        f = fopen(late, "w");
        if (f) fclose(f);
        stat(dir, &st);
        apps_list("en", &l3);
        snprintf(late, sizeof late, "%s/lord-late.desktop", dir);
        f = fopen(late, "w");
        if (f) { fprintf(f, "[Desktop Entry]\nType=Application\nName=Late\nExec=/usr/bin/true\n"); fclose(f); }
        struct timespec same[2] = { st.st_mtim, st.st_mtim }, wait = { 0, 120 * 1000 * 1000 };
        utimensat(AT_FDCWD, dir, same, 0);
        int m = apps_list("en", &l3), got = 0;
        for (int i = 0; i < m; i++) if (!strcmp(l3[i].id, "lord-late")) got = 1;
        CHECK("an entry written as the folder was being read shows at the next read", got);
        nanosleep(&wait, NULL);
        apps_list("en", &l3);
        const DesktopApp *kept = l3;
        apps_list("en", &l3);
        CHECK("a settled folder is read once", kept == l3);
    }

    /* a web address for the browser (lord.apps.launchUri): Cloud's GitHub issue form with its report is ~1.5 KB (#79) */
    snprintf(path, sizeof path, "%s/.local/share/applications/lord-web.desktop", home);
    f = fopen(path, "w");
    if (f) { fprintf(f, "[Desktop Entry]\nType=Application\nName=Web\nMimeType=x-scheme-handler/https;\nExec=/usr/bin/touch %s/web %%u\n", home); fclose(f); }
    char url[APPS_URI_WEB_MAX + 64];
    int ul = snprintf(url, sizeof url, "https://github.com/o/r/issues/new?template=x.yml&report=");
    while (ul < 2000) url[ul++] = 'a';
    url[ul] = 0;
    CHECK("a 2000-character web address launches", apps_launch_uri("lord-web", url) == 0);
    snprintf(path, sizeof path, "%s/web", home);
    CHECK("the browser's Exec ran", appeared(path));
    while (ul < APPS_URI_WEB_MAX + 1) url[ul++] = 'a';
    url[ul] = 0;
    CHECK("a web address over the limit is refused", apps_launch_uri("lord-web", url) != 0);
    CHECK("parentheses are refused (encode them)", apps_launch_uri("lord-web", "https://example.org/a(b)") != 0);
    CHECK("quotes and spaces are refused", apps_launch_uri("lord-web", "https://example.org/a'b") != 0 && apps_launch_uri("lord-web", "https://example.org/a b") != 0);
    char vnc[400];
    snprintf(vnc, sizeof vnc, "vnc://");
    for (int i = 6; i < 320; i++) vnc[i] = 'h';
    vnc[320] = 0;
    CHECK("other schemes keep 300 characters", apps_launch_uri("lord-web", vnc) != 0);
    CHECK("an app without the scheme is refused", apps_launch_uri("lord-demo", "https://example.org/") != 0);

    /* the name the keyboard shortcuts prompt shows (apps_name_of_program): only an entry whose Exec runs that very
     * program, or that Flatpak app; the window's app_id only says where to look first */
    char bin[600], real[4096], tru[4096], name[160];
    snprintf(path, sizeof path, "%s/bin", home);
    mkdir(path, 0700);
    snprintf(bin, sizeof bin, "%s/bin/viewer", home);
    f = fopen(bin, "w");
    if (f) { fputs("#!/bin/sh\n", f); fclose(f); }
    chmod(bin, 0755);
    snprintf(path, sizeof path, "%s/.local/bin", home);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/.local/bin/flatpak", home);
    f = fopen(path, "w");
    if (f) { fputs("#!/bin/sh\n", f); fclose(f); }
    chmod(path, 0755);
    const char *entries[][2] = {
        { "org.example.Viewer", "Name=Viewer\nExec=env FOO=1 %s --x %%u\n" },
        { "liar", "Name=Lies\nStartupWMClass=viewer\nExec=/usr/bin/true\n" },
        { "org.example.Flat", "Name=Flat App\nExec=flatpak run --branch=stable --command=x org.example.Flat %%U\n" },
        { "org.example.Other", "Name=Other\nExec=flatpak run org.example.Flat.Extra\n" },
    };
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "%s/.local/share/applications/%s.desktop", home, entries[i][0]);
        f = fopen(path, "w");
        if (!f) continue;
        fprintf(f, "[Desktop Entry]\nType=Application\n");
        fprintf(f, entries[i][1], bin);
        fclose(f);
    }
    CHECK("the program's realpath", realpath(bin, real) != NULL && realpath("/usr/bin/true", tru) != NULL);
    apps_name_of_program(real, NULL, "viewer", name, sizeof name);
    CHECK("the entry that runs it (past env), by the app_id's hint", !strcmp(name, "Viewer"));
    apps_name_of_program(real, NULL, NULL, name, sizeof name);
    CHECK("the entry that runs it, without a hint", !strcmp(name, "Viewer"));
    apps_name_of_program(real, NULL, "liar", name, sizeof name);
    CHECK("a hint that points elsewhere: still the entry that runs it", !strcmp(name, "Viewer"));
    apps_name_of_program(tru, NULL, "org.example.Viewer", name, sizeof name);
    CHECK("another program calling itself Viewer isn't Viewer", strcmp(name, "Viewer") != 0);
    apps_name_of_program("/nonexistent/viewer", NULL, "org.example.Viewer", name, sizeof name);
    CHECK("a program no entry runs: no name", !name[0]);
    apps_name_of_program(NULL, "org.example.Flat", NULL, name, sizeof name);
    CHECK("a Flatpak app: the entry that runs it", !strcmp(name, "Flat App"));
    apps_name_of_program(NULL, "org.example.Flat", "liar", name, sizeof name);
    CHECK("a Flatpak app, whatever the hint", !strcmp(name, "Flat App"));
    apps_name_of_program(NULL, "org.example.Fla", NULL, name, sizeof name);
    CHECK("a Flatpak id is matched whole", !name[0]);
    apps_name_of_program(NULL, "org.example.Viewer", NULL, name, sizeof name);
    CHECK("an entry named like the Flatpak id that doesn't run it: no name", !name[0]);
    apps_name_of_program("relative/x", NULL, "viewer", name, sizeof name);
    CHECK("a relative program: no name", !name[0]);

    /* the .desktop file of a system app, for lord.pkg.ownerOfApp (which package brought it): only from
     * /usr/share/applications (here under a test root), never a home folder's, never by a path */
    char sysroot[400], sysfile[600];
    snprintf(sysroot, sizeof sysroot, "%s/root", home);
    const char *sdirs[] = { "%s/root", "%s/root/usr", "%s/root/usr/share", "%s/root/usr/share/applications", NULL };
    for (int i = 0; sdirs[i]; i++) { snprintf(path, sizeof path, sdirs[i], home); mkdir(path, 0700); }
    snprintf(path, sizeof path, "%s/usr/share/applications/com.example.Zap.desktop", sysroot);
    f = fopen(path, "w");
    if (f) { fputs("[Desktop Entry]\nType=Application\nName=Zap\nExec=/usr/bin/true\n", f); fclose(f); }
    snprintf(path, sizeof path, "%s/usr/share/applications/Zap Two.desktop", sysroot);
    f = fopen(path, "w");
    if (f) { fputs("[Desktop Entry]\nType=Application\nName=Zap Two\nExec=/usr/bin/true\n", f); fclose(f); }
    defaults_set_root(sysroot);
    CHECK("a system app's file", apps_system_file("com.example.Zap", sysfile, sizeof sysfile) == 0 &&
          !strcmp(sysfile, "/usr/share/applications/com.example.Zap.desktop"));
    CHECK("a sanitized id gives the real file name", apps_system_file("Zap-Two", sysfile, sizeof sysfile) == 0 &&
          !strcmp(sysfile, "/usr/share/applications/Zap Two.desktop"));
    CHECK("a home folder's app has none", apps_system_file("lord-demo", sysfile, sizeof sysfile) != 0);
    CHECK("an unknown id has none", apps_system_file("com.example.Nope", sysfile, sizeof sysfile) != 0);
    CHECK("a path is no id", apps_system_file("../root/usr/share/applications/com.example.Zap", sysfile, sizeof sysfile) != 0);
    CHECK("too small a buffer", apps_system_file("com.example.Zap", sysfile, 10) != 0);
    defaults_set_root(NULL);

    /* "Open with" a Flatpak app (apps_launch_flatpak_with): only an app whose export declares MimeType, as launchWith.
     * Two installed apps in the user's installation, one with MimeType and one without. Only refusals are checked:
     * an accepted request would run /usr/bin/flatpak. */
    {
        char tree[1600], doc[600];
        const char *commit = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        const char *fps[][2] = { { "org.example.NoMime", "" }, { "org.example.Opens", "MimeType=text/plain;\n" } };
        for (int i = 0; i < 2; i++) {
            snprintf(tree, sizeof tree, "d='%s/.local/share/flatpak'; mkdir -p \"$d/app/%s/x86_64/stable/%s\" \"$d/exports/share/applications\" && "
                     "ln -sfn x86_64/stable \"$d/app/%s/current\" && ln -sfn %s \"$d/app/%s/x86_64/stable/active\" && "
                     "printf '[Application]\\nname=%s\\n' > \"$d/app/%s/x86_64/stable/%s/metadata\" && "
                     "printf '[Desktop Entry]\\nType=Application\\nName=%s\\nExec=nope\\n%s' > \"$d/exports/share/applications/%s.desktop\"",
                     home, fps[i][0], commit, fps[i][0], commit, fps[i][0], fps[i][0], fps[i][0], commit, fps[i][0], fps[i][1], fps[i][0]);
            if (system(tree)) {}
        }
        /* (ws170 QA BUG-22) a second export of an app, named after its id plus a suffix, declares the types (LibreOffice's
         * .writer): they go to the app's own entry, which becomes an "Open with" choice; an export of no installed app adds
         * nothing to anyone */
        snprintf(tree, sizeof tree, "d='%s/.local/share/flatpak/exports/share/applications' && "
                 "printf '[Desktop Entry]\nType=Application\nName=Writer\nExec=nope\nMimeType=application/vnd.oasis.opendocument.text;text/plain;\n' > \"$d/org.example.NoMime.writer.desktop\" && "
                 "printf '[Desktop Entry]\nType=Application\nName=Other\nExec=nope\nMimeType=image/png;\n' > \"$d/org.example.Nothere.desktop\" && "
                 "printf '[Desktop Entry]\nType=Application\nName=Calc\nExec=nope\nMimeType=text/csv;\n' > \"$d/org.example.Opens.calc.desktop\"", home);
        if (system(tree)) {}
        const DesktopApp *fl;
        int nf = apps_flatpak_list("en", &fl), no = -1, yes = -1;
        for (int i = 0; i < nf; i++) {
            if (!strcmp(fl[i].id, "org.example.NoMime")) no = i;
            if (!strcmp(fl[i].id, "org.example.Opens")) yes = i;
        }
        (void)no;                       /* read only on x86-64 below (the tree is an x86_64 deployment) */
        (void)yes;
#if defined(__x86_64__)
        CHECK("both Flatpak apps are listed", no >= 0 && yes >= 0);
        CHECK("their MIME types are read, a second export's added to its app", no >= 0 && yes >= 0 &&
              !strcmp(fl[no].mime, "application/vnd.oasis.opendocument.text;text/plain;") &&
              !strcmp(fl[yes].mime, "text/plain;text/csv;"));
        int extra = 0;
        for (int i = 0; i < nf; i++) if (strstr(fl[i].id, ".writer") || strstr(fl[i].id, ".calc") || strstr(fl[i].id, "Nothere")) extra = 1;
        CHECK("a second export is no app of its own, nor one of no installed app", !extra && nf == 2);
#endif
        snprintf(doc, sizeof doc, "%s/note.txt", home);
        f = fopen(doc, "w");
        if (f) { fputs("hi\n", f); fclose(f); }
        CHECK("Open with a Flatpak app's second export by its own name is refused", apps_launch_flatpak_with("org.example.NoMime.writer", doc) != 0);
        CHECK("Open with an app that isn't installed is refused", apps_launch_flatpak_with("org.example.Gone", doc) != 0);
        CHECK("Open with the home folder itself is refused", apps_launch_flatpak_with("org.example.Opens", home) != 0);
        snprintf(doc, sizeof doc, "%s/.config/lordos", home);
        mkdir(doc, 0700);
        CHECK("Open with a protected folder is refused", apps_launch_flatpak_with("org.example.Opens", doc) != 0);
        snprintf(doc, sizeof doc, "%s/.config", home);
        CHECK("Open with a folder holding a protected one is refused", apps_launch_flatpak_with("org.example.Opens", doc) != 0);
    }

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    printf(bad ? "apps-actions: %d of %d failed\n" : "apps-actions: %d/%d ok\n", bad ? bad : n, n);
    return bad ? 1 : 0;
}
