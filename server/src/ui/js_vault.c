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
 *   lord.vault.promptDone(prompt, ok)          → answer to Secret Service's unlock prompt
 * Everything is validated here; none of this runs programs or opens caller paths without validating them. */
#include "js_hands.h"
#include "js_vault.h"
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
#include <sys/stat.h>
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

static JSValue f_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *s = vc_poll();
    if (!s) return JS_NULL;
    JSValue r = JS_NewString(c, s);
    vc_poll_free(s);
    return r;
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

static const JSCFunctionListEntry vault_funcs[] = {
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

/* Passwords' channels: the first vault's, which the process is started with, and one for each other vault it has asked for
 * (lord.vault.vaults('open', no); docs/PASSWORDS-VAULTS.md 10), each to that vault's own lord-vault */
typedef struct { unsigned no; int fd; VwRx rx; } AppCh;
static AppCh ch[VC_OPEN_MAX] = { [0 ... VC_OPEN_MAX - 1] = { .fd = -1 } };
static uint32_t app_next = 1;
static int app_inflight;
static char *app_list;                       /* the list changed: the event's JSON, handed on by the next poll */

static AppCh *ch_of(unsigned no) { for (int i = 0; i < VC_OPEN_MAX; i++) if (ch[i].fd >= 0 && ch[i].no == no) return &ch[i]; return NULL; }
static void ch_close(AppCh *k) { close(k->fd); k->fd = -1; k->no = 0; vw_rx_free(&k->rx, &vw_malloc); memset(&k->rx, 0, sizeof k->rx); }
/* { vault: no } of a request's options: the first when it isn't there */
static AppCh *ch_arg(JSContext *c, JSValueConst o) {
    uint32_t no = 0;
    if (JS_IsObject(o)) { JSValue v = JS_GetPropertyStr(c, o, "vault"); if (JS_IsNumber(v)) JS_ToUint32(c, &no, v); JS_FreeValue(c, v); }
    return ch_of(no);
}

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
    return JS_NewBool(c, ch[0].fd >= 0);
}

static JSValue fa_request(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    AppCh *k = argc > 1 ? ch_arg(c, argv[1]) : ch_of(0);
    if (!k) return js_throw_code(c, "vault.unavailable", NULL);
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
    int r = vw_send(k->fd, VW_REQ, id, j, len, fds, nf);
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
    AppCh *k = argc > 3 ? ch_arg(c, argv[3]) : ch_of(0);
    if (!k) return js_throw_code(c, "vault.unavailable", NULL);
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
    int st = verb && fields && json ? js_brokersecret_use(verb, fields, id, k->no, json, fds, nf, out, sizeof out) : -1;
    if (verb) JS_FreeCString(c, verb);
    if (fields) JS_FreeCString(c, fields);
    if (json) JS_FreeCString(c, json);
    for (int i = 0; i < nf; i++) close(fds[i]);        /* the powerbox fds are spent (the session has its own copies) */
    if (st == BST_OK && !strcmp(out, "1")) { app_inflight++; return JS_NewInt32(c, (int32_t)id); }
    if (st == BST_OK && !strcmp(out, "mismatch")) return JS_NewInt32(c, -2);       /* a repeat differs: nothing was sent */
    if (st == BST_ERROR && !strcmp(out, "hands.refused")) return js_throw_code(c, "hands.refused", NULL);
    return js_throw_code(c, st == BST_ERROR ? "sys.badArgument" : "vault.unavailable", NULL);
}

typedef struct { char *s; size_t cap, n; } PollBuf;
/* one more message (its text wiped with the buffer) */
static void poll_add(PollBuf *o, uint32_t id, const char *kind, unsigned no, const char *json, size_t n) {
    size_t need = o->n + n + 112;
    char v[24] = "";
    if (need > o->cap) {
        size_t nc = o->cap ? o->cap * 2 : 4096;
        while (nc < need) nc *= 2;
        char *nb = malloc(nc);
        if (!nb) return;
        if (o->s) { memcpy(nb, o->s, o->n); explicit_bzero(o->s, o->cap); free(o->s); }
        o->s = nb;
        o->cap = nc;
    }
    if (no) snprintf(v, sizeof v, "\"vault\":%u,", no);
    o->n += (size_t)snprintf(o->s + o->n, o->cap - o->n, "%s{\"id\":%u,\"kind\":\"%s\",%s\"data\":", o->n ? "," : "[", id, kind, v);
    if (!n) { json = "{}"; n = 2; }
    memcpy(o->s + o->n, json, n);
    o->n += n;
    o->s[o->n++] = '}';
}

static JSValue fa_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    static const char crash[] = "{\"ev\":\"crash\"}";
    PollBuf o = { 0 };
    for (int i = 0; i < VC_OPEN_MAX; i++) {
        while (ch[i].fd >= 0) {
            VMsg m;
            unsigned no = ch[i].no;
            int r = vw_feed(ch[i].fd, &ch[i].rx, &m, &vw_malloc);
            if (r == 0) break;
            if (r < 0) {                                 /* its lord-vault went away */
                ch_close(&ch[i]);
                poll_add(&o, 0, "evt", no, crash, sizeof crash - 1);
                break;
            }
            for (int f = 0; f < m.nfds; f++) close(m.fds[f]);
            if (m.kind == VW_REP && app_inflight > 0) app_inflight--;
            poll_add(&o, m.id, m.kind == VW_EVT ? "evt" : "rep", no, m.json, m.len);
            vw_msg_free(&m, &vw_malloc);                 /* wipes the text */
        }
    }
    if (app_list) {
        size_t n = strlen(app_list);
        char *e = malloc(n + 32);
        if (e) { int k = snprintf(e, n + 32, "{\"ev\":\"vaults\",\"list\":%s}", app_list); poll_add(&o, 0, "evt", 0, e, (size_t)k); free(e); }
        free(app_list);
        app_list = NULL;
    }
    if (!o.s) return JS_NULL;
    o.s[o.n++] = ']';
    JSValue v = JS_NewStringLen(c, o.s, o.n);
    explicit_bzero(o.s, o.cap);
    free(o.s);
    return v;
}

static JSValue fa_pending(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewInt32(c, app_inflight);
}

static JSValue fa_lock(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)c; (void)t; (void)argc; (void)argv;
    for (int i = 0; i < VC_OPEN_MAX; i++) if (ch[i].fd >= 0 && !vw_send(ch[i].fd, VW_REQ, app_next++, "{\"op\":\"lock\"}", 13, NULL, 0)) app_inflight++;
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
 * typed) | ('remove', no, versions) | ('lock') → { ok }; ('same', to) | ('copy-of', no) → { no }; ('bring', folder) → a place; or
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
    AppCh *had = no ? ch_of(no) : NULL;
    if (had) ch_close(had);                              /* a new one, or none */
    if (opening) {
        AppCh *k = NULL;
        for (int i = 1; i < VC_OPEN_MAX && !k; i++) if (!ch[i].no) k = &ch[i];
        int fd = k ? js_broker_rpc_fd(BOP_VAULTS, p, (uint32_t)n, err, sizeof err) : -1;
        if (fd < 0) { const char *dot = strchr(err, '.'); JS_SetPropertyStr(c, o, "error", JS_NewString(c, !k ? "many" : dot ? dot + 1 : "failed")); return o; }
        k->no = no;
        k->fd = fd;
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
    else { JS_SetPropertyStr(c, o, "ok", JS_TRUE); if (!strcmp(p, "new") || !strcmp(p, "same") || !strcmp(p, "copy-of")) JS_SetPropertyStr(c, o, "no", JS_NewInt32(c, z ? atoi(z) : 0)); }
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
    ch[0].fd = atoi(s);
    if (ch[0].fd <= 2) { ch[0].fd = -1; return; }
    fcntl(ch[0].fd, F_SETFD, FD_CLOEXEC);
    unsetenv("LORD_VAULT_FD");
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, vault_app_funcs, sizeof vault_app_funcs / sizeof vault_app_funcs[0]);
    JS_SetPropertyStr(c, o, "appMode", JS_TRUE);
    JS_SetPropertyStr(c, lord, "vault", o);
}
