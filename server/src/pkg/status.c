/* status.c — reading /var/lib/dpkg/status (see status.h). */
#include "status.h"
#include "deb.h"
#include "idx.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/utsname.h>
#include <time.h>

static const char *machine_arch(void) {
    static char arch[16];
    if (arch[0]) return arch;
    struct utsname u;
    const char *a = "amd64";
    if (!uname(&u)) {
        if (!strcmp(u.machine, "aarch64")) a = "arm64";
        else if (!strncmp(u.machine, "armv7", 5)) a = "armhf";
        else if (!strcmp(u.machine, "i686") || !strcmp(u.machine, "i386")) a = "i386";
        else if (!strcmp(u.machine, "riscv64")) a = "riscv64";
        else if (!strcmp(u.machine, "ppc64le")) a = "ppc64el";
        else if (!strcmp(u.machine, "s390x")) a = "s390x";
    }
    snprintf(arch, sizeof arch, "%s", a);
    return arch;
}

/* dpkg's architecture is that of the dpkg package itself (apt does it this way too). */
const char *pkg_native_arch(void) {
    static char arch[16];
    if (arch[0]) return arch;
    FILE *f = fopen(DPKG_STATUS, "r");
    char line[256];
    int in_dpkg = 0;
    while (f && fgets(line, sizeof line, f)) {
        if (!strcmp(line, "Package: dpkg\n")) in_dpkg = 1;
        else if (line[0] == '\n') in_dpkg = 0;
        else if (in_dpkg && !strncmp(line, "Architecture: ", 14)) {
            line[strcspn(line, "\n")] = 0;
            if (deb_valid_name(line + 14, strlen(line + 14))) snprintf(arch, sizeof arch, "%s", line + 14);
            break;
        }
    }
    if (f) fclose(f);
    if (!arch[0]) snprintf(arch, sizeof arch, "%s", machine_arch());
    return arch;
}

const char *pkg_dpkg_arch_file = DPKG_ARCH_FILE;

/* Is arch in dpkg's list (one name per line, written by dpkg --add-architecture together with the native
 * one)? The native architecture always counts. */
int pkg_arch_listed(const char *native, const char *arch) {
    if (!strcmp(native, arch)) return 1;
    FILE *f = fopen(pkg_dpkg_arch_file, "re");
    char line[64];
    int found = 0;
    while (f && !found && fgets(line, sizeof line, f)) {
        line[strcspn(line, " \t\r\n")] = 0;
        if (!strcmp(line, arch)) found = 1;
    }
    if (f) fclose(f);
    return found;
}

int pkg_i386_enabled(void) {
    const char *n = pkg_native_arch();
    return !strcmp(n, "amd64") && pkg_arch_listed(n, "i386");
}

static int st_cmp(const void *pa, const void *pb) {
    const StPkg *a = pa, *b = pb;
    int c = strcmp(a->key, b->key);
    if (c) return c;
    return (int)b->native - (int)a->native;
}

static void keys_free(char **keys, int n) {
    for (int i = 0; i < n; i++) free(keys[i]);
    free(keys);
}

void status_free(Status *s) {
    keys_free(s->keys, s->nkeys);
    free(s->p);
    free(s->buf);
    memset(s, 0, sizeof *s);
}

int status_load(Status *s, const char *path, const char *arch) {
    struct stat st;
    if (stat(path, &st)) return -1;
    if (s->buf && s->mtime == (long)st.st_mtime && s->size == (long)st.st_size) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t cap = (size_t)st.st_size + 2, len = 0;
    char *buf = malloc(cap);
    if (!buf) { fclose(f); return -1; }
    for (size_t r; len < cap - 1 && (r = fread(buf + len, 1, cap - 1 - len, f)) > 0;) len += r;
    fclose(f);
    buf[len] = 0;
    StPkg *v = NULL;
    int n = 0, vcap = 0, nkeys = 0;
    char **keys = NULL;
    const char *pos = buf, *end = buf + len, *sa, *se;
    size_t archlen = strlen(arch);
    while (d822_next_stanza(&pos, end, &sa, &se)) {
        D822 it = { sa, se };
        D822Field fl;
        StPkg p;
        memset(&p, 0, sizeof p);
        struct { const char **dst; const char *v; size_t n; } set[16];
        int ns = 0, present = 0;
        const char *desc = NULL;
        size_t desclen = 0;
#define TAKE(field, member) else if (d822_is(&fl, field) && ns < 16) { set[ns].dst = &p.member; set[ns].v = fl.value; set[ns].n = fl.vlen; ns++; }
        while (d822_next_field(&it, &fl)) {
            if (d822_is(&fl, "Status")) {
                /* "install ok installed": the third word is the status */
                const char *sp = memchr(fl.value, ' ', fl.vlen);
                const char *flag = sp ? sp + 1 : NULL;
                sp = sp ? memchr(sp + 1, ' ', fl.vlen - (size_t)(sp + 1 - fl.value)) : NULL;
                /* "reinstreq": cut short in the middle of its files; dpkg only takes it again from its .deb, so it
                 * doesn't count as installed, like "half-installed" (0.8.10.3) */
                if (sp && !(sp - flag == 9 && !strncmp(flag, "reinstreq", 9))) {
                    size_t sl = fl.vlen - (size_t)(sp + 1 - fl.value);
                    const char *w = sp + 1;
                    present = (sl == 9 && !strncmp(w, "installed", 9)) || (sl == 8 && !strncmp(w, "unpacked", 8)) ||
                              (sl == 15 && !strncmp(w, "half-configured", 15)) || !strncmp(w, "triggers-", 9);
                }
            }
            TAKE("Package", name)
            TAKE("Version", version)
            TAKE("Architecture", arch)
            TAKE("Section", section)
            TAKE("Source", source)
            TAKE("Depends", depends)
            TAKE("Pre-Depends", predepends)
            TAKE("Provides", provides)
            TAKE("Conflicts", conflicts)
            TAKE("Breaks", breaks)
            TAKE("Replaces", replaces)
            TAKE("Recommends", recommends)
            else if (d822_is(&fl, "Description")) { desc = fl.value; desclen = fl.vlen; }
            else if (d822_is(&fl, "Installed-Size")) p.isize = (uint32_t)strtoul(fl.value, NULL, 10);
            else if (d822_is(&fl, "Essential") && fl.vlen == 3 && !strncmp(fl.value, "yes", 3)) p.flags |= IF_ESSENTIAL;
            else if (d822_is(&fl, "Protected") && fl.vlen == 3 && !strncmp(fl.value, "yes", 3)) p.flags |= IF_PROTECTED;
            else if (d822_is(&fl, "Multi-Arch")) {
                if (fl.vlen == 4 && !strncmp(fl.value, "same", 4)) p.flags |= IF_MA_SAME;
                else if (fl.vlen == 7 && !strncmp(fl.value, "foreign", 7)) p.flags |= IF_MA_FOREIGN;
                else if (fl.vlen == 7 && !strncmp(fl.value, "allowed", 7)) p.flags |= IF_MA_ALLOWED;
            } else if (d822_is(&fl, "Priority")) {
                static const char *const names[] = { "required", "important", "standard", "optional", "extra" };
                for (int i = 0; i < 5; i++) if (strlen(names[i]) == fl.vlen && !strncmp(fl.value, names[i], fl.vlen)) p.prio = (uint8_t)(i + 1);
            }
        }
#undef TAKE
        if (!present) continue;
        /* the values are terminated in place (the paragraph was already walked) */
        for (int i = 0; i < ns; i++) { *set[i].dst = set[i].v; ((char *)set[i].v)[set[i].n] = 0; }
        if (desc) {
            const char *nl = memchr(desc, '\n', desclen);
            ((char *)desc)[nl ? (size_t)(nl - desc) : desclen] = 0;
            p.summary = desc;
        }
        if (!p.name || !p.version) continue;
        if (!p.arch) p.arch = "";
        p.native = (strlen(p.arch) == archlen && !strcmp(p.arch, arch)) || !strcmp(p.arch, "all") || !p.arch[0];
        p.key = p.name;
        if (!p.native) {                /* another architecture's package: its own key, "name:arch" */
            size_t kl = strlen(p.name) + strlen(p.arch) + 2;
            char *k = malloc(kl), **nk = realloc(keys, sizeof *nk * (size_t)(nkeys + 1));
            if (nk) keys = nk;
            if (!k || !nk) { free(k); keys_free(keys, nkeys); free(v); free(buf); return -1; }
            snprintf(k, kl, "%s:%s", p.name, p.arch);
            keys[nkeys++] = k;
            p.key = k;
        }
        if (n == vcap) {
            vcap = vcap ? vcap * 2 : 1024;
            StPkg *nv = realloc(v, sizeof *nv * (size_t)vcap);
            if (!nv) { keys_free(keys, nkeys); free(v); free(buf); return -1; }
            v = nv;
        }
        v[n++] = p;
    }
    qsort(v, (size_t)n, sizeof *v, st_cmp);
    status_free(s);
    s->p = v;
    s->n = n;
    s->buf = buf;
    s->keys = keys;
    s->nkeys = nkeys;
    s->mtime = (long)st.st_mtime;
    s->size = (long)st.st_size;
    return 0;
}

const StPkg *status_find(const Status *s, const char *name, size_t n) {
    int lo = 0, hi = s->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        int c = strncmp(s->p[mid].key, name, n);
        if (!c && s->p[mid].key[n]) c = 1;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return lo < s->n && !strncmp(s->p[lo].key, name, n) && !s->p[lo].key[n] ? &s->p[lo] : NULL;
}

/* ---- an update that was cut short ---- */

int dpkg_unfinished(const char *admin, char (*half)[129], int max, int *nhalf) {
    char path[600];
    int found = 0, k = 0;
    snprintf(path, sizeof path, "%s/updates", admin);
    DIR *d = opendir(path);
    struct dirent *e;
    while (d && (e = readdir(d))) if (e->d_name[0] != '.') found = 2;
    if (d) closedir(d);
    snprintf(path, sizeof path, "%s/status", admin);
    FILE *f = fopen(path, "re");
    char line[1024], name[129] = "";
    int start = 1;                      /* at the start of a line (a long one arrives in pieces) */
    while (f && fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        int at = start;
        start = l && line[l - 1] == '\n';
        if (!at) continue;
        if (!strncmp(line, "Package: ", 9)) { line[strcspn(line, "\n")] = 0; snprintf(name, sizeof name, "%.128s", line + 9); continue; }
        if (strncmp(line, "Status: ", 8)) continue;
        /* "install ok unpacked": what is wanted, an error flag, the state */
        const char *want = line + 8, *st = strchr(want, ' ');
        int again = st && !strncmp(st, " reinstreq ", 11);
        st = st ? strchr(st + 1, ' ') : NULL;
        if (!st) continue;
        st++;
        int halfinst = again || !strncmp(st, "half-installed", 14);
        if (halfinst || !strncmp(st, "unpacked", 8) || !strncmp(st, "half-configured", 15)) found = 2;
        else if (!found && !strncmp(st, "triggers-", 9)) found = 1;
        if (halfinst && half && !strncmp(want, "install ", 8) && k < max && deb_valid_name(name, strlen(name)))
            snprintf(half[k++], sizeof half[0], "%s", name);
    }
    if (f) fclose(f);
    if (nhalf) *nhalf = k;
    return found;
}

int dpkg_running(const char *admin) {
    char path[600], want[80], line[256];
    struct stat st;
    snprintf(path, sizeof path, "%s/lock-frontend", admin);
    if (stat(path, &st)) return 0;
    snprintf(want, sizeof want, ":%llu ", (unsigned long long)st.st_ino);
    FILE *f = fopen("/proc/locks", "re");
    int r = 0;
    while (f && !r && fgets(line, sizeof line, f)) r = strstr(line, want) != NULL;
    if (f) fclose(f);
    return r;
}

/* ---- who owns a launcher's .desktop file (dpkg's file lists) ---- */

static const char *const OWN_DIRS[] = { "/usr/share/applications/", "/usr/local/share/applications/" };

typedef struct { char *path; char pkg[128]; } OwnEnt;
typedef struct { char *files; size_t len; char pkg[128]; } OwnPkg;    /* a package with a launcher: every path it brought, each with its NUL */
typedef struct {
    char info[512];
    long long mtime;
    OwnEnt *e;
    int n;
    OwnPkg *p;
    int np;
    int loaded;
} OwnTab;
static OwnTab own;                      /* the interface's thread's */
static pthread_mutex_t own_lk = PTHREAD_MUTEX_INITIALIZER;
static OwnTab *own_new;                 /* a worker's (dpkg_owner_warm), taken by the next own_load; under own_lk */

/* A path directly in one of the two folders: one component, a .desktop name, no "..". */
static int own_path_ok(const char *path) {
    size_t len = strlen(path);
    if (len >= 512 || len < 9 || strcmp(path + len - 8, ".desktop") || strstr(path, "..")) return 0;
    for (size_t i = 0; i < sizeof OWN_DIRS / sizeof OWN_DIRS[0]; i++) {
        size_t l = strlen(OWN_DIRS[i]);
        if (!strncmp(path, OWN_DIRS[i], l) && path[l] && !strchr(path + l, '/')) return 1;
    }
    return 0;
}

static int own_cmp(const void *a, const void *b) { return strcmp(((const OwnEnt *)a)->path, ((const OwnEnt *)b)->path); }

static void own_free(OwnTab *o) {
    for (int i = 0; i < o->n; i++) free(o->e[i].path);
    free(o->e);
    o->e = NULL;
    o->n = 0;
    for (int i = 0; i < o->np; i++) free(o->p[i].files);
    free(o->p);
    o->p = NULL;
    o->np = 0;
    o->loaded = 0;
}

/* One .list file: its lines in the two folders, and all of them when it has one there. 0 ok, -1 out of memory or the entry bound reached. */
static int own_read_list(OwnTab *o, const char *file, const char *pkg, int *cap) {
    FILE *f = fopen(file, "re");
    if (!f) return 0;
    char line[4096];
    char *all = NULL;
    size_t len = 0, room = 0;
    int skipping = 0, r = 0, had = o->n;
    while (fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        int whole = l && line[l - 1] == '\n';
        if (skipping) { skipping = !whole; continue; }          /* the rest of a line too long to keep */
        if (!whole && !feof(f)) { skipping = 1; continue; }
        if (whole) line[--l] = 0;
        if (len + l + 1 > room) {
            size_t nr = (len + l + 1) * 2;
            char *na = realloc(all, nr);
            if (!na) { r = -1; break; }
            all = na;
            room = nr;
        }
        memcpy(all + len, line, l + 1);
        len += l + 1;
        if (!own_path_ok(line)) continue;
        if (o->n >= DPKG_OWNER_MAX_ENTRIES) { r = -1; break; }
        if (o->n == *cap) {
            int nc = *cap ? *cap * 2 : 256;
            OwnEnt *ne = realloc(o->e, sizeof *ne * (size_t)nc);
            if (!ne) { r = -1; break; }
            o->e = ne;
            *cap = nc;
        }
        char *p = strdup(line);
        if (!p) { r = -1; break; }
        o->e[o->n].path = p;
        snprintf(o->e[o->n].pkg, sizeof o->e[0].pkg, "%s", pkg);
        o->n++;
    }
    fclose(f);
    if (!r && o->n > had) {
        OwnPkg *np = realloc(o->p, sizeof *np * (size_t)(o->np + 1));
        char *fit = np ? realloc(all, len) : NULL;
        if (np) o->p = np;
        if (fit) {
            all = NULL;
            o->p[o->np] = (OwnPkg){ .files = fit, .len = len };
            snprintf(o->p[o->np++].pkg, sizeof o->p[0].pkg, "%s", pkg);
        } else r = -1;
    }
    free(all);
    return r;
}

static int own_build(OwnTab *o, const char *info) {
    struct stat st;
    if (strlen(info) >= sizeof o->info || stat(info, &st) || !S_ISDIR(st.st_mode)) { own_free(o); return -1; }
    long long mt = st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
    if (o->loaded && o->mtime == mt && !strcmp(o->info, info)) return 0;
    own_free(o);
    DIR *d = opendir(info);
    if (!d) return -1;
    struct dirent *de;
    int lists = 0, cap = 0;
    while ((de = readdir(d)) && lists < DPKG_OWNER_MAX_LISTS) {
        size_t l = strlen(de->d_name);
        if (l < 6 || l - 5 >= 128 || strcmp(de->d_name + l - 5, ".list")) continue;
        char pkg[128];
        snprintf(pkg, sizeof pkg, "%.*s", (int)(l - 5), de->d_name);
        char *colon = strchr(pkg, ':');            /* "libfoo:amd64.list": the name without its architecture */
        if (colon) *colon = 0;
        if (!deb_valid_name(pkg, strlen(pkg))) continue;
        char file[1024];
        if (snprintf(file, sizeof file, "%s/%s", info, de->d_name) >= (int)sizeof file) continue;
        lists++;
        if (own_read_list(o, file, pkg, &cap)) break;
    }
    closedir(d);
    qsort(o->e, (size_t)o->n, sizeof *o->e, own_cmp);
    snprintf(o->info, sizeof o->info, "%s", info);
    o->mtime = mt;
    o->loaded = 1;
    return 0;
}

static time_t keep_until;                   /* a worker's table is good for a moment even if dpkg is writing its lists */
static time_t own_take(void) {              /* the worker's table, if there is one; the time now */
    pthread_mutex_lock(&own_lk);
    OwnTab *w = own_new;
    own_new = NULL;
    pthread_mutex_unlock(&own_lk);
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (w) { own_free(&own); own = *w; free(w); keep_until = t.tv_sec + 3; }
    return t.tv_sec;
}

static int own_load(const char *info) {
    time_t now = own_take();
    if (now < keep_until && own.loaded && !strcmp(own.info, info)) return 0;
    keep_until = 0;
    return own_build(&own, info);           /* nothing to do when it is of the folder as it is now */
}

int dpkg_owner_ready(const char *info) {
    time_t now = own_take();
    struct stat st;
    if (!info || !own.loaded || strcmp(own.info, info)) return 0;
    if (now + 1 < keep_until) return 1;     /* and still in the second that follows, when dpkg_owner is asked */
    if (stat(info, &st) || own.mtime != st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec) return 0;
    keep_until = now + 3;                   /* what follows asks without reading, though dpkg starts now */
    return 1;
}

int dpkg_owner_warm(const char *info) {
    OwnTab *w = calloc(1, sizeof *w);
    if (!w) return -1;
    if (!info || own_build(w, info)) { own_free(w); free(w); return -1; }
    pthread_mutex_lock(&own_lk);
    OwnTab *old = own_new;
    own_new = w;
    pthread_mutex_unlock(&own_lk);
    if (old) { own_free(old); free(old); }
    return 0;
}

int dpkg_owner(const char *info, const char *path, char *out, size_t n) {
    if (!info || !path || !out || !n || !own_path_ok(path) || own_load(info)) return -1;
    OwnEnt key = { (char *)path, "" };
    const OwnEnt *e = own.n ? bsearch(&key, own.e, (size_t)own.n, sizeof *own.e, own_cmp) : NULL;
    if (!e || strlen(e->pkg) >= n) return -1;
    snprintf(out, n, "%s", e->pkg);
    return 0;
}

int dpkg_brought(const char *info, const char *pkg, const char *path) {
    if (!info || !pkg || !path || path[0] != '/' || !path[1] || own_load(info)) return 0;
    const char *old = !strncmp(path, "/usr/", 5) ? path + 4 : path;       /* before /bin became a link to /usr/bin */
    for (int i = 0; i < own.np; i++) {      /* more than one when it is installed for several architectures */
        const OwnPkg *p = &own.p[i];
        if (strcmp(p->pkg, pkg)) continue;
        for (size_t at = 0; at < p->len; at += strlen(p->files + at) + 1)
            if (!strcmp(p->files + at, path) || !strcmp(p->files + at, old)) return 1;
    }
    return 0;
}
