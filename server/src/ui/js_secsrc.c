/* js_secsrc.c — see js_secsrc.h. */
#include "js_secsrc.h"
#include "js_err.h"
#include "../secret/secfield.h"
#include "../secret/seckeep.h"
#include "../secret/secvault.h"
#include "../hands/hands.h"

#include <string.h>

typedef struct { char *out; size_t cap; int n; } Take;
static void take(const char *text, size_t bytes, void *ctx) {
    Take *t = ctx;
    if (bytes + 1 > t->cap || memchr(text, 0, bytes) || memchr(text, '\n', bytes) || memchr(text, '\r', bytes)) { t->n = SECSRC_BAD; return; }
    memcpy(t->out, text, bytes);
    t->out[bytes] = 0;
    t->n = (int)bytes;
}

int js_secsrc_is(JSContext *c, JSValueConst v) {
    (void)c;
    if (JS_IsNumber(v)) { int32_t h = 0; return !JS_ToInt32(c, &h, v) && h > 0; }
    return JS_IsObject(v);
}

int js_secsrc(JSContext *c, JSValueConst v, const char *tag, const char *target, const char *owner, char *out, size_t cap) {
    if (!out || cap < 2) return SECSRC_BAD;
    out[0] = 0;
    if (JS_IsUndefined(v) || JS_IsNull(v)) return 0;
    if (JS_IsString(v)) {                                   /* the text, as before */
        size_t n = 0;
        const char *s = JS_ToCStringLen(c, &n, v);
        Take t = { out, cap, SECSRC_BAD };
        if (s) take(s, n, &t);
        if (s) JS_FreeCString(c, s);
        return t.n;
    }
    int agent = hands_delivering() || hands_agent_owns_input();
    if (JS_IsNumber(v)) {
        int32_t h = 0;
        if (JS_ToInt32(c, &h, v) || h < 0) return SECSRC_BAD;
        if (!h) return 0;
        if (secfield_owner(h) != 0) return SECSRC_BAD;       /* not an open field of the desktop's */
        if (agent) { secfield_close(h); return SECSRC_REFUSED; }
        Take t = { out, cap, 0 };                           /* a field with nothing typed: no password */
        secfield_take(h, take, &t);                         /* wiped and closed whatever happened */
        return t.n;
    }
    if (!JS_IsObject(v)) return SECSRC_BAD;
    if (agent) return SECSRC_REFUSED;
    JSValue k = JS_GetPropertyStr(c, v, "k"), sv = JS_GetPropertyStr(c, v, "saved");
    int r = SECSRC_BAD;
    if (JS_IsNumber(k) && tag && target) {
        int32_t token = 0;
        Take t = { out, cap, SECSRC_BAD };
        if (!JS_ToInt32(c, &token, k) && !seckeep_use(token, tag, target, take, &t)) r = t.n;
        else r = SECSRC_NONE;                               /* not a kept password of this family for this target (or its time is up) */
    } else if (JS_IsObject(sv) && owner) {
        JSValue js = JS_GetPropertyStr(c, sv, "service"), ja = JS_GetPropertyStr(c, sv, "account");
        const char *service = JS_IsString(js) ? JS_ToCString(c, js) : NULL, *account = JS_IsString(ja) ? JS_ToCString(c, ja) : NULL;
        Take t = { out, cap, SECSRC_BAD };
        if (service && service[0] && strlen(service) < 256 && (!account || strlen(account) < 256)) {
            int vr = secvault_keyring(owner, service, account ? account : "", take, &t);
            r = vr == SECVAULT_OK ? t.n : vr == SECVAULT_LOCKED || vr == SECVAULT_NOKEYRING ? SECSRC_LOCKED : vr == SECVAULT_NONE ? SECSRC_NONE : SECSRC_BAD;
        }
        if (service) JS_FreeCString(c, service);
        if (account) JS_FreeCString(c, account);
        JS_FreeValue(c, js);
        JS_FreeValue(c, ja);
    }
    JS_FreeValue(c, k);
    JS_FreeValue(c, sv);
    if (r < 0) explicit_bzero(out, cap);
    return r;
}

JSValue js_secsrc_throw(JSContext *c, int r) {
    return js_throw_code(c, r == SECSRC_REFUSED ? "hands.refused" : r == SECSRC_LOCKED ? "keyring.locked" : r == SECSRC_NONE ? "keyring.notFound" : "sys.badArgument", NULL);
}
