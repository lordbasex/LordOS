/* webpw.c — see webpw.h. */
#include "webpw.h"
#include "wpgate.h"
#include "wplinks.h"
#include "wpone.h"
#include "wppeer.h"
#include "wpwire.h"
#include "../sec/json.h"
#include "../vault/vclient.h"
#include "../vault/vlist.h"
#include "../vault/vplace.h"
#include "../vault/webmatch.h"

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
#define PERSON_S 170.0                      /* the person's */
#define SOON_S   0.5                        /* a press this soon was for what was there before */
#define LOOK_S   0.5                        /* is that vault open now, or still */

enum { FREE = 0, READING, VAULT, SHEET, UNLOCKING };
/* what lord-vault was asked for. A_ANY: is there a vault at all; A_THERE: the same, to link with it */
enum { A_ANY = 1, A_THERE, A_HELLO, A_UNLOCK, A_PAIR, A_LINK, A_MAKE, A_REFUSED, A_SITE, A_LOGINS, A_CHECK, A_OFFER, A_LOOK, A_ALLOW, A_FILL, A_SAVE, A_COPY, A_NEVER, A_LOCK };
enum { Q_PAIR = 1, Q_CHOOSE, Q_PICK, Q_SAVE };

typedef struct {
    int fd, st, ask, vid;
    double until, end;                      /* end: the last moment to have unlocked it */
    const char *browser;
    WpReq *r;
    char h[65];                             /* the browser, by its key's hash, once its line was found; "" */
    unsigned no, gen;                       /* its vault, and the opening of it that this is about */
    char eid[33];                           /* the item it is about */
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
    double since;
    unsigned no, gen;                       /* the vault it is about (not in Q_CHOOSE) */
    char *json;
} Q;
static struct { unsigned no, gen; char name[WL_NAME], whose[33]; } New;       /* what the six digits on the screen are for */
static struct { int on; unsigned no; double until; } Card;                    /* LordOS says that a browser waits for that vault to be open */

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void event(const char *json) { if (H.event) H.event(json); }
static void tell(void) { event("{\"ev\":\"sheet\"}"); }

/* ---- which vault each browser uses (wplinks.h) ---- */

static WLinks L;                            /* as it was read just now: never used without reading it */
static int L_bad;                           /* what links() said of it */
static unsigned version;                    /* times it was written here */
static struct { unsigned no; char mark[33]; } V[VLIST_MAX];      /* the vaults there are; the first one is V[0] */
static int nv;

static int links_write(void) {
    if (wl_write(&L)) return -1;
    version++;
    if (H.changed) H.changed();
    return 0;
}
/* 0; -1: nobody is linked, because it can't be read (L is empty, and one can be linked again); -2: nothing is known yet */
static int links(void) {
    unsigned no[VLIST_MAX];
    char mark[VLIST_MAX][33], whose[33];
    if (vc_start() || !vplace_count()) { memset(&L, 0, sizeof L); nv = 0; return L_bad = -2; }
    int n = vplace_marks(no, mark, VLIST_MAX - 1);
    L_bad = wl_read(&L);
    vplace_whose(whose);
    if (wl_settle(&L, whose, mark, n) && L.n) links_write();
    V[0].no = 0;
    memcpy(V[0].mark, L.main, 33);
    for (int i = 0; i < n; i++) { V[i + 1].no = no[i]; memcpy(V[i + 1].mark, mark[i], 33); }
    nv = n + 1;
    return L_bad;
}
static const char *mark_of(unsigned no) { for (int i = 0; i < nv; i++) if (V[i].no == no) return V[i].mark; return ""; }
static int vault_of(const WLink *l) { for (int i = 0; l && !l->end && i < nv; i++) if (V[i].mark[0] && !strcmp(V[i].mark, l->mark)) return (int)V[i].no; return -1; }

/* what every question to a vault carries: ,"of":[…] the browsers that are linked to it now, and the one that is being. With a file that
 * can't be read it isn't said (the vault would let them all go), but for a new link, which makes that file anew */
static size_t of_json(unsigned no, char *out, size_t cap, int linking) {
    int n = 0;
    out[0] = 0;
    if (L_bad && !linking) return 0;
    size_t o = (size_t)snprintf(out, cap, ",\"of\":[");
    for (int i = 0; i < L.n + WEBPW_PEERS; i++) {
        const Peer *p = i < L.n ? NULL : &peers[i - L.n];
        const char *h = !p ? L.l[i].hash : p->st == VAULT && p->ask == A_LINK && p->no == no ? p->h : NULL;
        if (!h || (!p && vault_of(&L.l[i]) != (int)no) || o + 24 > cap) continue;
        o += (size_t)snprintf(out + o, cap - o, "%s\"%.16s\"", n++ ? "," : "", h);
    }
    return o + (size_t)snprintf(out + o, cap - o, "]");
}

/* ---- the questions to lord-vault ---- */

/* what a vault hasn't answered yet, of browsers that left too: they can't fill the list the rest of lord-server uses, nor one
 * vault that of another */
#define PENDING 16
static struct { int id; unsigned no, gen, version; int of; } pend[PENDING * VC_OPEN_MAX];      /* of: lord-server's own web-of, about gen */
static int npend;
static int vault_ask(unsigned no, const char *json, size_t n, int *fd) {
    int k = 0;
    for (int i = 0; i < npend; i++) k += pend[i].no == no;
    if (k >= PENDING || npend >= (int)(sizeof pend / sizeof *pend)) { if (fd) close(*fd); return -1; }
    int id = no ? vc_request_own_of(no, json, n, fd, fd ? 1 : 0) : vc_request_own(json, n, fd, fd ? 1 : 0);
    if (id > 0) { memset(&pend[npend], 0, sizeof *pend); pend[npend].id = id; pend[npend++].no = no; }
    return id;
}

/* a vault opened, or one of its browsers was taken off: it hears which are left, and says which it has (heard) */
static void say_of(unsigned no) {
    char of[WL_MAX * 24], b[WL_MAX * 24 + 64];
    unsigned gen = vc_vault_open(no);
    if (!gen) return;
    of_json(no, of, sizeof of, 0);
    int id = vault_ask(no, b, (size_t)snprintf(b, sizeof b, "{\"op\":\"web-of\",\"v\":\"main\"%s}", of), NULL);
    if (id > 0) { pend[npend - 1].of = 1; pend[npend - 1].gen = gen; pend[npend - 1].version = version; }
}
/* Which it has, after opening and reading its own list to the end. A browser whose line is here and isn't in it can't use it any more: it
 * is said to be unlinked, which only takes away, and only of that very vault. A list it couldn't read takes nothing away */
static void heard(unsigned no, unsigned gen, unsigned when, const WvRep *a) {
    char has[WV_HAS][17];
    int n = vc_vault_open(no) == gen ? wv_has(a, has) : -1, any = 0;
    if (n < 0) return;
    if (when != version) { if (!links()) say_of(no); return; }        /* one was linked, or taken off, after that was asked */
    if (links()) return;
    for (int i = 0; i < L.n; i++) {
        if (vault_of(&L.l[i]) != (int)no) continue;
        int in = 0;
        for (int k = 0; k < n; k++) in |= !strncmp(L.l[i].hash, has[k], 16);
        if (!in) { wl_gone(&L.l[i]); any = 1; }
    }
    if (any) links_write();
}
static void look_at_vaults(double now) {
    static double next;
    static struct { unsigned no, gen; } seen[VLIST_MAX];
    if (now < next) return;
    next = now + 1;
    unsigned no[VLIST_MAX] = { 0 };
    char mark[VLIST_MAX][33];
    int n = 1 + vplace_marks(no + 1, mark, VLIST_MAX - 1), fresh = 0;
    for (int i = 0; i < n; i++) {
        unsigned gen = vc_vault_open(no[i]);
        if (seen[i].no == no[i] && seen[i].gen == gen) continue;
        if (gen && !fresh++ && links()) return;              /* when it can be read */
        seen[i].no = no[i];
        seen[i].gen = gen;
        if (gen) say_of(no[i]);
    }
}

/* ---- the question on the screen ---- */

static void close_sheet(void) {
    if (!Q.kind) return;
    if (Q.kind == Q_PAIR) { wg_unpair(&G); memset(&New, 0, sizeof New); }
    if (Q.json) { explicit_bzero(Q.json, strlen(Q.json)); free(Q.json); }
    Q.json = NULL;
    Q.kind = 0;
    Q.p = NULL;
    tell();
}

static void open_sheet(int kind, Peer *p, unsigned no, unsigned gen, char *json, int empty) {
    Q.kind = kind;
    Q.p = p;
    Q.no = no;
    Q.gen = gen;
    Q.json = json;
    Q.empty = empty;
    Q.since = now_s();
    if (p) { p->st = SHEET; p->until = Q.since + PERSON_S; }
    tell();
}

static void drop(Peer *p) {
    if (Q.p == p) close_sheet();
    if (p->st == UNLOCKING && !vc_vault_open(p->no)) {           /* it waits no more: from now on, whoever opens that vault does it for themselves */
        int more = 0;
        for (int i = 0; i < WEBPW_PEERS; i++) more |= &peers[i] != p && peers[i].st == UNLOCKING && peers[i].no == p->no;
        if (!more) vplace_asked(p->no, 0);
    }
    /* a lord-vault had this same connection to write one login in: from here on it can't, whatever it does with it. What it wrote is read */
    if (p->fd >= 0 && p->ask == A_FILL) shutdown(p->fd, SHUT_RDWR);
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
static void says(Peer *p, const char *k, const char *v) {
    char b[120];
    int n = snprintf(b, sizeof b, "{\"%s\":\"%s\"}", k, v);
    say(p, b, (size_t)n);
}
static void fail(Peer *p, const char *code) { says(p, "error", code); }

/* the browser's own vault asked, and no other */
static void ask(Peer *p, int what, const char *verb, const char *with, const char *more) {
    static char b[WP_MAX + 2048];
    char t[WL_MAX * 24 + 256];
    int fd = -1;
    size_t o = (size_t)snprintf(t, sizeof t, "%s%s%s%s", more, p->h[0] ? ",\"h\":\"" : "", p->h, p->h[0] ? "\"" : "");
    p->ask = what;
    p->st = VAULT;
    p->until = now_s() + VAULT_S;
    of_json(p->no, t + o, sizeof t - o, what == A_LINK);
    size_t n = wp_vault(p->r, verb, with, t, b, sizeof b);
    if (n && what == A_FILL && (fd = fcntl(p->fd, F_DUPFD_CLOEXEC, 3)) < 0) n = 0;
    p->vid = n ? vault_ask(p->no, b, n, fd >= 0 ? &fd : NULL) : -1;
    explicit_bzero(b, sizeof b);
    if (p->vid <= 0) fail(p, "failed");
}

static int agent(void) { return !H.agent || H.agent(); }
/* refused for an agent's input. If the person has just pressed something it may have been for this, so LordOS tells them why nothing
 * came of it, each time: an agent that goes on and on is seen. The browser asks "check" by itself: nobody waits for that one */
static void agents(Peer *p) {
    char b[80];
    snprintf(b, sizeof b, "{\"ev\":\"agent\",\"browser\":\"%s\"}", p->browser);
    if (p->r->op != WP_CHECK && H.pressed && H.pressed()) event(b);
    fail(p, "refused");
}

/* the vaults' names as LordOS's list has them, never as a vault says: ,"vaults":[…] (only: that one; -1: all of them, with ,"last": the
 * open one, or the last one used); "" when there is only one. where: the file, to tell apart two of the same name */
static void faces(int only, char *out, size_t cap) {
    char *j = vc_vaults_json();
    JDoc d;
    size_t o = 0;
    double best = -1, last = 0;
    out[0] = 0;
    if (j && !json_parse(j, strlen(j), &d, NULL, 0)) {
        const JVal *l = json_get(d.root, "vaults");
        for (const JVal *e = l && l->type == J_ARR && l->len > 1 ? l->kid : NULL; e; e = e->next) {
            static const char *const k[] = { "title", "color", "icon", "file" };
            char t[300], q[4][1810];
            double no = json_num(e, "no", 99), used = json_num(e, "used", 0) + (json_bool(e, "open", 0) ? 1e12 : 0);
            if (only >= 0 && (int)no != only) continue;
            if (used > best) { best = used; last = no; }
            for (int i = 0; i < 4; i++) { wv_text(json_str(e, k[i]), t, i ? i < 3 ? 32 : sizeof t : 200); json_quote(q[i], sizeof q[i], t); }
            int z = snprintf(out + o, cap - o, "%s{\"no\":%d,\"title\":%s,\"color\":%s,\"icon\":%s,\"where\":%s,\"open\":%s}", o ? "," : ",\"vaults\":[", (int)no, q[0], q[1], q[2], q[3], json_bool(e, "open", 0) ? "true" : "false");
            if (z > 0 && (size_t)z + 32 < cap - o) o += (size_t)z; else out[o] = 0;
        }
        json_free(&d);
        if (o) { o += (size_t)snprintf(out + o, cap - o, "]"); if (only < 0) snprintf(out + o, cap - o, ",\"last\":%d", (int)last); }
    }
    free(j);
}

/* that vault is locked: Passwords' own window, and beside it which browser waits. p waits too */
static void wait_open(Peer *p, int what) {
    static char more[8192], b[WP_MAX + 2048];
    double now = now_s();
    if (agent()) { fail(p, "refused"); return; }
    if (!wg_take(&G, WG_UNLOCK, now)) { fail(p, "too-many"); return; }
    int n = snprintf(more, sizeof more, ",\"ev\":\"open\",\"browser\":\"%s\",\"vault\":%u", p->browser, p->no);
    faces((int)p->no, more + n, sizeof more - (size_t)n);
    if (wp_vault(p->r, "open", p->r->origin[0] ? "o" : "", more, b, sizeof b)) event(b);
    vplace_asked(p->no, PERSON_S);
    Card.on = 1;
    Card.no = p->no;
    Card.until = now + PERSON_S;
    p->ask = what;
    p->st = UNLOCKING;
    p->until = p->end = now + PERSON_S;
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

/* ---- linking: which vault, it is opened, six digits, and it is in both lists ---- */

static void digits(Peer *p) {
    static char more[8192];
    uint8_t rnd[24];
    char q[WL_NAME * 6 + 3];
    if (agent()) { fail(p, "refused"); return; }
    if (Q.kind) { fail(p, "busy"); return; }
    if (getrandom(rnd, sizeof rnd, 0) != sizeof rnd || wg_pair(&G, now_s(), rnd)) { fail(p, "too-many"); return; }
    explicit_bzero(rnd, sizeof rnd);
    New.no = p->no;
    New.gen = vc_vault_open(p->no);
    vplace_whose(New.whose);
    links();
    wl_name(&L, p->browser, New.name);
    json_quote(q, sizeof q, New.name);
    int n = snprintf(more, sizeof more, ",\"name\":%s,\"code\":\"%s\",\"seconds\":%d", q, G.code, (int)WG_CODE_S);
    faces((int)p->no, more + n, sizeof more - (size_t)n);
    char *j = sheet_json("pair", p, "", more);
    explicit_bzero(more, sizeof more);
    if (!j) { wg_unpair(&G); fail(p, "failed"); return; }
    open_sheet(Q_PAIR, NULL, New.no, New.gen, j, 0);
    says(p, "pair", G.pair);
}
static void link_with(Peer *p, unsigned no) {
    p->no = no;
    if (vc_vault_open(no)) digits(p); else if (!no) ask(p, A_THERE, "web-hello", "", ""); else wait_open(p, A_PAIR);
}
static void choose(Peer *p) {
    static char more[VLIST_MAX * 2048];
    char name[WL_NAME], q[WL_NAME * 6 + 3];
    wl_name(&L, p->browser, name);
    json_quote(q, sizeof q, name);
    int n = snprintf(more, sizeof more, ",\"name\":%s", q);
    faces(-1, more + n, sizeof more - (size_t)n);
    if (!wg_take(&G, WG_PROMPT, now_s())) { fail(p, "too-many"); return; }
    char *j = more[n] ? sheet_json("choose", p, "", more) : NULL;
    if (j) open_sheet(Q_CHOOSE, p, 0, 0, j, 0); else link_with(p, 0);
}
static void pair(Peer *p) {
    int r = links(), live = 0;
    for (int i = 0; i < L.n; i++) live += !L.l[i].end;
    if (r == -2) fail(p, "failed"); else if (live >= WL_MAX) fail(p, "too-many");
    else if (nv > 1) choose(p);
    else link_with(p, 0);
}
/* the digits were the ones: its key, and the vault has it in its own list first */
static void link_it(Peer *p) {
    uint8_t k[32];
    if (vc_vault_open(New.no) != New.gen || getrandom(k, sizeof k, 0) != sizeof k) { close_sheet(); fail(p, "cancelled"); return; }
    for (int i = 0; i < 32; i++) snprintf(p->r->key + 2 * i, 3, "%02x", k[i]);
    explicit_bzero(k, sizeof k);
    wl_hash(p->r->key, p->h);
    p->no = New.no;
    p->gen = New.gen;
    snprintf(p->r->user, sizeof p->r->user, "%s", New.name);
    snprintf(p->r->id, sizeof p->r->id, "%s", New.whose);
    close_sheet();
    links();
    ask(p, A_LINK, "web-link", "", "");
}
/* …and then here. Only with both does it get its key */
static void linked(Peer *p) {
    char whose[33];
    WLink l = { .at = (long long)time(NULL), .prog = wl_prog(p->browser) };
    int bad = links() == -2;
    vplace_whose(whose);
    for (int i = 0; L.n >= WL_MAX && i < L.n; i++) if (L.l[i].end) wl_drop(&L, &L.l[i]);
    memcpy(l.hash, p->h, sizeof l.hash);
    snprintf(l.mark, sizeof l.mark, "%s", mark_of(p->no));
    snprintf(l.name, sizeof l.name, "%.*s", WL_NAME - 1, p->r->user);
    if (bad || !l.mark[0] || L.n >= WL_MAX || (!p->no && strcmp(whose, p->r->id))) { fail(p, "cancelled"); return; }      /* another vault took its place meanwhile */
    L.l[L.n++] = l;
    if (links_write()) { unsigned no = p->no; fail(p, "failed"); if (!links()) say_of(no); return; }
    says(p, "key", p->r->key);
}

/* ---- what a browser asks ---- */

/* its line, and the vault it uses. 0; -1: it isn't linked */
static int found(Peer *p) {
    char h[65];
    if (!p->r->key[0] || links()) return -1;
    wl_hash(p->r->key, h);
    WLink *l = wl_find(&L, h);
    int no = vault_of(l);
    if (no < 0) return -1;
    if (!l->prog[0]) { l->prog = wl_prog(p->browser); if (l->prog[0]) links_write(); }      /* linked before its program was written there */
    memcpy(p->h, h, sizeof h);
    p->no = (unsigned)no;
    p->gen = vc_vault_open(p->no);
    return 0;
}
static int said(const Peer *p, const char *eid) { char br[17]; snprintf(br, sizeof br, "%.16s", p->h); return wv_said(&M, br, p->no, p->gen, eid, p->r->origin); }
static void yes(const Peer *p, const char *eid) { char br[17]; snprintf(br, sizeof br, "%.16s", p->h); wv_yes(&M, br, p->no, p->gen, eid, p->r->origin); }

static void on_question(Peer *p) {
    double now = now_s();
    const WpReq *r = p->r;
    char id[48];
    if (strcmp(r->vault, "main")) { fail(p, "no-vault"); return; }
    if (r->origin[0] && !wg_site(&G, now, r->key, r->origin)) { fail(p, "too-many"); return; }
    /* an agent's click in the page or in the extension's menu gets nothing that is the person's to give, nor when the
     * person has pressed something else before the browser asked */
    if (r->op != WP_HELLO && r->op != WP_SITE && r->op != WP_LOGINS && (agent() || !H.lately || H.lately())) { agents(p); return; }
    if ((r->op == WP_PAIR || r->op == WP_PICK || r->op == WP_SAVE) && Q.kind) { fail(p, "busy"); return; }
    if (r->op == WP_OPEN) {
        if (!wg_take(&G, WG_OPEN, now)) { fail(p, "too-many"); return; }
        event("{\"ev\":\"open\"}");
        say(p, "{}", 2);
        return;
    }
    if (r->op == WP_PAIR) { pair(p); return; }
    if (r->op == WP_CODE) {
        int k = wg_code(&G, now, r->pair, r->code);
        if (k == 1) link_it(p);
        else {
            if (k < 0 && Q.kind == Q_PAIR && !wg_live(&G, now)) close_sheet();
            fail(p, k ? "cancelled" : "wrong-code");
        }
        return;
    }
    if (found(p)) {
        /* with one vault, whether there is one: it is told to make it first */
        if (r->op != WP_HELLO || vc_vault_open(0) || vplace_count() > 1) { if (r->op == WP_HELLO) says(p, "state", "pair"); else fail(p, "pair"); }
        else { p->no = 0; ask(p, A_ANY, "web-hello", "", ""); }
        return;
    }
    /* a browser's word for a page is an address, or it goes no further: "unlock" is shown to the person and no lord-vault sees it */
    WebAddr at;
    if (r->origin[0] && web_origin(r->origin, &at)) { fail(p, "bad-origin"); return; }
    if (r->op == WP_UNLOCK) { if (p->gen) says(p, "state", "open"); else wait_open(p, A_UNLOCK); return; }
    if (r->op == WP_LOCK && !wg_take(&G, WG_LOCK, now)) { fail(p, "too-many"); return; }
    if (!p->gen) { if (r->op == WP_HELLO) says(p, "state", "locked"); else if (r->op == WP_LOCK) say(p, "{}", 2); else fail(p, "locked"); return; }
    if ((r->op == WP_FILL || r->op == WP_COPY) && !said(p, r->id)) { fail(p, "ask"); return; }
    snprintf(id, sizeof id, ",\"id\":\"%s\"", r->id);
    switch (r->op) {
    case WP_HELLO:  ask(p, A_HELLO, "web-hello", "", ""); break;
    case WP_SITE:   ask(p, A_SITE, "web-site", "o", ""); break;
    case WP_LOGINS: ask(p, A_LOGINS, "web-logins", "o", ""); break;
    case WP_CHECK:  ask(p, A_CHECK, "web-check", "oup", ""); break;
    case WP_NEVER:  ask(p, A_NEVER, "web-never", "on", ""); break;
    case WP_MAKE:   ask(p, A_MAKE, "web-make", "", ""); break;
    case WP_PICK:   ask(p, A_OFFER, "web-offer", "o", ""); break;
    case WP_SAVE:   ask(p, A_LOOK, "web-look", "oup", ""); break;
    case WP_FILL:   ask(p, A_FILL, "web-fill", "ouhw", id); break;
    case WP_COPY:   if (!wg_take(&G, WG_COPY, now)) fail(p, "too-many"); else ask(p, A_COPY, "web-copy", "ouh", id); break;
    case WP_LOCK:   ask(p, A_LOCK, "web-lock", "", ""); break;
    default: fail(p, "bad-request");
    }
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

static void question(Peer *p, const WvRep *a) {
    static char b[WP_ANSWER + 65536];
    int save = p->ask == A_LOOK, empty = 1;
    if (Q.kind) { fail(p, "busy"); return; }
    if (!wg_take(&G, WG_PROMPT, now_s())) { fail(p, "too-many"); return; }
    b[0] = ',';
    size_t n = save ? wv_look(a, b + 1, sizeof b - 1, &empty) : wv_offer(a, !strcmp(p->r->what, "code"), b + 1, sizeof b - 1, &empty);
    char *j = n ? sheet_json(save ? "save" : "pick", p, save ? "ou" : "ow", b) : NULL;
    if (j) open_sheet(save ? Q_SAVE : Q_PICK, p, p->no, p->gen, j, empty); else fail(p, "failed");
}

static void answered(Peer *p, const WvRep *a) {
    static char out[WP_ANSWER];
    char br[17], err[48];
    int what = p->ask, st = what <= A_HELLO ? wv_hello(a) : 0;
    snprintf(br, sizeof br, "%.16s", p->h);
    const WvWho who = { &M, br, p->r->origin, p->no, p->gen };
    if (what == A_ANY) { if (st) says(p, "state", st == 'n' ? "none" : "pair"); else fail(p, wv_error(a)); return; }
    if (what == A_THERE) { if (st == 'n') fail(p, "none"); else if (vc_vault_open(0)) digits(p); else if (st) wait_open(p, A_PAIR); else fail(p, wv_error(a)); return; }
    if (what == A_LOCK) { say(p, "{}", 2); return; }
    if (vc_vault_open(p->no) != p->gen) { fail(p, "locked"); return; }                       /* it was locked meanwhile: what it said is of before */
    if (what == A_HELLO) { if (st) says(p, "state", st == 'r' ? "ready" : st == 'l' ? "locked" : st == 'f' ? "off" : "pair"); else fail(p, wv_error(a)); return; }
    if (!wv_ok(a)) { fail(p, wv_error(a)); return; }
    /* asked by the person, and the answer comes after an agent took the input: not to them any more */
    if ((what == A_OFFER || what == A_LOOK || what == A_COPY) && agent()) { fail(p, "refused"); return; }
    switch (what) {
    case A_LINK:   linked(p); break;
    case A_SITE:   say(p, out, wv_site(a, &who, out, sizeof out)); break;
    case A_LOGINS: say(p, out, wv_logins(a, &who, out, sizeof out)); break;
    case A_CHECK:  say(p, out, wv_check(a, &who, out, sizeof out)); break;
    case A_OFFER: case A_LOOK: question(p, a); break;
    case A_ALLOW: {
        size_t n = wv_one(a, p->eid, out, sizeof out);
        if (!n) { fail(p, "failed"); break; }
        yes(p, p->eid);
        say(p, out, n);
        break;
    }
    case A_SAVE:
        if (!p->eid[0] && !wv_id(a, p->eid)) yes(p, p->eid);        /* (a new one is allowed there: webfill.c op_save) */
        say(p, "{\"saved\":true}", 14);
        break;
    case A_REFUSED: fail(p, "cancelled"); break;
    case A_FILL: drop(p); break;                /* lord-vault answered the browser */
    case A_MAKE: case A_COPY: {
        char *t = strndup(a->rep, a->len);
        const char *s = t ? wp_answer(t, a->len, err, sizeof err) : NULL;
        if (!s || (what == A_COPY && copied(s))) fail(p, "failed"); else if (what == A_COPY) say(p, "{}", 2); else say(p, s, strlen(s));
        if (t) { explicit_bzero(t, a->len); free(t); }
        break;
    }
    case A_NEVER: if (p->end < 0) fail(p, "cancelled"); else say(p, "{}", 2); break;
    default: fail(p, "failed");
    }
    explicit_bzero(out, sizeof out);
}

int webpw_reply(uint32_t id, char *rep, size_t len) {
    int k = 0;
    while (k < npend && pend[k].id != (int)id) k++;
    if (k == npend) return 0;
    const WvRep a = { rep, len };
    unsigned no = pend[k].no, gen = pend[k].gen, when = pend[k].version;
    int of = pend[k].of;
    pend[k] = pend[--npend];
    if (of) { heard(no, gen, when, &a); return 1; }
    for (int i = 0; i < WEBPW_PEERS; i++) if (peers[i].st == VAULT && peers[i].vid == (int)id) { answered(&peers[i], &a); break; }
    return 1;                                   /* (or the browser that asked has gone) */
}

/* ---- the person's answers ---- */

const char *webpw_sheet(void) { return Q.kind && Q.json ? Q.json : ""; }

static int hex32(const char *s) { return strlen(s) == 32 && strspn(s, "0123456789abcdef") == 32; }

/* a category's id, as lord-vault makes and checks them (vault/kdbxmap.c kmap_cat) */
static int cat_id(const char *s) {
    size_t n = strlen(s);
    return n && n <= 64 && strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == n;
}

int webpw_answer(unsigned n, const char *what, const char *id, const char *rev, int always, const char *cat, int vault) {
    if (!Q.kind || n != Q.n || now_s() - Q.since < SOON_S || agent()) return -1;
    Peer *p = Q.p;
    int kind = Q.kind, empty = Q.empty, ch = 0;
    char more[160] = "";
    if (!strcmp(what, "cancel")) ch = 'c';
    else if (kind == Q_CHOOSE && !strcmp(what, "vault") && vault >= 0 && links() > -2 && (!vault || mark_of((unsigned)vault)[0])) ch = 'v';
    else if (kind == Q_PICK && !strcmp(what, "pick") && hex32(id)) ch = 'p';
    else if (kind == Q_SAVE && !strcmp(what, "save") && !empty && ((!id[0] && !rev[0]) || (hex32(id) && hex32(rev)))) ch = 's';
    else if (kind == Q_SAVE && !strcmp(what, "never")) ch = 'n';
    if (!ch) return -1;
    Q.p = NULL;                                 /* the question goes on without its window */
    close_sheet();
    if (!p) return 0;
    if (ch == 'v') { link_with(p, (unsigned)vault); return 0; }
    if (kind == Q_CHOOSE) { fail(p, "cancelled"); return 0; }
    /* linked still, to the same vault, and that open since the question was asked */
    unsigned no = p->no, gen = p->gen;
    if (found(p) || p->no != no || !p->gen || p->gen != gen) { fail(p, "cancelled"); return 0; }
    if (ch == 'c') {
        if (empty) fail(p, "cancelled"); else ask(p, A_REFUSED, "web-refused", "", "");
    } else if (ch == 'p') {
        memcpy(p->eid, id, 33);
        snprintf(more, sizeof more, ",\"id\":\"%s\"%s", id, always ? ",\"always\":true" : "");
        ask(p, A_ALLOW, "web-allow", "o", more);
    } else if (ch == 's') {
        if (id[0]) { memcpy(p->eid, id, 33); snprintf(more, sizeof more, ",\"id\":\"%s\",\"rev\":\"%s\"", id, rev); }
        else if (cat_id(cat)) snprintf(more, sizeof more, ",\"cat\":\"%s\"", cat);
        ask(p, A_SAVE, "web-save", "oup", more);
    } else {
        p->r->on = 1;
        p->end = -1;                            /* (not a refusal of the browser; to it, the answer is the same) */
        ask(p, A_NEVER, "web-never", "on", "");
    }
    return 0;
}

/* ---- Passwords' page ---- */

char *webpw_links(void) {
    if (links()) return NULL;
    size_t cap = (size_t)L.n * 600 + 32, o = 0;
    char *j = malloc(cap), q[WL_NAME * 6 + 3];
    if (!j) return NULL;
    o += (size_t)snprintf(j, cap, "{\"links\":[");
    for (int i = 0; i < L.n; i++) {
        json_quote(q, sizeof q, L.l[i].name);
        o += (size_t)snprintf(j + o, cap - o, "%s{\"id\":\"%.16s\",\"name\":%s,\"program\":\"%s\",\"vault\":%d,\"created\":%lld", i ? "," : "", L.l[i].hash, q, L.l[i].prog, vault_of(&L.l[i]), L.l[i].at);
        o += (size_t)snprintf(j + o, cap - o, L.l[i].end ? ",\"end\":\"%s\"}" : "}", L.l[i].end);
    }
    snprintf(j + o, cap - o, "]}");
    return j;
}

int webpw_unlink(const char *id) {
    WLink *l = strlen(id) == 16 && !links() ? wl_line(&L, id) : NULL;
    if (!l) return -1;
    int no = vault_of(l);
    wl_drop(&L, l);
    if (links_write()) return -1;               /* it goes on being linked: nothing was cut */
    for (int i = 0; i < WEBPW_PEERS; i++) if (peers[i].st && !strncmp(peers[i].h, id, 16)) fail(&peers[i], "pair");      /* with its question, or the login it was being given */
    if (no >= 0) say_of((unsigned)no);
    return 0;
}
int webpw_rename(const char *id, const char *name) {
    char t[WL_NAME];
    WLink *l = strlen(id) == 16 && !links() ? wl_find(&L, id) : NULL;
    while (*name == ' ') name++;
    wv_text(name, t, sizeof t);
    for (size_t n = strlen(t); n && t[n - 1] == ' '; ) t[--n] = 0;
    if (!l || !t[0]) return -1;
    memcpy(l->name, t, sizeof t);
    return links_write();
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
        if (p && (who = wppeer_browser(c, &why)) && !wg_ask(&G, now, who)) { who = NULL; why = "too many in a minute"; }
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
    else if (H.on && !H.on(p->browser)) fail(p, "off");
    else on_question(p);
}

int webpw_pollfds(struct pollfd *pf, int max) {
    int n = 0;
    if (lfd < 0 || max < WEBPW_FDS) return 0;
    pf[n++] = (struct pollfd){ lfd, POLLIN, 0 };
    for (int i = 0; i < WEBPW_PEERS; i++) {
        if (!peers[i].st) continue;
        pf[n++] = (struct pollfd){ peers[i].fd, peers[i].st == READING ? POLLIN : 0, 0 };
    }
    if (npend) pf[n++] = (struct pollfd){ vc_private_fd(), POLLIN, 0 };     /* read by brokerkr_tick, in every turn of the loop */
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
    if (Card.on && (now > Card.until || vc_vault_open(Card.no))) { if (now <= Card.until) event("{\"ev\":\"opened\"}"); Card.on = 0; }
    for (int i = 0; i < WEBPW_PEERS; i++) {
        Peer *p = &peers[i];
        if (p->st == UNLOCKING && vc_vault_open(p->no)) { if (p->ask == A_UNLOCK) says(p, "state", "open"); else digits(p); continue; }
        /* it waits for a login of a vault that isn't open any more as it was */
        if (p->st == VAULT && (p->ask == A_FILL || p->ask == A_COPY) && vc_vault_open(p->no) != p->gen) { fail(p, "locked"); continue; }
        if (!p->st || now <= p->until) continue;
        if (p->st == READING) drop(p); else fail(p, p->st == VAULT ? "failed" : "cancelled");
    }
    if (Q.kind == Q_PAIR && !wg_live(&G, now)) close_sheet();
    if (Q.kind && Q.kind != Q_CHOOSE && vc_vault_open(Q.no) != Q.gen) { if (Q.p) fail(Q.p, "locked"); else close_sheet(); }
    look_at_vaults(now);
    if (n > 0 && pf[0].fd == lfd && pf[0].revents) take_peers();        /* last: a new peer's number may be one just closed */
}

int webpw_timeout_ms(void) {
    if (lfd < 0) return -1;
    double now = now_s(), best = Q.kind || Card.on ? now + LOOK_S : 0;
    for (int i = 0; i < WEBPW_PEERS; i++) {
        double t = peers[i].until;
        if (peers[i].st == UNLOCKING && t > now + LOOK_S) t = now + LOOK_S;
        if (peers[i].st == VAULT && (peers[i].ask == A_FILL || peers[i].ask == A_COPY) && t > now + LOOK_S / 2) t = now + LOOK_S / 2;
        if (peers[i].st && (!best || t < best)) best = t;
    }
    return !best ? -1 : best <= now ? 0 : (int)((best - now) * 1000) + 1;
}
