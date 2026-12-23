/* brokermail.c — lord-maild for the isolated system apps (BOP_MAIL, BOP_SYS_OPEN).
 *
 * Mail, Calendar, Contacts and Reminders run as their own sandboxed process
 * (`lord-server --app <id>`, the system package in assets/sysapps). Their process has no network
 * and cannot read the mail cache or the accounts file; it reaches lord-maild only through here, and
 * lord-server keeps every rule it applied when these apps ran in-process (js_mail.c):
 *
 *   - only a system package (brokersrv_conn_system) named mail, calendar, contacts or reminders;
 *   - each app may send only its own requests: Mail all of them, Calendar `cal-*`/`ev-*`,
 *     Reminders `cal-*`/`todo-*` (both also `alarms`), Contacts `book-*`/`contact-*`/`autocomplete` (so a
 *     compromised Calendar cannot read mail, and neither it nor Reminders reaches the other's items: lord-maild
 *     keeps an event request off a stored reminder and the reverse, mail/pim.c item_other_kind);
 *   - files reach lord-maild only as fds the app already holds (from the system file dialog), and
 *     only regular files of at most 64 MB, only for the requests that take files;
 *   - replies, decoded images and events belong to that app's owner queue in mailc.c; Calendar,
 *     Contacts and Reminders get only the PIM events (no senders or subjects);
 *   - the accounts file (which servers lord-maild may reach) and remote-image grants: Mail only,
 *     with the same validation as lord.mail.saveConfig / allowImages;
 *   - attachments: Mail gets a read-only fd of one cached attachment (to save it through the
 *     system dialog) or asks the session to open it (the session opens it with the user's apps);
 *   - Microsoft sign-in ("oauth": start / cancel for one account id, mail/mailoauth.h): Mail only, never while an AI
 *     agent owns the input; the app names the account and nothing else (no URL, host, port or path).
 *
 * Replies and events go back as "mail" events in chunks of at most CHUNK bytes ('C' = more follow,
 * 'F' = last), queued per app and sent without ever blocking the compositor. */
#include "broker_int.h"
#include "../secret/secuse.h"
#include "../secret/secuse_app.h"
#include "json.h"
#include "../mail/graphgate.h"
#include "../mail/mailc.h"
#include "../mail/proto.h"
#include "../mail/mailoauth.h"
#include "../mail/mailkeys.h"
#include "../mail/unsubgate.h"
#include "../mail/mailx.h"
#include "../mail/mailxjobs.h"
#include "../errcode.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_CONN 32                 /* brokersrv.c MAX_APPS */
#define CHUNK    (60 * 1024)        /* below the default SEQPACKET send buffer */
#define REQ_MAX  (24u << 20)        /* js_mail.c MAIL_REQ_MAX */
#define FILE_MAX ((off_t)64 << 20)

enum { ROLE_NONE = 0, ROLE_MAIL, ROLE_CALENDAR, ROLE_REMINDERS, ROLE_CONTACTS };

typedef struct {
    int owner;                      /* mailc owner, 0 = not opened yet */
    int fd;                         /* broker socket (to send events) */
    char *out;                      /* the batch being sent */
    size_t len, off;
} MailConn;
static MailConn mc[MAX_CONN];

static int role_of(int conn, const char *app) {
    if (!brokersrv_conn_system(conn) || !app) return ROLE_NONE;
    if (!strcmp(app, "mail")) return ROLE_MAIL;
    if (!strcmp(app, "calendar")) return ROLE_CALENDAR;
    if (!strcmp(app, "reminders")) return ROLE_REMINDERS;
    if (!strcmp(app, "contacts")) return ROLE_CONTACTS;
    return ROLE_NONE;
}

static int prefix(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

/* May `role` send request `op`? */
static int op_allowed(int role, const char *op) {
    if (!strcmp(op, "ping") || !strcmp(op, "status")) return 1;
    switch (role) {
    case ROLE_MAIL: return 1;
    case ROLE_CALENDAR: return prefix(op, "cal-") || prefix(op, "ev-") || !strcmp(op, "alarms");    /* no "todo-": its window shows no reminders */
    case ROLE_REMINDERS: return prefix(op, "cal-") || prefix(op, "todo-") || !strcmp(op, "alarms");
    case ROLE_CONTACTS: return prefix(op, "book-") || prefix(op, "contact-") || !strcmp(op, "autocomplete");
    default: return 0;
    }
}

/* Requests that take files (attachments, a contact photo, an .ics/.vcf to import, a picture for the compose window or a
 * signature, a contact's public key for Settings → Security: read-only fds of files the person picked, decoded inside
 * lord-maild or its helpers). */
static int op_takes_files(const char *op) {
    return !strcmp(op, "send") || !strcmp(op, "draft") || !strcmp(op, "contact-save") || !strcmp(op, "contact-import") || !strcmp(op, "ev-import") ||
           !strcmp(op, "image-file") || !strcmp(op, "sig-image-put") ||
           !strcmp(op, "key-import");      /* a contact's public key or certificate the person picked (Settings → Security) */
}

/* ---- Hands: what of the accounts file an AI agent's input may change (security scan 0.8.9.6.2, F3) ----
 * A click on Mail's certificate Trust (or Add Account, Edit Details, Remove) is the person's decision: an agent's input
 * that trusts an attacker's certificate hands the mail password to whoever sits in the middle. While the agent owns the
 * input, "save" goes only when it changes the display fields below (fail closed: any other change is refused). */
static const char *const CFG_TOP_OK[] = { "notify", "mailPaused", "davPaused" };
static const char *const CFG_ACCT_OK[] = { "name", "fullName", "signature", "color", "collapsed", "folded", "sentSaved" };
static int in_list(const char *k, const char *const *l, size_t n) {
    for (size_t i = 0; i < n; i++) if (!strcmp(k, l[i])) return 1;
    return 0;
}
static int jv_equal(const JVal *a, const JVal *b, int depth) {
    if (!a || !b) return a == b;
    if (a->type != b->type || depth > 40) return 0;
    switch (a->type) {
    case J_NULL: return 1;
    case J_BOOL: case J_NUM: return a->num == b->num;
    case J_STR: return a->len == b->len && !memcmp(a->str, b->str, a->len);
    case J_ARR: {
        if (a->len != b->len) return 0;
        for (const JVal *x = a->kid, *y = b->kid; x || y; x = x->next, y = y->next) if (!x || !y || !jv_equal(x, y, depth + 1)) return 0;
        return 1;
    }
    case J_OBJ:
        if (a->len != b->len) return 0;
        for (const JVal *x = a->kid; x; x = x->next) if (!jv_equal(x, json_get(b, x->key), depth + 1)) return 0;
        return 1;
    }
    return 0;
}
/* every key of a or b not in ok[] has the same value in both */
static int same_but(const JVal *a, const JVal *b, const char *const *ok, size_t n, const char *skip) {
    for (int pass = 0; pass < 2; pass++)
        for (const JVal *x = (pass ? b : a)->kid; x; x = x->next) {
            if ((skip && !strcmp(x->key, skip)) || in_list(x->key, ok, n)) continue;
            if (!jv_equal(json_get(a, x->key), json_get(b, x->key), 0)) return 0;
        }
    return 1;
}
static const JVal *acct_by_id(const JVal *arr, const char *id) {
    for (const JVal *a = arr ? arr->kid : NULL; a; a = a->next) { const char *s = json_str(a, "id"); if (s && !strcmp(s, id)) return a; }
    return NULL;
}
int brokermail_cfg_guarded(const char *old, size_t ol, const char *nw, size_t nl) {
    static const char empty[] = "{\"accounts\":[]}";
    if (!old || !ol) { old = empty; ol = sizeof empty - 1; }
    JDoc o, n;
    if (!nw || json_parse(nw, nl, &n, NULL, 0)) return 1;
    if (json_parse(old, ol, &o, NULL, 0)) { json_free(&n); return 1; }
    int guarded = 1;
    const JVal *oa = json_get(o.root, "accounts"), *na = json_get(n.root, "accounts");
    if (o.root->type != J_OBJ || n.root->type != J_OBJ || (oa && oa->type != J_ARR) || (na && na->type != J_ARR)) goto out;
    if (!same_but(o.root, n.root, CFG_TOP_OK, sizeof CFG_TOP_OK / sizeof CFG_TOP_OK[0], "accounts")) goto out;
    if ((oa ? oa->len : 0) != (na ? na->len : 0)) goto out;              /* an account added or removed */
    for (const JVal *a = na ? na->kid : NULL; a; a = a->next) {
        const char *id = a->type == J_OBJ ? json_str(a, "id") : NULL;
        const JVal *was = id ? acct_by_id(oa, id) : NULL;
        if (!was || was->type != J_OBJ || acct_by_id(na, id) != a) goto out;   /* new, or an id twice */
        if (!same_but(was, a, CFG_ACCT_OK, sizeof CFG_ACCT_OK / sizeof CFG_ACCT_OK[0], NULL)) goto out;
    }
    guarded = 0;
out:
    json_free(&o);
    json_free(&n);
    return guarded;
}

static void reply(int fd, uint32_t reqid, int st, const char *s) { brokersrv_reply(fd, reqid, st, s, s ? (uint32_t)strlen(s) : 0, -1); }
static void reply_code(int fd, uint32_t reqid, const char *code) { reply(fd, reqid, BST_ERROR, code); }

static void close_fds(int *fds, int n) { for (int i = 0; i < n; i++) if (fds[i] >= 0) { close(fds[i]); fds[i] = -1; } }

/* A file the app passes on: a readable regular file of at most 64 MB, read from the start. */
static int file_ok(int fd) {
    struct stat st;
    int fl = fcntl(fd, F_GETFL);
    if (fl < 0 || (fl & O_ACCMODE) == O_WRONLY || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > FILE_MAX) return 0;
    lseek(fd, 0, SEEK_SET);
    return 1;
}

static int import_ok(int fd) {
    struct stat st;
    int fl = fcntl(fd, F_GETFL);
    if (fl < 0 || (fl & O_PATH) || (fl & O_ACCMODE) != O_RDONLY || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > ((off_t)64 << 30)) return 0;
    return 1;
}

static int export_ok(int fd) {
    struct stat st;
    int fl = fcntl(fd, F_GETFL);
    return fl >= 0 && !(fl & O_PATH) && (fl & O_ACCMODE) != O_RDONLY && !fstat(fd, &st) && S_ISREG(st.st_mode);
}

static int ensure_owner(int conn, int fd, int role) {
    if (conn < 0 || conn >= MAX_CONN) return -1;
    if (mc[conn].owner > 0) return mc[conn].owner;
    int o = mail_owner_open(role == ROLE_MAIL ? MAIL_EV_ALL : MAIL_EV_PIM);
    if (o > 0) { mc[conn].owner = o; mc[conn].fd = fd; }
    return o;
}

/* "verb\0rest": rest (may hold NULs) and its length */
static const char *rest_of(const char *payload, uint32_t len, uint32_t *rl) {
    const char *nul = memchr(payload, 0, len);
    if (!nul) { *rl = 0; return payload + len; }
    *rl = len - (uint32_t)(nul + 1 - payload);
    return nul + 1;
}

/* JSON with a short "op" (as js_mail.c f_request); op copied out. 0 if valid. */
static int check_request(const char *j, size_t len, char *op, size_t on) {
    JDoc d;
    if (!len || len > REQ_MAX || json_parse(j, len, &d, NULL, 0)) return -1;
    const char *o = d.root && d.root->type == J_OBJ ? json_str(d.root, "op") : NULL;
    int ok = o && o[0] && strlen(o) <= 32;
    if (ok) snprintf(op, on, "%s", o);
    json_free(&d);
    return ok ? 0 : -1;
}

static char *read_all(int fd, size_t max, size_t *out) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (size_t)st.st_size > max) return NULL;
    char *b = malloc((size_t)st.st_size + 1);
    if (!b) return NULL;
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = pread(fd, b + got, (size_t)st.st_size - got, (off_t)got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    if (got != (size_t)st.st_size) { free(b); return NULL; }
    b[got] = 0;
    *out = got;
    return b;
}

/* A cached attachment: "att/<acct>/<uid>-<idx>/<name>" inside the mail cache, no "..", no links
 * out of it. Writes the real path. 0 if valid. */
static int attachment_path(const char *rel, size_t rl, char *real, size_t n) {
    if (rl < 5 || rl > 1024 || memchr(rel, 0, rl) || strncmp(rel, "att/", 4) || strstr(rel, "..") || strstr(rel, "//")) return -1;
    char full[PATH_MAX * 2], base[PATH_MAX], cache[PATH_MAX];
    if (!realpath(mail_cache_path(), cache)) return -1;
    if ((size_t)snprintf(base, sizeof base, "%s/att/", cache) >= sizeof base) return -1;
    if ((size_t)snprintf(full, sizeof full, "%s/%.*s", cache, (int)rl, rel) >= sizeof full) return -1;
    char tmp[PATH_MAX];
    if (!realpath(full, tmp) || strncmp(tmp, base, strlen(base))) return -1;
    if ((size_t)snprintf(real, n, "%s", tmp) >= n) return -1;
    return 0;
}

int brokermail_auth(int conn, int fd, const char *acct, const char *pass, size_t pass_n) {
    if (role_of(conn, brokersrv_conn_app(conn)) != ROLE_MAIL) return -1;
    char j[SECUSE_MAX];
    int n = sua_mail_auth(j, sizeof j, acct, pass, pass_n);
    int owner = n > 0 ? ensure_owner(conn, fd, ROLE_MAIL) : -1;
    int id = owner > 0 ? mail_request_as(owner, j, (size_t)n, NULL, 0) : -1;
    explicit_bzero(j, sizeof j);
    return id > 0 ? 0 : -1;
}

void brokermail_handle(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len, int *fds, int nfds) {
    int role = role_of(conn, app);
    if (role == ROLE_NONE) { close_fds(fds, nfds); reply(fd, reqid, BST_DENIED, NULL); return; }
    uint32_t rl = 0;
    const char *verb = payload, *rest = rest_of(payload, len, &rl);

    if (!strcmp(verb, "req") || !strcmp(verb, "reqm")) {
        int first = 0;
        char *mem = NULL;
        const char *j = rest;
        size_t jl = rl;
        if (!strcmp(verb, "reqm")) {             /* a large request: its JSON in a memfd (the first fd) */
            if (nfds < 1 || !(mem = read_all(fds[0], REQ_MAX, &jl))) { close_fds(fds, nfds); reply_code(fd, reqid, "mail.requestTooLarge"); return; }
            close(fds[0]);
            fds[0] = -1;
            j = mem;
            first = 1;
        }
        char op[40];
        if (check_request(j, jl, op, sizeof op)) { free(mem); close_fds(fds, nfds); reply_code(fd, reqid, "sys.badArgument"); return; }
        if (!op_allowed(role, op)) {
            fprintf(stderr, "broker[%s]: mail request '%s' refused (not this app's)\n", app, op);
            free(mem); close_fds(fds, nfds); reply(fd, reqid, BST_DENIED, NULL); return;
        }
        /* Microsoft Graph (mail/graphgate.h): an agent's input never changes the mailbox's automatic replies or server rules */
        if (role == ROLE_MAIL && graph_op_person_only(op) && brokersrv_hands_owns()) {
            fprintf(stderr, "broker[%s]: mail request '%s' refused (an AI agent's input, Hands)\n", app, op);
            free(mem); close_fds(fds, nfds); reply_code(fd, reqid, "hands.refused"); return;
        }
        /* a message leaving (mail/mailkeys.h mail_send_gate): Send, Send now, a reschedule, the answer to an invitation are
         * the person's own. Asked here, at the request, so it holds for the button, Ctrl+Enter and any other way the
         * app's own code reaches it; the agent's input stays the agent's until the person's next click or key, so an
         * await or a timer in the app changes nothing */
        if (role == ROLE_MAIL && mail_send_gate(j, jl, brokersrv_hands_owns())) {
            fprintf(stderr, "broker[%s]: mail request '%s' refused (an AI agent's input, Hands: sending is the person's)\n", app, op);
            free(mem); close_fds(fds, nfds); reply_code(fd, reqid, "hands.refused"); return;
        }
        /* Calendar's way of making mail leave (mailkeys.h mail_notify_gate): an event with guests on a server that
         * writes to them. A request that names guests is refused here; one whose stored event may have them goes on
         * marked, and lord-maild refuses it if it does */
        if (mail_notify_gate(j, jl, brokersrv_hands_owns())) {
            fprintf(stderr, "broker[%s]: mail request '%s' refused (an AI agent's input, Hands: it would write to the event's guests)\n", app, op);
            free(mem); close_fds(fds, nfds); reply_code(fd, reqid, "hands.refused"); return;
        }
        if (brokersrv_hands_owns()) {
            size_t ml = 0;
            char *marked = mail_agent_mark(j, jl, &ml);
            if (marked) { free(mem); mem = marked; j = marked; jl = ml; }
        }
        /* Mail's keys (mail/mailkeys.c): Send signed or encrypted, Decrypt and Create Key are the person's own actions; they
         * give the one-job grants lord-mailpriv's jobs need, and an AI agent's input gives none */
        const char *kcode = NULL;
        if (role == ROLE_MAIL && mailkeys_gate(j, jl, brokersrv_hands_owns(), &kcode)) {
            fprintf(stderr, "broker[%s]: mail request '%s' refused (%s)\n", app, op, kcode ? kcode : "?");
            free(mem); close_fds(fds, nfds); reply_code(fd, reqid, kcode && !strcmp(kcode, "hands") ? "hands.refused" : "sys.badArgument"); return;
        }
        /* (stage 6) a one-click unsubscribe is the person's own press: it lets lord-maild reach that one host once
         * (mail/unsubgate.c); an AI agent's input gives no grant and is refused */
        if (role == ROLE_MAIL && unsub_gate(j, jl, brokersrv_hands_owns(), &kcode)) {
            fprintf(stderr, "broker[%s]: mail request '%s' refused (%s)\n", app, op, kcode ? kcode : "?");
            free(mem); close_fds(fds, nfds); reply_code(fd, reqid, kcode && !strcmp(kcode, "hands") ? "hands.refused" : "sys.badArgument"); return;
        }
        int files[15], nf = 0;
        /* Mail stage 7: import takes one readable file of any mailbox size, export one writable file (both picked in the
         * system file dialog; lord-maild reads the import only through lord-mailimport's frames) */
        int imp = role == ROLE_MAIL && !strcmp(op, "import"), exp = role == ROLE_MAIL && !strcmp(op, "export");
        for (int i = first; i < nfds; i++) {
            if (fds[i] < 0) continue;
            if (nf >= 15 || (!imp && !exp && !op_takes_files(op)) || ((imp || exp) && nf >= 1) ||
                !(imp ? import_ok(fds[i]) : exp ? export_ok(fds[i]) : file_ok(fds[i]))) {
                free(mem); close_fds(fds, nfds);
                for (int k = 0; k < nf; k++) close(files[k]);
                reply_code(fd, reqid, "fs.outsideHome");
                return;
            }
            files[nf++] = fds[i];
            fds[i] = -1;
        }
        int owner = ensure_owner(conn, fd, role);
        int id = owner > 0 ? mail_request_as(owner, j, jl, files, nf) : -1;   /* takes the files */
        if (owner <= 0) for (int k = 0; k < nf; k++) close(files[k]);
        free(mem);
        char s[16];
        snprintf(s, sizeof s, "%d", id);
        reply(fd, reqid, id > 0 ? BST_OK : BST_ERROR, s);
        return;
    }
    /* Mail stage 7 (approved by the maintainer on 2026-11-30; mail/mailxjobs.h): a large attachment through LordOS Cloud.
     * rest = {"account","folder","name","expire"[,"att"]}: one read-only regular file Mail holds (the fd from the system
     * file dialog, or "att": its own cached attachment), copied into that folder of that cloud account, then its public
     * link. The person's own action: never on an AI agent's input */
    if (!strcmp(verb, "cloudlink")) {
        if (role != ROLE_MAIL) { close_fds(fds, nfds); reply(fd, reqid, BST_DENIED, NULL); return; }
        if (brokersrv_hands_owns()) {
            close_fds(fds, nfds);
            fprintf(stderr, "broker: %s: cloud link refused (an AI agent's input, Hands)\n", app);
            reply_code(fd, reqid, "hands.refused");
            return;
        }
        JDoc d;
        int src = -1;
        char code[40] = "sys.badArgument";
        if (rl && rl <= 4096 && !json_parse(rest, rl, &d, NULL, 0)) {
            const JVal *o = d.root && d.root->type == J_OBJ ? d.root : NULL;
            const char *acct = o ? json_str(o, "account") : NULL, *folder = o ? json_str(o, "folder") : NULL;
            const char *name = o ? json_str(o, "name") : NULL, *expire = o ? json_str(o, "expire") : NULL, *att = o ? json_str(o, "att") : NULL;
            int have = 0;
            for (int i = 0; i < nfds; i++) if (fds[i] >= 0) have++;
            if (att && !have) {                    /* Mail's own cached attachment */
                /* opened with no link followed on any part of the way, not checked and then opened by path */
                char real[PATH_MAX], dirp[PATH_MAX];
                if (!attachment_path(att, strlen(att), real, sizeof real) && snprintf(dirp, sizeof dirp, "%s/att", mail_cache_path()) < (int)sizeof dirp) {
                    int dir = open(dirp, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                    if (dir >= 0) { src = mx_open_beneath(dir, att + 4); close(dir); }
                }
            } else if (!att && have == 1) {        /* a file the person picked */
                for (int i = 0; i < nfds; i++) if (fds[i] >= 0) { src = fds[i]; fds[i] = -1; }
            }
            struct stat st;
            int fl = src >= 0 ? fcntl(src, F_GETFL) : -1;
            if (src >= 0 && (fl < 0 || (fl & O_PATH) || (fl & O_ACCMODE) != O_RDONLY || fstat(src, &st) || !S_ISREG(st.st_mode))) { close(src); src = -1; code[0] = 0; }
            if (src < 0) snprintf(code, sizeof code, "badFile");
            int id = src >= 0 && acct && folder && name && expire ? mailx_cloud_start(conn + 1, src, acct, folder, name, expire, code, sizeof code) : -1;
            if (src >= 0 && !(acct && folder && name && expire)) close(src);
            json_free(&d);
            close_fds(fds, nfds);
            if (id > 0) { char s[16]; snprintf(s, sizeof s, "%d", id); reply(fd, reqid, BST_OK, s); return; }
            reply_code(fd, reqid, code);
            return;
        }
        close_fds(fds, nfds);
        reply_code(fd, reqid, code);
        return;
    }
    /* the other verbs take no files */
    close_fds(fds, nfds);
    if (!strcmp(verb, "available")) { reply(fd, reqid, BST_OK, mail_available() == 0 ? "1" : "0"); return; }
    if (!strcmp(verb, "start")) { ensure_owner(conn, fd, role); reply(fd, reqid, BST_OK, mail_start() == 0 ? "1" : "0"); return; }
    if (!strcmp(verb, "img")) {
        int w = 0, h = 0, f = mc[conn].owner > 0 ? mail_image_fd(mc[conn].owner, atoi(rest), &w, &h) : -1;
        if (f < 0) { reply(fd, reqid, BST_ERROR, NULL); return; }
        char s[32];
        snprintf(s, sizeof s, "%d %d", w, h);
        brokersrv_reply(fd, reqid, BST_OK, s, (uint32_t)strlen(s), f);
        close(f);
        return;
    }
    if (!strcmp(verb, "release")) { if (mc[conn].owner > 0) mail_image_release_as(mc[conn].owner, atoi(rest)); reply(fd, reqid, BST_OK, NULL); return; }
    /* ---- Mail only from here ---- */
    if (role != ROLE_MAIL) { reply(fd, reqid, BST_DENIED, NULL); return; }
    if (!strcmp(verb, "config")) {
        size_t n = 0;
        int f = open(mail_config_path(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        char *b = f >= 0 ? read_all(f, MAIL_CONFIG_MAX, &n) : NULL;
        if (f >= 0) close(f);
        brokersrv_reply(fd, reqid, BST_OK, b ? b : "", b ? (uint32_t)n : 0, -1);
        free(b);
        return;
    }
    if (!strcmp(verb, "save")) {
        /* Hands: an agent's input never trusts a certificate, adds, removes or re-points an account (F3) */
        if (brokersrv_hands_owns()) {
            size_t n = 0;
            int f = open(mail_config_path(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            char *b = f >= 0 ? read_all(f, MAIL_CONFIG_MAX, &n) : NULL;
            if (f >= 0) close(f);
            int g = (f >= 0 && !b) || brokermail_cfg_guarded(b, n, rest, rl);
            free(b);
            if (g) {
                fprintf(stderr, "broker: %s: an accounts change refused (an AI agent's input, Hands)\n", app);
                char line[96];
                lerr_set(line, sizeof line, "hands.refused", NULL);
                reply_code(fd, reqid, line);
                return;
            }
        }
        int r = rl ? mail_save_config(rest, rl) : 1;
        if (!r) { reply(fd, reqid, BST_OK, NULL); return; }
        char line[PATH_MAX + 64];
        if (r == 1) lerr_set(line, sizeof line, "mail.badAccounts", NULL);
        else lerr_set(line, sizeof line, "sys.writeFailed", "path", mail_config_path(), NULL);
        reply_code(fd, reqid, line);
        return;
    }
    if (!strcmp(verb, "oauth")) {                /* "start\0acct\0page text" | "cancel\0acct" */
        uint32_t al = 0;
        const char *acct = rest_of(rest, rl, &al);
        uint32_t tl = 0;
        const char *text = al ? rest_of(acct, al, &tl) : "";
        size_t an = al ? strnlen(acct, al) : 0;
        if (!rl || !an || an > 32) { reply_code(fd, reqid, "account"); return; }
        char a[40], tx[513];
        snprintf(a, sizeof a, "%.*s", (int)an, acct);
        snprintf(tx, sizeof tx, "%.*s", (int)strnlen(text, tl < 512 ? tl : 512), text);
        if (!strcmp(rest, "cancel")) { mail_oauth_cancel(a); reply(fd, reqid, BST_OK, NULL); return; }
        if (strcmp(rest, "start")) { reply(fd, reqid, BST_ERROR, NULL); return; }
        /* Hands: the sign-in is the person's own (their browser, their account); an agent's input never starts it */
        if (brokersrv_hands_owns()) { fprintf(stderr, "broker: %s: Microsoft sign-in refused (an AI agent's input, Hands)\n", app); reply_code(fd, reqid, "hands"); return; }
        char err[32] = "";
        if (mail_oauth_start(a, tx, err, sizeof err)) { reply_code(fd, reqid, err[0] ? err : "helper"); return; }
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    if (!strcmp(verb, "images")) {               /* "url\0url\0…": the remote images of one message */
        const char *urls[200];
        int n = 0;
        const char *end = rest + rl;
        for (const char *p = rest; p < end && n < 200;) {
            size_t l = strnlen(p, (size_t)(end - p));
            if (p + l == end) break;             /* each one NUL-terminated */
            if (l && l < 2048) urls[n++] = p;
            p += l + 1;
        }
        mail_allow_hosts(urls, n, 600);
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    if (!strcmp(verb, "cloudaccounts")) {           /* Mail stage 7: the cloud accounts' names only */
        char *a = mailx_cloud_accounts();
        reply(fd, reqid, a ? BST_OK : BST_ERROR, a);
        free(a);
        return;
    }
    /* Mail stage 7, meeting prep: rest = the query (≤ 200 bytes). The hits never come back here: lord-server shows them
     * to the person in the session's own sheet (mail/mailxjobs.c, sdk/mailpick.jsx), and "xtake" answers only the name and
     * excerpt of the ones ticked there. One search and sheet at a time per connection, one every few seconds */
    if (!strcmp(verb, "localsearch")) {
        if (brokersrv_hands_owns()) {
            fprintf(stderr, "broker: %s: local search refused (an AI agent's input, Hands)\n", app);
            reply_code(fd, reqid, "hands.refused");
            return;
        }
        char q[LF_QUERY_MAX + 1], code[40] = "";
        size_t ql = strnlen(rest, rl);
        if (ql != rl || ql > LF_QUERY_MAX) { reply_code(fd, reqid, "badQuery"); return; }
        memcpy(q, rest, ql);
        q[ql] = 0;
        int id = mailx_search_start(conn + 1, q, code, sizeof code);
        if (id <= 0) { reply_code(fd, reqid, code[0] ? code : "failed"); return; }
        char s[16];
        snprintf(s, sizeof s, "%d", id);
        reply(fd, reqid, BST_OK, s);
        return;
    }
    if (!strcmp(verb, "xtake")) {                   /* a cloud link's or a search's answer: "" while it runs */
        char *r = mailx_take(conn + 1, atoi(rest));
        reply(fd, reqid, BST_OK, r ? r : "");
        free(r);
        return;
    }
    if (!strcmp(verb, "att") || !strcmp(verb, "open")) {
        /* "att": rest = relative path → read-only fd. "open": rest = "path\0name" → the session opens it */
        size_t pl = strnlen(rest, rl);
        char real[PATH_MAX];
        if (attachment_path(rest, pl, real, sizeof real)) { reply(fd, reqid, BST_DENIED, NULL); return; }
        if (!strcmp(verb, "att")) {
            int f = open(real, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            struct stat st;
            if (f < 0 || fstat(f, &st) || !S_ISREG(st.st_mode)) { if (f >= 0) close(f); reply(fd, reqid, BST_ERROR, NULL); return; }
            brokersrv_reply(fd, reqid, BST_OK, NULL, 0, f);
            close(f);
            return;
        }
        const char *name = pl < rl ? rest + pl + 1 : "";
        char qp[PATH_MAX * 2 + 2], qn[600], ev[PATH_MAX * 2 + 700];
        char nm[256];
        snprintf(nm, sizeof nm, "%.*s", (int)strnlen(name, rl - (pl < rl ? pl + 1 : rl)), name);
        json_quote(qp, sizeof qp, real);
        json_quote(qn, sizeof qn, nm);
        snprintf(ev, sizeof ev, "{\"app\":\"mail\",\"path\":%s,\"name\":%s}", qp, qn);
        brokersrv_shell_event("mailopen", ev);
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    reply(fd, reqid, BST_ERROR, NULL);
}

/* "app\0new\0json": Mail, Calendar, Contacts and Reminders may open one another with args. */
void brokermail_sys_open(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len) {
    if (role_of(conn, app) == ROLE_NONE) { reply(fd, reqid, BST_DENIED, NULL); return; }
    const char *target = payload;
    uint32_t rl = 0;
    const char *nw = rest_of(payload, len, &rl);
    uint32_t jl = 0;
    const char *json = rest_of(nw, rl, &jl);
    /* Passwords, from Mail only ("Open Passwords": the keys that sign and decrypt are there): its one window comes to the front.
     * Mail says nothing of what it shows or does (the args are written here, empty), and an AI agent's press never opens it */
    if (!strcmp(target, "passwords")) {
        if (role_of(conn, app) != ROLE_MAIL || nw[0] != '0' || jl != 2 || memcmp(json, "{}", 2) || brokersrv_hands_owns()) { reply(fd, reqid, BST_DENIED, NULL); return; }
        brokersrv_shell_event("launch", "{\"app\":\"passwords\",\"new\":false,\"args\":{}}");
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    int ok = (!strcmp(target, "mail") || !strcmp(target, "calendar") || !strcmp(target, "contacts") || !strcmp(target, "reminders"));
    JDoc d;
    /* args only: a small JSON object, never a path (these apps never open files by path) */
    ok = ok && jl > 0 && jl <= 1500 && !memchr(json, 0, jl) && !json_parse(json, jl, &d, NULL, 0);
    if (ok) { ok = d.root && d.root->type == J_OBJ && !json_get(d.root, "path") && !json_get(d.root, "paths"); json_free(&d); }
    if (!ok) { reply(fd, reqid, BST_DENIED, NULL); return; }
    char ev[1700];
    snprintf(ev, sizeof ev, "{\"app\":\"%s\",\"new\":%s,\"args\":%.*s}", target, nw[0] == '1' ? "true" : "false", (int)jl, json);
    brokersrv_shell_event("launch", ev);
    reply(fd, reqid, BST_OK, NULL);
}

void brokermail_conn_closed(int conn) {
    if (conn < 0 || conn >= MAX_CONN) return;
    if (mc[conn].owner > 0) mail_owner_close(mc[conn].owner);
    mailx_drop_owner(conn + 1);
    free(mc[conn].out);
    memset(&mc[conn], 0, sizeof mc[conn]);
}

int brokermail_pollfd(void) { return mail_owner_pollfd(); }
int brokermail_wants_write(int conn) { return conn >= 0 && conn < MAX_CONN && mc[conn].out != NULL; }

/* Sends what it can of every app's queue; never blocks. */
void brokermail_tick(void) {
    mail_owner_clear_wake();
    for (int i = 0; i < MAX_CONN; i++) {
        MailConn *m = &mc[i];
        if (m->owner <= 0 || !brokersrv_conn_app(i)) continue;
        for (;;) {
            if (!m->out) {
                m->out = mail_poll_owner(m->owner);
                if (!m->out) break;
                m->len = strlen(m->out);
                m->off = 0;
            }
            size_t n = m->len - m->off;
            int last = n <= CHUNK;
            if (!last) n = CHUNK;
            char *buf = malloc(n + 1);
            if (!buf) break;
            buf[0] = last ? 'F' : 'C';
            memcpy(buf + 1, m->out + m->off, n);
            int r = brokersrv_conn_event(i, "mail", buf, n + 1);
            free(buf);
            if (r) break;                        /* the socket is full: the rest goes on a later tick */
            m->off += n;
            if (last) { free(m->out); m->out = NULL; }
        }
    }
}
