/* webpw.c — see webpw.h. */
#include "webpw.h"
#include "wpgate.h"
#include "wpmany.h"
#include "wppeer.h"
#include "wpwire.h"
#include "../sec/json.h"
#include "../vault/vclient.h"
#include "../vault/vplace.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define READ_S   10.0                       /* to send its question */
#define VAULT_S  25.0                       /* lord-vault's answer (a large vault being written) */
#define OTHER_S  2.5                        /* that of another vault, when the first has answered: then it goes without it */
#define PERSON_S 170.0                      /* the person's */
#define SOON_S   0.5                        /* a press this soon was for what was there before */

enum { FREE = 0, READING, VAULT, SHEET, UNLOCKING };
/* what lord-vault was asked for: the first five of the first vault alone (docs/PASSWORDS-BROWSER.md "Several vaults") */
enum { A_HELLO = 1, A_UNLOCK, A_PAIR, A_KEY, A_MAKE, A_REFUSED, A_SITE, A_LOGINS, A_CHECK, A_OFFER, A_LOOK, A_ALLOW, A_FILL, A_SAVE, A_COPY, A_NEVER, A_LOCK };
/* in which turn a question is: one of the first vault's; is the browser linked there; which of the others it may use; the question */
enum { S_FIRST = 1, S_LINK, S_WHICH, S_ASK };
enum { Q_PAIR = 1, Q_PICK, Q_SAVE };

typedef struct {
    int fd, st, ask, step;
    double until, end;                      /* end: the last moment to have unlocked it */
    double late;                            /* when it goes on without the others' answers; 0: no others */
    const char *browser;
    WpReq *r;
    char br[17];                            /* the browser's number in the first vault */
    int apart;                              /* and that vault isn't for it */
    unsigned with[WV_WITH];                 /* the others that are: the first vault says it. What another one says of itself isn't enough */
    int nw;
    WvPart part[WV_MAX];                    /* who was asked in this turn, and their answers */
    int vid[WV_MAX], np;
    int one, lost;                          /* it is about an item, or a vault: only that one is asked. lost: not one we gave */
    unsigned to, gen;
    char eid[33], more[96];                 /* the item in it, and the rest of the question */
} Peer;

static int lfd = -1;
static WebpwHooks H;
static Peer peers[WEBPW_PEERS];
static WpGate G;
static WvMem M;
static struct {
    unsigned n;
    int kind;                               /* Q_*, 0 none */
    int empty;                              /* nothing to say yes to: closing it isn't saying no */
    Peer *p;                                /* whose question it is (none in Q_PAIR: it was answered) */
    double since, look;
    int vid;
    char *json;
    WvPart v[WV_MAX];                       /* the vaults it was asked to (no text), */
    int nv;
    unsigned seen;                          /* and those with something of theirs on it */
} Q;

/* what a vault hasn't answered yet, of browsers that left too: they can't fill the list the rest of lord-server uses, nor one
 * vault that of another */
#define PENDING 16
static struct { int id; unsigned no; } pend[PENDING * WV_MAX];
static int npend;
static int vault_ask(unsigned no, const char *json, size_t n, int *fd) {
    int k = 0;
    for (int i = 0; i < npend; i++) k += pend[i].no == no;
    if (k >= PENDING || npend >= PENDING * WV_MAX) { if (fd) close(*fd); return -1; }
    int id = no ? vc_request_own_of(no, json, n, fd, fd ? 1 : 0) : vc_request_own(json, n, fd, fd ? 1 : 0);
    if (id > 0) { pend[npend].id = id; pend[npend++].no = no; }
    return id;
}
static int answered(int id) {
    for (int i = 0; i < npend; i++) if (pend[i].id == id) { pend[i] = pend[--npend]; return 1; }
    return 0;
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

static void tell(void) { if (H.event) H.event("{\"ev\":\"sheet\"}"); }

static void close_sheet(void) {
    if (!Q.kind) return;
    if (Q.kind == Q_PAIR) wg_unpair(&G);
    if (Q.json) { explicit_bzero(Q.json, strlen(Q.json)); free(Q.json); }
    Q.json = NULL;
    Q.kind = Q.vid = Q.nv = 0;
    Q.p = NULL;
    tell();
}

static void open_sheet(int kind, Peer *p, char *json, int empty) {
    Q.kind = kind;
    Q.p = p;
    Q.json = json;
    Q.empty = empty;
    Q.since = Q.look = now_s();
    if (p) { p->st = SHEET; p->until = Q.since + PERSON_S; }
    tell();
}

static void unpart(Peer *p) {
    for (int i = 0; i < p->np; i++) if (p->part[i].rep) { explicit_bzero(p->part[i].rep, p->part[i].len); free(p->part[i].rep); }
    memset(p->part, 0, sizeof p->part);
    memset(p->vid, 0, sizeof p->vid);
    p->np = 0;
    p->late = 0;
}

/* it waits for another vault to give a login, and that vault isn't open any more as it was */
static int left_alone(const Peer *p) { return p->st == VAULT && p->step == S_ASK && p->one && p->to && (p->ask == A_FILL || p->ask == A_COPY) && vc_vault_open(p->to) != p->gen; }

static void drop(Peer *p) {
    if (Q.p == p) close_sheet();
    unpart(p);
    /* another vault's lord-vault had this same connection to write one login in: from here on it can't, whatever it does with it */
    if (p->fd >= 0 && p->ask == A_FILL && p->to) shutdown(p->fd, SHUT_RDWR);
    if (p->fd >= 0) close(p->fd);
    if (p->r) { wp_wipe(p->r); free(p->r); }
    memset(p, 0, sizeof *p);
    p->fd = -1;
}

static void say(Peer *p, const char *json, size_t n) {
    /* one message in an empty socket: it fits, or nobody is there */
    ssize_t r = n && n <= WP_ANSWER ? send(p->fd, json, n, MSG_NOSIGNAL | MSG_DONTWAIT) : -1;
    (void)r;
    drop(p);
}
static void fail(Peer *p, const char *code) {
    char b[80];
    int n = snprintf(b, sizeof b, "{\"error\":\"%s\"}", code);
    say(p, b, (size_t)n);
}

/* one vault asked. The first gets the browser's key; another one is told which browser it is by its number, and never the key */
static int put_part(Peer *p, unsigned no, unsigned gen, const char *verb, const char *with, const char *more, int *fd) {
    char b[WP_MAX], t[128], w[12];
    int i = p->np++;
    snprintf(t, sizeof t, no ? "%s,\"b\":\"%s\"" : "%s", more, p->br);
    snprintf(w, sizeof w, no ? "%.0s%s" : "%s%s", p->ask == A_UNLOCK || p->ask == A_PAIR || p->ask == A_KEY ? "" : "k", with);
    size_t n = wp_vault(p->r, verb, w, t, b, sizeof b);
    p->part[i] = (WvPart){ .no = no, .gen = gen };
    p->vid[i] = n ? vault_ask(no, b, n, fd) : -1;
    if (!n && fd) close(*fd);
    explicit_bzero(b, sizeof b);
    if (p->vid[i] > 0) return 0;
    p->vid[i] = 0;
    return -1;
}
static void turn(Peer *p, int step) { unpart(p); p->st = VAULT; p->step = step; p->until = now_s() + VAULT_S; }

/* the first vault, and only it */
static void ask(Peer *p, int what, const char *verb, const char *more) {
    p->ask = what;
    turn(p, S_FIRST);
    if (put_part(p, 0, 0, verb, "", more, NULL)) fail(p, "failed");
}
/* the vaults this browser may use, or the one that has the item. First of all, is it linked and is the first vault open: a browser
 * taken off the list is off for them all at once, those that are locked included */
static void ask_all(Peer *p, int what) {
    p->ask = what;
    turn(p, S_LINK);
    if (put_part(p, 0, 0, "web-hello", "", "", NULL)) fail(p, "failed");
}
static void ask_item(Peer *p, int what, const char *tok, const char *more) {
    p->one = 1;
    p->lost = wv_item(&M, tok, &p->to, &p->gen, p->eid);
    char eid[33];
    memcpy(eid, p->eid, 33);
    eid[32] = 0;
    snprintf(p->more, sizeof p->more, ",\"id\":\"%s\"%s", eid, more);
    ask_all(p, what);
}

static int agent(void) { return !H.agent || H.agent(); }
/* refused for an agent's input. If the person has just pressed something it may have been for this, so LordOS tells them why nothing
 * came of it, each time: an agent that goes on and on is seen. The browser asks "check" by itself: nobody waits for that one */
static void agents(Peer *p) {
    char b[80];
    snprintf(b, sizeof b, "{\"ev\":\"agent\",\"browser\":\"%s\"}", p->browser);
    if (p->r->op != WP_CHECK && H.pressed && H.pressed() && H.event) H.event(b);
    fail(p, "refused");
}

/* the vaults' names as LordOS's list has them, never as a vault says: ,"vaults":[…] of those in v; "" when there is only one.
 * where: the file, to tell apart two of the same name */
static void faces(const WvPart *v, int n, char *out, size_t cap) {
    char *j = vc_vaults_json();
    JDoc d;
    size_t o = 0;
    out[0] = 0;
    if (j && !json_parse(j, strlen(j), &d, NULL, 0)) {
        const JVal *l = json_get(d.root, "vaults");
        for (int i = 0; l && l->type == J_ARR && l->len > 1 && i < n; i++) for (const JVal *e = l->kid; e; e = e->next) {
            char t[200], c[24], k[32], w[300], q[4][1210];
            if ((unsigned)json_num(e, "no", 99) != v[i].no) continue;
            wv_text(json_str(e, "title"), t, sizeof t);
            wv_text(json_str(e, "color"), c, sizeof c);
            wv_text(json_str(e, "icon"), k, sizeof k);
            wv_text(json_str(e, "file"), w, sizeof w);
            json_quote(q[0], sizeof q[0], t);
            json_quote(q[1], sizeof q[1], c);
            json_quote(q[2], sizeof q[2], k);
            json_quote(q[3], sizeof q[3], w);
            int z = snprintf(out + o, cap - o, "%s{\"no\":%u,\"title\":%s,\"color\":%s,\"icon\":%s,\"where\":%s}", o ? "," : ",\"vaults\":[", v[i].no, q[0], q[1], q[2], q[3]);
            if (z > 0 && (size_t)z + 2 < cap - o) o += (size_t)z; else out[o] = 0;
            break;
        }
        json_free(&d);
        if (o) snprintf(out + o, cap - o, "]");
    }
    free(j);
}
static const WvPart FIRST = { 0, 0, NULL, 0 };

/* the first look found it locked: Passwords' own window, once */
static void open_window(const Peer *p) {
    static char more[8192], b[WP_MAX];
    if (!H.event) return;
    int n = snprintf(more, sizeof more, ",\"ev\":\"open\",\"browser\":\"%s\"", p->browser);
    faces(&FIRST, 1, more + n, sizeof more - (size_t)n);
    if (wp_vault(p->r, "open", p->r->origin[0] ? "o" : "", more, b, sizeof b)) H.event(b);
}

static void on_question(Peer *p) {
    double now = now_s();
    const WpReq *r = p->r;
    if (strcmp(r->vault, "main")) { fail(p, "no-vault"); return; }
    /* an agent's click in the page or in the extension's menu gets nothing that is the person's to give, nor when the
     * person has pressed something else before the browser asked */
    if (r->op != WP_HELLO && r->op != WP_SITE && r->op != WP_LOGINS && (agent() || !H.lately || H.lately())) { agents(p); return; }
    if ((r->op == WP_PAIR || r->op == WP_PICK || r->op == WP_SAVE) && Q.kind) { fail(p, "busy"); return; }
    switch (r->op) {
    case WP_HELLO:  ask(p, A_HELLO, "web-hello", ""); break;
    case WP_UNLOCK: p->end = 0; ask(p, A_UNLOCK, "web-hello", ""); break;
    case WP_PAIR:   ask(p, A_PAIR, "web-hello", ""); break;
    case WP_CODE: {
        int k = wg_code(&G, now, r->pair, r->code);
        if (k == 1) {
            char more[64];
            snprintf(more, sizeof more, ",\"name\":\"%s\"", p->browser);
            if (Q.kind == Q_PAIR) close_sheet();
            ask(p, A_KEY, "web-pair", more);
        } else {
            if (k < 0 && Q.kind == Q_PAIR && !wg_live(&G, now)) close_sheet();
            fail(p, k ? "cancelled" : "wrong-code");
        }
        break;
    }
    case WP_SITE:   ask_all(p, A_SITE); break;
    case WP_LOGINS: ask_all(p, A_LOGINS); break;
    case WP_CHECK:  ask_all(p, A_CHECK); break;
    case WP_NEVER:  ask_all(p, A_NEVER); break;
    case WP_MAKE:   ask(p, A_MAKE, "web-make", ""); break;
    case WP_PICK:   ask_all(p, A_OFFER); break;
    case WP_SAVE:   ask_all(p, A_LOOK); break;
    case WP_FILL:   ask_item(p, A_FILL, r->id, ""); break;
    case WP_COPY:
        if (!wg_take(&G, WG_COPY, now)) fail(p, "too-many"); else ask_item(p, A_COPY, r->id, "");
        break;
    case WP_LOCK:
        if (!wg_take(&G, WG_LOCK, now)) fail(p, "too-many"); else ask_all(p, A_LOCK);
        break;
    case WP_OPEN:
        if (!wg_take(&G, WG_OPEN, now)) { fail(p, "too-many"); break; }
        if (H.event) H.event("{\"ev\":\"open\"}");
        say(p, "{}", 2);
        break;
    default: fail(p, "bad-request");
    }
}

/* the prompt's JSON: its head, the peer's own members (with), and the rest (more: ",…"). malloc'd */
static char *sheet_json(const char *kind, const Peer *p, const char *with, const char *more) {
    char head[128];
    size_t ml = strlen(more), cap = WP_MAX + ml + 1;
    char *j = malloc(cap);
    snprintf(head, sizeof head, ",\"n\":%u,\"kind\":\"%s\",\"browser\":\"%s\"", ++Q.n, kind, p->browser);
    size_t n = j ? wp_vault(p->r, "sheet", with, head, j, WP_MAX) : 0;
    if (!n) { free(j); return NULL; }
    memcpy(j + n - 1, more, ml);                            /* over its brace */
    memcpy(j + n - 1 + ml, "}", 2);
    return j;
}

/* the vault's {"password":…,"seconds":…} to the clipboard */
static int copied(const char *a) {
    static char t[8193];
    int secs;
    long n = H.copy ? wp_copy(a, t, sizeof t, &secs) : -1;
    if (n > 0) H.copy(t, (size_t)n, secs);
    explicit_bzero(t, sizeof t);
    return n > 0 ? 0 : -1;
}

/* what an error of another vault's is to the browser: of that vault it knows nothing */
static const char *told(const Peer *p) {
    const char *e = wv_error(&p->part[0]);
    return p->part[0].no && (!strcmp(e, "locked") || !strcmp(e, "off") || !strcmp(e, "pair")) ? "ask" : e;
}

static void question(Peer *p) {
    static char b[WV_MAX * 40000], f[16384];
    int save = p->ask == A_LOOK, empty = 1;
    unsigned seen = 0;
    if (Q.kind) { fail(p, "busy"); return; }
    if (save && !p->np) { fail(p, "off"); return; }         /* no vault to keep it in */
    if (!wg_take(&G, WG_PROMPT, now_s())) { fail(p, "too-many"); return; }
    b[0] = ',';
    size_t n = save ? wv_look(&M, p->part, p->np, b + 1, sizeof b - 1, &empty, &seen) : wv_offer(&M, p->part, p->np, !strcmp(p->r->what, "code"), b + 1, sizeof b - 1, &empty, &seen);
    faces(p->part, p->np, f, sizeof f);
    if (n && n + 1 + strlen(f) < sizeof b) strcpy(b + 1 + n, f); else n = 0;
    char *j = n ? sheet_json(save ? "save" : "pick", p, save ? "ou" : "ow", b) : NULL;
    if (!j) { fail(p, "failed"); return; }
    int nv = p->np;
    for (int i = 0; i < nv; i++) Q.v[i] = (WvPart){ .no = p->part[i].no, .gen = p->part[i].gen };
    unpart(p);
    open_sheet(save ? Q_SAVE : Q_PICK, p, j, empty);
    Q.nv = nv;
    Q.seen = seen;
}

/* everything that was asked in the last turn is here */
static void finish(Peer *p) {
    static char out[WP_ANSWER];
    const char *o = p->r->origin;
    int what = p->ask;
    if (p->np && !p->part[0].no && !wv_ok(&p->part[0])) { fail(p, wv_error(&p->part[0])); return; }
    if (p->one && !wv_ok(&p->part[0])) { fail(p, told(p)); return; }
    switch (what) {
    case A_SITE:   say(p, out, wv_site(&M, p->part, p->np, p->br, o, out, sizeof out)); break;
    case A_LOGINS: say(p, out, wv_logins(&M, p->part, p->np, p->br, o, out, sizeof out)); break;
    case A_CHECK:  say(p, out, wv_check(&M, p->part, p->np, p->br, o, out, sizeof out)); break;
    case A_OFFER: case A_LOOK: question(p); break;
    case A_ALLOW: {
        size_t n = wv_one(&M, &p->part[0], p->eid, out, sizeof out);
        if (!n) { fail(p, "failed"); break; }
        wv_yes(&M, p->br, p->to, p->gen, p->eid, o);
        say(p, out, n);
        break;
    }
    case A_SAVE:
        if (!p->eid[0] && !wv_id(&p->part[0], p->eid)) wv_yes(&M, p->br, p->to, p->gen, p->eid, o);      /* (a new one is allowed there: webfill.c op_save) */
        say(p, "{\"saved\":true}", 14);
        break;
    case A_FILL: drop(p); break;                /* lord-vault answered the browser */
    case A_COPY: {
        char err[48];
        const char *a = wp_answer(p->part[0].rep, p->part[0].len, err, sizeof err);
        if (!a || copied(a)) fail(p, "failed"); else say(p, "{}", 2);
        break;
    }
    case A_NEVER: if (p->end < 0) { fail(p, "cancelled"); break; }
    /* fall through */
    default: say(p, "{}", 2);                   /* A_LOCK */
    }
}

static int ticked(const Peer *p, unsigned no) { for (int i = 0; i < p->nw; i++) if (p->with[i] == no) return 1; return 0; }

/* the question itself, to the vaults this browser may use (what is left of the turn before) */
static void ask_these(Peer *p) {
    static const struct { const char *verb, *with; } q[] = {
        [A_SITE] = { "web-site", "o" }, [A_LOGINS] = { "web-logins", "o" }, [A_CHECK] = { "web-check", "oup" }, [A_OFFER] = { "web-offer", "o" }, [A_LOOK] = { "web-look", "oup" },
        [A_ALLOW] = { "web-allow", "o" }, [A_FILL] = { "web-fill", "ouhw" }, [A_SAVE] = { "web-save", "oup" }, [A_COPY] = { "web-copy", "ouh" }, [A_NEVER] = { "web-never", "on" }, [A_LOCK] = { "web-lock", "" } };
    WvPart v[WV_MAX];
    int n = 0;
    if (p->one) {
        /* of another vault, only while it is as it was when its number was given, and once the person has said yes */
        if (p->lost || (!p->to && p->apart) || (p->to && (!ticked(p, p->to) || vc_vault_open(p->to) != p->gen)) ||
            ((p->ask == A_FILL || p->ask == A_COPY) && !wv_said(&M, p->br, p->to, p->gen, p->eid, p->r->origin))) { fail(p, "ask"); return; }
        v[n++] = (WvPart){ .no = p->to, .gen = p->gen };
    } else {
        if (!p->apart) v[n++] = FIRST;
        for (int i = 0; p->step == S_WHICH && i < p->np; i++) {
            char id[17];
            int apart;
            if (wv_hello(&p->part[i], id, &apart) == 'r' && n < WV_MAX) v[n++] = (WvPart){ .no = p->part[i].no, .gen = p->part[i].gen };
        }
    }
    turn(p, S_ASK);
    for (int i = 0; i < n; i++) {
        int d = -1;
        if (p->ask == A_FILL && (d = fcntl(p->fd, F_DUPFD_CLOEXEC, 3)) < 0) { fail(p, "failed"); return; }
        if (put_part(p, v[i].no, v[i].gen, q[p->ask].verb, q[p->ask].with, p->more, d >= 0 ? &d : NULL) && (!v[i].no || p->one)) { fail(p, "failed"); return; }
        if (v[i].no && !p->one) p->late = now_s() + OTHER_S;
    }
}

/* the first vault's own answer */
static void first(Peer *p) {
    double now = now_s();
    char id[17], err[48];
    int what = p->ask, apart, st = wv_hello(&p->part[0], id, &apart);
    int locked = st == 'l', none = st == 'n';
    switch (what) {
    case A_HELLO: {
        char b[40];
        if (!st) { fail(p, wv_error(&p->part[0])); break; }
        int n = snprintf(b, sizeof b, "{\"state\":\"%s\"}", st == 'r' ? "ready" : locked ? "locked" : none ? "none" : st == 'f' ? "off" : "pair");
        say(p, b, (size_t)n);
        break;
    }
    case A_UNLOCK:
        if (!st) { fail(p, wv_error(&p->part[0])); break; }
        if (!locked) { say(p, none ? "{\"state\":\"none\"}" : "{\"state\":\"open\"}", 16); break; }
        if (agent()) { fail(p, "refused"); break; }
        if (!p->end) {
            if (!wg_take(&G, WG_UNLOCK, now)) { fail(p, "too-many"); break; }
            open_window(p);
            p->end = now + PERSON_S;
        }
        if (now > p->end) { fail(p, "cancelled"); break; }
        unpart(p);
        p->st = UNLOCKING;                      /* asked again in a second */
        p->until = now + 1;
        break;
    case A_PAIR: {
        uint8_t rnd[24];
        static char more[8192];
        char b[64];
        if (!st) { fail(p, wv_error(&p->part[0])); break; }
        if (locked || none) { fail(p, none ? "none" : "locked"); break; }
        if (agent()) { fail(p, "refused"); break; }
        if (Q.kind) { fail(p, "busy"); break; }
        if (getrandom(rnd, sizeof rnd, 0) != sizeof rnd || wg_pair(&G, now, rnd)) { fail(p, "too-many"); break; }
        explicit_bzero(rnd, sizeof rnd);
        int n = snprintf(more, sizeof more, ",\"code\":\"%s\",\"seconds\":%d", G.code, (int)WG_CODE_S);
        faces(&FIRST, 1, more + n, sizeof more - (size_t)n);
        char *j = sheet_json("pair", p, "", more);
        explicit_bzero(more, sizeof more);
        if (!j) { wg_unpair(&G); fail(p, "failed"); break; }
        n = snprintf(b, sizeof b, "{\"pair\":\"%s\"}", G.pair);
        open_sheet(Q_PAIR, NULL, j, 0);
        say(p, b, (size_t)n);
        break;
    }
    case A_REFUSED: fail(p, "cancelled"); break;
    default: {                                  /* A_KEY, A_MAKE */
        const char *a = wp_answer(p->part[0].rep, p->part[0].len, err, sizeof err);
        if (!a) fail(p, err); else say(p, a, strlen(a));
    }
    }
}

static void go_on(Peer *p) {
    if (p->step == S_FIRST) { first(p); return; }
    /* asked by the person, and the answer comes after an agent took the input: not to them any more */
    if (p->step == S_ASK) { if ((p->ask == A_OFFER || p->ask == A_LOOK || p->ask == A_COPY) && agent()) fail(p, "refused"); else finish(p); return; }
    if (p->step == S_WHICH) { ask_these(p); return; }
    int st = wv_hello(&p->part[0], p->br, &p->apart);
    if (st != 'r' || !p->br[0]) { fail(p, st == 'l' || st == 'n' ? "locked" : st == 'f' ? "off" : st == 'p' ? "pair" : wv_error(&p->part[0])); return; }
    unsigned no[WV_MAX], gen[WV_MAX];
    char mark[WV_WITH][33], there[WV_WITH][33];
    unsigned of[WV_WITH];
    int marks = wv_with(&p->part[0], mark), all = vplace_marks(of, there, WV_WITH), known = 0;
    p->nw = 0;
    for (int i = 0; i < marks; i++) for (int m = 0; m < all; m++) if (!strcmp(mark[i], there[m])) { known++; if (p->nw < WV_WITH) p->with[p->nw++] = of[m]; }
    if (known < marks) vc_ticks();              /* of a vault that isn't in the list any more: it is forgotten */
    int n = p->one ? 0 : vc_open_others(no, gen, WV_MAX - 1), sent = 0, k = 0;
    for (int i = 0; i < n; i++) if (ticked(p, no[i])) { no[k] = no[i]; gen[k++] = gen[i]; }
    if ((n = k)) {
        turn(p, S_WHICH);
        for (int i = 0; i < n; i++) sent += !put_part(p, no[i], gen[i], "web-hello", "", "", NULL);
        p->late = now_s() + OTHER_S;
        if (sent) return;
    }
    ask_these(p);
    if (p->st == VAULT && p->step == S_ASK && !p->np) go_on(p);      /* nobody to ask */
}
static int waits(const Peer *p, int first_only) { for (int i = 0; i < p->np; i++) if (p->vid[i] && (!first_only || !p->part[i].no || p->one)) return 1; return 0; }

int webpw_reply(uint32_t id, char *rep, size_t len) {
    if (!answered((int)id)) return 0;
    if (Q.vid && Q.vid == (int)id) {            /* is the vault still open, while something of it is on the screen */
        WvPart q = { .rep = rep, .len = len };
        char b[17];
        int apart;
        Q.vid = 0;
        if (Q.kind && wv_hello(&q, b, &apart) != 'p') { if (Q.p) fail(Q.p, "locked"); else close_sheet(); }
        return 1;
    }
    for (int i = 0; i < WEBPW_PEERS; i++) {
        Peer *p = &peers[i];
        for (int k = 0; p->st == VAULT && k < p->np; k++) {
            if (p->vid[k] != (int)id) continue;
            p->vid[k] = 0;
            /* one that was locked, or isn't there any more, said nothing */
            int gone = p->part[k].no && vc_vault_open(p->part[k].no) != p->part[k].gen;
            char *c = !gone && len <= WV_LONG ? malloc(len + 1) : NULL;
            if (c) { memcpy(c, rep, len); c[len] = 0; p->part[k].rep = c; p->part[k].len = len; }
            if (!waits(p, 0)) go_on(p);
            return 1;
        }
    }
    return 1;                                   /* the browser that asked has gone, or it went on without it */
}

const char *webpw_sheet(void) { return Q.kind && Q.json ? Q.json : ""; }

static int hex32(const char *s) { return strlen(s) == 32 && strspn(s, "0123456789abcdef") == 32; }
/* the vaults of the question that are still open as they were: all of those with something on it (no: that one) */
static int still(int no) {
    int had = 0;
    for (int i = 0; i < Q.nv; i++) {
        int open = !Q.v[i].no || vc_vault_open(Q.v[i].no) == Q.v[i].gen;
        if (no < 0 && !open && (Q.seen & 1u << i || Q.kind == Q_SAVE)) return 0;
        had |= open && (int)Q.v[i].no == no;
    }
    return no < 0 || had;
}

int webpw_answer(unsigned n, const char *what, const char *id, const char *rev, int always, int vault) {
    if (!Q.kind || n != Q.n || now_s() - Q.since < SOON_S || agent()) return -1;
    Peer *p = Q.p;
    int kind = Q.kind, empty = Q.empty, ch = 0;
    unsigned gen = 0;
    char more[64] = "";
    if (!strcmp(what, "cancel")) ch = 'c';
    else if (kind == Q_PICK && !strcmp(what, "pick") && hex32(id)) ch = 'p';
    else if (kind == Q_SAVE && !strcmp(what, "save") && !empty && ((!id[0] && !rev[0] && vault >= 0 && still(vault)) || (hex32(id) && hex32(rev)))) ch = 's';
    else if (kind == Q_SAVE && !strcmp(what, "never")) ch = 'n';
    if (!ch) return -1;
    for (int i = 0; i < Q.nv; i++) if ((int)Q.v[i].no == vault) gen = Q.v[i].gen;
    Q.p = NULL;                                 /* the question goes on without its window */
    close_sheet();
    if (!p) return 0;
    if (ch == 'c') {
        if (empty) fail(p, "cancelled"); else ask(p, A_REFUSED, "web-refused", "");
    } else if (ch == 'p') ask_item(p, A_ALLOW, id, always ? ",\"always\":true" : "");
    else if (ch == 's' && id[0]) {
        snprintf(more, sizeof more, ",\"rev\":\"%s\"", rev);
        ask_item(p, A_SAVE, id, more);
    } else if (ch == 's') {                     /* a new one, in the vault the person chose */
        p->one = 1;
        p->to = (unsigned)vault;
        p->gen = gen;
        ask_all(p, A_SAVE);
    } else {
        p->r->on = 1;
        p->end = -1;                            /* (not a refusal of the browser; to it, the answer is the same) */
        ask_all(p, A_NEVER);
    }
    return 0;
}

/* ---- the socket ---- */

int webpw_start(const WebpwHooks *h) {
    if (lfd >= 0 || !vc_available()) return -1;
    for (int i = 0; i < WEBPW_PEERS; i++) peers[i].fd = -1;
    H = *h;
    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (!rt || rt[0] != '/' || snprintf(a.sun_path, sizeof a.sun_path, "%s/" WP_SOCK, rt) >= (int)sizeof a.sun_path) return -1;
    struct stat st;
    if (!lstat(a.sun_path, &st)) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid != getuid()) return -1;
        /* another session of this person answers there: it keeps it. Only one nobody listens on is replaced */
        int t = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        int live = t >= 0 && (!connect(t, (struct sockaddr *)&a, sizeof a) || errno == EAGAIN);
        if (t >= 0) close(t);
        if (live) return -1;
        unlink(a.sun_path);
    }
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return -1;
    mode_t old = umask(0177);
    int r = bind(s, (struct sockaddr *)&a, sizeof a);
    umask(old);
    if (r || listen(s, WEBPW_PEERS)) { close(s); return -1; }
    lfd = s;
    return 0;
}

static void take_peers(void) {
    static double said;
    for (int turn = 0; turn < WEBPW_PEERS; turn++) {
        int c = accept4(lfd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (c < 0) return;
        Peer *p = NULL;
        const char *why = "too many at once", *who = NULL;
        double now = now_s();
        for (int i = 0; i < WEBPW_PEERS && !p; i++) if (!peers[i].st) p = &peers[i];
        WpReq *r = NULL;
        if (p && wg_ask(&G, now)) who = wppeer_browser(c, &why);
        if (who && (r = calloc(1, sizeof *r)) && send(c, WP_GO, sizeof WP_GO - 1, MSG_NOSIGNAL | MSG_DONTWAIT) > 0) {
            *p = (Peer){ .fd = c, .st = READING, .browser = who, .r = r, .until = now + READ_S };
            continue;
        }
        if (!who && (!said || now - said > 10)) { said = now; fprintf(stderr, "lord-server: Passwords refused a browser's connection: %s\n", why); }
        free(r);
        close(c);
    }
}

static void read_peer(Peer *p) {
    static char b[WP_MAX + 1];
    ssize_t n = recv(p->fd, b, sizeof b, MSG_DONTWAIT);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n <= 0) { drop(p); return; }
    int k = wp_parse(b, (size_t)n, p->r);
    explicit_bzero(b, (size_t)n);
    if (k) fail(p, k == WP_OLD ? "version" : "bad-request");
    else on_question(p);
}

int webpw_pollfds(struct pollfd *pf, int max) {
    int n = 0, waits = npend;
    if (lfd < 0 || max < WEBPW_FDS) return 0;
    pf[n++] = (struct pollfd){ lfd, POLLIN, 0 };
    for (int i = 0; i < WEBPW_PEERS; i++) {
        if (!peers[i].st) continue;
        pf[n++] = (struct pollfd){ peers[i].fd, peers[i].st == READING ? POLLIN : 0, 0 };
    }
    if (waits) pf[n++] = (struct pollfd){ vc_private_fd(), POLLIN, 0 };     /* read by brokerkr_tick, in every turn of the loop */
    return n;
}

void webpw_dispatch(const struct pollfd *pf, int n) {
    if (lfd < 0) return;
    for (int k = 0; k < n; k++) {
        if (!pf[k].revents) continue;
        for (int i = 0; i < WEBPW_PEERS && pf[k].fd != lfd; i++) {
            Peer *p = &peers[i];
            if (!p->st || p->fd != pf[k].fd) continue;
            if (p->st == READING) read_peer(p);
            else if (pf[k].revents & (POLLHUP | POLLERR | POLLNVAL)) drop(p);       /* the browser gave up: its question goes too */
            break;
        }
    }
    double now = now_s();
    for (int i = 0; i < WEBPW_PEERS; i++) {
        Peer *p = &peers[i];
        if (left_alone(p)) { fail(p, "ask"); continue; }
        if (p->st == VAULT && p->late && now > p->late && !waits(p, 1)) { go_on(p); continue; }
        if (!p->st || now <= p->until) continue;
        if (p->st == UNLOCKING) ask(p, A_UNLOCK, "web-hello", "");
        else if (p->st == READING) drop(p);
        else fail(p, p->st == SHEET ? "cancelled" : "failed");
    }
    if (Q.kind == Q_PAIR && !wg_live(&G, now)) close_sheet();
    if (Q.kind && !still(-1)) { if (Q.p) fail(Q.p, "cancelled"); else close_sheet(); }
    if (Q.kind && !Q.vid && now - Q.look >= 1) {
        static const char hello[] = "{\"op\":\"web-hello\",\"v\":\"main\"}";
        int id = vault_ask(0, hello, sizeof hello - 1, NULL);
        Q.look = now;
        if (id > 0) Q.vid = id; else if (Q.p) fail(Q.p, "failed"); else close_sheet();
    }
    if (n > 0 && pf[0].fd == lfd && pf[0].revents) take_peers();        /* last: a new peer's number may be one just closed */
}

int webpw_timeout_ms(void) {
    double now = now_s(), best = Q.kind ? Q.look + 1 : 0;
    if (lfd < 0) return -1;
    for (int i = 0; i < WEBPW_PEERS; i++) {
        double t = peers[i].st == VAULT && peers[i].late && !waits(&peers[i], 1) ? peers[i].late : peers[i].until;
        if (peers[i].st == VAULT && peers[i].one && peers[i].to && t > now + 0.25) t = now + 0.25;     /* (left_alone) */
        if (peers[i].st && (!best || t < best)) best = t;
    }
    return !best ? -1 : best <= now ? 0 : (int)((best - now) * 1000) + 1;
}
