/* droid_admin.h — Android's closed actions in the admin helper (LordOS-bridge docs/ANDROID.md §2, §6, §7 and
 * docs/PHASES.md A1, hooks X1, X3 and X5 (X2 and X11 removed in 0.8.10.3); the lifecycle's freeze; approved by the maintainer on 2026-12-07;
 * AGENTS.md "Android (stage A1)"). The person's uid always comes from the session (AdminReq), never from an argument;
 * every program and folder is fixed here; arguments are closed words checked on this side.
 *
 *   android-binder               X1   modprobe binder_linux devices=binder,hwbinder,vndbinder and the fixed list
 *                                     ip6_tables ip6table_filter ip6table_mangle ip6table_raw dummy; the three binder
 *                                     nodes must then be character devices, and stay root 0600           admin
 *   android-start [gpu=renderD<n>]  X3, X28  loads X1's modules if needed, then
 *                                     /usr/lib/lordos/bin/lord-droid start --multiwin [--gpu renderD<n>] [--mic] <the
 *                                     session's uid>; --mic only from root's saved choice (android-mic), never from
 *                                     the argument (mic=on is refused since 2026-12-21, Claude Security F1);
 *                                     a running but frozen Android is thawed instead                      anyone, fork
 *   android-mic on|off           X28  the person's microphone choice for Android, saved like microG's: on writes root's
 *                                     DROIDA_VAR/.<uid>.mic ("1\n", 0640, the person's group), off removes it, whether
 *                                     Android runs or not; then lord-droid mic-on|mic-off <uid> on a running Android.
 *                                     android-remove and the account sweep clear it (person-only: lord.admin.request
 *                                     is refused to an AI agent's input)                                 anyone, fork
 *   android-adb off | on\n<password>   Debugging (adb), approved 2026-12-25 (docs/ANDROID-ADB.md): lord-droid adb-on|adb-off
 *                                     <uid> on this person's running Android. on: only with the login password of the
 *                                     person who asks, checked here (users_verify_requester); an account without one can't.
 *                                     Never saved: every start and stop of Android turns it off (lord-droid). Sent for
 *                                     JavaScript only by lord.android.adbOn/adbOff (adminjs.h)           anyone, fork
 *   android-camera lend|return   X19  lord-droid camera <uid> lend|return on a running Android: the person's own
 *                                     "LordOS Android" v4l2loopback device (never a real camera) goes into, or out of,
 *                                     their container; lord-droid keeps the root lease. Nothing is saved: the choice is
 *                                     the camera permission of "android" (perms.c), and lord-server writes the device
 *                                     (media/mdroidcam.c). Person-only like the rest                       anyone, fork
 *   android-microg on|off        M7   the person's microG choice (LordOS-bridge docs/proto/microg-eval.md): on writes
 *                                     root's DROIDA_VAR/.<uid>.microg ("1\n", 0640, the person's group), off removes it; android-start
 *                                     reads it itself and passes --microg (lord-droid then writes ro.lordos.microg=1,
 *                                     the image's spoofing gate, M1); takes effect at the next start; android-remove
 *                                     clears it first. Never an argument of android-start  (person-only)    anyone, fork
 *   android-volume on|off        the person's choice that the folders Android apps save in are ~/Android's (lord-droid
 *                                     --volume; on by default): off writes root's DROIDA_VAR/.<uid>.volume-off ("1\n",
 *                                     0640, the person's group), on removes it; android-start reads it itself, for the
 *                                     next start. Moves and deletes no file. android-remove keeps it (it isn't Android's
 *                                     data); the account sweep clears it once the data is gone. Never an argument of android-start (person-only)  anyone, fork
 *   android-stop                 X3   thaws, then lord-droid stop <uid>                                   anyone, fork
 *   android-freeze on|off        lifecycle: <unit>/android/cgroup.freeze 1|0 (Android's own cgroup; off  anyone, fork
 *                                     also thaws a unit an earlier LordOS froze whole)
 *   android-remove data|all      X5   stops the person's Android, deletes /var/lib/lordos/android/<uid> (links never
 *                                     followed, that file system only); "all" is an administrator's and is refused
 *                                     while another person's Android runs; the images stay: they are the
 *                                     lordos-android-image package's, removed with pkg-remove   data: anyone; all: admin, fork
 *
 * The images, /var/lib/lordos/android/images/{system,vendor}.img, are the lordos-android-image package's files,
 * installed and upgraded by the package engine and dpkg (docs/ANDROID-IMAGE-PACKAGE.md); android-image-install (X2) and
 * android-image-get (X11) were removed in 0.8.10.3.
 *
 * The person's Android is stopped when the session's helper ends (logout, lord-server gone) and when a new helper
 * starts and finds one left by a session that crashed (droid_session_sweep). */
#ifndef LORD_DROID_ADMIN_H
#define LORD_DROID_ADMIN_H

#include "../admin.h"
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef DROIDA_TEST                                         /* tests/droid_admin_test.c: fakes in a throwaway folder */
#define DROIDA_PROG      "build/droida/bin/lord-droid"
#define DROIDA_MODPROBE  "build/droida/bin/modprobe"
#define DROIDA_SYSTEMCTL "build/droida/bin/systemctl"
#define DROIDA_VAR       "build/droida/var/android"
#define DROIDA_CGROUP    "build/droida/cgroup"
#define DROIDA_DEV       "build/droida/dev"
#define DROIDA_RUN       "build/droida/run"
#define DROIDA_DPKG      "build/droida/dpkg"
#define DROIDA_PKG_LOCK  "build/droida/pkg/lock"
#endif
#ifndef DROIDA_RUN
#define DROIDA_RUN       "/run/lordos-android"               /* lord-droid's DROID_RUNDIR: <uid>/state */
#endif
#ifndef DROIDA_PROG
#define DROIDA_PROG      "/usr/lib/lordos/bin/lord-droid"
#endif
#ifndef DROIDA_MODPROBE
#define DROIDA_MODPROBE  "/usr/sbin/modprobe"
#endif
#ifndef DROIDA_SYSTEMCTL
#define DROIDA_SYSTEMCTL "/usr/bin/systemctl"
#endif
#ifndef DROIDA_VAR
#define DROIDA_VAR       "/var/lib/lordos/android"          /* lord-droid's DROID_VARDIR: images/ and <uid>/ */
#endif
#ifndef DROIDA_CGROUP
#define DROIDA_CGROUP    "/sys/fs/cgroup/system.slice"       /* where lordos-android-<uid>.service lives */
#endif
#ifndef DROIDA_DEV
#define DROIDA_DEV       "/dev"
#endif
#ifndef DROIDA_DPKG
#define DROIDA_DPKG      "/var/lib/dpkg"                    /* dpkg's lock-frontend and lock (android-remove all) */
#endif
#ifndef DROIDA_PKG_LOCK
#define DROIDA_PKG_LOCK  "/var/lib/lordos/pkg/lock"         /* the package engine's own (pkg.c lock_pkg, flock) */
#endif
#define DROIDA_UID_MIN   1000u                              /* lord-droid's DROID_UID_MIN..MAX: people only */
#define DROIDA_UID_MAX   (1000u + 1023u)

enum { DROIDA_SLOT_SYSTEM = 0, DROIDA_SLOT_VENDOR = 1, DROIDA_SLOTS };

/* ---- pure checks (tests/droid_admin_test.c) ---- */
int  droida_uid_ok(uid_t uid);
const char *droida_slot_target(int slot);        /* DROIDA_SLOT_SYSTEM → "system.img": the name lord-droid mounts */
/* renderD128..renderD255, exactly three digits */
int  droida_render_ok(const char *s);
/* android-start's argument: "", or the words "gpu=renderD<n>", "locale=<tag>" and "tz=<Area/City>", each at most once,
 * one space between ("mic=on" is refused: the microphone is root's saved choice, droida_mic); render gets the node or
 * "", mic is always 0 (kept for the callers). 0, or -1 (refused) */
int  droida_start_arg(const char *arg, size_t len, char render[16], int *mic);
/* The whole argument (QA 2026-12-13, B12): also "locale=<tag>" (a BCP 47 tag of the shapes ll, lll, ll-Scri, ll-RR,
 * ll-419, ll-Scri-RR) and "tz=<Area/City>" (1 to 3 segments of letters, digits, _ + -, each starting with a letter or
 * digit, 64 bytes at most: never a dot or a leading slash), each at most once, any order: the same grammar as the
 * control socket's apply-settings verb, checked again by lord-droid. 0, or -1 (refused, nothing taken). */
/* volume: never from the argument (0 after the parse): android-start sets it from root's record (droida_volume_wanted), and
 * --volume is passed only to a lord-droid that has the word (DROIDA_VOLUME_WORD in its caps line) */
#define DROIDA_VOLUME_WORD "volume"
typedef struct { char render[16]; int mic; char locale[16]; char tz[68]; int volume; } DroidaStart;
int  droida_start_parse(const char *arg, size_t len, DroidaStart *st);
int  droida_locale_ok(const char *s);
int  droida_tz_ok(const char *s);
/* whether the program at path (lord-droid: root's own file, prog_ok) holds needle (a word of its usage text): how the
 * root side knows an option before passing it. A link, an empty or huge file: 0. */
int  droida_prog_knows(const char *path, const char *needle);
#define DROIDA_LOCALE_CAP "[--locale <tag>]"
/* whether its capabilities line ("lord-droid-caps: word word …", LordOS-bridge android/launcher/main.c) has `word` as a
 * whole word. The same file rules. */
int  droida_prog_cap(const char *path, const char *word);
#define DROIDA_LOCALE_WORD "locale-tz"
/* lord-droid takes --locale and --tz: its caps line says "locale-tz" (since bridge 1887bec), or, a build before that
 * word, its usage text names the option */
int  droida_prog_locale(const char *path);
/* X19: the lord-droid at path has "camera <uid> lend|return" */
int  droida_prog_camera(const char *path);
/* X19: android-camera's argument: 1 lend, 0 return, -1 anything else */
int  droida_camera_arg(const char *arg, size_t len);
/* "on" → 1, "off" → 0, else -1 */
int  droida_onoff(const char *arg, size_t len);
/* M7: ".<uid>.microg", the choice's name in DROIDA_VAR; 0 or -1 (not a person's uid) */
int  droida_microg_name(uid_t uid, char *out, size_t n);
/* M7: 1 the saved choice is on, 0 off, -1 something else is there (callers treat it as off) */
int  droida_microg(uid_t uid);
/* X28: ".<uid>.mic" and the saved microphone choice, read the same way as microG's */
int  droida_mic_name(uid_t uid, char *out, size_t n);
int  droida_mic(uid_t uid);
/* "data" → 0, "all" → 1, else -1 */
int  droida_remove_arg(const char *arg, size_t len);
/* "lordos-android-<uid>.service" */
int  droida_unit(uid_t uid, char *out, size_t n);
/* 1 while that uid's service has a cgroup (running); frozen (if not NULL): Android is paused, its child cgroup's
 * cgroup.freeze (<unit>/android) or, frozen by an earlier LordOS, the unit's own says 1 */
int  droida_running(uid_t uid, int *frozen);
/* Whether the person's ~/Android is shared with Android: the shared= line of lord-droid's state file
 * (DROIDA_RUN/<uid>/state; LordBridge docs/proto/android-share-dnd.md §10): "on", "on readonly" (shared, but the
 * person's group is shared with others so Android can't write there), "off limit" (its sweep of the folder
 * hit a limit), "off refused" (~/Android isn't the person's own folder), "off mapfail" (the idmapped bind failed); ""
 * when there is no such line (not running, or an older lord-droid). Only those exact values are taken. */
const char *droida_shared(uid_t uid, char *out, size_t n);
const char *droida_shared_parse(const char *state, size_t len, char *out, size_t n);
/* Whether Android's launcher is up: the state file's launcher_s= is a number >= 0 (lord-droid writes -1.00 until its
 * home screen runs). The lifecycle never freezes Android before that (sdk/androidsysmodel.js). */
int  droida_ready_parse(const char *state, size_t len);
/* What Android is busy with, from the state file's busy= line: only "install" is taken; "" otherwise. While it is set
 * the lifecycle doesn't freeze or stop Android. */
const char *droida_busy_parse(const char *state, size_t len, char *out, size_t n);
/* Whether Android has its network, from the state file's net= line: "on", "starting" or "off" (its network process
 * couldn't start or ended: none until Android's next start), exactly; "" otherwise (an older lord-droid, stopped). It
 * says nothing of the internet: a computer that is offline, or the firewall, leave it "on". */
const char *droida_net_parse(const char *state, size_t len, char out[16]);
const char *droida_net(uid_t uid, char out[16]);
/* Whether the folders Android apps save in are ~/Android's, from the state file's volume= line (LordOS-bridge
 * android/launcher/volume.c): "on", "moving <0-99>" (what Android had in its own is being moved, before it starts) or
 * "off <why>"; "" for anything else (an older lord-droid, stopped). */
const char *droida_volume_parse(const char *state, size_t len, char out[24]);
const char *droida_volume(uid_t uid, char out[24]);
/* real is one of those folders (<home>/Android/<name>, exactly) */
int droida_volume_path(const char *home, const char *real);
/* droida_volume's word means that lord-droid holds the person's folders now: "on", or "moving <n>" (opened already, bound when
 * the move ends). "" is a start whose state file doesn't say yet: held when the volume is due (the lord-droid can, the
 * person wants it) */
int droida_volume_held(const char *v, int due);
/* the person's choice (android-volume): 1 on, the default; 0 when root keeps their "off", DROIDA_VAR/.<uid>.volume-off, or
 * when that record isn't as root writes it */
int droida_volume_off_name(uid_t uid, char *out, size_t n);
int droida_volume_wanted(uid_t uid);
/* the state file's adb=on: debugging is on, exactly; 0 otherwise */
int  droida_adb_parse(const char *state, size_t len);
int  droida_adb(uid_t uid);
/* android-adb's argument: "off" → 0; "on\n<password>" → 1, *pass inside arg, *n its bytes (1..256, no NUL or line end);
 * else -1 */
int  droida_adb_arg(const char *arg, size_t len, const char **pass, size_t *n);
#define DROIDA_ADB_WORD "adb"    /* the capability word of a lord-droid that has adb-on and adb-off */
/* shared, ready and busy from one read of the person's state file (all empty / 0 when there is none) */
void droida_state(uid_t uid, char *shared, size_t sn, int *ready, char *busy, size_t bn);
/* The render node the running Android draws on, from the state file's render= line: "renderD<n>" (droida_render_ok), or
 * "" when it draws with the processor, isn't running, or the line is anything else. */
const char *droida_render_parse(const char *state, size_t len, char out[16]);
const char *droida_render(uid_t uid, char out[16]);
/* The app whose launch failed, from the state file's launch_failed= line (LordOS-bridge docs/ANDROID.md, C-1:
 * lord-droid-wm launch saw the launched app's process die within 3 s of its window; cleared by the next launch):
 * exactly "<package> <unix seconds>", the package by droidicon_pkg_ok and at most DROIDA_APP_PKG_MAX bytes, the time 1 to
 * 12 digits without a leading zero. 1 and pkg/at set when it is so; 0 with pkg "" and at 0 for anything else. */
int  droida_launchfail_parse(const char *state, size_t len, char *pkg, size_t pn, long long *at);
int  droida_launchfail(uid_t uid, char *pkg, size_t pn, long long *at);
/* The installed image's version (Settings → Android, Android running or not): lord-droid writes it at every start into
 * DROIDA_VAR/images/.image-info (LordOS-bridge docs/ANDROID.md "The installed image's version"; root's, 0644):
 *   system=<inode> <size> <mtime seconds>.<9-digit nanoseconds>     of the system.img it read the version from
 *   android=17  image=26  lineage=24.0  build=20261220                one a line; all but android= may be missing
 * image= is LordOS's own build number of the image (ro.lordos.image.build, since 2026-12-20; what Settings shows:
 * "Android 17 · LordOS (build 26)"); lineage= (the base's version) and build= (the image build's day) are diagnostic
 * only: the image is ours and LordOS never names it after LineageOS. An older record has no image= ("Android 17 ·
 * LordOS"). droida_image_version_parse takes it only when system= is exactly the stamp given (the image there now: a
 * replaced image shows nothing until its next start), android= is digits and dots (at most DROIDA_VER_MAX, no empty
 * part), image= digits with at most one lowercase letter after them (at most DROIDA_IMAGE_BUILD_MAX) or absent,
 * lineage= digits and dots or absent, build= exactly 8 digits or absent; anything else in those keys: not taken (1 / 0).
 * droida_image_version: the same from the real files (the record root's regular file, never through a link, at most
 * 1 KiB; system.img root's too); 1 and *v filled, or 0 with *v empty. */
#define DROIDA_IMAGE_INFO "images/.image-info"
#define DROIDA_VER_MAX    12
#define DROIDA_IMAGE_BUILD_MAX 8
typedef struct { char android[DROIDA_VER_MAX + 1], image[DROIDA_IMAGE_BUILD_MAX + 1], lineage[DROIDA_VER_MAX + 1], day[9]; } DroidaVersion;
int  droida_image_version_parse(const char *rec, size_t len, unsigned long long ino, unsigned long long size,
                                long long mtime, long nsec, DroidaVersion *v);
int  droida_image_version(DroidaVersion *v);
/* 1 if some other uid's Android service runs */
int  droida_others_running(uid_t uid);
/* 1 when another process holds the package engine's lock (DROIDA_PKG_LOCK, flock: a download or an update runs, and
 * pkg-remove would answer pkg.busy) or dpkg's lock-frontend or lock (DROIDA_DPKG, fcntl: F_GETLK, nothing is taken),
 * or a lock file can't be opened (fail closed); 0 when all are free or absent. android-remove all asks it before anything is touched:
 * its pkg-remove would fail with pkg.dpkgBusy after the person's data was already gone (0.8.10.3 VM test) */
int  droida_dpkg_busy(void);
/* removes name under dirfd and everything in it: links never followed, entries on another file system refused (left).
 * 0 when it is gone (or was never there), -1 */
uint64_t droida_mnt_of(int at, const char *name);
int  droida_rm_tree(int dirfd, const char *name, dev_t dev, uint64_t mnt, int depth);

/* 1 on an x86-64 machine (uname): binder, the images and the start are refused elsewhere (android.unsupportedArch) */
int  droida_arch_ok(void);
#ifdef DROIDA_TEST
extern const char *droida_test_machine;
#endif

/* ---- the actions ---- */
void droid_act_binder(const AdminReq *r, const char *arg, size_t len);
void droid_act_start(const AdminReq *r, const char *arg, size_t len);
void droid_act_stop(const AdminReq *r, const char *arg, size_t len);
void droid_act_freeze(const AdminReq *r, const char *arg, size_t len);
void droid_act_remove(const AdminReq *r, const char *arg, size_t len);
void droid_act_mic(const AdminReq *r, const char *arg, size_t len);
void droid_act_adb(const AdminReq *r, const char *arg, size_t len);
/* The Store's Android apps (2026-12-08; LordOS-bridge docs/proto/store-install-design.md option A, hardening (i)):
 * android-app-install <pkg> <versionCode> <size> <sha256>: ~/.local/share/lordos/android/store/apk/<pkg>_<versionCode>.apk
 *   opened as the person (no link, no FUSE, regular, theirs, one link, exactly size bytes) → read exactly once into a
 *   private memfd while hashing, then sealed (write, shrink, grow, seal); ≠ sha256: android.apkMismatch. The person's
 *   file is never read again → lord-fdroid --apk on a read-only reopen of that memfd as the person (no_new_privs, its
 *   own sandbox, 30 s): its P line's package and versionCode must be the arguments (android.apkMismatch) → lord-droid
 *   app <uid> install <pkg> <versionCode> <size> <sha256> with the same sealed memfd on stdin (it hashes it again; clean
 *   environment, 300 s) → its exit status answered by droida_app_answer (7, its hash: android.apkMismatch).
 * android-app-remove <pkg>: lord-droid app <uid> remove <pkg>. Both need the person's Android running and not frozen
 * (android.notRunning) and hold the per-person lock (android-start's). Anyone may ask, for their own Android only. */
#define DROIDA_APP_PKG_MAX 200
/* "<pkg> <versionCode> <size> <sha256>": one space between, pkg by droidicon_pkg_ok and ≤ 200 bytes, versionCode
 * 1..2^63-1 and size 1..2 GiB in decimal without a leading zero, sha256 64 lowercase hex. 0, or -1 */
int  droida_app_install_arg(const char *arg, size_t len, char pkg[DROIDA_APP_PKG_MAX + 1], long long *code, long long *size,
                            char sha[65]);
int  droida_app_remove_arg(const char *arg, size_t len, char pkg[DROIDA_APP_PKG_MAX + 1]);
/* M2 (microG): com.google.android.gms and com.android.vending → 1; their APKs must carry DROIDA_MICROG_CERT, and
 * com.android.vending is removed only when the installed one does (vending_is_microg) */
#define DROIDA_MICROG_CERT "9bd06727e62796c0130eb6dab39b73157451582cbd138e86c468acc395d14165"
int  droida_microg_pkg(const char *pkg);
int  droida_p_signer_is(const char *out, size_t n, const char *pkg, const char *cert);
struct stat;
/* the person's APK as root takes it: a regular file of owner's with one link and exactly size bytes */
int  droida_apk_stat_ok(const struct stat *st, uid_t owner, long long size);
/* lord-fdroid --apk's whole output is one P line naming pkg and code, its signer, minSdk and lineage (fdindex.h) well
 * formed: at most DROIDA_P_LINE_MAX bytes with up to DROIDA_LINEAGE_MAX older certificates */
#define DROIDA_LINEAGE_MAX 8                                /* fdindex.h FD_LINEAGE_MAX */
#define DROIDA_P_LINE_MAX  1024
int  droida_p_line_ok(const char *out, size_t n, const char *pkg, long long code);
/* lord-droid app's exit status (-2: out of time) → the answer's code; *ok 1 for the OK one */
const char *droida_app_answer(int status, int install, int *ok);
void droid_act_app_install(const AdminReq *r, const char *arg, size_t len);
void droid_act_app_remove(const AdminReq *r, const char *arg, size_t len);
void droid_act_camera(const AdminReq *r, const char *arg, size_t len);
void droid_act_microg(const AdminReq *r, const char *arg, size_t len);
void droid_act_volume(const AdminReq *r, const char *arg, size_t len);
/* the session's helper ends, or starts after a crashed one: the person's Android, if it runs, is thawed and stopped by
 * a detached child (the helper doesn't wait for Android's shutdown) */
void droid_session_sweep(uid_t uid);
/* an account removed (or a uid used again): its microG and microphone choices, Android and Android data gone (see droid_admin.c) */
int  droid_user_gone(uid_t uid);
/* fail closed: DROIDA_VAR/.<uid>.leftover marks a sweep that didn't finish; 1 while it is there (or DROIDA_VAR can't be
 * read), 0 otherwise. android-start and android-microg on sweep again first; the Store's app actions refuse */
int  droida_leftover(uid_t uid);
int  droida_leftover_name(uid_t uid, char *out, size_t n);

#define ANDROID_ADMIN_ACTIONS \
    { "android-binder", droid_act_binder, 0 }, \
    { "android-start", droid_act_start, A_FORK | A_ANYONE }, \
    { "android-stop", droid_act_stop, A_FORK | A_ANYONE }, \
    { "android-freeze", droid_act_freeze, A_FORK | A_ANYONE }, \
    { "android-remove", droid_act_remove, A_FORK | A_ANYONE }, \
    { "android-mic", droid_act_mic, A_FORK | A_ANYONE }, \
    { "android-adb", droid_act_adb, A_FORK | A_ANYONE }, \
    { "android-camera", droid_act_camera, A_FORK | A_ANYONE }, \
    { "android-app-install", droid_act_app_install, A_FORK | A_ANYONE }, \
    { "android-app-remove", droid_act_app_remove, A_FORK | A_ANYONE }, \
    { "android-microg", droid_act_microg, A_FORK | A_ANYONE }, \
    { "android-volume", droid_act_volume, A_FORK | A_ANYONE },

#endif
