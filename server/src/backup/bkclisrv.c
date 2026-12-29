/* bkclisrv.c — lord-server's end of the lordos-backup command's session channel (bkcli.h; docs/SYSTEM.md "Backups
 * from the terminal"; approved by the maintainer 2026-11-29; AGENTS.md "The lordos-backup command's session channel").
 *
 * `lordos-backup` asks the person's running session, so the one backup thread (backup.c) does everything and no
 * second engine ever works on a destination. The endpoint: $XDG_RUNTIME_DIR/lordos-backup.sock, AF_UNIX stream,
 * made 0600 under umask 0177, never replacing anything that isn't a socket of ours or one another lord-server still
 * listens on; only in a session's lord-server
 * whose backups run (never the login screen's: no backup_start there; an --app process has no backups). A peer is
 * kept only when SO_PEERCRED says it runs as this lord-server's own uid and its process (by its pidfd where the kernel
 * has one, kbi_peer_proc) is not in a sandbox (dndg_proc_sandboxed: no Flatpak app, nothing in another root or
 * mount, pid or user namespace); at most BKCLISRV_PEERS at a time, more are closed at once. Each sends one request
 * line (bkcli_req_parse: a closed verb and checked fields, nothing else) within BC_READ_MS; a line that doesn't
 * parse, a longer one, or anything after it is answered BKCLI_USAGE and closed. The request is done here, on the main
 * thread, by the same backup_* calls lord.backup makes (js_backup.c), with their checks; the answer is written as the
 * peer reads it (within BC_WRITE_MS) and the connection closed. The request's buffer is wiped (it may hold a
 * passphrase; its memory is locked). With `in`, the same is asked of one job's destination, by its id. `open` is backup_keys_ask's "open", never another
 * question of it, and only with what is typed: a security key's touch is asked for by the window, which says what it is for. It is refused while the screen is
 * locked or a viewer or an agent may be who types (bkclisrv_set_who, asked again while it goes on), and to a program of another session (one that came in by
 * SSH: its control group isn't in this session's); told by its number only to who asks with it, without the recovery key of a question of the app's;
 * cancelled BC_OPEN_MS after the command stopped asking; and once they are open the person is told on the screen, with a button that shuts them. It runs no command and reads no file for the peer but the snapshot listings backup_ls_json makes.
 *
 * This is the thread that draws the desktop, so it never waits for the destination's disk: a request that only the disk
 * can answer (list, ls, a new destination, the first status) leaves its peer waiting (state 3) and is answered when
 * Backups has it (settle), or fails after BC_DISK_MS. */
#include "bkclisrv.h"
#include "bkcli.h"
#include "backup.h"
#include "../sec/json.h"
#include "../wl/dndgate.h"
#include "../wl/kbinhibit.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define BC_READ_MS  5000            /* to send the request line */
#define BC_WRITE_MS 30000           /* to take the whole answer */
#define BC_DISK_MS  50000           /* what only the disk knows (list, ls, a new destination): then it failed */
#define BC_FIRST_MS 2000            /* status: for the destination's first look; then it is said as it is, "checking" */

#ifdef BKO_TEST
int bc_open_ms = 30000;             /* as bko_told_s: short only where silence is what is looked at */
#define BC_OPEN_MS bc_open_ms
#endif
#ifndef BC_OPEN_MS
#define BC_OPEN_MS  6000            /* `open` goes on while its command asks how it goes */
#endif

typedef struct {
    int fd, state;                  /* 0 free, 1 reading its line, 2 writing the answer, 3 waiting for the disk */
    long long deadline;
    char *buf;                      /* the request (BKCLI_LINE_MAX bytes) */
    size_t n;
    char *out;                      /* the answer */
    size_t on, off;
    int verb;                       /* waiting: what for (never a passphrase) */
    long look;
    char id[BKCLI_ID_LEN], *rel;
    char job[BKCLI_AT_ID], dest[BKCLI_AT_ID];
    int outside;                    /* its program isn't this session's */
} BcPeer;

static int lfd = -1;
static BcPeer peers[BKCLISRV_PEERS];
static int (*who_asks)(void);
/* The command's opening, one at a time. Only open_turn ends it, whatever else happens to it: the words of the channel only leave what they want here. Nothing is
 * open until open_turn has looked at who is here once more and accepts it, and what is accepted is told to the person by whoever keeps the keys (bkopen.h) */
static struct Opening {
    int id, going, stop;            /* backup_keys_ask's number, 0 none; it hasn't ended; its command is gone or wants no more */
    long long seen;
    char st[12], code[40];          /* how it goes, for the command */
} opn, opn_was;                     /* and the one before it, which has ended: its command may not have heard yet how */

void bkclisrv_set_who(int (*who)(void)) { who_asks = who; }

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void unbuf(BcPeer *p) {
    if (!p->buf) return;
    explicit_bzero(p->buf, BKCLI_LINE_MAX);
    munlock(p->buf, BKCLI_LINE_MAX);
    free(p->buf);
    p->buf = NULL;
}

static void drop(BcPeer *p) {
    if (p->fd >= 0) close(p->fd);
    unbuf(p);
    free(p->out);
    free(p->rel);
    memset(p, 0, sizeof *p);
    p->fd = -1;
}

int bkclisrv_start(void) {
    for (int i = 0; i < BKCLISRV_PEERS; i++) peers[i].fd = -1;
    if (lfd >= 0 || backup_fd() < 0) return -1;
    const char *rt = getenv("XDG_RUNTIME_DIR");
    char path[sizeof ((struct sockaddr_un *)0)->sun_path];
    if (!rt || rt[0] != '/' || snprintf(path, sizeof path, "%s/%s", rt, BKCLI_SOCK) >= (int)sizeof path) return -1;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    memcpy(a.sun_path, path, strlen(path) + 1);
    struct stat st;
    if (!lstat(path, &st)) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid != getuid()) return -1;
        /* another lord-server of this person still answers there (a second session on the same runtime folder):
         * it keeps it; only a stale socket (nobody listening) is replaced */
        int t = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        int live = t >= 0 && connect(t, (struct sockaddr *)&a, sizeof a) == 0;
        if (t >= 0) close(t);
        if (live) { fprintf(stderr, "backup: another session answers on %s: no lordos-backup channel here\n", path); return -1; }
        unlink(path);
    }
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return -1;
    mode_t old = umask(0177);
    int r = bind(s, (struct sockaddr *)&a, sizeof a);
    umask(old);
    if (r || chmod(path, 0600) || listen(s, BKCLISRV_PEERS)) { close(s); return -1; }
    lfd = s;
    fprintf(stderr, "backup: the lordos-backup command's channel is listening (%s)\n", path);
    return 0;
}

/* the control group of that process ("0::/…"), -1: this one's. "": it can't be told */
static void group_of(int procfd, char *out, size_t n) {
    char b[2048];
    int fd = procfd >= 0 ? openat(procfd, "cgroup", O_RDONLY | O_CLOEXEC) : open("/proc/self/cgroup", O_RDONLY | O_CLOEXEC);
    ssize_t k = fd >= 0 ? read(fd, b, sizeof b - 1) : 0;
    if (fd >= 0) close(fd);
    b[k > 0 ? k : 0] = 0;
    char *s = strstr(b, "0::/"), *e = s ? strchr(s, '\n') : NULL;
    if (e) *e = 0;
    snprintf(out, n, "%s", s && e && strlen(s + 3) < n ? s + 3 : "");
}
static int outside(int procfd) {
    char mine[1024], its[1024];
    group_of(-1, mine, sizeof mine);
    if (procfd >= 0) group_of(procfd, its, sizeof its); else its[0] = 0;
    return !bkcli_same_session(mine, its);
}

static void take_peers(void) {
    for (;;) {
        int c = accept4(lfd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (c < 0) return;
        struct ucred cr;
        socklen_t cl = sizeof cr;
        BcPeer *p = NULL;
        for (int i = 0; i < BKCLISRV_PEERS && !p; i++) if (!peers[i].state) p = &peers[i];
        if (!p || getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &cl) || cl != sizeof cr || cr.uid != getuid()) { close(c); continue; }
        /* not a sandboxed process of the same person (a Flatpak app that was given the runtime folder, a container) */
        int procfd = kbi_peer_proc(c, (int)cr.pid);
        int sandboxed = dndg_proc_sandboxed(procfd), away = outside(procfd);
        if (procfd >= 0) close(procfd);
        if (sandboxed) { fprintf(stderr, "backup: refused a lordos-backup peer in a sandbox (pid %d)\n", (int)cr.pid); close(c); continue; }
        char *buf = malloc(BKCLI_LINE_MAX);
        if (!buf) { close(c); continue; }
        mlock(buf, BKCLI_LINE_MAX);             /* what is typed isn't swapped out, where the limit lets it */
        memset(p, 0, sizeof *p);
        p->fd = c;
        p->state = 1;
        p->outside = away;
        p->buf = buf;
        p->deadline = now_ms() + BC_READ_MS;
    }
}

static void answer_owned(BcPeer *p, int code, const char *payload) {
    size_t k = payload ? strlen(payload) : 0;
    char *o = malloc(k + 4);
    size_t n = o ? bkcli_answer_format(code, payload, o, k + 4) : 0;
    if (!n) {                           /* too large or no memory: say it failed */
        free(o);
        o = malloc(64);
        n = o ? bkcli_answer_format(BKCLI_FAILED, "backup.readFailed", o, 64) : 0;
        if (!n) { drop(p); return; }
    }
    unbuf(p);
    p->out = o;
    p->on = n;
    p->off = 0;
    p->state = 2;
    p->deadline = now_ms() + BC_WRITE_MS;
}

/* the settings as they are, with one change, through backup_configure (the same checks as lord.backup.configure) */
static int reconfigure(const BkCliReq *q, char *err, size_t en) {
    char *cj = backup_config_json();
    JDoc d;
    if (!cj || json_parse(cj, strlen(cj), &d, NULL, 0) || !d.root || d.root->type != J_OBJ) {
        free(cj);
        snprintf(err, en, "backup.badConfig");
        return -1;
    }
    const char *dest = json_str(d.root, "dest"), *iv = json_str(d.root, "interval");
    int batt = json_bool(d.root, "pauseOnBattery", 1), enc = json_bool(d.root, "encrypt", 0);
    const JVal *ex = json_get(d.root, "exclude");
    const char *excl[BKCLI_RELS + 1];
    int ne = 0;
    for (const JVal *e = ex && ex->type == J_ARR ? ex->kid : NULL; e && ne < BKCLI_RELS; e = e->next) {
        if (e->type != J_STR) continue;
        if (q->verb == BKCLI_EXCL_REMOVE && !strcmp(e->str, q->rels[0])) continue;
        if (q->verb == BKCLI_EXCL_ADD && !strcmp(e->str, q->rels[0])) continue;      /* added again below: once */
        excl[ne++] = e->str;
    }
    if (q->verb == BKCLI_EXCL_ADD) {
        if (ne >= BKCLI_RELS) { json_free(&d); free(cj); snprintf(err, en, "backup.tooManyExclusions"); return -1; }
        excl[ne++] = q->rels[0];
    }
    if (q->verb == BKCLI_DEST) dest = q->path;
    if (q->verb == BKCLI_INTERVAL) iv = q->path;
    if (q->verb == BKCLI_BATTERY) batt = q->flag;
    if (q->verb == BKCLI_UNLOCK) enc = 1;               /* setting encryption up: as the app's "Encrypt" does */
    size_t cap = 512 + (dest ? strlen(dest) * 6 : 0);
    for (int i = 0; i < ne; i++) cap += strlen(excl[i]) * 6 + 4;
    char *s = malloc(cap);
    int r = -1;
    if (s) {
        size_t o = (size_t)snprintf(s, cap, "{\"dest\":");
        o += json_quote(s + o, cap - o, dest ? dest : "");
        o += (size_t)snprintf(s + o, cap - o, ",\"interval\":");
        o += json_quote(s + o, cap - o, iv ? iv : "hourly");
        o += (size_t)snprintf(s + o, cap - o, ",\"pauseOnBattery\":%s,\"encrypt\":%s,\"exclude\":[", batt ? "true" : "false", enc ? "true" : "false");
        for (int i = 0; i < ne; i++) {
            if (i) s[o++] = ',';
            o += json_quote(s + o, cap - o, excl[i]);
        }
        snprintf(s + o, cap - o, "]}");
        r = backup_configure(s, err, en);
        free(s);
    } else snprintf(err, en, "backup.saveFailed");
    json_free(&d);
    free(cj);
    return r;
}

/* which one, for the _at functions: NULL without `in` */
static const BkAt *at_of(const char *job, const char *dest, BkAt *a) {
    if (!job[0]) return NULL;
    *a = (BkAt){ .job = job, .dest = dest[0] ? dest : NULL };
    return a;
}

static void said(const BcPeer *p, const char *err) {
    fprintf(stderr, "backup: lordos-backup %s%s%s\n", bkcli_verb_name(p->verb), err ? ": " : "", err ? err : "");
}

/* answers a peer waiting for the disk if Backups has what it asked for (late: its time is over). 0: still waiting */
static int settle(BcPeer *p, int late) {
    char err[256] = "";
    char *j = NULL;
    BkAt a_;
    const BkAt *at = at_of(p->job, p->dest, &a_);
    if (p->verb == BKCLI_DEST) {
        int r = backup_choice(err, sizeof err);
        if (r > 0 && !late) return 0;
        if (r > 0) { backup_choice_drop(); r = backup_choice(err, sizeof err); }
        said(p, r ? err : NULL);
        answer_owned(p, r ? BKCLI_FAILED : BKCLI_OK, r ? (err[0] ? err : "sys.unknown") : "");
        return 1;
    }
    if (p->verb == BKCLI_LS) {
        if (!(j = backup_ls_json_at(at, p->id, p->rel, err, sizeof err)) && !err[0] && !late) return 0;
    } else if (!backup_looked_at(at, p->look) && !late) return 0;
    else j = p->verb == BKCLI_LIST ? backup_looked_at(at, p->look) ? backup_list_json_at(at, err, sizeof err) : NULL : backup_status_json();
    if (!j && !err[0]) snprintf(err, sizeof err, "backup.readFailed");
    said(p, j ? NULL : err);
    answer_owned(p, j ? BKCLI_OK : BKCLI_FAILED, j ? j : err);
    free(j);
    return 1;
}

static void await_disk(BcPeer *p, const BkCliReq *q, int ms) {
    p->verb = q->verb;
    memcpy(p->id, q->id, sizeof p->id);
    memcpy(p->job, q->job, sizeof p->job);
    memcpy(p->dest, q->dest, sizeof p->dest);
    p->rel = strdup(q->verb == BKCLI_LS ? q->rels[0] : "");
    char err[256] = "";
    BkAt a;
    p->look = q->verb == BKCLI_LIST ? backup_look_at(at_of(p->job, p->dest, &a), err, sizeof err) : 0;
    if (!p->rel || err[0]) { answer_owned(p, BKCLI_FAILED, err[0] ? err : "backup.readFailed"); return; }
    unbuf(p);
    p->state = 3;
    p->deadline = now_ms() + ms;
    settle(p, 0);
}

/* ---- opening encrypted backups (docs/BACKUP-KEYS.md) ---- */

/* why it can't be done from a terminal now, or NULL */
static const char *open_no(void) {
    int who = who_asks ? who_asks() : 1;
    return !who ? NULL : who == 2 ? "hands.refused" : "backup.keys.afar";
}

static int open_ask(const BcPeer *p, const BkCliReq *q, char *out, size_t n, char *err, size_t en) {
    const char *no = p->outside ? "backup.keys.afar" : opn.going ? "backup.busy" : open_no();
    int rec = !strcmp(q->path, "recovery");
    if (no || !q->dest[0]) { snprintf(err, en, "%s", no ? no : "backup.noSuchJob"); return -1; }
    int id = backup_keys_ask(&(BackupKeysAsk){ .what = "open", .proof = q->path, .job = q->job, .dest = q->dest, .terminal = 1, .proof_password = rec ? NULL : q->pass, .proof_recovery = rec ? q->pass : NULL }, err, en);
    if (id < 0) return -1;
    opn_was = opn;
    memset(&opn, 0, sizeof opn);
    opn.id = id;
    opn.going = 1;
    opn.seen = now_ms();
    snprintf(opn.st, sizeof opn.st, "work");
    snprintf(out, n, "{\"id\":%d}", id);
    return 0;
}

static void open_ends(const char *code) {
    snprintf(opn.st, sizeof opn.st, "%s", code ? "error" : "done");
    snprintf(opn.code, sizeof opn.code, "%s", code ? code : "");
    opn.going = 0;
}
/* Each time round the main loop, and before a word about it is answered */
static void open_turn(void) {
    if (!opn.going) return;
    if (now_ms() - opn.seen > BC_OPEN_MS) opn.stop = 1;
    const char *no = open_no();
    if (no || opn.stop) {
        backup_keys_cancel(opn.id);
        if (no) { backup_away(); fprintf(stderr, "backup: lordos-backup open: %s\n", no); }         /* and what was open before */
        open_ends(!no ? "cancelled" : !strcmp(no, "hands.refused") ? "agent" : "afar");
        return;
    }
    char *j = backup_keys_op();
    size_t len = j ? strlen(j) : 0;
    JDoc d;
    int now = 0;
    /* by its number, before anything of it is copied: a question of the app's may have a new recovery key in it */
    if (!j || sscanf(j, "{\"id\":%d,", &now) != 1 || now != opn.id || json_parse(j, len, &d, NULL, 0)) open_ends("failed");
    else {
        const char *st = json_str(d.root, "st"), *code = json_str(d.root, "code");
        if (st && !strcmp(st, "confirm")) open_ends(backup_keys_accept(opn.id) ? "cancelled" : NULL);
        else if (!st || strcmp(st, "work")) open_ends(code && code[0] && strlen(code) < sizeof opn.code ? code : "failed");     /* (one of a terminal has no other end) */
        json_free(&d);
    }
    if (j) explicit_bzero(j, len);
    free(j);
}

static int open_state(int id, char *out, size_t n) {
    const struct Opening *o_ = id == opn.id ? &opn : &opn_was;
    if (!id || id != o_->id) return -1;
    if (o_ == &opn) opn.seen = now_ms();
#ifdef BC_MUTANT_STATE                                              /* (whoever asks how it goes ends it, before it was looked at) */
    char *j_ = backup_keys_op();
    if (opn.going && j_ && (strstr(j_, "\"confirm\"") || strstr(j_, "\"done\""))) open_ends(NULL);
    free(j_);
#endif
    size_t o = (size_t)snprintf(out, n, "{\"st\":\"%s\",\"left\":0,\"code\":", o_->st);
    o += json_quote(out + o, n - o, o_->code);
    snprintf(out + o, n - o, "}");
    return 0;
}

static void handle(BcPeer *p, BkCliReq *q) {
    char err[256] = "";
    char *j = NULL;
    int r = 0, json = 0;
    char small[256] = "";
    BkAt a_;
    const BkAt *at = at_of(q->job, q->dest, &a_);
    switch (q->verb) {
    case BKCLI_STATUS:
        if (!backup_looked(0)) { await_disk(p, q, BC_FIRST_MS); return; }
        j = backup_status_json(); json = 1; break;
    case BKCLI_CONFIG: j = backup_config_json(); json = 1; break;
    case BKCLI_LIST: case BKCLI_LS: await_disk(p, q, BC_DISK_MS); return;
    case BKCLI_JOBS:   j = backup_settings_json(); json = 1; break;
    case BKCLI_NOW_ALL: a_ = (BkAt){ .all = 1 }; r = backup_run_now_at(&a_, err, sizeof err); break;
    case BKCLI_NOW:    r = backup_run_now_at(at, err, sizeof err); break;
    case BKCLI_STOP:   if (at) r = backup_cancel_at(at, err, sizeof err); else backup_cancel(); break;
    case BKCLI_PAUSE:  if (at) r = backup_pause_at(at, 1, err, sizeof err); else backup_pause(1); break;
    case BKCLI_RESUME: if (at) r = backup_pause_at(at, 0, err, sizeof err); else backup_pause(0); break;
    case BKCLI_LOCK:   if (at) r = backup_lock_at(at, err, sizeof err); else backup_lock(); break;
    case BKCLI_DELETE: r = backup_delete_at(at, q->id, err, sizeof err); break;
    case BKCLI_OPEN:   if (!(r = open_ask(p, q, small, sizeof small, err, sizeof err))) { j = strdup(small); json = 1; } break;
    case BKCLI_OPEN_STATE: if (!(j = open_state(q->op, small, sizeof small) ? NULL : strdup(small))) snprintf(err, sizeof err, "backup.keys.failed"); json = 1; break;
    case BKCLI_OPEN_CANCEL: if (q->op == opn.id) { opn.stop = 1; open_turn(); } break;
    case BKCLI_RESTORE:
        r = backup_restore_list_at(at, q->id, q->rels, q->nrels, q->flag, q->suffix, q->path[0] ? q->path : NULL, err, sizeof err);
        break;
    case BKCLI_DEST:
        r = reconfigure(q, err, sizeof err);
        if (!r) { await_disk(p, q, BC_DISK_MS); return; }
        break;
    case BKCLI_INTERVAL: case BKCLI_EXCL_ADD: case BKCLI_EXCL_REMOVE: case BKCLI_BATTERY:
        r = reconfigure(q, err, sizeof err);
        break;
    case BKCLI_UNLOCK:
        r = q->flag ? reconfigure(q, err, sizeof err) : 0;
        if (!r) r = at ? backup_unlock_at(at, q->pass, 0, err, sizeof err) : backup_unlock(q->pass, q->flag, err, sizeof err);
        break;
    default: r = -1; break;
    }
    if (q->verb != BKCLI_OPEN_STATE) fprintf(stderr, "backup: lordos-backup %s%s%s\n", bkcli_verb_name(q->verb), r || (json && !j) ? ": " : "",
            r || (json && !j) ? (err[0] ? err : "failed") : "");
    if (json) {
        if (j) answer_owned(p, BKCLI_OK, j);
        else answer_owned(p, BKCLI_FAILED, err[0] ? err : "backup.notRunning");
        free(j);
        return;
    }
    answer_owned(p, r ? BKCLI_FAILED : BKCLI_OK, r ? (err[0] ? err : "sys.unknown") : "");
}

static void write_peer(BcPeer *p);

static void read_peer(BcPeer *p) {
    ssize_t r = recv(p->fd, p->buf + p->n, BKCLI_LINE_MAX - p->n, MSG_DONTWAIT);
    if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) { drop(p); return; }
    if (r < 0) return;
    size_t was = p->n;
    p->n += (size_t)r;
    char *nl = memchr(p->buf + was, '\n', p->n - was);
    if (!nl) { if (p->n == BKCLI_LINE_MAX) { answer_owned(p, BKCLI_USAGE, ""); if (p->state == 2) write_peer(p); } return; }
    size_t len = (size_t)(nl - p->buf) + 1;
    BkCliReq q;
    if (len != p->n || bkcli_req_parse(p->buf, len, &q)) { answer_owned(p, BKCLI_USAGE, ""); if (p->state == 2) write_peer(p); return; }
    handle(p, &q);
    explicit_bzero(&q, sizeof q);
    if (p->state == 2) write_peer(p);       /* most answers fit the socket's buffer at once */
}

static void write_peer(BcPeer *p) {
    while (p->off < p->on) {
        ssize_t w = send(p->fd, p->out + p->off, p->on - p->off, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && errno == EAGAIN) return;
        if (w <= 0) { drop(p); return; }
        p->off += (size_t)w;
    }
    drop(p);
}

int bkclisrv_pollfds(struct pollfd *pf, int max) {
    int n = 0;
    if (lfd < 0 || max < 1) return 0;
    pf[n++] = (struct pollfd){ lfd, POLLIN, 0 };
    for (int i = 0; i < BKCLISRV_PEERS && n < max; i++)
        if (peers[i].state) pf[n++] = (struct pollfd){ peers[i].fd, (short)(peers[i].state == 1 ? POLLIN : peers[i].state == 3 ? 0 : POLLOUT), 0 };
    return n;
}

void bkclisrv_dispatch(const struct pollfd *pf, int n) {
    if (lfd < 0) return;
#ifndef BC_LATE                                                     /* (the test's: as if it ended right after this) */
    open_turn();
#endif
    for (int k = 0; k < n; k++) {
        if (!pf[k].revents) continue;
        if (pf[k].fd == lfd) { take_peers(); continue; }
        for (int i = 0; i < BKCLISRV_PEERS; i++) {
            BcPeer *p = &peers[i];
            if (!p->state || p->fd != pf[k].fd) continue;
            if (p->state == 1) read_peer(p);
            else if (pf[k].revents & (POLLERR | POLLHUP | POLLNVAL)) drop(p);
            else if (p->state == 2) write_peer(p);
            break;
        }
    }
    open_turn();
    long long now = now_ms();
    for (int i = 0; i < BKCLISRV_PEERS; i++) {
        BcPeer *p = &peers[i];
        /* backup_dispatch runs before this one, for the event that says the disk has answered */
        if (p->state == 3 && settle(p, now > p->deadline) && p->state == 2) write_peer(p);
        else if (p->state && now > p->deadline) drop(p);
    }
}

int bkclisrv_timeout_ms(void) {
    long long now = now_ms(), best = opn.going ? opn.seen + BC_OPEN_MS + 1 - now : -1;
    if (opn.going && best < 0) best = 0;
    for (int i = 0; i < BKCLISRV_PEERS; i++) {
        if (!peers[i].state) continue;
        long long left = peers[i].deadline - now;
        if (left < 0) left = 0;
        if (best < 0 || left < best) best = left;
    }
    return best < 0 ? -1 : (int)(best + 1);
}
