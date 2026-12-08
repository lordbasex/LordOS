/* js_android.c — lord.android: Files' "Share with an Android app" (S4 and S6 of LordOS-bridge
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
 * Paths are checked on the worker as a drop's are (canonical, regular, in the home or the person's mounts, never
 * protected); no path, file or descriptor of the caller's reaches Android. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "js_android.h"
#include "../droid/droidshare.h"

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

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("share", 2, f_share),
    JS_CFUNC_DEF("shareTargets", 1, f_share_targets),
};

/* lord.android may already hold other members (js_droidsys.c): they are kept, whichever registers first */
void js_android_register(JSContext *c, JSValue lord) {
    JSValue o = JS_GetPropertyStr(c, lord, "android");
    if (!JS_IsObject(o)) { JS_FreeValue(c, o); o = JS_NewObject(c); JS_SetPropertyStr(c, lord, "android", JS_DupValue(c, o)); }
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_FreeValue(c, o);
}
