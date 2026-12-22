/* asjobs.h — the Store's Android section's jobs in lord-server (see astore.h for the folder and the rules; ui/js_androidstore.c
 * is the JavaScript side). Two worker threads: one for refreshes, catalog loads, installs and removals (one at a time), one
 * for icons and screenshots, so a 2 GiB download never holds up a picture. Nothing here blocks the caller.
 *
 * Refresh, per repository that is on (the order of LordOS-bridge store/src/store.c refresh_repo):
 *   entry.jar (≤ 1 MiB) through lord-fetch FQ_FDROID → lord-fdroid --entry <pinned key> (signature, entry.json) → its N
 *   line checked (fdline_parse, the pinned key) → the replay rule against the floor and the state (android.replay) → the
 *   floor raised → index-v2.json fetched with the entry's size as its cap unless the cached one already has the entry's
 *   size and SHA-256 → size and SHA-256 checked (android.hash) → lord-fdroid <key> <lang> over the pair → every line
 *   checked again (as_catalog_add) with its E line naming the key, the entry's timestamp and index → kept.
 * Install (after the caller's gates): the APK (the catalog's path, size and SHA-256 only) into apk/.<pkg>_<code>.part →
 *   size and SHA-256 through lord-server's own descriptor after lord-fetch has exited (android.hash) → lord-fdroid --apk on
 *   another descriptor: package and versionCode must be the V line's, and its signer the P line's (the one Android 16
 *   verifies) or one of its verified lineage's (android.apkMismatch) → renamed (no replace)
 *   to apk/<pkg>_<code>.apk → waits for Android to run with its launcher up (≤ 180 s, android.notRunning; at once when
 *   it stopped, see ASJ_GONE_S) → the admin
 *   helper's android-app-install <pkg> <code> <size> <sha256> (sent from the main thread) → on OK android.installed the
 *   Store's record → the APK file removed in every case.
 * Remove: waits for Android likewise → android-app-remove <pkg> → on OK android.removed the record deleted. */
#ifndef LORD_DROIDSTORE_ASJOBS_H
#define LORD_DROIDSTORE_ASJOBS_H

#include "astore.h"
#include "acomm.h"
#include "../fetch/acget.h"

#include <stddef.h>
#include <stdint.h>

#define ASJ_WAIT_ANDROID_S 180
/* the wait ends early with android.notRunning: Android seen running and then stopped for ASJ_GONE_S (the person stopped
 * it, or it failed), or never seen running ASJ_START_GRACE_S after the wait began (it isn't starting); ws237 e2e: a job
 * waited the full 180 s after the person stopped Android, then the card went back to Install without a word */
#define ASJ_GONE_S 3
#define ASJ_START_GRACE_S 60
#define ASJ_ERR_MAX 40
#define ASJ_ASSET_WORKERS 4                 /* icons and screenshots fetched at a time (each its own lord-fetch) */

typedef struct {
    const char *home;                       /* the person's home folder */
    const char *fetch_bin, *fdroid_bin;     /* lord-fetch, lord-fdroid (next to lord-server) */
    const char *(*lang)(void);              /* the session's language for the catalog's texts ("en" when empty) */
    int (*android_ready)(void);             /* 1 when the person's Android runs, not frozen, its launcher up */
    int (*android_running)(void);           /* 1 while it runs (frozen too) or NULL: then only android_ready counts */
    /* main thread only: sends an admin action (admin.h admin_send) → its id, or -1 */
    int (*admin_send)(const char *action, const char *arg, size_t len);
    const uint8_t *release_key;             /* the "Comerciales" list's key (32 bytes: codesig_release_key); NULL: no list */
} AsjCfg;

/* 0 ok. Leftovers of an earlier session (tmp/, apk/) are removed. Safe to call once. */
int asj_init(const AsjCfg *cfg);
int asj_inited(void);

enum { ASJ_REFRESH = 1, ASJ_ASSET = 2, ASJ_INSTALL = 3, ASJ_REMOVE = 4, ASJ_LOAD = 5, ASJ_MICROG = 6 };
/* "Comerciales" (acomm.h): the refresh also fetches the signed list (lord-fetch FQ_ACOMM, lordos.org) and checks it (the
 * release key, the format, the sequence); asj_refresh_ex(1) then asks each installed app's vendor for its latest version
 * (the rule's steps, or a fixed URL's headers). Install with code 0 (the latest): the rule's steps → the download URL built
 * from the entry → the APK (≤ max_size; one github.com redirect to the release asset hosts for a "github" entry) → its
 * SHA-256 through lord-server's own descriptor → lord-fdroid --apk-verify → ac_decide (package, signer pinned or a
 * verified rotation extending the list's lineage from a current certificate, floor, no downgrade, minSdk, ABI, revoked)
 * with the file's size and times unchanged since the hash → apk/<pkg>_<code>.apk → the unchanged android-app-install. */

/* the catalog is loaded from the cached line index (no network) if it isn't yet or the language changed: a job id, 0 none */
int asj_ensure_loaded(void);
/* job id > 0 (the one already queued or running, if any) or 0 */
int asj_refresh(void);
/* the same; updates: also ask the vendors whether the apps installed from the "Comerciales" list have a newer version (only
 * on the person's Refresh or when Store → Updates opens, never in the background: one request per app) */
int asj_refresh_ex(int updates);
/* the person's switch; 0 ok. The catalog is read again from the cache. */
int asj_set_repo(int repo, int on);
/* kind 0 icon, 1 phone screenshot n; job id or 0 with err */
int asj_asset(int repo, const char *pkg, int kind, int n, char err[ASJ_ERR_MAX]);
/* the checks that don't need the person's input (the caller did those): job id or 0 with err (android.unknownApp,
 * android.incompatible, android.tooBig, android.busy, android.helperMissing) */
int asj_install(int repo, const char *pkg, long long code, char err[ASJ_ERR_MAX]);
/* job id or 0 with err (android.removeRefused, android.notInstalled, android.busy); launcher_has: the launcher lists it */
int asj_remove(const char *pkg, int launcher_has, char err[ASJ_ERR_MAX]);
/* microG's switch (LordOS-bridge docs/proto/microg-eval.md, X10+/M2): on → microG's repository fetched and its two packages
 * installed; off → those the Store installed from it removed. The job's id, or 0 (err: android.busy, ...) */
int asj_microg(int on, char err[ASJ_ERR_MAX]);         /* on: 1, off: 0, update: 2 (only what is older; "uptodate") */

/* ---- the main thread ---- */
int  asj_wake_fd(void);                     /* readable when asj_poll has something to do */
void asj_poll(void);                        /* sends the admin requests the workers asked for */
/* an admin answer: 1 when it was one of ours (never passed on to JavaScript) */
int  asj_admin_reply(int id, const char *kind, const char *text);

/* ---- reading (under the lock: asj_lock … asj_unlock) ---- */
void asj_lock(void);
void asj_unlock(void);
const AsCatalog *asj_catalog(void);
typedef struct { int on; long long updated; int apps; int expired; char error[ASJ_ERR_MAX]; } AsjRepo;
void asj_repo(int repo, AsjRepo *out);
int asj_installed(AsInst *out, int max);
/* the person's Android was removed: the Store's record (installed.tsv) of what it had goes too. Nothing while a job that
 * writes it runs. 1 when there was something to forget */
int asj_forget_installed(void);
/* the verified "Comerciales" list in use (NULL: none, or the origin is off) */
const AcList *asj_comm_list(void);
/* what the Store knows about one of its entries: an update is there (an installed app), the last check's version (the
 * rule's first capture, '' unknown or a fixed entry), and the installed file's SHA-256 and host ('' when not installed
 * from the list) */
void asj_comm_info(const char *pkg, int *update, char latest[AC_CAPTURE_MAX + 1], char sha[65], char host[254]);

typedef struct {
    int job, kind, repo, state;             /* state 0 progress, 1 done, -1 failed */
    char pkg[AS_PKG_MAX + 1], phase[12], file[512], error[ASJ_ERR_MAX];
    int pct;                                /* -1 none */
} AsjEvent;
int asj_take(AsjEvent *out, int max);

/* ---- tests ---- */
/* instead of lord-fetch: the body of (repo, what, path) into wfd, at most max bytes; 0 ok, else an error code */
typedef int (*AsjFetchFn)(int repo, int what, const char *path, uint64_t max, int wfd);
void asj_set_fetch(AsjFetchFn fn);
/* instead of lord-fetch for FQ_ACOMM: answers r (the body into wfd for list, sig and apk) → 0 with res, 1 a redirect
 * (res->location), -1 with err (an android.* code) */
typedef int (*AsjAcommFn)(const AcgReq *r, int wfd, AcgResult *res, char err[ASJ_ERR_MAX]);
void asj_set_acomm(AsjAcommFn fn);
/* another repository key instead of the pinned one (the fixtures' own) */
void asj_set_fingerprint(int repo, const char *fp);
/* ASJ_START_GRACE_S instead (seconds, 0 the default), so a test needn't wait a minute */
void asj_set_start_grace(int s);
/* waits (at most ms) until no job is queued or running; 0 when idle */
int asj_wait_idle(int ms);
/* forgets everything (after asj_wait_idle) */
void asj_reset(void);

#endif
