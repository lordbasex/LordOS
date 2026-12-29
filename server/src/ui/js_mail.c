/* js_mail.c — lord.mail: Mail, Calendar, Contacts and Reminders through the sandboxed helper
 * lord-maild (server/src/mail, docs/MAIL.md). Here we only validate arguments, open the files
 * the user picked and write the accounts file; IMAP, SMTP, CalDAV, CardDAV, MIME and HTML are
 * handled in lord-maild. Everything is asynchronous: request() returns an id and results arrive
 * through poll().
 *
 *   available()                    is lord-maild installed?
 *   start()                        starts it (it stays up for new-mail notifications)
 *   request(json, [paths])         → id; paths: files to attach or a contact photo (home or media only)
 *   poll()                         → [{id, type: done|err|evt|crash, data}] or null
 *   pending()
 *   config()                       → the accounts file text ("" if none). Never holds passwords.
 *   saveConfig(json)               writes ~/.config/lordos/mail/accounts.json (validated JSON,
 *                                  ≤ 512 KB, 0600, atomic) and reloads the allowed servers
 *   allowImages([urls])            lets lord-maild reach these image hosts for 10 minutes
 *   bind(node, image) / release(image)
 *   cacheDir()                     ~/.local/share/lordos/mail (attachments saved for opening)
 *   oauthStart(acct, text)         Microsoft sign-in for one account (mail/mailoauth.h): "" or a short code; refused
 *                                  ("hands") while an AI agent owns the input
 *   oauthCancel(acct)              stops it
 *   oauthReload(acct)              lord-server reads the account's refresh token from the keyring again (after it
 *                                  was unlocked) and hands it to lord-maild; nothing comes back
 */
#include "js_mail.h"
#include "../secret/secuse.h"
#include "../secret/secuse_app.h"
#include "../secret/secvault.h"
#include "js_secfield.h"
#include <stdlib.h>
#include "js_sys.h"
#include "js_err.h"
#include "ticket.h"
#include "ui.h"
#include "../mail/graphgate.h"
#include "../mail/mailc.h"
#include "../mail/proto.h"
#include "../mail/mailoauth.h"
#include "../hands/hands.h"
#include "js.h"
#include "../mail/unsubgate.h"
#include "../mail/mailkeys.h"
#include "../sec/json.h"
#include "../fsops.h"
#include "../mail/mailxjobs.h"
#include "../mail/mailx.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAIL_REQ_MAX (24u << 20)

static const char *arg_str(JSContext *c, int argc, JSValueConst *argv, int i, size_t *len) {
    if (i >= argc || !JS_IsString(argv[i])) return NULL;
    return JS_ToCStringLen(c, len, argv[i]);
}

static int arg_int(JSContext *c, int argc, JSValueConst *argv, int i, int def) {
    int32_t v = def;
    if (i < argc && JS_IsNumber(argv[i])) JS_ToInt32(c, &v, argv[i]);
    return v;
}

/* A file the user picked: relative to home or absolute, real, inside the allowed roots. */
static int open_user_file(const char *path) {
    char full[PATH_MAX * 2], real[PATH_MAX];
    const char *h = getenv("HOME");
    if (!path || !path[0]) return -1;
    if (path[0] == '/') snprintf(full, sizeof full, "%s", path);
    else if (h) snprintf(full, sizeof full, "%s/%s", h, path);
    else return -1;
    if (!fsfar_realpath(full, real) || !fsops_allowed(real)) return -1;
    int fd = fsfar_open(real, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    if (fsfar_fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > (off_t)(64 << 20)) { fsfar_close(fd); return -1; }
    fcntl(fd, F_SETFL, 0);
    return fd;
}

/* Mail stage 7 (docs/MAIL.md "Import and export"): the file to import may be as large as a mailbox (read only by
 * lord-mailimport); the export's file is the person's new destination, created or truncated, never a protected path. */
#define IMPORT_MAX ((off_t)64 << 30)
static int open_import_file(const char *path) {
    char real[PATH_MAX];
    if (!path || !path[0] || fsops_resolve_readable(path, real, NULL) || !fsops_allowed(real)) return -1;
    int fd = fsfar_open(real, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    if (fsfar_fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > IMPORT_MAX) { fsfar_close(fd); return -1; }
    fcntl(fd, F_SETFL, 0);
    return fd;
}
static int open_export_file(const char *path) {
    char real[PATH_MAX];
    if (!path || !path[0] || fsops_resolve_target(path, real, sizeof real, NULL, 0, NULL)) return -1;
    int fd = fsfar_open(real, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOCTTY | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    struct stat st;
    if (fsfar_fstat(fd, &st) || !S_ISREG(st.st_mode)) { fsfar_close(fd); return -1; }
    return fd;
}

static JSValue f_available(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, mail_available() == 0);
}

static JSValue f_start(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewBool(c, mail_start() == 0);
}

static JSValue f_request(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t len = 0;
    const char *j = arg_str(c, argc, argv, 0, &len);
    if (!j) return js_throw_code(c, "sys.badArgument", NULL);
    if (len > MAIL_REQ_MAX) { JS_FreeCString(c, j); return js_throw_code(c, "mail.requestTooLarge", NULL); }
    /* must be a JSON object with a short "op" */
    JDoc d;
    if (json_parse(j, len, &d, NULL, 0) || !d.root || d.root->type != J_OBJ || !json_str(d.root, "op") || strlen(json_str(d.root, "op")) > 32) {
        if (d.root) json_free(&d);
        JS_FreeCString(c, j);
        return js_throw_code(c, "sys.badArgument", NULL);
    }
    char opn[40];
    snprintf(opn, sizeof opn, "%s", json_str(d.root, "op"));
    json_free(&d);
    int imp = !strcmp(opn, "import"), exp = !strcmp(opn, "export");
    int fds[15], nfds = 0;
    if (argc > 1 && JS_IsArray(c, argv[1])) {
        JSValue lv = JS_GetPropertyStr(c, argv[1], "length");
        int32_t n = 0;
        JS_ToInt32(c, &n, lv);
        JS_FreeValue(c, lv);
        if (n < 0 || n > 15) { JS_FreeCString(c, j); return js_throw_code(c, "mail.tooManyFiles", "max", "15", NULL); }
        for (int i = 0; i < n; i++) {
            JSValue pv = JS_GetPropertyUint32(c, argv[1], (uint32_t)i);
            const char *p = JS_IsString(pv) ? JS_ToCString(c, pv) : NULL;
            /* a number: the file to export to, made on a worker (ticket.h) */
            int fd = exp && JS_IsNumber(pv) ? ticket_take_fd(c, pv, TK_MAIL) : imp ? open_import_file(p) : exp ? open_export_file(p) : open_user_file(p);
            JS_FreeValue(c, pv);
            if (p) JS_FreeCString(c, p);
            if (fd < 0) {
                for (int k = 0; k < nfds; k++) close(fds[k]);
                JS_FreeCString(c, j);
                return js_throw_code(c, "fs.outsideHome", NULL);
            }
            fds[nfds++] = fd;
        }
    }
    /* Microsoft Graph (mail/graphgate.h): an agent's input never changes the mailbox's automatic replies or server rules */
    {
        JDoc od;
        int refuse = 0;
        if (!json_parse(j, len, &od, NULL, 0)) { refuse = graph_op_person_only(json_str(od.root, "op")) && hands_agent_owns_input(); json_free(&od); }
        if (refuse) {
            for (int k = 0; k < nfds; k++) close(fds[k]);
            JS_FreeCString(c, j);
            return js_throw_code(c, "hands.refused", NULL);
        }
    }
    /* a message leaving is the person's own (mailkeys.h mail_send_gate): never on an AI agent's input, nor in a run whose
     * origin is the agent's (a timer or a promise its click set) */
    if (mail_send_gate(j, len, hands_agent_owns_input() || js_run_origin() >= HANDS_ORIGIN_AGENT)) {
        for (int k = 0; k < nfds; k++) close(fds[k]);
        JS_FreeCString(c, j);
        return js_throw_code(c, "hands.refused", NULL);
    }
    /* Mail's keys (mail/mailkeys.c): the person's Send signed / encrypted, Decrypt and Create Key give one-job grants */
    const char *kcode = NULL;
    if (mailkeys_gate(j, len, hands_agent_owns_input(), &kcode)) {
        for (int k = 0; k < nfds; k++) close(fds[k]);
        JS_FreeCString(c, j);
        return js_throw_code(c, kcode && !strcmp(kcode, "hands") ? "hands.refused" : "sys.badArgument", NULL);
    }
    /* (stage 6) a one-click unsubscribe: the person's press lets lord-maild reach that host once (mail/unsubgate.c) */
    if (unsub_gate(j, len, hands_agent_owns_input(), &kcode)) {
        for (int k = 0; k < nfds; k++) close(fds[k]);
        JS_FreeCString(c, j);
        return js_throw_code(c, kcode && !strcmp(kcode, "hands") ? "hands.refused" : "sys.badArgument", NULL);
    }
    /* Calendar's way of making mail leave: an event with guests on a server that writes to them (mailkeys.h) */
    int agent = hands_agent_owns_input() || js_run_origin() >= HANDS_ORIGIN_AGENT;
    if (mail_notify_gate(j, len, agent)) {
        for (int k = 0; k < nfds; k++) close(fds[k]);
        JS_FreeCString(c, j);
        return js_throw_code(c, "hands.refused", NULL);
    }
    size_t ml = 0;
    char *marked = agent ? mail_agent_mark(j, len, &ml) : NULL;
    int id = marked ? mail_request(marked, ml, fds, nfds) : mail_request(j, len, fds, nfds);
    free(marked);
    JS_FreeCString(c, j);
    return JS_NewInt32(c, id);
}

/* lord.mail.authKept(acct, user) → an id; then 'ok' | 'locked' | 'missing' (no keyring yet) | 'none' | 'failed': lord-maild is given the password the keyring
 * keeps for that account (owner "mail", service "mail:<acct>"), read here (secret/secvault.h) and never in JavaScript:
 * what the desktop did with keyring.get and an "auth" request when lord-maild asked (sdk/mail.js answerNeedAuth), and
 * what the isolated Mail's "mail.reauth" does (sec/brokersecret.c). It decides nothing and shows nothing. */
typedef struct { int id; char acct[72]; } AuthKept;
static void auth_kept_done(int r, const char *text, size_t bytes, void *ctx) {
    AuthKept *a = ctx;
    int sent = 0;
    if (r == SECVAULT_OK) {
        char j[SECUSE_MAX];
        int n = sua_mail_auth(j, sizeof j, a->acct, text, bytes);
        sent = n > 0 && mail_request(j, (size_t)n, NULL, 0) > 0;
        explicit_bzero(j, sizeof j);
    }
    js_secret_async_event(a->id, r == SECVAULT_OK ? (sent ? "ok" : "failed") : r == SECVAULT_LOCKED ? "locked" : r == SECVAULT_NOKEYRING ? "missing" : r == SECVAULT_NONE ? "none" : "failed", 0);
    free(a);
}
/* It is asked at login, while lord-vault may still be opening the keyring (a key derivation): lord-server does not wait
 * for the answer (secvault_keyring_async). → an id (> 0; 0: not asked); the word comes as __lordSecretAsync(id, word, 0). */
static JSValue f_auth_kept(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    const char *acct = argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL, *user = argc > 1 && JS_IsString(argv[1]) ? JS_ToCString(c, argv[1]) : NULL;
    int id = 0;
    AuthKept *a = acct && user && acct[0] && strlen(acct) <= 64 && strlen(user) < 256 ? calloc(1, sizeof *a) : NULL;
    if (a) {
        char service[96];
        a->id = js_secret_async_id();
        snprintf(a->acct, sizeof a->acct, "%s", acct);
        snprintf(service, sizeof service, "mail:%s", acct);
        if (secvault_keyring_async("mail", service, user, auth_kept_done, a)) free(a); else id = a->id;
    }
    if (acct) JS_FreeCString(c, acct);
    if (user) JS_FreeCString(c, user);
    return JS_NewInt32(c, id);
}

static JSValue f_poll(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *s = mail_poll();
    if (!s) return JS_NULL;
    JSValue v = JS_ParseJSON(c, s, strlen(s), "<mail>");
    free(s);
    return v;
}

static JSValue f_pending(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewInt32(c, mail_pending());
}

static JSValue f_config(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    int fd = open(mail_config_path(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return JS_NewString(c, "");
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > MAIL_CONFIG_MAX) { close(fd); return JS_NewString(c, ""); }
    char *b = malloc((size_t)st.st_size + 1);
    ssize_t r = b ? read(fd, b, (size_t)st.st_size) : -1;
    close(fd);
    if (r < 0) { free(b); return JS_NewString(c, ""); }
    JSValue v = JS_NewStringLen(c, b, (size_t)r);
    free(b);
    return v;
}

/* The accounts file holds security decisions (which servers lord-maild may reach, trusted
 * certificate fingerprints): JS cannot write it through lord.fs (fsops_protected), only here and,
 * for the isolated Mail app, through the broker (sec/brokermail.c). Both use mail_save_config. */
static JSValue f_save_config(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t len = 0;
    const char *j = arg_str(c, argc, argv, 0, &len);
    if (!j) return js_throw_code(c, "sys.badArgument", NULL);
    int r = mail_save_config(j, len);
    JS_FreeCString(c, j);
    if (r == 1) return js_throw_code(c, "mail.badAccounts", NULL);
    if (r) return js_throw_code(c, "sys.writeFailed", "path", mail_config_path(), NULL);
    return JS_TRUE;
}

static JSValue f_allow_images(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1 || !JS_IsArray(c, argv[0])) return js_throw_code(c, "sys.badArgument", NULL);
    JSValue lv = JS_GetPropertyStr(c, argv[0], "length");
    int32_t n = 0;
    JS_ToInt32(c, &n, lv);
    JS_FreeValue(c, lv);
    if (n < 0) n = 0;
    if (n > 200) n = 200;
    const char *urls[200];
    int k = 0;
    for (int i = 0; i < n; i++) {
        JSValue v = JS_GetPropertyUint32(c, argv[0], (uint32_t)i);
        if (JS_IsString(v)) { const char *s = JS_ToCString(c, v); if (s) { if (strlen(s) < 2048) urls[k++] = s; else JS_FreeCString(c, s); } }
        JS_FreeValue(c, v);
    }
    mail_allow_hosts(urls, k, 600);
    for (int i = 0; i < k; i++) JS_FreeCString(c, urls[i]);
    return JS_UNDEFINED;
}

static JSValue f_bind(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    Node *n = node_get(arg_int(c, argc, argv, 0, -1));
    if (!n || n->type != NODE_IMAGE) return JS_FALSE;
    int handle = arg_int(c, argc, argv, 1, 0);
    if (handle <= 0) {
        image_release(n->img);
        n->img = NULL;
        node_invalidate(n);
        return JS_TRUE;
    }
    int w, h;
    const uint32_t *px = mail_image_lock(handle, &w, &h);
    if (!px) { mail_image_unlock(); return JS_FALSE; }
    Image *img = image_argb(n->img, w, h, px);
    mail_image_unlock();
    if (!img) return JS_FALSE;
    n->img = img;
    node_invalidate(n);
    return JS_TRUE;
}

static JSValue f_release(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    mail_image_release(arg_int(c, argc, argv, 0, 0));
    return JS_UNDEFINED;
}

static JSValue f_cache_dir(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return JS_NewString(c, mail_cache_path());
}

static JSValue f_oauth_start(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_agent_owns_input()) return JS_NewString(c, "hands");
    size_t al = 0, tl = 0;
    const char *a = arg_str(c, argc, argv, 0, &al), *tx = arg_str(c, argc, argv, 1, &tl);
    char err[32] = "";
    int r = a && al <= 32 ? mail_oauth_start(a, tx ? tx : "", err, sizeof err) : -1;
    if (a) JS_FreeCString(c, a);
    if (tx) JS_FreeCString(c, tx);
    return JS_NewString(c, r ? (err[0] ? err : "account") : "");
}

static JSValue f_oauth_cancel(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t al = 0;
    const char *a = arg_str(c, argc, argv, 0, &al);
    if (a) { mail_oauth_cancel(a); JS_FreeCString(c, a); }
    return JS_UNDEFINED;
}

static JSValue f_oauth_reload(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    size_t al = 0;
    const char *a = arg_str(c, argc, argv, 0, &al);
    if (a) { mail_oauth_reload(a); JS_FreeCString(c, a); }
    return JS_UNDEFINED;
}

/* ---- Mail stage 7 (mail/mailxjobs.h; approved by the maintainer on 2026-11-30): the cloud link and meeting prep's local
 * search, the same {ok, text} as the isolated Mail's (js_brokermail.c). In the session a file is a path: the person's
 * own (inside the user's roots, not followed through a symlink) or a cached attachment ("att" from Mail's cache) */
static JSValue x_result(JSContext *c, int ok, const char *text) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "ok", JS_NewBool(c, ok));
    JS_SetPropertyStr(c, o, "text", JS_NewString(c, text ? text : ""));
    return o;
}
static JSValue x_id(JSContext *c, int id, const char *code) {
    char s[48];
    if (id > 0) snprintf(s, sizeof s, "%d", id); else snprintf(s, sizeof s, "%s", code[0] ? code : "failed");
    return x_result(c, id > 0, s);
}
static JSValue f_cloud_accounts(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    char *a = mailx_cloud_accounts();
    JSValue v = x_result(c, a != NULL, a ? a : "failed");
    free(a);
    return v;
}
/* a read-only fd of a regular file with one name, or -1. Never a check and then an open by path: the file is opened
 * with no symlink followed on any part of the way (mx_open_beneath), and the checks run on what was opened.
 *  - att: Mail's own cached attachment, "att/…" under the cache's att folder;
 *  - else the person's own file: its resolved path opened from "/", then the opened descriptor's own path must be inside
 *    the user's roots, readable by Files' rules, not in a protected folder and with no dot-file or dot-folder on it
 *    (settings, LordOS's and Mail's data and caches, the vault). */
static int x_open_ro(const char *path, int att) {
    if (!path) return -1;
    if (att) {                                   /* path is "att/…", already without ".." */
        char dirp[PATH_MAX];
        if (strncmp(path, "att/", 4) || snprintf(dirp, sizeof dirp, "%s/att", mail_cache_path()) >= (int)sizeof dirp) return -1;
        int dir = open(dirp, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dir < 0) return -1;
        int f = mx_open_beneath(dir, path + 4);
        close(dir);
        return f;
    }
    char real[PATH_MAX], got[PATH_MAX];
    if (!fsfar_realpath(path, real) || real[0] != '/' || !real[1]) return -1;
    int root = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) return -1;
    int f = mx_open_beneath(root, real + 1);     /* a part swapped for a link since realpath: refused */
    close(root);
    if (f < 0) return -1;
    if (mx_fd_path(f, got, sizeof got) || !fsops_allowed(got) || !fsops_readable(got) || fsops_protected_resolved(got) || !mx_path_plain(got)) { close(f); return -1; }
    return f;
}
static JSValue f_cloud_link(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_agent_owns_input()) return x_result(c, 0, "hands.refused");
    size_t n = 0, pl = 0;
    const char *j = arg_str(c, argc, argv, 0, &n), *path = arg_str(c, argc, argv, 1, &pl);
    char code[48] = "sys.badArgument";
    int id = -1;
    JDoc d;
    if (j && n <= 4096 && !json_parse(j, n, &d, NULL, 0)) {
        const JVal *o = d.root && d.root->type == J_OBJ ? d.root : NULL;
        const char *acct = o ? json_str(o, "account") : NULL, *folder = o ? json_str(o, "folder") : NULL;
        const char *name = o ? json_str(o, "name") : NULL, *expire = o ? json_str(o, "expire") : NULL, *att = o ? json_str(o, "att") : NULL;
        int src = -1;
        if (att && !path && !strncmp(att, "att/", 4) && !strstr(att, "..")) src = x_open_ro(att, 1);
        else if (!att && path) src = x_open_ro(path, 0);
        if (src < 0) snprintf(code, sizeof code, "badFile");
        else if (acct && folder && name && expire) id = mailx_cloud_start(MX_OWNER_SESSION, src, acct, folder, name, expire, code, sizeof code);
        else close(src);
        json_free(&d);
    }
    if (j) JS_FreeCString(c, j);
    if (path) JS_FreeCString(c, path);
    return x_id(c, id, code);
}
static JSValue f_local_search(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (hands_agent_owns_input()) return x_result(c, 0, "hands.refused");
    size_t n = 0;
    const char *q = arg_str(c, argc, argv, 0, &n);
    char code[48] = "badQuery";
    int id = q && n <= 200 && strlen(q) == n ? mailx_search_start(MX_OWNER_SESSION, q, code, sizeof code) : -1;
    if (q) JS_FreeCString(c, q);
    return x_id(c, id, code);
}
/* localPickResolve(id, [indices] | null): the person's answer in the session's own sheet for a local search (sdk/mailpick.jsx,
 * the "mailpick" shell event): only the ticked hits are answered to Mail; null cancels. Never on an AI agent's input */
static JSValue f_local_pick_resolve(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (argc < 1 || JS_ToInt32(c, &id, argv[0])) return JS_FALSE;
    if (hands_agent_owns_input()) return JS_FALSE;
    int idx[64], n = 0;
    int cancelled = argc < 2 || !JS_IsArray(c, argv[1]);
    if (!cancelled) {
        int32_t len = 0;
        JSValue lv = JS_GetPropertyStr(c, argv[1], "length");
        JS_ToInt32(c, &len, lv);
        JS_FreeValue(c, lv);
        for (int i = 0; i < len && n < 64; i++) {
            JSValue e = JS_GetPropertyUint32(c, argv[1], (uint32_t)i);
            int32_t v = -1;
            if (JS_IsNumber(e) && !JS_ToInt32(c, &v, e) && v >= 0) idx[n++] = v;
            JS_FreeValue(c, e);
        }
    }
    mailx_pick_resolve(id, idx, n, cancelled);
    return JS_TRUE;
}
static JSValue f_job_take(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t id = 0;
    if (argc > 0) JS_ToInt32(c, &id, argv[0]);
    char *r = mailx_take(MX_OWNER_SESSION, id);
    JSValue v = x_result(c, 1, r ? r : "");
    free(r);
    return v;
}

static const JSCFunctionListEntry mail_funcs[] = {
    JS_CFUNC_DEF("available", 0, f_available),
    JS_CFUNC_DEF("start", 0, f_start),
    JS_CFUNC_DEF("request", 2, f_request),
    JS_CFUNC_DEF("authKept", 2, f_auth_kept),
    JS_CFUNC_DEF("poll", 0, f_poll),
    JS_CFUNC_DEF("pending", 0, f_pending),
    JS_CFUNC_DEF("config", 0, f_config),
    JS_CFUNC_DEF("saveConfig", 1, f_save_config),
    JS_CFUNC_DEF("allowImages", 1, f_allow_images),
    JS_CFUNC_DEF("bind", 2, f_bind),
    JS_CFUNC_DEF("release", 1, f_release),
    JS_CFUNC_DEF("cacheDir", 0, f_cache_dir),
    JS_CFUNC_DEF("oauthStart", 2, f_oauth_start),
    JS_CFUNC_DEF("oauthCancel", 1, f_oauth_cancel),
    JS_CFUNC_DEF("oauthReload", 1, f_oauth_reload),
    JS_CFUNC_DEF("cloudAccounts", 0, f_cloud_accounts),
    JS_CFUNC_DEF("cloudLink", 2, f_cloud_link),
    JS_CFUNC_DEF("localSearch", 1, f_local_search),
    JS_CFUNC_DEF("jobTake", 1, f_job_take),
    JS_CFUNC_DEF("localPickResolve", 2, f_local_pick_resolve),
};

void js_mail_register(JSContext *c, JSValue lord) {
    mail_oauth_init();                 /* the token hooks, before lord-maild starts */
    mailx_init();                      /* Mail stage 7: cloud_link replies for the cloud link jobs */
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, mail_funcs, sizeof mail_funcs / sizeof mail_funcs[0]);
    JS_SetPropertyStr(c, lord, "mail", o);
}
