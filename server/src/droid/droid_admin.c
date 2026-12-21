/* droid_admin.c — Android's closed actions in the admin helper; the list, the rules and who may run each are in
 * droid_admin.h. Runs as root in the session's helper (admin.c), or in its A_FORK child. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "droid_admin.h"
#include "../imager/imgverify.h"
#include "../media/droidiconchk.h"
#include "../pkg/crypto.h"
#include "../pkg/http.h"

#ifndef DROIDA_KEY
#include "../sec/codesig.h"
#define DROIDA_KEY codesig_release_key
#else
extern const uint8_t DROIDA_KEY[32];
#endif
#ifdef DROIDA_TEST                                         /* the tests run as a person: their own files stand in */
#define DROIDA_ROOT_OK(st) ((st).st_uid == getuid() && !((st).st_mode & 022))
#define DROIDA_ROOT_UID getuid()
#define DROIDA_NODE_OK(st) (S_ISREG((st).st_mode) || S_ISCHR((st).st_mode))
#endif
/* what root trusts on disk: root's, not writable by group or others (the tests: their own uid) */
#ifndef DROIDA_ROOT_OK
#define DROIDA_ROOT_OK(st) ((st).st_uid == 0 && !((st).st_mode & 022))
#endif
#ifndef DROIDA_ROOT_UID
#define DROIDA_ROOT_UID 0
#endif
/* a binder node: a character device (the tests: a regular file stands in) */
#ifndef DROIDA_NODE_OK
#define DROIDA_NODE_OK(st) S_ISCHR((st).st_mode)
#endif

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/fsuid.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* ---- pure checks ---- */

int droida_uid_ok(uid_t uid) { return uid >= DROIDA_UID_MIN && uid <= DROIDA_UID_MAX; }

static int word_is(const char *arg, size_t len, const char *w) { return len == strlen(w) && !memcmp(arg, w, len); }

int droida_slot(const char *arg, size_t len) {
    if (!arg) return -1;
    if (word_is(arg, len, "system")) return DROIDA_SLOT_SYSTEM;
    if (word_is(arg, len, "vendor")) return DROIDA_SLOT_VENDOR;
    return -1;
}

const char *droida_slot_file(int slot) {
    return slot == DROIDA_SLOT_SYSTEM ? "lordos-android-system.img" : slot == DROIDA_SLOT_VENDOR ? "lordos-android-vendor.img" : NULL;
}
const char *droida_slot_target(int slot) {
    return slot == DROIDA_SLOT_SYSTEM ? "system.img" : slot == DROIDA_SLOT_VENDOR ? "vendor.img" : NULL;
}
uint64_t droida_slot_max(int slot) {
    return slot == DROIDA_SLOT_SYSTEM ? DROIDA_SYSTEM_MAX : slot == DROIDA_SLOT_VENDOR ? DROIDA_VENDOR_MAX : 0;
}

int droida_render_ok(const char *s) {
    if (!s || strncmp(s, "renderD", 7) || strlen(s) != 10) return 0;
    unsigned v = 0;
    for (int i = 7; i < 10; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (unsigned)(s[i] - '0');
    }
    return v >= 128 && v <= 255;
}

/* the same grammar as lord-droid's own check of --locale and --tz (LordOS-bridge ctlproto.c ctl_locale_ok, ctl_tz_ok;
 * lord-server's dsh_locale_ok, dsh_tz_ok for the apply-settings verb): only what LordOS's settings can produce */
static int a_lc(char c) { return c >= 'a' && c <= 'z'; }
static int a_uc(char c) { return c >= 'A' && c <= 'Z'; }
static int a_dg(char c) { return c >= '0' && c <= '9'; }
int droida_locale_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s), i = 0;
    while (i < n && a_lc(s[i])) i++;
    if (i < 2 || i > 3) return 0;
    if (i + 5 <= n && s[i] == '-' && a_uc(s[i + 1]) && a_lc(s[i + 2]) && a_lc(s[i + 3]) && a_lc(s[i + 4]) && (i + 5 == n || s[i + 5] == '-'))
        i += 5;                                             /* -Scri */
    if (i == n) return 1;
    if (s[i] != '-') return 0;
    if (n - i == 3 && a_uc(s[i + 1]) && a_uc(s[i + 2])) return 1;                           /* -RR */
    return n - i == 4 && a_dg(s[i + 1]) && a_dg(s[i + 2]) && a_dg(s[i + 3]);               /* -419 */
}
int droida_tz_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s);
    if (!n || n > 64) return 0;
    int segs = 0, start = 1, seglen = 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '/') { if (start) return 0; start = 1; seglen = 0; continue; }
        if (start) { if (!(a_uc(c) || a_lc(c) || a_dg(c))) return 0; start = 0; segs++; }      /* never a dot: no ".." */
        else if (!(a_uc(c) || a_lc(c) || a_dg(c) || c == '_' || c == '+' || c == '-')) return 0;
        if (++seglen > 30) return 0;
    }
    return !start && segs >= 1 && segs <= 3;
}

static int start_parse(const char *arg, size_t len, DroidaStart *st) {
    if (!arg || memchr(arg, 0, len)) return -1;
    /* at most three words, one space between them, each once: gpu=renderD<n>, locale=<tag>, tz=<Area/City>. The
     * microphone is never an argument (2026-12-21, Claude Security F1): android-start reads root's saved choice
     * (android-mic, DROIDA_VAR/.<uid>.mic) itself, as microG's */
    int seen_gpu = 0, seen_loc = 0, seen_tz = 0;
    for (size_t i = 0; i < len;) {
        size_t e = i;
        while (e < len && arg[e] != ' ') e++;
        size_t n = e - i;
        if (!n) return -1;                                  /* a leading, doubled or trailing space */
        if (n == 14 && !memcmp(arg + i, "gpu=", 4) && !seen_gpu) {
            char r[16];
            memcpy(r, arg + i + 4, 10);
            r[10] = 0;
            if (!droida_render_ok(r)) return -1;
            memcpy(st->render, r, 11);
            seen_gpu = 1;
        } else if (n > 7 && n - 7 < sizeof st->locale && !memcmp(arg + i, "locale=", 7) && !seen_loc) {
            memcpy(st->locale, arg + i + 7, n - 7);
            st->locale[n - 7] = 0;
            if (!droida_locale_ok(st->locale)) return -1;
            seen_loc = 1;
        } else if (n > 3 && n - 3 < sizeof st->tz && !memcmp(arg + i, "tz=", 3) && !seen_tz) {
            memcpy(st->tz, arg + i + 3, n - 3);
            st->tz[n - 3] = 0;
            if (!droida_tz_ok(st->tz)) return -1;
            seen_tz = 1;
        } else return -1;
        if (e < len && e + 1 == len) return -1;
        i = e < len ? e + 1 : e;
    }
    return 0;
}
int droida_start_parse(const char *arg, size_t len, DroidaStart *st) {
    memset(st, 0, sizeof *st);
    if (!start_parse(arg, len, st)) return 0;
    memset(st, 0, sizeof *st);                              /* refused: nothing taken */
    return -1;
}
int droida_start_arg(const char *arg, size_t len, char render[16], int *mic) {
    DroidaStart st;
    render[0] = 0;
    *mic = 0;
    if (droida_start_parse(arg, len, &st)) return -1;
    memcpy(render, st.render, sizeof st.render);
    *mic = st.mic;
    return 0;
}

/* the program's file, read-only in memory (a regular file, never a link, at most 32 MiB; that it is root's own is
 * prog_ok's check, before lord-droid is run), or NULL */
static char *prog_map(const char *path, size_t *n) {
    struct stat st;
    int fd = path ? open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > (32 << 20)) { if (fd >= 0) close(fd); return NULL; }
    char *m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return NULL;
    *n = (size_t)st.st_size;
    return m;
}
int droida_prog_knows(const char *path, const char *needle) {
    size_t n = 0;
    char *m = needle && needle[0] ? prog_map(path, &n) : NULL;
    if (!m) return 0;
    int known = memmem(m, n, needle, strlen(needle)) != NULL;
    munmap(m, n);
    return known;
}
int droida_prog_cap(const char *path, const char *word) {
    static const char tag[] = "lord-droid-caps:";
    size_t n = 0, wl = word ? strlen(word) : 0;
    if (!wl || wl > 64 || strpbrk(word, " \t\r\n")) return 0;
    char *m = prog_map(path, &n);
    if (!m) return 0;
    int has = 0;
    /* every caps line in the file (one is expected); its words go up to the line's end or a NUL */
    for (const char *p = m, *end = m + n; !has && (p = memmem(p, (size_t)(end - p), tag, sizeof tag - 1)) != NULL;) {
        p += sizeof tag - 1;
        while (p < end && *p != '\n' && *p != '\0') {
            while (p < end && *p == ' ') p++;
            const char *w = p;
            while (p < end && *p != ' ' && *p != '\n' && *p != '\0') p++;
            if ((size_t)(p - w) == wl && !memcmp(w, word, wl)) { has = 1; break; }
        }
    }
    munmap(m, n);
    return has;
}
int droida_prog_locale(const char *path) {
    return droida_prog_cap(path, DROIDA_LOCALE_WORD) || droida_prog_knows(path, DROIDA_LOCALE_CAP);
}

int droida_onoff(const char *arg, size_t len) {
    if (!arg) return -1;
    return word_is(arg, len, "on") ? 1 : word_is(arg, len, "off") ? 0 : -1;
}

int droida_remove_arg(const char *arg, size_t len) {
    if (!arg) return -1;
    return word_is(arg, len, "data") ? 0 : word_is(arg, len, "all") ? 1 : -1;
}

int droida_unit(uid_t uid, char *out, size_t n) {
    if (!droida_uid_ok(uid)) return -1;
    int k = snprintf(out, n, "lordos-android-%u.service", (unsigned)uid);
    return k > 0 && (size_t)k < n ? 0 : -1;
}

/* 1 when <unit cgroup><sub>/cgroup.freeze says 1 (sub: "" the unit's own, "/android" Android's child) */
static int freeze_says(const char *unit, const char *sub) {
    char p[512], c = 0;
    snprintf(p, sizeof p, "%s/%s%s/cgroup.freeze", DROIDA_CGROUP, unit, sub);
    /* O_NONBLOCK and a regular file only: nothing that owns android/ could make root wait on a FIFO there */
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    struct stat st;
    int r = !fstat(fd, &st) && S_ISREG(st.st_mode) && read(fd, &c, 1) == 1 && c == '1';
    close(fd);
    return r;
}

/* Paused is Android's own child cgroup frozen (<unit>/android, lord-droid's; the supervisor beside it stays awake, so a
 * stop systemd itself asks for at shutdown thaws Android and shuts it down) or, from an earlier LordOS, the whole
 * unit frozen with systemctl freeze (which systemd refuses to stop: "Cannot stop frozen unit", ~90 s at reboot). */
int droida_running(uid_t uid, int *frozen) {
    char unit[64], p[512];
    if (frozen) *frozen = 0;
    if (droida_unit(uid, unit, sizeof unit)) return 0;
    snprintf(p, sizeof p, "%s/%s", DROIDA_CGROUP, unit);
    struct stat st;
    if (lstat(p, &st) || !S_ISDIR(st.st_mode)) return 0;
    if (frozen) *frozen = freeze_says(unit, "") || freeze_says(unit, "/android");
    return 1;
}

const char *droida_shared_parse(const char *state, size_t len, char *out, size_t n) {
    static const char *const ok[] = { "on", "on readonly", "off limit", "off refused", "off mapfail", "off firstboot", "off lost" };
    if (!out || !n) return "";
    out[0] = 0;
    for (size_t i = 0; state && i < len;) {
        size_t e = i;
        while (e < len && state[e] != '\n') e++;
        if (e - i > 7 && !memcmp(state + i, "shared=", 7)) {
            const char *v = state + i + 7;
            size_t vl = e - i - 7;
            for (size_t k = 0; k < sizeof ok / sizeof ok[0]; k++)
                if (strlen(ok[k]) == vl && !memcmp(v, ok[k], vl) && vl < n) { memcpy(out, v, vl); out[vl] = 0; return out; }
            return out;                             /* anything else: not taken */
        }
        i = e + 1;
    }
    return out;
}

/* the value of the state file's "<key>=" line (exact key), its length in *vl; NULL when there is none */
static const char *state_value(const char *state, size_t len, const char *key, size_t *vl) {
    size_t kl = strlen(key);
    for (size_t i = 0; state && i < len;) {
        size_t e = i;
        while (e < len && state[e] != '\n') e++;
        if (e - i > kl && !memcmp(state + i, key, kl) && state[i + kl] == '=') { *vl = e - i - kl - 1; return state + i + kl + 1; }
        i = e + 1;
    }
    return NULL;
}

int droida_ready_parse(const char *state, size_t len) {
    size_t vl = 0;
    const char *v = state_value(state, len, "launcher_s", &vl);
    if (!v || !vl || vl > 12) return 0;
    int digits = 0, dot = 0;
    for (size_t i = 0; i < vl; i++) {                /* [0-9]+(.[0-9]+)?: lord-droid writes -1.00 until it is up */
        if (v[i] >= '0' && v[i] <= '9') digits++;
        else if (v[i] == '.' && digits && !dot) dot = 1;
        else return 0;
    }
    return digits > 0 && v[vl - 1] != '.';
}

const char *droida_busy_parse(const char *state, size_t len, char *out, size_t n) {
    static const char *const ok[] = { "install" };
    if (!out || !n) return "";
    out[0] = 0;
    size_t vl = 0;
    const char *v = state_value(state, len, "busy", &vl);
    for (size_t k = 0; v && k < sizeof ok / sizeof ok[0]; k++)
        if (strlen(ok[k]) == vl && !memcmp(v, ok[k], vl) && vl < n) { memcpy(out, v, vl); out[vl] = 0; break; }
    return out;
}

int droida_launchfail_parse(const char *state, size_t len, char *pkg, size_t pn, long long *at) {
    if (pkg && pn) pkg[0] = 0;
    if (at) *at = 0;
    if (!pkg || pn < 2 || !at) return 0;
    size_t vl = 0;
    const char *v = state_value(state, len, "launch_failed", &vl);
    if (!v || !vl) return 0;
    const char *sp = memchr(v, ' ', vl);
    if (!sp) return 0;
    size_t pl = (size_t)(sp - v), dl = vl - pl - 1;
    if (!pl || pl > DROIDA_APP_PKG_MAX || pl >= pn || !dl || dl > 12 || v[pl + 1] == '0' || memchr(v, 0, pl)) return 0;
    long long t = 0;
    for (size_t i = 0; i < dl; i++) {
        char ch = v[pl + 1 + i];
        if (ch < '0' || ch > '9') return 0;
        t = t * 10 + (ch - '0');
    }
    char p[DROIDA_APP_PKG_MAX + 1];
    memcpy(p, v, pl);
    p[pl] = 0;
    if (!droidicon_pkg_ok(p)) return 0;
    memcpy(pkg, p, pl + 1);
    *at = t;
    return 1;
}

/* the person's state file (DROIDA_RUN/<uid>/state, root's, regular, never through a link) into buf; its length or -1 */
static ssize_t state_read(uid_t uid, char *buf, size_t n) {
    char p[512];
    if (!droida_uid_ok(uid)) return -1;
    snprintf(p, sizeof p, "%s/%u/state", DROIDA_RUN, (unsigned)uid);
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    ssize_t k = -1;
#ifdef DROIDA_TEST
    const uid_t owner = getuid();                   /* the tests' fakes are the tester's */
#else
    const uid_t owner = 0;                          /* lord-droid (root) writes it */
#endif
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == owner) k = read(fd, buf, n);
    close(fd);
    return k;
}

const char *droida_shared(uid_t uid, char *out, size_t n) {
    char buf[4096];
    if (out && n) out[0] = 0;
    if (!out || !n) return "";
    ssize_t k = state_read(uid, buf, sizeof buf);
    return k > 0 ? droida_shared_parse(buf, (size_t)k, out, n) : out;
}

void droida_state(uid_t uid, char *shared, size_t sn, int *ready, char *busy, size_t bn) {
    char buf[4096];
    if (shared && sn) shared[0] = 0;
    if (busy && bn) busy[0] = 0;
    *ready = 0;
    ssize_t k = state_read(uid, buf, sizeof buf);
    if (k <= 0) return;
    droida_shared_parse(buf, (size_t)k, shared, sn);
    droida_busy_parse(buf, (size_t)k, busy, bn);
    *ready = droida_ready_parse(buf, (size_t)k);
}

int droida_launchfail(uid_t uid, char *pkg, size_t pn, long long *at) {
    char buf[4096];
    if (pkg && pn) pkg[0] = 0;
    if (at) *at = 0;
    ssize_t k = state_read(uid, buf, sizeof buf);
    return k > 0 ? droida_launchfail_parse(buf, (size_t)k, pkg, pn, at) : 0;
}

/* [0-9]+(.[0-9]+)*, 1..DROIDA_VER_MAX characters, copied into out (DROIDA_VER_MAX + 1); 1 or 0 */
static int version_take(const char *v, size_t vl, char *out) {
    if (!v || !vl || vl > DROIDA_VER_MAX || v[0] == '.' || v[vl - 1] == '.') return 0;
    for (size_t i = 0; i < vl; i++) {
        if (v[i] == '.') { if (i + 1 < vl && v[i + 1] == '.') return 0; }
        else if (v[i] < '0' || v[i] > '9') return 0;
    }
    memcpy(out, v, vl);
    out[vl] = 0;
    return 1;
}

int droida_image_version_parse(const char *rec, size_t len, unsigned long long ino, unsigned long long size,
                               long long mtime, long nsec, DroidaVersion *v) {
    if (!v) return 0;
    memset(v, 0, sizeof *v);
    if (!rec || memchr(rec, 0, len)) return 0;
    char stamp[96];
    size_t vl = 0;
    int sl = snprintf(stamp, sizeof stamp, "%llu %llu %lld.%09ld", ino, size, mtime, nsec);
    const char *s = state_value(rec, len, "system", &vl);
    if (sl <= 0 || !s || vl != (size_t)sl || memcmp(s, stamp, vl)) return 0;       /* another image than this one */
    DroidaVersion t;
    memset(&t, 0, sizeof t);
    const char *a = state_value(rec, len, "android", &vl);
    if (!a || !version_take(a, vl, t.android)) return 0;
    /* LordOS's own build number: [0-9]+[a-z]?, at most DROIDA_IMAGE_BUILD_MAX */
    const char *im = state_value(rec, len, "image", &vl);
    if (im) {
        size_t d = 0;
        while (d < vl && im[d] >= '0' && im[d] <= '9') d++;
        if (!vl || vl > DROIDA_IMAGE_BUILD_MAX || !d || (d != vl && (d + 1 != vl || im[d] < 'a' || im[d] > 'z'))) return 0;
        memcpy(t.image, im, vl);
    }
    const char *l = state_value(rec, len, "lineage", &vl);
    if (l && !version_take(l, vl, t.lineage)) return 0;
    const char *b = state_value(rec, len, "build", &vl);
    if (b) {
        if (vl != 8) return 0;
        for (size_t i = 0; i < 8; i++) if (b[i] < '0' || b[i] > '9') return 0;
        memcpy(t.day, b, 8);
    }
    *v = t;
    return 1;
}

int droida_image_version(DroidaVersion *v) {
    if (!v) return 0;
    memset(v, 0, sizeof *v);
    struct stat is, rs;
    if (stat(DROIDA_VAR "/images/system.img", &is) || !S_ISREG(is.st_mode) || !DROIDA_ROOT_OK(is)) return 0;
    int fd = open(DROIDA_VAR "/" DROIDA_IMAGE_INFO, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    char buf[1024];
    ssize_t k = -1;
    if (!fstat(fd, &rs) && S_ISREG(rs.st_mode) && DROIDA_ROOT_OK(rs) && rs.st_size > 0 && rs.st_size < (off_t)sizeof buf)
        k = read(fd, buf, sizeof buf);
    close(fd);
    if (k <= 0 || k >= (ssize_t)sizeof buf) return 0;
    return droida_image_version_parse(buf, (size_t)k, (unsigned long long)is.st_ino, (unsigned long long)is.st_size,
                                      (long long)is.st_mtim.tv_sec, is.st_mtim.tv_nsec, v);
}

int droida_others_running(uid_t uid) {
    DIR *d = opendir(DROIDA_CGROUP);
    if (!d) return 0;
    int found = 0;
    for (struct dirent *e; !found && (e = readdir(d));) {
        unsigned u = 0;
        char tail[16] = "";
        if (sscanf(e->d_name, "lordos-android-%u.%15s", &u, tail) == 2 && !strcmp(tail, "service") && u != (unsigned)uid) found = 1;
    }
    closedir(d);
    return found;
}

/* the mount a name (or, with "", the descriptor itself) is on; 0 when the kernel doesn't say (then only st_dev counts) */
uint64_t droida_mnt_of(int at, const char *name) {
    struct statx sx;
    if (statx(at, name, AT_SYMLINK_NOFOLLOW | (name[0] ? 0 : AT_EMPTY_PATH), STATX_MNT_ID, &sx) || !(sx.stx_mask & STATX_MNT_ID)) return 0;
    return sx.stx_mnt_id;
}

int droida_rm_tree(int at, const char *name, dev_t dev, uint64_t mnt, int depth) {
    struct stat st;
    if (fstatat(at, name, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    if (st.st_dev != dev) return -1;                         /* another file system mounted here: left alone */
    if (mnt && S_ISDIR(st.st_mode) && droida_mnt_of(at, name) != mnt) return -1;   /* a bind mount, even of the same one */
    if (!S_ISDIR(st.st_mode)) return unlinkat(at, name, 0) && errno != ENOENT ? -1 : 0;
    if (depth > 256) return -1;
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat ds;
    if (fstat(fd, &ds) || ds.st_ino != st.st_ino || ds.st_dev != dev || (mnt && droida_mnt_of(fd, "") != mnt)) { close(fd); return -1; }    /* swapped meanwhile */
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return -1; }
    int bad = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (droida_rm_tree(dirfd(d), e->d_name, dev, mnt, depth + 1)) bad = 1;
    }
    closedir(d);
    if (bad) return -1;
    return unlinkat(at, name, AT_REMOVEDIR) && errno != ENOENT ? -1 : 0;
}

/* ---- running programs ---- */

/* the launcher must be root's, a regular file nobody else can change, and executable */
static int prog_ok(void) {
    struct stat st;
    return !lstat(DROIDA_PROG, &st) && S_ISREG(st.st_mode) && DROIDA_ROOT_OK(st) && (st.st_mode & S_IXUSR);
}

static int systemctl(const char *verb, uid_t uid) {
    char unit[64];
    if (droida_unit(uid, unit, sizeof unit)) return -1;
    const char *const argv[] = { DROIDA_SYSTEMCTL, verb, unit, NULL };
    return admin_run(argv);
}

static int lord_droid(const char *verb, uid_t uid, const DroidaStart *st, int microg) {
    char u[16];
    snprintf(u, sizeof u, "%u", (unsigned)uid);
    const char *render = st ? st->render : NULL;
    int mic = st ? st->mic : 0;
    const char *argv[16];
    int k = 0;
    argv[k++] = DROIDA_PROG;
    argv[k++] = verb;
    if (!strcmp(verb, "start")) {
        argv[k++] = "--multiwin";
        if (render && render[0]) { argv[k++] = "--gpu"; argv[k++] = render; }
        if (mic) argv[k++] = "--mic";
        if (microg) argv[k++] = "--microg";
        /* the person's language and time zone for Android's boot properties (its very first boot comes up in them, QA
         * 2026-12-13 B12): only to a lord-droid that knows the options (droida_prog_locale: its caps line or its usage text; an older one refuses an
         * option it doesn't know and nothing would start) */
        if (st && (st->locale[0] || st->tz[0]) && droida_prog_locale(DROIDA_PROG)) {
            if (st->locale[0]) { argv[k++] = "--locale"; argv[k++] = st->locale; }
            if (st->tz[0]) { argv[k++] = "--tz"; argv[k++] = st->tz; }
        }
    }
    argv[k++] = u;
    argv[k] = NULL;
    return admin_run(argv);
}

/* ---- X1: binder ---- */

/* the three nodes: character devices, root's, nobody else may open them (a Waydroid run made them 0666: put back) */
static int binder_nodes(void) {
    static const char *const nodes[] = { "binder", "hwbinder", "vndbinder", NULL };
    int dfd = open(DROIDA_DEV, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dfd < 0) return -1;
    int bad = 0;
    for (int i = 0; nodes[i]; i++) {
        struct stat st;
        if (fstatat(dfd, nodes[i], &st, AT_SYMLINK_NOFOLLOW) || !DROIDA_NODE_OK(st)) { bad = 1; continue; }
        if (st.st_uid != DROIDA_ROOT_UID || (st.st_mode & 077)) {
            if (fchmodat(dfd, nodes[i], 0600, 0) || (st.st_uid != DROIDA_ROOT_UID && fchownat(dfd, nodes[i], DROIDA_ROOT_UID, 0, AT_SYMLINK_NOFOLLOW))) bad = 1;
            else admin_log("android.binderTightened", "node", nodes[i], NULL);
        }
    }
    close(dfd);
    return bad ? -1 : 0;
}

/* 0 ready; -1 modprobe failed (code set); -2 the nodes aren't right */
static int binder_load(void) {
    if (binder_nodes() == 0) return 0;
    const char *const b[] = { DROIDA_MODPROBE, "binder_linux", "devices=binder,hwbinder,vndbinder", NULL };
    const char *const n[] = { DROIDA_MODPROBE, "-a", "ip6_tables", "ip6table_filter", "ip6table_mangle", "ip6table_raw", "dummy", NULL };
    if (admin_run(b)) return -1;
    if (admin_run(n)) return -1;
    return binder_nodes() ? -2 : 0;
}

/* (2026-12-08, review of PR #384) LordOS's Android images and lordos-bridge-android are x86-64 only for now: on any
 * other machine the binder, the images and the start are refused here too, not only by Settings */
#ifdef DROIDA_TEST
const char *droida_test_machine = "x86_64";
#endif
int droida_arch_ok(void) {
#ifdef DROIDA_TEST
    return !strcmp(droida_test_machine, "x86_64");
#else
    struct utsname u;
    return !uname(&u) && !strcmp(u.machine, "x86_64");
#endif
}
#define ARCH_GATE() do { if (!droida_arch_ok()) { admin_err("android.unsupportedArch", NULL); return; } } while (0)

void droid_act_binder(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)arg;
    ARCH_GATE();
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    int b = binder_load();
    if (b == -1) admin_err("android.binderFailed", NULL);
    else if (b) admin_err("android.binderMissing", NULL);
    else admin_ok("android.binderReady", NULL);
}

/* ---- X2: images ---- */

/* root's folder for the images, made if missing: a directory root owns that nobody else may write */
static int root_dir_at(int parent, const char *name) {
    if (mkdirat(parent, name, 0755) && errno != EEXIST) return -1;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || !DROIDA_ROOT_OK(st))) { close(fd); return -1; }
    return fd;
}
static int images_dir(void) {
    char parent[sizeof DROIDA_VAR];
    snprintf(parent, sizeof parent, "%s", DROIDA_VAR);
    char *slash = strrchr(parent, '/');
    if (!slash || slash == parent) return -1;
    *slash = 0;
    if (mkdir(parent, 0755) && errno != EEXIST) return -1;
    int pfd = open(parent, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);      /* /var/lib/lordos: the package's */
    if (pfd < 0) return -1;
    int vfd = root_dir_at(pfd, slash + 1);
    close(pfd);
    if (vfd < 0) return -1;
    int ifd = root_dir_at(vfd, "images");
    close(vfd);
    return ifd;
}

/* the whole small file (≤ cap) into buf; its length, or -1 */
static ssize_t read_small(int fd, char *buf, size_t cap) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (size_t)st.st_size >= cap) return -1;
    size_t n = 0;
    for (ssize_t k; n < cap - 1 && (k = read(fd, buf + n, cap - 1 - n)) != 0;) {
        if (k < 0) { if (errno == EINTR) continue; return -1; }
        n += (size_t)k;
    }
    if (n != (size_t)st.st_size) return -1;
    buf[n] = 0;
    return (ssize_t)n;
}

/* As the person (their file-system ids): the staging folder, walked from their home one name at a time without links,
 * and the three files in it. Every descriptor opened O_NONBLOCK (a FIFO doesn't hang the helper); -1 on any failure. */
static int open_staged(const AdminReq *r, const char *file, int *sums, int *sig, int *img) {
    *sums = *sig = *img = -1;
    setfsgid(r->gid);
    setfsuid(r->uid);
    int fd = r->home && r->home[0] == '/' ? open(r->home, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
    char path[] = DROIDA_STAGE;
    for (char *s = path, *e; fd >= 0 && s && *s; s = e ? e + 1 : NULL) {
        e = strchr(s, '/');
        if (e) *e = 0;
        int nfd = openat(fd, s, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(fd);
        fd = nfd;
        struct statfs sf;                                    /* a FUSE file system the person runs could stall root */
        if (fd >= 0 && (fstatfs(fd, &sf) || sf.f_type == 0x65735546)) { close(fd); fd = -1; }
    }
    if (fd >= 0) {
        *sums = openat(fd, DROIDA_SUMS, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        *sig = openat(fd, DROIDA_SIG, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        *img = openat(fd, file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        close(fd);
    }
    setfsuid(DROIDA_ROOT_UID);
    setfsgid(0);
    if (*sums >= 0 && *sig >= 0 && *img >= 0) return 0;
    if (*sums >= 0) close(*sums);
    if (*sig >= 0) close(*sig);
    if (*img >= 0) close(*img);
    *sums = *sig = *img = -1;
    return -1;
}

void droid_act_image_install(const AdminReq *r, const char *arg, size_t len) {
    ARCH_GATE();
    int slot = droida_slot(arg, len);
    if (slot < 0) { admin_err("android.badSlot", NULL); return; }
    const char *file = droida_slot_file(slot), *target = droida_slot_target(slot);
    int sfd, gfd, ifd;
    if (open_staged(r, file, &sfd, &gfd, &ifd)) { admin_err("android.noImageFile", "name", file, NULL); return; }
    char *sums = malloc(IMG_SUMS_MAX + 1), sig[IMG_SIG_MAX + 1];
    ssize_t sn = sums ? read_small(sfd, sums, IMG_SUMS_MAX + 1) : -1, gn = read_small(gfd, sig, sizeof sig);
    close(sfd);
    close(gfd);
    uint8_t want[32];
    if (sn < 0 || gn < 0 || img_sig_verify((const uint8_t *)sums, (size_t)sn, sig, (size_t)gn, DROIDA_KEY)) {
        free(sums); close(ifd); admin_err("android.badList", NULL); return;
    }
    int found = img_sums_find(sums, (size_t)sn, file, want);
    free(sums);
    if (found) { close(ifd); admin_err("android.notListed", "name", file, NULL); return; }
    struct stat st;
    if (fstat(ifd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) { close(ifd); admin_err("android.noImageFile", "name", file, NULL); return; }
    uint64_t size = (uint64_t)st.st_size;
    if (size > droida_slot_max(slot)) { close(ifd); admin_err("android.imageTooBig", "name", file, NULL); return; }
    int flags = fcntl(ifd, F_GETFL);
    if (flags >= 0) fcntl(ifd, F_SETFL, flags & ~O_NONBLOCK);
    int dfd = images_dir();
    if (dfd < 0) { close(ifd); admin_err("sys.writeFailed", "path", DROIDA_VAR "/images", NULL); return; }
    /* one writer of the images folder at a time, installs and downloads alike: the temporary name is ours alone */
    int lk = openat(dfd, ".get.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (lk < 0 || flock(lk, LOCK_EX | LOCK_NB)) { if (lk >= 0) close(lk); close(ifd); close(dfd); admin_err("android.imageBusy", NULL); return; }
    char tmp[64];
    snprintf(tmp, sizeof tmp, ".%s.new", target);
    unlinkat(dfd, tmp, 0);
    int ofd = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (ofd < 0) { close(ifd); close(lk); close(dfd); admin_err("sys.writeFailed", "path", DROIDA_VAR "/images", NULL); return; }
    Sha256 h;
    sha256_init(&h);
    enum { BUF = 1 << 20 };
    char *buf = malloc(BUF);
    uint64_t done = 0;
    int bad = !buf, last = -1;
    while (!bad) {
        ssize_t k = read(ifd, buf, BUF);
        if (k < 0) { if (errno == EINTR) continue; bad = 1; break; }
        if (k == 0) break;
        if (done + (uint64_t)k > size) { bad = 2; break; }       /* it grew while copied: not the file that was checked */
        sha256_update(&h, buf, (size_t)k);
        for (ssize_t o = 0; o < k;) {
            ssize_t w = write(ofd, buf + o, (size_t)(k - o));
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) { bad = 1; break; }
            o += w;
        }
        done += (uint64_t)k;
        int pct = (int)(done * 100 / size);
        if (pct != last) { last = pct; admin_say("PROGRESS", "%d", pct); }    /* i18n-ok: parsed by sdk/admin.js */
    }
    free(buf);
    close(ifd);
    uint8_t got[32];
    sha256_final(&h, got);
    if (!bad && done != size) bad = 2;
    if (!bad && memcmp(got, want, 32)) bad = 3;
    if (!bad && (fsync(ofd) || fchmod(ofd, 0644))) bad = 1;
    if (close(ofd)) bad = bad ? bad : 1;
    if (!bad && renameat(dfd, tmp, dfd, target)) bad = 1;
    if (bad) unlinkat(dfd, tmp, 0);
    else fsync(dfd);
    close(lk);
    close(dfd);
    if (bad == 3 || bad == 2) admin_err("android.imageMismatch", "name", file, NULL);
    else if (bad) admin_err("sys.writeFailed", "path", DROIDA_VAR "/images", NULL);
    else admin_ok("android.imageInstalled", "slot", arg, NULL);
}

/* ---- X11: the images from LordOS's own host ----
 *
 * The URL is built here from compiled-in parts only: https://lordos.org/android/<series>/ + SHA256SUMS, SHA256SUMS.sig
 * and the slot's file name. fetch_batch's child (nobody, in the Store's network scope) brings the bytes; root writes
 * them under images/, checks the list's signature with the release key and the image's whole SHA-256 against it, and
 * only then renames it into place. A cut download is continued next time (its .part is kept). */
static void get_progress(uint64_t done, uint64_t total, void *ud) {
    int *last = ud;
    int pct = total ? (int)(done * 100 / total) : 0;
    if (pct == *last) return;
    *last = pct;
    admin_say("PROGRESS", "%d", pct);                   /* i18n-ok: parsed by sdk/admin.js */
}

static int fetch_reason(const FetchItem *it, char *why, size_t n) {
    if (it->status == 404) return 1;                    /* not published (yet) */
    snprintf(why, n, "%s", it->err[0] ? it->err : it->status ? "status" : "connect");
    return 0;
}

static char *read_root_small(const char *path, size_t cap, ssize_t *n) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    char *b = fd >= 0 ? malloc(cap) : NULL;
    struct stat st;
    *n = -1;
    if (b && !fstat(fd, &st) && DROIDA_ROOT_OK(st)) *n = read_small(fd, b, cap);
    if (fd >= 0) close(fd);
    if (*n < 0) { free(b); return NULL; }
    return b;
}

/* X11's leftovers in the images folder, under .get.lock: the list, its signature and an unverified image (".get") are
 * never kept; a cut download (".get.part") only for DROIDA_PART_AGE, so it can be resumed. Links are only unlinked. */
static void images_tidy(int dfd) {
    unlinkat(dfd, ".sums.get", 0);
    unlinkat(dfd, ".sig.get", 0);
    for (int s = 0; s < DROIDA_SLOTS; s++) {
        char n[64];
        snprintf(n, sizeof n, ".%s.get", droida_slot_target(s));
        unlinkat(dfd, n, 0);
        snprintf(n, sizeof n, ".%s.get.part", droida_slot_target(s));
        struct stat st;
        if (!fstatat(dfd, n, &st, AT_SYMLINK_NOFOLLOW) &&
            (!S_ISREG(st.st_mode) || !DROIDA_ROOT_OK(st) || time(NULL) - st.st_mtime > DROIDA_PART_AGE)) unlinkat(dfd, n, 0);
    }
}

/* the space a download of `slot` still needs: its cap less what a kept part already holds, and DROIDA_FREE_KEEP */
static int images_room(int dfd, int slot, uint64_t *need, uint64_t *avail) {
    char n[64];
    snprintf(n, sizeof n, ".%s.get.part", droida_slot_target(slot));
    struct stat st;
    uint64_t have = !fstatat(dfd, n, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) ? (uint64_t)st.st_size : 0;
    uint64_t cap = droida_slot_max(slot);
    *need = (cap > have ? cap - have : 0) + DROIDA_FREE_KEEP;
#ifdef DROIDA_TEST
    *avail = droida_test_avail;                 /* tests/droid_admin_test.c: no real disk of 7 GB needed */
#else
    struct statvfs vf;
    *avail = !fstatvfs(dfd, &vf) ? (uint64_t)vf.f_bavail * vf.f_frsize : 0;
#endif
    return *avail >= *need;
}

void droid_act_image_get(const AdminReq *r, const char *arg, size_t len) {
    (void)r;
    ARCH_GATE();
    int slot = droida_slot(arg, len);
    if (slot < 0) { admin_err("android.badSlot", NULL); return; }
    const char *file = droida_slot_file(slot), *target = droida_slot_target(slot);
    int dfd = images_dir();
    if (dfd < 0) { admin_err("sys.writeFailed", "path", DROIDA_VAR "/images", NULL); return; }
    int lk = openat(dfd, ".get.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (lk < 0 || flock(lk, LOCK_EX | LOCK_NB)) { if (lk >= 0) close(lk); close(dfd); admin_err("android.imageBusy", NULL); return; }
    images_tidy(dfd);
    uint64_t need = 0, avail = 0;
    if (!images_room(dfd, slot, &need, &avail)) {
        close(lk); close(dfd);
        admin_err("android.noSpace", "need", lerr_int((long long)((need + (1ULL << 30) - 1) >> 30)), NULL);   /* GB, rounded up */
        return;
    }
    FetchItem it[2];
    memset(it, 0, sizeof it);
    snprintf(it[0].url, sizeof it[0].url, "%s%s", DROIDA_IMAGE_BASE, DROIDA_SUMS);
    snprintf(it[0].dest, sizeof it[0].dest, "%s/images/.sums.get", DROIDA_VAR);
    it[0].max = IMG_SUMS_MAX;
    snprintf(it[1].url, sizeof it[1].url, "%s%s", DROIDA_IMAGE_BASE, DROIDA_SIG);
    snprintf(it[1].dest, sizeof it[1].dest, "%s/images/.sig.get", DROIDA_VAR);
    it[1].max = IMG_SIG_MAX;
    fetch_batch(it, 2, NULL, NULL);
    char why[200] = "";
    ssize_t sn = -1, gn = -1;
    char *sums = NULL, *sig = NULL;
    int gone = 0;
    for (int i = 0; i < 2 && !why[0] && !gone; i++) if (it[i].status != 200) gone = fetch_reason(&it[i], why, sizeof why);
    if (!gone && !why[0]) {
        sums = read_root_small(it[0].dest, IMG_SUMS_MAX + 1, &sn);
        sig = read_root_small(it[1].dest, IMG_SIG_MAX + 1, &gn);
    }
    unlinkat(dfd, ".sums.get", 0);
    unlinkat(dfd, ".sig.get", 0);
    uint8_t want[32];
    int code = gone ? 1 : why[0] ? 2 : !sums || !sig || img_sig_verify((const uint8_t *)sums, (size_t)sn, sig, (size_t)gn, DROIDA_KEY) ? 3
             : img_sums_find(sums, (size_t)sn, file, want) ? 4 : 0;
    free(sums);
    free(sig);
    if (code) {
        close(lk); close(dfd);
        if (code == 1) admin_err("android.imagesUnavailable", NULL);
        else if (code == 2) admin_err("android.downloadFailed", "reason", why, NULL);
        else if (code == 3) admin_err("android.badList", NULL);
        else admin_err("android.notListed", "name", file, NULL);
        return;
    }
    FetchItem im;
    memset(&im, 0, sizeof im);
    snprintf(im.url, sizeof im.url, "%s%s", DROIDA_IMAGE_BASE, file);
    snprintf(im.dest, sizeof im.dest, "%s/images/.%s.get", DROIDA_VAR, target);
    im.max = droida_slot_max(slot);
    im.resume = 1;
    int last = -1;
    fetch_batch(&im, 1, get_progress, &last);
    char got_name[64];
    snprintf(got_name, sizeof got_name, ".%s.get", target);
    int bad = 0;
    if (im.status != 200) bad = fetch_reason(&im, why, sizeof why) ? 1 : 2;
    else if (memcmp(im.sha256, want, 32)) bad = 3;
    else {
        struct stat st;
        int fd = openat(dfd, got_name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || fchmod(fd, 0644) || fsync(fd) || renameat(dfd, got_name, dfd, target)) bad = 4;
        if (fd >= 0) close(fd);
    }
    if (bad) unlinkat(dfd, got_name, 0);         /* never an unverified image; a cut one stays as .part (images_tidy) */
    if (bad == 3 || bad == 4) {                  /* the wrong bytes: nothing of them is resumed */
        char part[80];
        snprintf(part, sizeof part, "%s.part", got_name);
        unlinkat(dfd, part, 0);
    }
    else fsync(dfd);
    close(lk);
    close(dfd);
    if (bad == 1) admin_err("android.imagesUnavailable", NULL);
    else if (bad == 2) admin_err("android.downloadFailed", "reason", why, NULL);
    else if (bad == 3) admin_err("android.imageMismatch", "name", file, NULL);
    else if (bad) admin_err("sys.writeFailed", "path", DROIDA_VAR "/images", NULL);
    else admin_ok("android.imageInstalled", "slot", arg, NULL);
}

/* both images there, root's regular files */
static int images_ready(void) {
    int dfd = images_dir();
    if (dfd < 0) return 0;
    int ok = 1;
    for (int s = 0; s < DROIDA_SLOTS; s++) {
        struct stat st;
        if (fstatat(dfd, droida_slot_target(s), &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) || !DROIDA_ROOT_OK(st) || st.st_size <= 0) ok = 0;
    }
    close(dfd);
    return ok;
}

/* ---- X3: start, stop; the lifecycle's freeze ---- */

static int person_ok(const AdminReq *r) {
    if (droida_uid_ok(r->uid)) return 1;
    admin_err("android.badPerson", NULL);
    return 0;
}

/* the person's Android is started, stopped or removed by one action at a time (a start never mounts while a removal
 * walks the tree): an exclusive lock on DROIDA_VAR/.<uid>.lock, held until the action ends; -1 if it can't be had */
static int uid_lock(uid_t uid) {
    if (mkdir(DROIDA_VAR, 0755) && errno != EEXIST) return -1;
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (vfd < 0 || fstat(vfd, &st) || !DROIDA_ROOT_OK(st)) { if (vfd >= 0) close(vfd); return -1; }
    char n[32];
    snprintf(n, sizeof n, ".%u.lock", (unsigned)uid);
    int fd = openat(vfd, n, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    close(vfd);
    while (fd >= 0 && flock(fd, LOCK_EX)) if (errno != EINTR) { close(fd); fd = -1; }
    return fd;
}

static int leftover_clear_locked(uid_t uid);      /* below, with the account sweep */
static int thaw_uid(uid_t uid);                   /* below, with the stop */

static void start_locked(const AdminReq *r, const char *arg, size_t len) {
    DroidaStart st;
    if (droida_start_parse(arg, len, &st)) { admin_err("admin.invalidArgument", NULL); return; }
    if (!person_ok(r)) return;
    if (!prog_ok()) { admin_err("android.notInstalled", NULL); return; }
    /* an earlier account's Android with this uid wasn't all removed: the sweep again, or nothing starts */
    if (leftover_clear_locked(r->uid)) { admin_err("android.leftovers", NULL); return; }
    int frozen = 0;
    if (droida_running(r->uid, &frozen)) {
        if (frozen && thaw_uid(r->uid)) { admin_err("android.startFailed", NULL); return; }
        admin_ok("android.running", NULL);
        return;
    }
    if (!images_ready()) { admin_err("android.noImages", NULL); return; }
    int b = binder_load();
    if (b) { admin_err(b == -1 ? "android.binderFailed" : "android.binderMissing", NULL); return; }
    /* M7: microG only from the choice root saved (android-microg), never from the argument; X28: the microphone the
     * same way (android-mic) */
    st.mic = droida_mic(r->uid) == 1;
    if (lord_droid("start", r->uid, &st, droida_microg(r->uid) == 1)) { admin_err("android.startFailed", NULL); return; }
    admin_ok("android.started", NULL);
}
void droid_act_start(const AdminReq *r, const char *arg, size_t len) {
    ARCH_GATE();
    int lk = uid_lock(r->uid);
    if (lk < 0) { admin_err("android.startFailed", NULL); return; }
    start_locked(r, arg, len);
    close(lk);
}

/* 1 while lord-droid installs or removes an app for this person (its state file's busy=install) */
static int install_busy(uid_t uid) {
    char shared[16], busy[16];
    int ready = 0;
    droida_state(uid, shared, sizeof shared, &ready, busy, sizeof busy);
    return busy[0] != 0;
}

/* Android's child cgroup frozen (1) or thawed (0): its cgroup.freeze written by root, the fixed path under the unit's
 * cgroup (the directory is delegated to the container's root, the file stays root's; never a link); 0 or -1 */
static int child_freeze(uid_t uid, int on) {
    char unit[64], p[512];
    if (droida_unit(uid, unit, sizeof unit)) return -1;
    snprintf(p, sizeof p, "%s/%s/android", DROIDA_CGROUP, unit);
    /* the directory opened once (never a link), the file under that fd: no window between the look and the write;
     * O_NONBLOCK and a regular file only (a FIFO planted there off cgroupfs never holds root) */
    int dfd = open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dfd < 0) return -1;
    int fd = openat(dfd, "cgroup.freeze", O_WRONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    close(dfd);
    if (fd < 0) return -1;
    struct stat st;
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && write(fd, on ? "1" : "0", 1) == 1;
    close(fd);
    return ok ? 0 : -1;
}

/* every pause undone: Android's child, and a whole unit frozen by an earlier LordOS (systemctl thaw); 0 or -1 */
static int thaw_uid(uid_t uid) {
    char unit[64];
    if (droida_unit(uid, unit, sizeof unit)) return -1;
    int bad = 0;
    if (freeze_says(unit, "") && systemctl("thaw", uid)) bad = 1;
    if (freeze_says(unit, "/android") && child_freeze(uid, 0)) bad = 1;
    return bad ? -1 : 0;
}

/* thaw (a frozen Android can't shut down), then lord-droid stop; 0 or -1 */
static int stop_uid(uid_t uid) {
    int frozen = 0;
    if (!droida_running(uid, &frozen)) return 0;
    if (frozen) thaw_uid(uid);
    /* the launcher's own stop; without it (the package went away under a running Android) the unit itself */
    int rc = prog_ok() ? lord_droid("stop", uid, NULL, 0) : systemctl("stop", uid);
    return rc ? -1 : 0;
}

void droid_act_stop(const AdminReq *r, const char *arg, size_t len) {
    (void)arg;
    if (len) { admin_err("admin.invalidArgument", NULL); return; }
    if (!person_ok(r)) return;
    /* an app being installed or removed (lord-droid's busy=install): the Store's job ends first, as the idle lifecycle
     * waits for it too (androidsys.js); the logout sweep and android-remove (under the person's lock) still stop it */
    if (install_busy(r->uid)) { admin_err("android.busy", NULL); return; }
    if (stop_uid(r->uid)) admin_err("android.stopFailed", NULL);
    else admin_ok("android.stopped", NULL);
}

void droid_act_freeze(const AdminReq *r, const char *arg, size_t len) {
    int on = droida_onoff(arg, len);
    if (on < 0) { admin_err("admin.invalidArgument", NULL); return; }
    if (!person_ok(r)) return;
    int frozen = 0;
    if (!droida_running(r->uid, &frozen)) { admin_err("android.notRunning", NULL); return; }
    if (on && !frozen && install_busy(r->uid)) { admin_err("android.busy", NULL); return; }     /* thawing is never refused */
    /* Android's own child only (never systemctl freeze of the unit: systemd won't stop a frozen unit, so a reboot or
     * logout with Android paused waited ~90 s for the final kill, ws244 e2e) */
    if (frozen != on && (on ? child_freeze(r->uid, 1) : thaw_uid(r->uid))) { admin_err("android.freezeFailed", NULL); return; }
    admin_ok(on ? "android.frozen" : "android.thawed", NULL);
}

/* ---- X28: the microphone ---- */

static int choice_write(const AdminReq *r, const char *word, int on);
/* X28 (2026-12-21, Claude Security F1): the person's microphone choice is root's, as microG's: saved first, whether
 * Android runs or not (DROIDA_VAR/.<uid>.mic, read by android-start itself), then applied to a running Android */
static void mic_locked(const AdminReq *r, int on) {
    if (!person_ok(r)) return;
    if (choice_write(r, "mic", on)) { admin_err("android.micFailed", NULL); return; }
    /* a running Android whose launcher can't be run (gone, or not root's) is never told "done": the choice is saved,
     * but its microphone may still be attached */
    if (droida_running(r->uid, NULL) && (!prog_ok() || lord_droid(on ? "mic-on" : "mic-off", r->uid, NULL, 0))) {
        admin_err("android.micFailed", NULL);
        return;
    }
    admin_ok(on ? "android.micOn" : "android.micOff", NULL);
}
void droid_act_mic(const AdminReq *r, const char *arg, size_t len) {
    int on = droida_onoff(arg, len);
    if (on < 0) { admin_err("admin.invalidArgument", NULL); return; }
    if (!droida_uid_ok(r->uid)) { admin_err("android.badPerson", NULL); return; }
    int lk = uid_lock(r->uid);
    if (lk < 0) { admin_err("android.micFailed", NULL); return; }
    mic_locked(r, on);
    close(lk);
}

/* ---- M7: microG (LordOS-bridge docs/proto/microg-eval.md §5) ---- */

/* ".<uid>.<word>": a choice of the person's that root keeps in DROIDA_VAR (microg, mic) */
static int choice_name(uid_t uid, const char *word, char *out, size_t n) {
    if (!droida_uid_ok(uid)) return -1;
    int w = snprintf(out, n, ".%u.%s", (unsigned)uid, word);
    return w < 0 || (size_t)w >= n ? -1 : 0;
}
int droida_microg_name(uid_t uid, char *out, size_t n) { return choice_name(uid, "microg", out, n); }
int droida_mic_name(uid_t uid, char *out, size_t n) { return choice_name(uid, "mic", out, n); }

/* 1: the person's saved choice is on (DROIDA_VAR/.<uid>.microg is root's regular file, nobody else may write it, and
 * it says exactly "1\n"); 0: off (no such file); -1: something else is there (treated as off by every caller) */
static int choice_read(uid_t uid, const char *word) {
    char n[32];
    if (choice_name(uid, word, n, sizeof n)) return -1;
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (vfd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    int r = -1;
    if (!fstat(vfd, &st) && DROIDA_ROOT_OK(st)) {
        int fd = openat(vfd, n, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) r = errno == ENOENT ? 0 : -1;
        else {
            char b[4];
            if (!fstat(fd, &st) && S_ISREG(st.st_mode) && DROIDA_ROOT_OK(st) && st.st_size == 2 &&
                pread(fd, b, sizeof b, 0) == 2 && b[0] == '1' && b[1] == '\n') r = 1;
            close(fd);
        }
    }
    close(vfd);
    return r;
}
int droida_microg(uid_t uid) { return choice_read(uid, "microg"); }
int droida_mic(uid_t uid) { return choice_read(uid, "mic"); }

/* on: the choice written as root's file, group the person's (0640: lord.android.state() reads it as the person, other
 * people can't see who turned microG on), through a temporary name and a rename; off: removed; the folder is synced
 * so an "off" survives a crash. Android isn't touched: ro.lordos.microg is read at boot, so the
 * choice applies at the next android-start (Settings restarts Android after asking). */
/* writes (on) or removes (off) the person's choice DROIDA_VAR/.<uid>.<word>: 0 done, -1 not */
static int choice_write(const AdminReq *r, const char *word, int on) {
    char n[32], tmp[40];
    if (choice_name(r->uid, word, n, sizeof n)) return -1;
    snprintf(tmp, sizeof tmp, "%s.new", n);
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (vfd < 0 || fstat(vfd, &st) || !DROIDA_ROOT_OK(st)) {
        if (vfd >= 0) close(vfd);
        return -1;
    }
    int bad = 0;
    unlinkat(vfd, tmp, 0);
    if (on) {
        int fd = openat(vfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        bad = fd < 0 || fchown(fd, (uid_t)-1, r->gid) || fchmod(fd, 0640) || write(fd, "1\n", 2) != 2 || fsync(fd);
        if (fd >= 0) close(fd);
        if (bad || renameat(vfd, tmp, vfd, n)) { unlinkat(vfd, tmp, 0); bad = 1; }
    } else if (unlinkat(vfd, n, 0) && errno != ENOENT) bad = 1;
    if (fsync(vfd)) bad = 1;
    close(vfd);
    return bad ? -1 : 0;
}
static void microg_locked(const AdminReq *r, const char *arg, size_t len) {
    int on = droida_onoff(arg, len);
    if (on < 0) { admin_err("admin.invalidArgument", NULL); return; }
    if (!person_ok(r)) return;
    if (on && leftover_clear_locked(r->uid)) { admin_err("android.leftovers", NULL); return; }
    if (choice_write(r, "microg", on)) { admin_err("android.microgFailed", NULL); return; }
    admin_ok(on ? "android.microgOn" : "android.microgOff", NULL);
}
void droid_act_microg(const AdminReq *r, const char *arg, size_t len) {
    if (droida_onoff(arg, len) < 0) { admin_err("admin.invalidArgument", NULL); return; }
    if (!droida_uid_ok(r->uid)) { admin_err("android.badPerson", NULL); return; }
    int lk = uid_lock(r->uid);
    if (lk < 0) { admin_err("android.microgFailed", NULL); return; }
    microg_locked(r, arg, len);
    close(lk);
}

/* ---- X5: remove ---- */

static void remove_locked(const AdminReq *r, const char *arg, size_t len) {
    int all = droida_remove_arg(arg, len);
    if (all < 0) { admin_err("admin.invalidArgument", NULL); return; }
    if (!person_ok(r)) return;
    if (all && !r->admin) { admin_err("admin.notAdmin", "user", r->user ? r->user : "", NULL); return; }
    if (all && droida_others_running(r->uid)) { admin_err("android.othersRunning", NULL); return; }
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (vfd < 0) {
        if (errno != ENOENT) { admin_err("android.removeFailed", NULL); return; }
        if (stop_uid(r->uid)) { admin_err("android.stopFailed", NULL); return; }
        admin_ok("android.removed", NULL);
        return;
    }
    struct stat st;
    int bad = fstat(vfd, &st) || !DROIDA_ROOT_OK(st);
    /* M7: the microG choice goes first, whatever happens to the stop and the data after it */
    char mg[32];
    if (!bad && droida_microg_name(r->uid, mg, sizeof mg) == 0 && unlinkat(vfd, mg, 0) && errno != ENOENT) bad = 1;
    if (!bad && droida_mic_name(r->uid, mg, sizeof mg) == 0 && unlinkat(vfd, mg, 0) && errno != ENOENT) bad = 1;
    if (!bad && fsync(vfd)) bad = 1;
    if (stop_uid(r->uid)) { close(vfd); admin_err("android.stopFailed", NULL); return; }
    char u[16];
    snprintf(u, sizeof u, "%u", (unsigned)r->uid);
    uint64_t mnt = bad ? 0 : droida_mnt_of(vfd, "");
    if (!bad && droida_rm_tree(vfd, u, st.st_dev, mnt, 0)) bad = 1;
    if (!bad && all && droida_rm_tree(vfd, "images", st.st_dev, mnt, 0)) bad = 1;
    close(vfd);
    if (bad) admin_err("android.removeFailed", NULL);
    else admin_ok("android.removed", NULL);
}
void droid_act_remove(const AdminReq *r, const char *arg, size_t len) {
    int lk = uid_lock(r->uid);
    if (lk < 0) { admin_err("android.removeFailed", NULL); return; }
    remove_locked(r, arg, len);
    close(lk);
}

/* ---- an account goes, or a new one gets a uid that was used before ----
 * A uid that comes back must not inherit the earlier person's Android: their microG choice (a consent to a signature-trust
 * rule) and their Android data. Called by the admin helper's user-del (after a successful userdel, the session ended first, for "keep files" too: the data
 * under /var/lib is Android's, not the home's) and user-add (after useradd: leftovers of an account removed outside
 * LordOS). The choice goes first, then Android is stopped and its data removed (links never followed, one file system),
 * under the person's lock (its file is kept). Nothing is asked: fixed paths, the uid from passwd, never an argument. 0, or -1 when
 * something stayed (logged) */
/* The sweep itself, under the person's lock, in root's DROIDA_VAR (vfd, its stat vst): 0 everything gone, -1 not */
static int sweep_locked(int vfd, const struct stat *vst, uid_t uid) {
    int bad = 0;
    char mg[32], u[16];
    if (droida_microg_name(uid, mg, sizeof mg) == 0 && unlinkat(vfd, mg, 0) && errno != ENOENT) bad = 1;
    if (droida_mic_name(uid, mg, sizeof mg) == 0 && unlinkat(vfd, mg, 0) && errno != ENOENT) bad = 1;
    fsync(vfd);
    if (stop_uid(uid) && systemctl("stop", uid)) bad = 1;      /* the launcher's stop, else the unit itself */
    if (droida_running(uid, NULL)) bad = 1;
    snprintf(u, sizeof u, "%u", (unsigned)uid);
    struct stat ds;
    if (!bad && !fstatat(vfd, u, &ds, AT_SYMLINK_NOFOLLOW) && droida_rm_tree(vfd, u, vst->st_dev, droida_mnt_of(vfd, ""), 0)) bad = 1;
    return bad ? -1 : 0;
}

/* Fail closed (security review of PR #418): a sweep that didn't finish leaves root's marker DROIDA_VAR/.<uid>.leftover
 * (0600), and while it is there nothing of that uid's Android runs or changes: android-start and android-microg on try
 * the sweep again first (and go on only when it finishes), the Store's install and removal refuse. */
int droida_leftover_name(uid_t uid, char *out, size_t n) {
    if (!droida_uid_ok(uid)) return -1;
    int w = snprintf(out, n, ".%u.leftover", (unsigned)uid);
    return w < 0 || (size_t)w >= n ? -1 : 0;
}
static int leftover_at(int vfd, uid_t uid) {
    char n[32];
    struct stat st;
    if (droida_leftover_name(uid, n, sizeof n)) return 1;
    if (!fstatat(vfd, n, &st, AT_SYMLINK_NOFOLLOW)) return 1;   /* any kind of entry there counts */
    return errno == ENOENT ? 0 : 1;
}
static int leftover_set(int vfd, uid_t uid, int on) {
    char n[32];
    if (droida_leftover_name(uid, n, sizeof n)) return -1;
    if (!on) { int r = unlinkat(vfd, n, 0) && errno != ENOENT ? -1 : 0; fsync(vfd); return r; }
    int fd = openat(vfd, n, O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int r = fchmod(fd, 0600) || fsync(fd) ? -1 : 0;
    close(fd);
    fsync(vfd);
    return r;
}
/* 1 when the uid's marker is there (or DROIDA_VAR can't be read: fail closed), 0 when not, or when there's no DROIDA_VAR */
int droida_leftover(uid_t uid) {
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (vfd < 0) return errno == ENOENT ? 0 : 1;
    struct stat st;
    int r = fstat(vfd, &st) || !DROIDA_ROOT_OK(st) ? 1 : leftover_at(vfd, uid);
    close(vfd);
    return r;
}
/* under the person's lock: the marker there → the sweep again; 0 when nothing is left (marker gone), -1 still left */
static int leftover_clear_locked(uid_t uid) {
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (vfd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    int r = -1;
    if (!fstat(vfd, &st) && DROIDA_ROOT_OK(st)) {
        if (!leftover_at(vfd, uid)) r = 0;
        else if (!sweep_locked(vfd, &st, uid) && !leftover_set(vfd, uid, 0)) {
            r = 0;
            fprintf(stderr, "admin: the Android data left by an earlier account with uid %u is now removed\n", (unsigned)uid);
        }
    }
    close(vfd);
    return r;
}

int droid_user_gone(uid_t uid) {
    if (!droida_uid_ok(uid)) return 0;
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (vfd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    if (fstat(vfd, &st) || !DROIDA_ROOT_OK(st)) { close(vfd); return -1; }
    int lk = uid_lock(uid);
    int bad = lk < 0 || sweep_locked(vfd, &st, uid);
    /* fail closed: the marker stays until a sweep finishes (android-start and android-microg try again) */
    if (leftover_set(vfd, uid, bad) && !bad) bad = 1;
    if (lk >= 0) close(lk);                     /* the lock file stays: unlinking it would split later lockers */
    close(vfd);
    if (bad) fprintf(stderr, "admin: the Android data of uid %u could not all be removed (marked; nothing of it runs until it is)\n", (unsigned)uid);
    return bad ? -1 : 0;
}

/* ---- the session ends ---- */

void droid_session_sweep(uid_t uid) {
    if (!droida_uid_ok(uid) || !droida_running(uid, NULL)) return;
    /* a grandchild nobody waits for: Android takes up to its TimeoutStopSec to shut down, and the helper may be on its way
     * out (its own children get SIGTERM when it dies; this one is reparented first) */
    pid_t p = fork();
    if (p == 0) {
        if (fork() != 0) _exit(0);
        setsid();
        prctl(PR_SET_PDEATHSIG, 0);
        signal(SIGTERM, SIG_DFL);
        syscall(SYS_close_range, 3, ~0u, 0);
        int null = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); }
        stop_uid(uid);
        _exit(0);
    }
    if (p > 0) while (waitpid(p, NULL, 0) < 0 && errno == EINTR) {}
}

/* ---- the Store's Android apps (2026-12-08; LordOS-bridge docs/proto/store-install-design.md option A, hardening (i)) ----
 * android-app-install <pkg> <versionCode> <size> <sha256> and android-app-remove <pkg>. lord-server downloaded and checked
 * the APK (the signed index's size, SHA-256 and signer) into the person's store/apk/; root takes it from there as the
 * person, reads it once into a sealed memfd while hashing, has lord-fdroid read that copy's package and versionCode
 * (as the person, sandboxed), and hands the same sealed memfd to lord-droid on stdin. Android itself checks the APK's signature. */
#include "../media/droidiconchk.h"
#include <grp.h>
#include <poll.h>
#include <sys/mman.h>

#ifdef DROIDA_TEST
#define DROIDA_FDROID     "build/droida/bin/lord-fdroid"
#define DROIDA_PERSON_UID(r) getuid()                       /* the tests' files are their own */
#else
#define DROIDA_FDROID     "/usr/lib/lordos/bin/lord-fdroid"
#define DROIDA_PERSON_UID(r) ((r)->uid)
#endif
#define DROIDA_APK_DIR    ".local/share/lordos/android/store/apk"
#define DROIDA_APK_MAX    2147483648LL

static int app_pkg_ok(const char *p) { return droidicon_pkg_ok(p) && strlen(p) <= DROIDA_APP_PKG_MAX; }

/* a decimal number without sign or leading zero, lo..hi; -1 otherwise */
static long long app_num(const char *s, size_t n, long long lo, long long hi) {
    if (!n || n > 19 || s[0] == '0') return -1;
    unsigned long long v = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        v = v * 10 + (unsigned)(s[i] - '0');
    }
    if (v > (unsigned long long)hi || v < (unsigned long long)lo) return -1;
    return (long long)v;
}

int droida_app_install_arg(const char *arg, size_t len, char pkg[DROIDA_APP_PKG_MAX + 1], long long *code, long long *size,
                           char sha[65]) {
    const char *w[4];
    size_t wl[4];
    int k = 0;
    size_t i = 0;
    if (!arg || !len || len > DROIDA_APP_PKG_MAX + 1 + 19 + 1 + 10 + 1 + 64) return -1;
    while (i < len) {
        if (k == 4) return -1;
        size_t s = i;
        while (i < len && arg[i] != ' ') i++;
        if (i == s) return -1;                              /* two spaces, or a leading one */
        w[k] = arg + s;
        wl[k++] = i - s;
        if (i < len && ++i == len) return -1;               /* a trailing space */
    }
    if (k != 4 || wl[0] > DROIDA_APP_PKG_MAX || wl[3] != 64) return -1;
    memcpy(pkg, w[0], wl[0]);
    pkg[wl[0]] = 0;
    if (strlen(pkg) != wl[0] || !app_pkg_ok(pkg)) return -1;
    *code = app_num(w[1], wl[1], 1, 0x7fffffffffffffffLL);
    *size = app_num(w[2], wl[2], 1, DROIDA_APK_MAX);
    if (*code < 0 || *size < 0) return -1;
    for (int j = 0; j < 64; j++) {
        char c = w[3][j];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return -1;
        sha[j] = c;
    }
    sha[64] = 0;
    return 0;
}

int droida_app_remove_arg(const char *arg, size_t len, char pkg[DROIDA_APP_PKG_MAX + 1]) {
    if (!arg || !len || len > DROIDA_APP_PKG_MAX || memchr(arg, 0, len)) return -1;
    memcpy(pkg, arg, len);
    pkg[len] = 0;
    return app_pkg_ok(pkg) ? 0 : -1;
}

int droida_apk_stat_ok(const struct stat *st, uid_t owner, long long size) {
    return S_ISREG(st->st_mode) && st->st_uid == owner && st->st_nlink == 1 && st->st_size == size;
}

static int hex64_ok(const char *s) {
    for (int j = 0; j < 64; j++) if (!((s[j] >= '0' && s[j] <= '9') || (s[j] >= 'a' && s[j] <= 'f'))) return 0;
    return 1;
}

int droida_p_line_ok(const char *out, size_t n, const char *pkg, long long code) {
    /* "P\t<pkg>\t<code>\t<64 hex>\t<minSdk|-1>\t<lineage>\n", nothing else; the lineage: empty, or 1 to
     * DROIDA_LINEAGE_MAX sha256s joined by ',', none twice and none the signer's (only its shape is checked here: the
     * signer was matched against the index by lord-server, this side compares package and versionCode) */
    if (!out || n < 2 || n > DROIDA_P_LINE_MAX || out[n - 1] != '\n' || memchr(out, '\n', n - 1) || memchr(out, 0, n)) return 0;
    char line[DROIDA_P_LINE_MAX];
    memcpy(line, out, n - 1);
    line[n - 1] = 0;
    char *f[6], *p = line;
    int k = 0;
    for (char *t; (t = strsep(&p, "\t"));) { if (k == 6) return 0; f[k++] = t; }
    if (k != 6 || strcmp(f[0], "P") || strcmp(f[1], pkg)) return 0;
    if (app_num(f[2], strlen(f[2]), 1, 0x7fffffffffffffffLL) != code) return 0;
    if (strlen(f[3]) != 64 || !hex64_ok(f[3])) return 0;
    if (strcmp(f[4], "-1") && app_num(f[4], strlen(f[4]), 1, 10000) <= 0) return 0;
    size_t ln = strlen(f[5]);
    if (!ln) return 1;
    if (ln % 65 != 64 || ln > DROIDA_LINEAGE_MAX * 65 - 1) return 0;
    for (size_t i = 0; i < ln; i += 65) {
        if (!hex64_ok(f[5] + i) || (i + 64 < ln && f[5][i + 64] != ',') || !strncmp(f[5] + i, f[3], 64)) return 0;
        for (size_t j = 0; j < i; j += 65) if (!strncmp(f[5] + i, f[5] + j, 64)) return 0;
    }
    return 1;
}

/* ---- microG's two packages (LordOS-bridge docs/proto/microg-eval.md M2; approved 2026-12-08) ---- */
int droida_microg_pkg(const char *pkg) {
    return pkg && (!strcmp(pkg, "com.google.android.gms") || !strcmp(pkg, "com.android.vending"));
}

/* the P line's package and signer (after the shape droida_p_line_ok checks for that package and the line's own code)
 * → 1 when they are pkg and cert, else 0 */
int droida_p_signer_is(const char *out, size_t n, const char *pkg, const char *cert) {
    if (!out || n < 2 || n > DROIDA_P_LINE_MAX || !cert || strlen(cert) != 64) return 0;
    char line[DROIDA_P_LINE_MAX];
    memcpy(line, out, n - 1);
    line[n - 1] = 0;
    char *f[6], *p = line;
    int k = 0;
    for (char *t; (t = strsep(&p, "\t"));) { if (k == 6) return 0; f[k++] = t; }
    if (k != 6) return 0;
    long long code = app_num(f[2], strlen(f[2]), 1, 0x7fffffffffffffffLL);
    return code > 0 && droida_p_line_ok(out, n, pkg, code) && !strcmp(f[3], cert);
}

const char *droida_app_answer(int status, int install, int *ok) {
    *ok = status == 0;
    switch (status) {
    case 0: return install ? "android.installed" : "android.removed";
    case 3: return install ? "android.installRefused" : "android.removeRefused";
    case 4: return "android.installUnconfirmed";
    case 5: return "android.notRunning";
    case 6: return "android.busy";
    case 2: return install ? "android.badArgs" : "android.removeFailed";
    case 7: return install ? "android.apkMismatch" : "android.removeFailed";   /* lord-droid's own hash of stdin */
    case -2: return "android.installUnconfirmed";            /* out of time: Android may have it or not */
    default: return install ? "android.installFailed" : "android.removeFailed";
    }
}

/* a fixed program with stdin in_fd, as the person when drop, a clean environment, at most secs; its stdout (≤ cap - 1
 * bytes) into out when out. → its exit status, -2 out of time (killed with its process group), -1 it didn't run */
#ifndef DROIDA_TERM_WAIT_MS
#define DROIDA_TERM_WAIT_MS 5000                            /* after a timeout's SIGTERM, before SIGKILL */
#endif
#ifdef DROIDA_TEST
int droida_test_app_secs;                                   /* the tests' shorter timeout (0: the real one) */
#endif
static int app_run(const char *const argv[], int in_fd, const AdminReq *r, int drop, int secs, char *out, size_t cap, size_t *outn) {
    int pfd[2] = { -1, -1 };
#ifdef DROIDA_TEST
    if (droida_test_app_secs > 0) secs = droida_test_app_secs;
#endif
    if (out && pipe2(pfd, O_CLOEXEC)) return -1;
    pid_t pid = fork();
    if (pid < 0) { if (out) { close(pfd[0]); close(pfd[1]); } return -1; }
    if (pid == 0) {
        setpgid(0, 0);
        /* SIGTERM, not SIGKILL: lord-droid's handler clears busy= and ends its own step group */
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        signal(SIGPIPE, SIG_DFL);
        int null = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (in_fd < 0 || dup2(in_fd, 0) < 0 || dup2(out ? pfd[1] : null, 1) < 0) _exit(126);
        /* a program dropped to the person (lord-fdroid --apk) never writes into root's own stderr */
        if (drop && dup2(null, 2) < 0) _exit(126);
        syscall(SYS_close_range, 3, ~0u, 0);
#ifndef DROIDA_TEST
        if (drop && (setgroups(0, NULL) || setresgid(r->gid, r->gid, r->gid) || setresuid(r->uid, r->uid, r->uid) ||
                     getuid() != r->uid || geteuid() != r->uid)) _exit(126);
#else
        (void)r;
#endif
        if (drop && prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) _exit(126);
        char *const envp[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", NULL };
        execve(argv[0], (char *const *)argv, envp);
        _exit(127);
    }
    setpgid(pid, pid);
    if (out) close(pfd[1]);
    size_t n = 0;
    int status = -1, timed = 0;
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec - t0.tv_sec >= secs) { timed = 1; break; }
        if (out && pfd[0] >= 0) {
            struct pollfd p = { pfd[0], POLLIN, 0 };
            if (poll(&p, 1, 100) > 0) {
                char sink[512];
                ssize_t k = n < cap - 1 ? read(pfd[0], out + n, cap - 1 - n) : read(pfd[0], sink, sizeof sink);
                if (k > 0 && n < cap - 1) n += (size_t)k;
                else if (k == 0 || (k < 0 && errno != EINTR)) { close(pfd[0]); pfd[0] = -1; }
            }
        } else {
            struct timespec ts = { 0, 50 * 1000 * 1000 };
            nanosleep(&ts, NULL);
        }
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
    }
    if (timed) {
        /* SIGTERM first, so lord-droid clears busy= and ends its step group; SIGKILL after DROIDA_TERM_WAIT_MS */
        kill(-pid, SIGTERM);
        kill(pid, SIGTERM);
        int gone = 0;
        for (int waited = 0; waited < DROIDA_TERM_WAIT_MS; waited += 50) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid || (w < 0 && errno != EINTR)) { gone = 1; break; }
            struct timespec ts = { 0, 50 * 1000 * 1000 };
            nanosleep(&ts, NULL);
        }
        kill(-pid, SIGKILL);                                /* what is left of its group */
        if (!gone) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        }
    }
    if (out) {
        if (pfd[0] >= 0) {                                  /* what is left in the pipe */
            for (ssize_t k; n < cap - 1 && (k = read(pfd[0], out + n, cap - 1 - n)) > 0;) n += (size_t)k;
            close(pfd[0]);
        }
        out[n] = 0;
        if (outn) *outn = n;
    }
    if (timed) return -2;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* the person's APK, as the person: their home, then DROIDA_APK_DIR one name at a time without links (no FUSE), then the
 * file O_NOFOLLOW | O_NONBLOCK; -1 when any step fails */
static int open_person_apk(const AdminReq *r, const char *name) {
    setfsgid(r->gid);
    setfsuid(r->uid);
    int fd = r->home && r->home[0] == '/' ? open(r->home, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
    char path[] = DROIDA_APK_DIR;
    for (char *s = path, *e; fd >= 0 && s && *s; s = e ? e + 1 : NULL) {
        e = strchr(s, '/');
        if (e) *e = 0;
        int nfd = openat(fd, s, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(fd);
        fd = nfd;
        struct statfs sf;
        if (fd >= 0 && (fstatfs(fd, &sf) || sf.f_type == 0x65735546)) { close(fd); fd = -1; }
    }
    int f = fd >= 0 ? openat(fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    if (fd >= 0) close(fd);
    setfsuid(DROIDA_ROOT_UID);
    setfsgid(0);
    return f;
}

#ifdef DROIDA_TEST
void (*droida_test_after_copy)(void);                       /* the tests change the person's file here */
#endif

/* The person's file read exactly once, at its given size, into a private memfd while hashing; the memfd sealed against
 * any change (write, shrink, grow, more seals). → the memfd, -1 on a short or longer file, a failure, or another SHA-256.
 * Everything after (lord-fdroid, lord-droid) reads this memfd only, never the person's file again. */
static int app_copy(int in, long long size, const char *sha) {
    int out = memfd_create("lordos-apk", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (out < 0) return -1;
    Sha256 h;
    sha256_init(&h);
    static char buf[1 << 16];
    long long done = 0;
    int bad = 0;
    while (!bad && done < size) {
        size_t want = size - done < (long long)sizeof buf ? (size_t)(size - done) : sizeof buf;
        ssize_t k = pread(in, buf, want, done);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) { bad = 1; break; }
        sha256_update(&h, buf, (size_t)k);
        for (ssize_t o = 0; o < k;) {
            ssize_t w = write(out, buf + o, (size_t)(k - o));
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) { bad = 1; break; }
            o += w;
        }
        done += k;
    }
    char extra;
    if (!bad && pread(in, &extra, 1, done) != 0) bad = 1; /* it grew under us */
    uint8_t d[32];
    char hex[65];
    sha256_final(&h, d);
    hex_encode(d, 32, hex);
    struct stat st;
    if (bad || (sha && strcmp(hex, sha)) || fcntl(out, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) ||
        fstat(out, &st) || st.st_size != size || lseek(out, 0, SEEK_SET) != 0) {
        close(out);
        return -1;
    }
    return out;
}

/* a read-only descriptor of the sealed memfd with its own offset (a new open of it, not a dup) */
static int app_reopen_ro(int mfd) {
    char p[40];
    snprintf(p, sizeof p, "/proc/self/fd/%d", mfd);
    int ro = open(p, O_RDONLY | O_CLOEXEC);
    struct stat a, b;
    if (ro >= 0 && (fstat(ro, &a) || fstat(mfd, &b) || a.st_ino != b.st_ino || a.st_dev != b.st_dev)) { close(ro); ro = -1; }
    return ro;
}

/* admin.log (lord-admin's stderr, lordlog.h): one line per request once its arguments passed, one per answer; the
 * package, the versionCode and the answer's code only (never a path, a hash or a raw argument) */
static void app_log(const AdminReq *r, const char *verb, const char *pkg, long long code, const char *answer) {
    char c[24] = "";
    if (code > 0) snprintf(c, sizeof c, " %lld", code);
    if (answer) fprintf(stderr, "admin: %s android-app-%s %s%s: %s\n", r->user ? r->user : "?", verb, pkg, c, answer);
    else fprintf(stderr, "admin: %s asks android-app-%s %s%s\n", r->user ? r->user : "?", verb, pkg, c);
}

/* → the answer's code; *ok when it is the success one */
static const char *app_install_locked(const AdminReq *r, const char *pkg, long long code, long long size, const char *sha, int *ok) {
    char name[DROIDA_APP_PKG_MAX + 32], code_s[24], size_s[24], u[16];
    *ok = 0;
    if (!droida_uid_ok(r->uid)) return "android.badPerson";
    if (droida_leftover(r->uid)) return "android.leftovers";
    int frozen = 0;
    if (!droida_running(r->uid, &frozen) || frozen) return "android.notRunning";
    struct stat fst;
    if (!prog_ok() || lstat(DROIDA_FDROID, &fst) || !S_ISREG(fst.st_mode) || !DROIDA_ROOT_OK(fst) || !(fst.st_mode & S_IXOTH))
        return "android.helperMissing";
    snprintf(name, sizeof name, "%s_%lld.apk", pkg, code);
    int in = open_person_apk(r, name);
    struct stat st;
    if (in < 0 || fstat(in, &st) || !droida_apk_stat_ok(&st, DROIDA_PERSON_UID(r), size)) {
        if (in >= 0) close(in);
        return "android.apkMismatch";
    }
    int mfd = app_copy(in, size, sha);
    close(in);                                              /* never read again */
    if (mfd < 0) return "android.apkMismatch";
#ifdef DROIDA_TEST
    if (droida_test_after_copy) droida_test_after_copy();
#endif
    /* (i): the copy's own package and versionCode, read by lord-fdroid as the person in its sandbox */
    const char *code_ans = NULL;
    int ro = app_reopen_ro(mfd);
    char out[DROIDA_P_LINE_MAX + 1];
    size_t n = 0;
    const char *const fargv[] = { DROIDA_FDROID, "--apk", NULL };
    int rc = ro >= 0 ? app_run(fargv, ro, r, 1, 30, out, sizeof out, &n) : -1;
    if (ro >= 0) close(ro);
    if (rc != 0 || !droida_p_line_ok(out, n, pkg, code)) code_ans = "android.apkMismatch";
    /* M2: microG's two package names only ever with microG's own certificate (what LineageOS's spoofing rule demands) */
    else if (droida_microg_pkg(pkg) && !droida_p_signer_is(out, n, pkg, DROIDA_MICROG_CERT)) code_ans = "android.apkMismatch";
    /* the same sealed memfd as lord-droid's stdin (it re-hashes it against the argument) */
    if (!code_ans && lseek(mfd, 0, SEEK_SET) != 0) code_ans = "android.installFailed";
    if (!code_ans) {
        snprintf(u, sizeof u, "%u", (unsigned)r->uid);
        snprintf(code_s, sizeof code_s, "%lld", code);
        snprintf(size_s, sizeof size_s, "%lld", size);
        const char *const dargv[] = { DROIDA_PROG, "app", u, "install", pkg, code_s, size_s, sha, NULL };
        rc = app_run(dargv, mfd, r, 0, 300, NULL, 0, NULL);
        code_ans = droida_app_answer(rc, 1, ok);
    }
    close(mfd);
    return code_ans;
}
void droid_act_app_install(const AdminReq *r, const char *arg, size_t len) {
    char pkg[DROIDA_APP_PKG_MAX + 1], sha[65];
    long long code = 0, size = 0;
    if (droida_app_install_arg(arg, len, pkg, &code, &size, sha)) {
        fprintf(stderr, "admin: %s android-app-install: android.badArgs\n", r->user ? r->user : "?");
        admin_err("android.badArgs", NULL);
        return;
    }
    app_log(r, "install", pkg, code, NULL);
    int ok = 0, lk = uid_lock(r->uid);
    const char *ans = lk < 0 ? "android.installFailed" : app_install_locked(r, pkg, code, size, sha, &ok);
    if (lk >= 0) close(lk);
    app_log(r, "install", pkg, code, ans);
    if (ok) admin_ok(ans, NULL);
    else admin_err(ans, NULL);
}

/* M2, vending's removal (approved 2026-12-08: only com.android.vending, only when its signer is microG's, never an image
 * app): the installed APK, found by root under the person's Android data as data/app/<dir>/com.android.vending-<x>/base.apk
 * (no link followed, nothing but directories and one regular file, the data's own file system), copied once into a
 * sealed memfd and read by the sandboxed lord-fdroid as the person. An image copy lives under /system, not data/app:
 * none found answers removeRefused (and lord-droid's `list packages -s` refuses a system copy as well). 1 microG's, 0 not */
#define DROIDA_VENDING_MAX (128LL << 20)        /* microG Companion is ~4 MB: a planted 2 GiB sparse file is refused */
#define DROIDA_VENDING_SCAN 16384                /* data/app entries looked at, at most (~4 per installed app) */
/* a directory under at, never a link, on the same file system and mount (never a bind mount) */
static int open_dir_at(int at, const char *name, dev_t dev, uint64_t mnt) {
    if (mnt && droida_mnt_of(at, name) != mnt) return -1;
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_dev != dev || (mnt && droida_mnt_of(fd, "") != mnt))) { close(fd); fd = -1; }
    return fd;
}
static int vending_is_microg(const AdminReq *r) {
    char u[16];
    snprintf(u, sizeof u, "%u", (unsigned)r->uid);
    int vfd = open(DROIDA_VAR, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (vfd < 0 || fstat(vfd, &st) || !DROIDA_ROOT_OK(st)) { if (vfd >= 0) close(vfd); return 0; }
    dev_t dev = st.st_dev;
    uint64_t mnt = droida_mnt_of(vfd, "");
    int ud = open_dir_at(vfd, u, dev, mnt), dd = ud >= 0 ? open_dir_at(ud, "data", dev, mnt) : -1, ad = dd >= 0 ? open_dir_at(dd, "app", dev, mnt) : -1;
    close(vfd);
    if (ud >= 0) close(ud);
    if (dd >= 0) close(dd);
    if (ad < 0) return 0;
    int found = -1, many = 0, seen = 0;
    DIR *d1 = fdopendir(ad);
    if (!d1) { close(ad); return 0; }
    for (struct dirent *e1; (e1 = readdir(d1)) && !many;) {
        if (++seen > DROIDA_VENDING_SCAN) { many = 1; break; }
        if (e1->d_name[0] == '.' && (!e1->d_name[1] || (e1->d_name[1] == '.' && !e1->d_name[2]))) continue;
        int sd = open_dir_at(dirfd(d1), e1->d_name, dev, mnt);
        if (sd < 0) continue;
        DIR *d2 = fdopendir(sd);
        if (!d2) { close(sd); continue; }
        for (struct dirent *e2; (e2 = readdir(d2)) && !many;) {
            if (++seen > DROIDA_VENDING_SCAN) { many = 1; break; }
            if (strncmp(e2->d_name, "com.android.vending-", 20)) continue;
            int pd = open_dir_at(dirfd(d2), e2->d_name, dev, mnt);
            int f = pd >= 0 ? openat(pd, "base.apk", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
            if (pd >= 0) close(pd);
            struct stat fs;
            if (f >= 0 && (fstat(f, &fs) || !S_ISREG(fs.st_mode) || fs.st_dev != dev || (mnt && droida_mnt_of(f, "") != mnt) ||
                           fs.st_nlink != 1 || fs.st_size <= 0 ||
                           fs.st_size > DROIDA_VENDING_MAX)) { close(f); f = -1; }
            if (f < 0) continue;
            if (found >= 0) { close(f); many = 1; } else found = f;
        }
        closedir(d2);
    }
    closedir(d1);
    if (many || found < 0) { if (found >= 0) close(found); return 0; }
    struct stat fs;
    int mfd = fstat(found, &fs) ? -1 : app_copy(found, fs.st_size, NULL);
    close(found);
    if (mfd < 0) return 0;
    char out[DROIDA_P_LINE_MAX + 1];
    size_t n = 0;
    const char *const fargv[] = { DROIDA_FDROID, "--apk", NULL };
    int ro = app_reopen_ro(mfd);
    int rc = ro >= 0 ? app_run(fargv, ro, r, 1, 30, out, sizeof out, &n) : -1;
    if (ro >= 0) close(ro);
    close(mfd);
    return rc == 0 && droida_p_signer_is(out, n, "com.android.vending", DROIDA_MICROG_CERT);
}

static const char *app_remove_locked(const AdminReq *r, const char *pkg, int *ok) {
    char u[16];
    *ok = 0;
    if (!droida_uid_ok(r->uid)) return "android.badPerson";
    if (droida_leftover(r->uid)) return "android.leftovers";
    int frozen = 0;
    if (!droida_running(r->uid, &frozen) || frozen) return "android.notRunning";
    if (!prog_ok()) return "android.helperMissing";
    if (!strcmp(pkg, "com.android.vending")) {
        struct stat fst;
        if (lstat(DROIDA_FDROID, &fst) || !S_ISREG(fst.st_mode) || !DROIDA_ROOT_OK(fst) || !(fst.st_mode & S_IXOTH)) return "android.helperMissing";
        if (!vending_is_microg(r)) return "android.removeRefused";
    }
    int null = open("/dev/null", O_RDONLY | O_CLOEXEC);
    snprintf(u, sizeof u, "%u", (unsigned)r->uid);
    const char *const dargv[] = { DROIDA_PROG, "app", u, "remove", pkg, NULL };
    int rc = null >= 0 ? app_run(dargv, null, r, 0, 300, NULL, 0, NULL) : -1;
    if (null >= 0) close(null);
    return droida_app_answer(rc, 0, ok);
}
void droid_act_app_remove(const AdminReq *r, const char *arg, size_t len) {
    char pkg[DROIDA_APP_PKG_MAX + 1];
    if (droida_app_remove_arg(arg, len, pkg)) {
        fprintf(stderr, "admin: %s android-app-remove: android.badArgs\n", r->user ? r->user : "?");
        admin_err("android.badArgs", NULL);
        return;
    }
    app_log(r, "remove", pkg, 0, NULL);
    int ok = 0, lk = uid_lock(r->uid);
    const char *ans = lk < 0 ? "android.removeFailed" : app_remove_locked(r, pkg, &ok);
    if (lk >= 0) close(lk);
    app_log(r, "remove", pkg, 0, ans);
    if (ok) admin_ok(ans, NULL);
    else admin_err(ans, NULL);
}
