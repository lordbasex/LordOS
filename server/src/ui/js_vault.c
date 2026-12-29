/* js_vault.c — lord.vault: Passwords and the keyring through the confined helper lord-vault (see
 * src/vault/vclient.c and docs/PASSWORDS.md).
 *
 *   lord.vault.available()                     → bool
 *   lord.vault.request(json, { files })        → id; files: [{ path, mode: 'r' | 'w' }]
 *       'r' = an existing file in the home folder or on one of the user's disks (realpath + roots);
 *       'w' = a NEW file (O_EXCL) in a valid lord.fs destination. lord-server opens them and
 *       passes only the fds to lord-vault, which cannot open paths.
 *   lord.vault.poll()                          → JSON text [{ id, kind: 'rep'|'evt', data }] or null
 *   lord.vault.pending()                       → requests without a reply
 *   lord.vault.lock(why)                       → lock the vault (screen lock, user switch)
 *   lord.vault.fidoDevices()                   → [{ path, name, vid, pid }] (without opening them)
 *   lord.vault.fidoAttach(app)                 → { ok, name } — only with the app's usb permission:
 *       lord-server opens /dev/hidrawN and passes the fd to lord-vault; the app never sees it.
 *   lord.vault.fillList()                      → id: the items of every open vault, without a secret, for a sign-in
 *       (vault/vfill.h); its answer comes through poll ("rep", vault 0). 0: as with one vault, the principal's requests
 *   lord.vault.itemId()                        → an item's own number, 32 hexadecimal digits at random (getrandom)
 *   lord.vault.promptDone(prompt, ok)          → answer to Secret Service's unlock prompt
 * Everything is validated here; none of this runs programs or opens caller paths without validating them. */
#include "js_hands.h"
#include "js_vault.h"
#include "vaultch.h"
#include "js_brokersecret.h"
#include "../sec/broker.h"
#include "js_sys.h"
#include "js.h"
#include "js_err.h"
#include "ticket.h"
#include "../fsops.h"
#include "../sec/perms.h"
#include "../vault/vclient.h"
#include "../vault/vplace.h"
#include "../vault/vfill.h"
#include "../safe/safelist.h"
#include "../secret/secfield.h"
#include "../secret/secuse.h"
#include "../vault/fidodev.h"
#include "../vault/vwire.h"
#include "js_broker.h"
#include "../sec/broker.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int open_read(const char *path) {
    char full[PATH_MAX * 2], real[PATH_MAX];
    const char *home = getenv("HOME");
    if (!path || !path[0]) return -1;
    if (path[0] == '/') snprintf(full, sizeof full, "%s", path);
    else if (home) snprintf(full, sizeof full, "%s/%s", home, path);
    else return -1;
    if (!realpath(full, real) || !fsops_allowed(real)) return -1;
    int fd = open(real, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
    struct stat st;
    if (fd < 0) return -1;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return -1; }
    fcntl(fd, F_SETFL, 0);
    return fd;
}

static int open_write(const char *path) {
    char target[PATH_MAX + 300];
    if (!path || js_sys_resolve_target(path, target, sizeof target)) return -1;
    return open(target, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
}

static JSValue f_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, vc_available());
}

static JSValue f_request(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    HANDS_GUARD(c);                         /* never on an AI agent's input (Hands) */
    if (js_run_origin() >= HANDS_ORIGIN_AGENT) return js_throw_code(c, "hands.refused", NULL);     /* nor on the answer to one (a file it had made) */
    (void)t;
    if (argc < 1 || !JS_IsString(argv[0])) return js_throw_code(c, "sys.badArgument", NULL);
    size_t len;
    const char *j = JS_ToCStringLen(c, &len, argv[0]);
    if (!j) return JS_EXCEPTION;
    if (len > (32u << 20)) { JS_FreeCString(c, j); return js_throw_code(c, "vault.requestTooLarge", NULL); }
    int fds[4], nf = 0;
    if (argc > 1 && JS_IsObject(argv[1])) {
        JSValue files = JS_GetPropertyStr(c, argv[1], "files");
        if (JS_IsArray(c, files)) {
            JSValue lv = JS_GetPropertyStr(c, files, "length");
            int32_t n = 0;
            JS_ToInt32(c, &n, lv);
            JS_FreeValue(c, lv);
            for (int i = 0; i < n && i < 4; i++) {
                JSValue f = JS_GetPropertyUint32(c, files, (uint32_t)i);
                JSValue pv = JS_GetPropertyStr(c, f, "path"), mv = JS_GetPropertyStr(c, f, "mode");
                const char *p = JS_IsString(pv) ? JS_ToCString(c, pv) : NULL;
                const char *m = JS_IsString(mv) ? JS_ToCString(c, mv) : NULL;
                int out = m && !strcmp(m, "w");
                errno = 0;
                int fd = out && JS_IsNumber(pv) ? ticket_take_fd(c, pv, TK_VAULT) : !p ? -1 : out ? open_write(p) : open_read(p);     /* a number: made on a worker (ticket.h) */
                int err = errno;
                if (p) JS_FreeCString(c, p);
                if (m) JS_FreeCString(c, m);
                JS_FreeValue(c, pv); JS_FreeValue(c, mv); JS_FreeValue(c, f);
                if (fd < 0) {
                    for (int k = 0; k < nf; k++) close(fds[k]);
                    JS_FreeValue(c, files);
                    JS_FreeCString(c, j);
                    return js_throw_code(c, err == EEXIST ? "fs.exists" : "fs.outsideHome", NULL);
                }
                fds[nf++] = fd;
            }
        }
        JS_FreeValue(c, files);
    }
    int id = vc_request(j, len, fds, nf);
    JS_FreeCString(c, j);
    if (id < 0) return js_throw_code(c, "vault.unavailable", NULL);
    return JS_NewInt32(c, id);
}

/* lord.vault.unlockLogin(handle): the keyring's unlock prompt with a secret field (secret/secfield.h,
 * docs/TEXT-INPUT-SECRET.md). The request lord.vault.request sent before, {"op":"unlock","v":"login","method":
 * "session","password":…}, built here from the field's buffer and sent to lord-vault the same way (the same kind of
 * request, with a JavaScript request's rights); its id comes back and the answer arrives through poll like any other.
 * The field is wiped and closed whatever happens. → the id, or 0: nothing typed or not an open field */
static void unlock_send(const char *text, size_t bytes, void *ctx) {
    int *id = ctx;
    char j[SECUSE_MAX];
    int n = secuse_keyring_unlock(j, sizeof j, text, bytes);
    *id = n > 0 ? vc_request(j, (size_t)n, NULL, 0) : -1;
    explicit_bzero(j, sizeof j);
}
static JSValue f_unlock_login(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0;
    if (argc > 0) JS_ToInt32(c, &h, argv[0]);
    if (hands_delivering() || hands_agent_owns_input()) { if (h > 0) secfield_close(h); return js_throw_code(c, "hands.refused", NULL); }
    int id = -1;
    if (h > 0) secfield_take(h, unlock_send, &id);
    return JS_NewInt32(c, id > 0 ? id : 0);
}

typedef struct { JSContext *c; JSValue list; } Polled;
static void polled(uint32_t id, int evt, const char *json, size_t n, void *x) {
    Polled *p = x;
    if (!JS_IsObject(p->list)) p->list = JS_NewArray(p->c);
    vaultch_msg(p->c, p->list, id, evt ? "evt" : "rep", 0, json, n);
}
static double now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6; }
static JSValue f_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    Polled p = { c, JS_NULL };
    vc_poll_each(polled, &p);
    char *j;
    uint32_t id;
    size_t n;
    while ((j = vfill_take(now_ms(), &id, &n))) { polled(id, 0, j, n, &p); explicit_bzero(j, n); free(j); }
    return p.list;
}

static JSValue f_fill_list(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    HANDS_GUARD(c);                         /* never on an AI agent's input, nor on the answer to one, as request */
    if (js_run_origin() >= HANDS_ORIGIN_AGENT) return js_throw_code(c, "hands.refused", NULL);
    (void)t; (void)argc; (void)argv;
    int err = 0;
    uint32_t id = vfill_start(now_ms(), &err);
    if (err == VFILL_WATCHED) return JS_NewInt32(c, -1);
    if (err) return js_throw_code(c, "vault.unavailable", NULL);
    return JS_NewUint32(c, id);
}

/* a number and nothing else: what is saved with it goes through the calls that save, each with its own checks */
static JSValue f_item_id(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    unsigned char r[16];
    char h[33];
    if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) return js_throw_code(c, "vault.unavailable", NULL);
    for (int i = 0; i < 16; i++) snprintf(h + 2 * i, 3, "%02x", r[i]);
    return JS_NewString(c, h);
}

static JSValue f_pending(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewInt32(c, vc_pending());
}

static JSValue f_lock(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *w = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    vc_lock_all(w ? w : "screen");
    if (w) JS_FreeCString(c, w);
    return JS_UNDEFINED;
}

static JSValue f_fido_devices(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    FidoDev d[8];
    int n = fidodev_list(d, 8);
    JSValue a = JS_NewArray(c);
    for (int i = 0; i < n; i++) {
        JSValue o = JS_NewObject(c);
        JS_SetPropertyStr(c, o, "path", JS_NewString(c, d[i].path));
        JS_SetPropertyStr(c, o, "name", JS_NewString(c, d[i].name));
        JS_SetPropertyStr(c, o, "vid", JS_NewInt32(c, (int)d[i].vid));
        JS_SetPropertyStr(c, o, "pid", JS_NewInt32(c, (int)d[i].pid));
        JS_SetPropertyUint32(c, a, (uint32_t)i, o);
    }
    return a;
}

static JSValue f_fido_attach(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *app = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    int ok = app && perm_get(app, PERM_USB) == PERM_ALLOW;
    if (app) JS_FreeCString(c, app);
    if (!ok) return js_throw_code(c, "perm.usbDenied", NULL);
    char name[128] = "";
    int r = vc_fido_attach(name, sizeof name);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ok", JS_NewBool(c, r == 0));
    if (r) JS_SetPropertyStr(c, o, "error", JS_NewString(c, r == -1 ? "no-device" : "no-access"));
    else JS_SetPropertyStr(c, o, "name", JS_NewString(c, name));
    return o;
}

static JSValue f_prompt_done(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    uint32_t p = 0;
    if (argc > 0) JS_ToUint32(c, &p, argv[0]);
    vc_prompt_done(p, argc > 1 && JS_ToBool(c, argv[1]));
    return JS_UNDEFINED;
}

/* offer(path) → what the file is, to ask the person about it in Passwords (vplace.h vplace_offer). The shell's only: an isolated or a
 * Linux app can ask for a file to be opened, as with any other. Never on an agent's input, nor with a remote viewer here */
static int (*alone_fn)(void);
void js_vault_set_alone(int (*fn)(void)) { alone_fn = fn; vfill_set_alone(fn); }
static JSValue f_offer(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    HANDS_GUARD(c);
    (void)t;
    if (alone_fn && !alone_fn()) return JS_ParseJSON(c, "{\"why\":\"remote\"}", 16, "<offer>");
    size_t n = 0;
    const char *p = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &n, argv[0]) : NULL;
    if (!p || strlen(p) != n) { JS_FreeCString(c, p); return js_throw_code(c, "sys.badArgument", NULL); }
    static char j[3 * PATH_MAX];
    vplace_offer(p, j, sizeof j);
    JS_FreeCString(c, p);
    return JS_ParseJSON(c, j, strlen(j), "<offer>");
}

static const JSCFunctionListEntry vault_funcs[] = {
    JS_CFUNC_DEF("offer", 1, f_offer),
    JS_CFUNC_DEF("fillList", 0, f_fill_list),
    JS_CFUNC_DEF("itemId", 0, f_item_id),
    JS_CFUNC_DEF("available", 0, f_available),
    JS_CFUNC_DEF("request", 2, f_request),
    JS_CFUNC_DEF("poll", 0, f_poll),
    JS_CFUNC_DEF("pending", 0, f_pending),
    JS_CFUNC_DEF("lock", 1, f_lock),
    JS_CFUNC_DEF("fidoDevices", 0, f_fido_devices),
    JS_CFUNC_DEF("fidoAttach", 1, f_fido_attach),
    JS_CFUNC_DEF("promptDone", 2, f_prompt_done),
    JS_CFUNC_DEF("unlockLogin", 1, f_unlock_login),
};

/* a folder in an open safe: by what lord-server knows, and by the disk it is on, with no safe opened in this session */
static int in_safe(const char *dir) { struct stat st; return safelist_inside(dir) || (!stat(dir, &st) && safelist_dev(st.st_dev)); }

void js_vault_register(JSContext *c, JSValue lord) {
    vplace_set_safe(in_safe);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, vault_funcs, sizeof vault_funcs / sizeof vault_funcs[0]);
    JS_SetPropertyStr(c, lord, "vault", o);
    vc_start();               /* the keyring and Secret Service run from the start of the session */
}

/* ================= app mode =================
 * The Passwords app runs as its own sandboxed process (lord-server --app passwords). lord-server
 * gave it a channel of its own to lord-vault (vc_attach_app, env LORD_VAULT_FD): requests and
 * replies, including revealed secrets, travel between the two sandboxed processes only; lord-server
 * never sees them. Same lord.vault API as in the shell, except that files are fds the user picked
 * in the system dialog (powerbox): request(json, { fds: [fd…] }). */

static uint32_t app_next = 1;
static int app_inflight;
static char *app_list;                       /* the list changed: the event's JSON, handed on by the next poll */

/* { vault: no } of a request's options: the first when it isn't there */
static unsigned no_arg(JSContext *c, JSValueConst o) {
    uint32_t no = 0;
    if (JS_IsObject(o)) { JSValue v = JS_GetPropertyStr(c, o, "vault"); if (JS_IsNumber(v)) JS_ToUint32(c, &no, v); JS_FreeValue(c, v); }
    return no;
}

static int app_key;                                     /* a security key came or went since the last poll */
void js_vault_key(void) { app_key = 1; }

void js_vault_list(const char *json, size_t n) {
    char *t = malloc(n + 1);
    if (!t) return;
    memcpy(t, json, n);
    t[n] = 0;
    free(app_list);
    app_list = t;
}

static JSValue fa_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, vaultch_fd(0) >= 0);
}

static JSValue fa_request(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int kfd = vaultch_fd(argc > 1 ? no_arg(c, argv[1]) : 0);
    if (kfd < 0) return js_throw_code(c, "vault.unavailable", NULL);
    if (argc < 1 || !JS_IsString(argv[0])) return js_throw_code(c, "sys.badArgument", NULL);
    size_t len;
    const char *j = JS_ToCStringLen(c, &len, argv[0]);
    if (!j) return JS_EXCEPTION;
    int fds[VW_MAX_FDS], nf = 0;
    if (argc > 1 && JS_IsObject(argv[1])) {
        JSValue arr = JS_GetPropertyStr(c, argv[1], "fds");
        if (JS_IsArray(c, arr)) {
            JSValue lv = JS_GetPropertyStr(c, arr, "length");
            int32_t n = 0;
            JS_ToInt32(c, &n, lv);
            JS_FreeValue(c, lv);
            for (int i = 0; i < n && nf < VW_MAX_FDS; i++) {
                JSValue v = JS_GetPropertyUint32(c, arr, (uint32_t)i);
                int32_t fd = -1;
                JS_ToInt32(c, &fd, v);
                JS_FreeValue(c, v);
                if (fd > 2) fds[nf++] = fd;
            }
        }
        JS_FreeValue(c, arr);
    }
    uint32_t id = app_next++;
    if (app_next > 0x7fffffff) app_next = 1;
    int r = vw_send(kfd, VW_REQ, id, j, len, fds, nf);
    JS_FreeCString(c, j);
    for (int i = 0; i < nf; i++) close(fds[i]);        /* the powerbox fds are spent */
    if (r) return js_throw_code(c, "vault.unavailable", NULL);
    app_inflight++;
    return JS_NewInt32(c, (int32_t)id);
}

/* lord.vault.requestSecret(verb, fields, json, { fds }) → the request's id (docs/TEXT-INPUT-SECRET.md "Isolated apps"):
 * a request whose secret members are typed into secret fields, which are the session's. This process names a verb of
 * the session's closed table (secret/secuse_app.c: "vault.unlock", "vault.create"…), the fields ("name=handle,…") and
 * the plain members; the session puts the request together and hands it to lord-vault as this app's own (app-req),
 * and the answer comes here, on this app's channel, under the id returned (lord.vault.poll), as any other. -2: a repeat
 * differs, and nothing was sent. */
static JSValue fa_request_secret(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    unsigned vno = argc > 3 ? no_arg(c, argv[3]) : 0;
    if (vaultch_fd(vno) < 0) return js_throw_code(c, "vault.unavailable", NULL);
    if (argc < 3 || !JS_IsString(argv[0]) || !JS_IsString(argv[1]) || !JS_IsString(argv[2])) return js_throw_code(c, "sys.badArgument", NULL);
    int fds[VW_MAX_FDS], nf = 0;
    if (argc > 3 && JS_IsObject(argv[3])) {
        JSValue arr = JS_GetPropertyStr(c, argv[3], "fds");
        if (JS_IsArray(c, arr)) {
            JSValue lv = JS_GetPropertyStr(c, arr, "length");
            int32_t n = 0;
            JS_ToInt32(c, &n, lv);
            JS_FreeValue(c, lv);
            for (int i = 0; i < n && nf < VW_MAX_FDS; i++) {
                JSValue v = JS_GetPropertyUint32(c, arr, (uint32_t)i);
                int32_t fd = -1;
                JS_ToInt32(c, &fd, v);
                JS_FreeValue(c, v);
                if (fd > 2) fds[nf++] = fd;
            }
        }
        JS_FreeValue(c, arr);
    }
    const char *verb = JS_ToCString(c, argv[0]), *fields = JS_ToCString(c, argv[1]), *json = JS_ToCString(c, argv[2]);
    uint32_t id = app_next++;
    if (app_next > 0x7fffffff) app_next = 1;
    char out[128];
    int st = verb && fields && json ? js_brokersecret_use(verb, fields, id, vno, json, fds, nf, out, sizeof out) : -1;
    if (verb) JS_FreeCString(c, verb);
    if (fields) JS_FreeCString(c, fields);
    if (json) JS_FreeCString(c, json);
    for (int i = 0; i < nf; i++) close(fds[i]);        /* the powerbox fds are spent (the session has its own copies) */
    if (st == BST_OK && !strcmp(out, "1")) { app_inflight++; return JS_NewInt32(c, (int32_t)id); }
    if (st == BST_OK && !strcmp(out, "mismatch")) return JS_NewInt32(c, -2);       /* a repeat differs: nothing was sent */
    if (st == BST_ERROR && !strcmp(out, "hands.refused")) return js_throw_code(c, "hands.refused", NULL);
    return js_throw_code(c, st == BST_ERROR ? "sys.badArgument" : "vault.unavailable", NULL);
}

static JSValue fa_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int reps = 0;
    JSValue v = vaultch_poll(c, &reps);
    app_inflight = reps < app_inflight ? app_inflight - reps : 0;
    if (app_list) {
        if (!JS_IsObject(v)) v = JS_NewArray(c);
        vaultch_msg(c, v, 0, "vaults", 0, app_list, strlen(app_list));
        free(app_list);
        app_list = NULL;
    }
    if (app_key) {
        if (!JS_IsObject(v)) v = JS_NewArray(c);
        vaultch_msg(c, v, 0, "key", 0, "{}", 2);
        app_key = 0;
    }
    return v;
}

static JSValue fa_pending(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewInt32(c, app_inflight);
}

static void lock_one(int fd) { if (!vw_send(fd, VW_REQ, app_next++, "{\"op\":\"lock\"}", 13, NULL, 0)) app_inflight++; }
static JSValue fa_lock(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    vaultch_each(lock_one);
    return JS_UNDEFINED;
}

static JSValue fa_fido_attach(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    uint32_t no = 0;
    char name[128] = "", err[64] = "";
    if (argc > 0 && JS_IsNumber(argv[0])) JS_ToUint32(c, &no, argv[0]);
    int r = js_broker_vault_fido(no, name, sizeof name, err, sizeof err);
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ok", JS_NewBool(c, r == 0));
    if (r) JS_SetPropertyStr(c, o, "error", JS_NewString(c, err));
    else JS_SetPropertyStr(c, o, "name", JS_NewString(c, name));
    return o;
}

/* lord.vault.keyState([number]) → { keys, name } of the security keys that are plugged in, or { error }; with one, lord-vault has it for "key-state" and "key-pin" */
static JSValue fa_key_state(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    uint32_t no = 0;
    char err[64] = "", *j = NULL;
    if (argc > 0 && JS_IsNumber(argv[0])) JS_ToUint32(c, &no, argv[0]);
    if (!js_broker_vault_fido_state(no, &j, err, sizeof err)) {
        JSValue v = JS_ParseJSON(c, j, strlen(j), "<key>");
        free(j);
        return v;
    }
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "error", JS_NewString(c, err));
    return o;
}

/* lord.vault.place('suggested', folder, name) | ('save', name) | ('open') → { to, … } | null when the person cancels; or
 * { error }: why the vault can't be there. The system's dialog is drawn by lord-server (BOP_VAULT_PLACE) */
static JSValue fa_place(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *s[3] = { "", "", "" };
    char *out = NULL, err[64];
    for (int i = 0; i < 3 && i < argc; i++) if (JS_IsString(argv[i])) { const char *x = JS_ToCString(c, argv[i]); if (x) s[i] = x; }
    int r = js_broker_vault_place(s[0], s[1], s[2], &out, err, sizeof err);
    for (int i = 0; i < 3; i++) if (s[i][0]) JS_FreeCString(c, s[i]);
    if (r > 0) return JS_NULL;
    if (r < 0) { JSValue o = JS_NewObject(c); JS_SetPropertyStr(c, o, "error", JS_NewString(c, err)); return o; }
    JSValue v = JS_ParseJSON(c, out, strlen(out), "<place>");
    free(out);
    return v;
}

/* lord.vault.vaults('list') → { max, vaults: […] } | ('open', no) → { ok } (its requests are lord.vault.request's with { vault: no },
 * and what comes from it says vault: no) | ('left', no) | ('new', name, color, icon) → { no } | ('set', no, name, color, icon,
 * typed) | ('remove', no, versions) | ('pipe', from, to) → { no }: the number of the pipe an item goes by (vault/vmove.h) | ('lock') | ('told') → { ok }; ('same', to) | ('copy-of', no) → { no }; ('bring', folder) → a place; or
 * { error }. The person's vaults, by lord-server (BOP_VAULTS, sec/brokervaults.c) */
static JSValue fa_vaults(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char p[1024], err[64] = "";
    size_t n = 0;
    for (int i = 0; i < argc && i < 6; i++) {
        size_t l;
        const char *s = JS_IsBool(argv[i]) ? NULL : JS_ToCStringLen(c, &l, argv[i]);
        if (JS_IsBool(argv[i])) { if (n + 2 < sizeof p) { p[n++] = JS_ToBool(c, argv[i]) ? '1' : '0'; p[n++] = 0; } continue; }
        if (!s) return JS_EXCEPTION;
        int bad = n + l + 1 > sizeof p || memchr(s, 0, l) != NULL;
        if (!bad) { memcpy(p + n, s, l + 1); n += l + 1; }
        JS_FreeCString(c, s);
        if (bad) return js_throw_code(c, "sys.badArgument", NULL);
    }
    if (!n) return js_throw_code(c, "sys.badArgument", NULL);
    n--;
    JSValue o = JS_NewObject(c);
    uint32_t no = 0;
    int opening = !strcmp(p, "open");
    if (argc > 1 && (opening || !strcmp(p, "left") || !strcmp(p, "remove"))) JS_ToUint32(c, &no, argv[1]);
    if (no) vaultch_close(no);                           /* a new one, or none */
    if (opening) {
        int k = vaultch_free(), fd = k ? js_broker_rpc_fd(BOP_VAULTS, p, (uint32_t)n, err, sizeof err) : -1;
        if (fd < 0) { const char *dot = strchr(err, '.'); JS_SetPropertyStr(c, o, "error", JS_NewString(c, !k ? "many" : dot ? dot + 1 : "failed")); return o; }
        if (vaultch_add(no, fd)) { close(fd); JS_SetPropertyStr(c, o, "error", JS_NewString(c, "failed")); return o; }
        JS_SetPropertyStr(c, o, "ok", JS_TRUE);
        return o;
    }
    int st = BST_ERROR;
    char *out = NULL;
    uint32_t ol = 0;
    int r = js_broker_rpc(BOP_VAULTS, p, (uint32_t)n, &st, &out, &ol);
    char *z = r || !out ? NULL : malloc(ol + 1);
    if (z) { memcpy(z, out, ol); z[ol] = 0; }
    free(out);
    if (r || st != BST_OK) JS_SetPropertyStr(c, o, "error", JS_NewString(c, st == BST_DENIED ? "denied" : z && *z ? z : "failed"));
    else if (!strcmp(p, "list") || !strcmp(p, "bring")) { JS_FreeValue(c, o); o = z ? JS_ParseJSON(c, z, ol, "<vaults>") : JS_NULL; }
    else { JS_SetPropertyStr(c, o, "ok", JS_TRUE); if (!strcmp(p, "new") || !strcmp(p, "pipe") || !strcmp(p, "same") || !strcmp(p, "copy-of")) JS_SetPropertyStr(c, o, "no", JS_NewInt32(c, z ? atoi(z) : 0)); }
    free(z);
    return o;
}

static JSValue fa_noop(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) { (void)c; (void)t; (void)argc; (void)argv; return JS_UNDEFINED; }

static const JSCFunctionListEntry vault_app_funcs[] = {
    JS_CFUNC_DEF("available", 0, fa_available),
    JS_CFUNC_DEF("request", 2, fa_request),
    JS_CFUNC_DEF("requestSecret", 4, fa_request_secret),
    JS_CFUNC_DEF("poll", 0, fa_poll),
    JS_CFUNC_DEF("pending", 0, fa_pending),
    JS_CFUNC_DEF("lock", 1, fa_lock),
    JS_CFUNC_DEF("fidoAttach", 1, fa_fido_attach),
    JS_CFUNC_DEF("keyState", 1, fa_key_state),
    JS_CFUNC_DEF("place", 3, fa_place),
    JS_CFUNC_DEF("vaults", 6, fa_vaults),
    JS_CFUNC_DEF("promptDone", 2, fa_noop),
};

/* ---- lord.keyring of an isolated .lpk app (any app without its own vault channel) ----
 *   lord.keyring.request(op, service, account, label, secret) → JSON text of lord-vault's reply
 *       op: 'get' | 'set' | 'delete' | 'list'. It goes through the broker (BOP_KEYRING); lord-server
 *       sets the owner from the verified app id, so the app only reaches its own items (or those
 *       the user agreed to share with it). Errors are thrown as codes (keyring.*, vault.unavailable).
 * The reply buffer may hold a secret: it is wiped once it is a JS string. */

static JSValue fk_request(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *v[5] = { 0 };
    size_t l[5] = { 0 }, total = 0;
    for (int i = 0; i < 5; i++) {
        if (i < argc && !JS_IsUndefined(argv[i]) && !JS_IsNull(argv[i])) {
            v[i] = JS_ToCStringLen(c, &l[i], argv[i]);
            if (!v[i]) { for (int k = 0; k < i; k++) if (v[k]) JS_FreeCString(c, v[k]); return JS_EXCEPTION; }
        }
        total += l[i] + 1;
    }
    char *p = total <= BROKER_MAX_MSG ? malloc(total) : NULL;
    size_t o = 0;
    for (int i = 0; i < 5 && p; i++) {
        if (l[i] && memchr(v[i], 0, l[i])) { explicit_bzero(p, total); free(p); p = NULL; break; }   /* no NUL inside a field */
        if (l[i]) memcpy(p + o, v[i], l[i]);
        o += l[i];
        if (i < 4) p[o++] = 0;
    }
    for (int i = 0; i < 5; i++) if (v[i]) JS_FreeCString(c, v[i]);
    if (!p) return js_throw_code(c, "keyring.badRequest", NULL);
    int st = BST_ERROR;
    char *out = NULL;
    uint32_t ol = 0;
    int r = js_broker_rpc(BOP_KEYRING, p, (uint32_t)o, &st, &out, &ol);
    explicit_bzero(p, total);
    free(p);
    if (r) { free(out); return js_throw_code(c, "vault.unavailable", NULL); }
    JSValue res;
    if (st == BST_OK) res = JS_NewStringLen(c, out ? out : "{}", out ? ol : 2);
    else {
        char line[128];
        snprintf(line, sizeof line, "%.*s", (int)(out && ol < sizeof line ? ol : 0), out ? out : "");
        res = js_throw_line(c, lerr_is(line) ? line : "keyring.failed");
    }
    if (out) { explicit_bzero(out, ol); free(out); }
    return res;
}

static const JSCFunctionListEntry keyring_app_funcs[] = { JS_CFUNC_DEF("request", 5, fk_request) };

void js_vault_register_app(JSContext *c, JSValue lord) {
    const char *s = getenv("LORD_VAULT_FD");
    if (!s) {                                            /* a .lpk app: its own keyring items only */
        JSValue k = JS_NewObject(c);
        JS_SetPropertyFunctionList(c, k, keyring_app_funcs, sizeof keyring_app_funcs / sizeof keyring_app_funcs[0]);
        JS_SetPropertyStr(c, lord, "keyring", k);
        return;
    }
    int fd = atoi(s);
    if (fd <= 2 || vaultch_add(0, fd)) return;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    unsetenv("LORD_VAULT_FD");
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, vault_app_funcs, sizeof vault_app_funcs / sizeof vault_app_funcs[0]);
    JS_SetPropertyStr(c, o, "appMode", JS_TRUE);
    JS_SetPropertyStr(c, lord, "vault", o);
}
