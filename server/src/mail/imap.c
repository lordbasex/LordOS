/* imap.c — IMAP4rev1 client and the per-account worker of lord-maild (see maild.h).
 *
 * Per account: connect (implicit TLS on 993, or STARTTLS on 143), authenticate (AUTHENTICATE
 * PLAIN or LOGIN with an app password, or AUTHENTICATE XOAUTH2 for a Microsoft sign-in account: oauth.h,
 * oauthm.c, docs/MAIL.md "OAuth"), list folders (SPECIAL-USE), sync each folder into the cache
 * (UIDVALIDITY, UID SEARCH, header + preview fetch in chunks, newest first; CONDSTORE for cheap
 * flag updates), then wait in IDLE on the inbox for new mail. Jobs from the UI (open a message,
 * flags, move, delete, drafts) interrupt the IDLE through an eventfd. */
#include "maild.h"
#include "imapp.h"
#include "imapio.h"
#include "mime.h"
#include "folderrole.h"
#include "focus.h"
#include "oauth.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define LINE_MAX_BYTES ((size_t)16 << 20)
#define CHUNK 250
#define SEARCH_MAX ((size_t)4 << 20)        /* messages of one folder a UID SEARCH ALL may name */

typedef struct { uint32_t *u; size_t n, cap; } Uids;

typedef struct {
    Account *a;
    Conn *c;
    int tag;
    char caps[4096];
    int idle, condstore, move, uidplus, literalplus, special_use, sasl_ir, auth_plain;
    char selected[512];
    int keywords;                   /* the selected mailbox keeps the labels' and the pin's keywords (PERMANENTFLAGS \*) */
    uint32_t exists;
    char text[512];                 /* text of the last tagged reply */
    char code[128];                 /* [CODE] of the last tagged reply */
    int depth;                      /* jobs running inside a sync (drain_urgent): 0 the worker's own job */
    Uids *search;                   /* a UID SEARCH is running: its numbers go here, however many (imapp.h imap_search_uids) */
    int search_bad;                 /* … and they did not fit */
    int broken;                     /* a response could not be read: what follows on this connection means nothing */
    int full_ok;                    /* the last J_SYNC_ALL read every folder it had to */
    time_t inbox_at;                /* when the Inbox was last read on this connection (inbox_between) */
} Imap;

static int has_cap(const Imap *im, const char *cap) {
    size_t n = strlen(cap);
    for (const char *p = im->caps; (p = strcasestr(p, cap)); p += n)
        if ((p == im->caps || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0 || p[n] == '\r' || p[n] == '\n')) return 1;
    return 0;
}

static void parse_caps(Imap *im, const char *line) {
    const char *c = strcasestr(line, "CAPABILITY");
    if (!c) return;
    c += 10;
    snprintf(im->caps, sizeof im->caps, "%s", c);
    for (char *p = im->caps; *p; p++) if (*p == ']' || *p == '\r' || *p == '\n') { *p = 0; break; }
    im->idle = has_cap(im, "IDLE");
    im->condstore = has_cap(im, "CONDSTORE") || has_cap(im, "QRESYNC");
    im->move = has_cap(im, "MOVE");
    im->uidplus = has_cap(im, "UIDPLUS");
    im->literalplus = has_cap(im, "LITERAL+");
    im->special_use = has_cap(im, "SPECIAL-USE");
    im->sasl_ir = has_cap(im, "SASL-IR");
    im->auth_plain = has_cap(im, "AUTH=PLAIN");
}

/* One complete response (line + literals) as raw bytes. NULL on I/O error. */
static char *read_raw(Imap *im, size_t *len) {
    char err[96];
    char *r = imap_read_response(im->c, len, LINE_MAX_BYTES, (size_t)64 << 20, err, sizeof err);
    if (!r) { snprintf(im->text, sizeof im->text, "%s", err); im->broken = 1; }
    return r;
}

typedef void (*Untagged)(Imap *im, IResp *r, void *u);

/* Waits for the tagged reply of `tag`, handing untagged responses to cb. 0 OK, 1 NO, 2 BAD, -1 I/O. */
static int wait_tag(Imap *im, int tag, Untagged cb, void *u) {
    char want[16];
    snprintf(want, sizeof want, "A%04d", tag);
    for (;;) {
        size_t len;
        char *raw = read_raw(im, &len);
        if (!raw) return -1;
        if (im->search) {
            int k = imap_search_uids(raw, len, &im->search->u, &im->search->n, &im->search->cap, SEARCH_MAX);
            if (k < 0) im->search_bad = 1;
            if (k) { free(raw); continue; }
        }
        IResp r;
        if (imap_parse(raw, len, &r)) { dbg("unparsable IMAP response: %.120s", raw); free(raw); continue; }
        if (!strcmp(r.tag, "*")) {
            if (iv_is(r.first, "CAPABILITY") || (r.first && r.first->type == IV_ATOM && r.first->n > 12 && !strncasecmp(r.first->s, "[CAPABILITY", 11))) parse_caps(im, raw);
            if (r.first && r.first->next && iv_is(r.first->next, "EXISTS")) im->exists = (uint32_t)iv_num(r.first, 0);
            if (cb) cb(im, &r, u);
        } else if (!strcmp(r.tag, want)) {
            int st = iv_is(r.first, "OK") ? 0 : iv_is(r.first, "NO") ? 1 : 2;
            /* keep the human text and a response code */
            const char *t = raw + strlen(want) + 1;
            snprintf(im->text, sizeof im->text, "%s", t);
            for (char *p = im->text; *p; p++) if (*p == '\r' || *p == '\n') { *p = 0; break; }
            im->code[0] = 0;
            IVal *c = r.first ? r.first->next : NULL;
            if (c && c->type == IV_ATOM && c->n && c->s[0] == '[') snprintf(im->code, sizeof im->code, "%.*s", (int)(c->n < 127 ? c->n : 127), c->s);
            if (strcasestr(raw, "[CAPABILITY")) parse_caps(im, raw);
            imap_resp_free(&r);
            free(raw);
            return st;
        }
        imap_resp_free(&r);
        free(raw);
    }
}

static int cmd(Imap *im, Untagged cb, void *u, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static int cmd(Imap *im, Untagged cb, void *u, const char *fmt, ...) {
    int tag = ++im->tag;
    char head[16];
    snprintf(head, sizeof head, "A%04d ", tag);
    va_list ap;
    va_start(ap, fmt);
    char small[8192];
    int k = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= sizeof small) return -1;
    dbg("%s> %.*s", im->a->id, strncasecmp(small, "LOGIN", 5) && strncasecmp(small, "AUTHENTICATE", 12) ? k : 12, small);
    if (conn_write(im->c, head, strlen(head)) || conn_write(im->c, small, (size_t)k) || conn_write(im->c, "\r\n", 2)) return -1;
    return wait_tag(im, tag, cb, u);
}

static void imap_close(Imap *im) {
    if (im->c) { conn_printf(im->c, "A%04d LOGOUT\r\n", ++im->tag); conn_close(im->c); }
    im->c = NULL;
    im->selected[0] = 0;
}

/* ---- connect + login ---- */

static void need_auth(Account *a) {
    if (a->need_auth_sent) return;
    a->need_auth_sent = 1;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"need-auth\",\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"user\":"); jb_str(&b, a->user);
    jb_raw(&b, "}");
    send_event(&b);
}

/* XOAUTH2 over this connection (oauth.h xo_imap): 0 OK, 1 refused, -1 I/O */
static int xo_send(void *u, const char *s, size_t n) { return conn_write(((Imap *)u)->c, s, n); }
static char *xo_line(void *u, size_t *n) { return read_raw((Imap *)u, n); }
static int imap_xoauth2(Imap *im, const char *token) {
    size_t bl;
    char *blob = xoauth2_blob(im->a->user, token, &bl);
    if (!blob) { snprintf(im->text, sizeof im->text, "bad token"); return 1; }
    char tag[16], text[512], ej[256];
    snprintf(tag, sizeof tag, "A%04d", ++im->tag);
    dbg("%s> %s AUTHENTICATE XOAUTH2", im->a->id, tag);
    XoIo io = { im, xo_send, xo_line };
    int r = xo_imap(&io, tag, im->sasl_ir, blob, text, sizeof text, ej, sizeof ej);
    explicit_bzero(blob, bl);
    free(blob);
    snprintf(im->text, sizeof im->text, "%s", text);
    if (strcasestr(text, "[CAPABILITY")) parse_caps(im, text);
    else if (!r) im->caps[0] = 0;                       /* capabilities change after login: read them again */
    return r;
}

/* Microsoft sign-in: the bearer token only goes to Microsoft's IMAP server over implicit TLS with the system's
 * certificate check (oauth.h oauth_ms_server_ok; no certificate trusted by hand). lord-server and accounts_apply_config
 * already refuse anything else; this is checked again before the token is fetched and right before XOAUTH2. */
static int oauth_server_ok(const Account *a) {
    return a->imap.sec == SEC_SSL && !a->pin_imap[0] && oauth_ms_server_ok(0, a->imap.host, a->imap.port, OAUTH_TLS_SSL);
}

static int imap_open(Imap *im, char *err, size_t ecap) {
    Account *a = im->a;
    memset((char *)im + sizeof(Account *), 0, sizeof *im - sizeof(Account *));
    int oauth = !strcmp(a->auth, "oauth2");
    char *pw = NULL;
    if (oauth) {
        if (!oauth_server_ok(a)) { snprintf(err, ecap, "oauth-server"); return -2; }
        /* Microsoft sign-in: an access token instead of a password (-2 sign in, -4 waiting for the keyring) */
        int t = oauth_access(a, NULL, &pw, err, ecap);
        if (t) return t;
    } else {
        pthread_mutex_lock(&G);
        pw = a->password ? strdup(a->password) : NULL;
        pthread_mutex_unlock(&G);
        if (!pw) { need_auth(a); snprintf(err, ecap, "no-password"); return -2; }
    }
    TlsInfo ti;
    char why[64];
    im->c = open_conn(a->id, 0, a->imap.host, a->imap.port, a->imap.sec == SEC_SSL, oauth ? NULL : a->pin_imap, &ti, why, sizeof why);
    if (!im->c) { free(pw); snprintf(err, ecap, "%s", why); return !strcmp(why, "cert") ? -3 : -1; }
    size_t len;
    char *greet = read_raw(im, &len);
    if (!greet) { free(pw); snprintf(err, ecap, "greeting"); imap_close(im); return -1; }
    parse_caps(im, greet);
    free(greet);
    if (a->imap.sec == SEC_STARTTLS) {
        if (!im->caps[0]) cmd(im, NULL, NULL, "CAPABILITY");
        if (!has_cap(im, "STARTTLS") || cmd(im, NULL, NULL, "STARTTLS")) { free(pw); snprintf(err, ecap, "no-starttls"); imap_close(im); return -1; }
        if (conn_tls(im->c, oauth ? NULL : a->pin_imap, &ti)) {
            JBuf b;
            jb_init(&b);
            jb_raw(&b, "{\"ev\":\"cert\",\"acct\":"); jb_str(&b, a->id);
            jb_raw(&b, ",\"host\":"); jb_str(&b, a->imap.host);
            jb_printf(&b, ",\"port\":%d,\"reason\":", a->imap.port); jb_str(&b, ti.reason);
            jb_raw(&b, ",\"subject\":"); jb_str(&b, ti.subject);
            jb_raw(&b, ",\"issuer\":"); jb_str(&b, ti.issuer);
            jb_raw(&b, ",\"sha256\":"); jb_str(&b, ti.sha256);
            jb_raw(&b, "}");
            if (ti.code) send_event(&b); else jb_free(&b);
            free(pw);
            snprintf(err, ecap, "%s", ti.code ? "cert" : "tls");
            conn_close(im->c);
            im->c = NULL;
            return ti.code ? -3 : -1;
        }
        im->caps[0] = 0;
    } else if (a->imap.sec == SEC_NONE) {
        /* never send a password in the clear */
        free(pw);
        snprintf(err, ecap, "insecure");
        imap_close(im);
        return -1;
    }
    if (!im->caps[0] || !strcasestr(im->caps, "AUTH")) cmd(im, NULL, NULL, "CAPABILITY");
    int r;
    if (oauth) {
        if (!oauth_server_ok(a) || !im->c) {
            explicit_bzero(pw, strlen(pw));
            free(pw);
            snprintf(err, ecap, "oauth-server");
            imap_close(im);
            return -2;
        }
        r = imap_xoauth2(im, pw);
        if (r == 1) {
            /* refused: once more with a fresh token (it may have been revoked or expired early) */
            char *t2 = NULL;
            int t = oauth_access(a, pw, &t2, err, ecap);
            if (t) { explicit_bzero(pw, strlen(pw)); free(pw); imap_close(im); return t; }
            explicit_bzero(pw, strlen(pw));
            free(pw);
            pw = t2;
            r = imap_xoauth2(im, pw);
        }
        explicit_bzero(pw, strlen(pw));
        free(pw);
        if (r) {
            SNPF(err, ecap, r < 0 ? "io" : "oauth-mailbox: %s", im->text);
            /* a fresh token refused: the organization turned IMAP off for this mailbox (Exchange Online), or the
             * account has no IMAP; the sign-in itself stays */
            if (r > 0) oauth_mailbox_refused(a, "imap", im->text);
            imap_close(im);
            return r > 0 ? -2 : -1;
        }
        if (!im->caps[0] || !strcasestr(im->caps, "IMAP4")) cmd(im, NULL, NULL, "CAPABILITY");
        if (im->condstore && has_cap(im, "ENABLE")) cmd(im, NULL, NULL, "ENABLE CONDSTORE");
        return 0;
    }
    if (im->auth_plain) {
        size_t ul = strlen(a->user), pl = strlen(pw);
        unsigned char *raw = malloc(ul + pl + 3);
        if (!raw) { free(pw); imap_close(im); return -1; }
        raw[0] = 0;
        memcpy(raw + 1, a->user, ul);
        raw[1 + ul] = 0;
        memcpy(raw + 2 + ul, pw, pl);
        size_t el;
        char *e = b64_encode(raw, ul + pl + 2, 0, &el);
        explicit_bzero(raw, ul + pl + 2);
        free(raw);
        if (!e) { free(pw); imap_close(im); return -1; }
        if (im->sasl_ir) r = cmd(im, NULL, NULL, "AUTHENTICATE PLAIN %s", e);
        else {
            int tag = ++im->tag;
            conn_printf(im->c, "A%04d AUTHENTICATE PLAIN\r\n", tag);
            size_t ll;
            char *plus = read_raw(im, &ll);
            if (plus && plus[0] == '+') { conn_write(im->c, e, el); conn_write(im->c, "\r\n", 2); }
            free(plus);
            r = wait_tag(im, tag, NULL, NULL);
        }
        explicit_bzero(e, el);
        free(e);
    } else {
        int l1, l2;
        char *qu = imap_quote(a->user, im->literalplus, &l1), *qp = imap_quote(pw, im->literalplus, &l2);
        if ((l1 || l2) && !im->literalplus) r = 2;          /* non-ASCII without LITERAL+: use PLAIN */
        else r = qu && qp ? cmd(im, NULL, NULL, "LOGIN %s %s", qu, qp) : -1;
        if (qp) { explicit_bzero(qp, strlen(qp)); free(qp); }
        free(qu);
    }
    explicit_bzero(pw, strlen(pw));
    free(pw);
    if (r) {
        SNPF(err, ecap, r < 0 ? "io" : "auth: %s", im->text);
        imap_close(im);
        if (r > 0) {
            /* wrong password: ask again (from the keyring prompt) */
            pthread_mutex_lock(&G);
            if (a->password) { explicit_bzero(a->password, strlen(a->password)); free(a->password); a->password = NULL; }
            pthread_mutex_unlock(&G);
            a->need_auth_sent = 0;
            JBuf b;
            jb_init(&b);
            jb_raw(&b, "{\"ev\":\"auth-failed\",\"acct\":"); jb_str(&b, a->id);
            jb_raw(&b, ",\"detail\":"); jb_str(&b, im->text);
            jb_raw(&b, "}");
            send_event(&b);
            return -2;
        }
        return -1;
    }
    if (!strcasestr(im->caps, "IMAP4")) cmd(im, NULL, NULL, "CAPABILITY");
    if (im->condstore && has_cap(im, "ENABLE")) cmd(im, NULL, NULL, "ENABLE CONDSTORE");
    return 0;
}

/* ---- folders ---- */

/* One LIST reply, kept until the whole list is in: roles are decided over all folders at once
 * (folderrole.c), so a server that flags "Sent" and also has "Sent Messages" shows one Sent. */
typedef struct { Folder *f; char flags[512]; } ListItem;
typedef struct { Account *a; ListItem *it; int n, cap, full; int gmail; } ListCtx;

static void on_list(Imap *im, IResp *r, void *u) {
    ListCtx *lc = u;
    char fl[512], nm[512], d[2] = "";
    if (!imap_list_item(r, fl, sizeof fl, &d[0], nm, sizeof nm)) return;
    if (!strncasecmp(nm, "[Gmail]", 7) || !strncasecmp(nm, "[Google Mail]", 13)) lc->gmail = 1;
    if (lc->n == lc->cap) {
        int nc = lc->cap ? lc->cap * 2 : 64;
        ListItem *ni = nc <= 100000 ? realloc(lc->it, (size_t)nc * sizeof *ni) : NULL;
        if (!ni) { lc->full = 1; return; }
        lc->it = ni; lc->cap = nc;
    }
    pthread_mutex_lock(&G);
    Folder *f = store_folder(im->a, !strcasecmp(nm, "INBOX") ? "INBOX" : nm, 1);
    int dup = -1;
    for (int i = 0; f && i < lc->n && dup < 0; i++) if (lc->it[i].f == f) dup = i;
    if (f && dup >= 0) {
        /* listed twice ("INBOX" and "Inbox"): one entry, the flags of both */
        size_t l = strlen(lc->it[dup].flags);
        snprintf(lc->it[dup].flags + l, sizeof lc->it[0].flags - l, "%s", fl);
    } else if (f) {
        /* show the last level ("[Gmail]/Sent Mail" → "Sent Mail"); the UI builds the tree */
        imap_list_display(f->name, d[0], f->display, sizeof f->display);
        f->delim = d[0];
        f->noselect = strcasestr(fl, "\\Noselect") || strcasestr(fl, "\\NonExistent");
        lc->it[lc->n].f = f;
        snprintf(lc->it[lc->n].flags, sizeof lc->it[0].flags, "%s", fl);
        lc->n++;
    } else lc->full = 1;
    pthread_mutex_unlock(&G);
}

static int sync_folder_list(Imap *im) {
    ListCtx *lc = calloc(1, sizeof *lc);
    if (!lc) return -1;
    lc->a = im->a;
    int r = im->special_use ? cmd(im, on_list, lc, "LIST \"\" \"*\" RETURN (SPECIAL-USE)") : cmd(im, on_list, lc, "LIST \"\" \"*\"");
    if (r == 0) {
        pthread_mutex_lock(&G);
        /* one folder per role, decided over the whole list */
        FolderRoleIn *in = lc->n ? calloc((size_t)lc->n, sizeof *in) : NULL;
        const char **role = lc->n ? calloc((size_t)lc->n, sizeof *role) : NULL;
        if (in && role) {
            for (int i = 0; i < lc->n; i++) {
                Folder *f = lc->it[i].f;
                in[i] = (FolderRoleIn){ f->name, lc->it[i].flags, f->delim, f->noselect };
            }
            folder_roles_resolve(in, lc->n, role);
            for (int i = 0; i < lc->n; i++) snprintf(lc->it[i].f->special, sizeof lc->it[i].f->special, "%s", role[i]);
        }
        free(in);
        free(role);
        /* forget the folders the server no longer lists (not when the list is incomplete) */
        FolderList *fl = store_folders(im->a);
        for (int i = 0; !lc->full && fl && i < fl->n; i++) {
            int found = 0;
            for (int k = 0; k < lc->n; k++) if (lc->it[k].f == fl->f[i]) { found = 1; break; }
            if (!found) { store_clear(im->a, fl->f[i]); free(fl->f[i]->msgs); free(fl->f[i]); fl->f[i] = fl->f[--fl->n]; i--; }
        }
        /* Gmail files sent mail itself */
        if (lc->gmail) im->a->sent_saved = 1;
        store_save_folders(im->a);
        pthread_mutex_unlock(&G);
        JBuf b;
        jb_init(&b);
        jb_raw(&b, "{\"ev\":\"folders\",\"acct\":"); jb_str(&b, im->a->id); jb_raw(&b, "}");
        send_event(&b);
    }
    free(lc->it);
    free(lc);
    return r;
}

/* ---- messages ---- */

/* The flags the server owns: when the mailbox keeps no keywords (Outlook.com), the labels and the pin are this
 * computer's own and a FLAGS from the server never clears them. */
static uint64_t server_flags_mask(const Imap *im) {
    uint64_t m = F_SEEN | F_FLAGGED | F_ANSWERED | F_DELETED | F_DRAFT | F_FORWARDED | F_JUNK;
    return im->keywords ? m | F_LABELS | F_PINNED : m;
}

static uint64_t parse_flags(const IVal *list) {
    uint64_t f = 0;
    for (const IVal *k = list && list->type == IV_LIST ? list->kid : NULL; k; k = k->next) {
        if (iv_is(k, "\\Seen")) f |= F_SEEN;
        else if (iv_is(k, "\\Flagged")) f |= F_FLAGGED;
        else if (iv_is(k, "\\Answered")) f |= F_ANSWERED;
        else if (iv_is(k, "\\Deleted")) f |= F_DELETED;
        else if (iv_is(k, "\\Draft")) f |= F_DRAFT;
        else if (iv_is(k, "$Forwarded") || iv_is(k, "Forwarded")) f |= F_FORWARDED;
        else if (iv_is(k, "$Junk") || iv_is(k, "Junk")) f |= F_JUNK;
        else if (iv_is(k, "$Pinned")) f |= F_PINNED;
        else if (k->type == IV_ATOM && k->n >= 7 && k->s[0] == '$') f |= label_bit(label_slot(k->s, k->n));
    }
    return f;
}

static time_t internaldate(const IVal *v) {
    char d[64];
    iv_copy(v, d, sizeof d);
    for (char *p = d; *p; p++) if (*p == '-' && p - d < 12) *p = ' ';
    return mime_date(d);
}

/* (stage 6) known / nfocused: Focused or Other for each new message's notice (focus mode, sdk/mailfocusmodel.js) */
typedef struct { Account *a; Folder *f; uint32_t old_uidnext; int added, fresh; JBuf news; int nnews; int fknown, nfocused; FocusSet known; } FetchCtx;

static void addr_list_text(const char *raw, char *out, size_t cap) {
    char dec[2048];
    out[0] = 0;
    MimeAddr ad[24];
    int n = mime_addrs(raw, ad, 24);
    size_t o = 0;
    for (int i = 0; i < n && o + 4 < cap; i++) {
        mime_decode_words(ad[i].name, dec, sizeof dec);
        o += (size_t)snprintf(out + o, cap - o, "%s%s <%s>", i ? ", " : "", dec[0] ? dec : "", ad[i].email);
    }
    if (o >= cap) out[cap - 1] = 0;
}

static void on_fetch(Imap *im, IResp *r, void *u) {
    (void)im;
    FetchCtx *fc = u;
    if (!r->first || !iv_is(r->first->next, "FETCH")) return;
    IVal *list = r->first->next->next;
    if (!list || list->type != IV_LIST) return;
    uint32_t uid = (uint32_t)iv_num(imap_fetch_item(list, "UID"), 0);
    if (!uid) return;
    IVal *hdr = imap_fetch_item(list, "BODY[HEADER");
    IVal *flags = imap_fetch_item(list, "FLAGS");
    IVal *ms = imap_fetch_item(list, "MODSEQ");
    (void)ms;
    if (!hdr) {
        /* flags only */
        pthread_mutex_lock(&G);
        Msg *m = store_msg(fc->f, uid);
        if (m && flags) {
            uint64_t own = server_flags_mask(im);
            uint64_t nf = (m->flags & ~own) | (parse_flags(flags) & own);
            if (nf != m->flags) {
                if (((nf ^ m->flags) & F_SEEN) && !(m->flags & F_LEAVING)) fc->f->unread += (nf & F_SEEN) ? -1 : 1;
                m->flags = nf;
                fc->f->dirty = 1;
                fc->f->version++;
                fc->added++;
            }
        }
        pthread_mutex_unlock(&G);
        return;
    }
    IVal *text = imap_fetch_item(list, "BODY[TEXT]");
    const char *h = hdr->type == IV_STR ? hdr->s : "";
    size_t hl = hdr->type == IV_STR ? hdr->n : 0;
    char v[4096], dec[2048];
    Msg m;
    memset(&m, 0, sizeof m);
    m.uid = uid;
    m.flags = parse_flags(flags);
    /* Focused / Other and the importance, from the headers (focus.h) */
    {
        uint32_t hint = focus_header_hints(h, hl);
        if (hint & FOCUS_BULK) m.flags |= F_BULK;
        if (hint & FOCUS_PRIO_HIGH) m.flags |= F_PRIO_HIGH;
        if (hint & FOCUS_PRIO_LOW) m.flags |= F_PRIO_LOW;
        if (hint & FOCUS_NOAUTO) m.flags |= F_NOAUTO;
    }
    m.size = (uint32_t)iv_num(imap_fetch_item(list, "RFC822.SIZE"), 0);
    char from_name[512] = "", from_email[512] = "", to[1024] = "", cc[1024] = "", subject[1024] = "", msgid[512] = "", irt[512] = "";
    if (mime_header(h, hl, "From", v, sizeof v)) {
        MimeAddr ad[1];
        if (mime_addrs(v, ad, 1) == 1) { snprintf(from_name, sizeof from_name, "%s", ad[0].name); snprintf(from_email, sizeof from_email, "%s", ad[0].email); }
    }
    if (mime_header(h, hl, "To", v, sizeof v)) addr_list_text(v, to, sizeof to);
    if (mime_header(h, hl, "Cc", v, sizeof v)) addr_list_text(v, cc, sizeof cc);
    if (mime_header(h, hl, "Subject", v, sizeof v)) { mime_decode_words(v, dec, sizeof dec); SNPF(subject, sizeof subject, "%s", dec); }
    mime_header(h, hl, "Message-ID", msgid, sizeof msgid);
    mime_header(h, hl, "In-Reply-To", irt, sizeof irt);
    char *refs = mime_header_dup(h, hl, "References");
    if (refs && strlen(refs) > 2000) {
        /* keep the root and the last few ids */
        char *last = refs + strlen(refs) - 1200;
        char *lt = strchr(last, '<');
        char *e = strchr(refs, '>');
        if (lt && e && e < lt) { size_t a1 = (size_t)(e - refs + 1); memmove(refs + a1 + 1, lt, strlen(lt) + 1); refs[a1] = ' '; }
    }
    m.date = mime_header(h, hl, "Date", v, sizeof v) ? mime_date(v) : 0;
    if (!m.date) m.date = internaldate(imap_fetch_item(list, "INTERNALDATE"));
    if (!m.date) m.date = time(NULL);
    char preview[400] = "";
    int att = 0;
    msg_preview(h, hl, text && text->type == IV_STR ? text->s : "", text && text->type == IV_STR ? text->n : 0, preview, sizeof preview, &att);
    m.att = (uint16_t)att;
    m.from_name = from_name; m.from_email = from_email; m.to = to; m.cc = cc; m.subject = subject;
    m.msgid = msgid; m.inreplyto = irt; m.refs = refs ? refs : (char *)""; m.preview = preview;
    pthread_mutex_lock(&G);
    const Msg *had = store_msg(fc->f, uid);
    int is_new = !had;
    /* a message we already had keeps the labels and the pin that are only this computer's */
    if (had) { uint64_t loc = (F_LABELS | F_PINNED) & ~server_flags_mask(im); m.flags = (m.flags & ~loc) | (had->flags & loc); }
    store_add(fc->a, fc->f, &m);
    fc->added++;
    pthread_mutex_unlock(&G);
    /* (stage 6) whether it is Focused, for focus mode's notices: the fixed rules against the people the person knows */
    int focused = 0;
    if (is_new && fc->fresh && uid >= fc->old_uidnext && !(m.flags & F_SEEN)) {
        pthread_mutex_lock(&G);
        if (!fc->fknown) { focus_set_init(&fc->known); store_known_senders(&fc->known); fc->fknown = 1; }
        focused = focus_decide(m.flags & F_BULK ? FOCUS_BULK : 0, from_email, &fc->known, NULL, NULL);
        pthread_mutex_unlock(&G);
        if (focused) fc->nfocused++;
    }
    /* new mail notification: new since the last sync, unread, recent */
    if (is_new && fc->fresh && uid >= fc->old_uidnext && !(m.flags & F_SEEN) && m.date > time(NULL) - 86400 && fc->nnews < 5) {
        if (fc->nnews) jb_raw(&fc->news, ",");
        jb_raw(&fc->news, "{\"from\":"); jb_str(&fc->news, from_name[0] ? from_name : from_email);
        jb_raw(&fc->news, ",\"email\":"); jb_str(&fc->news, from_email);
        jb_raw(&fc->news, ",\"subject\":"); jb_str(&fc->news, subject);
        jb_raw(&fc->news, ",\"preview\":"); jb_str(&fc->news, preview);
        jb_printf(&fc->news, ",\"uid\":%u,\"focused\":%s}", uid, focused ? "true" : "false");
        fc->nnews++;
    } else if (is_new && fc->fresh && uid >= fc->old_uidnext && !(m.flags & F_SEEN)) fc->nnews++;
    free(refs);
}

static void on_search(Imap *im, IResp *r, void *u) {
    (void)im;
    Uids *s = u;
    if (!iv_is(r->first, "SEARCH") && !iv_is(r->first, "ESEARCH")) return;
    for (IVal *k = r->first->next; k; k = k->next) {
        if (k->type == IV_ATOM && iv_is(k, "ALL") && k->next) {           /* ESEARCH ... ALL 1:5,7 */
            char set[1 << 16];
            iv_copy(k->next, set, sizeof set);
            uint32_t tmp[8192];
            size_t c = imap_parse_uidset(set, tmp, 8192);
            for (size_t i = 0; i < c; i++) { if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 1024; uint32_t *nu = realloc(s->u, s->cap * sizeof *nu); if (!nu) return; s->u = nu; } s->u[s->n++] = tmp[i]; }
            break;
        }
        long long x = iv_num(k, -1);
        if (x <= 0 || x > 4294967295LL) continue;
        if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 1024; uint32_t *nu = realloc(s->u, s->cap * sizeof *nu); if (!nu) return; s->u = nu; }
        s->u[s->n++] = (uint32_t)x;
    }
}

static int cmp_u32(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }

typedef struct { uint32_t uidvalidity, uidnext; uint64_t hms; int nomodseq; } SelInfo;

static void on_select(Imap *im, IResp *r, void *u) {
    SelInfo *si = u;
    unsigned long long v;
    int kw = imap_keywords_ok(r);
    if (kw >= 0) im->keywords = kw;
    if (imap_code_num(r, "UIDVALIDITY", &v)) si->uidvalidity = (uint32_t)v;
    if (imap_code_num(r, "UIDNEXT", &v)) si->uidnext = (uint32_t)v;
    if (imap_code_num(r, "HIGHESTMODSEQ", &v)) si->hms = v;
    for (IVal *k = r->first; k; k = k->next) if (k->type == IV_ATOM && k->n >= 9 && !strncasecmp(k->s, "[NOMODSEQ", 9)) si->nomodseq = 1;
}

static int select_folder(Imap *im, const char *name, SelInfo *si, int readonly) {
    SelInfo tmp;
    if (!si) si = &tmp;
    memset(si, 0, sizeof *si);
    if (!strcmp(im->selected, name) && si == &tmp) return 0;
    int lit;
    char *q = imap_quote(name, im->literalplus, &lit);
    if (!q) return -1;
    im->exists = 0;
    im->keywords = 0;               /* until this mailbox's PERMANENTFLAGS says \* */
    int r = cmd(im, on_select, si, "%s %s%s", readonly ? "EXAMINE" : "SELECT", q, im->condstore ? " (CONDSTORE)" : "");
    free(q);
    if (r == 0) snprintf(im->selected, sizeof im->selected, "%s", name);
    else im->selected[0] = 0;
    return r;
}

static void folder_event(Account *a, Folder *f, const char *ev) {
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"ev\":\"%s\",\"acct\":", ev);
    jb_str(&b, a->id);
    jb_raw(&b, ",\"folder\":");
    jb_str(&b, f->name);
    jb_printf(&b, ",\"total\":%d,\"unread\":%d}", f->n, f->unread);
    send_event(&b);
}

static int drain_urgent(Imap *im);
static void queue_folder_sync(Account *a, const char *name);
static int inbox_between(Imap *im, const Folder *cur);

/* One folder read from the server into the cache. 0 done (or done as far as asked: sync_part); 1 the server refused it
 * or answered something that can't be right (the cache is left as it was); -1 the connection. *gone: the folder left
 * the list meanwhile, nothing of it may be touched. */
static int sync_folder_run(Imap *im, Folder *f, int *gone_out) {
    Account *a = im->a;
    SelInfo si;
    int r = select_folder(im, f->name, &si, 0);
    if (r) return r < 0 ? -1 : 1;
    pthread_mutex_lock(&G);
    uint32_t old_next = f->uidnext;
    int known = f->uidvalidity != 0;
    /* what the lists and the folder pane show of this folder, before: a read that changed none of it tells nobody */
    uint32_t ver0 = f->version;
    int n0 = f->n, unread0 = f->unread, synced0 = f->synced;
    if (f->uidvalidity && si.uidvalidity && f->uidvalidity != si.uidvalidity) { store_clear(a, f); known = 0; }
    if (si.uidvalidity) f->uidvalidity = si.uidvalidity;
    int unchanged = f->synced && si.uidnext && f->uidnext == si.uidnext && si.hms && f->modseq == si.hms && (uint32_t)f->n == im->exists;
    int cached = f->n;
    pthread_mutex_unlock(&G);
    if (unchanged) return 0;
    /* which uids exist on the server */
    Uids s = { 0 };
    if (im->exists) {
        uint32_t exists = im->exists;
        im->search = &s;
        im->search_bad = 0;
        r = cmd(im, on_search, &s, "UID SEARCH ALL");
        im->search = NULL;
        /* refused, too many to keep, or none named in a folder that has messages: never "the folder is empty" (that
         * would drop its whole cache and show "No messages") */
        if (r || im->search_bad || (exists && !s.n)) {
            dbg("%s: UID SEARCH ALL of a folder of %u gave %zu uids (%d): not synced", a->id, exists, s.n, r);
            free(s.u);
            return r < 0 ? -1 : 1;
        }
        qsort(s.u, s.n, sizeof *s.u, cmp_u32);
    }
    /* gone from the server */
    pthread_mutex_lock(&G);
    for (int i = f->n - 1; i >= 0; i--) {
        uint32_t u = f->msgs[i].uid;
        if (!bsearch(&u, s.u, s.n, sizeof *s.u, cmp_u32)) store_remove(a, f, u);
    }
    /* new ones, newest first */
    uint32_t *want = malloc((s.n ? s.n : 1) * sizeof *want);
    size_t nw = 0;
    for (size_t i = s.n; want && i-- > 0;) if (!store_msg(f, s.u[i])) want[nw++] = s.u[i];
    pthread_mutex_unlock(&G);
    FetchCtx fc;
    memset(&fc, 0, sizeof fc);
    fc.a = a; fc.f = f; fc.old_uidnext = old_next; fc.fresh = known && !strcmp(f->special, "inbox");
    jb_init(&fc.news);
    int rc = 0, gone = 0, refused = 0, since_save = 0;
    size_t off = 0;
    char fname[512];
    snprintf(fname, sizeof fname, "%s", f->name);
    /* inside another sync (a folder the person opened while the mailbox downloads): its newest now, the rest as its own
     * job, so one huge folder never keeps the next click waiting */
    size_t part = sync_part(nw, im->depth > 0);
    for (; want && off < part && !a->stop; off += CHUNK) {
        size_t n = nw - off < CHUNK ? nw - off : CHUNK, k = 0;
        uint32_t chunk[CHUNK];
        /* ascending for a compact set; without what a job run in between already brought (the same folder synced
         * because the person opened it) */
        pthread_mutex_lock(&G);
        for (size_t i = 0; i < n; i++) if (!store_msg(f, want[off + n - 1 - i])) chunk[k++] = want[off + n - 1 - i];
        pthread_mutex_unlock(&G);
        if (!k) continue;
        n = k;
        char set[CHUNK * 12];
        imap_uidset(chunk, n, set, sizeof set);
        rc = cmd(im, on_fetch, &fc, "UID FETCH %s (UID FLAGS INTERNALDATE RFC822.SIZE BODY.PEEK[HEADER.FIELDS (FROM TO CC SUBJECT DATE MESSAGE-ID IN-REPLY-TO "
                                    "REFERENCES CONTENT-TYPE CONTENT-TRANSFER-ENCODING LIST-UNSUBSCRIBE LIST-ID PRECEDENCE AUTO-SUBMITTED RETURN-PATH X-AUTO-RESPONSE-SUPPRESS "
                                    "X-PRIORITY IMPORTANCE PRIORITY)] BODY.PEEK[TEXT]<0.2048>)", set);
        if (rc < 0) break;
        /* the index is the whole folder each time: written after every batch while it is small, less often as it grows */
        pthread_mutex_lock(&G);
        if (++since_save >= sync_save_every(f->n)) { store_save(a, f); since_save = 0; }
        pthread_mutex_unlock(&G);
        folder_event(a, f, "changed");
        /* what the person waits for (opening a message, a delete, a flag, a send, another folder they opened) runs
         * now, between two batches, and this sync goes on after: a mailbox of thousands of messages never makes a
         * click wait for more than the batch in flight */
        int between = drain_urgent(im);
        between += inbox_between(im, f);
        if (between) {
            /* a job run in between may have read the folder list again (a new folder): is this one still there? */
            pthread_mutex_lock(&G);
            int there = store_folder(a, fname, 0) == f;
            pthread_mutex_unlock(&G);
            if (!there) { gone = 1; break; }
            int sr = select_folder(im, f->name, NULL, 0);
            if (sr) { if (sr < 0) rc = -1; else refused = 1; break; }
        }
    }
    if (gone) {                                             /* nothing of it is left to finish */
        free(want); free(s.u);
        jb_free(&fc.news);
        if (fc.fknown) focus_set_free(&fc.known);
        *gone_out = 1;
        return 0;
    }
    int complete = rc >= 0 && !refused && (!want || off >= nw);     /* every batch asked for (not stopped half way) */
    int more = rc >= 0 && !refused && want && part < nw && off >= part && !a->stop;     /* the rest: its own job */
    free(want);
    /* flags of what we already had */
    if (rc >= 0 && !refused && cached) {
        if (im->condstore && f->modseq && si.hms && !si.nomodseq)
            rc = cmd(im, on_fetch, &fc, "UID FETCH 1:* (UID FLAGS) (CHANGEDSINCE %llu)", (unsigned long long)f->modseq);
        else if (s.n <= 6000) rc = cmd(im, on_fetch, &fc, "UID FETCH 1:* (UID FLAGS)");
        else {
            char set[64];
            snprintf(set, sizeof set, "%u:*", s.u[s.n - 2000]);
            rc = cmd(im, on_fetch, &fc, "UID FETCH %s (UID FLAGS)", set);
        }
    }
    free(s.u);
    pthread_mutex_lock(&G);
    if (rc >= 0 && complete) {
        if (si.uidnext) f->uidnext = si.uidnext;
        if (si.hms) f->modseq = si.hms;
        f->synced = 1;
    }
    f->dirty = 1;
    store_save(a, f);
    /* A folder read again that holds what it held (a server without CONDSTORE answers every read in full) is not a
     * change: saying "changed" for each one had Mail read its folders and its list again, and draw its whole window,
     * for every folder of every account at each full sync (QA ws219, EV-1 and L). */
    int changed = folder_view_changed(ver0, n0, unread0, synced0, f->version, f->n, f->unread, f->synced);
    pthread_mutex_unlock(&G);
    if (changed) folder_event(a, f, "changed");
    if (fc.nnews) {
        JBuf b;
        jb_init(&b);
        jb_raw(&b, "{\"ev\":\"new\",\"acct\":"); jb_str(&b, a->id);
        jb_raw(&b, ",\"name\":"); jb_str(&b, a->name[0] ? a->name : a->email);
        jb_raw(&b, ",\"folder\":"); jb_str(&b, f->name);
        jb_printf(&b, ",\"count\":%d,\"focusedCount\":%d,\"msgs\":[", fc.nnews, fc.nfocused);
        if (fc.news.p) jb_raw(&b, fc.news.p);
        jb_raw(&b, "]}");
        send_event(&b);
    }
    jb_free(&fc.news);
    if (fc.fknown) focus_set_free(&fc.known);
    if (more) queue_folder_sync(a, fname);
    return rc < 0 ? -1 : refused ? 1 : 0;
}

/* sync_folder_run, and the folder list knows meanwhile what an empty folder means (jobq.c folder_sync_state): being read,
 * read, or not read because the last try failed. A refusal is that folder's own trouble: 0, the sync goes on with the
 * next one; -1 only when the connection is gone. */
static int sync_folder(Imap *im, Folder *f) {
    Account *a = im->a;
    if (f->noselect) return 0;
    pthread_mutex_lock(&G);
    int was_failed = f->failed;
    int told = strcmp(folder_sync_state(0, f->failed, f->synced, f->uidvalidity), "done") != 0;
    f->syncing = 1;
    pthread_mutex_unlock(&G);
    if (told) folder_event(a, f, "changed");                /* the list says "being read" from now */
    if (!strcmp(f->special, "inbox")) im->inbox_at = time(NULL);
    int gone = 0;
    int r = sync_folder_run(im, f, &gone);
    if (gone) return 0;
    pthread_mutex_lock(&G);
    f->syncing = 0;
    f->failed = r != 0;
    int tell = told || was_failed != f->failed;
    pthread_mutex_unlock(&G);
    if (r) dbg("%s: folder not synced (%s): %s", a->id, r < 0 ? "connection" : "refused", r < 0 && im->c ? conn_error(im->c) : im->text);
    if (tell) folder_event(a, f, "changed");
    return r < 0 ? -1 : 0;
}

/* A long download (the first sync of a large mailbox, a huge folder) must not hide new mail for as long as it lasts:
 * between two batches of another folder the Inbox is read once a minute (nothing but a SELECT when it did not change),
 * like a job run in between (the caller selects its own folder again). → 1 when it was read. */
#define INBOX_BETWEEN_S 60
static int inbox_between(Imap *im, const Folder *cur) {
    if (im->depth || !strcmp(cur->special, "inbox") || time(NULL) - im->inbox_at < INBOX_BETWEEN_S) return 0;
    pthread_mutex_lock(&G);
    Folder *in = store_folder(im->a, "INBOX", 0);
    pthread_mutex_unlock(&G);
    if (!in || in == cur) return 0;
    im->depth++;
    sync_folder(im, in);
    im->depth--;
    return 1;
}

/* ---- bodies ---- */

typedef struct { char *raw; size_t len; } BodyCtx;
static void on_body(Imap *im, IResp *r, void *u) {
    (void)im;
    BodyCtx *bc = u;
    if (!r->first || !iv_is(r->first->next, "FETCH")) return;
    IVal *list = r->first->next->next;
    IVal *b = imap_fetch_item(list, "BODY[]");
    if (b && b->type == IV_STR && !bc->raw) { bc->raw = malloc(b->n + 1); if (bc->raw) { memcpy(bc->raw, b->s, b->n); bc->raw[b->n] = 0; bc->len = b->n; } }
}

/* 0 kept; 1 no such message; -1 the connection; -2 downloaded but not kept (the cache refuses to write: its key hasn't
 * come yet, or the disk): then the message is handed to *keep when the caller asked, to be shown from memory. */
static int fetch_body(Imap *im, Folder *f, uint32_t uid, char **keep, size_t *keep_len) {
    if (select_folder(im, f->name, NULL, 0)) return -1;
    BodyCtx bc = { 0 };
    int r = cmd(im, on_body, &bc, "UID FETCH %u (BODY.PEEK[])", uid);
    if (r || !bc.raw) { free(bc.raw); return r < 0 ? -1 : 1; }
    char rel[800];
    store_body_path(im->a, f, uid, rel, sizeof rel);
    int ok = fs_write(rel, bc.raw, bc.len) == 0;
    char *text = msg_body_text(bc.raw, bc.len);
    if (text) {
        char tr[800];
        snprintf(tr, sizeof tr, "%s/f/%s/t/%u", im->a->id, f->dir, uid);
        size_t tl = strlen(text) > 16000 ? 16000 : strlen(text);
        fs_write(tr, text, tl);
    }
    pthread_mutex_lock(&G);
    Msg *m = store_msg(f, uid);
    if (m && ok) {
        m->body = 1;
        if (text) { text[strlen(text) > 16000 ? 16000 : strlen(text)] = 0; store_msg_text(m, text); store_reindex(im->a, f, m); }
        f->dirty = 1;
    }
    store_save(im->a, f);
    pthread_mutex_unlock(&G);
    free(text);
    if (!ok && keep) { *keep = bc.raw; *keep_len = bc.len; }
    else free(bc.raw);
    return ok ? 0 : -2;
}

/* ---- import and export (Mail stage 7, mailimpd.c) ---- */

typedef struct { Imap *im; char folder[512]; } ImpCtx;

/* one imported message appended (\Seen) to the chosen folder: 0 ok, 1 refused, -1 offline */
static int imp_append(void *u, const char *msg, size_t ml) {
    ImpCtx *c = u;
    Imap *im = c->im;
    int lit;
    char *q = imap_quote(c->folder, im->literalplus, &lit);
    if (!q) return 1;
    int tag = ++im->tag;
    if (im->literalplus) conn_printf(im->c, "A%04d APPEND %s (\\Seen) {%zu+}\r\n", tag, q, ml);
    else {
        conn_printf(im->c, "A%04d APPEND %s (\\Seen) {%zu}\r\n", tag, q, ml);
        size_t ll;
        char *plus = read_raw(im, &ll);
        int go = plus && plus[0] == '+';
        free(plus);
        if (!go) { free(q); int r = wait_tag(im, tag, NULL, NULL); return r < 0 ? -1 : 1; }
    }
    free(q);
    if (conn_write(im->c, msg, ml) || conn_write(im->c, "\r\n", 2)) return -1;
    int r = wait_tag(im, tag, NULL, NULL);
    return r < 0 ? -1 : r > 0 ? 1 : 0;
}

/* ---- jobs ---- */

static const char *flag_atom(const char *n) {
    static const struct { const char *n, *a; } t[] = {
        { "seen", "\\Seen" }, { "flagged", "\\Flagged" }, { "answered", "\\Answered" }, { "forwarded", "$Forwarded" }, { "junk", "$Junk" },
        { "pinned", "$Pinned" },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(n, t[i].n)) return t[i].a;
    return NULL;
}

/* The flags of a request as IMAP atoms. keywords 0: the mailbox keeps none, so the labels and the pin stay out (they
 * are kept on this computer: maild.c already set them in the store). */
static void flags_text(const JVal *arr, char *out, size_t cap, int keywords) {
    size_t o = 0;
    out[0] = 0;
    for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x; x = x->next) {
        if (x->type != J_STR) continue;
        char lab[16];
        const char *a = flag_atom(x->str);
        int k = a ? 0 : label_slot(x->str, strlen(x->str));
        if (k) { snprintf(lab, sizeof lab, "$label%d", k); a = lab; }
        if (!a || (!keywords && (k || !strcmp(a, "$Pinned")))) continue;
        if (o + strlen(a) + 2 < cap) o += (size_t)snprintf(out + o, cap - o, "%s%s", o ? " " : "", a);
    }
}

static Folder *special_folder(Account *a, const char *sp) {
    FolderList *fl = store_folders(a);
    for (int i = 0; fl && i < fl->n; i++) if (!strcmp(fl->f[i]->special, sp)) return fl->f[i];
    return NULL;
}

static int do_expunge(Imap *im, const char *set) {
    return im->uidplus ? cmd(im, NULL, NULL, "UID EXPUNGE %s", set) : cmd(im, NULL, NULL, "EXPUNGE");
}

static void reply_ok(uint32_t req, const char *extra) {
    if (!req) return;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ok\":true");
    if (extra) jb_raw(&b, extra);
    jb_raw(&b, "}");
    reply_done(req, &b);
}

/* is a job of at least that priority waiting? */
static int job_waiting(Account *a, int min_prio) {
    pthread_mutex_lock(&a->qmu);
    int w = a->jobs && a->jobs->prio >= min_prio;
    pthread_mutex_unlock(&a->qmu);
    return w;
}

/* One folder to read again, after the jobs someone waits for and before the routine ones; once per folder. */
#define JOB_AFTER_URGENT (JOB_URGENT - 1)
static void queue_folder_sync(Account *a, const char *name) {
    pthread_mutex_lock(&a->qmu);
    int queued = 0;
    for (Job *q = a->jobs; q && !queued; q = q->next) queued = q->kind == J_SYNC_FOLDER && !strcmp(q->folder, name);
    pthread_mutex_unlock(&a->qmu);
    if (queued) return;
    Job *s = job_new(J_SYNC_FOLDER, 0, JOB_AFTER_URGENT);
    if (!s) return;
    snprintf(s->folder, sizeof s->folder, "%s", name);
    job_push(a, s);
}

static int run_move(Imap *im, Job *j, const char *dest) {
    Account *a = im->a;
    pthread_mutex_lock(&G);
    Folder *f = store_folder(a, j->folder, 0);
    pthread_mutex_unlock(&G);
    if (!f) return 1;
    qsort(j->uids, (size_t)j->nuids, sizeof *j->uids, cmp_u32);
    char *set = malloc((size_t)j->nuids * 12 + 16);
    if (!set) return -1;
    imap_uidset(j->uids, (size_t)j->nuids, set, (size_t)j->nuids * 12 + 16);
    if (select_folder(im, f->name, NULL, 0)) { free(set); return -1; }
    int r;
    if (dest) {
        int lit;
        char *q = imap_quote(dest, im->literalplus, &lit);
        if (!q) { free(set); return -1; }
        if (im->move) r = cmd(im, NULL, NULL, "UID MOVE %s %s", set, q);
        else {
            r = cmd(im, NULL, NULL, "UID COPY %s %s", set, q);
            if (!r) r = cmd(im, NULL, NULL, "UID STORE %s +FLAGS.SILENT (\\Deleted)", set);
            if (!r) r = do_expunge(im, set);
        }
        free(q);
    } else {
        r = cmd(im, NULL, NULL, "UID STORE %s +FLAGS.SILENT (\\Deleted)", set);
        if (!r) r = do_expunge(im, set);
    }
    free(set);
    if (r == 0) {
        pthread_mutex_lock(&G);
        for (int i = 0; i < j->nuids; i++) store_remove(a, f, j->uids[i]);
        store_save(a, f);
        Folder *df = dest ? store_folder(a, dest, 0) : NULL;
        pthread_mutex_unlock(&G);
        job_done(j);                    /* gone for good: nothing for job_free to put back */
        folder_event(a, f, "changed");
        /* the answer first: the person's next click doesn't wait for the other folder to be read again */
        reply_ok(j->req, NULL);
        j->req = 0;
        /* the destination shows what arrived: now when nobody waits, else as its own job right after them */
        if (df && im->depth == 0 && !job_waiting(a, JOB_URGENT)) sync_folder(im, df);
        else if (df) queue_folder_sync(a, df->name);
    }
    return r;
}

/* the Inbox's mail from a blocked sender goes to Junk (maild.h blocked_senders) */

/* Sorting after an Inbox sync, in one order wherever the sync came from (a full sync or IDLE's notice): the person's
 * rules first (their own word wins), then the screener / receipts / blocked list on what the rules left in the Inbox,
 * and automatic replies last, so nothing that was just sent to Trash, Junk or the screener is answered. Each step keeps
 * its own per-account mark, so running them again finds nothing new. */
#define AWAY_MAX 4096
static _Thread_local struct { uint32_t uid; int how; } away[AWAY_MAX];
static _Thread_local int naway;
void away_clear(void) { naway = 0; }
void away_add(uint32_t uid, int how) {
    for (int i = 0; i < naway; i++) if (away[i].uid == uid) { away[i].how |= how; return; }
    if (naway < AWAY_MAX) { away[naway].uid = uid; away[naway].how = how; naway++; }
}
int away_has(uint32_t uid, int how) {
    for (int i = 0; i < naway; i++) if (away[i].uid == uid) return (away[i].how & how) != 0;
    return 0;
}
static void after_inbox_sync(Account *a) {
    away_clear();
    rules_after_sync(a);
    tools_on_inbox(a);
    autoreply_after_sync(a);
    away_clear();
}
static void junk_blocked(Account *a) {
    pthread_mutex_lock(&G);
    Folder *in = store_folder(a, "INBOX", 0), *junk = special_folder(a, "junk");
    uint32_t *uids = NULL;
    int n = 0;
    char to[512] = "";
    if (in && junk && junk != in && blocked_senders.n) {
        snprintf(to, sizeof to, "%s", junk->name);
        uids = malloc(sizeof *uids * (size_t)(in->n ? in->n : 1));
        for (int i = 0; uids && i < in->n; i++)
            if (in->msgs[i].from_email && focus_set_has(&blocked_senders, in->msgs[i].from_email)) uids[n++] = in->msgs[i].uid;
    }
    pthread_mutex_unlock(&G);
    if (!n) { free(uids); return; }
    Job *j = job_new(J_MOVE, 0, 2);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"to\":");
    jb_str(&b, to);
    jb_raw(&b, "}");
    if (!j || b.oom) { free(uids); jb_free(&b); if (j) job_free(j); return; }
    snprintf(j->folder, sizeof j->folder, "INBOX");
    j->uids = uids;
    j->nuids = n;
    j->arg = b.p;
    j->arglen = b.n;
    job_push(a, j);
}

static void run_job(Imap *im, Job *j);

/* Nothing more can be said on this connection: it closed, timed out, or a response could not be read to its end (too
 * big, a read error), after which the bytes that follow are not the answers to what is asked next. */
static int conn_dead(const Imap *im) {
    return !im->c || im->broken || conn_error(im->c)[0];
}

/* Between two batches of a sync, and between two folders: the waiting jobs someone looks at run now, on this same
 * connection (one connection per account: providers count them), and the sync goes on after. The worker's own sync
 * (depth 0) lets through everything from JOB_URGENT up, a folder the person opened included; inside such a job (depth
 * 1) only the ones that sync nothing themselves; deeper, nothing: the nesting ends there. → how many ran. */
static int drain_urgent(Imap *im) {
    if (im->depth >= 2) return 0;
    int ran = 0;
    while (!im->a->stop && !conn_dead(im)) {
        Job *j = job_take_urgent(im->a, im->depth ? JOB_INTERACTIVE : JOB_URGENT, im->depth == 0);
        if (!j) break;
        im->depth++;
        run_job(im, j);
        im->depth--;
        job_free(j);
        ran++;
    }
    return ran;
}

/* The newest bodies of a folder that are not downloaded yet (at most `max`, each under PREFETCH_MAX_BYTES). now 1:
 * fetched here, one by one, letting the urgent jobs through between two; now 0: queued as the lowest jobs. */
#define PREFETCH_FIRST 25                   /* in a full sync, right after the Inbox */
#define PREFETCH_NEW 8                      /* after IDLE said new mail came */
#define PREFETCH_QUEUED 60                  /* after a full sync, as the lowest jobs */
#define PREFETCH_MAX_BYTES (2u << 20)
static void prefetch_newest(Imap *im, Folder *f, int max, int now) {
    Account *a = im->a;
    uint32_t pre[PREFETCH_QUEUED];
    int np = 0;
    char fname[512];
    snprintf(fname, sizeof fname, "%s", f->name);
    if (max > PREFETCH_QUEUED) max = PREFETCH_QUEUED;
    pthread_mutex_lock(&G);
    for (int i = f->n - 1; i >= 0 && np < max; i--)
        if (!f->msgs[i].body && !(f->msgs[i].flags & F_GONE) && f->msgs[i].size < PREFETCH_MAX_BYTES) pre[np++] = f->msgs[i].uid;
    pthread_mutex_unlock(&G);
    for (int i = 0; i < np && !a->stop; i++) {
        if (!now) {
            Job *pj = job_new(J_FETCH_BODY, 0, 0);
            if (pj) { snprintf(pj->folder, sizeof pj->folder, "%s", f->name); pj->uid = pre[i]; job_push(a, pj); }
            continue;
        }
        pthread_mutex_lock(&G);
        if (store_folder(a, fname, 0) != f) { pthread_mutex_unlock(&G); return; }    /* gone with a job run in between */
        Msg *m = store_msg(f, pre[i]);
        int want = m && !m->body && !(m->flags & F_GONE);
        pthread_mutex_unlock(&G);
        if (want && fetch_body(im, f, pre[i], NULL, NULL) == -1) return;       /* the connection: the sync ends by itself */
        drain_urgent(im);
    }
}

static void run_job(Imap *im, Job *j) {
    Account *a = im->a;
    JDoc d;
    int have = j->arg && !json_parse(j->arg, j->arglen, &d, NULL, 0);
    const JVal *args = have ? d.root : NULL;
    int r = 0;
    switch (j->kind) {
    case J_SYNC_ALL: {
        im->full_ok = 0;
        r = sync_folder_list(im);
        if (r < 0) break;
        /* inbox first, then the rest (the "all mail" archive only once the person has opened it: jobq.c sync_all_takes) */
        pthread_mutex_lock(&G);
        FolderList *fl = store_folders(a);
        int n = fl ? fl->n : 0;
        char (*names)[512] = n ? malloc((size_t)n * 512) : NULL;
        int k = 0;
        for (int pass = 0; names && pass < 2; pass++)
            for (int i = 0; i < n; i++) {
                Folder *f = fl->f[i];
                int inbox = !strcmp(f->special, "inbox");
                if ((pass == 0) != inbox || !sync_all_takes(f->special, f->noselect, f->opened)) continue;
                snprintf(names[k++], 512, "%s", f->name);
            }
        pthread_mutex_unlock(&G);
        for (int i = 0; i < k && !a->stop; i++) {
            pthread_mutex_lock(&G);
            Folder *f = store_folder(a, names[i], 0);
            pthread_mutex_unlock(&G);
            if (f && sync_folder(im, f) < 0) { r = -1; break; }
            /* let every urgent job through between folders (and between a folder's batches: sync_folder) */
            drain_urgent(im);
            /* the newest of the Inbox are what the person opens first: their bodies now, before the other folders */
            if (f && !strcmp(f->special, "inbox")) prefetch_newest(im, f, PREFETCH_FIRST, 1);
        }
        free(names);
        if (r >= 0 && !a->stop) {
            im->full_ok = 1;
            a->last_sync = time(NULL);
            a->initial_done = 1;
            /* more of the Inbox's newest bodies, for offline reading and full-text search: queued below everything
             * else, one job each, so anything the person does goes before the next one */
            pthread_mutex_lock(&G);
            Folder *in = store_folder(a, "INBOX", 0);
            pthread_mutex_unlock(&G);
            if (in) prefetch_newest(im, in, PREFETCH_QUEUED, 0);
            junk_blocked(a);
            /* (Mail roadmap stage 6) the person's rules and automatic replies for what just came */
            after_inbox_sync(a);
        }
        break;
    }
    case J_SYNC_FOLDER: {
        pthread_mutex_lock(&G);
        Folder *f = store_folder(a, j->folder, 0);
        pthread_mutex_unlock(&G);
        if (f) r = sync_folder(im, f);
        break;
    }
    case J_FETCH_BODY: {
        pthread_mutex_lock(&G);
        Folder *f = store_folder(a, j->folder, 0);
        Msg *m = f ? store_msg(f, j->uid) : NULL;
        int have_body = m && m->body;
        pthread_mutex_unlock(&G);
        if (!f || !m) { if (j->req) reply_err(j->req, "not-found", ""); break; }
        char *mem = NULL;
        size_t mem_len = 0;
        if (!have_body) r = fetch_body(im, f, j->uid, j->req ? &mem : NULL, &mem_len);
        if (j->req) {
            if (r == 0) msg_open_cached(j->req, a, f, j->uid);
            else if (r == -2 && mem) { msg_open_mem(j->req, a, f, j->uid, mem, mem_len); mem = NULL; }
            else reply_err(j->req, r == -1 ? "offline" : r == -2 ? "store" : "not-found", im->text);
        }
        free(mem);
        if (r > 0 || r == -2) r = 0;            /* not the connection's fault */
        break;
    }
    case J_FLAGS: {
        pthread_mutex_lock(&G);
        Folder *f = store_folder(a, j->folder, 0);
        pthread_mutex_unlock(&G);
        if (!f) { if (j->req) reply_err(j->req, "no-folder", ""); break; }
        char add[512], rem[512];
        qsort(j->uids, (size_t)j->nuids, sizeof *j->uids, cmp_u32);
        char *set = malloc((size_t)j->nuids * 12 + 16);
        if (!set) break;
        imap_uidset(j->uids, (size_t)j->nuids, set, (size_t)j->nuids * 12 + 16);
        r = select_folder(im, f->name, NULL, 0);
        flags_text(json_get(args, "add"), add, sizeof add, im->keywords);
        flags_text(json_get(args, "remove"), rem, sizeof rem, im->keywords);
        if (!r && add[0]) r = cmd(im, NULL, NULL, "UID STORE %s +FLAGS.SILENT (%s)", set, add);
        if (!r && rem[0]) r = cmd(im, NULL, NULL, "UID STORE %s -FLAGS.SILENT (%s)", set, rem);
        free(set);
        if (r > 0) { if (j->req) reply_err(j->req, "server", im->text); r = 0; break; }
        if (!r) { job_done(j); reply_ok(j->req, NULL); }
        break;
    }
    case J_MOVE: {
        const char *to = json_str(args, "to");
        if (!to) { reply_err(j->req, "no-target", ""); break; }
        r = run_move(im, j, to);            /* answers by itself when it is done */
        if (r > 0) { reply_err(j->req, "server", im->text); r = 0; }
        break;
    }
    case J_DELETE: {
        pthread_mutex_lock(&G);
        Folder *f = store_folder(a, j->folder, 0);
        Folder *trash = special_folder(a, "trash");
        char tname[512] = "";
        if (trash && trash != f) snprintf(tname, sizeof tname, "%s", trash->name);
        pthread_mutex_unlock(&G);
        /* an AI agent's delete (lord-server's mark) never removes for good, even if the Trash went away since maild.c
         * judged the request: refused here too (docs/HANDS.md "Final controls") */
        if (json_bool(args, "hands", 0) && (!tname[0] || json_bool(args, "permanent", 0))) { reply_err(j->req, "hands.refused", ""); r = 0; break; }
        r = run_move(im, j, tname[0] && !json_bool(args, "permanent", 0) ? tname : NULL);
        if (r > 0) { reply_err(j->req, "server", im->text); r = 0; }
        break;
    }
    case J_CREATE_FOLDER: {
        char enc[600];
        imap_utf7_encode(j->folder, enc, sizeof enc);
        int lit;
        char *q = imap_quote(enc, im->literalplus, &lit);
        r = q ? cmd(im, NULL, NULL, "CREATE %s", q) : -1;
        if (!r) cmd(im, NULL, NULL, "SUBSCRIBE %s", q);
        free(q);
        if (!r) { sync_folder_list(im); reply_ok(j->req, NULL); }
        else if (r > 0) { reply_err(j->req, "server", im->text); r = 0; }
        break;
    }
    case J_APPEND_DRAFT: {
        /* a draft (from the UI) or a sent copy (from the sender): append the raw message */
        char msgid[300] = "", err[200] = "";
        size_t ml = 0;
        char *msg = NULL;
        const char *target = "drafts";
        if (args && json_get(args, "raw")) { target = json_str(args, "target") ? json_str(args, "target") : "sent"; }
        if (args && json_str(args, "raw")) { msg = strdup(json_str(args, "raw")); ml = msg ? strlen(msg) : 0; }
        else msg = compose_message(a, args, j->fds, j->nfds, &ml, msgid, sizeof msgid, err, sizeof err);
        if (!msg) { reply_err(j->req, "compose", err); break; }
        pthread_mutex_lock(&G);
        Folder *dest = special_folder(a, target);
        char dname[512] = "";
        if (dest) snprintf(dname, sizeof dname, "%s", dest->name);
        pthread_mutex_unlock(&G);
        if (!dname[0]) snprintf(dname, sizeof dname, "%s", !strcmp(target, "drafts") ? "Drafts" : "Sent");
        int lit;
        char *q = imap_quote(dname, im->literalplus, &lit);
        int tag = ++im->tag;
        const char *fl = !strcmp(target, "drafts") ? "(\\Draft \\Seen)" : "(\\Seen)";
        if (im->literalplus) conn_printf(im->c, "A%04d APPEND %s %s {%zu+}\r\n", tag, q ? q : "\"Drafts\"", fl, ml);
        else {
            conn_printf(im->c, "A%04d APPEND %s %s {%zu}\r\n", tag, q ? q : "\"Drafts\"", fl, ml);
            size_t ll;
            char *plus = read_raw(im, &ll);
            int go = plus && plus[0] == '+';
            free(plus);
            if (!go) { free(q); free(msg); r = wait_tag(im, tag, NULL, NULL); reply_err(j->req, "append", im->text); break; }
        }
        conn_write(im->c, msg, ml);
        conn_write(im->c, "\r\n", 2);
        r = wait_tag(im, tag, NULL, NULL);
        free(q);
        free(msg);
        if (r == 0) {
            unsigned long long nu = 0;
            const char *ap = strcasestr(im->code, "APPENDUID");
            if (ap) { unsigned long long v1; if (sscanf(ap, "APPENDUID %llu %llu", &v1, &nu) != 2) nu = 0; }
            /* replace the previous version of a draft */
            double old = json_num(args, "replace", 0);
            if (old >= 1 && old < 4294967296.0) {
                Job tmp = { 0 };
                uint32_t u = (uint32_t)old;
                tmp.uids = &u; tmp.nuids = 1;
                snprintf(tmp.folder, sizeof tmp.folder, "%s", dname);
                run_move(im, &tmp, NULL);
                tmp.uids = NULL;
            }
            pthread_mutex_lock(&G);
            Folder *df = store_folder(a, dname, 0);
            pthread_mutex_unlock(&G);
            if (df) sync_folder(im, df);
            char extra[64];
            snprintf(extra, sizeof extra, ",\"uid\":%llu", nu);
            reply_ok(j->req, extra);
        } else if (r > 0) { reply_err(j->req, "append", im->text); r = 0; }
        break;
    }
    case J_IMPORT: {
        ImpCtx c = { .im = im };
        snprintf(c.folder, sizeof c.folder, "%s", j->folder);
        r = imp_run(a, j, imp_append, &c);
        pthread_mutex_lock(&G);
        Folder *df = store_folder(a, j->folder, 0);
        pthread_mutex_unlock(&G);
        if (r == 0 && df) sync_folder(im, df);
        if (r < 0) r = 0;       /* already answered */
        break;
    }
    case J_EXPORT: {
        /* the folder's messages (or the uids asked), each fetched once if not cached, into the person's file */
        pthread_mutex_lock(&G);
        Folder *f = store_folder(a, j->folder, 0);
        int n = 0;
        uint32_t *uids = NULL;
        if (f && j->nuids) { uids = malloc((size_t)j->nuids * sizeof *uids); if (uids) { memcpy(uids, j->uids, (size_t)j->nuids * sizeof *uids); n = j->nuids; } }
        else if (f && f->n) { uids = malloc((size_t)f->n * sizeof *uids); if (uids) for (int i = 0; i < f->n; i++) uids[n++] = f->msgs[i].uid; }
        pthread_mutex_unlock(&G);
        int eml = args && json_str(args, "format") && !strcmp(json_str(args, "format"), "eml");
        if (!f || j->nfds != 1 || (eml && n != 1)) { free(uids); reply_err(j->req, "bad-request", ""); break; }
        uint64_t done = 0;
        const char *err = NULL;
        for (int i = 0; i < n && !err; i++) {
            pthread_mutex_lock(&G);
            Msg *m = store_msg(f, uids[i]);
            int have_b = m && m->body;
            char from[256] = "";
            int64_t date = m ? m->date : 0;
            if (m && m->from_email) snprintf(from, sizeof from, "%s", m->from_email);
            pthread_mutex_unlock(&G);
            if (!m) continue;
            if (!have_b && fetch_body(im, f, uids[i], NULL, NULL)) continue;
            char rel[800];
            size_t rl;
            store_body_path(a, f, uids[i], rel, sizeof rel);
            char *raw = fs_read(rel, &rl, 64u << 20);
            if (!raw) continue;
            if (imp_export_one(j->fds[0], eml, raw, rl, from, date)) err = "write";
            else done++;
            free(raw);
            if (done % 200 == 0) imp_progress_export(a->id, done, 0, NULL);
        }
        free(uids);
        imp_progress_export(a->id, done, 1, err);
        if (err) reply_err(j->req, "export", err);
        else { char extra[64]; snprintf(extra, sizeof extra, ",\"count\":%llu", (unsigned long long)done); reply_ok(j->req, extra); }
        break;
    }
    default: break;
    }
    if (r < 0 && j->req && j->kind != J_FETCH_BODY) reply_err(j->req, "offline", im->c ? conn_error(im->c) : "connection lost");
    if (have) json_free(&d);
}

/* ---- the worker ---- */

static int idle_wait(Imap *im, int *need_sync) {
    Account *a = im->a;
    *need_sync = 0;
    if (strcmp(im->selected, "INBOX") && select_folder(im, "INBOX", NULL, 0)) return -1;
    if (!im->idle) {
        /* no IDLE: the account rests all the same (it is not "syncing" between two polls) */
        acct_status(a, "idle", "");
        int w = conn_wait(im->c, a->wake, 5 * 60 * 1000);
        if (w < 0) return -1;
        if (w == 1) { size_t l; char *x = read_raw(im, &l); if (!x) return -1; free(x); }
        *need_sync = w != 2;
        return 0;
    }
    int tag = ++im->tag;
    char want[16];
    snprintf(want, sizeof want, "A%04d ", tag);
    if (conn_printf(im->c, "A%04d IDLE\r\n", tag)) return -1;
    size_t len;
    /* "+" starts the IDLE. A server may say what changed in the mailbox first ("* 42 EXISTS"): that is not a refusal
     * (waiting for a tagged answer then would hang until the timeout and drop the connection). The tagged answer is. */
    for (;;) {
        char *x = read_raw(im, &len);
        if (!x) return -1;
        int plus = x[0] == '+', refused = !strncmp(x, want, strlen(want));
        if (!plus && !refused && (strcasestr(x, "EXISTS") || strcasestr(x, "EXPUNGE"))) *need_sync = 1;
        free(x);
        if (plus) break;
        if (refused) {
            /* no IDLE after all: poll from now on, instead of asking again at once, for ever */
            im->idle = 0;
            return 0;
        }
    }
    acct_status(a, "idle", "");
    if (*need_sync) {                   /* told before the "+": out again, the inbox is read now */
        if (conn_write(im->c, "DONE\r\n", 6)) return -1;
        return wait_tag(im, tag, NULL, NULL) < 0 ? -1 : 0;
    }
    for (;;) {
        int w = conn_wait(im->c, a->wake, 25 * 60 * 1000);
        if (w < 0) return -1;
        if (w == 1) {
            char *x = read_raw(im, &len);
            if (!x) return -1;
            if (strcasestr(x, "EXISTS") || strcasestr(x, "EXPUNGE") || strcasestr(x, "FETCH")) *need_sync = 1;
            int bye = !strncasecmp(x, "* BYE", 5);
            free(x);
            if (bye) return -1;
            if (!*need_sync) continue;
        }
        break;          /* new mail, a job, or the 25-minute refresh */
    }
    if (conn_write(im->c, "DONE\r\n", 6)) return -1;
    return wait_tag(im, tag, NULL, NULL) < 0 ? -1 : 0;
}

void *mail_worker(void *arg) {
    Account *a = arg;
    Imap im;
    memset(&im, 0, sizeof im);
    im.a = a;
    int backoff = 5;
    Job *first = job_new(J_SYNC_ALL, 0, 1);
    if (first) job_push(a, first);
    time_t last_full = time(NULL);
    /* full_pending: a full sync was started and has not ended well yet (the connection went half way): it starts again
     * with the next connection, instead of leaving the folders it had not reached for the next 15-minute round.
     * rested: this connection came to rest once (IDLE, or the poll without it); unsettled: how many connections in a
     * row ended before that, which sets the wait before the next one (jobq.c reconnect_wait). */
    int full_pending = 1, rested = 0, unsettled = 0;
    time_t connected_at = 0;            /* a connection that worked for two minutes was not a quick failure either */
#define DROPPED() (unsettled = rested || time(NULL) - connected_at >= 120 ? 0 : unsettled + 1)
    while (!a->stop) {
        if (!im.c) {
            char err[200];
            if (unsettled) {
                /* dropped before the work was done, again: not "syncing" while nothing is tried */
                acct_status(a, "offline", "connection lost");
                struct pollfd p = { a->wake, POLLIN, 0 };
                poll(&p, 1, reconnect_wait(unsettled) * 1000);
                if (a->stop) break;
            }
            acct_status(a, "connecting", "");
            int r = imap_open(&im, err, sizeof err);
            if (r) {
                unsettled = 0;          /* not connected at all: this path has its own wait (backoff) */
                acct_status(a, r == -2 ? "auth" : r == -3 ? "cert" : r == -4 ? "connecting" : "offline", err);
                /* fail the queued requests that need the server, keep the rest */
                Job *j;
                while ((j = job_pop(a))) { if (j->req) { if (j->kind == J_FETCH_BODY) reply_err(j->req, "offline", err); else reply_err(j->req, r == -2 ? "auth" : "offline", err); } job_free(j); }
                struct pollfd p = { a->wake, POLLIN, 0 };
                poll(&p, 1, r == -2 || r == -3 || r == -4 ? -1 : backoff * 1000);   /* auth/cert/keyring: until something changes */
                uint64_t v;
                if (read(a->wake, &v, sizeof v) < 0) { /* timeout */ }
                if (r == -1 && backoff < 300) backoff *= 2;
                /* offline: try again after the back-off; no password or a bad certificate: wait
                 * until the user does something (a new password or config wakes us up) */
                if (r == -1 && !a->jobs) { Job *s = job_new(J_SYNC_ALL, 0, 1); if (s) { pthread_mutex_lock(&a->qmu); s->next = a->jobs; a->jobs = s; pthread_mutex_unlock(&a->qmu); } }
                continue;
            }
            backoff = 5;
            rested = 0;
            connected_at = time(NULL);
            acct_status(a, "sync", "");
            /* the full sync the last connection did not finish */
            if (full_pending) {
                pthread_mutex_lock(&a->qmu);
                int queued = 0;
                for (Job *q = a->jobs; q && !queued; q = q->next) queued = q->kind == J_SYNC_ALL;
                pthread_mutex_unlock(&a->qmu);
                Job *s = queued ? NULL : job_new(J_SYNC_ALL, 0, 1);
                if (s) job_push(a, s);
            }
        }
        uint64_t v;
        if (read(a->wake, &v, sizeof v) < 0) { /* nothing signalled */ }
        Job *j = job_pop(a);
        if (j) {
            int full = j->kind == J_SYNC_ALL;
            if (full) { acct_status(a, "sync", ""); full_pending = 1; last_full = time(NULL); }
            run_job(&im, j);
            job_free(j);
            if (full && im.full_ok) full_pending = 0;
            if (full) last_full = time(NULL);
            if (conn_dead(&im)) {
                if (im.c) conn_close(im.c);
                im.c = NULL;
                DROPPED();
                acct_status(a, "offline", "connection lost");
            }
            continue;
        }
        if (time(NULL) - last_full > 15 * 60) { Job *s = job_new(J_SYNC_ALL, 0, 1); if (s) job_push(a, s); last_full = time(NULL); continue; }
        int need_sync;
        if (idle_wait(&im, &need_sync)) { conn_close(im.c); im.c = NULL; DROPPED(); continue; }
        rested = 1;
        unsettled = 0;
        if (need_sync) {
            pthread_mutex_lock(&G);
            Folder *in = store_folder(a, "INBOX", 0);
            pthread_mutex_unlock(&G);
            if (in && sync_folder(&im, in) < 0) { conn_close(im.c); im.c = NULL; }
            else if (in) {
                after_inbox_sync(a);
                /* what just arrived is what gets opened next: its body now, so the click finds it here */
                pthread_mutex_lock(&G);
                in = store_folder(a, "INBOX", 0);
                pthread_mutex_unlock(&G);
                if (in) prefetch_newest(&im, in, PREFETCH_NEW, 1);
            }
        }
    }
#undef DROPPED
    if (im.c) imap_close(&im);
    return NULL;
}

int imap_append_sent(Account *a, const char *msg, size_t len) {
    /* the sender hands the copy to the account's worker */
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"raw\":");
    jb_strn(&b, msg, len);
    jb_raw(&b, ",\"target\":\"sent\"}");
    if (b.oom) { jb_free(&b); return -1; }
    Job *j = job_new(J_APPEND_DRAFT, 0, 6);
    if (!j) { jb_free(&b); return -1; }
    j->arg = b.p;
    j->arglen = b.n;
    job_push(a, j);
    return 0;
}
