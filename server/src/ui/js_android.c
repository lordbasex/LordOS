/* js_android.c — lord.android: Files' "Share with an Android app" (S4 and S6 of LordBridge's
 * docs/proto/android-share-dnd.md, approved by the maintainer on 2026-12-07; droid/droidshare.h). Theme realm only: the
 * broker has no lord.android, a community theme's realm refuses it (jst_policy), and hands_native_guard refuses both
 * calls while an AI agent's input is the last input (S7: agents never share with Android apps).
 *
 *   lord.android.share(pkg, [path, …])     → { req } (its answer through __lordFsReply: { ok: true, pkg, files } or
 *                                           { ok: false, why, pkg }) or { why } at once. lord-server copies the files
 *                                           into ~/Android/From LordOS/<drop-id>/ and runs `lord-droid-wm share <pkg>
 *                                           <drop-id>`; pkg must be an installed Android app.
 *   lord.android.shareTargets([path, …])   → { req } ({ packages: [...] } or { why }) or { why }: the installed Android
 *                                           apps whose SEND handlers take these files' types (LordOS's content sniff),
 *                                           as Android answers `lord-droid-wm share-targets`.
 *   lord.android.info(pkg)                 → { req } ({ ok, code } or { ok: false, why }) or { why }: Android's App info
 *                                           screen for an installed app (`lord-droid-wm info <pkg>`; person-only)
 *   lord.android.applySettings({ locale, tz, dark, accent })
 *                                         → the same: LordOS's own settings into Android (`lord-droid-wm apply-settings
 *                                           k=v…`, the strict grammar of droidshare.h; person-only)
 *   lord.android.gamepads(on)              → true: the person's switch "Game controllers" (person-only; docs/ANDROID-CONTROLLERS.md)
 *   lord.android.sync()                    → the same: `lord-droid-wm sync` (the launcher entries and icons from
 *                                           Android's list, through the control socket)
 * (decision B, approved 2026-12-08: lord-droid-wm talks to the person's control socket of the running Android.)
 * Paths are checked on the worker as a drop's are (canonical, regular, in the home or the person's mounts, never
 * protected); no path, file or descriptor of the caller's reaches Android. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "js_android.h"
#include "../droid/droidshare.h"
#include "../droid/pads.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the array's strings, NUL-separated, into a new buffer; their count, or -1 (not an array of 1..DSH_MAX_FILES strings) */
static int paths_of(JSContext *c, JSValueConst arr, char **out) {
    *out = NULL;
    if (!JS_IsArray(c, arr)) return -1;
    JSValue lv = JS_GetPropertyStr(c, arr, "length");
    int32_t n = 0;
    JS_ToInt32(c, &n, lv);
    JS_FreeValue(c, lv);
    if (n < 1 || n > DSH_MAX_FILES) return n < 1 ? 0 : DSH_MAX_FILES + 1;
    size_t cap = 0, o = 0;
    char *buf = NULL;
    for (int i = 0; i < n; i++) {
        JSValue v = JS_GetPropertyUint32(c, arr, (uint32_t)i);
        if (!JS_IsString(v)) { JS_FreeValue(c, v); free(buf); return -1; }
        size_t len = 0;
        const char *s = JS_ToCStringLen(c, &len, v);
        JS_FreeValue(c, v);
        if (!s || len == 0 || len >= 4096 || memchr(s, 0, len)) { if (s) JS_FreeCString(c, s); free(buf); return -1; }
        if (o + len + 1 > cap) {
            cap = (o + len + 1) * 2;
            char *nb = realloc(buf, cap);
            if (!nb) { JS_FreeCString(c, s); free(buf); return -1; }
            buf = nb;
        }
        memcpy(buf + o, s, len + 1);
        o += len + 1;
        JS_FreeCString(c, s);
    }
    *out = buf;
    return n;
}

static JSValue answer(JSContext *c, int req, int why) {
    JSValue o = JS_NewObject(c);
    if (req > 0) JS_SetPropertyStr(c, o, "req", JS_NewInt32(c, req));
    else JS_SetPropertyStr(c, o, "why", JS_NewString(c, dsh_why_word(why)));
    return o;
}

static JSValue f_share(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 2 || !JS_IsString(argv[0])) return answer(c, -1, DSH_E_APP);
    const char *pkg = JS_ToCString(c, argv[0]);
    char *paths = NULL;
    int n = paths_of(c, argv[1], &paths), why = DSH_E_NONE, req = -1;
    if (n > DSH_MAX_FILES) why = DSH_E_COUNT;
    else if (n > 0 && pkg) req = droidshare_start(pkg, paths, n, &why);
    if (pkg) JS_FreeCString(c, pkg);
    free(paths);
    return answer(c, req, why);
}

static JSValue f_share_targets(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char *paths = NULL;
    int n = argc >= 1 ? paths_of(c, argv[0], &paths) : -1, why = DSH_E_NONE, req = -1;
    if (n > DSH_MAX_FILES) why = DSH_E_COUNT;
    else if (n > 0) req = droidshare_targets(paths, n, &why);
    free(paths);
    return answer(c, req, why);
}

static JSValue verb_answer(JSContext *c, const char *words) {
    int why = DSH_OK, req = droidshare_verb(words, &why);
    return answer(c, req, why);
}

static JSValue f_info(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsString(argv[0])) return answer(c, -1, DSH_E_APP);
    const char *pkg = JS_ToCString(c, argv[0]);
    char words[DSH_PKG_MAX + 16];
    int ok = pkg && dsh_pkg_ok(pkg);
    if (ok) snprintf(words, sizeof words, "info %s", pkg);
    if (pkg) JS_FreeCString(c, pkg);
    return ok ? verb_answer(c, words) : answer(c, -1, DSH_E_APP);
}

static JSValue f_sync(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return verb_answer(c, "sync");
}

/* { locale, tz, dark, accent }: each optional; strings checked by droidshare.h's grammar (dark: a boolean) */
static JSValue f_apply_settings(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsObject(argv[0])) return answer(c, -1, DSH_E_APP);
    char words[400];
    size_t o = (size_t)snprintf(words, sizeof words, "apply-settings");
    int n = 0, bad = 0;
    static const char *const keys[] = { "locale", "tz", "accent" };
    for (int i = 0; i < 3 && !bad; i++) {
        JSValue v = JS_GetPropertyStr(c, argv[0], keys[i]);
        if (JS_IsString(v)) {
            const char *sv = JS_ToCString(c, v);
            char kv[128];
            if (sv && strlen(sv) < 100) {
                snprintf(kv, sizeof kv, "%s=%s", keys[i], sv);
                if (dsh_setting_ok(kv) && o + strlen(kv) + 2 < sizeof words) { o += (size_t)snprintf(words + o, sizeof words - o, " %s", kv); n++; }
                else bad = 1;
            } else bad = 1;
            if (sv) JS_FreeCString(c, sv);
        } else if (!JS_IsUndefined(v) && !JS_IsNull(v)) bad = 1;
        JS_FreeValue(c, v);
    }
    JSValue d = JS_GetPropertyStr(c, argv[0], "dark");
    if (JS_IsBool(d)) { o += (size_t)snprintf(words + o, sizeof words - o, " dark=%d", JS_ToBool(c, d) ? 1 : 0); n++; }
    else if (!JS_IsUndefined(d) && !JS_IsNull(d)) bad = 1;
    JS_FreeValue(c, d);
    if (bad || !n) return answer(c, -1, DSH_E_APP);
    return verb_answer(c, words);
}

/* gamepads(on): the person's switch "Game controllers" (droid/pads.h). Nothing about a controller is ever answered. */
static JSValue f_gamepads(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsBool(argv[0])) return JS_ThrowTypeError(c, "gamepads: true or false");
    pads_enable(JS_ToBool(c, argv[0]));
    return JS_TRUE;
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("share", 2, f_share),
    JS_CFUNC_DEF("shareTargets", 1, f_share_targets),
    JS_CFUNC_DEF("info", 1, f_info),
    JS_CFUNC_DEF("applySettings", 1, f_apply_settings),
    JS_CFUNC_DEF("sync", 0, f_sync),
    JS_CFUNC_DEF("gamepads", 1, f_gamepads),
};

/* lord.android may already hold other members (js_droidsys.c): they are kept, whichever registers first */
void js_android_register(JSContext *c, JSValue lord) {
    JSValue o = JS_GetPropertyStr(c, lord, "android");
    if (!JS_IsObject(o)) { JS_FreeValue(c, o); o = JS_NewObject(c); JS_SetPropertyStr(c, lord, "android", JS_DupValue(c, o)); }
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_FreeValue(c, o);
}
