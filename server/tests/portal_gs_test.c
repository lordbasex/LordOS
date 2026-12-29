/* portal_gs_test.c — the GlobalShortcuts portal (src/ui/portal.c) over a private session bus: a second
 * connection plays the app, stubs stand in for the shell (hw_emit, where the sheet would open) and the
 * compositor. On a private bus it starts itself (privbus.h), with a temporary home folder. */
#include "../src/ui/portal.h"
#include "../src/ui/gtktheme.h"
#include "../src/bgsave.h"
#include "../src/ui/gshort.h"
#include "../src/ui/webask.h"
#include "../src/ui/webalive.h"
#include "../src/wl/keygrab.h"
#include "../src/vault/dbus.h"
#include "privbus.h"
#include <dirent.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static char last_kind[64], last_json[8192];
void hw_emit(const char *kind, const char *json) {
    snprintf(last_kind, sizeof last_kind, "%s", kind);
    snprintf(last_json, sizeof last_json, "%s", json);
}
int wl_focus_pid(void) { return 0; }
double wl_press_ms(unsigned pid) { (void)pid; return 0; }
int wl_foreign_surface(const char *h) { (void)h; return 0; }
static const char *fake_app = "desktop:com.example.Talk";
int appid_of_pid(unsigned pid, char *out, size_t n) { (void)pid; if (!fake_app) return 1; snprintf(out, n, "%s", fake_app); return 0; }
/* the ScreenCast side of the same portal (no helper here: only its sessions, which share the session paths) */
int appid_running(int (*match)(const char *app, void *u), void *u) { (void)match; (void)u; return 0; }
/* only to name an unknown caller in the indicator (sec/appid.h): nothing here */
int appid_of_lineage(unsigned pid, char *out, size_t n) { (void)pid; if (n) out[0] = 0; return -1; }
int appid_exe_name(unsigned pid, char *out, size_t n) { (void)pid; if (n) out[0] = 0; return -1; }
int restrict_blocks(const char *fwid, uint32_t flag) { (void)fwid; (void)flag; return 0; }
int cast_available(void) { return 0; }
int cast_begin(int id, const CastSource *src, int n, int cursor_embedded) { (void)id; (void)src; (void)n; (void)cursor_embedded; return -1; }
void cast_end(int id) { (void)id; }
int cast_remote(int id, uint32_t req) { (void)id; (void)req; return -1; }
void cast_shown(int id) { (void)id; }
int cast_thumb(const CastSource *src, int max) { (void)src; (void)max; return 0; }
/* a Linux program's own yes or no (sec/castperm.h), not under test here */
int castperm_tell(int pid, int pidfd, const char *scope, char *out, size_t n) { (void)pid; (void)pidfd; (void)scope; if (n) out[0] = 0; return 0; }
int castperm_get(const char *who) { (void)who; return 0; }
int castperm_any_no(void) { return 0; }
int castperm_ready(void) { return 1; }
int castperm_whole(const char *who) { (void)who; return 0; }
int castperm_sweep(void) { return 0; }
int portal_cast_alone(uint32_t *display) { (void)display; return 0; }
int castperm_set(const char *who, int state) { (void)who; (void)state; return 0; }
int castperm_denied(const char *who, int sure, int pid, char *out, size_t n) { (void)who; (void)sure; (void)pid; if (n) out[0] = 0; return 0; }
/* lending to Flatpak apps (fplend.c, its own tests): nobody here is one */
int fplend_lend(unsigned pid, const char *path, int kind, char *out, size_t n) { (void)pid; (void)path; (void)kind; (void)out; (void)n; return 1; }
/* the Screenshot portal's pictures (portalshot.c; tests/portal_cast_test.c covers the portal's side) */
int portal_shot_capture(int tag, const CastSource *src, const int *area, const char *path) { (void)tag; (void)src; (void)area; (void)path; return -1; }
int portal_shot_pixel(const CastSource *src, int x, int y, double rgb[3]) { (void)src; (void)x; (void)y; (void)rgb; return -1; }
/* web apps' questions share the connection (src/ui/webask.c, its own tests): none here */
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
typedef struct { char member[64], sig[64], path[400], s1[400], s2[128]; uint32_t code; uint64_t t; int type; char err[128]; int nlist; char list[8][128]; } Got;
static Got got[64];
static int ngot;

static void decode_list(DRd *r, Got *g) {
    size_t end = dr_arr(r, 8);
    while (!r->err && dr_more(r, end)) {
        dr_struct(r);
        const char *id = dr_str(r, NULL);
        char desc[64] = "", trig[64] = "";
        size_t de = dr_arr(r, 8);
        while (!r->err && dr_more(r, de)) {
            dr_struct(r);
            const char *k = dr_str(r, NULL), *sig = dr_variant(r);
            if (!strcmp(sig, "s")) { const char *v = dr_str(r, NULL); if (!strcmp(k, "description")) snprintf(desc, sizeof desc, "%s", v); else snprintf(trig, sizeof trig, "%s", v); }
            else dr_skip(r, sig);
        }
        if (g->nlist < 8) snprintf(g->list[g->nlist++], 128, "%s=%s(%s)", id, trig, desc);
    }
}

static void pump(int ms) {
    for (int left = ms; left > 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if (ngot < 64 && (m.type == DBUS_SIGNAL || m.type == DBUS_ERROR) && !(m.sender && !strcmp(m.sender, "org.freedesktop.DBus"))) {
                Got *g = &got[ngot++];
                memset(g, 0, sizeof *g);
                g->type = m.type;
                snprintf(g->member, sizeof g->member, "%s", m.member ? m.member : "");
                snprintf(g->sig, sizeof g->sig, "%s", m.sig ? m.sig : "");
                snprintf(g->path, sizeof g->path, "%s", m.path ? m.path : "");
                if (m.error) snprintf(g->err, sizeof g->err, "%s", m.error);
                DRd r;
                dr_init(&r, &m);
                if (m.sig && !strcmp(m.sig, "ua{sv}")) {
                    g->code = dr_u32(&r);
                    size_t end = dr_arr(&r, 8);
                    while (!r.err && dr_more(&r, end)) {
                        dr_struct(&r);
                        const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
                        if (!strcmp(k, "session_handle") && !strcmp(sig, "s")) snprintf(g->s1, sizeof g->s1, "%s", dr_str(&r, NULL));
                        else if (!strcmp(k, "shortcuts")) decode_list(&r, g);
                        else dr_skip(&r, sig);
                    }
                } else if (m.sig && !strcmp(m.sig, "osta{sv}")) {
                    snprintf(g->s1, sizeof g->s1, "%s", dr_str(&r, NULL));
                    snprintf(g->s2, sizeof g->s2, "%s", dr_str(&r, NULL));
                    g->t = dr_u64(&r);
                } else if (m.sig && !strcmp(m.sig, "oa(sa{sv})")) {
                    snprintf(g->s1, sizeof g->s1, "%s", dr_str(&r, NULL));
                    decode_list(&r, g);
                }
            }
            dbus_msg_free(&m);
        }
        dbus_flush(&app);
    }
}

static Got *find(const char *member) {
    for (int i = ngot; i-- > 0;) if (!strcmp(got[i].member, member)) return &got[i];
    return NULL;
}

static uint32_t call(const char *path, const char *iface, const char *member, const char *sig, DBuf *b, char *reply_path, char *err) {
    DHdr h = { .type = DBUS_CALL, .path = path, .iface = iface, .member = member, .dest = "org.freedesktop.portal.Desktop", .sig = sig };
    uint32_t s = dbus_send(&app, &h, b);
    dbus_flush(&app);
    if (reply_path) reply_path[0] = 0;
    if (err) err[0] = 0;
    for (int left = 2000; left > 0; left -= 10) {
        struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
        poll(p, 2, 10);
        portal_dispatch();
        DMsg m;
        while (dbus_next(&app, &m) == 1) {
            if ((m.type == DBUS_RETURN || m.type == DBUS_ERROR) && m.reply_serial == s) {
                if (m.type == DBUS_ERROR) { if (err) snprintf(err, 128, "%s", m.error ? m.error : "?"); }
                else if (reply_path && m.sig && !strcmp(m.sig, "o")) { DRd r; dr_init(&r, &m); snprintf(reply_path, 400, "%s", dr_str(&r, NULL)); }
                dbus_msg_free(&m);
                pump(100);
                return s;
            }
            dbus_msg_free(&m);
        }
    }
    return 0;
}

static void opt_s(DBuf *b, const char *k, const char *v) { dw_struct(b); dw_str(b, k); dw_variant(b, "s"); dw_str(b, v); }

static void add_match(void) {
    DBuf b; dw_init(&b);
    dw_str(&b, "type='signal',interface='org.freedesktop.portal.GlobalShortcuts'");
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "AddMatch", .dest = "org.freedesktop.DBus", .sig = "s" };
    dbus_send(&app, &h, &b); dw_free(&b);
    dw_init(&b);
    dw_str(&b, "type='signal',interface='org.freedesktop.portal.Request'");
    dbus_send(&app, &h, &b); dw_free(&b);
    dbus_flush(&app);
}

static void create(char *session, const char *stoken) {
    DBuf b; dw_init(&b);
    size_t a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "c1");
    opt_s(&b, "session_handle_token", stoken);
    dw_arr_end(&b, a);
    char req[400], err[128];
    call("/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", "CreateSession", "a{sv}", &b, req, err);
    dw_free(&b);
    pump(200);
    Got *g = find("Response");
    snprintf(session, 400, "%s", g ? g->s1 : "");
}

/* CreateSession on iface with that session token: the session's path from the Response, "" and err when refused */
static void create_on(const char *iface, char *session, const char *stoken, char *err) {
    DBuf b; dw_init(&b);
    size_t a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "c9");
    opt_s(&b, "session_handle_token", stoken);
    dw_arr_end(&b, a);
    char req[400];
    ngot = 0;
    call("/org/freedesktop/portal/desktop", iface, "CreateSession", "a{sv}", &b, req, err);
    dw_free(&b);
    pump(150);
    Got *g = err[0] ? NULL : find("Response");
    snprintf(session, 400, "%s", g ? g->s1 : "");
}

static void bind(const char *session, char *err, int n, const char *const *ids, const char *const *trig) {
    DBuf b; dw_init(&b);
    dw_str(&b, session);
    size_t a = dw_arr_begin(&b, 8);
    for (int i = 0; i < n; i++) {
        dw_struct(&b);
        dw_str(&b, ids[i]);
        size_t o = dw_arr_begin(&b, 8);
        opt_s(&b, "description", ids[i]);
        if (trig[i]) opt_s(&b, "preferred_trigger", trig[i]);
        dw_arr_end(&b, o);
    }
    dw_arr_end(&b, a);
    dw_str(&b, "");
    a = dw_arr_begin(&b, 8);
    opt_s(&b, "handle_token", "b1");
    dw_arr_end(&b, a);
    char req[400];
    call("/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", "BindShortcuts", "oa(sa{sv})sa{sv}", &b, req, err);
    dw_free(&b);
}

/* A value read from a variant as text: s as is, d with %g, u with %u ("?sig" for another type). */
static void variant_text(DRd *r, const char *sig, char *out, size_t n) {
    if (!strcmp(sig, "s")) snprintf(out, n, "%s", dr_str(r, NULL));
    else if (!strcmp(sig, "d")) { uint64_t u = dr_u64(r); double d; memcpy(&d, &u, 8); snprintf(out, n, "%g", d); }
    else if (!strcmp(sig, "u")) snprintf(out, n, "%u", dr_u32(r));
    else { snprintf(out, n, "?%s", sig); dr_skip(r, sig); }
}

/* One key of the Settings portal (ns, key). out gets the value ReadOne gives, as text with its type first ("s:…",
 * "d:1"; "" none); the return value is how many times ReadAll(pattern) gave the key, and with which value (in all). */
static int settings_key(const char *ns_want, const char *key, const char *pattern, char *out, size_t n, char *all, size_t an) {
    out[0] = all[0] = 0;
    int seen = 0;
    for (int which = 0; which < 2; which++) {
        DBuf b;
        dw_init(&b);
        if (which == 0) { dw_str(&b, ns_want); dw_str(&b, key); }
        else { size_t a = dw_arr_begin(&b, 4); dw_str(&b, pattern); dw_arr_end(&b, a); }
        DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/portal/desktop", .iface = "org.freedesktop.portal.Settings",
                   .member = which == 0 ? "ReadOne" : "ReadAll", .dest = "org.freedesktop.portal.Desktop", .sig = which == 0 ? "ss" : "as" };
        uint32_t s = dbus_send(&app, &h, &b);
        dw_free(&b);
        dbus_flush(&app);
        int done = 0;
        for (int left = 2000; left > 0 && !done; left -= 10) {
            struct pollfd p[2] = { { portal_fd(), POLLIN | (portal_wants_write() ? POLLOUT : 0), 0 }, { app.fd, POLLIN, 0 } };
            poll(p, 2, 10);
            portal_dispatch();
            DMsg m;
            while (dbus_next(&app, &m) == 1) {
                if (m.type == DBUS_RETURN && m.reply_serial == s) {
                    DRd r;
                    dr_init(&r, &m);
                    if (which == 0 && m.sig && !strcmp(m.sig, "v")) {
                        const char *sig = dr_variant(&r);
                        if (!r.err) {
                            char v[128];
                            variant_text(&r, sig, v, sizeof v);
                            if (!r.err) snprintf(out, n, "%.8s:%.100s", sig, v);
                        }
                    } else if (which == 1 && m.sig && !strcmp(m.sig, "a{sa{sv}}")) {
                        size_t end = dr_arr(&r, 8);
                        while (!r.err && dr_more(&r, end)) {
                            dr_struct(&r);
                            const char *ns = dr_str(&r, NULL);
                            size_t ie = dr_arr(&r, 8);
                            while (!r.err && dr_more(&r, ie)) {
                                dr_struct(&r);
                                const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
                                if (r.err) break;
                                char v[128];
                                variant_text(&r, sig, v, sizeof v);
                                if (!strcmp(ns, ns_want) && !strcmp(k, key)) { seen++; snprintf(all, an, "%.8s:%.100s", sig, v); }
                            }
                        }
                        if (r.err) seen = -1;
                    }
                    done = 1;
                }
                if (m.type == DBUS_ERROR && m.reply_serial == s) done = 1;
                dbus_msg_free(&m);
            }
        }
        if (!done) return -1;
    }
    return seen;
}

/* what the portal may name, as the system has it: a theme with gtk-3.0/gtk.css in /usr/share/themes, and for the flat
 * ones the lordos package's index.theme line too (gtktheme.h) */
static int sys_theme(const char *name) {
    char p[256];
    struct stat st;
    snprintf(p, sizeof p, "/usr/share/themes/%s/gtk-3.0/gtk.css", name);
    return !stat(p, &st);
}
static int sys_flat(const char *name) {
    if (!sys_theme(name)) return 0;
    char p[256], text[GTK_THEME_INDEX_MAX + 1] = "";
    snprintf(p, sizeof p, "/usr/share/themes/%s/index.theme", name);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    text[fread(text, 1, GTK_THEME_INDEX_MAX, f)] = 0;
    fclose(f);
    return gtk_theme_ours(text, name);
}

int main(void) {
    privbus_start("portal-gs-test");
    char home[] = "/tmp/portal-gs-XXXXXX";
    if (!mkdtemp(home)) return 2;
    setenv("HOME", home, 1);
    CHECK(portal_start() == 0);
    int fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open(&app, fd, 2000) == 0);
    add_match();

    /* GTK's input-method module goes through the Settings portal, not the environment (GitHub #150) */
    {
        const char *gi = "org.gnome.desktop.interface";
        char one[128], all[128];
        CHECK(settings_key(gi, "gtk-im-module", "org.gnome.*", one, sizeof one, all, sizeof all) == 1);   /* what GTK 4 asks for */
        CHECK(!strcmp(one, "s:wayland") && !strcmp(all, "s:wayland"));
        CHECK(settings_key(gi, "gtk-im-module", gi, one, sizeof one, all, sizeof all) == 1 && !strcmp(all, "s:wayland"));
        CHECK(settings_key(gi, "gtk-im-module", "org.freedesktop.appearance", one, sizeof one, all, sizeof all) == 0);  /* only in its namespace */

        /* the text keys GTK reads (docs/FLATPAK.md, "Fonts"): without them a Flatpak GTK app drew its built-in
         * "Adwaita Sans 11", which fell back to DejaVu Sans 11. Inter when the package put it where fontconfig sees it. */
        struct stat st;
        int inter = !stat("/usr/share/fonts/truetype/lordos/Inter-Regular.ttf", &st);
        int jbm = !stat("/usr/share/fonts/truetype/lordos/JetBrainsMono-Regular.ttf", &st);
        const char *ui = inter ? "s:Inter 10" : "s:Sans 10", *mono = jbm ? "s:JetBrains Mono 10" : "s:Monospace 10";
        static const struct { const char *ns, *key; int ui, mono; const char *want; } want[] = {
            { "org.gnome.desktop.interface", "font-name", 1, 0, NULL },
            { "org.gnome.desktop.interface", "document-font-name", 1, 0, NULL },
            { "org.gnome.desktop.interface", "monospace-font-name", 0, 1, NULL },
            { "org.gnome.desktop.interface", "font-antialiasing", 0, 0, "s:grayscale" },
            { "org.gnome.desktop.interface", "font-hinting", 0, 0, "s:slight" },
            { "org.gnome.desktop.interface", "font-rgba-order", 0, 0, "s:rgb" },
            { "org.gnome.desktop.interface", "text-scaling-factor", 0, 0, "d:1" },
            { "org.gnome.desktop.interface", "icon-theme", 0, 0, "s:Adwaita" },
            { "org.gnome.settings-daemon.plugins.xsettings", "antialiasing", 0, 0, "s:grayscale" },
            { "org.gnome.settings-daemon.plugins.xsettings", "hinting", 0, 0, "s:slight" },
            { "org.gnome.settings-daemon.plugins.xsettings", "rgba-order", 0, 0, "s:rgb" },
        };
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
            const char *w = want[i].ui ? ui : want[i].mono ? mono : want[i].want;
            int seen = settings_key(want[i].ns, want[i].key, "org.gnome.*", one, sizeof one, all, sizeof all);
            if (seen != 1 || strcmp(one, w) || strcmp(all, w))
                printf("  %s %s: ReadOne %s, ReadAll %s (%d times), want %s\n", want[i].ns, want[i].key, one, all, seen, w);
            CHECK(seen == 1 && !strcmp(one, w) && !strcmp(all, w));
        }
        CHECK(settings_key("org.gnome.desktop.interface", "font-name", "org.freedesktop.*", one, sizeof one, all, sizeof all) == 0);

        /* and in the GSettings keyfile, for GTK 3 outside Flatpak */
        double rgb[3] = { 0.5, 0.2, 0.9 };
        char kf[600];
        snprintf(kf, sizeof kf, "%s/.config/glib-2.0/settings/keyfile", home);
        /* an app's own key, saved before: kept. The keyfile is written on bgsave's worker (QA ws174: 120–480 ms on
         * the interface's thread under disk IO), so the test waits for it */
        portal_set(0, rgb, "purple", "close,minimize,maximize:", NULL);
        bgsave_flush(NULL);
        FILE *f = fopen(kf, "a");
        if (f) { fputs("[org/gnome/gedit/preferences/editor]\nwrap-mode='word'\n", f); fclose(f); }
        portal_set(1, rgb, "purple", "close,minimize,maximize:", "flat");
        bgsave_flush(NULL);
        f = fopen(kf, "r");
        char text[4096] = "";
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        char line[128];
        snprintf(line, sizeof line, "\nfont-name='%s'\n", ui + 2);
        CHECK(strstr(text, line) != NULL);
        snprintf(line, sizeof line, "\nmonospace-font-name='%s'\n", mono + 2);
        CHECK(strstr(text, line) != NULL);
        CHECK(strstr(text, "\nfont-antialiasing='grayscale'\n") && strstr(text, "\nfont-hinting='slight'\n"));
        CHECK(strstr(text, "\ntext-scaling-factor=1.0\n") && strstr(text, "\nicon-theme='Adwaita'\n"));
        const char *g1 = strstr(text, "[org/gnome/desktop/interface]");
        CHECK(g1 && !strstr(g1 + 1, "[org/gnome/desktop/interface]"));      /* one group, the keys added to it */
        CHECK(strstr(text, "[org/gnome/gedit/preferences/editor]\nwrap-mode='word'\n") != NULL);
        CHECK(strstr(text, "\ncolor-scheme='prefer-dark'\n") && strstr(text, "\naccent-color='purple'\n"));

        /* gtk-theme from the style's button look (gtktheme.h): a flat style gets Flat(-dark) only when it is the copy
         * the lordos package installs (/usr/share/themes, with its X-LordOS-Theme line); one in the home folder, even
         * with the line, is never picked. An unknown look is round; the names never come from the string JS sent. */
        char th[300];
        const char *made[] = { ".local", ".local/share", ".local/share/themes", ".local/share/themes/Flat-dark",
                               ".local/share/themes/Flat-dark/gtk-3.0" };
        for (size_t i = 0; i < sizeof made / sizeof made[0]; i++) {
            snprintf(th, sizeof th, "%s/%s", home, made[i]);
            mkdir(th, 0700);
        }
        char idx[300];
        snprintf(idx, sizeof idx, "%s/.local/share/themes/Flat-dark/index.theme", home);
        f = fopen(idx, "w");
        if (f) { fputs("[Desktop Entry]\nName=Flat-dark\nX-LordOS-Theme=Flat-dark\n", f); fclose(f); }
        snprintf(th, sizeof th, "%s/.local/share/themes/Flat-dark/gtk-3.0/gtk.css", home);
        f = fopen(th, "w");
        if (f) fclose(f);
        const char *dflat = sys_flat("Flat-dark") ? "Flat-dark" : sys_theme("LordOS-dark") ? "LordOS-dark" : "Adwaita-dark";
        const char *lflat = sys_flat("Flat") ? "Flat" : sys_theme("LordOS") ? "LordOS" : "Adwaita";
        const char *dround = sys_theme("LordOS-dark") ? "LordOS-dark" : "Adwaita-dark";
        const char *gt, *bl, *fo, *ic;
        portal_set(1, rgb, "purple", ":minimize,maximize,close", "flat");
        portal_gtk_values(&gt, &bl, &fo, &ic);
        CHECK(!strcmp(gt, dflat) && !strcmp(bl, ":minimize,maximize,close"));
        bgsave_flush(NULL);
        f = fopen(kf, "r");
        text[0] = 0;
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        snprintf(line, sizeof line, "\ngtk-theme='%s'\n", dflat);
        CHECK(strstr(text, line) != NULL);
        portal_set(1, rgb, "purple", ":minimize,maximize,close", "../../x");
        portal_gtk_values(&gt, &bl, &fo, &ic);
        CHECK(!strcmp(gt, dround));
        portal_set(1, rgb, "purple", ":minimize,maximize,close", NULL);
        portal_gtk_values(&gt, &bl, &fo, &ic);
        CHECK(!strcmp(gt, dround));
        portal_set(0, rgb, "purple", "close,minimize,maximize:", "flat");
        portal_gtk_values(&gt, &bl, &fo, &ic);
        CHECK(!strcmp(gt, lflat));
        bgsave_flush(NULL);

        /* GTK 4's user style sheet (gtktheme.h GTK4_CSS_MARK): LordOS's while its first line is the mark, following the
         * look (the last call was flat); a style of the person's own is never touched */
        char css[600];
        snprintf(css, sizeof css, "%s/.config/gtk-4.0/gtk.css", home);
        f = fopen(css, "r");
        text[0] = 0;
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        CHECK(!strncmp(text, GTK4_CSS_MARK, strlen(GTK4_CSS_MARK)));
        struct stat cst;
        if (!stat(GTK4_CSS_FLAT, &cst)) CHECK(strstr(text, "@import url(\"file://" GTK4_CSS_FLAT "\");") != NULL);
        else CHECK(!strstr(text, "@import"));
        portal_set(0, rgb, "purple", "close,minimize,maximize:", NULL);          /* round */
        bgsave_flush(NULL);
        f = fopen(css, "r");
        text[0] = 0;
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        CHECK(!strncmp(text, GTK4_CSS_MARK, strlen(GTK4_CSS_MARK)) && !strstr(text, GTK4_CSS_FLAT));
        f = fopen(css, "w");
        if (f) { fputs("/* mine */\nwindow { background: red; }\n", f); fclose(f); }
        portal_set(0, rgb, "purple", "close,minimize,maximize:", "flat");
        bgsave_flush(NULL);
        f = fopen(css, "r");
        text[0] = 0;
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        CHECK(!strcmp(text, "/* mine */\nwindow { background: red; }\n"));
        /* a person's file LordOS can't read is not "no file": a link (their dotfiles), one they made unreadable, one
         * bigger than bgsave reads: each stays as it was (the rename would have replaced it) */
        char target[640], lk[700];
        struct stat lst;
        snprintf(target, sizeof target, "%s/.config/gtk-4.0/dotfiles.css", home);
        f = fopen(target, "w");
        if (f) { fputs("/* dotfiles */\n", f); fclose(f); }
        unlink(css);
        CHECK(!symlink(target, css));
        portal_set(0, rgb, "purple", "close,minimize,maximize:", NULL);          /* round */
        bgsave_flush(NULL);
        CHECK(!lstat(css, &lst) && S_ISLNK(lst.st_mode));
        ssize_t ln = readlink(css, lk, sizeof lk - 1);
        CHECK(ln > 0 && (lk[ln] = 0, !strcmp(lk, target)));
        f = fopen(target, "r");
        text[0] = 0;
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        CHECK(!strcmp(text, "/* dotfiles */\n"));
        unlink(css);
        unlink(target);
        if (geteuid() != 0) {                       /* root reads a 000 file */
            f = fopen(css, "w");
            if (f) { fputs("/* mine, private */\n", f); fclose(f); }
            chmod(css, 0);
            portal_set(0, rgb, "purple", "close,minimize,maximize:", "flat");
            bgsave_flush(NULL);
            CHECK(!stat(css, &lst) && lst.st_size == (off_t)strlen("/* mine, private */\n") && (lst.st_mode & 0777) == 0);
            chmod(css, 0600);
            unlink(css);
        } else {
            portal_set(0, rgb, "purple", "close,minimize,maximize:", "flat");
            bgsave_flush(NULL);
        }
        f = fopen(css, "w");                        /* 2 MB, starting with the mark: more than bgsave reads */
        if (f) { fputs(GTK4_CSS_MARK "\n", f); for (int i = 0; i < 2 << 10; i++) fprintf(f, "/* %01020d */\n", i); fclose(f); }
        off_t big = !stat(css, &lst) ? lst.st_size : 0;
        CHECK(big > (1 << 20));
        portal_set(0, rgb, "purple", "close,minimize,maximize:", NULL);          /* round */
        bgsave_flush(NULL);
        CHECK(!stat(css, &lst) && lst.st_size == big);
        unlink(css);
        /* and a missing one is created again, with no temporary file left beside it */
        portal_set(0, rgb, "purple", "close,minimize,maximize:", "flat");
        bgsave_flush(NULL);
        f = fopen(css, "r");
        text[0] = 0;
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        CHECK(!strncmp(text, GTK4_CSS_MARK, strlen(GTK4_CSS_MARK)));
        {
            char dir[620];
            snprintf(dir, sizeof dir, "%s/.config/gtk-4.0", home);
            DIR *dd = opendir(dir);
            int others = 0;
            for (struct dirent *de; dd && (de = readdir(dd));) if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..") && strcmp(de->d_name, "gtk.css")) others++;
            if (dd) closedir(dd);
            CHECK(others == 0);
        }
        unlink(css);
        snprintf(css, sizeof css, "%s/.config/gtk-4.0", home);
        rmdir(css);
        unlink(th);
        unlink(idx);
        for (size_t i = sizeof made / sizeof made[0]; i-- > 0;) {
            snprintf(th, sizeof th, "%s/%s", home, made[i]);
            rmdir(th);
        }
    }

    char session[400], err[128];
    create(session, "s1");
    CHECK(!strncmp(session, "/org/freedesktop/portal/desktop/session/", 40) && strstr(session, "/s1"));

    const char *ids[] = { "ptt", "mute" }, *trig[] = { "CTRL+SHIFT+t", "LOGO+m" };
    ngot = 0;
    bind(session, err, 2, ids, trig);
    CHECK(!err[0]);
    CHECK(!strcmp(last_kind, "portal-shortcuts") && strstr(last_json, "\"proposed\":\"Ctrl+Shift+T\"") && strstr(last_json, "\"kept\":1"));
    CHECK(!find("Response"));                                   /* nothing bound before the person answers */
    CHECK(portal_shortcut_key(KEY_T, 1, 't', KG_CTRL | KG_SHIFT) == 0);
    char again[128];
    bind(session, again, 2, ids, trig);
    CHECK(again[0]);                                            /* asking: one sheet at a time */

    /* the person answers: ptt with its key, mute with another (the kept one would be refused anyway) */
    int id = 0;
    sscanf(strstr(last_json, "\"id\":") + 5, "%d", &id);
    const char *ans_ids[] = { "ptt", "mute" }, *ans[] = { "Ctrl+Shift+T", "Meta+M" };
    portal_shortcuts_chosen(id, ans_ids, ans, 2);
    pump(200);
    Got *g = find("Response");
    CHECK(g && g->code == 0 && g->nlist == 1 && strstr(g->list[0], "ptt=Ctrl+Shift+T(ptt)"));

    /* push-to-talk: press, repeats, release */
    ngot = 0;
    CHECK(portal_shortcut_key(KEY_T, 1, 't', KG_CTRL | KG_SHIFT) == 1);
    CHECK(portal_shortcut_key(KEY_T, 2, 't', KG_CTRL | KG_SHIFT) == 1);
    pump(150);
    CHECK((g = find("Activated")) && !strcmp(g->s1, session) && !strcmp(g->s2, "ptt") && g->t > 0);
    CHECK(portal_shortcut_key(KEY_T, 0, 't', KG_CTRL) == 1);   /* released after Shift: still its release */
    pump(150);
    CHECK((g = find("Deactivated")) && !strcmp(g->s2, "ptt"));
    CHECK(ngot == 2);
    CHECK(portal_shortcut_key(KEY_T, 1, 't', KG_CTRL) == 0);   /* other modifiers: not it */
    CHECK(portal_shortcut_key(KEY_T, 0, 't', KG_CTRL) == 0);
    portal_shortcuts_pause(1);
    CHECK(portal_shortcut_key(KEY_T, 1, 't', KG_CTRL | KG_SHIFT) == 0);
    portal_shortcuts_pause(0);
    CHECK(portal_shortcut_key(KEY_T, 0, 't', KG_CTRL | KG_SHIFT) == 0);

    /* ListShortcuts */
    ngot = 0;
    {
        DBuf b; dw_init(&b);
        dw_str(&b, session);
        size_t a = dw_arr_begin(&b, 8); opt_s(&b, "handle_token", "l1"); dw_arr_end(&b, a);
        char req[400];
        call("/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", "ListShortcuts", "oa{sv}", &b, req, err);
        dw_free(&b);
        pump(150);
        CHECK(!err[0] && (g = find("Response")) && g->nlist == 1 && strstr(req, "/l1"));
    }
    /* a bound session can't bind again */
    bind(session, err, 2, ids, trig);
    CHECK(err[0]);

    /* the file was written, and lord.fs can't write it */
    char path[700];
    snprintf(path, sizeof path, "%s/.config/lordos/global-shortcuts.json", home);
    CHECK(access(path, R_OK) == 0);
    FILE *f = fopen(path, "r");
    char text[2048] = "";
    if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
    CHECK(strstr(text, "\"desktop:com.example.Talk\"") && strstr(text, "\"trigger\":\"Ctrl+Shift+T\"") && strstr(text, "\"mute\""));

    /* Settings changes it: ShortcutsChanged */
    ngot = 0;
    CHECK(portal_shortcut_set("desktop:com.example.Talk", "ptt", "Alt+F9") == 0);
    CHECK(portal_shortcut_set("desktop:com.example.Talk", "ptt", "Meta+F9") == -1);
    CHECK(portal_shortcut_set("desktop:com.example.Talk", "ptt", "F") == -1);
    CHECK(portal_shortcut_set("desktop:com.example.Talk", "nope", "Alt+F8") == -1);
    pump(150);
    CHECK((g = find("ShortcutsChanged")) && g->nlist == 1 && strstr(g->list[0], "ptt=Alt+F9"));
    CHECK(portal_shortcut_key(KEY_F9, 1, 0, KG_ALT) == 1);
    CHECK(portal_shortcut_key(KEY_F9, 0, 0, KG_ALT) == 1);
    CHECK(portal_shortcut_key(KEY_T, 1, 't', KG_CTRL | KG_SHIFT) == 0);

    /* check for another app: it's taken */
    char out[64], owner[256]; int kept = -1;
    CHECK(portal_shortcut_check("ALT+F9", 0, "desktop:other", "x", out, sizeof out, &kept, owner, sizeof owner) == 0 && !strcmp(owner, "desktop:com.example.Talk") && kept == 0);
    CHECK(portal_shortcut_check("LOGO+space", 0, "desktop:other", "x", out, sizeof out, &kept, owner, sizeof owner) == 0 && kept == GS_LOGO && !strcmp(out, "Meta+Space"));
    CHECK(portal_shortcut_check("nope+x", 0, "", "", out, sizeof out, &kept, owner, sizeof owner) == -1);

    /* Session.Close: nothing more */
    {
        DBuf b; dw_init(&b);
        call(session, "org.freedesktop.portal.Session", "Close", NULL, &b, NULL, err);
        dw_free(&b);
        CHECK(!err[0]);
    }
    CHECK(portal_shortcut_key(KEY_F9, 1, 0, KG_ALT) == 0);

    /* a new session of the same app: decided before, no sheet */
    create(session, "s2");
    last_kind[0] = 0;
    ngot = 0;
    bind(session, err, 2, ids, trig);
    pump(150);
    CHECK(!err[0] && strcmp(last_kind, "portal-shortcuts") && (g = find("Response")) && g->nlist == 1 && strstr(g->list[0], "ptt=Alt+F9"));
    /* held while the app leaves the bus: the release goes nowhere */
    CHECK(portal_shortcut_key(KEY_F9, 1, 0, KG_ALT) == 1);
    /* a new proposal id → the sheet again; Request.Close cancels it */
    char s3[400];
    create(s3, "s3");
    const char *ids3[] = { "ptt", "new" }, *trig3[] = { "CTRL+SHIFT+t", "CTRL+ALT+n" };
    last_kind[0] = 0;
    bind(s3, err, 2, ids3, trig3);
    CHECK(!strcmp(last_kind, "portal-shortcuts") && strstr(last_json, "\"current\":\"Alt+F9\""));
    {
        DBuf b; dw_init(&b);
        char rp[400];
        snprintf(rp, sizeof rp, "%s", s3);
        char *p = strstr(rp, "/session/");
        memcpy(p, "/request/", 9);
        char *tok = strrchr(rp, '/');
        strcpy(tok + 1, "b1");
        call(rp, "org.freedesktop.portal.Request", "Close", NULL, &b, NULL, err);
        dw_free(&b);
        CHECK(!err[0] && !strcmp(last_kind, "portal-shortcuts-gone"));
    }
    /* Forget in Settings */
    ngot = 0;
    CHECK(portal_shortcuts_forget("desktop:com.example.Talk") == 2);
    pump(150);
    CHECK((g = find("ShortcutsChanged")) && g->nlist == 0);
    CHECK(portal_shortcut_key(KEY_F9, 0, 0, KG_ALT) == 1);      /* the held release is still taken */
    CHECK(portal_shortcut_key(KEY_F9, 1, 0, KG_ALT) == 0);

    /* an app in no scope: asked, nothing kept */
    fake_app = NULL;
    char s4[400];
    create(s4, "s4");
    last_kind[0] = 0;
    bind(s4, err, 2, ids3, trig3);
    CHECK(!strcmp(last_kind, "portal-shortcuts") && strstr(last_json, "\"app\":\"\""));
    sscanf(strstr(last_json, "\"id\":") + 5, "%d", &id);
    const char *a4[] = { "Ctrl+Alt+N", "Ctrl+Alt+N" };
    portal_shortcuts_chosen(id, ids3, a4, 2);
    pump(150);
    char *list = portal_shortcuts_list();
    CHECK(list && !strstr(list, "Ctrl+Alt+N"));
    free(list);
    CHECK(portal_shortcut_key(KEY_N, 1, 'n', KG_CTRL | KG_ALT) == 1);
    CHECK(portal_shortcut_key(KEY_N, 0, 'n', KG_CTRL | KG_ALT) == 1);

    /* a ScreenCast session has the same path form: one object is never both, and Session.Close reaches the right one */
    {
        char sc[400], gs[400], e2[128];
        create_on("org.freedesktop.portal.ScreenCast", sc, "s5", err);
        CHECK(!err[0] && strstr(sc, "/session/") && strstr(sc, "/s5"));
        create_on("org.freedesktop.portal.GlobalShortcuts", gs, "s5", err);
        CHECK(err[0] && !gs[0]);
        DBuf b; dw_init(&b);
        call(sc, "org.freedesktop.portal.Session", "Close", NULL, &b, NULL, err);
        CHECK(!err[0]);
        call(sc, "org.freedesktop.portal.Session", "Close", NULL, &b, NULL, err);
        CHECK(err[0]);                                          /* gone */
        create_on("org.freedesktop.portal.GlobalShortcuts", gs, "s6", err);
        CHECK(!err[0] && strstr(gs, "/s6"));
        create_on("org.freedesktop.portal.ScreenCast", sc, "s6", e2);
        CHECK(e2[0] && !sc[0]);
        call(gs, "org.freedesktop.portal.Session", "Close", NULL, &b, NULL, err);
        CHECK(!err[0]);
        dw_free(&b);
    }

    /* the app leaves the bus: nothing more for it */
    dbus_close(&app);
    for (int i = 0; i < 30; i++) { portal_dispatch(); usleep(10000); }
    CHECK(portal_shortcut_key(KEY_N, 1, 'n', KG_CTRL | KG_ALT) == 0);

    unlink(path);
    snprintf(path, sizeof path, "%s/.config/lordos", home);
    rmdir(path);
    snprintf(path, sizeof path, "%s/.config", home);
    rmdir(path);
    rmdir(home);
    if (fails) { printf("portal-gs-test: %d failures\n", fails); return 1; }
    printf("portal-gs-test: ok\n");
    return 0;
}
