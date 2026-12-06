/* gtkact.c — a GTK app's own application actions from LordOS's menu bar (see gtkact.h, gtkmenu.h). */
#include "gtkact.h"
#include "gtkmenu.h"
#include "../vault/dbus.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BUS        "org.freedesktop.DBus"
#define BUS_PATH   "/org/freedesktop/DBus"
#define ACT_IFACE  "org.gtk.Actions"

enum { Q_OWNER = 1, Q_PID };
typedef struct {
    uint32_t serial;
    int kind, pid;
    char app[128], action[64], owner[256];
    double since;
} Pending;

static DConn conn = { .fd = -1 };
static int up;
static Pending pending[GTKACT_MAX_PENDING];

static double mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

int gtkact_fd(void) { return up ? conn.fd : -1; }
int gtkact_wants_write(void) { return up && dbus_pending_out(&conn); }

static int ask_bus(Pending *p, const char *member, const char *arg, int kind) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, arg);
    DHdr h = { .type = DBUS_CALL, .path = BUS_PATH, .iface = BUS, .member = member, .dest = BUS, .sig = "s" };
    uint32_t s = dbus_send(&conn, &h, &b);
    dw_free(&b);
    if (!s) { p->serial = 0; return -1; }
    p->serial = s;
    p->kind = kind;
    p->since = mono_ms();
    return 0;
}

/* Activate(s action_name, av parameter, a{sv} platform_data): no parameter, no platform data */
static void activate(const Pending *p) {
    char path[256];
    if (gtkmenu_object_path(p->app, path, sizeof path)) return;
    DBuf b;
    dw_init(&b);
    dw_str(&b, p->action);
    size_t m = dw_arr_begin(&b, 1);                      /* av: a variant aligns to 1 */
    dw_arr_end(&b, m);
    m = dw_arr_begin(&b, 8);                             /* a{sv}: dict entries align to 8 */
    dw_arr_end(&b, m);
    DHdr h = { .type = DBUS_CALL, .flags = DBUS_NO_REPLY, .path = path, .iface = ACT_IFACE, .member = "Activate",
               .dest = p->owner, .sig = "sava{sv}" };
    dbus_send(&conn, &h, &b);
    dw_free(&b);
}

int gtkact_activate(int pid, const char *app, const char *action) {
    if (pid <= 0 || !gtkmenu_action_ok(app, action)) return -1;
    if (!up && gtkact_start()) return -1;             /* connected on first use: nothing on the bus while it's off */
    char path[256];
    if (gtkmenu_object_path(app, path, sizeof path)) return -1;
    Pending *p = NULL;
    for (int i = 0; i < GTKACT_MAX_PENDING && !p; i++) if (!pending[i].serial) p = &pending[i];
    if (!p) return -1;
    memset(p, 0, sizeof *p);
    p->pid = pid;
    snprintf(p->app, sizeof p->app, "%s", app);
    snprintf(p->action, sizeof p->action, "%s", action);
    if (ask_bus(p, "GetNameOwner", app, Q_OWNER)) return -1;
    dbus_flush(&conn);
    return 0;
}

static void on_reply(const DMsg *m) {
    Pending *p = NULL;
    for (int i = 0; i < GTKACT_MAX_PENDING && !p; i++) if (pending[i].serial && pending[i].serial == m->reply_serial) p = &pending[i];
    if (!p) return;                                      /* forgotten (timed out) or never ours */
    p->serial = 0;
    if (!m->sender || strcmp(m->sender, BUS) || m->type != DBUS_RETURN || !m->sig) return;   /* only the bus answers */
    DRd r;
    dr_init(&r, m);
    if (p->kind == Q_OWNER) {
        if (strcmp(m->sig, "s")) return;
        const char *o = dr_str(&r, NULL);
        if (r.err || !o || o[0] != ':' || strlen(o) >= sizeof p->owner) return;
        snprintf(p->owner, sizeof p->owner, "%s", o);
        ask_bus(p, "GetConnectionUnixProcessID", p->owner, Q_PID);
    } else if (p->kind == Q_PID) {
        if (strcmp(m->sig, "u")) return;
        uint32_t pid = dr_u32(&r);
        if (r.err) return;
        if ((int)pid != p->pid) {
            fprintf(stderr, "gtkact: %s is owned by another process than the window's; not activated\n", p->app);
            return;
        }
        activate(p);
    }
}

int gtkact_start(void) {
    if (up) return 0;
    int fd = dbus_connect_session();
    if (fd < 0 || dbus_open(&conn, fd, 2000)) { if (fd >= 0) dbus_close(&conn); return -1; }
    up = 1;
    return 0;
}

static void lost(void) {
    fprintf(stderr, "gtkact: lost the session bus\n");
    dbus_close(&conn);
    up = 0;
    memset(pending, 0, sizeof pending);
}

void gtkact_dispatch(void) {
    if (!up) return;
    DMsg m;
    int r;
    while ((r = dbus_next(&conn, &m)) == 1) {
        if ((m.type == DBUS_RETURN || m.type == DBUS_ERROR) && m.reply_serial) on_reply(&m);
        else if (m.type == DBUS_CALL && !(m.flags & DBUS_NO_REPLY))
            dbus_error(&conn, &m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
        dbus_msg_free(&m);
    }
    if (r < 0 || dbus_flush(&conn) < 0) lost();
}

void gtkact_tick(void) {
    double now = mono_ms();
    for (int i = 0; i < GTKACT_MAX_PENDING; i++)
        if (pending[i].serial && now - pending[i].since >= GTKACT_CALL_MS) pending[i].serial = 0;
    if (up && dbus_pending_out(&conn) && dbus_flush(&conn) < 0) lost();
}
