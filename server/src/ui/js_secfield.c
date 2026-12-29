/* js_secfield.c — lord.secret: a password field whose text never exists in JavaScript (secret/secfield.h,
 * docs/TEXT-INPUT-SECRET.md). Only in the desktop's own JS context: never an isolated app's broker, never a community
 * theme's restricted lord.
 *
 *   lord.secret.open()        a prompt's field: its handle (> 0), or 0. Every other field is wiped and closed, and from
 *                             then on lord-server takes this computer's keys itself; the shell is told through
 *                             __lordSecret(handle, what, chars): 'change' (the number of characters, for the dots; also
 *                             when Caps Lock changed), 'submit' (Enter), 'tab' and 'backtab' (Tab, Shift+Tab), 'cancel'
 *                             (Escape: wiped and closed), 'closed' (wiped and closed by the time limit, the lock, a stop).
 *   lord.secret.add()         a form's field, beside the ones open (at most SECFIELD_MAX): its handle, or 0. It takes
 *                             no key until it is given the keys
 *   lord.secret.focus(handle) that field takes this computer's keys from now on (true), 0: none does, the fields stay
 *   lord.secret.close(handle) wipes and closes it (the shell's Cancel, its unmount)
 *   lord.secret.chars(handle) the number of characters typed
 *   lord.secret.same(a, b)    do two open fields hold the same text (a password and its repeat)? true or false
 *   lord.secret.check(handle, rule)  a closed rule's answer about what the field holds (secret/seccheck.h), never text,
 *                             and the field stays as it is: 'hex64' → true or false (a machine's recovery key);
 *                             'strength' → { score, bits, common } (numbers from lord-vault's estimate, secstrength.h) or null
 *                             'wifi' (third argument: 'wpa2' | 'wpa2-wpa3' | 'wpa3') → 'ok' | 'short' | 'long' | 'chars' | 'bad'
 *   lord.secret.fill(handle, source)  a password read from lord-vault INTO the field, in C (secret/secvault.h), in place of
 *                             what it held: source { owner, service, account } (a keyring item of the desktop's own
 *                             apps) or { entry } (a Passwords entry's password). → 'ok' | 'locked' | 'none' | 'bad'
 *                             { entry, vault }: of one of the person's vaults, by its number (vault/vfill.h). lord-server doesn't
 *                             wait for it: → an id (> 0), and one of those words comes later (__lordSecretAsync), or the word
 *   lord.secret.keep(handle, tag, forever, target)  the field's text moved to a kept page for the natives of `tag` and for
 *                             `target` (the server's address, the favourite's id: a native uses it only toward that
 *                             target, which it names itself; secret/seckeep.h): its token (> 0), or 0. The field is spent. forever: no time limit (dropped by
 *                             keepDrop, the lock, the shell's end); else ten minutes
 *   lord.secret.keepDrop(token)       wiped and gone (never refused)
 *   lord.secret.store(source, { owner, service, account, label })  a field's (its handle), a kept password's ({ k, tag, target })
 *                             or another keyring item's ({ from: { owner, service, account } }) text written to the
 *                             keyring (kr-set, built in C). → true when sent
 *   lord.secret.keepSave(token, tag, target, entry)  a kept password saved to Passwords as the password of `entry` (the entry's
 *                             JSON with that field empty: secret/secuse.h secuse_entry_save) → id (> 0), and the word later as fill's
 *                             of a vault (lord-server doesn't wait for lord-vault's disk; 'late': no answer, it may be saved), or the word
 *                             at once when it wasn't asked. A fifth and a sixth argument, a vault's number and which opening of it: in that one
 *   lord.secret.paste(handle) the clipboard's text added to the field, from lord-server's own copy (the field's menu;
 *                             Ctrl+V and Shift+Insert do it without the shell): true when added
 *   lord.secret.caps()        Caps Lock as the last key a field took said (the "Caps Lock is on" hint)
 *   lord.secret.usable()      can a secret field be typed into now? Only this computer's keyboards type into one, so:
 *                             false without one, while a remote-desktop viewer is connected or the screen is shared
 *                             through the API. The SDK's password field is an ordinary one then (sdk/passwordfield.jsx)
 *
 * There is no native that returns the text. What was typed is consumed once, in C, by the native the field was opened
 * for, which is given the handle (lord.hands.confirmPassword(handle); the others are in docs/TEXT-INPUT-SECRET.md).
 * Taking the keyboard and pasting are the person's doing: open, focus (of a field) and paste are refused while an AI
 * agent's input is the last input (hands_native_guard "secret.", and here), so an agent can't raise a field that
 * swallows the keyboard, or put the clipboard into one. */
#include "js_secfield.h"
#include "js_err.h"
#include "../secret/secfield.h"
#include "../secret/seccheck.h"
#include "../secret/secstrength.h"
#include "../secret/seckeep.h"
#include "../secret/secvault.h"
#include "../hw/pkfield.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "../hands/hands.h"

static JSValue f_open(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int h = secfield_open();
    return JS_NewInt32(c, h > 0 ? h : 0);
}

static JSValue f_add(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int h = secfield_add();
    return JS_NewInt32(c, h > 0 ? h : 0);
}

static JSValue f_focus(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0]) || h < 0) return JS_FALSE;
    if (h == 0) { secfield_focus(0); return JS_TRUE; }       /* giving the keyboard back is never refused */
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewBool(c, secfield_focus(h) == 0);
}

static JSValue f_same(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t a = 0, b = 0;
    if (argc < 2 || JS_ToInt32(c, &a, argv[0]) || JS_ToInt32(c, &b, argv[1])) return JS_FALSE;
    return JS_NewBool(c, secfield_same(a, b));
}

static const char *wifi_security;
static int wifi_rule(const char *text, size_t bytes) { return seccheck_wifi(text, bytes, wifi_security); }

/* ---- stage 3: lord-vault → a field, and a password kept for more than one use ---- */
static int refused(void) { return hands_delivering() || hands_agent_owns_input(); }
typedef struct { int handle, r; } FillTo;
static void fill_use(const char *text, size_t bytes, void *ctx) { FillTo *f = ctx; f->r = secfield_set(f->handle, text, bytes); }
static const char *prop_str(JSContext *c, JSValueConst o, const char *name) {
    JSValue v = JS_GetPropertyStr(c, o, name);
    const char *s = JS_IsString(v) ? JS_ToCString(c, v) : NULL;
    JS_FreeValue(c, v);
    return s;
}
/* { vault } / the fifth argument: a vault's number. 1, 0 when there is none, -1 when it isn't one */
static int vault_no(JSContext *c, JSValueConst v, unsigned *no) {
    double d = -1;
    if (JS_IsUndefined(v) || JS_IsNull(v)) return 0;
    if (!JS_IsNumber(v) || JS_ToFloat64(c, &d, v) || !(d >= 0 && d <= 0x7fffffff) || d != (double)(unsigned)d) return -1;
    *no = (unsigned)d;
    return 1;
}
/* { open } / the sixth argument: which opening of that vault JS's list was of (vault/vfill.h); 0 is none */
static unsigned open_no(JSContext *c, JSValueConst v) { unsigned n = 0; return vault_no(c, v, &n) > 0 ? n : 0; }
static const char *word_of(int r) { return r == SECVAULT_OK ? "ok" : r == SECVAULT_LOCKED ? "locked" : r == SECVAULT_NONE ? "none" : r == SECVAULT_BAD ? "bad" : r == SECVAULT_WATCHED ? "watched" : r == SECVAULT_LATE ? "late" : "failed"; }
typedef struct { int id, handle; } Later;
static void fill_later(int r, const char *text, size_t bytes, void *ctx) {
    Later *l = ctx;                                      /* the field may be closed by now: secfield_set says so */
    if (r == SECVAULT_OK && secfield_set(l->handle, text, bytes)) r = SECVAULT_BAD;
    js_secret_async_event(l->id, word_of(r), 0);
    free(l);
}
static void save_later(int r, const char *text, size_t bytes, void *ctx) {
    (void)text; (void)bytes;
    Later *l = ctx;
    js_secret_async_event(l->id, word_of(r), 0);
    free(l);
}
static JSValue f_fill(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (refused()) return js_throw_code(c, "hands.refused", NULL);
    int32_t h = 0;
    if (argc < 2 || JS_ToInt32(c, &h, argv[0]) || h <= 0 || !JS_IsObject(argv[1]) || secfield_owner(h) != 0) return JS_NewString(c, "bad");
    const char *entry = prop_str(c, argv[1], "entry"), *owner = prop_str(c, argv[1], "owner"), *service = prop_str(c, argv[1], "service"), *account = prop_str(c, argv[1], "account");
    FillTo f = { h, -1 };
    unsigned no = 0;
    JSValue vv = JS_GetPropertyStr(c, argv[1], "vault");
    JSValue vo = JS_GetPropertyStr(c, argv[1], "open");
    int in = vault_no(c, vv, &no), later = 0;
    unsigned open = open_no(c, vo);
    JS_FreeValue(c, vv);
    JS_FreeValue(c, vo);
    Later *l = in > 0 && entry ? calloc(1, sizeof *l) : NULL;
    if (l) { l->handle = h; later = l->id = js_secret_async_id(); }
    int r = in ? (l ? secvault_entry_of(no, open, entry, fill_later, l) : SECVAULT_BAD) : entry ? secvault_entry(entry, fill_use, &f) : owner && service ? secvault_keyring(owner, service, account ? account : "", fill_use, &f) : SECVAULT_BAD;
    if (entry) JS_FreeCString(c, entry);
    if (owner) JS_FreeCString(c, owner);
    if (service) JS_FreeCString(c, service);
    if (account) JS_FreeCString(c, account);
    if (in) {
        if (r == SECVAULT_OK) return JS_NewInt32(c, later);
        free(l);
        return JS_NewString(c, word_of(r));
    }
    return JS_NewString(c, r == SECVAULT_OK ? (f.r ? "bad" : "ok") : r == SECVAULT_LOCKED || r == SECVAULT_NOKEYRING ? "locked" : r == SECVAULT_NONE ? "none" : "bad");
}

typedef struct { const char *tag, *target; int forever, token; } KeepTo;
static void keep_use(const char *text, size_t bytes, void *ctx) { KeepTo *k = ctx; k->token = seckeep_put(k->tag, k->target, text, bytes, k->forever); }
static JSValue f_keep(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc > 0) JS_ToInt32(c, &h, argv[0]);
    if (refused()) { if (h > 0) secfield_close(h); return js_throw_code(c, "hands.refused", NULL); }
    const char *tag = argc > 1 && JS_IsString(argv[1]) ? JS_ToCString(c, argv[1]) : NULL;
    const char *target = argc > 3 && JS_IsString(argv[3]) ? JS_ToCString(c, argv[3]) : NULL;
    KeepTo k = { tag, target, argc > 2 && JS_ToBool(c, argv[2]) > 0, -1 };
    if (tag && target && h > 0) secfield_take(h, keep_use, &k);
    if (h > 0) secfield_close(h);
    if (tag) JS_FreeCString(c, tag);
    if (target) JS_FreeCString(c, target);
    return JS_NewInt32(c, k.token > 0 ? k.token : 0);
}
static JSValue f_keep_drop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t k = 0;
    if (argc > 0) JS_ToInt32(c, &k, argv[0]);
    return JS_NewBool(c, seckeep_drop(k) == 0);         /* dropping wipes: never refused */
}

typedef struct { const char *owner, *service, *account, *label; int sent; } StoreTo;
static void store_use(const char *text, size_t bytes, void *ctx) {
    StoreTo *s = ctx;
    s->sent = !secvault_keyring_set(s->owner, s->service, s->account ? s->account : "", s->label ? s->label : "", text, bytes);
}
static JSValue f_store(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0, token = 0;
    const char *tag = NULL, *target = NULL, *from_owner = NULL, *from_service = NULL, *from_account = NULL;
    if (argc > 0 && JS_IsNumber(argv[0])) JS_ToInt32(c, &h, argv[0]);
    else if (argc > 0 && JS_IsObject(argv[0])) {
        JSValue k = JS_GetPropertyStr(c, argv[0], "k"), from = JS_GetPropertyStr(c, argv[0], "from");
        JS_ToInt32(c, &token, k);
        JS_FreeValue(c, k);
        tag = prop_str(c, argv[0], "tag");
        target = prop_str(c, argv[0], "target");
        /* { from: { owner, service, account } }: another keyring item's secret (an item moved to another account) */
        if (JS_IsObject(from)) { from_owner = prop_str(c, from, "owner"); from_service = prop_str(c, from, "service"); from_account = prop_str(c, from, "account"); }
        JS_FreeValue(c, from);
    }
    if (refused()) {
        if (h > 0) secfield_close(h);
        const char *fr0[] = { tag, target, from_owner, from_service, from_account };
        for (int i = 0; i < 5; i++) if (fr0[i]) JS_FreeCString(c, fr0[i]);
        return js_throw_code(c, "hands.refused", NULL);
    }
    StoreTo s = { 0 };
    if (argc > 1 && JS_IsObject(argv[1])) {
        s.owner = prop_str(c, argv[1], "owner"); s.service = prop_str(c, argv[1], "service");
        s.account = prop_str(c, argv[1], "account"); s.label = prop_str(c, argv[1], "label");
    }
    if (s.owner && s.service && s.service[0] && secvault_owner_ok(s.owner)) {
        if (h > 0) secfield_take(h, store_use, &s);
        else if (token > 0 && tag && target) seckeep_use(token, tag, target, store_use, &s);
        else if (from_owner && from_service) secvault_keyring(from_owner, from_service, from_account ? from_account : "", store_use, &s);
    }
    if (h > 0) secfield_close(h);
    const char *fr[] = { tag, target, s.owner, s.service, s.account, s.label, from_owner, from_service, from_account };
    for (int i = 0; i < 9; i++) if (fr[i]) JS_FreeCString(c, fr[i]);
    return JS_NewBool(c, s.sent);
}

typedef struct { const char *entry; size_t n; int r, in; unsigned no, open; Later *l; } SaveTo;
static void save_use(const char *text, size_t bytes, void *ctx) { SaveTo *s = ctx; s->r = s->in ? secvault_entry_save_of(s->no, s->open, s->entry, s->n, text, bytes, save_later, s->l) : secvault_entry_save(s->entry, s->n, text, bytes, save_later, s->l); }
static JSValue f_keep_save(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (refused()) return js_throw_code(c, "hands.refused", NULL);
    int32_t token = 0;
    if (argc < 4 || JS_ToInt32(c, &token, argv[0]) || !JS_IsString(argv[1]) || !JS_IsString(argv[2]) || !JS_IsString(argv[3])) return JS_NewString(c, "bad");
    const char *tag = JS_ToCString(c, argv[1]), *target = JS_ToCString(c, argv[2]);
    SaveTo s = { NULL, 0, SECVAULT_BAD, 0, 0, 0, NULL };
    s.in = argc > 4 ? vault_no(c, argv[4], &s.no) : 0;
    s.open = argc > 5 ? open_no(c, argv[5]) : 0;
    s.l = calloc(1, sizeof *s.l);
    if (s.l) s.l->id = js_secret_async_id();
    int later = s.l ? s.l->id : 0;
    s.entry = JS_ToCStringLen(c, &s.n, argv[3]);
    if (tag && target && s.entry && s.in >= 0 && s.l) seckeep_use(token, tag, target, save_use, &s);
    if (tag) JS_FreeCString(c, tag);
    if (target) JS_FreeCString(c, target);
    if (s.entry) JS_FreeCString(c, s.entry);
    if (s.r == SECVAULT_OK) return JS_NewInt32(c, later);
    free(s.l);
    return JS_NewString(c, word_of(s.r));
}

/* lord.secret.keepSaved(owner, service, account, tag, target) → id (> 0), 0 not asked: a keyring item's secret read into
 * a kept page WITHOUT lord-server waiting for lord-vault (secvault_keyring_async): for what starts by itself (a camera's
 * widget with the session), when lord-vault may be deriving a key. The answer: __lordSecretAsync(id, word, token) with
 * 'ok' and the token (kept ten minutes, for `tag` and `target`), or 'locked' | 'none' | 'failed' and 0. */
static int async_seq;
int js_secret_async_id(void) { if (async_seq >= 0x3fffffff) async_seq = 0; return ++async_seq; }
typedef struct { int id; char tag[SECKEEP_TAG], target[SECKEEP_TARGET]; } KeepSaved;
static void keep_saved_done(int r, const char *text, size_t bytes, void *ctx) {
    KeepSaved *k = ctx;
    int token = r == SECVAULT_OK ? seckeep_put(k->tag, k->target, text, bytes, 0) : -1;
    js_secret_async_event(k->id, r == SECVAULT_OK ? (token > 0 ? "ok" : "failed") : r == SECVAULT_LOCKED || r == SECVAULT_NOKEYRING ? "locked" : r == SECVAULT_NONE ? "none" : "failed", token > 0 ? token : 0);
    free(k);
}
static JSValue f_keep_saved(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (refused()) return js_throw_code(c, "hands.refused", NULL);
    const char *a[5] = { 0 };
    int ok = argc >= 5;
    for (int i = 0; i < 5 && ok; i++) { a[i] = JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL; if (!a[i]) ok = 0; }
    KeepSaved *k = ok && strlen(a[3]) < SECKEEP_TAG && strlen(a[4]) < SECKEEP_TARGET && a[4][0] ? calloc(1, sizeof *k) : NULL;
    int id = 0;
    if (k) {
        k->id = js_secret_async_id();
        snprintf(k->tag, sizeof k->tag, "%s", a[3]);
        snprintf(k->target, sizeof k->target, "%s", a[4]);
        if (secvault_keyring_async(a[0], a[1], a[2], keep_saved_done, k)) free(k); else id = k->id;
    }
    for (int i = 0; i < 5; i++) if (a[i]) JS_FreeCString(c, a[i]);
    return JS_NewInt32(c, id);
}

static int bytes_rule(const char *text, size_t bytes) { (void)text; return (int)bytes; }

static JSValue f_check(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 2 || JS_ToInt32(c, &h, argv[0]) || !JS_IsString(argv[1])) return JS_FALSE;
    const char *name = JS_ToCString(c, argv[1]);
    SecCheck rule = seccheck_rule(name);
    int strength = name && !strcmp(name, "strength");
    if (name && !strcmp(name, "wifi")) {                /* a closed word about a Wi-Fi password (seccheck.h) */
        const char *sec = argc > 2 && JS_IsString(argv[2]) ? JS_ToCString(c, argv[2]) : NULL;
        wifi_security = sec;
        int r = secfield_check(h, wifi_rule);
        wifi_security = NULL;
        if (sec) JS_FreeCString(c, sec);
        JS_FreeCString(c, name);
        return JS_NewString(c, seccheck_wifi_word(r < 0 ? SECWIFI_BAD : r));
    }
    /* 'bytes': how many bytes the text is (a number; the characters are known already): a guest's or a card's password
     * has a limit in bytes */
    if (name && !strcmp(name, "bytes")) { JS_FreeCString(c, name); int r = secfield_check(h, bytes_rule); return JS_NewInt32(c, r < 0 ? 0 : r); }
    if (name) JS_FreeCString(c, name);
    if (strength) {                                     /* three numbers from lord-vault's estimate, or null */
        int score = 0, bits = 0, common = 0;
        if (secstrength(h, &score, &bits, &common)) return JS_NULL;
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "score", JS_NewInt32(c, score));
        JS_SetPropertyStr(c, o, "bits", JS_NewInt32(c, bits));
        JS_SetPropertyStr(c, o, "common", JS_NewBool(c, common));
        return o;
    }
    return JS_NewBool(c, rule && secfield_check(h, rule) == 1);
}

static JSValue f_paste(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_delivering() || hands_agent_owns_input()) return js_throw_code(c, "hands.refused", NULL);
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0])) return JS_FALSE;
    return JS_NewBool(c, secfield_paste(h) == 0);
}

static JSValue f_caps(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, secfield_caps());
}

static int (*usable_fn)(void);
void js_secfield_set_usable(int (*fn)(void)) { usable_fn = fn; }
static JSValue f_usable(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, usable_fn && usable_fn());
}

static JSValue f_close(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0])) return JS_FALSE;
    return JS_NewBool(c, secfield_close(h) == 0);     /* closing wipes: never refused */
}

static JSValue f_chars(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc < 1 || JS_ToInt32(c, &h, argv[0])) return JS_NewInt32(c, 0);
    return JS_NewInt32(c, (int)secfield_chars(h));
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("open", 0, f_open),
    JS_CFUNC_DEF("close", 1, f_close),
    JS_CFUNC_DEF("chars", 1, f_chars),
    JS_CFUNC_DEF("add", 0, f_add),
    JS_CFUNC_DEF("focus", 1, f_focus),
    JS_CFUNC_DEF("same", 2, f_same),
    JS_CFUNC_DEF("check", 3, f_check),
    JS_CFUNC_DEF("fill", 2, f_fill),
    JS_CFUNC_DEF("keep", 4, f_keep),
    JS_CFUNC_DEF("keepDrop", 1, f_keep_drop),
    JS_CFUNC_DEF("store", 2, f_store),
    JS_CFUNC_DEF("keepSave", 6, f_keep_save),
    JS_CFUNC_DEF("keepSaved", 5, f_keep_saved),
    JS_CFUNC_DEF("paste", 1, f_paste),
    JS_CFUNC_DEF("caps", 0, f_caps),
    JS_CFUNC_DEF("usable", 0, f_usable),
};

void js_secfield_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "secret", o);
}
