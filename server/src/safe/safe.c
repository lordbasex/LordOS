/* safe.c — safes in lord-server (safe.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe.h"
#include "safeconf.h"
#include "safelist.h"
#include "../admin.h"
#include "../fsops.h"
#include "../sec/json.h"
#include "../vault/fidodev.h"
#include "../vault/vclient.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#define OPS_MAX 16
#define REQ_CAP 49152                       /* six fields of 512 bytes, escaped, and two paths */
#define KEY_WAIT_MS 60000.0                 /* how long a security key is waited for */
#define KEY_LOOK_MS 300.0
#define VAULT_MS (10 * 60 * 1000)           /* the longest a request takes there: a key plugged in late, two touches, 32 slots */
#define SIZE_MIN (1024.0 * 1024 * 1024)
#define GONE_MS 1000.0

typedef struct {
    int used, id, what, admin, admin_done, cancelled, rooted, silent;
    char why[12];                           /* it closes by itself: which moment */
    char path[PATH_MAX], real[PATH_MAX];    /* as it was asked for; where it really is */
    double size;
    int password, key, keep, slot;
    char way[12], label[64];
    char *req;                              /* the request for lord-vault: locked memory, wiped as soon as it is sent */
    size_t req_n;
    const char *no;
    /* a security key that is wanted (with mu) */
    int want, told_insert;
    double want_since, look_at;
    char used_dev[4][32]; int nused;
    char last_dev[32];
    /* root's answer (with mu) */
    char kind[8], text[PATH_MAX];
    SafeId sid;                             /* close: which one; ino 0 until it is known */
} Op;

static Op ops[OPS_MAX];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int efd = -1, next_id = 1, vault_users;
static void (*say)(int id, const char *what, const char *json);

/* what threads leave for the main loop */
enum { M_SAY = 1, M_ADMIN, M_END, M_CONF };
typedef struct Msg {
    struct Msg *next;
    int type, op, fd, id;
    char what[12];
    char *text;
    /* M_CONF: what lord-vault said of the safe at `text`: its id, its file, which slots it has (a bit each), the one just made */
    char uuid[40];
    SafeId sid;
    uint32_t slots;
    int kept, made, opened;
} Msg;
static Msg *mhead, *mtail;

/* the safes this session knows by path: their id in the header, and how they are being used */
typedef struct { char path[PATH_MAX]; char uuid[40]; SafeId id; int open, told, held; uint64_t io; double io_at, look_at; } Known;
static Known known[SAFECONF_MAX];
static int nknown;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double wall_ms(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (double)t.tv_sec * 1e3 + (double)(t.tv_nsec / 1000000); }

static void wake(void) { uint64_t one = 1; if (write(efd, &one, sizeof one) < 0) { /* it is readable already */ } }
static void post(Msg *m) {
    m->next = NULL;
    pthread_mutex_lock(&mu);
    if (mtail) mtail->next = m; else mhead = m;
    mtail = m;
    pthread_mutex_unlock(&mu);
    wake();
}
static void post_text(int type, Op *o, const char *what, char *text, int fd) {
    Msg *m = calloc(1, sizeof *m);
    if (!m) { if (text) { explicit_bzero(text, strlen(text)); free(text); } if (fd >= 0) close(fd); return; }
    m->type = type; m->op = (int)(o - ops); m->id = o->id; m->fd = fd; m->text = text;
    snprintf(m->what, sizeof m->what, "%s", what ? what : "");
    post(m);
}

/* ---- a request's own thread ---- */

static int cancelled(Op *o) { pthread_mutex_lock(&mu); int c = o->cancelled; pthread_mutex_unlock(&mu); return c; }

static const char *place_of(const char *path, char *real, size_t n) {
    size_t l = strlen(path);
    if (l < 6 || strcasecmp(path + l - 5, ".safe") || path[l - 6] == '/' || strpbrk(path, "\n\r")) return "place";
    if (fsops_resolve_target(path, real, n, NULL, 0, NULL)) return "place";      /* the person's folders and disks, nothing protected */
    return NULL;
}

/* the safe's file, checked as root will check it again: a regular one of the person's, on a local disk, not inside a safe */
static int open_file(Op *o, int how, SafeId *id, struct stat *st, const char **why) {
    if ((*why = place_of(o->path, o->real, sizeof o->real))) return -1;
    int fd = open(o->real, how | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) { *why = errno == ENOENT ? "missing" : "place"; return -1; }
    struct statfs fs;
    if (fstat(fd, st) || !S_ISREG(st->st_mode)) *why = "not-safe";
    else if (st->st_uid != getuid() || fstatfs(fd, &fs) || !safedm_local_fs((unsigned long)fs.f_type) || safelist_inside(o->real)) *why = "place";
    if (*why) { close(fd); return -1; }
    *id = (SafeId){ major(st->st_dev), minor(st->st_dev), st->st_ino };
    return fd;
}

static void drop_req(Op *o) {
    if (!o->req) return;
    explicit_bzero(o->req, REQ_CAP);
    munmap(o->req, REQ_CAP);
    o->req = NULL;
}

/* asks lord-vault; the descriptors are closed. d: the answer (freed by the caller with *rep wiped) */
static const char *ask_vault(Op *o, int *fds, int nfds, JDoc *d, char **rep, size_t *rn) {
    /* vclient.c keeps a few waiting requests for all of lord-server: safes take at most three */
    pthread_mutex_lock(&mu);
    while (vault_users >= 3 && !o->cancelled) pthread_cond_wait(&cv, &mu);
    vault_users++;
    pthread_mutex_unlock(&mu);
    int r = -1;
    if (cancelled(o)) for (int i = 0; i < nfds; i++) close(fds[i]);
    else r = vc_request_wait_fds(o->req, o->req_n, fds, nfds, rep, rn, VAULT_MS);
    drop_req(o);
    pthread_mutex_lock(&mu);
    vault_users--;
    o->want = 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if (r) return cancelled(o) ? "cancelled" : "failed";
    if (json_parse(*rep, *rn, d, NULL, 0)) { explicit_bzero(*rep, *rn); free(*rep); *rep = NULL; return "failed"; }
    const char *e = json_str(d->root, "error");
    if (!e) return NULL;
    static const char *const codes[] = { "wrong", "other-key", "pin", "pin-needed", "pin-locked", "no-key", "no-touch", "key-unsupported", "vault-locked",
                                         "not-kept", "not-safe", "settings", "last-way", "short", "cancelled" };
    const char *why = "failed";
    for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) if (!strcmp(e, codes[i])) why = codes[i];
    json_free(d);
    free(*rep);
    *rep = NULL;
    return why;
}
static void done_with(JDoc *d, char **rep, size_t rn) { if (*rep) { json_free(d); explicit_bzero(*rep, rn); free(*rep); *rep = NULL; } }

/* asks root, from the main loop, and waits. fd: the key's pipe (it is closed) */
static const char *ask_root(Op *o, const char *action, const char *arg, int fd, char *out, size_t n) {
    pthread_mutex_lock(&mu);
    o->admin_done = 0;
    o->rooted = 1;
    pthread_mutex_unlock(&mu);
    char *t = strdup(arg);
    if (!t) { if (fd >= 0) close(fd); return "failed"; }
    post_text(M_ADMIN, o, action, t, fd);
    pthread_mutex_lock(&mu);
    while (!o->admin_done) pthread_cond_wait(&cv, &mu);
    int ok = !strcmp(o->kind, "OK");
    static const char *const words[][2] = { { "safe.missing", "missing" }, { "safe.place", "place" }, { "safe.in-use", "in-use" }, { "safe.too-many", "too-many" },
                                            { "safe.check", "check" }, { "safe.busy", "busy" }, { "safe.held", "held" } };
    const char *why = ok ? NULL : "failed";
    for (size_t i = 0; !ok && i < sizeof words / sizeof *words; i++) if (!strcmp(o->text, words[i][0])) why = words[i][1];
    if (ok && out) snprintf(out, n, "%s", o->text);
    pthread_mutex_unlock(&mu);
    return why;
}

static void quoted(char **s, const char *v) { size_t n = strlen(v) * 6 + 8; *s = malloc(n); if (*s) json_quote(*s, n, v); }

static void finish(Op *o, const char *why, char *json) {
    if (why) {
        free(json);
        json = malloc(64);
        if (json) snprintf(json, 64, "{\"code\":\"%s\"}", why);
    }
    drop_req(o);
    post_text(M_END, o, why ? "error" : "done", json, -1);
}

/* what is remembered of a safe, changed on the main thread */
static void remember(Op *o, const JDoc *d, const SafeId *id, int opened) {
    const char *u = json_str(d->root, "uuid");
    if (!safeconf_uuid_ok(u)) return;
    Msg *m = calloc(1, sizeof *m);
    if (!m) return;
    m->type = M_CONF; m->op = (int)(o - ops); m->id = o->id; m->fd = -1;
    snprintf(m->uuid, sizeof m->uuid, "%s", u);
    m->kept = (int)json_num(d->root, "kept", -1);
    m->made = (int)json_num(d->root, "made", -1);
    m->text = strdup(o->path);
    m->sid = *id;
    m->opened = opened;
    const JVal *s = json_get(d->root, "slots");
    for (s = s && s->type == J_ARR ? s->kid : NULL; s; s = s->next) {
        int k = (int)json_num(s, "slot", -1);
        if (k >= 0 && k < SAFECONF_WAYS) m->slots |= 1u << k;
    }
    post(m);
}

/* the ways to open it, as info, addWay and removeWay answer them */
typedef struct { char *p; size_t n, cap; } Buf;
static void put(Buf *b, const char *f, ...) __attribute__((format(printf, 2, 3)));
static void put(Buf *b, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int k = b->p && b->n < b->cap ? vsnprintf(b->p + b->n, b->cap - b->n, f, ap) : 0;
    va_end(ap);
    if (k > 0) b->n += (size_t)k;
}

/* the answers name slots; what each is called is the main thread's (safeconf.h), which fills "ways" in: see end_json */
static char *ways_of(const JDoc *d) {
    Buf b = { malloc(4096), 0, 4096 };
    const JVal *s = json_get(d->root, "slots");
    put(&b, "[");
    int k = 0;
    for (s = s && s->type == J_ARR ? s->kid : NULL; s; s = s->next) {
        const char *kind = json_str(s, "kind");
        int slot = (int)json_num(s, "slot", -1);
        if (kind && slot >= 0 && slot < SAFECONF_WAYS) put(&b, "%s{\"id\":\"%d\",\"kind\":\"%s\"@%d@}", k++ ? "," : "", slot, kind, slot);
    }
    put(&b, "]");
    return b.p;
}

static void do_info(Op *o) {
    struct stat st;
    SafeId id;
    JDoc d;
    char *rep = NULL;
    size_t rn = 0;
    const char *why = NULL;
    int fd = open_file(o, O_RDONLY, &id, &st, &why);
    if (fd < 0) { finish(o, why, NULL); return; }
    if ((why = ask_vault(o, &fd, 1, &d, &rep, &rn))) { finish(o, why, NULL); return; }
    remember(o, &d, &id, 0);
    char *w = ways_of(&d), *j = malloc(8192);
    if (w && j) snprintf(j, 8192, "{\"ways\":%s,\"size\":%.0f,\"used\":%.0f%%%s%%}", w, json_num(d.root, "len", 0), (double)st.st_blocks * 512, json_str(d.root, "uuid"));
    free(w);
    done_with(&d, &rep, rn);
    finish(o, j ? NULL : "failed", j);
}

static const char *root_open(Op *o, const char *mode, const JDoc *d, const SafeId *id, int pipe_fd, char *mount, size_t n) {
    char *arg = malloc(PATH_MAX + 128);
    double off = json_num(d->root, "off", 0), len = json_num(d->root, "len", 0);
    if (!arg || cancelled(o)) { free(arg); close(pipe_fd); return arg ? "cancelled" : "failed"; }
    snprintf(arg, PATH_MAX + 128, "%s\n%.0f\n%.0f\n%u.%u.%llu\n%s", mode, off, len, id->maj, id->min, (unsigned long long)id->ino, o->real);
    const char *why = ask_root(o, "safe-open", arg, pipe_fd, mount, n);
    free(arg);
    return why;
}

static void do_open(Op *o) {
    struct stat st;
    SafeId id;
    JDoc d;
    char *rep = NULL, mount[PATH_MAX], *q = NULL, *j = NULL;
    size_t rn = 0;
    const char *why = NULL;
    int fd = open_file(o, O_RDWR, &id, &st, &why), p[2];
    if (fd < 0) { finish(o, why, NULL); return; }
    SafeOpen *is = malloc(sizeof *is);
    if (is && safelist_find(&id, is)) {                       /* another window opened it, or an earlier session */
        close(fd);
        if (is->mount[0]) snprintf(mount, sizeof mount, "%s", is->mount); else why = "in-use";
        free(is);
        goto out;
    }
    free(is);
    if (pipe2(p, O_CLOEXEC)) { close(fd); finish(o, "failed", NULL); return; }
    int fds[2] = { fd, p[1] };
    if ((why = ask_vault(o, fds, 2, &d, &rep, &rn))) { close(p[0]); goto out; }
    why = root_open(o, "old", &d, &id, p[0], mount, sizeof mount);
    if (!why) remember(o, &d, &id, 1);
    done_with(&d, &rep, rn);
    safelist_refresh();
out:
    if (!why) {
        quoted(&q, mount);
        j = q ? malloc(strlen(q) + 64) : NULL;
        if (j) sprintf(j, "{\"mount\":%s,\"readOnly\":false}", q);
        free(q);
    }
    finish(o, why, j);
}

static void do_create(Op *o) {
    char dir[PATH_MAX], mount[PATH_MAX] = "", *rep = NULL, *q = NULL, *j = NULL;
    const char *why = place_of(o->path, o->real, sizeof o->real), *base;
    struct statfs fs;
    struct stat st = { 0 };
    SafeId id = { 0 };
    JDoc d;
    size_t rn = 0;
    int fd = -1, df = -1, p[2];
    if (why) goto out;
    snprintf(dir, sizeof dir, "%s", o->real);
    *strrchr(dir, '/') = 0;
    base = strrchr(o->real, '/') + 1;
    df = open(dir[0] ? dir : "/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (df < 0 || fstatfs(df, &fs) || !safedm_local_fs((unsigned long)fs.f_type) || safelist_inside(o->real)) { why = "place"; goto out; }
    uint64_t size = (uint64_t)o->size / SAFE_SECTOR_SIZE * SAFE_SECTOR_SIZE;
    if (o->size < SIZE_MIN - SAFE_SECTOR_SIZE || o->size > 1e15 || (double)fs.f_bavail * (double)fs.f_bsize < (double)size) { why = "space"; goto out; }
    fd = openat(df, base, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) { why = errno == EEXIST ? "exists" : errno == ENOSPC ? "space" : "place"; goto out; }
    /* the size it may grow to; a disk without sparse files (FAT32, exFAT) takes it all now */
    if (ftruncate(fd, (off_t)size) || fstat(fd, &st) || (uint64_t)st.st_size != size) { why = errno == ENOSPC || errno == EFBIG ? "space" : "failed"; goto drop; }
    id = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino };
    if (pipe2(p, O_CLOEXEC)) { why = "failed"; goto drop; }
    int fds[2] = { fcntl(fd, F_DUPFD_CLOEXEC, 3), p[1] };
    if ((why = ask_vault(o, fds, 2, &d, &rep, &rn))) { close(p[0]); goto drop; }
    why = root_open(o, "new", &d, &id, p[0], mount, sizeof mount);
    if (!why) {
        remember(o, &d, &id, 1);
        const char *rec = json_str(d.root, "recovery");
        quoted(&q, mount);
        j = q && rec ? malloc(strlen(q) + 128) : NULL;
        if (j) sprintf(j, "{\"recovery\":\"%s\",\"mount\":%s}", rec, q);
        else why = "failed";
        free(q);
        fsync(df);
    }
    done_with(&d, &rep, rn);
    safelist_refresh();
drop:
    if (why && !mount[0]) {                                  /* it was never one: not left half made. Only the file made here */
        struct stat now;
        if (!fstatat(df, base, &now, AT_SYMLINK_NOFOLLOW) && !fstat(fd, &st) && now.st_ino == st.st_ino && now.st_dev == st.st_dev) unlinkat(df, base, 0);
    }
out:
    if (fd >= 0) close(fd);
    if (df >= 0) close(df);
    finish(o, why, j);
}

static void do_change(Op *o) {
    struct stat st;
    SafeId id;
    JDoc d;
    char *rep = NULL, *j = malloc(8192);
    size_t rn = 0;
    const char *why = NULL;
    int fd = open_file(o, O_RDWR, &id, &st, &why);
    if (fd >= 0) why = ask_vault(o, &fd, 1, &d, &rep, &rn);
    if (why || !j) { if (!why) done_with(&d, &rep, rn); free(j); finish(o, why ? why : "failed", NULL); return; }
    remember(o, &d, &id, 0);
    if (o->what == SAFE_NEWRECOVERY) { const char *r = json_str(d.root, "recovery"); snprintf(j, 8192, "{\"recovery\":\"%s\"}", r ? r : ""); }
    else { char *w = ways_of(&d); snprintf(j, 8192, "{\"ways\":%s%%%s%%}", w ? w : "[]", json_str(d.root, "uuid")); free(w); }
    done_with(&d, &rep, rn);
    finish(o, NULL, j);
}

static char *users_json(const SafeOpen *s, const char *code) {
    SafeUser *u = calloc(20, sizeof *u);
    int n = u ? safelist_users(s, u, 20) : 0;
    Buf b = { malloc(20 * 2200 + 256), 0, 20 * 2200 + 256 };
    put(&b, "{\"code\":\"%s\",\"by\":[", code);
    for (int i = 0; i < n; i++) {
        char a[64 * 6 + 8], f[256 * 6 + 8];
        json_quote(a, sizeof a, u[i].app);
        json_quote(f, sizeof f, u[i].file);
        put(&b, "%s{\"app\":%s,\"file\":%s}", i ? "," : "", a, f);
    }
    /* another user's program, or one that is gone by now: something is, without a name */
    if (!n) put(&b, "{\"app\":\"\",\"file\":\"\"}");
    put(&b, "]}");
    free(u);
    return b.p;
}

/* the open safe a path means: the file's own number, or, if it was moved or deleted meanwhile, the path it opened with */
static int open_by_path(const char *path, SafeOpen *s) {
    struct stat st;
    SafeId id;
    if (!stat(path, &st)) { id = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino }; if (safelist_find(&id, s)) return 1; }
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0, hit = 0;
    for (int i = 0; i < n && !hit; i++) if (!strcmp(l[i].file, path)) { *s = l[i]; hit = 1; }
    free(l);
    return hit;
}

static void do_close(Op *o) {
    SafeOpen *s = malloc(sizeof *s);
    char arg[80];
    const char *why = NULL;
    char *j = NULL;
    if (!s || !(o->sid.ino ? safelist_find(&o->sid, s) : open_by_path(o->path, s))) why = "missing";
    else {
        o->sid = s->id;
        snprintf(arg, sizeof arg, "%u.%u.%llu", s->id.maj, s->id.min, (unsigned long long)s->id.ino);
        why = ask_root(o, "safe-close", arg, -1, NULL, 0);
        if (why && !strcmp(why, "missing")) why = NULL;       /* closed meanwhile: what was asked for */
        safelist_refresh();
        if (why && (!strcmp(why, "busy") || !strcmp(why, "held"))) {
            if (!strcmp(why, "held")) s->mount[0] = 0;        /* unmounted: whoever has it in its own view */
            j = users_json(s, "busy");
            free(s);
            post_text(M_END, o, !strcmp(why, "held") ? "held" : "error", j, -1);
            return;
        }
    }
    free(s);
    finish(o, why, why ? NULL : strdup("{}"));
}

static void *op_thread(void *arg) {
    Op *o = arg;
    if (o->no) finish(o, o->no, NULL);
    else if (cancelled(o)) finish(o, "cancelled", NULL);
    else switch (o->what) {
    case SAFE_INFO: do_info(o); break;
    case SAFE_CREATE: do_create(o); break;
    case SAFE_OPEN: do_open(o); break;
    case SAFE_CLOSE: do_close(o); break;
    default: do_change(o); break;
    }
    return NULL;
}

/* ---- the main thread ---- */

static Known *known_by(const char *path) { for (int i = 0; i < nknown; i++) if (!strcmp(known[i].path, path)) return &known[i]; return NULL; }
static Known *known_add(const char *path, const SafeId *id) {
    Known *k = known_by(path);
    if (!k) {
        if (nknown == SAFECONF_MAX) {
            int i = 0;
            while (i < nknown && known[i].open) i++;
            if (i == nknown) return NULL;
            known[i] = known[--nknown];
        }
        k = &known[nknown++];
        memset(k, 0, sizeof *k);
        snprintf(k->path, sizeof k->path, "%s", path);
    }
    k->id = *id;
    return k;
}

static void tell(const char *what, const char *path, const char *why, const char *by) {
    char *q = NULL;
    quoted(&q, path);
    size_t n = (q ? strlen(q) : 0) + (by ? strlen(by) : 0) + 96;
    char *j = q ? malloc(n) : NULL;
    if (j) {
        /* by: users_json's text; its list is what follows "by": */
        const char *l = by ? strstr(by, "\"by\":") : NULL;
        snprintf(j, n, "{\"path\":%s,\"why\":\"%s\"%s%s", q, why, l ? "," : "}", l ? l : "");
        say(0, what, j);
    }
    free(j);
    free(q);
}

static int add_text(Op *o, const char *k, const char *v) {
    char *q = NULL;
    quoted(&q, v);
    int r = q ? snprintf(o->req + o->req_n, REQ_CAP - o->req_n, ",\"%s\":%s", k, q) : -1;
    free(q);
    if (r < 0 || o->req_n + (size_t)r + 2 > REQ_CAP) return -1;
    o->req_n += (size_t)r;
    return 0;
}

/* a secret's text, escaped straight into the locked page */
static int add_secret(Op *o, const SafeSecret *s) {
    static const char *const ok[] = { "password", "recovery", "pin", "proofPassword", "proofRecovery", "proofPin", NULL };
    int k = 0;
    while (ok[k] && strcmp(ok[k], s->name)) k++;
    if (!ok[k] || o->req_n + s->n * 6 + 40 > REQ_CAP) return -1;
    char *p = o->req + o->req_n;
    p += sprintf(p, ",\"%s\":\"", ok[k]);
    for (size_t i = 0; i < s->n; i++) {
        unsigned char c = (unsigned char)s->text[i];
        if (c == '"' || c == '\\') { *p++ = '\\'; *p++ = (char)c; }
        else if (c < 0x20) p += sprintf(p, "\\u%04x", c);
        else *p++ = (char)c;
    }
    *p++ = '"';
    o->req_n = (size_t)(p - o->req);
    return 0;
}

static int build(Op *o, const SafeReq *r) {
    static const char *const verb[] = { "", "safe-info", "safe-create", "safe-open", "", "safe-add", "safe-remove", "safe-recovery" };
    if (o->no || r->what == SAFE_CLOSE) return 0;
    o->req = mmap(NULL, REQ_CAP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (o->req == MAP_FAILED) { o->req = NULL; return -1; }
    if (mlock(o->req, REQ_CAP)) { /* the limit is reached: it is wiped as soon as it is sent all the same */ }
    madvise(o->req, REQ_CAP, MADV_DONTDUMP);
    madvise(o->req, REQ_CAP, MADV_DONTFORK);
    o->req_n = (size_t)snprintf(o->req, REQ_CAP, "{\"op\":\"%s\",\"rid\":%d,\"key\":%s,\"keep\":%s", verb[r->what], o->id, o->key ? "true" : "false", o->keep ? "true" : "false");
    int bad = 0;
    if (r->way) bad |= add_text(o, r->what == SAFE_OPEN ? "way" : "kind", r->way);
    if (r->proof) bad |= add_text(o, "proof", r->proof);
    if (r->what == SAFE_REMOVE) o->req_n += (size_t)snprintf(o->req + o->req_n, REQ_CAP - o->req_n, ",\"slot\":%d", o->slot);
    if (o->keep) {
        /* only the words of the item Passwords will show: lord-vault opens nothing by them */
        char t[NAME_MAX + 1];
        snprintf(t, sizeof t, "%.*s", (int)(strlen(strrchr(o->path, '/') + 1) - 5), strrchr(o->path, '/') + 1);
        bad |= add_text(o, "title", t) | add_text(o, "where", o->path);
    }
    for (int i = 0; i < r->nsecret && !bad; i++) if (r->secret[i].text && r->secret[i].n) bad |= add_secret(o, &r->secret[i]);
    if (bad || o->req_n + 2 > REQ_CAP) return -1;
    o->req[o->req_n++] = '}';
    return 0;
}

/* why: it closes by itself, and which one, by its file (sid) */
static int begin(const SafeReq *r, const char *why, int silent, const SafeId *sid) {
    if (!say || !r->path || r->path[0] != '/' || strlen(r->path) >= PATH_MAX) return 0;
    Op *o = NULL;
    for (int i = 0; i < OPS_MAX && !o; i++) if (!ops[i].used) o = &ops[i];
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    o->id = next_id++;
    if (next_id > 1 << 30) next_id = 1;
    o->what = r->what; o->size = r->size; o->password = r->password; o->keep = r->keep && r->password;
    o->key = r->what == SAFE_ADD ? r->way && !strcmp(r->way, "key") : r->key;
    o->no = r->no; o->silent = silent;
    if (sid) o->sid = *sid;
    snprintf(o->path, sizeof o->path, "%s", r->path);
    snprintf(o->why, sizeof o->why, "%s", why ? why : "");
    snprintf(o->way, sizeof o->way, "%s", r->way ? r->way : "");
    snprintf(o->label, sizeof o->label, "%s", r->label ? r->label : "");
    o->slot = r->id && r->id[0] >= '0' && r->id[0] <= '9' && strlen(r->id) <= 2 ? atoi(r->id) : -1;
    if ((r->what == SAFE_CREATE || r->what == SAFE_INFO || r->what == SAFE_OPEN) && !o->no && (strlen(o->path) < 6 || strcasecmp(o->path + strlen(o->path) - 5, ".safe")))
        o->no = r->what == SAFE_CREATE ? "place" : "not-safe";
    if (build(o, r)) { drop_req(o); return 0; }
    pthread_mutex_lock(&mu);
    o->used = 1;
    pthread_mutex_unlock(&mu);
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 512 * 1024);
    int bad = pthread_create(&t, &a, op_thread, o);
    pthread_attr_destroy(&a);
    if (bad) { drop_req(o); o->used = 0; return 0; }
    return o->id;
}

int safe_request(const SafeReq *r) { return begin(r, NULL, 0, NULL); }

int safe_cancel(int id) {
    for (int i = 0; i < OPS_MAX; i++) {
        Op *o = &ops[i];
        if (!o->used || o->id != id || o->silent) continue;
        pthread_mutex_lock(&mu);
        int late = o->rooted;                                  /* root is at it: it goes on, and the answer says how it ended */
        if (!late) { o->cancelled = 1; o->want = 0; pthread_cond_broadcast(&cv); }
        pthread_mutex_unlock(&mu);
        if (late) return 0;
        char j[64];
        snprintf(j, sizeof j, "{\"op\":\"safe-cancel\",\"rid\":%d}", id);
        /* a request of our own, whose answer nobody waits for */
        vc_ctl_fds(j, NULL, 0);
        return 1;
    }
    return 0;
}

/* a line of lord-vault's about a security key, on its reader thread */
static void on_vault(const char *json, size_t n) {
    JDoc d;
    if (json_parse(json, n, &d, NULL, 0)) return;
    int rid = (int)json_num(d.root, "rid", 0);
    const char *st = json_str(d.root, "st");
    for (int i = 0; i < OPS_MAX && st; i++) {
        Op *o = &ops[i];
        pthread_mutex_lock(&mu);
        int mine = o->used && o->id == rid;
        if (mine && !strcmp(st, "device")) {
            o->want = (int)json_num(d.root, "want", 0);
            o->want_since = o->look_at = 0;
            o->told_insert = 0;
        }
        pthread_mutex_unlock(&mu);
        if (!mine) continue;
        if (!strcmp(st, "device")) wake();
        else if (!strcmp(st, "touch") || !strcmp(st, "work")) post_text(M_SAY, o, st, NULL, -1);
    }
    json_free(&d);
}

/* the security key a request waits for: any; another one that is plugged in too; or the one to add, which is not the one that
 * was just used to confirm (as long as that one is still plugged in) */
static void look_for_key(Op *o, double now) {
    FidoDev d[8];
    int n = fidodev_list(d, 8), pick = -1, want = o->want;
    if (!o->want_since) o->want_since = now;
    if (want == 1) o->nused = 0;
    if (want == 3 && o->last_dev[0]) {
        int there = 0;
        for (int i = 0; i < n; i++) there |= !strcmp(d[i].path, o->last_dev);
        if (!there) o->last_dev[0] = 0;
    }
    for (int i = 0; i < n && pick < 0; i++) {
        int was = 0;
        if (want == 2) for (int k = 0; k < o->nused; k++) was |= !strcmp(d[i].path, o->used_dev[k]);
        if (want == 3) was = !strcmp(d[i].path, o->last_dev);
        if (!was) pick = i;
    }
    int fd = pick >= 0 ? fidodev_open(d[pick].path) : -1;
    if (fd < 0 && want != 2 && now - o->want_since < KEY_WAIT_MS) {
        o->look_at = now + KEY_LOOK_MS;
        if (!o->told_insert) { o->told_insert = 1; if (!o->silent) say(o->id, "insert", NULL); }
        return;
    }
    if (fd >= 0) {
        if (o->nused < 4) snprintf(o->used_dev[o->nused++], sizeof o->used_dev[0], "%s", d[pick].path);
        snprintf(o->last_dev, sizeof o->last_dev, "%s", d[pick].path);
        if (want == 3 && !o->label[0]) snprintf(o->label, sizeof o->label, "%.63s", d[pick].name);
    }
    pthread_mutex_lock(&mu);
    o->want = 0;
    pthread_mutex_unlock(&mu);
    char j[64];
    snprintf(j, sizeof j, "{\"op\":\"safe-device\",\"rid\":%d}", o->id);
    vc_ctl_fds(j, &fd, fd >= 0 ? 1 : 0);
}

/* what lord-vault said of a safe, kept (safeconf.h): the names of its ways, and whether Passwords has its password */
static void learn(Msg *m) {
    Op *o = &ops[m->op];
    Known *k = m->text ? known_add(m->text, &m->sid) : NULL;
    if (k) snprintf(k->uuid, sizeof k->uuid, "%s", m->uuid);
    if (k && m->opened) { k->open = 1; k->told = k->held = 0; k->io_at = k->look_at = 0; }
    SafeConf c = *safeconf_get(m->uuid), was = c;
    for (int s = 0; s < SAFECONF_WAYS; s++) {
        if (!(m->slots >> s & 1)) memset(&c.way[s], 0, sizeof c.way[s]);
        else if (o->what == SAFE_CREATE || (o->what == SAFE_ADD && s == m->made) || (o->what == SAFE_NEWRECOVERY && !c.way[s].added)) c.way[s].added = wall_ms();
    }
    if (o->what == SAFE_ADD && m->made >= 0 && m->made < SAFECONF_WAYS) snprintf(c.way[m->made].label, sizeof c.way[0].label, "%s", o->label);
    if (o->what == SAFE_CREATE && o->key) snprintf(c.way[o->password ? 1 : 0].label, sizeof c.way[0].label, "%s", o->label);   /* the order it is made in */
    if (m->kept >= 0) c.kept = m->kept;
    if (memcmp(&c, &was, sizeof c)) safeconf_set(&c);
}

/* the marks do_info and ways_of left in an answer, filled in here, where the names are: "@slot@" and "%uuid%" */
static char *fill(char *t) {
    char uuid[40] = "";
    char *u = t ? strchr(t, '%') : NULL, *e = u ? strchr(u + 1, '%') : NULL;
    if (!e || e - u - 1 != 36) return t;
    memcpy(uuid, u + 1, 36);
    const SafeConf *c = safeconf_get(uuid);
    Buf b = { malloc(strlen(t) + SAFECONF_WAYS * (64 * 6 + 64) + 256), 0, strlen(t) + SAFECONF_WAYS * (64 * 6 + 64) + 256 };
    for (char *p = t; b.p && *p;) {
        if (p == u) {
            /* (addWay and removeWay answer only the ways: these two are info's) */
            if (strstr(t, "\"used\":")) put(&b, ",\"kept\":%s,\"closing\":{\"sleep\":%s,\"lock\":%s,\"idle\":%d}", c->kept ? "true" : "false", c->sleep ? "true" : "false", c->lock ? "true" : "false", c->idle);
            p = e + 1;
        } else if (*p == '@') {
            int s = atoi(p + 1);
            char q[64 * 6 + 8];
            json_quote(q, sizeof q, c->way[s].label);
            put(&b, ",\"label\":%s,\"added\":%.0f", q, c->way[s].added);
            p = strchr(p + 1, '@') + 1;
        } else { char x[2] = { *p++, 0 }; put(&b, "%s", x); }
    }
    free(t);
    return b.p;
}

static void ended(Op *o, const char *what, char *json) {
    int held = !strcmp(what, "held"), ok = !strcmp(what, "done");
    Known *k = known_by(o->path);
    if (o->what == SAFE_CLOSE) {
        int gone = o->why[0] && json && strstr(json, "\"missing\"");      /* it had closed already */
        for (int i = 0; i < nknown && (ok || held || gone); i++) {
            if (!known[i].open || (o->sid.ino ? memcmp(&known[i].id, &o->sid, sizeof(SafeId)) != 0 : &known[i] != k)) continue;
            k = &known[i];
            k->open = 0;
            k->held = held;
        }
        if (ok) fprintf(stderr, "safes: one was closed%s%s\n", o->why[0] ? ": " : "", o->why);
        else if (held) fprintf(stderr, "safes: one was unmounted, but a program still holds it: its key stays until that program ends\n");
        if (o->why[0]) {
            if (ok) tell("closed", o->path, o->why, NULL);
            else if (!gone && (!k || !k->told)) { if (k) k->told = 1; tell("left", o->path, o->why, json); }
        }
    }
    if (!o->silent) say(o->id, held ? "error" : what, json);
    o->used = 0;
}

int safe_fd(void) { return efd; }

void safe_dispatch(void) {
    uint64_t v;
    if (read(efd, &v, sizeof v) < 0) { /* nothing new: the queue says */ }
    for (;;) {
        pthread_mutex_lock(&mu);
        Msg *m = mhead;
        if (m) { mhead = m->next; if (!mhead) mtail = NULL; }
        pthread_mutex_unlock(&mu);
        if (!m) return;
        Op *o = &ops[m->op];
        switch (m->type) {
        case M_SAY: if (!o->silent && o->used && o->id == m->id) say(m->id, m->what, m->text); break;
        case M_CONF: learn(m); break;
        case M_ADMIN: {
            int id = m->fd >= 0 ? admin_send_fd(m->what, m->text, strlen(m->text), m->fd) : admin_send(m->what, m->text, strlen(m->text));
            pthread_mutex_lock(&mu);
            o->admin = id;
            if (id <= 0) { snprintf(o->kind, sizeof o->kind, "ERR"); o->text[0] = 0; o->admin_done = 1; pthread_cond_broadcast(&cv); }
            pthread_mutex_unlock(&mu);
            break;
        }
        case M_END:
            if (!strcmp(m->what, "done") && (o->what == SAFE_INFO || o->what == SAFE_ADD || o->what == SAFE_REMOVE)) m->text = fill(m->text);
            ended(o, m->what, m->text);
            break;
        }
        if (m->text) { explicit_bzero(m->text, strlen(m->text)); free(m->text); }
        free(m);
    }
}

int safe_admin_reply(int id, const char *kind, const char *text) {
    if (id <= 0) return 0;
    for (int i = 0; i < OPS_MAX; i++) {
        Op *o = &ops[i];
        if (!o->used || o->admin != id) continue;
        if (strcmp(kind, "OK") && strcmp(kind, "ERR")) return 1;
        pthread_mutex_lock(&mu);
        snprintf(o->kind, sizeof o->kind, "%s", kind);
        snprintf(o->text, sizeof o->text, "%s", text);
        o->admin = 0;
        o->admin_done = 1;
        pthread_cond_broadcast(&cv);
        pthread_mutex_unlock(&mu);
        return 1;
    }
    return 0;
}

char *safe_list_json(void) {
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    Buf b = { malloc((size_t)(n + 1) * (PATH_MAX * 12 + 64)), 0, (size_t)(n + 1) * (PATH_MAX * 12 + 64) };
    char *q = malloc(PATH_MAX * 6 + 8);
    put(&b, "[");
    for (int i = 0, k = 0; i < n && q; i++) {
        if (!l[i].mount[0]) continue;
        const char *path = l[i].file;                      /* as it was asked for, when it was here */
        for (int j = 0; j < nknown; j++) if (known[j].open && !memcmp(&known[j].id, &l[i].id, sizeof(SafeId))) path = known[j].path;
        json_quote(q, PATH_MAX * 6 + 8, path);
        put(&b, "%s{\"path\":%s", k++ ? "," : "", q);
        json_quote(q, PATH_MAX * 6 + 8, l[i].mount);
        put(&b, ",\"mount\":%s,\"readOnly\":false}", q);
    }
    put(&b, "]");
    free(q);
    free(l);
    return b.p;
}

int safe_set_closing(const char *path, int sleep, int lock, double idle) {
    Known *k = known_by(path);
    if (!k || !k->uuid[0] || !safeconf_idle_ok(idle)) return 0;
    SafeConf c = *safeconf_get(k->uuid);
    c.sleep = sleep; c.lock = lock; c.idle = (int)idle;
    safeconf_set(&c);
    k->io_at = k->look_at = 0;                             /* the time starts now */
    k->told = 0;
    return 1;
}

/* ---- closing by itself (section 4.3) ---- */

static int close_for(Known *k, const char *why) {
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].what == SAFE_CLOSE && !strcmp(ops[i].path, k->path)) return 1;
    SafeReq r = { .what = SAFE_CLOSE, .path = k->path };
    return begin(&r, why, 1, &k->id) > 0;
}

int safe_moment(const char *why) {
    int n = 0;
    for (int i = 0; i < nknown; i++) {
        Known *k = &known[i];
        const SafeConf *c = safeconf_get(k->uuid);
        if (!k->open || !(!strcmp(why, "sleep") ? c->sleep : c->lock)) continue;
        k->told = 0;                                       /* each time it happens is told */
        n += close_for(k, why);
    }
    return n;
}

int safe_closing(void) {
    int n = 0;
    for (int i = 0; i < OPS_MAX; i++) n += ops[i].used && ops[i].what == SAFE_CLOSE;
    return n;
}

double safe_timeout(double now) {
    double best = -1;
#define SOONER(t) do { double t_ = (t) - now; if (t_ < 0) t_ = 0; if (best < 0 || t_ < best) best = t_; } while (0)
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].want) SOONER(ops[i].look_at);
    for (int i = 0; i < nknown; i++) {
        if (known[i].held) SOONER(now + GONE_MS);
        if (known[i].open && safeconf_get(known[i].uuid)->idle) SOONER(known[i].look_at);
    }
#undef SOONER
    return best;
}

void safe_tick(double now) {
    static double held_at;
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].want && now >= ops[i].look_at) look_for_key(&ops[i], now);
    int look = now - held_at >= GONE_MS;
    for (int i = 0; i < nknown; i++) {
        Known *k = &known[i];
        if (k->held && look) {
            held_at = now;
            if (!safelist_find(&k->id, NULL)) { k->held = 0; fprintf(stderr, "safes: the one that was held is closed now\n"); tell("closed", k->path, "late", NULL); }
        }
        int idle = k->open ? safeconf_get(k->uuid)->idle : 0;
        if (!idle || now < k->look_at) continue;
        k->look_at = now + 30000;
        SafeOpen *s = malloc(sizeof *s);
        uint64_t io = 0;
        if (!s || !safelist_find(&k->id, s) || safelist_io(s, &io)) { free(s); k->io_at = now; continue; }
        free(s);
        /* used: something was read from it or written to it. An open file that nobody touches doesn't count, and then the
         * unmount is refused and the person is told, once, until it is used again */
        if (!k->io_at || io != k->io) { k->io = io; k->io_at = now; k->told = 0; continue; }
        if (now - k->io_at >= idle * 60000.0) { close_for(k, "idle"); k->io_at = now; }
    }
}

/* ---- the session's start and end ---- */

int safe_start(void (*fn)(int id, const char *what, const char *json)) {
    if (say) return 0;
    if (!vc_available() || admin_fd() < 0) return -1;
    efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (efd < 0) return -1;
    safeconf_load(fsops_home());
    vc_set_safe_hook(on_vault);
    say = fn;
    safelist_refresh();
    /* the ones an earlier session left open: when they close is asked of their headers, for their id */
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    for (int i = 0; i < n; i++) {
        Known *k = l[i].mount[0] && l[i].file[0] ? known_add(l[i].file, &l[i].id) : NULL;
        if (!k) continue;
        k->open = 1;
        SafeReq r = { .what = SAFE_INFO, .path = k->path };
        begin(&r, NULL, 1, NULL);
    }
    if (n) fprintf(stderr, "safes: %d open from an earlier session\n", n);
    free(l);
    return 0;
}

static int stop_left, stop_id[SAFE_OPEN_MAX * 2], stop_ok;
static void stop_reply(int id, const char *kind, const char *text) {
    (void)text;
    if (safe_admin_reply(id, kind, text)) return;
    for (int i = 0; i < SAFE_OPEN_MAX * 2; i++) if (id > 0 && stop_id[i] == id && (!strcmp(kind, "OK") || !strcmp(kind, "ERR"))) { stop_id[i] = 0; stop_left--; stop_ok += kind[0] == 'O'; }
}
static int rooted(void) { int n = 0; for (int i = 0; i < OPS_MAX; i++) n += ops[i].used && ops[i].admin > 0; return n; }
static void nobody(int id, const char *what, const char *json) { (void)id; (void)what; (void)json; }

/* Sign-out. lord-server's loop is over: root's answers are read here. A safe that something still uses stays open (a plain
 * unmount is all that is approved: closing it for certain is docs/ENCRYPTED-DISKS.md 16.12 c, and would go here), and the
 * next session of this person lists it. */
void safe_stop(void) {
    if (!say) return;
    say = nobody;
    double end = now_ms() + 15000;
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && !ops[i].silent) safe_cancel(ops[i].id);
    /* a program that is still ending may let go of its file a moment later: asked up to three times */
    int asked = 0;
    double again = 0;
    while (now_ms() < end && admin_fd() >= 0) {
        safe_dispatch();
        if (!stop_left && !rooted() && now_ms() >= again) {     /* (one that was opening is open, or isn't, by now) */
            SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
            int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
            for (int i = 0; i < n && asked < 3; i++) {
                char arg[80];
                snprintf(arg, sizeof arg, "%u.%u.%llu", l[i].id.maj, l[i].id.min, (unsigned long long)l[i].id.ino);
                stop_id[i] = admin_send("safe-close", arg, strlen(arg));
                if (stop_id[i] > 0) stop_left++; else stop_id[i] = 0;
            }
            free(l);
            if (!n || asked++ >= 3) break;
            again = now_ms() + 2000;
        }
        struct pollfd p[2] = { { admin_fd(), POLLIN, 0 }, { efd, POLLIN, 0 } };
        poll(p, 2, 200);
        if (p[0].revents) admin_dispatch(stop_reply);
    }
    safelist_refresh();
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int left = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    free(l);
    if (stop_ok || left) fprintf(stderr, "safes: %d closed at the end of the session, %d still open (something uses them)\n", stop_ok, left);
}
