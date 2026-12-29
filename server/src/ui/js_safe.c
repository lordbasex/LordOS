/* js_safe.c — lord.safe, the desktop's natives for safes (docs/ENCRYPTED-DISKS.md part A). The contract, with every member,
 * answer and event, is sdk/safenative.js's; the work is safe/safe.c's.
 *
 * Only the desktop's own context has it: not an isolated app (Passwords gets rows and ask through the broker, sec/brokersafe.c),
 * not a community theme's (jst_policy has no rule for it: refused), not the login screen. A password, a PIN or a typed recovery
 * key comes only as a secret field's handle, read here in C into the request and wiped whatever the answer; a string in its
 * place is refused. The recovery key of a new safe is the one secret given back, to be shown once.
 *
 * All but list, wasOpen, outside, cancel and publish are the person's only: hands.c's hands_native_guard, and again here, whatever the run. */
#include "js_safe.h"
#include "js_err.h"
#include "../hands/hands.h"
#include "../fsasync.h"
#include "../safe/safe.h"
#include "../safe/saferescue.h"
#include "../safe/safelist.h"
#include "../safe/safewait.h"
#include "../sec/brokersafe.h"
#include "../secret/secfield.h"

#include <unistd.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define PASSWORD_MIN 8                          /* sdk/safemodel.js's; characters */

typedef struct {
    SafeReq r;
    const char *const *names; int n;
    int id;
} Take;

/* the fields' texts, once: compared, measured and handed on inside this call */
static void take(const char *const *text, const size_t *bytes, void *ctx) {
    Take *t = ctx;
    SafeSecret s[8];
    int k = 0, pw = -1, rep = -1;
    for (int i = 0; i < t->n; i++) {
        if (!strcmp(t->names[i], "password")) pw = i;
        if (!strcmp(t->names[i], "repeat")) { rep = i; continue; }      /* compared, never sent */
        if (bytes[i]) s[k++] = (SafeSecret){ t->names[i], text[i], bytes[i] };
    }
    if (!t->r.no && (t->r.what == SAFE_CREATE || t->r.what == SAFE_ADD) && t->r.password) {
        size_t chars = 0;
        for (size_t i = 0; pw >= 0 && i < bytes[pw]; i++) chars += ((unsigned char)text[pw][i] & 0xc0) != 0x80;
        if (chars < PASSWORD_MIN) t->r.no = "short";
        else if (rep < 0 || bytes[rep] != bytes[pw] || memcmp(text[rep], text[pw], bytes[pw])) t->r.no = "mismatch";
    }
    t->r.secret = s;
    t->r.nsecret = k;
    t->id = safe_request(&t->r);
    t->r.secret = NULL;
}

static int one_of(const char *s, const char *const *l) { for (int i = 0; s && l[i]; i++) if (!strcmp(s, l[i])) return 1; return 0; }

/* the members of obj are among allowed (NULL-terminated), else -1 */
static int members(JSContext *c, JSValueConst obj, const char *const *allowed) {
    JSPropertyEnum *p = NULL;
    uint32_t n = 0;
    if (!JS_IsObject(obj) || JS_GetOwnPropertyNames(c, &p, &n, obj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY)) return -1;
    int bad = 0;
    for (uint32_t i = 0; i < n; i++) {
        const char *k = JS_AtomToCString(c, p[i].atom);
        bad |= !one_of(k, allowed);
        if (k) JS_FreeCString(c, k);
        JS_FreeAtom(c, p[i].atom);
    }
    js_free(c, p);
    return bad ? -1 : 0;
}

static char *str_of(JSContext *c, JSValueConst o, const char *k, int *bad) {
    JSValue v = JS_GetPropertyStr(c, o, k);
    char *out = NULL;
    if (JS_IsString(v)) { const char *s = JS_ToCString(c, v); out = s ? strdup(s) : NULL; if (s) JS_FreeCString(c, s); }
    else if (!JS_IsUndefined(v) && !JS_IsNull(v)) *bad = 1;
    JS_FreeValue(c, v);
    return out;
}
static double num_of(JSContext *c, JSValueConst o, const char *k, double def) { JSValue v = JS_GetPropertyStr(c, o, k); double d = def; if (JS_IsNumber(v)) JS_ToFloat64(c, &d, v); JS_FreeValue(c, v); return d; }
static int bool_of(JSContext *c, JSValueConst o, const char *k) { JSValue v = JS_GetPropertyStr(c, o, k); int b = JS_ToBool(c, v) > 0; JS_FreeValue(c, v); return b; }

static const char *const WAYS[] = { "password", "key", "recovery", NULL };
static const char *const OPENS[] = { "password", "key", "recovery", "passwords", NULL };
static const char *const KINDS[] = { "password", "key", NULL };
#define PROOFS "proofPassword", "proofRecovery", "proofPin"
static const struct { int what; const char *json[6], *fields[8]; int nargs; } CALL[] = {
    [SAFE_INFO] = { SAFE_INFO, { NULL }, { NULL }, 1 },
    [SAFE_CREATE] = { SAFE_CREATE, { "size", "password", "key", "keep", NULL }, { "password", "repeat", "pin", NULL }, 3 },
    [SAFE_OPEN] = { SAFE_OPEN, { "way", NULL }, { "password", "recovery", "pin", NULL }, 3 },
    [SAFE_CLOSE] = { SAFE_CLOSE, { NULL }, { NULL }, 1 },
    [SAFE_DROP] = { SAFE_DROP, { NULL }, { NULL }, 1 },
    [SAFE_ADD] = { SAFE_ADD, { "kind", "label", "proof", NULL }, { "password", "repeat", "pin", PROOFS, NULL }, 3 },
    [SAFE_REMOVE] = { SAFE_REMOVE, { "id", "proof", NULL }, { PROOFS, NULL }, 3 },
    [SAFE_NEWRECOVERY] = { SAFE_NEWRECOVERY, { "proof", NULL }, { PROOFS, NULL }, 3 },
    [SAFE_SHRINK] = { SAFE_SHRINK, { "way", "to", NULL }, { "password", "recovery", "pin", NULL }, 3 },
    [SAFE_RESCUE] = { SAFE_RESCUE, { "way", "to", "cloud", "unknown", NULL }, { "password", "recovery", "pin", NULL }, 3 },
};

/* the person's own call? An agent's is refused at every level (docs/HANDS.md) */
static int agents(void) { return hands_delivering() || hands_agent_owns_input(); }

static JSValue f_call(JSContext *c, JSValueConst t, int argc, JSValueConst *argv, int what) {
    (void)t;
    int32_t h[8];
    const char *name[8];
    int n = 0, bad = argc < CALL[what].nargs || !JS_IsString(argv[0]);
    /* the handles first: whatever else is wrong, the fields end wiped and closed */
    JSValueConst f = argc > 2 ? argv[2] : JS_UNDEFINED;
    if (CALL[what].fields[0] && !bad) {
        if (members(c, f, CALL[what].fields)) bad = 1;
        for (int i = 0; CALL[what].fields[i] && JS_IsObject(f); i++) {
            JSValue v = JS_GetPropertyStr(c, f, CALL[what].fields[i]);
            int32_t x = 0;
            if (JS_IsNumber(v) && !JS_ToInt32(c, &x, v) && x > 0) { h[n] = x; name[n++] = CALL[what].fields[i]; }
            else if (!JS_IsUndefined(v)) bad = 1;             /* a string is never a password here */
            JS_FreeValue(c, v);
        }
    }
    JSValue a = JS_UNDEFINED;
    if (!bad && CALL[what].json[0]) {
        size_t jl = 0;
        const char *j = JS_IsString(argv[1]) ? JS_ToCStringLen(c, &jl, argv[1]) : NULL;
        a = j && jl <= 4096 ? JS_ParseJSON(c, j, jl, "<safe>") : JS_UNDEFINED;
        if (j) JS_FreeCString(c, j);
        if (JS_IsException(a)) { JS_FreeValue(c, JS_GetException(c)); a = JS_UNDEFINED; }
        bad = members(c, a, CALL[what].json) != 0;
    }
    Take k = { .r = { .what = what }, .names = name, .n = n };
    char *way = NULL, *proof = NULL, *label = NULL, *wid = NULL, *to = NULL;
    const char *path = bad ? NULL : JS_ToCString(c, argv[0]);
    if (!bad && CALL[what].json[0]) {
        way = str_of(c, a, what == SAFE_OPEN || what == SAFE_SHRINK || what == SAFE_RESCUE ? "way" : "kind", &bad);
        to = str_of(c, a, "to", &bad);
        proof = str_of(c, a, "proof", &bad);
        label = str_of(c, a, "label", &bad);
        wid = str_of(c, a, "id", &bad);
        if (((what == SAFE_OPEN || what == SAFE_SHRINK || what == SAFE_RESCUE) && !one_of(way, OPENS)) || ((what == SAFE_SHRINK || what == SAFE_RESCUE) && !to) || (what == SAFE_ADD && !one_of(way, KINDS)) || (what >= SAFE_ADD && what <= SAFE_NEWRECOVERY && !one_of(proof, WAYS)) ||
            (what == SAFE_REMOVE && !wid)) bad = 1;
        k.r.size = num_of(c, a, "size", 0);
        k.r.password = what == SAFE_ADD ? way && !strcmp(way, "password") : bool_of(c, a, "password");
        k.r.key = bool_of(c, a, "key");
        k.r.keep = bool_of(c, a, "keep");
        k.r.cloud = bool_of(c, a, "cloud");
        k.r.unknown = bool_of(c, a, "unknown");
        if (what == SAFE_CREATE && !k.r.password && !k.r.key) bad = 1;
    }
    JS_FreeValue(c, a);
    int agent = agents();
    if (!bad && !agent && path) {
        k.r.path = path; k.r.way = way; k.r.proof = proof; k.r.label = label; k.r.id = wid; k.r.to = to;
        /* a password that isn't there fails as "short", and a field that lord-server had wiped (its five minutes) as "wrong" */
        if (!n) take(NULL, NULL, &k);
        else if (secfield_take_all(h, n, take, &k)) { k.r.no = k.r.password ? "short" : "wrong"; k.id = safe_request(&k.r); }
    } else for (int i = 0; i < n; i++) secfield_close(h[i]);
    if (path) JS_FreeCString(c, path);
    free(way); free(proof); free(label); free(wid); free(to);
    if (agent) return js_throw_code(c, "hands.refused", NULL);
    if (bad) return js_throw_code(c, "sys.badArgument", NULL);
    return JS_NewInt32(c, k.id);
}

static JSValue f_list(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *j = safe_list_json();
    JSValue v = j ? JS_ParseJSON(c, j, strlen(j), "<safe>") : JS_NewArray(c);
    free(j);
    return v;
}

/* what came out of damaged safes and the person hasn't said what to do with; and that they have, and it stays */
static JSValue f_rescued(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *j = saferescue_json();
    JSValue v = j ? JS_ParseJSON(c, j, strlen(j), "<safe>") : JS_NewArray(c);
    free(j);
    return v;
}
static JSValue f_keep_rescued(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (agents()) return js_throw_code(c, "hands.refused", NULL);
    const char *p = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    if (p) { saferescue_forget(p); JS_FreeCString(c, p); }
    return JS_UNDEFINED;
}
static JSValue f_was_open(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, safelist_was_open()); }
static JSValue f_outside(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t n = 0;
    const char *p = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &n, argv[0]) : NULL;
    int r = p && strlen(p) == n && safelist_outside(p);
    if (p) JS_FreeCString(c, p);
    return JS_NewBool(c, r);
}

static JSValue f_mount_of(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t n = 0;
    const char *p = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &n, argv[0]) : NULL;
    char m[PATH_MAX] = "";
    if (p && strlen(p) == n) safelist_mount_of(p, m, sizeof m);
    if (p) JS_FreeCString(c, p);
    return JS_NewString(c, m);
}

/* seen(archive, name) → the folder in its safe for what is looked at inside it, or "" (safelist_seen_dir) */
static JSValue f_seen(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *a = argc > 1 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL, *n = a && JS_IsString(argv[1]) ? JS_ToCString(c, argv[1]) : NULL;
    char m[PATH_MAX] = "", d[PATH_MAX] = "";
    /* not while its disk is full: this thread would wait with it (safewait.h) */
    if (n && safelist_mount_of(a, m, sizeof m) && !safewait_is(m)) { int fd = safelist_seen_dir(a, n, d, sizeof d); if (fd >= 0) close(fd); }
    if (n) JS_FreeCString(c, n);
    if (a) JS_FreeCString(c, a);
    return JS_NewString(c, d);
}

/* the person pressed Cancel in the sheet of a rescue: what it had copied out goes with it. An agent's input can't say that; cancel only stops it, and what came out stays and is told */
static JSValue f_cancel_rescue(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (agents()) return js_throw_code(c, "hands.refused", NULL);
    if (argc > 0) JS_ToInt32(c, &id, argv[0]);
    return JS_NewBool(c, id > 0 && safe_cancel_person(id));
}
static JSValue f_cancel(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (argc > 0) JS_ToInt32(c, &id, argv[0]);
    /* that a key is noted is the person's to say: with an agent at it, it only stops what waits */
    return JS_NewBool(c, id > 0 && ((!agents() && safe_noted(id)) || safe_cancel(id)));
}

static JSValue f_set_closing(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    static const char *const m[] = { "sleep", "lock", "idle", NULL };
    if (agents()) return js_throw_code(c, "hands.refused", NULL);
    const char *p = argc > 1 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    size_t jl = 0;
    const char *j = p && JS_IsString(argv[1]) ? JS_ToCStringLen(c, &jl, argv[1]) : NULL;
    JSValue a = j && jl < 1024 ? JS_ParseJSON(c, j, jl, "<safe>") : JS_UNDEFINED;
    if (JS_IsException(a)) { JS_FreeValue(c, JS_GetException(c)); a = JS_UNDEFINED; }
    int ok = !members(c, a, m) && safe_set_closing(p, bool_of(c, a, "sleep"), bool_of(c, a, "lock"), num_of(c, a, "idle", -1));
    JS_FreeValue(c, a);
    if (j) JS_FreeCString(c, j);
    if (p) JS_FreeCString(c, p);
    return JS_NewBool(c, ok);
}

static JSValue f_publish(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t n = 0;
    const char *j = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &n, argv[0]) : NULL;
    int ok = j && !brokersafe_publish(j, n);
    if (j) JS_FreeCString(c, j);
    return JS_NewBool(c, ok);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("list", 0, f_list),
    JS_CFUNC_DEF("wasOpen", 0, f_was_open),
    JS_CFUNC_DEF("outside", 1, f_outside),
    JS_CFUNC_DEF("mountOf", 1, f_mount_of),
    JS_CFUNC_DEF("seen", 2, f_seen),
    JS_CFUNC_MAGIC_DEF("info", 1, f_call, SAFE_INFO),
    JS_CFUNC_MAGIC_DEF("create", 3, f_call, SAFE_CREATE),
    JS_CFUNC_MAGIC_DEF("open", 3, f_call, SAFE_OPEN),
    JS_CFUNC_MAGIC_DEF("close", 1, f_call, SAFE_CLOSE),
    JS_CFUNC_DEF("cancel", 1, f_cancel),
    JS_CFUNC_MAGIC_DEF("addWay", 3, f_call, SAFE_ADD),
    JS_CFUNC_MAGIC_DEF("removeWay", 3, f_call, SAFE_REMOVE),
    JS_CFUNC_MAGIC_DEF("newRecovery", 3, f_call, SAFE_NEWRECOVERY),
    JS_CFUNC_MAGIC_DEF("shrink", 3, f_call, SAFE_SHRINK),
    JS_CFUNC_MAGIC_DEF("rescue", 3, f_call, SAFE_RESCUE),
    JS_CFUNC_MAGIC_DEF("dropRescued", 1, f_call, SAFE_DROP),
    JS_CFUNC_DEF("cancelRescue", 1, f_cancel_rescue),
    JS_CFUNC_DEF("rescued", 0, f_rescued),
    JS_CFUNC_DEF("keepRescued", 1, f_keep_rescued),
    JS_CFUNC_DEF("setClosing", 2, f_set_closing),
    JS_CFUNC_DEF("publish", 1, f_publish),
};

void js_safe_register(JSContext *c, JSValue lord) {
    safe_set_before_close(fsasync_wait_below);
    if (safe_start(js_safe_event)) return;                    /* sdk/safenative.js: without lord.safe nothing of safes shows */
    safe_desktop_started();
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, o, "grows", JS_NewBool(c, SAFE_GROWS));
    JS_SetPropertyStr(c, lord, "safe", o);
}
