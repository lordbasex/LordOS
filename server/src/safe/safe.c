/* safe.c — safes in lord-server (safe.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safe.h"
#include "safeconf.h"
#include "safelist.h"
#include "safewait.h"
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
#include <stddef.h>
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
#ifdef SAFE_TEST
#define LOCAL(fs) ((void)(fs), 1)              /* the tests may run on a memory file system */
#else
#define LOCAL(fs) safedm_local_fs((unsigned long)(fs).f_type)
#endif

/* lord-vault's answer, checked field by field before anything is made of it (read_answer): the file's own text is in it */
enum { W_NONE, W_PASSWORD, W_KEY, W_RECOVERY };
typedef struct {
    int ok, kept, made;                     /* kept: 1, 0 or -1 not known; made: the slot just added, or -1 */
    char uuid[40], recovery[48];
    uint64_t off, len;
    unsigned char way[SAFECONF_WAYS];       /* what each slot is */
    const char *left;                       /* what the disk failed to do in the change (safenative.js), or NULL */
    int one;                                /* the disk took only one of the header's two copies */
} Answer;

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
    SafeId sid;                             /* which file; ino 0 until it is known */
    SafeId whose;                           /* set before its thread starts, or ino 0. SAFE_INFO: the open safe it is asked for, and no other
                                             * file. SAFE_CLOSE asked by path: the open one last seen at that path */
    Answer ans;
    double used_bytes;
    char mount[PATH_MAX];
    char code[16];                          /* why it ended badly, by itself: the text that goes to the desktop has names of the person's in it */
    char mark[40];                          /* (main thread) the safe that was marked before its recovery key is changed (mark_before), and */
    int was;                                /* whether it was already, by an earlier one */
    int must;                               /* (main thread) moments that came while it was opening: its safe's, once it has ended (settle) */
} Op;

static Op ops[OPS_MAX];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int efd = -1, next_id = 1, vault_users;
static void (*say)(int id, const char *what, const char *json);

/* what threads leave for the main loop */
enum { M_SAY = 1, M_ADMIN, M_END };
typedef struct Msg { struct Msg *next; int type, op, fd, id; char what[12]; char *text; } Msg;
static Msg *mhead, *mtail;

/* the safes this session knows, each by its file's device and inode: at an open safe's path there may be another file by now, and then
 * there may be two entries with one path. Their id in the header, and how they are being used */
/* uuid: "" until lord-vault has read it; asked again at ask_at, ask_ms after the last time */
typedef struct { char path[PATH_MAX]; char uuid[40]; SafeId id; int open, told, held, due; uint64_t io; double io_at, look_at, ask_at, ask_ms; } Known;
static Known known[SAFECONF_MAX];
static int nknown;

#define same safedm_same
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
    else if (st->st_uid != getuid() || fstatfs(fd, &fs) || !LOCAL(fs) || safelist_inside(o->real)) *why = "place";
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

/* a whole number of an answer, or def when it isn't one from lo to hi */
static double num(const JVal *v, const char *k, double lo, double hi, double def) {
    const JVal *x = json_get(v, k);
    return x && x->type == J_NUM && x->num >= lo && x->num <= hi && x->num == (double)(int64_t)x->num ? x->num : def;
}
static int recovery_ok(const char *r) {
    if (!r || strlen(r) != 47) return 0;
    for (int i = 0; i < 47; i++) if (i % 6 == 5 ? r[i] != '-' : !strchr("0123456789ABCDEFGHJKMNPQRSTVWXYZ", r[i])) return 0;
    return 1;
}

/* the ones that write the header, whose answers say whose they are and whether the disk took only one copy of it */
static int tells(int what) { return what == SAFE_CREATE || what == SAFE_OPEN || what == SAFE_ADD || what == SAFE_REMOVE || what == SAFE_NEWRECOVERY; }

/* the answer into a; NULL, or why it can't be used. The safe's id comes from its file, so it is whatever somebody wrote there:
 * only the form every tool makes is taken (vault/luks2.c refuses the others too) */
static const char *read_answer(const Op *o, const JVal *r, Answer *a) {
    memset(a, 0, sizeof *a);
    const char *u = json_str(r, "uuid"), *rec = json_str(r, "recovery");
    if (!safeconf_uuid_ok(u)) return "not-safe";
    snprintf(a->uuid, sizeof a->uuid, "%s", u);
    a->off = (uint64_t)num(r, "off", 1, 9e15, 0);
    a->len = (uint64_t)num(r, "len", 1, 9e15, 0);
    a->kept = (int)num(r, "kept", -1, 1, -1);
    a->made = (int)num(r, "made", 0, SAFECONF_WAYS - 1, -1);
    int n = 0;
    const JVal *s = json_get(r, "slots");
    for (s = s && s->type == J_ARR ? s->kid : NULL; s; s = s->next) {
        int k = (int)num(s, "slot", 0, SAFECONF_WAYS - 1, -1);
        const char *w = json_str(s, "kind");
        int kind = !w ? W_NONE : !strcmp(w, "password") ? W_PASSWORD : !strcmp(w, "key") ? W_KEY : !strcmp(w, "recovery") ? W_RECOVERY : W_NONE;
        if (k >= 0 && kind) { a->way[k] = (unsigned char)kind; n++; }
    }
    int wants = o->what == SAFE_CREATE || o->what == SAFE_NEWRECOVERY;
    if (!a->off || !a->len || !n || (wants && !recovery_ok(rec))) return "failed";
    if (wants) snprintf(a->recovery, sizeof a->recovery, "%s", rec);
    /* a word that isn't one of the change's own is the worst of them: it never becomes a change that went well */
    const char *left = json_str(r, "left");
    if (left && *left && (o->what == SAFE_ADD || o->what == SAFE_REMOVE || o->what == SAFE_NEWRECOVERY))
        a->left = !strcmp(left, "data") && o->what != SAFE_ADD ? "data" : !strcmp(left, "old") && o->what == SAFE_NEWRECOVERY ? "old" : "unsure";
    a->one = tells(o->what) && json_bool(r, "one", 0);
    a->ok = 1;
    return NULL;
}

/* asks lord-vault, and leaves its answer in o->ans; the descriptors are closed */
static const char *ask_vault(Op *o, int *fds, int nfds) {
    char *rep = NULL;
    size_t rn = 0;
    /* vclient.c keeps a few waiting requests for all of lord-server: safes take at most three */
    pthread_mutex_lock(&mu);
    while (vault_users >= 3 && !o->cancelled) pthread_cond_wait(&cv, &mu);
    vault_users++;
    pthread_mutex_unlock(&mu);
    int r = -1;
    /* a change that was asked for and whose answer didn't come, or can't be read: it may be made */
    const char *lost = o->what == SAFE_ADD || o->what == SAFE_REMOVE || o->what == SAFE_NEWRECOVERY ? "unsure" : "failed";
    if (cancelled(o)) for (int i = 0; i < nfds; i++) close(fds[i]);
    else r = vc_request_wait_fds(o->req, o->req_n, fds, nfds, &rep, &rn, VAULT_MS);
    drop_req(o);
    pthread_mutex_lock(&mu);
    vault_users--;
    o->want = 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if ((r == VC_TIMEOUT || (!r && !rep)) && lost[0] == 'u') return lost;
    if (r || !rep) return cancelled(o) ? "cancelled" : "failed";       /* it was never sent */
    JDoc d;
    const char *why = lost;
    if (!json_parse(rep, rn, &d, NULL, 0)) {
        static const char *const codes[] = { "failed", "unsure", "wrong", "other-key", "pin", "pin-needed", "pin-locked", "no-key", "no-touch", "key-unsupported", "vault-locked",
                                             "not-kept", "not-safe", "settings", "last-way", "short", "cancelled" };
        const char *e = json_str(d.root, "error");
        if (!e) { if (d.root && d.root->type == J_OBJ && (why = read_answer(o, d.root, &o->ans)) && lost[0] == 'u') why = lost; }
        else for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) if (!strcmp(e, codes[i])) why = codes[i];
        json_free(&d);
    }
    explicit_bzero(rep, rn);
    free(rep);
    return why;
}

/* asks root, from the main loop, and waits. fd: the key's pipe (it is closed) */
static const char *ask_root(Op *o, const char *action, const char *arg, int fd, char *out, size_t n) {
    char *t = strdup(arg);
    pthread_mutex_lock(&mu);
    /* from here it can't be cancelled, and until here it can: one or the other, never neither */
    int stop = !t || (o->cancelled && fd >= 0);
    if (!stop) { o->admin_done = 0; o->rooted = 1; }
    pthread_mutex_unlock(&mu);
    if (stop) { free(t); if (fd >= 0) close(fd); return "cancelled"; }
    post_text(M_ADMIN, o, action, t, fd);
    pthread_mutex_lock(&mu);
    while (!o->admin_done) pthread_cond_wait(&cv, &mu);
    int ok = !strcmp(o->kind, "OK");
    static const char *const words[][2] = { { "safe.missing", "missing" }, { "safe.place", "place" }, { "safe.in-use", "in-use" }, { "safe.too-many", "too-many" },
                                            { "safe.check", "check" }, { "safe.busy", "busy" }, { "safe.held", "held" } };
    const char *why = ok ? NULL : "failed";
    for (size_t i = 0; !ok && i < sizeof words / sizeof *words; i++) if (!strcmp(o->text, words[i][0])) why = words[i][1];
    if (why && !strcmp(why, "failed")) fprintf(stderr, "safes: the root helper answered %s\n", o->text[0] ? o->text : "nothing");
    if (ok && out) snprintf(out, n, "%s", o->text);
    pthread_mutex_unlock(&mu);
    return why;
}

static void quoted(char **s, const char *v) { size_t n = strlen(v) * 6 + 8; *s = malloc(n); if (*s) json_quote(*s, n, v); }

static void finish(Op *o, const char *why, char *json) {
    snprintf(o->code, sizeof o->code, "%s", why ? why : "");
    if (why) {
        free(json);
        /* (whose it was: a desktop that has started again since doesn't know this request, and this one has to be told) */
        char *q = NULL;
        if (!strcmp(why, "unsure")) quoted(&q, o->path);
        if (asprintf(&json, "{\"code\":\"%s\"%s%s}", why, q ? ",\"path\":" : "", q ? q : "") < 0) json = NULL;
        free(q);
    }
    drop_req(o);
    post_text(M_END, o, why ? "error" : "done", json, -1);
}

typedef struct { char *p; size_t n, cap; } Buf;
static void put(Buf *b, const char *f, ...) __attribute__((format(printf, 2, 3)));
static void put(Buf *b, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int k = b->p && b->n < b->cap ? vsnprintf(b->p + b->n, b->cap - b->n, f, ap) : 0;
    va_end(ap);
    if (k > 0) b->n += (size_t)k;
}

static void do_info(Op *o) {
    struct stat st;
    const char *why = NULL;
    int fd = open_file(o, O_RDONLY, &o->sid, &st, &why);
    if (fd >= 0 && o->whose.ino && !same(&o->sid, &o->whose)) { close(fd); fd = -1; why = "missing"; }     /* not the one that is open */
    if (fd >= 0) { o->used_bytes = (double)st.st_blocks * 512; why = ask_vault(o, &fd, 1); }
    finish(o, why, NULL);
}

static const char *root_open(Op *o, const char *mode, int pipe_fd) {
    char *arg = malloc(PATH_MAX + 128);
    if (!arg) { close(pipe_fd); return "failed"; }
    snprintf(arg, PATH_MAX + 128, "%s\n%llu\n%llu\n%u.%u.%llu\n%s", mode, (unsigned long long)o->ans.off, (unsigned long long)o->ans.len, o->sid.maj, o->sid.min,
             (unsigned long long)o->sid.ino, o->real);
    safelist_will_open();
    const char *why = ask_root(o, "safe-open", arg, pipe_fd, o->mount, sizeof o->mount);
    free(arg);
    return why;
}

static void do_open(Op *o) {
    struct stat st;
    const char *why = NULL;
    int fd = open_file(o, O_RDWR, &o->sid, &st, &why), p[2];
    if (fd < 0) { finish(o, why, NULL); return; }
    SafeOpen *is = malloc(sizeof *is);
    /* open already: another window did it, or an earlier session. One that is there without a folder is root's to tell: what a
     * killed helper left, which it removes, or one that something still holds, which it refuses */
    if (is && safelist_find(&o->sid, is) && is->mount[0]) {
        close(fd);
        snprintf(o->mount, sizeof o->mount, "%s", is->mount);
        free(is);
        finish(o, why, NULL);
        return;
    }
    free(is);
    if (pipe2(p, O_CLOEXEC)) { close(fd); finish(o, "failed", NULL); return; }
    int fds[2] = { fd, p[1] };
    if ((why = ask_vault(o, fds, 2))) close(p[0]);
    else why = root_open(o, "old", p[0]);
    safelist_refresh();
    if (!why) {
        /* what was looked at inside an archive in it, the last time it was open (apps/files/archive.js) */
        if (safelist_seen_clear(o->mount)) fprintf(stderr, "safes: what was looked at in an archive of one couldn't be deleted from it: %s\n", strerror(errno));
    }
    finish(o, why, NULL);
}

static void do_create(Op *o) {
    char dir[PATH_MAX];
    const char *why = place_of(o->path, o->real, sizeof o->real), *base;
    struct statfs fs;
    struct stat st = { 0 };
    int fd = -1, df = -1, p[2];
    if (why) goto out;
    snprintf(dir, sizeof dir, "%s", o->real);
    *strrchr(dir, '/') = 0;
    base = strrchr(o->real, '/') + 1;
    df = open(dir[0] ? dir : "/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (df < 0 || fstatfs(df, &fs) || !LOCAL(fs) || safelist_inside(o->real)) { why = "place"; goto out; }
    if (!(o->size >= SIZE_MIN - SAFE_SECTOR_SIZE && o->size <= 1e15)) { why = "space"; goto out; }
    uint64_t size = (uint64_t)o->size / SAFE_SECTOR_SIZE * SAFE_SECTOR_SIZE;
    if ((double)fs.f_bavail * (double)fs.f_bsize < (double)size) { why = "space"; goto out; }
    fd = openat(df, base, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) { why = errno == EEXIST ? "exists" : errno == ENOSPC ? "space" : "place"; goto out; }
    /* the size it may grow to; a disk without sparse files (FAT32, exFAT) takes it all now */
    if (ftruncate(fd, (off_t)size) || fstat(fd, &st) || (uint64_t)st.st_size != size) { why = errno == ENOSPC || errno == EFBIG ? "space" : "failed"; goto drop; }
    o->sid = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino };
    if (pipe2(p, O_CLOEXEC)) { why = "failed"; goto drop; }
    int fds[2] = { fcntl(fd, F_DUPFD_CLOEXEC, 3), p[1] };
    if ((why = ask_vault(o, fds, 2))) close(p[0]);
    else if (!(why = root_open(o, "new", p[0]))) fsync(df);
    safelist_refresh();
drop:
    if (why) {                                               /* it was never one: not left half made. Only the file made here */
        struct stat now;
        if (!fstat(fd, &st) && !fstatat(df, base, &now, AT_SYMLINK_NOFOLLOW) && now.st_ino == st.st_ino && now.st_dev == st.st_dev && !safelist_find(&o->sid, NULL)) unlinkat(df, base, 0);
    }
out:
    if (fd >= 0) close(fd);
    if (df >= 0) close(df);
    finish(o, why, NULL);
}

static void do_change(Op *o) {
    struct stat st;
    const char *why = NULL;
    int fd = open_file(o, O_RDWR, &o->sid, &st, &why);
    if (fd >= 0 && o->what == SAFE_NEWRECOVERY) safeconf_wait();       /* the mark is on the disk before the change is */
    if (fd >= 0) why = ask_vault(o, &fd, 1);
    finish(o, why, NULL);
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

/* the open safe a path means: the file that is there; if that one isn't open, the one that was there when it opened (whose), which was
 * moved, deleted or replaced meanwhile; or the one whose path is this for the kernel */
static int open_by_path(const char *path, const SafeId *whose, SafeOpen *s) {
    struct stat st;
    SafeId id;
    if (!stat(path, &st)) { id = (SafeId){ major(st.st_dev), minor(st.st_dev), st.st_ino }; if (safelist_find(&id, s)) return 1; }
    if (whose->ino && safelist_find(whose, s)) return 1;
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0, hit = 0;
    for (int i = 0; i < n && !hit; i++) if (!strcmp(l[i].file, path)) { *s = l[i]; hit = 1; }
    free(l);
    return hit;
}

#define CLOSE_WAIT_MS 3000             /* a sleep doesn't wait much longer */
static int (*before_close)(const char *mount, double ms);
void safe_set_before_close(int (*fn)(const char *mount, double ms)) { before_close = fn; }
static void do_close(Op *o) {
    SafeOpen *s = malloc(sizeof *s);
    char arg[80];
    const char *why = NULL;
    char *j = NULL;
    if (!s || !(o->sid.ino ? safelist_find(&o->sid, s) : open_by_path(o->path, &o->whose, s))) why = "missing";
    else {
        o->sid = s->id;
        snprintf(arg, sizeof arg, "%u.%u.%llu", s->id.maj, s->id.min, (unsigned long long)s->id.ino);
        /* what the apps are still writing in it (fsasync.c), or the save in progress itself keeps it from closing */
        if (before_close && s->mount[0]) before_close(s->mount, CLOSE_WAIT_MS);
        why = ask_root(o, "safe-close", arg, -1, NULL, 0);
        if (why && !strcmp(why, "missing")) why = NULL;       /* closed meanwhile: what was asked for */
        safelist_refresh();
        if (why && (!strcmp(why, "busy") || !strcmp(why, "held"))) {
            if (!strcmp(why, "held")) s->mount[0] = 0;        /* unmounted: whoever has it in its own view */
            j = users_json(s, "busy");
            snprintf(o->code, sizeof o->code, "busy");
            free(s);
            post_text(M_END, o, !strcmp(why, "held") ? "held" : "error", j, -1);
            return;
        }
    }
    free(s);
    finish(o, why, NULL);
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

static Known *known_of(const SafeId *id) { for (int i = 0; i < nknown; i++) if (id->ino && same(&known[i].id, id)) return &known[i]; return NULL; }
/* whether the file at path is that one, now */
static int is_at(const char *path, const SafeId *id) {
    struct stat st;
    if ((safelist_remote && safelist_remote(path)) || stat(path, &st)) return 0;
    SafeId is = { major(st.st_dev), minor(st.st_dev), st.st_ino };
    return same(&is, id);
}
/* the open one that was at path when it opened */
static Known *open_at(const char *path) { for (int i = 0; i < nknown; i++) if (known[i].open && !strcmp(known[i].path, path)) return &known[i]; return NULL; }
/* the entry of that file. One that isn't open is taken again for the file that is at its path now, or for another path of the same
 * number: what was known of it is forgotten */
static Known *known_add(const char *path, const SafeId *id) {
    Known *k = known_of(id);
    if (k && (k->open || !strcmp(k->path, path))) { snprintf(k->path, sizeof k->path, "%s", path); return k; }     /* (moved: where it was just found) */
    for (int i = 0; !k && i < nknown; i++) if (!known[i].open && !strcmp(known[i].path, path)) k = &known[i];
    if (!k) {
        if (nknown == SAFECONF_MAX) {
            int i = 0;
            while (i < nknown && known[i].open) i++;
            if (i == nknown) return NULL;
            known[i] = known[--nknown];
        }
        k = &known[nknown++];
    }
    memset(k, 0, sizeof *k);
    snprintf(k->path, sizeof k->path, "%s", path);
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

/* A safe whose recovery key is going to be changed is marked first (safeconf.h `unnoted`), for whoever starts next if this process ends, or the session
 * does, before the person has written the new one down. A change that wasn't made leaves it as it was */
static void mark_before(Op *o) {
    struct stat st;
    if (safelist_remote && safelist_remote(o->path)) return;
    if (stat(o->path, &st)) return;
    SafeId id = { major(st.st_dev), minor(st.st_dev), st.st_ino };
    const Known *k = known_of(&id);
    if (!k || !safeconf_uuid_ok(k->uuid)) return;           /* (the sheet reads its header first; then it is marked with the answer) */
    snprintf(o->mark, sizeof o->mark, "%s", k->uuid);
    o->was = safeconf_get(k->uuid)->unnoted[0] != 0;
    safeconf_unnoted(k->uuid, o->path);
}
static void mark_after(Op *o, const char *code) {
    if (!o->mark[0] || o->was || !code[0] || !strcmp(code, "unsure")) return;
    int other = 0;                                          /* another change of the same one is under way: it decides */
    for (int i = 0; i < OPS_MAX; i++) if (&ops[i] != o && ops[i].used && !strcmp(ops[i].mark, o->mark)) { ops[i].was = 0; other = 1; }
    if (!other) safeconf_unnoted(o->mark, "");
}

/* why: it closes by itself. sid: which one, by its file, for that and for SAFE_INFO of an open one */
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
    if (sid && r->what == SAFE_INFO) o->whose = *sid;
    else if (sid) o->sid = *sid;
    else if (r->what == SAFE_CLOSE) { const Known *k = open_at(r->path); if (k) o->whose = k->id; }
    snprintf(o->path, sizeof o->path, "%s", r->path);
    snprintf(o->why, sizeof o->why, "%s", why ? why : "");
    snprintf(o->way, sizeof o->way, "%s", r->way ? r->way : "");
    snprintf(o->label, sizeof o->label, "%s", r->label ? r->label : "");
    o->slot = r->id && r->id[0] >= '0' && r->id[0] <= '9' && strlen(r->id) <= 2 ? atoi(r->id) : -1;
    if ((r->what == SAFE_CREATE || r->what == SAFE_INFO || r->what == SAFE_OPEN) && !o->no && (strlen(o->path) < 6 || strcasecmp(o->path + strlen(o->path) - 5, ".safe")))
        o->no = r->what == SAFE_CREATE ? "place" : "not-safe";
    if (build(o, r)) { drop_req(o); return 0; }
    if (o->what == SAFE_NEWRECOVERY && !o->no) mark_before(o);
    /* lord-vault dies with the thread that starts it (its PR_SET_PDEATHSIG): never a request's own, which ends */
    vc_start();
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
    if (bad) { mark_after(o, "failed"); drop_req(o); o->used = 0; return 0; }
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
static void learn(Op *o) {
    const Answer *a = &o->ans;
    Known *k = known_add(o->path, &o->sid);
    if (k && !(k->open && k->uuid[0])) snprintf(k->uuid, sizeof k->uuid, "%s", a->uuid);     /* an open one keeps the id it opened with */
    SafeConf c = *safeconf_get(a->uuid), was = c;
    for (int s = 0; s < SAFECONF_WAYS; s++) {
        if (!a->way[s]) memset(&c.way[s], 0, sizeof c.way[s]);
        else if (o->what == SAFE_CREATE || (o->what == SAFE_ADD && s == a->made) || (o->what == SAFE_NEWRECOVERY && a->way[s] == W_RECOVERY)) {
            memset(&c.way[s], 0, sizeof c.way[s]);
            c.way[s].added = wall_ms();
            if ((o->what == SAFE_ADD || o->what == SAFE_CREATE) && (o->what == SAFE_ADD || a->way[s] == W_KEY)) snprintf(c.way[s].label, sizeof c.way[s].label, "%s", o->label);
        }
    }
    if (a->kept >= 0) c.kept = a->kept;
    if (memcmp(&c, &was, sizeof c)) safeconf_set(&c);
    safeconf_is_at(a->uuid, o->path);
}

/* the answer of a request that went well, as sdk/safenative.js has it: every text in it is quoted here, where it is written */
static char *done_json(const Op *o) {
    static const char *const kinds[] = { "", "password", "key", "recovery" };
    const Answer *a = &o->ans;
    size_t cap = (sizeof o->mount + sizeof o->path) * 6 + SAFECONF_WAYS * (sizeof ((SafeWay *)0)->label * 6 + 96) + 512;
    Buf b = { malloc(cap), 0, cap };
    char q[sizeof ((SafeWay *)0)->label * 6 + 8], *m = NULL;
    put(&b, "{");
    if (o->what == SAFE_INFO || o->what == SAFE_ADD || o->what == SAFE_REMOVE) {
        const SafeConf *c = safeconf_get(a->uuid);
        put(&b, ",\"ways\":[");
        for (int s = 0, k = 0; s < SAFECONF_WAYS; s++) {
            if (!a->way[s]) continue;
            json_quote(q, sizeof q, c->way[s].label);
            put(&b, "%s{\"id\":\"%d\",\"kind\":\"%s\",\"label\":%s,\"added\":%.0f}", k++ ? "," : "", s, kinds[a->way[s]], q, c->way[s].added);
        }
        put(&b, "]");
        if (o->what == SAFE_INFO)
            put(&b, ",\"size\":%llu,\"used\":%.0f,\"kept\":%s,\"closing\":{\"sleep\":%s,\"lock\":%s,\"idle\":%d}", (unsigned long long)a->len, o->used_bytes,
                c->kept ? "true" : "false", c->sleep ? "true" : "false", c->lock ? "true" : "false", c->idle);
    }
    if (o->what == SAFE_CREATE || o->what == SAFE_NEWRECOVERY) put(&b, ",\"recovery\":\"%s\"", a->recovery);
    if (a->left) put(&b, ",\"left\":\"%s\"", a->left);
    if (a->one) put(&b, ",\"one\":true");
    if (tells(o->what)) { quoted(&m, o->path); put(&b, ",\"path\":%s", m ? m : "\"\""); free(m); m = NULL; }
    if (o->what == SAFE_CREATE || o->what == SAFE_OPEN) {
        quoted(&m, o->mount);
        put(&b, ",\"mount\":%s,\"readOnly\":false", m ? m : "\"\"");
        free(m);
    }
    put(&b, "}");
    if (b.p && b.p[1] == ',') memmove(b.p + 1, b.p + 2, strlen(b.p + 2) + 1);
    return b.p;
}

/* ---- a new recovery key, until the person has written it down ----
 * It is in no other place, and the old one may have gone. The desktop's JavaScript goes with each change of style, and with each style that
 * fails: so the answer that has the key stays here, in locked memory and nowhere else, and each desktop that starts is told it again. It is
 * wiped when the sheet that shows it says that it is noted (safe_noted of its request), and when the session ends: what is left then is the safe's mark */
static struct { int id; char *json; size_t cap; SafeId sid; char uuid[40]; } unnoted[OPS_MAX];
static int tell_again;
static void key_keep(const Op *o, const char *json) {
    int i = 0;
    safeconf_unnoted(o->ans.uuid, o->path);
    while (i < OPS_MAX && unnoted[i].json) i++;
    size_t cap = strlen(json) + 1;
    char *p = i < OPS_MAX ? mmap(NULL, cap, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) : MAP_FAILED;
    if (p == MAP_FAILED) { fprintf(stderr, "safes: a new recovery key is only in the desktop's own memory\n"); return; }
    if (mlock(p, cap)) { /* the limit is reached: as with a request's (build) */ }
    madvise(p, cap, MADV_DONTDUMP);
    madvise(p, cap, MADV_DONTFORK);
    memcpy(p, json, cap);
    unnoted[i].id = o->id; unnoted[i].json = p; unnoted[i].cap = cap; unnoted[i].sid = o->sid;
    snprintf(unnoted[i].uuid, sizeof unnoted[i].uuid, "%s", o->ans.uuid);
}
static void key_wipe(int i) {
    explicit_bzero(unnoted[i].json, unnoted[i].cap);
    munmap(unnoted[i].json, unnoted[i].cap);
    unnoted[i].json = NULL;
}
static int keys_wipe(void) { int n = 0; for (int i = 0; i < OPS_MAX; i++) if (unnoted[i].json) { key_wipe(i); n++; } return n; }
/* the ones of the same file that were there before: they no longer open it. A copy of it is another file, and keeps its own */
static void keys_replaced(const SafeId *sid) { for (int i = 0; i < OPS_MAX; i++) if (unnoted[i].json && sid->ino && same(&unnoted[i].sid, sid)) key_wipe(i); }
static int key_waits(const char *uuid) { for (int i = 0; i < OPS_MAX; i++) if (unnoted[i].json && !strcmp(unnoted[i].uuid, uuid)) return 1; return 0; }
int safe_noted(int id) {
    for (int i = 0; id > 0 && i < OPS_MAX; i++) {
        if (!unnoted[i].json || unnoted[i].id != id) continue;
        char u[40];
        snprintf(u, sizeof u, "%s", unnoted[i].uuid);
        key_wipe(i);
        int busy = key_waits(u);
        for (int k = 0; k < OPS_MAX; k++) if (ops[k].used && !strcmp(ops[k].mark, u)) { busy = 1; ops[k].was = 0; }     /* another change is under way: it decides */
        if (!busy) safeconf_unnoted(u, "");
        return 1;
    }
    return 0;
}
/* the safes that are marked, and whose key isn't here. One whose file isn't there now (a stick) is told when it is opened */
static void tell_unnoted(const char *path) {
    char *q = NULL, *j = NULL;
    quoted(&q, path);
    if (q && asprintf(&j, "{\"path\":%s}", q) >= 0) { say(0, "unnoted", j); free(j); }
    free(q);
}
static void tell_marks(void) {
    const SafeConf *c;
    for (int i = 0; (c = safeconf_at(i)); i++) {
        int busy = 0;
        for (int k = 0; k < OPS_MAX; k++) busy |= ops[k].used && !strcmp(ops[k].mark, c->uuid);
        struct stat st;
        if (c->unnoted[0] == '/' && !busy && !key_waits(c->uuid) && !(safelist_remote && safelist_remote(c->unnoted)) && !stat(c->unnoted, &st)) tell_unnoted(c->unnoted);
    }
}
void safe_desktop_started(void) { if (say) { tell_again = 1; wake(); } }

static int close_for(Known *k, const char *why);
static void ask_uuid(Known *k, double now);
static int unknown_yet(const Known *k);
/* one whose choices can't be known (no uuid) closes: left open is what the person may have asked not to happen */
static int moment_closes(const char *uuid, const char *why) { const SafeConf *c = safeconf_get(uuid); return !uuid[0] || (!strcmp(why, "sleep") ? c->sleep : c->lock); }
enum { MUST_LOCK = 1, MUST_SLEEP = 2 };

/* ---- what is open, and the moments it has to close at: one place for both ----
 *
 *   a request     lord-vault → root is asked → root has answered → ended: done, an error, or an error with the safe open all the same (root's answer was lost)
 *   a moment      a lock or a sleep comes at any of them, once or both
 *
 * THE RULE: whatever root has open for this person is known here, and a moment is owed to it (Known.due) until it has closed or was tried and is in use. A moment that
 * comes while a request is opening one is the request's (Op.must) and becomes the safe's when it ends, however it ends. tests/safe_moments_test.c has the whole table. */

/* The kernel's list, against what is known: one that is open and that no request is at is taken in, and shown. uuid: of the safe with that id, when it is known */
static void adopt(const SafeId *id, const char *path, const char *uuid) {
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    for (int i = 0; i < n; i++) {
        Known *k = known_of(&l[i].id);
        const int its = id && same(id, &l[i].id);
        int at = 0;
        if (!l[i].mount[0] || !l[i].file[0] || (k && k->open)) continue;
        pthread_mutex_lock(&mu);
        for (int o = 0; o < OPS_MAX; o++) at |= ops[o].used && (ops[o].what == SAFE_OPEN || ops[o].what == SAFE_CREATE || ops[o].what == SAFE_CLOSE) && same(&ops[o].sid, &l[i].id);
        pthread_mutex_unlock(&mu);
        if (at || !(k = known_add(its && is_at(path, id) ? path : l[i].file, &l[i].id))) continue;
        k->open = 1; k->told = k->held = 0; k->io_at = k->look_at = 0;
        if (its && uuid[0]) snprintf(k->uuid, sizeof k->uuid, "%s", uuid);
        fprintf(stderr, "safes: one was found open\n");
        char *p = NULL, *m = NULL, *j = NULL;
        quoted(&p, k->path); quoted(&m, l[i].mount);
        if (p && m && asprintf(&j, "{\"path\":%s,\"mount\":%s}", p, m) >= 0) { say(0, "opened", j); free(j); }
        free(p); free(m);
        if (!k->uuid[0]) ask_uuid(k, now_ms());
        safewait_look();
    }
    free(l);
}

/* Each open one that is owed a moment closes, if that is what its choices say. One whose choices are being read waits for them (that request's end comes here); one
 * that couldn't be asked to close, because every place for a request is taken, is asked again (safe_timeout). How many it asked */
static int settle(void) {
    int n = 0;
    for (int i = 0; i < nknown; i++) {
        Known *k = &known[i];
        if (!k->open) k->due = 0;
        if (!k->due || unknown_yet(k)) continue;
        const char *why = (k->due & MUST_LOCK) && moment_closes(k->uuid, "lock") ? "lock" : (k->due & MUST_SLEEP) && moment_closes(k->uuid, "sleep") ? "sleep" : NULL;
        if (why && !close_for(k, why)) continue;
        k->due = 0;
        n += why != NULL;
    }
    return n;
}

static void ended(Op *o, const char *what, char *json) {
    int held = !strcmp(what, "held"), ok = !strcmp(what, "done");
    char *mine = NULL;
    const SafeId *id = o->what == SAFE_INFO && o->whose.ino ? &o->whose : &o->sid;
    if (ok && o->ans.ok) learn(o);
    Known *k = known_of(id);
    if (ok && (o->what == SAFE_OPEN || o->what == SAFE_CREATE)) {
        if (!k) k = known_add(o->path, &o->sid);
        if (k) { k->open = 1; k->told = k->held = 0; k->io_at = k->look_at = 0; }
        fprintf(stderr, "safes: one was opened\n");
        safewait_look();
    }
    if (o->what == SAFE_CLOSE) {
        int gone = o->why[0] && !strcmp(o->code, "missing");      /* it had closed already */
        for (int i = 0; i < nknown && (ok || held || gone); i++) {
            if (!known[i].open || !same(&known[i].id, &o->sid)) continue;
            k->open = 0;
            k->held = held;
        }
        safewait_look();
        if (ok) fprintf(stderr, "safes: one was closed%s%s\n", o->why[0] ? ": " : "", o->why);
        else if (held) fprintf(stderr, "safes: one was unmounted, but a program still holds it: its key stays until that program ends\n");
        if (o->why[0]) {
            if (ok) tell("closed", o->path, o->why, NULL);
            else if (!gone && (!k || !k->told)) { if (k) k->told = 1; tell("left", o->path, o->why, json); }
        }
    }
    if (ok && !o->silent) json = mine = done_json(o);
    if (o->what == SAFE_NEWRECOVERY) {
        mark_after(o, o->code);
        if (ok && (!o->ans.left || !strcmp(o->ans.left, "data"))) keys_replaced(&o->sid);
    }
    if (mine && o->ans.recovery[0]) key_keep(o, mine);
    if (!o->silent) say(o->id, held ? "error" : what, json);
    if (ok && !o->silent && o->what == SAFE_OPEN && o->ans.ok && safeconf_get(o->ans.uuid)->unnoted[0] && !key_waits(o->ans.uuid)) {
        safeconf_unnoted(o->ans.uuid, o->path);             /* (it may have been moved) */
        tell_unnoted(o->path);
    }
    if (mine) { explicit_bzero(mine, strlen(mine)); free(mine); }
    const SafeId sid = o->sid;
    const int must = o->must;
    char path[PATH_MAX], uuid[40] = "";
    snprintf(path, sizeof path, "%s", o->path);
    if (o->ans.ok) snprintf(uuid, sizeof uuid, "%s", o->ans.uuid);
    explicit_bzero((char *)o + offsetof(Op, ans), sizeof o->ans);
    pthread_mutex_lock(&mu);
    o->used = 0;
    pthread_mutex_unlock(&mu);
    adopt(&sid, path, uuid);
    if ((k = known_of(&sid)) && k->open) k->due |= must;
    settle();
}

int safe_fd(void) { return efd; }

void safe_dispatch(void) {
    uint64_t v;
    if (read(efd, &v, sizeof v) < 0) { /* nothing new: the queue says */ }
    if (tell_again) { tell_again = 0; for (int i = 0; i < OPS_MAX; i++) if (unnoted[i].json) say(unnoted[i].id, "done", unnoted[i].json); tell_marks(); }
    for (;;) {
        pthread_mutex_lock(&mu);
        Msg *m = mhead;
        if (m) { mhead = m->next; if (!mhead) mtail = NULL; }
        pthread_mutex_unlock(&mu);
        if (!m) return;
        Op *o = &ops[m->op];
        switch (m->type) {
        case M_SAY: if (!o->silent && o->used && o->id == m->id) say(m->id, m->what, m->text); break;
        case M_ADMIN: {
            int id = m->fd >= 0 ? admin_send_fd(m->what, m->text, strlen(m->text), m->fd) : admin_send(m->what, m->text, strlen(m->text));
            pthread_mutex_lock(&mu);
            o->admin = id;
            if (id <= 0) { snprintf(o->kind, sizeof o->kind, "ERR"); o->text[0] = 0; o->admin_done = 1; pthread_cond_broadcast(&cv); }
            pthread_mutex_unlock(&mu);
            break;
        }
        case M_END: ended(o, m->what, m->text); break;
        }
        if (m->text) { explicit_bzero(m->text, strlen(m->text)); free(m->text); }
        free(m);
    }
}

int safe_admin_reply(int id, const char *kind, const char *text) {
    if (id <= 0) return 0;
    if (safewait_reply(id, kind, text)) return 1;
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
        /* as it was asked for, while it is there; else where the kernel says it is */
        const Known *a = known_of(&l[i].id);
        const char *path = a && a->open && (!l[i].file[0] || is_at(a->path, &a->id)) ? a->path : l[i].file;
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
    /* the file that is there now; when there is none, the open one that was there */
    struct stat st;
    Known *k = NULL;
    if (!(safelist_remote && safelist_remote(path))) {
        if (!stat(path, &st)) { SafeId id = { major(st.st_dev), minor(st.st_dev), st.st_ino }; k = known_of(&id); }
        else k = open_at(path);
    }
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
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].what == SAFE_CLOSE && ops[i].why[0] && same(&ops[i].sid, &k->id)) return 1;
    SafeReq r = { .what = SAFE_CLOSE, .path = k->path };
    return begin(&r, why, 1, &k->id) > 0;
}

/* lord-vault is reading which one it is */
static int letting_go;                  /* for a sleep: what waited is asked to go on, and the sleep waits for it */
static int unknown_yet(const Known *k) {
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].what == SAFE_INFO && same(&ops[i].whose, &k->id)) return !k->uuid[0];
    return 0;
}
/* 10 s after it failed, then twice as long each time, up to 5 minutes */
static void ask_uuid(Known *k, double now) {
    k->ask_ms = k->ask_ms ? (k->ask_ms < 150000 ? k->ask_ms * 2 : 300000) : 10000;
    k->ask_at = now + k->ask_ms;
    SafeReq r = { .what = SAFE_INFO, .path = k->path };
    begin(&r, NULL, 1, &k->id);
}

/* What is on its way when it happens: a request that root doesn't have yet is stopped (a password being tried, a security key
 * waited for, ways being changed: nobody is there to go on with it); one that root is opening can't be, and is closed as soon as
 * it is open (settle). One that an earlier session left open and whose choices aren't known yet (lord-vault is reading its id) waits for
 * them. */
int safe_moment(const char *why) {
    const int sleep = !strcmp(why, "sleep"), bit = sleep ? MUST_SLEEP : MUST_LOCK;
    if (sleep) { safewait_let_go(0); letting_go = 1; }
    for (int i = 0; i < OPS_MAX; i++) {
        Op *o = &ops[i];
        if (!o->used || o->silent || o->what == SAFE_CLOSE || o->what == SAFE_INFO) continue;
        safe_cancel(o->id);
        if (o->what == SAFE_OPEN || o->what == SAFE_CREATE) o->must |= bit;
    }
    adopt(NULL, NULL, "");
    for (int i = 0; i < nknown; i++) if (known[i].open) { known[i].due |= bit; known[i].told = 0; }       /* each time it happens is told */
    return settle();
}

int safe_closing(void) {
    int n = 0;
    for (int i = 0; i < OPS_MAX; i++) n += ops[i].used && (ops[i].what == SAFE_CLOSE || ops[i].must);
    for (int i = 0; i < nknown; i++) n += known[i].open && known[i].due;
    return n + (letting_go && safewait_busy());
}

double safe_timeout(double now) {
    double best = -1;
#define SOONER(t) do { double t_ = (t) - now; if (t_ < 0) t_ = 0; if (best < 0 || t_ < best) best = t_; } while (0)
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].want) SOONER(ops[i].look_at);
    for (int i = 0; i < nknown; i++) {
        if (known[i].held) SOONER(now + GONE_MS);
        if (known[i].open && known[i].due && !unknown_yet(&known[i])) SOONER(now + 100);
        if (known[i].open && safeconf_get(known[i].uuid)->idle) SOONER(known[i].look_at);
        if (known[i].open && !known[i].uuid[0] && !unknown_yet(&known[i])) SOONER(known[i].ask_at);
    }
    double t = safewait_timeout(now);
    if (t >= 0) SOONER(now + t);
#undef SOONER
    return best;
}

void safe_tick(double now) {
    static double held_at;
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && ops[i].want && now >= ops[i].look_at) look_for_key(&ops[i], now);
    int look = now - held_at >= GONE_MS;
    int closing = 0;
    for (int i = 0; i < OPS_MAX; i++) closing |= ops[i].used && ops[i].what == SAFE_CLOSE;
    safewait_tick(now, closing);
    if (letting_go && !safewait_busy()) letting_go = 0;
    settle();
    for (int i = 0; i < nknown; i++) {
        Known *k = &known[i];
        if (k->held && look) {
            held_at = now;
            if (!safelist_find(&k->id, NULL)) { k->held = 0; fprintf(stderr, "safes: the one that was held is closed now\n"); tell("closed", k->path, "late", NULL); }
        }
        if (k->open && !k->uuid[0] && now >= k->ask_at && !unknown_yet(k)) ask_uuid(k, now);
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

/* ---- the disk below is about to fill (safewait.h) ---- */

static void wait_tell(const char *what, const SafeOpen *s, double left) {
    char *q = NULL, *j;
    const Known *k = known_of(&s->id);
    quoted(&q, k && k->open ? k->path : s->file);
    if (q && asprintf(&j, "{\"path\":%s,\"left\":%.0f}", q, left) >= 0) { say(0, what, j); free(j); }
    free(q);
}
/* the session is going to end: nothing waits any more, or its programs couldn't be ended */
void safe_ending(void) { if (say) safewait_let_go(1); }

/* ---- the session's start and end ---- */

int safe_start(void (*fn)(int id, const char *what, const char *json)) {
    if (say) return 0;
    if (!vc_available() || admin_fd() < 0) return -1;
    efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (efd < 0) return -1;
    safeconf_load(fsops_home());
    vc_set_safe_hook(on_vault);
    fsops_set_in_use(safelist_holds);
    fsops_set_waiting(safewait_is);
    safewait_start(wait_tell);
    safelist_remote = fsops_remote_path;
    say = fn;
    safelist_refresh();
    /* the ones an earlier session left open: when they close is asked of their headers, for their id */
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    for (int i = 0; i < n; i++) {
        Known *k = l[i].mount[0] && l[i].file[0] ? known_add(l[i].file, &l[i].id) : NULL;
        if (!k) continue;
        k->open = 1;
        ask_uuid(k, now_ms());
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
/* with root, or on the way there: from before its request is sent until its answer is in */
static int rooted(void) {
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < OPS_MAX; i++) n += ops[i].used && ops[i].rooted && !ops[i].admin_done;
    pthread_mutex_unlock(&mu);
    return n;
}
/* how a safe opens is being changed */
static int changing(void) { int n = 0; for (int i = 0; i < OPS_MAX; i++) n += ops[i].used && ops[i].what >= SAFE_ADD && ops[i].what <= SAFE_NEWRECOVERY; return n; }
static void nobody(int id, const char *what, const char *json) { (void)id; (void)what; (void)json; }

/* Sign-out. lord-server's loop is over: root's answers are read here. A plain unmount, and once more a moment later for a program that is
 * still ending. One that something still uses stays open for now: lord-sessiond, which sees this process end, closes it for certain
 * (remote/safesup.c); no request of this process can.
 * A change of how a safe opens is asked to stop: lord-vault does if it hasn't begun to write, and else ends it. It is waited for, because
 * lord-vault ends with this process; not for long, because a disk that doesn't answer would keep the session here (this process touches
 * no disk in the wait). One that is cut all the same leaves a safe that opens (vault/luks2.c) */
#define CHANGE_END_MS 5000
void safe_stop(void) {
    if (!say) return;
    say = nobody;
    double end = now_ms() + 15000, changes = now_ms() + CHANGE_END_MS;
    for (int i = 0; i < OPS_MAX; i++) if (ops[i].used && !ops[i].silent) safe_cancel(ops[i].id);
    safe_ending();
    int asked = 0, closed = admin_fd() < 0;                     /* closed: nothing more is waited for from root */
    double again = 0;
    while (now_ms() < end) {
        safe_dispatch();
        if (!closed && !stop_left && !rooted()) {                          /* (one that was opening is open, or isn't, by now) */
            SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
            int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
            int turn = now_ms() >= again;
            for (int i = 0; i < n && asked < 2 && turn; i++) {
                char arg[80];
                snprintf(arg, sizeof arg, "%u.%u.%llu", l[i].id.maj, l[i].id.min, (unsigned long long)l[i].id.ino);
                stop_id[i] = admin_send("safe-close", arg, strlen(arg));
                if (stop_id[i] > 0) stop_left++; else stop_id[i] = 0;
            }
            free(l);
            if (!n) closed = 1;                                 /* every one is */
            else if (turn) { if (asked++ >= 2) closed = 1; again = now_ms() + 1000; }
        }
        if (closed && !(changing() && now_ms() < changes)) break;
        struct pollfd p[2] = { { admin_fd(), POLLIN, 0 }, { efd, POLLIN, 0 } };
        poll(p, 2, 200);
        if (p[0].revents) admin_dispatch(stop_reply);
    }
    if (changing()) fprintf(stderr, "safes: a change of how one opens hadn't ended with the session\n");
    if (keys_wipe()) fprintf(stderr, "safes: a new recovery key was never written down: the next session says so\n");
    safelist_refresh();
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int left = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    free(l);
    if (stop_ok || left) fprintf(stderr, "safes: %d closed at the end of the session, %d still open (something uses them)\n", stop_ok, left);
}
