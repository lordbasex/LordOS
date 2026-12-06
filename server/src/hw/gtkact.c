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
    uint32_t serial;                    /* the question waiting for the bus's answer; 0: a free slot */
    int kind, id, pid;
    const char *action;                 /* GTKMENU_ACTIONS's own string, never the caller's */
    char app[128], owner[256];
    double since;
} Pending;

static DConn conn = { .fd = -1 };
static int up;
static double failed_at = -1e18;        /* the last time the session bus couldn't be reached */
static double rate_from;                /* the second the last starts are counted in */
static int rate_n;
static int last_result;
static Pending pending[GTKACT_MAX_PENDING];

static double mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

int gtkact_fd(void) { return up ? conn.fd : -1; }
int gtkact_wants_write(void) { return up && dbus_pending_out(&conn); }
int gtkact_last_result(void) { return last_result; }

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
    if (dbus_send(&conn, &h, &b)) last_result = GTKACT_R_SENT;
    dw_free(&b);
}

int gtkact_activate(int id, const char *action) {
    char app[128];
    int pid = wl_gtkmenu_window(id, app, sizeof app);
    const char *act = pid > 0 ? gtkmenu_action(app, action) : NULL;
    if (!act) return -1;
    char path[256];
    if (gtkmenu_object_path(app, path, sizeof path)) return -1;
    double now = mono_ms();
    if (now - rate_from >= 1000) { rate_from = now; rate_n = 0; }
    if (rate_n >= GTKACT_PER_SEC) return -1;
    Pending *p = NULL;
    for (int i = 0; i < GTKACT_MAX_PENDING && !p; i++) if (!pending[i].serial) p = &pending[i];
    if (!p) return -1;
    if (!up && gtkact_start()) return -1;             /* connected on first use: nothing on the bus while it's off */
    memset(p, 0, sizeof *p);
    p->id = id;
    p->pid = pid;
    p->action = act;
    snprintf(p->app, sizeof p->app, "%s", app);
    if (ask_bus(p, "GetNameOwner", p->app, Q_OWNER)) return -1;
    rate_n++;
    dbus_flush(&conn);
    return 0;
}

static void on_reply(const DMsg *m) {
    Pending *p = NULL;
    for (int i = 0; i < GTKACT_MAX_PENDING && !p; i++) if (pending[i].serial && pending[i].serial == m->reply_serial) p = &pending[i];
    if (!p) return;                                      /* forgotten (timed out) or never ours */
    /* only the bus answers its own questions: anything else with our serial is not an answer (the slot waits on) */
    if (!m->sender || strcmp(m->sender, BUS)) return;
    p->serial = 0;
    if (m->type != DBUS_RETURN) {                        /* NameHasNoOwner, or the pid can't be told */
        last_result = p->kind == Q_OWNER ? GTKACT_R_NO_OWNER : GTKACT_R_BAD_REPLY;
        return;
    }
    DRd r;
    dr_init(&r, m);
    if (p->kind == Q_OWNER) {
        const char *o = m->sig && !strcmp(m->sig, "s") ? dr_str(&r, NULL) : NULL;
        if (r.err || !o || o[0] != ':' || strlen(o) < 2 || strlen(o) >= sizeof p->owner) { last_result = GTKACT_R_BAD_REPLY; return; }
        snprintf(p->owner, sizeof p->owner, "%s", o);
        if (ask_bus(p, "GetConnectionUnixProcessID", p->owner, Q_PID)) last_result = GTKACT_R_BAD_REPLY;
    } else if (p->kind == Q_PID) {
        uint32_t pid = m->sig && !strcmp(m->sig, "u") ? dr_u32(&r) : 0;
        if (r.err || !pid) { last_result = GTKACT_R_BAD_REPLY; return; }
        if ((int)pid != p->pid) {
            last_result = GTKACT_R_OTHER_PID;
            fprintf(stderr, "gtkact: %s is owned by another process than the window's; not activated\n", p->app);
            return;
        }
        /* the window again, now: still there, still that process (alive, same pid) and still that app id */
        char app[128];
        if (wl_gtkmenu_window(p->id, app, sizeof app) != p->pid || strcmp(app, p->app)) {
            last_result = GTKACT_R_WINDOW_GONE;
            fprintf(stderr, "gtkact: the window of %s changed or went away; not activated\n", p->app);
            return;
        }
        activate(p);
    }
}

int gtkact_start(void) {
    if (up) return 0;
    double now = mono_ms();
    if (now - failed_at < GTKACT_RETRY_MS) return -1;   /* not again so soon: the handshake below blocks */
    int fd = dbus_connect_session();
    if (fd < 0 || dbus_open(&conn, fd, 1000)) {
        if (fd >= 0) dbus_close(&conn);
        failed_at = now;
        return -1;
    }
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
