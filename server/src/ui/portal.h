/* portal.h — our own org.freedesktop.portal.Settings, FileChooser, OpenURI, Inhibit, GlobalShortcuts, ScreenCast and
 * Screenshot, and org.freedesktop.ScreenSaver, on the session bus (see portal.c). */
#ifndef LORD_PORTAL_H
#define LORD_PORTAL_H

#include <stddef.h>
#include <stdint.h>
#include "../cast/cast.h"

int  portal_start(void);                /* after dropping privileges; 0 if it owns the name */
int  portal_fd(void);                   /* for poll; -1 if absent */
int  portal_wants_write(void);          /* there are unsent messages (POLLOUT) */
void portal_dispatch(void);
void portal_tick(void);                 /* the main loop, after portal_dispatch: requests that wait to know who asks */
double portal_timeout(void);            /* ms until portal_tick has work, -1 none */
/* The answer to a file dialog: n paths, or 0 if it was cancelled. */
void portal_file_chosen(int id, const char *const *paths, int n);
/* The shell's answer to an OpenURI request (lord.portal.opened): 0 opened, 1 cancelled, 2 refused. */
void portal_open_done(int id, int code);
/* Right before the shell opens what request id named (lord.portal.still): 1 when a local file is still the
 * one checked when the app asked (or it is a web address), 0 otherwise. */
int  portal_open_still(int id);
/* An OpenURI or FileManager1 caller (pid) counts as the app in front (fp, wl_focus_pid) when it is lord-open (the same
 * file as portal_lord_open_path), in no app scope (who "" from appid_of_pid) and no sandbox, and fp is its parent or
 * grandparent… (at most 4 steps, this user's processes), never lord-server or one of its ancestors; all of it read
 * while pidfd (the bus's ProcessFD of pid) still names pid (portal_pidfd_is), and never without one. 1 or 0. */
int  portal_started_by_front(unsigned pid, int pidfd, int fp, const char *who);
extern const char *portal_lord_open_path;
/* An app holds idle or sleep off (Inhibit portal, ScreenSaver.Inhibit): counts as wl_idle_inhibited. */
int  portal_inhibited(void);
/* A key before anything else gets it (js_key): 1 when it is an app's global shortcut and went to that app
 * (Activated on press, Deactivated on release; repeats taken), so nothing else may have it. letter:
 * keygrab_letter; mods: KG_* (wl/keygrab.h). */
int  portal_shortcut_key(int code, int value, char letter, unsigned mods);
/* While the shell records a new combination (the sheet, Settings) no global shortcut fires. */
void portal_shortcuts_pause(int on);
/* The person's answer to session id's sheet (lord.portal.shortcutsChosen): n shortcut ids with a trigger
 * each ("" unassigned), or n < 0 cancelled. A trigger LordOS keeps or someone else has is left unassigned. */
void portal_shortcuts_chosen(int id, const char *const *ids, const char *const *triggers, int n);
/* Every kept decision as JSON, [{app, id, description, trigger}] (malloc, or NULL) */
char *portal_shortcuts_list(void);
/* What a trigger would be for app's (or session's) shortcut id: the formatted form in out, why LordOS
 * keeps it (GS_* of gshort.h) in kept and who else has it in owner. 0, or -1 when it is not a trigger. */
int  portal_shortcut_check(const char *trigger, int session, const char *app, const char *id, char *out, size_t n,
                           int *kept, char *owner, size_t on);
/* Settings: app's shortcut id gets trigger ("" leaves it unassigned). 0, or -1 when refused. */
int  portal_shortcut_set(const char *app, const char *id, const char *trigger);
/* Settings: every decision for app forgotten, its live sessions unbound. How many there were. */
int  portal_shortcuts_forget(const char *app);
/* ScreenCast. From the shell: the person's picks in the chooser (n = 0: Cancel), the indicator on screen, its Stop, and a
 * picture of a source for the chooser while it is up (a media id, 0 none). */
void portal_cast_chosen(int id, const CastSource *src, int n);
/* The answer to the first question about a program ("first" in the event): kept; allow lets the same request go on to the
 * chooser, deny ends it. portal_cast_perm: app's "screen" permission changed in Settings: a refused one stops sharing now. */
int  portal_cast_allow(int id, int allow);     /* 1, or 0 when the answer couldn't be saved (it holds until the session ends) */
void portal_cast_perm(const char *app);
/* main.c's: 1 and its connector when this session is on exactly one display and nobody but the person at the computer has it: no
 * viewer, no share, and the last click or key was neither a viewer's nor an AI agent's */
int  portal_cast_alone(uint32_t *display);
void portal_cast_shown(int id);
void portal_cast_stop(int id);
int  portal_cast_thumb(int id, const CastSource *src);
/* From cast.c: the streams are there, they couldn't be made, a running session ended (the source went, the helper
 * failed, a lock), and the app's restricted connection (fd, or -1; the portal closes it). */
void portal_cast_streams(int id, const CastStreamInfo *info, int n);
void portal_cast_failed(int id);
void portal_cast_lost(int id);
void portal_cast_remote(int id, uint32_t req, int fd);
/* Every share ended (cast_end_all: a lock, a user switch, the shell going): every restore token is revoked. */
void portal_cast_tokens_drop(void);
/* The session is locked, switched away from or off the display (1; every restore token revoked, none honoured until it
 * is back), or the person is at it again (0) (remote/mirror.c). */
void portal_cast_away(int away);
int  portal_session_away(void);     /* the session is locked, switched away or not on the display (portal_cast_away) */
/* Screenshot and PickColor (org.freedesktop.portal.Screenshot; approved by the maintainer 2026-11-22), through the same
 * chooser and indicator as ScreenCast. From the shell: the person's pick for request id (src NULL: Cancel), with area
 * (x, y, w, h in logical px, or NULL for the whole source) and the file to write in the home folder (a new one); the
 * point picked for a color (src NULL: Cancel). */
void portal_shot_chosen(int id, const CastSource *src, const int *area, const char *path);
void portal_color_chosen(int id, const CastSource *src, int x, int y);
/* portalshot.c: the picture written (0: later portal_shot_saved) and the color under a point (0, rgb 0..1) */
int  portal_shot_capture(int tag, const CastSource *src, const int *area, const char *path);
int  portal_shot_pixel(const CastSource *src, int x, int y, double rgb[3]);
/* the picture of request tag is in place at path (ok), or couldn't be made */
void portal_shot_saved(int tag, int ok, const char *path);
/* org.freedesktop.portal.Notification (Flatpak apps): their notifications' ids in lord.notifyd are PNOTE_BASE and up;
 * the shell's "closed" and "action" for those come here (js_hw.c). key: "default" or a button's index "0".."2" */
#define PNOTE_BASE 0x40000000u
void portal_note_closed(uint32_t nid);
void portal_note_action(uint32_t nid, const char *key);
/* a notification button's target (approved 2026-11-28): well-formed UTF-8 without control characters, at most
 * 256 bytes; 1 when it is one (used by the parser; exported for build/portal-cast-test) */
int portal_note_target_ok(const char *s, size_t n);
/* 1 when pidfd is a pidfd of the live (or not yet reaped) process pid, from the kernel (/proc/self/fdinfo's "Pid:"):
 * every OpenURI and FileManager1 caller is checked by its pid and then held to this, so a pid reused meanwhile is never
 * trusted (exported for build/portal-open-test) */
int portal_pidfd_is(int pidfd, unsigned pid);
/* From JS (lord.portal.set): mode, accent (0..1), GNOME accent name, GTK button order and the look of the style's
 * window buttons ("round" or "flat", gtktheme.h; anything else or NULL is round). */
void portal_set(int dark, const double rgb[3], const char *accent_name, const char *button_layout, const char *button_style);
/* What portal_set gave GTK (the GTK 3 theme, the title bar buttons, the interface font, the icon theme), for the
 * X window manager's XSETTINGS (wl/xwm.c): GTK 3 on X11 reads only those. Static strings of portal.c. */
void portal_gtk_values(const char **theme, const char **button_layout, const char **font, const char **icons);

#endif
