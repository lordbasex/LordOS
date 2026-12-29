/* portal_cast_test.c — the ScreenCast restore token, the Screenshot portal (Screenshot and PickColor) and the
 * FileChooser's lending to Flatpak apps (src/ui/portal.c; approved by the maintainer 2026-11-22) over a private session
 * bus: a second connection plays the app, stubs stand in for the shell (hw_emit), lord-screencast (cast_begin), the
 * pictures (portalshot.c) and the lending (fplend.c). On a private bus it starts itself (privbus.h).
 * tests/portal_id_test.c is this file again, with the real identity and permission in place of their stand-ins. */
#include "../src/ui/portal.h"
#include "../src/ui/webask.h"
#include "../src/ui/webalive.h"
#include "../src/vault/dbus.h"
#include "privbus.h"
#include "../src/fplend.h"
#include "../src/cast/castproto.h"
#include "../src/sec/castperm.h"
#include "../src/cast/castsm.h"
#include <errno.h>
#include <fcntl.h>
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

static int fails, passes;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } else passes++; } while (0)

static char last_kind[64], last_json[8192];
static int emits_cast, emits_runs, emits_shot, emits_taken, emits_note, emits_note_close;
void hw_emit(const char *kind, const char *json) {
    snprintf(last_kind, sizeof last_kind, "%s", kind);
    snprintf(last_json, sizeof last_json, "%s", json);
    emits_cast += !strcmp(kind, "portal-cast");
    emits_runs += !strcmp(kind, "portal-casts");
    emits_shot += !strcmp(kind, "portal-shot");
    emits_note += !strcmp(kind, "notify");
    emits_note_close += !strcmp(kind, "notify-close");
    emits_taken += !strcmp(kind, "portal-shot-taken");
}
int wl_focus_pid(void) { return 0; }
static double pressed;                      /* the person's last press in the asking program, by the clock of ms_now */
static int press_elsewhere;                 /* it went to another program's window */
double wl_press_ms(unsigned pid) { return pid && !press_elsewhere ? pressed : 0; }
int wl_foreign_surface(const char *h) { (void)h; return 0; }
static const char *fake_app = "flatpak:org.chromium.Chromium";
static int screen_blocked;
static int restricted_running;             /* an app with "no screen capture" runs in this session */
static int scopes_read, scope_kills;      /* scope_kills: this process ends while its scope is read */
int appid_of_pid(unsigned pid, char *out, size_t n) {
    (void)pid;
    scopes_read++;
    if (scope_kills > 0) { kill(scope_kills, SIGKILL); waitpid(scope_kills, NULL, 0); scope_kills = 0; }
    if (!fake_app) return 1;
    snprintf(out, n, "%s", fake_app);
    return 0;
}
int appid_running(int (*match)(const char *app, void *u), void *u) { (void)match; (void)u; return restricted_running; }
/* only to name an unknown caller in the indicator (sec/appid.h): nothing here */
int appid_of_lineage(unsigned pid, char *out, size_t n) { (void)pid; if (n) out[0] = 0; return -1; }
int appid_exe_name(unsigned pid, char *out, size_t n) { (void)pid; if (n) out[0] = 0; return -1; }
/* this test closes many a session with its chooser up, all from one process: only test_closes lets the portal count it */
static int closes_count;
void __real_csm_insist_closed(CsInsist *c, const char *who, double now);
void __wrap_csm_insist_closed(CsInsist *c, const char *who, double now) { if (closes_count) __real_csm_insist_closed(c, who, now); }
int __real_csm_insist_wait(CsInsist *c, const char *who, double now, int *tell);
int __wrap_csm_insist_wait(CsInsist *c, const char *who, double now, int *tell) {
    if (!closes_count && who && !strncmp(who, "pid:", 4)) { *tell = 0; return 0; }
    return __real_csm_insist_wait(c, who, now, tell);
}
#ifndef PORTAL_REAL_ID
/* the clock goes on by itself, and as much more as a test says */
static long skew_s;
int __real_clock_gettime(clockid_t c, struct timespec *t);
int __wrap_clock_gettime(clockid_t c, struct timespec *t);
int __wrap_clock_gettime(clockid_t c, struct timespec *t) { int r = __real_clock_gettime(c, t); if (!r && c == CLOCK_MONOTONIC) t->tv_sec += skew_s; return r; }
/* a Linux program's own yes or no (sec/castperm.h): told_app is who the launcher started; by_file, a refused app whose
 * program an unknown process runs */
static const char *told_app, *by_file;
static int perm_state, perm_sets, perm_unsaved, told_pidfd = -1;
int castperm_tell(int pid, int pidfd, const char *scope, char *out, size_t n) {
    (void)pid;
    told_pidfd = pidfd;
    const char *w = scope && !strncmp(scope, "flatpak:", 8) ? scope : told_app;     /* the older cases' Flatpak apps: already allowed */
    snprintf(out, n, "%s", w ? w : "");
    return w != NULL;
}
int castperm_get(const char *who) { return who && !strncmp(who, "flatpak:", 8) ? CASTPERM_ALLOW : told_app && who && !strcmp(who, told_app) ? perm_state : 0; }
int castperm_set(const char *who, int state) { (void)who; perm_sets++; if (perm_unsaved) return -1; perm_state = state; return 0; }
int castperm_any_no(void) { return 0; }
static int whole_on;                        /* "the whole screen without asking" */
static int sweeps, sweep_waits;
int castperm_sweep(void) { sweeps++; return sweep_waits; }
int castperm_whole(const char *who) { return whole_on && castperm_get(who) == CASTPERM_ALLOW; }
static int lists_slow;                      /* the packages' lists are being read */
int castperm_ready(void) { return !lists_slow; }
static int denied_pid;
int castperm_denied(const char *who, int sure, int pid, char *out, size_t n) {
    denied_pid = pid;
    const char *w = castperm_get(who) == CASTPERM_DENY ? who : !sure && pid > 0 ? by_file : NULL;
    int unsaid = w && w == by_file && lists_slow;      /* only the lists could say it */
    snprintf(out, n, "%s", w && !unsaid ? w : "");
    return unsaid ? -1 : w != NULL;
}
#endif
static int alone;                           /* main.c: one display, nobody watching, the person's own click */
int portal_cast_alone(uint32_t *display) { if (alone) *display = 77; return alone; }
int restrict_blocks(const char *fwid, uint32_t flag) { (void)fwid; (void)flag; return screen_blocked; }
int cast_available(void) { return 1; }
static int begun, begun_n, begun_id;
static CastSource begun_src[4];
int cast_begin(int id, const CastSource *src, int n, int cursor_embedded) {
    (void)cursor_embedded;
    begun++;
    begun_id = id;
    begun_n = n;
    memcpy(begun_src, src, sizeof src[0] * (size_t)n);
    return 0;
}
void cast_end(int id) { (void)id; }
int cast_remote(int id, uint32_t req) { (void)id; (void)req; return -1; }
void cast_shown(int id) { (void)id; }
int cast_thumb(const CastSource *src, int max) { (void)src; (void)max; return 0; }
/* the pictures: recorded; the test says when the file is there */
static int captured;
static char captured_path[512];
static int captured_area;
int portal_shot_capture(int tag, const CastSource *src, const int *area, const char *path) {
    (void)tag; (void)src;
    captured++;
    captured_area = area != NULL;
    snprintf(captured_path, sizeof captured_path, "%s", path);
    return 0;
}
int portal_shot_pixel(const CastSource *src, int x, int y, double rgb[3]) { (void)src; rgb[0] = x / 100.0; rgb[1] = y / 100.0; rgb[2] = 1; return 0; }
/* lending: a Flatpak caller gets the lent path */
static int lent;
int fplend_lend(unsigned pid, const char *path, int kind, char *out, size_t n) {
    (void)pid;
    if (!fake_app || strncmp(fake_app, "flatpak:", 8)) return 1;
    lent++;
    const char *b = strrchr(path, '/');
    snprintf(out, n, "/run/flatpak/app/org.example.App/doc/%032d/%s", kind, b ? b + 1 : path);
    return 0;
}
void webask_attach(DConn *c) { (void)c; }
void webask_call(DConn *c, const DMsg *m) { (void)c; (void)m; }
int webask_reply(DConn *c, const DMsg *m) { (void)c; (void)m; return 0; }
void webalive_attach(DConn *c) { (void)c; }
void webalive_lost(void) {}
int webalive_reply(const DMsg *m) { (void)m; return 0; }
void webask_gone(const char *name) { (void)name; }
void webask_appeared(const char *name) { (void)name; }
void webask_lost(void) {}
/* alma's org.lordos.Writing1 (ui/writebus.c) is not under test here */
void writebus_call(DConn *c, const DMsg *m) { (void)c; (void)m; }
int writebus_reply(DConn *c, const DMsg *m) { (void)c; (void)m; return 0; }
void writebus_gone(const char *name) { (void)name; }
void writebus_lost(void) {}
/* Hands' org.lordos.Hands1 (ui/handsbus.c) is not under test here */
void handsbus_call(DConn *c, const DMsg *m) { (void)c; (void)m; }
int handsbus_reply(DConn *c, const DMsg *m) { (void)c; (void)m; return 0; }
void handsbus_gone(const char *name) { (void)name; }
void handsbus_lost(void) {}

static DConn app;
typedef struct { char member[64], path[400], token[64], uri[512], session[400]; uint32_t code, persist; int has_color; double color[3]; } Got;
static Got got[64];
static int ngot;

static double get_double(DRd *r) { uint64_t u = dr_u64(r); double d; memcpy(&d, &u, 8); return d; }

/* What is on its way arrives: up to 200 ms means "everything that follows from what was sent", told by two calls answered one after the
 * other (messages keep their order: by the second answer the portal has had the bus's own answers too), more is time. */
static uint32_t ping(void) {
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/portal/desktop", .iface = "org.freedesktop.DBus.Peer", .member = "Ping",
               .dest = "org.freedesktop.portal.Desktop" };
    uint32_t s = dbus_send(&app, &h, NULL);
    dbus_flush(&app);
    return s;
}
static void pump(int ms) {
    int rounds = ms <= 200 ? 2 : 0;
    uint32_t wait = rounds ? ping() : 0;
    for (int left = rounds ? 3000 : ms; left > 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch(); portal_tick();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if (wait && m.reply_serial == wait && (m.type == DBUS_RETURN || m.type == DBUS_ERROR)) wait = --rounds ? ping() : 0;
            if (ngot < 64 && m.type == DBUS_SIGNAL && m.sig && !strcmp(m.sig, "ua{sv}")) {
                Got *g = &got[ngot++];
                memset(g, 0, sizeof *g);
                snprintf(g->member, sizeof g->member, "%s", m.member ? m.member : "");
                snprintf(g->path, sizeof g->path, "%s", m.path ? m.path : "");
                DRd r;
                dr_init(&r, &m);
                g->code = dr_u32(&r);
                size_t end = dr_arr(&r, 8);
                while (!r.err && dr_more(&r, end)) {
                    dr_struct(&r);
                    const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
                    if (!strcmp(k, "restore_token") && !strcmp(sig, "s")) snprintf(g->token, sizeof g->token, "%s", dr_str(&r, NULL));
                    else if (!strcmp(k, "persist_mode") && !strcmp(sig, "u")) g->persist = dr_u32(&r);
                    else if (!strcmp(k, "uri") && !strcmp(sig, "s")) snprintf(g->uri, sizeof g->uri, "%s", dr_str(&r, NULL));
                    else if (!strcmp(k, "session_handle") && !strcmp(sig, "s")) snprintf(g->session, sizeof g->session, "%s", dr_str(&r, NULL));
                    else if (!strcmp(k, "uris") && !strcmp(sig, "as")) {
                        size_t e2 = dr_arr(&r, 4);
                        while (!r.err && dr_more(&r, e2)) { const char *u = dr_str(&r, NULL); if (!g->uri[0]) snprintf(g->uri, sizeof g->uri, "%s", u); }
                    } else if (!strcmp(k, "color") && !strcmp(sig, "(ddd)")) {
                        dr_struct(&r);
                        for (int i = 0; i < 3; i++) g->color[i] = get_double(&r);
                        g->has_color = 1;
                    } else dr_skip(&r, sig);
                }
            }
            dbus_msg_free(&m);
        }
        dbus_flush(&app);
        if (ms <= 200 && !rounds) return;
    }
}

static Got *last_response(void) {
    for (int i = ngot; i-- > 0;) if (!strcmp(got[i].member, "Response")) return &got[i];
    return NULL;
}

static void call(const char *iface, const char *member, const char *sig, DBuf *b, char *reply_path, char *err) {
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/portal/desktop", .iface = iface, .member = member,
               .dest = "org.freedesktop.portal.Desktop", .sig = sig };
    uint32_t s = dbus_send(&app, &h, b);
    dbus_flush(&app);
    if (reply_path) reply_path[0] = 0;
    if (err) err[0] = 0;
    for (int left = 2000; left > 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch(); portal_tick();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if ((m.type == DBUS_RETURN || m.type == DBUS_ERROR) && m.reply_serial == s) {
                if (m.type == DBUS_ERROR) { if (err) snprintf(err, 128, "%s", m.error ? m.error : "?"); }
                else if (reply_path && m.sig && !strcmp(m.sig, "o")) { DRd r; dr_init(&r, &m); snprintf(reply_path, 400, "%s", dr_str(&r, NULL)); }
                dbus_msg_free(&m);
                pump(150);
                return;
            }
            dbus_msg_free(&m);
        }
    }
}

/* the version property of an interface served at the portal's object (org.freedesktop.DBus.Properties.Get), or -1 */
#ifndef PORTAL_REAL_ID
static long prop_version(const char *iface) {
    DBuf b; dw_init(&b);
    dw_str(&b, iface);
    dw_str(&b, "version");
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/portal/desktop", .iface = "org.freedesktop.DBus.Properties", .member = "Get",
               .dest = "org.freedesktop.portal.Desktop", .sig = "ss" };
    uint32_t s = dbus_send(&app, &h, &b);
    dw_free(&b);
    dbus_flush(&app);
    long v = -1;
    for (int left = 2000; left > 0 && v < 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch(); portal_tick();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if (m.type == DBUS_RETURN && m.reply_serial == s && m.sig && !strcmp(m.sig, "v")) {
                DRd r; dr_init(&r, &m);
                const char *sig = dr_variant(&r);
                if (!r.err && sig && !strcmp(sig, "u")) v = dr_u32(&r);
            } else if (m.type == DBUS_ERROR && m.reply_serial == s) v = -2;
            dbus_msg_free(&m);
        }
    }
    return v;
}
#endif

static void opt_s(DBuf *b, const char *k, const char *v) { dw_struct(b); dw_str(b, k); dw_variant(b, "s"); dw_str(b, v); }
static void opt_u(DBuf *b, const char *k, uint32_t v) { dw_struct(b); dw_str(b, k); dw_variant(b, "u"); dw_u32(b, v); }

static void add_match(void) {
    DBuf b; dw_init(&b);
    dw_str(&b, "type='signal',interface='org.freedesktop.portal.Request'");
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "AddMatch", .dest = "org.freedesktop.DBus", .sig = "s" };
    dbus_send(&app, &h, &b); dw_free(&b);
    dbus_flush(&app);
}

static int json_id(void) { const char *p = strstr(last_json, "\"id\":"); return p ? atoi(p + 5) : 0; }

static uint32_t cast_types = 1;             /* what the next session asks for: 1 monitor, 2 window */
static char start_req[400];                 /* the last Start's request */
static void start_again(const char *session) {
    DBuf b; dw_init(&b);
    dw_str(&b, session);
    dw_str(&b, "");
    size_t a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "c3");
    dw_arr_end(&b, a);
    ngot = 0;
    call("org.freedesktop.portal.ScreenCast", "Start", "osa{sv}", &b, start_req, NULL);
    dw_free(&b);
    pump(200);
}
/* CreateSession + SelectSources (cast_types, persist 2, the restore token if any) + Start: the session's path */
static void cast_start(const char *stoken, const char *restore, char *session) {
    char req[400], err[128];
    DBuf b; dw_init(&b);
    size_t a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "c1");
    opt_s(&b, "session_handle_token", stoken);
    dw_arr_end(&b, a);
    ngot = 0;
    call("org.freedesktop.portal.ScreenCast", "CreateSession", "a{sv}", &b, req, err);
    dw_free(&b);
    Got *g = last_response();
    snprintf(session, 400, "%s", g ? g->session : "");
    dw_init(&b);
    dw_str(&b, session);
    a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "c2");
    opt_u(&b, "types", cast_types);
    opt_u(&b, "persist_mode", 2);
    if (restore) opt_s(&b, "restore_token", restore);
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.ScreenCast", "SelectSources", "oa{sv}", &b, req, err);
    dw_free(&b);
    start_again(session);
}

static void session_close(const char *session) {
    DHdr h = { .type = DBUS_CALL, .path = session, .iface = "org.freedesktop.portal.Session", .member = "Close",
               .dest = "org.freedesktop.portal.Desktop", .sig = NULL };
    dbus_send(&app, &h, NULL);
    dbus_flush(&app);
    pump(150);
}

__attribute__((unused)) static void request_away(const char *path) {
    DHdr h = { .type = DBUS_CALL, .path = path, .iface = "org.freedesktop.portal.Request", .member = "Close", .dest = "org.freedesktop.portal.Desktop" };
    dbus_send(&app, &h, NULL);
    dbus_flush(&app);
    pump(150);
}

static uint32_t cast_display = 51;          /* the monitor the person picks */
/* a share the person picks (cast_display), started: its session id, and the restore token in Start's answer */
static int shared(const char *stoken, char *session, char *token) {
    cast_start(stoken, NULL, session);
    int id = json_id();
    portal_cast_chosen(id, &(CastSource){ .kind = CAST_SRC_MONITOR, .display = cast_display }, 1);
    ngot = 0;
    portal_cast_streams(id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
    pump(100);
    Got *g = last_response();
    snprintf(token, 64, "%s", g ? g->token : "");
    return id;
}

static char shot_req[400] __attribute__((unused));
static void shot_call(const char *member) {
    char err[128];
    DBuf b; dw_init(&b);
    dw_str(&b, "");
    size_t a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "s1");
    dw_arr_end(&b, a);
    ngot = 0;
    call("org.freedesktop.portal.Screenshot", member, "sa{sv}", &b, shot_req, err);
    dw_free(&b);
    pump(150);
}

#ifndef PORTAL_REAL_ID
/* a session with token: 1 when it went to the chooser (then given up by the app), 0 when the token started it (then closed) */
static int asks_again(const char *stoken, const char *token) {
    char s[400];
    emits_cast = 0;
    int was = begun;
    cast_start(stoken, token, s);
    int chooser = emits_cast == 1 && begun == was;
    session_close(s);
    return chooser;
}

/* a Start while nobody is at the session: refused at once, with nothing on screen now or later */
static void refused_away(const char *stoken, const char *token) {
    char s[400];
    emits_cast = 0;
    int was = begun;
    cast_start(stoken, token, s);
    Got *g = last_response();
    CHECK(emits_cast == 0 && begun == was && g && g->code == 2);
    session_close(s);
}

/* a connection to the bus of a process of its own */
static int bus_socket(int fd) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char *p = getenv("DBUS_SESSION_BUS_ADDRESS");
    p = p ? strstr(p, "path=") : NULL;
    if (!p) return -1;
    snprintf(a.sun_path, sizeof a.sun_path, "%.*s", (int)strcspn(p + 5, ",;"), p + 5);
    return connect(fd, (struct sockaddr *)&a, sizeof a);
}
static pid_t helper;                        /* the process the bus says the connection is of */
static int hfd[4], hnext;
/* n connections of one process, the first of them open */
static int helper_connects(DConn *c, int n) {
    int ok[2];
    for (int i = 0; i < 4; i++) hfd[i] = i < n ? socket(AF_UNIX, SOCK_STREAM, 0) : -1;
    if (pipe(ok)) return -1;
    helper = fork();
    if (helper == 0) {
        char r = 'y';
        for (int i = 0; i < n; i++) if (bus_socket(hfd[i])) r = 'n';
        if (write(ok[1], &r, 1) != 1) _exit(1);
        for (;;) pause();
    }
    char r = 0;
    close(ok[1]);
    ssize_t got1 = read(ok[0], &r, 1);
    close(ok[0]);
    hnext = 1;
    return got1 == 1 && r == 'y' ? dbus_open(c, hfd[0], 2000) : -1;
}
static int helper_again(DConn *c) { return dbus_open(c, hfd[hnext++], 2000); }
static void helper_leaves(DConn *c) { shutdown(c->fd, SHUT_RDWR); dbus_close(c); }      /* the process has it too */
static void helper_end(void) { kill(helper, SIGKILL); waitpid(helper, NULL, 0); while (hnext < 4 && hfd[hnext] >= 0) close(hfd[hnext++]); }
static int connect_as_helper(DConn *c) { return helper_connects(c, 1); }

/* A scope is read by the pid's number: it counts only while the bus's pidfd says that is still the process that asks. */
static void test_ended(void) {
    char s[400];
    DConn first = app;
    fake_app = "flatpak:org.chromium.Chromium";
    for (int during = 0; during < 2; during++) {                /* ended before its scope is read, and as it is read */
        CHECK(connect_as_helper(&app) == 0);
        add_match();
        emits_cast = 0;
        cast_start("e0", NULL, s);
        CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"flatpak:org.chromium.Chromium\""));
        session_close(s);
        if (during) scope_kills = helper;
        else { kill(helper, SIGKILL); waitpid(helper, NULL, 0); }
        scopes_read = emits_cast = 0;
        cast_start("e1", NULL, s);
        CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"\"") && !strstr(last_json, "first") && scopes_read == during);
        session_close(s);
        emits_shot = 0;
        shot_call("Screenshot");
        CHECK(emits_shot == 1 && strstr(last_json, "\"who\":\"\"") && scopes_read == during);
        portal_shot_chosen(json_id(), &(CastSource){ .kind = CAST_SRC_MONITOR, .display = 51 }, NULL, "/x.png");
        int l = lent;
        portal_shot_saved(json_id(), 1, "/x.png");
        CHECK(lent == l);                                       /* and nothing is lent by that number */
        pump(100);
        dbus_close(&app);
        pump(100);
    }
    app = first;
}

/* Three choosers cancelled in a minute: a minute of "cancelled" with nothing on screen, said once. */
static void press_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    pressed = (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static void test_insist(void) {
    char s[400];
    fake_app = told_app = NULL;
    const CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    for (int i = 0; i < 3; i++) {
        emits_cast = 0;
        cast_start("i1", NULL, s);
        CHECK(emits_cast == 1);
        portal_cast_chosen(json_id(), NULL, 0);
        session_close(s);
    }
    for (int i = 0; i < 2; i++) {
        emits_cast = 0;
        last_kind[0] = 0;
        cast_start("i2", NULL, s);
        Got *g = last_response();
        CHECK(emits_cast == 0 && g && g->code == 1 && !strcmp(last_kind, i ? "" : "portal-cast-refused"));
        if (!i) CHECK(!strcmp(last_json, "{\"who\":\"\",\"many\":true}"));
        session_close(s);
    }
    emits_shot = 0;
    shot_call("Screenshot");                                    /* a screenshot's chooser is the same one */
    Got *g = last_response();
    CHECK(emits_shot == 0 && g && g->code == 1);
    fake_app = "flatpak:org.example.Other";                     /* an app that can be told apart isn't in that count */
    emits_cast = 0;
    cast_start("i3", NULL, s);
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), NULL, 0);
    session_close(s);
    /* the person passes over the tabs of the program's own dialog and cancels each one's chooser: they aren't shut out */
    fake_app = "flatpak:org.example.Tabs";
    for (int k = 0; k < 2; k++) {                               /* k: one press only, good for one chooser */
        int shown = 0;
        skew_s += 61;
        for (int i = 0; i < 12; i++) {
            if (!k || !i) press_now();
            emits_cast = emits_shot = 0;
            if (i == 1) shot_call("Screenshot"); else cast_start("i5", NULL, s);
            shown += emits_cast + emits_shot;
            if (emits_shot) portal_shot_chosen(json_id(), NULL, NULL, NULL);
            else if (emits_cast) portal_cast_chosen(json_id(), NULL, 0);
            if (i != 1) session_close(s);
        }
        CHECK(shown == (k ? 4 : 9));                            /* a third each; and not without end */
    }
    /* what doesn't count as the person opening it: three cancels and a minute, as ever */
    for (int k = 0; k < 6; k++) {
        int shown = 0;
        skew_s += 61;
        pressed = 0;
        fake_app = k == 2 ? NULL : "flatpak:org.example.Tabs";  /* 2: a program that can't be told apart */
        press_elsewhere = k == 1;                               /* 1: in another program's window */
        for (int i = 0; i < 7; i++) {
            if (k < 3) press_now();
            if (k == 0) skew_s += 4;                            /* 0: too long ago */
            emits_cast = emits_shot = 0;
            if (k == 4) shot_call("Screenshot"); else cast_start("i6", NULL, s);
            shown += emits_cast + emits_shot;
            if (k >= 3 && !(k == 5 && i)) press_now();      /* 3, 4, 5: on the chooser before, not after it went */
            if (k == 5 && !i) { session_close(s); skew_s += 2; continue; }      /* 5: that one the program closed itself */
            if (emits_shot) portal_shot_chosen(json_id(), NULL, NULL, NULL);
            else if (emits_cast) portal_cast_chosen(json_id(), NULL, 0);
            if (k != 4) session_close(s);
        }
        if (shown != (k == 5 ? 4 : 3)) fprintf(stderr, "a press that doesn't count, %d: %d choosers\n", k, shown);
        CHECK(shown == (k == 5 ? 4 : 3));
    }
    press_elsewhere = 0;
    fake_app = "flatpak:org.example.Tabs";
    pressed = 0;
    skew_s += 61;
    for (int i = 0; i < 5; i++) {                               /* choosing in between: no limit */
        emits_cast = 0;
        cast_start("i4", NULL, s);
        CHECK(emits_cast == 1);
        if (i % 2) portal_cast_chosen(json_id(), NULL, 0); else portal_cast_chosen(json_id(), &mon, 1);
        session_close(s);
    }
}

/* "The whole screen without asking": no chooser, a notice each time it starts, and every way back to the chooser. */
static void test_whole(void) {
    char s[400];
    fake_app = NULL;
    told_app = "desktop:google-chrome";
    perm_state = CASTPERM_ALLOW;
    whole_on = alone = 1;
    for (int k = 0; k < 2; k++) {                               /* each time, not only the first */
        emits_cast = 0;
        int was = begun;
        cast_start("w1", NULL, s);
        CHECK(emits_cast == 0 && begun == was + 1 && begun_n == 1 && begun_src[0].kind == CAST_SRC_MONITOR && begun_src[0].display == 77);
        CHECK(strcmp(last_kind, "portal-cast-whole") != 0);     /* said when it is true: once it runs */
        portal_cast_streams(begun_id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
        CHECK(!strcmp(last_kind, "portal-cast-whole") && strstr(last_json, "\"who\":\"desktop:google-chrome\"") && json_id() == begun_id);
        pump(100);
        Got *g = last_response();
        CHECK(g && g->code == 0 && !g->token[0]);               /* nothing to come back with */
        session_close(s);
    }
    /* asks_again: 1 the chooser */
    alone = 0; CHECK(asks_again("w2", NULL)); alone = 1;        /* two displays, somebody watching, an agent's click */
    whole_on = 0; CHECK(asks_again("w3", NULL)); whole_on = 1;
    cast_types = 2; CHECK(asks_again("w4", NULL));              /* a window */
    cast_types = 3; CHECK(asks_again("w5", NULL)); cast_types = 1;
    told_app = NULL; CHECK(asks_again("w6", NULL));             /* a program that can't be told apart */
    fake_app = "desktop:lordos-web-meeting"; CHECK(asks_again("w7", NULL)); fake_app = NULL;    /* named, not told for sure */
    told_app = "desktop:google-chrome";
    screen_blocked = 1;                                         /* a restriction wins */
    emits_cast = 0;
    int was = begun;
    cast_start("w8", NULL, s);
    CHECK(emits_cast == 0 && begun == was && last_response() && last_response()->code == 2);
    screen_blocked = 0;
    portal_cast_away(1); refused_away("w9", NULL); portal_cast_away(0);         /* and the lock */
    perm_state = CASTPERM_DENY;
    cast_start("w10", NULL, s);
    CHECK(emits_cast == 0 && begun == was && last_response() && last_response()->code == 2);
    shot_call("Screenshot");                                    /* a picture of it: refused, and with a yes, asked as always */
    CHECK(strcmp(last_kind, "portal-shot") != 0);
    perm_state = CASTPERM_ALLOW;
    shot_call("Screenshot");
    CHECK(!strcmp(last_kind, "portal-shot"));
    portal_shot_chosen(json_id(), NULL, NULL, NULL);
    whole_on = alone = 0;
    told_app = NULL;
}

/* A program that takes its own chooser away has to wait a moment, more each time; nobody else does. */
static void test_closes(void) {
    char s[400];
    Got *g;
    fake_app = told_app = NULL;
    closes_count = 1;
    for (int i = 0; i < 3; i++) {
        emits_cast = 0;
        cast_start("c1", NULL, s);
        CHECK(emits_cast == 1);
        session_close(s);
        emits_cast = 0;
        last_kind[0] = 0;
        cast_start("c2", NULL, s);                              /* at once: nothing on screen; said when it is a minute */
        g = last_response();
        CHECK(emits_cast == 0 && g && g->code == 1 && !strcmp(last_kind, i < 2 ? "" : "portal-cast-refused"));
        session_close(s);                                       /* with no chooser up: no count */
        if (i < 2) pump((int)CSM_CLOSED_MS + 100);
    }
    DConn first = app;
    CHECK(connect_as_helper(&app) == 0);
    add_match();
    emits_cast = 0;
    cast_start("c3", NULL, s);                                  /* another program that can't be told apart either */
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), &(CastSource){ .kind = CAST_SRC_MONITOR, .display = 51 }, 1);
    session_close(s);
    emits_cast = 0;
    cast_start("c4", NULL, s);                                  /* closed after a choice: that is how Chrome does it */
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), &(CastSource){ .kind = CAST_SRC_MONITOR, .display = 51 }, 1);
    session_close(s);
    shot_call("Screenshot");
    CHECK(!strcmp(last_kind, "portal-shot"));
    dbus_close(&app);
    app = first;
    kill(helper, SIGKILL);
    waitpid(helper, NULL, 0);
    pump((int)CSM_CLOSED_MS + 100);
    emits_cast = 0;
    cast_start("c5", NULL, s);                                  /* the third in a minute: a minute */
    g = last_response();
    CHECK(emits_cast == 0 && g && g->code == 1);
    session_close(s);
    skew_s += 61;
    /* leaving the bus with it is taking it away; and the minute is said, once, to a program told apart too */
    for (int known = 0; known < 2; known++) {
        fake_app = known ? "flatpak:org.example.Leaves" : NULL;
        for (int i = 0; i < 4; i++) {
            CHECK((i ? helper_again(&app) : helper_connects(&app, 4)) == 0);
            add_match();
            emits_cast = emits_shot = 0;
            last_kind[0] = 0;
            if (i == 1) shot_call("Screenshot"); else cast_start("c6", NULL, s);
            if (i < 3) CHECK(emits_cast + emits_shot == 1);
            else {
                g = last_response();
                CHECK(emits_cast == 0 && g && g->code == 1 && !strcmp(last_kind, "portal-cast-refused") &&
                      !strcmp(last_json, known ? "{\"who\":\"flatpak:org.example.Leaves\",\"many\":true}" : "{\"who\":\"\",\"many\":true}"));
                session_close(s);
                last_kind[0] = 0;
                cast_start("c7", NULL, s);
                g = last_response();
                CHECK(g && g->code == 1 && !last_kind[0]);
            }
            DConn gone = app;
            app = first;
            helper_leaves(&gone);
            pump(150);
            if (i < 2) skew_s += 3;                             /* past the moment, not the minute */
        }
        helper_end();
    }
    closes_count = 0;
}

/* The packages' lists are still being read when it asks: it waits, the desktop doesn't, and nothing of its answer is lost. */
static void test_lists(void) {
    char s[400], s2[400];
    const CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    fake_app = "flatpak:org.example.App";
    told_app = NULL;
    CHECK(portal_timeout() < 0);
    lists_slow = 1;
    emits_cast = 0;
    int was = begun;
    cast_start("q1", NULL, s);
    CHECK(emits_cast == 0 && !last_response() && portal_timeout() > 0);
    for (int id = 0; id < 400; id++) { portal_cast_chosen(id, &mon, 1); portal_cast_allow(id, 1); }   /* no answer before the question */
    CHECK(begun == was && !last_response() && portal_cast_thumb(json_id(), &mon) == 0);
    lists_slow = 0;
    pump(100);
    CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"flatpak:org.example.App\"") && portal_timeout() < 0);
    portal_cast_chosen(json_id(), &mon, 1);
    CHECK(begun == was + 1);
    session_close(s);
    /* closed, or the session locked, meanwhile: no chooser when they are there */
    for (int k = 0; k < 2; k++) {
        lists_slow = 1;
        emits_cast = 0;
        cast_start("q2", NULL, s);
        if (k) { portal_cast_away(1); pump(100); portal_cast_away(0); } else session_close(s);
        CHECK(portal_timeout() < 0);
        lists_slow = 0;
        pump(100);
        CHECK(emits_cast == 0);
        Got *g = last_response();
        if (k) CHECK(g && g->code == 2);
    }
    /* the request closed and asked again in the same session: a whole wait of its own, and it isn't one taken away */
    for (int shot = 0; shot < 2; shot++) {
        lists_slow = 1;
        emits_cast = emits_shot = 0;
        if (shot) shot_call("Screenshot"); else cast_start("q4", NULL, s);
        skew_s += 10;
        request_away(shot ? shot_req : start_req);
        CHECK(portal_timeout() < 0 && !last_response());
        if (shot) shot_call("Screenshot"); else start_again(s);
        skew_s += 10;
        pump(100);
        CHECK(emits_cast + emits_shot == 0 && !last_response() && portal_timeout() > 0);
        skew_s += 6;
        pump(100);
        CHECK(emits_cast + emits_shot == 1);
        if (shot) portal_shot_chosen(json_id(), NULL, NULL, NULL); else { portal_cast_chosen(json_id(), &mon, 1); session_close(s); }
    }
    /* a screenshot; and one whose process ends while it waits is nobody any more */
    lists_slow = 1;
    emits_shot = 0;
    shot_call("Screenshot");
    CHECK(emits_shot == 0 && !last_response() && portal_timeout() > 0);
    lists_slow = 0;
    pump(100);
    CHECK(emits_shot == 1 && strstr(last_json, "\"who\":\"flatpak:org.example.App\""));
    portal_shot_chosen(json_id(), NULL, NULL, NULL);
    DConn first = app;
    CHECK(connect_as_helper(&app) == 0);
    add_match();
    lists_slow = 1;
    cast_start("q3", NULL, s2);
    kill(helper, SIGKILL);
    waitpid(helper, NULL, 0);
    emits_cast = 0;
    lists_slow = 0;
    pump(100);
    CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"\""));
    portal_cast_chosen(json_id(), &mon, 1);
    session_close(s2);
    dbus_close(&app);
    app = first;
    pump(100);
}

/* While one only waits for the lists, whoever asks waits behind it, first come first served; once a chooser is on screen, a
 * new request is told so. */
static void swap(DConn *o) { DConn t = app; app = *o; *o = t; }
static void test_line(void) {
    char s[400], s2[400], err[128], req[400], one_req[400];
    const CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    DConn other;                            /* the one that isn't talking */
    DBuf b;
    size_t a;
    fake_app = "flatpak:org.example.App";
    told_app = NULL;
    CHECK(connect_as_helper(&other) == 0);
    lists_slow = 1;
    emits_cast = emits_shot = 0;
    cast_start("n1", NULL, s);
    swap(&other);
    add_match();
    shot_call("Screenshot");
    CHECK(!last_response());                                    /* neither refused nor answered */
    dw_init(&b);                                                /* one waiting for each program: another of its own isn't taken */
    dw_str(&b, "");
    a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.Screenshot", "PickColor", "sa{sv}", &b, req, err);
    dw_free(&b);
    CHECK(!strcmp(err, "org.freedesktop.portal.Error.Failed"));
    cast_start("n2", NULL, s2);
    swap(&other);
    shot_call("PickColor");                                     /* the other's is */
    CHECK(!last_response());
    swap(&other);
    CHECK(!last_response() && emits_cast == 0 && emits_shot == 0);
    lists_slow = 0;
    pump(100);
    CHECK(emits_cast == 1 && emits_shot == 0 && !strcmp(last_kind, "portal-cast") && portal_timeout() > 50);
    int one = json_id(), was = begun;
    dw_init(&b);
    dw_str(&b, "");
    a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.Screenshot", "Screenshot", "sa{sv}", &b, req, err);     /* now one is on screen */
    dw_free(&b);
    CHECK(!strcmp(err, "org.freedesktop.portal.Error.Failed"));
    portal_cast_chosen(one, &mon, 1);
    CHECK(begun == was + 1 && begun_id == one);
    pump(100);
    CHECK(emits_cast == 1 && emits_shot == 1 && !strcmp(last_kind, "portal-shot") && strstr(last_json, "\"color\":false"));
    portal_shot_chosen(json_id(), NULL, NULL, NULL);
    pump(100);                                                  /* the session asked before the picked color got its turn to ask */
    CHECK(emits_cast == 2 && emits_shot == 1);
    portal_cast_chosen(json_id(), &mon, 1);
    pump(100);
    CHECK(emits_shot == 2 && strstr(last_json, "\"color\":true"));
    portal_shot_chosen(json_id(), NULL, NULL, NULL);            /* a color's isn't a picture's answer */
    portal_color_chosen(json_id(), NULL, 0, 0);
    pump(50);
    CHECK(portal_timeout() < 0);
    /* a screenshot first, and a share that waited for the lists with it: behind it all the same */
    session_close(s2);
    lists_slow = 1;
    emits_cast = emits_shot = 0;
    shot_call("Screenshot");
    cast_start("n6", NULL, s2);
    lists_slow = 0;
    pump(100);
    CHECK(emits_shot == 1 && emits_cast == 0);
    portal_shot_chosen(json_id(), NULL, NULL, NULL);
    pump(150);
    CHECK(emits_shot == 1 && emits_cast == 1);
    portal_cast_chosen(json_id(), NULL, 0);
    /* in line, and closed, locked or gone: nothing of it comes up, and the other's does */
    for (int k = 0; k < 3; k++) {
        swap(&other);                                          /* the first one again */
        session_close(s);
        skew_s += 61;                                           /* the cancels of before don't count */
        lists_slow = 1;
        cast_start("n4", NULL, s);
        swap(&other);
        session_close(s2);
        ngot = 0;
        for (int i = 0; i < (k < 2 ? 2 : 1); i++) {
            if (i) swap(&other);                               /* a color for the first one */
            dw_init(&b);
            dw_str(&b, "");
            a = dw_arr_begin(&b, 8);
            opt_s(&b, "handle_token", i ? "t2" : "t1");
            dw_arr_end(&b, a);
            call("org.freedesktop.portal.Screenshot", i ? "PickColor" : "Screenshot", "sa{sv}", &b, i ? req : one_req, err);
            dw_free(&b);
            CHECK(!err[0]);
            if (i && k == 0) request_away(req);
            if (i) swap(&other);
        }
        cast_start("n5", NULL, s2);
        ngot = 0;
        if (k == 0) { request_away(one_req); session_close(s2); }
        else if (k == 1) {
            portal_cast_away(1);
            pump(100);
            portal_cast_away(0);
            int refused = 0;
            for (int i = 0; i < ngot; i++) refused += got[i].code == 2;
            CHECK(refused == 2);                                /* the first one's went to its own connection */
        } else { helper_leaves(&app); app = other; pump(100); }
        emits_cast = emits_shot = 0;
        lists_slow = 0;
        pump(150);
        CHECK(emits_cast == (k != 1));
        if (emits_cast) portal_cast_chosen(json_id(), NULL, 0);
        pump(150);
        CHECK(emits_cast == (k != 1) && emits_shot == 0 && portal_timeout() < 0);
    }
    session_close(s);                                           /* the second one has gone */
    helper_end();
    /* one process with two connections has one waiting all the same, behind another's or not */
    for (int k = 0; k < 2; k++) {
        DConn one2, two, first = app;
        CHECK(helper_connects(&one2, 2) == 0 && helper_again(&two) == 0);
        lists_slow = 1;
        emits_shot = 0;
        if (k) shot_call("Screenshot");
        app = one2;
        add_match();
        shot_call("Screenshot");
        CHECK(!last_response());
        one2 = app;
        app = two;
        add_match();
        shot_call("PickColor");
        Got *g = last_response();
        CHECK(g && g->code == 2);
        helper_leaves(&app);
        app = one2;
        helper_leaves(&app);
        app = first;
        pump(100);
        if (k) portal_cast_away(1);
        portal_cast_away(0);
        lists_slow = 0;
        pump(100);
        CHECK(emits_shot == 0 && portal_timeout() < 0);
        helper_end();
    }
}

/* The lists never come: after a while the request goes on without them, as nobody known; and what only they could say about
 * a refused program is taken for a no. */
static void test_no_lists(void) {
    char s[400];
    const CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    fake_app = told_app = NULL;
    lists_slow = 1;
    emits_cast = 0;
    cast_start("z1", NULL, s);
    skew_s += 14;
    pump(100);
    CHECK(emits_cast == 0 && !last_response());
    skew_s += 2;
    pump(100);
    CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"\"") && portal_timeout() < 0);
    portal_cast_chosen(json_id(), &mon, 1);
    portal_cast_streams(begun_id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
    pump(50);
    by_file = "desktop:google-chrome";
    for (int shot = 0; shot < 2; shot++) {
        char s2[400] = "";
        emits_cast = emits_shot = 0;
        last_kind[0] = 0;
        if (shot) shot_call("Screenshot"); else cast_start("z2", NULL, s2);
        CHECK(!last_response());
        skew_s += 16;
        pump(100);
        Got *g = last_response();
        CHECK(emits_cast + emits_shot == 0 && g && g->code == 2 && !last_kind[0]);
        if (!shot) session_close(s2);
    }
    /* "Don't Allow", with a program of no name sharing: it ends when the lists say it is the one, or when they don't come */
    for (int late = 0; late < 2; late++) {
        if (late) {
            lists_slow = 0;
            by_file = NULL;
            cast_start("z3", NULL, s);
            portal_cast_chosen(json_id(), &mon, 1);
            portal_cast_streams(begun_id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
            pump(50);
            lists_slow = 1;
            by_file = "desktop:google-chrome";
        }
        told_app = "desktop:google-chrome";
        perm_state = CASTPERM_DENY;
        emits_runs = 0;
        portal_cast_perm(told_app);
        pump(100);
        CHECK(emits_runs == 0 && portal_timeout() > 0);        /* goes on for now */
        if (late) skew_s += 16; else lists_slow = 0;
        pump(100);
        CHECK(emits_runs == 1 && portal_timeout() < 0);        /* and it ended */
        perm_state = 0;
        told_app = NULL;
        session_close(s);
    }
    lists_slow = 0;
    by_file = NULL;
}

/* Locked, or another user's turn: refused, and what was on screen goes. */
static void test_away(void) {
    char s[400];
    fake_app = "flatpak:org.example.App";
    told_app = NULL;
    for (int k = 0; k < 2; k++) {
        cast_start("l1", NULL, s);                              /* the chooser is up as it locks; then its share is starting */
        int id = json_id();
        if (k) portal_cast_chosen(id, &(CastSource){ .kind = CAST_SRC_MONITOR, .display = 51 }, 1);
        ngot = 0;
        last_kind[0] = 0;
        portal_cast_away(1);
        pump(100);
        Got *g = last_response();
        CHECK(g && g->code == 2 && (k || !strcmp(last_kind, "portal-cast-gone")));
        portal_cast_chosen(id, &(CastSource){ .kind = CAST_SRC_MONITOR, .display = 51 }, 1);     /* a click that was on its way */
        pump(50);
        portal_cast_away(0);
    }
    shot_call("Screenshot");
    ngot = 0;
    portal_cast_away(1);
    pump(100);
    Got *g = last_response();
    CHECK(g && g->code == 2 && !strcmp(last_kind, "portal-shot-gone"));
    emits_shot = 0;
    shot_call("PickColor");
    g = last_response();
    CHECK(emits_shot == 0 && g && g->code == 2);
    refused_away("l2", NULL);
    portal_cast_away(0);
    CHECK(asks_again("l3", NULL));
}
#endif

#ifndef PORTAL_REAL_ID
/* A program LordOS can't tell (Chrome: its browser process leaves its scope): a token of the bus connection the person
 * answered (approved 2026-12-29). A real browser: tests/screencast_browser.py. */
static void test_unknown_token(void) {
    char s[400], t[64], t2[64];
    fake_app = NULL;
    shared("u1", s, t);
    CHECK(strlen(t) == 32);
    CHECK(strstr(last_json, "\"who\":\"\"") != NULL);            /* the chooser still says it is unknown */
    session_close(s);                                           /* Chrome closes its preview, then asks for the share */
    emits_cast = 0;
    int was = begun;
    cast_start("u2", t, s);
    CHECK(emits_cast == 0 && begun == was + 1);                 /* no second chooser */
    CHECK(begun_n == 1 && begun_src[0].kind == CAST_SRC_MONITOR && begun_src[0].display == 51);    /* what was picked */
    ngot = 0;
    portal_cast_streams(begun_id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
    pump(100);
    Got *g = last_response();
    CHECK(g && g->code == 0 && !g->token[0]);                   /* and that share gives none */
    session_close(s);
    CHECK(asks_again("u3", t));                                 /* once */
    CHECK(asks_again("u4", NULL));                              /* without the token: the chooser */

    /* a second share in the same dialog (a screen, then a window): each its own; the kind asked for has to be the one picked */
    shared("u5", s, t);
    session_close(s);
    cast_types = 2;
    CHECK(asks_again("u6", t));
    cast_types = 1;
    /* two choices, each with its own token ("Choose a different screen" in Chrome's dialog): the one presented decides */
    shared("p1", s, t);
    session_close(s);
    cast_display = 52;
    shared("p2", s, t2);
    session_close(s);
    cast_display = 51;
    CHECK(!asks_again("p3", t2) && begun_src[0].display == 52);
    CHECK(!asks_again("p4", t) && begun_src[0].display == 51);

    /* the program closed what was answered: a few seconds, not the whole CSM_TOKEN_MS */
    shared("q1", s, t);
    session_close(s);
    pump(5200);                                                  /* CSM_TOKEN_CLOSED_MS */
    CHECK(asks_again("q2", t));

    /* another connection, of the same program even, with that very token: the chooser, and the token stays its owner's */
    shared("u7", s, t);
    session_close(s);
    DConn first = app, second;
    int fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open(&second, fd, 2000) == 0);
    app = second;
    add_match();
    CHECK(asks_again("u8", t));
    second = app;
    app = first;
    CHECK(!asks_again("u9", t));

    /* the person's Stop, every share ending, a lock */
    int id = shared("v1", s, t);
    portal_cast_stop(id);
    pump(100);
    CHECK(asks_again("v2", t));
    shared("v3", s, t);
    session_close(s);
    portal_cast_tokens_drop();
    CHECK(asks_again("v4", t));
    shared("v5", s, t);
    session_close(s);
    portal_cast_away(1);
    refused_away("v6", t);
    portal_cast_away(0);
    CHECK(asks_again("v7", t));

    /* the gate comes first: an app with "no screen capture" started meanwhile, and it may be this one */
    shared("w1", s, t);
    session_close(s);
    restricted_running = 1;
    was = begun;
    emits_cast = 0;
    ngot = 0;
    cast_start("w2", t, s);
    g = last_response();
    CHECK(emits_cast == 0 && begun == was && g && g->code == 2);
    session_close(s);
    restricted_running = 0;

    /* a verified app's token isn't the connection's, nor the other way round */
    shared("w3", s, t);
    session_close(s);
    fake_app = "desktop:google-chrome";
    CHECK(asks_again("w4", t));
    /* its scope alone doesn't tell it apart: the chooser calls it unknown (and warns); a web app of LordOS's own is named */
    cast_start("w4b", NULL, s);
    CHECK(strstr(last_json, "\"id\"") && strstr(last_json, "\"who\":\"\""));
    session_close(s);
    fake_app = "desktop:lordos-web-meeting";
    cast_start("w4c", NULL, s);
    CHECK(strstr(last_json, "\"who\":\"desktop:lordos-web-meeting\"") && !strstr(last_json, "first"));
    session_close(s);
    fake_app = "desktop:google-chrome";
    shared("w5", s, t2);
    session_close(s);
    fake_app = NULL;
    CHECK(asks_again("w6", t2));

    /* the connection leaves the bus with its share: the token is gone from lord-server's memory (castsm_test.c), and the
     * desktop goes on */
    app = second;
    shared("x1", s, t);
    CHECK(strlen(t) == 32);
    dbus_close(&app);
    app = first;
    pump(200);
    CHECK(asks_again("x2", t));
    fake_app = "flatpak:org.chromium.Chromium";
}

/* The first question about a program LordOS can tell (docs/LINUX-APP-PERMISSIONS.md): Chrome, out of its scope, is the
 * process the launcher started. */
static void test_permission(void) {
    char s[400], t[64];
    const CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    fake_app = NULL;
    told_app = "desktop:google-chrome";
    perm_state = CASTPERM_ASK;
    perm_sets = 0;
    emits_cast = 0;
    int was = begun;
    cast_start("p1", NULL, s);
    CHECK(told_pidfd >= 0);                                     /* the bus gave a pidfd of the caller */
    CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"desktop:google-chrome\"") && strstr(last_json, "\"first\":true"));
    int id = json_id();
    CHECK(portal_cast_thumb(id, &mon) == 0);                    /* no picture before the yes */
    CHECK(portal_cast_allow(id + 1, 1) == 1);                   /* another request's: nothing */
    CHECK(perm_sets == 0);
    portal_cast_allow(id, 1);
    CHECK(perm_sets == 1 && perm_state == CASTPERM_ALLOW && begun == was && !last_response());  /* yes shares nothing by itself */
    portal_cast_allow(id, 0);                                   /* answered already */
    CHECK(perm_sets == 1 && perm_state == CASTPERM_ALLOW);
    portal_cast_chosen(id, &mon, 1);
    portal_cast_streams(id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
    pump(100);
    Got *g = last_response();
    CHECK(begun == was + 1 && g && g->code == 0 && strlen(g->token) == 32);
    CHECK(strstr(last_json, "\"who\":\"desktop:google-chrome\"") != NULL);     /* the indicator's name */
    snprintf(t, sizeof t, "%s", g ? g->token : "");
    session_close(s);
    CHECK(!asks_again("p2", t));                                /* the choice of a moment ago, as before */

    emits_cast = 0;
    cast_start("p3", NULL, s);                                  /* allowed: the chooser alone */
    CHECK(emits_cast == 1 && !strstr(last_json, "first"));
    portal_cast_chosen(json_id(), NULL, 0);
    session_close(s);

    /* taken back in Settings: asked again, and a token of before is no way round it */
    shared("p4", s, t);
    session_close(s);
    perm_state = CASTPERM_ASK;
    was = begun;
    emits_cast = 0;
    cast_start("p5", t, s);
    CHECK(emits_cast == 1 && strstr(last_json, "\"first\":true") && begun == was);
    /* a source sent without the answer is a cancel */
    portal_cast_chosen(json_id(), &mon, 1);
    pump(100);
    g = last_response();
    CHECK(begun == was && g && g->code == 1);
    session_close(s);

    cast_start("p6", NULL, s);
    portal_cast_allow(json_id(), 0);                            /* Don't Allow: cancelled, kept */
    pump(100);
    g = last_response();
    CHECK(perm_state == CASTPERM_DENY && g && g->code == 1 && begun == was);
    session_close(s);
    emits_cast = 0;
    cast_start("p7", NULL, s);                                  /* from now on refused, with the notice */
    g = last_response();
    CHECK(emits_cast == 0 && g && g->code == 2 && begun == was);
    CHECK(!strcmp(last_kind, "portal-cast-refused") && !strcmp(last_json, "{\"who\":\"desktop:google-chrome\"}"));
    session_close(s);

    /* the same program started another way: nobody can tell it for a yes, its file is enough for a no */
    told_app = NULL;
    by_file = "desktop:google-chrome";
    last_kind[0] = 0;
    cast_start("p8", NULL, s);
    g = last_response();
    CHECK(emits_cast == 0 && g && g->code == 2 && !strcmp(last_kind, "portal-cast-refused"));
    session_close(s);
    by_file = NULL;
    cast_start("p9", NULL, s);                                  /* any other unknown program: the chooser, no question */
    CHECK(emits_cast == 1 && strstr(last_json, "\"who\":\"\"") && !strstr(last_json, "first"));
    portal_cast_allow(json_id(), 1);                            /* and nothing can be kept about it */
    CHECK(perm_sets == 2);
    portal_cast_chosen(json_id(), NULL, 0);
    session_close(s);

    /* refused in Settings while it shares: it stops */
    told_app = "desktop:google-chrome";
    perm_state = CASTPERM_ALLOW;
    int run = shared("pa", s, t);
    CHECK(run > 0 && strstr(last_json, "\"id\"") != NULL);
    portal_cast_perm("desktop:firefox-esr");
    CHECK(strstr(last_json, "\"id\"") != NULL);
    perm_state = CASTPERM_DENY;
    portal_cast_perm("desktop:google-chrome");
    CHECK(!strcmp(last_kind, "portal-casts") && !strcmp(last_json, "[]"));

    /* a share that is on, of the same program started another way: LordOS had no name for it, its process is enough */
    told_app = NULL;
    run = shared("pc", s, t);
    CHECK(run > 0 && strstr(last_json, "\"who\":\"\"") != NULL);
    told_app = "desktop:google-chrome";                         /* (castperm_get answers for it) */
    perm_state = CASTPERM_ALLOW;
    portal_cast_perm("desktop:google-chrome");                  /* a yes ends nothing */
    CHECK(strstr(last_json, "\"id\"") != NULL);
    perm_state = CASTPERM_DENY;
    portal_cast_perm("desktop:google-chrome");                  /* a no to a program whose file it doesn't run */
    CHECK(denied_pid == (int)getpid() && strstr(last_json, "\"id\"") != NULL);
    by_file = "desktop:google-chrome";
    portal_cast_perm("desktop:google-chrome");
    CHECK(!strcmp(last_kind, "portal-casts") && !strcmp(last_json, "[]"));
    /* the same when the no is the answer to the question itself */
    by_file = NULL;
    told_app = NULL;
    run = shared("pd", s, t);
    CHECK(run > 0);
    told_app = "desktop:google-chrome";
    perm_state = CASTPERM_ASK;
    char s2[400];
    cast_start("pe", NULL, s2);
    CHECK(strstr(last_json, "\"first\":true") != NULL);
    by_file = "desktop:google-chrome";
    portal_cast_allow(json_id(), 0);
    pump(100);
    CHECK(perm_state == CASTPERM_DENY && !strcmp(last_kind, "portal-casts") && !strcmp(last_json, "[]"));
    session_close(s2);

    /* a no that couldn't be saved: said, and what is shared ends all the same */
    by_file = NULL;
    told_app = NULL;
    run = shared("pf", s, t);
    told_app = "desktop:google-chrome";
    perm_state = CASTPERM_ASK;
    cast_start("pg", NULL, s2);
    by_file = "desktop:google-chrome";
    perm_unsaved = 1;
    CHECK(run > 0 && portal_cast_allow(json_id(), 0) == 0);
    perm_unsaved = 0;
    pump(100);
    CHECK(!strcmp(last_kind, "portal-casts") && !strcmp(last_json, "[]"));
    session_close(s2);

    /* a screenshot's chooser that is up closes as a share does: by its program too */
    by_file = told_app = NULL;
    shot_call("Screenshot");
    CHECK(!strcmp(last_kind, "portal-shot"));
    told_app = "desktop:google-chrome";
    perm_state = CASTPERM_DENY;
    portal_cast_perm("desktop:google-chrome");
    CHECK(!last_response());                                    /* another program's no */
    by_file = "desktop:google-chrome";
    portal_cast_perm("desktop:google-chrome");
    pump(100);
    g = last_response();
    CHECK(g && g->code == 2 && !strcmp(last_kind, "portal-shot-gone"));

    /* a screenshot is the screen: the same caller, the same no */
    int shots = emits_shot;
    char req[400], err[128];
    for (int k = 0; k < 3; k++) {                               /* told apart; started another way; under another name */
        told_app = k == 0 ? "desktop:google-chrome" : NULL;
        by_file = k ? "desktop:google-chrome" : NULL;
        fake_app = k == 2 ? "desktop:my-own-entry" : NULL;
        last_kind[0] = 0;
        ngot = 0;
        DBuf b;
        dw_init(&b);
        dw_str(&b, "");
        size_t a = dw_arr_begin(&b, 8);
        opt_s(&b, "handle_token", "sh1");
        dw_arr_end(&b, a);
        call("org.freedesktop.portal.Screenshot", "Screenshot", "sa{sv}", &b, req, err);
        dw_free(&b);
        pump(200);
        g = last_response();
        CHECK(emits_shot == shots && g && g->code == 2 && !strcmp(last_kind, "portal-cast-refused"));
    }
    fake_app = NULL;
    by_file = NULL;
    told_app = "desktop:google-chrome";

    /* the firewall's "no screen capture" reaches it too, though it left its scope */
    perm_state = CASTPERM_ALLOW;
    screen_blocked = 1;
    emits_cast = 0;
    cast_start("pb", NULL, s);
    g = last_response();
    CHECK(emits_cast == 0 && g && g->code == 2);
    screen_blocked = 0;
    session_close(s);
    told_app = NULL;
    perm_state = 0;
    fake_app = "flatpak:org.chromium.Chromium";
}

/* ---- org.freedesktop.portal.Notification (approved 2026-11-27 with limits) ---- */
static void note_opt_s(DBuf *b, const char *k, const char *v) { dw_struct(b); dw_str(b, k); dw_variant(b, "s"); dw_str(b, v); }
static void note_button(DBuf *b, const char *label, const char *action, const char *target) {
    size_t a = dw_arr_begin(b, 8);
    if (label) note_opt_s(b, "label", label);
    if (action) note_opt_s(b, "action", action);
    if (target) note_opt_s(b, "target", target);
    dw_arr_end(b, a);
}
/* AddNotification(id, { title, body, priority, default-action, icon, buttons }) */
static void note_add(const char *id, const char *title, int buttons, char *err) {
    DBuf b; dw_init(&b);
    dw_str(&b, id);
    size_t a = dw_arr_begin(&b, 8);
    note_opt_s(&b, "title", title);
    note_opt_s(&b, "body", "line one\nline two\x07");
    note_opt_s(&b, "priority", "urgent");
    note_opt_s(&b, "default-action", "app.open");
    /* an icon the app sends is read past: the shell draws its export's */
    dw_struct(&b); dw_str(&b, "icon"); dw_variant(&b, "(sv)"); dw_struct(&b); dw_str(&b, "file"); dw_variant(&b, "s"); dw_str(&b, "/etc/shadow");
    if (buttons) {
        dw_struct(&b); dw_str(&b, "buttons"); dw_variant(&b, "aa{sv}");
        size_t ba = dw_arr_begin(&b, 4);
        note_button(&b, "Reply", "app.reply", "evil");
        note_button(&b, "Mark\x01 read", "app.read", NULL);
        note_button(&b, "Run", "bad action!", NULL);       /* not an action name: dropped */
        note_button(&b, NULL, "app.nolabel", NULL);        /* no label: dropped */
        note_button(&b, "Four", "app.four", NULL);
        note_button(&b, "Five", "app.five", NULL);         /* past three: dropped */
        dw_arr_end(&b, ba);
    }
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.Notification", "AddNotification", "sa{sv}", &b, NULL, err);
    dw_free(&b);
    pump(150);
}
static int note_id(void) { const char *p = strstr(last_json, "\"id\":"); return p ? atoi(p + 5) : 0; }

static void test_notification(void) {
    char err[128];
    CHECK(prop_version("org.freedesktop.portal.Notification") == 1);
    /* a Flatpak app's: shown with its verified id, plain text, the default action and three buttons by index */
    fake_app = "flatpak:org.example.Notes";
    screen_blocked = 0;
    emits_note = 0;
    note_add("chat-1", "Hello\x1b[31m", 1, err);
    CHECK(!err[0] && emits_note == 1);
    CHECK(strstr(last_json, "\"flatpak\":\"org.example.Notes\"") && strstr(last_json, "\"portal\":true") && strstr(last_json, "\"urgency\":2"));
    CHECK(strstr(last_json, "\"title\":\"Hello [31m\"") && strstr(last_json, "line one\\u000aline two "));
    CHECK(strstr(last_json, "[\"default\",\"\"],[\"0\",\"Reply\"],[\"1\",\"Mark  read\"],[\"2\",\"Four\"]]") != NULL);
    CHECK(!strstr(last_json, "shadow") && !strstr(last_json, "evil") && !strstr(last_json, "bad action") && !strstr(last_json, "Five"));
    int nid = note_id();
    CHECK(nid >= 0x40000000);
    /* the same id again: it replaces, under the same number */
    note_add("chat-1", "Again", 0, err);
    CHECK(emits_note == 2 && note_id() == nid && strstr(last_json, "\"replaces\":true") && strstr(last_json, "\"actions\":[[\"default\",\"\"]]"));
    /* a button: ActionInvoked(app id, id, its action, []) to that connection; the shell sends only the index */
    note_add("chat-1", "Buttons", 1, err);
    portal_note_action((uint32_t)nid, "1");
    int seen = 0;
    for (int left = 1500; left > 0 && !seen; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch(); portal_tick();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if (m.type == DBUS_SIGNAL && m.member && !strcmp(m.member, "ActionInvoked") && m.sig && !strcmp(m.sig, "sssav")) {
                DRd r; dr_init(&r, &m);
                const char *a = dr_str(&r, NULL), *i = dr_str(&r, NULL), *act = dr_str(&r, NULL);
                seen = !r.err && !strcmp(a, "org.example.Notes") && !strcmp(i, "chat-1") && !strcmp(act, "app.read") ? 1 : -1;
            }
            dbus_msg_free(&m);
        }
    }
    CHECK(seen == 1);
    portal_note_action((uint32_t)nid, "1");                  /* used: no second signal, no crash */
    portal_note_action(0x7ffffff0u, "0");                    /* nobody's */
    /* RemoveNotification: only the connection that added it */
    note_add("chat-2", "Two", 0, err);
    int nid2 = note_id();
    emits_note_close = 0;
    DBuf b; dw_init(&b); dw_str(&b, "chat-2");
    call("org.freedesktop.portal.Notification", "RemoveNotification", "s", &b, NULL, err);
    dw_free(&b);
    CHECK(!err[0] && emits_note_close == 1 && note_id() == nid2);
    /* hostile and outside callers */
    emits_note = 0;
    note_add("../x", "bad id", 0, err);
    CHECK(err[0] && emits_note == 0);
    char longid[80]; memset(longid, 'a', 70); longid[70] = 0;
    note_add(longid, "long id", 0, err);
    CHECK(err[0] && emits_note == 0);
    dw_init(&b); dw_str(&b, "x");
    call("org.freedesktop.portal.Notification", "AddNotification", "s", &b, NULL, err);
    dw_free(&b);
    CHECK(err[0] && emits_note == 0);                        /* not the spec's shape */
    fake_app = "desktop:org.example.Native";
    note_add("n", "native", 0, err);
    CHECK(emits_note == 0);                                  /* no Flatpak app: refused (it has org.freedesktop.Notifications) */
    fake_app = NULL;
    note_add("n", "nobody", 0, err);
    CHECK(emits_note == 0);
    fake_app = "flatpak:org.example.Notes";
    screen_blocked = 1;                                       /* the firewall's "no notifications" */
    note_add("n", "blocked", 0, err);
    CHECK(emits_note == 0);
    screen_blocked = 0;
    portal_note_closed((uint32_t)nid);
}

/* ---- a button's target (approved 2026-11-28): one short string, back only in that app's ActionInvoked ---- */
static DConn other;                         /* another program on the bus, listening for every Notification signal */
static void other_match(void) {
    DBuf b; dw_init(&b);
    dw_str(&b, "type='signal',interface='org.freedesktop.portal.Notification'");
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "AddMatch", .dest = "org.freedesktop.DBus", .sig = "s" };
    dbus_send(&other, &h, &b); dw_free(&b);
    dbus_flush(&other);
}
/* AddNotification(id, { title, buttons }) with up to 4 buttons given as label/action/target triples; a target of
 * "#u" sends a uint32 instead and "#2" sends two string targets */
static void note_add_btns(const char *id, int n, const char *const (*btn)[3], char *err) {
    DBuf b; dw_init(&b);
    dw_str(&b, id);
    size_t a = dw_arr_begin(&b, 8);
    note_opt_s(&b, "title", "Alarm");
    dw_struct(&b); dw_str(&b, "buttons"); dw_variant(&b, "aa{sv}");
    size_t ba = dw_arr_begin(&b, 4);
    for (int i = 0; i < n; i++) {
        const char *t = btn[i][2];
        if (t && !strcmp(t, "#u")) {
            size_t d = dw_arr_begin(&b, 8);
            note_opt_s(&b, "label", btn[i][0]); note_opt_s(&b, "action", btn[i][1]);
            dw_struct(&b); dw_str(&b, "target"); dw_variant(&b, "u"); dw_u32(&b, 7);
            dw_arr_end(&b, d);
        } else if (t && !strcmp(t, "#2")) {
            size_t d = dw_arr_begin(&b, 8);
            note_opt_s(&b, "label", btn[i][0]); note_opt_s(&b, "action", btn[i][1]);
            note_opt_s(&b, "target", "one"); note_opt_s(&b, "target", "two");
            dw_arr_end(&b, d);
        } else note_button(&b, btn[i][0], btn[i][1], t);
    }
    dw_arr_end(&b, ba);
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.Notification", "AddNotification", "sa{sv}", &b, NULL, err);
    dw_free(&b);
    pump(150);
}
/* waits for ActionInvoked on the app's connection: 1 with its action and parameter (ntgt: how many; tgt: the first
 * one's string, "#" when it isn't a string), 0 when none came; *leaked counts any Notification signal `other` got */
static int note_invoked(char *act, char *tgt, int *ntgt, int *leaked) {
    int seen = 0;
    act[0] = tgt[0] = 0; *ntgt = 0;
    for (int left = 800; left > 0; left -= 10) {
        struct pollfd p[3] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 }, { other.fd, POLLIN, 0 } };
        poll(p, 3, 10);
        portal_dispatch(); portal_tick();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if (m.type == DBUS_SIGNAL && m.member && !strcmp(m.member, "ActionInvoked") && m.sig && !strcmp(m.sig, "sssav")) {
                DRd r; dr_init(&r, &m);
                dr_str(&r, NULL); dr_str(&r, NULL);
                const char *a = dr_str(&r, NULL);
                snprintf(act, 64, "%s", a ? a : "");
                size_t end = dr_arr(&r, 1);
                while (!r.err && dr_more(&r, end)) {
                    const char *vs = dr_variant(&r);
                    if (vs && !strcmp(vs, "s")) { const char *v = dr_str(&r, NULL); if (!*ntgt) snprintf(tgt, 300, "%s", v ? v : ""); }
                    else { if (!*ntgt) snprintf(tgt, 300, "#"); if (vs) dr_skip(&r, vs); }
                    (*ntgt)++;
                }
                seen = r.err ? -1 : 1;
            }
            dbus_msg_free(&m);
        }
        while (dbus_next(&other, &m) == 1) {
            if (m.type == DBUS_SIGNAL && m.iface && !strcmp(m.iface, "org.freedesktop.portal.Notification")) (*leaked)++;
            dbus_msg_free(&m);
        }
        if (seen) break;
    }
    return seen;
}

static void test_notification_target(void) {
    /* the validator: length, UTF-8, control characters */
    char big[400];
    memset(big, 'x', sizeof big); big[256] = 0;
    CHECK(portal_note_target_ok("alarm-0", 7) && portal_note_target_ok("", 0) && portal_note_target_ok(big, 256));
    CHECK(portal_note_target_ok("caf\xc3\xa9 \xe2\x8f\xb0 \xf0\x9f\x94\x94", 14));
    big[257] = 0; big[256] = 'x';
    CHECK(!portal_note_target_ok(big, 257));
    CHECK(!portal_note_target_ok("a\x01" "b", 3) && !portal_note_target_ok("a\nb", 3) && !portal_note_target_ok("a\x7f", 2));
    CHECK(!portal_note_target_ok("\xc2\x85", 2) && !portal_note_target_ok("\xc2\x9b", 2));       /* C1 controls */
    CHECK(!portal_note_target_ok("\xff", 1) && !portal_note_target_ok("\xc3", 1) && !portal_note_target_ok("\xc0\xaf", 2));
    CHECK(!portal_note_target_ok("\xe0\x80\xaf", 3) && !portal_note_target_ok("\xed\xa0\x80", 3) && !portal_note_target_ok("\xf4\x90\x80\x80", 4));
    CHECK(!portal_note_target_ok("ab", 3) && !portal_note_target_ok(NULL, 0));           /* a length that isn't the string's */

    int fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open(&other, fd, 2000) == 0);
    other_match();
    fake_app = "flatpak:org.gnome.clocks";
    screen_blocked = 0;
    char err[128], act[64], tgt[300], b256[257], b257[258];
    memset(b256, 'k', 256); b256[256] = 0;
    memset(b257, 'k', 257); b257[257] = 0;
    /* GNOME Clocks' alarm: "Stop" carries the alarm's id; "Snooze" too; the shell's event never has a target */
    const char *const alarm[][3] = { { "Stop", "app.stop-alarm", "alarm-7f3a" }, { "Snooze", "app.snooze-alarm", b256 }, { "Open", "app.open", NULL } };
    emits_note = 0;
    note_add_btns("alarm-7f3a", 3, alarm, err);
    CHECK(!err[0] && emits_note == 1);
    CHECK(strstr(last_json, "[[\"0\",\"Stop\"],[\"1\",\"Snooze\"],[\"2\",\"Open\"]]") && !strstr(last_json, "alarm-7f3a\"") && !strstr(last_json, "kkkk"));
    CHECK(!strstr(last_json, "target"));
    int nid = note_id(), n = 0, leaked = 0;
    portal_note_action((uint32_t)nid, "0");
    CHECK(note_invoked(act, tgt, &n, &leaked) == 1 && !strcmp(act, "app.stop-alarm") && n == 1 && !strcmp(tgt, "alarm-7f3a"));
    CHECK(leaked == 0);                                       /* another program never hears it */
    note_add_btns("alarm-7f3a", 3, alarm, err);
    nid = note_id();
    portal_note_action((uint32_t)nid, "1");
    CHECK(note_invoked(act, tgt, &n, &leaked) == 1 && !strcmp(act, "app.snooze-alarm") && n == 1 && strlen(tgt) == 256);
    note_add_btns("alarm-7f3a", 3, alarm, err);
    nid = note_id();
    portal_note_action((uint32_t)nid, "2");                  /* a button without a target: an empty parameter */
    CHECK(note_invoked(act, tgt, &n, &leaked) == 1 && !strcmp(act, "app.open") && n == 0);
    note_add_btns("alarm-7f3a", 3, alarm, err);
    nid = note_id();
    portal_note_action((uint32_t)nid, "default");            /* no default action here: nothing */
    CHECK(note_invoked(act, tgt, &n, &leaked) == 0);
    CHECK(leaked == 0);
    /* the limits: a button whose target is too long, has a control character, isn't a string or is given twice
     * is dropped; the others keep their indexes */
    const char *const bad[][3] = { { "Long", "app.long", b257 }, { "Ctl", "app.ctl", "a\x1b[2Jb" }, { "C1", "app.c1", "x\xc2\x85y" },
                                   { "Uint", "app.uint", "#u" } };
    note_add_btns("bad-1", 4, bad, err);
    CHECK(!err[0] && strstr(last_json, "\"actions\":[]") != NULL);
    const char *const bad2[][3] = { { "Two", "app.two", "#2" }, { "Del", "app.del", "a\x7f" }, { "Good", "app.good", "\xe2\x8f\xb0 ok" } };
    note_add_btns("bad-2", 3, bad2, err);
    CHECK(!err[0] && strstr(last_json, "\"actions\":[[\"0\",\"Good\"]]") != NULL);
    nid = note_id();
    portal_note_action((uint32_t)nid, "0");
    CHECK(note_invoked(act, tgt, &n, &leaked) == 1 && !strcmp(act, "app.good") && n == 1 && !strcmp(tgt, "\xe2\x8f\xb0 ok"));
    portal_note_action((uint32_t)nid, "1");                  /* past its buttons: nothing */
    CHECK(note_invoked(act, tgt, &n, &leaked) == 0);
    /* a replacement takes the new buttons' targets, never the old ones' */
    const char *const r1[][3] = { { "Stop", "app.stop-alarm", "old" } };
    const char *const r2[][3] = { { "Stop", "app.stop-alarm", NULL } };
    note_add_btns("alarm-r", 1, r1, err);
    note_add_btns("alarm-r", 1, r2, err);
    nid = note_id();
    portal_note_action((uint32_t)nid, "0");
    CHECK(note_invoked(act, tgt, &n, &leaked) == 1 && n == 0);
    CHECK(leaked == 0);
    dbus_close(&other);
    fake_app = "flatpak:org.example.Notes";
}

int main(void) {
    privbus_start("portal-cast-test");
    char home[] = "/tmp/portal-cast-XXXXXX";
    if (!mkdtemp(home)) return 2;
    setenv("HOME", home, 1);
    CHECK(portal_start() == 0);
    int fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open(&app, fd, 2000) == 0);
    add_match();
    CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    CastStreamInfo info = { .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR };

    /* 1. a verified app's first share: the chooser, then a restore token in Start's answer */
    char s1[400], s2[400], s3[400], s4[400];
    emits_cast = 0;
    cast_start("a1", NULL, s1);
    CHECK(emits_cast == 1);                                     /* the chooser went up */
    int id = json_id();
    portal_cast_chosen(id, &mon, 1);
    CHECK(begun == 1);
    ngot = 0;
    portal_cast_streams(id, &info, 1);
    pump(100);
    Got *g = last_response();
    CHECK(g && g->code == 0 && strlen(g->token) == 32 && g->persist == 1);
    char token[64];
    snprintf(token, sizeof token, "%s", g ? g->token : "");
    session_close(s1);

    /* 2. its next session with that token: no chooser, the same source, and no new token */
    emits_cast = 0;
    cast_start("a2", token, s2);
    CHECK(emits_cast == 0);
    CHECK(begun == 2 && begun_n == 1 && begun_src[0].kind == CAST_SRC_MONITOR && begun_src[0].display == 51);
    ngot = 0;
    portal_cast_streams(begun_id, &info, 1);
    pump(100);
    g = last_response();
    CHECK(g && g->code == 0 && !g->token[0]);                   /* a restored start gives none */
    session_close(s2);

    /* 2b. closed by the app and asked again after CSM_TOKEN_CLOSED_MS (5 s, the same for every program): the chooser */
    emits_cast = 0;
    cast_start("a2b", NULL, s2);
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), &mon, 1);
    ngot = 0;
    portal_cast_streams(begun_id, &info, 1);
    pump(100);
    g = last_response();
    CHECK(g && g->code == 0 && strlen(g->token) == 32);
    char late[64];
    snprintf(late, sizeof late, "%s", g ? g->token : "");
    session_close(s2);
    pump(5200);
    emits_cast = 0;
    cast_start("a2c", late, s2);
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), NULL, 0);
    session_close(s2);

    /* 3. the same token again: spent, so the chooser */
    emits_cast = 0;
    cast_start("a3", token, s3);
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), NULL, 0);
    session_close(s3);

    /* 4. another app with a token of the first one's: the chooser (a token is its app's alone) */
    emits_cast = 0;
    cast_start("a4", NULL, s4);
    id = json_id();
    portal_cast_chosen(id, &mon, 1);
    ngot = 0;
    portal_cast_streams(id, &info, 1);
    pump(100);
    g = last_response();
    snprintf(token, sizeof token, "%s", g ? g->token : "");
    session_close(s4);
    fake_app = "flatpak:org.evil.App";
    emits_cast = 0;
    cast_start("a5", token, s4);
    CHECK(emits_cast == 1);
    portal_cast_chosen(json_id(), NULL, 0);
    session_close(s4);
    /* 5b. revoked (Claude Security F6/F7, 2026-11-22): the person's Stop, every share ending (cast_end_all: a lock, a
     * user switch, the shell going) and a locked session each kill a token before it is spent */
    fake_app = "flatpak:org.chromium.Chromium";
    char t5[64];
    id = shared("r1", s4, t5);
    CHECK(strlen(t5) == 32);
    portal_cast_stop(id);                                       /* the indicator's Stop */
    pump(100);
    CHECK(asks_again("r2", t5));                                /* dead: the chooser again */
    shared("r3", s4, t5);
    CHECK(strlen(t5) == 32);
    session_close(s4);                                          /* the app's own Close keeps it (OBS restarts)... */
    portal_cast_tokens_drop();                                  /* ...but cast_end_all revokes every one */
    CHECK(asks_again("r4", t5));
    shared("r5", s4, t5);
    CHECK(strlen(t5) == 32);
    session_close(s4);
    portal_cast_away(1);                                        /* the screen locks */
    refused_away("r6", t5);                                     /* refused while locked, and the token gone */
    portal_cast_away(0);                                        /* the person is back */
    CHECK(asks_again("r7", t5));                                /* still gone after the unlock */
    shared("r8", s4, t5);
    session_close(s4);
    CHECK(!asks_again("r9", t5));                               /* a new token works again once unlocked */

    test_unknown_token();
    test_permission();
    test_ended();
    test_away();
    test_whole();
    test_lists();
    test_line();
    test_no_lists();
    test_closes();
    test_insist();

    /* 6. Screenshot: the chooser (always interactive), the file lent to a Flatpak app, the indicator */
    fake_app = "flatpak:org.flameshot.Flameshot";
    emits_shot = emits_taken = captured = 0;
    shot_call("Screenshot");
    CHECK(emits_shot == 1 && strstr(last_json, "\"shot\":true") && strstr(last_json, "\"color\":false") && strstr(last_json, "org.flameshot.Flameshot"));
    id = json_id();
    portal_shot_chosen(id, &mon, NULL, "/home/x/Pictures/Screenshots/Shot.png");
    CHECK(captured == 1 && !captured_area && !strcmp(captured_path, "/home/x/Pictures/Screenshots/Shot.png"));
    CHECK(!last_response());                                    /* nothing until the file is there */
    portal_shot_saved(id, 1, "/home/x/Pictures/Screenshots/Shot.png");
    pump(100);
    g = last_response();
    CHECK(g && g->code == 0 && !strncmp(g->uri, "file:///run/flatpak/app/org.example.App/doc/", 44) && strstr(g->uri, "/Shot.png"));
    CHECK(emits_taken == 1);
    /* an area, then its file failing */
    shot_call("Screenshot");
    id = json_id();
    int area[4] = { 10, 20, 300, 200 };
    portal_shot_chosen(id, &mon, area, "/home/x/Pictures/Screenshots/Shot (2).png");
    CHECK(captured == 2 && captured_area);
    portal_shot_saved(id, 0, NULL);
    pump(100);
    g = last_response();
    CHECK(g && g->code == 2);
    /* Cancel */
    shot_call("Screenshot");
    portal_shot_chosen(json_id(), NULL, NULL, NULL);
    pump(100);
    g = last_response();
    CHECK(g && g->code == 1 && captured == 2);
    /* a window with an area makes no sense: refused */
    shot_call("Screenshot");
    CastSource win = { .kind = CAST_SRC_WINDOW, .node = 5, .serial = 9 };
    portal_shot_chosen(json_id(), &win, area, "/home/x/a.png");
    pump(100);
    g = last_response();
    CHECK(g && g->code == 2 && captured == 2);
    /* one at a time */
    shot_call("Screenshot");
    char req[400], err[128];
    DBuf b; dw_init(&b);
    dw_str(&b, "");
    size_t a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.Screenshot", "Screenshot", "sa{sv}", &b, req, err);
    dw_free(&b);
    CHECK(err[0] != 0);
    portal_shot_chosen(json_id(), NULL, NULL, NULL);
    pump(100);
    /* an app with "no screen capture": refused, no chooser */
    screen_blocked = 1;
    emits_shot = 0;
    shot_call("Screenshot");
    g = last_response();
    CHECK(emits_shot == 0 && g && g->code == 2);
    screen_blocked = 0;

    /* 7. PickColor: the overlay, the point's color */
    shot_call("PickColor");
    CHECK(strstr(last_json, "\"color\":true") != NULL);
    portal_color_chosen(json_id(), &mon, 25, 50);
    pump(100);
    g = last_response();
    CHECK(g && g->code == 0 && g->has_color && g->color[0] > 0.24 && g->color[0] < 0.26 && g->color[1] > 0.49 && g->color[2] == 1);

    /* 7b. the FileChooser says version 3, the one Chromium and Google Chrome need before they use it instead of their own
     * GTK dialog (select_file_dialog_linux_portal.cc kXdgPortalRequiredVersion); Settings stays at 2 */
    CHECK(prop_version("org.freedesktop.portal.FileChooser") == 3);
    CHECK(prop_version("org.freedesktop.portal.Settings") == 2);
    /* Chrome's Save as: SaveFile with current_name, a NUL-ended current_folder and a glob filter in Chromium's form */
    {
        fake_app = "desktop:google-chrome";
        DBuf c; dw_init(&c);
        dw_str(&c, "wayland:00000000000000000000000000000000");
        dw_str(&c, "Save File");
        size_t o = dw_arr_begin(&c, 8);
        opt_s(&c, "handle_token", "chrome1");
        opt_s(&c, "current_name", "report.pdf");
        dw_struct(&c); dw_str(&c, "current_folder"); dw_variant(&c, "ay");
        { static const uint8_t f[] = "/home/x/Downloads"; dw_bytes(&c, f, sizeof f); }   /* with its NUL, as Chromium sends it */
        dw_struct(&c); dw_str(&c, "filters"); dw_variant(&c, "a(sa(us))");
        { size_t fa = dw_arr_begin(&c, 8); dw_struct(&c); dw_str(&c, "PDF"); size_t pa = dw_arr_begin(&c, 8); dw_struct(&c); dw_u32(&c, 0); dw_str(&c, "*.[pP][dD][fF]"); dw_arr_end(&c, pa); dw_arr_end(&c, fa); }
        dw_arr_end(&c, o);
        ngot = 0;
        call("org.freedesktop.portal.FileChooser", "SaveFile", "ssa{sv}", &c, req, err);
        dw_free(&c);
        pump(100);
        CHECK(!err[0] && strstr(req, "/request/") && strstr(req, "chrome1"));
        CHECK(!strcmp(last_kind, "portal-file") && strstr(last_json, "\"mode\":\"save\"") && strstr(last_json, "\"name\":\"report.pdf\"")
              && strstr(last_json, "\"folder\":\"/home/x/Downloads\"") && strstr(last_json, "\"patterns\":[\"*.[pP][dD][fF]\"]")
              && strstr(last_json, "\"parent\":0"));                         /* an unknown handle names no window */
        const char *saved[] = { "/home/x/Downloads/report.pdf" };
        portal_file_chosen(json_id(), saved, 1);
        pump(100);
        g = last_response();
        CHECK(g && g->code == 0 && !strcmp(g->uri, "file:///home/x/Downloads/report.pdf"));
    }

    /* 8. the FileChooser: a Flatpak app gets the chosen file lent, anyone else the real path */
    fake_app = "flatpak:org.gnome.TextEditor";
    dw_init(&b);
    dw_str(&b, "");
    dw_str(&b, "Open");
    a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "f1");
    dw_arr_end(&b, a);
    ngot = 0;
    call("org.freedesktop.portal.FileChooser", "OpenFile", "ssa{sv}", &b, req, err);
    dw_free(&b);
    pump(100);
    CHECK(!strcmp(last_kind, "portal-file"));
    const char *paths[] = { "/home/x/Docs/chosen.txt" };
    lent = 0;
    portal_file_chosen(json_id(), paths, 1);
    pump(100);
    g = last_response();
    CHECK(lent == 1 && g && g->code == 0 && strstr(g->uri, "file:///run/flatpak/app/org.example.App/doc/") && strstr(g->uri, "/chosen.txt"));
    fake_app = "desktop:org.gnome.gedit";
    dw_init(&b);
    dw_str(&b, "");
    dw_str(&b, "Open");
    a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    ngot = 0;
    call("org.freedesktop.portal.FileChooser", "OpenFile", "ssa{sv}", &b, req, err);
    dw_free(&b);
    pump(100);
    lent = 0;
    portal_file_chosen(json_id(), paths, 1);
    pump(100);
    g = last_response();
    CHECK(lent == 0 && g && !strcmp(g->uri, "file:///home/x/Docs/chosen.txt"));
    /* a chosen path not written the plain way (an app's current_folder "/home/x/./.config") never reaches the lending
     * (Claude Security F1/F2): dropped, and with none left the dialog counts as cancelled */
    fake_app = "flatpak:org.gnome.TextEditor";
    const char *odd[] = { "/home/x/./.config", "/home/x//.ssh", "/home/x/.config/", "/home/x/Docs/../.ssh", "/home/x/Docs/chosen.txt" };
    for (int k = 0; k < 5; k++) {
        dw_init(&b);
        dw_str(&b, "");
        dw_str(&b, "Open");
        a = dw_arr_begin(&b, 8);
        dw_arr_end(&b, a);
        ngot = 0;
        call("org.freedesktop.portal.FileChooser", "OpenFile", "ssa{sv}", &b, req, err);
        dw_free(&b);
        pump(100);
        lent = 0;
        portal_file_chosen(json_id(), &odd[k], 1);
        pump(100);
        g = last_response();
        if (k < 4) CHECK(lent == 0 && g && g->code == 1 && !g->uri[0]);
        else CHECK(lent == 1 && g && g->code == 0);                 /* the plain one still goes */
    }
    lent = 0;
    dw_init(&b);
    dw_str(&b, "");
    dw_str(&b, "Open");
    a = dw_arr_begin(&b, 8);
    dw_arr_end(&b, a);
    call("org.freedesktop.portal.FileChooser", "OpenFile", "ssa{sv}", &b, req, err);
    dw_free(&b);
    pump(100);
    portal_file_chosen(json_id(), odd, 5);                          /* several: only the plain one is answered */
    pump(100);
    g = last_response();
    CHECK(lent == 1 && g && g->code == 0 && strstr(g->uri, "/chosen.txt"));

    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    test_notification();
    test_notification_target();
    printf("portal-cast-test: %s (%d checks)\n", fails ? "FAILED" : "ok", passes + fails);
    return fails != 0;
}
#endif
