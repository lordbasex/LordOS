/* privbus.h — a test never reaches the desktop it is run on. Twice on 2026-12-29 portal-cast-test was started by hand
 * without dbus-run-session and its requests (a screen share, a file dialog, notifications) went to the running
 * desktop. The bus is not the caller's to remember any more:
 *
 *   privbus_start("x-test")          first thing in main() of a test that speaks on the session bus: starts a bus of its
 *                                    own (dbus-daemon, a private folder, no service files, so nothing can be started by
 *                                    name) and points this process and its children at it; DISPLAY, WAYLAND_DISPLAY,
 *                                    PIPEWIRE_REMOTE and the rest of the session leave the environment. Whatever address
 *                                    it was given is never opened. The bus ends with the process.
 *   privbus_only("x-cli", vm)        for a tool that has to speak on the bus it is given: ends with exit 2 when that is
 *                                    the session's own (/run/user/<uid>/bus, by its name or as the same socket) or when
 *                                    a desktop is already on it: the portal, the notifications or systemd. vm 1: allowed inside a
 *                                    virtual machine, where the end-to-end tests need the real session. No variable turns
 *                                    it off.
 * Needs src/vault/dbus.c linked. Checked by tests/privbus_test.sh. */
#ifndef LORD_TESTS_PRIVBUS_H
#define LORD_TESTS_PRIVBUS_H

#include "../src/vault/dbus.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static pid_t privbus_pid, privbus_owner;
static char privbus_dir[64];

static inline void privbus_end(void) {
    if (!privbus_pid || getpid() != privbus_owner) return;      /* a child of the test's leaves it alone */
    kill(privbus_pid, SIGTERM);
    waitpid(privbus_pid, NULL, 0);
    privbus_pid = 0;
    char p[96];
    static const char *const left[] = { "bus", "bus.conf" };
    for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s/%s", privbus_dir, left[i]); unlink(p); }
    rmdir(privbus_dir);                                         /* stays if the test left something in it */
}

__attribute__((noreturn)) static inline void privbus_stop(const char *name, const char *why) {
    fprintf(stderr, "%s: stopped before doing anything: %s\n", name, why);
    exit(2);
}

static inline void __attribute__((unused)) privbus_start(const char *name) {
    static const char *const session[] = { "DBUS_SESSION_BUS_ADDRESS", "DBUS_STARTER_ADDRESS", "DBUS_STARTER_BUS_TYPE", "DISPLAY", "XAUTHORITY",
                                           "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "PIPEWIRE_REMOTE", "PIPEWIRE_RUNTIME_DIR", "PULSE_SERVER" };
    for (size_t i = 0; i < sizeof session / sizeof *session; i++) unsetenv(session[i]);
    snprintf(privbus_dir, sizeof privbus_dir, "/tmp/lordos-privbus.XXXXXX");
    if (!mkdtemp(privbus_dir)) privbus_stop(name, "no private folder for its own bus");
    char conf[96], addr[128], arg[128];
    snprintf(conf, sizeof conf, "%s/bus.conf", privbus_dir);
    snprintf(addr, sizeof addr, "unix:path=%s/bus", privbus_dir);
    FILE *f = fopen(conf, "wxe");
    if (!f) privbus_stop(name, "can't write its own bus's configuration");
    fprintf(f, "<busconfig><type>session</type><listen>%s</listen><auth>EXTERNAL</auth><policy context=\"default\">"
               "<allow send_destination=\"*\" eavesdrop=\"true\"/><allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>\n", addr);
    fclose(f);
    setenv("XDG_RUNTIME_DIR", privbus_dir, 1);                  /* dbus_connect_session falls back to its "bus" */
    setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
    snprintf(arg, sizeof arg, "--config-file=%s", conf);
    privbus_owner = getpid();
    atexit(privbus_end);
    privbus_pid = fork();
    if (!privbus_pid) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);                       /* a test that crashes takes its bus with it */
        if (getppid() != privbus_owner) _exit(1);
        execlp("dbus-daemon", "dbus-daemon", arg, "--nofork", "--nopidfile", (char *)NULL);
        _exit(127);
    }
    for (int i = 0; i < 500 && privbus_pid > 0; i++) {
        int fd = dbus_connect_session();
        if (fd >= 0) { close(fd); return; }
        if (waitpid(privbus_pid, NULL, WNOHANG) == privbus_pid) privbus_pid = 0;
        usleep(10 * 1000);
    }
    privbus_stop(name, "its own bus didn't start (needs dbus-daemon)");
}

/* the socket path the address (or, without one, $XDG_RUNTIME_DIR/bus) names; "" none */
static inline void privbus_path(char *out, size_t n) {
    const char *a = getenv("DBUS_SESSION_BUS_ADDRESS"), *rt = getenv("XDG_RUNTIME_DIR");
    const char *p = a ? strstr(a, "path=") : NULL;
    out[0] = 0;
    if (p) snprintf(out, n, "%.*s", (int)strcspn(p + 5, ",;"), p + 5);
    else if ((!a || !a[0]) && rt) snprintf(out, n, "%s/bus", rt);
}

/* a virtual machine, by the processor's own flag (x86) or what the firmware's device tree says of its hypervisor */
static inline int privbus_in_vm(void) {
    char line[8192];
    FILE *f = fopen("/proc/cpuinfo", "re");
    int vm = 0;
    while (f && !vm && fgets(line, sizeof line, f)) vm = !strncmp(line, "flags", 5) && strstr(line, " hypervisor") != NULL;
    if (f) fclose(f);
    return vm || !access("/proc/device-tree/hypervisor", F_OK);
}

static inline void __attribute__((unused)) privbus_only(const char *name, int vm) {
    if (vm && privbus_in_vm()) return;
    char path[256], own[64];
    struct stat a, b;
    privbus_path(path, sizeof path);
    snprintf(own, sizeof own, "/run/user/%u/bus", getuid());
    if (!strcmp(path, own) || (path[0] && !stat(path, &a) && !stat(own, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino))
        privbus_stop(name, "this is the session's own bus: run it on a private one (dbus-run-session -- ...)");
    DConn c;
    int fd = dbus_connect_session();
    if (fd < 0) privbus_stop(name, "no session bus: run it on a private one (dbus-run-session -- ...)");
    if (dbus_open(&c, fd, 3000)) privbus_stop(name, "this session bus doesn't answer");
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "ListNames",
               .dest = "org.freedesktop.DBus" };
    DBuf body;
    dw_init(&body);
    uint32_t s = dbus_send(&c, &h, &body);
    dw_free(&body);
    DMsg m;
    int theirs = 1, got = s ? dbus_wait_reply(&c, s, &m, 3000) : -1;       /* no list to read: as if it were theirs */
    if (got == 1 && m.sig && !strcmp(m.sig, "as")) {
        DRd r;
        dr_init(&r, &m);
        size_t end = dr_arr(&r, 4);
        theirs = 0;
        while (!r.err && dr_more(&r, end)) {
            const char *n = dr_str(&r, NULL);
            if (n && (!strcmp(n, "org.freedesktop.portal.Desktop") || !strcmp(n, "org.freedesktop.Notifications") || !strcmp(n, "org.freedesktop.systemd1"))) theirs = 1;
        }
        if (r.err) theirs = 1;
    }
    if (got >= 0) dbus_msg_free(&m);
    dbus_close(&c);
    if (theirs) privbus_stop(name, "a desktop is on this bus (its portal, its notifications or systemd)");
}

#endif
