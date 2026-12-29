/* fpak_test.c — Flatpak apps for the launcher (src/fpak.c): ids, branches, reading an installation without following
 * links out of it, the [Context] home grant and the `flatpak run` command line. */
#include "../src/fpak.h"
#include "../src/fw/rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int pass, failc;
#define CHECK(x) do { if (x) pass++; else { failc++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static char root[256];
static void mk(const char *rel) { char p[512]; snprintf(p, sizeof p, "%s/%s", root, rel); mkdir(p, 0755); }
static void put(const char *rel, const char *text) {
    char p[512]; snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "w"); if (f) { fputs(text, f); fclose(f); }
}
static void ln(const char *target, const char *rel) { char p[512]; snprintf(p, sizeof p, "%s/%s", root, rel); unlink(p); if (symlink(target, p)) {} }

static int has(char **argv, const char *s) { for (int i = 0; argv[i]; i++) if (!strcmp(argv[i], s)) return 1; return 0; }
static int idx(char **argv, const char *s) { for (int i = 0; argv[i]; i++) if (!strcmp(argv[i], s)) return i; return -1; }

#define C64 "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"

static void putn(const char *rel, const char *b, size_t n) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "we");
    if (f) { fwrite(b, 1, n, f); fclose(f); }
}

int main(void) {
    /* ids */
    CHECK(fpak_id_ok("org.gnome.Calculator"));
    CHECK(fpak_id_ok("com.github.tchx84.Flatseal"));
    CHECK(fpak_id_ok("io.github.some_one.App-Name"));
    CHECK(!fpak_id_ok("org.gnome"));                              /* two elements */
    CHECK(!fpak_id_ok("org..gnome.X"));
    CHECK(!fpak_id_ok(".org.gnome.X"));
    CHECK(!fpak_id_ok("org.gnome.X."));
    CHECK(!fpak_id_ok("org.9gnome.X"));                           /* an element starting with a digit */
    CHECK(!fpak_id_ok("org.my-co.App"));                          /* '-' outside the last element */
    CHECK(!fpak_id_ok("org.gnome.Calc/../x"));
    CHECK(!fpak_id_ok("org.gnome.Calc ulator"));
    CHECK(!fpak_id_ok("org.gnome.Calc;rm"));
    CHECK(!fpak_id_ok(""));
    char longid[80];
    memset(longid, 'a', sizeof longid); memcpy(longid, "org.x.", 6); longid[60] = 0;   /* 60 bytes: over the scope limit */
    CHECK(!fpak_id_ok(longid));
    longid[59] = 0;
    CHECK(fpak_id_ok(longid));
    /* branches */
    CHECK(fpak_branch_ok("stable") && fpak_branch_ok("25.08") && fpak_branch_ok("beta"));
    CHECK(!fpak_branch_ok("") && !fpak_branch_ok("../x") && !fpak_branch_ok("a/b") && !fpak_branch_ok("-x") && !fpak_branch_ok("a b"));

    /* an installation */
    snprintf(root, sizeof root, "/tmp/fpak-test.XXXXXX");
    if (!mkdtemp(root)) { printf("no temp dir\n"); return 1; }
    mk("app"); mk("app/org.gnome.Calculator"); mk("app/org.gnome.Calculator/x86_64"); mk("app/org.gnome.Calculator/x86_64/stable");
    mk("app/org.gnome.Calculator/x86_64/stable/" C64);
    put("app/org.gnome.Calculator/x86_64/stable/" C64 "/metadata", "[Application]\nname=org.gnome.Calculator\n\n[Context]\nshared=network;ipc;\nfilesystems=xdg-download;home:ro;\n");
    ln(C64, "app/org.gnome.Calculator/x86_64/stable/active");
    ln("x86_64/stable", "app/org.gnome.Calculator/current");
    char arch[32], branch[64], md[4096];
    CHECK(fpak_installed(root, "org.gnome.Calculator", arch, sizeof arch, branch, sizeof branch, md, sizeof md) == 0);
    CHECK(!strcmp(arch, "x86_64") && !strcmp(branch, "stable") && strstr(md, "[Context]"));
    CHECK(fpak_installed(root, "org.gnome.Nothing", arch, sizeof arch, branch, sizeof branch, NULL, 0) < 0);
    /* where it came from: the first text of Flatpak's deploy file */
    char from[32];
    const char *dep = "app/org.gnome.Calculator/x86_64/stable/" C64 "/deploy";
    CHECK(fpak_origin(root, "org.gnome.Calculator", "x86_64", "stable", from, sizeof from) < 0);
    putn(dep, "flathub\0" C64 "\0", 8 + 65);
    CHECK(fpak_origin(root, "org.gnome.Calculator", "x86_64", "stable", from, sizeof from) == 0 && !strcmp(from, "flathub"));
    CHECK(fpak_origin(root, "org.gnome.Calculator", "x86_64", "stable", from, 7) < 0 && fpak_origin(root, "org.gnome.Calculator", "x86_64", "../stable", from, sizeof from) < 0);
    putn(dep, "\0x", 2);
    CHECK(fpak_origin(root, "org.gnome.Calculator", "x86_64", "stable", from, sizeof from) < 0);
    putn(dep, "flat/hub\0", 9);
    CHECK(fpak_origin(root, "org.gnome.Calculator", "x86_64", "stable", from, sizeof from) < 0);
    putn(dep, "flathub", 7);                                    /* no end */
    CHECK(fpak_origin(root, "org.gnome.Calculator", "x86_64", "stable", from, sizeof from) < 0);
    /* links that leave the app's folder are refused */
    ln("../../../etc", "app/org.gnome.Calculator/current");
    CHECK(fpak_installed(root, "org.gnome.Calculator", arch, sizeof arch, branch, sizeof branch, NULL, 0) < 0);
    ln("x86_64/stable", "app/org.gnome.Calculator/current");
    ln("../../../../x", "app/org.gnome.Calculator/x86_64/stable/active");
    CHECK(fpak_installed(root, "org.gnome.Calculator", arch, sizeof arch, branch, sizeof branch, NULL, 0) < 0);
    ln(C64, "app/org.gnome.Calculator/x86_64/stable/active");
    /* the app's folder itself a link: refused */
    char p1[512], p2[512];
    snprintf(p1, sizeof p1, "%s/app/org.gnome.Calculator", root);
    snprintf(p2, sizeof p2, "%s/app/org.gnome.Other", root);
    if (symlink(p1, p2)) {}
    CHECK(fpak_installed(root, "org.gnome.Other", arch, sizeof arch, branch, sizeof branch, NULL, 0) < 0);
    /* metadata a link: refused */
    snprintf(p1, sizeof p1, "%s/app/org.gnome.Calculator/x86_64/stable/" C64 "/metadata", root);
    unlink(p1);
    if (symlink("/etc/passwd", p1)) {}
    CHECK(fpak_installed(root, "org.gnome.Calculator", arch, sizeof arch, branch, sizeof branch, NULL, 0) < 0);

    /* the command line */
    char *argv[FPAK_ARGV_MAX], buf[8192];
    FpakRun r = { .id = "org.gnome.Calculator", .arch = "x86_64", .branch = "stable", .home = root, .x11 = 1 };
    int n = fpak_argv(&r, argv, buf, sizeof buf);
    CHECK(n > 5 && !strcmp(argv[0], "/usr/bin/flatpak") && !strcmp(argv[1], "run") && !strcmp(argv[n - 1], "org.gnome.Calculator"));
    CHECK(has(argv, "--arch=x86_64") && has(argv, "--branch=stable") && has(argv, "--nosocket=session-bus"));
    CHECK(has(argv, "--no-documents-portal"));        /* LordOS's view has no /run/user/<uid>/doc */
    CHECK(has(argv, "--no-talk-name=org.freedesktop.Flatpak") && has(argv, "--no-talk-name=org.freedesktop.systemd1"));
    CHECK(has(argv, "--no-talk-name=org.freedesktop.secrets") && has(argv, "--talk-name=org.freedesktop.Notifications"));
    CHECK(has(argv, "--nofilesystem=~/.config/lordos") && has(argv, "--nofilesystem=~/.config/autostart"));
    CHECK(has(argv, "--nofilesystem=xdg-run/lordos-adb"));
    CHECK(!has(argv, "--unshare=network") && !has(argv, "--nosocket=x11"));
    /* restrictions */
    r.restricted = FW_R_NO_NETWORK | FW_R_NO_USB | FW_R_NO_BLUETOOTH | FW_R_NO_FILES;
    n = fpak_argv(&r, argv, buf, sizeof buf);
    CHECK(has(argv, "--unshare=network") && has(argv, "--nodevice=usb") && has(argv, "--disallow=bluetooth"));
    CHECK(has(argv, "--nofilesystem=home") && has(argv, "--nofilesystem=host") && has(argv, "--nosocket=x11"));
    /* LordOS's options come before the id: nothing after it but the opened path */
    r.restricted = 0;
    r.opened = "/home/a/Documents/x.txt";
    n = fpak_argv(&r, argv, buf, sizeof buf);
    CHECK(n > 2 && !strcmp(argv[n - 1], "/home/a/Documents/x.txt") && !strcmp(argv[n - 2], "org.gnome.Calculator"));
    CHECK(idx(argv, "--filesystem=/home/a/Documents/x.txt") >= 0 && idx(argv, "--filesystem=/home/a/Documents/x.txt") < n - 2);
    r.opened_ro = 1;                                              /* a path the launcher may only lend read-only */
    n = fpak_argv(&r, argv, buf, sizeof buf);
    CHECK(has(argv, "--filesystem=/home/a/Documents/x.txt:ro") && !has(argv, "--filesystem=/home/a/Documents/x.txt"));
    r.opened_ro = 0;
    r.opened = "/home/a/x:rw";                                    /* a mode suffix would change the grant */
    CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
    r.opened = "relative/x";
    CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
    r.opened = NULL;
    /* the folders the person let the app change (fpfolders.h): writable --filesystem each, before the id; a wrong one,
     * too many, or with the no-files restriction: no command line at all */
    {
        static const char *const two[] = { "/home/a/a-validar/qa-flatpak", "/media/a/Disk/Work", NULL };
        r.folders = two;
        r.opened = "/home/a/a-validar/qa-flatpak/x.odt";
        n = fpak_argv(&r, argv, buf, sizeof buf);
        int id_at = idx(argv, "org.gnome.Calculator");
        CHECK(n > 0 && idx(argv, "--filesystem=/home/a/a-validar/qa-flatpak") > 0 && idx(argv, "--filesystem=/home/a/a-validar/qa-flatpak") < id_at);
        CHECK(idx(argv, "--filesystem=/media/a/Disk/Work") > 0 && idx(argv, "--filesystem=/media/a/Disk/Work") < id_at);
        CHECK(!has(argv, "--filesystem=/home/a/a-validar/qa-flatpak:ro") && !strcmp(argv[n - 1], "/home/a/a-validar/qa-flatpak/x.odt"));
        r.opened = NULL;
        static const char *const bad[][2] = { { "/home/a/x:ro", NULL }, { "/home/a/x:create", NULL }, { "relative", NULL },
                                              { "/", NULL }, { "/home/a//x", NULL }, { "/home/a/./x", NULL }, { "/home/a/../x", NULL },
                                              { "/home/a/x/", NULL }, { "/home/a/x\ny", NULL }, { "/home/a/\x01", NULL } };
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            const char *one[2] = { bad[i][0], NULL };
            r.folders = one;
            CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
        }
        const char *many[FPAK_FOLDERS_MAX + 2];
        char names[FPAK_FOLDERS_MAX + 1][32];
        for (int i = 0; i <= FPAK_FOLDERS_MAX; i++) { snprintf(names[i], sizeof names[i], "/home/a/f%d", i); many[i] = names[i]; }
        many[FPAK_FOLDERS_MAX] = NULL;
        r.folders = many;
        CHECK(fpak_argv(&r, argv, buf, sizeof buf) > 0);              /* FPAK_FOLDERS_MAX fit */
        r.restricted = FW_R_NO_NETWORK | FW_R_NO_USB | FW_R_NO_BLUETOOTH | FW_R_NO_MIC | FW_R_NO_CAMERA;
        r.opened = "/home/a/f0/x.odt";
        CHECK(fpak_argv(&r, argv, buf, sizeof buf) > 0);              /* with every other option too */
        r.restricted = 0;
        r.opened = NULL;
        many[FPAK_FOLDERS_MAX] = names[FPAK_FOLDERS_MAX];
        many[FPAK_FOLDERS_MAX + 1] = NULL;
        CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);              /* one more doesn't */
        r.folders = two;
        r.restricted = FW_R_NO_FILES;
        CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);              /* no files: never a folder */
        r.restricted = 0;
        r.folders = NULL;
    }
    /* "Open with" through a lent copy (fplent.h): only a copy in the app's own lent folder, after the id, no --filesystem */
    {
        char lent[1024], other[1024];
        snprintf(lent, sizeof lent, "%s/.var/app/org.gnome.Calculator/lordos-lent/0123456789abcdef0123456789abcdef/a b.odt", root);
        r.lent = lent;
        n = fpak_argv(&r, argv, buf, sizeof buf);
        CHECK(n > 2 && !strcmp(argv[n - 1], lent) && !strcmp(argv[n - 2], "org.gnome.Calculator"));
        int fs = 0;
        for (int i = 0; i < n; i++) if (!strncmp(argv[i], "--filesystem=", 13)) fs = 1;
        CHECK(!fs);
        r.opened = "/home/a/x";                                   /* never both */
        CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
        r.opened = NULL;
        static const char *const bad[] = { "%s/.var/app/org.other.App/lordos-lent/0123456789abcdef0123456789abcdef/x",
                                           "%s/.var/app/org.gnome.Calculator/lordos-lent/0123456789abcdef/x",
                                           "%s/.var/app/org.gnome.Calculator/lordos-lent/0123456789abcdef0123456789abcdef/a/b",
                                           "%s/.var/app/org.gnome.Calculator/lordos-lent/0123456789abcdef0123456789abcdef/..",
                                           "%s/.var/app/org.gnome.Calculator/lordos-lent/0123456789abcdef0123456789abcdef/",
                                           "%s/.var/app/org.gnome.Calculator/0123456789abcdef0123456789abcdef/x", "/etc/passwd", NULL };
        for (int i = 0; bad[i]; i++) {
            snprintf(other, sizeof other, bad[i], root);
            r.lent = other;
            CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
        }
        r.lent = NULL;
    }
    r.id = "org.gnome";
    CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
    r.id = "org.gnome.Calculator";
    r.branch = "../x";
    CHECK(fpak_argv(&r, argv, buf, sizeof buf) < 0);
    r.branch = "stable";
    CHECK(fpak_argv(&r, argv, buf, 64) < 0);                      /* no room: refused, never cut short */

    /* every wildcard covering a never-granted or LordOS-served name is cleared too (Claude Security F2) */
    CHECK(!has(argv, "--no-talk-name=org.*") && has(argv, "--no-talk-name=org.freedesktop.*") &&
          has(argv, "--no-talk-name=org.freedesktop.secrets.*") && has(argv, "--no-talk-name=org.freedesktop.systemd1.*") &&
          has(argv, "--no-talk-name=org.kde.StatusNotifierWatcher.*") && has(argv, "--no-talk-name=org.freedesktop.portal.*"));
    CHECK(idx(argv, "--talk-name=org.freedesktop.Notifications") > idx(argv, "--no-talk-name=org.freedesktop.*"));
    /* org.freedesktop.portal.Flatpak is talked to (lord-server serves it, E9), never owned */
    CHECK(has(argv, "--talk-name=org.freedesktop.portal.Flatpak") && !has(argv, "--no-talk-name=org.freedesktop.portal.Flatpak"));

    /* a Spawn (E9): what the app asks for first, LordOS's options after it, the app's arguments after the id */
    {
        static char *sargv[FPAK_SPAWN_ARGV_MAX], sbuf[65536];
        const char *args[] = { "/usr/libexec/glycin-loaders/2+/glycin-svg", "--dbus-fd", "3", "--filesystem=host", NULL };
        const char *env[] = { "RUST_LOG=debug", NULL };
        FpakSpawn sp = { .flags = FPAK_SPAWN_SANDBOX | FPAK_SPAWN_WATCH_BUS, .args = args, .env = env, .instance_fd = -1 };
        r.restricted = FW_R_NO_NETWORK;
        int m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
        CHECK(m > 8 && has(sargv, "--sandbox") && has(sargv, "--no-session-bus") && has(sargv, "--no-a11y-bus"));
        CHECK(has(sargv, "--command=/usr/libexec/glycin-loaders/2+/glycin-svg") && has(sargv, "--env=RUST_LOG=debug"));
        int id_at = idx(sargv, "org.gnome.Calculator");
        CHECK(id_at > 0 && idx(sargv, "--filesystem=host") > id_at && !strcmp(sargv[m - 1], "--filesystem=host"));
        CHECK(idx(sargv, "--dbus-fd") == id_at + 1);
        /* LordOS's restrictions and never-granted options come after what the app asked for */
        CHECK(idx(sargv, "--unshare=network") > idx(sargv, "--sandbox") && idx(sargv, "--nosocket=session-bus") > idx(sargv, "--command=/usr/libexec/glycin-loaders/2+/glycin-svg"));
        sp.flags = FPAK_SPAWN_SANDBOX;
        sp.sandbox_flags = FPAK_SANDBOX_SHARE_DISPLAY | FPAK_SANDBOX_SHARE_GPU | FPAK_SANDBOX_ALLOW_DBUS;
        r.x11 = 0;
        m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
        CHECK(has(sargv, "--socket=wayland") && has(sargv, "--device=dri") && has(sargv, "--session-bus"));
        CHECK(idx(sargv, "--nosocket=fallback-x11") > idx(sargv, "--socket=fallback-x11"));   /* no X: the later one wins */
        r.x11 = 1;
        sp.flags = FPAK_SPAWN_EXPOSE_PIDS; sp.sandbox_flags = 0; sp.parent_pid = 7;
        m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
        CHECK(has(sargv, "--parent-pid=7") && has(sargv, "--parent-expose-pids") && !has(sargv, "--sandbox"));
        sp.parent_pid = 0;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);                         /* no parent to expose to */
        sp.flags = 0;
        const char *expose[] = { "glycin", NULL }, *bad_expose[] = { "../.ssh", NULL };
        sp.expose = expose;                    /* sandbox-expose isn't served at all (Claude Security F1): a link there */
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.expose = bad_expose;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.expose = NULL;
        sp.expose_ro = expose;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.expose_ro = NULL;
        sp.flags = 1u << 12;                                                                  /* an unknown flag */
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.flags = 0;
        /* (security scan 0.8.9.6.3, F5) the folders the person let the app change: a Spawn of the app gets them, a
         * sub-sandbox (SANDBOX: glycin's decoders, zypak's renderers) never; fpspawn.c leaves them out, fpak refuses them */
        {
            const char *fo[] = { "/home/a/Projects", NULL };
            int x11 = r.x11;
            r.x11 = 0;
            r.folders = fo;
            m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
            CHECK(m > 0 && has(sargv, "--filesystem=/home/a/Projects") && !has(sargv, "--sandbox"));
            sp.flags = FPAK_SPAWN_SANDBOX;
            CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);                     /* a sub-sandbox with folders: refused */
            sp.sandbox_flags = FPAK_SANDBOX_SHARE_DISPLAY | FPAK_SANDBOX_SHARE_GPU;
            CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);                     /* whatever else it shares */
            r.folders = NULL;
            m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
            int fsb = 0, id_s = idx(sargv, "org.gnome.Calculator");
            for (int i = 0; i < m && i < id_s; i++) if (!strncmp(sargv[i], "--filesystem=", 13)) fsb = 1;
            CHECK(m > 0 && has(sargv, "--sandbox") && id_s > 0 && !fsb);                         /* without them: no --filesystem at all */
            sp.flags = 0;
            sp.sandbox_flags = 0;
            r.x11 = x11;
        }
        const char *bad_env[] = { "1X=y", NULL }, *nl_env[] = { "X=a\n--filesystem=host", NULL };
        sp.env = bad_env;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.env = nl_env;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.env = env;
        sp.cwd = "/app/../home";
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.cwd = "relative";
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.cwd = "/app/..data";                                                              /* a name, not ".." */
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) > 0);
        sp.cwd = NULL;
        const char *empty[] = { "", NULL };
        sp.args = empty;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.args = args;
        r.opened = "/home/a/x";                                                               /* never both */
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        r.opened = NULL;
        /* Steam's usr-fd / app-fd (approved 2026-11-22): placed numbers, never 1/2, never both the same, never with an
         * empty /app */
        sp.flags = FPAK_SPAWN_SHARE_PIDS; sp.parent_pid = 3; sp.usr_fd = 11; sp.app_fd = 12;
        m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
        CHECK(m > 0 && has(sargv, "--usr-fd=11") && has(sargv, "--app-fd=12") && idx(sargv, "--usr-fd=11") < idx(sargv, "org.gnome.Calculator"));
        sp.app_fd = 11;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.app_fd = 2;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.app_fd = 12; sp.flags |= FPAK_SPAWN_EMPTY_APP;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.app_fd = 0; sp.usr_fd = 2000;
        CHECK(fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf) < 0);
        sp.usr_fd = 0; sp.flags = 0; sp.parent_pid = 0;
        m = fpak_spawn_argv(&r, &sp, sargv, sbuf, sizeof sbuf);
        CHECK(m > 0 && !has(sargv, "--usr-fd=0"));
        for (int i = 0; sargv[i]; i++) CHECK(strncmp(sargv[i], "--usr-fd", 8) && strncmp(sargv[i], "--app-fd", 8));
        r.restricted = 0;
    }

    /* which folders Steam's usr-fd / app-fd may be: inside its own data folder, on the same mount, no link out */
    {
        char h[512], p[1400];
        snprintf(h, sizeof h, "%s/steamhome", root);
        mkdir(h, 0755);
        static const char *const dirs[] = { "/.var", "/.var/app", "/.var/app/" FPAK_STEAM_ID, "/.var/app/" FPAK_STEAM_ID "/rt",
                                            "/.var/app/" FPAK_STEAM_ID "/rt/usr", "/.var/app/org.other.App", "/.var/app/org.other.App/usr",
                                            "/outside", NULL };
        for (int i = 0; dirs[i]; i++) { snprintf(p, sizeof p, "%s%s", h, dirs[i]); mkdir(p, 0755); }
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/escape", h, FPAK_STEAM_ID);
        char t[700];
        snprintf(t, sizeof t, "%s/outside", h);
        if (symlink(t, p)) {}
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/file", h, FPAK_STEAM_ID);
        FILE *f = fopen(p, "w"); if (f) fclose(f);
        int fd;
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/usr", h, FPAK_STEAM_ID);
        fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        fd = open(p, O_PATH | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        snprintf(p, sizeof p, "%s/.var/app/%s", h, FPAK_STEAM_ID);
        fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        snprintf(p, sizeof p, "%s/.var/app/org.other.App/usr", h);               /* another app's folder */
        fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/escape", h, FPAK_STEAM_ID);     /* a link out, followed when opened */
        fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/file", h, FPAK_STEAM_ID);       /* not a folder */
        fd = open(p, O_RDONLY | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        fd = open(p, O_RDWR | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        fd = open("/usr", O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, h)); if (fd >= 0) close(fd);
        CHECK(!fpak_steam_fd_ok(-1, h));
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/usr", h, FPAK_STEAM_ID);
        fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, "relative")); if (fd >= 0) close(fd);
        snprintf(t, sizeof t, "%s/nolink", root);                                  /* Steam's folder through a link: no root */
        mkdir(t, 0755);
        snprintf(p, sizeof p, "%s/home2", t);
        if (symlink(h, p)) {}
        snprintf(p, sizeof p, "%s/.var/app/%s/rt/usr", h, FPAK_STEAM_ID);
        snprintf(t, sizeof t, "%s/nolink/home2", root);
        fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); CHECK(fd >= 0 && !fpak_steam_fd_ok(fd, t)); if (fd >= 0) close(fd);
    }

    /* refs and the closed list of management commands (E3) */
    CHECK(fpak_ref_ok("app/org.gnome.Calculator/x86_64/stable", "x86_64"));
    CHECK(!fpak_ref_ok("runtime/org.gnome.Platform/x86_64/48", "x86_64"));           /* never a runtime */
    CHECK(!fpak_ref_ok("app/org.gnome.Calculator/aarch64/stable", "x86_64"));
    CHECK(!fpak_ref_ok("app/org.gnome.Calculator/x86_64/stable/x", "x86_64"));
    CHECK(!fpak_ref_ok("app/org.gnome.Calculator/x86_64", "x86_64"));
    CHECK(!fpak_ref_ok("app/../x86_64/stable", "x86_64"));
    CHECK(!fpak_ref_ok("app/org.gnome.Calculator/x86_64/--no-gpg-verify", "x86_64"));
    CHECK(!fpak_ref_ok("app/org.gnome.Calculator/x86_64/", "x86_64"));
    n = fpak_cmd_argv(FPAK_CMD_INSTALL, "app/org.gnome.Calculator/x86_64/stable", "x86_64", argv, buf, sizeof buf);
    CHECK(n == 7 && !strcmp(argv[0], "/usr/bin/flatpak") && !strcmp(argv[1], "install") && !strcmp(argv[5], "flathub") &&
          !strcmp(argv[6], "app/org.gnome.Calculator/x86_64/stable") && has(argv, "--user") && has(argv, "--noninteractive"));
    CHECK(fpak_cmd_argv(FPAK_CMD_INSTALL, NULL, "x86_64", argv, buf, sizeof buf) < 0);               /* a ref is needed */
    CHECK(fpak_cmd_argv(FPAK_CMD_INSTALL, "flathub", "x86_64", argv, buf, sizeof buf) < 0);
    CHECK(fpak_cmd_argv(FPAK_CMD_APPSTREAM, "app/org.gnome.Calculator/x86_64/stable", "x86_64", argv, buf, sizeof buf) < 0);
    n = fpak_cmd_argv(FPAK_CMD_REMOTE_DELETE, NULL, "x86_64", argv, buf, sizeof buf);
    CHECK(n == 5 && !strcmp(argv[1], "remote-delete") && !strcmp(argv[2], "--user") && !strcmp(argv[4], "flathub") && !argv[5]);
    CHECK(fpak_cmd_argv(FPAK_CMD_REMOTE_DELETE, "app/org.gnome.Calculator/x86_64/stable", "x86_64", argv, buf, sizeof buf) < 0);   /* only Flathub, no ref */
    n = fpak_cmd_argv(FPAK_CMD_REMOTE_ADD, NULL, "x86_64", argv, buf, sizeof buf);
    CHECK(n > 0 && !strcmp(argv[n - 1], FPAK_REPO_FILE) && has(argv, "--from") && !has(argv, "--no-gpg-verify"));
    n = fpak_cmd_argv(FPAK_CMD_UPDATE, NULL, "x86_64", argv, buf, sizeof buf);
    CHECK(n > 0 && !strcmp(argv[n - 1], "-y"));
    n = fpak_cmd_argv(FPAK_CMD_UPDATE, "app/org.gnome.Calculator/x86_64/stable", "x86_64", argv, buf, sizeof buf);
    CHECK(n > 0 && !strcmp(argv[n - 1], "app/org.gnome.Calculator/x86_64/stable"));
    CHECK(fpak_cmd_argv(FPAK_CMD_COUNT, NULL, "x86_64", argv, buf, sizeof buf) < 0 && fpak_cmd_argv(-1, NULL, "x86_64", argv, buf, sizeof buf) < 0);
    for (int c = 0; c < FPAK_CMD_COUNT; c++) {                                       /* never a relaxed check */
        int m = fpak_cmd_argv(c, c == FPAK_CMD_INFO || c == FPAK_CMD_INSTALL || c == FPAK_CMD_UNINSTALL ? "app/a.b.C/x86_64/stable" : NULL,
                              "x86_64", argv, buf, sizeof buf);
        CHECK(m > 0 && !has(argv, "--no-gpg-verify") && !has(argv, "--system") && has(argv, "--user"));
    }

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) {}
    /* Peer on the Spawn portal: Ping with or without the interface, GetMachineId, nothing else */
    CHECK(fpak_bus_peer("org.freedesktop.DBus.Peer", "Ping") == 1);
    CHECK(fpak_bus_peer(NULL, "Ping") == 1);
    CHECK(fpak_bus_peer("org.freedesktop.DBus.Peer", "GetMachineId") == 2);
    CHECK(fpak_bus_peer("org.freedesktop.portal.Flatpak", "Ping") == 0);
    CHECK(fpak_bus_peer("org.freedesktop.DBus.Peer", "Spawn") == 0);
    CHECK(fpak_bus_peer(NULL, "Spawn") == 0);
    CHECK(fpak_bus_peer("org.freedesktop.DBus.Peer", NULL) == 0);
    printf("fpak-test: %d passed, %d failed\n", pass, failc);
    return failc != 0;
}
