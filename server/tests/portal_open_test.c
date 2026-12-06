/* portal_open_test.c — Linux apps handing files to LordOS (src/ui/portal.c and src/cli/lordopen.c) over a private
 * session bus: OpenURI's OpenFile with an fd, org.freedesktop.FileManager1 (ShowItems, ShowFolders,
 * ShowItemProperties: "Show in folder") and the lord-open program that LordOS's .desktop entries run (GNOME Web's
 * "open the download"). A second connection plays the app, stubs stand in for the shell (hw_emit), and lord-open runs
 * as a child the way GLib starts it. Run by tests/run_suites.sh under dbus-run-session, from server/. */
#include "../src/ui/portal.h"
#include "../src/ui/webask.h"
#include "../src/ui/webalive.h"
#include "../src/vault/dbus.h"
#include "../src/fsops.h"
#include "../src/fplend.h"
#include "../src/cast/castproto.h"
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, passes;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } else passes++; } while (0)

/* the shell: every portal-open and portal-open-gone */
static char last_kind[64], last_json[8192];
static int emits_open, emits_gone;
void hw_emit(const char *kind, const char *json) {
    snprintf(last_kind, sizeof last_kind, "%s", kind);
    snprintf(last_json, sizeof last_json, "%s", json);
    emits_open += !strcmp(kind, "portal-open");
    emits_gone += !strcmp(kind, "portal-open-gone");
}
/* who is in front: the app with the keyboard is fake_app; every asking pid is in fake_app's scope unless it is NULL */
static const char *fake_app = "linux:org.gnome.Epiphany";
int wl_focus_pid(void) { return 1; }
int wl_foreign_surface(const char *h) { (void)h; return 0; }
int appid_of_pid(unsigned pid, char *out, size_t n) {
    if (pid == 1) { snprintf(out, n, "linux:org.gnome.Epiphany"); return 0; }
    if (!fake_app) return 1;
    snprintf(out, n, "%s", fake_app);
    return 0;
}
int appid_running(int (*match)(const char *app, void *u), void *u) { (void)match; (void)u; return 0; }
int appid_of_lineage(unsigned pid, char *out, size_t n) { (void)pid; if (n) out[0] = 0; return -1; }
int appid_exe_name(unsigned pid, char *out, size_t n) { (void)pid; if (n) out[0] = 0; return -1; }
int restrict_blocks(const char *fwid, uint32_t flag) { (void)fwid; (void)flag; return 0; }
int cast_available(void) { return 1; }
int cast_begin(int id, const CastSource *src, int n, int cursor_embedded) { (void)id; (void)src; (void)n; (void)cursor_embedded; return 0; }
void cast_end(int id) { (void)id; }
int cast_remote(int id, uint32_t req) { (void)id; (void)req; return -1; }
void cast_shown(int id) { (void)id; }
int cast_thumb(const CastSource *src, int max) { (void)src; (void)max; return 0; }
int portal_shot_capture(int tag, const CastSource *src, const int *area, const char *path) { (void)tag; (void)src; (void)area; (void)path; return 0; }
int portal_shot_pixel(const CastSource *src, int x, int y, double rgb[3]) { (void)src; (void)x; (void)y; rgb[0] = rgb[1] = rgb[2] = 0; return 0; }
int fplend_lend(unsigned pid, const char *path, int kind, char *out, size_t n) { (void)pid; (void)path; (void)kind; (void)out; (void)n; return 1; }
void webask_attach(DConn *c) { (void)c; }
void webask_call(DConn *c, const DMsg *m) { (void)c; (void)m; }
int webask_reply(DConn *c, const DMsg *m) { (void)c; (void)m; return 0; }
void webalive_attach(DConn *c) { (void)c; }
void webalive_lost(void) {}
int webalive_reply(const DMsg *m) { (void)m; return 0; }
void webask_gone(const char *name) { (void)name; }
void webask_appeared(const char *name) { (void)name; }
void webask_lost(void) {}
void writebus_call(DConn *c, const DMsg *m) { (void)c; (void)m; }
int writebus_reply(DConn *c, const DMsg *m) { (void)c; (void)m; return 0; }
void writebus_gone(const char *name) { (void)name; }
void writebus_lost(void) {}
void handsbus_call(DConn *c, const DMsg *m) { (void)c; (void)m; }
int handsbus_reply(DConn *c, const DMsg *m) { (void)c; (void)m; return 0; }
void handsbus_gone(const char *name) { (void)name; }
void handsbus_lost(void) {}

static DConn app;
static int responses;
static uint32_t last_code = 99;

static void pump(int ms) {
    for (int left = ms; left > 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if (m.type == DBUS_SIGNAL && m.member && !strcmp(m.member, "Response") && m.sig && !strcmp(m.sig, "ua{sv}")) {
                DRd r; dr_init(&r, &m);
                last_code = dr_u32(&r);
                responses++;
            }
            dbus_msg_free(&m);
        }
        dbus_flush(&app);
    }
}

/* a call from the app; err gets the D-Bus error's name ("" when it answered) */
static void call_on(DConn *c, const char *dest, const char *path, const char *iface, const char *member, const char *sig,
                    DBuf *b, int fd, char *err) {
    DHdr h = { .type = DBUS_CALL, .path = path, .iface = iface, .member = member, .dest = dest, .sig = sig };
    uint32_t s = fd >= 0 ? dbus_send_fd(c, &h, b, fd) : dbus_send(c, &h, b);
    dbus_flush(c);
    snprintf(err, 128, "timeout");
    for (int left = 2000; left > 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { c->fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch();
        DMsg m;
        while (dbus_next(c, &m) == 1) {
            int mine = (m.type == DBUS_RETURN || m.type == DBUS_ERROR) && m.reply_serial == s;
            if (mine) snprintf(err, 128, "%s", m.type == DBUS_ERROR ? (m.error ? m.error : "?") : "");
            dbus_msg_free(&m);
            if (mine) { pump(100); return; }
        }
        dbus_flush(c);
    }
}

static void fm(DConn *c, const char *member, const char *const *uris, int n, char *err) {
    DBuf b; dw_init(&b);
    size_t a = dw_arr_begin(&b, 4);
    for (int i = 0; i < n; i++) dw_str(&b, uris[i]);
    dw_arr_end(&b, a);
    dw_str(&b, "");
    call_on(c, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", member, "ass", &b, -1, err);
    dw_free(&b);
}

static void open_file(const char *path, char *err) {
    int fd = open(path, O_PATH | O_CLOEXEC);
    DBuf b; dw_init(&b);
    dw_str(&b, "");
    dw_u32(&b, 0);
    size_t a = dw_arr_begin(&b, 8);
    dw_struct(&b); dw_str(&b, "handle_token"); dw_variant(&b, "s"); dw_str(&b, "t1");
    dw_arr_end(&b, a);
    call_on(&app, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.OpenURI", "OpenFile",
            "sha{sv}", &b, fd, err);
    dw_free(&b);
    if (fd >= 0) close(fd);
}

static int json_id(void) { const char *p = strstr(last_json, "\"id\":"); return p ? atoi(p + 5) : 0; }
static int json_has(const char *s) { return strstr(last_json, s) != NULL; }

static void touch(const char *path, mode_t mode) {
    int fd = open(path, O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, mode);
    if (fd >= 0) { (void)!write(fd, "x\n", 2); fchmod(fd, mode); close(fd); }
}

/* lord-open as GLib runs it: the child's status once the shell answered `code` (-1: never answers) */
static int run_lord_open(const char *arg, int code, int *emitted) {
    int before = emits_open;
    pid_t pid = fork();
    if (pid == 0) {
        execl("build/lord-open", "lord-open", arg, (char *)NULL);
        _exit(127);
    }
    int status = -1, answered = 0;
    for (int left = 5000; left > 0; left -= 10) {
        pump(10);
        if (!answered && emits_open > before && code >= 0) { portal_open_done(json_id(), code); answered = 1; }
        int st;
        if (waitpid(pid, &st, WNOHANG) == pid) { status = WIFEXITED(st) ? WEXITSTATUS(st) : 128; break; }
    }
    if (status < 0) { kill(pid, 9); waitpid(pid, NULL, 0); }
    *emitted = emits_open - before;
    return status;
}

/* lord-open while another program on the bus sends it a Response of its own (code 0, "opened") straight to its
 * connection before the shell answers `code`: the child's status. Every unique name on the bus gets the forged signal
 * on the Request path it would have (the child's pid makes the token), so lord-open's is among them. */
static int run_lord_open_forged(const char *arg, int code, int *emitted) {
    int before = emits_open;
    DConn forger;
    int ffd = dbus_connect_session();
    if (ffd < 0 || dbus_open(&forger, ffd, 2000)) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        execl("build/lord-open", "lord-open", arg, (char *)NULL);
        _exit(127);
    }
    int status = -1, forged = 0, answered = 0;
    for (int left = 5000; left > 0; left -= 10) {
        pump(10);
        if (!forged && emits_open > before) {
            DBuf b; dw_init(&b);
            DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "ListNames",
                       .dest = "org.freedesktop.DBus" };
            uint32_t s = dbus_send(&forger, &h, &b);
            dw_free(&b);
            DMsg m;
            if (s && dbus_wait_reply(&forger, s, &m, 2000) == 1) {
                DRd r; dr_init(&r, &m);
                size_t end = dr_arr(&r, 4);
                while (!r.err && dr_more(&r, end)) {
                    const char *name = dr_str(&r, NULL);
                    if (r.err || !name || name[0] != ':' || !strcmp(name, forger.unique)) continue;
                    char who[256], path[512];
                    size_t w = 0;
                    for (const char *q = name + 1; *q && w + 1 < sizeof who; q++) who[w++] = *q == '.' ? '_' : *q;
                    who[w] = 0;
                    snprintf(path, sizeof path, "/org/freedesktop/portal/desktop/request/%s/lordopen%d_1", who, (int)pid);
                    DBuf sb; dw_init(&sb);
                    dw_u32(&sb, 0);
                    size_t a = dw_arr_begin(&sb, 8); dw_arr_end(&sb, a);
                    DHdr sh = { .type = DBUS_SIGNAL, .path = path, .iface = "org.freedesktop.portal.Request", .member = "Response",
                                .dest = name, .sig = "ua{sv}" };
                    dbus_send(&forger, &sh, &sb);
                    dw_free(&sb);
                }
                dbus_msg_free(&m);
            }
            dbus_flush(&forger);
            forged = 1;
            pump(300);                      /* lord-open has the forged signal by now */
        }
        if (forged && !answered && code >= 0) { portal_open_done(json_id(), code); answered = 1; }
        int st;
        if (waitpid(pid, &st, WNOHANG) == pid) { status = WIFEXITED(st) ? WEXITSTATUS(st) : 128; break; }
    }
    if (status < 0) { kill(pid, 9); waitpid(pid, NULL, 0); }
    dbus_close(&forger);
    *emitted = emits_open - before;
    return status;
}

/* --serve SECONDS: the portal alone on the bus (no test), every portal-open printed and answered "opened", for real
 * clients run by hand next to it (GLib's default handler through lord-open, gdbus, GTK's FileLauncher) */
static int serve(int secs) {
    char *h = getenv("HOME");
    if (!h) return 2;
    fsops_init(h, "tester");
    fake_app = "linux:org.example.Host";
    if (portal_start()) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("serving\n");
    int seen = 0;
    for (int left = secs * 1000; left > 0; left -= 20) {
        struct pollfd p = { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 };
        poll(&p, 1, 20);
        portal_dispatch();
        if (emits_open > seen) {
            seen = emits_open;
            printf("EVENT %s %s\n", last_kind, last_json);
            if (portal_open_still(json_id()) == 1) portal_open_done(json_id(), 0);
            else printf("NOT STILL\n");
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--serve")) return serve(atoi(argv[2]));
    char tmp[] = "/tmp/portal-open-XXXXXX";
    if (!mkdtemp(tmp)) return 2;
    char rp[PATH_MAX], home[256];
    if (!realpath(tmp, rp) || strlen(rp) >= sizeof home) return 2;
    memcpy(home, rp, strlen(rp) + 1);
    setenv("HOME", home, 1);
    fsops_init(home, "tester");
    char dl[512], tgz[1024], spaced[1024], exe[1024], auto_dir[512], launcher[1024];
    snprintf(dl, sizeof dl, "%s/Descargas", home);
    mkdir(dl, 0755);
    snprintf(tgz, sizeof tgz, "%s/linux-7.4-rc5.tar.gz", dl);
    snprintf(spaced, sizeof spaced, "%s/my notes.txt", dl);
    snprintf(exe, sizeof exe, "%s/run.sh", dl);
    touch(tgz, 0644);
    touch(spaced, 0644);
    touch(exe, 0755);
    snprintf(auto_dir, sizeof auto_dir, "%s/.config", home); mkdir(auto_dir, 0755);
    snprintf(auto_dir, sizeof auto_dir, "%s/.config/autostart", home); mkdir(auto_dir, 0755);
    snprintf(launcher, sizeof launcher, "%s/x.desktop", auto_dir);
    touch(launcher, 0644);

    CHECK(portal_start() == 0);
    int fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open_fds(&app, fd, 2000) == 0 && app.unix_fds);
    {
        DBuf b; dw_init(&b);
        dw_str(&b, "type='signal',interface='org.freedesktop.portal.Request'");
        DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "AddMatch", .dest = "org.freedesktop.DBus", .sig = "s" };
        dbus_send(&app, &h, &b); dw_free(&b); dbus_flush(&app);
    }
    char err[128], uri[PATH_MAX + 16];

    /* 1. OpenURI.OpenFile with the download's fd: the shell hears of the file, in front, and the app gets its Response */
    emits_open = 0; responses = 0;
    open_file(tgz, err);
    CHECK(!err[0]);
    CHECK(emits_open == 1 && json_has("\"kind\":\"file\"") && json_has("\"front\":true") && json_has("linux-7.4-rc5.tar.gz"));
    CHECK(portal_open_still(json_id()) == 1);
    portal_open_done(json_id(), 0);
    pump(100);
    CHECK(responses == 1 && last_code == 0);
    /* an executable is never opened, and nothing reaches the shell */
    emits_open = 0;
    open_file(exe, err);
    CHECK(!strcmp(err, "org.freedesktop.portal.Error.NotAllowed") && emits_open == 0);

    /* 2. FileManager1.ShowItems: Files on the folder with the item selected; no Response (it has no Request object) */
    emits_open = 0; responses = 0;
    snprintf(uri, sizeof uri, "file://%s", tgz);
    const char *one[1] = { uri };
    fm(&app, "ShowItems", one, 1, err);
    CHECK(!err[0]);
    CHECK(emits_open == 1 && json_has("\"kind\":\"reveal\"") && json_has("\"front\":true") && json_has("linux-7.4-rc5.tar.gz"));
    portal_open_done(json_id(), 0);
    pump(100);
    CHECK(responses == 0);
    /* an executable may be shown (never opened) */
    snprintf(uri, sizeof uri, "file://%s", exe);
    emits_open = 0;
    fm(&app, "ShowItemProperties", one, 1, err);
    CHECK(!err[0] && emits_open == 1 && json_has("\"kind\":\"reveal\"") && json_has("run.sh"));
    portal_open_done(json_id(), 0);
    /* ShowFolders: a folder opens in Files; a file is only shown */
    snprintf(uri, sizeof uri, "file://%s", dl);
    emits_open = 0;
    fm(&app, "ShowFolders", one, 1, err);
    CHECK(!err[0] && emits_open == 1 && json_has("\"kind\":\"folder\""));
    portal_open_done(json_id(), 0);
    snprintf(uri, sizeof uri, "file://%s", tgz);
    emits_open = 0;
    fm(&app, "ShowFolders", one, 1, err);
    CHECK(!err[0] && emits_open == 1 && json_has("\"kind\":\"reveal\""));
    portal_open_done(json_id(), 0);
    /* a percent-encoded name */
    snprintf(uri, sizeof uri, "file://%s/my%%20notes.txt", dl);
    emits_open = 0;
    fm(&app, "ShowItems", one, 1, err);
    CHECK(!err[0] && emits_open == 1 && json_has("my notes.txt"));
    portal_open_done(json_id(), 0);

    /* 3. malformed: another scheme, nothing, a NUL, a relative name: InvalidArgs, whatever is on disk */
    const char *bad[] = { "https://example.org/", "", "file:///x%00y", "relative/path", "file://otherhost/etc/passwd" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        emits_open = 0;
        const char *u[1] = { bad[i] };
        fm(&app, "ShowItems", u, 1, err);
        CHECK(!strcmp(err, "org.freedesktop.DBus.Error.InvalidArgs") && emits_open == 0);
    }
    /* well-formed but not shown: outside the home folder, a protected folder, a path that isn't there (in and out of
     * the home folder). The answer is the same as for a file that is shown: no existence oracle */
    char prot[PATH_MAX + 16], missing[PATH_MAX + 16];
    snprintf(prot, sizeof prot, "file://%s", launcher);
    snprintf(missing, sizeof missing, "file://%s/no-such-file.txt", dl);
    const char *quiet[] = { "file:///etc/passwd", "file:///etc/no-such-file", prot, missing, "file:///root/.bashrc" };
    for (size_t i = 0; i < sizeof quiet / sizeof quiet[0]; i++) {
        emits_open = 0;
        const char *u[1] = { quiet[i] };
        fm(&app, "ShowItems", u, 1, err);
        CHECK(!err[0] && emits_open == 0);
        fm(&app, "ShowFolders", u, 1, err);
        CHECK(!err[0] && emits_open == 0);
    }
    emits_open = 0;
    fm(&app, "ShowItems", NULL, 0, err);
    CHECK(!strcmp(err, "org.freedesktop.DBus.Error.InvalidArgs") && emits_open == 0);
    /* the interface only at its own name: the same path through the portal's name is no object */
    {
        DBuf b; dw_init(&b);
        size_t a = dw_arr_begin(&b, 4); dw_str(&b, uri); dw_arr_end(&b, a); dw_str(&b, "");
        call_on(&app, "org.freedesktop.portal.Desktop", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems", "ass", &b, -1, err);
        dw_free(&b);
        CHECK(!strcmp(err, "org.freedesktop.DBus.Error.UnknownObject"));
    }

    /* 4. an app in the background makes the person confirm it ("front": false), and a request whose app left the
     *    bus goes away from the shell */
    fake_app = "linux:org.example.Other";
    DConn other;
    fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open(&other, fd, 2000) == 0);
    snprintf(uri, sizeof uri, "file://%s", tgz);
    emits_open = 0; emits_gone = 0;
    fm(&other, "ShowItems", one, 1, err);
    CHECK(!err[0] && emits_open == 1 && json_has("\"front\":false"));
    dbus_close(&other);
    pump(300);
    CHECK(emits_gone == 1);
    fake_app = "linux:org.gnome.Epiphany";

    /* 4b. a Flatpak app (its bus proxy lets FileManager1 through): never shown anything, answered as anyone else */
    fake_app = "flatpak:org.example.App";
    snprintf(uri, sizeof uri, "file://%s", tgz);
    emits_open = 0;
    fm(&app, "ShowItems", one, 1, err);
    CHECK(!err[0] && emits_open == 0);
    snprintf(uri, sizeof uri, "file://%s", dl);
    fm(&app, "ShowFolders", one, 1, err);
    CHECK(!err[0] && emits_open == 0);
    /* ...while its OpenURI.OpenFile with an fd still works (the way a sandboxed app asks) */
    responses = 0;
    open_file(tgz, err);
    CHECK(!err[0] && emits_open == 1 && json_has("\"kind\":\"file\""));
    portal_open_done(json_id(), 0);
    pump(100);
    CHECK(responses == 1 && last_code == 0);
    fake_app = "linux:org.gnome.Epiphany";

    /* 5. lord-open, as GLib runs it from lordos-files.desktop (Exec=lord-open %U) */
    int emitted = 0;
    snprintf(uri, sizeof uri, "file://%s", tgz);
    CHECK(run_lord_open(uri, 0, &emitted) == 0 && emitted == 1 && json_has("\"kind\":\"file\"") && json_has("\"front\":true"));
    snprintf(uri, sizeof uri, "file://%s/my%%20notes.txt", dl);
    CHECK(run_lord_open(uri, 0, &emitted) == 0 && emitted == 1 && json_has("my notes.txt"));
    CHECK(run_lord_open(dl, 0, &emitted) == 0 && emitted == 1 && json_has("\"kind\":\"folder\""));   /* a plain path, a folder */
    snprintf(uri, sizeof uri, "file://%s", spaced);                                                      /* unencoded, as some apps pass it */
    CHECK(run_lord_open(uri, 1, &emitted) == 1 && emitted == 1);                                         /* the person said no */
    CHECK(run_lord_open(uri, 2, &emitted) == 1 && emitted == 1);                                         /* the shell refused */
    snprintf(uri, sizeof uri, "file://%s", exe);
    CHECK(run_lord_open(uri, 0, &emitted) == 1 && emitted == 0);                                         /* an executable: lord-server refuses */
    CHECK(run_lord_open("https://example.org/", 0, &emitted) == 2 && emitted == 0);                      /* only local files */
    CHECK(run_lord_open("mailto:someone@example.org", 0, &emitted) == 2 && emitted == 0);
    CHECK(run_lord_open("file://otherhost/etc/passwd", 0, &emitted) == 2 && emitted == 0);
    CHECK(run_lord_open("file:///etc/passwd", 0, &emitted) == 1 && emitted == 0);                       /* outside the home folder */

    /* 5b. a Response from anyone but the portal is not lord-open's answer: a forged "opened" sent straight to it before
     *     the shell refuses leaves it waiting for the portal's own, which says refused */
    snprintf(uri, sizeof uri, "file://%s", tgz);
    CHECK(run_lord_open_forged(uri, 2, &emitted) == 1 && emitted == 1);
    CHECK(run_lord_open_forged(uri, 0, &emitted) == 0 && emitted == 1);   /* and the portal's own "opened" still counts */

    /* 6. the FileManager1 caller is held to its pidfd (portal_pidfd_is): a live process's pidfd names it, another pid,
     *    no fd, a file that isn't a pidfd and a process that is gone (reaped: its pid free for another) do not */
    {
        pid_t c = fork();
        if (c == 0) { pause(); _exit(0); }
        int pfd = (int)syscall(SYS_pidfd_open, c, 0);
        CHECK(pfd >= 0);
        CHECK(portal_pidfd_is(pfd, (unsigned)c) == 1);
        CHECK(portal_pidfd_is(pfd, (unsigned)c + 1) == 0);
        CHECK(portal_pidfd_is(pfd, 0) == 0);
        CHECK(portal_pidfd_is(-1, (unsigned)c) == 0);
        int nul = open("/dev/null", O_RDONLY | O_CLOEXEC);
        CHECK(portal_pidfd_is(nul, (unsigned)c) == 0);
        close(nul);
        kill(c, SIGKILL);
        waitpid(c, NULL, 0);
        CHECK(portal_pidfd_is(pfd, (unsigned)c) == 0);
        if (pfd >= 0) close(pfd);
        /* ...and through the bus: this test's own connection asks, so the bus's pidfd is this live process's */
        snprintf(uri, sizeof uri, "file://%s", tgz);
        const char *u[1] = { uri };
        emits_open = 0;
        fm(&app, "ShowItems", u, 1, err);
        CHECK(!err[0] && emits_open == 1 && json_has("\"kind\":\"reveal\""));
        portal_open_done(json_id(), 0);
    }

    printf("portal-open-test: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
