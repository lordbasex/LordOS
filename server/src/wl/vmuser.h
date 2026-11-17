/* vmuser.h — VMware's clipboard agent for a LordOS guest (vmuser.c; GitHub #76, approved by the maintainer on
 * 2026-11-17 as an optional setting, off by default).
 *
 * With settings.json "vmwareClipboard" true (Settings → Clipboard, shown only in a VMware guest), and only then,
 * lord-server starts /usr/bin/vmware-user-suid-wrapper once (no arguments, a fixed environment) and xwm.c answers
 * CLIPBOARD paste requests from the agent it starts. The setting is read in C from settings.json, never passed
 * as a command from JS; the guest check is DMI's sys_vendor, read in C. See docs/WAYLAND.md, "VMware Tools". */
#ifndef LORD_VMUSER_H
#define LORD_VMUSER_H

#include <stddef.h>

/* After xwl_init(), in a user session (not the login screen, not app mode): reads DMI and settings.json, and
 * starts the agent if everything allows it (vmg_may_start). */
void vmuser_init(void);
void vmuser_stop(void);                 /* stops the agent (the session ends) */

/* lord.settings.save wrote settings.json with this text: "vmwareClipboard" is read again. Turned off, nothing is
 * answered from now on and the agent is stopped; turned on, it is started (if it isn't running). */
void vmuser_settings_saved(const char *json, size_t len);

int vmuser_guest(void);                 /* DMI sys_vendor is "VMware, Inc." */
int vmuser_tools(void);                 /* the wrapper is installed, root's and not writable by others */
int vmuser_enabled(void);               /* the setting, as lord-server read it */
int vmuser_running(void);               /* the agent lord-server started is alive */

/* xwm.c: whether LordOS's CLIPBOARD should be held in X for the agent (the setting on, a guest, the agent alive). */
int vmuser_clip_active(void);
/* xwm.c, right before answering: whether the X client of process pid (X-Resource's) is the agent lord-server
 * started (vmg_requestor_ok, every fact read again now). */
int vmuser_requestor_ok(int pid);

#endif
