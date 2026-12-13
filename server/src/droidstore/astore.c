/* astore.c — the Store's Android section, the trusted side's pure parts (see astore.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "astore.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const REPO_IDS[AS_REPOS] = { "fdroid", "izzyondroid", "microg" };

/* ---- the folder ---- */

static int sub_at(int at, const char *name, int make) {
    if (make && mkdirat(at, name, 0700) && errno != EEXIST) return -1;
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != getuid())) { close(fd); return -1; }
    if (fd >= 0 && (st.st_mode & 077)) fchmod(fd, 0700);
    return fd;
}

int as_open_dir(const char *home) {
    if (!home || home[0] != '/') return -1;
    int fd = open(home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    char path[] = AS_DIR;
    for (char *s = path, *e; fd >= 0 && s && *s; s = e ? e + 1 : NULL) {
        e = strchr(s, '/');
        if (e) *e = 0;
        int nfd = sub_at(fd, s, 1);
        close(fd);
        fd = nfd;
    }
    return fd;
}

int as_subdir(int store, const char *sub) {
    if (store < 0 || !sub || !sub[0] || strchr(sub, '/') || sub[0] == '.') return -1;
    return sub_at(store, sub, 1);
}

char *as_read_small(int dir, const char *name, size_t max, size_t *len) {
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    char *b = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() && (size_t)st.st_size <= max && (b = malloc((size_t)st.st_size + 1))) {
        size_t have = 0;
        while (have < (size_t)st.st_size) {
            ssize_t r = read(fd, b + have, (size_t)st.st_size - have);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            have += (size_t)r;
        }
        if (have != (size_t)st.st_size) { free(b); b = NULL; }
        else { b[have] = 0; if (len) *len = have; }
    }
    close(fd);
    return b;
}

int as_write_file(int dir, const char *name, const void *data, size_t n) {
    char tmp[300];
    if (snprintf(tmp, sizeof tmp, ".%s.new", name) >= (int)sizeof tmp) return -1;
    unlinkat(dir, tmp, 0);
    int fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    const char *c = data;
    size_t off = 0;
    while (off < n) {
        ssize_t w = write(fd, c + off, n - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        off += (size_t)w;
    }
    int ok = off == n && !fsync(fd);
    if (close(fd)) ok = 0;
    if (!ok || renameat(dir, tmp, dir, name)) { unlinkat(dir, tmp, 0); return -1; }
    return 0;
}

/* ---- repositories ---- */

int as_repo_index(const char *id) {
    for (int i = 0; id && i < AS_REPOS; i++) if (!strcmp(id, REPO_IDS[i])) return i;
    return id && !strcmp(id, "commercial") ? AS_REPO_COMM : -1;
}
const char *as_origin_id(int r) { return r >= 0 && r < AS_REPOS ? REPO_IDS[r] : r == AS_REPO_COMM ? "commercial" : NULL; }

int as_microg_pkg(const char *pkg) {
    return pkg && (!strcmp(pkg, "com.google.android.gms") || !strcmp(pkg, "com.android.vending"));
}
int as_microg_current(const AsInst *all, int n, const char *pkg, long long code) {
    for (int i = 0; all && i < n; i++)
        if (!strcmp(all[i].pkg, pkg) && !strcmp(all[i].repo, "microg") && all[i].code >= code) return 1;
    return 0;
}
int as_pkg_allowed(int repo, const char *pkg) {
    if (repo == AS_REPO_COMM) return pkg && !as_microg_pkg(pkg);
    if (repo < 0 || repo >= AS_REPOS || !pkg) return 0;
    return repo == AS_REPO_MICROG ? as_microg_pkg(pkg) : !as_microg_pkg(pkg);
}
const char *as_signer_pin(int repo, const char *pkg) {
    return repo == AS_REPO_MICROG && as_microg_pkg(pkg) ? AS_MICROG_CERT : NULL;
}

int as_repo_on(int store, int repo) {
    /* microG's repository is never one of the person's switches: the microG job alone fetches and reads it */
    if ((repo < 0 || repo >= AS_REPOS_PUBLIC) && repo != AS_REPO_COMM) return 0;
    size_t n = 0;
    char *s = as_read_small(store, "repos", 4096, &n);
    int on = 1;
    for (char *l = s; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        char id[32];
        int v = -1;
        if (sscanf(l, "%31s %d", id, &v) == 2 && (v == 0 || v == 1) && as_repo_index(id) == repo) on = v;
        l = e ? e + 1 : l + strlen(l);
    }
    free(s);
    return on;
}

int as_repo_set(int store, int repo, int on) {
    if ((repo < 0 || repo >= AS_REPOS_PUBLIC) && repo != AS_REPO_COMM) return -1;
    char buf[160];
    size_t o = 0;
    for (int i = 0; i < AS_REPOS_PUBLIC; i++)
        o += (size_t)snprintf(buf + o, sizeof buf - o, "%s %d\n", REPO_IDS[i], i == repo ? !!on : as_repo_on(store, i));
    o += (size_t)snprintf(buf + o, sizeof buf - o, "commercial %d\n", repo == AS_REPO_COMM ? !!on : as_repo_on(store, AS_REPO_COMM));
    return as_write_file(store, "repos", buf, o);
}

int as_state_parse(const char *s, size_t n, long long *ts, char sha[65]) {
    char tmp[160], h[80];
    long long t = 0;
    if (!s || n >= sizeof tmp) return -1;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    char tail;
    if (sscanf(tmp, "%lld %79s%c", &t, h, &tail) < 2 || t <= 0 || !fd_hex64_ok(h)) return -1;
    *ts = t;
    memcpy(sha, h, 65);
    return 0;
}

int as_state_load(int repodir, long long *ts, char sha[65]) {
    size_t n = 0;
    char *s = as_read_small(repodir, "state", 160, &n);
    *ts = 0;
    sha[0] = 0;
    int r = s ? as_state_parse(s, n, ts, sha) : -1;
    free(s);
    if (r) { *ts = 0; sha[0] = 0; }
    return r;
}

int as_state_save(int repodir, long long ts, const char *sha) {
    char b[100];
    int n = snprintf(b, sizeof b, "%lld %s\n", ts, sha);
    return n > 0 && (size_t)n < sizeof b ? as_write_file(repodir, "state", b, (size_t)n) : -1;
}

static int floor_name(const char *id, const char *fp, char *out, size_t n) {
    if (as_repo_index(id) < 0 || !fp || !fd_hex64_ok(fp)) return -1;
    return snprintf(out, n, "%s.%s", id, fp) < (int)n ? 0 : -1;
}

long long as_floor_load(int store, const char *id, const char *fp) {
    char name[128];
    if (floor_name(id, fp, name, sizeof name)) return 0;
    int d = as_subdir(store, "floors");
    if (d < 0) return 0;
    size_t n = 0;
    char *s = as_read_small(d, name, 64, &n);
    close(d);
    long long v = 0;
    if (s) {
        char *end = NULL;
        errno = 0;
        long long x = strtoll(s, &end, 10);
        if (!errno && end != s && (*end == '\n' || !*end) && x > 0) v = x;
    }
    free(s);
    return v;
}

int as_floor_raise(int store, const char *id, const char *fp, long long ts) {
    char name[128];
    if (ts <= 0 || floor_name(id, fp, name, sizeof name)) return -1;
    if (ts <= as_floor_load(store, id, fp)) return 0;
    int d = as_subdir(store, "floors");
    if (d < 0) return -1;
    char b[32];
    int n = snprintf(b, sizeof b, "%lld\n", ts);
    int r = as_write_file(d, name, b, (size_t)n);
    close(d);
    return r;
}

int as_replay_check(long long ts, long long floor, long long state_ts) {
    long long hi = floor > state_ts ? floor : state_ts;
    return ts <= 0 || (hi && ts < hi) ? -1 : 0;
}

/* ---- the catalog ---- */

struct AsArena { struct AsArena *next; size_t used, cap; char data[]; };

static char *arena_copy(AsCatalog *c, const char *p, size_t n) {
    AsArena *a = c->arena;
    if (!a || a->cap - a->used < n) {
        size_t cap = n > (4u << 20) ? n : (4u << 20);
        AsArena *na = malloc(sizeof *na + cap);
        if (!na) return NULL;
        na->next = a;
        na->used = 0;
        na->cap = cap;
        c->arena = a = na;
    }
    char *d = a->data + a->used;
    memcpy(d, p, n);
    a->used += n;
    return d;
}

void as_catalog_free(AsCatalog *c) {
    for (AsArena *a = c->arena, *n; a; a = n) { n = a->next; free(a); }
    free(c->apps);
    free(c->cats);
    memset(c, 0, sizeof *c);
}

static int app_cmp(const void *x, const void *y) {
    const AsApp *a = x, *b = y;
    if (a->repo != b->repo) return a->repo < b->repo ? -1 : 1;
    return strcmp(a->pkg, b->pkg);
}

/* the line's fields, kept: the NUL-split buffer fdline_parse filled, copied whole into the arena */
static int keep_fields(AsCatalog *c, FdLine *l, const char **out) {
    const char *last = l->f[l->n - 1];
    size_t len = (size_t)(last - l->buf) + strlen(last) + 1;
    char *k = arena_copy(c, l->buf, len);
    if (!k) return -1;
    for (int i = 0; i < l->n; i++) out[i] = k + (l->f[i] - l->buf);
    return 0;
}

int as_catalog_add(AsCatalog *c, int repo, const char *lines, size_t n, const char *fp, long long *ts, char sha[65], char *why, size_t why_n) {
#define NO(...) do { snprintf(why, why_n, __VA_ARGS__); goto bad; } while (0)
    int apps0 = c->napps, cats0 = c->ncats;
    AsArena *arena0 = c->arena;
    size_t used0 = arena0 ? arena0->used : 0;
    FdLine *l = malloc(sizeof *l);
    if (!l) { snprintf(why, why_n, "out of memory"); return -1; }
    int ended = 0, cur = -1;
    long count = 0;
    size_t i = 0;
    while (i < n) {
        const char *e = memchr(lines + i, '\n', n - i);
        if (!e) NO("a line without its end");
        size_t len = (size_t)(e - (lines + i));
        if (ended || fdline_parse(lines + i, len, l)) NO("a bad line (%ld)", count + 1);
        count++;
        i = (size_t)(e - lines) + 1;
        const char *f[FD_FIELDS_MAX];
        if (l->type == 'E') {
            if (strcmp(l->f[0], fp)) NO("the index names another key");
            *ts = strtoll(l->f[1], NULL, 10);
            memcpy(sha, l->f[2], 65);
            ended = 1;
            continue;
        }
        if (l->type == 'R' || l->type == 'N') continue;
        if (keep_fields(c, l, f)) NO("out of memory");
        if (l->type == 'C') {
            if (c->ncats == c->capcats) {
                int nc = c->capcats ? c->capcats * 2 : 64;
                AsCat *g = realloc(c->cats, (size_t)nc * sizeof *g);
                if (!g) NO("out of memory");
                c->cats = g;
                c->capcats = nc;
            }
            c->cats[c->ncats++] = (AsCat){ repo, f[0], f[1] };
            continue;
        }
        if (l->type == 'A') {
            cur = -1;
            if (strlen(f[0]) > AS_PKG_MAX) continue;           /* longer than the admin helper takes: never offered */
            if (!as_pkg_allowed(repo, f[0])) continue;         /* M2: microG's two names from microG's repository only */
            if (c->napps == c->capapps) {
                int nc = c->capapps ? c->capapps * 2 : 1024;
                AsApp *g = realloc(c->apps, (size_t)nc * sizeof *g);
                if (!g) NO("out of memory");
                c->apps = g;
                c->capapps = nc;
            }
            AsApp *a = &c->apps[c->napps];
            memset(a, 0, sizeof *a);
            a->repo = repo;
            a->pkg = f[0]; a->name = f[1]; a->summary = f[2];
            a->icon = (AsFile){ f[3], f[4], f[5] };
            a->cats = f[6]; a->license = f[7]; a->author = f[8]; a->added = f[9]; a->updated = f[10]; a->source = f[11]; a->web = f[12];
            cur = c->napps++;
            continue;
        }
        /* D, S, V: only right after their own package's A line */
        if (cur < 0 || strcmp(f[0], c->apps[cur].pkg)) continue;
        AsApp *a = &c->apps[cur];
        if (l->type == 'D') { if (!a->desc) a->desc = f[1]; }
        else if (l->type == 'S') {
            if (a->nshots < FD_SHOTS_MAX && strtol(f[1], NULL, 10) == a->nshots) a->shot[a->nshots++] = (AsFile){ f[2], f[3], f[4] };
        } else if (l->type == 'V') {
            if (a->nv < FD_VERSIONS_MAX)
                a->v[a->nv++] = (AsVer){ f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13] };
        }
    }
    if (!ended) NO("the index has no E line");
    free(l);
    /* sorted by (repository, package) for as_find; a package twice in one repository is kept once */
    if (c->napps) qsort(c->apps, (size_t)c->napps, sizeof *c->apps, app_cmp);   /* none (microG's repository filtered to nothing): no array */
    int w = 0;
    for (int k = 0; k < c->napps; k++)
        if (!w || app_cmp(&c->apps[w - 1], &c->apps[k])) c->apps[w++] = c->apps[k];
    c->napps = w;
    int added = 0;
    for (int k = 0; k < c->napps; k++) if (c->apps[k].repo == repo) added++;
    c->apps_of[repo] = added;
    c->ts[repo] = *ts;
    return 0;
bad:
    free(l);
    c->napps = apps0;
    c->ncats = cats0;
    while (c->arena != arena0) { AsArena *a = c->arena; c->arena = a->next; free(a); }
    if (c->arena) c->arena->used = used0;
    return -1;
#undef NO
}

const AsApp *as_find(const AsCatalog *c, int repo, const char *pkg) {
    if (!pkg || !c->napps) return NULL;
    AsApp key = { .repo = repo, .pkg = pkg };
    return bsearch(&key, c->apps, (size_t)c->napps, sizeof *c->apps, app_cmp);
}

long long as_code(const char *s) {
    if (!s || !*s || strlen(s) > 19 || (s[0] == '0')) return -1;
    unsigned long long v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        unsigned d = (unsigned)(*p - '0');
        if (v > (9223372036854775807ULL - d) / 10) return -1;
        v = v * 10 + d;
    }
    return v ? (long long)v : -1;
}

const AsVer *as_find_version(const AsApp *a, long long code) {
    for (int i = 0; a && code > 0 && i < a->nv; i++) if (as_code(a->v[i].code) == code) return &a->v[i];
    return NULL;
}

/* ---- compatibility ---- */

int as_abis_ok(const char *abis) {
    if (!abis || !*abis) return 1;                       /* no native code: Java or Kotlin only */
    char probe[FD_LIST_MAX + 3];
    snprintf(probe, sizeof probe, ",%s,", abis);
    return strstr(probe, ",x86_64,") != NULL;
}

int as_compat(const AsVer *v, int sdk) {
    long long size = v && v->size ? strtoll(v->size, NULL, 10) : -1;
    if (!v || size <= 0) return AS_INCOMPATIBLE;
    if (size > AS_APK_MAX) return AS_TOO_BIG;
    if (strtol(v->minsdk, NULL, 10) > sdk || !as_abis_ok(v->abis)) return AS_INCOMPATIBLE;
    return AS_OK;
}

int as_pkg_ok(const char *s) { return s && strlen(s) <= AS_PKG_MAX && fd_package_ok(s); }

/* ---- installed.tsv ---- */

int as_installed_parse(const char *txt, size_t n, AsInst *out, int max) {
    int k = 0;
    for (size_t i = 0; txt && i < n && k < max;) {
        const char *e = memchr(txt + i, '\n', n - i);
        size_t len = e ? (size_t)(e - (txt + i)) : n - i;
        char line[400];
        if (len < sizeof line) {
            memcpy(line, txt + i, len);
            line[len] = 0;
            char *f[4], *p = line;
            int nf = 0;
            for (; nf < 4 && p; nf++) { f[nf] = p; p = strchr(p, '\t'); if (p) *p++ = 0; }
            long long code = nf == 4 && !p ? as_code(f[1]) : -1, at = nf == 4 ? as_code(f[3]) : -1;
            if (code > 0 && at > 0 && as_pkg_ok(f[0]) && as_repo_index(f[2]) >= 0) {
                int dup = 0;
                for (int j = 0; j < k; j++) if (!strcmp(out[j].pkg, f[0])) dup = 1;
                if (!dup) {
                    snprintf(out[k].pkg, sizeof out[k].pkg, "%s", f[0]);
                    snprintf(out[k].repo, sizeof out[k].repo, "%s", f[2]);
                    out[k].code = code;
                    out[k].at = at;
                    k++;
                }
            }
        }
        i += len + 1;
    }
    return k;
}

int as_installed_load(int store, AsInst *out, int max) {
    size_t n = 0;
    char *s = as_read_small(store, "installed.tsv", (size_t)AS_INSTALLED_MAX * 300, &n);
    int k = s ? as_installed_parse(s, n, out, max) : 0;
    free(s);
    return k;
}

int as_installed_set(int store, const char *pkg, long long code, const char *repo, long long at) {
    if (!as_pkg_ok(pkg) || code < 0 || (code && (as_repo_index(repo) < 0 || at <= 0))) return -1;
    AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
    if (!all) return -1;
    int k = as_installed_load(store, all, AS_INSTALLED_MAX), w = 0;
    for (int i = 0; i < k; i++) if (strcmp(all[i].pkg, pkg)) all[w++] = all[i];
    if (code) {
        if (w == AS_INSTALLED_MAX) { free(all); return -1; }
        AsInst *x = &all[w++];
        snprintf(x->pkg, sizeof x->pkg, "%s", pkg);
        snprintf(x->repo, sizeof x->repo, "%s", repo);
        x->code = code;
        x->at = at;
    }
    size_t cap = (size_t)w * 300 + 1, o = 0;
    char *buf = malloc(cap);
    if (!buf) { free(all); return -1; }
    buf[0] = 0;
    for (int i = 0; i < w; i++) o += (size_t)snprintf(buf + o, cap - o, "%s\t%lld\t%s\t%lld\n", all[i].pkg, all[i].code, all[i].repo, all[i].at);
    int r = as_write_file(store, "installed.tsv", buf, o);
    free(buf);
    free(all);
    return r;
}

/* ---- names ---- */

int as_asset_name(const char *sha, const char *path, char *out, size_t n) {
    if (!sha || !fd_hex64_ok(sha)) return -1;
    const char *dot = path ? strrchr(path, '.') : NULL, *ext = "";
    if (dot && !strchr(dot, '/')) {
        if (!strcasecmp(dot, ".png")) ext = ".png";
        else if (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg")) ext = ".jpg";
        else if (!strcasecmp(dot, ".webp")) ext = ".webp";
    }
    return snprintf(out, n, "%s%s", sha, ext) < (int)n ? 0 : -1;
}

int as_apk_name(const char *pkg, long long code, char *out, size_t n) {
    if (!as_pkg_ok(pkg) || code <= 0) return -1;
    return snprintf(out, n, "%s_%lld.apk", pkg, code) < (int)n ? 0 : -1;
}

int as_parse_p(const char *s, size_t n, char pkg[AS_PKG_MAX + 1], long long *code, char signer[65], int *minsdk,
               char lineage[FD_LINEAGE_MAX][65], int *nlineage) {
    char line[1024];
    if (!s || n < 2 || n >= sizeof line || s[n - 1] != '\n' || memchr(s, 0, n) || memchr(s, '\n', n - 1)) return -1;
    memcpy(line, s, n - 1);
    line[n - 1] = 0;
    char *f[6], *p = line;
    int nf = 0;
    for (; nf < 6 && p; nf++) { f[nf] = p; p = strchr(p, '\t'); if (p) *p++ = 0; }
    if (nf != 6 || p || strcmp(f[0], "P") || !as_pkg_ok(f[1]) || !fd_hex64_ok(f[3]) || !fd_lineage_ok(f[5], f[3])) return -1;
    long long c = as_code(f[2]);
    if (c <= 0) return -1;
    int ms = -1;
    if (strcmp(f[4], "-1")) {
        if (!fd_dec_ok(f[4], 4)) return -1;
        ms = atoi(f[4]);
    }
    snprintf(pkg, AS_PKG_MAX + 1, "%s", f[1]);
    *code = c;
    memcpy(signer, f[3], 65);
    *minsdk = ms;
    int nl = 0;
    for (const char *q = f[5]; *q && nl < FD_LINEAGE_MAX; q += q[64] ? 65 : 64, nl++) {
        memcpy(lineage[nl], q, 64);
        lineage[nl][64] = 0;
    }
    *nlineage = nl;
    return 0;
}

int as_p_signer_ok(const char *want, const char *signer, const char lineage[][65], int nlineage) {
    if (!want || !fd_hex64_ok(want)) return 0;
    if (!strcmp(want, signer)) return 1;
    for (int i = 0; i < nlineage && i < FD_LINEAGE_MAX; i++) if (!strcmp(want, lineage[i])) return 1;
    return 0;
}

/* ---- the "Comerciales" origin's records ---- */

static int printable_field(const char *s, int allow_empty) {
    if (!*s) return allow_empty;
    for (; *s; s++) if ((unsigned char)*s < 0x20 || (unsigned char)*s >= 0x7f) return 0;
    return 1;
}

int as_meta_parse(const char *txt, size_t n, AsMeta *out, int max) {
    int k = 0;
    for (size_t i = 0; txt && i < n && k < max;) {
        const char *e = memchr(txt + i, '\n', n - i);
        size_t len = e ? (size_t)(e - (txt + i)) : n - i;
        char line[1024];
        if (len < sizeof line) {
            memcpy(line, txt + i, len);
            line[len] = 0;
            char *f[7], *p = line;
            int nf = 0;
            for (; nf < 7 && p; nf++) { f[nf] = p; p = strchr(p, '\t'); if (p) *p++ = 0; }
            AsMeta m;
            memset(&m, 0, sizeof m);
            char *end = NULL;
            long long L = nf == 7 && !p ? strtoll(f[2], &end, 10) : -2;
            int ok = nf == 7 && !p && as_pkg_ok(f[0]) && end && !*end && L >= -1 && strlen(f[1]) < sizeof m.caps &&
                     strlen(f[3]) < sizeof m.modified && strlen(f[4]) < sizeof m.etag && strlen(f[5]) < sizeof m.sha &&
                     strlen(f[6]) < sizeof m.host && printable_field(f[1], 1) && printable_field(f[3], 1) && printable_field(f[4], 1) &&
                     (!f[5][0] || fd_hex64_ok(f[5])) && printable_field(f[6], 1);
            for (int j = 0; ok && j < k; j++) if (!strcmp(out[j].pkg, f[0])) ok = 0;
            if (ok) {
                snprintf(m.pkg, sizeof m.pkg, "%s", f[0]);
                snprintf(m.caps, sizeof m.caps, "%s", f[1]);
                m.length = L;
                snprintf(m.modified, sizeof m.modified, "%s", f[3]);
                snprintf(m.etag, sizeof m.etag, "%s", f[4]);
                snprintf(m.sha, sizeof m.sha, "%s", f[5]);
                snprintf(m.host, sizeof m.host, "%s", f[6]);
                out[k++] = m;
            }
        }
        i += len + 1;
    }
    return k;
}

int as_meta_load(int dir, const char *file, AsMeta *out, int max) {
    size_t n = 0;
    char *s = as_read_small(dir, file, (size_t)max * 1024 + 1024, &n);
    int k = s ? as_meta_parse(s, n, out, max) : 0;
    free(s);
    return k;
}

int as_meta_set(int dir, const char *file, const AsMeta *m, const char *pkg) {
    if (m) pkg = m->pkg;
    if (!as_pkg_ok(pkg)) return -1;
    AsMeta *all = calloc(AS_META_MAX + 1, sizeof *all);
    if (!all) return -1;
    int k = as_meta_load(dir, file, all, AS_META_MAX), w = 0;
    for (int i = 0; i < k; i++) if (strcmp(all[i].pkg, pkg)) all[w++] = all[i];
    if (m) {
        if (w >= AS_META_MAX) { free(all); return -1; }
        all[w++] = *m;
    }
    size_t cap = (size_t)w * 1024 + 1, o = 0;
    char *buf = malloc(cap);
    if (!buf) { free(all); return -1; }
    buf[0] = 0;
    for (int i = 0; i < w; i++)
        o += (size_t)snprintf(buf + o, cap - o, "%s\t%s\t%lld\t%s\t%s\t%s\t%s\n", all[i].pkg, all[i].caps, all[i].length, all[i].modified,
                              all[i].etag, all[i].sha, all[i].host);
    int r = as_write_file(dir, file, buf, o);
    free(buf);
    free(all);
    return r;
}

const AsMeta *as_meta_find(const AsMeta *all, int n, const char *pkg) {
    for (int i = 0; all && pkg && i < n; i++) if (!strcmp(all[i].pkg, pkg)) return &all[i];
    return NULL;
}

int as_meta_update(int fixed, const AsMeta *in, const AsMeta *la) {
    if (!in || !la) return 0;
    if (!fixed) return la->caps[0] && in->caps[0] && strcmp(la->caps, in->caps) != 0;
    if (la->length < 0 && !la->modified[0] && !la->etag[0]) return 0;           /* the check said nothing */
    if (la->length >= 0 && in->length >= 0 && la->length != in->length) return 1;
    if (la->modified[0] && in->modified[0] && strcmp(la->modified, in->modified)) return 1;
    if (la->etag[0] && in->etag[0] && strcmp(la->etag, in->etag)) return 1;
    return 0;
}
