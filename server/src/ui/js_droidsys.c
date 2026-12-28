/* js_droidsys.c — lord.android.state(): what Settings → Android, the menu bar's Android item and the lifecycle
 * (sdk/androidsys.js) need to know about the person's Android, read without root and without running anything
 * (LordOS-bridge docs/ANDROID.md §2, §7; hook X7, approved 2026-12-07; AGENTS.md "Android (stage A1)"):
 *
 *   lord.android.state() → { installed, images, data, running, frozen, memoryMiB, tasks, shared, ready, busy, launchFailed, microg,
 *                            version, render, systemUi, refused, gpu, imageId }
 *     installed   /usr/lib/lordos/bin/lord-droid is there (the lordos-bridge-android package)
 *     images      /var/lib/lordos/android/images/{system,vendor}.img are both there
 *     data        the person's /var/lib/lordos/android/<uid> is there (made at Android's first start, deleted by
 *                 android-remove): the launcher hides lord-droid-wm's entries while it isn't (sdk/apps.js)
 *     running     the service lordos-android-<this uid>.service has a cgroup; frozen: Android is paused (droida_running: its child cgroup, or the unit, frozen)
 *     memoryMiB   its memory.current, tasks its pids.current (0 when stopped)
 *     shared      whether ~/Android is shared with it (lord-droid's state file): "on", "on readonly", "off limit", "off refused",
 *                 "off mapfail", "off firstboot" (a first start: the next one shares it), "off lost" (the bind went away
 *                 while Android runs), or "" (stopped, or not told)
 *     launchFailed  { pkg, at } when lord-droid-wm saw the last launched app close as it opened (its state file's
 *                 launch_failed=<package> <unix seconds>, droida_launchfail_parse), else null; only while running
 *     volume      whether the folders Android apps save in are the ones of ~/Android (droida_volume): "on", "moving <percent>",
 *                 "off <why>", or "" (stopped, an older lord-droid); volumeSupported: the installed lord-droid can do it
 *     volumeWanted  the person's choice, on unless root keeps their "off" (/var/lib/lordos/android/.<uid>.volume-off,
 *                 written only by the admin helper's android-volume; read here, never written)
 *     net         whether Android has its network: "on", "starting", "off" (its network process ended: none until the
 *                 next start), or "" (stopped, or an older lord-droid)
 *     microgSupported  the installed lord-droid can run microG's switch (its "lord-droid-caps:" line)
 *     version     { android, build } of the installed images: Android's version and LordOS's own build number of
 *                 the image (lord-droid's image=, "" in an image built before it; the base's version stays out), read whether
 *                 Android runs or not from what lord-droid recorded at its last start on this very system.img
 *                 (droida_image_version); null when there are no images, or that image hasn't been started since
 *     microg      the person's saved microG choice is on (root's /var/lib/lordos/android/.<uid>.microg, written only
 *                 by the admin helper's android-microg, M7; read here, never written)
 *     mic         the person's saved microphone choice is on (root's /var/lib/lordos/android/.<uid>.mic, written
 *                 only by the admin helper's android-mic, X28, 2026-12-21; read here, never written)
 *     adb         debugging with adb is on (lord-droid's state file adb=on, docs/ANDROID-ADB.md); adbSupported: the
 *                 installed lord-droid has it (its capability word "adb")
 *     render      the render node the running Android draws on ("renderD129", lord-droid's state file render=), "" when it
 *                 draws with the processor or is stopped
 *     systemUi    the process id of Android's System UI while it draws on a card (0 otherwise, or none): one that keeps
 *                 changing is Android failing to draw (droidgpu_systemui)
 *     refused     how many buffers of Android's composer lord-server refused since it started (wl.h wl_droid_refused)
 *     gpu         { render, card, name, why }: the card a start could be given now (droid/droid_gpu.h): the one this
 *                 desktop renders on; render and card "" and why it isn't offered otherwise ("gpu", "software", "node",
 *                 "driver"); name: the desktop's renderer as people read it
 *     imageId     the installed images' stamp (sizes and dates of system.img and vendor.img), "" without images: what a
 *                 card that didn't work is remembered with (sdk/androidgpumodel.js)
 *
 *   lord.android.adbOn(handle) → the admin request's id, or 0   android-adb "on" with the password in a secret field
 *                 (docs/TEXT-INPUT-SECRET.md), which is read here and closed whatever the answer; lord.android.adbOff() the
 *                 same without one. Both throw hands.refused for an AI agent's input; lord.admin.request refuses the
 *                 action (adminjs.h). The answer comes as any admin action's: admin.sent(id, 'android-adb')
 *
 * Starting, stopping, freezing and the removal are the admin helper's closed android-* actions
 * (droid/droid_admin.h), asked through lord.admin.request like every other one; the images are the lordos-android-image
 * package's files, installed by the package engine (docs/ANDROID-IMAGE-PACKAGE.md). The object is shared with the other
 * lord.android members (Files' share, js_android.c): each adds its functions to the same object. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "js_droidsys.h"
#include "../droid/droid_admin.h"
#include "../droid/droid_gpu.h"
#include "../fsops.h"
#include "../admin.h"
#include "../gpu/gpu.h"
#include "../wl/wl.h"
#include "../hands/hands.h"
#include "../secret/secfield.h"
#include "js.h"
#include "js_err.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static long long read_num(const char *dir, const char *file) {
    char p[512], v[32] = "";
    snprintf(p, sizeof p, "%s/%s", dir, file);
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return 0;
    ssize_t n = read(fd, v, sizeof v - 1);
    close(fd);
    if (n <= 0) return 0;
    v[n] = 0;
    return strtoll(v, NULL, 10);
}

/* Whether the installed lord-droid can do microG's whole switch: --microg (android-start passes it when the choice is on;
 * an older lord-droid refuses an option it doesn't know) and removing microG Companion. The microG card stays hidden until
 * then. Its usage text carries a capabilities line; the answer is kept until the program changes. */
static int microg_supported(void) {
    static struct stat seen;
    static int known = -1;
    struct stat st;
    int fd = open(DROIDA_PROG, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > (32 << 20)) { if (fd >= 0) close(fd); return 0; }
    if (known >= 0 && st.st_ino == seen.st_ino && st.st_dev == seen.st_dev && st.st_size == seen.st_size &&
        st.st_mtim.tv_sec == seen.st_mtim.tv_sec && st.st_mtim.tv_nsec == seen.st_mtim.tv_nsec) { close(fd); return known; }
    char *m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return 0;
    /* its capabilities line (LordOS-bridge main.c): --microg and removing microG Companion, both needed by the card
     * (QA M-3: a lord-droid that refused com.android.vending left microG installed after "off") */
    static const char caps[] = "lord-droid-caps: microg microg-vending-remove";
    known = memmem(m, (size_t)st.st_size, caps, sizeof caps - 1) != NULL;
    munmap(m, (size_t)st.st_size);
    seen = st;
    return known;
}

/* the installed lord-droid can make the folders Android apps save in the ones of ~/Android (its caps word), read again only
 * when the program changes */
static int volume_supported(void) {
    static struct stat seen;
    static int known;
    struct stat st;
    if (lstat(DROIDA_PROG, &st)) return 0;
    if (st.st_ino != seen.st_ino || st.st_dev != seen.st_dev || st.st_size != seen.st_size || st.st_mtim.tv_sec != seen.st_mtim.tv_sec ||
        st.st_mtim.tv_nsec != seen.st_mtim.tv_nsec) {
        known = droida_prog_cap(DROIDA_PROG, DROIDA_VOLUME_WORD);
        seen = st;
    }
    return known;
}

/* fsops_set_pinned: a folder Android apps are saving in now, or that is being filled before Android starts, is not renamed,
 * moved or deleted: Android's bind would follow it into the Trash, and what is saved next with it */
static int volume_pinned(const char *real) {
    char v[24];
    const char *h = getenv("HOME");
    return droida_volume_path(h, real) && droida_running(getuid(), NULL) &&
           droida_volume_held(droida_volume(getuid(), v), volume_supported() && droida_volume_wanted(getuid()));
}

static int regular(const char *p) { struct stat st; return !stat(p, &st) && S_ISREG(st.st_mode) && st.st_size > 0; }

/* whether the installed lord-droid has adb-on/adb-off, kept until the program changes */
static int adb_supported(void) {
    static struct stat seen;
    static int known = -1;
    struct stat st;
    if (lstat(DROIDA_PROG, &st) || !S_ISREG(st.st_mode)) return 0;
    if (known >= 0 && st.st_ino == seen.st_ino && st.st_dev == seen.st_dev && st.st_size == seen.st_size &&
        st.st_mtim.tv_sec == seen.st_mtim.tv_sec && st.st_mtim.tv_nsec == seen.st_mtim.tv_nsec) return known;
    known = droida_prog_cap(DROIDA_PROG, DROIDA_ADB_WORD);
    seen = st;
    return known;
}

static JSValue gpu_offer(JSContext *c) {
    GpuInfo gi;
    gpu_info(&gi);
    DroidGpuFacts f = { .active = gpu_active(), .dmabuf = gi.dmabuf, .renderer = gi.renderer, .render_node = gi.render_node };
    DroidGpu g;
    droidgpu_offer(&f, "/sys", "/dev", &g);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "render", JS_NewString(c, g.render));
    JS_SetPropertyStr(c, o, "card", JS_NewString(c, g.card));
    JS_SetPropertyStr(c, o, "name", JS_NewString(c, g.name));
    JS_SetPropertyStr(c, o, "why", JS_NewString(c, g.why));
    return o;
}

static JSValue f_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    uid_t uid = getuid();
    int frozen = 0, running = droida_running(uid, &frozen);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "installed", JS_NewBool(c, regular(DROIDA_PROG)));
    int images = regular(DROIDA_VAR "/images/system.img") && regular(DROIDA_VAR "/images/vendor.img");
    JS_SetPropertyStr(c, o, "images", JS_NewBool(c, images));
    /* the person's Android data (DROIDA_VAR/<uid>, made at its first start, deleted by android-remove): until it is
     * there again, the launcher entries lord-droid-wm left in the home belong to a removed Android (0.8.10.3 VM test) */
    char dp[sizeof DROIDA_VAR + 16];
    struct stat dst;
    snprintf(dp, sizeof dp, "%s/%u", DROIDA_VAR, (unsigned)uid);
    JS_SetPropertyStr(c, o, "data", JS_NewBool(c, !lstat(dp, &dst) && S_ISDIR(dst.st_mode)));
    DroidaVersion ver;
    if (images && droida_image_version(&ver)) {
        JSValue vo = JS_NewObject(c);
        JS_SetPropertyStr(c, vo, "android", JS_NewString(c, ver.android));
        JS_SetPropertyStr(c, vo, "build", JS_NewString(c, ver.image));
        JS_SetPropertyStr(c, o, "version", vo);
    } else JS_SetPropertyStr(c, o, "version", JS_NULL);
    JS_SetPropertyStr(c, o, "running", JS_NewBool(c, running));
    JS_SetPropertyStr(c, o, "frozen", JS_NewBool(c, running && frozen));
    char unit[64], dir[256];
    long long mem = 0, tasks = 0;
    if (running && !droida_unit(uid, unit, sizeof unit)) {
        snprintf(dir, sizeof dir, "%s/%s", DROIDA_CGROUP, unit);
        mem = read_num(dir, "memory.current");
        tasks = read_num(dir, "pids.current");
    }
    JS_SetPropertyStr(c, o, "memoryMiB", JS_NewInt64(c, mem / 1048576));
    JS_SetPropertyStr(c, o, "tasks", JS_NewInt64(c, tasks));
    char shared[16] = "", busy[16] = "";
    int ready = 0;
    if (running) droida_state(uid, shared, sizeof shared, &ready, busy, sizeof busy);
    JS_SetPropertyStr(c, o, "shared", JS_NewString(c, shared));
    JS_SetPropertyStr(c, o, "ready", JS_NewBool(c, running && ready));
    JS_SetPropertyStr(c, o, "busy", JS_NewString(c, busy));
    char lfpkg[DROIDA_APP_PKG_MAX + 1];
    long long lfat = 0;
    if (running && droida_launchfail(uid, lfpkg, sizeof lfpkg, &lfat)) {
        JSValue lf = JS_NewObject(c);
        JS_SetPropertyStr(c, lf, "pkg", JS_NewString(c, lfpkg));
        JS_SetPropertyStr(c, lf, "at", JS_NewInt64(c, lfat));
        JS_SetPropertyStr(c, o, "launchFailed", lf);
    } else JS_SetPropertyStr(c, o, "launchFailed", JS_NULL);
    JS_SetPropertyStr(c, o, "microg", JS_NewBool(c, droida_microg(uid) == 1));
    /* X28 (2026-12-21): the microphone choice root saved (android-mic); Settings → Android's switch shows it */
    JS_SetPropertyStr(c, o, "mic", JS_NewBool(c, droida_mic(uid) == 1));
    char net[16] = "";
    if (running) droida_net(uid, net);
    JS_SetPropertyStr(c, o, "net", JS_NewString(c, net));
    JS_SetPropertyStr(c, o, "adb", JS_NewBool(c, running && droida_adb(uid)));
    JS_SetPropertyStr(c, o, "adbSupported", JS_NewBool(c, adb_supported()));
    char volume[24] = "";
    if (running) droida_volume(uid, volume);
    JS_SetPropertyStr(c, o, "volume", JS_NewString(c, volume));
    JS_SetPropertyStr(c, o, "volumeWanted", JS_NewBool(c, droida_volume_wanted(uid)));
    JS_SetPropertyStr(c, o, "volumeSupported", JS_NewBool(c, volume_supported()));
    char render[16] = "", id[128] = "";
    if (running) droida_render(uid, render);
    JS_SetPropertyStr(c, o, "render", JS_NewString(c, render));
    /* only on the card: one read of the cgroup's list and of each process's name */
    int sysui = 0;
    if (render[0] && !frozen && !droida_unit(uid, unit, sizeof unit)) {
        snprintf(dir, sizeof dir, "%s/%s/android", DROIDA_CGROUP, unit);
        sysui = droidgpu_systemui(dir, "/proc");
    }
    JS_SetPropertyStr(c, o, "systemUi", JS_NewInt32(c, sysui));
    JS_SetPropertyStr(c, o, "refused", JS_NewUint32(c, wl_droid_refused()));
    JS_SetPropertyStr(c, o, "gpu", gpu_offer(c));
    struct stat is, iv;
    if (images && !stat(DROIDA_VAR "/images/system.img", &is) && !stat(DROIDA_VAR "/images/vendor.img", &iv))
        snprintf(id, sizeof id, "%lld-%lld-%lld-%lld", (long long)is.st_size, (long long)is.st_mtim.tv_sec, (long long)iv.st_size, (long long)iv.st_mtim.tv_sec);
    JS_SetPropertyStr(c, o, "imageId", JS_NewString(c, id));
    JS_SetPropertyStr(c, o, "microgSupported", JS_NewBool(c, microg_supported()));
    return o;
}

static void adb_send(const char *text, size_t bytes, void *ctx) {
    char msg[3 + 256];
    *(int *)ctx = 0;
    if (!bytes || bytes > 256) return;
    memcpy(msg, "on\n", 3);
    memcpy(msg + 3, text, bytes);
    *(int *)ctx = admin_send("android-adb", msg, 3 + bytes);
    explicit_bzero(msg, sizeof msg);
}
static JSValue f_adb_on(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc > 0) JS_ToInt32(c, &h, argv[0]);
    if (hands_delivering() || hands_agent_owns_input()) {
        if (h > 0) secfield_close(h);
        return js_throw_code(c, "hands.refused", NULL);
    }
    int id = 0;
    if (h > 0) secfield_take(h, adb_send, &id);         /* the field is wiped and closed when this returns */
    return JS_NewInt32(c, id > 0 ? id : 0);
}
static JSValue f_adb_off(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int id = admin_send("android-adb", "off", 3);
    return JS_NewInt32(c, id > 0 ? id : 0);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("state", 0, f_state),
    JS_CFUNC_DEF("adbOn", 1, f_adb_on),
    JS_CFUNC_DEF("adbOff", 0, f_adb_off),
};

void js_droidsys_register(JSContext *c, JSValue lord) {
    fsops_set_pinned(volume_pinned);
    JSValue o = JS_GetPropertyStr(c, lord, "android");
    if (!JS_IsObject(o)) {
        JS_FreeValue(c, o);
        o = JS_NewObject(c);
        JS_SetPropertyStr(c, lord, "android", JS_DupValue(c, o));
    }
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_FreeValue(c, o);
}
