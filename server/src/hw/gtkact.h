/* gtkact.h — (0.8.10; while settings.gtkAppMenus is on, approved by the maintainer on 2026-12-06: AGENTS.md) activates
 * one of a GTK app's own application actions from LordOS's menu bar (hw/gtkmenu.h has the closed table and the rules).
 * Its own connection to the session bus, our own client (vault/dbus.c), opened on first use, every call asynchronous:
 *
 *   GetNameOwner(<app id>) → the unique name; GetConnectionUnixProcessID(<unique name>) → must be the pid of the
 *   window's Wayland client; org.gtk.Actions.Describe(<action>) to that unique name → (bgav), which must say enabled
 *   and an empty parameter type (an action that wants a parameter would get none: GLib's assertion, and GNOME Web
 *   makes criticals fatal); then org.gtk.Actions.Activate(<action>, [], {}) to that unique name (never to the
 *   well-known name, which could change hands in between; a unique name is never given to another connection), at the
 *   app's GApplication path, with no reply asked.
 *
 * Only the bus's own replies count for its two questions (sender org.freedesktop.DBus) and only the app's unique
 * name's for Describe, each a method return with the expected signature; a call unanswered within GTKACT_CALL_MS is
 * forgotten. Before Describe and again before Activate the window is looked at (wl_gtkmenu_window): still there, same
 * pid, same app id, its connecting process still alive (a pid reused in between is not it). At most GTKACT_MAX_PENDING
 * asked at once and GTKACT_PER_SEC started a second; a session bus that can't be reached is not tried again for
 * GTKACT_RETRY_MS (the connection's handshake blocks). */
#ifndef LORD_HW_GTKACT_H
#define LORD_HW_GTKACT_H

#include <stddef.h>

#define GTKACT_MAX_PENDING 8
#define GTKACT_PER_SEC     4
#define GTKACT_CALL_MS     2000
#define GTKACT_RETRY_MS    10000

int  gtkact_start(void);                 /* 0 if connected to the session bus (gtkact_activate connects on first use) */
int  gtkact_fd(void);
int  gtkact_wants_write(void);
void gtkact_dispatch(void);
void gtkact_tick(void);
/* id: the window (lord-server's surface id, from the shell); its pid and app id are lord-server's (wl_gtkmenu_window),
 * never the caller's. action: a name from GTKMENU_ACTIONS for that app id, without "app.".
 * 0 asked, -1 refused (no such window or not one that may, not in the table, no bus, too many in flight or too fast). */
int  gtkact_activate(int id, const char *action);

/* what was done with the last calls, for build/gtkact-test and the log: GTKACT_R_* */
enum { GTKACT_R_NONE = 0, GTKACT_R_SENT, GTKACT_R_NO_OWNER, GTKACT_R_OTHER_PID, GTKACT_R_WINDOW_GONE, GTKACT_R_BAD_REPLY,
       GTKACT_R_NEEDS_PARAM, GTKACT_R_DISABLED };
int  gtkact_last_result(void);

/* lord-server's wl.c (build/gtkact-test has its own): the window's client pid and app id, 0 if it may not have one */
int  wl_gtkmenu_window(int id, char *app, size_t n);

#endif
