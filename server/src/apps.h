/* apps.h — installed Linux apps (.desktop files) and their launcher (see apps.c). */
#ifndef LORD_APPS_H
#define LORD_APPS_H

#include <limits.h>
#include <stddef.h>

typedef struct {
    char id[160];                       /* "org.featherpad.FeatherPad" (.desktop name without the extension) */
    char name[160], generic[160], comment[320], keywords[320], categories[256];
    char name_c[160];                   /* the untranslated Name ("Chromium" next to "Navegador web Chromium") */
    char names[2048];                   /* every Name[xx] of the file, one per line, each once (Hands' open_app finds an
                                         * app by its name in any language the file has: ws170 QA BUG-23); whole names
                                         * only, the rest left out when full */
    char wmclass[160];                  /* StartupWMClass: to recognize its Wayland window */
    char mime[8192];                    /* MimeType: file types it opens ("text/plain;…"; VLC's is 2.4 KB) */
    char icon[PATH_MAX];                /* PNG found, or "" */
    char file[PATH_MAX];                /* the .desktop file */
    char bin[128];                      /* program name from Exec (for the Monitor: process → app) */
    int user;                           /* from ~/.local/share/applications */
    int terminal;                       /* Terminal=true: it runs in a Terminal tab (apps_launch_terminal) */
    int comment_l10n;                   /* (0.8.9.6) the Comment is in the language asked for (Comment[lang]) */
    long long android_version;          /* X-LordOS-Android-Version (lord-droid-wm: Android's versionCode), -1 none */
    signed char android_notify;         /* X-LordOS-Android-Notifications granted 1, denied 0, -1 none (may notify) */
    signed char android_push;           /* X-LordOS-Android-Push yes 1, no 0, -1 none */
} DesktopApp;

/* startwarm.c's thread: reads what apps_list will (the .desktop files, their icons) into the caches; home: $HOME */
void apps_warm(const char *home);
/* Lists the apps visible to LordOS (Type=Application, no NoDisplay/Hidden, OnlyShowIn and
 * NotShowIn, TryExec present). Terminal apps (Terminal=true) are listed with terminal = 1 only if
 * their Exec line's program is also found in the launcher's fixed PATH. lang = "es-AR": translated names.
 * Returns the count; *out is an internal array valid until the next call. */
int apps_list(const char *lang, const DesktopApp **out);
/* one Name[xx] into a DesktopApp.names list (one per line, each once, never cut; tests) */
void apps_add_name(char *list, size_t n, const char *v);

/* The PNG for a tray icon's name (IconName of a StatusNotifierItem): hicolor's status and apps folders, the user's
 * and the system's, at the bar's sizes first, then /usr/share/pixmaps. A name with a '/' or "..", or other characters
 * than [A-Za-z0-9._+-], finds nothing. out = "" when there is none. */
void apps_status_icon(const char *name, char *out, size_t n);

/* Launches the app with that id: only one from the list above, with its Exec line, without arguments
 * from the caller and without a shell. 0 if the process started. A terminal app is refused here. */
int apps_launch(const char *id);
/* Told of every program the launcher started itself (not a Flatpak app, nor one in a view of its own): its pidfd, which it
 * takes over, its desktop id, whether the entry is the system's, the Exec line's program as written and as found. Set by
 * main.c (sec/launchid.h); NULL: nothing is told. */
extern void (*apps_on_launched)(int pidfd, const char *id, int system_entry, const char *argv0, const char *prog);
/* A terminal app (terminal = 1 in the list): nothing is run. Its Exec line is parsed as apps_launch
 * does (field codes removed, no caller arguments, no file) and kept in a one-shot slot
 * (term/termapp.h); token (at least TERMAPP_TOKEN_HEX + 1 bytes) gets the slot's token, which the
 * Terminal passes to lord.term.create({ app }). 0 if stored; -1 for any other app, an app with
 * restrictions (Settings → Privacy: it would run as part of the Terminal, without them), or an argv
 * with a control character. */
int apps_launch_terminal(const char *id, char *token, size_t n);
/* 1 if the listed app with that id is a terminal app. */
int apps_is_terminal(const char *id);
/* Same, but opening a file or folder (see apps.c: only apps with MimeType and paths in the
 * home folder or the user's mounts, as a single argument). */
int apps_launch_with(const char *id, const char *path);
int apps_launch_uri(const char *id, const char *uri);    /* vnc://, rdp://, http(s):// for the app that declares the scheme */
/* Flatpak apps (docs/FLATPAK.md, E1 and E2): only an installed app's id (fpak_id_ok), started by `flatpak run` with a
 * command line built in C, in its root-owned app-lordos-fp-<id>.scope and the launcher's view. With: one real path in
 * the home folder or the user's mounts. 0 started; -1 refused (apps_last_error says why when it can). */
int apps_launch_flatpak(const char *id);
/* Who takes the lord-server end of a Flatpak app's Spawn helper (fpspawner.h): fpspawn_add_view in lord-server. Without
 * one, a Flatpak app starts with no helper (its Spawn calls are refused). */
void apps_set_spawn_hook(void (*hook)(int fd, const char *id));
/* each Flatpak view's lending socket (fplend.h): lord-server's end and the app id; the hook owns the fd */
void apps_set_lend_hook(void (*hook)(int fd, const char *id));
/* "Open with" through a lent copy (fplent.h): a file under the home whose folder is read-only in the app's view goes to
 * the app as a copy in ~/.var/app/<id>/lordos-lent/<token>/, put back atomically by lord-server; the app starts once
 * the copy is made (off the main thread). Without hooks (tests,
 * launch-cli) the file is opened as before. */
typedef struct {
    /* handle >= 0 (done is called once, on the main thread, when the copy is ready or not), or < 0 */
    int (*prepare)(const char *id, const char *app, const char *orig, void (*done)(int h, const char *copy, void *ud), void *ud);
    void (*started)(int h);
    void (*abort)(int h);
} AppsLentHooks;
void apps_set_lent_hooks(const AppsLentHooks *h);
int apps_launch_flatpak_with(const char *id, const char *path);
int apps_flatpak_installed(const char *id);
/* What is installed under that id, the one that would start: "<user|system>/<arch>/<branch>@<origin>". 0, or -1. */
int apps_flatpak_ref(const char *id, char *out, size_t n);
/* A number that is another one once the installed programs, Flatpak's included, were seen to change (as the lists above are asked for). */
unsigned apps_changes(void);
/* Files' "Open with" sheet (fpfolders.h): 0 no lent copy, 1 a copy and its folder (in folder) may be allowed, 2 a copy and
 * the folder can't be, -1 refused */
int apps_flatpak_open_folder(const char *id, const char *path, char *folder, size_t n);
/* The installed Flatpak apps (id = the Flatpak id) from their exported .desktop files: name, comment, categories,
 * MIME types, StartupWMClass and icon only. Returns the count; *out is valid until the next call. */
int apps_flatpak_list(const char *lang, const DesktopApp **out);
/* lord-server --launch-view: the launcher's child re-executed (apps.c): reads the restricted app's view from fd 3,
 * builds it, applies Landlock and execs the app. Only the launcher starts it; returns only on failure (126/127). */
int apps_launch_view_main(void);
#define APPS_URI_WEB_MAX 3000                                /* an http(s) address at most (the others: 300) */
/* The app that opens files of a MIME type, as apps_launch_with(id = "") picks it: out gets its desktop
 * id ("firefox-esr.desktop", or the user's "lordos-<app>.desktop"). Order: [Default Applications] of
 * the mimeapps.list files (the user's first, then the system's: /etc/xdg,
 * /usr/local/share/applications, /usr/share/applications, then defaults.list), then their [Added
 * Associations], then the installed apps whose MimeType declares the type, in mimeinfo.cache order
 * (~/.local/share/applications, then /usr/share/applications) and then by desktop id. Only apps this
 * launcher lists and can open a file with count; [Removed Associations] are honoured.
 * Returns APPS_DEFAULT_USER (the user's own [Default Applications] choice: "explicit"),
 * APPS_DEFAULT_LISTED (a system default or an added association: "automatic") or
 * APPS_DEFAULT_DECLARED (the first installed app that declares the type: "automatic"), or 0 if no
 * app opens it; n must be at least 160 (DESKTOP_ID_MAX in hw/mimeapps.h). */
#define APPS_DEFAULT_USER 1
#define APPS_DEFAULT_LISTED 2
#define APPS_DEFAULT_DECLARED 3
int apps_default_for(const char *mime, char *out, size_t n);
/* Desktop actions ("Actions=" + "[Desktop Action <name>]", e.g. a browser's "New Private Window"):
 * only those listed in Actions=, with a [A-Za-z0-9-] name, a Name and an Exec line. */
#define APPS_MAX_ACTIONS 16
#define APPS_ACTION_NAME_MAX 64
typedef struct {
    char name[APPS_ACTION_NAME_MAX];    /* the action's identifier */
    char label[160];                    /* its Name, translated for lang */
} AppAction;
/* Lists the desktop actions of the listed app with that id (up to max). Returns the count. */
int apps_actions(const char *id, const char *lang, AppAction *out, int max);
/* Launches one of them: the same launcher as apps_launch (same id rules, scope, restrictions, no
 * shell, no caller arguments), with that action's Exec line instead of the main one. The action
 * must be listed by apps_actions. 0 if the process started. */
int apps_launch_action(const char *id, const char *action);
/* The Name of the listed app whose .desktop entry runs this program, only to show it (the keyboard shortcuts
 * prompt and Settings, wl/kbinhibit.h): an entry counts only if its Exec line's program, found and resolved as
 * the launcher would, is exe (a resolved path); or, with flatpak_id, if it is "flatpak run" for that app id. hint
 * (a window's app_id, or NULL) only says which entries to look at first. out = "" if none runs it. */
void apps_name_of_program(const char *exe, const char *flatpak_id, const char *hint, char *out, size_t n);
/* Does a window with this app_id (xdg_toplevel.set_app_id, or an X11 WM_CLASS) name the listed app with this desktop
 * id, as the shell matches them: the id itself, its StartupWMClass, or the last part of a reverse-DNS id, ignoring
 * case. 1 or 0. What the app chose, never an identity: wl.c takes it only beside a launch LordOS made a moment ago
 * (xact_take_launch). */
int apps_window_names(const char *desktop_id, const char *app_id);
/* The .desktop file of a listed system app (from /usr/share/applications, never the user's
 * ~/.local/share/applications: those are no package's), as the system sees it (without the test root),
 * for lord.pkg.ownerOfApp (which package brought it). The id is validated and looked up as the launcher
 * does; the caller never gives a path. 0 if found. */
int apps_system_file(const char *id, char *out, size_t n);
/* The program that system entry starts: its Exec line's, found and resolved as the launcher would. 0, or -1. */
int apps_system_program(const char *id, char *out, size_t n);
/* lord.apps.launchProfile (approved by the maintainer 2026-11-24): a Chromium-family browser of apps.c's fixed table,
 * from its system .desktop only, with one argv element "--profile-directory=<profile>" built here; profile must
 * pass apps_profile_name_ok and be a key of profile.info_cache in that browser's own Local State (no link, a regular
 * file of at most 1 MiB, sec/json.c). 0 if the process started. */
int apps_launch_profile(const char *id, const char *profile);
/* "Default" or "Profile N" (1 to 9999, no leading zero): 1 or 0 */
int apps_profile_name_ok(const char *profile);
/* Why the last apps_launch/apps_launch_with refused, as an error code ("" = no specific reason). */
const char *apps_last_error(void);
/* 1, and apps_last_error says so, when nothing can open a window here any more: the compositor's socket is gone with the
 * runtime folder, which systemd-logind removes when the account's last sign-in elsewhere (SSH, su, a text console) ends */
int apps_session_gone(void);

#endif
