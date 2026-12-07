/* gtkact_test.c — a GTK app's application action from LordOS's menu bar (src/hw/gtkact.c) against a fake session bus,
 * so the cases a real bus never produces can be forced (the test is the bus; gtkact runs in a child that takes
 * commands on a pipe, with lord-server's window lookup, wl_gtkmenu_window, replaced by a table):
 *   - the whole path: GetNameOwner(app id), GetConnectionUnixProcessID(<the unique name it answered>),
 *     org.gtk.Actions.Describe("new-window") to that unique name, then org.gtk.Actions.Activate("new-window", [], {})
 *     to that unique name (never the well-known one), at the app's GApplication path, with no reply asked;
 *   - Describe says the action takes a parameter, or is disabled, or answers an error: nothing activated; a Describe
 *     answer from anyone but the app's unique name is no answer;
 *   - the owner is another process: nothing activated;
 *   - an answer whose sender is not org.freedesktop.DBus is no answer (the bus's own one, later, decides);
 *   - the window went away, or its process changed, between the click and the bus's last answer: nothing;
 *   - no owner (an error reply), a wrong signature: nothing;
 *   - refused before the bus is asked: an action outside the table, another app's action, a window lord-server
 *     refuses (sandboxed, isolated, Xwayland: 0 from wl_gtkmenu_window), and more than GTKACT_PER_SEC a second. */
#include "hw/gtkact.h"
#include "vault/dbus.h"

#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
static void check(int ok, const char *what) { total++; if (!ok) { fails++; printf("FAIL: %s\n", what); } }

/* ---- the gtkact side (child) ---- */
#define WIN_PID 4242
static int win_gone[8], win_pid_changed[8];
int wl_gtkmenu_window(int id, char *app, size_t n) {
    if (app && n) app[0] = 0;
    if (id < 1 || id > 4 || win_gone[id]) return 0;
    if (id == 4) return 0;                              /* a window lord-server refuses (sandboxed, isolated, X11) */
    snprintf(app, n, "%s", id == 3 ? "org.gnome.Nautilus" : "org.gnome.Epiphany");
    return win_pid_changed[id] ? WIN_PID + 1 : WIN_PID;
}

static void run_gtkact(int cmd_fd, int out_fd) {
    char line[128];
    size_t len = 0;
    for (;;) {
        struct pollfd p[2] = { { cmd_fd, POLLIN, 0 }, { gtkact_fd(), (short)(POLLIN | (gtkact_wants_write() ? POLLOUT : 0)), 0 } };
        int n = poll(p, p[1].fd >= 0 ? 2 : 1, 20);
        if (n > 0 && p[1].fd >= 0 && p[1].revents) gtkact_dispatch();
        gtkact_tick();
        if (n > 0 && (p[0].revents & (POLLIN | POLLHUP))) {
            char ch;
            if (read(cmd_fd, &ch, 1) != 1) _exit(0);
            if (ch != '\n') { if (len + 1 < sizeof line) line[len++] = ch; continue; }
            line[len] = 0;
            len = 0;
            char reply[32];
            int id = 0;
            char act[64] = "";
            if (sscanf(line, "act %d %63s", &id, act) == 2) snprintf(reply, sizeof reply, "%d\n", gtkact_activate(id, act));
            else if (sscanf(line, "gone %d", &id) == 1) { win_gone[id] = 1; snprintf(reply, sizeof reply, "ok\n"); }
            else if (sscanf(line, "pid %d", &id) == 1) { win_pid_changed[id] = 1; snprintf(reply, sizeof reply, "ok\n"); }
            else if (!strcmp(line, "result")) snprintf(reply, sizeof reply, "%d\n", gtkact_last_result());
            else snprintf(reply, sizeof reply, "?\n");
            if (write(out_fd, reply, strlen(reply)) < 0) _exit(5);
        }
    }
}

/* ---- the bus side (this process) ---- */
static DConn bus;
static uint32_t bserial = 100;
static int cmd_w, out_r;
static void bus_send(DHdr *h, DBuf *b) { h->serial = ++bserial; dbus_send(&bus, h, b); dbus_flush(&bus); }

static int read_line(int fd, char *out, size_t cap) {
    size_t n = 0;
    while (n + 1 < cap) {
        struct pollfd p = { fd, POLLIN, 0 };
        if (poll(&p, 1, 5000) <= 0 || read(fd, out + n, 1) != 1) return -1;
        n++;
        if (n >= 2 && out[n - 2] == '\r' && out[n - 1] == '\n') { out[n - 2] = 0; return 0; }
    }
    return -1;
}

/* a command to the child and its one-line answer */
static int command(const char *c, char *ans, size_t cap) {
    char buf[128];
    snprintf(buf, sizeof buf, "%s\n", c);
    if (write(cmd_w, buf, strlen(buf)) < 0) return -1;
    size_t n = 0;
    while (n + 1 < cap) {
        struct pollfd p = { out_r, POLLIN, 0 };
        if (poll(&p, 1, 5000) <= 0 || read(out_r, ans + n, 1) != 1) return -1;
        if (ans[n] == '\n') { ans[n] = 0; return 0; }
        n++;
    }
    return -1;
}
static int act(int id, const char *action) {
    char c[96], a[32];
    snprintf(c, sizeof c, "act %d %s", id, action);
    return command(c, a, sizeof a) ? -9 : atoi(a);
}
static int result(void) { char a[32]; return command("result", a, sizeof a) ? -9 : atoi(a); }

/* next message from gtkact within ms (1), or 0 */
static int next(DMsg *m, int ms) {
    for (int i = 0; i < ms / 20; i++) {
        dbus_flush(&bus);
        int r = dbus_next(&bus, m);
        if (r < 0) return 0;
        if (r == 1) return 1;
        struct pollfd p = { bus.fd, POLLIN, 0 };
        poll(&p, 1, 20);
    }
    return 0;
}

/* waits for a call to member; its serial and its string argument */
static uint32_t question(const char *member, char *arg, size_t cap) {
    DMsg m;
    while (next(&m, 1500)) {
        uint32_t s = 0;
        if (m.type == DBUS_CALL && m.member && !strcmp(m.member, member) && m.dest && !strcmp(m.dest, "org.freedesktop.DBus") &&
            m.sig && !strcmp(m.sig, "s")) {
            DRd r;
            dr_init(&r, &m);
            const char *a = dr_str(&r, NULL);
            if (arg) snprintf(arg, cap, "%s", a ? a : "");
            s = m.serial;
        }
        dbus_msg_free(&m);
        if (s) return s;
    }
    return 0;
}

static void answer_s(uint32_t q, const char *v, const char *sender) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, v);
    DHdr h = { .type = DBUS_RETURN, .reply_serial = q, .dest = ":1.1", .sig = "s", .sender = sender };
    bus_send(&h, &b);
    dw_free(&b);
}
static void answer_u(uint32_t q, uint32_t v, const char *sender) {
    DBuf b;
    dw_init(&b);
    dw_u32(&b, v);
    DHdr h = { .type = DBUS_RETURN, .reply_serial = q, .dest = ":1.1", .sig = "u", .sender = sender };
    bus_send(&h, &b);
    dw_free(&b);
}
static void answer_error(uint32_t q, const char *name) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, "no");
    DHdr h = { .type = DBUS_ERROR, .reply_serial = q, .dest = ":1.1", .error = name, .sig = "s", .sender = "org.freedesktop.DBus" };
    bus_send(&h, &b);
    dw_free(&b);
}

/* waits for a Describe to the app; its serial, where it went and the action named */
static uint32_t describe_q(char *dest, char *action) {
    DMsg m;
    while (next(&m, 1500)) {
        uint32_t s = 0;
        if (m.type == DBUS_CALL && m.member && !strcmp(m.member, "Describe")) {
            check(m.iface && !strcmp(m.iface, "org.gtk.Actions"), "Describe on org.gtk.Actions");
            check(m.path && !strcmp(m.path, "/org/gnome/Epiphany"), "Describe at the app's GApplication path");
            check(m.sig && !strcmp(m.sig, "s") && !(m.flags & DBUS_NO_REPLY), "Describe(s), a reply asked");
            DRd r;
            dr_init(&r, &m);
            const char *a = dr_str(&r, NULL);
            snprintf(action, 64, "%s", a ? a : "");
            snprintf(dest, 64, "%s", m.dest ? m.dest : "");
            s = m.serial;
        }
        dbus_msg_free(&m);
        if (s) return s;
    }
    return 0;
}
/* Describe's answer: (bgav) enabled, parameter type, no state */
static void answer_desc(uint32_t q, int enabled, const char *ptype, const char *sender) {
    DBuf b;
    dw_init(&b);
    dw_struct(&b);
    dw_bool(&b, enabled);
    dw_sig(&b, ptype);
    size_t m = dw_arr_begin(&b, 1);
    dw_arr_end(&b, m);
    DHdr h = { .type = DBUS_RETURN, .reply_serial = q, .dest = ":1.1", .sig = "(bgav)", .sender = sender };
    bus_send(&h, &b);
    dw_free(&b);
}
static void answer_app_error(uint32_t q, const char *sender) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, "no such action");
    DHdr h = { .type = DBUS_ERROR, .reply_serial = q, .dest = ":1.1", .error = "org.freedesktop.DBus.Error.InvalidArgs",
               .sig = "s", .sender = sender };
    bus_send(&h, &b);
    dw_free(&b);
}

/* an Activate within ms: 1 with what it carried; checks its shape */
static int activated(int ms, char *dest, char *action) {
    DMsg m;
    while (next(&m, ms)) {
        int is = m.type == DBUS_CALL && m.member && !strcmp(m.member, "Activate");
        if (is) {
            check(m.iface && !strcmp(m.iface, "org.gtk.Actions"), "Activate on org.gtk.Actions");
            check(m.path && !strcmp(m.path, "/org/gnome/Epiphany"), "Activate at the app's GApplication path");
            check(m.sig && !strcmp(m.sig, "sava{sv}"), "Activate(sava{sv})");
            check((m.flags & DBUS_NO_REPLY) != 0, "Activate asks no reply");
            DRd r;
            dr_init(&r, &m);
            const char *a = dr_str(&r, NULL);
            size_t end = dr_arr(&r, 1);
            check(!r.err && !dr_more(&r, end), "no parameter");
            snprintf(action, 64, "%s", a ? a : "");
            snprintf(dest, 64, "%s", m.dest ? m.dest : "");
        }
        dbus_msg_free(&m);
        if (is) return 1;
    }
    return 0;
}

/* nothing at all from gtkact within ms */
static int quiet(int ms) {
    DMsg m;
    if (!next(&m, ms)) return 1;
    printf("  unexpected: %s\n", m.member ? m.member : "(reply)");
    dbus_msg_free(&m);
    return 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGPIPE, SIG_IGN);
    char dir[] = "/tmp/gtkact-test-XXXXXX";
    if (!mkdtemp(dir)) return 2;
    char sock[100], addr[200];
    snprintf(sock, sizeof sock, "%s/bus", dir);
    snprintf(addr, sizeof addr, "unix:path=%s", sock);
    int l = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", sock);
    if (l < 0 || bind(l, (struct sockaddr *)&sa, sizeof sa) || listen(l, 1)) return 2;
    setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
    int cmd[2], out[2];
    if (pipe(cmd) || pipe(out)) return 2;
    pid_t child = fork();
    if (child == 0) { close(cmd[1]); close(out[0]); close(l); run_gtkact(cmd[0], out[1]); _exit(0); }
    close(cmd[0]); close(out[1]);
    cmd_w = cmd[1]; out_r = out[0];

    /* refused before anything reaches the bus: nothing connects for them */
    check(act(1, "quit") == -1, "an action outside the table is refused");
    check(act(1, "app.new-window") == -1, "a prefixed name is refused");
    check(act(3, "new-window") == -1, "another app's window can't use GNOME Web's actions");
    check(act(4, "new-window") == -1, "a window lord-server refuses (sandboxed, isolated, X11) gets nothing");
    check(act(7, "new-window") == -1, "no such window");

    /* the first good one connects (the handshake answered here) */
    char ans[32];
    snprintf(ans, sizeof ans, "act 1 new-window\n");
    check(write(cmd_w, ans, strlen(ans)) > 0, "command sent");
    int fd = accept(l, NULL, NULL);
    char line[256], nul;
    check(fd >= 0 && read(fd, &nul, 1) == 1 && !read_line(fd, line, sizeof line), "auth line");
    check(write(fd, "OK 0123456789abcdef0123456789abcdef\r\n", 37) == 37, "auth ok");
    check(!read_line(fd, line, sizeof line) && !strcmp(line, "BEGIN"), "BEGIN");
    memset(&bus, 0, sizeof bus);
    bus.fd = fd;
    {
        DMsg m;
        if (next(&m, 3000) && m.member && !strcmp(m.member, "Hello")) {
            DBuf b;
            dw_init(&b);
            dw_str(&b, ":1.1");
            DHdr h = { .type = DBUS_RETURN, .reply_serial = m.serial, .dest = ":1.1", .sig = "s", .sender = "org.freedesktop.DBus" };
            bus_send(&h, &b);
            dw_free(&b);
            dbus_msg_free(&m);
        } else check(0, "Hello");
    }
    {   /* the child's answer to "act 1 new-window" */
        size_t n = 0;
        while (n + 1 < sizeof ans) {
            struct pollfd p = { out_r, POLLIN, 0 };
            if (poll(&p, 1, 5000) <= 0 || read(out_r, ans + n, 1) != 1) break;
            if (ans[n] == '\n') break;
            n++;
        }
        ans[n] = 0;
        check(!strcmp(ans, "0"), "1: a table action for GNOME Web's own window is asked");
    }

    /* 1. the whole path */
    char arg[256], dest[64], action[64];
    uint32_t q = question("GetNameOwner", arg, sizeof arg);
    check(q && !strcmp(arg, "org.gnome.Epiphany"), "1: GetNameOwner(the window's app id)");
    answer_s(q, ":1.5", "org.freedesktop.DBus");
    q = question("GetConnectionUnixProcessID", arg, sizeof arg);
    check(q && !strcmp(arg, ":1.5"), "1: the pid of the unique name the bus answered");
    answer_u(q, WIN_PID, "org.freedesktop.DBus");
    q = describe_q(dest, action);
    check(q && !strcmp(dest, ":1.5") && !strcmp(action, "new-window"), "1: Describe(the table's action) to the unique name");
    answer_desc(q, 1, "", ":1.5");
    check(activated(1500, dest, action), "1: Activate sent");
    check(!strcmp(dest, ":1.5"), "1: to the unique name, never the well-known one");
    check(!strcmp(action, "new-window"), "1: the table's action");
    check(result() == GTKACT_R_SENT, "1: result sent");

    /* 2. the owner is another process */
    check(act(1, "history") == 0, "2: asked");
    q = question("GetNameOwner", NULL, 0);
    answer_s(q, ":1.6", "org.freedesktop.DBus");
    q = question("GetConnectionUnixProcessID", arg, sizeof arg);
    answer_u(q, WIN_PID + 77, "org.freedesktop.DBus");
    check(quiet(400), "2: another process owns the name: nothing activated");
    check(result() == GTKACT_R_OTHER_PID, "2: result other pid");

    /* 3. a forged answer (sender not the bus) is no answer; the bus's own one decides */
    check(act(1, "preferences") == 0, "3: asked");
    q = question("GetNameOwner", NULL, 0);
    answer_s(q, ":1.66", ":1.9");                        /* another client says it owns the name */
    check(quiet(300), "3: a forged owner is not asked about");
    answer_s(q, ":1.5", "org.freedesktop.DBus");
    q = question("GetConnectionUnixProcessID", arg, sizeof arg);
    check(q && !strcmp(arg, ":1.5"), "3: the bus's own owner is the one asked about");
    answer_u(q, WIN_PID, ":1.9");                        /* a forged pid */
    check(quiet(300), "3: a forged pid activates nothing");
    answer_u(q, WIN_PID, "org.freedesktop.DBus");
    q = describe_q(dest, action);
    check(q && !strcmp(action, "preferences"), "3: Describe asked");
    answer_desc(q, 1, "", "org.freedesktop.DBus");       /* the bus is not the app: no answer to Describe */
    answer_desc(q, 1, "", ":1.9");                       /* nor another client */
    check(quiet(300), "3: a Describe answer from anyone but the app activates nothing");
    answer_desc(q, 1, "", ":1.5");
    check(activated(1500, dest, action) && !strcmp(dest, ":1.5") && !strcmp(action, "preferences"), "3: the bus's pid: activated");

    sleep(1);                                            /* a new second for the rate limit */

    /* 4. the window goes away before the bus's last answer */
    check(act(2, "clear-data-view") == 0, "4: asked");
    q = question("GetNameOwner", NULL, 0);
    answer_s(q, ":1.5", "org.freedesktop.DBus");
    q = question("GetConnectionUnixProcessID", NULL, 0);
    check(command("gone 2", ans, sizeof ans) == 0, "4: window 2 closed");
    answer_u(q, WIN_PID, "org.freedesktop.DBus");
    check(quiet(400), "4: the window went away: nothing activated");
    check(result() == GTKACT_R_WINDOW_GONE, "4: result window gone");

    /* 5. the window's process changed (its pid reused) between the click and the answer */
    check(act(1, "export-bookmarks") == 0, "5: asked");
    q = question("GetNameOwner", NULL, 0);
    answer_s(q, ":1.5", "org.freedesktop.DBus");
    q = question("GetConnectionUnixProcessID", NULL, 0);
    check(command("pid 1", ans, sizeof ans) == 0, "5: window 1's process changed");
    answer_u(q, WIN_PID, "org.freedesktop.DBus");
    check(quiet(400), "5: not the same process any more: nothing activated");

    /* 6. no owner; a wrong signature */
    check(act(1, "history") == 0, "6: asked (the window's pid is now another; the bus decides)");
    q = question("GetNameOwner", NULL, 0);
    answer_error(q, "org.freedesktop.DBus.Error.NameHasNoOwner");
    check(quiet(300), "6: no owner: nothing");
    check(result() == GTKACT_R_NO_OWNER, "6: result no owner");

    sleep(1);

    /* 8. Describe: an action that takes a parameter, a disabled one, an error: nothing activated (window 1's pid
     *    changed in 5, so window 1 is answered with that pid) */
    const char *ans8[3] = { "s", "", "!" };
    for (int i = 0; i < 3; i++) {
        check(act(1, "import-bookmarks") == 0, "8: asked");
        q = question("GetNameOwner", NULL, 0);
        answer_s(q, ":1.5", "org.freedesktop.DBus");
        q = question("GetConnectionUnixProcessID", NULL, 0);
        answer_u(q, WIN_PID + 1, "org.freedesktop.DBus");
        q = describe_q(dest, action);
        check(q != 0, "8: Describe asked");
        if (ans8[i][0] == '!') answer_app_error(q, ":1.5");
        else answer_desc(q, i == 1 ? 0 : 1, ans8[i], ":1.5");
        check(quiet(300), i == 0 ? "8: a parameter wanted: nothing activated" : i == 1 ? "8: disabled: nothing" : "8: error: nothing");
        check(result() == (i == 0 ? GTKACT_R_NEEDS_PARAM : i == 1 ? GTKACT_R_DISABLED : GTKACT_R_BAD_REPLY), "8: result");
    }

    sleep(1);

    /* 7. no more than GTKACT_PER_SEC a second */
    int okn = 0;
    for (int i = 0; i < GTKACT_PER_SEC + 2; i++) okn += act(1, "history") == 0;
    check(okn == GTKACT_PER_SEC, "7: at most GTKACT_PER_SEC asked in a second");
    for (int i = 0; i < GTKACT_PER_SEC; i++) {
        q = question("GetNameOwner", NULL, 0);
        if (q) answer_u(q, 1, "org.freedesktop.DBus");   /* "u" where "s" is due: a wrong signature */
    }
    check(quiet(300), "7: a wrong signature asks nothing more");
    check(result() == GTKACT_R_BAD_REPLY, "7: result bad reply");

    close(cmd_w);
    kill(child, SIGTERM);
    waitpid(child, NULL, 0);
    unlink(sock);
    rmdir(dir);
    printf("gtkact-test: %d/%d ok\n", total - fails, total);
    return fails ? 1 : 0;
}
