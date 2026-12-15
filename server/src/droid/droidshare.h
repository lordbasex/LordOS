/* droidshare.h — files from LordOS to an Android app (S1, S2, S4 and S6 of LordBridge's docs/proto/android-share-dnd.md,
 * approved by the maintainer on 2026-12-07; AGENTS.md "Files between LordOS and Android apps").
 *
 * A drop on an Android window (wl.c: its client came in through the security context whose engine is
 * "lordos.android") or Files' "Share with an Android app" gives a package and a list of paths. lord-server, never
 * Android, copies each file (canonical, regular, O_NOFOLLOW, in the home or the person's mounts, never in
 * fsops_protected; at most DSH_MAX_FILES, DSH_MAX_FILE each, DSH_MAX_DROP in all, twice that free; a file that changes
 * while it is copied refused) into ~/Android/From LordOS/<drop-id>/ under a cleaned name, writes the manifest
 * (.lordos-share: each copy's MIME type from its content) and then runs the one closed verb of the launch path:
 *
 *     /usr/lib/lordos/bin/lord-droid-wm share <package> <drop-id>
 *
 * as the person, a fixed argv, no shell. Only lord-server writes ~/Android/From LordOS (fsops_protected); a drop's
 * folder is removed, without following links and on its own file system only, when its copies are gone (read), after
 * DSH_TTL_S after it was handed over, when the app closes its last window, when Android stops (its last Wayland
 * client left) and when lord-server starts.
 *
 * Everything here but droidshare_job (which runs on an fsasync worker) runs on lord-server's main thread. */
#ifndef LORD_DROIDSHARE_H
#define LORD_DROIDSHARE_H

#include <stddef.h>
#include <stdint.h>

#define DSH_ENGINE      "lordos.android"     /* the security-context engine of Android's Wayland socket (X9) */
#define DSH_APP_PREFIX  "waydroid."          /* an Android app's window: app id "waydroid.<package>" */
#define DSH_PROG        "/usr/lib/lordos/bin/lord-droid-wm"
#define DSH_MAX_FILES   20
#define DSH_MAX_FILE    (2ULL << 30)         /* 2 GiB a file */
#define DSH_MAX_DROP    (4ULL << 30)         /* 4 GiB a drop; twice that must be free */
#define DSH_NAME_MAX    200                  /* bytes of a cleaned name */
#define DSH_PKG_MAX     200                  /* as lord-droid-wm's DW_PKG_MAX */
#define DSH_ID_LEN      32                   /* lowercase hex: 128 random bits */
#define DSH_MIME_MAX    255
#define DSH_TTL_S       3600                 /* a drop handed to its app goes an hour later, read or not */
#define DSH_VERB_MS     30000                /* the verb's time limit */
#define DSH_TARGETS_MAX 64                   /* packages the S6 query may list */
#define DSH_TARGET_MIMES 8                   /* types one S6 query may ask about */
#define DSH_DIR1        "Android"
#define DSH_DIR2        "From LordOS"
#define DSH_MANIFEST    ".lordos-share"

/* why a share did not happen (the SDK words, sdk/androidsharemodel.js) */
enum {
    DSH_OK = 0,
    DSH_E_AGENT,        /* an AI agent's input, the remote desktop's or a test hook's: not the person's own release */
    DSH_E_SOURCE,       /* an isolated or sandboxed app's drag, or an X app's: its files never reach Android */
    DSH_E_NONE,         /* no files in what was dropped */
    DSH_E_COUNT,        /* more than DSH_MAX_FILES */
    DSH_E_FOLDER,       /* a folder (drop files, not folders) or anything that isn't a regular file */
    DSH_E_PLACE,        /* outside the home and the person's mounts, or a protected place, or a link */
    DSH_E_SIZE,         /* a file over DSH_MAX_FILE or a drop over DSH_MAX_DROP */
    DSH_E_SPACE,        /* less than twice the drop free */
    DSH_E_CHANGED,      /* a file changed while it was copied */
    DSH_E_APP,          /* not a package, or not an installed Android app */
    DSH_E_OFF,          /* Android is not running */
    DSH_E_CANT,         /* the app can't receive these files */
    DSH_E_BUSY,         /* another share is being copied */
    DSH_E_FAILED,       /* anything else */
    DSH_E_FIRSTBOOT,    /* (QA Round 9 SH-1) Android's first start: ~/Android isn't shared with it until its next start */
    DSH_E_UNSHARED,     /* Android runs without ~/Android for another reason (lord-droid's shared=off limit|refused|mapfail|lost) */
    DSH_E_COUNT_ALL
};
const char *dsh_why_word(int why);          /* "agent", "source", … ("failed" for anything unknown) */

/* ---- pure checks (tests/droidshare_test.c) ---- */
int dsh_pkg_ok(const char *s);              /* Android's package-name grammar, at most DSH_PKG_MAX bytes */
int dsh_id_ok(const char *s);               /* exactly DSH_ID_LEN lowercase hex digits */
int dsh_id_new(char out[DSH_ID_LEN + 1]);   /* 0, or -1 (no randomness) */
int dsh_mime_ok(const char *s);             /* type/subtype in the manifest's grammar */
int dsh_engine_android(const char *engine); /* 1 for DSH_ENGINE exactly */
/* the package of an Android app's window id ("waydroid.<package>", grammar-checked), 0; -1 for anything else (the whole
 * Android UI's window "Waydroid" included: a drop there has no app to go to) */
int dsh_app_pkg(const char *app_id, char *pkg, size_t n);
/* The name a copy gets: Unicode kept; '/', '\\', control characters (C0, DEL, C1), invalid UTF-8 and the leading dots
 * and spaces removed; cut at DSH_NAME_MAX bytes on a character boundary, keeping the extension when it is short;
 * "file" if nothing is left. Returns its length. */
size_t dsh_clean_name(const char *in, char *out, size_t n);
/* "name (k).ext" for the k-th copy of a name (k >= 2) into out (at most DSH_NAME_MAX bytes); its length */
size_t dsh_numbered(const char *name, int k, char *out, size_t n);
/* LordOS's content sniff: the MIME type from the file's first bytes, then its name's extension, else
 * application/octet-stream */
const char *dsh_sniff(const unsigned char *head, size_t n, const char *name);
/* The drop gate (S1 and S7): person: the release came from this computer's own pointer devices (main.c on_input),
 * agent: an AI agent's input is being delivered or was the last input (hands_agent_owns_input), contained: an isolated,
 * sandboxed or X app's drag, npaths: the paths it carried. DSH_OK or why not. */
int dsh_drop_gate(int person, int agent, int contained, int npaths);
/* The limits of a drop's sizes (each file and the total), and the space (twice the total must be free). */
int dsh_limits(const uint64_t *sizes, int n, uint64_t free_bytes);
/* The S6 query's answer (stdout of `lord-droid-wm share-targets`): header "lordos-share-targets 1", then one package a
 * line; only grammar-checked packages that installed(pkg, ud) accepts, at most DSH_TARGETS_MAX, no repeats. Writes them
 * NUL-separated into out; their count, or -1 for a bad header. */
int dsh_parse_targets(const char *txt, size_t len, int (*installed)(const char *pkg, void *ud), void *ud, char *out, size_t n);
/* (QA Round 9 SH-1) lord-droid's shared= word (its state file, droid_admin.h droida_shared) as a why: DSH_OK for "on",
 * "on readonly" and "" (stopped, or not told: the verb then answers), DSH_E_FIRSTBOOT for "off firstboot" (Android's first
 * boot has no MediaProvider uid to idmap the bind to yet: by design, the next start shares it), DSH_E_UNSHARED for any
 * other word. A drop copied while Android can't see ~/Android only failed later as a generic lstat ENOENT. */
int dsh_shared_why(const char *shared);

/* ---- the folder (main thread, and the worker for one drop) ---- */
/* the home folder lord-server works in (fsops_home(); the tests: a scratch folder) and the verb's program */
void droidshare_init(const char *home, const char *prog);
/* where a share and a query read lord-droid's shared= word before anything is copied or asked (lord-server: the state file
 * while Android runs, js_sys.c; the tests: a fake). NULL: not read (every share goes to the verb). */
void droidshare_set_shared_reader(void (*fn)(char *out, size_t n));
/* 1 when ~/.local/share/applications/waydroid.<pkg>.desktop is there (lord-droid-wm writes one per installed app) */
int  droidshare_installed(const char *pkg, void *ud);
/* Starts a share: checks the package (grammar, installed) and the count, makes a drop-id and runs the copy and the
 * verb on an fsasync worker. The request id (> 0; its answer is JSON through __lordFsReply: { ok: true, pkg, files } or
 * { ok: false, why, pkg }), or -1 with *why set. paths: NUL-separated, n of them. */
int  droidshare_start(const char *pkg, const char *paths, int n, int *why);
/* S6: which installed Android apps take these files: sniffs each (the same checks as a share) and asks
 * `lord-droid-wm share-targets <mime>…` on a worker. A request id; its answer { packages: [...] } or { why }. */
int  droidshare_targets(const char *paths, int n, int *why);
/* Clean-up (S2): every drop folder whose copies are gone, or older than DSH_TTL_S; all: every one (lord-server's start,
 * Android stopped). Drops being copied are left alone. Removed folders. */
int  droidshare_sweep(int all);
/* The app a drop went to closed its last window: its drops go now (handed ones; one being copied stays). Removed. */
int  droidshare_app_closed(const char *pkg);
/* Removes one drop folder under dirfd (the "From LordOS" folder), links never followed, only on dev; 0 or -1 */
int  dsh_remove_drop(int dirfd, const char *id, uint64_t dev);

/* the worker's part, exposed for the tests: copies the drop id's files and writes the manifest (no verb); DSH_OK or why */
int  dsh_copy_drop(const char *id, const char *paths, int n, char *mimes, size_t mn);
/* runs prog with argv (no shell, stdin /dev/null, a minimal environment, DSH_VERB_MS); its exit code (-1 failed to
 * run, -2 timed out); out (if given) gets at most n-1 bytes of its stdout */
int  dsh_run(const char *const *argv, char *out, size_t n, size_t *outlen);
/* the exit code of `lord-droid-wm share` as a why: 0 DSH_OK, 3 DSH_E_OFF, 4 DSH_E_CANT, else DSH_E_FAILED */
int  dsh_verb_why(int code);


/* ---- the other verbs of lord-droid-wm on the person's control socket (decision B, approved 2026-12-08; LordBridge
 * android/launcher/ctlproto.h): every word checked here with the same grammar the root side checks again ---- */
#define DSH_DIM_MIN 64
#define DSH_DIM_MAX 16384
int dsh_locale_ok(const char *s);           /* ll[l][-Scri][-RR|-999] */
int dsh_tz_ok(const char *s);               /* Area[/Place[/Sub]]: letters, digits, _ + -; no dots; at most 64 bytes */
int dsh_setting_ok(const char *kv);         /* locale=, tz=, dark=0|1, accent=<rrggbb> */
int dsh_dim_ok(const char *s);              /* DSH_DIM_MIN..DSH_DIM_MAX, no leading zero */
/* words: "info <pkg>" | "apply-settings <k=v>..." (each key once, 1..4) | "sync" | "resize <pkg> <w> <h>" |
 * "stop <pkg>" (dsh_stop_pkg_ok too), one space between words; pkg must be an installed Android app. 1 when the line
 * is allowed. */
int dsh_verb_ok(const char *words);
/* runs `lord-droid-wm <words>` on an fsasync worker: a request id (its answer { ok: true, code } or { ok: false, why })
 * or -1 with *why (DSH_E_APP for anything dsh_verb_ok refuses, DSH_E_BUSY) */
int droidshare_verb(const char *words, int *why);

/* ---- stopping an app when its last window is closed (approved by the maintainer 2026-12-14; LordBridge ctlproto.h
 * `stop <package>`, `am force-stop`). Android's removeTask leaves an app's services running (VLC's audio), so when the
 * person (or anything going through LordOS's own close, wl_close) closed the last window of an Android app, lord-server
 * asks `lord-droid-wm stop <pkg>` DSH_STOP_DELAY_MS later, but only for an app the person chose in Settings → Android's
 * "Stop when its window closes" (settings.json android.stopOnClose: opt-in, so a messenger's notifications never end
 * by surprise) and that isn't on "Run in the background" (android.background wins). Both lists are the person's own:
 * Settings → Android is person-only for agents and settings.json is protected from lord.fs. Only a window LordOS was
 * asked to close counts (within DSH_CLOSE_ASK_MS): never an app that closed its own window, Android leaving, a launch's
 * splash, or anything once the session is ending (dsh_stop_session_end). ---- */
#define DSH_CLOSE_ASK_MS  10000
#define DSH_STOP_DELAY_MS 1000          /* under the lifecycle's 5 s freeze after the last window */
#define DSH_STOP_SLOTS    8
/* stop's package beyond the grammar (the same as the root side's ctl_stop_pkg_ok): never "android", org.lordos.*,
 * Android's core (com.android.systemui, com.android.launcher3, com.android.phone, com.android.shell) or microG's own
 * (com.google.android.gms, com.android.vending: stopped, every app's push would end) */
int dsh_stop_pkg_ok(const char *pkg);
/* settings.json's text: 1 when android.stopOnClose lists pkg and android.background doesn't, 2 when background lists
 * it (it keeps running), 0 when stopOnClose doesn't (no text, no android, no list), -1 when the text isn't JSON or a
 * list isn't an array (then nothing is stopped) */
int dsh_stop_chosen(const char *json, size_t n, const char *pkg);
/* the person's settings.json read (<home>/.config/lordos/settings.json, no link followed, at most 4 MiB): the same
 * answers, a missing file 0, an unreadable one -1 */
int dsh_stop_chosen_home(const char *pkg);
/* the last window of pkg is gone; closed_ms: when LordOS asked that very window to close (wl_close), 0 never. 1 when a
 * stop was scheduled (that close within DSH_CLOSE_ASK_MS), else 0 */
int  dsh_stop_last_gone(const char *pkg, double now_ms, double closed_ms);
/* a pending stop of pkg dropped (a window of it mapped, or the app was launched again) */
void dsh_stop_cancel(const char *pkg);
/* the session is ending (lord.quit, wl_close_all): pending stops dropped, none scheduled again in this process */
void dsh_stop_session_end(void);
/* the next stop due: 1 and its package copied (taken off the list); else 0 and *wait = ms to the next (-1 none) */
int  dsh_stop_due(double now_ms, char *pkg, size_t n, double *wait);
/* the stop on a worker: the person's choice read there (not chosen, background or unreadable: nothing run, a line in
 * compositor.log says why), then `lord-droid-wm stop
 * <pkg>`; a request id or -1 with *why */
int  droidshare_app_stop(const char *pkg, int *why);

#endif
