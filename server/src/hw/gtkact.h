/* gtkact.h — (prototype, 0.8.10; off unless settings.gtkAppMenus, pending the maintainer's approval) activates one
 * of a GTK app's own application actions from LordOS's menu bar (hw/gtkmenu.h has the closed table and the rules).
 * Its own connection to the session bus, our own client (vault/dbus.c), every call asynchronous:
 *
 *   GetNameOwner(<app id>) → the unique name; GetConnectionUnixProcessID(<unique name>) → must be the pid of the
 *   window's Wayland client; then org.gtk.Actions.Activate(<action>, [], {}) to that unique name (never to the
 *   well-known name, which could change hands in between), at the app's GApplication path, with no reply asked.
 *
 * Only the bus's own replies count for the two questions; a call unanswered within GTKACT_CALL_MS is forgotten. */
#ifndef LORD_HW_GTKACT_H
#define LORD_HW_GTKACT_H

#define GTKACT_MAX_PENDING 8
#define GTKACT_CALL_MS     2000

int  gtkact_start(void);                 /* 0 if connected to the session bus (gtkact_activate connects on first use) */
int  gtkact_fd(void);
int  gtkact_wants_write(void);
void gtkact_dispatch(void);
void gtkact_tick(void);
/* pid: the window's Wayland client (from lord-server, never from JS); app: that window's app id; action: without
 * "app.". 0 asked, -1 refused (not in the table, no bus, too many in flight). */
int  gtkact_activate(int pid, const char *app, const char *action);

#endif
