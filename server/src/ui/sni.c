/* sni.c — the tray of Linux apps (see sni.h): lord-server owns org.kde.StatusNotifierWatcher on the session bus, the
 * name Qt, KDE, Ayatana's AppIndicator and Chromium register their StatusNotifierItem with, and is its own host. Each
 * item's properties are read with GetAll and read again on its New* signals; the theme draws it next to LordOS's
 * status items (sdk/trayitems.jsx). Its menu is com.canonical.dbusmenu's layout, shown with the SDK's menu.
 *
 * Nothing here waits for an app: every call is sent and its answer handled when it comes, so an app that hangs only
 * loses its own icon or menu. An item leaves when its connection (or the name it registered) leaves the bus, or when
 * its first GetAll fails. What an app sends is bounded and cleaned (ui/snimodel.c); an icon name is looked up in the
 * installed themes (apps_status_icon), never as a path, and IconThemePath is not read. Uses Passwords' own D-Bus
 * client (vault/dbus.c). See docs/WAYLAND.md, "Tray icons". */
#include "sni.h"
#include "snimodel.h"
#include "../apps.h"
#include "../hw/hw.h"
#include "../vault/dbus.h"
#include "../wl/xwm.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WATCHER_NAME  "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH  "/StatusNotifierWatcher"
#define WATCHER_IFACE "org.kde.StatusNotifierWatcher"
#define ITEM_IFACE    "org.kde.StatusNotifierItem"
#define MENU_IFACE    "com.canonical.dbusmenu"
#define PROPS_IFACE   "org.freedesktop.DBus.Properties"
#define MAX_ITEMS     32
#define MAX_PER_APP   4                 /* items one connection may register */
#define MAX_HOSTS     8
#define MAX_CALLS     64                /* calls waiting for an answer; past it the oldest is forgotten */

static DConn conn = { .fd = -1 };
static int up, owned;

typedef struct {
    int id;                             /* ours, > 0; 0 = a free slot */
    char owner[SNI_NAME_MAX];           /* the connection that registered it */
    char dest[SNI_NAME_MAX], path[SNI_NAME_MAX];
    char key[2 * SNI_NAME_MAX];         /* dest + path, as RegisteredStatusNotifierItems lists it */
    char menu[SNI_NAME_MAX];            /* its dbusmenu object, or "" */
    char title[SNI_TEXT_MAX], tooltip[SNI_TEXT_MAX], status[16];
    char icon[PATH_MAX], attn[PATH_MAX];  /* the theme's files for IconName and AttentionIconName, or "" */
    SniPix pix, attn_pix;
    int is_menu, ready;
    unsigned rev;                       /* goes up with every new pixmap */
    uint32_t fetching;                  /* the GetAll on its way */
    int again;                          /* a New* signal came while it was */
    /* the menu: the entries of the last layout that can be clicked, with their keys (snimodel.h), and the layout
     * before it, whose ids a menu on screen may still have */
    int32_t ids[SNI_MENU_ITEMS], old_ids[SNI_MENU_ITEMS];
    uint32_t keys[SNI_MENU_ITEMS], old_keys[SNI_MENU_ITEMS];
    int nids, nold;
    int showing;                        /* its menu is on screen: a new layout from the app is read and sent again */
    unsigned upd, upd_asked;            /* LayoutUpdated signals seen; their count when the last layout was asked */
    uint32_t relaying;                  /* the GetLayout on its way for a menu on screen */
    int relay_again;                    /* the layout changed again while it was */
    uint32_t click_key;                 /* clicking: the entry chosen, waiting for a fresh layout to find its id */
    int clicking;
} Item;

static Item items[MAX_ITEMS];
static int item_seq;
static char hosts[MAX_HOSTS][SNI_NAME_MAX];
static int nhosts;

enum { C_NAME = 1, C_GETALL, C_LAYOUT, C_ACTIVATE, C_RELAYOUT, C_CLICK, C_AM_NAME, C_AM_LAYOUT };
static struct { uint32_t serial; int kind, item; } calls[MAX_CALLS];
static int ncalls;

static Item *item_by_id(int id);

/* ---- app menus: com.canonical.AppMenu.Registrar ----
 * X11 apps that export their menu bar over com.canonical.dbusmenu (Electron, Chromium, Qt, LibreOffice's Qt look, GTK 3
 * with appmenu-gtk-module) register each X window here; its menus go to the theme's menu bar as the "appmenu" event,
 * for the LordOS window of that X window (xwm.c tells which one it is, and when). See docs/WAYLAND.md, "App menus". */
#define REGISTRAR_NAME  "com.canonical.AppMenu.Registrar"
#define REGISTRAR_PATH  "/com/canonical/AppMenu/Registrar"
#define MAX_APPMENUS    64
#define MAX_AM_PER_APP  16              /* windows one connection may register */
#define AM_SUBS         SNI_MENU_ITEMS  /* submenus sent AboutToShow when the menu is first read (VLC has dozens) */
#define AM_SHOWN        4               /* layouts shown lately whose entries a click may still come from */
#define AM_CLICK_TRIES  6               /* layouts a choice waits through for its entry to be there again */

typedef struct {
    uint32_t xid;                       /* the X window; 0 = a free slot */
    int sid;                            /* its LordOS window (wl.c surface), 0 while it has none */
    char dest[SNI_NAME_MAX], path[SNI_NAME_MAX];
    /* the entries that can be clicked, with their keys (snimodel.h): of the last layout read, and of the last layouts
     * sent to the bar. A menu opened in the bar shows one of those, and the app may have replaced its ids since: VS Code
     * builds its menu again, with new ids, as soon as its window loses the keyboard to the bar. */
    int32_t ids[SNI_MENU_ITEMS], shown_ids[AM_SHOWN][SNI_MENU_ITEMS];
    uint32_t keys[SNI_MENU_ITEMS], shown_keys[AM_SHOWN][SNI_MENU_ITEMS];
    int nids, nshown[AM_SHOWN], shown_at;
    unsigned upd, upd_asked;            /* LayoutUpdated signals seen; their count when the layout was asked */
    uint32_t asking;                    /* the GetLayout on its way */
    int ask_again;                      /* the menu changed again while it was */
    int primed;                         /* its submenus were sent AboutToShow */
    uint32_t primed_key;                /* which ones (a hash of their ids) */
    uint32_t click_key;                 /* a choice waiting for a layout that has its entry (the key of it) */
    int clicking;                       /* layouts it still waits through; 0: none waiting */
    char *items;                        /* the last layout as JSON (malloc), sent again when the window comes */
} AppMenu;

static AppMenu appmenus[MAX_APPMENUS];
static int am_owned;

static AppMenu *am_by_xid(uint32_t xid) {
    for (int i = 0; xid && i < MAX_APPMENUS; i++) if (appmenus[i].xid == xid) return &appmenus[i];
    return NULL;
}

static void call_add(uint32_t serial, int kind, int item) {
    if (!serial) return;
    if (ncalls == MAX_CALLS) {
        Item *it = calls[0].kind == C_GETALL ? item_by_id(calls[0].item) : NULL;
        if (it && it->fetching == calls[0].serial) it->fetching = 0;   /* forgotten: the next New* reads it again */
        Item *mi = calls[0].kind == C_RELAYOUT ? item_by_id(calls[0].item) : NULL;
        if (mi && mi->relaying == calls[0].serial) mi->relaying = 0;   /* forgotten: the next LayoutUpdated asks again */
        AppMenu *am = calls[0].kind == C_AM_LAYOUT ? am_by_xid((uint32_t)calls[0].item) : NULL;
        if (am && am->asking == calls[0].serial) am->asking = 0;
        memmove(&calls[0], &calls[1], sizeof calls[0] * (MAX_CALLS - 1));
        ncalls--;
    }
    calls[ncalls].serial = serial;
    calls[ncalls].kind = kind;
    calls[ncalls].item = item;
    ncalls++;
}

static Item *item_by_id(int id) {
    for (int i = 0; id > 0 && i < MAX_ITEMS; i++) if (items[i].id == id) return &items[i];
    return NULL;
}

/* a method call to an item's app; with_reply 0: the app need not answer */
static uint32_t call(const char *dest, const char *path, const char *iface, const char *member, const char *sig, const DBuf *b, int with_reply) {
    DHdr h = { .type = DBUS_CALL, .flags = with_reply ? 0 : DBUS_NO_REPLY, .path = path, .iface = iface, .member = member, .dest = dest, .sig = sig };
    return dbus_send(&conn, &h, b);
}

static void signal_str(const char *member, const char *arg) {
    DBuf b;
    dw_init(&b);
    if (arg) dw_str(&b, arg);
    dbus_signal(&conn, WATCHER_PATH, WATCHER_IFACE, member, arg ? "s" : NULL, &b);
    dw_free(&b);
}

/* ---- what the theme sees ---- */

/* What the bar shows: the attention icon while the app asks for it, the theme's file before the app's pixmap. *file
 * gets the file ("" for none); the pixmap, if that is what shows, is returned. */
static const SniPix *shown(const Item *it, const char **file) {
    int attention = !strcmp(it->status, "NeedsAttention");
    *file = "";
    if (attention && it->attn[0]) { *file = it->attn; return NULL; }
    if (attention && it->attn_pix.rgba) return &it->attn_pix;
    if (it->icon[0]) { *file = it->icon; return NULL; }
    return it->pix.rgba ? &it->pix : NULL;
}

static void item_json(HBuf *b, const Item *it) {
    const char *file;
    const SniPix *px = shown(it, &file);
    hb_printf(b, "{\"id\":%d,\"title\":", it->id);
    hb_str(b, it->title);
    hb_printf(b, ",\"tooltip\":");
    hb_str(b, it->tooltip);
    hb_printf(b, ",\"status\":\"%s\",\"icon\":", it->status);
    hb_str(b, file);
    hb_printf(b, ",\"pix\":%u,\"pw\":%d,\"ph\":%d,\"menu\":%s,\"isMenu\":%s}", px ? it->rev : 0u, px ? px->w : 0, px ? px->h : 0,
              it->menu[0] ? "true" : "false", it->is_menu ? "true" : "false");
}

static void emit_item(const Item *it) {
    HBuf b = { 0 };
    item_json(&b, it);
    char *j = hb_take(&b);
    if (j) hw_emit("sni", j);
    free(j);
}

void sni_list(HBuf *b) {
    hb_printf(b, "[");
    int comma = 0;
    for (int i = 0; i < MAX_ITEMS; i++) {
        if (!items[i].id || !items[i].ready) continue;
        if (comma) hb_printf(b, ",");
        comma = 1;
        item_json(b, &items[i]);
    }
    hb_printf(b, "]");
}

const uint8_t *sni_pixels(int id, int *w, int *h) {
    Item *it = item_by_id(id);
    const char *file;
    const SniPix *px = it && it->ready ? shown(it, &file) : NULL;
    if (!px) return NULL;
    *w = px->w;
    *h = px->h;
    return px->rgba;
}

static void item_drop(Item *it) {
    if (owned) signal_str("StatusNotifierItemUnregistered", it->key);
    if (it->ready) {
        char j[48];
        snprintf(j, sizeof j, "{\"id\":%d}", it->id);
        hw_emit("sni-gone", j);
    }
    sni_pix_free(&it->pix);
    sni_pix_free(&it->attn_pix);
    memset(it, 0, sizeof *it);
}

/* ---- an item's properties ---- */

static void fetch(Item *it) {
    if (it->fetching) { it->again = 1; return; }
    DBuf b;
    dw_init(&b);
    dw_str(&b, ITEM_IFACE);
    it->fetching = call(it->dest, it->path, PROPS_IFACE, "GetAll", "s", &b, 1);
    dw_free(&b);
    call_add(it->fetching, C_GETALL, it->id);
}

/* GetAll's a{sv}: what is not there keeps no old value, as each answer has them all */
static void got_props(Item *it, const DMsg *m) {
    DRd r;
    dr_init(&r, m);
    char title[SNI_TEXT_MAX] = "", id[SNI_TEXT_MAX] = "", tip[SNI_TEXT_MAX] = "", status[16] = "Active";
    char icon_name[SNI_TEXT_MAX] = "", attn_name[SNI_TEXT_MAX] = "", menu[SNI_NAME_MAX] = "";
    SniPix pix = { 0 }, attn = { 0 };
    int is_menu = 0;
    size_t end = dr_arr(&r, 8);
    while (dr_more(&r, end)) {
        dr_struct(&r);
        const char *key = dr_str(&r, NULL), *sig = dr_variant(&r);
        if (r.err) break;
        if (!strcmp(key, "Title") && !strcmp(sig, "s")) sni_text(dr_str(&r, NULL), title, sizeof title, 0);
        else if (!strcmp(key, "Id") && !strcmp(sig, "s")) sni_text(dr_str(&r, NULL), id, sizeof id, 0);
        else if (!strcmp(key, "Status") && !strcmp(sig, "s")) {
            const char *s = dr_str(&r, NULL);
            if (!strcmp(s, "Passive") || !strcmp(s, "NeedsAttention")) snprintf(status, sizeof status, "%s", s);
        } else if (!strcmp(key, "IconName") && !strcmp(sig, "s")) snprintf(icon_name, sizeof icon_name, "%s", dr_str(&r, NULL));
        else if (!strcmp(key, "AttentionIconName") && !strcmp(sig, "s")) snprintf(attn_name, sizeof attn_name, "%s", dr_str(&r, NULL));
        else if (!strcmp(key, "IconPixmap") && !strcmp(sig, "a(iiay)")) { sni_pix_free(&pix); sni_pixmap(&r, &pix); }
        else if (!strcmp(key, "AttentionIconPixmap") && !strcmp(sig, "a(iiay)")) { sni_pix_free(&attn); sni_pixmap(&r, &attn); }
        else if (!strcmp(key, "ToolTip") && !strcmp(sig, "(sa(iiay)ss)")) {
            dr_struct(&r);
            dr_str(&r, NULL);                       /* its icon: not shown */
            dr_skip(&r, "a(iiay)");
            const char *t = dr_str(&r, NULL), *body = dr_str(&r, NULL);
            sni_text(t[0] ? t : body, tip, sizeof tip, 0);
        } else if (!strcmp(key, "Menu") && !strcmp(sig, "o")) {
            const char *p = dr_str(&r, NULL);
            if (strcmp(p, "/") && strlen(p) < sizeof menu) snprintf(menu, sizeof menu, "%s", p);
        } else if (!strcmp(key, "ItemIsMenu") && !strcmp(sig, "b")) is_menu = dr_bool(&r);
        else dr_skip(&r, sig);
    }
    if (r.err) { sni_pix_free(&pix); sni_pix_free(&attn); return; }
    snprintf(it->title, sizeof it->title, "%s", title[0] ? title : id);
    snprintf(it->tooltip, sizeof it->tooltip, "%s", tip);
    snprintf(it->status, sizeof it->status, "%s", status);
    snprintf(it->menu, sizeof it->menu, "%s", menu);
    it->is_menu = is_menu;
    apps_status_icon(icon_name, it->icon, sizeof it->icon);
    apps_status_icon(attn_name, it->attn, sizeof it->attn);
    sni_pix_free(&it->pix);
    sni_pix_free(&it->attn_pix);
    it->pix = pix;
    it->attn_pix = attn;
    it->rev++;
    it->ready = 1;
    emit_item(it);
}

/* ---- the watcher ---- */

static void reply_empty(const DMsg *m) { dbus_reply(&conn, m, NULL, NULL); }

static void register_item(const DMsg *m) {
    DRd r;
    dr_init(&r, m);
    const char *service = dr_str(&r, NULL);
    char dest[SNI_NAME_MAX], path[SNI_NAME_MAX];
    if (r.err || sni_service(service, m->sender, dest, path)) {
        dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "service");
        return;
    }
    char key[2 * SNI_NAME_MAX];
    snprintf(key, sizeof key, "%s%s", dest, path);
    int mine = 0, slot = -1;
    for (int i = 0; i < MAX_ITEMS; i++) {
        if (!items[i].id) { if (slot < 0) slot = i; continue; }
        if (!strcmp(items[i].key, key)) { reply_empty(m); fetch(&items[i]); return; }   /* again: read it again */
        if (!strcmp(items[i].owner, m->sender)) mine++;
    }
    if (slot < 0 || mine >= MAX_PER_APP) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.LimitsExceeded", "too many items"); return; }
    Item *it = &items[slot];
    memset(it, 0, sizeof *it);
    if (++item_seq <= 0) item_seq = 1;
    it->id = item_seq;
    snprintf(it->owner, sizeof it->owner, "%s", m->sender);
    snprintf(it->dest, sizeof it->dest, "%s", dest);
    snprintf(it->path, sizeof it->path, "%s", path);
    snprintf(it->key, sizeof it->key, "%s", key);
    snprintf(it->status, sizeof it->status, "Active");
    reply_empty(m);
    signal_str("StatusNotifierItemRegistered", key);
    fetch(it);
}

static void register_host(const DMsg *m) {
    reply_empty(m);
    for (int i = 0; i < nhosts; i++) if (!strcmp(hosts[i], m->sender)) return;
    if (nhosts == MAX_HOSTS || strlen(m->sender) >= SNI_NAME_MAX) return;
    snprintf(hosts[nhosts++], SNI_NAME_MAX, "%s", m->sender);
    signal_str("StatusNotifierHostRegistered", NULL);
}

static void put_prop(DBuf *b, const char *name) {
    if (!strcmp(name, "RegisteredStatusNotifierItems")) {
        dw_variant(b, "as");
        size_t a = dw_arr_begin(b, 4);
        for (int i = 0; i < MAX_ITEMS; i++) if (items[i].id) dw_str(b, items[i].key);
        dw_arr_end(b, a);
    } else if (!strcmp(name, "IsStatusNotifierHostRegistered")) {
        dw_variant(b, "b");
        dw_bool(b, 1);                              /* lord-server is the host */
    } else {
        dw_variant(b, "i");
        dw_i32(b, 0);                               /* ProtocolVersion */
    }
}

static const char *const props[] = { "RegisteredStatusNotifierItems", "IsStatusNotifierHostRegistered", "ProtocolVersion" };

static void properties(const DMsg *m) {
    DRd r;
    dr_init(&r, m);
    const char *iface = dr_str(&r, NULL);
    if (r.err || (strcmp(iface, WATCHER_IFACE) && iface[0])) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownInterface", "interface"); return; }
    DBuf b;
    dw_init(&b);
    if (!strcmp(m->member, "Get") && m->sig && !strcmp(m->sig, "ss")) {
        const char *name = dr_str(&r, NULL);
        int known = 0;
        for (size_t i = 0; i < sizeof props / sizeof props[0]; i++) known |= !strcmp(name, props[i]);
        if (r.err || !known) dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownProperty", "property");
        else { put_prop(&b, name); dbus_reply(&conn, m, "v", &b); }
    } else if (!strcmp(m->member, "GetAll")) {
        size_t a = dw_arr_begin(&b, 8);
        for (size_t i = 0; i < sizeof props / sizeof props[0]; i++) {
            dw_struct(&b);
            dw_str(&b, props[i]);
            put_prop(&b, props[i]);
        }
        dw_arr_end(&b, a);
        dbus_reply(&conn, m, "a{sv}", &b);
    } else dbus_error(&conn, m, "org.freedesktop.DBus.Error.PropertyReadOnly", "read-only");
    dw_free(&b);
}

static const char introspect_xml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"org.kde.StatusNotifierWatcher\">\n"
    "  <method name=\"RegisterStatusNotifierItem\"><arg type=\"s\" name=\"service\" direction=\"in\"/></method>\n"
    "  <method name=\"RegisterStatusNotifierHost\"><arg type=\"s\" name=\"service\" direction=\"in\"/></method>\n"
    "  <property name=\"RegisteredStatusNotifierItems\" type=\"as\" access=\"read\"/>\n"
    "  <property name=\"IsStatusNotifierHostRegistered\" type=\"b\" access=\"read\"/>\n"
    "  <property name=\"ProtocolVersion\" type=\"i\" access=\"read\"/>\n"
    "  <signal name=\"StatusNotifierItemRegistered\"><arg type=\"s\"/></signal>\n"
    "  <signal name=\"StatusNotifierItemUnregistered\"><arg type=\"s\"/></signal>\n"
    "  <signal name=\"StatusNotifierHostRegistered\"/>\n"
    "  <signal name=\"StatusNotifierHostUnregistered\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Properties\">\n"
    "  <method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"out\"/></method>\n"
    "  <method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Introspectable\"><method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method></interface>\n"
    " <interface name=\"org.freedesktop.DBus.Peer\"><method name=\"Ping\"/></interface>\n"
    "</node>\n";

/* ---- app menus ---- */

static const char registrar_xml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"com.canonical.AppMenu.Registrar\">\n"
    "  <method name=\"RegisterWindow\"><arg type=\"u\" name=\"windowId\" direction=\"in\"/><arg type=\"o\" name=\"menuObjectPath\" direction=\"in\"/></method>\n"
    "  <method name=\"UnregisterWindow\"><arg type=\"u\" name=\"windowId\" direction=\"in\"/></method>\n"
    "  <method name=\"GetMenuForWindow\"><arg type=\"u\" name=\"windowId\" direction=\"in\"/><arg type=\"s\" name=\"service\" direction=\"out\"/><arg type=\"o\" name=\"menuObjectPath\" direction=\"out\"/></method>\n"
    "  <signal name=\"WindowRegistered\"><arg type=\"u\"/><arg type=\"s\"/><arg type=\"o\"/></signal>\n"
    "  <signal name=\"WindowUnregistered\"><arg type=\"u\"/></signal>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Introspectable\"><method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method></interface>\n"
    " <interface name=\"org.freedesktop.DBus.Peer\"><method name=\"Ping\"/></interface>\n"
    "</node>\n";

/* What the theme gets: {"win": its LordOS window, "items": the layout's entries (sni_menu_json)}, or "appmenu-gone" */
static void am_emit(AppMenu *a) {
    if (!a->sid || !a->items) return;
    HBuf b = { 0 };
    hb_printf(&b, "{\"win\":%d,\"xid\":%u,\"items\":%s}", a->sid, a->xid, a->items);
    char *j = hb_take(&b);
    if (j) hw_emit("appmenu", j);
    free(j);
}

static void am_emit_gone(int sid) {
    if (!sid) return;
    char j[48];
    snprintf(j, sizeof j, "{\"win\":%d}", sid);
    hw_emit("appmenu-gone", j);
}

static void am_drop(AppMenu *a, int tell_bus) {
    if (tell_bus && am_owned) {
        DBuf b;
        dw_init(&b);
        dw_u32(&b, a->xid);
        dbus_signal(&conn, REGISTRAR_PATH, REGISTRAR_NAME, "WindowUnregistered", "u", &b);
        dw_free(&b);
    }
    am_emit_gone(a->sid);
    free(a->items);
    memset(a, 0, sizeof *a);
}

static void am_ask(AppMenu *a) {
    if (a->asking) { a->ask_again = 1; return; }
    a->ask_again = 0;
    DBuf b;
    dw_init(&b);
    dw_i32(&b, 0);
    dw_i32(&b, SNI_MENU_DEPTH);
    size_t arr = dw_arr_begin(&b, 4);
    dw_arr_end(&b, arr);
    a->asking = call(a->dest, a->path, MENU_IFACE, "GetLayout", "iias", &b, 1);
    dw_free(&b);
    call_add(a->asking, C_AM_LAYOUT, (int)a->xid);
    a->upd_asked = a->upd;
    dbus_flush(&conn);
}

static void am_event(AppMenu *a, int32_t entry) {
    DBuf b;
    dw_init(&b);
    sni_event_body(&b, entry, 0);
    call(a->dest, a->path, MENU_IFACE, "Event", SNI_EVENT_SIG, &b, 0);
    dw_free(&b);
    dbus_flush(&conn);
}

static void am_got_layout(AppMenu *a, const DMsg *m, int kind) {
    if (kind == C_AM_LAYOUT && a->asking == m->reply_serial) a->asking = 0;
    int ok = m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u(ia{sv}av)");
    HBuf b = { 0 };
    int32_t ids[SNI_MENU_ITEMS], subs[AM_SUBS];
    uint32_t keys[SNI_MENU_ITEMS];
    int n = 0, nsubs = 0;
    if (ok) {
        DRd r;
        dr_init(&r, m);
        dr_u32(&r);                                 /* the layout's revision */
        ok = !sni_menu_json_subs(&r, &b, ids, keys, SNI_MENU_ITEMS, &n, subs, AM_SUBS, &nsubs);
    }
    if (!ok) {
        free(hb_take(&b));
        return;
    }
    memcpy(a->ids, ids, sizeof ids);
    memcpy(a->keys, keys, sizeof keys);
    a->nids = n;
    char *j = hb_take(&b);
    /* a choice made in the bar while the app was building its menu again: sent once the entry is there again */
    if (a->clicking) {
        int32_t e = sni_menu_find(a->ids, a->keys, a->nids, a->click_key);
        if (e >= 0) { a->clicking = 0; am_event(a, e); }
        else if (--a->clicking == 0) fprintf(stderr, "sni: a choice in the menu of X window 0x%x was not found again; not sent\n", a->xid);
    }
    /* Open the root and each submenu once, as Electron and VLC fill theirs on AboutToShow, then read it all again: the
     * first time and whenever the submenus are new ones (Electron builds its whole menu again
     * with new ids when the app changes it, each submenu empty until it is opened). Not again for the same submenus: an
     * app that answers AboutToShow with a LayoutUpdated would loop. */
    uint32_t subs_key = 2166136261u;
    for (int i = 0; i < nsubs; i++) subs_key = (subs_key ^ (uint32_t)subs[i]) * 16777619u;
    if (a->primed && a->primed_key != subs_key) a->primed = 0;
    int priming = !a->primed;
    /* A layout caught half built is not shown: submenus about to be opened (they fill in a moment), or none with an
     * entry in it (Electron's menu between being cleared and filled again). The bar keeps the menus it has, so they
     * don't blink out and back each time the app changes them. */
    int hollow = (priming && a->items) || (nsubs > 0 && n == 0);
    if (j && !hollow && (!a->items || strcmp(a->items, j))) {
        free(a->items);
        a->items = j;
        j = NULL;
        a->shown_at = (a->shown_at + 1) % AM_SHOWN;
        memcpy(a->shown_ids[a->shown_at], a->ids, sizeof a->ids);
        memcpy(a->shown_keys[a->shown_at], a->keys, sizeof a->keys);
        a->nshown[a->shown_at] = a->nids;
        am_emit(a);
    }
    free(j);
    if (priming) {
        a->primed = 1;
        a->primed_key = subs_key;
        for (int i = -1; i < nsubs; i++) {
            DBuf s;
            dw_init(&s);
            dw_i32(&s, i < 0 ? 0 : subs[i]);
            call(a->dest, a->path, MENU_IFACE, "AboutToShow", "i", &s, 0);
            dw_free(&s);
        }
        a->ask_again = 1;
    }
    if (a->ask_again || a->upd != a->upd_asked) am_ask(a);
}

static void am_register(const DMsg *m) {
    DRd r;
    dr_init(&r, m);
    uint32_t xid = dr_u32(&r);
    const char *path = dr_str(&r, NULL);
    if (r.err || !xid || !dbus_path_valid(path) || strlen(path) >= SNI_NAME_MAX || strlen(m->sender) >= SNI_NAME_MAX) {
        dbus_error(&conn, m, "org.freedesktop.DBus.Error.InvalidArgs", "window or path");
        return;
    }
    AppMenu *a = am_by_xid(xid);
    if (a && !strcmp(a->dest, m->sender) && !strcmp(a->path, path)) {   /* again (Electron does at every Show) */
        reply_empty(m);
        if (!a->items) am_ask(a);                   /* Electron registers before it exports the menu: read it now */
        return;
    }
    if (a) am_drop(a, 0);                           /* another menu for that window: the new one */
    int mine = 0, slot = -1;
    for (int i = 0; i < MAX_APPMENUS; i++) {
        if (!appmenus[i].xid) { if (slot < 0) slot = i; continue; }
        if (!strcmp(appmenus[i].dest, m->sender)) mine++;
    }
    if (slot < 0 || mine >= MAX_AM_PER_APP) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.LimitsExceeded", "too many windows"); return; }
    a = &appmenus[slot];
    memset(a, 0, sizeof *a);
    a->xid = xid;
    a->sid = xwm_sid_of(xid);
    snprintf(a->dest, sizeof a->dest, "%s", m->sender);
    snprintf(a->path, sizeof a->path, "%s", path);
    reply_empty(m);
    DBuf b;
    dw_init(&b);
    dw_u32(&b, xid);
    dw_str(&b, m->sender);
    dw_str(&b, path);
    dbus_signal(&conn, REGISTRAR_PATH, REGISTRAR_NAME, "WindowRegistered", "uso", &b);
    dw_free(&b);
    am_ask(a);
}

static void am_method(const DMsg *m) {
    const char *iface = m->iface ? m->iface : "", *mem = m->member;
    if (iface[0] && strcmp(iface, REGISTRAR_NAME)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownInterface", "interface"); return; }
    if (!strcmp(mem, "RegisterWindow") && m->sig && !strcmp(m->sig, "uo") && m->sender) { am_register(m); return; }
    if ((!strcmp(mem, "UnregisterWindow") || !strcmp(mem, "GetMenuForWindow")) && m->sig && !strcmp(m->sig, "u")) {
        DRd r;
        dr_init(&r, m);
        AppMenu *a = am_by_xid(dr_u32(&r));
        if (!strcmp(mem, "UnregisterWindow")) {
            if (a && m->sender && !strcmp(a->dest, m->sender)) am_drop(a, 1);   /* only its own */
            reply_empty(m);
            return;
        }
        if (!a) { dbus_error(&conn, m, "com.canonical.AppMenu.Registrar.WindowNotFound", "no menu for that window"); return; }
        DBuf b;
        dw_init(&b);
        dw_str(&b, a->dest);
        dw_str(&b, a->path);
        dbus_reply(&conn, m, "so", &b);
        dw_free(&b);
        return;
    }
    dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
}

/* The window is on screen now. An app may register it before its menu object is on the bus (Electron does, and the
 * first GetLayout then fails): with no layout yet, it is read again here. */
void sni_appmenu_attached(uint32_t xid, int sid) {
    AppMenu *a = am_by_xid(xid);
    if (!a) return;
    if (!a->items && up) am_ask(a);
    if (a->sid == sid) return;
    if (a->sid) am_emit_gone(a->sid);
    a->sid = sid;
    am_emit(a);
}

void sni_appmenu_detached(int sid) {
    for (int i = 0; sid && i < MAX_APPMENUS; i++)
        if (appmenus[i].xid && appmenus[i].sid == sid) { appmenus[i].sid = 0; am_emit_gone(sid); }
}

void sni_appmenu_list(HBuf *b) {
    hb_printf(b, "[");
    int comma = 0;
    for (int i = 0; i < MAX_APPMENUS; i++) {
        AppMenu *a = &appmenus[i];
        if (!a->xid || !a->sid || !a->items) continue;
        hb_printf(b, "%s{\"win\":%d,\"xid\":%u,\"items\":%s}", comma ? "," : "", a->sid, a->xid, a->items);
        comma = 1;
    }
    hb_printf(b, "]");
}

/* As sni_menu_clicked: the entry is found again by its key when the app built its menu anew since it was shown. */
int sni_appmenu_clicked(uint32_t xid, int32_t entry) {
    AppMenu *a = am_by_xid(xid);
    if (!up || !a) return -1;
    /* the entry is one of the menu the bar shows; its key finds it in the layout read last, where Electron may have
     * given it another id (it builds its whole menu again, with new ids, whenever the app changes it) */
    uint32_t key;
    int found = 0;
    for (int k = 0; k < AM_SHOWN && !found; k++) {       /* the newest first */
        int t = (a->shown_at - k + AM_SHOWN) % AM_SHOWN;
        found = !sni_menu_key(a->shown_ids[t], a->shown_keys[t], a->nshown[t], entry, &key);
    }
    if (!found) return -1;
    int stale = a->upd != a->upd_asked || a->asking;
    int32_t now = stale ? -1 : sni_menu_find(a->ids, a->keys, a->nids, key);
    if (now >= 0) { am_event(a, now); return 0; }
    /* changed since, or caught half built (VS Code builds its menu again as soon as the bar takes the keyboard, its
     * submenus empty until opened): the choice waits for a layout that has that entry again */
    a->clicking = AM_CLICK_TRIES;
    a->click_key = key;
    a->ask_again = 1;
    if (!a->asking) am_ask(a);
    return 0;
}

static void method(const DMsg *m) {
    const char *iface = m->iface ? m->iface : "", *mem = m->member;
    if (!strcmp(mem, "Ping") && (!iface[0] || !strcmp(iface, "org.freedesktop.DBus.Peer"))) { reply_empty(m); return; }
    if (!strcmp(mem, "Introspect")) {
        const char *p = m->path ? m->path : "/", *x;
        if (!strcmp(p, WATCHER_PATH)) x = introspect_xml;
        else if (!strcmp(p, REGISTRAR_PATH)) x = registrar_xml;
        else if (!strcmp(p, "/")) x = am_owned ? "<node><node name=\"StatusNotifierWatcher\"/><node name=\"com\"/></node>" : "<node><node name=\"StatusNotifierWatcher\"/></node>";
        else if (!strcmp(p, "/com")) x = "<node><node name=\"canonical\"/></node>";
        else if (!strcmp(p, "/com/canonical")) x = "<node><node name=\"AppMenu\"/></node>";
        else if (!strcmp(p, "/com/canonical/AppMenu")) x = "<node><node name=\"Registrar\"/></node>";
        else x = "<node/>";
        DBuf b;
        dw_init(&b);
        dw_str(&b, x);
        dbus_reply(&conn, m, "s", &b);
        dw_free(&b);
        return;
    }
    if (m->path && !strcmp(m->path, REGISTRAR_PATH)) { am_method(m); return; }
    if (!m->path || strcmp(m->path, WATCHER_PATH)) { dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
    if (!strcmp(iface, PROPS_IFACE)) { properties(m); return; }
    if ((!iface[0] || !strcmp(iface, WATCHER_IFACE)) && m->sig && !strcmp(m->sig, "s") && m->sender) {
        if (!strcmp(mem, "RegisterStatusNotifierItem")) { register_item(m); return; }
        if (!strcmp(mem, "RegisterStatusNotifierHost")) { register_host(m); return; }
    }
    dbus_error(&conn, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
}

/* ---- answers and signals ---- */

static void open_menu(Item *it);
static uint32_t ask_layout(Item *it, int kind);
static void send_event(Item *it, int32_t entry);

/* The menu read again while it is on screen; one GetLayout at a time */
static void relayout(Item *it) {
    if (!it->showing || !it->menu[0]) return;
    if (it->relaying) { it->relay_again = 1; return; }
    it->relay_again = 0;
    it->relaying = ask_layout(it, C_RELAYOUT);
}

/* GetLayout's answer: C_LAYOUT opens the menu, C_RELAYOUT sends the menu on screen again (the app built it anew,
 * maybe with new ids), C_CLICK finds the entry chosen in the fresh layout and sends its Event. */
static void got_layout(Item *it, const DMsg *m, int kind) {
    if (kind == C_RELAYOUT && it->relaying == m->reply_serial) it->relaying = 0;
    int ok = m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u(ia{sv}av)");
    HBuf b = { 0 };
    int32_t ids[SNI_MENU_ITEMS];
    uint32_t keys[SNI_MENU_ITEMS];
    int n = 0;
    if (ok) {
        DRd r;
        dr_init(&r, m);
        dr_u32(&r);                                 /* the layout's revision */
        hb_printf(&b, "{\"id\":%d,%s\"items\":", it->id, kind == C_RELAYOUT ? "\"update\":true," : "");
        ok = !sni_menu_json(&r, &b, ids, keys, SNI_MENU_ITEMS, &n);
    }
    if (!ok) {
        free(hb_take(&b));
        if (kind == C_LAYOUT) it->nids = it->nold = 0;
        if (kind == C_CLICK) it->clicking = 0;
        return;
    }
    /* this layout is the current one; the one before stays for a menu on screen that still shows its ids */
    memcpy(it->old_ids, it->ids, sizeof ids);
    memcpy(it->old_keys, it->keys, sizeof keys);
    it->nold = it->nids;
    memcpy(it->ids, ids, sizeof ids);
    memcpy(it->keys, keys, sizeof keys);
    it->nids = n;
    hb_printf(&b, "}");
    char *j = hb_take(&b);
    if (kind == C_LAYOUT) it->showing = 1;
    if (kind == C_CLICK) {
        if (it->clicking) {
            it->clicking = 0;
            int32_t e = sni_menu_find(it->ids, it->keys, it->nids, it->click_key);
            if (e >= 0) send_event(it, e);
        }
    } else if (j && it->showing) hw_emit("sni-menu", j);
    free(j);
    if (it->showing && (it->relay_again || it->upd != it->upd_asked)) relayout(it);
}

static void on_reply(const DMsg *m) {
    int k = -1;
    for (int i = 0; i < ncalls && k < 0; i++) if (calls[i].serial == m->reply_serial) k = i;
    if (k < 0) return;
    int kind = calls[k].kind, id = calls[k].item;
    memmove(&calls[k], &calls[k + 1], sizeof calls[0] * (size_t)(ncalls - k - 1));
    ncalls--;
    if (kind == C_NAME) {
        uint32_t res = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u")) { DRd r; dr_init(&r, m); res = dr_u32(&r); if (r.err) res = 0; }
        if (res == 1 || res == 4) {
            owned = 1;
            signal_str("StatusNotifierHostRegistered", NULL);
            fprintf(stderr, "sni: %s on the session bus (tray icons of Linux apps)\n", WATCHER_NAME);
        } else fprintf(stderr, "sni: %s is already served by another program; no tray icons for Linux apps\n", WATCHER_NAME);
        return;
    }
    if (kind == C_AM_NAME) {
        uint32_t res = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "u")) { DRd r; dr_init(&r, m); res = dr_u32(&r); if (r.err) res = 0; }
        am_owned = res == 1 || res == 4;
        if (am_owned) fprintf(stderr, "sni: %s on the session bus (menus of X11 apps in the menu bar)\n", REGISTRAR_NAME);
        else fprintf(stderr, "sni: %s is already served by another program; X11 apps keep their menus in their windows\n", REGISTRAR_NAME);
        return;
    }
    if (kind == C_AM_LAYOUT) {
        AppMenu *a = am_by_xid((uint32_t)id);
        if (a) am_got_layout(a, m, kind);
        return;
    }
    Item *it = item_by_id(id);
    if (!it) return;
    if (kind == C_GETALL) {
        if (it->fetching != m->reply_serial) return;
        it->fetching = 0;
        if (m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "a{sv}")) got_props(it, m);
        else if (!it->ready) { item_drop(it); return; }    /* nothing there: not an item */
        if (it->again) { it->again = 0; fetch(it); }
    } else if (kind == C_LAYOUT || kind == C_RELAYOUT || kind == C_CLICK) {
        got_layout(it, m, kind);
    } else if (kind == C_ACTIVATE && m->type == DBUS_ERROR && it->menu[0]) open_menu(it);   /* no Activate: Ayatana's items */
}

static int is_bus(const DMsg *m) { return m->sender && !strcmp(m->sender, "org.freedesktop.DBus"); }

static void on_signal(const DMsg *m) {
    if (!m->member) return;
    if (is_bus(m) && !strcmp(m->member, "NameOwnerChanged") && m->sig && !strcmp(m->sig, "sss")) {
        DRd r;
        dr_init(&r, m);
        const char *name = dr_str(&r, NULL), *old = dr_str(&r, NULL);
        dr_str(&r, NULL);
        if (r.err || !old[0]) return;
        /* the connection left, or the name it registered went away (or to another program) */
        for (int i = 0; i < MAX_ITEMS; i++)
            if (items[i].id && (!strcmp(items[i].owner, name) || !strcmp(items[i].dest, name))) item_drop(&items[i]);
        for (int i = 0; i < MAX_APPMENUS; i++)
            if (appmenus[i].xid && !strcmp(appmenus[i].dest, name)) am_drop(&appmenus[i], 1);
        for (int i = nhosts; i-- > 0;)
            if (!strcmp(hosts[i], name)) {
                memmove(hosts[i], hosts[i + 1], sizeof hosts[0] * (size_t)(nhosts - i - 1));
                nhosts--;
                if (owned) signal_str("StatusNotifierHostUnregistered", NULL);
            }
        return;
    }
    if (m->sender && m->path && m->iface && !strcmp(m->iface, MENU_IFACE)
        && (!strcmp(m->member, "LayoutUpdated") || !strcmp(m->member, "ItemsPropertiesUpdated"))) {
        /* the app changed its menu: fyne.io/systray's apps build it anew, with new ids, at every change */
        for (int i = 0; i < MAX_ITEMS; i++) {
            Item *it = &items[i];
            if (!it->id || !it->menu[0] || strcmp(it->menu, m->path)) continue;
            if (strcmp(it->owner, m->sender) && strcmp(it->dest, m->sender)) continue;
            it->upd++;
            relayout(it);
        }
        for (int i = 0; i < MAX_APPMENUS; i++) {
            AppMenu *a = &appmenus[i];
            if (!a->xid || strcmp(a->path, m->path) || strcmp(a->dest, m->sender)) continue;
            a->upd++;
            am_ask(a);
        }
        return;
    }
    if (!m->sender || !m->path || !m->iface || strcmp(m->iface, ITEM_IFACE) || strncmp(m->member, "New", 3)) return;
    for (int i = 0; i < MAX_ITEMS; i++)
        if (items[i].id && !strcmp(items[i].owner, m->sender) && !strcmp(items[i].path, m->path)) fetch(&items[i]);
}

static void handle(const DMsg *m) {
    if ((m->type == DBUS_RETURN || m->type == DBUS_ERROR) && m->reply_serial) { on_reply(m); return; }
    if (m->type == DBUS_SIGNAL) { on_signal(m); return; }
    if (m->type == DBUS_CALL && m->member) method(m);
}

/* ---- from the theme ---- */

static uint32_t ask_layout(Item *it, int kind) {
    DBuf b;
    dw_init(&b);
    dw_i32(&b, 0);                                  /* from the root */
    dw_i32(&b, SNI_MENU_DEPTH);
    size_t a = dw_arr_begin(&b, 4);                 /* every property */
    dw_arr_end(&b, a);
    uint32_t s = call(it->dest, it->menu, MENU_IFACE, "GetLayout", "iias", &b, 1);
    dw_free(&b);
    call_add(s, kind, it->id);
    it->upd_asked = it->upd;
    dbus_flush(&conn);
    return s;
}

static void open_menu(Item *it) {
    DBuf b;
    dw_init(&b);
    dw_i32(&b, 0);
    call(it->dest, it->menu, MENU_IFACE, "AboutToShow", "i", &b, 0);   /* the app may fill the menu now; GetLayout comes after */
    dw_free(&b);
    it->relaying = 0;                               /* an app that never answered one doesn't keep its menu frozen */
    it->relay_again = 0;
    ask_layout(it, C_LAYOUT);
}

static void send_event(Item *it, int32_t entry) {
    DBuf b;
    dw_init(&b);
    sni_event_body(&b, entry, 0);
    call(it->dest, it->menu, MENU_IFACE, "Event", SNI_EVENT_SIG, &b, 0);
    dw_free(&b);
    dbus_flush(&conn);
    it->nids = it->nold = 0;                        /* one choice per menu shown */
}

static void send_xy(Item *it, const char *member, int x, int y, int kind) {
    DBuf b;
    dw_init(&b);
    dw_i32(&b, x);
    dw_i32(&b, y);
    uint32_t s = call(it->dest, it->path, ITEM_IFACE, member, "ii", &b, kind != 0);
    dw_free(&b);
    if (kind) call_add(s, kind, it->id);
    dbus_flush(&conn);
}

int sni_activate(int id, int x, int y, int secondary) {
    Item *it = item_by_id(id);
    if (!up || !it || !it->ready) return -1;
    if (it->is_menu && it->menu[0] && !secondary) { open_menu(it); return 0; }
    send_xy(it, secondary ? "SecondaryActivate" : "Activate", x, y, secondary ? 0 : C_ACTIVATE);
    return 0;
}

int sni_menu(int id, int x, int y) {
    Item *it = item_by_id(id);
    if (!up || !it || !it->ready) return -1;
    if (it->menu[0]) { open_menu(it); return 1; }
    send_xy(it, "ContextMenu", x, y, 0);
    return 0;
}

/* The entry chosen is found by its key (its place and label) when the app built its menu again since that menu was
 * shown: in the layout we have, or, when a LayoutUpdated came after it, in a fresh one asked for now. */
int sni_menu_clicked(int id, int32_t entry) {
    Item *it = item_by_id(id);
    if (!up || !it || !it->menu[0]) return -1;
    uint32_t key;
    int current = !sni_menu_key(it->ids, it->keys, it->nids, entry, &key);
    if (!current && sni_menu_key(it->old_ids, it->old_keys, it->nold, entry, &key)) return -1;
    it->showing = 0;
    int stale = it->upd != it->upd_asked;
    if (current && !stale) { send_event(it, entry); return 0; }
    if (!stale) {
        int32_t now = sni_menu_find(it->ids, it->keys, it->nids, key);
        if (now < 0) return -1;
        send_event(it, now);
        return 0;
    }
    it->clicking = 1;
    it->click_key = key;
    ask_layout(it, C_CLICK);
    return 0;
}

void sni_menu_closed(int id) {
    Item *it = item_by_id(id);
    if (it) it->showing = 0;
}

/* ---- the connection ---- */

static void add_match(const char *rule) {
    DBuf b;
    dw_init(&b);
    dw_str(&b, rule);
    call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch", "s", &b, 0);
    dw_free(&b);
}

int sni_start(void) {
    int fd = dbus_connect_session();
    if (fd < 0 || dbus_open(&conn, fd, 1000)) { if (fd >= 0) dbus_close(&conn); conn.fd = -1; return -1; }
    up = 1;
    /* the name is asked for without waiting: the answer comes in sni_dispatch */
    DBuf b;
    dw_init(&b);
    dw_str(&b, WATCHER_NAME);
    dw_u32(&b, 4);                                  /* DBUS_NAME_FLAG_DO_NOT_QUEUE */
    call_add(call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName", "su", &b, 1), C_NAME, 0);
    dw_free(&b);
    dw_init(&b);
    dw_str(&b, REGISTRAR_NAME);
    dw_u32(&b, 4);                                  /* DBUS_NAME_FLAG_DO_NOT_QUEUE */
    call_add(call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName", "su", &b, 1), C_AM_NAME, 0);
    dw_free(&b);
    add_match("type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged'");
    add_match("type='signal',interface='" ITEM_IFACE "'");
    add_match("type='signal',interface='" MENU_IFACE "'");
    return 0;
}

int sni_fd(void) { return up ? conn.fd : -1; }
int sni_wants_write(void) { return up && dbus_pending_out(&conn); }

void sni_dispatch(void) {
    if (!up) return;
    DMsg m;
    int r;
    while ((r = dbus_next(&conn, &m)) == 1) { handle(&m); dbus_msg_free(&m); }
    if (r < 0 || dbus_flush(&conn) < 0) {
        fprintf(stderr, "sni: the session bus went away\n");
        owned = 0;                                  /* nobody to tell */
        am_owned = 0;
        for (int i = 0; i < MAX_ITEMS; i++) if (items[i].id) item_drop(&items[i]);
        for (int i = 0; i < MAX_APPMENUS; i++) if (appmenus[i].xid) am_drop(&appmenus[i], 0);
        dbus_close(&conn);
        conn.fd = -1;
        up = 0;
        ncalls = nhosts = 0;
    }
}
