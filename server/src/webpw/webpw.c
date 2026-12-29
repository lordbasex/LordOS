/* webpw.c — see webpw.h. */
#include "webpw.h"
#include "wpgate.h"
#include "wppeer.h"
#include "wpwire.h"
#include "../vault/vclient.h"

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

enum { FREE = 0, READING, VAULT, SHEET, UNLOCKING };
/* what lord-vault was asked for */
enum { A_PASS = 1, A_UNLOCK, A_PAIR, A_KEY, A_OFFER, A_ALLOW, A_FILL, A_LOOK, A_SAVE, A_REFUSED, A_COPY, A_DONE };
enum { Q_PAIR = 1, Q_PICK, Q_SAVE };

typedef struct {
    int fd, st, ask, vid;
    double until, end;                      /* end: the last moment to have unlocked it */
    const char *browser;
    WpReq *r;
} Peer;

static int lfd = -1;
static WebpwHooks H;
static Peer peers[WEBPW_PEERS];
static WpGate G;
static struct {
    unsigned n;
    int kind;                               /* Q_*, 0 none */
    int empty;                              /* nothing to say yes to: closing it isn't saying no */
    Peer *p;                                /* whose question it is (none in Q_PAIR: it was answered) */
    double since, look;
    int vid;
    char *json;
} Q;

/* what lord-vault hasn't answered yet, of browsers that left too: they can't fill the list the rest of lord-server uses */
#define PENDING 16
static int pend[PENDING], npend;
static int vault_ask(const char *json, size_t n, int *fd) {
    if (npend >= PENDING) { if (fd) close(*fd); return -1; }
    int id = vc_request_own(json, n, fd, fd ? 1 : 0);
    if (id > 0) pend[npend++] = id;
    return id;
}
static int answered(int id) {
    for (int i = 0; i < npend; i++) if (pend[i] == id) { pend[i] = pend[--npend]; return 1; }
    return 0;
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

static void tell(void) { if (H.event) H.event("{\"ev\":\"sheet\"}"); }

static void close_sheet(void) {
    if (!Q.kind) return;
    if (Q.kind == Q_PAIR) wg_unpair(&G);
    if (Q.json) { explicit_bzero(Q.json, strlen(Q.json)); free(Q.json); }
    Q.json = NULL;
    Q.kind = Q.vid = 0;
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

static void drop(Peer *p) {
    if (Q.p == p) close_sheet();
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

static void ask_fd(Peer *p, int what, const char *verb, const char *with, const char *more, int *fd) {
    char b[WP_MAX];
    size_t n = wp_vault(p->r, verb, with, more, b, sizeof b);
    int id = n ? vault_ask(b, n, fd) : -1;
    if (!n && fd) close(*fd);
    explicit_bzero(b, sizeof b);
    if (id <= 0) { fail(p, "failed"); return; }
    p->vid = id;
    p->ask = what;
    p->st = VAULT;
    p->until = now_s() + VAULT_S;
}
static void ask(Peer *p, int what, const char *verb, const char *with, const char *more) { ask_fd(p, what, verb, with, more, NULL); }

static int agent(void) { return !H.agent || H.agent(); }
/* refused for an agent's input. If the person has just pressed something it may have been for this, so LordOS tells them why nothing
 * came of it, each time: an agent that goes on and on is seen. The browser asks "check" by itself: nobody waits for that one */
static void agents(Peer *p) {
    char b[80];
    snprintf(b, sizeof b, "{\"ev\":\"agent\",\"browser\":\"%s\"}", p->browser);
    if (p->r->op != WP_CHECK && H.pressed && H.pressed() && H.event) H.event(b);
    fail(p, "refused");
}

/* the first look found it locked: Passwords' own window, once */
static void open_window(const Peer *p) {
    char more[96], b[WP_MAX];
    if (!H.event) return;
    snprintf(more, sizeof more, ",\"ev\":\"open\",\"browser\":\"%s\"", p->browser);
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
    case WP_HELLO:  ask(p, A_PASS, "web-hello", "k", ""); break;
    case WP_UNLOCK: p->end = 0; ask(p, A_UNLOCK, "web-hello", "", ""); break;
    case WP_PAIR:   ask(p, A_PAIR, "web-hello", "", ""); break;
    case WP_CODE: {
        int k = wg_code(&G, now, r->pair, r->code);
        if (k == 1) {
            char more[64];
            snprintf(more, sizeof more, ",\"name\":\"%s\"", p->browser);
            if (Q.kind == Q_PAIR) close_sheet();
            ask(p, A_KEY, "web-pair", "", more);
        } else {
            if (k < 0 && Q.kind == Q_PAIR && !wg_live(&G, now)) close_sheet();
            fail(p, k ? "cancelled" : "wrong-code");
        }
        break;
    }
    case WP_SITE:   ask(p, A_PASS, "web-site", "ko", ""); break;
    case WP_LOGINS: ask(p, A_PASS, "web-logins", "ko", ""); break;
    case WP_CHECK:  ask(p, A_PASS, "web-check", "koup", ""); break;
    case WP_NEVER:  ask(p, A_DONE, "web-never", "kon", ""); break;
    case WP_MAKE:   ask(p, A_PASS, "web-make", "k", ""); break;
    case WP_PICK:   ask(p, A_OFFER, "web-offer", "ko", ""); break;
    case WP_SAVE:   ask(p, A_LOOK, "web-look", "koup", ""); break;
    case WP_FILL: {
        int d = fcntl(p->fd, F_DUPFD_CLOEXEC, 3);
        if (d < 0) { fail(p, "failed"); break; }
        ask_fd(p, A_FILL, "web-fill", "koiuhw", "", &d);
        break;
    }
    case WP_COPY:
        if (!wg_take(&G, WG_COPY, now)) fail(p, "too-many"); else ask(p, A_COPY, "web-copy", "koiuh", "");
        break;
    case WP_LOCK:
        if (!wg_take(&G, WG_LOCK, now)) fail(p, "too-many"); else ask(p, A_DONE, "web-lock", "k", "");
        break;
    case WP_OPEN:
        if (!wg_take(&G, WG_OPEN, now)) { fail(p, "too-many"); break; }
        if (H.event) H.event("{\"ev\":\"open\"}");
        say(p, "{}", 2);
        break;
    default: fail(p, "bad-request");
    }
}

/* the prompt's JSON: its head and the peer's own members (with), then lord-vault's (tail: "{…}" of them, or NULL). malloc'd */
static char *sheet_json(const char *kind, const Peer *p, const char *with, const char *more, const char *tail) {
    char head[128];
    size_t tl = tail ? strlen(tail) : 0, cap = WP_MAX + tl + 1;
    char *j = malloc(cap);
    snprintf(head, sizeof head, ",\"n\":%u,\"kind\":\"%s\",\"browser\":\"%s\"%s", ++Q.n, kind, p->browser, more);
    size_t n = j ? wp_vault(p->r, "sheet", with, head, j, WP_MAX) : 0;
    if (!n) { free(j); return NULL; }
    if (tl > 2) { j[n - 1] = ','; memcpy(j + n, tail + 1, tl); }
    return j;
}

static int has(const char *j, const char *s) { return j && strstr(j, s) != NULL; }

/* the vault's {"password":…,"seconds":…} to the clipboard */
static int copied(const char *a) {
    static char t[8193];
    int secs;
    long n = H.copy ? wp_copy(a, t, sizeof t, &secs) : -1;
    if (n > 0) H.copy(t, (size_t)n, secs);
    explicit_bzero(t, sizeof t);
    return n > 0 ? 0 : -1;
}

int webpw_reply(uint32_t id, char *rep, size_t len) {
    if (!answered((int)id)) return 0;
    if (Q.vid && Q.vid == (int)id) {            /* is the vault still open, while something of it is on the screen */
        Q.vid = 0;
        if (Q.kind && !has(rep, "\"state\":\"pair\"")) { if (Q.p) fail(Q.p, "locked"); else close_sheet(); }
        return 1;
    }
    Peer *p = NULL;
    for (int i = 0; i < WEBPW_PEERS; i++) if (peers[i].st == VAULT && peers[i].vid == (int)id) p = &peers[i];
    if (!p) return 1;                           /* the browser that asked has gone */
    p->vid = 0;
    char err[48];
    int what = p->ask;
    double now = now_s();
    const char *a = wp_answer(rep, len, err, sizeof err);
    if (!a && what != A_REFUSED) { fail(p, err); return 1; }
    int locked = has(a, "\"state\":\"locked\""), none = has(a, "\"state\":\"none\"");
    /* asked by the person, and the answer comes after an agent took the input: not to them any more */
    if ((what == A_PAIR || what == A_OFFER || what == A_LOOK || what == A_COPY || (what == A_UNLOCK && locked)) && agent()) { fail(p, "refused"); return 1; }
    switch (what) {
    case A_UNLOCK:
        if (!locked) { say(p, none ? "{\"state\":\"none\"}" : "{\"state\":\"open\"}", 16); break; }
        if (!p->end) {
            if (!wg_take(&G, WG_UNLOCK, now)) { fail(p, "too-many"); break; }
            open_window(p);
            p->end = now + PERSON_S;
        }
        if (now > p->end) { fail(p, "cancelled"); break; }
        p->st = UNLOCKING;                      /* asked again in a second */
        p->until = now + 1;
        break;
    case A_PAIR: {
        uint8_t rnd[24];
        if (locked || none) { fail(p, none ? "none" : "locked"); break; }
        if (Q.kind) { fail(p, "busy"); break; }
        if (getrandom(rnd, sizeof rnd, 0) != sizeof rnd || wg_pair(&G, now, rnd)) { fail(p, "too-many"); break; }
        explicit_bzero(rnd, sizeof rnd);
        char more[64], b[64];
        snprintf(more, sizeof more, ",\"code\":\"%s\",\"seconds\":%d", G.code, (int)WG_CODE_S);
        char *j = sheet_json("pair", p, "", more, NULL);
        explicit_bzero(more, sizeof more);
        if (!j) { wg_unpair(&G); fail(p, "failed"); break; }
        int n = snprintf(b, sizeof b, "{\"pair\":\"%s\"}", G.pair);
        open_sheet(Q_PAIR, NULL, j, 0);
        say(p, b, (size_t)n);
        break;
    }
    case A_OFFER: case A_LOOK: {
        int save = what == A_LOOK;
        if (Q.kind) { fail(p, "busy"); break; }
        if (!wg_take(&G, WG_PROMPT, now)) { fail(p, "too-many"); break; }
        char *j = sheet_json(save ? "save" : "pick", p, save ? "ou" : "ow", "", a);
        if (!j) { fail(p, "failed"); break; }
        open_sheet(save ? Q_SAVE : Q_PICK, p, j, save ? has(a, ",\"status\":\"same\"}") : has(a, ",\"logins\":[]") || (!strcmp(p->r->what, "code") && !has(a, "\"code\":true")));
        break;
    }
    case A_FILL: drop(p); break;                /* lord-vault answered the browser */
    case A_COPY: if (copied(a)) fail(p, "failed"); else say(p, "{}", 2); break;
    case A_SAVE: say(p, "{\"saved\":true}", 14); break;
    case A_REFUSED: fail(p, "cancelled"); break;
    case A_DONE: say(p, "{}", 2); break;
    default: say(p, a, strlen(a));              /* A_PASS, A_KEY, A_ALLOW */
    }
    return 1;
}

const char *webpw_sheet(void) { return Q.kind && Q.json ? Q.json : ""; }

static int hex32(const char *s) { return strlen(s) == 32 && strspn(s, "0123456789abcdef") == 32; }

/* a category's id, as lord-vault makes and checks them (vault/kdbxmap.c kmap_cat) */
static int cat_id(const char *s) {
    size_t n = strlen(s);
    return n && n <= 64 && strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == n;
}

int webpw_answer(unsigned n, const char *what, const char *id, const char *rev, int always, const char *cat) {
    if (!Q.kind || n != Q.n || now_s() - Q.since < SOON_S || agent()) return -1;
    Peer *p = Q.p;
    int kind = Q.kind, empty = Q.empty, ch = 0;
    char more[128] = "";
    if (!strcmp(what, "cancel")) ch = 'c';
    else if (kind == Q_PICK && !strcmp(what, "pick") && hex32(id)) ch = 'p';
    else if (kind == Q_SAVE && !strcmp(what, "save") && !empty && ((!id[0] && !rev[0]) || (hex32(id) && hex32(rev)))) ch = 's';
    else if (kind == Q_SAVE && !strcmp(what, "never")) ch = 'n';
    if (!ch) return -1;
    Q.p = NULL;                                 /* the question goes on without its window */
    close_sheet();
    if (!p) return 0;
    if (ch == 'c') {
        if (empty) fail(p, "cancelled"); else ask(p, A_REFUSED, "web-refused", "k", "");
    } else if (ch == 'p') {
        snprintf(more, sizeof more, ",\"id\":\"%s\"%s", id, always ? ",\"always\":true" : "");
        ask(p, A_ALLOW, "web-allow", "ko", more);
    } else if (ch == 's') {
        if (id[0]) snprintf(more, sizeof more, ",\"id\":\"%s\",\"rev\":\"%s\"", id, rev);
        else if (cat_id(cat)) snprintf(more, sizeof more, ",\"cat\":\"%s\"", cat);
        ask(p, A_SAVE, "web-save", "koup", more);
    } else {
        p->r->on = 1;
        ask(p, A_REFUSED, "web-never", "kon", "");      /* (not a refusal of the browser; to it, the answer is the same) */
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
    else if (H.on && !H.on(p->browser)) fail(p, "off");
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
        if (!p->st || now <= p->until) continue;
        if (p->st == UNLOCKING) ask(p, A_UNLOCK, "web-hello", "", "");
        else if (p->st == READING) drop(p);
        else fail(p, p->st == SHEET ? "cancelled" : "failed");
    }
    if (Q.kind == Q_PAIR && !wg_live(&G, now)) close_sheet();
    if (Q.kind && !Q.vid && now - Q.look >= 1) {
        static const char hello[] = "{\"op\":\"web-hello\",\"v\":\"main\"}";
        int id = vault_ask(hello, sizeof hello - 1, NULL);
        Q.look = now;
        if (id > 0) Q.vid = id; else if (Q.p) fail(Q.p, "failed"); else close_sheet();
    }
    if (n > 0 && pf[0].fd == lfd && pf[0].revents) take_peers();        /* last: a new peer's number may be one just closed */
}

int webpw_timeout_ms(void) {
    double now = now_s(), best = Q.kind ? Q.look + 1 : 0;
    if (lfd < 0) return -1;
    for (int i = 0; i < WEBPW_PEERS; i++) if (peers[i].st && (!best || peers[i].until < best)) best = peers[i].until;
    return !best ? -1 : best <= now ? 0 : (int)((best - now) * 1000) + 1;
}
