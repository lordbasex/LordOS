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
                                        "PERL5OPT=-Mx", "BASH_ENV=/x", "ENV=/x", "VK_ADD_LAYER_PATH=/x", "GST_PLUGIN_PATH=/x", NULL };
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
    CHECK(who(g, out) == 0 && !strcmp(out, "desktop:chrome"));
    end(g);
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
