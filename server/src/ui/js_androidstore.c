/* js_androidstore.c — lord.android.store: the Store's Android section (decided by the maintainer on 2026-12-08; LordOS-bridge
 * docs/proto/store-lordos-needs.md §4 hook X7, docs/proto/store-install-design.md option A with hardenings (i) and (ii)).
 * Theme realm only, the Store's: the broker has no lord.android (isolated .lpk apps), a community theme's realm refuses it
 * (jst_policy's default), and install, remove and setRepo are in hands_native_guard (refused while an AI agent's input
 * is the last input). Every row comes from lines lord-server checked again (fdline_parse, droidstore/astore.h); JS never
 * passes a URL, a hash, a size or a path, only a repository id, a package and a versionCode.
 *
 *   available()                  → x86-64, lord-fdroid and lord-fetch are installed next to lord-server, and Android is
 *                                  really offered here: lord-droid (the lordos-bridge-android package) is installed, or
 *                                  a configured source carries that package and the images' (lordos-android-image,
 *                                  docs/ANDROID-IMAGE-PACKAGE.md; js_pkg_has_candidate). Otherwise Android
 *                                  is "in development" on this system and the Store and Settings say "Soon" (QA RC1-01:
 *                                  a release without Android offered 6090 apps and a switch that could only fail)
 *   device()                     → { arch: 'x86_64', sdk: 36 }
 *   repos()                      → [{ id, name, on, updated, apps, error, expired }]: F-Droid, IzzyOnDroid and (C8,
 *                                  approved 2026-12-08) "commercial", the official vendor APKs of the release-signed list
 *                                  (droidstore/acomm.h); expired: that list is past its "expires" (still used)
 *   setRepo(id, on)              → true when done, false with lastError(): only during a real person's key or click
 *                                  (android.notPerson; hands_native_guard too)
 *   refresh(updates)             → a job id (the one running, if any), 0 with lastError() when it can't start; updates
 *                                  true: also ask each installed commercial app's vendor for its latest version (the
 *                                  person's Refresh, Store → Updates; never the daily refresh)
 *   catalog()                    → [{ repo, id, name, summary, icon, categories, license, author, added, updated, source,
 *                                    web, versions: [{ code, name, minSdk, targetSdk, abis, size, added, anti, beta,
 *                                    permissions }] }] in the session's language; a commercial row has no versions and
 *                                    carries commercial: { vendor, trademark, host, gms: 'none'|'push'|'required',
 *                                    gmsReason, fixed, latest, update, installedSha, installedHost } (no URL: the host only)
 *   categories()                 → { <id>: <name> }
 *   description(repo, pkg)       → plain text, '' unknown
 *   screenshots(repo, pkg)       → 0..8
 *   asset(repo, pkg, kind, n)    → a job id ('icon' | 'shot' n); its done event has `file`, checked by size and SHA-256
 *   install(repo, pkg, code)     → a job id, or 0 with lastError(): only during a real person's key or click
 *                                  ('commercial' takes code 0: the latest; the version is the verified APK's)
 *                                  (android.notPerson), android.incompatible, android.tooBig, android.unknownApp,
 *                                  android.busy, android.apkMismatch (no signer in the index), android.helperMissing
 *   remove(pkg)                  → a job id or 0 (the same gates; android.notInstalled, android.removeRefused)
 *   installed()                  → { <pkg>: { versionCode, repo, at } }: the Store's own record
 *   lastError()                  → the last refusal's code ('' none)
 *   take()                       → [{ job, kind, pkg?, repo?, state, phase?, pct?, file?, error? }] since the last take;
 *                                  kind 'load': the catalog was read again from the cache (after the session's start or
 *                                  a language change, both queued by catalog() or repos()): catalog() has it now */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "js_androidstore.h"
#include "js.h"
#include "js_pkg.h"
#include "ui.h"
#include "../admin.h"
#include "../droid/droid_admin.h"
#include "../droid/droidshare.h"
#include "../droidstore/asjobs.h"
#include "../fetch/fdget.h"
#include "../hands/hands.h"
#include "../sec/codesig.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* the package that brings Android (sdk/androidsys.js ANDROID_PACKAGE) */
#define ANDROID_BRIDGE_PKG "lordos-bridge-android"
#define ANDROID_IMAGE_PKG  "lordos-android-image"     /* the images, a package of their own (bridge Depends) */

static char last_error[ASJ_ERR_MAX];
static int person_depth;

void js_androidstore_person(int on) { person_depth += on ? 1 : (person_depth > 0 ? -1 : 0); }
int js_androidstore_person_now(void) {
    /* not inside promise jobs: a job queued before the click (or an await after it) runs in the same window */
    return person_depth > 0 && !js_in_jobs() && js_run_origin() == HANDS_ORIGIN_SHELL && !hands_delivering() && !hands_agent_owns_input();
}

static int x86_64(void) {
#if defined(__x86_64__)
    return 1;
#else
    return 0;
#endif
}

/* a helper next to lord-server (root's, or the user's in development; not writable by others) */
static int bin_path(const char *name, char *out, size_t n) {
    ssize_t k = readlink("/proc/self/exe", out, n - 32);
    if (k <= 0) return -1;
    out[k] = 0;
    char *slash = strrchr(out, '/');
    if (!slash) return -1;
    snprintf(slash + 1, n - (size_t)(slash + 1 - out), "%s", name);
    struct stat st;
    return stat(out, &st) || !S_ISREG(st.st_mode) || (st.st_uid != 0 && st.st_uid != geteuid()) || (st.st_mode & 022) ? -1 : 0;
}

static const char *ui_lang(void) { return text_language(); }

static int android_ready(void) {
    uid_t uid = getuid();
    int frozen = 0;
    if (!droida_running(uid, &frozen) || frozen) return 0;
    char shared[16], busy[16];
    int ready = 0;
    droida_state(uid, shared, sizeof shared, &ready, busy, sizeof busy);
    return ready;
}

/* the person's Android runs (frozen too): a job waiting for it fails at once when it stopped (asjobs.h ASJ_GONE_S) */
static int android_running(void) { return droida_running(getuid(), NULL); }

static int ensure_init(void) {
    if (asj_inited()) return 1;
    if (!x86_64()) return 0;
    const char *home = getenv("HOME");
    char fetch[PATH_MAX], fdroid[PATH_MAX];
    if (!home || home[0] != '/') return 0;
    if (bin_path("lord-fetch", fetch, sizeof fetch)) fetch[0] = 0;
    if (bin_path("lord-fdroid", fdroid, sizeof fdroid)) fdroid[0] = 0;
    AsjCfg cfg = { .home = home, .fetch_bin = fetch, .fdroid_bin = fdroid, .lang = ui_lang, .android_ready = android_ready,
                   .android_running = android_running, .admin_send = admin_send, .release_key = codesig_release_key };
    return asj_init(&cfg) == 0;
}

static int repo_arg(JSContext *c, int argc, JSValueConst *argv, int i) {
    if (argc <= i || !JS_IsString(argv[i])) return -1;
    const char *s = JS_ToCString(c, argv[i]);
    int r = s ? as_repo_index(s) : -1;
    if (s) JS_FreeCString(c, s);
    /* microG's repository is never named from JS (microg() only); "commercial" only where a list exists for this machine */
    return r >= 0 && r < AS_REPOS_PUBLIC ? r : r == AS_REPO_COMM && ac_arch() ? r : -1;
}
static const char *str_arg(JSContext *c, int argc, JSValueConst *argv, int i) {
    return argc > i && JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL;
}

static JSValue refuse(JSContext *c, const char *code) {
    snprintf(last_error, sizeof last_error, "%s", code);
    return JS_NewInt32(c, 0);
}

/* "a,b,c" → [a, b, c] */
static JSValue list(JSContext *c, const char *s) {
    JSValue a = JS_NewArray(c);
    uint32_t k = 0;
    for (const char *p = s ? s : ""; *p;) {
        size_t n = strcspn(p, ",");
        if (n) JS_SetPropertyUint32(c, a, k++, JS_NewStringLen(c, p, n));
        p += n;
        if (*p == ',') p++;
    }
    return a;
}
static JSValue num(JSContext *c, const char *s) { return JS_NewFloat64(c, s && *s ? (double)strtoll(s, NULL, 10) : 0); }

static JSValue f_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char p[PATH_MAX];
    if (!x86_64() || bin_path("lord-fdroid", p, sizeof p) || bin_path("lord-fetch", p, sizeof p)) return JS_FALSE;
    struct stat st;
    int bridge = !stat(DROIDA_PROG, &st) && S_ISREG(st.st_mode);
    return JS_NewBool(c, bridge || (js_pkg_has_candidate(ANDROID_BRIDGE_PKG) && js_pkg_has_candidate(ANDROID_IMAGE_PKG)));
}

static JSValue f_device(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "arch", JS_NewString(c, x86_64() ? "x86_64" : ""));
    JS_SetPropertyStr(c, o, "sdk", JS_NewInt32(c, AS_SDK));
    return o;
}

static JSValue f_repos(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    JSValue a = JS_NewArray(c);
    if (!ensure_init()) return a;
    asj_ensure_loaded();
    for (int r = 0; r < AS_REPOS_PUBLIC; r++) {
        AsjRepo s;
        asj_repo(r, &s);
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "id", JS_NewString(c, fdg_id(r)));
        JS_SetPropertyStr(c, o, "name", JS_NewString(c, fdg_name(r)));
        JS_SetPropertyStr(c, o, "on", JS_NewBool(c, s.on));
        JS_SetPropertyStr(c, o, "updated", JS_NewFloat64(c, (double)s.updated));
        JS_SetPropertyStr(c, o, "apps", JS_NewInt32(c, s.apps));
        JS_SetPropertyStr(c, o, "error", JS_NewString(c, s.error));
        JS_SetPropertyStr(c, o, "expired", JS_FALSE);
        JS_SetPropertyUint32(c, a, (uint32_t)r, o);
    }
    if (ac_arch()) {
        AsjRepo s;
        asj_repo(AS_REPO_COMM, &s);
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "id", JS_NewString(c, "commercial"));
        JS_SetPropertyStr(c, o, "name", JS_NewString(c, "Vendor apps"));
        JS_SetPropertyStr(c, o, "on", JS_NewBool(c, s.on));
        JS_SetPropertyStr(c, o, "updated", JS_NewFloat64(c, (double)s.updated));
        JS_SetPropertyStr(c, o, "apps", JS_NewInt32(c, s.apps));
        JS_SetPropertyStr(c, o, "error", JS_NewString(c, s.error));
        JS_SetPropertyStr(c, o, "expired", JS_NewBool(c, s.expired));
        JS_SetPropertyUint32(c, a, AS_REPOS_PUBLIC, o);
    }
    return a;
}

static JSValue f_set_repo(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    /* (ii): a repository switch is the person's own click, as install and remove are (refused outside the dispatch of
     * a real person's input, and under an agent) */
    if (!js_androidstore_person_now()) { snprintf(last_error, sizeof last_error, "android.notPerson"); return JS_FALSE; }
    int r = repo_arg(c, argc, argv, 0);
    if (r < 0 || argc < 2) { snprintf(last_error, sizeof last_error, "android.badArgs"); return JS_FALSE; }
    if (!ensure_init()) { snprintf(last_error, sizeof last_error, "android.incompatible"); return JS_FALSE; }
    if (asj_set_repo(r, JS_ToBool(c, argv[1]) > 0)) { snprintf(last_error, sizeof last_error, "android.noSpace"); return JS_FALSE; }
    return JS_TRUE;
}

static JSValue f_refresh(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    /* 0 always says why (the Store reads lastError() after a 0; an older refusal's code must not show here) */
    if (!ensure_init()) return refuse(c, "android.incompatible");
    int id = asj_refresh_ex(argc > 0 && JS_ToBool(c, argv[0]) > 0);
    return id ? JS_NewInt32(c, id) : refuse(c, "android.busy");
}

static JSValue f_catalog(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    JSValue arr = JS_NewArray(c);
    if (!ensure_init()) return arr;
    asj_ensure_loaded();
    asj_lock();
    const AsCatalog *cat = asj_catalog();
    for (int i = 0; i < cat->napps; i++) {
        const AsApp *a = &cat->apps[i];
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "repo", JS_NewString(c, as_origin_id(a->repo)));
        JS_SetPropertyStr(c, o, "id", JS_NewString(c, a->pkg));
        JS_SetPropertyStr(c, o, "name", JS_NewString(c, a->name));
        JS_SetPropertyStr(c, o, "summary", JS_NewString(c, a->summary));
        JS_SetPropertyStr(c, o, "icon", JS_NewBool(c, a->icon.path[0] != 0));
        JS_SetPropertyStr(c, o, "categories", list(c, a->cats));
        JS_SetPropertyStr(c, o, "license", JS_NewString(c, a->license));
        JS_SetPropertyStr(c, o, "author", JS_NewString(c, a->author));
        JS_SetPropertyStr(c, o, "added", num(c, a->added));
        JS_SetPropertyStr(c, o, "updated", num(c, a->updated));
        JS_SetPropertyStr(c, o, "source", JS_NewString(c, a->source));
        JS_SetPropertyStr(c, o, "web", JS_NewString(c, a->web));
        JSValue vs = JS_NewArray(c);
        for (int k = 0; k < a->nv; k++) {
            const AsVer *v = &a->v[k];
            JSValue x = JS_NewObject(c);
            JS_SetPropertyStr(c, x, "code", num(c, v->code));
            JS_SetPropertyStr(c, x, "name", JS_NewString(c, v->name));
            JS_SetPropertyStr(c, x, "minSdk", num(c, v->minsdk));
            JS_SetPropertyStr(c, x, "targetSdk", num(c, v->target));
            JS_SetPropertyStr(c, x, "abis", list(c, v->abis));
            JS_SetPropertyStr(c, x, "size", num(c, v->size));
            JS_SetPropertyStr(c, x, "added", num(c, v->added));
            JS_SetPropertyStr(c, x, "anti", list(c, v->anti));
            JS_SetPropertyStr(c, x, "beta", JS_NewBool(c, !strcmp(v->beta, "1")));
            JS_SetPropertyStr(c, x, "permissions", list(c, v->perms));
            JS_SetPropertyUint32(c, vs, (uint32_t)k, x);
        }
        JS_SetPropertyStr(c, o, "versions", vs);
        JS_SetPropertyUint32(c, arr, (uint32_t)i, o);
    }
    /* "Comerciales": the verified list's entries (no URL reaches JavaScript: the download host only, as text) */
    const AcList *cl = asj_comm_list();
    char lang[16];
    snprintf(lang, sizeof lang, "%s", text_language() ? text_language() : "en");
    static const char *const gms[] = { "none", "push", "required" };
    for (int i = 0; cl && i < cl->nentries; i++) {
        const AcEntry *e = &cl->e[i];
        int update = 0;
        char latest[AC_CAPTURE_MAX + 1], sha[65], host[254];
        asj_comm_info(e->pkg, &update, latest, sha, host);
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "repo", JS_NewString(c, "commercial"));
        JS_SetPropertyStr(c, o, "id", JS_NewString(c, e->pkg));
        JS_SetPropertyStr(c, o, "name", JS_NewString(c, e->name));
        JS_SetPropertyStr(c, o, "summary", JS_NewString(c, ac_summary(e, lang)));
        JS_SetPropertyStr(c, o, "icon", JS_NewBool(c, e->icon_b64 != NULL));
        JS_SetPropertyStr(c, o, "categories", JS_NewArray(c));
        JS_SetPropertyStr(c, o, "license", JS_NewString(c, ""));
        JS_SetPropertyStr(c, o, "author", JS_NewString(c, e->vendor));
        JS_SetPropertyStr(c, o, "added", JS_NewFloat64(c, 0));
        JS_SetPropertyStr(c, o, "updated", JS_NewFloat64(c, (double)cl->updated * 1000));
        JS_SetPropertyStr(c, o, "source", JS_NewString(c, ""));
        JS_SetPropertyStr(c, o, "web", JS_NewString(c, ""));
        JS_SetPropertyStr(c, o, "versions", JS_NewArray(c));
        JSValue x = JS_NewObject(c);
        JS_SetPropertyStr(c, x, "vendor", JS_NewString(c, e->vendor));
        JS_SetPropertyStr(c, x, "trademark", JS_NewString(c, e->tm_owner ? e->tm_owner : ""));
        JS_SetPropertyStr(c, x, "host", JS_NewString(c, e->host));
        JS_SetPropertyStr(c, x, "gms", JS_NewString(c, gms[e->gms]));
        JS_SetPropertyStr(c, x, "gmsReason", JS_NewString(c, e->gms_reason ? e->gms_reason : ""));
        JS_SetPropertyStr(c, x, "fixed", JS_NewBool(c, e->fixed));
        JS_SetPropertyStr(c, x, "latest", JS_NewString(c, latest));
        JS_SetPropertyStr(c, x, "update", JS_NewBool(c, update));
        JS_SetPropertyStr(c, x, "installedSha", JS_NewString(c, sha));
        JS_SetPropertyStr(c, x, "installedHost", JS_NewString(c, host));
        JS_SetPropertyStr(c, o, "commercial", x);
        JS_SetPropertyUint32(c, arr, (uint32_t)(cat->napps + i), o);
    }
    asj_unlock();
    return arr;
}

static JSValue f_categories(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    JSValue o = JS_NewObject(c);
    if (!ensure_init()) return o;
    asj_lock();
    const AsCatalog *cat = asj_catalog();
    for (int i = 0; i < cat->ncats; i++) {
        JSValue had = JS_GetPropertyStr(c, o, cat->cats[i].id);
        if (JS_IsUndefined(had)) JS_SetPropertyStr(c, o, cat->cats[i].id, JS_NewString(c, cat->cats[i].name));
        JS_FreeValue(c, had);
    }
    asj_unlock();
    return o;
}

/* the app (repo, pkg) of the catalog, under the lock (the caller unlocks) */
static const AsApp *app_locked(JSContext *c, int argc, JSValueConst *argv) {
    int r = repo_arg(c, argc, argv, 0);
    const char *pkg = str_arg(c, argc, argv, 1);
    asj_lock();
    const AsApp *a = r >= 0 && pkg && as_pkg_ok(pkg) ? as_find(asj_catalog(), r, pkg) : NULL;
    if (pkg) JS_FreeCString(c, pkg);
    return a;
}

static JSValue f_description(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (!ensure_init()) return JS_NewString(c, "");
    const AsApp *a = app_locked(c, argc, argv);
    JSValue v = JS_NewString(c, a && a->desc ? a->desc : "");
    asj_unlock();
    return v;
}

static JSValue f_screenshots(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (!ensure_init()) return JS_NewInt32(c, 0);
    const AsApp *a = app_locked(c, argc, argv);
    int n = a ? a->nshots : 0;
    asj_unlock();
    return JS_NewInt32(c, n);
}

static JSValue f_asset(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int r = repo_arg(c, argc, argv, 0);
    const char *pkg = str_arg(c, argc, argv, 1), *kind = str_arg(c, argc, argv, 2);
    int32_t n = 0;
    if (argc > 3) JS_ToInt32(c, &n, argv[3]);
    int k = kind && !strcmp(kind, "icon") ? 0 : kind && !strcmp(kind, "shot") ? 1 : -1;
    char err[ASJ_ERR_MAX] = "android.unknownApp";
    int id = r >= 0 && k >= 0 && pkg && ensure_init() ? asj_asset(r, pkg, k, n, err) : 0;
    if (pkg) JS_FreeCString(c, pkg);
    if (kind) JS_FreeCString(c, kind);
    return id ? JS_NewInt32(c, id) : refuse(c, err);
}

/* a versionCode from JS: an integer number 1..2^53, or a string of digits */
static long long code_arg(JSContext *c, JSValueConst v) {
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(c, v);
        long long k = s ? as_code(s) : -1;
        if (s) JS_FreeCString(c, s);
        return k;
    }
    double d = 0;
    if (!JS_IsNumber(v) || JS_ToFloat64(c, &d, v) || d < 1 || d > 9007199254740992.0 || d != (double)(long long)d) return -1;
    return (long long)d;
}

static JSValue f_install(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    /* (ii): the person's own press of Install or Update, never an agent's, a timer's or a remote viewer's */
    if (!js_androidstore_person_now()) return refuse(c, "android.notPerson");
    if (!ensure_init()) return refuse(c, "android.incompatible");
    int r = repo_arg(c, argc, argv, 0);
    const char *pkg = str_arg(c, argc, argv, 1);
    /* "commercial": always the latest, code 0 (the version is the verified APK's); the others a code from the catalog */
    double zero = -1;
    if (r == AS_REPO_COMM && argc > 2 && JS_IsNumber(argv[2]) && JS_ToFloat64(c, &zero, argv[2])) zero = -1;
    long long code = r == AS_REPO_COMM ? (argc < 3 || zero == 0 ? 0 : -1) : argc > 2 ? code_arg(c, argv[2]) : -1;
    char err[ASJ_ERR_MAX] = "android.unknownApp";
    int id = r >= 0 && pkg && (code > 0 || (code == 0 && r == AS_REPO_COMM)) ? asj_install(r, pkg, code, err) : 0;
    if (pkg) JS_FreeCString(c, pkg);
    return id ? JS_NewInt32(c, id) : refuse(c, err);
}

/* microg(on): microG's switch (LordOS-bridge docs/proto/microg-eval.md, X10+/M2): one job installs microG Services and
 * microG Companion from microG's own repository (on), only what is older than its newest ("update"), or removes the ones the
 * Store installed from it (off). Nothing from
 * JS but the word: no repository, package, version or path. Person-only, as install and remove. */
static JSValue f_microg(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (!js_androidstore_person_now()) return refuse(c, "android.notPerson");
    if (!ensure_init()) return refuse(c, "android.incompatible");
    int mode = -1;
    if (argc >= 1 && JS_IsBool(argv[0])) mode = JS_ToBool(c, argv[0]) > 0;
    else if (argc >= 1 && JS_IsString(argv[0])) {
        const char *w = JS_ToCString(c, argv[0]);
        if (w && !strcmp(w, "update")) mode = 2;
        if (w) JS_FreeCString(c, w);
    }
    if (mode < 0) return refuse(c, "android.badArgs");
    char err[ASJ_ERR_MAX] = "android.busy";
    int id = asj_microg(mode, err);
    return id ? JS_NewInt32(c, id) : refuse(c, err);
}

static JSValue f_remove(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (!js_androidstore_person_now()) return refuse(c, "android.notPerson");
    if (!ensure_init()) return refuse(c, "android.notInstalled");
    const char *pkg = str_arg(c, argc, argv, 0);
    char err[ASJ_ERR_MAX] = "android.notInstalled";
    int id = pkg ? asj_remove(pkg, as_pkg_ok(pkg) && droidshare_installed(pkg, NULL), err) : 0;
    if (pkg) JS_FreeCString(c, pkg);
    return id ? JS_NewInt32(c, id) : refuse(c, err);
}

/* the person's Android data (made at its first start, deleted by android-remove) isn't there; not told apart (an error
 * other than "no such file"): it counts as there */
static int data_gone(void) {
    char p[sizeof DROIDA_VAR + 16];
    struct stat st;
    snprintf(p, sizeof p, "%s/%u", DROIDA_VAR, (unsigned)getuid());
    return lstat(p, &st) && errno == ENOENT;
}

static JSValue f_installed(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    JSValue o = JS_NewObject(c);
    if (!ensure_init()) return o;
    if (data_gone()) asj_forget_installed();       /* a removed Android's apps aren't the next one's */
    AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
    int k = all ? asj_installed(all, AS_INSTALLED_MAX) : 0;
    for (int i = 0; i < k; i++) {
        JSValue x = JS_NewObject(c);
        JS_SetPropertyStr(c, x, "versionCode", JS_NewFloat64(c, (double)all[i].code));
        JS_SetPropertyStr(c, x, "repo", JS_NewString(c, all[i].repo));
        JS_SetPropertyStr(c, x, "at", JS_NewFloat64(c, (double)all[i].at));
        JS_SetPropertyStr(c, o, all[i].pkg, x);
    }
    free(all);
    return o;
}

static JSValue f_last_error(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewString(c, last_error);
}

static JSValue f_take(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    JSValue arr = JS_NewArray(c);
    if (!asj_inited()) return arr;
    static AsjEvent ev[64];
    static const char *const kinds[] = { "", "refresh", "asset", "install", "remove", "load", "microg" };
    uint32_t k = 0;
    for (int got; (got = asj_take(ev, 64)) > 0;) {
        for (int i = 0; i < got; i++) {
            const AsjEvent *e = &ev[i];
            JSValue o = JS_NewObject(c);
            JS_SetPropertyStr(c, o, "job", JS_NewInt32(c, e->job));
            JS_SetPropertyStr(c, o, "kind", JS_NewString(c, e->kind > 0 && e->kind <= ASJ_MICROG ? kinds[e->kind] : ""));
            if (e->pkg[0]) JS_SetPropertyStr(c, o, "pkg", JS_NewString(c, e->pkg));
            if (as_origin_id(e->repo)) JS_SetPropertyStr(c, o, "repo", JS_NewString(c, as_origin_id(e->repo)));
            JS_SetPropertyStr(c, o, "state", JS_NewString(c, e->state > 0 ? "done" : e->state < 0 ? "failed" : "progress"));
            if (e->phase[0]) JS_SetPropertyStr(c, o, "phase", JS_NewString(c, e->phase));
            if (e->pct >= 0) JS_SetPropertyStr(c, o, "pct", JS_NewInt32(c, e->pct));
            if (e->file[0]) JS_SetPropertyStr(c, o, "file", JS_NewString(c, e->file));
            if (e->error[0]) JS_SetPropertyStr(c, o, "error", JS_NewString(c, e->error));
            JS_SetPropertyUint32(c, arr, k++, o);
        }
        if (got < 64) break;
    }
    return arr;
}

int js_androidstore_pollfd(void) { return asj_inited() ? asj_wake_fd() : -1; }
void js_androidstore_poll(void) { if (asj_inited()) asj_poll(); }
int js_androidstore_admin_reply(int id, const char *kind, const char *text) { return asj_admin_reply(id, kind, text); }

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("available", 0, f_available),
    JS_CFUNC_DEF("device", 0, f_device),
    JS_CFUNC_DEF("repos", 0, f_repos),
    JS_CFUNC_DEF("setRepo", 2, f_set_repo),
    JS_CFUNC_DEF("refresh", 1, f_refresh),
    JS_CFUNC_DEF("catalog", 0, f_catalog),
    JS_CFUNC_DEF("categories", 0, f_categories),
    JS_CFUNC_DEF("description", 2, f_description),
    JS_CFUNC_DEF("screenshots", 2, f_screenshots),
    JS_CFUNC_DEF("asset", 4, f_asset),
    JS_CFUNC_DEF("install", 3, f_install),
    JS_CFUNC_DEF("remove", 1, f_remove),
    JS_CFUNC_DEF("microg", 1, f_microg),
    JS_CFUNC_DEF("installed", 0, f_installed),
    JS_CFUNC_DEF("lastError", 0, f_last_error),
    JS_CFUNC_DEF("take", 0, f_take),
};

void js_androidstore_register(JSContext *c, JSValue lord) {
    JSValue o = JS_GetPropertyStr(c, lord, "android");
    if (!JS_IsObject(o)) { JS_FreeValue(c, o); o = JS_NewObject(c); JS_SetPropertyStr(c, lord, "android", JS_DupValue(c, o)); }
    JSValue s = JS_GetPropertyStr(c, o, "store");
    if (!JS_IsObject(s)) { JS_FreeValue(c, s); s = JS_NewObject(c); JS_SetPropertyStr(c, o, "store", JS_DupValue(c, s)); }
    JS_SetPropertyFunctionList(c, s, funcs, sizeof funcs / sizeof funcs[0]);
    JS_FreeValue(c, s);
    JS_FreeValue(c, o);
}
