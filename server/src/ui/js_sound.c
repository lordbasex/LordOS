/* js_sound.c — lord.sound: outputs, inputs and per-app volume (PipeWire client in
 * sound/snd.c). It launches nothing and touches no files: it only talks to the user's sound server.
 * Each command validates its type and index; changes arrive later as a "state" event to
 * __lordSound (see docs/SOUND.md). */
#include "js_sound.h"
#include "js.h"
#include "../droid/droidagent.h"
#include "../hands/hands.h"
#include "../fw/rules.h"
#include "../sec/perms.h"
#include "../sec/restrict.h"
#include "../sound/snd.h"

#include <stdlib.h>
#include <string.h>

/* "sink" | "source" | "input" | "output" → SND_* (-1 otherwise) */
static int arg_kind(JSContext *c, JSValueConst v) {
    const char *s = JS_ToCString(c, v);
    int k = -1;
    if (s) {
        if (!strcmp(s, "sink")) k = SND_SINK;
        else if (!strcmp(s, "source")) k = SND_SOURCE;
        else if (!strcmp(s, "input")) k = SND_INPUT;
        else if (!strcmp(s, "output")) k = SND_OUTPUT;
        JS_FreeCString(c, s);
    }
    return k;
}

static int arg_index(JSContext *c, JSValueConst v, uint32_t *out) {
    double d;
    if (!JS_IsNumber(v) || JS_ToFloat64(c, &d, v) || d < 0 || d > 0xfffffffe || d != (double)(uint32_t)d) return -1;
    *out = (uint32_t)d;
    return 0;
}

/* Short string without control characters (device and port names). */
static const char *arg_name(JSContext *c, JSValueConst v) {
    const char *s = JS_ToCString(c, v);
    if (!s) return NULL;
    size_t n = strlen(s);
    int ok = n > 0 && n < 256;
    for (size_t i = 0; ok && i < n; i++) if ((unsigned char)s[i] < 0x20) ok = 0;
    if (!ok) { JS_FreeCString(c, s); return NULL; }
    return s;
}

static JSValue f_state(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    char *j = snd_state_json();
    if (!j) return JS_NULL;
    JSValue v = JS_ParseJSON(c, j, strlen(j), "<sound>");
    free(j);
    return v;
}

/* setVolume(kind, index, level | [per channel]): 1 = 100 %, up to 1.5.
 * (Hands, review 2026-12-05) a microphone, or an app's recording, raised from silence is turned on, like un-muting:
 * refused under an agent's input (hands.h hands_capture_on_refused); lowering, and anything of an output or an app
 * that plays, is never refused */
static JSValue f_set_volume(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t idx;
    int kind = argc >= 3 ? arg_kind(c, argv[0]) : -1;
    if (kind < 0 || arg_index(c, argv[1], &idx)) return JS_FALSE;
    if (JS_IsNumber(argv[2])) {
        double v;
        if (JS_ToFloat64(c, &v, argv[2])) return JS_FALSE;
        if (hands_capture_on_refused(0, (kind == SND_SOURCE || kind == SND_OUTPUT) && snd_level_from_zero(kind, idx, &v, 1), js_run_origin())) return JS_FALSE;
        return JS_NewBool(c, snd_set_level(kind, idx, v) == 0);
    }
    if (!JS_IsArray(c, argv[2])) return JS_FALSE;
    double vol[32];
    int n = 0;
    JSValue len = JS_GetPropertyStr(c, argv[2], "length");
    int32_t l = 0;
    JS_ToInt32(c, &l, len);
    JS_FreeValue(c, len);
    if (l < 1 || l > 32) return JS_FALSE;
    for (; n < l; n++) {
        JSValue e = JS_GetPropertyUint32(c, argv[2], (uint32_t)n);
        int bad = !JS_IsNumber(e) || JS_ToFloat64(c, &vol[n], e);
        JS_FreeValue(c, e);
        if (bad) return JS_FALSE;
    }
    if (hands_capture_on_refused(0, (kind == SND_SOURCE || kind == SND_OUTPUT) && snd_level_from_zero(kind, idx, vol, n), js_run_origin())) return JS_FALSE;
    return JS_NewBool(c, snd_set_volume(kind, idx, vol, n) == 0);
}

static JSValue f_set_mute(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t idx;
    int kind = argc >= 3 ? arg_kind(c, argv[0]) : -1;
    if (kind < 0 || arg_index(c, argv[1], &idx)) return JS_FALSE;
    /* (Hands, hands.h hands_capture_on_refused) a muted microphone, or an app's muted recording, is not un-muted by an
     * AI agent's input; muting is never refused, nor anything of an output */
    if (hands_capture_on_refused(0, (kind == SND_SOURCE || kind == SND_OUTPUT) && !JS_ToBool(c, argv[2]), js_run_origin())) return JS_FALSE;
    /* the person's word on an Android recording an agent set off; an agent's mute isn't, or it could be undone elsewhere */
    if (kind == SND_OUTPUT && !droidagent_asks()) snd_android_person(idx);
    return JS_NewBool(c, snd_set_mute(kind, idx, JS_ToBool(c, argv[2])) == 0);
}

static JSValue f_set_default(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    int kind = argc >= 2 ? arg_kind(c, argv[0]) : -1;
    if (kind != SND_SINK && kind != SND_SOURCE) return JS_FALSE;
    /* another default microphone is another capture source for everything that records from the default one */
    if (hands_capture_on_refused(0, kind == SND_SOURCE, js_run_origin())) return JS_FALSE;
    const char *name = arg_name(c, argv[1]);
    if (!name) return JS_FALSE;
    int ok = snd_set_default(kind, name) == 0;
    JS_FreeCString(c, name);
    return JS_NewBool(c, ok);
}

static JSValue f_set_port(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t idx;
    int kind = argc >= 3 ? arg_kind(c, argv[0]) : -1;
    if ((kind != SND_SINK && kind != SND_SOURCE) || arg_index(c, argv[1], &idx)) return JS_FALSE;
    if (hands_capture_on_refused(0, kind == SND_SOURCE, js_run_origin())) return JS_FALSE;       /* another input of that device (its line in) */
    const char *port = arg_name(c, argv[2]);
    if (!port) return JS_FALSE;
    int ok = snd_set_port(kind, idx, port) == 0;
    JS_FreeCString(c, port);
    return JS_NewBool(c, ok);
}

/* move("input", app, output) or move("output", app, input) */
static JSValue f_move(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t idx, dev;
    int kind = argc >= 3 ? arg_kind(c, argv[0]) : -1;
    if ((kind != SND_INPUT && kind != SND_OUTPUT) || arg_index(c, argv[1], &idx) || arg_index(c, argv[2], &dev)) return JS_FALSE;
    if (hands_capture_on_refused(0, kind == SND_OUTPUT, js_run_origin())) return JS_FALSE;       /* an app's recording moved to another microphone */
    return JS_NewBool(c, snd_move(kind, idx, dev) == 0);
}

/* setProfile(card, profile): a card's profile: a card of the state's "cards" and one of that card's own "profiles"
 * (a headset's high fidelity or headset mode, issue #78; a built-in card's output mode, issue #332). */
static JSValue f_set_profile(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t idx;
    if (argc < 2 || arg_index(c, argv[0], &idx)) return JS_FALSE;
    const char *profile = arg_name(c, argv[1]);
    if (!profile) return JS_FALSE;
    /* (Hands, review 2026-12-05) another profile with any input (a headset's headset mode, a card's "with microphone",
     * the same number of inputs from another device) brings up a capture source: refused under an agent's input, by
     * the card's own profile data (sndcard.h snd_cards_adds_inputs); outputs only, "off", or the active profile again
     * is never refused */
    if (hands_capture_on_refused(0, snd_profile_adds_inputs(idx, profile), js_run_origin())) { JS_FreeCString(c, profile); return JS_FALSE; }
    int ok = snd_set_profile(idx, profile) == 0;
    JS_FreeCString(c, profile);
    return JS_NewBool(c, ok);
}

/* meter(input index) turns the meter on ("peak" events); meter(-1) or meter() turns it off. */
#define BUILTIN_FWID "lordos"           /* LordOS's own apps' firewall id (docs/FIREWALL.md), as js_media.c */
/* meter(source[, app]): app, when given, is the app the level is shown for: it must have the microphone's permission, LordOS's
 * apps must not be restricted from the microphone in the firewall, and the source must be a microphone. It only narrows the call: Settings →
 * Sound, which shows the level of the computer's own inputs, gives none. */
static JSValue f_meter(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t idx = 0xffffffffu;
    if (argc >= 1 && JS_IsNumber(argv[0])) {
        double d;
        JS_ToFloat64(c, &d, argv[0]);
        if (d >= 0 && arg_index(c, argv[0], &idx)) return JS_FALSE;
    }
    /* the meter is a capture stream on that microphone (only its peak comes out): turning it on is never an AI agent's
     * input (hands.h hands_capture_on_refused); turning it off is never refused */
    if (hands_capture_on_refused(0, idx != 0xffffffffu, js_run_origin())) return JS_FALSE;
    if (idx != 0xffffffffu && argc > 1 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
        const char *app = arg_name(c, argv[1]);
        int ok = app && perm_get_builtin(app, PERM_MICROPHONE) == PERM_ALLOW && !restrict_blocks(BUILTIN_FWID, FW_R_NO_MIC) && snd_index_is_input(idx);
        if (app) JS_FreeCString(c, app);
        if (!ok) return JS_FALSE;
    }
    return JS_NewBool(c, snd_meter(idx) == 0);
}

/* spectrum(kind, index): what the sound wave widget listens to, one at a time. kind "sink" (the desktop:
 * what an output plays), "input" (one app playing: its index) or "source" (a microphone); no index or -1 =
 * the default output or input (not for "input"). spectrum() or spectrum(null) turns it off. Only band
 * levels come out (sound/spectrum.c), drawn by <SoundWave> nodes in C: JS never gets the sound. */
static JSValue f_spectrum(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || JS_IsNull(argv[0]) || JS_IsUndefined(argv[0])) return JS_NewBool(c, snd_spectrum(-1, 0xffffffffu) == 0);
    int kind = arg_kind(c, argv[0]);
    if (kind != SND_SINK && kind != SND_SOURCE && kind != SND_INPUT) return JS_FALSE;
    uint32_t idx = 0xffffffffu;
    if (argc >= 2 && JS_IsNumber(argv[1])) {
        double d;
        JS_ToFloat64(c, &d, argv[1]);
        if (d >= 0 && arg_index(c, argv[1], &idx)) return JS_FALSE;
    }
    /* a microphone's wave is a capture stream on it (only band levels come out): never turned on by an AI agent's
     * input; what an output or an app plays is not a microphone */
    if (hands_capture_on_refused(0, kind == SND_SOURCE, js_run_origin())) return JS_FALSE;
    return JS_NewBool(c, snd_spectrum(kind, idx) == 0);
}

static JSValue f_play(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    const char *name = arg_name(c, argv[0]);
    if (!name) return JS_FALSE;
    int ok = snd_play(name) == 0;
    JS_FreeCString(c, name);
    return JS_NewBool(c, ok);
}

/* lord.sound.scheme(name, [[freq, ms], …]): a theme's sound for "startup", "notify", "error" or "emptyTrash" as plain
 * notes (snd_set_scheme checks them); an empty list or null puts LordOS's back. Numbers only: no file is read. */
static JSValue f_scheme(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    const char *name = arg_name(c, argv[0]);
    if (!name) return JS_FALSE;
    float freq[SND_SCHEME_NOTES], ms[SND_SCHEME_NOTES];
    int n = 0, ok = 1;
    if (argc > 1 && JS_IsArray(c, argv[1])) {
        JSValue lv = JS_GetPropertyStr(c, argv[1], "length");
        int64_t len = 0;
        JS_ToInt64(c, &len, lv);
        JS_FreeValue(c, lv);
        if (len > SND_SCHEME_NOTES) ok = 0;
        for (int64_t k = 0; ok && k < len; k++) {
            JSValue note = JS_GetPropertyUint32(c, argv[1], (uint32_t)k);
            double f = -1, d = -1;
            if (JS_IsArray(c, note)) {
                JSValue a = JS_GetPropertyUint32(c, note, 0), b = JS_GetPropertyUint32(c, note, 1);
                if (JS_IsNumber(a)) JS_ToFloat64(c, &f, a);
                if (JS_IsNumber(b)) JS_ToFloat64(c, &d, b);
                JS_FreeValue(c, a);
                JS_FreeValue(c, b);
            }
            JS_FreeValue(c, note);
            if (f < 0 || d < 0) { ok = 0; break; }
            freq[n] = (float)f;
            ms[n] = (float)d;
            n++;
        }
    }
    ok = ok && snd_set_scheme(name, freq, ms, n) == 0;
    JS_FreeCString(c, name);
    return JS_NewBool(c, ok);
}

static const JSCFunctionListEntry sound_funcs[] = {
    JS_CFUNC_DEF("scheme", 2, f_scheme),
    JS_CFUNC_DEF("state", 0, f_state),
    JS_CFUNC_DEF("setVolume", 3, f_set_volume),
    JS_CFUNC_DEF("setMute", 3, f_set_mute),
    JS_CFUNC_DEF("setDefault", 2, f_set_default),
    JS_CFUNC_DEF("setPort", 3, f_set_port),
    JS_CFUNC_DEF("move", 3, f_move),
    JS_CFUNC_DEF("setProfile", 2, f_set_profile),
    JS_CFUNC_DEF("meter", 2, f_meter),
    JS_CFUNC_DEF("play", 1, f_play),
    JS_CFUNC_DEF("spectrum", 2, f_spectrum),
};

void js_sound_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, sound_funcs, sizeof sound_funcs / sizeof sound_funcs[0]);
    JS_SetPropertyStr(c, lord, "sound", o);
}
