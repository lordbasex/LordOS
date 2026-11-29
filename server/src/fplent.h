/* fplent.h — "Open with" for a Flatpak app through a lent copy (docs/FLATPAK.md, "The lent folder for Open with";
 * AGENTS.md, Flatpak entries; approved by the maintainer 2026-11-28 for 0.8.9.6.3).
 *
 * Why: a Flatpak app's home is read-only in its view (home_ro) but for its own ~/.var/app/<id>, the person's folders of
 * user-dirs.dirs and the opened file. A file opened from any other folder could be written in place only, and apps that
 * save by writing a temporary file next to it and renaming it over it (LibreOffice: also its ".~lock.<name>#" file)
 * opened it read-only. Bind-mounting the file alone breaks that rename too (EBUSY on a mount point). So, as Flatpak's
 * document portal does, the app gets a COPY in a folder of its own, and LordOS puts the app's version back:
 *
 *   - lord-server makes ~/.var/app/<id>/lordos-lent/<token>/<name> (each step opened with no link on the way, owned by
 *     the person; the token is 128 random bits) and copies the original there; the app is started with that path and
 *     never sees the original's folder or its siblings.
 *   - the copy's folder is watched (inotify). Shortly after the app writes or renames over the copy's name (FPLENT_SETTLE_MS
 *     after the last such event), and once more when the app exits, the copy is put back ATOMICALLY: a new file in the
 *     original's folder (opened again with no link on the way, the policy checked again), written, fsync'd, given the
 *     original's mode and group, and exchanged with the original in one rename (RENAME_EXCHANGE; the old one is
 *     unlinked only if it is the very file that was lent). Nothing but that one name is ever written there.
 *   - the original changed meanwhile (another inode, size or modification time), or is gone: both are kept. The app's
 *     version is saved next to it as "<name> (from <App>)<.ext>" (the template comes from the desktop's language,
 *     fplent_set_label), never over another file, and the person is told (event "flatpak-lent", state "conflict").
 *     Later saves go to that file.
 *   - the app has exited when its root-owned app-lordos-fp-<id>.scope is empty (the cgroup's cgroup.events says
 *     "populated 0", watched with inotify): every instance of the app (LibreOffice's second launch hands the file to the
 *     first instance and exits) is in that scope. Never process names.
 *   - then the lent folder (the copy, lock files, temporary files the app left) is removed. A copy that could not be
 *     put back stays, with its record, and is offered for recovery (fplent_pending_json): also at the next login when
 *     lord-server stopped before the app did.
 *   - records live in ~/.local/share/lordos/lent/<token> (fsops_protected: no app writes them; Flatpak apps never see
 *     ~/.local/share/lordos). A record never decides more than the checks above allow: the original's path is checked
 *     again (canonical, apps_grant_ok, not protected, not hidden) before anything is written.
 *   - refused (the app opens the file as before, read-only for such apps, and the person is told why): a file on a
 *     network or cloud mount (NFS, SMB, FUSE such as rclone, 9p…: the put-back couldn't be atomic there), one larger than
 *     FPLENT_COPY_MAX, one the person doesn't own or with more than one name.
 *
 * Everything here runs with lord-server's own user rights; no new privilege. No file is copied, written, fsync'd,
 * renamed or removed on lord-server's main (compositor) thread: that is one worker thread's (a job queue; results come
 * back through an eventfd in fplent_fd and are applied by fplent_dispatch). The main thread only opens, stats and
 * decides; the inotify and cgroup watches stay on it. */
#ifndef LORD_FPLENT_H
#define LORD_FPLENT_H

#include <stddef.h>

#define FPLENT_MAX 32                           /* lent copies at once (active and kept for recovery) */
#define FPLENT_COPY_MAX (256ull << 20)          /* bytes: larger files are opened as before */
#define FPLENT_SETTLE_MS 1500.0                 /* quiet time after the app's last write before it is put back */
#define FPLENT_WAIT_MS 60000.0                  /* the app's scope must have had a process by then */
#define FPLENT_DIR "lordos-lent"                /* in ~/.var/app/<id> */
#define FPLENT_LABEL_MAX 96

/* lord-server (hw.c): the "flatpak-lent" event to the desktop ({ state, app, name, … }, sdk/flatpaklent.js) */
typedef void (*FplentEmit)(const char *kind, const char *json);
void fplent_on_event(FplentEmit fn);

/* home: the real home; records: the records' folder (made 0700 when missing); cgroup_base: the folder holding the app
 * scopes (the parent of lord-server's own cgroup), or NULL when there are none (no exit detection: a copy is then put
 * back on every save and removed at the next start). Reads the records left by an earlier run (recovery). 0 or -1. */
int fplent_init(const char *home, const char *records, const char *cgroup_base);
/* lord-server: fplent_init from $HOME, ~/.local/share/lordos/lent and cgroup_self() */
int fplent_start(void);

/* The template of a kept version's name: "{name}" and "{app}" exactly once each, printable, no '/' (sdk/flatpaklent.js
 * sets it from t()). 0 or -1. */
int fplent_set_label(const char *tmpl);

/* The launcher (apps.c): lend a copy of orig (canonical, real, a regular file under the home) to app id (app: its name,
 * for the kept version's name). The copy is made in the worker; done(h, copy, ud) is called on the main thread once it
 * is ready (copy: the path the app must be given), or done(-1, NULL, ud) when it couldn't be made (open the file as
 * before). Returns a handle >= 0 (done is called exactly once, maybe already); FPLENT_REFUSED when it may not be lent and
 * the app must open the file as before (the person was told why); -1 on any other refusal (the same fallback, logged);
 * done is never called then. An active lend of the same file to the same app is reused (same copy, done at once). */
#define FPLENT_REFUSED (-2)
int fplent_prepare(const char *id, const char *app, const char *orig, void (*done)(int h, const char *copy, void *ud), void *ud);
void fplent_started(int h);                     /* the app was launched: watch the copy and the scope */
void fplent_abort(int h);                       /* it wasn't: the copy and its record go */

/* the main loop (hw.c) */
int fplent_fd(void);                            /* an epoll fd (the inotify watches and the worker's results), or -1 */
void fplent_dispatch(void);
double fplent_timeout(double now_ms);           /* ms until fplent_tick has work, or -1 */
void fplent_tick(double now_ms);

/* the copies that couldn't be put back (and those of an earlier run): [{ token, app, name, folder }] */
int fplent_pending_json(char *out, size_t n);
/* both queued (0) or refused (-1); a failure comes later as the event's "recover-failed" or "discard-failed" */
int fplent_recover(const char *token);          /* put it back (same rules, a kept version when it changed) */
int fplent_discard(const char *token);          /* the copy to the Trash, the record gone */

/* tests */
int fplent_flush(void);                         /* everything noted put back now, waiting for it; the number put back */
int fplent_idle(int timeout_ms);                /* until the worker has nothing left (results applied); 0, or -1 */
int fplent_state(int h);                        /* FPLENT_S_* */
enum { FPLENT_S_FREE, FPLENT_S_ACTIVE, FPLENT_S_KEPT, FPLENT_S_COPYING };
extern unsigned fplent_test_delay_ms;           /* the worker sleeps this long per MB it copies (a slow disk) */
void fplent_reset(void);                        /* forget everything in memory (as a stopped lord-server) */

/* Policy hook, apps.c's (lord-server); tests replace it. */
int apps_grant_ok(const char *path);

#endif
