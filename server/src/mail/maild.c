/* maild.c — lord-maild: the helper that speaks IMAP, SMTP, CalDAV and CardDAV for Mail,
 * Calendar, Contacts and Reminders (see maild.h, proto.h and docs/MAIL.md).
 *
 * lord-server starts it with a fixed path, no arguments, a minimal environment and the channel on
 * fd 3. Before reading anything from the network it:
 *   - dies with lord-server (PR_SET_PDEATHSIG) and never dumps core;
 *   - loads the system CA bundle and the local time zone;
 *   - receives the cache folder as an open fd (MQ_INIT) and locks itself in with the shared
 *     helper sandbox (sandbox_apply_helper): Landlock with read-only /usr and the zoneinfo, write
 *     access only below the cache folder; seccomp without socket/connect/bind/exec/fork; no
 *     capabilities. It cannot open a single socket: every connection comes from lord-server,
 *     which only connects to the servers of the configured accounts. */
#include "maild.h"
#include "oauth.h"
#include "proto.h"
#include "graph.h"
#include "ical.h"
#include "mime.h"
#include "../doc/proto.h"
#include "../sec/sandbox.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define SOCK 3

pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;
int cache_fd = -1;
Account *accounts[MAIL_MAX_ACCOUNTS * 2];
int naccounts;
static pthread_mutex_t send_mu = PTHREAD_MUTEX_INITIALIZER;
static int debug;

void dbg(const char *fmt, ...) {
    if (!debug) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "lord-maild: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

/* ---- channel ---- */

static void send_raw(uint32_t op, uint32_t id, const char *json, size_t len, const int *fds, int nfds) {
    pthread_mutex_lock(&send_mu);
    if (doc_send(SOCK, op, id, json, len, fds, nfds)) dbg("send failed: %s", strerror(errno));
    pthread_mutex_unlock(&send_mu);
}

void reply_done(uint32_t id, JBuf *b) {
    if (b->oom) { jb_free(b); reply_err(id, "too-big", ""); return; }
    send_raw(MR_DONE, id, b->p ? b->p : "{}", b->p ? b->n : 2, NULL, 0);
    jb_free(b);
}

void reply_err(uint32_t id, const char *code, const char *detail) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"error\":");
    jb_str(&b, code);
    jb_raw(&b, ",\"detail\":");
    jb_str(&b, detail ? detail : "");
    jb_raw(&b, "}");
    send_raw(MR_ERR, id, b.p, b.n, NULL, 0);
    jb_free(&b);
}

void channel_send(uint32_t op, const char *json, size_t len) { send_raw(op, 0, json, len, NULL, 0); }
void channel_send_fds(uint32_t op, uint32_t id, const char *json, size_t len, const int *fds, int nfds) { send_raw(op, id, json, len, fds, nfds); }

void send_event(JBuf *b) {
    if (!b->oom && b->p) send_raw(MR_EVT, 0, b->p, b->n, NULL, 0);
    jb_free(b);
}

void reply_image(uint32_t id, const uint32_t *argb, int w, int h) {
    size_t bytes = (size_t)w * (size_t)h * 4;
    int fd = doc_memfd("lord-maild-img", argb, bytes);
    if (fd < 0) { reply_err(id, "image", "memfd"); return; }
    char j[64];
    snprintf(j, sizeof j, "{\"w\":%d,\"h\":%d}", w, h);
    send_raw(MR_IMG, id, j, strlen(j), &fd, 1);
    close(fd);
}

/* ---- connections through lord-server ---- */

typedef struct { uint32_t cid; int done, fd; char why[24]; } Pend;
static Pend pend[64];
static pthread_mutex_t pend_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pend_cv = PTHREAD_COND_INITIALIZER;
static uint32_t next_cid = 1;

int net_connect(const char *host, int port, char *why, size_t wcap) {
    pthread_mutex_lock(&pend_mu);
    int slot = -1;
    for (int i = 0; i < 64; i++) if (!pend[i].cid) { slot = i; break; }
    if (slot < 0) { pthread_mutex_unlock(&pend_mu); snprintf(why, wcap, "busy"); return -1; }
    uint32_t cid = next_cid++;
    pend[slot] = (Pend){ cid, 0, -1, "" };
    pthread_mutex_unlock(&pend_mu);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"host\":");
    jb_str(&b, host);
    jb_printf(&b, ",\"port\":%d}", port);
    send_raw(MR_CONNECT, cid, b.p, b.n, NULL, 0);
    jb_free(&b);
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 40;
    pthread_mutex_lock(&pend_mu);
    while (!pend[slot].done) if (pthread_cond_timedwait(&pend_cv, &pend_mu, &dl) == ETIMEDOUT) break;
    int fd = pend[slot].done ? pend[slot].fd : -1;
    snprintf(why, wcap, "%s", pend[slot].done ? pend[slot].why : "timeout");
    pend[slot].cid = 0;
    pthread_mutex_unlock(&pend_mu);
    return fd;
}

static void on_sock(DocMsg *m) {
    pthread_mutex_lock(&pend_mu);
    for (int i = 0; i < 64; i++) {
        if (pend[i].cid != m->h.id) continue;
        pend[i].done = 1;
        if (m->nfds >= 1) { pend[i].fd = m->fds[0]; m->fds[0] = -1; }
        else {
            JDoc d;
            snprintf(pend[i].why, sizeof pend[i].why, "connect");
            if (m->json && !json_parse(m->json, m->len, &d, NULL, 0)) {
                const char *e = json_str(d.root, "error");
                if (e) snprintf(pend[i].why, sizeof pend[i].why, "%s", e);
                json_free(&d);
            }
        }
    }
    pthread_cond_broadcast(&pend_cv);
    pthread_mutex_unlock(&pend_mu);
}

Conn *open_conn(const char *acct, int smtp, const char *host, int port, int tls_now, const char *pin, TlsInfo *ti, char *why, size_t wcap) {
    int fd = net_connect(host, port, why, wcap);
    if (fd < 0) return NULL;
    Conn *c = conn_new(fd, host, 60000);
    if (!c) { close(fd); snprintf(why, wcap, "memory"); return NULL; }
    if (tls_now) {
        if (conn_tls(c, pin, ti)) {
            snprintf(why, wcap, "%s", ti->code ? "cert" : "tls");
            if (ti->code) {
                JBuf b;
                jb_init(&b);
                jb_raw(&b, "{\"ev\":\"cert\",\"acct\":"); jb_str(&b, acct);
                jb_raw(&b, ",\"host\":"); jb_str(&b, host);
                jb_printf(&b, ",\"port\":%d,%s\"reason\":", port, smtp ? "\"smtp\":true," : ""); jb_str(&b, ti->reason);
                jb_raw(&b, ",\"subject\":"); jb_str(&b, ti->subject);
                jb_raw(&b, ",\"issuer\":"); jb_str(&b, ti->issuer);
                jb_raw(&b, ",\"sha256\":"); jb_str(&b, ti->sha256);
                jb_raw(&b, ",\"notAfter\":"); jb_str(&b, ti->not_after);
                jb_raw(&b, "}");
                send_event(&b);
            }
            conn_close(c);
            return NULL;
        }
    }
    return c;
}

/* ---- files ---- */

int fs_mkdirs(const char *rel) {
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", rel);
    for (char *s = tmp + 1; *s; s++) if (*s == '/') { *s = 0; mkdirat(cache_fd, tmp, 0700); *s = '/'; }
    return mkdirat(cache_fd, tmp, 0700) && errno != EEXIST ? -1 : 0;
}

static pthread_mutex_t fs_mu = PTHREAD_MUTEX_INITIALIZER;     /* fs_write and the sealing of an older plain file */
static int fs_write_raw(const char *rel, const void *data, size_t len);

char *fs_read(const char *rel, size_t *len, size_t max) {
    *len = 0;
    int fd = openat(cache_fd, rel, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (size_t)st.st_size > max + CC_OVERHEAD) { close(fd); return NULL; }
    char *b = malloc((size_t)st.st_size + 1);
    if (!b) { close(fd); return NULL; }
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = read(fd, b + got, (size_t)st.st_size - got);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
        got += (size_t)r;
    }
    close(fd);
    b[got] = 0;
    if (!cc_excluded(rel) && cc_is_sealed(b, got)) {
        /* sealed (cachecrypt.c): opens only with this session's key, and only under its own name */
        size_t pl;
        if (cc_open(rel, b, got, &pl)) { free(b); return NULL; }
        got = pl;
    } else if (!cc_excluded(rel) && cc_mode() == CC_KEY && got) {
        /* written in plain text by an older version: sealed now, unless something wrote it meanwhile */
        pthread_mutex_lock(&fs_mu);
        struct stat now;
        if (!fstatat(cache_fd, rel, &now, AT_SYMLINK_NOFOLLOW) && now.st_ino == st.st_ino && now.st_dev == st.st_dev) fs_write_raw(rel, b, got);
        pthread_mutex_unlock(&fs_mu);
    }
    if (got > max) { explicit_bzero(b, got); free(b); return NULL; }
    *len = got;
    return b;
}

int fs_write(const char *rel, const void *data, size_t len) {
    pthread_mutex_lock(&fs_mu);
    int r = fs_write_raw(rel, data, len);
    pthread_mutex_unlock(&fs_mu);
    return r;
}

static int fs_write_raw(const char *rel, const void *data, size_t len) {
    char *sealed = NULL;
    if (!cc_excluded(rel)) {
        if (cc_mode() == CC_LOCKED) return -1;      /* never plain text while the keyring is locked */
        if (cc_mode() == CC_KEY) {
            size_t sl;
            if (!(sealed = cc_seal(rel, data, len, &sl))) return -1;
            data = sealed;
            len = sl;
        }
    }
    char tmp[1100];
    static unsigned seq;
    snprintf(tmp, sizeof tmp, "%s.%u.%u.tmp", rel, (unsigned)getpid(), __atomic_add_fetch(&seq, 1, __ATOMIC_RELAXED));
    int fd = openat(cache_fd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        /* parent folder missing: create it */
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", rel);
        char *sl = strrchr(dir, '/');
        if (sl) { *sl = 0; fs_mkdirs(dir); }
        fd = openat(cache_fd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) { free(sealed); return -1; }
    }
    const char *p = data;
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, p + off, len - off);
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; close(fd); unlinkat(cache_fd, tmp, 0); free(sealed); return -1; }
        off += (size_t)w;
    }
    close(fd);
    free(sealed);
    if (renameat(cache_fd, tmp, cache_fd, rel)) { unlinkat(cache_fd, tmp, 0); return -1; }
    return 0;
}

int fs_exists(const char *rel) { struct stat st; return fstatat(cache_fd, rel, &st, AT_SYMLINK_NOFOLLOW) == 0; }
int fs_unlink(const char *rel) { return unlinkat(cache_fd, rel, 0); }
int fs_open_dir(const char *rel) { return openat(cache_fd, rel, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW); }

/* Files only: the sandbox lets us create folders but not remove them (no REMOVE_DIR). */
int fs_rmtree(const char *rel) {
    int dfd = openat(cache_fd, rel, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd < 0) return -1;
    DIR *d = fdopendir(dfd);
    if (!d) { close(dfd); return -1; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[1200];
        snprintf(sub, sizeof sub, "%s/%s", rel, e->d_name);
        if (e->d_type == DT_DIR) fs_rmtree(sub);
        else unlinkat(cache_fd, sub, 0);
    }
    closedir(d);
    return 0;
}

void fs_safe_name(const char *in, char *out, size_t cap) { mime_safe_filename(in, out, cap); }

void fs_hash(const char *s, char *out) {
    uint64_t h = 1469598103934665603ull;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ull; }
    snprintf(out, 17, "%016llx", (unsigned long long)h);
}

/* ---- jobs ---- */

Job *job_new(int kind, uint32_t req, int prio) {
    Job *j = calloc(1, sizeof *j);
    if (j) { j->kind = kind; j->req = req; j->prio = prio; }
    return j;
}

static void changed_event(Account *a, const char *folder) {
    JBuf e;
    jb_init(&e);
    jb_raw(&e, "{\"ev\":\"changed\",\"acct\":"); jb_str(&e, a->id);
    jb_raw(&e, ",\"folder\":"); jb_str(&e, folder);
    jb_raw(&e, "}");
    send_event(&e);
}

/* The server did what the job asked: what the request changed in the cache stays. */
void job_done(Job *j) { if (j) j->pending = JP_NONE; }

/* A job that ends without the server having done it (refused, offline, dropped from the queue): the cache goes back
 * to what it was, so a message that left the list returns and a flag that changed changes back. G not held. */
static void job_undo(Job *j) {
    Account *a = j->acct;
    if (!j->pending || !a) return;
    pthread_mutex_lock(&G);
    Folder *f = a->stop ? NULL : store_folder(a, j->folder, 0);
    int changed = 0;
    if (f && j->pending == JP_LEAVING) changed = store_leaving(f, j->uids, j->nuids, 0);
    else if (f && j->pending == JP_FLAGS && j->fold) {
        for (int k = 0; k < j->nuids; k++) {
            Msg *m = store_msg(f, j->uids[k]);
            if (!m) continue;
            uint64_t nf = (m->flags & ~j->fmask) | (j->fold[k] & j->fmask);
            if (nf == m->flags) continue;
            if (((nf ^ m->flags) & F_SEEN) && !(m->flags & F_LEAVING)) f->unread += (nf & F_SEEN) ? -1 : 1;
            m->flags = nf;
            f->dirty = 1; f->version++;
            changed++;
        }
        if (changed) store_save(a, f);
    }
    pthread_mutex_unlock(&G);
    j->pending = JP_NONE;
    if (changed) changed_event(a, j->folder);
}

void job_free(Job *j) {
    if (!j) return;
    job_undo(j);
    free(j->fold);
    for (int i = 0; i < j->nfds; i++) if (j->fds[i] >= 0) close(j->fds[i]);
    free(j->uids);
    free(j->arg);
    free(j);
}

void job_push(Account *a, Job *j) {
    pthread_mutex_lock(&a->qmu);
    /* higher priority first; same priority in order */
    Job **p = &a->jobs;
    while (*p && (*p)->prio >= j->prio) p = &(*p)->next;
    j->next = *p;
    *p = j;
    pthread_mutex_unlock(&a->qmu);
    uint64_t one = 1;
    if (write(a->wake, &one, sizeof one) < 0) { /* already signalled */ }
}

/* ---- what a long sync lets through (the rule: jobq.c) ---- */

Job *job_take_urgent(Account *a, int min_prio, int with_sync) {
    pthread_mutex_lock(&a->qmu);
    Job *j = job_take(&a->jobs, min_prio, with_sync);
    pthread_mutex_unlock(&a->qmu);
    return j;
}

Job *job_pop(Account *a) {
    pthread_mutex_lock(&a->qmu);
    Job *j = a->jobs;
    if (j) a->jobs = j->next;
    pthread_mutex_unlock(&a->qmu);
    return j;
}

/* ---- accounts ---- */

Account *acct_get(const char *id) {
    if (!id) return NULL;
    for (int i = 0; i < naccounts; i++) if (accounts[i] && !accounts[i]->stop && !strcmp(accounts[i]->id, id)) return accounts[i];
    return NULL;
}

void acct_status(Account *a, const char *status, const char *err) {
    pthread_mutex_lock(&G);
    /* the status it already had, said again with the same error (the worker says "idle" each time it goes back to
     * rest, after every job): not an event, so nobody reads or draws anything again for it (QA ws219, EV-1 and L) */
    int same = acct_status_same(a->status, a->told_error, a->status_told, status, err ? err : "");
    snprintf(a->status, sizeof a->status, "%s", status);
    if (err) snprintf(a->last_error, sizeof a->last_error, "%s", err);
    snprintf(a->told_error, sizeof a->told_error, "%s", err ? err : "");
    a->status_told = 1;
    pthread_mutex_unlock(&G);
    if (same) return;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"status\",\"acct\":"); jb_str(&b, a->id);
    jb_raw(&b, ",\"status\":"); jb_str(&b, status);
    jb_raw(&b, ",\"error\":"); jb_str(&b, err ? err : "");
    jb_raw(&b, "}");
    send_event(&b);
}

void acct_set_password(Account *a, const char *pw) {
    pthread_mutex_lock(&G);
    if (a->password) { explicit_bzero(a->password, strlen(a->password)); free(a->password); }
    a->password = pw ? strdup(pw) : NULL;
    a->need_auth_sent = 0;
    pthread_mutex_unlock(&G);
    sender_wake();                  /* mail kept in the outbox for want of the password */
    Job *j = job_new(a->kind[0] == 'd' ? J_DAV_SYNC : J_SYNC_ALL, 0, 1);
    if (j) job_push(a, j);
}

static int valid_id(const char *s) {
    if (!s || !*s || strlen(s) > 32) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) return 0;
    return 1;
}

static void server_from(const JVal *o, Server *s, int defport) {
    memset(s, 0, sizeof *s);
    if (!o) return;
    const char *h = json_str(o, "host");
    if (h) snprintf(s->host, sizeof s->host, "%s", h);
    s->port = (int)json_num(o, "port", defport);
    if (s->port <= 0 || s->port > 65535) s->port = defport;
    const char *sec = json_str(o, "security");
    s->sec = sec && !strcmp(sec, "starttls") ? SEC_STARTTLS : sec && !strcmp(sec, "none") ? SEC_NONE : SEC_SSL;
}

#define CPY(dst, src) snprintf(dst, sizeof dst, "%s", (src) ? (src) : "")

/* calendars: { mode: "pick", on: ["0123456789abcdef", …] } (#241). Anything else, or no such object, keeps the old
 * meaning: every calendar. Keys that are not 16 lower-case hex digits are skipped, at most MAIL_CAL_PICK_MAX. */
static void cal_pick_from(const JVal *o, Account *a) {
    a->calpick = 0;
    a->ncalon = 0;
    memset(a->calon, 0, sizeof a->calon);
    const char *mode = o && o->type == J_OBJ ? json_str(o, "mode") : NULL;
    if (!mode || strcmp(mode, "pick")) return;
    a->calpick = 1;
    const JVal *on = json_get(o, "on");
    for (const JVal *k = on && on->type == J_ARR ? on->kid : NULL; k && a->ncalon < MAIL_CAL_PICK_MAX; k = k->next) {
        if (k->type != J_STR || k->len != 16 || strspn(k->str, "0123456789abcdef") != 16) continue;
        memcpy(a->calon[a->ncalon], k->str, 16);
        a->calon[a->ncalon++][16] = 0;
    }
}

FocusSet blocked_senders;

void accounts_apply_config(const JVal *cfg) {
    rdap_on = json_bool(cfg, "rdapLookups", 0);
    rules_on_config(cfg);              /* (stage 6) rulesd.c */
    autoreply_on_config(cfg);          /* (stage 6) autoreplyd.c */
    {
        const JVal *bl = json_get(cfg, "blockedSenders");
        pthread_mutex_lock(&G);
        focus_set_free(&blocked_senders);
        focus_set_init(&blocked_senders);
        int k = 0;
        for (const JVal *e = bl && bl->type == J_ARR ? bl->kid : NULL; e && k < MAIL_BLOCKED_MAX; e = e->next, k++)
            if (e->type == J_STR && e->len < 256) focus_set_add(&blocked_senders, e->str);
        pthread_mutex_unlock(&G);
    }
    const JVal *acc = json_get(cfg, "accounts");
    int seen[MAIL_MAX_ACCOUNTS * 2] = { 0 };
    /* Mail deactivated (Store → Installed, sdk/appsoffactions.js): its accounts' workers stop, but the
     * accounts and what they keep on disk stay; davPaused: Calendar, Contacts and Reminders are all off */
    int paused_mail = json_bool(cfg, "mailPaused", 0), paused_dav = json_bool(cfg, "davPaused", 0);
    for (const JVal *a = acc && acc->type == J_ARR ? acc->kid : NULL; a; a = a->next) {
        const char *id = json_str(a, "id");
        if (!valid_id(id)) continue;
        const char *kind = json_str(a, "kind");
        Account tmp;
        memset(&tmp, 0, sizeof tmp);
        CPY(tmp.id, id);
        CPY(tmp.kind, kind && !strcmp(kind, "dav") ? "dav" : "mail");
        if (tmp.kind[0] == 'd' ? paused_dav : paused_mail) {
            /* paused: a running worker exits on its own (as when its server changes); nothing is dropped
             * (the loop below never touches a stopped account), and the next config without the pause
             * starts a new one */
            Account *cur = acct_get(id);
            if (cur) {
                cur->stop = 1;
                uint64_t one = 1;
                if (write(cur->wake, &one, sizeof one) < 0) { /* signalled */ }
            }
            continue;
        }
        if (!oauth_account_ok(a)) {
            /* a Microsoft sign-in account pointed at servers other than Microsoft's, or trusting a certificate by
             * hand (oauth.h): the access token is a bearer token, so this account does not run at all. lord-server
             * never saves such a file (mailc.c); like a paused account, nothing on disk is dropped. */
            fprintf(stderr, "lord-maild: %s: a sign-in account on servers that are not Microsoft's: not started\n", id);
            Account *cur = acct_get(id);
            if (cur) {
                pthread_mutex_lock(&G);
                oauth_forget(cur);
                pthread_mutex_unlock(&G);
                cur->stop = 1;
                uint64_t one = 1;
                if (write(cur->wake, &one, sizeof one) < 0) { /* signalled */ }
            }
            continue;
        }
        CPY(tmp.name, json_str(a, "name"));
        CPY(tmp.email, json_str(a, "email"));
        CPY(tmp.full_name, json_str(a, "fullName"));
        {
            /* identities: other From addresses of this account, each a name and a plain address */
            const JVal *al = json_get(a, "aliases");
            size_t o = 0;
            for (const JVal *k = al && al->type == J_ARR ? al->kid : NULL; k && o < sizeof tmp.aliases - 600; k = k->next) {
                const char *an = json_str(k, "name"), *ae = json_str(k, "email");
                if (!ae || !*ae || strlen(ae) > 254 || strpbrk(ae, " \t\r\n<>\"(),;:\\") || !strchr(ae, '@')) continue;
                if (an && (strlen(an) > 150 || strpbrk(an, "\t\r\n"))) an = "";
                o += (size_t)snprintf(tmp.aliases + o, sizeof tmp.aliases - o, "%s\t%s\n", an ? an : "", ae);
            }
        }
        CPY(tmp.user, json_str(a, "user"));
        CPY(tmp.auth, json_str(a, "auth") ? json_str(a, "auth") : "password");
        CPY(tmp.oauth, !strcmp(tmp.auth, "oauth2") ? json_str(a, "oauth") : NULL);
        server_from(json_get(a, "imap"), &tmp.imap, 993);
        server_from(json_get(a, "smtp"), &tmp.smtp, 465);
        tmp.sent_saved = json_bool(a, "sentSaved", 0);
        const JVal *trust = json_get(a, "trust");
        CPY(tmp.pin_imap, json_str(trust, "imap"));
        CPY(tmp.pin_smtp, json_str(trust, "smtp"));
        CPY(tmp.pin_dav, json_str(trust, "dav"));
        CPY(tmp.url, json_str(a, "url"));
        CPY(tmp.card_url, !strcmp(tmp.kind, "dav") ? json_str(a, "carddav") : NULL);
        tmp.cal = json_bool(a, "cal", 1);
        tmp.card = json_bool(a, "card", 1);
        /* Microsoft Graph (graph.c): only a Microsoft sign-in mail account (oauth_account_ok checked its servers above) */
        tmp.graph = !strcmp(tmp.kind, "mail") && !strcmp(tmp.auth, "oauth2") && tmp.oauth[0] && !strcmp(tmp.oauth, "microsoft") && json_bool(a, "graph", 0);
        tmp.tasks = json_bool(a, "tasks", 1);
        cal_pick_from(json_get(a, "calendars"), &tmp);
        Account *cur = acct_get(id);
        int same = cur && !strcmp(cur->kind, tmp.kind) && !strcmp(cur->user, tmp.user) && !strcmp(cur->imap.host, tmp.imap.host) &&
                   cur->imap.port == tmp.imap.port && cur->imap.sec == tmp.imap.sec && !strcmp(cur->url, tmp.url) &&
                   !strcmp(cur->card_url, tmp.card_url) && !strcmp(cur->auth, tmp.auth) && !strcmp(cur->oauth, tmp.oauth) &&
                   /* a sign-in account's SMTP server is part of what its token is bound to: a change is not light */
                   (strcmp(tmp.auth, "oauth2") || (!strcmp(cur->smtp.host, tmp.smtp.host) && cur->smtp.port == tmp.smtp.port &&
                                                   cur->smtp.sec == tmp.smtp.sec)) &&
                   !strcmp(cur->pin_imap, tmp.pin_imap) && !strcmp(cur->pin_dav, tmp.pin_dav);
        if (cur && same) {
            /* light changes (name, signature, SMTP): in place */
            pthread_mutex_lock(&G);
            CPY(cur->name, tmp.name); CPY(cur->email, tmp.email); CPY(cur->full_name, tmp.full_name); CPY(cur->aliases, tmp.aliases);
            cur->smtp = tmp.smtp; cur->sent_saved = tmp.sent_saved; CPY(cur->pin_smtp, tmp.pin_smtp);
            /* the services or the calendars chosen changed (#241): a sync applies them now, not in 15 minutes */
            int resync = !strcmp(cur->kind, "dav") && (cur->cal != tmp.cal || cur->card != tmp.card || cur->calpick != tmp.calpick ||
                                                       cur->ncalon != tmp.ncalon || memcmp(cur->calon, tmp.calon, sizeof tmp.calon));
            int gresync = cur->graph != tmp.graph || (tmp.graph && (cur->cal != tmp.cal || cur->card != tmp.card || cur->tasks != tmp.tasks ||
                                                                     cur->calpick != tmp.calpick || cur->ncalon != tmp.ncalon ||
                                                                     memcmp(cur->calon, tmp.calon, sizeof tmp.calon)));
            if (cur->graph && !tmp.graph) {
                char *ga = cur->graph_access;
                cur->graph_access = NULL;
                cur->graph_exp = 0;
                if (ga) { explicit_bzero(ga, strlen(ga)); free(ga); }
                pim_g_drop_all(cur->id);              /* G held, as pim.c's glue wants */
            }
            cur->cal = tmp.cal; cur->card = tmp.card;
            cur->graph = tmp.graph; cur->tasks = tmp.tasks;
            cur->calpick = tmp.calpick; cur->ncalon = tmp.ncalon;
            memcpy(cur->calon, tmp.calon, sizeof tmp.calon);
            pthread_mutex_unlock(&G);
            if (resync) { Job *j = job_new(J_DAV_SYNC, 0, 1); if (j) job_push(cur, j); }
            if (gresync) graph_wake();
            for (int i = 0; i < naccounts; i++) if (accounts[i] == cur) seen[i] = 1;
            continue;
        }
        char *keep_pw = NULL, *keep_rt = NULL;
        if (cur) {
            /* server settings changed: retire the old worker (it exits on its own) */
            if (cur->password && !strcmp(cur->user, tmp.user)) keep_pw = strdup(cur->password);
            pthread_mutex_lock(&G);
            /* a sign-in account's tokens never survive a change of its user or servers (the person signs in again;
             * lord-server drops the keyring item too, mailc.c forget_stale). Only a change that leaves all of them
             * alone (its certificate trust, which a sign-in account never has) keeps the refresh token. */
            if (cur->refresh && !strcmp(cur->auth, "oauth2") && !strcmp(tmp.auth, "oauth2") && !strcmp(cur->oauth, tmp.oauth) &&
                !strcmp(cur->user, tmp.user) && !strcmp(cur->imap.host, tmp.imap.host) && cur->imap.port == tmp.imap.port &&
                cur->imap.sec == tmp.imap.sec && !strcmp(cur->smtp.host, tmp.smtp.host) && cur->smtp.port == tmp.smtp.port &&
                cur->smtp.sec == tmp.smtp.sec)
                keep_rt = strdup(cur->refresh);
            oauth_forget(cur);
            pthread_mutex_unlock(&G);
            cur->stop = 1;
            uint64_t one = 1;
            if (write(cur->wake, &one, sizeof one) < 0) { /* signalled */ }
        }
        if (naccounts >= (int)(sizeof accounts / sizeof accounts[0])) { free(keep_pw); if (keep_rt) { explicit_bzero(keep_rt, strlen(keep_rt)); free(keep_rt); } continue; }
        Account *n = calloc(1, sizeof *n);
        if (!n) { free(keep_pw); if (keep_rt) { explicit_bzero(keep_rt, strlen(keep_rt)); free(keep_rt); } continue; }
        *n = tmp;
        n->password = keep_pw;
        n->refresh = keep_rt;
        n->wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        pthread_mutex_init(&n->qmu, NULL);
        snprintf(n->status, sizeof n->status, "idle");
        pthread_mutex_lock(&G);
        accounts[naccounts] = n;
        seen[naccounts] = 1;
        naccounts++;
        if (!strcmp(n->kind, "mail")) store_load(n);
        pthread_mutex_unlock(&G);
        if (pthread_create(&n->thread, NULL, !strcmp(n->kind, "mail") ? mail_worker : dav_worker, n) == 0) { n->started = 1; pthread_detach(n->thread); }
    }
    /* accounts no longer in the file */
    for (int i = 0; i < naccounts; i++) {
        if (seen[i] || !accounts[i] || accounts[i]->stop) continue;
        Account *a = accounts[i];
        a->stop = 1;
        uint64_t one = 1;
        if (write(a->wake, &one, sizeof one) < 0) { /* signalled */ }
        pthread_mutex_lock(&G);
        if (a->password) { explicit_bzero(a->password, strlen(a->password)); free(a->password); a->password = NULL; }
        oauth_forget(a);
        pthread_mutex_unlock(&G);
        store_drop_account(a->id);
        pim_account_removed(a->id);
        outbox_drop_account(a->id);
    }
}

static void status_json(JBuf *b) {
    jb_raw(b, "{\"accounts\":[");
    int first = 1;
    pthread_mutex_lock(&G);
    for (int i = 0; i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop) continue;
        if (!first) jb_raw(b, ",");
        first = 0;
        jb_raw(b, "{\"id\":"); jb_str(b, a->id);
        jb_raw(b, ",\"kind\":"); jb_str(b, a->kind);
        jb_raw(b, ",\"status\":"); jb_str(b, a->status);
        jb_raw(b, ",\"error\":"); jb_str(b, a->last_error);
        jb_printf(b, ",\"hasPassword\":%s,\"lastSync\":%lld}", a->password || a->refresh ? "true" : "false", (long long)a->last_sync * 1000);
    }
    pthread_mutex_unlock(&G);
    jb_raw(b, "],\"cache\":");
    jb_str(b, cc_state());
    jb_raw(b, "}");
}

/* ---- requests ---- */

static Account *req_acct(uint32_t id, const JVal *args) {
    Account *a = acct_get(json_str(args, "acct"));
    if (!a) reply_err(id, "no-account", json_str(args, "acct"));
    return a;
}

static uint32_t *uids_of(const JVal *args, int *n) {
    *n = 0;
    const JVal *u = json_get(args, "uids");
    if (!u || u->type != J_ARR || !u->len || u->len > 100000) return NULL;
    uint32_t *out = malloc(u->len * sizeof *out);
    if (!out) return NULL;
    for (const JVal *k = u->kid; k; k = k->next) if (k->type == J_NUM && k->num >= 1 && k->num <= 4294967295.0) out[(*n)++] = (uint32_t)k->num;
    return out;
}

/* Requests that may wait on the network run on their own thread: the main thread is the one
 * that receives lord-server's answers (connections included), so it must never block. */
typedef struct { uint32_t id; char *json; size_t len; int *running; } Bg;
static void *bg_image(void *arg) {
    Bg *b = arg;
    JDoc d;
    if (!json_parse(b->json, b->len, &d, NULL, 0)) { msg_image(b->id, d.root); json_free(&d); }
    else reply_err(b->id, "bad-json", "");
    free(b->json);
    free(b);
    return NULL;
}

static void *bg_sig(void *arg) {
    Bg *b = arg;
    JDoc d;
    if (!json_parse(b->json, b->len, &d, NULL, 0)) { sig_verify_request(b->id, d.root); json_free(&d); }
    else reply_err(b->id, "bad-json", "");
    __atomic_sub_fetch(b->running, 1, __ATOMIC_ACQ_REL);
    free(b->json);
    free(b);
    return NULL;
}

/* signing and encrypting (cryptod.c): they wait for lord-server */
static void *bg_crypto(void *arg) {
    Bg *b = arg;
    JDoc d;
    if (!json_parse(b->json, b->len, &d, NULL, 0)) {
        const char *op = json_str(d.root, "op");
        if (op && !strcmp(op, "decrypt")) msg_decrypt(b->id, d.root);
        else crypto_request(b->id, op ? op : "", d.root);
        json_free(&d);
    } else reply_err(b->id, "bad-json", "");
    __atomic_sub_fetch(b->running, 1, __ATOMIC_ACQ_REL);
    free(b->json);
    free(b);
    return NULL;
}

static void *bg_rdap(void *arg) {
    Bg *b = arg;
    JDoc d;
    if (!json_parse(b->json, b->len, &d, NULL, 0)) { rdap_request(b->id, d.root); json_free(&d); }
    else reply_err(b->id, "bad-json", "");
    __atomic_sub_fetch(b->running, 1, __ATOMIC_ACQ_REL);
    free(b->json);
    free(b);
    return NULL;
}

static void *bg_unsub(void *arg) {
    Bg *b = arg;
    JDoc d;
    if (!json_parse(b->json, b->len, &d, NULL, 0)) { unsub_request(b->id, d.root); json_free(&d); }
    else reply_err(b->id, "bad-json", "");
    __atomic_sub_fetch(b->running, 1, __ATOMIC_ACQ_REL);
    free(b->json);
    free(b);
    return NULL;
}

static void *bg_diskuse(void *arg) {
    Bg *b = arg;
    diskuse_request(b->id);
    __atomic_sub_fetch(b->running, 1, __ATOMIC_ACQ_REL);
    free(b);
    return NULL;
}

static void handle_request(uint32_t id, const char *json, size_t len, int *fds, int nfds) {
    JDoc d;
    char perr[96];
    if (!json || json_parse(json, len, &d, perr, sizeof perr)) { reply_err(id, "bad-json", perr); return; }
    const JVal *args = d.root;
    const char *op = json_str(args, "op");
    if (!op) op = "";
    JBuf b;
    jb_init(&b);
    if (!strcmp(op, "ping")) { jb_raw(&b, "{\"ok\":true}"); reply_done(id, &b); }
    else if (!strcmp(op, "status")) { status_json(&b); reply_done(id, &b); }
    else if (!strcmp(op, "auth")) {
        Account *a = req_acct(id, args);
        const char *pw = json_str(args, "password");
        /* a Microsoft sign-in account takes no password (its refresh token comes from lord-server only, MQ_TOKEN) */
        if (a && !strcmp(a->auth, "oauth2")) { reply_err(id, "oauth", ""); a = NULL; }
        else if (a) { acct_set_password(a, pw); jb_raw(&b, "{\"ok\":true}"); reply_done(id, &b); }
    } else if (!strcmp(op, "folders")) { pthread_mutex_lock(&G); store_folders_json(&b); pthread_mutex_unlock(&G); reply_done(id, &b); }
    else if (!strcmp(op, "counts")) { pthread_mutex_lock(&G); store_counts_json(&b); pthread_mutex_unlock(&G); reply_done(id, &b); }
    else if (!strcmp(op, "list")) { pthread_mutex_lock(&G); store_list_json(&b, args); pthread_mutex_unlock(&G); reply_done(id, &b); }
    else if (!strcmp(op, "thread")) { pthread_mutex_lock(&G); store_thread_json(&b, args); pthread_mutex_unlock(&G); reply_done(id, &b); }
    else if (!strcmp(op, "search")) { pthread_mutex_lock(&G); store_search_json(&b, args); pthread_mutex_unlock(&G); reply_done(id, &b); }
    else if (!strcmp(op, "open")) msg_open_json(id, args);
    else if (!strcmp(op, "attachment")) msg_attachment(id, args);
    else if (!strcmp(op, "image")) {
        Bg *bg = malloc(sizeof *bg);
        pthread_t th;
        if (bg && (bg->json = strndup(json, len))) {
            bg->id = id;
            bg->len = len;
            if (!pthread_create(&th, NULL, bg_image, bg)) pthread_detach(th);
            else { free(bg->json); free(bg); reply_err(id, "busy", ""); }
        } else { free(bg); reply_err(id, "memory", ""); }
    }
    else if (!strcmp(op, "rdap")) {
        /* domain age (rdapd.c): on its own thread, at most two at a time */
        static int running;
        Bg *bg = __atomic_load_n(&running, __ATOMIC_ACQUIRE) < 2 ? malloc(sizeof *bg) : NULL;
        pthread_t th;
        if (bg && (bg->json = strndup(json, len))) {
            bg->id = id;
            bg->len = len;
            bg->running = &running;
            __atomic_add_fetch(&running, 1, __ATOMIC_ACQ_REL);
            if (!pthread_create(&th, NULL, bg_rdap, bg)) pthread_detach(th);
            else { __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL); free(bg->json); free(bg); reply_err(id, "busy", ""); }
        } else { free(bg); reply_err(id, "busy", ""); }
    }
    else if (!strcmp(op, "sig-verify")) {
        /* signatures (mailsigd.c): waits for lord-server, so on its own thread, at most two at a time */
        static int running;
        Bg *bg = __atomic_load_n(&running, __ATOMIC_ACQUIRE) < 2 ? malloc(sizeof *bg) : NULL;
        pthread_t th;
        if (bg && (bg->json = strndup(json, len))) {
            bg->id = id;
            bg->len = len;
            bg->running = &running;
            __atomic_add_fetch(&running, 1, __ATOMIC_ACQ_REL);
            if (!pthread_create(&th, NULL, bg_sig, bg)) pthread_detach(th);
            else { __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL); free(bg->json); free(bg); reply_err(id, "busy", ""); }
        } else { free(bg); reply_err(id, "busy", ""); }
    }
    else if (!strcmp(op, "crypto-keys") || !strcmp(op, "crypto-create") || !strcmp(op, "crypto-lookup") || !strcmp(op, "decrypt")) {
        static int running;
        Bg *bg = __atomic_load_n(&running, __ATOMIC_ACQUIRE) < 3 ? malloc(sizeof *bg) : NULL;
        pthread_t th;
        if (bg && (bg->json = strndup(json, len))) {
            bg->id = id;
            bg->len = len;
            bg->running = &running;
            __atomic_add_fetch(&running, 1, __ATOMIC_ACQ_REL);
            if (!pthread_create(&th, NULL, bg_crypto, bg)) pthread_detach(th);
            else { __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL); free(bg->json); free(bg); reply_err(id, "busy", ""); }
        } else { free(bg); reply_err(id, "busy", ""); }
    }
    else if (!strcmp(op, "unsubscribe")) {
        /* (stage 6) unsubd.c: the POST waits for the network, so on its own thread, at most two at a time */
        static int running;
        Bg *bg = __atomic_load_n(&running, __ATOMIC_ACQUIRE) < 2 ? malloc(sizeof *bg) : NULL;
        pthread_t th;
        if (bg && (bg->json = strndup(json, len))) {
            bg->id = id;
            bg->len = len;
            bg->running = &running;
            __atomic_add_fetch(&running, 1, __ATOMIC_ACQ_REL);
            if (!pthread_create(&th, NULL, bg_unsub, bg)) pthread_detach(th);
            else { __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL); free(bg->json); free(bg); reply_err(id, "busy", ""); }
        } else { free(bg); reply_err(id, "busy", ""); }
    }
    else if (!strcmp(op, "unsub-suggest")) unsub_suggest_request(id, args);
    else if (!strcmp(op, "disk-use")) {
        /* (#449) diskuse.c: looks at every file of the cache, so on its own thread, one at a time */
        static int running;
        Bg *bg = __atomic_load_n(&running, __ATOMIC_ACQUIRE) < 1 ? calloc(1, sizeof *bg) : NULL;
        pthread_t th;
        if (bg) {
            bg->id = id;
            bg->running = &running;
            __atomic_add_fetch(&running, 1, __ATOMIC_ACQ_REL);
            if (!pthread_create(&th, NULL, bg_diskuse, bg)) pthread_detach(th);
            else { __atomic_sub_fetch(&running, 1, __ATOMIC_ACQ_REL); free(bg); reply_err(id, "busy", ""); }
        } else reply_err(id, "busy", "");
    }
    else if (!strcmp(op, "rules-test")) rules_test_request(id, args);
    else if (!strcmp(op, "rules-run")) rules_run_request(id, args);
    else if (!strcmp(op, "key-import")) key_import(id, args, fds, nfds);
    else if (!strcmp(op, "key-list")) key_list(id);
    else if (!strcmp(op, "key-remove")) key_remove(id, args);
    else if (!strcmp(op, "invite")) msg_invite(id, args);
    else if (!strcmp(op, "invite-respond")) msg_invite_respond(id, args);
    else if (!strcmp(op, "autocomplete")) {
        const char *q = json_str(args, "q");
        int count = 0;
        jb_raw(&b, "{\"items\":[");
        pthread_mutex_lock(&G);
        pim_autocomplete(q ? q : "", &b, &count, 12);
        store_autocomplete(q ? q : "", &b, &count, 12);
        pthread_mutex_unlock(&G);
        jb_raw(&b, "]}");
        reply_done(id, &b);
    } else if (!strcmp(op, "sync")) {
        const char *acct = json_str(args, "acct");
        const char *folder = json_str(args, "folder");
        for (int i = 0; i < naccounts; i++) {
            Account *a = accounts[i];
            if (!a || a->stop || (acct && strcmp(acct, a->id))) continue;
            if (folder && a->kind[0] != 'd') {
                /* a folder the person opened: read now, between two batches of whatever syncs (JOB_URGENT), and from now
                 * on with the others (the "all mail" archive is only read once opened: jobq.c sync_all_takes). Asked
                 * again while it waits: once is enough. */
                pthread_mutex_lock(&G);
                Folder *f = store_folder(a, folder, 0);
                if (f) f->opened = 1;
                pthread_mutex_unlock(&G);
                if (!f) continue;
                pthread_mutex_lock(&a->qmu);
                int queued = 0;
                for (Job *q = a->jobs; q && !queued; q = q->next) queued = q->kind == J_SYNC_FOLDER && q->prio >= JOB_URGENT && !strcmp(q->folder, folder);
                pthread_mutex_unlock(&a->qmu);
                if (queued) continue;
            }
            Job *j = job_new(a->kind[0] == 'd' ? J_DAV_SYNC : folder ? J_SYNC_FOLDER : J_SYNC_ALL, 0, folder ? JOB_URGENT : 1);
            if (!j) continue;
            if (folder) snprintf(j->folder, sizeof j->folder, "%s", folder);
            job_push(a, j);
        }
        jb_raw(&b, "{\"ok\":true}");
        reply_done(id, &b);
    } else if (!strcmp(op, "flag") || !strcmp(op, "move") || !strcmp(op, "delete")) {
        Account *a = req_acct(id, args);
        const char *folder = json_str(args, "folder");
        if (a && folder) {
            int n;
            uint32_t *uids = uids_of(args, &n);
            if (!uids || !n) { free(uids); reply_err(id, "no-messages", ""); json_free(&d); return; }
            /* an AI agent's input (lord-server's mark, mailkeys.h mail_agent_mark): a delete that removes for good is the
             * person's own (docs/HANDS.md "Final controls"), as emptying the Trash is in Files. imap.c J_DELETE removes for
             * good in the Trash, in an account without one, or when asked "permanent"; anything else goes to the Trash. */
            if (!strcmp(op, "delete") && json_bool(args, "hands", 0)) {
                pthread_mutex_lock(&G);
                Folder *f = store_folder(a, folder, 0), *trash = NULL;
                FolderList *fl = store_folders(a);
                for (int i = 0; fl && i < fl->n && !trash; i++) if (!strcmp(fl->f[i]->special, "trash")) trash = fl->f[i];
                pthread_mutex_unlock(&G);
                if (!trash || trash == f || json_bool(args, "permanent", 0)) { free(uids); reply_err(id, "hands.refused", ""); json_free(&d); return; }
            }
            Job *j = job_new(!strcmp(op, "flag") ? J_FLAGS : !strcmp(op, "move") ? J_MOVE : J_DELETE, id, 8);
            if (!j) { free(uids); reply_err(id, "memory", ""); json_free(&d); return; }
            snprintf(j->folder, sizeof j->folder, "%s", folder);
            j->uids = uids;
            j->nuids = n;
            j->arg = strndup(json, len);
            j->arglen = len;
            /* a move or a delete: the messages leave every list right away (F_LEAVING); the server does it after, and
             * if it doesn't, job_free puts them back */
            if (j->kind != J_FLAGS) {
                pthread_mutex_lock(&G);
                Folder *f = store_folder(a, folder, 0);
                int left = f ? store_leaving(f, uids, n, 1) : 0;
                pthread_mutex_unlock(&G);
                if (left) { j->acct = a; j->pending = JP_LEAVING; changed_event(a, folder); }
            }
            /* flags change locally right away: the list updates without waiting for the server */
            if (j->kind == J_FLAGS) {
                pthread_mutex_lock(&G);
                Folder *f = store_folder(a, folder, 0);
                j->fold = f ? calloc((size_t)n, sizeof *j->fold) : NULL;
                const JVal *add = json_get(args, "add"), *rem = json_get(args, "remove");
                static const struct { const char *n; uint32_t bit; } fl[] = {
                    { "seen", F_SEEN }, { "flagged", F_FLAGGED }, { "answered", F_ANSWERED }, { "forwarded", F_FORWARDED }, { "junk", F_JUNK },
                    { "pinned", F_PINNED } };
                for (int k = 0; f && k < n; k++) {
                    Msg *m = store_msg(f, uids[k]);
                    if (!m) continue;
                    uint64_t old = m->flags;
                    if (j->fold) j->fold[k] = old;
                    /* "label1".."label38": the labels (labels.h) */
                    for (const JVal *x = add && add->type == J_ARR ? add->kid : NULL; x; x = x->next) {
                        if (x->type != J_STR) continue;
                        for (size_t q = 0; q < sizeof fl / sizeof fl[0]; q++) if (!strcmp(x->str, fl[q].n)) m->flags |= fl[q].bit;
                        m->flags |= label_bit(label_slot(x->str, strlen(x->str)));
                    }
                    for (const JVal *x = rem && rem->type == J_ARR ? rem->kid : NULL; x; x = x->next) {
                        if (x->type != J_STR) continue;
                        for (size_t q = 0; q < sizeof fl / sizeof fl[0]; q++) if (!strcmp(x->str, fl[q].n)) m->flags &= ~(uint64_t)fl[q].bit;
                        m->flags &= ~label_bit(label_slot(x->str, strlen(x->str)));
                    }
                    if (((old ^ m->flags) & F_SEEN) && !(old & F_LEAVING)) f->unread += (m->flags & F_SEEN) ? -1 : 1;
                    if (old != m->flags) { f->dirty = 1; f->version++; j->fmask |= old ^ m->flags; }
                }
                if (f) store_save(a, f);
                pthread_mutex_unlock(&G);
                /* undone by job_free if the server never takes it (refused, offline). Not the labels and the pin: where
                 * the mailbox keeps no keywords they are this computer's own and need no server (imap.c
                 * server_flags_mask), and that is only known with the mailbox selected */
                j->fmask &= F_SEEN | F_FLAGGED | F_ANSWERED | F_FORWARDED | F_JUNK;
                if (j->fold && j->fmask) { j->acct = a; j->pending = JP_FLAGS; }
                changed_event(a, folder);
            }
            job_push(a, j);
        } else if (a) reply_err(id, "no-folder", "");
    } else if (!strcmp(op, "send") || !strcmp(op, "draft")) {
        Account *a = req_acct(id, args);
        if (a) {
            Job *j = job_new(!strcmp(op, "send") ? J_SEND : J_APPEND_DRAFT, id, 9);
            if (!j) { reply_err(id, "memory", ""); }
            else {
                j->arg = strndup(json, len);
                j->arglen = len;
                for (int i = 0; i < nfds && i < 15; i++) { j->fds[j->nfds++] = fds[i]; fds[i] = -1; }
                snprintf(j->folder, sizeof j->folder, "%s", a->id);
                if (j->kind == J_SEND) sender_queue(j); else job_push(a, j);
            }
        }
    } else if (!strcmp(op, "create-folder")) {
        Account *a = req_acct(id, args);
        const char *name = json_str(args, "name");
        if (a && name && *name && strlen(name) < 200) {
            Job *j = job_new(J_CREATE_FOLDER, id, 7);
            if (j) { snprintf(j->folder, sizeof j->folder, "%s", name); job_push(a, j); }
        } else if (a) reply_err(id, "bad-name", "");
    } else if (!strcmp(op, "tools-set")) {
        tools_set(id, args);                       /* Mail stage 7: its screener, receipts and Snooze lists (toolsd.c) */
    } else if (!strcmp(op, "attachments")) {
        /* Mail stage 7: the attachments browser, from the cache */
        pthread_mutex_lock(&G);
        att_list_json(&b, json_str(args, "q"), (int)json_num(args, "count", 200));
        pthread_mutex_unlock(&G);
        reply_done(id, &b);
    } else if (!strcmp(op, "import") || !strcmp(op, "export")) {
        /* Mail stage 7 (mailimpd.c): the person's file comes as the one fd; import reads it only through lord-mailimport */
        Account *a = req_acct(id, args);
        const char *folder = json_str(args, "folder");
        int imp = !strcmp(op, "import");
        const char *fmt = json_str(args, "format");
        int ok = a && folder && *folder && strlen(folder) < 500 && nfds == 1 && fds[0] >= 0 &&
                 (imp ? imp_format(fmt) != 0 : (!fmt || !strcmp(fmt, "mbox") || !strcmp(fmt, "eml")));
        int nu = 0;
        uint32_t *uids = ok && !imp ? uids_of(args, &nu) : NULL;
        Job *j = ok ? job_new(imp ? J_IMPORT : J_EXPORT, id, 2) : NULL;
        if (!j) { free(uids); if (a) reply_err(id, ok ? "memory" : "bad-request", ""); }
        else {
            j->arg = strndup(json, len);
            j->arglen = len;
            j->fds[j->nfds++] = fds[0];
            fds[0] = -1;
            j->uids = uids;
            j->nuids = nu;
            snprintf(j->folder, sizeof j->folder, "%s", folder);
            job_push(a, j);
        }
    } else if (!strcmp(op, "alarms")) {
        double from = json_num(args, "from", 0) / 1000, to = json_num(args, "to", 0) / 1000;
        pim_alarms_json(&b, (int64_t)from, (int64_t)to);
        reply_done(id, &b);
    } else if (graph_handle(id, op, args)) {
        /* Microsoft Graph (graph.c): on its own thread */
    } else if (outbox_handle(id, op, args, fds, nfds)) {
        /* answered there (images on their own thread) */
    } else if (!strncmp(op, "cal-", 4) || !strncmp(op, "ev-", 3) || !strncmp(op, "todo-", 5) || !strncmp(op, "book-", 5) || !strncmp(op, "contact-", 8)) {
        pim_handle(id, op, args, fds, nfds);
    } else reply_err(id, "unknown-op", op);
    jb_free(&b);
    json_free(&d);
}

/* ---- start ---- */

static void enter_sandbox(void) {
    static const char *ro[] = { "/usr/share/zoneinfo", NULL };
    int rw[] = { cache_fd, -1 };
    SandboxHelperCfg cfg = {
        .name = "lordos-maild",          /* cgroup scope lordos-maild.scope (lord-sessiond creates it) */
        .ro_paths = ro,
        .extra_syscalls = (int[]){ SYS_getcpu, SYS_membarrier, -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 768,
        .ro_dir_fds = NULL,
        .rw_dir_fds = rw,
    };
    /* syncing is background work: it must not compete with the desktop and its sound right after
     * login (0.8.1; the first full sync starts at once). nice 19 and idle I/O, set before the
     * sandbox, whose seccomp filter doesn't allow ioprio_set */
    setpriority(PRIO_PROCESS, 0, 19);
    syscall(SYS_ioprio_set, 1, 0, 3 << 13);         /* IOPRIO_WHO_PROCESS, this process, IOPRIO_CLASS_IDLE */
    int mask = sandbox_apply_helper(&cfg);
    dbg("sandbox mask %#x", (unsigned)mask);
}

int main(void) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_IGN);
    debug = getenv("LORD_MAIL_DEBUG") != NULL;
    struct stat st;
    if (fstat(SOCK, &st) || !S_ISSOCK(st.st_mode)) { fprintf(stderr, "lord-maild: started by lord-server only\n"); return 2; }
    if (net_init()) { fprintf(stderr, "lord-maild: TLS init failed\n"); return 3; }
    tzset();
    DocMsg m;
    if (doc_recv(SOCK, &m) || m.h.op != MQ_INIT || m.nfds < 1 || m.nfds > 2) { fprintf(stderr, "lord-maild: bad start\n"); return 4; }
    cache_fd = m.fds[0];
    m.fds[0] = -1;
    JDoc init;
    int have_init = m.json && !json_parse(m.json, m.len, &init, NULL, 0);
    if (have_init) ic_set_local_zone(json_str(init.root, "zone"));
    {
        /* the cache key (cachecrypt.c): 32 bytes in a sealed memfd, or "cacheKey":"locked"|"none" */
        uint8_t key[32];
        int got = 0;
        if (m.nfds == 2 && m.fds[1] >= 0) {
            ssize_t r = pread(m.fds[1], key, sizeof key, 0);
            got = r == (ssize_t)sizeof key;
            close(m.fds[1]);
            m.fds[1] = -1;
        }
        const char *ck = have_init ? json_str(init.root, "cacheKey") : NULL;
        cc_init(got ? CC_KEY : ck && !strcmp(ck, "none") ? CC_PLAIN : CC_LOCKED, got ? key : NULL);
        explicit_bzero(key, sizeof key);
    }
    enter_sandbox();
    pim_init();
    if (have_init) {
        const JVal *cfg = json_get(init.root, "config");
        if (cfg) accounts_apply_config(cfg);
        json_free(&init);
    }
    sender_start();                 /* after the accounts: it runs the outbox right away */
    graph_start();                  /* Microsoft Graph (graph.c): syncs the accounts that have it */
    cc_migrate_start();             /* seals what an older version left in plain text */
    tools_start();                  /* Mail stage 7: the screener, receipts and Snooze while Mail is closed */
    doc_msg_free(&m);
    JBuf ready;
    jb_init(&ready);
    jb_raw(&ready, "{\"ev\":\"ready\"}");
    send_event(&ready);
    for (;;) {
        DocMsg q;
        int r = doc_recv(SOCK, &q);
        if (r) break;
        switch (q.h.op) {
        case MQ_REQ: handle_request(q.h.id, q.json, q.len, q.fds, q.nfds); break;
        case MQ_SOCK: on_sock(&q); break;
        case MQ_SIGRES: sig_on_result(q.h.id, q.json, q.len, q.nfds >= 1 ? &q.fds[0] : NULL); break;
        case MQ_CRYPTORES: crypto_on_result(q.h.id, q.json, q.len, q.fds, q.nfds); break;
        case MQ_IMPORTRES: imp_on_result(q.h.id, q.json, q.len, q.fds, q.nfds); break;
        case MQ_OAUTH: case MQ_TOKEN: {
            /* from lord-server's own code only (mail/mailoauth.c); a JS request is always MQ_REQ */
            JDoc d;
            if (q.json && !json_parse(q.json, q.len, &d, NULL, 0)) {
                if (q.h.op == MQ_OAUTH) oauth_on_code(d.root); else oauth_on_token(d.root);
                json_free(&d);
            }
            if (q.json) explicit_bzero(q.json, q.len);
            break;
        }
        case MQ_CACHEKEY: {
            /* from lord-server's own code only (mailc.c): the cache key that wasn't there at the start. Until it comes
             * nothing is written, so no message body can be kept; with it every account syncs again. */
            uint8_t key[32];
            int got = q.nfds == 1 && q.fds[0] >= 0 && pread(q.fds[0], key, sizeof key, 0) == (ssize_t)sizeof key, none = 0;
            JDoc d;
            if (!got && q.json && !json_parse(q.json, q.len, &d, NULL, 0)) {
                const char *ck = json_str(d.root, "cacheKey");
                none = ck && !strcmp(ck, "none");
                json_free(&d);
            }
            /* G before the unlock: no calendar or contact is saved between it and reading back what the cache has (#503) */
            pthread_mutex_lock(&G);
            if ((got || none) && !cc_unlock(got ? CC_KEY : CC_PLAIN, got ? key : NULL)) {
                pim_cache_unlocked();
                for (int i = 0; i < naccounts; i++) {
                    Account *a = accounts[i];
                    if (!a || a->stop) continue;
                    Job *j = job_new(a->kind[0] == 'd' ? J_DAV_SYNC : J_SYNC_ALL, 0, 1);
                    if (j) job_push(a, j);
                }
                pthread_mutex_unlock(&G);
                pim_changed_all();
                JBuf b;
                jb_init(&b);
                jb_raw(&b, "{\"ev\":\"cache\",\"state\":"); jb_str(&b, cc_state());
                jb_raw(&b, "}");
                send_event(&b);
            } else pthread_mutex_unlock(&G);
            explicit_bzero(key, sizeof key);
            break;
        }
        case MQ_CONFIG: {
            JDoc d;
            if (q.json && !json_parse(q.json, q.len, &d, NULL, 0)) {
                const JVal *cfg = json_get(d.root, "config");
                if (cfg) accounts_apply_config(cfg);
                json_free(&d);
            }
            break;
        }
        default: break;
        }
        doc_msg_free(&q);
    }
    return 0;
}
