/* launchid_test.c — sec/launchid.c: only the very process that was started for an app is that app, and what may be recorded */
#include "../src/sec/launchid.h"
#include "../src/wl/toolkitenv.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static int pidfd(int pid) { return (int)syscall(SYS_pidfd_open, pid, 0); }
static int start(const char *prog, char *const *argv) {
    int pid = fork();
    if (pid == 0) { execv(prog, argv); _exit(127); }
    usleep(150000);
    return pid;
}
static void end(int pid) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
static int who(int pid, char *out) { int f = pidfd(pid), r = launchid_of(pid, f, out, 128); if (f >= 0) close(f); return r; }

/* the packages: "chrome"'s entry came with sleep */
static int asked_own;
int launchid_own(const char *app, const char *exe) { asked_own++; return !strcmp(app, "chrome") && !strcmp(exe, "/usr/bin/sleep"); }

static const char *sdir;
/* a file with that first line: what launchid_script says of it */
static int script(const char *line) {
    char f[160];
    snprintf(f, sizeof f, "%s/s", sdir);
    FILE *o = fopen(f, "w");
    if (!o) return -9;
    fprintf(o, "%s\nexec /usr/bin/sleep 30\n", line);
    fclose(o);
    int r = launchid_script(f);
    unlink(f);
    return r;
}
static int path_is(const char *p) { char e[512]; snprintf(e, sizeof e, "PATH=%s", p); char *env[] = { "HOME=/x", e, NULL }; return launchid_path_ok(env); }

int main(void) {
    char out[128], *none[] = { NULL }, *sl[] = { "sleep", "30", NULL };
    char dir[] = "/tmp/launchid-XXXXXX", p[128], cp[256];
    if (!mkdtemp(dir)) return 1;

    /* ---- what may be recorded ---- */
    CHECK(launchid_may(1, "/usr/bin/sleep", "/usr/bin/sleep", none));
    CHECK(launchid_may(1, "sleep", "/usr/bin/sleep", none));
    CHECK(!launchid_may(0, "sleep", "/usr/bin/sleep", none));                   /* an entry in the home folder */
    static const char *const through[] = { "env", "/usr/bin/env", "sh", "/bin/sh", "bash", "flatpak", "/usr/bin/flatpak", "pkexec", "xdg-open",
                                           "python3", "python3.13", "node", "java", "systemd-run", NULL };
    for (int i = 0; through[i]; i++) CHECK(!launchid_may(1, through[i], "/usr/bin/sleep", none));
    CHECK(!launchid_may(1, "sleep", "/usr/bin/bash", none));                    /* found as a shell */
    static const char *const vars[] = { "LD_PRELOAD=/x.so", "LD_LIBRARY_PATH=/x", "LD_AUDIT=/x", "GTK_MODULES=x", "GTK_PATH=/x", "GIO_EXTRA_MODULES=/x",
                                        "NODE_OPTIONS=--require=/x", "ELECTRON_RUN_AS_NODE=1", "CHROME_USER_DATA_DIR=/x", "CHROMIUM_FLAGS=--x", "PYTHONPATH=/x",
                                        "GCONV_PATH=/x", "LOCPATH=/x", "NLSPATH=/x", "GETCONF_DIR=/x", "GLIBC_TUNABLES=x", "SHELLOPTS=xtrace", "BASHOPTS=x", "PS4=$(x)",
                                        "BASH_FUNC_ls%%=() { x; }", "OBS_PLUGINS_PATH=/x", "LADSPA_PATH=/x", "LV2_PATH=/x", "LIBVA_DRIVER_NAME=x", "MESA_LOADER_DRIVER_OVERRIDE=x",
                                        "VDPAU_DRIVER_PATH=/x", "__GLX_VENDOR_LIBRARY_NAME=x", "__EGL_VENDOR_LIBRARY_DIRS=/x", "GI_TYPELIB_PATH=/x", "FREI0R_PATH=/x", "SPA_PLUGIN_DIR=/x",
                                        "PIPEWIRE_CONFIG_DIR=/x", "LIBDECOR_PLUGIN_DIR=/x", "KRB5_CONFIG=/x", "PERL5OPT=-Mx", "BASH_ENV=/x", "ENV=/x", "VK_ADD_LAYER_PATH=/x", "GST_PLUGIN_PATH=/x", NULL };
    for (int i = 0; vars[i]; i++) {
        char *e[] = { "HOME=/home/x", (char *)vars[i], "LANG=C", NULL };
        CHECK(!launchid_env_ok(e) && !launchid_may(1, "sleep", "/usr/bin/sleep", e));
    }
    char *plain[] = { "HOME=/home/x", "PATH=/usr/bin", "LANG=es_AR.UTF-8", "WAYLAND_DISPLAY=wayland-0", "XDG_SESSION_TYPE=wayland", "GTK_THEME=Adwaita", "ENVIRONMENT=x",
                      "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus", NULL };
    CHECK(launchid_env_ok(plain));
    /* what the session itself sets for every program (wl/toolkitenv.h): with it refused, no program would ever be told apart */
    clearenv();
    for (int i = 0; plain[i]; i++) putenv(plain[i]);
    toolkit_env();
    CHECK(environ[8] && launchid_env_ok(environ) && launchid_may(1, "sleep", "/usr/bin/sleep", environ));
    setenv("MOZ_ENABLE_WAYLAND", "0", 1);
    CHECK(!launchid_env_ok(environ));                           /* only the session's own value */
    setenv("MOZ_ENABLE_WAYLAND", "1", 1);
    setenv("MOZ_GMP_PATH", "/tmp/x", 1);
    CHECK(!launchid_env_ok(environ));
    unsetenv("MOZ_GMP_PATH");
    setenv("PATH", "/usr/bin:/bin", 1);
    static const char *const in[] = { "/usr/bin/python3.13", "/bin/bash", "/usr/bin/perl5.40", "/usr/lib64/ld-linux-x86-64.so.2", "/usr/bin/node", "/x/electron", NULL };
    for (int i = 0; in[i]; i++) CHECK(launchid_interpreter(in[i]));
    static const char *const notin[] = { "/opt/google/chrome/chrome", "/usr/lib/firefox-esr/firefox-esr", "/usr/bin/obs", "/usr/bin/shotwell", "/usr/bin/R-studio", "/usr/bin/envision", NULL };
    for (int i = 0; notin[i]; i++) CHECK(!launchid_interpreter(notin[i]));

    /* ---- whose the file is ---- */
    snprintf(p, sizeof p, "%s/sleep", dir);
    snprintf(cp, sizeof cp, "cp /usr/bin/sleep %s", p);
    CHECK(system(cp) == 0);
    CHECK(launchid_root_only("/usr/bin/sleep") && !launchid_root_only(p) && !launchid_root_only("/usr/bin") && !launchid_root_only("sleep") &&
          !launchid_root_only("/usr/bin/no-such-program") && !launchid_root_only(NULL));
    char lk[128];
    snprintf(lk, sizeof lk, "%s/link", dir);
    CHECK(symlink("/usr/bin/sleep", lk) == 0 && !launchid_root_only(lk));       /* root's file through a link of someone else's */
    CHECK(!launchid_may(1, p, p, none));

    /* ---- scripts: only a plain shell's ---- */
    sdir = dir;
    static const char *const plain_sh[] = { "#!/bin/sh", "#! /bin/sh", "#!/bin/bash", "#!/usr/bin/bash", "#!/usr/bin/dash", "#!/bin/sh -e", "#!/bin/bash -eu", NULL };
    for (int i = 0; plain_sh[i]; i++) if (script(plain_sh[i]) != 1) { fails++; printf("FAIL %s\n", plain_sh[i]); } else checks++;
    static const char *const other[] = { "#!/usr/bin/python3", "#!/usr/bin/python3 -E", "#!/usr/bin/env python3", "#!/usr/bin/env bash", "#!/usr/bin/perl", "#!/bin/bash -l", "#!/bin/bash --login",
                                         "#!/bin/bash -i", "#!/bin/bash --rcfile /x", "#!/bin/bash --", "#!/bin/sh -", "#!/usr/bin/sleep", "#!/home/x/bash", "#!bash", "#!", "#!/no/such/sh", NULL };
    for (int i = 0; other[i]; i++) if (script(other[i]) != -1) { fails++; printf("FAIL %s\n", other[i]); } else checks++;
    CHECK(launchid_script("/usr/bin/sleep") == 0 && launchid_script("/no/such") == 0);
    char own_sh[160], line[200];
    snprintf(own_sh, sizeof own_sh, "%s/sh", dir);
    CHECK(symlink("/bin/sh", own_sh) == 0);
    snprintf(line, sizeof line, "#!%s", own_sh);
    CHECK(script(line) == -1);                                                  /* a shell found through a folder of someone else's */
    unlink(own_sh);
    char *root_path[] = { "PATH=/usr/bin:/bin", NULL }, hp[200], *home_path[] = { hp, NULL };
    snprintf(hp, sizeof hp, "PATH=%s/bin:/usr/bin", dir);
    if (access("/usr/bin/ldd", X_OK) == 0) {                                    /* a real one of root's (libc-bin) */
        CHECK(launchid_may(1, "ldd", "/usr/bin/ldd", root_path) == LAUNCHID_SCRIPT);
        CHECK(!launchid_may(1, "ldd", "/usr/bin/ldd", home_path));
    }
    if (launchid_root_only("/usr/bin/debconf") && launchid_script("/usr/bin/debconf") == -1) CHECK(!launchid_may(1, "debconf", "/usr/bin/debconf", root_path));    /* a real one of another interpreter */
    CHECK(launchid_may(1, "sleep", "/usr/bin/sleep", home_path) == 1);          /* no script: it isn't looked for there */
    CHECK(path_is("/usr/local/bin:/usr/bin:/bin:/usr/games:/usr/lib/lordos/fallback-bin") && path_is("/usr/bin") && path_is("/usr/no/such/folder") && launchid_path_ok(none));
    CHECK(!path_is(dir) && !path_is("/usr/bin:/tmp") && !path_is("bin:/usr/bin") && !path_is("/usr/bin:") && !path_is("") && !path_is(".") && !path_is("/usr/bin::/bin"));
    snprintf(line, sizeof line, "/usr/bin:%s/not/yet", dir);
    CHECK(!path_is(line));

    /* ---- the process ---- */
    int a = start("/usr/bin/sleep", sl), b = start("/usr/bin/sleep", sl);
    CHECK(who(a, out) == -1 && !out[0]);
    launchid_add(pidfd(a), "org.example.App", "/usr/bin/sleep");
    CHECK(launchid_count() == 1);
    CHECK(who(a, out) == 0 && !strcmp(out, "desktop:org.example.App"));
    CHECK(who(b, out) == -1 && !out[0]);                                        /* the same program, started by another */
    int fa = pidfd(a), fb = pidfd(b);
    CHECK(launchid_of(a, fb, out, sizeof out) == -1 && launchid_of(b, fa, out, sizeof out) == -1);       /* pid and pidfd disagree */
    CHECK(launchid_of(a, -1, out, sizeof out) == -1 && launchid_of(0, fa, out, sizeof out) == -1);
    int nofd = open("/dev/null", O_RDONLY);
    CHECK(launchid_of(a, nofd, out, sizeof out) == -1);
    close(nofd);
    char small[8];
    CHECK(launchid_of(a, fa, small, sizeof small) == -1 && !small[0]);          /* never a name cut short */
    end(a);
    CHECK(launchid_of(a, fa, out, sizeof out) == -1 && launchid_count() == 0);  /* it ended: nobody, whoever gets its pid */
    close(fa); close(fb);

    /* started as the app, but it runs a file that isn't root's; or an interpreter */
    int c = start(p, sl);
    launchid_add(pidfd(c), "home", p);
    CHECK(who(c, out) == -1);
    end(c);
    char *sh[] = { "bash", "-c", "read x < /dev/zero", NULL };
    char *loop[] = { "bash", "-c", "while :; do read -t 5 x; done", NULL };
    (void)sh;
    int d = start("/usr/bin/bash", loop);
    launchid_add(pidfd(d), "shell", "/usr/bin/sleep");
    CHECK(who(d, out) == -1);
    end(d);
    /* a script that becomes a program (Chrome's), in the same process */
    char scr[128];
    snprintf(scr, sizeof scr, "%s/start", dir);
    FILE *f = fopen(scr, "w");
    if (f) { fputs("#!/bin/bash\nsleep 1\nexec -a app /usr/bin/sleep \"$@\"\n", f); fchmod(fileno(f), 0755); fclose(f); }
    char *sa[] = { "start", "30", NULL };
    int g = start(scr, sa);
    launchid_add(pidfd(g), "chrome", scr);
    CHECK(who(g, out) == -1);                                                   /* still the script */
    usleep(1300000);
    int n0 = asked_own;
    CHECK(who(g, out) == 0 && !strcmp(out, "desktop:chrome"));
    CHECK(asked_own == n0 + 1 && who(g, out) == 0 && asked_own == n0 + 1);      /* the packages are asked once for one file */
    end(g);
    /* the same script of another app: what it became isn't of that app's package */
    int g2 = start(scr, sa);
    launchid_add(pidfd(g2), "other", scr);
    usleep(1300000);
    CHECK(who(g2, out) == -1 && !out[0]);
    end(g2);
    /* a program that became another one of root's: not the one that was started, and not of its package */
    char *tl[] = { "tail", "-f", "/dev/null", NULL };
    int k = start("/usr/bin/tail", tl);
    launchid_add(pidfd(k), "org.example.App", "/usr/bin/sleep");
    CHECK(who(k, out) == -1 && !out[0]);
    end(k);
    /* many: the oldest goes, never a wrong one */
    int first = start("/usr/bin/sleep", sl);
    launchid_add(pidfd(first), "first", "/usr/bin/sleep");
    for (int i = 0; i < 300; i++) launchid_add(pidfd(b), "many", "/usr/bin/sleep");
    CHECK(launchid_count() == 256 && who(first, out) == -1 && who(b, out) == 0 && !strcmp(out, "desktop:many"));
    end(first); end(b);
    CHECK(launchid_count() == 0);
    launchid_add(-1, "x", "/usr/bin/sleep");
    launchid_add(open("/dev/null", O_RDONLY), "x", "/usr/bin/sleep");
    CHECK(launchid_count() == 0);
    int fds = 0;
    for (int i = 3; i < 64; i++) if (fcntl(i, F_GETFD) >= 0) fds++;
    CHECK(fds <= 2);                                                            /* nothing left open */
    unlink(p); unlink(lk); unlink(scr); rmdir(dir);
    printf("launchid-test: %d/%d\n", checks - fails, checks);
    return fails != 0;
}
