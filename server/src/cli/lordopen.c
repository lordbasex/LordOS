/* lordopen.c — lord-open: how a Linux app that is not in a sandbox hands a file or a folder to LordOS.
 *
 * GLib and GTK outside Flatpak never ask the desktop to open a file: g_app_info_launch_default_for_uri,
 * g_file_query_default_handler and xdg-open look up mimeapps.list and the installed .desktop files, and run the app
 * they name. LordOS's own apps (Files, Photos, PDF, Player, Editor…) are not Linux programs, so until now nothing was
 * named and GNOME Web's "open the download" said "No application is registered as handling this file". LordOS now
 * installs /usr/share/applications/lordos-<app>.desktop (NoDisplay, Exec=lord-open %U) and lordos-mimeapps.list (the
 * defaults GLib reads when XDG_CURRENT_DESKTOP=LordOS); the app runs this program with the file's URI, and this
 * program asks the session's lord-server through the portal every Flatpak app already uses: OpenURI's OpenFile on
 * the session bus, the file as an O_PATH fd (src/ui/portal.c, open_call). From there it is the portal's request:
 * lord-server checks the file (inside the home folder or the user's disks, not a protected folder, never an
 * executable or a launcher), the bus names the asking process, which is in the app's own scope because the app
 * started it, and the shell opens the file the way Files would (sdk/sysopen.js openFileWithApps: the person's
 * default app for the type), or asks the person first when that app is not the one in front.
 *
 * No privilege: a plain D-Bus client of the session as its user, reaching only what any program on the session bus
 * may call. It runs nothing itself and opens no file for reading (O_PATH). Only local files: a URI of any other
 * scheme is refused here (web addresses go to the browser through the person's own defaults, not to this program).
 *
 * The Response is taken only from the portal's own connection: the bus names the unique name that owns
 * org.freedesktop.portal.Desktop (GetNameOwner), OpenFile is sent to that name, and a signal from any other sender
 * (another program on the session bus can send a signal straight to this one, whatever its match rules) is ignored.
 *
 * Exit status: 0 every item was opened, 1 one was refused or cancelled, 2 the arguments or the session bus. */
#include "../vault/dbus.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define PORTAL_NAME "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define OU_IFACE    "org.freedesktop.portal.OpenURI"
#define REQ_IFACE   "org.freedesktop.portal.Request"
#define MAX_ITEMS   16                      /* one person's selection; more is not someone clicking */
#define WAIT_MS     (10 * 60 * 1000)        /* the person may be asked first; after this the request is let go */

static DConn bus;

/* file:///path, file://localhost/path or an absolute path; %XX decoded, a NUL refused. 0 ok. */
static int local_path(const char *arg, char *out, size_t n) {
    const char *p = arg;
    int uri = !strncasecmp(p, "file://", 7);
    if (uri) {
        p += 7;
        if (!strncasecmp(p, "localhost/", 10)) p += 9;
    }
    if (p[0] != '/') return -1;             /* another scheme ("mailto:", "https://"), another host, or a relative name */
    size_t o = 0;
    for (; *p; p++) {
        if (uri && (*p == '?' || *p == '#')) break;
        if (o + 1 >= n) return -1;
        if (!uri || *p != '%') { out[o++] = *p; continue; }
        int hi = p[1], lo = hi ? p[2] : 0;
        hi = hi >= '0' && hi <= '9' ? hi - '0' : (hi | 32) >= 'a' && (hi | 32) <= 'f' ? (hi | 32) - 'a' + 10 : -1;
        lo = lo >= '0' && lo <= '9' ? lo - '0' : (lo | 32) >= 'a' && (lo | 32) <= 'f' ? (lo | 32) - 'a' + 10 : -1;
        if (hi < 0 || lo < 0 || (hi | lo) == 0) return -1;
        out[o++] = (char)(hi * 16 + lo);
        p += 2;
    }
    out[o] = 0;
    return o ? 0 : -1;
}

/* the Request object the portal gives for this token: PORTAL_PATH/request/<our unique name, ':' off, '.' → '_'>/<token> */
static void request_path(const char *token, char *out, size_t n) {
    char who[256];
    size_t w = 0;
    for (const char *s = bus.unique + (bus.unique[0] == ':'); *s && w + 1 < sizeof who; s++) who[w++] = *s == '.' ? '_' : *s;
    who[w] = 0;
    snprintf(out, n, "%s/request/%s/%s", PORTAL_PATH, who, token);
}

/* the unique name (":1.42") that owns the portal's name now; 0 ok */
static int portal_owner(char *out, size_t n) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, PORTAL_NAME);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "GetNameOwner",
               .dest = "org.freedesktop.DBus", .sig = "s" };
    uint32_t s = dbus_send(&bus, &h, &b);
    dw_free(&b);
    DMsg m;
    int r = s ? dbus_wait_reply(&bus, s, &m, 3000) : -1;
    if (r < 0) return -1;
    int ok = 0;
    if (r == 1 && m.type == DBUS_RETURN && m.sig && !strcmp(m.sig, "s")) {
        DRd d;
        dr_init(&d, &m);
        uint32_t l = 0;
        const char *o = dr_str(&d, &l);
        ok = !d.err && o && o[0] == ':' && l > 1 && l < n;
        if (ok) memcpy(out, o, (size_t)l + 1);
    }
    dbus_msg_free(&m);
    return ok ? 0 : -1;
}

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* One item: OpenFile(parent "", fd, {handle_token}) and its Response. 0 opened, 1 cancelled or refused, 2 failed. */
static int open_one(const char *path, int i) {
    int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) { fprintf(stderr, "lord-open: %s: %s\n", path, strerror(errno)); return 1; }
    char token[32], handle[400], rule[600];
    snprintf(token, sizeof token, "lordopen%d_%d", (int)getpid(), i);
    request_path(token, handle, sizeof handle);
    /* listen for the Response before asking, as the portal's specification says */
    snprintf(rule, sizeof rule, "type='signal',sender='%s',interface='%s',member='Response',path='%s'", PORTAL_NAME, REQ_IFACE, handle);
    DBuf b;
    dw_init(&b);
    dw_str(&b, rule);
    DHdr mh = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "AddMatch",
                .dest = "org.freedesktop.DBus", .sig = "s" };
    uint32_t ms = dbus_send(&bus, &mh, &b);
    dw_free(&b);
    DMsg m;
    int r = ms ? dbus_wait_reply(&bus, ms, &m, 3000) : -1;
    if (ms && r >= 0) dbus_msg_free(&m);
    if (r != 1) { close(fd); fprintf(stderr, "lord-open: the session bus refused to listen\n"); return 2; }
    /* the portal's own connection: the request goes to it, and only its Response counts */
    char owner[256];
    if (portal_owner(owner, sizeof owner)) { close(fd); fprintf(stderr, "lord-open: no desktop portal on the session bus (is a LordOS session running?)\n"); return 2; }

    dw_init(&b);
    dw_str(&b, "");                         /* no parent window: the question, if any, is the system's */
    dw_u32(&b, 0);                          /* the fd's index */
    size_t a = dw_arr_begin(&b, 8);
    dw_struct(&b);
    dw_str(&b, "handle_token");
    dw_variant(&b, "s");
    dw_str(&b, token);
    dw_arr_end(&b, a);
    DHdr h = { .type = DBUS_CALL, .path = PORTAL_PATH, .iface = OU_IFACE, .member = "OpenFile", .dest = owner,
               .sig = "sha{sv}", .flags = DBUS_NO_AUTOSTART };
    uint32_t s = dbus_send_fd(&bus, &h, &b, fd);
    dw_free(&b);
    close(fd);
    if (!s) { fprintf(stderr, "lord-open: could not ask the desktop\n"); return 2; }
    long until = now_ms() + WAIT_MS;
    int replied = 0;
    while (now_ms() < until) {
        if (dbus_flush(&bus) < 0) break;
        struct pollfd p = { bus.fd, POLLIN | (dbus_pending_out(&bus) ? POLLOUT : 0), 0 };
        if (poll(&p, 1, 1000) < 0 && errno != EINTR) break;
        int k;
        while ((k = dbus_next(&bus, &m)) == 1) {
            int done = -1;
            if (m.reply_serial == s && m.type == DBUS_ERROR) {
                fprintf(stderr, "lord-open: %s: %s\n", path, m.error ? m.error : "refused");
                done = 1;
            } else if (m.reply_serial == s && m.type == DBUS_RETURN) {
                replied = 1;
            } else if (m.type == DBUS_SIGNAL && m.sender && !strcmp(m.sender, owner) && m.path && !strcmp(m.path, handle)
                       && m.member && !strcmp(m.member, "Response") && m.sig && !strcmp(m.sig, "ua{sv}")) {
                DRd d;
                dr_init(&d, &m);
                uint32_t code = dr_u32(&d);
                done = !d.err && code == 0 ? 0 : 1;
                if (done) fprintf(stderr, "lord-open: %s: %s\n", path, code == 1 ? "cancelled" : "refused");
            }
            dbus_msg_free(&m);
            if (done >= 0) return done;
        }
        if (k < 0) break;
    }
    fprintf(stderr, "lord-open: %s: no answer from the desktop%s\n", path, replied ? "" : " (is a LordOS session running?)");
    return 2;
}

int main(int argc, char **argv) {
    if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) {
        fprintf(argc < 2 ? stderr : stdout,
                "usage: lord-open FILE-OR-FILE-URI...\n"
                "Opens local files and folders the way LordOS opens them (the session's portal, OpenURI).\n");
        return argc < 2 ? 2 : 0;
    }
    if (argc - 1 > MAX_ITEMS) { fprintf(stderr, "lord-open: at most %d items at a time\n", MAX_ITEMS); return 2; }
    char paths[MAX_ITEMS][PATH_MAX];
    for (int i = 1; i < argc; i++)
        if (local_path(argv[i], paths[i - 1], PATH_MAX)) { fprintf(stderr, "lord-open: not a local file: %s\n", argv[i]); return 2; }
    int fd = dbus_connect_session();
    if (fd < 0 || dbus_open_fds(&bus, fd, 3000) || !bus.unix_fds) {
        if (fd >= 0) dbus_close(&bus);
        fprintf(stderr, "lord-open: no session bus that passes files\n");
        return 2;
    }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        int r = open_one(paths[i - 1], i);
        if (r > rc) rc = r;
        if (r == 2) break;
    }
    dbus_close(&bus);
    return rc;
}
