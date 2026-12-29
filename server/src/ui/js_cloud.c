/* js_cloud.c — lord.cloud: Cloud (cloud/cloud.h, docs/CLOUD.md section 17). JS never reaches rclone: each call here
 * is one of a closed list, with checked arguments, and lord-server's cloud thread is rclone's only client.
 *
 *   available() → bool                      state() → State (also pushed: __lordCloud(state))
 *   providers() → { req } → [{ kind, label, description, group, verified, website?, fields: [{ name, label, help, secret, required, default, examples }] }]
 *   answer(state, value) → { req } → { id } | { question } | { error }     (add answers the same way)
 *   emptyTrash(id) / measure(id) / cancelMeasure(id) / delete(paths) → { req } (answers through __lordCloudReply)
 *   beginSignIn(kind, name, { clientId, clientSecret }) → { id, url, expiresAt } | { error }
 *   openSignInPage(id) → bool               cancelSignIn(id)
 *   add(kind, name, fields) → { id } | { error, field? }
 *   remove(id, { discardPending }) → { ok } | { error: 'pending', files }
 *   rename(id, name) → { ok } | { error }   refreshAbout(id)            websiteUrl(id) → string | null
 *   retry(id|null)                          an account that isn't connected (keyring locked, offline) tries again
 *   status(paths) → { [path]: { st, pct?, error? } }
 *   keep(paths) / unkeep(paths)             free(paths) → { freed, skipped: [{ path, reason }] }
 *   link(path, expire) / unlink(path) → { req } (the answer comes in __lordCloudReply(req, result)) | { error }
 *   links(id) → [{ path, url, expires, made }]
 *   pause(id|null) / resume(id|null)        setOptions({ bwUp, bwDown, pauseOnBattery, pauseOnMetered, autoFree, freeBelowGb })
 *   restart()                               logName() → the Logs app's file name of rclone's log
 *   Encrypted folders (docs/design/CLOUD-ENCRYPTION.md): cryptDraft(parentId, folder, { names, encoding, passphrase?, salt? })
 *   → { req } → { ok, existing, made, names, encoding } | { error }; exportKit('draft' | id, path, labels) → { req } → { ok }
 *   (lord-server writes the file: the key never reaches JS); addCrypt(name, { confirmed }) → { req } → { id }; cryptDrop()
 *   Phase 2: kitRead(path) → { ok, accounts, folder, names, encoding, kind, name } | { error }; importCrypt(parentId, name)
 *   → { req } → { id } | { error: 'cloud.kitWrongKey' … }; deleteKit() → { ok } (only the kit kitRead read) */
#include "js_cloud.h"
#include "ticket.h"
#include "js.h"
#include "js_sys.h"
#include "../apps.h"
#include "../cloud/cloud.h"
#include "../cloud/cloud_kr.h"
#include "../cloud/cloud_pure.h"

#include "../fsops.h"
#include "../hands/hands.h"
#include "../secret/secfield.h"
#include "../secret/secuse.h"
#include "js_secsrc.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATHS_MAX 4096

static JSValue parsed(JSContext *c, char *j) {
    if (!j) return JS_NULL;
    JSValue v = JS_ParseJSON(c, j, strlen(j), "<cloud>");
    free(j);
    return v;
}

static const char *arg(JSContext *c, int argc, JSValueConst *argv, int i) {
    return i < argc && JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL;
}

static const char *prop(JSContext *c, JSValueConst o, const char *k) {
    if (!JS_IsObject(o)) return NULL;
    JSValue v = JS_GetPropertyStr(c, o, k);
    const char *s = JS_IsString(v) ? JS_ToCString(c, v) : NULL;
    JS_FreeValue(c, v);
    return s;
}

static void fr(JSContext *c, const char *s) { if (s) JS_FreeCString(c, s); }

static JSValue err(JSContext *c, const char *code) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "error", JS_NewString(c, code));
    return o;
}

/* the default browser, through the launcher's own rules (apps.c): one argument, no shell */
static int open_url(const char *url) {
    char def[192];
    if (!apps_default_for("x-scheme-handler/http", def, sizeof def) && !apps_default_for("x-scheme-handler/https", def, sizeof def)) return -1;
    size_t l = strlen(def);
    if (l > 8 && !strcmp(def + l - 8, ".desktop")) def[l - 8] = 0;
    return apps_launch_uri(def, url);
}

/* an array of strings (paths), at most PATHS_MAX */
static int paths_of(JSContext *c, JSValueConst a, const char ***out) {
    *out = NULL;
    if (!JS_IsArray(c, a)) return -1;
    JSValue lv = JS_GetPropertyStr(c, a, "length");
    int32_t n = 0;
    JS_ToInt32(c, &n, lv);
    JS_FreeValue(c, lv);
    if (n < 0 || n > PATHS_MAX) return -1;
    const char **p = calloc((size_t)n + 1, sizeof *p);
    if (!p) return -1;
    int k = 0;
    for (int i = 0; i < n; i++) {
        JSValue v = JS_GetPropertyUint32(c, a, (uint32_t)i);
        if (JS_IsString(v)) p[k++] = JS_ToCString(c, v);
        JS_FreeValue(c, v);
    }
    *out = p;
    return k;
}
static void paths_free(JSContext *c, const char **p, int n) { for (int i = 0; p && i < n; i++) fr(c, p[i]); free(p); }

static JSValue f_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewBool(c, cloud_available()); }
static JSValue f_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return parsed(c, cloud_state_json()); }
static JSValue req_or(JSContext *c, char *res, int req);
static JSValue f_providers(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int req = 0;
    char *r = cloud_providers(&req);
    return req_or(c, r, req);
}

/* ---- secrets typed into secret fields (docs/TEXT-INPUT-SECRET.md, stage 4) ----
 * JavaScript builds its object WITHOUT the secrets and names each one's field: { name: handle }. lord-server writes each
 * field's text into the object here, so the text is never a JavaScript string. A source is a secret field's handle or,
 * as before, text (an ordinary field). */

/* the names of a closed list (NULL-terminated), or, with `kind`, only what that provider marks secret */
static int secret_allowed(const char *kind, const char *const *names, const char *name) {
    if (kind) return cloud_field_secret(kind, name);
    for (int i = 0; names && names[i]; i++) if (!strcmp(names[i], name)) return 1;
    return 0;
}

/* json with the members of `map` added: malloc (the caller wipes and frees it; *len its length), or NULL: *why is the
 * error. Every field named is spent whatever happens. An empty source adds nothing. */
static void free_names(JSContext *c, JSPropertyEnum *tab, uint32_t n) { for (uint32_t i = 0; tab && i < n; i++) JS_FreeAtom(c, tab[i].atom); if (tab) js_free(c, tab); }
static char *with_secrets(JSContext *c, const char *json, JSValueConst map, const char *kind, const char *const *names, size_t *len, const char **why) {
    *why = "cloud.badArgument";
    size_t n = strlen(json), cap = n + 16;
    JSPropertyEnum *tab = NULL;
    uint32_t cnt = 0;
    if (JS_IsObject(map) && JS_GetOwnPropertyNames(c, &tab, &cnt, map, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY)) return NULL;
    if (cnt > 16) { free_names(c, tab, cnt); return NULL; }
    cap += (size_t)cnt * (SECSRC_MAX * 6 + 80);
    char *cur = malloc(cap), *nxt = malloc(cap);
    int bad = !cur || !nxt;
    if (!bad) memcpy(cur, json, n + 1);
    for (uint32_t i = 0; i < cnt; i++) {
        const char *name = JS_AtomToCString(c, tab[i].atom);
        JSValue v = JS_GetProperty(c, map, tab[i].atom);
        char pw[SECSRC_MAX];
        int pn = js_secsrc(c, v, NULL, NULL, NULL, pw, sizeof pw);       /* (spends the field, allowed or not) */
        JS_FreeValue(c, v);
        if (pn == SECSRC_REFUSED) *why = "hands.refused";
        if (pn < 0 || !name || !secret_allowed(kind, names, name)) bad = 1;
        else if (pn > 0 && !bad) {
            int m = secuse_json_member(nxt, cap, cur, n, name, pw, (size_t)pn);
            if (m < 0) bad = 1;
            else { char *x = cur; explicit_bzero(cur, cap); cur = nxt; nxt = x; n = (size_t)m; }
        }
        explicit_bzero(pw, sizeof pw);
        if (name) JS_FreeCString(c, name);
    }
    free_names(c, tab, cnt);
    if (nxt) { explicit_bzero(nxt, cap); free(nxt); }
    if (bad) { if (cur) { explicit_bzero(cur, cap); free(cur); } return NULL; }
    *len = n;
    return cur;
}
static void secret_free(char *j) { if (j) { explicit_bzero(j, strlen(j)); free(j); } }

static JSValue f_begin(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *k = arg(c, argc, argv, 0), *n = arg(c, argc, argv, 1);
    const char *id = argc > 2 ? prop(c, argv[2], "clientId") : NULL;
    const char *acc = argc > 2 ? prop(c, argv[2], "accountId") : NULL;
    /* the person's own client's secret: a source (a secret field's handle, or its text as before) */
    char sec[SECSRC_MAX] = "";
    JSValue sv = argc > 2 && JS_IsObject(argv[2]) ? JS_GetPropertyStr(c, argv[2], "clientSecret") : JS_UNDEFINED;
    int sn = js_secsrc(c, sv, NULL, NULL, NULL, sec, sizeof sec);
    JS_FreeValue(c, sv);
    JSValue r = sn < 0 ? err(c, sn == SECSRC_REFUSED ? "hands.refused" : "cloud.badArgument") : k && n ? parsed(c, cloud_begin_signin(k, n, id, sn > 0 ? sec : NULL, acc)) : err(c, "cloud.badArgument");
    explicit_bzero(sec, sizeof sec);
    fr(c, k); fr(c, n); fr(c, id); fr(c, acc);
    return r;
}

static JSValue f_open_signin(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    char url[256];
    int ok = id && !cloud_signin_url(id, url, sizeof url) && !open_url(url);
    fr(c, id);
    return JS_NewBool(c, ok);
}

static JSValue f_cancel_signin(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    if (id) cloud_cancel_signin(id);
    fr(c, id);
    return JS_UNDEFINED;
}

static JSValue f_add(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *k = arg(c, argc, argv, 0), *n = arg(c, argc, argv, 1);
    JSValue s = argc > 2 && JS_IsObject(argv[2]) ? JS_JSONStringify(c, argv[2], JS_UNDEFINED, JS_UNDEFINED) : JS_UNDEFINED;
    const char *f = JS_IsString(s) ? JS_ToCString(c, s) : NULL;
    JS_FreeValue(c, s);
    const char *acc = argc > 3 ? prop(c, argv[3], "accountId") : NULL;
    /* { secrets: { name: handle } }: the fields this provider marks secret, typed into secret fields; lord-server writes
     * them into the fields here. A name the provider does not mark secret is refused: nothing else is taken from a field. */
    JSValue sm = argc > 3 && JS_IsObject(argv[3]) ? JS_GetPropertyStr(c, argv[3], "secrets") : JS_UNDEFINED;
    const char *why = NULL;
    size_t fl = 0;
    char *full = k && f && JS_IsObject(sm) ? with_secrets(c, f, sm, k, NULL, &fl, &why) : NULL;
    int refused = JS_IsObject(sm) && !full;
    JS_FreeValue(c, sm);
    int req = 0;
    /* the call first: it sets req (C leaves the order of a call's arguments unspecified) */
    char *res_ = (k && n && f && !refused) ? cloud_add(k, n, full ? full : f, acc, &req) : NULL;
    JSValue r = refused ? err(c, why ? why : "cloud.badArgument") : (k && n && f) ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    secret_free(full);
    fr(c, k); fr(c, n); fr(c, f); fr(c, acc);
    return r;
}

static JSValue f_remove(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    int discard = 0;
    if (argc > 1 && JS_IsObject(argv[1])) {
        JSValue v = JS_GetPropertyStr(c, argv[1], "discardPending");
        if (JS_ToBool(c, v) > 0) discard |= CLOUD_RM_DISCARD;
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[1], "withEncrypted");
        if (JS_ToBool(c, v) > 0) discard |= CLOUD_RM_ENCRYPTED;
        JS_FreeValue(c, v);
    }
    /* with its encrypted folders: the person's own answer (security review of #265) */
    const char *gate = discard & CLOUD_RM_ENCRYPTED ? cloud_person_gate(hands_injecting()) : NULL;
    JSValue r = gate ? err(c, gate) : id ? parsed(c, cloud_remove(id, discard)) : err(c, "cloud.badArgument");
    fr(c, id);
    return r;
}

/* setEnabled(id, on, { how: 'ask' | 'wait' | 'force' }): an account turned off keeps its settings and sign-in */
static JSValue f_set_enabled(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    int on = argc > 1 && JS_ToBool(c, argv[1]) > 0, how = CS_ASK;
    const char *h = argc > 2 && JS_IsObject(argv[2]) ? prop(c, argv[2], "how") : NULL;
    if (h && !strcmp(h, "wait")) how = CS_WAIT_IDLE;
    else if (h && !strcmp(h, "force")) how = CS_FORCE;
    JSValue r = id ? parsed(c, cloud_set_enabled(id, on, how)) : err(c, "cloud.badArgument");
    fr(c, id); fr(c, h);
    return r;
}

static JSValue f_rename(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0), *n = arg(c, argc, argv, 1);
    JSValue r = id && n ? parsed(c, cloud_rename(id, n)) : err(c, "cloud.badArgument");
    fr(c, id); fr(c, n);
    return r;
}

static JSValue f_about(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    if (id) cloud_refresh_about(id);
    fr(c, id);
    return JS_UNDEFINED;
}

static JSValue f_retry(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    cloud_retry(id);                        /* null or no argument: every account not connected */
    fr(c, id);
    return JS_UNDEFINED;
}

static JSValue f_website(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    char *u = id ? cloud_website(id) : NULL;
    fr(c, id);
    JSValue r = u ? JS_NewString(c, u) : JS_NULL;
    free(u);
    return r;
}

static JSValue f_status(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char **p;
    int n = argc ? paths_of(c, argv[0], &p) : -1;
    if (n < 0) return JS_NewObject(c);
    JSValue r = parsed(c, cloud_status(p, n));
    paths_free(c, p, n);
    return r;
}

/* a folder of an account Files shows (docs/CLOUD.md 7.3): nothing is waited for. browse(path, true): the person asked
 * for it (Refresh, GitHub #602), listed from the provider now, at most every CLOUD_ASK_S */
static JSValue f_browse(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *p = arg(c, argc, argv, 0);
    if (p) cloud_browse(p, argc > 1 && JS_ToBool(c, argv[1]) == 1);
    fr(c, p);
    return JS_UNDEFINED;
}

static JSValue keep_(JSContext *c, int argc, JSValueConst *argv, int on) {
    const char **p;
    int n = argc ? paths_of(c, argv[0], &p) : -1;
    if (n < 0) return JS_FALSE;
    cloud_keep(p, n, on);
    paths_free(c, p, n);
    return JS_TRUE;
}
static JSValue f_keep(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return keep_(c, argc, argv, 1); }
static JSValue f_unkeep(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return keep_(c, argc, argv, 0); }

static JSValue f_free(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char **p;
    int n = argc ? paths_of(c, argv[0], &p) : -1;
    if (n < 0) return err(c, "cloud.badArgument");
    JSValue r = parsed(c, cloud_free(p, n));
    paths_free(c, p, n);
    return r;
}

static JSValue req_or(JSContext *c, char *res, int req) {
    if (res) return parsed(c, res);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "req", JS_NewInt32(c, req));
    return o;
}

static JSValue f_link(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *p = arg(c, argc, argv, 0), *e = arg(c, argc, argv, 1);
    int req = 0;
    /* the call first: it sets req (C leaves the order of a call's arguments unspecified) */
    char *res_ = (p) ? cloud_link(p, e ? e : "never", &req) : NULL;
    JSValue r = (p) ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    fr(c, p); fr(c, e);
    return r;
}

static JSValue f_answer(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *st = arg(c, argc, argv, 0), *v = NULL;
    /* the answer: its text, or (what rclone asks for as a password) a secret field's handle */
    char sec[SECSRC_MAX] = "";
    if (argc > 1 && js_secsrc_is(c, argv[1])) {
        int sn = js_secsrc(c, argv[1], NULL, NULL, NULL, sec, sizeof sec);
        if (sn <= 0) { fr(c, st); explicit_bzero(sec, sizeof sec); return err(c, sn == SECSRC_REFUSED ? "hands.refused" : "cloud.badValue"); }
    } else v = arg(c, argc, argv, 1);
    int req = 0, apply = 1;      /* { applyToOthers } (N4), true unless said */
    if (argc > 2 && JS_IsObject(argv[2])) { JSValue x = JS_GetPropertyStr(c, argv[2], "applyToOthers"); if (JS_IsBool(x)) apply = JS_ToBool(c, x) > 0; JS_FreeValue(c, x); }
    /* the call first: it sets req (C leaves the order of a call's arguments unspecified) */
    const char *val = v ? v : sec[0] ? sec : NULL;
    char *res_ = (st && val) ? cloud_answer(st, val, apply, &req) : NULL;
    JSValue r = (st && val) ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    explicit_bzero(sec, sizeof sec);
    fr(c, st); fr(c, v);      /* not wiped: it may be the JS string's own memory */
    return r;
}

static JSValue acc_call(JSContext *c, int argc, JSValueConst *argv, char *(*fn)(const char *, int *)) {
    const char *id = arg(c, argc, argv, 0);
    int req = 0;
    /* the call first: it sets req (C leaves the order of a call's arguments unspecified) */
    char *res_ = (id) ? fn(id, &req) : NULL;
    JSValue r = (id) ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    fr(c, id);
    return r;
}
static JSValue f_trash(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return acc_call(c, argc, argv, cloud_empty_trash); }
static JSValue f_measure(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return acc_call(c, argc, argv, cloud_measure); }
static JSValue f_cancel_measure(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return acc_call(c, argc, argv, cloud_cancel_measure); }

static JSValue f_delete(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char **p;
    int n = argc ? paths_of(c, argv[0], &p) : -1;
    if (n < 0) return err(c, "cloud.badArgument");
    int req = 0;
    /* the call first: it sets req (C leaves the order of a call's arguments unspecified) */
    char *res_ = cloud_delete(p, n, &req);
    JSValue r = req_or(c, res_, req);
    paths_free(c, p, n);
    return r;
}

static JSValue f_search(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *p = arg(c, argc, argv, 0), *n = arg(c, argc, argv, 1);
    int req = 0;
    char *res_ = p && n ? cloud_search(p, n, &req) : NULL;
    JSValue r = (p && n) ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    fr(c, p); fr(c, n);
    return r;
}

static JSValue f_unlink(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *p = arg(c, argc, argv, 0);
    int req = 0;
    /* the call first: it sets req (C leaves the order of a call's arguments unspecified) */
    char *res_ = (p) ? cloud_unlink(p, &req) : NULL;
    JSValue r = (p) ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    fr(c, p);
    return r;
}

static JSValue f_links(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *id = arg(c, argc, argv, 0);
    JSValue r = id ? parsed(c, cloud_links(id)) : JS_NewArray(c);
    fr(c, id);
    return r;
}

static JSValue pause_(JSContext *c, int argc, JSValueConst *argv, int on) {
    const char *id = arg(c, argc, argv, 0);
    cloud_pause(id, on);
    fr(c, id);
    return JS_UNDEFINED;
}
static JSValue f_pause(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return pause_(c, argc, argv, 1); }
static JSValue f_resume(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; return pause_(c, argc, argv, 0); }

static JSValue f_options(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsObject(argv[0])) return err(c, "cloud.badOption");
    JSValue s = JS_JSONStringify(c, argv[0], JS_UNDEFINED, JS_UNDEFINED);
    const char *j = JS_IsString(s) ? JS_ToCString(c, s) : NULL;
    JS_FreeValue(c, s);
    JSValue r = j ? parsed(c, cloud_set_options(j)) : err(c, "cloud.badOption");
    fr(c, j);
    return r;
}

/* ---- encrypted folders ---- */
static JSValue json_arg(JSContext *c, int argc, JSValueConst *argv, int i, const char **out) {
    *out = NULL;
    JSValue s = i < argc && JS_IsObject(argv[i]) ? JS_JSONStringify(c, argv[i], JS_UNDEFINED, JS_UNDEFINED) : JS_UNDEFINED;
    if (JS_IsString(s)) *out = JS_ToCString(c, s);
    return s;
}

static JSValue f_crypt_draft(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    /* the person's own, checked here too while Hands injects an agent's input (security review of #265) */
    const char *gate = cloud_person_gate(hands_injecting());
    if (gate) return err(c, gate);
    const char *id = arg(c, argc, argv, 0), *folder = arg(c, argc, argv, 1), *o = NULL;
    JSValue s = json_arg(c, argc, argv, 2, &o);
    /* { passphrase, salt, again }: secret fields' handles. The repeat is compared here, in lord-server, and what does not
     * match is not used; the passphrase and the salt are written into the options here. */
    static const char *const crypt_names[] = { "passphrase", "salt", NULL };
    const char *why = NULL;
    size_t fl = 0;
    char *full = NULL;
    int refused = 0;
    if (argc > 3 && JS_IsObject(argv[3])) {
        JSValue pv = JS_GetPropertyStr(c, argv[3], "passphrase"), av = JS_GetPropertyStr(c, argv[3], "again"), sv = JS_GetPropertyStr(c, argv[3], "salt");
        int ph = 0, ah = 0, sh = 0;
        if (JS_IsNumber(pv)) JS_ToInt32(c, &ph, pv);
        if (JS_IsNumber(av)) JS_ToInt32(c, &ah, av);
        if (JS_IsNumber(sv)) JS_ToInt32(c, &sh, sv);
        if (!JS_IsUndefined(av) && (ph <= 0 || ah <= 0 || !secfield_same(ph, ah))) { refused = 1; why = "cloud.badArgument"; }
        if (ah > 0) secfield_close(ah);
        if (refused) { if (ph > 0) secfield_close(ph); if (sh > 0) secfield_close(sh); }
        else {
            JSValue m = JS_NewObject(c);
            if (!JS_IsUndefined(pv)) JS_SetPropertyStr(c, m, "passphrase", JS_DupValue(c, pv));
            if (!JS_IsUndefined(sv)) JS_SetPropertyStr(c, m, "salt", JS_DupValue(c, sv));
            full = with_secrets(c, o ? o : "{}", m, NULL, crypt_names, &fl, &why);
            JS_FreeValue(c, m);
            refused = !full;
        }
        JS_FreeValue(c, pv); JS_FreeValue(c, av); JS_FreeValue(c, sv);
    }
    int req = 0;
    char *res_ = id && folder && !refused ? cloud_crypt_draft(id, folder, full ? full : o ? o : "{}", &req) : NULL;
    JSValue r = refused ? err(c, why ? why : "cloud.badArgument") : id && folder ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    secret_free(full);
    fr(c, id); fr(c, folder); fr(c, o);      /* not wiped: it may be the JS string's own memory */
    JS_FreeValue(c, s);
    return r;
}

/* The kit goes where the person chose in the file dialog, with lord.fs's own write rules (home or a mounted disk, never a
 * protected folder), never into a cloud or network folder (CLOUD-ENCRYPTION.md 4.4); lord-server writes it, 0600. */
static int kit_open(const char *path, const char **why) {
    char target[PATH_MAX], dir[PATH_MAX], cloud_root[PATH_MAX];
    int down = 0, r = fsops_resolve_target(path, target, sizeof target, dir, sizeof dir, &down);
    if (r) { *why = r == -2 ? "cloud.kitProtected" : "cloud.kitFailed"; return -1; }
    snprintf(cloud_root, sizeof cloud_root, "%s/Cloud", fsops_home());
    size_t cl = strlen(cloud_root);
    if ((!strncmp(dir, cloud_root, cl) && (!dir[cl] || dir[cl] == '/')) || fsops_remote_path(dir) || fsops_cloud_path(dir)) { *why = "cloud.kitInCloud"; return -1; }
    int fd = fsfar_open(target, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    struct stat st;
    if (fd < 0 || fsfar_fstat(fd, &st) || !S_ISREG(st.st_mode)) { if (fd >= 0) fsfar_close(fd); *why = "cloud.kitFailed"; return -1; }
    return fd;
}

static JSValue f_export_kit(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    /* the person's own, checked here too while Hands injects an agent's input (security review of #265) */
    const char *gate = cloud_person_gate(hands_injecting() || js_run_origin() >= HANDS_ORIGIN_AGENT);
    if (gate) return err(c, gate);
    /* path: also a file made on a worker (ticket.h), which asked the same of the folder (fsasync.c FSO_KIT) */
    int made = argc > 1 && JS_IsNumber(argv[1]);
    const char *target = arg(c, argc, argv, 0), *path = made ? NULL : arg(c, argc, argv, 1), *labels = NULL;
    JSValue s = json_arg(c, argc, argv, 2, &labels);
    JSValue r;
    if (!target || (!path && !made)) r = err(c, "cloud.badArgument");
    else {
        const char *why = NULL;
        int fd = made ? ticket_take_fd(c, argv[1], TK_KIT) : kit_open(path, &why);
        if (fd < 0 && !why) why = "cloud.kitFailed";
        if (fd < 0) r = err(c, why);
        else {
            int req = 0;
            char *res_ = cloud_export_kit(target, fd, labels, &req);
            r = req_or(c, res_, req);
        }
    }
    fr(c, target); fr(c, path); fr(c, labels);
    JS_FreeValue(c, s);
    return r;
}

static JSValue f_add_crypt(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    /* the person's own, checked here too while Hands injects an agent's input (security review of #265) */
    const char *gate = cloud_person_gate(hands_injecting());
    if (gate) return err(c, gate);
    const char *n = arg(c, argc, argv, 0);
    int confirmed = 0;
    if (argc > 1 && JS_IsObject(argv[1])) { JSValue v = JS_GetPropertyStr(c, argv[1], "confirmed"); confirmed = JS_ToBool(c, v) > 0; JS_FreeValue(c, v); }
    int req = 0;
    char *res_ = n ? cloud_add_crypt(n, confirmed, &req) : NULL;
    JSValue r = n ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    fr(c, n);
    return r;
}

/* phase 2: Import Encrypted Folder…. The kit the person chose in the file dialog, read with lord.fs's read rules (a
 * regular file, not a link, at most CLOUD_KIT_MAX bytes); lord-server parses it (cloud_kit_parse: never run) and keeps
 * its key; JS gets the folder, the options and the accounts it can go in, never the key. */
static JSValue f_kit_read(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *gate = cloud_person_gate(hands_injecting());
    if (gate) return err(c, gate);
    const char *path = arg(c, argc, argv, 0);
    if (!path) return err(c, "cloud.badArgument");
    char real[PATH_MAX];
    int down = 0, r = fsops_resolve_readable(path, real, &down);
    fr(c, path);
    if (r) return err(c, "cloud.kitBad");
    int fd = fsfar_open(real, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fsfar_fstat(fd, &st) || !S_ISREG(st.st_mode)) { if (fd >= 0) fsfar_close(fd); return err(c, "cloud.kitBad"); }
    if (st.st_size > CLOUD_KIT_MAX) { fsfar_close(fd); return err(c, "cloud.kitTooBig"); }
    char *buf = malloc(CLOUD_KIT_MAX + 1);
    if (!buf) { fsfar_close(fd); return err(c, "cloud.failed"); }
    size_t n = 0;
    for (;;) {
        ssize_t got = fsfar_pread(fd, buf + n, CLOUD_KIT_MAX + 1 - n, (off_t)n);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) { explicit_bzero(buf, CLOUD_KIT_MAX + 1); free(buf); fsfar_close(fd); return err(c, "cloud.kitBad"); }
        if (got <= 0) break;
        n += (size_t)got;
        if (n > CLOUD_KIT_MAX) break;
    }
    fsfar_close(fd);
    JSValue res = n > CLOUD_KIT_MAX ? err(c, "cloud.kitTooBig") : parsed(c, cloud_kit_load(buf, n, real, st.st_dev, st.st_ino));
    explicit_bzero(buf, CLOUD_KIT_MAX + 1);
    free(buf);
    return res;
}

static JSValue f_import_crypt(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *gate = cloud_person_gate(hands_injecting());
    if (gate) return err(c, gate);
    const char *id = arg(c, argc, argv, 0), *n = arg(c, argc, argv, 1);
    int req = 0;
    char *res_ = id && n ? cloud_import_crypt(id, n, &req) : NULL;
    JSValue r = id && n ? req_or(c, res_, req) : err(c, "cloud.badArgument");
    fr(c, id); fr(c, n);
    return r;
}

static JSValue f_kit_delete(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    const char *gate = cloud_person_gate(hands_injecting());
    if (gate) return err(c, gate);
    return parsed(c, cloud_kit_delete());
}

static JSValue f_crypt_drop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)c; (void)t; (void)argc; (void)argv; cloud_crypt_drop(); return JS_UNDEFINED; }

static JSValue f_restart(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)c; (void)t; (void)argc; (void)argv; cloud_restart(); return JS_UNDEFINED; }
static JSValue f_logname(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)t; (void)argc; (void)argv; return JS_NewString(c, cloud_log_name()); }

static const JSCFunctionListEntry fns[] = {
    JS_CFUNC_DEF("available", 0, f_available),
    JS_CFUNC_DEF("state", 0, f_state),
    JS_CFUNC_DEF("providers", 0, f_providers),
    JS_CFUNC_DEF("beginSignIn", 3, f_begin),
    JS_CFUNC_DEF("openSignInPage", 1, f_open_signin),
    JS_CFUNC_DEF("cancelSignIn", 1, f_cancel_signin),
    JS_CFUNC_DEF("add", 4, f_add),
    JS_CFUNC_DEF("cryptDraft", 4, f_crypt_draft),
    JS_CFUNC_DEF("exportKit", 3, f_export_kit),
    JS_CFUNC_DEF("addCrypt", 2, f_add_crypt),
    JS_CFUNC_DEF("cryptDrop", 0, f_crypt_drop),
    JS_CFUNC_DEF("kitRead", 1, f_kit_read),
    JS_CFUNC_DEF("importCrypt", 2, f_import_crypt),
    JS_CFUNC_DEF("deleteKit", 0, f_kit_delete),
    JS_CFUNC_DEF("answer", 2, f_answer),
    JS_CFUNC_DEF("emptyTrash", 1, f_trash),
    JS_CFUNC_DEF("measure", 1, f_measure),
    JS_CFUNC_DEF("cancelMeasure", 1, f_cancel_measure),
    JS_CFUNC_DEF("delete", 1, f_delete),
    JS_CFUNC_DEF("search", 2, f_search),
    JS_CFUNC_DEF("remove", 2, f_remove),
    JS_CFUNC_DEF("rename", 2, f_rename),
    JS_CFUNC_DEF("setEnabled", 3, f_set_enabled),
    JS_CFUNC_DEF("refreshAbout", 1, f_about),
    JS_CFUNC_DEF("retry", 1, f_retry),
    JS_CFUNC_DEF("websiteUrl", 1, f_website),
    JS_CFUNC_DEF("status", 1, f_status),
    JS_CFUNC_DEF("browse", 2, f_browse),
    JS_CFUNC_DEF("keep", 1, f_keep),
    JS_CFUNC_DEF("unkeep", 1, f_unkeep),
    JS_CFUNC_DEF("free", 1, f_free),
    JS_CFUNC_DEF("link", 2, f_link),
    JS_CFUNC_DEF("unlink", 1, f_unlink),
    JS_CFUNC_DEF("links", 1, f_links),
    JS_CFUNC_DEF("pause", 1, f_pause),
    JS_CFUNC_DEF("resume", 1, f_resume),
    JS_CFUNC_DEF("setOptions", 1, f_options),
    JS_CFUNC_DEF("restart", 0, f_restart),
    JS_CFUNC_DEF("logName", 0, f_logname),
};

void js_cloud_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, fns, sizeof fns / sizeof fns[0]);
    JS_SetPropertyStr(c, lord, "cloud", o);
    if (js_sys_assets() && js_sys_assets()[0]) cloud_set_assets(js_sys_assets());
}

int js_cloud_start(const char *home) {
    if (js_sys_assets() && js_sys_assets()[0]) cloud_set_assets(js_sys_assets());
    int r = cloud_start(home, &cloud_keyring);
    if (!r) cloud_kr_watch();
    return r;
}

void js_cloud_dispatch(void) { cloud_dispatch(js_cloud_event, js_cloud_reply, open_url); }
