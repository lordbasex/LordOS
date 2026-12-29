/* brokersecret.c — secret fields for the isolated SYSTEM apps (BOP_SECRET; docs/TEXT-INPUT-SECRET.md "Isolated apps";
 * approved by the maintainer on 2026-12-03). Never a third-party or packaged app.
 *
 * The field lives here, in the session's lord-server (secret/secfield.c): this computer's keys reach lord-server before
 * any Wayland client, so a field with the keys takes exactly the keys that type and the app is sent none of them. The
 * app owns only a handle. A handle belongs to the connection that added it (its process: the field's owner); no other
 * connection and not the shell can name it. The app is told what the shell is told of its own fields: a handle, a
 * closed word and a count (the "secret" event).
 *
 * payload "verb\0…":
 *   add                       → handle (decimal) | 0
 *   focus\0<h>                → 1 | 0   the field the app's keys go to; 0: none. It HAS the keys only while one of the
 *                               app's windows has the keyboard (brokersecret_wl_focus): they are taken back the moment
 *                               another window gets it, and given again when the app's does
 *   close\0<h>                → 1 | 0   wiped and closed (never refused)
 *   chars\0<h>                → count
 *   same\0<a>\0<b>            → 1 | 0
 *   paste\0<h>                → 1 | 0   lord-server's own copy of the clipboard, added here. Only for a paste the
 *                               person just gave this app (the compositor saw it reach the app's window, or the
 *                               clipboard panel pasted into it: the same one-time grant BOP_CLIP_GET takes, used up
 *                               here): an app can't pull the clipboard into a field by itself, nor learn its length.
 *                               As for the desktop's own fields: a secret on the clipboard is pasted (a password
 *                               copied to be typed here), but nothing is while an AI agent is connected and the
 *                               clipboard holds a secret (main.c secfield_paste_text). Ctrl+V and Shift+Insert typed
 *                               into a field that has the keys never come here: lord-server pastes by itself
 *   check\0<h>\0<rule>        → the rule's answer (secret/seccheck.h: "hex64" → 1 | 0; "strength" → "score bits common")
 *   caps | usable             → 1 | 0
 *   use\0<verb>\0<fields>\0<rid>\0<json>  (+ files)   the one use of the fields named: a verb of the CLOSED table in
 *                               secret/secuse_app.c, for this app. <fields>: "name=handle,…"; <rid>: the app's own
 *                               lord-vault request id, and "@no" for another vault's (one whose channel it has) (vault verbs: the answer comes to the app on its vault channel
 *                               under it), else 0; <json>: the plain members the verb allows. → 1 sent | mismatch (a
 *                               repeat differs) | for mail.auth and mail.reauth, the keyring's answer (as BOP_KEYRING)
 * add, focus of a field, paste and use are the person's doing: refused while an AI agent's input is the last input
 * (but mail.reauth for the same account: lord-maild given the password already kept for it). */
#include "broker_int.h"
#include "brokervaults.h"
#include "../secret/secfield.h"
#include "../secret/seccheck.h"
#include "../secret/secuse_app.h"
#include "../secret/secstrength.h"
#include "../hw/pkfield.h"
#include "../hands/hands.h"
#include "../vault/vclient.h"
#include "../wl/wl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CONNS 64
static struct { int pid, want; } own[CONNS];     /* per connection: its process, and the field its keys go to */
static int (*usable_fn)(void);

void brokersecret_set_usable(int (*fn)(void)) { usable_fn = fn; }

static void say(int fd, uint32_t reqid, int status, const char *s) { brokersrv_reply(fd, reqid, status, s, (uint32_t)strlen(s), -1); }
static void say_n(int fd, uint32_t reqid, long n) { char s[24]; snprintf(s, sizeof s, "%ld", n); say(fd, reqid, BST_OK, s); }

/* field k of "a\0b\0c" (k from 0): inside len bytes, NULL when missing */
static const char *part(const char *p, uint32_t len, int k) {
    uint32_t at = 0;
    for (int i = 0; i < k; i++) {
        const char *z = at < len ? memchr(p + at, 0, len - at) : NULL;
        if (!z) return NULL;
        at = (uint32_t)(z - p) + 1;
    }
    return at <= len ? p + at : NULL;
}
/* a handle as the app writes it: plain digits, > 0; 0 for "0"; -1 anything else */
static int handle_of(const char *s) {
    if (!s || !*s) return -1;
    long v = 0;
    for (const char *d = s; *d; d++) { if (*d < '0' || *d > '9') return -1; v = v * 10 + (*d - '0'); if (v > 0x3fffffff) return -1; }
    return (int)v;
}

/* the app's window has the keyboard, or lost it: its field has the keys only meanwhile. An agent's input never gives
 * a field the keys: the person's next press of the field does (the app asks for focus again) */
void brokersecret_wl_focus(int pid) {
    int owner = secfield_active_owner();
    if (owner > 0 && owner != pid) secfield_focus_as(owner, 0);
    if (pid <= 0 || hands_delivering() || hands_agent_owns_input()) return;
    for (int i = 0; i < CONNS; i++)
        if (own[i].pid == pid && own[i].want && secfield_is(pid, own[i].want)) secfield_focus_as(pid, own[i].want);
}

void brokersecret_conn_closed(int conn, int pid) {
    if (conn >= 0 && conn < CONNS) { own[conn].pid = 0; own[conn].want = 0; }
    secfield_owner_gone(pid);           /* every field of it wiped and closed */
}

/* secfield.c's owner_event (main.c): a field of the app in process `owner` */
void brokersecret_event(int owner, int handle, const char *what, size_t chars) {
    for (int i = 0; i < CONNS; i++) {
        if (own[i].pid != owner) continue;
        if (own[i].want == handle && (!strcmp(what, "cancel") || !strcmp(what, "closed"))) own[i].want = 0;
        char j[128];
        int n = snprintf(j, sizeof j, "{\"h\":%d,\"what\":\"%s\",\"chars\":%zu,\"caps\":%d}", handle, what, chars > 1024 ? (size_t)1024 : chars, secfield_caps());
        if (n > 0 && (size_t)n < sizeof j) brokersrv_conn_event(i, "secret", j, (size_t)n);
        return;
    }
}

/* ---- use ---- */
typedef struct {
    const SuaVerb *v;
    const SuaArgs *a;
    int conn, fd, sent, replied;
    uint32_t reqid, rid;
    unsigned tag, no;                   /* the app's channel, and the vault it is to (0: the first) */
    int idx[SUA_FIELDS], n;             /* the verb's secret each taken field is */
    int *fds, nfds;
} Use;

static void use_vault(Use *u, const char *const *text, const size_t *bytes) {
    char *req = malloc(SUA_REQ_MAX), *ctl = malloc(2 * SUA_REQ_MAX + 128);
    if (req && ctl) {
        int rn = sua_vault_request(u->v, u->a, text, bytes, req, SUA_REQ_MAX);
        int cn = rn > 0 ? sua_vault_ctl(ctl, 2 * SUA_REQ_MAX + 127, u->tag, u->rid, req, (size_t)rn) : -1;
        if (cn > 0) {
            ctl[cn] = 0;
            int give[4], ng = 0;
            for (int i = 0; i < u->nfds && ng < 4 && ng < u->v->fds; i++) if (u->fds[i] >= 0) { give[ng++] = u->fds[i]; u->fds[i] = -1; }
            u->sent = !vc_app_request_of(u->no, ctl, give, ng);            /* takes the files */
        }
    }
    if (req) { explicit_bzero(req, SUA_REQ_MAX); free(req); }
    if (ctl) { explicit_bzero(ctl, 2 * SUA_REQ_MAX + 128); free(ctl); }
}

static void use_mail(Use *u, const char *text, size_t bytes) {
    char pass[PKF_MAX + 1];
    const char *acct = sua_arg(u->a, "acct"), *user = sua_arg(u->a, "user"), *label = sua_arg(u->a, "label"), *strip = sua_arg(u->a, "strip");
    const char *also = sua_arg(u->a, "alsoAcct"), *also_user = sua_arg(u->a, "alsoUser"), *also_label = sua_arg(u->a, "alsoLabel");
    if (!acct || !user || !text || bytes > PKF_MAX || memchr(text, 0, bytes) || (strip && strcmp(strip, "spaces"))) return;
    int n = strip ? sua_strip_spaces(pass, PKF_MAX, text, bytes) : (memcpy(pass, text, bytes), (int)bytes);
    if (n > 0) {
        pass[n] = 0;
        /* the keyring item first, as before (its answer is this request's), then lord-maild's sign-in */
        u->replied = !brokerkr_put(u->conn, u->fd, u->reqid, acct, user, label ? label : "", pass, 1);
        brokermail_auth(u->conn, u->fd, acct, pass, (size_t)n);
        if (also) {                                              /* the same password for the provider's other account */
            brokerkr_put(u->conn, u->fd, 0, also, also_user ? also_user : user, also_label ? also_label : (label ? label : ""), pass, 0);
            brokermail_auth(u->conn, u->fd, also, pass, (size_t)n);
        }
        u->sent = 1;
    }
    explicit_bzero(pass, sizeof pass);
}

static void use_taken(const char *const *text, const size_t *bytes, void *ctx) {
    Use *u = ctx;
    const char *t[SUA_FIELDS] = { 0 };
    size_t b[SUA_FIELDS] = { 0 };
    for (int i = 0; i < u->n; i++) { t[u->idx[i]] = text[i]; b[u->idx[i]] = bytes[i]; }
    if (u->v->dest == SUA_VAULT) use_vault(u, t, b);
    else if (u->v->dest == SUA_MAIL_AUTH) use_mail(u, t[0], b[0]);
}

static void use(int conn, int fd, uint32_t reqid, const char *app, int pid, unsigned tag, const char *p, uint32_t len, int *fds, int nfds) {
    const char *verb = part(p, len, 1), *spec = part(p, len, 2), *rid_s = part(p, len, 3), *json = part(p, len, 4);
    const SuaVerb *v = verb ? sua_find(verb, app) : NULL;
    int h[SUA_FIELDS] = { 0 }, mine = 1;
    SuaArgs args;
    int ok = v && spec && rid_s && json && !sua_handles(v, spec, h);
    /* whatever happens next, the fields named (its own) are spent */
    int take[SUA_FIELDS], n = 0, idx[SUA_FIELDS];
    for (int i = 0; ok && i < SUA_FIELDS; i++) {
        if (!h[i]) continue;
        if (!secfield_is(pid, h[i])) mine = 0;                   /* another owner's handle, or none */
        else { take[n] = h[i]; idx[n++] = i; }
    }
    #define SPEND() do { for (int k = 0; k < n; k++) secfield_close_as(pid, take[k]); } while (0)
    if (!v) { say(fd, reqid, BST_DENIED, ""); return; }          /* not in the table, or not this app's */
    size_t jl = json ? (size_t)(p + len - json) : 0;
    int parsed = ok && !sua_args(v, json, jl, &args);
    /* The person's doing only: an AI agent's input uses no field and keeps no password for another account. (Giving
     * lord-maild the password already kept for the same account decides nothing and shows nothing: it is what the
     * session itself does when lord-maild asks, so it is not refused.) */
    int plain_reauth = parsed && v->dest == SUA_MAIL_REAUTH && !n && !sua_arg(&args, "toAcct");
    if ((hands_delivering() || hands_agent_owns_input()) && !plain_reauth) { SPEND(); say(fd, reqid, BST_ERROR, "hands.refused"); return; }
    if (!parsed || !mine) { SPEND(); say(fd, reqid, BST_ERROR, "sys.badArgument"); return; }
    char rid_b[12] = "";
    const char *at = strchr(rid_s, '@');
    int other = at ? handle_of(at + 1) : 0;
    if (at && at - rid_s < (long)sizeof rid_b) { memcpy(rid_b, rid_s, (size_t)(at - rid_s)); rid_s = rid_b; }
    int rid = handle_of(rid_s);
    if (v->dest == SUA_MAIL_REAUTH) {
        const char *acct = sua_arg(&args, "acct"), *user = sua_arg(&args, "user"), *to = sua_arg(&args, "toAcct");
        const char *to_user = sua_arg(&args, "toUser"), *to_label = sua_arg(&args, "toLabel");
        SPEND();
        if (!acct || !user || n || brokerkr_reauth(conn, fd, reqid, acct, user, to, to ? (to_user ? to_user : user) : NULL, to_label ? to_label : ""))
            say(fd, reqid, BST_ERROR, "sys.badArgument");
        return;
    }
    if (at && (v->dest != SUA_VAULT || other <= 0 || !brokervaults_has(conn, (unsigned)other, &tag))) tag = 0;
    if (v->dest == SUA_VAULT && (!tag || rid <= 0)) { SPEND(); say(fd, reqid, BST_DENIED, ""); return; }
    /* a password typed twice: the repeat must be given with it and hold the same text (compared here, where it is) */
    for (int i = 0; i < SUA_FIELDS && v->secret[i].name; i++) {
        if (!v->secret[i].repeat_of) continue;
        int of = -1;
        for (int k = 0; k < SUA_FIELDS && v->secret[k].name; k++) if (!strcmp(v->secret[k].name, v->secret[i].repeat_of)) of = k;
        if (of < 0 || (!h[of] && !h[i])) continue;
        if (!h[of] || !h[i] || secfield_same_as(pid, h[of], h[i]) != 1) { SPEND(); say(fd, reqid, BST_OK, "mismatch"); return; }
    }
    Use u = { .v = v, .a = &args, .conn = conn, .fd = fd, .reqid = reqid, .rid = (uint32_t)rid, .tag = tag, .no = (unsigned)other, .n = n, .fds = fds, .nfds = nfds };
    memcpy(u.idx, idx, sizeof idx);
    if (n) secfield_take_all_as(pid, take, n, use_taken, &u);
    SPEND();
    explicit_bzero(&args, sizeof args);
    if (!u.sent) say(fd, reqid, BST_ERROR, "sys.badArgument");   /* nothing typed, or it did not fit the request */
    /* mail.auth: the keyring's answer is the reply, when it comes; a keyring that could not even be asked is said now
     * (lord-maild was given the password all the same, as before: the account works for this session) */
    else if (v->dest == SUA_MAIL_AUTH) { if (!u.replied) say(fd, reqid, BST_ERROR, "keyring.failed"); }
    else say(fd, reqid, BST_OK, "1");
    #undef SPEND
}

void brokersecret_handle(int conn, int fd, uint32_t reqid, const char *app, int pid, unsigned vault_tag, char *payload, uint32_t len, int *fds, int nfds) {
    const char *verb = payload;
    int agent = hands_delivering() || hands_agent_owns_input();
    if (conn < 0 || conn >= CONNS || pid <= 0 || !brokersrv_conn_system(conn) || !app) { say(fd, reqid, BST_DENIED, ""); goto out; }
    own[conn].pid = pid;
    if (!strcmp(verb, "use")) { use(conn, fd, reqid, app, pid, vault_tag, payload, len, fds, nfds); goto out; }
    int h = handle_of(part(payload, len, 1));
    if (!strcmp(verb, "add")) {
        if (agent) { say(fd, reqid, BST_ERROR, "hands.refused"); goto out; }
        int nh = secfield_add_for(pid);
        say_n(fd, reqid, nh > 0 ? nh : 0);
    } else if (!strcmp(verb, "focus")) {
        if (h < 0) { say(fd, reqid, BST_ERROR, "sys.badArgument"); goto out; }
        if (h == 0) { own[conn].want = 0; secfield_focus_as(pid, 0); say_n(fd, reqid, 1); goto out; }       /* never refused */
        if (agent) { say(fd, reqid, BST_ERROR, "hands.refused"); goto out; }
        if (!secfield_is(pid, h)) { say_n(fd, reqid, 0); goto out; }
        own[conn].want = h;
        if (wl_focus_pid() == pid) secfield_focus_as(pid, h);    /* else when its window gets the keyboard */
        say_n(fd, reqid, 1);
    } else if (!strcmp(verb, "close")) {
        if (h > 0 && own[conn].want == h) own[conn].want = 0;
        say_n(fd, reqid, h > 0 && !secfield_close_as(pid, h));
    } else if (!strcmp(verb, "chars")) {
        int c = h > 0 ? secfield_chars_as(pid, h) : 0;
        say_n(fd, reqid, c > 0 ? c : 0);
    } else if (!strcmp(verb, "same")) {
        int b = handle_of(part(payload, len, 2));
        say_n(fd, reqid, h > 0 && b > 0 && secfield_same_as(pid, h, b) == 1);
    } else if (!strcmp(verb, "paste")) {
        if (agent) { say(fd, reqid, BST_ERROR, "hands.refused"); goto out; }
        /* the grant is used up whatever the field is: one paste of the person's, one try */
        if (!brokersrv_paste_take(app)) { say_n(fd, reqid, 0); goto out; }
        say_n(fd, reqid, h > 0 && !secfield_paste_as(pid, h));
    } else if (!strcmp(verb, "check")) {
        const char *rule = part(payload, len, 2);
        if (h > 0 && rule && !strcmp(rule, "strength")) {
            int score = 0, bits = 0, common = 0;
            char s[48];
            if (secfield_is(pid, h) && !secstrength_as(pid, h, &score, &bits, &common)) snprintf(s, sizeof s, "%d %d %d", score, bits, common);
            else snprintf(s, sizeof s, "-1 0 0");
            say(fd, reqid, BST_OK, s);
        } else {
            SecCheck fn = seccheck_rule(rule);
            say_n(fd, reqid, h > 0 && fn && secfield_check_as(pid, h, fn) == 1);
        }
    } else if (!strcmp(verb, "caps")) say_n(fd, reqid, secfield_caps());
    else if (!strcmp(verb, "usable")) say_n(fd, reqid, usable_fn && usable_fn());
    else say(fd, reqid, BST_ERROR, "sys.badArgument");
out:
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) { close(fds[i]); fds[i] = -1; }
    explicit_bzero(payload, len);       /* (it holds no secret: a habit of this broker's secret-bearing requests) */
}
