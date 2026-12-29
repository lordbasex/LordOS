/* bkfiles.c — the key set's files (see bkfiles.h). */
#include "bkfiles.h"
#include "../pkg/crypto.h"
#include "../sec/json.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "bkgate.h"

#define KNOWN_MAX (256u << 10)

#ifdef BKF_TEST
int (*bkf_step)(const char *what);
#define STEP(what) do { int e_ = bkf_step ? bkf_step(what) : 0; if (e_) { errno = e_; return -1; } } while (0)
#else
#define STEP(what) do { } while (0)
#endif

void bkf_free(BkfSet *s) { free(s->text); memset(s, 0, sizeof *s); }
void bkf_hex(const uint8_t set[16], char out[33]) { for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", set[i]); }
static int unhex(const char *s, uint8_t *out, size_t n) {
    if (!s || strlen(s) != 2 * n) return -1;
    for (size_t i = 0; i < 2 * n; i++) {
        int v = s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : s[i] >= 'a' && s[i] <= 'f' ? s[i] - 'a' + 10 : -1;
        if (v < 0) return -1;
        out[i / 2] = (uint8_t)(i & 1 ? out[i / 2] | v : v << 4);
    }
    return 0;
}
int bkf_unhex(const char *s, uint8_t set[16]) { return unhex(s, set, 16); }
/* base64 of 32 bytes, as lord-vault writes it */
static int b64_32(const char *s, uint8_t out[32]) {
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!s || strlen(s) != 44 || s[43] != '=') return -1;
    uint32_t v = 0;
    size_t o = 0;
    for (int i = 0; i < 43; i++) {
        const char *p = strchr(abc, s[i]);
        if (!p || !*p) return -1;
        v = v << 6 | (uint32_t)(p - abc);
        if (i % 4 == 3) { out[o++] = (uint8_t)(v >> 16); out[o++] = (uint8_t)(v >> 8); out[o++] = (uint8_t)v; v = 0; }
    }
    if (v & 3) return -1;
    out[o++] = (uint8_t)(v >> 10); out[o++] = (uint8_t)(v >> 2);
    return 0;
}

int bkf_peek(const char *text, size_t len, BkfSet *s) {
    static const char *const kinds[] = { "", "password", "key", "both", "recovery" };
    JDoc d;
    memset(s, 0, sizeof *s);
    if (!len || len > BKF_MAX || json_parse(text, len, &d, NULL, 0)) return -1;
    double v = json_num(d.root, "lordosBackupKeys", 0), n = json_num(d.root, "n", 0);
    int r = v == 1 && n >= 1 && n <= 0x7fffffff && n == (double)(uint32_t)n && !unhex(json_str(d.root, "set"), s->set, 16) && !b64_32(json_str(d.root, "public"), s->pub) && json_str(d.root, "sealed") ? 0 : -1;
    const JVal *a = json_get(d.root, "ways");
    for (a = !r && a && a->type == J_ARR ? a->kid : NULL; a; a = a->next) {
        const char *k = json_str(a, "kind");
        int kind = 0;
        for (int i = 1; k && i < 5; i++) if (!strcmp(k, kinds[i])) kind = i;
        if (!kind || s->nw == BKF_WAYS || (kind != BKF_RECOVERY && s->mode && s->mode != kind)) { r = -1; break; }
        if (kind != BKF_RECOVERY) s->mode = kind;
        BkfWay *w = &s->w[s->nw++];
        const char *cred = json_str(a, "credential");
        uint8_t h[32];
        *w = (BkfWay){ .kind = kind, .pin = json_bool(a, "pin", 0) };
        if (cred && (kind == BKF_KEY || kind == BKF_BOTH)) { sha256(cred, strlen(cred), h); bkf_hex(h, w->id); }
    }
    json_free(&d);
    if (!r && s->nw && (s->text = malloc(len + 1))) {
        memcpy(s->text, text, len);
        s->text[len] = 0;
        s->len = len;
        s->n = (uint32_t)n;
        sha256(text, len, s->sha);
        return 0;
    }
    memset(s, 0, sizeof *s);
    return -1;
}

/* a whole file, new memory with a 0 after it; NULL: errno */
static char *whole(int dir, const char *name, size_t max, size_t *n) {
    *n = 0;
#ifdef BKF_TEST
    if (bkf_step && (errno = bkf_step("read"))) return NULL;
#endif
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    struct stat st;
    char *b = NULL;
    if (fd < 0) return NULL;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (uint64_t)st.st_size > max) errno = EINVAL;
    else if ((b = malloc((size_t)st.st_size + 1))) {
        ssize_t r = 1;
        while (*n < (size_t)st.st_size && (r = read(fd, b + *n, (size_t)st.st_size - *n)) != 0) { if (r < 0) { if (errno == EINTR) continue; break; } *n += (size_t)r; }
        if (r < 0 || *n != (size_t)st.st_size) { int e = r < 0 ? errno : EIO; free(b); b = NULL; errno = e; }
        else b[*n] = 0;
    }
    int e = errno;
    close(fd);
    errno = e;
    return b;
}
/* why whole() gave nothing: it isn't there, it can't be one of these files whatever is read of it, or it couldn't be read now, which says nothing of what it has */
enum { NOT_THERE = 1, DAMAGED, UNREAD };
static int why_not(int e) { return e == ENOENT ? NOT_THERE : e == EINVAL || e == ELOOP ? DAMAGED : UNREAD; }
/* the same from the disk itself, not from the computer's memory of it */
static int is_there(int dir, const char *name, const void *p, size_t n) {
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd >= 0) { posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); close(fd); }
    size_t k;
    char *b = whole(dir, name, n, &k);
    int r = b && k == n && !memcmp(b, p, n);
    if (b) explicit_bzero(b, k);
    free(b);
    if (!r) errno = EIO;
    return r;
}
static int drop(int dir, const char *name) { STEP("unlink"); return unlinkat(dir, name, 0) && errno != ENOENT ? -1 : 0; }
static int flush(int fd) {
    STEP("fsync");
    return fsync(fd) && errno != EINVAL && errno != ENOTSUP ? -1 : 0;
}
/* a file with all of p, on the disk, and only then with its name. over: in the place of the one there is; else a name that is taken is EEXIST */
static int file_put(int dir, const char *name, const void *p, size_t n, int over) {
    char tmp[64];
    snprintf(tmp, sizeof tmp, ".part-%s", name);
    if (drop(dir, tmp)) return -1;
    STEP("create");
    int fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600), r = fd < 0 ? -1 : 0;
#ifdef BKF_TEST
    if (!r && bkf_step && (errno = bkf_step("write"))) r = -1;
#endif
    for (size_t o = 0; !r && o < n;) {
        ssize_t w = write(fd, (const char *)p + o, n - o);
        if (w < 0) { if (errno != EINTR) r = -1; } else o += (size_t)w;
    }
    if (!r) r = flush(fd);
    if (fd >= 0 && close(fd)) r = -1;
    if (!r) {
#ifdef BKF_TEST
        if (bkf_step && (errno = bkf_step("rename"))) r = -1; else
#endif
        r = renameat2(dir, tmp, dir, name, over ? 0 : RENAME_NOREPLACE);
        if (r && errno == EINVAL && !over) {            /* a file system without it (exFAT): asked first. Nobody else writes here: whoever calls has the lock */
            struct stat st;
            r = !fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) ? (errno = EEXIST, -1) : errno == ENOENT ? renameat(dir, tmp, dir, name) : -1;
        }
    }
    int e = errno;
    if (r) { unlinkat(dir, tmp, 0); errno = e; return -1; }
    if (flush(dir)) return -1;
    return is_there(dir, name, p, n) ? 0 : -1;
}

/* keys-<n>.json, or keys-<n>-<8 of its hash>.json: the name was taken by another one */
static int keys_name(const char *s, uint32_t *n) {
    char want[40];
    unsigned long v;
    unsigned h;
    int at = 0;
    if (strncmp(s, "keys-", 5) || s[5] < '1' || s[5] > '9') return -1;
    v = strtoul(s + 5, NULL, 10);
    if (v > 0x7fffffff) return -1;
    *n = (uint32_t)v;
    snprintf(want, sizeof want, "keys-%lu.json", v);
    if (!strcmp(s, want)) return 0;
    if (sscanf(s, "keys-%*u-%8x.json%n", &h, &at) != 1) return -1;
    snprintf(want, sizeof want, "keys-%lu-%08x.json", v, h);
    return strcmp(s, want) ? -1 : 0;
}
static int newest(const void *a, const void *b) { const BkfSet *x = a, *y = b; return x->n < y->n ? 1 : x->n > y->n ? -1 : strcmp(x->name, y->name); }
/* unread: how many of those names couldn't be read, which isn't the same as being damaged */
static int list_them(int dir, BkfSet *out, int max, int *unread) {
    int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC), n = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return -1; }
    for (struct dirent *e; (e = readdir(d));) {
        uint32_t num;
        size_t len;
        if (keys_name(e->d_name, &num)) continue;
        char *t = whole(dir, e->d_name, BKF_MAX, &len);
        BkfSet s;
        if (!t && why_not(errno) == UNREAD) ++*unread;
        if (t && !bkf_peek(t, len, &s)) {
            /* its number is the one it says inside, which is under its seal */
            if (s.n != num) bkf_free(&s);
            else {
                snprintf(s.name, sizeof s.name, "%.31s", e->d_name);
                if (n < max) out[n++] = s;
                else {                                              /* more than anybody makes: the highest ones */
                    int low = 0;
                    for (int i = 1; i < n; i++) if (out[i].n < out[low].n) low = i;
                    if (out[low].n < s.n) { bkf_free(&out[low]); out[low] = s; } else bkf_free(&s);
                }
            }
        }
        free(t);
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof *out, newest);
    return n;
}
int bkf_list(int dir, BkfSet *out, int max) { int un = 0; return list_them(dir, out, max, &un); }

/* what a cut left of writing one: it may have a way that a later number no longer has. (Whoever calls has the lock: nobody is writing it.) 0 */
static int parts_drop(int dir) {
    int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC), r = 0;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    if (!d) { if (fd >= 0) close(fd); return -1; }
    for (struct dirent *e; !r && (e = readdir(d));) { uint32_t n; if (!strncmp(e->d_name, ".part-", 6) && !keys_name(e->d_name + 6, &n)) r = drop(dir, e->d_name); }
    int e = errno;
    closedir(d);
    errno = e;
    return r;
}

int bkf_put(int dir, const BkfSet *s, BkfKnows knows, void *ud, int *others) {
    BkfSet *v = calloc(BKF_FILES, sizeof *v);
    int n = v ? bkf_list(dir, v, BKF_FILES) : -1, r = n < 0 ? -1 : 0, here = -1, theirs = 0, later = 0, e;
    char name[32];
    for (int i = 0; i < n; i++) {
        if (memcmp(v[i].set, s->set, 16)) r = -2;
        else if (!memcmp(v[i].sha, s->sha, 32)) { if (here < 0) here = i; }
        else if (!knows(ud, v[i].sha)) { theirs++; later |= v[i].n >= s->n; }
    }
    if (!r && here < 0) {
        snprintf(name, sizeof name, "keys-%u.json", s->n);
        if ((r = file_put(dir, name, s->text, s->len, 0)) && errno == EEXIST) {     /* another computer's of the same number, or one that isn't whole: neither is written over */
            snprintf(name, sizeof name, "keys-%u-%02x%02x%02x%02x.json", s->n, s->sha[0], s->sha[1], s->sha[2], s->sha[3]);
            r = file_put(dir, name, s->text, s->len, 0);
        }
    }
    /* it is there: what this computer had before can go. (If one can't be deleted, its old way still opens it: that isn't done) */
    for (int i = 0; !r && i < n; i++) if (i != here && !memcmp(v[i].set, s->set, 16) && (!memcmp(v[i].sha, s->sha, 32) || knows(ud, v[i].sha))) r = drop(dir, v[i].name);
    if (!r && n > (here >= 0) + theirs) r = flush(dir);
    if (!r) r = parts_drop(dir);
    e = errno;
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    free(v);
    if (others) *others = theirs;
    errno = e;
    return !r && later ? BKF_LATER : r;
}

/* ---- this computer's copy ---- */

void bkf_mine_free(BkfMine *m) {
    bkf_free(&m->s);
    free(m->had);
    explicit_bzero(m, sizeof *m);
}
int bkf_had(void *mine, const uint8_t sha[32]) {
    const BkfMine *m = mine;
    for (int i = 0; i < m->nhad; i++) if (!memcmp(m->had[i], sha, 32)) return 1;
    return !memcmp(m->s.sha, sha, 32);
}
static int had_more(BkfMine *m, const uint8_t sha[32]) {
    for (int i = 0; i < m->nhad; i++) if (!memcmp(m->had[i], sha, 32)) return 0;
    if (m->nhad == BKF_HAD) memmove(m->had[0], m->had[1], 32 * (size_t)--m->nhad);
    uint8_t (*p)[32] = realloc(m->had, 32 * (size_t)(m->nhad + 1));
    if (!p) return -1;
    m->had = p;
    memcpy(m->had[m->nhad++], sha, 32);
    return 0;
}
int bkf_apart(const BkfMine *m, const uint8_t sha[32]) { for (int i = 0; i < m->napart; i++) if (!memcmp(m->apart[i], sha, 32)) return 1; return 0; }
static void hex32(const uint8_t *p, char out[65]) { for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", p[i]); }

/* What can still be told of one that is damaged: the files this computer had, each a hash between quotes. (Of its signers and names, what the key file has inside,
 * sealed, is worth more.) 0; -1 no memory */
static int had_of(const char *t, size_t n, BkfMine *m) {
    static const char mark[] = "\"had\":[";
    const char *p = memmem(t, n, mark, sizeof mark - 1), *e = t + n;
    uint8_t h[32];
    char hex[65];
    for (p = p ? p + sizeof mark - 1 : e; e - p >= 66; p++) {
        if (*p != '"' || p[65] != '"') continue;
        memcpy(hex, p + 1, 64);
        hex[64] = 0;
        if (unhex(hex, h, 32)) continue;
        if (had_more(m, h)) return -1;
        p += 65;
    }
    return 0;
}
static int known_parse(const char *t, size_t n, BkfMine *m, uint8_t of[32]) {
    char why[80] = "";
    JDoc d;
    int r = json_parse(t, n, &d, why, sizeof why);
    if (r) return strstr(why, "out of memory") ? UNREAD : DAMAGED;
    r = json_num(d.root, "v", 0) == 1 && !unhex(json_str(d.root, "of"), of, 32) ? 0 : DAMAGED;
    m->partial = json_bool(d.root, "partial", 0);
    m->made = (long long)json_num(d.root, "made", 0);
    const JVal *a = json_get(d.root, "signers");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->nsigners < BKF_SIGNERS; a = a->next) {
        BkfSigner *s = &m->signer[m->nsigners];
        if (unhex(json_str(a, "key"), s->pub, 32)) { r = DAMAGED; break; }
        const char *q = json_str(a, "name");
        snprintf(s->name, sizeof s->name, "%s", q ? q : "");
        s->added = (long long)json_num(a, "added", 0);
        m->nsigners++;
    }
    a = json_get(d.root, "ways");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->nnames < BKF_WAYS; a = a->next) {
        const char *q = json_str(a, "name");
        snprintf(m->name[m->nnames].name, BKF_NAME, "%s", q ? q : "");
        m->name[m->nnames++].added = (long long)json_num(a, "added", 0);
    }
    a = json_get(d.root, "gone");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->ngone < BKF_WAYS; a = a->next) if (a->type == J_STR) snprintf(m->gone[m->ngone++], BKF_NAME, "%s", a->str);
    a = json_get(d.root, "apart");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->napart < BKF_APART; a = a->next) if (a->type == J_STR && !unhex(a->str, m->apart[m->napart], 32)) m->napart++;
    a = json_get(d.root, "had");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && !r; a = a->next) {
        uint8_t h[32];
        if (a->type != J_STR || unhex(a->str, h, 32)) r = DAMAGED;
        else if (had_more(m, h)) r = UNREAD;
    }
    for (size_t i = 0; !r && i < 2; i++) { a = json_get(d.root, i ? "had" : "signers"); if (!a || a->type != J_ARR) r = DAMAGED; }
    json_free(&d);
    return r;
}
/* 0, or why not. DAMAGED: m has what could be told of it, and nothing else */
static int known_read(int dir, BkfMine *m, uint8_t of[32]) {
    size_t n;
    char *t = whole(dir, "known.json", KNOWN_MAX, &n);
    memset(of, 0, 32);
    if (!t) return why_not(errno);
    int r = known_parse(t, n, m, of);
    if (r) {
        bkf_mine_free(m);
        memset(of, 0, 32);
        if (r == DAMAGED && had_of(t, n, m)) { bkf_mine_free(m); r = UNREAD; }
    }
    free(t);
    return r;
}
/* The damaged one stays beside, as it is, under a name of its own: known.json.damaged, or with -2, -3... It keeps the name that it had too, until a right one takes
 * its place: a cut in between loses nothing. 0 */
static int known_keep(int dir) {
    struct stat was, st;
    char to[40];
    if (fstatat(dir, "known.json", &was, AT_SYMLINK_NOFOLLOW)) return -1;
    for (int i = 1; i < 100; i++) {
        snprintf(to, sizeof to, i > 1 ? "known.json.damaged-%d" : "known.json.damaged", i);
        STEP("keep");
        if (!linkat(dir, "known.json", dir, to, 0)) return flush(dir);
        if (errno == EEXIST) { if (!fstatat(dir, to, &st, AT_SYMLINK_NOFOLLOW) && st.st_dev == was.st_dev && st.st_ino == was.st_ino) return 0; continue; }
        if (!renameat2(dir, "known.json", dir, to, RENAME_NOREPLACE)) return flush(dir);        /* (a disk without links, or something that isn't a file) */
        if (errno != EEXIST) return -1;
    }
    return -1;
}
static int known_write(int dir, const BkfMine *m) {
    size_t cap = 512 + (size_t)(BKF_SIGNERS + BKF_WAYS * 2) * (BKF_NAME * 6 + 160) + (size_t)(m->nhad + m->napart) * 70, o = 0;
    char *t = malloc(cap), h[65], q[BKF_NAME * 6 + 8];
    if (!t) return -1;
#define ADD(...) (o += (size_t)snprintf(t + o, cap - o, __VA_ARGS__))
    hex32(m->s.sha, h);
    ADD("{\"v\":1,\"of\":\"%s\",\"made\":%lld,%s\n\"signers\":[", h, m->made, m->partial ? "\"partial\":true," : "");
    for (int i = 0; i < m->nsigners; i++) { hex32(m->signer[i].pub, h); json_quote(q, sizeof q, m->signer[i].name); ADD("%s\n{\"key\":\"%s\",\"name\":%s,\"added\":%lld}", i ? "," : "", h, q, m->signer[i].added); }
    ADD("],\n\"ways\":[");
    for (int i = 0; i < m->nnames; i++) { json_quote(q, sizeof q, m->name[i].name); ADD("%s\n{\"name\":%s,\"added\":%lld}", i ? "," : "", q, m->name[i].added); }
    if (m->ngone) ADD("],\n\"gone\":[");
    for (int i = 0; i < m->ngone; i++) { json_quote(q, sizeof q, m->gone[i]); ADD("%s%s", i ? "," : "", q); }
    if (m->napart) ADD("],\n\"apart\":[");
    for (int i = 0; i < m->napart; i++) { hex32(m->apart[i], h); ADD("%s\"%s\"", i ? "," : "", h); }
    ADD("],\n\"had\":[");
    for (int i = 0; i < m->nhad; i++) { hex32(m->had[i], h); ADD("%s\n\"%s\"", i ? "," : "", h); }
    ADD("]}\n");
#undef ADD
    int r = file_put(dir, "known.json", t, o, 1);
    free(t);
    return r;
}

/* the lower ones are what there was before, and known.json says so before they go */
static int tidy(int dir, BkfMine *m, const BkfSet *v, int n, int write) {
    for (int i = 0; i < n; i++) if (memcmp(v[i].sha, m->s.sha, 32)) { int was = m->nhad; if (had_more(m, v[i].sha)) return -1; write |= m->nhad != was; }
    if (write && known_write(dir, m)) return -1;
    int gone = 0;
    for (int i = 0; i < n; i++) if (memcmp(v[i].sha, m->s.sha, 32)) { if (drop(dir, v[i].name)) return -1; gone++; }
    return gone ? flush(dir) : 0;
}

int bkf_mine_load(int top, const char *hex, BkfMine *m) {
    uint8_t set[16], of[32];
    BkfSet *v = NULL;
    memset(m, 0, sizeof *m);
    if (unhex(hex, set, 16)) return -1;
    int dir = openat(top, hex, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), n = 0, r = -1, un = 0, no = 0, keep = 0;
    size_t len;
    if (dir < 0) return why_not(errno) == UNREAD ? BKF_UNREAD : -1;
    char *seed = whole(dir, "sign", 32, &len);
    if (!seed && why_not(errno) == UNREAD) un = 1;
    /* what can't be read now may be right: nothing is concluded, and nothing is written, until it can */
    if (seed && len == 32) {
        if (!(v = calloc(BKF_FILES, sizeof *v)) || (n = list_them(dir, v, BKF_FILES, &un)) < 0) { un = 1; n = 0; }
        if (!un && n && !memcmp(v[0].set, set, 16) && (no = known_read(dir, m, of)) == UNREAD) un = 1;
    }
    if (un) r = BKF_UNREAD;
    else if (n && !memcmp(v[0].set, set, 16)) {
        /* Damaged, or lost: a set has its known.json before its first file, so it was there. Who may sign and the names are in the file too, sealed, and are known again
         * when it is opened. Which files this computer had, only as far as could be read: from now on it isn't sure of the ones that it doesn't know */
        if (no) m->partial = 1;
        keep = no == DAMAGED;
        memcpy(m->seed, seed, 32);
        m->s = v[0];
        memset(&v[0], 0, sizeof v[0]);
        /* cut between the file and known.json: whose names they are isn't known until it is opened. The computers are the same ones or fewer, and every one is right */
        int other = memcmp(of, m->s.sha, 32) != 0;
        if (other) m->nnames = m->ngone = 0;
        r = 0;
        if ((other || n > 1) && !(keep && known_keep(dir))) tidy(dir, m, v + 1, n - 1, other);          /* (if the disk doesn't let it, the next time) */
    }
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    free(v);
    if (seed) { explicit_bzero(seed, len); free(seed); }
    close(dir);
    if (r) bkf_mine_free(m);
    return r;
}

int bkf_mine_apart(int top, BkfMine *m, const uint8_t sha[32]) {
    char hex[33];
    if (bkf_apart(m, sha)) return 0;
    if (m->napart == BKF_APART) memmove(m->apart[0], m->apart[1], 32 * (size_t)--m->napart);
    memcpy(m->apart[m->napart++], sha, 32);
    bkf_hex(m->s.set, hex);
    int dir = openat(top, hex, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), r = dir < 0 ? -1 : known_write(dir, m), e = errno;
    if (dir >= 0) close(dir);
    errno = e;
    return r;
}

int bkf_mine_rest(int top, const char *hex, BkfMine *m) {
    size_t n;
    BkfMine k;
    uint8_t of[32];
    int dir = openat(top, hex, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0) return errno == ENOENT ? 1 : why_not(errno) == UNREAD ? BKF_UNREAD : -1;
    memset(&k, 0, sizeof k);
    char *s = whole(dir, "sign", 32, &n);
    int r = s && n == 32 ? 0 : !s && why_not(errno) == UNREAD ? BKF_UNREAD : -1, no = r == BKF_UNREAD ? 0 : known_read(dir, &k, of);
    if (no == UNREAD || (no == DAMAGED && known_keep(dir))) r = BKF_UNREAD;
    /* (the one that counted here isn't one that it replaced) */
    for (int i = 0; r != BKF_UNREAD && i < k.nhad; i++) if (memcmp(k.had[i], of, 32) && had_more(m, k.had[i])) r = BKF_UNREAD;
    if (!r) memcpy(m->seed, s, 32);
    if (r != BKF_UNREAD) m->partial = 1;
    if (s) { explicit_bzero(s, n); free(s); }
    bkf_mine_free(&k);
    close(dir);
    return r;
}
int bkf_mine_aside(int top, const char *hex, const char *aside) {
    STEP("aside");
    return renameat2(top, hex, top, aside, RENAME_NOREPLACE) || flush(top) ? -1 : 0;
}

/* 0: the new one counts; -1: the one before; -2: the disk doesn't say. A file of a new number was put, or perhaps, and something after it failed. The one before has to be the one that counts again; if it can't be, the new one is what
 * there is, and that has to be said: a person who is told that nothing changed throws the new password away */
static int put_back(int dir, const BkfSet *s, const char *name, const BkfSet *was, const char *known, size_t len) {
    int e = errno;
    if ((!was || is_there(dir, was->name, was->text, was->len)) && !drop(dir, name)) {
        flush(dir);
        if (known) file_put(dir, "known.json", known, len, 1);      /* (if it can't be, loading it sees that it is of another file) */
        errno = e;
        return -1;
    }
    int r = is_there(dir, name, s->text, s->len) ? 0 : -2;
    errno = e;
    return r;
}

int bkf_mine_save(int top, BkfMine *m) {
    char hex[33], name[32];
    size_t len;
    bkf_hex(m->s.set, hex);
    STEP("mkdir");
    if (mkdirat(top, hex, 0700) && errno != EEXIST) return -1;
    int dir = openat(top, hex, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), r = dir < 0 ? -1 : 0, n = 0;
    BkfSet *v = calloc(BKF_FILES, sizeof *v);
    if (!v) r = -1;
    if (!r) {
        char *seed = whole(dir, "sign", 32, &len);
        if (!seed && why_not(errno) == UNREAD) r = -1;         /* (never another one over it because it couldn't be read) */
        else if (!seed || len != 32) { r = file_put(dir, "sign", m->seed, 32, 1); if (!r) r = flush(top); }
        else if (memcmp(seed, m->seed, 32)) { errno = EEXIST; r = -1; }
        if (seed) { explicit_bzero(seed, len); free(seed); }
    }
    int un = 0;
    if (!r && ((n = list_them(dir, v, BKF_FILES, &un)) < 0 || un)) { if (n >= 0) errno = EIO; r = -1; }
    if (n < 0) n = 0;
    if (!r && n && v[0].n >= m->s.n && memcmp(v[0].sha, m->s.sha, 32)) { errno = EEXIST; r = -1; }      /* another LordOS of this home was first */
    snprintf(name, sizeof name, "keys-%u.json", m->s.n);
    size_t nknown = 0;
    char *known = !r && n ? whole(dir, "known.json", KNOWN_MAX, &nknown) : NULL;
    int puts = !r && (!n || memcmp(v[0].sha, m->s.sha, 32)), tried = 0;
    /* a first one has nothing before it: known.json goes first, so that the file never is there without who may sign */
    if (!r && !n) r = known_write(dir, m);
    if (!r && puts) { tried = 1; r = file_put(dir, name, m->s.text, m->s.len, !n); }
    if (!r) r = tidy(dir, m, v, n, n > 0);
    if (r && tried) r = put_back(dir, &m->s, name, n ? &v[0] : NULL, known, nknown);
    int e = errno;
    free(known);
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    free(v);
    if (dir >= 0) close(dir);
    errno = e;
    return r;
}
