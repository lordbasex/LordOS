/* cloud_object.c — one object of one account, as a whole (cloud_object.h). */
#include "cloud_object.h"
#include "cloud_int.h"
#include "../doc/wire.h"
#include "../pkg/crypto.h"
#include "../sec/json.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LOOK_MS 20000
#define MOVE_MS 300000

static int id_ok(const char *id) { return id && id[0] == 'c' && strlen(id) == 9 && strspn(id + 1, "0123456789abcdef") == 8; }
int co_rel_ok(const char *rel) { return rel && rel[0] && strlen(rel) <= CLOUD_REL_MAX && cloud_rel_ok(rel); }

const char *co_why(const char *m) {
    static const char *const full[] = { "quota", "Quota", "nsufficient storage", "InsufficientStorage", "insufficient_space", "507", "no space left", "storage limit", NULL };
    static const char *const again[] = { "token expired", "oauth2: ", "couldn't fetch token", "interaction_required", NULL };
    if (!m || !m[0]) return "error";
    if (strstr(m, "object not found") || strstr(m, "directory not found")) return "gone";
    if (!strcmp(m, "not running") || !strcmp(m, "no answer")) return "network";
    /* asked too often is not a full account, although some say "quota" for both */
    if (strstr(m, "ateLimit") || strstr(m, "ate limit") || strstr(m, "ate Limit") || strstr(m, "429") || strstr(m, "Too Many Requests")) return "network";
    for (int i = 0; full[i]; i++) if (strstr(m, full[i])) return "full";
    for (int i = 0; again[i]; i++) if (strstr(m, again[i])) return "signin";
    const char *c = cloud_failure_code(m);
    if (c && (!strcmp(c, "cloud.signInAgain") || !strcmp(c, "cloud.authFailed"))) return "signin";
    return c && cloud_err_offline(c) ? "network" : "error";
}

static const char *stops(const Acc *a) {
    if (!a) return "removed";
    if (a->disabled || a->off_wait || cl_paused(a)) return "off";
    if (a->locked) return "locked";
    if (!cl_running || !a->configured) return "network";
    if (!strcmp(a->err, "cloud.signInAgain") || !strcmp(a->err, "cloud.authFailed")) return "signin";
    if (cloud_err_offline(a->err)) return "network";
    return "";                                               /* any other trouble is of its mount, which isn't used here */
}
void co_account(const char *id, char why[16]) {
    pthread_mutex_lock(&cl_mu);
    snprintf(why, 16, "%s", stops(id_ok(id) ? cl_find(id) : NULL));
    pthread_mutex_unlock(&cl_mu);
}
int co_id_of(const char *name, char id[16]) {
    pthread_mutex_lock(&cl_mu);
    const Acc *a = name && cloud_name_ok(name) ? cl_find_name(name) : NULL;
    if (a) snprintf(id, 16, "%s", a->id);
    pthread_mutex_unlock(&cl_mu);
    return a ? 0 : -1;
}
char *co_accounts_json(void) {
    static const char *const who[] = { "user", "apple_id", "email", NULL };
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "[");
    int n = 0;
    pthread_mutex_lock(&cl_mu);
    for (int i = 0; i < ACC_MAX; i++) {
        const Acc *a = &cl_acc[i];
        if (!a->used || a->new_acc || !a->k) continue;
        const char *ad = "";
        for (int w = 0; who[w] && !ad[0]; w++) for (int k = 0; k < a->p.n; k++) if (!strcmp(a->p.kv[k].key, who[w]) && a->p.kv[k].val) ad = a->p.kv[k].val;
        jb_raw(&b, n++ ? ",{\"id\":" : "{\"id\":"); jb_str(&b, a->id);
        jb_raw(&b, ",\"name\":"); jb_str(&b, a->name);
        jb_raw(&b, ",\"kind\":"); jb_str(&b, a->k->kind);
        jb_raw(&b, ",\"provider\":"); jb_str(&b, a->k->label);
        jb_raw(&b, ",\"address\":"); jb_str(&b, ad);
        jb_raw(&b, ",\"why\":"); jb_str(&b, stops(a));
        jb_raw(&b, "}");
    }
    pthread_mutex_unlock(&cl_mu);
    jb_raw(&b, "]");
    return b.oom ? (jb_free(&b), NULL) : b.p;
}

/* one call. rclone's error isn't kept in LordOS's log as for the rest: it has the object's name */
static int ask(int m, JBuf *b, JDoc *d, int ms, char why[16]) {
    RcConn c;
    JDoc own;
    char *out = NULL;
    size_t n = 0;
    if (!d) d = &own;
    d->root = NULL;
    d->mem = NULL;
    pthread_mutex_lock(&cl_mu);
    c = cl_rc;
    int run = cl_running;
    pthread_mutex_unlock(&cl_mu);
    int st = !run || b->oom ? -1 : rc_call(&c, m, b->p, &out, &n, ms);
    explicit_bzero(&c, sizeof c);
    jb_free(b);
    if (st < 0) { snprintf(why, 16, "network"); return -1; }
    if (json_parse(out, n, d, NULL, 0)) { d->root = NULL; d->mem = NULL; }
    if (st != 200) snprintf(why, 16, "%s", co_why(d->root ? json_str(d->root, "error") : NULL));
    free(out);
    if ((st != 200 || d == &own) && d->root) json_free(d);
    if (st != 200) d->root = NULL;
    return st == 200 ? 0 : -1;
}

/* what the account says of one path: 1 there is one, with it in d (d.root's "item"); 0 there isn't, as it says; -1 */
static int item(const char *id, const char *rel, JDoc *d, const JVal **it, char why[16]) {
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"fs\":\"%s:\",\"remote\":", id);
    jb_str(&b, rel);
    jb_raw(&b, ",\"opt\":{\"showHash\":true}}");
    int r = ask(RCM_STAT, &b, d, LOOK_MS, why);
    if (r && strcmp(why, "gone")) return -1;
    *it = !r && d->root ? json_get(d->root, "item") : NULL;
    why[0] = 0;
    if (*it && (*it)->type == J_OBJ) return 1;
    if (!r && d->root) json_free(d);
    d->root = NULL;
    return 0;
}
static void list_body(JBuf *b, const char *id, const char *folder) {
    jb_init(b);
    jb_printf(b, "{\"fs\":\"%s:\",\"remote\":", id);
    jb_str(b, folder);
    jb_raw(b, ",\"opt\":{\"noModTime\":true,\"noMimeType\":true}}");
}
int co_names(const char *id, const char *folder, void (*one)(void *, const char *), void *u, char why[16]) {
    co_account(id, why);
    if (why[0]) return -1;
    if (!folder || strlen(folder) > CLOUD_REL_MAX || !cloud_rel_ok(folder)) { snprintf(why, 16, "error"); return -1; }
    JBuf b;
    JDoc d;
    if (folder[0]) {                                         /* rclone writes the name of a folder that isn't there in its log when it is listed, and not when it is asked for */
        const JVal *it;
        int r = item(id, folder, &d, &it, why);
        if (r <= 0) { if (!r) snprintf(why, 16, "gone"); return -1; }
        json_free(&d);
    }
    list_body(&b, id, folder);
    if (ask(RCM_LIST, &b, &d, LOOK_MS, why)) return -1;
    const JVal *l = d.root ? json_get(d.root, "list") : NULL;
    if (!l) { if (d.root) json_free(&d); snprintf(why, 16, "error"); return -1; }
    for (const JVal *x = l->type == J_ARR ? l->kid : NULL; x; x = x->next) {
        const char *nm = json_str(x, "Name");
        if (nm && !json_bool(x, "IsDir", 0)) one(u, nm);
    }
    json_free(&d);
    return 0;
}

/* whether that folder holds that name: 1, 0, -1 it can't be known. A folder that isn't there doesn't: known when the one it is in was listed */
typedef struct { const char *name; int hit; } Find;
static void find_one(void *u, const char *name) { Find *f = u; f->hit |= !strcmp(f->name, name); }
static int listed(const char *id, const char *rel, char why[16]) {
    char dir[CLOUD_REL_MAX + 1], name[CLOUD_REL_MAX + 1];
    snprintf(dir, sizeof dir, "%s", rel);
    char *s = strrchr(dir, '/');
    snprintf(name, sizeof name, "%s", s ? s + 1 : rel);
    Find f = { name, 0 };
    if (s) *s = 0; else dir[0] = 0;
    for (;;) {
        if (!co_names(id, dir, find_one, &f, why)) return f.hit;
        if (strcmp(why, "gone") || !dir[0]) return -1;
        s = strrchr(dir, '/');
        if (s) *s = 0; else dir[0] = 0;
        f.name = "";                                         /* the folder isn't there: enough that one above it answers */
    }
}

int co_look(const char *id, const char *rel, CoStat *s, char why[16]) {
    memset(s, 0, sizeof *s);
    s->there = -1;
    co_account(id, why);
    if (why[0]) return -1;
    if (!co_rel_ok(rel)) { snprintf(why, 16, "error"); return -1; }
    JDoc d;
    const JVal *it;
    int r = item(id, rel, &d, &it, why);
    if (r < 0) return -1;
    if (r) {
        const char *w = json_str(it, "ModTime");
        const JVal *h = json_get(it, "Hashes");
        size_t o = 0;
        int dir = json_bool(it, "IsDir", 0);
        s->size = (long long)json_num(it, "Size", -1);
        snprintf(s->when, sizeof s->when, "%s", w ? w : "");
        for (const JVal *x = h && h->type == J_OBJ ? h->kid : NULL; x; x = x->next) if (x->type == J_STR && x->str[0] && x->key) {
            int k = snprintf(s->hash + o, sizeof s->hash - o, "%s=%s;", x->key, x->str);
            if (k < 0 || (size_t)k >= sizeof s->hash - o) { s->hash[o] = 0; break; }
            o += (size_t)k;
        }
        json_free(&d);
        if (dir || s->size < 0) { snprintf(why, 16, "error"); return -1; }      /* a folder with that name */
        s->there = 1;
        why[0] = 0;
        return 0;
    }
    int l = listed(id, rel, why);
    if (l < 0) return -1;
    if (l) { snprintf(why, 16, "network"); return -1; }      /* it says no and yes: asked again later */
    s->there = 0;
    why[0] = 0;
    return 0;
}
int co_same(const CoStat *a, const CoStat *b) {
    if (a->there != 1 || b->there != 1 || a->size != b->size || strcmp(a->when, b->when) || strcmp(a->hash, b->hash)) return 0;
    return a->hash[0] || a->when[0];
}

static void copy_body(JBuf *b, const char *from, const char *fr, const char *to, const char *tr) {
    jb_init(b);
    jb_raw(b, "{\"srcFs\":"); jb_str(b, from);
    jb_raw(b, ",\"srcRemote\":"); jb_str(b, fr);
    jb_raw(b, ",\"dstFs\":"); jb_str(b, to);
    jb_raw(b, ",\"dstRemote\":"); jb_str(b, tr);
    jb_raw(b, ",\"_config\":{\"IgnoreTimes\":true}}");       /* always sent: never "it has the same size and date, so it is the same" */
}
static int (*folder_fn)(const char *, char *, size_t);
void co_set_folder(int (*fn)(const char *vault, char *out, size_t n)) { folder_fn = fn; }
static const char *const files[] = { "out.kdbx", "in.kdbx", "back.kdbx" };
#define PART(w, o) snprintf(o, 32, "%s.part", files[w])

/* the vault's folder, open, and its path for rclone, which is the same one: nobody but this account's own programs that aren't isolated can write in it */
static int folder(const char *vault, char *dir, size_t n) {
    struct stat a, b;
    if (!folder_fn || folder_fn(vault, dir, n) || dir[0] != '/') return -1;
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d >= 0 && (fstat(d, &a) || lstat(dir, &b) || a.st_ino != b.st_ino || a.st_dev != b.st_dev || a.st_uid != getuid() || (a.st_mode & 077))) { close(d); return -1; }
    return d;
}
static int plain_file(int fd, long long max, struct stat *st) { return !fstat(fd, st) && S_ISREG(st->st_mode) && st->st_nlink == 1 && st->st_size <= max ? 0 : -1; }
/* fd's bytes, and to `to` if it isn't -1: exactly the size it had. 0 */
static int through(int fd, int to, long long size, uint8_t sha[32]) {
    Sha256 h;
    char b[65536];
    long long at = 0;
    sha256_init(&h);
    for (ssize_t r; (r = pread(fd, b, sizeof b, at)) != 0; at += r) {
        if (r < 0 && errno == EINTR) { r = 0; continue; }
        if (r < 0 || at + r > size) return -1;
        sha256_update(&h, b, (size_t)r);
        for (ssize_t w = 0, k; to >= 0 && w < r; w += k) if ((k = write(to, b + w, (size_t)(r - w))) < 0) { if (errno != EINTR) return -1; k = 0; }
    }
    sha256_final(&h, sha);
    return at == size ? 0 : -1;
}
int co_put(const char *vault, int from, long long max, uint8_t sha[32]) {
    char dir[PATH_MAX], tmp[32];
    struct stat st;
    int d = from < 0 || plain_file(from, max, &st) ? -1 : folder(vault, dir, sizeof dir), r = -1;
    if (d < 0) return -1;
    PART(CO_OUT, tmp);
    unlinkat(d, tmp, 0);
    int f = openat(d, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (f >= 0) { r = through(from, f, st.st_size, sha) || fsync(f) ? -1 : 0; close(f); }
    if (!r) r = renameat(d, tmp, d, files[CO_OUT]);
    if (r) unlinkat(d, tmp, 0);
    close(d);
    return r;
}
int co_open(const char *vault, int which, long long max, uint8_t sha[32]) {
    char dir[PATH_MAX];
    struct stat st;
    int d = which < CO_OUT || which > CO_BACK ? -1 : folder(vault, dir, sizeof dir);
    if (d < 0) return -1;
    int f = openat(d, files[which], O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    close(d);
    if (f >= 0 && (plain_file(f, max, &st) || through(f, -1, st.st_size, sha))) { close(f); f = -1; }
    return f;
}
void co_drop(const char *vault, int which) {
    char dir[PATH_MAX], tmp[32];
    int d = folder(vault, dir, sizeof dir);
    for (int i = 0; d >= 0 && i <= CO_BACK; i++) if (which < 0 || i == which) { unlinkat(d, files[i], 0); PART(i, tmp); unlinkat(d, tmp, 0); }
    if (d >= 0) close(d);
}
int co_bring(const char *id, const char *rel, const char *vault, int which, long long max, char why[16]) {
    CoStat s;
    if (co_look(id, rel, &s, why)) return -1;
    if (!s.there) { snprintf(why, 16, "gone"); return -1; }
    if (s.size > max) { snprintf(why, 16, "big"); return -1; }
    char dir[PATH_MAX], fs[20], tmp[32];
    int d = which == CO_IN || which == CO_BACK ? folder(vault, dir, sizeof dir) : -1;
    if (d < 0) { snprintf(why, 16, "error"); return -1; }
    snprintf(fs, sizeof fs, "%s:", id);
    PART(which, tmp);
    unlinkat(d, tmp, 0);
    JBuf b;
    copy_body(&b, fs, rel, dir, tmp);
    int r = ask(RCM_COPYFILE, &b, NULL, MOVE_MS, why);
    struct stat st;
    int f = r ? -1 : openat(d, tmp, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (!r && (f < 0 || plain_file(f, max, &st) || fchmod(f, 0600) || fsync(f) || renameat(d, tmp, d, files[which]))) { r = -1; snprintf(why, 16, "error"); }
    if (f >= 0) close(f);
    if (r) unlinkat(d, tmp, 0);
    fsync(d);
    close(d);
    return r;
}
int co_send(const char *id, const char *vault, const char *rel, char why[16]) {
    char dir[PATH_MAX], fs[20];
    struct stat st;
    co_account(id, why);
    if (why[0]) return -1;
    int d = co_rel_ok(rel) ? folder(vault, dir, sizeof dir) : -1;
    int f = d >= 0 ? openat(d, files[CO_OUT], O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK) : -1, bad = f < 0 || plain_file(f, 1LL << 40, &st);
    if (f >= 0) close(f);
    if (d >= 0) close(d);
    if (bad) { snprintf(why, 16, "error"); return -1; }
    snprintf(fs, sizeof fs, "%s:", id);
    JBuf b;
    copy_body(&b, dir, files[CO_OUT], fs, rel);
    return ask(RCM_COPYFILE, &b, NULL, MOVE_MS, why);
}
