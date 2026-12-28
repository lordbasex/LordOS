/* xwm.c — LordOS's X window manager for Xwayland (see xwm.h).
 *
 * It speaks the X11 protocol itself (x11wire.c), on the connection Xwayland opened for it with
 * `-wm`, fully asynchronously: it never waits for a reply, so lord-server can't stall on
 * Xwayland while Xwayland waits on the compositor. Replies are matched by sequence number to a
 * FIFO of callbacks.
 *
 * What it does:
 *   - redirects the root's children (Composite, manual: rootless Xwayland only gives redirected
 *     windows a wl_surface), takes SubstructureRedirect on the root and maps the windows that ask
 *     (MapRequest); reads their
 *     title, class (WM_CLASS → the app's .desktop), protocols, hints, Motif decorations, window type
 *     and transient parent; WL_SURFACE_ID tells which wl_surface shows each one;
 *   - keeps every X window where LordOS shows it (the X position is the content's position on
 *     screen, so Xwayland routes the pointer right), and stacks the focused one on top of its layer
 *     (always on top, normal, kept below: _NET_WM_STATE_ABOVE / _BELOW, restack_layers);
 *   - focus (SetInputFocus / WM_TAKE_FOCUS), close (WM_DELETE_WINDOW or KillClient), fullscreen,
 *     maximize and minimize requests (_NET_WM_STATE, WM_CHANGE_STATE), moves and resizes asked by
 *     apps that draw their own frame (_NET_WM_MOVERESIZE);
 *   - an X app may not move the keyboard focus to another X app's window (FocusIn from another
 *     client is reverted);
 *   - the clipboard: CLIPBOARD and PRIMARY both ways (XFixes tells when an X app copies; the copy is
 *     read once and becomes LordOS's; LordOS's is offered to X only while an X window has the
 *     keyboard, so a background X app can't read what was copied elsewhere, and a secret copied in
 *     Passwords never is);
 *   - drag and drop both ways (XDND): a Files or Wayland drag over an X window, and an X app's drag over a
 *     Wayland window or Files (see "drag and drop" below);
 *   - the root window's cursor is LordOS's arrow (Render cursor);
 *   - HiDPI (xwscale.h): X's coordinates are X pixels (logical × wlx_scale()), converted here at
 *     every place and size that crosses to wl.c, and Xft.dpi in the root's RESOURCE_MANAGER tells the
 *     apps how much larger to draw;
 *   - 10 s after the last X window closes, if X-Resource shows no other client, Xwayland stops.
 * X11 apps on one display can always see each other; what this guards is the border with Wayland
 * apps and LordOS (docs/PRIVACY.md, "X11 apps").
 * See docs/WAYLAND.md, "X11 apps (Xwayland)". */
#include "xwm.h"
#include "x11wire.h"
#include "urilist.h"
#include "dndgate.h"
#include "xwscale.h"
#include "xsettings.h"
#include "wl.h"
#include "../cursor.h"
#include "../term/term.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>

void xwl_wm_lost(void);                 /* xwayland.c: the window manager connection is gone */
void xwl_idle(void);                    /* xwayland.c: no X11 app left: Xwayland may stop */
#define IDLE_MS 10000                   /* grace period after the last X11 app closes */

/* predefined atoms */
enum { XA_PRIMARY = 1, XA_ATOM = 4, XA_CARDINAL = 6, XA_RESOURCE_MANAGER = 23, XA_STRING = 31, XA_WINDOW = 33, XA_WM_HINTS = 35, XA_WM_NAME = 39,
       XA_WM_NORMAL_HINTS = 40, XA_WM_CLASS = 67, XA_WM_TRANSIENT_FOR = 68 };

#define ATOM_LIST(X) \
    X(WM_PROTOCOLS, "WM_PROTOCOLS") X(WM_DELETE_WINDOW, "WM_DELETE_WINDOW") X(WM_TAKE_FOCUS, "WM_TAKE_FOCUS") \
    X(WM_STATE, "WM_STATE") X(WM_CHANGE_STATE, "WM_CHANGE_STATE") X(WM_S0, "WM_S0") X(UTF8_STRING, "UTF8_STRING") \
    X(NET_WM_NAME, "_NET_WM_NAME") X(NET_SUPPORTED, "_NET_SUPPORTED") X(NET_SUPPORTING_WM_CHECK, "_NET_SUPPORTING_WM_CHECK") \
    X(NET_ACTIVE_WINDOW, "_NET_ACTIVE_WINDOW") X(NET_WM_STATE, "_NET_WM_STATE") \
    X(NET_WM_STATE_FULLSCREEN, "_NET_WM_STATE_FULLSCREEN") X(NET_WM_STATE_MAXIMIZED_VERT, "_NET_WM_STATE_MAXIMIZED_VERT") \
    X(NET_WM_STATE_MAXIMIZED_HORZ, "_NET_WM_STATE_MAXIMIZED_HORZ") X(NET_WM_STATE_HIDDEN, "_NET_WM_STATE_HIDDEN") \
    X(NET_WM_STATE_FOCUSED, "_NET_WM_STATE_FOCUSED") X(NET_WM_WINDOW_TYPE, "_NET_WM_WINDOW_TYPE") \
    X(NET_WM_WINDOW_TYPE_NORMAL, "_NET_WM_WINDOW_TYPE_NORMAL") X(NET_WM_WINDOW_TYPE_DIALOG, "_NET_WM_WINDOW_TYPE_DIALOG") \
    X(NET_WM_WINDOW_TYPE_SPLASH, "_NET_WM_WINDOW_TYPE_SPLASH") X(NET_WM_WINDOW_TYPE_MENU, "_NET_WM_WINDOW_TYPE_MENU") \
    X(NET_WM_WINDOW_TYPE_DROPDOWN_MENU, "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU") \
    X(NET_WM_WINDOW_TYPE_POPUP_MENU, "_NET_WM_WINDOW_TYPE_POPUP_MENU") X(NET_WM_WINDOW_TYPE_TOOLTIP, "_NET_WM_WINDOW_TYPE_TOOLTIP") \
    X(NET_WM_WINDOW_TYPE_NOTIFICATION, "_NET_WM_WINDOW_TYPE_NOTIFICATION") X(NET_WM_WINDOW_TYPE_COMBO, "_NET_WM_WINDOW_TYPE_COMBO") \
    X(NET_WM_WINDOW_TYPE_DND, "_NET_WM_WINDOW_TYPE_DND") X(NET_WM_MOVERESIZE, "_NET_WM_MOVERESIZE") X(NET_WM_PID, "_NET_WM_PID") \
    X(NET_CLIENT_LIST, "_NET_CLIENT_LIST") X(NET_FRAME_EXTENTS, "_NET_FRAME_EXTENTS") X(MOTIF_WM_HINTS, "_MOTIF_WM_HINTS") \
    X(WL_SURFACE_ID, "WL_SURFACE_ID") X(CLIPBOARD, "CLIPBOARD") X(TARGETS, "TARGETS") X(TIMESTAMP, "TIMESTAMP") X(INCR, "INCR") \
    X(TEXT, "TEXT") X(MIME_UTF8, "text/plain;charset=utf-8") X(MIME_TEXT, "text/plain") X(MIME_PNG, "image/png") X(MIME_HTML, "text/html") \
    X(MIME_URIS, "text/uri-list") X(GNOME_FILES, "x-special/gnome-copied-files") X(KDE_PW_HINT, "x-kde-passwordManagerHint") \
    X(LORD_SEL_CLIPBOARD, "_LORD_SEL_CLIPBOARD") X(LORD_SEL_PRIMARY, "_LORD_SEL_PRIMARY") X(LORD_SEL_XDND, "_LORD_SEL_XDND") \
    X(XdndAware, "XdndAware") X(XdndSelection, "XdndSelection") X(XdndTypeList, "XdndTypeList") X(XdndEnter, "XdndEnter") \
    X(XdndPosition, "XdndPosition") X(XdndStatus, "XdndStatus") X(XdndLeave, "XdndLeave") X(XdndDrop, "XdndDrop") \
    X(XdndFinished, "XdndFinished") X(XdndActionCopy, "XdndActionCopy") X(XdndActionMove, "XdndActionMove") \
    X(XdndActionAsk, "XdndActionAsk") \
    X(WL_SURFACE_SERIAL, "WL_SURFACE_SERIAL") X(NET_WM_STATE_ABOVE, "_NET_WM_STATE_ABOVE") X(NET_WM_STATE_BELOW, "_NET_WM_STATE_BELOW") \
    X(NET_WM_STATE_DEMANDS_ATTENTION, "_NET_WM_STATE_DEMANDS_ATTENTION") X(NET_WM_STATE_MODAL, "_NET_WM_STATE_MODAL") \
    X(NET_WM_STATE_SKIP_TASKBAR, "_NET_WM_STATE_SKIP_TASKBAR") X(NET_WM_STATE_SKIP_PAGER, "_NET_WM_STATE_SKIP_PAGER") \
    X(NET_WM_WINDOW_TYPE_UTILITY, "_NET_WM_WINDOW_TYPE_UTILITY") X(NET_WM_WINDOW_TYPE_TOOLBAR, "_NET_WM_WINDOW_TYPE_TOOLBAR") \
    X(NET_CLIENT_LIST_STACKING, "_NET_CLIENT_LIST_STACKING") X(NET_WM_ICON, "_NET_WM_ICON") \
    X(NET_REQUEST_FRAME_EXTENTS, "_NET_REQUEST_FRAME_EXTENTS") X(NET_WORKAREA, "_NET_WORKAREA") X(NET_CLOSE_WINDOW, "_NET_CLOSE_WINDOW") \
    X(XSETTINGS_S0, "_XSETTINGS_S0") X(XSETTINGS_SETTINGS, "_XSETTINGS_SETTINGS") X(MANAGER, "MANAGER")

#define AE(id, name) A_##id,
enum { ATOM_LIST(AE) A_COUNT };
#define AN(id, name) name,
static const char *const atom_names[A_COUNT] = { ATOM_LIST(AN) };
static uint32_t atom[A_COUNT];
#define AT(id) atom[A_##id]

struct XWin {
    uint32_t id;
    XWin *next;
    int x, y, w, h;                     /* X geometry (root coordinates) */
    int override, managed, viewable;
    uint32_t surface_res;               /* WL_SURFACE_ID */
    uint64_t serial;                    /* WL_SURFACE_SERIAL (xwayland-shell-v1, xwshell.c) */
    int sid;                            /* wl.c surface (0: not attached) */
    char title[256], cls[128], inst[128];
    int net_name;                       /* _NET_WM_NAME seen: WM_NAME no longer counts */
    int decorated, input, take_focus, del_window;
    uint32_t transient, wtype;
    XSizeHints hints;
    int want_fs;                        /* asked for fullscreen before it had a surface */
    int fullscreen, maximized, minimized, focused;
    int above, below;                   /* _NET_WM_STATE_ABOVE / _BELOW: its layer (always on top, kept below) */
    int attention, modal, skip_taskbar, skip_pager;  /* the rest of _NET_WM_STATE it asked for (see on_client_message) */
    int urgent;                         /* WM_HINTS urgency */
    uint32_t pid;                       /* _NET_WM_PID as the app wrote it: diagnostics only, never trusted */
    uint32_t map_seq, stack_seq;        /* order of first mapping; place in the stacking order (bottom first) */
    int stack_low;                      /* stacking: below every raised one (minimized) */
    int px, py, pw, ph, placed;         /* last position/size we configured */
    unsigned state_sig;
    uint32_t xdnd_aware;                /* XdndAware: the XDND version it takes drops with (0: none) */
};

typedef void (*ReplyFn)(const uint8_t *r, size_t n, uint32_t a, uint32_t b);
typedef struct { uint32_t seq; ReplyFn fn; uint32_t a, b; } Pend;
#define NPEND 4096

/* a selection being sent to an X app in chunks (INCR) */
typedef struct Xfer {
    uint32_t win, prop, type;
    uint8_t *buf;
    size_t len, off;
    time_t t0;
    struct Xfer *next;
} Xfer;

enum { SEL_CLIP, SEL_PRIM, NSEL };
typedef struct {
    int owned;                          /* the window manager owns it in X (LordOS's selection) */
    uint32_t changed;                   /* the X server's last-change time of it (XFixes), 0 before the first */
    unsigned owned_gen;
    unsigned x_gen;                     /* LordOS generation that belongs to an X app's copy */
    int stage;                          /* import: 0 idle, 1 TARGETS, 2 data, 3 INCR chunks */
    uint32_t owner, target;
    int image, latin1, sensitive;       /* the X source offered x-kde-passwordManagerHint (a password manager) */
    uint8_t *buf;
    size_t len, cap;
} Sel;

static struct {
    int fd;
    struct wl_event_loop *loop;
    struct wl_event_source *ev;
    XOut out;
    uint8_t *in;
    size_t in_n, in_cap;
    int setup_done, init_left, ready, debug;
    XSetup su;
    uint32_t seq, id_next, wmwin, dndwin, cursor;     /* dndwin: the drop proxy for X apps' drags (XDND) */
    uint32_t xswin;                     /* owns _XSETTINGS_S0 and holds _XSETTINGS_SETTINGS (xsettings_publish) */
    uint8_t xfixes_op, xfixes_ev, render_op, composite_op, xres_op;
    struct wl_event_source *idle;       /* fires IDLE_MS after the last X window is gone */
    Pend pend[NPEND];
    unsigned ph, pn;
    XWin *wins;
    XWin *focus;
    uint32_t map_ctr, stack_ctr;        /* _NET_CLIENT_LIST and _NET_CLIENT_LIST_STACKING order */
    int wa[4], wa_set;                  /* _NET_WORKAREA as last written (X pixels) */
    Sel sel[NSEL];
    Xfer *xfers;
} X = { .fd = -1 };

#define CLIP_MAX (16u << 20)

static void lost(const char *why);
static void idle_arm(void);

/* ---- requests ---- */

static void req(uint8_t op, uint8_t data) { X.seq++; xo_begin(&X.out, op, data); }
static void expect(ReplyFn fn, uint32_t a, uint32_t b) {
    if (X.pn == NPEND) { X.out.oom = 1; return; }
    X.pend[(X.ph + X.pn) % NPEND] = (Pend){ X.seq, fn, a, b };
    X.pn++;
}
static uint32_t new_id(void) {
    uint32_t inc = X.su.id_mask & (~X.su.id_mask + 1);
    X.id_next += inc;
    return X.su.id_base | (X.id_next & X.su.id_mask);
}

static void change_attrs(uint32_t win, uint32_t mask, uint32_t value) {
    req(X_ChangeWindowAttributes, 0);
    xo_u32(&X.out, win); xo_u32(&X.out, mask); xo_u32(&X.out, value);
    xo_end(&X.out);
}

static void change_prop(uint32_t win, uint32_t prop, uint32_t type, int format, const void *data, uint32_t units) {
    req(X_ChangeProperty, 0);                                /* Replace */
    xo_u32(&X.out, win); xo_u32(&X.out, prop); xo_u32(&X.out, type);
    xo_u8(&X.out, (uint8_t)format); xo_pad(&X.out, 3);
    xo_u32(&X.out, units);
    xo_bytes(&X.out, data, (size_t)units * (size_t)(format / 8));
    xo_end(&X.out);
}

static void get_prop(uint32_t win, uint32_t prop, int del, uint32_t longs, ReplyFn fn, uint32_t a, uint32_t b) {
    req(X_GetProperty, (uint8_t)del);
    xo_u32(&X.out, win); xo_u32(&X.out, prop); xo_u32(&X.out, 0); xo_u32(&X.out, 0); xo_u32(&X.out, longs);
    xo_end(&X.out);
    expect(fn, a, b);
}

static void configure(uint32_t win, uint16_t mask, const int32_t *vals, int nvals) {
    req(X_ConfigureWindow, 0);
    xo_u32(&X.out, win); xo_u16(&X.out, mask); xo_u16(&X.out, 0);
    for (int i = 0; i < nvals; i++) xo_u32(&X.out, (uint32_t)vals[i]);
    xo_end(&X.out);
}

static void set_focus(uint32_t win) {
    req(X_SetInputFocus, win ? 1 : 0);                       /* revert to PointerRoot / None */
    xo_u32(&X.out, win); xo_u32(&X.out, 0);
    xo_end(&X.out);
}

static void set_owner_at(uint32_t owner, uint32_t selection, uint32_t time) {
    req(X_SetSelectionOwner, 0);
    xo_u32(&X.out, owner); xo_u32(&X.out, selection); xo_u32(&X.out, time);
    xo_end(&X.out);
}
static void set_owner(uint32_t owner, uint32_t selection) { set_owner_at(owner, selection, 0); }

static void convert(uint32_t selection, uint32_t target, uint32_t prop, uint32_t time) {
    req(X_ConvertSelection, 0);
    xo_u32(&X.out, X.wmwin); xo_u32(&X.out, selection); xo_u32(&X.out, target); xo_u32(&X.out, prop); xo_u32(&X.out, time);
    xo_end(&X.out);
}

/* SendEvent with a 32-byte event to the window's owner (no propagation, empty mask). */
static void send_event(uint32_t dest, const uint8_t ev[32]) {
    req(X_SendEvent, 0);
    xo_u32(&X.out, dest); xo_u32(&X.out, 0);
    xo_bytes(&X.out, ev, 32);
    xo_end(&X.out);
}

static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static void client_message(uint32_t win, uint32_t type, const uint32_t d[5]) {
    uint8_t ev[32] = { X_ClientMessage, 32 };
    put32(ev + 4, win);
    put32(ev + 8, type);
    for (int i = 0; i < 5; i++) put32(ev + 12 + 4 * i, d[i]);
    send_event(win, ev);
}

static void flush(void) {
    if (X.fd < 0) return;
    if (X.out.oom) { lost("out of memory"); return; }
    while (X.out.n) {
        ssize_t w = send(X.fd, X.out.b, X.out.n, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (w > 0) { xo_drop(&X.out, (size_t)w); continue; }
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        lost("write failed");
        return;
    }
    wl_event_source_fd_update(X.ev, WL_EVENT_READABLE | (X.out.n ? WL_EVENT_WRITABLE : 0));
}

/* ---- windows ---- */

static XWin *find(uint32_t id) {
    for (XWin *w = X.wins; w; w = w->next) if (w->id == id) return w;
    return NULL;
}

static XWin *add_win(uint32_t id) {
    XWin *w = find(id);
    if (w) return w;
    w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->id = id;
    w->decorated = -1;
    w->input = 1;
    w->next = X.wins;
    X.wins = w;
    return w;
}

static int same_client(uint32_t a, uint32_t b) { return x11_same_client(a, b, X.su.id_mask); }

static int is_popup_type(uint32_t t) {
    return t && (t == AT(NET_WM_WINDOW_TYPE_MENU) || t == AT(NET_WM_WINDOW_TYPE_DROPDOWN_MENU) ||
                 t == AT(NET_WM_WINDOW_TYPE_POPUP_MENU) || t == AT(NET_WM_WINDOW_TYPE_TOOLTIP) ||
                 t == AT(NET_WM_WINDOW_TYPE_NOTIFICATION) || t == AT(NET_WM_WINDOW_TYPE_COMBO) ||
                 t == AT(NET_WM_WINDOW_TYPE_DND));
}

/* Its layer (sdk/desktopmodel.js layerOf): 1 always on top (_NET_WM_STATE_ABOVE), -1 kept below (_BELOW), 0 normal.
 * A transient window takes the highest of its own and its owners' (a dialog of an always-on-top window stays with it),
 * as the theme stacks it; at most 8 owners up, so a loop of WM_TRANSIENT_FOR ends. */
static int layer_of(const XWin *w) {
    int best = -2;
    for (int i = 0; w && i < 8; i++) {
        int l = w->above ? 1 : w->below ? -1 : 0;
        if (l > best) best = l;
        w = w->transient ? find(w->transient) : NULL;
    }
    return best < -1 ? 0 : best;
}

/* _NET_CLIENT_LIST in the order the windows were first mapped, _NET_CLIENT_LIST_STACKING bottom to top (EWMH): the
 * minimized ones at the bottom, then the layers (kept below, normal, always on top), each in the order they were
 * raised. The focused window is raised within its layer (xwm_focus), a minimized one goes to the bottom
 * (xwm_set_state). */
#define NLIST 256
static int stacked_after(const XWin *o, const XWin *k) {
    if (o->stack_low != k->stack_low) return o->stack_low < k->stack_low;
    int lo = layer_of(o), lk = layer_of(k);
    if (lo != lk) return lo > lk;
    return o->stack_seq > k->stack_seq;
}
static void sort_by(XWin **v, uint32_t n, int stacking) {
    for (uint32_t i = 1; i < n; i++) {
        XWin *k = v[i];
        uint32_t j = i;
        for (; j > 0; j--) {
            XWin *o = v[j - 1];
            int after = stacking ? stacked_after(o, k) : o->map_seq > k->map_seq;
            if (!after) break;
            v[j] = o;
        }
        v[j] = k;
    }
}
static void update_client_list(void) {
    XWin *v[NLIST];
    uint32_t ids[NLIST] = { 0 };                       /* (zeroed: GCC can't see n bounds what is read) */
    uint32_t n = 0;
    for (XWin *w = X.wins; w && n < NLIST; w = w->next) if (w->managed) v[n++] = w;
    sort_by(v, n, 0);
    for (uint32_t i = 0; i < n; i++) ids[i] = v[i]->id;
    change_prop(X.su.root, AT(NET_CLIENT_LIST), XA_WINDOW, 32, ids, n);
    sort_by(v, n, 1);
    for (uint32_t i = 0; i < n; i++) ids[i] = v[i]->id;
    change_prop(X.su.root, AT(NET_CLIENT_LIST_STACKING), XA_WINDOW, 32, ids, n);
}
static void stack_top(XWin *w) { w->stack_low = 0; w->stack_seq = ++X.stack_ctr; }
static void stack_bottom(XWin *w) { w->stack_low = 1; w->stack_seq = ++X.stack_ctr; }

/* X's own stacking follows the layers, so Xwayland's idea of what is on top matches what the theme draws: after a
 * raise, the always-on-top windows go back over the others in their own order; when a window is kept below, it goes
 * under the normal ones, with the minimized ones still lowest (they never catch the pointer). */
static void restack_layers(void) {
    XWin *v[NLIST];
    uint32_t n = 0;
    int below = 0;
    for (XWin *w = X.wins; w && n < NLIST; w = w->next)
        if (w->managed) { v[n++] = w; if (!w->minimized && layer_of(w) < 0) below = 1; }
    sort_by(v, n, 1);                                       /* bottom to top, layers included */
    for (uint32_t i = 0; i < n; i++) {                      /* always on top, raised bottom first: their order stays */
        if (v[i]->minimized || layer_of(v[i]) <= 0) continue;
        int32_t a[1] = { X_Above };
        configure(v[i]->id, XCF_StackMode, a, 1);
    }
    if (!below) return;
    for (uint32_t i = n; i-- > 0;) {                        /* kept below, lowered top first; then the minimized */
        if (v[i]->minimized || layer_of(v[i]) >= 0) continue;
        int32_t b[1] = { X_Below };
        configure(v[i]->id, XCF_StackMode, b, 1);
    }
    for (uint32_t i = n; i-- > 0;) {
        if (!v[i]->minimized) continue;
        int32_t b[1] = { X_Below };
        configure(v[i]->id, XCF_StackMode, b, 1);
    }
}

/* _NET_WORKAREA (one desktop): the first display's work area as the theme computes it, in X pixels; written when it
 * changes (checked every loop, xwm_tick) */
static void update_workarea(void) {
    int x, y, w, h;
    if (!wlx_work_area(&x, &y, &w, &h)) { x = y = 0; w = xws_from_x(X.su.width, wlx_scale()); h = xws_from_x(X.su.height, wlx_scale()); }
    int sc = wlx_scale();
    int v[4] = { xws_to_x(x, sc), xws_to_x(y, sc), xws_to_x(w, sc), xws_to_x(h, sc) };
    if (v[0] < 0) v[0] = 0;
    if (v[1] < 0) v[1] = 0;
    if (X.wa_set && !memcmp(v, X.wa, sizeof v)) return;
    memcpy(X.wa, v, sizeof v);
    X.wa_set = 1;
    uint32_t u[4] = { (uint32_t)v[0], (uint32_t)v[1], (uint32_t)(v[2] > 0 ? v[2] : 1), (uint32_t)(v[3] > 0 ? v[3] : 1) };
    change_prop(X.su.root, AT(NET_WORKAREA), XA_CARDINAL, 32, u, 4);
}

static void set_wm_state(XWin *w, uint32_t state) {
    uint32_t v[2] = { state, 0 };
    change_prop(w->id, AT(WM_STATE), AT(WM_STATE), 32, v, 2);
}

static void write_net_state(XWin *w) {
    uint32_t v[12];
    uint32_t n = 0;
    if (w->fullscreen) v[n++] = AT(NET_WM_STATE_FULLSCREEN);
    if (w->maximized) { v[n++] = AT(NET_WM_STATE_MAXIMIZED_VERT); v[n++] = AT(NET_WM_STATE_MAXIMIZED_HORZ); }
    if (w->minimized) v[n++] = AT(NET_WM_STATE_HIDDEN);
    if (w->focused) v[n++] = AT(NET_WM_STATE_FOCUSED);
    if (w->above) v[n++] = AT(NET_WM_STATE_ABOVE);
    if (w->below) v[n++] = AT(NET_WM_STATE_BELOW);
    if (w->attention) v[n++] = AT(NET_WM_STATE_DEMANDS_ATTENTION);
    if (w->modal) v[n++] = AT(NET_WM_STATE_MODAL);
    if (w->skip_taskbar) v[n++] = AT(NET_WM_STATE_SKIP_TASKBAR);
    if (w->skip_pager) v[n++] = AT(NET_WM_STATE_SKIP_PAGER);
    unsigned sig = (unsigned)(w->fullscreen | w->maximized << 1 | w->minimized << 2 | w->focused << 3 | w->above << 4 |
                              w->attention << 5 | w->modal << 6 | w->skip_taskbar << 7 | w->skip_pager << 8 | w->below << 9) + 1;
    if (sig == w->state_sig) return;
    w->state_sig = sig;
    change_prop(w->id, AT(NET_WM_STATE), XA_ATOM, 32, v, n);
}

/* Origin for the clipboard history: the class of the X app that copied. */
static const char *origin_of(uint32_t owner) {
    XWin *w = find(owner);
    if (!w || !w->cls[0])
        for (XWin *o = X.wins; o; o = o->next) if (o->managed && o->cls[0] && same_client(o->id, owner)) { w = o; break; }
    return w && w->cls[0] ? w->cls : "x11";
}

static void get_icon(XWin *w);
static int sid_of(uint32_t id) { XWin *o = id ? find(id) : NULL; return o && o->managed ? o->sid : 0; }
/* the window it belongs to (WM_TRANSIENT_FOR) and whether it is modal, to wl.c */
static void tell_parent(XWin *w) { if (w->sid) wlx_set_parent(w->sid, sid_of(w->transient), w->modal); }

static void try_attach(XWin *w) {
    if (w->sid || (!w->surface_res && !w->serial)) return;
    XWinInfo info = {
        .title = w->title, .app_id = w->cls, .app_alt = w->inst,
        .csd = w->decorated == 0 || w->wtype == AT(NET_WM_WINDOW_TYPE_SPLASH),
        .popup = w->override || is_popup_type(w->wtype),
        .x = xws_from_x(w->x, wlx_scale()), .y = xws_from_x(w->y, wlx_scale()),
        .width = xws_from_x(w->w, wlx_scale()), .height = xws_from_x(w->h, wlx_scale()),
    };
    int sid = 0;
    if (w->serial) {                                        /* xwayland-shell-v1: the surface that committed it */
        int target = xwshell_surface_for(w->serial);
        sid = target ? wlx_attach_id(target, w, &info) : 0;
    } else sid = wlx_attach(w->surface_res, w, &info);
    if (!sid) return;
    w->sid = sid;
    if (!info.popup) {
        tell_parent(w);
        for (XWin *o = X.wins; o; o = o->next) if (o != w && o->transient == w->id) tell_parent(o);   /* its dialogs */
        get_icon(w);
    }
    if (X.debug) fprintf(stderr, "xwm: 0x%x is surface %d by %s (%s, class %s, _NET_WM_PID %u, %dx%d%s)\n", w->id, sid, w->serial ? "xwayland-shell-v1" : "WL_SURFACE_ID",
                         info.popup ? "popup" : "window", w->cls, w->pid, w->w, w->h, info.csd ? ", own frame" : "");
    if (w->want_fs && !info.popup) { w->want_fs = 0; wlx_request(sid, XREQ_FULLSCREEN, 0); }
}

static void detach(XWin *w) {
    if (w->sid) { int sid = w->sid; w->sid = 0; wlx_detach(sid); }
    w->surface_res = 0;
    w->serial = 0;
}

static void free_win(XWin *w) {
    for (XWin **p = &X.wins; *p; p = &(*p)->next) if (*p == w) { *p = w->next; break; }   /* first: detach calls out */
    detach(w);
    if (X.focus == w) X.focus = NULL;
    for (XWin *o = X.wins; o; o = o->next)                  /* its id may be reused by another client: forgotten */
        if (o->transient == w->id) { o->transient = 0; tell_parent(o); }
    free(w);
}

/* ---- properties ---- */

static int known_type(int a);
static void prop_reply(const uint8_t *r, size_t n, uint32_t id, uint32_t prop) {
    XWin *w = find(id);
    if (!w || !r || n < 32) return;
    int format = r[1];
    uint32_t type = x11_get32(r + 8), units = x11_get32(r + 16);
    size_t bytes = (size_t)units * (size_t)(format / 8);
    if (bytes > n - 32) bytes = n - 32;
    const uint8_t *v = r + 32;
    uint32_t longs[64];
    size_t nl = format == 32 ? bytes / 4 : 0;
    if (nl > 64) nl = 64;
    for (size_t i = 0; i < nl; i++) longs[i] = x11_get32(v + 4 * i);
    if (prop == XA_WM_CLASS) {
        x11_wm_class(v, bytes, w->inst, sizeof w->inst, w->cls, sizeof w->cls);
    } else if (prop == XA_WM_NAME || prop == AT(NET_WM_NAME)) {
        if (prop == XA_WM_NAME && w->net_name) return;
        if (prop == AT(NET_WM_NAME)) w->net_name = type != 0;
        if (!type && prop == AT(NET_WM_NAME)) return;
        x11_title(v, bytes, type == XA_STRING, w->title, sizeof w->title);
        if (w->sid) wlx_set_title(w->sid, w->title);
    } else if (prop == AT(WM_PROTOCOLS)) {
        w->take_focus = w->del_window = 0;
        for (size_t i = 0; i < nl; i++) {
            if (longs[i] == AT(WM_TAKE_FOCUS)) w->take_focus = 1;
            if (longs[i] == AT(WM_DELETE_WINDOW)) w->del_window = 1;
        }
    } else if (prop == XA_WM_HINTS) {
        w->input = x11_wm_hints_input(nl ? longs : NULL, nl);
        int urgent = x11_wm_hints_urgent(nl ? longs : NULL, nl);   /* ICCCM urgency: the window wants attention */
        if (urgent != w->urgent) {
            w->urgent = urgent;
            if (w->managed && urgent != w->attention && (!urgent || w != X.focus)) {
                w->attention = urgent;
                write_net_state(w);
                if (urgent && w->sid) wlx_attention(w->sid, 0);
            }
        }
    } else if (prop == XA_WM_NORMAL_HINTS) {
        x11_size_hints(nl ? longs : NULL, nl, &w->hints);
        if (w->managed && !w->override && !is_popup_type(w->wtype) && !w->maximized && !w->fullscreen) {
            /* new limits: its size (the last one asked of X, which may not have come back yet) kept within them */
            int cw = w->pw > 0 ? w->pw : w->w, ch = w->ph > 0 ? w->ph : w->h, nw = cw, nh = ch;
            x11_size_clamp(&w->hints, &nw, &nh);
            if (nw != cw || nh != ch) { int32_t s2[2] = { nw, nh }; configure(w->id, XCF_W | XCF_H, s2, 2); w->pw = nw; w->ph = nh; }
        }
    } else if (prop == AT(NET_WM_WINDOW_TYPE)) {
        w->wtype = 0;                                       /* the first type in the list that is known (EWMH) */
        for (size_t i = 0; i < nl && !w->wtype; i++)
            for (int a = A_NET_WM_WINDOW_TYPE_NORMAL; a < A_COUNT; a++)
                if (longs[i] && longs[i] == atom[a] && known_type(a)) { w->wtype = longs[i]; break; }
    } else if (prop == XA_WM_TRANSIENT_FOR) {
        uint32_t t = nl ? longs[0] : 0;
        if (t == w->id) t = 0;
        if (t != w->transient) { w->transient = t; tell_parent(w); }
    } else if (prop == AT(NET_WM_PID)) {
        w->pid = type == XA_CARDINAL && nl ? longs[0] : 0;
    } else if (prop == AT(MOTIF_WM_HINTS)) {
        w->decorated = x11_motif_decorated(nl ? longs : NULL, nl);
    } else if (prop == AT(NET_WM_STATE)) {
        for (size_t i = 0; i < nl; i++) if (longs[i] == AT(NET_WM_STATE_FULLSCREEN) && !w->sid) w->want_fs = 1;
        /* What it asks for before it is mapped (EWMH); later ones come as client messages, and the property is then
         * ours. Until the WM first writes it (state_sig): an app creates, sets and maps its window in one go, so the
         * MapRequest is often handled before this reply arrives. */
        if (!w->state_sig) {
            int was_layer = xwm_layer(w), was_tb = w->skip_taskbar, was_pg = w->skip_pager;
            for (size_t i = 0; i < nl; i++) {
                if (longs[i] == AT(NET_WM_STATE_ABOVE)) { w->above = 1; w->below = 0; }
                if (longs[i] == AT(NET_WM_STATE_BELOW) && !w->above) w->below = 1;
                if (longs[i] == AT(NET_WM_STATE_MODAL)) w->modal = 1;
                if (longs[i] == AT(NET_WM_STATE_SKIP_TASKBAR)) w->skip_taskbar = 1;
                if (longs[i] == AT(NET_WM_STATE_SKIP_PAGER)) w->skip_pager = 1;
                if (longs[i] == AT(NET_WM_STATE_DEMANDS_ATTENTION)) w->attention = 1;
            }
            if (w->managed && (w->above || w->below || w->attention || w->modal || w->skip_taskbar || w->skip_pager)) {
                /* already mapped: the stacking follows, and the theme hears it if it already has the window */
                if (w->sid && xwm_layer(w) != was_layer) wlx_layer(w->sid, xwm_layer(w));
                if (w->sid && w->skip_taskbar != was_tb) wlx_skip_taskbar(w->sid, w->skip_taskbar);
                if (w->sid && w->skip_pager != was_pg) wlx_skip_pager(w->sid, w->skip_pager);
                if (w->modal) tell_parent(w);
                restack_layers();
                update_client_list();
                write_net_state(w);
            }
        }
    } else if (prop == AT(XdndAware)) {
        w->xdnd_aware = type == XA_ATOM && nl ? longs[0] : 0;
    }
}

static const int watched[] = { XA_WM_CLASS, XA_WM_NAME, -1 /* _NET_WM_NAME */, -2 /* WM_PROTOCOLS */, XA_WM_HINTS,
                               XA_WM_NORMAL_HINTS, -3 /* window type */, XA_WM_TRANSIENT_FOR, -4 /* Motif */, -5 /* state */,
                               -6 /* XdndAware */, -7 /* _NET_WM_PID */ };
/* window types xwm knows (the first of these in _NET_WM_WINDOW_TYPE counts) */
static int known_type(int a) {
    switch (a) {
    case A_NET_WM_WINDOW_TYPE_NORMAL: case A_NET_WM_WINDOW_TYPE_DIALOG: case A_NET_WM_WINDOW_TYPE_SPLASH:
    case A_NET_WM_WINDOW_TYPE_MENU: case A_NET_WM_WINDOW_TYPE_DROPDOWN_MENU: case A_NET_WM_WINDOW_TYPE_POPUP_MENU:
    case A_NET_WM_WINDOW_TYPE_TOOLTIP: case A_NET_WM_WINDOW_TYPE_NOTIFICATION: case A_NET_WM_WINDOW_TYPE_COMBO:
    case A_NET_WM_WINDOW_TYPE_DND: case A_NET_WM_WINDOW_TYPE_UTILITY: case A_NET_WM_WINDOW_TYPE_TOOLBAR:
        return 1;
    default: return 0;
    }
}

static uint32_t watched_atom(int i) {
    switch (watched[i]) {
    case -1: return AT(NET_WM_NAME);
    case -2: return AT(WM_PROTOCOLS);
    case -3: return AT(NET_WM_WINDOW_TYPE);
    case -4: return AT(MOTIF_WM_HINTS);
    case -5: return AT(NET_WM_STATE);
    case -6: return AT(XdndAware);
    case -7: return AT(NET_WM_PID);
    default: return (uint32_t)watched[i];
    }
}
#define NWATCHED (int)(sizeof watched / sizeof watched[0])

static void read_props(XWin *w) {
    for (int i = 0; i < NWATCHED; i++) get_prop(w->id, watched_atom(i), 0, 1024, prop_reply, w->id, watched_atom(i));
}

/* _NET_WM_ICON: an X app's own icon, for the Dock when its app has no installed one (as xdg-toplevel-icon for Wayland).
 * Read once the window has a surface, and again when the app changes it; at most ICON_LONGS words are read, the image
 * is picked and checked by x11_net_wm_icon_pick and copied by wl.c within wlicon.h's limits. */
#define ICON_LONGS (1u << 18)                   /* 1 MiB: every usual size from 16 to 256 px fits */
#define ICON_SIDE_MAX 256                       /* wlicon.h WLICON_MAX */
#define ICON_SIDE_WANT 128                      /* wlicon.h WLICON_WANT */
static void icon_reply(const uint8_t *r, size_t n, uint32_t id, uint32_t b) {
    (void)b;
    XWin *w = find(id);
    if (!w || !w->sid || !r || n < 32) return;
    size_t bytes = (size_t)x11_get32(r + 16) * 4;
    if (r[1] != 32 || x11_get32(r + 8) != XA_CARDINAL || bytes > n - 32) { wlx_set_icon(w->sid, NULL, 0, 0); return; }
    size_t first = 0;
    int iw = 0, ih = 0;
    if (x11_net_wm_icon_pick(r + 32, bytes / 4, ICON_SIDE_MAX, ICON_SIDE_WANT, &first, &iw, &ih)) wlx_set_icon(w->sid, r + 32 + first * 4, iw, ih);
    else wlx_set_icon(w->sid, NULL, 0, 0);
}
static void get_icon(XWin *w) { if (w->sid) get_prop(w->id, AT(NET_WM_ICON), 0, ICON_LONGS, icon_reply, w->id, 0); }

/* ---- the clipboard bridge ---- */

static uint32_t sel_atom(int k) { return k == SEL_CLIP ? AT(CLIPBOARD) : XA_PRIMARY; }
static uint32_t sel_prop(int k) { return k == SEL_CLIP ? AT(LORD_SEL_CLIPBOARD) : AT(LORD_SEL_PRIMARY); }
static int sel_index(uint32_t a) { return a == AT(CLIPBOARD) ? SEL_CLIP : a == XA_PRIMARY ? SEL_PRIM : -1; }

/* LordOS's current selection, as a generation (any change → another value). */
static unsigned lord_gen(int k) {
    if (k == SEL_PRIM) { size_t n; unsigned g; wlx_primary(&n, &g); return g; }
    return term_clipboard_gen() * 2654435761u + wl_clip_image_gen() * 40503u + 1;
}
static int lord_has(int k) {
    if (k == SEL_PRIM) { size_t n; unsigned g; return wlx_primary(&n, &g) && n > 0; }
    if (wl_clip_is_image()) return 1;
    /* a secret (Passwords, password fields) never goes to X: any X client can read the property the
     * text is written to while it's pasted */
    return term_clipboard()[0] && !term_clipboard_sensitive();
}

/* LordOS's selection is offered to X only while an X window has the keyboard, and only if it is
 * newer than what an X app copied.
 * Taken and given up at the selection's last-change time as XFixes last told it, never at CurrentTime: the X server
 * ignores the request when an X app took the selection since then (ICCCM). At CurrentTime, LordOS's offer that went
 * out while the focus came back (after fullscreen, a second window) replaced an X app's copy made a moment before, and
 * giving it up cleared that copy: the app pasted LordOS's older text, or nothing (the toolkit audit's gtk3-x11 and
 * gtk4-x11 clipboard checks, docs/TOOLKIT-AUDIT.md). */
static void clip_sync(void) {
    for (int k = 0; k < NSEL; k++) {
        Sel *s = &X.sel[k];
        unsigned g = lord_gen(k);
        if (X.focus && lord_has(k) && g != s->x_gen) {
            if (!s->owned || s->owned_gen != g) {
                set_owner_at(X.wmwin, sel_atom(k), s->changed);
                s->owned = 1;
                s->owned_gen = g;
                if (X.debug) fprintf(stderr, "xwm: %s offered to X (LordOS's selection)\n", k ? "PRIMARY" : "CLIPBOARD");
            }
        } else if (s->owned && (!X.focus || !lord_has(k))) {
            set_owner_at(0, sel_atom(k), s->changed);
            s->owned = 0;
        }
    }
}

static void sel_reset(Sel *s) { free(s->buf); s->buf = NULL; s->len = s->cap = 0; s->stage = 0; }

static int sel_append(Sel *s, const uint8_t *p, size_t n) {
    if (s->len + n > CLIP_MAX) return -1;
    if (s->len + n + 1 > s->cap) {
        size_t cap = s->cap ? s->cap : 4096;
        while (cap < s->len + n + 1) cap *= 2;
        uint8_t *nb = realloc(s->buf, cap);
        if (!nb) return -1;
        s->buf = nb;
        s->cap = cap;
    }
    memcpy(s->buf + s->len, p, n);
    s->len += n;
    return 0;
}

static void sel_finish(int k) {
    Sel *s = &X.sel[k];
    if (s->len) {
        const char *origin = origin_of(s->owner);
        if (s->latin1) {                    /* STRING is Latin-1 */
            uint8_t *u = malloc(s->len * 2 + 1);
            size_t o = 0;
            for (size_t i = 0; u && i < s->len; i++) {
                if (s->buf[i] < 0x80) u[o++] = s->buf[i];
                else { u[o++] = (uint8_t)(0xc0 | s->buf[i] >> 6); u[o++] = (uint8_t)(0x80 | (s->buf[i] & 0x3f)); }
            }
            if (u) { free(s->buf); s->buf = u; s->len = o; s->cap = s->len * 2 + 1; }
        }
        if (k == SEL_PRIM) wlx_primary_text((const char *)s->buf, s->len);
        else if (s->image) wlx_clip_png(s->buf, s->len, origin, s->sensitive);
        else wlx_clip_text((const char *)s->buf, s->len, origin, s->sensitive);
        s->x_gen = lord_gen(k);             /* this one is the X app's: not offered back */
        if (X.debug) fprintf(stderr, "xwm: %s copied %zu bytes (%s) from %s\n", k ? "PRIMARY" : "CLIPBOARD", s->len,
                             s->image ? "image/png" : "text", origin);
    }
    sel_reset(s);
}

static void sel_reply(const uint8_t *r, size_t n, uint32_t k, uint32_t stage) {
    Sel *s = &X.sel[k];
    if (s->stage != (int)stage) return;                     /* a newer copy replaced it */
    if (!r || n < 32) { sel_reset(s); return; }
    int format = r[1];
    uint32_t type = x11_get32(r + 8);
    size_t bytes = (size_t)x11_get32(r + 16) * (size_t)(format / 8);
    if (bytes > n - 32) bytes = n - 32;
    const uint8_t *v = r + 32;
    /* TARGETS: the best text, or a PNG. An X app's text/uri-list is never read: which X client is sandboxed (a
     * Flatpak app with the X11 socket) can't be told, and a file list pasted in Files copies real files, so an
     * X11 copy of files is its text only (wl.c, "Files"). */
    if (stage == 1) {
        uint32_t best = 0;
        int rank = 0, png = 0;
        for (size_t i = 0; format == 32 && i + 4 <= bytes; i += 4) {
            uint32_t a = x11_get32(v + i);
            int rk = a == AT(UTF8_STRING) ? 5 : a == AT(MIME_UTF8) ? 4 : a == XA_STRING ? 3 : a == AT(MIME_TEXT) ? 2 : a == AT(TEXT) ? 1 : 0;
            if (rk > rank) { rank = rk; best = a; }
            if (a == AT(MIME_PNG)) png = 1;
            if (a == AT(KDE_PW_HINT)) s->sensitive = 1;     /* a password manager's selection: mark it secret */
        }
        if (!best && png && k == SEL_CLIP) { best = AT(MIME_PNG); s->image = 1; }
        if (!best) { sel_reset(s); return; }
        s->target = best;
        s->latin1 = best == XA_STRING;
        s->stage = 2;
        convert(sel_atom((int)k), best, sel_prop((int)k), 0);
        return;
    }
    if (stage == 2 && type == AT(INCR)) { s->stage = 3; return; }  /* chunks follow (PropertyNotify) */
    if (bytes && sel_append(s, v, bytes)) { sel_reset(s); return; }
    if (stage == 2 || !bytes) sel_finish((int)k);
}

static void sel_start(int k, uint32_t owner) {
    Sel *s = &X.sel[k];
    sel_reset(s);
    s->owner = owner;
    s->image = s->latin1 = s->sensitive = 0;
    s->stage = 1;
    convert(sel_atom(k), AT(TARGETS), sel_prop(k), 0);
}

static void dnd_owner(uint32_t owner);
static void sel_owner_changed(const uint8_t *p) {
    uint32_t owner = x11_get32(p + 8), selection = x11_get32(p + 12);
    if (selection == AT(XdndSelection)) { dnd_owner(owner); return; }
    int k = sel_index(selection);
    if (k < 0) return;
    Sel *s = &X.sel[k];
    s->changed = x11_get32(p + 20);                         /* selection-timestamp: its last-change time */
    if (owner == X.wmwin) return;
    s->owned = 0;
    if (X.debug) fprintf(stderr, "xwm: %s owner 0x%x\n", k ? "PRIMARY" : "CLIPBOARD", owner);
    if (!owner) { s->x_gen = 0; return; }                  /* the X app that had it is gone */
    s->x_gen = lord_gen(k);
    sel_start(k, owner);
}

static void xi_notify(const uint8_t *p);
static void sel_notify_event(const uint8_t *p) {
    uint32_t requestor = x11_get32(p + 8), selection = x11_get32(p + 12), target = x11_get32(p + 16), prop = x11_get32(p + 20);
    if (selection == AT(XdndSelection)) { xi_notify(p); return; }
    int k = sel_index(selection);
    if (k < 0 || requestor != X.wmwin) return;
    Sel *s = &X.sel[k];
    if (!s->stage) return;
    if (!prop) {                                            /* refused */
        if (s->stage == 1) { s->stage = 2; s->target = AT(UTF8_STRING); convert(selection, AT(UTF8_STRING), sel_prop(k), 0); }
        else sel_reset(s);
        return;
    }
    (void)target;
    get_prop(X.wmwin, sel_prop(k), 1, CLIP_MAX / 4, sel_reply, (uint32_t)k, (uint32_t)s->stage);
}

static void notify_requestor(uint32_t time, uint32_t requestor, uint32_t selection, uint32_t target, uint32_t prop) {
    uint8_t ev[32] = { X_SelectionNotify };
    put32(ev + 4, time);
    put32(ev + 8, requestor);
    put32(ev + 12, selection);
    put32(ev + 16, target);
    put32(ev + 20, prop);
    send_event(requestor, ev);
}

static void write_data(uint32_t win, uint32_t prop, uint32_t type, const uint8_t *data, size_t len) {
    if (len + 64 <= X.su.max_req_bytes) { change_prop(win, prop, type, 8, data, (uint32_t)len); return; }
    Xfer *t = calloc(1, sizeof *t);
    if (!t || !(t->buf = malloc(len))) { free(t); return; }
    memcpy(t->buf, data, len);
    t->len = len;
    t->win = win;
    t->prop = prop;
    t->type = type;
    t->t0 = time(NULL);
    t->next = X.xfers;
    X.xfers = t;
    XWin *known = find(win);
    change_attrs(win, XCW_EventMask, XM_PropertyChange | (known ? XM_FocusChange : 0));
    uint32_t total = (uint32_t)len;
    change_prop(win, prop, AT(INCR), 32, &total, 1);
}

static void xfer_free(Xfer *t) {
    for (Xfer **p = &X.xfers; *p; p = &(*p)->next) if (*p == t) { *p = t->next; break; }
    explicit_bzero(t->buf, t->len);                         /* may be a password copied in Passwords */
    free(t->buf);
    free(t);
}

static int xfer_step(uint32_t win, uint32_t prop) {
    for (Xfer *t = X.xfers; t; t = t->next) {
        if (t->win != win || t->prop != prop) continue;
        size_t chunk = X.su.max_req_bytes > 1024 ? X.su.max_req_bytes - 64 : 960;
        if (chunk > 65536) chunk = 65536;
        size_t n = t->len - t->off < chunk ? t->len - t->off : chunk;
        change_prop(win, prop, t->type, 8, t->buf + t->off, (uint32_t)n);
        t->off += n;
        if (!n) xfer_free(t);                               /* the empty chunk ends it */
        return 1;
    }
    return 0;
}

/* A paste request from a window of another X client than the focused window's, waiting for X-Resource to say
 * whether both clients are one process (sel_ask_reply). */
typedef struct { int used; uint32_t time, requestor, selection, target, prop, focus; } SelAsk;
#define NASK 16
static SelAsk sel_asks[NASK];
static unsigned sel_ask_n;

static void xres_pids(ReplyFn fn, uint32_t a, uint32_t b);
static void sel_answer(uint32_t time_, uint32_t requestor, uint32_t selection, uint32_t target, uint32_t prop);

static void sel_ask_reply(const uint8_t *r, size_t n, uint32_t slot, uint32_t serial) {
    SelAsk *q = &sel_asks[slot];
    if (!q->used || serial != q->requestor) return;
    SelAsk a = *q;
    memset(q, 0, sizeof *q);
    uint32_t base[256], pid[256];
    int k = r ? x11_xres_pids(r, n, base, pid, 256) : -1;
    /* the keyboard may have moved while X-Resource answered: the window asked about must still have it */
    int ok = X.focus && X.focus->id == a.focus && x11_same_process(a.requestor, a.focus, base, pid, k, X.su.id_mask);
    if (X.debug) fprintf(stderr, "xwm: paste request from 0x%x (focus 0x%x): %s\n", a.requestor, a.focus,
                         ok ? "the same process" : "another process, refused");
    if (ok) sel_answer(a.time, a.requestor, a.selection, a.target, a.prop);
    else notify_requestor(a.time, a.requestor, a.selection, a.target, 0);
}

static void do_sel_request(uint32_t time_, uint32_t owner, uint32_t requestor, uint32_t target, uint32_t prop);
static void sel_request(const uint8_t *p) {
    uint32_t time_ = x11_get32(p + 4), owner = x11_get32(p + 8), requestor = x11_get32(p + 12), selection = x11_get32(p + 16),
             target = x11_get32(p + 20), prop = x11_get32(p + 24);
    int k = sel_index(selection);
    if (!prop) prop = target;                               /* obsolete clients */
    if (selection == AT(XdndSelection)) { do_sel_request(time_, owner, requestor, target, prop); return; }
    /* LordOS's selection is in X only while an X window has the keyboard (clip_sync), and a request is answered
     * only for the focused window's app: a window of its X client, or of another X client of the same process
     * (X-Resource's pid, which the X server takes from the socket, never from the client; arboard's clipboard
     * has its own connection). That is a hint, not a boundary: the requestor id isn't authenticated in X11 and
     * X apps on one display can read each other's selections anyway (docs/PRIVACY.md, "X11 apps") */
    if (k < 0 || owner != X.wmwin || !X.sel[k].owned || !X.focus || !lord_has(k)) {
        notify_requestor(time_, requestor, selection, target, 0);
        return;
    }
    if (!same_client(requestor, X.focus->id)) {
        unsigned slot = sel_ask_n++ % NASK;
        if (!X.xres_op || !requestor || sel_asks[slot].used) {    /* no X-Resource, or too many waiting */
            notify_requestor(time_, requestor, selection, target, 0);
            return;
        }
        sel_asks[slot] = (SelAsk){ 1, time_, requestor, selection, target, prop, X.focus->id };
        xres_pids(sel_ask_reply, slot, requestor);
        return;
    }
    sel_answer(time_, requestor, selection, target, prop);
}

static void sel_answer(uint32_t time_, uint32_t requestor, uint32_t selection, uint32_t target, uint32_t prop) {
    int k = sel_index(selection);
    if (k < 0 || !X.sel[k].owned || !X.focus || !lord_has(k)) {     /* checked again: an X-Resource answer comes later */
        notify_requestor(time_, requestor, selection, target, 0);
        return;
    }
    int image = k == SEL_CLIP && wl_clip_is_image();
    const char *text = "";
    size_t tlen = 0;
    unsigned g;
    if (k == SEL_PRIM) text = wlx_primary(&tlen, &g);
    else if (!image) { text = term_clipboard(); tlen = strlen(text); }
    size_t hlen = 0;
    const char *html = k == SEL_CLIP && !image ? wl_clip_html(&hlen) : NULL;
    /* files copied in Files: also as the file lists X file managers read (wl.c, urilist.c) */
    size_t flen = 0;
    int fcount, fcut, fown;
    int files = k == SEL_CLIP && !image && wl_clip_files(&flen, &fcount, &fcut, &fown);
    if (target == AT(TARGETS)) {
        uint32_t list[12];
        uint32_t nl = 0;
        list[nl++] = AT(TARGETS);
        list[nl++] = AT(TIMESTAMP);
        if (image) list[nl++] = AT(MIME_PNG);
        else { list[nl++] = AT(UTF8_STRING); list[nl++] = AT(MIME_UTF8); list[nl++] = AT(MIME_TEXT); list[nl++] = XA_STRING; list[nl++] = AT(TEXT); }
        if (html) list[nl++] = AT(MIME_HTML);
        if (files) { list[nl++] = AT(MIME_URIS); list[nl++] = AT(GNOME_FILES); }
        change_prop(requestor, prop, XA_ATOM, 32, list, nl);
    } else if (target == AT(TIMESTAMP)) {
        uint32_t t = 0;
        change_prop(requestor, prop, XA_CARDINAL, 32, &t, 1);
    } else if (html && target == AT(MIME_HTML)) {
        write_data(requestor, prop, target, (const uint8_t *)html, hlen);
    } else if (files && (target == AT(MIME_URIS) || target == AT(GNOME_FILES))) {
        char *f = wl_clip_files_as(target == AT(GNOME_FILES) ? URIL_GNOME : URIL_URI_LIST, &flen);
        if (!f) { notify_requestor(time_, requestor, selection, target, 0); return; }
        write_data(requestor, prop, target, (const uint8_t *)f, flen);
        free(f);
    } else if (image && target == AT(MIME_PNG)) {
        size_t n = 0;
        const unsigned char *png = wl_clip_png(&n);
        if (!png) { notify_requestor(time_, requestor, selection, target, 0); return; }
        write_data(requestor, prop, target, png, n);
    } else if (!image && target == XA_STRING) {             /* Latin-1 (what can't be said becomes '?') */
        uint8_t *l = malloc(tlen + 1);
        size_t o = 0;
        for (size_t i = 0; l && i < tlen;) {
            unsigned char c = (unsigned char)text[i];
            uint32_t cp;
            int k2 = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
            if (k2 == 2 && i + 1 < tlen) cp = (uint32_t)(c & 0x1f) << 6 | ((unsigned char)text[i + 1] & 0x3f);
            else cp = c < 0x80 ? c : 0x3f;
            l[o++] = cp <= 0xff ? (uint8_t)cp : '?';
            i += (size_t)k2;
        }
        if (l) write_data(requestor, prop, XA_STRING, l, o);
        free(l);
    } else if (!image && (target == AT(UTF8_STRING) || target == AT(MIME_UTF8) || target == AT(MIME_TEXT) || target == AT(TEXT))) {
        write_data(requestor, prop, target == AT(TEXT) ? AT(UTF8_STRING) : target, (const uint8_t *)text, tlen);
    } else {
        notify_requestor(time_, requestor, selection, target, 0);
        return;
    }
    notify_requestor(time_, requestor, selection, target, prop);
}

/* ---- drag and drop (XDND) ----
 * Both ways between X and Wayland, with XDND version 5 (the messages are encoded in x11wire.c):
 *   - LordOS's (Files) or a Wayland app's drag over an X window (wl.c → xwm_dnd_*): the window manager is the
 *     XDND source. It owns XdndSelection with its own window and sends XdndEnter (the types, interned first,
 *     more than three in XdndTypeList), XdndPosition with the action wl.c asks for, and XdndDrop or XdndLeave;
 *     the target's XdndStatus goes back to wl.c. Its ConvertSelection of XdndSelection is answered only for a
 *     window of the target's client, from the drag's data: wl.c writes it into a pipe (wlx_dnd_send) read here
 *     without blocking, at most CLIP_MAX, within DND_READ_S. XdndFinished ends it.
 *   - An X app's drag leaving the X windows (a button down, the pointer over a Wayland window or LordOS:
 *     xwm_xdrag_out): an XdndAware window of ours covering the screen is mapped above every X window, so the
 *     app's XDND talks to it. Its types (from XdndEnter or XdndTypeList, named with GetAtomName and kept only
 *     as MIME types, x11_dnd_mime) become a Wayland drag (wlx_xdrag_begin) for the window under the pointer;
 *     what that window receives is read with ConvertSelection of XdndSelection (INCR too, at most CLIP_MAX)
 *     and written to its fd without blocking. Its file list reaches Files only when the X server ties the
 *     selection's owner to a process that is not sandboxed and no client of the display is sandboxed
 *     (x11_xdnd_trusted, with the pids X-Resource gives, never the client's own _NET_WM_PID): one X client can
 *     always stand in for another's selection.
 * The X app's messages count only from the client that owns XdndSelection (XFixes tells), and an owner that
 * changes mid-drag ends it. Its data is read only after a SelectionNotify that answers exactly our ConvertSelection
 * (requestor, selection, type and property; the owner sends it with SendEvent, as ICCCM says), and right before each read (GetProperty, INCR
 * chunks too) XdndSelection must still be owned by the window that owned it at XdndEnter, with the same
 * client pid and trust answer (GetSelectionOwner and X-Resource asked again, x11_xdnd_same_owner): if not,
 * the drop is refused. Actions here are wl_data_device_manager's bits (1 copy, 2 move, 4 ask). */

#define DND_READ_S 10                   /* how long the data of one conversion may take */
#define DND_FINISH_S 30                 /* how long a dropped drag may take to finish */
#define DND_PULLS 8                     /* conversions of a Wayland drag being read at once */
#define DND_FETCHES 16                  /* receives of a Wayland window waiting on an X drag */

static uint32_t act_atom(uint32_t a) { return a == 2 ? AT(XdndActionMove) : a == 4 ? AT(XdndActionAsk) : AT(XdndActionCopy); }
static uint32_t act_bits(uint32_t a) {        /* copy, private and unknown actions copy */
    return a == AT(XdndActionMove) ? 2 : a == AT(XdndActionAsk) ? 4 : 1;
}
static unsigned dnd_gen;                /* bumped on every enter: replies for an older one are dropped */

/* An X window reading a Wayland drag's data: the pipe wl.c writes it into, then the property. */
typedef struct Pull {
    int fd, failed;
    struct wl_event_source *ev;
    uint8_t *buf;
    size_t len, cap;
    uint32_t requestor, prop, target, time;
    time_t t0;
    struct Pull *next;
} Pull;
static Pull *pulls;

/* A Wayland drag over an X window: the window manager is its XDND source. */
static struct {
    int on, entered, dropped, src_gone;
    uint32_t target;                    /* the X window it is over */
    int version, n, waiting;            /* its types, and how many atoms are still being interned */
    char names[XDND_MAX_TYPES][256];    /* each type's X name */
    char mimes[XDND_MAX_TYPES][256];    /* and the Wayland type asked for it */
    uint32_t atoms[XDND_MAX_TYPES];
    unsigned gen;
    int x, y;
    uint32_t want;                      /* the action wl.c asks for */
    int accept;                         /* the target's last XdndStatus */
    uint32_t action;
    int pos_wait, pos_dirty;            /* a position waits for its status; another one came meanwhile */
    time_t t_pos, t_drop;
} DO;

/* An X app's drag over a Wayland window or LordOS: the window manager's proxy is its XDND target. */
typedef struct { uint32_t atom; int fd; } Fetch;
static struct {
    uint32_t owner;                     /* XdndSelection's owner, when an X app's (XFixes) */
    XdndOwner enter;                    /* the owner at XdndEnter (its pid and trust: X-Resource) */
    int known;                          /* X-Resource answered for it */
    uint32_t cur;                       /* XdndSelection's owner right before the last read (GetSelectionOwner) */
    XdndOwner now;                      /* and its pid and trust then */
    int now_ok;                         /* X-Resource answered for that read */
    int out;                            /* the proxy is mapped */
    uint32_t src;                       /* the source window that entered the proxy (0: none) */
    int version, naming;                /* atoms being named */
    unsigned gen;
    int n;
    uint32_t atoms[XDND_MAX_TYPES];     /* its types that have a Wayland name */
    char mimes[XDND_MAX_TYPES][256];
    int started, dropped;               /* wl.c runs it as a drag; XdndDrop came */
    int result;                         /* the Wayland side's answer before XdndDrop (-1: none yet) */
    uint32_t result_action;
    int accept;                         /* what the Wayland side takes now (XdndStatus) */
    uint32_t action;
    time_t t_drop, t_fetch;
    Fetch q[DND_FETCHES];               /* receives waiting, the first one being read */
    int nq, stage;                      /* 0 idle, 1 SelectionNotify, 2 data, 3 INCR chunks */
    uint8_t *buf;
    size_t len, cap;
} XI = { .result = -1 };

/* -- a Wayland drag over an X window -- */

static void do_position(void) {
    uint32_t d[5];
    x11_xdnd_position(d, X.wmwin, DO.x, DO.y, 0, act_atom(DO.want));
    client_message(DO.target, AT(XdndPosition), d);
    DO.pos_wait = 1;
    DO.pos_dirty = 0;
    DO.t_pos = time(NULL);
}

static void do_end(int accepted, uint32_t action) {
    if (X.debug) fprintf(stderr, "xwm: drop on 0x%x %s\n", DO.target, accepted ? "taken" : "refused");
    DO.on = DO.entered = DO.dropped = 0;
    DO.target = 0;
    wlx_dnd_finished(accepted, action);
}

static void do_atom_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t i) {
    if (gen != DO.gen || !DO.on) return;
    if (r && n >= 12 && i < (uint32_t)DO.n) DO.atoms[i] = x11_get32(r + 8);
    if (--DO.waiting > 0) return;
    int k = 0;
    for (int j = 0; j < DO.n; j++) {
        if (!DO.atoms[j]) continue;
        if (j != k) { DO.atoms[k] = DO.atoms[j]; memcpy(DO.names[k], DO.names[j], 256); memcpy(DO.mimes[k], DO.mimes[j], 256); }
        k++;
    }
    DO.n = k;
    if (!DO.n) return;
    set_owner(X.wmwin, AT(XdndSelection));
    if (DO.n > 3) change_prop(X.wmwin, AT(XdndTypeList), XA_ATOM, 32, DO.atoms, (uint32_t)DO.n);
    uint32_t d[5];
    x11_xdnd_enter(d, X.wmwin, DO.version, DO.atoms, DO.n);
    client_message(DO.target, AT(XdndEnter), d);
    DO.entered = 1;
    do_position();
    if (X.debug) fprintf(stderr, "xwm: drag enters 0x%x (XDND %d, %d types)\n", DO.target, DO.version, DO.n);
}

static void do_add_type(const char *name, const char *mime) {
    if (DO.n >= XDND_MAX_TYPES || strlen(name) >= 256 || strlen(mime) >= 256) return;
    for (int i = 0; i < DO.n; i++) if (!strcmp(DO.names[i], name)) return;
    snprintf(DO.names[DO.n], 256, "%s", name);
    snprintf(DO.mimes[DO.n], 256, "%s", mime);
    DO.n++;
}

void xwm_dnd_enter(XWin *w, const char *const *mimes, int n, int x, int y, uint32_t want) {
    if (!X.ready || !w) return;
    xwm_dnd_leave();
    if (DO.dropped) do_end(DO.accept, DO.action);   /* the last drop never said it finished: as its status said */
    memset(&DO, 0, sizeof DO);
    DO.on = 1;
    DO.target = w->id;
    DO.gen = ++dnd_gen;
    DO.x = xws_to_x(x, wlx_scale());                /* XdndPosition is in the root's X pixels */
    DO.y = xws_to_x(y, wlx_scale());
    DO.want = want;
    DO.version = x11_xdnd_version(w->xdnd_aware);
    if (!DO.version) return;                        /* it takes no XDND drop: nothing is sent */
    int utf8 = 0;
    for (int i = 0; i < n; i++) {
        do_add_type(mimes[i], mimes[i]);
        if (!strcmp(mimes[i], "text/plain;charset=utf-8")) utf8 = 1;
    }
    if (utf8) do_add_type("UTF8_STRING", "text/plain;charset=utf-8");   /* what X apps ask for text first */
    for (int i = 0; i < DO.n; i++) {
        size_t len = strlen(DO.names[i]);
        req(X_InternAtom, 0);
        xo_u16(&X.out, (uint16_t)len); xo_u16(&X.out, 0);
        xo_bytes(&X.out, DO.names[i], len);
        xo_end(&X.out);
        expect(do_atom_reply, DO.gen, (uint32_t)i);
    }
    DO.waiting = DO.n;
    flush();
}

void xwm_dnd_motion(int x, int y, uint32_t want) {
    if (!DO.on || DO.dropped) return;
    DO.x = xws_to_x(x, wlx_scale());
    DO.y = xws_to_x(y, wlx_scale());
    DO.want = want;
    if (!DO.entered) return;
    /* one position at a time: the next waits for the target's status (or a second without one) */
    if (DO.pos_wait && time(NULL) - DO.t_pos < 1) { DO.pos_dirty = 1; return; }
    do_position();
    flush();
}

void xwm_dnd_leave(void) {
    if (!DO.on || DO.dropped) return;
    if (DO.entered) {
        uint32_t d[5] = { X.wmwin, 0, 0, 0, 0 };
        client_message(DO.target, AT(XdndLeave), d);
        flush();
    }
    DO.on = DO.entered = 0;
    DO.target = 0;
}

int xwm_dnd_drop(void) {
    if (!DO.on || !DO.entered || DO.dropped || !DO.accept) return 0;
    if (DO.pos_dirty) do_position();                /* where it really was released */
    uint32_t d[5] = { X.wmwin, 0, 0, 0, 0 };        /* time: CurrentTime */
    client_message(DO.target, AT(XdndDrop), d);
    DO.dropped = 1;
    DO.t_drop = time(NULL);
    flush();
    return 1;
}

void xwm_dnd_source_gone(void) {
    for (Pull *p = pulls; p; p = p->next) p->failed = 1;    /* what it wrote may be cut short */
    DO.src_gone = 1;
    xwm_dnd_leave();
}

static void do_status(const uint32_t d[5]) {
    XdndStatus s;
    x11_xdnd_parse_status(d, &s);
    if (!DO.entered || DO.dropped || s.win != DO.target) return;
    uint32_t action = s.accept ? act_bits(s.action) : 0;
    if (s.accept != DO.accept || action != DO.action) {
        DO.accept = s.accept;
        DO.action = action;
        wlx_dnd_status(DO.accept, DO.action);
    }
    DO.pos_wait = 0;
    if (DO.pos_dirty) do_position();
}

static void do_finished(const uint32_t d[5]) {
    if (!DO.dropped || d[0] != DO.target) return;
    /* before version 5 the target doesn't say: what its last status agreed to */
    int accepted = DO.version >= 5 ? (int)(d[1] & 1) : DO.accept;
    do_end(accepted, accepted ? (DO.version >= 5 ? act_bits(d[2]) : DO.action) : 0);
}

static void pull_end(Pull *p, int ok) {
    for (Pull **pp = &pulls; *pp; pp = &(*pp)->next) if (*pp == p) { *pp = p->next; break; }
    if (X.fd >= 0) {
        if (ok) write_data(p->requestor, p->prop, p->target, p->buf ? p->buf : (const uint8_t *)"", p->len);
        notify_requestor(p->time, p->requestor, AT(XdndSelection), p->target, ok ? p->prop : 0);
        flush();
    }
    if (p->ev) wl_event_source_remove(p->ev);
    close(p->fd);
    free(p->buf);
    free(p);
}

static int pull_ready(int fd, uint32_t mask, void *data) {
    Pull *p = data;
    (void)mask;
    for (;;) {
        if (p->len + 4096 > p->cap) {
            size_t cap = p->cap ? p->cap * 2 : 16384;
            uint8_t *nb = cap <= CLIP_MAX ? realloc(p->buf, cap) : NULL;
            if (!nb) { pull_end(p, 0); return 0; }  /* too long: refused whole, never cut short */
            p->buf = nb;
            p->cap = cap;
        }
        ssize_t n = read(fd, p->buf + p->len, p->cap - p->len);
        if (n > 0) { p->len += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
        pull_end(p, n == 0 && !p->failed);
        return 0;
    }
}

/* An X window asks for the drag's data (ConvertSelection of XdndSelection). */
static void do_sel_request(uint32_t time_, uint32_t owner, uint32_t requestor, uint32_t target, uint32_t prop) {
    /* only the window the drag is over or was dropped on, or another of its client's (a toolkit's own) */
    int ok = owner == X.wmwin && DO.entered && !DO.src_gone && same_client(requestor, DO.target);
    if (ok && target == AT(TARGETS)) {
        uint32_t list[XDND_MAX_TYPES + 2];
        uint32_t nl = 0;
        list[nl++] = AT(TARGETS);
        list[nl++] = AT(TIMESTAMP);
        for (int i = 0; i < DO.n; i++) list[nl++] = DO.atoms[i];
        change_prop(requestor, prop, XA_ATOM, 32, list, nl);
        notify_requestor(time_, requestor, AT(XdndSelection), target, prop);
        return;
    }
    if (ok && target == AT(TIMESTAMP)) {
        uint32_t t = 0;
        change_prop(requestor, prop, XA_CARDINAL, 32, &t, 1);
        notify_requestor(time_, requestor, AT(XdndSelection), target, prop);
        return;
    }
    int i = -1, busy = 0;
    for (int k = 0; ok && k < DO.n; k++) if (DO.atoms[k] == target) i = k;
    for (Pull *p = pulls; p; p = p->next) busy++;
    Pull *p = ok && i >= 0 && busy < DND_PULLS ? calloc(1, sizeof *p) : NULL;
    int fds[2];
    if (!p || pipe2(fds, O_CLOEXEC | O_NONBLOCK)) {
        free(p);
        notify_requestor(time_, requestor, AT(XdndSelection), target, 0);
        return;
    }
    p->fd = fds[0];
    p->requestor = requestor;
    p->prop = prop;
    p->target = target;
    p->time = time_;
    p->t0 = time(NULL);
    p->next = pulls;
    pulls = p;
    p->ev = wl_event_loop_add_fd(X.loop, fds[0], WL_EVENT_READABLE, pull_ready, p);
    if (!p->ev) { close(fds[1]); pull_end(p, 0); return; }
    if (wlx_dnd_send(DO.mimes[i], fds[1]) < 0) pull_end(p, 0);     /* it takes the write end either way */
}

/* -- an X app's drag over a Wayland window or LordOS -- */

/* Ends it; tell: wl.c is told (its drag ends). Receives still waiting get nothing. */
static void xi_reset(int tell) {
    int started = XI.started;
    for (int i = 0; i < XI.nq; i++) close(XI.q[i].fd);
    free(XI.buf);
    uint32_t owner = XI.owner;
    int out = XI.out;
    memset(&XI, 0, sizeof XI);
    XI.owner = owner;
    XI.out = out;
    XI.result = -1;
    if (tell && started) wlx_xdrag_end();
}

static void xi_status(void) {
    uint32_t d[5];
    x11_xdnd_status(d, X.dndwin, XI.accept, act_atom(XI.action));
    client_message(XI.src, AT(XdndStatus), d);
}

static void xi_finish(int accepted, uint32_t action) {
    uint32_t d[5];
    x11_xdnd_finished(d, X.dndwin, accepted, act_atom(action));
    client_message(XI.src, AT(XdndFinished), d);
    if (X.debug) fprintf(stderr, "xwm: X drag from 0x%x %s\n", XI.src, accepted ? "dropped" : "refused");
    xi_reset(0);
}

/* XResQueryClientIds: every client's pid. */
static void xres_pids(ReplyFn fn, uint32_t a, uint32_t b) {
    req(X.xres_op, 4);
    xo_u32(&X.out, 1); xo_u32(&X.out, 0); xo_u32(&X.out, 2);
    xo_end(&X.out);
    expect(fn, a, b);
}

static void xi_owner_of(XdndOwner *o, uint32_t win, const uint8_t *r, size_t n) {
    uint32_t base[256] = { 0 }, pid[256] = { 0 };
    int k = r ? x11_xres_pids(r, n, base, pid, 256) : -1;
    x11_xdnd_owner(o, win, base, pid, k, X.su.id_mask, dndg_pid_sandboxed);
    if (X.debug)                                /* who decided it: every client's pid and whether it counts as sandboxed */
        for (int i = 0; i < k; i++)
            fprintf(stderr, "xwm: X client 0x%x: pid %u%s\n", base[i], pid[i],
                    !pid[i] || pid[i] > 0x7fffffffu ? " (none)" : dndg_pid_sandboxed((int)pid[i]) ? " sandboxed" : "");
}

static void xi_trust_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t b) {
    (void)b;
    if (gen != XI.gen) return;
    xi_owner_of(&XI.enter, XI.enter.win, r, n);
    XI.known = r != NULL;
    if (!XI.started) return;
    if (X.debug) fprintf(stderr, "xwm: X drag from 0x%x: its files %s\n", XI.src, XI.enter.trusted ? "may reach LordOS" : "don't reach LordOS");
    wlx_xdrag_trust(XI.enter.trusted);
}

static void xi_begin(void) {
    if (!XI.n) return;
    const char *list[XDND_MAX_TYPES];
    for (int i = 0; i < XI.n; i++) list[i] = XI.mimes[i];
    XI.started = wlx_xdrag_begin(list, XI.n);
    if (!XI.started || !X.xres_op) return;           /* without X-Resource its files never reach LordOS */
    xres_pids(xi_trust_reply, XI.gen, 0);
}

static void xi_name_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t type) {
    if (gen != XI.gen || !XI.src) return;
    char m[256];
    if (r && n >= 32) {
        size_t len = x11_get16(r + 8);
        if (len > n - 32) len = n - 32;
        int dup = 0;
        if (x11_dnd_mime(r + 32, len, m, sizeof m)) {
            for (int i = 0; i < XI.n; i++) if (!strcmp(XI.mimes[i], m)) dup = 1;
            if (!dup && XI.n < XDND_MAX_TYPES) { XI.atoms[XI.n] = type; memcpy(XI.mimes[XI.n], m, sizeof m); XI.n++; }
        }
    }
    if (--XI.naming == 0) xi_begin();
}

static void xi_name(const uint32_t *types, int n) {
    for (int i = 0; i < n; i++) {
        req(X_GetAtomName, 0);
        xo_u32(&X.out, types[i]);
        xo_end(&X.out);
        expect(xi_name_reply, XI.gen, types[i]);
    }
    XI.naming = n;
}

static void xi_typelist_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t b) {
    (void)b;
    if (gen != XI.gen || !XI.src || !r || n < 32) return;
    size_t bytes = (size_t)x11_get32(r + 16) * 4;
    if (bytes > n - 32) bytes = n - 32;
    uint32_t types[XDND_MAX_TYPES];
    xi_name(types, x11_atom_list(r + 32, bytes, r[1], x11_get32(r + 8), types, XDND_MAX_TYPES));
}

static void xi_fetch_next(void) {
    if (!XI.nq || XI.stage) return;
    XI.stage = 1;
    XI.len = 0;
    XI.t_fetch = time(NULL);
    convert(AT(XdndSelection), XI.q[0].atom, AT(LORD_SEL_XDND), 0);
}

static void xi_fetch_done(int ok) {
    if (!XI.nq) return;
    Fetch f = XI.q[0];
    memmove(XI.q, XI.q + 1, (size_t)(XI.nq - 1) * sizeof *XI.q);
    XI.nq--;
    XI.stage = 0;
    if (ok) wlx_send_bytes(f.fd, XI.buf, XI.len);
    else close(f.fd);
    free(XI.buf);
    XI.buf = NULL;
    XI.len = XI.cap = 0;
    xi_fetch_next();
}

/* The owner changed between XdndEnter and a read (another X client took XdndSelection, or one that connected
 * meanwhile has its window id, or the trust answer changed): the drag ends, and a drop is refused. */
static void xi_refuse(void) {
    if (X.debug) fprintf(stderr, "xwm: X drag from 0x%x: XdndSelection's owner changed, refused\n", XI.src);
    if (XI.dropped) xi_finish(0, 0);
    else xi_reset(1);
}

static void xi_data_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t stage) {
    if (gen != XI.gen || XI.stage != (int)stage) return;
    /* the checks asked right before this read have answered (replies come in order) */
    if (!x11_xdnd_same_owner(&XI.enter, XI.cur, X.xres_op ? &XI.now : NULL) || (X.xres_op && (!XI.known || !XI.now_ok))) {
        xi_refuse();
        return;
    }
    if (!r || n < 32) { xi_fetch_done(0); return; }
    int format = r[1];
    uint32_t type = x11_get32(r + 8);
    size_t bytes = (size_t)x11_get32(r + 16) * (size_t)(format / 8);
    if (bytes > n - 32) bytes = n - 32;
    if (stage == 2 && type == AT(INCR)) { XI.stage = 3; return; }  /* chunks follow (PropertyNotify) */
    if (bytes) {
        if (XI.len + bytes > CLIP_MAX) { xi_fetch_done(0); return; }
        if (XI.len + bytes > XI.cap) {
            size_t cap = XI.cap ? XI.cap : 4096;
            while (cap < XI.len + bytes) cap *= 2;
            uint8_t *nb = realloc(XI.buf, cap);
            if (!nb) { xi_fetch_done(0); return; }
            XI.buf = nb;
            XI.cap = cap;
        }
        memcpy(XI.buf + XI.len, r + 32, bytes);
        XI.len += bytes;
    }
    if (stage == 2 || !bytes) xi_fetch_done(1);
}

static void xi_cur_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t b) {
    (void)b;
    if (gen == XI.gen) XI.cur = r && n >= 12 ? x11_get32(r + 8) : 0;
}

static void xi_now_reply(const uint8_t *r, size_t n, uint32_t gen, uint32_t b) {
    (void)b;
    if (gen != XI.gen) return;
    xi_owner_of(&XI.now, XI.cur, r, n);
    XI.now_ok = r != NULL;
}

/* Reads the drag's data (stage 2) or its next INCR chunk (3), asking first who owns XdndSelection now and, with
 * X-Resource, every client's pid again: their replies come before the data's, which is taken only if the owner
 * is the one of XdndEnter (xi_data_reply). */
static void xi_read(int stage) {
    XI.cur = 0;
    XI.now_ok = 0;
    req(X_GetSelectionOwner, 0);
    xo_u32(&X.out, AT(XdndSelection));
    xo_end(&X.out);
    expect(xi_cur_reply, XI.gen, 0);
    if (X.xres_op) xres_pids(xi_now_reply, XI.gen, 0);
    get_prop(X.wmwin, AT(LORD_SEL_XDND), 1, CLIP_MAX / 4, xi_data_reply, XI.gen, (uint32_t)stage);
}

static void xi_notify(const uint8_t *p) {
    if (XI.stage != 1 || !XI.nq) return;
    int r = x11_xdnd_notify(p, X.wmwin, AT(XdndSelection), XI.q[0].atom, AT(LORD_SEL_XDND));
    if (r < 0) {                                                    /* not the answer to our ConvertSelection */
        if (X.debug) fprintf(stderr, "xwm: X drag: a SelectionNotify ignored (not ours)\n");
        return;
    }
    if (!r) {                                                       /* the owner refused that type */
        if (X.debug) fprintf(stderr, "xwm: X drag from 0x%x: its owner refused the conversion%s\n", XI.src, XI.dropped ? "" : " (before its drop)");
        xi_fetch_done(0);
        return;
    }
    XI.stage = 2;
    xi_read(2);
}

/* XdndSelection's owner changed (XFixes). */
static void dnd_owner(uint32_t owner) {
    if (owner == X.wmwin) { XI.owner = 0; return; }
    if (XI.src && !(owner && same_client(owner, XI.owner))) xi_reset(1);   /* another client took it mid-drag */
    XI.owner = owner;
}

/* The XDND messages to our windows: as a source (X.wmwin) and as the proxy target (X.dndwin). */
static void dnd_message(uint32_t win, uint32_t type, const uint32_t d[5]) {
    if (win == X.wmwin) {
        if (type == AT(XdndStatus)) do_status(d);
        else if (type == AT(XdndFinished)) do_finished(d);
        return;
    }
    if (type == AT(XdndEnter)) {
        XdndEnter e;
        if (!XI.out || !XI.owner || !x11_xdnd_parse_enter(d, &e) || !same_client(e.win, XI.owner)) return;
        xi_reset(1);
        XI.src = e.win;
        XI.enter.win = XI.owner;                    /* the one window its data may come from */
        XI.version = e.version;
        XI.gen = ++dnd_gen;
        if (e.more) get_prop(e.win, AT(XdndTypeList), 0, XDND_MAX_TYPES, xi_typelist_reply, XI.gen, 0);
        else xi_name(e.types, e.n);
        return;
    }
    if (!XI.src || d[0] != XI.src) return;
    if (type == AT(XdndPosition)) {
        if (XI.dropped) return;
        if (XI.started) wlx_xdrag_action(act_bits(d[4]) | 1);  /* what it asks, or a copy */
        xi_status();
    } else if (type == AT(XdndLeave)) {
        xi_reset(1);
    } else if (type == AT(XdndDrop) && !XI.dropped) {
        XI.dropped = 1;
        XI.t_drop = time(NULL);
        int r = XI.started ? wlx_xdrag_drop() : 0;   /* 1 dropped on a Wayland window, 2 Files reads it */
        XI.started = 0;
        /* Files may have read the list already: it claims the drop at the release, which reaches lord-server before
         * the app's XdndDrop (the app sends it once X tells it of the release); its answer is the drop's */
        if (XI.result >= 0) xi_finish(XI.result, XI.result_action);
        else if (!r) xi_finish(0, 0);
    }
}

int xwm_is_dnd_icon(const XWin *w) { return w && w->wtype && w->wtype == AT(NET_WM_WINDOW_TYPE_DND); }

void xwm_xdrag_out(int out) {
    if (!X.ready || !X.dndwin || (out && !XI.owner) || out == XI.out) return;
    XI.out = out;
    req(out ? X_MapWindow : X_UnmapWindow, 0);
    xo_u32(&X.out, X.dndwin);
    xo_end(&X.out);
    if (out) {                                      /* above every X window, so the app's drag finds it */
        int32_t v[1] = { X_Above };
        configure(X.dndwin, XCF_StackMode, v, 1);
    }
    flush();
}

void xwm_xdrag_status(int accept, uint32_t action) {
    if (!XI.src || XI.dropped) return;
    accept = accept && action;
    if (accept == XI.accept && action == XI.action) return;
    XI.accept = accept;
    XI.action = accept ? action : 0;
    xi_status();
    flush();
}

void xwm_xdrag_receive(const char *mime, int fd) {
    int i = -1;
    for (int k = 0; XI.src && mime && k < XI.n; k++) if (!strcmp(XI.mimes[k], mime)) i = k;
    if (i < 0 || XI.nq >= DND_FETCHES) { close(fd); return; }
    XI.q[XI.nq++] = (Fetch){ XI.atoms[i], fd };
    xi_fetch_next();
    flush();
}

void xwm_xdrag_finished(int accepted, uint32_t action) {
    if (!XI.src) return;
    if (XI.dropped) { xi_finish(accepted, action); flush(); return; }
    XI.result = accepted;
    XI.result_action = action;
}

/* Drags that take too long: data never written, a drop never finished. */
static void dnd_tick(time_t now) {
    /* pull_end can flush, and a flush that finds the X connection gone runs dnd_stop, which frees every pull: never
     * keep a pointer across it, walk again from the head after each one ended */
    for (;;) {
        Pull *p = pulls;
        while (p && now - p->t0 <= DND_READ_S) p = p->next;
        if (!p) break;
        pull_end(p, 0);
    }
    if (DO.dropped && now - DO.t_drop > DND_FINISH_S) do_end(0, 0);
    if (XI.stage && now - XI.t_fetch > DND_READ_S) xi_fetch_done(0);
    if (XI.src && XI.dropped && now - XI.t_drop > DND_FINISH_S) xi_finish(0, 0);
}

static void dnd_stop(void) {
    int dropped = DO.dropped;
    while (pulls) {
        Pull *p = pulls;
        pulls = p->next;
        if (p->ev) wl_event_source_remove(p->ev);
        close(p->fd);
        free(p->buf);
        free(p);
    }
    xi_reset(1);
    memset(&XI, 0, sizeof XI);
    XI.result = -1;
    memset(&DO, 0, sizeof DO);
    if (dropped) wlx_dnd_finished(0, 0);
}

/* ---- events ---- */

static void on_create(const uint8_t *p) {
    uint32_t parent = x11_get32(p + 4), id = x11_get32(p + 8);
    if (parent != X.su.root || id == X.wmwin || id == X.dndwin) return;
    XWin *w = add_win(id);
    if (!w) return;
    idle_arm();
    w->x = (int16_t)x11_get16(p + 12);
    w->y = (int16_t)x11_get16(p + 14);
    w->w = x11_get16(p + 16);
    w->h = x11_get16(p + 18);
    w->override = p[22] != 0;
    change_attrs(id, XCW_EventMask, XM_PropertyChange | XM_FocusChange);
    read_props(w);
}

static void on_map_request(const uint8_t *p) {
    uint32_t id = x11_get32(p + 8);
    XWin *w = add_win(id);
    if (!w) return;
    if (!w->managed) {
        w->managed = 1;
        w->placed = 0;
        /* Xwayland's surface includes the border, and the surface's size is what comes back as the
         * window's: with a border, each configure would grow the window by twice its width */
        int32_t no_border = 0;
        configure(id, XCF_Border, &no_border, 1);
        uint32_t ext[4] = { 0, 0, 0, 0 };
        change_prop(id, AT(NET_FRAME_EXTENTS), XA_CARDINAL, 32, ext, 4);
        set_wm_state(w, 1);                                 /* NormalState */
        if (!w->map_seq) w->map_seq = ++X.map_ctr;
        stack_top(w);
        restack_layers();                                   /* a new window starts on top of its own layer */
        update_client_list();
        if (w->above || w->below || w->attention || w->modal || w->skip_taskbar || w->skip_pager) { w->state_sig = 0; write_net_state(w); }
    }
    req(X_MapWindow, 0);
    xo_u32(&X.out, id);
    xo_end(&X.out);
}

static void on_unmap(const uint8_t *p) {
    XWin *w = find(x11_get32(p + 8));
    if (!w) return;
    w->viewable = 0;
    detach(w);
    if (w->managed) {                                       /* WithdrawnState */
        w->managed = 0;
        set_wm_state(w, 0);
        update_client_list();
        for (XWin *o = X.wins; o; o = o->next) if (o->transient == w->id) tell_parent(o);   /* its dialogs: no owner shown */
    }
    if (X.focus == w) X.focus = NULL;
}

static void on_configure_request(const uint8_t *p) {
    uint32_t id = x11_get32(p + 8);
    uint16_t mask = x11_get16(p + 26);
    int x = (int16_t)x11_get16(p + 16), y = (int16_t)x11_get16(p + 18), w_ = x11_get16(p + 20), h = x11_get16(p + 22),
        border = x11_get16(p + 24);
    XWin *w = find(id);
    if (!w || !w->managed || w->override || is_popup_type(w->wtype)) {
        /* not one of LordOS's windows (yet): as asked */
        int32_t v[5];
        int n = 0;
        uint16_t m = mask & (XCF_X | XCF_Y | XCF_W | XCF_H | XCF_Border);
        if (m & XCF_X) v[n++] = x;
        if (m & XCF_Y) v[n++] = y;
        if (m & XCF_W) v[n++] = w_;
        if (m & XCF_H) v[n++] = h;
        if (m & XCF_Border) v[n++] = border;
        if (m) configure(id, m, v, n);
        return;
    }
    /* a LordOS window: it may change its size (not while maximized or fullscreen), never its place */
    int nw = (mask & XCF_W) && !w->maximized && !w->fullscreen ? w_ : w->w;
    int nh = (mask & XCF_H) && !w->maximized && !w->fullscreen ? h : w->h;
    if (!w->maximized && !w->fullscreen) x11_size_clamp(&w->hints, &nw, &nh);   /* WM_NORMAL_HINTS minimum and maximum */
    if (nw != w->w || nh != w->h) {
        int32_t v[2] = { nw, nh };
        configure(id, XCF_W | XCF_H, v, 2);
        w->pw = nw;
        w->ph = nh;
    } else {                                                /* ICCCM: a synthetic ConfigureNotify */
        uint8_t ev[32] = { X_ConfigureNotify };
        put32(ev + 4, id);
        put32(ev + 8, id);
        ev[16] = (uint8_t)w->x; ev[17] = (uint8_t)(w->x >> 8);
        ev[18] = (uint8_t)w->y; ev[19] = (uint8_t)(w->y >> 8);
        ev[20] = (uint8_t)w->w; ev[21] = (uint8_t)(w->w >> 8);
        ev[22] = (uint8_t)w->h; ev[23] = (uint8_t)(w->h >> 8);
        req(X_SendEvent, 0);
        xo_u32(&X.out, id); xo_u32(&X.out, XM_StructureNotify);
        xo_bytes(&X.out, ev, 32);
        xo_end(&X.out);
    }
}

static void on_configure_notify(const uint8_t *p) {
    uint32_t ev = x11_get32(p + 4), id = x11_get32(p + 8);
    XWin *w = find(id);
    if (!w || ev != X.su.root) return;
    w->x = (int16_t)x11_get16(p + 16);
    w->y = (int16_t)x11_get16(p + 18);
    w->w = x11_get16(p + 20);
    w->h = x11_get16(p + 22);
    w->override = p[26] != 0;
    if (w->sid && (w->override || is_popup_type(w->wtype))) wlx_popup_moved(w->sid, xws_from_x(w->x, wlx_scale()), xws_from_x(w->y, wlx_scale()));
}

static void on_property(const uint8_t *p) {
    uint32_t id = x11_get32(p + 4), a = x11_get32(p + 8);
    int deleted = p[16] == 1;
    if (id == X.wmwin) {                                    /* the next INCR chunk of a copy */
        for (int k = 0; k < NSEL; k++)
            if (a == sel_prop(k) && !deleted && X.sel[k].stage == 3)
                get_prop(X.wmwin, a, 1, CLIP_MAX / 4, sel_reply, (uint32_t)k, 3);
        if (a == AT(LORD_SEL_XDND) && !deleted && XI.stage == 3)     /* the next chunk of an X app's drag */
            xi_read(3);
        return;
    }
    if (deleted && xfer_step(id, a)) return;                /* a paste in chunks asks for more */
    XWin *w = find(id);
    if (!w) return;
    if (a == AT(NET_WM_ICON)) { get_icon(w); return; }
    for (int i = 0; i < NWATCHED; i++)
        if (watched_atom(i) == a) { get_prop(id, a, 0, 1024, prop_reply, id, a); break; }
}

static void on_client_message(const uint8_t *p) {
    uint32_t id = x11_get32(p + 4), type = x11_get32(p + 8);
    uint32_t d[5];
    for (int i = 0; i < 5; i++) d[i] = x11_get32(p + 12 + 4 * i);
    if (id && (id == X.wmwin || id == X.dndwin)) {          /* XDND: its messages have 32-bit fields */
        if (p[1] == 32) dnd_message(id, type, d);
        return;
    }
    if (type == AT(NET_REQUEST_FRAME_EXTENTS) && id) {    /* before it maps: the frame LordOS's X windows have */
        uint32_t ext[4] = { 0, 0, 0, 0 };                   /* the theme's frame is outside the X window */
        change_prop(id, AT(NET_FRAME_EXTENTS), XA_CARDINAL, 32, ext, 4);
        return;
    }
    XWin *w = find(id);
    if (!w) return;
    if (type == AT(WL_SURFACE_ID)) {
        w->surface_res = d[0];
        try_attach(w);
    } else if (type == AT(WL_SURFACE_SERIAL)) {
        uint64_t serial = (uint64_t)d[1] << 32 | d[0];
        if (serial && !w->sid) { w->serial = serial; try_attach(w); }
    } else if (type == AT(NET_CLOSE_WINDOW)) {             /* a pager or taskbar closes it: as LordOS's close */
        if (w->managed) xwm_close(w);
    } else if (type == AT(NET_ACTIVE_WINDOW)) {
        /* No focus stealing: a request is granted only from a pager (source 2) while the person works in an X app, or
         * from the app whose window has the keyboard (moving between its own windows); any other just asks for
         * attention, like an xdg_activation_v1 request with a token LordOS didn't issue. */
        if (!w->managed || !w->sid || w == X.focus) return;
        int granted = X.focus && ((d[0] == 2) || same_client(X.focus->id, w->id));
        if (!granted && !w->attention) { w->attention = 1; write_net_state(w); }
        wlx_attention(w->sid, granted);
    } else if (type == AT(NET_WM_STATE)) {
        int action = (int)d[0];                             /* 0 remove, 1 add, 2 toggle */
        if (X.debug) fprintf(stderr, "xwm: 0x%x _NET_WM_STATE request %d (atoms %u %u, managed %d, surface %d)\n", w->id, action, d[1], d[2], w->managed, w->sid);
        for (int i = 1; i <= 2; i++) {
            if (d[i] == AT(NET_WM_STATE_FULLSCREEN)) {
                int on = action == 1 || (action == 2 && !w->fullscreen);
                if (w->sid) wlx_request(w->sid, on ? XREQ_FULLSCREEN : XREQ_UNFULLSCREEN, 0);
                else w->want_fs = on;
            } else if (d[i] == AT(NET_WM_STATE_MAXIMIZED_VERT) || (d[i] == AT(NET_WM_STATE_MAXIMIZED_HORZ) && d[1] != AT(NET_WM_STATE_MAXIMIZED_VERT))) {
                int on = action == 1 || (action == 2 && !w->maximized);
                if (w->sid) wlx_request(w->sid, on ? XREQ_MAXIMIZE : XREQ_UNMAXIMIZE, 0);
            } else if (d[i] == AT(NET_WM_STATE_HIDDEN) && action == 1 && w->sid) {
                wlx_request(w->sid, XREQ_MINIMIZE, 0);
            } else if (d[i] && (d[i] == AT(NET_WM_STATE_ABOVE) || d[i] == AT(NET_WM_STATE_BELOW))) {
                /* always on top / kept below: the window's layer. One excludes the other; the theme stacks it
                 * (sdk/desktopmodel.js stackOrder) and X's stacking follows (restack_layers). It never moves the
                 * keyboard: a window going on top is drawn over the one that has it, which keeps it. */
                int *f = d[i] == AT(NET_WM_STATE_ABOVE) ? &w->above : &w->below;
                int on = action == 1 || (action == 2 && !*f);
                if (action > 2 || on == *f) continue;
                *f = on;
                if (on) { if (f == &w->above) w->below = 0; else w->above = 0; }
                if (w->sid) wlx_layer(w->sid, w->above ? 1 : w->below ? -1 : 0);
                if (w->managed) { restack_layers(); update_client_list(); }
            } else if (d[i] && (d[i] == AT(NET_WM_STATE_DEMANDS_ATTENTION) || d[i] == AT(NET_WM_STATE_MODAL) ||
                                d[i] == AT(NET_WM_STATE_SKIP_TASKBAR) || d[i] == AT(NET_WM_STATE_SKIP_PAGER))) {
                int *f = d[i] == AT(NET_WM_STATE_DEMANDS_ATTENTION) ? &w->attention
                       : d[i] == AT(NET_WM_STATE_MODAL) ? &w->modal : d[i] == AT(NET_WM_STATE_SKIP_TASKBAR) ? &w->skip_taskbar : &w->skip_pager;
                int on = action == 1 || (action == 2 && !*f);
                if (action > 2 || on == *f) continue;
                *f = on;
                /* demands attention: the Dock marks it (cleared when it gets the keyboard); modal: it takes its
                 * owner's input; skip taskbar: no Dock entry of its own; skip pager: left out of the Overview and
                 * its desktop miniatures (sdk/overview.jsx). */
                if (f == &w->attention && on) { if (w == X.focus) w->attention = 0; else if (w->sid) wlx_attention(w->sid, 0); }
                if (f == &w->modal) tell_parent(w);
                if (f == &w->skip_taskbar && w->sid) wlx_skip_taskbar(w->sid, on);
                if (f == &w->skip_pager && w->sid) wlx_skip_pager(w->sid, on);
            }
        }
        write_net_state(w);
    } else if (type == AT(NET_WM_MOVERESIZE)) {
        int e = x11_moveresize_edges(d[2]);
        if (w->sid && e) wlx_request(w->sid, e < 0 ? XREQ_MOVE : XREQ_RESIZE, e < 0 ? 0 : e);
    } else if (type == AT(WM_CHANGE_STATE)) {
        if (d[0] == 3 && w->sid) wlx_request(w->sid, XREQ_MINIMIZE, 0);   /* IconicState */
    }
    /* _NET_ACTIVE_WINDOW from an app is ignored: only the user moves the focus (no focus stealing) */
}

static void on_focus_in(const uint8_t *p) {
    uint32_t id = x11_get32(p + 4);
    int mode = p[8];
    if (mode == 1 || mode == 2) return;                     /* grabs */
    XWin *w = find(id);
    if (!w || !w->managed || w == X.focus) return;
    /* an X app moved the keyboard to a window of another X app: back to the one the user chose */
    if (!X.focus || !same_client(w->id, X.focus->id)) set_focus(X.focus && X.focus->input ? X.focus->id : 0);
}

static void handle(const uint8_t *p, size_t n) {
    int type = p[0] & 0x7f;
    if (type == X_Error || type == X_Reply) {
        uint32_t seq = x11_seq_widen(X.seq, x11_get16(p + 2));
        if (type == X_Error && X.debug) fprintf(stderr, "xwm: X error %u (request %u.%u, value 0x%x)\n", p[1], p[10], x11_get16(p + 8), x11_get32(p + 4));
        while (X.pn && (int32_t)(X.pend[X.ph].seq - seq) < 0) {     /* no reply came: its request failed */
            Pend e = X.pend[X.ph];
            X.ph = (X.ph + 1) % NPEND; X.pn--;
            e.fn(NULL, 0, e.a, e.b);
        }
        if (X.pn && X.pend[X.ph].seq == seq) {
            Pend e = X.pend[X.ph];
            X.ph = (X.ph + 1) % NPEND; X.pn--;
            e.fn(type == X_Reply ? p : NULL, type == X_Reply ? n : 0, e.a, e.b);
        }
        return;
    }
    if (X.xfixes_ev && type == X.xfixes_ev) { sel_owner_changed(p); return; }
    switch (type) {
    case X_CreateNotify: on_create(p); break;
    case X_DestroyNotify: { XWin *w = find(x11_get32(p + 8)); if (w) { int m = w->managed; free_win(w); if (m) update_client_list(); idle_arm(); } break; }
    case X_UnmapNotify: on_unmap(p); break;
    case X_MapNotify: { XWin *w = find(x11_get32(p + 8)); if (w) { w->viewable = 1; w->override = p[12] != 0; } break; }
    case X_MapRequest: on_map_request(p); break;
    case X_ConfigureRequest: on_configure_request(p); break;
    case X_ConfigureNotify: on_configure_notify(p); break;
    case X_PropertyNotify: on_property(p); break;
    case X_ClientMessage: on_client_message(p); break;
    case X_FocusIn: on_focus_in(p); break;
    case X_SelectionNotify: sel_notify_event(p); break;
    case X_SelectionRequest: sel_request(p); break;
    case X_SelectionClear: { int k = sel_index(x11_get32(p + 12)); if (k >= 0) X.sel[k].owned = 0; break; }
    default: break;
    }
}

/* ---- stopping when unused ----
 * The window manager is an X client too, so Xwayland's own -terminate never fires. When no X
 * window is left for IDLE_MS, the X-Resource extension tells whether any other client is still
 * connected (one without windows, like a clipboard tool); if none, Xwayland is stopped. */
static void idle_arm(void) { if (X.idle) wl_event_source_timer_update(X.idle, X.wins ? 0 : IDLE_MS); }

static void clients_reply(const uint8_t *r, size_t n, uint32_t a, uint32_t b) {
    (void)a; (void)b;
    if (!r || n < 32 || X.wins) return;
    uint32_t count = x11_get32(r + 8), others = 0;
    for (uint32_t i = 0; i < count && 32 + (size_t)(i + 1) * 8 <= n; i++) {
        uint32_t base = x11_get32(r + 32 + (size_t)i * 8);
        if (base && base != X.su.id_base) others++;             /* not the server, not us */
    }
    if (others) { idle_arm(); return; }
    if (X.debug) fprintf(stderr, "xwm: no X11 app left\n");
    xwl_idle();
}

static int idle_fired(void *data) {
    (void)data;
    if (X.wins || !X.ready) return 0;
    if (!X.xres_op) { xwl_idle(); return 0; }
    req(X.xres_op, 1);                                          /* XResQueryClients */
    xo_end(&X.out);
    expect(clients_reply, 0, 0);
    flush();
    return 0;
}

/* ---- startup ---- */

static void ignore_reply(const uint8_t *r, size_t n, uint32_t a, uint32_t b) { (void)r; (void)n; (void)a; (void)b; }

/* The root window's cursor: LordOS's arrow, through the Render extension (ARGB). */
static void pictfmt_reply(const uint8_t *r, size_t n, uint32_t a, uint32_t b) {
    (void)a; (void)b;
    if (!r || n < 32) return;
    uint32_t nf = x11_get32(r + 8), fmt = 0;
    for (uint32_t i = 0; i < nf && 32 + (size_t)(i + 1) * 28 <= n; i++) {
        const uint8_t *f = r + 32 + (size_t)i * 28;
        if (f[4] == 1 && f[5] == 32 && x11_get16(f + 8) == 16 && x11_get16(f + 12) == 8 && x11_get16(f + 16) == 0 &&
            x11_get16(f + 20) == 24 && x11_get16(f + 22) == 0xff) { fmt = x11_get32(f); break; }
    }
    /* in X pixels: as large as LordOS's own pointer on the densest display */
    const CursorImage *ci = wlx_scale() != 100 ? cursor_image_pct(CUR_DEFAULT, wlx_scale()) : cursor_image(CUR_DEFAULT, 1);
    if (!fmt || !ci || ci->w <= 0 || ci->h <= 0 || ci->w > 128 || ci->h > 128) return;
    uint32_t pix = new_id(), gc = new_id(), pic = new_id(), cur = new_id();
    req(X_CreatePixmap, 32);
    xo_u32(&X.out, pix); xo_u32(&X.out, X.su.root); xo_u16(&X.out, (uint16_t)ci->w); xo_u16(&X.out, (uint16_t)ci->h);
    xo_end(&X.out);
    req(X_CreateGC, 0);
    xo_u32(&X.out, gc); xo_u32(&X.out, pix); xo_u32(&X.out, 0);
    xo_end(&X.out);
    req(X_PutImage, 2);                                     /* ZPixmap */
    xo_u32(&X.out, pix); xo_u32(&X.out, gc); xo_u16(&X.out, (uint16_t)ci->w); xo_u16(&X.out, (uint16_t)ci->h);
    xo_u16(&X.out, 0); xo_u16(&X.out, 0); xo_u8(&X.out, 0); xo_u8(&X.out, 32); xo_pad(&X.out, 2);
    for (int i = 0; i < ci->w * ci->h; i++) xo_u32(&X.out, ci->px[i]);
    xo_end(&X.out);
    req(X.render_op, 4);                                    /* RenderCreatePicture */
    xo_u32(&X.out, pic); xo_u32(&X.out, pix); xo_u32(&X.out, fmt); xo_u32(&X.out, 0);
    xo_end(&X.out);
    req(X.render_op, 27);                                   /* RenderCreateCursor */
    xo_u32(&X.out, cur); xo_u32(&X.out, pic); xo_u16(&X.out, (uint16_t)ci->hx); xo_u16(&X.out, (uint16_t)ci->hy);
    xo_end(&X.out);
    change_attrs(X.su.root, XCW_Cursor, cur);
    req(X.render_op, 7); xo_u32(&X.out, pic); xo_end(&X.out);   /* RenderFreePicture */
    req(X_FreeGC, 0); xo_u32(&X.out, gc); xo_end(&X.out);
    req(X_FreePixmap, 0); xo_u32(&X.out, pix); xo_end(&X.out);
    X.cursor = cur;
    flush();
}

/* ---- XSETTINGS (xsettings.h): what GTK 3 on X11 reads for the theme, the title bar buttons, the font and icons ----
 * The values come from the portal (ui/portal.c, portal_gtk_values, through js_wm.c) and are kept across Xwayland
 * restarts; every change gets a new serial, and GTK, which watches the property, follows it live. */
static struct { char theme[64], buttons[64], font[64], icons[64]; uint32_t serial; int set; } XS;

static void xsettings_publish(void) {
    if (!X.xswin || !XS.set) return;
    XsString v[] = { { "Net/ThemeName", XS.theme }, { "Net/IconThemeName", XS.icons },
                     { "Gtk/DecorationLayout", XS.buttons }, { "Gtk/FontName", XS.font } };
    uint8_t buf[1024];
    size_t n = xsettings_build(buf, sizeof buf, XS.serial, v, (int)(sizeof v / sizeof v[0]));
    if (n) change_prop(X.xswin, AT(XSETTINGS_SETTINGS), AT(XSETTINGS_SETTINGS), 8, buf, (uint32_t)n);
}

void xwm_xsettings(const char *theme, const char *buttons, const char *font, const char *icons) {
    char t[64], b[64], f[64], i[64];
    snprintf(t, sizeof t, "%s", theme ? theme : "");
    snprintf(b, sizeof b, "%s", buttons ? buttons : "");
    snprintf(f, sizeof f, "%s", font ? font : "");
    snprintf(i, sizeof i, "%s", icons ? icons : "");
    if (XS.set && !strcmp(t, XS.theme) && !strcmp(b, XS.buttons) && !strcmp(f, XS.font) && !strcmp(i, XS.icons)) return;
    memcpy(XS.theme, t, sizeof t); memcpy(XS.buttons, b, sizeof b); memcpy(XS.font, f, sizeof f); memcpy(XS.icons, i, sizeof i);
    XS.serial++;
    XS.set = 1;
    if (X.fd >= 0 && X.ready) { xsettings_publish(); flush(); }
}

/* The settings manager: a window of its own owns _XSETTINGS_S0 (screen 0, Xwayland's only one) and holds the
 * property, and a MANAGER message on the root tells the clients already running (the specification's handshake). */
static void xsettings_start(void) {
    uint32_t root = X.su.root;
    X.xswin = new_id();
    req(X_CreateWindow, 0);
    xo_u32(&X.out, X.xswin); xo_u32(&X.out, root);
    xo_u16(&X.out, (uint16_t)-100); xo_u16(&X.out, (uint16_t)-100); xo_u16(&X.out, 1); xo_u16(&X.out, 1);
    xo_u16(&X.out, 0); xo_u16(&X.out, 2);                   /* InputOnly */
    xo_u32(&X.out, 0);
    xo_u32(&X.out, XCW_OverrideRedirect);
    xo_u32(&X.out, 1);
    xo_end(&X.out);
    xsettings_publish();
    set_owner(X.xswin, AT(XSETTINGS_S0));
    uint8_t ev[32] = { X_ClientMessage, 32 };
    put32(ev + 4, root);
    put32(ev + 8, AT(MANAGER));
    put32(ev + 12, 0);                                      /* CurrentTime */
    put32(ev + 16, AT(XSETTINGS_S0));
    put32(ev + 20, X.xswin);
    req(X_SendEvent, 0);
    xo_u32(&X.out, root); xo_u32(&X.out, XM_StructureNotify);
    xo_bytes(&X.out, ev, 32);
    xo_end(&X.out);
}

static void init_done(void) {
    uint32_t root = X.su.root;
    /* the window manager: every top-level window's map and configure requests come to us */
    change_attrs(root, XCW_EventMask, XM_SubstructureRedirect | XM_SubstructureNotify | XM_PropertyChange | XM_FocusChange);
    X.wmwin = new_id();
    req(X_CreateWindow, 0);                                 /* depth CopyFromParent */
    xo_u32(&X.out, X.wmwin); xo_u32(&X.out, root);
    xo_u16(&X.out, (uint16_t)-100); xo_u16(&X.out, (uint16_t)-100); xo_u16(&X.out, 1); xo_u16(&X.out, 1);
    xo_u16(&X.out, 0); xo_u16(&X.out, 2);                   /* InputOnly */
    xo_u32(&X.out, 0);                                      /* visual CopyFromParent */
    xo_u32(&X.out, XCW_OverrideRedirect | XCW_EventMask);
    xo_u32(&X.out, 1); xo_u32(&X.out, XM_PropertyChange);
    xo_end(&X.out);
    change_prop(X.wmwin, AT(NET_SUPPORTING_WM_CHECK), XA_WINDOW, 32, &X.wmwin, 1);
    change_prop(root, AT(NET_SUPPORTING_WM_CHECK), XA_WINDOW, 32, &X.wmwin, 1);
    change_prop(X.wmwin, AT(NET_WM_NAME), AT(UTF8_STRING), 8, "LordOS", 6);
    /* the drop proxy (XDND): mapped above the X windows while an X app's drag is outside them (xwm_xdrag_out) */
    X.dndwin = new_id();
    req(X_CreateWindow, 0);
    xo_u32(&X.out, X.dndwin); xo_u32(&X.out, root);
    xo_u16(&X.out, 0); xo_u16(&X.out, 0); xo_u16(&X.out, 32767); xo_u16(&X.out, 32767);
    xo_u16(&X.out, 0); xo_u16(&X.out, 2);                   /* InputOnly */
    xo_u32(&X.out, 0);
    xo_u32(&X.out, XCW_OverrideRedirect);
    xo_u32(&X.out, 1);
    xo_end(&X.out);
    uint32_t xdnd = XDND_VERSION;
    change_prop(X.dndwin, AT(XdndAware), XA_ATOM, 32, &xdnd, 1);
    uint32_t sup[] = { AT(NET_WM_STATE), AT(NET_WM_STATE_FULLSCREEN), AT(NET_WM_STATE_MAXIMIZED_VERT), AT(NET_WM_STATE_MAXIMIZED_HORZ),
                       AT(NET_WM_STATE_HIDDEN), AT(NET_WM_STATE_FOCUSED), AT(NET_ACTIVE_WINDOW), AT(NET_WM_MOVERESIZE),
                       AT(NET_CLIENT_LIST), AT(NET_SUPPORTING_WM_CHECK), AT(NET_WM_NAME), AT(NET_FRAME_EXTENTS),
                       AT(NET_WM_WINDOW_TYPE), AT(NET_WM_WINDOW_TYPE_NORMAL), AT(NET_WM_WINDOW_TYPE_DIALOG),
                       AT(NET_WM_WINDOW_TYPE_SPLASH), AT(NET_WM_WINDOW_TYPE_MENU), AT(NET_WM_WINDOW_TYPE_POPUP_MENU),
                       AT(NET_WM_WINDOW_TYPE_DROPDOWN_MENU), AT(NET_WM_WINDOW_TYPE_TOOLTIP), AT(NET_WM_WINDOW_TYPE_COMBO),
                       AT(NET_WM_WINDOW_TYPE_NOTIFICATION), AT(NET_WM_WINDOW_TYPE_DND), AT(NET_WM_WINDOW_TYPE_UTILITY),
                       AT(NET_WM_WINDOW_TYPE_TOOLBAR), AT(NET_WM_STATE_DEMANDS_ATTENTION), AT(NET_WM_STATE_MODAL),
                       AT(NET_WM_STATE_SKIP_TASKBAR), AT(NET_WM_STATE_SKIP_PAGER), AT(NET_WM_STATE_ABOVE),
                       AT(NET_WM_STATE_BELOW), AT(NET_CLIENT_LIST_STACKING), AT(NET_WM_PID), AT(NET_WM_ICON),
                       AT(NET_REQUEST_FRAME_EXTENTS), AT(NET_WORKAREA), AT(NET_CLOSE_WINDOW) };
    change_prop(root, AT(NET_SUPPORTED), XA_ATOM, 32, sup, (uint32_t)(sizeof sup / sizeof sup[0]));
    uint32_t none = 0;
    change_prop(root, AT(NET_ACTIVE_WINDOW), XA_WINDOW, 32, &none, 1);
    /* HiDPI: Xft.dpi, read by Xft, Qt, Chromium and Tk when they start (before WM_S0 below lets them in) */
    char res[64];
    size_t nres = xws_resources(wlx_scale(), res, sizeof res);
    if (nres) change_prop(root, XA_RESOURCE_MANAGER, XA_STRING, 8, res, (uint32_t)nres);
    update_client_list();
    X.wa_set = 0;
    update_workarea();
    if (X.xfixes_op) {
        req(X.xfixes_op, 0); xo_u32(&X.out, 5); xo_u32(&X.out, 0); xo_end(&X.out);   /* XFixesQueryVersion */
        expect(ignore_reply, 0, 0);
        for (int k = 0; k < NSEL; k++) {
            req(X.xfixes_op, 2);                            /* XFixesSelectSelectionInput: owner, window, client */
            xo_u32(&X.out, X.wmwin); xo_u32(&X.out, sel_atom(k)); xo_u32(&X.out, 7);
            xo_end(&X.out);
        }
        req(X.xfixes_op, 2);                                /* an X app's drag owns XdndSelection */
        xo_u32(&X.out, X.wmwin); xo_u32(&X.out, AT(XdndSelection)); xo_u32(&X.out, 7);
        xo_end(&X.out);
    } else fprintf(stderr, "xwm: no XFIXES: the clipboard is not shared with X11 apps\n");
    if (X.render_op) {
        req(X.render_op, 0); xo_u32(&X.out, 0); xo_u32(&X.out, 11); xo_end(&X.out);   /* RenderQueryVersion */
        expect(ignore_reply, 0, 0);
        req(X.render_op, 1); xo_end(&X.out);                /* RenderQueryPictFormats */
        expect(pictfmt_reply, 0, 0);
    }
    /* rootless Xwayland gives a wl_surface only to windows the window manager redirected */
    if (X.composite_op) {
        req(X.composite_op, 0); xo_u32(&X.out, 0); xo_u32(&X.out, 4); xo_end(&X.out);   /* CompositeQueryVersion */
        expect(ignore_reply, 0, 0);
        req(X.composite_op, 2);                             /* CompositeRedirectSubwindows, manual */
        xo_u32(&X.out, root); xo_u8(&X.out, 1); xo_pad(&X.out, 3);
        xo_end(&X.out);
    } else fprintf(stderr, "xwm: no Composite extension: X11 windows can't be shown\n");
    xsettings_start();                      /* before WM_S0: the first X app already finds the settings */
    /* owning WM_S0 tells Xwayland the window manager is ready: only then it accepts X apps */
    set_owner(X.wmwin, AT(WM_S0));
    X.ready = 1;
    X.idle = wl_event_loop_add_timer(X.loop, idle_fired, NULL);
    idle_arm();
    fprintf(stderr, "xwm: ready (root 0x%x, %ux%u)\n", root, X.su.width, X.su.height);
}

static void atom_reply(const uint8_t *r, size_t n, uint32_t i, uint32_t b) {
    (void)b;
    if (r && n >= 12 && i < A_COUNT) atom[i] = x11_get32(r + 8);
    if (--X.init_left == 0) init_done();
}

static void ext_reply(const uint8_t *r, size_t n, uint32_t which, uint32_t b) {
    (void)b;
    if (r && n >= 12 && r[8]) {
        if (which == 0) { X.xfixes_op = r[9]; X.xfixes_ev = r[10]; }
        else if (which == 1) X.render_op = r[9];
        else if (which == 2) X.composite_op = r[9];
        else X.xres_op = r[9];
    }
    if (--X.init_left == 0) init_done();
}

static void query_ext(const char *name, uint32_t which) {
    size_t n = strlen(name);
    req(X_QueryExtension, 0);
    xo_u16(&X.out, (uint16_t)n); xo_u16(&X.out, 0);
    xo_bytes(&X.out, name, n);
    xo_end(&X.out);
    expect(ext_reply, which, 0);
    X.init_left++;
}

static void start_init(void) {
    for (int i = 0; i < A_COUNT; i++) {
        size_t n = strlen(atom_names[i]);
        req(X_InternAtom, 0);
        xo_u16(&X.out, (uint16_t)n); xo_u16(&X.out, 0);
        xo_bytes(&X.out, atom_names[i], n);
        xo_end(&X.out);
        expect(atom_reply, (uint32_t)i, 0);
        X.init_left++;
    }
    query_ext("XFIXES", 0);
    query_ext("RENDER", 1);
    query_ext("Composite", 2);
    query_ext("X-Resource", 3);
}

/* ---- the connection ---- */

static int on_fd(int fd, uint32_t mask, void *data) {
    (void)data;
    if (mask & WL_EVENT_WRITABLE) flush();
    if (X.fd < 0) return 0;
    if (mask & WL_EVENT_READABLE) {
        for (;;) {
            if (X.in_cap - X.in_n < 65536) {
                size_t cap = X.in_cap ? X.in_cap * 2 : 131072;
                if (cap > (40u << 20)) { lost("reply too large"); return 0; }
                uint8_t *nb = realloc(X.in, cap);
                if (!nb) { lost("out of memory"); return 0; }
                X.in = nb;
                X.in_cap = cap;
            }
            ssize_t r = recv(fd, X.in + X.in_n, X.in_cap - X.in_n, MSG_DONTWAIT);
            if (r > 0) { X.in_n += (size_t)r; continue; }
            if (r == 0) { lost("Xwayland closed the connection"); return 0; }
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            lost("read failed");
            return 0;
        }
        size_t off = 0;
        if (!X.setup_done) {
            size_t used = 0;
            int ok = x11_parse_setup(X.in, X.in_n, &X.su, &used);
            if (ok < 0) { lost("connection refused"); return 0; }
            if (ok > 0) {
                off = used;
                X.setup_done = 1;
                if (X.su.max_req_bytes < 4096) X.su.max_req_bytes = 4096;
                start_init();
            }
        }
        while (X.setup_done && X.fd >= 0) {
            size_t len = x11_packet_len(X.in + off, X.in_n - off);
            if (!len) break;
            handle(X.in + off, len);
            off += len;
        }
        if (X.fd < 0) return 0;
        memmove(X.in, X.in + off, X.in_n - off);
        X.in_n -= off;
    } else if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
        lost("Xwayland hung up");
        return 0;
    }
    flush();
    return 0;
}

int xwm_start(int fd, struct wl_event_loop *loop) {
    xwm_stop();
    X.debug = getenv("LORD_XWM_DEBUG") != NULL;     /* every window, copy and X error in the session log */
    X.fd = fd;
    X.loop = loop;
    X.ev = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, on_fd, NULL);
    if (!X.ev) { close(fd); X.fd = -1; return -1; }
    uint8_t setup[12];
    x11_setup_request(setup);
    for (int i = 0; i < 12; i++) xo_u8(&X.out, setup[i]);
    flush();
    return 0;
}

/* Re-entered from what it calls (dnd_stop ends a drag in wl.c, free_win unmaps a window, and both may send to X),
 * a failed send used to call lost() → xwm_stop() again from inside itself, freeing the same windows twice. The
 * connection is marked closed first: flush() and lost() do nothing from then on, and a nested call returns. */
void xwm_stop(void) {
    static int stopping;
    if (stopping) return;
    stopping = 1;
    int fd = X.fd;
    X.fd = -1;
    dnd_stop();
    while (X.wins) free_win(X.wins);
    while (X.xfers) xfer_free(X.xfers);
    for (int k = 0; k < NSEL; k++) sel_reset(&X.sel[k]);
    memset(sel_asks, 0, sizeof sel_asks);                   /* their replies never come now */
    sel_ask_n = 0;
    if (X.ev) wl_event_source_remove(X.ev);
    if (X.idle) wl_event_source_remove(X.idle);
    if (fd >= 0) close(fd);
    xo_free(&X.out);
    free(X.in);
    int debug = X.debug;
    memset(&X, 0, sizeof X);
    X.fd = -1;
    X.debug = debug;
    memset(atom, 0, sizeof atom);
    stopping = 0;
}

static void lost(const char *why) {
    if (X.fd < 0) return;
    fprintf(stderr, "xwm: %s\n", why);
    xwm_stop();
    xwl_wm_lost();
}

int xwm_running(void) { return X.fd >= 0 && X.ready; }

/* ---- from the compositor ---- */

void xwm_surface_created(uint32_t res_id) {
    for (XWin *w = X.wins; w; w = w->next) if (w->surface_res == res_id && !w->sid) { try_attach(w); break; }
}

void xwm_surface_gone(XWin *w) {
    if (!w) return;
    for (XWin *o = X.wins; o; o = o->next) if (o == w) { w->sid = 0; w->surface_res = 0; w->serial = 0; return; }
}

void xwm_surface_serial(int sid, uint64_t serial) {
    for (XWin *w = X.wins; w; w = w->next) if (w->serial == serial && !w->sid) { (void)sid; try_attach(w); flush(); break; }
}

/* a dialog, or a utility window (a palette, a toolbox): placed where the app asks and not remembered */
int xwm_is_dialog(const XWin *w) {
    return w->transient || w->wtype == AT(NET_WM_WINDOW_TYPE_DIALOG) || w->wtype == AT(NET_WM_WINDOW_TYPE_UTILITY) ||
           w->wtype == AT(NET_WM_WINDOW_TYPE_TOOLBAR);
}
int xwm_skip_taskbar(const XWin *w) { return w->skip_taskbar; }
int xwm_skip_pager(const XWin *w) { return w->skip_pager; }
int xwm_layer(const XWin *w) { return w->above ? 1 : w->below ? -1 : 0; }

/* The person set the window's layer in LordOS (the window menu's Always on Top, sdk/windows.js wm.setLayer): the
 * property says so, and X's stacking follows. Its own request comes the other way (on_client_message, wlx_layer). */
void xwm_set_layer(XWin *w, int layer) {
    if (!w) return;
    int above = layer > 0, below = layer < 0;
    if (w->above == above && w->below == below) return;
    w->above = above;
    w->below = below;
    if (!X.ready || !w->managed) return;
    restack_layers();
    update_client_list();
    write_net_state(w);
    flush();
}
int xwm_is_fixed(const XWin *w) { return w->hints.min_w > 0 && w->hints.min_w == w->hints.max_w && w->hints.min_h > 0 && w->hints.min_h == w->hints.max_h; }

void xwm_place(XWin *w, int x, int y) {
    if (!X.ready || !w->managed || w->minimized) return;
    x = xws_to_x(x, wlx_scale());
    y = xws_to_x(y, wlx_scale());
    if (w->placed && x == w->px && y == w->py) return;
    int32_t v[2] = { x, y };
    configure(w->id, XCF_X | XCF_Y, v, 2);
    w->px = x;
    w->py = y;
    w->placed = 1;
    flush();
}

int xwm_limits(const XWin *w, int *width, int *height) {
    int pct = wlx_scale(), xw = xws_to_x(*width, pct), xh = xws_to_x(*height, pct), cw = xw, ch = xh;
    x11_size_clamp(&w->hints, &cw, &ch);
    if (cw == xw && ch == xh) return 0;
    *width = xws_from_x(cw, pct);
    *height = xws_from_x(ch, pct);
    return 1;
}

void xwm_resize(XWin *w, int width, int height, int limits) {
    width = xws_to_x(width, wlx_scale());
    height = xws_to_x(height, wlx_scale());
    if (!X.ready || !w->managed || width < 1 || height < 1 || width > 32767 || height > 32767) return;
    /* A frame's size is the theme's, and may be one the window cannot have: a window that asked for more than its
     * maximum before its new WM_NORMAL_HINTS were read is clamped twice, by the hints (prop_changed) and by the work
     * area (sdk/desktopmodel.js ownSizeFrame), and the second came last and undid the first (wl-conformance,
     * icccm.wm_normal_hints max_size: 900x647 for a maximum of 500x400). */
    if (limits) x11_size_clamp(&w->hints, &width, &height);
    if (width == w->pw && height == w->ph && width == w->w && height == w->h) return;
    int32_t v[2] = { width, height };
    configure(w->id, XCF_W | XCF_H, v, 2);
    w->pw = width;
    w->ph = height;
    flush();
}

void xwm_set_state(XWin *w, int maximized, int fullscreen, int minimized) {
    if (!X.ready || !w->managed) return;
    int was_min = w->minimized;
    w->maximized = maximized;
    w->fullscreen = fullscreen;
    w->minimized = minimized;
    if (minimized != was_min) {
        set_wm_state(w, minimized ? 3 : 1);                 /* IconicState / NormalState */
        if (minimized) {                                    /* at the bottom: it never catches the pointer */
            int32_t v[1] = { X_Below };
            configure(w->id, XCF_StackMode, v, 1);
            stack_bottom(w);
        } else w->placed = 0;
        update_client_list();
    }
    write_net_state(w);
    flush();
}

void xwm_focus(XWin *w) {
    if (!X.ready || w == X.focus) { if (X.ready) flush(); return; }
    XWin *old = X.focus;
    X.focus = w;
    if (old) { old->focused = 0; write_net_state(old); }
    uint32_t id = w ? w->id : 0;
    if (w) {
        if (w->input) set_focus(w->id);                    /* ICCCM: passive / locally active */
        else if (!w->take_focus) set_focus(0);             /* no input */
        if (w->take_focus) {
            uint32_t d[5] = { AT(WM_TAKE_FOCUS), 0, 0, 0, 0 };
            client_message(w->id, AT(WM_PROTOCOLS), d);
        }
        int32_t v[1] = { X_Above };
        configure(w->id, XCF_StackMode, v, 1);
        stack_top(w);
        restack_layers();                                   /* raised within its layer: always-on-top ones stay over it */
        update_client_list();
        w->focused = 1;
        w->attention = 0;                                   /* it has the person's attention now */
        write_net_state(w);
    } else set_focus(0);
    change_prop(X.su.root, AT(NET_ACTIVE_WINDOW), XA_WINDOW, 32, &id, 1);
    clip_sync();
    flush();
}

void xwm_close(XWin *w) {
    if (!X.ready) return;
    if (w->del_window) {
        uint32_t d[5] = { AT(WM_DELETE_WINDOW), 0, 0, 0, 0 };
        client_message(w->id, AT(WM_PROTOCOLS), d);
    } else {
        req(X_KillClient, 0);
        xo_u32(&X.out, w->id);
        xo_end(&X.out);
    }
    flush();
}

void xwm_tick(void) {
    if (!X.ready) return;
    clip_sync();
    update_workarea();
    time_t now = time(NULL);
    for (Xfer *t = X.xfers, *nx; t; t = nx) { nx = t->next; if (now - t->t0 > 30) xfer_free(t); }   /* a paste nobody reads */
    dnd_tick(now);
    flush();
}
