/* launchid.c — see launchid.h */
#include "launchid.h"

#include <ctype.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define MAX_LAUNCHES 256
#define APP_MAX 180

typedef struct { int fd, pid, script; char app[APP_MAX], real[PATH_MAX]; dev_t dev; ino_t ino; } Launch;   /* dev, ino: a file launchid_own said yes to */
static Launch launches[MAX_LAUNCHES];           /* the oldest first */
static int nlaunches;

static const char *base_of(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }

/* a name, or a name with a version after it: python, python3, python3.13 */
static int named(const char *b, const char *want) {
    size_t n = strlen(want);
    if (strncmp(b, want, n)) return 0;
    for (const char *p = b + n; *p; p++) if (!isdigit((unsigned char)*p) && *p != '.' && *p != '-') return 0;
    return 1;
}

int launchid_interpreter(const char *path) {
    static const char *const names[] = {
        "sh", "bash", "rbash", "dash", "zsh", "ksh", "mksh", "lksh", "csh", "tcsh", "bsd-csh", "fish", "busybox", "env",
        "python", "pypy", "perl", "ruby", "node", "nodejs", "deno", "bun", "electron", "java", "php", "lua", "luajit", "tclsh", "wish",
        "gjs", "gjs-console", "guile", "mono", "mono-sgen", "dotnet", "wine", "wine64", "Rscript", "R", "awk", "gawk", "mawk",
        "gdb", "valgrind", "strace", "script", "xterm", NULL };
    const char *b = base_of(path);
    if (!strncmp(b, "ld-", 3) || !strncmp(b, "ld.so", 5) || !strncmp(b, "qemu-", 5)) return 1;    /* it runs the file it is given */
    for (int i = 0; names[i]; i++) if (named(b, names[i])) return 1;
    return 0;
}

/* what starts something else that the entry only names */
static int starter(const char *argv0) {
    static const char *const names[] = { "flatpak", "pkexec", "sudo", "su", "xdg-open", "gio", "gtk-launch", "dbus-run-session", "dbus-launch",
                                         "systemd-run", "setsid", "nohup", "nice", "ionice", "timeout", "bwrap", "unshare", "nsenter", NULL };
    const char *b = base_of(argv0);
    for (int i = 0; names[i]; i++) if (!strcmp(b, names[i])) return 1;
    return launchid_interpreter(argv0);
}

int launchid_env_ok(char *const *env) {
    /* what loads code from where it says, or changes what a start script runs. The session's own are none of these: root
     * makes them (remote/sess.c); a lord-server started by hand (startlordos) has the person's */
    static const char *const prefix[] = { "LD_", "GCONV_PATH", "GETCONF_DIR", "LOCPATH", "NLSPATH", "GLIBC_TUNABLES", "SHELLOPTS", "BASHOPTS", "PS4", "GTK_MODULES", "GTK3_MODULES", "GTK_PATH", "GTK_EXE_PREFIX", "GTK_DATA_PREFIX", "GTK_IM_MODULE_FILE",
                                          "GDK_PIXBUF_MODULE", "GIO_EXTRA_MODULES", "GIO_MODULE_DIR", "GIO_USE_", "NODE_", "ELECTRON_", "CHROME_", "CHROMIUM_",
                                          "PYTHON", "PERL", "RUBY", "JAVA_TOOL_OPTIONS", "_JAVA_OPTIONS", "JDK_JAVA_OPTIONS", "LUA_", "BASH_", "ENV=",
                                          "VK_", "GST_PLUGIN", "GST_REGISTRY", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML2_IMPORT_PATH",
                                          "QML_IMPORT_PATH", "LIBGL_DRIVERS_PATH", "LIBVA_DRIVERS_PATH", "GBM_BACKENDS_PATH", "__EGL_VENDOR_", "ALSA_CONFIG_",
                                          "PIPEWIRE_MODULE_DIR", "PIPEWIRE_CONFIG", "SPA_", "MESA_LOADER", "LIBVA_DRIVER", "VDPAU_DRIVER", "__GLX_VENDOR", "OCL_ICD_",
                                          "OPENCL_", "LIBDECOR_PLUGIN_DIR", "OBS_PLUGINS", "LADSPA_PATH", "DSSI_PATH", "LV2_PATH", "VST_PATH", "VST3_PATH", "CLAP_PATH",
                                          "FREI0R_PATH", "BABL_PATH", "GEGL_PATH", "MAGICK_", "GI_TYPELIB_PATH", "GJS_PATH", "MONO_", "DOTNET_", "QT_QPA_GENERIC_PLUGINS",
                                          "QTWEBENGINE", "WEBKIT_", "KRB5_CONFIG", "SASL_", "P11_KIT", "PKCS11", "SOFTHSM2_", "MOZ_", "NSS_", "SSLKEYLOGFILE", "OPENSSL_CONF", "OPENSSL_MODULES", NULL };
    for (int i = 0; env && env[i]; i++) {
        if (!strcmp(env[i], "MOZ_ENABLE_WAYLAND=1")) continue;       /* every LordOS session has it (wl/toolkitenv.h) */
        for (int k = 0; prefix[k]; k++) if (!strncmp(env[i], prefix[k], strlen(prefix[k]))) return 0;
    }
    return 1;
}

static int root_owned(const struct stat *s) { return s->st_uid == 0 && !(s->st_mode & (S_IWGRP | S_IWOTH)); }

/* every folder of an absolute path, up to / */
static int root_folders(const char *path) {
    char d[PATH_MAX];
    if (path[0] != '/' || snprintf(d, sizeof d, "%s", path) >= (int)sizeof d) return 0;
    for (;;) {
        char *s = strrchr(d, '/');
        if (s == d) s[1] = 0; else *s = 0;
        struct stat st;
        if (lstat(d, &st) || !S_ISDIR(st.st_mode) || !root_owned(&st)) return 0;
        if (s == d) return 1;
    }
}

int launchid_root_only(const char *path) {
    char real[PATH_MAX];
    struct stat st;
    /* the path as written too: a link in a folder of someone else's could point elsewhere next time */
    char dir[PATH_MAX];
    if (!path || path[0] != '/' || !realpath(path, real) || snprintf(dir, sizeof dir, "%s", path) >= (int)sizeof dir) return 0;
    *strrchr(dir, '/') = 0;
    char rdir[PATH_MAX], probe[PATH_MAX + 4];
    if (!realpath(dir[0] ? dir : "/", rdir)) return 0;
    snprintf(probe, sizeof probe, "%s/x", strcmp(rdir, "/") ? rdir : "");
    return !stat(real, &st) && S_ISREG(st.st_mode) && root_owned(&st) && root_folders(real) && root_folders(probe);
}

/* the "#!" line of a file: 1 it is a script, its program's path as written in in and what follows it in arg; 0 it is none */
static int script_of(const char *path, char *in, size_t n, char *arg, size_t an) {
    char b[512];
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t l = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    if (l < 2 || b[0] != '#' || b[1] != '!') return 0;
    b[l] = 0;
    b[strcspn(b, "\r\n")] = 0;
    char *p = b + 2 + strspn(b + 2, " \t");
    size_t w = strcspn(p, " \t");
    snprintf(in, n, "%.*s", (int)w, p);
    p += w;
    snprintf(arg, an, "%s", p + strspn(p, " \t"));
    return 1;
}

/* A start script of a plain shell: sh, dash or bash by a path of root's, with no option but -e, -u and -x. */
static int plain_shell(const char *in, const char *arg) {
    char real[PATH_MAX];
    const char *b = base_of(in);
    if (strcmp(b, "sh") && strcmp(b, "dash") && strcmp(b, "bash")) return 0;
    if (arg[0] && (arg[0] != '-' || !arg[1] || arg[1 + strspn(arg + 1, "eux")])) return 0;
    if (!launchid_root_only(in) || !realpath(in, real)) return 0;
    b = base_of(real);
    return !strcmp(b, "sh") || !strcmp(b, "dash") || !strcmp(b, "bash");
}

int launchid_script(const char *path) {
    char in[PATH_MAX], arg[128];
    return !script_of(path, in, sizeof in, arg, sizeof arg) ? 0 : plain_shell(in, arg) ? 1 : -1;
}

/* The folders a start script finds its programs in: root's, or not there yet in a folder of root's. */
int launchid_path_ok(char *const *env) {
    const char *p = NULL;
    for (int i = 0; env && env[i]; i++) if (!strncmp(env[i], "PATH=", 5)) { p = env[i] + 5; break; }
    if (!p) return 1;                           /* the shell's own: /usr/bin and the like */
    for (;;) {
        size_t l = strcspn(p, ":");
        char d[PATH_MAX], real[PATH_MAX], probe[PATH_MAX + 4];
        if (p[0] != '/' || l >= sizeof d) return 0;
        snprintf(d, sizeof d, "%.*s", (int)l, p);
        while (!realpath(d, real)) { char *s = strrchr(d, '/'); if (!s || s == d) return 0; *s = 0; }
        snprintf(probe, sizeof probe, "%s/x", strcmp(real, "/") ? real : "");
        if (!root_folders(probe)) return 0;
        if (!p[l]) return 1;
        p += l + 1;
    }
}

int launchid_may(int system_entry, const char *argv0, const char *prog, char *const *env) {
    if (!system_entry || !argv0 || !prog || starter(argv0) || starter(prog)) return 0;
    if (!launchid_root_only(prog) || !launchid_env_ok(env)) return 0;
    int script = launchid_script(prog);
    return !script ? 1 : script > 0 && launchid_path_ok(env) ? LAUNCHID_SCRIPT : 0;
}

/* the pid a pidfd names in this pid namespace; -1 when its process ended (and was reaped) or it is no pidfd */
static int pid_of(int fd) {
    char p[64], line[128];
    int pid = -1;
    if (fd < 0) return -1;
    snprintf(p, sizeof p, "/proc/self/fdinfo/%d", fd);
    FILE *f = fopen(p, "re");
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "Pid: %d", &pid) == 1) break;
    if (f) fclose(f);
    return pid > 0 ? pid : -1;
}

static void drop(int i) {
    close(launches[i].fd);
    memmove(&launches[i], &launches[i + 1], sizeof launches[0] * (size_t)(nlaunches - i - 1));
    nlaunches--;
}

static void prune(void) { for (int i = nlaunches; i-- > 0;) if (pid_of(launches[i].fd) != launches[i].pid) drop(i); }

int launchid_count(void) { prune(); return nlaunches; }

void launchid_add(int pidfd, const char *app, const char *prog) {
    int pid = pid_of(pidfd);
    char real[PATH_MAX];
    if (pid < 0 || !app || !app[0] || strlen(app) >= APP_MAX || !prog || !realpath(prog, real)) { if (pidfd >= 0) close(pidfd); return; }
    prune();
    if (nlaunches == MAX_LAUNCHES) drop(0);             /* the oldest: it is asked each time from now on */
    Launch *l = &launches[nlaunches++];
    l->fd = pidfd;
    l->pid = pid;
    snprintf(l->app, sizeof l->app, "%s", app);
    snprintf(l->real, sizeof l->real, "%s", real);
    l->script = launchid_script(real) != 0;
    l->dev = 0;
    l->ino = 0;
}

/* What the process runs now: a file of root's in folders of root's, no interpreter (then the code is another file's), and
 * the app's own: the very program that was started or, as when a start script became a program, one that the Debian package
 * of the app's entry brought. A program updated while it runs keeps its old file, "(deleted)": still root's. */
static int runs_ok(int pid, Launch *l) {
    static const char del[] = " (deleted)";
    char p[48], exe[PATH_MAX];
    struct stat st;
    snprintf(p, sizeof p, "/proc/%d/exe", pid);
    ssize_t n = readlink(p, exe, sizeof exe - 1);
    if (n <= 0 || stat(p, &st) || !S_ISREG(st.st_mode) || !root_owned(&st)) return 0;
    exe[n] = 0;
    if ((size_t)n > sizeof del - 1 && !strcmp(exe + n - (sizeof del - 1), del)) exe[n - (sizeof del - 1)] = 0;
    if (!root_folders(exe) || launchid_interpreter(exe)) return 0;
    if (!l->script && !strcmp(exe, l->real)) return 1;
    if (l->ino && l->dev == st.st_dev && l->ino == st.st_ino) return 1;     /* asked before, the same file */
    if (!launchid_own(l->app, exe)) return 0;
    l->dev = st.st_dev;
    l->ino = st.st_ino;
    return 1;
}

int launchid_of(int pid, int pidfd, char *out, size_t n) {
    if (n) out[0] = 0;
    if (pid <= 0 || pid_of(pidfd) != pid) return -1;
    for (int i = nlaunches; i-- > 0;) {
        Launch *l = &launches[i];
        if (l->pid != pid || pid_of(l->fd) != pid) continue;        /* both pidfds alive with one pid: one process */
        if (!runs_ok(pid, l) || pid_of(pidfd) != pid || pid_of(l->fd) != pid) return -1;
        int w = snprintf(out, n, "desktop:%s", l->app);
        if (w > 0 && (size_t)w < n) return 0;
        if (n) out[0] = 0;
        return -1;
    }
    return -1;
}
