/* js_droidcam.c — the camera for Android apps, for the desktop's own JS (media/mdroidcam.c, docs/ANDROID-CAMERA.md;
 * AGENTS.md). Never in an isolated app's context.
 *
 *   lord.android.camera()            → { on, lend, lent, writer, device, missing, why, camera, chosen, trouble, supported }:
 *                                      mdroidcam.h mdroidcam_status, and whether the installed lord-droid can lend one
 *   lord.android.cameraLent(on)      root's android-camera answered: the device is lent to the Android that runs now, or
 *                                    returned. It opens nothing by itself: the camera also needs the person's switch
 *                                    (the camera permission of "android", lord.perms), a reader and the rest
 *   lord.android.cameraChoose(name)  which camera, by its name ('' the first one): refused to an AI agent's input
 *                                    (hands.h hands_capture_on_refused); throws camera.invalid for what isn't a name */
#include "js_droidcam.h"
#include "js.h"
#include "js_err.h"
#include "../droid/droid_admin.h"
#include "../hands/hands.h"
#include "../media/mdroidcam.h"

#include <string.h>
#include <sys/stat.h>

/* whether the installed lord-droid has the command; looked up again only when the program changes */
static int supported(void) {
    static struct stat seen;
    static int known = -1;
    struct stat st;
    if (lstat(DROIDA_PROG, &st) || !S_ISREG(st.st_mode)) return 0;
    if (known < 0 || st.st_ino != seen.st_ino || st.st_size != seen.st_size || st.st_mtim.tv_sec != seen.st_mtim.tv_sec ||
        st.st_mtim.tv_nsec != seen.st_mtim.tv_nsec) {
        known = droida_prog_camera(DROIDA_PROG);
        seen = st;
    }
    return known;
}

static JSValue f_camera(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char json[1024];
    if (mdroidcam_status(json, sizeof json)) return JS_NULL;
    JSValue o = JS_ParseJSON(c, json, strlen(json), "<android camera>");
    if (JS_IsObject(o)) JS_SetPropertyStr(c, o, "supported", JS_NewBool(c, supported()));
    return o;
}

static JSValue f_lent(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    mdroidcam_lent(argc > 0 && JS_ToBool(c, argv[0]) == 1);
    return JS_UNDEFINED;
}

static JSValue f_choose(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsString(argv[0])) return js_throw_code(c, "camera.invalid", NULL);
    const char *s = JS_ToCString(c, argv[0]);
    if (!s) return JS_EXCEPTION;
    int same = !strcmp(s, mdroidcam_chosen());      /* the shell says it again at every start and change of settings */
    int no = !same && hands_capture_on_refused(0, 1, js_run_origin());
    int r = no ? 0 : mdroidcam_choose(s);
    JS_FreeCString(c, s);
    if (no) return js_throw_code(c, "hands.refused", NULL);
    return r ? js_throw_code(c, "camera.invalid", NULL) : JS_TRUE;
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("camera", 0, f_camera),
    JS_CFUNC_DEF("cameraLent", 1, f_lent),
    JS_CFUNC_DEF("cameraChoose", 1, f_choose),
};

void js_droidcam_register(JSContext *c, JSValue lord) {
    JSValue o = JS_GetPropertyStr(c, lord, "android");
    if (!JS_IsObject(o)) {
        JS_FreeValue(c, o);
        o = JS_NewObject(c);
        JS_SetPropertyStr(c, lord, "android", JS_DupValue(c, o));
    }
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_FreeValue(c, o);
}
